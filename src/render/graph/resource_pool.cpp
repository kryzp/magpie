#include "render/graph/resource_pool.h"
#include "graphics/device.h"

rnd::ResourcePool::ResourcePool()
	: current_frame(0)
	, gpu_completed_time(0)
	, flush_count(0)
{
}

rnd::ResourcePool::~ResourcePool()
{
	gfx::Device *device = gfx::Device::Get();

	for (PooledTexture &t : textures) {
		device->TextureDestroy(t.key);
		t.key = gfx::ResourceKey::Null();
	}

	for (PooledBuffer &b : buffers) {
		device->BufferDestroy(b.key);
		b.key = gfx::ResourceKey::Null();
	}

	textures.clear();
	buffers.clear();
}

void rnd::ResourcePool::EvictUnused()
{
	gfx::Device *device = gfx::Device::Get();

	for (unsigned i = 0; i < textures.size();) {
		PooledTexture &t = textures[i];

		bool stale = (flush_count - t.last_flush_used) >= RENDER_POOL_EVICT_AFTER_FLUSHES;
		bool gpu_done = t.last_frame_used <= gpu_completed_time;

		if (!t.in_use && stale && gpu_done) {
			device->TextureDestroy(t.key);
			textures[i] = textures.back();
			textures.pop_back();
		} else {
			i++;
		}
	}

	for (unsigned i = 0; i < buffers.size();) {
		PooledBuffer &b = buffers[i];

		bool stale = (flush_count - b.last_flush_used) >= RENDER_POOL_EVICT_AFTER_FLUSHES;
		bool gpu_done = b.last_frame_used <= gpu_completed_time;

		if (!b.in_use && stale && gpu_done) {
			device->BufferDestroy(b.key);
			buffers[i] = buffers.back();
			buffers.pop_back();
		} else {
			i++;
		}
	}
}

void rnd::ResourcePool::Flush()
{
	gfx::Device *device = gfx::Device::Get();

	current_frame = device->LastSubmittedFrame() + 1;
	gpu_completed_time = device->GPUCompletedFrame();

	for (PooledTexture &t : textures)
		t.in_use = false;

	for (PooledBuffer &b : buffers)
		b.in_use = false;

	flush_count++;

	EvictUnused();
}

gfx::ResourceKey rnd::ResourcePool::AcquireTexture(const TextureInfo &info, ResourceState *out_state)
{
	for (PooledTexture &t : textures) {
		bool gpu_done = t.last_frame_used <= gpu_completed_time;

		if (!t.in_use && gpu_done && info == t.info) {
			t.in_use = true;
			t.last_frame_used = current_frame;
			t.last_flush_used = flush_count;

			if (out_state)
				*out_state = t.state;

			return t.key;
		}
	}

	gfx::TextureAllocInfo alloc_info;
	alloc_info.width = info.size_x;
	alloc_info.height = info.size_y;
	alloc_info.depth = info.size_z;
	alloc_info.format = info.format;
	alloc_info.type = info.size_z > 1 ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
	alloc_info.tiling = VK_IMAGE_TILING_OPTIMAL;
	alloc_info.mipmaps = info.mips;
	alloc_info.layers = info.layers;
	alloc_info.samples = info.samples;
	alloc_info.flags = info.flags;

	PooledTexture texture;
	texture.key = gfx::Device::Get()->TextureAlloc(alloc_info);
	texture.info = info;
	texture.in_use = true;
	texture.last_frame_used = current_frame;
	texture.last_flush_used = flush_count;
	texture.state = ResourceState();
	texture.state.layout = VK_IMAGE_LAYOUT_UNDEFINED;

	if (out_state)
		*out_state = texture.state;

	textures.push_back(texture);

	return texture.key;
}

gfx::ResourceKey rnd::ResourcePool::AcquireBuffer(const BufferInfo &info, ResourceState *out_state)
{
	for (PooledBuffer &b : buffers) {
		bool gpu_done = b.last_frame_used <= gpu_completed_time;

		if (!b.in_use && gpu_done && info == b.info) {
			b.in_use = true;
			b.last_frame_used = current_frame;
			b.last_flush_used = flush_count;

			if (out_state)
				*out_state = b.state;

			return b.key;
		}
	}

	gfx::BufferAllocInfo alloc_info;
	alloc_info.usage = info.usage;
	alloc_info.flags = info.flags;
	alloc_info.size = info.size;

	PooledBuffer buffer;
	buffer.key = gfx::Device::Get()->BufferAlloc(alloc_info);
	buffer.info = info;
	buffer.in_use = true;
	buffer.last_frame_used = current_frame;
	buffer.last_flush_used = flush_count;
	buffer.state = ResourceState();

	if (out_state)
		*out_state = buffer.state;

	buffers.push_back(buffer);

	return buffer.key;
}

void rnd::ResourcePool::UpdateTexture(gfx::ResourceKey key, const ResourceState &state)
{
	for (PooledTexture &t : textures) {
		if (key == t.key) {
			t.state = state;
			return;
		}
	}
}

void rnd::ResourcePool::UpdateBuffer(gfx::ResourceKey key, const ResourceState &state)
{
	for (PooledBuffer &b : buffers) {
		if (key == b.key) {
			b.state = state;
			return;
		}
	}
}
