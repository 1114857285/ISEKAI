/*
Interview Review Notes / 面接レビュー注釈
JP: Gameplay、ECS、物理のデータ層です。AI は視覚結果だけでなく、状態・接地・行動チェーンも確認します。
EN: Gameplay, ECS, and physics data layer. AI validation uses state, grounding, and action chains in addition to visuals.
Focus: gameplay / ECS / physics subsystem.
*/

#include "InputActionLayer.h"

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>

namespace {
	float ClampAxis(float value) {
		return (std::max)(-1.0f, (std::min)(1.0f, value));
	}

	float ClampMouseAxis(float value) {
		return (std::max)(-64.0f, (std::min)(64.0f, value));
	}

	bool KeyDown(const EcsRawInputState& input, int virtualKey) {
		return virtualKey > 0 && virtualKey < static_cast<int>(input.keyboardDown.size()) &&
			input.keyboardDown[static_cast<size_t>(virtualKey)];
	}

	constexpr wchar_t kBindingSection[] = L"InputBindings";
	constexpr int kBindingFileVersion = 2;
	constexpr const wchar_t* kBindingConfigKeys[] = {
		L"MoveForward", L"MoveBackward", L"MoveLeft", L"MoveRight", L"Jump", L"Sprint",
		L"Interact", L"Inventory", L"WorldMap", L"HudDensity", L"WeaponSlot1", L"WeaponSlot2",
		L"LightAttack", L"HeavyAttack", L"Dodge", L"ProfessionTechnique", L"DashModifier", L"LockOn", L"LockOnNext",
		L"CombatArtSlot1", L"CombatArtSlot2", L"CombatArtSlot3", L"CombatArtSlot4"
	};

	std::wstring ResolveKeyboardBindingPath() {
		if (const wchar_t* overridePath = _wgetenv(L"DX12_INPUT_BINDINGS_PATH")) {
			if (overridePath[0] != L'\0') {
				return std::filesystem::absolute(std::filesystem::path(overridePath)).wstring();
			}
		}
		const wchar_t* localAppData = _wgetenv(L"LOCALAPPDATA");
		const std::filesystem::path root = localAppData && localAppData[0] != L'\0'
			? std::filesystem::path(localAppData)
			: std::filesystem::current_path();
		return std::filesystem::absolute(root / L"ISEKAI" / L"input_bindings.ini").wstring();
	}
}

InputActionLayer::InputActionLayer() {
	mKeyboardBindings = {
		'W', 'S', 'A', 'D', VK_SPACE, VK_SHIFT, 'E', 'I', 'M', 'H',
		'1', '2', VK_LBUTTON, VK_RBUTTON, 'Q', 'G', VK_CONTROL, 'Z', 'X', 'J', 'K', 'L', VK_OEM_1
	};
	mKeyboardBindingPath = ResolveKeyboardBindingPath();
	LoadKeyboardBindings();
}

void InputActionLayer::SetContext(EcsInputContext context) {
	mContext = context;
}

void InputActionLayer::BeginFrame(const EcsRawInputState& rawInput, bool blockGameplayInput) {
	for (size_t i = 0; i < static_cast<size_t>(EcsInputAction::Count); ++i) {
		mPreviousDown[i] = mActions[i].down;
		mActions[i] = {};
	}
	mLookDelta = {};
	mMousePositionValid = rawInput.mousePositionValid;
	mMousePosition = { rawInput.mousePositionX, rawInput.mousePositionY };
	mGamepadConnected = rawInput.gamepadConnected;
	mMousePrimaryPressed = rawInput.mouseLeft && !mPreviousMousePrimaryDown;
	mPreviousMousePrimaryDown = rawInput.mouseLeft;
	mKeyboardDown = rawInput.keyboardDown;
	mKeyboardPressedVirtualKey = 0;
	const int followupKey = CompanionFollowupKey();
	mCompanionFollowupPressed = followupKey != 0 && KeyDown(rawInput, followupKey) &&
		!mPreviousKeyboardDown[static_cast<size_t>(followupKey)];
	for (size_t virtualKey = 1; virtualKey < rawInput.keyboardDown.size(); ++virtualKey) {
		const bool down = rawInput.keyboardDown[virtualKey];
		if (down && !mPreviousKeyboardDown[virtualKey] && mKeyboardPressedVirtualKey == 0) {
			mKeyboardPressedVirtualKey = static_cast<int>(virtualKey);
		}
		mPreviousKeyboardDown[virtualKey] = down;
	}

	const bool debugCamera = mContext == EcsInputContext::DebugCamera;
	const bool menu = mContext == EcsInputContext::Menu;
	const bool gameplayBlocked = blockGameplayInput && !debugCamera;
	mShieldPracticeInputEnabled = !gameplayBlocked && !debugCamera && !menu;
	mMouseWheelDelta = gameplayBlocked ? 0.0f : rawInput.mouseWheelDelta;
	const auto bindingDown = [&](EcsInputBindingId binding) {
		return KeyDown(rawInput, KeyboardBinding(binding));
	};
	const float moveX = gameplayBlocked ? 0.0f :
		((menu ? (rawInput.keyD ? 1.0f : 0.0f) - (rawInput.keyA ? 1.0f : 0.0f)
			: (bindingDown(EcsInputBindingId::MoveRight) ? 1.0f : 0.0f) -
				(bindingDown(EcsInputBindingId::MoveLeft) ? 1.0f : 0.0f)) +
			(menu ? rawInput.gamepadMoveX : 0.0f));
	const float moveY = gameplayBlocked ? 0.0f :
		((menu ? (rawInput.keyW ? 1.0f : 0.0f) - (rawInput.keyS ? 1.0f : 0.0f)
			: (bindingDown(EcsInputBindingId::MoveForward) ? 1.0f : 0.0f) -
				(bindingDown(EcsInputBindingId::MoveBackward) ? 1.0f : 0.0f)) +
			(menu ? rawInput.gamepadMoveY : 0.0f));
	float lookX = gameplayBlocked ? 0.0f : ((rawInput.keyRight ? 1.0f : 0.0f) - (rawInput.keyLeft ? 1.0f : 0.0f));
	float lookY = gameplayBlocked ? 0.0f : ((rawInput.keyUp ? 1.0f : 0.0f) - (rawInput.keyDown ? 1.0f : 0.0f));
	if (debugCamera && rawInput.mouseRight) {
		static constexpr float kMouseLookScale = 0.08f;
		lookX += ClampMouseAxis(rawInput.mouseDeltaX) * kMouseLookScale;
		lookY += ClampMouseAxis(-rawInput.mouseDeltaY) * kMouseLookScale;
	}
	else if (!debugCamera && !gameplayBlocked) {
		mLookDelta = {
			ClampMouseAxis(rawInput.mouseDeltaX),
			ClampMouseAxis(-rawInput.mouseDeltaY)
		};
	}

	SetAxis(EcsInputAction::Move2D, moveX, moveY);
	SetAxis(EcsInputAction::Look2D, debugCamera ? lookX : ClampAxis(lookX), debugCamera ? lookY : ClampAxis(lookY));
	SetButton(EcsInputAction::Jump, !gameplayBlocked && bindingDown(EcsInputBindingId::Jump));
	SetButton(EcsInputAction::Sprint, !gameplayBlocked && bindingDown(EcsInputBindingId::Sprint));
	SetButton(EcsInputAction::Interact,
		!gameplayBlocked && ((menu ? rawInput.keyE : bindingDown(EcsInputBindingId::Interact)) ||
			(menu && rawInput.gamepadConfirm)));
	SetButton(EcsInputAction::Inventory, !gameplayBlocked && bindingDown(EcsInputBindingId::Inventory));
	SetButton(EcsInputAction::WorldMap,
		!gameplayBlocked && (bindingDown(EcsInputBindingId::WorldMap) || rawInput.gamepadView));
	SetButton(EcsInputAction::HudDensity, !gameplayBlocked && bindingDown(EcsInputBindingId::HudDensity));
	SetButton(EcsInputAction::WeaponSlot1, !gameplayBlocked && bindingDown(EcsInputBindingId::WeaponSlot1));
	SetButton(EcsInputAction::WeaponSlot2, !gameplayBlocked && bindingDown(EcsInputBindingId::WeaponSlot2));
	SetButton(EcsInputAction::LightAttack, !gameplayBlocked && bindingDown(EcsInputBindingId::LightAttack));
	SetButton(EcsInputAction::HeavyAttack, !gameplayBlocked && bindingDown(EcsInputBindingId::HeavyAttack));
	SetButton(EcsInputAction::Dodge, !gameplayBlocked && bindingDown(EcsInputBindingId::Dodge));
	SetButton(EcsInputAction::ProfessionTechnique,
		!gameplayBlocked && bindingDown(EcsInputBindingId::ProfessionTechnique));
	SetButton(EcsInputAction::DashModifier, !gameplayBlocked && bindingDown(EcsInputBindingId::DashModifier));
	SetButton(EcsInputAction::LockOn, !gameplayBlocked && bindingDown(EcsInputBindingId::LockOn));
	SetButton(EcsInputAction::LockOnLeft, false);
	SetButton(EcsInputAction::LockOnRight, !gameplayBlocked && bindingDown(EcsInputBindingId::LockOnNext));
	SetButton(EcsInputAction::CombatArtSlot1, !gameplayBlocked && bindingDown(EcsInputBindingId::CombatArtSlot1));
	SetButton(EcsInputAction::CombatArtSlot2, !gameplayBlocked && bindingDown(EcsInputBindingId::CombatArtSlot2));
	SetButton(EcsInputAction::CombatArtSlot3, !gameplayBlocked && bindingDown(EcsInputBindingId::CombatArtSlot3));
	SetButton(EcsInputAction::CombatArtSlot4, !gameplayBlocked && bindingDown(EcsInputBindingId::CombatArtSlot4));
	SetButton(EcsInputAction::Pause,
		rawInput.keyEscape || rawInput.gamepadMenu || (menu && rawInput.gamepadCancel));
	SetButton(EcsInputAction::ToggleDebugCamera, rawInput.keyTab);
	SetButton(EcsInputAction::ToggleDebugUi, rawInput.keyF1);
	SetButton(EcsInputAction::MoveUp, debugCamera ? rawInput.keyRightBracket : (!gameplayBlocked && rawInput.keyRightBracket));
	SetButton(EcsInputAction::MoveDown, debugCamera ? rawInput.keyLeftBracket : (!gameplayBlocked && rawInput.keyLeftBracket));
}

const EcsInputActionValue& InputActionLayer::GetAction(EcsInputAction action) const {
	return mActions[ActionIndex(action)];
}

bool InputActionLayer::IsPressed(EcsInputAction action) const {
	return GetAction(action).pressed;
}

bool InputActionLayer::IsDown(EcsInputAction action) const {
	return GetAction(action).down;
}

bool InputActionLayer::IsKeyboardKeyDown(int virtualKey) const {
	return virtualKey > 0 && virtualKey < static_cast<int>(mKeyboardDown.size()) &&
		mKeyboardDown[static_cast<size_t>(virtualKey)];
}

DirectX::XMFLOAT2 InputActionLayer::GetAxis2D(EcsInputAction action) const {
	return GetAction(action).axis2D;
}

int InputActionLayer::ShieldPracticeKey() const {
	return CharacterShieldDefense::ChoosePracticeGuardKey(mKeyboardBindings);
}

int InputActionLayer::CompanionFollowupKey() const {
	return isekai::companion::FollowupKey(mKeyboardBindings, ShieldPracticeKey());
}

EcsInputSnapshot InputActionLayer::BuildEcsInputSnapshot() const {
	EcsInputSnapshot input = {};
	input.debugCameraActive = mContext == EcsInputContext::DebugCamera;
	const bool gameplayInputActive = !input.debugCameraActive;
	const DirectX::XMFLOAT2 move = GetAxis2D(EcsInputAction::Move2D);
	const DirectX::XMFLOAT2 look = GetAxis2D(EcsInputAction::Look2D);
	input.toggleDebugCameraPressed = IsDown(EcsInputAction::ToggleDebugCamera);
	input.toggleDebugUiPressed = IsPressed(EcsInputAction::ToggleDebugUi);
	input.yawLeft = look.x < -0.1f;
	input.yawRight = look.x > 0.1f;
	input.pitchUp = look.y > 0.1f;
	input.pitchDown = look.y < -0.1f;
	input.moveForward = move.y > 0.1f;
	input.moveBackward = move.y < -0.1f;
	input.moveLeft = move.x < -0.1f;
	input.moveRight = move.x > 0.1f;
	input.moveUp = input.debugCameraActive && IsDown(EcsInputAction::MoveUp);
	input.moveDown = input.debugCameraActive && IsDown(EcsInputAction::MoveDown);
	input.fastModifier = IsDown(EcsInputAction::Sprint);
	input.slowModifier = false;
	input.moveAxis = move;
	input.lookAxis = look;
	input.lookDelta = mLookDelta;
	input.mousePosition = mMousePosition;
	input.mousePositionValid = mMousePositionValid;
	input.mousePrimaryPressed = mMousePrimaryPressed;
	input.gamepadConnected = mGamepadConnected;
	input.keyboardPressedVirtualKey = mKeyboardPressedVirtualKey;
	input.mouseWheelDelta = gameplayInputActive ? mMouseWheelDelta : 0.0f;
	input.overworldZoomInDown = gameplayInputActive && IsDown(EcsInputAction::MoveUp);
	input.overworldZoomOutDown = gameplayInputActive && IsDown(EcsInputAction::MoveDown);
	input.mouseLookActive = std::fabs(mLookDelta.x) > 0.001f || std::fabs(mLookDelta.y) > 0.001f;
	const bool hasMoveInput = move.x * move.x + move.y * move.y > 0.05f * 0.05f;
	input.jumpPressed = gameplayInputActive && IsPressed(EcsInputAction::Jump);
	input.sprintHeld = gameplayInputActive && IsDown(EcsInputAction::Sprint);
	input.interactPressed = gameplayInputActive && IsPressed(EcsInputAction::Interact);
	input.interactHeld = gameplayInputActive && IsDown(EcsInputAction::Interact);
	input.inventoryPressed = gameplayInputActive && IsPressed(EcsInputAction::Inventory);
	input.worldMapPressed = gameplayInputActive && IsPressed(EcsInputAction::WorldMap);
	input.hudDensityPressed = gameplayInputActive && IsPressed(EcsInputAction::HudDensity);
	input.weaponSlot1Pressed = gameplayInputActive && IsPressed(EcsInputAction::WeaponSlot1);
	input.weaponSlot2Pressed = gameplayInputActive && IsPressed(EcsInputAction::WeaponSlot2);
	input.lightAttackPressed = gameplayInputActive && IsPressed(EcsInputAction::LightAttack);
	input.weaponInputAvailable = mShieldPracticeInputEnabled;
	input.companionFollowupPressed = input.weaponInputAvailable && mCompanionFollowupPressed;
	input.lightAttackHeld = input.weaponInputAvailable && IsDown(EcsInputAction::LightAttack);
	input.lightAttackReleased = input.weaponInputAvailable && GetAction(EcsInputAction::LightAttack).released;
	input.heavyAttackPressed = gameplayInputActive && IsPressed(EcsInputAction::HeavyAttack);
	const int guardKey = ShieldPracticeKey();
	input.shieldGuardHeld = mShieldPracticeInputEnabled && IsKeyboardKeyDown(guardKey);
	const bool dashModifierDown = IsDown(EcsInputAction::DashModifier);
	const bool dashModifierPressed = IsPressed(EcsInputAction::DashModifier);
	const bool movePressed = GetAction(EcsInputAction::Move2D).pressed;
	const bool ctrlDashPressed = hasMoveInput && (dashModifierPressed || (dashModifierDown && movePressed));
	input.dodgePressed = gameplayInputActive && (IsPressed(EcsInputAction::Dodge) || ctrlDashPressed);
	input.professionTechniquePressed = gameplayInputActive && IsPressed(EcsInputAction::ProfessionTechnique);
	input.ctrlDashPressed = gameplayInputActive && ctrlDashPressed;
	input.lockOnPressed = gameplayInputActive && IsPressed(EcsInputAction::LockOn);
	input.lockOnLeftPressed = gameplayInputActive && IsPressed(EcsInputAction::LockOnLeft);
	input.lockOnRightPressed = gameplayInputActive && IsPressed(EcsInputAction::LockOnRight);
	input.combatArtSlot1Pressed = gameplayInputActive && IsPressed(EcsInputAction::CombatArtSlot1);
	input.combatArtSlot2Pressed = gameplayInputActive && IsPressed(EcsInputAction::CombatArtSlot2);
	input.combatArtSlot3Pressed = gameplayInputActive && IsPressed(EcsInputAction::CombatArtSlot3);
	input.combatArtSlot4Pressed = gameplayInputActive && IsPressed(EcsInputAction::CombatArtSlot4);
	input.pausePressed = IsPressed(EcsInputAction::Pause);
	return input;
}

int InputActionLayer::KeyboardBinding(EcsInputBindingId binding) const {
	const size_t index = static_cast<size_t>(binding);
	return index < mKeyboardBindings.size() ? mKeyboardBindings[index] : 0;
}

bool InputActionLayer::TrySetKeyboardBinding(
	EcsInputBindingId binding,
	int virtualKey,
	EcsInputBindingId* conflict,
	bool* persistenceFailed) {
	if (conflict) *conflict = EcsInputBindingId::Count;
	if (persistenceFailed) *persistenceFailed = false;
	const size_t index = static_cast<size_t>(binding);
	if (index >= mKeyboardBindings.size() || !IsBindableVirtualKey(virtualKey)) return false;
	for (size_t other = 0; other < mKeyboardBindings.size(); ++other) {
		if (other != index && mKeyboardBindings[other] == virtualKey) {
			if (conflict) *conflict = static_cast<EcsInputBindingId>(other);
			return false;
		}
	}
	const int previousBinding = mKeyboardBindings[index];
	mKeyboardBindings[index] = virtualKey;
	if (!SaveKeyboardBindings()) {
		mKeyboardBindings[index] = previousBinding;
		if (persistenceFailed) *persistenceFailed = true;
		return false;
	}
	return true;
}

bool InputActionLayer::LoadKeyboardBindings() {
	if (mKeyboardBindingPath.empty() ||
		GetFileAttributesW(mKeyboardBindingPath.c_str()) == INVALID_FILE_ATTRIBUTES) return false;
	if (GetPrivateProfileIntW(kBindingSection, L"Version", -1, mKeyboardBindingPath.c_str()) !=
		kBindingFileVersion) {
		std::printf("[InputBindings] Ignored unsupported binding file.\n");
		return false;
	}
	std::array<int, static_cast<size_t>(EcsInputBindingId::Count)> candidate = {};
	for (size_t index = 0; index < candidate.size(); ++index) {
		const int virtualKey = GetPrivateProfileIntW(
			kBindingSection, kBindingConfigKeys[index], -1, mKeyboardBindingPath.c_str());
		if (!IsBindableVirtualKey(virtualKey)) {
			std::printf("[InputBindings] Ignored invalid binding file entry index=%zu.\n", index);
			return false;
		}
		for (size_t previous = 0; previous < index; ++previous) {
			if (candidate[previous] == virtualKey) {
				std::printf("[InputBindings] Ignored duplicate binding file entry index=%zu.\n", index);
				return false;
			}
		}
		candidate[index] = virtualKey;
	}
	mKeyboardBindings = candidate;
	std::printf("[InputBindings] Loaded %zu keyboard/mouse bindings.\n", candidate.size());
	return true;
}

bool InputActionLayer::SaveKeyboardBindings() const {
	if (mKeyboardBindingPath.empty()) return false;
	const std::filesystem::path path(mKeyboardBindingPath);
	std::error_code error;
	if (!path.parent_path().empty()) {
		std::filesystem::create_directories(path.parent_path(), error);
		if (error) return false;
	}
	const std::wstring temporaryPath = mKeyboardBindingPath + L".tmp";
	DeleteFileW(temporaryPath.c_str());
	if (!WritePrivateProfileStringW(kBindingSection, L"Version", L"1", temporaryPath.c_str())) {
		return false;
	}
	for (size_t index = 0; index < mKeyboardBindings.size(); ++index) {
		const std::wstring value = std::to_wstring(mKeyboardBindings[index]);
		if (!WritePrivateProfileStringW(
			kBindingSection, kBindingConfigKeys[index], value.c_str(), temporaryPath.c_str())) {
			DeleteFileW(temporaryPath.c_str());
			return false;
		}
	}
	WritePrivateProfileStringW(nullptr, nullptr, nullptr, temporaryPath.c_str());
	if (!MoveFileExW(temporaryPath.c_str(), mKeyboardBindingPath.c_str(),
		MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
		DeleteFileW(temporaryPath.c_str());
		return false;
	}
	std::printf("[InputBindings] Saved %zu keyboard/mouse bindings.\n", mKeyboardBindings.size());
	return true;
}

const char* InputActionLayer::BindingStableName(EcsInputBindingId binding) {
	static constexpr const char* kNames[] = {
		"MOVE FORWARD", "MOVE BACKWARD", "MOVE LEFT", "MOVE RIGHT", "JUMP", "SPRINT",
		"INTERACT", "INVENTORY", "WORLD MAP", "HUD DENSITY", "WEAPON SLOT 1", "WEAPON SLOT 2",
		"LIGHT ATTACK", "HEAVY ATTACK", "DODGE", "PROFESSION TECHNIQUE", "DASH MODIFIER", "LOCK ON", "NEXT LOCK TARGET", "COMBAT ART 1",
		"COMBAT ART 2", "COMBAT ART 3", "COMBAT ART 4"
	};
	const size_t index = static_cast<size_t>(binding);
	return index < std::size(kNames) ? kNames[index] : "UNKNOWN ACTION";
}

std::string InputActionLayer::VirtualKeyDisplayName(int virtualKey) {
	if (virtualKey == VK_LBUTTON) return "MOUSE 1";
	if (virtualKey == VK_RBUTTON) return "MOUSE 2";
	if (virtualKey >= 'A' && virtualKey <= 'Z') return std::string(1, static_cast<char>(virtualKey));
	if (virtualKey >= '0' && virtualKey <= '9') return std::string(1, static_cast<char>(virtualKey));
	if (virtualKey == VK_OEM_1) return ";";
	UINT scanCode = MapVirtualKeyW(static_cast<UINT>(virtualKey), MAPVK_VK_TO_VSC);
	if (virtualKey == VK_LEFT || virtualKey == VK_UP || virtualKey == VK_RIGHT || virtualKey == VK_DOWN ||
		virtualKey == VK_INSERT || virtualKey == VK_DELETE || virtualKey == VK_HOME || virtualKey == VK_END ||
		virtualKey == VK_PRIOR || virtualKey == VK_NEXT) {
		scanCode |= 0x100u;
	}
	wchar_t wideName[64] = {};
	if (GetKeyNameTextW(static_cast<LONG>(scanCode << 16), wideName, static_cast<int>(std::size(wideName))) <= 0) {
		return "VK " + std::to_string(virtualKey);
	}
	const int byteCount = WideCharToMultiByte(CP_UTF8, 0, wideName, -1, nullptr, 0, nullptr, nullptr);
	if (byteCount <= 1) return "VK " + std::to_string(virtualKey);
	std::string result(static_cast<size_t>(byteCount), '\0');
	WideCharToMultiByte(CP_UTF8, 0, wideName, -1, result.data(), byteCount, nullptr, nullptr);
	result.resize(static_cast<size_t>(byteCount - 1));
	return result;
}

bool InputActionLayer::IsBindableVirtualKey(int virtualKey) {
	if (virtualKey <= 0 || virtualKey >= 256) return false;
	if (virtualKey == VK_ESCAPE || virtualKey == VK_TAB || virtualKey == VK_F1 ||
		virtualKey == VK_LWIN || virtualKey == VK_RWIN || virtualKey == VK_APPS) return false;
	if (virtualKey >= VK_F2 && virtualKey <= VK_F24) return false;
	if (virtualKey >= VK_LBUTTON && virtualKey <= VK_XBUTTON2) {
		return virtualKey == VK_LBUTTON || virtualKey == VK_RBUTTON;
	}
	return true;
}

size_t InputActionLayer::ActionIndex(EcsInputAction action) {
	const size_t index = static_cast<size_t>(action);
	return index < static_cast<size_t>(EcsInputAction::Count) ? index : 0;
}

void InputActionLayer::SetButton(EcsInputAction action, bool down) {
	const size_t index = ActionIndex(action);
	EcsInputActionValue& value = mActions[index];
	value.down = down;
	value.pressed = down && !mPreviousDown[index];
	value.released = !down && mPreviousDown[index];
}

void InputActionLayer::SetAxis(EcsInputAction action, float x, float y) {
	const size_t index = ActionIndex(action);
	EcsInputActionValue& value = mActions[index];
	value.axis2D = { ClampAxis(x), ClampAxis(y) };
	value.down = std::fabs(value.axis2D.x) > 0.01f || std::fabs(value.axis2D.y) > 0.01f;
	value.pressed = value.down && !mPreviousDown[index];
	value.released = !value.down && mPreviousDown[index];
}
