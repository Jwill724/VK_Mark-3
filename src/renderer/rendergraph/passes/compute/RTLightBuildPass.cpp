#include "pch.h"

#include "../../RenderPasses.h"
#include "../../../rendergraph/RenderGraphBuilder.h"
#include "../../scopes/ComputeScope.h"
#include "../../../backend/BufferBarriers.h"
#include "../../RenderGraph.h"
#include "../../RenderGraphResources.h"
#include "../../../backend/memory/BindlessBDATable.h"
#include "../../../../profiler/Profiler.h"
#include "../../../frame/FrameContext.h"

namespace B = BufferBarriers;

// RT light list for GI, probe and reflection hits, rebuilt every frame on update compute ahead of
// World_Probes_Update (same batch) and the C0 RT passes (same queue):
//   analytic copy + emissive instance gather -> budget -> emissive triangles -> power CDF
//   -> ReGIR region lists -> ReGIR grid
// Everything lives in the global RTLights buffer; buffers are not graph tracked, so ordering is the
// barriers below plus the leading fill barrier against last frame's C0 readers.
void RegisterRTLightBuildPass(RenderGraph& graph)
{
	graph.AddPass(
		"RT_Light_Build",
		{
			RP::RTLightAnalytic, RP::RTEmissiveInstances, RP::RTEmissiveBudget,
			RP::RTEmissiveTriangles, RP::RTLightCdf, RP::ReGIRRegions, RP::ReGIRBuild },
			[&](RenderPassBuilder& builder)
		{
			builder
				.RunOnUpdateCompute()

				.SetExecutionCondition(
					[](const RenderPassExecutionContext& ctx)
					{
						return ctx.frameState->RTInstancesActive();
					})

				.SetRecord(
					[](RenderPassExecutionContext& ctx, RenderPassDesc& pass)
					{
						auto passScope = ctx.profiler->ProfilePass(
							*ctx.frameCtx,
							ctx.commandBuffer,
							RD::Renderer_Pass::RTLightBuild,
							pass.passName,
							ctx.threadSlot,
							ctx.scheduleInfo->queue);

						VkCommandBuffer cmd = ctx.commandBuffer;

						const auto& settings = ctx.profiler->rtLightSettings;

						const uint32_t triangleBudget = std::min(settings.triangleBudget, RD::MAX_RT_TRIANGLE_LIGHTS);
						const uint32_t gridSlots = std::clamp(settings.gridSlots, 1u, RD::REGIR_MAX_SLOTS);
						const uint32_t gridBuildCandidates = std::clamp(settings.gridBuildCandidates, 1u, 64u);

						const auto& rtLights = ctx.bufferTable->GetGPUBuffer(RD::Renderer_Buffer::RTLights);

						const uint32_t analyticCount = std::min(ctx.frameState->GetLightCount(), RD::MAX_LIGHTS);
						const uint32_t rtCount = ctx.frameState->GetRTInstanceCount();

						const bool bEmissive = settings.emissiveTriangles && triangleBudget > 0u;
						const bool bReGIR = settings.regir;

						RTLightPush push{};
						push.analyticCount = analyticCount;
						push.rtInstanceCount = rtCount;
						push.flags = (bEmissive ? RT_LIGHT_BUILD_EMISSIVE : 0u) | (bReGIR ? RT_LIGHT_BUILD_REGIR : 0u);
						push.frameIndex = static_cast<uint32_t>(ctx.frameState->GetTemporalIndex());
						push.triangleBudget = triangleBudget;
						push.gridSlots = gridSlots;
						push.gridBuildCandidates = gridBuildCandidates;
						push.gatherDistance = settings.gatherDistance;
						push.triangleMaxRange = settings.triangleMaxRange;
						push.minTriangleLuminance = settings.minTriangleLuminance;
						push.gridHistory = std::min(settings.gridHistory, 64u);

						pass.scope = ComputeScope{ { 1u, 1u }, WORKGROUP_64 };
						auto& pso = std::get<ComputeScope>(pass.scope);

						pso.SetPush(push);

						auto dispatchGroups = [&](RD::Renderer_Pipeline pipeline, uint32_t groupCount)
							{
								pso.UpdateWorkgroups(Extents3D{ std::max(groupCount, 1u), 1u, 1u }, true);
								pso.DispatchComputePass(cmd, ctx.Pipe(pipeline), pass.pushWriter);
							};

						auto groupsOf64 = [](uint32_t count)
							{
								return (count + 63u) / 64u;
							};

						// Last frame's C0 readers ran earlier on this queue.
						B::ComputeRWToCmdFillRW(cmd, rtLights);
						pso.FillGpuBuffer(cmd, rtLights, 0u, 0u, RD::RT_LIGHT_CLEAR_BYTES);
						B::CmdFillToComputeRW(cmd, rtLights);

						// Analytic copy and instance gather write disjoint ranges.
						dispatchGroups(RP::RTLightAnalytic, groupsOf64(analyticCount));

						if (bEmissive && rtCount > 0u)
							dispatchGroups(RP::RTEmissiveInstances, groupsOf64(rtCount));

						B::ComputeWriteToRW(cmd, rtLights);

						dispatchGroups(RP::RTEmissiveBudget, 1u);

						B::ComputeWriteToRW(cmd, rtLights);

						if (bEmissive && rtCount > 0u)
						{
							dispatchGroups(RP::RTEmissiveTriangles, groupsOf64(triangleBudget));

							B::ComputeWriteToRW(cmd, rtLights);
						}

						dispatchGroups(RP::RTLightCdf, 1u);

						B::ComputeWriteToRW(cmd, rtLights);

						if (bReGIR)
						{
							// One workgroup per region; the shader skips regions past this frame's cascades.
							dispatchGroups(RP::ReGIRRegions, RD::REGIR_MAX_REGIONS);

							B::ComputeWriteToRW(cmd, rtLights);

							dispatchGroups(RP::ReGIRBuild, groupsOf64(RD::REGIR_MAX_CELLS * gridSlots));
						}

						B::ComputeWriteToRead(cmd, rtLights);
					});
		});
}
