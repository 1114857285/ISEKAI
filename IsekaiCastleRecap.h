#pragma once

#include "IsekaiCastleBattleRules.h"
#include "IsekaiCastleWorksFeedback.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

namespace IsekaiCastleBattle {
enum class RecapChoice : unsigned { Return = 0, SameSide = 1, OtherSide = 2 };
enum class RecapAsset : unsigned { Unknown, Intact, Damaged, Lost };

// Same order in BattleWorks::RecapAssets and the result panel.
using RecapAssets = std::array<RecapAsset,kWorksAssets>;

struct SettlementSnapshot {
	std::uint64_t roundId = 0;
	std::uint64_t decisionStep = 0;
	std::uint64_t lastVerifiedStep = 0;
	Outcome outcome = Outcome::Preparing;
	SideCount attackers{}, defenders{};
	RecapAssets assets{};
};

class SettlementRecord {
public:
	bool Capture(std::uint64_t visitId, const Round& round, const RecapAssets& assets) {
		if (snapshot_ || !round.Finished() || !visitId || visitId != round.RoundId()) return false;
		snapshot_ = SettlementSnapshot{visitId,round.DecisionStep(),round.LastVerifiedStep(),
			round.State(),round.Attackers(),round.Defenders(),assets};
		return true;
	}
	const SettlementSnapshot* ForVisit(std::uint64_t visitId) const {
		return snapshot_ && snapshot_->roundId == visitId ? &*snapshot_ : nullptr;
	}

private:
	std::optional<SettlementSnapshot> snapshot_;
};

inline RecapAsset RecordAssetCondition(bool currentRoundOwner, float durability, float maximum,
	bool enabled, bool destroyed) {
	if (!currentRoundOwner || !std::isfinite(durability) || !std::isfinite(maximum) ||
		maximum <= 0.f || durability < 0.f || durability > maximum) return RecapAsset::Unknown;
	if (!enabled && destroyed && durability == 0.f) return RecapAsset::Lost;
	if (!enabled || destroyed || durability == 0.f) return RecapAsset::Unknown;
	return durability == maximum ? RecapAsset::Intact : RecapAsset::Damaged;
}

constexpr bool CanRematch(Outcome result) {
	switch (result) {
	case Outcome::AttackersWin: case Outcome::DefendersWin: case Outcome::Draw:
	case Outcome::AttackersWithdrew: case Outcome::DefendersWithdrew: return true;
	default: return false;
	}
}
constexpr RecapChoice MoveRecapChoice(RecapChoice current, int step, bool canRematch) {
	if (!canRematch) return RecapChoice::Return;
	int choice=static_cast<int>(current);
	if (choice<0 || choice>2) choice=0;
	const int delta=step<0 ? -1 : step>0 ? 1 : 0;
	return static_cast<RecapChoice>((choice+delta+3)%3);
}
constexpr Side NextRecapSide(Side side, RecapChoice choice) {
	return choice!=RecapChoice::OtherSide ? side : side==Side::Attackers ? Side::Defenders : Side::Attackers;
}

struct RecapRect { float x=0.f, y=0.f, w=0.f, h=0.f; };
struct RecapLayout {
	RecapRect panel{};
	float scale = 0.f;
	int optionCount = 0;
	std::array<RecapRect,3> options{};

	std::optional<RecapChoice> OptionAt(float x, float y) const {
		for (int i=0; i<optionCount; ++i) {
			const auto& r=options[i];
			if (x>=r.x && x<r.x+r.w && y>=r.y && y<r.y+r.h) return static_cast<RecapChoice>(i);
		}
		return std::nullopt;
	}
};

// Logical canvas coordinates; both drawing and hit testing use this layout.
inline RecapLayout BuildRecapLayout(float width, float height, bool canRematch) {
	if (!(width>0.f && height>0.f) || !std::isfinite(width) || !std::isfinite(height)) return {};
	constexpr float assetsBandH=112.f;
	RecapLayout out;
	out.optionCount=canRematch ? 3 : 1;
	const float baseH=216.f+assetsBandH+50.f*out.optionCount;
	const float panelW=(std::min)(width*.90f,620.f);
	const float u=(std::min)({1.f,panelW/500.f,height*.89f/baseH});
	const float panelH=baseH*u;
	out.panel={(width-panelW)*.5f,(height-panelH)*.5f,panelW,panelH};
	out.scale=u;
	const float inset=24.f*u;
	for (int i=0; i<out.optionCount; ++i) {
		out.options[i]={out.panel.x+inset,out.panel.y+(182.f+assetsBandH+50.f*i)*u,panelW-2.f*inset,42.f*u};
	}
	return out;
}

struct RecapPointerInput {
	bool down = false;
	bool pressed = false;
	std::optional<RecapChoice> choice;
	bool canRematch = false;
};

struct RecapControlStep {
	int navigation = 0;
	bool confirm = false;
	std::optional<RecapChoice> selected;
};

// A withdrawal hold and a stick deflected while fighting must not also
// operate the result screen. Lose both arms when the modal loses input.
class RecapControls {
public:
	RecapControlStep Update(bool ownsInput, int keyStep, float stickY,
		bool confirmHeld, bool confirmPressed, RecapPointerInput pointer = {}) {
		if (!ownsInput) { *this = {}; return {}; }
		const auto target=pointer.choice && (*pointer.choice==RecapChoice::Return ||
			(pointer.canRematch && (*pointer.choice==RecapChoice::SameSide || *pointer.choice==RecapChoice::OtherSide)))
			? pointer.choice : std::nullopt;
		if (!pointer.down) {
			const auto pending=pointerPressedOn_;
			pointerPressedOn_.reset();
			pointerArmed_=true;
			if (pending && pending==target && pointerRematchAtPress_==pointer.canRematch) {
				confirmArmed_=false;
				return {0,true,pending};
			}
		} else {
			if (pointerPressedOn_ && pointerRematchAtPress_!=pointer.canRematch) pointerPressedOn_.reset();
			if (pointerArmed_) {
				pointerArmed_=false;
				if (confirmArmed_ && pointer.pressed && target) {
					pointerPressedOn_=target;
					pointerRematchAtPress_=pointer.canRematch;
					return {0,false,target};
				}
			}
			if (pointerPressedOn_) return {};
		}
		if (stickY > -.25f && stickY < .25f) stickArmed_ = true;
		else if (stickArmed_ && (stickY > .55f || stickY < -.55f)) {
			stickArmed_ = false;
			if (keyStep == 0) keyStep = stickY > 0.f ? -1 : 1;
		}
		if (!confirmArmed_) {
			confirmArmed_ = !confirmHeld && !confirmPressed;
			return {confirmPressed ? 0 : keyStep,false};
		}
		// A remapped interact key may also be a navigation key. Confirm the
		// already-highlighted option, never the adjacent item on that edge.
		if (confirmPressed) { confirmArmed_ = false; return {0,true}; }
		return {keyStep,false};
	}
	constexpr bool Ready() const { return confirmArmed_; }

private:
	bool confirmArmed_ = false;
	bool stickArmed_ = false;
	bool pointerArmed_ = false;
	bool pointerRematchAtPress_ = false;
	std::optional<RecapChoice> pointerPressedOn_;
};
}
