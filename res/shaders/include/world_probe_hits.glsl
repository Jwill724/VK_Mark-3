#ifndef WORLD_PROBE_HITS_GLSL
#define WORLD_PROBE_HITS_GLSL

#include "common.glsl"

const uint WP_RAYS_PER_PROBE = 64u;
const uint WP_HIT_INVALID = 0xFFFFFFFFu;

// One record per octahedral texel. Quarter traces store the shared hit in all four texels of its 2x2 block.
struct WPHitRecord
{
	uint  instanceID;
	uint  primID;
	uint  bary;
	float distance;
};

layout(buffer_reference, scalar) buffer WorldProbeHitBuffer
{
	WPHitRecord records[];
};

WorldProbeHitBuffer getWorldProbeHitBuffer()
{
	return WorldProbeHitBuffer(getABTGlobalAddress(ABT_WorldProbeHits));
}

#endif