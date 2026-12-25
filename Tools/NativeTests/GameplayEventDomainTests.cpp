#include "../../GameplayEventDomain.h"

#include <cstdlib>
#include <iostream>
#include <vector>

static void Require(bool passed, const char* description) {
	if (!passed) {
		std::cerr << "FAIL: " << description << '\n';
		std::exit(1);
	}
}

int main() {
	using Domain = EcsGameplayEventDomain;
	EcsGameplayEventScope live;
	Require(AllowsCampaignGameplay(live.Domain()), "new world is campaign");
	Require(!live.TryBegin(Domain::Campaign), "campaign is not a practice owner");
	Require(!live.End(Domain::Campaign), "campaign is not a practice cleanup owner");
	const Domain beforeVisit = live.Domain();

	Require(!live.TryBegin(Domain::CloudbreakPractice), "castle requires a real visit id");
	Require(!live.TryBegin(Domain::CompanionPractice,7), "companion practice is not a castle visit");
	Require(live.TryBegin(Domain::CloudbreakPractice,7), "Cloudbreak entry owns events");
	const Domain staging = live.Domain();
	Require(live.Visit()==7, "the source stamps the current visit");
	Require(!live.TryBegin(Domain::CloudbreakPractice,8), "duplicate entry cannot replace current owner");
	Require(!live.TryBegin(Domain::CompanionPractice), "second practice cannot overlap");
	Require(!live.End(Domain::CompanionPractice), "companion cleanup cannot end siege");
	Require(!live.End(Domain::CloudbreakPractice,8), "another castle visit cannot release this scope");
	const Domain abortedMountCleanup = live.Domain();
	Require(live.End(Domain::CloudbreakPractice,7), "failed siege mount can close its scope");
	Require(AllowsCampaignGameplay(live.Domain()) && live.Visit()==0, "failed mount does not poison next campaign event");

	std::vector<Domain> lateReader;
	for (unsigned i = 0; i < 64; ++i) {
		const Domain owner = i % 2 == 0 ? Domain::CloudbreakPractice : Domain::CompanionPractice;
		const std::uint64_t visit = owner==Domain::CloudbreakPractice ? i+10 : 0;
		Require(live.TryBegin(owner,visit), "rematch opens a fresh practice scope");
		Require(live.Visit()==visit, "new visit follows the new owner");
		lateReader.push_back(live.Domain()); // staged event
		lateReader.push_back(live.Domain()); // result/teardown before release
		Require(live.End(owner,visit), "return releases that scope");
		lateReader.push_back(live.Domain()); // next campaign event
	}
	Require(AllowsCampaignGameplay(beforeVisit), "an earlier campaign event is not marked retroactively");
	Require(!AllowsCampaignGameplay(staging), "aborted staged event is still practice after returning");
	Require(!AllowsCampaignGameplay(abortedMountCleanup), "aborted teardown still belongs to practice");
	for (std::size_t i = 0; i < lateReader.size(); ++i) {
		Require(AllowsCampaignGameplay(lateReader[i]) == (i % 3 == 2),
			"late playback of many rounds never counts as campaign");
	}
	Require(live.TryBegin(Domain::CloudbreakPractice,100), "scope active before world reset");
	const Domain oldWorldEvent = live.Domain();
	live = {};
	Require(AllowsCampaignGameplay(live.Domain()) && live.Visit()==0, "cleared world starts in campaign");
	Require(!AllowsCampaignGameplay(oldWorldEvent), "a copied event is not relabelled by clear");
	std::cout << "Gameplay event domains: exclusive entry, abort, 64 rematches and delayed replay, world reset passed.\n";
}
