#pragma once

#include "Res/Campaign/Terava/TeravaCampaignAtlas.generated.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <memory>
#include <vector>

// Strategic presentation coordinates only. None are usable as ECS or save coordinates.
namespace IsekaiTerava {
inline constexpr wchar_t PaintPath[] = L"Res/Campaign/Terava/surface-v18.png";
inline constexpr float KilometersPerUnit = 1.045f;
struct Point { float x, y; };
struct Vertex { float x, y, u, v; };
struct View {
	float x = 602, z = 393, widthKm = 1300, yaw = -.06f, pitch = .96f, relief = 16.0f;
};
inline constexpr std::array<View, 4> Views = {{
	{}, {554, 405, 480, -.13f, .70f, 16}, {489, 457, 155, -.20f, .76f, 16},
	{600, 400, 1300, 0, 1.5707963f, 0}
}};
struct Camera {
	View view;
	float cw, ch;
	float Width() const { return view.widthKm / KilometersPerUnit * std::max(1.0f, 1.48f * ch / cw); }
	float Depth(float x, float z) const {
		return (x - view.x) * std::sin(view.yaw) + (z - view.z) * std::cos(view.yaw);
	}
	Point Project(float x, float z, float kmHigh) const {
		const float w = Width();
		const float d = Depth(x, z);
		const float t = view.pitch > 1.56f ? 1.0f : std::max(.36f, 1.0f - d / w * .12f);
		const float a = (x - view.x) * std::cos(view.yaw) - (z - view.z) * std::sin(view.yaw);
		return {cw * .5f + a * cw / (w * t),
			ch * .5f + (d * std::sin(view.pitch) - kmHigh * view.relief * std::cos(view.pitch)) * cw / (w * t)};
	}
};
class Terrain {
public:
	static constexpr int XCount = 301, ZCount = 201;
	bool Ready() {
		if (attempted_) return ready_;
		attempted_ = true;
		std::ifstream f("Res/Campaign/Terava/height-v18.bin", std::ios::binary);
		std::ifstream paint("Res/Campaign/Terava/surface-v18.png", std::ios::binary);
		std::array<char, 8> magic{};
		if (!paint || !f.read(magic.data(), magic.size()) || std::memcmp(magic.data(), "TRVH1801", 8) != 0) return false;
		grid_.resize(XCount * ZCount);
		const auto bytes = static_cast<std::streamsize>(grid_.size() * sizeof(uint16_t));
		if (!f.read(reinterpret_cast<char*>(grid_.data()), bytes) ||
			f.peek() != std::char_traits<char>::eof()) return false;
		ready_ = true;
		return true;
	}
	float Height(float x, float z) const {
		if (!ready_) return 0;
		const float fx = std::clamp(x / 4.f, 0.f, 300.f), fz = std::clamp(z / 4.f, 0.f, 200.f);
		const int a = std::min(299, static_cast<int>(fx)), b = std::min(199, static_cast<int>(fz));
		const float u = fx - a, v = fz - b;
		const int p = b * XCount + a;
		const auto at = [&](int k) { return static_cast<float>(grid_[k]) * .0001f; };
		if (u + v < 1.f) return at(p) * (1.f - u - v) + at(p + 1) * u + at(p + XCount) * v;
		return at(p + XCount + 1) * (u + v - 1.f) + at(p + 1) * (1.f - v) + at(p + XCount) * (1.f - u);
	}
	std::shared_ptr<const std::vector<Vertex>> Surface(const Camera& cam) {
		const auto& v = cam.view;
		const std::array<float, 8> signature = {v.x, v.z, v.widthKm, v.yaw, v.pitch, v.relief, cam.cw, cam.ch};
		if (surface_ && signature == signature_) return surface_;
		struct Tile { int i, j; float depth; };
		// Distant samples use 2x/4x step; closer zoom redraws the authored grid.
		const int step = v.widthKm >= 870 ? 16 : v.widthKm >= 540 ? 8 : 4;
		std::vector<Tile> tiles;
		tiles.reserve(1200 / step * (800 / step));
		for (int j = 0; j < 800; j += step) for (int i = 0; i < 1200; i += step)
			tiles.push_back({i, j, cam.Depth(i + step * .5f, j + step * .5f)});
		std::sort(tiles.begin(), tiles.end(), [](const Tile& a, const Tile& b) {
			if (a.depth != b.depth) return a.depth < b.depth;
			return a.j == b.j ? a.i < b.i : a.j < b.j;
		});
		auto out = std::make_shared<std::vector<Vertex>>();
		out->reserve(std::min(static_cast<size_t>(24000), tiles.size() * 6u));
		auto sample = [&](int x, int z) {
			const Point p = cam.Project(static_cast<float>(x), static_cast<float>(z), Height(static_cast<float>(x), static_cast<float>(z)));
			return Vertex{p.x, p.y, x / 1200.f, z / 800.f};
		};
		for (const auto& t : tiles) {
			// Omit distant rectangles before doing four height projections.
			const auto mid = cam.Project(t.i + step * .5f, t.j + step * .5f, 2.4f);
			const float range = (cam.cw / cam.Width()) * (step * 2.8f + v.relief * 3.2f);
			if (mid.x < -range || mid.x > cam.cw + range || mid.y < -range || mid.y > cam.ch + range) continue;
			const auto a = sample(t.i, t.j), b = sample(t.i + step, t.j),
				c = sample(t.i, t.j + step), d = sample(t.i + step, t.j + step);
			out->insert(out->end(), {a, b, c, b, d, c});
		}
		signature_ = signature;
		surface_ = out;
		return surface_;
	}
private:
	bool attempted_ = false, ready_ = false;
	std::vector<uint16_t> grid_;
	std::array<float, 8> signature_{};
	std::shared_ptr<const std::vector<Vertex>> surface_;
};
inline Terrain& SurfaceResource() { static Terrain asset; return asset; }
struct State {
	View view;
	int mode = 0, picked = -1;
	bool regionalTravel = false, dragging = false, rotating = false, moved = false;
	Point down{}, last{};
	void SetView(int i) { mode = i; view = Views[static_cast<size_t>(i)]; picked = -1; }
	void Open() { *this = {}; SetView(0); regionalTravel = !SurfaceResource().Ready(); }
};
}
