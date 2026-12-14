#include "pch.h"

#include "OpacityMicromaps.h"

#include "Mesh.h"
#include "Material.h"
#include "../backend/Device.h"
#include "../backend/BufferBarriers.h"
#include "../backend/VulkanTypes.h"
#include "../backend/memory/ResourceAllocator.h"
#include "../backend/descriptors/DescriptorWriter.h"
#include "../rendergraph/scopes/ComputeScope.h"

#include <cstring>
#include <fstream>
#include <unordered_map>

namespace B = BufferBarriers;

namespace
{
	// Micromap data, triangle array and micromap/AS object offsets all require 256 bytes.
	constexpr VkDeviceSize OMM_REQUIRED_ALIGNMENT = 256u;

	// Keeps one mesh's packed states bounded; the level drops until it fits.
	constexpr VkDeviceSize OMM_MAX_STATE_BYTES_PER_MESH = 64ull * 1024ull * 1024ull;

	// Dispatch Y carries the triangle index, so chunk to the minimum guaranteed group count.
	constexpr uint32_t OMM_MAX_TRIANGLES_PER_DISPATCH = 65535u;

	// Micro-triangle invocations recorded per frame. Keeps every bake submission short
	// enough to stay well under the Windows TDR limit; level 4 is ~65k triangles a frame.
	constexpr uint64_t OMM_BAKE_INVOCATIONS_PER_FRAME = 16ull * 1024ull * 1024ull;

	constexpr uint32_t OMM_MIN_SUBDIVISION_LEVEL = 2u; // 4-state data must fill whole uint words

	// Bump whenever omm_bake.comp or the compaction changes what ends up in the cache.
	constexpr uint32_t OMM_CACHE_VERSION = 3u;
	constexpr uint32_t OMM_CACHE_MAGIC = 0x434D4D4Fu; // "OMMC"
	inline static const std::string OMM_CACHE_DIR = "res/cache/omm/";

	// A whole triangle in one state, as a packed word (2 bits per micro-triangle).
	constexpr uint32_t OMM_WORD_ALL_TRANSPARENT = 0x00000000u;
	constexpr uint32_t OMM_WORD_ALL_OPAQUE = 0x55555555u;
	constexpr uint32_t OMM_WORD_ALL_UNKNOWN_TRANSPARENT = 0xAAAAAAAAu;
	constexpr uint32_t OMM_WORD_ALL_UNKNOWN_OPAQUE = 0xFFFFFFFFu;

	struct OMMCacheHeader
	{
		uint32_t magic = OMM_CACHE_MAGIC;
		uint32_t version = OMM_CACHE_VERSION;
		uint64_t key = 0u;
		uint32_t entryCount = 0u;
		uint32_t subdivisionLevel = 0u;   // requested level the file was baked with
		uint32_t maxTexelsPerAxis = 0u;
		uint32_t pad0 = 0u;
	};

	struct OMMCacheEntryHeader
	{
		uint32_t rtMeshID = 0u;
		uint32_t triangleCount = 0u;
		uint32_t subdivisionLevel = 0u;
		uint32_t uniqueCount = 0u;
	};

	VkDeviceSize AlignUp(VkDeviceSize value, VkDeviceSize alignment)
	{
		return (value + alignment - 1u) & ~(alignment - 1u);
	}

	VkDeviceSize StateBytesPerTriangle(uint32_t subdivisionLevel)
	{
		// 4^level micro-triangles at 2 bits each.
		return (VkDeviceSize{ 1u } << (2u * subdivisionLevel)) / 4u;
	}

	uint32_t StateWordsPerTriangle(uint32_t subdivisionLevel)
	{
		return static_cast<uint32_t>(StateBytesPerTriangle(subdivisionLevel) / sizeof(uint32_t));
	}

	VkMicromapUsageEXT MakeUsage(uint32_t count, uint32_t subdivisionLevel)
	{
		VkMicromapUsageEXT usage{};
		usage.count = count;
		usage.subdivisionLevel = subdivisionLevel;
		usage.format = VK_OPACITY_MICROMAP_FORMAT_4_STATE_EXT;
		return usage;
	}

	VkMicromapBuildInfoEXT MakeMicromapBuildInfo(const VkMicromapUsageEXT* usage)
	{
		VkMicromapBuildInfoEXT info{ VK_STRUCTURE_TYPE_MICROMAP_BUILD_INFO_EXT };
		info.type = VK_MICROMAP_TYPE_OPACITY_MICROMAP_EXT;
		info.flags = VK_BUILD_MICROMAP_PREFER_FAST_TRACE_BIT_EXT;
		info.mode = VK_BUILD_MICROMAP_MODE_BUILD_EXT;
		info.usageCountsCount = 1u;
		info.pUsageCounts = usage;
		return info;
	}

	void HashMix(uint64_t& hash, uint64_t value)
	{
		for (uint32_t byteIndex = 0u; byteIndex < 8u; ++byteIndex)
		{
			hash ^= (value >> (byteIndex * 8u)) & 0xFFu;
			hash *= 1099511628211ull;
		}
	}

	uint32_t FloatBits(float value)
	{
		uint32_t bits = 0u;
		std::memcpy(&bits, &value, sizeof(uint32_t));
		return bits;
	}

	uint64_t HashStateWords(const uint32_t* words, uint32_t wordCount)
	{
		uint64_t hash = 14695981039346656037ull;
		for (uint32_t wordIndex = 0u; wordIndex < wordCount; ++wordIndex)
			HashMix(hash, words[wordIndex]);
		return hash;
	}

	// Uniform triangles need no micromap data: one special index covers them.
	bool TryUniformSpecialIndex(const uint32_t* words, uint32_t wordCount, int32_t& outSpecialIndex)
	{
		const uint32_t firstWord = words[0];

		for (uint32_t wordIndex = 1u; wordIndex < wordCount; ++wordIndex)
		{
			if (words[wordIndex] != firstWord) return false;
		}

		switch (firstWord)
		{
		case OMM_WORD_ALL_TRANSPARENT:
			outSpecialIndex = static_cast<int32_t>(VK_OPACITY_MICROMAP_SPECIAL_INDEX_FULLY_TRANSPARENT_EXT);
			return true;
		case OMM_WORD_ALL_OPAQUE:
			outSpecialIndex = static_cast<int32_t>(VK_OPACITY_MICROMAP_SPECIAL_INDEX_FULLY_OPAQUE_EXT);
			return true;
		case OMM_WORD_ALL_UNKNOWN_TRANSPARENT:
			outSpecialIndex = static_cast<int32_t>(VK_OPACITY_MICROMAP_SPECIAL_INDEX_FULLY_UNKNOWN_TRANSPARENT_EXT);
			return true;
		case OMM_WORD_ALL_UNKNOWN_OPAQUE:
			outSpecialIndex = static_cast<int32_t>(VK_OPACITY_MICROMAP_SPECIAL_INDEX_FULLY_UNKNOWN_OPAQUE_EXT);
			return true;
		default:
			return false;
		}
	}

	template<typename T>
	void WritePod(std::ostream& stream, const T& value)
	{
		static_assert(std::is_trivially_copyable_v<T>);
		stream.write(reinterpret_cast<const char*>(&value), sizeof(T));
	}

	template<typename T>
	bool ReadPod(std::istream& stream, T& value)
	{
		static_assert(std::is_trivially_copyable_v<T>);
		return static_cast<bool>(stream.read(reinterpret_cast<char*>(&value), sizeof(T)));
	}

	template<typename T>
	void WriteArray(std::ostream& stream, const std::vector<T>& values)
	{
		static_assert(std::is_trivially_copyable_v<T>);
		if (!values.empty())
			stream.write(reinterpret_cast<const char*>(values.data()), values.size() * sizeof(T));
	}

	template<typename T>
	bool ReadArray(std::istream& stream, std::vector<T>& values, size_t count)
	{
		static_assert(std::is_trivially_copyable_v<T>);
		values.resize(count);
		if (count == 0u) return true;
		return static_cast<bool>(stream.read(reinterpret_cast<char*>(values.data()), count * sizeof(T)));
	}

	std::string SanitizeCacheName(std::string_view name)
	{
		std::string sanitized;
		sanitized.reserve(name.size());

		for (const char character : name)
		{
			const bool keep =
				(character >= 'a' && character <= 'z') ||
				(character >= 'A' && character <= 'Z') ||
				(character >= '0' && character <= '9') ||
				character == '-' || character == '_';

			sanitized.push_back(keep ? character : '_');
		}

		return sanitized.empty() ? std::string("scene") : sanitized;
	}

	// One file per scene set: a rebuild overwrites it, so the last bake is what loads next launch.
	std::filesystem::path MakeCachePath(std::string_view cacheName)
	{
		return std::filesystem::path(OMM_CACHE_DIR) / (SanitizeCacheName(cacheName) + ".ommc");
	}
}

void OpacityMicromapSystem::Init(const Device& device)
{
	m_device = device.GetContext().device;
	m_bSupported = device.IsOpacityMicromapSupported();
	m_maxSubdivisionLevel = device.GetMaxOpacity4StateSubdivisionLevel();
	m_scratchAlignment = std::max<VkDeviceSize>(device.GetMinASScratchAlignment(), OMM_REQUIRED_ALIGNMENT);
}

void OpacityMicromapSystem::Shutdown(Allocator& allocator)
{
	DestroyObjects(allocator);
}

void OpacityMicromapSystem::DestroyObjects(Allocator& allocator)
{
	const bool hasObjects =
		!m_entries.empty() ||
		m_micromapStorage.IsValid() ||
		m_blasStorage.IsValid() ||
		m_bakeStateBuffer.IsValid() ||
		m_bBuildInputsAlive;

	if (!hasObjects) return;

	// Objects can still be referenced by in-flight TLASes.
	vkDeviceWaitIdle(m_device);

	for (auto& entry : m_entries)
	{
		if (entry.blas != VK_NULL_HANDLE)
			vkDestroyAccelerationStructureKHR(m_device, entry.blas, nullptr);

		if (entry.micromap != VK_NULL_HANDLE)
			vkDestroyMicromapEXT(m_device, entry.micromap, nullptr);
	}

	m_entries.clear();
	m_compacted.clear();

	allocator.FreeBuffer(m_micromapStorage);
	allocator.FreeBuffer(m_blasStorage);
	m_micromapStorage.Reset();
	m_blasStorage.Reset();

	FreeBakeBuffers(allocator);
	FreeBuildInputs(allocator);

	m_totalTriangles = 0u;
	m_totalUnique = 0u;
	m_totalSpecial = 0u;
	m_builtLevel = 0u;
	m_micromapBytes = 0u;
	m_blasBytes = 0u;
	m_phase = Phase::Idle;
	m_bLoadedFromCache = false;
	m_bActive = false;
	m_bAddressSwapPending = false;
}

void OpacityMicromapSystem::FreeBakeBuffers(Allocator& allocator)
{
	allocator.FreeBuffer(m_bakeStateBuffer);
	allocator.FreeBuffer(m_bakeReadbackBuffer);
	m_bakeStateBuffer.Reset();
	m_bakeReadbackBuffer.Reset();
	m_bakeStateBytes = 0u;
	m_bakeEntryCursor = 0u;
	m_bakeTriangleCursor = 0u;
	m_bakeFrameCount = 0u;
}

void OpacityMicromapSystem::FreeBuildInputs(Allocator& allocator)
{
	allocator.FreeBuffer(m_buildInputBuffer);
	allocator.FreeBuffer(m_scratchBuffer);
	m_buildInputBuffer.Reset();
	m_scratchBuffer.Reset();

	m_buildInputBase = 0u;
	m_scratchBase = 0u;
	m_bBuildInputsAlive = false;
}

void OpacityMicromapSystem::PrepareBuild(
	const BuildInputs& inputs,
	const OpacityMicromapSettings& settings,
	Allocator& allocator)
{
	if (!m_bSupported) return;

	DestroyObjects(allocator);

	const uint32_t requestedLevel = std::clamp(
		settings.subdivisionLevel, OMM_MIN_SUBDIVISION_LEVEL, m_maxSubdivisionLevel);

	m_maxTexelsPerAxis = std::max(settings.maxTexelsPerAxis, 2u);
	m_builtLevel = requestedLevel;

	uint64_t cacheKey = 14695981039346656037ull;
	HashMix(cacheKey, OMM_CACHE_VERSION);
	HashMix(cacheKey, requestedLevel);
	HashMix(cacheKey, m_maxTexelsPerAxis);

	// ------------------------------------------------------------
	// Entries and their blocks in the bake state buffer
	// ------------------------------------------------------------
	VkDeviceSize bakeStateBytes = 0u;

	for (const Candidate& candidate : inputs.candidates)
	{
		if (candidate.rtMeshID >= inputs.meshes.size() ||
			candidate.rtMeshID >= inputs.baseBlasAddresses.size() ||
			inputs.baseBlasAddresses[candidate.rtMeshID] == 0ull)
			continue;

		const Mesh& mesh = inputs.meshes[candidate.rtMeshID];
		const uint32_t triangleCount = mesh.indexCount / 3u;
		if (triangleCount == 0u) continue;

		uint32_t level = requestedLevel;
		while (level > OMM_MIN_SUBDIVISION_LEVEL &&
			StateBytesPerTriangle(level) * triangleCount > OMM_MAX_STATE_BYTES_PER_MESH)
		{
			--level;
		}

		MeshEntry entry{};
		entry.rtMeshID = candidate.rtMeshID;
		entry.materialID = candidate.materialID;
		entry.triangleCount = triangleCount;
		entry.subdivisionLevel = level;
		entry.vertexAddress = inputs.vertexBufferAddress + static_cast<VkDeviceSize>(mesh.vertexOffset) * sizeof(Vertex);
		entry.indexAddress = inputs.indexBufferAddress + static_cast<VkDeviceSize>(mesh.firstIndex) * sizeof(uint32_t);
		entry.maxVertex = mesh.vertexCount - 1u;
		entry.baseBlasAddress = inputs.baseBlasAddresses[candidate.rtMeshID];

		entry.bakeStateOffset = bakeStateBytes;
		bakeStateBytes += StateBytesPerTriangle(level) * triangleCount;

		HashMix(cacheKey, entry.rtMeshID);
		HashMix(cacheKey, entry.materialID);
		HashMix(cacheKey, entry.triangleCount);
		HashMix(cacheKey, entry.subdivisionLevel);
		HashMix(cacheKey, mesh.firstIndex);
		HashMix(cacheKey, mesh.vertexOffset);
		HashMix(cacheKey, mesh.vertexCount);

		if (candidate.materialID < inputs.materials.size())
		{
			const Material& material = inputs.materials[candidate.materialID];
			HashMix(cacheKey, FloatBits(material.alphaCutoff));
			HashMix(cacheKey, FloatBits(material.colorFactor.a));
			HashMix(cacheKey, material.albedoID);
		}

		m_entries.push_back(entry);
		m_totalTriangles += triangleCount;
	}

	if (m_entries.empty())
	{
		fmt::println("[OMM] No alpha-tested RT meshes, nothing to build.");
		return;
	}

	m_bakeStateBytes = bakeStateBytes;
	m_cacheKey = cacheKey;
	m_cachePath = MakeCachePath(inputs.cacheName);

	if (!inputs.forceBake && LoadCache())
	{
		m_bLoadedFromCache = true;
		fmt::println("[OMM] Cache hit: {}", m_cachePath.generic_string());
		CreateBuildObjects(allocator);
		return;
	}

	fmt::println("[OMM] {}: baking {} alpha-tested meshes, {} triangles, level {} ({:.2f} MB of states).",
		inputs.forceBake ? "Forced rebake" : "Cache miss",
		m_entries.size(), m_totalTriangles, m_builtLevel,
		static_cast<double>(m_bakeStateBytes) / (1024.0 * 1024.0));

	AllocateBakeBuffers(allocator);
	m_phase = Phase::BakePending;
}

void OpacityMicromapSystem::AllocateBakeBuffers(Allocator& allocator)
{
	m_bakeStateBuffer = allocator.AllocateBuffer({
		static_cast<size_t>(m_bakeStateBytes),
		Vulkan_BufferUsage::BDA_SRC_COPY,
		HeapType::GPU_Local, false, "OMMBakeStates" });

	m_bakeReadbackBuffer = allocator.AllocateBuffer({
		static_cast<size_t>(m_bakeStateBytes),
		Vulkan_BufferUsage::READ_BACK,
		HeapType::Readback, false, "OMMBakeReadback" });
}

void OpacityMicromapSystem::CompactFromReadback()
{
	const auto* allStateWords = static_cast<const uint32_t*>(m_bakeReadbackBuffer.m_mappedPtr);

	m_compacted.clear();
	m_compacted.resize(m_entries.size());

	std::unordered_map<uint64_t, std::vector<uint32_t>> uniqueByHash;

	for (size_t entryIndex = 0; entryIndex < m_entries.size(); ++entryIndex)
	{
		const MeshEntry& entry = m_entries[entryIndex];
		CompactedMesh& compacted = m_compacted[entryIndex];

		const uint32_t wordsPerTriangle = StateWordsPerTriangle(entry.subdivisionLevel);
		const uint32_t* meshStateWords = allStateWords + entry.bakeStateOffset / sizeof(uint32_t);

		compacted.triangleIndices.resize(entry.triangleCount);
		compacted.uniqueStateWords.clear();
		compacted.uniqueCount = 0u;
		uniqueByHash.clear();

		for (uint32_t triangle = 0u; triangle < entry.triangleCount; ++triangle)
		{
			const uint32_t* triangleWords = meshStateWords + static_cast<size_t>(triangle) * wordsPerTriangle;

			int32_t specialIndex = 0;
			if (TryUniformSpecialIndex(triangleWords, wordsPerTriangle, specialIndex))
			{
				compacted.triangleIndices[triangle] = specialIndex;
				continue;
			}

			const uint64_t wordsHash = HashStateWords(triangleWords, wordsPerTriangle);
			std::vector<uint32_t>& bucket = uniqueByHash[wordsHash];

			uint32_t matchedUnique = UINT32_MAX;
			for (const uint32_t uniqueIndex : bucket)
			{
				const uint32_t* uniqueWords =
					compacted.uniqueStateWords.data() + static_cast<size_t>(uniqueIndex) * wordsPerTriangle;

				if (std::memcmp(uniqueWords, triangleWords, wordsPerTriangle * sizeof(uint32_t)) == 0)
				{
					matchedUnique = uniqueIndex;
					break;
				}
			}

			if (matchedUnique == UINT32_MAX)
			{
				matchedUnique = compacted.uniqueCount++;
				compacted.uniqueStateWords.insert(
					compacted.uniqueStateWords.end(), triangleWords, triangleWords + wordsPerTriangle);
				bucket.push_back(matchedUnique);
			}

			compacted.triangleIndices[triangle] = static_cast<int32_t>(matchedUnique);
		}

		// Every triangle resolved to a special index: keep one unreferenced entry so the
		// micromap build and the BLAS geometry still have a valid micromap.
		if (compacted.uniqueCount == 0u)
		{
			compacted.uniqueStateWords.assign(wordsPerTriangle, OMM_WORD_ALL_TRANSPARENT);
			compacted.uniqueCount = 1u;
		}
	}
}

bool OpacityMicromapSystem::LoadCachedSettings(std::string_view cacheName, OpacityMicromapSettings& settings) const
{
	if (!m_bSupported) return false;

	std::ifstream input(MakeCachePath(cacheName), std::ios::binary);
	if (!input) return false;

	OMMCacheHeader header{};
	if (!ReadPod(input, header)) return false;

	if (header.magic != OMM_CACHE_MAGIC || header.version != OMM_CACHE_VERSION)
		return false;

	settings.subdivisionLevel = header.subdivisionLevel;
	settings.maxTexelsPerAxis = header.maxTexelsPerAxis;
	return true;
}

bool OpacityMicromapSystem::LoadCache()
{
	std::ifstream input(m_cachePath, std::ios::binary);
	if (!input) return false;

	OMMCacheHeader header{};
	if (!ReadPod(input, header)) return false;

	if (header.magic != OMM_CACHE_MAGIC ||
		header.version != OMM_CACHE_VERSION ||
		header.key != m_cacheKey ||
		header.entryCount != static_cast<uint32_t>(m_entries.size()))
		return false;

	std::vector<CompactedMesh> loaded(m_entries.size());

	for (size_t entryIndex = 0; entryIndex < m_entries.size(); ++entryIndex)
	{
		const MeshEntry& entry = m_entries[entryIndex];

		OMMCacheEntryHeader entryHeader{};
		if (!ReadPod(input, entryHeader)) return false;

		if (entryHeader.rtMeshID != entry.rtMeshID ||
			entryHeader.triangleCount != entry.triangleCount ||
			entryHeader.subdivisionLevel != entry.subdivisionLevel ||
			entryHeader.uniqueCount == 0u ||
			entryHeader.uniqueCount > entry.triangleCount + 1u)
			return false;

		CompactedMesh& compacted = loaded[entryIndex];
		compacted.uniqueCount = entryHeader.uniqueCount;

		const size_t wordCount =
			static_cast<size_t>(entryHeader.uniqueCount) * StateWordsPerTriangle(entry.subdivisionLevel);

		if (!ReadArray(input, compacted.triangleIndices, entry.triangleCount)) return false;
		if (!ReadArray(input, compacted.uniqueStateWords, wordCount)) return false;

		const int32_t lowestSpecialIndex =
			static_cast<int32_t>(VK_OPACITY_MICROMAP_SPECIAL_INDEX_FULLY_UNKNOWN_OPAQUE_EXT);

		for (const int32_t triangleIndex : compacted.triangleIndices)
		{
			if (triangleIndex >= static_cast<int32_t>(compacted.uniqueCount) ||
				triangleIndex < lowestSpecialIndex)
				return false;
		}
	}

	m_compacted = std::move(loaded);
	return true;
}

void OpacityMicromapSystem::StoreCache() const
{
	std::error_code errorCode;
	std::filesystem::create_directories(m_cachePath.parent_path(), errorCode);

	std::ofstream output(m_cachePath, std::ios::binary | std::ios::trunc);
	if (!output)
	{
		fmt::println("[OMM] Could not write cache: {}", m_cachePath.generic_string());
		return;
	}

	OMMCacheHeader header{};
	header.key = m_cacheKey;
	header.entryCount = static_cast<uint32_t>(m_entries.size());
	header.subdivisionLevel = m_builtLevel;
	header.maxTexelsPerAxis = m_maxTexelsPerAxis;
	WritePod(output, header);

	for (size_t entryIndex = 0; entryIndex < m_entries.size(); ++entryIndex)
	{
		const MeshEntry& entry = m_entries[entryIndex];
		const CompactedMesh& compacted = m_compacted[entryIndex];

		OMMCacheEntryHeader entryHeader{};
		entryHeader.rtMeshID = entry.rtMeshID;
		entryHeader.triangleCount = entry.triangleCount;
		entryHeader.subdivisionLevel = entry.subdivisionLevel;
		entryHeader.uniqueCount = compacted.uniqueCount;
		WritePod(output, entryHeader);

		WriteArray(output, compacted.triangleIndices);
		WriteArray(output, compacted.uniqueStateWords);
	}

	fmt::println("[OMM] Cache written: {}", m_cachePath.generic_string());
}

void OpacityMicromapSystem::CreateBuildObjects(Allocator& allocator)
{
	// ------------------------------------------------------------
	// Per-mesh counts and build input layout
	// ------------------------------------------------------------
	VkDeviceSize buildInputBytes = 0u;
	m_totalUnique = 0u;
	m_totalSpecial = 0u;

	for (size_t entryIndex = 0; entryIndex < m_entries.size(); ++entryIndex)
	{
		MeshEntry& entry = m_entries[entryIndex];
		const CompactedMesh& compacted = m_compacted[entryIndex];

		entry.uniqueCount = compacted.uniqueCount;
		entry.referencedCount = 0u;

		for (const int32_t triangleIndex : compacted.triangleIndices)
		{
			if (triangleIndex >= 0) ++entry.referencedCount;
		}

		m_totalUnique += entry.uniqueCount;
		m_totalSpecial += entry.triangleCount - entry.referencedCount;

		entry.dataOffset = AlignUp(buildInputBytes, OMM_REQUIRED_ALIGNMENT);
		buildInputBytes = entry.dataOffset + compacted.uniqueStateWords.size() * sizeof(uint32_t);

		entry.triangleArrayOffset = AlignUp(buildInputBytes, OMM_REQUIRED_ALIGNMENT);
		buildInputBytes = entry.triangleArrayOffset + sizeof(VkMicromapTriangleEXT) * entry.uniqueCount;

		entry.ommIndexOffset = AlignUp(buildInputBytes, OMM_REQUIRED_ALIGNMENT);
		buildInputBytes = entry.ommIndexOffset + sizeof(int32_t) * entry.triangleCount;
	}

	// ------------------------------------------------------------
	// Micromap sizes and objects
	// ------------------------------------------------------------
	std::vector<VkDeviceSize> micromapSizes(m_entries.size());
	VkDeviceSize micromapStorageBytes = 0u;
	VkDeviceSize scratchBytes = 0u;

	for (size_t entryIndex = 0; entryIndex < m_entries.size(); ++entryIndex)
	{
		MeshEntry& entry = m_entries[entryIndex];

		const VkMicromapUsageEXT usage = MakeUsage(entry.uniqueCount, entry.subdivisionLevel);
		const VkMicromapBuildInfoEXT buildInfo = MakeMicromapBuildInfo(&usage);

		VkMicromapBuildSizesInfoEXT sizeInfo{ VK_STRUCTURE_TYPE_MICROMAP_BUILD_SIZES_INFO_EXT };
		vkGetMicromapBuildSizesEXT(m_device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &buildInfo, &sizeInfo);

		micromapSizes[entryIndex] = sizeInfo.micromapSize;
		micromapStorageBytes = AlignUp(micromapStorageBytes, OMM_REQUIRED_ALIGNMENT) + sizeInfo.micromapSize;

		entry.micromapScratchOffset = AlignUp(scratchBytes, m_scratchAlignment);
		scratchBytes = entry.micromapScratchOffset + sizeInfo.buildScratchSize;
	}

	m_micromapStorage = allocator.AllocateBuffer({
		static_cast<size_t>(micromapStorageBytes),
		Vulkan_BufferUsage::MICROMAP_STORAGE,
		HeapType::GPU_Local, false, "OMMStorage" });

	VkDeviceSize micromapOffset = 0u;
	for (size_t entryIndex = 0; entryIndex < m_entries.size(); ++entryIndex)
	{
		micromapOffset = AlignUp(micromapOffset, OMM_REQUIRED_ALIGNMENT);

		VkMicromapCreateInfoEXT createInfo{ VK_STRUCTURE_TYPE_MICROMAP_CREATE_INFO_EXT };
		createInfo.buffer = m_micromapStorage.m_buffer;
		createInfo.offset = micromapOffset;
		createInfo.size = micromapSizes[entryIndex];
		createInfo.type = VK_MICROMAP_TYPE_OPACITY_MICROMAP_EXT;

		VK_CHECK(vkCreateMicromapEXT(m_device, &createInfo, nullptr, &m_entries[entryIndex].micromap));

		micromapOffset += micromapSizes[entryIndex];
	}

	m_micromapBytes = micromapStorageBytes;

	// ------------------------------------------------------------
	// OMM BLAS sizes and objects
	// ------------------------------------------------------------
	std::vector<VkDeviceSize> blasSizes(m_entries.size());
	VkDeviceSize blasStorageBytes = 0u;

	// Micromap and BLAS builds are separated by a barrier but use disjoint scratch ranges.
	for (size_t entryIndex = 0; entryIndex < m_entries.size(); ++entryIndex)
	{
		MeshEntry& entry = m_entries[entryIndex];

		// Usage counts here are triangles referencing micromap data; special indices don't count.
		const VkMicromapUsageEXT usage = MakeUsage(entry.referencedCount, entry.subdivisionLevel);

		VkAccelerationStructureTrianglesOpacityMicromapEXT ommGeometry{
			VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_TRIANGLES_OPACITY_MICROMAP_EXT };
		ommGeometry.indexType = VK_INDEX_TYPE_UINT32;
		ommGeometry.indexStride = sizeof(int32_t);
		ommGeometry.baseTriangle = 0u;
		ommGeometry.usageCountsCount = (entry.referencedCount > 0u) ? 1u : 0u;
		ommGeometry.pUsageCounts = (entry.referencedCount > 0u) ? &usage : nullptr;
		ommGeometry.micromap = entry.micromap;

		VkAccelerationStructureGeometryKHR geometry{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
		geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
		geometry.flags = 0;

		auto& triangles = geometry.geometry.triangles;
		triangles.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
		triangles.pNext = &ommGeometry;
		triangles.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
		triangles.vertexData.deviceAddress = entry.vertexAddress;
		triangles.vertexStride = sizeof(Vertex);
		triangles.maxVertex = entry.maxVertex;
		triangles.indexType = VK_INDEX_TYPE_UINT32;
		triangles.indexData.deviceAddress = entry.indexAddress;

		VkAccelerationStructureBuildGeometryInfoKHR build{
			VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
		build.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
		build.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
		build.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
		build.geometryCount = 1u;
		build.pGeometries = &geometry;

		VkAccelerationStructureBuildSizesInfoKHR sizeInfo{
			VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR };
		vkGetAccelerationStructureBuildSizesKHR(
			m_device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR,
			&build, &entry.triangleCount, &sizeInfo);

		blasSizes[entryIndex] = sizeInfo.accelerationStructureSize;
		blasStorageBytes = AlignUp(blasStorageBytes, OMM_REQUIRED_ALIGNMENT) + sizeInfo.accelerationStructureSize;

		entry.blasScratchOffset = AlignUp(scratchBytes, m_scratchAlignment);
		scratchBytes = entry.blasScratchOffset + sizeInfo.buildScratchSize;
	}

	m_blasStorage = allocator.AllocateBuffer({
		static_cast<size_t>(blasStorageBytes),
		Vulkan_BufferUsage::AS_STORAGE,
		HeapType::GPU_Local, false, "OMMBLASStorage" });

	VkDeviceSize blasOffset = 0u;
	for (size_t entryIndex = 0; entryIndex < m_entries.size(); ++entryIndex)
	{
		blasOffset = AlignUp(blasOffset, OMM_REQUIRED_ALIGNMENT);

		VkAccelerationStructureCreateInfoKHR createInfo{ VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR };
		createInfo.buffer = m_blasStorage.m_buffer;
		createInfo.offset = blasOffset;
		createInfo.size = blasSizes[entryIndex];
		createInfo.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;

		VK_CHECK(vkCreateAccelerationStructureKHR(m_device, &createInfo, nullptr, &m_entries[entryIndex].blas));

		VkAccelerationStructureDeviceAddressInfoKHR addressInfo{
			VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR };
		addressInfo.accelerationStructure = m_entries[entryIndex].blas;
		m_entries[entryIndex].ommBlasAddress = vkGetAccelerationStructureDeviceAddressKHR(m_device, &addressInfo);

		blasOffset += blasSizes[entryIndex];
	}

	m_blasBytes = blasStorageBytes;

	// ------------------------------------------------------------
	// Build inputs (host written, read once by the builds) and scratch
	// ------------------------------------------------------------
	m_buildInputBuffer = allocator.AllocateBuffer({
		static_cast<size_t>(buildInputBytes + OMM_REQUIRED_ALIGNMENT),
		Vulkan_BufferUsage::MICROMAP_BUILD_INPUT,
		HeapType::Upload, false, "OMMBuildInputs" });

	m_scratchBuffer = allocator.AllocateBuffer({
		static_cast<size_t>(scratchBytes + m_scratchAlignment),
		Vulkan_BufferUsage::AS_SCRATCH,
		HeapType::GPU_Local, false, "OMMScratch" });

	m_buildInputBase = AlignUp(m_buildInputBuffer.m_address, OMM_REQUIRED_ALIGNMENT);
	m_scratchBase = AlignUp(m_scratchBuffer.m_address, m_scratchAlignment);

	auto* mappedBase = static_cast<uint8_t*>(m_buildInputBuffer.m_mappedPtr) +
		(m_buildInputBase - m_buildInputBuffer.m_address);

	for (size_t entryIndex = 0; entryIndex < m_entries.size(); ++entryIndex)
	{
		const MeshEntry& entry = m_entries[entryIndex];
		const CompactedMesh& compacted = m_compacted[entryIndex];

		std::memcpy(
			mappedBase + entry.dataOffset,
			compacted.uniqueStateWords.data(),
			compacted.uniqueStateWords.size() * sizeof(uint32_t));

		const uint32_t bytesPerEntry = static_cast<uint32_t>(StateBytesPerTriangle(entry.subdivisionLevel));
		auto* triangleArray = reinterpret_cast<VkMicromapTriangleEXT*>(mappedBase + entry.triangleArrayOffset);

		for (uint32_t uniqueIndex = 0u; uniqueIndex < entry.uniqueCount; ++uniqueIndex)
		{
			triangleArray[uniqueIndex].dataOffset = uniqueIndex * bytesPerEntry;
			triangleArray[uniqueIndex].subdivisionLevel = static_cast<uint16_t>(entry.subdivisionLevel);
			triangleArray[uniqueIndex].format = static_cast<uint16_t>(VK_OPACITY_MICROMAP_FORMAT_4_STATE_EXT);
		}

		std::memcpy(
			mappedBase + entry.ommIndexOffset,
			compacted.triangleIndices.data(),
			compacted.triangleIndices.size() * sizeof(int32_t));
	}

	VK_CHECK(vmaFlushAllocation(allocator.GetVma(), m_buildInputBuffer.m_allocation, 0, VK_WHOLE_SIZE));

	m_compacted.clear();
	m_compacted.shrink_to_fit();

	m_bBuildInputsAlive = true;
	m_phase = Phase::BuildPending;

	fmt::println("[OMM] Queued {} meshes, {} triangles, level {}: {} unique micromaps, {} special-index triangles "
		"({:.2f} MB micromaps, {:.2f} MB BLAS).",
		m_entries.size(), m_totalTriangles, m_builtLevel, m_totalUnique, m_totalSpecial,
		static_cast<double>(m_micromapBytes) / (1024.0 * 1024.0),
		static_cast<double>(m_blasBytes) / (1024.0 * 1024.0));
}

void OpacityMicromapSystem::SetEnabled(bool enabled) noexcept
{
	m_bEnabled = enabled;

	if (m_phase == Phase::Built && m_bActive != m_bEnabled)
		m_bAddressSwapPending = true;
}

void OpacityMicromapSystem::Record(
	VkCommandBuffer cmd,
	ComputeScope& scope,
	PushDescriptorWriter& pushWriter,
	const PipelineHandle& bakePipeline,
	const AllocatedBuffer& blasAddressBuffer)
{
	if (m_phase == Phase::BakePending)
	{
		const bool bakeFinished = RecordBakeSlice(cmd, scope, pushWriter, bakePipeline);

		if (bakeFinished)
		{
			B::ComputeWriteToTransferRead(cmd, m_bakeStateBuffer);

			const VkBufferCopy copyRegion{ 0u, 0u, m_bakeStateBytes };
			vkCmdCopyBuffer(cmd, m_bakeStateBuffer.m_buffer, m_bakeReadbackBuffer.m_buffer, 1u, &copyRegion);
			B::TransferWriteToHostRead(cmd, m_bakeReadbackBuffer);

			fmt::println("[OMM] Bake recorded over {} frames.", m_bakeFrameCount);

			m_phase = Phase::BakeInFlight;
			m_framesSinceRecord = 0u;
		}
	}

	if (m_phase == Phase::BuildPending)
	{
		RecordMicromapBuilds(cmd);
		B::MicromapBuildToASBuildRead(cmd);

		RecordBlasBuilds(cmd);
		B::ASBuildToASBuild(cmd);

		m_phase = Phase::Built;
		m_framesSinceRecord = 0u;

		// Apply the current toggle to the freshly built set.
		m_bAddressSwapPending = (m_bActive != m_bEnabled);
	}

	if (m_bAddressSwapPending && m_phase == Phase::Built)
	{
		RecordAddressSwap(cmd, blasAddressBuffer);
		m_bAddressSwapPending = false;
	}
}

bool OpacityMicromapSystem::RecordBakeSlice(
	VkCommandBuffer cmd,
	ComputeScope& scope,
	PushDescriptorWriter& pushWriter,
	const PipelineHandle& bakePipeline)
{
	// Transparent is state 0, so the bake only ORs in non-transparent states.
	// Later slices are ordered behind this fill by queue submission order.
	if (m_bakeEntryCursor == 0u && m_bakeTriangleCursor == 0u)
	{
		scope.FillGpuBuffer(cmd, m_bakeStateBuffer);
		B::CmdFillToComputeRW(cmd, m_bakeStateBuffer);
	}

	scope.UpdateWorkgroups(WORKGROUP_64);

	uint64_t invocationBudget = OMM_BAKE_INVOCATIONS_PER_FRAME;

	while (m_bakeEntryCursor < m_entries.size())
	{
		const MeshEntry& entry = m_entries[m_bakeEntryCursor];
		const uint64_t microTriangleCount = 1ull << (2u * entry.subdivisionLevel);

		const uint64_t affordableTriangles = invocationBudget / microTriangleCount;
		if (affordableTriangles == 0u) break;

		const uint32_t remainingTriangles = entry.triangleCount - m_bakeTriangleCursor;
		const uint32_t chunkTriangles = static_cast<uint32_t>(std::min<uint64_t>({
			remainingTriangles,
			OMM_MAX_TRIANGLES_PER_DISPATCH,
			affordableTriangles }));

		OMMBakePush push{};
		push.stateWordsAddress = m_bakeStateBuffer.m_address;
		push.meshID = entry.rtMeshID;
		push.materialID = entry.materialID;
		push.triangleBase = m_bakeTriangleCursor;
		push.triangleCount = entry.triangleCount;
		push.stateWordOffset = static_cast<uint32_t>(entry.bakeStateOffset / sizeof(uint32_t));
		push.subdivisionLevel = entry.subdivisionLevel;
		push.maxTexelsPerAxis = m_maxTexelsPerAxis;

		scope.SetPush(push);
		scope.UpdateExtent({ static_cast<uint32_t>(microTriangleCount), chunkTriangles });
		scope.DispatchComputePass(cmd, bakePipeline, pushWriter);

		invocationBudget -= static_cast<uint64_t>(chunkTriangles) * microTriangleCount;
		m_bakeTriangleCursor += chunkTriangles;

		if (m_bakeTriangleCursor >= entry.triangleCount)
		{
			++m_bakeEntryCursor;
			m_bakeTriangleCursor = 0u;
		}
	}

	++m_bakeFrameCount;

	return m_bakeEntryCursor >= m_entries.size();
}

void OpacityMicromapSystem::RecordMicromapBuilds(VkCommandBuffer cmd)
{
	std::vector<VkMicromapUsageEXT> usages(m_entries.size());
	std::vector<VkMicromapBuildInfoEXT> builds(m_entries.size());

	for (size_t entryIndex = 0; entryIndex < m_entries.size(); ++entryIndex)
	{
		const MeshEntry& entry = m_entries[entryIndex];

		usages[entryIndex] = MakeUsage(entry.uniqueCount, entry.subdivisionLevel);

		VkMicromapBuildInfoEXT& build = builds[entryIndex];
		build = MakeMicromapBuildInfo(&usages[entryIndex]);
		build.dstMicromap = entry.micromap;
		build.data.deviceAddress = m_buildInputBase + entry.dataOffset;
		build.scratchData.deviceAddress = m_scratchBase + entry.micromapScratchOffset;
		build.triangleArray.deviceAddress = m_buildInputBase + entry.triangleArrayOffset;
		build.triangleArrayStride = sizeof(VkMicromapTriangleEXT);
	}

	vkCmdBuildMicromapsEXT(cmd, static_cast<uint32_t>(builds.size()), builds.data());
}

void OpacityMicromapSystem::RecordBlasBuilds(VkCommandBuffer cmd)
{
	const size_t count = m_entries.size();

	std::vector<VkMicromapUsageEXT> usages(count);
	std::vector<VkAccelerationStructureTrianglesOpacityMicromapEXT> ommGeometries(count);
	std::vector<VkAccelerationStructureGeometryKHR> geometries(count);
	std::vector<VkAccelerationStructureBuildGeometryInfoKHR> builds(count);
	std::vector<VkAccelerationStructureBuildRangeInfoKHR> ranges(count);
	std::vector<const VkAccelerationStructureBuildRangeInfoKHR*> rangePointers(count);

	for (size_t entryIndex = 0; entryIndex < count; ++entryIndex)
	{
		const MeshEntry& entry = m_entries[entryIndex];

		usages[entryIndex] = MakeUsage(entry.referencedCount, entry.subdivisionLevel);

		auto& ommGeometry = ommGeometries[entryIndex];
		ommGeometry = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_TRIANGLES_OPACITY_MICROMAP_EXT };
		ommGeometry.indexType = VK_INDEX_TYPE_UINT32;
		ommGeometry.indexBuffer.deviceAddress = m_buildInputBase + entry.ommIndexOffset;
		ommGeometry.indexStride = sizeof(int32_t);
		ommGeometry.baseTriangle = 0u;
		ommGeometry.usageCountsCount = (entry.referencedCount > 0u) ? 1u : 0u;
		ommGeometry.pUsageCounts = (entry.referencedCount > 0u) ? &usages[entryIndex] : nullptr;
		ommGeometry.micromap = entry.micromap;

		auto& geometry = geometries[entryIndex];
		geometry = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR };
		geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
		geometry.flags = 0;

		auto& triangles = geometry.geometry.triangles;
		triangles.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
		triangles.pNext = &ommGeometry;
		triangles.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
		triangles.vertexData.deviceAddress = entry.vertexAddress;
		triangles.vertexStride = sizeof(Vertex);
		triangles.maxVertex = entry.maxVertex;
		triangles.indexType = VK_INDEX_TYPE_UINT32;
		triangles.indexData.deviceAddress = entry.indexAddress;
		triangles.transformData.deviceAddress = 0;

		auto& build = builds[entryIndex];
		build = { VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR };
		build.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
		build.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
		build.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
		build.geometryCount = 1u;
		build.pGeometries = &geometry;
		build.dstAccelerationStructure = entry.blas;
		build.scratchData.deviceAddress = m_scratchBase + entry.blasScratchOffset;

		ranges[entryIndex] = { entry.triangleCount, 0u, 0u, 0u };
		rangePointers[entryIndex] = &ranges[entryIndex];
	}

	vkCmdBuildAccelerationStructuresKHR(cmd, static_cast<uint32_t>(count), builds.data(), rangePointers.data());
}

void OpacityMicromapSystem::RecordAddressSwap(VkCommandBuffer cmd, const AllocatedBuffer& blasAddressBuffer)
{
	// Last frame's tlas_instances may still be reading the table on this queue.
	B::ComputeReadToTransferWrite(cmd, blasAddressBuffer);

	for (const MeshEntry& entry : m_entries)
	{
		const uint64_t address = m_bEnabled ? entry.ommBlasAddress : entry.baseBlasAddress;

		vkCmdUpdateBuffer(
			cmd,
			blasAddressBuffer.m_buffer,
			static_cast<VkDeviceSize>(entry.rtMeshID) * sizeof(uint64_t),
			sizeof(uint64_t),
			&address);
	}

	B::CmdFillToComputeRW(cmd, blasAddressBuffer);

	m_bActive = m_bEnabled;
}

void OpacityMicromapSystem::Update(Allocator& allocator, uint32_t framesInFlight)
{
	// The recording frame's fence has been waited on once every frame slot has cycled.
	if (m_phase == Phase::BakeInFlight)
	{
		if (++m_framesSinceRecord <= framesInFlight + 1u) return;

		VK_CHECK(vmaInvalidateAllocation(allocator.GetVma(), m_bakeReadbackBuffer.m_allocation, 0, VK_WHOLE_SIZE));

		CompactFromReadback();
		FreeBakeBuffers(allocator);
		StoreCache();
		CreateBuildObjects(allocator);
		return;
	}

	if (m_phase == Phase::Built && m_bBuildInputsAlive)
	{
		if (++m_framesSinceRecord <= framesInFlight + 1u) return;

		FreeBuildInputs(allocator);
	}
}

OpacityMicromapStatus OpacityMicromapSystem::GetStatus() const noexcept
{
	OpacityMicromapStatus status{};
	status.supported = m_bSupported;
	status.built = (m_phase == Phase::Built);
	status.active = m_bActive;
	status.loadedFromCache = m_bLoadedFromCache;
	status.meshCount = static_cast<uint32_t>(m_entries.size());
	status.triangleCount = m_totalTriangles;
	status.uniqueMicromapCount = m_totalUnique;
	status.specialIndexTriangleCount = m_totalSpecial;
	status.subdivisionLevel = m_builtLevel;
	status.maxSubdivisionLevel = std::max(m_maxSubdivisionLevel, 2u);
	status.micromapBytes = m_micromapBytes;
	status.blasBytes = m_blasBytes;
	return status;
}