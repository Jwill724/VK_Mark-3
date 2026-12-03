#include "pch.h"

#include "../../RenderPasses.h"
#include "../../../rendergraph/RenderGraphBuilder.h"
#include "../../scopes/ComputeScope.h"
#include "../../../backend/nrd/NRDContext.h"
#include "../../../backend/memory/BindlessImageTable.h"
#include "../../RenderGraph.h"
#include "../../RenderGraphResources.h"
#include "../../../../profiler/Profiler.h"
#include "../../../frame/FrameContext.h"

void RegisterNRDPreparePass(RenderGraph& graph)
{
	graph.AddPass(
		"NRD_Prepare",
		{ RP::NRDPrepare },
		[&](RenderPassBuilder& builder)
		{
			builder
				.RunOnAsyncCompute()

				.SetExecutionCondition(
					[](const RenderPassExecutionContext& ctx)
					{
						return ctx.NRDReflect != nullptr && ctx.NRDReflect->IsActive();
					})

				.ReadResource(RD::Renderer_RenderTarget::DepthResolved, RD::ImageAccess::DepthRead)
				.ReadResource(RD::Renderer_RenderTarget::GBufferAlbedoRough, RD::ImageAccess::Read)
				.ReadResource(RD::Renderer_RenderTarget::GBufferNormalMaterial, RD::ImageAccess::Read)
				.ReadResource(RD::Renderer_RenderTarget::Velocity, RD::ImageAccess::Read)

				.WriteResource(RD::Renderer_RenderTarget::NRDMotion,
					RD::ImageAccess::ComputeWrite, NRD_INPUT_ACCESS)
				.WriteResource(RD::Renderer_RenderTarget::NRDNormalRoughness,
					RD::ImageAccess::ComputeWrite, NRD_INPUT_ACCESS)
				.WriteResource(RD::Renderer_RenderTarget::NRDViewZ,
					RD::ImageAccess::ComputeWrite, NRD_INPUT_ACCESS)

				.SetRecord(
					[&graph](RenderPassExecutionContext& ctx, RenderPassDesc& pass)
					{
						auto passScope = ctx.profiler->ProfilePass(
							*ctx.frameCtx,
							ctx.commandBuffer,
							RD::Renderer_Pass::NRDPrepare,
							pass.passName,
							ctx.threadSlot,
							ctx.scheduleInfo->queue);

						const auto& drawExtent = graph.GetRenderExtent();
						const Extents2D halfExtent = {
							(drawExtent.Width() + 1u) / 2u,
							(drawExtent.Height() + 1u) / 2u };

						pass.scope = ComputeScope{ {halfExtent}, WORKGROUP_8x8 };
						auto& pso = std::get<ComputeScope>(pass.scope);

						const auto& depth = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::DepthResolved);
						const auto& albedoRough = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::GBufferAlbedoRough);
						const auto& normalMaterial = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::GBufferNormalMaterial);
						const auto& velocity = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::Velocity);

						const auto nearestClamp = ctx.imageTable->GetSampler(RD::Renderer_Sampler::NearestClamp);

						pso.SetPush(ctx.profiler->nrdReflectPush);

						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_1, depth, nearestClamp,
							UINT32_MAX, RD::ImageAccess::DepthRead);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_2, normalMaterial, nearestClamp);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_3, albedoRough, nearestClamp);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_4, velocity, nearestClamp);

						pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_1,
							ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::NRDMotion));
						pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_2,
							ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::NRDNormalRoughness));
						pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_3,
							ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::NRDViewZ));

						pso.DispatchComputePass(ctx.commandBuffer, ctx.Pipe(RP::NRDPrepare), pass.pushWriter);
					});
		});
}