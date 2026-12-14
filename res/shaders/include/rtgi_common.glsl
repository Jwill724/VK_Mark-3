#ifndef RTGI_COMMON_GLSL
#define RTGI_COMMON_GLSL

#extension GL_GOOGLE_include_directive : require

#include "nrd_common.glsl"
#include "depth.glsl"
#include "rt_shade.glsl"
#include "restir_gi.glsl"

// ReSTIR GI dispatch split (all half resolution, one RTGI_Trace render graph pass):
//   rtgi_raygen.comp    per pixel: ray direction (fresh or validation) + screen trace.
//                       Screen hits write the candidate; misses write the ray and append to
//                       RT_RAY_SLOT_GI.
//   rt_ray_args.comp    indirect args for RT_RAY_SLOT_GI.
//   rtgi_ray_trace.comp indirect over RT_RAY_SLOT_GI: near field + radiance cache + far trace.
//   rtgi_temporal.comp  per pixel: candidate + reprojected reservoir -> this frame's reservoir.
//
// The candidate lives in this frame's reservoir slot until rtgi_temporal.comp replaces it:
//   Sample   xyz = candidate position (ray direction while RTGI_CANDIDATE_PENDING_RT), w = source pdf
//   Radiance rgb = candidate radiance (clamped), a = 1
//   Aux      xy  = oct normal, z = fresh hit distance, w = RTGI_CANDIDATE_* bits
// Each pixel only ever touches its own texel, so the in-place updates need no extra targets.

const uint RTGI_CANDIDATE_VIRTUAL       = 1u;
const uint RTGI_CANDIDATE_VALIDATION    = 2u;  // re-trace of the reprojected reservoir's path
const uint RTGI_CANDIDATE_DROP_PREVIOUS = 4u;  // validation wanted but its direction left the hemisphere
const uint RTGI_CANDIDATE_PENDING_RT    = 8u;  // screen trace missed; rtgi_ray_trace.comp owns it

layout(push_constant) uniform RTGIPush
{
	vec2 halfResSize;
	uint rayBase;          // RT_RAY_SLOT_GI
	uint rayCapacity;

	RTShadowParams shadow;

	float maxRayT;
	float probeFeedback;
	float hitMipBias;
	uint  hilbertLutID;

	uint  brdfID;
	uint  maxLights;       // RIS light candidates per hit
	uint  flags;           // RTGI_FLAG_*
	float nearFieldScale;  // near-field length in probe spacings of the finest covering cascade

	uint  screenSteps;
	float screenMaxDistance;
	float screenMinDistance;
	float screenEdgeFadePixels;

	float screenThickness;
	float screenThicknessPerMeter;
	float screenReprojTolerance;
	float screenMinFacing;
} gp;

const float RTGI_NEAR_FIELD_MAX_GROWTH = 8.0;

const float RTGI_BACKFACE_IGNORE_HEIGHT       = 0.02;
const float RTGI_BACKFACE_IGNORE_MAX_DISTANCE = 1.0;

// Emitters reach GI only within this fraction of a cascade spacing (same rule as nearFieldScale).
// They have no NEE and no probe-cache term, so their bounce is kept local.
const float RTGI_EMISSIVE_FIELD_SCALE = 1.0;

RTShadeParams rtgiShadeParams()
{
	RTShadeParams p;
	p.shadow              = gp.shadow;
	p.ambientScale        = 1.0;
	p.skyboxID            = 0u;
	p.brdfID              = gp.brdfID;
	p.specularID          = 0u;
	p.maxLights           = gp.maxLights;
	p.shadowSkipThreshold = 0.0;
	return p;
}

vec3 rtgiCosineDirection(vec3 normal, vec2 xi)
{
	float phi      = TWO_PI * xi.x;
	float sinTheta = sqrt(xi.y);
	float cosTheta = sqrt(1.0 - xi.y);

	vec3 localDir = vec3(cos(phi) * sinTheta, sin(phi) * sinTheta, cosTheta);

	return normalize(buildTBN(normal) * localDir);
}

struct RTGIHit
{
	vec2  bary;
	float distance;
	uint  instanceID;
	uint  primitiveID;
	bool  hit;
};

// Coverage must match the raster: alpha averaged at a higher mip drops below the cutoff and
// turns foliage cards transparent to GI rays. hitMipBias stays on the shading fetches only.
const float RTGI_ALPHA_TEST_LOD = 0.0;

RTGIHit rtgiTraceSegment(vec3 origin, vec3 direction, float tMin, float tMax, uint rayFlags)
{
	RTGIHit result;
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
				RTGI_ALPHA_TEST_LOD))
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

vec3 rtgiShadeHit(
	RTGIHit hit,
	vec3 origin,
	vec3 direction,
	float emissiveDistance,
	inout uint rngState,
	out vec3 hitNormal)
{
	HitSurface surface = rtUnpackHit(
		hit.instanceID, hit.primitiveID, hit.bary,
		hit.distance, origin, direction, gp.hitMipBias);

	hitNormal = surface.geoNormal;

	bool doubleSided =
		(getInstanceInputBuffer().instanceInputs[hit.instanceID].flags & DOUBLE_SIDED) != 0u;

	if (!surface.frontFace && !doubleSided)
		return vec3(0.0);

	vec3 radiance = rtShadeDiffuseGI(
		surface, direction, hit.distance,
		rtgiShadeParams(), gp.probeFeedback, RT_GI_HIT_PIXEL, rngState);

	if (hit.distance > emissiveDistance)
		radiance -= surface.emissive;

	return radiance;
}

// AC Shadows: per-pixel ray length = 2x the probe spacing of the cascade covering the pixel.
// spacingScale is in cascade spacings: gp.nearFieldScale for the ray, RTGI_EMISSIVE_FIELD_SCALE for emitters.
float rtgiFieldDistance(vec3 position, float spacingScale)
{
	if ((gp.flags & RTGI_FLAG_RADIANCE_CACHE) == 0u) return gp.maxRayT;

	WPHeader header = getWorldProbeBuffer().header;

	if (header.layoutInfo.y == 0u) return gp.maxRayT;

	uint  cascadeCount = min(header.layoutInfo.x, 5u);
	float baseLength   = header.cascades[0].originSpacing.w * spacingScale;
	float maxLength    = baseLength * RTGI_NEAR_FIELD_MAX_GROWTH;

	for (uint cascade = 0u; cascade < cascadeCount; ++cascade)
	{
		float fade = wpCascadeEdgeFade(header.cascades[cascade], position);

		if (fade <= 0.0)
			continue;

		float cascadeLength = header.cascades[cascade].originSpacing.w * spacingScale;
		float nextLength    = cascade + 1u < cascadeCount
			? header.cascades[cascade + 1u].originSpacing.w * spacingScale
			: cascadeLength;

		float blendedLength = mix(nextLength, cascadeLength, fade);

		return min(gp.maxRayT, min(blendedLength, maxLength));
	}

	return min(gp.maxRayT, maxLength);
}

float rtgiNearFieldDistance(vec3 position)
{
	return rtgiFieldDistance(position, gp.nearFieldScale);
}

// The half-res pixel's full-res source: the same texel the opaque bilateral upsample
// compares against ((h + 0.5) / half * full = 2h + 1). Depth, normals and the
// reconstruction uv must all come from this one pixel, or grazing surfaces
// reconstruct below themselves and every ray self-intersects.
ivec2 rtgiSourcePixel(ivec2 halfPixel, ivec2 fullExtent)
{
	return clamp(halfPixel * 2 + 1, ivec2(0), fullExtent - 1);
}

bool rtgiReprojectPrevious(
	vec3 P,
	vec3 geometricN,
	SceneData sd,
	sampler2D prevDepthTexture,
	sampler2D prevViewNormalsTexture,
	out ivec2 prevPx)
{
	prevPx = ivec2(-1);

	if (sd.temporal.y == 0u || (gp.flags & RTGI_FLAG_TEMPORAL) == 0u)
		return false;

	vec4 prevClip = sd.prevViewProjUnjittered * vec4(P, 1.0);

	if (prevClip.w <= 1e-6)
		return false;

	vec2 prevUv = GetPrevUV(prevClip);

	if (any(lessThan(prevUv, vec2(0.0))) || any(greaterThanEqual(prevUv, vec2(1.0))))
		return false;

	prevPx = clamp(ivec2(prevUv * gp.halfResSize), ivec2(0), ivec2(gp.halfResSize) - 1);

	ivec2 fullExtent  = textureSize(prevDepthTexture, 0);
	ivec2 prevSource  = rtgiSourcePixel(prevPx, fullExtent);
	float prevRaw     = texelFetch(prevDepthTexture, prevSource, 0).r;

	if (prevRaw <= 0.0)
		return false;

	float prevViewZ     = screenToViewDepth(prevRaw, sd.depthLinearizeMult, sd.depthLinearizeAdd);
	float expectedViewZ = -(sd.prevView * vec4(P, 1.0)).z;

	if (abs(prevViewZ - expectedViewZ) > RESTIR_GI_DEPTH_TOLERANCE * expectedViewZ)
		return false;

	vec3 prevViewNormal = octDecode(texelFetch(prevViewNormalsTexture, prevSource, 0).rg * 2.0 - 1.0);
	vec3 prevNormalWS   = normalize(mat3(sd.prevInvView) * prevViewNormal);

	return dot(prevNormalWS, geometricN) >= RESTIR_GI_NORMAL_COSINE;
}



float rtgiBackfaceCullEnd(vec3 direction, vec3 geometricNormal)
{
	float rise = max(dot(direction, geometricNormal), 1e-3);

	return clamp(
		RTGI_BACKFACE_IGNORE_HEIGHT / rise,
		RESTIR_GI_BACKFACE_IGNORE_DISTANCE,
		RTGI_BACKFACE_IGNORE_MAX_DISTANCE);
}

RTGIHit rtgiTrace(vec3 origin, vec3 direction, float tMin, float tMax, float backfaceCullEnd)
{
	float cullEnd = clamp(backfaceCullEnd, tMin, tMax);

	if (cullEnd > tMin)
	{
		RTGIHit nearHit = rtgiTraceSegment(
			origin, direction, tMin, cullEnd, gl_RayFlagsCullBackFacingTrianglesEXT);

		if (nearHit.hit || cullEnd >= tMax)
			return nearHit;
	}

	return rtgiTraceSegment(origin, direction, cullEnd, tMax, gl_RayFlagsNoneEXT);
}

RestirGISample rtgiInitialSample(
	vec3 rayOrigin,
	vec3 rayDir,
	float nearDistance,
	float emissiveDistance,
	float backfaceCullEnd,
	inout uint rngState,
	out float freshHitDistance)
{
	RestirGISample s = restirEmptySample();
	s.normal = -rayDir;

	freshHitDistance = nearDistance;

	RTGIHit nearHit = rtgiTrace(rayOrigin, rayDir, gp.shadow.rayTMin, nearDistance, backfaceCullEnd);

	if (nearHit.hit)
	{
		vec3 hitNormal;
		s.radiance  = rtgiShadeHit(nearHit, rayOrigin, rayDir, emissiveDistance, rngState, hitNormal);
		s.position  = rayOrigin + rayDir * nearHit.distance;
		s.normal    = hitNormal;
		s.isVirtual = false;

		freshHitDistance = nearHit.distance;
		return s;
	}

	vec3  endPoint      = rayOrigin + rayDir * nearDistance;
	float cacheCoverage = 0.0;

	if (nearDistance < gp.maxRayT)
	{
		s.radiance = sampleWorldProbeRadianceFast(endPoint, rayDir, rayOrigin, cacheCoverage) * cacheCoverage;
	}

	s.position = endPoint;

	if (cacheCoverage >= 0.999)
		return s;

	RTGIHit farHit = rtgiTrace(rayOrigin, rayDir, nearDistance, gp.maxRayT, backfaceCullEnd);

	vec3 farNormal   = -rayDir;
	vec3 farRadiance = farHit.hit
		? rtgiShadeHit(farHit, rayOrigin, rayDir, emissiveDistance, rngState, farNormal)
		: rtSampleSky(rayDir, 1.0, 0u);

	s.radiance += farRadiance * (1.0 - cacheCoverage);

	if (cacheCoverage < 0.5)
	{
		s.position  = rayOrigin + rayDir * farHit.distance;
		s.normal    = farNormal;
		s.isVirtual = !farHit.hit;
	}

	freshHitDistance = mix(farHit.distance, nearDistance, cacheCoverage);
	return s;
}

// Each pixel revalidates its reprojected reservoir once per RESTIR_GI_VALIDATION_PERIOD frames,
// interleaved over 2x2 quads so every frame refreshes a quarter of the screen.
bool rtgiIsValidationPixel(ivec2 px, uint frameIndex)
{
	uint quadSlot = uint(px.x & 1) + uint(px.y & 1) * 2u;
	return (quadSlot + frameIndex) % RESTIR_GI_VALIDATION_PERIOD == 0u;
}

struct RTGIPrimary
{
	vec3 position;
	vec3 normal;           // shading normal, faces the viewer
	vec3 geometricNormal;  // faces the viewer
	vec3 rayOrigin;
	bool valid;
};

// One place that turns the half-res pixel's source texel into the primary every stage agrees on.
RTGIPrimary rtgiBuildPrimary(float depth, uint packedNormal, vec2 viewNormalOct, vec2 uv, SceneData sd)
{
	RTGIPrimary primary;
	primary.position        = vec3(0.0);
	primary.normal          = vec3(0.0, 0.0, 1.0);
	primary.geometricNormal = vec3(0.0, 0.0, 1.0);
	primary.rayOrigin       = vec3(0.0);
	primary.valid           = depth > 0.0;

	if (!primary.valid)
		return primary;

	primary.normal = unpackGBufferNormal(packedNormal);

	vec3 viewNormal = octDecode(viewNormalOct * 2.0 - 1.0);
	primary.geometricNormal = normalize(mat3(sd.invView) * viewNormal);

	primary.position = reconstructWorldPosFromDepth(uv, depth, sd.invProj, sd.invView).pos;

	restirOrientPrimaryNormals(primary.position, sd.cameraPos.xyz, primary.geometricNormal, primary.normal);

	primary.rayOrigin = restirPrimaryRayOrigin(primary.position, primary.geometricNormal, sd.cameraPos.xyz);

	return primary;
}

uint rtgiPixelSeed(ivec2 px, uint frameIndex)
{
	return
		wpHash(uint(px.x) | (uint(px.y) << 16u)) ^
		wpHash(frameIndex * 0x9E3779B9u);
}

uint rtgiDecodeCandidateFlags(float packedFlags)
{
	return uint(packedFlags + 0.5);
}

vec4 rtgiPackCandidateSample(RestirGISample candidate, float sourcePdf)
{
	return vec4(candidate.position, sourcePdf);
}

vec4 rtgiPackCandidateRadiance(RestirGISample candidate)
{
	return vec4(clamp(candidate.radiance, vec3(0.0), vec3(65504.0)), 1.0);
}

vec4 rtgiPackCandidateAux(RestirGISample candidate, float freshHitDistance, uint flags)
{
	flags = (flags & ~RTGI_CANDIDATE_VIRTUAL) | (candidate.isVirtual ? RTGI_CANDIDATE_VIRTUAL : 0u);

	return vec4(
		octEncode(candidate.normal),
		min(freshHitDistance, 65504.0),
		float(flags));
}

RestirGISample rtgiUnpackCandidate(vec4 packedSample, vec4 packedRadiance, vec4 packedAux, uint flags)
{
	RestirGISample candidate;
	candidate.position  = packedSample.xyz;
	candidate.normal    = octDecode(packedAux.xy * 2.0 - 1.0);
	candidate.radiance  = packedRadiance.rgb;
	candidate.isVirtual = (flags & RTGI_CANDIDATE_VIRTUAL) != 0u;

	bool invalid =
		any(isnan(packedSample.xyz)) || any(isinf(packedSample.xyz)) ||
		any(isnan(packedRadiance.rgb)) || any(isinf(packedRadiance.rgb));

	return invalid ? restirEmptySample() : candidate;
}

#endif