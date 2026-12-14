#pragma once

#include "renderer/backend/VulkanForward.h"

struct AllocatedBuffer;
struct DeviceContext;

namespace BufferBarriers
{
	void ComputeWriteToRead(
		VkCommandBuffer cmd,
		const AllocatedBuffer& buf);
	void ComputeWriteToRW(
		VkCommandBuffer cmd,
		const AllocatedBuffer& buf);
	void ComputeWriteToTransferRead(
		VkCommandBuffer cmd,
		const AllocatedBuffer& buf);
	void ComputeReadToWrite(
		VkCommandBuffer cmd,
		const AllocatedBuffer& buf);

	void ComputeStorageRW(VkCommandBuffer cmd);

	void ComputeWriteToIndirectRead(
		VkCommandBuffer cmd,
		const AllocatedBuffer& buf);

	void CmdFillToComputeRW(
		VkCommandBuffer cmd,
		const AllocatedBuffer& buf);

	// Orders every earlier compute/fill access on this queue (earlier passes, earlier frames)
	// before a fill + compute reuse of the buffer. Used by buffers shared across passes and frames.
	void ComputeRWToCmdFillRW(
		VkCommandBuffer cmd,
		const AllocatedBuffer& buf);

	void CmdFillToMeshRW(
		VkCommandBuffer cmd,
		const AllocatedBuffer& buf);

	void TLASInstanceReuseToCmdFill(
		VkCommandBuffer cmd,
		const AllocatedBuffer& buf);

	void ComputeWriteToASBuildRead(
		VkCommandBuffer cmd,
		const AllocatedBuffer& buf);

	void ASBuildToASBuild(VkCommandBuffer cmd);
	void ASBuildToRayQueryRead(VkCommandBuffer cmd);

	// Opacity micromap build chain: bake writes -> micromap build -> BLAS build.
	void ComputeWriteToMicromapBuildRead(VkCommandBuffer cmd);
	void MicromapBuildToASBuildRead(VkCommandBuffer cmd);

	// Transfer write -> host read, for readbacks mapped after the frame's fence.
	void TransferWriteToHostRead(
		VkCommandBuffer cmd,
		const AllocatedBuffer& buf);

	// WAR: earlier compute reads of buf finish before a transfer write (vkCmdUpdateBuffer).
	void ComputeReadToTransferWrite(
		VkCommandBuffer cmd,
		const AllocatedBuffer& buf);

	void ComputeWriteToFragmentRead(
		VkCommandBuffer cmd,
		const AllocatedBuffer& buf);

	void ComputeWriteToVertexRead(
		VkCommandBuffer cmd,
		const AllocatedBuffer& buf);

	void ComputeWriteToTaskRead(
		VkCommandBuffer cmd,
		const AllocatedBuffer& buf);

	void ComputeWriteToMeshRead(
		VkCommandBuffer cmd,
		const AllocatedBuffer& buf);

	// Task shader writes the meshlet visibility bitfield; next consumer is another
	// task shader(phase 2, or next frame's phase 1 after the A/B swap).
	void MeshWriteToMeshRead(
		VkCommandBuffer cmd,
		const AllocatedBuffer& buf);

	void TransferWriteToComputeRead(
		VkCommandBuffer cmd,
		const AllocatedBuffer& buf,
		const DeviceContext& dCtx);

	void TransferWriteToComputeWrite(
		VkCommandBuffer cmd,
		const AllocatedBuffer& buf,
		const DeviceContext& dCtx);

	void CmdFillToComputeAS(
		VkCommandBuffer cmd,
		const AllocatedBuffer& buf);

	void TransferWriteToGraphicsRead(
		VkCommandBuffer cmd,
		const AllocatedBuffer& buf,
		const DeviceContext& dCtx);

	// Transfer queue buffer releases
	void TransferReleaseOnCompute(
		VkCommandBuffer cmd,
		const AllocatedBuffer& buf,
		const DeviceContext& dCtx);
	void TransferReleaseOnGraphics(
		VkCommandBuffer cmd,
		const AllocatedBuffer& buf,
		const DeviceContext& dCtx);
}
