#pragma once

#include <array>
#include <algorithm>
#include <cmath>
#include <cstddef>

namespace StudioWhiteBalance {
using Vector = std::array<float, 3>;
using Matrix = std::array<Vector, 3>;
inline constexpr Matrix Identity = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};

inline Vector Transform(const Matrix& matrix, const Vector& value) {
	Vector result{};
	for (std::size_t row = 0; row < result.size(); ++row) {
		result[row] = matrix[row][0] * value[0] + matrix[row][1] * value[1] + matrix[row][2] * value[2];
	}
	return result;
}

inline Matrix Multiply(const Matrix& left, const Matrix& right) {
	Matrix result{};
	for (std::size_t column = 0; column < result.size(); ++column) {
		const auto values = Transform(left, {right[0][column], right[1][column], right[2][column]});
		for (std::size_t row = 0; row < values.size(); ++row) {
			result[row][column] = values[row];
		}
	}
	return result;
}

// Model the camera illuminant with the CIE daylight locus, then adapt to the
// output D65 white in linear Rec.709 using the Bradford cone response.
inline Matrix DaylightToD65(float kelvin) {
	if (!std::isfinite(kelvin) || kelvin == 6500.0f) {
		return Identity;
	}
	const float temperature = (std::clamp)(kelvin, 4000.0f, 10000.0f);
	const float k = 1000.0f / temperature;
	const float x = temperature <= 7000.0f
		? ((-4.6070f * k + 2.9678f) * k + 0.09911f) * k + 0.244063f
		: ((-2.0064f * k + 1.9018f) * k + 0.24748f) * k + 0.237040f;
	const float y = (-3.0f * x + 2.87f) * x - 0.275f;
	const Vector sourceWhite = {x / y, 1.0f, (1.0f - x - y) / y};
	constexpr Vector displayWhite = {0.95047f, 1.0f, 1.08883f};
	constexpr Matrix bradford = {{{0.8951f, 0.2664f, -0.1614f}, {-0.7502f, 1.7135f, 0.0367f}, {0.0389f, -0.0685f, 1.0296f}}};
	constexpr Matrix inverseBradford = {{{0.986993f, -0.147054f, 0.159963f}, {0.432305f, 0.518360f, 0.049291f}, {-0.008529f, 0.040043f, 0.968487f}}};
	constexpr Matrix rgbToXyz = {{{0.4124564f, 0.3575761f, 0.1804375f}, {0.2126729f, 0.7151522f, 0.0721750f}, {0.0193339f, 0.1191920f, 0.9503041f}}};
	constexpr Matrix xyzToRgb = {{{3.2404542f, -1.5371385f, -0.4985314f}, {-0.9692660f, 1.8760108f, 0.0415560f}, {0.0556434f, -0.2040259f, 1.0572252f}}};
	const Vector sourceCone = Transform(bradford, sourceWhite);
	const Vector displayCone = Transform(bradford, displayWhite);
	Matrix scaledCone = Multiply(bradford, rgbToXyz);
	for (std::size_t row = 0; row < scaledCone.size(); ++row) {
		for (float& coefficient : scaledCone[row]) {
			coefficient *= displayCone[row] / sourceCone[row];
		}
	}
	return Multiply(Multiply(xyzToRgb, inverseBradford), scaledCone);
}
}
