#include "../../CompanionFollowupMotion.h"

#include <cstdio>
#include <limits>

int main() {
	using namespace isekai::companion;
	int cases = 0, failed = 0;
	const auto check = [&](int actual, int expected, const char* label) {
		++cases;
		if (actual == expected) return;
		std::fprintf(stderr, "%s: expected %d, got %d\n", label, expected, actual);
		++failed;
	};
	FollowupWindow window{};
	check(FollowupMotionFrame(window, 0.f), -1, "ordinary idle has no insert");
	window.Offer(true);
	check(FollowupMotionFrame(window, 0.f), -1, "opening has no insert");
	window.Call(true);
	check(FollowupMotionFrame(window, 0.f), -1, "waiting for the old shot is not drawing");
	window.Draw(3);
	check(FollowupMotionFrame(window, -1.f), -1, "missing aligned action does not render");
	check(FollowupMotionFrame(window, std::numeric_limits<float>::quiet_NaN()), -1, "invalid pose progress");
	check(FollowupMotionFrame(window, 1.01f), -1, "beyond the actual draw window");
	for (int i = 0; i < 4; ++i)
		check(FollowupMotionFrame(window, i / 3.f), i, "normalized draw matches exact authored row");
	window.Release(3, 19, 1.75f);
	for (int i = 0; i < 4; ++i) {
		check(FollowupMotionFrame(window, -1.f), i + 4, "release row follows actual creation time");
		window.Tick(.10f);
	}
	check(FollowupMotionFrame(window, -1.f), -1, "don't keep replaying the released arrow during flight");
	window.Hit(3, 19);
	check(FollowupMotionFrame(window, -1.f), -1, "late damage never plays a new release insert");
	window = {};
	window.Offer(true);
	window.Call(true);
	window.Draw(4);
	window.Release(4, 20, 1.75f);
	window.Tick(.10f);
	window.Hit(4, 20);
	check(FollowupMotionFrame(window, -1.f), 5, "early impact preserves the actual current recoil tile");
	window = {};
	window.Offer(true);
	window.Call(true);
	window.Draw(5);
	window.Release(5, 21, 1.75f);
	window.Miss(5, 21);
	check(FollowupMotionFrame(window, -1.f), -1, "miss clears the insert");
	window = {};
	window.phase = FollowupPhase::Released;
	window.releaseCue = FollowupWindow::kCueSeconds;
	check(FollowupMotionFrame(window, -1.f), -1, "no unowned projectile proof");
	std::printf("Companion presentation frames: %d/%d passed (offline)\n", cases - failed, cases);
	return failed ? 1 : 0;
}
