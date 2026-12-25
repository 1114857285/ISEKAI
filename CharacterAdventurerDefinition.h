#pragma once

#include "GameplayTestLevel.h"
#include "CombatRosterEquipment.h"
#include "IsekaiSandboxRuntime.h"
#include <algorithm>
#include <cmath>

namespace isekai::character {

// AI_NAV_CHARACTER_ADVENTURER: role composition for humanoid field bodies.
// Profiles describe birth data, not control ownership, current HP, cooldowns,
// equipment changes, or an additional per-frame character object.
struct AdventurerShotProfile {
	EcsProjectileKind kind = EcsProjectileKind::Arrow;
	float speed = 0.0f;
	float damage = 0.0f;
	float radius = 0.0f;
	float lifetime = 0.0f;
	float launchHeight = 0.0f;
	float launchForward = 0.0f;
	float trailInterval = 0.0f;
};

struct AdventurerVocationProfile {
	GameplayVoxelActorRole silhouette;
	EcsVoxelProfession profession;
	EcsBattlefieldTacticRole tactic;
	uint32_t equipmentMask;
	float minimumHealth;
	float attackRange;
	float preferredDistance;
	float moveSpeed;
	float attackCooldown;
	float decisionSkill;
	float repositionChance;
	float slotRadius;
	float engagementDepth;
	uint8_t ordinaryComboLimit;
	AdventurerShotProfile shot;
};

inline constexpr AdventurerVocationProfile VanguardVocation{
	GameplayVoxelActorRole::Guard, EcsVoxelProfession::Vanguard,
	EcsBattlefieldTacticRole::LineShield, 0x3u, // sword and working shield
	72.0f, 1.52f, 1.20f, 2.55f, 1.48f, 0.76f, 0.48f, 3.0f, 18.0f, 2, {}
};
inline constexpr AdventurerVocationProfile RangerVocation{
	GameplayVoxelActorRole::Adventurer, EcsVoxelProfession::Ranger,
	EcsBattlefieldTacticRole::Archer, 0x4u, // right wrist/arrow nock, bow in left hand
	34.0f, 17.0f, 9.0f, 2.25f, 1.85f, 0.86f, 0.76f, 2.0f, 9.0f, 0,
	{ EcsProjectileKind::Arrow, 32.0f, 10.0f, 0.12f, 2.5f, 1.30f, 0.36f, 0.032f }
};
// The greatsword specialist inherits the vanguard's ordinary melee rules.
// It has no shield; reach, timings and contact are not invented by the arena.
inline constexpr AdventurerVocationProfile GreatswordVocation = [] {
	auto p = VanguardVocation;
	p.silhouette = GameplayVoxelActorRole::Adventurer;
	p.profession = EcsVoxelProfession::Mercenary;
	p.tactic = EcsBattlefieldTacticRole::LineSword;
	p.equipmentMask = 0x10u;
	return p;
}();
inline constexpr AdventurerVocationProfile ArcanistVocation{
	GameplayVoxelActorRole::Adventurer, EcsVoxelProfession::Arcanist,
	EcsBattlefieldTacticRole::Mage, 0x8u, // arcane staff emission socket
	48.0f, 14.0f, 7.5f, 1.95f, 2.30f, 0.79f, 0.67f, 1.8f, 8.0f, 0,
	{ EcsProjectileKind::MagicBolt, 19.0f, 16.0f, 0.22f, 2.7f, 1.52f, 0.52f, 0.055f }
};
inline constexpr AdventurerVocationProfile PriestVocation{
	GameplayVoxelActorRole::Adventurer, EcsVoxelProfession::Priest,
	EcsBattlefieldTacticRole::Support, 0x40u, // support staff; Heal is a separate tactic transaction
	48.0f, 9.0f, 5.0f, 1.83f, 3.10f, 0.65f, 0.56f, 1.7f, 7.0f, 0,
	{ EcsProjectileKind::MagicBolt, 16.0f, 5.0f, 0.18f, 2.0f, 1.35f, 0.45f, 0.060f }
};

inline constexpr const AdventurerVocationProfile* ResolveAdventurerVocationProfile(
	IsekaiSandboxGuildRole role) noexcept {
	switch (role) {
	case IsekaiSandboxGuildRole::Vanguard: return &VanguardVocation;
	case IsekaiSandboxGuildRole::Ranger: return &RangerVocation;
	case IsekaiSandboxGuildRole::Arcanist: return &ArcanistVocation;
	case IsekaiSandboxGuildRole::Priest: return &PriestVocation;
	default: return nullptr;
	}
}

struct AdventurerBirthGrowth {
	int level = 1;
	int trainingMarks = 0;
	int bond = 0;
	float healthBonus = 0.0f;
	float staminaBonus = 0.0f;
	float staminaRegenBonus = 0.0f;
};

// Configures a spawn descriptor only. Tactical party ownership, position and
// encounter cleanup remain at the caller. All tuning is in metres/seconds.
inline bool ConfigureAdventurerCombatBody(
	GameplayVoxelActorDesc& actor,
	const AdventurerVocationProfile* profile,
	EcsCombatFaction faction,
	const AdventurerBirthGrowth& growth = {}) {
	if (!profile || (faction != EcsCombatFaction::Player && faction != EcsCombatFaction::Enemy) ||
		growth.level < 0 || growth.trainingMarks < 0 || growth.bond < 0 ||
		!std::isfinite(growth.healthBonus) || !std::isfinite(growth.staminaBonus) ||
		!std::isfinite(growth.staminaRegenBonus)) return false;
	const float scaledHealth = 44.0f + 8.0f * static_cast<float>(growth.level) +
		2.0f * static_cast<float>(growth.trainingMarks) + growth.healthBonus;
	const CharacterCombatDefinition combat {
		faction, (std::max)(profile->minimumHealth, scaledHealth),
		55.0f + static_cast<float>(growth.bond) * 0.18f + growth.staminaBonus,
		EcsCombatStatsComponent{}.staminaRegenPerSecond + growth.staminaRegenBonus };
	if (!std::isfinite(scaledHealth) || !combat.IsValid()) return false;

	actor.role = profile->silhouette;
	actor.profession = profile->profession;
	actor.enemy = false; // faction is explicit; either side gets the humanoid prefab
	actor.combatant = true;
	actor.combatFaction = faction;
	actor.enemyAiEnabled = true;
	actor.ambientNpcEnabled = false;
	actor.battlefieldUnifiedVisual = true;
	actor.adventurerAnimationGraph = true;
	actor.adventurerMobilityLevel = static_cast<uint8_t>(ClampMobilityLevel((std::max)(1, growth.level)));
	actor.equipmentMaskOverride = profile->equipmentMask;
	actor.battlefieldTacticEnabled = true;
	actor.battlefieldTacticRole = profile->tactic;
	actor.battlefieldProtectBackline = false; // that flag parks this actor in the backline
	actor.battlefieldSlotRadius = profile->slotRadius;
	actor.battlefieldEngagementDepth = profile->engagementDepth;
	actor.enemyMaxHealth = combat.maxHealth;
	actor.enemyMaxStamina = combat.maxStamina;
	actor.enemyStaminaRegenPerSecond = combat.staminaRegenPerSecond;
	actor.enemyAggroRadius = 44.0f;
	actor.enemyLeashRadius = 56.0f;
	actor.enemyAttackRange = profile->attackRange;
	actor.enemyPreferredDistance = profile->preferredDistance;
	actor.enemyMoveSpeed = profile->moveSpeed;
	actor.enemyAttackCooldown = profile->attackCooldown;
	actor.enemyInitialCooldown = 0.10f + 0.04f * static_cast<float>(actor.battlefieldSlotId % 16u);
	actor.enemyTargetRefreshInterval = 0.12f;
	actor.enemyGroundProbeInterval = 0.16f;
	actor.enemyDecisionSkill = profile->decisionSkill;
	actor.enemyRepositionChance = profile->repositionChance;
	actor.requireCompleteCharacterTargets = true;
	actor.enemyAllowSweepAttack = 0;
	actor.enemyAllowPunchAttack = 0;
	actor.enemyAllowJumpAttack = 0;
	actor.enemyLightComboLimit = profile->ordinaryComboLimit;
	actor.enemyRanged = profile->shot.speed > 0.0f ? 1 : 0;
	actor.enemyProjectileKind = profile->shot.kind;
	actor.enemyProjectileSpeed = profile->shot.speed;
	actor.enemyProjectileDamage = profile->shot.damage;
	actor.enemyProjectileRadius = profile->shot.radius;
	actor.enemyProjectileLifetime = profile->shot.lifetime;
	actor.enemyProjectileLaunchHeight = profile->shot.launchHeight;
	actor.enemyProjectileLaunchForward = profile->shot.launchForward;
	actor.enemyProjectileTrailInterval = profile->shot.trailInterval;
	return true;
}

inline bool ConfigureAdventurerCombatBody(GameplayVoxelActorDesc& actor, IsekaiSandboxGuildRole role,
	EcsCombatFaction faction, const AdventurerBirthGrowth& growth = {}) {
	return ConfigureAdventurerCombatBody(actor, ResolveAdventurerVocationProfile(role), faction, growth);
}

// Shared by field encounters and the arena. Motion comes from the wielded kit,
// not an entity-name lookup. An authored motion graph is not a mobility rank.
enum class FrontierRole : uint8_t { AxeWarden, FrostInvoker, ReedPriest, Husk, Woodcutter, LevyBow, Count };
struct FrontierCombatKit {
	EcsVoxelSpecies species;
	AdventurerVocationProfile body;
	bool adventurer;
	EcsVoxelCombatStance stance{};
};
inline constexpr FrontierCombatKit FrontierKits[] = {
	{EcsVoxelSpecies::Beastfolk, {GameplayVoxelActorRole::Adventurer, EcsVoxelProfession::Mercenary,
		EcsBattlefieldTacticRole::LineSword, kCombatHandAxe, 76.f, 1.65f, 1.16f, 2.65f, 1.55f, .80f, .64f, 2.5f, 16.f, 2, {}}, true},
	{EcsVoxelSpecies::FrostSpirit, {GameplayVoxelActorRole::Adventurer, EcsVoxelProfession::Arcanist,
		EcsBattlefieldTacticRole::Mage, 0x8u, 50.f, 14.f, 8.5f, 1.92f, 2.75f, .80f, .64f, 2.f, 8.f, 0,
		{EcsProjectileKind::MagicAreaOrb, 12.f, 12.f, .24f, 2.6f, 1.52f, .52f, .06f}}, true, EcsVoxelCombatStance::FrostInvoker},
	{EcsVoxelSpecies::Lizardfolk, PriestVocation, true, EcsVoxelCombatStance::ReedPriest},
	{EcsVoxelSpecies::Human, {GameplayVoxelActorRole::Adventurer, EcsVoxelProfession::Civilian,
		EcsBattlefieldTacticRole::LineSword, kCombatBareHusk, 62.f, 1.26f, .94f, 1.78f, 1.90f, .28f, .05f, 1.4f, 13.f, 0, {}}, false},
	{EcsVoxelSpecies::Human, {GameplayVoxelActorRole::Adventurer, EcsVoxelProfession::Artisan,
		EcsBattlefieldTacticRole::LineSword, kCombatHandAxe, 60.f, 1.57f, 1.17f, 2.23f, 1.95f, .43f, .18f, 1.6f, 14.f, 1, {}}, false},
	{EcsVoxelSpecies::Human, {GameplayVoxelActorRole::Adventurer, EcsVoxelProfession::Ranger,
		EcsBattlefieldTacticRole::Archer, 0x4u, 52.f, 14.f, 8.f, 2.0f, 2.65f, .55f, .30f, 1.7f, 8.f, 0,
		{EcsProjectileKind::Arrow, 22.f, 7.f, .12f, 2.5f, 1.30f, .36f, .04f}}, false},
};
static_assert(std::size(FrontierKits) == static_cast<size_t>(FrontierRole::Count));

inline bool ConfigureFrontierCombatBody(GameplayVoxelActorDesc& actor, FrontierRole role,
	EcsCombatFaction faction, const AdventurerBirthGrowth& growth = {}) {
	const auto index = static_cast<size_t>(role);
	if (index >= std::size(FrontierKits)) return false;
	const auto& kit = FrontierKits[index];
	if (!ConfigureAdventurerCombatBody(actor, &kit.body, faction,
		kit.adventurer ? growth : AdventurerBirthGrowth{})) return false;
	actor.species = kit.species;
	actor.combatStance = kit.stance;
	if (!kit.adventurer) actor.adventurerMobilityLevel = 0;
	return true;
}
} // namespace isekai::character
