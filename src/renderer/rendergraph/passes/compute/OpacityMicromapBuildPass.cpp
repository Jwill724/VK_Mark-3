#include "pch.h"

#include "../../RenderPasses.h"
#include "../../../rendergraph/RenderGraphBuilder.h"
#include "../../scopes/ComputeScope.h"
#include "../../RenderGraph.h"
#include "../../RenderGraphResources.h"
#include "../../../backend/memory/BindlessBDATable.h"
#include "../../../scene/OpacityMicromaps.h"
#include "../../../../profiler/Profiler.h"
#include "../../../frame/FrameContext.h"

// One-shot opacity micromap bake + OMM BLAS build, and the BLAS address swap when the
// OMM toggle changes. Registered before TLAS_Build in U0 so the TLAS rebuilt this frame
// already points at the right BLAS set.
void RegisterOpacityMicromapBuildPass(RenderGraph& graph)
{
	graph.AddPass(
		"OMM_Build",
		{ RP::OpacityMicromapBake },
		[&](RenderPassBuilder& builder)
		{
			builder
				.RunOnUpdateCompute()

				.SetExecutionCondition(
					[](const RenderPassExecutionContext& ctx)
					{
						return
							ctx.opacityMicromaps != nullptr &&
							ctx.opacityMicromaps->HasPendingWork();
					})

				.SetRecord(
					[](RenderPassExecutionContext& ctx, RenderPassDesc& pass)
					{
						auto passScope = ctx.profiler->ProfilePass(
							*ctx.frameCtx,
							ctx.commandBuffer,
							RD::Renderer_Pass::OpacityMicromapBuild,
							pass.passName,
							ctx.threadSlot,
							ctx.scheduleInfo->queue);

						pass.scope = ComputeScope{ { 1u, 1u }, { WORKGROUP_64 } };
						auto& pso = std::get<ComputeScope>(pass.scope);

						const auto& blasAddresses =
							ctx.bufferTable->GetGPUBuffer(RD::Renderer_Buffer::BLASAddresses);

						ctx.opacityMicromaps->Record(
							ctx.commandBuffer,
							pso,
							pass.pushWriter,
							ctx.Pipe(RP::OpacityMicromapBake),
							blasAddresses);
					});
		});
}
