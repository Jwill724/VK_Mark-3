#include "pch.h"

#include "../../RenderPasses.h"
#include "../../../rendergraph/RenderGraphBuilder.h"
#include "../../scopes/ComputeScope.h"
#include "../../RenderGraph.h"
#include "../../../../profiler/Profiler.h"
#include "../../../backend/memory/BindlessImageTable.h"
#include "../../../scene/Scene.h"
#include "../../../backend/pipelines/PipelineManager.h"

static bool GIShadowTraceActive(const RenderPassExecutionContext& ctx)
{
	return ctx.frameState->GIShadowRefresh() &&
		ctx.scene->GetGIShadowMap().HasWork();
}

// Ray-traced, tile-amortized sun visibility cache for GI and world probe hit shading.
// Persistent across frames: exits as ComputeRead for the bindless readers in the same async batch.
void RegisterGIShadowTracePass(RenderGraph& graph)
{
	graph.AddPass(
		"GI_Shadow_Trace",
		{ RP::GIShadowTrace },
		[&](RenderPassBuilder& builder)
		{
			builder
				.RunOnUpdateCompute()

				.SetExecutionCondition(
					[](const RenderPassExecutionContext& ctx)
					{
						return GIShadowTraceActive(ctx);
					})

				.WriteResource(
					RD::Renderer_RenderTarget::GIShadowMap,
					RD::ImageAccess::ComputeWrite,
					RD::ImageAccess::ComputeRead)

				.SetRecord(
					[](RenderPassExecutionContext& ctx, RenderPassDesc& pass)
					{
						auto passScope = ctx.profiler->ProfilePass(
							*ctx.frameCtx, ctx.commandBuffer, RD::Renderer_Pass::GIShadowTrace,
							pass.passName, ctx.threadSlot, ctx.scheduleInfo->queue);

						const GIShadowTracePush& push = ctx.scene->GetGIShadowMap().GetTracePush();
						const uint32_t tileCount = push.info.x;

						if (tileCount == 0u) return;

						const auto& giShadowMap = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::GIShadowMap);

						// Tiles are laid side by side along X; the shader derives the tile from gl_GlobalInvocationID.x.
						pass.scope = ComputeScope{
							{ RD::GI_SHADOW_TILE_RES * tileCount, RD::GI_SHADOW_TILE_RES },
							WORKGROUP_8x8 };

						auto& pso = std::get<ComputeScope>(pass.scope);

						pso.SetPush(push);

						pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_1, giShadowMap);

						pso.DispatchComputePass(ctx.commandBuffer, ctx.Pipe(RP::GIShadowTrace), pass.pushWriter);
					});
		});
}