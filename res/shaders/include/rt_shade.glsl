#ifndef RT_SHADE_GLSL
#define RT_SHADE_GLSL

#extension GL_GOOGLE_include_directive : require

#include "lighting.glsl"
#include "rt_params.glsl"
#include "gi_shadow.glsl"

float rtMaxComp(vec3 v)
{
	return max(v.r, max(v.g, v.b));
}

float rtRandom(inout uint state)
{
	state = state * 747796405u + 2891336453u;
	uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
	word = (word >> 22u) ^ word;
	return float(word >> 8u) / 16777216.0;
}

vec3 rtCosineLocal(vec2 xi)
{
	float phi      = TWO_PI * xi.x;
	float sinTheta = sqrt(xi.y);
	float cosTheta = sqrt(1.0 - xi.y);

	return vec3(cos(phi) * sinTheta, sin(phi) * sinTheta, cosTheta);
}

vec3 rtSampleSky(vec3 dir, float pathRough, uint skyboxID)
{
	vec3 sky = atmosphereSkyRadiance(dir);

	float sunWeight =
		1.0 - smoothstep(0.05, 0.25, pathRough);

	vec3 sun =
		atmosphereSunDiscRadiance(dir) * sunWeight;

	return sky + sun;
}

// Closed-world visibility for GI hits: no back-face culling (a hit inside a single-sided
// shell must see the shell from behind) and alpha-tested casters as solid cards.
float rtVisibleGI(vec3 origin, vec3 direction, float tMin, float tMax)
{
	if (tMax <= tMin) return 1.0;

	rayQueryEXT rayQuery;
	rayQueryInitializeEXT(rayQuery, sceneTLAS,
		gl_RayFlagsOpaqueEXT | gl_RayFlagsTerminateOnFirstHitEXT,
		RT_MASK_SHADOW_CASTERS,
		origin, tMin, direction, tMax);

	while (rayQueryProceedEXT(rayQuery)) {}

	return rayQueryGetIntersectionTypeEXT(rayQuery, true) == gl_RayQueryCommittedIntersectionNoneEXT
		? 1.0 : 0.0;
}

// =========================
// === Local light RIS ===
// =========================

// Resampled importance sampling over the active light list with one shadow ray for the
// selected light. Contributions below shadowSkipLuminance (exposed, after contributionScale)
// skip the shadow ray and return unshadowed.
vec3 rtSampleLocalLights(
	Surface hs,
	uint candidateCount,
	vec3 shadowOrigin,
	float shadowTMin,
	bool includeSpecular,
	float contributionScale,
	float shadowSkipLuminance,
	inout uint rngState)
{
	SceneData    sd    = getSceneData();
	DebugToggles debug = getDebugToggles();

	uint lightCount = debug.activeLightCount;

	if (lightCount == 0u || candidateCount == 0u)
		return vec3(0.0);

	LightBuffer lightBuf = getLightBuffer();

	vec3  selectedRadiance = vec3(0.0);
	vec3  selectedPosition = vec3(0.0);
	float selectedRadius   = 0.0;
	float selectedTarget   = 0.0;
	float weightSum        = 0.0;

	for (uint candidate = 0u; candidate < candidateCount; ++candidate)
	{
		uint lightIndex = min(
			uint(rtRandom(rngState) * float(lightCount)),
			lightCount - 1u);

		LocalLight light = lightBuf.lights[lightIndex];

		if ((light.flags & (LIGHT_FLAG_FLASHLIGHT_OFF | LIGHT_FLAG_MASK_ONLY)) != 0u) continue;

		vec3 toLight = light.position - hs.worldPos;
		if (dot(toLight, toLight) > light.radius * light.radius) continue;

		LightSample ls = evaluateLocalLight(light, hs, sd.cameraPos.xyz);
		if (ls.NdotL <= 0.0) continue;

		vec3 candidateRadiance = includeSpecular
			? ls.diffuse + ls.specular
			: ls.diffuse;

		float target = dot(candidateRadiance, vec3(0.2126, 0.7152, 0.0722));
		if (target <= 0.0) continue;

		weightSum += target;

		if (rtRandom(rngState) * weightSum < target)
		{
			selectedRadiance = candidateRadiance;
			selectedPosition = light.position;
			selectedRadius   = light.sourceRadius;
			selectedTarget   = target;
		}
	}

	if (selectedTarget <= 0.0)
		return vec3(0.0);

	vec3 estimate = selectedRadiance *
		(weightSum * float(lightCount) / (selectedTarget * float(candidateCount)));

	float visibleLuminance =
		dot(estimate, vec3(0.2126, 0.7152, 0.0722)) * contributionScale;

	if (visibleLuminance < shadowSkipLuminance)
		return estimate;

	vec3  toSelected       = selectedPosition - shadowOrigin;
	float selectedDistance = length(toSelected);

	float visibility = rtVisibleGI(
		shadowOrigin,
		toSelected / max(selectedDistance, 1e-6),
		shadowTMin,
		max(selectedDistance - max(selectedRadius, 0.01), shadowTMin));

	return estimate * visibility;
}

vec3 rtSampleLocalLightsDiffuse(
	Surface hs,
	uint candidateCount,
	vec3 shadowOrigin,
	float shadowTMin,
	inout uint rngState)
{
	return rtSampleLocalLights(hs, candidateCount, shadowOrigin, shadowTMin, false, 1.0, 0.0, rngState);
}

// ====================
// === Diffuse GI ===
// ====================

const uint RT_GI_HIT_PROBE = 0u;
const uint RT_GI_HIT_PIXEL = 1u;

const float RT_GI_PROBE_ORIGIN_BIAS   = 0.10;
const float RT_GI_PIXEL_NORMAL_BIAS   = 0.075;
const float RT_GI_PIXEL_CAMERA_BIAS   = 0.15;
const float RT_GI_HIT_MIN_WEIGHT      = 0.3;
const float RT_GI_PROBE_LEAK_BIAS     = 0.75;
const bool  RT_GI_PROBE_HIT_OCCLUSION = false;

const float RT_GI_PIXEL_SUN_CONTACT_LENGTH = 1.0;  // metres traced after the GI shadow map says lit
const float RT_GI_PIXEL_SUN_LEAK_BIAS      = 0.5;
const float RT_GI_SKY_RAY_SPACINGS         = 2.0;  // fallback sky ray length in covering probe spacings


float rtGILeakFilter(float visibility, float bias)
{
	return saturate((visibility - bias) / (1.0 - bias));
}

float rtGIHitDistanceOcclusion(float hitDistance, float spacing)
{
	return saturate((hitDistance - 0.5 * spacing) / max(0.5 * spacing, 1e-4));
}

vec3 rtShadeDiffuseGI(
	HitSurface s,
	vec3 rayDir,
	float hitDistance,
	RTShadeParams p,
	float probeFeedback,
	uint hitMode,
	inout uint rngState)
{
	SceneData sd = getSceneData();

	vec3 V = -rayDir;

	vec3 facingGeoNormal     = giShadowFacingNormal(s.geoNormal, rayDir);
	vec3 facingShadingNormal = dot(s.normal, facingGeoNormal) < 0.0 ? -s.normal : s.normal;

	Surface hs = makeSurface(
		s.position, facingShadingNormal, s.position + V,
		s.albedo, s.metallic, s.roughness, s.mat, p.brdfID);

	bool pixelHit = hitMode == RT_GI_HIT_PIXEL;

	// Rule: emission never enters the world probe cache. Emitters reach GI only through per-pixel near-field rays.
	vec3 radiance = pixelHit ? s.emissive : vec3(0.0);

	float bias = rtSurfaceBias(
		p.shadow,
		distance(sd.cameraPos.xyz, s.position));

	vec3 shadowOrigin = s.position + facingGeoNormal * bias;

	vec3 L = p.shadow.sunDirectionWS.xyz;
	LightSample sun = evaluateDirectional(hs, L, atmosphereSunAtWorld(s.position));

	if (sun.NdotL > 0.0)
	{
		float mapVisibility = giShadowVisibility(s.position, facingGeoNormal, L);
		float sunVisibility = 0.0;

		if (mapVisibility < 0.0)
		{
			sunVisibility = rtVisibleGI(shadowOrigin, L, p.shadow.rayTMin, p.shadow.rayTMax);
		}
		else if (pixelHit)
		{
			// Map resolves distant occluders; a short ray restores contact detail below the map's texel size.
			sunVisibility = rtGILeakFilter(mapVisibility, RT_GI_PIXEL_SUN_LEAK_BIAS);

			if (sunVisibility > 0.0)
			{
				sunVisibility *= rtVisibleGI(
					shadowOrigin, L, p.shadow.rayTMin,
					min(p.shadow.rayTMax, RT_GI_PIXEL_SUN_CONTACT_LENGTH));
			}
		}
		else
		{
			sunVisibility = rtGILeakFilter(mapVisibility, RT_GI_PROBE_LEAK_BIAS);
		}

		radiance += sun.diffuse * sunVisibility;
	}

	radiance += rtSampleLocalLightsDiffuse(
		hs, p.maxLights, shadowOrigin, p.shadow.rayTMin, rngState);

	WPSampleParams sampleParams = wpDefaultSampleParams();
	sampleParams.minWeightSum = RT_GI_HIT_MIN_WEIGHT;

	if (pixelHit)
	{
		sampleParams.normalBiasScale = RT_GI_PIXEL_NORMAL_BIAS;
		sampleParams.viewBiasScale   = RT_GI_PIXEL_CAMERA_BIAS;
		sampleParams.viewPoint       = s.position - rayDir * hitDistance;
		sampleParams.ditherCascades  = true;
		sampleParams.cascadeRandom   = rtRandom(rngState);
	}
	else
	{
		sampleParams.viewBiasScale = RT_GI_PROBE_ORIGIN_BIAS;
		sampleParams.viewPoint     = s.position - rayDir * hitDistance;
	}

	WPLighting wp = wpSampleCascadesWith(s.position, hs.N, facingGeoNormal, false, sampleParams);

	float coveringSpacing = wpBlendedCoveringSpacing(s.position);

	// Probe sky and bounce are E / PI, normalized over the probes that passed visibility.
	float coverage = wp.valid ? clamp(wp.coverage, 0.0, 1.0) : 0.0;
	float skyTrust = coverage;

	if (pixelHit || RT_GI_PROBE_HIT_OCCLUSION)
	{
		skyTrust *= rtGIHitDistanceOcclusion(hitDistance, coveringSpacing);
	}

	vec3 probeSky    = max(wp.sky, vec3(0.0)) * skyTrust;
	vec3 probeBounce = wp.valid ? max(wp.bounce, vec3(0.0)) : vec3(0.0);

	vec3 skyFallback = vec3(0.0);

	if (skyTrust < 0.999)
	{
		vec3 skyDirection = normalize(
			buildTBN(hs.N) * rtCosineLocal(vec2(rtRandom(rngState), rtRandom(rngState))));

		if (dot(skyDirection, facingGeoNormal) > 0.0)
		{
			// The ray only has to resolve occlusion the probes cannot (under ~1 spacing).
			// Past its end, the probes' sky visibility carries the far field.
			float skyRayLength = wp.valid
				? min(p.shadow.rayTMax, coveringSpacing * RT_GI_SKY_RAY_SPACINGS)
				: p.shadow.rayTMax;

			float farSkyVisibility = wp.valid
				? clamp(wp.skyVisibility, 0.0, 1.0)
				: 1.0;

			skyFallback =
				rtSampleSky(skyDirection, 1.0, 0u) *
				farSkyVisibility *
				rtVisibleGI(shadowOrigin, skyDirection, p.shadow.rayTMin, skyRayLength);
		}
	}

	vec3 incomingSky = probeSky + skyFallback * (1.0 - skyTrust);

	// probeFeedback scales only the recursive bounce; sky occlusion stays physical.
	vec3 incomingDiffuse = incomingSky + probeBounce * probeFeedback;

	radiance += hs.kD * hs.diffuseAlbedo * incomingDiffuse;

	return radiance;
}

// =================================
// === Reflection terminal hits ===
// =================================

const float RT_REFLECT_MIRROR_CONE_ROUGHNESS = 0.05;
const float RT_REFLECT_ALPHA_SOLID_ROUGHNESS = 0.2;
const float RT_REFLECT_SHADOW_MAP_ROUGHNESS  = 0.35;
const float RT_REFLECT_SHADOW_MAP_LEAK_BIAS  = 0.5;

const float RT_REFLECT_LOCAL_SHADOW_SKIP_LUMINANCE = 0.01;
const float RT_TERMINAL_SKY_SPECULAR_SCALE         = 0.5;

// Blurry paths and secondary bounces use the GI shadow map where it has a valid, current tile.
// Everything else traces one ray with no back-face culling: a hit inside a single-sided shell must
// see the shell from behind. Opaque geometry commits in hardware; alpha-tested candidates are
// tested on sharp paths and treated as solid cards on blurry ones.
float rtReflectSunVisibility(
	vec3 position,
	vec3 facingNormal,
	vec3 shadowOrigin,
	RTShadowParams shadow,
	vec2 sunNoise,
	float pathRough,
	uint bounce)
{
	vec3 centerDirection = shadow.sunDirectionWS.xyz;

	if (bounce > 0u || pathRough > RT_REFLECT_SHADOW_MAP_ROUGHNESS)
	{
		float mapVisibility = giShadowVisibility(position, facingNormal, centerDirection);

		if (mapVisibility >= 0.0)
			return rtGILeakFilter(mapVisibility, RT_REFLECT_SHADOW_MAP_LEAK_BIAS);
	}

	vec3 L = centerDirection;

	if (pathRough > RT_REFLECT_MIRROR_CONE_ROUGHNESS)
	{
		float phi        = TWO_PI * sunNoise.x;
		float coneRadius = TAN_SUN_ANGULAR_RADIUS * sqrt(sunNoise.y);

		L = normalize(
			centerDirection +
			shadow.sunTangentWS.xyz   * (coneRadius * cos(phi)) +
			shadow.sunBitangentWS.xyz * (coneRadius * sin(phi)));
	}

	bool alphaAsSolid = pathRough > RT_REFLECT_ALPHA_SOLID_ROUGHNESS;

	rayQueryEXT rayQuery;
	rayQueryInitializeEXT(rayQuery, sceneTLAS,
		gl_RayFlagsTerminateOnFirstHitEXT |
		(alphaAsSolid ? gl_RayFlagsOpaqueEXT : gl_RayFlagsNoneEXT),
		RT_MASK_SHADOW_CASTERS,
		shadowOrigin, shadow.rayTMin, L, shadow.rayTMax);

	while (rayQueryProceedEXT(rayQuery))
	{
		if (rtAlphaTestPasses(
				rayQueryGetIntersectionInstanceCustomIndexEXT(rayQuery, false),
				rayQueryGetIntersectionPrimitiveIndexEXT(rayQuery, false),
				rayQueryGetIntersectionBarycentricsEXT(rayQuery, false),
				shadow.sunBitangentWS.w))
			rayQueryConfirmIntersectionEXT(rayQuery);
	}

	return rayQueryGetIntersectionTypeEXT(rayQuery, true) == gl_RayQueryCommittedIntersectionNoneEXT
		? 1.0 : 0.0;
}

vec3 rtShadeAnalyticSampled(
	HitSurface s,
	vec3 rayDir,
	float hitDistance,
	RTShadeParams p,
	vec2 sunNoise,
	float pathRough,
	uint bounce,
	float contributionScale,
	inout uint rngState)
{
	SceneData sd = getSceneData();

	vec3 V = -rayDir;

	vec3 facingNormal        = giShadowFacingNormal(s.geoNormal, rayDir);
	vec3 facingShadingNormal = dot(s.normal, facingNormal) < 0.0 ? -s.normal : s.normal;

	Surface hs = makeSurface(
		s.position, facingShadingNormal, s.position + V,
		s.albedo, s.metallic, s.roughness, s.mat, p.brdfID);

	float bias = rtSurfaceBias(
		p.shadow,
		distance(sd.cameraPos.xyz, s.position));

	vec3 shadowOrigin = s.position + facingNormal * bias;

	vec3 L        = p.shadow.sunDirectionWS.xyz;
	vec3 sunColor = atmosphereSunAtWorld(s.position);

	LightSample sun = evaluateDirectional(hs, L, sunColor);

	vec3 direct = vec3(0.0);

	if (sun.NdotL > 0.0)
	{
		float sunVisibility = rtReflectSunVisibility(
			s.position, facingNormal, shadowOrigin,
			p.shadow, sunNoise, pathRough, bounce);

		direct =
			(sun.diffuse + sun.specular) *
			sunVisibility;
	}

	uint localCandidates = bounce > 0u ? min(p.maxLights, 1u) : p.maxLights;

	vec3 local = rtSampleLocalLights(
		hs, localCandidates, shadowOrigin, p.shadow.rayTMin, true,
		contributionScale, RT_REFLECT_LOCAL_SHADOW_SKIP_LUMINANCE, rngState);

	vec3 R = reflect(-hs.V, hs.N);

	// One probe gather, biased toward the ray origin with the RTGI pixel-hit rules.
	// No cascade dither and no 1-spp sky ray: nothing behind a reflection averages that noise.
	WPSampleParams sampleParams = wpDefaultSampleParams();
	sampleParams.skyVisibilityDirection = R;
	sampleParams.minWeightSum           = RT_GI_HIT_MIN_WEIGHT;
	sampleParams.normalBiasScale        = RT_GI_PIXEL_NORMAL_BIAS;
	sampleParams.viewBiasScale          = RT_GI_PIXEL_CAMERA_BIAS;
	sampleParams.viewPoint              = s.position - rayDir * hitDistance;

	WPLighting wp = wpSampleCascadesWith(s.position, hs.N, facingNormal, false, sampleParams);

	float probeCoverage = wp.valid ? clamp(wp.coverage, 0.0, 1.0) : 0.0;

	// Probes cannot resolve occlusion closer than about half their spacing.
	float skyTrust =
		probeCoverage *
		rtGIHitDistanceOcclusion(hitDistance, wpBlendedCoveringSpacing(s.position));

	// Probe sky and bounce are already in E / PI units.
	vec3 sky         = max(wp.sky, vec3(0.0)) * skyTrust;
	vec3 bounceLight = wp.valid ? max(wp.bounce, vec3(0.0)) : vec3(0.0);

	vec3 ambientDiffuse =
		hs.kD *
		hs.diffuseAlbedo *
		(sky + bounceLight);

	float skyVis  = clamp(wp.skyVisibility, 0.0, 1.0) * skyTrust;
	float horizon = clamp(1.0 + dot(R, facingNormal), 0.0, 1.0);

	skyVis *= horizon * horizon;

	vec3 atmosphereSpecular = sampleAtmosphereSpecular(
		hs.V,
		hs.N,
		hs.rough,
		hs.F0,
		hs.brdf);

	vec3 ambientSpecular =
		atmosphereSpecular *
		hs.multiScatter *
		skyVis *
		RT_TERMINAL_SKY_SPECULAR_SCALE;

	return direct
		+ local
		+ (ambientDiffuse + ambientSpecular) * p.ambientScale
		+ s.emissive;
}

// Callers without per-pixel noise get the cheapest path: shadow map where valid, solid alpha, one light candidate.
vec3 rtShadeAnalytic(HitSurface s, vec3 rayDir, RTShadeParams p)
{
	uint rngState =
		wpHash(floatBitsToUint(s.position.x)) ^
		wpHash(floatBitsToUint(s.position.y) * 0x9E3779B9u) ^
		wpHash(floatBitsToUint(s.position.z) * 0x85EBCA6Bu);

	return rtShadeAnalyticSampled(s, rayDir, p.shadow.rayTMax, p, vec2(0.0), 1.0, 1u, 1.0, rngState);
}

#endif
