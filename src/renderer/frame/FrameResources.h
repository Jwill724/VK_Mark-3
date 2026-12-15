#pragma once

#include <renderer/backend/VulkanForward.h>
#include "renderer/RendererDefinitions.h"
#include "../scene/World.h"

// Note: Instance and LocalLight sizes for buffers are predefined in renderer/backend/memory/Budgets.h

namespace RD = RendererDefinitions;

inline constexpr uint32_t TIMESTAMP_PASS_COUNT = static_cast<uint32_t>(RD::PASS_COUNT);
inline constexpr uint32_t PASS_TIMESTAMP_QUERY_COUNT = TIMESTAMP_PASS_COUNT * 2u;
inline constexpr uint32_t FRAME_BEGIN_QUERY = PASS_TIMESTAMP_QUERY_COUNT;
inline constexpr uint32_t FRAME_END_QUERY = PASS_TIMESTAMP_QUERY_COUNT + 1u;
inline constexpr uint32_t TIMESTAMP_QUERY_COUNT = PASS_TIMESTAMP_QUERY_COUNT + 2u;

namespace RD = RendererDefinitions;

enum InstanceFlags : uint32_t
{
	PASS_OPAQUE = 1 << 0,
	PASS_TRANSPARENT = 1 << 1,
	STATIC_OBJECT = 1 << 2,
	DYNAMIC_OBJECT = 1 << 3,
	CAST_CSM = 1 << 4,
	CAST_FLASHLIGHT = 1 << 5,
	RECEIVE_SHADOW = 1 << 6,
	OCCLUDABLE = 1 << 7,
	LOD_ENABLED = 1 << 8,
	ALPHA_TESTED = 1 << 9,
	DOUBLE_SIDED = 1 << 10,
	GPU_SKINNED = 1 << 11,
	ALWAYS_VISIBLE = 1 << 12,
	IS_TREE = 1 << 13,
	HAS_NORMALS = 1 << 14,
	INSTANCE_ACTIVE = 1 << 15,
	RT_VISIBLE = 1 << 16,
	TRANSMISSIVE = 1 << 17
};

inline constexpr uint32_t ELIGIBLE_NONE = 0u;
inline constexpr uint32_t ELIGIBLE_RT = 1u << 0;
inline constexpr uint32_t ELIGIBLE_CSM = 1u << 1;

struct InstanceInput
{
	uint32_t meshID = UINT32_MAX;
	uint32_t materialID = UINT32_MAX;
	uint32_t transformID = UINT32_MAX;
	uint32_t meshletVisibilityOffset = 0u;
	uint32_t lod0 = UINT32_MAX;
	uint32_t lod1 = UINT32_MAX;
	uint32_t lod2 = UINT32_MAX;
	uint32_t lod3 = UINT32_MAX;
	uint32_t shadowLod0 = UINT32_MAX;
	uint32_t shadowLod1 = UINT32_MAX;
	uint32_t shadowLod2 = UINT32_MAX;
	uint32_t rtMeshID = UINT32_MAX;
	uint32_t flags = UINT32_MAX;
};

struct DrawBin
{
	uint32_t meshID = UINT32_MAX;
	uint32_t materialID = UINT32_MAX;

	uint32_t instanceOffset = UINT32_MAX;
	uint32_t instanceCount = UINT32_MAX;
};

struct DebugDraw
{
	uint32_t type;

	uint32_t instanceID;

	uint32_t color;

	uint32_t flags;
};

struct GPUStats
{
	uint32_t visibleOpaque = 0;
	uint32_t visibleTransparent = 0;
	uint32_t visibleShadowCasters = 0;

	uint32_t triangleCount = 0;  // Doesnt count shadows

	// --- mesh shader path ---
	uint32_t meshletsSubmitted = 0;
	uint32_t meshletsDrawnEarly = 0;
	uint32_t meshletsDrawnLate = 0;
	uint32_t meshletsCulledFrustum = 0;
	uint32_t meshletsCulledCone = 0;
	uint32_t meshletsCulledHiZ = 0;
	uint32_t meshletTriangles = 0;
};

struct CoreSlab
{
	uint32_t first = 0u;
	uint32_t stride = 0u;
	uint32_t usedCopies = 0u;
	uint32_t rtCopyBudget = 0u;
	uint32_t shadowCopyBudget = 0u;
	bool bMassInstanced = false;
};

// Instances in InstanceState go into one row per cullable unit,
// that can be drawm = mesh x copy.
struct InstanceState
{
	std::vector<InstanceInput> gpuInputs; // per mesh X copy
	std::vector<uint32_t> eligibility;    // CPU only, parallel to gpuInputs
	std::unordered_map<ModelID, CoreSlab> slabs;
	std::vector<uint32_t> active;    // live rows (indices into coreStatic)
	std::vector<uint32_t> rtRows;
	uint32_t rtInstanceCount = 0;

	void Cleanup() noexcept
	{
		gpuInputs.clear();
		eligibility.clear();
		active.clear();
		rtRows.clear();
		slabs.clear();
		rtInstanceCount = 0;
	}
};

struct LocalLight
{
	glm::vec3 position = glm::vec3(0.0f);
	float radius = 1.0f;

	glm::vec3 color = glm::vec3(1.0f);
	float intensity = 1.0f;

	glm::vec3 direction = { 0.0f, -1.0f, 0.0f }; // for spot
	float innerCos = 0.9f;

	float outerCos = 0.8f;
	uint32_t flags = 0;

	float sourceRadius = 0.0f;
	float sourceLength = 0.0f;

	float changeRate = 0.0f;
	float lumens = 0.0f;
};

struct Cmaa2BufferSizes
{
	uint32_t deferredItemsCapacity = 0;
	uint32_t quadCountX = 0;
	uint32_t quadCountY = 0;
	uint32_t quadCount = 0;
	uint32_t pixelCount = 0;

	size_t controlBytes = 0;
	size_t shapeCandidatesBytes = 0;
	size_t deferredLocationsBytes = 0;
	size_t deferredHeadsBytes = 0;
	size_t deferredItemsBytes = 0;

	void UpdateCmaa2BufferSizes(const uint32_t extentWidth, const uint32_t extentHeight);
};

struct ClusterBufferSizes
{
	uint32_t tileCountX = 0;
	uint32_t tileCountY = 0;
	uint32_t tileCount = 0;
	uint32_t clusterCount = 0;

	size_t clusterCountsBytes = 0;
	size_t clusterOffsetsBytes = 0;
	size_t clusterCursorsBytes = 0;
	size_t clusterLightIDsBytes = 0;

	size_t clusterTileSliceRangesBytes = 0;
	size_t clusterScanScratchBytes = 0;
	size_t tileTransparentNearBytes = 0;

	void UpdateClusterBufferSizes(
		uint32_t screenWidth,
		uint32_t screenHeight,
		uint32_t tileSizeX = RD::CLUSTERS_TILE_SLICE_X,
		uint32_t tileSizeY = RD::CLUSTERS_TILE_SLICE_Y,
		uint32_t zSlices = RD::CLUSTERS_TILE_SLICE_Z);
};

struct RTRayListHeader
{
	uint32_t rayCount;
	uint32_t rayCapacity;
};

struct RTRayListLayout
{
	static constexpr uint32_t HEADER_BYTES = RD::RT_RAY_SLOT_COUNT * sizeof(uint32_t);

	uint32_t capacities[RD::RT_RAY_SLOT_COUNT]{};
	uint32_t bases[RD::RT_RAY_SLOT_COUNT]{};

	uint32_t totalBytes = 0;
	uint32_t halfWidth = 0;
	uint32_t halfHeight = 0;

	void Update(uint32_t screenWidth, uint32_t screenHeight);
};

// One global queue shared by RT reflections and RTGI (both async compute,
// serialized by the leading barrier each pass records). Header = control + bin counts + bin offsets;
// data = hit records, sorted indices, then the reflection wavefront's two path lists and path state.
struct RTHitQueueLayout
{
	static constexpr uint32_t CONTROL_UINTS = 8u;
	static constexpr uint32_t RECORD_UINTS = 6u;
	static constexpr uint32_t PATH_LIST_COUNT = 2u;
	static constexpr uint32_t REFLECT_PATH_UINTS = 14u;

	// records + sorted + path lists + path state, per unit of capacity
	static constexpr uint32_t DATA_UINTS_PER_RAY = RECORD_UINTS + 1u + PATH_LIST_COUNT + REFLECT_PATH_UINTS;

	static constexpr uint64_t CONTROL_BYTES = CONTROL_UINTS * sizeof(uint32_t);
	static constexpr uint64_t BIN_BYTES = RD::RT_HIT_BIN_COUNT * sizeof(uint32_t);
	static constexpr uint64_t HEADER_BYTES = CONTROL_BYTES + 2u * BIN_BYTES;

	// control and binCounts are contiguous, so one fill resets both at the start of a pass
	static constexpr uint64_t RESET_BYTES = CONTROL_BYTES + BIN_BYTES;

	uint32_t capacity = 0;
	size_t totalBytes = 0;

	void Update(uint32_t screenWidth, uint32_t screenHeight);
};

struct SunBasis
{
	glm::vec3 direction{ 0.0f };
	glm::vec3 tangent{ 0.0f };
	glm::vec3 bitangent{ 0.0f };
};

inline SunBasis BuildSunBasis(const glm::vec3& sunDir)
{
	const glm::vec3 n = glm::normalize(sunDir);

	const float s = n.z >= 0.0f ? 1.0f : -1.0f;
	const float a = -1.0f / (s + n.z);
	const float b = n.x * n.y * a;

	SunBasis basis{};
	basis.direction = n;
	basis.tangent = glm::vec3(1.0f + s * n.x * n.x * a, s * b, -s * n.x);
	basis.bitangent = glm::vec3(b, s + n.y * n.y * a, -n.y);
	return basis;
}

struct alignas(16) LightClustersData
{
	uint32_t tileSizeX = RD::CLUSTERS_TILE_SLICE_X;
	uint32_t tileSizeY = RD::CLUSTERS_TILE_SLICE_Y;
	uint32_t zSlices = RD::CLUSTERS_TILE_SLICE_Z;
	uint32_t maxLightsPerCluster = RD::MAX_LIGHTS_PER_CLUSTER;

	uint32_t tileCountX = 0;
	uint32_t tileCountY = 0;
	uint32_t clusterCount = 0;
	uint32_t maxVisibleLights = RD::MAX_VISIBLE_LIGHTS;

	glm::vec4 pad0[6] = { glm::vec4(0.0f) };
};

// === RENDER PASS PUSH CONSTANTS ===
// Layout only. Tunable values are assigned in Renderer::ApplyPushConstantDefaults().

struct alignas(16) BindlessAccessPush
{
	uint32_t id0 = UINT32_MAX;
	uint32_t id1 = UINT32_MAX;
	uint32_t id2 = UINT32_MAX;
	uint32_t id3 = UINT32_MAX;
};

// Shading overlay (gbuffer_view.comp). IDs and halfTexel are filled at record time.
struct alignas(16) DebugViewPush
{
	glm::vec2 halfTexel = glm::vec2(0.0f);
	float giIntensity = 1.0f;
	float displayExposure = 1.0f;

	uint32_t restirRadianceID = UINT32_MAX;
	uint32_t restirAuxID = UINT32_MAX;
	float hitDistanceRange = 10.0f;
	float motionFullScalePixels = 16.0f;

	uint32_t brdfID = UINT32_MAX;
	uint32_t lightSamples = 4u;
	uint32_t lightCandidates = 4u;
	uint32_t pad0 = 0u;
};
static_assert(sizeof(DebugViewPush) == 48);
static_assert(offsetof(DebugViewPush, restirRadianceID) == 16);

struct alignas(16) ForwardPush
{
	glm::vec2 halfTexel = glm::vec2(0.0f);
	uint32_t specularID = UINT32_MAX;
	uint32_t brdfID = UINT32_MAX;

	uint32_t shadowSTBNID = UINT32_MAX;

	float oitDepthScale = 0.0f;
	float bounceFeedback = 0.0f;
	float giIntensity = 0.0f;
	uint32_t flashlightShadowMapID = UINT32_MAX;

	uint32_t flashlightCookieTexID = UINT32_MAX;
	float reflectRoughFade = 0.0f;
	float reflectRoughCutoff = 0.0f;
};

struct alignas(16) SSGIPush
{
	float effectRadius = 0.0f;
	float effectFalloffRange = 0.0f;
	glm::vec2 ndcToViewMul_x_PixelSize{ 0.0f };

	float radiusMultiplier = 0.0f;
	float sampleDistributionPower = 0.0f;
	uint32_t noiseIndex = 0u;
	uint32_t hilbertLutID = UINT32_MAX;

	float denoiseBlurBeta = 0.0f;
	uint32_t isFinalPass = 0u;
	float upsampleDepthSigma = 0.0f;
	float giClampMax = 0.0f;

	float giReprojTolerance = 0.0f;
	float giTemporalAlpha = 0.0f;
	float giFallbackStrength = 0.0f;
	uint32_t aoHistoryValid = 0u;

	float aoHistoryWeight = 0.875f;
	float aoDepthTolerance = 0.02f;
	float aoNormalThreshold = 0.9f;
	float aoMinObservation = 0.0f;

	float aoNeighborConfidence = 0.0f;
	float aoClipConfidence = 0.0f;
	float aoMaxHistorySamples = 0.0f;
	float aoInitialVariance = 0.0f;

	float aoClipSigma = 0.0f;
	float aoClipMaxSigma = 0.0f;
	float aoClipMargin = 0.0f;
	float aoReactiveThreshold = 0.0f;

	float aoMissingHoldFrames = 0.0f;
	float aoMissingMaxFrames = 0.0f;
	float aoMissingAgeDecay = 0.0f;
	float aoHistoryFootprintMinSupport = 0.0f;
};

struct alignas(16) TAAPush
{
	float invDeltaTime = 0.0f;
	float clampGamma = 0.0f;
	float depthRejectScale = 0.0f;
	float motionSpeedScale = 0.0f;

	float sigmaFloor = 0.0f;
	float shadingResponse = 0.0f;
	float shadingRejectScale = 0.0f;
	float motionClampTighten = 0.0f;

	float staticVelocityPx = 0.0f;
	float staticBypassMax = 0.0f;
	float cameraStatic = 0.0f;
	float lockStrength = 0.0f;
	float cameraTranslating = 0.0f;
	float cameraForwardDelta = 0.0f;
	float lightingChange = 0.0f;
	float pad0 = 0.0f;
};

struct alignas(16) CASPush
{
	float sharpness = 0.0f;
	float denoise = 0.0f;
	float hdrCompress = 0.0f;
	float pad0 = 0.0f;
};

struct alignas(16) FroxelPush
{
	glm::vec2 froxelClips{ 0.0f };

	float extinction = 0.0f;
	float albedo = 0.0f;
	float ambientScale = 0.0f;
	float heightFalloff = 0.0f;

	float asymmetryFactor = 0.0f;     // phase function asymmetry factor (g)
	float jitterStrength = 0.0f;
	float historyWeight = 0.0f;
	float localLightIntensity = 0.0f;

	uint32_t localLightShadows = 0u;
	uint32_t flashlightCookieTexID = UINT32_MAX;
};

struct alignas(16) CompositePush
{
	glm::vec2 froxelClips{ 0.0f };

	uint32_t fogEnabled = 0u;
	float debugDisplayExposure = 1.0f;
};

struct alignas(16) LensFlarePush
{
	// Quarter res
	glm::vec2 outputRes{ 0.0f };
	glm::vec2 invOutputRes{ 0.0f };

	glm::vec2 sunUv{ 0.0f };
	float sunVisible = 0.0f;
	uint32_t rainbowLUTIndex = UINT32_MAX;

	// Bright pass
	float brightIntensity = 0.0f;
	float starburstIntensity = 0.0f;
	float sourceMinLuminance = 0.0f;   // absolute nits a source must exceed to flare
	float sourceLuminanceKnee = 0.0f;  // full strength at min * (1 + knee)

	// Halo
	float ringInnerRadius = 0.0f;    // fraction of the SHORT screen axis
	float ringOuterRadius = 0.0f;
	float chromaStrength = 0.0f;
	float haloAnisotropy = 0.0f;

	// Anamorphic streak
	float streakStrength = 0.0f;
	float streakWidth = 0.0f;
	float streakLength = 0.0f;
	float starburstRotation = 0.0f;

	// Hi-Z occlusion
	float occlusionRadiusPixels = 0.0f;
	float occlusionDepthBias = 0.0f;
	float occlusionFade = 0.0f;      // world units
	float sunJitterScale = 0.0f;

	// Starburst shape
	float starburstBlades = 0.0f;
	float starburstLength = 0.0f;
	float starburstWidth = 0.0f;     // ray angular half-width, radians
	float haloOpacity = 0.0f;

	float haloSqueeze = 0.0f;
	float haloAngleGain = 0.0f;
	float ghostStrength = 0.0f;
	float ghostSpacing = 0.0f;

	// Source glow, distances in short-axis fractions from the disc rim
	float glowStrength = 0.0f;
	float glowInnerRadius = 0.0f;
	float glowInnerWeight = 0.0f;
	float glowOuterRadius = 0.0f;

	// Disc blend
	float glowOuterWeight = 0.0f;
	float starRimStart = 0.0f;       // fraction of disc radius
	float starRimEnd = 0.0f;
	float discCoverageMax = 0.0f;    // caps disc radius estimate, guards against bright sky

	// Streak shape
	float streakDiscWidth = 0.0f;    // core sigma as fraction of disc radius
	float streakDiscTaper = 0.0f;    // disc radii over which the core thins to the line
	float streakTailWeight = 0.0f;
	float streakTailDecay = 0.0f;
};

struct alignas(16) ChromaticAberrationPush
{
	float    maxShiftPixels = 0.0f;
	float    distortionAmount = 0.0f;
	float    falloffExponent = 0.0f;
	uint32_t maxTaps = 0u;
};

// Screen space contact shadows usage
struct alignas(16) SSSPush
{
	glm::vec4 lightCoords{ 0.0f };

	glm::ivec2 waveOffsets{ 0 };
	glm::vec2 invDepthSize{ 0.0f };

	float surfaceThickness = 0.0f;
	float bilinearThreshold = 0.0f;
	float shadowContrast = 0.0f;
	float contactGapBase = 0.0f;

	float contactGapSlope = 0.0f;
	float creaseCosFull = 0.0f;
	float creaseCosZero = 0.0f;
	float contactMinNdotL = 0.0f;

	uint32_t contactGateFlags = 0u;
	float fullDetailStart = 0.0f;
	float fullDetailEnd = 0.0f;
	float pad0 = 0.0f;
};

inline constexpr uint32_t SSS_CONTACT_GATE_DISTANCE = 1u;
inline constexpr uint32_t SSS_CONTACT_GATE_CREASE = 2u;

struct alignas(16) CMAA2Push
{
	uint32_t halfWidth;
	uint32_t maxShapeCandidates;
	uint32_t maxDeferredItems;
	uint32_t maxDeferredLocations;
	// x: symmetry correction offset, y: dampening effect, z: simple blurriness, w: indirect dispatch pass : 0 candidate / 1 deferred loc count
	glm::vec4 params = glm::vec4(0.22f, 0.15f, 0.1f, 0.0f);
};

struct alignas(16) BloomPush
{
	glm::vec2 srcTexelSize{ 0.0f };
	glm::uvec2 dstRes{ 0u };
	float filterRadius = 0.0f;
	uint32_t flags = 0u; // 0 = first downsample
	float bloomThreshold = 0.0f;
	float bloomKnee = 0.0f;
	float bloomAreaCeiling = 0.0f;
	uint32_t bloomAreaStartMip = 0u;
	uint32_t mipLevel = 0u;
};

struct alignas(16) DownsamplePush
{
	glm::vec2 srcTexel = glm::vec2(0.0f);
	uint32_t applyKaris = 0u;
	uint32_t pad0 = 0u;
};

struct alignas(16) LumaExposurePush
{
	uint32_t totalLumaTiles = 0u;
	uint32_t pixelCount = 0u;
	uint32_t resetAdaptation = 0u;
	uint32_t manualExposure = 0u;

	float manualEV100 = 0.0f;
	float exposureCompensation = 0.0f;
	float adaptSpeedUp = 0.0f;
	float adaptSpeedDown = 0.0f;

	float minEV100 = 0.0f;
	float maxEV100 = 0.0f;
	float deltaTime = 0.0f;
	float nightCompensation = 0.0f;

	float nightEV100 = 0.0f;
	float dayEV100 = 0.0f;
	uint32_t holdAdaptation = 0u;
	float pad0 = 0.0f;
};

struct alignas(16) PrepassTaskPush
{
	uint32_t slot;     // VIS_SLOT_*
	uint32_t phase;    // 0 = phase 1, 1 = phase 2 (enables Hi-Z test)
	uint32_t pad0;
	uint32_t pad1;
};

struct alignas(16) DepthTaskPush
{
	glm::mat4 viewproj;
	glm::vec4 eye;             // xyz = eye pos (w=1) or light dir (w=0)
	uint32_t  slot;
	float  cullDistance = 0.0; // > 0 enables the range test; 0 disables (directional)
	uint32_t forceBackfaceCull = 0u;
	uint32_t pad0{};
};

struct alignas(16) TlasPush
{
	uint32_t instanceCount = 0;
	uint32_t pad0[3];
};

// 1:1 with RTLightPushBlock in rt_light_build.glsl; shared by every RT_Light_Build dispatch.
struct alignas(16) RTLightPush
{
	uint32_t analyticCount = 0u;
	uint32_t rtInstanceCount = 0u;
	uint32_t flags = 0u;
	uint32_t frameIndex = 0u;

	uint32_t triangleBudget = 0u;
	uint32_t gridSlots = 0u;
	uint32_t gridBuildCandidates = 0u;
	float    gatherDistance = 0.0f;

	float    triangleMaxRange = 0.0f;
	float    minTriangleLuminance = 0.0f;
	uint32_t gridHistory = 0u;
	float    pad0 = 0.0f;
};
static_assert(sizeof(RTLightPush) == 48);

inline constexpr uint32_t RT_LIGHT_BUILD_EMISSIVE = 1u << 0;
inline constexpr uint32_t RT_LIGHT_BUILD_REGIR = 1u << 1;

struct RTLightSettings
{
	bool     emissiveTriangles = true;
	bool     regir = true;

	uint32_t triangleBudget = RD::MAX_RT_TRIANGLE_LIGHTS; // accepted emissive triangles per frame
	uint32_t gridSlots = 16u;                             // reservoirs per ReGIR cell
	uint32_t gridBuildCandidates = 8u;                    // power-CDF candidates per reservoir
	uint32_t gridHistory = 8u;                            // last frame's slot M cap, x build candidates; 0 = no reuse
	float    gatherDistance = 96.0f;                      // metres from the camera to an emissive instance's bounds
	float    triangleMaxRange = 16.0f;                    // metres, cap on a triangle's influence range
	float    minTriangleLuminance = 0.01f;                // nits; dimmer emissive triangles are not lights
};

struct alignas(16) NRDPush
{
	glm::vec2 resSize{ 0.0f };
	glm::vec2 resTexel{ 0.0f };
	uint32_t writeMotion = 0u;
	uint32_t geometricNormals = 0u;
	uint32_t pad0[2]{};
};

struct alignas(16) RTArgsPush
{
	uint32_t raySlot = 0u;
	uint32_t argsSlot = 0u;
	uint32_t groupSize = 64u;
	uint32_t rayCapacity = 0u;
};

struct alignas(16) RTShadowParams
{
	glm::vec4 sunDirectionWS{ 0.0f };  // xyz = direction, w = rayTMin
	glm::vec4 sunTangentWS{ 0.0f };    // xyz = tangent,   w = rayTMax
	glm::vec4 sunBitangentWS{ 0.0f };  // xyz = bitangent, w = mipBias
	glm::vec4 sunDirectionVS{ 0.0f };  // xyz = view-space direction

	float rayTMin = 0.0f;
	float rayTMax = 0.0f;
	float rayBias = 0.0f;
	float normalBias = 0.0f;
};

// Transparent forward (task/mesh/frag). RTShadowParams first so its vec4s stay 16-aligned.
struct alignas(16) TransparentForwardPush
{
	RTShadowParams shadow{};

	uint32_t specularID = UINT32_MAX;
	uint32_t brdfID = UINT32_MAX;
	uint32_t skyboxID = UINT32_MAX;
	uint32_t shadowSTBNID = UINT32_MAX;

	uint32_t flashlightShadowMapID = UINT32_MAX;
	uint32_t flashlightCookieTexID = UINT32_MAX;
	uint32_t maxReflectLights = 0u;
	uint32_t flags = 0u;

	float    ambientScale = 1.0f;
	float    shadowSkipThreshold = 0.0f;
	float    oitDepthScale = 0.0f;
	float    giIntensity = 0.0f;

	float    refractionMaxLod = 0.0f;
	float    pad0 = 0.0f;
	float    pad1 = 0.0f;
	float    pad2 = 0.0f;
};
static_assert(sizeof(TransparentForwardPush) == 144);
static_assert(offsetof(TransparentForwardPush, specularID) == 80);
static_assert(offsetof(TransparentForwardPush, ambientScale) == 112);
static_assert(offsetof(TransparentForwardPush, refractionMaxLod) == 128);

inline constexpr uint32_t TRANSPARENT_FLAG_RAY_TRACING = 1u << 0;

struct alignas(16) RefractionPush
{
	glm::vec2  srcTexelSize{ 0.0f };
	glm::uvec2 dstRes{ 0u };
};
static_assert(sizeof(RefractionPush) == 16);

struct alignas(16) RTShadowPush
{
	glm::vec2 resolution{ 0.0f };
	glm::vec2 invResolution{ 0.0f };

	RTShadowParams shadow{};

	uint32_t rayBase = 0u;
	uint32_t rayCapacity = 0u;

	// Rays per pixel in penumbra tiles (8x8 tiles whose base rays disagree, plus neighbours).
	// 1 = base ray only.
	uint32_t penumbraRays = 1u;

	// Receivers past this view depth get no ray (raster far field). 0 = unlimited.
	float    maxReceiverDistance = 0.0f;

	uint32_t shadowSTBNID = UINT32_MAX;

	// Tiles whose narrowest base penumbra is at least this wide (pixels) skip refine. 0 = always refine.
	float    refineMaxRadiusPx = 0.0f;

	// Base-ray variation range a tile is ramped across, from 1 ray to penumbraRays.
	float    refineVariationLow = 0.0f;
	float    refineVariationHigh = 0.0f;
};

// RT sun shadow settings. With rasterFarField on, rays stop at rtRange and the last
// cascades (PCSS) shade past it; off, everything inside the camera range is ray traced.
struct RTSunShadowSettings
{
	bool     rasterFarField = false;
	float    rtRange = 40.0f;      // view depth where rays stop when rasterFarField is on (m)
	float    blendBand = 40.0f;     // cascades fade in over this band before rtRange (m)
	uint32_t penumbraRays = 1u;    // rays per pixel in penumbra tiles
	float    refineMaxRadiusPx = 4.0f; // penumbras at least this wide (pixels) are left to SIGMA. 0 = always refine
	float    refineVariationLow = 0.12f;  // base-ray variation where tiles start getting extra rays
	float    refineVariationHigh = 0.35f; // variation where tiles reach penumbraRays
};

struct alignas(16) ReflectPush
{
	glm::vec2 halfResSize{ 0.0f };
	glm::vec2 halfResTexel{ 0.0f };

	RTShadowParams shadow{};

	float reflectRoughnessCutoff = 0.0f;
	float roughnessFadeStart = 0.0f;
	float ambientScale = 0.0f;
	float bounceRoughnessCutoff = 0.0f;

	uint32_t noiseIndex = 0u;
	uint32_t hilbertLutID = UINT32_MAX;
	uint32_t skyboxID = UINT32_MAX;
	uint32_t brdfID = UINT32_MAX;

	uint32_t specularID = UINT32_MAX;
	uint32_t maxBounces = 0u;
	uint32_t maxReflectLights = 0u;
	uint32_t rayCapacity = 0u;

	uint32_t rayBase = 0u;

	float shadowSkipThreshold = 0.0f;
	uint32_t flags = 0u;            // REFLECT_FLAG_SCREEN_TRACE | REFLECT_FLAG_EMISSION_TAIL
	uint32_t screenRayBase = 0u;    // RT_RAY_SLOT_REFLECT_SCREEN; capacity shared with rayCapacity

	float screenMaxRoughness = 0.0f;
	float screenRoughnessFade = 0.0f;
	float screenHitRoughnessMin = 0.0f;
	float screenHitRoughnessMinMetal = 0.0f;

	float screenHitRoughnessFade = 0.0f;
	float screenViewAgreementCos = 0.0f;
	float screenEdgeFadePixels = 0.0f;
	float screenMaxDistance = 0.0f;

	float screenThickness = 0.0f;
	float screenThicknessPerMeter = 0.0f;
	float screenReprojTolerance = 0.0f;
	float screenMinFacing = 0.0f;

	uint32_t screenCoarseSteps = 0u;
	uint32_t screenFineBudget = 0u;
	float screenCoarsePixels = 0.0f;
	float screenStartPixels = 0.0f;
};
static_assert(offsetof(ReflectPush, screenMaxRoughness) == 160);
static_assert(offsetof(ReflectPush, screenCoarseSteps) == 208);
static_assert(sizeof(ReflectPush) == 224);

// Copies the per-frame sun basis but keeps the target's own ray offsets.
// .w of direction/tangent carry the target's rayTMin/rayTMax, matching the RT shadow packing.
inline void CopySunBasis(RTShadowParams& target, const RTShadowParams& source)
{
	target.sunDirectionWS = glm::vec4(glm::vec3(source.sunDirectionWS), target.rayTMin);
	target.sunTangentWS = glm::vec4(glm::vec3(source.sunTangentWS), target.rayTMax);
	target.sunBitangentWS = source.sunBitangentWS;
	target.sunDirectionVS = source.sunDirectionVS;
}