#pragma once

#include <DirectXMath.h>
#include <array>
#include <cstddef>

// Construct on the stack for one actor's final pose only. Node identity is a
// sufficient key within that lifetime; no cached transform survives a new
// actor, root, pose, scale or reference pose. Invalid nodes are memoized too.
template <size_t NodeCount>
class CubeRigAttachmentFrameCache {
public:
	template <typename Builder>
	const DirectX::XMMATRIX* GetOrBuild(size_t nodeIndex, Builder&& build) {
		if (nodeIndex >= NodeCount) return nullptr;
		Entry& entry = entries_[nodeIndex];
		if (!entry.evaluated) {
			entry.evaluated = true;
			entry.valid = build(entry.world);
		}
		return entry.valid ? &entry.world : nullptr;
	}

private:
	struct Entry {
		DirectX::XMMATRIX world;
		bool evaluated = false;
		bool valid = false;
	};
	std::array<Entry, NodeCount> entries_;
};
