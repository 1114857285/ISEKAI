#pragma once

#include <DirectXMath.h>

struct ID3D12GraphicsCommandList;
class PrimitiveRenderer;
struct ShadowRenderContext;
struct RenderFrameContext;

namespace CrownCity {
// The 1,000 rooftop archers keep their row throughout a battle. Foot and
// airborne velocity are in world metres and metres/second. Facing is XZ.
struct SoldierView {
    DirectX::XMFLOAT3 foot{};
    DirectX::XMFLOAT2 facing{};
    // Grounded deaths play from zero to 2.85 s. Negative deadTime or a
    // cleared row hides both the body and its shadows. Flight wins over both.
    float hp{},maxHp{},deadTime{},actionTime{},actionDuration{},hitFlash{};
    DirectX::XMFLOAT3 airVelocity{};
    // Elapsed flight time. On touchdown use .55 s remaining for survivors
    // or start deadTime at zero for casualties.
    float airTime{},landingTime{};
    bool airborne{};
    // On foot: metres/second along `facing`, and how far the step is (0..1).
    float speed{},gait{};
    // AI_NAV_TOWN_WORK, townsfolk only: which of TownWork they do, and how far it is (0..1).
    unsigned work{};
    float workTime{};
};

// How the townsfolk walk and run: metres of one cycle, and metres/second.
struct TownsfolkGait { float walk{},walkSpeed{},run{},runSpeed{}; };
TownsfolkGait MeasureTownsfolkGait();
enum TownWork : unsigned { NoWork=0, Hoeing=1, Watering, Pulling, Chopping, Digging, Hammering, Carrying, Kneeling, Joyful, Cross, Nodding, Refusing=14, Holding, Drinking, Wheeling, Dancing, TownWorks };
float TownWorkSeconds(unsigned work);   // one round of it

// One current pose selection per DIRECT recording, before the first shadow.
bool PrepareArmy(ID3D12GraphicsCommandList*,PrimitiveRenderer&,const SoldierView* rows,
    unsigned count,DirectX::XMFLOAT3 eye,float clock,bool townsfolk=false);   // townsfolk: plain clothes, no bow
bool ShadowArmy(const ShadowRenderContext&,PrimitiveRenderer&,unsigned cascade);
bool DrawArmy(const RenderFrameContext&,PrimitiveRenderer&);
void EndArmy();
}
