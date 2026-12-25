#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <limits>

// Bounded visibility work for a deployed sentry. Probe the nearest target
// first, then rotate through other eligible targets on each refresh. Distance
// alone never reserves the ranged action; TestClear owns the live sight query.
namespace StationaryRangedAcquisition {
inline constexpr std::size_t kNoCandidate = (std::numeric_limits<std::size_t>::max)();
inline constexpr std::size_t kAlternateProbes = 5;
inline constexpr std::size_t kMaxProbes = 1 + kAlternateProbes;
inline constexpr float kNoPreference=(std::numeric_limits<float>::infinity)();

struct FocusVolume {
	float x=0.f,y=0.f,z=0.f,radius=0.f,halfHeight=0.f;
	bool Enabled() const { return radius>0.f && halfHeight>0.f; }
	float Score(float px,float py,float pz) const {
		if (!Enabled() || !(std::abs(py-y)<=halfHeight)) return kNoPreference;
		const float dx=px-x,dz=pz-z,sq=dx*dx+dz*dz;
		return sq<=radius*radius ? sq : kNoPreference;
	}
};

class Scan {
public:
	Scan(std::size_t count, std::size_t cursor, float attackRangeMeters)
		: count_(count), cursor_(count ? cursor % count : 0),
		  rangeSq_(attackRangeMeters > 0.f ? attackRangeMeters*attackRangeMeters : 0.f) {}

	void Consider(std::size_t ordinal, float distanceSq, float preference=kNoPreference) {
		if (ordinal >= count_ || !std::isfinite(rangeSq_) || rangeSq_ <= 0.f ||
			!std::isfinite(distanceSq) || distanceSq < 0.f || distanceSq > rangeSq_) return;
		if (distanceSq < nearestSq_ || (distanceSq == nearestSq_ && ordinal < nearest_)) {
			nearest_ = ordinal;
			nearestSq_ = distanceSq;
		}
		if (std::isfinite(preference) && preference>=0.f) {
			for (std::size_t i=0;i<preferred_.size();++i) {
				if (preference>preferredScore_[i] || (preference==preferredScore_[i] && ordinal>=preferred_[i])) continue;
				for (std::size_t j=preferred_.size()-1;j>i;--j) {
					preferred_[j]=preferred_[j-1]; preferredScore_[j]=preferredScore_[j-1];
				}
				preferred_[i]=ordinal; preferredScore_[i]=preference;
				break;
			}
		}
		const auto order = RingOrder(ordinal);
		for (std::size_t i = 0; i < alternates_.size(); ++i) {
			if (alternates_[i] != kNoCandidate && order >= RingOrder(alternates_[i])) continue;
			for (std::size_t j = alternates_.size() - 1; j > i; --j) alternates_[j] = alternates_[j-1];
			alternates_[i] = ordinal;
			break;
		}
	}

	template<class TestClear>
	std::size_t Select(std::size_t& nextCursor, TestClear&& clear) const {
		if (nearest_ == kNoCandidate) return kNoCandidate;
		std::array<std::size_t,kMaxProbes> tried{};
		std::size_t count=0;
		const auto test=[&](std::size_t ordinal) {
			if (ordinal==kNoCandidate || count==tried.size()) return false;
			for (std::size_t i=0;i<count;++i) if (tried[i]==ordinal) return false;
			tried[count++]=ordinal;
			return clear(ordinal);
		};
		for (const auto ordinal:preferred_) if (test(ordinal)) return ordinal;
		if (test(nearest_)) return nearest_;
		for (const auto ordinal : alternates_) {
			if (ordinal == kNoCandidate || count==tried.size()) break;
			nextCursor = ordinal+1 == count_ ? 0 : ordinal+1;
			if (test(ordinal)) return ordinal;
		}
		return kNoCandidate;
	}

private:
	std::size_t RingOrder(std::size_t ordinal) const {
		return ordinal >= cursor_ ? ordinal-cursor_ : count_-cursor_+ordinal;
	}
	std::size_t count_ = 0, cursor_ = 0, nearest_ = kNoCandidate;
	float rangeSq_ = 0.f, nearestSq_ = (std::numeric_limits<float>::max)();
	std::array<std::size_t,2> preferred_{kNoCandidate,kNoCandidate};
	std::array<float,2> preferredScore_{kNoPreference,kNoPreference};
	std::array<std::size_t, kAlternateProbes> alternates_{
		kNoCandidate, kNoCandidate, kNoCandidate, kNoCandidate, kNoCandidate };
};
}
