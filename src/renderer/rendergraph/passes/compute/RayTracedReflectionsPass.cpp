#include "pch.h"

#include "../../RenderPasses.h"
#include "../../../rendergraph/RenderGraphBuilder.h"
#include "../../scopes/ComputeScope.h"
#include "../../../backend/BufferBarriers.h"
#include "../../../backend/ImageUtils.h"
#include "../../../backend/nrd/NRDContext.h"
#include "../../../backend/memory/BindlessImageTable.h"
#include "../../RenderGraph.h"
#include "../../RenderGraphResources.h"
#include "../../../../profiler/Profiler.h"
#include "../../../frame/FrameContext.h"

namespace B = BufferBarriers;
namespace I = ImageUtils;

// Reflection dispatch split, all half resolution:
//   classify -> [args -> screen trace] -> args -> per bounce wave:
//       RT trace -> bin scan -> bin scatter -> material-sorted shade [-> wave advance]
// Classify routes each reflective pixel to REFLECT_SCREEN or REFLECT; the screen stage resolves
// confident hits and appends its misses to REFLECT. Each wave traces the live paths, defers every
// surface hit into the shared RTHitQueue, and shades it in material order. The wave
// count is fixed on the CPU (maxBounces); waves with no live paths dispatch one empty group.
// With Profiler::enableRTHitBinning off, the RT stage is the single-pass inline-shading trace instead.
static constexpr uint32_t REFLECT_FLAG_SCREEN_TRACE = 1u;

void RegisterRTReflectionsPass(RenderGraph& graph)
{
	graph.AddPass(
		"RT_Reflections",
		{
			RP::ReflectClassify, RP::RTRayArgs, RP::ReflectScreenTrace, RP::RTReflectTrace,
			RP::RTHitBinScan, RP::RTHitBinScatter, RP::RTReflectShade, RP::RTHitWaveAdvance,
			RP::RTReflectTraceInline },
			[&](RenderPassBuilder& builder)
		{
			builder
				.RunOnAsyncCompute()

				.SetExecutionCondition(
					[](const RenderPassExecutionContext& ctx)
					{
						return
							ctx.NRDReflect != nullptr && ctx.NRDReflect->IsValid() &&
							ctx.frameState->IsNRDActive() &&
							ctx.frameState->RTReflectionsEnabled();
					})

				.RequireResource(RD::Renderer_RenderTarget::AtmosphereTransmittance, RD::ImageAccess::Read)
				.RequireResource(RD::Renderer_RenderTarget::AtmosphereSkyView, RD::ImageAccess::Read)
				.RequireResource(RD::Renderer_RenderTarget::AtmosphereLighting, RD::ImageAccess::Read)

				.ReadResource(RD::Renderer_RenderTarget::DepthResolved, RD::ImageAccess::DepthRead)
				.ReadResource(RD::Renderer_RenderTarget::HiZ, RD::ImageAccess::Read)
				.ReadResource(RD::Renderer_RenderTarget::GBufferAlbedoRough, RD::ImageAccess::Read)
				.ReadResource(RD::Renderer_RenderTarget::GBufferNormalMaterial, RD::ImageAccess::Read)

				// Screen stage inputs.
				.ReadResource(RD::Renderer_RenderTarget::ViewNormals, RD::ImageAccess::Read)
				.ReadResource(RD::Renderer_RenderTarget::PrevDepthResolved, RD::ImageAccess::DepthRead)
				.HistoryResource(RD::Renderer_RenderTarget::ColorHistoryA, RD::Renderer_RenderTarget::ColorHistoryB,
					RD::ImageAccess::ComputeRead, RD::ImageAccess::ComputeRead, false)

				.InternalResource(RD::Renderer_RenderTarget::ReflectRoughness,
					RD::ImageAccess::ComputeWrite, RD::ImageAccess::ComputeRead)

				.WriteResource(RD::Renderer_RenderTarget::ReflectRadiance,
					RD::ImageAccess::ComputeWrite, NRD_INPUT_ACCESS)

				.SetRecord(
					[&graph](RenderPassExecutionContext& ctx, RenderPassDesc& pass)
					{
						auto passScope = ctx.profiler->ProfilePass(
							*ctx.frameCtx,
							ctx.commandBuffer,
							RD::Renderer_Pass::RTReflections,
							pass.passName,
							ctx.threadSlot,
							ctx.scheduleInfo->queue);

						VkCommandBuffer cmd = ctx.commandBuffer;
						const auto& frameCtx = ctx.frameCtx;
						const auto& reflectPush = ctx.profiler->reflectPush;

						const auto& drawExtent = graph.GetRenderExtent();
						const Extents2D halfExtent = {
							(drawExtent.Width() + 1u) / 2u,
							(drawExtent.Height() + 1u) / 2u };

						pass.scope = ComputeScope{ {halfExtent}, WORKGROUP_8x8 };
						auto& pso = std::get<ComputeScope>(pass.scope);

						const uint64_t frameIndex = static_cast<uint64_t>(ctx.frameState->GetTemporalIndex());
						const auto colorSlots = TemporalHistory::GetColorHistorySlots(frameIndex);

						const bool bScreenTrace = (reflectPush.flags & REFLECT_FLAG_SCREEN_TRACE) != 0u;

						const auto& indirectArgs = frameCtx->GetGPUBuffer(RD::Renderer_Buffer::DispatchIndirectArgs);
						const auto& rtRayList = frameCtx->GetGPUBuffer(RD::Renderer_Buffer::RTRayList);
						const auto& hitQueue = ctx.bufferTable->GetGPUBuffer(RD::Renderer_Buffer::RTHitQueue);

						const auto& depth = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::DepthResolved);
						const auto& hiZ = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::HiZ);
						const auto& albedoRough = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::GBufferAlbedoRough);
						const auto& normalMaterial = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::GBufferNormalMaterial);
						const auto& viewNormals = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::ViewNormals);
						const auto& prevDepth = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::PrevDepthResolved);
						const auto& prevColor = ctx.imageTable->GetRenderTarget(colorSlots.read);

						const auto& radiance = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::ReflectRadiance);
						const auto& roughness = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::ReflectRoughness);

						const auto depthPyramidSampler = ctx.imageTable->GetSampler(RD::Renderer_Sampler::HiZ);
						const auto nearestClamp = ctx.imageTable->GetSampler(RD::Renderer_Sampler::NearestClamp);
						const auto linearClamp = ctx.imageTable->GetSampler(RD::Renderer_Sampler::LinearClamp);

						// =========
						// Classify
						// =========

						pso.SetPush(reflectPush);

						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_1, depth, nearestClamp,
							UINT32_MAX, RD::ImageAccess::DepthRead);
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_2, albedoRough, nearestClamp);

						pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_1, roughness);
						pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_2, radiance);

						pso.DispatchComputePass(cmd, ctx.Pipe(RP::ReflectClassify), pass.pushWriter);

						B::ComputeWriteToRW(cmd, rtRayList);
						I::TransitionLayoutCompute(cmd, roughness,
							RD::ImageAccess::ComputeWrite, RD::ImageAccess::ComputeRead);

						// ==================================
						// Screen trace over REFLECT_SCREEN
						// ==================================

						if (bScreenTrace)
						{
							pso.SetPush(RTArgsPush{
								RD::RT_RAY_SLOT_REFLECT_SCREEN,
								RD::INDIRECT_DISPATCH_SLOT_REFLECT_SCREEN_RAYS,
								64u,
								reflectPush.rayCapacity });

							pso.UpdateWorkgroups(WORKGROUP_1, true);
							pso.DispatchComputePass(cmd, ctx.Pipe(RP::RTRayArgs), pass.pushWriter);

							B::ComputeWriteToIndirectRead(cmd, indirectArgs);

							pso.SetPush(reflectPush);

							pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_1, depth, nearestClamp,
								UINT32_MAX, RD::ImageAccess::DepthRead);
							pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_2, roughness, nearestClamp);
							pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_3, normalMaterial, nearestClamp);
							pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_4, hiZ, depthPyramidSampler);
							pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_5, viewNormals, nearestClamp);
							pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_6, prevDepth, nearestClamp,
								UINT32_MAX, RD::ImageAccess::DepthRead);
							pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_7, prevColor, linearClamp);

							pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_1, radiance);

							pso.SetIndirect(indirectArgs.m_buffer, RD::DISPATCH_REFLECT_SCREEN_RAYS_OFFSET_BYTES);
							pso.DispatchComputePass(cmd, ctx.Pipe(RP::ReflectScreenTrace), pass.pushWriter);
							pso.ClearIndirect();

							// Misses were appended to REFLECT; screen hits and RT writes touch different texels
							// of the radiance target but still need ordering for sync validation.
							B::ComputeWriteToRW(cmd, rtRayList);
							I::TransitionLayoutCompute(cmd, radiance,
								RD::ImageAccess::ComputeWrite, RD::ImageAccess::ComputeWrite);
						}

						auto bindReflectInputs = [&]()
							{
								pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_1, depth, nearestClamp,
									UINT32_MAX, RD::ImageAccess::DepthRead);
								pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_2, roughness, nearestClamp);
								pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_3, normalMaterial, nearestClamp);

								pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_1, radiance);
							};

						// ==========================================
						// Hit binning off: inline-shading RT trace
						// ==========================================

						if (!ctx.profiler->enableRTHitBinningReflections)
						{
							pso.ClearIndirect();
							pso.SetPush(RTArgsPush{
								RD::RT_RAY_SLOT_REFLECT,
								RD::INDIRECT_DISPATCH_SLOT_REFLECT_RAYS,
								64u,
								reflectPush.rayCapacity });

							pso.UpdateWorkgroups(WORKGROUP_1, true);
							pso.DispatchComputePass(cmd, ctx.Pipe(RP::RTRayArgs), pass.pushWriter);

							B::ComputeWriteToIndirectRead(cmd, indirectArgs);
							B::ComputeWriteToRead(cmd, rtRayList);

							pso.SetPush(reflectPush);
							bindReflectInputs();

							pso.SetIndirect(indirectArgs.m_buffer, RD::DISPATCH_REFLECT_RAYS_OFFSET_BYTES);
							pso.DispatchComputePass(cmd, ctx.Pipe(RP::RTReflectTraceInline), pass.pushWriter);
							pso.ClearIndirect();
							return;
						}

						// ================
						// Hit queue reset
						// ================

						const uint32_t waveCount = std::max(reflectPush.maxBounces, 1u);

						// Shared with the other RT pass and with other frames in flight: wait out every
						// earlier use on this queue, then reset control + bin counts in one fill.
						B::ComputeRWToCmdFillRW(cmd, hitQueue);

						pso.FillGpuBuffer(cmd, hitQueue, 0u, 0u, RTHitQueueLayout::RESET_BYTES);

						B::CmdFillToComputeRW(cmd, hitQueue);

						const RTArgsPush hitArgs{
							0u,
							RD::INDIRECT_DISPATCH_SLOT_REFLECT_HITS,
							64u,
							reflectPush.rayCapacity };

						const RTArgsPush waveArgs{
							0u,
							RD::INDIRECT_DISPATCH_SLOT_REFLECT_RAYS,
							64u,
							reflectPush.rayCapacity };

						// ==============================
						// Wave 0 trace args over REFLECT
						// ==============================

						pso.ClearIndirect();
						pso.SetPush(RTArgsPush{
							RD::RT_RAY_SLOT_REFLECT,
							RD::INDIRECT_DISPATCH_SLOT_REFLECT_RAYS,
							64u,
							reflectPush.rayCapacity });

						pso.UpdateWorkgroups(WORKGROUP_1, true);
						pso.DispatchComputePass(cmd, ctx.Pipe(RP::RTRayArgs), pass.pushWriter);

						B::ComputeWriteToIndirectRead(cmd, indirectArgs);
						B::ComputeWriteToRead(cmd, rtRayList);

						for (uint32_t wave = 0u; wave < waveCount; ++wave)
						{
							// ======
							// Trace
							// ======

							pso.SetPush(reflectPush);
							bindReflectInputs();

							pso.SetIndirect(indirectArgs.m_buffer, RD::DISPATCH_REFLECT_RAYS_OFFSET_BYTES);
							pso.DispatchComputePass(cmd, ctx.Pipe(RP::RTReflectTrace), pass.pushWriter);

							B::ComputeWriteToRW(cmd, hitQueue);
							I::TransitionLayoutCompute(cmd, radiance,
								RD::ImageAccess::ComputeWrite, RD::ImageAccess::ComputeWrite);

							// =========
							// Bin scan
							// =========

							pso.ClearIndirect();
							pso.SetPush(hitArgs);

							pso.UpdateWorkgroups(WORKGROUP_1, true);
							pso.DispatchComputePass(cmd, ctx.Pipe(RP::RTHitBinScan), pass.pushWriter);

							B::ComputeWriteToIndirectRead(cmd, indirectArgs);
							B::ComputeWriteToRW(cmd, hitQueue);

							// ============
							// Bin scatter
							// ============

							pso.SetIndirect(indirectArgs.m_buffer, RD::DISPATCH_REFLECT_HITS_OFFSET_BYTES);
							pso.DispatchComputePass(cmd, ctx.Pipe(RP::RTHitBinScatter), pass.pushWriter);

							B::ComputeWriteToRW(cmd, hitQueue);

							// ======
							// Shade
							// ======

							pso.SetPush(reflectPush);
							bindReflectInputs();

							pso.DispatchComputePass(cmd, ctx.Pipe(RP::RTReflectShade), pass.pushWriter);

							if (wave + 1u >= waveCount)
								break;

							B::ComputeWriteToRW(cmd, hitQueue);
							I::TransitionLayoutCompute(cmd, radiance,
								RD::ImageAccess::ComputeWrite, RD::ImageAccess::ComputeWrite);

							// =============
							// Wave advance
							// =============

							pso.ClearIndirect();
							pso.SetPush(waveArgs);

							pso.UpdateWorkgroups(WORKGROUP_1, true);
							pso.DispatchComputePass(cmd, ctx.Pipe(RP::RTHitWaveAdvance), pass.pushWriter);

							B::ComputeWriteToIndirectRead(cmd, indirectArgs);
							B::ComputeWriteToRW(cmd, hitQueue);
						}

						pso.ClearIndirect();
					});
		});
}