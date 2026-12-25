/*
Interview Review Notes / 面接レビュー注釈
JP: アセットとコンテンツの読み込み層です。デモ時も元アセットを壊さないことを安全条件にしています。
EN: Asset and content loading layer. Demo workflows keep original assets non-mutated as a safety rule.
Focus: asset and content pipeline.
*/

#define CGLTF_IMPLEMENTATION
#include "Res/cgltf.h"
#include "CgltfLoader.h"
#include "RuntimeEnvironment.h"
#include <Windows.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <vector>

#ifndef DX12_CGLTF_VERBOSE_LOAD
#define DX12_CGLTF_VERBOSE_LOAD 0
#endif

static constexpr bool kCgltfVerboseLoadLog = DX12_CGLTF_VERBOSE_LOAD != 0;

static bool CgltfFastFileIoEnabled() {
    static const bool enabled = GetEnvironmentFlag(L"DX12_CGLTF_FAST_FILE_IO", true);
    return enabled;
}

static bool CgltfLoadMorphTargetsEnabled() {
    static const bool enabled = GetEnvironmentFlag(L"DX12_GLTF_LOAD_MORPH_TARGETS", false);
    return enabled;
}

static cgltf_result CgltfReadFileFast(
    const cgltf_memory_options*,
    const cgltf_file_options*,
    const char* path,
    cgltf_size* size,
    void** data) {
    if (!path || !size || !data) {
        return cgltf_result_invalid_options;
    }
    *size = 0;
    *data = nullptr;

    const int wideCount = MultiByteToWideChar(CP_UTF8, 0, path, -1, nullptr, 0);
    if (wideCount <= 0) {
        return cgltf_result_file_not_found;
    }
    std::vector<wchar_t> widePath(static_cast<size_t>(wideCount), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, path, -1, widePath.data(), wideCount);

    HANDLE file = CreateFileW(
        widePath.data(),
        GENERIC_READ,
        FILE_SHARE_READ,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN,
        nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        return cgltf_result_file_not_found;
    }

    LARGE_INTEGER fileSize = {};
    if (!GetFileSizeEx(file, &fileSize) || fileSize.QuadPart <= 0) {
        CloseHandle(file);
        return cgltf_result_io_error;
    }
    const unsigned long long byteCount = static_cast<unsigned long long>(fileSize.QuadPart);
    if (byteCount > static_cast<unsigned long long>((std::numeric_limits<size_t>::max)())) {
        CloseHandle(file);
        return cgltf_result_out_of_memory;
    }

    unsigned char* bytes = static_cast<unsigned char*>(std::malloc(static_cast<size_t>(byteCount)));
    if (!bytes) {
        CloseHandle(file);
        return cgltf_result_out_of_memory;
    }

    size_t offset = 0;
    while (offset < static_cast<size_t>(byteCount)) {
        const size_t remaining = static_cast<size_t>(byteCount) - offset;
        const DWORD chunk = static_cast<DWORD>((std::min)(remaining, static_cast<size_t>(64u * 1024u * 1024u)));
        DWORD readBytes = 0;
        if (!ReadFile(file, bytes + offset, chunk, &readBytes, nullptr) || readBytes == 0) {
            std::free(bytes);
            CloseHandle(file);
            return cgltf_result_io_error;
        }
        offset += static_cast<size_t>(readBytes);
    }

    CloseHandle(file);
    *size = static_cast<cgltf_size>(byteCount);
    *data = bytes;
    return cgltf_result_success;
}

static void CgltfReleaseFileFast(
    const cgltf_memory_options*,
    const cgltf_file_options*,
    void* data,
    cgltf_size) {
    std::free(data);
}

static void ConfigureCgltfFileIo(cgltf_options& opts) {
    if (!CgltfFastFileIoEnabled()) {
        return;
    }
    static bool logged = false;
    if (!logged) {
        printf("[Cgltf] Fast file IO active: sequential CreateFile/ReadFile path. Override with DX12_CGLTF_FAST_FILE_IO=0.\n");
        logged = true;
    }
    opts.file.read = CgltfReadFileFast;
    opts.file.release = CgltfReleaseFileFast;
}

static std::string SafeString(const char* value) {
    return value ? value : "";
}

static int GetImageIndex(const cgltf_data* data, const cgltf_image* image) {
    if (!data || !image || !data->images) {
        return -1;
    }
    const ptrdiff_t index = image - data->images;
    if (index < 0 || index >= static_cast<ptrdiff_t>(data->images_count)) {
        return -1;
    }
    return static_cast<int>(index);
}

static int GetTextureViewImageIndex(const cgltf_data* data, const cgltf_texture_view& view) {
    if (!view.texture) {
        return -1;
    }
    cgltf_image* image = view.texture->image;
    if (!image && view.texture->has_basisu) {
        image = view.texture->basisu_image;
    }
    if (!image && view.texture->has_webp) {
        image = view.texture->webp_image;
    }
    return GetImageIndex(data, image);
}

static CgltfTextureBinding GetTextureBinding(const cgltf_data* data, const cgltf_texture_view& view) {
    CgltfTextureBinding binding;
    binding.imageIndex = GetTextureViewImageIndex(data, view);
    binding.texCoord = view.texcoord <= 0 ? 0 : static_cast<int>(view.texcoord);
    binding.scale = binding.imageIndex >= 0 ? view.scale : 1.0f;
    binding.strength = binding.scale;
    if (view.has_transform) {
        binding.hasTransform = true;
        binding.offsetU = view.transform.offset[0];
        binding.offsetV = view.transform.offset[1];
        binding.scaleU = view.transform.scale[0];
        binding.scaleV = view.transform.scale[1];
        binding.rotation = view.transform.rotation;
        if (view.transform.has_texcoord) {
            binding.texCoord = view.transform.texcoord <= 0 ? 0 : static_cast<int>(view.transform.texcoord);
        }
    }
    return binding;
}

static float Clamp01(float value) {
    return (std::max)(0.0f, (std::min)(1.0f, value));
}

static float ApproximateSpecGlossRoughness(float glossinessFactor) {
    // The preview shader is metallic-roughness PBR. KHR_materials_pbrSpecularGlossiness
    // is converted conservatively so glossy skin does not become a black mirror.
    return (std::max)(0.35f, 1.0f - Clamp01(glossinessFactor));
}

static CgltfAlphaMode ConvertAlphaMode(cgltf_alpha_mode mode) {
    switch (mode) {
    case cgltf_alpha_mode_mask: return CgltfAlphaMode::Mask;
    case cgltf_alpha_mode_blend: return CgltfAlphaMode::Blend;
    case cgltf_alpha_mode_opaque:
    default:
        return CgltfAlphaMode::Opaque;
    }
}

static void AppendUnsupportedExtension(std::string& value, bool hasExtension, const char* name) {
    if (!hasExtension || !name || name[0] == '\0') {
        return;
    }
    if (!value.empty()) {
        value += ",";
    }
    value += name;
}

static int GetMaterialIndex(const cgltf_data* data, const cgltf_material* material) {
    if (!data || !material || !data->materials) {
        return -1;
    }
    const ptrdiff_t index = material - data->materials;
    if (index < 0 || index >= static_cast<ptrdiff_t>(data->materials_count)) {
        return -1;
    }
    return static_cast<int>(index);
}

static int GetNodeIndex(const cgltf_data* data, const cgltf_node* node) {
    if (!data || !node || !data->nodes) {
        return -1;
    }
    const ptrdiff_t index = node - data->nodes;
    if (index < 0 || index >= static_cast<ptrdiff_t>(data->nodes_count)) {
        return -1;
    }
    return static_cast<int>(index);
}

static int GetMeshIndex(const cgltf_data* data, const cgltf_mesh* mesh) {
    if (!data || !mesh || !data->meshes) {
        return -1;
    }
    const ptrdiff_t index = mesh - data->meshes;
    if (index < 0 || index >= static_cast<ptrdiff_t>(data->meshes_count)) {
        return -1;
    }
    return static_cast<int>(index);
}

static int GetSkinIndex(const cgltf_data* data, const cgltf_skin* skin) {
    if (!data || !skin || !data->skins) {
        return -1;
    }
    const ptrdiff_t index = skin - data->skins;
    if (index < 0 || index >= static_cast<ptrdiff_t>(data->skins_count)) {
        return -1;
    }
    return static_cast<int>(index);
}

static const char* AnimationPathName(cgltf_animation_path_type path) {
    switch (path) {
    case cgltf_animation_path_type_translation: return "translation";
    case cgltf_animation_path_type_rotation: return "rotation";
    case cgltf_animation_path_type_scale: return "scale";
    case cgltf_animation_path_type_weights: return "weights";
    default: return "invalid";
    }
}

static DirectX::XMFLOAT3 ToFloat3(const DirectX::XMFLOAT4& value) {
    return { value.x, value.y, value.z };
}

static DirectX::XMFLOAT3 Add3(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
    return { a.x + b.x, a.y + b.y, a.z + b.z };
}

static DirectX::XMFLOAT3 Sub3(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
    return { a.x - b.x, a.y - b.y, a.z - b.z };
}

static DirectX::XMFLOAT3 Mul3(const DirectX::XMFLOAT3& value, float scale) {
    return { value.x * scale, value.y * scale, value.z * scale };
}

static float Dot3(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

static DirectX::XMFLOAT3 Cross3(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

static float LengthSq3(const DirectX::XMFLOAT3& value) {
    return Dot3(value, value);
}

static DirectX::XMFLOAT3 NormalizeOrFallback3(const DirectX::XMFLOAT3& value, const DirectX::XMFLOAT3& fallback) {
    const float lenSq = LengthSq3(value);
    if (lenSq <= 0.00000001f) {
        return fallback;
    }
    return Mul3(value, 1.0f / std::sqrt(lenSq));
}

static DirectX::XMFLOAT3 MakeFallbackTangent(const DirectX::XMFLOAT3& normal) {
    const DirectX::XMFLOAT3 reference = std::fabs(normal.y) < 0.9f
        ? DirectX::XMFLOAT3{ 0.0f, 1.0f, 0.0f }
        : DirectX::XMFLOAT3{ 1.0f, 0.0f, 0.0f };
    return NormalizeOrFallback3(Cross3(reference, normal), { 1.0f, 0.0f, 0.0f });
}

static bool GenerateTangentsFromGeometry(CgltfMeshData& mesh) {
    const size_t vertexCount = mesh.positions.size();
    if (vertexCount == 0 || mesh.normals.size() != vertexCount || mesh.texcoords.size() != vertexCount) {
        return false;
    }

    std::vector<DirectX::XMFLOAT3> tangentSums(vertexCount, { 0.0f, 0.0f, 0.0f });
    std::vector<DirectX::XMFLOAT3> bitangentSums(vertexCount, { 0.0f, 0.0f, 0.0f });
    int generatedTriangleCount = 0;

    auto addTriangle = [&](unsigned int i0, unsigned int i1, unsigned int i2) {
        if (i0 >= vertexCount || i1 >= vertexCount || i2 >= vertexCount) {
            return;
        }

        const DirectX::XMFLOAT3 p0 = ToFloat3(mesh.positions[i0]);
        const DirectX::XMFLOAT3 p1 = ToFloat3(mesh.positions[i1]);
        const DirectX::XMFLOAT3 p2 = ToFloat3(mesh.positions[i2]);
        const DirectX::XMFLOAT4 uv0 = mesh.texcoords[i0];
        const DirectX::XMFLOAT4 uv1 = mesh.texcoords[i1];
        const DirectX::XMFLOAT4 uv2 = mesh.texcoords[i2];

        const DirectX::XMFLOAT3 edge1 = Sub3(p1, p0);
        const DirectX::XMFLOAT3 edge2 = Sub3(p2, p0);
        const float du1 = uv1.x - uv0.x;
        const float dv1 = uv1.y - uv0.y;
        const float du2 = uv2.x - uv0.x;
        const float dv2 = uv2.y - uv0.y;
        const float determinant = du1 * dv2 - du2 * dv1;
        if (std::fabs(determinant) <= 0.00000001f) {
            return;
        }

        const float invDet = 1.0f / determinant;
        const DirectX::XMFLOAT3 tangent = Mul3(Sub3(Mul3(edge1, dv2), Mul3(edge2, dv1)), invDet);
        const DirectX::XMFLOAT3 bitangent = Mul3(Sub3(Mul3(edge2, du1), Mul3(edge1, du2)), invDet);

        tangentSums[i0] = Add3(tangentSums[i0], tangent);
        tangentSums[i1] = Add3(tangentSums[i1], tangent);
        tangentSums[i2] = Add3(tangentSums[i2], tangent);
        bitangentSums[i0] = Add3(bitangentSums[i0], bitangent);
        bitangentSums[i1] = Add3(bitangentSums[i1], bitangent);
        bitangentSums[i2] = Add3(bitangentSums[i2], bitangent);
        ++generatedTriangleCount;
    };

    if (mesh.indices.size() >= 3) {
        for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
            addTriangle(mesh.indices[i], mesh.indices[i + 1], mesh.indices[i + 2]);
        }
    }
    else {
        for (unsigned int i = 0; i + 2 < static_cast<unsigned int>(vertexCount); i += 3) {
            addTriangle(i, i + 1, i + 2);
        }
    }

    mesh.tangents.resize(vertexCount);
    for (size_t i = 0; i < vertexCount; ++i) {
        const DirectX::XMFLOAT3 normal = NormalizeOrFallback3(ToFloat3(mesh.normals[i]), { 0.0f, 1.0f, 0.0f });
        DirectX::XMFLOAT3 tangent = tangentSums[i];
        tangent = Sub3(tangent, Mul3(normal, Dot3(normal, tangent)));
        tangent = LengthSq3(tangent) > 0.00000001f
            ? NormalizeOrFallback3(tangent, MakeFallbackTangent(normal))
            : MakeFallbackTangent(normal);

        float handedness = 1.0f;
        if (LengthSq3(bitangentSums[i]) > 0.00000001f && Dot3(Cross3(normal, tangent), bitangentSums[i]) < 0.0f) {
            handedness = -1.0f;
        }
        mesh.tangents[i] = { tangent.x, tangent.y, tangent.z, handedness };
    }

    return generatedTriangleCount > 0;
}

static const char* InterpolationName(cgltf_interpolation_type interpolation) {
    switch (interpolation) {
    case cgltf_interpolation_type_linear: return "linear";
    case cgltf_interpolation_type_step: return "step";
    case cgltf_interpolation_type_cubic_spline: return "cubic_spline";
    default: return "unknown";
    }
}

static DirectX::XMFLOAT4X4 IdentityMatrix() {
    return DirectX::XMFLOAT4X4(
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f);
}

static DirectX::XMFLOAT4X4 MatrixFromFloats(const cgltf_float* values) {
    DirectX::XMFLOAT4X4 matrix = IdentityMatrix();
    if (!values) {
        return matrix;
    }
    // glTF stores column-vector matrices in column-major memory. DirectXMath
    // code in this renderer uses row-vector matrices, so import the transpose.
    matrix._11 = values[0];  matrix._12 = values[1];  matrix._13 = values[2];  matrix._14 = values[3];
    matrix._21 = values[4];  matrix._22 = values[5];  matrix._23 = values[6];  matrix._24 = values[7];
    matrix._31 = values[8];  matrix._32 = values[9];  matrix._33 = values[10]; matrix._34 = values[11];
    matrix._41 = values[12]; matrix._42 = values[13]; matrix._43 = values[14]; matrix._44 = values[15];
    return matrix;
}

static DirectX::XMFLOAT4X4 ComposeTRS(const DirectX::XMFLOAT3& translation, const DirectX::XMFLOAT4& rotation, const DirectX::XMFLOAT3& scale) {
    const DirectX::XMMATRIX scaleMatrix = DirectX::XMMatrixScaling(scale.x, scale.y, scale.z);
    const DirectX::XMVECTOR rotationQuat = DirectX::XMLoadFloat4(&rotation);
    const DirectX::XMMATRIX rotationMatrix = DirectX::XMMatrixRotationQuaternion(rotationQuat);
    const DirectX::XMMATRIX translationMatrix = DirectX::XMMatrixTranslation(translation.x, translation.y, translation.z);
    DirectX::XMFLOAT4X4 result;
    DirectX::XMStoreFloat4x4(&result, scaleMatrix * rotationMatrix * translationMatrix);
    return result;
}

static void ComputeNodeWorldRecursive(int nodeIndex, std::vector<CgltfNodeData>& nodes, std::vector<unsigned char>& state) {
    if (nodeIndex < 0 || nodeIndex >= static_cast<int>(nodes.size())) {
        return;
    }
    if (state[nodeIndex] == 2) {
        return;
    }
    if (state[nodeIndex] == 1) {
        printf("[Cgltf] Warning: cycle detected while computing node world transform at node=%d\n", nodeIndex);
        return;
    }
    state[nodeIndex] = 1;

    CgltfNodeData& node = nodes[nodeIndex];
    if (node.parentIndex >= 0 && node.parentIndex < static_cast<int>(nodes.size())) {
        ComputeNodeWorldRecursive(node.parentIndex, nodes, state);
        const DirectX::XMMATRIX local = DirectX::XMLoadFloat4x4(&node.localMatrix);
        const DirectX::XMMATRIX parentWorld = DirectX::XMLoadFloat4x4(&nodes[node.parentIndex].worldMatrix);
        DirectX::XMStoreFloat4x4(&node.worldMatrix, local * parentWorld);
    }
    else {
        node.worldMatrix = node.localMatrix;
    }

    state[nodeIndex] = 2;
}

static DirectX::XMFLOAT4X4 InverseMatrix(const DirectX::XMFLOAT4X4& matrix) {
    const DirectX::XMMATRIX m = DirectX::XMLoadFloat4x4(&matrix);
    DirectX::XMVECTOR determinant = DirectX::XMMatrixDeterminant(m);
    DirectX::XMFLOAT4X4 result;
    DirectX::XMStoreFloat4x4(&result, DirectX::XMMatrixInverse(&determinant, m));
    return result;
}

static float MaxAbsDiffFromIdentity(const DirectX::XMFLOAT4X4& matrix) {
    const float expected[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    };
    const float* values = &matrix._11;
    float maxDiff = 0.0f;
    for (int i = 0; i < 16; ++i) {
        const float diff = std::fabs(values[i] - expected[i]);
        if (diff > maxDiff) {
            maxDiff = diff;
        }
    }
    return maxDiff;
}

static float MaxAbsDiff(const DirectX::XMFLOAT4X4& a, const DirectX::XMFLOAT4X4& b) {
    const float* av = &a._11;
    const float* bv = &b._11;
    float maxDiff = 0.0f;
    for (int i = 0; i < 16; ++i) {
        const float diff = std::fabs(av[i] - bv[i]);
        if (diff > maxDiff) {
            maxDiff = diff;
        }
    }
    return maxDiff;
}

static DirectX::XMFLOAT3 MatrixRowScale(const DirectX::XMFLOAT4X4& matrix) {
    return {
        std::sqrt(matrix._11 * matrix._11 + matrix._12 * matrix._12 + matrix._13 * matrix._13),
        std::sqrt(matrix._21 * matrix._21 + matrix._22 * matrix._22 + matrix._23 * matrix._23),
        std::sqrt(matrix._31 * matrix._31 + matrix._32 * matrix._32 + matrix._33 * matrix._33)
    };
}

static int FindJointIndexByNode(const CgltfSkinData& skin, int nodeIndex) {
    for (size_t ji = 0; ji < skin.jointNodeIndices.size(); ++ji) {
        if (skin.jointNodeIndices[ji] == nodeIndex) {
            return static_cast<int>(ji);
        }
    }
    return -1;
}

static void MarkWeightedJointsForMesh(const CgltfMeshData& mesh, std::vector<unsigned char>& weightedJoints) {
    const size_t count = mesh.boneWeights.size() < mesh.boneIndices.size()
        ? mesh.boneWeights.size()
        : mesh.boneIndices.size();
    for (size_t vi = 0; vi < count; ++vi) {
        const float* weights = &mesh.boneWeights[vi].x;
        const float* indices = &mesh.boneIndices[vi].x;
        for (int ci = 0; ci < 4; ++ci) {
            if (weights[ci] <= 0.000001f) {
                continue;
            }
            const int jointIndex = static_cast<int>(indices[ci] + 0.5f);
            if (jointIndex >= 0 && jointIndex < static_cast<int>(weightedJoints.size())) {
                weightedJoints[jointIndex] = 1;
            }
        }
    }
}

static int FindAncestorJointIndexByNode(const CgltfSkinData& skin, const std::vector<CgltfNodeData>& nodes, int nodeIndex) {
    if (nodeIndex < 0 || nodeIndex >= static_cast<int>(nodes.size())) {
        return -1;
    }
    int parentNode = nodes[nodeIndex].parentIndex;
    while (parentNode >= 0 && parentNode < static_cast<int>(nodes.size())) {
        const int jointIndex = FindJointIndexByNode(skin, parentNode);
        if (jointIndex >= 0) {
            return jointIndex;
        }
        parentNode = nodes[parentNode].parentIndex;
    }
    return -1;
}

struct CgltfPackedSkinInfluence {
    int joint = 0;
    float weight = 0.0f;
};

struct CgltfSkinInfluenceCompactStats {
    int weightedVertices = 0;
    int zeroWeightVertices = 0;
    int droppedWeightVertices = 0;
    float droppedWeightSum = 0.0f;
    float droppedWeightMax = 0.0f;
};

static void AddPackedSkinInfluence(CgltfPackedSkinInfluence* influences, int& count, int maxCount, float jointValue, float weight) {
    if (weight <= 0.000001f) {
        return;
    }
    const int joint = static_cast<int>(jointValue + 0.5f);
    if (joint < 0) {
        return;
    }
    for (int i = 0; i < count; ++i) {
        if (influences[i].joint == joint) {
            influences[i].weight += weight;
            return;
        }
    }
    if (count < maxCount) {
        influences[count].joint = joint;
        influences[count].weight = weight;
        ++count;
    }
}

static void CompactGltfSkinInfluences(
    const std::vector<DirectX::XMFLOAT4>& joints0,
    const std::vector<DirectX::XMFLOAT4>& weights0,
    const std::vector<DirectX::XMFLOAT4>& joints1,
    const std::vector<DirectX::XMFLOAT4>& weights1,
    size_t vertexCount,
    std::vector<DirectX::XMFLOAT4>& outJoints,
    std::vector<DirectX::XMFLOAT4>& outWeights,
    CgltfSkinInfluenceCompactStats* outStats = nullptr) {
    outJoints.assign(vertexCount, { 0, 0, 0, 0 });
    outWeights.assign(vertexCount, { 0, 0, 0, 0 });
    if (outStats) {
        *outStats = {};
    }

    for (size_t vi = 0; vi < vertexCount; ++vi) {
        CgltfPackedSkinInfluence influences[8];
        int influenceCount = 0;

        if (vi < joints0.size() && vi < weights0.size()) {
            const float* joints = &joints0[vi].x;
            const float* weights = &weights0[vi].x;
            for (int ci = 0; ci < 4; ++ci) {
                AddPackedSkinInfluence(influences, influenceCount, 8, joints[ci], weights[ci]);
            }
        }
        if (vi < joints1.size() && vi < weights1.size()) {
            const float* joints = &joints1[vi].x;
            const float* weights = &weights1[vi].x;
            for (int ci = 0; ci < 4; ++ci) {
                AddPackedSkinInfluence(influences, influenceCount, 8, joints[ci], weights[ci]);
            }
        }

        float rawWeightTotal = 0.0f;
        for (int ci = 0; ci < influenceCount; ++ci) {
            rawWeightTotal += influences[ci].weight;
        }

        for (int a = 0; a < influenceCount; ++a) {
            for (int b = a + 1; b < influenceCount; ++b) {
                if (influences[b].weight > influences[a].weight) {
                    const CgltfPackedSkinInfluence tmp = influences[a];
                    influences[a] = influences[b];
                    influences[b] = tmp;
                }
            }
        }

        float totalWeight = 0.0f;
        const int keepCount = (std::min)(influenceCount, 4);
        for (int ci = 0; ci < keepCount; ++ci) {
            totalWeight += influences[ci].weight;
        }
        if (totalWeight <= 0.000001f) {
            if (outStats) {
                ++outStats->zeroWeightVertices;
            }
            continue;
        }
        if (outStats) {
            ++outStats->weightedVertices;
            const float droppedWeight = (std::max)(0.0f, rawWeightTotal - totalWeight);
            if (droppedWeight > 0.0001f) {
                ++outStats->droppedWeightVertices;
                outStats->droppedWeightSum += droppedWeight;
                outStats->droppedWeightMax = (std::max)(outStats->droppedWeightMax, droppedWeight);
            }
        }

        DirectX::XMFLOAT4 packedJoints = { 0, 0, 0, 0 };
        DirectX::XMFLOAT4 packedWeights = { 0, 0, 0, 0 };
        for (int ci = 0; ci < keepCount; ++ci) {
            (&packedJoints.x)[ci] = static_cast<float>(influences[ci].joint);
            (&packedWeights.x)[ci] = influences[ci].weight / totalWeight;
        }
        outJoints[vi] = packedJoints;
        outWeights[vi] = packedWeights;
    }
}

static const char* SafeNodeName(const std::vector<CgltfNodeData>& nodes, int nodeIndex) {
    if (nodeIndex < 0 || nodeIndex >= static_cast<int>(nodes.size())) {
        return "";
    }
    return nodes[nodeIndex].name.c_str();
}

static bool IsRuntimeAnimationPath(const std::string& path) {
    return path == "translation" || path == "rotation" || path == "scale";
}

static CgltfRuntimeAnimationChannelData MakeRuntimeAnimationChannel(const CgltfAnimationChannelData& source, int targetJointIndex) {
    CgltfRuntimeAnimationChannelData channel;
    channel.targetNodeIndex = source.targetNodeIndex;
    channel.targetJointIndex = targetJointIndex;
    channel.targetPath = source.targetPath;
    channel.interpolation = source.interpolation;
    channel.keyCount = source.keyCount;
    channel.outputValueCount = source.outputValueCount;
    channel.outputComponentCount = source.outputComponentCount;
    channel.morphTargetCount = source.morphTargetCount;
    channel.startTime = source.startTime;
    channel.endTime = source.endTime;
    channel.inputTimes = source.inputTimes;
    channel.outputValues = source.outputValues;
    channel.outputScalars = source.outputScalars;
    return channel;
}

static void BuildRuntimeSkeletonAndClipBridge(
    const std::vector<CgltfNodeData>& nodes,
    const std::vector<CgltfSkinData>& skins,
    const std::vector<CgltfAnimationData>& animations,
    std::vector<CgltfRuntimeSkeletonData>& runtimeSkeletons,
    std::vector<CgltfRuntimeAnimationClipData>& runtimeAnimationClips) {
    runtimeSkeletons.clear();
    runtimeAnimationClips.clear();

    runtimeSkeletons.reserve(skins.size());
    for (size_t si = 0; si < skins.size(); ++si) {
        const CgltfSkinData& skin = skins[si];
        CgltfRuntimeSkeletonData skeleton;
        skeleton.name = skin.name;
        skeleton.skinIndex = static_cast<int>(si);
        skeleton.paletteMode = skin.paletteMode;
        skeleton.meshBindTransformInverse = skin.meshBindTransformInverse;
        skeleton.hasMeshBindTransformInverse = skin.hasMeshBindTransformInverse;
        skeleton.nodeToJoint.assign(nodes.size(), -1);
        skeleton.joints.reserve(skin.jointNodeIndices.size());

        for (size_t ji = 0; ji < skin.jointNodeIndices.size(); ++ji) {
            const int jointNodeIndex = skin.jointNodeIndices[ji];
            if (jointNodeIndex >= 0 && jointNodeIndex < static_cast<int>(skeleton.nodeToJoint.size())) {
                skeleton.nodeToJoint[jointNodeIndex] = static_cast<int>(ji);
            }

            CgltfRuntimeJointData joint;
            joint.nodeIndex = jointNodeIndex;
            joint.parentJointIndex = FindAncestorJointIndexByNode(skin, nodes, jointNodeIndex);
            joint.rootPreTransformMatrix = IdentityMatrix();
            joint.name = SafeNodeName(nodes, jointNodeIndex);
            if (jointNodeIndex >= 0 && jointNodeIndex < static_cast<int>(nodes.size())) {
                joint.localBindTranslation = nodes[jointNodeIndex].translation;
                joint.localBindRotation = nodes[jointNodeIndex].rotation;
                joint.localBindScale = nodes[jointNodeIndex].scale;
                if (joint.parentJointIndex < 0) {
                    const int parentNode = nodes[jointNodeIndex].parentIndex;
                    if (parentNode >= 0 && parentNode < static_cast<int>(nodes.size())) {
                        joint.rootPreTransformMatrix = nodes[parentNode].worldMatrix;
                    }
                }
            }
            joint.localBindMatrix = jointNodeIndex >= 0 && jointNodeIndex < static_cast<int>(nodes.size())
                ? nodes[jointNodeIndex].localMatrix
                : IdentityMatrix();
            joint.jointWorldMatrix = ji < skin.jointBindWorldMatrices.size()
                ? skin.jointBindWorldMatrices[ji]
                : (jointNodeIndex >= 0 && jointNodeIndex < static_cast<int>(nodes.size()) ? nodes[jointNodeIndex].worldMatrix : IdentityMatrix());
            joint.inverseBindMatrix = ji < skin.inverseBindMatrices.size()
                ? skin.inverseBindMatrices[ji]
                : InverseMatrix(joint.jointWorldMatrix);
            if (skin.paletteMode == CgltfSkinPaletteMode::RecomputedFallback && ji < skin.runtimeInverseBindMatrices.size()) {
                joint.inverseBindMatrix = skin.runtimeInverseBindMatrices[ji];
            }
            joint.bindPoseIdentityError = ji < skin.bindPosePalette.size()
                ? MaxAbsDiffFromIdentity(skin.bindPosePalette[ji])
                : MaxAbsDiffFromIdentity(joint.inverseBindMatrix);
            if (joint.bindPoseIdentityError > skeleton.maxBindPoseIdentityError) {
                skeleton.maxBindPoseIdentityError = joint.bindPoseIdentityError;
                skeleton.maxErrorJointIndex = static_cast<int>(ji);
            }
            skeleton.joints.push_back(joint);
        }

        const char* maxJointName = skeleton.maxErrorJointIndex >= 0 &&
            skeleton.maxErrorJointIndex < static_cast<int>(skeleton.joints.size())
            ? skeleton.joints[skeleton.maxErrorJointIndex].name.c_str()
            : "";
        if (kCgltfVerboseLoadLog) {
            printf("[Cgltf] RuntimeSkeleton[%zu] skin=%d name='%s' joints=%zu maxBindPoseError=%.6f maxJoint=%d '%s'\n",
                runtimeSkeletons.size(),
                skeleton.skinIndex,
                skeleton.name.c_str(),
                skeleton.joints.size(),
                skeleton.maxBindPoseIdentityError,
                skeleton.maxErrorJointIndex,
                maxJointName);
        }

        int printedRoots = 0;
        for (size_t ji = 0; ji < skeleton.joints.size() && printedRoots < 4; ++ji) {
            const CgltfRuntimeJointData& joint = skeleton.joints[ji];
            if (joint.parentJointIndex >= 0) {
                continue;
            }
            const DirectX::XMFLOAT3 localScale = MatrixRowScale(joint.localBindMatrix);
            const DirectX::XMFLOAT3 worldScale = MatrixRowScale(joint.jointWorldMatrix);
            if (kCgltfVerboseLoadLog) {
                printf("[Cgltf]   RuntimeRootJoint[%zu] joint=%zu node=%d '%s' parentJoint=%d localScale=(%.6f, %.6f, %.6f) worldScale=(%.6f, %.6f, %.6f)\n",
                    runtimeSkeletons.size(),
                    ji,
                    joint.nodeIndex,
                    joint.name.c_str(),
                    joint.parentJointIndex,
                    localScale.x,
                    localScale.y,
                    localScale.z,
                    worldScale.x,
                    worldScale.y,
                    worldScale.z);
            }
            ++printedRoots;
        }

        runtimeSkeletons.push_back(std::move(skeleton));
    }

    for (size_t ai = 0; ai < animations.size(); ++ai) {
        const CgltfAnimationData& animation = animations[ai];
        for (size_t si = 0; si < runtimeSkeletons.size(); ++si) {
            const CgltfRuntimeSkeletonData& skeleton = runtimeSkeletons[si];
            CgltfRuntimeAnimationClipData clip;
            clip.name = animation.name;
            clip.sourceAnimationIndex = static_cast<int>(ai);
            clip.skeletonIndex = static_cast<int>(si);
            clip.startTime = animation.startTime;
            clip.endTime = animation.duration;
            clip.duration = animation.duration;

            for (const CgltfAnimationChannelData& channel : animation.channels) {
                int targetJoint = -1;
                if (channel.targetNodeIndex >= 0 && channel.targetNodeIndex < static_cast<int>(skeleton.nodeToJoint.size())) {
                    targetJoint = skeleton.nodeToJoint[channel.targetNodeIndex];
                }
                if (targetJoint < 0 || !IsRuntimeAnimationPath(channel.targetPath)) {
                    ++clip.unmappedChannelCount;
                    continue;
                }

                if (channel.targetPath == "translation") {
                    ++clip.translationChannelCount;
                }
                else if (channel.targetPath == "rotation") {
                    ++clip.rotationChannelCount;
                }
                else if (channel.targetPath == "scale") {
                    ++clip.scaleChannelCount;
                }
                ++clip.mappedChannelCount;
                if (clip.mappedChannelCount == 1 || channel.startTime < clip.startTime) {
                    clip.startTime = channel.startTime;
                }
                if (channel.endTime > clip.endTime) {
                    clip.endTime = channel.endTime;
                    clip.duration = channel.endTime;
                }
                clip.channels.push_back(MakeRuntimeAnimationChannel(channel, targetJoint));
            }

            if (kCgltfVerboseLoadLog) {
                printf("[Cgltf] RuntimeClip[%zu] animation=%d '%s' skeleton=%d range=(%.3f, %.3f) duration=%.3f mapped=%d unmapped=%d T/R/S=%d/%d/%d tracks=%zu\n",
                    runtimeAnimationClips.size(),
                    clip.sourceAnimationIndex,
                    clip.name.c_str(),
                    clip.skeletonIndex,
                    clip.startTime,
                    clip.endTime,
                    clip.duration,
                    clip.mappedChannelCount,
                    clip.unmappedChannelCount,
                    clip.translationChannelCount,
                    clip.rotationChannelCount,
                    clip.scaleChannelCount,
                    clip.channels.size());
            }
            runtimeAnimationClips.push_back(std::move(clip));
        }
    }
}

static float MaxAbsMatrixValue(const DirectX::XMFLOAT4X4& matrix) {
    const float* values = &matrix._11;
    float maxValue = 0.0f;
    for (int i = 0; i < 16; ++i) {
        const float value = std::fabs(values[i]);
        if (value > maxValue) {
            maxValue = value;
        }
    }
    return maxValue;
}

static bool IsFiniteMatrix(const DirectX::XMFLOAT4X4& matrix) {
    const float* values = &matrix._11;
    for (int i = 0; i < 16; ++i) {
        if (!std::isfinite(values[i])) {
            return false;
        }
    }
    return true;
}

static DirectX::XMFLOAT3 Lerp3(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b, float alpha) {
    return {
        a.x + (b.x - a.x) * alpha,
        a.y + (b.y - a.y) * alpha,
        a.z + (b.z - a.z) * alpha
    };
}

static DirectX::XMFLOAT4 NormalizeQuat4(const DirectX::XMFLOAT4& value) {
    DirectX::XMFLOAT4 result;
    DirectX::XMStoreFloat4(&result, DirectX::XMQuaternionNormalize(DirectX::XMLoadFloat4(&value)));
    return result;
}

static DirectX::XMFLOAT4 SlerpQuat4(const DirectX::XMFLOAT4& a, const DirectX::XMFLOAT4& b, float alpha) {
    DirectX::XMFLOAT4 result;
    const DirectX::XMVECTOR qa = DirectX::XMQuaternionNormalize(DirectX::XMLoadFloat4(&a));
    const DirectX::XMVECTOR qb = DirectX::XMQuaternionNormalize(DirectX::XMLoadFloat4(&b));
    DirectX::XMStoreFloat4(&result, DirectX::XMQuaternionSlerp(qa, qb, alpha));
    return NormalizeQuat4(result);
}

static int RuntimeChannelValueIndex(const CgltfRuntimeAnimationChannelData& channel, int keyIndex) {
    if (channel.interpolation == "cubic_spline") {
        return keyIndex * 3 + 1;
    }
    return keyIndex;
}

static bool GetRuntimeChannelValue(const CgltfRuntimeAnimationChannelData& channel, int keyIndex, DirectX::XMFLOAT4& outValue) {
    const int valueIndex = RuntimeChannelValueIndex(channel, keyIndex);
    if (valueIndex < 0 || valueIndex >= static_cast<int>(channel.outputValues.size())) {
        return false;
    }
    outValue = channel.outputValues[valueIndex];
    return true;
}

static bool SampleRuntimeChannelValue(const CgltfRuntimeAnimationChannelData& channel, float timeSeconds, DirectX::XMFLOAT4& outValue, bool rotation) {
    if (channel.inputTimes.empty() || channel.outputValues.empty()) {
        return false;
    }

    if (channel.inputTimes.size() == 1 || timeSeconds <= channel.inputTimes.front()) {
        return GetRuntimeChannelValue(channel, 0, outValue);
    }
    const int lastKey = static_cast<int>(channel.inputTimes.size()) - 1;
    if (timeSeconds >= channel.inputTimes.back()) {
        return GetRuntimeChannelValue(channel, lastKey, outValue);
    }

    for (int keyIndex = 1; keyIndex <= lastKey; ++keyIndex) {
        const float nextTime = channel.inputTimes[keyIndex];
        if (timeSeconds > nextTime) {
            continue;
        }
        const int previousKey = keyIndex - 1;
        DirectX::XMFLOAT4 previousValue;
        DirectX::XMFLOAT4 nextValue;
        if (!GetRuntimeChannelValue(channel, previousKey, previousValue) ||
            !GetRuntimeChannelValue(channel, keyIndex, nextValue)) {
            return false;
        }
        const float previousTime = channel.inputTimes[previousKey];
        if (channel.interpolation == "step" || nextTime <= previousTime) {
            outValue = previousValue;
            return true;
        }
        const float alpha = (timeSeconds - previousTime) / (nextTime - previousTime);
        if (rotation) {
            outValue = SlerpQuat4(previousValue, nextValue, alpha);
        }
        else {
            outValue = {
                previousValue.x + (nextValue.x - previousValue.x) * alpha,
                previousValue.y + (nextValue.y - previousValue.y) * alpha,
                previousValue.z + (nextValue.z - previousValue.z) * alpha,
                previousValue.w + (nextValue.w - previousValue.w) * alpha
            };
        }
        return true;
    }

    return GetRuntimeChannelValue(channel, lastKey, outValue);
}

static bool BuildRuntimeModelMatrixRecursive(
    int jointIndex,
    const CgltfRuntimeSkeletonData& skeleton,
    const std::vector<DirectX::XMFLOAT4X4>& localMatrices,
    std::vector<DirectX::XMFLOAT4X4>& modelMatrices,
    std::vector<unsigned char>& state) {
    if (jointIndex < 0 || jointIndex >= static_cast<int>(skeleton.joints.size())) {
        return false;
    }
    if (state[jointIndex] == 2) {
        return true;
    }
    if (state[jointIndex] == 1) {
        printf("[Cgltf] Warning: runtime skeleton cycle detected at joint=%d\n", jointIndex);
        return false;
    }
    state[jointIndex] = 1;

    const CgltfRuntimeJointData& joint = skeleton.joints[jointIndex];
    DirectX::XMMATRIX model = DirectX::XMLoadFloat4x4(&localMatrices[jointIndex]);
    if (joint.parentJointIndex >= 0) {
        if (!BuildRuntimeModelMatrixRecursive(joint.parentJointIndex, skeleton, localMatrices, modelMatrices, state)) {
            return false;
        }
        const DirectX::XMMATRIX parent = DirectX::XMLoadFloat4x4(&modelMatrices[joint.parentJointIndex]);
        model = model * parent;
    }
    else {
        const DirectX::XMMATRIX rootPreTransform = DirectX::XMLoadFloat4x4(&joint.rootPreTransformMatrix);
        model = model * rootPreTransform;
    }

    DirectX::XMStoreFloat4x4(&modelMatrices[jointIndex], model);
    state[jointIndex] = 2;
    return true;
}

static bool BuildRuntimeModelMatrices(
    const CgltfRuntimeSkeletonData& skeleton,
    const std::vector<DirectX::XMFLOAT4X4>& localMatrices,
    std::vector<DirectX::XMFLOAT4X4>& modelMatrices) {
    if (localMatrices.size() != skeleton.joints.size()) {
        return false;
    }
    modelMatrices.assign(skeleton.joints.size(), IdentityMatrix());
    std::vector<unsigned char> state(skeleton.joints.size(), 0);
    for (int jointIndex = 0; jointIndex < static_cast<int>(skeleton.joints.size()); ++jointIndex) {
        if (!BuildRuntimeModelMatrixRecursive(jointIndex, skeleton, localMatrices, modelMatrices, state)) {
            return false;
        }
    }
    return true;
}

static DirectX::XMFLOAT4X4 BuildRuntimePaletteMatrix(
    const CgltfRuntimeSkeletonData& skeleton,
    size_t jointIndex,
    const DirectX::XMFLOAT4X4& jointModelMatrix) {
    DirectX::XMFLOAT4X4 palette = IdentityMatrix();
    if (jointIndex >= skeleton.joints.size()) {
        return palette;
    }

    const DirectX::XMMATRIX inverseBind = DirectX::XMLoadFloat4x4(&skeleton.joints[jointIndex].inverseBindMatrix);
    const DirectX::XMMATRIX jointModel = DirectX::XMLoadFloat4x4(&jointModelMatrix);
    DirectX::XMMATRIX result = inverseBind * jointModel;
    if (skeleton.paletteMode == CgltfSkinPaletteMode::SourceMeshLocal && skeleton.hasMeshBindTransformInverse) {
        const DirectX::XMMATRIX meshBindInverse = DirectX::XMLoadFloat4x4(&skeleton.meshBindTransformInverse);
        result = result * meshBindInverse;
    }
    DirectX::XMStoreFloat4x4(&palette, result);
    return palette;
}

static float WrapRuntimeSampleTime(float timeSeconds, float startTime, float endTime) {
    if (!std::isfinite(startTime) || !std::isfinite(endTime) || endTime <= startTime) {
        return timeSeconds;
    }
    const float duration = endTime - startTime;
    float wrapped = std::fmod(timeSeconds, duration);
    if (wrapped < 0.0f) {
        wrapped += duration;
    }
    return startTime + wrapped;
}

static std::string ToLowerAsciiString(const std::string& value) {
    std::string lower;
    lower.reserve(value.size());
    for (char c : value) {
        const unsigned char uc = static_cast<unsigned char>(c);
        lower.push_back(static_cast<char>(std::tolower(uc)));
    }
    return lower;
}

static bool ContainsAsciiToken(const std::string& value, const char* token) {
    return token && value.find(token) != std::string::npos;
}

static bool LooksLikeRootMotionJointName(const std::string& lowerName) {
    return ContainsAsciiToken(lowerName, "root") ||
        ContainsAsciiToken(lowerName, "hips") ||
        ContainsAsciiToken(lowerName, "pelvis") ||
        ContainsAsciiToken(lowerName, "motion");
}

static bool LooksLikeDetailOrAttachmentJointName(const std::string& lowerName) {
    return ContainsAsciiToken(lowerName, "hair") ||
        ContainsAsciiToken(lowerName, "bang") ||
        ContainsAsciiToken(lowerName, "cloth") ||
        ContainsAsciiToken(lowerName, "skirt") ||
        ContainsAsciiToken(lowerName, "sleeve") ||
        ContainsAsciiToken(lowerName, "cape") ||
        ContainsAsciiToken(lowerName, "weapon") ||
        ContainsAsciiToken(lowerName, "socket") ||
        ContainsAsciiToken(lowerName, "ik");
}

static float HorizontalDistanceSq(const DirectX::XMFLOAT4& a, const DirectX::XMFLOAT4& b) {
    const float dx = b.x - a.x;
    const float dz = b.z - a.z;
    return dx * dx + dz * dz;
}

static float RuntimeTranslationChannelHorizontalRange(
    const CgltfRuntimeAnimationChannelData& channel,
    float startTime,
    float endTime) {
    if (channel.targetPath != "translation" || channel.inputTimes.empty() || channel.outputValues.empty()) {
        return 0.0f;
    }
    DirectX::XMFLOAT4 startValue = {};
    DirectX::XMFLOAT4 endValue = {};
    const float sampleStart = std::isfinite(startTime) ? startTime : channel.inputTimes.front();
    const float sampleEnd = std::isfinite(endTime) ? endTime : channel.inputTimes.back();
    if (!SampleRuntimeChannelValue(channel, sampleStart, startValue, false) ||
        !SampleRuntimeChannelValue(channel, sampleEnd, endValue, false)) {
        return 0.0f;
    }
    float maxDistanceSq = HorizontalDistanceSq(startValue, endValue);
    const int lastKey = static_cast<int>(channel.inputTimes.size()) - 1;
    for (int keyIndex = 0; keyIndex <= lastKey; ++keyIndex) {
        DirectX::XMFLOAT4 value = {};
        if (GetRuntimeChannelValue(channel, keyIndex, value)) {
            maxDistanceSq = (std::max)(maxDistanceSq, HorizontalDistanceSq(startValue, value));
        }
    }
    return std::sqrt((std::max)(0.0f, maxDistanceSq));
}

static int FindRuntimeRootMotionJointIndex(
    const CgltfRuntimeSkeletonData& skeleton,
    const CgltfRuntimeAnimationClipData& clip) {
    int bestJoint = -1;
    float bestScore = -1000000.0f;
    for (const CgltfRuntimeAnimationChannelData& channel : clip.channels) {
        if (channel.targetPath != "translation" ||
            channel.targetJointIndex < 0 ||
            channel.targetJointIndex >= static_cast<int>(skeleton.joints.size())) {
            continue;
        }
        const CgltfRuntimeJointData& joint = skeleton.joints[channel.targetJointIndex];
        const std::string lowerName = ToLowerAsciiString(joint.name);
        if (LooksLikeDetailOrAttachmentJointName(lowerName)) {
            continue;
        }
        const bool namedRootCandidate = LooksLikeRootMotionJointName(lowerName);
        const bool rootLevelCandidate = joint.parentJointIndex < 0;
        if (!namedRootCandidate && !rootLevelCandidate) {
            continue;
        }
        float score = 0.0f;
        if (rootLevelCandidate) {
            score += 100.0f;
        }
        if (namedRootCandidate) {
            score += 90.0f;
        }
        if (ContainsAsciiToken(lowerName, "pelvis") || ContainsAsciiToken(lowerName, "hips")) {
            score += 35.0f;
        }
        if (ContainsAsciiToken(lowerName, "spine") || ContainsAsciiToken(lowerName, "chest") || ContainsAsciiToken(lowerName, "head")) {
            score -= 35.0f;
        }
        const float horizontalRange = RuntimeTranslationChannelHorizontalRange(channel, clip.startTime, clip.endTime);
        score += (std::min)(horizontalRange, 10.0f) * 100.0f;
        if (bestJoint < 0 || score > bestScore) {
            bestJoint = channel.targetJointIndex;
            bestScore = score;
        }
    }
    return bestJoint;
}

static bool IsRuntimeRootMotionRemovalCandidate(
    const CgltfRuntimeSkeletonData& skeleton,
    const CgltfRuntimeAnimationChannelData& channel) {
    if (channel.targetPath != "translation" ||
        channel.targetJointIndex < 0 ||
        channel.targetJointIndex >= static_cast<int>(skeleton.joints.size())) {
        return false;
    }

    const CgltfRuntimeJointData& joint = skeleton.joints[channel.targetJointIndex];
    const std::string lowerName = ToLowerAsciiString(joint.name);
    if (LooksLikeDetailOrAttachmentJointName(lowerName)) {
        return false;
    }

    return LooksLikeRootMotionJointName(lowerName) || joint.parentJointIndex < 0;
}

static void ResetRootMotionTranslation(
    DirectX::XMFLOAT3& translation,
    const DirectX::XMFLOAT3& bindTranslation,
    bool lockY) {
    translation.x = bindTranslation.x;
    translation.z = bindTranslation.z;
    if (lockY) {
        translation.y = bindTranslation.y;
    }
}

static int RemoveRuntimeRootMotionTranslations(
    const CgltfRuntimeSkeletonData& skeleton,
    const CgltfRuntimeAnimationClipData& clip,
    const CgltfRootMotionPoseOptions& rootMotionPose,
    std::vector<DirectX::XMFLOAT3>& translations) {
    int removedCount = 0;
    auto resetJoint = [&](int jointIndex) {
        if (jointIndex < 0 ||
            jointIndex >= static_cast<int>(skeleton.joints.size()) ||
            jointIndex >= static_cast<int>(translations.size())) {
            return;
        }
        ResetRootMotionTranslation(
            translations[jointIndex],
            skeleton.joints[jointIndex].localBindTranslation,
            rootMotionPose.lockY);
        ++removedCount;
    };

    if (rootMotionPose.rootJointIndex >= 0) {
        resetJoint(rootMotionPose.rootJointIndex);
        return removedCount;
    }

    std::vector<unsigned char> removed(translations.size(), 0);
    for (const CgltfRuntimeAnimationChannelData& channel : clip.channels) {
        if (!IsRuntimeRootMotionRemovalCandidate(skeleton, channel)) {
            continue;
        }
        const int jointIndex = channel.targetJointIndex;
        if (jointIndex >= 0 &&
            jointIndex < static_cast<int>(removed.size()) &&
            removed[jointIndex] == 0) {
            resetJoint(jointIndex);
            removed[jointIndex] = 1;
        }
    }

    if (removedCount == 0) {
        resetJoint(FindRuntimeRootMotionJointIndex(skeleton, clip));
    }
    return removedCount;
}

static const CgltfRuntimeAnimationChannelData* FindRuntimeTranslationChannel(
    const CgltfRuntimeAnimationClipData& clip,
    int jointIndex) {
    for (const CgltfRuntimeAnimationChannelData& channel : clip.channels) {
        if (channel.targetJointIndex == jointIndex && channel.targetPath == "translation") {
            return &channel;
        }
    }
    return nullptr;
}

static bool SampleRuntimeRootMotionTranslation(
    const CgltfRuntimeSkeletonData& skeleton,
    const CgltfRuntimeAnimationClipData& clip,
    int rootJointIndex,
    float sampleTime,
    DirectX::XMFLOAT3& outTranslation) {
    if (rootJointIndex < 0 || rootJointIndex >= static_cast<int>(skeleton.joints.size())) {
        return false;
    }
    const CgltfRuntimeAnimationChannelData* channel = FindRuntimeTranslationChannel(clip, rootJointIndex);
    if (!channel) {
        return false;
    }
    DirectX::XMFLOAT4 sampledValue;
    if (!SampleRuntimeChannelValue(*channel, sampleTime, sampledValue, false)) {
        return false;
    }
    outTranslation = { sampledValue.x, sampledValue.y, sampledValue.z };
    return true;
}

struct RuntimeLocalTrs {
    std::vector<DirectX::XMFLOAT3> translations;
    std::vector<DirectX::XMFLOAT4> rotations;
    std::vector<DirectX::XMFLOAT3> scales;
};

static void SampleRuntimeLocalTrs(
    const CgltfRuntimeSkeletonData& skeleton,
    const CgltfRuntimeAnimationClipData* clip,
    float sampleTime,
    RuntimeLocalTrs& pose,
    int& sampledChannelCount,
    const CgltfRootMotionPoseOptions* rootMotionPose) {
    auto& translations = pose.translations;
    auto& rotations = pose.rotations;
    auto& scales = pose.scales;
    translations.reserve(skeleton.joints.size());
    rotations.reserve(skeleton.joints.size());
    scales.reserve(skeleton.joints.size());
    for (const CgltfRuntimeJointData& joint : skeleton.joints) {
        translations.push_back(joint.localBindTranslation);
        rotations.push_back(joint.localBindRotation);
        scales.push_back(joint.localBindScale);
    }

    sampledChannelCount = 0;
    if (clip) {
        for (const CgltfRuntimeAnimationChannelData& channel : clip->channels) {
            if (channel.targetJointIndex < 0 || channel.targetJointIndex >= static_cast<int>(skeleton.joints.size())) {
                continue;
            }
            DirectX::XMFLOAT4 sampledValue;
            const bool rotationChannel = channel.targetPath == "rotation";
            if (!SampleRuntimeChannelValue(channel, sampleTime, sampledValue, rotationChannel)) {
                continue;
            }
            if (channel.targetPath == "translation") {
                translations[channel.targetJointIndex] = { sampledValue.x, sampledValue.y, sampledValue.z };
            }
            else if (channel.targetPath == "rotation") {
                rotations[channel.targetJointIndex] = NormalizeQuat4(sampledValue);
            }
            else if (channel.targetPath == "scale") {
                scales[channel.targetJointIndex] = { sampledValue.x, sampledValue.y, sampledValue.z };
            }
            ++sampledChannelCount;
        }
        if (rootMotionPose && rootMotionPose->removeFromPose) {
            RemoveRuntimeRootMotionTranslations(skeleton, *clip, *rootMotionPose, translations);
        }
    }

}

static bool BuildRuntimeSampleLocalMatrices(
    const CgltfRuntimeSkeletonData& skeleton,
    const CgltfRuntimeAnimationClipData& clip,
    float sampleTime,
    std::vector<DirectX::XMFLOAT4X4>& localMatrices,
    int& sampledChannelCount,
    const CgltfRootMotionPoseOptions* rootMotionPose,
    const CgltfRuntimeAnimationClipData* secondaryClip,
    float secondaryTime, float secondaryWeight, bool (*includesJoint)(const std::string&)) {
    RuntimeLocalTrs primary, secondary;
    SampleRuntimeLocalTrs(skeleton,&clip,sampleTime,primary,sampledChannelCount,rootMotionPose);
    if (secondaryClip) {
        int secondaryChannels = 0;
        SampleRuntimeLocalTrs(skeleton,secondaryClip,secondaryTime,secondary,secondaryChannels,rootMotionPose);
        if (secondaryChannels == 0) return false;
    }
    const auto lerp3 = [](const DirectX::XMFLOAT3& a,const DirectX::XMFLOAT3& b,float t) {
        DirectX::XMFLOAT3 value{};
        DirectX::XMStoreFloat3(&value,DirectX::XMVectorLerp(DirectX::XMLoadFloat3(&a),DirectX::XMLoadFloat3(&b),t));
        return value;
    };
    localMatrices.clear();
    localMatrices.reserve(skeleton.joints.size());
    for (size_t jointIndex = 0; jointIndex < skeleton.joints.size(); ++jointIndex) {
        if (!secondaryClip || (includesJoint && !includesJoint(skeleton.joints[jointIndex].name)))
            localMatrices.push_back(ComposeTRS(
            primary.translations[jointIndex],primary.rotations[jointIndex],primary.scales[jointIndex]));
        else if (secondaryWeight == 1.f) localMatrices.push_back(ComposeTRS(
            secondary.translations[jointIndex],secondary.rotations[jointIndex],secondary.scales[jointIndex]));
        else localMatrices.push_back(ComposeTRS(
            lerp3(primary.translations[jointIndex],secondary.translations[jointIndex],secondaryWeight),
            SlerpQuat4(primary.rotations[jointIndex],secondary.rotations[jointIndex],secondaryWeight),
            lerp3(primary.scales[jointIndex],secondary.scales[jointIndex],secondaryWeight)));
    }
    return true;
}

bool BuildCgltfRuntimeAnimationPalette(
    const std::vector<CgltfRuntimeSkeletonData>& runtimeSkeletons,
    const std::vector<CgltfRuntimeAnimationClipData>& runtimeAnimationClips,
    int skeletonIndex,
    int clipIndex,
    float timeSeconds,
    size_t maxPaletteMatrices,
    CgltfRuntimeAnimationPaletteResult& outResult,
    const CgltfRootMotionPoseOptions* rootMotionPose,
    const CgltfRuntimePoseBlend* blend) {
    outResult = {};
    if (skeletonIndex < 0 || skeletonIndex >= static_cast<int>(runtimeSkeletons.size()) ||
        clipIndex < 0 || clipIndex >= static_cast<int>(runtimeAnimationClips.size()) ||
        maxPaletteMatrices == 0) {
        return false;
    }

    const CgltfRuntimeSkeletonData& skeleton = runtimeSkeletons[skeletonIndex];
    const CgltfRuntimeAnimationClipData& clip = runtimeAnimationClips[clipIndex];
    if (clip.skeletonIndex != skeletonIndex || skeleton.joints.empty()) {
        return false;
    }

    const float sampleTime = WrapRuntimeSampleTime(timeSeconds, clip.startTime, clip.endTime);
    const CgltfRuntimeAnimationClipData* secondary = nullptr;
    float secondaryTime = 0.f, secondaryWeight = 0.f;
    if (blend) {
        if (!std::isfinite(blend->weight) || blend->weight < 0.f || blend->weight > 1.f) return false;
        if (blend->weight > 0.f) {
            if (blend->clipIndex < 0 || blend->clipIndex >= static_cast<int>(runtimeAnimationClips.size()) ||
                !std::isfinite(blend->timeSeconds)) return false;
            secondary = &runtimeAnimationClips[blend->clipIndex];
            if (secondary->skeletonIndex != skeletonIndex || !(secondary->endTime > secondary->startTime))
                return false;
            secondaryTime = WrapRuntimeSampleTime(blend->timeSeconds,secondary->startTime,secondary->endTime);
            secondaryWeight = blend->weight;
        }
    }
    std::vector<DirectX::XMFLOAT4X4> localMatrices;
    int sampledChannels = 0;
    if (!BuildRuntimeSampleLocalMatrices(skeleton,clip,sampleTime,localMatrices,sampledChannels,rootMotionPose,
        secondary,secondaryTime,secondaryWeight,blend ? blend->includesJoint : nullptr)) {
        return false;
    }

    std::vector<DirectX::XMFLOAT4X4> modelMatrices;
    if (!BuildRuntimeModelMatrices(skeleton, localMatrices, modelMatrices)) {
        return false;
    }

    const size_t paletteCount = (std::min)(skeleton.joints.size(), maxPaletteMatrices);
    outResult.jointModelMatrices.assign(modelMatrices.begin(), modelMatrices.begin() + paletteCount);
    outResult.palette.reserve(paletteCount);
    outResult.success = true;
    outResult.finite = true;
    outResult.sampleTime = sampleTime;
    outResult.secondarySampleTime = secondaryTime;
    outResult.secondaryWeight = secondaryWeight;
    outResult.sampledChannelCount = sampledChannels;
    outResult.mappedChannelCount = clip.mappedChannelCount;
    for (size_t jointIndex = 0; jointIndex < paletteCount; ++jointIndex) {
        // Khronos glTF skinning defines the column-vector joint matrix from the
        // current joint transform and inverse bind matrix. This renderer uses
        // row-vector matrices, so SourceWorld is inverseBind * jointWorld. Some
        // assets need the skinned output returned to mesh-local space first; the
        // importer scores that at bind pose and selects SourceMeshLocal only when
        // it preserves vertices better than SourceWorld.
        DirectX::XMFLOAT4X4 palette = BuildRuntimePaletteMatrix(skeleton, jointIndex, modelMatrices[jointIndex]);
        if (!IsFiniteMatrix(palette)) {
            outResult.finite = false;
        }
        const float maxAbs = MaxAbsMatrixValue(palette);
        if (maxAbs > outResult.paletteMaxAbs) {
            outResult.paletteMaxAbs = maxAbs;
        }
        outResult.palette.push_back(palette);
    }
    return outResult.success && outResult.finite;
}

bool SampleCgltfRuntimeRootMotionDelta(
    const std::vector<CgltfRuntimeSkeletonData>& runtimeSkeletons,
    const std::vector<CgltfRuntimeAnimationClipData>& runtimeAnimationClips,
    int skeletonIndex,
    int clipIndex,
    float previousTimeSeconds,
    float currentTimeSeconds,
    bool loop,
    CgltfRootMotionDeltaResult& outResult) {
    outResult = {};
    if (skeletonIndex < 0 || skeletonIndex >= static_cast<int>(runtimeSkeletons.size()) ||
        clipIndex < 0 || clipIndex >= static_cast<int>(runtimeAnimationClips.size()) ||
        !std::isfinite(previousTimeSeconds) ||
        !std::isfinite(currentTimeSeconds)) {
        return false;
    }
    const CgltfRuntimeSkeletonData& skeleton = runtimeSkeletons[skeletonIndex];
    const CgltfRuntimeAnimationClipData& clip = runtimeAnimationClips[clipIndex];
    if (clip.skeletonIndex != skeletonIndex || skeleton.joints.empty()) {
        return false;
    }
    const int rootJointIndex = FindRuntimeRootMotionJointIndex(skeleton, clip);
    if (rootJointIndex < 0) {
        return false;
    }

    const float previousSample = WrapRuntimeSampleTime(previousTimeSeconds, clip.startTime, clip.endTime);
    const float currentSample = WrapRuntimeSampleTime(currentTimeSeconds, clip.startTime, clip.endTime);
    DirectX::XMFLOAT3 previousTranslation = {};
    DirectX::XMFLOAT3 currentTranslation = {};
    if (!SampleRuntimeRootMotionTranslation(skeleton, clip, rootJointIndex, previousSample, previousTranslation) ||
        !SampleRuntimeRootMotionTranslation(skeleton, clip, rootJointIndex, currentSample, currentTranslation)) {
        return false;
    }

    DirectX::XMFLOAT3 delta = {
        currentTranslation.x - previousTranslation.x,
        currentTranslation.y - previousTranslation.y,
        currentTranslation.z - previousTranslation.z
    };

    const bool canWrap = loop && clip.endTime > clip.startTime && currentTimeSeconds >= previousTimeSeconds;
    const bool wrapped = canWrap && currentSample + 1.0e-5f < previousSample;
    if (wrapped) {
        DirectX::XMFLOAT3 endTranslation = {};
        DirectX::XMFLOAT3 startTranslation = {};
        if (SampleRuntimeRootMotionTranslation(skeleton, clip, rootJointIndex, clip.endTime, endTranslation) &&
            SampleRuntimeRootMotionTranslation(skeleton, clip, rootJointIndex, clip.startTime, startTranslation)) {
            delta = {
                (endTranslation.x - previousTranslation.x) + (currentTranslation.x - startTranslation.x),
                (endTranslation.y - previousTranslation.y) + (currentTranslation.y - startTranslation.y),
                (endTranslation.z - previousTranslation.z) + (currentTranslation.z - startTranslation.z)
            };
        }
    }

    outResult.valid = true;
    outResult.skeletonIndex = skeletonIndex;
    outResult.clipIndex = clipIndex;
    outResult.rootJointIndex = rootJointIndex;
    outResult.wrapped = wrapped;
    outResult.previousSampleTime = previousSample;
    outResult.currentSampleTime = currentSample;
    outResult.localDelta = delta;
    return true;
}

static int RawAnimationChannelValueIndex(const CgltfAnimationChannelData& channel, int keyIndex) {
    if (channel.interpolation == "cubic_spline") {
        return keyIndex * 3 + 1;
    }
    return keyIndex;
}

static bool GetRawAnimationChannelValue(const CgltfAnimationChannelData& channel, int keyIndex, DirectX::XMFLOAT4& outValue) {
    const int valueIndex = RawAnimationChannelValueIndex(channel, keyIndex);
    if (valueIndex < 0 || valueIndex >= static_cast<int>(channel.outputValues.size())) {
        return false;
    }
    outValue = channel.outputValues[valueIndex];
    return true;
}

static bool SampleRawAnimationChannelValue(const CgltfAnimationChannelData& channel, float timeSeconds, DirectX::XMFLOAT4& outValue, bool rotation) {
    if (channel.inputTimes.empty() || channel.outputValues.empty()) {
        return false;
    }

    if (channel.inputTimes.size() == 1 || timeSeconds <= channel.inputTimes.front()) {
        return GetRawAnimationChannelValue(channel, 0, outValue);
    }
    const int lastKey = static_cast<int>(channel.inputTimes.size()) - 1;
    if (timeSeconds >= channel.inputTimes.back()) {
        return GetRawAnimationChannelValue(channel, lastKey, outValue);
    }

    for (int keyIndex = 1; keyIndex <= lastKey; ++keyIndex) {
        const float nextTime = channel.inputTimes[keyIndex];
        if (timeSeconds > nextTime) {
            continue;
        }
        const int previousKey = keyIndex - 1;
        DirectX::XMFLOAT4 previousValue;
        DirectX::XMFLOAT4 nextValue;
        if (!GetRawAnimationChannelValue(channel, previousKey, previousValue) ||
            !GetRawAnimationChannelValue(channel, keyIndex, nextValue)) {
            return false;
        }
        const float previousTime = channel.inputTimes[previousKey];
        if (channel.interpolation == "step" || nextTime <= previousTime) {
            outValue = previousValue;
            return true;
        }
        const float alpha = (timeSeconds - previousTime) / (nextTime - previousTime);
        if (rotation) {
            outValue = SlerpQuat4(previousValue, nextValue, alpha);
        }
        else {
            outValue = {
                previousValue.x + (nextValue.x - previousValue.x) * alpha,
                previousValue.y + (nextValue.y - previousValue.y) * alpha,
                previousValue.z + (nextValue.z - previousValue.z) * alpha,
                previousValue.w + (nextValue.w - previousValue.w) * alpha
            };
        }
        return true;
    }

    return GetRawAnimationChannelValue(channel, lastKey, outValue);
}

static float RawTranslationChannelHorizontalRange(
    const CgltfAnimationChannelData& channel,
    float startTime,
    float endTime) {
    if (channel.targetPath != "translation" || channel.inputTimes.empty() || channel.outputValues.empty()) {
        return 0.0f;
    }
    DirectX::XMFLOAT4 startValue = {};
    DirectX::XMFLOAT4 endValue = {};
    const float sampleStart = std::isfinite(startTime) ? startTime : channel.inputTimes.front();
    const float sampleEnd = std::isfinite(endTime) ? endTime : channel.inputTimes.back();
    if (!SampleRawAnimationChannelValue(channel, sampleStart, startValue, false) ||
        !SampleRawAnimationChannelValue(channel, sampleEnd, endValue, false)) {
        return 0.0f;
    }
    float maxDistanceSq = HorizontalDistanceSq(startValue, endValue);
    const int lastKey = static_cast<int>(channel.inputTimes.size()) - 1;
    for (int keyIndex = 0; keyIndex <= lastKey; ++keyIndex) {
        DirectX::XMFLOAT4 value = {};
        if (GetRawAnimationChannelValue(channel, keyIndex, value)) {
            maxDistanceSq = (std::max)(maxDistanceSq, HorizontalDistanceSq(startValue, value));
        }
    }
    return std::sqrt((std::max)(0.0f, maxDistanceSq));
}

static int FindRawRootMotionNodeIndex(
    const std::vector<CgltfNodeData>& nodes,
    const CgltfAnimationData& animation) {
    int bestNode = -1;
    float bestScore = -1000000.0f;
    for (const CgltfAnimationChannelData& channel : animation.channels) {
        if (channel.targetPath != "translation" ||
            channel.targetNodeIndex < 0 ||
            channel.targetNodeIndex >= static_cast<int>(nodes.size())) {
            continue;
        }
        const CgltfNodeData& node = nodes[channel.targetNodeIndex];
        const std::string lowerName = ToLowerAsciiString(node.name);
        if (LooksLikeDetailOrAttachmentJointName(lowerName)) {
            continue;
        }
        const bool namedRootCandidate = LooksLikeRootMotionJointName(lowerName);
        const bool rootLevelCandidate = node.parentIndex < 0;
        if (!namedRootCandidate && !rootLevelCandidate) {
            continue;
        }
        float score = 0.0f;
        if (rootLevelCandidate) {
            score += 100.0f;
        }
        if (namedRootCandidate) {
            score += 90.0f;
        }
        if (ContainsAsciiToken(lowerName, "pelvis") || ContainsAsciiToken(lowerName, "hips")) {
            score += 35.0f;
        }
        if (ContainsAsciiToken(lowerName, "spine") || ContainsAsciiToken(lowerName, "chest") || ContainsAsciiToken(lowerName, "head")) {
            score -= 35.0f;
        }
        const float horizontalRange = RawTranslationChannelHorizontalRange(channel, animation.startTime, animation.startTime + animation.duration);
        score += (std::min)(horizontalRange, 10.0f) * 100.0f;
        if (bestNode < 0 || score > bestScore) {
            bestNode = channel.targetNodeIndex;
            bestScore = score;
        }
    }
    return bestNode;
}

static bool IsRawRootMotionRemovalCandidate(
    const std::vector<CgltfNodeData>& nodes,
    const CgltfAnimationChannelData& channel) {
    if (channel.targetPath != "translation" ||
        channel.targetNodeIndex < 0 ||
        channel.targetNodeIndex >= static_cast<int>(nodes.size())) {
        return false;
    }

    const CgltfNodeData& node = nodes[channel.targetNodeIndex];
    const std::string lowerName = ToLowerAsciiString(node.name);
    if (LooksLikeDetailOrAttachmentJointName(lowerName)) {
        return false;
    }

    return LooksLikeRootMotionJointName(lowerName) || node.parentIndex < 0;
}

static int RemoveRawRootMotionTranslations(
    const std::vector<CgltfNodeData>& nodes,
    const CgltfAnimationData& animation,
    const CgltfRootMotionPoseOptions& rootMotionPose,
    std::vector<DirectX::XMFLOAT3>& translations,
    std::vector<unsigned char>& localAnimated) {
    int removedCount = 0;
    auto resetNode = [&](int nodeIndex) {
        if (nodeIndex < 0 ||
            nodeIndex >= static_cast<int>(nodes.size()) ||
            nodeIndex >= static_cast<int>(translations.size())) {
            return;
        }
        ResetRootMotionTranslation(
            translations[nodeIndex],
            nodes[nodeIndex].translation,
            rootMotionPose.lockY);
        if (nodeIndex < static_cast<int>(localAnimated.size())) {
            localAnimated[nodeIndex] = 1;
        }
        ++removedCount;
    };

    if (rootMotionPose.rootJointIndex >= 0) {
        resetNode(rootMotionPose.rootJointIndex);
        return removedCount;
    }

    std::vector<unsigned char> removed(translations.size(), 0);
    for (const CgltfAnimationChannelData& channel : animation.channels) {
        if (!IsRawRootMotionRemovalCandidate(nodes, channel)) {
            continue;
        }
        const int nodeIndex = channel.targetNodeIndex;
        if (nodeIndex >= 0 &&
            nodeIndex < static_cast<int>(removed.size()) &&
            removed[nodeIndex] == 0) {
            resetNode(nodeIndex);
            removed[nodeIndex] = 1;
        }
    }

    if (removedCount == 0) {
        resetNode(FindRawRootMotionNodeIndex(nodes, animation));
    }
    return removedCount;
}

static int GetMorphTargetCountForChannel(const CgltfAnimationChannelData& channel) {
    if (channel.morphTargetCount > 0) {
        return channel.morphTargetCount;
    }
    const int splineFactor = channel.interpolation == "cubic_spline" ? 3 : 1;
    const int divisor = channel.keyCount * splineFactor;
    if (divisor <= 0 || channel.outputScalars.empty() || (channel.outputScalars.size() % divisor) != 0) {
        return 0;
    }
    return static_cast<int>(channel.outputScalars.size() / divisor);
}

static int RawMorphWeightValueOffset(const CgltfAnimationChannelData& channel, int keyIndex, int morphTargetCount) {
    if (morphTargetCount <= 0 || keyIndex < 0) {
        return -1;
    }
    if (channel.interpolation == "cubic_spline") {
        return (keyIndex * 3 + 1) * morphTargetCount;
    }
    return keyIndex * morphTargetCount;
}

static bool GetRawMorphWeightsAtKey(const CgltfAnimationChannelData& channel, int keyIndex, std::vector<float>& outWeights) {
    const int morphTargetCount = GetMorphTargetCountForChannel(channel);
    const int offset = RawMorphWeightValueOffset(channel, keyIndex, morphTargetCount);
    if (morphTargetCount <= 0 || offset < 0 || offset + morphTargetCount > static_cast<int>(channel.outputScalars.size())) {
        return false;
    }
    outWeights.resize(morphTargetCount);
    for (int targetIndex = 0; targetIndex < morphTargetCount; ++targetIndex) {
        outWeights[targetIndex] = channel.outputScalars[offset + targetIndex];
    }
    return true;
}

bool SampleCgltfMorphWeightChannel(const CgltfAnimationChannelData& channel, float timeSeconds, std::vector<float>& outWeights) {
    if (channel.inputTimes.empty() || channel.outputScalars.empty() || GetMorphTargetCountForChannel(channel) <= 0) {
        return false;
    }

    if (channel.inputTimes.size() == 1 || timeSeconds <= channel.inputTimes.front()) {
        return GetRawMorphWeightsAtKey(channel, 0, outWeights);
    }
    const int lastKey = static_cast<int>(channel.inputTimes.size()) - 1;
    if (timeSeconds >= channel.inputTimes.back()) {
        return GetRawMorphWeightsAtKey(channel, lastKey, outWeights);
    }

    for (int keyIndex = 1; keyIndex <= lastKey; ++keyIndex) {
        const float nextTime = channel.inputTimes[keyIndex];
        if (timeSeconds > nextTime) {
            continue;
        }
        const int previousKey = keyIndex - 1;
        std::vector<float> previousWeights;
        std::vector<float> nextWeights;
        if (!GetRawMorphWeightsAtKey(channel, previousKey, previousWeights) ||
            !GetRawMorphWeightsAtKey(channel, keyIndex, nextWeights) ||
            previousWeights.size() != nextWeights.size()) {
            return false;
        }
        const float previousTime = channel.inputTimes[previousKey];
        if (channel.interpolation == "step" || nextTime <= previousTime) {
            outWeights = previousWeights;
            return true;
        }
        const float alpha = (timeSeconds - previousTime) / (nextTime - previousTime);
        outWeights.resize(previousWeights.size());
        for (size_t targetIndex = 0; targetIndex < previousWeights.size(); ++targetIndex) {
            outWeights[targetIndex] = previousWeights[targetIndex] + (nextWeights[targetIndex] - previousWeights[targetIndex]) * alpha;
        }
        return true;
    }

    return GetRawMorphWeightsAtKey(channel, lastKey, outWeights);
}

static bool BuildRuntimeNodeWorldMatrixRecursive(
    int nodeIndex,
    const std::vector<CgltfNodeData>& nodes,
    const std::vector<DirectX::XMFLOAT4X4>& localMatrices,
    const std::vector<unsigned char>& localAnimated,
    std::vector<DirectX::XMFLOAT4X4>& nodeWorldMatrices,
    std::vector<unsigned char>& nodeWorldAnimated,
    std::vector<unsigned char>& state) {
    if (nodeIndex < 0 || nodeIndex >= static_cast<int>(nodes.size())) {
        return false;
    }
    if (state[nodeIndex] == 2) {
        return true;
    }
    if (state[nodeIndex] == 1) {
        printf("[Cgltf] Warning: runtime node animation cycle detected at node=%d\n", nodeIndex);
        return false;
    }
    state[nodeIndex] = 1;

    DirectX::XMMATRIX world = DirectX::XMLoadFloat4x4(&localMatrices[nodeIndex]);
    unsigned char animated = localAnimated[nodeIndex];
    const int parentIndex = nodes[nodeIndex].parentIndex;
    if (parentIndex >= 0 && parentIndex < static_cast<int>(nodes.size())) {
        if (!BuildRuntimeNodeWorldMatrixRecursive(parentIndex, nodes, localMatrices, localAnimated, nodeWorldMatrices, nodeWorldAnimated, state)) {
            return false;
        }
        const DirectX::XMMATRIX parentWorld = DirectX::XMLoadFloat4x4(&nodeWorldMatrices[parentIndex]);
        world = world * parentWorld;
        animated = static_cast<unsigned char>(animated || nodeWorldAnimated[parentIndex]);
    }

    DirectX::XMStoreFloat4x4(&nodeWorldMatrices[nodeIndex], world);
    nodeWorldAnimated[nodeIndex] = animated;
    state[nodeIndex] = 2;
    return true;
}

bool BuildCgltfRuntimeNodeAnimationWorldMatrices(
    const std::vector<CgltfNodeData>& nodes,
    const std::vector<CgltfAnimationData>& animations,
    int animationIndex,
    float timeSeconds,
    CgltfRuntimeNodeAnimationResult& outResult,
    const CgltfRootMotionPoseOptions* rootMotionPose) {
    outResult = {};
    if (nodes.empty() || animationIndex < 0 || animationIndex >= static_cast<int>(animations.size())) {
        return false;
    }

    const CgltfAnimationData& animation = animations[animationIndex];
    const float sampleTime = WrapRuntimeSampleTime(timeSeconds, animation.startTime, animation.duration);
    std::vector<DirectX::XMFLOAT3> translations;
    std::vector<DirectX::XMFLOAT4> rotations;
    std::vector<DirectX::XMFLOAT3> scales;
    translations.reserve(nodes.size());
    rotations.reserve(nodes.size());
    scales.reserve(nodes.size());
    for (const CgltfNodeData& node : nodes) {
        translations.push_back(node.translation);
        rotations.push_back(node.rotation);
        scales.push_back(node.scale);
    }

    std::vector<unsigned char> localAnimated(nodes.size(), 0);
    std::vector<std::vector<float>> nodeMorphWeights(nodes.size());
    std::vector<unsigned char> nodeMorphWeightsAnimated(nodes.size(), 0);
    int sampledChannels = 0;
    int mappedChannels = 0;
    int morphWeightChannels = 0;
    for (const CgltfAnimationChannelData& channel : animation.channels) {
        if (channel.targetPath == "weights") {
            ++morphWeightChannels;
            if (channel.targetNodeIndex >= 0 && channel.targetNodeIndex < static_cast<int>(nodes.size())) {
                std::vector<float> sampledWeights;
                if (SampleCgltfMorphWeightChannel(channel, sampleTime, sampledWeights)) {
                    nodeMorphWeights[channel.targetNodeIndex] = std::move(sampledWeights);
                    nodeMorphWeightsAnimated[channel.targetNodeIndex] = 1;
                }
            }
            continue;
        }
        if (!IsRuntimeAnimationPath(channel.targetPath) ||
            channel.targetNodeIndex < 0 ||
            channel.targetNodeIndex >= static_cast<int>(nodes.size())) {
            continue;
        }

        ++mappedChannels;
        DirectX::XMFLOAT4 sampledValue;
        const bool rotationChannel = channel.targetPath == "rotation";
        if (!SampleRawAnimationChannelValue(channel, sampleTime, sampledValue, rotationChannel)) {
            continue;
        }
        if (channel.targetPath == "translation") {
            translations[channel.targetNodeIndex] = { sampledValue.x, sampledValue.y, sampledValue.z };
        }
        else if (channel.targetPath == "rotation") {
            rotations[channel.targetNodeIndex] = NormalizeQuat4(sampledValue);
        }
        else if (channel.targetPath == "scale") {
            scales[channel.targetNodeIndex] = { sampledValue.x, sampledValue.y, sampledValue.z };
        }
        localAnimated[channel.targetNodeIndex] = 1;
        ++sampledChannels;
    }
    if (rootMotionPose && rootMotionPose->removeFromPose) {
        RemoveRawRootMotionTranslations(nodes, animation, *rootMotionPose, translations, localAnimated);
    }

    std::vector<DirectX::XMFLOAT4X4> localMatrices;
    localMatrices.reserve(nodes.size());
    for (size_t nodeIndex = 0; nodeIndex < nodes.size(); ++nodeIndex) {
        if (localAnimated[nodeIndex]) {
            localMatrices.push_back(ComposeTRS(translations[nodeIndex], rotations[nodeIndex], scales[nodeIndex]));
        }
        else {
            localMatrices.push_back(nodes[nodeIndex].localMatrix);
        }
    }

    outResult.nodeWorldMatrices.assign(nodes.size(), IdentityMatrix());
    outResult.nodeWorldAnimated.assign(nodes.size(), 0);
    std::vector<unsigned char> state(nodes.size(), 0);
    outResult.success = true;
    outResult.finite = true;
    outResult.sampleTime = sampleTime;
    outResult.sampledChannelCount = sampledChannels;
    outResult.mappedChannelCount = mappedChannels;
    outResult.morphWeightChannelCount = morphWeightChannels;
    outResult.nodeMorphWeights = std::move(nodeMorphWeights);
    outResult.nodeMorphWeightsAnimated = std::move(nodeMorphWeightsAnimated);
    for (int nodeIndex = 0; nodeIndex < static_cast<int>(nodes.size()); ++nodeIndex) {
        if (!BuildRuntimeNodeWorldMatrixRecursive(nodeIndex, nodes, localMatrices, localAnimated, outResult.nodeWorldMatrices, outResult.nodeWorldAnimated, state)) {
            outResult.success = false;
            return false;
        }
        if (!IsFiniteMatrix(outResult.nodeWorldMatrices[nodeIndex])) {
            outResult.finite = false;
        }
    }

    return outResult.success && outResult.finite;
}

static DirectX::XMFLOAT3 TransformPointByMatrix(const DirectX::XMFLOAT4& position, const DirectX::XMFLOAT4X4& matrix) {
    DirectX::XMFLOAT4 transformed;
    DirectX::XMStoreFloat4(
        &transformed,
        DirectX::XMVector4Transform(
            DirectX::XMVectorSet(position.x, position.y, position.z, 1.0f),
            DirectX::XMLoadFloat4x4(&matrix)));
    return { transformed.x, transformed.y, transformed.z };
}

static DirectX::XMFLOAT3 SkinPointWithPalette(
    const CgltfMeshData& mesh,
    size_t vertexIndex,
    const std::vector<DirectX::XMFLOAT4X4>& palette) {
    DirectX::XMFLOAT3 accumulated = { 0.0f, 0.0f, 0.0f };
    float totalWeight = 0.0f;
    if (vertexIndex >= mesh.positions.size() ||
        vertexIndex >= mesh.boneIndices.size() ||
        vertexIndex >= mesh.boneWeights.size()) {
        return accumulated;
    }

    const float* jointIndices = &mesh.boneIndices[vertexIndex].x;
    const float* weights = &mesh.boneWeights[vertexIndex].x;
    for (int influenceIndex = 0; influenceIndex < 4; ++influenceIndex) {
        const float weight = weights[influenceIndex];
        const int jointIndex = static_cast<int>(jointIndices[influenceIndex] + 0.5f);
        if (weight <= 0.0f || jointIndex < 0 || jointIndex >= static_cast<int>(palette.size())) {
            continue;
        }
        const DirectX::XMFLOAT3 transformed = TransformPointByMatrix(mesh.positions[vertexIndex], palette[jointIndex]);
        accumulated.x += transformed.x * weight;
        accumulated.y += transformed.y * weight;
        accumulated.z += transformed.z * weight;
        totalWeight += weight;
    }

    if (totalWeight <= 0.000001f) {
        return { mesh.positions[vertexIndex].x, mesh.positions[vertexIndex].y, mesh.positions[vertexIndex].z };
    }
    accumulated.x /= totalWeight;
    accumulated.y /= totalWeight;
    accumulated.z /= totalWeight;
    return accumulated;
}

static float Distance3(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    const float dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

struct SkinBindPoseCandidateScore {
    bool finite = false;
    int vertexCount = 0;
    float averageError = (std::numeric_limits<float>::max)();
    float maxError = (std::numeric_limits<float>::max)();
    float radius = 0.0f;
};

enum class SkinBindPoseScoreTarget {
    MeshLocal,
    MeshWorld
};

static void IncludeScoreBounds(
    const DirectX::XMFLOAT3& point,
    bool& hasBounds,
    DirectX::XMFLOAT3& minPoint,
    DirectX::XMFLOAT3& maxPoint) {
    if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z)) {
        return;
    }
    if (!hasBounds) {
        minPoint = point;
        maxPoint = point;
        hasBounds = true;
        return;
    }
    if (point.x < minPoint.x) minPoint.x = point.x;
    if (point.y < minPoint.y) minPoint.y = point.y;
    if (point.z < minPoint.z) minPoint.z = point.z;
    if (point.x > maxPoint.x) maxPoint.x = point.x;
    if (point.y > maxPoint.y) maxPoint.y = point.y;
    if (point.z > maxPoint.z) maxPoint.z = point.z;
}

static SkinBindPoseCandidateScore ScoreSkinBindPoseCandidate(
    const std::vector<CgltfMeshData>& meshes,
    const std::vector<CgltfMeshInstanceData>& meshInstances,
    int skinIndex,
    const std::vector<DirectX::XMFLOAT4X4>& palette,
    SkinBindPoseScoreTarget targetSpace) {
    SkinBindPoseCandidateScore score;
    if (skinIndex < 0 || palette.empty()) {
        return score;
    }

    bool hasBounds = false;
    DirectX::XMFLOAT3 minPoint = { 0.0f, 0.0f, 0.0f };
    DirectX::XMFLOAT3 maxPoint = { 0.0f, 0.0f, 0.0f };
    double totalError = 0.0;
    float maxError = 0.0f;
    bool finite = true;

    for (const CgltfMeshInstanceData& instance : meshInstances) {
        if (instance.skinIndex != skinIndex) {
            continue;
        }
        for (int primitiveOffset = 0; primitiveOffset < instance.primitiveCount; ++primitiveOffset) {
            const int meshIndex = instance.firstPrimitiveIndex + primitiveOffset;
            if (meshIndex < 0 || meshIndex >= static_cast<int>(meshes.size())) {
                continue;
            }
            const CgltfMeshData& mesh = meshes[meshIndex];
            const size_t vertexCount = (std::min)(mesh.positions.size(), (std::min)(mesh.boneIndices.size(), mesh.boneWeights.size()));
            for (size_t vertexIndex = 0; vertexIndex < vertexCount; ++vertexIndex) {
                const DirectX::XMFLOAT4& weights = mesh.boneWeights[vertexIndex];
                const float weightSum = weights.x + weights.y + weights.z + weights.w;
                if (weightSum <= 0.000001f) {
                    continue;
                }
                const DirectX::XMFLOAT3 raw = { mesh.positions[vertexIndex].x, mesh.positions[vertexIndex].y, mesh.positions[vertexIndex].z };
                const DirectX::XMFLOAT3 expected = targetSpace == SkinBindPoseScoreTarget::MeshWorld
                    ? TransformPointByMatrix(mesh.positions[vertexIndex], instance.worldMatrix)
                    : raw;
                const DirectX::XMFLOAT3 skinned = SkinPointWithPalette(mesh, vertexIndex, palette);
                IncludeScoreBounds(expected, hasBounds, minPoint, maxPoint);
                const float error = Distance3(expected, skinned);
                finite = finite && std::isfinite(error) && std::isfinite(skinned.x) && std::isfinite(skinned.y) && std::isfinite(skinned.z);
                totalError += error;
                if (error > maxError) {
                    maxError = error;
                }
                ++score.vertexCount;
            }
        }
    }

    if (score.vertexCount > 0 && finite) {
        score.finite = true;
        score.averageError = static_cast<float>(totalError / static_cast<double>(score.vertexCount));
        score.maxError = maxError;
        if (hasBounds) {
            const float sx = maxPoint.x - minPoint.x;
            const float sy = maxPoint.y - minPoint.y;
            const float sz = maxPoint.z - minPoint.z;
            score.radius = std::sqrt((sx * sx + sy * sy + sz * sz) * 0.25f);
        }
    }
    return score;
}

static float NormalizedSkinCandidateAverageError(const SkinBindPoseCandidateScore& score) {
    if (!score.finite || score.vertexCount <= 0) {
        return (std::numeric_limits<float>::max)();
    }
    const float radius = (std::max)(score.radius, 0.000001f);
    return score.averageError / radius;
}

static float NormalizedSkinCandidateMaxError(const SkinBindPoseCandidateScore& score) {
    if (!score.finite || score.vertexCount <= 0) {
        return (std::numeric_limits<float>::max)();
    }
    const float radius = (std::max)(score.radius, 0.000001f);
    return score.maxError / radius;
}

static bool IsSourceSkinCandidateAcceptable(const SkinBindPoseCandidateScore& score) {
    if (!score.finite || score.vertexCount <= 0) {
        return false;
    }
    // Recomputed inverse binds are perfect at bind pose by construction, but
    // they can erase the authored skin space and twist animation. Treat source
    // inverse binds as usable unless their vertex-space bind error is clearly
    // catastrophic for the mesh scale.
    const float averageLimit = (std::max)(0.10f, score.radius * 0.20f);
    const float maxLimit = (std::max)(0.50f, score.radius * 0.75f);
    return score.averageError <= averageLimit || score.maxError <= maxLimit;
}

static void PrintRuntimeSkinMotionDiagnostics(
    const std::vector<CgltfMeshData>& meshes,
    const std::vector<CgltfMeshInstanceData>& meshInstances,
    const std::vector<CgltfSkinData>& skins,
    const std::vector<CgltfRuntimeSkeletonData>& runtimeSkeletons,
    const std::vector<CgltfRuntimeAnimationClipData>& runtimeAnimationClips) {
    if (!kCgltfVerboseLoadLog) {
        return;
    }
    for (size_t clipIndex = 0; clipIndex < runtimeAnimationClips.size(); ++clipIndex) {
        const CgltfRuntimeAnimationClipData& clip = runtimeAnimationClips[clipIndex];
        if (clip.skeletonIndex < 0 || clip.skeletonIndex >= static_cast<int>(runtimeSkeletons.size())) {
            continue;
        }
        const int skinIndex = runtimeSkeletons[clip.skeletonIndex].skinIndex;
        if (skinIndex < 0 || skinIndex >= static_cast<int>(skins.size())) {
            continue;
        }

        int meshIndex = -1;
        int nodeIndex = -1;
        for (const CgltfMeshInstanceData& instance : meshInstances) {
            if (instance.skinIndex != skinIndex) {
                continue;
            }
            for (int primitiveOffset = 0; primitiveOffset < instance.primitiveCount; ++primitiveOffset) {
                const int candidateMeshIndex = instance.firstPrimitiveIndex + primitiveOffset;
                if (candidateMeshIndex >= 0 && candidateMeshIndex < static_cast<int>(meshes.size()) &&
                    !meshes[candidateMeshIndex].positions.empty()) {
                    meshIndex = candidateMeshIndex;
                    nodeIndex = instance.nodeIndex;
                    break;
                }
            }
            if (meshIndex >= 0) {
                break;
            }
        }
        if (meshIndex < 0) {
            continue;
        }

        const float clipSpan = clip.endTime > clip.startTime
            ? clip.endTime - clip.startTime
            : clip.duration;
        const float timeA = 0.0f;
        const float timeB = clipSpan * 0.5f;
        CgltfRuntimeAnimationPaletteResult paletteA;
        CgltfRuntimeAnimationPaletteResult paletteB;
        if (!BuildCgltfRuntimeAnimationPalette(runtimeSkeletons, runtimeAnimationClips, clip.skeletonIndex, static_cast<int>(clipIndex), timeA, 256, paletteA) ||
            !BuildCgltfRuntimeAnimationPalette(runtimeSkeletons, runtimeAnimationClips, clip.skeletonIndex, static_cast<int>(clipIndex), timeB, 256, paletteB)) {
            continue;
        }

        const CgltfMeshData& mesh = meshes[meshIndex];
        double totalDelta = 0.0;
        float maxDelta = 0.0f;
        size_t movingVertexCount = 0;
        size_t weightedVertexCount = 0;
        float firstWeightSum = 0.0f;
        DirectX::XMFLOAT4 firstBones = { 0, 0, 0, 0 };
        DirectX::XMFLOAT4 firstWeights = { 0, 0, 0, 0 };
        for (size_t vertexIndex = 0; vertexIndex < mesh.positions.size(); ++vertexIndex) {
            if (vertexIndex >= mesh.boneWeights.size() || vertexIndex >= mesh.boneIndices.size()) {
                continue;
            }
            const DirectX::XMFLOAT4& weights = mesh.boneWeights[vertexIndex];
            const float weightSum = weights.x + weights.y + weights.z + weights.w;
            if (weightSum <= 0.000001f) {
                continue;
            }
            if (weightedVertexCount == 0) {
                firstBones = mesh.boneIndices[vertexIndex];
                firstWeights = weights;
                firstWeightSum = weightSum;
            }
            ++weightedVertexCount;
            const DirectX::XMFLOAT3 skinnedA = SkinPointWithPalette(mesh, vertexIndex, paletteA.palette);
            const DirectX::XMFLOAT3 skinnedB = SkinPointWithPalette(mesh, vertexIndex, paletteB.palette);
            const float delta = Distance3(skinnedA, skinnedB);
            totalDelta += delta;
            if (delta > maxDelta) {
                maxDelta = delta;
            }
            if (delta > 0.0001f) {
                ++movingVertexCount;
            }
        }
        const double averageDelta = weightedVertexCount > 0
            ? totalDelta / static_cast<double>(weightedVertexCount)
            : 0.0;
        printf("[Cgltf] RuntimeSkinMotion clip=%zu '%s' skin=%d skeleton=%d mesh=%d node=%d vertices=%zu weightedVertices=%zu movingVertices=%zu timeA=%.3f timeB=%.3f avgDelta=%.6f maxDelta=%.6f firstBones=(%.0f,%.0f,%.0f,%.0f) firstWeights=(%.3f,%.3f,%.3f,%.3f) firstWeightSum=%.3f\n",
            clipIndex,
            clip.name.c_str(),
            skinIndex,
            clip.skeletonIndex,
            meshIndex,
            nodeIndex,
            mesh.positions.size(),
            weightedVertexCount,
            movingVertexCount,
            paletteA.sampleTime,
            paletteB.sampleTime,
            averageDelta,
            maxDelta,
            firstBones.x,
            firstBones.y,
            firstBones.z,
            firstBones.w,
            firstWeights.x,
            firstWeights.y,
            firstWeights.z,
            firstWeights.w,
            firstWeightSum);
        return;
    }
}

static void PrintRuntimePaletteDiagnostics(
    const char* label,
    int skeletonIndex,
    const CgltfRuntimeSkeletonData& skeleton,
    const std::vector<DirectX::XMFLOAT4X4>& modelMatrices,
    float sampleTime) {
    float maxIdentityError = 0.0f;
    float maxAbsValue = 0.0f;
    bool finite = true;
    int maxJointIndex = -1;
    for (int jointIndex = 0; jointIndex < static_cast<int>(skeleton.joints.size()); ++jointIndex) {
        const DirectX::XMFLOAT4X4 palette = BuildRuntimePaletteMatrix(skeleton, static_cast<size_t>(jointIndex), modelMatrices[jointIndex]);
        const float identityError = MaxAbsDiffFromIdentity(palette);
        if (identityError > maxIdentityError) {
            maxIdentityError = identityError;
            maxJointIndex = jointIndex;
        }
        const float absValue = MaxAbsMatrixValue(palette);
        if (absValue > maxAbsValue) {
            maxAbsValue = absValue;
        }
        if (!IsFiniteMatrix(palette)) {
            finite = false;
        }
    }

    DirectX::XMFLOAT4X4 rootModel = modelMatrices.empty() ? IdentityMatrix() : modelMatrices[0];
    const char* maxJointName = maxJointIndex >= 0 && maxJointIndex < static_cast<int>(skeleton.joints.size())
        ? skeleton.joints[maxJointIndex].name.c_str()
        : "";
    printf("[Cgltf] Runtime%s skeleton=%d '%s' time=%.3f paletteMaxIdentityError=%.6f paletteMaxAbs=%.6f finite=%d maxJoint=%d '%s' rootModelT=(%.6f, %.6f, %.6f)\n",
        label,
        skeletonIndex,
        skeleton.name.c_str(),
        sampleTime,
        maxIdentityError,
        maxAbsValue,
        finite ? 1 : 0,
        maxJointIndex,
        maxJointName,
        rootModel._41,
        rootModel._42,
        rootModel._43);
}

static void ValidateRuntimeAnimationSampling(
    const std::vector<CgltfRuntimeSkeletonData>& runtimeSkeletons,
    const std::vector<CgltfRuntimeAnimationClipData>& runtimeAnimationClips) {
    if (!kCgltfVerboseLoadLog) {
        return;
    }
    for (int skeletonIndex = 0; skeletonIndex < static_cast<int>(runtimeSkeletons.size()); ++skeletonIndex) {
        const CgltfRuntimeSkeletonData& skeleton = runtimeSkeletons[skeletonIndex];
        std::vector<DirectX::XMFLOAT4X4> localMatrices;
        localMatrices.reserve(skeleton.joints.size());
        for (const CgltfRuntimeJointData& joint : skeleton.joints) {
            localMatrices.push_back(joint.localBindMatrix);
        }
        std::vector<DirectX::XMFLOAT4X4> modelMatrices;
        if (BuildRuntimeModelMatrices(skeleton, localMatrices, modelMatrices)) {
            PrintRuntimePaletteDiagnostics("BindPose", skeletonIndex, skeleton, modelMatrices, 0.0f);
        }
    }

    for (const CgltfRuntimeAnimationClipData& clip : runtimeAnimationClips) {
        if (clip.skeletonIndex < 0 || clip.skeletonIndex >= static_cast<int>(runtimeSkeletons.size())) {
            continue;
        }
        const CgltfRuntimeSkeletonData& skeleton = runtimeSkeletons[clip.skeletonIndex];
        const float sampleTimes[] = {
            clip.startTime,
            (clip.startTime + clip.endTime) * 0.5f,
            clip.endTime
        };

        for (float sampleTime : sampleTimes) {
            std::vector<DirectX::XMFLOAT3> translations;
            std::vector<DirectX::XMFLOAT4> rotations;
            std::vector<DirectX::XMFLOAT3> scales;
            translations.reserve(skeleton.joints.size());
            rotations.reserve(skeleton.joints.size());
            scales.reserve(skeleton.joints.size());
            for (const CgltfRuntimeJointData& joint : skeleton.joints) {
                translations.push_back(joint.localBindTranslation);
                rotations.push_back(joint.localBindRotation);
                scales.push_back(joint.localBindScale);
            }

            int sampledChannels = 0;
            for (const CgltfRuntimeAnimationChannelData& channel : clip.channels) {
                if (channel.targetJointIndex < 0 || channel.targetJointIndex >= static_cast<int>(skeleton.joints.size())) {
                    continue;
                }
                DirectX::XMFLOAT4 sampledValue;
                const bool rotationChannel = channel.targetPath == "rotation";
                if (!SampleRuntimeChannelValue(channel, sampleTime, sampledValue, rotationChannel)) {
                    continue;
                }
                if (channel.targetPath == "translation") {
                    translations[channel.targetJointIndex] = { sampledValue.x, sampledValue.y, sampledValue.z };
                }
                else if (channel.targetPath == "rotation") {
                    rotations[channel.targetJointIndex] = NormalizeQuat4(sampledValue);
                }
                else if (channel.targetPath == "scale") {
                    scales[channel.targetJointIndex] = { sampledValue.x, sampledValue.y, sampledValue.z };
                }
                ++sampledChannels;
            }

            std::vector<DirectX::XMFLOAT4X4> localMatrices;
            localMatrices.reserve(skeleton.joints.size());
            for (size_t jointIndex = 0; jointIndex < skeleton.joints.size(); ++jointIndex) {
                localMatrices.push_back(ComposeTRS(translations[jointIndex], rotations[jointIndex], scales[jointIndex]));
            }

            std::vector<DirectX::XMFLOAT4X4> modelMatrices;
            if (BuildRuntimeModelMatrices(skeleton, localMatrices, modelMatrices)) {
                PrintRuntimePaletteDiagnostics("Sample", clip.skeletonIndex, skeleton, modelMatrices, sampleTime);
                printf("[Cgltf] RuntimeSampleClip animation=%d '%s' skeleton=%d sampledChannels=%d/%d time=%.3f\n",
                    clip.sourceAnimationIndex,
                    clip.name.c_str(),
                    clip.skeletonIndex,
                    sampledChannels,
                    clip.mappedChannelCount,
                    sampleTime);
            }
        }
    }
}

bool CgltfModelData::LoadGLB(const wchar_t* path, bool allowAnimationOnly, bool loadMorphTargets) {
    // Convert wide path to UTF-8
    char utf8[1024];
    WideCharToMultiByte(CP_UTF8, 0, path, -1, utf8, sizeof(utf8), nullptr, nullptr);

    cgltf_options opts = {};
    ConfigureCgltfFileIo(opts);
    cgltf_data* data = nullptr;
    if (cgltf_parse_file(&opts, utf8, &data) != cgltf_result_success) {
        error = "cgltf parse failed: " + std::string(utf8);
        return false;
    }
    if (cgltf_load_buffers(&opts, data, utf8) != cgltf_result_success) {
        error = "cgltf load buffers failed";
        cgltf_free(data);
        return false;
    }

    meshes.clear();
    images.clear();
    materials.clear();
    nodes.clear();
    meshInstances.clear();
    skins.clear();
    animations.clear();
    runtimeSkeletons.clear();
    runtimeAnimationClips.clear();

    printf("[Cgltf] Source summary nodes=%zu meshes=%zu materials=%zu images=%zu skins=%zu animations=%zu\n",
        data->nodes_count,
        data->meshes_count,
        data->materials_count,
        data->images_count,
        data->skins_count,
        data->animations_count);

    images.reserve(data->images_count);
    for (size_t ii = 0; ii < data->images_count; ++ii) {
        const cgltf_image& srcImage = data->images[ii];
        CgltfImageData image;
        image.name = SafeString(srcImage.name);
        image.uri = SafeString(srcImage.uri);
        image.mimeType = SafeString(srcImage.mime_type);
        image.embedded = srcImage.buffer_view != nullptr;
        image.dataSize = srcImage.buffer_view ? srcImage.buffer_view->size : 0;
        if (srcImage.buffer_view && srcImage.buffer_view->size > 0) {
            const unsigned char* bytes = nullptr;
            if (srcImage.buffer_view->data) {
                bytes = static_cast<const unsigned char*>(srcImage.buffer_view->data);
            }
            else if (srcImage.buffer_view->buffer && srcImage.buffer_view->buffer->data) {
                bytes = static_cast<const unsigned char*>(srcImage.buffer_view->buffer->data) + srcImage.buffer_view->offset;
            }
            if (bytes) {
                image.bytes.assign(bytes, bytes + srcImage.buffer_view->size);
            }
        }
        images.push_back(std::move(image));
    }

    if (kCgltfVerboseLoadLog) {
        for (size_t ii = 0; ii < images.size(); ++ii) {
            const CgltfImageData& image = images[ii];
            printf("[Cgltf] Image[%zu] name='%s' uri='%s' mime='%s' embedded=%d bytes=%zu\n",
                ii,
                image.name.c_str(),
                image.uri.c_str(),
                image.mimeType.c_str(),
                image.embedded ? 1 : 0,
                image.bytes.size());
        }
    }

    materials.reserve(data->materials_count);
    for (size_t mi = 0; mi < data->materials_count; ++mi) {
        const cgltf_material& srcMaterial = data->materials[mi];
        CgltfMaterialData material;
        material.name = SafeString(srcMaterial.name);
        material.doubleSided = srcMaterial.double_sided != 0;
        material.workflow = CgltfMaterialWorkflow::MetallicRoughness;
        material.alphaMode = ConvertAlphaMode(srcMaterial.alpha_mode);
        material.alphaCutoff = srcMaterial.alpha_cutoff;
        const cgltf_pbr_metallic_roughness& pbr = srcMaterial.pbr_metallic_roughness;
        material.baseColorFactor = {
            pbr.base_color_factor[0],
            pbr.base_color_factor[1],
            pbr.base_color_factor[2],
            pbr.base_color_factor[3]
        };
        material.metallicFactor = pbr.metallic_factor;
        material.roughnessFactor = pbr.roughness_factor;
        material.emissiveFactor = {
            srcMaterial.emissive_factor[0],
            srcMaterial.emissive_factor[1],
            srcMaterial.emissive_factor[2]
        };
        material.emissiveStrength = srcMaterial.has_emissive_strength
            ? (std::max)(0.0f, srcMaterial.emissive_strength.emissive_strength)
            : 1.0f;
        material.baseColorTexture = GetTextureBinding(data, pbr.base_color_texture);
        material.metallicRoughnessTexture = GetTextureBinding(data, pbr.metallic_roughness_texture);
        material.normalTexture = GetTextureBinding(data, srcMaterial.normal_texture);
        material.occlusionTexture = GetTextureBinding(data, srcMaterial.occlusion_texture);
        material.emissiveTexture = GetTextureBinding(data, srcMaterial.emissive_texture);
        material.normalScale = material.normalTexture.scale;
        material.occlusionStrength = material.occlusionTexture.strength;
        material.baseColorImage = material.baseColorTexture.imageIndex;
        material.metallicRoughnessImage = material.metallicRoughnessTexture.imageIndex;
        material.normalImage = material.normalTexture.imageIndex;
        material.occlusionImage = material.occlusionTexture.imageIndex;
        material.emissiveImage = material.emissiveTexture.imageIndex;
        if (srcMaterial.has_specular) {
            material.hasSpecularExtension = true;
            material.specularScalar = Clamp01(srcMaterial.specular.specular_factor);
            material.specularColorFactor = {
                srcMaterial.specular.specular_color_factor[0],
                srcMaterial.specular.specular_color_factor[1],
                srcMaterial.specular.specular_color_factor[2]
            };
            material.specularTexture = GetTextureBinding(data, srcMaterial.specular.specular_texture);
            material.specularColorTexture = GetTextureBinding(data, srcMaterial.specular.specular_color_texture);
            material.specularImage = material.specularTexture.imageIndex;
            material.specularColorImage = material.specularColorTexture.imageIndex;
            material.specularFactor = {
                0.04f * material.specularScalar * material.specularColorFactor.x,
                0.04f * material.specularScalar * material.specularColorFactor.y,
                0.04f * material.specularScalar * material.specularColorFactor.z
            };
        }
        if (srcMaterial.has_ior) {
            material.hasIorExtension = true;
            material.ior = (std::max)(1.0f, srcMaterial.ior.ior);
            if (!material.hasSpecularExtension) {
                const float f0Base = (material.ior - 1.0f) / (material.ior + 1.0f);
                const float dielectricF0 = f0Base * f0Base;
                material.specularFactor = { dielectricF0, dielectricF0, dielectricF0 };
            }
        }
        AppendUnsupportedExtension(material.unsupportedExtensions, srcMaterial.has_clearcoat != 0, "KHR_materials_clearcoat");
        AppendUnsupportedExtension(material.unsupportedExtensions, srcMaterial.has_transmission != 0, "KHR_materials_transmission");
        AppendUnsupportedExtension(material.unsupportedExtensions, srcMaterial.has_volume != 0, "KHR_materials_volume");
        AppendUnsupportedExtension(material.unsupportedExtensions, srcMaterial.has_sheen != 0, "KHR_materials_sheen");
        AppendUnsupportedExtension(material.unsupportedExtensions, srcMaterial.has_iridescence != 0, "KHR_materials_iridescence");
        AppendUnsupportedExtension(material.unsupportedExtensions, srcMaterial.has_diffuse_transmission != 0, "KHR_materials_diffuse_transmission");
        AppendUnsupportedExtension(material.unsupportedExtensions, srcMaterial.has_anisotropy != 0, "KHR_materials_anisotropy");
        AppendUnsupportedExtension(material.unsupportedExtensions, srcMaterial.has_dispersion != 0, "KHR_materials_dispersion");
        if (srcMaterial.has_pbr_specular_glossiness) {
            const cgltf_pbr_specular_glossiness& specGloss = srcMaterial.pbr_specular_glossiness;
            material.usesSpecularGlossiness = true;
            material.workflow = CgltfMaterialWorkflow::SpecularGlossiness;
            material.baseColorFactor = {
                specGloss.diffuse_factor[0],
                specGloss.diffuse_factor[1],
                specGloss.diffuse_factor[2],
                specGloss.diffuse_factor[3]
            };
            CgltfTextureBinding diffuseTexture = GetTextureBinding(data, specGloss.diffuse_texture);
            if (diffuseTexture.imageIndex >= 0) {
                material.baseColorTexture = diffuseTexture;
                material.baseColorImage = diffuseTexture.imageIndex;
            }
            material.specularFactor = {
                specGloss.specular_factor[0],
                specGloss.specular_factor[1],
                specGloss.specular_factor[2]
            };
            material.glossinessFactor = Clamp01(specGloss.glossiness_factor);
            material.specularGlossinessTexture = GetTextureBinding(data, specGloss.specular_glossiness_texture);
            material.specularGlossinessImage = material.specularGlossinessTexture.imageIndex;
            material.metallicFactor = 0.0f;
            material.roughnessFactor = ApproximateSpecGlossRoughness(material.glossinessFactor);
        }
        materials.push_back(std::move(material));
    }

    if (kCgltfVerboseLoadLog) {
        for (size_t mi = 0; mi < materials.size(); ++mi) {
            const CgltfMaterialData& material = materials[mi];
            printf("[Cgltf] Material[%zu] name='%s' doubleSided=%d workflow=%s alpha=%s baseColor=(%.3f, %.3f, %.3f, %.3f) metallic=%.3f roughness=%.3f specular=(%.3f, %.3f, %.3f) specScalar=%.3f ior=%.3f gloss=%.3f emissiveStrength=%.3f tex(base=%d mr=%d normal=%d ao=%d emissive=%d specGloss=%d spec=%d specColor=%d) unsupported='%s'\n",
                mi,
                material.name.c_str(),
                material.doubleSided ? 1 : 0,
                CgltfMaterialWorkflowName(material.workflow),
                CgltfAlphaModeName(material.alphaMode),
                material.baseColorFactor.x,
                material.baseColorFactor.y,
                material.baseColorFactor.z,
                material.baseColorFactor.w,
                material.metallicFactor,
                material.roughnessFactor,
                material.specularFactor.x,
                material.specularFactor.y,
                material.specularFactor.z,
                material.specularScalar,
                material.ior,
                material.glossinessFactor,
                material.emissiveStrength,
                material.baseColorImage,
                material.metallicRoughnessImage,
                material.normalImage,
                material.occlusionImage,
                material.emissiveImage,
                material.specularGlossinessImage,
                material.specularImage,
                material.specularColorImage,
                material.unsupportedExtensions.c_str());
        }
    }

    nodes.reserve(data->nodes_count);
    for (size_t ni = 0; ni < data->nodes_count; ++ni) {
        const cgltf_node& srcNode = data->nodes[ni];
        CgltfNodeData node;
        node.name = SafeString(srcNode.name);
        node.parentIndex = GetNodeIndex(data, srcNode.parent);
        node.meshIndex = GetMeshIndex(data, srcNode.mesh);
        node.skinIndex = GetSkinIndex(data, srcNode.skin);
        node.hasTranslation = srcNode.has_translation != 0;
        node.hasRotation = srcNode.has_rotation != 0;
        node.hasScale = srcNode.has_scale != 0;
        node.hasMatrix = srcNode.has_matrix != 0;
        if (srcNode.has_translation) {
            node.translation = { srcNode.translation[0], srcNode.translation[1], srcNode.translation[2] };
        }
        if (srcNode.has_rotation) {
            node.rotation = { srcNode.rotation[0], srcNode.rotation[1], srcNode.rotation[2], srcNode.rotation[3] };
        }
        if (srcNode.has_scale) {
            node.scale = { srcNode.scale[0], srcNode.scale[1], srcNode.scale[2] };
        }
        if (srcNode.weights && srcNode.weights_count > 0) {
            node.morphWeights.resize(srcNode.weights_count, 0.0f);
            for (size_t wi = 0; wi < srcNode.weights_count; ++wi) {
                node.morphWeights[wi] = srcNode.weights[wi];
            }
        }
        node.matrix = srcNode.has_matrix ? MatrixFromFloats(srcNode.matrix) : IdentityMatrix();
        node.localMatrix = srcNode.has_matrix ? node.matrix : ComposeTRS(node.translation, node.rotation, node.scale);
        node.worldMatrix = node.localMatrix;
        nodes.push_back(node);
    }
    for (int ni = 0; ni < static_cast<int>(nodes.size()); ++ni) {
        const int parent = nodes[ni].parentIndex;
        if (parent >= 0 && parent < static_cast<int>(nodes.size())) {
            nodes[parent].children.push_back(ni);
        }
    }
    std::vector<unsigned char> nodeWorldState(nodes.size(), 0);
    for (int ni = 0; ni < static_cast<int>(nodes.size()); ++ni) {
        ComputeNodeWorldRecursive(ni, nodes, nodeWorldState);
    }

    skins.reserve(data->skins_count);
    for (size_t si = 0; si < data->skins_count; ++si) {
        const cgltf_skin& srcSkin = data->skins[si];
        CgltfSkinData skin;
        skin.name = SafeString(srcSkin.name);
        skin.skeletonNodeIndex = GetNodeIndex(data, srcSkin.skeleton);
        skin.meshBindTransformInverse = IdentityMatrix();
        skin.jointNodeIndices.reserve(srcSkin.joints_count);
        for (size_t ji = 0; ji < srcSkin.joints_count; ++ji) {
            skin.jointNodeIndices.push_back(GetNodeIndex(data, srcSkin.joints[ji]));
        }
        if (srcSkin.inverse_bind_matrices) {
            skin.inverseBindMatrices.resize(srcSkin.inverse_bind_matrices->count, IdentityMatrix());
            for (size_t ii = 0; ii < srcSkin.inverse_bind_matrices->count; ++ii) {
                cgltf_float values[16] = {};
                if (cgltf_accessor_read_float(srcSkin.inverse_bind_matrices, ii, values, 16)) {
                    skin.inverseBindMatrices[ii] = MatrixFromFloats(values);
                }
            }
        }
        skin.jointBindWorldMatrices.resize(skin.jointNodeIndices.size(), IdentityMatrix());
        skin.bindPosePalette.resize(skin.jointNodeIndices.size(), IdentityMatrix());
        for (size_t ji = 0; ji < skin.jointNodeIndices.size(); ++ji) {
            const int jointNodeIndex = skin.jointNodeIndices[ji];
            DirectX::XMFLOAT4X4 jointWorld = IdentityMatrix();
            if (jointNodeIndex >= 0 && jointNodeIndex < static_cast<int>(nodes.size())) {
                jointWorld = nodes[jointNodeIndex].worldMatrix;
            }
            skin.jointBindWorldMatrices[ji] = jointWorld;
        }
        skins.push_back(std::move(skin));
    }

    if (kCgltfVerboseLoadLog) {
        for (size_t si = 0; si < skins.size(); ++si) {
            const CgltfSkinData& skin = skins[si];
            printf("[Cgltf] Skin[%zu] name='%s' skeletonNode=%d joints=%zu inverseBind=%zu\n",
                si,
                skin.name.c_str(),
                skin.skeletonNodeIndex,
                skin.jointNodeIndices.size(),
                skin.inverseBindMatrices.size());
        }
    }

    animations.reserve(data->animations_count);
    for (size_t ai = 0; ai < data->animations_count; ++ai) {
        const cgltf_animation& srcAnimation = data->animations[ai];
        CgltfAnimationData animation;
        animation.name = SafeString(srcAnimation.name);
        animation.channels.reserve(srcAnimation.channels_count);
        for (size_t ci = 0; ci < srcAnimation.channels_count; ++ci) {
            const cgltf_animation_channel& srcChannel = srcAnimation.channels[ci];
            CgltfAnimationChannelData channel;
            channel.targetNodeIndex = GetNodeIndex(data, srcChannel.target_node);
            channel.targetPath = AnimationPathName(srcChannel.target_path);
            channel.interpolation = srcChannel.sampler ? InterpolationName(srcChannel.sampler->interpolation) : "unknown";
            if (srcChannel.sampler && srcChannel.sampler->input) {
                channel.keyCount = static_cast<int>(srcChannel.sampler->input->count);
                channel.inputTimes.resize(srcChannel.sampler->input->count, 0.0f);
                for (size_t ki = 0; ki < srcChannel.sampler->input->count; ++ki) {
                    cgltf_float time = 0.0f;
                    if (cgltf_accessor_read_float(srcChannel.sampler->input, ki, &time, 1)) {
                        channel.inputTimes[ki] = time;
                    }
                }
                if (srcChannel.sampler->input->count > 0) {
                    channel.startTime = channel.inputTimes.front();
                    channel.endTime = channel.inputTimes.back();
                    if (animation.channels.empty() || channel.startTime < animation.startTime) {
                        animation.startTime = channel.startTime;
                    }
                    if (channel.endTime > animation.duration) {
                        animation.duration = channel.endTime;
                    }
                }
            }
            if (srcChannel.sampler && srcChannel.sampler->output) {
                const cgltf_accessor* output = srcChannel.sampler->output;
                const cgltf_size components = cgltf_num_components(output->type);
                const cgltf_size readComponents = components < 4 ? components : 4;
                channel.outputComponentCount = static_cast<int>(components);
                channel.outputValueCount = static_cast<int>(output->count);
                channel.outputValues.resize(output->count, { 0.0f, 0.0f, 0.0f, 0.0f });
                if (channel.targetPath == "weights") {
                    channel.outputScalars.resize(output->count * components, 0.0f);
                    if (!channel.outputScalars.empty()) {
                        cgltf_accessor_unpack_floats(output, channel.outputScalars.data(), channel.outputScalars.size());
                    }
                    const int splineFactor = channel.interpolation == "cubic_spline" ? 3 : 1;
                    const int divisor = channel.keyCount * splineFactor;
                    if (divisor > 0 && (channel.outputScalars.size() % divisor) == 0) {
                        channel.morphTargetCount = static_cast<int>(channel.outputScalars.size() / divisor);
                    }
                }
                for (size_t oi = 0; oi < output->count; ++oi) {
                    cgltf_float values[4] = {};
                    if (cgltf_accessor_read_float(output, oi, values, readComponents)) {
                        channel.outputValues[oi] = { values[0], values[1], values[2], values[3] };
                    }
                }
            }
            animation.channels.push_back(std::move(channel));
        }
        animations.push_back(std::move(animation));
    }

    if (kCgltfVerboseLoadLog) {
        for (size_t ai = 0; ai < animations.size(); ++ai) {
            const CgltfAnimationData& animation = animations[ai];
            printf("[Cgltf] Animation[%zu] name='%s' range=(%.3f, %.3f) duration=%.3f channels=%zu\n",
                ai,
                animation.name.c_str(),
                animation.startTime,
                animation.duration,
                animation.duration,
                animation.channels.size());
            for (size_t ci = 0; ci < animation.channels.size() && ci < 8; ++ci) {
                const CgltfAnimationChannelData& channel = animation.channels[ci];
                printf("[Cgltf]   Channel[%zu] node=%d path=%s interpolation=%s keys=%d outputs=%d components=%d range=(%.3f, %.3f)\n",
                    ci,
                    channel.targetNodeIndex,
                    channel.targetPath.c_str(),
                    channel.interpolation.c_str(),
                    channel.keyCount,
                    channel.outputValueCount,
                    channel.outputComponentCount,
                    channel.startTime,
                    channel.endTime);
            }
        }
    }

    std::vector<int> firstPrimitiveBySourceMesh(data->meshes_count, -1);
    std::vector<int> primitiveCountBySourceMesh(data->meshes_count, 0);
    for (size_t mi = 0; mi < data->meshes_count; ++mi) {
        const cgltf_mesh& srcMesh = data->meshes[mi];
        for (size_t pi = 0; pi < srcMesh.primitives_count; ++pi) {
            const cgltf_primitive& prim = srcMesh.primitives[pi];
            CgltfMeshData mesh;
            mesh.name = srcMesh.name ? srcMesh.name : "mesh";
            mesh.materialIndex = GetMaterialIndex(data, prim.material);
            mesh.sourceMeshIndex = static_cast<int>(mi);
            mesh.primitiveIndex = static_cast<int>(pi);
            if (firstPrimitiveBySourceMesh[mi] < 0) {
                firstPrimitiveBySourceMesh[mi] = static_cast<int>(meshes.size());
            }
            primitiveCountBySourceMesh[mi]++;

            std::vector<DirectX::XMFLOAT4> jointSets[2];
            std::vector<DirectX::XMFLOAT4> weightSets[2];

            // Read vertex attributes. glTF can provide JOINTS_0/WEIGHTS_0 and
            // JOINTS_1/WEIGHTS_1 for 8-influence skins; compact them after the loop.
            for (size_t ai = 0; ai < prim.attributes_count; ++ai) {
                const cgltf_attribute& attr = prim.attributes[ai];
                if (!attr.data || attr.data->count == 0) continue;

                size_t count = attr.data->count;
                size_t comps = cgltf_num_components(attr.data->type);
                std::vector<float> buf(count * comps);
                cgltf_accessor_unpack_floats(attr.data, buf.data(), count * comps);

                switch (attr.type) {
                case cgltf_attribute_type_position:
                    mesh.positions.resize(count);
                    for (size_t i = 0; i < count; ++i)
                        mesh.positions[i] = { buf[i*3], buf[i*3+1], buf[i*3+2], 1.0f };
                    break;
                case cgltf_attribute_type_normal:
                    mesh.normals.resize(count);
                    for (size_t i = 0; i < count; ++i)
                        mesh.normals[i] = { buf[i*3], buf[i*3+1], buf[i*3+2], 0.0f };
                    break;
                case cgltf_attribute_type_tangent:
                    mesh.tangents.resize(count);
                    for (size_t i = 0; i < count; ++i)
                        mesh.tangents[i] = { buf[i*4], buf[i*4+1], buf[i*4+2], buf[i*4+3] };
                    break;
                case cgltf_attribute_type_texcoord:
                    if (attr.index == 0 || attr.index == 1) {
                        if (mesh.texcoords.size() < count) {
                            mesh.texcoords.resize(count, { 0.0f, 0.0f, 0.0f, 0.0f });
                        }
                        for (size_t i = 0; i < count; ++i) {
                            if (attr.index == 0) {
                                mesh.texcoords[i].x = buf[i * 2];
                                mesh.texcoords[i].y = buf[i * 2 + 1];
                            }
                            else {
                                mesh.texcoords[i].z = buf[i * 2];
                                mesh.texcoords[i].w = buf[i * 2 + 1];
                            }
                        }
                    }
                    break;
                case cgltf_attribute_type_joints:
                    if (attr.index < 2) {
                        std::vector<DirectX::XMFLOAT4>& joints = jointSets[attr.index];
                        joints.resize(count);
                        for (size_t i = 0; i < count; ++i) {
                            auto& b = joints[i];
                            b = { 0,0,0,0 };
                            for (size_t j = 0; j < comps && j < 4; ++j)
                                (&b.x)[j] = buf[i*comps + j];
                        }
                    }
                    break;
                case cgltf_attribute_type_weights:
                    if (attr.index < 2) {
                        std::vector<DirectX::XMFLOAT4>& weights = weightSets[attr.index];
                        weights.resize(count);
                        for (size_t i = 0; i < count; ++i) {
                            auto& w = weights[i];
                            w = { 0,0,0,0 };
                            for (size_t j = 0; j < comps && j < 4; ++j)
                                (&w.x)[j] = buf[i*comps + j];
                        }
                    }
                    break;
                default: break;
                }
            }

            if (!jointSets[0].empty() || !jointSets[1].empty() || !weightSets[0].empty() || !weightSets[1].empty()) {
                size_t skinVertexCount = mesh.positions.size();
                if (skinVertexCount == 0) {
                    skinVertexCount = (std::max)(jointSets[0].size(), weightSets[0].size());
                    skinVertexCount = (std::max)(skinVertexCount, jointSets[1].size());
                    skinVertexCount = (std::max)(skinVertexCount, weightSets[1].size());
                }
                CgltfSkinInfluenceCompactStats compactStats = {};
                CompactGltfSkinInfluences(
                    jointSets[0],
                    weightSets[0],
                    jointSets[1],
                    weightSets[1],
                    skinVertexCount,
                    mesh.boneIndices,
                    mesh.boneWeights,
                    &compactStats);
                if (!jointSets[1].empty() || !weightSets[1].empty()) {
                    const float droppedAvg = compactStats.droppedWeightVertices > 0
                        ? compactStats.droppedWeightSum / static_cast<float>(compactStats.droppedWeightVertices)
                        : 0.0f;
                    printf("[Cgltf] Skin weights: mesh='%s' primitive=%d vertices=%zu sourceSets=%d compactedTop4=1 normalized=1 weighted=%d zero=%d droppedVerts=%d droppedAvg=%.4f droppedMax=%.4f\n",
                        mesh.name.c_str(),
                        mesh.primitiveIndex,
                        skinVertexCount,
                        2,
                        compactStats.weightedVertices,
                        compactStats.zeroWeightVertices,
                        compactStats.droppedWeightVertices,
                        droppedAvg,
                        compactStats.droppedWeightMax);
                    if (compactStats.droppedWeightMax > 0.20f) {
                        printf("[Cgltf] Warning: mesh='%s' primitive=%d loses up to %.3f skin weight when compacting 8 influences to 4. If cloth/accessories still deform poorly, upgrade the runtime vertex format to 8 influences.\n",
                            mesh.name.c_str(),
                            mesh.primitiveIndex,
                            compactStats.droppedWeightMax);
                    }
                }
            }

            static bool sLoggedMorphTargetsSkipped = false;
            if (prim.targets && prim.targets_count > 0 && !mesh.positions.empty() &&
                (loadMorphTargets || CgltfLoadMorphTargetsEnabled())) {
                mesh.morphTargets.reserve(prim.targets_count);
                for (size_t ti = 0; ti < prim.targets_count; ++ti) {
                    const cgltf_morph_target& srcTarget = prim.targets[ti];
                    CgltfMorphTargetData target;
                    for (size_t ai = 0; ai < srcTarget.attributes_count; ++ai) {
                        const cgltf_attribute& attr = srcTarget.attributes[ai];
                        if (!attr.data || attr.data->count == 0) {
                            continue;
                        }
                        const size_t count = attr.data->count;
                        const size_t comps = cgltf_num_components(attr.data->type);
                        if (comps < 3) {
                            continue;
                        }
                        std::vector<float> buf(count * comps, 0.0f);
                        cgltf_accessor_unpack_floats(attr.data, buf.data(), buf.size());
                        const size_t copyCount = (std::min)(count, mesh.positions.size());
                        if (attr.type == cgltf_attribute_type_position) {
                            target.positionDeltas.resize(mesh.positions.size(), { 0.0f, 0.0f, 0.0f, 0.0f });
                            for (size_t i = 0; i < copyCount; ++i) {
                                target.positionDeltas[i] = { buf[i * comps], buf[i * comps + 1], buf[i * comps + 2], 0.0f };
                            }
                        }
                        else if (attr.type == cgltf_attribute_type_normal) {
                            target.normalDeltas.resize(mesh.positions.size(), { 0.0f, 0.0f, 0.0f, 0.0f });
                            for (size_t i = 0; i < copyCount; ++i) {
                                target.normalDeltas[i] = { buf[i * comps], buf[i * comps + 1], buf[i * comps + 2], 0.0f };
                            }
                        }
                    }
                    mesh.morphTargets.push_back(std::move(target));
                }
                mesh.defaultMorphWeights.resize(mesh.morphTargets.size(), 0.0f);
                if (srcMesh.weights && srcMesh.weights_count > 0) {
                    const size_t weightCount = (std::min)(static_cast<size_t>(srcMesh.weights_count), mesh.defaultMorphWeights.size());
                    for (size_t wi = 0; wi < weightCount; ++wi) {
                        mesh.defaultMorphWeights[wi] = srcMesh.weights[wi];
                    }
                }
            }
            else if (prim.targets && prim.targets_count > 0 && !mesh.positions.empty() && !sLoggedMorphTargetsSkipped) {
                printf("[Cgltf] Morph target payload skipped by DX12_GLTF_LOAD_MORPH_TARGETS=0. This avoids unpacking large unused face/cloth deltas during startup; set it to 1 when testing real morph animation.\n");
                sLoggedMorphTargetsSkipped = true;
            }

            // The renderer consumes a triangle list with an index buffer. A
            // legal non-indexed glTF uses its vertex order as that same list.
            const size_t vertexCount = mesh.positions.size();
            const size_t indexCount = prim.indices ? prim.indices->count : vertexCount;
            const auto indexLimit = static_cast<size_t>((std::numeric_limits<int>::max)()) / sizeof(unsigned int);
            if (prim.type != cgltf_primitive_type_triangles || vertexCount == 0 ||
                indexCount == 0 || indexCount > indexLimit || indexCount % 3 != 0) {
                error = "unsupported or invalid triangle list in " + mesh.name + ":" + std::to_string(pi);
                cgltf_free(data);
                return false;
            }
            mesh.indices.resize(indexCount);
            for (size_t i = 0; i < indexCount; ++i) {
                const size_t index = prim.indices ? cgltf_accessor_read_index(prim.indices, i) : i;
                if (index >= vertexCount) {
                    error = "glTF triangle index out of bounds in " + mesh.name + ":" + std::to_string(pi);
                    cgltf_free(data);
                    return false;
                }
                mesh.indices[i] = static_cast<unsigned int>(index);
            }

            // Fill missing data
            if (mesh.texcoords.empty()) mesh.texcoords.resize(mesh.positions.size(), {0,0,0,0});
            if (mesh.normals.empty())    mesh.normals.resize(mesh.positions.size(), {0,1,0,0});
            if (mesh.tangents.empty()) {
                if (GenerateTangentsFromGeometry(mesh)) {
                    if (kCgltfVerboseLoadLog) {
                        printf("[Cgltf] Generated tangents for mesh='%s' primitive=%d vertices=%zu indices=%zu\n",
                            mesh.name.c_str(),
                            mesh.primitiveIndex,
                            mesh.positions.size(),
                            mesh.indices.size());
                    }
                }
                else {
                    mesh.tangents.resize(mesh.positions.size(), {1,0,0,1});
                    printf("[Cgltf] Warning: using fallback tangents for mesh='%s' primitive=%d vertices=%zu\n",
                        mesh.name.c_str(),
                        mesh.primitiveIndex,
                        mesh.positions.size());
                }
            }
            if (mesh.boneIndices.empty()) mesh.boneIndices.resize(mesh.positions.size(), {0,0,0,0});
            if (mesh.boneWeights.empty()) mesh.boneWeights.resize(mesh.positions.size(), {0,0,0,0});

            meshes.push_back(std::move(mesh));
        }
    }
    if (kCgltfVerboseLoadLog) {
        for (size_t mi = 0; mi < meshes.size(); ++mi) {
            const CgltfMeshData& mesh = meshes[mi];
            printf("[Cgltf] Mesh[%zu] name='%s' material=%d vertices=%zu indices=%zu\n",
                mi,
                mesh.name.c_str(),
                mesh.materialIndex,
                mesh.positions.size(),
                mesh.indices.size());
        }
    }
    for (int ni = 0; ni < static_cast<int>(nodes.size()); ++ni) {
        const CgltfNodeData& node = nodes[ni];
        if (node.meshIndex < 0 || node.meshIndex >= static_cast<int>(firstPrimitiveBySourceMesh.size())) {
            continue;
        }
        CgltfMeshInstanceData instance;
        instance.nodeIndex = ni;
        instance.sourceMeshIndex = node.meshIndex;
        instance.firstPrimitiveIndex = firstPrimitiveBySourceMesh[node.meshIndex];
        instance.primitiveCount = primitiveCountBySourceMesh[node.meshIndex];
        instance.skinIndex = node.skinIndex;
        instance.worldMatrix = node.worldMatrix;
        meshInstances.push_back(instance);
    }
    if (kCgltfVerboseLoadLog) {
        printf("[Cgltf] Built %zu mesh instances from node hierarchy\n", meshInstances.size());
        for (size_t ii = 0; ii < meshInstances.size() && ii < 8; ++ii) {
            const CgltfMeshInstanceData& instance = meshInstances[ii];
            const char* nodeName = instance.nodeIndex >= 0 && instance.nodeIndex < static_cast<int>(nodes.size())
                ? nodes[instance.nodeIndex].name.c_str()
                : "";
            printf("[Cgltf] MeshInstance[%zu] node=%d '%s' sourceMesh=%d firstPrimitive=%d primitiveCount=%d skin=%d\n",
                ii,
                instance.nodeIndex,
                nodeName,
                instance.sourceMeshIndex,
                instance.firstPrimitiveIndex,
                instance.primitiveCount,
                instance.skinIndex);
            const DirectX::XMFLOAT3 scale = MatrixRowScale(instance.worldMatrix);
            printf("[Cgltf]   MeshInstanceWorld[%zu] translation=(%.6f, %.6f, %.6f) rowScale=(%.6f, %.6f, %.6f)\n",
                ii,
                instance.worldMatrix._41,
                instance.worldMatrix._42,
                instance.worldMatrix._43,
                scale.x,
                scale.y,
                scale.z);
        }
    }
    for (size_t si = 0; si < skins.size(); ++si) {
        const CgltfSkinData& skin = skins[si];
        std::vector<unsigned char> weightedJoints(skin.jointNodeIndices.size(), 0);
        for (const CgltfMeshInstanceData& instance : meshInstances) {
            if (instance.skinIndex != static_cast<int>(si)) {
                continue;
            }
            for (int primitiveOffset = 0; primitiveOffset < instance.primitiveCount; ++primitiveOffset) {
                const int meshIndex = instance.firstPrimitiveIndex + primitiveOffset;
                if (meshIndex >= 0 && meshIndex < static_cast<int>(meshes.size())) {
                    MarkWeightedJointsForMesh(meshes[meshIndex], weightedJoints);
                }
            }
        }
        int weightedCount = 0;
        for (unsigned char weighted : weightedJoints) {
            if (weighted) {
                ++weightedCount;
            }
        }
        skins[si].weightedJoints = weightedJoints;
        skins[si].weightedJointCount = weightedCount;
        if (kCgltfVerboseLoadLog) {
            printf("[Cgltf] SkinUsage[%zu] weightedJoints=%d/%zu\n",
                si,
                weightedCount,
                skin.jointNodeIndices.size());
        }
        int printedRoots = 0;
        for (size_t ji = 0; ji < skin.jointNodeIndices.size() && printedRoots < 4; ++ji) {
            const int jointNodeIndex = skin.jointNodeIndices[ji];
            if (jointNodeIndex < 0 || jointNodeIndex >= static_cast<int>(nodes.size())) {
                continue;
            }
            const int parentJointIndex = FindJointIndexByNode(skin, nodes[jointNodeIndex].parentIndex);
            if (parentJointIndex >= 0) {
                continue;
            }
            const DirectX::XMFLOAT3 localScale = MatrixRowScale(nodes[jointNodeIndex].localMatrix);
            const DirectX::XMFLOAT3 worldScale = MatrixRowScale(nodes[jointNodeIndex].worldMatrix);
            if (kCgltfVerboseLoadLog) {
                printf("[Cgltf]   SkinRootJoint[%zu] joint=%zu node=%d '%s' weighted=%d parentNode=%d localScale=(%.6f, %.6f, %.6f) worldScale=(%.6f, %.6f, %.6f)\n",
                    si,
                    ji,
                    jointNodeIndex,
                    nodes[jointNodeIndex].name.c_str(),
                    weightedJoints[ji] ? 1 : 0,
                    nodes[jointNodeIndex].parentIndex,
                    localScale.x,
                    localScale.y,
                    localScale.z,
                    worldScale.x,
                    worldScale.y,
                    worldScale.z);
            }
            ++printedRoots;
        }
    }
    for (const CgltfMeshInstanceData& instance : meshInstances) {
        if (instance.skinIndex < 0 || instance.skinIndex >= static_cast<int>(skins.size())) {
            continue;
        }
        CgltfSkinData& skin = skins[instance.skinIndex];
        const DirectX::XMFLOAT4X4 meshBindInverse = InverseMatrix(instance.worldMatrix);
        if (!skin.hasMeshBindTransformInverse) {
            skin.meshBindTransformInverse = meshBindInverse;
            skin.hasMeshBindTransformInverse = true;
        }
        else {
            const float diff = MaxAbsDiff(skin.meshBindTransformInverse, meshBindInverse);
            if (diff > 0.001f) {
                printf("[Cgltf] Warning: skin[%d] is used by multiple mesh nodes with different bind transforms; keeping first meshBindInverse diff=%.6f\n",
                    instance.skinIndex,
                    diff);
            }
        }
    }
    for (size_t si = 0; si < skins.size(); ++si) {
        CgltfSkinData& skin = skins[si];
        skin.maxBindPoseIdentityError = 0.0f;
        skin.maxWeightedBindPoseIdentityError = 0.0f;
        skin.runtimeInverseBindMaxIdentityError = 0.0f;
        skin.bindPoseScoreVertexCount = 0;
        skin.bindPoseScoreRadius = 0.0f;
        skin.selectedBindPoseAverageError = 0.0f;
        skin.selectedBindPoseMaxError = 0.0f;
        skin.sourceWorldBindPoseAverageError = 0.0f;
        skin.sourceWorldBindPoseMaxError = 0.0f;
        skin.sourceMeshLocalBindPoseAverageError = 0.0f;
        skin.sourceMeshLocalBindPoseMaxError = 0.0f;
        skin.recomputedBindPoseAverageError = 0.0f;
        skin.recomputedBindPoseMaxError = 0.0f;
        skin.maxBindPoseErrorJointIndex = -1;
        skin.maxWeightedBindPoseErrorJointIndex = -1;
        skin.bindPosePaletteValid = false;
        skin.usesRecomputedRuntimeInverseBind = false;
        skin.paletteMode = CgltfSkinPaletteMode::SourceWorld;
        std::vector<DirectX::XMFLOAT4X4> sourceWorldPalette(skin.jointNodeIndices.size(), IdentityMatrix());
        std::vector<DirectX::XMFLOAT4X4> sourceMeshLocalPalette(skin.jointNodeIndices.size(), IdentityMatrix());
        std::vector<DirectX::XMFLOAT4X4> recomputedPalette(skin.jointNodeIndices.size(), IdentityMatrix());
        std::vector<DirectX::XMFLOAT4X4> recomputedInverseBindMatrices;
        recomputedInverseBindMatrices.reserve(skin.jointNodeIndices.size());
        skin.bindPosePalette.assign(skin.jointNodeIndices.size(), IdentityMatrix());
        if (skin.weightedJoints.size() != skin.jointNodeIndices.size()) {
            skin.weightedJoints.assign(skin.jointNodeIndices.size(), 1);
            skin.weightedJointCount = static_cast<int>(skin.weightedJoints.size());
        }
        float maxWithMeshInverseError = 0.0f;
        float maxJointFirstError = 0.0f;
        const DirectX::XMMATRIX meshBindInverseMatrix = skin.hasMeshBindTransformInverse
            ? DirectX::XMLoadFloat4x4(&skin.meshBindTransformInverse)
            : DirectX::XMMatrixIdentity();
        for (size_t ji = 0; ji < skin.jointNodeIndices.size(); ++ji) {
            const DirectX::XMFLOAT4X4& jointWorld = skin.jointBindWorldMatrices[ji];
            DirectX::XMFLOAT4X4 inverseBind = IdentityMatrix();
            if (ji < skin.inverseBindMatrices.size()) {
                inverseBind = skin.inverseBindMatrices[ji];
            }
            else {
                inverseBind = InverseMatrix(jointWorld);
            }

            const DirectX::XMMATRIX invBindMatrix = DirectX::XMLoadFloat4x4(&inverseBind);
            const DirectX::XMMATRIX jointWorldMatrix = DirectX::XMLoadFloat4x4(&jointWorld);
            DirectX::XMFLOAT4X4 bindPosePalette;
            DirectX::XMStoreFloat4x4(&bindPosePalette, invBindMatrix * jointWorldMatrix);
            sourceWorldPalette[ji] = bindPosePalette;
            const float identityError = MaxAbsDiffFromIdentity(bindPosePalette);
            if (identityError > skin.maxBindPoseIdentityError) {
                skin.maxBindPoseIdentityError = identityError;
                skin.maxBindPoseErrorJointIndex = static_cast<int>(ji);
            }
            if (skin.weightedJoints[ji] && identityError > skin.maxWeightedBindPoseIdentityError) {
                skin.maxWeightedBindPoseIdentityError = identityError;
                skin.maxWeightedBindPoseErrorJointIndex = static_cast<int>(ji);
            }

            DirectX::XMFLOAT4X4 withMeshInversePalette;
            // Candidate for renderers that apply the skinned mesh node matrix
            // after skinning, so the palette first returns vertices to mesh
            // local space.
            DirectX::XMStoreFloat4x4(&withMeshInversePalette, invBindMatrix * jointWorldMatrix * meshBindInverseMatrix);
            sourceMeshLocalPalette[ji] = withMeshInversePalette;
            const float withMeshInverseError = MaxAbsDiffFromIdentity(withMeshInversePalette);
            if (withMeshInverseError > maxWithMeshInverseError) {
                maxWithMeshInverseError = withMeshInverseError;
            }

            DirectX::XMFLOAT4X4 jointFirstPalette;
            DirectX::XMStoreFloat4x4(&jointFirstPalette, jointWorldMatrix * invBindMatrix);
            const float jointFirstError = MaxAbsDiffFromIdentity(jointFirstPalette);
            if (jointFirstError > maxJointFirstError) {
                maxJointFirstError = jointFirstError;
            }

            const DirectX::XMFLOAT4X4 recomputedInverseBind = InverseMatrix(jointWorld);
            recomputedInverseBindMatrices.push_back(recomputedInverseBind);
            const DirectX::XMMATRIX recomputedInv = DirectX::XMLoadFloat4x4(&recomputedInverseBind);
            DirectX::XMFLOAT4X4 recomputedBindPalette;
            DirectX::XMStoreFloat4x4(&recomputedBindPalette, recomputedInv * jointWorldMatrix);
            recomputedPalette[ji] = recomputedBindPalette;
        }

        const SkinBindPoseCandidateScore sourceWorldScore =
            ScoreSkinBindPoseCandidate(meshes, meshInstances, static_cast<int>(si), sourceWorldPalette, SkinBindPoseScoreTarget::MeshWorld);
        const SkinBindPoseCandidateScore sourceMeshLocalScore =
            ScoreSkinBindPoseCandidate(meshes, meshInstances, static_cast<int>(si), sourceMeshLocalPalette, SkinBindPoseScoreTarget::MeshLocal);
        const SkinBindPoseCandidateScore recomputedScore =
            ScoreSkinBindPoseCandidate(meshes, meshInstances, static_cast<int>(si), recomputedPalette, SkinBindPoseScoreTarget::MeshLocal);

        const bool sourceWorldAcceptable = IsSourceSkinCandidateAcceptable(sourceWorldScore);
        const bool sourceMeshLocalAcceptable = IsSourceSkinCandidateAcceptable(sourceMeshLocalScore);
        if (sourceWorldAcceptable || sourceMeshLocalAcceptable) {
            const float sourceWorldRelativeAverage = NormalizedSkinCandidateAverageError(sourceWorldScore);
            const float sourceMeshLocalRelativeAverage = NormalizedSkinCandidateAverageError(sourceMeshLocalScore);
            const float sourceWorldRelativeMax = NormalizedSkinCandidateMaxError(sourceWorldScore);
            const float sourceMeshLocalRelativeMax = NormalizedSkinCandidateMaxError(sourceMeshLocalScore);
            const bool sourceMeshLocalPreferred =
                sourceMeshLocalAcceptable &&
                (!sourceWorldAcceptable ||
                    sourceMeshLocalRelativeAverage < sourceWorldRelativeAverage * 0.98f ||
                    (std::fabs(sourceMeshLocalRelativeAverage - sourceWorldRelativeAverage) <= 0.0001f &&
                        sourceMeshLocalRelativeMax <= sourceWorldRelativeMax));
            if (sourceMeshLocalAcceptable &&
                sourceMeshLocalPreferred) {
                skin.paletteMode = CgltfSkinPaletteMode::SourceMeshLocal;
                skin.bindPosePalette = sourceMeshLocalPalette;
                skin.selectedBindPoseAverageError = sourceMeshLocalScore.averageError;
                skin.selectedBindPoseMaxError = sourceMeshLocalScore.maxError;
            }
            else {
                skin.paletteMode = CgltfSkinPaletteMode::SourceWorld;
                skin.bindPosePalette = sourceWorldPalette;
                skin.selectedBindPoseAverageError = sourceWorldScore.averageError;
                skin.selectedBindPoseMaxError = sourceWorldScore.maxError;
            }
            skin.runtimeInverseBindMatrices = skin.inverseBindMatrices;
        }
        else {
            skin.paletteMode = CgltfSkinPaletteMode::RecomputedFallback;
            skin.bindPosePalette = recomputedPalette;
            skin.runtimeInverseBindMatrices = std::move(recomputedInverseBindMatrices);
            skin.usesRecomputedRuntimeInverseBind = true;
            skin.selectedBindPoseAverageError = recomputedScore.averageError;
            skin.selectedBindPoseMaxError = recomputedScore.maxError;
        }
        skin.bindPosePaletteValid =
            !skin.bindPosePalette.empty() &&
            std::isfinite(skin.selectedBindPoseAverageError) &&
            std::isfinite(skin.selectedBindPoseMaxError);
        skin.runtimeInverseBindMaxIdentityError = skin.selectedBindPoseMaxError;
        skin.bindPoseScoreVertexCount = (std::max)(sourceWorldScore.vertexCount, sourceMeshLocalScore.vertexCount);
        skin.bindPoseScoreRadius = (std::max)(sourceWorldScore.radius, sourceMeshLocalScore.radius);
        skin.sourceWorldBindPoseAverageError = sourceWorldScore.averageError;
        skin.sourceWorldBindPoseMaxError = sourceWorldScore.maxError;
        skin.sourceMeshLocalBindPoseAverageError = sourceMeshLocalScore.averageError;
        skin.sourceMeshLocalBindPoseMaxError = sourceMeshLocalScore.maxError;
        skin.recomputedBindPoseAverageError = recomputedScore.averageError;
        skin.recomputedBindPoseMaxError = recomputedScore.maxError;

        const char* maxJointName = skin.maxBindPoseErrorJointIndex >= 0 &&
            skin.maxBindPoseErrorJointIndex < static_cast<int>(skin.jointNodeIndices.size())
            ? SafeNodeName(nodes, skin.jointNodeIndices[skin.maxBindPoseErrorJointIndex])
            : "";
        const char* maxWeightedJointName = skin.maxWeightedBindPoseErrorJointIndex >= 0 &&
            skin.maxWeightedBindPoseErrorJointIndex < static_cast<int>(skin.jointNodeIndices.size())
            ? SafeNodeName(nodes, skin.jointNodeIndices[skin.maxWeightedBindPoseErrorJointIndex])
            : "";
        const DirectX::XMFLOAT4X4 meshBindWorld = skin.hasMeshBindTransformInverse
            ? InverseMatrix(skin.meshBindTransformInverse)
            : IdentityMatrix();
        const DirectX::XMFLOAT3 meshBindScale = MatrixRowScale(meshBindWorld);
        const auto printableAverage = [](const SkinBindPoseCandidateScore& score) {
            return score.finite ? score.averageError : -1.0f;
        };
        const auto printableMax = [](const SkinBindPoseCandidateScore& score) {
            return score.finite ? score.maxError : -1.0f;
        };
        printf("[Cgltf] SkinSpace candidates: skin=%zu vertices=%d sourceWorld(world) avg/max/r=%.6f/%.6f/%.3f sourceMeshLocal(local) avg/max/r=%.6f/%.6f/%.3f recomputed(local) avg/max/r=%.6f/%.6f/%.3f selected=%s meshBindScale=(%.3f,%.3f,%.3f)\n",
            si,
            skin.bindPoseScoreVertexCount,
            printableAverage(sourceWorldScore),
            printableMax(sourceWorldScore),
            sourceWorldScore.radius,
            printableAverage(sourceMeshLocalScore),
            printableMax(sourceMeshLocalScore),
            sourceMeshLocalScore.radius,
            printableAverage(recomputedScore),
            printableMax(recomputedScore),
            recomputedScore.radius,
            CgltfSkinPaletteModeName(skin.paletteMode),
            meshBindScale.x,
            meshBindScale.y,
            meshBindScale.z);
        fflush(stdout);
        if (kCgltfVerboseLoadLog) {
            printf("[Cgltf] SkinPalette[%zu] joints=%zu weighted=%d meshBindInverse=%d bindPoseMaxIdentityError=%.6f maxJoint=%d '%s' weightedMaxError=%.6f weightedMaxJoint=%d '%s' withMeshInverseError=%.6f jointFirstNoMeshError=%.6f selected=%s runtimeInverseBind=%s runtimeBindError=%.6f\n",
                si,
                skin.jointNodeIndices.size(),
                skin.weightedJointCount,
                skin.hasMeshBindTransformInverse ? 1 : 0,
                skin.maxBindPoseIdentityError,
                skin.maxBindPoseErrorJointIndex,
                maxJointName,
                skin.maxWeightedBindPoseIdentityError,
                skin.maxWeightedBindPoseErrorJointIndex,
                maxWeightedJointName,
                maxWithMeshInverseError,
                maxJointFirstError,
                CgltfSkinPaletteModeName(skin.paletteMode),
                skin.usesRecomputedRuntimeInverseBind ? "recomputedFromJointWorld" : "sourceInverseBind",
                skin.runtimeInverseBindMaxIdentityError);
        }
    }
    BuildRuntimeSkeletonAndClipBridge(nodes, skins, animations, runtimeSkeletons, runtimeAnimationClips);
    ValidateRuntimeAnimationSampling(runtimeSkeletons, runtimeAnimationClips);
    PrintRuntimeSkinMotionDiagnostics(meshes, meshInstances, skins, runtimeSkeletons, runtimeAnimationClips);
    cgltf_free(data);
    if (!meshes.empty()) {
        return true;
    }
    if (allowAnimationOnly && !animations.empty()) {
        printf("[Cgltf] Animation-only GLB accepted: animations=%zu nodes=%zu skins=%zu file=%ls\n",
            animations.size(),
            nodes.size(),
            skins.size(),
            path ? path : L"");
        return true;
    }
    error = allowAnimationOnly
        ? "cgltf file has no meshes or animations"
        : "cgltf file has no renderable meshes";
    return false;
}

bool CgltfModelData::LoadGLTF(const wchar_t* path) {
    return LoadGLB(path); // same parser for both .gltf and .glb
}
