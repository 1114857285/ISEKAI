/*
Interview Review Notes / 面接レビュー注釈
JP: このファイルはプロジェクト固有のエンジン実装です。面接レビュー時に責務と安全境界が読み取れるよう、要点を日英で残しています。
EN: This file is project-owned engine code. The bilingual notes make responsibilities and safety boundaries visible during interview review.
Focus: project engine module.
*/

#pragma once

#include <cstdint>
#include <string>

std::wstring GetEnvironmentPath(const wchar_t* name);
bool GetEnvironmentFlag(const wchar_t* name, bool defaultValue);
float GetEnvironmentFloat(const wchar_t* name, float defaultValue);
int GetEnvironmentInt(const wchar_t* name, int defaultValue);

// Process-local input lane, set only by the autonomous Arena diagnostic.
bool IsekaiArenaAutomationInputOnly();
enum class IsekaiEnduranceReplayWeapon { None, Bow, Conductor };
IsekaiEnduranceReplayWeapon IsekaiArenaEnduranceReplayWeapon();
void NoteIsekaiArenaIgnoredWindowInput();
std::uint64_t IsekaiArenaIgnoredWindowInputs();
