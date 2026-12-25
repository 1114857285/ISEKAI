#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>

// AI_NAV_LIVING_MARKET_ECONOMY
// Game-owned economic rules only: no Scene, ECS, SDK, wall clock or player bag.
namespace IsekaiLivingMarket
{
    enum class Good { Herb, Gel, Token, Material, Trout, Carp, Eel, Tonic, Count };
    inline constexpr std::size_t GoodCount = 8;
    enum class Role { Gatherer, Apothecary, Kitchen, Merchant };
    inline constexpr std::array<const char*, GoodCount> GoodKeys = {
        "herb", "gel", "token", "material", "trout", "carp", "eel", "tonic"
    };
    inline constexpr double RoundSeconds = 30.0;
    inline constexpr int MaxRoundsPerAdvance = 64;
    inline constexpr int HerbPatchCapacity = 24;

    struct Actor
    {
        int gold = 0;
        std::array<int, GoodCount> stock{};
        // Stable localization keys; presentation owns names and translated prose.
        std::string activity;
    };

    struct Economy
    {
        // Stable identities: gatherer, apothecary, kitchen, merchant (not ECS IDs).
        std::array<Actor, 4> actors{};
        bool clockInitialized = false;
        double lastTickTime = 0.0;
        int herbPatch = 0;
        std::uint64_t ticks = 0;
        std::uint64_t herbsHarvested = 0;
        std::uint64_t tonicsBrewed = 0;
        std::uint64_t mealsConsumed = 0;
        std::uint64_t tonicsConsumed = 0;
        // Positive = player paid NPCs; negative = NPCs paid player. Internal
        // transfers never change this: total NPC cash = initial cash + this flow.
        int playerGoldFlow = 0;
        std::array<std::uint64_t, GoodCount> playerBought{};
        std::array<std::uint64_t, GoodCount> playerSold{};
        std::string lastEvent;
    };

    inline constexpr std::size_t Index(Good good) noexcept
    {
        return static_cast<std::size_t>(good);
    }

    inline Actor& Merchant(Economy& economy) noexcept { return economy.actors[3]; }
    inline const Actor& Merchant(const Economy& economy) noexcept { return economy.actors[3]; }

    inline void Reset(Economy& economy)
    {
        economy = Economy{};
        economy.actors[0].gold = 32;
        economy.actors[0].activity = "Harvesting herbs";
        economy.actors[1].gold = 96;
        economy.actors[1].activity = "Missing ingredients";
        economy.actors[2].gold = 120;
        economy.actors[2].activity = "Buying supper";
        economy.actors[3].gold = 160;
        economy.actors[3].activity = "Serving market";
        economy.herbPatch = HerbPatchCapacity;
        economy.actors[0].stock[Index(Good::Trout)] = 1;
        economy.actors[2].stock[Index(Good::Trout)] = 2;
        Merchant(economy).stock = { 8, 4, 3, 8, 6, 3, 1, 2 };
    }

    namespace Detail
    {
        inline constexpr std::array<int, GoodCount> TargetStock = { 10, 6, 3, 8, 6, 3, 2, 4 };
        inline constexpr std::array<int, GoodCount> BaseBid = { 3, 5, 8, 4, 4, 8, 15, 18 };
        inline constexpr std::array<int, GoodCount> MinimumBid = { 1, 2, 4, 1, 1, 4, 10, 13 };
        inline constexpr std::array<int, GoodCount> MaximumBid = { 7, 9, 13, 8, 8, 12, 20, 24 };

        inline bool CanAdd(int value, int amount) noexcept
        {
            return value >= 0 && amount >= 0 && value <= (std::numeric_limits<int>::max)() - amount;
        }

        inline bool CanCount(std::uint64_t count, std::uint64_t amount = 1) noexcept
        {
            return count <= (std::numeric_limits<std::uint64_t>::max)() - amount;
        }

        inline std::int64_t FishStock(const Actor& actor) noexcept
        {
            return static_cast<std::int64_t>(actor.stock[Index(Good::Trout)]) +
                actor.stock[Index(Good::Carp)] + actor.stock[Index(Good::Eel)];
        }

        inline bool ValidAccounts(const Economy& economy) noexcept
        {
            if (economy.herbPatch < 0 || economy.herbPatch > HerbPatchCapacity) return false;
            for (const auto& actor : economy.actors)
            {
                if (actor.gold < 0) return false;
                for (int amount : actor.stock) if (amount < 0) return false;
            }
            return true;
        }

        inline int DemandPremium(const Economy& economy, Good good) noexcept
        {
            const Actor& gatherer = economy.actors[0];
            const Actor& apothecary = economy.actors[1];
            const Actor& kitchen = economy.actors[2];
            if (good == Good::Herb || good == Good::Gel)
            {
                return Merchant(economy).stock[Index(Good::Tonic)] < TargetStock[Index(Good::Tonic)] &&
                    apothecary.stock[Index(good)] == 0 && apothecary.gold >= 3 ? 1 : 0;
            }
            if (good == Good::Tonic)
            {
                int demand = 0;
                if (gatherer.stock[Index(good)] == 0 && gatherer.gold >= 16) ++demand;
                if (kitchen.stock[Index(good)] == 0 && kitchen.gold >= 16) ++demand;
                return demand;
            }
            if (good == Good::Trout || good == Good::Carp || good == Good::Eel)
            {
                return (FishStock(gatherer) == 0 && gatherer.gold >= 4 ? 1 : 0) +
                    (FishStock(kitchen) == 0 && kitchen.gold >= 4 ? 1 : 0);
            }
            return 0;
        }

        // One real item and its payment move together; no credit or replenishment.
        inline bool Transfer(Actor& seller, Actor& buyer, Good good, int price)
        {
            const std::size_t index = Index(good);
            if (index >= GoodCount || price <= 0 || seller.stock[index] <= 0 || buyer.gold < price ||
                !CanAdd(seller.gold, price) || !CanAdd(buyer.stock[index], 1)) return false;
            --seller.stock[index];
            ++buyer.stock[index];
            seller.gold += price;
            buyer.gold -= price;
            return true;
        }
    }

    // Marginal quotes use current shelf stock and actual consumer/producer needs.
    // All goods have a three-gold spread, including when a bid reaches its bound.
    // Even the supported +1 sell / -1 buy perk cannot make an immediate roundtrip
    // profitable: removing stock never lowers a bid, adding stock never raises it.
    inline int Bid(const Economy& economy, Good good) noexcept
    {
        const std::size_t index = Index(good);
        if (index >= GoodCount) return 0;
        const std::int64_t shelf = (std::max)(0, Merchant(economy).stock[index]);
        const std::int64_t pressure = (std::clamp)(
            (static_cast<std::int64_t>(Detail::TargetStock[index]) - shelf) / 2,
            std::int64_t(-4), std::int64_t(4));
        const int quoted = Detail::BaseBid[index] + static_cast<int>(pressure) + Detail::DemandPremium(economy, good);
        return (std::clamp)(quoted, Detail::MinimumBid[index], Detail::MaximumBid[index]);
    }

    inline int Ask(const Economy& economy, Good good) noexcept
    {
        const int bid = Bid(economy, good);
        return bid > 0 ? bid + 3 : 0;
    }

    // The caller supplies its existing player-gold/item-count references and a
    // freshly calculated quote. Only the base quote or a one-gold perk is legal.
    // Rejected/stale/out-of-range transactions leave accounts, counters and events
    // untouched. This module does not own or duplicate the player's inventory.
    inline bool TradeWithPlayer(Economy& economy, Good good, bool playerBuys, int price,
        int& playerGold, int& playerCount)
    {
        const std::size_t index = Index(good);
        if (index >= GoodCount || playerGold < 0 || playerCount < 0 || !Detail::ValidAccounts(economy)) return false;
        Actor& merchant = Merchant(economy);
        const int quote = playerBuys ? Ask(economy, good) : Bid(economy, good);
        if (price <= 0 || (playerBuys ? (price != quote && price != quote - 1) : (price != quote && price != quote + 1))) return false;
        const std::int64_t flow = static_cast<std::int64_t>(economy.playerGoldFlow) + (playerBuys ? price : -price);
        if (flow < (std::numeric_limits<int>::min)() || flow > (std::numeric_limits<int>::max)()) return false;
        if (playerBuys)
        {
            if (merchant.stock[index] <= 0 || playerGold < price || !Detail::CanAdd(merchant.gold, price) ||
                !Detail::CanAdd(playerCount, 1) || !Detail::CanCount(economy.playerBought[index])) return false;
            playerGold -= price;
            merchant.gold += price;
            --merchant.stock[index];
            ++playerCount;
            ++economy.playerBought[index];
        }
        else
        {
            if (playerCount <= 0 || merchant.gold < price || !Detail::CanAdd(playerGold, price) ||
                !Detail::CanAdd(merchant.stock[index], 1) || !Detail::CanCount(economy.playerSold[index])) return false;
            playerGold += price;
            merchant.gold -= price;
            ++merchant.stock[index];
            --playerCount;
            ++economy.playerSold[index];
        }
        economy.playerGoldFlow = static_cast<int>(flow);
        merchant.activity = "Serving market";
        economy.lastEvent = "Trade completed";
        return true;
    }

    namespace Detail
    {
        inline void BuyAndConsumeSupper(Economy& economy, Actor& resident)
        {
            if (!CanCount(economy.mealsConsumed)) return;
            if (FishStock(resident) == 0)
            {
                bool fishAvailable = false;
                bool bought = false;
                for (Good fish : { Good::Trout, Good::Carp, Good::Eel })
                {
                    if (Merchant(economy).stock[Index(fish)] <= 0) continue;
                    fishAvailable = true;
                    if (Transfer(Merchant(economy), resident, fish, Ask(economy, fish)))
                    {
                        bought = true;
                        break;
                    }
                }
                if (!bought)
                {
                    resident.activity = fishAvailable ? "Low funds" : "Awaiting demand";
                    return;
                }
            }
            for (Good fish : { Good::Trout, Good::Carp, Good::Eel })
            {
                if (resident.stock[Index(fish)] <= 0) continue;
                --resident.stock[Index(fish)];
                ++economy.mealsConsumed;
                resident.activity = "Buying supper";
                economy.lastEvent = "A resident bought supper";
                return;
            }
        }

        inline void BuyAndConsumeMedicine(Economy& economy, Actor& resident)
        {
            if (!CanCount(economy.tonicsConsumed)) return;
            if (resident.stock[Index(Good::Tonic)] == 0 &&
                !Transfer(Merchant(economy), resident, Good::Tonic, Ask(economy, Good::Tonic)))
            {
                resident.activity = Merchant(economy).stock[Index(Good::Tonic)] == 0 ? "Missing ingredients" : "Low funds";
                return;
            }
            --resident.stock[Index(Good::Tonic)];
            ++economy.tonicsConsumed;
            resident.activity = "Buying medicine";
            economy.lastEvent = "A resident bought medicine";
        }

        inline void ProduceTonic(Economy& economy)
        {
            Actor& apothecary = economy.actors[1];
            Actor& merchant = Merchant(economy);
            if (merchant.stock[Index(Good::Tonic)] >= TargetStock[Index(Good::Tonic)])
            {
                apothecary.activity = "Awaiting demand";
                return;
            }
            if (apothecary.stock[Index(Good::Tonic)] > 0)
            {
                apothecary.activity = Transfer(apothecary, merchant, Good::Tonic, Bid(economy, Good::Tonic)) ?
                    "Brewing tonic" : "Low funds";
                return;
            }
            const int herbsNeeded = apothecary.stock[Index(Good::Herb)] == 0 ? 1 : 0;
            const int gelNeeded = apothecary.stock[Index(Good::Gel)] == 0 ? 1 : 0;
            if (merchant.stock[Index(Good::Herb)] < herbsNeeded || merchant.stock[Index(Good::Gel)] < gelNeeded)
            {
                apothecary.activity = "Missing ingredients";
                return;
            }
            const int herbPrice = Ask(economy, Good::Herb);
            const int gelPrice = Ask(economy, Good::Gel);
            const int cost = herbsNeeded * herbPrice + gelNeeded * gelPrice;
            const int salePrice = Bid(economy, Good::Tonic);
            if (salePrice <= cost)
            {
                apothecary.activity = "Awaiting demand";
                return;
            }
            if (apothecary.gold < cost || static_cast<std::int64_t>(merchant.gold) + cost < salePrice ||
                !CanAdd(merchant.gold, cost) || !CanAdd(apothecary.gold - cost, salePrice) ||
                !CanCount(economy.tonicsBrewed))
            {
                apothecary.activity = "Low funds";
                return;
            }
            // Both inputs and output payment are preflighted together. A missing
            // gel can never leave the apothecary paying for an unusable herb.
            if (herbsNeeded != 0) Transfer(merchant, apothecary, Good::Herb, herbPrice);
            if (gelNeeded != 0) Transfer(merchant, apothecary, Good::Gel, gelPrice);
            --apothecary.stock[Index(Good::Herb)];
            --apothecary.stock[Index(Good::Gel)];
            ++apothecary.stock[Index(Good::Tonic)];
            ++economy.tonicsBrewed;
            Transfer(apothecary, merchant, Good::Tonic, salePrice);
            apothecary.activity = "Brewing tonic";
            economy.lastEvent = "A tonic was brewed";
        }

        inline void Round(Economy& economy)
        {
            ++economy.ticks;
            Actor& gatherer = economy.actors[0];
            Actor& kitchen = economy.actors[2];
            Actor& merchant = Merchant(economy);
            merchant.activity = "Serving market";
            gatherer.activity = "Harvesting herbs";
            kitchen.activity = "Serving market";
            // Renewable natural source: one leaf per four rounds, capped at 24.
            // Leaves must still be harvested into an actor inventory, not a shop.
            if (economy.ticks % 4 == 0 && economy.herbPatch < HerbPatchCapacity) ++economy.herbPatch;
            const int harvested = (std::min)({ 2, economy.herbPatch, (std::max)(0, 6 - gatherer.stock[Index(Good::Herb)]) });
            if (harvested > 0 && CanCount(economy.herbsHarvested, static_cast<std::uint64_t>(harvested)))
            {
                economy.herbPatch -= harvested;
                gatherer.stock[Index(Good::Herb)] += harvested;
                economy.herbsHarvested += static_cast<std::uint64_t>(harvested);
            }
            else
            {
                gatherer.activity = gatherer.stock[Index(Good::Herb)] >= 6 ? "Awaiting demand" : "Missing ingredients";
            }
            if (merchant.stock[Index(Good::Herb)] < TargetStock[Index(Good::Herb)] &&
                Transfer(gatherer, merchant, Good::Herb, Bid(economy, Good::Herb)))
            {
                gatherer.activity = "Selling herbs";
                economy.lastEvent = "Herbs reached the counter";
            }
            ProduceTonic(economy);
            if (economy.ticks % 2 == 0) BuyAndConsumeSupper(economy, kitchen);
            if (economy.ticks % 3 == 0) BuyAndConsumeSupper(economy, gatherer);
            if (economy.ticks % 4 == 0) BuyAndConsumeMedicine(economy, gatherer);
            if (economy.ticks % 6 == 0) BuyAndConsumeMedicine(economy, kitchen);
        }
    }

    // Existing campaign-time input only. The first call binds the clock without
    // simulating pre-campaign time; backward time rebases without a replay round.
    // Advances at most 64 due rounds and preserves fractional time/backlog. The
    // same now is idempotent once due rounds are drained; bounded catch-up calls
    // may continue draining an already-due backlog without advancing now again.
    // Return true only if at least one economic round actually ran.
    inline bool Advance(Economy& economy, double now)
    {
        if (!std::isfinite(now) || !Detail::ValidAccounts(economy)) return false;
        if (!economy.clockInitialized)
        {
            economy.clockInitialized = true;
            economy.lastTickTime = now;
            return false;
        }
        if (!std::isfinite(economy.lastTickTime)) return false;
        if (now < economy.lastTickTime)
        {
            economy.lastTickTime = now;
            return false;
        }
        bool advanced = false;
        for (int round = 0; round < MaxRoundsPerAdvance && now - economy.lastTickTime >= RoundSeconds; ++round)
        {
            const double nextTick = economy.lastTickTime + RoundSeconds;
            if (nextTick <= economy.lastTickTime || !std::isfinite(nextTick) || !Detail::CanCount(economy.ticks)) break;
            Detail::Round(economy);
            economy.lastTickTime = nextTick;
            advanced = true;
        }
        return advanced;
    }
}
