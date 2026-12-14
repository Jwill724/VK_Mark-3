#ifndef REFLECT_COMMON_GLSL
#define REFLECT_COMMON_GLSL

#extension GL_GOOGLE_include_directive : require

#include "nrd_common.glsl"
#include "depth.glsl"
#include "rt_shade.glsl"

// Dispatch split (all half resolution):
//   reflect_classify.comp     reflective pixels -> RT_RAY_SLOT_REFLECT_SCREEN (screen-eligible)
//                                               -> RT_RAY_SLOT_REFLECT        (everything else)
//   reflect_screen_trace.comp indirect over REFLECT_SCREEN: confident hits write radiance,
//                             misses append to RT_RAY_SLOT_REFLECT
//   rt_reflect_trace.comp     indirect over REFLECT: BVH bounce loop only
// Both slots share rayCapacity (half-res pixel count).

layout(push_constant) uniform ReflectPush
{
	vec2 halfResSize;
	vec2 halfResTexel;

	RTShadowParams shadow;

	float reflectRoughnessCutoff;
	float roughnessFadeStart;
	float ambientScale;
	float bounceRoughnessCutoff;

	uint  noiseIndex;
	uint  hilbertLutID;
	uint  skyboxID;
	uint  brdfID;

	uint  specularID;
	uint  maxBounces;
	uint  maxReflectLights;
	uint  rayCapacity;      // per slot, REFLECT and REFLECT_SCREEN

	uint  rayBase;          // RT_RAY_SLOT_REFLECT
	float shadowSkipThreshold;
	uint  flags;
	uint  screenRayBase;    // RT_RAY_SLOT_REFLECT_SCREEN

	float screenMaxRoughness;
	float screenRoughnessFade;
	float screenHitRoughnessMin;
	float screenHitRoughnessMinMetal;

	float screenHitRoughnessFade;
	float screenViewAgreementCos;
	float screenEdgeFadePixels;
	float screenMaxDistance;

	float screenThickness;
	float screenThicknessPerMeter;
	float screenReprojTolerance;
	float screenMinFacing;

	uint  screenCoarseSteps;
	uint  screenFineBudget;
	float screenCoarsePixels;
	float screenStartPixels;
} rp;

const uint REFLECT_FLAG_SCREEN_TRACE  = 1u;
const uint REFLECT_FLAG_EMISSION_TAIL = 2u;

// Probability that a primary pixel takes the screen stage. Fades to RT-only over
// [screenMaxRoughness - screenRoughnessFade, screenMaxRoughness] instead of a hard switch.
float rtReflectScreenPrimaryWeight(float roughness)
{
	float fadeStart = rp.screenMaxRoughness - rp.screenRoughnessFade;

	if (roughness <= fadeStart)
		return 1.0;

	if (roughness >= rp.screenMaxRoughness)
		return 0.0;

	return 1.0 - smoothstep(fadeStart, rp.screenMaxRoughness, roughness);
}

const uint RT_REFLECT_SAMPLE_RETRIES = 4u;

const float RT_REFLECT_MAX_EXPOSED_LUMINANCE_SMOOTH = 4096.0;
const float RT_REFLECT_MAX_EXPOSED_LUMINANCE_ROUGH  = 16.0;

RTShadeParams rtReflectParamsFromPush()
{
	RTShadeParams p;
	p.shadow       = rp.shadow;
	p.ambientScale = rp.ambientScale;
	p.skyboxID     = rp.skyboxID;
	p.brdfID       = rp.brdfID;
	p.specularID   = rp.specularID;
	p.maxLights    = rp.maxReflectLights;
	p.shadowSkipThreshold = rp.shadowSkipThreshold;
	return p;
}

bool rtReflectScreenTraceEnabled()
{
	return (rp.flags & REFLECT_FLAG_SCREEN_TRACE) != 0u && getSceneData().temporal.y != 0u;
}

// Retries below-horizon VNDF samples, then falls back to the mirror direction,
// so NRD never receives a black zero-distance sample at grazing angles.
vec3 rtReflectSampleDirection(vec3 N, vec3 V, float alpha, ivec2 px, uint frameIndex)
{
	mat3 TBN    = buildTBN(N);
	vec3 localV = normalize(V * TBN);

	for (uint attempt = 0u; attempt < RT_REFLECT_SAMPLE_RETRIES; ++attempt)
	{
		ivec2 attemptOffset = ivec2(int(attempt) * 13, int(attempt) * 29);

		vec2 xi = rtNoise(px + attemptOffset, rp.hilbertLutID, frameIndex, RT_NOISE_OFFSET_REFLECTION);
		vec3 H  = TBN * sampleGGXVNDF(localV, alpha, xi);
		vec3 L  = reflect(-V, H);

		if (dot(N, L) > 0.0)
			return L;
	}

	vec3 mirror = reflect(-V, N);
	float below = dot(N, mirror);

	return below > 0.0
		? mirror
		: normalize(mirror - N * (2.0 * below - 1e-3));
}

// The screen and RT stages must rebuild the exact same primary and ray direction for a pixel,
// so both go through this one function.
struct RTReflectPrimary
{
	vec3  position;
	vec3  normal;
	vec3  view;
	vec3  direction;
	vec3  rayOrigin;
	float viewZ;
	float viewDistance;
	float roughness;
	float alpha;
};

RTReflectPrimary rtReflectLoadPrimary(
	ivec2 px,
	sampler2D depthTexture,
	sampler2D roughnessTexture,
	usampler2D normalTexture,
	SceneData sd)
{
	RTReflectPrimary primary;

	vec2 uv = (vec2(px) + 0.5) * rp.halfResTexel;

	float depth = textureLod(depthTexture, uv, 0.0).r;

	primary.roughness = textureLod(roughnessTexture, uv, 0.0).r;
	primary.alpha     = max(primary.roughness * primary.roughness, 1e-3);
	primary.normal    = unpackGBufferNormal(textureLod(normalTexture, uv, 0.0).r);

	ViewReconstructResult vr = reconstructWorldPosFromDepth(uv, depth, sd.invProj, sd.invView);

	primary.position = vr.pos;
	primary.viewZ    = vr.viewDepth;

	vec3 toCamera        = sd.cameraPos.xyz - primary.position;
	primary.viewDistance = length(toCamera);
	primary.view         = toCamera / max(primary.viewDistance, 1e-6);

	primary.direction = rtReflectSampleDirection(
		primary.normal, primary.view, primary.alpha, px, sd.temporal.x);

	primary.rayOrigin = primary.position +
		primary.normal * rtSurfaceBias(rp.shadow, primary.viewDistance);

	return primary;
}

uint rtReflectShadeSeed(ivec2 px, uint frameIndex)
{
	return
		wpHash(uint(px.x) | (uint(px.y) << 16u)) ^
		wpHash(frameIndex * 0x27D4EB2Du);
}

vec3 rtReflectClampRadiance(vec3 radiance, float roughness, float preExposure)
{
	float maxExposedLuminance = mix(
		RT_REFLECT_MAX_EXPOSED_LUMINANCE_SMOOTH,
		RT_REFLECT_MAX_EXPOSED_LUMINANCE_ROUGH,
		smoothstep(0.1, 0.5, roughness));

	float exposedLuminance = dot(radiance, vec3(0.2126, 0.7152, 0.0722)) * preExposure;

	return exposedLuminance > maxExposedLuminance
		? radiance * (maxExposedLuminance / exposedLuminance)
		: radiance;
}

vec3 rtReflectCompressRadiance(vec3 radiance, float exponent)
{
	float maxComponent = max(max(radiance.r, radiance.g), max(radiance.b, 1e-7));
	return radiance * pow(maxComponent, exponent - 1.0);
}

// Shared output contract for the screen and RT stages: one NRD signal, true first-hit distance.
vec4 rtReflectPackOutput(vec3 radiance, float firstHitT, float viewZ, float roughness)
{
	float preExposure = getPreExposure();

	radiance = rtReflectClampRadiance(radiance, roughness, preExposure);

	float normHitDist     = REBLUR_FrontEnd_GetNormHitDist(firstHitT, viewZ, roughness);
	vec3  denoiseRadiance = rtReflectCompressRadiance(radiance * preExposure, RT_REFLECT_DENOISE_COMPRESSION);

	return REBLUR_FrontEnd_PackRadianceAndNormHitDist(denoiseRadiance, normHitDist);
}

#endif
