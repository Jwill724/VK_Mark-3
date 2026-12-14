#pragma once

#include "renderer/backend/VulkanForward.h"
#include "renderer/backend/memory/AllocatedBuffer.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string_view>
#include <vector>

class Device;
class Allocator;
class ComputeScope;
class PushDescriptorWriter;
struct PipelineHandle;
struct Mesh;
struct Material;

// Editor / runtime settings. Only `enabled` applies live; the bake settings apply on the next build.
struct OpacityMicromapSettings
{
	bool     enabled = true;          // swaps the TLAS between OMM and plain BLASes, no rebuild
	uint32_t subdivisionLevel = 6u;   // 4^level micro-triangles per triangle
	uint32_t maxTexelsPerAxis = 32u;  // footprints wider than this stay unknown (shader alpha test)
};

struct OpacityMicromapStatus
{
	bool     supported = false;
	bool     built = false;
	bool     active = false;
	bool     loadedFromCache = false;
	uint32_t meshCount = 0u;
	uint32_t triangleCount = 0u;
	uint32_t uniqueMicromapCount = 0u;        // stored micromap entries after dedupe
	uint32_t specialIndexTriangleCount = 0u;  // uniform triangles resolved with no micromap data
	uint32_t subdivisionLevel = 0u;
	uint32_t maxSubdivisionLevel = 2u;
	uint64_t micromapBytes = 0u;
	uint64_t blasBytes = 0u;
};

// Matches OMMBakePush in core/omm_bake.comp.
struct alignas(8) OMMBakePush
{
	uint64_t stateWordsAddress = 0u;

	uint32_t meshID = 0u;
	uint32_t materialID = 0u;
	uint32_t triangleBase = 0u;
	uint32_t triangleCount = 0u;

	uint32_t stateWordOffset = 0u;
	uint32_t subdivisionLevel = 0u;
	uint32_t maxTexelsPerAxis = 0u;
	uint32_t pad0 = 0u;
};
static_assert(offsetof(OMMBakePush, meshID) == 8);
static_assert(offsetof(OMMBakePush, stateWordOffset) == 24);
static_assert(sizeof(OMMBakePush) == 40);

// Opacity micromaps (VK_EXT_opacity_micromap) for alpha-tested BLAS meshes.
// The plain BLASes from BuildMeshBLAS stay untouched: this builds a second BLAS per
// alpha-tested mesh with a micromap attached, then points the BLAS address table at
// whichever set is enabled. Toggling only swaps addresses and rebuilds the TLAS.
//
// Flow:
//   cache hit  -> PrepareBuild creates every object and uploads the cached data,
//                 the next frame builds micromaps + OMM BLASes.
//   cache miss -> GPU bake, copy to readback, then once that frame retires the CPU
//                 compacts the states (special indices + dedupe), writes the cache
//                 and follows the cache-hit path.
class OpacityMicromapSystem final
{
public:
	struct Candidate
	{
		uint32_t rtMeshID = UINT32_MAX;
		uint32_t materialID = UINT32_MAX;
	};

	struct BuildInputs
	{
		const std::vector<Candidate>& candidates;
		const std::vector<Mesh>& meshes;
		const std::vector<Material>& materials;
		const std::vector<uint64_t>& baseBlasAddresses;
		VkDeviceAddress               vertexBufferAddress = 0u;
		VkDeviceAddress               indexBufferAddress = 0u;
		std::string_view              cacheName;          // scene set, used for the cache file name
		bool                          forceBake = false;  // skip the cache and overwrite it
	};

	void Init(const Device& device);
	void Shutdown(Allocator& allocator);

	// Copies the bake settings stored in this scene set's cache file, so a launch picks up
	// the level and texel budget of the last rebuild. Returns false when there is no valid file.
	bool LoadCachedSettings(std::string_view cacheName, OpacityMicromapSettings& settings) const;

	// Call after the plain BLASes, meshes and materials are uploaded.
	void PrepareBuild(const BuildInputs& inputs, const OpacityMicromapSettings& settings, Allocator& allocator);

	void SetEnabled(bool enabled) noexcept;

	bool IsSupported() const noexcept { return m_bSupported; }

	bool HasPendingWork() const noexcept
	{
		return m_phase == Phase::BakePending ||
			m_phase == Phase::BuildPending ||
			m_bAddressSwapPending;
	}

	// Render graph, U0 before TLAS_Build: bake + readback copy, or micromap + OMM BLAS
	// builds, and the BLAS address swap. The caller rebuilds the TLAS in the same frame.
	void Record(
		VkCommandBuffer cmd,
		ComputeScope& scope,
		PushDescriptorWriter& pushWriter,
		const PipelineHandle& bakePipeline,
		const AllocatedBuffer& blasAddressBuffer);

	// Call once per frame before the graph records. Finishes a retired bake (compaction,
	// cache write, build setup) and frees build-only buffers once their frame retired.
	void Update(Allocator& allocator, uint32_t framesInFlight);

	OpacityMicromapStatus GetStatus() const noexcept;

private:
	enum class Phase
	{
		Idle,
		BakePending,   // bake slices recorded over the next frames
		BakeInFlight,  // waiting for the bake frame to retire before readback
		BuildPending,  // micromap + BLAS builds recorded next frame
		Built
	};

	struct MeshEntry
	{
		uint32_t rtMeshID = UINT32_MAX;
		uint32_t materialID = UINT32_MAX;
		uint32_t triangleCount = 0u;
		uint32_t subdivisionLevel = 0u;

		VkDeviceAddress vertexAddress = 0u;
		VkDeviceAddress indexAddress = 0u;
		uint32_t maxVertex = 0u;

		VkDeviceSize bakeStateOffset = 0u;      // bytes into the bake state buffer

		uint32_t uniqueCount = 0u;              // micromap entries after dedupe (>= 1)
		uint32_t referencedCount = 0u;          // triangles pointing at a micromap entry

		VkDeviceSize dataOffset = 0u;           // bytes into the build input buffer (256 aligned)
		VkDeviceSize triangleArrayOffset = 0u;  // bytes into the build input buffer (256 aligned)
		VkDeviceSize ommIndexOffset = 0u;       // bytes into the build input buffer (256 aligned)
		VkDeviceSize micromapScratchOffset = 0u;
		VkDeviceSize blasScratchOffset = 0u;

		VkMicromapEXT micromap = VK_NULL_HANDLE;
		VkAccelerationStructureKHR blas = VK_NULL_HANDLE;

		uint64_t baseBlasAddress = 0u;
		uint64_t ommBlasAddress = 0u;
	};

	// CPU-side result of the bake, and the cache file payload.
	struct CompactedMesh
	{
		uint32_t uniqueCount = 0u;
		std::vector<int32_t>  triangleIndices;   // micromap entry, or a VK_OPACITY_MICROMAP_SPECIAL_INDEX_*
		std::vector<uint32_t> uniqueStateWords;  // uniqueCount * wordsPerTriangle
	};

	void DestroyObjects(Allocator& allocator);
	void FreeBakeBuffers(Allocator& allocator);
	void FreeBuildInputs(Allocator& allocator);

	void AllocateBakeBuffers(Allocator& allocator);
	void CompactFromReadback();
	bool LoadCache();
	void StoreCache() const;
	void CreateBuildObjects(Allocator& allocator);

	// Records one budgeted slice of the bake; returns true once every mesh is baked.
	bool RecordBakeSlice(VkCommandBuffer cmd, ComputeScope& scope, PushDescriptorWriter& pushWriter, const PipelineHandle& bakePipeline);
	void RecordMicromapBuilds(VkCommandBuffer cmd);
	void RecordBlasBuilds(VkCommandBuffer cmd);
	void RecordAddressSwap(VkCommandBuffer cmd, const AllocatedBuffer& blasAddressBuffer);

	VkDevice     m_device = VK_NULL_HANDLE;
	VkDeviceSize m_scratchAlignment = 256u;
	uint32_t     m_maxSubdivisionLevel = 0u;
	bool         m_bSupported = false;

	std::vector<MeshEntry>     m_entries;
	std::vector<CompactedMesh> m_compacted;  // only alive between bake/load and CreateBuildObjects

	// Persistent: referenced by the OMM BLASes.
	AllocatedBuffer m_micromapStorage;
	AllocatedBuffer m_blasStorage;

	// Bake only (cache miss).
	AllocatedBuffer m_bakeStateBuffer;
	AllocatedBuffer m_bakeReadbackBuffer;
	VkDeviceSize    m_bakeStateBytes = 0u;
	uint32_t        m_bakeEntryCursor = 0u;
	uint32_t        m_bakeTriangleCursor = 0u;
	uint32_t        m_bakeFrameCount = 0u;

	// Build only: micromap data, triangle arrays and OMM index buffers in one upload buffer.
	AllocatedBuffer m_buildInputBuffer;
	AllocatedBuffer m_scratchBuffer;
	VkDeviceAddress m_buildInputBase = 0u;
	VkDeviceAddress m_scratchBase = 0u;

	std::filesystem::path m_cachePath;
	uint64_t m_cacheKey = 0u;

	uint32_t m_maxTexelsPerAxis = 32u;
	uint32_t m_totalTriangles = 0u;
	uint32_t m_totalUnique = 0u;
	uint32_t m_totalSpecial = 0u;
	uint32_t m_builtLevel = 0u;
	uint64_t m_micromapBytes = 0u;
	uint64_t m_blasBytes = 0u;

	Phase    m_phase = Phase::Idle;
	uint32_t m_framesSinceRecord = 0u;
	bool     m_bBuildInputsAlive = false;
	bool     m_bLoadedFromCache = false;
	bool     m_bEnabled = true;
	bool     m_bActive = false;
	bool     m_bAddressSwapPending = false;
};