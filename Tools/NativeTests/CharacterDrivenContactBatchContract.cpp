#include "../../CharacterDrivenContactBatch.h"

// Compile-time assertions of the batching contract, not an engine scenario.
// Poses are ordinal tokens and the motor is a callback that can fail. No wall,
// support, geometry, or vehicle runtime is simulated by these assertions.
namespace {
using CharacterBodyContact::Body;
using CharacterBodyContact::Point;
using CharacterDrivenContact::BatchState;

constexpr auto Read=[](std::size_t i) { return Body{{},{},0.f,0.f,static_cast<uint32_t>(i)}; };
constexpr auto One=[](std::size_t,const auto& accept) { return accept({1.f,0.f,0.f}); };
constexpr auto Transfer=[](std::size_t,std::size_t,Point delta,const auto& accept) { return accept(delta); };
constexpr auto Same=[](std::size_t,Point d) { return std::optional<Point>{d}; };
constexpr auto NoLinks=[](const Body&,const Body&) { return true; };
constexpr auto Chain=[](const Body& a,const Body& b) {
	const bool neighbours=a.id+1u==b.id || b.id+1u==a.id;
	return !neighbours || a.end.x==b.end.x;
};

constexpr bool RejectingLastLinkedActorRollsBackEveryMove() {
	constexpr std::size_t root[]{0};
	const auto denyLast=[](std::size_t n,Point d)->std::optional<Point> {
		if (n==2) return {};
		return d;
	};
	const auto rejected=CharacterDrivenContact::PlanBatch<3,3>(3,root,1,12,Read,One,Transfer,denyLast,Chain);
	const auto accepted=CharacterDrivenContact::PlanBatch<3,3>(3,root,1,12,Read,One,Transfer,Same,Chain);
	return rejected.state==BatchState::Unresolved && rejected.count==0 && rejected.rejectedRoot==0 &&
		accepted.state==BatchState::Ready && accepted.count==3 && accepted.moves[0].bodyIndex==0 &&
		accepted.moves[1].bodyIndex==1 && accepted.moves[2].bodyIndex==2;
}

constexpr bool LateRootDiscardsEarlierSuccessfulBatch() {
	constexpr std::size_t roots[]{0,2};
	const auto denyLast=[](std::size_t n,Point d)->std::optional<Point> {
		if (n==2) return {};
		return d;
	};
	const auto result=CharacterDrivenContact::PlanBatch<3,3>(3,roots,2,12,Read,One,Transfer,denyLast,NoLinks);
	return result.state==BatchState::Unresolved && result.count==0 && result.rejectedRoot==2;
}

constexpr bool AlternativeDoesNotKeepRolledBackPeerEndpoint() {
	constexpr std::size_t root[]{0};
	const auto two=[](std::size_t,const auto& accept) { return accept({1.f,0.f,0.f}) || accept({2.f,0.f,0.f}); };
	const auto acceptOther=[](std::size_t n,Point d)->std::optional<Point> {
		if (n==2 && d.x==1.f) return {};
		return d;
	};
	const auto result=CharacterDrivenContact::PlanBatch<3,3>(3,root,1,12,Read,two,Transfer,acceptOther,Chain);
	return result.state==BatchState::Ready && result.count==3 && result.moves[0].end.x==2.f &&
		result.moves[1].end.x==2.f && result.moves[2].end.x==2.f;
}

constexpr bool BudgetNeverPublishesAndIsNotAContactRejection() {
	constexpr std::size_t root[]{0};
	const auto capacity=CharacterDrivenContact::PlanBatch<3,2>(3,root,1,12,Read,One,Transfer,Same,Chain);
	const auto queries=CharacterDrivenContact::PlanBatch<3,3>(3,root,1,2,Read,One,Transfer,Same,Chain);
	const auto noRoots=CharacterDrivenContact::PlanBatch<3,3>(3,nullptr,0,0,Read,One,Transfer,Same,Chain);
	constexpr std::size_t invalid[]{3};
	const auto bad=CharacterDrivenContact::PlanBatch<3,3>(3,invalid,1,12,Read,One,Transfer,Same,Chain);
	return capacity.state==BatchState::Budget && capacity.count==0 && queries.state==BatchState::Budget && queries.count==0 &&
		noRoots.state==BatchState::Ready && noRoots.count==0 && bad.state==BatchState::InvalidInput && bad.count==0;
}

constexpr auto TwoForFirst=[](std::size_t i,const auto& accept) {
	return accept({1.f,0.f,0.f}) || (i==0 && accept({2.f,0.f,0.f}));
};
constexpr auto SharedShoulder=[](const Body& a,const Body& b) {
	return a.end.x==0.f || b.end.x==0.f || a.end.x!=b.end.x;
};
constexpr bool LaterRootCanReconsiderEarlierShoulder() {
	constexpr std::size_t roots[]{0,1};
	const auto result=CharacterDrivenContact::PlanBatch<2,2>(2,roots,2,4,Read,TwoForFirst,Transfer,Same,SharedShoulder);
	const auto tooFew=CharacterDrivenContact::PlanBatch<2,2>(2,roots,2,3,Read,TwoForFirst,Transfer,Same,SharedShoulder);
	return result.state==BatchState::Ready && result.count==2 && result.moves[0].end.x==2.f &&
		result.moves[1].end.x==1.f && tooFew.state==BatchState::Budget && tooFew.count==0;
}

constexpr bool LaterPeerCanReconsiderEarlierShoulder() {
	constexpr std::size_t roots[]{0};
	const auto root=[](std::size_t,const auto& accept) { return accept({3.f,0.f,0.f}); };
	const auto peer=[](std::size_t,std::size_t i,Point,const auto& accept) {
		return accept({1.f,0.f,0.f}) || (i==1 && accept({2.f,0.f,0.f}));
	};
	const auto clear=[](const Body& a,const Body& b) {
		if (a.id==0) return b.end.x!=0.f;
		if (b.id==0) return a.end.x!=0.f;
		return SharedShoulder(a,b);
	};
	const auto result=CharacterDrivenContact::PlanBatch<3,3>(3,roots,1,5,Read,root,peer,Same,clear);
	return result.state==BatchState::Ready && result.count==3 && result.moves[0].end.x==3.f &&
		result.moves[1].end.x==2.f && result.moves[2].end.x==1.f;
}

static_assert(RejectingLastLinkedActorRollsBackEveryMove());
static_assert(LateRootDiscardsEarlierSuccessfulBatch());
static_assert(AlternativeDoesNotKeepRolledBackPeerEndpoint());
static_assert(BudgetNeverPublishesAndIsNotAContactRejection());
static_assert(LaterRootCanReconsiderEarlierShoulder());
static_assert(LaterPeerCanReconsiderEarlierShoulder());
}
