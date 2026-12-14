#ifndef RADIANCE_HASHMAP_GLSL
#define RADIANCE_HASHMAP_GLSL

#extension GL_GOOGLE_include_directive : require

#include "common.glsl"

// Hash-Based Hierarchical Radiance Binning (GPU Zen 4, chapter 8).
//
// Radiance is binned into world-space cells whose size scales with the sample's hit distance:
// near hits keep fine spatial detail, far hits share large cells and only coarse direction.
//
// Keys   (ABT_RadianceHashKeys)   : one uint per slot, RADIANCE_HASH_EMPTY_KEY when free.
// Values (ABT_RadianceHashValues) : RADIANCE_HASH_VALUE_STRIDE uints per slot, cleared to 0.
//   [0]    sample count
//   [1..3] exposed linear rgb, unsigned fixed point
//   [4..6] exposed SH1 (direction * Y), signed fixed point stored as two's complement
//   [7]    unused
//
// Per-pixel slot target (RTGIHashSlot, R32UI): slot index, or RADIANCE_HASH_PIXEL_UNCACHED when
// the pixel keeps its own signal (hit inside the first cascade, no sample, table full).
// The uncached radiance is already in the NRD SH inputs, so the slot target never needs the
// chapter's RGBE fallback.

const uint  RADIANCE_HASH_EMPTY_KEY            = 0xFFFFFFFFu;
const uint  RADIANCE_HASH_INVALID_SLOT         = 0xFFFFFFFFu;
const uint  RADIANCE_HASH_PIXEL_UNCACHED       = 0xFFFFFFFFu;
const uint  RADIANCE_HASH_MAX_SEARCH_ATTEMPTS  = 8u;
const uint  RADIANCE_HASH_VALUE_STRIDE         = 8u;
const uint  RADIANCE_HASH_CAPACITY_MASK        = RADIANCE_HASH_CAPACITY - 1u;

// 128 * 1024 * 8192 = 2^30: rgb sums fit uint32 and SH1 sums fit int32 at the cap.
const uint  RADIANCE_HASH_MAX_SAMPLES_PER_SLOT = 8192u;
const float RADIANCE_HASH_FIXED_POINT_SCALE    = 1024.0;
const float RADIANCE_HASH_MAX_EXPOSED_VALUE    = 128.0;

const float RADIANCE_HASH_SQRT_3 = 1.7320508;

const uint RADIANCE_HASH_FLAG_JITTER_POSITION  = 1u;
const uint RADIANCE_HASH_FLAG_JITTER_DIRECTION = 2u;
const uint RADIANCE_HASH_FLAG_NORMAL_BUCKET    = 4u;

layout(buffer_reference, scalar) buffer RadianceHashKeysBuffer
{
	uint keys[];
};

layout(buffer_reference, scalar) buffer RadianceHashValuesBuffer
{
	uint values[];
};

RadianceHashKeysBuffer getRadianceHashKeysBuffer()
{
	return RadianceHashKeysBuffer(getABTFrameAddress(ABT_RadianceHashKeys));
}

RadianceHashValuesBuffer getRadianceHashValuesBuffer()
{
	return RadianceHashValuesBuffer(getABTFrameAddress(ABT_RadianceHashValues));
}

struct RadianceHashKeyParams
{
	float voxelSize;     // cascade 0 cell side, metres
	uint  cascadeCount;
	uint  flags;         // RADIANCE_HASH_FLAG_*
	uint  jitterSeed;    // per pixel, per frame
	uint  frameIndex;
};

// ===============
// === Hashing ===
// ===============

uint radianceHashPcg(uint value)
{
	uint state = value * 747796405u + 2891336453u;
	uint word  = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;

	return (word >> 22u) ^ word;
}

uint radianceHashCombine(uint seed, uint value)
{
	return radianceHashPcg(seed ^ (value + 0x9E3779B9u + (seed << 6u) + (seed >> 2u)));
}

vec3 radianceHashRandom3(uint seed)
{
	uint first  = radianceHashPcg(seed);
	uint second = radianceHashPcg(first);
	uint third  = radianceHashPcg(second);

	return vec3(uvec3(first, second, third) >> 8u) / 16777216.0;
}

// Dominant axis and sign, 0..5. Keeps the two faces of a corner out of each other's bins.
uint radianceHashNormalBucket(vec3 normal)
{
	vec3 magnitude = abs(normal);

	uint axis = (magnitude.x >= magnitude.y && magnitude.x >= magnitude.z)
		? 0u
		: (magnitude.y >= magnitude.z ? 1u : 2u);

	return axis * 2u + (normal[axis] < 0.0 ? 1u : 0u);
}

// Per-pixel bounded perturbation before bucketing (the direction/normal analogue of the
// position jitter). Bucket boundaries become a dithered band the spatial filter resolves,
// instead of a fixed seam or a whole-screen per-frame jump. Max deviation ~20 degrees, so
// axis-aligned faces (45 degrees from any cube-face boundary) never change normal bucket.
const float RADIANCE_HASH_BUCKET_JITTER = 0.35;

vec3 radianceHashJitterBucketVector(vec3 vector, uint seed)
{
	vec3 offset = radianceHashRandom3(seed) * 2.0 - 1.0;

	return normalize(vector + offset * RADIANCE_HASH_BUCKET_JITTER);
}

// Listing 8.3. origin is the primary surface, direction and hitT describe the sample.
// Returns false when the hit is closer than the first cascade: that radiance stays per pixel.
bool radianceHashComputeKey(
	vec3 origin,
	vec3 direction,
	float hitT,
	vec3 normal,
	RadianceHashKeyParams params,
	out uint key)
{
	key = 0u;

	// Cascade whose diagonal is a quarter of the hit distance; cascades scale by powers of 2.
	float cascade = log2(hitT / (RADIANCE_HASH_SQRT_3 * params.voxelSize * 4.0));

	if (!(cascade > 0.0))
		return false;

	// Clamping to the last cascade can leak across very distant cells.
	cascade = floor(min(cascade, float(max(params.cascadeCount, 1u) - 1u)));

	float sideLength = params.voxelSize * exp2(cascade);

	vec3 offset = (params.flags & RADIANCE_HASH_FLAG_JITTER_POSITION) != 0u
		? radianceHashRandom3(params.jitterSeed)
		: vec3(0.0);

	// Signed cell, reinterpreted as uint: negative world coordinates stay distinct.
	ivec3 cell    = ivec3(floor(origin / sideLength + offset));
	uvec3 cellKey = uvec3(cell);

	uint positionBucket = radianceHashCombine(
		radianceHashCombine(radianceHashPcg(cellKey.x), cellKey.y),
		cellKey.z);

	// Per-pixel bounded jitter on both bucket vectors (see radianceHashJitterBucketVector).
	vec3 bucketDirection = direction;
	vec3 bucketNormal    = normal;

	if ((params.flags & RADIANCE_HASH_FLAG_JITTER_DIRECTION) != 0u)
	{
		bucketDirection = radianceHashJitterBucketVector(direction, radianceHashCombine(params.jitterSeed, 1u));
		bucketNormal    = radianceHashJitterBucketVector(normal,    radianceHashCombine(params.jitterSeed, 2u));
	}

	uint directionBucket =
		uint(bucketDirection.x > 0.0) |
		(uint(bucketDirection.y > 0.0) << 1u) |
		(uint(bucketDirection.z > 0.0) << 2u);

	if ((params.flags & RADIANCE_HASH_FLAG_NORMAL_BUCKET) != 0u)
	{
		directionBucket |= radianceHashNormalBucket(bucketNormal) << 3u;
	}

	key = radianceHashCombine(positionBucket, directionBucket);
	key = radianceHashCombine(key, uint(cascade));

	if (key == RADIANCE_HASH_EMPTY_KEY)
		key = RADIANCE_HASH_EMPTY_KEY - 1u;

	return true;
}

// =========================
// === Slot allocation ===
// =========================

// Listing 8.1 with the probe walking the slot rather than the key, so the stored key stays the
// key that was hashed and two different keys can never claim each other's slots.
uint radianceHashAddKey(uint key)
{
	RadianceHashKeysBuffer keyBuffer = getRadianceHashKeysBuffer();

	uint baseSlot = key & RADIANCE_HASH_CAPACITY_MASK;

	for (uint attempt = 0u; attempt < RADIANCE_HASH_MAX_SEARCH_ATTEMPTS; ++attempt)
	{
		uint slot = (baseSlot + attempt) & RADIANCE_HASH_CAPACITY_MASK;

		uint previousKey = atomicCompSwap(keyBuffer.keys[slot], RADIANCE_HASH_EMPTY_KEY, key);

		// Found a free spot / found the same existing key
		if (previousKey == RADIANCE_HASH_EMPTY_KEY || previousKey == key)
			return slot;
	}

	// Search failed
	return RADIANCE_HASH_INVALID_SLOT;
}

// ==========================
// === Accumulate/Resolve ===
// ==========================

// Listing 8.2, extended with SH1 for REBLUR_DIFFUSE_SH. Past the per-slot cap the sample is
// dropped (count rolled back) and the pixel still resolves to the slot mean.
void radianceHashAccumulate(uint slot, vec3 exposedRadiance, vec3 exposedSh1)
{
	RadianceHashValuesBuffer valueBuffer = getRadianceHashValuesBuffer();

	uint offset = slot * RADIANCE_HASH_VALUE_STRIDE;

	uint previousCount = atomicAdd(valueBuffer.values[offset + 0u], 1u);

	if (previousCount >= RADIANCE_HASH_MAX_SAMPLES_PER_SLOT)
	{
		atomicAdd(valueBuffer.values[offset + 0u], 0xFFFFFFFFu);
		return;
	}

	uvec3 fixedRadiance = uvec3(
		clamp(exposedRadiance, vec3(0.0), vec3(RADIANCE_HASH_MAX_EXPOSED_VALUE)) *
		RADIANCE_HASH_FIXED_POINT_SCALE + 0.5);

	ivec3 fixedSh1 = ivec3(round(
		clamp(exposedSh1, vec3(-RADIANCE_HASH_MAX_EXPOSED_VALUE), vec3(RADIANCE_HASH_MAX_EXPOSED_VALUE)) *
		RADIANCE_HASH_FIXED_POINT_SCALE));

	atomicAdd(valueBuffer.values[offset + 1u], fixedRadiance.r);
	atomicAdd(valueBuffer.values[offset + 2u], fixedRadiance.g);
	atomicAdd(valueBuffer.values[offset + 3u], fixedRadiance.b);

	atomicAdd(valueBuffer.values[offset + 4u], uint(fixedSh1.x));
	atomicAdd(valueBuffer.values[offset + 5u], uint(fixedSh1.y));
	atomicAdd(valueBuffer.values[offset + 6u], uint(fixedSh1.z));
}

bool radianceHashResolve(uint slot, out vec3 exposedRadiance, out vec3 exposedSh1, out uint sampleCount)
{
	exposedRadiance = vec3(0.0);
	exposedSh1      = vec3(0.0);

	RadianceHashValuesBuffer valueBuffer = getRadianceHashValuesBuffer();

	uint offset = slot * RADIANCE_HASH_VALUE_STRIDE;

	sampleCount = valueBuffer.values[offset + 0u];

	if (sampleCount == 0u)
		return false;

	float normalization = 1.0 / (RADIANCE_HASH_FIXED_POINT_SCALE * float(sampleCount));

	exposedRadiance = vec3(
		valueBuffer.values[offset + 1u],
		valueBuffer.values[offset + 2u],
		valueBuffer.values[offset + 3u]) * normalization;

	exposedSh1 = vec3(
		int(valueBuffer.values[offset + 4u]),
		int(valueBuffer.values[offset + 5u]),
		int(valueBuffer.values[offset + 6u])) * normalization;

	return true;
}

#endif
