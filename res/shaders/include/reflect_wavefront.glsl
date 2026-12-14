#ifndef REFLECT_WAVEFRONT_GLSL
#define REFLECT_WAVEFRONT_GLSL

#extension GL_GOOGLE_include_directive : require

// Shared by rt_reflect_trace.comp and rt_reflect_shade.comp. One wave per bounce:
//   trace  : BVH + probe cache + sky. Misses finish the path, surface hits are deferred.
//   bin    : rt_hit_bin_scan / rt_hit_bin_scatter over the shared hit queue.
//   shade  : material-sorted. Terminal hits finish the path, the rest append a continuation.
// Every path writes ReflectRadiance exactly once, from whichever stage finishes it.

#include "nrd_common.glsl"
#include "reflect_common.glsl"
#include "depth.glsl"
#include "rt_hit_queue.glsl"

layout(set = PUSH_SET, binding = PUSH_BINDING_READ_1) uniform sampler2D  uDepth;
layout(set = PUSH_SET, binding = PUSH_BINDING_READ_2) uniform sampler2D  uRoughness;
layout(set = PUSH_SET, binding = PUSH_BINDING_READ_3) uniform usampler2D uNormalMetal;

layout(set = PUSH_SET, binding = PUSH_BINDING_WRITE_1, rgba16f) uniform writeonly image2D uRadiance;

const float RT_REFLECT_MIP_BIAS                 = 1.0;
const float RT_REFLECT_BACKFACE_IGNORE_DISTANCE = 0.25;

const float RT_REFLECT_MIRROR_ROUGHNESS = 0.05;
const float RT_REFLECT_RANGE_SCALE      = 100.0;
const float RT_REFLECT_RANGE_FLOOR      = 0.1;

const float RT_REFLECT_GBUFFER_DEPTH_TOLERANCE  = 0.02;
const float RT_REFLECT_GBUFFER_MIN_TOLERANCE    = 0.05;
const float RT_REFLECT_GBUFFER_MIN_NORMAL_COS   = 0.8;
const bool  RT_REFLECT_GBUFFER_ALBEDO_SRGB      = false;
const float RT_REFLECT_GBUFFER_EDGE_FADE_PIXELS = 96.0;

const float RT_REFLECT_MIN_THROUGHPUT = 0.02;

// =============
// === Trace ===
// =============

struct RTReflectHit
{
	vec2  bary;
	float distance;
	uint  instanceID;
	uint  primitiveID;
	bool  hit;
};

RTReflectHit rtReflectTraceSegment(vec3 origin, vec3 direction, float tMin, float tMax, uint rayFlags)
{
	RTReflectHit result;
	result.bary        = vec2(0.0);
	result.distance    = tMax;
	result.instanceID  = 0u;
	result.primitiveID = 0u;
	result.hit         = false;

	if (tMax <= tMin) return result;

	rayQueryEXT rayQuery;
	rayQueryInitializeEXT(rayQuery, sceneTLAS, rayFlags,
		RT_MASK_SHADOW_CASTERS,
		origin, tMin, direction, tMax);

	while (rayQueryProceedEXT(rayQuery))
	{
		if (rtAlphaTestPasses(
				rayQueryGetIntersectionInstanceCustomIndexEXT(rayQuery, false),
				rayQueryGetIntersectionPrimitiveIndexEXT(rayQuery, false),
				rayQueryGetIntersectionBarycentricsEXT(rayQuery, false),
				RT_REFLECT_MIP_BIAS))
			rayQueryConfirmIntersectionEXT(rayQuery);
	}

	if (rayQueryGetIntersectionTypeEXT(rayQuery, true) != gl_RayQueryCommittedIntersectionNoneEXT)
	{
		result.hit         = true;
		result.distance    = rayQueryGetIntersectionTEXT(rayQuery, true);
		result.instanceID  = rayQueryGetIntersectionInstanceCustomIndexEXT(rayQuery, true);
		result.primitiveID = rayQueryGetIntersectionPrimitiveIndexEXT(rayQuery, true);
		result.bary        = rayQueryGetIntersectionBarycentricsEXT(rayQuery, true);
	}

	return result;
}

// Backfaces are culled only for the first stretch (raster vs BLAS mismatch);
// past it they stay visible so single-sided walls still block reflections.
RTReflectHit rtReflectTrace(vec3 origin, vec3 direction, float tMin, float tMax)
{
	float cullEnd = min(tMax, tMin + RT_REFLECT_BACKFACE_IGNORE_DISTANCE);

	RTReflectHit nearHit = rtReflectTraceSegment(
		origin, direction, tMin, cullEnd, gl_RayFlagsCullBackFacingTrianglesEXT);

	if (nearHit.hit || cullEnd >= tMax)
		return nearHit;

	return rtReflectTraceSegment(origin, direction, cullEnd, tMax, gl_RayFlagsNoneEXT);
}

float rtReflectMaxRange(float pathRoughness)
{
	if (pathRoughness <= RT_REFLECT_MIRROR_ROUGHNESS)
		return rp.shadow.rayTMax;

	float smoothness = saturate(1.0 - pathRoughness);

	return min(
		rp.shadow.rayTMax,
		RT_REFLECT_RANGE_SCALE * (smoothness * smoothness + RT_REFLECT_RANGE_FLOOR));
}

// =============
// === Shade ===
// =============

bool rtReflectUseGBufferMaterial(inout HitSurface s, inout uint rngState)
{
	SceneData sd = getSceneData();

	vec4 clip = sd.viewProjUnjittered * vec4(s.position, 1.0);

	if (clip.w <= 0.0)
		return false;

	vec2 uv = GetPrevUV(clip);

	if (any(lessThan(uv, vec2(0.0))) || any(greaterThanEqual(uv, vec2(1.0))))
		return false;

	uint  depthID    = sd.renderTargetIDs.depthResolvedID;
	ivec2 fullExtent = SampleTextureSize(depthID, 0);
	ivec2 pixel      = clamp(ivec2(uv * vec2(fullExtent)), ivec2(0), fullExtent - 1);

	// G-buffer and BLAS materials never match exactly, so the switch is dithered across a band
	// at the screen border. NRD turns that into a soft blend instead of a hard moving outline.
	vec2  borderPixels = min(vec2(pixel), vec2(fullExtent - 1 - pixel));
	float borderFade   = saturate(min(borderPixels.x, borderPixels.y) / RT_REFLECT_GBUFFER_EDGE_FADE_PIXELS);

	if (rtRandom(rngState) >= borderFade)
		return false;

	float raw = SampleTextureFetch(depthID, pixel, 0).r;

	if (raw <= 0.0)
		return false;

	float sceneViewZ = screenToViewDepth(raw, sd.depthLinearizeMult, sd.depthLinearizeAdd);

	float tolerance = max(
		sceneViewZ * RT_REFLECT_GBUFFER_DEPTH_TOLERANCE,
		RT_REFLECT_GBUFFER_MIN_TOLERANCE);

	if (abs(sceneViewZ - clip.w) > tolerance)
		return false;

	vec3  gbufferNormal;
	float gbufferMetal;
	uint  gbufferShadingModel;

	unpackNormalMetalModel(
		SampleTexelFetch(sd.renderTargetIDs.gBufferNormalMaterialID, pixel, 0).r,
		gbufferNormal, gbufferMetal, gbufferShadingModel);

	if (dot(gbufferNormal, s.geoNormal) < RT_REFLECT_GBUFFER_MIN_NORMAL_COS)
		return false;

	vec4 albedoRough = SampleTextureFetch(sd.renderTargetIDs.gBufferAlbedoRoughID, pixel, 0);

	// Material resolve stores sqrt(albedo) as a precision encoding.
	vec3 gbufferAlbedo = albedoRough.rgb * albedoRough.rgb;

	s.albedo    = RT_REFLECT_GBUFFER_ALBEDO_SRGB ? sRGBToLinear(gbufferAlbedo) : gbufferAlbedo;
	s.roughness = albedoRough.a * albedoRough.a;
	s.metallic  = gbufferMetal;
	s.normal    = gbufferNormal;

	return true;
}

// Bounce 0 keeps the single-pass seed; later bounces start a decorrelated stream instead of
// carrying 32 bits of RNG state through the path buffer.
uint rtReflectPathSeed(ivec2 px, uint frameIndex, uint bounce)
{
	uint seed = rtReflectShadeSeed(px, frameIndex);
	return bounce == 0u ? seed : seed ^ wpHash(bounce * 0x9E3779B9u);
}

uint rtReflectWaveCount()
{
	return max(rp.maxBounces, 1u);
}

// ==================
// === Path state ===
// ==================

struct RTReflectPath
{
	vec3  origin;
	vec3  direction;
	vec3  radiance;
	vec3  throughput;
	float pathRough;
	float pathDist;
	float firstHitT;
	float primaryRoughness;  // primary.roughness, the value NRD packing expects
	float primaryViewZ;
	uint  bounce;
	ivec2 pixel;
};

RTReflectPath rtReflectPathEmpty()
{
	RTReflectPath path;
	path.origin           = vec3(0.0);
	path.direction        = vec3(0.0, 0.0, 1.0);
	path.radiance         = vec3(0.0);
	path.throughput       = vec3(0.0);
	path.pathRough        = 1.0;
	path.pathDist         = 0.0;
	path.firstHitT        = 0.0;
	path.primaryRoughness = 1.0;
	path.primaryViewZ     = 0.0;
	path.bounce           = 0u;
	path.pixel            = ivec2(0);
	return path;
}

RTReflectPath rtReflectPathBegin(ivec2 px, RTReflectPrimary primary)
{
	RTReflectPath path;
	path.origin           = primary.rayOrigin;
	path.direction        = primary.direction;
	path.radiance         = vec3(0.0);
	path.throughput       = vec3(1.0);
	path.pathRough        = primary.roughness;
	path.pathDist         = primary.viewDistance;
	path.firstHitT        = rp.shadow.rayTMax;
	path.primaryRoughness = primary.roughness;
	path.primaryViewZ     = primary.viewZ;
	path.bounce           = 0u;
	path.pixel            = px;
	return path;
}

// 14 uints:
//   0-2 origin, 3 pixel, 4 direction (oct unorm16x2), 5-7 radiance,
//   8 throughput.rg (half2), 9 throughput.b (half) | bounce << 16,
//   10 firstHitT, 11 pathDist, 12 pathRough | primaryRoughness (unorm16x2), 13 primaryViewZ
void rtReflectStorePath(RTHitQueueBuffer queue, uint capacity, uint pathID, RTReflectPath path)
{
	uint base = rtHitPathStateBase(capacity) + pathID * RT_REFLECT_PATH_UINTS;

	queue.data[base + 0u]  = floatBitsToUint(path.origin.x);
	queue.data[base + 1u]  = floatBitsToUint(path.origin.y);
	queue.data[base + 2u]  = floatBitsToUint(path.origin.z);
	queue.data[base + 3u]  = rtPackPixel(uvec2(path.pixel));
	queue.data[base + 4u]  = packUnorm2x16(octEncode(path.direction));
	queue.data[base + 5u]  = floatBitsToUint(path.radiance.x);
	queue.data[base + 6u]  = floatBitsToUint(path.radiance.y);
	queue.data[base + 7u]  = floatBitsToUint(path.radiance.z);
	queue.data[base + 8u]  = packHalf2x16(path.throughput.rg);
	queue.data[base + 9u]  = (packHalf2x16(vec2(path.throughput.b, 0.0)) & 0xFFFFu) | (path.bounce << 16u);
	queue.data[base + 10u] = floatBitsToUint(path.firstHitT);
	queue.data[base + 11u] = floatBitsToUint(path.pathDist);
	queue.data[base + 12u] = packUnorm2x16(vec2(path.pathRough, path.primaryRoughness));
	queue.data[base + 13u] = floatBitsToUint(path.primaryViewZ);
}

RTReflectPath rtReflectLoadPath(RTHitQueueBuffer queue, uint capacity, uint pathID)
{
	uint base = rtHitPathStateBase(capacity) + pathID * RT_REFLECT_PATH_UINTS;

	uint throughputBlueBounce = queue.data[base + 9u];
	vec2 roughnessPair        = unpackUnorm2x16(queue.data[base + 12u]);

	RTReflectPath path;
	path.origin = vec3(
		uintBitsToFloat(queue.data[base + 0u]),
		uintBitsToFloat(queue.data[base + 1u]),
		uintBitsToFloat(queue.data[base + 2u]));
	path.pixel     = ivec2(rtUnpackPixel(queue.data[base + 3u]));
	path.direction = octDecode(unpackUnorm2x16(queue.data[base + 4u]) * 2.0 - 1.0);
	path.radiance  = vec3(
		uintBitsToFloat(queue.data[base + 5u]),
		uintBitsToFloat(queue.data[base + 6u]),
		uintBitsToFloat(queue.data[base + 7u]));
	path.throughput = vec3(
		unpackHalf2x16(queue.data[base + 8u]),
		unpackHalf2x16(throughputBlueBounce & 0xFFFFu).x);
	path.bounce           = throughputBlueBounce >> 16u;
	path.firstHitT        = uintBitsToFloat(queue.data[base + 10u]);
	path.pathDist         = uintBitsToFloat(queue.data[base + 11u]);
	path.pathRough        = roughnessPair.x;
	path.primaryRoughness = roughnessPair.y;
	path.primaryViewZ     = uintBitsToFloat(queue.data[base + 13u]);
	return path;
}

void rtReflectFinishPath(RTReflectPath path)
{
	imageStore(uRadiance, path.pixel,
		rtReflectPackOutput(path.radiance, path.firstHitT, path.primaryViewZ, path.primaryRoughness));
}

#endif
