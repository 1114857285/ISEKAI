#include "../../IsekaiRegionalEconomy.h"
#include "../../IsekaiMarketStanding.h"
#include <cstdlib>
#include <iostream>

namespace R = IsekaiRegionalEconomy;
namespace L = IsekaiLivingMarket;
static unsigned checks = 0;
static void Check(bool passed, const char* label)
{
    ++checks;
    if (!passed) { std::cerr << "FAIL " << label << " at check " << checks << '\n'; std::exit(1); }
}
static std::string Change(std::string text, const std::string& before, const std::string& after)
{
    const auto at = text.find(before);
    Check(at != std::string::npos, "mutation target exists");
    text.replace(at, before.size(), after);
    return text;
}
static void Conservation(const R::World& world)
{
    Check(R::Validate(world), "connected cash/goods/source validation");
    Check(R::TotalGold(world) == 960 + static_cast<std::int64_t>(world.regions[0].playerGoldFlow) + world.regions[1].playerGoldFlow, "global finite cash");
    Check(R::TotalUnloaded(world) == world.wagesPaid[0] + world.wagesPaid[1], "one-gold finite wage per delivered item");
    for (std::size_t carrier = 0; carrier < R::CarrierCount; ++carrier)
        Check(R::CargoCount(world, carrier) <= 6, "carrier capacity");
}
static void RoundTrip(const R::World& world)
{
    R::World restored;
    R::Reset(restored);
    int trust = -1;
    std::uint32_t trades = 99;
    const auto json = R::Serialize(world, 3, 17);
    Check(R::Deserialize(json, restored, trust, trades), "v2 serialize/deserialize executes");
    Check(R::Serialize(restored, trust, trades) == json, "v2 exact complete roundtrip");
    Check(trust == 3 && trades == 17, "v2 metadata restored");
    Conservation(restored);
}
static std::string Legacy(const L::Economy& economy)
{
    std::ostringstream out;
    out.precision(17);
    R::JsonDetail::WriteEconomy(out, economy);
    auto json = out.str();
    json.insert(1, "\"version\":1,\"economicTrustAwarded\":2,\"tradeCount\":7,");
    return json;
}
static void RoadsideRescueLocalStanding()
{
    namespace M = IsekaiMarketStanding;
    const auto failed = M::ResolveRoadsideRescue(0, false, true, false);
    const auto elsewhere = M::ResolveRoadsideRescue(0, true, false, false);
    const auto qualified = M::ResolveRoadsideRescue(0, true, true, false);
    const auto alreadyTrusted = M::ResolveRoadsideRescue(qualified.standing, true, true, false);
    const auto alreadyPerked = M::ResolveRoadsideRescue(0, true, true, true);
    const auto nearCap = M::ResolveRoadsideRescue(18, true, true, false);
    const auto atCap = M::ResolveRoadsideRescue(20, true, true, false);
    const auto distrusted = M::ResolveRoadsideRescue(-3, true, true, false);
    Check(failed.standing == 0 && !failed.newDiscount && elsewhere.standing == 0 && !elsewhere.newDiscount,
        "failure or other town rescue grants no Greenfall standing");
    Check(qualified.standing == 5 && qualified.newDiscount && alreadyTrusted.standing == 10 && !alreadyTrusted.newDiscount,
        "first neutral rescue unlocks discount; later rescues do not repeat that unlock");
    Check(alreadyPerked.standing == 5 && !alreadyPerked.newDiscount &&
        M::PurchaseDiscount(true, alreadyPerked.standing, true) == 1, "Fine Print still gives one discount, never two");
    Check(nearCap.standing == 20 && atCap.standing == 20 && !nearCap.newDiscount && !atCap.newDiscount,
        "recognition is capped at 20");
    Check(distrusted.standing == 2 && !distrusted.newDiscount, "reputation recovers without falsely promising cheaper prices");

    R::World traded;
    R::Reset(traded);
    const int greenfallAsk = L::Ask(traded.regions[0], L::Good::Gel);
    const int ironfordAsk = L::Ask(traded.regions[1], L::Good::Gel);
    const int greenfallQuote = greenfallAsk - M::PurchaseDiscount(true, qualified.standing, false);
    const int ironfordQuote = ironfordAsk - M::PurchaseDiscount(false, qualified.standing, false);
    int gold = 100, carriedGel = 0;
    Check(greenfallQuote == greenfallAsk - 1 && ironfordQuote == ironfordAsk,
        "only Greenfall's local quote is changed by the player's delivery");
    Check(R::TradeWithPlayer(traded, 0, L::Good::Gel, true, greenfallQuote, gold, carriedGel) &&
        R::TradeWithPlayer(traded, 1, L::Good::Gel, true, ironfordQuote, gold, carriedGel) &&
        carriedGel == 2 && gold == 100 - greenfallAsk + 1 - ironfordAsk,
        "normal counter transactions actually debit the local reduced price and the foreign standard price");
    Conservation(traded);
}
static std::string EconomyJson(const L::Economy& economy)
{
    std::ostringstream out;
    out.precision(17);
    R::JsonDetail::WriteEconomy(out, economy);
    return out.str();
}
static void StashCounter(R::World& world, std::size_t region)
{
    // Move existing goods within one region; fixture setup never creates stock.
    auto& economy = world.regions[region];
    for (std::size_t good = 0; good < L::GoodCount; ++good)
    {
        economy.actors[0].stock[good] += L::Merchant(economy).stock[good];
        L::Merchant(economy).stock[good] = 0;
    }
    Conservation(world);
}
static void SetCounterGold(R::World& world, std::size_t region, int amount)
{
    auto& economy = world.regions[region];
    const int difference = L::Merchant(economy).gold - amount;
    Check(amount >= 0 && economy.actors[0].gold + difference >= 0, "finite counter-budget fixture");
    economy.actors[0].gold += difference;
    L::Merchant(economy).gold = amount;
    Conservation(world);
}
static void PlayerSupply(R::World& world, std::size_t region, L::Good good, int amount,
    int& playerGold, int& playerItems)
{
    for (int item = 0; item < amount; ++item)
    {
        const int beforeGold = playerGold, beforeItems = playerItems;
        const int beforeStock = L::Merchant(world.regions[region]).stock[L::Index(good)];
        const int price = L::Bid(world.regions[region], good);
        Check(R::TradeWithPlayer(world, region, good, false, price, playerGold, playerItems),
            "player actually supplies the live counter through normal trade rules");
        Check(playerGold == beforeGold + price && playerItems == beforeItems - 1 &&
            L::Merchant(world.regions[region]).stock[L::Index(good)] == beforeStock + 1,
            "player supply moves the same item and exact live payment");
        Conservation(world);
    }
}
static void DemandDrivenLoading()
{
    R::World waiting;
    R::Reset(waiting);
    StashCounter(waiting, 0);
    SetCounterGold(waiting, 1, 8);
    Check(R::EnsureCarrier(waiting, 0, 0) && R::CargoCount(waiting, 0) == 0,
        "empty source binds a living empty carrier without synthetic cargo");
    const auto empty = R::Serialize(waiting);
    for (int attempt = 0; attempt < 8; ++attempt)
        Check(R::TryLoadAtSource(waiting, 0, 0) == 0 && R::Serialize(waiting) == empty,
            "repeated empty-source attempts are complete no-ops");
    Check(R::TryLoadAtSource(waiting, 0, 1) == 0 && R::TryLoadAtSource(waiting, 0, 2) == 0 &&
        R::TryLoadAtSource(waiting, R::CarrierCount, 0) == 0 && R::TryLoadAtSource(waiting, 1, 0) == 0 &&
        R::Serialize(waiting) == empty, "wrong source invalid account and unbound carrier reject without writes");

    int supplierGold = 0, supplierTrout = 18;
    PlayerSupply(waiting, 0, L::Good::Trout, 6, supplierGold, supplierTrout);
    Check(L::Ask(waiting.regions[0], L::Good::Trout) == 7 &&
        L::Bid(waiting.regions[1], L::Good::Trout) == 8, "supplied trout fixture exactly covers the unload wage");
    const auto destinationBefore = EconomyJson(waiting.regions[1]);
    const auto importsBefore = waiting.unloaded[1];
    const auto destinationFlowBefore = waiting.regionGoldFlow[1];
    const auto wagesBefore = waiting.wagesPaid;
    const auto carrierBefore = waiting.carriers[0];
    const int sourceGoldBefore = L::Merchant(waiting.regions[0]).gold;
    Check(R::TryLoadAtSource(waiting, 0, 0) == 1, "actual player supply enables one projected break-even purchase");
    Check(R::CargoCount(waiting, 0) == 1 && waiting.carriers[0].account.stock[L::Index(L::Good::Trout)] == 1 &&
        L::Merchant(waiting.regions[0]).stock[L::Index(L::Good::Trout)] == 5 &&
        waiting.carriers[0].account.gold == carrierBefore.account.gold - 7 &&
        L::Merchant(waiting.regions[0]).gold == sourceGoldBefore + 7,
        "retry buys an actual source item with finite carrier money");
    Check(EconomyJson(waiting.regions[1]) == destinationBefore && waiting.unloaded[1] == importsBefore &&
        waiting.regionGoldFlow[1] == destinationFlowBefore && waiting.wagesPaid == wagesBefore &&
        waiting.carriers[0].voyages == carrierBefore.voyages &&
        waiting.carriers[0].deliveredUnits == carrierBefore.deliveredUnits &&
        waiting.carriers[0].sourceRegion == 0 && waiting.carriers[0].destinationRegion == 1,
        "departure planning neither settles arrival nor spends destination money or wages");
    const auto aboard = R::Serialize(waiting);
    Check(R::TryLoadAtSource(waiting, 0, 0) == 0 && R::TryLoadAtSource(waiting, 0, 1) == 0 &&
        R::Serialize(waiting) == aboard, "loaded or wrong-station retry cannot buy twice");
    Conservation(waiting);
    RoundTrip(waiting);

    // Repeated loss/replenishment at the same source spends the existing leg's
    // six-unit allowance, not a new voyage or a fresh six-unit allowance.
    for (int purchase = 1; purchase < R::CarrierCapacity; ++purchase)
    {
        Check(R::LoseCargo(waiting, 0, 1) == 1, "one real unit leaves the replenishment carrier");
        PlayerSupply(waiting, 0, L::Good::Trout, 1, supplierGold, supplierTrout);
        Check(R::TryLoadAtSource(waiting, 0, 0) == 1, "same-leg empty source reload uses remaining quota");
        Check(waiting.carriers[0].voyages == 0 && waiting.carriers[0].wagesPaid == 0 &&
            waiting.carriers[0].loaded[L::Index(L::Good::Trout)] == static_cast<std::uint64_t>(purchase + 1),
            "same-leg retry never fabricates voyages or unload wages");
        Conservation(waiting);
    }
    Check(R::LoseCargo(waiting, 0, 1) == 1, "last quota unit is explicitly lost");
    PlayerSupply(waiting, 0, L::Good::Trout, 1, supplierGold, supplierTrout);
    const auto exhausted = R::Serialize(waiting);
    Check(R::TryLoadAtSource(waiting, 0, 0) == 0 && R::Serialize(waiting) == exhausted,
        "exhausted same-leg quota cannot duplicate loading despite profitable shelf stock");
    Check(waiting.carriers[0].loaded[L::Index(L::Good::Trout)] == 6 && R::TotalLost(waiting) == 6 &&
        R::CargoCount(waiting, 0) == 0, "all six purchases are conserved as explicit losses");
    RoundTrip(waiting);

    R::World brokeCarrier = waiting;
    Check(R::Arrive(brokeCarrier, 0, 1) == 0 && brokeCarrier.carriers[0].voyages == 1 &&
        R::CargoCount(brokeCarrier, 0) == 1 && brokeCarrier.carriers[0].account.gold == 1,
        "rule-only empty arrival prepares a finite second-leg purchase without unload wages");
    Check(R::LoseCargo(brokeCarrier, 0, 1) == 1, "broke carrier loses its one real second-leg item");
    const auto brokeBefore = R::Serialize(brokeCarrier);
    Check(R::TryLoadAtSource(brokeCarrier, 0, 1) == 0 && R::Serialize(brokeCarrier) == brokeBefore &&
        L::Merchant(brokeCarrier.regions[1]).stock[L::Index(L::Good::Gel)] > 0 &&
        brokeCarrier.carriers[0].loaded[L::Index(L::Good::Gel)] == 1,
        "insufficient carrier cash rejects despite remaining leg quota and source stock");
    RoundTrip(brokeCarrier);

    R::World defeated;
    R::Reset(defeated);
    StashCounter(defeated, 0);
    Check(R::EnsureCarrier(defeated, 0, 0), "empty defeated-carrier fixture binds");
    int defeatedSupplierGold = 0, defeatedSupplierTrout = 6;
    PlayerSupply(defeated, 0, L::Good::Trout, 6, defeatedSupplierGold, defeatedSupplierTrout);
    R::DefeatCarrier(defeated, 0);
    const auto dead = R::Serialize(defeated);
    Check(R::TryLoadAtSource(defeated, 0, 0) == 0 && R::Serialize(defeated) == dead &&
        !defeated.carriers[0].active, "profitable source retry cannot resurrect a defeated carrier");
    R::World invalid = waiting;
    invalid.regions[0].actors[0].gold = -1;
    const auto invalidBefore = R::Serialize(invalid);
    Check(R::TryLoadAtSource(invalid, 0, 0) == 0 && R::Serialize(invalid) == invalidBefore,
        "invalid connected ledger retry fails without partial writes");

    for (int destinationGold : { 0, 7, 8 })
    {
        R::World budget;
        R::Reset(budget);
        SetCounterGold(budget, 1, destinationGold);
        Check(R::EnsureCarrier(budget, 0, 0), "finite destination budget carrier binds");
        Check(R::CargoCount(budget, 0) == (destinationGold == 8 ? 1 : 0),
            "destination must afford the entire projected first purchase");
        Check(L::Merchant(budget.regions[1]).gold == destinationGold && budget.wagesPaid[1] == 0 &&
            budget.carriers[0].receivedGold == 0, "quote projection never pre-spends target cash or pays wages");
        const auto beforeRetry = R::Serialize(budget);
        Check(R::TryLoadAtSource(budget, 0, 0) == 0 && R::Serialize(budget) == beforeRetry,
            "budget rejection or nonempty hold retry is idempotent");
        Conservation(budget);
        RoundTrip(budget);
    }

    R::World lowMargin;
    R::Reset(lowMargin);
    int buyerGold = 0, buyerTrout = 3;
    PlayerSupply(lowMargin, 1, L::Good::Trout, 3, buyerGold, buyerTrout);
    Check(L::Bid(lowMargin.regions[1], L::Good::Trout) - L::Ask(lowMargin.regions[0], L::Good::Trout) == 0,
        "low-margin fixture cannot cover the unload wage");
    Check(R::EnsureCarrier(lowMargin, 0, 0) && R::CargoCount(lowMargin, 0) == 0,
        "quoted loss after unload wage is not a departure opportunity");
    const auto noProfit = R::Serialize(lowMargin);
    Check(R::TryLoadAtSource(lowMargin, 0, 0) == 0 && R::Serialize(lowMargin) == noProfit,
        "unprofitable source retries do not mutate state");
    RoundTrip(lowMargin);

    R::World breakEven;
    R::Reset(breakEven);
    buyerGold = 0;
    buyerTrout = 1;
    PlayerSupply(breakEven, 1, L::Good::Trout, 1, buyerGold, buyerTrout);
    SetCounterGold(breakEven, 1, 8);
    Check(L::Bid(breakEven.regions[1], L::Good::Trout) - L::Ask(breakEven.regions[0], L::Good::Trout) == 1,
        "break-even fixture exactly covers the resident unload wage");
    Check(R::EnsureCarrier(breakEven, 0, 0) && R::CargoCount(breakEven, 0) == 1 &&
        breakEven.carriers[0].account.gold == 41 && breakEven.wagesPaid[1] == 0,
        "break-even freight remains a legal finite-money departure without premature wages");
    RoundTrip(breakEven);

    R::World projected;
    R::Reset(projected);
    int herbSellerGold = 0, herbSellerItems = 16;
    PlayerSupply(projected, 0, L::Good::Herb, 16, herbSellerGold, herbSellerItems);
    SetCounterGold(projected, 1, 13);
    Check(L::Ask(projected.regions[0], L::Good::Herb) == 4 &&
        L::Bid(projected.regions[1], L::Good::Herb) == 7, "projected-budget fixture has several individually affordable herbs");
    const auto projectedDestination = EconomyJson(projected.regions[1]);
    Check(R::EnsureCarrier(projected, 0, 0) && R::CargoCount(projected, 0) == 1 &&
        projected.carriers[0].account.stock[L::Index(L::Good::Herb)] == 1,
        "projected purchases share the destination wallet rather than each reusing its initial balance");
    Check(EconomyJson(projected.regions[1]) == projectedDestination && projected.carriers[0].account.gold == 44,
        "budget forecast changes only actual source purchase cash");
    Conservation(projected);
    RoundTrip(projected);

    R::World competing;
    R::Reset(competing);
    const auto untouchedBuyer = EconomyJson(competing.regions[1]);
    Check(R::EnsureCarrier(competing, 0, 0) && R::CargoCount(competing, 0) == 2 &&
        competing.carriers[0].account.stock[L::Index(L::Good::Trout)] == 2,
        "marginal source and destination prices stop loading after the two break-even units");
    Check(R::EnsureCarrier(competing, 2, 0) && R::CargoCount(competing, 2) == 0 &&
        L::Merchant(competing.regions[0]).stock[L::Index(L::Good::Trout)] == 4,
        "a competing carrier sees depleted source stock instead of the first carrier's stale quote");
    int competingSupplierGold = 0, competingSupplierTrout = 2;
    PlayerSupply(competing, 0, L::Good::Trout, 2, competingSupplierGold, competingSupplierTrout);
    Check(R::TryLoadAtSource(competing, 2, 0) == 2 && R::CargoCount(competing, 0) == 2 &&
        R::CargoCount(competing, 2) == 2 &&
        L::Merchant(competing.regions[0]).stock[L::Index(L::Good::Trout)] == 4,
        "actual new player supply restarts the waiting competing carrier without duplicating either cargo");
    Check(EconomyJson(competing.regions[1]) == untouchedBuyer && R::TotalUnloaded(competing) == 0,
        "competing departure forecasts still do not claim an actual destination arrival");
    Conservation(competing);
    RoundTrip(competing);

    R::World fullCounter;
    R::Reset(fullCounter);
    SetCounterGold(fullCounter, 1, 192);
    int fullSupplierGold = 0, fullSupplierTrout = R::CounterCapacity;
    PlayerSupply(fullCounter, 1, L::Good::Trout, R::CounterCapacity, fullSupplierGold, fullSupplierTrout);
    Check(R::EnsureCarrier(fullCounter, 0, 0) && R::CargoCount(fullCounter, 0) == 0,
        "a full projected destination shelf does not attract another source purchase");
    const auto fullBefore = R::Serialize(fullCounter);
    Check(R::TryLoadAtSource(fullCounter, 0, 0) == 0 && R::Serialize(fullCounter) == fullBefore,
        "full-shelf retries leave all accounts and counters unchanged");
    RoundTrip(fullCounter);

    // Pure-rule loading is intentionally independent of Scene's physical
    // endpoint/departure authorization; these tests do not certify a route.
}
int main()
{
    RoadsideRescueLocalStanding();
    DemandDrivenLoading();
    R::World world;
    R::Reset(world);
    const auto resetBaseline = R::Serialize(world);
    Conservation(world);
    Check(R::RegionIndex("greenfall") == 0 && R::RegionIndex("GreenfallLocalScene") == 0 &&
        R::RegionIndex("ironford") == 1 && R::RegionIndex("OverworldMap") == -1, "explicit market routing");
    Check(L::Ask(world.regions[0], L::Good::Trout) < L::Bid(world.regions[1], L::Good::Trout), "Greenfall fish destination demand");
    Check(L::Ask(world.regions[1], L::Good::Gel) < L::Bid(world.regions[0], L::Good::Gel), "Ironford gel destination demand");
    RoundTrip(world);
    Check(!R::Advance(world, 0.0), "initial campaign bind no production");
    Check(R::EnsureCarrier(world, 0, 0), "bind trader source");
    const auto bound = R::Serialize(world);
    Check(!R::EnsureCarrier(world, 0, 1) && R::Serialize(world) == bound, "repeat ensure no rebuy or reset");
    Check(R::CargoCount(world, 0) > 0, "actual source purchases aboard");
    Check(R::Arrive(world, 0, 0) == 0 && R::Serialize(world) == bound, "wrong endpoint no mutation");
    const int sold = R::Arrive(world, 0, 1);
    Check(sold > 0, "actual destination buys cargo");
    Check(world.wagesPaid[1] == static_cast<std::uint64_t>(sold), "destination resident earns finite wages");
    const auto arrived = R::Serialize(world);
    Check(R::Arrive(world, 0, 1) == 0 && R::Serialize(world) == arrived, "same endpoint cannot settle again");
    Conservation(world);
    RoundTrip(world);
    Check(R::EnsureCarrier(world, 1, 1) && R::EnsureCarrier(world, 2, 0), "remaining stable carriers bind");
    const int cargoBefore = R::CargoCount(world, 1);
    Check(R::LoseCargo(world, 1, 2) == (std::min)(2, cargoBefore), "bounded actual theft");
    Conservation(world);
    const int remaining = R::CargoCount(world, 1);
    Check(R::DefeatCarrier(world, 1) == remaining && R::CargoCount(world, 1) == 0, "defeat accounts all real goods lost");
    const auto defeated = R::Serialize(world);
    Check(!R::EnsureCarrier(world, 1, 0) && R::Arrive(world, 1, 0) == 0 && R::Serialize(world) == defeated, "scene reconstruction never resurrects account");
    Check(R::DefeatCarrier(world, 1) == 0 && R::Serialize(world) == defeated, "repeat defeat no extra losses");
    Check(R::LoseCargo(world, 0, 0) == 0 && R::LoseCargo(world, 9, 6) == 0, "invalid loss no operation");
    Conservation(world);
    RoundTrip(world);

    int gold = 500, items = 4;
    for (std::size_t region = 0; region < 2; ++region)
    {
        const auto before = R::Serialize(world);
        const int beforeGold = gold, beforeItems = items;
        Check(!R::TradeWithPlayer(world, region, L::Good::Gel, false, 999, gold, items), "arbitrary player quote rejects");
        Check(before == R::Serialize(world) && gold == beforeGold && items == beforeItems, "trade reject full rollback");
        const auto price = L::Bid(world.regions[region], L::Good::Gel);
        Check(R::TradeWithPlayer(world, region, L::Good::Gel, false, price, gold, items), "player sale enters selected region only");
        const int saleGold = gold;
        Check(R::TradeWithPlayer(world, region, L::Good::Gel, true, L::Ask(world.regions[region], L::Good::Gel) - 1, gold, items), "live one-gold perk player buy");
        Check(gold < saleGold && gold <= beforeGold, "no immediate same-city roundtrip profit");
        Conservation(world);
    }
    for (int round = 1; round <= 600; ++round)
    {
        Check(R::Advance(world, round * 30.0), "two cities campaign round");
        for (std::size_t account : { std::size_t{0}, std::size_t{2} })
        {
            const auto destination = static_cast<std::size_t>(world.carriers[account].destinationRegion);
            R::Arrive(world, account, destination);
            if (round % 19 == 0) R::LoseCargo(world, account, 1);
            Conservation(world);
        }
        const auto now = R::Serialize(world);
        Check(!R::Advance(world, round * 30.0) && R::Serialize(world) == now, "same drained time idempotence");
        if (round % 50 == 0) RoundTrip(world);
    }
    Check(world.produced[0][4] > 0 && world.produced[1][1] > 0 && world.produced[1][3] > 0, "regional sources physically harvested");
    Check(world.regions[0].mealsConsumed > 0 && world.regions[1].mealsConsumed > 0, "transport supplies actual two-city consumption");
    Check(world.sourceStock[0][4] + world.produced[0][4] == 24 && world.sourceStock[1][1] + world.produced[1][1] == 16 &&
        world.sourceStock[1][3] + world.produced[1][3] == 24, "bounded finite additional natural sources");

    R::World blocked;
    R::Reset(blocked);
    Check(R::EnsureCarrier(blocked, 0, 0), "blocked carrier setup");
    // Move funds between existing destination accounts, not create/delete cash.
    blocked.regions[1].actors[0].gold += blocked.regions[1].actors[3].gold;
    blocked.regions[1].actors[3].gold = 0;
    const int held = R::CargoCount(blocked, 0);
    Check(R::Arrive(blocked, 0, 1) == 0 && R::CargoCount(blocked, 0) >= held, "broke destination retains unsold cargo");
    Check(blocked.wagesPaid[1] == 0, "no unpaid destination wage injection");
    Conservation(blocked);

    const auto beforeInvalid = R::Serialize(world, 3, 17);
    int trust = 4;
    std::uint32_t trades = 91;
    const std::array<std::string, 18> malformed = {
        Change(beforeInvalid, "\"version\":2", "\"version\":3"),
        Change(beforeInvalid, "\"version\":2", "\"version\":2.0"),
        Change(beforeInvalid, "\"version\":2", "\"version\":2e0"),
        Change(beforeInvalid, "\"version\":2", "\"version\":02"),
        Change(beforeInvalid, "\"version\":2", "\"version\":\"2\""),
        Change(beforeInvalid, "\"active\":true", "\"active\":truex"),
        Change(beforeInvalid, "\"initialized\":true", "\"initialized\":1"),
        Change(beforeInvalid, "\"source_herb\":0", "\"source_herb\":1"),
        Change(beforeInvalid, "\"herbPatch\":", "\"herbPatch\":-"),
        Change(beforeInvalid, "\"lastTickTime\":18000", "\"lastTickTime\":-1"),
        Change(beforeInvalid, "\"lastTickTime\":18000", "\"lastTickTime\":1e999"),
        Change(beforeInvalid, "\"version\":2", "\"version\":2,\"version\":2"),
        Change(beforeInvalid, "\"lost_token\":0", "\"lost_token\":-1"),
        Change(beforeInvalid, "\"produced_token\":0", "\"produced_token\":1"),
        Change(beforeInvalid, "\"gold\":" + std::to_string(world.regions[0].actors[0].gold), "\"gold\":" + std::to_string(world.regions[0].actors[0].gold + 1)),
        Change(beforeInvalid, "\"loaded_token\":0", "\"loaded_token\":18446744073709551615"),
        Change(beforeInvalid, "\"token\":0", "\"token\":1"),
        beforeInvalid + " garbage"
    };
    for (const auto& bad : malformed)
    {
        Check(!R::Deserialize(bad, world, trust, trades), "malformed or nonconserved v2 rejects");
        Check(R::Serialize(world, 3, 17) == beforeInvalid && trust == 4 && trades == 91, "restore rejects without candidate/metadata pollution");
    }
    L::Economy legacy;
    L::Reset(legacy);
    L::Advance(legacy, 0);
    L::Advance(legacy, 300);
    R::World migrated;
    R::Reset(migrated);
    Check(R::MigrateLegacy(Legacy(legacy), migrated, trust, trades), "strict v1 migration executes");
    Check(migrated.regions[0].ticks == legacy.ticks && trust == 2 && trades == 7 && !migrated.carriers[0].initialized, "legacy Greenfall retained network not double seeded");
    Conservation(migrated);
    RoundTrip(migrated);
    const auto beforeLegacyReject = R::Serialize(migrated);
    Check(!R::MigrateLegacy(Change(Legacy(legacy), "\"gold\":", "\"gold\":9"), migrated, trust, trades), "legacy inflated money rejects");
    Check(R::Serialize(migrated) == beforeLegacyReject && trust == 2 && trades == 7, "legacy rejection atomically preserves outputs");
    const auto clockBefore = migrated.regions[0].ticks;
    Check(!R::Advance(migrated, 10) && migrated.regions[0].ticks == clockBefore, "backward rebase no replay");
    Check(!R::Advance(migrated, std::numeric_limits<double>::quiet_NaN()) && !R::Advance(migrated, std::numeric_limits<double>::infinity()) && !R::Advance(migrated, -1), "nonfinite/negative clock rejects");
    Check(R::Advance(migrated, 1000000) && migrated.regions[0].ticks == clockBefore + 64, "long catchup bounded");
    Check(R::Advance(migrated, 1000000) && migrated.regions[0].ticks == clockBefore + 128, "same-time backlog retained not discarded");
    Conservation(migrated);
    R::World capped;
    R::Reset(capped);
    for (auto& region : capped.regions) { region.clockInitialized = true; region.ticks = 1000000000; }
    Conservation(capped);
    const auto cappedBefore = R::Serialize(capped);
    Check(!R::Advance(capped, 30) && R::Serialize(capped) == cappedBefore, "valid counter boundary cannot advance into an invalid save");
    R::Reset(migrated);
    Check(R::Serialize(migrated) == resetBaseline, "reset complete exact seed state");
    Conservation(migrated);
    std::cout << "Regional economy PASS " << checks << " checks (pure rules, not game/runtime validation)\n";
    return 0;
}
