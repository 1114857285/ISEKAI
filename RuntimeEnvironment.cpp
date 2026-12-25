/*
Interview Review Notes / 面接レビュー注釈
JP: このファイルはプロジェクト固有のエンジン実装です。面接レビュー時に責務と安全境界が読み取れるよう、要点を日英で残しています。
EN: This file is project-owned engine code. The bilingual notes make responsibilities and safety boundaries visible during interview review.
Focus: project engine module.
*/

#include "RuntimeEnvironment.h"

#include <Windows.h>
#include <cmath>
#include <cstdio>
#include <cwchar>

namespace { std::uint64_t gArenaIgnoredWindowInputs=0; } // Win32 and Scene share the game main thread.

bool IsekaiArenaAutomationInputOnly() {
	static const bool only=GetEnvironmentFlag(L"DX12_ISEKAI_ARENA_AUTOMATION_INPUT_ONLY",false) &&
		GetEnvironmentFlag(L"DX12_AI_BRIDGE",false) && GetEnvironmentFlag(L"DX12_AI_BRIDGE_COMMANDS",false);
	return only;
}

IsekaiEnduranceReplayWeapon IsekaiArenaEnduranceReplayWeapon() {
	static const auto weapon = [] {
		using W = IsekaiEnduranceReplayWeapon;
		if (!IsekaiArenaAutomationInputOnly() ||
			!GetEnvironmentFlag(L"DX12_ISEKAI_ARENA_ADVENTURER_ENDURANCE", false) ||
			!GetEnvironmentFlag(L"DX12_ISEKAI_OBSERVE_FIELD_ENCOUNTER", false) ||
			GetEnvironmentFlag(L"DX12_ISEKAI_SESSION_SAVE", true) ||
			GetEnvironmentPath(L"DX12_ISEKAI_SCENE_PREVIEW") != L"overworld") return W::None;
		const auto choice = GetEnvironmentPath(L"DX12_ISEKAI_ARENA_ENDURANCE_WEAPON_REPLAY");
		return choice == L"bow" ? W::Bow : choice == L"conductor" ? W::Conductor : W::None;
	}();
	return weapon;
}

void NoteIsekaiArenaIgnoredWindowInput() { ++gArenaIgnoredWindowInputs; }
std::uint64_t IsekaiArenaIgnoredWindowInputs() { return gArenaIgnoredWindowInputs; }

std::wstring GetEnvironmentPath(const wchar_t* name) {
	wchar_t buffer[1024] = {};
	const DWORD length = GetEnvironmentVariableW(name, buffer, static_cast<DWORD>(_countof(buffer)));
	if (length == 0 || length >= _countof(buffer)) {
		return {};
	}
	return buffer;
}

static bool EqualsNoCaseAscii(const wchar_t* a, const wchar_t* b) {
	if (!a || !b) {
		return false;
	}
	for (;;) {
		wchar_t ca = *a++;
		wchar_t cb = *b++;
		if (ca >= L'A' && ca <= L'Z') {
			ca = ca - L'A' + L'a';
		}
		if (cb >= L'A' && cb <= L'Z') {
			cb = cb - L'A' + L'a';
		}
		if (ca != cb) {
			return false;
		}
		if (ca == 0) {
			return true;
		}
	}
}

bool GetEnvironmentFlag(const wchar_t* name, bool defaultValue) {
	wchar_t buffer[32] = {};
	const DWORD length = GetEnvironmentVariableW(name, buffer, static_cast<DWORD>(_countof(buffer)));
	if (length == 0 || length >= _countof(buffer)) {
		return defaultValue;
	}
	if (EqualsNoCaseAscii(buffer, L"1") ||
		EqualsNoCaseAscii(buffer, L"true") ||
		EqualsNoCaseAscii(buffer, L"yes") ||
		EqualsNoCaseAscii(buffer, L"on")) {
		return true;
	}
	if (EqualsNoCaseAscii(buffer, L"0") ||
		EqualsNoCaseAscii(buffer, L"false") ||
		EqualsNoCaseAscii(buffer, L"no") ||
		EqualsNoCaseAscii(buffer, L"off")) {
		return false;
	}
	printf("[Scene] Environment flag %ls='%ls' is not recognized; using default=%d.\n",
		name,
		buffer,
		defaultValue ? 1 : 0);
	return defaultValue;
}

float GetEnvironmentFloat(const wchar_t* name, float defaultValue) {
	wchar_t buffer[64] = {};
	const DWORD length = GetEnvironmentVariableW(name, buffer, static_cast<DWORD>(_countof(buffer)));
	if (length == 0 || length >= _countof(buffer)) {
		return defaultValue;
	}
	wchar_t* end = nullptr;
	const float value = std::wcstof(buffer, &end);
	if (end == buffer || !std::isfinite(value)) {
		printf("[Scene] Environment float %ls='%ls' is not recognized; using default=%.3f.\n",
			name,
			buffer,
			defaultValue);
		return defaultValue;
	}
	return value;
}

int GetEnvironmentInt(const wchar_t* name, int defaultValue) {
	wchar_t buffer[64] = {};
	const DWORD length = GetEnvironmentVariableW(name, buffer, static_cast<DWORD>(_countof(buffer)));
	if (length == 0 || length >= _countof(buffer)) {
		return defaultValue;
	}
	wchar_t* end = nullptr;
	const long value = std::wcstol(buffer, &end, 10);
	if (end == buffer) {
		printf("[Scene] Environment int %ls='%ls' is not recognized; using default=%d.\n",
			name,
			buffer,
			defaultValue);
		return defaultValue;
	}
	return static_cast<int>(value);
}
