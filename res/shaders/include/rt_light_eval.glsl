#ifndef RT_LIGHT_EVAL_GLSL
#define RT_LIGHT_EVAL_GLSL

#extension GL_GOOGLE_include_directive : require

// Light sample evaluation for the RT light list, without visibility. Shared by rt_shade.glsl
// and the RT light debug views, which run on the graphics queue and cannot trace.

#include "lighting.glsl"
#include "rt_lights.glsl"

float rtRandom(inout uint state)
{
	state = state * 747796405u + 2891336453u;
	uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
	word = (word >> 22u) ^ word;
	return float(word >> 8u) / 16777216.0;
}

const float RT_TRIANGLE_LIGHT_MIN_DISTANCE2 = 0.01;
const float RT_TRIANGLE_LIGHT_SHADOW_STOP   = 0.005;  // fraction of the distance kept short of the emitter

struct RTLightEval
{
	vec3  radiance;      // unshadowed contribution of this light sample
	vec3  shadowTarget;
	float shadowStop;    // distance the shadow ray stops short of shadowTarget
};

// One sample of a light from the RT light list. Triangles are sampled uniformly by area, and the
// returned radiance already divides by that pdf (L * cos * A / d^2), so every light type feeds the
// same RIS estimator with its selection pdf alone. Triangles fade out over their range like analytic
// lights do over their radius.
RTLightEval rtEvaluateLight(RTLight light, Surface hs, bool includeSpecular, vec3 cameraPosition, inout uint rngState)
{
	RTLightEval eval;
	eval.radiance     = vec3(0.0);
	eval.shadowTarget = light.position;
	eval.shadowStop   = 0.01;

	if (light.type == RT_LIGHT_TYPE_TRIANGLE)
	{
		float sampleU = rtRandom(rngState);
		float sampleV = rtRandom(rngState);
		float rootU   = sqrt(sampleU);

		vec3 samplePoint =
			light.position +
			light.edgeA * (rootU * (1.0 - sampleV)) +
			light.edgeB * (rootU * sampleV);

		vec3  toSample  = samplePoint - hs.worldPos;
		float distance2 = dot(toSample, toSample);
		float distance  = sqrt(distance2);

		if (distance >= light.range || distance2 < 1e-8)
			return eval;

		vec3 L = toSample / distance;

		vec3  faceCross = cross(light.edgeA, light.edgeB);
		float twiceArea = length(faceCross);

		if (twiceArea <= 0.0)
			return eval;

		float cosLight = dot(-L, faceCross / twiceArea);

		if ((light.flags & RT_LIGHT_FLAG_DOUBLE_SIDED) != 0u)
			cosLight = abs(cosLight);

		if (cosLight <= 0.0)
			return eval;

		vec3 irradiance =
			light.radiance *
			(cosLight * 0.5 * twiceArea / max(distance2, RT_TRIANGLE_LIGHT_MIN_DISTANCE2)) *
			radiusAttenuation(distance, light.range);

		float irradianceLuminance = rtLuminance(irradiance);

		if (irradianceLuminance <= LIGHT_CULL_NITS)
			return eval;

		irradiance *= smoothstep(LIGHT_CULL_NITS, LIGHT_CULL_NITS * 4.0, irradianceLuminance);

		LightSample lightSample = evaluateDirectional(hs, L, irradiance);

		if (lightSample.NdotL <= 0.0)
			return eval;

		eval.radiance     = includeSpecular ? lightSample.diffuse + lightSample.specular : lightSample.diffuse;
		eval.shadowTarget = samplePoint;
		eval.shadowStop   = max(0.01, distance * RT_TRIANGLE_LIGHT_SHADOW_STOP);
		return eval;
	}

	if (light.type == RT_LIGHT_TYPE_POINT || light.type == RT_LIGHT_TYPE_SPOT)
	{
		LocalLight local = rtLoadLocalLight(light);

		LightSample lightSample = evaluateLocalLight(local, hs, cameraPosition);

		if (lightSample.NdotL <= 0.0)
			return eval;

		eval.radiance     = includeSpecular ? lightSample.diffuse + lightSample.specular : lightSample.diffuse;
		eval.shadowTarget = local.position;
		eval.shadowStop   = max(local.sourceRadius, 0.01);
	}

	return eval;
}

#endif
