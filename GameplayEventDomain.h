#pragma once

#include <cstdint>

// Immutable provenance on an emitted event, not the mode of its reader.
enum class EcsGameplayEventDomain : std::uint8_t {
	Campaign,
	CompanionPractice,
	CloudbreakPractice,
};

constexpr bool AllowsCampaignGameplay(EcsGameplayEventDomain domain) {
	return domain == EcsGameplayEventDomain::Campaign;
}

// One authoritative battle owns a world at a time. Only the owning mode can
// end publication; already-emitted events retain their original domain.
class EcsGameplayEventScope {
public:
	constexpr EcsGameplayEventDomain Domain() const { return mDomain; }
	constexpr std::uint64_t Visit() const { return mVisit; }

	constexpr bool TryBegin(EcsGameplayEventDomain domain, std::uint64_t visit = 0) {
		if (!AllowsCampaignGameplay(mDomain) || AllowsCampaignGameplay(domain) ||
			(domain == EcsGameplayEventDomain::CloudbreakPractice) != (visit != 0)) return false;
		mDomain = domain;
		mVisit = visit;
		return true;
	}

	constexpr bool End(EcsGameplayEventDomain owner, std::uint64_t visit = 0) {
		if (AllowsCampaignGameplay(owner) || mDomain != owner || mVisit != visit) return false;
		mDomain = EcsGameplayEventDomain::Campaign;
		mVisit = 0;
		return true;
	}

private:
	EcsGameplayEventDomain mDomain = EcsGameplayEventDomain::Campaign;
	std::uint64_t mVisit = 0;
};
