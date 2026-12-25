#pragma once

#include "IsekaiCastleBattleRules.h"

#include <algorithm>

namespace IsekaiCastleBattle {

// The menu is an alternative input, not a second settlement system. Consume
// its request only for the live, still-fighting round and its exact player.
constexpr bool IsWithdrawalForVisit(Outcome outcome, std::uint64_t activeRound,
	std::uint64_t requestedRound, EntityRef player, EntityRef requestedPlayer) {
	return outcome==Outcome::Fighting && activeRound!=0 && activeRound==requestedRound &&
		player.Valid() && player==requestedPlayer;
}

class WithdrawalConfirmEdge {
public:
	constexpr bool Accept(bool ownsInput,bool down,bool pressed) {
		if (!ownsInput) { armed_=false; return false; }
		if (!armed_) { armed_=!down && !pressed; return false; }
		if (!pressed) return false;
		armed_=false;
		return true;
	}
private:
	bool armed_=false;
};

struct WithdrawalButton {
	float x, y, w, h;
	constexpr bool Contains(float px, float py) const {
		return px>=x && px<x+w && py>=y && py<y+h;
	}
	constexpr bool SameBounds(const WithdrawalButton& b) const {
		return x==b.x && y==b.y && w==b.w && h==b.h;
	}
};

struct WithdrawalMenuLayout {
	WithdrawalButton resume, offer, keepFighting, confirm;
};

inline WithdrawalMenuLayout BuildWithdrawalMenuLayout(float panelX,float panelY,float panelW,float panelH) {
	const float inset = (std::min)(36.f,panelW*.10f);
	const float gap = (std::min)(12.f,panelW*.04f);
	const float w = (panelW-inset*2.f-gap)*.5f;
	const float h = (std::min)(46.f,panelH*.14f);
	const float x = panelX+inset;
	const float right = x+w+gap;
	const float offerY = panelY+(std::min)(304.f,panelH-82.f-h);
	const float confirmY = panelY+panelH*.55f;
	return {{x,offerY,w,h},{right,offerY,w,h},{x,confirmY,w,h},{right,confirmY,w,h}};
}

enum class WithdrawalChoice { None, KeepFighting, Withdraw };

struct WithdrawalInput {
	bool ownsInput=false, confirmDown=false, confirmPressed=false;
	bool pointerDown=false, pointerPressed=false, pointerValid=false;
	float x=0.f, y=0.f;
};

class WithdrawalConfirmation {
public:
	constexpr WithdrawalChoice Update(const WithdrawalInput& input, WithdrawalChoice selected,
		const WithdrawalMenuLayout& layout) {
		using Choice=WithdrawalChoice;
		pressedOver_=Choice::None;
		if (!input.ownsInput) { *this={}; return Choice::None; }
		const auto hover=!input.pointerValid ? Choice::None : layout.keepFighting.Contains(input.x,input.y) ? Choice::KeepFighting :
			layout.confirm.Contains(input.x,input.y) ? Choice::Withdraw : Choice::None;
		const auto box=[&](Choice c) { return c==Choice::KeepFighting ? layout.keepFighting : layout.confirm; };
		const bool accept=edge_.Accept(true,input.confirmDown || input.pointerDown,input.confirmPressed || input.pointerPressed);
		if (pending_!=Choice::None) {
			const auto pending=pending_;
			if (input.pointerPressed || !box(pending).SameBounds(pressedBounds_)) pending_=Choice::None;
			else if (!input.pointerDown) {
				pending_=Choice::None;
				return hover==pending ? pending : Choice::None;
			} else if (hover==pending) pressedOver_=pending;
			return Choice::None;
		}
		if (input.pointerDown || input.pointerPressed) {
			if (accept && input.pointerDown && input.pointerPressed && hover!=Choice::None) {
				pending_=pressedOver_=hover;
				pressedBounds_=box(hover);
			}
			return Choice::None; // No keyboard action on the same pointer gesture.
		}
		return accept && input.confirmPressed ? selected : Choice::None;
	}
	constexpr WithdrawalChoice PressedOver() const { return pressedOver_; }
private:
	WithdrawalConfirmEdge edge_{};
	WithdrawalChoice pending_=WithdrawalChoice::None, pressedOver_=WithdrawalChoice::None;
	WithdrawalButton pressedBounds_{};
};

// Preserve the language row; down from Resume also reaches the withdrawal
// option, while right/left select the matching split-row buttons.
constexpr int MoveWithdrawalMenuSelection(int selected,int language,int x,int y) {
	if (selected<=2) {
		if (x) return (selected+(x>0 ? 1 : 2))%3;
		return y<0 ? 3 : 5;
	}
	if (selected==3) return x ? language : (y<0 ? 4 : language);
	if (x) return x>0 ? 5 : 4;
	if (y>0) return selected==5 ? 4 : 3;
	return selected==4 ? 5 : language;
}
}
