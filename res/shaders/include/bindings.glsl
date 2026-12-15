#ifndef SET_BINDINGS_GLSL
#define SET_BINDINGS_GLSL

// All Bindings are 1:1 with RendererDefinitions.cpp

// ================================
// === ADDRESS BUFFER TABLE IDs ===
// ================================

// --- Global (persistent across frames) ---
const uint ABT_InstanceInputs         = 0u;
const uint ABT_DrawBinKeys            = 1u;
const uint ABT_Mesh                   = 2u;
const uint ABT_Material               = 3u;
const uint ABT_Vertex                 = 4u;
const uint ABT_Index                  = 5u;
const uint ABT_Meshlet                = 6u;
const uint ABT_MeshletVertices        = 7u;
const uint ABT_MeshletTriangles       = 8u;
const uint ABT_StaticTransforms       = 9u;
const uint ABT_Luminance              = 10u;
const uint ABT_WorldProbes            = 11u;
const uint ABT_WorldProbeSchedule     = 12u;
const uint ABT_WorldProbeSummary      = 13u;
const uint ABT_WorldProbeHits         = 14u;
const uint ABT_BLASAddresses          = 15u;
const uint ABT_RTRows                 = 16u;
const uint ABT_RTHitQueue             = 17u;  // extent sized; shared by RT reflections + RTGI

// --- Frame (written/reset each frame) ---

const uint ABT_WorldProbeFrameInfo    = 18u;
const uint ABT_WorldProbeCacheInfo    = 19u;
const uint ABT_DynamicTransforms      = 20u;
const uint ABT_MotionMatrices         = 21u;
const uint ABT_Lights                 = 22u;

const uint ABT_RTInstances            = 23u;
const uint ABT_RTRayList              = 24u;

const uint ABT_InstanceVisibility     = 25u;
const uint ABT_MeshletVisibilityA     = 26u;
const uint ABT_MeshletVisibilityB     = 27u;

const uint ABT_VisibleCount           = 28u;
const uint ABT_VisibleInstances       = 29u;
const uint ABT_InstanceCursors        = 30u;
const uint ABT_InstanceStreams        = 31u;
const uint ABT_DrawInstanceIDs        = 32u;
const uint ABT_IndirectDrawCounts     = 33u;
const uint ABT_DrawBins               = 34u;
const uint ABT_DrawBinCounters        = 35u;
const uint ABT_ShadowCullData         = 36u;
const uint ABT_DrawStats              = 37u;
const uint ABT_DispatchIndirectArgs   = 38u;
const uint ABT_TaskDispatch           = 39u;

const uint ABT_DebugCounts            = 40u;
const uint ABT_DebugItems             = 41u;
const uint ABT_DebugVertex            = 42u;
const uint ABT_DebugDraw              = 43u;

// Light culling

const uint ABT_VisibleLightCount      = 44u;
const uint ABT_VisibleLightIDs        = 45u;

// Clustered shading

const uint ABT_ClusterCounts              = 46u;
const uint ABT_ClusterOffsets             = 47u;
const uint ABT_ClusterCursors             = 48u;
const uint ABT_ClusterLightIDs            = 49u;
const uint ABT_ClusterTileSliceRanges     = 50u;
const uint ABT_ClusterScanScratch         = 51u;
const uint ABT_ClusterTileTransparentNear = 52u;

const uint ABT_VolClusterCounts           = 53u;
const uint ABT_VolClusterOffsets          = 54u;
const uint ABT_VolClusterCursors          = 55u;
const uint ABT_VolClusterLightIDs         = 56u;

const uint ABT_ShadowInvalidVolumes       = 57u;
const uint ABT_ShadowReceiverMask         = 58u;

const uint ABT_RadianceHashKeys           = 59u;
const uint ABT_RadianceHashValues         = 60u;

// --- Global, appended after the frame block ---
const uint ABT_RTLights                   = 61u;  // RT light list, power CDF, emissive gather, ReGIR grid

const uint ABT_Count                      = 62u;

const uint MAX_SHADOW_INVALID_VOLUMES = 64u;

// 1:1 with RD::RADIANCE_HASH_CAPACITY, power of two
const uint RADIANCE_HASH_CAPACITY = 262144u;

// =========================
// === RENDER TARGET IDs ===
// =========================

// All 2d types, any 3d can be accessed via push set
struct RenderTargetIDs
{
	uint worldProbeVisibilityID;
	uint worldProbeLightingID;
	uint worldProbeSkyMeanID;

	uint transparentAccumulationID;
	uint transparentRevealageID;
	uint transparentVelocityAccumID;

	uint hdrSceneID;
	uint tonemapID;

	uint depthResolvedID;
	uint prevDepthResolvedID;
	uint hiZID;
	uint visibilityID;

//	uint linearizedHiZID;
//	uint aoRawID;
//	uint aoTempID;
//	uint aoHistoryAID;
//	uint aoHistoryBID;
//	uint aoReconstructionID;
//	uint aoEdgeInfoID;
//	uint bentAOUpsampledID;
//	uint bentNormalAOID;
//	uint bentNormalAOHalfID;
//	uint giHistoryAID;
//	uint giHistoryBID;
//	uint indirectSSGIID;
//	uint giDenoisePingID;

	uint colorHistoryAID;
	uint colorHistoryBID;

	uint taaFastHistoryAID;
	uint taaFastHistoryBID;

	uint flareBrightID;
	uint lensFlareColorID;
	uint bloomMipchainID;

	uint velocityID;
	uint viewNormalsID;
	uint prevViewNormalsID;

	uint rtShadowTranslucencyID;
	uint rtShadowPenumbraID;
	uint rtShadowDenoisedID;
	uint nrdShadowNormalRoughnessID;
	uint nrdShadowViewZID;

	uint giShadowMapID;
	uint rtgiRadianceID;
	uint rtgiDenoisedID;
	uint worldProbeRadianceID;
	uint rtgiDenoisedSh1ID;

	uint diffuseRadianceAID;
	uint diffuseRadianceBID;

	uint reflectRadianceID;
	uint reflectRoughnessID;
	uint reflectionMotionID;

	uint atmosphereTransmittanceID;
	uint atmosphereSkyViewID;
	uint atmosphereHDRID;
	uint atmosphereLightingID;

	uint nrdMotionID;
	uint nrdNormalRoughnessID;
	uint nrdViewZID;
	uint rtReflectDenoisedID;

	uint gBufferAlbedoRoughID;
	uint gBufferNormalMaterialID;

	uint postNonAACompositeID;
	uint sharpenedColorID;
	uint shadingSignalHalfID;

	uint shadingLowAID;
	uint shadingLowBID;

	uint ssContactShadowsID;

	uint directionalCSMAtlasID;
	uint flashlightShadowMapID;
	uint volumetricShadowMapID;
	uint volumetricShadowHZBID;

	uint worldProbeSpatialCacheID;
	uint rtgiRadianceSh1ID;

	uint restirGISampleAID;
	uint restirGISampleBID;
	uint restirGIRadianceAID;
	uint restirGIRadianceBID;
	uint restirGIAuxAID;
	uint restirGIAuxBID;

	uint taaReconstructedPrevDepthID;

	uint froxelScatterExtAID;
	uint froxelScatterExtBID;
	uint froxelIntegratedID;
	uint froxelReactiveID;

	uint rtgiHashSlotID;
	uint refractionColorID;
};

// =============================
// === SET_BINDINGS_BINDINGS ===
// =============================

const uint GLOBAL_SET = 0u;
const uint FRAME_SET  = 1u;
const uint PUSH_SET   = 2u;

// both global and frame owned
const uint ADDRESS_TABLE_BINDING            = 0u;

// Uniform
const uint GLOBAL_BINDING_ATMOSPHERE        = 1u;

// global set specific
const uint GLOBAL_BINDING_DEBUG_INLINE      = 2u;
const uint GLOBAL_BINDING_SAMPLER_CUBE      = 3u;
const uint GLOBAL_BINDING_COMBINED_SAMPLER  = 4u;

// Frame set specific UBOs
const uint FRAME_BINDING_SCENE      = 1u;
const uint FRAME_BINDING_CSM        = 2u;
const uint FRAME_BINDING_CLUSTERED  = 3u;
const uint FRAME_BINDING_VOLUMETRIC = 4u;
const uint FRAME_BINDING_TLAS       = 5u;

// Push bindings for images
const uint PUSH_BINDING_READ_1   = 0u;
const uint PUSH_BINDING_READ_2   = 1u;
const uint PUSH_BINDING_READ_3   = 2u;
const uint PUSH_BINDING_READ_4   = 3u;
const uint PUSH_BINDING_READ_5   = 4u;
const uint PUSH_BINDING_READ_6   = 5u;
const uint PUSH_BINDING_READ_7   = 6u;
const uint PUSH_BINDING_READ_8   = 7u;
const uint PUSH_BINDING_READ_9   = 8u;
const uint PUSH_BINDING_READ_10  = 9u;
const uint PUSH_BINDING_WRITE_1  = 10u;
const uint PUSH_BINDING_WRITE_2  = 11u;
const uint PUSH_BINDING_WRITE_3  = 12u;
const uint PUSH_BINDING_WRITE_4  = 13u;
const uint PUSH_BINDING_WRITE_5  = 14u;

// Indirect dispatch args

const uint INDIRECT_DISPATCH_SLOT_STREAM_OPAQUE        = 0u;
const uint INDIRECT_DISPATCH_SLOT_STREAM_OPAQUE_MASKED = 1u;
const uint INDIRECT_DISPATCH_SLOT_STREAM_TRANSPARENT   = 2u;
const uint INDIRECT_DISPATCH_SLOT_STREAM_FLASHLIGHT    = 3u;
const uint INDIRECT_DISPATCH_SLOT_STREAM_CSM0          = 4u;
const uint INDIRECT_DISPATCH_SLOT_STREAM_CSM1          = 5u;
const uint INDIRECT_DISPATCH_SLOT_STREAM_CSM2          = 6u;
const uint INDIRECT_DISPATCH_SLOT_STREAM_CSM3          = 7u;
const uint INDIRECT_DISPATCH_SLOT_STREAM_VOLUMETRIC    = 8u;
const uint INDIRECT_DISPATCH_SLOT_STREAM_VOL_MASKED    = 9u;
const uint INDIRECT_DISPATCH_SLOT_STREAM_CSM0_MASKED   = 10u;
const uint INDIRECT_DISPATCH_SLOT_STREAM_CSM1_MASKED   = 11u;
const uint INDIRECT_DISPATCH_SLOT_SCATTER              = 12u;
const uint INDIRECT_DISPATCH_SLOT_DEBUG_BUILD          = 13u;
const uint INDIRECT_DISPATCH_SLOT_LIGHTS               = 14u;
const uint INDIRECT_DISPATCH_SLOT_CLUSTERS             = 15u;
const uint INDIRECT_DISPATCH_SLOT_REFLECT_RAYS         = 16u;
const uint INDIRECT_DISPATCH_SLOT_SHADOW_RAYS          = 17u;
const uint INDIRECT_DISPATCH_SLOT_TRANSPARENCY_RAYS    = 18u;
const uint INDIRECT_DISPATCH_SLOT_REFLECT_SCREEN_RAYS  = 19u;
const uint INDIRECT_DISPATCH_SLOT_GI_RAYS              = 20u;
const uint INDIRECT_DISPATCH_SLOT_REFLECT_HITS         = 21u;
const uint INDIRECT_DISPATCH_SLOT_GI_HITS              = 22u;
const uint INDIRECT_DISPATCH_SLOT_COUNT                = 23u;

// Visibility/Draw slots

const uint VIS_SLOT_OPAQUE            = 0u;
const uint VIS_SLOT_OPAQUE_MASKED     = 1u;
const uint VIS_SLOT_TRANSPARENT       = 2u;
const uint VIS_SLOT_FLASHLIGHT        = 3u;
const uint VIS_SLOT_CSM0              = 4u;
const uint VIS_SLOT_CSM1              = 5u;
const uint VIS_SLOT_CSM2              = 6u;
const uint VIS_SLOT_CSM3              = 7u;
const uint VIS_SLOT_VOLUMETRIC        = 8u;
const uint VIS_SLOT_VOLUMETRIC_MASKED = 9u;
const uint VIS_SLOT_CSM0_MASKED       = 10u;
const uint VIS_SLOT_CSM1_MASKED       = 11u;

const uint VIS_SLOT_COUNT             = 12u;

// alpha-tested casters get their own stream in the first cascades only
const uint MASKED_CSM_CASCADE_COUNT   = 2u;

// Ray tracing ray slots
const uint RT_RAY_SLOT_REFLECT        = 0u;
const uint RT_RAY_SLOT_SHADOW         = 1u;
const uint RT_RAY_SLOT_TRANSPARENCY   = 2u;
const uint RT_RAY_SLOT_REFLECT_SCREEN = 3u;  // reflection rays for the screen stage; misses move to REFLECT
const uint RT_RAY_SLOT_GI             = 4u;  // RTGI screen-trace misses for the RT stage
const uint RT_RAY_SLOT_COUNT          = 5u;

// Deferred hit material binning (RTHitQueue). Power of two; material IDs at or above it fold into shared bins
const uint RT_HIT_BIN_COUNT  = 4096u;

#endif