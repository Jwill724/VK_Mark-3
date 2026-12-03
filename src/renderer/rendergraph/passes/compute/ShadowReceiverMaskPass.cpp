#include "pch.h"

#include "../../RenderPasses.h"
#include "../../../rendergraph/RenderGraphBuilder.h"
#include "../../scopes/ComputeScope.h"
#include "../../RenderGraph.h"
#include "../../RenderGraphResources.h"
#include "../../../../profiler/Profiler.h"
#include "../../../backend/memory/BindlessImageTable.h"
#include "../../../backend/BufferBarriers.h"
#include "../../../frame/FrameContext.h"

namespace B = BufferBarriers;

struct ShadowReceiverMarkPush
{
	uint32_t hizMip;
};
static_assert(sizeof(ShadowReceiverMarkPush) == 4u);

static uint32_t SelectReceiverHiZMip(uint32_t width, uint32_t mipCount)
{
	uint32_t mip = 0u;

	while (mip + 1u < mipCount && (width >> mip) > RD::SHADOW_RECEIVER_MASK_MAX_HIZ_WIDTH)
		++mip;

	return mip;
}

// Builds the per-cascade light-space receiver mask from the current frame's late Hi-Z,
// consumed by the shadow task shader (G1) to reject meshlets that can't shadow anything visible.
void RegisterShadowReceiverMaskPass(RenderGraph& graph)
{
	graph.AddPass(
		"Shadow_Receiver_Mask",
		{ RP::ShadowReceiverMark, RP::ShadowReceiverTransparent, RP::ShadowReceiverReduce },
		[&](RenderPassBuilder& builder)
		{
			builder
				.SetPhase(RenderPhase::Prepass)

				.SetExecutionCondition(
					[](const RenderPassExecutionContext& ctx)
					{
						return
							ctx.frameState->IsShadowsOn() &&
							ctx.frameState->InstancesActive() &&
							!ctx.frameState->IsCSMAtlasCached() &&
							!ctx.frameState->DebugRenderFastPath() &&
							!ctx.frameState->RTShadowsEnabled();
					})

				.ReadResource(
					RD::Renderer_RenderTarget::HiZ,
					RD::ImageAccess::Read)

				.SetRecord(
					[](RenderPassExecutionContext& ctx, RenderPassDesc& pass)
					{
						VkCommandBuffer cmd = ctx.commandBuffer;

						auto passScope = ctx.profiler->ProfilePass(
							*ctx.frameCtx,
							cmd,
							RD::Renderer_Pass::ShadowReceiverMask,
							pass.passName);

						const auto& receiverMask = ctx.frameCtx->GetGPUBuffer(RD::Renderer_Buffer::ShadowReceiverMask);
						const auto& dispatchArgs = ctx.frameCtx->GetGPUBuffer(RD::Renderer_Buffer::DispatchIndirectArgs);

						const auto& hiZ = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::HiZ);
						const auto hiZSampler = ctx.imageTable->GetSampler(RD::Renderer_Sampler::HiZ);

						const uint32_t hizMip = SelectReceiverHiZMip(hiZ.Width(), hiZ.m_mipLevels);

						const Extents2D mipExtent =
						{
							std::max(hiZ.Width() >> hizMip, 1u),
							std::max(hiZ.Height() >> hizMip, 1u)
						};

						pass.scope = ComputeScope{ mipExtent, WORKGROUP_8x8 };
						auto& pso = std::get<ComputeScope>(pass.scope);

						// ==================
						// === CLEAR MASK ===
						// ==================

						pso.FillGpuBuffer(cmd, receiverMask, 0u);
						B::CmdFillToComputeRW(cmd, receiverMask);

						// visible instances + scatter args come from the Visibility phase
						B::ComputeStorageRW(cmd);

						// ===========================
						// === HI-Z RECEIVER MARKS ===
						// ===========================

						ShadowReceiverMarkPush push{};
						push.hizMip = hizMip;
						pso.SetPush(push);

						pso.BindReadImage(
							pass.pushWriter,
							RD::PUSH_BINDING_READ_1,
							hiZ,
							hiZSampler);

						pso.DispatchComputePass(
							cmd,
							ctx.Pipe(RP::ShadowReceiverMark),
							pass.pushWriter);

						pso.ClearPush();
						pass.pushWriter.Clear();

						// ==================================
						// === TRANSPARENT RECEIVER MARKS ===
						// ==================================

						pso.SetIndirect(dispatchArgs.m_buffer, RD::DISPATCH_SCATTER_OFFSET_BYTES);
						pso.DispatchComputePass(
							cmd,
							ctx.Pipe(RP::ShadowReceiverTransparent),
							pass.pushWriter);
						pso.ClearIndirect();

						B::ComputeWriteToRW(cmd, receiverMask);

						// ========================
						// === DILATE + PYRAMID ===
						// ========================

						pso.UpdateWorkgroups({ RD::SHADOW_RECEIVER_MASK_MAX_CASCADES, 1u, 1u }, true);
						pso.DispatchComputePass(
							cmd,
							ctx.Pipe(RP::ShadowReceiverReduce),
							pass.pushWriter);

						B::ComputeWriteToTaskRead(cmd, receiverMask);
					});
		});
}