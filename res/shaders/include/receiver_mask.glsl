#ifndef RECEIVER_MASK_GLSL
#define RECEIVER_MASK_GLSL

#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

// Per-cascade light-space grid of visible shadow receivers, built each frame from the
// late Hi-Z (+ visible transparent instances). Each cell stores the max cascade NDC z of
// any receiver whose filter footprint touches it, encoded as floatBitsToUint(z + 1.0) so
// 0 means "no receiver". Layout per cascade: raw marks, then a dilated max pyramid.

const uint RECEIVER_MASK_RES            = 128u;
const uint RECEIVER_MASK_LEVELS         = 8u;                       // 128 -> 1
const uint RECEIVER_MASK_RAW_CELLS      = RECEIVER_MASK_RES * RECEIVER_MASK_RES;
const uint RECEIVER_MASK_PYRAMID_CELLS  = 21845u;                   // sum of 4^l, l = 0..7
const uint RECEIVER_MASK_CASCADE_STRIDE = RECEIVER_MASK_RAW_CELLS + RECEIVER_MASK_PYRAMID_CELLS;
const uint RECEIVER_MASK_HEADER_WORDS   = 4u;
const uint RECEIVER_MASK_TOTAL_WORDS    = RECEIVER_MASK_HEADER_WORDS + MAX_CASCADES * RECEIVER_MASK_CASCADE_STRIDE;
const uint RECEIVER_MASK_MAX_DILATION   = 8u;

const uint RECEIVER_MASK_LEVEL_OFFSET[RECEIVER_MASK_LEVELS] = uint[](
	0u, 16384u, 20480u, 21504u, 21760u, 21824u, 21840u, 21844u);

// build side: written and re-read across barriers inside one workgroup
layout(buffer_reference, scalar) coherent buffer ShadowReceiverMaskBuildBuffer {
	uint header[RECEIVER_MASK_HEADER_WORDS];   // x = frame stamp of the build
	uint cells[];
};
ShadowReceiverMaskBuildBuffer getShadowReceiverMaskBuildBuffer() {
	return ShadowReceiverMaskBuildBuffer(getABTFrameAddress(ABT_ShadowReceiverMask));
}

// query side
layout(buffer_reference, scalar) readonly buffer ShadowReceiverMaskBuffer {
	uint header[RECEIVER_MASK_HEADER_WORDS];
	uint cells[];
};
ShadowReceiverMaskBuffer getShadowReceiverMaskBuffer() {
	return ShadowReceiverMaskBuffer(getABTFrameAddress(ABT_ShadowReceiverMask));
}

uint receiverMaskRawBase(uint cascade)
{
	return cascade * RECEIVER_MASK_CASCADE_STRIDE;
}

uint receiverMaskLevelBase(uint cascade, uint level)
{
	return cascade * RECEIVER_MASK_CASCADE_STRIDE
		 + RECEIVER_MASK_RAW_CELLS
		 + RECEIVER_MASK_LEVEL_OFFSET[level];
}

uint encodeReceiverDepth(float ndcZ)
{
	return floatBitsToUint(clamp(ndcZ, 0.0, 1.0) + 1.0);
}

float decodeReceiverDepth(uint encoded)
{
	return uintBitsToFloat(encoded) - 1.0;
}

// NDC xy in [-1, 1] -> fine cell rect, clamped. False if fully outside the cascade tile.
bool receiverMaskCellRect(vec2 ndcMin, vec2 ndcMax, out ivec2 cellMin, out ivec2 cellMax)
{
	if (ndcMax.x < -1.0 || ndcMin.x > 1.0 || ndcMax.y < -1.0 || ndcMin.y > 1.0)
	{
		cellMin = ivec2(0);
		cellMax = ivec2(-1);
		return false;
	}

	const float res = float(RECEIVER_MASK_RES);
	const int   last = int(RECEIVER_MASK_RES) - 1;

	cellMin = clamp(ivec2(floor((ndcMin * 0.5 + 0.5) * res)), ivec2(0), ivec2(last));
	cellMax = clamp(ivec2(floor((ndcMax * 0.5 + 0.5) * res)), ivec2(0), ivec2(last));
	return true;
}

// stamp is frameNumber + 1 so a zero-filled buffer never reads as valid
uint receiverMaskStamp(uint frameNumber)
{
	return frameNumber + 1u;
}

bool receiverMaskValid(ShadowReceiverMaskBuffer mask, uint frameNumber)
{
	return mask.header[0] == receiverMaskStamp(frameNumber);
}

// Conservative caster test: can a caster with this world AABB land in any receiver's
// filter footprint for this cascade? Cascade projection is orthographic (affine).
bool casterReachesReceivers(
	ShadowReceiverMaskBuffer mask,
	uint cascade,
	mat4 cascadeVP,
	vec3 centerWS,
	vec3 extentWS)
{
	mat3 linearPart = mat3(cascadeVP);
	mat3 absLinear  = mat3(abs(linearPart[0]), abs(linearPart[1]), abs(linearPart[2]));

	vec3 centerClip = (cascadeVP * vec4(centerWS, 1.0)).xyz;
	vec3 extentClip = absLinear * extentWS;

	vec3 casterMin = centerClip - extentClip;
	vec3 casterMax = centerClip + extentClip;

	ivec2 cellMin;
	ivec2 cellMax;
	if (!receiverMaskCellRect(casterMin.xy, casterMax.xy, cellMin, cellMax)) return false;

	int  span  = max(cellMax.x - cellMin.x, cellMax.y - cellMin.y);
	uint level = (span == 0) ? 0u : min(uint(findMSB(span)) + 1u, RECEIVER_MASK_LEVELS - 1u);

	ivec2 levelMin = cellMin >> int(level);
	ivec2 levelMax = cellMax >> int(level);
	uint  levelRes = RECEIVER_MASK_RES >> level;
	uint  base     = receiverMaskLevelBase(cascade, level);

	uint farthestReceiver = 0u;
	for (int y = levelMin.y; y <= levelMax.y; ++y)
	{
		for (int x = levelMin.x; x <= levelMax.x; ++x)
		{
			farthestReceiver = max(farthestReceiver, mask.cells[base + uint(y) * levelRes + uint(x)]);
		}
	}

	if (farthestReceiver == 0u) return false;

	// LESS depth compare: caster must sit at or in front of (toward the light) the farthest receiver
	return casterMin.z <= decodeReceiverDepth(farthestReceiver);
}

#endif
