#ifndef RENDER_GRAPH_RESOURCE_TRACKER_H
#define RENDER_GRAPH_RESOURCE_TRACKER_H

#include "core/types.h"
#include "graphics/resource_key.h"
#include "render/graph/graph_types.h"
#include "container/vector.h"
#include "os/spin_lock.h"

#define RENDER_TRACKER_MAX_TRACKED 128

namespace rnd {

struct TrackedTexture {
	gfx::ResourceKey key;
	ResourceState state;
};

struct TrackedBuffer {
	gfx::ResourceKey key;
	ResourceState state;
};

class ResourceTracker {
public:
	ResourceTracker();

	ResourceTracker(const ResourceTracker &) = delete;
	ResourceTracker &operator=(const ResourceTracker &) = delete;

	// singleton so that imported resource state survives
	// across different graphs etc.
	static ResourceTracker &Shared();

	bool FindTexture(gfx::ResourceKey key, ResourceState *out_state) const;
	bool FindBuffer(gfx::ResourceKey key, ResourceState *out_state) const;

	void SetTexture(gfx::ResourceKey key, const ResourceState &state);
	void SetBuffer(gfx::ResourceKey key, const ResourceState &state);

	// when an imported resource gets destroyed so
	// that a reused key doesn't inherit the stale tracked state.
	void Forget(gfx::ResourceKey key);

private:
	mutable SpinLock lock; // todo: hack

	Vector<TrackedTexture> textures;
	Vector<TrackedBuffer> buffers;
};

}

#endif // RENDER_GRAPH_RESOURCE_TRACKER_H
