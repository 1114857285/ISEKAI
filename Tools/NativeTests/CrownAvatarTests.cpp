// Static geometry test. Link CrownAvatar.cpp, RenderScene.cpp and
// PrimitiveMeshFactory.cpp. No window, assets, world, input or GPU needed.
#include "CrownAvatar.h"
#include "RenderScene.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>

namespace {
using namespace DirectX;
using namespace CrownCity;
using Point = XMFLOAT3;
constexpr float eps = .0002f;

struct Bounds {
    Point lo{1e6f, 1e6f, 1e6f}, hi{-1e6f, -1e6f, -1e6f};

    void Add(Point p) {
        assert(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z));
        lo.x = std::min(lo.x, p.x); lo.y = std::min(lo.y, p.y); lo.z = std::min(lo.z, p.z);
        hi.x = std::max(hi.x, p.x); hi.y = std::max(hi.y, p.y); hi.z = std::max(hi.z, p.z);
    }

    bool Overlaps(const Bounds& b) const {
        return lo.x < b.hi.x && hi.x > b.lo.x && lo.y < b.hi.y && hi.y > b.lo.y
            && lo.z < b.hi.z && hi.z > b.lo.z;
    }
};

float Distance(Point a, Point b) {
    return XMVectorGetX(XMVector3Length(XMLoadFloat3(&a) - XMLoadFloat3(&b)));
}

void CheckBoundary(const AvatarPose& oldPose, const AvatarPose& newPose) {
    RenderScene before, after;
    DrawAvatar(before, oldPose);
    DrawAvatar(after, newPose);
    const auto& a = before.GetSubmissions();
    const auto& b = after.GetSubmissions();
    assert(a.size() == b.size());
    for (size_t j = 0; j < a.size(); ++j) {
        assert(a[j].primitive.kind == b[j].primitive.kind);
        for (int row = 0; row < 4; ++row)
            for (int col = 0; col < 4; ++col)
                assert(std::abs(a[j].worldTransform(row, col) - b[j].worldTransform(row, col)) < eps);
    }
    assert(Distance(CastingPoint(oldPose), CastingPoint(newPose)) < eps);
}

struct Solid {
    Bounds bounds;
    const char* tag;
    int hand;
    bool ring;
    const std::vector<uint32_t>* indices;
    std::vector<XMVECTOR> points;

    explicit Solid(const RenderSubmission& s) : tag(s.debugName),
        hand(!std::strcmp(tag, "CrownPalmL") ? -1 : !std::strcmp(tag, "CrownPalmR") ? 1 : 0),
        ring(!std::strcmp(tag, "CrownArc")) {
        static std::array<PrimitiveMeshData, kPrimitiveMeshKindCount> meshes;
        assert(s.kind == RenderObjectKind::PrimitiveMesh && s.visible && s.primitive.alpha == 1);
        auto& mesh = meshes.at(static_cast<size_t>(s.primitive.kind));
        if (mesh.vertices.empty()) mesh = PrimitiveMeshFactory::Build({s.primitive.kind});
        indices = &mesh.indices;
        const XMMATRIX world = XMLoadFloat4x4(&s.worldTransform);
        assert(!mesh.indices.empty() && XMVectorGetX(XMMatrixDeterminant(world)) > 0);
        points.reserve(mesh.vertices.size());
        for (const auto& v : mesh.vertices) {
            auto p = XMVector3TransformCoord(XMLoadFloat3(&v.position), world);
            Point position;
            XMStoreFloat3(&position, p);
            bounds.Add(position);
            points.push_back(p);
        }
    }
};

// All avatar pieces are convex: face normals and cross products of edges
// cover separation even when a whole talon is enclosed by another solid.
bool Penetrates(const Solid& a, const Solid& b) {
    if (!a.bounds.Overlaps(b.bounds)) return false;
    const auto separates = [&](XMVECTOR axis) {
        if (XMVectorGetX(XMVector3LengthSq(axis)) < 1e-12f) return false;
        axis = XMVector3Normalize(axis);
        float amin = 1e6f, amax = -1e6f, bmin = 1e6f, bmax = -1e6f;
        for (auto p : a.points) {
            const float x = XMVectorGetX(XMVector3Dot(p, axis));
            amin = std::min(amin, x);
            amax = std::max(amax, x);
        }
        for (auto p : b.points) {
            const float x = XMVectorGetX(XMVector3Dot(p, axis));
            bmin = std::min(bmin, x);
            bmax = std::max(bmax, x);
        }
        return amax <= bmin + eps || bmax <= amin + eps;
    };
    auto edge = [](const Solid& s, size_t i) {
        const auto& t = *s.indices;
        return s.points[t[i]] - s.points[t[i % 3 == 2 ? i - 2 : i + 1]];
    };
    for (const Solid* piece : {&a, &b}) {
        for (size_t i = 0; i < piece->indices->size(); i += 3)
            if (separates(XMVector3Cross(edge(*piece, i), edge(*piece, i + 1)))) return false;
    }
    for (size_t i = 0; i < a.indices->size(); ++i)
        for (size_t j = 0; j < b.indices->size(); ++j)
            if (separates(XMVector3Cross(edge(a, i), edge(b, j)))) return false;
    return true;
}

struct Samples {
    RenderScene scene;
    std::vector<Solid> pieces;
    size_t count = 0, frames = 0, hits = 0;
    float minY = 1e6f;
    float minLead = 1e6f;
    std::map<std::string,int> problems;

    Bounds Check(const AvatarPose& pose, bool onFloor = false) {
        const auto tip = CastingPoint(pose);
        scene.ResetFrame();
        DrawAvatar(scene, pose);
        assert(Distance(tip, CastingPoint(pose)) < eps);
        Bounds whole, left, right;
        const auto aim = XMVector3TransformNormal(XMVectorSet(0, 0, 1, 0),
            XMMatrixRotationX(-pose.pitch) * XMMatrixRotationY(pose.yaw));
        bool socketChecked = false;
        pieces.clear();
        for (const auto& s : scene.GetSubmissions()) {
            const auto& hull = pieces.emplace_back(s);
            whole.Add(hull.bounds.lo);
            whole.Add(hull.bounds.hi);
            if (hull.hand < 0) left.Add(hull.bounds.lo);
            if (hull.hand > 0) {
                right.Add(hull.bounds.lo);
                if (!socketChecked) {
                    Point expected;
                    XMStoreFloat3(&expected, XMLoadFloat4x4(&s.worldTransform).r[3] + aim * (2.4f * pose.scale));
                    assert(Distance(expected, tip) < eps);
                    socketChecked = true;
                }
                if (pose.charge > 0 || pose.release > 0) {
                    for (auto vertex : hull.points) {
                        const float lead = XMVectorGetX(XMVector3Dot(XMLoadFloat3(&tip) - vertex, aim));
                        minLead = std::min(minLead, lead);
                    }
                }
            }
        }
        if (!count) count = pieces.size();
        assert(count && count == pieces.size() && socketChecked);
        ++frames;
        minY = std::min(minY, whole.lo.y - pose.foot.y);
        if (onFloor) {
            assert(std::abs(left.lo.y - pose.foot.y) < eps);
            assert(std::abs(right.lo.y - pose.foot.y) < eps);
        }
        for (const auto& a : pieces) {
            if (!a.hand && !a.ring) continue;
            for (const auto& b : pieces) {
                if (a.ring) {
                    if (b.hand || (b.ring && &b >= &a)) continue;
                } else if (a.hand == b.hand || (a.hand < 0 && b.hand > 0)) continue;
                if (Penetrates(a, b)) {
                    ++hits;
                    const char* stage = pose.release ? "launch" : pose.pulse ? "slam" : pose.ram ? "ram" : "hold";
                    auto& problem = problems[std::string(stage) + " " + a.tag + " " + b.tag];
                    if (!problem++) std::printf("pitch %.3f lateral %.3f charge %.3f release %.3f\n",
                        pose.pitch, pose.lateral, pose.charge, pose.release);
                    break;
                }
            }
        }
        return whole;
    }
};
} // namespace

int main() {
    Samples samples;
    const auto idle = samples.Check({});
    std::printf("idle x [%.3f, %.3f] y [%.3f, %.3f] z [%.3f, %.3f]; %zu parts\n",
        idle.lo.x, idle.hi.x, idle.lo.y, idle.hi.y, idle.lo.z, idle.hi.z, samples.count);
    assert(idle.hi.y > 17.7f && idle.hi.y < 18.3f && idle.lo.y > .30f);
    assert(idle.hi.x - idle.lo.x > 9.5f && idle.hi.x - idle.lo.x < 11.5f);
    // Keep the authored asset test above independent of the playable size.
    AvatarPose giant{};
    giant.scale = giantScale;
    giant.foot = {45, 37, -81};
    const auto full = samples.Check(giant);
    assert(std::abs(full.hi.y - giant.foot.y - idle.hi.y * giant.scale) < eps);
    assert(full.hi.y - giant.foot.y > 47.f && full.hi.y - giant.foot.y < 49.f);
    assert(full.hi.y - full.lo.y > 45.f);
    giant.pulse = 1.f - .32f / .78f;
    samples.Check(giant, true);
    giant.pulse = 0;
    giant.pitch = -.57f;
    giant.charge = 1;
    samples.Check(giant);
    for (float tilt : {-XM_PIDIV2, -1.30f, -.57f, 0.f, .68f, 1.30f, XM_PIDIV2}) {
        for (float lateral : {-1.f, 0.f, 1.f}) {
            AvatarPose p{};
            p.pitch = tilt;
            p.foot = {45, 37, -81};
            p.yaw = .88f;
            p.lateral = lateral;
            p.forward = -lateral;
            p.rise = lateral;
            for (int i = 0; i <= 125; ++i) {
                p.clock = i * .01f;
                p.charge = i / 125.f;
                samples.Check(p);
            }
            for (float held : {.01f, .14f, 1.f}) {
                p.charge = held;
                p.release = 0;
                const auto before = p;
                for (int i = 0; i < 48; ++i) {
                    p.release = 1 - i / 48.f;
                    if (!i) CheckBoundary(before, p);
                    samples.Check(p);
                    p.clock += .01f;
                }
            }
            p.release = p.charge = 0;
            auto impactStart = p;
            impactStart.pulse = 1;
            CheckBoundary(p, impactStart);
            for (int i = 0; i <= 78; ++i) {
                p.pulse = 1 - i / 78.f;
                p.clock += .01f;
                samples.Check(p, i >= 30 && i <= 36);
            }
            for (int i = 0; i <= 40; ++i) {
                p.ram = i / 40.f;
                p.clock += .01f;
                samples.Check(p);
            }
        }
    }
    // Independently vary the axes, the idle phase and active ability.
    for (int i = 0; i < 12000; ++i) {
        AvatarPose p{};
        p.clock = .0491f * i;
        p.pitch = XM_PIDIV2 * std::sin(2.214f * i);
        p.forward = std::sin(.526f * i);
        p.lateral = std::cos(2.655f * i);
        p.rise = std::sin(.721f * i);
        const float phase = (i % 311) / 310.f;
        switch (i % 4) {
        case 0: p.charge = phase; break;
        case 1: p.charge = (i % 73) / 72.f; p.release = phase; break;
        case 2: p.pulse = phase; break;
        default: p.ram = phase; break;
        }
        samples.Check(p);
    }
    std::printf("frames %zu, hand/ring intersections %zu, min height %.6f\n",
        samples.frames, samples.hits, samples.minY);
    for (auto& [tag,n] : samples.problems) std::printf("%s %d\n",tag.c_str(),n);
    std::printf("minimum cast tip lead %.4f m\n", samples.minLead);
    return samples.hits || samples.minY < -eps || samples.minLead <= 0 ? 1 : 0;
}
