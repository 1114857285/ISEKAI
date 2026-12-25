#ifndef ISEKAI_LEGION_RESIDENT_BODY_SHARE_U32_RNE_HLSLI
#define ISEKAI_LEGION_RESIDENT_BODY_SHARE_U32_RNE_HLSLI

// Bounded integer reference for the quotient of the already-rounded positive
// normal binary32 operands of CharacterBodyContact::Separate. Bits enter and
// leave as uint; no GPU floating-point division, FP64, or extended mul needed.
// Non-normal operands or quotient, including overflow on rounding, are outside
// this opt-in proof. No contact caller should accept a result on false.
bool LegionBodyTryRoundShareU32Rne(uint numeratorBits, uint denominatorBits, out uint resultBits) {
    resultBits = 0u;
    if (numeratorBits >= 0x00800000u && numeratorBits <= 0x7f7fffffu &&
        denominatorBits >= 0x00800000u && denominatorBits <= 0x7f7fffffu) {
        uint n = (numeratorBits & 0x007fffffu) | 0x00800000u;
        const uint d = (denominatorBits & 0x007fffffu) | 0x00800000u;
        int exponent = (int)(numeratorBits >> 23u) - (int)(denominatorBits >> 23u) + 127;
        if (n < d) {
            n <<= 1u;
            --exponent;
        }
        if (exponent >= 1 && exponent <= 254) {
            // Now d <= n < 2*d. The leading bit is one. At each iteration
            // remainder < d < 2^24, so doubling and subtracting is ≤25 bits.
            uint remainder = n - d;
            uint significand = 1u;
            [loop] for (uint bit = 0u; bit < 23u; ++bit) {
                remainder <<= 1u;
                significand <<= 1u;
                if (remainder >= d) {
                    remainder -= d;
                    significand |= 1u;
                }
            }
            const uint doubled = remainder << 1u;
            if (doubled > d || (doubled == d && (significand & 1u) != 0u)) ++significand;
            if (significand == 0x01000000u) {
                significand >>= 1u;
                ++exponent;
            }
            if (exponent <= 254) resultBits = ((uint)exponent << 23u) | (significand & 0x007fffffu);
        }
    }

    return resultBits != 0u;
}

#endif
