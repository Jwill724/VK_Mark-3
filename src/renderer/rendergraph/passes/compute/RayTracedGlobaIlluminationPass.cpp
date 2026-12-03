#include "pch.h"

#include "../../RenderPasses.h"
#include "../../../rendergraph/RenderGraphBuilder.h"
#include "../../scopes/ComputeScope.h"
#include "../../RenderGraph.h"
#include "../../RenderGraphResources.h"
#include "../../../../profiler/Profiler.h"
#include "../../../backend/memory/BindlessImageTable.h"
#include "../../../backend/nrd/NRDContext.h"
#include "../../../backend/ImageUtils.h"
#include "../../../scene/Scene.h"
#include "../../../backend/pipelines/PipelineManager.h"

namespace I = ImageUtils;

static bool RTGIActive(const RenderPassExecutionContext& ctx)
{
	return ctx.NRDReflect != nullptr && ctx.NRDReflect->IsValid() &&
		ctx.frameState->IsNRDActive() && ctx.frameState->RTGIEnabled();
}

// ReSTIR GI pass 1: initial sample + temporal reuse -> this frame's reservoir slot.
void RegisterRTGITracePass(RenderGraph& graph)
{
	graph.AddPass(
		"RTGI_Trace",
		{ RP::RTGITrace },
		[&](RenderPassBuilder& builder)
		{
			builder
				.RunOnAsyncCompute()

				.SetExecutionCondition(
					[](const RenderPassExecutionContext& ctx)
					{
						return RTGIActive(ctx);
					})

				.ReadResource(RD::Renderer_RenderTarget::DepthResolved, RD::ImageAccess::DepthRead)
				.ReadResource(RD::Renderer_RenderTarget::GBufferNormalMaterial, RD::ImageAccess::Read)
				.ReadResource(RD::Renderer_RenderTarget::ViewNormals, RD::ImageAccess::Read)
				.ReadResource(RD::Renderer_RenderTarget::PrevDepthResolved, RD::ImageAccess::DepthRead)
				.ReadResource(RD::Renderer_RenderTarget::PrevViewNormals, RD::ImageAccess::Read)

				// Radiance cache + probe visibility, sampled bindless at hits and ray termination.
				.ReadResource(RD::Renderer_RenderTarget::WorldProbeVisibility, RD::ImageAccess::ComputeRead)
				.ReadResource(RD::Renderer_RenderTarget::WorldProbeRadiance, RD::ImageAccess::ComputeRead)

				// Sun visibility cache, sampled bindless at hits.
				.ReadResource(RD::Renderer_RenderTarget::GIShadowMap, RD::ImageAccess::ComputeRead)

				// Both slots enter/exit as ComputeRead; the write slot is transitioned
				// to ComputeWrite and back inside the record (same pattern as SSGI GI history).
				.HistoryResource(RD::Renderer_RenderTarget::RestirGISampleA, RD::Renderer_RenderTarget::RestirGISampleB,
					RD::ImageAccess::ComputeRead, RD::ImageAccess::ComputeRead, true, true)
				.HistoryResource(RD::Renderer_RenderTarget::RestirGIRadianceA, RD::Renderer_RenderTarget::RestirGIRadianceB,
					RD::ImageAccess::ComputeRead, RD::ImageAccess::ComputeRead, true, true)
				.HistoryResource(RD::Renderer_RenderTarget::RestirGIAuxA, RD::Renderer_RenderTarget::RestirGIAuxB,
					RD::ImageAccess::ComputeRead, RD::ImageAccess::ComputeRead, true, true)

				// Previous frame's diffuse outgoing radiance for the screen-trace front end.
				.HistoryResource(RADIANCE_RESOLVED_A, RADIANCE_RESOLVED_B,
					RD::ImageAccess::ComputeRead, RD::ImageAccess::ComputeRead, false)

				.SetRecord(
					[](RenderPassExecutionContext& ctx, RenderPassDesc& pass)
					{
						auto passScope = ctx.profiler->ProfilePass(
							*ctx.frameCtx, ctx.commandBuffer, RD::Renderer_Pass::RTGITrace,
							pass.passName, ctx.threadSlot, ctx.scheduleInfo->queue);

						const uint64_t frameIndex = static_cast<uint64_t>(ctx.frameState->GetTemporalIndex());

						const auto sampleSlots = TemporalHistory::GetRestirGISampleSlots(frameIndex);
						const auto radianceSlots = TemporalHistory::GetRestirGIRadianceSlots(frameIndex);
						const auto auxSlots = TemporalHistory::GetRestirGIAuxSlots(frameIndex);
						const auto diffuseSlots = TemporalHistory::GetDiffuseRadianceSlots(frameIndex);

						const auto& depth = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::DepthResolved);
						const auto& normalMetal = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::GBufferNormalMaterial);
						const auto& viewNormals = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::ViewNormals);
						const auto& prevDepth = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::PrevDepthResolved);
						const auto& prevViewNormals = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::PrevViewNormals);

						const auto& prevSample = ctx.imageTable->GetRenderTarget(sampleSlots.read);
						const auto& prevRadiance = ctx.imageTable->GetRenderTarget(radianceSlots.read);
						const auto& prevAux = ctx.imageTable->GetRenderTarget(auxSlots.read);
						const auto& prevDiffuseRadiance = ctx.imageTable->GetRenderTarget(diffuseSlots.read);

						const auto& currentSample = ctx.imageTable->GetRenderTarget(sampleSlots.write);
						const auto& currentRadiance = ctx.imageTable->GetRenderTarget(radianceSlots.write);
						const auto& currentAux = ctx.imageTable->GetRenderTarget(auxSlots.write);

						const auto nearestClamp = ctx.imageTable->GetSampler(RD::Renderer_Sampler::NearestClamp);
						const auto linearClamp = ctx.imageTable->GetSampler(RD::Renderer_Sampler::LinearClamp);

						pass.scope = ComputeScope{ { currentSample.Width(), currentSample.Height() }, WORKGROUP_8x8 };
						auto& pso = std::get<ComputeScope>(pass.scope);

						VkCommandBuffer cmd = ctx.commandBuffer;

						I::TransitionLayoutCompute(cmd, currentSample, RD::ImageAccess::ComputeRead, RD::ImageAccess::ComputeWrite);
						I::TransitionLayoutCompute(cmd, currentRadiance, RD::ImageAccess::ComputeRead, RD::ImageAccess::ComputeWrite);
						I::TransitionLayoutCompute(cmd, currentAux, RD::ImageAccess::ComputeRead, RD::ImageAccess::ComputeWrite);

						pso.SetPush(ctx.profiler->rtgiPush);

						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_1, depth, nearestClamp,
							UINT32_MAX, RD::ImageAccess::DepthRead);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_2, normalMetal, nearestClamp);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_3, viewNormals, nearestClamp);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_4, prevDepth, nearestClamp,
							UINT32_MAX, RD::ImageAccess::DepthRead);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_5, prevViewNormals, nearestClamp);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_6, prevSample, nearestClamp);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_7, prevRadiance, nearestClamp);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_8, prevAux, nearestClamp);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_9, prevDiffuseRadiance, linearClamp);

						pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_1, currentSample);
						pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_2, currentRadiance);
						pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_3, currentAux);

						pso.DispatchComputePass(cmd, ctx.Pipe(RP::RTGITrace), pass.pushWriter);

						I::TransitionLayoutCompute(cmd, currentSample, RD::ImageAccess::ComputeWrite, RD::ImageAccess::ComputeRead);
						I::TransitionLayoutCompute(cmd, currentRadiance, RD::ImageAccess::ComputeWrite, RD::ImageAccess::ComputeRead);
						I::TransitionLayoutCompute(cmd, currentAux, RD::ImageAccess::ComputeWrite, RD::ImageAccess::ComputeRead);
					});
		});
}

// ReSTIR GI pass 2: spatial reuse + visibility -> NRD REBLUR_DIFFUSE_SH inputs.
void RegisterRTGISpatialPass(RenderGraph& graph)
{
	graph.AddPass(
		"RTGI_Spatial",
		{ RP::RTGISpatial },
		[&](RenderPassBuilder& builder)
		{
			builder
				.RunOnAsyncCompute()

				.SetExecutionCondition(
					[](const RenderPassExecutionContext& ctx)
					{
						return RTGIActive(ctx);
					})

				.ReadResource(RD::Renderer_RenderTarget::DepthResolved, RD::ImageAccess::DepthRead)
				.ReadResource(RD::Renderer_RenderTarget::GBufferNormalMaterial, RD::ImageAccess::Read)
				.ReadResource(RD::Renderer_RenderTarget::ViewNormals, RD::ImageAccess::Read)

				.HistoryResource(RD::Renderer_RenderTarget::RestirGISampleA, RD::Renderer_RenderTarget::RestirGISampleB,
					RD::ImageAccess::ComputeRead, RD::ImageAccess::ComputeRead, false)
				.HistoryResource(RD::Renderer_RenderTarget::RestirGIRadianceA, RD::Renderer_RenderTarget::RestirGIRadianceB,
					RD::ImageAccess::ComputeRead, RD::ImageAccess::ComputeRead, false)
				.HistoryResource(RD::Renderer_RenderTarget::RestirGIAuxA, RD::Renderer_RenderTarget::RestirGIAuxB,
					RD::ImageAccess::ComputeRead, RD::ImageAccess::ComputeRead, false)

				.WriteResource(
					RD::Renderer_RenderTarget::RTGIRadiance,
					RD::ImageAccess::ComputeWrite,
					NRD_INPUT_ACCESS)

				.WriteResource(
					RD::Renderer_RenderTarget::RTGIRadianceSh1,
					RD::ImageAccess::ComputeWrite,
					NRD_INPUT_ACCESS)

				.SetRecord(
					[](RenderPassExecutionContext& ctx, RenderPassDesc& pass)
					{
						auto passScope = ctx.profiler->ProfilePass(
							*ctx.frameCtx, ctx.commandBuffer, RD::Renderer_Pass::RTGISpatial,
							pass.passName, ctx.threadSlot, ctx.scheduleInfo->queue);

						const uint64_t frameIndex = static_cast<uint64_t>(ctx.frameState->GetTemporalIndex());

						const auto sampleSlots = TemporalHistory::GetRestirGISampleSlots(frameIndex);
						const auto radianceSlots = TemporalHistory::GetRestirGIRadianceSlots(frameIndex);
						const auto auxSlots = TemporalHistory::GetRestirGIAuxSlots(frameIndex);

						const auto& depth = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::DepthResolved);
						const auto& normalMetal = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::GBufferNormalMaterial);
						const auto& viewNormals = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::ViewNormals);

						const auto& currentSample = ctx.imageTable->GetRenderTarget(sampleSlots.write);
						const auto& currentRadiance = ctx.imageTable->GetRenderTarget(radianceSlots.write);
						const auto& currentAux = ctx.imageTable->GetRenderTarget(auxSlots.write);

						const auto& radianceSh0 = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::RTGIRadiance);
						const auto& radianceSh1 = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::RTGIRadianceSh1);

						const auto nearestClamp = ctx.imageTable->GetSampler(RD::Renderer_Sampler::NearestClamp);

						const auto& tracePush = ctx.profiler->rtgiPush;
						RTGISpatialPush push = ctx.profiler->rtgiSpatialPush;
						push.halfResSize = tracePush.halfResSize;
						push.halfResTexel = tracePush.halfResTexel;
						push.rayTMin = tracePush.shadow.rayTMin;
						push.rayBias = tracePush.shadow.rayBias;
						push.normalBias = tracePush.shadow.normalBias;
						push.hilbertLutID = tracePush.hilbertLutID;
						push.flags = tracePush.flags;

						pass.scope = ComputeScope{ { radianceSh0.Width(), radianceSh0.Height() }, WORKGROUP_8x8 };
						auto& pso = std::get<ComputeScope>(pass.scope);

						pso.SetPush(push);

						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_1, depth, nearestClamp,
							UINT32_MAX, RD::ImageAccess::DepthRead);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_2, normalMetal, nearestClamp);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_3, viewNormals, nearestClamp);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_4, currentSample, nearestClamp);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_5, currentRadiance, nearestClamp);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_6, currentAux, nearestClamp);

						pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_1, radianceSh0);
						pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_2, radianceSh1);

						pso.DispatchComputePass(ctx.commandBuffer, ctx.Pipe(RP::RTGISpatial), pass.pushWriter);
					});
		});
}