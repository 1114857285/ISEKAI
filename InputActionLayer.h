/*
Interview Review Notes / 面接レビュー注釈
JP: Gameplay、ECS、物理のデータ層です。AI は視覚結果だけでなく、状態・接地・行動チェーンも確認します。
EN: Gameplay, ECS, and physics data layer. AI validation uses state, grounding, and action chains in addition to visuals.
Focus: gameplay / ECS / physics subsystem.
*/

#pragma once

#include "EcsWorld.h"

#include <DirectXMath.h>
#include <array>
#include <cstdint>
#include <string>

enum class EcsInputAction {
	Move2D,
	Look2D,
	Jump,
	Sprint,
	Interact,
	Inventory,
	WorldMap,
	HudDensity,
	WeaponSlot1,
	WeaponSlot2,
	LightAttack,
	HeavyAttack,
	Dodge,
	ProfessionTechnique,
	DashModifier,
	LockOn,
	LockOnLeft,
	LockOnRight,
	CombatArtSlot1,
	CombatArtSlot2,
	CombatArtSlot3,
	CombatArtSlot4,
	ToggleDebugCamera,
	ToggleDebugUi,
	MoveUp,
	MoveDown,
	Pause,
	Count
};

enum class EcsInputContext {
	Gameplay,
	DebugCamera,
	DebugUi,
	Menu
};

enum class EcsInputBindingId {
	MoveForward,
	MoveBackward,
	MoveLeft,
	MoveRight,
	Jump,
	Sprint,
	Interact,
	Inventory,
	WorldMap,
	HudDensity,
	WeaponSlot1,
	WeaponSlot2,
	LightAttack,
	HeavyAttack,
	Dodge,
	ProfessionTechnique,
	DashModifier,
	LockOn,
	LockOnNext,
	CombatArtSlot1,
	CombatArtSlot2,
	CombatArtSlot3,
	CombatArtSlot4,
	Count
};

struct EcsRawInputState {
	std::array<bool, 256> keyboardDown = {};
	bool keyW = false;
	bool keyA = false;
	bool keyS = false;
	bool keyD = false;
	bool keyQ = false;
	bool keyZ = false;
	bool keyX = false;
	bool keyE = false;
	bool keyI = false;
	bool keyM = false;
	bool keyH = false;
	bool keyJ = false;
	bool keyK = false;
	bool keyL = false;
	bool keySemicolon = false;
	bool key1 = false;
	bool key2 = false;
	bool keyLeftBracket = false;
	bool keyRightBracket = false;
	bool keySpace = false;
	bool keyShift = false;
	bool keyControl = false;
	bool keyTab = false;
	bool keyF1 = false;
	bool keyEscape = false;
	bool keyLeft = false;
	bool keyRight = false;
	bool keyUp = false;
	bool keyDown = false;
	bool mouseRight = false;
	bool mouseLeft = false;
	bool gamepadConnected = false;
	bool gamepadConfirm = false;
	bool gamepadCancel = false;
	bool gamepadView = false;
	bool gamepadMenu = false;
	float gamepadMoveX = 0.0f;
	float gamepadMoveY = 0.0f;
	bool mousePositionValid = false;
	float mouseDeltaX = 0.0f;
	float mouseDeltaY = 0.0f;
	float mouseWheelDelta = 0.0f;
	float mousePositionX = 0.0f;
	float mousePositionY = 0.0f;
};

struct EcsInputActionValue {
	bool down = false;
	bool pressed = false;
	bool released = false;
	DirectX::XMFLOAT2 axis2D = { 0.0f, 0.0f };
};

class InputActionLayer {
public:
	InputActionLayer();

	void SetContext(EcsInputContext context);
	EcsInputContext GetContext() const { return mContext; }
	void BeginFrame(const EcsRawInputState& rawInput, bool blockGameplayInput);
	const EcsInputActionValue& GetAction(EcsInputAction action) const;
	bool IsPressed(EcsInputAction action) const;
	bool IsDown(EcsInputAction action) const;
	bool IsKeyboardKeyDown(int virtualKey) const;
	DirectX::XMFLOAT2 GetAxis2D(EcsInputAction action) const;
	EcsInputSnapshot BuildEcsInputSnapshot() const;
	int ShieldPracticeKey() const;
	int CompanionFollowupKey() const;
	int KeyboardBinding(EcsInputBindingId binding) const;
	bool TrySetKeyboardBinding(
		EcsInputBindingId binding,
		int virtualKey,
		EcsInputBindingId* conflict,
		bool* persistenceFailed = nullptr);
	static const char* BindingStableName(EcsInputBindingId binding);
	static std::string VirtualKeyDisplayName(int virtualKey);
	static bool IsBindableVirtualKey(int virtualKey);

private:
	static size_t ActionIndex(EcsInputAction action);
	void SetButton(EcsInputAction action, bool down);
	void SetAxis(EcsInputAction action, float x, float y);
	bool LoadKeyboardBindings();
	bool SaveKeyboardBindings() const;

	EcsInputContext mContext = EcsInputContext::Gameplay;
	EcsInputActionValue mActions[static_cast<size_t>(EcsInputAction::Count)] = {};
	bool mPreviousDown[static_cast<size_t>(EcsInputAction::Count)] = {};
	std::array<int, static_cast<size_t>(EcsInputBindingId::Count)> mKeyboardBindings = {};
	bool mShieldPracticeInputEnabled = false;
	bool mCompanionFollowupPressed = false;
	std::array<bool, 256> mPreviousKeyboardDown = {};
	std::array<bool, 256> mKeyboardDown = {};
	int mKeyboardPressedVirtualKey = 0;
	bool mPreviousMousePrimaryDown = false;
	bool mMousePrimaryPressed = false;
	std::wstring mKeyboardBindingPath;
	DirectX::XMFLOAT2 mLookDelta = { 0.0f, 0.0f };
	DirectX::XMFLOAT2 mMousePosition = { 0.0f, 0.0f };
	float mMouseWheelDelta = 0.0f;
	bool mMousePositionValid = false;
	bool mGamepadConnected = false;
};
