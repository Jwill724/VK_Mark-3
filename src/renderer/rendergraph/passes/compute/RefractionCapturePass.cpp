#include "pch.h"

#include "../../RenderPasses.h"
#include "../../../rendergraph/RenderGraphBuilder.h"
#include "../../scopes/ComputeScope.h"
#include "../../../backend/ImageUtils.h"
#include "../../RenderGraph.h"
#include "../../RenderGraphResources.h"
#include "../../../backend/memory/BindlessImageTable.h"
#include "../../../../profiler/Profiler.h"

namespace I = ImageUtils;

// Opaque lighting + sky copied into a blurred mip chain before the transparent pass, so transmissive
// surfaces can sample what is behind them along the refracted ray. Mip = roughness blur.
void RegisterRefractionCapturePass(RenderGraph& graph)
{
	graph.AddPass(
		"Refraction_Capture",
		{ RP::RefractionCapture, RP::RefractionDownsample },
		[&](RenderPassBuilder& builder)
		{
			builder
				.SetPhase(RenderPhase::Lighting)

				.SetExecutionCondition(
					[](const RenderPassExecutionContext& ctx)
					{
						return ctx.frameState->InstancesActive() &&
							ctx.frameState->TransparentRefractionEnabled();
					})

				.ReadResource(
					RD::Renderer_RenderTarget::HDRScene,
					RD::ImageAccess::ComputeRead)

				.ReadResource(
					RD::Renderer_RenderTarget::AtmosphereHDR,
					RD::ImageAccess::ComputeRead)

				.ReadResource(
					RD::Renderer_RenderTarget::DepthResolved,
					RD::ImageAccess::DepthRead)

				.InternalResource(
					RD::Renderer_RenderTarget::RefractionColor,
					RD::ImageAccess::Write,
					RD::ImageAccess::Read,
					0,
					VK_REMAINING_MIP_LEVELS)

				.SetRecord(
					[&graph](RenderPassExecutionContext& ctx, RenderPassDesc& pass)
					{
						auto passScope = ctx.profiler->ProfilePass(
							*ctx.frameCtx,
							ctx.commandBuffer,
							RD::Renderer_Pass::RefractionCapture,
							pass.passName);

						VkCommandBuffer cmd = ctx.commandBuffer;

						const auto& refraction = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::RefractionColor);
						const auto& hdrScene = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::HDRScene);
						const auto& atmosphereHDR = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::AtmosphereHDR);
						const auto& depth = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::DepthResolved);

						const auto nearestClamp = ctx.imageTable->GetSampler(RD::Renderer_Sampler::NearestClamp);
						const auto linearClamp = ctx.imageTable->GetSampler(RD::Renderer_Sampler::LinearClamp);

						pass.scope = ComputeScope{ graph.GetRenderExtent(), WORKGROUP_8x8 };
						auto& pso = std::get<ComputeScope>(pass.scope);

						Extents2D dstExtent = { refraction.Width(), refraction.Height() };

						// mip 0: opaque where there is geometry, sky elsewhere
						RefractionPush capturePush{};
						capturePush.srcTexelSize = { 1.0f / float(dstExtent.Width()), 1.0f / float(dstExtent.Height()) };
						capturePush.dstRes = { dstExtent.Width(), dstExtent.Height() };
						pso.SetPush(capturePush);

						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_1, hdrScene, nearestClamp,
							UINT32_MAX, RD::ImageAccess::ComputeRead);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_2, atmosphereHDR, nearestClamp,
							UINT32_MAX, RD::ImageAccess::ComputeRead);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_3, depth, nearestClamp,
							UINT32_MAX, RD::ImageAccess::DepthRead);
						pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_1, refraction, 0u);

						pso.UpdateExtent(dstExtent);
						pso.DispatchComputePass(cmd, ctx.Pipe(RP::RefractionCapture), pass.pushWriter);

						I::TransitionLayout(cmd, refraction, RD::ImageAccess::Write, RD::ImageAccess::Read, 0u, 1u);

						// mips 1..N: 4 bilinear taps = 4x4 tent per level
						const uint32_t mipCount = refraction.m_mipLevels;

						for (uint32_t mip = 1u; mip < mipCount; ++mip)
						{
							const Extents2D srcExtent = dstExtent;

							dstExtent.Width() = std::max(1u, dstExtent.Width() >> 1);
							dstExtent.Height() = std::max(1u, dstExtent.Height() >> 1);

							RefractionPush downsamplePush{};
							downsamplePush.srcTexelSize = { 1.0f / float(srcExtent.Width()), 1.0f / float(srcExtent.Height()) };
							downsamplePush.dstRes = { dstExtent.Width(), dstExtent.Height() };
							pso.SetPush(downsamplePush);

							pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_1, refraction, linearClamp, mip - 1u);
							pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_1, refraction, mip);

							pso.UpdateExtent(dstExtent);
							pso.DispatchComputePass(cmd, ctx.Pipe(RP::RefractionDownsample), pass.pushWriter);

							I::TransitionLayout(cmd, refraction, RD::ImageAccess::Write, RD::ImageAccess::Read, mip, 1u);
						}
					});
		});
}
