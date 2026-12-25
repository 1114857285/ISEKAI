#pragma once
#include "EcsWorld.h"

// Rig and solid character cores use the same, authored silhouette scale.
inline float CharacterRigScale(EcsVoxelSpecies species, const EcsBattlefieldTacticComponent* tactic,
    float rigScaleMultiplier = 1.0f) {
    float body=1.0f, gear=1.0f;
    switch (species) {
    case EcsVoxelSpecies::Halfling: body=0.80f; break;
    case EcsVoxelSpecies::Foxfolk: body=0.98f; break;
    case EcsVoxelSpecies::Beastfolk: body=1.03f; break;
    case EcsVoxelSpecies::Lizardfolk: body=1.06f; break;
    case EcsVoxelSpecies::FrostSpirit: body=1.08f; break;
    case EcsVoxelSpecies::Demon: body=1.12f; break;
    case EcsVoxelSpecies::Goblin: body=0.78f; break;
    case EcsVoxelSpecies::Orc: body=1.18f; break;
    case EcsVoxelSpecies::Slime: body=0.82f; break;
    default: break;
    }
    if (tactic && tactic->enabled) switch (tactic->role) {
    case EcsBattlefieldTacticRole::EliteSupport: gear=1.42f; break;
    case EcsBattlefieldTacticRole::EliteSword:
    case EcsBattlefieldTacticRole::EliteMage:
    case EcsBattlefieldTacticRole::EliteArcher: gear=1.36f; break;
    case EcsBattlefieldTacticRole::LineShield: gear=1.08f; break;
    case EcsBattlefieldTacticRole::Mage: gear=1.04f; break;
    case EcsBattlefieldTacticRole::Support: gear=1.02f; break;
    case EcsBattlefieldTacticRole::Archer: gear=0.96f; break;
    case EcsBattlefieldTacticRole::Skirmisher: gear=0.98f; break;
    default: break;
    }
    return body*gear*rigScaleMultiplier;
}
