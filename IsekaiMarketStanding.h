#pragma once

#include <algorithm>

namespace IsekaiMarketStanding
{
    inline constexpr int GreenfallTrustedStanding = 5;

    constexpr int PurchaseDiscount(bool hasLocalStanding, int standing, bool finePrint) noexcept
    {
        return finePrint || (hasLocalStanding && standing >= GreenfallTrustedStanding) ? 1 : 0;
    }

    struct RoadsideRescueRecognition
    {
        int standing;
        bool newDiscount;
    };

    // Scene supplies the place, real trade-party identity and wounded evidence.
    // This only computes the lasting reputation and an optional one-time notice.
    constexpr RoadsideRescueRecognition ResolveRoadsideRescue(
        int standing, bool succeeded, bool deliveredWoundedTradePartyToGreenfall, bool finePrint) noexcept
    {
        if (!succeeded || !deliveredWoundedTradePartyToGreenfall) return { standing, false };
        const int next = (std::min)(20, (std::clamp)(standing, -20, 20) + 5);
        return { next, PurchaseDiscount(true, standing, finePrint) < PurchaseDiscount(true, next, finePrint) };
    }
}
