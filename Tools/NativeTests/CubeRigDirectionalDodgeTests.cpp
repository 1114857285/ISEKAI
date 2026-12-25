#include "../../CubeRigDodgeClips.h"
#include "../../CombatMotionTiming.h"
#include "../../CubeRigLibraryPlayback.h"

#include <array>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <string_view>

namespace {
unsigned checks = 0;
void Check(bool pass, const char* message) {
	++checks;
	if (!pass) { std::cerr << message << '\n'; std::exit(1); }
}
}

int main() {
	using Dir = EcsDodgeDirection8;
	using Role = CubeRigV2AnimationSet;
	using namespace isekai::character;
	using namespace CubeRigAnimation;
	const std::array<std::string_view, 8> byOctant{
		"Dodge.Back", "Dodge.Back", "Dodge.Left", "Dodge.Forward",
		"Dodge.Forward", "Dodge.Forward", "Dodge.Right", "Dodge.Back"};
	for (size_t n = 0; n < byOctant.size(); ++n) {
		Check(CubeRigDirectionalDodgeSlot(static_cast<Dir>(n)) == byOctant[n], "committed dodge octant mapped to wrong take");
	}
	Check(!CubeRigDirectionalDodgeSlot(static_cast<Dir>(255)), "unknown octant must use existing generic fallback");
	for (auto role : {Role::SwordShield, Role::GreatSword, Role::Archer, Role::Mage, Role::Priest,
		Role::HandAxe, Role::FrostInvoker, Role::ReedPriest}) {
		Check(UsesSharedDirectionalDodge(role), "combat profession missed dodge take family");
	}
	Check(!UsesSharedDirectionalDodge(Role::Ambient) && !UsesSharedDirectionalDodge(Role::Husk),
		"keep ambient and creature dodge fallback unchanged");

	std::ifstream bindings("Res/Gameplay/AnimationClipBindings.txt");
	Check(static_cast<bool>(bindings), "open ordinary animation bindings from project root");
	std::map<std::string, std::string> shared;
	for (std::string line; std::getline(bindings, line);) {
		std::istringstream row(line);
		std::string command, key, clipToken, path;
		if (!(row >> command >> key) || command != "bind" || key.rfind("CubeRig.Shared.Dodge.", 0) != 0) continue;
		Check(static_cast<bool>(row >> clipToken >> std::quoted(path)) && clipToken == "clip" && !path.empty(),
			"unusable shared dodge clip entry");
		Check(shared.emplace(key.substr(std::string_view("CubeRig.Shared.").size()), path).second,
			"duplicate shared dodge key would disable the complete binding table");
		std::string token;
		while (row >> token) Check(token != "contactBegin" && token != "contactEnd", "dodge must not declare a blade contact window");
	}
	Check(shared.size() == 4, "ordinary bindings must contain exactly four directional takes");
	for (const auto& [slot, path] : shared) {
		CubeRigClipV2Asset clip{};
		std::ifstream clipFile(path);
		Check(clipFile && ReadCubeRigClipV2(clip, clipFile) && !clip.looping, "read shipped one-shot with the real CubeRig loader");
		CubeRigLibrary::DetailClip detail{};
		Check(CubeRigLibrary::ReadMatchingDetail(path, clip.duration, detail), "ship the matching anatomical detail");
		const auto rootIndex = CubeRigNodeIndex(CubeRigNodeId::Root);
		const auto& track = clip.tracks[rootIndex].keys;
		Check(track.size() > 2, "determine direction from the actual cooked Root track");
		const float x = track.back().position.x - track.front().position.x;
		const float z = track.back().position.z - track.front().position.z;
		const bool expectedDirection = slot == "Dodge.Forward" ? z > std::abs(x)
			: slot == "Dodge.Back" ? -z > std::abs(x)
			: slot == "Dodge.Left" ? -x > std::abs(z) : x > std::abs(z);
		Check(expectedDirection, "authored root translation disagrees with the direction slot");
		const auto& bind = FindCubeRigNodeSpec(CubeRigNodeId::Root)->restLocalPosition;
		for (const float actionTime : {0.f, .11f, .22f, .33f, .44f}) {
			const float time = MapCombatActionTimeToClipTime(clip.duration, -1.f, -1.f, actionTime, .44f, .08f, .24f);
			Check(std::abs(time - clip.duration * actionTime / .44f) < 1.e-5f,
				"dodge take must follow the current gameplay action clock without a contact phase");
			CubeRigV1Pose pose{};
			CubeRigLibrary::DetailPose digits{};
			Check(SampleCubeRigClipV2Pose(clip, time, true, pose, CubeRigClipSampling::Playback::Once)
				&& EvaluateCubeRigV1ModelPose(pose) && CubeRigLibrary::SampleDetail(detail, time, digits),
				"sample the body and detail at five authoritative instants");
			Check(pose.local[rootIndex].position.x == bind.x && pose.local[rootIndex].position.z == bind.z,
				"horizontal authored motion must not move the world actor");
		}
	}
	std::cout << checks << " deterministic dodge asset and binding checks passed; no scene executed.\n";
}
