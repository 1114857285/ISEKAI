#pragma once

#include "RigidSurfaceCut.h"
#include <array>
#include <cmath>
#include <utility>

namespace RigidSurfaceCut {
// Corner coefficients (1-u-v, u, v) on one original triangle. Interpolate
// all local attributes only once, after subtracting the union of cut boxes.
struct Weights { double u, v; };

namespace Detail {
using Polygon = std::vector<Weights>;
struct Plane {
	double origin, du, dv;
	double Distance(Weights p) const { return origin + p.u * du + p.v * dv; }
};

// Keep the two convex sides in their original winding. Vertices on the
// boundary are shared; a surface coplanar with a cutter face is inside it.
inline void Split(const Polygon& input, Plane plane, Polygon& inside, Polygon& outside) {
	Weights a = input.back();
	double da = plane.Distance(a);
	for (const Weights b : input) {
		const double db = plane.Distance(b);
		if ((da < 0 && db > 0) || (da > 0 && db < 0)) {
			const double t = da / (da - db);
			const Weights cross{a.u + (b.u - a.u) * t, a.v + (b.v - a.v) * t};
			inside.push_back(cross);
			outside.push_back(cross);
		}
		if (db >= 0) inside.push_back(b);
		if (db <= 0) outside.push_back(b);
		a = b;
		da = db;
	}
}

inline double Area(Weights a, Weights b, Weights c) {
	return (b.u - a.u) * (c.v - a.v) - (b.v - a.v) * (c.u - a.u);
}
inline bool HasArea(const Polygon& face) {
	for (size_t i = 2; i < face.size(); ++i)
		if (Area(face[0], face[i - 1], face[i]) > 1.e-14) return true;
	return false;
}

inline bool Valid(const Box& box) {
	const auto finite = [](const DirectX::XMFLOAT3& p) {
		return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
	};
	return finite(box.lower) && finite(box.upper) && box.lower.x < box.upper.x &&
		box.lower.y < box.upper.y && box.lower.z < box.upper.z;
}

// Emit the outside part at each successive plane. Only the intersection
// advances to the next plane; if the final intersection has zero area,
// roll the provisional pieces back and preserve the original triangle.
inline bool Subtract(const Polygon& face, const std::array<Plane, 6>& bounds,
	std::vector<Polygon>& output) {
	const auto first = output.size();
	const Polygon* remainder = &face;
	Polygon saved;
	for (const auto& plane : bounds) {
		bool negative = false, positive = false;
		for (const auto p : *remainder) {
			const double d = plane.Distance(p);
			negative |= d < 0;
			positive |= d > 0;
		}
		if (!negative) continue;
		if (!positive) {
			output.resize(first);
			return false;
		}
		Polygon inner, outer;
		Split(*remainder, plane, inner, outer);
		if (!HasArea(inner)) {
			output.resize(first);
			return false;
		}
		if (HasArea(outer)) output.push_back(std::move(outer));
		saved = std::move(inner);
		remainder = &saved;
	}
	return true;
}
}

// False means unchanged. True returns a triangle list (empty if fully cut).
// Keep convex pieces, not triangles, between cutters: on this source plane
// every new edge belongs to one of the 6N lines. No recursive fan splitting.
inline bool ClipTriangle(const std::array<DirectX::XMFLOAT3, 3>& world,
	const std::vector<Box>& boxes, std::vector<Weights>& output) {
	using namespace Detail;
	output.clear();
	std::vector<Polygon> pieces, next;
	bool changed = false;
	for (const Box& box : boxes) {
		if (!Valid(box)) continue;
		std::array<Plane, 6> bounds{};
		const auto axis = [&](size_t i, double a, double b, double c, double lo, double hi) {
			if ((a < lo && b < lo && c < lo) || (a > hi && b > hi && c > hi)) return false;
			bounds[i] = { a - lo, b - a, c - a };
			bounds[i+1] = { hi - a, a - b, a - c };
			return true;
		};
		if (!axis(0, world[0].x, world[1].x, world[2].x, box.lower.x, box.upper.x) ||
			!axis(2, world[0].y, world[1].y, world[2].y, box.lower.y, box.upper.y) ||
			!axis(4, world[0].z, world[1].z, world[2].z, box.lower.z, box.upper.z)) continue;
		if (pieces.empty()) pieces.push_back({{0,0}, {1,0}, {0,1}});
		next.clear();
		for (auto& piece : pieces) {
			if (Subtract(piece, bounds, next)) changed = true;
			else next.push_back(std::move(piece));
		}
		pieces.swap(next);
		if (pieces.empty()) return true;
	}
	if (!changed) return false;
	for (const auto& piece : pieces)
		for (size_t i = 2; i < piece.size(); ++i)
			if (Area(piece[0], piece[i - 1], piece[i]) > 1.e-14)
				output.insert(output.end(), {piece[0], piece[i - 1], piece[i]});
	return true;
}
}
