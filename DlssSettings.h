#pragma once

#include "DlssRuntime.h"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <windows.h>

namespace DlssSettings {

	struct Status {
		bool superResolutionSupported = false;
		unsigned maximumFrameMultiplier = 1;
		DlssRuntime::Quality activeQuality = DlssRuntime::Quality::Off;
		unsigned activeFrameMultiplier = 1;
	};

	namespace detail {
		constexpr wchar_t kSection[] = L"DLSS";
		constexpr unsigned kMaximumStoredFrameMultiplier = 6;

		inline std::filesystem::path PreferencePath() {
			if (const wchar_t* overridePath = _wgetenv(L"DX12_DLSS_SETTINGS_PATH"); overridePath && *overridePath) {
				return std::filesystem::absolute(overridePath);
			}
			const wchar_t* appData = _wgetenv(L"LOCALAPPDATA");
			return std::filesystem::absolute((appData && *appData ? std::filesystem::path(appData) : std::filesystem::current_path()) /
				L"ISEKAI" / L"dlss_settings.ini");
		}

		struct Preferences {
			DlssRuntime::Quality quality = DlssRuntime::Quality::Off;
			unsigned frameMultiplier = 1;
		};

		inline Preferences Load() {
			const auto file = PreferencePath();
			const auto quality = GetPrivateProfileIntW(kSection, L"SuperResolution", 0, file.c_str());
			const auto frames = GetPrivateProfileIntW(kSection, L"FrameMultiplier", 1, file.c_str());
			return {
				quality <= static_cast<unsigned>(DlssRuntime::Quality::Native)
					? static_cast<DlssRuntime::Quality>(quality) : DlssRuntime::Quality::Off,
				frames >= 1 && frames <= kMaximumStoredFrameMultiplier ? frames : 1
			};
		}

		inline Preferences& Requested() {
			static Preferences preferences = Load();
			return preferences;
		}

		inline Status& Active() {
			static Status status;
			return status;
		}

		inline bool Save(const Preferences& preferences) {
			const auto file = PreferencePath();
			std::error_code error;
			std::filesystem::create_directories(file.parent_path(), error);
			if (error) return false;
			const std::wstring temporaryPath = file.wstring() + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
			const std::wstring quality = std::to_wstring(static_cast<unsigned>(preferences.quality));
			const std::wstring frames = std::to_wstring(preferences.frameMultiplier);
			const bool written = WritePrivateProfileStringW(kSection, L"SuperResolution", quality.c_str(), temporaryPath.c_str()) &&
				WritePrivateProfileStringW(kSection, L"FrameMultiplier", frames.c_str(), temporaryPath.c_str());
			WritePrivateProfileStringW(nullptr, nullptr, nullptr, temporaryPath.c_str());
			if (written && MoveFileExW(temporaryPath.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
				return true;
			}
			DeleteFileW(temporaryPath.c_str());
			return false;
		}
	}

	inline DlssRuntime::Quality GetRequestedQuality() { return detail::Requested().quality; }
	inline unsigned GetRequestedFrameMultiplier() { return detail::Requested().frameMultiplier; }
	inline const Status& GetStatus() { return detail::Active(); }

	inline bool SetRequestedQuality(DlssRuntime::Quality quality) {
		if (static_cast<unsigned>(quality) > static_cast<unsigned>(DlssRuntime::Quality::Native)) return false;
		auto& requested = detail::Requested();
		requested.quality = quality;
		return detail::Save(requested);
	}

	inline bool SetRequestedFrameMultiplier(unsigned multiplier) {
		if (multiplier < 1 || multiplier > detail::kMaximumStoredFrameMultiplier) return false;
		auto& requested = detail::Requested();
		requested.frameMultiplier = multiplier;
		return detail::Save(requested);
	}

	inline void UpdateCapabilities(bool superResolution, unsigned maximumMultiplier) {
		auto& status = detail::Active();
		status.superResolutionSupported = superResolution;
		status.maximumFrameMultiplier = (std::clamp)(maximumMultiplier, 1u, detail::kMaximumStoredFrameMultiplier);
	}

	inline void UpdateActiveQuality(DlssRuntime::Quality quality) { detail::Active().activeQuality = quality; }
	inline void UpdateActiveFrameMultiplier(unsigned multiplier) { detail::Active().activeFrameMultiplier = multiplier; }
}
