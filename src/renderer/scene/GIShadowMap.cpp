#include "pch.h"

#include "GIShadowMap.h"

#include <algorithm>

namespace RD = RendererDefinitions;

static constexpr float GI_SHADOW_TILE_WORLD_SIZE =
RD::GI_SHADOW_WORLD_EXTENT / static_cast<float>(RD::GI_SHADOW_TILES_PER_AXIS);

static constexpr float GI_SHADOW_TEXEL_WORLD_SIZE =
RD::GI_SHADOW_WORLD_EXTENT / static_cast<float>(RD::GI_SHADOW_MAP_RES);

static int32_t WrapTileCoord(int32_t tileCoord)
{
	const int32_t tilesPerAxis = static_cast<int32_t>(RD::GI_SHADOW_TILES_PER_AXIS);
	const int32_t wrapped = tileCoord % tilesPerAxis;
	return wrapped < 0 ? wrapped + tilesPerAxis : wrapped;
}

static uint32_t SlotIndexFromTile(glm::ivec2 absoluteTile)
{
	return static_cast<uint32_t>(WrapTileCoord(absoluteTile.y)) * RD::GI_SHADOW_TILES_PER_AXIS
		+ static_cast<uint32_t>(WrapTileCoord(absoluteTile.x));
}

void GIShadowMap::UpdateBasis(const glm::vec3& directionToLight)
{
	const glm::vec3 direction = glm::normalize(directionToLight);

	// Parallel transport keeps the tangent continuous as the light moves.
	glm::vec3 tangent = m_tangent - direction * glm::dot(m_tangent, direction);

	if (!m_bBasisValid || glm::dot(tangent, tangent) < 1e-6f)
	{
		const glm::vec3 reference = std::abs(direction.y) < 0.99f
			? glm::vec3(0.0f, 1.0f, 0.0f)
			: glm::vec3(1.0f, 0.0f, 0.0f);

		tangent = glm::cross(reference, direction);
	}

	m_direction = direction;
	m_tangent = glm::normalize(tangent);
	m_bitangent = glm::cross(m_direction, m_tangent);
	m_bBasisValid = true;
}

GIShadowTileGPU GIShadowMap::BuildTileRecord(glm::ivec2 absoluteTile) const
{
	GIShadowTileGPU record{};

	record.originWS = glm::vec4(m_pivot, 1.0f);
	record.tangentWS = glm::vec4(m_tangent, static_cast<float>(absoluteTile.x) * GI_SHADOW_TILE_WORLD_SIZE);
	record.bitangentWS = glm::vec4(m_bitangent, static_cast<float>(absoluteTile.y) * GI_SHADOW_TILE_WORLD_SIZE);
	record.directionWS = glm::vec4(m_direction, 0.0f);

	return record;
}

void GIShadowMap::Invalidate() noexcept
{
	for (TileState& tile : m_tiles)
		tile.bValid = false;

	m_pendingTileCount = 0u;
	m_bPivotValid = false;
}

void GIShadowMap::Update(bool bActive, const glm::vec3& cameraPosition, const glm::vec3& directionToLight)
{
	m_pendingTileCount = 0u;
	m_tracePush.info = glm::uvec4(0u);

	if (!bActive)
	{
		Invalidate();
		m_gpuInfo.params.w = 0.0f;
		return;
	}

	++m_updateIndex;

	UpdateBasis(directionToLight);

	if (!m_bPivotValid || glm::distance(cameraPosition, m_pivot) > m_settings.repivotDistance)
	{
		m_pivot = cameraPosition;
		m_bPivotValid = true;
		++m_pivotGeneration;
	}

	const glm::vec3 cameraOffset = cameraPosition - m_pivot;

	const glm::ivec2 cameraTile(
		static_cast<int32_t>(std::floor(glm::dot(cameraOffset, m_tangent) / GI_SHADOW_TILE_WORLD_SIZE)),
		static_cast<int32_t>(std::floor(glm::dot(cameraOffset, m_bitangent) / GI_SHADOW_TILE_WORLD_SIZE)));

	const float cameraHeight = glm::dot(cameraOffset, m_direction);
	const float refreshCos = std::cos(glm::radians(m_settings.refreshAngleDeg));

	enum : uint32_t
	{
		PRIORITY_MISPLACED = 0u,
		PRIORITY_LIGHT_MOVED = 1u,
		PRIORITY_ROUND_ROBIN = 2u,
	};

	struct Candidate
	{
		glm::ivec2 absoluteTile{ 0 };
		uint32_t   slotIndex = 0u;
		uint32_t   priority = 0u;
		uint64_t   lastRenderedUpdate = 0u;
		int32_t    cameraDistance = 0;
	};

	std::array<Candidate, RD::GI_SHADOW_TILE_COUNT> candidates{};
	uint32_t candidateCount = 0u;
	bool bAnyMisplaced = false;

	const int32_t halfTiles = static_cast<int32_t>(RD::GI_SHADOW_TILES_PER_AXIS / 2u);

	for (int32_t offsetY = -halfTiles; offsetY < halfTiles; ++offsetY)
	{
		for (int32_t offsetX = -halfTiles; offsetX < halfTiles; ++offsetX)
		{
			const glm::ivec2 absoluteTile = cameraTile + glm::ivec2(offsetX, offsetY);
			const uint32_t slotIndex = SlotIndexFromTile(absoluteTile);
			const TileState& tile = m_tiles[slotIndex];

			const bool bMisplaced =
				!tile.bValid ||
				tile.absoluteTile != absoluteTile ||
				tile.pivotGeneration != m_pivotGeneration;

			const bool bLightMoved =
				!bMisplaced &&
				glm::dot(glm::vec3(tile.record.directionWS), m_direction) < refreshCos;

			uint32_t priority = PRIORITY_ROUND_ROBIN;

			if (bMisplaced)
				priority = PRIORITY_MISPLACED;
			else if (bLightMoved)
				priority = PRIORITY_LIGHT_MOVED;
			else if (!m_settings.bContinuousRefresh)
				continue;

			bAnyMisplaced = bAnyMisplaced || bMisplaced;

			Candidate& candidate = candidates[candidateCount++];
			candidate.absoluteTile = absoluteTile;
			candidate.slotIndex = slotIndex;
			candidate.priority = priority;
			candidate.lastRenderedUpdate = tile.lastRenderedUpdate;
			candidate.cameraDistance = std::abs(offsetX) + std::abs(offsetY);
		}
	}

	std::sort(
		candidates.begin(),
		candidates.begin() + candidateCount,
		[](const Candidate& left, const Candidate& right)
		{
			if (left.priority != right.priority)
				return left.priority < right.priority;

			if (left.priority == PRIORITY_MISPLACED)
				return left.cameraDistance < right.cameraDistance;

			return left.lastRenderedUpdate < right.lastRenderedUpdate;
		});

	const uint32_t frameBudget = std::min(
		bAnyMisplaced ? m_settings.catchUpTilesPerFrame : m_settings.tilesPerFrame,
		RD::GI_SHADOW_MAX_TILES_PER_DISPATCH);

	m_pendingTileCount = std::min(candidateCount, frameBudget);

	for (uint32_t pendingIndex = 0u; pendingIndex < m_pendingTileCount; ++pendingIndex)
	{
		const Candidate& candidate = candidates[pendingIndex];

		m_pendingTiles[pendingIndex].slotIndex = candidate.slotIndex;
		m_pendingTiles[pendingIndex].absoluteTile = candidate.absoluteTile;

		m_tracePush.tileSlots[pendingIndex] = candidate.slotIndex;
		m_tracePush.tileMinU[pendingIndex] = static_cast<float>(candidate.absoluteTile.x) * GI_SHADOW_TILE_WORLD_SIZE;
		m_tracePush.tileMinV[pendingIndex] = static_cast<float>(candidate.absoluteTile.y) * GI_SHADOW_TILE_WORLD_SIZE;
	}

	m_tracePush.originWS = glm::vec4(m_pivot, cameraHeight + m_settings.traceHeightAbove);
	m_tracePush.tangentWS = glm::vec4(m_tangent, GI_SHADOW_TEXEL_WORLD_SIZE);
	m_tracePush.bitangentWS = glm::vec4(m_bitangent, m_settings.traceHeightAbove + m_settings.traceDepthBelow);
	m_tracePush.directionWS = glm::vec4(m_direction, 0.0f);
	m_tracePush.info = glm::uvec4(m_pendingTileCount, 0u, 0u, 0u);

	BuildGPUInfo();
}

void GIShadowMap::BuildGPUInfo()
{
	m_gpuInfo.originWS = glm::vec4(m_pivot, 0.0f);
	m_gpuInfo.tangentWS = glm::vec4(m_tangent, 0.0f);
	m_gpuInfo.bitangentWS = glm::vec4(m_bitangent, 0.0f);
	m_gpuInfo.directionWS = glm::vec4(m_direction, 0.0f);

	m_gpuInfo.params = glm::vec4(
		GI_SHADOW_TILE_WORLD_SIZE,
		GI_SHADOW_TEXEL_WORLD_SIZE,
		static_cast<float>(RD::GI_SHADOW_MAP_RES),
		1.0f);

	m_gpuInfo.bias = glm::vec4(
		m_settings.normalOffsetTexels,
		m_settings.depthBiasTexels,
		m_settings.coverageToleranceTexels,
		m_settings.maxSlopeBiasTexels);

	for (uint32_t slotIndex = 0u; slotIndex < RD::GI_SHADOW_TILE_COUNT; ++slotIndex)
	{
		m_gpuInfo.tiles[slotIndex] = m_tiles[slotIndex].record;
		m_gpuInfo.tiles[slotIndex].originWS.w = m_tiles[slotIndex].bValid ? 1.0f : 0.0f;
	}

	// Every reader declares GIShadowMap, so the graph orders it after this frame's trace.
	// Pending tiles can publish their new record in the same frame they are written.
	for (uint32_t pendingIndex = 0u; pendingIndex < m_pendingTileCount; ++pendingIndex)
	{
		const PendingTile& pending = m_pendingTiles[pendingIndex];
		m_gpuInfo.tiles[pending.slotIndex] = BuildTileRecord(pending.absoluteTile);
	}
}

void GIShadowMap::OnSubmitted(bool bRendered) noexcept
{
	if (bRendered)
	{
		for (uint32_t pendingIndex = 0u; pendingIndex < m_pendingTileCount; ++pendingIndex)
		{
			const PendingTile& pending = m_pendingTiles[pendingIndex];
			TileState& tile = m_tiles[pending.slotIndex];

			tile.record = BuildTileRecord(pending.absoluteTile);
			tile.absoluteTile = pending.absoluteTile;
			tile.pivotGeneration = m_pivotGeneration;
			tile.lastRenderedUpdate = m_updateIndex;
			tile.bValid = true;
		}
	}

	m_pendingTileCount = 0u;
}