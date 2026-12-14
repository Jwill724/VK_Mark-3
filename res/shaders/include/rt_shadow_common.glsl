#ifndef RTSHADOW_COMMON_GLSL
#define RTSHADOW_COMMON_GLSL

#extension GL_GOOGLE_include_directive : require

#include "rt_params.glsl"
#include "depth.glsl"

layout(push_constant) uniform RTShadowPush
{
	vec2 resolution;
	vec2 invResolution;

	RTShadowParams shadow;

	uint rayBase;
	uint rayCapacity;

	// Maximum rays per pixel in refined tiles. 1 = base ray only.
	uint penumbraRays;

	// Receivers past this view depth get no ray (raster far field). 0 = unlimited.
	float maxReceiverDistance;

	uint shadowSTBNID;

	// Tiles whose narrowest base penumbra is at least this wide (pixels) skip refine; SIGMA filters them. 0 = always refine.
	float refineMaxRadiusPx;
	// Base-ray variation range a tile is ramped across, from 1 ray to penumbraRays.
	float refineVariationLow;
	float refineVariationHigh;
} sp;

#endif