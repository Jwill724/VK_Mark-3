#ifndef RESTIR_GI_GLSL
#define RESTIR_GI_GLSL

#extension GL_GOOGLE_include_directive : require

#include "common.glsl"

// ReSTIR GI (Ouyang et al. 2021), diffuse only, half resolution.
//
// Reservoir images (A/B ping-pong, one texel per half-res pixel):
//   Sample   RGBA32F  xyz = sample point (world), w = W (unbiased contribution weight)
//   Radiance RGBA16F  rgb = unexposed radiance leaving the sample toward its primary, a = M
//   Aux      RGBA16F  xy  = oct sample normal [0,1], z = fresh in-lobe hit distance (NRD / AO),
//                     w   = 1 for virtual samples (radiance cache end point, sky)

const uint RTGI_FLAG_RADIANCE_CACHE = 1u;
const uint RTGI_FLAG_TEMPORAL       = 2u;
const uint RTGI_FLAG_SPATIAL        = 4u;
const uint RTGI_FLAG_VALIDATION     = 8u;
const uint RTGI_FLAG_SCREEN_TRACE   = 16u;
const uint RTGI_FLAG_LIGHTING_MOVE = 32u;  // set by the CPU while the sun direction or color is changing
const uint RTGI_FLAG_RADIANCE_HASH  = 64u;  // bin the spatial output into the radiance hash (GPU Zen 4 ch. 8)

const float RESTIR_GI_MAX_TEMPORAL_M  = 20.0;

// While the sun moves, old reservoirs hold radiance shaded under the previous sun. A low cap lets
// fresh samples win resampling within a few frames instead of competing against M = 20.
const float RESTIR_GI_MAX_TEMPORAL_M_LIGHTING_MOVE = 4.0;
const float RESTIR_GI_MAX_JACOBIAN    = 10.0;
const float RESTIR_GI_DEPTH_TOLERANCE = 0.05;
const float RESTIR_GI_NORMAL_COSINE   = 0.9;

// Exposed-space luminance ceiling for a reservoir sample's radiance. Exposure-relative so the
// clamp tracks night/day adaptation instead of a fixed nit value.
const float RESTIR_GI_MAX_EXPOSED_LUMINANCE = 16.0;

const uint  RESTIR_GI_VALIDATION_PERIOD             = 4u;
const float RESTIR_GI_VALIDATION_DISTANCE_TOLERANCE = 0.05;

struct RestirGISample
{
	vec3 position;
	vec3 normal;
	vec3 radiance;
	bool isVirtual;
};

struct RestirGIReservoir
{
	RestirGISample sampleData;
	float weightSum;
	float M;
	float W;
};

RestirGISample restirEmptySample()
{
	RestirGISample s;
	s.position  = vec3(0.0);
	s.normal    = vec3(0.0, 0.0, 1.0);
	s.radiance  = vec3(0.0);
	s.isVirtual = true;
	return s;
}

RestirGIReservoir restirEmptyReservoir()
{
	RestirGIReservoir r;
	r.sampleData = restirEmptySample();
	r.weightSum  = 0.0;
	r.M          = 0.0;
	r.W          = 0.0;
	return r;
}

float restirLuminance(vec3 radiance)
{
	return dot(radiance, vec3(0.2126, 0.7152, 0.0722));
}

vec4 restirPackSample(RestirGIReservoir r)
{
	return vec4(r.sampleData.position, r.W);
}

vec4 restirPackRadiance(RestirGIReservoir r)
{
	return vec4(clamp(r.sampleData.radiance, vec3(0.0), vec3(65504.0)), r.M);
}

vec4 restirPackAux(RestirGIReservoir r, float freshHitDistance)
{
	return vec4(
		octEncode(r.sampleData.normal),
		min(freshHitDistance, 65504.0),
		r.sampleData.isVirtual ? 1.0 : 0.0);
}

RestirGIReservoir restirUnpack(vec4 packedSample, vec4 packedRadiance, vec4 packedAux)
{
	RestirGIReservoir r;
	r.sampleData.position  = packedSample.xyz;
	r.sampleData.normal    = octDecode(packedAux.xy * 2.0 - 1.0);
	r.sampleData.radiance  = packedRadiance.rgb;
	r.sampleData.isVirtual = packedAux.w > 0.5;
	r.weightSum            = 0.0;
	r.M                    = packedRadiance.a;
	r.W                    = packedSample.w;

	bool invalid =
		any(isnan(packedSample)) || any(isinf(packedSample)) ||
		any(isnan(packedRadiance.rgb)) || r.W < 0.0;

	if (invalid)
		return restirEmptyReservoir();

	return r;
}

// Primary ray origin and near-origin back-face handling, shared by every RTGI ray that leaves a
// primary surface (trace, validation, spatial reconnection visibility). Raster and BLAS can disagree
// by a few centimetres (LOD chords on curved surfaces, interpenetrating meshes), so a ray leaving the
// raster surface can start just behind a BLAS triangle. Backfaces are culled only for the first
// stretch; past it they stay visible so single-sided walls still block light.
const float RESTIR_GI_ORIGIN_NORMAL_BIAS       = 0.003;
const float RESTIR_GI_ORIGIN_CAMERA_BIAS       = 0.002;
const float RESTIR_GI_ORIGIN_DISTANCE_BIAS     = 0.0005;
const float RESTIR_GI_BACKFACE_IGNORE_DISTANCE = 0.25;

vec3 restirPrimaryRayOrigin(vec3 position, vec3 geometricNormal, vec3 cameraPosition)
{
	float viewDistance = distance(cameraPosition, position);
	vec3  toCamera     = (cameraPosition - position) / max(viewDistance, 1e-5);

	return position +
		geometricNormal * max(RESTIR_GI_ORIGIN_NORMAL_BIAS, viewDistance * RESTIR_GI_ORIGIN_DISTANCE_BIAS) +
		toCamera * RESTIR_GI_ORIGIN_CAMERA_BIAS;
}

// Primary normals must face the viewer, or the ray origin is pushed through the surface and the
// hemisphere points into it. The normal is an interpolated vertex normal stored as RG8 octahedral
// in view space, and precision is worst at the fold edge where view-space z is near 0, i.e. at
// grazing angles. There, quantization can decode a camera-facing normal as back-facing. Mirroring
// it would flip both traces inside the surface, so anything not clearly camera-facing is rebuilt
// just above the edge-on plane instead.
void restirOrientPrimaryNormals(vec3 position, vec3 cameraPosition, inout vec3 geometricNormal, inout vec3 shadingNormal)
{
	vec3  toCamera = normalize(cameraPosition - position);
	float facing   = dot(geometricNormal, toCamera);

	if (facing >= 0.02)
		return;

	vec3 tangentialNormal = geometricNormal - toCamera * facing;
	float tangentialLength2 = dot(tangentialNormal, tangentialNormal);

	geometricNormal = tangentialLength2 > 1e-8
		? normalize(tangentialNormal * inversesqrt(tangentialLength2) + toCamera * 0.02)
		: toCamera;

	if (dot(shadingNormal, geometricNormal) < 0.05)
		shadingNormal = geometricNormal;
}

// Virtual samples (radiance cache end point, sky) hold radiance arriving along their original ray,
// whose direction is stored as -normal. They are reused by direction, not reconnected to their
// end point, which is what makes the unit Jacobian valid for them.
vec3 restirSampleDirection(RestirGISample s, vec3 primaryPosition)
{
	if (s.isVirtual)
		return -s.normal;

	vec3  toSample = s.position - primaryPosition;
	float length2  = dot(toSample, toSample);

	return length2 > 1e-8 ? toSample * inversesqrt(length2) : vec3(0.0);
}

vec3 restirSampleDirection(RestirGIReservoir r, vec3 primaryPosition)
{
	return restirSampleDirection(r.sampleData, primaryPosition);
}

// Reconnection visibility end point. Virtual samples are tested along their own direction
// out to their stored distance, so the ray matches the radiance being reused.
vec3 restirVisibilityTarget(RestirGISample s, vec3 origin)
{
	if (!s.isVirtual)
		return s.position;

	return origin + restirSampleDirection(s, origin) * distance(origin, s.position);
}

// Unnormalized diffuse integrand at the primary: luminance(Lo) * cos.
float restirTargetPdf(RestirGISample s, vec3 primaryPosition, vec3 primaryNormal)
{
	float cosine = dot(primaryNormal, restirSampleDirection(s, primaryPosition));

	return max(cosine, 0.0) * restirLuminance(s.radiance);
}

vec3 restirClampRadiance(vec3 radiance, float preExposure)
{
	float exposedLuminance = restirLuminance(radiance) * preExposure;

	if (exposedLuminance <= RESTIR_GI_MAX_EXPOSED_LUMINANCE)
		return radiance;

	return radiance * (RESTIR_GI_MAX_EXPOSED_LUMINANCE / exposedLuminance);
}

// 1 = unchanged, 0 = fully changed. Drives how much temporal confidence a revalidated sample keeps.
float restirRadianceSimilarity(vec3 previousRadiance, vec3 currentRadiance)
{
	float previousLuminance = restirLuminance(previousRadiance);
	float currentLuminance  = restirLuminance(currentRadiance);
	float largest           = max(previousLuminance, currentLuminance);

	if (largest <= 1e-6)
		return 1.0;

	return min(previousLuminance, currentLuminance) / largest;
}

bool restirUpdate(inout RestirGIReservoir r, RestirGISample candidate, float weight, float candidateM, float random)
{
	r.weightSum += weight;
	r.M         += candidateM;

	if (weight > 0.0 && random * r.weightSum < weight)
	{
		r.sampleData = candidate;
		return true;
	}

	return false;
}

void restirFinalize(inout RestirGIReservoir r, float selectedTargetPdf)
{
	r.W = (selectedTargetPdf > 0.0 && r.M > 0.0)
		? r.weightSum / (r.M * selectedTargetPdf)
		: 0.0;
}

// d(omega at toPosition) / d(omega at fromPosition) for a sample point reconnected
// from the primary that generated it (fromPosition) to a new primary (toPosition).
float restirReconnectionJacobian(RestirGISample s, vec3 fromPosition, vec3 toPosition)
{
	if (s.isVirtual)
		return 1.0;

	vec3 sampleToFrom = fromPosition - s.position;
	vec3 sampleToTo   = toPosition - s.position;

	float distanceFrom2 = dot(sampleToFrom, sampleToFrom);
	float distanceTo2   = dot(sampleToTo, sampleToTo);

	if (distanceFrom2 <= 1e-8 || distanceTo2 <= 1e-8)
		return 0.0;

	float cosineFrom = abs(dot(s.normal, sampleToFrom * inversesqrt(distanceFrom2)));
	float cosineTo   = abs(dot(s.normal, sampleToTo * inversesqrt(distanceTo2)));

	if (cosineFrom <= 1e-4)
		return 0.0;

	return (cosineTo / cosineFrom) * (distanceFrom2 / distanceTo2);
}

// Demodulated diffuse signal (E / pi) for the denoiser, same domain as a cosine-sampled 1spp estimate.
vec3 restirResolveSignal(RestirGIReservoir r, vec3 primaryPosition, vec3 primaryNormal)
{
	if (r.W <= 0.0)
		return vec3(0.0);

	float cosine = max(dot(primaryNormal, restirSampleDirection(r, primaryPosition)), 0.0);

	return r.sampleData.radiance * (cosine * r.W / PI);
}

#endif