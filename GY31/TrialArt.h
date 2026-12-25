#pragma once
#include "../PrimitiveRenderer.h"

namespace isekai::trial {
struct ArmorySlot {
    unsigned actor,role;
    bool second;
    DirectX::XMFLOAT3 feet;
    float coverage=1;
};
void dress(std::vector<PrimitiveDirectInstanceDesc>& parts,const std::vector<ArmorySlot>& roster,
    const DirectX::XMFLOAT3& eye,const DirectX::XMFLOAT3& anchor,const DirectX::XMFLOAT3& player);
}
