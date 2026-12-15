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
#include "../include/rt_shadow.glsl"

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

layout(push_constant) uniform ForwardPush
{
	vec2 halfTexel;
	uint specularID;
	uint brdfID;
	uint shadowSTBNID;
	float oitDepthScale;
	float bounceFeedback;
	float giIntensity;
	uint flashlightShadowMapID;
	uint flashlightCookieTexID;
} pc;

// Matches rtShadowPush defaults (FrameResources.cpp).
const float TRANSPARENT_SUN_RAY_TMIN        = 0.001;
const float TRANSPARENT_SUN_RAY_TMAX        = 100.0;
const float TRANSPARENT_SUN_NORMAL_BIAS     = 0.03;
const float TRANSPARENT_SUN_DISTANCE_BIAS   = 1e-4;
const float TRANSPARENT_SUN_MIP_BIAS        = 1.0;

// The SIGMA target holds the shadow of the opaque surface BEHIND this fragment. Reading it made glass
// inherit the shadow of whatever it was in front of, so transparents trace their own ray.
float traceTransparentSunVisibility(vec3 worldPos, vec3 geometricNormalWS, vec3 sunDirection, vec2 sunNoise, float viewDistance)
{
	vec3 offsetNormal = dot(geometricNormalWS, sunDirection) >= 0.0
		? geometricNormalWS
		: -geometricNormalWS;

	vec3 origin = worldPos + offsetNormal *
		(TRANSPARENT_SUN_NORMAL_BIAS + viewDistance * TRANSPARENT_SUN_DISTANCE_BIAS);

	vec3 rayDirection = rtSampleSunCone(sunDirection, TAN_SUN_ANGULAR_RADIUS, sunNoise);

	float hitDistance = rtShadowFirstHit(
		origin, rayDirection,
		TRANSPARENT_SUN_RAY_TMIN, TRANSPARENT_SUN_RAY_TMAX,
		TRANSPARENT_SUN_MIP_BIAS);

	return hitDistance >= NRD_FP16_MAX ? 1.0 : 0.0;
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

	const float faceSign = gl_FrontFacing ? 1.0 : -1.0;
	const vec3 geometricNormalWS = normalize(inNormal) * faceSign;
	vec3 N = geometricNormalWS;

	if (inBHasNormalMap == 1u)
	{
		vec2 nxy = SampleTextureBiasTAA(mat.normalID, inUV).rg * 2.0 - 1.0;
		nxy *= mat.normalScale;
		float nz = sqrt(max(1.0 - dot(nxy, nxy), 0.0));
		vec3 normalTS = vec3(nxy, nz);
		vec3 T = normalize(inTangent - geometricNormalWS * dot(geometricNormalWS, inTangent));
		vec3 B = cross(geometricNormalWS, T) * inTangentW * faceSign;
		mat3 tbn = mat3(T, B, geometricNormalWS);
		N = normalize(tbn * normalTS);
	}

	vec3 metalRough = SampleTextureBiasTAA(mat.metalRoughnessID, inUV).rgb;
	vec3 emissT = SampleTextureBiasTAA(mat.emissiveID, inUV).rgb;
	float rough = metalRough.g * mat.metalRoughFactors.y;
	float metal = metalRough.b * mat.metalRoughFactors.x;
	vec3 emissive = emissT * mat.emissiveColor * mat.emissiveStrength;

	Surface surf = makeSurface(inWorldPos, N, scene.cameraPos.xyz, albedo, metal, rough, mat, pc.brdfID);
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

	float sunShadow = 1.0;
	if (DBG(enableShadows))
	{
		if (debug.sunShadowFilter == SUN_SHADOW_FILTER_RT)
		{
			// rtWeight is 1 everywhere unless the raster far field is on.
			float rtWeight = sunShadowRTWeight(viewDepth);

			float rtShadow = 1.0;
			if (rtWeight > 0.0)
			{
				rtShadow = traceTransparentSunVisibility(
					inWorldPos, geometricNormalWS, L,
					sunShadowNoise(fragCoord, scene.temporal.x, pc.shadowSTBNID, false),
					viewDepth);
			}

			float rasterShadow = 1.0;
			if (rtWeight < 1.0 && !DBG(csmAtlasCached))
			{
				rasterShadow = sampleSunShadowCSM(
					inWorldPos, geometricNormalWS, L, viewDepth,
					fragCoord, SUN_SHADOW_FILTER_PCSS, false, pc.shadowSTBNID);
			}

			sunShadow = mix(rasterShadow, rtShadow, rtWeight);
		}
		else if (!DBG(csmAtlasCached))
		{
			sunShadow = sampleSunShadowCSM(
				inWorldPos, geometricNormalWS, L, viewDepth,
				fragCoord, debug.sunShadowFilter, false, pc.shadowSTBNID);
		}
	}

	LightSample sun = evaluateDirectional(surf, L, sunColor);

	vec3 diffuseLight  = sun.diffuse * sunShadow;
	vec3 specularLight = sun.specular * sunShadow;
	if (visibleLightCount > 0)
	{
		LightBuffer lightBuf = getLightBuffer();
		ClusterCounts countsBuf = getClusterCountsBuffer();
		ClusterOffsets offsetsBuf = getClusterOffsetsBuffer();
		ClusterLightIDs clusterLightIDsBuf = getClusterLightIDsBuffer();

		vec2 shadowNoise = sunShadowNoise(fragCoord, scene.temporal.x, pc.shadowSTBNID, false);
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

	vec3 ambientDiffuse;
	vec3 ambientSpecular;
	evaluateAmbient(ambientDiffuse, ambientSpecular, surf, vec3(0.0), giRadiance, skyVis, vec4(0.0));

	// Where the sky is occluded the reflection takes the same incident light the opaque path uses for
	// lobes RT reflections do not cover, instead of going black.
	vec3 specularMaterial = (surf.F0 * surf.brdf.x + surf.brdf.y) * surf.multiScatter;
	ambientSpecular += giRadiance * specularMaterial * (1.0 - skyVis);

	diffuseLight  += ambientDiffuse;
	specularLight += ambientSpecular;

	// Thin-walled glTF transmission. alpha stays coverage (holes in the surface); within the covered
	// part, transmissionFactor of the diffuse base becomes light passing straight through, tinted
	// by the base color and the volume attenuation and reduced by the reflected Fresnel share.
	// Reflection is never scaled by transmission: glass keeps its full specular on top.
	// Background blur for rough transmission is not modelled (no refraction lookup in WBOIT).
	float transmission = 0.0;

	if (mat.shadingModel == SHADING_MODEL_TRANSMISSION)
	{
		transmission = saturate(
			mat.transmissionFactor *
			SampleTextureBiasTAA(mat.transmissionID, inUV).r);
	}

	vec3 fresnel = F_SchlickRoughness(surf.F0, surf.NdotV, surf.rough);

	vec3 throughTint = albedo;

	if (transmission > 0.0 && mat.attenuationDistance > 0.0)
	{
		// KHR_materials_volume: thickness is in mesh space (G channel), so it scales with the instance.
		float thicknessWS =
			mat.thicknessFactor *
			SampleTextureBiasTAA(mat.thicknessID, inUV).g *
			inWorldScale;

		throughTint *= pow(
			max(mat.attenuationColor, vec3(1e-4)),
			vec3(thicknessWS / mat.attenuationDistance));
	}

	vec3 surfaceTransmittance = transmission * throughTint * (vec3(1.0) - fresnel);

	vec3 surfaceColor = diffuseLight * (1.0 - transmission) + specularLight;

	// Background multiplier for this layer, and the scalar coverage WBOIT normalizes by.
	vec3  transmittance = vec3(1.0 - alpha) + alpha * surfaceTransmittance;
	float coverage      = max(1.0 - dot(transmittance, vec3(1.0 / 3.0)), 1e-4);

	float preExposure = getPreExposure();

	vec3 premultiplied = sanitizeHDR(
		(surfaceColor * alpha + emissive) * preExposure,
		COLOR_HISTORY_MAX / 3.0e3);

	// McGuire & Bavoil weight with the color term, so bright reflections on near-clear glass are
	// not drowned by low coverage.
	float weightCoverage = max(min(1.0, max(premultiplied.r, max(premultiplied.g, premultiplied.b))), coverage);

	float z = viewDepth;
	float w = weightCoverage * clamp(0.03 / (1e-5 + pow(z / pc.oitDepthScale, 4.0)), 1e-2, 3e3);

	outAccum  = vec4(premultiplied, coverage) * w;
	// rgb blends to the per-channel transmittance product, a to the scalar product of (1 - coverage).
	outReveal = vec4(vec3(1.0) - transmittance, coverage);

	vec2 currNdc = inCurrClip.xy / inCurrClip.w;
	vec2 prevNdc = inPrevClip.xy / inPrevClip.w;
	vec2 velocity = (currNdc - prevNdc) * vec2(0.5, -0.5);
	outVelocity = velocity * (coverage * w);
}