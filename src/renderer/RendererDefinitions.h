#pragma once

#include <cstdint>

// Every value in here will mirror itself on the GPU.

namespace RendererDefinitions
{
	// -------------
	// GPU Bindings
	// -------------
	// Descriptor info
	inline constexpr uint32_t GLOBAL_SET = 0u;
	inline constexpr uint32_t FRAME_SET = 1u;
	inline constexpr uint32_t PUSH_SET = 2u;

	// Shared between global and frame
	// ALL ssbos come from this table
	inline constexpr uint32_t ADDRESS_TABLE_BINDING = 0u;

	inline constexpr uint32_t GLOBAL_ATMOSPHERE_BINDING = 1u;

	// Global bindings
	inline constexpr uint32_t GLOBAL_BINDING_DEBUG_INLINE = 2u;
	inline constexpr uint32_t GLOBAL_BINDING_SAMPLER_CUBE = 3u;
	inline constexpr uint32_t GLOBAL_BINDING_COMBINED_SAMPLER = 4u;

	// Frame bindings
	inline constexpr uint32_t FRAME_BINDING_SCENE = 1u;
	inline constexpr uint32_t FRAME_BINDING_CSM = 2u;
	inline constexpr uint32_t FRAME_BINDING_CLUSTERED = 3u;
	inline constexpr uint32_t FRAME_BINDING_VOLUMETRIC = 4u;
	inline constexpr uint32_t FRAME_BINDING_TLAS = 5u;

	// Push bindings
	inline constexpr uint32_t PUSH_BINDING_READ_1 = 0u;
	inline constexpr uint32_t PUSH_BINDING_READ_2 = 1u;
	inline constexpr uint32_t PUSH_BINDING_READ_3 = 2u;
	inline constexpr uint32_t PUSH_BINDING_READ_4 = 3u;
	inline constexpr uint32_t PUSH_BINDING_READ_5 = 4u;
	inline constexpr uint32_t PUSH_BINDING_READ_6 = 5u;
	inline constexpr uint32_t PUSH_BINDING_READ_7 = 6u;
	inline constexpr uint32_t PUSH_BINDING_READ_8 = 7u;
	inline constexpr uint32_t PUSH_BINDING_READ_9 = 8u;
	inline constexpr uint32_t PUSH_BINDING_READ_10 = 9u;
	inline constexpr uint32_t PUSH_BINDING_WRITE_1 = 10u;
	inline constexpr uint32_t PUSH_BINDING_WRITE_2 = 11u;
	inline constexpr uint32_t PUSH_BINDING_WRITE_3 = 12u;
	inline constexpr uint32_t PUSH_BINDING_WRITE_4 = 13u;
	inline constexpr uint32_t PUSH_BINDING_WRITE_5 = 14u;

	// -------------------------
	// Indirect Dispatch Slots
	// -------------------------

	inline constexpr size_t DISPATCH_SLOT_STRIDE_BYTES = 16u; // uvec4

	// Draw-build pipeline — stream dispatch args
	inline constexpr uint32_t INDIRECT_DISPATCH_SLOT_STREAM_OPAQUE = 0u;
	inline constexpr uint32_t INDIRECT_DISPATCH_SLOT_STREAM_OPAQUE_MASKED = 1u;
	inline constexpr uint32_t INDIRECT_DISPATCH_SLOT_STREAM_TRANSPARENT = 2u;
	inline constexpr uint32_t INDIRECT_DISPATCH_SLOT_STREAM_FLASHLIGHT = 3u;
	inline constexpr uint32_t INDIRECT_DISPATCH_SLOT_STREAM_CSM0 = 4u;
	inline constexpr uint32_t INDIRECT_DISPATCH_SLOT_STREAM_CSM1 = 5u;
	inline constexpr uint32_t INDIRECT_DISPATCH_SLOT_STREAM_CSM2 = 6u;
	inline constexpr uint32_t INDIRECT_DISPATCH_SLOT_STREAM_CSM3 = 7u;
	inline constexpr uint32_t INDIRECT_DISPATCH_SLOT_STREAM_VOLUMETRIC = 8u;
	inline constexpr uint32_t INDIRECT_DISPATCH_SLOT_STREAM_VOL_MASKED = 9u;
	inline constexpr uint32_t INDIRECT_DISPATCH_SLOT_STREAM_CSM0_MASKED = 10u;
	inline constexpr uint32_t INDIRECT_DISPATCH_SLOT_STREAM_CSM1_MASKED = 11u;
	inline constexpr uint32_t INDIRECT_DISPATCH_SLOT_SCATTER = 12u;  // total-visible dispatch, must equal VIS_SLOT_COUNT

	// Other systems
	inline constexpr uint32_t INDIRECT_DISPATCH_SLOT_DEBUG_BUILD = 13u;
	inline constexpr uint32_t INDIRECT_DISPATCH_SLOT_LIGHTS = 14u;
	inline constexpr uint32_t INDIRECT_DISPATCH_SLOT_CLUSTERS = 15u;
	inline constexpr uint32_t INDIRECT_DISPATCH_SLOT_REFLECT_RAYS = 16u;
	inline constexpr uint32_t INDIRECT_DISPATCH_SLOT_SHADOW_RAYS = 17u;
	inline constexpr uint32_t INDIRECT_DISPATCH_SLOT_TRANSPARENCY_RAYS = 18u;
	inline constexpr uint32_t INDIRECT_DISPATCH_SLOT_REFLECT_SCREEN_RAYS = 19u;
	inline constexpr uint32_t INDIRECT_DISPATCH_SLOT_GI_RAYS = 20u;
	inline constexpr uint32_t INDIRECT_DISPATCH_SLOT_REFLECT_HITS = 21u;
	inline constexpr uint32_t INDIRECT_DISPATCH_SLOT_GI_HITS = 22u;

	inline constexpr uint32_t INDIRECT_DISPATCH_SLOT_COUNT = 23u;

	// Byte offsets — multiply slot by stride
	inline constexpr uint64_t DISPATCH_STREAM_OPAQUE_BYTES = INDIRECT_DISPATCH_SLOT_STREAM_OPAQUE * DISPATCH_SLOT_STRIDE_BYTES;
	inline constexpr uint64_t DISPATCH_STREAM_OPAQUE_MASKED_BYTES = INDIRECT_DISPATCH_SLOT_STREAM_OPAQUE_MASKED * DISPATCH_SLOT_STRIDE_BYTES;
	inline constexpr uint64_t DISPATCH_STREAM_TRANSPARENT_BYTES = INDIRECT_DISPATCH_SLOT_STREAM_TRANSPARENT * DISPATCH_SLOT_STRIDE_BYTES;
	inline constexpr uint64_t DISPATCH_STREAM_FLASHLIGHT_OFFSET_BYTES = INDIRECT_DISPATCH_SLOT_STREAM_FLASHLIGHT * DISPATCH_SLOT_STRIDE_BYTES;
	inline constexpr uint64_t DISPATCH_STREAM_CSM0_OFFSET_BYTES = INDIRECT_DISPATCH_SLOT_STREAM_CSM0 * DISPATCH_SLOT_STRIDE_BYTES;
	inline constexpr uint64_t DISPATCH_STREAM_CSM1_OFFSET_BYTES = INDIRECT_DISPATCH_SLOT_STREAM_CSM1 * DISPATCH_SLOT_STRIDE_BYTES;
	inline constexpr uint64_t DISPATCH_STREAM_CSM2_OFFSET_BYTES = INDIRECT_DISPATCH_SLOT_STREAM_CSM2 * DISPATCH_SLOT_STRIDE_BYTES;
	inline constexpr uint64_t DISPATCH_STREAM_CSM3_OFFSET_BYTES = INDIRECT_DISPATCH_SLOT_STREAM_CSM3 * DISPATCH_SLOT_STRIDE_BYTES;
	inline constexpr uint64_t DISPATCH_STREAM_VOLUMETRIC_OFFSET_BYTES = INDIRECT_DISPATCH_SLOT_STREAM_VOLUMETRIC * DISPATCH_SLOT_STRIDE_BYTES;
	inline constexpr uint64_t DISPATCH_STREAM_VOL_MASKED_OFFSET_BYTES = INDIRECT_DISPATCH_SLOT_STREAM_VOL_MASKED * DISPATCH_SLOT_STRIDE_BYTES;
	inline constexpr uint64_t DISPATCH_STREAM_CSM0_MASKED_OFFSET_BYTES = INDIRECT_DISPATCH_SLOT_STREAM_CSM0_MASKED * DISPATCH_SLOT_STRIDE_BYTES;
	inline constexpr uint64_t DISPATCH_STREAM_CSM1_MASKED_OFFSET_BYTES = INDIRECT_DISPATCH_SLOT_STREAM_CSM1_MASKED * DISPATCH_SLOT_STRIDE_BYTES;
	inline constexpr uint64_t DISPATCH_SCATTER_OFFSET_BYTES = INDIRECT_DISPATCH_SLOT_SCATTER * DISPATCH_SLOT_STRIDE_BYTES;
	inline constexpr uint64_t DISPATCH_DEBUG_BUILD_OFFSET_BYTES = INDIRECT_DISPATCH_SLOT_DEBUG_BUILD * DISPATCH_SLOT_STRIDE_BYTES;
	inline constexpr uint64_t DISPATCH_LIGHTS_OFFSET_BYTES = INDIRECT_DISPATCH_SLOT_LIGHTS * DISPATCH_SLOT_STRIDE_BYTES;
	inline constexpr uint64_t DISPATCH_CLUSTERS_OFFSET_BYTES = INDIRECT_DISPATCH_SLOT_CLUSTERS * DISPATCH_SLOT_STRIDE_BYTES;
	inline constexpr uint64_t DISPATCH_REFLECT_RAYS_OFFSET_BYTES = INDIRECT_DISPATCH_SLOT_REFLECT_RAYS * DISPATCH_SLOT_STRIDE_BYTES;
	inline constexpr uint64_t DISPATCH_SHADOW_RAYS_OFFSET_BYTES = INDIRECT_DISPATCH_SLOT_SHADOW_RAYS * DISPATCH_SLOT_STRIDE_BYTES;
	inline constexpr uint64_t DISPATCH_TRANSPARENCY_RAYS_OFFSET_BYTES = INDIRECT_DISPATCH_SLOT_TRANSPARENCY_RAYS * DISPATCH_SLOT_STRIDE_BYTES;
	inline constexpr uint64_t DISPATCH_REFLECT_SCREEN_RAYS_OFFSET_BYTES = INDIRECT_DISPATCH_SLOT_REFLECT_SCREEN_RAYS * DISPATCH_SLOT_STRIDE_BYTES;
	inline constexpr uint64_t DISPATCH_GI_RAYS_OFFSET_BYTES = INDIRECT_DISPATCH_SLOT_GI_RAYS * DISPATCH_SLOT_STRIDE_BYTES;
	inline constexpr uint64_t DISPATCH_REFLECT_HITS_OFFSET_BYTES = INDIRECT_DISPATCH_SLOT_REFLECT_HITS * DISPATCH_SLOT_STRIDE_BYTES;
	inline constexpr uint64_t DISPATCH_GI_HITS_OFFSET_BYTES = INDIRECT_DISPATCH_SLOT_GI_HITS * DISPATCH_SLOT_STRIDE_BYTES;

	// --------------
	// RT Ray slots
	// --------------
	inline constexpr uint32_t RT_RAY_SLOT_REFLECT = 0u;
	inline constexpr uint32_t RT_RAY_SLOT_SHADOW = 1u;
	inline constexpr uint32_t RT_RAY_SLOT_TRANSPARENCY = 2u;
	inline constexpr uint32_t RT_RAY_SLOT_REFLECT_SCREEN = 3u;
	inline constexpr uint32_t RT_RAY_SLOT_GI = 4u;
	inline constexpr uint32_t RT_RAY_SLOT_COUNT = 5u;

	// ----------------------------------
	// RT deferred hit binning (RTHitQueue)
	// ----------------------------------

	// Power of two; material IDs at or above it fold into shared bins
	inline constexpr uint32_t RT_HIT_BIN_COUNT = 4096u;
	static_assert((RT_HIT_BIN_COUNT& (RT_HIT_BIN_COUNT - 1u)) == 0u);
	static_assert(RT_HIT_BIN_COUNT % 1024u == 0u, "rt_hit_bin_scan.comp runs 1024 threads");

	// -------------------------
	// Visibility Stream Slots
	// -------------------------

	// Used during instance cull to fill indirect dispatch
	inline constexpr uint32_t VIS_SLOT_OPAQUE = 0u;
	inline constexpr uint32_t VIS_SLOT_OPAQUE_MASKED = 1u;
	inline constexpr uint32_t VIS_SLOT_TRANSPARENT = 2u;
	inline constexpr uint32_t VIS_SLOT_FLASHLIGHT = 3u;
	inline constexpr uint32_t VIS_SLOT_CSM0 = 4u;
	inline constexpr uint32_t VIS_SLOT_CSM1 = 5u;
	inline constexpr uint32_t VIS_SLOT_CSM2 = 6u;
	inline constexpr uint32_t VIS_SLOT_CSM3 = 7u;
	inline constexpr uint32_t VIS_SLOT_VOLUMETRIC = 8u;
	inline constexpr uint32_t VIS_SLOT_VOLUMETRIC_MASKED = 9u;
	inline constexpr uint32_t VIS_SLOT_CSM0_MASKED = 10u;
	inline constexpr uint32_t VIS_SLOT_CSM1_MASKED = 11u;
	inline constexpr uint32_t VIS_SLOT_COUNT = 12u;

	// alpha-tested casters get their own stream in the first cascades only
	inline constexpr uint32_t MASKED_CSM_CASCADE_COUNT = 2u;

	static_assert(INDIRECT_DISPATCH_SLOT_SCATTER == VIS_SLOT_COUNT);
	static_assert(INDIRECT_DISPATCH_SLOT_STREAM_VOL_MASKED == VIS_SLOT_VOLUMETRIC_MASKED);
	static_assert(INDIRECT_DISPATCH_SLOT_STREAM_CSM0_MASKED == VIS_SLOT_CSM0_MASKED);
	static_assert(INDIRECT_DISPATCH_SLOT_STREAM_CSM1_MASKED == VIS_SLOT_CSM1_MASKED);
	static_assert(VIS_SLOT_CSM0_MASKED + MASKED_CSM_CASCADE_COUNT == VIS_SLOT_COUNT);

	// Used to build draws
	inline constexpr uint32_t VIS_PRIMARY_OPAQUE = 1u << 0;
	inline constexpr uint32_t VIS_PRIMARY_OPAQUE_MASKED = 1u << 1;
	inline constexpr uint32_t VIS_PRIMARY_TRANSPARENT = 1u << 2;
	inline constexpr uint32_t VIS_FLASHLIGHT = 1u << 3;
	inline constexpr uint32_t VIS_CSM0 = 1u << 4;
	inline constexpr uint32_t VIS_CSM1 = 1u << 5;
	inline constexpr uint32_t VIS_CSM2 = 1u << 6;
	inline constexpr uint32_t VIS_CSM3 = 1u << 7;
	inline constexpr uint32_t VIS_VOLUMETRIC = 1u << 8;
	inline constexpr uint32_t VIS_VOLUMETRIC_MASKED = 1u << 9;
	inline constexpr uint32_t VIS_CSM0_MASKED = 1u << 10;
	inline constexpr uint32_t VIS_CSM1_MASKED = 1u << 11;

	// -------------------------
	// Draw Region Offsets
	// -------------------------
	inline constexpr uint32_t INDIRECT_CMD_SIZE = 20u; // VkDrawIndexedIndirectCommand

	inline constexpr uint32_t MAX_DRAWS_OPAQUE = 32768u;
	inline constexpr uint32_t MAX_DRAWS_OPAQUE_MASKED = 12288u;
	inline constexpr uint32_t MAX_DRAWS_TRANSPARENT = 3072u;
	inline constexpr uint32_t MAX_DRAWS_FLASHLIGHT = 1024u;
	inline constexpr uint32_t MAX_DRAWS_CSM0 = 8192u;
	inline constexpr uint32_t MAX_DRAWS_CSM1 = 2048u;
	inline constexpr uint32_t MAX_DRAWS_CSM2 = 2048u;
	inline constexpr uint32_t MAX_DRAWS_CSM3 = 2048u;
	inline constexpr uint32_t MAX_DRAWS_VOLUMETRIC = 8192u;
	inline constexpr uint32_t MAX_DRAWS_VOL_MASKED = 4096u;
	inline constexpr uint32_t MAX_DRAWS_CSM0_MASKED = 4096u;
	inline constexpr uint32_t MAX_DRAWS_CSM1_MASKED = 2048u;

	// --------------------
	// Task Dispatch Slots
	// --------------------
	inline constexpr uint32_t TASK_GROUP_SIZE = 32u;

	// sizeof(TaskDispatch) in draws.glsl: 3 group counts + 5 uints. Indirect stride, never TASK_GROUP_SIZE.
	inline constexpr uint32_t TASK_DISPATCH_STRIDE_BYTES = 8u * sizeof(uint32_t);

	inline constexpr uint32_t MAX_TASK_DISPATCHES_OPAQUE = MAX_DRAWS_OPAQUE;
	inline constexpr uint32_t MAX_TASK_DISPATCHES_OPAQUE_MASKED = MAX_DRAWS_OPAQUE_MASKED;
	inline constexpr uint32_t MAX_TASK_DISPATCHES_TRANSPARENT = MAX_DRAWS_TRANSPARENT;
	inline constexpr uint32_t MAX_TASK_DISPATCHES_FLASHLIGHT = MAX_DRAWS_FLASHLIGHT;
	inline constexpr uint32_t MAX_TASK_DISPATCHES_CSM0 = MAX_DRAWS_CSM0;
	inline constexpr uint32_t MAX_TASK_DISPATCHES_CSM1 = MAX_DRAWS_CSM1;
	inline constexpr uint32_t MAX_TASK_DISPATCHES_CSM2 = MAX_DRAWS_CSM2;
	inline constexpr uint32_t MAX_TASK_DISPATCHES_CSM3 = MAX_DRAWS_CSM3;
	inline constexpr uint32_t MAX_TASK_DISPATCHES_VOLUMETRIC = MAX_DRAWS_VOLUMETRIC;
	inline constexpr uint32_t MAX_TASK_DISPATCHES_VOL_MASKED = MAX_DRAWS_VOL_MASKED;
	inline constexpr uint32_t MAX_TASK_DISPATCHES_CSM0_MASKED = MAX_DRAWS_CSM0_MASKED;
	inline constexpr uint32_t MAX_TASK_DISPATCHES_CSM1_MASKED = MAX_DRAWS_CSM1_MASKED;

	inline constexpr uint32_t TASK_OFFSET_OPAQUE = 0u;
	inline constexpr uint32_t TASK_OFFSET_OPAQUE_MASKED = TASK_OFFSET_OPAQUE + MAX_TASK_DISPATCHES_OPAQUE;
	inline constexpr uint32_t TASK_OFFSET_TRANSPARENT = TASK_OFFSET_OPAQUE_MASKED + MAX_TASK_DISPATCHES_OPAQUE_MASKED;
	inline constexpr uint32_t TASK_OFFSET_FLASHLIGHT = TASK_OFFSET_TRANSPARENT + MAX_TASK_DISPATCHES_TRANSPARENT;
	inline constexpr uint32_t TASK_OFFSET_CSM0 = TASK_OFFSET_FLASHLIGHT + MAX_TASK_DISPATCHES_FLASHLIGHT;
	inline constexpr uint32_t TASK_OFFSET_CSM1 = TASK_OFFSET_CSM0 + MAX_TASK_DISPATCHES_CSM0;
	inline constexpr uint32_t TASK_OFFSET_CSM2 = TASK_OFFSET_CSM1 + MAX_TASK_DISPATCHES_CSM1;
	inline constexpr uint32_t TASK_OFFSET_CSM3 = TASK_OFFSET_CSM2 + MAX_TASK_DISPATCHES_CSM2;
	inline constexpr uint32_t TASK_OFFSET_VOLUMETRIC = TASK_OFFSET_CSM3 + MAX_TASK_DISPATCHES_CSM3;
	inline constexpr uint32_t TASK_OFFSET_VOL_MASKED = TASK_OFFSET_VOLUMETRIC + MAX_TASK_DISPATCHES_VOLUMETRIC;
	inline constexpr uint32_t TASK_OFFSET_CSM0_MASKED = TASK_OFFSET_VOL_MASKED + MAX_TASK_DISPATCHES_VOL_MASKED;
	inline constexpr uint32_t TASK_OFFSET_CSM1_MASKED = TASK_OFFSET_CSM0_MASKED + MAX_TASK_DISPATCHES_CSM0_MASKED;
	inline constexpr uint32_t TASK_OFFSET_TOTAL = TASK_OFFSET_CSM1_MASKED + MAX_TASK_DISPATCHES_CSM1_MASKED;

	inline constexpr uint32_t TASK_BYTE_OFFSET_BY_SLOT[VIS_SLOT_COUNT] = {
		TASK_OFFSET_OPAQUE * TASK_DISPATCH_STRIDE_BYTES,
		TASK_OFFSET_OPAQUE_MASKED * TASK_DISPATCH_STRIDE_BYTES,
		TASK_OFFSET_TRANSPARENT * TASK_DISPATCH_STRIDE_BYTES,
		TASK_OFFSET_FLASHLIGHT * TASK_DISPATCH_STRIDE_BYTES,
		TASK_OFFSET_CSM0 * TASK_DISPATCH_STRIDE_BYTES,
		TASK_OFFSET_CSM1 * TASK_DISPATCH_STRIDE_BYTES,
		TASK_OFFSET_CSM2 * TASK_DISPATCH_STRIDE_BYTES,
		TASK_OFFSET_CSM3 * TASK_DISPATCH_STRIDE_BYTES,
		TASK_OFFSET_VOLUMETRIC * TASK_DISPATCH_STRIDE_BYTES,
		TASK_OFFSET_VOL_MASKED * TASK_DISPATCH_STRIDE_BYTES,
		TASK_OFFSET_CSM0_MASKED * TASK_DISPATCH_STRIDE_BYTES,
		TASK_OFFSET_CSM1_MASKED * TASK_DISPATCH_STRIDE_BYTES
	};

	inline constexpr uint32_t MAX_TASK_DISPATCHES_BY_SLOT[VIS_SLOT_COUNT] = {
		MAX_TASK_DISPATCHES_OPAQUE,
		MAX_TASK_DISPATCHES_OPAQUE_MASKED,
		MAX_TASK_DISPATCHES_TRANSPARENT,
		MAX_TASK_DISPATCHES_FLASHLIGHT,
		MAX_TASK_DISPATCHES_CSM0,
		MAX_TASK_DISPATCHES_CSM1,
		MAX_TASK_DISPATCHES_CSM2,
		MAX_TASK_DISPATCHES_CSM3,
		MAX_TASK_DISPATCHES_VOLUMETRIC,
		MAX_TASK_DISPATCHES_VOL_MASKED,
		MAX_TASK_DISPATCHES_CSM0_MASKED,
		MAX_TASK_DISPATCHES_CSM1_MASKED,
	};

	// -------------------
	// Renderer constants
	// -------------------
	inline constexpr uint32_t MAX_FRAME_INSTANCES_TOTAL = 1000000;
	inline constexpr uint32_t MAX_FRAME_DRAW_COMMANDS_TOTAL = TASK_OFFSET_TOTAL;
	inline constexpr uint32_t MAX_FRAMES_IN_FLIGHT = 3u;
	//inline constexpr uint32_t MAX_LIGHTS                    = 16384u;
	inline constexpr uint32_t MAX_LIGHTS = 2048u;
	//inline constexpr uint32_t MAX_VISIBLE_LIGHTS            = 2048u;
	inline constexpr uint32_t MAX_PUSH_CONSTANT_SIZE = 256u;
	inline constexpr uint32_t MAX_INSTANCES_PER_STREAM = 262144u;
	inline constexpr uint32_t MAX_DRAW_BINS = 65536u;
	inline constexpr uint32_t BIN_TABLE_SIZE = MAX_DRAW_BINS * 2;
	inline constexpr uint32_t INVALID_U32 = 0xFFFFFFFFu;
	inline constexpr uint32_t MAX_GRAPHICS_PRIMARIES = 3u;
	inline constexpr uint32_t MAX_MESHLET_VISIBILITY_BITS = 33554432u;
	inline constexpr uint32_t TAA_SAMPLE_COUNT = 8u;

	inline constexpr uint32_t TRANSFORM_DYNAMIC_BIT = 1u << 31;
	inline constexpr uint32_t TRANSFORM_INDEX_MASK = ~TRANSFORM_DYNAMIC_BIT;
	inline constexpr uint32_t MAX_STATIC_TRANSFORMS = MAX_FRAME_INSTANCES_TOTAL;
	inline constexpr uint32_t MAX_DYNAMIC_TRANSFORMS = 32768u;

	inline constexpr uint32_t MAX_RT_INSTANCES = 32000u;
	inline constexpr uint32_t BUDGET_ALL_COPIES = INVALID_U32;

	inline constexpr uint32_t DEBUG_VERTS_PER_OBB = 24u;
	inline constexpr uint32_t DEBUG_VERTS_PER_SPHERE = 72u;     // 3 rings x 12 segments x 2
	inline constexpr uint32_t DEBUG_MAX_ITEMS = 65536u;  // max debug items per frame
	inline constexpr uint32_t DEBUG_MAX_VERTS = DEBUG_MAX_ITEMS * DEBUG_VERTS_PER_OBB;

	inline constexpr uint32_t MAX_FLT_UINT = 0x7F7FFFFFu;

	// Static lights in global list
	inline constexpr uint32_t LIGHT_LIST_STATIC_COUNT = 1u;
	//inline constexpr uint32_t LIGHT_LIST_SLOT_DIRECTIONAL = 0u;
	inline constexpr uint32_t LIGHT_LIST_SLOT_FLASHLIGHT = 0u;

	inline constexpr uint32_t LIGHT_FLAG_DIRECTIONAL = 1u << 0;
	inline constexpr uint32_t LIGHT_FLAG_POINT = 1u << 1;
	inline constexpr uint32_t LIGHT_FLAG_SPOT = 1u << 2;
	inline constexpr uint32_t LIGHT_FLAG_CASTS_SPOT_SHADOW = 1u << 3;
	inline constexpr uint32_t LIGHT_FLAG_FLASHLIGHT = 1u << 4;
	inline constexpr uint32_t LIGHT_FLAG_FLASHLIGHT_OFF = 1u << 5;
	inline constexpr uint32_t LIGHT_FLAG_MASK_ONLY = 1u << 6;

	inline constexpr uint32_t CLUSTERS_TILE_SLICE_X = 64u;
	inline constexpr uint32_t CLUSTERS_TILE_SLICE_Y = 64u;
	inline constexpr uint32_t CLUSTERS_TILE_SLICE_Z = 24u;
	//inline constexpr size_t MAX_VISIBLE_LIGHT_ID_GPU_BYTES = MAX_LIGHTS * sizeof(uint32_t);
	inline constexpr uint32_t MAX_LIGHTS_PER_CLUSTER = 256u;
	inline constexpr uint32_t MAX_VISIBLE_LIGHTS = MAX_LIGHTS - LIGHT_LIST_STATIC_COUNT;

	inline constexpr uint32_t FROXEL_GRID_X = 160u;
	inline constexpr uint32_t FROXEL_GRID_Y = 90u;
	inline constexpr uint32_t FROXEL_GRID_Z = 64u;

	inline constexpr uint32_t ATMOSPHERE_TRANSMITTANCE_X = 512u;
	inline constexpr uint32_t ATMOSPHERE_TRANSMITTANCE_Y = 512u;

	inline constexpr uint32_t ATMOSPHERE_SKY_VIEW_X = 256u;
	inline constexpr uint32_t ATMOSPHERE_SKY_VIEW_Y = 128u;

	inline constexpr int MOON_ALBEDO_WIDTH = 1024;
	inline constexpr int MOON_ALBEDO_HEIGHT = 512;

	// Fixed allocation. Changing origin or spacing never changes the probe count.
	inline constexpr uint32_t WORLD_PROBE_CASCADE_COUNT = 5u;
	inline constexpr uint32_t WORLD_PROBE_GRID_X = 16u;
	inline constexpr uint32_t WORLD_PROBE_GRID_Y = 8u;
	inline constexpr uint32_t WORLD_PROBE_GRID_Z = 16u;
	inline constexpr uint32_t WORLD_PROBES_PER_CASCADE = 2048u;
	inline constexpr uint32_t WORLD_PROBE_COUNT = 10240u;
	inline constexpr uint32_t WORLD_PROBE_RAYS_FULL = 64u;
	inline constexpr uint32_t WORLD_PROBE_RAYS_QUARTER = 16u;
	inline constexpr uint32_t WORLD_PROBE_VISIBILITY_SIZE = 8u;
	inline constexpr uint32_t WORLD_PROBE_VISIBILITY_TILE_SIZE = 10u;
	inline constexpr uint32_t WORLD_PROBE_RESOLVE_DIVISOR = 2u;

	// For target hardware 16x is practically free
	inline constexpr float MAX_ANISOTROPY_LEVEL = 16.0f;

	// FPS targets
	inline constexpr float TARGET_FPS_60 = 60.0f;
	inline constexpr float TARGET_FPS_90 = 90.0f;
	inline constexpr float TARGET_FPS_100 = 100.0f;
	inline constexpr float TARGET_FPS_120 = 120.0f;
	inline constexpr float TARGET_FPS_144 = 144.0f;
	inline constexpr float TARGET_FPS_165 = 165.0f;
	inline constexpr float TARGET_FPS_180 = 180.0f;
	inline constexpr float TARGET_FPS_200 = 200.0f;
	inline constexpr float TARGET_FPS_240 = 240.0f;
	inline constexpr float TARGET_FPS_300 = 300.0f;
	inline constexpr float TARGET_FPS_360 = 360.0f;
	inline constexpr float TARGET_FPS_480 = 480.0f;

	// Resource Limits
	inline constexpr uint32_t MAX_MIP_LEVELS = 12u;
	inline constexpr uint32_t MAX_SHADOW_CASCADES = 4u;
	inline constexpr uint32_t VOL_CASCADE_COUNT = 1u;
	inline constexpr uint32_t HI_Z_MIP_COUNT = 11u;
	inline constexpr uint32_t REFRACTION_MIP_COUNT = 7u;
	inline constexpr uint32_t HI_Z_MIN_MIP_COUNT = 5u;

	inline constexpr uint32_t RADIANCE_MIP_COUNT = 4u;

	inline constexpr uint32_t MAX_ENVIRONMENT_SETS = 2u;
	inline constexpr uint32_t SPECULAR_PREFILTERED_MIP_LEVELS = 6;
	inline constexpr uint32_t PREFILTER_SAMPLE_COUNT = 2048;
	inline constexpr uint32_t BRDF_EXTENT = 128;

	// Unused currently.
	inline constexpr uint32_t SKYBOX_EXTENT = 512;
	inline constexpr uint32_t SPECULAR_EXTENT = 256;

	inline constexpr uint32_t MAX_SHADOW_INVALID_VOLUMES = 64u;
	inline constexpr size_t SHADOW_INVALID_VOLUME_HEADER_BYTES = 16u;
	inline constexpr size_t SHADOW_INVALID_VOLUME_BYTES =
		SHADOW_INVALID_VOLUME_HEADER_BYTES + MAX_SHADOW_INVALID_VOLUMES * 24u;

	// Radiance hash (GPU Zen 4 ch. 8). Capacity is 1:1 with bindings.glsl RADIANCE_HASH_CAPACITY.
	inline constexpr uint32_t RADIANCE_HASH_CAPACITY = 1u << 18u;
	inline constexpr uint32_t RADIANCE_HASH_VALUE_STRIDE = 8u; // count, rgb, sh1 xyz, unused
	inline constexpr size_t   RADIANCE_HASH_KEY_BYTES = size_t(RADIANCE_HASH_CAPACITY) * sizeof(uint32_t);
	inline constexpr size_t   RADIANCE_HASH_VALUE_BYTES = size_t(RADIANCE_HASH_CAPACITY) * RADIANCE_HASH_VALUE_STRIDE * sizeof(uint32_t);
	inline constexpr uint32_t RADIANCE_HASH_EMPTY_KEY = 0xFFFFFFFFu;
	static_assert((RADIANCE_HASH_CAPACITY& (RADIANCE_HASH_CAPACITY - 1u)) == 0u);

	// RT light list (RT_Light_Build). 1:1 with rt_lights.glsl.
	inline constexpr uint32_t MAX_RT_TRIANGLE_LIGHTS = 8192u;
	inline constexpr uint32_t MAX_RT_LIGHTS = MAX_LIGHTS + MAX_RT_TRIANGLE_LIGHTS;
	inline constexpr uint32_t RT_EMISSIVE_MAX_TASKS = 4096u;
	inline constexpr uint32_t RT_EMISSIVE_HISTOGRAM_BINS = 64u;
	inline constexpr uint32_t REGIR_MAX_CASCADES = 5u;
	inline constexpr uint32_t REGIR_MAX_CELLS = WORLD_PROBE_COUNT;
	inline constexpr uint32_t REGIR_MAX_SLOTS = 32u;
	inline constexpr uint32_t REGIR_MAX_REGIONS = 160u;       // 5 cascades x (4 x 2 x 4) bricks of 4^3 cells
	inline constexpr uint32_t REGIR_REGION_CAPACITY = 2048u;  // lights per region candidate list
	inline constexpr uint32_t RT_LIGHT_KEY_TABLE_SIZE = 32768u; // light key -> list index, power of two
	inline constexpr size_t   REGIR_LAYOUT_BYTES = REGIR_MAX_CASCADES * 16u + 16u;
	static_assert((RT_LIGHT_KEY_TABLE_SIZE& (RT_LIGHT_KEY_TABLE_SIZE - 1u)) == 0u);
	static_assert(RT_LIGHT_KEY_TABLE_SIZE >= 3u * (MAX_LIGHTS + MAX_RT_TRIANGLE_LIGHTS));
	inline constexpr uint32_t RT_INSTANCE_STATE_WORDS = MAX_FRAME_INSTANCES_TOTAL / 16u; // 2 bits per instance
	static_assert(MAX_FRAME_INSTANCES_TOTAL % 16u == 0u && RT_INSTANCE_STATE_WORDS == 62500u,
		"rt_lights.glsl RT_INSTANCE_STATE_WORDS");

	inline constexpr size_t RT_LIGHT_HEADER_BYTES = 6u * 16u + REGIR_MAX_CASCADES * 16u;
	inline constexpr size_t RT_LIGHT_RECORD_BYTES = 80u;
	inline constexpr size_t RT_LIGHT_BUFFER_BYTES =
		RT_LIGHT_HEADER_BYTES
		+ size_t(RT_EMISSIVE_HISTOGRAM_BINS) * sizeof(uint32_t)
		+ size_t(RT_INSTANCE_STATE_WORDS) * sizeof(uint32_t)
		+ size_t(RT_LIGHT_KEY_TABLE_SIZE) * 16u
		+ 2u * REGIR_LAYOUT_BYTES
		+ size_t(RT_EMISSIVE_MAX_TASKS) * 16u
		+ size_t(MAX_RT_LIGHTS) * RT_LIGHT_RECORD_BYTES
		+ size_t(MAX_RT_LIGHTS) * sizeof(float)
		+ 2u * size_t(REGIR_MAX_CELLS) * REGIR_MAX_SLOTS * 16u
		+ size_t(REGIR_MAX_REGIONS) * sizeof(uint32_t)
		+ size_t(REGIR_MAX_REGIONS) * REGIR_REGION_CAPACITY * (sizeof(uint32_t) + sizeof(float));

	// Bytes rt_light_build clears each frame: header, emissive histogram, per-instance emissive state,
	// light key table. The grid layouts right after it must survive into the next frame.
	inline constexpr size_t RT_LIGHT_CLEAR_BYTES =
		RT_LIGHT_HEADER_BYTES
		+ size_t(RT_EMISSIVE_HISTOGRAM_BINS) * sizeof(uint32_t)
		+ size_t(RT_INSTANCE_STATE_WORDS) * sizeof(uint32_t)
		+ size_t(RT_LIGHT_KEY_TABLE_SIZE) * 16u;

	// Offsets checked against the SPIR-V of rt_lights.glsl RTLightBuffer (scalar layout).
	static_assert(RT_LIGHT_CLEAR_BYTES == 774720u, "rt_lights.glsl: gridLayouts must start right after the cleared range");
	static_assert(RT_LIGHT_BUFFER_BYTES == 14808448u, "rt_lights.glsl RTLightBuffer size");

	static_assert(MAX_LIGHTS == 2048u, "rt_lights.glsl MAX_RT_ANALYTIC_LIGHTS");
	static_assert(MAX_RT_LIGHTS % 1024u == 0u, "rt_light_cdf.comp runs 1024 threads");
	static_assert(REGIR_MAX_REGIONS ==
		WORLD_PROBE_CASCADE_COUNT * ((WORLD_PROBE_GRID_X + 3u) / 4u) * ((WORLD_PROBE_GRID_Y + 3u) / 4u) * ((WORLD_PROBE_GRID_Z + 3u) / 4u),
		"rt_lights.glsl REGIR_MAX_REGIONS: one region per 4^3 cell brick of every cascade");
	static_assert(RT_EMISSIVE_MAX_TASKS % 1024u == 0u, "rt_emissive_budget.comp runs 1024 threads");

	inline constexpr uint32_t SHADOW_RECEIVER_MASK_MAX_CASCADES = 4u;
	inline constexpr uint32_t SHADOW_RECEIVER_MASK_HEADER_WORDS = 4u;
	inline constexpr uint32_t SHADOW_RECEIVER_MASK_CASCADE_WORDS = 128u * 128u + 21845u;
	inline constexpr size_t   SHADOW_RECEIVER_MASK_BYTES =
		(SHADOW_RECEIVER_MASK_HEADER_WORDS
			+ SHADOW_RECEIVER_MASK_MAX_CASCADES * SHADOW_RECEIVER_MASK_CASCADE_WORDS) * sizeof(uint32_t);

	// Receiver marking reads the first Hi-Z mip at or below this width
	inline constexpr uint32_t SHADOW_RECEIVER_MASK_MAX_HIZ_WIDTH = 320u;
	static_assert(MAX_SHADOW_CASCADES <= SHADOW_RECEIVER_MASK_MAX_CASCADES);

	inline constexpr uint32_t GI_SHADOW_MAP_RES = 1024u;
	inline constexpr uint32_t GI_SHADOW_TILE_RES = 256u;
	inline constexpr uint32_t GI_SHADOW_TILES_PER_AXIS = GI_SHADOW_MAP_RES / GI_SHADOW_TILE_RES;
	inline constexpr uint32_t GI_SHADOW_TILE_COUNT = GI_SHADOW_TILES_PER_AXIS * GI_SHADOW_TILES_PER_AXIS;
	inline constexpr uint32_t GI_SHADOW_MAX_TILES_PER_DISPATCH = 4u;
	inline constexpr float    GI_SHADOW_WORLD_EXTENT = 128.0f;
	static_assert(GI_SHADOW_TILE_COUNT == 16u);

	// Image array sizes
	inline constexpr uint32_t MAX_SAMPLER_CUBE_IMAGES = 100u;
	inline constexpr uint32_t MAX_COMBINED_SAMPLERS_IMAGES = 10000u;

	inline constexpr uint32_t CSM_QUALITY_HIGH = 4096u;
	inline constexpr uint32_t CSM_QUALITY_MEDIUM = 3072u;
	inline constexpr uint32_t CSM_QUALITY_LOW = 2048u;

	inline constexpr uint32_t FLASHLIGHT_SHADOW_QUALITY = 1024u;

	inline constexpr uint32_t FLASHLIGHT_SHADOW_MAP_X = FLASHLIGHT_SHADOW_QUALITY;
	inline constexpr uint32_t FLASHLIGHT_SHADOW_MAP_Y = FLASHLIGHT_SHADOW_QUALITY;

	// The volumetric shadow map pass doesn't scale with resolution,
	// vertex throughput and alpha tested fragment shader are true cost.
	// 2048 provides highest quality god ray beams and d16 format minimizes some memory cost.
	// Single projection, so every texel is the same world size across the whole
	// fog volume. Alpha tested foliage is what drives this: each froxel records a
	// coverage fraction, and sub-texel gaps between leaves don't blur, they vanish.
	// Dropping resolution biases froxels toward shadowed and beams read as flat fog.
	inline constexpr uint32_t VOL_SHADOW_MAP_X = 2048u;
	inline constexpr uint32_t VOL_SHADOW_MAP_Y = 2048u;

	inline constexpr uint32_t VOL_SHADOW_HZB_MIP_COUNT = 11u;

	enum class SunShadowFilter : uint32_t
	{
		PCF,
		PCSS,
		RT,
	};

	inline constexpr bool IsRTSunShadowFilter(uint32_t filter)
	{
		return filter == static_cast<uint32_t>(SunShadowFilter::RT);
	}

	inline constexpr uint32_t RT_SHADOW_MAX_PENUMBRA_RAYS = 16u;

	enum class ShadowQuality
	{
		Low,
		Medium,
		High,
	};

	inline uint32_t EvaluateShadowQuality(ShadowQuality quality)
	{
		switch (quality)
		{
		case ShadowQuality::Low:    return CSM_QUALITY_LOW;
		case ShadowQuality::Medium: return CSM_QUALITY_MEDIUM;
		case ShadowQuality::High:   return CSM_QUALITY_HIGH;
		}
	}

	enum class Renderer_Pass
	{
		TlasBuild,
		RTLightBuild,
		OpacityMicromapBuild,
		AtmosphereLUTUpdate,
		AtmosphereSkyView,
		AtmosphereLighting,
		GIShadowTrace,
		WorldProbesUpdate,
		ShadowBounds,
		InstanceCull,
		DrawBuild,
		Prepass,
		HiZGeneration,
		PrepassLate,
		HiZGenerationLate,
		ShadowReceiverMask,
		VelocityResolve,
		MaterialResolve,
		ClusteredLights,
		WorldProbesCache,
		DirectionalCSMAtlas,
		FlashlightShadow,
		VolumetricShadowMap,
		VolumetricShadowHZB,
		VolumetricShadowMapMasked,
		AtmosphereSky,
		ScreenSpaceContactShadows,
		NRDPrepare,
		RTShadows,
		RTReflections,
		RTGITrace,
		RTGISpatial,
		RTGIHashGather,
		NRDDenoise,
		OpaqueLighting,
		RefractionCapture,
		TransparentForward,
		VolumetricFog,
		HDRSceneComposite,
		WorldProbesDebug,
		DebugDrawBuild,
		DebugLineDraw,
		TAA,
		LuminanceExposure,
		Bloom,
		LensFlare,
		FinalComposite,
		ChromaticAberration,
		CAS,

		Count
	};

	struct PassTimestampRange
	{
		uint32_t beginQuery = UINT32_MAX;
		uint32_t endQuery = UINT32_MAX;
	};

	inline constexpr size_t PASS_COUNT = static_cast<size_t>(Renderer_Pass::Count);

	enum class Renderer_Pipeline
	{
		TransparentForward,

		HDRSceneComposite,

		VelocityResolve,
		WireframeMesh,
		WireframeMaskedMesh,

		PrepassMesh,
		PrepassMaskedMesh,
		ShadowMesh,
		ShadowMeshMaskedD32,
		ShadowMeshMaskedD16,
		ShadowMeshOpaqueD16,

		VolumetricShadowHiZBuild,

		ShadowBounds,
		ShadowReceiverMark,
		ShadowReceiverTransparent,
		ShadowReceiverReduce,

		RTShadowBase,
		RTShadowTiles,
		RTShadowRefine,
		RefractionCapture,
		RefractionDownsample,
		InstanceCull,
		DrawArgs,
		DrawScatter,
		DrawEmit,
		DrawPlace,

		MaterialResolve,
		OpaqueLighting,

		ExposureReduce,
		ExposureFinalize,
		FinalComposite,

		DebugCount,
		DebugArgs,
		DebugBuild,
		LineDebug,

		//HDRToCubemap,
		//SpecularPrefilter,
		//SHIrradiance,
		BRDFLUT,

		GIShadowTrace,
		RTGIRayGen,
		RTGIRayTrace,
		RTGIRayShade,
		RTGIRayTraceInline,
		RTGITemporal,
		RTGISpatial,
		RTGIHashGather,

		WorldProbesPrepare,
		WorldProbesRelight,
		WorldProbesSkyTrace,
		WorldProbesRelocate,
		WorldProbesSkyMean,

		WorldProbesDebug,

		WorldProbesCacheResolve,
		WorldProbesCacheFallback,

		AtmosphereTransmittance,
		AtmosphereSkyView,
		AtmosphereSky,
		AtmosphereLighting,

		NRDPrepare,

		HiZGen,

		//HiZPrefilter,
		//VBGI,
		//GIAccumulate,
		//BilateralUpsample,
		//AODenoise,
		//GIDenoise,
		//AOAccumulate,

		FroxelInject,
		FroxelReproject,
		FroxelIntegrate,

		FlareBright,
		FlareGen,

		BloomDownsample,
		BloomUpsample,

		LightCull,

		TransparentClusterBounds,
		ClusterTileSliceRanges,
		IndirectArgsLight,
		ClusterCount,
		ClusterScanOffsets,
		ClusterScatterIDs,

		ShadingSignalReduce,
		TAADepthClear,
		TAADepthReconstruct,
		TAA,

		CAS,

		ScreenSpaceContactShadows,

		ChromaticAberration,

		GBufferDebug,

		TlasInstances,
		RTLightAnalytic,
		RTEmissiveInstances,
		RTEmissiveBudget,
		RTEmissiveTriangles,
		RTLightCdf,
		ReGIRRegions,
		ReGIRBuild,
		OpacityMicromapBake,

		RTRayArgs,
		RTHitBinScan,
		RTHitBinScatter,
		RTHitWaveAdvance,
		RTRaySortScatter,

		ReflectClassify,
		ReflectScreenTrace,
		RTReflectTrace,
		RTReflectShade,
		RTReflectTraceInline,

		Count
	};

	inline constexpr size_t PIPELINE_COUNT = static_cast<size_t>(Renderer_Pipeline::Count);

	enum class Renderer_RenderTarget
	{
		WorldProbeVisibility,
		WorldProbeLighting,
		WorldProbeSkyMean,
		WorldProbeSpatialCache,
		WorldProbeRadiance,
		GIShadowMap,
		RTGIRadianceSh1,
		RTGIDenoisedSh1,
		RestirGISampleA,
		RestirGISampleB,
		RestirGIRadianceA,
		RestirGIRadianceB,
		RestirGIAuxA,
		RestirGIAuxB,
		TransparentAccumulation,
		TransparentRevealage,
		TransparentVelocityAccum,
		HDRScene,
		Tonemap,
		DepthResolved,
		PrevDepthResolved,
		HiZ,
		Visibility,

		//LinearizedHiZ,
		//AORaw,
		//AOTemp,
		//AOHistoryA,
		//AOHistoryB,
		//AOReconstruction,
		//AoEdgeInfo,
		//BentAOUpsampled,
		//BentNormalAO,
		//BentNormalAOHalf,
		//GIHistoryA,
		//GIHistoryB,
		//IndirectSSGI,
		//GIDenoisePing,

		ColorHistoryA,
		ColorHistoryB,
		TAAFastHistoryA,
		TAAFastHistoryB,
		TAAReconstructedPrevDepth,
		FlareBright,
		LensFlareColor,
		BloomMipchain,
		Velocity,
		ViewNormals,
		PrevViewNormals,

		FroxelScatterExtA,
		FroxelScatterExtB,
		FroxelIntegrated,
		FroxelReactive,

		RTShadowTileMask,
		RTShadowPenumbra,
		RTShadowTranslucency,
		RTShadowDenoised,
		NRDShadowNormalRoughness,
		NRDShadowViewZ,

		RTGIRadiance,
		RTGIDenoised,
		RTGIHashSlot,

		DiffuseRadianceA,
		DiffuseRadianceB,

		ReflectRadiance,
		ReflectRoughness,
		ReflectionMotion,

		AtmosphereTransmittance,
		AtmosphereSkyView,
		AtmosphereHDR,
		AtmosphereLighting,

		NRDMotion,
		NRDNormalRoughness,
		NRDViewZ,
		RTReflectDenoised,

		// Deferred outputs
		GBufferAlbedoRough,
		GBufferNormalMaterial, // N, metal, matID

		// Used as chromatic aberration output
		PostNonAAComposite,

		// CAS
		SharpenedColor,

		ShadingSignalHalf,

		ShadingLowA, // 1/4 render extent
		ShadingLowB,

		SSContactShadows,
		DirectionalCSMAtlas,
		FlashlightShadowMap,
		VolumetricShadowMap,
		VolumetricShadowHZB,
		RefractionColor,
		Count
	};
	inline constexpr size_t RENDER_TARGET_COUNT = static_cast<size_t>(Renderer_RenderTarget::Count);

	struct RenderTargetIDs
	{
		uint32_t worldProbeVisibilityID = UINT32_MAX;
		uint32_t worldProbeLightingID = UINT32_MAX;
		uint32_t worldProbeSkyMeanID = UINT32_MAX;
		uint32_t transparentAccumulationID = UINT32_MAX;
		uint32_t transparentRevealageID = UINT32_MAX;
		uint32_t transparentVelocityAccumID = UINT32_MAX;
		uint32_t hdrSceneID = UINT32_MAX;
		uint32_t tonemapID = UINT32_MAX;
		uint32_t depthResolvedID = UINT32_MAX;
		uint32_t prevDepthResolvedID = UINT32_MAX;
		uint32_t hiZID = UINT32_MAX;
		uint32_t visibilityID = UINT32_MAX;

		//uint32_t linearizedHiZID = UINT32_MAX;
		//uint32_t aoRawID = UINT32_MAX;
		//uint32_t aoTempID = UINT32_MAX;
		//uint32_t aoHistoryAID = UINT32_MAX;
		//uint32_t aoHistoryBID = UINT32_MAX;
		//uint32_t aoReconstructionID = UINT32_MAX;
		//uint32_t aoEdgeInfoID = UINT32_MAX;
		//uint32_t bentAOUpsampledID = UINT32_MAX;
		//uint32_t bentNormalAOID = UINT32_MAX;
		//uint32_t bentNormalAOHalfID = UINT32_MAX;
		//uint32_t giHistoryAID = UINT32_MAX;
		//uint32_t giHistoryBID = UINT32_MAX;
		//uint32_t indirectSSGIID = UINT32_MAX;
		//uint32_t giDenoisePingID = UINT32_MAX;

		uint32_t colorHistoryAID = UINT32_MAX;
		uint32_t colorHistoryBID = UINT32_MAX;
		uint32_t taaFastHistoryAID = UINT32_MAX;
		uint32_t taaFastHistoryBID = UINT32_MAX;
		uint32_t flareBrightID = UINT32_MAX;
		uint32_t lensFlareColorID = UINT32_MAX;
		uint32_t bloomMipchainID = UINT32_MAX;
		uint32_t velocityID = UINT32_MAX;
		uint32_t viewNormalsID = UINT32_MAX;
		uint32_t prevViewNormalsID = UINT32_MAX;
		uint32_t rtShadowTranslucencyID = UINT32_MAX;
		uint32_t rtShadowPenumbraID = UINT32_MAX;
		uint32_t rtShadowDenoisedID = UINT32_MAX;
		uint32_t nrdShadowNormalRoughnessID = UINT32_MAX;
		uint32_t nrdShadowViewZID = UINT32_MAX;
		uint32_t giShadowMapID = UINT32_MAX;
		uint32_t rtgiRadianceID = UINT32_MAX;
		uint32_t rtgiDenoisedID = UINT32_MAX;
		uint32_t worldProbeRadianceID = UINT32_MAX;
		uint32_t rtgiDenoisedSh1ID = UINT32_MAX;
		uint32_t diffuseRadianceAID = UINT32_MAX;
		uint32_t diffuseRadianceBID = UINT32_MAX;

		uint32_t reflectRadianceID = UINT32_MAX;
		uint32_t reflectRoughnessID = UINT32_MAX;
		uint32_t reflectionMotionID = UINT32_MAX;
		uint32_t atmosphereTransmittanceID = UINT32_MAX;
		uint32_t atmosphereSkyViewID = UINT32_MAX;
		uint32_t atmosphereHDRID = UINT32_MAX;
		uint32_t atmosphereLightingID = UINT32_MAX;
		uint32_t nrdMotionID = UINT32_MAX;
		uint32_t nrdNormalRoughnessID = UINT32_MAX;
		uint32_t nrdViewZID = UINT32_MAX;
		uint32_t rtReflectDenoisedID = UINT32_MAX;
		uint32_t gBufferAlbedoRoughID = UINT32_MAX;
		uint32_t gBufferNormalMaterialID = UINT32_MAX;
		uint32_t postNonAACompositeID = UINT32_MAX;
		uint32_t sharpenedColorID = UINT32_MAX;
		uint32_t shadingSignalHalfID = UINT32_MAX;
		uint32_t shadingLowAID = UINT32_MAX;
		uint32_t shadingLowBID = UINT32_MAX;
		uint32_t ssContactShadowsID = UINT32_MAX;
		uint32_t directionalCSMAtlasID = UINT32_MAX;
		uint32_t flashlightShadowMapID = UINT32_MAX;
		uint32_t volumetricShadowMapID = UINT32_MAX;
		uint32_t volumetricShadowHZBID = UINT32_MAX;

		uint32_t worldProbeSpatialCacheID = UINT32_MAX;
		uint32_t rtgiRadianceSh1ID = UINT32_MAX;
		uint32_t restirGISampleAID = UINT32_MAX;
		uint32_t restirGISampleBID = UINT32_MAX;
		uint32_t restirGIRadianceAID = UINT32_MAX;
		uint32_t restirGIRadianceBID = UINT32_MAX;
		uint32_t restirGIAuxAID = UINT32_MAX;
		uint32_t restirGIAuxBID = UINT32_MAX;
		uint32_t taaReconstructedPrevDepthID = UINT32_MAX;
		uint32_t froxelScatterExtAID = UINT32_MAX;
		uint32_t froxelScatterExtBID = UINT32_MAX;
		uint32_t froxelIntegratedID = UINT32_MAX;
		uint32_t froxelReactiveID = UINT32_MAX;

		uint32_t rtgiHashSlotID = UINT32_MAX;
		uint32_t refractionColorID = UINT32_MAX;
	};

	enum class Renderer_Texture
	{
		RainbowLut,
		CookieGobo,
		HilbertCurveLut,
		ShadowSTBN,
		MoonAlbedo,
		Dummy,
		DummyU8,
		DummyVelocity,
		Brdf,
		White,
		MetalRough,
		Normal,
		Checkerboard,

		Count
	};

	inline constexpr size_t STATIC_TEXTURE_COUNT = static_cast<size_t>(Renderer_Texture::Count);

	enum class Renderer_Sampler
	{
		NearestClamp,
		LinearClamp,
		HiZ,
		LinearLodClamp,
		PointBorder,
		TaaHistory,
		Noise,
		ShadowMap,
		Linear,
		Nearest,
		Brdf,
		Specular,
		Skybox,
		Equirect,
		Count
	};

	inline constexpr size_t SAMPLER_COUNT = static_cast<size_t>(Renderer_Sampler::Count);

	// ssbo buffers inside the bindless address table
	enum class Renderer_Buffer
	{
		// Global — persistent
		InstanceInputs,
		DrawBinKeys,
		Mesh,
		Material,
		Vertex,
		Index,
		Meshlet,
		MeshletVertices,
		MeshletTriangles,
		StaticTransforms,
		Luminance,
		WorldProbes,
		WorldProbeSchedule,
		WorldProbeSummary,
		WorldProbeHits,
		BLASAddresses,
		RTRows,
		RTHitQueue,      // extent sized, reallocated on resize; shared by RT reflections + RTGI

		// Frame — transient
		WorldProbeFrameInfo,
		WorldProbeCacheInfo,
		DynamicTransforms,
		MotionMatrices,
		Lights,
		RTInstances,
		RTRayList,
		InstanceVisibility,
		MeshletVisibilityA,
		MeshletVisibilityB,
		VisibleCount,
		VisibleInstances,
		InstanceCursors,
		InstanceStreams,
		DrawInstanceIDs,
		IndirectDrawCounts,
		DrawBins,
		DrawBinCounters,
		ShadowCullData,
		DrawStats,
		DispatchIndirectArgs,
		TaskDispatch,

		DebugCounts,
		DebugItems,
		DebugVertex,
		DebugDraw,

		VisibleLightCount,
		VisibleLightIDs,

		ClusterCounts,
		ClusterOffsets,
		ClusterCursors,
		ClusterLightIDs,
		ClusterTileSliceRanges,
		ClusterScanScratch,
		ClusterTileTransparentNear,

		VolClusterCounts,
		VolClusterOffsets,
		VolClusterCursors,
		VolClusterLightIDs,

		ShadowInvalidVolumes,
		ShadowReceiverMask,

		RadianceHashKeys,
		RadianceHashValues,

		// Global, appended after the frame block (ABT indices stay stable)
		RTLights,

		Count
	};

	inline constexpr size_t ADDRESS_TABLE_BUFFER_COUNT = static_cast<size_t>(Renderer_Buffer::Count);

	inline constexpr uint32_t DEBUG_MASK_OBB = 1u << 0;
	inline constexpr uint32_t DEBUG_MASK_SPHERE = 1u << 1; // unused
	inline constexpr uint32_t DEBUG_MASK_AABB = 1u << 2; // unused

	// Instance drawing counts and transforms
	enum class InstancingMethod
	{
		DrawStatic,      // single baked instance
		DrawMultiStatic, // many baked instances
		DrawDynamic,     // single instance, dynamic transform
		DrawMultiDynamic // many instances, dynamic transforms
	};

	enum class GIMethod
	{
		OFF,
		VBAO, // Visibility Bitmask Ambient Occlusion
		VBGI,
		RTGI
	};

	enum class AntiAliasingMethod
	{
		AA_OFF,
		//AA_CMAA2,   // Conservative Morphological Anti-Aliasing 2
		//AA_SMAA,    // Sub-Pixel Morphological Anti-Aliasing
		//AA_FXAA,    // Fast Approximate Anti-Aliasing
		AA_TAA,       // Temporal Anti-Aliasing
		AA_TAA_CAS,   // Contrast Adaptive Sharpening
	};

	// Define this somewhere
	struct alignas(4) RenderToggles
	{
		uint32_t enableLensFlare = 0;
		uint32_t enableChromaticAberration = 0;
		uint32_t enableSSS = 0;
		uint32_t enableFlashlight = 0;

		uint32_t aaMode = 0;
		uint32_t giMode = 0;
		uint32_t enableShadows = 0;
		uint32_t enableVolumetrics = 0;

		uint32_t activeEnvMap = 0;
		uint32_t disableOcclusionCull = 0;
		uint32_t renderingMode = 0;
		uint32_t debugView = 0;

		float depthScale = 0.0f;
		uint32_t enableWireframe = 0;
		uint32_t sunShadowFilter = 0;
		uint32_t enableRTReflections = 0;

		uint32_t enableProfilerView = 0;
		uint32_t enableSettings = 0;
		uint32_t enableBloom = 0;
		float bloomIntensity = 0.0;

		uint32_t showOpaqueOBBs = 0;
		uint32_t showTransparentOBBs = 0;
		uint32_t activeInstanceCount = 0;
		uint32_t activeLightCount = 0;

		uint32_t activeRTInstances = 0;
		uint32_t csmAtlasCached = 0;
		uint32_t worldProbesDebugView = 0;
		uint32_t volShadowRefresh = 0;

		float purkinjeStrength = 0.0f;
		uint32_t giShadowRefresh = 0u;

		// RT sun shadow raster far field: RT range end and the band where cascades fade in. 0 = RT everywhere.
		float rtShadowNearDistance = 0.0f;
		float rtShadowBlendBand = 0.0f;

		// Transparency features. Each one off falls back to the cheaper path, never to nothing.
		uint32_t transparentRefraction = 1u;     // screen-space refraction through glass (capture pass + lookup)
		uint32_t transparentRTReflections = 1u;  // traced reflection on glass; off = probe/sky reflection
		uint32_t transparentRTSunShadow = 1u;    // glass traces its own sun ray; off = unshadowed sun on glass
		uint32_t translucentShadows = 1u;        // glass tints RT sun shadows and RT reflection rays
	};

	enum class ImageAccess
	{
		Undefined,

		TransferSrc,
		TransferDst,

		ComputeRead,
		ComputeWrite,
		ComputeReadWrite,
		ComputeReadStorage,

		Read,
		Write,

		MeshShaderRead,

		GraphicsColorWrite,
		GraphicsDepthWrite,

		Present,

		DepthRead
	};

	enum class BufferAccess
	{
		Undefined,

		TransferWrite,
		TransferRead,

		Read,
		ComputeWrite,
		ComputeRWTransfer,

		VertexRead,
		IndexRead,
		IndirectRead,

		FragmentRead,
		GraphicsRead,

		ASBuildRead,
		ASWrite,
		ASRead
	};

	enum class ResourceLifetime
	{
		Persistent,     // engine lifetime, freed at shutdown only
		FrameVolatile,  // freed after N frames-in-flight
		RenderTarget,   // freed and rebuilt on resize/setting change
		Asset           // freed when scene or asset owner dies
	};

	enum class DescriptorSlot
	{
		Unified,
		Frame,
		Push,
		Count
	};

	enum class DebugState : uint32_t
	{
		Off,
		Wireframe,
		OBBLine,
		ShadedOverlay,
	};


	enum class DebugView : uint32_t
	{
		Off = 0,

		Albedo,
		Normals,
		Roughness,
		Metallic,

		VisInstance,
		VisTriangle,
		VisLod,
		Meshlets,
		MotionVectors,

		SSShadows,
		Cascades,
		RTShadows,
		GIShadowVisibility,
		GIShadowTiles,

		RTGIBounce,
		RTGIIrradiance,
		RTGIRaw,
		RTGIHitDistance,
		RestirSampleCount,
		RestirVirtualSamples,

		RTReflections,
		RTReflectionHitDistance,

		RTLightsDirect,
		RTLightsEmissive,
		EmissiveLightStatus,
		ReGIRCells,
		ReGIRLightMix,

		Count
	};
	static_assert(static_cast<uint32_t>(DebugView::Count) == 28u, "Keep DBG_* constants in debug_views.glsl in sync");
	static_assert(static_cast<uint32_t>(DebugView::Count) <= 32u, "DebugViewBit packs views into 32 bits");

	enum class DebugViewGroup : uint8_t
	{
		None,
		Material,
		Geometry,
		Shadows,
		GlobalIllumination,
		Reflections,
		RTLights,
	};

	enum class DebugViewRequirement : uint8_t
	{
		None,
		RasterShadows,
		RTShadows,
		RTGI,
		RTReflections,
		RTLights,
	};

	enum class DebugViewDisplay : uint8_t
	{
		Direct,
		Radiance,
		Distance,
		Motion,
		LightRadiance,
	};

	inline constexpr uint32_t DebugViewBit(DebugView v)
	{
		return 1u << static_cast<uint32_t>(v);
	}

	// Views that read signals produced by the full lit frame (RT, NRD, velocity).
	// These keep the normal pipeline running and only replace the displayed image.
	inline constexpr uint32_t DBG_CAPS_LIT_FRAME =
		DebugViewBit(DebugView::MotionVectors) |
		DebugViewBit(DebugView::RTShadows) |
		DebugViewBit(DebugView::GIShadowVisibility) |
		DebugViewBit(DebugView::GIShadowTiles) |
		DebugViewBit(DebugView::RTGIBounce) |
		DebugViewBit(DebugView::RTGIIrradiance) |
		DebugViewBit(DebugView::RTGIRaw) |
		DebugViewBit(DebugView::RTGIHitDistance) |
		DebugViewBit(DebugView::RestirSampleCount) |
		DebugViewBit(DebugView::RestirVirtualSamples) |
		DebugViewBit(DebugView::RTReflections) |
		DebugViewBit(DebugView::RTReflectionHitDistance) |
		DebugViewBit(DebugView::RTLightsDirect) |
		DebugViewBit(DebugView::RTLightsEmissive) |
		DebugViewBit(DebugView::EmissiveLightStatus) |
		DebugViewBit(DebugView::ReGIRCells) |
		DebugViewBit(DebugView::ReGIRLightMix);

	// Lit views that act like a final image: opaque lighting writes them into HDRScene and TAA
	inline constexpr uint32_t DBG_CAPS_TEMPORAL_RESOLVE =
		DebugViewBit(DebugView::RTShadows) |
		DebugViewBit(DebugView::RTGIBounce) |
		DebugViewBit(DebugView::RTGIIrradiance) |
		DebugViewBit(DebugView::RTReflections);

	static_assert((DBG_CAPS_TEMPORAL_RESOLVE & ~DBG_CAPS_LIT_FRAME) == 0u,
		"TAA-resolved views must also be lit-frame views");

	inline constexpr bool DebugViewResolvesThroughTAA(uint32_t view)
	{
		return view < static_cast<uint32_t>(DebugView::Count)
			&& (DBG_CAPS_TEMPORAL_RESOLVE & (1u << view)) != 0u;
	}

	inline constexpr bool DebugViewNeedsLitFrame(uint32_t view)
	{
		return view < static_cast<uint32_t>(DebugView::Count)
			&& (DBG_CAPS_LIT_FRAME & (1u << view)) != 0u;
	}

	struct DebugViewEntry
	{
		DebugView            view;
		DebugViewGroup       group;
		DebugViewRequirement requirement;
		DebugViewDisplay     display;
		const char* label;
		const char* tooltip;
	};

	// Order here is the editor list order; rows are grouped by consecutive DebugViewGroup.
	inline constexpr DebugViewEntry DEBUG_VIEW_TABLE[] = {
		{ DebugView::Off,                        DebugViewGroup::None,                  DebugViewRequirement::None,               DebugViewDisplay::Direct,   "Final Image",        "Normal shaded output." },

		{ DebugView::Albedo,                     DebugViewGroup::Material,              DebugViewRequirement::None,               DebugViewDisplay::Direct,   "Albedo",             "Linear base color." },
		{ DebugView::Normals,                    DebugViewGroup::Material,              DebugViewRequirement::None,               DebugViewDisplay::Direct,   "Normals",            "World-space shading normal, N * 0.5 + 0.5." },
		{ DebugView::Roughness,                  DebugViewGroup::Material,              DebugViewRequirement::None,               DebugViewDisplay::Direct,   "Roughness",          "Perceptual roughness." },
		{ DebugView::Metallic,                   DebugViewGroup::Material,              DebugViewRequirement::None,               DebugViewDisplay::Direct,   "Metallic",           "Metalness." },

		{ DebugView::VisInstance,                DebugViewGroup::Geometry,              DebugViewRequirement::None,               DebugViewDisplay::Direct,   "Instances",          "Visibility buffer instance ID." },
		{ DebugView::VisTriangle,                DebugViewGroup::Geometry,              DebugViewRequirement::None,               DebugViewDisplay::Direct,   "Triangles",          "Visibility buffer meshlet triangle." },
		{ DebugView::VisLod,                     DebugViewGroup::Geometry,              DebugViewRequirement::None,               DebugViewDisplay::Direct,   "LOD",                "Green LOD0 -> red LOD3, blue = base mesh." },
		{ DebugView::Meshlets,                   DebugViewGroup::Geometry,              DebugViewRequirement::None,               DebugViewDisplay::Direct,   "Meshlets",           "Visibility buffer meshlet ID." },
		{ DebugView::MotionVectors,              DebugViewGroup::Geometry,              DebugViewRequirement::None,               DebugViewDisplay::Motion,   "Motion Vectors",     "Hue = direction, brightness = pixels moved." },

		{ DebugView::SSShadows,                  DebugViewGroup::Shadows,               DebugViewRequirement::None,               DebugViewDisplay::Direct,   "Contact Shadows",    "Screen-space contact shadow mask." },
		{ DebugView::Cascades,                   DebugViewGroup::Shadows,               DebugViewRequirement::RasterShadows,      DebugViewDisplay::Direct,   "Cascade Splits",     "CSM cascade selection over albedo." },
		{ DebugView::RTShadows,                  DebugViewGroup::Shadows,               DebugViewRequirement::RTShadows,          DebugViewDisplay::Direct,   "RT Sun Shadow",      "SIGMA denoised ray-traced sun visibility." },
		{ DebugView::GIShadowVisibility,         DebugViewGroup::Shadows,               DebugViewRequirement::RTGI,               DebugViewDisplay::Direct,   "GI Sun Visibility",  "GI shadow map visibility used at secondary hits." },
		{ DebugView::GIShadowTiles,              DebugViewGroup::Shadows,               DebugViewRequirement::RTGI,               DebugViewDisplay::Direct,   "GI Shadow Tiles",    "GI shadow map tile slots. Magenta = not covered." },

		{ DebugView::RTGIBounce,                 DebugViewGroup::GlobalIllumination,    DebugViewRequirement::RTGI,               DebugViewDisplay::Radiance, "Bounce Lighting",    "Indirect diffuse as it lands in the final image (kD * albedo * RTGI)." },
		{ DebugView::RTGIIrradiance,             DebugViewGroup::GlobalIllumination,    DebugViewRequirement::RTGI,               DebugViewDisplay::Radiance, "Indirect Incident",  "Denoised RTGI incident diffuse, no albedo." },
		{ DebugView::RTGIRaw,                    DebugViewGroup::GlobalIllumination,    DebugViewRequirement::RTGI,               DebugViewDisplay::Radiance, "Raw (Pre-NRD)",      "ReSTIR spatial output before REBLUR." },
		{ DebugView::RTGIHitDistance,            DebugViewGroup::GlobalIllumination,    DebugViewRequirement::RTGI,               DebugViewDisplay::Distance, "Hit Distance",       "Denoised diffuse hit distance." },
		{ DebugView::RestirSampleCount,          DebugViewGroup::GlobalIllumination,    DebugViewRequirement::RTGI,               DebugViewDisplay::Direct,   "ReSTIR M",           "Reservoir confidence M / max temporal M." },
		{ DebugView::RestirVirtualSamples,       DebugViewGroup::GlobalIllumination,    DebugViewRequirement::RTGI,               DebugViewDisplay::Direct,   "ReSTIR Sample Type", "Blue = real hit, orange = virtual (radiance cache / sky)." },

		{ DebugView::RTReflections,              DebugViewGroup::Reflections,           DebugViewRequirement::RTReflections,      DebugViewDisplay::Radiance, "RT Reflections",     "Denoised reflected radiance, before material weighting." },
		{ DebugView::RTReflectionHitDistance,    DebugViewGroup::Reflections,           DebugViewRequirement::RTReflections,      DebugViewDisplay::Distance, "Hit Distance",       "Denoised specular hit distance. Purple = miss." },

		{ DebugView::RTLightsDirect,             DebugViewGroup::RTLights,              DebugViewRequirement::RTLights,           DebugViewDisplay::LightRadiance, "Light List Direct", "Unshadowed direct light from the RT light list at the primary surface, sampled like GI, probe and reflection hits." },
		{ DebugView::RTLightsEmissive,           DebugViewGroup::RTLights,              DebugViewRequirement::RTLights,           DebugViewDisplay::LightRadiance, "Emissive Triangles", "Light List Direct restricted to emissive triangle lights." },
		{ DebugView::EmissiveLightStatus,        DebugViewGroup::RTLights,              DebugViewRequirement::RTLights,           DebugViewDisplay::Direct,   "Emissive Status",    "Green = all triangles are lights, yellow = truncated by budget, red = below budget cutoff, purple = emissive but not gathered." },
		{ DebugView::ReGIRCells,                 DebugViewGroup::RTLights,              DebugViewRequirement::RTLights,           DebugViewDisplay::Direct,   "ReGIR Cells",        "Grid cells by cascade (hue) with cell borders. Hatched = outside the grid." },
		{ DebugView::ReGIRLightMix,              DebugViewGroup::RTLights,              DebugViewRequirement::RTLights,           DebugViewDisplay::Direct,   "ReGIR Light Mix",    "Mix of each cell's reservoir lights (stable hash colour per light), dimmed by empty slots." },
	};
	static_assert(sizeof(DEBUG_VIEW_TABLE) / sizeof(DEBUG_VIEW_TABLE[0]) == static_cast<size_t>(DebugView::Count), "DEBUG_VIEW_TABLE must list every DebugView");

	inline constexpr const char* DebugViewGroupLabel(DebugViewGroup group)
	{
		switch (group)
		{
		case DebugViewGroup::Material:           return "Material";
		case DebugViewGroup::Geometry:           return "Geometry";
		case DebugViewGroup::Shadows:            return "Shadows";
		case DebugViewGroup::GlobalIllumination: return "Global Illumination";
		case DebugViewGroup::Reflections:        return "Reflections";
		case DebugViewGroup::RTLights:           return "RT Lights";
		default:                                 return "";
		}
	}

	struct RenderStateInfo
	{
	public:
		void SetWorldProbeSSGIValid(bool value) noexcept { m_worldProbeSSGIValid = value; }
		bool WorldProbeSSGIValid() const noexcept { return m_worldProbeSSGIValid; }

		void ResetDebugMask() { m_debugState = DebugState::Off; }
		void SetDebugMask(DebugState mask) { m_debugState = mask; }

		bool IsWireframeOn() const noexcept { return m_debugState == DebugState::Wireframe; }
		bool IsObbLineOn() const noexcept { return m_debugState == DebugState::OBBLine; }
		bool IsShadedOverlayOn() const noexcept { return m_debugState == DebugState::ShadedOverlay; }

		bool IsNRDActive() const noexcept {
			return
				IsTemporalValid() &&
				InstancesActive() &&
				RTInstancesActive() &&
				(RTReflectionsEnabled() || RTShadowsEnabled() || RTGIEnabled()) &&
				!DebugRenderFastPath();
		}

		bool InstancesActive() const noexcept { return m_renderToggles.activeInstanceCount > 0; }
		bool LightsActive() const noexcept { return m_renderToggles.activeLightCount > 0; }

		bool IsCSMAtlasCached() const noexcept { return m_renderToggles.csmAtlasCached; }

		// Overlay view that needs the lit frame; the pipeline runs as normal and only the display is replaced.
		bool IsShadedOverlayLit() const noexcept
		{
			return IsShadedOverlayOn() && DebugViewNeedsLitFrame(m_renderToggles.debugView);
		}

		// Lit overlay written by opaque lighting and resolved through TAA (no GBuffer_Debug pass).
		bool IsShadedOverlayTemporal() const noexcept
		{
			return IsShadedOverlayOn() && DebugViewResolvesThroughTAA(m_renderToggles.debugView);
		}

		// Cuts down minimum passes
		bool DebugRenderFastPath() const noexcept
		{
			return IsWireframeOn() || (IsShadedOverlayOn() && !IsShadedOverlayLit());
		}

		bool DebugRendering() const noexcept { return DebugRenderFastPath() || IsObbLineOn(); }

		// Display-only post chain (CA, CAS, sharpened present) runs only when the final image is shown.
		bool PostDisplayChainActive() const noexcept
		{
			return InstancesActive() && !DebugRendering() && !IsShadedOverlayOn();
		}

		bool TemporalAllowed() const noexcept
		{
			return !DebugRendering();
		}

		bool TemporalActive() const noexcept
		{
			return IsTaaOn() && TemporalAllowed();
		}

		bool RTReflectionsEnabled() const noexcept { return m_renderToggles.enableRTReflections; }
		bool TransparentRefractionEnabled() const noexcept { return m_renderToggles.transparentRefraction != 0u; }
		bool RTGIEnabled() const noexcept {
			return m_renderToggles.giMode == static_cast<uint32_t>(GIMethod::RTGI) && RTInstancesActive();
		}

		void UpdateToggles(RenderToggles toggles) { m_renderToggles = toggles; }

		bool DrawImgui() const noexcept { return m_renderToggles.enableProfilerView || m_renderToggles.enableSettings; }
		bool FlashlightOn() const noexcept { return m_renderToggles.enableFlashlight; }

		void UpdateTemporal(bool temporalValid, bool hiZValid)
		{
			m_bTemporalValid = temporalValid;
			m_bHiZValid = hiZValid;
		}

		bool IsShadowsOn() const noexcept { return m_renderToggles.enableShadows; }

		bool IsFlashlightOn() const noexcept { return m_renderToggles.enableFlashlight; }

		bool RTShadowsEnabled() const noexcept
		{
			return IsRTSunShadowFilter(m_renderToggles.sunShadowFilter) && IsShadowsOn();
		}

		// RT sun shadows with the raster far field on: rays stop at rtShadowNearDistance,
		// the last cascades shade everything past it.
		bool RTShadowsRasterFarField() const noexcept
		{
			return RTShadowsEnabled() && m_renderToggles.rtShadowNearDistance > 0.0f;
		}

		// Cascades render for the raster modes and for the RT raster far field.
		bool CSMRasterEnabled() const noexcept
		{
			return IsShadowsOn() && (!RTShadowsEnabled() || RTShadowsRasterFarField());
		}

		bool IsScreenSpaceShadowsOn() const noexcept { return m_renderToggles.enableSSS; }
		bool IsVolumetricsOn() const noexcept { return m_renderToggles.enableVolumetrics; }

		bool VolumetricFogActive() const noexcept
		{
			return IsVolumetricsOn() && InstancesActive() && !DebugRendering();
		}

		bool VolumetricShadowRefresh() const noexcept { return m_renderToggles.volShadowRefresh != 0u; }

		bool IsWorldProbesDebugOn() const noexcept
		{
			return m_renderToggles.worldProbesDebugView && InstancesActive() && !DebugRenderFastPath();
		}

		bool IsTemporalValid() const noexcept { return m_bTemporalValid; }
		bool IsHiZValid() const noexcept { return m_bHiZValid; }

		// Final color this frame comes from the TAA history rather than HDRScene
		bool TemporalColorResolved() const noexcept
		{
			return TemporalActive() && IsTemporalValid();
		}

		bool IsTaaOn() const noexcept
		{
			return m_renderToggles.aaMode == static_cast<uint32_t>(AntiAliasingMethod::AA_TAA)
				|| m_renderToggles.aaMode == static_cast<uint32_t>(AntiAliasingMethod::AA_TAA_CAS);
		}

		bool IsSharpeningOn() const noexcept
		{
			return m_renderToggles.aaMode == static_cast<uint32_t>(AntiAliasingMethod::AA_TAA_CAS);
		}

		bool IsChromaticAberrationOn() const noexcept
		{
			return m_renderToggles.enableChromaticAberration;
		}

		void ResetRenderToggles() { m_renderToggles = {}; }

		uint32_t GetLightCount() const noexcept { return m_renderToggles.activeLightCount; }
		uint32_t GetInstanceCount() const noexcept { return m_renderToggles.activeInstanceCount; }

		bool m_bStateChanged = false;

		bool RTInstancesActive() const noexcept { return m_renderToggles.activeRTInstances > 0; }
		uint32_t GetRTInstanceCount() const noexcept { return m_renderToggles.activeRTInstances; }

		void SetTemporalIndex(uint64_t index) { m_temporalIndex = index; }
		uint64_t GetTemporalIndex() const noexcept { return m_temporalIndex; }

		bool GIShadowRefresh() const noexcept { return m_renderToggles.giShadowRefresh != 0u && RTInstancesActive(); }
	private:
		bool m_bTemporalValid = false;
		bool m_bHiZValid = false;
		bool m_worldProbeSSGIValid = false;

		uint64_t m_temporalIndex = UINT32_MAX;

		DebugState m_debugState = DebugState::Off;

		RenderToggles m_renderToggles;
	};
}