#pragma once

#include "CharacterBodyContact.h"

#include <array>
#include <cstddef>
#include <optional>

namespace CharacterDrivenContact {

enum class BatchState { Ready, Unresolved, Budget, InvalidInput };
struct Proposal { std::size_t bodyIndex; CharacterBodyContact::Point end; };
template<std::size_t MaxMoves> struct Batch {
	std::array<Proposal,MaxMoves> moves{};
	std::size_t count=0;
	std::size_t rejectedRoot=0;
	BatchState state=BatchState::Ready;
};

// A proposal, never a position write. The caller owns the single fixed-step
// snapshot and publication. It also owns the mover's contact manifold and
// the character motor's real sweep, support and endpoint policy.
//
// RootAttempts(body, tryDelta) and PeerAttempts(source, peer, delta, tryDelta)
// enumerate moves in their preferred order and stop when tryDelta succeeds.
// PlanEnd(index, delta) returns an already validated world endpoint or null.
// PairClear sees both proposed endpoints, including a linked moving body.
template<std::size_t MaxBodies,std::size_t MaxMoves,class ReadBody,class RootAttempts,
	class PeerAttempts,class PlanEnd,class PairClear>
constexpr Batch<MaxMoves> PlanBatch(std::size_t bodyCount,const std::size_t* roots,std::size_t rootCount,
	unsigned queryBudget,ReadBody&& readBody,RootAttempts&& rootAttempts,PeerAttempts&& peerAttempts,
	PlanEnd&& planEnd,PairClear&& pairClear) {
	Batch<MaxMoves> out{};
	if (bodyCount>MaxBodies || rootCount>bodyCount || (rootCount && !roots)) {
		out.state=BatchState::InvalidInput;
		return out;
	}
	for (std::size_t i=0;i<rootCount;++i) if (roots[i]>=bodyCount) {
		out.state=BatchState::InvalidInput;
		return out;
	}
	constexpr std::size_t noMove=MaxMoves;
	std::array<std::size_t,MaxBodies> slot{};
	for (auto& value:slot) value=noMove;
	bool exhausted=false;
	const auto rollback=[&](std::size_t mark) {
		while (out.count>mark) slot[out.moves[--out.count].bodyIndex]=noMove;
	};
	struct RemainingPairs {
		std::size_t nextPeer,parent;
		CharacterBodyContact::Point delta;
	};
	std::array<RemainingPairs,MaxMoves> scans{};
	std::size_t furthestRoot=0;
	const auto solve=[&](auto&& self,std::size_t rootCursor,std::size_t remaining,
		std::size_t index,std::optional<std::size_t> source,CharacterBodyContact::Point inherited)->bool {
		if (index!=MaxBodies) {
			if (out.count==MaxMoves) { exhausted=true; return false; }
			const auto tryDelta=[&](CharacterBodyContact::Point delta)->bool {
				if (!queryBudget || out.count==MaxMoves) { exhausted=true; return false; }
				--queryBudget;
				const auto endpoint=planEnd(index,delta);
				if (!endpoint) return false;
				const auto mark=out.count;
				slot[index]=out.count;
				out.moves[out.count++]={index,*endpoint};
				scans[mark]={0,remaining,delta};
				if (self(self,rootCursor,mark,MaxBodies,std::nullopt,{})) return true;
				rollback(mark);
				return false;
			};
			return source ? peerAttempts(*source,index,inherited,tryDelta) : rootAttempts(index,tryDelta);
		}
		// Keep each proposal provisional until its remaining peers and all
		// later roots admit the same batch. A child's alternative resumes the
		// parent's scan where it stopped, rather than rescanning prior pairs.
		for (auto at=remaining;at!=noMove;at=scans[at].parent) {
			auto& scan=scans[at];
			const auto& move=out.moves[at];
			auto pushing=readBody(move.bodyIndex);
			pushing.end=move.end;
			for (std::size_t j=scan.nextPeer;j<bodyCount;++j) {
				if (j==move.bodyIndex) continue;
				auto peer=readBody(j);
				if (slot[j]!=noMove) peer.end=out.moves[slot[j]].end;
				if (pairClear(pushing,peer)) continue;
				if (slot[j]!=noMove) return false;
				const auto prior=scan.nextPeer;
				scan.nextPeer=j+1;
				const bool result=self(self,rootCursor,at,j,move.bodyIndex,scan.delta);
				scan.nextPeer=prior;
				return result;
			}
		}
		while (rootCursor<rootCount && slot[roots[rootCursor]]!=noMove) ++rootCursor;
		if (rootCursor==rootCount) return true;
		if (rootCursor>furthestRoot) furthestRoot=rootCursor;
		return self(self,rootCursor+1,noMove,roots[rootCursor],std::nullopt,{});
	};
	if (!solve(solve,0,noMove,MaxBodies,std::nullopt,{})) {
		rollback(0);
		out.rejectedRoot=roots[furthestRoot];
		out.state=exhausted ? BatchState::Budget : BatchState::Unresolved;
	}
	return out;
}
}
