#pragma once

#include "CgltfLoader.h"
#include "IsekaiVirtualGeometryPages.h"
#include <unordered_map>

namespace IsekaiVirtualGeometry {

struct StaticCookInput {
    std::vector<Position> positions;
    std::vector<PageVertex> vertices;
    std::vector<Triangle> triangles;
    std::uint32_t materials{};
};

using CookVertexKey = std::array<std::uint32_t,GeometryVertexWords>;
inline CookVertexKey ExactCookVertexKey(const PageVertex& vertex) noexcept {
    CookVertexKey key{};
    const auto words=PageDetail::Words(vertex);
    for (std::size_t i=0;i<key.size();++i) key[i]=std::bit_cast<std::uint32_t>(words[i]);
    return key;
}
struct CookVertexKeyHash {
    std::size_t operator()(const CookVertexKey& key) const noexcept {
        std::uint64_t hash=14695981039346656037ull;
        for (auto word:key) hash=(hash^word)*1099511628211ull;
        return static_cast<std::size_t>(hash);
    }
};

// An opaque, rigid partition of model-local primitives. Repeated or
// transformed nodes remain on the ordinary renderer.
// Consume the loader's actual fills/generated tangents, not the source accessor.
inline bool ExtractStaticCgltf(const CgltfModelData& model,StaticCookInput& output) {
    output={};
    if (model.meshInstances.empty()||model.meshes.empty()||model.meshes.size()>std::size_t(INT32_MAX)||
        model.materials.empty()||model.materials.size()>=Invalid||!model.skins.empty()||!model.animations.empty()) return false;
    std::vector<bool> covered(model.meshes.size());
    for (const auto& instance:model.meshInstances) {
        if (instance.skinIndex>=0||instance.firstPrimitiveIndex<0||instance.primitiveCount<=0||
            !DirectX::XMMatrixIsIdentity(DirectX::XMLoadFloat4x4(&instance.worldMatrix))) return false;
        const auto first=static_cast<std::size_t>(instance.firstPrimitiveIndex);
        const auto count=static_cast<std::size_t>(instance.primitiveCount);
        if (first>=covered.size()||count>covered.size()-first) return false;
        for (auto i=first;i<first+count;++i) {
            if (covered[i]||model.meshes[i].sourceMeshIndex!=instance.sourceMeshIndex) return false;
            covered[i]=true;
        }
    }
    if (std::find(covered.begin(),covered.end(),false)!=covered.end()) return false;
    StaticCookInput result;
    result.materials=static_cast<std::uint32_t>(model.materials.size());
    for (const auto& mesh:model.meshes) {
        const auto n=mesh.positions.size();
        if (!n||n>=Invalid-result.vertices.size()||mesh.indices.empty()||mesh.indices.size()%3||
            mesh.materialIndex<0||
            static_cast<std::size_t>(mesh.materialIndex)>=model.materials.size()||
            model.materials[mesh.materialIndex].alphaMode!=CgltfAlphaMode::Opaque||
            !mesh.morphTargets.empty()||mesh.normals.size()!=n||mesh.tangents.size()!=n||mesh.texcoords.size()!=n) return false;
        // Some exporters repeat corners even when every renderer attribute is
        // identical. Canonicalize only exact complete tuples within a primitive;
        // no position-only welding, tolerance, tangent recalculation or seam loss.
        std::unordered_map<CookVertexKey,std::uint32_t,CookVertexKeyHash> unique;
        unique.reserve(n);
        std::vector<std::uint32_t> remap(n);
        for (std::size_t i=0;i<n;++i) {
            const auto p=mesh.positions[i],nrm=mesh.normals[i],t=mesh.tangents[i],uv=mesh.texcoords[i];
            PageVertex v{{p.x,p.y,p.z},{nrm.x,nrm.y,nrm.z},{t.x,t.y,t.z,t.w},{uv.x,uv.y,uv.z,uv.w}};
            for (const auto f:PageDetail::Words(v)) if (!std::isfinite(f)) return false;
            const auto [found,added]=unique.try_emplace(ExactCookVertexKey(v),static_cast<std::uint32_t>(result.vertices.size()));
            remap[i]=found->second;
            if (added) {
                result.positions.push_back(v.position);
                result.vertices.push_back(v);
            }
        }
        for (std::size_t i=0;i<mesh.indices.size();i+=3) {
            Triangle triangle{{},static_cast<std::uint32_t>(mesh.materialIndex)};
            for (unsigned corner=0;corner<3;++corner) {
                const auto id=mesh.indices[i+corner];
                if (id>=n) return false;
                triangle.vertices[corner]=remap[id];
            }
            result.triangles.push_back(triangle);
        }
    }
    output=std::move(result);
    return true;
}
}
