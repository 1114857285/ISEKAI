#include "../../AdventurerDodgePresentation.h"

#include <array>
#include <cstdio>
#include <limits>

int main() {
	using namespace DirectX;
	using isekai::adventurer::DodgePresentationRotation;
	const auto actor = XMMatrixRotationY(.37f);
	const auto anchor = XMVectorSet(12.f, 2.f, -9.f, 1.f);
	const auto same = [](FXMVECTOR a, FXMVECTOR b) {
		return XMVectorGetX(XMVector3LengthSq(a - b)) < 1.e-8f;
	};
	int checks = 0, failures = 0;
	const auto check = [&](bool ok, const char* description) {
		++checks;
		if (!ok) { ++failures; std::fprintf(stderr, "FAIL: %s\n", description); }
	};
	const auto pose = [&](const XMFLOAT3& travel, float time) {
		return DodgePresentationRotation(actor, travel, time, .02f, .30f, .40f);
	};
	for (int direction = 0; direction < 8; ++direction) {
		const auto expected = (actor * XMMatrixRotationY(XM_PIDIV4 * static_cast<float>(direction))).r[2];
		XMFLOAT3 travel;
		XMStoreFloat3(&travel, expected);
		check(same(pose(travel, 0.f).r[2], actor.r[2]), "entry starts at actor heading");
		for (float time : std::array<float, 4>{.02f, .10f, .22f, .30f}) {
			const auto moving = pose(travel, time);
			check(same(moving.r[2], expected), "root follows committed eight-way world travel");
			check(same((moving * XMMatrixTranslationFromVector(anchor)).r[3], anchor), "reorientation keeps native position");
		}
		check(same(pose(travel, .40f).r[2], actor.r[2]), "root returns by cancel window");
		check(same(pose(travel, .48f).r[2], actor.r[2]), "same facing exits into next action");
	}
	const XMFLOAT3 invalid{std::numeric_limits<float>::quiet_NaN(), 0.f, 0.f};
	check(same(pose({}, .1f).r[2], actor.r[2]), "zero direction keeps facing");
	check(same(pose(invalid, .1f).r[2], actor.r[2]), "invalid direction keeps facing");
	check(same(pose({1.f, 0.f, 0.f}, invalid.x).r[2], actor.r[2]), "invalid time keeps facing");
	std::printf("Adventurer dodge presentation: %d/%d passed\n", checks - failures, checks);
	return failures ? 1 : 0;
}
