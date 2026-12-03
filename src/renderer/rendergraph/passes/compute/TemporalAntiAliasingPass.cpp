#include "pch.h"

#include "../../RenderPasses.h"
#include "../../../rendergraph/RenderGraphBuilder.h"
#include "../../scopes/ComputeScope.h"
#include "../../RenderGraph.h"
#include "../../RenderGraphResources.h"
#include "../../../backend/memory/BindlessImageTable.h"
#include "../../../backend/memory/BindlessBDATable.h"
#include "../../../backend/BufferBarriers.h"
#include "../../../../profiler/Profiler.h"
#include "../../../backend/ImageUtils.h"

namespace I = ImageUtils;
namespace B = BufferBarriers;

void RegisterTAAPass(RenderGraph& graph)
{
	graph.AddPass(
		"TAA",
		{ RP::TAADepthClear, RP::TAADepthReconstruct, RP::ShadingSignalReduce, RP::TAA },
		[&](RenderPassBuilder& builder)
		{
			builder
				.SetPhase(RenderPhase::Temporal)

				.SetExecutionCondition(
					[](const RenderPassExecutionContext& ctx)
					{
						return ctx.frameState->TemporalActive() &&
							ctx.frameState->InstancesActive() &&
							ctx.frameState->IsTemporalValid();
					})

				.ReadResource(
					RD::Renderer_RenderTarget::DepthResolved,
					RD::ImageAccess::DepthRead)

				.ReadResource(
					RD::Renderer_RenderTarget::PrevDepthResolved,
					RD::ImageAccess::DepthRead)

				.ReadResource(
					RD::Renderer_RenderTarget::Velocity,
					RD::ImageAccess::ComputeRead)

				.ReadResource(
					RD::Renderer_RenderTarget::HDRScene,
					RD::ImageAccess::ComputeRead)

				.ReadResource(
					RD::Renderer_RenderTarget::ShadingSignalHalf,
					RD::ImageAccess::ComputeRead)

				.ReadResource(
					RD::Renderer_RenderTarget::ReflectionMotion,
					RD::ImageAccess::ComputeRead)

				.ReadResource(
					RD::Renderer_RenderTarget::TransparentAccumulation,
					RD::ImageAccess::ComputeRead)

				.ReadResource(
					RD::Renderer_RenderTarget::TransparentRevealage,
					RD::ImageAccess::ComputeRead)

				.ReadResource(
					RD::Renderer_RenderTarget::TransparentVelocityAccum,
					RD::ImageAccess::ComputeRead)

				.HistoryResource(COLOR_RESOLVED_A, COLOR_RESOLVED_B,
					RD::ImageAccess::ComputeRead, RD::ImageAccess::ComputeRead, true, true)

				.HistoryResource(SHADING_LOW_RESOLVED_A, SHADING_LOW_RESOLVED_B,
					RD::ImageAccess::ComputeRead, RD::ImageAccess::ComputeRead, true, true)

				// lock / luma-instability state (still stored in the former fast-history targets)
				.HistoryResource(TAA_FAST_RESOLVED_A, TAA_FAST_RESOLVED_B,
					RD::ImageAccess::ComputeRead, RD::ImageAccess::ComputeRead, true, true)

				.InternalResource(
					RD::Renderer_RenderTarget::TAAReconstructedPrevDepth,
					RD::ImageAccess::ComputeWrite,
					RD::ImageAccess::ComputeRead)

				.SetRecord(
					[&graph](RenderPassExecutionContext& ctx, RenderPassDesc& pass)
					{
						auto passScope = ctx.profiler->ProfilePass(
							*ctx.frameCtx, ctx.commandBuffer, RD::Renderer_Pass::TAA, pass.passName);

						VkCommandBuffer cmd = ctx.commandBuffer;

						const auto temporalIndex = ctx.frameState->GetTemporalIndex();

						const auto colorSlots = TemporalHistory::GetColorHistorySlots(temporalIndex);
						const auto shadingLowSlots = TemporalHistory::GetShadingLowSlots(temporalIndex);
						const auto lockSlots = TemporalHistory::GetTAAFastHistorySlots(temporalIndex);

						const auto& colorCurrent = ctx.imageTable->GetRenderTarget(colorSlots.write);
						const auto& shadingLowCurrent = ctx.imageTable->GetRenderTarget(shadingLowSlots.write);
						const auto& lockCurrent = ctx.imageTable->GetRenderTarget(lockSlots.write);

						const auto& depthResolved = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::DepthResolved);
						const auto& velocity = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::Velocity);
						const auto& shadingSignalHalf = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::ShadingSignalHalf);
						const auto& reconPrevDepth = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::TAAReconstructedPrevDepth);
						const auto nearestClampSampler = ctx.imageTable->GetSampler(RD::Renderer_Sampler::NearestClamp);

						const auto& luminanceBuf = ctx.bufferTable->GetGPUBuffer(RD::Renderer_Buffer::Luminance);

						const auto& drawExtent = graph.GetRenderExtent();

						pass.scope = ComputeScope{ { drawExtent }, WORKGROUP_16x16 };
						auto& pso = std::get<ComputeScope>(pass.scope);

						// =============================
						// Reconstructed previous depth
						// =============================

						pso.BindWriteImage(
							pass.pushWriter,
							RD::PUSH_BINDING_WRITE_1,
							reconPrevDepth);

						pso.DispatchComputePass(cmd, ctx.Pipe(RP::TAADepthClear), pass.pushWriter);
						I::TransitionLayout(cmd, reconPrevDepth, RD::ImageAccess::ComputeWrite, RD::ImageAccess::Write);

						pso.BindReadImage(
							pass.pushWriter,
							RD::PUSH_BINDING_READ_1,
							depthResolved,
							nearestClampSampler,
							UINT32_MAX,
							RD::ImageAccess::DepthRead);

						pso.BindReadImage(
							pass.pushWriter,
							RD::PUSH_BINDING_READ_2,
							velocity,
							nearestClampSampler);

						pso.BindWriteImage(
							pass.pushWriter,
							RD::PUSH_BINDING_WRITE_1,
							reconPrevDepth);

						pso.DispatchComputePass(cmd, ctx.Pipe(RP::TAADepthReconstruct), pass.pushWriter);
						I::TransitionLayout(cmd, reconPrevDepth, RD::ImageAccess::Write, RD::ImageAccess::ComputeRead);

						// ======================
						// Shading signal reduce
						// ======================

						const Extents2D quarterExtent = {
							(drawExtent.Width() + 3u) / 4u,
							(drawExtent.Height() + 3u) / 4u };

						pso.UpdateExtent(quarterExtent);
						pso.UpdateWorkgroups(WORKGROUP_8x8);

						pso.BindReadImage(
							pass.pushWriter,
							RD::PUSH_BINDING_READ_1,
							shadingSignalHalf,
							nearestClampSampler);

						pso.BindWriteImage(
							pass.pushWriter,
							RD::PUSH_BINDING_WRITE_1,
							shadingLowCurrent);

						I::TransitionLayout(cmd, shadingLowCurrent, RD::ImageAccess::ComputeRead, RD::ImageAccess::ComputeWrite);
						pso.DispatchComputePass(cmd, ctx.Pipe(RP::ShadingSignalReduce), pass.pushWriter);
						I::TransitionLayout(cmd, shadingLowCurrent, RD::ImageAccess::ComputeWrite, RD::ImageAccess::ComputeRead);

						// =========
						// TAA main
						// =========

						pso.SetPush(ctx.profiler->taaSettings);

						pso.UpdateExtent(drawExtent);
						pso.UpdateWorkgroups(WORKGROUP_16x16);

						pso.BindWriteImage(
							pass.pushWriter,
							RD::PUSH_BINDING_WRITE_1,
							colorCurrent);

						pso.BindWriteImage(
							pass.pushWriter,
							RD::PUSH_BINDING_WRITE_2,
							lockCurrent);

						I::TransitionLayout(cmd, colorCurrent, RD::ImageAccess::ComputeRead, RD::ImageAccess::ComputeWrite);
						I::TransitionLayout(cmd, lockCurrent, RD::ImageAccess::ComputeRead, RD::ImageAccess::ComputeWrite);
						pso.DispatchComputePass(cmd, ctx.Pipe(RP::TAA), pass.pushWriter);
						I::TransitionLayout(cmd, colorCurrent, RD::ImageAccess::ComputeWrite, RD::ImageAccess::ComputeRead);
						I::TransitionLayout(cmd, lockCurrent, RD::ImageAccess::ComputeWrite, RD::ImageAccess::ComputeRead);
						B::ComputeReadToWrite(cmd, luminanceBuf);
					});
		});
}