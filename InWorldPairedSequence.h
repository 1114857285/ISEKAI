#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace isekai::performance {

// Consumer-local presentation: a take is bound once to in-world actor
// generations. Marker times acknowledge real actions; they never cause damage.
struct Actor {
	uint32_t id{}, generation{};
	constexpr bool operator==(Actor other) const { return id == other.id && generation == other.generation; }
};
struct Binding {
	uint64_t round{}, visit{};
	uint32_t opening{};
	Actor lead{}, partner{}, receiver{};
	constexpr bool Valid() const {
		return round && opening && lead.id && partner.id && receiver.id && lead.generation && partner.generation &&
			receiver.generation && lead.id != partner.id && lead.id != receiver.id && partner.id != receiver.id;
	}
	constexpr bool Matches(const Binding& live) const {
		return round == live.round && visit == live.visit && opening == live.opening &&
			lead == live.lead && partner == live.partner && receiver == live.receiver;
	}
};

enum class Marker : uint8_t { LeadCommitted, PartnerDrawing, PartnerReleased };
struct Definition {
	const char* id{};
	const char* leadReady{};
	const char* leadAccent{};
	const char* partnerDraw{};
	const char* partnerRelease{};
	const char* leadBody{}, *partnerDrawBody{}, *partnerReleaseBody{};
	float readySeconds{}, readyClipFrom{}, readyClipTo{};
};
struct TrackSample {
	const char* clip{};
	float seconds{}, window{}, weight{};
	const char* body{};
	uint32_t actionSerial{};
};
struct Frame {
	const char* take{};
	Binding binding{};
	float seconds{};
	TrackSample lead{}, partner{};
};

// The caller owns the clock and lifecycle; renderer queries are pure. The
// two actor tracks evaluate against the same scene instant and event stamps.
class PairedSequence {
public:
	constexpr bool Begin(const Definition& definition, const Binding& binding) {
		if (definition_ || !binding.Valid() || !definition.id || !(definition.readySeconds > 0.f)) return false;
		binding_ = binding;
		definition_ = &definition;
		return true;
	}
	constexpr bool Mark(Marker marker, Actor actor, float seconds, uint32_t serial) {
		const auto index = static_cast<std::size_t>(marker);
		if (!definition_ || index >= stamps_.size() || stamps_[index].serial || !serial || !(seconds >= 0.f) ||
			!(actor == (marker == Marker::LeadCommitted ? binding_.lead : binding_.partner))) return false;
		if (marker == Marker::PartnerReleased &&
			(stamps_[1].serial != serial || seconds < stamps_[1].seconds)) return false;
		stamps_[index] = {seconds, serial};
		return true;
	}
	constexpr Frame Sample(const Binding& live, float seconds, float leadWindow, float drawWindow, float releaseWindow) const {
		if (!definition_ || !binding_.Matches(live) || !(seconds >= 0.f)) return {};
		const auto& d = *definition_;
		Frame frame{d.id, binding_, seconds};
		if (!stamps_[0].serial) {
			const float u = std::clamp(seconds / d.readySeconds, 0.f, 1.f);
			const float ease = u * u * (3.f - 2.f * u);
			frame.lead = {d.leadReady, d.readyClipFrom + (d.readyClipTo - d.readyClipFrom)*ease, 0.f, ease};
		} else frame.lead = Track(d.leadAccent, d.leadBody, stamps_[0], seconds, leadWindow);
		frame.partner = stamps_[2].serial ? Track(d.partnerRelease, d.partnerReleaseBody, stamps_[2], seconds, releaseWindow)
			: Track(d.partnerDraw, d.partnerDrawBody, stamps_[1], seconds, drawWindow);
		return frame;
	}

private:
	struct Stamp { float seconds{}; uint32_t serial{}; };
	static constexpr TrackSample Track(const char* clip, const char* body, Stamp stamp, float now, float window) {
		if (!stamp.serial || !(window > 0.f) || !(now >= stamp.seconds)) return {};
		return {clip, (std::min)(window, now - stamp.seconds), window, 1.f, body, stamp.serial};
	}
	const Definition* definition_{}; // Definitions are immutable project assets with static lifetime.
	Binding binding_{};
	std::array<Stamp, 3> stamps_{};
};

} // namespace isekai::performance
