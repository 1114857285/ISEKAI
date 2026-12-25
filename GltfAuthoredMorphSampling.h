#pragma once

#include "CgltfLoader.h"
#include <algorithm>
#include <cmath>

// Node-indexed weights in the exact target asset, independent of the skeleton
// palette. Empty node entries do not have an authored correction binding.
using GltfAuthoredMorphWeights = std::vector<std::vector<float>>;

namespace GltfAuthoredMorph {

inline GltfAuthoredMorphWeights Sample(const GltfAuthoredMorphWeights& defaults,
    const std::vector<CgltfAnimationData>& animations, int sourceIndex, float sampleTime) {
    auto weights = defaults;
    if (weights.empty() || sourceIndex < 0 || static_cast<size_t>(sourceIndex) >= animations.size() ||
        !std::isfinite(sampleTime)) return weights;
    for (const auto& channel : animations[sourceIndex].channels) {
        const auto node = static_cast<size_t>(channel.targetNodeIndex);
        // The authored Wayfarer export uses LINEAR. Do not approximate another
        // interpolation type in this correction lane.
        if (channel.targetPath != "weights" || channel.interpolation != "linear" ||
            node >= weights.size() || weights[node].empty()) continue;
        std::vector<float> sample;
        if (SampleCgltfMorphWeightChannel(channel, sampleTime, sample) &&
            sample.size() == weights[node].size() &&
            std::all_of(sample.begin(), sample.end(), [](float x) { return std::isfinite(x); }))
            weights[node].swap(sample);
    }
    return weights;
}

inline bool Blend(GltfAuthoredMorphWeights& target, const GltfAuthoredMorphWeights& other, float w) {
    if (!std::isfinite(w) || w < 0.f || w > 1.f || target.size() != other.size()) return false;
    for (size_t node = 0; node < target.size(); ++node)
        if (target[node].size() != other[node].size()) return false;
    if (w == 0.f) return true;
    for (size_t node = 0; node < target.size(); ++node) {
        for (size_t i = 0; i < target[node].size(); ++i) {
            const auto a = target[node][i], b = other[node][i];
            target[node][i] = w == 1.f ? b : a + (b - a) * w;
        }
    }
    return true;
}

} // namespace GltfAuthoredMorph
