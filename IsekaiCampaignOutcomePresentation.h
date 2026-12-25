#pragma once

#include <cmath>
#include <cstddef>
#include <deque>
#include <optional>
#include <utility>

namespace IsekaiCampaignOutcomePresentation {

constexpr bool OnCampaignMap(bool strategicMap,bool siegeVisit,bool debugCamera) {
	return strategicMap && !siegeVisit && !debugCamera;
}

constexpr bool CanPresent(bool campaignMap,bool foregroundFeedback,bool panelOrArrival) {
	return campaignMap && !foregroundFeedback && !panelOrArrival;
}

// The campaign journal owns all outcomes. Keep only a bounded backlog of HUD
// summaries while the player cannot read them; never age a hidden summary.
template<class Summary>
class Inbox {
public:
	static constexpr std::size_t kPendingLimit=8;

	void Post(Summary summary,float seconds) {
		if (!(seconds>0.f) || !std::isfinite(seconds)) return;
		if (pending_.size()==kPendingLimit) pending_.pop_front();
		pending_.push_back({std::move(summary),seconds});
	}

	void Advance(bool exposed,float uiSeconds) {
		if (!exposed) return;
		if (current_ && std::isfinite(uiSeconds) && uiSeconds>0.f) {
			current_->remaining-=uiSeconds;
			if (current_->remaining<=0.f) current_.reset();
		}
		if (!current_ && !pending_.empty()) {
			current_.emplace(std::move(pending_.front()));
			pending_.pop_front();
		}
	}

	const Summary* Read(bool exposed) const { return exposed && current_ ? &current_->summary : nullptr; }
	void Reset() { current_.reset(); pending_.clear(); }

private:
	struct Entry { Summary summary; float remaining; };
	std::deque<Entry> pending_;
	std::optional<Entry> current_;
};
}
