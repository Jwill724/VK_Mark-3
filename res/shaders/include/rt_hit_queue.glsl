#ifndef RT_HIT_QUEUE_GLSL
#define RT_HIT_QUEUE_GLSL

#extension GL_GOOGLE_include_directive : require
#extension GL_KHR_shader_subgroup_basic : require
#extension GL_KHR_shader_subgroup_ballot : require

#include "rt_core.glsl"

// Deferred hit material binning. One queue in the global address table, shared by reflections and
// RTGI and by every frame in flight. Both users run on the async compute queue, and each pass opens
// with a full barrier on the buffer plus a header reset, so they serialize and alias the storage.
//
//   trace   : BVH only. Surface hits append a record and take a rank inside their material bin.
//   scan    : one workgroup, exclusive prefix over the bins -> binOffsets + shade args.
//   scatter : sorted[binOffsets[key] + rank] = recordIndex.
//   shade   : lane i shades records[sorted[i]], so neighbouring lanes share a material.
//
// Layout (uint granularity, capacity = half-res pixel count = every user's ray capacity):
//   control, binCounts[RT_HIT_BIN_COUNT], binOffsets[RT_HIT_BIN_COUNT]
//   data[]: records[capacity * RT_HIT_RECORD_UINTS], sorted[capacity],
//           pathLists[2][capacity], pathState[capacity * RT_REFLECT_PATH_UINTS]  (reflection wavefront)
//
// The RTGI ray sort borrows the same storage before its trace runs: per-ray (key, rank) in the
// first two uints of each record slot, and the sorted pixel list in pathLists[0].

const uint RT_HIT_RECORD_UINTS   = 6u;
const uint RT_REFLECT_PATH_UINTS = 14u;

const uint RT_HIT_PATH_BITS = 28u;
const uint RT_HIT_PATH_MASK = (1u << RT_HIT_PATH_BITS) - 1u;

// Per-record flags in the top 4 bits of pathAndFlags; meaning is per pass.
const uint RT_HIT_FLAG_REFLECT_EMISSION_ONLY = 1u;  // emission tail past a fully covered probe ray
const uint RT_HIT_FLAG_GI_FAR                = 1u;  // far-field hit blended over the probe cache term

struct RTHitControl
{
	uint hitCount;
	uint wave;
	uint readList;
	uint pad0;
	uint pathCount[2];
	uint pad1;
	uint pad2;
};

struct RTHitRecord
{
	uint  pathAndFlags;
	uint  instanceID;
	uint  primitiveID;
	uint  baryPacked;
	float hitT;
	uint  binRank;
};

layout(buffer_reference, scalar) buffer RTHitQueueBuffer
{
	RTHitControl control;
	uint binCounts[RT_HIT_BIN_COUNT];
	uint binOffsets[RT_HIT_BIN_COUNT];
	uint data[];
};

RTHitQueueBuffer getRTHitQueueBuffer()
{
	return RTHitQueueBuffer(getABTGlobalAddress(ABT_RTHitQueue));
}

// ==================
// === Addressing ===
// ==================

uint rtHitSortedBase(uint capacity)
{
	return capacity * RT_HIT_RECORD_UINTS;
}

uint rtHitPathListBase(uint list, uint capacity)
{
	return capacity * (RT_HIT_RECORD_UINTS + 1u) + list * capacity;
}

uint rtHitPathStateBase(uint capacity)
{
	return rtHitPathListBase(2u, capacity);
}

// ===============
// === Binning ===
// ===============

// Materials sort exactly below RT_HIT_BIN_COUNT; above it neighbouring IDs fold into one bin.
uint rtHitBinKey(uint instanceID)
{
	uint materialID = getInstanceInputBuffer().instanceInputs[instanceID].materialID;
	return materialID & (RT_HIT_BIN_COUNT - 1u);
}

uint rtHitPackBary(vec2 bary) { return packUnorm2x16(bary); }
vec2 rtHitUnpackBary(uint p)  { return unpackUnorm2x16(p); }

uint rtHitPackPath(uint pathID, uint flags) { return (pathID & RT_HIT_PATH_MASK) | (flags << RT_HIT_PATH_BITS); }
uint rtHitPathID(RTHitRecord record)        { return record.pathAndFlags & RT_HIT_PATH_MASK; }
uint rtHitFlags(RTHitRecord record)         { return record.pathAndFlags >> RT_HIT_PATH_BITS; }

// Every live lane of the subgroup must reach this; lanes without a hit pass hasHit = false.
uint rtHitAppend(RTHitQueueBuffer queue, uint capacity, bool hasHit)
{
	uvec4 ballot     = subgroupBallot(hasHit);
	uint  localIndex = subgroupBallotExclusiveBitCount(ballot);
	uint  total      = subgroupBallotBitCount(ballot);

	uint base = 0u;
	if (subgroupElect() && total > 0u)
		base = atomicAdd(queue.control.hitCount, total);
	base = subgroupBroadcastFirst(base);

	uint recordIndex = base + localIndex;

	return (hasHit && recordIndex < capacity) ? recordIndex : RT_INVALID_SLOT;
}

// Waterfall over the distinct keys in the subgroup: one atomic per (subgroup, key) pair.
// The returned rank is the record's position inside its bin.
uint rtHitBinRank(RTHitQueueBuffer queue, uint key)
{
	uint rank    = 0u;
	bool pending = true;

	while (pending)
	{
		uint leaderKey = subgroupBroadcastFirst(key);

		if (key == leaderKey)
		{
			uvec4 ballot    = subgroupBallot(true);
			uint  localRank = subgroupBallotExclusiveBitCount(ballot);

			uint binBase = 0u;
			if (localRank == 0u)
				binBase = atomicAdd(queue.binCounts[key], subgroupBallotBitCount(ballot));
			binBase = subgroupBroadcastFirst(binBase);

			rank    = binBase + localRank;
			pending = false;
		}
	}

	return rank;
}

// Keys that are mostly distinct within a subgroup (ray sort): one atomic per lane beats the waterfall.
uint rtHitBinRankAtomic(RTHitQueueBuffer queue, uint key)
{
	return atomicAdd(queue.binCounts[key], 1u);
}

// ===============
// === Records ===
// ===============

void rtHitStoreRecord(RTHitQueueBuffer queue, uint recordIndex, RTHitRecord record)
{
	uint base = recordIndex * RT_HIT_RECORD_UINTS;

	queue.data[base + 0u] = record.pathAndFlags;
	queue.data[base + 1u] = record.instanceID;
	queue.data[base + 2u] = record.primitiveID;
	queue.data[base + 3u] = record.baryPacked;
	queue.data[base + 4u] = floatBitsToUint(record.hitT);
	queue.data[base + 5u] = record.binRank;
}

RTHitRecord rtHitLoadRecord(RTHitQueueBuffer queue, uint recordIndex)
{
	uint base = recordIndex * RT_HIT_RECORD_UINTS;

	RTHitRecord record;
	record.pathAndFlags = queue.data[base + 0u];
	record.instanceID   = queue.data[base + 1u];
	record.primitiveID  = queue.data[base + 2u];
	record.baryPacked   = queue.data[base + 3u];
	record.hitT         = uintBitsToFloat(queue.data[base + 4u]);
	record.binRank      = queue.data[base + 5u];
	return record;
}

void rtHitStoreSorted(RTHitQueueBuffer queue, uint capacity, uint sortedIndex, uint recordIndex)
{
	queue.data[rtHitSortedBase(capacity) + sortedIndex] = recordIndex;
}

uint rtHitLoadSorted(RTHitQueueBuffer queue, uint capacity, uint sortedIndex)
{
	return queue.data[rtHitSortedBase(capacity) + sortedIndex];
}

// Append + bin + store for a hit deferred to the shade stage.
// Must be reached by every live lane (see rtHitAppend). Returns false if nothing was deferred.
bool rtHitDefer(
	RTHitQueueBuffer queue,
	uint capacity,
	bool hasHit,
	uint pathID,
	uint flags,
	uint instanceID,
	uint primitiveID,
	vec2 bary,
	float hitT)
{
	uint recordIndex = rtHitAppend(queue, capacity, hasHit);

	if (recordIndex == RT_INVALID_SLOT)
		return false;

	RTHitRecord record;
	record.pathAndFlags = rtHitPackPath(pathID, flags);
	record.instanceID   = instanceID;
	record.primitiveID  = primitiveID;
	record.baryPacked   = rtHitPackBary(bary);
	record.hitT         = hitT;
	record.binRank      = rtHitBinRank(queue, rtHitBinKey(instanceID));

	rtHitStoreRecord(queue, recordIndex, record);
	return true;
}

// ==================
// === Path lists ===
// ==================

// Same subgroup contract as rtHitAppend, on a continuation list.
uint rtHitAppendPath(RTHitQueueBuffer queue, uint capacity, uint list, bool continuePath)
{
	uvec4 ballot     = subgroupBallot(continuePath);
	uint  localIndex = subgroupBallotExclusiveBitCount(ballot);
	uint  total      = subgroupBallotBitCount(ballot);

	uint base = 0u;
	if (subgroupElect() && total > 0u)
		base = atomicAdd(queue.control.pathCount[list], total);
	base = subgroupBroadcastFirst(base);

	uint slot = base + localIndex;

	return (continuePath && slot < capacity) ? slot : RT_INVALID_SLOT;
}

void rtHitStorePathList(RTHitQueueBuffer queue, uint capacity, uint list, uint slot, uint pathID)
{
	queue.data[rtHitPathListBase(list, capacity) + slot] = pathID;
}

uint rtHitLoadPathList(RTHitQueueBuffer queue, uint capacity, uint list, uint slot)
{
	return queue.data[rtHitPathListBase(list, capacity) + slot];
}

// ================
// === Ray sort ===
// ================

void rtHitStoreRaySortEntry(RTHitQueueBuffer queue, uint rayIndex, uint key, uint rank)
{
	queue.data[rayIndex * RT_HIT_RECORD_UINTS + 0u] = key;
	queue.data[rayIndex * RT_HIT_RECORD_UINTS + 1u] = rank;
}

void rtHitLoadRaySortEntry(RTHitQueueBuffer queue, uint rayIndex, out uint key, out uint rank)
{
	key  = queue.data[rayIndex * RT_HIT_RECORD_UINTS + 0u];
	rank = queue.data[rayIndex * RT_HIT_RECORD_UINTS + 1u];
}

void rtHitStoreSortedRay(RTHitQueueBuffer queue, uint capacity, uint sortedIndex, uint packedPixel)
{
	queue.data[rtHitPathListBase(0u, capacity) + sortedIndex] = packedPixel;
}

uint rtHitLoadSortedRay(RTHitQueueBuffer queue, uint capacity, uint sortedIndex)
{
	return queue.data[rtHitPathListBase(0u, capacity) + sortedIndex];
}

#endif
