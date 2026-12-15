#include "pch.h"

#include "../../RenderPasses.h"
#include "../../scopes/GraphicsScope.h"
#include "../../RenderGraph.h"
#include "../../RenderGraphResources.h"
#include "../../../backend/memory/BindlessImageTable.h"
#include "../../../frame/FrameContext.h"

struct WireframeVariant
{
	uint32_t slot;
	RP       pipe;
};

// Same stream split as the prepass: double-sided, alpha-tested and tree instances live in the masked slot
static constexpr WireframeVariant kWireframeVariants[] =
{
	{ RD::VIS_SLOT_OPAQUE,
	  RP::WireframeMesh },
	{ RD::VIS_SLOT_OPAQUE_MASKED,
	  RP::WireframeMaskedMesh },
	{ RD::VIS_SLOT_TRANSPARENT,
	  RP::WireframeMaskedMesh },
};

void RegisterWireframePass(RenderGraph& graph)
{
	graph.AddPass(
		"Wireframe",
		{ RP::WireframeMesh, RP::WireframeMaskedMesh },
		[&](RenderPassBuilder& builder)
		{
			builder
				.SetPhase(RenderPhase::Prepass)

				.SetExecutionCondition(
					[](const RenderPassExecutionContext& ctx)
					{
						return
							ctx.frameState->InstancesActive() &&
							ctx.frameState->IsWireframeOn();
					})

				.WriteResource(
					RD::Renderer_RenderTarget::HDRScene,
					RD::ImageAccess::GraphicsColorWrite,
					RD::ImageAccess::ComputeWrite)

				.ReadResource(
					RD::Renderer_RenderTarget::HiZ,
					RD::ImageAccess::MeshShaderRead)

				.WriteResource(
					RD::Renderer_RenderTarget::DepthResolved,
					RD::ImageAccess::GraphicsDepthWrite,
					RD::ImageAccess::DepthRead)

				.SetRecord(
					[](RenderPassExecutionContext& ctx, RenderPassDesc& pass)
					{
						pass.scope = GraphicsScope{};
						auto& pso = std::get<GraphicsScope>(pass.scope);
						const auto& frameCtx = ctx.frameCtx;

						VkCommandBuffer cmd = ctx.commandBuffer;

						const auto taskBuffer = frameCtx->GetGPUBuffer(RD::Renderer_Buffer::TaskDispatch).m_buffer;
						const auto countBuffer = frameCtx->GetGPUBuffer(RD::Renderer_Buffer::IndirectDrawCounts).m_buffer;

						const auto& depthResolved = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::DepthResolved);
						const auto& hdrScene = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::HDRScene);
						const auto& hiZ = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::HiZ);
						const auto hiZSampler = ctx.imageTable->GetSampler(RD::Renderer_Sampler::HiZ);

						AttachmentDesc opaqueAttach{};
						opaqueAttach.imageView = hdrScene.m_imageView;
						opaqueAttach.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
						opaqueAttach.SetColor({ 0.0f, 0.0f, 0.0f, 1.0f });

						AttachmentDesc depthAttach{};
						depthAttach.imageView = depthResolved.m_imageView;
						depthAttach.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
						depthAttach.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
						depthAttach.SetDepth(0);

						pso.UpdateRenderInfo(
							{ hdrScene.Width(), hdrScene.Height() },
							{ opaqueAttach, depthAttach });

						pso.BeginRendering(cmd);

						for (const WireframeVariant& variant : kWireframeVariants)
						{
							PrepassTaskPush push{};
							push.slot = variant.slot;
							push.phase = 2u;
							pso.SetPush(push);

							pso.BindReadImage(
								pass.pushWriter,
								RD::PUSH_BINDING_READ_1,
								hiZ,
								hiZSampler,
								VK_REMAINING_MIP_LEVELS,
								RD::ImageAccess::MeshShaderRead);

							pso.DrawMeshTasksIndirectCount(
								cmd,
								variant.slot,
								taskBuffer,
								countBuffer,
								ctx.Pipe(variant.pipe),
								pass.pushWriter);
						}

						pso.EndRendering(cmd);
					});
		});
}