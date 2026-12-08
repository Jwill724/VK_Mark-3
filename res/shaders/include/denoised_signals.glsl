#ifndef DENOISED_SIGNALS_GLSL
#define DENOISED_SIGNALS_GLSL

#extension GL_GOOGLE_include_directive : require

#include "common.glsl"
#include "depth.glsl"

// Full-res reads of half-res denoiser outputs, shared by opaque lighting and the debug views.

vec4 SampleHalfResBilateral(
	SceneData scene,
	uint halfResTargetID,
	vec2 uv,
	vec2 halfTexel,
	float centerViewZ)
{
	vec2 hp = uv / halfTexel - 0.5;
	ivec2 base = ivec2(floor(hp));
	vec2 f = hp - vec2(base);

	float bw[4] = float[4](
		(1.0 - f.x) * (1.0 - f.y),
		f.x * (1.0 - f.y),
		(1.0 - f.x) * f.y,
		f.x * f.y);

	ivec2 off[4] = ivec2[4](
		ivec2(0, 0),
		ivec2(1, 0),
		ivec2(0, 1),
		ivec2(1, 1));

	ivec2 halfExtent = max(
		ivec2(floor(vec2(1.0) / halfTexel + 0.5)),
		ivec2(1));
	ivec2 halfMax = halfExtent - 1;

	vec2 vpSize = scene.renderExtentSize.xy;

	vec4 sum = vec4(0.0);
	float wsum = 0.0;

	for (int i = 0; i < 4; ++i)
	{
		ivec2 h = clamp(base + off[i], ivec2(0), halfMax);
		vec2 huv = (vec2(h) + 0.5) * halfTexel;
		ivec2 full = clamp(
			ivec2(huv * vpSize),
			ivec2(0),
			ivec2(vpSize) - 1);

		float rawDepth = SampleTextureFetch(scene.renderTargetIDs.depthResolvedID, full, 0).r;
		float z = screenToViewDepth(
			rawDepth,
			scene.depthLinearizeMult,
			scene.depthLinearizeAdd);

		float w = bw[i] * exp(
			-abs(z - centerViewZ) /
			max(centerViewZ * 0.02, 1e-4));

		sum += SampleTextureFetch(halfResTargetID, h, 0) * w;
		wsum += w;
	}

	return wsum > 1e-5
		? sum / wsum
		: SampleTextureFetch(halfResTargetID, clamp(base, ivec2(0), halfMax), 0);
}

// Same weights as SampleHalfResBilateral, depth taps shared across both targets.
void SampleHalfResBilateralPair(
	SceneData scene,
	uint halfResTargetA,
	uint halfResTargetB,
	vec2 uv,
	vec2 halfTexel,
	float centerViewZ,
	out vec4 outA,
	out vec4 outB)
{
	vec2 hp = uv / halfTexel - 0.5;
	ivec2 base = ivec2(floor(hp));
	vec2 f = hp - vec2(base);

	float bw[4] = float[4](
		(1.0 - f.x) * (1.0 - f.y),
		f.x * (1.0 - f.y),
		(1.0 - f.x) * f.y,
		f.x * f.y);

	ivec2 off[4] = ivec2[4](
		ivec2(0, 0),
		ivec2(1, 0),
		ivec2(0, 1),
		ivec2(1, 1));

	ivec2 halfExtent = max(
		ivec2(floor(vec2(1.0) / halfTexel + 0.5)),
		ivec2(1));
	ivec2 halfMax = halfExtent - 1;

	vec2 vpSize = scene.renderExtentSize.xy;

	vec4 sumA = vec4(0.0);
	vec4 sumB = vec4(0.0);
	float wsum = 0.0;

	for (int i = 0; i < 4; ++i)
	{
		ivec2 h = clamp(base + off[i], ivec2(0), halfMax);
		vec2 huv = (vec2(h) + 0.5) * halfTexel;
		ivec2 full = clamp(
			ivec2(huv * vpSize),
			ivec2(0),
			ivec2(vpSize) - 1);

		float rawDepth = SampleTextureFetch(scene.renderTargetIDs.depthResolvedID, full, 0).r;
		float z = screenToViewDepth(
			rawDepth,
			scene.depthLinearizeMult,
			scene.depthLinearizeAdd);

		float w = bw[i] * exp(
			-abs(z - centerViewZ) /
			max(centerViewZ * 0.02, 1e-4));

		sumA += SampleTextureFetch(halfResTargetA, h, 0) * w;
		sumB += SampleTextureFetch(halfResTargetB, h, 0) * w;
		wsum += w;
	}

	if (wsum > 1e-5)
	{
		outA = sumA / wsum;
		outB = sumB / wsum;
		return;
	}

	ivec2 nearest = clamp(base, ivec2(0), halfMax);
	outA = SampleTextureFetch(halfResTargetA, nearest, 0);
	outB = SampleTextureFetch(halfResTargetB, nearest, 0);
}

vec3 reflectExpandRadiance(vec3 compressed, float exponent)
{
	float maxComponent = max(max(compressed.r, compressed.g), max(compressed.b, 1e-7));
	return compressed * pow(maxComponent, 1.0 / exponent - 1.0);
}

#endif
