#include "../../CompanionFollowup.h"

#include <cassert>
#include <cmath>
#include <cstring>

int main() {
	using namespace isekai::performance;
	using Director = isekai::companion::SwordPairPerformance;
	const Binding accepted{5,9,27,{2,1},{130,9},{131,2}};
	auto wrongLease = accepted;
	++wrongLease.partner.generation;
	Director take;
	assert(!take.BeginTake({}));
	assert(take.BeginTake(accepted));
	take.Tick(.09f);
	const auto ready = take.sequence.Sample(accepted, take.age, 0.f, 0.f, 0.f);
	assert(ready.take && ready.lead.clip && !ready.partner.clip && ready.lead.weight > 0.f);
	assert(!take.BeginTake(accepted) && take.age == ready.seconds);
	assert(!take.sequence.Sample(wrongLease,take.age,1.f,1.f,1.f).take);
	assert(!take.sequence.Mark(Marker::PartnerReleased,accepted.partner,.09f,11));
	assert(!take.sequence.Mark(Marker::PartnerDrawing,wrongLease.partner,.09f,11));
	assert(take.sequence.Mark(Marker::PartnerDrawing,accepted.partner,.09f,11));
	assert(!take.sequence.Mark(Marker::PartnerDrawing,accepted.partner,.20f,11));
	assert(take.sequence.Mark(Marker::LeadCommitted,accepted.lead,.18f,14));
	take.Tick(.41f);
	const auto paired = take.sequence.Sample(accepted,take.age,.45f,.42f,.34f);
	assert(paired.binding.Matches(accepted) && paired.seconds == take.age);
	assert(paired.lead.actionSerial == 14 && paired.partner.actionSerial == 11);
	assert(std::strcmp(paired.lead.body,"SwordShieldLight") == 0 && std::strcmp(paired.partner.body,"BowDraw") == 0);
	assert(std::fabs(paired.lead.seconds-.32f)<.0001f && std::fabs(paired.partner.seconds-.41f)<.0001f);
	assert(!take.sequence.Mark(Marker::PartnerReleased,accepted.partner,.52f,12));
	assert(!take.sequence.Mark(Marker::PartnerReleased,accepted.partner,.08f,11));
	assert(take.sequence.Mark(Marker::PartnerReleased,accepted.partner,.52f,11));
	take.Tick(.15f);
	const auto airborne = take.sequence.Sample(accepted,take.age,.45f,.42f,.34f);
	assert(std::strcmp(airborne.partner.body,"BowRelease") == 0);
	assert(std::fabs(airborne.partner.seconds-.13f)<.0001f);
	take = {};
	assert(!take.sequence.Sample(accepted,.65f,1.f,1.f,1.f).take);
	++wrongLease.visit;
	assert(take.BeginTake(wrongLease) && !take.sequence.Sample(accepted,0.f,1.f,1.f,1.f).take);

	// Pure presentation is an alternative consumer of a fresh major
	// opening, not an arrow, damage, or forced outcome.
	using isekai::companion::FollowupWindow;
	using isekai::companion::FollowupTier;
	using isekai::companion::FollowupPhase;
	FollowupWindow major{};
	assert(major.Offer(true,FollowupTier::Combo) && !major.TakeForScriptedPresentation());
	assert(major.Call(true) && major.TakeForScriptedPresentation());
	assert(major.phase == FollowupPhase::None && !major.ReadyToDraw() && !major.TakeForScriptedPresentation());
	assert(!major.playerHit && !major.companionHit && !major.projectileSerial);
	assert(major.Offer(true,FollowupTier::Combo) && major.Call(true) && major.Draw(31));
	assert(!major.TakeForScriptedPresentation());
	FollowupWindow small{};
	assert(small.Offer(true,FollowupTier::Followup) && small.Call(true));
	assert(!small.TakeForScriptedPresentation() && small.ReadyToDraw());
}
