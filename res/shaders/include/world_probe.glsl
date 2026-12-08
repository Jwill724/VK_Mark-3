#ifndef WORLD_PROBE_GLSL
#define WORLD_PROBE_GLSL

#include "common.glsl"
#include "world_probe_types.glsl"
#include "atmosphere_lighting.glsl"

const uint WP_COUNT = 10240u;
const uint WP_PER_CASCADE = 2048u;
const uint WP_QUEUE_SCROLL_QUARTER = 0u;
const uint WP_QUEUE_FULL_TRACE = 1u;
const uint WP_QUEUE_RELIGHT = 2u;
const uint WP_QUEUE_COUNT = 3u;
const int WP_FLAG_MOVED = 1;
const int WP_FLAG_RELOCATED = 2;
const int WP_FLAG_INSIDE = 4;
const int WP_FLAG_NEEDS_FULL_TRACE = 8;
const int WP_FLAG_QUARTER_TRACE = 16;
const uint WP_QUARTER_DIRECTION = 0x80000000u;
const vec3 WP_AXES[6] = vec3[6](vec3(1,0,0), vec3(-1,0,0),
	vec3(0,1,0), vec3(0,-1,0), vec3(0,0,1), vec3(0,0,-1));

struct WPCascadeDesc
{
	uvec4 dimsCount;
	vec4 originSpacing;
	ivec4 baseCell;
	vec4 trace;
	uvec4 schedule;
};

struct WPHeader
{
	uvec4 layoutInfo;
	uvec4 revisions;
	vec4 gather;
	vec4 blend;
	vec4 relocation0;
	vec4 relocation1;
	uvec4 atlas;
	uvec4 schedule;
	WPCascadeDesc cascades[5];
};

struct WorldProbe
{
	vec4 position;
	uvec4 state;
	ivec4 cell;
	uvec4 meta;
	vec4 sky[6];
	vec4 bounce[6];
	uvec4 rayClassMask;
};

struct WPTraceSummary
{
	vec4 distance;
	uvec4 direction;
	uvec4 counts;
};

layout(buffer_reference, scalar) buffer WorldProbeBuffer
{
	WPHeader header;
	WorldProbe probes[];
};

layout(buffer_reference, scalar) readonly buffer WPFrameInfoBuffer
{
	WPHeader header;
};

WPFrameInfoBuffer getWorldProbeFrameInfo()
{
	return WPFrameInfoBuffer(getABTFrameAddress(ABT_WorldProbeFrameInfo));
};

layout(buffer_reference, scalar) buffer WorldProbeScheduleBuffer
{
	uint counts[4];
	uint ids[30720];
	uint commands[9];
};

layout(buffer_reference, scalar) buffer WPTraceSummaryBuffer
{
	WPTraceSummary summaries[];
};

WorldProbeBuffer getWorldProbeBuffer()
{
	return WorldProbeBuffer(getABTGlobalAddress(ABT_WorldProbes));
}
WorldProbeScheduleBuffer getWorldProbeScheduleBuffer()
{
	return WorldProbeScheduleBuffer(getABTGlobalAddress(ABT_WorldProbeSchedule));
}
WPTraceSummaryBuffer getWorldProbeSummaryBuffer()
{
	return WPTraceSummaryBuffer(getABTGlobalAddress(ABT_WorldProbeSummary));
}

uint wpIndex(uvec3 c, uvec3 d) { return c.x + d.x * (c.y + d.y * c.z); }
uvec3 wpCoord(uint i, uvec3 d) { return uvec3(i % d.x, (i / d.x) % d.y, i / (d.x * d.y)); }
ivec3 wpFloorMod(ivec3 a, ivec3 b) { return ((a % b) + b) % b; }

uint wpPhysicalIndex(ivec3 cell, WPCascadeDesc c)
{
	return c.dimsCount.w + wpIndex(uvec3(wpFloorMod(cell, ivec3(c.dimsCount.xyz))), c.dimsCount.xyz);
}

ivec3 wpSlotCell(uint localId, WPCascadeDesc c)
{
	return c.baseCell.xyz + wpFloorMod(ivec3(wpCoord(localId, c.dimsCount.xyz)) - c.baseCell.xyz,
		ivec3(c.dimsCount.xyz));
}

bool wpScheduledProbe(uint queue, uint slot, out uint id)
{
	id = 0u;
	if (queue >= WP_QUEUE_COUNT) return false;
	WorldProbeScheduleBuffer s = getWorldProbeScheduleBuffer();
	if (slot >= min(s.counts[queue], WP_COUNT)) return false;
	id = s.ids[queue * WP_COUNT + slot];
	return id < getWorldProbeBuffer().header.layoutInfo.y;
}

bool wpRoundRobinContains(uint id, uint start, uint count)
{
	return ((id + WP_PER_CASCADE - start) % WP_PER_CASCADE) < count;
}

vec2 wpSign(vec2 v) { return vec2(v.x >= 0.0 ? 1.0 : -1.0, v.y >= 0.0 ? 1.0 : -1.0); }

vec3 wpOctVector(vec2 uv)
{
	vec2 f = uv * 2.0 - 1.0;
	vec3 v = vec3(f, 1.0 - abs(f.x) - abs(f.y));
	if (v.z < 0.0) v.xy = (1.0 - abs(v.yx)) * wpSign(v.xy);
	return v;
}

vec2 wpOctUV(vec3 d)
{
	d /= max(abs(d.x) + abs(d.y) + abs(d.z), 1e-8);
	if (d.z < 0.0) d.xy = (1.0 - abs(d.yx)) * wpSign(d.xy);
	return d.xy * 0.5 + 0.5;
}

vec2 wpRayUV(uint index)
{
	if ((index & WP_QUARTER_DIRECTION) != 0u)
	{
		uint q = index & ~WP_QUARTER_DIRECTION;
		return (vec2(uvec2(q & 3u, q >> 2u) * 2u) + 1.0) / 8.0;
	}
	return (vec2(index & 7u, index >> 3u) + 0.5) / 8.0;
}

vec3 wpRayDirection(uint index) { return normalize(wpOctVector(wpRayUV(index))); }
uint wpLogicalRayIndex(uint logical, bool quarter)
{
	return quarter ? WP_QUARTER_DIRECTION | ((logical & 7u) / 2u + ((logical >> 3u) / 2u) * 4u) : logical;
}

uint wpRayClass(uvec4 masks, uint ray)
{
	return (masks[ray / 16u] >> (2u * (ray % 16u))) & 3u;
}

uint wpHash(uint x)
{
	x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; return x ^ (x >> 16);
}

float wpRandom(uint x) { return float(wpHash(x) >> 8) / 16777216.0; }

// Stratified jitter inside the ray's own octahedral texel (2x2 block for quarter traces).
// A fixed texel-centre ray point samples small emitters: a hit paints the whole ~0.2 sr texel
// at emitter radiance, a miss drops it. Jittered + hysteresis converges to the texel average.
// traceRevision is the frame of the full trace that classified the rays (probe meta.y), so
// relight regenerates the exact directions that rayClassMask describes.
vec2 wpJitteredRayUV(uint ray, uint probeID, uint traceRevision)
{
	bool quarter = (ray & WP_QUARTER_DIRECTION) != 0u;
	uint uniqueIndex = ray & ~WP_QUARTER_DIRECTION;

	uint seed =
		wpHash(probeID * 64u + uniqueIndex) ^
		wpHash(traceRevision * 0x9E3779B9u + 0x85EBCA6Bu);

	vec2 jitter = vec2(
		float(wpHash(seed)) / 4294967295.0,
		float(wpHash(seed ^ 0x68BC21EBu)) / 4294967295.0) - 0.5;

	float texelSpan = quarter ? 2.0 / 8.0 : 1.0 / 8.0;

	return clamp(wpRayUV(ray) + jitter * texelSpan, vec2(0.0), vec2(1.0));
}

float wpNormalWeight(vec3 n, uint axis)
{
	vec3 w = abs(n); w *= w; w *= w; w *= w;
	float sum = w.x + w.y + w.z;
	uint component = axis >> 1u;
	bool match = (axis & 1u) == 0u ? n[component] > 0.0 : n[component] < 0.0;
	return match && sum > 1e-12 ? w[component] / sum : 0.0;
}

ivec2 wpInteriorBase(uint id) { return ivec2(uvec2(id % 128u, id / 128u) * 10u) + 1; }

// Tile coordinates [0,9] -> folded interior coordinates [0,7].
ivec2 wpFoldBorder(ivec2 p)
{
	if (p.x == 0 && p.y == 0) return ivec2(7,7);
	if (p.x == 9 && p.y == 0) return ivec2(0,7);
	if (p.x == 0 && p.y == 9) return ivec2(7,0);
	if (p.x == 9 && p.y == 9) return ivec2(0,0);
	if (p.x == 0) return ivec2(0, 8 - p.y);
	if (p.x == 9) return ivec2(7, 8 - p.y);
	if (p.y == 0) return ivec2(8 - p.x, 0);
	return ivec2(8 - p.x, 7);
}

vec2 wpVisibilityMoments(uint id, vec3 direction)
{
	vec2 pixel = vec2(wpInteriorBase(id)) + wpOctUV(direction) * 8.0;
	SceneData scene = getSceneData();

	return SampleTextureLod(
		scene.renderTargetIDs.worldProbeVisibilityID,
		pixel / vec2(1280.0, 800.0), 0.0).rg;
}

float wpVisibility(uint id, vec3 delta, WPCascadeDesc c, WPHeader h)
{
	float dist = length(delta);
	if (dist < 1e-5) return 1.0;
	vec2 m = wpVisibilityMoments(id, delta / dist);
	float z = clamp(max(dist - c.trace.w, 0.0) / c.trace.y, 0.0, 1.0);
	if (z <= m.x) return 1.0;
	float variance = max(m.y - m.x*m.x, h.relocation1.z);
	float d = z - m.x;
	float p = variance / (variance + d*d);
	return p*p*p;
}

bool wpGridCell(WPCascadeDesc c, vec3 position, out ivec3 base, out vec3 f)
{
	vec3 g = (position - c.originSpacing.xyz) / c.originSpacing.w;
	base = ivec3(0); f = vec3(0);
	if (any(lessThan(g, vec3(0))) || any(greaterThan(g, vec3(c.dimsCount.xyz) - 1.0))) return false;
	base = min(ivec3(floor(g)), ivec3(c.dimsCount.xyz) - 2);
	f = clamp(g - vec3(base), 0.0, 1.0);
	return true;
}

float wpCascadeEdgeFade(WPCascadeDesc c, vec3 position)
{
	vec3 g = (position - c.originSpacing.xyz) / c.originSpacing.w;
	vec3 d = min(g, vec3(c.dimsCount.xyz) - 1.0 - g);
	vec3 fade = clamp(d / max(c.trace.z, 0.001), 0.0, 1.0);
	return fade.x * fade.y * fade.z;
}

// Maximum number of resident cascades whose probe data is gathered.
const uint WP_MAX_SAMPLE_GATHERS = 2u;

struct WPSampleParams
{
	float normalBiasScale;
	float viewBiasScale;
	vec3  viewPoint;
	vec3  skyVisibilityDirection;
	float minWeightSum;
	float cascadeRandom;
	bool  ditherCascades;
};

WPSampleParams wpDefaultSampleParams()
{
	WPSampleParams params;
	params.normalBiasScale        = 0.0;
	params.viewBiasScale          = 0.0;
	params.viewPoint              = vec3(0.0);
	params.skyVisibilityDirection = vec3(0.0);
	params.minWeightSum           = 0.05;
	params.cascadeRandom          = 0.0;
	params.ditherCascades         = false;
	return params;
}

vec3 wpBiasedSamplePosition(vec3 position, vec3 geometricNormal, WPCascadeDesc c, WPSampleParams params)
{
	float spacing = c.originSpacing.w;

	vec3 biased = position + geometricNormal * (c.trace.w + params.normalBiasScale * spacing);

	vec3  toView       = params.viewPoint - position;
	float viewDistance = length(toView);

	if (params.viewBiasScale > 0.0 && viewDistance > 1e-5)
	{
		float viewOffset = min(params.viewBiasScale * spacing, 0.5 * viewDistance);
		biased += toView * (viewOffset / viewDistance);
	}

	return biased;
}

float wpFinestCoveringSpacing(vec3 position)
{
	WPHeader h = getWorldProbeBuffer().header;
	uint cascadeCount = min(h.layoutInfo.x, 5u);

	for (uint cascade = 0u; cascade < cascadeCount; ++cascade)
	{
		if (wpCascadeEdgeFade(h.cascades[cascade], position) > 0.0)
			return h.cascades[cascade].originSpacing.w;
	}

	return h.cascades[max(cascadeCount, 1u) - 1u].originSpacing.w;
}

float wpBlendedCoveringSpacing(vec3 position)
{
	WPHeader h = getWorldProbeBuffer().header;
	uint cascadeCount = min(h.layoutInfo.x, 5u);

	for (uint cascade = 0u; cascade < cascadeCount; ++cascade)
	{
		float fade = wpCascadeEdgeFade(h.cascades[cascade], position);

		if (fade <= 0.0)
			continue;

		float spacing     = h.cascades[cascade].originSpacing.w;
		float nextSpacing = cascade + 1u < cascadeCount
			? h.cascades[cascade + 1u].originSpacing.w
			: spacing;

		return mix(nextSpacing, spacing, fade);
	}

	return h.cascades[max(cascadeCount, 1u) - 1u].originSpacing.w;
}

WPLighting wpSampleCascade(
	uint cascade,
	vec3 position,
	vec3 normal,
	vec3 geometricNormal,
	bool volume,
	WPSampleParams params)
{
	WPLighting r = wpEmptyLighting();

	WorldProbeBuffer b = getWorldProbeBuffer();
	WPHeader h = b.header;
	WPCascadeDesc c = h.cascades[cascade];

	vec3 biased = volume
		? position
		: wpBiasedSamplePosition(position, geometricNormal, c, params);

	ivec3 base;
	vec3 f;

	if (!wpGridCell(c, biased, base, f))
		return r;

	uvec3 dims = c.dimsCount.xyz;
	ivec3 worldBase = c.baseCell.xyz + base;
	uvec3 physicalBase = uvec3(wpFloorMod(worldBase, ivec3(dims)));

	uvec3 axes = uvec3(
		normal.x < 0.0 ? 1u : 0u,
		normal.y < 0.0 ? 3u : 2u,
		normal.z < 0.0 ? 5u : 4u);

	// Ambient cube weights. The trace integrates sky and bounce lobes identically, so both resolve the same way.
	vec3 lobeWeights = normal * normal;

	bool separateVisibility =
		dot(params.skyVisibilityDirection, params.skyVisibilityDirection) > 1e-12;

	vec3 visibilityDirection = separateVisibility
		? normalize(params.skyVisibilityDirection)
		: normal;

	uvec3 visibilityAxes = uvec3(
		visibilityDirection.x < 0.0 ? 1u : 0u,
		visibilityDirection.y < 0.0 ? 3u : 2u,
		visibilityDirection.z < 0.0 ? 5u : 4u);

	vec3 visibilityWeights = visibilityDirection * visibilityDirection;

	float sum = 0.0;

	for (uint k = 0u; k < 8u; ++k)
	{
		uvec3 o = uvec3(
			k & 1u,
			(k >> 1u) & 1u,
			(k >> 2u) & 1u);

		vec3 bw = mix(1.0 - f, f, vec3(o));
		float spatialWeight = bw.x * bw.y * bw.z;

		if (spatialWeight <= 0.0)
			continue;

		ivec3 cell = worldBase + ivec3(o);

		uvec3 physical = physicalBase + o;
		if (physical.x >= dims.x) physical.x -= dims.x;
		if (physical.y >= dims.y) physical.y -= dims.y;
		if (physical.z >= dims.z) physical.z -= dims.z;

		uint id = c.dimsCount.w + wpIndex(physical, dims);

		uvec4 state = b.probes[id].state;

		if (state.x == 0u || state.y != h.revisions.y)
			continue;

		if (any(notEqual(b.probes[id].cell.xyz, cell)))
			continue;

		vec3 p = b.probes[id].position.xyz;

		float front = 1.0;

		if (!volume)
		{
			vec3 toProbe = p - position;
			float distanceSquared = dot(toProbe, toProbe);

			if (distanceSquared >= 1e-10)
			{
				front = max(
					dot(toProbe * inversesqrt(distanceSquared), geometricNormal),
					0.0);
			}
		}

		float w = spatialWeight * front;

		if (w <= 0.0)
			continue;

		w *= wpVisibility(id, biased - p, c, h);

		if (w < 1e-8)
			continue;

		if (volume)
		{
			vec4 skyMean = SampleTextureFetch(
				getSceneData().renderTargetIDs.worldProbeSkyMeanID,
				ivec2(id % 128u, id / 128u), 0);

			r.sky += skyMean.rgb * w;
			r.skyVisibility += skyMean.a * w;
		}
		else
		{
			for (uint component = 0u; component < 3u; ++component)
			{
				float lobeWeight = lobeWeights[component] * w;
				uint  axis       = axes[component];

				if (lobeWeight > 0.0)
				{
					vec4 sky = b.probes[id].sky[axis];

					r.sky    += sky.rgb * lobeWeight;
					r.bounce += b.probes[id].bounce[axis].rgb * lobeWeight;

					if (!separateVisibility)
						r.skyVisibility += sky.a * lobeWeight;
				}

				if (separateVisibility)
				{
					float vw = visibilityWeights[component];

					if (vw > 0.0)
						r.skyVisibility += b.probes[id].sky[visibilityAxes[component]].a * (vw * w);
				}
			}
		}

		sum += w;
	}

	if (sum <= 1e-8)
		return r;

	float inverseSum = 1.0 / sum;

	r.sky *= inverseSum;
	r.bounce *= inverseSum;
	r.skyVisibility *= inverseSum;
	r.coverage = min(sum / max(params.minWeightSum, 1e-4), 1.0);
	r.valid = true;

	return r;
}

WPLighting wpSampleCascadesWith(
	vec3 position,
	vec3 normal,
	vec3 geometricNormal,
	bool volume,
	WPSampleParams params)
{
	WPLighting r = wpEmptyLighting();

	WPHeader h = getWorldProbeBuffer().header;

	if (h.layoutInfo.y == 0u)
		return r;

	uint cascadeCount = min(h.layoutInfo.x, 5u);
	uint gathers = 0u;

	if (params.ditherCascades)
	{
		float random = params.cascadeRandom;

		for (uint c = 0u; c < cascadeCount; ++c)
		{
			if (gathers >= WP_MAX_SAMPLE_GATHERS)
				break;

			float edge = wpCascadeEdgeFade(h.cascades[c], position);

			if (edge <= 0.0)
				continue;

			bool finalCascade = c + 1u == cascadeCount;

			if (!finalCascade && random >= edge)
			{
				random = (random - edge) / max(1.0 - edge, 1e-5);
				continue;
			}

			++gathers;

			WPLighting s = wpSampleCascade(c, position, normal, geometricNormal, volume, params);

			if (s.valid)
			{
				if (finalCascade)
					s.coverage *= edge;

				return s;
			}

			random = 0.0;
		}

		return r;
	}

	float remaining = 1.0;
	float used = 0.0;

	for (uint c = 0u; c < cascadeCount; ++c)
	{
		if (remaining <= 1e-5 || gathers >= WP_MAX_SAMPLE_GATHERS)
			break;

		float edge = wpCascadeEdgeFade(h.cascades[c], position);

		if (edge <= 0.0)
			continue;

		++gathers;

		WPLighting s = wpSampleCascade(c, position, normal, geometricNormal, volume, params);

		if (!s.valid)
			continue;

		float support = clamp(s.coverage * edge, 0.0, 1.0);
		float weight = remaining * support;

		r.sky += s.sky * weight;
		r.bounce += s.bounce * weight;
		r.skyVisibility += s.skyVisibility * weight;

		used += weight;
		remaining *= 1.0 - support;
	}

	if (used > 1e-8)
	{
		float inverseUsed = 1.0 / used;

		r.sky *= inverseUsed;
		r.bounce *= inverseUsed;
		r.skyVisibility *= inverseUsed;
		r.coverage = used;
		r.valid = true;
	}

	return r;
}

WPVolume sampleWorldProbesVolume(vec3 position)
{
	WPLighting r = wpSampleCascadesWith(position, vec3(0), vec3(0), true, wpDefaultSampleParams());
	return WPVolume(r.sky, r.skyVisibility, r.valid, r.coverage);
}

// ==============================
// === World radiance cache ===
// ==============================
// WorldProbeRadiance shares the visibility atlas layout: 128 x 80 tiles of 10 x 10,
// 8 x 8 octahedral interior plus a folded one-texel border for bilinear filtering.
// Texels hold unexposed radiance arriving at the probe from each direction:
// sky for misses, shaded hit radiance for front faces, zero for back faces.

const vec2 WP_ATLAS_EXTENT = vec2(1280.0, 800.0);

const float RT_GI_CACHE_MIN_VISIBLE = 0.5;

vec3 wpSanitizeRadiance(vec3 value)
{
	bool invalid = any(isnan(value)) || any(isinf(value));

	return invalid
		? vec3(0.0)
		: clamp(value, vec3(0.0), vec3(65504.0));
}

vec3 wpRadianceAt(uint id, vec3 direction)
{
	vec2 pixel = vec2(wpInteriorBase(id)) + wpOctUV(direction) * 8.0;
	SceneData scene = getSceneData();

	return SampleTextureLod(
		scene.renderTargetIDs.worldProbeRadianceID,
		pixel / WP_ATLAS_EXTENT, 0.0).rgb;
}

vec3 wpSampleRadianceCascade(
	uint cascade,
	vec3 position,
	vec3 direction,
	out float coverage)
{
	coverage = 0.0;

	WorldProbeBuffer b = getWorldProbeBuffer();
	WPHeader h = b.header;
	WPCascadeDesc c = h.cascades[cascade];

	ivec3 base;
	vec3 f;

	if (!wpGridCell(c, position, base, f))
		return vec3(0.0);

	uvec3 dims = c.dimsCount.xyz;
	ivec3 worldBase = c.baseCell.xyz + base;
	uvec3 physicalBase = uvec3(
		wpFloorMod(worldBase, ivec3(dims)));

	vec3 radianceSum = vec3(0.0);
	float weightSum = 0.0;

	for (uint k = 0u; k < 8u; ++k)
	{
		uvec3 o = uvec3(
			k & 1u,
			(k >> 1u) & 1u,
			(k >> 2u) & 1u);

		vec3 bw = mix(1.0 - f, f, vec3(o));
		float spatialWeight = bw.x * bw.y * bw.z;

		if (spatialWeight <= 0.0)
			continue;

		ivec3 cell = worldBase + ivec3(o);

		uvec3 physical = physicalBase + o;
		if (physical.x >= dims.x) physical.x -= dims.x;
		if (physical.y >= dims.y) physical.y -= dims.y;
		if (physical.z >= dims.z) physical.z -= dims.z;

		uint id = c.dimsCount.w + wpIndex(physical, dims);

		uvec4 state = b.probes[id].state;

		if (state.x == 0u || state.y != h.revisions.y)
			continue;

		if (any(notEqual(b.probes[id].cell.xyz, cell)))
			continue;

		vec3 probePosition = b.probes[id].position.xyz;

		float weight =
			spatialWeight *
			wpVisibility(id, position - probePosition, c, h);

		if (weight < 1e-8)
			continue;

		radianceSum += wpRadianceAt(id, direction) * weight;
		weightSum += weight;
	}

	if (weightSum <= 1e-8)
		return vec3(0.0);

	// Trilinear weights sum to 1, so weightSum is the visible fraction of the cell.
	// Trust the cache only when most of it survives visibility; otherwise the caller
	// continues the ray instead of renormalizing a few leaky probes up to full weight.
	coverage = clamp(weightSum / RT_GI_CACHE_MIN_VISIBLE, 0.0, 1.0);

	return radianceSum / weightSum;
}

// Radiance arriving at a free-space point from `direction`.
// Used to terminate near-field rays; coverage < 1 must be completed by the caller.
vec3 sampleWorldProbeRadiance(
	vec3 position,
	vec3 direction,
	out float coverage)
{
	coverage = 0.0;

	WPHeader h = getWorldProbeBuffer().header;

	if (h.layoutInfo.y == 0u)
		return vec3(0.0);

	uint cascadeCount = min(h.layoutInfo.x, 5u);
	uint gathers = 0u;

	float remaining = 1.0;
	float used = 0.0;
	vec3 result = vec3(0.0);

	for (uint c = 0u; c < cascadeCount; ++c)
	{
		if (remaining <= 1e-5 ||
			gathers >= WP_MAX_SAMPLE_GATHERS)
		{
			break;
		}

		float edge = wpCascadeEdgeFade(
			h.cascades[c], position);

		if (edge <= 0.0)
			continue;

		++gathers;

		float cascadeCoverage;
		vec3 cascadeRadiance = wpSampleRadianceCascade(
			c, position, direction, cascadeCoverage);

		if (cascadeCoverage <= 0.0)
			continue;

		float support = clamp(cascadeCoverage * edge, 0.0, 1.0);
		float weight = remaining * support;

		result += cascadeRadiance * weight;
		used += weight;
		remaining *= 1.0 - support;
	}

	if (used <= 1e-8)
		return vec3(0.0);

	coverage = used;

	return result / used;
}

const float RT_GI_CACHE_NEAREST_MIN_VISIBILITY = 0.5;

bool wpSampleRadianceNearest(vec3 position, vec3 direction, vec3 rayOrigin, out vec3 radiance)
{
	radiance = vec3(0.0);

	WorldProbeBuffer b = getWorldProbeBuffer();
	WPHeader h = b.header;

	if (h.layoutInfo.y == 0u)
		return false;

	uint cascadeCount = min(h.layoutInfo.x, 5u);

	for (uint cascade = 0u; cascade < cascadeCount; ++cascade)
	{
		WPCascadeDesc c = h.cascades[cascade];

		float edge = wpCascadeEdgeFade(c, position);

		if (edge <= 0.0)
			continue;

		if (edge < 1.0)
			return false;

		vec3  toOrigin       = rayOrigin - position;
		float originDistance = length(toOrigin);

		vec3 query = originDistance > 1e-5
			? position + toOrigin * (min(0.5 * c.originSpacing.w, 0.5 * originDistance) / originDistance)
			: position;

		ivec3 base;
		vec3 f;

		if (!wpGridCell(c, query, base, f))
			return false;

		ivec3 cell = c.baseCell.xyz + base + ivec3(greaterThanEqual(f, vec3(0.5)));
		uint  id   = wpPhysicalIndex(cell, c);

		uvec4 state = b.probes[id].state;

		if (state.x == 0u || state.y != h.revisions.y)
			return false;

		if (any(notEqual(b.probes[id].cell.xyz, cell)))
			return false;

		float visibility = wpVisibility(id, query - b.probes[id].position.xyz, c, h);

		if (visibility < RT_GI_CACHE_NEAREST_MIN_VISIBILITY)
			return false;

		radiance = wpRadianceAt(id, direction);
		return true;
	}

	return false;
}

vec3 sampleWorldProbeRadianceFast(vec3 position, vec3 direction, vec3 rayOrigin, out float coverage)
{
	vec3 radiance;

	if (wpSampleRadianceNearest(position, direction, rayOrigin, radiance))
	{
		coverage = 1.0;
		return radiance;
	}

	return sampleWorldProbeRadiance(position, direction, coverage);
}

vec3 wpSkyAt(vec3 pWS, vec3 dir, WPHeader header)
{
	SceneData s = getSceneData();
	AtmosphereParameters p = getSceneAtmosphereParameters();

	float h;
	vec3 up;
	atmosphereCamera(p, pWS, s.atmospherePlacement, h, up);

	bool ground = dot(up, dir) < atmosphereHorizonCosine(p, h);
	vec3 sky = vec3(0.0);

	for (int slice = 0; slice < ATM_SKY_VIEW_SLICES; ++slice)
	{
		vec3 lightDir;
		vec3 lightIlluminance;
		atmosphereCelestialLight(s, slice, s.atmosphereSun.y, lightDir, lightIlluminance);

		if (max(lightIlluminance.r, max(lightIlluminance.g, lightIlluminance.b)) <= 0.0)
			continue;

		vec3 groundSkylight = slice == ATM_SKY_SLICE_SUN
			? atmosphereGroundSkylight(up)
			: vec3(0.0);

		sky += integrateAtmosphereSky(p, h, up, dir, lightDir, lightIlluminance,
			header.gather.z, header.gather.w, atmosphereGroundAlbedo(),
			groundSkylight, 16u, ground);
	}

	sky += atmosphereAirglow(s, p, h, dir, up);

	return max(sky, vec3(0.0));
}

#endif