#ifndef RENDER_GRAPH_PASS_H
#define RENDER_GRAPH_PASS_H

#include "core/types.h"
#include "graphics/sync.h"
#include "graphics/texture.h"
#include "graphics/pipeline.h"
#include "graphics/cmd_buffer.h"
#include "render/clear.h"
#include "render/graph/graph_types.h"
#include "container/vector.h"
#include "container/string.h"

namespace rnd {

class Graph;

enum PassType {
	PassType_Graphics,
	PassType_Compute,
	PassType_Transfer,
	PassType_Move,
	PassType_MaxEnum
};

struct PassTextureEdge {
	GraphTexHandle handle;
	gfx::AccessState state;
	VkImageLayout layout = VK_IMAGE_LAYOUT_GENERAL;
	gfx::SubresourceRange attachment_range = {};
	GraphTexHandle resolve_handle;
	VkImageLayout resolve_layout = VK_IMAGE_LAYOUT_UNDEFINED;
	VkResolveModeFlagBits resolve_mode = VK_RESOLVE_MODE_NONE;
	bool should_clear = false;
	Clear clear;

	// preverves the previous contents
	// - LOAD_OP_LOAD (clear == nullptr)
	// - partial storage / blit writes (other cases where we gotta specify manually)
	// so therefore during culling we can treat that
	// as a read of the parent version, so earlier writers
	// can stay alive for the right reason instead
	// of just bumping the whole resource
	bool preserves_contents = true;
};

struct PassBufferEdge {
	GraphBufHandle handle;
	gfx::AccessState state;
	u64 offset = 0;
	u64 size = 0; // 0 = whole buffer.
	bool preserves_contents = true;
};

struct PassContext {
	Graph *graph = nullptr;
	const gfx::CmdBuffer *cmd = nullptr;
	const gfx::RenderInfo *render_info = nullptr;
	const void *user_data = nullptr;
};

typedef void PassRecordFn(const PassContext &ctx);

class Pass {
	friend class Graph;

public:
	Pass();


	/* ==================================================
	   GENERAL
	   ================================================== */

	void SetRecord(PassRecordFn *fn, const void *user_data);
	void SetMultiViewMask(unsigned mask);

	// force turn off pass culling
	void SetSideEffects(bool value);


	/* ==================================================
	   HELPERS
	   ================================================== */

	GraphTexHandle AddInputTexture(
		GraphTexHandle handle,
		VkPipelineStageFlags2 stage,
		VkAccessFlags2 access
	);

	GraphTexHandle AddOutputTexture(
		GraphTexHandle handle,
		const Clear *clear,
		VkPipelineStageFlags2 stage,
		VkAccessFlags2 access,
		bool preserves_contents = true
	);

	GraphBufHandle AddInputBuffer(
		GraphBufHandle handle,
		VkPipelineStageFlags2 stage,
		VkAccessFlags2 access
	);

	GraphBufHandle AddOutputBuffer(
		GraphBufHandle handle,
		VkPipelineStageFlags2 stage,
		VkAccessFlags2 access,
		bool preserves_contents = true
	);


	/* ==================================================
	   TEXTURES
	   ================================================== */

	GraphTexHandle WriteColour(GraphTexHandle handle, const Clear *clear);
	GraphTexHandle WriteDepth(GraphTexHandle handle, const Clear *clear);
	GraphTexHandle WriteColourEx(GraphTexHandle handle, const Clear *clear, gfx::SubresourceRange range);
	GraphTexHandle WriteDepthEx(GraphTexHandle handle, const Clear *clear, gfx::SubresourceRange range);
	GraphTexHandle WriteColourResolve(GraphTexHandle msaa, GraphTexHandle resolve, const Clear *clear);
	GraphTexHandle WriteDepthResolve(GraphTexHandle msaa, GraphTexHandle resolve, const Clear *clear);
	GraphTexHandle WriteColourResolveEx(GraphTexHandle msaa, GraphTexHandle resolve, const Clear *clear, gfx::SubresourceRange range);
	GraphTexHandle WriteDepthResolveEx(GraphTexHandle msaa, GraphTexHandle resolve, const Clear *clear, gfx::SubresourceRange range);

	GraphTexHandle ReadTextureGraphics(GraphTexHandle handle);
	GraphTexHandle ReadTextureCompute(GraphTexHandle handle);
	GraphTexHandle WriteTextureCompute(GraphTexHandle handle);
	GraphTexHandle ReadWriteTextureCompute(GraphTexHandle handle);

	GraphTexHandle BlitTextureSrc(GraphTexHandle handle);
	GraphTexHandle BlitTextureDst(GraphTexHandle handle);


	/* ==================================================
	   BUFFERS
	   ================================================== */

	GraphBufHandle WriteBufferGraphics(GraphBufHandle handle);
	GraphBufHandle ReadBufferGraphics(GraphBufHandle handle);
	GraphBufHandle WriteBufferCompute(GraphBufHandle handle);
	GraphBufHandle ReadBufferCompute(GraphBufHandle handle);
	GraphBufHandle ReadWriteBufferCompute(GraphBufHandle handle);
	GraphBufHandle ReadIndirectBuffer(GraphBufHandle handle);
	GraphBufHandle ClearBuffer(GraphBufHandle handle);

private:
	Graph *graph;

	String name;
	PassType type;
	unsigned index;

	bool is_culled;
	bool has_side_effects;
	PassRecordFn *record;

	const void *user_data;

	unsigned multi_view_mask;

	Vector<PassTextureEdge> input_textures;
	Vector<PassTextureEdge> output_textures;

	Vector<PassBufferEdge> input_buffers;
	Vector<PassBufferEdge> output_buffers;

	// gets filled in by the graph btw
	Vector<VkMemoryBarrier2> memory_barriers;
	Vector<VkImageMemoryBarrier2> texture_barriers;
	Vector<VkBufferMemoryBarrier2> buffer_barriers;
};

}

#endif // RENDER_GRAPH_PASS_H
