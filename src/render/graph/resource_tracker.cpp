#include "render/graph/resource_tracker.h"
#include "core/log.h"

rnd::ResourceTracker::ResourceTracker()
	: lock()
	, textures()
	, buffers()
{
}

rnd::ResourceTracker &rnd::ResourceTracker::Shared()
{
	static ResourceTracker instance;
	return instance;
}

bool rnd::ResourceTracker::FindTexture(gfx::ResourceKey key, ResourceState *out_state) const
{
	SpinLockScope scope(lock);

	for (auto &t : textures) {
		if (key == t.key) {
			*out_state = t.state;
			return true;
		}
	}

	return false;
}

bool rnd::ResourceTracker::FindBuffer(gfx::ResourceKey key, ResourceState *out_state) const
{
	SpinLockScope scope(lock);

	for (auto &b : buffers) {
		if (key == b.key) {
			*out_state = b.state;
			return true;
		}
	}

	return false;
}

void rnd::ResourceTracker::SetTexture(gfx::ResourceKey key, const ResourceState &state)
{
	SpinLockScope scope(lock);

	for (auto &t : textures) {
		if (key == t.key) {
			t.state = state;
			return;
		}
	}

	TrackedTexture t;
	t.key = key;
	t.state = state;

	textures.push_back(t);
}

void rnd::ResourceTracker::SetBuffer(gfx::ResourceKey key, const ResourceState &state)
{
	SpinLockScope scope(lock);

	for (auto &b : buffers) {
		if (key == b.key) {
			b.state = state;
			return;
		}
	}

	TrackedBuffer b;
	b.key = key;
	b.state = state;

	buffers.push_back(b);
}

void rnd::ResourceTracker::Forget(gfx::ResourceKey key)
{
	SpinLockScope scope(lock);

	for (unsigned i = 0; i < textures.size(); i++) {
		if (textures[i].key == key) {
			textures[i] = textures.back();
			textures.pop_back();
			break;
		}
	}

	for (unsigned i = 0; i < buffers.size(); i++) {
		if (buffers[i].key == key) {
			buffers[i] = buffers.back();
			buffers.pop_back();
			break;
		}
	}
}
