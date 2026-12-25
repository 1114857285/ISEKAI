#pragma once
#include "NiagaraLocalResources.h"
#include "VfxSourceMeshGeometry.h"
namespace VfxSource {
// Called on the engine thread. CPU instrumentation and GPU upload must use the
// same verified geometry, not two unrelated bounds or scene-default model sizes.
inline const Geometry* VerifiedGeometry(const std::string& key) {
	static std::map<std::string, Geometry> cache;
	const auto found=cache.find(key);
	if (found!=cache.end()) return found->second.vertices.empty() ? nullptr : &found->second;
	if (cache.size()>=32 || key.empty()) return nullptr;
	auto& mesh=cache[key];
	return NiagaraLocal::VerifiedBlob(key,true) && DecodeIndexedGlb(key,mesh) ? &mesh : nullptr;
}
}
