#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

namespace IsekaiCastleBattle {

enum class WorksAsset : std::uint8_t { Ram, Arc, WestLadder, EastLadder, Bolt, Gate, WestWall, DefenseArc, Count };
inline constexpr auto kWorksAssets = static_cast<std::size_t>(WorksAsset::Count);
inline constexpr std::array<const char*, kWorksAssets> kWorksKeys{
	"ram", "cinder", "west_ladder", "east_ladder", "bolt", "gate", "west_wall", "defense_arc" };

struct WorksEntityKey { std::uint32_t id=0, generation=0; };
struct WorksDamage {
	std::uint64_t sequence=0, targetVisit=0;
	WorksEntityKey target{};
	bool nativeDamage=false, contact=false, healthDelta=false;
	float before=0, after=0, amount=0;
};

struct WorksHit { WorksAsset asset; bool firstLoss; };

// Presentation is a reader of the native commit, never a second durability
// authority. The fixture Visit owns this object and resets it on every entry.
class WorksFeedback {
public:
	void Begin(std::uint64_t visit, std::uint64_t cursor) {
		*this = {};
		visit_ = visit;
		cursor_ = cursor;
	}
	std::uint64_t Cursor() const { return cursor_; }
	bool AdvanceCursor(std::uint64_t sequence) {
		if (!visit_ || sequence <= cursor_) return false;
		cursor_ = sequence;
		return true;
	}
	std::optional<WorksHit> Observe(const WorksDamage& hit,
		const std::array<WorksEntityKey, kWorksAssets>& assets) {
		if (!AdvanceCursor(hit.sequence) || hit.targetVisit != visit_ || !hit.target.id ||
			!hit.nativeDamage || !hit.contact || !hit.healthDelta || !std::isfinite(hit.before) ||
			!std::isfinite(hit.after) || !std::isfinite(hit.amount) || hit.after < 0.f ||
			hit.before <= hit.after || hit.amount != hit.before - hit.after) return std::nullopt;
		for (std::size_t i=0; i<assets.size(); ++i) {
			if (assets[i].id != hit.target.id || assets[i].generation != hit.target.generation) continue;
			const auto bit=static_cast<std::uint8_t>(1u<<i);
			if ((lost_ & bit) != 0) return std::nullopt;
			const auto asset=static_cast<WorksAsset>(i);
			const bool loss=hit.after==0.f;
			if (loss) {
				lost_ |= bit;
				// Gate and masonry have their own physical route feedback. A zero
				// durability receipt by itself never claims either route is open.
				if (asset != WorksAsset::Gate && asset != WorksAsset::WestWall) {
					recent_ |= bit;
					remaining_ = 3.5f;
					latest_ = asset;
				}
			}
			return WorksHit{asset,loss};
		}
		return std::nullopt;
	}
	void Tick(float dt) {
		if (remaining_ <= 0.f || !std::isfinite(dt) || dt <= 0.f) return;
		remaining_ -= dt;
		if (remaining_ <= 0.f) { recent_ = 0; latest_ = WorksAsset::Count; }
	}
	unsigned RecentLosses() const {
		unsigned count=0;
		for (unsigned bits=recent_; bits; bits>>=1) count += (bits & 1u);
		return count;
	}
	WorksAsset LatestLoss() const { return latest_; }
	unsigned LossMask() const { return lost_; }

private:
	std::uint64_t visit_=0, cursor_=0;
	std::uint8_t lost_=0, recent_=0;
	float remaining_=0;
	WorksAsset latest_=WorksAsset::Count;
};
}
