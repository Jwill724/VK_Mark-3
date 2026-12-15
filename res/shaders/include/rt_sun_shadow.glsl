#ifndef RT_SUN_SHADOW_GLSL
#define RT_SUN_SHADOW_GLSL

#extension GL_GOOGLE_include_directive : require

#include "rt_shadow_common.glsl"
#include "rt_shadow.glsl"
#include "rt_translucency.glsl"

// RT sun shadows: 1 base ray per pixel, extra rays for 8x8 tiles whose base rays
// disagree (and their neighbours), alpha-tested casters contribute filtered coverage
// instead of a binary cutoff. Output feeds SIGMA_SHADOW_TRANSLUCENCY:
//   penumbra     : packed distance to the occluder (FP16_MAX = fully lit)
//   translucency : x = fully lit flag, yzw = visible fraction per channel (translucent casters tint it)

const uint RT_SHADOW_TILE = 8u;

const uint RT_SHADOW_MAX_PENUMBRA_RAYS = 16u;

// Base-ray tile classification bits.
const uint RT_SHADOW_TILE_LIT     = 1u;
const uint RT_SHADOW_TILE_SHADOW  = 2u;
const uint RT_SHADOW_TILE_PARTIAL = 4u;

// Visibility within this distance of 0 or 1 counts as fully shadowed / fully lit.
const float RT_SHADOW_VISIBILITY_EPS = 0.02;

// Ray start offset along the geometric normal, in receiver pixels, clamped to
// [RT_SHADOW_MIN_OFFSET, normalBias] so thin gaps are not stepped over.
const float RT_SHADOW_OFFSET_PIXELS = 2.0;
const float RT_SHADOW_MIN_OFFSET    = 0.002;

// Transmission below this ends the ray as fully blocked.
const float RT_SHADOW_MIN_TRANSMISSION = 0.01;

// Alpha coverage ramp: binary at mip 0, widening by this much per mip so a minified
// leaf texture returns its averaged coverage instead of a cutoff coin flip.
const float RT_ALPHA_COVERAGE_WIDTH_PER_LOD = 0.2;
const float RT_ALPHA_COVERAGE_MIN_WIDTH     = 1e-3;

// Hits weaker than this do not set the occluder distance (unless nothing stronger is hit).
const float RT_SHADOW_HIT_COVERAGE = 0.25;

const uint RT_SHADOW_PIXEL_OUTSIDE   = 0u; // out of bounds
const uint RT_SHADOW_PIXEL_LIT       = 1u; // sky or past maxReceiverDistance
const uint RT_SHADOW_PIXEL_BACKFACE  = 2u; // faces away from the sun
const uint RT_SHADOW_PIXEL_TRACED    = 3u;

struct RTShadowPixel
{
	uint  state;
	vec3  origin;
	float footprintWS;
	float pixelFootprintWS;
};

struct RTShadowTransmission
{
	float visibility;   // mean of color; drives tile variation
	float hitDistance;
	vec3  color;        // per-channel sun transmission: opaque/alpha coverage times translucent tint
};

vec3 rtShadowSunDirection(vec2 disk)
{
	return normalize(sp.shadow.sunDirectionWS.xyz
		+ sp.shadow.sunTangentWS.xyz * (TAN_SUN_ANGULAR_RADIUS * disk.x)
		+ sp.shadow.sunBitangentWS.xyz * (TAN_SUN_ANGULAR_RADIUS * disk.y));
}

RTShadowPixel rtShadowSetupPixel(
	ivec2 px,
	bool inBounds,
	SceneData sd,
	sampler2D depthTexture,
	sampler2D viewNormalTexture)
{
	RTShadowPixel pixel;
	pixel.state = RT_SHADOW_PIXEL_OUTSIDE;
	pixel.origin = vec3(0.0);
	pixel.footprintWS = 0.0;
	pixel.pixelFootprintWS = 0.0;

	if (!inBounds) return pixel;

	float depth = texelFetch(depthTexture, px, 0).r;
	if (depth <= DEPTH_EPSILON_REVERSED_Z)
	{
		pixel.state = RT_SHADOW_PIXEL_LIT;
		return pixel;
	}

	vec2 uv = (vec2(px) + 0.5) * sp.invResolution;
	ViewReconstructResult vr = reconstructWorldPosFromDepth(uv, depth, sd.invProj, sd.invView);

	float viewDepth = abs(vr.viewDepth);
	if (sp.maxReceiverDistance > 0.0 && viewDepth > sp.maxReceiverDistance)
	{
		pixel.state = RT_SHADOW_PIXEL_LIT;
		return pixel;
	}

	vec3 normalVS = octDecode(texelFetch(viewNormalTexture, px, 0).rg * 2.0 - 1.0);
	vec3 normalWS = normalize(mat3(sd.invView) * normalVS);

	if (dot(normalWS, sp.shadow.sunDirectionWS.xyz) <= 0.0)
	{
		pixel.state = RT_SHADOW_PIXEL_BACKFACE;
		return pixel;
	}

	float pixelFootprintWS = viewDepth * 2.0 * abs(sd.tanHalfFov.y) * sp.invResolution.y;

	float originOffset = clamp(
		pixelFootprintWS * RT_SHADOW_OFFSET_PIXELS,
		RT_SHADOW_MIN_OFFSET,
		max(sp.shadow.normalBias, RT_SHADOW_MIN_OFFSET));

	pixel.state = RT_SHADOW_PIXEL_TRACED;
	pixel.origin = vr.pos + normalWS * originOffset;
	pixel.footprintWS = pixelFootprintWS * sp.shadow.sunBitangentWS.w;
	pixel.pixelFootprintWS = pixelFootprintWS;

	return pixel;
}

// Filtered alpha coverage of an alpha-tested candidate hit. The mip comes from the
// receiver footprint or the sun cone width at the hit, whichever is larger, so the
// texture filtering integrates the coverage over the sun disc's projection.
float rtShadowAlphaCoverage(uint instanceID, uint primID, vec2 bary, vec3 rayDir, float hitT, float receiverFootprintWS)
{
	InstanceInput inst = getInstanceInputBuffer().instanceInputs[instanceID];
	if ((inst.flags & ALPHA_TESTED) == 0u) return 1.0;

	Material mat = getMaterialBuffer().materials[inst.materialID];

	if (mat.albedoID == INVALID_TEXTURE_ID)
		return mat.colorFactor.a >= mat.alphaCutoff ? 1.0 : 0.0;

	Mesh mesh = getMeshBuffer().meshes[rtBlasMeshID(inst)];

	int idx[3];
	rtFetchIndices(mesh, primID, idx[0], idx[1], idx[2]);

	VertexBuffer vb = getVertexBuffer();
	vec2 uv0 = unpackUV(vb.vertices[idx[0]].uvX, vb.vertices[idx[0]].uvY);
	vec2 uv1 = unpackUV(vb.vertices[idx[1]].uvX, vb.vertices[idx[1]].uvY);
	vec2 uv2 = unpackUV(vb.vertices[idx[2]].uvX, vb.vertices[idx[2]].uvY);

	mat3 modelBasis = mat3(getInstanceTransform(inst));
	vec3 edgeWorld1 = modelBasis * (vb.vertices[idx[1]].position - vb.vertices[idx[0]].position);
	vec3 edgeWorld2 = modelBasis * (vb.vertices[idx[2]].position - vb.vertices[idx[0]].position);

	vec3  faceCross  = cross(edgeWorld1, edgeWorld2);
	float worldArea2 = max(length(faceCross), 1e-12);

	vec2  uvEdge1     = uv1 - uv0;
	vec2  uvEdge2     = uv2 - uv0;
	vec2  textureDims = vec2(textureSize(TEX2D(mat.albedoID), 0));
	float texelArea2  = abs(uvEdge1.x * uvEdge2.y - uvEdge1.y * uvEdge2.x) * textureDims.x * textureDims.y;

	float sunConeWidthWS  = 2.0 * hitT * TAN_SUN_ANGULAR_RADIUS;
	float footprintWS     = max(receiverFootprintWS, sunConeWidthWS);

	float cosToRay        = max(abs(dot(faceCross, rayDir)) / worldArea2, RT_ALPHA_MIN_COS);
	float texelsPerMeter  = sqrt(texelArea2 / worldArea2);
	float footprintTexels = footprintWS * texelsPerMeter * inversesqrt(cosToRay);

	float lod = log2(max(footprintTexels, 1.0));

	float w = 1.0 - bary.x - bary.y;
	vec2 uv = uv0 * w + uv1 * bary.x + uv2 * bary.y;

	float alpha = SampleTextureLod(mat.albedoID, uv, lod).a * mat.colorFactor.a;

	float coverageWidth = max(lod * RT_ALPHA_COVERAGE_WIDTH_PER_LOD, RT_ALPHA_COVERAGE_MIN_WIDTH);
	return clamp((alpha - mat.alphaCutoff) / coverageWidth + 0.5, 0.0, 1.0);
}

// One shadow ray. Opaque hits block fully; alpha-tested hits multiply the
// transmission by (1 - coverage); translucent (transparent pass) hits multiply it by their
// coloured surface transmittance. Candidate order does not matter for the product.
// rayFlags adds to back-face culling. Refine rays pass TerminateOnFirstHit: their
// visibility is exact, only their hit distance stops being the closest one.
RTShadowTransmission rtShadowTransmission(vec3 origin, vec3 dir, float tMin, float tMax, float receiverFootprintWS, uint rayFlags)
{
	rayQueryEXT query;
	rayQueryInitializeEXT(query, sceneTLAS,
		gl_RayFlagsCullBackFacingTrianglesEXT | rayFlags,
		RT_MASK_SHADOW_CASTERS | (DBG(translucentShadows) ? RT_MASK_TRANSMISSIVE : 0u),
		origin, tMin, dir, tMax);

	float transmission      = 1.0;
	vec3  tint              = vec3(1.0);
	float strongHitDistance = NRD_FP16_MAX;
	float anyHitDistance    = NRD_FP16_MAX;

	while (rayQueryProceedEXT(query))
	{
		if (rayQueryGetIntersectionTypeEXT(query, false) != gl_RayQueryCandidateIntersectionTriangleEXT)
			continue;

		uint  instanceID = rayQueryGetIntersectionInstanceCustomIndexEXT(query, false);
		uint  primID     = rayQueryGetIntersectionPrimitiveIndexEXT(query, false);
		vec2  bary       = rayQueryGetIntersectionBarycentricsEXT(query, false);
		float hitT       = rayQueryGetIntersectionTEXT(query, false);

		if (rtIsTranslucentInstance(getInstanceInputBuffer().instanceInputs[instanceID]))
		{
			vec3  surfaceTint  = rtTranslucentSurfaceTransmittance(instanceID, primID, bary, dir);
			float tintCoverage = 1.0 - dot(surfaceTint, vec3(1.0 / 3.0));

			if (tintCoverage <= 0.0) continue;

			anyHitDistance = min(anyHitDistance, hitT);
			if (tintCoverage >= RT_SHADOW_HIT_COVERAGE)
				strongHitDistance = min(strongHitDistance, hitT);

			tint *= surfaceTint;

			if (max(tint.r, max(tint.g, tint.b)) * transmission <= RT_SHADOW_MIN_TRANSMISSION)
			{
				rayQueryConfirmIntersectionEXT(query);
				rayQueryTerminateEXT(query);
			}

			continue;
		}

		float coverage = rtShadowAlphaCoverage(instanceID, primID, bary, dir, hitT, receiverFootprintWS);
		if (coverage <= 0.0) continue;

		anyHitDistance = min(anyHitDistance, hitT);
		if (coverage >= RT_SHADOW_HIT_COVERAGE)
			strongHitDistance = min(strongHitDistance, hitT);

		transmission *= 1.0 - coverage;

		if (transmission <= RT_SHADOW_MIN_TRANSMISSION)
		{
			rayQueryConfirmIntersectionEXT(query);
			rayQueryTerminateEXT(query);
		}
	}

	RTShadowTransmission result;

	if (rayQueryGetIntersectionTypeEXT(query, true) != gl_RayQueryCommittedIntersectionNoneEXT)
	{
		float committedT = rayQueryGetIntersectionTEXT(query, true);
		result.visibility = 0.0;
		result.hitDistance = min(strongHitDistance, committedT);
		result.color = vec3(0.0);
		return result;
	}

	result.color = transmission * tint;
	result.visibility = dot(result.color, vec3(1.0 / 3.0));
	result.hitDistance = (strongHitDistance < NRD_FP16_MAX) ? strongHitDistance : anyHitDistance;
	return result;
}

bool rtShadowFullyLit(vec3 color, float hitDistance)
{
	return min(color.r, min(color.g, color.b)) >= 1.0 - RT_SHADOW_VISIBILITY_EPS
		|| hitDistance >= NRD_FP16_MAX;
}

float rtShadowPackPenumbra(vec3 color, float hitDistance)
{
	if (rtShadowFullyLit(color, hitDistance))
		return NRD_FP16_MAX;

	return SIGMA_FrontEnd_PackPenumbra(hitDistance, TAN_SUN_ANGULAR_RADIUS);
}

vec4 rtShadowPackTranslucency(vec3 color, float hitDistance)
{
	if (rtShadowFullyLit(color, hitDistance))
		return SIGMA_FrontEnd_PackTranslucency(NRD_FP16_MAX, vec3(1.0));

	return SIGMA_FrontEnd_PackTranslucency(hitDistance, color);
}

uint rtShadowTileFlag(float visibility)
{
	if (visibility >= 1.0 - RT_SHADOW_VISIBILITY_EPS) return RT_SHADOW_TILE_LIT;
	if (visibility <= RT_SHADOW_VISIBILITY_EPS)       return RT_SHADOW_TILE_SHADOW;
	return RT_SHADOW_TILE_PARTIAL;
}

uint rtShadowPenumbraRayCount()
{
	return clamp(sp.penumbraRays, 1u, RT_SHADOW_MAX_PENUMBRA_RAYS);
}

// Inverse of rtShadowPackPenumbra: closest hit distance of the base ray.
float rtShadowUnpackHitDistance(float packedPenumbra)
{
	if (packedPenumbra >= NRD_FP16_MAX) return NRD_FP16_MAX;
	return packedPenumbra * 2.0 / TAN_SUN_ANGULAR_RADIUS;
}

float rtShadowPenumbraRadiusPixels(float hitDistance, float pixelFootprintWS)
{
	return hitDistance * TAN_SUN_ANGULAR_RADIUS * 0.5 / max(pixelFootprintWS, 1e-6);
}

// Base ray: one uniform sample of the sun disc.
vec3 rtShadowBaseDirection(ivec2 px, uint frameIndex)
{
	//vec2 rnd = rtNoise(px, sp.hilbertLutID, frameIndex, RT_NOISE_OFFSET_SHADOW);
	vec2 rnd = rtShadowNoise(px, sp.shadowSTBNID, frameIndex);
	return rtShadowSunDirection(rtVogelDisk(0, 1, rnd.x * TWO_PI, rnd.y));
}

// Refine rays: a stratified set of refineCount samples, rotated half a turn from the base
// ray so the two do not cluster. The base sample is averaged in on top of these.
vec3 rtShadowRefineDirection(ivec2 px, uint frameIndex, uint sampleIndex, uint refineCount)
{
	//vec2 rnd = rtNoise(px, sp.hilbertLutID, frameIndex, RT_NOISE_OFFSET_SHADOW);
	vec2 rnd = rtShadowNoise(px, sp.shadowSTBNID, frameIndex);
	return rtShadowSunDirection(rtVogelDisk(int(sampleIndex), int(refineCount), rnd.x * TWO_PI + PI, rnd.y));
}

// Rays per pixel for a tile, from how much the base rays vary between neighbouring pixels.
// variation = mean |visibility difference| over neighbour pairs that were both traced.
// A clean shadow edge through a tile stays near 0.07; overlapping occluders whose gaps are
// smaller than the penumbra produce 1 spp noise and push it towards 0.5. Wide penumbras are
// left to SIGMA. Returns 0 when the tile keeps its base ray.
uint rtShadowTileRayCount(float variation, float minRadiusPx)
{
	uint maxRays = rtShadowPenumbraRayCount();
	if (maxRays <= 1u) return 0u;

	if (sp.refineMaxRadiusPx > 0.0 && minRadiusPx >= sp.refineMaxRadiusPx) return 0u;

	float densityLow  = sp.refineVariationLow;
	float densityHigh = max(sp.refineVariationHigh, densityLow + 1e-3);

	float weight = smoothstep(densityLow, densityHigh, variation);
	uint rayCount = 1u + uint(round(weight * float(maxRays - 1u)));

	return (rayCount > 1u) ? rayCount : 0u;
}

#endif