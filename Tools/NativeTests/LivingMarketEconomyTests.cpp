#include "../../IsekaiLivingMarketEconomy.h"

#include <cstdlib>
#include <iostream>
#include <limits>

using namespace IsekaiLivingMarket;

namespace
{
    int checks = 0;

    void Check(bool passed, const char* message)
    {
        ++checks;
        if (!passed)
        {
            std::cerr << "FAIL: " << message << '\n';
            std::exit(1);
        }
    }

    bool Equal(const Economy& left, const Economy& right)
    {
        for (std::size_t actor = 0; actor < left.actors.size(); ++actor)
        {
            if (left.actors[actor].gold != right.actors[actor].gold ||
                left.actors[actor].stock != right.actors[actor].stock ||
                left.actors[actor].activity != right.actors[actor].activity) return false;
        }
        return left.clockInitialized == right.clockInitialized && left.lastTickTime == right.lastTickTime &&
            left.herbPatch == right.herbPatch && left.ticks == right.ticks &&
            left.herbsHarvested == right.herbsHarvested && left.tonicsBrewed == right.tonicsBrewed &&
            left.mealsConsumed == right.mealsConsumed && left.tonicsConsumed == right.tonicsConsumed &&
            left.playerGoldFlow == right.playerGoldFlow && left.playerBought == right.playerBought &&
            left.playerSold == right.playerSold && left.lastEvent == right.lastEvent;
    }

    std::int64_t Cash(const Economy& economy)
    {
        std::int64_t cash = 0;
        for (const auto& actor : economy.actors) cash += actor.gold;
        return cash;
    }

    std::int64_t Stock(const Economy& economy, Good good)
    {
        std::int64_t stock = 0;
        for (const auto& actor : economy.actors) stock += actor.stock[Index(good)];
        return stock;
    }

    void CheckConservation(const Economy& economy, const Economy& initial)
    {
        Check(Cash(economy) == Cash(initial) + economy.playerGoldFlow, "all cash transfers reconcile with player flow");
        for (std::size_t index = 0; index < GoodCount; ++index)
        {
            const Good good = static_cast<Good>(index);
            if (good == Good::Trout || good == Good::Carp || good == Good::Eel) continue;
            std::int64_t expected = Stock(initial, good) + static_cast<std::int64_t>(economy.playerSold[index]) -
                static_cast<std::int64_t>(economy.playerBought[index]);
            if (good == Good::Herb) expected += static_cast<std::int64_t>(economy.herbsHarvested) - static_cast<std::int64_t>(economy.tonicsBrewed);
            if (good == Good::Gel) expected -= static_cast<std::int64_t>(economy.tonicsBrewed);
            if (good == Good::Tonic) expected += static_cast<std::int64_t>(economy.tonicsBrewed) - static_cast<std::int64_t>(economy.tonicsConsumed);
            Check(Stock(economy, good) == expected, "each non-food commodity reconciles exactly");
        }
        std::int64_t expectedFish = 0;
        std::int64_t actualFish = 0;
        for (Good fish : { Good::Trout, Good::Carp, Good::Eel })
        {
            expectedFish += Stock(initial, fish) + static_cast<std::int64_t>(economy.playerSold[Index(fish)]) -
                static_cast<std::int64_t>(economy.playerBought[Index(fish)]);
            actualFish += Stock(economy, fish);
        }
        Check(actualFish == expectedFish - static_cast<std::int64_t>(economy.mealsConsumed), "fish only disappear through explicit meals");
        Check(economy.herbPatch >= 0 && economy.herbPatch <= HerbPatchCapacity, "natural herb source remains bounded");
        for (const auto& actor : economy.actors)
        {
            Check(actor.gold >= 0, "actors cannot overdraw");
            for (int amount : actor.stock) Check(amount >= 0, "actors cannot have negative stock");
        }
    }

    void CheckRejected(Economy& economy, Good good, bool buys, int price, int gold, int count)
    {
        const Economy before = economy;
        const int previousGold = gold;
        const int previousCount = count;
        Check(!TradeWithPlayer(economy, good, buys, price, gold, count), "invalid trade rejected");
        Check(Equal(economy, before), "rejected trade leaves complete economy unchanged");
        Check(gold == previousGold && count == previousCount, "rejected trade leaves player unchanged");
    }

    void TestResetAndQuotes()
    {
        Economy economy;
        Reset(economy);
        Check(Cash(economy) == 408, "initial NPC wallets are finite");
        Check(economy.actors[0].gold == 32 && economy.actors[1].gold == 96 &&
            economy.actors[2].gold == 120 && Merchant(economy).gold == 160, "stable actor funds/order");
        Check(Merchant(economy).stock[Index(Good::Herb)] == 8 && Merchant(economy).stock[Index(Good::Gel)] == 4 &&
            Merchant(economy).stock[Index(Good::Tonic)] == 2, "initial real raw ingredients and tonics");
        Check(economy.herbPatch == 24 && economy.ticks == 0 && !economy.clockInitialized, "reset source and clock");
        for (std::size_t index = 0; index < GoodCount; ++index)
        {
            const Good good = static_cast<Good>(index);
            for (int shelf : { 0, 1, 8, 100, (std::numeric_limits<int>::max)() })
            {
                Merchant(economy).stock[index] = shelf;
                Check(Bid(economy, good) >= 1 && Bid(economy, good) <= 24, "bid bounded even for extreme shelves");
                Check(Ask(economy, good) - Bid(economy, good) >= 3, "minimum spread survives quote clamps");
            }
        }
        Check(Bid(economy, Good::Count) == 0 && Ask(economy, static_cast<Good>(-1)) == 0, "invalid goods have no quote");
        Economy scarce;
        Reset(scarce);
        Economy glutted = scarce;
        Merchant(scarce).stock[Index(Good::Herb)] = 0;
        Merchant(glutted).stock[Index(Good::Herb)] = 24;
        Check(Bid(scarce, Good::Herb) > Bid(glutted, Good::Herb), "shelf scarcity raises herb price");
        Economy noDemand = scarce;
        noDemand.actors[1].gold = 0;
        Check(Bid(scarce, Good::Herb) >= Bid(noDemand, Good::Herb), "producer funds inform raw-material demand");
        Reset(economy);
        Economy healthy = economy;
        healthy.actors[0].stock[Index(Good::Tonic)] = 1;
        healthy.actors[2].stock[Index(Good::Tonic)] = 1;
        Check(Bid(economy, Good::Tonic) > Bid(healthy, Good::Tonic), "actual medicine need changes quote");
        Economy clean;
        Reset(clean);
        Reset(economy);
        Check(Equal(economy, clean), "reset removes all prior state");
    }

    void TestTransactions()
    {
        Economy economy;
        Reset(economy);
        const Economy initial = economy;
        int gold = 200;
        int herbs = 0;
        const int purchasePrice = Ask(economy, Good::Herb) - 1;
        Check(TradeWithPlayer(economy, Good::Herb, true, purchasePrice, gold, herbs), "discounted player purchase");
        Check(herbs == 1 && gold == 200 - purchasePrice && economy.playerBought[0] == 1, "purchase enters same supplied player inventory");
        CheckConservation(economy, initial);
        const int salePrice = Bid(economy, Good::Herb) + 1;
        Check(TradeWithPlayer(economy, Good::Herb, false, salePrice, gold, herbs), "perk player sale");
        Check(herbs == 0 && gold < 200, "perk roundtrip still loses gold");
        CheckConservation(economy, initial);

        CheckRejected(economy, Good::Herb, true, 0, 200, 0);
        CheckRejected(economy, Good::Herb, false, -1, 200, 2);
        CheckRejected(economy, Good::Herb, true, Ask(economy, Good::Herb) - 2, 200, 0);
        CheckRejected(economy, Good::Herb, false, Bid(economy, Good::Herb) + 2, 200, 1);
        CheckRejected(economy, Good::Count, true, 1, 200, 0);
        CheckRejected(economy, Good::Herb, true, Ask(economy, Good::Herb), 0, 0);
        CheckRejected(economy, Good::Herb, false, Bid(economy, Good::Herb), 200, 0);
        CheckRejected(economy, Good::Herb, true, Ask(economy, Good::Herb), -1, 0);
        CheckRejected(economy, Good::Herb, true, Ask(economy, Good::Herb), 200, -1);
        CheckRejected(economy, Good::Herb, true, Ask(economy, Good::Herb), 200, (std::numeric_limits<int>::max)());
        CheckRejected(economy, Good::Herb, false, Bid(economy, Good::Herb), (std::numeric_limits<int>::max)(), 1);
        Economy stale = economy;
        const int stalePrice = Ask(stale, Good::Herb);
        Merchant(stale).stock[Index(Good::Herb)] = 4;
        CheckRejected(stale, Good::Herb, true, stalePrice, 200, 0);
        Economy empty = economy;
        Merchant(empty).stock[Index(Good::Herb)] = 0;
        CheckRejected(empty, Good::Herb, true, Ask(empty, Good::Herb), 200, 0);
        Economy broke = economy;
        Merchant(broke).gold = 0;
        CheckRejected(broke, Good::Herb, false, Bid(broke, Good::Herb), 200, 1);
        Economy overflow = economy;
        Merchant(overflow).gold = (std::numeric_limits<int>::max)();
        CheckRejected(overflow, Good::Herb, true, Ask(overflow, Good::Herb), 200, 0);
        overflow = economy;
        overflow.playerGoldFlow = (std::numeric_limits<int>::max)();
        CheckRejected(overflow, Good::Herb, true, Ask(overflow, Good::Herb), 200, 0);
        overflow = economy;
        overflow.playerBought[0] = (std::numeric_limits<std::uint64_t>::max)();
        CheckRejected(overflow, Good::Herb, true, Ask(overflow, Good::Herb), 200, 0);

        // Exercise both roundtrip directions at every relevant stock threshold.
        for (std::size_t index = 0; index < GoodCount; ++index)
        {
            const Good good = static_cast<Good>(index);
            for (int shelf = 0; shelf < 40; ++shelf)
            {
                Economy fresh;
                Reset(fresh);
                Merchant(fresh).stock[index] = shelf;
                int wallet = 200;
                int item = 1;
                Check(TradeWithPlayer(fresh, good, false, Bid(fresh, good) + 1, wallet, item), "sell first roundtrip");
                Check(TradeWithPlayer(fresh, good, true, Ask(fresh, good) - 1, wallet, item), "buy back roundtrip");
                Check(wallet <= 200 && item == 1, "sell then buy never profitable with perks");
                if (shelf == 0) continue;
                Reset(fresh);
                Merchant(fresh).stock[index] = shelf;
                wallet = 200;
                item = 0;
                Check(TradeWithPlayer(fresh, good, true, Ask(fresh, good) - 1, wallet, item), "buy first roundtrip");
                Check(TradeWithPlayer(fresh, good, false, Bid(fresh, good) + 1, wallet, item), "sell back roundtrip");
                Check(wallet <= 200 && item == 0, "buy then sell never profitable with perks");
            }
        }
    }

    void TestAutonomousAndClock()
    {
        Economy economy;
        Reset(economy);
        const Economy initial = economy;
        Check(!Advance(economy, 100.0) && economy.ticks == 0, "first time binds without hidden catch-up");
        Check(!Advance(economy, 129.99), "fractional round remains pending");
        Check(Advance(economy, 130.0), "exact boundary advances");
        Check(economy.ticks == 1 && economy.herbsHarvested == 2 && economy.herbPatch == 22, "real source feeds harvest");
        Check(economy.tonicsBrewed == 1 && Stock(economy, Good::Gel) == 3, "one herb plus one gel becomes one tonic");
        CheckConservation(economy, initial);
        const Economy once = economy;
        Check(!Advance(economy, 130.0) && Equal(economy, once), "same campaign time is idempotent");
        Check(!Advance(economy, 90.0) && economy.ticks == once.ticks && economy.lastTickTime == 90.0, "backward clock rebases without replay");
        Check(!Advance(economy, 119.0), "rebase starts a new full interval");
        Check(Advance(economy, 120.0) && economy.ticks == 2, "forward clock resumes after rebase");
        CheckConservation(economy, initial);
        for (int round = 1; round <= 200; ++round)
        {
            Advance(economy, 120.0 + round * RoundSeconds);
            CheckConservation(economy, initial);
        }
        Check(economy.tonicsBrewed > 0 && economy.tonicsBrewed <= 4, "finite gel bounds autonomous brewery");
        Check(economy.mealsConsumed > 0 && economy.tonicsConsumed > 0, "actual residents consume meals and medicine");
        Check(economy.actors[1].activity == "Missing ingredients", "exhausted input has an explicit stopping reason");
        Check(Cash(economy) == 408, "long autonomy never injects cash or resets wallets");
        Check(Stock(economy, Good::Token) == 3 && Stock(economy, Good::Material) == 8, "unrelated goods are never destroyed");

        Economy longTime;
        Reset(longTime);
        Advance(longTime, 0.0);
        Check(Advance(longTime, 3000.5) && longTime.ticks == 64 && longTime.lastTickTime == 1920.0, "long catch-up is capped without losing backlog");
        Check(Advance(longTime, 3000.5) && longTime.ticks == 100 && longTime.lastTickTime == 3000.0, "same-time follow-up drains already-due backlog");
        const Economy drained = longTime;
        Check(!Advance(longTime, 3000.5) && Equal(longTime, drained), "drained backlog is idempotent");
        CheckConservation(longTime, initial);
        for (double invalid : { (std::numeric_limits<double>::quiet_NaN)(),
            (std::numeric_limits<double>::infinity)(), -(std::numeric_limits<double>::infinity)() })
        {
            Check(!Advance(longTime, invalid) && Equal(longTime, drained), "nonfinite time rejected without mutation");
        }
        Economy unbound;
        Reset(unbound);
        const Economy beforeInvalid = unbound;
        Check(!Advance(unbound, (std::numeric_limits<double>::quiet_NaN)()) && Equal(unbound, beforeInvalid), "nonfinite first call cannot initialize clock");
        Economy huge;
        Reset(huge);
        Advance(huge, 1.0e300);
        const Economy beforeHuge = huge;
        Check(!Advance(huge, std::nextafter(1.0e300, (std::numeric_limits<double>::infinity)())) && Equal(huge, beforeHuge), "unrepresentable interval cannot replay unchanged timestamp");

        Economy noGel;
        Reset(noGel);
        Merchant(noGel).stock[Index(Good::Gel)] = 0;
        const int apothecaryFunds = noGel.actors[1].gold;
        Advance(noGel, 0.0);
        Advance(noGel, 30.0);
        Check(noGel.tonicsBrewed == 0 && noGel.actors[1].gold == apothecaryFunds && noGel.actors[1].stock[0] == 0,
            "missing gel rejects whole producer purchase, not just final brew");
        Economy noMoney;
        Reset(noMoney);
        noMoney.actors[1].gold = 0;
        Advance(noMoney, 0.0);
        Advance(noMoney, 30.0);
        Check(noMoney.tonicsBrewed == 0 && noMoney.actors[1].activity == "Low funds", "producer wallet limits production");
        Economy noOutputDemand;
        Reset(noOutputDemand);
        Merchant(noOutputDemand).stock[Index(Good::Tonic)] = 4;
        Advance(noOutputDemand, 0.0);
        Advance(noOutputDemand, 30.0);
        Check(noOutputDemand.tonicsBrewed == 0 && noOutputDemand.actors[1].activity == "Awaiting demand", "output demand limits production");
        Economy recovery;
        Reset(recovery);
        recovery.herbPatch = 0;
        recovery.actors[0].stock[Index(Good::Herb)] = 6;
        Merchant(recovery).stock[Index(Good::Herb)] = 10;
        Merchant(recovery).stock[Index(Good::Tonic)] = 4;
        Advance(recovery, 0.0);
        Advance(recovery, 90.0);
        Check(recovery.herbPatch == 0 && recovery.herbsHarvested == 0, "source does not recover each round");
        Advance(recovery, 120.0);
        Check(recovery.herbPatch == 1 && recovery.herbsHarvested == 0, "bounded natural recovery stays in source until harvested");
    }

    void TestPlayerSupplyAndRepeat()
    {
        Economy economy;
        Reset(economy);
        const Economy initial = economy;
        Advance(economy, 0.0);
        int gold = 100;
        std::array<int, GoodCount> player{};
        player[Index(Good::Gel)] = 8;
        player[Index(Good::Trout)] = 8;
        for (int round = 1; round <= 40; ++round)
        {
            if (round % 5 == 0)
            {
                for (Good supplied : { Good::Gel, Good::Trout })
                {
                    if (player[Index(supplied)] > 0)
                        TradeWithPlayer(economy, supplied, false, Bid(economy, supplied), gold, player[Index(supplied)]);
                }
            }
            if (Merchant(economy).stock[Index(Good::Tonic)] > 0)
            {
                const int priorGold = gold;
                if (TradeWithPlayer(economy, Good::Tonic, true, Ask(economy, Good::Tonic) - 1, gold, player[Index(Good::Tonic)]))
                {
                    TradeWithPlayer(economy, Good::Tonic, false, Bid(economy, Good::Tonic) + 1, gold, player[Index(Good::Tonic)]);
                    Check(gold <= priorGold, "many player roundtrips cannot create profit");
                }
            }
            Advance(economy, round * RoundSeconds);
            CheckConservation(economy, initial);
        }
        Check(economy.playerSold[Index(Good::Gel)] > 0, "player supplied real gel to market");
        Check(economy.tonicsBrewed > 4, "player's sold gel permits further real tonic production");
        Check(economy.playerBought[Index(Good::Tonic)] > 1, "repeated market use transfers real tonics");
        Economy resetExpected;
        Reset(resetExpected);
        Reset(economy);
        Check(Equal(economy, resetExpected), "reset restores every field after autonomous/player activity");
    }
}

int main()
{
    TestResetAndQuotes();
    TestTransactions();
    TestAutonomousAndClock();
    TestPlayerSupplyAndRepeat();
    std::cout << "LivingMarketEconomyTests PASS checks=" << checks << " (rules only; no game runtime)\n";
    return 0;
}
