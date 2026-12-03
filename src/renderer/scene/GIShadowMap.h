#pragma once

#include "GIShadowTypes.h"

#include <array>

class GIShadowMap
{
public:
	struct Settings
	{
		uint32_t tilesPerFrame = 1u;
		uint32_t catchUpTilesPerFrame = RendererDefinitions::GI_SHADOW_MAX_TILES_PER_DISPATCH;
		bool     bContinuousRefresh = true;
		float    refreshAngleDeg = 0.25f;
		float    repivotDistance = 96.0f;
		float    traceHeightAbove = 256.0f;
		float    traceDepthBelow = 256.0f;
		float    normalOffsetTexels = 1.0f;
		float    depthBiasTexels = 0.5f;
		float    coverageToleranceTexels = 1.0f;
		float    maxSlopeBiasTexels = 2.0f;
	};

	void Update(bool bActive, const glm::vec3& cameraPosition, const glm::vec3& directionToLight);
	void Invalidate() noexcept;
	void OnSubmitted(bool bRendered) noexcept;

	bool     HasWork() const noexcept { return m_pendingTileCount > 0u; }
	uint32_t GetPendingTileCount() const noexcept { return m_pendingTileCount; }

	const GIShadowInfoGPU& GetGPUInfo()   const noexcept { return m_gpuInfo; }
	const GIShadowTracePush& GetTracePush() const noexcept { return m_tracePush; }

	Settings& GetSettings()       noexcept { return m_settings; }
	const Settings& GetSettings() const noexcept { return m_settings; }

private:
	struct TileState
	{
		GIShadowTileGPU record{};
		glm::ivec2      absoluteTile{ 0 };
		uint32_t        pivotGeneration = 0u;
		uint64_t        lastRenderedUpdate = 0u;
		bool            bValid = false;
	};

	struct PendingTile
	{
		uint32_t   slotIndex = 0u;
		glm::ivec2 absoluteTile{ 0 };
	};

	void UpdateBasis(const glm::vec3& directionToLight);
	GIShadowTileGPU BuildTileRecord(glm::ivec2 absoluteTile) const;
	void BuildGPUInfo();

	Settings m_settings;

	std::array<TileState, RendererDefinitions::GI_SHADOW_TILE_COUNT> m_tiles{};
	std::array<PendingTile, RendererDefinitions::GI_SHADOW_MAX_TILES_PER_DISPATCH> m_pendingTiles{};
	uint32_t m_pendingTileCount = 0u;

	glm::vec3 m_pivot{ 0.0f };
	glm::vec3 m_direction{ 0.0f, 1.0f, 0.0f };
	glm::vec3 m_tangent{ 1.0f, 0.0f, 0.0f };
	glm::vec3 m_bitangent{ 0.0f, 0.0f, 1.0f };

	uint32_t m_pivotGeneration = 0u;
	uint64_t m_updateIndex = 0u;
	bool     m_bPivotValid = false;
	bool     m_bBasisValid = false;

	GIShadowInfoGPU   m_gpuInfo{};
	GIShadowTracePush m_tracePush{};
};
