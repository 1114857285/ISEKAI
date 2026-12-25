#pragma once

namespace CubeMesh::Attachment {
// Fit the existing shaft and collar to the cross at the gameplay socket; do
// not move the socket to make the rendering meet it. Units are grip-local m.
struct StaffInterval {
    float bottom, top;
    constexpr float Center() const { return (bottom + top) * .5f; }
    constexpr float Length() const { return top - bottom; }
};
struct MedicalStaffBind {
    StaffInterval shaft, collar, stem;
};
constexpr MedicalStaffBind FitMedicalStaff(float scale, float socketY) {
    const float stemBottom = socketY - .26f * scale;
    return {{-.11f * scale, stemBottom - .10f * scale},
            {stemBottom - .13f * scale, stemBottom + .025f * scale},
            {stemBottom, socketY + .26f * scale}};
}
constexpr bool ConnectedMedicalStaff(float scale) {
    const auto bind = FitMedicalStaff(scale, 1.68f * scale);
    return bind.shaft.Length() > 0 && bind.collar.Length() > 0 &&
           bind.shaft.top > bind.collar.bottom && bind.collar.top > bind.stem.bottom;
}
static_assert(ConnectedMedicalStaff(1.f) && ConnectedMedicalStaff(1.18f));
// Backpack depth 0.16 and cross depth 0.06. Embed the cross in the rear face
// rather than detaching both bars behind the pack.
inline constexpr float MedicalPackZ = -.28f;
inline constexpr float MedicalPackBadgeZ = MedicalPackZ - .08f - .03f + .015f;
static_assert(MedicalPackBadgeZ + .03f > MedicalPackZ - .08f);
}
