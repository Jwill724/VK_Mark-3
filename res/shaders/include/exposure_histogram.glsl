#ifndef EXPOSURE_HISTOGRAM_GLSL
#define EXPOSURE_HISTOGRAM_GLSL

#extension GL_GOOGLE_include_directive  : require

#include "common.glsl"
#include "depth.glsl"
#include "froxel.glsl"

const uint EXP_HIST_BINS = 128u;
const uint EXP_HIST_PACKED = EXP_HIST_BINS / 4u;
const uint EXP_HEADER_RECORDS = 4u;
const uint EXP_TILE_RECORDS = EXP_HIST_PACKED + 1u;

// Log2 of UNEXPOSED luminance, not camera EV100.
const float EXP_LOG_MIN = -20.0;
const float EXP_LOG_MAX = 24.0;
const float EXP_LOG_STEP = (EXP_LOG_MAX - EXP_LOG_MIN) / float(EXP_HIST_BINS);

// Fractions of valid, weighted samples. Not luminance thresholds.
const float EXP_LOW_PERCENT = 0.10;
const float EXP_HIGH_PERCENT = 0.90;
const float EXP_HIGHLIGHT_PERCENT = 0.95;

const float EXP_CALIBRATION = 8.0;
const float EXP_SCALE = 1.2;

// Broad-highlight guard; a single extreme emitter cannot set its magnitude.
const float EXP_HIGHLIGHT_BUDGET = 4.0;
const float EXP_MAX_HIGHLIGHT_DARKEN_EV = 2.0;

const float EXP_SUPPORT_HOLD = 0.02;
const float EXP_SUPPORT_FULL = 0.10;
const float EXP_DEADBAND_EV = 0.10;
const float EXP_TRANSITION_EV = 1.0;

bool exposureFinite(float value)
{
	return !isnan(value) && !isinf(value);
}

bool exposureFiniteRGB(vec3 value)
{
	return !any(isnan(value)) && !any(isinf(value));
}

uint exposureTileBase(uint tile)
{
	return EXP_HEADER_RECORDS + tile * EXP_TILE_RECORDS;
}

float exposureBinLog(uint bin)
{
	return EXP_LOG_MIN + (float(bin) + 0.5) * EXP_LOG_STEP;
}

// Both inputs must use this frame's frozen pre-exposure.
// Input scene must not already contain this froxel fog contribution.
vec3 exposureSceneWithFog(
	sampler3D fogTexture, vec2 uv, float rawDepth,
	vec3 sceneHDR, vec2 fogClips, uint fogEnabled)
{
	if (fogEnabled == 0u)
		return sceneHDR;

	SceneData scene = getSceneData();
	float viewDepth = rawDepth <= DEPTH_EPSILON_REVERSED_Z
		? fogClips.y
		: screenToViewDepth(
			rawDepth, scene.depthLinearizeMult, scene.depthLinearizeAdd);

	return applyFroxelFog(
		fogTexture, uv, viewDepth, sceneHDR, fogClips.x, fogClips.y);
}

#endif
