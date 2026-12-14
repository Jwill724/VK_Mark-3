#ifndef RTGI_RAY_SORT_GLSL
#define RTGI_RAY_SORT_GLSL

#extension GL_GOOGLE_include_directive : require

#include "rtgi_common.glsl"
#include "rt_hit_queue.glsl"

// RTGI ray sort: reorders RT_RAY_SLOT_GI before the BVH trace so neighbouring lanes walk similar
// parts of the BVH. Pixel order already keeps origins coherent; the cosine directions are what
// scatter, so the key is a coarse screen tile (origin locality) + an octahedral direction cell.
//
//   rtgi_raygen.comp        appends the miss as before, then takes a rank in its key's bin
//   rt_hit_bin_scan.comp    countSource = RT_RAY_SLOT_GI + 1 -> bin offsets + trace args
//   rt_ray_sort_scatter.comp sorted pixel list (hit queue pathLists[0])
//   rtgi_ray_trace(_inline) / rtgi_ray_shade read pixels through rtgiRayPixel()
//
// Set by the RTGI pass on its push copy when Profiler::enableRTGIRaySort is on; no CPU header
// mirrors it. 1:1 with RTGI_FLAG_RAY_SORT in RayTracedGlobaIlluminationPass.cpp.
const uint RTGI_FLAG_RAY_SORT = 128u;

// 2 * (tile bits + direction bits) per axis must equal log2(RT_HIT_BIN_COUNT) = 12.
const uint RTGI_RAY_SORT_TILE_BITS = 3u;  // 8 x 8 screen tiles
const uint RTGI_RAY_SORT_DIR_BITS  = 3u;  // 8 x 8 octahedral direction cells

bool rtgiRaySortEnabled()
{
	return (gp.flags & RTGI_FLAG_RAY_SORT) != 0u;
}

uint rtgiRaySortKey(ivec2 px, vec3 rayDir)
{
	const uint tileCells = 1u << RTGI_RAY_SORT_TILE_BITS;
	const uint dirCells  = 1u << RTGI_RAY_SORT_DIR_BITS;

	uvec2 tile = min(
		uvec2(vec2(px) * float(tileCells) / gp.halfResSize),
		uvec2(tileCells - 1u));

	uvec2 dirCell = min(
		uvec2(octEncode(rayDir) * float(dirCells)),
		uvec2(dirCells - 1u));

	uint tileIndex = tile.x | (tile.y << RTGI_RAY_SORT_TILE_BITS);
	uint dirIndex  = dirCell.x | (dirCell.y << RTGI_RAY_SORT_DIR_BITS);

	return (tileIndex << (2u * RTGI_RAY_SORT_DIR_BITS)) | dirIndex;
}

// Packed pixel of the rayIndex-th RT ray, in sorted order when the ray sort ran this frame.
uint rtgiRayPixel(uint rayIndex)
{
	if (rtgiRaySortEnabled())
		return rtHitLoadSortedRay(getRTHitQueueBuffer(), gp.rayCapacity, rayIndex);

	return getRTRayListBuffer().payload[gp.rayBase + rayIndex];
}

#endif
