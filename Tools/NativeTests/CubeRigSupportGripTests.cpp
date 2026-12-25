// Pure model-space inverse kinematics. No ECS, game executable or renderer.
#include "../../CubeRigSupportGrip.h"
#include "../../CubeRigAnimationRuntime.h"
#include "../../CubeRigSpinePinnedGrip.h"
#include "../../CombatWeaponGeometry.h"
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <vector>

using namespace DirectX;
using namespace isekai::character;

namespace {

constexpr XMFLOAT3 kPalm{ 0.0f, -0.05f, 0.02f };
const XMFLOAT3 kPivot = CombatGreatSwordHandleGeometry().supportPalm;
constexpr float kTolerance = 0.0001f;

void Require(bool condition, const char* message) {
	if (!condition) {
		std::cerr << "FAIL: " << message << '\n';
		std::exit(1);
	}
}

XMFLOAT4X4 Store(FXMMATRIX matrix) {
	XMFLOAT4X4 result{};
	XMStoreFloat4x4(&result, matrix);
	return result;
}

XMVECTOR Position(const XMFLOAT4X4& matrix) {
	return XMVectorSet(matrix._41, matrix._42, matrix._43, 1.0f);
}

float Distance(FXMVECTOR a, FXMVECTOR b) {
	return XMVectorGetX(XMVector3Length(a - b));
}

float PalmError(const XMFLOAT4X4& wrist, const XMFLOAT4X4& weapon) {
	return Distance(XMVector3TransformCoord(XMLoadFloat3(&kPalm), XMLoadFloat4x4(&wrist)),
		XMVector3TransformCoord(XMLoadFloat3(&kPivot), XMLoadFloat4x4(&weapon)));
}

float AxisAlignment(const XMFLOAT4X4& wrist, const XMFLOAT4X4& weapon) {
	const XMVECTOR transverse = XMVector3Normalize(XMLoadFloat4x4(&wrist).r[0]);
	const XMVECTOR hilt = XMVector3Normalize(XMLoadFloat4x4(&weapon).r[1]);
	return std::fabs(XMVectorGetX(XMVector3Dot(transverse, hilt)));
}

void CheckLengths(const XMFLOAT4X4& shoulder, const XMFLOAT4X4& elbow, const XMFLOAT4X4& wrist,
	const CubeRigSupportGripSolution& solved) {
	const float upper = Distance(Position(shoulder), Position(elbow));
	const float lower = Distance(Position(elbow), Position(wrist));
	Require(Distance(Position(solved.shoulder), Position(shoulder)) <= kTolerance, "shoulder was displaced by solver");
	Require(std::fabs(Distance(Position(solved.shoulder), Position(solved.elbow)) - upper) <= kTolerance,
		"upper-arm length changed");
	Require(std::fabs(Distance(Position(solved.elbow), Position(solved.wrist)) - lower) <= kTolerance,
		"forearm length changed");
}

void CheckSameBasis(const XMFLOAT4X4& first, const XMFLOAT4X4& second, const char* error) {
	const auto a = XMLoadFloat4x4(&first);
	const auto b = XMLoadFloat4x4(&second);
	for (size_t row = 0; row < 3; ++row) Require(Distance(a.r[row], b.r[row]) < kTolerance, error);
}

struct PinnedReachAudit {
	float maxSpineError = 0.0f;
	float maxRightWristError = 0.0f;
	float maxCorrectionAngle = 0.0f;
	unsigned corrected = 0;
};

CubeRigSupportGripSolution AuditSpinePinnedLead(const XMFLOAT4X4& spine,
	const XMFLOAT4X4& s, const XMFLOAT4X4& e, const XMFLOAT4X4& w, const XMFLOAT4X4& rightShoulder,
	const XMFLOAT4X4& rightElbow, const XMFLOAT4X4& rightWrist, const XMFLOAT4X4& weapon,
	const CubeRigSupportGripSolution& base, PinnedReachAudit& audit) {
	if (base.solvedErrorMeters <= 0.0005f) return base;
	const XMVECTOR left = Position(s), waist = Position(spine);
	const XMVECTOR palmOffset = XMVector3TransformNormal(XMLoadFloat3(&kPalm), XMLoadFloat4x4(&w));
	const XMVECTOR targetPalm = XMVector3TransformCoord(XMLoadFloat3(&kPivot), XMLoadFloat4x4(&weapon));
	const auto point = [](FXMVECTOR value) { XMFLOAT3 p; XMStoreFloat3(&p, value); return p; };
	const float reach = Distance(left, Position(e)) + Distance(Position(e), Position(w));
	const float upper = Distance(Position(rightShoulder), Position(rightElbow));
	const float lower = Distance(Position(rightElbow), Position(rightWrist));
	XMFLOAT4X4 pivot{};
	Require(TryComputeCubeRigSpinePinnedGrip(point(waist), point(left + palmOffset), point(targetPalm), reach,
		point(Position(rightShoulder)), point(Position(rightWrist)), std::fabs(upper - lower), upper + lower, pivot),
		"spine-pinned lead rejected a cooked pose");
	const XMMATRIX correction = XMLoadFloat4x4(&pivot);
	const auto advance = [&](const XMFLOAT4X4& from) { return Store(XMLoadFloat4x4(&from) * correction); };
	const float spineError = Distance(waist, XMVector3TransformCoord(waist, correction));
	Require(spineError < kTolerance, "torso correction pulled the spine away from the pelvis");
	const auto revisedS = advance(s), revisedE = advance(e), revisedW = advance(w);
	Require(std::fabs(Distance(left, Position(e)) - Distance(Position(revisedS), Position(revisedE))) < kTolerance &&
		std::fabs(Distance(Position(e), Position(w)) - Distance(Position(revisedE), Position(revisedW))) < kTolerance,
		"rigid torso correction changed support arm lengths");
	CubeRigSupportGripSolution led{};
	Require(TrySolveCubeRigSupportGrip(revisedS, revisedE, revisedW, weapon, kPivot, kPalm, led), "led arm solve failed");
	CheckLengths(revisedS, revisedE, revisedW, led);
	if (led.solvedErrorMeters + 0.00001f >= base.solvedErrorMeters) return base;

	// Compute the same main-side re-aim as Scene and retain the old wrist
	// and weapon exactly. The test rejects any solve outside this arm envelope.
	const auto movedShoulder = advance(rightShoulder), movedElbow = advance(rightElbow), movedWrist = advance(rightWrist);
	const auto planted = point(Position(rightWrist));
	XMFLOAT3 correctedElbow{}, correctedWrist{};
	XMFLOAT4X4 aimShoulder{}, aimElbow{};
	Require(TrySolveFootPlantLeg(point(Position(movedShoulder)), point(Position(movedElbow)), point(Position(movedWrist)),
		planted, 1.0f, correctedElbow, correctedWrist) &&
		RotateFootPlantBone(movedShoulder, point(Position(movedElbow)), point(Position(movedShoulder)), correctedElbow, aimShoulder) &&
		RotateFootPlantBone(movedElbow, point(Position(movedWrist)), correctedElbow, planted, aimElbow),
		"right arm could not preserve its exact wrist target after spine lead");
	const float rightWristError = Distance(XMLoadFloat3(&correctedWrist), Position(rightWrist));
	Require(rightWristError < kTolerance && std::fabs(Distance(Position(aimShoulder), Position(aimElbow)) - upper) < kTolerance &&
		std::fabs(Distance(Position(aimElbow), Position(rightWrist)) - lower) < kTolerance,
		"right arm required stretching or changing the authorized wrist transform");
	const float angle = std::acos(std::clamp((pivot._11 + pivot._22 + pivot._33 - 1.0f) * 0.5f, -1.0f, 1.0f)) * 57.2957795f;
	Require(std::isfinite(angle) && angle < 68.01f, "spine-pinned lead exceeded authored angle budget");
	audit.maxSpineError = (std::max)(audit.maxSpineError, spineError);
	audit.maxRightWristError = (std::max)(audit.maxRightWristError, rightWristError);
	audit.maxCorrectionAngle = (std::max)(audit.maxCorrectionAngle, angle);
	++audit.corrected;
	led.rawErrorMeters = base.rawErrorMeters;
	return led;
}

void CheckRigidProtraction(const CubeRigSupportGripSolution& before, const CubeRigSupportGripSolution& after,
	const XMFLOAT3& travel, const XMFLOAT4X4& weapon) {
	const XMVECTOR delta = XMLoadFloat3(&travel);
	Require(Distance(Position(after.shoulder), Position(before.shoulder) + delta) < kTolerance &&
		Distance(Position(after.elbow), Position(before.elbow) + delta) < kTolerance &&
		Distance(Position(after.wrist), Position(before.wrist) + delta) < kTolerance,
		"protraction changed an arm length");
	CheckSameBasis(before.shoulder, after.shoulder, "protraction changed shoulder basis");
	CheckSameBasis(before.elbow, after.elbow, "protraction changed elbow basis");
	CheckSameBasis(before.wrist, after.wrist, "protraction changed palm basis");
	Require(Distance(delta, XMVectorZero()) <= 0.10001f && before.rawErrorMeters == after.rawErrorMeters,
		"protraction exceeded ten centimeters or rewrote original error");
	Require(std::fabs(PalmError(after.wrist, weapon) - after.solvedErrorMeters) < kTolerance &&
		PalmError(before.wrist, weapon) > after.solvedErrorMeters, "protraction reported an imaginary gain");
}

float AuditProtraction(const CubeRigSupportGripSolution& before, const XMFLOAT4X4& weapon) {
	CubeRigSupportGripSolution corrected{};
	XMFLOAT3 travel{};
	if (!TryProtractCubeRigSupportGrip(before, weapon, kPivot, kPalm, corrected, travel)) return before.solvedErrorMeters;
	CheckRigidProtraction(before, corrected, travel, weapon);
	return corrected.solvedErrorMeters;
}

void CheckProtractionLimits(const CubeRigSupportGripSolution& base) {
	const XMVECTOR palm = XMVector3TransformCoord(XMLoadFloat3(&kPalm), XMLoadFloat4x4(&base.wrist));
	const XMVECTOR pivot = XMLoadFloat3(&kPivot);
	const auto offsetWeapon = [&](float gap) {
		return Store(XMMatrixTranslationFromVector(palm + XMVectorSet(gap, 0.0f, 0.0f, 0.0f) - pivot));
	};
	for (const float gap : { 0.06f, 0.10f, 0.11f, 0.12f, 0.16f, 0.199f }) {
		const auto weapon = offsetWeapon(gap);
		CubeRigSupportGripSolution corrected{};
		XMFLOAT3 delta{};
		Require(TryProtractCubeRigSupportGrip(base, weapon, kPivot, kPalm, corrected, delta), "small grip deficit not reduced");
		CheckRigidProtraction(base, corrected, delta, weapon);
		if (gap <= 0.10f) Require(corrected.solvedErrorMeters < kTolerance, "reachable grip deficit remained");
		if (gap >= 0.10f && gap <= 0.12f) Require(std::fabs(delta.x - 0.10f) < kTolerance, "deficit did not respect hard cap");
		if (gap == 0.16f) Require(std::fabs(delta.x - 0.05f) < kTolerance, "mid-envelope fade has wrong travel");
		if (gap >= 0.19f) Require(delta.x > 0.0f && delta.x < 0.001f, "far correction does not converge smoothly to zero");
	}
	CubeRigSupportGripSolution unchanged{};
	unchanged.rawErrorMeters = 99.0f;
	XMFLOAT3 travel{ 42.0f, 0.0f, 0.0f };
	for (const float gap : { 0.0f, 0.20f, 0.22f }) {
		Require(!TryProtractCubeRigSupportGrip(base, offsetWeapon(gap), kPivot, kPalm, unchanged, travel),
			"zero or excessive deficit pulled shoulder");
		Require(unchanged.rawErrorMeters == 99.0f && travel.x == 42.0f, "declined protraction changed caller output");
	}
}

void PrintLeadResiduals(const char* label, std::vector<float>& samples) {
	std::sort(samples.begin(), samples.end());
	const size_t p95 = (samples.size() * 95 + 99) / 100 - 1;
	const auto reached = std::count_if(samples.begin(), samples.end(), [](float value) { return value <= 0.001f; });
	std::cout << "  " << label << ": within 1mm=" << reached << '/' << samples.size()
		<< "; p95=" << samples[p95] * 1000.0f << " mm; max=" << samples.back() * 1000.0f << " mm\n";
}

bool ReadFirstGreatSwordContactWindow(const char* path, float& first, float& last) {
	std::ifstream bindings("Res/Gameplay/AnimationClipBindings.txt");
	Require(bindings.good(), "cannot read production action contact bindings");
	std::string line;
	while (std::getline(bindings, line)) {
		std::istringstream row(line);
		std::string lead, key, clipToken, clipPath;
		if (!(row >> lead >> key >> clipToken >> std::quoted(clipPath)) || lead != "bind" ||
			key.rfind("CubeRig.GreatSword.", 0) != 0 || clipToken != "clip" || clipPath != path) continue;
		first = last = -1.0f;
		std::string token;
		float value = 0.0f;
		while (row >> token >> value) {
			if (token == "contactBegin") first = value;
			if (token == "contactEnd") last = value;
		}
		if (first >= 0.0f && last > first) return true;
	}
	return false;
}

void CheckCookedAssets() {
	using namespace CubeRigAnimation;
	const char* assets[] = {
		"Res/Gameplay/CubeRig/Clips/great_sword/great_sword_idle.cuberigclip",
		"Res/Gameplay/CubeRig/Clips/great_sword/great_sword_walk.cuberigclip",
		"Res/Gameplay/CubeRig/Clips/great_sword/great_sword_run_2.cuberigclip",
		"Res/Gameplay/CubeRig/Clips/great_sword/great_sword_slash.cuberigclip",
		"Res/Gameplay/CubeRig/Clips/great_sword/great_sword_attack.cuberigclip",
		"Res/Gameplay/CubeRig/Clips/great_sword/great_sword_slash_3.cuberigclip"
	};
	unsigned samples = 0, activeSamples = 0;
	PinnedReachAudit audit{};
	for (const char* path : assets) {
		std::ifstream input(path);
		CubeRigClipV2Asset asset{};
		Require(input.good() && ReadCubeRigClipV2(asset, input), path);
		std::vector<float> fullClip, activeWindow;
		constexpr int kSteps = 120;
		constexpr int kContactCount = 41;
		float beginContact = 0.0f, endContact = 0.0f;
		const bool hasContact = ReadFirstGreatSwordContactWindow(path, beginContact, endContact);
		for (int i = 0; i <= kSteps + (hasContact ? kContactCount : 0); ++i) {
			const bool contactSample = i > kSteps;
			const float sampleTime = contactSample
				? beginContact + (endContact - beginContact) * float(i - kSteps - 1) / (kContactCount - 1)
				: asset.duration * float(i) / kSteps;
			CubeRigV1Pose pose{};
			Require(SampleCubeRigClipV2Pose(asset, sampleTime, true, pose) &&
				EvaluateCubeRigV1ModelPose(pose), "cooked clip sample/FK failed");
			const auto& s = pose.model[CubeRigNodeIndex(CubeRigNodeId::LeftShoulder)].matrix;
			const auto& e = pose.model[CubeRigNodeIndex(CubeRigNodeId::LeftElbow)].matrix;
			const auto& w = pose.model[CubeRigNodeIndex(CubeRigNodeId::LeftWrist)].matrix;
			const auto& spine = pose.model[CubeRigNodeIndex(CubeRigNodeId::Spine)].matrix;
			const auto& rightShoulder = pose.model[CubeRigNodeIndex(CubeRigNodeId::RightShoulder)].matrix;
			const auto& rightElbow = pose.model[CubeRigNodeIndex(CubeRigNodeId::RightElbow)].matrix;
			const auto& rightWrist = pose.model[CubeRigNodeIndex(CubeRigNodeId::RightWrist)].matrix;
			const auto& weapon = pose.model[CubeRigNodeIndex(CubeRigNodeId::WeaponGrip)].matrix;
			CubeRigSupportGripSolution solution{};
			Require(TrySolveCubeRigSupportGrip(s, e, w, weapon, kPivot, kPalm, solution), "cooked support solve failed");
			CheckLengths(s, e, w, solution);
			Require(std::fabs(solution.rawErrorMeters - PalmError(w, weapon)) < kTolerance &&
				std::fabs(solution.solvedErrorMeters - PalmError(solution.wrist, weapon)) < kTolerance,
				"contact did not refer to rendered palm and grip center");
			Require(solution.solvedErrorMeters <= solution.rawErrorMeters + kTolerance, "cooked contact regressed");
			const auto led = AuditSpinePinnedLead(spine, s, e, w, rightShoulder, rightElbow, rightWrist, weapon, solution, audit);
			(contactSample ? activeWindow : fullClip).push_back(AuditProtraction(led, weapon));
			if (contactSample) ++activeSamples;
			else ++samples;
		}
		std::cout << asset.name << ':' << '\n';
		PrintLeadResiduals("spine pinned, full clip", fullClip);
		if (hasContact) {
			PrintLeadResiduals("spine pinned, authored Active", activeWindow);
			Require(activeWindow.back() <= 0.001f, "great sword active support grip missed by more than 1 mm");
		}
	}
	Require(samples == 726 && activeSamples == 123 && audit.corrected > 0, "missing cooked samples or pinned correction");
	std::cout << "Spine-pinned audit: " << samples << " clip + " << activeSamples << " Active samples; "
		<< "max pivot/right-wrist error=" << audit.maxSpineError * 1000.0f << '/' << audit.maxRightWristError * 1000.0f
		<< " mm, max correction=" << audit.maxCorrectionAngle << " deg (model space; not runtime acceptance)\n";
}

} // namespace

int main() {
	const auto shoulder = Store(XMMatrixIdentity());
	const auto elbow = Store(XMMatrixTranslation(0.0f, -0.36f, 0.0f));
	const auto wrist = Store(XMMatrixScaling(0.97f, 1.04f, 1.09f) * XMMatrixTranslation(0.26f, -0.56f, 0.05f));
	const auto reachable = Store(XMMatrixRotationZ(-0.70f) * XMMatrixTranslation(0.35f, -0.20f, 0.10f));
	CubeRigSupportGripSolution solved{};
	Require(TrySolveCubeRigSupportGrip(shoulder, elbow, wrist, reachable, kPivot, kPalm, solved), "reachable pose rejected");
	Require(solved.rawErrorMeters > 0.10f && solved.solvedErrorMeters < kTolerance, "palm did not reach the actual rotated hilt");
	CheckLengths(shoulder, elbow, wrist, solved);
	Require(AxisAlignment(solved.wrist, reachable) > AxisAlignment(wrist, reachable) + 0.15f,
		"reachable wrist did not swing toward the grip");
	const auto before = XMLoadFloat4x4(&wrist);
	const auto after = XMLoadFloat4x4(&solved.wrist);
	for (size_t row = 0; row < 3; ++row) {
		Require(std::fabs(Distance(before.r[row], XMVectorZero()) - Distance(after.r[row], XMVectorZero())) < kTolerance,
			"wrist swing altered basis scale");
	}
	const auto orthogonal = Store(XMMatrixTranslation(0.25f, -0.15f, 0.10f));
	Require(TrySolveCubeRigSupportGrip(shoulder, elbow, wrist, orthogonal, kPivot, kPalm, solved), "orthogonal pose rejected");
	Require(solved.solvedErrorMeters < kTolerance, "orthogonal grip position not reached");
	CheckSameBasis(wrist, solved.wrist, "unreliable transverse axis forced the wrist to flip");
	CheckProtractionLimits(solved);

	const auto unreachable = Store(XMMatrixRotationZ(-0.70f) * XMMatrixTranslation(1.40f, -0.16f, 0.35f));
	Require(TrySolveCubeRigSupportGrip(shoulder, elbow, wrist, unreachable, kPivot, kPalm, solved), "unreachable pose not bounded");
	CheckLengths(shoulder, elbow, wrist, solved);
	CheckSameBasis(wrist, solved.wrist, "out-of-reach wrist orientation was forced");
	Require(solved.solvedErrorMeters > 0.40f && solved.solvedErrorMeters < solved.rawErrorMeters,
		"unreachable residual was hidden or contact failed to converge");

	const auto shortWrist = Store(XMMatrixTranslation(0.02f, -0.49f, 0.0f));
	const auto nearInner = Store(XMMatrixTranslation(0.0f, 0.20f, 0.02f));
	Require(TrySolveCubeRigSupportGrip(shoulder, elbow, shortWrist, nearInner, kPivot, kPalm, solved), "too-close arm not bounded");
	CheckLengths(shoulder, elbow, shortWrist, solved);
	Require(solved.solvedErrorMeters > 0.10f, "inner reach was incorrectly forced by shrinking the arm");

	CubeRigSupportGripSolution invalid{};
	invalid.rawErrorMeters = 99.0f;
	auto broken = wrist;
	broken._23 = std::numeric_limits<float>::quiet_NaN();
	Require(!TrySolveCubeRigSupportGrip(shoulder, elbow, broken, reachable, kPivot, kPalm, invalid), "nonfinite basis accepted");
	Require(!TrySolveCubeRigSupportGrip(shoulder, shoulder, wrist, reachable, kPivot, kPalm, invalid), "zero segment accepted");
	Require(!TrySolveCubeRigSupportGrip(shoulder, elbow, wrist, XMFLOAT4X4{}, kPivot, kPalm, invalid), "invalid weapon basis accepted");
	Require(invalid.rawErrorMeters == 99.0f, "failure changed caller output");
	CheckCookedAssets();
	std::cout << "CubeRig support grip contract passed.\n";
}
