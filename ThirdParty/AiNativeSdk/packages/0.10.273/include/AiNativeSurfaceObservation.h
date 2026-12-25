#pragma once
#include <DirectXMath.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>

// Read-only CPU geometry, not visibility/pixel/GPU evidence or mutation
// permission. Adapters supply REAL loaded geometry bounds and the authoritative
// final visual matrix; this kernel never derives Euler/SRT, pivots or units.
namespace AiNativeSurfaceObservation {
inline constexpr std::size_t MatrixScalarCount = 16;
inline constexpr std::size_t CornerCount = 8;
inline constexpr const char* BoundsSource = "conservative_transformed_loaded_local_aabb";
inline constexpr bool PixelVerified = false;
using RowMatrix = std::array<float, MatrixScalarCount>;
struct Bounds { DirectX::XMFLOAT3 minimum = {}, maximum = {}; };
enum class Error {
    None, InvalidLocalBounds, InvalidMatrixScalarCount, NonFiniteMatrix,
    NonAffineMatrix, NonFiniteWorldBounds
};
inline const char* ErrorCode(Error value) noexcept {
    switch (value) {
    case Error::None: return "none";
    case Error::InvalidLocalBounds: return "invalid_loaded_local_bounds";
    case Error::InvalidMatrixScalarCount: return "matrix_16_scalars_required";
    case Error::NonFiniteMatrix: return "nonfinite_visual_matrix";
    case Error::NonAffineMatrix: return "affine_row_matrix_required";
    case Error::NonFiniteWorldBounds: return "world_bounds_numerical_overflow";
    }
    return "unknown";
}
namespace Detail {
inline bool Finite(const DirectX::XMFLOAT3& value) noexcept {
    return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}
}

// Matrix scalars are native DirectX row-major storage (_11.._44), multiplied
// as [x y z 1] * M. Translation occupies scalars 12..14. The last COLUMN must
// be exactly [0 0 0 1]; perspective matrices are rejected, not normalized.
// Bounds planes/points and arbitrary affine shear/reflection are permitted.
// Only worldOut is an output argument, and it remains bit-for-bit untouched
// on every error (including aliasing it with loadedLocalBounds).
inline Error TransformLoadedLocalBounds(const Bounds& loadedLocalBounds,
    const float* rowMatrix16, std::size_t scalarCount, Bounds& worldOut) noexcept {
    if (!Detail::Finite(loadedLocalBounds.minimum) || !Detail::Finite(loadedLocalBounds.maximum) ||
        loadedLocalBounds.minimum.x > loadedLocalBounds.maximum.x ||
        loadedLocalBounds.minimum.y > loadedLocalBounds.maximum.y ||
        loadedLocalBounds.minimum.z > loadedLocalBounds.maximum.z)
        return Error::InvalidLocalBounds;
    if (!rowMatrix16 || scalarCount != MatrixScalarCount) return Error::InvalidMatrixScalarCount;
    for (std::size_t index = 0; index < MatrixScalarCount; ++index)
        if (!std::isfinite(rowMatrix16[index])) return Error::NonFiniteMatrix;
    if (rowMatrix16[3] != 0 || rowMatrix16[7] != 0 || rowMatrix16[11] != 0 || rowMatrix16[15] != 1)
        return Error::NonAffineMatrix;
    const DirectX::XMFLOAT4X4 storedMatrix(rowMatrix16);
    const DirectX::XMMATRIX matrix = DirectX::XMLoadFloat4x4(&storedMatrix);
    const float largest = (std::numeric_limits<float>::max)();
    Bounds proposed{{largest,largest,largest},{-largest,-largest,-largest}};
    for (std::size_t corner = 0; corner < CornerCount; ++corner) {
        const DirectX::XMVECTOR local = DirectX::XMVectorSet(
            corner & 1 ? loadedLocalBounds.maximum.x : loadedLocalBounds.minimum.x,
            corner & 2 ? loadedLocalBounds.maximum.y : loadedLocalBounds.minimum.y,
            corner & 4 ? loadedLocalBounds.maximum.z : loadedLocalBounds.minimum.z, 1);
        DirectX::XMFLOAT3 transformed;
        DirectX::XMStoreFloat3(&transformed, DirectX::XMVector3TransformCoord(local, matrix));
        if (!Detail::Finite(transformed)) return Error::NonFiniteWorldBounds;
        proposed.minimum.x = (std::min)(proposed.minimum.x, transformed.x);
        proposed.minimum.y = (std::min)(proposed.minimum.y, transformed.y);
        proposed.minimum.z = (std::min)(proposed.minimum.z, transformed.z);
        proposed.maximum.x = (std::max)(proposed.maximum.x, transformed.x);
        proposed.maximum.y = (std::max)(proposed.maximum.y, transformed.y);
        proposed.maximum.z = (std::max)(proposed.maximum.z, transformed.z);
    }
    worldOut = proposed;
    return Error::None;
}
inline Error TransformLoadedLocalBounds(const Bounds& loadedLocalBounds,
    const RowMatrix& rowMatrix16, Bounds& worldOut) noexcept {
    return TransformLoadedLocalBounds(loadedLocalBounds,rowMatrix16.data(),rowMatrix16.size(),worldOut);
}
} // namespace AiNativeSurfaceObservation
