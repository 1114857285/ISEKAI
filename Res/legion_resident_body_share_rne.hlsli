#ifndef ISEKAI_LEGION_RESIDENT_BODY_SHARE_RNE_HLSLI
#define ISEKAI_LEGION_RESIDENT_BODY_SHARE_RNE_HLSLI

// Diagnostic-only correction for CharacterBodyContact::Separate's quotient.
// Inputs are already-rounded positive *normal* float numerator and denominator;
// the broad body solve must fail closed if this bounded proof is unavailable.
// Direct3D permits a reciprocal/multiply implementation of float division, so
// the float quotient below is an estimate, not the accepted result.
bool LegionBodyTryRoundShareRne(float numerator, float denominator, out float share) {
    share = 0.0f;
    const uint n = asuint(numerator), d = asuint(denominator);
    if (n < 0x00800000u || n > 0x7f7fffffu || d < 0x00800000u || d > 0x7f7fffffu) return false;

    const precise float estimate = numerator / denominator;
    uint candidate = asuint(estimate);
    const double wideN = double(numerator), wideD = double(denominator);
    // Check up to five candidate bins (the estimate plus at most four adjacent
    // steps). The bound limits work and is not used as an accuracy assumption.
    [loop] for (uint attempt = 0u; attempt < 5u; ++attempt) {
        // Both neighbours need to be normal floats, including at binade cuts.
        if (candidate <= 0x00800000u || candidate >= 0x7f7fffffu) return false;
        const precise double q = double(asfloat(candidate));
        const precise double product = q * wideD; // 24 + 24 significand bits
        if (wideN < product * 0.5 || wideN > product * 2.0) return false;
        const precise double residual = wideN - product; // exact by Sterbenz
        if (residual == 0.0) {
            share = asfloat(candidate);
            return true;
        }
        const bool above = residual > 0.0;
        const uint neighbour = above ? candidate + 1u : candidate - 1u;
        const precise double other = double(asfloat(neighbour));
        const precise double halfGap = (above ? other - q : q - other) * 0.5;
        const precise double midpointResidual = halfGap * wideD;
        const precise double magnitude = above ? residual : -residual;
        if (magnitude < midpointResidual || (magnitude == midpointResidual && (candidate & 1u) == 0u)) {
            share = asfloat(candidate);
            return true;
        }
        candidate = neighbour;
    }
    return false;
}

#endif
