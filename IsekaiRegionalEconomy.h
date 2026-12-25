#pragma once

#include "IsekaiLivingMarketEconomy.h"
#include <cctype>
#include <cstdlib>
#include <map>
#include <sstream>

// AI_NAV_REGIONAL_ECONOMY
// Game-owned accounts, sources and shipments. Scene owns movement, never stock.
namespace IsekaiRegionalEconomy
{
    using Good = IsekaiLivingMarket::Good;
    using Economy = IsekaiLivingMarket::Economy;
    using Actor = IsekaiLivingMarket::Actor;
    inline constexpr std::size_t RegionCount = 2;
    inline constexpr std::size_t CarrierCount = 3;
    inline constexpr int CarrierCapacity = 6;
    inline constexpr int CounterCapacity = 64;
    inline constexpr int CarrierInitialGold = 48;
    inline constexpr int WagePerUnloadedUnit = 1;
    inline constexpr std::array<const char*, RegionCount> RegionKeys = { "greenfall", "ironford" };
    inline constexpr std::array<const char*, CarrierCount> CarrierKeys = { "trader", "ironford", "visible_caravan" };
    inline constexpr std::array<const char*, 4> ActorKeys = { "gatherer", "apothecary", "kitchen", "merchant" };

    struct Carrier
    {
        Actor account;
        bool initialized = false;
        bool active = false;
        int sourceRegion = 0;
        int destinationRegion = 1;
        std::uint64_t voyages = 0;
        std::uint64_t deliveredUnits = 0;
        std::uint64_t spentGold = 0;
        std::uint64_t receivedGold = 0;
        std::uint64_t wagesPaid = 0;
        std::array<std::uint64_t, IsekaiLivingMarket::GoodCount> loaded{}, unloaded{}, lost{};
    };

    struct World
    {
        std::array<Economy, RegionCount> regions{};
        std::array<Carrier, CarrierCount> carriers{};
        // These are additional natural sources, not merchant stock. Herbs retain
        // the original bounded patch/recovery rule in regions[0].
        std::array<std::array<int, IsekaiLivingMarket::GoodCount>, RegionCount> sourceStock{};
        std::array<std::array<std::uint64_t, IsekaiLivingMarket::GoodCount>, RegionCount> produced{},
            exported{}, unloaded{};
        std::array<std::int64_t, RegionCount> regionGoldFlow{};
        std::array<std::uint64_t, RegionCount> wagesPaid{};
        std::array<std::uint64_t, IsekaiLivingMarket::GoodCount> lost{};
    };

    inline int RegionIndex(const std::string& layer) noexcept
    {
        if (layer == "greenfall" || layer == "GreenfallLocalScene") return 0;
        if (layer == "ironford") return 1;
        return -1;
    }

    inline void ResetRegion(Economy& economy, std::size_t region)
    {
        IsekaiLivingMarket::Reset(economy);
        if (region == 1)
        {
            economy.herbPatch = 0;
            for (auto& actor : economy.actors) actor.stock.fill(0);
            IsekaiLivingMarket::Merchant(economy).stock = { 0, 20, 3, 20, 0, 0, 0, 0 };
            economy.actors[0].activity = "Gathering materials";
            economy.actors[2].activity = "Gathering gel";
        }
    }

    inline void Reset(World& world)
    {
        world = World{};
        for (std::size_t region = 0; region < RegionCount; ++region) ResetRegion(world.regions[region], region);
        world.sourceStock[0][IsekaiLivingMarket::Index(Good::Trout)] = 24;
        world.sourceStock[1][IsekaiLivingMarket::Index(Good::Gel)] = 16;
        world.sourceStock[1][IsekaiLivingMarket::Index(Good::Material)] = 24;
        for (auto& carrier : world.carriers)
        {
            carrier.account.gold = CarrierInitialGold;
            carrier.account.activity = "Awaiting demand";
        }
    }

    inline int CargoCount(const World& world, std::size_t account) noexcept
    {
        if (account >= CarrierCount) return 0;
        int total = 0;
        for (int stock : world.carriers[account].account.stock) total += stock;
        return total;
    }

    inline std::uint64_t TotalUnloaded(const World& world) noexcept
    {
        std::uint64_t total = 0;
        for (const auto& carrier : world.carriers) total += carrier.deliveredUnits;
        return total;
    }

    inline std::uint64_t TotalLost(const World& world) noexcept
    {
        std::uint64_t total = 0;
        for (auto count : world.lost) total += count;
        return total;
    }

    inline std::int64_t TotalGold(const World& world) noexcept
    {
        std::int64_t total = 0;
        for (const auto& region : world.regions) for (const auto& actor : region.actors) total += actor.gold;
        for (const auto& carrier : world.carriers) total += carrier.account.gold;
        return total;
    }

    // Checks the complete connected ledger, including every in-transit item.
    // Count limits are deliberately far above gameplay capacities but below
    // arithmetic overflow. Invalid restore candidates never become live state.
    inline bool Validate(const World& world) noexcept
    {
        constexpr std::uint64_t limit = 1000000000;
        std::array<std::uint64_t, IsekaiLivingMarket::GoodCount> loads{}, unloads{}, losses{};
        std::uint64_t totalWages = 0;
        std::int64_t carrierCashDelta = 0;
        for (const auto& carrier : world.carriers)
        {
            if (carrier.account.gold < 0 || carrier.account.gold > 1000000 ||
                carrier.sourceRegion < 0 || carrier.sourceRegion >= 2 ||
                carrier.destinationRegion != 1 - carrier.sourceRegion ||
                carrier.voyages > limit || carrier.deliveredUnits > limit || carrier.spentGold > limit ||
                carrier.receivedGold > limit || carrier.wagesPaid > limit ||
                (!carrier.initialized && (carrier.active || carrier.voyages != 0))) return false;
            std::uint64_t delivered = 0;
            std::uint64_t loaded = 0;
            std::uint64_t minimumSpent = 0, maximumSpent = 0, minimumReceived = 0, maximumReceived = 0;
            int cargo = 0;
            for (std::size_t good = 0; good < IsekaiLivingMarket::GoodCount; ++good)
            {
                const int stock = carrier.account.stock[good];
                if (stock < 0 || stock > CarrierCapacity || carrier.loaded[good] > limit ||
                    carrier.unloaded[good] > limit || carrier.lost[good] > limit ||
                    carrier.loaded[good] != static_cast<std::uint64_t>(stock) + carrier.unloaded[good] + carrier.lost[good]) return false;
                loads[good] += carrier.loaded[good];
                unloads[good] += carrier.unloaded[good];
                losses[good] += carrier.lost[good];
                delivered += carrier.unloaded[good];
                loaded += carrier.loaded[good];
                minimumSpent += carrier.loaded[good] * static_cast<unsigned>(IsekaiLivingMarket::Detail::MinimumBid[good] + 3);
                maximumSpent += carrier.loaded[good] * static_cast<unsigned>(IsekaiLivingMarket::Detail::MaximumBid[good] + 3);
                minimumReceived += carrier.unloaded[good] * static_cast<unsigned>(IsekaiLivingMarket::Detail::MinimumBid[good]);
                maximumReceived += carrier.unloaded[good] * static_cast<unsigned>(IsekaiLivingMarket::Detail::MaximumBid[good]);
                cargo += stock;
            }
            if (cargo > CarrierCapacity || delivered != carrier.deliveredUnits ||
                delivered > carrier.voyages * CarrierCapacity || loaded > (carrier.voyages + 1) * CarrierCapacity ||
                carrier.spentGold < minimumSpent || carrier.spentGold > maximumSpent ||
                carrier.receivedGold < minimumReceived || carrier.receivedGold > maximumReceived ||
                carrier.wagesPaid != delivered || (!carrier.active && cargo != 0) ||
                (!carrier.initialized && (loaded != 0 || cargo != 0 || carrier.spentGold != 0 || carrier.receivedGold != 0 || carrier.wagesPaid != 0))) return false;
            const std::int64_t delta = static_cast<std::int64_t>(carrier.receivedGold) -
                static_cast<std::int64_t>(carrier.spentGold) - static_cast<std::int64_t>(carrier.wagesPaid);
            if (carrier.account.gold != CarrierInitialGold + delta) return false;
            carrierCashDelta += delta;
            totalWages += carrier.wagesPaid;
        }
        std::array<std::uint64_t, IsekaiLivingMarket::GoodCount> exports{}, imports{};
        std::int64_t regionCashFlow = 0;
        std::uint64_t regionWages = 0;
        for (std::size_t region = 0; region < RegionCount; ++region)
        {
            const auto& economy = world.regions[region];
            if (!IsekaiLivingMarket::Detail::ValidAccounts(economy) || !std::isfinite(economy.lastTickTime) ||
                economy.lastTickTime < 0.0 || economy.ticks > limit || economy.herbsHarvested > limit ||
                economy.tonicsBrewed > limit || economy.mealsConsumed > limit || economy.tonicsConsumed > limit ||
                (!economy.clockInitialized && (economy.ticks != 0 || economy.lastTickTime != 0.0)) ||
                world.wagesPaid[region] > limit || world.regionGoldFlow[region] < -3000000000ll || world.regionGoldFlow[region] > 3000000000ll) return false;
            if (economy.herbsHarvested > economy.ticks * 2 || economy.tonicsBrewed > economy.ticks ||
                economy.mealsConsumed > economy.ticks / 2 + economy.ticks / 3 ||
                economy.tonicsConsumed > economy.ticks / 4 + economy.ticks / 6 ||
                (region == 0 && economy.herbsHarvested + economy.herbPatch > 24 + economy.ticks / 4) ||
                (region == 1 && (economy.herbPatch != 0 || economy.herbsHarvested != 0))) return false;
            Economy seed;
            ResetRegion(seed, region);
            std::array<std::int64_t, IsekaiLivingMarket::GoodCount> expected{}, actual{};
            std::int64_t cash = 0;
            for (std::size_t good = 0; good < IsekaiLivingMarket::GoodCount; ++good)
            {
                const int sourceCapacity = region == 0 && good == IsekaiLivingMarket::Index(Good::Trout) ? 24 :
                    region == 1 && good == IsekaiLivingMarket::Index(Good::Gel) ? 16 :
                    region == 1 && good == IsekaiLivingMarket::Index(Good::Material) ? 24 : 0;
                if (world.sourceStock[region][good] < 0 || world.sourceStock[region][good] > sourceCapacity ||
                    world.produced[region][good] > limit || world.produced[region][good] > economy.ticks ||
                    world.produced[region][good] + static_cast<std::uint64_t>(world.sourceStock[region][good]) != static_cast<std::uint64_t>(sourceCapacity) ||
                    world.exported[region][good] > limit || world.unloaded[region][good] > limit ||
                    economy.playerBought[good] > limit || economy.playerSold[good] > limit) return false;
                for (std::size_t actor = 0; actor < economy.actors.size(); ++actor)
                {
                    if (economy.actors[actor].stock[good] > 1000000) return false;
                    expected[good] += seed.actors[actor].stock[good];
                    actual[good] += economy.actors[actor].stock[good];
                }
                expected[good] += static_cast<std::int64_t>(world.produced[region][good]) +
                    static_cast<std::int64_t>(economy.playerSold[good]) - static_cast<std::int64_t>(economy.playerBought[good]) +
                    static_cast<std::int64_t>(world.unloaded[region][good]) - static_cast<std::int64_t>(world.exported[region][good]);
                exports[good] += world.exported[region][good];
                imports[good] += world.unloaded[region][good];
            }
            for (const auto& actor : economy.actors)
            {
                if (actor.gold > 1000000) return false;
                cash += actor.gold;
            }
            if (cash != std::int64_t{408} + economy.playerGoldFlow + world.regionGoldFlow[region]) return false;
            expected[0] += static_cast<std::int64_t>(economy.herbsHarvested) - static_cast<std::int64_t>(economy.tonicsBrewed);
            expected[1] -= static_cast<std::int64_t>(economy.tonicsBrewed);
            expected[7] += static_cast<std::int64_t>(economy.tonicsBrewed) - static_cast<std::int64_t>(economy.tonicsConsumed);
            for (std::size_t good : { std::size_t{0}, std::size_t{1}, std::size_t{2}, std::size_t{3}, std::size_t{7} })
                if (expected[good] != actual[good]) return false;
            if (actual[4] + actual[5] + actual[6] != expected[4] + expected[5] + expected[6] - static_cast<std::int64_t>(economy.mealsConsumed)) return false;
            regionCashFlow += world.regionGoldFlow[region];
            regionWages += world.wagesPaid[region];
        }
        if (regionCashFlow + carrierCashDelta != 0 || totalWages != regionWages) return false;
        for (std::size_t good = 0; good < IsekaiLivingMarket::GoodCount; ++good)
            if (loads[good] != exports[good] || unloads[good] != imports[good] || world.lost[good] != losses[good]) return false;
        return true;
    }

    namespace Detail
    {
        inline void Load(World& world, Carrier& carrier)
        {
            auto& source = world.regions[static_cast<std::size_t>(carrier.sourceRegion)];
            // Price each marginal unit as if this carrier unloaded its current
            // cargo now. This is a forecast, not a reservation or a market write.
            auto destination = world.regions[static_cast<std::size_t>(carrier.destinationRegion)];
            auto& forecastBuyer = IsekaiLivingMarket::Merchant(destination);
            int capacity = CarrierCapacity;
            std::uint64_t loaded = 0;
            for (std::size_t good = 0; good < IsekaiLivingMarket::GoodCount; ++good)
            {
                const int stock = carrier.account.stock[good];
                capacity -= stock;
                loaded += carrier.loaded[good];
                for (int unit = 0; unit < stock && forecastBuyer.stock[good] < CounterCapacity; ++unit)
                {
                    const int bid = IsekaiLivingMarket::Bid(destination, static_cast<Good>(good));
                    if (forecastBuyer.gold < bid) break;
                    forecastBuyer.gold -= bid;
                    ++forecastBuyer.stock[good];
                }
            }
            // Waiting at the gate can retry an unfilled shipment, but not
            // reset the same leg's purchasing budget after cargo has been lost.
            const auto remainingLoad = (carrier.voyages + 1) * CarrierCapacity - loaded;
            capacity = (std::min)(capacity, static_cast<int>((std::min)(remainingLoad, std::uint64_t{CarrierCapacity})));
            // Prefer the largest real price gap, recalculating both quotes after
            // every marginal purchase. No synthetic freight reward or subsidy.
            while (capacity > 0)
            {
                // Break-even loads pay local wages and keep thin early routes
                // moving; do not buy freight already quoted at a net loss.
                int bestMargin = -1;
                Good selected = Good::Count;
                for (std::size_t good = 0; good < IsekaiLivingMarket::GoodCount; ++good)
                {
                    const Good item = static_cast<Good>(good);
                    const int price = IsekaiLivingMarket::Ask(source, item);
                    const int bid = IsekaiLivingMarket::Bid(destination, item);
                    const int margin = bid - price - WagePerUnloadedUnit;
                    if (IsekaiLivingMarket::Merchant(source).stock[good] > 0 && carrier.account.gold >= price &&
                        forecastBuyer.stock[good] < CounterCapacity && forecastBuyer.gold >= bid && margin > bestMargin)
                    {
                        bestMargin = margin;
                        selected = item;
                    }
                }
                if (selected == Good::Count) break;
                const auto good = IsekaiLivingMarket::Index(selected);
                const int price = IsekaiLivingMarket::Ask(source, selected);
                const int forecastBid = IsekaiLivingMarket::Bid(destination, selected);
                if (!IsekaiLivingMarket::Detail::Transfer(IsekaiLivingMarket::Merchant(source), carrier.account, selected, price)) break;
                forecastBuyer.gold -= forecastBid;
                ++forecastBuyer.stock[good];
                ++carrier.loaded[good];
                ++world.exported[static_cast<std::size_t>(carrier.sourceRegion)][good];
                carrier.spentGold += static_cast<std::uint64_t>(price);
                world.regionGoldFlow[static_cast<std::size_t>(carrier.sourceRegion)] += price;
                --capacity;
            }
            carrier.account.activity = std::any_of(carrier.account.stock.begin(), carrier.account.stock.end(),
                [](int count) { return count > 0; }) ? "Carrying goods" : "Awaiting demand";
        }

        inline void GatherAndSell(World& world, std::size_t region, std::size_t actor, Good item, const char* activity)
        {
            auto& economy = world.regions[region];
            auto& producer = economy.actors[actor];
            const auto good = IsekaiLivingMarket::Index(item);
            if (world.sourceStock[region][good] > 0 && producer.stock[good] < 6)
            {
                --world.sourceStock[region][good];
                ++producer.stock[good];
                ++world.produced[region][good];
                producer.activity = activity;
            }
            if (IsekaiLivingMarket::Merchant(economy).stock[good] >= 24)
                producer.activity = "Awaiting demand";
            else if (
                IsekaiLivingMarket::Detail::Transfer(producer, IsekaiLivingMarket::Merchant(economy), item, IsekaiLivingMarket::Bid(economy, item)))
                producer.activity = activity;
            else if (producer.stock[good] > 0) producer.activity = "Low funds";
            else if (world.sourceStock[region][good] == 0) producer.activity = "Missing ingredients";
        }

        inline void Round(World& world, std::size_t region)
        {
            auto& economy = world.regions[region];
            if (region == 0)
            {
                IsekaiLivingMarket::Detail::Round(economy);
                GatherAndSell(world, region, 2, Good::Trout, "Catching trout");
                return;
            }
            ++economy.ticks;
            IsekaiLivingMarket::Merchant(economy).activity = "Serving market";
            GatherAndSell(world, region, 0, Good::Material, "Gathering materials");
            GatherAndSell(world, region, 2, Good::Gel, "Gathering gel");
            IsekaiLivingMarket::Detail::ProduceTonic(economy);
            if (economy.ticks % 2 == 0) IsekaiLivingMarket::Detail::BuyAndConsumeSupper(economy, economy.actors[2]);
            if (economy.ticks % 3 == 0) IsekaiLivingMarket::Detail::BuyAndConsumeSupper(economy, economy.actors[0]);
            if (economy.ticks % 4 == 0) IsekaiLivingMarket::Detail::BuyAndConsumeMedicine(economy, economy.actors[0]);
            if (economy.ticks % 6 == 0) IsekaiLivingMarket::Detail::BuyAndConsumeMedicine(economy, economy.actors[2]);
        }
    }

    // A scene can bind the same stable account repeatedly. Only its first bind
    // loads cargo; a defeated account cannot be resurrected by scene recreation.
    inline bool EnsureCarrier(World& world, std::size_t account, std::size_t source)
    {
        if (account >= CarrierCount || source >= RegionCount || !Validate(world)) return false;
        if (world.carriers[account].initialized) return false;
        World candidate = world;
        auto& carrier = candidate.carriers[account];
        carrier.initialized = carrier.active = true;
        carrier.sourceRegion = static_cast<int>(source);
        carrier.destinationRegion = 1 - carrier.sourceRegion;
        Detail::Load(candidate, carrier);
        if (!Validate(candidate)) return false;
        world = std::move(candidate);
        return true;
    }

    // No synthetic arrival: only a living, empty carrier can newly purchase at
    // the actual source. Scene owns proximity/movement and checks them first.
    inline int TryLoadAtSource(World& world, std::size_t account, std::size_t atRegion)
    {
        if (account >= CarrierCount || atRegion >= RegionCount) return 0;
        const auto& previous = world.carriers[account];
        if (!previous.initialized || !previous.active ||
            previous.sourceRegion != static_cast<int>(atRegion) || CargoCount(world, account) != 0 ||
            !Validate(world)) return 0;
        World candidate = world;
        Detail::Load(candidate, candidate.carriers[account]);
        const int loaded = CargoCount(candidate, account);
        if (loaded <= 0 || !Validate(candidate)) return 0;
        world = std::move(candidate);
        return loaded;
    }

    // Called only on a physical route endpoint. A wrong/repeated endpoint is a
    // no-op. Sale and one-gold resident wage are one finite-account transaction.
    // Unsold cargo stays aboard; the next leg is prepared from this actual town.
    inline int Arrive(World& world, std::size_t account, std::size_t destination)
    {
        if (account >= CarrierCount || destination >= RegionCount || !Validate(world)) return 0;
        const auto& previous = world.carriers[account];
        if (!previous.initialized || !previous.active || previous.destinationRegion != static_cast<int>(destination)) return 0;
        World candidate = world;
        auto& carrier = candidate.carriers[account];
        if (!carrier.initialized || !carrier.active || carrier.destinationRegion != static_cast<int>(destination)) return 0;
        auto& economy = candidate.regions[destination];
        auto& merchant = IsekaiLivingMarket::Merchant(economy);
        int delivered = 0;
        for (std::size_t good = 0; good < IsekaiLivingMarket::GoodCount; ++good)
        {
            while (carrier.account.stock[good] > 0 && merchant.stock[good] < CounterCapacity)
            {
                auto& resident = economy.actors[static_cast<std::size_t>(carrier.deliveredUnits % 3)];
                if (!IsekaiLivingMarket::Detail::CanAdd(resident.gold, WagePerUnloadedUnit)) break;
                const int price = IsekaiLivingMarket::Bid(economy, static_cast<Good>(good));
                if (!IsekaiLivingMarket::Detail::Transfer(carrier.account, merchant, static_cast<Good>(good), price)) break;
                carrier.account.gold -= WagePerUnloadedUnit;
                resident.gold += WagePerUnloadedUnit;
                ++carrier.unloaded[good];
                ++candidate.unloaded[destination][good];
                ++carrier.deliveredUnits;
                carrier.wagesPaid += WagePerUnloadedUnit;
                candidate.wagesPaid[destination] += WagePerUnloadedUnit;
                carrier.receivedGold += static_cast<std::uint64_t>(price);
                candidate.regionGoldFlow[destination] += WagePerUnloadedUnit - price;
                ++delivered;
            }
        }
        ++carrier.voyages;
        carrier.sourceRegion = static_cast<int>(destination);
        carrier.destinationRegion = 1 - carrier.sourceRegion;
        if (delivered > 0) economy.lastEvent = "A caravan supplied the counter";
        Detail::Load(candidate, carrier);
        if (!Validate(candidate)) return 0;
        world = std::move(candidate);
        return delivered;
    }

    // The old scene's generic stolen crates are not these eight commodities.
    // Real losses are terminally accounted here; its recovery cannot clone them.
    inline int LoseCargo(World& world, std::size_t account, int maxUnits)
    {
        if (account >= CarrierCount || maxUnits <= 0 || !Validate(world)) return 0;
        World candidate = world;
        auto& carrier = candidate.carriers[account];
        int lost = 0;
        for (std::size_t good = 0; good < IsekaiLivingMarket::GoodCount && lost < maxUnits; ++good)
        {
            const int amount = (std::min)(carrier.account.stock[good], maxUnits - lost);
            carrier.account.stock[good] -= amount;
            carrier.lost[good] += static_cast<std::uint64_t>(amount);
            candidate.lost[good] += static_cast<std::uint64_t>(amount);
            lost += amount;
        }
        if (!Validate(candidate)) return 0;
        world = std::move(candidate);
        return lost;
    }

    inline int DefeatCarrier(World& world, std::size_t account)
    {
        if (account >= CarrierCount || !Validate(world)) return 0;
        const int lost = LoseCargo(world, account, CarrierCapacity);
        world.carriers[account].initialized = true;
        world.carriers[account].active = false;
        world.carriers[account].account.activity = "Shipment lost";
        return lost;
    }

    // Regional trades retain the old player's single gold/stock references and
    // exact fresh quotes, but also enforce the connected save/counter bounds.
    inline bool TradeWithPlayer(World& world, std::size_t region, Good good, bool playerBuys,
        int price, int& playerGold, int& playerCount)
    {
        const auto index = IsekaiLivingMarket::Index(good);
        if (region >= RegionCount || index >= IsekaiLivingMarket::GoodCount || !Validate(world) ||
            (!playerBuys && IsekaiLivingMarket::Merchant(world.regions[region]).stock[index] >= CounterCapacity)) return false;
        World candidate = world;
        int candidateGold = playerGold, candidateCount = playerCount;
        if (!IsekaiLivingMarket::TradeWithPlayer(candidate.regions[region], good, playerBuys, price, candidateGold, candidateCount) ||
            !Validate(candidate)) return false;
        world = std::move(candidate);
        playerGold = candidateGold;
        playerCount = candidateCount;
        return true;
    }

    // Both cities use the existing campaign clock. Each catches up at most 64
    // rounds, retaining backlog, with no new round on backward-clock rebasing.
    inline bool Advance(World& world, double now)
    {
        if (!std::isfinite(now) || now < 0.0 || !Validate(world)) return false;
        bool changed = false;
        for (std::size_t region = 0; region < RegionCount; ++region)
        {
            auto& economy = world.regions[region];
            if (!economy.clockInitialized || now < economy.lastTickTime)
            {
                economy.clockInitialized = true;
                economy.lastTickTime = now;
                continue;
            }
            for (int round = 0; round < IsekaiLivingMarket::MaxRoundsPerAdvance &&
                now - economy.lastTickTime >= IsekaiLivingMarket::RoundSeconds; ++round)
            {
                const double next = economy.lastTickTime + IsekaiLivingMarket::RoundSeconds;
                if (!std::isfinite(next) || next <= economy.lastTickTime || economy.ticks >= 1000000000) break;
                World candidate = world;
                Detail::Round(candidate, region);
                candidate.regions[region].lastTickTime = next;
                if (!Validate(candidate)) break; // Never advance into an unrestorable counter/account state.
                world = std::move(candidate);
                changed = true;
            }
        }
        return changed;
    }

    namespace JsonDetail
    {
        struct Value
        {
            enum class Type { Object, Number, String, Boolean } type = Type::Object;
            std::string text;
            std::map<std::string, Value> fields;
        };

        // Bounded JSON reader for this game-owned save block. Numbers retain
        // their original token so integers cannot silently accept 1.5/1e2.
        class Reader
        {
            const std::string& input;
            std::size_t position = 0;
            void Space() { while (position < input.size() && std::isspace(static_cast<unsigned char>(input[position]))) ++position; }
            bool String(std::string& out)
            {
                if (position >= input.size() || input[position++] != '"') return false;
                while (position < input.size())
                {
                    char c = input[position++];
                    if (c == '"') return true;
                    if (static_cast<unsigned char>(c) < 32) return false;
                    if (c != '\\') { out += c; continue; }
                    if (position >= input.size()) return false;
                    c = input[position++];
                    switch (c)
                    {
                    case '"': case '\\': case '/': out += c; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break;
                    case 't': out += '\t'; break;
                    case 'u':
                    {
                        unsigned code = 0;
                        for (int digit = 0; digit < 4; ++digit)
                        {
                            if (position >= input.size()) return false;
                            const unsigned char hex = static_cast<unsigned char>(input[position++]);
                            unsigned value = 0;
                            if (hex >= '0' && hex <= '9') value = hex - '0';
                            else if (hex >= 'a' && hex <= 'f') value = hex - 'a' + 10;
                            else if (hex >= 'A' && hex <= 'F') value = hex - 'A' + 10;
                            else return false;
                            code = code * 16 + value;
                        }
                        if (code >= 0xd800 && code <= 0xdfff) return false;
                        if (code < 0x80) out += static_cast<char>(code);
                        else if (code < 0x800)
                        {
                            out += static_cast<char>(0xc0 | (code >> 6));
                            out += static_cast<char>(0x80 | (code & 0x3f));
                        }
                        else
                        {
                            out += static_cast<char>(0xe0 | (code >> 12));
                            out += static_cast<char>(0x80 | ((code >> 6) & 0x3f));
                            out += static_cast<char>(0x80 | (code & 0x3f));
                        }
                        break;
                    }
                    default: return false;
                    }
                }
                return false;
            }
            bool Read(Value& value, int depth)
            {
                Space();
                if (position >= input.size() || depth > 8) return false;
                if (input[position] == '{')
                {
                    ++position;
                    value.type = Value::Type::Object;
                    Space();
                    if (position < input.size() && input[position] == '}') { ++position; return true; }
                    for (int fields = 0; fields < 128; ++fields)
                    {
                        Space();
                        std::string key;
                        if (!String(key)) return false;
                        Space();
                        if (position >= input.size() || input[position++] != ':') return false;
                        Value child;
                        if (!Read(child, depth + 1) || !value.fields.emplace(std::move(key), std::move(child)).second) return false;
                        Space();
                        if (position >= input.size()) return false;
                        const char separator = input[position++];
                        if (separator == '}') return true;
                        if (separator != ',') return false;
                    }
                    return false;
                }
                if (input[position] == '"')
                {
                    value.type = Value::Type::String;
                    return String(value.text);
                }
                for (const char* token : { "true", "false" })
                {
                    const std::string word(token);
                    if (input.compare(position, word.size(), word) == 0)
                    {
                        position += word.size();
                        value.type = Value::Type::Boolean;
                        value.text = word;
                        return true;
                    }
                }
                const std::size_t start = position;
                if (input[position] == '-') ++position;
                if (position >= input.size() || input[position] < '0' || input[position] > '9') return false;
                if (input[position] == '0') ++position;
                else while (position < input.size() && input[position] >= '0' && input[position] <= '9') ++position;
                if (position < input.size() && input[position] == '.')
                {
                    ++position;
                    const auto fractionalStart = position;
                    while (position < input.size() && input[position] >= '0' && input[position] <= '9') ++position;
                    if (fractionalStart == position) return false;
                }
                if (position < input.size() && (input[position] == 'e' || input[position] == 'E'))
                {
                    ++position;
                    if (position < input.size() && (input[position] == '+' || input[position] == '-')) ++position;
                    const auto exponentStart = position;
                    while (position < input.size() && input[position] >= '0' && input[position] <= '9') ++position;
                    if (exponentStart == position) return false;
                }
                value.type = Value::Type::Number;
                value.text = input.substr(start, position - start);
                return true;
            }
        public:
            explicit Reader(const std::string& text) : input(text) {}
            bool Parse(Value& value)
            {
                if (input.size() > 262144 || !Read(value, 0)) return false;
                Space();
                return position == input.size() && value.type == Value::Type::Object;
            }
        };

        inline const Value* Field(const Value& parent, const std::string& key, Value::Type type)
        {
            const auto found = parent.fields.find(key);
            return found != parent.fields.end() && found->second.type == type ? &found->second : nullptr;
        }
        inline bool Signed(const Value& object, const std::string& key, std::int64_t& out, std::int64_t minimum, std::int64_t maximum)
        {
            const Value* value = Field(object, key, Value::Type::Number);
            if (!value || value->text.empty()) return false;
            const bool negative = value->text[0] == '-';
            std::uint64_t count = 0;
            for (std::size_t i = negative ? 1 : 0; i < value->text.size(); ++i)
            {
                const char digit = value->text[i];
                if (digit < '0' || digit > '9' || count > 10000000000ull) return false;
                count = count * 10 + static_cast<unsigned>(digit - '0');
                if (count > 10000000000ull) return false;
            }
            const std::int64_t parsed = negative ? -static_cast<std::int64_t>(count) : static_cast<std::int64_t>(count);
            if (parsed < minimum || parsed > maximum) return false;
            out = parsed;
            return true;
        }
        inline bool Int(const Value& object, const std::string& key, int& out, int minimum = 0, int maximum = 1000000)
        {
            std::int64_t value = 0;
            if (!Signed(object, key, value, minimum, maximum)) return false;
            out = static_cast<int>(value);
            return true;
        }
        inline bool Count(const Value& object, const std::string& key, std::uint64_t& out)
        {
            const Value* token = Field(object, key, Value::Type::Number);
            if (!token || token->text.empty() || token->text[0] == '-') return false;
            std::int64_t value = 0;
            if (!Signed(object, key, value, 0, 1000000000)) return false;
            out = static_cast<std::uint64_t>(value);
            return true;
        }
        inline bool Bool(const Value& object, const char* key, bool& out)
        {
            const Value* value = Field(object, key, Value::Type::Boolean);
            if (!value) return false;
            out = value->text == "true";
            return true;
        }
        inline bool Text(const Value& object, const char* key, std::string& out)
        {
            const Value* value = Field(object, key, Value::Type::String);
            if (!value || value->text.size() > 128) return false;
            out = value->text;
            return true;
        }
        inline void Quoted(std::ostringstream& out, const std::string& text)
        {
            static const char* hex = "0123456789abcdef";
            out << '"';
            for (unsigned char c : text)
            {
                if (c == '"' || c == '\\') out << '\\' << static_cast<char>(c);
                else if (c < 32) out << "\\u00" << hex[c >> 4] << hex[c & 15];
                else out << static_cast<char>(c);
            }
            out << '"';
        }
        inline void WriteActor(std::ostringstream& out, const Actor& actor)
        {
            out << "{\"gold\":" << actor.gold << ",\"activity\":";
            Quoted(out, actor.activity);
            for (std::size_t good = 0; good < IsekaiLivingMarket::GoodCount; ++good)
                out << ",\"" << IsekaiLivingMarket::GoodKeys[good] << "\":" << actor.stock[good];
            out << '}';
        }
        inline bool ReadActor(const Value& object, Actor& actor)
        {
            if (!Int(object, "gold", actor.gold) || !Text(object, "activity", actor.activity)) return false;
            for (std::size_t good = 0; good < IsekaiLivingMarket::GoodCount; ++good)
                if (!Int(object, IsekaiLivingMarket::GoodKeys[good], actor.stock[good])) return false;
            return true;
        }
        inline void WriteEconomy(std::ostringstream& out, const Economy& economy)
        {
            out << "{\"clockInitialized\":" << (economy.clockInitialized ? "true" : "false")
                << ",\"lastTickTime\":" << economy.lastTickTime << ",\"herbPatch\":" << economy.herbPatch
                << ",\"ticks\":" << economy.ticks << ",\"herbsHarvested\":" << economy.herbsHarvested
                << ",\"tonicsBrewed\":" << economy.tonicsBrewed << ",\"mealsConsumed\":" << economy.mealsConsumed
                << ",\"tonicsConsumed\":" << economy.tonicsConsumed << ",\"playerGoldFlow\":" << economy.playerGoldFlow
                << ",\"lastEvent\":";
            Quoted(out, economy.lastEvent);
            for (std::size_t good = 0; good < IsekaiLivingMarket::GoodCount; ++good)
                out << ",\"bought_" << IsekaiLivingMarket::GoodKeys[good] << "\":" << economy.playerBought[good]
                    << ",\"sold_" << IsekaiLivingMarket::GoodKeys[good] << "\":" << economy.playerSold[good];
            for (std::size_t actor = 0; actor < economy.actors.size(); ++actor)
            {
                out << ",\"" << ActorKeys[actor] << "\":";
                WriteActor(out, economy.actors[actor]);
            }
            out << '}';
        }
        inline bool ReadEconomy(const Value& object, Economy& economy)
        {
            if (!Bool(object, "clockInitialized", economy.clockInitialized) || !Int(object, "herbPatch", economy.herbPatch, 0, 24) ||
                !Int(object, "playerGoldFlow", economy.playerGoldFlow, (std::numeric_limits<int>::min)(), (std::numeric_limits<int>::max)()) ||
                !Count(object, "ticks", economy.ticks) || !Count(object, "herbsHarvested", economy.herbsHarvested) ||
                !Count(object, "tonicsBrewed", economy.tonicsBrewed) || !Count(object, "mealsConsumed", economy.mealsConsumed) ||
                !Count(object, "tonicsConsumed", economy.tonicsConsumed) || !Text(object, "lastEvent", economy.lastEvent)) return false;
            const Value* time = Field(object, "lastTickTime", Value::Type::Number);
            if (!time) return false;
            char* end = nullptr;
            economy.lastTickTime = std::strtod(time->text.c_str(), &end);
            if (end != time->text.c_str() + time->text.size() || !std::isfinite(economy.lastTickTime) || economy.lastTickTime < 0.0) return false;
            for (std::size_t good = 0; good < IsekaiLivingMarket::GoodCount; ++good)
                if (!Count(object, std::string("bought_") + IsekaiLivingMarket::GoodKeys[good], economy.playerBought[good]) ||
                    !Count(object, std::string("sold_") + IsekaiLivingMarket::GoodKeys[good], economy.playerSold[good])) return false;
            for (std::size_t actor = 0; actor < economy.actors.size(); ++actor)
            {
                const Value* objectActor = Field(object, ActorKeys[actor], Value::Type::Object);
                if (!objectActor || !ReadActor(*objectActor, economy.actors[actor])) return false;
            }
            return true;
        }
    }

    inline std::string Serialize(const World& world, int economicTrustAwarded = 0, std::uint32_t tradeCount = 0)
    {
        std::ostringstream out;
        out.precision(17);
        out << "{\"version\":2,\"valid\":" << (Validate(world) ? "true" : "false")
            << ",\"economicTrustAwarded\":" << economicTrustAwarded << ",\"tradeCount\":" << tradeCount;
        for (std::size_t region = 0; region < RegionCount; ++region)
        {
            out << ",\"" << RegionKeys[region] << "\":{\"economy\":";
            JsonDetail::WriteEconomy(out, world.regions[region]);
            out << ",\"goldFlow\":" << world.regionGoldFlow[region] << ",\"wagesPaid\":" << world.wagesPaid[region];
            for (std::size_t good = 0; good < IsekaiLivingMarket::GoodCount; ++good)
                out << ",\"source_" << IsekaiLivingMarket::GoodKeys[good] << "\":" << world.sourceStock[region][good]
                    << ",\"produced_" << IsekaiLivingMarket::GoodKeys[good] << "\":" << world.produced[region][good]
                    << ",\"exported_" << IsekaiLivingMarket::GoodKeys[good] << "\":" << world.exported[region][good]
                    << ",\"unloaded_" << IsekaiLivingMarket::GoodKeys[good] << "\":" << world.unloaded[region][good];
            out << '}';
        }
        out << ",\"carriers\":{";
        for (std::size_t index = 0; index < CarrierCount; ++index)
        {
            const auto& carrier = world.carriers[index];
            if (index != 0) out << ',';
            out << '"' << CarrierKeys[index] << "\":{\"account\":";
            JsonDetail::WriteActor(out, carrier.account);
            out << ",\"initialized\":" << (carrier.initialized ? "true" : "false") << ",\"active\":" << (carrier.active ? "true" : "false")
                << ",\"sourceRegion\":" << carrier.sourceRegion << ",\"destinationRegion\":" << carrier.destinationRegion
                << ",\"voyages\":" << carrier.voyages << ",\"deliveredUnits\":" << carrier.deliveredUnits
                << ",\"spentGold\":" << carrier.spentGold << ",\"receivedGold\":" << carrier.receivedGold << ",\"wagesPaid\":" << carrier.wagesPaid;
            for (std::size_t good = 0; good < IsekaiLivingMarket::GoodCount; ++good)
                out << ",\"loaded_" << IsekaiLivingMarket::GoodKeys[good] << "\":" << carrier.loaded[good]
                    << ",\"unloaded_" << IsekaiLivingMarket::GoodKeys[good] << "\":" << carrier.unloaded[good]
                    << ",\"lost_" << IsekaiLivingMarket::GoodKeys[good] << "\":" << carrier.lost[good];
            out << '}';
        }
        out << '}';
        for (std::size_t good = 0; good < IsekaiLivingMarket::GoodCount; ++good)
            out << ",\"lost_" << IsekaiLivingMarket::GoodKeys[good] << "\":" << world.lost[good];
        out << '}';
        return out.str();
    }

    // All parsing and validation happens on a temporary candidate. None of the
    // output references changes on malformed types, versions or conservation.
    inline bool Deserialize(const std::string& json, World& world, int& trust, std::uint32_t& tradeCount)
    {
        JsonDetail::Value root;
        int version = 0, candidateTrust = 0;
        std::uint64_t candidateTrades = 0;
        if (!JsonDetail::Reader(json).Parse(root) || !JsonDetail::Int(root, "version", version, 2, 2) ||
            !JsonDetail::Int(root, "economicTrustAwarded", candidateTrust, 0, 5) || !JsonDetail::Count(root, "tradeCount", candidateTrades)) return false;
        World candidate;
        Reset(candidate);
        for (std::size_t region = 0; region < RegionCount; ++region)
        {
            const auto* object = JsonDetail::Field(root, RegionKeys[region], JsonDetail::Value::Type::Object);
            const auto* economy = object ? JsonDetail::Field(*object, "economy", JsonDetail::Value::Type::Object) : nullptr;
            if (!object || !economy || !JsonDetail::ReadEconomy(*economy, candidate.regions[region]) ||
                !JsonDetail::Signed(*object, "goldFlow", candidate.regionGoldFlow[region], -3000000000ll, 3000000000ll) ||
                !JsonDetail::Count(*object, "wagesPaid", candidate.wagesPaid[region])) return false;
            for (std::size_t good = 0; good < IsekaiLivingMarket::GoodCount; ++good)
            {
                const std::string key = IsekaiLivingMarket::GoodKeys[good];
                if (!JsonDetail::Int(*object, "source_" + key, candidate.sourceStock[region][good]) ||
                    !JsonDetail::Count(*object, "produced_" + key, candidate.produced[region][good]) ||
                    !JsonDetail::Count(*object, "exported_" + key, candidate.exported[region][good]) ||
                    !JsonDetail::Count(*object, "unloaded_" + key, candidate.unloaded[region][good])) return false;
            }
        }
        const auto* carriers = JsonDetail::Field(root, "carriers", JsonDetail::Value::Type::Object);
        if (!carriers) return false;
        for (std::size_t index = 0; index < CarrierCount; ++index)
        {
            auto& carrier = candidate.carriers[index];
            const auto* object = JsonDetail::Field(*carriers, CarrierKeys[index], JsonDetail::Value::Type::Object);
            const auto* account = object ? JsonDetail::Field(*object, "account", JsonDetail::Value::Type::Object) : nullptr;
            if (!object || !account || !JsonDetail::ReadActor(*account, carrier.account) ||
                !JsonDetail::Bool(*object, "initialized", carrier.initialized) || !JsonDetail::Bool(*object, "active", carrier.active) ||
                !JsonDetail::Int(*object, "sourceRegion", carrier.sourceRegion, 0, 1) ||
                !JsonDetail::Int(*object, "destinationRegion", carrier.destinationRegion, 0, 1) ||
                !JsonDetail::Count(*object, "voyages", carrier.voyages) || !JsonDetail::Count(*object, "deliveredUnits", carrier.deliveredUnits) ||
                !JsonDetail::Count(*object, "spentGold", carrier.spentGold) || !JsonDetail::Count(*object, "receivedGold", carrier.receivedGold) ||
                !JsonDetail::Count(*object, "wagesPaid", carrier.wagesPaid)) return false;
            for (std::size_t good = 0; good < IsekaiLivingMarket::GoodCount; ++good)
            {
                const std::string key = IsekaiLivingMarket::GoodKeys[good];
                if (!JsonDetail::Count(*object, "loaded_" + key, carrier.loaded[good]) ||
                    !JsonDetail::Count(*object, "unloaded_" + key, carrier.unloaded[good]) ||
                    !JsonDetail::Count(*object, "lost_" + key, carrier.lost[good])) return false;
            }
        }
        for (std::size_t good = 0; good < IsekaiLivingMarket::GoodCount; ++good)
            if (!JsonDetail::Count(root, std::string("lost_") + IsekaiLivingMarket::GoodKeys[good], candidate.lost[good])) return false;
        if (!Validate(candidate)) return false;
        world = std::move(candidate);
        trust = candidateTrust;
        tradeCount = static_cast<std::uint32_t>(candidateTrades);
        return true;
    }

    // Strict legacy migration: original cash/stock/source equations are checked
    // by placing the old Greenfall ledger into an otherwise fresh network.
    inline bool MigrateLegacy(const std::string& json, World& world, int& trust, std::uint32_t& tradeCount)
    {
        JsonDetail::Value root;
        int version = 0, candidateTrust = 0;
        std::uint64_t candidateTrades = 0;
        if (!JsonDetail::Reader(json).Parse(root) || !JsonDetail::Int(root, "version", version, 1, 1) ||
            !JsonDetail::Int(root, "economicTrustAwarded", candidateTrust, 0, 5) || !JsonDetail::Count(root, "tradeCount", candidateTrades)) return false;
        World candidate;
        Reset(candidate);
        if (!JsonDetail::ReadEconomy(root, candidate.regions[0]) || !Validate(candidate)) return false;
        world = std::move(candidate);
        trust = candidateTrust;
        tradeCount = static_cast<std::uint32_t>(candidateTrades);
        return true;
    }
}
