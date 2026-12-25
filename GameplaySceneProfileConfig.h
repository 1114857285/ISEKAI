/*
Interview Review Notes / 面接レビュー注記
JP: Gameplay scene profile の小さな設定層です。Scene.cpp から環境変数と fixture 設定を分離し、AI playtest 用の安全な入口を見やすくします。
EN: Small gameplay scene profile configuration layer. It separates env/profile setup from Scene.cpp so AI playtest fixtures stay auditable.
*/

#pragma once

#include "EcsWorld.h"
#include "GameplayTestLevel.h"

bool CleanBossCombatSceneEnabled();
bool IsekaiSandboxSceneEnabled();
GameplayTestLevelDesc BuildCleanBossCombatSceneDesc();
// Ordinary campaign migration: these recipes have independent declared
// ownership. The return value keeps the player bootstrap and unmigrated nodes.
struct IsekaiAuthoredScenePair {
	GameplayTestLevelDesc overworld;
	GameplayTestLevelDesc greenfall;
};
GameplayTestLevelDesc BuildIsekaiSandboxSceneDesc(IsekaiAuthoredScenePair* separated = nullptr);
GameplayTestLevelDesc BuildRuntimeGameplayLevelDesc(const std::string& runtimeLevelName, bool runtimeLevelHasEnemySpawn);
void ApplyCleanBossCombatTuning(EcsWorld& world, EcsEntity boss);
