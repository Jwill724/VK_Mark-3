#include "pch.h"

#include "../Renderer.h"
#include "WorldProbeBudget.h"
#include "World.h"
#include "Scene.h"

// Sun motion below these thresholds keeps probe history; past them it restarts like an atmosphere
// edit. Exact comparison bumped the sky revision on every frame of a moving sun, which dropped all
// sky and bounce history continuously and pinned the budget in sweep mode.
static constexpr float  WORLD_PROBE_SUN_REVISION_COSINE = 0.99985f; // about 1 degree
static constexpr float  WORLD_PROBE_SUN_REVISION_COLOR_DELTA = 0.05f;
static constexpr size_t WORLD_PROBE_SKY_INPUT_SUN_COLOR = 8u;
static constexpr size_t WORLD_PROBE_SKY_INPUT_SUN_DIRECTION = 9u;

struct WorldProbeBudget
{
	float fullUpdateRatio;
	float cascadePriorityFalloff;
	bool  sweeping;
};

// A sky revision change (sun moved, atmosphere edited) starts a sweep: cascade priority goes flat and
// relight runs until every probe has been visited once. Outside a sweep relight has nothing to carry
// (bounce is current, sky texels would only be rewritten from one jitter seed), so it gets no budget.
static WorldProbeBudget ResolveWorldProbeBudget(
	const WorldProbeSettings& settings,
	uint32_t skyRevision,
	uint32_t regularBudget,
	WorldProbeLightingSweep& sweep)
{
	if (skyRevision != sweep.lastSkyRevision)
	{
		sweep.lastSkyRevision = skyRevision;
		sweep.probesRemaining = RD::WORLD_PROBE_COUNT;
	}

	if (sweep.probesRemaining == 0u)
		return { settings.fullUpdateRatio, settings.cascadePriorityFalloff, false };

	sweep.probesRemaining -= std::min(sweep.probesRemaining, regularBudget);

	return { settings.fullUpdateRatio, 1.0f, true };
}

void Renderer::RequestWorldProbeReset() noexcept
{
	++m_worldProbesState.epoch;
	++m_worldProbesState.resetRequested;
}

void Renderer::UpdateWorldProbes(bool geometryDirty)
{
	auto& s = m_profiler.worldProbeSettings;
	auto& state = m_worldProbesState;
	const auto& scene = World::GetScene().GetSceneData();
	const auto& sky = m_profiler.atmosphereSkySettings;
	const WorldProbeHeader old = m_worldProbesHeader;

	s.baseSpacing = std::clamp(s.baseSpacing, 0.1f, 100.0f);
	s.spacingMultiplier = 2.0f;
	s.viewForwardBias = std::clamp(s.viewForwardBias, 0.0f, 1.0f);
	s.scrollHysteresis = std::clamp(s.scrollHysteresis, 0.0f, 4.0f);
	s.cascadeEdgeFade = std::clamp(s.cascadeEdgeFade, 0.01f, 3.0f);
	s.probesPerFrame = std::min(s.probesPerFrame, RD::WORLD_PROBE_COUNT);
	s.fullUpdateRatio = std::clamp(s.fullUpdateRatio, 0.0f, 1.0f);
	s.cascadePriorityFalloff = std::clamp(s.cascadePriorityFalloff, 0.01f, 1.0f);
	s.maxTraceDistance = std::clamp(s.maxTraceDistance, 1.0f, 100000.0f);
	s.traceBias = std::clamp(s.traceBias, 0.0001f, 0.25f * s.baseSpacing);
	s.visibilityVariance = std::clamp(s.visibilityVariance, 0.000001f, 0.1f);
	s.visibilityExponent = std::clamp(s.visibilityExponent, 1.0f, 128.0f);
	s.backfaceThreshold = std::clamp(s.backfaceThreshold, 0.0f, 1.0f);
	s.skyHistoryWeight = std::clamp(s.skyHistoryWeight, 0.0f, 0.99f);
	s.minFrontfaceDistance = std::clamp(s.minFrontfaceDistance, 0.001f, 100.0f);
	s.relocationReturnStep = std::clamp(s.relocationReturnStep, 0.0f, 0.49f);
	s.relocationCellMargin = std::clamp(s.relocationCellMargin, 0.001f, 0.49f);
	s.relocationMoveEpsilon = std::clamp(s.relocationMoveEpsilon, 0.00001f, 0.1f * s.baseSpacing);
	s.debugMode = std::min(s.debugMode, 6u);
	s.debugCascade = std::clamp(s.debugCascade, -1, 4);

	WorldProbeHeader h{};
	h.layoutInfo = glm::uvec4(5u, s.enabled ? RD::WORLD_PROBE_COUNT : 0u, 64u, 16u);
	// gather.xy and blend.yzw are unused since SSGI injection and bounce confidence were removed.
	h.gather = glm::vec4(0.0f, 0.0f,
		std::clamp(sky.mieAlbedo, 0.0f, 1.0f), std::clamp(sky.mieG, -0.95f, 0.95f));
	h.blend = glm::vec4(s.skyHistoryWeight, 0.0f, 0.0f, 0.0f);
	h.relocation0 = glm::vec4(s.minFrontfaceDistance, s.backfaceThreshold, s.relocationReturnStep, s.relocation ? 1.0f : 0.0f);
	h.relocation1 = glm::vec4(s.relocationCellMargin, s.relocationMoveEpsilon, s.visibilityVariance, s.visibilityExponent);
	h.atlas = glm::uvec4(1280u, 800u, 10u, 128u);

	const std::array<glm::vec4, 11> skyInputs = {
		scene.atmosphereRayleigh, scene.atmosphereMie, scene.atmosphereAbsorption,
		scene.atmosphereGeometry, scene.atmospherePlacement, scene.atmosphereScattering,
		scene.atmosphereSun, scene.atmosphereGround, scene.sunlightColor,
		scene.sunlightDirection, glm::vec4(scene.atmosphereIntegration)
	};
	const glm::vec3 sunDirection = glm::normalize(glm::vec3(scene.sunlightDirection));
	const glm::vec4 sunColor = scene.sunlightColor;

	if (!state.hasSettings)
	{
		state.sunReferenceDirection = sunDirection;
		state.sunReferenceColor = sunColor;
	}
	else
	{
		bool skyChanged = h.gather.z != old.gather.z || h.gather.w != old.gather.w;

		for (size_t i = 0; i < skyInputs.size(); ++i)
		{
			if (i == WORLD_PROBE_SKY_INPUT_SUN_COLOR || i == WORLD_PROBE_SKY_INPUT_SUN_DIRECTION)
				continue;

			skyChanged |= !WorldProbeRuntimeState::SameProbeVector(skyInputs[i], state.skyInputs[i]);
		}

		const float sunCosine = glm::dot(sunDirection, state.sunReferenceDirection);
		const float sunColorDelta =
			glm::length(sunColor - state.sunReferenceColor) /
			std::max(glm::length(state.sunReferenceColor), 1e-3f);

		skyChanged |=
			sunCosine < WORLD_PROBE_SUN_REVISION_COSINE ||
			sunColorDelta > WORLD_PROBE_SUN_REVISION_COLOR_DELTA;

		if (skyChanged)
		{
			++state.skyRevision;
			state.sunReferenceDirection = sunDirection;
			state.sunReferenceColor = sunColor;
		}
	}

	const bool spacingChanged = state.hasSettings && old.cascades[0].originSpacing.w != s.baseSpacing;
	if (state.hasSettings && (spacingChanged || (s.enabled && !state.wasEnabled) ||
		old.cascades[0].trace.w != s.traceBias || old.relocation1.w != h.relocation1.w))
		RequestWorldProbeReset();

	const bool resetPending = s.enabled && state.resetRequested != state.resetSubmitted;

	// Camera local -Z is forward; only horizontal XZ movement biases the lattice.
	glm::vec3 forward = -glm::vec3(scene.invView[2]);
	forward.y = 0.0f;
	const float length2 = glm::dot(forward, forward);

	if (length2 > 1e-8f) state.lastHorizontalForward = forward / std::sqrt(length2);
	forward = state.lastHorizontalForward;
	const glm::uvec3 dims(16u, 8u, 16u);
	const glm::vec3 halfDims = 0.5f * glm::vec3(dims - glm::uvec3(1u));

	// Pass 1: scroll the lattices and count the probes the GPU will treat as fresh.
	uint32_t newProbeCount = 0u;

	for (uint32_t c = 0; c < 5u; ++c)
	{
		auto& runtime = state.cascades[c];
		const float spacing = s.baseSpacing * float(1u << c);
		const glm::vec3 focus = (s.followCamera ? glm::vec3(scene.cameraPos) : s.anchor) +
			s.centerBias + forward * (s.viewForwardBias * 8.0f * spacing);
		const glm::vec3 cellFocus = focus / spacing;

		const bool hadBase = runtime.hasBase && !spacingChanged;
		const glm::ivec3 previousBase = runtime.baseCell;

		if (!runtime.hasBase || spacingChanged)
		{
			runtime.baseCell = glm::ivec3(glm::floor(cellFocus - halfDims + 0.5f));
			runtime.hasBase = true;
		}
		else if (!s.freezeClipmaps)
		{
			const glm::vec3 center = glm::vec3(runtime.baseCell) + halfDims;
			for (int a = 0; a < 3; ++a)
				if (std::abs(cellFocus[a] - center[a]) > 0.5f + s.scrollHysteresis)
					runtime.baseCell[a] = int32_t(std::floor(cellFocus[a] - halfDims[a] + 0.5f));
		}

		if (resetPending || !hadBase)
		{
			newProbeCount += RD::WORLD_PROBES_PER_CASCADE;
			continue;
		}

		const glm::ivec3 shift = glm::abs(runtime.baseCell - previousBase);

		uint32_t overlap = 1u;
		for (int a = 0; a < 3; ++a)
			overlap *= uint32_t(std::max(int32_t(dims[a]) - shift[a], 0));

		newProbeCount += RD::WORLD_PROBES_PER_CASCADE - overlap;
	}

	// Scroll-in traces come off the top of the budget, at quarter cost when quarter traced.
	const uint32_t scrollCost = s.quarterResolutionScrollIn
		? (newProbeCount * RD::WORLD_PROBE_RAYS_QUARTER + RD::WORLD_PROBE_RAYS_FULL - 1u) / RD::WORLD_PROBE_RAYS_FULL
		: newProbeCount;

	const uint32_t requested = s.enabled && !s.pauseUpdates ? s.probesPerFrame : 0u;
	const uint32_t regular = requested > scrollCost ? requested - scrollCost : 0u;

	const WorldProbeBudget budget = ResolveWorldProbeBudget(
		s, state.skyRevision, regular, state.lightingSweep);

	const uint32_t full = regular == 0u ? 0u : std::clamp(
		uint32_t(std::round(float(regular) * budget.fullUpdateRatio)), 1u, regular);

	const uint32_t relight = budget.sweeping ? regular - full : 0u;

	const auto fullCounts = DistributeWorldProbeBudget(full, budget.cascadePriorityFalloff);
	const auto relightCounts = DistributeWorldProbeBudget(relight, budget.cascadePriorityFalloff);

	h.schedule = glm::uvec4(full + relight, uint32_t(std::round(budget.fullUpdateRatio * 65535.0f)), RD::WORLD_PROBE_COUNT,
		s.quarterResolutionScrollIn ? WORLD_PROBE_QUARTER_SCROLL : 0u);

	// Pass 2: cascade descriptors and round-robin cursors.
	for (uint32_t c = 0; c < 5u; ++c)
	{
		auto& runtime = state.cascades[c];
		auto& cascade = h.cascades[c];
		const float spacing = s.baseSpacing * float(1u << c);

		cascade.dimsCount = glm::uvec4(dims, c * 2048u);
		cascade.originSpacing = glm::vec4(glm::vec3(runtime.baseCell) * spacing, spacing);
		cascade.baseCell = glm::ivec4(runtime.baseCell, 2048);
		cascade.trace = glm::vec4(s.maxTraceDistance, std::sqrt(3.0f) * spacing, s.cascadeEdgeFade, s.traceBias);

		if (budget.sweeping)
		{
			// One cursor: relight starts where this frame's full window ends, so the two never overlap
			// and the sweep visits exactly full + relight distinct probes per cascade per frame.
			const uint32_t sweepStart = runtime.fullCursor;
			const uint32_t relightStart = (sweepStart + fullCounts[c]) % 2048u;

			cascade.schedule = glm::uvec4(sweepStart, fullCounts[c], relightStart, relightCounts[c]);

			if (regular != 0u)
			{
				runtime.fullCursor = (relightStart + relightCounts[c]) % 2048u;
				runtime.relightCursor = runtime.fullCursor;
			}
		}
		else
		{
			cascade.schedule = glm::uvec4(runtime.fullCursor, fullCounts[c], runtime.relightCursor, 0u);

			if (regular != 0u)
				runtime.fullCursor = (runtime.fullCursor + fullCounts[c]) % 2048u;
		}
	}

	if (state.hasSettings)
	{
		geometryDirty |= !WorldProbeRuntimeState::SameProbeVector(h.relocation0, old.relocation0) ||
			h.relocation1.x != old.relocation1.x || h.relocation1.y != old.relocation1.y ||
			h.cascades[0].trace.x != old.cascades[0].trace.x;
	}

	if (geometryDirty) ++state.geometryRevision;

	state.skyInputs = skyInputs;
	state.hasSettings = true;
	state.wasEnabled = s.enabled;
	h.revisions = glm::uvec4(m_frameNumber, state.epoch, state.skyRevision, state.geometryRevision);
	m_worldProbesHeader = h;
	m_worldProbesPush.update = glm::uvec4(0u,
		s.enabled && state.resetRequested != state.resetSubmitted ? 1u : 0u,
		0u, m_frameNumber);

	// This frame's fence has been waited before UpdateRendererContext. The mapped
	// upload allocation belongs to this FrameContext and remains alive until cleanup.
	const auto& upload = GetCurrentFrame().GetGPUBuffer(RD::Renderer_Buffer::WorldProbeFrameInfo);
	ASSERT(upload.m_mappedPtr != nullptr && upload.m_address != 0u);
	std::memcpy(upload.m_mappedPtr, &h, sizeof(h));
	VK_CHECK(vmaFlushAllocation(m_allocator.GetVma(), upload.m_allocation, 0u, sizeof(h)));
	state.preparedResetRequest = state.resetRequested;
	state.framePrepared = true;
}

void Renderer::OnWorldProbesSubmitted() noexcept
{
	auto& state = m_worldProbesState;
	if (!state.framePrepared) return;
	if (m_worldProbesHeader.layoutInfo.y != 0u && m_worldProbesPush.update.y != 0u)
		state.resetSubmitted = state.preparedResetRequest;
	state.framePrepared = false;
}