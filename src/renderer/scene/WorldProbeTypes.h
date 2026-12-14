#pragma once

#include <glm/glm.hpp>
#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include "renderer/RendererDefinitions.h"

inline constexpr uint32_t WORLD_PROBE_QUEUE_COUNT = 3u;
inline constexpr uint32_t WORLD_PROBE_SCROLL_QUEUE = 0u;
inline constexpr uint32_t WORLD_PROBE_FULL_QUEUE = 1u;
inline constexpr uint32_t WORLD_PROBE_RELIGHT_QUEUE = 2u;
inline constexpr uint32_t WORLD_PROBE_QUARTER_SCROLL = 1u;

struct alignas(16) WorldProbeCascadeDesc
{
	glm::uvec4 dimsCount{ 0u };
	glm::vec4 originSpacing{ 0.0f };
	glm::ivec4 baseCell{ 0 };
	glm::vec4 trace{ 0.0f }; // tMax, normalized visibility range, edge fade, ray bias
	glm::uvec4 schedule{ 0u }; // full start/count, relight start/count
};

struct alignas(16) WorldProbeHeader
{
	glm::uvec4 layoutInfo{ 0u }; // cascade count, enabled probe count, full rays, quarter rays
	glm::uvec4 revisions{ 0u };
	glm::vec4 gather{ 0.0f };
	glm::vec4 blend{ 0.0f };
	glm::vec4 relocation0{ 0.0f };
	glm::vec4 relocation1{ 0.0f };
	glm::uvec4 atlas{ 0u };
	glm::uvec4 schedule{ 0u };
	WorldProbeCascadeDesc cascades[RendererDefinitions::WORLD_PROBE_CASCADE_COUNT]{};
};
using WorldProbeFrameInfo = WorldProbeHeader;

struct alignas(16) WorldProbeData
{
	glm::vec4 position{ 0.0f };
	glm::uvec4 state{ 0u };
	glm::ivec4 cell{ 0 };
	glm::uvec4 meta{ 0u }; // last geometry trace, last relight, stable passes, update count
	glm::vec4 sky[6]{};
	glm::vec4 bounce[6]{};
	glm::uvec4 rayClassMask{ 0u };
};
struct alignas(16) WorldProbeTraceSummary
{
	glm::vec4 distance{ 0.0f };
	glm::uvec4 direction{ 0u }; // bit 31 identifies a quarter-ray index
	glm::uvec4 counts{ 0u };
};
struct WorldProbeHitRecord
{
	uint32_t instanceID = UINT32_MAX;
	uint32_t primID = 0u;
	uint32_t bary = 0u;      // packUnorm2x16
	float    distance = 0.0f;
};
struct alignas(16) WorldProbePush
{
	glm::uvec4 update{ 0u }; // phase/queue, explicit reset, reserved, frame
};
struct alignas(16) WorldProbeDebugPush
{
	glm::vec4 params{ 0.0f };
	glm::uvec4 mode{ 0u }; // view, show inactive, frame, cascade+1 (0=all)
};
struct WorldProbeDispatchCommand
{
	uint32_t x = 0u, y = 1u, z = 1u;
};

struct alignas(16) WorldProbeCacheInfo
{
	glm::mat4 viewProjection{ 1.0f };
	glm::mat4 inverseViewProjection{ 1.0f };
	glm::mat4 view{ 1.0f };
	glm::vec4 cameraPosition{ 0.0f };
	glm::vec4 depthBias{ 0.1f, 150.0f, 0.02f, 1.0f };
	glm::vec4 fallbackSky{ 0.0f };
	glm::uvec4 options{ 1u, 0u, 0u, 0u }; // 1=fog only, 3=fog+directional surfaces
};

static_assert(offsetof(WorldProbeCacheInfo, inverseViewProjection) == 64);
static_assert(offsetof(WorldProbeCacheInfo, view) == 128);
static_assert(offsetof(WorldProbeCacheInfo, cameraPosition) == 192);
static_assert(offsetof(WorldProbeCacheInfo, depthBias) == 208);
static_assert(offsetof(WorldProbeCacheInfo, fallbackSky) == 224);
static_assert(offsetof(WorldProbeCacheInfo, options) == 240);
static_assert(sizeof(WorldProbeCacheInfo) == 256);

static_assert(sizeof(WorldProbeFrameInfo) == 528);
static_assert(alignof(WorldProbeFrameInfo) == 16);

static_assert(sizeof(WorldProbeCascadeDesc) == 80);
static_assert(offsetof(WorldProbeCascadeDesc, originSpacing) == 16);
static_assert(offsetof(WorldProbeCascadeDesc, baseCell) == 32);
static_assert(offsetof(WorldProbeCascadeDesc, trace) == 48);
static_assert(offsetof(WorldProbeCascadeDesc, schedule) == 64);
static_assert(sizeof(WorldProbeHeader) == 528);
static_assert(offsetof(WorldProbeHeader, revisions) == 16);
static_assert(offsetof(WorldProbeHeader, gather) == 32);
static_assert(offsetof(WorldProbeHeader, blend) == 48);
static_assert(offsetof(WorldProbeHeader, relocation0) == 64);
static_assert(offsetof(WorldProbeHeader, relocation1) == 80);
static_assert(offsetof(WorldProbeHeader, atlas) == 96);
static_assert(offsetof(WorldProbeHeader, schedule) == 112);
static_assert(offsetof(WorldProbeHeader, cascades) == 128);
static_assert(sizeof(WorldProbeData) == 272);
static_assert(offsetof(WorldProbeData, state) == 16);
static_assert(offsetof(WorldProbeData, cell) == 32);
static_assert(offsetof(WorldProbeData, meta) == 48);
static_assert(offsetof(WorldProbeData, sky) == 64);
static_assert(offsetof(WorldProbeData, bounce) == 160);
static_assert(offsetof(WorldProbeData, rayClassMask) == 256);
static_assert(sizeof(WorldProbeTraceSummary) == 48);
static_assert(offsetof(WorldProbeTraceSummary, direction) == 16);
static_assert(offsetof(WorldProbeTraceSummary, counts) == 32);
static_assert(sizeof(WorldProbeHitRecord) == 16);
static_assert(sizeof(WorldProbePush) == 16);
static_assert(sizeof(WorldProbeDebugPush) == 32);
static_assert(sizeof(WorldProbeDispatchCommand) == 12);
static_assert(std::is_trivially_copyable_v<WorldProbeHeader>);
static_assert(std::is_trivially_copyable_v<WorldProbeData>);
static_assert(std::is_trivially_copyable_v<WorldProbePush>);

inline constexpr size_t GetWorldProbeBufferBytes(uint32_t count) noexcept
{
	return sizeof(WorldProbeHeader) + static_cast<size_t>(count) * sizeof(WorldProbeData);
}
inline constexpr size_t GetWorldProbeIndirectOffset(uint32_t queue = 0u) noexcept
{
	return 16u + size_t(WORLD_PROBE_QUEUE_COUNT) * RendererDefinitions::WORLD_PROBE_COUNT * 4u
		+ static_cast<size_t>(queue) * sizeof(WorldProbeDispatchCommand);
}
inline constexpr size_t GetWorldProbeScheduleBytes() noexcept
{
	return GetWorldProbeIndirectOffset(WORLD_PROBE_QUEUE_COUNT);
}
inline constexpr size_t GetWorldProbeSummaryBytes() noexcept
{
	return static_cast<size_t>(RendererDefinitions::WORLD_PROBE_COUNT) * sizeof(WorldProbeTraceSummary);
}
inline constexpr size_t GetWorldProbeHitBytes() noexcept
{
	return static_cast<size_t>(RendererDefinitions::WORLD_PROBE_COUNT)
		* RendererDefinitions::WORLD_PROBE_RAYS_FULL
		* sizeof(WorldProbeHitRecord);
}
inline constexpr size_t GetWorldProbeVisibilityBytes() noexcept
{
	return static_cast<size_t>(1280u) * 800u * 2u;
}
inline constexpr size_t GetWorldProbeRadianceBytes() noexcept
{
	return static_cast<size_t>(1280u) * 800u * 8u;
}

struct WorldProbeSettings
{
	bool enabled = true;
	bool pauseUpdates = false;
	bool freezeClipmaps = false;
	bool followCamera = true;
	bool relocation = true;
	bool quarterResolutionScrollIn = true;
	glm::vec3 anchor{ 0.0f };
	glm::vec3 centerBias{ 0.0f };
	float baseSpacing = 2.0f;
	float spacingMultiplier = 2.0f;
	float viewForwardBias = 0.5f;
	float scrollHysteresis = 0.5f;
	float cascadeEdgeFade = 1.5f;
	uint32_t probesPerFrame = 1024u;
	float fullUpdateRatio = 0.16f;
	float cascadePriorityFalloff = 0.5f;
	float maxTraceDistance = 500.0f;
	float traceBias = 0.2f;
	float visibilityVariance = 0.02f;
	float visibilityExponent = 32.0f;
	float backfaceThreshold = 0.2f;
	float skyHistoryWeight = 0.85f;
	float minFrontfaceDistance = 0.5f;
	float relocationReturnStep = 0.1f;
	float relocationCellMargin = 0.01f;
	float relocationMoveEpsilon = 0.01f;
	bool debugDraw = false;
	bool debugShowInactive = true;
	uint32_t debugMode = 0u;
	int32_t debugCascade = -1;
	float debugRadius = 0.12f;
	float debugMaxDistance = 80.0f;
	float debugIntensity = 1.0f;

	bool cacheFog = true;
	bool cacheTransparency = true;
};

struct alignas(16) WorldProbeCachePush
{
	uint32_t flags = 3u;
	uint32_t pad0 = 0u;
	uint32_t pad1 = 0u;
	uint32_t pad2 = 0u;
};

struct WorldProbeCascadeRuntimeState
{
	glm::ivec3 baseCell{ 0 };
	uint32_t fullCursor = 0u;
	uint32_t relightCursor = 0u;
	bool hasBase = false;
};

struct WorldProbeLightingSweep
{
	uint32_t lastSkyRevision = 0u;
	uint32_t probesRemaining = 0u; // regular-budget visits left before every probe has seen the new sky
};

struct WorldProbeRuntimeState
{
	std::array<WorldProbeCascadeRuntimeState, RendererDefinitions::WORLD_PROBE_CASCADE_COUNT> cascades{};
	glm::vec3 lastHorizontalForward{ 0.0f, 0.0f, -1.0f };
	uint32_t epoch = 1u;
	uint32_t skyRevision = 1u;
	uint32_t geometryRevision = 1u;
	uint64_t resetRequested = 1u;
	uint64_t resetSubmitted = 0u;
	uint64_t preparedResetRequest = 0u;
	bool hasSettings = false;
	bool wasEnabled = false;
	bool framePrepared = false;
	std::array<glm::vec4, 11> skyInputs{};
	// Sun state at the last sky revision bump; motion is measured against it, not frame to frame.
	glm::vec3 sunReferenceDirection{ 0.0f, 1.0f, 0.0f };
	glm::vec4 sunReferenceColor{ 0.0f };
	WorldProbeLightingSweep lightingSweep{};
	static bool SameProbeVector(const glm::vec4& a, const glm::vec4& b) noexcept
	{
		return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w;
	}
};

struct alignas(16) WPTracePush
{
	RTShadowParams shadow{};
	glm::uvec4 update{ 0u };
	uint32_t brdfID = UINT32_MAX;
	uint32_t maxLights = 4u;
	float    probeFeedback = 0.9f;
	float    hitMipBias = 3.0f;
};

// 1:1 with restir_gi.glsl RTGI_FLAG_RADIANCE_HASH
inline constexpr uint32_t RTGI_FLAG_RADIANCE_HASH = 64u;

struct alignas(16) RTGIPush
{
	glm::vec2 halfResSize{ 0.0f };
	uint32_t  rayBase = 0u;         // RT_RAY_SLOT_GI
	uint32_t  rayCapacity = 0u;

	RTShadowParams shadow{};

	float    maxRayT = 50.0f;
	float    probeFeedback = 0.9f;
	float    hitMipBias = 2.0f;
	uint32_t hilbertLutID = UINT32_MAX;

	uint32_t brdfID = UINT32_MAX;
	uint32_t maxLights = 4u;        // RIS light candidates per hit
	uint32_t flags = 7u;            // bit0 radiance cache, bit1 temporal, bit2 spatial, bit3 validation, bit4 screen trace
	float    nearFieldScale = 2.0f;

	uint32_t screenSteps = 0u;
	float    screenMaxDistance = 0.0f;
	float    screenMinDistance = 0.0f;
	float    screenEdgeFadePixels = 0.0f;

	float    screenThickness = 0.0f;
	float    screenThicknessPerMeter = 0.0f;
	float    screenReprojTolerance = 0.0f;
	float    screenMinFacing = 0.0f;
};

struct alignas(16) RTGISpatialPush
{
	glm::vec2 halfResSize{ 0.0f };
	glm::vec2 halfResTexel{ 0.0f };

	float rayTMin = 0.0f;
	float rayBias = 0.0f;
	float normalBias = 0.0f;
	float spatialRadius = 12.0f;  // half-res pixels

	uint32_t hilbertLutID = 0u;
	uint32_t neighborCount = 5u;
	uint32_t flags = 7u;
	uint32_t hashFlags = 1u | 2u | 4u;    // RADIANCE_HASH_FLAG_JITTER_POSITION | RADIANCE_HASH_FLAG_JITTER_DIRECTION | RADIANCE_HASH_FLAG_NORMAL_BUCKET

	float    hashVoxelSize = 0.2f;   // cascade 0 cell side, metres
	uint32_t hashCascadeCount = 8u;
	uint32_t pad0 = 0u;
	uint32_t pad1 = 0u;
};

// Mirrors the push block in rtgi_hash_gather.comp.
struct alignas(16) RTGIHashGatherPush
{
	glm::vec2 halfResSize{ 0.0f };
	float     blend = 1.0f;          // 0 = per-pixel signal, 1 = bin mean
	uint32_t  minSamples = 2u;
};

static_assert(offsetof(WPTracePush, update) == 80);
static_assert(offsetof(WPTracePush, brdfID) == 96);
static_assert(offsetof(WPTracePush, probeFeedback) == 104);
static_assert(offsetof(WPTracePush, hitMipBias) == 108);
static_assert(sizeof(WPTracePush) == 112);

static_assert(offsetof(RTGIPush, rayBase) == 8);
static_assert(offsetof(RTGIPush, shadow) == 16);
static_assert(offsetof(RTGIPush, maxRayT) == 96);
static_assert(offsetof(RTGIPush, brdfID) == 112);
static_assert(offsetof(RTGIPush, nearFieldScale) == 124);
static_assert(offsetof(RTGIPush, screenSteps) == 128);
static_assert(offsetof(RTGIPush, screenThickness) == 144);
static_assert(sizeof(RTGIPush) == 160);

static_assert(offsetof(RTGISpatialPush, halfResTexel) == 8);
static_assert(offsetof(RTGISpatialPush, rayTMin) == 16);
static_assert(offsetof(RTGISpatialPush, hilbertLutID) == 32);
static_assert(offsetof(RTGISpatialPush, hashFlags) == 44);
static_assert(offsetof(RTGISpatialPush, hashVoxelSize) == 48);
static_assert(sizeof(RTGISpatialPush) == 64);

static_assert(offsetof(RTGIHashGatherPush, blend) == 8);
static_assert(sizeof(RTGIHashGatherPush) == 16);
