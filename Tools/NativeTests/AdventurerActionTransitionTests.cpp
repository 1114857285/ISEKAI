#include "../../AdventurerActionTransition.h"

#include <cstdio>
#include <limits>

namespace {
using isekai::adventurer::ActionBlendEdge;
using isekai::adventurer::BlendActionEdges;
using isekai::adventurer::PrepareHeldGuardWeight;

int count = 0, failures = 0;
void Check(bool ok, const char* message) {
	++count;
	if (!ok) {
		std::fprintf(stderr, "FAIL: %s\n", message);
		++failures;
	}
}
}

int main() {
	for (float startup : {.46f, .74f, .06f}) {
		constexpr float active = .08f;
		for (float recovery : {.03f, .33f}) {
			const float end = startup + active, duration = end + recovery;
			const float enter = (std::min)(.10f, .5f * startup);
			const auto first = BlendActionEdges(0.f, duration, startup, active);
			Check(first.edge == ActionBlendEdge::Enter && first.stanceWeight == 1.f, "entry starts exactly from stance");
			Check(BlendActionEdges(enter, duration, startup, active).stanceWeight == 0.f, "entry finishes at exact action");
			Check(std::fabs(BlendActionEdges(enter * .5f, duration, startup, active).stanceWeight - .5f) < 1.e-5f,
				"entry midpoint blends both complete poses");
			for (int tick = 0; tick <= 60; ++tick) {
				const float t = tick == 60 ? end : startup + active * static_cast<float>(tick) / 60.f;
				const auto pose = BlendActionEdges(t, duration, startup, active);
				Check(pose.edge == ActionBlendEdge::None && pose.stanceWeight == 0.f, "release/contact pose is byte-path unchanged");
			}
			const auto finish = BlendActionEdges(duration, duration, startup, active);
			Check(finish.edge == ActionBlendEdge::Recover && std::fabs(finish.stanceWeight - 1.f) < 1.e-5f,
				"last recovery phase reaches identical stance");
			const auto recover = BlendActionEdges(duration - (std::min)(recovery,.12f) * .5f, duration, startup, active);
			Check(recover.edge == ActionBlendEdge::Recover && std::fabs(recover.stanceWeight - .5f) < 1.e-5f,
				"short recovery aligns without borrowing from contact");
		}
	}
	const float nan = std::numeric_limits<float>::quiet_NaN();
	Check(BlendActionEdges(nan, 1.f, .2f, .1f).edge == ActionBlendEdge::None, "invalid action clock rejected");
	Check(BlendActionEdges(.1f, .2f, .12f, .1f).edge == ActionBlendEdge::None, "invalid active window rejected");
	Check(BlendActionEdges(.05f, .2f, 0.f, .1f).edge == ActionBlendEdge::None, "zero startup cannot be blended");
	constexpr float contactEnd=.38f, raise=.46f, cancelEnd=.70f, duration=.84f;
	for (int i=0;i<=100;++i) {
		const float t=contactEnd * static_cast<float>(i) / 100.f;
		Check(PrepareHeldGuardWeight(t,duration,contactEnd,raise,cancelEnd,true,true,false)==0.f,
			"held guard never changes the pose inside the active sweep");
	}
	constexpr float after=.42f;
	Check(std::abs(PrepareHeldGuardWeight(after,duration,contactEnd,raise,cancelEnd,true,true,false)-.5f)<1e-5f,
		"constant handoff progresses through its real post-contact time");
	Check(PrepareHeldGuardWeight(after,duration,contactEnd,raise,cancelEnd,false,true,false)==0.f,
		"a lingering or unapplied contact owns the original pose");
	Check(PrepareHeldGuardWeight(after,duration,contactEnd,raise,cancelEnd,true,false,false)==0.f,
		"guard release or unusable shield cancels the visual approach");
	Check(PrepareHeldGuardWeight(after,duration,contactEnd,raise,cancelEnd,true,true,true)==0.f,
		"queued attack or dodge keeps the guard approach out of the way");
	Check(PrepareHeldGuardWeight(raise,duration,contactEnd,raise,cancelEnd,true,true,false)==1.f,
		"guard target is reached without postponing its legal raise");
	Check(PrepareHeldGuardWeight(28.f/60.f,duration,contactEnd,raise,cancelEnd,true,true,false)==1.f,
		"the first fixed tick beyond 0.46s does not revert the prepared pose");
	Check(PrepareHeldGuardWeight(.71f,duration,contactEnd,raise,cancelEnd,true,true,false)==0.f,
		"only hold a prepared pose while the existing cancel window remains open");
	Check(PrepareHeldGuardWeight(nan,duration,contactEnd,raise,cancelEnd,true,true,false)==0.f &&
		PrepareHeldGuardWeight(after,duration,contactEnd,contactEnd,cancelEnd,true,true,false)==0.f,
		"invalid or degenerate windows fail closed");
	std::printf("Adventurer action transition: %d/%d passed\n", count - failures, count);
	return failures ? 1 : 0;
}
