#include "pch.h"

#include "../../RenderPasses.h"
#include "../../scopes/GraphicsScope.h"
#include "../../scopes/ComputeScope.h"
#include "../../RenderGraph.h"
#include "../../RenderGraphResources.h"
#include "../../../backend/ImageUtils.h"
#include "../../../backend/memory/BindlessImageTable.h"
#include "../../../../profiler/Profiler.h"
#include "../../../frame/FrameContext.h"
#include "../../../scene/Scene.h"
#include "EngineTypes.h"

namespace I = ImageUtils;

struct alignas(16) VolShadowHZBPush
{
	uint32_t mipLevel = 0u;
	uint32_t pad0[3]{};
};

static bool VolumetricShadowPassActive(const RenderPassExecutionContext& ctx)
{
	return ctx.frameState->VolumetricFogActive();
}

static void RecordVolumetricShadowDraw(
	RenderPassExecutionContext& ctx,
	RenderPassDesc& pass,
	uint32_t slot,
	RD::Renderer_Pipeline pipelineID,
	VkAttachmentLoadOp depthLoadOp)
{
	pass.scope = GraphicsScope{};
	auto& pso = std::get<GraphicsScope>(pass.scope);

	const auto& frameCtx = ctx.frameCtx;
	VkCommandBuffer cmd = ctx.commandBuffer;

	const auto& volShadow = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::VolumetricShadowMap);

	AttachmentDesc depth{};
	depth.imageView = volShadow.m_imageView;
	depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
	depth.loadOp = depthLoadOp;
	depth.SetDepth(1);

	pso.UpdateRenderInfo(
		{ volShadow.Width(), volShadow.Height() },
		{ depth });

	const auto indirectCountBuffer =
		frameCtx->GetGPUBuffer(RD::Renderer_Buffer::IndirectDrawCounts).m_buffer;
	const auto taskDispatchBuffer =
		frameCtx->GetGPUBuffer(RD::Renderer_Buffer::TaskDispatch).m_buffer;

	pso.BeginRendering(cmd);

	DepthTaskPush push{};
	push.viewproj = ctx.scene->GetVolumetricShadowInfo().cascadeVP;
	push.eye = glm::vec4(glm::vec3(ctx.scene->GetSceneData().sunlightDirection), 0.0f);
	push.slot = slot;

	pso.SetPush(push);

	pso.DrawMeshTasksIndirectCount(
		cmd,
		slot,
		taskDispatchBuffer,
		indirectCountBuffer,
		ctx.Pipe(pipelineID),
		pass.pushWriter);

	pso.EndRendering(cmd);
}

static void RecordVolumetricShadowHZB(
	RenderPassExecutionContext& ctx,
	RenderPassDesc& pass)
{
	VkCommandBuffer cmd = ctx.commandBuffer;

	const auto& volShadow = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::VolumetricShadowMap);
	const auto& hzb = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::VolumetricShadowHZB);
	const auto& dummy = ctx.imageTable->GetStaticTexture(RD::Renderer_Texture::Dummy);
	const auto nearestSampler = ctx.imageTable->GetSampler(RD::Renderer_Sampler::NearestClamp);

	Extents2D dstExtent = { hzb.Width(), hzb.Height() };

	pass.scope = ComputeScope{ dstExtent, WORKGROUP_8x8 };
	auto& pso = std::get<ComputeScope>(pass.scope);

	for (uint32_t mip = 0; mip < hzb.m_mipLevels; ++mip)
	{
		pso.BindReadImage(
			pass.pushWriter,
			RD::PUSH_BINDING_READ_1,
			volShadow,
			nearestSampler,
			UINT32_MAX,
			RD::ImageAccess::DepthRead);

		if (mip > 0)
		{
			pso.BindReadImage(
				pass.pushWriter,
				RD::PUSH_BINDING_READ_2,
				hzb,
				nearestSampler,
				mip - 1);
		}
		else
		{
			pso.BindReadImage(
				pass.pushWriter,
				RD::PUSH_BINDING_READ_2,
				dummy,
				nearestSampler);
		}

		pso.BindWriteImage(
			pass.pushWriter,
			RD::PUSH_BINDING_WRITE_1,
			hzb,
			mip);

		VolShadowHZBPush push{};
		push.mipLevel = mip;
		pso.SetPush(push);

		pso.UpdateExtent(dstExtent);

		pso.DispatchComputePass(
			cmd,
			ctx.Pipe(RP::VolumetricShadowHiZBuild),
			pass.pushWriter);

		I::TransitionLayout(
			cmd,
			hzb,
			RD::ImageAccess::Write,
			RD::ImageAccess::Read,
			mip,
			1);

		dstExtent.Width() = std::max(1u, dstExtent.Width() >> 1);
		dstExtent.Height() = std::max(1u, dstExtent.Height() >> 1);
	}
}

void RegisterVolumetricShadowMapPass(RenderGraph& graph)
{
	// Opaque casters: no fragment shader, early-Z, clears the map.
	graph.AddPass(
		"Volumetric_Shadow_Opaque",
		{ RP::ShadowMeshOpaqueD16 },
		[&](RenderPassBuilder& builder)
		{
			builder
				.SetPhase(RenderPhase::AsyncWindow)

				.SetExecutionCondition(VolumetricShadowPassActive)

				.WriteResource(
					RD::Renderer_RenderTarget::VolumetricShadowMap,
					RD::ImageAccess::GraphicsDepthWrite,
					RD::ImageAccess::DepthRead)

				.SetRecord(
					[](RenderPassExecutionContext& ctx, RenderPassDesc& pass)
					{
						if (!ctx.frameState->VolumetricShadowRefresh()) return;

						auto passScope = ctx.profiler->ProfilePass(
							*ctx.frameCtx,
							ctx.commandBuffer,
							RD::Renderer_Pass::VolumetricShadowMap,
							pass.passName);

						RecordVolumetricShadowDraw(
							ctx,
							pass,
							RD::VIS_SLOT_VOLUMETRIC,
							RP::ShadowMeshOpaqueD16,
							VK_ATTACHMENT_LOAD_OP_CLEAR);
					});
		});

	// Max-depth pyramid of the opaque map, used to cull masked casters.
	graph.AddPass(
		"Volumetric_Shadow_HZB",
		{ RP::VolumetricShadowHiZBuild },
		[&](RenderPassBuilder& builder)
		{
			builder
				.SetPhase(RenderPhase::AsyncWindow)

				.SetExecutionCondition(VolumetricShadowPassActive)

				.ReadResource(
					RD::Renderer_RenderTarget::VolumetricShadowMap,
					RD::ImageAccess::DepthRead)

				.InternalResource(
					RD::Renderer_RenderTarget::VolumetricShadowHZB,
					RD::ImageAccess::Write,
					RD::ImageAccess::Read,
					0,
					VK_REMAINING_MIP_LEVELS)

				.SetRecord(
					[](RenderPassExecutionContext& ctx, RenderPassDesc& pass)
					{
						if (!ctx.frameState->VolumetricShadowRefresh())
						{
							const auto& hzb = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::VolumetricShadowHZB);

							I::TransitionLayout(
								ctx.commandBuffer,
								hzb,
								RD::ImageAccess::Write,
								RD::ImageAccess::Read,
								0,
								hzb.m_mipLevels);
							return;
						}

						auto passScope = ctx.profiler->ProfilePass(
							*ctx.frameCtx,
							ctx.commandBuffer,
							RD::Renderer_Pass::VolumetricShadowHZB,
							pass.passName);

						RecordVolumetricShadowHZB(ctx, pass);
					});
		});

	// Masked casters: loads the opaque depth, task stage culls against the HZB.
	graph.AddPass(
		"Volumetric_Shadow_Masked",
		{ RP::ShadowMeshMaskedD16 },
		[&](RenderPassBuilder& builder)
		{
			builder
				.SetPhase(RenderPhase::AsyncWindow)

				.SetExecutionCondition(VolumetricShadowPassActive)

				.ReadResource(
					RD::Renderer_RenderTarget::VolumetricShadowHZB,
					RD::ImageAccess::MeshShaderRead,
					0,
					VK_REMAINING_MIP_LEVELS)

				.WriteResource(
					RD::Renderer_RenderTarget::VolumetricShadowMap,
					RD::ImageAccess::GraphicsDepthWrite,
					RD::ImageAccess::DepthRead)

				.SetRecord(
					[](RenderPassExecutionContext& ctx, RenderPassDesc& pass)
					{
						if (!ctx.frameState->VolumetricShadowRefresh()) return;

						auto passScope = ctx.profiler->ProfilePass(
							*ctx.frameCtx,
							ctx.commandBuffer,
							RD::Renderer_Pass::VolumetricShadowMapMasked,
							pass.passName);

						RecordVolumetricShadowDraw(
							ctx,
							pass,
							RD::VIS_SLOT_VOLUMETRIC_MASKED,
							RP::ShadowMeshMaskedD16,
							VK_ATTACHMENT_LOAD_OP_LOAD);
					});
		});
}