#pragma once

#include "IsekaiRegionalSettlement.h"
#include <string>
#include <utility>
#include <vector>

namespace IsekaiRegionalSettlement {
    // Decoded publisher output, in native metres. The translation into the
    // partition is performed exactly once when building the gameplay profile.
    struct NativePart {
        std::string id, level, room, source, role;
        DirectX::XMFLOAT3 position{}, size{}, rotation{};
        bool collider = false;
    };
    struct NativeThreshold {
        std::string id, room;
        DirectX::XMFLOAT3 center{}, outwardNormal{};
        std::vector<std::string> support;
        float width = 0;
    };
    struct NativeContent {
        std::string sha256;
        std::vector<NativePart> parts;
        std::vector<NativeThreshold> thresholds;
    };
    bool ReadNativeContent(const Location&, NativeContent& out, std::string& error);
    // Same decoder used for real file reads and malformed-source regressions.
    bool DecodeNativeContent(std::string bytes, NativeContent& out, std::string& error);

    // Select the sole locally reviewed revision BEFORE invoking any reader.
    // Decode into detached storage: an identity mismatch cannot affect a scene.
    template<class Reviews,class Reader>
    const typename Reviews::value_type* ReadReviewedGeometry(const Reviews& reviews,
        const Location& place, Reader read, NativeContent& out, std::string& error) {
        out={};error.clear();
        const typename Reviews::value_type* selected=nullptr;
        for(const auto& r:reviews) {
            if(r.node!=place.node)continue;
            if(selected || r.hostReceipt.empty() || r.geometrySha256.size()!=64)return nullptr;
            for(char c:r.geometrySha256)
                if(!(c>='0'&&c<='9') && !(c>='a'&&c<='f'))return nullptr;
            selected=&r;
        }
        if(!selected || FindByNode(place.node)!=&place)return nullptr;
        NativeContent decoded;
        if(!read(place,decoded,error))return nullptr;
        if(decoded.sha256!=selected->geometrySha256){error="reviewed geometry hash mismatch";return nullptr;}
        if(decoded.thresholds.empty() || decoded.parts.empty()){error="reviewed native entrance or structure missing";return nullptr;}
        out=std::move(decoded);return selected;
    }
}
