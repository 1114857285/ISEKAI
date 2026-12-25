#pragma once

#include "IsekaiGreenfallCanalGateContent.h"
#include <string_view>

namespace IsekaiGreenfallCanalGate::Anchors {

// Frozen graded-race r2 source, not a runtime certificate. The normal game
// must still validate support and opt into the candidate explicitly. XYZ are
// metres and share the content component's translation for ground and models.
inline constexpr char WorldId[] = "868645d7-0a33-42f2-9c00-d63be49baf2f";
inline constexpr char MapId[] = "canal-gate-greenfall-a2-detached-inn";
inline constexpr char GeometrySha256[] = "508da9de72f071607a9d597d623bdf96b6affd5bcced79afdff7d4e181c0136c";
inline constexpr char TerrainSha256[] = "99bfc3bf5722439720a286e2039f0656f23902dc2c3d8de106e5461d90ea194e";
inline constexpr char HandoffSha256[] = "2faac7f5c4d90d8e0b162f8a8de454b77b3e94b79fa1fab255e2d795e22db30d";
inline constexpr char RouteSha256[] = "60cbfea7e8166d53f02fd47a46ee58db559af205e8bd4f856f8a9d17188b2fac";
inline constexpr char ActivityLayoutSha256[] = "6485cf4d7df95594e0330248d39626d4eb107835bb71794acbad22b585d5ba2b";

// The prior topology case retains its identity for diagnosis. Its portal,
// route and counter anchor values agree, but it is not the graded-race r2
// composition and must never match the predicate used by new content.
namespace PriorTerrainNegative {
inline constexpr char WorldId[] = "2d24e237-180d-461a-9cc2-9dcdfc94dc67";
inline constexpr char GeometrySha256[] = "0194cb0cd1887f9db5f1b384ea14a1148083bc7a8a238dc64be54500d41b2a47";
inline constexpr char TerrainSha256[] = "099b0f52717b4248930fed5c7fa036e19fa7799a9a987a26c067e09d53c11ce6";
inline constexpr char HandoffSha256[] = "d0c4cdd98c8e57a23815d4b9698bc73fff1a979a005bc522ee689f45f3f4bba4";
inline constexpr char RouteSha256[] = "dd7d113684d357a80719a2e9900bb65e93ff4660f45c747590fcc98d549829fb";
inline constexpr char ActivityLayoutSha256[] = "6716c01dc910f30f466db90e5071eebe878a2d14ff00cee7aaf2ceb8604071b6";
} // namespace PriorTerrainNegative

inline constexpr char SettlementNode[] = "GreenfallVillage";
inline constexpr char SettlementId[] = "greenfall";
inline constexpr char EnterPortalName[] = "Isekai.Portal.EnterGreenfall";
inline constexpr char ReturnPortalName[] = "Isekai.Portal.ReturnOverworld";
inline constexpr char GuildReception[] = "Isekai.Greenfall.Guild.Interact.Reception";
inline constexpr char GuildReceptionist[] = "Isekai.Greenfall.Guild.Npc.Receptionist";
inline constexpr char InnCounter[] = "Isekai.Greenfall.Tavern.Interact.Counter";
inline constexpr char ExistingRiverLoan[] = "Isekai.Greenfall.River.Interact.LoanRod";

inline constexpr bool MatchesComposition(std::string_view world, std::string_view map, std::string_view geometry,
    std::string_view terrain) {
    return world == WorldId && map == MapId && geometry == GeometrySha256 && terrain == TerrainSha256;
}

// Compare fields from the SHA-pinned content descriptor, never from a name or
// the current folder alone. `handoff` is that descriptor's `source.handoff`.
inline constexpr bool MatchesContentIdentity(std::string_view world, std::string_view map, std::string_view geometry,
    std::string_view terrain, std::string_view handoff) {
    return MatchesComposition(world, map, geometry, terrain) && handoff == HandoffSha256;
}

enum class SupportKind { TerrainHeightfield, ConstructionFloor };
enum class Basis { WorldRoutePoint, GeometryTerrainPortal, InteriorActivityVolume };

struct Point {
    DirectX::XMFLOAT3 localFoot;
    float yawRadians;
    SupportKind supportKind;
    const char* supportPartId; // Null for the terrain owner; otherwise exact local part ID for the collider.
    Basis basis;
    const char* sourceId;

    DirectX::XMFLOAT3 ToWorld() const { return World(localFoot.x, localFoot.y, localFoot.z); }
};

inline constexpr float HalfPi = 1.57079633f, Pi = 3.14159265f;
inline constexpr char GateFloor[] = "partition-30191f5eed40b3fb.vertical-part-0";
inline constexpr char MarketFloor[] = "partition-30191f5eed40b3fb.vertical-part-1";
inline constexpr char GuildFloor[] = "partition-30191f5eed40b3fb.vertical-part-2";
inline constexpr char ApothecaryFloor[] = "partition-30191f5eed40b3fb.vertical-part-4";
inline constexpr char MillFloor[] = "partition-30191f5eed40b3fb.vertical-part-7";
inline constexpr char DockFloor[] = "partition-30191f5eed40b3fb.vertical-part-9";
inline constexpr char InnFloor[] = "partition-d828c9b0a32392a7.vertical-part-0";
inline constexpr char InnCourtFloor[] = "partition-d828c9b0a32392a7.vertical-part-4";

// The outgoing portal retains its current strategic destination. Only its
// local trigger position uses this data. Arrival is across the southern road,
// not on top of that trigger; the live receiving field must supply grounding.
inline constexpr Point EnterFromOverworld{{7.0f, -.34834267f, 27.0f}, Pi, SupportKind::TerrainHeightfield,
    nullptr, Basis::WorldRoutePoint, "road-0"};
inline constexpr Point ReturnTrigger{{1.0f, .54f, 13.525f}, 0.0f, SupportKind::ConstructionFloor,
    GateFloor, Basis::WorldRoutePoint, "building-entry-0"};

struct TerrainThreshold {
    Point threshold;
    const char* roomId;
    const char* roadId;
    const char* padId;
    DirectX::XMFLOAT3 outward;
    float widthMeters;
};
inline constexpr TerrainThreshold SouthGate{
    {{1.0f, .54f, 14.0f}, Pi, SupportKind::ConstructionFloor, GateFloor, Basis::GeometryTerrainPortal, "p-south"},
    "r-gate", "road-market-in", "p-south-pad", {0, 0, 1}, 4.8f};
inline constexpr TerrainThreshold LowBankGate{
    {{-15.0f, .54f, 22.5f}, HalfPi, SupportKind::ConstructionFloor, DockFloor, Basis::GeometryTerrainPortal, "p-back"},
    "r-dock", "road-low-bank-return", "p-back-pad", {-1, 0, 0}, 3.2f};
inline constexpr TerrainThreshold EastInnGate{
    {{10.5f, .54f, -4.0f}, Pi, SupportKind::ConstructionFloor, InnCourtFloor, Basis::GeometryTerrainPortal, "p-inn"},
    "r-inn-court", "road-inn-east", "p-inn-pad", {0, 0, 1}, 3.0f};

// Navigation observations are not contact points for unsourced services.
inline constexpr Point ArrivalCourt{{0.0f, .54f, 9.95f}, Pi, SupportKind::ConstructionFloor,
    GateFloor, Basis::WorldRoutePoint, "building-entry-1"};
inline constexpr Point MarketSpine{{-2.0f, .54f, -5.05f}, Pi, SupportKind::ConstructionFloor,
    MarketFloor, Basis::WorldRoutePoint, "building-entry-5"};
inline constexpr Point GuildInterior{{-2.0f, .54f, -20.23f}, Pi, SupportKind::ConstructionFloor,
    GuildFloor, Basis::WorldRoutePoint, "building-entry-8"};

struct Counter {
    const char* roomId;
    const char* doorId;
    const char* fixtureId;
    const char* existingInteraction; // No match here for a mechanism or whole business we have not authored.
    DirectX::XMFLOAT3 localFixtureCenter;
    DirectX::XMFLOAT3 guestSideNormal;
    Point guest;
    Point staff;
};

// Guests and workers use the CENTER of the matching activity layout's first
// and second space footprints at the real floor elevation (not its centerY).
// Facing follows the loaded fixture, with camera/contact validation still due.
inline constexpr Counter Guild{"r-guild", "d-guild", "auto-26e6647461-reception-1", GuildReception,
    {-2.0f, 1.10750008f, -24.8549995f}, {0, 0, 1},
    {{-2.0f, .54f, -23.76f}, Pi, SupportKind::ConstructionFloor, GuildFloor, Basis::InteriorActivityVolume, "auto-26e6647461-reception-1"},
    {{-2.0f, .54f, -25.975f}, 0.0f, SupportKind::ConstructionFloor, GuildFloor, Basis::InteriorActivityVolume, "auto-26e6647461-reception-1"}};
inline constexpr Counter Inn{"r-inn", "d-inn", "auto-1b54154d9d-reception-1", InnCounter,
    {24.8549995f, 1.10750008f, -6.5625f}, {-1, 0, 0},
    {{23.76f, .54f, -6.5625f}, HalfPi, SupportKind::ConstructionFloor, InnFloor, Basis::InteriorActivityVolume, "auto-1b54154d9d-reception-1"},
    {{25.975f, .54f, -6.5625f}, -HalfPi, SupportKind::ConstructionFloor, InnFloor, Basis::InteriorActivityVolume, "auto-1b54154d9d-reception-1"}};
inline constexpr Counter Apothecary{"r-apothecary", "d-apothecary", "auto-ef8c4eeed5-reception-1", nullptr,
    {-17.8549995f, 1.10750008f, -4.0f}, {1, 0, 0},
    {{-16.76f, .54f, -4.0f}, -HalfPi, SupportKind::ConstructionFloor, ApothecaryFloor, Basis::InteriorActivityVolume, "auto-ef8c4eeed5-reception-1"},
    {{-18.975f, .54f, -4.0f}, HalfPi, SupportKind::ConstructionFloor, ApothecaryFloor, Basis::InteriorActivityVolume, "auto-ef8c4eeed5-reception-1"}};
inline constexpr Counter Mill{"r-mill", "d-mill", "auto-2827ee05cb-reception-1", nullptr,
    {-23.8549995f, 1.10750008f, 8.0f}, {1, 0, 0},
    {{-22.76f, .54f, 8.0f}, -HalfPi, SupportKind::ConstructionFloor, MillFloor, Basis::InteriorActivityVolume, "auto-2827ee05cb-reception-1"},
    {{-24.975f, .54f, 8.0f}, HalfPi, SupportKind::ConstructionFloor, MillFloor, Basis::InteriorActivityVolume, "auto-2827ee05cb-reception-1"}};

// Exact-name lookup avoids reusing the desk for a different business. In
// particular, fabrication benches, herb merchant, notice board and loan rod
// need real authored service points. DockFloor is the court, NOT fishing water.
inline constexpr const Counter* FindExistingCounter(std::string_view interactableName) {
    if (interactableName == GuildReception) return &Guild;
    if (interactableName == InnCounter) return &Inn;
    return nullptr;
}

} // namespace IsekaiGreenfallCanalGate::Anchors
