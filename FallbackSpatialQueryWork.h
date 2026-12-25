#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace FallbackSpatialQueryWork {
using Point=std::array<float,3>;
// A vertical support ray supplies a literal unit vector. Preserve its input
// components (including zero signs); angled and invalid rays use the old path.
inline constexpr bool IsExactDownwardUnit(Point d) {
	return d[0]==0.f && d[1]==-1.f && d[2]==0.f;
}
struct Query {
	double minimum[3]{};
	double maximum[3]{};
	float queryHalf[3]{};
	bool finite=false;
};
inline bool Finite(Point p) {
	return std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]);
}
inline Query Bounds(Point start,Point end,Point half) {
	Query out{};
	out.finite=Finite(start) && Finite(end) && Finite(half) && half[0]>=0.f && half[1]>=0.f && half[2]>=0.f;
	if (!out.finite) return out;
	for (std::size_t a=0;a<3;++a) {
		const double s=start[a],e=end[a],h=half[a];
		const double pad=8.0*std::numeric_limits<float>::epsilon()*(std::fabs(s)+std::fabs(e)+h+1.0);
		out.minimum[a]=(std::min)(s,e)-h-pad;
		out.maximum[a]=(std::max)(s,e)+h+pad;
		out.queryHalf[a]=half[a];
	}
	return out;
}

// A published body does not change until the next scene submission. Reuse
// the *same* double bounds and rounding pad for every sweep. Keep the exact
// legacy overflow check outside the ordinary finite scene range.
struct SweepBodyBroadBounds {
	static constexpr float RegularLimit=(std::numeric_limits<float>::max)()*.25f;
	double low[3]{},high[3]{};
	bool finite=false,regular=false;
	static SweepBodyBroadBounds Prepare(Point center,Point half) {
		SweepBodyBroadBounds result;
		result.finite=Finite(center)&&Finite(half);
		if (!result.finite) return result;
		result.regular=true;
		for (std::size_t axis=0;axis<3;++axis) {
			const double c=center[axis],h=half[axis];
			const double padding=8.0*std::numeric_limits<float>::epsilon()*(std::fabs(c)+std::fabs(h)+1.0);
			result.low[axis]=c-h-padding;
			result.high[axis]=c+h+padding;
			result.regular&=std::fabs(c)<=RegularLimit && std::fabs(h)<=RegularLimit;
		}
		return result;
	}
	bool MayTouch(const Query& query,Point center,Point half) const {
		if (!finite || !query.finite) return true;
		if (!regular || query.queryHalf[0]>RegularLimit || query.queryHalf[1]>RegularLimit || query.queryHalf[2]>RegularLimit) {
			for (std::size_t axis=0;axis<3;++axis) {
				const float expanded=half[axis]+query.queryHalf[axis];
				if (!std::isfinite(center[axis]-expanded) || !std::isfinite(center[axis]+expanded)) return true;
			}
		}
		for (std::size_t axis=0;axis<3;++axis)
			if (query.maximum[axis]<low[axis] || query.minimum[axis]>high[axis]) return false;
		return true;
	}
};

// Members never move after publication. Keep consecutive submission ordinals,
// preserving first-hit and same-distance ties; an invalid range fails open.
class OrderedBodyBlocks {
	static constexpr std::size_t Width=8;
	static constexpr std::size_t GroupWidth=4;
	static constexpr unsigned IndexedRoleCount=8;
	using RoleMask=std::uint32_t;
	static constexpr RoleMask IndexedRoles=(1u<<IndexedRoleCount)-1u;
	struct RoleBlock { std::size_t block=0; std::uint8_t slots=0; };
	struct Block {
		double low[3]{},high[3]{},outerExtent[3]{};
		RoleMask roles=0;
		bool initialized=false, usable=true;
		void Add(Point center,Point half) {
			if (!usable) return;
			if (!Finite(center) || !Finite(half) || half[0]<0.f || half[1]<0.f || half[2]<0.f) {
				usable=false;
				return;
			}
			for (std::size_t a=0;a<3;++a) {
				const double c=center[a],h=half[a];
				const double abs=std::fabs(c)+h;
				const double pad=8.0*std::numeric_limits<float>::epsilon()*(abs+1.0);
				const double lo=c-h-pad,hi=c+h+pad;
				low[a]=initialized ? (std::min)(low[a],lo) : lo;
				high[a]=initialized ? (std::max)(high[a],hi) : hi;
				outerExtent[a]=initialized ? (std::max)(outerExtent[a],abs) : abs;
			}
			initialized=true;
		}
		void Merge(const Block& child) {
			if (!usable) return;
			if (!child.usable || !child.initialized) { usable=false; return; }
			for (std::size_t a=0;a<3;++a) {
				low[a]=initialized ? (std::min)(low[a],child.low[a]) : child.low[a];
				high[a]=initialized ? (std::max)(high[a],child.high[a]) : child.high[a];
				outerExtent[a]=initialized ? (std::max)(outerExtent[a],child.outerExtent[a]) : child.outerExtent[a];
			}
			initialized=true;
		}
		bool MayTouch(const Query& query) const {
			if (!query.finite || !usable || !initialized) return true;
			// Legacy float expanded bounds may overflow. Do not remove those
			// candidates before the same existing narrow phase can see them.
			constexpr double floatLimit=static_cast<double>((std::numeric_limits<float>::max)())*
				(1.0-8.0*std::numeric_limits<float>::epsilon());
			for (std::size_t a=0;a<3;++a)
				if (outerExtent[a]+query.queryHalf[a]>=floatLimit) return true;
			for (std::size_t a=0;a<3;++a)
				if (query.maximum[a]<low[a] || query.minimum[a]>high[a]) return false;
			return true;
		}
	};
	struct RoleList {
		std::vector<RoleBlock> entries;
		std::vector<Block> groups;
	};
public:
	struct Work {
		std::size_t eligibleBlocks=0,groupTests=0,leafTests=0,candidates=0;
	};
	explicit OrderedBodyBlocks(RoleMask frequentRoleUnion=0) : frequentRoleUnion_(frequentRoleUnion) {}

	void Clear() {
		blocks_.clear();
		for (auto& list:byRole_) { list.entries.clear(); list.groups.clear(); }
		union_.entries.clear(); union_.groups.clear();
		count_=0;
	}
	// A collider has one role bit (or zero if its current role is invalid).
	// Recording original ordinals avoids reordering equal-distance hits.
	void Add(Point center,Point half,RoleMask role) {
		if (count_%Width==0) blocks_.emplace_back();
		auto& block=blocks_.back();
		block.Add(center,half);
		block.roles|=role;
		const auto ordinalBlock=blocks_.size()-1;
		if (role&frequentRoleUnion_) {
			TrackRole(union_,ordinalBlock);
		}
		for (RoleMask unindexed=role&IndexedRoles;unindexed;unindexed&=unindexed-1u) {
			TrackRole(byRole_[BitIndex(unindexed&(~unindexed+1u))],ordinalBlock);
		}
		++count_;
		// Only full original blocks may contribute to a group. A later body
		// can widen a partial block even if it has a different collision role.
		if (count_%Width==0) {
			if (block.roles&frequentRoleUnion_) SealGroup(union_);
			for (RoleMask bits=block.roles&IndexedRoles;bits;bits&=bits-1u)
				SealGroup(byRole_[BitIndex(bits&(~bits+1u))]);
		}
	}
	template<typename Visitor>
	void ForEach(const Query& query,std::size_t bodyCount,RoleMask eligibleRoles,Visitor&& visit,Work* work=nullptr,
		bool useGroups=true) const {
		if (!eligibleRoles) return;
		// For small tables or a differently sized submission use the original
		// dense order. The broad phase cannot decide whether a body really hits.
		if (bodyCount<32 || bodyCount!=count_) {
			if (work) work->candidates+=bodyCount;
			for (std::size_t i=0;i<bodyCount;++i) visit(i);
			return;
		}
		if (eligibleRoles==frequentRoleUnion_) {
			// Keep even the original coarse block bounds and fail-open path.
			// The saved slots are only those the exact role filter allowed.
			VisitRole(union_,query,visit,work,useGroups);
			return;
		}
		if ((eligibleRoles&IndexedRoles)==eligibleRoles && !(eligibleRoles&(eligibleRoles-1u))) {
			VisitRole(byRole_[BitIndex(eligibleRoles)],query,visit,work,useGroups);
			return;
		}
		for (std::size_t block=0;block<blocks_.size();++block) {
			if (!(blocks_[block].roles&eligibleRoles)) continue;
			if (work) { ++work->eligibleBlocks; ++work->leafTests; }
			if (!blocks_[block].MayTouch(query)) continue;
			const auto begin=block*Width;
			if (work) work->candidates+=(std::min)(begin+Width,bodyCount)-begin;
			for (std::size_t i=begin;i<(std::min)(begin+Width,bodyCount);++i) visit(i);
		}
	}
private:
	void TrackRole(RoleList& list,std::size_t block) const {
		if (list.entries.empty() || list.entries.back().block!=block) list.entries.push_back({block,0});
		list.entries.back().slots|=static_cast<std::uint8_t>(1u<<(count_%Width));
	}
	void SealGroup(RoleList& list) const {
		const auto end=list.entries.size();
		if (end!=(list.groups.size()+1u)*GroupWidth) return;
		auto& group=list.groups.emplace_back();
		for (auto index=end-GroupWidth;index<end;++index) group.Merge(blocks_[list.entries[index].block]);
	}
	template<typename Visitor>
	void VisitRole(const RoleList& list,const Query& query,Visitor& visit,Work* work,bool useGroups) const {
		if (work) work->eligibleBlocks+=list.entries.size();
		const auto leaf=[&](RoleBlock entry) {
			if (work) ++work->leafTests;
			if (!blocks_[entry.block].MayTouch(query)) return;
			for (unsigned slots=entry.slots;slots;slots&=slots-1u) {
				if (work) ++work->candidates;
				visit(entry.block*Width+BitIndex(slots&(~slots+1u)));
			}
		};
		std::size_t i=0;
		if (useGroups && list.groups.size()>=2u) {
			for (const auto& group:list.groups) {
				const auto end=i+GroupWidth;
				if (work) ++work->groupTests;
				if (group.MayTouch(query)) for (;i<end;++i) leaf(list.entries[i]);
				else i=end;
			}
		}
		for (;i<list.entries.size();++i) leaf(list.entries[i]);
	}
	static unsigned BitIndex(RoleMask singleBit) {
		unsigned index=0;
		for (;singleBit>1u;singleBit>>=1u) ++index;
		return index;
	}
	std::vector<Block> blocks_;
	std::array<RoleList,IndexedRoleCount> byRole_{};
	RoleList union_;
	RoleMask frequentRoleUnion_=0;
	std::size_t count_=0;
};

class HeightColumn {
public:
	HeightColumn(float directionX,float directionZ,bool enabled) :
		vertical_(enabled && directionX==0.f && directionZ==0.f) {}
	template<typename Reader>
	bool Sample(Reader&& read,float x,float z,float& value) {
		if (!vertical_) return read(x,z,value);
		if (!read_) {
			valid_=read(x,z,value_);
			read_=true;
		}
		if (valid_) value=value_;
		return valid_;
	}
private:
	bool vertical_=false,read_=false,valid_=false;
	float value_=0;
};

// A positive initial penetration preempts every swept hit, regardless of
// which body appears first. Strict comparisons keep the old submission-order
// tie behavior when scanning both tests over one ordered candidate list.
class SweepFirstContact {
public:
	bool TryInitial(float depth) {
		if (!(depth<initialDepth_)) return false;
		initialDepth_=depth;
		initial_=true;
		return true;
	}
	bool HasInitial() const { return initial_; }
	bool TryTravel(float distance) {
		if (initial_ || !(distance<travelDistance_)) return false;
		travelDistance_=distance;
		return true;
	}
	float InitialDepth() const { return initialDepth_; }
	float TravelDistance() const { return travelDistance_; }
private:
	static constexpr float Unset=(std::numeric_limits<float>::max)();
	float initialDepth_=Unset,travelDistance_=Unset;
	bool initial_=false;
};
}
