#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <initializer_list>
#include <string>
#include <utility>
#include <unordered_set>
#include <vector>

struct RenderFrameContext;

enum class TransparentPacketSource { Gltf, EffectsAlpha, FoliageAlpha, PrimitiveCameraNear };

// Frame-local command-recording packets, not GPU completion or triangle sorting.
// The owner must retain referenced renderer/runtime/prepared data until Execute.
class TransparentDrawQueue {
public:
    TransparentDrawQueue() = default;
    TransparentDrawQueue(const TransparentDrawQueue&) = delete;
    TransparentDrawQueue& operator=(const TransparentDrawQueue&) = delete;
    using Record = std::function<bool(const RenderFrameContext&)>;
    struct Packet {
        float viewDepth = 0.0f;
        TransparentPacketSource source = TransparentPacketSource::Gltf;
        std::uint64_t ownerKey = 0, instanceKey = 0, drawKey = 0, sequence = 0;
        Record record;
        std::string tag;
        bool consumed = false, callbackSucceeded = false;
    };
    struct Stats {
        std::size_t enqueued = 0, rejected = 0, consumed = 0, callbackSucceeded = 0;
    };

    bool BeginFrame(std::uint64_t serial) {
        if (mExecuting || (mHasFrame && serial == mFrameSerial)) return false;
        mFrameSerial = serial;
        mHasFrame = true;
        mPackets.clear();
        mKeys.clear();
        mStats = {};
        mExecuted = false;
        return true;
    }
    void SetAuditEnabled(bool enabled) { mAuditEnabled = enabled; }
    std::uint64_t GetFrameSerial() const { return mFrameSerial; }
    const Stats& GetStats() const { return mStats; }
    const std::vector<Packet>& GetPackets() const { return mPackets; }
    static const char* SourceName(TransparentPacketSource source) {
        switch (source) {
        case TransparentPacketSource::Gltf: return "gltf";
        case TransparentPacketSource::EffectsAlpha: return "effects_alpha";
        case TransparentPacketSource::FoliageAlpha: return "foliage_alpha";
        case TransparentPacketSource::PrimitiveCameraNear: return "primitive_camera_near";
        default: return "unknown";
        }
    }

    bool Enqueue(float viewDepth, TransparentPacketSource source,
        std::uint64_t ownerKey, std::uint64_t instanceKey, std::uint64_t drawKey, Record record, std::string tag = {}) {
        if (!mHasFrame || mExecuting || mExecuted || !std::isfinite(viewDepth) || !record) {
            ++mStats.rejected;
            return false;
        }
        // Hash identity instead of scanning O(N^2) for large particle/foliage lists.
        if (!mKeys.insert(Key{ source, ownerKey, instanceKey, drawKey }).second) {
            ++mStats.rejected;
            return false;
        }
        Packet packet;
        packet.viewDepth = viewDepth;
        packet.source = source;
        packet.ownerKey = ownerKey;
        packet.instanceKey = instanceKey;
        packet.drawKey = drawKey;
        packet.sequence = static_cast<std::uint64_t>(mPackets.size());
        packet.record = std::move(record);
        packet.tag = std::move(tag);
        mPackets.push_back(std::move(packet));
        ++mStats.enqueued;
        return true;
    }

    std::size_t Execute(const RenderFrameContext& ctx) {
        if (!mHasFrame || mExecuting || mExecuted) return 0;
        mExecuting = true;
        // Close recording before invoking user callbacks, including an exception.
        mExecuted = true;
        struct ExecutingGuard { bool& value; ~ExecutingGuard() { value = false; } } guard{ mExecuting };
        // Equal depths retain global submission order, never renderer/pose order.
        std::stable_sort(mPackets.begin(), mPackets.end(),
            [](const Packet& a, const Packet& b) { return a.viewDepth > b.viewDepth; });
        for (Packet& packet : mPackets) {
            packet.consumed = true; // Set before callback; reentrant Execute cannot duplicate it.
            ++mStats.consumed;
            packet.callbackSucceeded = packet.record(ctx);
            if (packet.callbackSucceeded) ++mStats.callbackSucceeded;
            if (mAuditEnabled) {
                std::printf("[Transparent.Packet] frame=%llu order=%zu sequence=%llu source=%s tag=%s owner=%llu instance=%llu draw=%llu depth=%.6f consumed=1 callback_succeeded=%d gpu_completion=unverified\n",
                    static_cast<unsigned long long>(mFrameSerial), mStats.consumed - 1,
                    static_cast<unsigned long long>(packet.sequence), SourceName(packet.source), packet.tag.c_str(),
                    static_cast<unsigned long long>(packet.ownerKey), static_cast<unsigned long long>(packet.instanceKey),
                    static_cast<unsigned long long>(packet.drawKey), packet.viewDepth, packet.callbackSucceeded ? 1 : 0);
            }
        }
        return mStats.callbackSucceeded;
    }

private:
    struct Key {
        TransparentPacketSource source;
        std::uint64_t owner, instance, draw;
        bool operator==(const Key& other) const {
            return source == other.source && owner == other.owner && instance == other.instance && draw == other.draw;
        }
    };
    struct KeyHash {
        std::size_t operator()(const Key& key) const {
            std::size_t hash = static_cast<std::size_t>(key.source);
            for (std::uint64_t value : { key.owner, key.instance, key.draw })
                hash ^= std::hash<std::uint64_t>{}(value) + static_cast<std::size_t>(0x9e3779b9u) + (hash << 6) + (hash >> 2);
            return hash;
        }
    };
    std::vector<Packet> mPackets;
    std::unordered_set<Key, KeyHash> mKeys;
    Stats mStats;
    std::uint64_t mFrameSerial = 0;
    bool mHasFrame = false, mExecuting = false, mExecuted = false, mAuditEnabled = false;
};
