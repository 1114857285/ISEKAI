#include "../../IsekaiOldRuinsProgress.h"

using namespace IsekaiOldRuins;

constexpr EntityIdentity scout{42, 3};
static_assert(Matches(scout, {42, 3}), "the current named scout is actionable");
static_assert(!Matches(scout, {42, 2}), "an earlier generation cannot unlock the seal");
static_assert(!Matches(scout, {43, 3}), "a second actor at the same position is not the scout");
static_assert(!Matches({}, {}), "an unbound target always fails closed");

constexpr bool BeforeContract() {
    Facts facts{};
    facts.scoutDefeated = true;  // exact physical combat result, before accepting
    if (InspectChest(facts) != Chest::RequiresContract || CanReport(facts) || !SanctumGateSolid(facts)) return false;
    facts.accepted = true;
    return InspectChest(facts) == Chest::Open && !CanReport(facts) && SanctumGateSolid(facts);
}
static_assert(BeforeContract(), "recording the scout before accepting never grants an early chest or loses the battle");
static_assert(InspectChest({true, false, false, false}) == Chest::GuardAlive,
    "acceptance alone cannot open the chest");

constexpr Facts witnessed{true, true, true, false};
constexpr Facts reported{true, true, true, true};
static_assert(InspectChest(witnessed) == Chest::AlreadyOpened, "the saved positive chest state forbids duplicate grants");
static_assert(HasEvidence(witnessed) && CanReport(witnessed), "reported evidence is independent of physical inventory");
static_assert(!CanReport(reported), "re-entry or duplicate confirmation does not report twice");
static_assert(LoadRelicCount(witnessed, true, 0) == 0, "save can explicitly record that no physical shard remains");
static_assert(LoadRelicCount(witnessed, false, 0) == 1, "legacy positive chest evidence migrates a missing count only");
static_assert(LoadRelicCount(reported, true, 2) == 2, "saved inventory count is not rewritten");
static_assert(LoadRelicCount({}, false, 0) == 0, "migration cannot grant an unopened relic");

static_assert(SanctumGateSolid({true, true, false, false}), "the scout telegraph clears the chest, not the return door");
static_assert(!SanctumGateSolid(witnessed), "the actual opening clears the sanctum aperture");
static_assert(!CanUseShortcut({}, true, 7.35f), "route cannot be activated before the chest opens");
static_assert(!CanUseShortcut(witnessed, true, 5.05f), "inside the courtyard cannot reverse-use the grate");
static_assert(!CanUseShortcut(witnessed, false, 7.35f), "an out-of-layer actor cannot use the gate");
static_assert(CanUseShortcut(witnessed, true, 7.35f), "the passage side allows the same ordinary interaction after opening");

int main() { return 0; }
