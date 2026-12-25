// AI_NAV_PHYSICS_GPU_DYNAMICS
#include "PhysicsGpuDynamics.h"
#include "PhysicsParallel.h"
#include <atomic>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

namespace Phys {
namespace {
using Fracture::V;
constexpr unsigned kQueriesPerStep = GpuRigidSolver::PhaseQueries, kMaxQuanta = 3;

void Rotate(const float q[4], const float v[3], float out[3]) {
    const float tx = 2 * (q[1] * v[2] - q[2] * v[1]), ty = 2 * (q[2] * v[0] - q[0] * v[2]), tz = 2 * (q[0] * v[1] - q[1] * v[0]);
    out[0] = v[0] + q[3] * tx + (q[1] * tz - q[2] * ty);
    out[1] = v[1] + q[3] * ty + (q[2] * tx - q[0] * tz);
    out[2] = v[2] + q[3] * tz + (q[0] * ty - q[1] * tx);
}
bool Finite3(V v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
} // namespace

Microsoft::WRL::ComPtr<ID3D12Resource> GpuDynamics::Readback(std::uint64_t bytes) {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = std::max<std::uint64_t>(bytes, 256); desc.Height = 1; desc.DepthOrArraySize = 1; desc.MipLevels = 1;
    desc.SampleDesc.Count = 1; desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    Microsoft::WRL::ComPtr<ID3D12Resource> r;
    if (FAILED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                IID_PPV_ARGS(&r))))
        return nullptr;
    return r;
}

bool GpuDynamics::Init(ID3D12Device* device, ID3D12GraphicsCommandList* cmd, const Config& config) {
    if (!device || !cmd) return false;
    device_ = device;
    config_ = config;
    config_.frames = std::max(1u, config.frames);
    ticksPerMs_ = config.timestampHz ? double(config.timestampHz) / 1000.0 : 1.0;
    auto settings = config.solver;
    settings.jointCapacity = config.joints;
    // Fracture::Dynamics body settings (FractureDynamics.cpp World::Add).
    settings.angularDamping = 0.082f;
    if (!solver_.Init(device, config.bodies, config.shapes, settings)) return false;
    if (!solver_.Upload(cmd, {}, {})) return false;
    D3D12_QUERY_HEAP_DESC qh{};
    qh.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    // And two for each whole list: the edits before the steps, the copies after.
    qh.Count = (kQueriesPerStep * kMaxQuanta + 2) * config_.frames;
    if (FAILED(device->CreateQueryHeap(&qh, IID_PPV_ARGS(&timer_)))) return false;
    frames_.assign(config_.frames, {});
    nextFrame_ = 0;
    bodyPages_.assign((config.bodies + slotsPerPage - 1) / slotsPerPage, BodyPage{});
    rawDevice_ = device;
    for (auto& f : frames_) {
        f.bodies = Readback(sizeof(GpuBody) * std::uint64_t(config.bodies));
        f.events = Readback(16 + sizeof(GpuRigidSolver::Event) * std::uint64_t(settings.eventCapacity));
        f.joints = Readback(sizeof(GpuRigidSolver::JointRecord) * std::uint64_t(std::max(1u, config.joints)));
        f.stats = Readback(sizeof(stats_) + sizeof(audit_) + 4ull * GpuRigidSolver::PrimalLists);
        f.traces = Readback(std::uint64_t(GpuRigidSolver::TraceBytes) * GpuRigidSolver::MaxTraces);
        f.stamps = Readback(8ull * (kQueriesPerStep * kMaxQuanta + 2));
        if (!f.bodies || !f.events || !f.joints || !f.stats || !f.stamps) return false;
    }
    return true;
}

void GpuDynamics::Clear() {
    // Fracture::Dynamics::Clear: every body and joint goes; the ground stays.
    for (auto& [id, e] : byId_) solver_.Erase(e.slot);
    // Actors have their own slot table, outside byId_.
    for (const auto& actor : actors_) solver_.Erase(actor.second);
    std::fill(bodyPages_.begin(), bodyPages_.end(), BodyPage{recordSerial_ + 1, 0});
    erasedThisBatch_.clear();
    idOfSlot_.clear();
    for (auto& [joint, j] : joints_) solver_.Disconnect(j.handle);
    byId_.clear();
    joints_.clear();
    actors_.clear();
    actorStart_.clear();
    slotEntry_.clear();
    ++entriesVersion_;
    queryDirty_ = true;
    movingCount_ = 0;
    solver_.ClearFields();
}

bool GpuDynamics::Terrain(const Fracture::Heightfield& h, unsigned x0, unsigned z0, unsigned x1, unsigned z1) {
    // Recorded by Record(): the solver takes terrain edits in command order.
    // Same rule as Jolt: the first call installs the whole grid.
    if (h.nx < 2 || h.nz < 2 || h.heights.size() != size_t(h.nx) * h.nz || x0 >= x1 || z0 >= z1 || x1 > h.nx || z1 > h.nz)
        return false;
    // AI_NAV_CROWN_ELEMENTS: the top of what lies on the ground, and in the two
    // lowest bits of each height how well it holds (groundGrip in physics_rigid.hlsl).
    const auto stands = [&h](size_t i) {
        const float v = h.cover.empty() ? h.heights[i] : h.heights[i] + h.cover[i];
        std::uint32_t bits;
        std::memcpy(&bits, &v, 4);
        bits = (bits & ~3u) | (h.grip.empty() ? 0u : h.grip[i] & 3u);
        float out;
        std::memcpy(&out, &bits, 4);
        return out;
    };
    if (grid_.nx != h.nx || grid_.nz != h.nz || grid_.pitch != h.pitch || grid_.lower.x != h.lower.x || grid_.lower.z != h.lower.z) {
        grid_ = h;   // first call (or a new map): the whole grid
        for (size_t i = 0; i < grid_.heights.size(); ++i) grid_.heights[i] = stands(i);
        grid_.cover.clear(); grid_.raise.clear(); grid_.grip.clear();
        stamp_.assign(size_t(h.nx) * h.nz, 0u);
        terrainSet_ = false;
        terrainPending_ = true;
        tx0_ = 0; tz0_ = 0; tx1_ = h.nx; tz1_ = h.nz;
        return true;
    }
    // The game often passes a large rectangle. Like Jolt, act only on samples
    // that really changed: upload and wake just their bounding rectangle.
    unsigned cx0 = x1, cz0 = z1, cx1 = x0, cz1 = z0;
    for (unsigned z = z0; z < z1; ++z)
        for (unsigned x = x0; x < x1; ++x) {
            float& g = grid_.heights[size_t(z) * h.nx + x];
            const float v = stands(size_t(z) * h.nx + x);
            if (g == v) continue;
            g = v;
            stamp_[size_t(z) * h.nx + x] = serial_ + 1;   // the serial the next Record sends
            cx0 = std::min(cx0, x); cz0 = std::min(cz0, z); cx1 = std::max(cx1, x + 1); cz1 = std::max(cz1, z + 1);
        }
    grid_.lower.y = h.lower.y;
    if (cx0 < cx1) {
        if (!terrainPending_) { tx0_ = cx0; tz0_ = cz0; tx1_ = cx1; tz1_ = cz1; }
        else { tx0_ = std::min(tx0_, cx0); tz0_ = std::min(tz0_, cz0); tx1_ = std::max(tx1_, cx1); tz1_ = std::max(tz1_, cz1); }
        terrainPending_ = true;
    }
    return true;
}

bool GpuDynamics::Add(std::uint32_t id, const std::vector<Fracture::Box>& boxes, V pivot, const Fracture::RigidPose& pose,
                      bool moving, const std::vector<float>& densities, std::uint32_t parent, float friction) {
    if (!id || byId_.count(id) || boxes.empty() || (!densities.empty() && densities.size() != boxes.size())) return false;
    std::vector<RestBox> rest(boxes.size());
    for (size_t k = 0; k < boxes.size(); ++k) {
        const auto& b = boxes[k];
        rest[k] = {{b.lo.x, b.lo.y, b.lo.z}, {b.hi.x, b.hi.y, b.hi.z}, densities.empty() ? 1.f : densities[k]};
        if (!(rest[k].density > 0) || !(b.hi.x > b.lo.x) || !(b.hi.y > b.lo.y) || !(b.hi.z > b.lo.z)) return false;
    }
    // A rest-frame point p is at pose.at + R (p - pivot): the frame origin is at - R pivot.
    float q[4] = {pose.rotation.x, pose.rotation.y, pose.rotation.z, pose.rotation.w};
    const float ql = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (!(ql > 1e-5f)) return false;
    for (float& c : q) c /= ql;
    const float p[3] = {pivot.x, pivot.y, pivot.z};
    float rp[3];
    Rotate(q, p, rp);
    BodyPose bp{};
    bp.origin[0] = pose.at.x - rp[0]; bp.origin[1] = pose.at.y - rp[1]; bp.origin[2] = pose.at.z - rp[2];
    for (int k = 0; k < 4; ++k) bp.rotation[k] = q[k];
    bp.velocity[0] = pose.velocity.x; bp.velocity[1] = pose.velocity.y; bp.velocity[2] = pose.velocity.z;
    bp.angular[0] = pose.angular.x; bp.angular[1] = pose.angular.y; bp.angular[2] = pose.angular.z;
    std::vector<GpuShape> shapes;
    GpuBody body;
    Entry e{};
    MakeCompoundBody(rest.data(), unsigned(rest.size()), bp, friction, moving, shapes, body, e.comRest);
    // AI_NAV_FRACTURE_SLICE: the plane goes behind the shapes; it is not one of them.
    const std::vector<GpuShape> whole = shapes;
    if (cutId_) {
        const V n = cutNormal_;
        GpuShape face{};
        face.center[0] = n.x; face.center[1] = n.y; face.center[2] = n.z;
        face.center[3] = n.x * (cutAt_.x - e.comRest[0]) + n.y * (cutAt_.y - e.comRest[1]) + n.z * (cutAt_.z - e.comRest[2]);
        std::memcpy(&face.half[0], &cutId_, 4);
        face.half[1] = cutHalf_;
        shapes.push_back(face);
        body.shape[2] |= BodyCut;
        cutId_ = 0;
    }
    // A parent in the last resolved snapshot (alive, or erased in this batch): carry the child along.
    unsigned parentSlot = ~0u;
    if (parent && moving) {
        const auto p = byId_.find(parent);
        if (p != byId_.end() && p->second.moving && p->second.serial <= resolvedSerial_) parentSlot = p->second.slot;
        else if (const auto q = erasedThisBatch_.find(parent); q != erasedThisBatch_.end() && q->second.serial <= resolvedSerial_)
            parentSlot = q->second.slot;
        if (parentSlot >= snapshot_.size()) parentSlot = ~0u;
    }
    const int slot = parentSlot != ~0u ? solver_.AddFrom(body, shapes.data(), unsigned(shapes.size()), parentSlot, snapshot_[parentSlot])
                                       : solver_.Add(body, shapes.data(), unsigned(shapes.size()));
    if (slot < 0) return false;
    e.slot = unsigned(slot);
    e.moving = moving;
    e.shapes = whole;
    e.radius = body.half[3];
    queryDirty_ = true;
    for (int k = 0; k < 3; ++k) e.pivot[k] = p[k];
    // Mass of the full boxes (FractureDynamics keeps it when it shrinks the contact box).
    double m = 0;
    for (const auto& r : rest) m += r.density * (r.hi[0] - r.lo[0]) * (r.hi[1] - r.lo[1]) * (r.hi[2] - r.lo[2]);
    e.mass = float(m);
    e.added = pose;
    e.added.rotation = {q[0], q[1], q[2], q[3]};
    e.added.mass = e.mass;
    e.added.active = moving;
    e.added.com = {body.x[0], body.x[1], body.x[2]};
    e.serial = recordSerial_ + 1;
    byId_[id] = e;
    ++entriesVersion_;
    if (slotEntry_.size() <= e.slot) slotEntry_.resize(e.slot + 1, nullptr);
    slotEntry_[e.slot] = &byId_[id];
    movingCount_ += moving ? 1u : 0u;
    EditPage(e.slot, moving ? 1 : 0);
    if (idOfSlot_.size() <= e.slot) idOfSlot_.resize(e.slot + 1, 0);
    idOfSlot_[e.slot] = id;
    return true;
}

void GpuDynamics::Erase(std::uint32_t id) {
    // Fracture::Dynamics erases a landed actor by its id (Assembly::Land).
    if (id >= Fracture::Dynamics::actorBase && id - Fracture::Dynamics::actorBase < Fracture::Dynamics::actorLimit) {
        const auto a = actors_.find(id - Fracture::Dynamics::actorBase);
        if (a == actors_.end()) return;
        solver_.Erase(a->second);
        EditPage(a->second, -1);
        if (a->second < idOfSlot_.size()) idOfSlot_[a->second] = 0;
        movingCount_ -= movingCount_ ? 1u : 0u;
        actorStart_.erase(a->first);
        actors_.erase(a);
        return;
    }
    const auto it = byId_.find(id);
    if (it == byId_.end()) return;
    queryDirty_ = true;   // the query grid points at entries
    ++entriesVersion_;
    if (it->second.slot < slotEntry_.size()) slotEntry_[it->second.slot] = nullptr;
    if (it->second.moving) erasedThisBatch_[id] = {it->second.slot, it->second.serial};
    solver_.Erase(it->second.slot);   // its joints and loads stop by themselves (generation)
    EditPage(it->second.slot, it->second.moving ? -1 : 0);
    movingCount_ -= it->second.moving ? 1u : 0u;
    byId_.erase(it);
}

bool GpuDynamics::Connect(std::uint32_t joint, std::uint32_t a, std::uint32_t b, V worldPoint) {
    if (!joint || a == b || joints_.count(joint) || !Finite3(worldPoint)) return false;
    // id 0 is the ground. The solver wants the ground as b.
    bool flipped = false;
    if (a == 0) { std::swap(a, b); flipped = true; }
    const auto ia = byId_.find(a);
    if (ia == byId_.end()) return false;
    unsigned sb = GpuRigidSolver::Ground;
    if (b != 0) {
        const auto ib = byId_.find(b);
        if (ib == byId_.end()) return false;
        if (!ia->second.moving && !ib->second.moving) return false;   // as Jolt: at least one dynamic
        sb = ib->second.slot;
    } else if (!ia->second.moving) return false;
    const float p[3] = {worldPoint.x, worldPoint.y, worldPoint.z};
    const int handle = solver_.Connect(ia->second.slot, sb, p);
    if (handle < 0) return false;
    joints_[joint] = {handle, flipped, recordSerial_ + 1};
    return true;
}

void GpuDynamics::Disconnect(std::uint32_t joint) {
    const auto it = joints_.find(joint);
    if (it == joints_.end()) return;
    solver_.Disconnect(it->second.handle);
    joints_.erase(it);
}

void GpuDynamics::Load(std::uint32_t id, V force, V point, float seconds, float delay, bool wave) {
    const auto it = byId_.find(id);
    if (it == byId_.end() || !it->second.moving) return;   // Jolt ignores static bodies
    const float f[3] = {force.x, force.y, force.z}, p[3] = {point.x, point.y, point.z};
    solver_.Load(it->second.slot, f, p, seconds, delay, wave);
}

void GpuDynamics::LoadMany(const Fracture::Shove* in, std::size_t n) {
    shoves_.resize(n);
    Parallel(n, 1024, [&](size_t, size_t first, size_t last) {
        for (size_t k = first; k < last; ++k) {
            const auto it = byId_.find(in[k].id);
            const bool moves = it != byId_.end() && it->second.moving;
            shoves_[k] = {moves ? it->second.slot : 0u, {in[k].force.x, in[k].force.y, in[k].force.z},
                          {in[k].at.x, in[k].at.y, in[k].at.z}, moves ? in[k].seconds : 0.f};
        }
    });
    solver_.LoadMany(shoves_.data(), n);
}

void GpuDynamics::Float(const Afloat* in, std::size_t n) {
    afloat_.assign(in, in + n);
    Parallel(n, 1024, [&](size_t, size_t first, size_t last) {
        for (size_t k = first; k < last; ++k) {
            const auto it = byId_.find(in[k].id);
            if (it != byId_.end() && it->second.moving) afloat_[k].id = it->second.slot;
            else afloat_[k].volume = 0;
        }
    });
    solver_.Float(afloat_.data(), n);
}

bool GpuDynamics::Launch(std::uint32_t index, V foot, V impulse, float mass) {
    if (index >= Fracture::Dynamics::actorLimit || !Finite3(foot) || !Finite3(impulse) || !(mass > 0)) return false;
    const auto it = actors_.find(index);
    if (it == actors_.end()) {
        // Fracture::Dynamics::Launch: upright capsule, radius 0.32, half height 0.89, centre 9 mm above the foot.
        constexpr float radius = 0.32f;
        BodyPose pose{};
        pose.origin[0] = foot.x; pose.origin[1] = foot.y + Fracture::Dynamics::actorHeight + 0.009f; pose.origin[2] = foot.z;
        pose.rotation[3] = 1.f;
        pose.velocity[0] = impulse.x / mass; pose.velocity[1] = impulse.y / mass; pose.velocity[2] = impulse.z / mass;
        std::vector<GpuShape> shapes;
        GpuBody body;
        MakeCapsuleBody(radius, Fracture::Dynamics::actorHeight - radius, mass, pose, 0.72f, BodyNoRotation | BodyAwake, shapes, body);
        const int slot = solver_.Add(body, shapes.data(), 1);
        if (slot < 0) return false;
        actors_[index] = unsigned(slot);
        actorStart_[index] = {recordSerial_ + 1, foot, V{impulse.x / mass, impulse.y / mass, impulse.z / mass}};
        ++movingCount_;
        EditPage(unsigned(slot), 1);
        if (idOfSlot_.size() <= unsigned(slot)) idOfSlot_.resize(slot + 1, 0);
        idOfSlot_[slot] = Fracture::Dynamics::actorBase + index;
        return true;
    }
    if (impulse.x || impulse.y || impulse.z) {
        // An impulse on an existing actor: one tick of force at its centre (velocity change impulse / mass).
        const float h = float(Fracture::Dynamics::tick);
        const float f[3] = {impulse.x / h, impulse.y / h, impulse.z / h};
        const GpuBody empty{};
        const auto& b = snapshot_.size() > it->second ? snapshot_[it->second] : empty;
        const float p[3] = {b.x[0], b.x[1], b.x[2]};
        solver_.Load(it->second, f, p, h);
    }
    return true;
}

bool GpuDynamics::SetState(std::uint32_t id, V com, Fracture::Q rotation, V velocity, V angular, bool active) {
    const auto it = byId_.find(id);
    if (it == byId_.end() || !it->second.moving) return false;
    const float x[3] = {com.x, com.y, com.z}, q[4] = {rotation.x, rotation.y, rotation.z, rotation.w};
    const float v[3] = {velocity.x, velocity.y, velocity.z}, w[3] = {angular.x, angular.y, angular.z};
    return solver_.SetState(it->second.slot, x, q, v, w, active);
}

void GpuDynamics::EditPage(unsigned slot, int change) {
    BodyPage& page = bodyPages_[slot / slotsPerPage];
    page.revision = recordSerial_ + 1;
    page.moving = unsigned(int(page.moving) + change);
}

void GpuDynamics::SnapshotBodies(ID3D12GraphicsCommandList* cmd, Frame& f) {
    // A readback and its render copy rotate independently. A page must
    // reach both, including a render copy pinned for many steps or grown
    // this frame. An untouched new buffer always gets a full first copy.
    f.render = config_.renderCopies ? TakeRenderCopy(f.slots) : -1;
    RenderCopy* r = f.render < 0 ? nullptr : &render_[f.render];
    const auto since = r ? std::min(r->serial, f.serial) : f.serial;
    constexpr unsigned maxRuns = 16;
    GpuRigidSolver::BodyRange spans[maxRuns];
    unsigned n = 0;
    for (unsigned start = 0; start < f.slots; start += slotsPerPage) {
        const BodyPage& page = bodyPages_[start / slotsPerPage];
        if (since && !page.moving && page.revision <= since) continue;
        const unsigned end = std::min(start + slotsPerPage, f.slots);
        // Merge short gaps. Cover the remaining suffix with one copy
        // on very fragmented frames rather than issuing unbounded calls.
        if (n && start <= spans[n-1].end + slotsPerPage) spans[n-1].end = end;
        else {
            spans[n++] = {start, end};
            if (n == maxRuns) { spans[n-1].end = f.slots; break; }
        }
    }
    solver_.CopyBodyRanges(cmd, f.bodies.Get(), r ? r->buffer.Get() : nullptr, spans, n);
    if (r) {
        r->slots = f.slots;
        r->serial = recordSerial_ + 1;
    }
}

unsigned GpuDynamics::Record(ID3D12GraphicsCommandList* cmd, unsigned quanta) {
    quanta = std::clamp(quanta, 1u, kMaxQuanta);
    const unsigned slot = nextFrame_;
    if (!cmd || slot >= frames_.size() || frames_[slot].pending) return ~0u;
    nextFrame_ = (nextFrame_ + 1) % config_.frames;
    Frame& f = frames_[slot];
    // Resolve is called after the compute fence. Keep all substeps,
    // including multiple force updates, in disjoint ranges until then.
    GpuRigidSolver::Recording recording(solver_, f.uploads);
    const unsigned whole = kQueriesPerStep * kMaxQuanta * config_.frames + 2 * slot;
    cmd->EndQuery(timer_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, whole);
    CommitEdits(cmd);
    solver_.ResetEvents(cmd);
    // Queries see the state after this frame's edits, before it steps (as a
    // Trace call between Fracture::Dynamics steps).
    solver_.RecordTraces(cmd, pendingTraces_.data(), unsigned(pendingTraces_.size()));
    f.traceCount = solver_.TraceCount();
    pendingTraces_.clear();
    // FractureDynamics RestSupported runs only while 760 or more bodies move.
    solver_.SetPacking(movingCount_ >= 760u);
    if (config_.adaptiveIterations) {
        const unsigned full = config_.solver.iterations, floor = std::min(full, config_.adaptiveFloor);
        unsigned n = full;
        if (active_ >= config_.adaptiveHigh) n = floor;
        else if (active_ > config_.adaptiveLow && config_.adaptiveHigh > config_.adaptiveLow)
            n = full - unsigned((std::uint64_t(full - floor) * (active_ - config_.adaptiveLow) + (config_.adaptiveHigh - config_.adaptiveLow) / 2) /
                                (config_.adaptiveHigh - config_.adaptiveLow));
        solver_.SetIterations(n);
        iterationsUsed_ = n;
    }
    const unsigned substeps = config_.wholeStep ? 1u : std::min(quanta, std::max(1u, config_.maxSubsteps));
    solver_.SetStepLength(float(Fracture::Dynamics::tick) * float(quanta) / float(substeps));
    for (unsigned k = 0; k < substeps; ++k) solver_.Step(cmd, colorsHint_, timer_.Get(), kQueriesPerStep * (kMaxQuanta * slot + k));
    f.substeps = substeps;
    f.slots = solver_.BodyCount();
    f.jointRecords = solver_.JointCount();
    f.quanta = quanta;
    SnapshotBodies(cmd, f);
    solver_.CopyEvents(cmd, f.events.Get(), 0, solver_.Settings().eventCapacity);
    if (f.jointRecords) solver_.CopyJoints(cmd, f.joints.Get(), 0, f.jointRecords);
    solver_.CopyStats(cmd, f.stats.Get(), 0, (config_.solver.debugFlags & GpuRigidSolver::AuditContacts) != 0);
    solver_.CopyPrimalGroups(cmd, f.stats.Get(), sizeof(stats_) + sizeof(audit_));
    solver_.CopyTraces(cmd, f.traces.Get(), 0);
    if (debugId_) {
        if (!debugPairs_) {
            debugPairs_ = Readback(16ull * GpuRigidSolver::PairsPerBody * config_.bodies);
            debugContacts_ = Readback(96ull * config_.bodies * solver_.Settings().contactsPerBody);
        }
        debugSlots_ = f.slots;
        debugContactCount_ = config_.bodies * solver_.Settings().contactsPerBody;
        solver_.CopyContacts(cmd, debugPairs_.Get(), debugContacts_.Get(), debugContactCount_);
    }
    cmd->ResolveQueryData(timer_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, kQueriesPerStep * kMaxQuanta * slot, kQueriesPerStep * substeps,
                          f.stamps.Get(), 0);
    solver_.ProfileResolve(cmd);
    cmd->EndQuery(timer_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, whole + 1);
    cmd->ResolveQueryData(timer_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, whole, 2, f.stamps.Get(), 8ull * kQueriesPerStep * kMaxQuanta);
    f.pending = true;
    f.serial = ++recordSerial_;   // everything queued so far is in this step
    erasedThisBatch_.clear();
    return slot;
}

void GpuDynamics::Resolve(unsigned slot) {
    if (slot >= frames_.size() || !frames_[slot].pending) return;
    Frame& f = frames_[slot];
    f.pending = false;
    f.uploads.previousTerrain.Reset();
    resolvedQuanta_ = f.quanta;
    resolvedSerial_ = std::max(resolvedSerial_, f.serial);
    if (f.render >= 0 && f.render != latestRender_) { previousRender_ = latestRender_; latestRender_ = f.render; }
    queryDirty_ = true;
    solver_.ProfileCollect();
    DecodeTraces(f.traces.Get(), f.traceCount);
    void* mapped = nullptr;
    if (!f.mappedBodies && SUCCEEDED(f.bodies->Map(0, nullptr, &mapped))) f.mappedBodies = static_cast<const GpuBody*>(mapped);
    if (f.mappedBodies) { snapshot_.data = f.mappedBodies; snapshot_.count = f.slots; }
    if (f.jointRecords && SUCCEEDED(f.joints->Map(0, nullptr, &mapped))) {
        const auto* r = static_cast<const GpuRigidSolver::JointRecord*>(mapped);
        jointSnapshot_.assign(r, r + f.jointRecords);
        D3D12_RANGE none{0, 0};
        f.joints->Unmap(0, &none);
    } else if (!f.jointRecords) jointSnapshot_.clear();
    if (SUCCEEDED(f.stats->Map(0, nullptr, &mapped))) {
        const auto* st = static_cast<const std::uint32_t*>(mapped);
        active_ = st[GpuRigidSolver::Awake];
        std::memcpy(stats_, st, sizeof(stats_));
        if (config_.solver.debugFlags & GpuRigidSolver::AuditContacts)
            std::memcpy(audit_, st + GpuRigidSolver::StatCount, sizeof(audit_));
        colorsHint_ = st[GpuRigidSolver::ColorsUsed];
        solver_.SetAwakeHint(std::max(1u, active_));
        solver_.SetPrimalGroups(st + (sizeof(stats_) + sizeof(audit_)) / 4);
        D3D12_RANGE none{0, 0};
        f.stats->Unmap(0, &none);
    }
    if (SUCCEEDED(f.stamps->Map(0, nullptr, &mapped))) {
        const auto* t = static_cast<const std::uint64_t*>(mapped);
        stepMs_ = 0;
        for (double& p : phaseMs_) p = 0;
        for (unsigned k = 0; k < f.substeps; ++k) {
            stepMs_ += double(t[kQueriesPerStep * k + kQueriesPerStep - 1] - t[kQueriesPerStep * k]) / ticksPerMs_;
            for (unsigned p = 0; p < 4; ++p) phaseMs_[p] += double(t[kQueriesPerStep * k + p + 1] - t[kQueriesPerStep * k + p]) / ticksPerMs_;
        }
        if (stepMs_ > 60.) {   // never in sight of normal: say what the solver was given
            std::printf("[GpuRigid] slow: %.0f ms, %u awake, phases %.1f %.1f %.1f %.1f, contacts %u, colours %u, groups", stepMs_, active_,
                        phaseMs_[0], phaseMs_[1], phaseMs_[2], phaseMs_[3], stats_[GpuRigidSolver::Contacts], colorsHint_);
            for (unsigned c = 0; c < 6; ++c) std::printf(" %u/%u", solver_.PrimalGroups(c), solver_.LastDispatched(c));
            std::printf("\n");
        }
        // When the whole list ran, on the clock of the passes of the frame: does
        // it share the GPU with them or take turns?
        static const bool spans = std::getenv("DX12_GPU_PASS_TIMING") != nullptr;
        if (spans) {
            const auto* w = t + kQueriesPerStep * kMaxQuanta;
            std::printf("[SolverSpan] serial=%llu begin=%llu end=%llu steps=%.3f edits=%.3f\n", (unsigned long long)f.serial,
                        (unsigned long long)w[0], (unsigned long long)w[1], stepMs_, double(t[0] - w[0]) / ticksPerMs_);
        }
        D3D12_RANGE none{0, 0};
        f.stamps->Unmap(0, &none);
    }
    if (debugId_ && debugPairs_) {
        const auto it = byId_.find(debugId_);
        void* pm = nullptr; void* cm = nullptr;
        if (it != byId_.end() && SUCCEEDED(debugPairs_->Map(0, nullptr, &pm)) && SUCCEEDED(debugContacts_->Map(0, nullptr, &cm))) {
            const unsigned me = it->second.slot;
            const auto* pr = static_cast<const std::uint32_t*>(pm);
            const auto* ct = static_cast<const float*>(cm);
            auto idOf = [&](std::uint32_t s) -> std::uint32_t { return s == GpuRigidSolver::Ground ? 0u : (s < idOfSlot_.size() ? idOfSlot_[s] : 0u); };
            for (unsigned owner = 0; owner < debugSlots_; ++owner)
                for (unsigned q = 0; q < GpuRigidSolver::PairsPerBody; ++q) {
                    const std::uint32_t* p = pr + 4ull * (owner * GpuRigidSolver::PairsPerBody + q);
                    if (p[0] == 0xffffffffu) break;
                    if (owner != me && p[0] != me) continue;
                    std::printf("    pair owner=%u (id %u) partner=%u (id %u) contacts=%u\n", owner, idOf(owner), p[0], idOf(p[0]), p[1]);
                    for (unsigned c = 0; c < p[1] && p[2] + c < debugContactCount_; ++c) {
                        const float* k = ct + 24ull * (p[2] + c);
                        std::printf("      C0=(%.3f %.3f %.3f) n=(%.2f %.2f %.2f) k=%.3g lambda=(%.0f %.0f %.0f)\n", k[8], k[9], k[10], k[20], k[21],
                                    k[22], k[16], k[12], k[13], k[14]);
                        if (p[0] != GpuRigidSolver::Ground || !f.mappedBodies || me >= f.slots) continue;
                        unsigned key;
                        std::memcpy(&key, k+3, sizeof(key));
                        const auto& body = f.mappedBodies[me];
                        float point[3];
                        Rotate(body.q0,k,point);
                        for (unsigned d=0;d<3;++d) point[d]+=body.x0[d];
                        std::printf("      ground key=%08x anchor=(%.3f %.3f %.3f) terrain=%.3f target=(%.3f %.3f %.3f) stick=%d\n",
                                    key, point[0],point[1],point[2],grid_.nx ? grid_.Sample(point[0],point[2]) : 0.f,
                                    k[4],k[5],k[6],int(k[7]));
                        if ((key >> 24) != 3u) continue;
                        // Same corner key as boxTerrain. The world-space anchor can be a
                        // warm-start point. Also show which box generated this contact.
                        for (unsigned part=0; part<it->second.shapes.size(); ++part) {
                            const unsigned corner = (key & 0xffffffu) ^ ((part * 73856093u) & 0xffffffu);
                            if (corner >= 8u) continue;
                            const auto& shape = it->second.shapes[part];
                            float center[3];
                            Rotate(body.q0,shape.center,center);
                            for (unsigned d=0;d<3;++d) center[d]+=body.x0[d];
                            std::printf("      part=%u corner=%u center=(%.3f %.3f %.3f) half=(%.3f %.3f %.3f) q=(%.6f %.6f %.6f %.6f) pitch=%.3f\n",
                                        part,corner,center[0],center[1],center[2],shape.half[0],shape.half[1],shape.half[2],
                                        body.q0[0],body.q0[1],body.q0[2],body.q0[3],grid_.pitch);
                        }
                    }
                }
            D3D12_RANGE none{0, 0};
            debugPairs_->Unmap(0, &none);
            debugContacts_->Unmap(0, &none);
        }
    }
    // Events: map slots to ids, keep the strongest per pair, Jolt's canonical order.
    events_.clear(); rests_.clear();
    if (SUCCEEDED(f.events->Map(0, nullptr, &mapped))) {
        const auto* raw = static_cast<const std::uint8_t*>(mapped);
        std::uint32_t head[4];
        std::memcpy(head, raw, 16);
        const auto* ev = reinterpret_cast<const GpuRigidSolver::Event*>(raw + 16);
        const unsigned n = std::min(head[0], solver_.Settings().eventCapacity);
        auto idOf = [&](std::uint32_t s) -> std::uint32_t {
            if (s == GpuRigidSolver::Ground) return 0;
            return s < idOfSlot_.size() ? idOfSlot_[s] : 0;
        };
        auto isStatic = [&](std::uint32_t id) {
            if (id == 0) return true;
            const auto it = byId_.find(id);
            return it != byId_.end() && !it->second.moving;
        };
        // Read in lanes, sort by pair with the strongest in front, keep one of
        // each (AI_NAV_PHYSICS_PARALLEL). It was a tree with a node per pair.
        decoded_.resize(n);
        Parallel(n, 512, [&](size_t, size_t first, size_t last) {
            for (size_t k = first; k < last; ++k) {
                Decoded& d = decoded_[k];
                Fracture::TouchEvent& e = d.e;
                e = {};
                e.a = idOf(ev[k].a); e.b = idOf(ev[k].b);
                e.point = {ev[k].point[0], ev[k].point[1], ev[k].point[2]};
                e.normal = {ev[k].normal[0], ev[k].normal[1], ev[k].normal[2]};
                e.speed = ev[k].speed; e.impulse = ev[k].impulse;
                if (isStatic(e.a) || (!isStatic(e.b) && e.a > e.b)) {   // as FractureDynamics' listener
                    std::swap(e.a, e.b);
                    e.normal = e.normal * -1.f;
                }
                d.key = ev[k].rests ? ~std::uint64_t(0) : (std::uint64_t(e.a) << 32) | e.b;
                d.order = std::uint32_t(k);
            }
        });
        const auto before = [](const Decoded& a, const Decoded& b) {
            if (a.key != b.key) return a.key < b.key;
            if (a.e.impulse != b.e.impulse) return a.e.impulse > b.e.impulse;
            if (a.e.speed != b.e.speed) return a.e.speed > b.e.speed;
            return a.order < b.order;
        };
        ParallelSort(decoded_.begin(), decoded_.end(), before);
        for (unsigned k = 0; k < n; ++k)
            if (decoded_[k].key == ~std::uint64_t(0)) rests_.push_back(decoded_[k].e);
            else if (!k || decoded_[k].key != decoded_[k - 1].key) events_.push_back(decoded_[k].e);
        D3D12_RANGE none{0, 0};
        f.events->Unmap(0, &none);
    }
}

bool GpuDynamics::PoseOf(const Entry& e, Fracture::RigidPose& pose) const {
    if (e.serial > resolvedSerial_ || e.slot >= snapshot_.size()) { pose = e.added; return true; }
    const GpuBody& b = snapshot_[e.slot];
    pose = {};
    pose.com = {b.x[0], b.x[1], b.x[2]};
    pose.rotation = {b.q[0], b.q[1], b.q[2], b.q[3]};
    const float d[3] = {e.pivot[0] - e.comRest[0], e.pivot[1] - e.comRest[1], e.pivot[2] - e.comRest[2]};
    float rd[3];
    Rotate(b.q, d, rd);
    pose.at = {b.x[0] + rd[0], b.x[1] + rd[1], b.x[2] + rd[2]};
    pose.velocity = {b.v[0], b.v[1], b.v[2]};
    pose.angular = {b.w[0], b.w[1], b.w[2]};
    pose.mass = e.mass;
    pose.active = e.moving && b.w[3] < solver_.Settings().sleepTime;
    // Rotational energy 1/2 w^T I w, in the body frame.
    const float qc[4] = {-b.q[0], -b.q[1], -b.q[2], b.q[3]};
    float wb[3];
    Rotate(qc, b.w, wb);
    const float* I = b.inertia;
    const float* O = b.inertiaOff;
    const float Iw[3] = {I[0] * wb[0] + O[0] * wb[1] + O[1] * wb[2], O[0] * wb[0] + I[1] * wb[1] + O[2] * wb[2],
                         O[1] * wb[0] + O[2] * wb[1] + I[2] * wb[2]};
    pose.rotationalEnergy = e.moving ? 0.5f * (wb[0] * Iw[0] + wb[1] * Iw[1] + wb[2] * Iw[2]) : 0.f;
    return Finite3(pose.com) && Finite3(pose.velocity) && Finite3(pose.angular) && std::isfinite(pose.rotationalEnergy);
}

// AI_NAV_FRACTURE_POSE_GATHER. A buffer that no frame can be reading: not
// pinned by the last frame that drew from these copies and not one of the
// last two resolved. Five buffers always leave one. It grows by doubling; the
// buffer it replaces is in no list in flight (its step was resolved and no
// frame reads it), so it is released at once.
int GpuDynamics::TakeRenderCopy(unsigned slots) {
    int pick = -1;
    for (int k = 0; k < kRenderCopies && pick < 0; ++k)
        if (k != pinned_[0] && k != pinned_[1] && k != latestRender_ && k != previousRender_) pick = k;
    if (pick < 0) return -1;
    RenderCopy& c = render_[pick];
    const unsigned need = std::max(1u, slots);
    if (c.capacity < need) {
        // Whole at once: new memory in the middle of a collapse held up every
        // queue of the GPU for some 50 ms.
        const unsigned grown = config_.bodies;
        c.buffer.Reset();
        c.capacity = 0;
        c.serial = 0;
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC rd{};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        rd.Width = sizeof(GpuBody) * std::uint64_t(grown);
        rd.Height = rd.DepthOrArraySize = rd.MipLevels = 1;
        rd.SampleDesc.Count = 1;
        rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (FAILED(rawDevice_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_COMMON, nullptr,
                                                        IID_PPV_ARGS(&c.buffer))))
            return -1;
        c.buffer->SetName(L"GpuDynamics.RenderBodies");
        c.capacity = grown;
    }
    return need <= c.capacity ? pick : -1;
}

GpuDynamics::RenderSource GpuDynamics::RenderBodies() {
    RenderSource r;
    r.sleepTime = solver_.Settings().sleepTime;
    pinned_[0] = pinned_[1] = -1;
    if (latestRender_ < 0) return r;
    const RenderCopy& a = render_[latestRender_];
    if (!a.buffer || !a.slots) return r;
    r.latest = a.buffer.Get();
    r.latestSerial = std::uint32_t(a.serial);
    r.latestCount = a.slots;
    pinned_[0] = latestRender_;
    if (previousRender_ >= 0) {
        const RenderCopy& b = render_[previousRender_];
        if (b.buffer && b.slots && b.serial < a.serial) {
            r.previous = b.buffer.Get();
            r.previousSerial = std::uint32_t(b.serial);
            r.previousCount = b.slots;
            pinned_[1] = previousRender_;
        }
    }
    return r;
}

bool GpuDynamics::Source(std::uint32_t id, BodySource& out) const {
    const auto it = byId_.find(id);
    if (it == byId_.end()) return false;
    const Entry& e = it->second;
    out.slot = e.slot;
    out.serial = std::uint32_t(e.serial);
    out.moving = e.moving;
    out.toPivot = {e.pivot[0] - e.comRest[0], e.pivot[1] - e.comRest[1], e.pivot[2] - e.comRest[2]};
    out.added = e.added;
    return true;
}

bool GpuDynamics::Read(std::uint32_t id, Fracture::RigidPose& pose) const {
    const auto it = byId_.find(id);
    return it != byId_.end() && PoseOf(it->second, pose);
}

bool GpuDynamics::ReadMany(const std::vector<std::uint32_t>& ids, std::vector<Fracture::RigidPose>& out) const {
    out.resize(ids.size());
    if (readVersion_ != entriesVersion_ || readIds_ != ids) {
        readEntries_.resize(ids.size());
        std::atomic<bool> all{true};
        Parallel(ids.size(), 1024, [&](size_t, size_t a, size_t b) {
            for (size_t k = a; k < b; ++k) {
                const auto it = byId_.find(ids[k]);
                if (it == byId_.end()) { all = false; return; }
                readEntries_[k] = &it->second;
            }
        });
        if (!all) { out.clear(); readIds_.clear(); readVersion_ = ~0ull; return false; }
        readIds_ = ids;
        readVersion_ = entriesVersion_;
    }
    Parallel(ids.size(), 1024, [&](size_t, size_t a, size_t b) { for (size_t k = a; k < b; ++k) PoseOf(*readEntries_[k], out[k]); });
    return true;
}

bool GpuDynamics::Reaction(std::uint32_t joint, V& onB) const {
    onB = {};
    const auto it = joints_.find(joint);
    if (it == joints_.end()) return false;
    if (it->second.handle < 0 || unsigned(it->second.handle) >= jointSnapshot_.size() || it->second.serial > resolvedSerial_)
        return true;   // not in a resolved step yet
    float f[3];
    // The impulse over the whole Step call (quanta ticks), as Jolt's one step of quanta * tick.
    GpuRigidSolver::Reaction(jointSnapshot_[it->second.handle], float(Fracture::Dynamics::tick) * float(resolvedQuanta_), f);
    onB = {f[0], f[1], f[2]};
    if (it->second.flipped) onB = onB * -1.f;
    return true;
}

bool GpuDynamics::Flight(std::uint32_t index, V& foot, V& speed, bool& supported) const {
    const auto it = actors_.find(index);
    if (it == actors_.end()) return false;
    const auto s = actorStart_.find(index);
    if (s != actorStart_.end() && s->second.serial > resolvedSerial_) {   // launched, not in a resolved step yet
        foot = s->second.foot; speed = s->second.speed; supported = false;
        return true;
    }
    if (it->second >= snapshot_.size()) return false;
    const GpuBody& b = snapshot_[it->second];
    foot = {b.x[0], b.x[1] - Fracture::Dynamics::actorHeight, b.x[2]};
    speed = {b.v[0], b.v[1], b.v[2]};
    supported = (b.shape[2] & BodySupported) != 0;
    return Finite3(foot) && Finite3(speed);
}

// AI_NAV_PHYSICS_GPU_TRACE
unsigned GpuDynamics::QueueTrace(V from, V direction, float length, V half, float minMass) {
    if (pendingTraces_.size() >= GpuRigidSolver::MaxTraces || !Finite3(from) || !Finite3(direction) || !Finite3(half) ||
        !std::isfinite(length) || length <= 0 || !std::isfinite(minMass) || half.x < 0 || half.y < 0 || half.z < 0)
        return ~0u;
    const float l = std::sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);
    if (l < 1e-5f) return ~0u;
    GpuRigidSolver::TraceQuery q{};
    q.from[0] = from.x; q.from[1] = from.y; q.from[2] = from.z;
    q.direction[0] = direction.x / l; q.direction[1] = direction.y / l; q.direction[2] = direction.z / l;
    q.length = length;
    // Fracture::Dynamics: a box of zero size is a ray; a thin box keeps 0.1 mm.
    const bool ray = half.x == 0 && half.y == 0 && half.z == 0;
    q.half[0] = ray ? 0.f : std::max(half.x, 1e-4f); q.half[1] = ray ? 0.f : std::max(half.y, 1e-4f); q.half[2] = ray ? 0.f : std::max(half.z, 1e-4f);
    q.minMass = minMass;
    pendingTraces_.push_back(q);
    return unsigned(pendingTraces_.size() - 1);
}

bool GpuDynamics::TraceResult(unsigned query, std::uint32_t& id, float& distance, V& normal) const {
    if (query >= traceHits_.size() || !traceHits_[query].hit) return false;
    id = traceHits_[query].id; distance = traceHits_[query].distance; normal = traceHits_[query].normal;
    return true;
}

void GpuDynamics::CommitEdits(ID3D12GraphicsCommandList* cmd) {
    if (terrainPending_) {
        if (!terrainSet_) {
            const float lower[3] = {grid_.lower.x, grid_.lower.y, grid_.lower.z};
            terrainSet_ = solver_.SetTerrain(cmd, grid_.heights.data(), grid_.nx, grid_.nz, lower, grid_.pitch);
        } else {
            ++serial_;
            solver_.UpdateTerrain(cmd, grid_.heights.data(), tx0_, tz0_, tx1_, tz1_, stamp_.data(), serial_);
        }
        terrainPending_ = false;
    }
    solver_.Commit(cmd);
}

void GpuDynamics::DecodeTraces(ID3D12Resource* readback, unsigned count) {
    traceHits_.assign(count, {});
    if (!count || !readback) return;
    void* words = nullptr;
    if (FAILED(readback->Map(0, nullptr, &words))) return;
    for (unsigned q = 0; q < count; ++q) {
        unsigned s; float d, n[3];
        if (!GpuRigidSolver::TraceHitOf(words, q, s, d, n)) continue;
        auto& h = traceHits_[q];
        h.hit = true; h.id = s < idOfSlot_.size() ? idOfSlot_[s] : 0u; h.distance = d; h.normal = {n[0], n[1], n[2]};
    }
    D3D12_RANGE none{0, 0};
    readback->Unmap(0, &none);
}

// A Trace that must answer now (Fracture::Dynamics::Trace is synchronous):
// apply the queued edits, run the queued queries on that state, no step.
void GpuDynamics::RecordTracesNow(ID3D12GraphicsCommandList* cmd) {
    if (!traceNow_) traceNow_ = Readback(std::uint64_t(GpuRigidSolver::TraceBytes) * GpuRigidSolver::MaxTraces);
    CommitEdits(cmd);
    solver_.RecordTraces(cmd, pendingTraces_.data(), unsigned(pendingTraces_.size()));
    traceNowCount_ = solver_.TraceCount();
    solver_.CopyTraces(cmd, traceNow_.Get(), 0);
    pendingTraces_.clear();
}

void GpuDynamics::ResolveTracesNow() {
    DecodeTraces(traceNow_.Get(), traceNowCount_);
    traceNowCount_ = 0;
}

// ---------------------------------------------------------------- CPU queries
// AI_NAV_PHYSICS_GPU_TRACE (CPU). physics_rigid.hlsl sweepBox in C++.
namespace {
constexpr unsigned kQueryBuckets = 1u << 14;
constexpr unsigned kQueryLevels = 3;
constexpr float kQueryRadius[kQueryLevels] = {2.f, 8.f, 32.f};   // largest bounding radius per level; cells are twice that
inline std::uint32_t QueryBucket(int x, int y, int z) {
    std::uint32_t h = std::uint32_t(x) * 73856093u ^ std::uint32_t(y) * 19349663u ^ std::uint32_t(z) * 83492791u;
    return h & (kQueryBuckets - 1u);
}
inline std::uint32_t QueryBucketAt(const float x[3], float cell) {
    return QueryBucket(int(std::floor(x[0] / cell)), int(std::floor(x[1] / cell)), int(std::floor(x[2] / cell)));
}
inline float Dot3(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
// Body axes (columns of the rotation) from a unit quaternion.
inline void Axes(const float q[4], float a[3][3]) {
    const float e[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (int k = 0; k < 3; ++k) Rotate(q, e[k], a[k]);
}
// A box of half extents hq moving by travel from 'from' against the oriented box
// (centre c, axes b, half extents hb): earliest contact 0 < t <= 1.
bool SweepBox(const float from[3], const float travel[3], const float hq[3], const float c[3], const float b[3][3], const float hb[3],
              float& t, float n[3]) {
    float enter = -1e30f, leave = 1e30f;
    float best[3] = {0, 0, 0};
    const float e[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    for (unsigned k = 0; k < 15; ++k) {
        float L[3];
        if (k < 3) { for (int i = 0; i < 3; ++i) L[i] = e[k][i]; }
        else if (k < 6) { for (int i = 0; i < 3; ++i) L[i] = b[k - 3][i]; }
        else {
            const float* u = e[(k - 6) % 3];
            const float* v = b[(k - 6) / 3];
            L[0] = u[1] * v[2] - u[2] * v[1]; L[1] = u[2] * v[0] - u[0] * v[2]; L[2] = u[0] * v[1] - u[1] * v[0];
        }
        const float ll = Dot3(L, L);
        if (ll < 1e-10f) continue;
        const float inv = 1.f / std::sqrt(ll);
        for (float& x : L) x *= inv;
        const float R = hq[0] * std::fabs(L[0]) + hq[1] * std::fabs(L[1]) + hq[2] * std::fabs(L[2]) +
                        hb[0] * std::fabs(Dot3(L, b[0])) + hb[1] * std::fabs(Dot3(L, b[1])) + hb[2] * std::fabs(Dot3(L, b[2]));
        const float d[3] = {c[0] - from[0], c[1] - from[1], c[2] - from[2]};
        const float s0 = Dot3(L, d), v = Dot3(L, travel);
        if (std::fabs(v) < 1e-9f) { if (std::fabs(s0) > R) return false; continue; }
        const float u1 = (s0 - R) / v, u2 = (s0 + R) / v;
        const float lo = std::min(u1, u2), hi = std::max(u1, u2);
        if (lo > enter) { enter = lo; best[0] = L[0]; best[1] = L[1]; best[2] = L[2]; }
        leave = std::min(leave, hi);
        if (enter > leave) return false;
    }
    if (!(enter > 0.f && enter <= 1.f)) return false;
    t = enter;
    const float s = Dot3(best, travel) > 0.f ? -1.f : 1.f;   // facing the caster
    for (int i = 0; i < 3; ++i) n[i] = best[i] * s;
    return true;
}
} // namespace

// Where the body of a slot is: at the snapshot, or as added when that is older.
bool GpuDynamics::QueryItemOf(std::uint32_t slot, QueryItem& it) const {
    const Entry* e = slotEntry_[slot];
    if (!e || !e->moving || e->shapes.empty()) return false;
    it = {0, {}, {}, e->radius, e};
    if (e->serial > resolvedSerial_ || slot >= snapshot_.size()) {
        it.x[0] = e->added.com.x; it.x[1] = e->added.com.y; it.x[2] = e->added.com.z;
        it.q[0] = e->added.rotation.x; it.q[1] = e->added.rotation.y; it.q[2] = e->added.rotation.z; it.q[3] = e->added.rotation.w;
    } else {
        const GpuBody& b = snapshot_[slot];
        for (int k = 0; k < 3; ++k) it.x[k] = b.x[k];
        for (int k = 0; k < 4; ++k) it.q[k] = b.q[k];
    }
    if (!std::isfinite(it.x[0] + it.x[1] + it.x[2])) return false;
    it.id = slot < idOfSlot_.size() ? idOfSlot_[slot] : 0u;
    return true;
}
void GpuDynamics::BuildQueryGrid() const {
    queryDirty_ = false;
    queryItems_.clear(); queryLarge_.clear(); queryPending_.clear();
    // Moving bodies (Jolt's moving layer; actors are not in byId_), at the snapshot or their added pose.
    for (std::uint32_t slot = 0; slot < slotEntry_.size(); ++slot) {
        QueryItem it;
        if (QueryItemOf(slot, it)) queryItems_.push_back(it);
    }
    // Levels by bounding radius, each a grid of cells four times the largest
    // radius it holds, one bucket per body by its centre (queries reach out by
    // that radius). Bodies larger than the top level are tested one by one.
    for (unsigned L = 0; L < kQueryLevels; ++L) queryStart_[L].assign(kQueryBuckets + 1, 0);
    std::vector<std::uint8_t> level(queryItems_.size(), 0xff);
    for (std::uint32_t k = 0; k < queryItems_.size(); ++k) {
        unsigned L = 0;
        while (L < kQueryLevels && queryItems_[k].radius > kQueryRadius[L]) ++L;
        if (L == kQueryLevels) { queryLarge_.push_back(k); continue; }
        level[k] = std::uint8_t(L);
        ++queryStart_[L][QueryBucketAt(queryItems_[k].x, kQueryRadius[L] * 2.f) + 1];
    }
    for (unsigned L = 0; L < kQueryLevels; ++L) {
        auto& start = queryStart_[L];
        for (unsigned b = 0; b < kQueryBuckets; ++b) start[b + 1] += start[b];
        queryList_[L].resize(start[kQueryBuckets]);
    }
    std::vector<std::uint32_t> cursor[kQueryLevels];
    for (unsigned L = 0; L < kQueryLevels; ++L) cursor[L].assign(queryStart_[L].begin(), queryStart_[L].end() - 1);
    for (std::uint32_t k = 0; k < queryItems_.size(); ++k) {
        const unsigned L = level[k];
        if (L == 0xff) continue;
        queryList_[L][cursor[L][QueryBucketAt(queryItems_[k].x, kQueryRadius[L] * 2.f)]++] = k;
    }
    queryStamp_.assign(queryItems_.size(), 0);
    queryVisit_ = 0;
}

bool GpuDynamics::TraceSnapshot(V from, V direction, float length, V half, float minMass, std::uint32_t& id, float& distance,
                                V& normal) const {
    if (!Finite3(from) || !Finite3(direction) || !Finite3(half) || !(length > 0) || !std::isfinite(minMass)) return false;
    const float dl = std::sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);
    if (dl < 1e-5f) return false;
    if (queryDirty_) { queryDirty_ = false; queryAsked_ = 0; queryBuilt_ = false; }
    const bool ray = half.x == 0 && half.y == 0 && half.z == 0;
    const float hq[3] = {ray ? 0.f : std::max(half.x, 1e-4f), ray ? 0.f : std::max(half.y, 1e-4f), ray ? 0.f : std::max(half.z, 1e-4f)};
    const float o[3] = {from.x, from.y, from.z};
    const float dir[3] = {direction.x / dl, direction.y / dl, direction.z / dl};
    const float travel[3] = {dir[0] * length, dir[1] * length, dir[2] * length};
    const float reach = std::sqrt(hq[0] * hq[0] + hq[1] * hq[1] + hq[2] * hq[2]);
    struct Best { float t = 2.f, n[3] = {0, 0, 0}; std::uint32_t id = 0, slot = ~0u; };
    auto meet = [&](const QueryItem& it, Best& best) {
        if (it.e->mass * 1.000001f < minMass) return;   // Fracture MovingFilter
        // Bounding sphere against the swept segment first.
        const float m[3] = {it.x[0] - o[0], it.x[1] - o[1], it.x[2] - o[2]};
        const float u = std::clamp(Dot3(m, travel) / std::max(Dot3(travel, travel), 1e-12f), 0.f, 1.f);
        const float cp[3] = {o[0] + travel[0] * u - it.x[0], o[1] + travel[1] * u - it.x[1], o[2] + travel[2] * u - it.x[2]};
        const float rr = it.radius + reach;
        if (Dot3(cp, cp) > rr * rr) return;
        float axes[3][3];
        Axes(it.q, axes);
        for (const auto& s : it.e->shapes) {
            if (s.center[3] == 1.f) continue;   // capsules (actors) are not traced
            float c[3];
            Rotate(it.q, s.center, c);
            for (int i = 0; i < 3; ++i) c[i] += it.x[i];
            float t, n[3];
            if (!SweepBox(o, travel, hq, c, axes, s.half, t, n)) continue;
            if (t < best.t || (t == best.t && it.e->slot < best.slot)) {
                best.t = t; best.id = it.id; best.slot = it.e->slot;
                for (int i = 0; i < 3; ++i) best.n[i] = n[i];
            }
        }
    };
    // The camera and the aim ask two or three things of a snapshot. For those a
    // look at every body, in lanes, costs a fraction of sorting them all into
    // the grid, which is worth it from the eighth question on (a volley).
    if (!queryBuilt_ && ++queryAsked_ <= 8u) {
        Best bests[64];
        Parallel(slotEntry_.size(), 1024, [&](size_t lane, size_t first, size_t last) {
            QueryItem it;
            for (size_t k = first; k < last; ++k) if (QueryItemOf(std::uint32_t(k), it)) meet(it, bests[lane]);
        });
        Best best;
        for (const Best& b : bests) if (b.t < best.t || (b.t == best.t && b.slot < best.slot)) best = b;
        if (best.t > 1.f) return false;
        id = best.id; distance = best.t * length; normal = {best.n[0], best.n[1], best.n[2]};
        return true;
    }
    if (!queryBuilt_) { BuildQueryGrid(); queryBuilt_ = true; }
    if (++queryVisit_ == 0) { std::fill(queryStamp_.begin(), queryStamp_.end(), 0u); queryVisit_ = 1; }
    Best best;
    auto test = [&](std::uint32_t k) {
        if (queryStamp_[k] == queryVisit_) return;
        queryStamp_[k] = queryVisit_;
        meet(queryItems_[k], best);
    };
    for (std::uint32_t k : queryLarge_) test(k);
    // Each level: walk its cells along the segment (3D DDA), with the
    // neighbours that the query box and the level's largest radius reach.
    for (unsigned L = 0; L < kQueryLevels; ++L) {
        if (queryList_[L].empty()) continue;
        const float cell = kQueryRadius[L] * 2.f;
        const int pad = int(std::ceil((reach + kQueryRadius[L]) / cell));
        int c[3], step[3];
        float tMax[3], tDelta[3];
        for (int i = 0; i < 3; ++i) {
            c[i] = int(std::floor(o[i] / cell));
            step[i] = dir[i] > 0 ? 1 : (dir[i] < 0 ? -1 : 0);
            const float edge = (float(c[i]) + (step[i] > 0 ? 1.f : 0.f)) * cell;
            tMax[i] = step[i] ? (edge - o[i]) / dir[i] : 1e30f;
            tDelta[i] = step[i] ? cell / std::fabs(dir[i]) : 1e30f;
        }
        const auto& start = queryStart_[L];
        const auto& list = queryList_[L];
        float along = 0.f;
        for (int guard = 0; guard < 4096 && along <= length + cell; ++guard) {
            // A hit closer than this cell's entry, beyond what can reach back, cannot be improved.
            if (best.t <= 1.f && along > best.t * length + reach + kQueryRadius[L] + cell) break;
            for (int dz = -pad; dz <= pad; ++dz) for (int dy = -pad; dy <= pad; ++dy) for (int dx = -pad; dx <= pad; ++dx) {
                const std::uint32_t bucket = QueryBucket(c[0] + dx, c[1] + dy, c[2] + dz);
                for (std::uint32_t at = start[bucket]; at < start[bucket + 1]; ++at) test(list[at]);
            }
            const int a = tMax[0] < tMax[1] ? (tMax[0] < tMax[2] ? 0 : 2) : (tMax[1] < tMax[2] ? 1 : 2);
            along = tMax[a];
            c[a] += step[a];
            tMax[a] += tDelta[a];
        }
    }
    if (best.t > 1.f) return false;
    id = best.id; distance = best.t * length; normal = {best.n[0], best.n[1], best.n[2]};
    return true;
}
} // namespace Phys
