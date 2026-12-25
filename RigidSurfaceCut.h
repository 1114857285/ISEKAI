#pragma once

#include <DirectXMath.h>
#include <memory>
#include <string>
#include <vector>

// Closed negative volumes in world metres. Publish a new immutable snapshot
// when the holes change; share it between passes until the next edit.
namespace RigidSurfaceCut {
struct Box {
	DirectX::XMFLOAT3 lower{}, upper{};
};
struct Cut {
	std::string node; // Exact glTF node, or empty for the whole rigid instance.
	Box world;
};
using Plan = std::vector<Cut>;
using Snapshot = std::shared_ptr<const Plan>;

inline bool Active(const Snapshot& cuts) noexcept { return cuts && !cuts->empty(); }
}
