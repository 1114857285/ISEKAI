#pragma once

#include <cstdint>
#include <cstdio>
#include <cstring>

// Observes the original CPU launch write only. These rows are never inputs to
// the device transaction or a substitute for its independent result/fence.
namespace LegionNativeProjectileLaunchWitness {
enum class Path : std::uint32_t { Direct, Splash };
struct Key {
    std::uint64_t creation;
    std::uint32_t projectile, projectileGeneration, owner, ownerGeneration, target, targetGeneration, kind, actionSerial;
    Path path;
};
struct Vector { float x, y, z; };
template<class V> inline Vector From(const V& v) noexcept { return {v.x, v.y, v.z}; }
struct State {
    Vector center, targetRoot, sourceVelocity, launchVelocity, ragdollVelocity;
    float damageArgument, health, launchGroundY, launchAirTime, launchTime, landingRecovery, spinSpeed, mobilityTime, hitStun;
    float actionMoveDistance, actionMoveTime, actionMoveLock, ragdollImpact;
    std::uint32_t startingLaunch, combatAlive, targetRole, mobilityState, hasAction, action, actionSerial, ragdollActive, ragdollPose;
};

inline unsigned Bits(float value) noexcept {
    std::uint32_t bits;
    static_assert(sizeof bits == sizeof value);
    std::memcpy(&bits, &value, sizeof bits);
    return static_cast<unsigned>(bits);
}

class Step {
public:
    static constexpr unsigned MaxRows = 128u;
    Step(bool admitted, std::uint64_t visit, std::uint64_t step, std::uint32_t phase, std::uint32_t revision) noexcept
        : active_(admitted && visit && step && phase), visit_(visit), step_(step), phase_(phase), revision_(revision) {}
    bool WantsRow() const noexcept { return active_ && rows_ < MaxRows; }
    void Omit() noexcept { if (active_) ++dropped_; }

    void Record(const Key& key, const State& s) noexcept {
        if (!WantsRow() || !key.creation || !key.projectile || !key.projectileGeneration || !key.owner ||
            !key.ownerGeneration || !key.target || !key.targetGeneration) { Omit(); return; }
        // All floats are binary32 bit patterns, not rounded decimals.
        std::printf("[LegionProjectileNativeLaunch] visit=%llu step=%llu phase=%u revision=%u seq=%u"
            " creation=%llu projectile=%u projectileGen=%u owner=%u ownerGen=%u target=%u targetGen=%u kind=%u sourceActionSerial=%u path=%s"
            " damageBits=%08x healthBits=%08x combatAlive=%u targetRole=%u starting=%u center=(%08x,%08x,%08x) targetRoot=(%08x,%08x,%08x)"
            " sourceVelocity=(%08x,%08x,%08x) launchVelocity=(%08x,%08x,%08x) ground=%08x air=%08x time=%08x landing=%08x spin=%08x"
            " mobilityState=%u mobilityTime=%08x hitStun=%08x hasAction=%u action=%u actionSerial=%u"
            " committedDistance=%08x committedTime=%08x moveLock=%08x ragdollActive=%u ragdollPose=%u ragdollVelocity=(%08x,%08x,%08x) ragdollImpact=%08x\n",
            static_cast<unsigned long long>(visit_), static_cast<unsigned long long>(step_), phase_, revision_, ++rows_,
            static_cast<unsigned long long>(key.creation), key.projectile, key.projectileGeneration, key.owner, key.ownerGeneration,
            key.target, key.targetGeneration, key.kind, key.actionSerial, key.path == Path::Direct ? "direct" : "splash",
            Bits(s.damageArgument), Bits(s.health), s.combatAlive, s.targetRole, s.startingLaunch,
            Bits(s.center.x), Bits(s.center.y), Bits(s.center.z), Bits(s.targetRoot.x), Bits(s.targetRoot.y), Bits(s.targetRoot.z),
            Bits(s.sourceVelocity.x), Bits(s.sourceVelocity.y), Bits(s.sourceVelocity.z),
            Bits(s.launchVelocity.x), Bits(s.launchVelocity.y), Bits(s.launchVelocity.z), Bits(s.launchGroundY), Bits(s.launchAirTime),
            Bits(s.launchTime), Bits(s.landingRecovery), Bits(s.spinSpeed), s.mobilityState, Bits(s.mobilityTime), Bits(s.hitStun),
            s.hasAction, s.action, s.actionSerial, Bits(s.actionMoveDistance), Bits(s.actionMoveTime), Bits(s.actionMoveLock),
            s.ragdollActive, s.ragdollPose, Bits(s.ragdollVelocity.x), Bits(s.ragdollVelocity.y), Bits(s.ragdollVelocity.z), Bits(s.ragdollImpact));
    }

    void Finish(std::uint32_t sealedRevision) const noexcept {
        if (!active_) return;
        std::printf("[LegionProjectileNativeLaunchEnd] visit=%llu step=%llu phase=%u revision=%u sealedRevision=%u rows=%u dropped=%u\n",
            static_cast<unsigned long long>(visit_), static_cast<unsigned long long>(step_), phase_, revision_, sealedRevision, rows_, dropped_);
    }
private:
    bool active_;
    std::uint64_t visit_, step_;
    std::uint32_t phase_, revision_;
    unsigned rows_ = 0, dropped_ = 0;
};
}
