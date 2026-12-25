#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <utility>

// Immutable, world-space opaque geometry for inline DXR queries. Record, use,
// and retire this instance on the same ordered direct or compute queue. Keep it
// alive until the queue fence after its final consumer completes.
class DxrStaticScene {
public:
    struct Position {
        float x;
        float y;
        float z;
    };

    struct Triangle {
        Position vertices[3];
    };

    struct Capabilities {
        D3D12_RAYTRACING_TIER tier = D3D12_RAYTRACING_TIER_NOT_SUPPORTED;
        D3D_SHADER_MODEL shaderModel = D3D_SHADER_MODEL_5_1;

        bool SupportsInlineQueries() const {
            return tier >= D3D12_RAYTRACING_TIER_1_1 && shaderModel >= D3D_SHADER_MODEL_6_5;
        }
    };

    enum class BuildResult {
        Recorded,
        AlreadyRecorded,
        Unsupported,
        InvalidArguments,
        InvalidGeometry,
        SizeLimit,
        AllocationFailed
    };

    static constexpr std::size_t MaxTriangles = 262144;
    static constexpr UINT64 MaxAccelerationBytes = 256ull * 1024ull * 1024ull;

    static Capabilities QueryCapabilities(ID3D12Device* device) {
        Capabilities caps;
        if (!device) return caps;
        D3D12_FEATURE_DATA_D3D12_OPTIONS5 options = {};
        if (SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options, sizeof(options)))) {
            caps.tier = options.RaytracingTier;
        }
        // 6.5 is the code's target. Older runtimes may reject the requested
        // version, which leaves this experimental path disabled.
        D3D12_FEATURE_DATA_SHADER_MODEL shader = { D3D_SHADER_MODEL_6_5 };
        if (SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &shader, sizeof(shader)))) {
            caps.shaderModel = shader.HighestShaderModel;
        }
        return caps;
    }

    DxrStaticScene() = default;
    DxrStaticScene(const DxrStaticScene&) = delete;
    DxrStaticScene& operator=(const DxrStaticScene&) = delete;

    BuildResult RecordBuild(ID3D12Device* device, ID3D12GraphicsCommandList* list,
        const Triangle* triangles, std::size_t triangleCount, UINT instanceId = 0, UINT8 mask = 0xffu) {
        if (mResources.top) return BuildResult::AlreadyRecorded;
        if (!device || !list || !mask || instanceId > 0xFFFFFFu || !triangles || triangleCount == 0) {
            return BuildResult::InvalidArguments;
        }
        if (triangleCount > MaxTriangles) return BuildResult::SizeLimit;
        if (list->GetType() != D3D12_COMMAND_LIST_TYPE_DIRECT && list->GetType() != D3D12_COMMAND_LIST_TYPE_COMPUTE) {
            return BuildResult::InvalidArguments;
        }
        Microsoft::WRL::ComPtr<ID3D12Device5> dxrDevice;
        Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList4> dxrList;
        if (!QueryCapabilities(device).SupportsInlineQueries() ||
            FAILED(device->QueryInterface(IID_PPV_ARGS(&dxrDevice))) ||
            FAILED(list->QueryInterface(IID_PPV_ARGS(&dxrList)))) {
            return BuildResult::Unsupported;
        }
        for (std::size_t index = 0; index < triangleCount; ++index) {
            const auto& tri = triangles[index];
            for (const auto& v : tri.vertices) {
                if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z)) {
                    return BuildResult::InvalidGeometry;
                }
            }
        }

        D3D12_RAYTRACING_GEOMETRY_DESC geometry = {};
        geometry.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
        geometry.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
        geometry.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
        geometry.Triangles.VertexCount = static_cast<UINT>(triangleCount * 3);
        geometry.Triangles.VertexBuffer.StrideInBytes = sizeof(Position);

        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC bottom = {};
        bottom.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
        bottom.Inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
        bottom.Inputs.NumDescs = 1;
        bottom.Inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
        bottom.Inputs.pGeometryDescs = &geometry;

        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC top = {};
        top.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
        top.Inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE;
        top.Inputs.NumDescs = 1;
        top.Inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;

        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO bottomSize = {}, topSize = {};
        dxrDevice->GetRaytracingAccelerationStructurePrebuildInfo(&bottom.Inputs, &bottomSize);
        dxrDevice->GetRaytracingAccelerationStructurePrebuildInfo(&top.Inputs, &topSize);
        const auto scratchBytes = (std::max)(bottomSize.ScratchDataSizeInBytes, topSize.ScratchDataSizeInBytes);
        auto Fits = [](UINT64 bytes) { return bytes > 0 && bytes <= MaxAccelerationBytes; };
        if (!Fits(bottomSize.ResultDataMaxSizeInBytes) || !Fits(topSize.ResultDataMaxSizeInBytes) ||
            !Fits(scratchBytes) || bottomSize.ResultDataMaxSizeInBytes + topSize.ResultDataMaxSizeInBytes +
                scratchBytes > MaxAccelerationBytes) {
            return BuildResult::SizeLimit;
        }

        // Allocate and fill every resource before recording work. A failure
        // here never leaves partial GPU commands referencing retired buffers.
        Resources resources;
        if (!CreateBuffer(device, triangleCount * sizeof(Triangle), D3D12_HEAP_TYPE_UPLOAD,
                D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE, resources.vertices) ||
            !CreateBuffer(device, sizeof(D3D12_RAYTRACING_INSTANCE_DESC), D3D12_HEAP_TYPE_UPLOAD,
                D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE, resources.instance) ||
            !CreateBuffer(device, scratchBytes, D3D12_HEAP_TYPE_DEFAULT,
                D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, resources.scratch) ||
            !CreateAccelerationStructure(device, bottomSize.ResultDataMaxSizeInBytes, resources.bottom) ||
            !CreateAccelerationStructure(device, topSize.ResultDataMaxSizeInBytes, resources.top)) {
            return BuildResult::AllocationFailed;
        }
        D3D12_RAYTRACING_INSTANCE_DESC instance = {};
        instance.Transform[0][0] = instance.Transform[1][1] = instance.Transform[2][2] = 1.0f;
        instance.InstanceID = instanceId;
        instance.InstanceMask = mask;
        instance.AccelerationStructure = resources.bottom->GetGPUVirtualAddress();
        if (!Write(resources.vertices.Get(), triangles, triangleCount * sizeof(Triangle)) ||
            !Write(resources.instance.Get(), &instance, sizeof(instance))) {
            return BuildResult::AllocationFailed;
        }
        resources.vertices->SetName(L"DXR opaque triangle vertices");
        resources.instance->SetName(L"DXR static instance input");
        resources.scratch->SetName(L"DXR static acceleration structure scratch");
        resources.bottom->SetName(L"DXR static scene BLAS");
        resources.top->SetName(L"DXR static scene TLAS");

        geometry.Triangles.VertexBuffer.StartAddress = resources.vertices->GetGPUVirtualAddress();
        bottom.DestAccelerationStructureData = resources.bottom->GetGPUVirtualAddress();
        bottom.ScratchAccelerationStructureData = resources.scratch->GetGPUVirtualAddress();
        dxrList->BuildRaytracingAccelerationStructure(&bottom, 0, nullptr);
        // BLAS is consumed by the TLAS build, and the scratch range is reused.
        // A global UAV barrier covers both dependencies.
        Barrier(list, nullptr);

        top.Inputs.InstanceDescs = resources.instance->GetGPUVirtualAddress();
        top.DestAccelerationStructureData = resources.top->GetGPUVirtualAddress();
        top.ScratchAccelerationStructureData = resources.scratch->GetGPUVirtualAddress();
        dxrList->BuildRaytracingAccelerationStructure(&top, 0, nullptr);
        Barrier(list, resources.top.Get());

        mResources = std::move(resources);
        return BuildResult::Recorded;
    }

    D3D12_GPU_VIRTUAL_ADDRESS Address() const {
        return mResources.top ? mResources.top->GetGPUVirtualAddress() : 0;
    }

    template<class Retire>
    void RetireResources(Retire retire) {
        retire(mResources.vertices.Detach());
        retire(mResources.instance.Detach());
        retire(mResources.scratch.Detach());
        retire(mResources.bottom.Detach());
        retire(mResources.top.Detach());
    }

    // Call only once the build fence completes. The acceleration structures
    // remain valid for future consumers.
    void ReleaseBuildInputsAfterFence() {
        mResources.vertices.Reset();
        mResources.instance.Reset();
        mResources.scratch.Reset();
    }

private:
    struct Resources {
        Microsoft::WRL::ComPtr<ID3D12Resource> vertices, instance, scratch, bottom, top;
    };

    static_assert(sizeof(Position) == 12 && sizeof(Triangle) == 36);

    static bool CreateBuffer(ID3D12Device* device, UINT64 size, D3D12_HEAP_TYPE heapType,
        D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags, Microsoft::WRL::ComPtr<ID3D12Resource>& out) {
        D3D12_HEAP_PROPERTIES heap = {};
        heap.Type = heapType;
        heap.CreationNodeMask = heap.VisibleNodeMask = 1;
        D3D12_RESOURCE_DESC desc = {};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width = size;
        desc.Height = 1;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.SampleDesc.Count = 1;
        desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        desc.Flags = flags;
        return SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE,
            &desc, state, nullptr, IID_PPV_ARGS(&out)));
    }

    static bool CreateAccelerationStructure(ID3D12Device* device, UINT64 size,
        Microsoft::WRL::ComPtr<ID3D12Resource>& out) {
        return CreateBuffer(device, size, D3D12_HEAP_TYPE_DEFAULT,
            D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE,
            D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, out);
    }

    static bool Write(ID3D12Resource* destination, const void* source, SIZE_T size) {
        const D3D12_RANGE noRead = { 0, 0 };
        void* mapped = nullptr;
        if (FAILED(destination->Map(0, &noRead, &mapped)) || !mapped) return false;
        std::memcpy(mapped, source, size);
        const D3D12_RANGE written = { 0, size };
        destination->Unmap(0, &written);
        return true;
    }

    static void Barrier(ID3D12GraphicsCommandList* list, ID3D12Resource* resource) {
        D3D12_RESOURCE_BARRIER barrier = {};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        barrier.UAV.pResource = resource;
        list->ResourceBarrier(1, &barrier);
    }

    Resources mResources;
};
