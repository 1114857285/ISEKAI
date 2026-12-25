#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

namespace IsekaiHighridgeWardFeedback {

enum class Street : std::uint8_t { West, East, Rear };
using StreetMask=std::uint8_t;
inline constexpr std::array<Street,3> kStreets{{Street::West,Street::East,Street::Rear}};
constexpr StreetMask Bit(Street street) {
	const auto index=static_cast<unsigned>(street);
	return index<kStreets.size() ? static_cast<StreetMask>(1u<<index) : 0;
}

// Consumes attributed combat receipts, not AI instructions or occupancy.
struct Hit {
	std::uint64_t visit=0, sequence=0;
	std::optional<Street> street;
	bool directImpact=false, contact=false, opposingRoster=false;
	float before=0.f,after=0.f;
};

class Report {
public:
	static constexpr float Seconds=5.f;
	void Begin(std::uint64_t visit,std::uint64_t cursor) { visit_=visit; cursor_=cursor; remaining_={}; }
	bool Observe(const Hit& hit) {
		if (!visit_ || hit.visit!=visit_ || hit.sequence<=cursor_) return false;
		cursor_=hit.sequence;
		if (!hit.street || !Bit(*hit.street) || !hit.directImpact || !hit.contact || !hit.opposingRoster ||
			!std::isfinite(hit.before) || !std::isfinite(hit.after) || !(hit.after>=0.f && hit.after<hit.before)) return false;
		remaining_[static_cast<unsigned>(*hit.street)]=Seconds;
		return true;
	}
	void Advance(float dt) {
		if (!std::isfinite(dt) || !(dt>0.f)) return;
		for (auto& remaining:remaining_) remaining=remaining>dt ? remaining-dt : 0.f;
	}
	StreetMask Read(std::uint64_t visit,bool playerInWard) const {
		StreetMask out=0;
		if (visit_ && visit_==visit && playerInWard)
			for (const auto street:kStreets) if (remaining_[static_cast<unsigned>(street)]>0.f) out|=Bit(street);
		return out;
	}
private:
	std::uint64_t visit_=0,cursor_=0;
	std::array<float,kStreets.size()> remaining_{};
};

template<class Choose>
constexpr auto Title(Choose choose) { return choose("近期巷战","RECENT CONTACT","直近の交戦"); }

template<class Choose>
constexpr auto Name(Street street,Choose choose) {
	switch (street) {
	case Street::West: return choose("西巷","WEST LANE","西の路地");
	case Street::East: return choose("东巷","EAST LANE","東の路地");
	case Street::Rear: return choose("后院","REAR YARD","奥の中庭");
	}
	return choose("","","");
}

} // namespace IsekaiHighridgeWardFeedback
