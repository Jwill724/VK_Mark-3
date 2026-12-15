#ifndef RT_LIGHTS_GLSL
#define RT_LIGHTS_GLSL

#extension GL_GOOGLE_include_directive : require

#include "common.glsl"

// Unified light list for ray-traced lighting, rebuilt every frame on update compute by RT_Light_Build:
//   [0, analytic)                analytic point/spot lights, 1:1 with the frame light buffer
//   [analytic, analytic + tris)  emissive triangles gathered from RT instances
// plus a power CDF over the whole list and a ReGIR reservoir grid laid over the world probe clipmap.
// Sizes are 1:1 with RendererDefinitions.h (MAX_RT_LIGHTS, RT_EMISSIVE_*, REGIR_*).

const uint MAX_RT_ANALYTIC_LIGHTS     = 2048u;
const uint MAX_RT_TRIANGLE_LIGHTS     = 8192u;
const uint MAX_RT_LIGHTS              = MAX_RT_ANALYTIC_LIGHTS + MAX_RT_TRIANGLE_LIGHTS;
const uint RT_EMISSIVE_MAX_TASKS      = 4096u;
const uint RT_EMISSIVE_HISTOGRAM_BINS = 64u;
const uint REGIR_MAX_CASCADES         = 5u;
const uint REGIR_MAX_CELLS            = 10240u;
const uint REGIR_MAX_SLOTS            = 32u;
const uint REGIR_BRICK_CELLS          = 4u;       // cells per axis in one candidate region
const uint REGIR_MAX_REGIONS          = 160u;     // 5 cascades x (4 x 2 x 4) bricks of a 16 x 8 x 16 cascade
const uint REGIR_REGION_CAPACITY      = 2048u;    // lights per region list; past it the region uses the global CDF
const uint REGIR_REGION_OVERFLOW      = 1u << 31;
const uint REGIR_SLOTS_PER_FRAME      = REGIR_MAX_CELLS * REGIR_MAX_SLOTS;  // grid slots are double buffered
const uint REGIR_SLOT_EMPTY           = 0xFFFFu;
const uint RT_LIGHT_KEY_TABLE_SIZE    = 32768u;   // power of two, > 3x MAX_RT_LIGHTS
const uint RT_INSTANCE_STATE_WORDS    = 62500u;   // 2 bits per instance, MAX_FRAME_INSTANCES_TOTAL / 16

// Per-instance emissive gather result, written by the budget stage for the debug views.
const uint RT_EMISSIVE_STATE_NONE     = 0u;  // not gathered
const uint RT_EMISSIVE_STATE_REJECTED = 1u;  // gathered, below the budget cutoff
const uint RT_EMISSIVE_STATE_PARTIAL  = 2u;  // gathered, truncated by the budget
const uint RT_EMISSIVE_STATE_ACCEPTED = 3u;  // every triangle is a light

const uint RT_LIGHT_TYPE_NONE     = 0u;
const uint RT_LIGHT_TYPE_POINT    = 1u;
const uint RT_LIGHT_TYPE_SPOT     = 2u;
const uint RT_LIGHT_TYPE_TRIANGLE = 3u;

const uint RT_LIGHT_FLAG_DOUBLE_SIDED = 1u << 0;

const uint RT_LIGHT_INVALID = 0xFFFFFFFFu;

// 80 bytes. Triangles: position = v0, edgeA/edgeB = v1 - v0 / v2 - v0, front face along cross(edgeA, edgeB).
// Analytic: position = light position, sourceIndex = frame light buffer index,
//           edgeA = spot direction, edgeB.x = spot outer cosine (spot lights only).
// range is the farthest distance from position at which the light can contribute.
struct RTLight
{
	vec3  position;
	uint  type;

	vec3  edgeA;
	float range;

	vec3  edgeB;
	float power;

	vec3  radiance;
	uint  sourceIndex;

	uint  primitiveIndex;
	uint  stableID;
	uint  flags;
	uint  pad0;
};

struct RTLightHeader
{
	uvec4 counts;          // x analytic, y triangle, z total
	vec4  power;           // x total power over the list
	uvec4 emissive;        // x tasks, y triangles requested, z triangles accepted, w threshold bin
	uvec4 grid;            // x cascades, y slots per cell, z cells per cascade, w enabled
	uvec4 gridDims;        // xyz cells per axis, w grid slot half written this frame
	uvec4 gridRegions;     // xyz bricks per axis, w bricks per cascade (0 = region lists off)
	vec4  gridCascades[REGIR_MAX_CASCADES]; // xyz center of cell 0, w spacing
};

// Grid layout per slot half, kept across frames so the build can find last frame's cell for a world cell.
struct ReGIRLayout
{
	vec4  cascades[REGIR_MAX_CASCADES];  // xyz center of cell 0, w spacing
	uvec4 info;                          // x frame index, y cascades, z slots per cell, w built
};

layout(buffer_reference, scalar) buffer RTLightBuffer
{
	RTLightHeader header;

	uint  emissiveHistogram[RT_EMISSIVE_HISTOGRAM_BINS];
	uint  instanceEmissiveState[RT_INSTANCE_STATE_WORDS];
	uvec4 lightKeyTable[RT_LIGHT_KEY_TABLE_SIZE];     // x light index + 1 (0 = empty), yz key

	// Not cleared: survives into next frame's grid build.
	ReGIRLayout gridLayouts[2];

	uvec4 emissiveTasks[RT_EMISSIVE_MAX_TASKS];   // x instance, y triangles, z weight bits, w first light

	RTLight lights[MAX_RT_LIGHTS];
	float   powerCdf[MAX_RT_LIGHTS];               // inclusive prefix of lights[].power

	// Two halves, alternating per frame. x light index | M << 16, y contribution weight bits, zw light key.
	uvec4 gridSlots[2 * REGIR_SLOTS_PER_FRAME];

	// Per-brick candidate lists for the grid build: every light that can reach any lookup in the brick.
	uint  regionInfo[REGIR_MAX_REGIONS];                      // light count | REGIR_REGION_OVERFLOW
	uint  regionLights[REGIR_MAX_REGIONS * REGIR_REGION_CAPACITY];
	float regionCdf[REGIR_MAX_REGIONS * REGIR_REGION_CAPACITY];  // inclusive power prefix
};

RTLightBuffer getRTLightBuffer()
{
	return RTLightBuffer(getABTGlobalAddress(ABT_RTLights));
}

// ================
// === Accessors ===
// ================

// common.glsl luminance() floors at 1e-5; light power and RIS targets need a true zero.
float rtLuminance(vec3 color)
{
	return dot(color, vec3(0.2126, 0.7152, 0.0722));
}

uint rtLightCount()
{
	return getRTLightBuffer().header.counts.z;
}

RTLight rtLoadLight(uint lightIndex)
{
	return getRTLightBuffer().lights[lightIndex];
}

LocalLight rtLoadLocalLight(RTLight light)
{
	return getLightBuffer().lights[light.sourceIndex];
}

vec3 rtLightCenter(RTLight light)
{
	return light.type == RT_LIGHT_TYPE_TRIANGLE
		? light.position + (light.edgeA + light.edgeB) * (1.0 / 3.0)
		: light.position;
}

RTLight rtEmptyLight()
{
	RTLight light;
	light.position       = vec3(0.0);
	light.type           = RT_LIGHT_TYPE_NONE;
	light.edgeA          = vec3(0.0);
	light.range          = 0.0;
	light.edgeB          = vec3(0.0);
	light.power          = 0.0;
	light.radiance       = vec3(0.0);
	light.sourceIndex    = RT_LIGHT_INVALID;
	light.primitiveIndex = RT_LIGHT_INVALID;
	light.stableID       = RT_LIGHT_INVALID;
	light.flags          = 0u;
	light.pad0           = 0u;
	return light;
}

RTLight rtLightFromLocal(LocalLight local, uint localIndex)
{
	RTLight light = rtEmptyLight();

	light.position    = local.position;
	light.range       = local.radius;
	light.sourceIndex = localIndex;
	light.stableID    = localIndex;

	bool disabled =
		(local.flags & (LIGHT_FLAG_FLASHLIGHT_OFF | LIGHT_FLAG_MASK_ONLY)) != 0u ||
		local.intensity <= 0.0 ||
		local.radius <= 0.0;

	if (disabled)
		return light;

	bool spot = (local.flags & LIGHT_FLAG_SPOT) != 0u;

	float solidAngle = spot
		? TWO_PI * (1.0 - clamp(local.outerCos, -1.0, 1.0))
		: 2.0 * TWO_PI;

	float power = rtLuminance(local.color) * local.intensity * solidAngle;

	if (!(power > 0.0) || isinf(power))
		return light;

	light.type  = spot ? RT_LIGHT_TYPE_SPOT : RT_LIGHT_TYPE_POINT;
	light.power = power;

	if (spot)
	{
		light.edgeA = local.direction;
		light.edgeB = vec3(local.outerCos, 0.0, 0.0);
	}

	return light;
}

// ==================
// === Light keys ===
// ==================

// Identifies a light across frames: list indices are not stable, (instance, primitive) and the
// frame light buffer index are. Analytic keys follow the light buffer order the CPU uploads.
uvec2 rtLightKey(RTLight light)
{
	return light.type == RT_LIGHT_TYPE_TRIANGLE
		? uvec2(light.sourceIndex, light.primitiveIndex)
		: uvec2(0x80000000u | light.sourceIndex, 0xFFFFFFFFu);
}

uint rtLightKeyHash(uvec2 key)
{
	uint value = key.x * 0x9E3779B1u ^ (key.y + 0x7F4A7C15u) * 0x85EBCA77u;
	value ^= value >> 16u;
	value *= 0x7FEB352Du;
	value ^= value >> 15u;
	value *= 0x846CA68Bu;
	value ^= value >> 16u;
	return value;
}

// Each light claims its own entry with its index, so equal hashes never share an entry.
void rtLightKeyInsert(RTLightBuffer lights, uvec2 key, uint lightIndex)
{
	uint entry = rtLightKeyHash(key) & (RT_LIGHT_KEY_TABLE_SIZE - 1u);

	for (uint probe = 0u; probe < RT_LIGHT_KEY_TABLE_SIZE; ++probe)
	{
		if (atomicCompSwap(lights.lightKeyTable[entry].x, 0u, lightIndex + 1u) == 0u)
		{
			lights.lightKeyTable[entry].y = key.x;
			lights.lightKeyTable[entry].z = key.y;
			return;
		}

		entry = (entry + 1u) & (RT_LIGHT_KEY_TABLE_SIZE - 1u);
	}
}

// This frame's list index for a key, or RT_LIGHT_INVALID. Valid after the stages that insert.
uint rtLightKeyFind(RTLightBuffer lights, uvec2 key)
{
	uint entry = rtLightKeyHash(key) & (RT_LIGHT_KEY_TABLE_SIZE - 1u);

	for (uint probe = 0u; probe < RT_LIGHT_KEY_TABLE_SIZE; ++probe)
	{
		uvec4 stored = lights.lightKeyTable[entry];

		if (stored.x == 0u)
			return RT_LIGHT_INVALID;

		if (stored.y == key.x && stored.z == key.y)
			return stored.x - 1u;

		entry = (entry + 1u) & (RT_LIGHT_KEY_TABLE_SIZE - 1u);
	}

	return RT_LIGHT_INVALID;
}

// =================
// === Power CDF ===
// =================

// Index of the first light whose inclusive CDF exceeds target; zero-power lights are never returned.
uint rtLightSampleCdf(RTLightBuffer lights, uint lightCount, float target)
{
	uint low  = 0u;
	uint high = lightCount - 1u;

	while (low < high)
	{
		uint middle = (low + high) >> 1u;

		if (lights.powerCdf[middle] > target)
			high = middle;
		else
			low = middle + 1u;
	}

	return low;
}

uint rtInstanceEmissiveState(RTLightBuffer lightBuffer, uint instanceID)
{
	uint word = instanceID >> 4u;

	if (word >= RT_INSTANCE_STATE_WORDS)
		return RT_EMISSIVE_STATE_NONE;

	return (lightBuffer.instanceEmissiveState[word] >> ((instanceID & 15u) * 2u)) & 3u;
}

// Region-list variant of rtLightSampleCdf; returns the position in the region list.
uint rtRegionSampleCdf(RTLightBuffer lights, uint regionBase, uint regionCount, float target)
{
	uint low  = 0u;
	uint high = regionCount - 1u;

	while (low < high)
	{
		uint middle = (low + high) >> 1u;

		if (lights.regionCdf[regionBase + middle] > target)
			high = middle;
		else
			low = middle + 1u;
	}

	return low;
}

// =====================
// === Light reach ===
// =====================

float rtBoxDistance2(vec3 point, vec3 boxMin, vec3 boxMax)
{
	vec3 outside = max(boxMin - point, vec3(0.0)) + max(point - boxMax, vec3(0.0));
	return dot(outside, outside);
}

// Conservative: false only when the light cannot light any point inside the box. Checks range,
// one-sided triangle emission (whole box behind the emitter plane) and spot cones (bounding sphere).
bool rtLightReachesBox(RTLight light, vec3 boxMin, vec3 boxMax)
{
	if (light.power <= 0.0)
		return false;

	vec3 center = rtLightCenter(light);

	if (rtBoxDistance2(center, boxMin, boxMax) > light.range * light.range)
		return false;

	vec3 boxCenter = 0.5 * (boxMin + boxMax);
	vec3 boxExtent = 0.5 * (boxMax - boxMin);

	if (light.type == RT_LIGHT_TYPE_TRIANGLE && (light.flags & RT_LIGHT_FLAG_DOUBLE_SIDED) == 0u)
	{
		vec3  faceNormal     = cross(light.edgeA, light.edgeB);
		float frontmostPlane = dot(boxCenter - light.position, faceNormal) + dot(boxExtent, abs(faceNormal));

		if (frontmostPlane <= 0.0)
			return false;
	}

	if (light.type == RT_LIGHT_TYPE_SPOT)
	{
		float outerCos = light.edgeB.x;

		if (outerCos > 0.0)
		{
			vec3  toSphere      = boxCenter - light.position;
			float sphereRadius  = length(boxExtent);
			float alongAxis     = dot(toSphere, light.edgeA);
			float acrossAxis    = sqrt(max(dot(toSphere, toSphere) - alongAxis * alongAxis, 0.0));
			float outerSin      = sqrt(max(1.0 - outerCos * outerCos, 0.0));
			float distanceToCone = outerCos * acrossAxis - alongAxis * outerSin;

			if (distanceToCone > sphereRadius)
				return false;
		}
	}

	return true;
}

// ======================
// === ReGIR grid ===
// ======================


// Cells are centred on probe lattice points. Lookups jitter by up to half a cell per axis, so a
// shading point that reads a cell lies within one spacing of its centre on every axis: the build
// accepts lights that reach that box (rtGridLookupBox), which keeps grid resampling unbiased.
bool rtGridCascade(RTLightHeader header, vec3 position, out uint cascade)
{
	cascade = 0u;

	if (header.grid.w == 0u)
		return false;

	vec3 dims = vec3(header.gridDims.xyz);

	for (uint cascadeIndex = 0u; cascadeIndex < header.grid.x; ++cascadeIndex)
	{
		vec4 originSpacing = header.gridCascades[cascadeIndex];
		vec3 gridPosition  = (position - originSpacing.xyz) / originSpacing.w;

		if (all(greaterThanEqual(gridPosition, vec3(0.0))) && all(lessThanEqual(gridPosition, dims - 1.0)))
		{
			cascade = cascadeIndex;
			return true;
		}
	}

	return false;
}

void rtGridLookupBox(vec3 cellCenter, float spacing, out vec3 boxMin, out vec3 boxMax)
{
	boxMin = cellCenter - spacing;
	boxMax = cellCenter + spacing;
}

uvec4 rtGridLoadSlot(RTLightBuffer lights, RTLightHeader header, uint slot)
{
	return lights.gridSlots[header.gridDims.w * REGIR_SLOTS_PER_FRAME + slot];
}

uint  rtGridSlotLight(uvec4 slot)  { return slot.x & 0xFFFFu; }
uint  rtGridSlotM(uvec4 slot)      { return slot.x >> 16u; }
float rtGridSlotWeight(uvec4 slot) { return uintBitsToFloat(slot.y); }

uint rtGridCellBase(RTLightHeader header, uint cascade, vec3 position)
{
	vec4  originSpacing = header.gridCascades[cascade];
	ivec3 dims          = ivec3(header.gridDims.xyz);

	ivec3 cell = clamp(
		ivec3(floor((position - originSpacing.xyz) / originSpacing.w + 0.5)),
		ivec3(0), dims - 1);

	uint localCell = uint(cell.x + dims.x * (cell.y + dims.y * cell.z));

	return (cascade * header.grid.z + localCell) * header.grid.y;
}

#endif
