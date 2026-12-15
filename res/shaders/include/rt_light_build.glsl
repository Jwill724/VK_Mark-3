#ifndef RT_LIGHT_BUILD_GLSL
#define RT_LIGHT_BUILD_GLSL

#extension GL_GOOGLE_include_directive : require

// Shared by the RT_Light_Build dispatches only (push block). Consumers include rt_lights.glsl.

#include "rt_lights.glsl"

const uint RT_LIGHT_BUILD_EMISSIVE = 1u << 0;
const uint RT_LIGHT_BUILD_REGIR    = 1u << 1;

// 1:1 with RTLightPush in FrameResources.h
layout(push_constant) uniform RTLightPushBlock
{
	uint  analyticCount;
	uint  rtInstanceCount;
	uint  flags;
	uint  frameIndex;

	uint  triangleBudget;
	uint  gridSlots;
	uint  gridBuildCandidates;
	float gatherDistance;

	float triangleMaxRange;
	float minTriangleLuminance;
	uint  gridHistory;          // last frame's slot M is capped at gridHistory x this frame's candidates; 0 = off
	float pad0;
} lp;

// Instance weights are binned one octave per bin, 2^-32 .. 2^31.
uint rtEmissiveWeightBin(float weight)
{
	return uint(clamp(floor(log2(max(weight, 1e-30))) + 32.0, 0.0, float(RT_EMISSIVE_HISTOGRAM_BINS - 1u)));
}

uint rtLightBuildHash(uint value)
{
	value ^= value >> 16u;
	value *= 0x7FEB352Du;
	value ^= value >> 15u;
	value *= 0x846CA68Bu;
	value ^= value >> 16u;
	return value;
}

float rtLightBuildRandom(inout uint state)
{
	state = rtLightBuildHash(state + 0x9E3779B9u);
	return float(state >> 8u) / 16777216.0;
}

#endif
