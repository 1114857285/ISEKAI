#pragma once

#include "GreenfallLakeWave.h"
#include "IsekaiSandboxScale.h"
#include "PrimitiveRenderer.h"
#include "RenderScene.h"

#include <cstdio>

class GreenfallLakePresentation {
public:
    static bool UsesPhysicalSupport(const DirectX::XMFLOAT3& position) {
        const float x = position.x - MinWorldX, z = position.z - MinWorldZ;
        return x >= -3.0f && x <= GreenfallLake::WidthMeters + 3.0f &&
            z >= -3.0f && z <= GreenfallLake::LengthMeters + 3.0f;
    }

    void ResetInteraction() {
        mField = {};
        mContact = {};
        mHasBobber = false;
    }

    void Cast(float playerWorldZ) {
        mBobberZ = std::clamp(playerWorldZ - MinWorldZ, 3.7f, GreenfallLake::LengthMeters - 3.7f);
        mHasBobber = true;
        Disturb(BobberX, mBobberZ, 0.16f, "cast");
    }

    void Tug() {
        if (mHasBobber) Disturb(BobberX, mBobberZ, 0.075f, "line");
    }

    void EndFishing() { mHasBobber = false; }
    void LeaveTown() {
        if (mActive) ResetInteraction();
        mActive = false;
        mWasAnimated = false;
    }

    void TickAndSubmit(RenderScene& scene, PrimitiveRenderer& renderer, ID3D12GraphicsCommandList* cmd,
        const DirectX::XMFLOAT3& feet, bool grounded, const DirectX::XMFLOAT3& camera, float dt,
        bool earthBasin = false) {
        using namespace DirectX;
        const float cx = camera.x - MinWorldX - GreenfallLake::WidthMeters / 2;
        const float cz = camera.z - MinWorldZ - GreenfallLake::LengthMeters / 2;
        const bool animatedRange = cx*cx + camera.y*camera.y + cz*cz <= 65.0f*65.0f;
        mActive = true;
        if (!animatedRange && mWasAnimated) ResetInteraction();
        mWasAnimated = animatedRange;
        if (animatedRange && dt > 0.0f) {
            mField.Advance(dt);
            const float x = feet.x - MinWorldX, z = feet.z - MinWorldZ;
            switch (mContact.Observe(x, feet.y, z, grounded)) {
            case GreenfallLake::Contact::Entry: Disturb(x, z, 0.15f, "entry", feet.y); break;
            case GreenfallLake::Contact::Step: Disturb(x, z, 0.10f, "step", feet.y); break;
            case GreenfallLake::Contact::Landing: Disturb(x, z, 0.25f, "landing", feet.y); break;
            default: break;
            }
        }

        if (mMesh.vertices.empty()) InitializeMesh();
        if (!mAsset.IsValid() || !scene.FindStaticModelAsset(mAsset)) {
            StaticModelRenderAssetDesc desc;
            desc.sourcePath = L"Procedural/GreenfallLake";
            mAsset = scene.RegisterStaticModelAsset(desc);
        }
        const bool firstUpload = !renderer.HasModelMesh(mAsset);
        if (firstUpload) {
            // Keep a permanent calm surface for distant frames. A deformed
            // upload is valid only in the frame that requested it.
            UpdateVertices(false);
            if (!renderer.RegisterModelMesh(cmd, mAsset, mMesh)) return;
            std::printf("[GreenfallLake] meshReady vertices=%zu triangles=%zu widthMeters=%.2f lengthMeters=%.2f\n",
                mMesh.vertices.size(), mMesh.indices.size() / 3, GreenfallLake::WidthMeters, GreenfallLake::LengthMeters);
        }
        if (animatedRange) {
            UpdateVertices(true);
            if (!renderer.UpdateModelMeshVertices(mAsset, mMesh.vertices)) return;
        }
        XMFLOAT4X4 world;
        XMStoreFloat4x4(&world, XMMatrixTranslation(MinWorldX, 0, MinWorldZ));
        PrimitiveRenderDesc material;
        material.baseColor = earthBasin ? XMFLOAT4{0.032f,0.115f,0.105f,1.f} : XMFLOAT4{0.065f,0.35f,0.58f,1.f};
        material.roughness = earthBasin ? 0.36f : 0.27f;
        scene.SubmitStaticModel(mAsset, world, material, "Isekai.Greenfall.Lake.Surface", 0);
        if (mHasBobber) {
            const float y = mField.Height(BobberX, mBobberZ);
            material.kind = PrimitiveMeshKind::Sphere;
            material.roughness = 0.63f;
            for (int part = 0; part < 2; ++part) {
                material.baseColor = part ? XMFLOAT4{0.97f, 0.31f, 0.17f, 1.0f}
                    : XMFLOAT4{0.96f, 0.92f, 0.74f, 1.0f};
                XMStoreFloat4x4(&world, XMMatrixScaling(0.18f, 0.12f, 0.18f) *
                    XMMatrixTranslation(MinWorldX + BobberX, y + 0.028f + 0.064f * part, MinWorldZ + mBobberZ));
                scene.SubmitPrimitiveMesh(world, material, "Isekai.Greenfall.Lake.Bobber", 0);
            }
        }
    }

private:
    static constexpr float MinWorldX = IsekaiSandboxScale::GreenfallOriginX +
        IsekaiWorldUnits::SceneGridToMeters(GreenfallLake::MinGridX);
    static constexpr float MinWorldZ = IsekaiSandboxScale::GreenfallOriginZ +
        IsekaiWorldUnits::SceneGridToMeters(GreenfallLake::MinGridZ);
    static constexpr float BobberX = GreenfallLake::WidthMeters - 5.0f;
    static constexpr uint32_t SubdivisionsPerCell = 8;
    static constexpr uint32_t Columns = GreenfallLake::CellsX * SubdivisionsPerCell + 1;
    static constexpr uint32_t Rows = GreenfallLake::CellsZ * SubdivisionsPerCell + 1;
    static constexpr float SpacingMeters = GreenfallLake::CellMeters / SubdivisionsPerCell;

    void Disturb(float x, float z, float amplitude, const char* cause, float feetY = 0.0f) {
        mField.Disturb(x, z, amplitude);
        std::printf("[GreenfallLake] wave=%s world=(%.2f,%.3f,%.2f) amplitudeMeters=%.3f\n",
            cause, MinWorldX + x, feetY, MinWorldZ + z, amplitude);
    }

    void InitializeMesh() {
        mMesh.vertices.resize(Columns * Rows);
        mMesh.indices.reserve((Columns - 1) * (Rows - 1) * 6);
        for (uint32_t row = 0; row < Rows; ++row) for (uint32_t col = 0; col < Columns; ++col) {
            const float x = col * SpacingMeters, z = row * SpacingMeters;
            auto& v = mMesh.vertices[row * Columns + col];
            v.position = {x, 0, z};
            v.texcoord = {x / GreenfallLake::WidthMeters, z / GreenfallLake::LengthMeters};
            mShore[row * Columns + col] = GreenfallLake::ShoreEnvelope(x, z);
        }
        for (uint32_t row = 0; row + 1 < Rows; ++row) {
            for (uint32_t col = 0; col + 1 < Columns; ++col) {
                if (!GreenfallLake::WaterCell(GreenfallLake::FirstGridX + static_cast<int>(col / SubdivisionsPerCell),
                    GreenfallLake::FirstGridZ + static_cast<int>(row / SubdivisionsPerCell))) continue;
                const uint32_t a = row * Columns + col, b = a + 1, c = a + Columns, d = c + 1;
                mMesh.indices.insert(mMesh.indices.end(), {a, c, b, b, c, d});
            }
        }
        PrimitiveMeshMaterialSlot slot;
        slot.indexCount = static_cast<uint32_t>(mMesh.indices.size());
        mMesh.materialSlots.push_back(slot);
    }

    void UpdateVertices(bool animated) {
        using namespace DirectX;
        for (size_t i = 0; i < mMesh.vertices.size(); ++i) {
            auto& p = mMesh.vertices[i].position;
            p.y = animated ? mField.Height(p.x, p.z, mShore[i]) : GreenfallLake::RestHeight(p.x, p.z);
        }
        for (uint32_t row = 0; row < Rows; ++row) for (uint32_t col = 0; col < Columns; ++col) {
            const uint32_t a = col == 0 ? 0 : col - 1, b = (std::min)(col + 1, Columns - 1);
            const uint32_t c = row == 0 ? 0 : row - 1, d = (std::min)(row + 1, Rows - 1);
            const auto& verts = mMesh.vertices;
            const float dx = (verts[row * Columns + b].position.y - verts[row * Columns + a].position.y) /
                ((b - a) * SpacingMeters);
            const float dz = (verts[d * Columns + col].position.y - verts[c * Columns + col].position.y) /
                ((d - c) * SpacingMeters);
            auto& v = mMesh.vertices[row * Columns + col];
            XMStoreFloat3(&v.normal, XMVector3Normalize(XMVectorSet(-dx, 1.0f, -dz, 0.0f)));
            XMStoreFloat4(&v.tangent, XMVectorSetW(XMVector3Normalize(XMVectorSet(1.0f, dx, 0.0f, 0.0f)), -1.0f));
        }
    }

    GreenfallLake::WaveField mField;
    bool mActive = false, mWasAnimated = false;
    GreenfallLake::WadeContact mContact;
    PrimitiveMeshData mMesh;
    std::array<float, Columns * Rows> mShore{};
    RenderAssetHandle mAsset;
    float mBobberZ = 0;
    bool mHasBobber = false;
};
