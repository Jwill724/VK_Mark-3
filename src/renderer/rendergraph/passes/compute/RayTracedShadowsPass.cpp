#include "pch.h"

#include "../../RenderPasses.h"
#include "../../../rendergraph/RenderGraphBuilder.h"
#include "../../scopes/ComputeScope.h"
#include "../../../backend/nrd/NRDContext.h"
#include "../../../backend/memory/BindlessImageTable.h"
#include "../../RenderGraph.h"
#include "../../RenderGraphResources.h"
#include "../../../../profiler/Profiler.h"
#include "../../../backend/ImageUtils.h"
#include "../../../frame/FrameContext.h"
#include "../../../backend/BufferBarriers.h"

namespace B = BufferBarriers;
namespace I = ImageUtils;

// RT sun shadows: NRD prep -> base ray per pixel (8x8 tile classification) ->
// penumbra tile list -> indirect refine with more rays in penumbra tiles.
// Output: RTShadowPenumbra + RTShadowTranslucency for SIGMA_SHADOW_TRANSLUCENCY.
void RegisterRTShadowsPass(RenderGraph& graph)
{
	graph.AddPass(
		"RT_Shadows",
		{ RP::NRDPrepare, RP::RTShadowBase, RP::RTShadowTiles, RP::RTRayArgs, RP::RTShadowRefine },
		[&](RenderPassBuilder& builder)
		{
			builder
				.RunOnAsyncCompute()

				.SetExecutionCondition(
					[](const RenderPassExecutionContext& ctx)
					{
						return
							ctx.NRDShadow != nullptr && ctx.NRDShadow->IsValid() &&
							ctx.frameState->IsNRDActive() &&
							ctx.frameState->RTShadowsEnabled();
					})

				.ReadResource(RD::Renderer_RenderTarget::DepthResolved, RD::ImageAccess::DepthRead)
				.ReadResource(RD::Renderer_RenderTarget::GBufferAlbedoRough, RD::ImageAccess::Read)
				.ReadResource(RD::Renderer_RenderTarget::GBufferNormalMaterial, RD::ImageAccess::Read)
				.ReadResource(RD::Renderer_RenderTarget::ViewNormals, RD::ImageAccess::Read)
				.ReadResource(RD::Renderer_RenderTarget::Velocity, RD::ImageAccess::Read)

				.InternalResource(RD::Renderer_RenderTarget::RTShadowTileMask, RD::ImageAccess::ComputeWrite, RD::ImageAccess::ComputeRead)

				.WriteResource(RD::Renderer_RenderTarget::RTShadowPenumbra,
					RD::ImageAccess::ComputeWrite, NRD_INPUT_ACCESS)
				.WriteResource(RD::Renderer_RenderTarget::RTShadowTranslucency,
					RD::ImageAccess::ComputeWrite, NRD_INPUT_ACCESS)

				.WriteResource(RD::Renderer_RenderTarget::NRDShadowNormalRoughness,
					RD::ImageAccess::ComputeWrite, NRD_INPUT_ACCESS)
				.WriteResource(RD::Renderer_RenderTarget::NRDShadowViewZ,
					RD::ImageAccess::ComputeWrite, NRD_INPUT_ACCESS)

				.SetRecord(
					[&graph](RenderPassExecutionContext& ctx, RenderPassDesc& pass)
					{
						auto passScope = ctx.profiler->ProfilePass(
							*ctx.frameCtx,
							ctx.commandBuffer,
							RD::Renderer_Pass::RTShadows,
							pass.passName,
							ctx.threadSlot,
							ctx.scheduleInfo->queue);

						VkCommandBuffer cmd = ctx.commandBuffer;

						pass.scope = ComputeScope{ graph.GetRenderExtent(), WORKGROUP_8x8 };
						auto& pso = std::get<ComputeScope>(pass.scope);

						const auto& indirectArgs = ctx.frameCtx->GetGPUBuffer(RD::Renderer_Buffer::DispatchIndirectArgs);
						const auto& rtRayList = ctx.frameCtx->GetGPUBuffer(RD::Renderer_Buffer::RTRayList);

						const auto& depth = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::DepthResolved);
						const auto& viewNormals = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::ViewNormals);
						const auto& albedoRough = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::GBufferAlbedoRough);
						const auto& normalMaterial = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::GBufferNormalMaterial);
						const auto& velocity = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::Velocity);
						const auto& penumbra = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::RTShadowPenumbra);
						const auto& translucency = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::RTShadowTranslucency);
						const auto& tileMask = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::RTShadowTileMask);

						const auto nearestClamp = ctx.imageTable->GetSampler(RD::Renderer_Sampler::NearestClamp);

						const auto& drawExtent = graph.GetRenderExtent();

						const Extents2D tileExtent = {
							(drawExtent.Width() + 7u) / 8u,
							(drawExtent.Height() + 7u) / 8u };

						// =========
						// NRD Prep
						// =========

						NRDPush shadowPrepPush = ctx.profiler->nrdShadowPush;
						shadowPrepPush.geometricNormals = 1u;

						pso.SetPush(shadowPrepPush);

						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_1, depth, nearestClamp,
							UINT32_MAX, RD::ImageAccess::DepthRead);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_2, normalMaterial, nearestClamp);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_3, albedoRough, nearestClamp);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_4, velocity, nearestClamp);

						pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_1,
							ctx.imageTable->GetStaticTexture(RD::Renderer_Texture::DummyVelocity));

						pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_2,
							ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::NRDShadowNormalRoughness));
						pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_3,
							ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::NRDShadowViewZ));

						pso.DispatchComputePass(cmd, ctx.Pipe(RP::NRDPrepare), pass.pushWriter);

						// ===========================================
						// Base: one ray per pixel, 8x8 tile classify
						// ===========================================

						pso.SetPush(ctx.profiler->rtShadowPush);

						pso.UpdateExtent(drawExtent);
						pso.UpdateWorkgroups(WORKGROUP_8x8);

						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_1, depth, nearestClamp,
							UINT32_MAX, RD::ImageAccess::DepthRead);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_2, viewNormals, nearestClamp);

						pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_1, penumbra);
						pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_2, translucency);
						pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_3, tileMask);

						pso.DispatchComputePass(cmd, ctx.Pipe(RP::RTShadowBase), pass.pushWriter);

						I::TransitionLayoutCompute(cmd, tileMask, RD::ImageAccess::ComputeWrite, RD::ImageAccess::ComputeRead);

						// ======================================================
						// Tiles: penumbra tiles and their neighbours -> ray list
						// ======================================================

						pso.UpdateExtent(tileExtent);
						pso.UpdateWorkgroups(WORKGROUP_8x8);

						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_1, tileMask, nearestClamp);

						pso.DispatchComputePass(cmd, ctx.Pipe(RP::RTShadowTiles), pass.pushWriter);

						B::ComputeWriteToRW(cmd, rtRayList);

						// ======================================
						// Indirect args: one group per tile
						// ======================================

						pso.SetPush(RTArgsPush{
							RD::RT_RAY_SLOT_SHADOW,
							RD::INDIRECT_DISPATCH_SLOT_SHADOW_RAYS,
							1u,
							ctx.profiler->rtShadowPush.rayCapacity });

						pso.UpdateWorkgroups(WORKGROUP_1, true);
						pso.DispatchComputePass(cmd, ctx.Pipe(RP::RTRayArgs), pass.pushWriter);

						B::ComputeWriteToIndirectRead(cmd, indirectArgs);
						B::ComputeWriteToRead(cmd, rtRayList);

						// ==========================================================
						// Refine: penumbra rays per pixel, overwrites base results
						// ==========================================================

						// Refine reads the base result of its own pixel and overwrites it.
						I::TransitionLayoutCompute(cmd, penumbra, RD::ImageAccess::ComputeWrite, RD::ImageAccess::ComputeReadStorage);
						I::TransitionLayoutCompute(cmd, penumbra, RD::ImageAccess::ComputeWrite, RD::ImageAccess::ComputeWrite);
						I::TransitionLayoutCompute(cmd, translucency, RD::ImageAccess::ComputeWrite, RD::ImageAccess::ComputeReadStorage);
						I::TransitionLayoutCompute(cmd, translucency, RD::ImageAccess::ComputeWrite, RD::ImageAccess::ComputeWrite);

						pso.SetPush(ctx.profiler->rtShadowPush);

						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_1, depth, nearestClamp,
							UINT32_MAX, RD::ImageAccess::DepthRead);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_2, viewNormals, nearestClamp);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_3, tileMask, nearestClamp);

						pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_1, penumbra);
						pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_2, translucency);

						pso.SetIndirect(indirectArgs.m_buffer, RD::DISPATCH_SHADOW_RAYS_OFFSET_BYTES);

						pso.DispatchComputePass(cmd, ctx.Pipe(RP::RTShadowRefine), pass.pushWriter);
					});
		});
}
