#pragma once

// Optional round-local budget. A default quiver leaves the original release
// path unrestricted; it does not imply inventory or persisted equipment.
class CombatArrowQuiver {
public:
	constexpr CombatArrowQuiver() = default;
	explicit constexpr CombatArrowQuiver(unsigned capacity) : capacity_(capacity), remaining_(capacity) {}
	constexpr bool Limited() const { return capacity_ != 0; }
	constexpr bool HasArrow() const { return !Limited() || remaining_ != 0; }
	constexpr unsigned Capacity() const { return capacity_; }
	constexpr unsigned Remaining() const { return remaining_; }

	// Call only at the authoritative projectile creation boundary, never on
	// aim, cancellation, hit or miss. The release latch belongs to the actor.
	constexpr bool CommitRelease(bool alreadyReleased) {
		if (alreadyReleased || !HasArrow()) return false;
		if (Limited()) --remaining_;
		return true;
	}

	// The owning station supplies its finite inventory only after validating
	// the actor's position, reservation and collection. Unlimited legacy
	// quivers neither consume a station's stock nor become finite here.
	constexpr unsigned TakeFrom(unsigned& stock,unsigned maximum) {
		if (!Limited()) return 0;
		unsigned amount=capacity_-remaining_;
		if (amount>stock) amount=stock;
		if (amount>maximum) amount=maximum;
		remaining_+=amount;
		stock-=amount;
		return amount;
	}

private:
	unsigned capacity_ = 0;
	unsigned remaining_ = 0;
};
