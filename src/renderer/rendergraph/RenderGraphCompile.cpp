#include "pch.h"

#include "RenderGraph.h"
#include "RenderGraphResources.h"

// =====================================================================
// Sync — the per-frame compile.
// =====================================================================
void RenderGraph::Sync(
	const RD::RenderStateInfo& frameState,
	const RenderPassExecutionContext& ctx)
{
	ASSERT(!m_bGraphDirty && "Build() must run before Sync()");

	const bool rtInstanceActivityChanged =
		(m_recentFrameState.GetRTInstanceCount() == 0u) !=
		(frameState.GetRTInstanceCount() == 0u);

	const bool stateChanged =
		(m_recentFrameState.WorldProbeSSGIValid() != frameState.WorldProbeSSGIValid()) ||
		(m_recentFrameState.DebugRenderFastPath() != frameState.DebugRenderFastPath()) ||
		(m_recentFrameState.FlashlightOn() != frameState.FlashlightOn()) ||
		(m_recentFrameState.IsObbLineOn() != frameState.IsObbLineOn()) ||
		(m_recentFrameState.IsTemporalValid() != frameState.IsTemporalValid()) ||
		(m_recentFrameState.IsHiZValid() != frameState.IsHiZValid()) ||
		(m_recentFrameState.DrawImgui() != frameState.DrawImgui()) ||
		(m_recentFrameState.IsVolumetricsOn() != frameState.IsVolumetricsOn()) ||
		(m_recentFrameState.IsShadowsOn() != frameState.IsShadowsOn()) ||
		(m_recentFrameState.IsCSMAtlasCached() != frameState.IsCSMAtlasCached()) ||
		(m_recentFrameState.IsNRDActive() != frameState.IsNRDActive()) ||
		rtInstanceActivityChanged ||
		(m_recentFrameState.RTReflectionsEnabled() != frameState.RTReflectionsEnabled()) ||
		(m_recentFrameState.RTShadowsEnabled() != frameState.RTShadowsEnabled()) ||
		(m_recentFrameState.RTShadowsRasterFarField() != frameState.RTShadowsRasterFarField()) ||
		(m_recentFrameState.IsScreenSpaceShadowsOn() != frameState.IsScreenSpaceShadowsOn()) ||
		(m_recentFrameState.IsChromaticAberrationOn() != frameState.IsChromaticAberrationOn()) ||
		(m_recentFrameState.IsWorldProbesDebugOn() != frameState.IsWorldProbesDebugOn()) ||
		(m_recentFrameState.IsSharpeningOn() != frameState.IsSharpeningOn()) ||
		(m_recentFrameState.InstancesActive() != frameState.InstancesActive()) ||
		(m_recentFrameState.LightsActive() != frameState.LightsActive());

	// Always consume the newest state, including count changes that don't
	// affect graph topology.
	m_recentFrameState = frameState;
	m_recentFrameState.m_bStateChanged = stateChanged;

	// shouldExecute reads only frameState / frameCtx flags, all final by
	// this point, so the active set is exact.
	EvaluateActivePasses(ctx);

	if (stateChanged || m_activeMask != m_prevActiveMask || m_bBatchesDirty)
	{
		BuildBatches();
		m_prevActiveMask = m_activeMask;
		m_bBatchesDirty = false;
	}

	// Every frame: simulate layouts from the persistent tracker and bake per-pass barrier lists.
	BakeBarriers();

	m_schedule.bValid = true;
}


bool RenderGraph::IsResourceActive(const RenderResourceUsage& res) const
{
	return !res.condition || res.condition(m_recentFrameState);
}

// =====================================================================
void RenderGraph::EvaluateActivePasses(const RenderPassExecutionContext& ctx)
{
	ASSERT(m_passes.size() <= 64u && "Widen the active mask past 64 passes");

	m_activeMask = 0ull;

	for (size_t i = 0; i < m_passes.size(); i++)
	{
		const auto& pass = m_passes[i];

		const bool active =
			pass.bForceExecution ||
			!pass.shouldExecute ||
			pass.shouldExecute(ctx);

		if (active)
			m_activeMask |= (1ull << i);
	}

	m_schedule.activeMask = m_activeMask;
}

// =====================================================================
// BuildBatches — fixed five-slot layout (U0, G0, C0, G1, G2), no
// allocation past frame 1.
// =====================================================================
void RenderGraph::BuildBatches()
{
	for (auto& b : m_schedule.batches)
		b.Reset();

	m_schedule.asyncRecordList.clear();
	m_schedule.bUsesAsyncCompute = false;
	m_schedule.graphicsBatchCount = 0u;
	m_schedule.bValid = false;

	auto isActive = [&](size_t i) { return (m_activeMask & (1ull << i)) != 0ull; };

	// Async only pays for itself when there is a distinct queue to run on.
	const bool bAsyncPossible = m_bAsyncComputeEnabled && m_bHasDedicatedComputeQueue;

	bool anyAsync = false;
	bool anyOverlap = false;

	if (bAsyncPossible)
	{
		for (size_t i = 0; i < m_passes.size(); i++)
		{
			if (!isActive(i)) continue;

			const auto& pass = m_passes[i];

			if (pass.bAsyncCompute)
				anyAsync = true;
			else if (pass.phase == RenderPhase::AsyncWindow)
				anyOverlap = true;
		}
	}

	anyAsync = anyAsync && anyOverlap;

	SubmitBatch& u0 = m_schedule.Get(BatchId::U0);
	SubmitBatch& g0 = m_schedule.Get(BatchId::G0);
	SubmitBatch& c0 = m_schedule.Get(BatchId::C0);
	SubmitBatch& g1 = m_schedule.Get(BatchId::G1);
	SubmitBatch& g2 = m_schedule.Get(BatchId::G2);

	u0.queue = PassQueue::AsyncCompute;
	g0.queue = PassQueue::Graphics;
	c0.queue = PassQueue::AsyncCompute;
	g1.queue = PassQueue::Graphics;
	g2.queue = PassQueue::Graphics;

	auto push = [&](SubmitBatch& batch, size_t passIndex, PassQueue queue)
		{
			PassScheduleInfo info{};
			info.passIndex = static_cast<uint32_t>(passIndex);
			info.queue = queue;
			batch.passes.push_back(std::move(info));
			batch.bActive = true;

			for (const auto& res : m_passes[passIndex].resources)
			{
				if (!IsResourceActive(res))
					continue;

				batch.touchedTargets.set(static_cast<size_t>(res.target));
			}
		};

	// Single-batch fallback: registration order, so update passes run first in G0.
	if (!anyAsync)
	{
		for (size_t i = 0; i < m_passes.size(); i++)
			if (isActive(i))
				push(g0, i, PassQueue::Graphics);

		m_schedule.graphicsBatchCount = g0.bActive ? 1u : 0u;
		return;
	}

	m_schedule.bUsesAsyncCompute = true;

	for (size_t i = 0; i < m_passes.size(); i++)
	{
		if (!isActive(i)) continue;

		const auto& pass = m_passes[i];

		if (pass.bAsyncCompute)
		{
			if (pass.phase == RenderPhase::Update)
			{
				m_schedule.asyncRecordList.push_back({
					BatchId::U0,
					static_cast<uint32_t>(u0.passes.size()) });

				push(u0, i, PassQueue::AsyncCompute);
			}
			else
			{
				ASSERT(pass.phase == RenderPhase::AsyncWindow &&
					"Async pass not in the AsyncWindow or Update phase");

				m_schedule.asyncRecordList.push_back({
					BatchId::C0,
					static_cast<uint32_t>(c0.passes.size()) });

				push(c0, i, PassQueue::AsyncCompute);
			}
		}
		else if (pass.phase <= RenderPhase::Prepass)
		{
			push(g0, i, PassQueue::Graphics);
		}
		else if (pass.phase == RenderPhase::AsyncWindow)
		{
			push(g1, i, PassQueue::Graphics);
		}
		else
		{
			push(g2, i, PassQueue::Graphics);
		}
	}

	ASSERT(g0.bActive && "Async batch needs a preceding graphics batch to wait on.");
	ASSERT(g1.bActive && "Async split with an empty G1 — the anyOverlap check should have fallen back to the single-batch path.");
	ASSERT(g2.bActive && "Async batch cannot be last — present lives in G2.");

	m_schedule.graphicsBatchCount =
		(g0.bActive ? 1u : 0u) + (g1.bActive ? 1u : 0u) + (g2.bActive ? 1u : 0u);

	ASSERT(m_schedule.graphicsBatchCount <= MAX_GRAPHICS_PRIMARIES);

	ValidateConcurrentBatches();
}

// =====================================================================
// BakeBarriers
//
// Walks batches in array order U0, G0, C0, G1, G2 and simulates layouts
// against the persistent tracker.
//
// Walking U0 before G0 and C0 before G1 is valid precisely BECAUSE each
// concurrent pair is disjoint (enforced in ValidateConcurrentBatches) —
// with no shared targets, the relative order of two concurrent batches
// cannot change the result.
//
// U0 runs first with no graphics batch ahead of it, so its first touches
// stay in-batch (compute-safe, ordered by the wait on last frame's G2).
// C0 first touches fold into G0's tail, except targets U0 touched: G0 may
// still overlap U0, so those stay on the compute cmd after the leading
// barrier.
// =====================================================================
void RenderGraph::BakeBarriers()
{
	// Frame-local first-writer tracking.
	TargetSet writtenThisFrame;

	// Targets U0 touched. C0 must not fold these into G0's tail: G0 runs concurrently with U0.
	TargetSet touchedByUpdateBatch;

	SubmitBatch* lastGraphicsBatch = nullptr;

	for (uint32_t b = 0; b < MAX_SUBMIT_BATCHES; ++b)
	{
		SubmitBatch& batch = m_schedule.batches[b];

		batch.tailBarriers.clear();

		if (!batch.bActive) continue;

		const bool bAsyncBatch = (batch.queue == PassQueue::AsyncCompute);
		const bool bUpdateBatch = (b == static_cast<uint32_t>(BatchId::U0));

		// Targets already transitioned inside this batch. An async
		// batch's FIRST touch of a target is folded into the previous
		// graphics batch's tail (graphics-legal stage masks; the timeline
		// signal orders it and makes it visible). Subsequent transitions
		// stay on the compute cmd and use the compute-safe variant.
		TargetSet touchedThisBatch;

		for (auto& info : batch.passes)
		{
			info.enterBarriers.clear();
			info.exitBarriers.clear();
			info.firstWriteTargets.reset();
			info.recordedCmd = VK_NULL_HANDLE;

			const auto& pass = m_passes[info.passIndex];

			// --- enter transitions ---------------------------------
			for (const auto& res : pass.resources)
			{
				if (!IsResourceActive(res)) continue;

				const size_t t = static_cast<size_t>(res.target);
				const RD::ImageAccess current = m_trackedLayouts[t];

				if (res.bRequireExistingState)
				{
					if (current != res.enterAccess)
					{
						fmt::println(
							"RenderGraph required resource state mismatch: target={}, pass='{}', current={}, required={}",
							static_cast<uint32_t>(res.target),
							pass.passName,
							static_cast<uint32_t>(current),
							static_cast<uint32_t>(res.enterAccess));

						ASSERT(false);
					}

					// Still considered touched by this batch for concurrency tracking,
					// but RequireResource never performs a transition.
					touchedThisBatch.set(t);
					continue;
				}

				if (res.bIsWrite && !writtenThisFrame.test(t))
				{
					info.firstWriteTargets.set(t);
					writtenThisFrame.set(t);
				}

				if (current != res.enterAccess)
				{
					const BakedImageBarrier bar{
						res.target, current, res.enterAccess,
						res.baseMip, res.mipCount };

					// U0 has no graphics batch ahead of it this frame; its first touch replays
					// compute-safe in-batch, ordered by the wait on last frame's G2.
					const bool bFoldIntoGraphicsTail =
						bAsyncBatch &&
						!bUpdateBatch &&
						!touchedThisBatch.test(t) &&
						!touchedByUpdateBatch.test(t);

					if (bFoldIntoGraphicsTail)
					{
						ASSERT(lastGraphicsBatch != nullptr);

						lastGraphicsBatch->tailBarriers.push_back(bar);
					}
					else
					{
						info.enterBarriers.push_back(bar);
					}

					m_trackedLayouts[t] = res.enterAccess;
				}

				touchedThisBatch.set(t);
			}

			// --- exit transitions ----------------------------------
			for (const auto& res : pass.resources)
			{
				if (!IsResourceActive(res)) continue;

				const size_t t = static_cast<size_t>(res.target);

				if (res.bManualExitTransition)
				{
					// InternalResource: the pass owns its internal
					// transitions and guarantees this final state. Track
					// it, emit nothing.
					m_trackedLayouts[t] = res.exitAccess;
					continue;
				}

				if (res.exitAccess == res.enterAccess) continue;

				// Async exits stay in-batch and replay through the
				// compute-safe transition, so G2 sees truthful tracked
				// state with no deferred bookkeeping.
				info.exitBarriers.emplace_back(BakedImageBarrier{
					res.target, res.enterAccess, res.exitAccess,
					res.baseMip, res.mipCount });

				m_trackedLayouts[t] = res.exitAccess;
			}
		}

		if (bUpdateBatch)
			touchedByUpdateBatch |= touchedThisBatch;

		if (!bAsyncBatch)
			lastGraphicsBatch = &batch;
	}
}