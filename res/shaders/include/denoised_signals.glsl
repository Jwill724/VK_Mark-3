#ifndef DENOISED_SIGNALS_GLSL
#define DENOISED_SIGNALS_GLSL

#extension GL_GOOGLE_include_directive : require

#include "common.glsl"
#include "depth.glsl"

// Full-res reads of half-res denoiser outputs, shared by opaque lighting and the debug views.
// Half-res texel h was traced from full-res pixel 2h + 1; every weight compares against that pixel.

const float HALF_RES_UPSAMPLE_DEPTH_SCALE    = 0.02;
const float HALF_RES_UPSAMPLE_NORMAL_POWER   = 8.0;
const float HALF_RES_UPSAMPLE_MATCH_WEIGHT   = 0.1;
const float HALF_RES_UPSAMPLE_NORMAL_PENALTY = 4.0;
const float HALF_RES_UPSAMPLE_FAR            = 3.402823e38;

struct HalfResSource
{
	float viewZ;
	vec3  normalVS;
	bool  valid;
};

ivec2 HalfResSourcePixel(ivec2 halfPixel, vec2 vpSize)
{
	return clamp(halfPixel * 2 + 1, ivec2(0), ivec2(vpSize) - 1);
}

HalfResSource HalfResLoadSource(SceneData scene, ivec2 fullPixel)
{
	float rawDepth = SampleTextureFetch(scene.renderTargetIDs.depthResolvedID, fullPixel, 0).r;

	HalfResSource source;
	source.valid    = rawDepth > 0.0;
	source.viewZ    = source.valid
		? screenToViewDepth(rawDepth, scene.depthLinearizeMult, scene.depthLinearizeAdd)
		: HALF_RES_UPSAMPLE_FAR;
	source.normalVS = octDecode(
		SampleTextureFetch(scene.renderTargetIDs.viewNormalsID, fullPixel, 0).rg * 2.0 - 1.0);

	return source;
}

float HalfResMatchWeight(HalfResSource center, HalfResSource sampleSource)
{
	if (!sampleSource.valid)
		return 0.0;

	float depthWeight = exp(
		-abs(sampleSource.viewZ - center.viewZ) /
		max(center.viewZ * HALF_RES_UPSAMPLE_DEPTH_SCALE, 1e-4));

	float normalWeight = pow(
		saturate(dot(center.normalVS, sampleSource.normalVS)),
		HALF_RES_UPSAMPLE_NORMAL_POWER);

	return depthWeight * normalWeight;
}

float HalfResMismatch(HalfResSource center, HalfResSource sampleSource)
{
	if (!sampleSource.valid)
		return HALF_RES_UPSAMPLE_FAR;

	float depthMismatch =
		abs(sampleSource.viewZ - center.viewZ) /
		max(center.viewZ * HALF_RES_UPSAMPLE_DEPTH_SCALE, 1e-4);

	float normalMismatch =
		(1.0 - saturate(dot(center.normalVS, sampleSource.normalVS))) *
		HALF_RES_UPSAMPLE_NORMAL_PENALTY;

	return depthMismatch + normalMismatch;
}

struct HalfResUpsampleTaps
{
	ivec2 texel[4];
	float weight[4];
	float weightSum;
	bool  matched;
	ivec2 fallbackTexel;
};

HalfResUpsampleTaps HalfResComputeTaps(SceneData scene, ivec2 fullPixel, vec2 halfTexel)
{
	vec2  vpSize     = scene.renderExtentSize.xy;
	ivec2 halfExtent = max(ivec2(floor(vec2(1.0) / halfTexel + 0.5)), ivec2(1));
	ivec2 halfMax    = halfExtent - 1;

	vec2  halfPosition = (vec2(fullPixel) - 1.0) * 0.5;
	ivec2 base         = ivec2(floor(halfPosition));
	vec2  fraction     = halfPosition - vec2(base);

	float bilinear[4] = float[4](
		(1.0 - fraction.x) * (1.0 - fraction.y),
		fraction.x * (1.0 - fraction.y),
		(1.0 - fraction.x) * fraction.y,
		fraction.x * fraction.y);

	ivec2 offsets[4] = ivec2[4](ivec2(0, 0), ivec2(1, 0), ivec2(0, 1), ivec2(1, 1));

	HalfResSource center = HalfResLoadSource(scene, fullPixel);

	HalfResUpsampleTaps taps;
	taps.weightSum = 0.0;

	float bestMatch = 0.0;

	for (int tapIndex = 0; tapIndex < 4; ++tapIndex)
	{
		ivec2 halfPixel = clamp(base + offsets[tapIndex], ivec2(0), halfMax);

		HalfResSource sampleSource = HalfResLoadSource(scene, HalfResSourcePixel(halfPixel, vpSize));
		float match = HalfResMatchWeight(center, sampleSource);

		taps.texel[tapIndex]  = halfPixel;
		taps.weight[tapIndex] = bilinear[tapIndex] * match;
		taps.weightSum       += taps.weight[tapIndex];

		bestMatch = max(bestMatch, match);
	}

	taps.matched       = bestMatch >= HALF_RES_UPSAMPLE_MATCH_WEIGHT && taps.weightSum > 1e-5;
	taps.fallbackTexel = taps.texel[0];

	if (taps.matched)
		return taps;

	float bestMismatch = HALF_RES_UPSAMPLE_FAR;

	for (int offsetY = -1; offsetY <= 2; ++offsetY)
	{
		for (int offsetX = -1; offsetX <= 2; ++offsetX)
		{
			ivec2 halfPixel = clamp(base + ivec2(offsetX, offsetY), ivec2(0), halfMax);

			HalfResSource sampleSource = HalfResLoadSource(scene, HalfResSourcePixel(halfPixel, vpSize));
			float mismatch = HalfResMismatch(center, sampleSource);

			if (mismatch < bestMismatch)
			{
				bestMismatch       = mismatch;
				taps.fallbackTexel = halfPixel;
			}
		}
	}

	return taps;
}

vec4 SampleHalfResBilateral(
	SceneData scene,
	uint halfResTargetID,
	ivec2 fullPixel,
	vec2 halfTexel)
{
	HalfResUpsampleTaps taps = HalfResComputeTaps(scene, fullPixel, halfTexel);

	if (!taps.matched)
		return SampleTextureFetch(halfResTargetID, taps.fallbackTexel, 0);

	vec4 sum = vec4(0.0);

	for (int tapIndex = 0; tapIndex < 4; ++tapIndex)
		sum += SampleTextureFetch(halfResTargetID, taps.texel[tapIndex], 0) * taps.weight[tapIndex];

	return sum / taps.weightSum;
}

void SampleHalfResBilateralPair(
	SceneData scene,
	uint halfResTargetA,
	uint halfResTargetB,
	ivec2 fullPixel,
	vec2 halfTexel,
	out vec4 outA,
	out vec4 outB)
{
	HalfResUpsampleTaps taps = HalfResComputeTaps(scene, fullPixel, halfTexel);

	if (!taps.matched)
	{
		outA = SampleTextureFetch(halfResTargetA, taps.fallbackTexel, 0);
		outB = SampleTextureFetch(halfResTargetB, taps.fallbackTexel, 0);
		return;
	}

	vec4 sumA = vec4(0.0);
	vec4 sumB = vec4(0.0);

	for (int tapIndex = 0; tapIndex < 4; ++tapIndex)
	{
		sumA += SampleTextureFetch(halfResTargetA, taps.texel[tapIndex], 0) * taps.weight[tapIndex];
		sumB += SampleTextureFetch(halfResTargetB, taps.texel[tapIndex], 0) * taps.weight[tapIndex];
	}

	outA = sumA / taps.weightSum;
	outB = sumB / taps.weightSum;
}

vec3 reflectExpandRadiance(vec3 compressed, float exponent)
{
	float maxComponent = max(max(compressed.r, compressed.g), max(compressed.b, 1e-7));
	return compressed * pow(maxComponent, 1.0 / exponent - 1.0);
}

#endif