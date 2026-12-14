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
#include "../../../backend/BufferBarriers.h"
#include "../../../frame/FrameContext.h"

namespace I = ImageUtils;
namespace B = BufferBarriers;

static bool RTGIActive(const RenderPassExecutionContext& ctx)
{
	return ctx.NRDReflect != nullptr && ctx.NRDReflect->IsValid() &&
		ctx.frameState->IsNRDActive() && ctx.frameState->RTGIEnabled();
}

static bool RTGIRadianceHashActive(const RenderPassExecutionContext& ctx)
{
	return RTGIActive(ctx) && (ctx.profiler->rtgiPush.flags & RTGI_FLAG_RADIANCE_HASH) != 0u;
}

// ReSTIR GI pass 1, dispatch split (all half resolution):
//   raygen (per pixel: ray + screen trace) -> args -> RT trace (indirect over misses)
//   -> bin scan -> bin scatter -> material-sorted shade (indirect over deferred hits) -> temporal
// With Profiler::enableRTHitBinningGI off, the RT stage is the single-pass inline-shading trace instead.
// With Profiler::enableRTGIRaySort on, the RT_RAY_SLOT_GI rays are counting-sorted by screen tile +
// direction cell before the trace (raygen ranks, bin scan sizes the trace, rt_ray_sort_scatter orders).

// 1:1 with rtgi_ray_sort.glsl. Set on this pass's push copy only; the stored push never carries it.
static constexpr uint32_t RTGI_FLAG_RAY_SORT = 128u;

// rt_ray_sort_scatter.comp push.
struct alignas(16) RTRaySortPush
{
	uint32_t raySlot = 0u;
	uint32_t rayBase = 0u;
	uint32_t groupSize = 64u;
	uint32_t capacity = 0u;
};
static_assert(sizeof(RTRaySortPush) == 16);
// The candidate lives in this frame's reservoir slot between stages; temporal replaces it with
// the reservoir in place. See rtgi_common.glsl for the candidate layout.
void RegisterRTGITracePass(RenderGraph& graph)
{
	graph.AddPass(
		"RTGI_Trace",
		{
			RP::RTGIRayGen, RP::RTRayArgs, RP::RTGIRayTrace,
			RP::RTHitBinScan, RP::RTHitBinScatter, RP::RTGIRayShade, RP::RTGIRayTraceInline,
			RP::RTRaySortScatter, RP::RTGITemporal },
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

				// Both slots enter/exit as ComputeRead; the write slot is cycled through
				// ComputeWrite -> Write (RW) -> ComputeRead inside the record.
				.HistoryResource(RD::Renderer_RenderTarget::RestirGISampleA, RD::Renderer_RenderTarget::RestirGISampleB,
					RD::ImageAccess::ComputeRead, RD::ImageAccess::ComputeRead, true, true)
				.HistoryResource(RD::Renderer_RenderTarget::RestirGIRadianceA, RD::Renderer_RenderTarget::RestirGIRadianceB,
					RD::ImageAccess::ComputeRead, RD::ImageAccess::ComputeRead, true, true)
				.HistoryResource(RD::Renderer_RenderTarget::RestirGIAuxA, RD::Renderer_RenderTarget::RestirGIAuxB,
					RD::ImageAccess::ComputeRead, RD::ImageAccess::ComputeRead, true, true)

				// Previous frame's diffuse outgoing radiance for the screen trace.
				.HistoryResource(RADIANCE_RESOLVED_A, RADIANCE_RESOLVED_B,
					RD::ImageAccess::ComputeRead, RD::ImageAccess::ComputeRead, false)

				.SetRecord(
					[](RenderPassExecutionContext& ctx, RenderPassDesc& pass)
					{
						auto passScope = ctx.profiler->ProfilePass(
							*ctx.frameCtx, ctx.commandBuffer, RD::Renderer_Pass::RTGITrace,
							pass.passName, ctx.threadSlot, ctx.scheduleInfo->queue);

						VkCommandBuffer cmd = ctx.commandBuffer;

						const bool bHitBinning = ctx.profiler->enableRTHitBinningGI;
						const bool bRaySort = ctx.profiler->enableRTGIRaySort;

						auto tracePush = ctx.profiler->rtgiPush;

						tracePush.flags = bRaySort
							? (tracePush.flags | RTGI_FLAG_RAY_SORT)
							: (tracePush.flags & ~RTGI_FLAG_RAY_SORT);

						const uint64_t frameIndex = static_cast<uint64_t>(ctx.frameState->GetTemporalIndex());

						const auto sampleSlots = TemporalHistory::GetRestirGISampleSlots(frameIndex);
						const auto radianceSlots = TemporalHistory::GetRestirGIRadianceSlots(frameIndex);
						const auto auxSlots = TemporalHistory::GetRestirGIAuxSlots(frameIndex);
						const auto diffuseSlots = TemporalHistory::GetDiffuseRadianceSlots(frameIndex);

						const auto& indirectArgs = ctx.frameCtx->GetGPUBuffer(RD::Renderer_Buffer::DispatchIndirectArgs);
						const auto& rtRayList = ctx.frameCtx->GetGPUBuffer(RD::Renderer_Buffer::RTRayList);
						const auto& hitQueue = ctx.bufferTable->GetGPUBuffer(RD::Renderer_Buffer::RTHitQueue);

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

						const Extents2D halfExtent = { currentSample.Width(), currentSample.Height() };

						pass.scope = ComputeScope{ halfExtent, WORKGROUP_8x8 };
						auto& pso = std::get<ComputeScope>(pass.scope);

						auto transitionCurrent = [&](RD::ImageAccess from, RD::ImageAccess to)
							{
								I::TransitionLayoutCompute(cmd, currentSample, from, to);
								I::TransitionLayoutCompute(cmd, currentRadiance, from, to);
								I::TransitionLayoutCompute(cmd, currentAux, from, to);
							};

						auto bindPrimaryAndHistory = [&]()
							{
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
							};

						auto bindCurrent = [&]()
							{
								pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_1, currentSample);
								pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_2, currentRadiance);
								pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_3, currentAux);
							};

						// ================
						// Hit queue reset
						// ================

						// Before raygen: the ray sort ranks rays into the bins as raygen appends them.
						// Shared with the other RT pass and with other frames in flight: wait out every
						// earlier use on this queue, then reset control + bin counts in one fill.
						if (bHitBinning || bRaySort)
						{
							B::ComputeRWToCmdFillRW(cmd, hitQueue);

							pso.FillGpuBuffer(cmd, hitQueue, 0u, 0u, RTHitQueueLayout::RESET_BYTES);

							B::CmdFillToComputeRW(cmd, hitQueue);
						}

						// =================================
						// Ray generation + screen trace
						// =================================

						transitionCurrent(RD::ImageAccess::ComputeRead, RD::ImageAccess::ComputeWrite);

						pso.SetPush(tracePush);

						bindPrimaryAndHistory();
						pso.BindReadImage(pass.pushWriter, RD::PUSH_BINDING_READ_9, prevDiffuseRadiance, linearClamp);
						bindCurrent();

						pso.DispatchComputePass(cmd, ctx.Pipe(RP::RTGIRayGen), pass.pushWriter);

						B::ComputeWriteToRead(cmd, rtRayList);
						transitionCurrent(RD::ImageAccess::ComputeWrite, RD::ImageAccess::Write);

						if (bRaySort)
						{
							B::ComputeWriteToRW(cmd, hitQueue);

							// ==================================================
							// Ray sort scan: bin offsets + trace args over GI rays
							// ==================================================

							pso.SetPush(RTArgsPush{
								RD::RT_RAY_SLOT_GI + 1u,   // countSource: ray slot, not hitCount
								RD::INDIRECT_DISPATCH_SLOT_GI_RAYS,
								64u,
								tracePush.rayCapacity });

							pso.UpdateWorkgroups(WORKGROUP_1, true);
							pso.DispatchComputePass(cmd, ctx.Pipe(RP::RTHitBinScan), pass.pushWriter);

							B::ComputeWriteToIndirectRead(cmd, indirectArgs);
							B::ComputeWriteToRW(cmd, hitQueue);

							// =================
							// Ray sort scatter
							// =================

							pso.SetPush(RTRaySortPush{
								RD::RT_RAY_SLOT_GI,
								tracePush.rayBase,
								64u,
								tracePush.rayCapacity });

							pso.SetIndirect(indirectArgs.m_buffer, RD::DISPATCH_GI_RAYS_OFFSET_BYTES);
							pso.DispatchComputePass(cmd, ctx.Pipe(RP::RTRaySortScatter), pass.pushWriter);
							pso.ClearIndirect();

							B::ComputeWriteToRW(cmd, hitQueue);
						}
						else
						{
							// ==============
							// Indirect args
							// ==============

							pso.SetPush(RTArgsPush{
								RD::RT_RAY_SLOT_GI,
								RD::INDIRECT_DISPATCH_SLOT_GI_RAYS,
								64u,
								tracePush.rayCapacity });

							pso.UpdateWorkgroups(WORKGROUP_1, true);
							pso.DispatchComputePass(cmd, ctx.Pipe(RP::RTRayArgs), pass.pushWriter);

							B::ComputeWriteToIndirectRead(cmd, indirectArgs);
						}

						if (bHitBinning)
						{
							// ==================================
							// RT trace over screen-trace misses
							// ==================================

							pso.SetPush(tracePush);

							bindCurrent();

							pso.SetIndirect(indirectArgs.m_buffer, RD::DISPATCH_GI_RAYS_OFFSET_BYTES);
							pso.DispatchComputePass(cmd, ctx.Pipe(RP::RTGIRayTrace), pass.pushWriter);
							pso.ClearIndirect();

							B::ComputeWriteToRW(cmd, hitQueue);
							transitionCurrent(RD::ImageAccess::Write, RD::ImageAccess::Write);

							// =========
							// Bin scan
							// =========

							const RTArgsPush hitArgs{
								0u,
								RD::INDIRECT_DISPATCH_SLOT_GI_HITS,
								64u,
								tracePush.rayCapacity };

							pso.SetPush(hitArgs);

							pso.UpdateWorkgroups(WORKGROUP_1, true);
							pso.DispatchComputePass(cmd, ctx.Pipe(RP::RTHitBinScan), pass.pushWriter);

							B::ComputeWriteToIndirectRead(cmd, indirectArgs);
							B::ComputeWriteToRW(cmd, hitQueue);

							// ============
							// Bin scatter
							// ============

							pso.SetIndirect(indirectArgs.m_buffer, RD::DISPATCH_GI_HITS_OFFSET_BYTES);
							pso.DispatchComputePass(cmd, ctx.Pipe(RP::RTHitBinScatter), pass.pushWriter);

							B::ComputeWriteToRW(cmd, hitQueue);

							// =====================================
							// Material-sorted shade of deferred hits
							// =====================================

							pso.SetPush(tracePush);

							bindCurrent();

							pso.DispatchComputePass(cmd, ctx.Pipe(RP::RTGIRayShade), pass.pushWriter);
							pso.ClearIndirect();
						}
						else
						{
							// ==========================================
							// Hit binning off: inline-shading RT trace
							// ==========================================

							pso.SetPush(tracePush);

							bindCurrent();

							pso.SetIndirect(indirectArgs.m_buffer, RD::DISPATCH_GI_RAYS_OFFSET_BYTES);
							pso.DispatchComputePass(cmd, ctx.Pipe(RP::RTGIRayTraceInline), pass.pushWriter);
							pso.ClearIndirect();
						}

						transitionCurrent(RD::ImageAccess::Write, RD::ImageAccess::Write);

						// =================
						// Temporal reuse
						// =================

						pso.UpdateExtent(halfExtent);
						pso.UpdateWorkgroups(WORKGROUP_8x8);

						bindPrimaryAndHistory();
						bindCurrent();

						pso.DispatchComputePass(cmd, ctx.Pipe(RP::RTGITemporal), pass.pushWriter);

						transitionCurrent(RD::ImageAccess::Write, RD::ImageAccess::ComputeRead);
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

				// Per-pixel radiance hash slot, sampled bindless by RTGI_HashGather.
				.WriteResource(
					RD::Renderer_RenderTarget::RTGIHashSlot,
					RD::ImageAccess::ComputeWrite,
					RD::ImageAccess::ComputeRead)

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
						const auto& hashSlot = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::RTGIHashSlot);

						const auto& hashKeys = ctx.frameCtx->GetGPUBuffer(RD::Renderer_Buffer::RadianceHashKeys);
						const auto& hashValues = ctx.frameCtx->GetGPUBuffer(RD::Renderer_Buffer::RadianceHashValues);

						const auto nearestClamp = ctx.imageTable->GetSampler(RD::Renderer_Sampler::NearestClamp);

						const auto& tracePush = ctx.profiler->rtgiPush;
						RTGISpatialPush push = ctx.profiler->rtgiSpatialPush;
						push.halfResSize = tracePush.halfResSize;
						push.halfResTexel = 1.0f / tracePush.halfResSize;
						push.rayTMin = tracePush.shadow.rayTMin;
						push.rayBias = tracePush.shadow.rayBias;
						push.normalBias = tracePush.shadow.normalBias;
						push.hilbertLutID = tracePush.hilbertLutID;
						push.flags = tracePush.flags;

						pass.scope = ComputeScope{ { radianceSh0.Width(), radianceSh0.Height() }, WORKGROUP_8x8 };
						auto& pso = std::get<ComputeScope>(pass.scope);

						VkCommandBuffer cmd = ctx.commandBuffer;

						const bool bRadianceHash = (push.flags & RTGI_FLAG_RADIANCE_HASH) != 0u;

						if (bRadianceHash)
						{
							pso.FillGpuBuffer(cmd, hashKeys, RD::RADIANCE_HASH_EMPTY_KEY);
							pso.FillGpuBuffer(cmd, hashValues, 0u);

							B::CmdFillToComputeRW(cmd, hashKeys);
							B::CmdFillToComputeRW(cmd, hashValues);
						}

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
						pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_3, hashSlot);

						pso.DispatchComputePass(cmd, ctx.Pipe(RP::RTGISpatial), pass.pushWriter);

						if (bRadianceHash)
						{
							B::ComputeWriteToRead(cmd, hashValues);
						}
					});
		});
}

// Radiance hash resolve: per-pixel slot -> bin mean written back into the REBLUR_DIFFUSE_SH inputs.
// Registered between RTGI_Spatial and NRD_Denoise; reads and rewrites the spatial pass output in place.
void RegisterRTGIHashGatherPass(RenderGraph& graph)
{
	graph.AddPass(
		"RTGI_Hash_Gather",
		{ RP::RTGIHashGather },
		[&](RenderPassBuilder& builder)
		{
			builder
				.RunOnAsyncCompute()

				.SetExecutionCondition(
					[](const RenderPassExecutionContext& ctx)
					{
						return RTGIRadianceHashActive(ctx);
					})

				.ReadResource(RD::Renderer_RenderTarget::RTGIHashSlot, RD::ImageAccess::ComputeRead)

				// imageLoad + imageStore on the spatial output: Write carries STORAGE_READ | STORAGE_WRITE.

				.WriteResource(
					RD::Renderer_RenderTarget::RTGIRadiance,
					RD::ImageAccess::Write,
					NRD_INPUT_ACCESS)

				.WriteResource(
					RD::Renderer_RenderTarget::RTGIRadianceSh1,
					RD::ImageAccess::Write,
					NRD_INPUT_ACCESS)

				.SetRecord(
					[](RenderPassExecutionContext& ctx, RenderPassDesc& pass)
					{
						auto passScope = ctx.profiler->ProfilePass(
							*ctx.frameCtx, ctx.commandBuffer, RD::Renderer_Pass::RTGIHashGather,
							pass.passName, ctx.threadSlot, ctx.scheduleInfo->queue);

						const auto& radianceSh0 = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::RTGIRadiance);
						const auto& radianceSh1 = ctx.imageTable->GetRenderTarget(RD::Renderer_RenderTarget::RTGIRadianceSh1);

						RTGIHashGatherPush push = ctx.profiler->rtgiHashGatherPush;
						push.halfResSize = ctx.profiler->rtgiPush.halfResSize;

						pass.scope = ComputeScope{ { radianceSh0.Width(), radianceSh0.Height() }, WORKGROUP_8x8 };
						auto& pso = std::get<ComputeScope>(pass.scope);

						pso.SetPush(push);

						pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_1, radianceSh0);
						pso.BindWriteImage(pass.pushWriter, RD::PUSH_BINDING_WRITE_2, radianceSh1);

						pso.DispatchComputePass(ctx.commandBuffer, ctx.Pipe(RP::RTGIHashGather), pass.pushWriter);
					});
		});
}