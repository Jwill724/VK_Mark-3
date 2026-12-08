#pragma once

#include <cstdint>
#include <glm/glm.hpp>

#include "../RendererDefinitions.h"

// Mirrors GIShadowTile / GIShadowInfo in common.glsl (std140, vec4-only).
struct alignas(16) GIShadowTileGPU
{
	glm::vec4 originWS{ 0.0f };    // xyz pivot, w = valid
	glm::vec4 tangentWS{ 0.0f };   // xyz, w = tile min u
	glm::vec4 bitangentWS{ 0.0f }; // xyz, w = tile min v
	glm::vec4 directionWS{ 0.0f }; // xyz toward light
};

struct alignas(16) GIShadowInfoGPU
{
	glm::vec4 originWS{ 0.0f };
	glm::vec4 tangentWS{ 0.0f };
	glm::vec4 bitangentWS{ 0.0f };
	glm::vec4 directionWS{ 0.0f };
	glm::vec4 params{ 0.0f }; // x tileWorldSize, y texelWorldSize, z mapResolution, w enabled
	glm::vec4 bias{ 0.0f };   // x normalOffsetTexels, y depthBiasTexels, z coverageToleranceTexels, w maxSlopeBiasTexels
	GIShadowTileGPU tiles[RendererDefinitions::GI_SHADOW_TILE_COUNT]{};
};

// Mirrors the push block in gi_shadow_trace.comp.
struct GIShadowTracePush
{
	glm::vec4  originWS{ 0.0f };
	glm::vec4  tangentWS{ 0.0f };
	glm::vec4  bitangentWS{ 0.0f };
	glm::vec4  directionWS{ 0.0f };
	glm::uvec4 tileSlots{ 0u };
	glm::vec4  tileMinU{ 0.0f };
	glm::vec4  tileMinV{ 0.0f };
	glm::uvec4 info{ 0u };
};

static_assert(sizeof(GIShadowTileGPU) == 64u);
static_assert(sizeof(GIShadowInfoGPU) == 96u + 64u * RendererDefinitions::GI_SHADOW_TILE_COUNT);
static_assert(sizeof(GIShadowTracePush) == 128u);
static_assert(sizeof(GIShadowTracePush) <= RendererDefinitions::MAX_PUSH_CONSTANT_SIZE);
static_assert(RendererDefinitions::GI_SHADOW_MAX_TILES_PER_DISPATCH == 4u, "Push block packs tiles into vec4s");
