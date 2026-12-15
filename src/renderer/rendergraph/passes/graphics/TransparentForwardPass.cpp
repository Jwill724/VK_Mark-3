#include "pch.h"

#include "../../RenderPasses.h"
#include "../../scopes/GraphicsScope.h"
#include "../../RenderGraph.h"
#include "../../RenderGraphResources.h"
#include "../../../backend/memory/BindlessImageTable.h"
#include "../../../../profiler/Profiler.h"
#include "../../../frame/FrameContext.h"

void RegisterTransparentForwardPass(RenderGraph& graph)
{
	graph.AddPass(
		"Transparent_Forward",
		{ RP::TransparentForward },
		[&](RenderPassBuilder& builder)
		{
			builder
				.SetPhase(RenderPhase::Lighting)

				.SetExecutionCondition(
					[](const RenderPassExecutionContext& ctx)
					{
						return ctx.frameState->InstancesActive();
					})

				.RequireResourceIf(
					RD::Renderer_RenderTarget::DirectionalCSMAtlas,
					RD::ImageAccess::DepthRead,
					[](const RD::RenderStateInfo& state)
					{
						return state.CSMRasterEnabled();
					})

				.ReadResource(
					RD::Renderer_RenderTarget::WorldProbeSpatialCache,
					RD::ImageAccess::Read)

				.RequireResource(
					RD::Renderer_RenderTarget::AtmosphereTransmittance,
					RD::ImageAccess::Read)

				.RequireResource(
					RD::Renderer_RenderTarget::AtmosphereSkyView,
					RD::ImageAccess::Read)

				.RequireResource(
					RD::Renderer_RenderTarget::AtmosphereLighting,
					RD::ImageAccess::Read)

				.RequireResource(
					RD::Renderer_RenderTarget::DepthResolved,
					RD::ImageAccess::DepthRead)

				.ReadResource(
					RD::Renderer_RenderTarget::RefractionColor,
					RD::ImageAccess::Read,
					0,
					VK_REMAINING_MIP_LEVELS)

				.ReadResource(
					RD::Renderer_RenderTarget::Velocity,
					RD::ImageAccess::Read)

				.ReadResource(
					RD::Renderer_RenderTarget::HiZ,
					RD::ImageAccess::MeshShaderRead,
					0,
					VK_REMAINING_MIP_LEVELS)

				.WriteResource(
					RD::Renderer_RenderTarget::TransparentAccumulation,
					RD::ImageAccess::GraphicsColorWrite,
					RD::ImageAccess::ComputeRead)

				.WriteResource(
					RD::Renderer_RenderTarget::TransparentRevealage,
					RD::ImageAccess::GraphicsColorWrite,
					RD::ImageAccess::ComputeRead)

				.WriteResource(
					RD::Renderer_RenderTarget::TransparentVelocityAccum,
					RD::ImageAccess::GraphicsColorWrite,
					RD::ImageAccess::ComputeRead)

				.SetRecord(
					[](RenderPassExecutionContext& ctx, RenderPassDesc& pass)
					{
						auto passScope = ctx.profiler->ProfilePass(
							*ctx.frameCtx,
							ctx.commandBuffer,
							RD::Renderer_Pass::TransparentForward,
							pass.passName);

						pass.scope = GraphicsScope{};
						auto& pso = std::get<GraphicsScope>(pass.scope);
						const auto& frameCtx = ctx.frameCtx;

						VkCommandBuffer cmd = ctx.commandBuffer;

						const auto indirectCountBuffer =
							frameCtx->GetGPUBuffer(RD::Renderer_Buffer::IndirectDrawCounts).m_buffer;
						const auto taskDispatchBuffer =
							frameCtx->GetGPUBuffer(RD::Renderer_Buffer::TaskDispatch).m_buffer;

						const auto& depthResolved = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::DepthResolved);
						const auto& transparentAccum = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::TransparentAccumulation);
						const auto& transparentReveal = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::TransparentRevealage);
						const auto& transparentVelocityAccum = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::TransparentVelocityAccum);
						const auto& probeCache = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::WorldProbeSpatialCache);
						const auto nearestClampSampler = ctx.imageTable->GetSampler(RD::Renderer_Sampler::NearestClamp);
						const auto linearClampSampler = ctx.imageTable->GetSampler(RD::Renderer_Sampler::LinearClamp);
						const auto linearLodClampSampler = ctx.imageTable->GetSampler(RD::Renderer_Sampler::LinearLodClamp);
						const auto& refractionColor = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::RefractionColor);
						const auto& velocity = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::Velocity);
						const auto& hiZ = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::HiZ);
						const auto hiZSampler = ctx.imageTable->GetSampler(RD::Renderer_Sampler::HiZ);

						AttachmentDesc tAccumAttach{};
						tAccumAttach.imageView = transparentAccum.m_imageView;
						tAccumAttach.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
						tAccumAttach.SetColor({ 0.0f });

						AttachmentDesc tRevealAttach{};
						tRevealAttach.imageView = transparentReveal.m_imageView;
						tRevealAttach.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
						tRevealAttach.SetColor({ 1.0f, 1.0f, 1.0f, 1.0f });

						AttachmentDesc tVelocityAccumAttach{};
						tVelocityAccumAttach.imageView = transparentVelocityAccum.m_imageView;
						tVelocityAccumAttach.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
						tVelocityAccumAttach.SetColor({ 0.0f });

						AttachmentDesc depthAttach{};
						depthAttach.imageView = depthResolved.m_imageView;
						depthAttach.imageLayout = VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL;
						depthAttach.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
						depthAttach.storeOp = VK_ATTACHMENT_STORE_OP_NONE;
						depthAttach.SetDepth(0);

						pso.UpdateRenderInfo({ depthResolved.Width(), depthResolved.Height() }, // All images are the same size as renderer drawExtent
							{ tAccumAttach, tRevealAttach, tVelocityAccumAttach, depthAttach });

						const auto& forward = ctx.profiler->forwardPush;
						const auto& reflect = ctx.profiler->reflectPush;

						TransparentForwardPush push{};
						push.shadow = ctx.profiler->rtShadowPush.shadow;
						push.specularID = forward.specularID;
						push.brdfID = forward.brdfID;
						push.skyboxID = reflect.skyboxID;
						push.shadowSTBNID = forward.shadowSTBNID;
						push.flashlightShadowMapID = forward.flashlightShadowMapID;
						push.flashlightCookieTexID = forward.flashlightCookieTexID;
						push.maxReflectLights = reflect.maxReflectLights;
						push.flags = ctx.frameState->RTInstancesActive() ? TRANSPARENT_FLAG_RAY_TRACING : 0u;
						push.ambientScale = reflect.ambientScale;
						push.shadowSkipThreshold = reflect.shadowSkipThreshold;
						push.oitDepthScale = forward.oitDepthScale;
						push.giIntensity = forward.giIntensity;
						push.refractionMaxLod = float(refractionColor.m_mipLevels - 1u);

						pso.SetPush(push);

						pso.BeginRendering(cmd);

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
							refractionColor,
							linearLodClampSampler);

						pso.BindReadImage(
							pass.pushWriter,
							RD::PUSH_BINDING_READ_3,
							velocity,
							nearestClampSampler);

						pso.BindReadImage(
							pass.pushWriter,
							RD::PUSH_BINDING_READ_4,
							hiZ,
							hiZSampler,
							VK_REMAINING_MIP_LEVELS,
							RD::ImageAccess::MeshShaderRead);

						pso.BindReadImage(
							pass.pushWriter,
							RD::PUSH_BINDING_READ_10,
							probeCache,
							linearClampSampler);

						pso.DrawMeshTasksIndirectCount(
							cmd,
							RD::VIS_SLOT_TRANSPARENT,
							taskDispatchBuffer,
							indirectCountBuffer,
							ctx.Pipe(RP::TransparentForward),
							pass.pushWriter);

						pso.EndRendering(cmd);
					});
		});
}
