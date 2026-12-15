#version 460

#extension GL_GOOGLE_include_directive    : require
#extension GL_ARB_separate_shader_objects : require

#include "../include/clustered.glsl"
#include "../include/nrd_common.glsl"
#include "../include/common.glsl"
#include "../include/textures.glsl"
#include "../include/world_probe_cache.glsl"
#include "../include/pbr.glsl"
#include "../include/depth.glsl"
#include "../include/shadow.glsl"
#include "../include/atmosphere_lighting.glsl"
#include "../include/lighting.glsl"
#include "../include/rt_shade.glsl"
#include "../include/rt_translucency.glsl"

layout(location = 0) in vec3 inColor;
layout(location = 1) in vec2 inUV;
layout(location = 2) in vec3 inWorldPos;
layout(location = 3) in vec4 inViewPos;
layout(location = 4) in vec3 inNormal;
layout(location = 5) in vec3 inTangent;
layout(location = 6) in float inTangentW;
layout(location = 7) flat in uint inMaterialID;
layout(location = 8) flat in uint inBHasNormalMap;
layout(location = 9) in vec4 inCurrClip;
layout(location = 10) in vec4 inPrevClip;
layout(location = 11) flat in uint  inInstanceFlags;
layout(location = 12) flat in float inWorldScale;

layout(location = 0) out vec4 outAccum;
layout(location = 1) out vec4 outReveal;    // rgb: 1 - transmittance, a: coverage; blend multiplies dst by (1 - src)
layout(location = 2) out vec2 outVelocity;

layout(set = PUSH_SET, binding = PUSH_BINDING_READ_1) uniform sampler2D uSceneDepth;
layout(set = PUSH_SET, binding = PUSH_BINDING_READ_2) uniform sampler2D uRefractionColor;
layout(set = PUSH_SET, binding = PUSH_BINDING_READ_3) uniform sampler2D uSceneVelocity;

layout(push_constant) uniform TransparentForwardPush
{
	RTShadowParams shadow;

	uint  specularID;
	uint  brdfID;
	uint  skyboxID;
	uint  shadowSTBNID;

	uint  flashlightShadowMapID;
	uint  flashlightCookieTexID;
	uint  maxReflectLights;
	uint  flags;

	float ambientScale;
	float shadowSkipThreshold;
	float oitDepthScale;
	float giIntensity;

	float refractionMaxLod;
	float pad0;
	float pad1;
	float pad2;
} pc;

const uint TRANSPARENT_FLAG_RAY_TRACING = 1u;

// Mirror ray below this, one GGX sample above, probe/sky fallback past the cutoff.
const float TRANSPARENT_REFLECT_MIRROR_ROUGHNESS = 0.05;
const float TRANSPARENT_REFLECT_FADE_START       = 0.25;
const float TRANSPARENT_REFLECT_MAX_ROUGHNESS    = 0.45;
const float TRANSPARENT_REFLECT_MIP_BIAS         = 0.0;

const float TRANSPARENT_REFRACTION_EDGE_FADE = 0.04;

// Work-skip thresholds. Both sit far below anything visible after tonemapping, so skipping changes
// no pixel: the sun ray is skipped where the unshadowed sun adds under this much pre-exposed
// radiance, and the reflection ray where the reflected share of the layer is under this weight.
const float TRANSPARENT_SUN_SKIP_RADIANCE   = 1e-4;
const float TRANSPARENT_REFLECT_SKIP_WEIGHT = 2e-3;

// Accumulation target is RGBA32F; this only guards against inf/NaN, not range.
const float TRANSPARENT_ACCUM_MAX = 1.0e7;

RTShadeParams transparentShadeParams()
{
	RTShadeParams params;
	params.shadow              = pc.shadow;
	params.ambientScale        = pc.ambientScale;
	params.skyboxID            = pc.skyboxID;
	params.brdfID              = pc.brdfID;
	params.specularID          = pc.specularID;
	params.maxLights           = pc.maxReflectLights;
	params.shadowSkipThreshold = pc.shadowSkipThreshold;
	return params;
}

// The SIGMA target holds the shadow of the opaque surface BEHIND this fragment, so transparents trace
// their own ray. Opaque blockers cut it to zero; other glass on the way tints it.
vec3 traceTransparentSunVisibility(vec3 worldPos, vec3 geometricNormalWS, vec3 sunDirection, vec2 sunNoise, float viewDistance)
{
	vec3 offsetNormal = dot(geometricNormalWS, sunDirection) >= 0.0
		? geometricNormalWS
		: -geometricNormalWS;

	vec3 origin = worldPos + offsetNormal * rtSurfaceBias(pc.shadow, viewDistance);

	vec3 rayDirection = rtSampleSunCone(sunDirection, TAN_SUN_ANGULAR_RADIUS, sunNoise);

	// One traversal for opaque, alpha-tested and translucent blockers.
	return rtSunVisibilityTranslucent(
		origin, rayDirection,
		pc.shadow.rayTMin, pc.shadow.rayTMax,
		pc.shadow.sunBitangentWS.w,
		DBG(translucentShadows));
}

// rgb = incident reflected radiance (absolute units), a = how much of the ambient specular it replaces.
vec4 traceTransparentReflection(
	Surface surf,
	vec3 worldPos,
	vec3 geometricNormalWS,
	float perceptualRough,
	vec2 fragCoord,
	uint frameNumber)
{
	float rtWeight = 1.0 - smoothstep(
		TRANSPARENT_REFLECT_FADE_START,
		TRANSPARENT_REFLECT_MAX_ROUGHNESS,
		perceptualRough);

	if (rtWeight <= 0.0)
		return vec4(0.0);

	vec3 direction = reflect(-surf.V, surf.N);

	if (perceptualRough > TRANSPARENT_REFLECT_MIRROR_ROUGHNESS)
	{
		float ggxAlpha = max(perceptualRough * perceptualRough, 2.25e-4);
		mat3  tbn      = buildTBN(surf.N);

		vec2 lobeNoise = sunShadowNoise(fragCoord + vec2(91.0, 23.0), frameNumber, pc.shadowSTBNID, false);

		vec3 halfVector = tbn * sampleGGXVNDF(normalize(surf.V * tbn), ggxAlpha, lobeNoise);
		vec3 sampled    = reflect(-surf.V, halfVector);

		if (dot(sampled, geometricNormalWS) > 0.0)
			direction = sampled;
	}

	if (dot(direction, geometricNormalWS) <= 0.0)
		return vec4(0.0);

	float viewDistance = distance(getSceneData().cameraPos.xyz, worldPos);
	vec3  origin       = worldPos + geometricNormalWS * rtSurfaceBias(pc.shadow, viewDistance);

	rayQueryEXT rayQuery;
	rayQueryInitializeEXT(rayQuery, sceneTLAS,
		gl_RayFlagsNoneEXT,
		RT_MASK_SHADOW_CASTERS,
		origin, pc.shadow.rayTMin, direction, pc.shadow.rayTMax);

	while (rayQueryProceedEXT(rayQuery))
	{
		if (rtAlphaTestPasses(
				rayQueryGetIntersectionInstanceCustomIndexEXT(rayQuery, false),
				rayQueryGetIntersectionPrimitiveIndexEXT(rayQuery, false),
				rayQueryGetIntersectionBarycentricsEXT(rayQuery, false),
				TRANSPARENT_REFLECT_MIP_BIAS))
			rayQueryConfirmIntersectionEXT(rayQuery);
	}

	if (rayQueryGetIntersectionTypeEXT(rayQuery, true) == gl_RayQueryCommittedIntersectionNoneEXT)
		return vec4(rtSampleSky(direction, perceptualRough, pc.skyboxID), rtWeight);

	uint  instanceID  = rayQueryGetIntersectionInstanceCustomIndexEXT(rayQuery, true);
	float hitDistance = rayQueryGetIntersectionTEXT(rayQuery, true);

	HitSurface hit = rtUnpackHit(
		instanceID,
		rayQueryGetIntersectionPrimitiveIndexEXT(rayQuery, true),
		rayQueryGetIntersectionBarycentricsEXT(rayQuery, true),
		hitDistance, origin, direction, TRANSPARENT_REFLECT_MIP_BIAS);

	bool hitDoubleSided =
		(getInstanceInputBuffer().instanceInputs[instanceID].flags & DOUBLE_SIDED) != 0u;

	// Inside a single-sided shell: nothing physical to reflect.
	if (!hit.frontFace && !hitDoubleSided && hit.mat.alphaCutoff <= 0.0)
		return vec4(vec3(0.0), rtWeight);

	uint rngState =
		wpHash(uint(fragCoord.x) * 1973u + uint(fragCoord.y) * 9277u + frameNumber * 26699u);

	vec2 sunNoise = sunShadowNoise(fragCoord + vec2(13.0, 71.0), frameNumber, pc.shadowSTBNID, false);

	vec3 radiance = rtShadeAnalyticSampled(
		hit, direction, hitDistance, transparentShadeParams(),
		sunNoise, perceptualRough, 0u, getPreExposure(), rngState);

	return vec4(max(radiance, vec3(0.0)), rtWeight);
}

struct RefractionSample
{
	vec3 color;      // pre-exposed, as stored by the capture
	vec2 velocity;   // motion of the background actually seen through the surface
};

// Exit point of the refracted ray through the volume, projected back to the screen (Khronos thickness
// model). Thin-walled surfaces pass straight through. Samples that land on something in front of the
// glass fall back to the straight-through pixel. Roughness and IOR pick the blur mip.
RefractionSample sampleRefraction(
	SceneData scene,
	vec3 worldPos,
	vec3 N,
	vec3 V,
	float ior,
	float perceptualRough,
	float thicknessWS,
	vec2 fragCoord)
{
	vec2 screenUV    = fragCoord * scene.renderPixelSizes.xy;
	vec2 refractedUV = screenUV;

	if (thicknessWS > 0.0)
	{
		vec3 refractedDirection = refract(-V, N, 1.0 / max(ior, 1.0));

		if (dot(refractedDirection, refractedDirection) < 1e-6)
			refractedDirection = -V;

		vec3 exitPos = worldPos + refractedDirection * thicknessWS;

		vec4 entryClip = scene.viewProj * vec4(worldPos, 1.0);
		vec4 exitClip  = scene.viewProj * vec4(exitPos, 1.0);

		if (exitClip.w > 0.0 && entryClip.w > 0.0)
			refractedUV = screenUV + (GetPrevUV(exitClip) - GetPrevUV(entryClip));
	}

	vec2  edgeDistance = min(refractedUV, vec2(1.0) - refractedUV);
	float edgeFade     = saturate(min(edgeDistance.x, edgeDistance.y) / TRANSPARENT_REFRACTION_EDGE_FADE);

	float sampleDepth = textureLod(uSceneDepth, clamp(refractedUV, vec2(0.0), vec2(1.0)), 0.0).r;
	bool  inFront     = sampleDepth > gl_FragCoord.z; // reversed-Z: the sample is between camera and glass

	float refractWeight = inFront ? 0.0 : edgeFade;
	vec2  finalUV       = mix(screenUV, refractedUV, refractWeight);

	float maxExtent = max(scene.renderExtentSize.x, scene.renderExtentSize.y);
	float lod = log2(maxExtent) * perceptualRough * saturate(ior * 2.0 - 2.0);
	lod = clamp(lod, 0.0, pc.refractionMaxLod);

	RefractionSample result;
	result.color    = textureLod(uRefractionColor, finalUV, lod).rgb;
	result.velocity = textureLod(uSceneVelocity, finalUV, 0.0).rg;
	return result;
}

// KHR_materials_dispersion: one refraction per channel, spread around the base IOR by 20 / Abbe number.
RefractionSample sampleDispersedRefraction(
	SceneData scene,
	vec3 worldPos,
	vec3 N,
	vec3 V,
	float ior,
	float dispersion,
	float perceptualRough,
	float thicknessWS,
	vec2 fragCoord)
{
	float halfSpread = (ior - 1.0) * 0.025 * dispersion;

	RefractionSample red   = sampleRefraction(scene, worldPos, N, V, ior - halfSpread, perceptualRough, thicknessWS, fragCoord);
	RefractionSample green = sampleRefraction(scene, worldPos, N, V, ior,              perceptualRough, thicknessWS, fragCoord);
	RefractionSample blue  = sampleRefraction(scene, worldPos, N, V, ior + halfSpread, perceptualRough, thicknessWS, fragCoord);

	RefractionSample result;
	result.color    = vec3(red.color.r, green.color.g, blue.color.b);
	result.velocity = green.velocity;
	return result;
}

vec3 sampleMappedNormal(uint normalTexID, float normalScale, vec3 geometricNormalWS, float faceSign)
{
	vec2 nxy = SampleTextureBiasTAA(normalTexID, inUV).rg * 2.0 - 1.0;
	nxy *= normalScale;
	float nz = sqrt(max(1.0 - dot(nxy, nxy), 0.0));
	vec3 normalTS = vec3(nxy, nz);
	vec3 T = normalize(inTangent - geometricNormalWS * dot(geometricNormalWS, inTangent));
	vec3 B = cross(geometricNormalWS, T) * inTangentW * faceSign;
	mat3 tbn = mat3(T, B, geometricNormalWS);
	return normalize(tbn * normalTS);
}

void main()
{
	// Closed volumes carry their full path length in the thickness term; back faces would attenuate twice.
	if (!gl_FrontFacing && (inInstanceFlags & DOUBLE_SIDED) == 0u)
		discard;

	Material mat = getMaterialBuffer().materials[inMaterialID];
	SceneData scene = getSceneData();
	const vec4 base = SampleTextureBiasTAA(mat.albedoID, inUV) * mat.colorFactor;
	float alpha = base.a;
	vec3 albedo = inColor * base.rgb;

	uint visibleLightCount = getVisibleLightCountBuffer().count;
	ClusteredData clusteredData = getClusteredData();
	DebugToggles debug = getDebugToggles();

	float viewDepth = -inViewPos.z;
	vec2 fragCoord = gl_FragCoord.xy;
	uint frameNumber = scene.temporal.x;
	bool rayTracing = (pc.flags & TRANSPARENT_FLAG_RAY_TRACING) != 0u;

	const float faceSign = gl_FrontFacing ? 1.0 : -1.0;
	const vec3 geometricNormalWS = normalize(inNormal) * faceSign;
	vec3 N = geometricNormalWS;

	if (inBHasNormalMap == 1u)
		N = sampleMappedNormal(mat.normalID, mat.normalScale, geometricNormalWS, faceSign);

	vec3 metalRough = SampleTextureBiasTAA(mat.metalRoughnessID, inUV).rgb;
	vec3 emissT = SampleTextureBiasTAA(mat.emissiveID, inUV).rgb;
	float rough = metalRough.g * mat.metalRoughFactors.y;
	float metal = metalRough.b * mat.metalRoughFactors.x;
	vec3 emissive = emissT * mat.emissiveColor * mat.emissiveStrength;

	Surface surf = makeSurfaceBase(inWorldPos, N, scene.cameraPos.xyz, albedo, metal, rough, mat, pc.brdfID);

	vec2 uvDdx = dFdx(inUV);
	vec2 uvDdy = dFdy(inUV);

	if ((mat.lobeFlags & MATERIAL_LOBE_TEXTURED) != 0u)
	{
		applyMaterialLobeTextures(surf, mat, inUV, uvDdx, uvDdy);

		// Without its own map the coat follows the interpolated geometry, not the base normal map.
		surf.clearcoatN = geometricNormalWS;
		if ((mat.lobeFlags & MATERIAL_LOBE_CLEARCOAT_NORMAL) != 0u)
			surf.clearcoatN = sampleMappedNormal(mat.clearcoatNormalID, 1.0, geometricNormalWS, faceSign);
	}

	finalizeSurfaceLobes(surf, pc.brdfID);
	vec3 sunColor = atmosphereSunAtWorld(inWorldPos);
	vec3 L = normalize(scene.sunlightDirection.xyz);

	WPLighting wp = sampleWorldProbesCachedSurface(inWorldPos, N, geometricNormalWS);
	float probeCoverage = wp.valid ? saturate(wp.coverage) : 0.0;

	// Probe sky + bounce are E / PI, the same quantity RTGI resolves for opaque pixels, so they go through
	// the same giRadiance slot with the same giIntensity. Outside the cache, fall back to the open sky
	// the fog path uses rather than to black.
	vec3 fallbackSky = max(getWPSpatialCacheInfo().fallbackSky.rgb, vec3(0.0));
	vec3 probeSky    = wp.valid ? max(wp.sky, vec3(0.0)) : vec3(0.0);
	vec3 probeBounce = wp.valid ? max(wp.bounce, vec3(0.0)) : vec3(0.0);

	vec3 indirectSky = mix(fallbackSky, probeSky, probeCoverage);
	vec3 giRadiance  = (indirectSky + probeBounce * probeCoverage) * pc.giIntensity;

	vec3 R = reflect(-surf.V, N);

	float horizon = saturate(
		1.0 + dot(R, geometricNormalWS));

	float skyVisibility = mix(1.0, saturate(wp.skyVisibility), probeCoverage);
	float skyVis = skyVisibility * horizon * horizon;

	// glTF transmission. alpha stays coverage (holes in the surface). Within the covered part, the
	// transmission share of the diffuse base becomes light refracted through the surface, tinted by base
	// color and volume attenuation and reduced by the reflected Fresnel share. Specular sits on top.
	float transmission = 0.0;

	if (mat.shadingModel == SHADING_MODEL_TRANSMISSION)
	{
		transmission = saturate(
			mat.transmissionFactor *
			SampleTextureBiasTAA(mat.transmissionID, inUV).r);
	}

	float preExposure = getPreExposure();

	LightSample sun = evaluateDirectional(surf, L, sunColor);

	// Unshadowed sun reaching the viewer from this layer. Smooth glass only has the narrow specular
	// lobe, so most glass pixels never need the sun ray at all.
	vec3 sunPotential   = (sun.diffuse * (1.0 - transmission) + sun.specular) * alpha;
	bool sunContributes =
		max(sunPotential.r, max(sunPotential.g, sunPotential.b)) * preExposure > TRANSPARENT_SUN_SKIP_RADIANCE;

	vec3 sunShadow = vec3(1.0);
	if (DBG(enableShadows) && sunContributes)
	{
		if (debug.sunShadowFilter == SUN_SHADOW_FILTER_RT)
		{
			// rtWeight is 1 everywhere unless the raster far field is on.
			float rtWeight = sunShadowRTWeight(viewDepth);

			vec3 rtShadow = vec3(1.0);
			if (rtWeight > 0.0 && rayTracing && DBG(transparentRTSunShadow))
			{
				rtShadow = traceTransparentSunVisibility(
					inWorldPos, geometricNormalWS, L,
					sunShadowNoise(fragCoord, frameNumber, pc.shadowSTBNID, false),
					viewDepth);
			}

			float rasterShadow = 1.0;
			if (rtWeight < 1.0 && !DBG(csmAtlasCached))
			{
				rasterShadow = sampleSunShadowCSM(
					inWorldPos, geometricNormalWS, L, viewDepth,
					fragCoord, SUN_SHADOW_FILTER_PCSS, false, pc.shadowSTBNID);
			}

			sunShadow = mix(vec3(rasterShadow), rtShadow, rtWeight);
		}
		else if (!DBG(csmAtlasCached))
		{
			sunShadow = vec3(sampleSunShadowCSM(
				inWorldPos, geometricNormalWS, L, viewDepth,
				fragCoord, debug.sunShadowFilter, false, pc.shadowSTBNID));
		}
	}

	vec3 diffuseLight  = sun.diffuse * sunShadow;
	vec3 specularLight = sun.specular * sunShadow;
	if (visibleLightCount > 0)
	{
		LightBuffer lightBuf = getLightBuffer();
		ClusterCounts countsBuf = getClusterCountsBuffer();
		ClusterOffsets offsetsBuf = getClusterOffsetsBuffer();
		ClusterLightIDs clusterLightIDsBuf = getClusterLightIDsBuffer();

		vec2 shadowNoise = sunShadowNoise(fragCoord, frameNumber, pc.shadowSTBNID, false);
		mat2 shadowHash  = phaseToRotation(shadowNoise.x * TWO_PI);

		ClusterGrid fragGrid = computeClusterGrid(
			gl_FragCoord.xy, viewDepth,
			uvec2(scene.renderExtentSize.xy),
			clusteredData.tileSizeX, clusteredData.tileSizeY,
			clusteredData.tileCountX, clusteredData.tileCountY,
			clusteredData.zSlices,
			scene.cameraClips.x, scene.cameraClips.y);

		uint count = min(countsBuf.counts[fragGrid.clusterIndex], clusteredData.maxLightsPerCluster);
		uint offset = offsetsBuf.offsets[fragGrid.clusterIndex];

		for (uint i = 0u; i < count; ++i)
		{
			LocalLight light = lightBuf.lights[clusterLightIDsBuf.lightIDs[offset + i]];
			const bool isFlashLight = (light.flags & LIGHT_FLAG_FLASHLIGHT) != 0u;
			const bool isFlashLightOff = (light.flags & LIGHT_FLAG_FLASHLIGHT_OFF) != 0u;
			if (isFlashLight && isFlashLightOff) continue;

			LightSample ls = evaluateLocalLight(light, surf, scene.cameraPos.xyz);
			if (ls.NdotL <= 0.0 && ls.transNdotL <= 0.0) continue;
			float atten = 1.0;

			if (isFlashLight && (light.flags & LIGHT_FLAG_CASTS_SPOT_SHADOW) != 0u)
			{
				vec2 flashUV;
				float flashZ;
				projectToLightSpace(inWorldPos, scene.flashlightVP, flashUV, flashZ);
				bool inUV = all(greaterThanEqual(flashUV, vec2(0.0)))
					&& all(lessThanEqual(flashUV, vec2(1.0)));
				if (inUV && flashZ >= 0.0 && flashZ <= 1.0)
				{
					float angleScale = 1.0 - saturate(ls.NdotL);
					float bias = MIN_SHADOW_BIAS * (0.25 + angleScale * 0.65);
					atten *= PCFPoissonLow(shadowHash, pc.flashlightShadowMapID,
						flashUV, flashZ, bias, FLASHLIGHT_TEXEL_SIZE);
				}
				atten *= inUV ? pow(SampleTexture(pc.flashlightCookieTexID, flashUV).r, 2.0) : 0.0;
			}
			diffuseLight  += ls.diffuse * atten;
			specularLight += ls.specular * atten;
		}
	}

	float reflectionWeight = maxComponent3(surf.specularAlbedo) + surf.clearcoatAlbedo;

	bool reflectionVisible = reflectionWeight * alpha > TRANSPARENT_REFLECT_SKIP_WEIGHT;

	vec4 tracedSpecular = vec4(0.0);
	if (rayTracing && DBG(transparentRTReflections) && reflectionVisible)
		tracedSpecular = traceTransparentReflection(surf, inWorldPos, geometricNormalWS, rough, fragCoord, frameNumber);

	vec3 ambientDiffuse;
	vec3 ambientSpecular;
	// Lobes the traced ray does not cover take the same incident light the opaque path uses, instead of
	// going black where the sky is occluded.
	evaluateAmbient(ambientDiffuse, ambientSpecular, surf, vec3(0.0), giRadiance, skyVis, tracedSpecular);

	diffuseLight  += ambientDiffuse;
	specularLight += ambientSpecular;

	// Transmission belongs to the base: the film replaces its Fresnel, sheen and coat sit on top of it.
	vec3 fresnel = mix(F_SchlickRoughness(surf.F0, surf.NdotV, surf.rough), surf.iridescenceFresnel, surf.iridescence);
	vec3 baseTransmit = (vec3(1.0) - fresnel) * (surf.sheenScaling * (1.0 - surf.clearcoatFresnel));

	float thicknessWS = 0.0;
	vec3  throughTint = albedo;

	if (transmission > 0.0)
	{
		// KHR_materials_volume: thickness is in mesh space (G channel), so it scales with the instance.
		thicknessWS =
			mat.thicknessFactor *
			SampleTextureBiasTAA(mat.thicknessID, inUV).g *
			inWorldScale;

		throughTint *= rtVolumeAttenuation(mat, thicknessWS);
	}

	vec2 currNdc = inCurrClip.xy / inCurrClip.w;
	vec2 prevNdc = inPrevClip.xy / inPrevClip.w;
	vec2 surfaceVelocity = (currNdc - prevNdc) * vec2(0.5, -0.5);

	vec3 surfaceColor = diffuseLight * (1.0 - transmission) + specularLight;

	vec3 premultiplied;
	vec3 transmittance;
	vec2 layerVelocity = surfaceVelocity;

	if (transmission > 0.0 && DBG(transparentRefraction))
	{
		RefractionSample refracted;
		if (mat.dispersion > 0.0 && thicknessWS > 0.0)
		{
			refracted = sampleDispersedRefraction(
				scene, inWorldPos, N, surf.V, mat.ior, mat.dispersion, rough, thicknessWS, fragCoord);
		}
		else
		{
			refracted = sampleRefraction(
				scene, inWorldPos, N, surf.V, mat.ior, rough, thicknessWS, fragCoord);
		}

		vec3 transmitted =
			refracted.color *
			(transmission * throughTint * baseTransmit);

		// The refracted background is baked into this layer, so its covered part no longer lets the
		// unrefracted background through.
		premultiplied = (surfaceColor * preExposure + transmitted) * alpha + emissive * preExposure;
		transmittance = vec3(1.0 - alpha);

		// What is seen through glass moves like the background, not like the glass.
		float transmittedLuma = luminance(transmitted * alpha);
		float layerLuma       = luminance(premultiplied);
		float refractShare    = saturate(transmittedLuma / max(layerLuma, 1e-6));

		layerVelocity = mix(surfaceVelocity, refracted.velocity, refractShare);
	}
	else
	{
		// Straight-through: the composite tints the unrefracted background by this layer's transmittance.
		vec3 surfaceTransmittance = transmission * throughTint * baseTransmit;

		premultiplied = (surfaceColor * alpha + emissive) * preExposure;
		transmittance = vec3(1.0 - alpha) + alpha * surfaceTransmittance;
	}

	premultiplied = sanitizeHDR(premultiplied, TRANSPARENT_ACCUM_MAX);

	// Scalar coverage WBOIT normalizes by.
	float coverage = max(1.0 - dot(transmittance, vec3(1.0 / 3.0)), 1e-4);

	// McGuire & Bavoil weight with the color term, so bright reflections on near-clear glass are
	// not drowned by low coverage.
	float weightCoverage = max(min(1.0, max(premultiplied.r, max(premultiplied.g, premultiplied.b))), coverage);

	float z = viewDepth;
	float w = weightCoverage * clamp(0.03 / (1e-5 + pow(z / pc.oitDepthScale, 4.0)), 1e-2, 3e3);

	outAccum  = vec4(premultiplied, coverage) * w;
	// rgb blends to the per-channel transmittance product, a to the scalar product of (1 - coverage).
	outReveal = vec4(vec3(1.0) - transmittance, coverage);

	outVelocity = layerVelocity * (coverage * w);
}