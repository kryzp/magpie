#include "render/graph/graph.h"
#include "graphics/device.h"
#include "graphics/sync.h"
#include "core/maths.h"

#include <stdio.h>
#include <math.h>

rnd::GraphTexture *rnd::Graph::TextureFromHandle(GraphTexHandle handle)
{
	DebugLogAssert(log_channel, !handle.IsNull(), "Handle is null.");
	DebugLogAssert(log_channel, handle.value <= texture_versions.size(), "Handle version is invalid.");

	unsigned ver_index = handle.value - 1;
	unsigned res_index = texture_versions[ver_index].resource_index;

	DebugLogAssert(log_channel, res_index < texture_resources.size(), "Resource index is invalid.");

	return &texture_resources[res_index];
}

rnd::GraphBuffer *rnd::Graph::BufferFromHandle(GraphBufHandle handle)
{
	DebugLogAssert(log_channel, !handle.IsNull(), "Handle is null.");
	DebugLogAssert(log_channel, handle.value <= buffer_versions.size(), "Handle version is invalid.");

	unsigned ver_index = handle.value - 1;
	unsigned res_index = buffer_versions[ver_index].resource_index;

	DebugLogAssert(log_channel, res_index < buffer_resources.size(), "Resource index is invalid.");

	return &buffer_resources[res_index];
}

const rnd::GraphTexture *rnd::Graph::TextureFromHandle(GraphTexHandle handle) const
{
	DebugLogAssert(log_channel, !handle.IsNull(), "Handle is null.");
	DebugLogAssert(log_channel, handle.value <= texture_versions.size(), "Handle version is invalid.");

	unsigned ver_index = handle.value - 1;
	unsigned res_index = texture_versions[ver_index].resource_index;

	DebugLogAssert(log_channel, res_index < texture_resources.size(), "Resource index is invalid.");

	return &texture_resources[res_index];
}

const rnd::GraphBuffer *rnd::Graph::BufferFromHandle(GraphBufHandle handle) const
{
	DebugLogAssert(log_channel, !handle.IsNull(), "Handle is null.");
	DebugLogAssert(log_channel, handle.value <= buffer_versions.size(), "Handle version is invalid.");

	unsigned ver_index = handle.value - 1;
	unsigned res_index = buffer_versions[ver_index].resource_index;

	DebugLogAssert(log_channel, res_index < buffer_resources.size(), "Resource index is invalid.");

	return &buffer_resources[res_index];
}

bool rnd::Graph::TexVersionIsUnwritten(GraphTexHandle handle) const
{
	DebugLogAssert(log_channel, !handle.IsNull(), "Handle is null.");
	return texture_versions[handle.value - 1].writer_pass == RENDER_GRAPH_INVALID_INDEX;
}

bool rnd::Graph::BufVersionIsUnwritten(GraphBufHandle handle) const
{
	DebugLogAssert(log_channel, !handle.IsNull(), "Handle is null.");
	return buffer_versions[handle.value - 1].writer_pass == RENDER_GRAPH_INVALID_INDEX;
}

rnd::Graph::Graph(LogChannel log_channel_)
	: log_channel(log_channel_)
	, passes()
	, pool()
	, backbuffer_handle()
	, present_filter(VK_FILTER_LINEAR)
	, texture_resources()
	, texture_versions()
	, buffer_resources()
	, buffer_versions()
	, imported_textures()
	, imported_buffers()
{
	DebugLogI(log_channel, "Initialized.");
}

rnd::Graph::~Graph()
{
	for (Pass *pass : passes)
		delete pass;

	passes.clear();

	FreePassData();

	DebugLogI(log_channel, "Destroyed.");
}

void rnd::Graph::Reset()
{
	for (auto &t : texture_resources) {
		if (t.is_imported)
			ResourceTracker::Shared().SetTexture(t.imported_key, t.state);
		else if (!t.physical_key.IsNull())
			pool.UpdateTexture(t.physical_key, t.state);
	}

	for (auto &b : buffer_resources) {
		if (b.is_imported)
			ResourceTracker::Shared().SetBuffer(b.imported_key, b.state);
		else if (!b.physical_key.IsNull())
			pool.UpdateBuffer(b.physical_key, b.state);
	}

	backbuffer_handle = GraphTexHandle();

	for (Pass *pass : passes)
		delete pass;

	passes.clear();

	texture_resources.clear();
	texture_versions.clear();

	buffer_resources.clear();
	buffer_versions.clear();

	imported_textures.clear();
	imported_buffers.clear();

	pool.Flush();

	FreePassData();
}

void rnd::Graph::FreePassData()
{
	for (const PassData &data : pass_data)
		data.destroy(data.ptr);

	pass_data.clear();
}

rnd::Pass *rnd::Graph::Add(const String &name, PassType type)
{
	Pass *pass = new Pass();
	pass->graph = this;
	pass->type = type;
	pass->index = passes.size();
	pass->name = name;

	passes.push_back(pass);

	return pass;
}

void rnd::Graph::SetBackbuffer(GraphTexHandle handle)
{
	backbuffer_handle = handle;
}

void rnd::Graph::SetPresentFilter(VkFilter filter)
{
	present_filter = filter;
}

rnd::GraphTexHandle rnd::Graph::CreateTexture(const TextureInfo &info)
{
	GraphTexture texture;
	texture.texture_info = info;
	texture.first_pass_index = RENDER_GRAPH_INVALID_INDEX;
	texture.last_pass_index = RENDER_GRAPH_INVALID_INDEX;
	texture.ref_count = 0;
	texture.is_imported = false;

	GraphTexVersion version;
	version.resource_index = texture_resources.size();
	version.writer_pass = RENDER_GRAPH_INVALID_INDEX;
	version.parent = RENDER_GRAPH_INVALID_INDEX;

	texture_resources.push_back(texture);
	texture_versions.push_back(version);

	GraphTexHandle handle;
	handle.value = texture_versions.size();

	texture_resources.back().latest_version = handle;

	return handle;
}

rnd::GraphBufHandle rnd::Graph::CreateBuffer(const BufferInfo &info)
{
	GraphBuffer buffer;
	buffer.buffer_info = info;
	buffer.first_pass_index = RENDER_GRAPH_INVALID_INDEX;
	buffer.last_pass_index = RENDER_GRAPH_INVALID_INDEX;
	buffer.ref_count = 0;
	buffer.is_imported = false;

	GraphBufVersion version;
	version.resource_index = buffer_resources.size();
	version.writer_pass = RENDER_GRAPH_INVALID_INDEX;
	version.parent = RENDER_GRAPH_INVALID_INDEX;

	buffer_resources.push_back(buffer);
	buffer_versions.push_back(version);

	GraphBufHandle handle;
	handle.value = buffer_versions.size();

	buffer_resources.back().latest_version = handle;

	return handle;
}

rnd::GraphTexHandle rnd::Graph::ImportTexture(gfx::ResourceKey external_key)
{
	gfx::Device *device = gfx::Device::Get();

	for (auto &t : imported_textures) {
		if (t.external_key == external_key)
			return TextureFromHandle(t.handle)->latest_version;
	}

	const gfx::Texture *physical = device->TextureFromKey(external_key);

	DebugLogAssert(log_channel, physical, "Imported texture with key %llu is invalid.", external_key.value);

	GraphTexture texture;
	texture.texture_info.format = physical->format;
	texture.texture_info.size_class = SizeClass_Absolute;
	texture.texture_info.size_x = physical->width;
	texture.texture_info.size_y = physical->height;
	texture.texture_info.size_z = physical->depth;
	texture.texture_info.mips = physical->mipmap_count;
	texture.texture_info.layers = physical->layer_count;
	texture.texture_info.samples = physical->sample_count;

	texture.physical_key = external_key;
	texture.is_imported = true;
	texture.imported_key = external_key;
	texture.first_pass_index = RENDER_GRAPH_INVALID_INDEX;
	texture.last_pass_index = RENDER_GRAPH_INVALID_INDEX;
	texture.ref_count = 0;

	if (!ResourceTracker::Shared().FindTexture(external_key, &texture.state)) {
		texture.state = ResourceState();
		texture.state.layout = VK_IMAGE_LAYOUT_UNDEFINED;
	}

	GraphTexVersion version;
	version.resource_index = texture_resources.size();
	version.writer_pass = RENDER_GRAPH_INVALID_INDEX;
	version.parent = RENDER_GRAPH_INVALID_INDEX;

	texture_resources.push_back(texture);
	texture_versions.push_back(version);

	GraphTexHandle handle;
	handle.value = texture_versions.size();

	texture_resources.back().latest_version = handle;

	GraphImportedTexture entry;
	entry.external_key = external_key;
	entry.handle = handle;

	imported_textures.push_back(entry);

	return handle;
}

rnd::GraphBufHandle rnd::Graph::ImportBuffer(gfx::ResourceKey external_key)
{
	gfx::Device *device = gfx::Device::Get();

	for (auto &b : imported_buffers) {
		if (b.external_key == external_key)
			return BufferFromHandle(b.handle)->latest_version;
	}

	const gfx::Buffer *physical = device->BufferFromKey(external_key);

	DebugLogAssert(log_channel, physical, "Imported buffer with key %llu is invalid.", external_key.value);

	GraphBuffer buffer;

	buffer.buffer_info.size = physical->size;
	buffer.buffer_info.flags = physical->allocation_flags;
	buffer.buffer_info.usage = physical->usage;

	buffer.physical_key = external_key;
	buffer.is_imported = true;
	buffer.imported_key = external_key;
	buffer.first_pass_index = RENDER_GRAPH_INVALID_INDEX;
	buffer.last_pass_index = RENDER_GRAPH_INVALID_INDEX;
	buffer.ref_count = 0;

	if (!ResourceTracker::Shared().FindBuffer(external_key, &buffer.state))
		buffer.state = ResourceState();

	GraphBufVersion version;
	version.resource_index = buffer_resources.size();
	version.writer_pass = RENDER_GRAPH_INVALID_INDEX;
	version.parent = RENDER_GRAPH_INVALID_INDEX;

	buffer_resources.push_back(buffer);
	buffer_versions.push_back(version);

	GraphBufHandle handle;
	handle.value = buffer_versions.size();

	buffer_resources.back().latest_version = handle;

	GraphImportedBuffer entry;
	entry.external_key = external_key;
	entry.handle = handle;

	imported_buffers.push_back(entry);

	return handle;
}

rnd::GraphTexHandle rnd::Graph::PushTexVersion(GraphTexHandle parent, unsigned writer_pass_index)
{
	DebugLogAssert(log_channel, !parent.IsNull(), "Parent handle is null.");
	unsigned parent_ver_index = parent.value - 1;
	DebugLogAssert(log_channel, parent_ver_index < texture_versions.size(), "Parent version is invalid.");

	GraphTexVersion version;
	version.resource_index = texture_versions[parent_ver_index].resource_index;
	version.writer_pass = writer_pass_index;
	version.parent = parent_ver_index;

	texture_versions.push_back(version);

	GraphTexHandle handle;
	handle.value = texture_versions.size();

	texture_resources[version.resource_index].latest_version = handle;

	return handle;
}

rnd::GraphBufHandle rnd::Graph::PushBufVersion(GraphBufHandle parent, unsigned writer_pass_index)
{
	DebugLogAssert(log_channel, !parent.IsNull(), "Parent handle is null.");
	unsigned parent_ver_index = parent.value - 1;
	DebugLogAssert(log_channel, parent_ver_index < buffer_versions.size(), "Parent version is invalid.");

	GraphBufVersion version;
	version.resource_index = buffer_versions[parent_ver_index].resource_index;
	version.writer_pass = writer_pass_index;
	version.parent = parent_ver_index;

	buffer_versions.push_back(version);

	GraphBufHandle handle;
	handle.value = buffer_versions.size();

	buffer_resources[version.resource_index].latest_version = handle;

	return handle;
}

rnd::GraphTexHandle rnd::Graph::MoveSubresource(GraphTexHandle src, GraphTexHandle dst, gfx::SubresourceRange dst_range)
{
	GraphTexture *src_res = TextureFromHandle(src);
	GraphTexture *dst_res = TextureFromHandle(dst);

	const unsigned dst_index = texture_versions[dst.value - 1].resource_index;

	DebugLogAssert(log_channel, src_res != dst_res, "Cannot move a texture into itself.");
	DebugLogAssert(log_channel, !src_res->is_imported && src_res->physical_key.IsNull(), "Move source must be an unallocated transient texture (it will borrow the destination's memory).");
	DebugLogAssert(log_channel, src_res->alias_of == RENDER_GRAPH_INVALID_INDEX, "Texture was already moved.");
	DebugLogAssert(log_channel, RootTextureOf(dst_res) != src_res, "Move would create an alias cycle.");
	DebugLogAssert(log_channel, src.value == src_res->latest_version.value, "Move source is not the latest version.");
	DebugLogAssert(log_channel, dst.value == dst_res->latest_version.value, "Move destination is not the latest version.");
	DebugLogAssert(log_channel, dst_range.mips != VK_REMAINING_MIP_LEVELS && dst_range.layers != VK_REMAINING_ARRAY_LAYERS, "Give MoveSubresource an explicit mip/layer count.");

	Pass *pass = Add("Move Subresource", PassType_Move);

	// No GPU work and no barriers; these edges exist for culling and version validation only.
	pass->AddInputTexture(src, VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE);
	GraphTexHandle new_dst = pass->AddOutputTexture(dst, nullptr, VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE, true);

	src_res->alias_of = dst_index;
	src_res->alias_range = dst_range;
	src_res->alias_pass = pass->index;

	return new_dst;
}

static bool RangesOverlap(const gfx::SubresourceRange &a, const gfx::SubresourceRange &b)
{
	return
		a.base_mip < b.base_mip + b.mips &&
		b.base_mip < a.base_mip + a.mips &&
		a.base_layer < b.base_layer + b.layers &&
		b.base_layer < a.base_layer + a.layers;
}

void rnd::Graph::ResolveAliases(const gfx::Swapchain &swapchain)
{
	// if the move pass is culled then nobody consumes the forwarded contents
	// so we gotta undo the alias so that this texture stays as an ordinary standalone instead of dragging the parent's memory in
	for (GraphTexture &t : texture_resources) {
		if (t.alias_of != RENDER_GRAPH_INVALID_INDEX && passes[t.alias_pass]->is_culled)
			t.alias_of = RENDER_GRAPH_INVALID_INDEX;
	}

	for (unsigned i = 0; i < texture_resources.size(); i++) {

		GraphTexture &src = texture_resources[i];

		if (src.alias_of == RENDER_GRAPH_INVALID_INDEX)
			continue;

		GraphTexture &parent = texture_resources[src.alias_of];

		ResolveTextureSize(&src, swapchain);
		ResolveTextureSize(&parent, swapchain);

		const TextureInfo &s = src.texture_info;
		const TextureInfo &p = parent.texture_info;
		const gfx::SubresourceRange &r = src.alias_range;

		const unsigned mip_w = maths::Max(1u, static_cast<unsigned>(p.size_x) >> r.base_mip);
		const unsigned mip_h = maths::Max(1u, static_cast<unsigned>(p.size_y) >> r.base_mip);

		DebugLogAssert(log_channel, s.format == p.format, "Aliased texture format differs from its destination.");
		DebugLogAssert(log_channel, s.samples == p.samples, "Aliased texture sample count differs from its destination.");
		DebugLogAssert(log_channel, static_cast<unsigned>(s.size_x) == mip_w && static_cast<unsigned>(s.size_y) == mip_h, "Aliased texture extent does not match the destination subresource.");
		DebugLogAssert(log_channel, s.mips == r.mips && s.layers == r.layers, "Aliased texture mip/layer count does not match the destination range.");

		// Two live textures in the same subresource would trample each other.
		// Relax this if you ever want sequential reuse.
		for (unsigned j = i + 1; j < texture_resources.size(); j++) {
			const GraphTexture &o = texture_resources[j];
			DebugLogAssert(
				log_channel,
				o.alias_of != src.alias_of || !RangesOverlap(r, o.alias_range),
				"Two textures were moved into overlapping subresources."
			);
		}
	}
}

rnd::GraphTexture *rnd::Graph::RootTextureOf(GraphTexture *texture, gfx::SubresourceRange *range)
{
	while (texture->alias_of != RENDER_GRAPH_INVALID_INDEX) {
		if (range) {
			gfx::SubresourceRange r = *range;

			r.base_mip = texture->alias_range.base_mip + range->base_mip;
			r.base_layer = texture->alias_range.base_layer + range->base_layer;

			if (range->mips == gfx::SubresourceRange::REMAINING)
				r.mips = texture->alias_range.mips - range->base_mip;

			if (range->layers == gfx::SubresourceRange::REMAINING)
				r.layers = texture->alias_range.layers - range->base_layer;

			*range = r;
		}
		texture = &texture_resources[texture->alias_of];
	}
	return texture;
}

const rnd::GraphTexture *rnd::Graph::RootTextureOf(const GraphTexture *texture, gfx::SubresourceRange *range) const
{
	while (texture->alias_of != RENDER_GRAPH_INVALID_INDEX) {
		if (range) {
			gfx::SubresourceRange r = *range;

			r.base_mip = texture->alias_range.base_mip + range->base_mip;
			r.base_layer = texture->alias_range.base_layer + range->base_layer;

			if (range->mips == gfx::SubresourceRange::REMAINING)
				r.mips = texture->alias_range.mips - range->base_mip;

			if (range->layers == gfx::SubresourceRange::REMAINING)
				r.layers = texture->alias_range.layers - range->base_layer;

			*range = r;
		}
		texture = &texture_resources[texture->alias_of];
	}
	return texture;
}

void rnd::Graph::Compile(const gfx::Swapchain &swapchain)
{
	ValidateVersions();
	CullPasses();
	ResolveAliases(swapchain);
	ComputeLifetimes();
	AllocateResources(swapchain);
	GenerateBarriers();
}

void rnd::Graph::ValidateVersions() const
{
	auto check_not_moved = [&](const Pass *pass, GraphTexHandle h) -> void {
		const GraphTexture *res = TextureFromHandle(h);
		DebugLogAssert(
			log_channel,
			res->alias_pass == RENDER_GRAPH_INVALID_INDEX || pass->index <= res->alias_pass,
			"Pass \"%s\" uses a texture after it was moved. Use the handle MoveSubresource returned!!1111!!",
			pass->name.c_str()
		);
	};

	Vector<unsigned> tex_current(texture_resources.size(), RENDER_GRAPH_INVALID_INDEX);
	Vector<unsigned> buf_current(buffer_resources.size(), RENDER_GRAPH_INVALID_INDEX);

	for (unsigned v = 0; v < texture_versions.size(); v++) {
		if (texture_versions[v].parent == RENDER_GRAPH_INVALID_INDEX)
			tex_current[texture_versions[v].resource_index] = v;
	}

	for (unsigned v = 0; v < buffer_versions.size(); v++) {
		if (buffer_versions[v].parent == RENDER_GRAPH_INVALID_INDEX)
			buf_current[buffer_versions[v].resource_index] = v;
	}

	for (const Pass *pass : passes) {

		// Reads are checked before writes, same order the barriers are generated in.

		for (const PassTextureEdge &inp : pass->input_textures) {

			check_not_moved(pass, inp.handle);

			unsigned v = inp.handle.value - 1;
			unsigned r = texture_versions[v].resource_index;

			DebugLogAssert(
				log_channel, v == tex_current[r],
				"Pass \"%s\" reads a stale texture version (a later pass already overwrote it).",
				pass->name.c_str()
			);

			DebugLogAssert(
				log_channel, !TexVersionIsUnwritten(inp.handle) || texture_resources[r].is_imported,
				"Pass \"%s\" reads a texture that nothing has written yet.",
				pass->name.c_str()
			);
		}

		for (const PassBufferEdge &inp : pass->input_buffers) {

			unsigned v = inp.handle.value - 1;
			unsigned r = buffer_versions[v].resource_index;

			DebugLogAssert(
				log_channel, v == buf_current[r],
				"Pass \"%s\" reads a stale buffer version (a later pass already overwrote it).",
				pass->name.c_str()
			);

			DebugLogAssert(
				log_channel, !BufVersionIsUnwritten(inp.handle) || buffer_resources[r].is_imported,
				"Pass \"%s\" reads a buffer that nothing has written yet.",
				pass->name.c_str()
			);
		}

		for (const PassTextureEdge &out : pass->output_textures) {
			GraphTexHandle handles[2] = { out.handle, out.resolve_handle };

			for (GraphTexHandle h : handles) {
				if (h.IsNull())
					continue;

				check_not_moved(pass, h);

				unsigned v = h.value - 1;
				unsigned r = texture_versions[v].resource_index;

				DebugLogAssert(
					log_channel, texture_versions[v].parent == tex_current[r],
					"Pass \"%s\" writes on top of a stale texture version (forked history). "
					"Use the handle returned by the previous write.",
					pass->name.c_str()
				);

				tex_current[r] = v;
			}
		}

		for (const PassBufferEdge &out : pass->output_buffers) {
			unsigned v = out.handle.value - 1;
			unsigned r = buffer_versions[v].resource_index;

			DebugLogAssert(
				log_channel, buffer_versions[v].parent == buf_current[r],
				"Pass \"%s\" writes on top of a stale buffer version (forked history). "
				"Use the handle returned by the previous write.",
				pass->name.c_str()
			);

			buf_current[r] = v;
		}
	}
}

void rnd::Graph::MarkTexVersionNeeded(GraphTexHandle handle)
{
	if (!handle.IsNull())
		texture_versions[handle.value - 1].needed = true;
}

void rnd::Graph::MarkBufVersionNeeded(GraphBufHandle handle)
{
	if (!handle.IsNull())
		buffer_versions[handle.value - 1].needed = true;
}

void rnd::Graph::CullPasses()
{
	for (auto &v : texture_versions)
		v.needed = false;

	for (auto &v : buffer_versions)
		v.needed = false;

	MarkTexVersionNeeded(backbuffer_handle);

	for (int i = static_cast<int>(passes.size()) - 1; i >= 0; i--) {
		Pass *pass = passes[i];

		bool alive = false;

		for (const PassTextureEdge &out : pass->output_textures) {
			if (texture_versions[out.handle.value - 1].needed || TextureFromHandle(out.handle)->is_imported)
				alive = true;

			if (!out.resolve_handle.IsNull()) {
				if (texture_versions[out.resolve_handle.value - 1].needed || TextureFromHandle(out.resolve_handle)->is_imported)
					alive = true;
			}
		}

		for (const PassBufferEdge &out : pass->output_buffers) {
			if (buffer_versions[out.handle.value - 1].needed || BufferFromHandle(out.handle)->is_imported)
				alive = true;
		}

		if (!pass->has_side_effects)
			pass->is_culled = !alive;
		else
			pass->is_culled = false;

		if (!alive)
			continue;

		for (const PassTextureEdge &inp : pass->input_textures)
			MarkTexVersionNeeded(inp.handle);

		for (const PassBufferEdge &inp : pass->input_buffers)
			MarkBufVersionNeeded(inp.handle);

		for (const PassTextureEdge &out : pass->output_textures) {
			if (!out.preserves_contents)
				continue;

			unsigned parent = texture_versions[out.handle.value - 1].parent;

			if (parent != RENDER_GRAPH_INVALID_INDEX)
				texture_versions[parent].needed = true;

			// A resolve target is always fully overwritten, so its parent is not needed.
		}

		for (const PassBufferEdge &out : pass->output_buffers) {
			if (!out.preserves_contents)
				continue;

			unsigned parent = buffer_versions[out.handle.value - 1].parent;

			if (parent != RENDER_GRAPH_INVALID_INDEX)
				buffer_versions[parent].needed = true;
		}
	}
}

void rnd::Graph::ComputeLifetimes()
{
	for (auto &t : texture_resources) {
		t.first_pass_index = RENDER_GRAPH_INVALID_INDEX;
		t.last_pass_index = RENDER_GRAPH_INVALID_INDEX;
		t.ref_count = 0;
	}

	for (auto &b : buffer_resources) {
		b.first_pass_index = RENDER_GRAPH_INVALID_INDEX;
		b.last_pass_index = RENDER_GRAPH_INVALID_INDEX;
		b.ref_count = 0;
	}

	auto touch_tex = [](GraphTexture *t, unsigned i) -> void {
		if (t->first_pass_index == RENDER_GRAPH_INVALID_INDEX)
			t->first_pass_index = i;
		t->last_pass_index = i;
		t->ref_count++;
	};

	auto touch_buf = [](GraphBuffer *b, unsigned i) -> void {
		if (b->first_pass_index == RENDER_GRAPH_INVALID_INDEX)
			b->first_pass_index = i;
		b->last_pass_index = i;
		b->ref_count++;
	};

	for (unsigned i = 0; i < passes.size(); i++) {
		const Pass *pass = passes[i];

		if (pass->is_culled)
			continue;

		for (const PassTextureEdge &e : pass->input_textures)
			touch_tex(RootTextureOf(TextureFromHandle(e.handle)), i);

		for (const PassTextureEdge &e : pass->output_textures) {
			touch_tex(RootTextureOf(TextureFromHandle(e.handle)), i);

			if (!e.resolve_handle.IsNull())
				touch_tex(RootTextureOf(TextureFromHandle(e.resolve_handle)), i);
		}

		for (const PassBufferEdge &e : pass->input_buffers)
			touch_buf(BufferFromHandle(e.handle), i);

		for (const PassBufferEdge &e : pass->output_buffers)
			touch_buf(BufferFromHandle(e.handle), i);
	}

	// The backbuffer is read by the present blit after the last pass.
	if (!backbuffer_handle.IsNull()) {
		GraphTexture *bb = TextureFromHandle(backbuffer_handle);
		bb->last_pass_index = passes.empty() ? 0 : static_cast<unsigned>(passes.size() - 1);
		bb->ref_count++;
	}
}

void rnd::Graph::ResolveTextureSize(GraphTexture *t, const gfx::Swapchain &swapchain)
{
	TextureInfo *info = &t->texture_info;

	if (info->size_class == SizeClass_SwapchainRelative) {
		info->size_x *= static_cast<float>(swapchain.GetWidth());
		info->size_y *= static_cast<float>(swapchain.GetHeight());
		info->size_z = 1.f;
	} else if (info->size_class == SizeClass_Relative) {

		DebugLogAssert(
			log_channel,
			!info->relative_to.IsNull(),
			"Cannot have SizeClass_Relative with a null relative_to handle."
		);

		GraphTexture *base = TextureFromHandle(info->relative_to);

		DebugLogAssert(log_channel, base != t, "Texture cannot be relative to itself.");

		ResolveTextureSize(base, swapchain);

		info->size_x *= base->texture_info.size_x;
		info->size_y *= base->texture_info.size_y;
		info->size_z *= base->texture_info.size_z;
	} else {
		return; // already absolute
	}

	info->size_x = maths::Max(1.f, floorf(info->size_x));
	info->size_y = maths::Max(1.f, floorf(info->size_y));
	info->size_z = maths::Max(1.f, floorf(info->size_z));

	info->size_class = SizeClass_Absolute;
	info->relative_to = GraphTexHandle();
}

void rnd::Graph::AllocateResources(const gfx::Swapchain &swapchain)
{
	for (Pass *pass : passes) {

		if (pass->is_culled)
			continue;

		for (auto &out : pass->output_textures) {
			GraphTexHandle handles[2] = { out.handle, out.resolve_handle };

			for (GraphTexHandle h : handles) {
				if (h.IsNull())
					continue;

				GraphTexture *root = RootTextureOf(TextureFromHandle(h));

				if (root->is_imported || !root->physical_key.IsNull())
					continue;

				ResolveTextureSize(root, swapchain);
				root->physical_key = pool.AcquireTexture(root->texture_info, &root->state);
			}
		}

		for (auto &out : pass->output_buffers) {
			GraphBuffer *b = BufferFromHandle(out.handle);

			if (b->is_imported || !b->physical_key.IsNull())
				continue;

			b->physical_key = pool.AcquireBuffer(b->buffer_info, &b->state);
		}

		for (auto &inp : pass->input_textures) {
			DebugLogAssert(
				log_channel, !RootTextureOf(TextureFromHandle(inp.handle))->physical_key.IsNull(),
				"Pass \"%s\" reads a texture with no physical allocation (never written by a live pass).",
				pass->name.c_str()
			);
		}

		for (auto &inp : pass->input_buffers) {
			DebugLogAssert(
				log_channel, !BufferFromHandle(inp.handle)->physical_key.IsNull(),
				"Pass \"%s\" reads a buffer with no physical allocation (never written by a live pass).",
				pass->name.c_str()
			);
		}
	}
}

void rnd::Graph::GenerateBarriers()
{
	for (Pass *pass : passes) {

		if (pass->is_culled)
			continue;

		if (pass->type == PassType_Move)
			continue;


		// Reads

		for (auto &t : pass->input_textures)
			SyncTextureRead(*pass, t);

		for (auto &b : pass->input_buffers)
			SyncBufferRead(*pass, b);


		// Writes

		for (auto &t : pass->output_textures) {
			SyncTextureWrite(*pass, t);

			/*
			 * CmdBuffer::EndRendering also writes to the resolve target
			 * implicitly, so it needs a barrier as well.
			 */

			if (!t.resolve_handle.IsNull()) {

				PassTextureEdge resolve_edge = t;

				resolve_edge.handle = t.resolve_handle;
				resolve_edge.layout = t.resolve_layout;

				resolve_edge.state.stage =
					VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;

				resolve_edge.state.access =
					VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT |
					VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;

				resolve_edge.resolve_handle = GraphTexHandle();
				resolve_edge.should_clear = false;

				SyncTextureWrite(*pass, resolve_edge);
			}
		}

		for (auto &b : pass->output_buffers)
			SyncBufferWrite(*pass, b);
	}
}

static VkPipelineStageFlags2 PriorStage(const rnd::ResourceState *st, VkPipelineStageFlags2 known)
{
	if (known != 0)
		return known;

	if (st->layout == VK_IMAGE_LAYOUT_UNDEFINED)
		return VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;

	return VK_PIPELINE_STAGE_2_NONE;
}

static bool IsCovered(const rnd::ResourceState *st, const gfx::AccessState &dst)
{
	return (dst.stage & ~st->visible_stages) == 0 && (dst.access & ~st->visible_access) == 0;
}

void rnd::Graph::SyncTextureRead(Pass &pass, const PassTextureEdge &edge)
{
	gfx::Device *device = gfx::Device::Get();

	GraphTexture *root = RootTextureOf(TextureFromHandle(edge.handle));

	if (root->physical_key.IsNull())
		return;

	ResourceState *st = &root->state;

	const VkImageLayout target_layout = VK_IMAGE_LAYOUT_GENERAL;
	const bool layout_change = st->layout != target_layout;
	const bool has_write = st->write_access != 0;

	if (layout_change || (has_write && !IsCovered(st, edge.state))) {

		gfx::AccessState src = {};

		// A layout transition is itself a write, so it must also wait for earlier readers (WAR).
		src.stage = PriorStage(st, st->write_stage | (layout_change ? st->read_stages : 0));
		src.access = st->write_access;

		if (!has_write && st->layout == VK_IMAGE_LAYOUT_UNDEFINED)
			src.access = VK_ACCESS_2_MEMORY_WRITE_BIT; // prior users of this memory

		const gfx::Texture *physical = device->TextureFromKey(root->physical_key);

		/*
		 * YES I DO THE BARRIER FOR THE ENTIRE TEXTURE.
		 * IT MAKES STATE TRACKING INFINITELY EASIER, AND ULTIMATELY
		 * THE COST OF SIMPLY DECLARING YOULL BE READING AND WRITING
		 * TO A TEXTURE IS NOT THAT GREAT TO JUSTIFY A BUGGY PAIN IN
		 * THE ASS ACCESS STATE TRACKING SYSTEM FOR EVERY SUBCOMPONENT
		 * OF THE TEXTURE. THANK YOU AND GOODNIGHT.
		 */
		pass.texture_barriers.push_back(gfx::sync::TextureBarrier(
			physical,
			src, edge.state,
			st->layout, target_layout,
			0, VK_REMAINING_MIP_LEVELS,
			0, VK_REMAINING_ARRAY_LAYERS
		));

		if (layout_change) {
			st->visible_stages = edge.state.stage;
			st->visible_access = edge.state.access;
		} else {
			st->visible_stages |= edge.state.stage;
			st->visible_access |= edge.state.access;
		}

		st->layout = target_layout;
	}

	st->read_stages |= edge.state.stage;
}

void rnd::Graph::SyncTextureWrite(Pass &pass, const PassTextureEdge &edge)
{
	gfx::Device *device = gfx::Device::Get();

	GraphTexture *root = RootTextureOf(TextureFromHandle(edge.handle));

	if (root->physical_key.IsNull())
		return;

	ResourceState *st = &root->state;

	const VkImageLayout target_layout = VK_IMAGE_LAYOUT_GENERAL;
	const bool layout_change = st->layout != target_layout;
	const bool has_write = st->write_access != 0;

	if (has_write || st->read_stages != 0 || layout_change) {

		// WAW (memory dependency on the last write) and/or
		// WAR (execution dependency on the readers since then).

		gfx::AccessState src = {};
		src.stage = PriorStage(st, st->write_stage | st->read_stages);
		src.access = st->write_access;

		if (!has_write && st->layout == VK_IMAGE_LAYOUT_UNDEFINED)
			src.access = VK_ACCESS_2_MEMORY_WRITE_BIT; // first use: previous users writes

		gfx::AccessState dst = {};
		dst.stage = edge.state.stage;
		dst.access = (has_write || layout_change) ? edge.state.access : VK_ACCESS_2_NONE;

		const gfx::Texture *physical = device->TextureFromKey(root->physical_key);

		pass.texture_barriers.push_back(gfx::sync::TextureBarrier(
			physical,
			src, dst,
			st->layout, target_layout,
			0, VK_REMAINING_MIP_LEVELS,
			0, VK_REMAINING_ARRAY_LAYERS
		));

		st->layout = target_layout;
	}

	st->write_stage = edge.state.stage;
	st->write_access = edge.state.access & GRAPHICS_SYNC_WRITE_ACCESS_MASK;
	st->visible_stages = 0;
	st->visible_access = 0;
	st->read_stages = 0;
}

void rnd::Graph::SyncBufferRead(Pass &pass, const PassBufferEdge &edge)
{
	gfx::Device *device = gfx::Device::Get();

	GraphBuffer *b = BufferFromHandle(edge.handle);

	if (b->physical_key.IsNull())
		return;

	ResourceState *st = &b->state;

	if (st->write_access != 0 && !IsCovered(st, edge.state)) {

		// RAW HAZARD
		// (or a reader stage the last write isn't visible to yet)

		gfx::AccessState src = {};
		src.stage = st->write_stage ? st->write_stage : VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
		src.access = st->write_access;

		const gfx::Buffer *physical = device->BufferFromKey(b->physical_key);

		pass.buffer_barriers.push_back(gfx::sync::BufferBarrier(
			physical,
			src, edge.state,
			edge.offset,
			edge.size ? edge.size : physical->size
		));

		st->visible_stages |= edge.state.stage;
		st->visible_access |= edge.state.access;
	}

	st->read_stages |= edge.state.stage;
}

void rnd::Graph::SyncBufferWrite(Pass &pass, const PassBufferEdge &edge)
{
	gfx::Device *device = gfx::Device::Get();

	GraphBuffer *b = BufferFromHandle(edge.handle);

	if (b->physical_key.IsNull())
		return;

	ResourceState *st = &b->state;

	const bool has_write = st->write_access != 0;

	if (has_write || st->read_stages != 0) {

		gfx::AccessState src = {};
		src.stage = st->write_stage | st->read_stages;
		src.access = st->write_access;

		gfx::AccessState dst = {};
		dst.stage = edge.state.stage;
		dst.access = has_write ? edge.state.access : VK_ACCESS_2_NONE;

		const gfx::Buffer *physical = device->BufferFromKey(b->physical_key);

		pass.buffer_barriers.push_back(gfx::sync::BufferBarrier(
			physical,
			src, dst,
			edge.offset,
			edge.size ? edge.size : physical->size
		));
	}

	st->write_stage = edge.state.stage;
	st->write_access = edge.state.access & GRAPHICS_SYNC_WRITE_ACCESS_MASK;
	st->visible_stages = 0;
	st->visible_access = 0;
	st->read_stages = 0;
}

void rnd::Graph::RecordInto(const gfx::CmdBuffer &cmd)
{
	for (Pass *pass : passes) {

		if (pass->is_culled)
			continue;

		if (pass->type == PassType_Move)
			continue;

		if (!pass->memory_barriers.empty() || !pass->buffer_barriers.empty() || !pass->texture_barriers.empty()) {
			cmd.PipelineBarrier(
				0,
				pass->memory_barriers.size(), pass->memory_barriers.data(),
				pass->buffer_barriers.size(), pass->buffer_barriers.data(),
				pass->texture_barriers.size(), pass->texture_barriers.data()
			);
		}

		PassContext ctx = {};
		ctx.graph = this;
		ctx.cmd = &cmd;
		ctx.render_info = nullptr;
		ctx.user_data = pass->user_data;

		cmd.BeginLabel(pass->name.c_str());

		if (pass->type == PassType_Graphics) {
			gfx::RenderInfo render_info = BuildRenderingInfo(*pass);

			cmd.BeginRendering(render_info);

			ctx.render_info = &render_info;

			if (pass->record)
				pass->record(ctx);

			cmd.EndRendering();
		} else {
			if (pass->record)
				pass->record(ctx);
		}

		cmd.EndLabel();
	}
}

void rnd::Graph::PresentToSwapchain(const gfx::Swapchain &swapchain, const gfx::CmdBuffer &cmd)
{
	gfx::Device *device = gfx::Device::Get();

	gfx::ResourceKey dst_texture_key = swapchain.GetCurrentFrame().texture_key;
	const gfx::Texture *dst_texture = device->TextureFromKey(dst_texture_key);

	bool has_backbuffer = !backbuffer_handle.IsNull() && !TextureFromHandle(backbuffer_handle)->physical_key.IsNull();

	if (!has_backbuffer) {

		// manually transition the swapchain backbuffer to VK_IMAGE_LAYOUT_PRESENT_SRC_KHR

		gfx::AccessState acquire_src = { VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_NONE };
		gfx::AccessState clear_dst = { VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT };

		VkImageMemoryBarrier2 to_general = gfx::sync::TextureBarrier(
			dst_texture,
			acquire_src,
			clear_dst,
			VK_IMAGE_LAYOUT_UNDEFINED,
			VK_IMAGE_LAYOUT_GENERAL,
			0, 1,
			0, 1
		);

		cmd.PipelineBarrier(0, 0, nullptr, 0, nullptr, 1, &to_general);

		VkClearColorValue black = {};
		VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };

		cmd.ClearColorImage(dst_texture_key, VK_IMAGE_LAYOUT_GENERAL, &black, 1, &range);

		gfx::AccessState present_dst = { VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, VK_ACCESS_2_NONE };

		VkImageMemoryBarrier2 to_present = gfx::sync::TextureBarrier(
			dst_texture, clear_dst, present_dst,
			VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
			0, 1, 0, 1
		);

		cmd.PipelineBarrier(0, 0, nullptr, 0, nullptr, 1, &to_present);

		return;
	}

	GraphTexture *backbuffer = TextureFromHandle(backbuffer_handle);

	DebugLogAssert(log_channel, backbuffer->alias_of == RENDER_GRAPH_INVALID_INDEX, "The backbuffer cannot be an alias.");

	gfx::ResourceKey src_texture_key = backbuffer->physical_key;
	const gfx::Texture *src_texture = device->TextureFromKey(src_texture_key);

	// Backbuffer = Transfer Source
	// Swapchain  = Trandfer Destination

	gfx::AccessState src_src = {};
	src_src.stage = PriorStage(&backbuffer->state, backbuffer->state.write_stage | backbuffer->state.read_stages);
	src_src.access = backbuffer->state.write_access;

	gfx::AccessState src_dst = { VK_PIPELINE_STAGE_2_BLIT_BIT, VK_ACCESS_2_TRANSFER_READ_BIT };

	VkImageMemoryBarrier2 pre_blit_barriers[2] = {};

	pre_blit_barriers[0] = gfx::sync::TextureBarrier(
		src_texture,
		src_src,
		src_dst,
		backbuffer->state.layout,
		VK_IMAGE_LAYOUT_GENERAL,
		0, VK_REMAINING_MIP_LEVELS,
		0, VK_REMAINING_ARRAY_LAYERS
	);

	gfx::AccessState dst_src = { VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_NONE };
	gfx::AccessState dst_dst = { VK_PIPELINE_STAGE_2_BLIT_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT };

	pre_blit_barriers[1] = gfx::sync::TextureBarrier(
		dst_texture,
		dst_src,
		dst_dst,
		VK_IMAGE_LAYOUT_UNDEFINED,
		VK_IMAGE_LAYOUT_GENERAL,
		0, VK_REMAINING_MIP_LEVELS,
		0, VK_REMAINING_ARRAY_LAYERS
	);

	cmd.PipelineBarrier(
		0,
		0, nullptr,
		0, nullptr,
		ArraySize(pre_blit_barriers), pre_blit_barriers
	);


	// Blit the backbuffer to the swapchain.

	VkImageBlit2 blit = {};
	blit.sType = VK_STRUCTURE_TYPE_IMAGE_BLIT_2;

	blit.srcOffsets[0] = { 0, 0, 0 };
	blit.srcOffsets[1] = { static_cast<int>(src_texture->width), static_cast<int>(src_texture->height), 1 };

	blit.dstOffsets[0] = { 0, 0, 0 };
	blit.dstOffsets[1] = { static_cast<int>(dst_texture->width), static_cast<int>(dst_texture->height), 1 };

	blit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	blit.srcSubresource.mipLevel = 0;
	blit.srcSubresource.baseArrayLayer = 0;
	blit.srcSubresource.layerCount = 1;

	blit.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	blit.dstSubresource.mipLevel = 0;
	blit.dstSubresource.baseArrayLayer = 0;
	blit.dstSubresource.layerCount = 1;

	cmd.Blit(src_texture_key, dst_texture_key, 1, &blit, present_filter);

	// The blit is a read: the last write is now visible to BLIT, and the
	// next frame that reuses this texture must wait for the blit (WAR).
	backbuffer->state.layout = VK_IMAGE_LAYOUT_GENERAL;
	backbuffer->state.visible_stages |= VK_PIPELINE_STAGE_2_BLIT_BIT;
	backbuffer->state.visible_access |= VK_ACCESS_2_TRANSFER_READ_BIT;
	backbuffer->state.read_stages |= VK_PIPELINE_STAGE_2_BLIT_BIT;


	// Transition swapchain to present.

	gfx::AccessState present_src = { VK_PIPELINE_STAGE_2_BLIT_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT };
	gfx::AccessState present_dst = { VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, VK_ACCESS_2_NONE };

	VkImageMemoryBarrier2 present_barrier = gfx::sync::TextureBarrier(
		dst_texture,
		present_src,
		present_dst,
		VK_IMAGE_LAYOUT_GENERAL,
		VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
		0, 1,
		0, 1
	);

	cmd.PipelineBarrier(0, 0, nullptr, 0, nullptr, 1, &present_barrier);
}

gfx::ResourceKey rnd::Graph::ResolveTexture(GraphTexHandle handle) const
{
	const GraphTexture *t = TextureFromHandle(handle);
	return t->physical_key;
}

gfx::ResourceKey rnd::Graph::ResolveTextureView(GraphTexHandle handle, gfx::SubresourceRange range) const
{
	gfx::Device *device = gfx::Device::Get();

	const GraphTexture *t = TextureFromHandle(handle);
	const GraphTexture *root = RootTextureOf(t, &range);
	const gfx::Texture *physical = device->TextureFromKey(root->physical_key);

	gfx::TextureViewCreateInfo create_info = {};
	create_info.texture = root->physical_key;
	create_info.range = range;

	if (root == t) {
		create_info.type = physical->DefaultViewType();
	} else {
		// todo: should it always be 2d?
		create_info.type = (t->texture_info.layers == 1) ? VK_IMAGE_VIEW_TYPE_2D : VK_IMAGE_VIEW_TYPE_2D_ARRAY;
	}

	return device->TextureViewFetch(create_info);
}

gfx::ResourceKey rnd::Graph::ResolveBuffer(GraphBufHandle handle) const
{
	const GraphBuffer *b = BufferFromHandle(handle);
	return b->physical_key;
}

rnd::BufferRange rnd::Graph::ResolveBufferRange(GraphBufHandle handle) const
{
	const GraphBuffer *b = BufferFromHandle(handle);

	BufferRange range = {};
	range.buffer = b->physical_key;
	range.size = b->buffer_info.size;
	range.offset = 0;

	return range;
}

gfx::RenderInfo rnd::Graph::BuildRenderingInfo(const Pass &pass) const
{
	gfx::Device *device = gfx::Device::Get();

	gfx::RenderInfo render_info = {};

	render_info.view_mask = pass.multi_view_mask;

	for (auto &out : pass.output_textures) {
		const GraphTexture *t = TextureFromHandle(out.handle);
		const TextureInfo *info = &t->texture_info;

		DebugLogAssert(
			log_channel,
			out.attachment_range.mips == 1 || info->mips == 1,
			"Pass \"%s\" uses a multi-mip view as an attachment. Use Write*Ex with a single-mip range.",
			pass.name.c_str()
		);

		// TODO: right now its just based on the last attachments sample count.
		//       Assumption is that all attachments will already have the same sample count.
		render_info.samples = info->samples;

		render_info.width = maths::Max(1u, static_cast<unsigned>(info->size_x) >> out.attachment_range.base_mip);
		render_info.height = maths::Max(1u, static_cast<unsigned>(info->size_y) >> out.attachment_range.base_mip);

		gfx::ResourceKey view = ResolveTextureView(out.handle, out.attachment_range);

		VkRenderingAttachmentInfo vk_info = {};
		vk_info.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;

		vk_info.loadOp = out.should_clear ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
		vk_info.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

		vk_info.imageView = device->TextureViewFromKey(view)->vk_handle;
		vk_info.imageLayout = VK_IMAGE_LAYOUT_GENERAL;

		if (!out.resolve_handle.IsNull()) {
			gfx::ResourceKey resolve_view = ResolveTextureView(out.resolve_handle, out.attachment_range);

			vk_info.resolveImageView = device->TextureViewFromKey(resolve_view)->vk_handle;
			vk_info.resolveImageLayout = out.resolve_layout;
			vk_info.resolveMode = out.resolve_mode;
		} else {
			vk_info.resolveImageView = VK_NULL_HANDLE;
			vk_info.resolveImageLayout = VK_IMAGE_LAYOUT_UNDEFINED;
			vk_info.resolveMode = VK_RESOLVE_MODE_NONE;
		}

		if (gfx::TextureFormatIsDepth(info->format)) {
			vk_info.clearValue.depthStencil.depth = out.clear.depth;
			vk_info.clearValue.depthStencil.stencil = out.clear.stencil;

			render_info.depth_attachment = vk_info;
			render_info.depth_attachment_format = info->format;
			render_info.has_depth_attachment = true;
		} else {
			vk_info.clearValue.color.float32[0] = out.clear.r;
			vk_info.clearValue.color.float32[1] = out.clear.g;
			vk_info.clearValue.color.float32[2] = out.clear.b;
			vk_info.clearValue.color.float32[3] = out.clear.a;

			DebugLogAssert(
				log_channel,
				render_info.colour_attachment_count < ArraySize(render_info.colour_attachments),
				"Exceeded max number of colour attachments (%u) in render info.",
				ArraySize(render_info.colour_attachments)
			);

			render_info.colour_attachment_formats[render_info.colour_attachment_count] = info->format;
			render_info.colour_attachments[render_info.colour_attachment_count] = vk_info;

			render_info.colour_attachment_count++;
		}
	}

	return render_info;
}
