#include "../../CubeRigImpactClips.h"
#include "../../CubeRigLibraryPlayback.h"

#include <array>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <string_view>

namespace {
using Set = CubeRigV2AnimationSet;
using Side = isekai::character::ImpactSide;
using isekai::character::AuthoredDefeatClip;
using namespace CubeRigAnimation;
unsigned checks = 0;
void Check(bool ok, const char* reason) {
	++checks;
	if (!ok) { std::cerr << "FAIL: " << reason << '\n'; std::exit(1); }
}

void MeasureClip(const char* path, Side source) {
	CubeRigClipV2Asset clip{};
	std::ifstream in(path);
	Check(in && ReadCubeRigClipV2(clip, in) && !clip.looping, "defeat clip exists and plays once");
	const auto index = CubeRigNodeIndex(CubeRigNodeId::Root);
	const auto& root = clip.tracks[index].keys;
	Check(root.size() > 2, "original authored Root travel is staged");
	const float dx = root.back().position.x - root.front().position.x;
	const float dz = root.back().position.z - root.front().position.z;
	const float opposite = source == Side::Front ? -dz : source == Side::Back ? dz :
		source == Side::Left ? dx : -dx;
	const float cross = source == Side::Front || source == Side::Back ? std::abs(dx) : std::abs(dz);
	Check(opposite > cross && opposite > .5f, "baked character falls away from the confirmed source");
	const auto& bind = FindCubeRigNodeSpec(CubeRigNodeId::Root)->restLocalPosition;
	for (float progress : { 0.f, .2f, .4f, .6f, .8f, 1.f }) {
		CubeRigV1Pose pose{};
		Check(SampleCubeRigClipV2Pose(clip, progress * clip.duration, true, pose,
			CubeRigClipSampling::Playback::Once) && EvaluateCubeRigV1ModelPose(pose),
			"one-shot asset can evaluate as a CubeRig body");
		Check(pose.local[index].position.x == bind.x && pose.local[index].position.z == bind.z,
			"authored direction cannot displace the gameplay root");
	}
}
}

int main() {
	constexpr std::array staff{Set::Mage, Set::Priest, Set::FrostInvoker, Set::ReedPriest};
	std::map<std::string_view, Side> selected;
	const auto verify = [&](Set set, Side source) {
		const std::string_view a = AuthoredDefeatClip(set, source, 0);
		Check(a == AuthoredDefeatClip(set, source, 1) && a == AuthoredDefeatClip(set, source, 3),
			"confirmed direction must outrank seed");
		const auto [it, added] = selected.emplace(a, source);
		Check(added || it->second == source, "shared assets cannot describe opposing directions");
	};
	for (auto set : {Set::SwordShield, Set::GreatSword, Set::Archer}) {
		verify(set, Side::Front);
		verify(set, Side::Back);
		for (unsigned seed = 0; seed < 4; ++seed) {
			const std::string_view unknown = AuthoredDefeatClip(set, Side::Unknown, seed);
			Check(unknown == AuthoredDefeatClip(set, Side::Left, seed) &&
				unknown == AuthoredDefeatClip(set, Side::Right, seed),
				"without a matching lateral asset, retain the original fallback");
			const Side original = (seed % 2u == (set == Set::Archer ? 0u : 1u)) ? Side::Back : Side::Front;
			Check(unknown == AuthoredDefeatClip(set, original, 0), "unknown source must keep the old clip parity");
			Check(std::string_view(AuthoredDefeatClip(Set::Ambient, Side::Front, seed)) ==
				AuthoredDefeatClip(Set::SwordShield, Side::Unknown, seed), "ambient fallback does not inherit weapon direction");
		}
	}
	for (const auto set : staff) {
		for (auto side : { Side::Front, Side::Back, Side::Left, Side::Right }) verify(set, side);
		Check(std::string_view(AuthoredDefeatClip(set, Side::Unknown, 0)) ==
			AuthoredDefeatClip(set, Side::Back, 0) &&
			std::string_view(AuthoredDefeatClip(set, Side::Unknown, 1)) ==
			AuthoredDefeatClip(set, Side::Front, 0), "staff fall parity must be unchanged without a direction");
	}
	for (auto set : { Set::HandAxe, Set::Husk })
		for (auto side : { Side::Unknown, Side::Front, Side::Back, Side::Left, Side::Right })
			Check(std::string_view(AuthoredDefeatClip(set, side, 3)) ==
				AuthoredDefeatClip(Set::Archer, Side::Front, 0), "keep the proven fallback for a family without a complete take");
	Check(selected.size() == 10, "retargeting coverage must include ten distinct cooked assets");
	for (const auto& [path, side] : selected) MeasureClip(path.data(), side);
	for (auto side : { Side::Left, Side::Right }) {
		const char* path = AuthoredDefeatClip(Set::Mage, side, 0);
		CubeRigClipV2Asset clip{};
		std::ifstream in(path);
		CubeRigLibrary::DetailClip detail{};
		Check(in && ReadCubeRigClipV2(clip, in) && CubeRigLibrary::ReadMatchingDetail(path, clip.duration, detail),
			"both newly used staff falls ship matched finger and toe tracks");
	}
	std::cout << checks << " defeat-direction asset and root-isolation checks passed; no scene executed.\n";
}
