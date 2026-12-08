#include "pch.h"

#include "../../RenderPasses.h"
#include "../../../rendergraph/RenderGraphBuilder.h"
#include "../../scopes/ComputeScope.h"
#include "../../../backend/BufferBarriers.h"
#include "../../RenderGraph.h"
#include "../../RenderGraphResources.h"
#include "../../../backend/memory/BindlessImageTable.h"
#include "../../../backend/memory/BindlessBDATable.h"
#include "../../../../profiler/Profiler.h"
#include "../../../scene/Scene.h"

namespace B = BufferBarriers;

void RegisterLuminanceExposurePass(RenderGraph& graph)
{
	graph.AddPass(
		"Luminance_Exposure",
		{ RP::ExposureReduce, RP::ExposureFinalize },
		[&](RenderPassBuilder& builder)
		{
			builder
				.SetPhase(RenderPhase::PostProcess)
				.ForceExecution()

				.ReadResource(
					RD::Renderer_RenderTarget::HDRScene,
					RD::ImageAccess::Read)

				.ReadResource(
					RD::Renderer_RenderTarget::DepthResolved,
					RD::ImageAccess::DepthRead)

				.ReadResource(
					RD::Renderer_RenderTarget::FroxelIntegrated,
					RD::ImageAccess::Read)

				.HistoryResource(COLOR_RESOLVED_A, COLOR_RESOLVED_B,
					RD::ImageAccess::Read, RD::ImageAccess::Read, true, true)

				.SetRecord(
					[&graph](RenderPassExecutionContext& ctx, RenderPassDesc& pass)
					{
						auto passScope = ctx.profiler->ProfilePass(
							*ctx.frameCtx,
							ctx.commandBuffer,
							RD::Renderer_Pass::LuminanceExposure,
							pass.passName);

						const bool taaEnabled = ctx.frameState->TemporalColorResolved();

						uint32_t frameIndex = ctx.scene->GetSceneData().temporal.x;
						const auto& resolvedTaa = TemporalHistory::GetColorHistorySlots(static_cast<uint64_t>(frameIndex)).write;

						const auto& hdrScene = !taaEnabled
							? ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::HDRScene)
							: ctx.imageTable->GetRenderTarget(resolvedTaa);

						const auto& luminanceBuf = ctx.bufferTable->GetGPUBuffer(RD::Renderer_Buffer::Luminance);

						pass.scope = ComputeScope{ { graph.GetRenderExtent() } };
						auto& pso = std::get<ComputeScope>(pass.scope);

						// ==========================
						// Luminance Exposure Reduce
						// ==========================

						pso.SetPush(ctx.profiler->compositePush);

						pso.BindReadImage(
							pass.pushWriter,
							RD::PUSH_BINDING_READ_1,
							hdrScene,
							ctx.imageTable->GetSampler(RD::Renderer_Sampler::Linear));

						pso.BindReadImage(
							pass.pushWriter,
							RD::PUSH_BINDING_READ_2,
							ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::DepthResolved),
							ctx.imageTable->GetSampler(RD::Renderer_Sampler::NearestClamp),
							UINT32_MAX,
							RD::ImageAccess::DepthRead);

						pso.BindReadImage(
							pass.pushWriter,
							RD::PUSH_BINDING_READ_3,
							ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::FroxelIntegrated),
							ctx.imageTable->GetSampler(RD::Renderer_Sampler::LinearClamp));

						pso.DispatchComputePass(
							ctx.commandBuffer,
							ctx.Pipe(RP::ExposureReduce),
							pass.pushWriter);
						B::ComputeWriteToRead(ctx.commandBuffer, luminanceBuf);

						// ====================
						// Luminance Finalize
						// ====================
						pso.UpdateExtent({ 256u, 1u });
						pso.UpdateWorkgroups(WORKGROUP_256);
						LumaExposurePush finalizePush = ctx.profiler->lumaExposureSettings;
						finalizePush.holdAdaptation = ctx.frameState->IsShadedOverlayTemporal() ? 1u : 0u;

						pso.SetPush(finalizePush);

						pso.DispatchComputePass(
							ctx.commandBuffer,
							ctx.Pipe(RP::ExposureFinalize),
							pass.pushWriter);
						B::ComputeWriteToRead(ctx.commandBuffer, luminanceBuf);
					});
		});
}
