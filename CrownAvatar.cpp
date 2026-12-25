#include "CrownAvatar.h"

#include "RenderScene.h"
#include <algorithm>
#include <cmath>

namespace CrownCity {
namespace {
using namespace DirectX;
using Mesh = PrimitiveMeshKind;
using Vec = XMFLOAT3;
using Frame = XMMATRIX;

float Ease(float a, float b, float x) {
    const float t = std::clamp((x - a) / (b - a), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}

float Mix(float a, float b, float t) { return a + (b - a) * t; }

Frame Place(Vec p, Vec r = {}) {
    return XMMatrixRotationRollPitchYaw(r.x, r.y, r.z) * XMMatrixTranslation(p.x, p.y, p.z);
}

// The controller owns all clocks. Sample without history: aiming before and
// after a draw, rendering twice, and restarting a playground must agree.
struct Motion {
    Frame root, torso;
    float clock, pitch, forward, lateral, rise, surge;
    float charge, ready, thrust, recoil, lift, slam, settle;
    float unfold, brace, regalia, weight;

    explicit Motion(const AvatarPose& p) {
        const float tForm=p.awakening;
        const float shell=.01f+.99f*Ease(.125f,.35f,tForm);
        const float size=p.scale*shell;
        root = XMMatrixScaling(size,size,size) *
            XMMatrixTranslation(0,10.f*p.scale*(1-shell),0) * Place(p.foot, {0, p.yaw, 0});
        brace=Ease(.10f,.25f,tForm)*(1-Ease(.25f,.53f,tForm));
        unfold=Ease(.24f,.68f,tForm)*(1-Ease(.72f,1,tForm));
        regalia=Ease(.37f,.74f,tForm);
        weight=Ease(.72f,.812f,tForm)*(1-Ease(.812f,1,tForm));
        clock = p.clock;
        pitch = std::clamp(p.pitch, -XM_PIDIV2, XM_PIDIV2);
        forward = std::clamp(p.forward, -1.f, 1.f);
        lateral = std::clamp(p.lateral, -1.f, 1.f);
        rise = std::clamp(p.rise, -1.f, 1.f);
        surge = Ease(0, 1, p.ram);
        const float t = (1.f - p.pulse) * .78f;
        lift = Ease(0, .16f, t) * (1 - Ease(.16f, .30f, t));
        slam = Ease(.16f, .30f, t) * (1 - Ease(.36f, .78f, t));
        settle = Ease(.36f, .57f, t) * (1 - Ease(.57f, .78f, t));

        const float u = (1.f - p.release) * .48f;
        const float hold = p.release > 0 ? 1.f - Ease(.09f, .48f, u) : 1.f;
        charge = Ease(0, 1, p.charge) * hold;
        ready = Ease(0, .23f, p.charge) * hold;
        thrust = Ease(0, .085f, u) * (1 - Ease(.085f, .31f, u));
        recoil = Ease(.12f, .25f, u) * (1 - Ease(.25f, .48f, u));
        const float bank = -.085f * lateral + .067f * ready - .10f * thrust;
        const float lean = .095f * forward + .31f * surge - .06f * lift
                         + .23f * slam - .06f * pitch + .086f * thrust
                         + .24f*brace - .115f*unfold + .085f*weight;
        const float bob = .14f * std::sin(1.57f * clock) + .30f * lift - .58f * slam
                        + .37f*unfold-.51f*weight;
        torso = XMMatrixTranslation(0, -10, 0)
              * Place({0, 10 + bob, 0}, {lean, .18f * ready - .29f * thrust, bank}) * root;
    }
};

struct Hand {
    Frame palm;
    Vec sphereTip;
    float open;
};

Hand SampleHand(const Motion& m, float side) {
    const float cast = side > 0 ? Mix(m.ready, 1, m.thrust) : 0;
    const float reach = side > 0 ? m.thrust - .10f * m.recoil : 0;
    const float wave = std::sin(1.57f * m.clock - .82f + .51f * side);
    const float up = std::sin(m.pitch);
    const float ahead = std::cos(m.pitch);
    const float push = 2.18f * reach;
    const float swing = .24f * m.forward - .17f * m.lateral * side;
    const float counter = side < 0 ? m.ready * .52f : 0;
    // Clear the flared shoulder as the long fingers swing past vertical.
    const float arc = 3.45f * cast * (1 - cast);
    const float x = side * (3.84f + .50f * cast + arc + .98f * m.lift - .10f * m.surge
                           + 2.75f*m.unfold - 1.51f*m.brace);
    const float y = Mix(8.28f + wave * .23f - .31f * m.rise - counter, 10.28f + .92f * up, cast)
                  + 2.8f * m.lift + .70f * m.settle + up * push + m.surge * .74f
                  + 2.62f*m.unfold + 1.62f*m.brace - 1.18f*m.weight;
    const float guard = 1.36f + swing + counter + 1.37f * m.surge + .31f * std::max(0.f, up);
    const float z = Mix(guard, 3.17f + .92f * std::abs(up), cast)
                  + .69f * arc + 2.97f * m.lift + 1.08f * m.settle + ahead * push;
    // At contact the palm faces -Y. Its inset's apex is at local Z +.555 m.
    // Never hard-code ground Y: the avatar may also be in flight.
    const Vec centre{Mix(x, side * 3.43f, m.slam), Mix(y, .555f, m.slam), Mix(z, 4.66f, m.slam)};
    const float tuck = Mix(2.69f + .085f * wave, 1.65f, m.surge);
    const float angle = Mix(Mix(tuck, -m.pitch, cast), 1.03f, m.lift);
    const float rest = (1 - cast) * (1 - m.slam) * (1 - m.lift);
    const Vec r{Mix(angle, XM_PIDIV2, m.slam)-.67f*m.unfold,
                side*(-.11f*rest+.64f*m.unfold),side*(.044f*rest+.85f*m.unfold)};
    const Frame socket = Place(centre) * m.root;
    Hand hand{};
    hand.palm = Place({}, r) * socket;
    hand.open = std::max(m.unfold,Mix(.38f * cast + .36f * m.charge * cast + .26f * m.thrust, 1, m.slam));
    // The sphere stays on the aim ray through the hand even on a quick tap
    // while the fingers are still unfolding. No camera or projectile state.
    XMStoreFloat3(&hand.sphereTip, XMVector3TransformCoord(
        XMVectorSet(0, 2.4f * up, 2.4f * ahead, 1), socket));
    return hand;
}

struct Finish {
    Vec rgb;
    float rough, metal;
};

// Both commanders share every part and joint. Each draw selects its own
// immutable set of finishes, including the palm and chest insets.
struct Armor {
    Finish glass, basalt, edge, bronze, gold, lava, ember;

    void Gauntlet(RenderScene&, const Hand&, float side) const;
    void Diadem(RenderScene&, const Motion&) const;
    void Carapace(RenderScene&, const Motion&) const;
    void Mantle(RenderScene&, const Motion&) const;
    void Draw(RenderScene&, const AvatarPose&) const;
};

constexpr Armor demon{
    {{.028f, .031f, .063f}, .22f, .24f},
    {{.060f, .065f, .113f}, .38f, .18f},
    {{.107f, .119f, .184f}, .26f, .31f},
    {{.335f, .122f, .029f}, .34f, .68f},
    {{.80f, .423f, .085f}, .24f, .73f},
    {{1.65f, .034f, .012f}, .56f, .04f},
    {{3.9f, .49f, .055f}, .48f, .01f}
};

// Dark amber between the plates keeps the silhouette legible against
// the city's gold roofs. The brightest warm whites belong to the cores.
constexpr Armor deity{
    {{.34f, .117f, .012f}, .36f, .39f},
    {{1.12f, .728f, .072f}, .30f, .49f},
    {{1.36f, 1.03f, .42f}, .25f, .52f},
    {{.82f, .346f, .025f}, .29f, .62f},
    {{1.56f, 1.18f, .38f}, .24f, .49f},
    {{2.20f, 1.59f, .57f}, .42f, .05f},
    {{3.90f, 3.33f, 2.03f}, .45f, .01f}
};
constexpr Mesh cut = Mesh::Octahedron;
constexpr Mesh plate = Mesh::CharacterBevelBox;
constexpr Mesh tip = Mesh::Pyramid;

struct Assembly {
    RenderScene& scene;
    const Frame& parent;
    const char* name;

    void Part(Mesh shape, Finish finish, Vec centre, Vec span, Vec angles = {}) const {
        PrimitiveRenderDesc desc{};
        desc.kind = shape;
        desc.baseColor = {finish.rgb.x, finish.rgb.y, finish.rgb.z, 1};
        desc.roughness = finish.rough;
        desc.metallic = finish.metal;
        XMFLOAT4X4 world;
        XMStoreFloat4x4(&world, XMMatrixScaling(span.x, span.y, span.z) * Place(centre, angles) * parent);
        scene.SubmitPrimitiveMesh(world, desc, name);
    }
};

void Armor::Gauntlet(RenderScene& scene, const Hand& hand, float side) const {
    const Assembly a{scene, hand.palm, side > 0 ? "CrownPalmR" : "CrownPalmL"};
    a.Part(plate, glass, {}, {1.64f, 1.37f, .84f});
    a.Part(cut, ember, {0, 0, .435f}, {.96f, .94f, .24f});
    a.Part(cut, basalt, {0, -.01f, -.48f}, {1.89f, 1.84f, .55f});
    a.Part(cut, gold, {0, -.01f, -.743f}, {.40f, 1.16f, .15f});
    a.Part(plate, lava, {0, -.734f, -.08f}, {1.54f, .13f, .99f});
    a.Part(plate, basalt, {0, -1.16f, -.16f}, {1.94f, .71f, 1.34f});
    a.Part(plate, bronze, {0, -1.53f, -.15f}, {2.03f, .16f, 1.33f});
    a.Part(cut, gold, {0, -1.16f, -.84f}, {1.56f, .26f, .10f});

    // Three articulated talons, each pivoting at its own knuckle. The
    // sentinel's opposing thumb sits on the medial side of either hand.
    const float open = hand.open;
    for (int i = -1; i <= 1; ++i) {
        const float len = i == 0 ? .81f : .68f;
        const Frame knuckle = Place({.54f * i, .64f, .02f},
            {.26f * (1 - open), 0, -i * (.046f + .20f * open)}) * hand.palm;
        const Assembly digit{scene, knuckle, a.name};
        digit.Part(plate, basalt, {0, len * .5f, 0}, {.46f, len, .62f});
        digit.Part(plate, bronze, {0, len, 0}, {.41f, .13f, .56f});
        const Frame joint = Place({0, len + .065f, 0}, {.89f * (1 - open), 0, 0}) * knuckle;
        Assembly{scene, joint, a.name}.Part(tip, edge, {0, .39f, 0}, {.45f, .78f, .57f});
    }
    a.Part(plate, basalt, {-side * .985f, -.02f, .06f}, {.46f, .74f, .58f},
        {0, 0, .33f * side});
    a.Part(tip, bronze, {-side * 1.12f, .594f, .17f}, {.41f, .66f, .51f},
        {.41f * (1 - open), 0, -.05f * side});
}

void Armor::Diadem(RenderScene& scene, const Motion& m) const {
    const float nod = .05f * std::sin(1.57f * m.clock - .31f) - .34f * m.pitch
                    + .42f*m.brace-.24f*m.unfold;
    const Frame head = Place({0, 14.89f, .18f}, {nod, -.105f * m.ready, 0}) * m.torso;
    const Assembly mask{scene, head, "CrownMask"};
    mask.Part(cut, glass, {}, {2.23f, 2.91f, 1.96f});
    mask.Part(cut, bronze, {0, .25f, -.79f}, {1.12f, 2.04f, .53f});
    mask.Part(cut, ember, {0, .06f, -.997f}, {.14f, 1.31f, .21f});
    mask.Part(cut, lava, {0, .09f, .91f}, {.49f, 1.99f, .40f});
    mask.Part(cut, ember, {0, .16f, 1.095f}, {.13f, .98f, .11f});
    for (float s : {-1.f, 1.f}) {
        mask.Part(cut, basalt, {s * .56f, .01f, .64f}, {1.01f, 2.52f, .79f},
            {-.06f, s * .38f, -s * .21f});
        mask.Part(cut, gold, {s * .71f, .40f, .94f}, {1.27f, .22f, .18f},
            {0, .32f * s, .46f * s});
    }

    // A broken solar wheel, not a complete halo. Its inner edge stays
    // open around the mask, with a wider eclipse notch on the viewer's left.
    const float drift = .046f * std::sin(.95f * m.clock) + .072f * m.charge - .052f * m.thrust;
    if(m.regalia<.01f)return;
    const Frame crown = XMMatrixScaling(m.regalia,m.regalia,m.regalia) *
        Place({0, 15.24f, -.81f}, {-.08f, 0, drift+.91f*(1-m.regalia)}) * m.torso;
    const Assembly ring{scene, crown, "CrownArc"};
    for (int i = -7; i <= 7; ++i) {
        if (i == -4 || i == 6) continue;
        const float a = .31416f * i;
        const float phase = m.clock * 1.4f - .50f * i;
        const float radius = 1.91f + .033f * std::sin(phase) + .10f * m.charge;
        const float z = .067f * std::cos(phase);
        const float x = std::sin(a), y = std::cos(a);
        ring.Part(plate, i % 3 == 0 ? bronze : gold, {x * radius, y * radius, z},
            {.505f, .272f, .305f}, {0, 0, -a});
        if (i % 2 == 0) {
            const float length = i == 0 ? .73f : .54f;
            const float offset = radius + .155f + .5f * length;
            ring.Part(tip, gold, {x * offset, y * offset, z}, {.355f, length, .24f}, {0, 0, -a});
        }
    }
}

void Armor::Carapace(RenderScene& scene, const Motion& m) const {
    const Assembly body{scene, m.torso, "CrownThorax"};
    body.Part(cut, glass, {0, 11.04f, 0}, {6.37f, 6.03f, 3.59f});
    body.Part(tip, basalt, {0, 8.03f, -.09f}, {4.37f, 6.03f, 2.29f}, {XM_PI, 0, 0});
    body.Part(cut, bronze, {0, 13.09f, -.18f}, {5.18f, 1.33f, 2.23f});
    body.Part(cut, lava, {0, 10.74f, 1.38f}, {2.54f, 5.40f, 1.28f});
    body.Part(cut, ember, {0, 10.92f, 1.94f}, {.56f, 3.35f, .32f});
    const float flare = .19f * m.charge + .36f * m.thrust + .16f * m.slam+.52f*m.unfold;
    body.Part(cut, bronze, {0, 10.22f, -1.69f}, {2.56f, 6.40f, 1.02f});
    body.Part(cut, lava, {0, 10.22f, -2.01f}, {1.76f + flare, 5.39f, .68f});
    body.Part(cut, glass, {0, 10.31f, -2.26f}, {1.20f, 3.71f, .42f});
    body.Part(cut, ember, {0, 10.54f, -2.45f}, {.33f + flare, 2.53f, .24f});
    body.Part(cut, gold, {0, 8.00f, -2.12f}, {.43f, 1.84f, .22f});

    for (float s : {-1.f, 1.f}) {
        const float cock = s > 0 ? m.ready - m.thrust : -.54f * m.ready;
        const float lift = .32f * m.lift - .44f * m.slam + .17f * cock;
        const Frame shoulder = Place({3.22f * s, 12.16f + lift, -.33f * cock},
            {-.12f + .28f * m.surge, .11f * s, s * (.34f + .08f * cock)}) * m.torso;
        const Assembly pauldron{scene, shoulder, "CrownMantle"};
        pauldron.Part(cut, basalt, {}, {4.19f, 2.61f, 2.60f});
        pauldron.Part(cut, glass, {.27f * s, -.49f, -.31f}, {3.52f, 2.24f, 2.40f});
        pauldron.Part(cut, gold, {.04f * s, .32f, -1.04f}, {3.82f, .33f, .36f});
        pauldron.Part(cut, bronze, {.84f * s, .61f, .07f}, {2.20f, .59f, 1.67f});
        body.Part(cut, basalt, {s * 1.69f, 11.22f, 1.19f}, {2.01f, 4.76f, 1.43f},
            {-.14f, s * .24f, -s * .64f});
        body.Part(cut, bronze, {s * 1.48f, 12.50f, 1.31f}, {3.01f, .31f, .34f},
            {0, s * .23f, s * .52f});
    }
}

void Armor::Mantle(RenderScene& scene, const Motion& m) const {
    struct Scale { float x, y, z, width, length, sweep; };
    constexpr Scale rows[] = {
        {2.38f, 10.87f, -1.51f, 2.36f, 5.62f, .67f},
        {2.12f,  8.63f, -1.52f, 2.17f, 5.41f, .54f},
        {1.64f,  6.34f, -1.23f, 1.86f, 4.82f, .44f},
        {1.05f,  4.18f,  -.99f, 1.33f, 4.01f, .36f}
    };
    for (int i = 0; i < 4; ++i) {
        const auto& row = rows[i];
        const float lag = .25f * (i + 1);
        for (float s : {-1.f, 1.f}) {
            const float beat = 1.57f * m.clock - .64f * i + .26f * s;
            const float fan = .12f * std::sin(beat) - .22f * m.rise + .24f * m.slam
                            + 1.33f*m.unfold-.36f*m.brace;
            const float drag = lag * (.74f * m.forward + 1.25f * m.surge + .30f * m.lift);
            const Vec p{(row.x + fan * lag) * s - lag * .41f * m.lateral,
                row.y + .13f * std::cos(beat) + lag * (.29f * m.surge - .19f * m.rise),
                row.z - drag - .085f * std::sin(beat)};
            const Vec r{.083f + .16f * drag, -.31f * s, -s * (row.sweep + .18f * fan)};
            const Frame seat = Place(p, r) * m.torso;
            const Assembly scale{scene, seat, "CrownScales"};
            // Expose the bright undercut along only one edge of each scale.
            scale.Part(cut, lava, {-s * .066f, -.11f, .02f},
                {row.width + .055f, row.length, .71f});
            scale.Part(cut, i % 2 == 0 ? basalt : glass, {},
                {row.width, row.length, .92f});
            scale.Part(cut, edge, {s * .32f * row.width, .19f, -.16f},
                {.44f * row.width, .78f * row.length, .49f}, {0, .16f * s, .17f * s});
        }
    }
    const Frame tail = Place({-.33f * m.lateral, 3.41f, -.73f - .68f * m.forward - .98f * m.surge},
        {.13f + .17f * m.forward, 0, .07f * std::sin(m.clock - 1.4f)}) * m.torso;
    const Assembly keel{scene, tail, "CrownKeel"};
    keel.Part(cut, glass, {}, {1.66f, 5.22f, 1.82f});
    keel.Part(cut, bronze, {0, .19f, -.72f}, {.65f, 4.20f, .47f});
    keel.Part(cut, ember, {0, .19f, -.91f}, {.17f, 2.41f, .14f});
}

void Armor::Draw(RenderScene& scene, const AvatarPose& pose) const {
    const Motion motion(pose);
    Carapace(scene, motion);
    Mantle(scene, motion);
    Diadem(scene, motion);
    for (float side : {-1.f, 1.f})
        Gauntlet(scene, SampleHand(motion, side), side);
}
} // namespace

void DrawAvatar(RenderScene& scene, const AvatarPose& pose) {
    demon.Draw(scene, pose);
}

void DrawDeity(RenderScene& scene, const AvatarPose& pose) {
    deity.Draw(scene, pose);
}

DirectX::XMFLOAT3 CastingPoint(const AvatarPose& pose) {
    return SampleHand(Motion(pose), 1).sphereTip;
}

} // namespace CrownCity
