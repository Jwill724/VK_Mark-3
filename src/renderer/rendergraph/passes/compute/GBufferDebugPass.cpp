#include "pch.h"

#include "../../RenderPasses.h"
#include "../../../rendergraph/RenderGraphBuilder.h"
#include "../../scopes/ComputeScope.h"
#include "../../RenderGraph.h"
#include "../../RenderGraphResources.h"
#include "../../../backend/memory/BindlessImageTable.h"
#include "../../../../profiler/Profiler.h"

// Runs after Final_Composite and overwrites Tonemap. Fast-path views see a stripped frame;
// lit views (RD::DBG_CAPS_LIT_FRAME) see the full pipeline, so RT/NRD targets below are current.
// TAA-resolved views (RD::DBG_CAPS_TEMPORAL_RESOLVE) never reach this pass: opaque lighting
// writes them and Final_Composite tonemaps the TAA output.
void RegisterGBufferDebugPass(RenderGraph& graph)
{
	graph.AddPass(
		"GBuffer_Debug",
		{ RP::GBufferDebug },
		[&](RenderPassBuilder& builder)
		{
			builder
				.SetPhase(RenderPhase::PostProcess)

				.SetExecutionCondition(
					[](const RenderPassExecutionContext& ctx)
					{
						return
							ctx.frameState->InstancesActive() &&
							ctx.frameState->IsShadedOverlayOn() &&
							!ctx.frameState->IsShadedOverlayTemporal();
					})

				.ReadResource(RD::Renderer_RenderTarget::DepthResolved,
					RD::ImageAccess::DepthRead)
				.ReadResource(RD::Renderer_RenderTarget::GBufferAlbedoRough,
					RD::ImageAccess::Read)
				.ReadResource(RD::Renderer_RenderTarget::GBufferNormalMaterial,
					RD::ImageAccess::Read)
				.ReadResource(RD::Renderer_RenderTarget::ViewNormals,
					RD::ImageAccess::Read)
				.ReadResource(RD::Renderer_RenderTarget::Visibility,
					RD::ImageAccess::Read)
				.ReadResource(RD::Renderer_RenderTarget::SSContactShadows,
					RD::ImageAccess::Read)

				// Lit-frame views, sampled bindless.
				.ReadResource(RD::Renderer_RenderTarget::Velocity,
					RD::ImageAccess::ComputeRead)
				.ReadResource(RD::Renderer_RenderTarget::GIShadowMap,
					RD::ImageAccess::ComputeRead)
				.ReadResource(RD::Renderer_RenderTarget::RTGIDenoised,
					RD::ImageAccess::ComputeRead)
				.ReadResource(RD::Renderer_RenderTarget::RTGIDenoisedSh1,
					RD::ImageAccess::ComputeRead)
				.ReadResource(RD::Renderer_RenderTarget::RTGIRadiance,
					RD::ImageAccess::ComputeRead)
				.ReadResource(RD::Renderer_RenderTarget::RTGIRadianceSh1,
					RD::ImageAccess::ComputeRead)
				.ReadResource(RD::Renderer_RenderTarget::RTReflectDenoised,
					RD::ImageAccess::ComputeRead)

				// This frame's reservoirs (write slot after RTGI_Trace / RTGI_Spatial).
				.HistoryResource(RD::Renderer_RenderTarget::RestirGIRadianceA, RD::Renderer_RenderTarget::RestirGIRadianceB,
					RD::ImageAccess::ComputeRead, RD::ImageAccess::ComputeRead, false)
				.HistoryResource(RD::Renderer_RenderTarget::RestirGIAuxA, RD::Renderer_RenderTarget::RestirGIAuxB,
					RD::ImageAccess::ComputeRead, RD::ImageAccess::ComputeRead, false)

				.WriteResource(
					RD::Renderer_RenderTarget::Tonemap,
					RD::ImageAccess::Write,
					RD::ImageAccess::Read)

				.SetRecord(
					[&graph](RenderPassExecutionContext& ctx, RenderPassDesc& pass)
					{
						pass.scope = ComputeScope{ { graph.GetDisplayExtent() }, WORKGROUP_8x8 };
						auto& pso = std::get<ComputeScope>(pass.scope);

						const uint64_t frameIndex = static_cast<uint64_t>(ctx.frameState->GetTemporalIndex());
						const auto restirRadianceSlots = TemporalHistory::GetRestirGIRadianceSlots(frameIndex);
						const auto restirAuxSlots = TemporalHistory::GetRestirGIAuxSlots(frameIndex);

						DebugViewPush push = ctx.profiler->debugViewPush;
						push.halfTexel = ctx.profiler->forwardPush.halfTexel;
						push.giIntensity = ctx.profiler->forwardPush.giIntensity;
						push.brdfID = ctx.profiler->forwardPush.brdfID;
						push.restirRadianceID = ctx.imageTable->GetRenderTargetCombinedID(restirRadianceSlots.write);
						push.restirAuxID = ctx.imageTable->GetRenderTargetCombinedID(restirAuxSlots.write);

						pso.SetPush(push);

						const auto& albedoRough = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::GBufferAlbedoRough);
						const auto& normalMat = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::GBufferNormalMaterial);
						const auto& depthResolved = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::DepthResolved);
						const auto& tonemap = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::Tonemap);
						const auto& visibility = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::Visibility);
						const auto& contactShadows = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::SSContactShadows);
						const auto nearestClampSampler = ctx.imageTable->GetSampler(RD::Renderer_Sampler::NearestClamp);

						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_1, visibility, nearestClampSampler);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_2, albedoRough, nearestClampSampler);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_3, normalMat, nearestClampSampler);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_4, depthResolved, nearestClampSampler, UINT32_MAX, RD::ImageAccess::DepthRead);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_5, contactShadows, nearestClampSampler);

						pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_1, tonemap);

						pso.DispatchComputePass(
							ctx.commandBuffer,
							ctx.Pipe(RP::GBufferDebug),
							pass.pushWriter);
					});
		});
}
