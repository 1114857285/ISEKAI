/*
EN: Player-facing runtime UI. ImGui remains debug/editor only.
AI_NAV: AI_NAV_GAME_UI AI_NAV_PLAYER_HUD AI_NAV_NOTICE_BOARD_UI AI_NAV_PACK_UI
*/

#include "GameUiSystem.h"
#ifdef ISEKAI_GY31_ARENA
#include "GY31/Trial.h"
#endif
#include "GameUiRoadbookSkin.h"
#include "DlssSettings.h"
#include "RoadwornEquipment.h"

#include "FrameResources.h"
#include "IsekaiCastleBattleRules.h"
#include "IsekaiCastleBriefing.h"
#include "IsekaiHighridgeBriefing.h"
#include "IsekaiMistbankBriefing.h"
#include "IsekaiCastleRecap.h"
#include "IsekaiSiegeTestSelection.h"
#include "IsekaiItemVisuals.h"
#include "RenderFrameContext.h"
#include "RuntimeEnvironment.h"
#include "Utils.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <utility>
#include <unordered_map>
#include <vector>

namespace {
	constexpr auto kTransparentBlack = isekai::roadbook::Shade;
	constexpr auto kPanel = isekai::roadbook::Leather;
	constexpr auto kPanelEdge = isekai::roadbook::Bronze;
	constexpr auto kPanelShadow = isekai::roadbook::Shadow;
	constexpr auto kHeader = isekai::roadbook::Binding;
	constexpr auto kOption = isekai::roadbook::Row;
	constexpr auto kOptionSelected = isekai::roadbook::Selection;
	constexpr auto kDisabled = isekai::roadbook::Disabled;
	constexpr auto kText = isekai::roadbook::Ivory;
	constexpr auto kMutedText = isekai::roadbook::Parchment;
	constexpr auto kWarnText = isekai::roadbook::Gold;
	constexpr auto kPrompt = isekai::roadbook::Prompt;
	constexpr GameUiColor kHealthBar = { 0.67f, 0.165f, 0.121f, 0.98f };
	constexpr GameUiColor kStaminaBar = { 0.32f, 0.53f, 0.25f, 0.98f };
	constexpr GameUiColor kEnemyBar = { 0.88f, 0.18f, 0.13f, 0.96f };
	constexpr GameUiColor kActionBar = { 0.50f, 0.72f, 0.92f, 0.96f };
	constexpr GameUiColor kHitWindowBar = { 0.96f, 0.68f, 0.20f, 0.98f };
	constexpr GameUiColor kRangeGood = { 0.32f, 0.86f, 0.52f, 0.95f };
	constexpr GameUiColor kRangeBad = { 0.92f, 0.36f, 0.22f, 0.95f };
	constexpr GameUiColor kBarBack = { 0.075f, 0.048f, 0.032f, 0.94f };
	constexpr GameUiColor kPlayerHitTint = { 0.90f, 0.08f, 0.06f, 0.18f };
	constexpr auto kStrategicBar = isekai::roadbook::Prompt;
	constexpr auto kStrategicButton = isekai::roadbook::Row;
	constexpr int kGameUiFontAtlasSize = 2048;
	constexpr int kGameUiFontCellSize = 48;
	constexpr int kGameUiFontCellPadding = 2;
	// Windows UI guidance treats 14 effective pixels as the minimum readable
	// size for semibold text in language-dependent UI. CJK glyphs lose whole
	// strokes below that size, so they must reflow instead of being shrunk.
	constexpr float kGameUiCjkMinimumReadableHeight = 14.0f;
	// Rasterize atlas glyphs above their final quad size. The atlas is an alpha
	// intermediate, so grayscale AA plus linear minification keeps small strokes
	// stable without ClearType colour fringes.
	constexpr float kGameUiFontRasterSupersample = 2.0f;
	constexpr float kGameUiFontMinimumRasterHeight = 20.0f;

	using GameUiRuntimeTextArgument = std::pair<const char*, std::string>;

	std::string FormatGameUiRuntimeTemplate(
		const char* stableEnglishTemplate,
		GameUiLanguage language,
		std::initializer_list<GameUiRuntimeTextArgument> arguments) {
		std::string text = LocalizeGameUiRuntimeText(stableEnglishTemplate, language);
		for (const GameUiRuntimeTextArgument& argument : arguments) {
			if (!argument.first || !*argument.first) continue;
			const std::string token(argument.first);
			size_t position = 0;
			while ((position = text.find(token, position)) != std::string::npos) {
				text.replace(position, token.size(), argument.second);
				position += argument.second.size();
			}
		}
		return text;
	}

	std::string FormatGameUiDecimal(float value) {
		char buffer[32] = {};
		std::snprintf(buffer, std::size(buffer), "%.1f", value);
		return buffer;
	}

	std::string LocalizeRegionalServiceState(
		const IsekaiSandboxRegionalServiceFeedback& service,
		GameUiLanguage language) {
		if (!service.unlocked) {
			return LocalizeGameUiRuntimeText("REGIONAL CHARTER REQUIRED", language);
		}
		if (service.crisisActive) {
			return FormatGameUiRuntimeTemplate("CRISIS {severity} | READY {readiness}/{required}", language, {
				{ "{severity}", std::to_string(service.crisisSeverity) },
				{ "{readiness}", std::to_string(service.readiness) },
				{ "{required}", std::to_string(service.requiredReadiness) }
			});
		}
		return FormatGameUiRuntimeTemplate("WARD {ward}/3 | PATROL {patrol}/3", language, {
			{ "{ward}", std::to_string(service.wardStrength) },
			{ "{patrol}", std::to_string(service.patrolStrength) }
		});
	}

	std::string LocalizeRegionalServiceEffect(
		const IsekaiSandboxRegionalServiceFeedback& service,
		GameUiLanguage language) {
		if (service.serviceKind == "rest") {
			return LocalizeGameUiRuntimeText(
				"Regional lodging advances campaign time, treats the Lantern Company, and lowers fatigue.",
				language);
		}
		if (service.serviceKind == "ward") {
			return FormatGameUiRuntimeTemplate(
				"Consumes one {product} to strengthen the local barrier.", language, {
					{ "{product}", LocalizeGameUiRuntimeText(service.wardProductName, language) }
				});
		}
		return LocalizeGameUiRuntimeText(
			"Local patrols and wards can resolve a crisis without sacrificing workshop stock to a raid.",
			language);
	}

	std::string LocalizeRegionalServiceObjective(
		const IsekaiSandboxRegionalServiceFeedback& service,
		GameUiLanguage language) {
		if (!service.unlocked) {
			return LocalizeGameUiRuntimeText(service.objectiveText, language);
		}
		if (service.crisisActive) {
			return FormatGameUiRuntimeTemplate(
				"{crisis} threatens the region for {seconds} more campaign seconds. Fight it personally or build readiness.",
				language, {
					{ "{crisis}", LocalizeGameUiRuntimeText(service.crisisName, language) },
					{ "{seconds}", std::to_string(service.crisisSecondsRemaining) }
				});
		}
		return LocalizeGameUiRuntimeText(
			"Prepare the region before the next ecology-driven incident.", language);
	}

	std::string LocalizeRegionalServiceSummary(
		const IsekaiSandboxRegionalServiceFeedback& service,
		GameUiLanguage language) {
		return FormatGameUiRuntimeTemplate("{facility} | {state}", language, {
			{ "{facility}", LocalizeGameUiRuntimeText(service.facilityName, language) },
			{ "{state}", LocalizeRegionalServiceState(service, language) }
		});
	}

	std::string LocalizeEscortOfficeSummary(const GameUiFocusContext& focus, GameUiLanguage language) {
		if (focus.escortOfferAvailable && !focus.escortAlreadyActive) {
			return FormatGameUiRuntimeTemplate(
				"{leader} offers {members} blades for {cost} gold / {seconds} seconds; {condition} condition ({discount}% {tier} discount).",
				language, {
					{ "{leader}", LocalizeGameUiRuntimeText(focus.escortLeader, language) },
					{ "{members}", std::to_string(focus.escortMemberCount) },
					{ "{cost}", std::to_string(focus.escortQuote) },
					{ "{seconds}", std::to_string(focus.escortDurationSeconds) },
					{ "{condition}", LocalizeGameUiRuntimeText(focus.escortCondition, language) },
					{ "{discount}", std::to_string(focus.escortDiscountPercent) },
					{ "{tier}", LocalizeGameUiRuntimeText(focus.escortRelationshipTier, language) }
				});
		}
		return LocalizeGameUiRuntimeText(
			focus.escortAlreadyActive
				? "An escort company is already traveling at your side."
				: "No trusted guard or adventurer company is waiting at Sunmarket.",
			language);
	}

	struct GameUiFontGlyph {
		float u0 = 0.0f;
		float v0 = 0.0f;
		float u1 = 0.0f;
		float v1 = 0.0f;
	};

	class GameUiFontAtlas {
	public:
		GameUiFontAtlas()
			: mPixels(static_cast<size_t>(kGameUiFontAtlasSize) * kGameUiFontAtlasSize * 4u, 0u) {
			// Keep one opaque texel available even on frames containing only solid UI.
			mPixels[0] = 255u;
			mPixels[1] = 255u;
			mPixels[2] = 255u;
			mPixels[3] = 255u;
		}

		const GameUiFontGlyph& EnsureGlyph(uint32_t codepoint, float requestedWidth, float requestedHeight) {
			const float safeWidth = (std::max)(1.0f, requestedWidth);
			const float safeHeight = (std::max)(1.0f, requestedHeight);
			const float maximumRasterDimension = static_cast<float>(
				kGameUiFontCellSize - kGameUiFontCellPadding * 2);
			const float outputMaximumDimension = (std::max)(safeWidth, safeHeight);
			const float desiredRasterScale = (std::max)(
				kGameUiFontRasterSupersample,
				kGameUiFontMinimumRasterHeight / safeHeight);
			const float rasterScale = (std::max)(1.0f, (std::min)(
				desiredRasterScale,
				maximumRasterDimension / outputMaximumDimension));
			const int rasterWidth = (std::max)(6, (std::min)(
				kGameUiFontCellSize - kGameUiFontCellPadding * 2,
				static_cast<int>(std::round(safeWidth * rasterScale))));
			const int rasterHeight = (std::max)(8, (std::min)(
				kGameUiFontCellSize - kGameUiFontCellPadding * 2,
				static_cast<int>(std::round(safeHeight * rasterScale))));
			const uint64_t key = static_cast<uint64_t>(codepoint) |
				(static_cast<uint64_t>(rasterWidth) << 32u) |
				(static_cast<uint64_t>(rasterHeight) << 40u);
			const auto found = mGlyphs.find(key);
			if (found != mGlyphs.end()) return found->second;

			const int packedWidth = rasterWidth + kGameUiFontCellPadding * 2;
			const int packedHeight = rasterHeight + kGameUiFontCellPadding * 2;
			if (mPackX + packedWidth > kGameUiFontAtlasSize) {
				mPackX = 0;
				mPackY += mPackRowHeight;
				mPackRowHeight = 0;
			}
			if (mPackY + packedHeight > kGameUiFontAtlasSize) {
				if (!mAtlasFullReported) {
					printf("[GameUI] Font atlas exhausted after %zu raster-size glyphs.\n", mGlyphs.size());
					mAtlasFullReported = true;
				}
				return mFallbackGlyph;
			}
			const int cellX = mPackX;
			const int cellY = mPackY;
			mPackX += packedWidth;
			mPackRowHeight = (std::max)(mPackRowHeight, packedHeight);
			RasterizeGlyph(codepoint, cellX, cellY, rasterWidth, rasterHeight);
			const float invSize = 1.0f / static_cast<float>(kGameUiFontAtlasSize);
			GameUiFontGlyph glyph = {
				static_cast<float>(cellX + kGameUiFontCellPadding) * invSize,
				static_cast<float>(cellY + kGameUiFontCellPadding) * invSize,
				static_cast<float>(cellX + kGameUiFontCellPadding + rasterWidth) * invSize,
				static_cast<float>(cellY + kGameUiFontCellPadding + rasterHeight) * invSize
			};
			++mVersion;
			return mGlyphs.emplace(key, glyph).first->second;
		}

		const std::vector<unsigned char>& Pixels() const { return mPixels; }
		uint64_t Version() const { return mVersion; }

	private:
		void RasterizeGlyph(
			uint32_t codepoint,
			int cellX,
			int cellY,
			int rasterWidth,
			int rasterHeight) {
			HDC dc = CreateCompatibleDC(nullptr);
			BITMAPINFO bitmapInfo = {};
			bitmapInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
			bitmapInfo.bmiHeader.biWidth = kGameUiFontCellSize;
			bitmapInfo.bmiHeader.biHeight = -kGameUiFontCellSize;
			bitmapInfo.bmiHeader.biPlanes = 1;
			bitmapInfo.bmiHeader.biBitCount = 32;
			bitmapInfo.bmiHeader.biCompression = BI_RGB;
			void* dibPixels = nullptr;
			HBITMAP bitmap = CreateDIBSection(dc, &bitmapInfo, DIB_RGB_COLORS, &dibPixels, nullptr, 0);
			const wchar_t* face = codepoint < 0x80u ? L"Segoe UI Semibold" : L"Microsoft YaHei UI";
			HFONT font = CreateFontW(-rasterHeight, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
				DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
				FF_DONTCARE, face);
			if (dc && bitmap && font && dibPixels) {
				HGDIOBJ oldBitmap = SelectObject(dc, bitmap);
				HGDIOBJ oldFont = SelectObject(dc, font);
				RECT cellRect = { 0, 0, kGameUiFontCellSize, kGameUiFontCellSize };
				FillRect(dc, &cellRect, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
				SetBkMode(dc, TRANSPARENT);
				SetTextColor(dc, RGB(255, 255, 255));
				wchar_t utf16[2] = {};
				int utf16Length = 1;
				if (codepoint <= 0xFFFFu) {
					utf16[0] = static_cast<wchar_t>(codepoint);
				}
				else {
					const uint32_t surrogate = codepoint - 0x10000u;
					utf16[0] = static_cast<wchar_t>(0xD800u + (surrogate >> 10u));
					utf16[1] = static_cast<wchar_t>(0xDC00u + (surrogate & 0x3FFu));
					utf16Length = 2;
				}
				RECT glyphRect = {
					kGameUiFontCellPadding,
					kGameUiFontCellPadding,
					kGameUiFontCellPadding + rasterWidth,
					kGameUiFontCellPadding + rasterHeight
				};
				DrawTextW(dc, utf16, utf16Length, &glyphRect,
					DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
				GdiFlush();
				const uint32_t* source = static_cast<const uint32_t*>(dibPixels);
				for (int y = kGameUiFontCellPadding; y < kGameUiFontCellPadding + rasterHeight; ++y) {
					for (int x = kGameUiFontCellPadding; x < kGameUiFontCellPadding + rasterWidth; ++x) {
						const uint32_t bgra = source[y * kGameUiFontCellSize + x];
						const size_t destination =
							(static_cast<size_t>(cellY + y) * kGameUiFontAtlasSize + static_cast<size_t>(cellX + x)) * 4u;
						mPixels[destination + 0u] = 255u;
						mPixels[destination + 1u] = 255u;
						mPixels[destination + 2u] = 255u;
						mPixels[destination + 3u] = static_cast<unsigned char>((bgra >> 16u) & 0xFFu);
					}
				}
				SelectObject(dc, oldFont);
				SelectObject(dc, oldBitmap);
			}
			if (font) DeleteObject(font);
			if (bitmap) DeleteObject(bitmap);
			if (dc) DeleteDC(dc);
		}

		std::vector<unsigned char> mPixels;
		std::unordered_map<uint64_t, GameUiFontGlyph> mGlyphs;
		GameUiFontGlyph mFallbackGlyph = {};
		int mPackX = 1;
		int mPackY = 0;
		int mPackRowHeight = 0;
		bool mAtlasFullReported = false;
		uint64_t mVersion = 1;
	};

	GameUiFontAtlas& GetGameUiFontAtlas() {
		static GameUiFontAtlas atlas;
		return atlas;
	}

	struct OverworldBottomBarLayout {
		float margin = 0.0f;
		float y = 0.0f;
		float height = 0.0f;
		float buttonWidth = 0.0f;
		float gap = 0.0f;
		float leftWidth = 0.0f;
	};

	struct StrategicMapLayout {
		float margin = 0.0f;
		float headerHeight = 0.0f;
		float footerHeight = 0.0f;
		float panelTop = 0.0f;
		float panelBottom = 0.0f;
		float panelHeight = 0.0f;
		float sideWidth = 0.0f;
		float detailWidth = 0.0f;
		float leftX = 0.0f;
		float rightX = 0.0f;
		float filterListTop = 0.0f;
		float filterRowHeight = 0.0f;
	};

	struct PartyPanelLayout {
		float margin = 0.0f;
		float headerBottom = 0.0f;
		float footerTop = 0.0f;
		float leftWidth = 0.0f;
		float rightX = 0.0f;
		float rightWidth = 0.0f;
		float rosterX = 0.0f;
		float rosterY = 0.0f;
		float rosterWidth = 0.0f;
		float rosterCardHeight = 0.0f;
		float rosterGap = 0.0f;
		float detailX = 0.0f;
		float detailY = 0.0f;
		float detailWidth = 0.0f;
		float detailHeight = 0.0f;
		float commandY = 0.0f;
		float commandHeight = 0.0f;
		float commandGap = 0.0f;
		float utilityY = 0.0f;
		float utilityHeight = 0.0f;
	};

	float ResolutionUiScale(float viewportHeight) {
		// The game UI is drawn in physical client pixels. Keep authored sizes readable
		// on high-resolution fullscreen displays instead of tying them to world LOD.
		return (std::max)(1.0f, (std::min)(1.45f, viewportHeight / 900.0f));
	}

	float GameUiCanvasScale(float viewportWidth, float viewportHeight) {
		// Author the complete UI against a 1920x1080 logical canvas, then scale it as
		// one unit. Using the shorter axis preserves composition on ultrawide screens
		// while making 2560x1440 and 3840x2160 text physically readable.
		if (viewportWidth <= 0.0f || viewportHeight <= 0.0f) return 1.0f;
		const float fitScale = (std::min)(viewportWidth / 1920.0f, viewportHeight / 1080.0f);
		return (std::max)(1.0f, (std::min)(2.0f, fitScale));
	}

	thread_local float gGameUiPhysicalCanvasScale = 1.0f;

	class GameUiPhysicalCanvasScaleScope {
	public:
		explicit GameUiPhysicalCanvasScaleScope(float scale)
			: mPreviousScale(gGameUiPhysicalCanvasScale) {
			gGameUiPhysicalCanvasScale = scale;
		}

		~GameUiPhysicalCanvasScaleScope() {
			gGameUiPhysicalCanvasScale = mPreviousScale;
		}

	private:
		float mPreviousScale = 1.0f;
	};

	void ConvertScreenCoordinatesToUiCanvas(GameUiFocusContext& focus, float inverseScale) {
		focus.mouseX *= inverseScale;
		focus.mouseY *= inverseScale;
	}

	void ConvertScreenCoordinatesToUiCanvas(
		std::vector<GameUiOverworldRegionLabel>& labels,
		float inverseScale) {
		for (GameUiOverworldRegionLabel& label : labels) {
			label.screenX *= inverseScale;
			label.screenY *= inverseScale;
			for (float& coordinate : label.boundaryScreenPoints) coordinate *= inverseScale;
		}
	}

	void ConvertScreenCoordinatesToUiCanvas(
		std::vector<GameUiOverworldPartyLabel>& labels,
		float inverseScale) {
		for (GameUiOverworldPartyLabel& label : labels) {
			label.screenX *= inverseScale;
			label.screenY *= inverseScale;
		}
	}

	void ConvertScreenCoordinatesToUiCanvas(
		std::vector<GameUiOverworldNodeLabel>& labels,
		float inverseScale) {
		for (GameUiOverworldNodeLabel& label : labels) {
			label.screenX *= inverseScale;
			label.screenY *= inverseScale;
		}
	}

	void ConvertScreenCoordinatesToUiCanvas(
		std::vector<GameUiOverworldIntelHint>& hints,
		float inverseScale) {
		for (GameUiOverworldIntelHint& hint : hints) {
			hint.screenX *= inverseScale;
			hint.screenY *= inverseScale;
			hint.radiusPixels *= inverseScale;
		}
	}

	OverworldBottomBarLayout BuildOverworldBottomBarLayout(float viewportWidth, float viewportHeight, bool minimal) {
		OverworldBottomBarLayout layout = {};
		const float uiScale = ResolutionUiScale(viewportHeight);
		layout.margin = (viewportWidth < 1000.0f ? 10.0f : 16.0f) * uiScale;
		layout.height = (minimal ? 62.0f : 82.0f) * uiScale;
		layout.buttonWidth = (minimal ? 72.0f : (viewportWidth < 1400.0f ? 120.0f : 132.0f)) * uiScale;
		layout.gap = (minimal ? 4.0f : 6.0f) * uiScale;
		layout.leftWidth = layout.buttonWidth * 4.0f + layout.gap * 3.0f;
		layout.y = viewportHeight - layout.margin - layout.height;
		return layout;
	}

	StrategicMapLayout BuildStrategicMapLayout(float viewportWidth, float viewportHeight) {
		StrategicMapLayout layout = {};
		layout.margin = viewportWidth < 1000.0f ? 14.0f : 24.0f;
		layout.headerHeight = viewportWidth < 1000.0f ? 42.0f : 54.0f;
		layout.footerHeight = viewportWidth < 1000.0f ? 28.0f : 34.0f;
		layout.panelTop = layout.margin + layout.headerHeight + 12.0f;
		layout.panelBottom = viewportHeight - layout.margin - layout.footerHeight - 12.0f;
		layout.panelHeight = layout.panelBottom - layout.panelTop;
		layout.sideWidth = (std::min)(viewportWidth * 0.235f, 430.0f);
		layout.detailWidth = (std::min)(viewportWidth * 0.275f, 500.0f);
		layout.leftX = layout.margin;
		layout.rightX = viewportWidth - layout.margin - layout.detailWidth;
		layout.filterListTop = layout.panelTop + 54.0f;
		layout.filterRowHeight = (std::min)(52.0f, (layout.panelHeight - 66.0f) / 10.0f);
		return layout;
	}

	struct TeravaAtlasLayout {
		float s, margin, y, buttonW, buttonH, firstX, gap;
		float ButtonX(int i) const { return firstX + i * (buttonW + gap); }
	};

	TeravaAtlasLayout BuildTeravaAtlasLayout(float w, float h) {
		const float s = std::clamp(h / 900.f, .72f, 1.8f);
		const float m = 24.f * s, g = 7.f * s;
		const float bw = (std::min)(128.f * s, (w * .61f - g * 4.f) / 5.f);
		return {s, m, m, bw, 33.f * s, w - m - bw * 5.f - g * 4.f, g};
	}

	const char* TeravaText(GameUiLanguage lang, const char* zh, const char* en, const char* ja) {
		return lang == GameUiLanguage::SimplifiedChinese ? zh : lang == GameUiLanguage::Japanese ? ja : en;
	}

	constexpr int kSystemGraphicsRow = 5;
	constexpr int kGraphicsUpscalingRow = 0;
	constexpr int kGraphicsFrameGenRow = 1;
	constexpr int kGraphicsBackRow = 2;
	constexpr int kGraphicsSettingsRows = kGraphicsBackRow + 1;
	constexpr DlssRuntime::Quality kDlssQualities[] = {
		DlssRuntime::Quality::Off, DlssRuntime::Quality::Quality, DlssRuntime::Quality::Balanced,
		DlssRuntime::Quality::Performance, DlssRuntime::Quality::UltraPerformance, DlssRuntime::Quality::Native
	};

	const char* DlssQualityText(GameUiLanguage language, DlssRuntime::Quality quality) {
		using Quality = DlssRuntime::Quality;
		switch (quality) {
		case Quality::Quality: return TeravaText(language, "质量", "Quality", "クオリティ");
		case Quality::Balanced: return TeravaText(language, "均衡", "Balanced", "バランス");
		case Quality::Performance: return TeravaText(language, "性能", "Performance", "パフォーマンス");
		case Quality::UltraPerformance: return TeravaText(language, "超级性能", "Ultra Performance", "ウルトラパフォーマンス");
		case Quality::Native: return "DLAA";
		case Quality::Off: break;
		}
		return TeravaText(language, "关闭", "Off", "オフ");
	}

	struct SettingsBox {
		float x, y, w, h;
		bool Contains(float px, float py) const {
			return px >= x && px < x + w && py >= y && py < y + h;
		}
	};

	SettingsBox SystemGraphicsButton(float panelX, float panelY, float panelW, float panelH) {
		const float contentScale = (std::clamp)(panelH / 480.f, .60f, 1.f);
		return {panelX + 36.f, panelY + 304.f * contentScale, (panelW - 82.f) * .5f, 46.f * contentScale};
	}

	SettingsBox SystemGraphicsOption(float panelX, float panelY, float panelW, float panelH, int row) {
		const float firstY = (std::clamp)(panelH * .22f, 72.f, 112.f);
		const float rowStep = (std::min)(58.f, panelH * .12f);
		return {panelX + 36.f, panelY + firstY + rowStep * static_cast<float>(row), panelW - 72.f, rowStep - 8.f};
	}

	bool TeravaNodeVisible(const IsekaiTerava::Generated::MapNode& node, const IsekaiTerava::Camera& cam) {
		return node.kind <= 1 || cam.view.widthKm < 600.f;
	}

	PartyPanelLayout BuildPartyPanelLayout(float viewportWidth, float viewportHeight) {
		PartyPanelLayout layout = {};
		layout.margin = (std::max)(20.0f, viewportWidth * 0.018f);
		layout.headerBottom = (std::max)(112.0f, viewportHeight * 0.12f);
		layout.footerTop = viewportHeight - (std::max)(78.0f, viewportHeight * 0.085f);
		layout.leftWidth = (std::min)(viewportWidth * 0.34f, 760.0f);
		layout.rightX = layout.margin + layout.leftWidth + 14.0f;
		layout.rightWidth = viewportWidth - layout.margin - layout.rightX;
		layout.rosterX = layout.margin + 14.0f;
		layout.rosterY = layout.headerBottom + 54.0f;
		layout.rosterWidth = layout.leftWidth - 28.0f;
		layout.rosterGap = 14.0f;
		layout.rosterCardHeight = (std::min)(176.0f,
			(layout.footerTop - layout.rosterY - layout.rosterGap * 2.0f - 18.0f) / 3.0f);
		layout.detailX = layout.rightX + 18.0f;
		layout.detailY = layout.headerBottom + 54.0f;
		layout.detailWidth = layout.rightWidth - 36.0f;
		layout.detailHeight = (std::min)(240.0f,
			(std::max)(176.0f, (layout.footerTop - layout.headerBottom) * 0.29f));
		layout.commandGap = 12.0f;
		layout.commandY = layout.detailY + layout.detailHeight + 58.0f;
		layout.utilityY = layout.footerTop - 68.0f;
		layout.utilityHeight = 52.0f;
		layout.commandHeight = (std::min)(170.0f,
			(layout.utilityY - layout.commandY - layout.commandGap * 2.0f - 10.0f) / 3.0f);
		return layout;
	}

	struct MarketHitRect {
		float x = 0.0f;
		float y = 0.0f;
		float w = 0.0f;
		float h = 0.0f;
	};

	struct MarketPanelLayout {
		float margin = 28.0f;
		float headerBottom = 112.0f;
		float footerTop = 0.0f;
		float leftW = 0.0f;
		float centerX = 0.0f;
		float centerW = 0.0f;
		float rightX = 0.0f;
		float rightW = 0.0f;
		float listY = 0.0f;
		float cardH = 0.0f;
		int offersPerPage = 4;
		MarketHitRect previousPage;
		MarketHitRect nextPage;

		MarketHitRect OfferRect(int pageRow) const {
			return { rightX + 12.0f, listY + static_cast<float>(pageRow) * (cardH + 10.0f),
				rightW - 24.0f, cardH };
		}
	};

	MarketPanelLayout BuildMarketPanelLayout(float vw, float vh) {
		MarketPanelLayout layout;
		layout.footerTop = vh - 70.0f;
		layout.leftW = vw * 0.30f;
		layout.centerX = layout.margin + layout.leftW + 18.0f;
		layout.centerW = vw * 0.27f;
		layout.rightW = (std::min)(470.0f, vw * 0.34f);
		layout.rightX = vw - layout.rightW - layout.margin;
		layout.listY = layout.headerBottom + 54.0f;
		const float pagerY = layout.footerTop - 48.0f;
		const float listHeight = (std::max)(100.0f, pagerY - 12.0f - layout.listY);
		layout.offersPerPage = listHeight >= 590.0f ? 5 : (listHeight >= 360.0f ? 4 : 3);
		layout.cardH = (std::min)(118.0f,
			(listHeight - static_cast<float>(layout.offersPerPage - 1) * 10.0f) /
			static_cast<float>(layout.offersPerPage));
		const float pagerW = (layout.rightW - 36.0f) * 0.5f;
		layout.previousPage = { layout.rightX + 12.0f, pagerY, pagerW, 36.0f };
		layout.nextPage = { layout.rightX + 24.0f + pagerW, pagerY, pagerW, 36.0f };
		return layout;
	}

	const char* SmithySalvageTitle(GameUiLanguage language) {
		return language == GameUiLanguage::English ? "Smithy salvage" :
			language == GameUiLanguage::Japanese ? "鍛冶屋の素材買取" : "铁匠铺·废料回收";
	}

	IsekaiSandboxMarketFeedback BuildFocusedTownMarket(const GameUiFocusContext& focus) {
		IsekaiSandboxMarketFeedback market = BuildIsekaiSandboxMarketFeedback(
			focus.marketSettlementId.empty() ? focus.currentLayer : focus.marketSettlementId);
		if (!focus.merchantSalvageOnly) return market;
		if (market.marketId != "greenfall") return {};
		// Selection, confirm and rendering must all use this same projection.
		market.offers.erase(std::remove_if(market.offers.begin(), market.offers.end(),
			[](const IsekaiSandboxMarketOfferFeedback& offer) {
				return offer.offerId != "sell_monster_material" || offer.playerBuys;
			}), market.offers.end());
		market.economyActors.clear();
		return market;
	}

	constexpr int ConsumeArenaHorizontalAxis(float axis, float deltaTime, bool repeat,
		int& heldDirection, float& repeatTimer) {
		const int direction = axis >= -1.0f && axis <= 1.0f
			? (axis > 0.25f ? 1 : (axis < -0.25f ? -1 : 0)) : 0;
		if (direction == 0) {
			heldDirection = 0;
			repeatTimer = 0.0f;
			return 0;
		}
		if (direction != heldDirection) {
			heldDirection = direction;
			repeatTimer = 0.18f;
			return direction;
		}
		if (!repeat) return 0;
		const float elapsed = deltaTime > 0.0f ? (deltaTime < 0.18f ? deltaTime : 0.18f) : 0.0f;
		repeatTimer -= elapsed;
		if (repeatTimer > 0.0f) return 0;
		repeatTimer = 0.18f;
		return direction;
	}

	constexpr bool ArenaHorizontalAxisContractHolds() {
		int held = 0;
		float timer = 0.0f;
		if (ConsumeArenaHorizontalAxis(1.0f, 0.016f, false, held, timer) != 1) return false;
		for (int frame = 0; frame < 30; ++frame) {
			if (ConsumeArenaHorizontalAxis(1.0f, 0.016f, false, held, timer) != 0) return false;
		}
		if (ConsumeArenaHorizontalAxis(0.0f, 0.016f, false, held, timer) != 0 || held != 0 || timer != 0.0f) return false;
		if (ConsumeArenaHorizontalAxis(-1.0f, 0.016f, true, held, timer) != -1) return false;
		if (ConsumeArenaHorizontalAxis(-1.0f, 0.09f, true, held, timer) != 0) return false;
		if (ConsumeArenaHorizontalAxis(-1.0f, 0.10f, true, held, timer) != -1) return false;
		if (ConsumeArenaHorizontalAxis(1.0f, 0.016f, true, held, timer) != 1) return false;
		if (ConsumeArenaHorizontalAxis(0.20f, 0.016f, true, held, timer) != 0 || held != 0 || timer != 0.0f) return false;
		return ConsumeArenaHorizontalAxis(1.0f, 0.016f, true, held, timer) == 1;
	}
	static_assert(ArenaHorizontalAxisContractHolds(), "Arena horizontal edge/repeat contract");

#include "IsekaiArenaMenuPolicy.inl"

	bool PointInsideRect(float x, float y, float left, float top, float width, float height) {
		return x >= left && x <= left + width && y >= top && y <= top + height;
	}

	int HitOverworldBottomBarButton(const GameUiInput& input, bool minimal) {
		if (!input.mousePrimaryPressed || !input.mousePositionValid ||
			input.viewportWidth <= 0 || input.viewportHeight <= 0) return -1;
		const OverworldBottomBarLayout layout = BuildOverworldBottomBarLayout(
			static_cast<float>(input.viewportWidth), static_cast<float>(input.viewportHeight), minimal);
		if (input.mouseY < layout.y || input.mouseY > layout.y + layout.height ||
			input.mouseX < layout.margin || input.mouseX > layout.margin + layout.leftWidth) return -1;
		for (int index = 0; index < 4; ++index) {
			const float x = layout.margin + static_cast<float>(index) * (layout.buttonWidth + layout.gap);
			if (input.mouseX >= x && input.mouseX <= x + layout.buttonWidth) return index;
		}
		return -1;
	}

	GameUiColor RoamingRelationUiColor(const std::string& state) {
		if (state == "ally" || state.find("RELATION ally") != std::string::npos) {
			return kRangeGood;
		}
		if (state == "neutral" || state.find("RELATION neutral") != std::string::npos) {
			return kText;
		}
		return kWarnText;
	}

	bool IsRoamingEncounterTalkState(const std::string& state) {
		return state == "ally" || state == "neutral" ||
			state.find("RELATION ally") != std::string::npos ||
			state.find("RELATION neutral") != std::string::npos;
	}

	void EnsureGameUiLocalizationCatalogReady() {
		static const bool catalogValid = []() {
			std::string error;
			const bool valid = ValidateGameUiLocalizationCatalog(&error);
			if (valid) {
				printf("[GameUI] Localization catalog ready: %zu keys x 3 languages.\n",
					GameUiLocalizationCatalogEntryCount());
			}
			else {
				printf("[GameUI] Localization catalog invalid: %s\n", error.c_str());
			}
			return valid;
		}();
		(void)catalogValid;
	}

	void PushBareUiRect(std::vector<GameUiRectCommand>& rects, float x, float y, float w, float h, GameUiColor color) {
		if (w <= 0.0f || h <= 0.0f || color.a <= 0.0f) {
			return;
		}
		GameUiRectCommand command = {};
		command.x = x * gGameUiPhysicalCanvasScale;
		command.y = y * gGameUiPhysicalCanvasScale;
		command.w = w * gGameUiPhysicalCanvasScale;
		command.h = h * gGameUiPhysicalCanvasScale;
		command.color = color;
		rects.push_back(command);
	}

	bool UiSameColor(GameUiColor a, GameUiColor b) {
		return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
	}

	void PushRect(std::vector<GameUiRectCommand>& rects, float x, float y, float w, float h, GameUiColor color) {
		const bool header = UiSameColor(color,kHeader);
		const bool floating = UiSameColor(color,kPrompt);
		// Historic panels used local charcoal/blue chrome rather than tokens.
		// Bring those low-chroma surfaces into the shared skin, but leave quest,
		// faction and combat colors, icon art and text contrast untouched.
		if (w>=85.f && h>=24.f && color.a>=.66f && color.r<.31f && color.g<.33f && color.b<.35f &&
			(color.g>color.r*1.12f || color.b>color.r*1.12f)) {
			const float luminance = color.r*.22f+color.g*.60f+color.b*.18f;
			color = {luminance*1.18f+.019f,luminance*.84f+.014f,luminance*.57f+.014f,color.a};
		}
		PushBareUiRect(rects,x,y,w,h,color);
		if (!(header || floating || UiSameColor(color,kPanel)) || w < 120.f || h < 28.f) return;
		const auto edge = isekai::roadbook::Inlay;
		PushBareUiRect(rects,x+5.f,y+4.f,w-10.f,1.f,edge);
		PushBareUiRect(rects,x+5.f,y+h-5.f,w-10.f,1.f,edge);
		if (!header) return;
		// Brass stepped inlay at the two ends of the binding, outside text insets.
		for (float corner : {x+9.f,x+w-9.f}) {
			for (int row = -2; row <= 2; ++row) {
				const float half = 3.f-static_cast<float>(std::abs(row));
				PushBareUiRect(rects,corner-half,y+h*.5f+row,half*2.f,1.f,kPanelEdge);
			}
		}
	}

	void PushRectOutline(
		std::vector<GameUiRectCommand>& rects,
		float x,
		float y,
		float w,
		float h,
		float thickness,
		GameUiColor color);

	void PushFontGlyph(
		std::vector<GameUiRectCommand>& rects,
		float x,
		float y,
		float w,
		float h,
		const GameUiFontGlyph& glyph,
		GameUiColor color) {
		if (w <= 0.0f || h <= 0.0f || color.a <= 0.0f) return;
		GameUiRectCommand command = {};
		command.x = std::round(x * gGameUiPhysicalCanvasScale);
		command.y = std::round(y * gGameUiPhysicalCanvasScale);
		command.w = std::round(w * gGameUiPhysicalCanvasScale);
		command.h = std::round(h * gGameUiPhysicalCanvasScale);
		command.color = color;
		command.u0 = glyph.u0;
		command.v0 = glyph.v0;
		command.u1 = glyph.u1;
		command.v1 = glyph.v1;
		command.textureKind = 1;
		rects.push_back(command);
	}

	void PushThumbnailAtlasRect(std::vector<GameUiRectCommand>& rects, const IsekaiItemThumbnailUv& uv,
		float x, float y, float w, float h) {
		GameUiRectCommand command = {};
		command.x = x * gGameUiPhysicalCanvasScale;
		command.y = y * gGameUiPhysicalCanvasScale;
		command.w = w * gGameUiPhysicalCanvasScale;
		command.h = h * gGameUiPhysicalCanvasScale;
		command.u0 = uv.u0;
		command.v0 = uv.v0;
		command.u1 = uv.u1;
		command.v1 = uv.v1;
		command.textureKind = 2;
		rects.push_back(command);
	}

	void PushThumbnailAtlasTile(std::vector<GameUiRectCommand>& rects, const IsekaiItemThumbnailUv& uv,
		float x, float y, float size) {
		PushThumbnailAtlasRect(rects, uv, x, y, size, size);
	}

	bool PushItemThumbnail(
		std::vector<GameUiRectCommand>& rects,
		const std::string& itemId,
		float x,
		float y,
		float size,
		GameUiColor accent,
		GameUiColor back = GameUiColor{ 0.025f, 0.035f, 0.045f, 0.96f }) {
		IsekaiItemThumbnailUv uv = {};
		if (!GetIsekaiItemThumbnailUv(itemId, uv)) return false;
		PushRect(rects, x, y, size, size, back);
		PushRectOutline(rects, x, y, size, size, 2.0f, accent);
		PushThumbnailAtlasTile(rects, uv, x + 3.0f, y + 3.0f, size - 6.0f);
		return true;
	}

	void PushRectOutline(
		std::vector<GameUiRectCommand>& rects,
		float x,
		float y,
		float w,
		float h,
		float thickness,
		GameUiColor color) {
		PushRect(rects, x, y, w, thickness, color);
		PushRect(rects, x, y + h - thickness, w, thickness, color);
		PushRect(rects, x, y, thickness, h, color);
		PushRect(rects, x + w - thickness, y, thickness, h, color);
	}

	void PushDiamondSymbol(
		std::vector<GameUiRectCommand>& rects,
		float centerX,
		float centerY,
		float size,
		float thickness,
		GameUiColor color,
		bool filled) {
		const int steps = 4;
		const float pixel = size / static_cast<float>(steps * 2 + 1);
		for (int row = -steps; row <= steps; ++row) {
			const int halfWidth = steps - std::abs(row);
			if (filled || halfWidth == 0) {
				PushRect(rects,
					centerX - (static_cast<float>(halfWidth) + 0.5f) * pixel,
					centerY + (static_cast<float>(row) - 0.5f) * pixel,
					static_cast<float>(halfWidth * 2 + 1) * pixel,
					pixel,
					color);
			}
			else {
				const float edgeX = static_cast<float>(halfWidth) * pixel;
				PushRect(rects, centerX - edgeX - thickness * 0.5f,
					centerY + (static_cast<float>(row) - 0.5f) * pixel, thickness, pixel, color);
				PushRect(rects, centerX + edgeX - thickness * 0.5f,
					centerY + (static_cast<float>(row) - 0.5f) * pixel, thickness, pixel, color);
			}
		}
	}

	void PushOverworldNodeSymbol(
		std::vector<GameUiRectCommand>& rects,
		float centerX,
		float centerY,
		float size,
		GameUiOverworldNodeKind kind,
		GameUiColor color) {
		const float thickness = (std::max)(1.0f, size * 0.14f);
		switch (kind) {
		case GameUiOverworldNodeKind::Settlement:
			PushRectOutline(rects, centerX - size * 0.5f, centerY - size * 0.5f,
				size, size, thickness, color);
			PushRect(rects, centerX - thickness * 0.5f, centerY, thickness, size * 0.5f, color);
			break;
		case GameUiOverworldNodeKind::AdventureSite:
			PushDiamondSymbol(rects, centerX, centerY, size, thickness, color, false);
			PushRect(rects, centerX - thickness * 0.5f, centerY - thickness * 1.5f,
				thickness, thickness * 3.0f, color);
			break;
		case GameUiOverworldNodeKind::DangerSite:
			for (int step = -3; step <= 3; ++step) {
				const float offset = static_cast<float>(step) * size / 8.0f;
				PushRect(rects, centerX + offset - thickness * 0.5f,
					centerY + offset - thickness * 0.5f, thickness, thickness, color);
				PushRect(rects, centerX + offset - thickness * 0.5f,
					centerY - offset - thickness * 0.5f, thickness, thickness, color);
			}
			break;
		case GameUiOverworldNodeKind::ResourceSite:
			PushRect(rects, centerX - thickness * 0.5f, centerY - size * 0.5f,
				thickness, size, color);
			PushRect(rects, centerX - size * 0.5f, centerY - thickness * 0.5f,
				size, thickness, color);
			break;
		case GameUiOverworldNodeKind::Waypoint:
		default:
			PushDiamondSymbol(rects, centerX, centerY, size, thickness, color, true);
			break;
		}
	}

	void PushOverworldPartySymbol(
		std::vector<GameUiRectCommand>& rects,
		float centerX,
		float centerY,
		float size,
		GameUiOverworldPartyRelation relation,
		GameUiColor color) {
		const float thickness = (std::max)(1.0f, size * 0.14f);
		switch (relation) {
		case GameUiOverworldPartyRelation::Ally:
			PushRect(rects, centerX - thickness * 0.5f, centerY - size * 0.5f, thickness, size, color);
			PushRect(rects, centerX - size * 0.5f, centerY - thickness * 0.5f, size, thickness, color);
			break;
		case GameUiOverworldPartyRelation::Enemy:
			for (int row = 0; row < 5; ++row) {
				const float width = size * (static_cast<float>(row) + 1.0f) / 5.0f;
				PushRect(rects, centerX - width * 0.5f,
					centerY - size * 0.5f + static_cast<float>(row) * size / 5.0f,
					width, size / 5.0f, color);
			}
			break;
		case GameUiOverworldPartyRelation::Neutral:
		default:
			PushDiamondSymbol(rects, centerX, centerY, size, thickness, color, false);
			break;
		}
	}

	void PushOverworldPlayerPartySymbol(
		std::vector<GameUiRectCommand>& rects,
		float centerX,
		float centerY,
		float size,
		GameUiColor color) {
		const float thickness = (std::max)(1.0f, size * 0.12f);
		PushDiamondSymbol(rects, centerX, centerY, size, thickness, color, false);
		PushRect(rects, centerX - thickness * 0.5f, centerY - size * 0.30f,
			thickness, size * 0.60f, color);
		PushRect(rects, centerX - size * 0.30f, centerY - thickness * 0.5f,
			size * 0.60f, thickness, color);
	}

	void PushOverworldHeraldrySymbol(
		std::vector<GameUiRectCommand>& rects,
		float centerX,
		float centerY,
		float size,
		GameUiOverworldHeraldry heraldry,
		GameUiColor color) {
		const float t = (std::max)(1.0f, size * 0.11f);
		switch (heraldry) {
		case GameUiOverworldHeraldry::Leaf:
			PushDiamondSymbol(rects, centerX, centerY, size * 0.78f, t, color, false);
			PushRect(rects, centerX - t * 0.5f, centerY - size * 0.34f, t, size * 0.68f, color);
			break;
		case GameUiOverworldHeraldry::Anvil:
			PushRect(rects, centerX - size * 0.42f, centerY - size * 0.24f, size * 0.84f, t * 1.35f, color);
			PushRect(rects, centerX - size * 0.23f, centerY - size * 0.10f, size * 0.46f, size * 0.25f, color);
			PushRect(rects, centerX - t * 0.55f, centerY + size * 0.10f, t * 1.10f, size * 0.25f, color);
			break;
		case GameUiOverworldHeraldry::Sun:
			PushDiamondSymbol(rects, centerX, centerY, size * 0.48f, t, color, true);
			PushRect(rects, centerX - t * 0.5f, centerY - size * 0.50f, t, size, color);
			PushRect(rects, centerX - size * 0.50f, centerY - t * 0.5f, size, t, color);
			break;
		case GameUiOverworldHeraldry::Ruin:
			PushRectOutline(rects, centerX - size * 0.38f, centerY - size * 0.38f,
				size * 0.76f, size * 0.76f, t, color);
			PushRect(rects, centerX - t * 0.5f, centerY - size * 0.38f, t, size * 0.38f, color);
			PushRect(rects, centerX, centerY, size * 0.38f, t, color);
			break;
		case GameUiOverworldHeraldry::Flame:
			for (int row = 0; row < 5; ++row) {
				const float width = size * (0.22f + static_cast<float>(row) * 0.12f);
				PushRect(rects, centerX - width * 0.5f,
					centerY - size * 0.44f + static_cast<float>(row) * size * 0.18f,
					width, size * 0.17f, color);
			}
			break;
		case GameUiOverworldHeraldry::Tree:
			PushDiamondSymbol(rects, centerX, centerY - size * 0.12f, size * 0.72f, t, color, true);
			PushRect(rects, centerX - t * 0.5f, centerY, t, size * 0.42f, color);
			break;
		case GameUiOverworldHeraldry::Crystal:
			PushDiamondSymbol(rects, centerX, centerY, size * 0.86f, t, color, false);
			PushRect(rects, centerX - t * 0.5f, centerY - size * 0.38f, t, size * 0.76f, color);
			break;
		case GameUiOverworldHeraldry::Prism:
			PushDiamondSymbol(rects, centerX, centerY, size * 0.86f, t, color, false);
			PushDiamondSymbol(rects, centerX, centerY, size * 0.46f, t, color, false);
			break;
		case GameUiOverworldHeraldry::CrownedLeaf:
			PushDiamondSymbol(rects, centerX, centerY + size * 0.08f, size * 0.68f, t, color, false);
			PushRect(rects, centerX - t * 0.5f, centerY - size * 0.22f, t, size * 0.56f, color);
			PushRect(rects, centerX - size * 0.34f, centerY - size * 0.44f, size * 0.68f, t, color);
			PushRect(rects, centerX - size * 0.30f, centerY - size * 0.44f, t, size * 0.18f, color);
			PushRect(rects, centerX + size * 0.25f, centerY - size * 0.44f, t, size * 0.18f, color);
			break;
		case GameUiOverworldHeraldry::MoonPine:
			PushDiamondSymbol(rects, centerX - size * 0.10f, centerY - size * 0.06f, size * 0.62f, t, color, true);
			PushRect(rects, centerX - t * 0.5f, centerY, t, size * 0.42f, color);
			PushDiamondSymbol(rects, centerX + size * 0.25f, centerY - size * 0.25f, size * 0.34f, t, color, false);
			break;
		case GameUiOverworldHeraldry::CaravanWheel:
			PushDiamondSymbol(rects, centerX, centerY, size * 0.78f, t, color, false);
			PushRect(rects, centerX - t * 0.5f, centerY - size * 0.38f, t, size * 0.76f, color);
			PushRect(rects, centerX - size * 0.38f, centerY - t * 0.5f, size * 0.76f, t, color);
			PushDiamondSymbol(rects, centerX, centerY, size * 0.20f, t, color, true);
			break;
		case GameUiOverworldHeraldry::CovenantHorns:
			PushRect(rects, centerX - t * 0.5f, centerY - size * 0.08f, t, size * 0.48f, color);
			PushRect(rects, centerX - size * 0.35f, centerY - size * 0.34f, t, size * 0.36f, color);
			PushRect(rects, centerX + size * 0.30f, centerY - size * 0.34f, t, size * 0.36f, color);
			PushRect(rects, centerX - size * 0.35f, centerY - size * 0.34f, size * 0.24f, t, color);
			PushRect(rects, centerX + size * 0.11f, centerY - size * 0.34f, size * 0.24f, t, color);
			PushDiamondSymbol(rects, centerX, centerY + size * 0.10f, size * 0.45f, t, color, false);
			break;
		default:
			PushDiamondSymbol(rects, centerX, centerY, size * 0.72f, t, color, false);
			break;
		}
	}

	void PushTerritoryBoundary(
		std::vector<GameUiRectCommand>& rects,
		const std::vector<float>& points,
		GameUiColor color,
		bool selected) {
		const size_t pointCount = points.size() / 2u;
		if (pointCount < 3u) return;
		GameUiColor shadow = { 0.0f, 0.0f, 0.0f, selected ? 0.46f : 0.30f };
		GameUiColor wash = color;
		wash.a = selected ? 0.13f : 0.065f;
		float centerX = 0.0f;
		float centerY = 0.0f;
		for (size_t index = 0; index < pointCount; ++index) {
			centerX += points[index * 2u];
			centerY += points[index * 2u + 1u];
		}
		centerX /= static_cast<float>(pointCount);
		centerY /= static_cast<float>(pointCount);
		// Sparse interior strokes identify ownership without obscuring the terrain.
		for (size_t index = 0; index < pointCount; index += 2u) {
			const float x = points[index * 2u];
			const float y = points[index * 2u + 1u];
			for (int step = 2; step <= 8; step += 2) {
				const float alpha = static_cast<float>(step) / 10.0f;
				PushRect(rects, centerX + (x - centerX) * alpha - 1.0f,
					centerY + (y - centerY) * alpha - 1.0f, 2.0f, 2.0f, wash);
			}
		}
		for (size_t index = 0; index < pointCount; ++index) {
			const size_t next = (index + 1u) % pointCount;
			const float x0 = points[index * 2u];
			const float y0 = points[index * 2u + 1u];
			const float x1 = points[next * 2u];
			const float y1 = points[next * 2u + 1u];
			const float distance = std::sqrt((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0));
			const int steps = (std::max)(1, static_cast<int>(std::ceil(distance / (selected ? 7.0f : 9.0f))));
			for (int step = 0; step < steps; step += 2) {
				const float alpha = static_cast<float>(step) / static_cast<float>(steps);
				const float dot = selected ? 4.0f : 3.0f;
				const float x = x0 + (x1 - x0) * alpha;
				const float y = y0 + (y1 - y0) * alpha;
				PushRect(rects, x - dot * 0.5f - 1.0f, y - dot * 0.5f + 1.0f,
					dot + 2.0f, dot + 2.0f, shadow);
				PushRect(rects, x - dot * 0.5f, y - dot * 0.5f, dot, dot, color);
			}
		}
	}

	void PushOverworldBanner(
		std::vector<GameUiRectCommand>& rects,
		float x,
		float y,
		float width,
		float height,
		GameUiColor bannerColor,
		GameUiOverworldNodeKind kind,
		GameUiColor symbolColor) {
		PushRect(rects, x, y, width, height - 5.0f, bannerColor);
		const float pointW = width * 0.5f;
		PushRect(rects, x + width * 0.25f, y + height - 5.0f, pointW, 3.0f, bannerColor);
		PushRect(rects, x + width * 0.38f, y + height - 2.0f, width * 0.24f, 2.0f, bannerColor);
		PushRectOutline(rects, x, y, width, height - 5.0f, 1.0f,
			GameUiColor{ symbolColor.r, symbolColor.g, symbolColor.b, 0.72f });
		PushOverworldNodeSymbol(rects, x + width * 0.5f, y + (height - 5.0f) * 0.5f,
			(std::min)(width - 8.0f, height - 13.0f), kind, symbolColor);
	}

	void PushOverworldPartyBanner(
		std::vector<GameUiRectCommand>& rects,
		float x,
		float y,
		float width,
		float height,
		GameUiColor bannerColor,
		GameUiOverworldPartyRelation relation,
		bool isPlayerParty,
		GameUiColor symbolColor) {
		PushRect(rects, x, y, width, height - 5.0f, bannerColor);
		PushRect(rects, x + width * 0.25f, y + height - 5.0f, width * 0.5f, 3.0f, bannerColor);
		PushRect(rects, x + width * 0.38f, y + height - 2.0f, width * 0.24f, 2.0f, bannerColor);
		PushRectOutline(rects, x, y, width, height - 5.0f, 1.0f,
			GameUiColor{ symbolColor.r, symbolColor.g, symbolColor.b, 0.72f });
		const float symbolSize = (std::min)(width - 8.0f, height - 13.0f);
		if (isPlayerParty) {
			PushOverworldPlayerPartySymbol(rects, x + width * 0.5f,
				y + (height - 5.0f) * 0.5f, symbolSize, symbolColor);
		}
		else {
			PushOverworldPartySymbol(rects, x + width * 0.5f,
				y + (height - 5.0f) * 0.5f, symbolSize, relation, symbolColor);
		}
	}

	enum class OverworldMarkerLod {
		Near,
		Mid,
		MidFar,
		Far
	};

	OverworldMarkerLod ResolveOverworldMarkerLod(float cameraDistance) {
		if (cameraDistance <= 42.0f) return OverworldMarkerLod::Near;
		if (cameraDistance <= 64.0f) return OverworldMarkerLod::Mid;
		if (cameraDistance <= 82.0f) return OverworldMarkerLod::MidFar;
		return OverworldMarkerLod::Far;
	}

	bool OverworldPartyVisibleAtLod(const GameUiOverworldPartyLabel& label, OverworldMarkerLod lod) {
		// A strategic engagement is still an ordinary pair of campaign parties, not
		// a permanent high-priority objective. It must obey the same far-distance
		// visibility rule as every other party marker.
		return lod != OverworldMarkerLod::Far || label.isPlayerParty || label.objectiveTracked;
	}

	bool OverworldPartyDetailAvailableAtLod(OverworldMarkerLod lod) {
		return lod == OverworldMarkerLod::Near;
	}

	struct OverworldNodeDisplayGroup {
		uint32_t stableId = 0;
		float screenX = 0.0f;
		float screenY = 0.0f;
		const GameUiOverworldNodeLabel* representative = nullptr;
		std::vector<const GameUiOverworldNodeLabel*> members;

		bool IsCluster() const { return members.size() > 1u; }
	};

	int OverworldNodeClusterPriority(const GameUiOverworldNodeLabel& label) {
		const int kindPriority = label.kind == GameUiOverworldNodeKind::Settlement ? 50 :
			label.kind == GameUiOverworldNodeKind::DangerSite ? 40 :
			label.kind == GameUiOverworldNodeKind::AdventureSite ? 30 :
			label.kind == GameUiOverworldNodeKind::ResourceSite ? 20 : 10;
		return kindPriority + (label.activePartiesInside > 0 ? 5 : 0) +
			(label.dangerLevel > 0.05f ? 2 : 0);
	}

	bool OverworldNodesShareAuthorityVisual(
		const GameUiOverworldNodeLabel& left,
		const GameUiOverworldNodeLabel& right) {
		const float dr = left.bannerColor.r - right.bannerColor.r;
		const float dg = left.bannerColor.g - right.bannerColor.g;
		const float db = left.bannerColor.b - right.bannerColor.b;
		return dr * dr + dg * dg + db * db <= 0.0025f;
	}

	std::vector<OverworldNodeDisplayGroup> BuildOverworldNodeDisplayGroups(
		const std::vector<GameUiOverworldNodeLabel>& labels,
		OverworldMarkerLod lod,
		float uiScale,
		const std::array<bool, 10>* filters) {
		std::vector<OverworldNodeDisplayGroup> groups;
		groups.reserve(labels.size());
		const bool clusterEnabled = lod == OverworldMarkerLod::MidFar || lod == OverworldMarkerLod::Far;
		const float clusterRadius = (lod == OverworldMarkerLod::Far ? 108.0f : 78.0f) * uiScale;
		const float clusterRadiusSq = clusterRadius * clusterRadius;
		for (const GameUiOverworldNodeLabel& label : labels) {
			if (filters && !(*filters)[1u + static_cast<size_t>(label.kind)]) continue;
			if (label.nameText.empty() || !std::isfinite(label.screenX) || !std::isfinite(label.screenY)) continue;

			OverworldNodeDisplayGroup* bestGroup = nullptr;
			float bestDistanceSq = clusterRadiusSq;
			if (clusterEnabled) {
				for (OverworldNodeDisplayGroup& group : groups) {
					if (!group.representative || !OverworldNodesShareAuthorityVisual(*group.representative, label)) continue;
					const float dx = group.screenX - label.screenX;
					const float dy = group.screenY - label.screenY;
					const float distanceSq = dx * dx + dy * dy;
					if (distanceSq <= bestDistanceSq) {
						bestDistanceSq = distanceSq;
						bestGroup = &group;
					}
				}
			}
			if (!bestGroup) {
				OverworldNodeDisplayGroup group = {};
				group.stableId = label.nodeId;
				group.screenX = label.screenX;
				group.screenY = label.screenY;
				group.representative = &label;
				group.members.push_back(&label);
				groups.push_back(std::move(group));
				continue;
			}

			const float previousCount = static_cast<float>(bestGroup->members.size());
			bestGroup->screenX = (bestGroup->screenX * previousCount + label.screenX) / (previousCount + 1.0f);
			bestGroup->screenY = (bestGroup->screenY * previousCount + label.screenY) / (previousCount + 1.0f);
			bestGroup->stableId = (std::min)(bestGroup->stableId, label.nodeId);
			bestGroup->members.push_back(&label);
			if (bestGroup->representative &&
				OverworldNodeClusterPriority(label) > OverworldNodeClusterPriority(*bestGroup->representative)) {
				bestGroup->representative = &label;
			}
		}
		return groups;
	}

	struct OverworldLabelBounds {
		float x = 0.0f;
		float y = 0.0f;
		float w = 0.0f;
		float h = 0.0f;
	};

	bool OverworldLabelBoundsOverlap(
		const OverworldLabelBounds& candidate,
		const std::vector<OverworldLabelBounds>& occupied,
		float margin) {
		for (const OverworldLabelBounds& bounds : occupied) {
			if (candidate.x < bounds.x + bounds.w + margin &&
				candidate.x + candidate.w + margin > bounds.x &&
				candidate.y < bounds.y + bounds.h + margin &&
				candidate.y + candidate.h + margin > bounds.y) {
				return true;
			}
		}
		return false;
	}

	struct OverworldMarkerPlacement {
		float x = 0.0f;
		float y = 0.0f;
		bool displaced = false;
	};

	OverworldMarkerPlacement PlaceOverworldMarker(
		float anchorX,
		float anchorY,
		float width,
		float height,
		float viewportWidth,
		float viewportHeight,
		std::vector<OverworldLabelBounds>& occupied) {
		const std::array<std::array<float, 2>, 13> slots = {{
			{{ 0.0f, 0.0f }},
			{{ -0.80f, -0.72f }}, {{ 0.80f, -0.72f }},
			{{ -1.38f, 0.0f }}, {{ 1.38f, 0.0f }},
			{{ -1.42f, -1.05f }}, {{ 1.42f, -1.05f }},
			{{ 0.0f, -1.48f }},
			{{ -2.05f, -0.25f }}, {{ 2.05f, -0.25f }},
			{{ -2.05f, -1.25f }}, {{ 2.05f, -1.25f }},
			{{ 0.0f, -2.25f }}
		}};
		const float baseX = anchorX - width * 0.5f;
		const float baseY = anchorY - height;
		for (size_t index = 0; index < slots.size(); ++index) {
			const float x = baseX + slots[index][0] * width;
			const float y = baseY + slots[index][1] * height;
			const OverworldLabelBounds bounds = { x, y, width, height };
			if (x < 4.0f || y < 4.0f || x + width > viewportWidth - 4.0f ||
				y + height > viewportHeight - 4.0f || OverworldLabelBoundsOverlap(bounds, occupied, 3.0f)) {
				continue;
			}
			occupied.push_back(bounds);
			return { x, y, index != 0 };
		}
		const OverworldLabelBounds fallback = { baseX, baseY, width, height };
		occupied.push_back(fallback);
		return { baseX, baseY, false };
	}

	void PushOverworldMarkerLeader(
		std::vector<GameUiRectCommand>& rects,
		float anchorX,
		float anchorY,
		const OverworldMarkerPlacement& marker,
		float markerWidth,
		float markerHeight,
		GameUiColor color) {
		if (!marker.displaced) return;
		const float markerX = marker.x + markerWidth * 0.5f;
		const float markerY = marker.y + markerHeight - 2.0f;
		const float minY = (std::min)(anchorY, markerY);
		PushRect(rects, anchorX, minY, 1.0f, std::fabs(anchorY - markerY) + 1.0f, color);
		PushRect(rects, (std::min)(anchorX, markerX), markerY,
			std::fabs(anchorX - markerX) + 1.0f, 1.0f, color);
	}

	void PushOverworldToolbarIcon(
		std::vector<GameUiRectCommand>& rects,
		int index,
		float centerX,
		float centerY,
		float size,
		GameUiColor color) {
		const float t = (std::max)(1.0f, size * 0.10f);
		if (index == 0) {
			PushRectOutline(rects, centerX - size * 0.46f, centerY - size * 0.34f,
				size * 0.92f, size * 0.72f, t, color);
			PushRect(rects, centerX - size * 0.18f, centerY - size * 0.48f, size * 0.36f, t, color);
		}
		else if (index == 1) {
			PushRect(rects, centerX - size * 0.34f, centerY - size * 0.34f,
				size * 0.22f, size * 0.22f, color);
			PushRect(rects, centerX + size * 0.12f, centerY - size * 0.28f,
				size * 0.22f, size * 0.22f, color);
			PushRectOutline(rects, centerX - size * 0.46f, centerY + size * 0.02f,
				size * 0.52f, size * 0.34f, t, color);
			PushRectOutline(rects, centerX - size * 0.02f, centerY + size * 0.08f,
				size * 0.48f, size * 0.30f, t, color);
		}
		else if (index == 2) {
			PushDiamondSymbol(rects, centerX, centerY, size * 0.82f, t, color, false);
			PushRect(rects, centerX - t * 0.5f, centerY - size * 0.25f, t, size * 0.50f, color);
		}
		else {
			PushDiamondSymbol(rects, centerX, centerY, size * 0.72f, t, color, false);
			PushRect(rects, centerX - t * 0.5f, centerY - size * 0.42f, t, size * 0.84f, color);
			PushRect(rects, centerX - size * 0.42f, centerY - t * 0.5f, size * 0.84f, t, color);
		}
	}

	std::string FormatLocalizedInteger(std::string pattern, int value) {
		const size_t placeholder = pattern.find("%d");
		if (placeholder != std::string::npos) pattern.replace(placeholder, 2, std::to_string(value));
		return pattern;
	}

	std::array<unsigned char, 7> GlyphRows(char raw) {
		const char c = (raw >= 'a' && raw <= 'z') ? static_cast<char>(raw - 'a' + 'A') : raw;
		switch (c) {
		case 'A': return { 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 };
		case 'B': return { 0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E };
		case 'C': return { 0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E };
		case 'D': return { 0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E };
		case 'E': return { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F };
		case 'F': return { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10 };
		case 'G': return { 0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0E };
		case 'H': return { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 };
		case 'I': return { 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E };
		case 'J': return { 0x07, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0C };
		case 'K': return { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11 };
		case 'L': return { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F };
		case 'M': return { 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11 };
		case 'N': return { 0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11 };
		case 'O': return { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E };
		case 'P': return { 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10 };
		case 'Q': return { 0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D };
		case 'R': return { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11 };
		case 'S': return { 0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E };
		case 'T': return { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 };
		case 'U': return { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E };
		case 'V': return { 0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04 };
		case 'W': return { 0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A };
		case 'X': return { 0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11 };
		case 'Y': return { 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04 };
		case 'Z': return { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F };
		case '0': return { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E };
		case '1': return { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E };
		case '2': return { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F };
		case '3': return { 0x1E, 0x01, 0x01, 0x0E, 0x01, 0x01, 0x1E };
		case '4': return { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 };
		case '5': return { 0x1F, 0x10, 0x10, 0x1E, 0x01, 0x01, 0x1E };
		case '6': return { 0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E };
		case '7': return { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 };
		case '8': return { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E };
		case '9': return { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C };
		case ':': return { 0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x00 };
		case '.': return { 0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C };
		case ',': return { 0x00, 0x00, 0x00, 0x00, 0x04, 0x04, 0x08 };
		case '-': return { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 };
		case '_': return { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F };
		case '+': return { 0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00 };
		case '/': return { 0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10 };
		case '[': return { 0x0E, 0x08, 0x08, 0x08, 0x08, 0x08, 0x0E };
		case ']': return { 0x0E, 0x02, 0x02, 0x02, 0x02, 0x02, 0x0E };
		case '(': return { 0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02 };
		case ')': return { 0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08 };
		case '>': return { 0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08 };
		case '<': return { 0x01, 0x02, 0x04, 0x08, 0x04, 0x02, 0x01 };
		case '!': return { 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04 };
		case '?': return { 0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04 };
		case '|': return { 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 };
		case ' ': return { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
		default: return { 0x1F, 0x11, 0x05, 0x02, 0x04, 0x00, 0x04 };
		}
	}

	struct Utf8Codepoint {
		uint32_t value = 0;
		size_t offset = 0;
		size_t length = 0;
	};

	std::vector<Utf8Codepoint> DecodeUtf8(const std::string& text) {
		std::vector<Utf8Codepoint> result;
		for (size_t i = 0; i < text.size();) {
			const unsigned char first = static_cast<unsigned char>(text[i]);
			size_t length = 1;
			uint32_t value = first;
			if ((first & 0xE0u) == 0xC0u && i + 1 < text.size()) {
				length = 2;
				value = static_cast<uint32_t>(first & 0x1Fu);
			}
			else if ((first & 0xF0u) == 0xE0u && i + 2 < text.size()) {
				length = 3;
				value = static_cast<uint32_t>(first & 0x0Fu);
			}
			else if ((first & 0xF8u) == 0xF0u && i + 3 < text.size()) {
				length = 4;
				value = static_cast<uint32_t>(first & 0x07u);
			}
			for (size_t byte = 1; byte < length; ++byte) {
				const unsigned char continuation = static_cast<unsigned char>(text[i + byte]);
				if ((continuation & 0xC0u) != 0x80u) {
					length = 1;
					value = '?';
					break;
				}
				value = (value << 6u) | static_cast<uint32_t>(continuation & 0x3Fu);
			}
			result.push_back({ value, i, length });
			i += length;
		}
		return result;
	}

	struct CjkGlyphRows {
		std::array<uint16_t, 16> rows = {};
	};

	constexpr float kAsciiGlyphWidth = 5.0f;
	constexpr float kAsciiGlyphHeight = 7.0f;
	constexpr float kAsciiGlyphAdvance = 6.0f;
	constexpr float kCjkGlyphCellSize = 16.0f;
	constexpr float kCjkGlyphPixelScale = 0.5f;
	constexpr float kCjkGlyphAdvance = 9.0f;

	const CjkGlyphRows& RasterizeCjkGlyph(uint32_t codepoint) {
		static std::unordered_map<uint32_t, CjkGlyphRows> cache;
		const auto found = cache.find(codepoint);
		if (found != cache.end()) return found->second;

		CjkGlyphRows glyph = {};
		HDC dc = CreateCompatibleDC(nullptr);
		BITMAPINFO bitmapInfo = {};
		bitmapInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
		constexpr int rasterSize = 24;
		constexpr int glyphSize = 14;
		bitmapInfo.bmiHeader.biWidth = rasterSize;
		bitmapInfo.bmiHeader.biHeight = -rasterSize;
		bitmapInfo.bmiHeader.biPlanes = 1;
		bitmapInfo.bmiHeader.biBitCount = 32;
		bitmapInfo.bmiHeader.biCompression = BI_RGB;
		void* pixels = nullptr;
		HBITMAP bitmap = CreateDIBSection(dc, &bitmapInfo, DIB_RGB_COLORS, &pixels, nullptr, 0);
		const bool japaneseKana =
			(codepoint >= 0x3040u && codepoint <= 0x30FFu) ||
			(codepoint >= 0x31F0u && codepoint <= 0x31FFu);
		HFONT font = CreateFontW(-19, 0, 0, 0, FW_MEDIUM, FALSE, FALSE, FALSE,
			DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, NONANTIALIASED_QUALITY,
			FF_DONTCARE, japaneseKana ? L"Yu Gothic UI" : L"Microsoft YaHei UI");
		if (dc && bitmap && font && pixels) {
			HGDIOBJ oldBitmap = SelectObject(dc, bitmap);
			HGDIOBJ oldFont = SelectObject(dc, font);
			RECT clearRect = { 0, 0, rasterSize, rasterSize };
			FillRect(dc, &clearRect, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
			SetBkMode(dc, TRANSPARENT);
			SetTextColor(dc, RGB(255, 255, 255));
			wchar_t utf16[2] = {};
			int utf16Length = 1;
			if (codepoint <= 0xFFFFu) {
				utf16[0] = static_cast<wchar_t>(codepoint);
			}
			else {
				const uint32_t surrogate = codepoint - 0x10000u;
				utf16[0] = static_cast<wchar_t>(0xD800u + (surrogate >> 10u));
				utf16[1] = static_cast<wchar_t>(0xDC00u + (surrogate & 0x3FFu));
				utf16Length = 2;
			}
			RECT glyphRect = { 0, 0, rasterSize, rasterSize };
			DrawTextW(dc, utf16, utf16Length, &glyphRect,
				DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
			GdiFlush();
			const uint32_t* bgra = static_cast<const uint32_t*>(pixels);
			int minX = rasterSize;
			int minY = rasterSize;
			int maxX = -1;
			int maxY = -1;
			for (int y = 0; y < rasterSize; ++y) {
				for (int x = 0; x < rasterSize; ++x) {
					if ((bgra[y * rasterSize + x] & 0x00FFFFFFu) == 0u) continue;
					minX = (std::min)(minX, x);
					minY = (std::min)(minY, y);
					maxX = (std::max)(maxX, x);
					maxY = (std::max)(maxY, y);
				}
			}
			if (maxX >= minX && maxY >= minY) {
				const int sourceWidth = maxX - minX + 1;
				const int sourceHeight = maxY - minY + 1;
				const float shrink = (std::min)(
					1.0f,
					(std::min)(static_cast<float>(glyphSize) / static_cast<float>(sourceWidth),
						static_cast<float>(glyphSize) / static_cast<float>(sourceHeight)));
				const int outputWidth = (std::max)(1, static_cast<int>(std::round(sourceWidth * shrink)));
				const int outputHeight = (std::max)(1, static_cast<int>(std::round(sourceHeight * shrink)));
				const int outputX = (16 - outputWidth) / 2;
				const int outputY = (16 - outputHeight) / 2;
				for (int y = 0; y < outputHeight; ++y) {
					const int sourceY0 = minY + y * sourceHeight / outputHeight;
					const int sourceY1 = minY + (y + 1) * sourceHeight / outputHeight;
					uint16_t& row = glyph.rows[static_cast<size_t>(outputY + y)];
					for (int x = 0; x < outputWidth; ++x) {
						const int sourceX0 = minX + x * sourceWidth / outputWidth;
						const int sourceX1 = minX + (x + 1) * sourceWidth / outputWidth;
						bool occupied = false;
						for (int sourceY = sourceY0; sourceY < (std::max)(sourceY0 + 1, sourceY1) && !occupied; ++sourceY) {
							for (int sourceX = sourceX0; sourceX < (std::max)(sourceX0 + 1, sourceX1); ++sourceX) {
								if ((bgra[sourceY * rasterSize + sourceX] & 0x00FFFFFFu) != 0u) {
									occupied = true;
									break;
								}
							}
						}
						if (occupied) {
							row |= static_cast<uint16_t>(1u << (15 - (outputX + x)));
						}
					}
				}
			}
			SelectObject(dc, oldFont);
			SelectObject(dc, oldBitmap);
		}
		if (font) DeleteObject(font);
		if (bitmap) DeleteObject(bitmap);
		if (dc) DeleteDC(dc);
		return cache.emplace(codepoint, glyph).first->second;
	}

	float CodepointAdvance(uint32_t codepoint, float scale) {
		return (codepoint < 0x80u ? kAsciiGlyphAdvance : kCjkGlyphAdvance) * scale;
	}

	float CodepointHeight(uint32_t codepoint, float scale) {
		(void)codepoint;
		return 8.0f * scale;
	}

	bool ContainsCjkText(const std::string& text) {
		for (const Utf8Codepoint& codepoint : DecodeUtf8(text)) {
			const uint32_t value = codepoint.value;
			if ((value >= 0x2E80u && value <= 0x9FFFu) ||
				(value >= 0xF900u && value <= 0xFAFFu) ||
				(value >= 0x3040u && value <= 0x30FFu) ||
				(value >= 0xAC00u && value <= 0xD7AFu)) {
				return true;
			}
		}
		return false;
	}

	float ResolveReadableTextScale(const std::string& text, float requestedScale) {
		if (!ContainsCjkText(text)) return requestedScale;
		return (std::max)(requestedScale, kGameUiCjkMinimumReadableHeight / 8.0f);
	}

	float RawTextWidth(const std::string& text, float scale) {
		float width = 0.0f;
		for (const Utf8Codepoint& codepoint : DecodeUtf8(text)) {
			width += CodepointAdvance(codepoint.value, scale);
		}
		return width;
	}

	float TextWidth(const std::string& text, float scale) {
		return RawTextWidth(text, ResolveReadableTextScale(text, scale));
	}

	float TextHeight(const std::string& text, float scale) {
		scale = ResolveReadableTextScale(text, scale);
		float height = 0.0f;
		for (const Utf8Codepoint& codepoint : DecodeUtf8(text)) {
			height = (std::max)(height, CodepointHeight(codepoint.value, scale));
		}
		return height;
	}

	float ScaleTextToBox(
		const std::string& text,
		float maxWidth,
		float maxHeight,
		float preferredScale) {
		preferredScale = ResolveReadableTextScale(text, preferredScale);
		const float unitWidth = RawTextWidth(text, 1.0f);
		const float unitHeight = 8.0f;
		if (unitWidth <= 0.001f || unitHeight <= 0.001f) {
			return preferredScale;
		}
		return ResolveReadableTextScale(text, (std::max)(0.0f, (std::min)(preferredScale,
			(std::min)(maxWidth / unitWidth, maxHeight / unitHeight))));
	}

	std::string FitTextToWidth(const std::string& text, float maxWidth, float scale) {
		scale = ResolveReadableTextScale(text, scale);
		// ScaleTextToBox can land a fraction of a pixel above the algebraic width
		// after floating-point rounding. Do not turn a mathematically fitted label
		// into an ellipsis because of sub-pixel noise.
		if (TextWidth(text, scale) <= maxWidth + 0.5f) {
			return text;
		}
		if (maxWidth <= 6.0f * scale) {
			return "";
		}
		const std::vector<Utf8Codepoint> codepoints = DecodeUtf8(text);
		const float ellipsisWidth = TextWidth("...", scale);
		float width = 0.0f;
		size_t byteEnd = 0;
		for (const Utf8Codepoint& codepoint : codepoints) {
			const float advance = CodepointAdvance(codepoint.value, scale);
			if (width + advance + ellipsisWidth > maxWidth) break;
			width += advance;
			byteEnd = codepoint.offset + codepoint.length;
		}
		return byteEnd == 0 ? std::string{} : text.substr(0, byteEnd) + "...";
	}

	std::vector<std::string> WrapTextToWidth(
		const std::string& text,
		float maxWidth,
		float scale,
		size_t maxLines) {
		std::vector<std::string> lines;
		if (text.empty() || maxLines == 0) return lines;
		scale = ResolveReadableTextScale(text, scale);
		const std::vector<Utf8Codepoint> codepoints = DecodeUtf8(text);
		size_t index = 0;
		while (index < codepoints.size() && lines.size() < maxLines) {
			while (index < codepoints.size() && codepoints[index].value == ' ') ++index;
			if (index >= codepoints.size()) break;
			const size_t startIndex = index;
			const size_t byteStart = codepoints[startIndex].offset;
			if (lines.size() + 1u == maxLines) {
				lines.push_back(FitTextToWidth(text.substr(byteStart), maxWidth, scale));
				break;
			}
			float width = 0.0f;
			size_t lastSpaceIndex = std::string::npos;
			for (; index < codepoints.size(); ++index) {
				const Utf8Codepoint& codepoint = codepoints[index];
				const float advance = CodepointAdvance(codepoint.value, scale);
				if (width + advance > maxWidth && index > startIndex) break;
				width += advance;
				if (codepoint.value == ' ') lastSpaceIndex = index;
			}
			size_t endIndex = index;
			if (index < codepoints.size() && lastSpaceIndex != std::string::npos && lastSpaceIndex > startIndex) {
				endIndex = lastSpaceIndex;
				index = lastSpaceIndex + 1u;
			}
			const size_t byteEnd = endIndex < codepoints.size()
				? codepoints[endIndex].offset
				: text.size();
			if (byteEnd > byteStart) lines.push_back(text.substr(byteStart, byteEnd - byteStart));
			if (endIndex == startIndex && index == startIndex) ++index;
		}
		return lines;
	}

	void PushText(
		std::vector<GameUiRectCommand>& rects,
		float x,
		float y,
		const std::string& text,
		float scale,
		GameUiColor color) {
		scale = ResolveReadableTextScale(text, scale);
		float cursorX = x;
		const float glyphHeight = 8.0f * scale;
		for (const Utf8Codepoint& codepoint : DecodeUtf8(text)) {
			const float advance = CodepointAdvance(codepoint.value, scale);
			if (codepoint.value != static_cast<uint32_t>(' ')) {
				const GameUiFontGlyph& glyph = GetGameUiFontAtlas().EnsureGlyph(codepoint.value, advance, glyphHeight);
				PushFontGlyph(rects, cursorX, y, advance, glyphHeight, glyph, color);
			}
			cursorX += advance;
		}
	}

	void PushTextCentered(
		std::vector<GameUiRectCommand>& rects,
		float x,
		float y,
		float w,
		const std::string& text,
		float scale,
		GameUiColor color) {
		scale = ResolveReadableTextScale(text, scale);
		PushText(rects, x + (w - TextWidth(text, scale)) * 0.5f, y, text, scale, color);
	}

	void PushTextCenteredInBox(
		std::vector<GameUiRectCommand>& rects,
		float x,
		float y,
		float w,
		float h,
		const std::string& text,
		float scale,
		GameUiColor color) {
		const float fittedScale = ScaleTextToBox(text, w, h, scale);
		const std::string displayText = FitTextToWidth(text, w, fittedScale);
		PushTextCentered(rects, x,
			y + (std::max)(0.0f, (h - TextHeight(displayText, fittedScale)) * 0.5f),
			w, displayText, fittedScale, color);
	}

	float ScaleTextToWidth(const std::string& text, float maxWidth, float preferredScale, float minimumScale) {
		preferredScale = ResolveReadableTextScale(text, preferredScale);
		minimumScale = ResolveReadableTextScale(text, minimumScale);
		const float width = TextWidth(text, preferredScale);
		if (width <= maxWidth || width <= 0.001f) {
			return preferredScale;
		}
		return ResolveReadableTextScale(text,
			(std::max)(minimumScale, preferredScale * maxWidth / width));
	}

	float Clamp01(float value) {
		if (!std::isfinite(value)) {
			return 0.0f;
		}
		return (std::max)(0.0f, (std::min)(1.0f, value));
	}

	void PushFollowupDisk(std::vector<GameUiRectCommand>& rects,
		float cx, float cy, float radius, GameUiColor rim, GameUiColor face) {
		// This HUD layer uses one batched quad stream, so draw the rim as spans,
		// leaving the transparent model portrait and existing UI shader unchanged.
		const float row = 1.0f / gGameUiPhysicalCanvasScale;
		const float first = std::ceil((cy - radius) / row) * row;
		const float inner = radius - 2.4f;
		for (float y = first; y < cy + radius; y += row) {
			const float dy = y + row * 0.5f - cy;
			if (std::fabs(dy) >= radius) continue;
			const float outerHalf = std::sqrt(radius * radius - dy * dy);
			const float innerHalf = std::fabs(dy) < inner ? std::sqrt(inner * inner - dy * dy) : 0.0f;
			if (innerHalf > 0.0f) {
				PushBareUiRect(rects, cx - outerHalf, y, outerHalf - innerHalf, row, rim);
				PushBareUiRect(rects, cx - innerHalf, y, innerHalf * 2.0f, row, face);
				PushBareUiRect(rects, cx + innerHalf, y, outerHalf - innerHalf, row, rim);
			}
			else {
				PushBareUiRect(rects, cx - outerHalf, y, outerHalf * 2.0f, row, rim);
			}
		}
	}

	void PushFollowupPennant(std::vector<GameUiRectCommand>& rects,
		float x, float y, float w, float h, float cut, GameUiColor color) {
		PushBareUiRect(rects, x, y + cut, w, h - 2.0f * cut, color);
		constexpr int bands = 5;
		for (int i = 0; i < bands; ++i) {
			const float stripe = cut / bands;
			const float inset = (bands - i - 0.5f) * stripe;
			PushBareUiRect(rects, x, y + i * stripe, w - inset, stripe, color);
			PushBareUiRect(rects, x, y + h - (i + 1) * stripe, w - inset, stripe, color);
		}
	}

	void PushFollowupStroke(std::vector<GameUiRectCommand>& rects,
		float x1, float y1, float x2, float y2, float width, GameUiColor color) {
		const float dx = x2 - x1, dy = y2 - y1;
		const int steps = (std::max)(1, static_cast<int>(std::ceil((std::max)(std::fabs(dx), std::fabs(dy)))));
		for (int step = 0; step <= steps; ++step) {
			const float t = static_cast<float>(step) / steps;
			PushBareUiRect(rects, x1 + dx * t - width * 0.5f, y1 + dy * t - width * 0.5f, width, width, color);
		}
	}

	void PushHeartfireHud(std::vector<GameUiRectCommand>& rects, const GameUiHeartfire& seal,
		GameUiLanguage language, float vw, float vh) {
		if (!seal.visible) return;
		const float u = (std::clamp)(ResolutionUiScale(vh), .62f, 1.5f);
		const GameUiColor ink{ .17f,.035f,.087f,.9f }, pearl{ 1.f,.94f,.81f,1.f };
		const GameUiColor rim = seal.amplified ? GameUiColor{1.f,.76f,.17f,1.f} : GameUiColor{1.f,.23f,.35f,1.f};
		const auto tr = [&](const char* zh, const char* en, const char* ja) {
			return language==GameUiLanguage::English ? en : language==GameUiLanguage::Japanese ? ja : zh;
		};
		std::string label = seal.amplified ? tr("妮娅增幅","Nia boost","ニア増幅") : tr("心焰印","Heartfire","心火印");
		if (seal.armed && seal.hastened) label = tr("抢爆","Ignite","即発");
		if (!seal.armed) {
			if (seal.hits) {
				if (seal.hastened) label = tr("抢爆","Ignite","即発");
				label += "  ×" + std::to_string(seal.hits);
			} else label = tr("未命中","Miss","空振り");
		}
		const float textScale = ScaleTextToBox(label, vw*.19f, 21*u, 2.f*u);
		const char* help = tr("击中圈内敌人可抢爆","Hit in ring to ignite","円内の敵を攻撃で即発");
		const float helpScale = ScaleTextToBox(help, vw*.22f, 18*u, 1.65f*u);
		const float w = (std::max)(TextWidth(label,textScale), TextWidth(help,helpScale)) + 49*u;
		const float x = vw - w - 45*u, y = vh*.22f;
		PushFollowupPennant(rects,x,y-17*u,w,34*u,6*u,ink);
		PushFollowupDisk(rects,x,y,22*u,rim,ink);
		constexpr uint16_t mask[] = {0x66,0xff,0xff,0xff,0x7e,0x3c,0x18};
		for (int i=0;i<7;++i) for (int j=0;j<8;++j) if (mask[i]&(1<<j))
			PushBareUiRect(rects,x+(j-4)*2.9f*u,y+(i-3.5f)*2.9f*u,3*u,3*u,
				i==1 && j==1 ? pearl : rim);
		PushText(rects,x+29*u,y-TextHeight(label,textScale)*.5f,label,textScale,pearl);
		if (seal.armed) {
			PushBareUiRect(rects,x+23*u,y+14*u,(w-30*u)*Clamp01(seal.timeLeft),3*u,rim);
			PushFollowupPennant(rects,x+23*u,y+18*u,w-23*u,25*u,5*u,ink);
			PushText(rects,x+29*u,y+30*u-TextHeight(help,helpScale)*.5f,help,helpScale,pearl);
		}
	}

	void PushNiaFollowupHud(std::vector<GameUiRectCommand>& rects, const GameUiCombatFeedback& combat,
		GameUiLanguage language, float viewportW, float viewportH, float clearBelowY) {
		using Stage = GameUiCompanionFollowupStage;
		const Stage stage = combat.companionFollowupStage;
		if (stage == Stage::None) return;
		const bool joint = combat.companionFollowupCombo;
		const auto tr = [&](const char* zh, const char* en, const char* ja) -> const char* {
			return language == GameUiLanguage::English ? en : language == GameUiLanguage::Japanese ? ja : zh;
		};
		const char* label = "";
		GameUiColor accent = {};
		const float remaining = Clamp01(combat.companionFollowupTimeFraction);
		switch (stage) {
		case Stage::Ready:
			label = joint ? tr("双人合击", "PAIR STRIKE", "連携技") : tr("追击", "FOLLOW-UP", "追撃");
			accent = remaining > 0.28f ? GameUiColor{ 1.00f, 0.82f, 0.44f, 1.0f }
				: GameUiColor{ 1.00f, 0.64f, 0.40f, 1.0f };
			break;
		case Stage::Blocked:
			label = tr("暂不可呼叫", "CAN'T CALL", "呼び出せない");
			accent = { 0.72f, 0.69f, 0.65f, 1.0f };
			break;
		case Stage::Committed:
			label = joint ? tr("一起上！", "TOGETHER!", "一緒に！") : tr("已接令", "ON IT", "了解");
			accent = { 0.98f, 0.82f, 0.58f, 1.0f };
			break;
		case Stage::Drawing:
			label = tr("拉弓中", "DRAWING", "弓を引く");
			accent = { 0.72f, 0.92f, 0.84f, 1.0f };
			break;
		case Stage::Released:
			label = tr("已发箭", "ARROW AWAY", "放った矢");
			accent = { 0.62f, 0.88f, 0.97f, 1.0f };
			break;
		case Stage::Hit:
			label = joint ? tr("合击命中", "PAIR STRIKE HIT", "連携命中") : tr("追击命中", "FOLLOW-UP HIT", "追撃命中");
			accent = { 0.60f, 0.94f, 0.69f, 1.0f };
			break;
		case Stage::Missed:
			label = joint ? tr("合击没接上", "PAIR STRIKE MISSED", "連携失敗") : tr("箭未命中", "ARROW MISSED", "矢が外れた");
			accent = { 0.99f, 0.66f, 0.58f, 1.0f };
			break;
		case Stage::Lost:
			label = joint ? tr("合击中止", "PAIR INTERRUPTED", "連携中止") : tr("追击中止", "CALL INTERRUPTED", "追撃中止");
			accent = { 0.99f, 0.66f, 0.58f, 1.0f };
			break;
		case Stage::Shielded:
		case Stage::Obstructed:
		case Stage::LaneObstructed:
		case Stage::OtherTarget:
		case Stage::OutOfSync:
			label = stage == Stage::Shielded ? tr("箭被盾挡下", "ARROW BLOCKED", "盾に防がれた") :
				stage == Stage::Obstructed ? tr("箭撞到掩体", "ARROW HIT COVER", "遮蔽物に命中") :
				stage == Stage::LaneObstructed ? (joint ? tr("合击路线被挡", "PAIR PATH BLOCKED", "連携の進路が塞がれた") :
					tr("射线被挡", "SHOT LINE BLOCKED", "射線が塞がれた")) :
				stage == Stage::OtherTarget ? tr("箭射中别处", "WRONG TARGET", "別の敵に命中") :
				tr("合击没接上", "PAIR NOT IN SYNC", "連携が合わなかった");
			accent = { 0.99f, 0.66f, 0.58f, 1.0f };
			break;
		case Stage::None:
			return;
		}
		const std::string status(label);
		const std::string name(joint ? tr("你 × 妮娅", "YOU × NIA", "あなた × ニア") : tr("妮娅", "NIA", "ニア"));
		const bool showKey = stage == Stage::Ready && !combat.companionFollowupKey.empty();
		const bool showMeter = showKey || stage == Stage::Blocked || stage == Stage::Drawing;
		const float size = viewportW < 1000.0f || viewportH < 670.0f ? 0.84f : 1.0f;
		if (joint && combat.companionPairCinematicCaption && !showKey && stage != Stage::Blocked) {
			// The group camera reserves the top 18% for HUD. During the actual
			// choreography, use the gap left of the centered target card rather
			// than drawing a second portrait panel across either actor's feet.
			const float x=26.0f*size, y=(std::max)(30.0f*size,viewportH*.042f);
			const float right=(viewportW-(std::min)(viewportW*.32f,560.f))*.5f-18.f*size;
			const float pad=12.f*size, tick=8.f*size, gap=5.f*size;
			const float textX=x+pad*2.f+tick*2.f+gap;
			const float width=right-textX-pad;
			const float height=viewportH*.18f-y-pad*2.f;
			const std::string caption=name+"  ·  "+status;
			if (width>0.f && height>0.f) {
				const float capScale=ScaleTextToBox(caption,width,height,2.40f*size);
				const float textW=TextWidth(caption,capScale), textH=TextHeight(caption,capScale);
				if (textW<=width && textH<=height) {
					const float h=textH+pad*1.35f, w=textX-x+textW+pad;
					const GameUiColor ink{.055f,.043f,.036f,.86f}, dim{.45f,.39f,.33f,.92f};
					PushBareUiRect(rects,x,y,w,h,ink);
					PushBareUiRect(rects,x,y,2.f*size,h,accent);
					const float tickY=y+(h-tick)*.5f;
					PushBareUiRect(rects,x+pad,tickY,tick,tick,combat.companionPairPlayerHit?accent:dim);
					PushBareUiRect(rects,x+pad+tick+gap,tickY,tick,tick,combat.companionPairAllyHit?accent:dim);
					PushText(rects,textX,y+(h-textH)*.5f,caption,capScale,{1.f,.96f,.87f,1.f});
					if (stage==Stage::Drawing)
						PushBareUiRect(rects,textX,y+h-2.f*size,textW*remaining,2.f*size,accent);
					return;
				}
			}
		}
		const float radius = 39.0f * size;
		const float x = (std::max)(26.0f, viewportW * 0.075f - 18.0f);
		const float bottom = (std::min)(viewportH * 0.82f, clearBelowY);
		const float cy = (std::max)(radius + 10.0f, bottom - radius);
		const float cx = x + radius;
		const float textX = cx + radius + 10.0f * size;
		const float smallTextScale = 1.95f * size;
		const float mainTextScale = 2.62f * size;
		const float textScale = showKey ? mainTextScale : 2.40f * size;
		const float textW = (std::max)(TextWidth(status, textScale), TextWidth(name, smallTextScale));
		const float chipX = textX + textW + 12.0f * size;
		const float maxChipW = (std::max)(46.0f * size, (std::min)(180.0f * size, viewportW - chipX - 20.0f * size));
		const float keyScale = showKey ? ScaleTextToBox(combat.companionFollowupKey,
			maxChipW - 16.0f * size, 26.0f * size, 3.40f * size) : 0.0f;
		const float chipW = showKey ? (std::max)(46.0f * size, TextWidth(combat.companionFollowupKey, keyScale) + 16.0f * size)
			: 28.0f * size;
		const float tail = chipX + chipW + 11.0f * size;
		const float bodyY = cy - 29.0f * size;
		const float bodyH = (showMeter ? 62.0f : 56.0f) * size;
		const GameUiColor ink = { 0.085f, 0.053f, 0.035f, 0.98f };
		const GameUiColor dark = { 0.025f, 0.018f, 0.014f, 0.96f };
		const GameUiColor ivory = { 1.00f, 0.96f, 0.87f, 1.0f };
		const GameUiColor nameColor = { 0.90f, 0.79f, 0.62f, 1.0f };
		// The in-world draw and flight own the performance, not a HUD insert.
		PushFollowupPennant(rects, cx, bodyY + 3.0f * size, tail - cx + 2.0f * size, bodyH, 10.0f * size, dark);
		PushFollowupPennant(rects, cx, bodyY, tail - cx, bodyH, 10.0f * size, ink);
		PushBareUiRect(rects, cx + 10.0f * size, bodyY, tail - cx - 22.0f * size, 1.5f * size,
			{ accent.r, accent.g, accent.b, showKey ? 0.72f : 0.46f });

		PushFollowupDisk(rects, cx, cy, radius + 2.0f * size, dark, dark);
		const float accepted = Clamp01(combat.companionFollowupAcknowledge);
		const GameUiColor ring = { accent.r + (1.0f - accent.r) * accepted,
			accent.g + (0.91f - accent.g) * accepted, accent.b + (0.57f - accent.b) * accepted, 1.0f };
		PushFollowupDisk(rects, cx, cy, radius - 0.8f * size, ring, { 0.15f, 0.13f, 0.11f, 1.0f });
		const float imageRadius = radius - 4.0f * size;
		IsekaiItemThumbnailUv portraitUv;
		if (showKey && GetIsekaiNiaFollowupPortraitUv(portraitUv)) {
			PushThumbnailAtlasTile(rects, portraitUv, cx - imageRadius, cy - imageRadius, 2.0f * imageRadius);
		}
		else {
			// A missing art file must not consume or conceal a live input window.
			// Keep the named cue and use a text seal distinguishable from a portrait.
			PushTextCenteredInBox(rects, cx - imageRadius, cy - imageRadius, 2.0f * imageRadius,
				2.0f * imageRadius, name, mainTextScale, ivory);
		}
		PushText(rects, textX, cy - (showMeter ? 24.0f : 21.0f) * size, name, smallTextScale, nameColor);
		PushText(rects, textX, cy - (showMeter ? 5.0f : 2.0f) * size, status, textScale, ivory);
		if (joint && !showMeter) {
			const GameUiColor inactive{.34f, .26f, .21f, .90f};
			PushBareUiRect(rects, textX, cy + 15.f * size, 15.f * size, 2.f * size,
				combat.companionPairPlayerHit ? accent : inactive);
			PushBareUiRect(rects, textX + 19.f * size, cy + 15.f * size, 15.f * size, 2.f * size,
				combat.companionPairAllyHit ? accent : inactive);
		}

		if (showKey) {
			const float capY = cy - 22.0f * size;
			const float capH = 38.0f * size;
			PushFollowupPennant(rects, chipX - 1.0f * size, capY + 3.0f * size, chipW + 2.0f * size, capH, 5.0f * size, dark);
			PushFollowupPennant(rects, chipX, capY, chipW, capH, 5.0f * size, accent);
			PushBareUiRect(rects, chipX + 2.0f * size, capY + capH - 5.0f * size, chipW - 6.0f * size,
				3.0f * size, { 0.42f, 0.26f, 0.14f, 1.0f });
			PushTextCenteredInBox(rects, chipX + 7.0f * size, capY - 1.0f * size, chipW - 14.0f * size,
				capH, combat.companionFollowupKey, keyScale, dark);
		}
		else {
			const float markX = chipX + chipW * 0.5f;
			const auto stroke = [&](float x1, float y1, float x2, float y2) {
				PushFollowupStroke(rects, markX + x1 * size, cy + y1 * size,
					markX + x2 * size, cy + y2 * size, 2.8f * size, accent);
			};
			if (stage == Stage::Hit) {
				stroke(-8.0f, 0.0f, -2.0f, 6.0f);
				stroke(-2.0f, 6.0f, 9.0f, -6.0f);
			}
			else if (stage == Stage::Missed || stage == Stage::Lost) {
				stroke(-6.0f, -6.0f, 6.0f, 6.0f);
				stroke(6.0f, -6.0f, -6.0f, 6.0f);
			}
			else if (stage == Stage::Blocked) {
				stroke(-7.0f, 0.0f, 7.0f, 0.0f);
			}
			else if (stage == Stage::Drawing) {
				stroke(-4.0f, -9.0f, 4.0f, 0.0f);
				stroke(4.0f, 0.0f, -4.0f, 9.0f);
				stroke(-4.0f, -9.0f, -7.0f, 0.0f);
				stroke(-7.0f, 0.0f, -4.0f, 9.0f);
			}
			else {
				if (stage == Stage::Released) stroke(-10.0f, 0.0f, 8.0f, 0.0f);
				stroke(-1.0f, -6.0f, 7.0f, 0.0f);
				stroke(7.0f, 0.0f, -1.0f, 6.0f);
			}
		}
		if (showMeter) {
			const float meterY = cy + 24.0f * size;
			const float meterW = tail - textX - 13.0f * size;
			const float fillW = meterW * remaining;
			PushBareUiRect(rects, textX, meterY, meterW, 4.0f * size, { 0.35f, 0.28f, 0.21f, 1.0f });
			PushBareUiRect(rects, textX, meterY, fillW, 4.0f * size, accent);
			if (fillW > 2.0f * size)
				PushBareUiRect(rects, textX + fillW - 2.0f * size, meterY - 2.0f * size, 2.0f * size, 8.0f * size, ivory);
		}
	}

	std::string UpperAscii(std::string value);

	void PushBar(
		std::vector<GameUiRectCommand>& rects,
		float x,
		float y,
		float w,
		float h,
		float value,
		float maxValue,
		GameUiColor fill,
		const std::string& label,
		float scale) {
		const float ratio = maxValue > 0.001f ? Clamp01(value / maxValue) : 0.0f;
		PushRect(rects, x, y, w, h, kBarBack);
		PushRect(rects, x + 2.0f, y + 2.0f, (w - 4.0f) * ratio, h - 4.0f, fill);
		if (!label.empty()) {
			const std::string fittedLabel = FitTextToWidth(UpperAscii(label), w - 16.0f, scale);
			PushText(rects, x + 8.0f,
				y + (std::max)(2.0f, (h - TextHeight(fittedLabel, scale)) * 0.5f),
				fittedLabel,
				scale,
				kText);
		}
	}

	void PushRpgIcon(
		std::vector<GameUiRectCommand>& rects,
		const std::string& kind,
		float x,
		float y,
		float size,
		GameUiColor accent,
		GameUiColor back = GameUiColor{ 0.04f, 0.055f, 0.07f, 0.96f }) {
		PushRect(rects, x, y, size, size, back);
		PushRectOutline(rects, x, y, size, size, 2.0f, accent);
		const float cx = x + size * 0.5f;
		const float cy = y + size * 0.5f;
		if (kind == "bow") {
			// Pixel bow: curved wooden limb, taut string, and a nocked arrow.
			for (int step = 0; step < 5; ++step) {
				const float inset = static_cast<float>(std::abs(step - 2)) * size * 0.055f;
				PushRect(rects, x + size * 0.24f + inset, y + size * (0.15f + 0.14f * step),
					size * 0.10f, size * 0.17f, accent);
			}
			PushRect(rects, x + size * 0.48f, y + size * 0.18f, size * 0.045f, size * 0.62f, kText);
			PushRect(rects, x + size * 0.39f, cy - size * 0.035f, size * 0.42f, size * 0.07f, accent);
			PushRect(rects, x + size * 0.75f, cy - size * 0.10f, size * 0.10f, size * 0.20f, accent);
		}
		else if (kind == "skull") {
			PushRect(rects, x + size*.20f, y + size*.20f, size*.60f, size*.44f, accent);
			PushRect(rects, x + size*.31f, y + size*.64f, size*.38f, size*.16f, accent);
			for (float side : {.31f, .56f}) PushRect(rects, x + size*side, y + size*.39f, size*.13f, size*.12f, back);
			PushRect(rects, cx - size*.045f, y + size*.57f, size*.09f, size*.09f, back);
		}
		else if (kind == "pouch") {
			PushRect(rects, x + size * 0.26f, y + size * 0.36f,
				size * 0.48f, size * 0.42f, accent);
			PushRect(rects, x + size * 0.34f, y + size * 0.25f,
				size * 0.32f, size * 0.14f, kText);
			PushRect(rects, x + size * 0.22f, y + size * 0.42f,
				size * 0.56f, size * 0.07f, back);
			PushRect(rects, cx - size * 0.055f, y + size * 0.50f,
				size * 0.11f, size * 0.12f, back);
		}
		else if (kind == "helmet") {
			PushRect(rects, x + size * 0.20f, y + size * 0.24f,
				size * 0.60f, size * 0.42f, accent);
			PushRect(rects, x + size * 0.29f, y + size * 0.16f,
				size * 0.42f, size * 0.14f, accent);
			PushRect(rects, x + size * 0.14f, y + size * 0.62f,
				size * 0.72f, size * 0.10f, accent);
			PushRect(rects, x + size * 0.45f, y + size * 0.42f,
				size * 0.10f, size * 0.30f, back);
		}
		else if (kind == "cross") {
			PushRect(rects, cx - size * 0.075f, y + size * 0.18f,
				size * 0.15f, size * 0.64f, accent);
			PushRect(rects, x + size * 0.25f, y + size * 0.36f,
				size * 0.50f, size * 0.15f, accent);
			PushRect(rects, cx - size * 0.055f, cy - size * 0.055f,
				size * 0.11f, size * 0.11f, kText);
		}
		else if (kind == "eye") {
			PushRect(rects, x + size * 0.20f, y + size * 0.38f,
				size * 0.60f, size * 0.24f, accent);
			PushRect(rects, x + size * 0.30f, y + size * 0.31f,
				size * 0.40f, size * 0.10f, accent);
			PushRect(rects, x + size * 0.30f, y + size * 0.59f,
				size * 0.40f, size * 0.10f, accent);
			PushRect(rects, cx - size * 0.09f, cy - size * 0.09f,
				size * 0.18f, size * 0.18f, back);
		}
		else if (kind == "heart") {
			PushRect(rects, x + size * 0.24f, y + size * 0.32f,
				size * 0.24f, size * 0.24f, accent);
			PushRect(rects, x + size * 0.52f, y + size * 0.32f,
				size * 0.24f, size * 0.24f, accent);
			PushRect(rects, x + size * 0.33f, y + size * 0.48f,
				size * 0.34f, size * 0.25f, accent);
		}
		else if (kind == "sword" || kind == "axe" || kind == "spear" || kind == "staff") {
			PushRect(rects, cx - size * 0.055f, y + size * 0.15f,
				size * 0.11f, size * 0.62f, accent);
			PushRect(rects, x + size * 0.24f, y + size * 0.66f,
				size * 0.52f, size * 0.10f, accent);
			PushRect(rects, cx - size * 0.08f, y + size * 0.76f,
				size * 0.16f, size * 0.12f, kText);
			if (kind == "axe") PushRect(rects, cx + size * 0.03f, y + size * 0.20f,
				size * 0.30f, size * 0.22f, accent);
			if (kind == "staff") PushRect(rects, cx - size * 0.15f, y + size * 0.10f,
				size * 0.30f, size * 0.22f, accent);
		}
		else if (kind == "shield") {
			PushRect(rects, x + size * 0.20f, y + size * 0.18f,
				size * 0.60f, size * 0.24f, accent);
			PushRect(rects, x + size * 0.26f, y + size * 0.40f,
				size * 0.48f, size * 0.22f, accent);
			PushRect(rects, x + size * 0.34f, y + size * 0.60f,
				size * 0.32f, size * 0.16f, accent);
			PushRect(rects, cx - size * 0.045f, y + size * 0.29f,
				size * 0.09f, size * 0.31f, kText);
			PushRect(rects, x + size * 0.34f, y + size * 0.40f,
				size * 0.32f, size * 0.08f, kText);
		}
		else if (kind == "flax_shirt" || kind == "quilted_vest" || kind == "hide_jerkin") {
			const bool shirt = kind == "flax_shirt";
			const bool hide = kind == "hide_jerkin";
			const auto cloth = shirt ? GameUiColor{.87f,.76f,.53f,1.f} : hide ?
				GameUiColor{.63f,.37f,.21f,1.f} : GameUiColor{.61f,.61f,.36f,1.f};
			const auto seam = shirt ? GameUiColor{.55f,.38f,.21f,1.f} : GameUiColor{.84f,.66f,.43f,1.f};
			const auto swatch = [&](float left,float top,float wide,float high,GameUiColor dye){
				PushRect(rects,x+left*size,y+top*size,wide*size,high*size,dye);
			};
			swatch(.29f,.26f,.42f,.50f,cloth);
			swatch(.29f,.19f,.15f,.15f,cloth);
			swatch(.56f,.19f,.15f,.15f,cloth);
			if (shirt) {
				swatch(.17f,.25f,.14f,.34f,cloth); swatch(.69f,.25f,.14f,.34f,cloth);
				swatch(.17f,.56f,.14f,.036f,seam); swatch(.69f,.56f,.14f,.036f,seam);
				swatch(.48f,.26f,.04f,.17f,seam);
			} else {
				swatch(.48f,.24f,.04f,.52f,back);
				for (int i=0;i<3;++i) swatch(.52f,.38f+.10f*i,.045f,.032f,seam);
				if (!hide) swatch(.34f,.53f,.11f,.115f,seam);
			}
			swatch(.29f,.715f,.42f,.033f,seam);
		}
		else if (kind == "armor") {
			PushRect(rects, x + size * 0.24f, y + size * 0.18f,
				size * 0.52f, size * 0.58f, accent);
			PushRect(rects, x + size * 0.34f, y + size * 0.28f,
				size * 0.32f, size * 0.38f, back);
		}
		else if (kind == "mortar") {
			// Supported stone bowl, central medicine and an attached stepped pestle.
			PushRect(rects, x + size * 0.20f, y + size * 0.50f,
				size * 0.60f, size * 0.14f, accent);
			PushRect(rects, x + size * 0.27f, y + size * 0.62f,
				size * 0.46f, size * 0.13f, accent);
			PushRect(rects, x + size * 0.32f, y + size * 0.43f,
				size * 0.36f, size * 0.09f, kText);
			PushRect(rects, x + size * 0.57f, y + size * 0.18f,
				size * 0.10f, size * 0.35f, kText);
			PushRect(rects, x + size * 0.49f, y + size * 0.38f,
				size * 0.16f, size * 0.10f, kText);
		}
		else if (kind == "cauldron") {
			PushRect(rects, x + size * 0.22f, y + size * 0.36f,
				size * 0.56f, size * 0.34f, accent);
			PushRect(rects, x + size * 0.16f, y + size * 0.30f,
				size * 0.68f, size * 0.10f, kText);
			PushRect(rects, x + size * 0.25f, y + size * 0.68f,
				size * 0.11f, size * 0.15f, accent);
			PushRect(rects, x + size * 0.64f, y + size * 0.68f,
				size * 0.11f, size * 0.15f, accent);
			PushRect(rects, x + size * 0.35f, y + size * 0.76f,
				size * 0.30f, size * 0.08f, GameUiColor{ 0.96f, 0.46f, 0.20f, 1.0f });
		}
		else if (kind == "bottle" || kind == "cork") {
			PushRect(rects, x + size * 0.29f, y + size * 0.36f,
				size * 0.42f, size * 0.43f, accent);
			PushRect(rects, x + size * 0.37f, y + size * 0.25f,
				size * 0.26f, size * 0.14f, accent);
			PushRect(rects, x + size * 0.40f, y + size * 0.17f,
				size * 0.20f, size * 0.10f, kText);
			PushRect(rects, x + size * 0.38f, y + size * 0.49f,
				size * 0.24f, size * 0.16f, kText);
			if (kind == "cork") PushRect(rects, x + size * 0.34f, y + size * 0.12f,
				size * 0.32f, size * 0.13f, GameUiColor{ 0.62f, 0.38f, 0.20f, 1.0f });
		}
		else if (kind == "ember") {
			PushRect(rects, x + size * 0.28f, y + size * 0.52f,
				size * 0.44f, size * 0.27f, GameUiColor{ 0.86f, 0.28f, 0.12f, 1.0f });
			PushRect(rects, x + size * 0.36f, y + size * 0.34f,
				size * 0.28f, size * 0.28f, accent);
			PushRect(rects, x + size * 0.45f, y + size * 0.19f,
				size * 0.12f, size * 0.25f, kText);
		}
		else if (kind == "steam") {
			for (int column = 0; column < 3; ++column) {
				const float sx = x + size * (0.27f + 0.20f * column);
				PushRect(rects, sx, y + size * 0.20f, size * 0.09f, size * 0.18f, accent);
				PushRect(rects, sx - size * 0.08f, y + size * 0.36f, size * 0.17f, size * 0.09f, accent);
				PushRect(rects, sx - size * 0.08f, y + size * 0.43f, size * 0.09f, size * 0.20f, accent);
			}
			PushRect(rects, x + size * 0.18f, y + size * 0.70f,
				size * 0.64f, size * 0.08f, kText);
		}
		else if (kind == "hammer") {
			PushRect(rects, cx - size * 0.055f, y + size * 0.34f,
				size * 0.11f, size * 0.50f, GameUiColor{ 0.58f, 0.36f, 0.18f, 1.0f });
			PushRect(rects, x + size * 0.20f, y + size * 0.20f,
				size * 0.60f, size * 0.20f, accent);
			PushRect(rects, x + size * 0.14f, y + size * 0.24f,
				size * 0.16f, size * 0.12f, kText);
		}
		else if (kind == "scale") {
			PushRect(rects, cx - size * 0.04f, y + size * 0.20f,
				size * 0.08f, size * 0.55f, accent);
			PushRect(rects, x + size * 0.16f, y + size * 0.30f,
				size * 0.68f, size * 0.08f, accent);
			PushRect(rects, x + size * 0.23f, y + size * 0.36f,
				size * 0.05f, size * 0.24f, kText);
			PushRect(rects, x + size * 0.72f, y + size * 0.36f,
				size * 0.05f, size * 0.24f, kText);
			PushRect(rects, x + size * 0.13f, y + size * 0.58f,
				size * 0.25f, size * 0.09f, accent);
			PushRect(rects, x + size * 0.62f, y + size * 0.58f,
				size * 0.25f, size * 0.09f, accent);
			PushRect(rects, x + size * 0.30f, y + size * 0.75f,
				size * 0.40f, size * 0.09f, accent);
		}
		else if (kind == "bell") {
			PushRect(rects, x + size * 0.31f, y + size * 0.30f,
				size * 0.38f, size * 0.38f, accent);
			PushRect(rects, x + size * 0.22f, y + size * 0.62f,
				size * 0.56f, size * 0.11f, accent);
			PushRect(rects, cx - size * 0.06f, y + size * 0.71f,
				size * 0.12f, size * 0.11f, kText);
			PushRect(rects, cx - size * 0.08f, y + size * 0.20f,
				size * 0.16f, size * 0.12f, kText);
		}
		else if (kind == "ore" || kind == "resonance") {
			// A connected crystal cluster, with visible echo bands for resonant seams.
			PushRect(rects, x + size * 0.26f, y + size * 0.47f,
				size * 0.48f, size * 0.31f, accent);
			PushRect(rects, x + size * 0.34f, y + size * 0.27f,
				size * 0.20f, size * 0.26f, accent);
			PushRect(rects, x + size * 0.53f, y + size * 0.36f,
				size * 0.15f, size * 0.21f, kText);
			if (kind == "resonance") {
				PushRect(rects, x + size * 0.14f, y + size * 0.28f,
					size * 0.07f, size * 0.42f, kText);
				PushRect(rects, x + size * 0.08f, y + size * 0.36f,
					size * 0.07f, size * 0.26f, accent);
				PushRect(rects, x + size * 0.79f, y + size * 0.28f,
					size * 0.07f, size * 0.42f, kText);
			}
		}
		else if (kind == "support") {
			// Joined timber frame: no detached decorative fragments.
			PushRect(rects, x + size * 0.22f, y + size * 0.18f,
				size * 0.13f, size * 0.64f, accent);
			PushRect(rects, x + size * 0.65f, y + size * 0.18f,
				size * 0.13f, size * 0.64f, accent);
			PushRect(rects, x + size * 0.18f, y + size * 0.20f,
				size * 0.64f, size * 0.13f, accent);
			PushRect(rects, x + size * 0.30f, y + size * 0.51f,
				size * 0.43f, size * 0.10f, kText);
		}
		else if (kind == "chisel") {
			PushRect(rects, x + size * 0.43f, y + size * 0.17f,
				size * 0.14f, size * 0.55f, accent);
			PushRect(rects, x + size * 0.35f, y + size * 0.68f,
				size * 0.30f, size * 0.14f, kText);
			PushRect(rects, x + size * 0.38f, y + size * 0.13f,
				size * 0.24f, size * 0.09f, kText);
		}
		else if (kind == "pack") {
			PushRect(rects, x + size * 0.25f, y + size * 0.28f,
				size * 0.50f, size * 0.50f, accent);
			PushRect(rects, x + size * 0.32f, y + size * 0.18f,
				size * 0.36f, size * 0.15f, kText);
			PushRect(rects, x + size * 0.20f, y + size * 0.38f,
				size * 0.08f, size * 0.34f, kText);
			PushRect(rects, x + size * 0.72f, y + size * 0.38f,
				size * 0.08f, size * 0.34f, kText);
		}
		else if (kind == "route") {
			PushRect(rects, x + size * 0.18f, y + size * 0.68f,
				size * 0.17f, size * 0.17f, accent);
			PushRect(rects, x + size * 0.40f, y + size * 0.48f,
				size * 0.17f, size * 0.17f, accent);
			PushRect(rects, x + size * 0.62f, y + size * 0.28f,
				size * 0.17f, size * 0.17f, accent);
			PushRect(rects, x + size * 0.68f, y + size * 0.16f,
				size * 0.07f, size * 0.16f, kText);
			PushRect(rects, x + size * 0.72f, y + size * 0.16f,
				size * 0.14f, size * 0.07f, kText);
		}
		else if (kind == "herb" || kind == "gel" || kind == "potion" || kind == "bandage") {
			PushRect(rects, x + size * 0.30f, y + size * 0.32f,
				size * 0.40f, size * 0.46f, accent);
			PushRect(rects, x + size * 0.39f, y + size * 0.20f,
				size * 0.22f, size * 0.16f, kText);
			if (kind == "herb") {
				PushRect(rects, cx - size * 0.035f, y + size * 0.12f,
					size * 0.07f, size * 0.32f, accent);
				PushRect(rects, x + size * 0.26f, y + size * 0.15f,
					size * 0.22f, size * 0.12f, accent);
			}
		}
		else if (kind == "map") {
			// Route diagram: three destinations connected by a readable travel path.
			PushRect(rects, x + size * 0.18f, y + size * 0.20f,
				size * 0.18f, size * 0.18f, accent);
			PushRect(rects, x + size * 0.64f, y + size * 0.25f,
				size * 0.18f, size * 0.18f, accent);
			PushRect(rects, x + size * 0.40f, y + size * 0.66f,
				size * 0.18f, size * 0.18f, accent);
			PushRect(rects, x + size * 0.31f, y + size * 0.30f,
				size * 0.38f, size * 0.07f, kText);
			PushRect(rects, x + size * 0.48f, y + size * 0.34f,
				size * 0.07f, size * 0.39f, kText);
		}
		else if (kind == "scroll" || kind == "book") {
			PushRect(rects, x + size * 0.20f, y + size * 0.18f,
				size * 0.60f, size * 0.64f, accent);
			for (int line = 0; line < 3; ++line) PushRect(rects,
				x + size * 0.30f, y + size * (0.31f + 0.14f * line),
				size * 0.40f, size * 0.045f, back);
		}
		else if (kind == "quill") {
			// Writing quill: broad feather, split vane, and ink-dark nib.
			PushRect(rects, x + size * 0.32f, y + size * 0.16f,
				size * 0.30f, size * 0.48f, accent);
			PushRect(rects, x + size * 0.24f, y + size * 0.25f,
				size * 0.18f, size * 0.10f, accent);
			PushRect(rects, x + size * 0.52f, y + size * 0.34f,
				size * 0.18f, size * 0.10f, accent);
			PushRect(rects, x + size * 0.47f, y + size * 0.50f,
				size * 0.08f, size * 0.30f, kText);
		}
		else if (kind == "gear") {
			PushRect(rects, x + size * 0.25f, y + size * 0.25f,
				size * 0.50f, size * 0.50f, accent);
			PushRect(rects, x + size * 0.40f, y + size * 0.14f,
				size * 0.20f, size * 0.72f, accent);
			PushRect(rects, x + size * 0.14f, y + size * 0.40f,
				size * 0.72f, size * 0.20f, accent);
			PushRect(rects, x + size * 0.41f, y + size * 0.41f,
				size * 0.18f, size * 0.18f, back);
		}
		else if (kind == "spell") {
			// Ley Spark: a readable central burst surrounded by the three practical sigils.
			PushRect(rects, cx - size * 0.055f, y + size * 0.24f,
				size * 0.11f, size * 0.52f, kText);
			PushRect(rects, x + size * 0.24f, cy - size * 0.055f,
				size * 0.52f, size * 0.11f, kText);
			PushRect(rects, cx - size * 0.13f, cy - size * 0.13f,
				size * 0.26f, size * 0.26f, accent);
			PushRect(rects, x + size * 0.13f, y + size * 0.16f,
				size * 0.14f, size * 0.14f, GameUiColor{ 0.28f, 0.86f, 0.92f, 1.0f });
			PushRect(rects, x + size * 0.72f, y + size * 0.19f,
				size * 0.14f, size * 0.14f, GameUiColor{ 0.78f, 0.40f, 0.92f, 1.0f });
			PushRect(rects, cx - size * 0.07f, y + size * 0.76f,
				size * 0.14f, size * 0.14f, GameUiColor{ 0.96f, 0.66f, 0.24f, 1.0f });
		}
		else if (kind == "material") {
			// Monster/crafting material: a hide swatch crossed by three visible claws.
			PushRect(rects, x + size * 0.22f, y + size * 0.25f,
				size * 0.48f, size * 0.52f, accent);
			for (int claw = 0; claw < 3; ++claw) {
				PushRect(rects, x + size * (0.42f + claw * 0.11f),
					y + size * (0.16f + claw * 0.055f), size * 0.07f, size * 0.45f, kText);
			}
		}
		else if (kind == "tool") {
			// Hammer reads as a usable craft tool rather than an abstract square.
			PushRect(rects, x + size * 0.24f, y + size * 0.20f,
				size * 0.52f, size * 0.20f, accent);
			PushRect(rects, x + size * 0.45f, y + size * 0.34f,
				size * 0.10f, size * 0.48f, kText);
		}
		else if (kind == "glove") {
			PushRect(rects, x + size * 0.30f, y + size * 0.39f,
				size * 0.44f, size * 0.39f, accent);
			for (int finger = 0; finger < 4; ++finger) {
				PushRect(rects, x + size * (0.29f + finger * 0.12f),
					y + size * (0.18f + (finger == 0 ? 0.09f : 0.0f)),
					size * 0.09f, size * 0.30f, accent);
			}
			PushRect(rects, x + size * 0.20f, y + size * 0.48f,
				size * 0.17f, size * 0.20f, accent);
		}
		else if (kind == "cloth") {
			PushRect(rects, x + size * 0.19f, y + size * 0.24f,
				size * 0.62f, size * 0.52f, accent);
			PushRect(rects, x + size * 0.27f, y + size * 0.34f,
				size * 0.46f, size * 0.06f, back);
			PushRect(rects, x + size * 0.27f, y + size * 0.52f,
				size * 0.46f, size * 0.06f, back);
		}
		else if (kind == "relic") {
			PushRect(rects, x + size * 0.40f, y + size * 0.14f,
				size * 0.20f, size * 0.12f, accent);
			PushRect(rects, x + size * 0.30f, y + size * 0.24f,
				size * 0.40f, size * 0.18f, accent);
			PushRect(rects, x + size * 0.23f, y + size * 0.40f,
				size * 0.54f, size * 0.22f, accent);
			PushRect(rects, x + size * 0.34f, y + size * 0.60f,
				size * 0.32f, size * 0.16f, accent);
			PushRect(rects, x + size * 0.42f, y + size * 0.34f,
				size * 0.16f, size * 0.24f, kText);
		}
		else if (kind == "token") {
			// Bounty proof coin with a stamped cross: visually different from materials.
			PushRect(rects, x + size * 0.28f, y + size * 0.18f,
				size * 0.44f, size * 0.64f, accent);
			PushRect(rects, x + size * 0.18f, y + size * 0.30f,
				size * 0.64f, size * 0.40f, accent);
			PushRect(rects, cx - size * 0.045f, y + size * 0.30f,
				size * 0.09f, size * 0.40f, back);
			PushRect(rects, x + size * 0.30f, cy - size * 0.045f,
				size * 0.40f, size * 0.09f, back);
		}
		else if (kind == "compass") {
			PushRect(rects, x + size * 0.22f, y + size * 0.22f,
				size * 0.56f, size * 0.56f, accent);
			PushRect(rects, x + size * 0.42f, y + size * 0.14f,
				size * 0.16f, size * 0.72f, kText);
			PushRect(rects, x + size * 0.14f, y + size * 0.42f,
				size * 0.72f, size * 0.16f, kText);
			PushRect(rects, x + size * 0.43f, y + size * 0.43f,
				size * 0.14f, size * 0.14f, back);
		}
		else {
			PushRect(rects, x + size * 0.22f, y + size * 0.24f,
				size * 0.56f, size * 0.52f, accent);
			PushRect(rects, x + size * 0.34f, y + size * 0.36f,
				size * 0.32f, size * 0.28f, back);
		}
	}

	GameUiColor RpgSemanticAccent(const std::string& kind, bool enabled = true) {
		if (!enabled) return kMutedText;
		if (kind == "herb" || kind == "gel" || kind == "heart") {
			return GameUiColor{ 0.34f, 0.86f, 0.48f, 1.0f };
		}
		if (kind == "sword" || kind == "axe" || kind == "spear") {
			return GameUiColor{ 0.96f, 0.42f, 0.28f, 1.0f };
		}
		if (kind == "bow" || kind == "map" || kind == "compass") {
			return GameUiColor{ 0.42f, 0.84f, 0.58f, 1.0f };
		}
		if (kind == "scroll" || kind == "book" || kind == "quill") {
			return GameUiColor{ 0.94f, 0.72f, 0.30f, 1.0f };
		}
		if (kind == "staff" || kind == "relic" || kind == "material") {
			return GameUiColor{ 0.72f, 0.54f, 0.96f, 1.0f };
		}
		if (kind == "cross" || kind == "potion" || kind == "bandage" || kind == "ward") {
			return GameUiColor{ 0.98f, 0.78f, 0.34f, 1.0f };
		}
		if (kind == "pouch" || kind == "token" || kind == "quill") {
			return GameUiColor{ 0.96f, 0.68f, 0.24f, 1.0f };
		}
		if (kind == "gear" || kind == "tool") {
			return GameUiColor{ 0.34f, 0.82f, 0.92f, 1.0f };
		}
		if (kind == "glove" || kind == "cloth" || kind == "armor") {
			return GameUiColor{ 0.54f, 0.68f, 0.96f, 1.0f };
		}
		return GameUiColor{ 0.40f, 0.76f, 0.96f, 1.0f };
	}

	constexpr std::array<const char*, 5> kInventoryFilterLabels = {{
		"ALL", "EQUIPMENT", "SUPPLIES", "MATERIALS", "TOOLS"
	}};
	constexpr std::array<const char*, 3> kInventorySortLabels = {{
		"TYPE", "VALUE", "WEIGHT"
	}};
	constexpr std::array<const char*, 4> kInventorySlotIcons = {{"flax_shirt", "quilted_vest", "sword", "shield"}};
	constexpr std::array<const char*, 4> kInventorySlotDisplay = {{"Inner Layer", "OUTER ARMOUR", "Main Hand", "Off Hand"}};
	constexpr float kInventoryCardH = 86.f;
	constexpr float kInventoryCardGap = 8.f;
	constexpr float kInventoryGridOffset = 94.f;
	constexpr float kInventoryPagerWidth = 118.f;
	struct InventorySlotRect { float x, y, w, h; };
	InventorySlotRect InventorySlotBox(int index, float x, float w, float y) {
		const float boxW = (std::min)(96.f, w*.30f);
		return {index < 2 ? x+12.f : x+w-boxW-12.f, y+60.f+static_cast<float>(index%2)*100.f,boxW,91.f};
	}
	int InventoryPageCapacity(float headerBottom, float footerTop) {
		return 2 * (std::max)(1, static_cast<int>((footerTop-headerBottom-kInventoryGridOffset-128.f)
			/ (kInventoryCardH+kInventoryCardGap)));
	}

	bool InventoryItemMatchesFilter(const IsekaiSandboxInventoryFeedback::Item& item, int filterIndex) {
		switch (filterIndex) {
		case 1: return item.canEquip;
		case 2: return item.category == "Consumable" || item.category == "Medicine" ||
			item.category == "Ingredient";
		case 3: return item.category == "Material";
		case 4: return item.category == "Tool" || item.category == "Lore" ||
			item.category == "Tactics" || item.category == "Camp" || item.category == "Focus";
		default: return true;
		}
	}

	std::vector<size_t> BuildVisibleInventoryItemIndices(
		const IsekaiSandboxInventoryFeedback& inventory,
		int filterIndex,
		int sortIndex,
		int slotFilter) {
		std::vector<size_t> indices;
		indices.reserve(inventory.items.size());
		for (size_t index = 0; index < inventory.items.size(); ++index) {
			const auto& item = inventory.items[index];
			if (slotFilter >= 0 ? static_cast<int>(isekai::equipment::ParseSlot(item.equipSlot)) == slotFilter
				: InventoryItemMatchesFilter(item, filterIndex)) indices.push_back(index);
		}
		std::stable_sort(indices.begin(), indices.end(), [&](size_t left, size_t right) {
			const auto& a = inventory.items[left];
			const auto& b = inventory.items[right];
			if (sortIndex == 1 && a.value != b.value) return a.value > b.value;
			if (sortIndex == 2 && std::abs(a.weightKg - b.weightKg) > 0.0001f) return a.weightKg < b.weightKg;
			if (sortIndex == 0 && a.category != b.category) return a.category < b.category;
			return a.name < b.name;
		});
		return indices;
	}

	const char* RpgGuildRoleIcon(const std::string& roleName) {
		if (roleName.find("Ranger") != std::string::npos) return "bow";
		if (roleName.find("Arcanist") != std::string::npos) return "staff";
		if (roleName.find("Priest") != std::string::npos) return "cross";
		return "sword";
	}

	const char* RpgGuildTraitIcon(const std::string& traitName) {
		if (traitName.find("Keen-Eyed") != std::string::npos) return "eye";
		if (traitName.find("Kindhearted") != std::string::npos) return "heart";
		if (traitName.find("Mana-Touched") != std::string::npos) return "relic";
		if (traitName.find("Fortune-Seeker") != std::string::npos) return "pouch";
		return "shield";
	}

	struct QuestHudPresentation {
		GameUiTextId category = GameUiTextId::QuestCategoryContract;
		GameUiTextId status = GameUiTextId::QuestStatusActive;
		const char* symbol = "!";
		GameUiColor accent = kPanelEdge;
		float progress = -1.0f;
	};

	QuestHudPresentation BuildQuestHudPresentation(const IsekaiSandboxQuestHudFeedback& quest) {
		QuestHudPresentation presentation = {};
		const std::string id = UpperAscii(quest.questId);
		const std::string status = UpperAscii(quest.status);
		if (id.find("HERB") != std::string::npos || id.find("RESOURCE") != std::string::npos) {
			presentation.category = GameUiTextId::QuestCategoryGathering;
			presentation.symbol = "+";
			presentation.accent = kStaminaBar;
		}
		else if (id.find("RUIN") != std::string::npos || id.find("RELIC") != std::string::npos ||
			id.find("LAIR") != std::string::npos) {
			presentation.category = GameUiTextId::QuestCategoryExploration;
			presentation.symbol = "?";
			presentation.accent = kActionBar;
		}
		else if (id.find("HUNT") != std::string::npos || id.find("BANDIT") != std::string::npos ||
			id.find("CRIMSON") != std::string::npos) {
			presentation.category = GameUiTextId::QuestCategoryHunt;
			presentation.symbol = "X";
			presentation.accent = kEnemyBar;
		}
		else if (id.find("EXPEDITION") != std::string::npos || id.find("CAMPAIGN") != std::string::npos) {
			presentation.category = GameUiTextId::QuestCategoryExpedition;
			presentation.symbol = ">";
			presentation.accent = kWarnText;
		}
		if (quest.completed || status.find("COMPLETE") != std::string::npos || status.find("REPORTED") != std::string::npos) {
			presentation.status = GameUiTextId::QuestStatusComplete;
			presentation.progress = 1.0f;
		}
		else if (status.find("TURN_IN") != std::string::npos || status.find("REPORT") != std::string::npos ||
			status.find("READY") != std::string::npos) {
			presentation.status = GameUiTextId::QuestStatusReturn;
			presentation.accent = kWarnText;
		}
		else if (status == "IDLE" || status.find("AVAILABLE") != std::string::npos) {
			presentation.status = GameUiTextId::QuestStatusAvailable;
		}
		if (id.find("GREENFALL_FIRST_STEPS") != std::string::npos &&
			quest.primaryProgressRequired > 0) {
			presentation.category = GameUiTextId::QuestCategoryContract;
			presentation.symbol = "!";
			presentation.accent = kWarnText;
			presentation.progress = Clamp01(static_cast<float>(quest.primaryProgressCurrent) /
				static_cast<float>(quest.primaryProgressRequired));
		}
		else if (quest.requiredHerbs > 0 && (id.find("HERB") != std::string::npos || quest.playerHerbs > 0)) {
			presentation.progress = Clamp01(
				static_cast<float>(quest.playerHerbs) / static_cast<float>(quest.requiredHerbs));
		}
		return presentation;
	}

	std::string UpperAscii(std::string value) {
		for (char& ch : value) {
			if (ch >= 'a' && ch <= 'z') {
				ch = static_cast<char>(ch - 'a' + 'A');
			}
		}
		return value;
	}

	bool IsMouseNearScreenPoint(const GameUiFocusContext& focus, float x, float y, float radius) {
		if (!focus.mousePositionValid ||
			!std::isfinite(focus.mouseX) ||
			!std::isfinite(focus.mouseY) ||
			!std::isfinite(x) ||
			!std::isfinite(y) ||
			radius <= 0.0f) {
			return false;
		}
		const float dx = focus.mouseX - x;
		const float dy = focus.mouseY - y;
		return dx * dx + dy * dy <= radius * radius;
	}

	std::string ShortOverworldStatusLabel(const std::string& statusText) {
		std::string status = UpperAscii(statusText);
		if (status.empty()) {
			return "";
		}
		const auto has = [&](const char* token) {
			return status.find(token) != std::string::npos;
		};
		if (has("INVESTIG")) return "INV";
		if (has("REINFORC") || has("CALL") || has("AID")) return "AID";
		if (has("FLEE") || has("ESCAP")) return "FLEE";
		if (has("CHASE") || has("CHAS")) return "CHASE";
		if (has("ALERT")) return "ALERT";
		if (has("WAIT")) return "WAIT";
		if (has("RETURN")) return "RET";
		if (has("CAMP")) return "CAMP";
		if (has("EXPLO")) return "EXP";
		if (has("PATROL") || has("GUARD")) return "GUARD";
		if (has("TRADE") || has("CARAVAN")) return "TRADE";
		if (has("QUEST")) return "QUEST";
		if (has("RAID")) return "RAID";
		if (has("AMBUSH")) return "AMB";
		if (has("DISBAND")) return "DISB";
		if (has("SAFE")) return "SAFE";
		return FitTextToWidth(status, 34.0f, 0.85f);
	}

	const IsekaiSandboxQuestEntryFeedback* FindQuestEntry(
		const IsekaiSandboxQuestBoardFeedback& board,
		const char* questId) {
		if (!questId) {
			return nullptr;
		}
		for (const IsekaiSandboxQuestEntryFeedback& entry : board.entries) {
			if (entry.questId == questId) {
				return &entry;
			}
		}
		return nullptr;
	}

	std::string HerbRequestBoardText(const IsekaiSandboxQuestEntryFeedback& quest) {
		if (!quest.boardText.empty()) {
			return quest.boardText;
		}
		if (quest.status == "accepted") {
			return "HERB REQUEST: GATHER WILD HERB";
		}
		if (quest.status == "ready_to_turn_in") {
			return "HERB REQUEST: TURN IN AT MERCHANT";
		}
		if (quest.status == "completed") {
			return "HERB REQUEST: COMPLETED";
		}
		return "HERB REQUEST: IN PROGRESS";
	}

	std::string HerbRequestDisabledFeedback(const IsekaiSandboxQuestEntryFeedback& quest) {
		if (!quest.disabledFeedback.empty()) {
			return quest.disabledFeedback;
		}
		if (quest.status == "accepted") {
			return "GO TO WILD FOREST AND GATHER 1 HERB.";
		}
		if (quest.status == "ready_to_turn_in") {
			return "RETURN TO THE GREENFALL MERCHANT.";
		}
		if (quest.status == "completed") {
			return "THIS REQUEST IS ALREADY COMPLETE.";
		}
		return "THIS REQUEST CANNOT BE UPDATED HERE.";
	}

	std::string RequestStatusTag(const IsekaiSandboxQuestEntryFeedback& quest) {
		if (quest.completed || quest.rewardClaimed || quest.status == "completed" || quest.status == "reported") {
			return "DONE";
		}
		if (quest.readyToTurnIn || quest.readyToReport || quest.status == "ready_to_turn_in" || quest.status == "ready_to_report") {
			return "TURN IN";
		}
		if (quest.accepted || quest.active) {
			return "ACTIVE";
		}
		return "AVAILABLE";
	}

	std::string RequestOptionText(const IsekaiSandboxQuestEntryFeedback& quest, const std::string& fallback) {
		const std::string title = !quest.questName.empty() ? quest.questName : fallback;
		return "[" + RequestStatusTag(quest) + "] " + title;
	}

	std::string OldRuinsBoardText(const IsekaiSandboxQuestEntryFeedback& quest) {
		if (!quest.boardText.empty()) {
			return quest.boardText;
		}
		if (quest.status == "available") {
			return "ACCEPT: OLD RUINS RELIC REPORT";
		}
		if (quest.status == "accepted") {
			return "OLD RUINS: ENTER FROM WORLD MAP";
		}
		if (quest.status == "clear_bandit_scout") {
			return "OLD RUINS: DEFEAT THE SCOUT";
		}
		if (quest.status == "chest_unlocked") {
			return "OLD RUINS: OPEN SEALED CHEST";
		}
		if (quest.status == "relic_obtained") {
			return "OLD RUINS: READY TO REPORT";
		}
		if (quest.status == "reported") {
			return "OLD RUINS: REPORT COMPLETE";
		}
		return "OLD RUINS: INVESTIGATION ACTIVE";
	}

	std::string OldRuinsDisabledFeedback(const IsekaiSandboxQuestEntryFeedback& quest) {
		if (!quest.disabledFeedback.empty()) {
			return quest.disabledFeedback;
		}
		if (quest.status == "available") {
			return "ACCEPT THIS REPORT FIRST.";
		}
		if (quest.status == "accepted") {
			return "TRAVEL TO OLD RUINS FROM THE WORLD MAP.";
		}
		if (quest.status == "clear_bandit_scout") {
			return "CLEAR THE SCOUT GUARDING THE CHEST.";
		}
		if (quest.status == "chest_unlocked") {
			return "OPEN THE SEALED CHEST IN OLD RUINS.";
		}
		if (quest.status == "reported") {
			return "GREENFALL HAS ALREADY RECEIVED THIS REPORT.";
		}
		return "PROGRESS THIS ROUTE IN OLD RUINS.";
	}

	std::string WildBanditHuntBoardText(const IsekaiSandboxQuestEntryFeedback& quest) {
		if (!quest.boardText.empty()) {
			return quest.boardText;
		}
		if (quest.status == "available") {
			return "ACCEPT: WILD FOREST BANDIT HUNT";
		}
		if (quest.status == "accepted") {
			return "HUNT: DEFEAT WILD FOREST BANDIT";
		}
		if (quest.status == "ready_to_report") {
			return "REPORT: WILD FOREST BANDIT";
		}
		if (quest.status == "reported") {
			return "HUNT: BANDIT THREAT CLEARED";
		}
		return "HUNT: WILD FOREST BANDIT";
	}

	std::string WildBanditHuntDisabledFeedback(const IsekaiSandboxQuestEntryFeedback& quest) {
		if (!quest.disabledFeedback.empty()) {
			return quest.disabledFeedback;
		}
		if (quest.status == "accepted") {
			return "GO TO WILD FOREST AND DEFEAT THE BANDIT.";
		}
		if (quest.status == "reported") {
			return "GREENFALL HAS ALREADY PAID THIS BOUNTY.";
		}
		return "PROGRESS THIS ROUTE IN WILD FOREST.";
	}

	void AppendQuad(
		std::vector<GameUiRenderer::Vertex>& vertices,
		float left,
		float top,
		float right,
		float bottom,
		GameUiColor color,
		float u0,
		float v0,
		float u1,
		float v1,
		float textureKind,
		float viewportWidth,
		float viewportHeight) {
		const float x0 = (left / viewportWidth) * 2.0f - 1.0f;
		const float x1 = (right / viewportWidth) * 2.0f - 1.0f;
		const float y0 = 1.0f - (top / viewportHeight) * 2.0f;
		const float y1 = 1.0f - (bottom / viewportHeight) * 2.0f;
		const GameUiRenderer::Vertex vertex0 = { x0, y0, color.r, color.g, color.b, color.a, u0, v0, textureKind };
		const GameUiRenderer::Vertex vertex1 = { x1, y0, color.r, color.g, color.b, color.a, u1, v0, textureKind };
		const GameUiRenderer::Vertex vertex2 = { x1, y1, color.r, color.g, color.b, color.a, u1, v1, textureKind };
		const GameUiRenderer::Vertex vertex3 = { x0, y1, color.r, color.g, color.b, color.a, u0, v1, textureKind };
		vertices.push_back(vertex0);
		vertices.push_back(vertex1);
		vertices.push_back(vertex2);
		vertices.push_back(vertex0);
		vertices.push_back(vertex2);
		vertices.push_back(vertex3);
	}

	D3D12_RESOURCE_DESC MakeBufferDesc(UINT64 byteSize) {
		D3D12_RESOURCE_DESC desc = {};
		desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
		desc.Alignment = 0;
		desc.Width = byteSize;
		desc.Height = 1;
		desc.DepthOrArraySize = 1;
		desc.MipLevels = 1;
		desc.Format = DXGI_FORMAT_UNKNOWN;
		desc.SampleDesc.Count = 1;
		desc.SampleDesc.Quality = 0;
		desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
		desc.Flags = D3D12_RESOURCE_FLAG_NONE;
		return desc;
	}

	D3D12_BLEND_DESC MakeAlphaBlendDesc() {
		D3D12_BLEND_DESC blend = {};
		blend.AlphaToCoverageEnable = FALSE;
		blend.IndependentBlendEnable = FALSE;
		D3D12_RENDER_TARGET_BLEND_DESC rt = {};
		rt.BlendEnable = TRUE;
		rt.LogicOpEnable = FALSE;
		rt.SrcBlend = D3D12_BLEND_SRC_ALPHA;
		rt.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
		rt.BlendOp = D3D12_BLEND_OP_ADD;
		rt.SrcBlendAlpha = D3D12_BLEND_ONE;
		rt.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
		rt.BlendOpAlpha = D3D12_BLEND_OP_ADD;
		rt.LogicOp = D3D12_LOGIC_OP_NOOP;
		rt.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
		for (int i = 0; i < 8; ++i) {
			blend.RenderTarget[i] = rt;
		}
		return blend;
	}

	D3D12_RASTERIZER_DESC MakeRasterizerDesc() {
		D3D12_RASTERIZER_DESC raster = {};
		raster.FillMode = D3D12_FILL_MODE_SOLID;
		raster.CullMode = D3D12_CULL_MODE_NONE;
		raster.FrontCounterClockwise = FALSE;
		raster.DepthBias = D3D12_DEFAULT_DEPTH_BIAS;
		raster.DepthBiasClamp = D3D12_DEFAULT_DEPTH_BIAS_CLAMP;
		raster.SlopeScaledDepthBias = D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS;
		raster.DepthClipEnable = TRUE;
		raster.MultisampleEnable = FALSE;
		raster.AntialiasedLineEnable = FALSE;
		raster.ForcedSampleCount = 0;
		raster.ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;
		return raster;
	}

	D3D12_DEPTH_STENCIL_DESC MakeDepthStencilDesc() {
		D3D12_DEPTH_STENCIL_DESC depth = {};
		depth.DepthEnable = FALSE;
		depth.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
		depth.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
		depth.StencilEnable = FALSE;
		return depth;
	}

	ID3D12RootSignature* CreateGameUiRootSignature() {
		ID3D12Device* device = GetDirect3DDevice();
		if (!device) {
			return nullptr;
		}
		D3D12_DESCRIPTOR_RANGE fontRange = {};
		fontRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
		fontRange.NumDescriptors = 3;
		fontRange.BaseShaderRegister = 0;
		fontRange.RegisterSpace = 0;
		fontRange.OffsetInDescriptorsFromTableStart = 0;
		D3D12_ROOT_PARAMETER fontParameter = {};
		fontParameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
		fontParameter.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		fontParameter.DescriptorTable.NumDescriptorRanges = 1;
		fontParameter.DescriptorTable.pDescriptorRanges = &fontRange;
		D3D12_STATIC_SAMPLER_DESC fontSampler = {};
		fontSampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
		fontSampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		fontSampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		fontSampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
		fontSampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
		fontSampler.BorderColor = D3D12_STATIC_BORDER_COLOR_TRANSPARENT_BLACK;
		fontSampler.MinLOD = 0.0f;
		fontSampler.MaxLOD = D3D12_FLOAT32_MAX;
		fontSampler.ShaderRegister = 0;
		fontSampler.RegisterSpace = 0;
		fontSampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
		D3D12_ROOT_SIGNATURE_DESC desc = {};
		desc.NumParameters = 1;
		desc.pParameters = &fontParameter;
		desc.NumStaticSamplers = 1;
		desc.pStaticSamplers = &fontSampler;
		desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

		ID3DBlob* signature = nullptr;
		ID3DBlob* error = nullptr;
		const HRESULT serializeHr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &error);
		if (FAILED(serializeHr)) {
			if (error) {
				printf("[GameUI] Root signature serialize failed: %s\n", static_cast<const char*>(error->GetBufferPointer()));
				error->Release();
			}
			return nullptr;
		}
		if (error) {
			error->Release();
		}

		ID3D12RootSignature* rootSignature = nullptr;
		const HRESULT createHr = device->CreateRootSignature(
			0,
			signature->GetBufferPointer(),
			signature->GetBufferSize(),
			IID_PPV_ARGS(&rootSignature));
		signature->Release();
		if (FAILED(createHr)) {
			printf("[GameUI] Root signature create failed: 0x%08X\n", static_cast<unsigned int>(createHr));
			return nullptr;
		}
		RegisterGpuResource(
			rootSignature,
			GpuResourceCategory::GlobalObject,
			GpuResourceOwnerKind::FeatureOwned,
			0,
			"GameUI.RootSignature");
		return rootSignature;
	}

	ID3D12PipelineState* CreateGameUiPso(
		ID3D12RootSignature* rootSignature,
		GPUProgram* program,
		DXGI_FORMAT colorFormat) {
		ID3D12Device* device = GetDirect3DDevice();
		if (!device || !rootSignature || !program) {
			return nullptr;
		}
		D3D12_INPUT_ELEMENT_DESC inputElements[] = {
			{ "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(GameUiRenderer::Vertex, x), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(GameUiRenderer::Vertex, r), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(GameUiRenderer::Vertex, u), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
			{ "TEXCOORD", 1, DXGI_FORMAT_R32_FLOAT, 0, offsetof(GameUiRenderer::Vertex, textureKind), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 }
		};

		D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};
		desc.pRootSignature = rootSignature;
		desc.VS = program->mVertexShader;
		desc.PS = program->mFragmentShader;
		desc.BlendState = MakeAlphaBlendDesc();
		desc.SampleMask = UINT_MAX;
		desc.RasterizerState = MakeRasterizerDesc();
		desc.DepthStencilState = MakeDepthStencilDesc();
		desc.InputLayout = { inputElements, _countof(inputElements) };
		desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		desc.NumRenderTargets = 1;
		desc.RTVFormats[0] = colorFormat == DXGI_FORMAT_UNKNOWN ? GetBackBufferFormat() : colorFormat;
		desc.SampleDesc.Count = 1;

		ID3D12PipelineState* pso = nullptr;
		const HRESULT hr = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pso));
		if (FAILED(hr)) {
			printf("[GameUI] PSO create failed hr=0x%08X\n", static_cast<unsigned int>(hr));
			return nullptr;
		}
		RegisterGpuResource(
			pso,
			GpuResourceCategory::PipelineState,
			GpuResourceOwnerKind::FeatureOwned,
			0,
			"GameUI.PSO",
			0);
		return pso;
	}
}

void GameUiSystem::AppendHudLabel(GameUiFrameDrawData& frame, const std::string& text,
	float centerX, float centerY, float width, float height, GameUiColor color) const {
	if (width <= 0.f || height <= 0.f || color.a <= 0.f || text.empty()) return;
	const GameUiPhysicalCanvasScaleScope physical(1.f);
	PushTextCenteredInBox(frame.rects, centerX - width * .5f, centerY - height * .5f,
		width, height, text, height / 8.f, color);
}

float GameUiSystem::HudLabelWidth(const std::string& text, float width, float height) const {
	if (width <= 0.f || height <= 0.f || text.empty()) return 0.f;
	const GameUiPhysicalCanvasScaleScope physical(1.f);
	return TextWidth(text, ScaleTextToBox(text, width, height, height / 8.f));
}

void GameUiSystem::Reset() {
	mPanel = Panel::None;
	mHudDensity = GameUiHudDensity::Standard;
	mSelectedIndex = 0;
	mMoveRepeatTimer = 0.0f;
	mFeedbackTimer = 0.0f;
	mFeedbackText.clear();
	mWorldFeedbackTimer = 0.0f;
	mWorldFeedbackText.clear();
	mWorldFeedbackColor = {};
	mWorldFeedbackPriority = false;
	mCampaignOutcomes.Reset();
	mSiegeArenaMenuRequested = false;
	mGuildFieldDispatchProofOpened = false;
	mProfessionRefinementProofOpened = false;
	mSilverCommissionProofOpened = false;
	mArcanePrimerProofOpened = false;
	mHalfHouseProofOpened = false;
	mRelicAssayProofOpened = false;
	mCompanionFieldAccordProofOpened = false;
	mNamedCompanionRecruitmentProofOpened = false;
	mNiaRosterProofOpened = false;
	mFishingProofOpened = false;
	mIronfordCantProofOpened = false;
	mResonantMiningProofOpened = false;
	mMoonhornAccordProofOpened = false;
	mRoamingTalkCooldown = 0.0f;
	mRoamingInteractWasDown = false;
	mMapFilters.fill(true);
	mMapFocusColumn = 0;
	mMapSelectedObjectIndex = -1;
	mMapSelectionKind = MapSelectionKind::None;
	mMapSelectedNumericId = 0;
	mMapSelectedStableId.clear();
	mSystemMenuPage = SystemMenuPage::Language;
	mInputBindings = nullptr;
	mRebindingAction = EcsInputBindingId::Count;
	mRebindingWaitForRelease = false;
	mOriginIndex = 0;
	mOriginSpeciesIndex = 0;
	mOriginFocusArea = 0;
	mOriginActionIndex = 1;
	mOriginPreviewDirty = true;
	mOriginArrivalAttentionTimer = 0.0f;
	mCharacterGrowthPromptPending = false;
	mCharacterPointerInitialized = false;
	mCharacterPointerX = 0.0f;
	mCharacterPointerY = 0.0f;
	mPanelFocus = {};
	mRpgFocusArea = 0;
}

std::string GameUiSystem::Localize(GameUiTextId id) const {
	EnsureGameUiLocalizationCatalogReady();
	return LocalizeGameUiText(id, mLanguage);
}

void GameUiSystem::ShowWorldFeedback(
	const std::string& text,
	const GameUiColor& color,
	float durationSeconds,
	bool priority) {
	EnsureGameUiLocalizationCatalogReady();
	if (mWorldFeedbackPriority && mWorldFeedbackTimer > 0.0f && !priority) {
		return;
	}
	mWorldFeedbackText = LocalizeGameUiRuntimeText(text, mLanguage);
	mWorldFeedbackColor = color;
	mWorldFeedbackTimer = (std::max)(0.0f, durationSeconds);
	mWorldFeedbackPriority = priority;
}

void GameUiSystem::PostCampaignOutcome(const std::string& text,const GameUiColor& color,float durationSeconds) {
	if (!text.empty()) mCampaignOutcomes.Post({text,color},durationSeconds);
}

bool GameUiSystem::IsPanelOpen() const {
	return mPanel != Panel::None;
}

void GameUiSystem::ShowInventoryFeedback(const std::string& text) {
	if (mPanel != Panel::Inventory) return;
	mFeedbackText = text;
	mFeedbackTimer = 2.8f;
}

GameUiFeedbackRequirements GameUiSystem::FeedbackNeededForInput(const GameUiInput& input) const {
	// Do not duplicate panel routing/hit-testing here. Any opening-capable input
	// prepares all detail data, including mouse toolbar clicks and semantic
	// actions populated by the gamepad bindings. Cursor motion/gamepad presence
	// alone cannot open a panel. An already-open panel keeps the original path.
	const bool mayUseDetails = IsPanelOpen() || input.interactPressed || input.inventoryPressed ||
		input.worldMapPressed || input.hudDensityPressed || input.mousePrimaryPressed || input.cancelPressed ||
		input.keyboardPressedVirtualKey != 0 || input.keyboardConfirmDown;
	return { mayUseDetails, mayUseDetails, mayUseDetails };
}

GameUiFeedbackRequirements GameUiSystem::FeedbackNeededForPresentation(const GameUiFocusContext& focus) const {
	// Query again AFTER Tick/world actions: a panel opened this frame (including
	// automatic origin/proof entry) must render with current complete data, while
	// closing a panel must immediately restore the ordinary HUD dependencies.
	if (IsPanelOpen()) return { true, true, true };
	GameUiFeedbackRequirements required = {};
	required.inventory = focus.isekaiActive && focus.currentLayer == "OverworldMap"; // Gold/reputation toolbar.
	required.board = focus.focusValid && focus.oldRuinsChest; // Sealed/open/looted chest prompt.
	return required;
}

const IsekaiTerava::State* GameUiSystem::ActiveTeravaAtlas() const {
	return mPanel == Panel::StrategicMap ? &mTeravaAtlas : nullptr;
}

const char* GameUiSystem::ActivePanelStableName() const {
	switch (mPanel) {
	case Panel::OriginSelection: return "origin_selection";
	case Panel::OriginTrouble: return "origin_trouble";
	case Panel::ArcanePrimer: return "arcane_primer";
	case Panel::HalfHouse: return "half_house";
	case Panel::Fishing: return "fishing";
	case Panel::IronfordCant: return "ironford_cant";
	case Panel::ResonantMining: return "resonant_mining";
	case Panel::MoonhornAccord: return "moonhorn_accord";
	case Panel::RelicAssay: return "relic_assay";
	case Panel::CompanionFieldAccord: return "companion_field_accord";
	case Panel::NoticeBoard: return "notice_board";
	case Panel::Dialogue: return "dialogue";
	case Panel::Recruitment: return "recruitment";
	case Panel::CompanionExpedition: return "companion_expedition";
	case Panel::AdventurerLicense: return "adventurer_license";
	case Panel::GuildFieldDispatch: return "guild_field_dispatch";
	case Panel::ProfessionRefinement: return "profession_refinement";
	case Panel::SilverCommission: return "silver_commission";
	case Panel::Merchant: return "merchant";
	case Panel::Party: return "party";
	case Panel::Inventory: return "inventory";
	case Panel::Crafting: return "crafting";
	case Panel::Character: return "character";
	case Panel::StrategicMap: return "strategic_map";
	case Panel::Arena: return "arena";
	case Panel::SystemMenu: return "system_menu";
	default: return "none";
	}
}

const char* GameUiSystem::ActiveFocusRegionStableName() const {
	if (mPanel == Panel::OriginSelection) {
		switch (mOriginFocusArea) {
		case 0: return "origin_history";
		case 1: return "origin_species";
		case 2: return "origin_action";
		case 3: return "origin_language";
		default: return "origin_history";
		}
	}
	return mPanel == Panel::None ? "none" : "option_list";
}

int GameUiSystem::ActiveFocusedOptionIndex() const {
	if (mPanel != Panel::OriginSelection) return mSelectedIndex;
	switch (mOriginFocusArea) {
	case 0: return mOriginIndex;
	case 1: return mOriginSpeciesIndex;
	case 2: return mOriginActionIndex;
	case 3:
		return mLanguage == GameUiLanguage::English ? 1 :
			(mLanguage == GameUiLanguage::Japanese ? 2 : 0);
	default: return 0;
	}
}

const char* GameUiSystem::ActiveFocusedOptionStableName() const {
	if (mPanel == Panel::NoticeBoard || mPanel == Panel::Dialogue || mPanel == Panel::Recruitment || mPanel == Panel::Merchant) return mFocusedOptionStableId.c_str();
	if (mPanel == Panel::SystemMenu) {
		if (mSystemMenuPage == SystemMenuPage::Graphics) {
			constexpr const char* rows[kGraphicsSettingsRows] = {
				"dlss_super_resolution", "dlss_frame_generation", "dlss_graphics_back"
			};
			return rows[(std::clamp)(mSelectedIndex, 0, kGraphicsSettingsRows - 1)];
		}
		if (mSystemMenuPage == SystemMenuPage::Language && mSelectedIndex == kSystemGraphicsRow && !mSystemMenuHasWithdrawal) {
			return "graphics_settings";
		}
	}
	if (mPanel == Panel::Arena) {
		static constexpr const char* kArenaOptions[] = {
			"battle_mode", "goblin", "bandit", "slime", "guard",
			"ranger", "arcanist", "launch", "restart", "clear", "close", "companion_duel", "adventurer_boss", "tnt_practice"
		};
		static_assert(std::size(kArenaOptions) == kArenaTntPracticeRow + 1);
		if (mArenaModeIndex == kArenaCastleMode && mSelectedIndex == 1) {
			return mArenaCastleDefending ? "castle_defend" : "castle_attack";
		}
		if (mArenaModeIndex == kArenaCastleMode && mSelectedIndex == kArenaCastleMapRow)
			return "siege_map";
		if (mArenaPage == isekai::arena::Page::Frontier && mSelectedIndex >= 1 && mSelectedIndex <= static_cast<int>(isekai::arena::Rows(mArenaPage))) {
			static constexpr const char* frontier[] = {"axe_warden", "frost_invoker", "reed_priest", "risen_husk", "woodcutter", "levy_bow"};
			static_assert(std::size(frontier) == isekai::arena::Rows(isekai::arena::Page::Frontier));
			return frontier[mSelectedIndex - 1];
		}
		if (mArenaPage == isekai::arena::Page::Adventurers && mSelectedIndex >= 1 && mSelectedIndex <= static_cast<int>(isekai::arena::vocationCount)) {
			static constexpr const char* professions[] = {"orc_greatsword", "halfling_vanguard", "foxfolk_ranger"};
			return professions[mSelectedIndex - 1];
		}
		return kArenaOptions[(std::clamp)(mSelectedIndex, 0, kArenaTntPracticeRow)];
	}
	if (mPanel != Panel::OriginSelection) return "";
	static constexpr const char* kOriginIds[] = {
		"overworked_coordinator", "repair_shop_tinkerer", "night_shift_cook", "archaeology_dropout",
		"beast_clinic_assistant", "camping_gear_tester", "dojo_sparring_partner", "raid_party_leader"
	};
	static constexpr const char* kSpeciesIds[] = {
		"human", "halfling", "beastfolk", "foxfolk", "lizardfolk",
		"frost_spirit", "demon", "goblin", "orc"
	};
	switch (mOriginFocusArea) {
	case 0: return kOriginIds[(std::clamp)(mOriginIndex, 0, 7)];
	case 1: return kSpeciesIds[(std::clamp)(mOriginSpeciesIndex, 0, 8)];
	case 2: return mOriginActionIndex == 0 ? "randomize" : "enter_world";
	case 3:
		return mLanguage == GameUiLanguage::English ? "en" :
			(mLanguage == GameUiLanguage::Japanese ? "ja" : "zh-Hans");
	default: return "";
	}
}

bool GameUiSystem::IsOriginSelectionOpen() const {
	return mPanel == Panel::OriginSelection;
}

bool GameUiSystem::WantsRpgCharacterPresentation() const {
	return mPanel == Panel::Inventory || mPanel == Panel::Dialogue || mPanel == Panel::ArcanePrimer ||
		mPanel == Panel::RelicAssay || mPanel == Panel::CompanionFieldAccord ||
		mPanel == Panel::Recruitment || mPanel == Panel::CompanionExpedition ||
		mPanel == Panel::AdventurerLicense || mPanel == Panel::GuildFieldDispatch ||
		mPanel == Panel::ProfessionRefinement || mPanel == Panel::SilverCommission ||
		mPanel == Panel::Merchant ||
		mPanel == Panel::Character || mPanel == Panel::Crafting;
}

bool GameUiSystem::IsRpgCharacterOpen() const {
	return mPanel == Panel::Character;
}

bool GameUiSystem::IsRpgInventoryOpen() const { return mPanel == Panel::Inventory; }

bool GameUiSystem::IsRpgDialogueOpen() const {
	return mPanel == Panel::Dialogue || mPanel == Panel::ArcanePrimer || mPanel == Panel::HalfHouse || mPanel == Panel::RelicAssay || mPanel == Panel::CompanionFieldAccord || mPanel == Panel::Recruitment ||
		mPanel == Panel::CompanionExpedition || mPanel == Panel::AdventurerLicense ||
		mPanel == Panel::GuildFieldDispatch || mPanel == Panel::ProfessionRefinement ||
		mPanel == Panel::SilverCommission ||
		mPanel == Panel::Merchant;
}

bool GameUiSystem::IsRpgRecruitmentOpen() const {
	// Profession engraving is likewise a person-specific service decision: frame
	// the real receptionist alone instead of letting the player's equipped shield
	// obscure the counterparty in the transparent center column.
	return mPanel == Panel::Recruitment || mPanel == Panel::CompanionExpedition || mPanel == Panel::CompanionFieldAccord ||
		mPanel == Panel::ProfessionRefinement || mPanel == Panel::SilverCommission;
}

EcsEntity GameUiSystem::RpgPresentationTarget() const {
	return mPanelFocus.target;
}

GameUiPresentationFrame GameUiSystem::RpgPresentationFrame(
	int viewportWidth,
	int viewportHeight) const {
	GameUiPresentationFrame frame = {};
	if (viewportWidth <= 0 || viewportHeight <= 0 || !WantsRpgCharacterPresentation()) {
		return frame;
	}
	const float canvasScale = GameUiCanvasScale(
		static_cast<float>(viewportWidth), static_cast<float>(viewportHeight));
	const float vw = static_cast<float>(viewportWidth) / canvasScale;
	const float vh = static_cast<float>(viewportHeight) / canvasScale;
	const auto setFrame = [&](float x, float y, float width, float height) {
		if (width <= 1.0f || height <= 1.0f) return;
		frame.valid = true;
		frame.centerNormalizedX = (x + width * 0.5f) / vw;
		frame.centerNormalizedY = (y + height * 0.5f) / vh;
		frame.widthNormalized = width / vw;
		frame.heightNormalized = height / vh;
	};

	const float margin = 28.0f;
	if (mPanel == Panel::Inventory) {
		const float baseMargin = (std::max)(20.f,vw*.018f);
		const float top = (std::max)(112.f,vh*.12f);
		const float bottom = vh-(std::max)(78.f,vh*.085f);
		setFrame(baseMargin + vw*.38f + 16.f, top+42.f, vw*.27f, bottom-top-76.f);
		return frame;
	}
	if (mPanel == Panel::Dialogue) {
		const float leftW = (std::min)(470.0f, vw * 0.31f);
		const float rightW = (std::min)(470.0f, vw * 0.34f);
		const float rightX = vw - rightW - margin;
		setFrame(leftW + margin * 2.0f, 108.0f,
			rightX - leftW - margin * 2.0f - 18.0f, vh - 144.0f);
		return frame;
	}

	float headerBottom = 110.0f;
	const float footerTop = vh - 70.0f;
	float leftW = 0.0f;
	float centerW = 0.0f;
	switch (mPanel) {
	case Panel::AdventurerLicense:
		leftW = (std::min)(610.0f, vw * 0.41f); centerW = vw * 0.245f; break;
	case Panel::GuildFieldDispatch:
		leftW = (std::min)(620.0f, vw * 0.42f); centerW = vw * 0.235f; break;
	case Panel::ProfessionRefinement:
		leftW = (std::min)(600.0f, vw * 0.42f); centerW = vw * 0.235f; break;
	case Panel::SilverCommission:
		leftW = (std::min)(500.0f, vw * 0.36f); centerW = vw * 0.28f; break;
	case Panel::CompanionFieldAccord:
		headerBottom = 112.0f;
		leftW = (std::min)(650.0f, vw * 0.40f); centerW = vw * 0.245f; break;
	case Panel::CompanionExpedition:
		leftW = (std::min)(540.0f, vw * 0.38f); centerW = vw * 0.255f; break;
	case Panel::Recruitment:
		leftW = (std::min)(520.0f, vw * 0.37f); centerW = vw * 0.27f; break;
	case Panel::Merchant:
		headerBottom = 112.0f;
		leftW = vw * 0.30f; centerW = vw * 0.27f; break;
	default:
		break;
	}
	if (centerW > 0.0f) {
		setFrame(margin + leftW + 18.0f, headerBottom,
			centerW, footerTop - headerBottom);
		return frame;
	}

	// The primer and relic assay occupy the right side and deliberately leave the
	// left side as their live-person presentation area.
	if (mPanel == Panel::ArcanePrimer || mPanel == Panel::RelicAssay) {
		const float panelW = mPanel == Panel::ArcanePrimer
			? (std::min)(940.0f, vw * 0.58f)
			: (std::min)(1180.0f, vw * 0.68f);
		const float panelX = vw - panelW - margin;
		setFrame(margin, 92.0f, panelX - margin * 2.0f, vh - 124.0f);
		return frame;
	}

	// Character/inventory/crafting keep their existing central live model.  This
	// explicit fallback still gives camera code a real UI contract rather than a
	// magic world-space offset.
	setFrame(vw * 0.34f, 96.0f, vw * 0.32f, vh - 150.0f);
	return frame;
}

void GameUiSystem::OpenPanel(Panel panel) {
	mPanel = panel;
	mFocusedOptionStableId.clear();
	mMarketPointerInitialized = false;
	if (panel == Panel::OriginSelection) {
		mOriginIndex = (std::max)(0, (std::min)(mOriginIndex, 7));
		mOriginSpeciesIndex = (std::max)(0, (std::min)(mOriginSpeciesIndex, 8));
		mOriginFocusArea = 0;
		mOriginActionIndex = 1;
		mOriginPreviewDirty = true;
		mSelectedIndex = 0;
	}
	else if (panel == Panel::SystemMenu) {
		mSystemMenuPage = SystemMenuPage::Language;
		mSystemMenuHasWithdrawal = false;
		mCloudbreakConfirmationRound = 0;
		mRebindingAction = EcsInputBindingId::Count;
		mRebindingWaitForRelease = false;
		mSelectedIndex = mLanguage == GameUiLanguage::English
			? 1
			: (mLanguage == GameUiLanguage::Japanese ? 2 : 0);
	}
	else if (panel == Panel::StrategicMap) {
		mSelectedIndex = 0;
		mMapFocusColumn = mMapSelectionKind == MapSelectionKind::None ? 0 : 1;
		mTeravaAtlas.Open();
		std::printf("[TeravaAtlas] open view=%s\n", mTeravaAtlas.regionalTravel ? "travel" : "continent");
	}
	else {
		mSelectedIndex = 0;
	}
	if (panel == Panel::Character) {
		mCharacterPointerInitialized = false;
	}
	if (panel == Panel::Inventory) {
		mFeedbackText.clear();
		mFeedbackTimer = 0.f;
	}
	if (panel == Panel::Arena) mArenaPointerInitialized = false;
	mRpgFocusArea = panel == Panel::Party && BuildIsekaiSandboxNamedCompanionFeedback().joined ? 1 : 0;
	mMoveRepeatTimer = 0.0f;
	mArenaHorizontalHeldDirection = 0;
	mArenaHorizontalRepeatTimer = 0.0f;
	mRebindingAction = EcsInputBindingId::Count;
	mRebindingWaitForRelease = false;
	mFeedbackTimer = 0.0f;
	mFeedbackText.clear();
}

void GameUiSystem::CloseArenaPanel() {
	if (mPanel == Panel::Arena) ClosePanel();
}

void GameUiSystem::ClosePanelsForBattleResult() {
	// The battle can finish with a player panel open (e.g. inventory).
	// Release that panel's input before accepting any result-screen controls.
	if (IsPanelOpen()) ClosePanel();
}

void GameUiSystem::ClosePanel() {
	mPanel = Panel::None;
	mCloudbreakConfirmationRound=0;
	mCloudbreakConfirmation={};
	mFocusedOptionStableId.clear();
	mMarketPointerInitialized = false;
	mSelectedIndex = 0;
	mMoveRepeatTimer = 0.0f;
	mArenaHorizontalHeldDirection = 0;
	mArenaHorizontalRepeatTimer = 0.0f;
	mPanelFocus = {};
	mRpgFocusArea = 0;
}

int GameUiSystem::ClampSelection(size_t optionCount) const {
	if (optionCount == 0) {
		return 0;
	}
	return (std::max)(0, (std::min)(mSelectedIndex, static_cast<int>(optionCount) - 1));
}

void GameUiSystem::MoveSelection(int direction, size_t optionCount) {
	if (optionCount == 0) {
		mSelectedIndex = 0;
		return;
	}
	const int count = static_cast<int>(optionCount);
	mSelectedIndex = (ClampSelection(optionCount) + direction + count) % count;
}

std::vector<GameUiSystem::NoticeBoardOption> GameUiSystem::BuildSystemMenuOptions() const {
	return {
		{ Localize(GameUiTextId::LanguageChineseName),
			Localize(GameUiTextId::LanguageChineseDescription),
			GameUiActionKind::GameUiSetLanguageChinese, true },
		{ Localize(GameUiTextId::LanguageEnglishName),
			Localize(GameUiTextId::LanguageEnglishDescription),
			GameUiActionKind::GameUiSetLanguageEnglish, true },
		{ Localize(GameUiTextId::LanguageJapaneseName),
			Localize(GameUiTextId::LanguageJapaneseDescription),
			GameUiActionKind::GameUiSetLanguageJapanese, true },
		{ Localize(GameUiTextId::SystemControlSettings),
			Localize(GameUiTextId::SystemControlDescription),
			GameUiActionKind::None, true },
		{ Localize(GameUiTextId::SystemReturnToGame),
			Localize(GameUiTextId::SystemReturnToGameDescription),
			GameUiActionKind::None, true }
	};
}

std::vector<GameUiSystem::NoticeBoardOption> GameUiSystem::BuildOriginTroubleOptions() const {
	if (GetIsekaiSandboxPlayerRpgProfile().origin == IsekaiSandboxPlayerOriginKind::BeastClinicAssistant) {
		const IsekaiSandboxPlayerRpgProfile& profile = GetIsekaiSandboxPlayerRpgProfile();
		const bool hasTreats = std::find(profile.startingItemIds.begin(), profile.startingItemIds.end(),
			"animal_treat_pouch") != profile.startingItemIds.end();
		return {
			{ "FIELD TREATMENT", "Needs 2 wild herbs for wound care.", GameUiActionKind::PlayerOriginTroubleChoosePlan,
				BuildIsekaiSandboxInventoryFeedback({}).playerHerbs >= 2, "field_treatment" },
			{ "EARN ITS TRUST", "Needs the animal treat pouch; the patient becomes a lasting companion.",
				GameUiActionKind::PlayerOriginTroubleChoosePlan, hasTreats, "earn_trust" },
			{ "RETURN IT TO THE DEN", {}, GameUiActionKind::PlayerOriginTroubleChoosePlan, true, "return_to_den" },
			{ "BROKER A HUNTING LINE", {}, GameUiActionKind::PlayerOriginTroubleChoosePlan, true, "broker_hunt_boundary" }
		};
	}
	if (GetIsekaiSandboxPlayerRpgProfile().origin == IsekaiSandboxPlayerOriginKind::ArchaeologyDropout) {
		return {
			{ "TRANSLATE HONESTLY", {}, GameUiActionKind::PlayerOriginTroubleChoosePlan, true, "honest_translation" },
			{ "FORGE THE HANDOVER", {}, GameUiActionKind::PlayerOriginTroubleChoosePlan, true, "forged_handover" },
			{ "SURRENDER THE RELIC", {}, GameUiActionKind::PlayerOriginTroubleChoosePlan, true, "surrender_relic" },
			{ "CLOCK IN PERSONALLY", {}, GameUiActionKind::PlayerOriginTroubleChoosePlan, true, "clock_in" }
		};
	}
	const bool jointAffordable = IsekaiSandboxPlayerGold() >= 4;
	return {
		{ "WELL FIRST", {}, GameUiActionKind::PlayerOriginTroubleChoosePlan, true, "well_first" },
		{ "NORTH WATCH FIRST", {}, GameUiActionKind::PlayerOriginTroubleChoosePlan, true, "watch_first" },
		{ "MARKET FIRST", {}, GameUiActionKind::PlayerOriginTroubleChoosePlan, true, "market_first" },
		{ "JOINT FIELD ROUND", "A joint round needs 4 gold for runners, seals, and three suspiciously identical lunches.",
			GameUiActionKind::PlayerOriginTroubleChoosePlan, jointAffordable, "joint_round", 0, 4 },
		{ "RESIGN LOUDLY", {}, GameUiActionKind::PlayerOriginTroubleChoosePlan, true, "resign_loudly" }
	};
}

std::vector<GameUiSystem::NoticeBoardOption> GameUiSystem::BuildArcanePrimerOptions() const {
	const IsekaiSandboxArcanePrimerFeedback lesson = BuildIsekaiSandboxArcanePrimerFeedback();
	return {
		{ "STABLE SCRIPT", "Needs 12 gold for ink, insurance, and one very judgmental stamp.",
			GameUiActionKind::ArcanePrimerChooseContract, lesson.playerGold >= 12, "stable_script", 0, 12 },
		{ "WILD CATALYST", "Needs 2 wild herbs. The syllabus calls the smoke educational.",
			GameUiActionKind::ArcanePrimerChooseContract, lesson.playerHerbs >= 2, "wild_catalyst" },
		{ "DEFERRED TUITION", "No payment today. Future-you inherits 45 gold of character-building debt.",
			GameUiActionKind::ArcanePrimerChooseContract, true, "deferred_tuition", 0, 45 }
	};
}

std::vector<GameUiSystem::NoticeBoardOption> GameUiSystem::BuildHalfHouseOptions(
	const GameUiFocusContext& focus) const {
	const IsekaiSandboxHalfHouseFeedback house = BuildIsekaiSandboxHalfHouseFeedback();
	if (house.completed) {
		return { {
			house.serviceTitle,
			house.kind == IsekaiSandboxHalfHouseKind::LeakyWorkshop && !house.canUseService
				? "Needs 1 slime gel and 1 monster material at the physical workshop."
				: std::string{},
			GameUiActionKind::HalfHouseUseService,
			house.canUseService,
			house.kindId
		} };
	}
	const auto repairEnabled = [&](const char* id, uint8_t bit, bool resourcesReady) {
		return focus.halfHouseContact && focus.halfHouseContactId == id &&
			(house.repairMask & bit) == 0u && resourcesReady;
	};
	const auto disabled = [&](const char* id, uint8_t bit, bool resourcesReady, const char* need) {
		if ((house.repairMask & bit) != 0u) return std::string("This part is already repaired. Choose one remaining physical defect.");
		if (!focus.halfHouseContact || focus.halfHouseContactId != id) {
			return std::string("Walk to this physical part of the half-house before repairing it.");
		}
		return resourcesReady ? std::string{} : std::string(need);
	};
	return {
		{ "BRACE THE ROOF", disabled("roof", 0x1u, house.monsterMaterials >= 2,
			"Needs 2 monster materials; hope is not load-bearing."),
			GameUiActionKind::HalfHouseRepair,
			repairEnabled("roof", 0x1u, house.monsterMaterials >= 2), "roof" },
		{ "CLEAN THE HEARTH", disabled("hearth", 0x2u, house.playerHerbs >= 2,
			"Needs 2 wild herbs for smoke-cleaning resin."),
			GameUiActionKind::HalfHouseRepair,
			repairEnabled("hearth", 0x2u, house.playerHerbs >= 2), "hearth" },
		{ "FORGE THE DOOR LOCK", disabled("lock", 0x4u,
			house.banditTokens >= 1 && house.playerGold >= 5,
			"Needs 1 bandit token and 5 gold at the door."),
			GameUiActionKind::HalfHouseRepair,
			repairEnabled("lock", 0x4u, house.banditTokens >= 1 && house.playerGold >= 5), "lock", 0, 5 }
	};
}

std::vector<GameUiSystem::NoticeBoardOption> GameUiSystem::BuildFishingOptions() const {
	const auto text = [&](const char* zh, const char* en, const char* ja) -> std::string {
		return mLanguage == GameUiLanguage::English ? std::string(en) :
			(mLanguage == GameUiLanguage::Japanese ? std::string(ja) : std::string(zh));
	};
	const IsekaiSandboxFishingFeedback fishing = BuildIsekaiSandboxFishingFeedback();
	if (fishing.phase == IsekaiSandboxFishingPhase::Hooked) {
		return {
			{ text("放线", "GIVE SLACK", "糸を緩める"), {}, GameUiActionKind::FishingSlack, true, "slack" },
			{ text("稳住", "HOLD STEADY", "動かず耐える"), {}, GameUiActionKind::FishingHold, true, "hold" },
			{ text("收线", "REEL IN", "巻き上げる"), {}, GameUiActionKind::FishingReel, true, "reel" }
		};
	}
	if (fishing.phase == IsekaiSandboxFishingPhase::Landed) {
		return {
			{ text("装进背包", "PACK THE CATCH", "荷物に入れる"), {}, GameUiActionKind::FishingPack, true, "pack" },
			{ text("放回湖中", "RELEASE INTO THE LAKE", "湖へ放す"), {}, GameUiActionKind::FishingRelease, true, "release" },
			{ text("与妮娅分享", "SHARE WITH NIA", "ニアと分ける"),
				fishing.canShare ? std::string{} : text("妮娅必须加入队伍才能分享。", "Nia must be travelling with you before sharing.", "分けるにはニアが同行している必要がある。"),
				GameUiActionKind::FishingShare, fishing.canShare, "share" }
		};
	}
	std::vector<NoticeBoardOption> options;
	options.reserve(fishing.baits.size());
	for (const IsekaiSandboxFishingBaitFeedback& bait : fishing.baits) {
		options.push_back({ bait.baitName,
			bait.canCast ? std::string{} : bait.disabledFeedback,
			GameUiActionKind::FishingCast, bait.canCast, bait.baitId, 0, bait.marketValue });
	}
	return options;
}

std::vector<GameUiSystem::NoticeBoardOption> GameUiSystem::BuildIronfordCantOptions() const {
	const auto text = [&](const char* zh, const char* en, const char* ja) -> std::string {
		return mLanguage == GameUiLanguage::English ? std::string(en) :
			(mLanguage == GameUiLanguage::Japanese ? std::string(ja) : std::string(zh));
	};
	const IsekaiSandboxIronfordCantFeedback cant = BuildIsekaiSandboxIronfordCantFeedback();
	if (cant.completed) {
		if (cant.licensed) return {};
		return { {
			text("付费见证改正", "PAY FOR WITNESSED CORRECTION", "立会い訂正を依頼"),
			cant.canCorrect ? std::string{} :
				(cant.playerGold < cant.correctionCost
					? text("金币不足；错误身份会继续保留。", "Not enough gold; the wrong identity remains on file.", "ゴールド不足。誤った身分は台帳に残る。")
					: text("这份登记不能再次改正。", "This registry cannot be amended again.", "この登録は再訂正できない。")),
			GameUiActionKind::IronfordCantCorrect,
			cant.canCorrect,
			"correct_registry",
			0,
			cant.correctionCost
		} };
	}
	std::vector<NoticeBoardOption> options;
	options.reserve(3);
	for (const IsekaiSandboxIronfordCantOptionFeedback& option : cant.options) {
		const std::string disabled = !cant.eligible
			? text("先解决第一个异世界麻烦，或成长到 2 级。",
				"Resolve your first otherworld trouble or reach level 2.",
				"最初の異世界問題を解決するか、レベル2に到達する。")
			: cant.evidenceMask != 0x7u
			? text("先观察天炉周围的锤台、货秤和停锤铃。",
				"Inspect the hammer floor, cargo scale, and stop-bell around Skyforge first.",
				"先に鍛冶場周辺の槌台、荷秤、停止鐘を観察する。")
			: std::string{};
		options.push_back({ option.name,
			option.enabled ? std::string{} : disabled,
			GameUiActionKind::IronfordCantSubmit,
			option.enabled,
			option.meaningId });
	}
	return options;
}

std::vector<GameUiSystem::NoticeBoardOption> GameUiSystem::BuildResonantMiningOptions(
	const GameUiFocusContext& focus) const {
	const auto text = [&](const char* zh, const char* en, const char* ja) -> std::string {
		return mLanguage == GameUiLanguage::English ? std::string(en) :
			(mLanguage == GameUiLanguage::Japanese ? std::string(ja) : std::string(zh));
	};
	std::vector<NoticeBoardOption> options;
	const std::wstring proof = GetEnvironmentPath(L"DX12_ISEKAI_RPG_RESONANT_MINING_PROOF");
	const bool proofForge = proof == L"panel_forge" || proof == L"panel_pick" ||
		proof == L"panel_frame";
	const bool atForge = focus.resonantMiningNodeId == "ironford_hammer_forge" || proofForge;
	const std::string nodeId = focus.resonantMiningNodeId.empty()
		? (proof == L"panel_active" ? "dense_seam" : "ringing_seam")
		: focus.resonantMiningNodeId;
	const IsekaiSandboxResonantMiningFeedback mining =
		BuildIsekaiSandboxResonantMiningFeedback(nodeId, atForge);
	if (atForge) {
		if (mining.gear != IsekaiSandboxResonantMiningGear::None) return options;
		const std::string disabled = mining.canForge ? std::string{} : mining.instruction;
		options.push_back({ text("开路镐·近战", "TRAIL PICK · MELEE", "開路ツルハシ・近接"), disabled,
			GameUiActionKind::ResonantMiningForge, mining.canForge, "trail_pick" });
		options.push_back({ text("负重架·运输", "LOAD FRAME · CARRY", "運搬背架・運搬"), disabled,
			GameUiActionKind::ResonantMiningForge, mining.canForge, "load_frame" });
		return options;
	}
	for (const IsekaiSandboxResonantMiningOptionFeedback& option : mining.options) {
		std::string disabled;
		if (!option.enabled) {
			disabled = option.materialCost > 0 && mining.monsterMaterials <= 0
				? text("需要 1 份怪物材料制作柔性支撑。", "One monster material is required for the flexible brace.",
					"柔軟支柱には怪物素材1個が必要。")
				: option.actionId == "secure_withdraw" && mining.looseOre <= 0
				? text("至少凿开一处矿脉后才能封存撤离。", "Cut at least one seam before securing the haul.",
					"鉱脈を1か所以上切り出してから回収する。")
				: mining.instruction;
		}
		const std::string name = option.actionId == "careful_cut"
			? text("仔细凿击", "CAREFUL CHISEL", "慎重採掘")
			: option.actionId == "overstrike"
			? text("大力砸击", "OVERSTRIKE", "強打")
			: option.actionId == "brace_cut"
			? text("支撑凿击", "BRACE & CUT", "支柱採掘")
			: text("封存收获", "SECURE THE HAUL", "収穫を回収");
		options.push_back({ name, disabled,
			option.actionId == "secure_withdraw"
				? GameUiActionKind::ResonantMiningWithdraw
				: GameUiActionKind::ResonantMiningAct,
			option.enabled, option.actionId });
	}
	return options;
}

std::vector<GameUiSystem::NoticeBoardOption> GameUiSystem::BuildMoonhornAccordOptions(
	const GameUiFocusContext& focus) const {
	const auto text = [&](const char* zh, const char* en, const char* ja) -> std::string {
		return mLanguage == GameUiLanguage::English ? std::string(en) :
			(mLanguage == GameUiLanguage::Japanese ? std::string(ja) : std::string(zh));
	};
	std::vector<NoticeBoardOption> options;
	const std::string stationId = focus.moonhornAccordStationId.empty()
		? "moonhorn_shelter" : focus.moonhornAccordStationId;
	const IsekaiSandboxMoonhornAccordFeedback accord =
		BuildIsekaiSandboxMoonhornAccordFeedback(stationId);
	if (accord.completed) return options;
	if (!accord.active) {
		const bool atShelter = stationId == "moonhorn_shelter";
		const bool resourcesReady = accord.playerHerbs >= accord.herbCost &&
			accord.playerMonsterMaterials >= accord.monsterMaterialCost;
		const std::string unavailable = !accord.eligible
			? text("先解决初次异世界麻烦，或成长到 2 级。",
				"Resolve the first otherworld problem or reach level 2.",
				"最初の異世界問題を解決するか、レベル2に到達する。")
			: !resourcesReady
			? text("准备不足：需要 1 份药草；没有熟悉魔物的经验时还需 1 份怪物材料。",
				"Preparation missing: 1 herb, plus 1 monster material without prior creature care.",
				"準備不足：薬草1個。魔物の世話経験がなければ怪物素材も1個必要。")
			: std::string{};
		options.push_back({
			text("投入准备并开始试炼", "COMMIT PREPARATION & BEGIN", "準備を投入して試練開始"),
			!atShelter ? text("回到东南林缘的月角兽共鸣棚开始。",
				"Return to the moonhorn shelter on the southeast forest edge.",
				"森の南東端にある月角獣の共鳴小屋へ戻る。")
				: unavailable,
			GameUiActionKind::MoonhornAccordBegin,
			atShelter && accord.eligible && resourcesReady,
			"begin" });
		return options;
	}
	if (accord.readyToBond && stationId == "moonhorn_shelter") {
		for (const IsekaiSandboxMoonhornRoleFeedback& role : accord.roles) {
			const std::string roleName = role.roleId == "trail_scout"
				? text("寻迹共鸣", "TRAIL-SCOUT BOND", "追跡役の共鳴")
				: role.roleId == "pack_runner"
				? text("驮运共鸣", "PACK-RUNNER BOND", "運搬役の共鳴")
				: text("守卫共鸣", "WARDEN BOND", "護衛役の共鳴");
			options.push_back({ roleName,
				role.enabled ? std::string{} : text("本次试炼至少需要一次对应处理方式。",
					"This trial needs at least one matching field response.",
					"今回の試練で対応する反応を1回以上選ぶ必要がある。"),
				GameUiActionKind::MoonhornAccordBond, role.enabled, role.roleId });
		}
		return options;
	}
	for (const IsekaiSandboxMoonhornChoiceFeedback& choice : accord.choices) {
		const std::string choiceName = choice.actionId == "soothe"
			? text("压低呼吸", "LOWER YOUR BREATH", "呼吸を落ち着ける")
			: choice.actionId == "observe"
			? text("让它读路", "LET IT READ THE ROUTE", "道を読ませる")
			: text("共同跨越", "CROSS AS ONE", "共に越える");
		options.push_back({ choiceName,
			choice.enabled ? std::string{} : text(
				"先把月角兽带到高亮的下一处野外刺激点，再一起作出反应。",
				"Guide the moonhorn to the highlighted next stimulus before responding together.",
				"月角獣を強調表示された次の刺激地点へ導いてから、一緒に反応する。"),
			GameUiActionKind::MoonhornAccordRespond, choice.enabled, choice.actionId });
	}
	options.push_back({ text("撤回避难窝", "WITHDRAW TO REFUGE", "避難所へ撤回"), {},
		GameUiActionKind::MoonhornAccordWithdraw, true, "withdraw" });
	return options;
}

std::vector<GameUiSystem::NoticeBoardOption> GameUiSystem::BuildRelicAssayOptions(
	const GameUiFocusContext& focus) const {
	const auto text = [&](const char* zh, const char* en, const char* ja) -> std::string {
		return mLanguage == GameUiLanguage::English ? std::string(en) :
			(mLanguage == GameUiLanguage::Japanese ? std::string(ja) : std::string(zh));
	};
	const IsekaiSandboxRelicAssayFeedback relic = BuildIsekaiSandboxRelicAssayFeedback();
	if (relic.completed) {
		return { {
			text("拆解已鉴定路刃", "DISMANTLE THE ASSAYED ROADBLADE", "鑑定済み路刃を分解"),
			relic.itemSalvaged
				? text("已拆解；永久鉴定记录仍留在账册。", "Already dismantled. The permanent assay remains in the ledger.",
					"分解済み。永久鑑定の記録は台帳に残る。")
				: text("永久操作：返还 1 份怪物材料，不会再发放核心。",
					"Permanent: returns 1 monster material and does not issue another core.",
					"永久操作：怪物素材1個を返却し、新たな核は発行しない。"),
			GameUiActionKind::RelicAssaySalvage,
			!relic.itemSalvaged,
			"salvage"
		} };
	}
	const bool coreReady = relic.coreHeld && !relic.trialActive;
	const bool atIronford = focus.relicAssayContactId == "ironford_skyforge";
	const bool atMoonleaf = focus.relicAssayContactId == "greenfall_apothecary";
	const bool atAltar = focus.relicAssayContactId == "old_ruins_duty_altar";
	return {
		{ text("铁炉誓约打磨", "IRONFORD OATH-GROUND", "鉄炉の誓約研磨"),
			!atIronford ? text("前往铁炉城实体天炉合作社。", "Travel to the physical Ironford Skyforge Cooperative.",
				"鉄炉城の実在するスカイフォージ協同組合へ向かう。")
				: relic.playerGold < 18 || relic.monsterMaterials < 2
				? text("需要 18 金币和 2 份怪物材料。", "Needs 18 gold and 2 monster materials.",
					"18ゴールドと怪物素材2個が必要。") : std::string{},
			GameUiActionKind::RelicAssayResolve,
			coreReady && atIronford && relic.playerGold >= 18 && relic.monsterMaterials >= 2,
			"ironford_stable", 0, 18 },
		{ text("月叶回响鉴定", "MOONLEAF ECHO ASSAY", "月葉の残響鑑定"),
			!atMoonleaf ? text("前往绿瀑镇实体月叶药房。", "Travel to the physical Greenfall Moonleaf Apothecary.",
				"グリーンフォールの実在する月葉薬房へ向かう。")
				: relic.playerHerbs < 2 || relic.slimeGel < 1
				? text("需要 2 份野生草药和 1 份史莱姆胶。", "Needs 2 wild herbs and 1 slime gel.",
					"野草2個とスライムゲル1個が必要。") : std::string{},
			GameUiActionKind::RelicAssayResolve,
			coreReady && atMoonleaf && relic.playerHerbs >= 2 && relic.slimeGel >= 1,
			"moonleaf_echo" },
		{ text("旧遗迹实战证明", "OLD RUINS FIELD PROOF", "旧遺跡の実戦証明"),
			!atAltar ? text("返回旧遗迹实体维护祭坛。", "Return to the physical Old Ruins maintenance altar.",
				"旧遺跡の実在する保守祭壇へ戻る。")
				: text("绑定是永久承诺：休息、倒下或卸装都会产出较弱的伤痕版本。",
					"Binding is permanent: rest, defeat, or unequip produces the weaker scarred result.",
					"拘束は永久の誓約。休息・敗北・装備解除で弱い傷痕版になる。"),
			GameUiActionKind::RelicAssayResolve,
			coreReady && atAltar,
			"old_ruins_trial" }
	};
}

std::vector<GameUiSystem::NoticeBoardOption> GameUiSystem::BuildCompanionFieldAccordOptions() const {
	const auto text = [&](const char* zh, const char* en, const char* ja) -> std::string {
		return mLanguage == GameUiLanguage::English ? std::string(en) :
			(mLanguage == GameUiLanguage::Japanese ? std::string(ja) : std::string(zh));
	};
	const IsekaiSandboxCompanionFieldAccordFeedback accord =
		BuildIsekaiSandboxCompanionFieldAccordFeedback();
	if (accord.certified) {
		return { {
			text("带着约定回到旅途", "RETURN TO THE ROAD WITH THE ACCORD", "協定と共に旅へ戻る"),
			text("妮娅会长期遵守这项职责，并保留对应装备与战斗习惯。",
				"Nia keeps this duty, its equipment, and its combat style as her standing order.",
				"ニアはこの役割を常設命令とし、装備と戦い方も維持する。"),
			GameUiActionKind::None, true, "close_field_accord"
		} };
	}
	if (accord.active) {
		std::vector<NoticeBoardOption> options;
		options.push_back({
			accord.readyToCertify
				? text("在营火边认证职责", "CERTIFY THE DUTY AT THE CAMPFIRE", "焚き火で役割を認定")
				: text("实战证据尚未完成", "FIELD PROOF IS NOT COMPLETE", "実戦証明は未完了"),
			accord.readyToCertify
				? text("认证后职责永久生效，羁绊 +2，并获得领导与生存成长。",
					"Certification makes the duty persistent, grants bond +2, and records Leadership and Survival growth.",
					"認定後は役割が永続し、絆+2、統率と生存の成長を得る。")
				: text("与敌人并肩作战后，才可回到营火旁认证职责。",
					"Fight beside Nia against an enemy, then return to the campfire to certify the duty.",
					"ニアと敵に立ち向かい、その後焚き火へ戻って役割を認定する。"),
			accord.readyToCertify ? GameUiActionKind::CompanionFieldAccordCertify : GameUiActionKind::None,
			accord.readyToCertify, "certify" });
		options.push_back({
			text("撤销本次试行", "WITHDRAW THIS FIELD TRIAL", "今回の試行を撤回"),
			text("返回选择职责；已经投入的训练物资不会退还。",
				"Return to duty selection. Committed training supplies are not refunded.",
				"役割選択へ戻る。投入済みの訓練物資は返却されない。"),
			GameUiActionKind::CompanionFieldAccordWithdraw, true, "withdraw" });
		return options;
	}
	std::vector<NoticeBoardOption> options;
	for (const IsekaiSandboxCompanionFieldRoleCardFeedback& role : accord.roles) {
		std::string title;
		std::string detail;
		if (role.role == IsekaiSandboxCompanionFieldRole::Roadguard) {
			title = text("守路搭档", "ROADGUARD PARTNER", "街道護衛の相棒");
			detail = role.canChoose
				? text("消耗 1 份拼补护符包；盾装、110 生命、贴身站位。",
					"Spend 1 Ward Kit; shield kit, 110 health, close formation.",
					"補修護符キット1個。盾装備、体力110、近接隊形。")
				: text("需要任一行囊中有 1 份拼补护符包。",
					"Needs 1 Patchwork Ward Kit in either travel pack.",
					"どちらかの旅袋に補修護符キット1個が必要。");
		}
		else if (role.role == IsekaiSandboxCompanionFieldRole::Trailstriker) {
			title = text("月径突袭手", "MOONPATH TRAILSTRIKER", "月径の急襲手");
			detail = text("不消耗物品；轻装 76 生命、22 米追敌、快速 13 伤害攻击。",
				"No item cost; light 76 health, 22m pursuit, fast 13-damage strikes.",
				"物資不要。軽装で体力76、22m追撃、高速13ダメージ。");
		}
		else {
			title = text("行路救护员", "FIELD MEDIC", "旅路の衛生兵");
			detail = role.canChoose
				? text("消耗 1 瓶舒缓药剂；半血危机自动消耗草药恢复 26。",
					"Spend 1 Soothing Tonic; low-health triage spends an herb to heal 26.",
					"鎮静薬1本。低体力時に薬草を消費し26回復。")
				: text("需要任一行囊中有 1 瓶绿瀑镇舒缓药剂。",
					"Needs 1 Greenfall Soothing Tonic in either travel pack.",
					"どちらかの旅袋にグリーンフォール鎮静薬1本が必要。");
		}
		options.push_back({ title, detail,
			role.canChoose ? GameUiActionKind::CompanionFieldAccordChoose : GameUiActionKind::None,
			role.canChoose, role.roleId });
	}
	return options;
}

std::vector<GameUiSystem::NoticeBoardOption> GameUiSystem::BuildNoticeBoardOptions(
	const IsekaiSandboxQuestBoardFeedback& board,
	const GameUiFocusContext& focus) const {
	std::vector<NoticeBoardOption> options;
	const bool ironfordBoard = board.boardId == "ironford_guild_board";
	const bool sunmarketBoard = board.boardId == "sunmarket_contract_board";
	const bool sunglassBoard = board.boardId == "sunglass_compact_board";
	const bool greenfallBoard = !ironfordBoard && !sunmarketBoard && !sunglassBoard;
	if (greenfallBoard) {
		if (const IsekaiSandboxQuestEntryFeedback* mainline =
			FindQuestEntry(board, "greenfall_first_steps")) {
			if (!mainline->completed) {
				if (mainline->readyToReport) {
					options.push_back({ RequestOptionText(*mainline, "FILE THE HERO'S FIRST INVOICE"),
						mainline->rewardLine,
						GameUiActionKind::NoticeBoardCompleteGreenfallFirstSteps, true, mainline->questId });
				}
				else if (mainline->canAccept) {
					options.push_back({ RequestOptionText(*mainline, "ACCEPT PROLOGUE: THE HERO'S FIRST INVOICE"),
						mainline->feedbackText,
						GameUiActionKind::NoticeBoardAcceptGreenfallFirstSteps, true, mainline->questId });
				}
				else {
					options.push_back({ RequestOptionText(*mainline, "PROLOGUE: THE HERO'S FIRST INVOICE"),
						mainline->objectiveText,
						GameUiActionKind::None, false, mainline->questId });
				}
				// During the prologue the board is a narrative instrument, not a catalog.
				// Advanced contracts return after the first invoice is filed.
				return options;
			}
		}
	}
	const IsekaiSandboxSettlementTradeFeedback freight =
		BuildIsekaiSandboxSettlementTradeFeedback(board.boardId, 0.0);
	if (freight.visible) {
		if (freight.active) {
			const std::string label = freight.canDeliver
				? "DELIVER " + std::to_string(freight.cargoUnits) + " " + freight.productName
				: "FREIGHT TO " + freight.destinationName + " - " + freight.stateLabel;
			options.push_back({ label, freight.canDeliver ? std::string{} : freight.objectiveText,
				freight.canDeliver ? GameUiActionKind::NoticeBoardDeliverSettlementFreight : GameUiActionKind::None,
				freight.canDeliver, freight.contractId });
		}
		else if (freight.canAccept) {
			options.push_back({ "FREIGHT: " + freight.productName + " TO " + freight.destinationName,
				freight.rewardLine, GameUiActionKind::NoticeBoardAcceptSettlementFreight, true, freight.contractId });
		}
		else {
			options.push_back({ "SETTLEMENT FREIGHT - " + freight.stateLabel, freight.objectiveText,
				GameUiActionKind::None, false, freight.contractId });
		}
	}
	if (greenfallBoard || sunmarketBoard) {
		const IsekaiSandboxFactionAgencyFeedback agency = BuildIsekaiSandboxFactionAgencyFeedback();
		if (agency.visible) {
			const auto agencyText = [&](const std::string& english) {
				return LocalizeGameUiRuntimeText(english, mLanguage);
			};
			const std::string agencyProgress = agency.active
				? agencyText("TIME") + " " + std::to_string(agency.secondsRemaining) + "s | " +
					agencyText("CONVOY") + " " + std::to_string(static_cast<int>(std::round(agency.convoyProgress * 100.0f))) + "% | " +
					agencyText("INSPECTORS") + " " + std::to_string(static_cast<int>(std::round(agency.inspectorsProgress * 100.0f))) + "% | " +
					agencyText("FORCES") + " " + agencyText("CONVOY") + " " + std::to_string(agency.convoyMemberCount) + " / " +
					agencyText("INSPECTORS") + " " + std::to_string(agency.inspectorsMemberCount) + " / " +
					agencyText("RAIDERS") + " " + std::to_string(agency.raidersMemberCount) + " | " +
					agencyText(agency.adaptationLine)
				: agencyText("The last road dispute permanently changed faction relations, settlement supply, and route safety.") +
					" " + agencyText(agency.adaptationLine);
			options.push_back({ agencyText("GLASSGRAIN BORDER RUN") + " - " + agencyText(agency.stateLabel),
				agencyProgress,
				GameUiActionKind::None, false, "greenfall_sunmarket_glassgrain_dispute" });
			if (agency.awaitingPlayerChoice) {
				options.push_back({ agencyText("ESCORT TRADE - PROTECT THE MOVING CONVOY"),
					agencyText("Stay close for 12 seconds and defeat the Freeblades. Improves trade, supply, and road safety."),
					GameUiActionKind::FactionAgencyEscortTrade, true,
					"greenfall_sunmarket_glassgrain_dispute" });
				options.push_back({ agencyText("ENFORCE SEIZURE - INTERCEPT THE CONVOY"),
					agencyText("Win a real road battle before arrival. Raises Solkara security but damages Greenfall supply and bilateral standing."),
					GameUiActionKind::FactionAgencyEnforceSeizure, true,
					"greenfall_sunmarket_glassgrain_dispute" });
				const bool brokerAffordable = IsekaiSandboxPlayerGold() >= agency.brokerGoldCost;
				options.push_back({ agencyText("BROKER REROUTE") + " - " + std::to_string(agency.brokerGoldCost) + "G",
					brokerAffordable
						? agencyText("Talk to both moving parties before contact, then keep the convoy alive on the longer bypass.")
						: agencyText("The two charter houses require a 16 gold performance bond."),
					brokerAffordable ? GameUiActionKind::FactionAgencyBrokerReroute : GameUiActionKind::None,
					brokerAffordable, "greenfall_sunmarket_glassgrain_dispute", 0, agency.brokerGoldCost });
			}
		}
	}
	if (greenfallBoard) if (const IsekaiSandboxQuestEntryFeedback* herb = FindQuestEntry(board, "greenfall_herb_supply_request")) {
		if (herb->canAccept) {
			options.push_back({ RequestOptionText(*herb, "Herb Supply Request"), "", GameUiActionKind::NoticeBoardAcceptHerbQuest, true, herb->questId });
		}
		else {
			options.push_back({ RequestOptionText(*herb, "Herb Supply Request"), HerbRequestDisabledFeedback(*herb), GameUiActionKind::None, false, herb->questId });
		}
	}
	if (!sunmarketBoard) if (const IsekaiSandboxQuestEntryFeedback* oldRuins = FindQuestEntry(board, "old_ruins_relic_report")) {
		if (oldRuins->readyToReport) {
			options.push_back({ RequestOptionText(*oldRuins, "Old Ruins Relic Report"), "", GameUiActionKind::NoticeBoardReportOldRuinsRelic, true, oldRuins->questId });
		}
		else if (oldRuins->canAccept) {
			options.push_back({ RequestOptionText(*oldRuins, "Old Ruins Relic Report"), "", GameUiActionKind::NoticeBoardAcceptOldRuinsQuest, true, oldRuins->questId });
		}
		else {
			options.push_back({ RequestOptionText(*oldRuins, "Old Ruins Relic Report"), OldRuinsDisabledFeedback(*oldRuins), GameUiActionKind::None, false, oldRuins->questId });
		}
	}
	if (!ironfordBoard) if (const IsekaiSandboxQuestEntryFeedback* hunt = FindQuestEntry(board, "wild_forest_bandit_hunt")) {
		if (hunt->readyToReport) {
			options.push_back({ RequestOptionText(*hunt, "Wild Forest Bandit Hunt"), "", GameUiActionKind::NoticeBoardReportWildBanditHunt, true, hunt->questId });
		}
		else if (hunt->canAccept) {
			options.push_back({ RequestOptionText(*hunt, "Wild Forest Bandit Hunt"), "", GameUiActionKind::NoticeBoardAcceptWildBanditHunt, true, hunt->questId });
		}
		else {
			options.push_back({ RequestOptionText(*hunt, "Wild Forest Bandit Hunt"), WildBanditHuntDisabledFeedback(*hunt), GameUiActionKind::None, false, hunt->questId });
		}
	}
	if (const IsekaiSandboxQuestEntryFeedback* regional = FindQuestEntry(board, "greenfall_regional_guild_contract")) {
		if (regional->readyToReport) {
			options.push_back({ RequestOptionText(*regional, "Regional Guild Contract"), "", GameUiActionKind::NoticeBoardReportRegionalContract, true, regional->questId });
		}
		else if (regional->canAccept) {
			options.push_back({ RequestOptionText(*regional, "Regional Guild Contract"), "", GameUiActionKind::NoticeBoardAcceptRegionalContract, true, regional->questId });
		}
		else {
			options.push_back({ RequestOptionText(*regional, "Regional Guild Contract"), regional->disabledFeedback, GameUiActionKind::None, false, regional->questId });
		}
	}
	for (const IsekaiSandboxQuestEntryFeedback& regional : board.entries) {
		if (regional.questId == "greenfall_regional_guild_contract" ||
			regional.questId.rfind("regional_guild_contract_", 0) != 0) {
			continue;
		}
		if (regional.sourceBoardId != board.boardId) {
			continue;
		}
		if (regional.readyToReport) {
			options.push_back({ RequestOptionText(regional, "Regional Guild Contract"), "", GameUiActionKind::NoticeBoardReportRegionalContract, true, regional.questId });
		}
		else if (regional.canAccept) {
			options.push_back({ RequestOptionText(regional, "Regional Guild Contract"), "", GameUiActionKind::NoticeBoardAcceptRegionalContract, true, regional.questId });
		}
		else {
			options.push_back({ RequestOptionText(regional, "Regional Guild Contract"), regional.disabledFeedback, GameUiActionKind::None, false, regional.questId });
		}
	}
	for (const IsekaiSandboxQuestEntryFeedback& entry : board.entries) {
		if (entry.questId.rfind("profession_commission_", 0) != 0) continue;
		if (entry.readyToReport) {
			options.push_back({ RequestOptionText(entry, "Profession Commission"), "",
				GameUiActionKind::NoticeBoardReportProfessionContract, true, entry.questId });
		}
		else if (entry.canAccept) {
			options.push_back({ RequestOptionText(entry, "Profession Commission"), "",
				GameUiActionKind::NoticeBoardAcceptProfessionContract, true, entry.questId });
		}
		else {
			options.push_back({ RequestOptionText(entry, "Profession Commission"), entry.objectiveText,
				GameUiActionKind::None, false, entry.questId });
		}
	}
	if (const IsekaiSandboxQuestEntryFeedback* expedition = FindQuestEntry(board, "ironford_frontier_expedition")) {
		if (expedition->readyToReport) {
			options.push_back({ RequestOptionText(*expedition, "Frontier Expedition"), "", GameUiActionKind::NoticeBoardReportFrontierExpedition, true, expedition->questId });
		}
		else if (expedition->canAccept) {
			options.push_back({ RequestOptionText(*expedition, "Frontier Expedition"), "", GameUiActionKind::NoticeBoardAcceptFrontierExpedition, true, expedition->questId });
		}
		else {
			options.push_back({ RequestOptionText(*expedition, "Frontier Expedition"), expedition->disabledFeedback, GameUiActionKind::None, false, expedition->questId });
		}
	}
	if (const IsekaiSandboxQuestEntryFeedback* calamity = FindQuestEntry(board, "ironford_crimson_moon_calamity")) {
		const IsekaiSandboxCrimsonMoonFeedback crimsonMoon = BuildIsekaiSandboxCrimsonMoonFeedback();
		if (calamity->readyToReport) {
			options.push_back({ RequestOptionText(*calamity, "Crimson Moon Calamity"), "", GameUiActionKind::NoticeBoardClaimCrimsonMoonVictory, true, calamity->questId });
		}
		else if (calamity->canAccept) {
			options.push_back({ RequestOptionText(*calamity, "Crimson Moon Calamity"), "", GameUiActionKind::NoticeBoardAcceptCrimsonMoon, true, calamity->questId });
		}
		else {
			options.push_back({ RequestOptionText(*calamity, "Crimson Moon Calamity"), calamity->objectiveText, GameUiActionKind::None, false, calamity->questId });
		}
		if (crimsonMoon.active && crimsonMoon.wave == 0 && !crimsonMoon.scoutsFunded) {
			options.push_back({ "FUND FRONTIER SCOUTS - 18 GOLD", "REVEALS AND WEAKENS CALAMITY HOSTS.", GameUiActionKind::NoticeBoardFundCrimsonMoonScouts, true, calamity->questId });
		}
		if (crimsonMoon.active && crimsonMoon.wave == 0 && !crimsonMoon.defenseSupplied) {
			options.push_back({ "SUPPLY ASHEN RIDGE DEFENSE - 24 GOLD", "RAISES DEFENSE INTEGRITY; ARCANE WORKSHOPS ADD WARD POWER.", GameUiActionKind::NoticeBoardSupplyCrimsonMoonDefense, true, calamity->questId });
		}
	}
	if (const IsekaiSandboxQuestEntryFeedback* campaign = FindQuestEntry(board, "ironford_frontier_stronghold_campaign")) {
		options.push_back({
			RequestOptionText(*campaign, "Frontier Stronghold Campaign"),
			campaign->objectiveText,
			GameUiActionKind::None,
			false,
			campaign->questId });
	}
	if (greenfallBoard || ironfordBoard || sunmarketBoard || sunglassBoard) {
		if (sunglassBoard) {
			const IsekaiSandboxSunglassCompactFeedback compact =
				BuildIsekaiSandboxSunglassCompactFeedback(0.0);
			options.push_back({ Localize(GameUiTextId::SunglassCompactPrefix) + compact.stateLabel,
				compact.progressLine + " | " + compact.objectiveText,
				GameUiActionKind::None, false, "sunglass_compact" });
			if (compact.personalEventPending) {
				options.push_back({ compact.eventTitle, compact.eventText,
					GameUiActionKind::None, false, "sunglass_compact_event", 0, 0, compact.eventMemberId });
				const bool oathAffordable = IsekaiSandboxPlayerGold() >= 12;
				options.push_back({ Localize(GameUiTextId::SunglassOathLabel),
					oathAffordable ? Localize(GameUiTextId::SunglassOathDescription) :
					Localize(GameUiTextId::SunglassOathInsufficientGold),
					oathAffordable ? GameUiActionKind::SunglassResolveEventByOath : GameUiActionKind::None,
					oathAffordable, "sunglass_compact_oath", 0, 12, compact.eventMemberId });
				options.push_back({ Localize(GameUiTextId::SunglassMercyLabel),
					Localize(GameUiTextId::SunglassMercyDescription),
					GameUiActionKind::SunglassResolveEventByMercy, true,
					"sunglass_compact_mercy", 0, 0, compact.eventMemberId });
			}
			else if (compact.readyToReport) {
				options.push_back({ Localize(GameUiTextId::SunglassReportPrefix) + compact.contractName, compact.rewardLine,
					GameUiActionKind::SunglassReportCharter, true, "sunglass_compact_report" });
			}
			else if (!compact.active) {
				options.push_back({ Localize(GameUiTextId::SunglassAcceptCouncil),
					Localize(GameUiTextId::SunglassAcceptCouncilDescription),
					compact.unlocked ? GameUiActionKind::SunglassAcceptCouncilCharter : GameUiActionKind::None,
					compact.unlocked, "sunglass_council_charter" });
				options.push_back({ Localize(GameUiTextId::SunglassAcceptCaravan),
					Localize(GameUiTextId::SunglassAcceptCaravanDescription),
					compact.unlocked ? GameUiActionKind::SunglassAcceptCaravanCharter : GameUiActionKind::None,
					compact.unlocked, "sunglass_caravan_charter" });
			}
		}
		if (!sunglassBoard) {
		const IsekaiSandboxGuildHomecomingFeedback homecoming =
			BuildIsekaiSandboxGuildHomecomingFeedback(board.boardId, 0.0);
		if (homecoming.visible) {
			if (homecoming.canReport) {
				options.push_back({ "REPORT: " + homecoming.title, homecoming.rewardLine,
					GameUiActionKind::GuildReportHomecoming, true, board.boardId, 0, 0, homecoming.memberId });
			}
			else if (homecoming.canLead) {
				options.push_back({ "LEAD: " + homecoming.title,
					homecoming.objectiveText + " Reward: " + homecoming.rewardLine,
					GameUiActionKind::GuildLeadHomecoming, true, board.boardId, 0, 0, homecoming.memberId });
			}
			else {
				options.push_back({ "HOMECOMING: " + homecoming.title + " - " + homecoming.stateLabel,
					homecoming.disabledFeedback.empty() ? homecoming.objectiveText : homecoming.disabledFeedback,
					GameUiActionKind::None, false, board.boardId, 0, 0, homecoming.memberId });
			}
		}
		const IsekaiSandboxGuildLegacyRequestFeedback legacy =
			BuildIsekaiSandboxGuildLegacyRequestFeedback(board.boardId, 0.0);
		if (legacy.visible && (legacy.memberId != 0 || legacy.active)) {
			if (legacy.canReport) {
				options.push_back({ "REPORT LEGACY: " + legacy.title, legacy.rewardLine,
					GameUiActionKind::GuildReportLegacyRequest, true, board.boardId, 0, 0, legacy.memberId });
			}
			else if (legacy.canLead) {
				options.push_back({ "LEAD LEGACY: " + legacy.title,
					legacy.objectiveText + " Reward: " + legacy.rewardLine,
					GameUiActionKind::GuildLeadLegacyRequest, true, board.boardId, 0, 0, legacy.memberId });
			}
			else {
				options.push_back({ "LEGACY: " + legacy.title + " - " + legacy.stateLabel,
					legacy.disabledFeedback.empty() ? legacy.objectiveText : legacy.disabledFeedback,
					GameUiActionKind::None, false, board.boardId, 0, 0, legacy.memberId });
			}
		}
		}
		const IsekaiSandboxGuildRecruitmentMarketFeedback market =
			BuildIsekaiSandboxGuildRecruitmentMarketFeedback(board.boardId, 0.0);
		if (market.visible) {
			options.push_back({ "MEET " + std::to_string(market.candidates.size()) + " LOCAL APPLICANTS AT RECEPTION",
				market.cultureLine + " The board introduces candidates; contracts are signed face to face inside the guild.",
				GameUiActionKind::None, false, "guild_recruitment_reception_lead" });
		}
	}
	if (ironfordBoard) {
		const IsekaiSandboxGuildCompanyFeedback company = BuildIsekaiSandboxGuildCompanyFeedback(0.0);
		if (!company.chartered) {
			const bool canCharter = company.unlocked && IsekaiSandboxPlayerGold() >= 32;
			options.push_back({ "CHARTER LANTERN COMPANY - 32G",
				!company.unlocked ? company.objectiveText : canCharter ? company.objectiveText : "THE COMPANY CHARTER REQUIRES 32 GOLD.",
				canCharter ? GameUiActionKind::GuildCharterCompany : GameUiActionKind::None,
				canCharter, "lantern_company" });
		}
		else {
			options.push_back({ company.companyName + " - " + company.rankName + " - " + company.stateLabel,
				company.compositionLine + " | Wounded " + std::to_string(company.woundedMembers) +
				" | Fatigue " + std::to_string(company.fatigue) + " | Renown " + std::to_string(company.renown) +
				" | " + company.homecomingLine + " | " + company.legacyRequestLine + " | " + company.relationshipSynergyLine,
				GameUiActionKind::None, false, "lantern_company" });
			for (const IsekaiSandboxGuildMemberFeedback& member : company.members) {
				const bool canMentor = !company.active && !company.readyToReport && !company.campEventPending &&
					!member.wounded && !member.fallen && !member.departed && IsekaiSandboxPlayerGold() >= 8;
				options.push_back({ (canMentor ? "MENTOR " : "") + member.name + " - L" + std::to_string(member.level) + " " + member.roleName +
					" - " + member.statusLabel,
					member.traitName + " | " + member.effectLine + " | Expeditions " +
					std::to_string(member.expeditions) + " | Victories " + std::to_string(member.victories) +
					" | Bond " + std::to_string(member.bond) + " | Training " + std::to_string(member.trainingMarks) +
					(member.relationshipPartnerId != 0 ? " | " + member.relationshipName + " " +
						member.relationshipPartnerName + " " + std::to_string(member.relationshipScore) : std::string{}) +
					" | Homecomings " + std::to_string(member.homecomingCompletions) +
					(canMentor ? " | 8G / 24 campaign seconds" : ""),
					canMentor ? GameUiActionKind::GuildCampMentorMember : GameUiActionKind::None,
					canMentor, "guild_member_" + std::to_string(member.memberId), 0, 0, member.memberId });
			}
			if (company.campEventPending) {
				options.push_back({ company.campEventTitle, company.campEventText,
					GameUiActionKind::None, false, "guild_camp_event" });
				const bool boldAffordable = company.campBoldChoiceLabel.find("18G") == std::string::npos ||
					IsekaiSandboxPlayerGold() >= 18;
				options.push_back({ company.campBoldChoiceLabel,
					boldAffordable ? company.campBoldChoiceEffect : "THE COMPANY TREASURY NEEDS 18 GOLD FOR THIS CHOICE.",
					boldAffordable ? GameUiActionKind::GuildCampEventBoldChoice : GameUiActionKind::None,
					boldAffordable, "guild_camp_event_bold", 0, 0, company.campEventMemberId });
				options.push_back({ company.campCarefulChoiceLabel, company.campCarefulChoiceEffect,
					GameUiActionKind::GuildCampEventCarefulChoice, true,
					"guild_camp_event_careful", 0, 0, company.campEventMemberId });
			}
			if (company.readyToReport && !company.homecomingActive) {
				options.push_back({ std::string(company.succeeded ? "REPORT EXPEDITION VICTORY" : "REPORT EXPEDITION SETBACK"),
					company.rewardLine, GameUiActionKind::GuildReportExpedition, true, company.expeditionId });
			}
			else if (!company.active && !company.campEventPending) {
				const bool canDrill = company.availableMembers > 0;
				const bool needsRecovery = company.woundedMembers > 0 || company.fatigue > 0;
				options.push_back({ "CAMP: FIELD DRILL - 24 CAMPAIGN SECONDS",
					canDrill ? "ALL UNWOUNDED MEMBERS GAIN EXPERIENCE AND TRAINING; COMPANY FATIGUE RISES." :
					"NO UNWOUNDED MEMBERS CAN TRAIN.",
					canDrill ? GameUiActionKind::GuildCampFieldDrill : GameUiActionKind::None, canDrill, "guild_camp_drill" });
				const bool canRecover = needsRecovery && IsekaiSandboxPlayerGold() >= 12;
				options.push_back({ "CAMP: SHRINE RECOVERY LEAVE - 12G / 48 SECONDS",
					!needsRecovery ? "THE COMPANY IS ALREADY FULLY RESTED." : canRecover ?
					"HEALS TWO INJURY LEVELS, GREATLY REDUCES FATIGUE, AND IMPROVES BONDS." :
					"THE COMPANY TREASURY NEEDS 12 GOLD.",
					canRecover ? GameUiActionKind::GuildCampRecoveryLeave : GameUiActionKind::None, canRecover, "guild_camp_recovery" });
				const bool canFeast = company.totalMembers > 0 && IsekaiSandboxPlayerGold() >= 10;
				options.push_back({ "CAMP: SHARED GUILD TABLE - 10G / 18 SECONDS",
					canFeast ? "EVERY ACTIVE MEMBER GAINS BOND; COMPANY FATIGUE FALLS." :
					"THE COMPANY TREASURY NEEDS 10 GOLD.",
					canFeast ? GameUiActionKind::GuildCampSharedTable : GameUiActionKind::None, canFeast, "guild_camp_table" });
				for (const IsekaiSandboxSettlementIndustryFeedback& industry : BuildIsekaiSandboxSettlementIndustryFeedback()) {
					GameUiActionKind preparationAction = GameUiActionKind::None;
					bool alreadyPrepared = false;
					std::string effect;
					if (industry.industryId == "greenfall_apothecary") {
						preparationAction = GameUiActionKind::GuildPrepareMoonwellElixir;
						alreadyPrepared = company.moonwellElixirs > 0;
						effect = "REDUCES RETURNING WOUNDS AND INJURY SEVERITY.";
					}
					else if (industry.industryId == "ironford_skyforge") {
						preparationAction = GameUiActionKind::GuildPrepareSkyIronFieldKit;
						alreadyPrepared = company.skyIronFieldKits > 0;
						effect = "REDUCES MISSION RISK AND PREVENTS ONE MISSION LOSS.";
					}
					else if (industry.industryId == "sunmarket_scaleweaver") {
						preparationAction = GameUiActionKind::GuildPrepareWyvernTrailCloak;
						alreadyPrepared = company.wyvernTrailCloaks > 0;
						effect = "REDUCES ROUTE RISK AND DEPARTURE FATIGUE.";
					}
					if (preparationAction == GameUiActionKind::None) continue;
					const bool available = !alreadyPrepared && industry.playerProductCount > 0;
					options.push_back({
						alreadyPrepared ? "PREPARED: " + industry.productName : "EQUIP " + industry.productName +
							" - OWNED " + std::to_string(industry.playerProductCount),
						alreadyPrepared ? effect : available ? effect : "COLLECT THIS ITEM FROM " + industry.displayName + " FIRST.",
						available ? preparationAction : GameUiActionKind::None, available, industry.industryId });
				}
				const bool dispatchReady = company.availableMembers >= 4;
				const std::string dispatchBlocked = dispatchReady ? std::string{} : company.objectiveText;
				options.push_back({ "DISPATCH: DUSKWOOD SHADOW CULL", dispatchBlocked,
					dispatchReady ? GameUiActionKind::GuildDispatchDuskwoodCull : GameUiActionKind::None,
					dispatchReady, "duskwood_shadow_cull" });
				options.push_back({ "DISPATCH: FROSTMERE SPIRIT RELIEF", dispatchBlocked,
					dispatchReady ? GameUiActionKind::GuildDispatchFrostmereRelief : GameUiActionKind::None,
					dispatchReady, "frostmere_spirit_relief" });
				options.push_back({ "DISPATCH: ASHEN LEYLINE SURVEY", dispatchBlocked,
					dispatchReady ? GameUiActionKind::GuildDispatchAshenLeySurvey : GameUiActionKind::None,
					dispatchReady, "ashen_leyline_survey" });
				options.push_back({ "DISPATCH: SUNGLASS CARAVAN CONCORD", dispatchBlocked,
					dispatchReady ? GameUiActionKind::GuildDispatchSunglassConcord : GameUiActionKind::None,
					dispatchReady, "sunglass_caravan_concord" });
				options.push_back({ "LEAD: DUSKWOOD SHADOW CULL",
					dispatchReady ? "ENTER A REAL ENCOUNTER WITH EVERY READY NAMED MEMBER; ACTUAL SURVIVAL, WOUNDS AND GROWTH ARE RECORDED." : dispatchBlocked,
					dispatchReady ? GameUiActionKind::GuildLeadDuskwoodCull : GameUiActionKind::None,
					dispatchReady, "lead_duskwood_shadow_cull" });
				options.push_back({ "LEAD: FROSTMERE SPIRIT RELIEF",
					dispatchReady ? "FIGHT BESIDE THE COMPANY AGAINST A MIXED SPIRIT PACK; PRIESTS SUPPORT THE FORMATION." : dispatchBlocked,
					dispatchReady ? GameUiActionKind::GuildLeadFrostmereRelief : GameUiActionKind::None,
					dispatchReady, "lead_frostmere_spirit_relief" });
				options.push_back({ "LEAD: ASHEN LEYLINE SURVEY",
					dispatchReady ? "FACE A LARGE LEYLINE WARBAND WITH THE FULL NAMED ROSTER; HIGHER FIELD BOUNTY, REAL CASUALTY RISK." : dispatchBlocked,
					dispatchReady ? GameUiActionKind::GuildLeadAshenLeySurvey : GameUiActionKind::None,
					dispatchReady, "lead_ashen_leyline_survey" });
				options.push_back({ "LEAD: SUNGLASS CARAVAN CONCORD",
					dispatchReady ? "ESCORT THE OASIS CONCORD AGAINST RED SCORPION REAVERS; NAMED SURVIVORS EARN THE STEPPE SEAL." : dispatchBlocked,
					dispatchReady ? GameUiActionKind::GuildLeadSunglassConcord : GameUiActionKind::None,
					dispatchReady, "lead_sunglass_caravan_concord" });
			}
		}
		const IsekaiSandboxFrontierProfession profession = IsekaiSandboxCurrentFrontierProfession();
		const bool professionTrainingUnlocked = GetIsekaiSandboxPlayerRpgProfile().confirmed;
		const int trainingCost = profession == IsekaiSandboxFrontierProfession::None ? 24 : 40;
		const bool trainingAffordable = professionTrainingUnlocked && IsekaiSandboxPlayerGold() >= trainingCost;
		const std::string trainingBlocked = !professionTrainingUnlocked
			? "SECURE AND REPORT THE FRONTIER EXPEDITION FIRST."
			: "NOT ENOUGH GOLD FOR GUILD TRAINING.";
		if (profession != IsekaiSandboxFrontierProfession::Prospector) {
			options.push_back({ "TRAIN PROSPECTOR LICENSE - " + std::to_string(trainingCost) + "G",
				trainingAffordable ? "EXTRACTS EXTRA SKY-IRON AND OPENS VAULT SHORTCUTS." : trainingBlocked,
				trainingAffordable ? GameUiActionKind::FrontierTrainProspector : GameUiActionKind::None,
				trainingAffordable, "prospector" });
		}
		if (profession != IsekaiSandboxFrontierProfession::FieldAlchemist) {
			options.push_back({ "TRAIN FIELD ALCHEMIST LICENSE - " + std::to_string(trainingCost) + "G",
				trainingAffordable ? "EXTRACTS EXTRA AETHER BLOOM AND OPENS FORGE SHORTCUTS." : trainingBlocked,
				trainingAffordable ? GameUiActionKind::FrontierTrainFieldAlchemist : GameUiActionKind::None,
				trainingAffordable, "field_alchemist" });
		}
		if (profession != IsekaiSandboxFrontierProfession::MonsterScholar) {
			options.push_back({ "TRAIN MONSTER SCHOLAR LICENSE - " + std::to_string(trainingCost) + "G",
				trainingAffordable ? "EXTRACTS EXTRA MONSTER PARTS AND OPENS BROOD SHORTCUTS." : trainingBlocked,
				trainingAffordable ? GameUiActionKind::FrontierTrainMonsterScholar : GameUiActionKind::None,
				trainingAffordable, "monster_scholar" });
		}
		int totalCargo = 0;
		for (const IsekaiSandboxFrontierResourceFeedback& resource : BuildIsekaiSandboxFrontierResourceFeedback()) {
			if (resource.siteId == "moonwell_aether_bloom" || resource.siteId == "windbreak_sky_iron" ||
				resource.siteId == "ashen_wyvern_molt") totalCargo += resource.cargo;
		}
		options.push_back({ totalCargo > 0 ? "DELIVER FRONTIER CARGO - " + std::to_string(totalCargo) + " UNITS" : "NO FRONTIER CARGO TO DELIVER",
			totalCargo > 0 ? "SELLS ASHEN FRONTIER CARGO AND RESTOCKS ITS LINKED HOLDINGS." : "GATHER AETHER BLOOM, SKY-IRON, OR WYVERN MOLTS FIRST.",
			totalCargo > 0 ? GameUiActionKind::FrontierDeliverCargo : GameUiActionKind::None,
			totalCargo > 0, "all_frontier_cargo" });
		for (const IsekaiSandboxFrontierStrongholdFeedback& stronghold : BuildIsekaiSandboxFrontierStrongholdFeedback()) {
			if (!stronghold.liberated) continue;
			const std::string strongholdName = LocalizeGameUiRuntimeText(stronghold.displayName, mLanguage);
			if (stronghold.canBuildFacility) {
				const bool affordable = IsekaiSandboxPlayerGold() >= stronghold.facilityBuildCost;
				const std::string blocked = affordable ? std::string{} : FormatGameUiRuntimeTemplate(
					"A FRONTIER FACILITY CHARTER REQUIRES {cost} GOLD.", mLanguage, {
						{ "{cost}", std::to_string(stronghold.facilityBuildCost) }
					});
				const auto buildOption = [&](const char* facilityName, GameUiActionKind actionKind) {
					options.push_back({ FormatGameUiRuntimeTemplate(
						"{stronghold} - BUILD {facility} - {cost}G", mLanguage, {
							{ "{stronghold}", strongholdName },
							{ "{facility}", LocalizeGameUiRuntimeText(facilityName, mLanguage) },
							{ "{cost}", std::to_string(stronghold.facilityBuildCost) }
						}), blocked,
						affordable ? actionKind : GameUiActionKind::None,
						affordable, stronghold.strongholdId });
				};
				buildOption("Trade Post", GameUiActionKind::StrongholdBuildTradePost);
				buildOption("Ranger Lodge", GameUiActionKind::StrongholdBuildRangerLodge);
				buildOption("Arcane Workshop", GameUiActionKind::StrongholdBuildArcaneWorkshop);
			}
			else if (stronghold.canUpgradeFacility) {
				const bool affordable = IsekaiSandboxPlayerGold() >= stronghold.facilityUpgradeCost;
				options.push_back({ FormatGameUiRuntimeTemplate(
					"{stronghold} - UPGRADE {facility} - {cost}G", mLanguage, {
						{ "{stronghold}", strongholdName },
						{ "{facility}", LocalizeGameUiRuntimeText(stronghold.facilityLabel, mLanguage) },
						{ "{cost}", std::to_string(stronghold.facilityUpgradeCost) }
					}),
					affordable ? std::string{} : LocalizeGameUiRuntimeText(
						"NOT ENOUGH GOLD FOR THIS FACILITY RANK-UP.", mLanguage),
					affordable ? GameUiActionKind::StrongholdUpgradeFacility : GameUiActionKind::None,
					affordable, stronghold.strongholdId });
			}
			if (stronghold.canSendSupplies) {
				const bool affordable = IsekaiSandboxPlayerGold() >= stronghold.supplyCost;
				options.push_back({ FormatGameUiRuntimeTemplate(
					"{stronghold} - SEND SUPPLY WAGON - {cost}G", mLanguage, {
						{ "{stronghold}", strongholdName },
						{ "{cost}", std::to_string(stronghold.supplyCost) }
					}), affordable ? std::string{} : FormatGameUiRuntimeTemplate(
						"A SUPPLY WAGON REQUIRES {cost} GOLD.", mLanguage, {
							{ "{cost}", std::to_string(stronghold.supplyCost) }
						}),
					affordable ? GameUiActionKind::StrongholdSendSupplies : GameUiActionKind::None,
					affordable, stronghold.strongholdId });
			}
			if (stronghold.canReinforceGarrison) {
				const bool affordable = IsekaiSandboxPlayerGold() >= stronghold.reinforcementCost;
				options.push_back({ FormatGameUiRuntimeTemplate(
					"{stronghold} - HIRE {guards} GUILD GUARDS - {cost}G", mLanguage, {
						{ "{stronghold}", strongholdName }, { "{guards}", "3" },
						{ "{cost}", std::to_string(stronghold.reinforcementCost) }
					}), affordable ? std::string{} : FormatGameUiRuntimeTemplate(
						"HIRING FRONTIER GUARDS REQUIRES {cost} GOLD.", mLanguage, {
							{ "{cost}", std::to_string(stronghold.reinforcementCost) }
						}),
					affordable ? GameUiActionKind::StrongholdReinforceGarrison : GameUiActionKind::None,
					affordable, stronghold.strongholdId });
			}
			if (stronghold.canCollectRevenue) {
				options.push_back({ FormatGameUiRuntimeTemplate(
					"{stronghold} - COLLECT {gold}G FRONTIER REVENUE", mLanguage, {
						{ "{stronghold}", strongholdName },
						{ "{gold}", std::to_string(stronghold.pendingRevenue) }
					}), "",
					GameUiActionKind::StrongholdCollectRevenue, true, stronghold.strongholdId });
			}
		}
		for (const IsekaiSandboxSettlementIndustryFeedback& industry : BuildIsekaiSandboxSettlementIndustryFeedback()) {
			options.push_back({ industry.displayName + " - " + industry.stateLabel,
				industry.effectLine + " | " + industry.objectiveText,
				GameUiActionKind::None, false, industry.industryId });
		}
		for (const IsekaiSandboxFrontierEcologyFeedback& ecology : BuildIsekaiSandboxFrontierEcologyFeedback(0.0)) {
			options.push_back({ ecology.regionName + " - " + ecology.stateLabel,
				ecology.effectLine, GameUiActionKind::None, false, ecology.ecologyId });
		}
	}
	options.push_back({ "CLOSE BOARD", "", GameUiActionKind::None, true });
	return options;
}

std::vector<GameUiSystem::NoticeBoardOption> GameUiSystem::BuildMerchantOptions(
	const IsekaiSandboxQuestBoardFeedback& board,
	const IsekaiSandboxInventoryFeedback& inventory,
	const GameUiFocusContext& focus) const {
	std::vector<NoticeBoardOption> options;
	if (focus.regionalService) {
		for (const IsekaiSandboxRegionalServiceFeedback& service :
			BuildIsekaiSandboxRegionalServiceFeedback(focus.regionalServiceTimeSeconds)) {
			if (service.facilityId != focus.regionalServiceId) continue;
			const std::string objective = LocalizeRegionalServiceObjective(service, mLanguage);
			const std::string effect = LocalizeRegionalServiceEffect(service, mLanguage);
			if (service.serviceKind == "rest") {
				options.push_back({ FormatGameUiRuntimeTemplate("REST LANTERN COMPANY - {cost} GOLD", mLanguage, {
						{ "{cost}", std::to_string(service.restGoldCost) }
					}),
					service.canRest ? effect : objective,
					service.canRest ? GameUiActionKind::RegionalServiceRestCompany : GameUiActionKind::None,
					service.canRest, service.facilityId, 0, service.restGoldCost });
			}
			else if (service.serviceKind == "ward") {
				options.push_back({ FormatGameUiRuntimeTemplate("FORTIFY REGIONAL WARD {ward}/3", mLanguage, {
						{ "{ward}", std::to_string(service.wardStrength) }
					}),
					service.canFortifyWard ? effect : objective,
					service.canFortifyWard ? GameUiActionKind::RegionalServiceFortifyWard : GameUiActionKind::None,
					service.canFortifyWard, service.facilityId });
			}
			else {
				options.push_back({ FormatGameUiRuntimeTemplate(
					"FUND LOCAL PATROL {patrol}/3 - {cost} GOLD", mLanguage, {
						{ "{patrol}", std::to_string(service.patrolStrength) },
						{ "{cost}", std::to_string(service.patrolGoldCost) }
					}),
					service.canFundPatrol ? effect : objective,
					service.canFundPatrol ? GameUiActionKind::RegionalServiceFundPatrol : GameUiActionKind::None,
					service.canFundPatrol, service.facilityId, 0, service.patrolGoldCost });
				options.push_back({ service.crisisActive
					? FormatGameUiRuntimeTemplate("COORDINATE: {crisis}", mLanguage, {
						{ "{crisis}", LocalizeGameUiRuntimeText(service.crisisName, mLanguage) }
					})
					: LocalizeGameUiRuntimeText("NO ACTIVE REGIONAL CRISIS", mLanguage),
					service.canResolveCrisis ? effect : objective,
					service.canResolveCrisis ? GameUiActionKind::RegionalServiceResolveCrisis : GameUiActionKind::None,
					service.canResolveCrisis, service.facilityId });
			}
			options.push_back({ LocalizeRegionalServiceState(service, mLanguage),
				effect + " " + objective, GameUiActionKind::None, false, service.facilityId });
			break;
		}
		options.push_back({ "CLOSE REGIONAL SERVICE", "", GameUiActionKind::None, true });
		return options;
	}
	if (focus.waystation) {
		const bool frontierRoadOpen = BuildIsekaiSandboxFrontierExpeditionFeedback().completed;
		bool duskwoodOpen = false;
		bool frostmereOpen = false;
		bool sunglassOpen = false;
		for (const IsekaiSandboxFrontierResourceFeedback& resource : BuildIsekaiSandboxFrontierResourceFeedback()) {
			if (resource.siteId == "duskwood_mooncap_spores") duskwoodOpen = resource.accessible;
			else if (resource.siteId == "frostmere_spirit_salt") frostmereOpen = resource.accessible;
			else if (resource.siteId == "sunglass_sunshard_sand") sunglassOpen = resource.accessible;
		}
		const int gold = IsekaiSandboxPlayerGold();
		options.push_back({ "TRAVEL TO GREENFALL - 4G", gold >= 4 ? "" : "NOT ENOUGH GOLD.",
			gold >= 4 ? GameUiActionKind::WaystationTravelGreenfall : GameUiActionKind::None, gold >= 4, "greenfall", 0, 4 });
		options.push_back({ "TRAVEL TO IRONFORD - 6G", gold >= 6 ? "" : "NOT ENOUGH GOLD.",
			gold >= 6 ? GameUiActionKind::WaystationTravelIronford : GameUiActionKind::None, gold >= 6, "ironford", 0, 6 });
		options.push_back({ "TRAVEL TO SUNMARKET - 7G", gold >= 7 ? "" : "NOT ENOUGH GOLD.",
			gold >= 7 ? GameUiActionKind::WaystationTravelSunmarket : GameUiActionKind::None, gold >= 7, "sunmarket", 0, 7 });
		const bool ashenAvailable = frontierRoadOpen && gold >= 12;
		options.push_back({ "TRAVEL TO ASHEN CAMP - 12G",
			!frontierRoadOpen ? "COMPLETE THE FRONTIER EXPEDITION FIRST." : gold < 12 ? "NOT ENOUGH GOLD." : "",
			ashenAvailable ? GameUiActionKind::WaystationTravelAshenCamp : GameUiActionKind::None,
			ashenAvailable, "ashen_camp", 0, 12 });
		const bool duskwoodAvailable = duskwoodOpen && gold >= 11;
		options.push_back({ "TRAVEL TO DUSKWOOD MANOR - 11G",
			!duskwoodOpen ? "EARN THE DUSKWOOD REGIONAL CHARTER FIRST." : gold < 11 ? "NOT ENOUGH GOLD." : "",
			duskwoodAvailable ? GameUiActionKind::WaystationTravelDuskwood : GameUiActionKind::None,
			duskwoodAvailable, "duskwood", 0, 11 });
		const bool frostmereAvailable = frostmereOpen && gold >= 12;
		options.push_back({ "TRAVEL TO FROSTMERE VILLAGE - 12G",
			!frostmereOpen ? "EARN THE FROSTMERE AURORA CHARTER FIRST." : gold < 12 ? "NOT ENOUGH GOLD." : "",
			frostmereAvailable ? GameUiActionKind::WaystationTravelFrostmere : GameUiActionKind::None,
			frostmereAvailable, "frostmere", 0, 12 });
		const bool sunglassAvailable = sunglassOpen && gold >= 15;
		options.push_back({ "TRAVEL TO SUNGLASS OASIS - 15G",
			!sunglassOpen ? "EARN THE SUNGLASS STEPPE SEAL FIRST." : gold < 15 ? "NOT ENOUGH GOLD." : "",
			sunglassAvailable ? GameUiActionKind::WaystationTravelSunglass : GameUiActionKind::None,
			sunglassAvailable, "sunglass", 0, 15 });
		options.push_back({ "CLOSE WAYSTATION", "", GameUiActionKind::None, true });
		return options;
	}
	if (focus.caravanOffice) {
		if (focus.escortAlreadyActive) {
			options.push_back({ "ESCORT ALREADY CONTRACTED", "ONLY ONE REGIONAL ESCORT MAY BE ACTIVE.", GameUiActionKind::None, false });
		}
		else if (focus.escortOfferAvailable) {
			const std::string label = FormatGameUiRuntimeTemplate("HIRE {leader} - {cost} GOLD", mLanguage, {
				{ "{leader}", LocalizeGameUiRuntimeText(focus.escortLeader, mLanguage) },
				{ "{cost}", std::to_string(focus.escortQuote) }
			});
			const std::string blocked = focus.escortAffordable
				? std::string{}
				: "NOT ENOUGH GOLD FOR THIS ESCORT CONTRACT.";
			options.push_back({ label, blocked, focus.escortAffordable ? GameUiActionKind::HireRegionalEscort : GameUiActionKind::None,
				focus.escortAffordable, {}, focus.escortPartyId, focus.escortQuote });
		}
		else {
			options.push_back({ "NO ESCORT COMPANY AVAILABLE", "WAIT FOR A GUARD OR ADVENTURER COMPANY TO REACH SUNMARKET.", GameUiActionKind::None, false });
		}
		options.push_back({ "CLOSE CARAVAN OFFICE", "", GameUiActionKind::None, true });
		return options;
	}
	const int commonMaterialCount =
		inventory.slimeGelCount +
		inventory.banditTokenCount +
		inventory.monsterMaterialCount;
	if (commonMaterialCount > 0) {
		options.push_back({
			"SELL COMMON MATERIALS",
			"",
			GameUiActionKind::MerchantSellCommonMaterials,
			true });
	}
	else {
		options.push_back({
			"NO COMMON MATERIALS",
			"DEFEAT SLIMES OR BANDITS, THEN RETURN TO SELL LOOT.",
			GameUiActionKind::None,
			false });
	}
	if (const IsekaiSandboxQuestEntryFeedback* herb = FindQuestEntry(board, "greenfall_herb_supply_request")) {
		if (herb->readyToTurnIn) {
			options.push_back({ "TURN IN HERB SUPPLY", "", GameUiActionKind::MerchantTurnInHerbQuest, true });
		}
		else if (herb->completed) {
			options.push_back({ "HERB SUPPLY: COMPLETED", "THIS REQUEST IS ALREADY COMPLETE.", GameUiActionKind::None, false });
		}
		else if (herb->accepted) {
			options.push_back({ "HERB SUPPLY: NEED HERBS", "GATHER 1 WILD HERB IN WILD FOREST.", GameUiActionKind::None, false });
		}
		else {
			options.push_back({ "NO DELIVERY READY", "CHECK THE NOTICE BOARD FOR LOCAL WORK.", GameUiActionKind::None, false });
		}
	}
	else {
		options.push_back({ "NO DELIVERY READY", "CHECK THE NOTICE BOARD FOR LOCAL WORK.", GameUiActionKind::None, false });
	}
	options.push_back({ "CLOSE MERCHANT", "", GameUiActionKind::None, true });
	return options;
}

std::vector<GameUiSystem::NoticeBoardOption> GameUiSystem::BuildDialogueOptions(
	const IsekaiSandboxQuestBoardFeedback& board,
	const GameUiFocusContext& focus) const {
	std::vector<NoticeBoardOption> options;
	if (focus.strategicEngagement) {
		const auto supportTitle = [&](const std::string& name, int members) {
			return FormatGameUiRuntimeTemplate(
				"SUPPORT {party} · {members}", mLanguage, {
					{ "{party}", LocalizeGameUiRuntimeText(name, mLanguage) },
					{ "{members}", std::to_string(members) }
				});
		};
		const auto supportDescription = [&](const std::string& relation) {
			return FormatGameUiRuntimeTemplate(
				"RELATION: {relation}. YOUR PARTY ENTERS THE BATTLE ON THIS SIDE.", mLanguage, {
					{ "{relation}", LocalizeGameUiRuntimeText(relation, mLanguage) }
				});
		};
		options.push_back({
			supportTitle(focus.strategicEngagementFocusedName, focus.strategicEngagementFocusedMembers),
			focus.strategicEngagementCanSupportFocused
				? supportDescription(focus.strategicEngagementFocusedRelation)
				: LocalizeGameUiRuntimeText(focus.strategicEngagementFocusedDisabledReason, mLanguage),
			GameUiActionKind::OverworldEngagementSupport,
			focus.strategicEngagementCanSupportFocused,
			std::to_string(focus.strategicEngagementFocusedPartyId) });
		options.push_back({
			supportTitle(focus.strategicEngagementOpponentName, focus.strategicEngagementOpponentMembers),
			focus.strategicEngagementCanSupportOpponent
				? supportDescription(focus.strategicEngagementOpponentRelation)
				: LocalizeGameUiRuntimeText(focus.strategicEngagementOpponentDisabledReason, mLanguage),
			GameUiActionKind::OverworldEngagementSupport,
			focus.strategicEngagementCanSupportOpponent,
			std::to_string(focus.strategicEngagementOpponentPartyId) });
		options.push_back({
			LocalizeGameUiRuntimeText("LEAVE THE BATTLE", mLanguage),
			LocalizeGameUiRuntimeText("BOTH PARTIES CONTINUE FIGHTING WITHOUT YOUR PARTY.", mLanguage),
			GameUiActionKind::None,
			true,
			"leave_dialogue" });
		return options;
	}
	if (focus.roamingEncounter) {
		options.push_back({
			focus.prompt.empty() ? "SPEAK WITH THE PARTY LEADER" : focus.prompt,
			!focus.hint.empty() ? focus.hint : focus.state,
			GameUiActionKind::RoamingEncounterTalk,
			true,
			"roaming_party_talk" });
		options.push_back({
			"LEAVE THE PARTY TO ITS ROAD",
			"End the conversation without changing the encounter.",
			GameUiActionKind::None,
			true,
			"leave_dialogue" });
		return options;
	}
	const GameUiActionKind talkAction = focus.tavernRumor ? GameUiActionKind::TavernRumorTalk
		: focus.guildReport ? GameUiActionKind::GuildReportTalk
		: GameUiActionKind::TownNpcTalk;
	if (focus.merchant && !focus.caravanOffice && !focus.waystation && !focus.regionalService) {
		if (const IsekaiSandboxQuestEntryFeedback* herb =
			FindQuestEntry(board, "greenfall_herb_supply_request")) {
			if (herb->readyToTurnIn) {
				// A carried delivery is the reason the player approached this merchant.
				// Put the contextual payoff ahead of generic small talk and browsing.
				options.push_back({ "HAND OVER THE WILD HERB DELIVERY",
					"Complete Greenfall's urgent supply request and receive the posted reward.",
					GameUiActionKind::MerchantTurnInHerbQuest, true, herb->questId });
			}
		}
	}
	options.push_back({ focus.tavernRumor ? "ASK WHAT CHANGED ON THE ROAD"
		: focus.guildReport ? "ASK WHAT THE GUILD IS WATCHING"
		: focus.merchant ? "ASK ABOUT TODAY'S MARKET"
		: focus.adventurer ? "ASK ABOUT THEIR LAST JOB"
		: "ASK WHAT THEY HAVE NOTICED",
		focus.merchant
			? "Ask which supplies are scarce, what travelers are buying, and why today's prices moved."
			: (!focus.hint.empty() ? focus.hint : focus.state),
		talkAction, true, "dialogue_talk" });
	if (focus.merchant && !focus.caravanOffice && !focus.waystation && !focus.regionalService) {
		options.push_back({ "BROWSE GOODS AND OFFERS", "Compare your holdings with current local stock and prices.",
			GameUiActionKind::None, true, "open_market" });
	}
	if (focus.guildReport && focus.label.find("Reception") != std::string::npos) {
		const IsekaiSandboxNiaRosterFeedback roster = BuildIsekaiSandboxNiaRosterFeedback();
		const bool rosterDecisionPending = roster.active && roster.recovered && !roster.completed;
		if (rosterDecisionPending) {
			options.push_back({ "ARCHIVE NIA'S RAIN-RUINED ROSTER",
				"Permanent: the next named Greenfall guild applicant costs 4 less gold. Nia does not keep the names herself.",
				GameUiActionKind::NiaRosterResolveGuild, true, "nia_roster_guild_archives" });
		}
		else if (roster.completed && roster.outcome == IsekaiSandboxNiaRosterOutcome::GuildArchives) {
			options.push_back({ "TRAILGUARD ROSTER · ARCHIVED",
				roster.consequenceLine, GameUiActionKind::None, false, "nia_roster_guild_archived" });
		}
		if (!rosterDecisionPending) {
			const IsekaiSandboxAdventurerLicenseFeedback license =
				BuildIsekaiSandboxAdventurerLicenseFeedback();
			options.push_back({ license.certified ? "REVIEW FIRST FIELD LICENSE" : "APPLY FOR A FIRST FIELD LICENSE", license.status,
				GameUiActionKind::None, true, "open_adventurer_license" });
			if (license.certified) {
				const IsekaiSandboxGuildFieldDispatchFeedback dispatch =
					BuildIsekaiSandboxGuildFieldDispatchFeedback();
				options.push_back({ "OPEN LICENSED FIELD DISPATCH",
					dispatch.status,
					GameUiActionKind::None, true, "open_guild_field_dispatch" });
				if (dispatch.completed) {
					const IsekaiSandboxProfessionRefinementFeedback refinement =
						BuildIsekaiSandboxProfessionRefinementFeedback();
					options.push_back({ "REVIEW SILVER-SEAL ENGRAVING",
						refinement.feedbackText,
						GameUiActionKind::None, true, "open_profession_refinement" });
					const IsekaiSandboxSilverCommissionFeedback commission =
						BuildIsekaiSandboxSilverCommissionFeedback();
					if (commission.unlocked || commission.active ||
						commission.completedCount > 0 || commission.failedCount > 0) {
						options.push_back({ "REVIEW MISFILED LANTERN SILVER COMMISSION",
							commission.status,
							GameUiActionKind::None, true, "open_silver_commission" });
					}
				}
			}
		}
		options.push_back({ "MEET LOCAL APPLICANTS", "Review named candidates introduced through this guild reception.",
			GameUiActionKind::None, true, "open_recruitment" });
	}
	if (focus.adventurer) {
		const bool pella = focus.label.find("Pella Slate") != std::string::npos;
		if (pella) {
			const IsekaiSandboxPellaPartnershipFeedback partnership =
				BuildIsekaiSandboxPellaPartnershipFeedback();
			options.push_back({ partnership.joined
					? "REVIEW PELLA'S FIELD PARTNERSHIP"
					: "RECRUIT PELLA · COMPARE FIELD CONTRACTS",
				partnership.joined ? partnership.statusLine
					: "Compare a paid wage, a physical research stake, or a binding share of later specimen sales.",
				GameUiActionKind::None, true, "open_adventurer_recruitment" });
		}
		else {
		const IsekaiSandboxNamedCompanionFeedback companion =
			BuildIsekaiSandboxNamedCompanionFeedback();
		if (companion.joined) {
			const IsekaiSandboxNiaRosterFeedback roster = BuildIsekaiSandboxNiaRosterFeedback();
			if (roster.canStart) {
				options.push_back({ "I'LL BRING THE LOST NAMES BACK",
					"Wild Forest signpost · defeat the real thief · recover the roster · choose its permanent keeper.",
					GameUiActionKind::NiaRosterBegin, true, "nia_roster_begin" });
			}
			else if (roster.active && roster.recovered) {
				options.push_back({ "GIVE THE ROSTER BACK TO NIA",
					"Permanent: Nia carries the names, bond +4, and every certified field duty gains 8 maximum health.",
					GameUiActionKind::NiaRosterResolveNia, true, "nia_roster_nia_keeps" });
			}
			else if (roster.active) {
				options.push_back({ "NIA'S RAIN-RUINED ROSTER · IN THE FIELD",
					roster.objectiveLine,
					GameUiActionKind::None, false, "nia_roster_field" });
			}
			else if (roster.completed) {
				options.push_back({ "THE LOST NAMES HAVE A CUSTODIAN",
					roster.consequenceLine, GameUiActionKind::None, false, "nia_roster_completed" });
			}
			const IsekaiSandboxCompanionExpeditionFeedback expedition =
				BuildIsekaiSandboxCompanionExpeditionFeedback();
			if (!expedition.completed) {
				options.push_back({ "PLAN NIA'S MOONPATH EXPEDITION",
					"Choose who carries the risk, then chart separated Wild Forest landmarks in person.",
					GameUiActionKind::None, true, "open_companion_expedition" });
			}
			else {
				const IsekaiSandboxCompanionFieldAccordFeedback accord =
					BuildIsekaiSandboxCompanionFieldAccordFeedback();
				options.push_back({ "NIA'S FIELD ACCORD · " + accord.roleName,
					accord.certified ? accord.persistentEffectLine : accord.active ? accord.progressLine +
						" | Return to the Moonpath campfire after real proof."
						: "Meet Nia at the Wild Forest Moonpath campfire to agree a real field duty.",
					GameUiActionKind::None, false, "field_accord_campfire_only" });
			}
			options.push_back({ "MANAGE SHARED TRAVEL INVENTORY",
				"Give Nia a real item to share load, or take one back before the road changes.",
				GameUiActionKind::None, true, "open_companion_inventory" });
		}
		else {
			options.push_back({ "RECRUIT NIA · COMPARE TRAVEL TERMS",
				"Compare a cash retainer, prepared provisions, or a binding first-share promise before anyone joins.",
				GameUiActionKind::None, true, "open_adventurer_recruitment" });
		}
		}
	}
	if (focus.townNpc && focus.label.find("Gate Caller") != std::string::npos) {
		const IsekaiSandboxNiaRosterFeedback roster = BuildIsekaiSandboxNiaRosterFeedback();
		if (roster.active && roster.recovered && !roster.completed) {
			options.push_back({ "ASK THE GATE CALLER TO FIND THE FAMILIES",
				"Permanent: Nia bond +2 and Greenfall Watch standing +2. The names leave your pack and begin travelling home.",
				GameUiActionKind::NiaRosterResolveFamilies, true, "nia_roster_families" });
		}
		else if (roster.completed && roster.outcome == IsekaiSandboxNiaRosterOutcome::FamiliesNotified) {
			options.push_back({ "THE NAMES ARE TRAVELLING HOME",
				roster.consequenceLine, GameUiActionKind::None, false, "nia_roster_families_notified" });
		}
	}
	options.push_back({ "STEP BACK", "End the conversation and return to the world.",
		GameUiActionKind::None, true, "leave_dialogue" });
	return options;
}

std::vector<GameUiSystem::NoticeBoardOption> GameUiSystem::BuildCompanionExpeditionOptions() const {
	const IsekaiSandboxCompanionExpeditionFeedback expedition =
		BuildIsekaiSandboxCompanionExpeditionFeedback();
	return {
		{ "LET NIA LEAD THE LONG SCOUT",
			expedition.canStartScoutLead
				? "No item cost | survey 3 landmarks | clear hostile trail pressure | balanced bond and growth"
				: expedition.scoutDisabledFeedback,
			expedition.canStartScoutLead ? GameUiActionKind::CompanionBeginExpedition : GameUiActionKind::None,
			expedition.canStartScoutLead, "nia_scout_lead" },
		{ "UNFOLD A PATCHWORK WARD SHORTCUT",
			expedition.canStartWardShortcut
				? "Consume 1 ward kit from either pack | survey any 2 landmarks | hostile clearing optional"
				: expedition.wardDisabledFeedback,
			expedition.canStartWardShortcut ? GameUiActionKind::CompanionBeginExpedition : GameUiActionKind::None,
			expedition.canStartWardShortcut, "ward_shortcut" },
		{ "SHARE A SOOTHING TONIC AND PUSH DEEP",
			expedition.canStartSharedTonic
				? "Consume 1 tonic from either pack | survey 3 landmarks | clear hostility | highest bond and growth"
				: expedition.tonicDisabledFeedback,
			expedition.canStartSharedTonic ? GameUiActionKind::CompanionBeginExpedition : GameUiActionKind::None,
			expedition.canStartSharedTonic, "shared_tonic_push" },
		{ "BACK TO NIA", "Keep every provision and continue the face-to-face conversation.",
			GameUiActionKind::None, true, "back_to_dialogue" }
	};
}

std::vector<GameUiSystem::NoticeBoardOption> GameUiSystem::BuildAdventurerLicenseOptions() const {
	const IsekaiSandboxAdventurerLicenseFeedback license =
		BuildIsekaiSandboxAdventurerLicenseFeedback();
	std::vector<NoticeBoardOption> options;
	for (const IsekaiSandboxAdventurerLicenseRouteFeedback& route : license.routes) {
		const bool canCertify = route.readyToCertify && !license.certified;
		const bool enabled = canCertify || route.canRegister;
		options.push_back({
			canCertify ? "CERTIFY " + route.name : route.certified ? route.name + " · CERTIFIED"
				: route.registered ? route.name + " · REGISTERED" : "REGISTER " + route.name,
			enabled ? route.progressLine + " | " + route.benefitLine
				: route.certified ? "This first field license is certified and its permanent benefit is active."
				: route.registered ? "Continue the registered field objective; return here when the evidence is complete."
				: route.disabledFeedback,
			canCertify ? GameUiActionKind::AdventurerLicenseCertify
				: route.canRegister ? GameUiActionKind::AdventurerLicenseRegister : GameUiActionKind::None,
			enabled, route.pathId });
	}
	options.push_back({ "BACK TO GUILD RECEPTION", "Keep the current evidence and return to conversation.",
		GameUiActionKind::None, true, "back_to_dialogue" });
	return options;
}

std::vector<GameUiSystem::NoticeBoardOption> GameUiSystem::BuildGuildFieldDispatchOptions() const {
	const IsekaiSandboxGuildFieldDispatchFeedback dispatch =
		BuildIsekaiSandboxGuildFieldDispatchFeedback();
	std::vector<NoticeBoardOption> options;
	for (const auto& route : dispatch.routes) {
		options.push_back({
			route.licensed ? route.name + " · YOUR FIELD METHOD" : route.name + " · OTHER LICENSE",
			route.licensed ? route.professionAction
				: "This method belongs to a different first field seal; it remains visible so the earlier choice has a legible consequence.",
			GameUiActionKind::None, false, route.pathId });
	}
	if (dispatch.canReport) {
		options.push_back({ "FILE PELL'S RESCUE REPORT", dispatch.rewardLine,
			GameUiActionKind::GuildFieldDispatchReport, true, dispatch.contractId });
	}
	else if (dispatch.canWithdraw) {
		options.push_back({ "WITHDRAW FIELD DISPATCH",
			"Erase current evidence | lose 1 guild reputation | spent materials are not refunded",
			GameUiActionKind::GuildFieldDispatchWithdraw, true, dispatch.contractId });
	}
	else if (dispatch.canAccept) {
		options.push_back({ "SIGN THE HOLLOW BELL DISPATCH", dispatch.rewardLine,
			GameUiActionKind::GuildFieldDispatchAccept, true, dispatch.contractId });
	}
	else {
		options.push_back({ dispatch.completed ? "HOLLOW BELL RESCUE · RECORDED" : "FIELD ACTION REQUIRED",
			dispatch.completed ? dispatch.outcomeLine : dispatch.nextAction,
			GameUiActionKind::None, false, dispatch.contractId });
	}
	options.push_back({ "BACK TO GUILD RECEPTION", "Keep the current dispatch state and return to conversation.",
		GameUiActionKind::None, true, "back_to_dialogue" });
	return options;
}

std::vector<GameUiSystem::NoticeBoardOption> GameUiSystem::BuildProfessionRefinementOptions() const {
	const IsekaiSandboxProfessionRefinementFeedback refinement =
		BuildIsekaiSandboxProfessionRefinementFeedback();
	std::vector<NoticeBoardOption> options;
	for (const IsekaiSandboxProfessionRefinementOptionFeedback& option : refinement.options) {
		options.push_back({
			option.name,
			option.canSelect ? option.costLine + " | " + option.consequenceLine
				: option.disabledFeedback,
			option.canSelect ? GameUiActionKind::ProfessionRefinementSelect : GameUiActionKind::None,
			option.canSelect,
			option.refinement == IsekaiSandboxProfessionRefinement::Deliberate
				? "deliberate" : "swift" });
	}
	options.push_back({ "BACK TO GUILD RECEPTION",
		"Keep the fitted engraving and return to face-to-face conversation.",
		GameUiActionKind::None, true, "back_to_dialogue" });
	return options;
}

std::vector<GameUiSystem::NoticeBoardOption> GameUiSystem::BuildSilverCommissionOptions() const {
	const IsekaiSandboxSilverCommissionFeedback commission =
		BuildIsekaiSandboxSilverCommissionFeedback();
	std::vector<NoticeBoardOption> options;
	if (commission.canReport) {
		options.push_back({ "FILE THE TWO-RECORD REPORT", commission.rewardLine,
			GameUiActionKind::SilverCommissionReport, true, commission.contractId });
	}
	else if (commission.canWithdraw) {
		options.push_back({ "WITHDRAW THIS SILVER COMMISSION",
			"Guild reputation -1 · Greenfall absorbs a smaller version of the unresolved consequence",
			GameUiActionKind::SilverCommissionWithdraw, true, commission.contractId });
	}
	else if (commission.canAccept) {
		options.push_back({ "SIGN THIS WORLD-STATE COMMISSION",
			commission.rewardLine,
			GameUiActionKind::SilverCommissionAccept, true, commission.contractId });
	}
	else {
		options.push_back({ "SILVER COMMISSION · FIELD ACTION REQUIRED",
			commission.nextAction, GameUiActionKind::None, false, commission.contractId });
	}
	options.push_back({ "BACK TO GUILD RECEPTION",
		"Keep the current case snapshot and return to face-to-face conversation.",
		GameUiActionKind::None, true, "back_to_dialogue" });
	return options;
}

std::vector<GameUiSystem::NoticeBoardOption> GameUiSystem::BuildRecruitmentOptions(
	const GameUiFocusContext& focus) const {
	std::vector<NoticeBoardOption> options;
	if (focus.adventurer) {
		const bool pella = focus.label.find("Pella Slate") != std::string::npos;
		if (pella) {
			const IsekaiSandboxPellaPartnershipFeedback partnership =
				BuildIsekaiSandboxPellaPartnershipFeedback();
			options.push_back({ "PAY 6 GOLD FIELD RETAINER",
				partnership.canPayRetainer
					? "Immediate professional wage | starting bond 3 | no later debt"
					: partnership.paidDisabledFeedback,
				partnership.canPayRetainer ? GameUiActionKind::PellaPartnershipRecruit : GameUiActionKind::None,
				partnership.canPayRetainer, "pella_paid_retainer" });
			options.push_back({ "OFFER 1 OLD RUINS RELIC SHARD",
				partnership.canOfferRelicSample
					? "Physical research stake | starting bond 6 | strongest assay strike"
					: partnership.relicDisabledFeedback,
				partnership.canOfferRelicSample ? GameUiActionKind::PellaPartnershipRecruit : GameUiActionKind::None,
				partnership.canOfferRelicSample, "pella_relic_sample" });
			options.push_back({ "PROMISE FIRST 6 GOLD OF SPECIMEN SALES",
				partnership.canPromisePublicationShare
					? "No cost now | later material sales pay Pella first | support improves when settled"
					: partnership.shareDisabledFeedback,
				partnership.canPromisePublicationShare ? GameUiActionKind::PellaPartnershipRecruit : GameUiActionKind::None,
				partnership.canPromisePublicationShare, "pella_publication_share" });
			options.push_back({ "KEEP THIS A PROFESSIONAL CONVERSATION",
				"No contract is signed. Pella remains at the Old Ruins entrance with her own work.",
				GameUiActionKind::None, true, "back_to_dialogue" });
			return options;
		}
		const IsekaiSandboxNamedCompanionFeedback companion =
			BuildIsekaiSandboxNamedCompanionFeedback();
		options.push_back({ "PAY 4 GOLD ROAD RETAINER",
			companion.canPayCoinRetainer
				? "Immediate contract | starting bond 2 | no later debt | Acceptance " +
					std::to_string(companion.coinAcceptanceChancePercent) + "%"
				: companion.coinDisabledFeedback,
			companion.canPayCoinRetainer ? GameUiActionKind::AdventurerRecruit : GameUiActionKind::None,
			companion.canPayCoinRetainer, "nia_coin_retainer" });
		options.push_back({ "OFFER 1 SOOTHING TONIC",
			companion.canOfferTonic
				? "Prepared provision | starting bond 5 | the tonic is consumed | Acceptance " +
					std::to_string(companion.tonicAcceptanceChancePercent) + "%"
				: companion.tonicDisabledFeedback,
			companion.canOfferTonic ? GameUiActionKind::AdventurerRecruit : GameUiActionKind::None,
			companion.canOfferTonic, "nia_soothing_tonic" });
		options.push_back({ "PROMISE THE FIRST 4 GOLD OF SPOILS",
			companion.canPromiseFirstShare
				? "No cost now | Greenfall material sales pay Nia first | bond rises when settled | Acceptance " +
					std::to_string(companion.firstShareAcceptanceChancePercent) + "%"
				: companion.firstShareDisabledFeedback,
			companion.canPromiseFirstShare ? GameUiActionKind::AdventurerRecruit : GameUiActionKind::None,
			companion.canPromiseFirstShare, "nia_first_share" });
		options.push_back({ "KEEP TRAVELLING ALONE",
			"No resources are spent and Nia remains free to consider another offer.",
			GameUiActionKind::None, true, "back_to_dialogue" });
		return options;
	}
	const IsekaiSandboxGuildRecruitmentMarketFeedback market =
		BuildIsekaiSandboxGuildRecruitmentMarketFeedback("greenfall_notice_board", 0.0);
	for (const IsekaiSandboxGuildRecruitCandidateFeedback& candidate : market.candidates) {
		options.push_back({ "SIGN " + candidate.name + " - " + std::to_string(candidate.signingCost) + " GOLD",
			candidate.canRecruit
				? candidate.originName + " | " + candidate.traitName + " | " + candidate.aspirationName +
					" | Bond " + std::to_string(candidate.startingBond) + " | Acceptance " +
					std::to_string(candidate.acceptanceChancePercent) + "% | " + candidate.effectLine
				: candidate.disabledFeedback,
			candidate.canRecruit ? GameUiActionKind::GuildRecruitCandidate : GameUiActionKind::None,
			candidate.canRecruit, candidate.candidateId });
	}
	options.push_back({ "BACK TO RECEPTION", "Keep the applicants waiting and continue the conversation.",
		GameUiActionKind::None, true, "back_to_dialogue" });
	return options;
}

GameUiPendingAction GameUiSystem::ConfirmSelection(
	const GameUiFocusContext& focus,
	const std::vector<NoticeBoardOption>& options) {
	GameUiPendingAction pending = {};
	if (options.empty()) {
		return pending;
	}
	mSelectedIndex = ClampSelection(options.size());
	const NoticeBoardOption& option = options[static_cast<size_t>(mSelectedIndex)];
	if (!option.enabled) {
		mFeedbackText = LocalizeGameUiRuntimeText(
			option.disabledFeedback.empty() ? "THIS ENTRY IS NOT ACTIONABLE YET." : option.disabledFeedback,
			mLanguage);
		mFeedbackTimer = 1.4f;
		return pending;
	}
	if (option.action == GameUiActionKind::None) {
		ClosePanel();
		return pending;
	}
	pending.kind = option.action;
	pending.actor = focus.actor;
	pending.target = focus.target;
	pending.questId = option.questId;
	pending.partyId = option.partyId;
	pending.price = option.price;
	pending.memberId = option.memberId;
	const std::string regionalBoardPrefix = focus.label.find("Ironford") != std::string::npos
		? "Ironford Guild Board"
		: focus.label.find("Sunmarket") != std::string::npos
		? "Sunmarket Contract Board"
		: focus.label.find("Sunglass") != std::string::npos || focus.label.find("Compact") != std::string::npos
		? "Sunglass Compact Board"
		: "Greenfall Notice Board";
	pending.label =
		option.action == GameUiActionKind::FactionAgencyEscortTrade ? regionalBoardPrefix + " - escort Glassgrain Border Run" :
		option.action == GameUiActionKind::FactionAgencyEnforceSeizure ? regionalBoardPrefix + " - enforce Glassgrain seizure" :
		option.action == GameUiActionKind::FactionAgencyBrokerReroute ? regionalBoardPrefix + " - broker Glassgrain reroute" :
		option.action == GameUiActionKind::HireRegionalEscort ? "Sunmarket Caravan Office - hire regional escort" :
		option.action == GameUiActionKind::MerchantSellCommonMaterials ? "Greenfall Merchant - sell common materials" :
		option.action == GameUiActionKind::NoticeBoardAcceptGreenfallFirstSteps ? "Greenfall Notice Board - accept The Hero's First Invoice" :
		option.action == GameUiActionKind::NoticeBoardCompleteGreenfallFirstSteps ? "Greenfall Notice Board - file The Hero's First Invoice" :
		option.action == GameUiActionKind::NoticeBoardReportWildBanditHunt ? "Greenfall Notice Board - report Wild Forest Bandit Hunt" :
		option.action == GameUiActionKind::NoticeBoardAcceptWildBanditHunt ? "Greenfall Notice Board - accept Wild Forest Bandit Hunt" :
		option.action == GameUiActionKind::NoticeBoardReportOldRuinsRelic ? "Greenfall Notice Board - report Old Ruins relic" :
		option.action == GameUiActionKind::NoticeBoardAcceptOldRuinsQuest ? "Greenfall Notice Board - accept Old Ruins Relic Report" :
		option.action == GameUiActionKind::MerchantTurnInHerbQuest ? "Greenfall Merchant - turn in Herb Supply Request" :
		option.action == GameUiActionKind::NoticeBoardReportRegionalContract ? regionalBoardPrefix + " - report Regional Guild Contract" :
		option.action == GameUiActionKind::NoticeBoardAcceptRegionalContract ? regionalBoardPrefix + " - accept Regional Guild Contract" :
		option.action == GameUiActionKind::NoticeBoardReportFrontierExpedition ? "Ironford Guild Board - report Frontier Expedition" :
		option.action == GameUiActionKind::NoticeBoardAcceptFrontierExpedition ? "Ironford Guild Board - accept Frontier Expedition" :
		option.action == GameUiActionKind::NoticeBoardAcceptCrimsonMoon ? "Ironford Guild Board - accept Crimson Moon Calamity" :
		option.action == GameUiActionKind::NoticeBoardFundCrimsonMoonScouts ? "Ironford Guild Board - fund Crimson Moon scouts" :
		option.action == GameUiActionKind::NoticeBoardSupplyCrimsonMoonDefense ? "Ironford Guild Board - supply Crimson Moon defense" :
		option.action == GameUiActionKind::NoticeBoardClaimCrimsonMoonVictory ? "Ironford Guild Board - claim Crimson Moon victory" :
		option.action == GameUiActionKind::StrongholdBuildTradePost ? "Ironford Guild Board - charter Trade Post" :
		option.action == GameUiActionKind::StrongholdBuildRangerLodge ? "Ironford Guild Board - charter Ranger Lodge" :
		option.action == GameUiActionKind::StrongholdBuildArcaneWorkshop ? "Ironford Guild Board - charter Arcane Workshop" :
		option.action == GameUiActionKind::StrongholdUpgradeFacility ? "Ironford Guild Board - upgrade frontier facility" :
		option.action == GameUiActionKind::StrongholdSendSupplies ? "Ironford Guild Board - dispatch frontier supplies" :
		option.action == GameUiActionKind::StrongholdReinforceGarrison ? "Ironford Guild Board - reinforce frontier garrison" :
		option.action == GameUiActionKind::StrongholdCollectRevenue ? "Ironford Guild Board - collect frontier revenue" :
		option.action == GameUiActionKind::FrontierTrainProspector ? "Ironford Guild Board - train Prospector license" :
		option.action == GameUiActionKind::FrontierTrainFieldAlchemist ? "Ironford Guild Board - train Field Alchemist license" :
		option.action == GameUiActionKind::FrontierTrainMonsterScholar ? "Ironford Guild Board - train Monster Scholar license" :
		option.action == GameUiActionKind::FrontierDeliverCargo ? "Ironford Guild Board - deliver frontier cargo" :
		option.action == GameUiActionKind::NoticeBoardAcceptSettlementFreight ? regionalBoardPrefix + " - accept Settlement Freight" :
		option.action == GameUiActionKind::NoticeBoardDeliverSettlementFreight ? regionalBoardPrefix + " - deliver Settlement Freight" :
		option.action == GameUiActionKind::SunglassAcceptCouncilCharter ? "Sunglass Compact Board - accept Prism Ward Accord" :
		option.action == GameUiActionKind::SunglassAcceptCaravanCharter ? "Sunglass Compact Board - accept Nine-Tail Road Charter" :
		option.action == GameUiActionKind::SunglassReportCharter ? "Sunglass Compact Board - report Compact charter" :
		option.action == GameUiActionKind::SunglassResolveEventByOath ? "Sunglass Compact Board - resolve Mirage Well oath" :
		option.action == GameUiActionKind::SunglassResolveEventByMercy ? "Sunglass Compact Board - forgive Mirage Well debt" :
		option.action == GameUiActionKind::GuildCharterCompany ? "Ironford Guild Board - charter Lantern Company" :
		option.action == GameUiActionKind::GuildRecruitVanguard ? "Ironford Guild Board - recruit Vanguard" :
		option.action == GameUiActionKind::GuildRecruitRanger ? "Ironford Guild Board - recruit Ranger" :
		option.action == GameUiActionKind::GuildRecruitArcanist ? "Ironford Guild Board - recruit Arcanist" :
		option.action == GameUiActionKind::GuildRecruitPriest ? "Ironford Guild Board - recruit Priest" :
		option.action == GameUiActionKind::GuildPrepareMoonwellElixir ? "Ironford Guild Board - prepare Moonwell Elixir" :
		option.action == GameUiActionKind::GuildPrepareSkyIronFieldKit ? "Ironford Guild Board - prepare Sky-Iron Field Kit" :
		option.action == GameUiActionKind::GuildPrepareWyvernTrailCloak ? "Ironford Guild Board - prepare Wyvern Trail Cloak" :
		option.action == GameUiActionKind::GuildDispatchDuskwoodCull ? "Ironford Guild Board - dispatch Duskwood Shadow Cull" :
		option.action == GameUiActionKind::GuildDispatchFrostmereRelief ? "Ironford Guild Board - dispatch Frostmere Spirit Relief" :
		option.action == GameUiActionKind::GuildDispatchAshenLeySurvey ? "Ironford Guild Board - dispatch Ashen Leyline Survey" :
		option.action == GameUiActionKind::GuildDispatchSunglassConcord ? "Ironford Guild Board - dispatch Sunglass Caravan Concord" :
		option.action == GameUiActionKind::GuildLeadDuskwoodCull ? "Ironford Guild Board - lead Duskwood Shadow Cull" :
		option.action == GameUiActionKind::GuildLeadFrostmereRelief ? "Ironford Guild Board - lead Frostmere Spirit Relief" :
		option.action == GameUiActionKind::GuildLeadAshenLeySurvey ? "Ironford Guild Board - lead Ashen Leyline Survey" :
		option.action == GameUiActionKind::GuildLeadSunglassConcord ? "Ironford Guild Board - lead Sunglass Caravan Concord" :
		option.action == GameUiActionKind::GuildReportExpedition ? "Ironford Guild Board - report Lantern Company expedition" :
		option.action == GameUiActionKind::GuildCampFieldDrill ? "Ironford Guild Board - Lantern Company field drill" :
		option.action == GameUiActionKind::GuildCampRecoveryLeave ? "Ironford Guild Board - Lantern Company recovery leave" :
		option.action == GameUiActionKind::GuildCampSharedTable ? "Ironford Guild Board - Lantern Company shared table" :
		option.action == GameUiActionKind::GuildCampMentorMember ? "Ironford Guild Board - mentor named company member" :
		option.action == GameUiActionKind::GuildCampEventBoldChoice ? "Ironford Guild Board - resolve company request boldly" :
		option.action == GameUiActionKind::GuildCampEventCarefulChoice ? "Ironford Guild Board - resolve company request carefully" :
		option.action == GameUiActionKind::GuildRecruitCandidate ? regionalBoardPrefix + " - sign named regional applicant" :
		option.action == GameUiActionKind::GuildLeadHomecoming ? regionalBoardPrefix + " - lead named member homecoming" :
		option.action == GameUiActionKind::GuildReportHomecoming ? regionalBoardPrefix + " - report named member homecoming" :
		option.action == GameUiActionKind::GuildLeadLegacyRequest ? regionalBoardPrefix + " - lead relationship legacy request" :
		option.action == GameUiActionKind::GuildReportLegacyRequest ? regionalBoardPrefix + " - report relationship legacy request" :
		"Greenfall Notice Board - accept Herb Supply Request";
	if (!pending.questId.empty()) {
		pending.label += " | questId=" + pending.questId;
	}
	if (pending.partyId != 0) {
		pending.label += " | partyId=" + std::to_string(pending.partyId) + " | price=" + std::to_string(pending.price);
	}
	if (option.action == GameUiActionKind::NoticeBoardCompleteGreenfallFirstSteps) {
		// Do not cover the stamped-invoice result immediately. The board remains
		// readable until the player closes it; that same deliberate edge becomes the
		// tutorial transition into the newly earned milestone choice.
		mCharacterGrowthPromptPending = true;
	}
	mFeedbackText =
		option.action == GameUiActionKind::FactionAgencyEscortTrade ? "ESCORT PLEDGE ACCEPTED." :
		option.action == GameUiActionKind::FactionAgencyEnforceSeizure ? "SEIZURE WRIT ACCEPTED." :
		option.action == GameUiActionKind::FactionAgencyBrokerReroute ? "REROUTE BOND COMMITTED." :
		option.action == GameUiActionKind::HireRegionalEscort ? "ESCORT CONTRACT SIGNED." :
		option.action == GameUiActionKind::MerchantSellCommonMaterials ? "COMMON MATERIALS SOLD." :
		option.action == GameUiActionKind::NoticeBoardAcceptGreenfallFirstSteps ? "TRIAL CONTRACT ACCEPTED. PROPHECY BENEFITS REMAIN PENDING." :
		option.action == GameUiActionKind::NoticeBoardCompleteGreenfallFirstSteps ? "FIRST INVOICE FILED. ADVENTURER STATUS: PROVISIONALLY REAL." :
		option.action == GameUiActionKind::NoticeBoardReportWildBanditHunt ? "BANDIT HUNT REPORTED." :
		option.action == GameUiActionKind::NoticeBoardAcceptWildBanditHunt ? "BANDIT HUNT ACCEPTED." :
		option.action == GameUiActionKind::NoticeBoardReportOldRuinsRelic ? "REPORT SENT TO GREENFALL." :
		option.action == GameUiActionKind::NoticeBoardAcceptOldRuinsQuest ? "OLD RUINS REPORT ACCEPTED." :
		option.action == GameUiActionKind::MerchantTurnInHerbQuest ? "DELIVERY TURNED IN." :
		option.action == GameUiActionKind::NoticeBoardReportRegionalContract ? "REGIONAL CONTRACT REPORTED." :
		option.action == GameUiActionKind::NoticeBoardAcceptRegionalContract ? "REGIONAL CONTRACT ACCEPTED." :
		option.action == GameUiActionKind::NoticeBoardReportFrontierExpedition ? "FRONTIER EXPEDITION REPORTED." :
		option.action == GameUiActionKind::NoticeBoardAcceptFrontierExpedition ? "FRONTIER CHARTER ACCEPTED." :
		option.action == GameUiActionKind::NoticeBoardAcceptCrimsonMoon ? "CRIMSON MOON EMERGENCY ACCEPTED." :
		option.action == GameUiActionKind::NoticeBoardFundCrimsonMoonScouts ? "FRONTIER SCOUTS FUNDED." :
		option.action == GameUiActionKind::NoticeBoardSupplyCrimsonMoonDefense ? "FRONTIER DEFENSE SUPPLIED." :
		option.action == GameUiActionKind::NoticeBoardClaimCrimsonMoonVictory ? "CALAMITY BOUNTY CLAIMED." :
		option.action == GameUiActionKind::StrongholdBuildTradePost ? "TRADE POST CHARTERED." :
		option.action == GameUiActionKind::StrongholdBuildRangerLodge ? "RANGER LODGE CHARTERED." :
		option.action == GameUiActionKind::StrongholdBuildArcaneWorkshop ? "ARCANE WORKSHOP CHARTERED." :
		option.action == GameUiActionKind::StrongholdUpgradeFacility ? "FRONTIER FACILITY UPGRADED." :
		option.action == GameUiActionKind::StrongholdSendSupplies ? "SUPPLY WAGON DISPATCHED." :
		option.action == GameUiActionKind::StrongholdReinforceGarrison ? "GUILD GUARDS DISPATCHED." :
		option.action == GameUiActionKind::StrongholdCollectRevenue ? "FRONTIER REVENUE COLLECTED." :
		option.action == GameUiActionKind::FrontierTrainProspector ? "PROSPECTOR LICENSE EARNED." :
		option.action == GameUiActionKind::FrontierTrainFieldAlchemist ? "FIELD ALCHEMIST LICENSE EARNED." :
		option.action == GameUiActionKind::FrontierTrainMonsterScholar ? "MONSTER SCHOLAR LICENSE EARNED." :
		option.action == GameUiActionKind::FrontierDeliverCargo ? "FRONTIER CARGO DELIVERED." :
		option.action == GameUiActionKind::NoticeBoardAcceptProfessionContract ? "PROFESSION COMMISSION ACCEPTED." :
		option.action == GameUiActionKind::NoticeBoardReportProfessionContract ? "PROFESSION COMMISSION CERTIFIED." :
		option.action == GameUiActionKind::NoticeBoardAcceptSettlementFreight ? "SETTLEMENT FREIGHT LOADED." :
		option.action == GameUiActionKind::NoticeBoardDeliverSettlementFreight ? "SETTLEMENT FREIGHT DELIVERED." :
		option.action == GameUiActionKind::SunglassAcceptCouncilCharter ? "PRISM WARD ACCORD ACCEPTED." :
		option.action == GameUiActionKind::SunglassAcceptCaravanCharter ? "NINE-TAIL ROAD CHARTER ACCEPTED." :
		option.action == GameUiActionKind::SunglassReportCharter ? "SUNGLASS COMPACT CHARTER REPORTED." :
		option.action == GameUiActionKind::SunglassResolveEventByOath ||
			option.action == GameUiActionKind::SunglassResolveEventByMercy ? "MIRAGE WELL PETITION RESOLVED." :
		option.action == GameUiActionKind::GuildCharterCompany ? "GUILD COMPANY CHARTERED." :
		option.action == GameUiActionKind::GuildRecruitVanguard ||
			option.action == GameUiActionKind::GuildRecruitRanger ||
			option.action == GameUiActionKind::GuildRecruitArcanist ||
			option.action == GameUiActionKind::GuildRecruitPriest ? "ADVENTURER RECRUITED." :
		option.action == GameUiActionKind::GuildPrepareMoonwellElixir ||
			option.action == GameUiActionKind::GuildPrepareSkyIronFieldKit ||
			option.action == GameUiActionKind::GuildPrepareWyvernTrailCloak ? "EXPEDITION SUPPLY PREPARED." :
		option.action == GameUiActionKind::GuildDispatchDuskwoodCull ||
			option.action == GameUiActionKind::GuildDispatchFrostmereRelief ||
			option.action == GameUiActionKind::GuildDispatchAshenLeySurvey ||
			option.action == GameUiActionKind::GuildDispatchSunglassConcord ? "GUILD COMPANY DISPATCHED." :
		option.action == GameUiActionKind::GuildLeadDuskwoodCull ||
			option.action == GameUiActionKind::GuildLeadFrostmereRelief ||
			option.action == GameUiActionKind::GuildLeadAshenLeySurvey ||
			option.action == GameUiActionKind::GuildLeadSunglassConcord ? "JOINT EXPEDITION FORMED." :
		option.action == GameUiActionKind::GuildReportExpedition ? "EXPEDITION REPORT FILED." :
		option.action == GameUiActionKind::GuildCampFieldDrill ? "COMPANY FIELD DRILL COMPLETE." :
		option.action == GameUiActionKind::GuildCampRecoveryLeave ? "COMPANY RECOVERY LEAVE COMPLETE." :
		option.action == GameUiActionKind::GuildCampSharedTable ? "COMPANY FEAST COMPLETE." :
		option.action == GameUiActionKind::GuildCampMentorMember ? "MEMBER MENTORING COMPLETE." :
		option.action == GameUiActionKind::GuildCampEventBoldChoice ||
			option.action == GameUiActionKind::GuildCampEventCarefulChoice ? "PERSONAL REQUEST RESOLVED." :
		option.action == GameUiActionKind::GuildRecruitCandidate ? "NAMED ADVENTURER SIGNED." :
		option.action == GameUiActionKind::GuildLeadHomecoming ? "HOMECOMING PARTY FORMED." :
		option.action == GameUiActionKind::GuildReportHomecoming ? "HOMECOMING REPORT FILED." :
		option.action == GameUiActionKind::GuildLeadLegacyRequest ? "LEGACY PARTY FORMED." :
		option.action == GameUiActionKind::GuildReportLegacyRequest ? "LEGACY REQUEST REPORTED." :
		option.action == GameUiActionKind::SettlementCollectGoods ? "CRAFTED GOODS COLLECTED." :
		option.action == GameUiActionKind::RegionalServiceRestCompany ? "REGIONAL LEAVE COMPLETE." :
		option.action == GameUiActionKind::RegionalServiceFortifyWard ? "REGIONAL WARD FORTIFIED." :
		option.action == GameUiActionKind::RegionalServiceFundPatrol ? "LOCAL PATROL FUNDED." :
		option.action == GameUiActionKind::RegionalServiceResolveCrisis ? "REGIONAL CRISIS CONTAINED." :
		option.action == GameUiActionKind::WaystationTravelGreenfall ||
			option.action == GameUiActionKind::WaystationTravelIronford ||
			option.action == GameUiActionKind::WaystationTravelSunmarket ||
			option.action == GameUiActionKind::WaystationTravelAshenCamp ||
			option.action == GameUiActionKind::WaystationTravelDuskwood ||
			option.action == GameUiActionKind::WaystationTravelFrostmere ||
		option.action == GameUiActionKind::WaystationTravelSunglass ? "WAYSTATION PASSAGE BOOKED." :
		"QUEST ACCEPTED.";
	mFeedbackText = LocalizeGameUiRuntimeText(mFeedbackText, mLanguage);
	mFeedbackTimer = 1.4f;
	const bool factionAgencyChoice =
		option.action == GameUiActionKind::FactionAgencyEscortTrade ||
		option.action == GameUiActionKind::FactionAgencyEnforceSeizure ||
		option.action == GameUiActionKind::FactionAgencyBrokerReroute;
	if (factionAgencyChoice) {
		// These choices immediately alter moving overworld actors. Return control to the
		// world instead of leaving the cursor on an unrelated entry after the list rebuilds.
		ClosePanel();
	}
	return pending;
}

GameUiTickResult GameUiSystem::Tick(
	const GameUiInput& rawInput,
	const GameUiFocusContext& rawFocus,
		const IsekaiSandboxQuestHudFeedback& quest,
	const IsekaiSandboxQuestBoardFeedback& board,
	const IsekaiSandboxTownStateFeedback&,
	const IsekaiSandboxInventoryFeedback& inventory,
	const IsekaiSandboxCraftingFeedback& crafting,
	const std::vector<GameUiOverworldRegionLabel>& rawOverworldRegionLabels,
	const std::vector<GameUiOverworldPartyLabel>& rawOverworldPartyLabels,
	const std::vector<GameUiOverworldNodeLabel>& rawOverworldNodeLabels,
	const std::vector<GameUiOverworldIntelHint>& rawOverworldIntelHints,
	InputActionLayer& inputBindings,
	float deltaTime) {
	EnsureGameUiLocalizationCatalogReady();
	const float canvasScale = GameUiCanvasScale(
		static_cast<float>(rawInput.viewportWidth), static_cast<float>(rawInput.viewportHeight));
	const float inverseCanvasScale = 1.0f / canvasScale;
	GameUiInput input = rawInput;
	if (input.viewportWidth > 0) {
		input.viewportWidth = (std::max)(1,
			static_cast<int>(std::lround(static_cast<float>(input.viewportWidth) * inverseCanvasScale)));
	}
	if (input.viewportHeight > 0) {
		input.viewportHeight = (std::max)(1,
			static_cast<int>(std::lround(static_cast<float>(input.viewportHeight) * inverseCanvasScale)));
	}
	input.mouseX *= inverseCanvasScale;
	input.mouseY *= inverseCanvasScale;
	GameUiFocusContext focus = rawFocus;
	ConvertScreenCoordinatesToUiCanvas(focus, inverseCanvasScale);
	std::vector<GameUiOverworldRegionLabel> overworldRegionLabels = rawOverworldRegionLabels;
	std::vector<GameUiOverworldPartyLabel> overworldPartyLabels = rawOverworldPartyLabels;
	std::vector<GameUiOverworldNodeLabel> overworldNodeLabels = rawOverworldNodeLabels;
	std::vector<GameUiOverworldIntelHint> overworldIntelHints = rawOverworldIntelHints;
	ConvertScreenCoordinatesToUiCanvas(overworldRegionLabels, inverseCanvasScale);
	ConvertScreenCoordinatesToUiCanvas(overworldPartyLabels, inverseCanvasScale);
	ConvertScreenCoordinatesToUiCanvas(overworldNodeLabels, inverseCanvasScale);
	ConvertScreenCoordinatesToUiCanvas(overworldIntelHints, inverseCanvasScale);
	if (IsPanelOpen() && mPanel != Panel::StrategicMap) {
		// These screen-space projections were produced by the strategic camera
		// before a character-presentation panel takes ownership of the camera. They
		// are neither current nor useful inside dialogue/inventory/recruitment.
		overworldRegionLabels.clear();
		overworldPartyLabels.clear();
		overworldNodeLabels.clear();
		overworldIntelHints.clear();
	}
	const std::wstring validationLanguage = GetEnvironmentPath(L"DX12_GAME_UI_LANGUAGE");
	if (validationLanguage == L"english" || validationLanguage == L"en") {
		mLanguage = GameUiLanguage::English;
	}
	else if (validationLanguage == L"japanese" || validationLanguage == L"ja") {
		mLanguage = GameUiLanguage::Japanese;
	}
	else if (validationLanguage == L"chinese" || validationLanguage == L"zh") {
		mLanguage = GameUiLanguage::SimplifiedChinese;
	}
	GameUiTickResult result = {};
	mInputBindings = &inputBindings;
	mGamepadConnected = input.gamepadConnected;
	mFeedbackTimer = (std::max)(0.0f, mFeedbackTimer - (std::max)(0.0f, deltaTime));
	mWorldFeedbackTimer = (std::max)(0.0f, mWorldFeedbackTimer - (std::max)(0.0f, deltaTime));
	if (mWorldFeedbackTimer <= 0.0f) mWorldFeedbackPriority = false;
	mOriginArrivalAttentionTimer = (std::max)(0.0f,
		mOriginArrivalAttentionTimer - (std::max)(0.0f, deltaTime));
	mCampaignOutcomes.Advance(IsekaiCampaignOutcomePresentation::CanPresent(focus.campaignOutcomeSurface,
		mWorldFeedbackTimer>0.f && !mWorldFeedbackText.empty(),IsPanelOpen() || mOriginArrivalAttentionTimer>0.f),deltaTime);
	mRoamingTalkCooldown = (std::max)(0.0f, mRoamingTalkCooldown - (std::max)(0.0f, deltaTime));
	mMoveRepeatTimer = (std::max)(0.0f, mMoveRepeatTimer - (std::max)(0.0f, deltaTime));
	const bool roamingInteractActivated = input.interactPressed && !mRoamingInteractWasDown;
	mRoamingInteractWasDown = input.interactPressed;
	const auto cycleHudDensity = [&]() {
		mHudDensity = mHudDensity == GameUiHudDensity::Standard
			? GameUiHudDensity::Minimal
			: (mHudDensity == GameUiHudDensity::Minimal
				? GameUiHudDensity::Expanded
				: GameUiHudDensity::Standard);
		const GameUiTextId feedbackId = mHudDensity == GameUiHudDensity::Minimal
			? GameUiTextId::HudDensityChangedMinimal
			: (mHudDensity == GameUiHudDensity::Expanded
				? GameUiTextId::HudDensityChangedExpanded
				: GameUiTextId::HudDensityChangedStandard);
		ShowWorldFeedback(Localize(feedbackId), kPanelEdge, 1.8f);
	};
	const IsekaiSandboxPlayerRpgProfile& playerRpgProfile = GetIsekaiSandboxPlayerRpgProfile();
	if (focus.isekaiActive && playerRpgProfile.selectionRequired && !playerRpgProfile.confirmed &&
		mPanel != Panel::OriginSelection) {
		OpenPanel(Panel::OriginSelection);
		result.openedPanel = true;
		result.capturesGameplayInput = true;
		if (focus.actor.IsValid()) {
			static constexpr const char* kOriginIds[] = {
				"overworked_coordinator", "repair_shop_tinkerer", "night_shift_cook", "archaeology_dropout",
				"beast_clinic_assistant", "camping_gear_tester", "dojo_sparring_partner", "raid_party_leader"
			};
			static constexpr EcsVoxelSpecies kOriginSpecies[] = {
				EcsVoxelSpecies::Human, EcsVoxelSpecies::Halfling, EcsVoxelSpecies::Beastfolk,
				EcsVoxelSpecies::Foxfolk, EcsVoxelSpecies::Lizardfolk, EcsVoxelSpecies::FrostSpirit,
				EcsVoxelSpecies::Demon, EcsVoxelSpecies::Goblin, EcsVoxelSpecies::Orc
			};
			result.action.kind = GameUiActionKind::PlayerOriginPreview;
			result.action.actor = focus.actor;
			result.action.questId = kOriginIds[mOriginIndex];
			result.action.memberId = static_cast<uint32_t>(kOriginSpecies[mOriginSpeciesIndex]);
			mOriginPreviewDirty = false;
		}
		return result;
	}

	if (mPanel == Panel::None) {
		if (!mNamedCompanionRecruitmentProofOpened &&
			GetEnvironmentFlag(L"DX12_ISEKAI_RPG_NAMED_COMPANION_RECRUITMENT_PROOF", false) &&
			focus.adventurer) {
			// Visual fixture only: it removes two UI-navigation edges after the
			// production focus has selected the real named actor. The ordinary game
			// still requires E -> dialogue -> explicit recruit option.
			mNamedCompanionRecruitmentProofOpened = true;
			OpenPanel(Panel::Recruitment);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
			return result;
		}
		const std::wstring moonhornAccordProof =
			GetEnvironmentPath(L"DX12_ISEKAI_RPG_MOONHORN_ACCORD_PROOF");
		if (!mMoonhornAccordProofOpened && !moonhornAccordProof.empty() &&
			moonhornAccordProof.rfind(L"world_", 0) != 0) {
			mMoonhornAccordProofOpened = true;
			OpenPanel(Panel::MoonhornAccord);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
			return result;
		}
		const std::wstring resonantMiningProof =
			GetEnvironmentPath(L"DX12_ISEKAI_RPG_RESONANT_MINING_PROOF");
		if (!mResonantMiningProofOpened && !resonantMiningProof.empty() &&
			resonantMiningProof.rfind(L"world_", 0) != 0) {
			mResonantMiningProofOpened = true;
			OpenPanel(Panel::ResonantMining);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
			return result;
		}
		const std::wstring ironfordCantProof =
			GetEnvironmentPath(L"DX12_ISEKAI_RPG_IRONFORD_CANT_PROOF");
		if (!mIronfordCantProofOpened && !ironfordCantProof.empty() &&
			ironfordCantProof.rfind(L"world_", 0) != 0) {
			mIronfordCantProofOpened = true;
			OpenPanel(Panel::IronfordCant);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
			return result;
		}
		if (!mFishingProofOpened &&
			!GetEnvironmentPath(L"DX12_ISEKAI_RPG_FISHING_PROOF").empty()) {
			mFishingProofOpened = true;
			OpenPanel(Panel::Fishing);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
			return result;
		}
		if (!mNiaRosterProofOpened &&
			!GetEnvironmentPath(L"DX12_ISEKAI_RPG_NIA_ROSTER_PROOF").empty()) {
			mNiaRosterProofOpened = true;
			OpenPanel(Panel::Dialogue);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
			return result;
		}
		if (!mCompanionFieldAccordProofOpened &&
			!GetEnvironmentPath(L"DX12_ISEKAI_RPG_FIELD_ACCORD_PROOF").empty()) {
			mCompanionFieldAccordProofOpened = true;
			OpenPanel(Panel::CompanionFieldAccord);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
			return result;
		}
		if (!mRelicAssayProofOpened &&
			!GetEnvironmentPath(L"DX12_ISEKAI_RPG_RELIC_ASSAY_PROOF").empty()) {
			mRelicAssayProofOpened = true;
			OpenPanel(Panel::RelicAssay);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
			return result;
		}
		if (!mHalfHouseProofOpened &&
			!GetEnvironmentPath(L"DX12_ISEKAI_RPG_HALF_HOUSE_PROOF").empty()) {
			mHalfHouseProofOpened = true;
			OpenPanel(Panel::HalfHouse);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
			return result;
		}
		if (!mArcanePrimerProofOpened &&
			!GetEnvironmentPath(L"DX12_ISEKAI_RPG_ARCANE_PRIMER_PROOF").empty() &&
			BuildIsekaiSandboxArcanePrimerFeedback().contract == IsekaiSandboxArcanePrimerContract::None) {
			mArcanePrimerProofOpened = true;
			OpenPanel(Panel::ArcanePrimer);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
			return result;
		}
		if (!mSilverCommissionProofOpened &&
			!GetEnvironmentPath(L"DX12_ISEKAI_RPG_SILVER_COMMISSION_PROOF").empty()) {
			mSilverCommissionProofOpened = true;
			OpenPanel(Panel::SilverCommission);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
			return result;
		}
		if (!mProfessionRefinementProofOpened &&
			!GetEnvironmentPath(L"DX12_ISEKAI_RPG_PROFESSION_REFINEMENT_PROOF").empty()) {
			mProfessionRefinementProofOpened = true;
			OpenPanel(Panel::ProfessionRefinement);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
			return result;
		}
		if (!mGuildFieldDispatchProofOpened &&
			!GetEnvironmentPath(L"DX12_ISEKAI_RPG_GUILD_DISPATCH_PROOF").empty()) {
			mGuildFieldDispatchProofOpened = true;
			OpenPanel(Panel::GuildFieldDispatch);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
			return result;
		}
		const bool overworldLayer = focus.isekaiActive && focus.currentLayer == "OverworldMap";
		const int toolbarButton = overworldLayer
			? HitOverworldBottomBarButton(input, mHudDensity == GameUiHudDensity::Minimal)
			: -1;
		if (focus.isekaiActive && input.keyboardPressedVirtualKey == 'C') {
			OpenPanel(Panel::Character);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
			return result;
		}
		if (focus.isekaiActive && input.keyboardPressedVirtualKey == 'P') {
			OpenPanel(Panel::Party);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
			return result;
		}
		if (toolbarButton == 0) {
			OpenPanel(Panel::Inventory);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
			return result;
		}
		if (toolbarButton == 1) {
			OpenPanel(Panel::Party);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
			return result;
		}
		if (toolbarButton == 2) {
			OpenPanel(Panel::StrategicMap);
			result.openedPanel = true;
			result.capturesGameplayInput = true;
			return result;
		}
		if (focus.isekaiActive && input.hudDensityPressed) {
			cycleHudDensity();
			result.capturesGameplayInput = false;
			return result;
		}
		if (toolbarButton == 3 || (focus.isekaiActive && input.cancelPressed)) {
			OpenPanel(Panel::SystemMenu);
			result.openedPanel = true;
			result.capturesGameplayInput = true;
		}
		else if (focus.isekaiActive && input.inventoryPressed) {
			OpenPanel(Panel::Inventory);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
		}
		else if (focus.isekaiActive && focus.currentLayer == "OverworldMap" && input.worldMapPressed) {
			OpenPanel(Panel::StrategicMap);
			result.openedPanel = true;
			result.capturesGameplayInput = true;
		}
		else if (focus.isekaiActive && focus.arena && (input.interactPressed || mSiegeArenaMenuRequested)) {
			const bool requestedSiege = mSiegeArenaMenuRequested && focus.arenaCastleAvailable && !focus.arenaBattleActive;
			mSiegeArenaMenuRequested = false;
			OpenPanel(Panel::Arena);
			mPanelFocus = focus;
			if (requestedSiege) {
				mArenaModeIndex = kArenaCastleMode;
				mSelectedIndex = kArenaCastleMapRow;
			} else if (focus.arenaBattleActive || mArenaModeIndex != kArenaCastleMode) {
				mArenaModeIndex = (std::min)(kArenaCastleMode, static_cast<int>(focus.arenaBattleMode));
			}
			if (focus.arenaBattleActive && focus.arenaBattleMode == kArenaCastleMode &&
				focus.arenaCastleMountedMap && IsekaiSiegeTestMaps::IsKnown(*focus.arenaCastleMountedMap)) {
				mArenaCastleDefending = focus.arenaCastleDefending;
				mArenaCastleMap = static_cast<uint8_t>(*focus.arenaCastleMountedMap);
				mArenaCastleMapInitialized = true;
			} else if (!mArenaCastleMapInitialized) {
				mArenaCastleMap = static_cast<uint8_t>(IsekaiSiegeTestMaps::Preferred());
				mArenaCastleMapInitialized = true;
			}
			mArenaEditingEnemy = false;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
			return result;
		}
		else if (focus.isekaiActive && focus.moonhornAccordContact && input.interactPressed) {
			OpenPanel(Panel::MoonhornAccord);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
			return result;
		}
		else if (focus.isekaiActive && focus.resonantMiningContact && input.interactPressed) {
			OpenPanel(Panel::ResonantMining);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
			return result;
		}
		else if (focus.isekaiActive && focus.ironfordCantContext && input.interactPressed) {
			result.action.kind = GameUiActionKind::IronfordCantInspect;
			result.action.actor = focus.actor;
			result.action.target = focus.target;
			result.action.label = focus.label;
			result.action.questId = focus.ironfordCantContextId;
			result.capturesGameplayInput = true;
		}
		else if (focus.isekaiActive && focus.fishingBank && input.interactPressed) {
			OpenPanel(Panel::Fishing);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
		}
		else if (focus.isekaiActive && focus.relicAssayContact &&
			focus.relicAssayContactId == "ironford_skyforge" && input.interactPressed &&
			BuildIsekaiSandboxIronfordCantFeedback().evidenceMask == 0x7u &&
			!BuildIsekaiSandboxIronfordCantFeedback().licensed) {
			OpenPanel(Panel::IronfordCant);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
		}
		else if (focus.isekaiActive && focus.relicAssayContact && input.interactPressed) {
			OpenPanel(Panel::RelicAssay);
			mPanelFocus = focus;
			mSelectedIndex = focus.relicAssayContactId == "greenfall_apothecary" ? 1
				: focus.relicAssayContactId == "old_ruins_duty_altar" ? 2 : 0;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
		}
		else if (focus.isekaiActive && focus.halfHouseContact && input.interactPressed) {
			OpenPanel(Panel::HalfHouse);
			mPanelFocus = focus;
			mSelectedIndex = focus.halfHouseContactId == "hearth" ? 1
				: focus.halfHouseContactId == "lock" ? 2 : 0;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
		}
		else if (focus.isekaiActive && focus.arcanePrimerContact && input.interactPressed) {
			const IsekaiSandboxArcanePrimerFeedback lesson = BuildIsekaiSandboxArcanePrimerFeedback();
			if (lesson.contract == IsekaiSandboxArcanePrimerContract::None) {
				OpenPanel(Panel::ArcanePrimer);
				mPanelFocus = focus;
				result.openedPanel = true;
			}
			else {
				result.action.kind = GameUiActionKind::ArcanePrimerCertify;
				result.action.actor = focus.actor;
				result.action.target = focus.target;
				result.action.label = focus.label;
				result.action.questId = focus.arcanePrimerContactId;
			}
			result.capturesGameplayInput = true;
		}
		else if (focus.isekaiActive && focus.originProblemContact &&
			(focus.originProblemContactId == "ritual_clerk" ||
			 (focus.originProblemContactId == "old_ruins_seeker" &&
			  GetIsekaiSandboxPlayerRpgProfile().relicShiftPlan == IsekaiSandboxRelicShiftPlan::None) ||
			 (focus.originProblemContactId == "wild_forest_beastfolk_scout" &&
			  GetIsekaiSandboxPlayerRpgProfile().beastClinicPlan == IsekaiSandboxBeastClinicPlan::None)) &&
			input.interactPressed) {
			OpenPanel(Panel::OriginTrouble);
			result.openedPanel = true;
			result.capturesGameplayInput = true;
		}
		else if (focus.isekaiActive && focus.originProblemContact && input.interactPressed) {
			result.action.kind = GameUiActionKind::PlayerOriginTroubleAdvance;
			result.action.actor = focus.actor;
			result.action.target = focus.target;
			result.action.label = focus.label;
			result.action.questId = focus.originProblemContactId;
			result.capturesGameplayInput = true;
		}
		else if (focus.isekaiActive && focus.noticeBoard && input.interactPressed) {
			OpenPanel(Panel::NoticeBoard);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
		}
		else if (focus.isekaiActive && focus.merchant && input.interactPressed) {
			OpenPanel(focus.caravanOffice || focus.waystation || focus.regionalService || focus.merchantSalvageOnly
				? Panel::Merchant : Panel::Dialogue);
			mPanelFocus = focus;
			if (focus.merchantSalvageOnly) {
				const auto market = BuildFocusedTownMarket(focus);
				if (!market.offers.empty()) mFocusedOptionStableId = market.offers.front().offerId;
			}
			if (!focus.state.empty() && !focus.caravanOffice && !focus.waystation && !focus.regionalService && !focus.merchantSalvageOnly) {
				mFeedbackText = UpperAscii(focus.state);
				mFeedbackTimer = 2.4f;
			}
			else {
				// Typed service panels already explain their state and selected action.
				// Do not duplicate their former English composition behind the menu.
				mFeedbackText.clear();
				mFeedbackTimer = 0.0f;
			}
			result.openedPanel = true;
			result.capturesGameplayInput = true;
		}
		else if (focus.isekaiActive && focus.frontierQuartermaster && input.interactPressed) {
			result.action.kind = GameUiActionKind::FrontierAcquireProvision;
			result.action.actor = focus.actor;
			result.action.target = focus.target;
			result.action.label = focus.label;
			result.capturesGameplayInput = true;
		}
		else if (focus.isekaiActive && focus.frontierSurveySite && input.interactPressed) {
			result.action.kind = GameUiActionKind::FrontierSurveySite;
			result.action.actor = focus.actor;
			result.action.target = focus.target;
			result.action.label = focus.label;
			result.action.questId = focus.frontierSiteId;
			result.capturesGameplayInput = true;
		}
		else if (focus.isekaiActive && focus.frontierCamp && input.interactPressed) {
			const IsekaiSandboxFrontierExpeditionFeedback expedition = BuildIsekaiSandboxFrontierExpeditionFeedback();
			result.action.kind = expedition.campEstablished
				? GameUiActionKind::FrontierFortifyCamp
				: GameUiActionKind::FrontierEstablishCamp;
			result.action.actor = focus.actor;
			result.action.target = focus.target;
			result.action.label = focus.label;
			result.action.questId = focus.frontierSiteId;
			result.capturesGameplayInput = true;
		}
		else if (focus.isekaiActive && focus.frontierResourceSite && input.interactPressed) {
			result.action.kind = GameUiActionKind::FrontierGatherResource;
			result.action.actor = focus.actor;
			result.action.target = focus.target;
			result.action.label = focus.label;
			result.action.questId = focus.frontierSiteId;
			result.capturesGameplayInput = true;
		}
		else if (focus.isekaiActive && focus.frontierDeepLair && input.interactPressed) {
			bool rewardReady = false;
			for (const IsekaiSandboxDeepLairFeedback& lair : BuildIsekaiSandboxDeepLairFeedback()) {
				if (lair.lairId == focus.frontierSiteId) {
					rewardReady = lair.rewardReady;
					break;
				}
			}
			result.action.kind = rewardReady
				? GameUiActionKind::FrontierClaimDeepLairCache
				: GameUiActionKind::FrontierAdvanceDeepLair;
			result.action.actor = focus.actor;
			result.action.target = focus.target;
			result.action.label = focus.label;
			result.action.questId = focus.frontierSiteId;
			result.capturesGameplayInput = true;
		}
		else if (focus.isekaiActive && focus.settlementIndustry && input.interactPressed) {
			const bool formulaWorkbench = focus.settlementIndustryId == "greenfall_apothecary" &&
				focus.currentLayer == "GreenfallLocalScene";
			const bool manualAlchemyStation =
				focus.settlementIndustryId.find("greenfall_apothecary_manual_") == 0 &&
				focus.currentLayer == "GreenfallLocalScene";
			const bool trailKitchen = focus.settlementIndustryId == "wild_forest_trail_kitchen" &&
				focus.currentLayer == "WildForestLocalScene";
			if (formulaWorkbench || manualAlchemyStation || trailKitchen) {
				OpenPanel(Panel::Crafting);
				mPanelFocus = focus;
				result.openedPanel = true;
			}
			else {
				result.action.kind = GameUiActionKind::SettlementCollectGoods;
				result.action.actor = focus.actor;
				result.action.target = focus.target;
				result.action.label = focus.label;
				result.action.questId = focus.settlementIndustryId;
			}
			result.capturesGameplayInput = true;
		}
		else if (focus.isekaiActive && focus.tavernRumor && input.interactPressed) {
			OpenPanel(Panel::Dialogue);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
		}
		else if (focus.isekaiActive && focus.guildReport && input.interactPressed) {
			OpenPanel(Panel::Dialogue);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
		}
		else if (focus.isekaiActive && focus.reliefDistribution && input.interactPressed) {
			result.action.kind = GameUiActionKind::ReliefDistributionInteract;
			result.action.actor = focus.actor;
			result.action.target = focus.target;
			result.action.label = focus.label;
			result.capturesGameplayInput = true;
		}
	else if (focus.isekaiActive && focus.adventurer && input.interactPressed) {
		OpenPanel(Panel::Dialogue);
		mPanelFocus = focus;
		result.openedPanel = true;
		result.capturesGameplayInput = true;
	}
		else if (focus.isekaiActive && focus.oldRuinsChest && input.interactPressed) {
			result.action.kind = GameUiActionKind::OldRuinsOpenChest;
			result.action.actor = focus.actor;
			result.action.target = focus.target;
			result.action.label = "Old Ruins Chest - open sealed chest";
			result.capturesGameplayInput = true;
		}
		else if (focus.isekaiActive && focus.companionFieldAccordContact && input.interactPressed) {
			OpenPanel(Panel::CompanionFieldAccord);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
		}
		else if (focus.isekaiActive && focus.restRecover && input.interactPressed) {
			result.action.kind = GameUiActionKind::RestRecover;
			result.action.actor = focus.actor;
			result.action.target = focus.target;
			result.action.label = focus.label.empty() ? "Rest Point - recover health and stamina" : focus.label;
			result.capturesGameplayInput = true;
		}
		else if (focus.isekaiActive && focus.townNpc && input.interactPressed) {
			OpenPanel(Panel::Dialogue);
			mPanelFocus = focus;
			result.openedPanel = true;
			result.capturesGameplayInput = true;
		}
		else if (focus.isekaiActive && focus.roamingEncounter && roamingInteractActivated) {
			if (focus.strategicEngagement) {
				OpenPanel(Panel::Dialogue);
				mPanelFocus = focus;
				mRoamingTalkCooldown = 0.65f;
				result.openedPanel = true;
				result.capturesGameplayInput = true;
				return result;
			}
			const bool talkOnly = focus.roamingParley || IsRoamingEncounterTalkState(focus.state);
			if (talkOnly && mRoamingTalkCooldown > 0.0f) {
				result.capturesGameplayInput = true;
				return result;
			}
			if (talkOnly) {
				OpenPanel(Panel::Dialogue);
				mPanelFocus = focus;
				mRoamingTalkCooldown = 0.65f;
				result.openedPanel = true;
				result.capturesGameplayInput = true;
				return result;
			}
			result.action.kind = GameUiActionKind::RoamingEncounterEngage;
			result.action.actor = focus.actor;
			result.action.target = focus.target;
			result.action.label = focus.label.empty()
				? (talkOnly ? "Roaming Party - talk" : "Roaming Encounter - engage")
				: focus.label;
			if (!talkOnly) {
				mFeedbackText = "ENGAGING ENCOUNTER.";
				mFeedbackTimer = 1.4f;
			}
			result.capturesGameplayInput = true;
		}
		return result;
	}

	result.capturesGameplayInput = true;
	const GameUiFocusContext& interactionFocus = mPanelFocus.actor.IsValid() ? mPanelFocus : focus;
	if (mPanel == Panel::OriginSelection) {
		static constexpr const char* kOriginIds[] = {
			"overworked_coordinator", "repair_shop_tinkerer", "night_shift_cook", "archaeology_dropout",
			"beast_clinic_assistant", "camping_gear_tester", "dojo_sparring_partner", "raid_party_leader"
		};
		static constexpr EcsVoxelSpecies kOriginSpecies[] = {
			EcsVoxelSpecies::Human, EcsVoxelSpecies::Halfling, EcsVoxelSpecies::Beastfolk,
			EcsVoxelSpecies::Foxfolk, EcsVoxelSpecies::Lizardfolk, EcsVoxelSpecies::FrostSpirit,
			EcsVoxelSpecies::Demon, EcsVoxelSpecies::Goblin, EcsVoxelSpecies::Orc
		};
		const auto emitOriginAction = [&](GameUiActionKind kind) {
			GameUiPendingAction action = {};
			action.kind = kind;
			action.actor = focus.actor;
			action.questId = kOriginIds[mOriginIndex];
			action.memberId = static_cast<uint32_t>(kOriginSpecies[mOriginSpeciesIndex]);
			return action;
		};
		const float vw = static_cast<float>((std::max)(1, input.viewportWidth));
		const float vh = static_cast<float>((std::max)(1, input.viewportHeight));
		const float margin = (std::max)(18.0f, vw * 0.018f);
		const float headerBottom = (std::max)(94.0f, vh * 0.13f);
		const float footerTop = vh - (std::max)(90.0f, vh * 0.12f);
		const float leftW = (std::min)(520.0f, vw * 0.34f);
		const float cardGap = 12.0f;
		const float cardW = (leftW - cardGap) * 0.5f;
		const float cardH = (footerTop - headerBottom - cardGap * 3.0f) * 0.25f;
		const float centerX = margin + leftW + 18.0f;
		const float centerW = (std::max)(260.0f, vw * 0.30f);
		const float speciesGap = 7.0f;
		const float speciesW = (centerW - speciesGap * 2.0f) / 3.0f;
		const float speciesH = 34.0f;
		const float speciesTop = footerTop - speciesH * 3.0f - speciesGap * 2.0f;
		const float rightX = centerX + centerW + 18.0f;
		const float rightW = (std::max)(260.0f, vw - margin - rightX);
		const float actionGap = 12.0f;
		const float actionW = (rightW - actionGap) * 0.5f;
		const float languageGroupW = (std::min)(520.0f, (std::max)(330.0f, vw * 0.28f));
		const float languageGap = 8.0f;
		const float languageButtonW = (languageGroupW - languageGap * 2.0f) / 3.0f;
		const float languageX = vw - margin - languageGroupW;
		const float languageY = margin + 15.0f;
		const float languageH = 44.0f;
		const auto currentOriginLanguageIndex = [&]() {
			return mLanguage == GameUiLanguage::English ? 1 :
				(mLanguage == GameUiLanguage::Japanese ? 2 : 0);
		};
		const auto applyOriginLanguage = [&](int index) {
			const int wrapped = (index % 3 + 3) % 3;
			if (wrapped == 1) {
				mLanguage = GameUiLanguage::English;
				mFeedbackText = Localize(GameUiTextId::LanguageChangedEnglish);
			}
			else if (wrapped == 2) {
				mLanguage = GameUiLanguage::Japanese;
				mFeedbackText = Localize(GameUiTextId::LanguageChangedJapanese);
			}
			else {
				mLanguage = GameUiLanguage::SimplifiedChinese;
				mFeedbackText = Localize(GameUiTextId::LanguageChangedChinese);
			}
			mFeedbackTimer = 1.4f;
		};
		bool confirmRequested = false;

		// Hover is a real preview action: the card, 3D body, profession outfit and
		// consequence dossier update together. A click is still required for footer
		// actions, so merely reading a joke can never commit the player's identity.
		if (input.mousePositionValid) {
			for (int index = 0; index < 3; ++index) {
				const float x = languageX + static_cast<float>(index) * (languageButtonW + languageGap);
				if (PointInsideRect(input.mouseX, input.mouseY, x, languageY, languageButtonW, languageH)) {
					mOriginFocusArea = 3;
					break;
				}
			}
			for (int index = 0; index < 8; ++index) {
				const int column = index % 2;
				const int row = index / 2;
				const float x = margin + static_cast<float>(column) * (cardW + cardGap);
				const float y = headerBottom + static_cast<float>(row) * (cardH + cardGap);
				if (PointInsideRect(input.mouseX, input.mouseY, x, y, cardW, cardH)) {
					if (mOriginIndex != index) {
						mOriginIndex = index;
						mOriginPreviewDirty = true;
					}
					mOriginFocusArea = 0;
					break;
				}
			}
		}

		if (input.mousePrimaryPressed && input.mousePositionValid) {
			for (int index = 0; index < 3; ++index) {
				const float x = languageX + static_cast<float>(index) * (languageButtonW + languageGap);
				if (PointInsideRect(input.mouseX, input.mouseY, x, languageY, languageButtonW, languageH)) {
					applyOriginLanguage(index);
					mOriginFocusArea = 3;
					break;
				}
			}
			for (int index = 0; index < 8; ++index) {
				const int column = index % 2;
				const int row = index / 2;
				const float x = margin + static_cast<float>(column) * (cardW + cardGap);
				const float y = headerBottom + static_cast<float>(row) * (cardH + cardGap);
				if (PointInsideRect(input.mouseX, input.mouseY, x, y, cardW, cardH)) {
					if (mOriginIndex != index) mOriginPreviewDirty = true;
					mOriginIndex = index;
					mOriginFocusArea = 0;
					break;
				}
			}
			for (int index = 0; index < 9; ++index) {
				const int column = index % 3;
				const int row = index / 3;
				const float x = centerX + static_cast<float>(column) * (speciesW + speciesGap);
				const float y = speciesTop + static_cast<float>(row) * (speciesH + speciesGap);
				if (PointInsideRect(input.mouseX, input.mouseY, x, y, speciesW, speciesH)) {
					if (mOriginSpeciesIndex != index) mOriginPreviewDirty = true;
					mOriginSpeciesIndex = index;
					mOriginFocusArea = 1;
					break;
				}
			}
			const float actionY = footerTop + 18.0f;
			if (PointInsideRect(input.mouseX, input.mouseY, rightX, actionY, actionW, 52.0f)) {
				mOriginIndex = (mOriginIndex + 5) % 8;
				mOriginSpeciesIndex = (mOriginSpeciesIndex + 5) % 9;
				mOriginFocusArea = 2;
				mOriginActionIndex = 0;
				mOriginPreviewDirty = true;
			}
			else if (PointInsideRect(input.mouseX, input.mouseY,
				rightX + actionW + actionGap, actionY, actionW, 52.0f)) {
				mOriginFocusArea = 2;
				mOriginActionIndex = 1;
				confirmRequested = true;
			}
		}

		const bool navigationHeld = std::fabs(input.moveX) >= 0.25f || std::fabs(input.moveY) >= 0.25f;
		if (!navigationHeld) {
			mMoveRepeatTimer = 0.0f;
		}
		else if (mMoveRepeatTimer <= 0.0f) {
			if (std::fabs(input.moveY) > std::fabs(input.moveX)) {
				mOriginFocusArea = (mOriginFocusArea + (input.moveY > 0.0f ? 3 : 1)) % 4;
			}
			else if (mOriginFocusArea == 0) {
				mOriginIndex = (mOriginIndex + (input.moveX > 0.0f ? 1 : 7)) % 8;
				mOriginPreviewDirty = true;
			}
			else if (mOriginFocusArea == 1) {
				mOriginSpeciesIndex = (mOriginSpeciesIndex + (input.moveX > 0.0f ? 1 : 8)) % 9;
				mOriginPreviewDirty = true;
			}
			else if (mOriginFocusArea == 2) {
				mOriginActionIndex = 1 - mOriginActionIndex;
			}
			else {
				applyOriginLanguage(currentOriginLanguageIndex() + (input.moveX > 0.0f ? 1 : -1));
			}
			mMoveRepeatTimer = 0.18f;
		}
		if (input.interactPressed) {
			if (mOriginFocusArea == 2 && mOriginActionIndex == 0) {
				mOriginIndex = (mOriginIndex + 5) % 8;
				mOriginSpeciesIndex = (mOriginSpeciesIndex + 5) % 9;
				mOriginPreviewDirty = true;
			}
			else if (mOriginFocusArea == 2) {
				confirmRequested = true;
			}
			else if (mOriginFocusArea == 3) {
				applyOriginLanguage(currentOriginLanguageIndex());
			}
			else {
				mOriginFocusArea += 1;
			}
		}
		if (confirmRequested && focus.actor.IsValid()) {
			result.action = emitOriginAction(GameUiActionKind::PlayerOriginConfirm);
			// Preserve a short S0 arrival beat. The regional simulation keeps running,
			// but its large transient banners wait until the player has seen their body,
			// location and first origin problem.
			mOriginArrivalAttentionTimer = 9.0f;
			ClosePanel();
			result.closedPanel = true;
			return result;
		}
		if (mOriginPreviewDirty && focus.actor.IsValid()) {
			result.action = emitOriginAction(GameUiActionKind::PlayerOriginPreview);
			mOriginPreviewDirty = false;
		}
		return result;
	}
	if (mPanel == Panel::Fishing && input.cancelPressed) {
		const IsekaiSandboxFishingFeedback fishing = BuildIsekaiSandboxFishingFeedback();
		if (fishing.phase == IsekaiSandboxFishingPhase::Hooked) {
			result.action.kind = GameUiActionKind::FishingAbort;
			result.action.actor = interactionFocus.actor;
			result.action.target = interactionFocus.target;
			result.action.label = "Greenfall Southwest Riverbank - withdraw live line";
		}
		ClosePanel();
		result.closedPanel = true;
		return result;
	}
	if ((input.cancelPressed && !(mPanel == Panel::SystemMenu &&
		(mSystemMenuPage != SystemMenuPage::Language || mRebindingAction != EcsInputBindingId::Count))) ||
		(mPanel == Panel::Inventory && input.inventoryPressed) ||
		(mPanel == Panel::Party && input.keyboardPressedVirtualKey == 'P') ||
		(mPanel == Panel::Character && input.keyboardPressedVirtualKey == 'C') ||
		(mPanel == Panel::StrategicMap && input.worldMapPressed)) {
		if (mPanel == Panel::NoticeBoard && mCharacterGrowthPromptPending) {
			mCharacterGrowthPromptPending = false;
			const IsekaiSandboxPlayerGrowthFeedback growth =
				BuildIsekaiSandboxPlayerGrowthFeedback();
			if (growth.unspentMilestoneChoices > 0 &&
				growth.selectedPerk == IsekaiSandboxPlayerMilestonePerk::None) {
				OpenPanel(Panel::Character);
				mPanelFocus = interactionFocus;
				mSelectedIndex = 0;
				result.openedPanel = true;
				return result;
			}
		}
		ClosePanel();
		result.closedPanel = true;
		return result;
	}

	if (mPanel == Panel::Fishing) {
		const std::vector<NoticeBoardOption> options = BuildFishingOptions();
		mSelectedIndex = ClampSelection(options.size());
		const float vw = static_cast<float>((std::max)(1, input.viewportWidth));
		const float vh = static_cast<float>((std::max)(1, input.viewportHeight));
		const float margin = (std::max)(24.0f, vw * 0.026f);
		const float panelY = (std::max)(22.0f, vh * 0.025f);
		const float panelW = vw - margin * 2.0f;
		const float cardGap = 16.0f;
		const float cardX = margin + 32.0f;
		const float cardY = panelY + (std::max)(300.0f, vh * 0.35f);
		const float cardW = (panelW - 64.0f - cardGap * 2.0f) / 3.0f;
		const float footerH = (std::max)(70.0f, vh * 0.085f);
		const float cardH = panelY + (vh - panelY * 2.0f) - footerH - cardY - 18.0f;
		bool mouseActivated = false;
		if (input.mousePositionValid) {
			for (int index = 0; index < static_cast<int>(options.size()); ++index) {
				if (PointInsideRect(input.mouseX, input.mouseY,
					cardX + static_cast<float>(index) * (cardW + cardGap), cardY, cardW, cardH)) {
					mSelectedIndex = index;
					mouseActivated = input.mousePrimaryPressed;
					break;
				}
			}
		}
		if (std::fabs(input.moveX) < 0.25f) mMoveRepeatTimer = 0.0f;
		else if (mMoveRepeatTimer <= 0.0f) {
			MoveSelection(input.moveX < 0.0f ? -1 : 1, options.size());
			mMoveRepeatTimer = 0.18f;
		}
		if ((input.interactPressed || mouseActivated) && !options.empty()) {
			const NoticeBoardOption& option = options[static_cast<size_t>(mSelectedIndex)];
			if (!option.enabled) {
				mFeedbackText = LocalizeGameUiRuntimeText(option.disabledFeedback, mLanguage);
				mFeedbackTimer = 3.0f;
			}
			else {
				result.action.kind = option.action;
				result.action.actor = interactionFocus.actor;
				result.action.target = interactionFocus.target;
				result.action.questId = option.questId;
				result.action.label = "Greenfall Southwest Riverbank";
			}
		}
		return result;
	}

	if (mPanel == Panel::IronfordCant) {
		const std::vector<NoticeBoardOption> options = BuildIronfordCantOptions();
		mSelectedIndex = ClampSelection(options.size());
		const float vw = static_cast<float>((std::max)(1, input.viewportWidth));
		const float vh = static_cast<float>((std::max)(1, input.viewportHeight));
		const float margin = (std::max)(24.0f, vw * 0.026f);
		const float panelY = (std::max)(22.0f, vh * 0.025f);
		const float panelH = vh - panelY * 2.0f;
		const float headerH = (std::max)(98.0f, vh * 0.105f);
		const float footerH = (std::max)(76.0f, vh * 0.085f);
		const float contentY = panelY + headerH + 18.0f;
		const float contentH = panelH - headerH - footerH - 30.0f;
		const float gap = 16.0f;
		const float innerW = vw - margin * 2.0f;
		const float leftW = innerW * 0.29f;
		const float centerW = innerW * 0.34f;
		const float rightW = innerW - leftW - centerW - gap * 2.0f;
		const float rightX = margin + leftW + gap + centerW + gap;
		const float cardX = rightX + 16.0f;
		const float cardY = contentY + 82.0f;
		const float cardGap = 16.0f;
		const float cardW = rightW - 32.0f;
		const float cardH = (std::min)(170.0f, (contentH - 106.0f - cardGap * 2.0f) / 3.0f);
		bool mouseActivated = false;
		if (input.mousePositionValid) {
			for (int index = 0; index < static_cast<int>(options.size()); ++index) {
				if (PointInsideRect(input.mouseX, input.mouseY, cardX,
					cardY + static_cast<float>(index) * (cardH + cardGap), cardW, cardH)) {
					mSelectedIndex = index;
					mouseActivated = input.mousePrimaryPressed;
					break;
				}
			}
		}
		if (std::fabs(input.moveY) < 0.25f) mMoveRepeatTimer = 0.0f;
		else if (mMoveRepeatTimer <= 0.0f && !options.empty()) {
			MoveSelection(input.moveY > 0.0f ? -1 : 1, options.size());
			mMoveRepeatTimer = 0.18f;
		}
		if ((input.interactPressed || mouseActivated) && !options.empty()) {
			const NoticeBoardOption& option = options[static_cast<size_t>(mSelectedIndex)];
			if (!option.enabled) {
				mFeedbackText = LocalizeGameUiRuntimeText(option.disabledFeedback, mLanguage);
				mFeedbackTimer = 3.0f;
			}
			else {
				result.action.kind = option.action;
				result.action.actor = interactionFocus.actor;
				result.action.target = interactionFocus.target;
				result.action.questId = option.questId;
				result.action.price = option.price;
				result.action.label = "Ironford Skyforge Forge-Cant Registry";
			}
		}
		return result;
	}

	if (mPanel == Panel::ResonantMining) {
		const std::vector<NoticeBoardOption> options = BuildResonantMiningOptions(interactionFocus);
		mSelectedIndex = ClampSelection(options.size());
		const float vw = static_cast<float>((std::max)(1, input.viewportWidth));
		const float vh = static_cast<float>((std::max)(1, input.viewportHeight));
		const float margin = (std::max)(24.0f, vw * 0.026f);
		const float panelY = (std::max)(22.0f, vh * 0.025f);
		const float headerH = (std::max)(98.0f, vh * 0.105f);
		const float footerH = (std::max)(76.0f, vh * 0.085f);
		const float contentY = panelY + headerH + 18.0f;
		const float contentH = vh - panelY * 2.0f - headerH - footerH - 30.0f;
		const float gap = 16.0f;
		const float innerW = vw - margin * 2.0f;
		const float leftW = innerW * 0.29f;
		const float centerW = innerW * 0.34f;
		const float rightW = innerW - leftW - centerW - gap * 2.0f;
		const float rightX = margin + leftW + gap + centerW + gap;
		const float cardX = rightX + 16.0f;
		const float cardY = contentY + 82.0f;
		const float cardGap = 12.0f;
		const float cardH = options.empty() ? 0.0f :
			(std::min)(164.0f, (contentH - 104.0f - cardGap *
				static_cast<float>((std::max)(0, static_cast<int>(options.size()) - 1))) /
				static_cast<float>(options.size()));
		bool mouseActivated = false;
		if (input.mousePositionValid) {
			for (int index = 0; index < static_cast<int>(options.size()); ++index) {
				if (PointInsideRect(input.mouseX, input.mouseY, cardX,
					cardY + static_cast<float>(index) * (cardH + cardGap), rightW - 32.0f, cardH)) {
					mSelectedIndex = index;
					mouseActivated = input.mousePrimaryPressed;
					break;
				}
			}
		}
		if (std::fabs(input.moveY) < 0.25f) mMoveRepeatTimer = 0.0f;
		else if (mMoveRepeatTimer <= 0.0f && !options.empty()) {
			MoveSelection(input.moveY > 0.0f ? -1 : 1, options.size());
			mMoveRepeatTimer = 0.18f;
		}
		if ((input.interactPressed || mouseActivated) && !options.empty()) {
			const NoticeBoardOption& option = options[static_cast<size_t>(mSelectedIndex)];
			if (!option.enabled) {
				mFeedbackText = LocalizeGameUiRuntimeText(option.disabledFeedback, mLanguage);
				mFeedbackTimer = 3.0f;
			}
			else {
				result.action.kind = option.action;
				result.action.actor = interactionFocus.actor;
				result.action.target = interactionFocus.target;
				result.action.questId = option.questId;
				result.action.label = interactionFocus.resonantMiningNodeId.empty()
					? "ringing_seam" : interactionFocus.resonantMiningNodeId;
			}
		}
		return result;
	}

	if (mPanel == Panel::MoonhornAccord) {
		GameUiFocusContext accordFocus = interactionFocus;
		const std::wstring proof = GetEnvironmentPath(L"DX12_ISEKAI_RPG_MOONHORN_ACCORD_PROOF");
		if (accordFocus.moonhornAccordStationId.empty()) {
			accordFocus.moonhornAccordStationId = proof == L"panel_active" ? "wind_chime" : "moonhorn_shelter";
		}
		const std::vector<NoticeBoardOption> options = BuildMoonhornAccordOptions(accordFocus);
		mSelectedIndex = ClampSelection(options.size());
		const float vw = static_cast<float>((std::max)(1, input.viewportWidth));
		const float vh = static_cast<float>((std::max)(1, input.viewportHeight));
		const float margin = (std::max)(24.0f, vw * 0.026f);
		const float panelY = (std::max)(22.0f, vh * 0.025f);
		const float headerH = (std::max)(98.0f, vh * 0.105f);
		const float footerH = (std::max)(76.0f, vh * 0.085f);
		const float contentY = panelY + headerH + 18.0f;
		const float contentH = vh - panelY * 2.0f - headerH - footerH - 30.0f;
		const float gap = 16.0f;
		const float innerW = vw - margin * 2.0f;
		const float leftW = innerW * 0.29f;
		const float centerW = innerW * 0.34f;
		const float rightW = innerW - leftW - centerW - gap * 2.0f;
		const float rightX = margin + leftW + gap + centerW + gap;
		const float cardX = rightX + 16.0f;
		const float cardY = contentY + 82.0f;
		const float cardGap = 12.0f;
		const float cardH = options.empty() ? 0.0f :
			(std::min)(164.0f, (contentH - 104.0f - cardGap *
				static_cast<float>((std::max)(0, static_cast<int>(options.size()) - 1))) /
				static_cast<float>(options.size()));
		bool mouseActivated = false;
		if (input.mousePositionValid) {
			for (int index = 0; index < static_cast<int>(options.size()); ++index) {
				if (PointInsideRect(input.mouseX, input.mouseY, cardX,
					cardY + static_cast<float>(index) * (cardH + cardGap), rightW - 32.0f, cardH)) {
					mSelectedIndex = index;
					mouseActivated = input.mousePrimaryPressed;
					break;
				}
			}
		}
		if (std::fabs(input.moveY) < 0.25f) mMoveRepeatTimer = 0.0f;
		else if (mMoveRepeatTimer <= 0.0f && !options.empty()) {
			MoveSelection(input.moveY > 0.0f ? -1 : 1, options.size());
			mMoveRepeatTimer = 0.18f;
		}
		if ((input.interactPressed || mouseActivated) && !options.empty()) {
			const NoticeBoardOption& option = options[static_cast<size_t>(mSelectedIndex)];
			if (!option.enabled) {
				mFeedbackText = LocalizeGameUiRuntimeText(option.disabledFeedback, mLanguage);
				mFeedbackTimer = 3.0f;
			}
			else {
				result.action.kind = option.action;
				result.action.actor = accordFocus.actor;
				result.action.target = accordFocus.target;
				result.action.questId = option.questId;
				result.action.label = accordFocus.moonhornAccordStationId;
			}
		}
		return result;
	}

	if (mPanel == Panel::ArcanePrimer) {
		const std::vector<NoticeBoardOption> options = BuildArcanePrimerOptions();
		mSelectedIndex = ClampSelection(options.size());
		const float vw = static_cast<float>((std::max)(1, input.viewportWidth));
		const float vh = static_cast<float>((std::max)(1, input.viewportHeight));
		const float panelW = (std::min)(940.0f, vw * 0.58f);
		const float panelX = vw - panelW - 28.0f;
		const float cardGap = 12.0f;
		const float cardX = panelX + 28.0f;
		const float cardY = (std::max)(188.0f, vh * 0.205f);
		const float cardW = (panelW - 56.0f - cardGap * 2.0f) / 3.0f;
		const float cardH = (std::min)(420.0f, vh * 0.48f);
		bool mouseActivated = false;
		if (input.mousePositionValid) {
			for (int index = 0; index < static_cast<int>(options.size()); ++index) {
				if (PointInsideRect(input.mouseX, input.mouseY,
					cardX + static_cast<float>(index) * (cardW + cardGap), cardY, cardW, cardH)) {
					mSelectedIndex = index;
					mouseActivated = input.mousePrimaryPressed;
					break;
				}
			}
		}
		if (std::fabs(input.moveX) < 0.25f) {
			mMoveRepeatTimer = 0.0f;
		}
		else if (mMoveRepeatTimer <= 0.0f) {
			MoveSelection(input.moveX < 0.0f ? -1 : 1, options.size());
			mMoveRepeatTimer = 0.18f;
		}
		if ((input.interactPressed || mouseActivated) && !options.empty()) {
			const NoticeBoardOption& option = options[static_cast<size_t>(mSelectedIndex)];
			if (!option.enabled) {
				mFeedbackText = LocalizeGameUiRuntimeText(option.disabledFeedback, mLanguage);
				mFeedbackTimer = 2.8f;
				return result;
			}
			result.action.kind = option.action;
			result.action.actor = interactionFocus.actor;
			result.action.target = interactionFocus.target;
			result.action.questId = option.questId;
			result.action.price = option.price;
			ClosePanel();
			result.closedPanel = true;
		}
		return result;
	}

	if (mPanel == Panel::HalfHouse) {
		const std::vector<NoticeBoardOption> options = BuildHalfHouseOptions(interactionFocus);
		mSelectedIndex = ClampSelection(options.size());
		const float vw = static_cast<float>((std::max)(1, input.viewportWidth));
		const float vh = static_cast<float>((std::max)(1, input.viewportHeight));
		const float panelW = (std::min)(1040.0f, vw * 0.62f);
		const float panelX = vw - panelW - 28.0f;
		const float cardGap = 14.0f;
		const float cardX = panelX + 30.0f;
		const float cardY = (std::max)(220.0f, vh * 0.225f);
		const float cardW = options.size() == 1u ? panelW - 60.0f
			: (panelW - 60.0f - cardGap * 2.0f) / 3.0f;
		const float cardH = options.size() == 1u ? (std::min)(330.0f, vh * 0.34f)
			: (std::min)(475.0f, vh * 0.49f);
		bool mouseActivated = false;
		if (input.mousePositionValid) {
			for (int index = 0; index < static_cast<int>(options.size()); ++index) {
				if (PointInsideRect(input.mouseX, input.mouseY,
					cardX + static_cast<float>(index) * (cardW + cardGap), cardY, cardW, cardH)) {
					mSelectedIndex = index;
					mouseActivated = input.mousePrimaryPressed;
					break;
				}
			}
		}
		if (std::fabs(input.moveX) < 0.25f) mMoveRepeatTimer = 0.0f;
		else if (mMoveRepeatTimer <= 0.0f) {
			MoveSelection(input.moveX < 0.0f ? -1 : 1, options.size());
			mMoveRepeatTimer = 0.18f;
		}
		if ((input.interactPressed || mouseActivated) && !options.empty()) {
			const NoticeBoardOption& option = options[static_cast<size_t>(mSelectedIndex)];
			if (!option.enabled) {
				mFeedbackText = LocalizeGameUiRuntimeText(option.disabledFeedback, mLanguage);
				mFeedbackTimer = 3.2f;
				return result;
			}
			result.action.kind = option.action;
			result.action.actor = interactionFocus.actor;
			result.action.target = interactionFocus.target;
			result.action.questId = option.questId;
			result.action.price = option.price;
			ClosePanel();
			result.closedPanel = true;
		}
		return result;
	}

	if (mPanel == Panel::RelicAssay) {
		const std::vector<NoticeBoardOption> options = BuildRelicAssayOptions(interactionFocus);
		mSelectedIndex = ClampSelection(options.size());
		const float vw = static_cast<float>((std::max)(1, input.viewportWidth));
		const float vh = static_cast<float>((std::max)(1, input.viewportHeight));
		const float panelW = (std::min)(1180.0f, vw * 0.68f);
		const float panelX = vw - panelW - 28.0f;
		const float cardGap = 14.0f;
		const float cardX = panelX + 30.0f;
		const float cardY = (std::max)(250.0f, vh * 0.25f);
		const float cardW = options.size() == 1u ? panelW - 60.0f
			: (panelW - 60.0f - cardGap * 2.0f) / 3.0f;
		const float cardH = options.size() == 1u ? (std::min)(340.0f, vh * 0.34f)
			: (std::min)(520.0f, vh * 0.50f);
		bool mouseActivated = false;
		if (input.mousePositionValid) {
			for (int index = 0; index < static_cast<int>(options.size()); ++index) {
				if (PointInsideRect(input.mouseX, input.mouseY,
					cardX + static_cast<float>(index) * (cardW + cardGap), cardY, cardW, cardH)) {
					mSelectedIndex = index;
					mouseActivated = input.mousePrimaryPressed;
					break;
				}
			}
		}
		if (std::fabs(input.moveX) < 0.25f) mMoveRepeatTimer = 0.0f;
		else if (mMoveRepeatTimer <= 0.0f) {
			MoveSelection(input.moveX < 0.0f ? -1 : 1, options.size());
			mMoveRepeatTimer = 0.18f;
		}
		if ((input.interactPressed || mouseActivated) && !options.empty()) {
			const NoticeBoardOption& option = options[static_cast<size_t>(mSelectedIndex)];
			if (!option.enabled) {
				mFeedbackText = LocalizeGameUiRuntimeText(option.disabledFeedback, mLanguage);
				mFeedbackTimer = 3.2f;
				return result;
			}
			result.action.kind = option.action;
			result.action.actor = interactionFocus.actor;
			result.action.target = interactionFocus.target;
			result.action.questId = option.questId;
			result.action.price = option.price;
			ClosePanel();
			result.closedPanel = true;
		}
		return result;
	}

	if (mPanel == Panel::CompanionFieldAccord) {
		const std::vector<NoticeBoardOption> options = BuildCompanionFieldAccordOptions();
		const IsekaiSandboxCompanionFieldAccordFeedback accord =
			BuildIsekaiSandboxCompanionFieldAccordFeedback();
		mSelectedIndex = ClampSelection(options.size());
		const float vh = static_cast<float>((std::max)(1, input.viewportHeight));
		const float listX = 28.0f;
		const float listY = (std::max)(174.0f, vh * 0.21f);
		const float cardW = (std::min)(650.0f, static_cast<float>(input.viewportWidth) * 0.40f);
		const float cardH = (!accord.active && !accord.certified) ? 164.0f : 116.0f;
		const float cardGap = 12.0f;
		const float actionY = (!accord.active && !accord.certified) ? listY : listY + 246.0f;
		bool mouseActivated = false;
		if (input.mousePositionValid) {
			for (int index = 0; index < static_cast<int>(options.size()); ++index) {
				if (PointInsideRect(input.mouseX, input.mouseY, listX,
					actionY + static_cast<float>(index) * (cardH + cardGap), cardW, cardH)) {
					mSelectedIndex = index;
					mouseActivated = input.mousePrimaryPressed;
					break;
				}
			}
		}
		if (std::fabs(input.moveY) < 0.25f) mMoveRepeatTimer = 0.0f;
		else if (mMoveRepeatTimer <= 0.0f) {
			MoveSelection(input.moveY > 0.0f ? -1 : 1, options.size());
			mMoveRepeatTimer = 0.18f;
		}
		if ((input.interactPressed || mouseActivated) && !options.empty()) {
			const NoticeBoardOption& option = options[static_cast<size_t>(mSelectedIndex)];
			if (option.questId == "close_field_accord") {
				ClosePanel();
				result.closedPanel = true;
			}
			else if (!option.enabled) {
				mFeedbackText = option.disabledFeedback;
				mFeedbackTimer = 3.0f;
			}
			else {
				result.action.kind = option.action;
				result.action.actor = interactionFocus.actor;
				result.action.target = interactionFocus.target;
				result.action.questId = option.questId;
				result.action.label = "Nia Rainpaw - Moonpath campfire field accord";
				ClosePanel();
				result.closedPanel = true;
			}
		}
		return result;
	}

	// Dialogue and recruitment are rendered in BuildFrameDrawData below.  Keep this
	// input path free of draw commands (which also depend on render-only locals).
	if (mPanel == Panel::Crafting) {
		if (crafting.manualAlchemyFacility) {
			const int optionCount = static_cast<int>(crafting.manualOptions.size());
			mSelectedIndex = optionCount > 0
				? (std::clamp)(mSelectedIndex, 0, optionCount - 1) : 0;
			const float vw = static_cast<float>((std::max)(1, input.viewportWidth));
			const float vh = static_cast<float>((std::max)(1, input.viewportHeight));
			const float margin = (std::max)(20.0f, vw * 0.018f);
			const float headerBottom = (std::max)(112.0f, vh * 0.12f);
			const float footerTop = vh - (std::max)(78.0f, vh * 0.085f);
			const float rightX = vw * 0.67f;
			const float cardY = headerBottom + 76.0f;
			const float cardGap = 16.0f;
			const float cardH = (footerTop - cardY - 34.0f - cardGap * 2.0f) / 3.0f;
			bool clickedAction = false;
			if (input.mousePositionValid && crafting.manualAlchemyActive &&
				crafting.manualAtCorrectStation) {
				for (int index = 0; index < optionCount; ++index) {
					if (PointInsideRect(input.mouseX, input.mouseY, rightX + 22.0f,
						cardY + static_cast<float>(index) * (cardH + cardGap),
						vw - margin - rightX - 44.0f, cardH)) {
						mSelectedIndex = index;
						clickedAction = input.mousePrimaryPressed;
						break;
					}
				}
			}
			else if (input.mousePositionValid && !crafting.manualAlchemyActive) {
				clickedAction = input.mousePrimaryPressed && PointInsideRect(
					input.mouseX, input.mouseY, rightX + 22.0f,
					footerTop - 92.0f, vw - margin - rightX - 44.0f, 58.0f);
			}
			if (std::fabs(input.moveY) < 0.25f) mMoveRepeatTimer = 0.0f;
			else if (mMoveRepeatTimer <= 0.0f && optionCount > 0) {
				mSelectedIndex = (mSelectedIndex + (input.moveY > 0.0f ? -1 : 1) + optionCount) % optionCount;
				mMoveRepeatTimer = 0.18f;
			}
			if (input.interactPressed || clickedAction) {
				if (!crafting.manualAlchemyActive) {
					if (crafting.manualCanBegin) {
						result.action.kind = GameUiActionKind::ManualAlchemyBegin;
						result.action.actor = interactionFocus.actor;
						result.action.target = interactionFocus.target;
						result.action.label = crafting.manualStationId;
						result.action.questId = "begin_manual_moonleaf_batch";
						mFeedbackText = "REAGENTS COMMITTED · WORKSHOP CLOCK LIVE";
						mFeedbackTimer = 1.4f;
					}
					else {
						mFeedbackText = crafting.manualDisabledFeedback;
						mFeedbackTimer = 2.6f;
					}
				}
				else if (crafting.manualAtCorrectStation && optionCount > 0) {
					const auto& option = crafting.manualOptions[static_cast<size_t>(mSelectedIndex)];
					result.action.kind = GameUiActionKind::ManualAlchemyStep;
					result.action.actor = interactionFocus.actor;
					result.action.target = interactionFocus.target;
					result.action.label = crafting.manualStationId;
					result.action.questId = option.actionId;
					ClosePanel();
					result.closedPanel = true;
				}
				else {
					mFeedbackText = crafting.manualDisabledFeedback;
					mFeedbackTimer = 2.6f;
				}
			}
			return result;
		}
		const bool campKitchen = crafting.immediateUseFacility;
		const int recipeCount = static_cast<int>(crafting.recipes.size());
		mSelectedIndex = recipeCount > 0
			? (std::max)(0, (std::min)(mSelectedIndex, recipeCount - 1)) : 0;
		const float vw = static_cast<float>((std::max)(1, input.viewportWidth));
		const float vh = static_cast<float>((std::max)(1, input.viewportHeight));
		const float margin = (std::max)(20.0f, vw * 0.018f);
		const float headerBottom = (std::max)(112.0f, vh * 0.12f);
		const float footerTop = vh - (std::max)(78.0f, vh * 0.085f);
		const float leftW = vw * 0.34f;
		const float rightX = vw * 0.67f;
		const float cardGap = 12.0f;
		const float cardY = headerBottom + 62.0f;
		const float cardH = (footerTop - cardY - cardGap * 2.0f - 18.0f) / 3.0f;
		bool clickedCard = false;
		bool clickedAction = false;
		if (input.mousePositionValid) {
			for (int index = 0; index < recipeCount; ++index) {
				if (PointInsideRect(input.mouseX, input.mouseY, margin + 18.0f,
					cardY + static_cast<float>(index) * (cardH + cardGap), leftW - 36.0f, cardH)) {
					mSelectedIndex = index;
					clickedCard = input.mousePrimaryPressed;
					break;
				}
			}
			clickedAction = input.mousePrimaryPressed && PointInsideRect(
				input.mouseX, input.mouseY, rightX + 24.0f,
				footerTop - 94.0f, vw - margin - rightX - 48.0f, 56.0f);
		}
		if (std::fabs(input.moveY) < 0.25f) mMoveRepeatTimer = 0.0f;
		else if (mMoveRepeatTimer <= 0.0f && recipeCount > 0) {
			mSelectedIndex = (mSelectedIndex + (input.moveY > 0.0f ? -1 : 1) + recipeCount) % recipeCount;
			mMoveRepeatTimer = 0.18f;
		}
		if ((input.interactPressed || clickedAction) && !clickedCard && recipeCount > 0) {
			const auto& recipe = crafting.recipes[static_cast<size_t>(mSelectedIndex)];
			if (recipe.canCraft) {
				result.action.kind = GameUiActionKind::CraftingCreateItem;
				result.action.actor = interactionFocus.actor;
				result.action.target = interactionFocus.target;
				result.action.questId = recipe.recipeId;
				result.action.label = (campKitchen ? "Wild Forest Trail Kitchen - " :
					"Moonleaf Apothecary - ") + recipe.name;
				mFeedbackText = campKitchen
					? "THE PARTY SHARES THIS MEAL NOW."
					: "THE APOTHECARY STARTS ONE BATCH.";
				mFeedbackTimer = 1.2f;
			}
			else {
				mFeedbackText = recipe.disabledFeedback;
				mFeedbackTimer = 2.4f;
			}
		}
		return result;
	}

	if (mPanel == Panel::Party) {
		if (input.inventoryPressed || input.keyboardPressedVirtualKey == 'I') {
			OpenPanel(Panel::Inventory);
			mPanelFocus = interactionFocus;
			result.openedPanel = true;
			return result;
		}
		const IsekaiSandboxNamedCompanionFeedback companion =
			BuildIsekaiSandboxNamedCompanionFeedback();
		const IsekaiSandboxPellaPartnershipFeedback pella =
			BuildIsekaiSandboxPellaPartnershipFeedback();
		mRpgFocusArea = (std::max)(0, (std::min)(mRpgFocusArea, 2));
		const int optionCount = mRpgFocusArea == 0 ? 2 : mRpgFocusArea == 1 ? 4 : 0;
		mSelectedIndex = optionCount > 0
			? (std::max)(0, (std::min)(mSelectedIndex, optionCount - 1)) : 0;
		const float vw = static_cast<float>((std::max)(1, input.viewportWidth));
		const float vh = static_cast<float>((std::max)(1, input.viewportHeight));
		const PartyPanelLayout layout = BuildPartyPanelLayout(vw, vh);
		bool clickedRoster = false;
		bool clickedOption = false;
		if (input.mousePositionValid) {
			for (int memberIndex = 0; memberIndex < 3; ++memberIndex) {
				const float y = layout.rosterY + static_cast<float>(memberIndex) *
					(layout.rosterCardHeight + layout.rosterGap);
				if (PointInsideRect(input.mouseX, input.mouseY,
					layout.rosterX, y, layout.rosterWidth, layout.rosterCardHeight)) {
					if (input.mousePrimaryPressed) {
						mRpgFocusArea = memberIndex;
						mSelectedIndex = 0;
						clickedRoster = true;
					}
					break;
				}
			}
			const int commandCount = mRpgFocusArea == 0 ? 2 : mRpgFocusArea == 1 ? 3 : 0;
			for (int index = 0; index < commandCount; ++index) {
				const float y = layout.commandY + static_cast<float>(index) *
					(layout.commandHeight + layout.commandGap);
				if (PointInsideRect(input.mouseX, input.mouseY,
					layout.detailX, y, layout.detailWidth, layout.commandHeight)) {
					mSelectedIndex = index;
					clickedOption = input.mousePrimaryPressed;
					break;
				}
			}
			if (mRpgFocusArea == 1 && PointInsideRect(input.mouseX, input.mouseY,
				layout.detailX, layout.utilityY, layout.detailWidth, layout.utilityHeight)) {
				mSelectedIndex = 3;
				clickedOption = input.mousePrimaryPressed;
			}
		}
		if (std::fabs(input.moveY) < 0.25f && std::fabs(input.moveX) < 0.25f) {
			mMoveRepeatTimer = 0.0f;
		}
		else if (mMoveRepeatTimer <= 0.0f) {
			if (std::fabs(input.moveX) >= std::fabs(input.moveY)) {
				mRpgFocusArea = (mRpgFocusArea + (input.moveX > 0.0f ? 1 : 2)) % 3;
				mSelectedIndex = 0;
			}
			else {
				const int focusedOptionCount = mRpgFocusArea == 0 ? 2 : mRpgFocusArea == 1 ? 4 : 0;
				if (focusedOptionCount > 0) {
					MoveSelection(input.moveY > 0.0f ? -1 : 1, focusedOptionCount);
				}
			}
			mMoveRepeatTimer = 0.18f;
		}
		if ((input.interactPressed || clickedOption) && !clickedRoster) {
			if (mRpgFocusArea == 0) {
				OpenPanel(mSelectedIndex == 0 ? Panel::Character : Panel::Inventory);
				mPanelFocus = interactionFocus;
				result.openedPanel = true;
				return result;
			}
			if (mRpgFocusArea == 2) {
				mFeedbackText = pella.joined
					? (mLanguage == GameUiLanguage::English
						? "This specialist has no adjustable standing order."
						: mLanguage == GameUiLanguage::Japanese
							? "この専門家には変更可能な常設命令がない。"
							: "这名专员没有可调整的常驻命令。")
					: (mLanguage == GameUiLanguage::English
						? "This member has not joined the party."
						: mLanguage == GameUiLanguage::Japanese
							? "この隊員はまだ加入していない。"
							: "该成员尚未加入队伍。");
				mFeedbackTimer = 2.4f;
				return result;
			}
			if (mSelectedIndex == 3) {
				if (!companion.joined) {
					mFeedbackText = mLanguage == GameUiLanguage::English
						? "This member has not joined the party."
						: mLanguage == GameUiLanguage::Japanese
							? "この隊員はまだ加入していない。"
							: "该成员尚未加入队伍。";
					mFeedbackTimer = 2.4f;
					return result;
				}
				OpenPanel(Panel::Inventory);
				mPanelFocus = interactionFocus;
				result.openedPanel = true;
				return result;
			}
			if (!companion.joined) {
				mFeedbackText = mLanguage == GameUiLanguage::English
					? "This member has not joined the party."
					: mLanguage == GameUiLanguage::Japanese
						? "この隊員はまだ加入していない。"
						: "该成员尚未加入队伍。";
				mFeedbackTimer = 2.8f;
				return result;
			}
			static constexpr const char* kModeIds[] = {
				"full_assist", "defensive_follow", "reserve"
			};
			result.action.kind = GameUiActionKind::CompanionTravelMode;
			result.action.actor = interactionFocus.actor;
			result.action.target = interactionFocus.target;
			result.action.questId = kModeIds[mSelectedIndex];
			result.action.label = std::string("Party deployment - ") + kModeIds[mSelectedIndex];
			mFeedbackText = mLanguage == GameUiLanguage::English
				? "Deployment updated."
				: mLanguage == GameUiLanguage::Japanese
					? "配備を更新した。"
					: "部署已更新。";
			mFeedbackTimer = 2.4f;
		}
		return result;
	}


	if (mPanel == Panel::Character) {
		if (input.inventoryPressed || input.keyboardPressedVirtualKey == 'I') {
			OpenPanel(Panel::Inventory);
			mPanelFocus = interactionFocus;
			result.openedPanel = true;
			return result;
		}
		const IsekaiSandboxPlayerGrowthFeedback growth = BuildIsekaiSandboxPlayerGrowthFeedback();
		mSelectedIndex = (std::max)(0, (std::min)(mSelectedIndex, 1));
		const float vw = static_cast<float>((std::max)(1, input.viewportWidth));
		const float vh = static_cast<float>((std::max)(1, input.viewportHeight));
		const float margin = (std::max)(20.0f, vw * 0.018f);
		const float headerBottom = (std::max)(112.0f, vh * 0.12f);
		const float footerTop = vh - (std::max)(78.0f, vh * 0.085f);
		const float leftW = vw * 0.38f;
		const float centerX = margin + leftW + 16.0f;
		const float centerW = vw * 0.27f;
		const float rightX = centerX + centerW + 16.0f;
		const float rightW = vw - margin - rightX;
		const float perkY = headerBottom + 84.0f;
		const float perkGap = 14.0f;
		const float perkH = (footerTop - perkY - perkGap - 78.0f) * 0.5f;
		bool mouseActivated = false;
		bool characterPointerMoved = false;
		if (input.mousePositionValid) {
			characterPointerMoved = !mCharacterPointerInitialized ||
				std::fabs(input.mouseX - mCharacterPointerX) > 0.5f ||
				std::fabs(input.mouseY - mCharacterPointerY) > 0.5f;
			mCharacterPointerX = input.mouseX;
			mCharacterPointerY = input.mouseY;
			mCharacterPointerInitialized = true;
		}
		else {
			mCharacterPointerInitialized = false;
		}
		if (input.mousePositionValid && (characterPointerMoved || input.mousePrimaryPressed)) {
			for (int index = 0; index < 2; ++index) {
				if (PointInsideRect(input.mouseX, input.mouseY, rightX + 20.0f,
					perkY + static_cast<float>(index) * (perkH + perkGap), rightW - 40.0f, perkH)) {
					mSelectedIndex = index;
					mouseActivated = input.mousePrimaryPressed;
					break;
				}
			}
		}
		if (std::fabs(input.moveY) < 0.25f && std::fabs(input.moveX) < 0.25f) {
			mMoveRepeatTimer = 0.0f;
		}
		else if (mMoveRepeatTimer <= 0.0f) {
			mSelectedIndex = 1 - mSelectedIndex;
			mMoveRepeatTimer = 0.18f;
		}
		if (input.interactPressed || mouseActivated) {
			if (growth.unspentMilestoneChoices > 0 &&
				growth.selectedPerk == IsekaiSandboxPlayerMilestonePerk::None) {
				result.action.kind = GameUiActionKind::CharacterChooseMilestone;
				result.action.questId = mSelectedIndex == 0
					? "pack_mules_revenge" : "read_the_fine_print";
				result.action.label = mSelectedIndex == 0
					? "Character growth - Pack Mule's Revenge"
					: "Character growth - Read the Fine Print";
			}
			else {
				mFeedbackText = growth.selectedPerk == IsekaiSandboxPlayerMilestonePerk::None
					? "COMPLETE A MEANINGFUL CHALLENGE TO EARN A MILESTONE."
					: "YOUR FIRST MILESTONE IS ALREADY PART OF THIS LIFE.";
				mFeedbackTimer = 2.2f;
			}
		}
		return result;
	}

	if (mPanel == Panel::Inventory) {
		if (input.keyboardPressedVirtualKey == 'C') {
			OpenPanel(Panel::Character);
			mPanelFocus = interactionFocus;
			result.openedPanel = true;
			return result;
		}
		const float vw = static_cast<float>((std::max)(1, input.viewportWidth));
		const float vh = static_cast<float>((std::max)(1, input.viewportHeight));
		const float margin = (std::max)(20.0f, vw * 0.018f);
		const float headerBottom = (std::max)(112.0f, vh * 0.12f);
		const float footerTop = vh - (std::max)(78.0f, vh * 0.085f);
		const float leftW = vw * 0.38f;
		const float centerX = margin + leftW + 16.0f;
		const float centerW = vw * 0.27f;
		const float rightX = centerX + centerW + 16.0f;
		const float rightW = vw - margin - rightX;
		bool filterChanged = false;
		if (input.keyboardPressedVirtualKey == 'Q') {
			mInventoryFilterIndex = (mInventoryFilterIndex + 1) % static_cast<int>(kInventoryFilterLabels.size());
			mInventorySlotFilter = -1;
			filterChanged = true;
		}
		if (input.keyboardPressedVirtualKey == 'F') {
			mInventorySlotFilter = (mInventorySlotFilter + 2) % 5 - 1;
			filterChanged = true;
		}
		if (input.keyboardPressedVirtualKey == 'R') {
			mInventorySortIndex = (mInventorySortIndex + 1) % static_cast<int>(kInventorySortLabels.size());
			filterChanged = true;
		}
		const float filterGap = 6.0f;
		const float filterX = margin + 18.0f;
		const float filterY = headerBottom + 50.0f;
		const float filterW = (leftW - 36.0f - filterGap * 4.0f) / 5.0f;
		const float sortX = margin + leftW - 158.0f;
		const float sortY = headerBottom + 9.0f;
		if (input.mousePositionValid) {
			if (input.mousePrimaryPressed) {
				for (int filter = 0; filter < 5; ++filter) {
					if (PointInsideRect(input.mouseX, input.mouseY,
						filterX + static_cast<float>(filter) * (filterW + filterGap), filterY, filterW, 34.0f)) {
						mInventoryFilterIndex = filter;
						mInventorySlotFilter = -1;
						filterChanged = true;
						break;
					}
				}
				if (PointInsideRect(input.mouseX, input.mouseY, sortX, sortY, 142.0f, 32.0f)) {
					mInventorySortIndex = (mInventorySortIndex + 1) % static_cast<int>(kInventorySortLabels.size());
					filterChanged = true;
				}
				for (int slot=0; slot<4; ++slot) {
					const auto box = InventorySlotBox(slot,centerX,centerW,headerBottom);
					if (PointInsideRect(input.mouseX,input.mouseY,box.x,box.y,box.w,box.h)) {
						mInventorySlotFilter = mInventorySlotFilter == slot ? -1 : slot;
						filterChanged = true;
						break;
					}
				}
			}
		}
		if (filterChanged) mSelectedIndex = 0;
		const std::vector<size_t> visibleItems = BuildVisibleInventoryItemIndices(
			inventory, mInventoryFilterIndex, mInventorySortIndex, mInventorySlotFilter);
		mSelectedIndex = visibleItems.empty() ? 0 :
			(std::max)(0, (std::min)(mSelectedIndex, static_cast<int>(visibleItems.size()) - 1));
		const int pageCapacity = InventoryPageCapacity(headerBottom,footerTop);
		const int itemCount = static_cast<int>(visibleItems.size());
		const float pagerX = margin+leftW-kInventoryPagerWidth-18.f;
		const float pagerY = footerTop-109.f;
		int pageDelta = input.keyboardPressedVirtualKey == VK_PRIOR ? -1 : input.keyboardPressedVirtualKey == VK_NEXT ? 1 : 0;
		if (input.mousePositionValid && input.mousePrimaryPressed && itemCount > pageCapacity &&
			PointInsideRect(input.mouseX,input.mouseY,pagerX,pagerY,kInventoryPagerWidth,28.f))
			pageDelta = input.mouseX < pagerX+kInventoryPagerWidth*.5f ? -1 : 1;
		if (itemCount > 0 && pageDelta != 0) {
			const int page = std::clamp(mSelectedIndex/pageCapacity+pageDelta,0,(itemCount-1)/pageCapacity);
			mSelectedIndex = page*pageCapacity;
		}
		const int firstItem = mSelectedIndex/pageCapacity*pageCapacity;
		const int pastItem = (std::min)(itemCount,firstItem+pageCapacity);
		bool clickedCard = false;
		bool clickedAction = false;
		bool clickedTransfer = false;
		if (input.mousePositionValid && input.mousePrimaryPressed) {
			const float gridX = margin + 18.0f;
			const float gridY = headerBottom + kInventoryGridOffset;
			const float gap = kInventoryCardGap;
			const float cardW = (leftW - 36.0f - gap) / 2.0f;
			const float cardH = kInventoryCardH;
			for (int index = firstItem; index < pastItem; ++index) {
				const int column = (index-firstItem) % 2;
				const int row = (index-firstItem) / 2;
				if (PointInsideRect(input.mouseX, input.mouseY,
					gridX + static_cast<float>(column) * (cardW + gap),
					gridY + static_cast<float>(row) * (cardH + gap), cardW, cardH)) {
					mSelectedIndex = index;
					clickedCard = input.mousePrimaryPressed;
					break;
				}
			}
			clickedAction = input.mousePrimaryPressed && PointInsideRect(
				input.mouseX, input.mouseY, rightX + 24.0f, footerTop - 94.0f, rightW - 48.0f, 56.0f);
			clickedTransfer = input.mousePrimaryPressed && PointInsideRect(
				input.mouseX, input.mouseY, rightX + 24.0f, footerTop - 160.0f, rightW - 48.0f, 54.0f);
		}
		const int arrow = input.keyboardPressedVirtualKey;
		const int arrowDelta = arrow == VK_LEFT ? -1 : arrow == VK_RIGHT ? 1 :
			arrow == VK_UP ? -2 : arrow == VK_DOWN ? 2 : 0;
		if (itemCount > 0 && !clickedCard && arrowDelta != 0) {
			mSelectedIndex = (mSelectedIndex + arrowDelta + itemCount * 4) % itemCount;
			mMoveRepeatTimer = 0.18f;
		}
		else if (std::fabs(input.moveY) < 0.25f && std::fabs(input.moveX) < 0.25f) {
			mMoveRepeatTimer = 0.0f;
		}
		else if (mMoveRepeatTimer <= 0.0f) {
			const int count = static_cast<int>(visibleItems.size());
			if (count > 0) {
				const int delta = std::fabs(input.moveX) > std::fabs(input.moveY)
					? (input.moveX > 0.0f ? 1 : -1)
					: (input.moveY > 0.0f ? -2 : 2);
				mSelectedIndex = (mSelectedIndex + delta + count * 4) % count;
			}
			mMoveRepeatTimer = 0.18f;
		}
		mInventoryFocusedItemId = visibleItems.empty() ? std::string{} :
			inventory.items[visibleItems[static_cast<size_t>(mSelectedIndex)]].itemId;
		const bool activate = input.interactPressed || clickedAction;
		const bool transferActivate = input.keyboardPressedVirtualKey == 'T' || clickedTransfer;
		if (transferActivate && !visibleItems.empty() && !clickedCard) {
			const auto& item = inventory.items[visibleItems[static_cast<size_t>(mSelectedIndex)]];
			if (item.canTransfer) {
				result.action.kind = item.carriedByCompanion
					? GameUiActionKind::InventoryTransferFromCompanion
					: GameUiActionKind::InventoryTransferToCompanion;
				result.action.actor = interactionFocus.actor;
				result.action.target = interactionFocus.target;
				result.action.questId = item.itemId;
				result.action.label = item.carriedByCompanion
					? "Shared Pack - take from Nia " + item.name
					: "Shared Pack - give to Nia " + item.name;
				mFeedbackText = item.carriedByCompanion
					? "ITEM RETURN REQUESTED." : "ITEM HANDOVER REQUESTED.";
				mFeedbackTimer = 1.2f;
			}
			else {
				mFeedbackText = item.transferDisabledFeedback;
				mFeedbackTimer = 2.2f;
			}
		}
		else if (activate && !visibleItems.empty() && !clickedCard) {
			const auto& item = inventory.items[visibleItems[static_cast<size_t>(mSelectedIndex)]];
			if (item.equipped) {
				result.action.kind = GameUiActionKind::InventoryUnequipItem;
				result.action.actor = interactionFocus.actor;
				result.action.target = interactionFocus.actor;
				result.action.questId = item.itemId;
				result.action.label = "Adventurer Pack - unequip " + item.name;
				mFeedbackText.clear();
			}
			else if (item.canEquip && !item.carriedByCompanion) {
				result.action.kind = GameUiActionKind::InventoryEquipItem;
				result.action.actor = interactionFocus.actor;
				result.action.target = interactionFocus.actor;
				result.action.questId = item.itemId;
				result.action.label = "Adventurer Pack - equip " + item.name;
				mFeedbackText.clear();
			}
			else if (item.canUse) {
				result.action.kind = GameUiActionKind::InventoryUseItem;
				result.action.actor = interactionFocus.actor;
				result.action.target = interactionFocus.actor;
				result.action.questId = item.itemId;
				result.action.label = "Adventurer Pack - use " + item.name;
				mFeedbackText = "PREPARED ITEM USE REQUESTED.";
				mFeedbackTimer = 1.2f;
			}
			else {
				mFeedbackText = item.carriedByCompanion ? "Take it back before equipping it." : item.disabledFeedback;
				mFeedbackTimer = 2.2f;
			}
		}
		return result;
	}

	if (mPanel == Panel::Dialogue) {
		const std::vector<NoticeBoardOption> options = BuildDialogueOptions(board, interactionFocus);
		mSelectedIndex = ClampSelection(options.size());
		const float vw = static_cast<float>((std::max)(1, input.viewportWidth));
		const float vh = static_cast<float>((std::max)(1, input.viewportHeight));
		const float cardW = (std::min)(460.0f, vw * 0.34f);
		const float cardH = vh < 900.0f ? 88.0f : options.size() <= 5 ? 132.0f : 104.0f;
		const float gap = 9.0f;
		const float listX = vw - cardW - 28.0f;
		const float listY = vh - 84.0f - static_cast<float>(options.size()) * (cardH + gap);
		bool mouseActivated = false;
		if (input.mousePositionValid) {
			for (int index = 0; index < static_cast<int>(options.size()); ++index) {
				if (PointInsideRect(input.mouseX, input.mouseY, listX,
					listY + static_cast<float>(index) * (cardH + gap), cardW, cardH)) {
					mSelectedIndex = index;
					mouseActivated = input.mousePrimaryPressed;
					break;
				}
			}
		}
		if (std::fabs(input.moveY) < 0.25f) mMoveRepeatTimer = 0.0f;
		else if (mMoveRepeatTimer <= 0.0f) {
			MoveSelection(input.moveY > 0.0f ? -1 : 1, options.size());
			mMoveRepeatTimer = 0.18f;
		}
		mFocusedOptionStableId = options.empty() ? std::string{} : options[static_cast<size_t>(mSelectedIndex)].questId;
		if ((input.interactPressed || mouseActivated) && !options.empty()) {
			const NoticeBoardOption& option = options[static_cast<size_t>(mSelectedIndex)];
			if (option.questId == "open_market") {
				OpenPanel(Panel::Merchant);
				mPanelFocus = interactionFocus;
			}
			else if (option.questId == "open_recruitment" ||
				option.questId == "open_adventurer_recruitment") {
				OpenPanel(Panel::Recruitment);
				mPanelFocus = interactionFocus;
			}
			else if (option.questId == "open_companion_inventory") {
				OpenPanel(Panel::Inventory);
				mPanelFocus = interactionFocus;
			}
			else if (option.questId == "open_companion_expedition") {
				OpenPanel(Panel::CompanionExpedition);
				mPanelFocus = interactionFocus;
			}
			else if (option.questId == "open_adventurer_license") {
				OpenPanel(Panel::AdventurerLicense);
				mPanelFocus = interactionFocus;
			}
			else if (option.questId == "open_guild_field_dispatch") {
				OpenPanel(Panel::GuildFieldDispatch);
				mPanelFocus = interactionFocus;
			}
			else if (option.questId == "open_profession_refinement") {
				OpenPanel(Panel::ProfessionRefinement);
				mPanelFocus = interactionFocus;
			}
			else if (option.questId == "open_silver_commission") {
				OpenPanel(Panel::SilverCommission);
				mPanelFocus = interactionFocus;
			}
			else if (option.questId == "leave_dialogue") {
				ClosePanel();
				result.closedPanel = true;
			}
			else if (option.action != GameUiActionKind::None) {
				result.action.kind = option.action;
				result.action.actor = interactionFocus.actor;
				result.action.target = interactionFocus.target;
				result.action.questId = option.questId;
				if (option.action == GameUiActionKind::OverworldEngagementSupport) {
					result.action.partyId = static_cast<uint32_t>(std::strtoul(option.questId.c_str(), nullptr, 10));
				}
				result.action.label = option.action == GameUiActionKind::MerchantTurnInHerbQuest
					? "Greenfall Merchant - turn in Herb Supply Request"
					: interactionFocus.label;
				mFeedbackText = option.action == GameUiActionKind::AdventurerRecruit
					? "INVITATION OFFERED."
					: option.action == GameUiActionKind::MerchantTurnInHerbQuest
					? "DELIVERY TURNED IN."
					: "THEY ANSWER IN THE CURRENT SITUATION.";
				mFeedbackTimer = 2.0f;
				if (option.action == GameUiActionKind::AdventurerRecruit ||
					option.action == GameUiActionKind::MerchantTurnInHerbQuest ||
					option.action == GameUiActionKind::RoamingEncounterTalk ||
					option.action == GameUiActionKind::OverworldEngagementSupport) {
					ClosePanel();
					result.closedPanel = true;
				}
			}
		}
		return result;
	}

	if (mPanel == Panel::AdventurerLicense) {
		const std::vector<NoticeBoardOption> options = BuildAdventurerLicenseOptions();
		mSelectedIndex = ClampSelection(options.size());
		const float vw = static_cast<float>((std::max)(1, input.viewportWidth));
		const float vh = static_cast<float>((std::max)(1, input.viewportHeight));
		const float listX = 28.0f;
		const IsekaiSandboxGuildRecruitmentMarketFeedback market = interactionFocus.adventurer
			? IsekaiSandboxGuildRecruitmentMarketFeedback{}
			: BuildIsekaiSandboxGuildRecruitmentMarketFeedback("greenfall_notice_board", 0.0);
		const float listY = !interactionFocus.adventurer && market.rosterCreditGold > 0
			? (std::max)(220.0f, vh * 0.16f)
			: (std::max)(112.0f, vh * 0.14f);
		const float cardW = (std::min)(570.0f, vw * 0.40f);
		const float cardH = 124.0f;
		bool mouseActivated = false;
		if (input.mousePositionValid) {
			for (int index = 0; index < static_cast<int>(options.size()); ++index) {
				if (PointInsideRect(input.mouseX, input.mouseY, listX,
					listY + static_cast<float>(index) * (cardH + 10.0f), cardW, cardH)) {
					mSelectedIndex = index;
					mouseActivated = input.mousePrimaryPressed;
					break;
				}
			}
		}
		if (std::fabs(input.moveY) < 0.25f) mMoveRepeatTimer = 0.0f;
		else if (mMoveRepeatTimer <= 0.0f) {
			MoveSelection(input.moveY > 0.0f ? -1 : 1, options.size());
			mMoveRepeatTimer = 0.18f;
		}
		if ((input.interactPressed || mouseActivated) && !options.empty()) {
			const NoticeBoardOption& option = options[static_cast<size_t>(mSelectedIndex)];
			if (option.questId == "back_to_dialogue") {
				OpenPanel(Panel::Dialogue);
				mPanelFocus = interactionFocus;
			}
			else if (!option.enabled) {
				mFeedbackText = option.disabledFeedback;
				mFeedbackTimer = 2.8f;
			}
			else if (option.action == GameUiActionKind::AdventurerLicenseRegister ||
				option.action == GameUiActionKind::AdventurerLicenseCertify) {
				result.action.kind = option.action;
				result.action.actor = interactionFocus.actor;
				result.action.target = interactionFocus.target;
				result.action.questId = option.questId;
				result.action.label = "Greenfall reception - first field license";
				mFeedbackText = option.action == GameUiActionKind::AdventurerLicenseCertify
					? "THE GUILD CHECKS YOUR FIELD EVIDENCE." : "THE FIELD TRIAL IS ENTERED IN THE LEDGER.";
				mFeedbackTimer = 2.2f;
			}
		}
		return result;
	}

	if (mPanel == Panel::GuildFieldDispatch) {
		const std::vector<NoticeBoardOption> options = BuildGuildFieldDispatchOptions();
		mSelectedIndex = ClampSelection(options.size());
		const float vw = static_cast<float>((std::max)(1, input.viewportWidth));
		const float vh = static_cast<float>((std::max)(1, input.viewportHeight));
		const float listX = 28.0f;
		const float listY = (std::max)(112.0f, vh * 0.14f);
		const float cardW = (std::min)(590.0f, vw * 0.41f);
		const float cardH = 110.0f;
		bool mouseActivated = false;
		if (input.mousePositionValid) {
			for (int index = 0; index < static_cast<int>(options.size()); ++index) {
				if (PointInsideRect(input.mouseX, input.mouseY, listX,
					listY + static_cast<float>(index) * (cardH + 9.0f), cardW, cardH)) {
					mSelectedIndex = index;
					mouseActivated = input.mousePrimaryPressed;
					break;
				}
			}
		}
		if (std::fabs(input.moveY) < 0.25f) mMoveRepeatTimer = 0.0f;
		else if (mMoveRepeatTimer <= 0.0f) {
			MoveSelection(input.moveY > 0.0f ? -1 : 1, options.size());
			mMoveRepeatTimer = 0.18f;
		}
		if ((input.interactPressed || mouseActivated) && !options.empty()) {
			const NoticeBoardOption& option = options[static_cast<size_t>(mSelectedIndex)];
			if (option.questId == "back_to_dialogue") {
				OpenPanel(Panel::Dialogue);
				mPanelFocus = interactionFocus;
			}
			else if (!option.enabled) {
				mFeedbackText = option.disabledFeedback;
				mFeedbackTimer = 2.8f;
			}
			else if (option.action == GameUiActionKind::GuildFieldDispatchAccept ||
				option.action == GameUiActionKind::GuildFieldDispatchWithdraw ||
				option.action == GameUiActionKind::GuildFieldDispatchReport) {
				result.action.kind = option.action;
				result.action.actor = interactionFocus.actor;
				result.action.target = interactionFocus.target;
				result.action.questId = option.questId;
				result.action.label = "Greenfall reception - Hollow Bell field dispatch";
				mFeedbackText = option.action == GameUiActionKind::GuildFieldDispatchAccept
					? "THE DISPATCH TAKES YOUR FIELD SEAL."
					: option.action == GameUiActionKind::GuildFieldDispatchReport
					? "THE RECEPTIONIST FILES PELL'S RETURN." : "THE LEDGER STRIKES THE ACTIVE DISPATCH.";
				mFeedbackTimer = 2.4f;
			}
		}
		return result;
	}

	if (mPanel == Panel::ProfessionRefinement) {
		const std::vector<NoticeBoardOption> options = BuildProfessionRefinementOptions();
		mSelectedIndex = ClampSelection(options.size());
		const float vw = static_cast<float>((std::max)(1, input.viewportWidth));
		const float vh = static_cast<float>((std::max)(1, input.viewportHeight));
		const float listX = 28.0f;
		const float listY = (std::max)(132.0f, vh * 0.18f);
		const float cardW = (std::min)(600.0f, vw * 0.42f);
		const float cardH = 176.0f;
		bool mouseActivated = false;
		if (input.mousePositionValid) {
			for (int index = 0; index < static_cast<int>(options.size()); ++index) {
				const float itemHeight = index < 2 ? cardH : 72.0f;
				const float itemY = listY + static_cast<float>((std::min)(index, 2)) * (cardH + 12.0f);
				if (PointInsideRect(input.mouseX, input.mouseY, listX,
					itemY, cardW, itemHeight)) {
					mSelectedIndex = index;
					mouseActivated = input.mousePrimaryPressed;
					break;
				}
			}
		}
		if (std::fabs(input.moveY) < 0.25f) mMoveRepeatTimer = 0.0f;
		else if (mMoveRepeatTimer <= 0.0f) {
			MoveSelection(input.moveY > 0.0f ? -1 : 1, options.size());
			mMoveRepeatTimer = 0.18f;
		}
		if ((input.interactPressed || mouseActivated) && !options.empty()) {
			const NoticeBoardOption& option = options[static_cast<size_t>(mSelectedIndex)];
			if (option.questId == "back_to_dialogue") {
				OpenPanel(Panel::Dialogue);
				mPanelFocus = interactionFocus;
			}
			else if (!option.enabled) {
				mFeedbackText = option.disabledFeedback;
				mFeedbackTimer = 2.8f;
			}
			else if (option.action == GameUiActionKind::ProfessionRefinementSelect) {
				result.action.kind = option.action;
				result.action.actor = interactionFocus.actor;
				result.action.target = interactionFocus.target;
				result.action.questId = option.questId;
				result.action.label = "Greenfall reception - silver-seal engraving";
				mFeedbackText = "THE RECEPTIONIST RECUTS ONE FIELD TECHNIQUE INTO THE SILVER SEAL.";
				mFeedbackTimer = 2.4f;
			}
		}
		return result;
	}

	if (mPanel == Panel::SilverCommission) {
		const std::vector<NoticeBoardOption> options = BuildSilverCommissionOptions();
		mSelectedIndex = ClampSelection(options.size());
		const float vw = static_cast<float>((std::max)(1, input.viewportWidth));
		const float vh = static_cast<float>((std::max)(1, input.viewportHeight));
		const float listX = 42.0f;
		const float cardW = (std::min)(500.0f, vw * 0.36f);
		const float cardH = 92.0f;
		const float gap = 10.0f;
		const float listY = (vh - 70.0f) - 18.0f -
			static_cast<float>(options.size()) * (cardH + gap);
		bool mouseActivated = false;
		if (input.mousePositionValid) {
			for (int index = 0; index < static_cast<int>(options.size()); ++index) {
				if (PointInsideRect(input.mouseX, input.mouseY, listX,
					listY + static_cast<float>(index) * (cardH + gap), cardW, cardH)) {
					mSelectedIndex = index;
					mouseActivated = input.mousePrimaryPressed;
					break;
				}
			}
		}
		if (std::fabs(input.moveY) < 0.25f) mMoveRepeatTimer = 0.0f;
		else if (mMoveRepeatTimer <= 0.0f) {
			MoveSelection(input.moveY > 0.0f ? -1 : 1, options.size());
			mMoveRepeatTimer = 0.18f;
		}
		if ((input.interactPressed || mouseActivated) && !options.empty()) {
			const NoticeBoardOption& option = options[static_cast<size_t>(mSelectedIndex)];
			if (option.questId == "back_to_dialogue") {
				OpenPanel(Panel::Dialogue);
				mPanelFocus = interactionFocus;
			}
			else if (!option.enabled) {
				mFeedbackText = option.disabledFeedback;
				mFeedbackTimer = 2.8f;
			}
			else if (option.action == GameUiActionKind::SilverCommissionAccept ||
				option.action == GameUiActionKind::SilverCommissionWithdraw ||
				option.action == GameUiActionKind::SilverCommissionReport) {
				result.action.kind = option.action;
				result.action.actor = interactionFocus.actor;
				result.action.target = interactionFocus.target;
				result.action.questId = option.questId;
				result.action.label = "Greenfall reception - Misfiled Lantern silver commission";
				mFeedbackText = option.action == GameUiActionKind::SilverCommissionAccept
					? "THE RECEPTIONIST FREEZES THIS WORLD SNAPSHOT UNDER YOUR SEAL."
					: option.action == GameUiActionKind::SilverCommissionReport
					? "THE TWO RECORDS ARE FILED AND GREENFALL CHANGES WITH THEM."
					: "THE GUILD REASSIGNS THE CASE AND CHARGES THE FAILURE TO YOUR RECORD.";
				mFeedbackTimer = 2.6f;
			}
		}
		return result;
	}

	if (mPanel == Panel::CompanionExpedition) {
		const std::vector<NoticeBoardOption> options = BuildCompanionExpeditionOptions();
		mSelectedIndex = ClampSelection(options.size());
		const float vw = static_cast<float>((std::max)(1, input.viewportWidth));
		const float vh = static_cast<float>((std::max)(1, input.viewportHeight));
		const float listX = 28.0f;
		const float listY = (std::max)(112.0f, vh * 0.14f);
		const float cardW = (std::min)(540.0f, vw * 0.38f);
		const float cardH = 112.0f;
		bool mouseActivated = false;
		if (input.mousePositionValid) {
			for (int index = 0; index < static_cast<int>(options.size()); ++index) {
				if (PointInsideRect(input.mouseX, input.mouseY, listX,
					listY + static_cast<float>(index) * (cardH + 10.0f), cardW, cardH)) {
					mSelectedIndex = index;
					mouseActivated = input.mousePrimaryPressed;
					break;
				}
			}
		}
		if (std::fabs(input.moveY) < 0.25f) mMoveRepeatTimer = 0.0f;
		else if (mMoveRepeatTimer <= 0.0f) {
			MoveSelection(input.moveY > 0.0f ? -1 : 1, options.size());
			mMoveRepeatTimer = 0.18f;
		}
		if ((input.interactPressed || mouseActivated) && !options.empty()) {
			const NoticeBoardOption& option = options[static_cast<size_t>(mSelectedIndex)];
			if (option.questId == "back_to_dialogue") {
				OpenPanel(Panel::Dialogue);
				mPanelFocus = interactionFocus;
			}
			else if (!option.enabled) {
				mFeedbackText = option.disabledFeedback;
				mFeedbackTimer = 2.8f;
			}
			else if (option.action == GameUiActionKind::CompanionBeginExpedition) {
				result.action.kind = option.action;
				result.action.actor = interactionFocus.actor;
				result.action.target = interactionFocus.target;
				result.action.questId = option.questId;
				result.action.label = "Nia Rainpaw - commit Moonpath expedition plan";
				mFeedbackText = "THE PARTY COMMITS THIS PREPARATION TO THE ROAD.";
				mFeedbackTimer = 2.2f;
				ClosePanel();
				result.closedPanel = true;
			}
		}
		return result;
	}

	if (mPanel == Panel::Recruitment) {
		const std::vector<NoticeBoardOption> options = BuildRecruitmentOptions(interactionFocus);
		mSelectedIndex = ClampSelection(options.size());
		const float vw = static_cast<float>((std::max)(1, input.viewportWidth));
		const float vh = static_cast<float>((std::max)(1, input.viewportHeight));
		const float listX = 28.0f;
		const float listY = (std::max)(112.0f, vh * 0.14f);
		const float cardW = (std::min)(520.0f, vw * 0.37f);
		const float cardH = 104.0f;
		bool mouseActivated = false;
		if (input.mousePositionValid) {
			for (int index = 0; index < static_cast<int>(options.size()); ++index) {
				if (PointInsideRect(input.mouseX, input.mouseY, listX,
					listY + static_cast<float>(index) * (cardH + 10.0f), cardW, cardH)) {
					mSelectedIndex = index;
					mouseActivated = input.mousePrimaryPressed;
					break;
				}
			}
		}
		if (std::fabs(input.moveY) < 0.25f) mMoveRepeatTimer = 0.0f;
		else if (mMoveRepeatTimer <= 0.0f) {
			MoveSelection(input.moveY > 0.0f ? -1 : 1, options.size());
			mMoveRepeatTimer = 0.18f;
		}
		mFocusedOptionStableId = options.empty() ? std::string{} : options[static_cast<size_t>(mSelectedIndex)].questId;
		if ((input.interactPressed || mouseActivated) && !options.empty()) {
			const NoticeBoardOption& option = options[static_cast<size_t>(mSelectedIndex)];
			if (option.questId == "back_to_dialogue") {
				OpenPanel(Panel::Dialogue);
				mPanelFocus = interactionFocus;
			}
			else if (!option.enabled) {
				mFeedbackText = option.disabledFeedback;
				mFeedbackTimer = 2.5f;
			}
			else if (option.action == GameUiActionKind::GuildRecruitCandidate) {
				result.action.kind = option.action;
				result.action.actor = interactionFocus.actor;
				result.action.target = interactionFocus.target;
				result.action.questId = option.questId;
				result.action.label = "Greenfall Guild Reception - sign named applicant";
				mFeedbackText = "THE RECEPTIONIST CHECKS THE CONTRACT.";
				mFeedbackTimer = 2.0f;
			}
			else if (option.action == GameUiActionKind::AdventurerRecruit ||
				option.action == GameUiActionKind::PellaPartnershipRecruit) {
				result.action.kind = option.action;
				result.action.actor = interactionFocus.actor;
				result.action.target = interactionFocus.target;
				result.action.questId = option.questId;
				const bool pella = option.action == GameUiActionKind::PellaPartnershipRecruit;
				result.action.label = pella
					? "Pella Slate - countersign Old Ruins field partnership"
					: "Nia Rainpaw - agree personal travel terms";
				mFeedbackText = pella
					? "PELLA CHECKS THE PAYMENT CLAUSE, THE EXIT ROUTE, AND YOUR SPELLING."
					: "NIA CHECKS THE TERMS, NOT JUST THE HEROIC TONE.";
				mFeedbackTimer = 2.0f;
				ClosePanel();
				result.closedPanel = true;
			}
		}
		return result;
	}

	if (mPanel == Panel::Merchant && !interactionFocus.caravanOffice &&
		!interactionFocus.waystation && !interactionFocus.regionalService) {
		const IsekaiSandboxMarketFeedback market = BuildFocusedTownMarket(interactionFocus);
		if (!market.visible) {
			mFocusedOptionStableId.clear();
			return result;
		}
		mSelectedIndex = ClampSelection(market.offers.size());
		const float vw = static_cast<float>((std::max)(1, input.viewportWidth));
		const float vh = static_cast<float>((std::max)(1, input.viewportHeight));
		const MarketPanelLayout layout = BuildMarketPanelLayout(vw, vh);
		if (std::fabs(input.moveY) < 0.25f) mMoveRepeatTimer = 0.0f;
		else if (mMoveRepeatTimer <= 0.0f) {
			MoveSelection(input.moveY > 0.0f ? -1 : 1, market.offers.size());
			mMoveRepeatTimer = 0.18f;
		}
		const int pageCount = (std::max)(1, (static_cast<int>(market.offers.size()) + layout.offersPerPage - 1) / layout.offersPerPage);
		int page = mSelectedIndex / layout.offersPerPage;
		bool mouseActivated = false;
		bool pagePointerHandled = false;
		const bool pointerMoved = input.mousePositionValid && (!mMarketPointerInitialized ||
			std::fabs(input.mouseX - mMarketPointerX) > 1.0f || std::fabs(input.mouseY - mMarketPointerY) > 1.0f);
		if (input.mousePositionValid && (pointerMoved || input.mousePrimaryPressed)) {
			mMarketPointerInitialized = true;
			mMarketPointerX = input.mouseX;
			mMarketPointerY = input.mouseY;
		}
		const bool pointerSelection = input.mousePositionValid && (input.mousePrimaryPressed ||
			(pointerMoved && std::fabs(input.moveX) < 0.25f && std::fabs(input.moveY) < 0.25f && !input.interactPressed));
		if (pointerSelection) {
			const auto hits = [&](const MarketHitRect& hit) {
				return PointInsideRect(input.mouseX, input.mouseY, hit.x, hit.y, hit.w, hit.h);
			};
			if (!interactionFocus.merchantSalvageOnly && input.mousePrimaryPressed &&
				(hits(layout.previousPage) || hits(layout.nextPage))) {
				const int nextPage = (std::clamp)(page + (hits(layout.previousPage) ? -1 : 1), 0, pageCount - 1);
				if (nextPage != page) {
					page = nextPage;
					mSelectedIndex = (std::min)(page * layout.offersPerPage,
						(std::max)(0, static_cast<int>(market.offers.size()) - 1));
				}
				pagePointerHandled = true;
			}
			for (int row = 0; !pagePointerHandled && row < layout.offersPerPage; ++row) {
				const int index = page * layout.offersPerPage + row;
				if (index >= static_cast<int>(market.offers.size())) break;
				if (hits(layout.OfferRect(row))) {
					mSelectedIndex = index;
					mouseActivated = input.mousePrimaryPressed;
					break;
				}
			}
		}
		mFocusedOptionStableId = market.offers.empty() ? std::string{} : market.offers[static_cast<size_t>(mSelectedIndex)].offerId;
		if (!pagePointerHandled && (input.interactPressed || mouseActivated) && !market.offers.empty()) {
			const IsekaiSandboxMarketOfferFeedback& offer = market.offers[static_cast<size_t>(mSelectedIndex)];
			if (!offer.canTrade) {
				mFeedbackText = LocalizeGameUiRuntimeText(offer.disabledFeedback, mLanguage);
				mFeedbackTimer = 2.4f;
			}
			else {
				result.action.kind = GameUiActionKind::MerchantTradeOffer;
				result.action.actor = interactionFocus.actor;
				result.action.target = interactionFocus.target;
				result.action.questId = offer.offerId;
				result.action.marketSettlementId = market.marketId;
				result.action.label = market.merchantName + " - trade " + offer.itemName;
				mFeedbackText = "TRADE REQUESTED.";
				mFeedbackTimer = 1.4f;
			}
		}
		return result;
	}

	if (mPanel == Panel::StrategicMap) {
		auto& a = mTeravaAtlas;
		const float tw = static_cast<float>(input.viewportWidth), th = static_cast<float>(input.viewportHeight);
		const auto bar = BuildTeravaAtlasLayout(tw, th);
		auto switchMode = [&](bool travel) {
			a.regionalTravel = travel;
			a.dragging = a.rotating = false;
			std::printf("[TeravaAtlas] view=%s\n", travel ? "travel" : "continent");
		};
		if (IsekaiTerava::SurfaceResource().Ready() &&
			(input.keyboardPressedVirtualKey == 'V' ||
			(a.regionalTravel && input.mousePrimaryPressed && input.mousePositionValid &&
				PointInsideRect(input.mouseX, input.mouseY, bar.ButtonX(4), bar.y, bar.buttonW, bar.buttonH)))) {
			switchMode(!a.regionalTravel);
			return result;
		}
		if (!a.regionalTravel && tw > 0 && th > 0) {
			const IsekaiTerava::Camera cam{a.view, tw, th};
			const IsekaiTerava::Point mouse{input.mouseX, input.mouseY};
			if (input.keyboardPressedVirtualKey >= '1' && input.keyboardPressedVirtualKey <= '4') {
				a.SetView(input.keyboardPressedVirtualKey - '1');
				std::printf("[TeravaAtlas] preset=%d widthKm=%.0f\n", a.mode, a.view.widthKm);
				return result;
			}
			if (input.mousePrimaryPressed && input.mousePositionValid) {
				for (int i = 0; i < 5; ++i) {
					if (!PointInsideRect(mouse.x, mouse.y, bar.ButtonX(i), bar.y, bar.buttonW, bar.buttonH)) continue;
					if (i == 4) switchMode(true);
					else {
						a.SetView(i);
						std::printf("[TeravaAtlas] preset=%d widthKm=%.0f\n", a.mode, a.view.widthKm);
					}
					return result;
				}
				a.down = a.last = mouse;
				a.dragging = true;
				a.moved = false;
			}
			if (input.mousePositionValid && !a.dragging) {
				if (!a.rotating && input.mouseSecondaryHeld) a.last = mouse;
				if (a.rotating && input.mouseSecondaryHeld && a.mode != 3)
					a.view.yaw = std::remainder(a.view.yaw + (mouse.x - a.last.x) * .0034f / bar.s, 6.2831853f);
				a.rotating = input.mouseSecondaryHeld;
				if (a.rotating) a.last = mouse;
			}
			const float c = std::cos(a.view.yaw), s = std::sin(a.view.yaw);
			auto move = [&](float dx, float dz) {
				a.view.x = std::clamp(a.view.x + dx * c + dz * s, 0.f, 1200.f);
				a.view.z = std::clamp(a.view.z - dx * s + dz * c, 0.f, 800.f);
			};
			if (a.dragging && input.mousePositionValid && input.mousePrimaryHeld) {
				a.moved = a.moved || std::hypot(mouse.x - a.down.x, mouse.y - a.down.y) > 4.f * bar.s;
				if (a.moved) move((a.last.x - mouse.x) * cam.Width() / tw,
					(a.last.y - mouse.y) * cam.Width() / (tw * std::sin(a.view.pitch)));
				a.last = mouse;
			}
			else if (a.dragging && (!input.mousePrimaryHeld || !input.mousePositionValid)) {
				a.dragging = false;
				if (!a.moved && input.mousePositionValid) {
					a.picked = -1;
					float best = (16.f * bar.s) * (16.f * bar.s);
					const auto& nodes = IsekaiTerava::Generated::Nodes;
					for (size_t i = 0; i < std::size(nodes); ++i) {
						const auto& n = nodes[i];
						if (!TeravaNodeVisible(n, cam)) continue;
						const auto p = cam.Project(n.x, n.z, IsekaiTerava::SurfaceResource().Height(n.x, n.z));
						const float d2 = (p.x - mouse.x) * (p.x - mouse.x) + (p.y - mouse.y) * (p.y - mouse.y);
						if (d2 < best) { best = d2; a.picked = static_cast<int>(i); }
					}
					if (a.picked >= 0) std::printf("[TeravaAtlas] selected=%s\n", nodes[a.picked].id);
				}
			}
			if (std::fabs(input.mouseWheelDelta) > 0.01f)
				a.view.widthKm = std::clamp(a.view.widthKm * std::exp(-input.mouseWheelDelta / 120.f * .145f), 55.f, 1780.f);
			if (std::fabs(input.moveX) + std::fabs(input.moveY) > .1f)
				move(input.moveX * cam.Width() * .7f * deltaTime, -input.moveY * cam.Width() * .7f * deltaTime);
			return result;
		}
		const OverworldMarkerLod markerLod = ResolveOverworldMarkerLod(focus.overworldCameraDistance);
		const float mapUiScale = ResolutionUiScale(static_cast<float>(input.viewportHeight));
		const auto partyVisible = [&](const GameUiOverworldPartyLabel& label) {
			return (OverworldPartyDetailAvailableAtLod(markerLod) || label.objectiveTracked) &&
				OverworldPartyVisibleAtLod(label, markerLod) &&
				(label.isPlayerParty || mMapFilters[6u + static_cast<size_t>(label.relation)]);
		};
		struct VisibleMapObject {
			MapSelectionKind kind = MapSelectionKind::None;
			uint32_t numericId = 0;
			const std::string* stableId = nullptr;
			float screenX = 0.0f;
			float screenY = 0.0f;
			float hitRadius = 0.0f;
		};
		std::vector<VisibleMapObject> visibleObjects;
		visibleObjects.reserve(overworldRegionLabels.size() + overworldNodeLabels.size() +
			overworldPartyLabels.size() + overworldIntelHints.size());
		const std::vector<OverworldNodeDisplayGroup> nodeGroups = BuildOverworldNodeDisplayGroups(
			overworldNodeLabels, markerLod, mapUiScale, &mMapFilters);
		if (mMapFilters[0]) {
			for (const GameUiOverworldRegionLabel& label : overworldRegionLabels) {
				visibleObjects.push_back({ MapSelectionKind::Region, label.regionId, nullptr,
					label.screenX, label.screenY, 44.0f });
			}
		}
		for (const OverworldNodeDisplayGroup& group : nodeGroups) {
			visibleObjects.push_back({ group.IsCluster() ? MapSelectionKind::NodeCluster : MapSelectionKind::Node,
				group.stableId, nullptr, group.screenX, group.screenY,
				group.IsCluster() ? 54.0f * mapUiScale : 46.0f * mapUiScale });
		}
		for (const GameUiOverworldPartyLabel& label : overworldPartyLabels) {
			if (!partyVisible(label)) continue;
			visibleObjects.push_back({ MapSelectionKind::Party, label.partyId, nullptr,
				label.screenX, label.screenY, 38.0f });
		}
		if (markerLod != OverworldMarkerLod::Far && mMapFilters[9]) {
			for (const GameUiOverworldIntelHint& hint : overworldIntelHints) {
				visibleObjects.push_back({ MapSelectionKind::Intel, 0, &hint.stableId,
					hint.screenX, hint.screenY, (std::max)(34.0f, (std::min)(hint.radiusPixels, 62.0f)) });
			}
		}
		const auto clearMapSelection = [&]() {
			mMapSelectedObjectIndex = -1;
			mMapSelectionKind = MapSelectionKind::None;
			mMapSelectedNumericId = 0;
			mMapSelectedStableId.clear();
		};
		const auto applyMapSelection = [&](int objectIndex) {
			if (objectIndex < 0 || objectIndex >= static_cast<int>(visibleObjects.size())) {
				clearMapSelection();
				return;
			}
			const VisibleMapObject& object = visibleObjects[static_cast<size_t>(objectIndex)];
			mMapSelectedObjectIndex = objectIndex;
			mMapSelectionKind = object.kind;
			mMapSelectedNumericId = object.numericId;
			mMapSelectedStableId = object.stableId ? *object.stableId : std::string{};
		};
		mMapSelectedObjectIndex = -1;
		for (size_t index = 0; index < visibleObjects.size(); ++index) {
			const VisibleMapObject& object = visibleObjects[index];
			const bool matches = object.kind == mMapSelectionKind &&
				(object.kind == MapSelectionKind::Intel
					? object.stableId && *object.stableId == mMapSelectedStableId
					: object.numericId == mMapSelectedNumericId);
			if (matches) {
				mMapSelectedObjectIndex = static_cast<int>(index);
				break;
			}
		}
		if (mMapSelectionKind != MapSelectionKind::None && mMapSelectedObjectIndex < 0) {
			clearMapSelection();
		}
		mSelectedIndex = (std::max)(0, (std::min)(mSelectedIndex, 9));
		if (input.mousePrimaryPressed && input.mousePositionValid &&
			input.viewportWidth > 0 && input.viewportHeight > 0) {
			const float viewportWidth = static_cast<float>(input.viewportWidth);
			const float viewportHeight = static_cast<float>(input.viewportHeight);
			const StrategicMapLayout layout = BuildStrategicMapLayout(viewportWidth, viewportHeight);
			bool clickConsumed = false;
			for (int filterIndex = 0; filterIndex < 10; ++filterIndex) {
				const float rowY = layout.filterListTop + static_cast<float>(filterIndex) * layout.filterRowHeight;
				if (!PointInsideRect(input.mouseX, input.mouseY,
					layout.leftX + 12.0f, rowY, layout.sideWidth - 24.0f, layout.filterRowHeight - 5.0f)) continue;
				mSelectedIndex = filterIndex;
				mMapFocusColumn = 0;
				mMapFilters[static_cast<size_t>(filterIndex)] = !mMapFilters[static_cast<size_t>(filterIndex)];
				clickConsumed = true;
				break;
			}
			if (!clickConsumed && PointInsideRect(input.mouseX, input.mouseY,
				layout.rightX, layout.panelTop, layout.detailWidth, layout.panelHeight)) {
				mMapFocusColumn = 1;
				clickConsumed = true;
			}
			if (!clickConsumed && PointInsideRect(input.mouseX, input.mouseY,
				layout.leftX, layout.panelTop, layout.sideWidth, layout.panelHeight)) {
				mMapFocusColumn = 0;
				clickConsumed = true;
			}
			if (!clickConsumed && (PointInsideRect(input.mouseX, input.mouseY,
				layout.margin, layout.margin,
				viewportWidth - layout.margin * 2.0f, layout.headerHeight) ||
				PointInsideRect(input.mouseX, input.mouseY,
					layout.margin, viewportHeight - layout.margin - layout.footerHeight,
					viewportWidth - layout.margin * 2.0f, layout.footerHeight))) {
				clickConsumed = true;
			}
			if (!clickConsumed) {
				int hitIndex = -1;
				float bestScore = (std::numeric_limits<float>::max)();
				for (size_t index = 0; index < visibleObjects.size(); ++index) {
					const VisibleMapObject& object = visibleObjects[index];
					const float dx = input.mouseX - object.screenX;
					const float dy = input.mouseY - object.screenY;
					const float radiusSq = object.hitRadius * object.hitRadius;
					const float distanceSq = dx * dx + dy * dy;
					if (distanceSq <= radiusSq && distanceSq / radiusSq < bestScore) {
						bestScore = distanceSq / radiusSq;
						hitIndex = static_cast<int>(index);
					}
				}
				applyMapSelection(hitIndex);
				mMapFocusColumn = 1;
			}
			return result;
		}
		const bool horizontalNavigation = std::fabs(input.moveX) > std::fabs(input.moveY);
		const bool navigationHeld = std::fabs(input.moveX) >= 0.25f || std::fabs(input.moveY) >= 0.25f;
		if (!navigationHeld) {
			mMoveRepeatTimer = 0.0f;
		}
		else if (mMoveRepeatTimer <= 0.0f) {
			if (horizontalNavigation) {
				mMapFocusColumn = input.moveX > 0.0f ? 1 : 0;
			}
			else if (mMapFocusColumn == 0) {
				mSelectedIndex = (mSelectedIndex + (input.moveY > 0.0f ? 9 : 1)) % 10;
			}
			else if (!visibleObjects.empty()) {
				const int count = static_cast<int>(visibleObjects.size());
				const int base = mMapSelectedObjectIndex < 0
					? (input.moveY > 0.0f ? 0 : count - 1)
					: (mMapSelectedObjectIndex + (input.moveY > 0.0f ? count - 1 : 1)) % count;
				applyMapSelection(base);
			}
			mMoveRepeatTimer = 0.18f;
		}
		if (input.interactPressed && mMapFocusColumn == 0) {
			mMapFilters[static_cast<size_t>(mSelectedIndex)] = !mMapFilters[static_cast<size_t>(mSelectedIndex)];
		}
		return result;
	}

	if (mPanel == Panel::SystemMenu) {
		const int bindingCount = static_cast<int>(EcsInputBindingId::Count);
		const bool canWithdraw = focus.cloudbreakWithdrawalRound != 0;
		mSystemMenuHasWithdrawal = canWithdraw;
		const float vw = static_cast<float>((std::max)(1,input.viewportWidth));
		const float vh = static_cast<float>((std::max)(1,input.viewportHeight));
		const float panelW = (std::min)(vw*.70f,760.f), panelH = (std::min)(vh*.72f,540.f);
		const auto withdrawal = IsekaiCastleBattle::BuildWithdrawalMenuLayout(
			(vw-panelW)*.5f,(vh-panelH)*.5f,panelW,panelH);
		const bool pointerClick = input.mousePrimaryPressed && input.mousePositionValid;
		const float panelX = (vw - panelW) * .5f, panelY = (vh - panelH) * .5f;
		if (mSystemMenuPage == SystemMenuPage::Graphics) {
			mSelectedIndex = ClampSelection(kGraphicsSettingsRows);
			const auto back = [&] {
				mSystemMenuPage = SystemMenuPage::Language;
				mSelectedIndex = canWithdraw ? 4 : kSystemGraphicsRow;
				mFeedbackTimer = 0.0f;
			};
			if (input.cancelPressed) {
				back();
				return result;
			}

			int change = input.interactPressed ? 1 : 0;
			const bool horizontal = std::fabs(input.moveX) > std::fabs(input.moveY);
			if (std::fabs(input.moveX) < .25f && std::fabs(input.moveY) < .25f) mMoveRepeatTimer = 0.0f;
			else if (mMoveRepeatTimer <= 0.0f) {
				if (horizontal) {
					if (mSelectedIndex < kGraphicsBackRow) change = input.moveX > 0.f ? 1 : -1;
				} else MoveSelection(input.moveY > 0.f ? -1 : 1, kGraphicsSettingsRows);
				mMoveRepeatTimer = .18f;
			}
			if (pointerClick) {
				for (int row = 0; row < kGraphicsSettingsRows; ++row) {
					const auto button = SystemGraphicsOption(panelX, panelY, panelW, panelH, row);
					if (!button.Contains(input.mouseX, input.mouseY)) continue;
					mSelectedIndex = row;
					change = input.mouseX < button.x + button.w * .5f && row < kGraphicsBackRow ? -1 : 1;
					break;
				}
			}
			if (!change) return result;
			if (mSelectedIndex == kGraphicsBackRow) {
				back();
				return result;
			}

			const auto& status = DlssSettings::GetStatus();
			bool saved = false;
			if (mSelectedIndex == kGraphicsUpscalingRow) {
				const auto requested = DlssSettings::GetRequestedQuality();
				if (!status.superResolutionSupported && requested == DlssRuntime::Quality::Off) return result;
				const int count = static_cast<int>(std::size(kDlssQualities));
				const int current = static_cast<int>(std::find(std::begin(kDlssQualities), std::end(kDlssQualities), requested) - std::begin(kDlssQualities));
				saved = DlssSettings::SetRequestedQuality(status.superResolutionSupported
					? kDlssQualities[(current + change + count) % count] : DlssRuntime::Quality::Off);
			} else {
				const int count = static_cast<int>(status.maximumFrameMultiplier);
				const auto requested = DlssSettings::GetRequestedFrameMultiplier();
				if (count <= 1 && requested <= 1) return result;
				const int current = static_cast<int>((std::min)(requested, status.maximumFrameMultiplier)) - 1;
				saved = DlssSettings::SetRequestedFrameMultiplier(1u + static_cast<unsigned>((current + change + count) % count));
			}
			mFeedbackText = saved ? "" : TeravaText(mLanguage, "本次已应用，设置未能保存。",
				"Applied for this session. Could not save.", "今回のみ適用しました。設定を保存できませんでした。");
			mFeedbackTimer = saved ? 0.0f : 2.6f;
			return result;
		}
		if (mSystemMenuPage == SystemMenuPage::CloudbreakWithdraw) {
			if (input.cancelPressed || !canWithdraw ||
				mCloudbreakConfirmationRound != focus.cloudbreakWithdrawalRound) {
				mSystemMenuPage = SystemMenuPage::Language;
				mCloudbreakConfirmationRound = 0;
				mCloudbreakConfirmation={};
				mSelectedIndex = canWithdraw ? 5 : 4;
				return result;
			}
			using Choice=IsekaiCastleBattle::WithdrawalChoice;
			const auto choice=mCloudbreakConfirmation.Update({input.cloudbreakHumanOwns,
				input.cloudbreakHumanConfirmHeld,input.cloudbreakHumanConfirm,input.cloudbreakHumanPointerDown,input.cloudbreakHumanClick,
				input.cloudbreakHumanPointerValid,input.cloudbreakHumanPointerX,input.cloudbreakHumanPointerY},
				mSelectedIndex==0 ? Choice::KeepFighting : Choice::Withdraw,withdrawal);
			const bool moved = std::fabs(input.moveX)>=.25f || std::fabs(input.moveY)>=.25f;
			if (!moved) mMoveRepeatTimer=0.f;
			else if (input.cloudbreakHumanOwns && mMoveRepeatTimer<=0.f && !input.cloudbreakHumanConfirm && !input.cloudbreakHumanPointerDown) {
				mSelectedIndex = std::fabs(input.moveX)>std::fabs(input.moveY) ? (input.moveX>0.f ? 1 : 0)
					: (input.moveY<0.f ? 1 : 0);
				mMoveRepeatTimer=.18f;
			}
			if (choice==Choice::KeepFighting) {
				mSystemMenuPage=SystemMenuPage::Language;
				mCloudbreakConfirmationRound=0;
				mCloudbreakConfirmation={};
				mSelectedIndex=5;
			} else if (choice==Choice::Withdraw) {
				result.action.kind=GameUiActionKind::CloudbreakWithdraw;
				result.action.actor=focus.actor;
				result.action.cloudbreakWithdrawalRound=mCloudbreakConfirmationRound;
				ClosePanel();
				result.closedPanel=true;
			}
			return result;
		}
		if (mRebindingAction != EcsInputBindingId::Count) {
			if (mRebindingWaitForRelease) {
				mRebindingWaitForRelease = input.keyboardConfirmDown;
				return result;
			}
			if (input.keyboardPressedVirtualKey == VK_ESCAPE) {
				mRebindingAction = EcsInputBindingId::Count;
				return result;
			}
			if (input.keyboardPressedVirtualKey != 0) {
				const int virtualKey = input.keyboardPressedVirtualKey;
				EcsInputBindingId conflict = EcsInputBindingId::Count;
				bool persistenceFailed = false;
				std::printf("[GameUI][Bindings] Candidate action=%s key=%s.\n",
					InputActionLayer::BindingStableName(mRebindingAction),
					InputActionLayer::VirtualKeyDisplayName(virtualKey).c_str());
				if (!InputActionLayer::IsBindableVirtualKey(virtualKey)) {
					mFeedbackText = Localize(GameUiTextId::SystemControlReserved);
				}
				else if (!inputBindings.TrySetKeyboardBinding(
					mRebindingAction, virtualKey, &conflict, &persistenceFailed)) {
					mFeedbackText = persistenceFailed
						? Localize(GameUiTextId::SystemControlSaveFailed)
						: Localize(GameUiTextId::SystemControlConflictPrefix) +
							LocalizeGameUiRuntimeText(InputActionLayer::BindingStableName(conflict), mLanguage);
				}
				else {
					mFeedbackText = Localize(GameUiTextId::SystemControlChangedPrefix) +
						InputActionLayer::VirtualKeyDisplayName(virtualKey);
				}
				mFeedbackTimer = 2.6f;
				std::printf("[GameUI][Bindings] Result action=%s feedback=%s.\n",
					InputActionLayer::BindingStableName(mRebindingAction), mFeedbackText.c_str());
				mRebindingAction = EcsInputBindingId::Count;
			}
			return result;
		}
		if (mSystemMenuPage == SystemMenuPage::Controls) {
			mSelectedIndex = (std::max)(0, (std::min)(mSelectedIndex, bindingCount));
			if (input.cancelPressed) {
				mSystemMenuPage = SystemMenuPage::Language;
				mSelectedIndex = 3;
				return result;
			}
			if (std::fabs(input.moveY) < 0.25f) {
				mMoveRepeatTimer = 0.0f;
			}
			else if (mMoveRepeatTimer <= 0.0f) {
				const int optionCount = bindingCount + 1;
				mSelectedIndex = (mSelectedIndex + (input.moveY > 0.0f ? optionCount - 1 : 1)) % optionCount;
				mMoveRepeatTimer = 0.18f;
			}
			if (input.interactPressed) {
				if (mSelectedIndex == bindingCount) {
					mSystemMenuPage = SystemMenuPage::Language;
					mSelectedIndex = 3;
				}
				else {
					mRebindingAction = static_cast<EcsInputBindingId>(mSelectedIndex);
					mRebindingWaitForRelease = true;
					std::printf("[GameUI][Bindings] Listening action=%s.\n",
						InputActionLayer::BindingStableName(mRebindingAction));
					mFeedbackText.clear();
					mFeedbackTimer = 0.0f;
				}
			}
			return result;
		}
		const std::vector<NoticeBoardOption> options = BuildSystemMenuOptions();
		mSelectedIndex = ClampSelection(options.size() + 1);
		const bool horizontalNavigation = std::fabs(input.moveX) > std::fabs(input.moveY);
		const bool navigationHeld = std::fabs(input.moveX) >= 0.25f || std::fabs(input.moveY) >= 0.25f;
		if (!navigationHeld) {
			mMoveRepeatTimer = 0.0f;
		}
		else if (mMoveRepeatTimer <= 0.0f) {
			if (canWithdraw) {
				const int language=mLanguage==GameUiLanguage::English ? 1 : mLanguage==GameUiLanguage::Japanese ? 2 : 0;
				mSelectedIndex=IsekaiCastleBattle::MoveWithdrawalMenuSelection(mSelectedIndex,language,
					horizontalNavigation ? (input.moveX>0.f ? 1 : -1) : 0, input.moveY>0.f ? 1 : -1);
			} else if (horizontalNavigation) {
				if (mSelectedIndex == 4 || mSelectedIndex == kSystemGraphicsRow) {
					mSelectedIndex = input.moveX > 0.f ? 4 : kSystemGraphicsRow;
				} else if (mSelectedIndex == 3) {
					mSelectedIndex = mLanguage == GameUiLanguage::English
						? 1
						: (mLanguage == GameUiLanguage::Japanese ? 2 : 0);
				}
				else {
					mSelectedIndex = (mSelectedIndex + (input.moveX > 0.0f ? 1 : 2)) % 3;
				}
			}
			else if (input.moveY < 0.0f) {
				mSelectedIndex = mSelectedIndex <= 2 ? 3 : (mSelectedIndex == 3 ? kSystemGraphicsRow :
					mSelectedIndex == kSystemGraphicsRow ? 4 :
					(mLanguage == GameUiLanguage::English ? 1 :
						(mLanguage == GameUiLanguage::Japanese ? 2 : 0)));
			}
			else {
				mSelectedIndex = mSelectedIndex == 4 ? kSystemGraphicsRow : (mSelectedIndex == kSystemGraphicsRow ? 3 : (mSelectedIndex == 3
					? (mLanguage == GameUiLanguage::English ? 1 :
						(mLanguage == GameUiLanguage::Japanese ? 2 : 0))
					: 4));
			}
			mMoveRepeatTimer = 0.18f;
		}
		const bool click = canWithdraw && input.cloudbreakHumanClick && input.cloudbreakHumanPointerValid;
		if (canWithdraw && ((click && withdrawal.offer.Contains(input.cloudbreakHumanPointerX,input.cloudbreakHumanPointerY)) ||
			(input.cloudbreakHumanConfirm && mSelectedIndex==5))) {
			mSystemMenuPage=SystemMenuPage::CloudbreakWithdraw;
			mCloudbreakConfirmationRound=focus.cloudbreakWithdrawalRound;
			mCloudbreakConfirmation={};
			mSelectedIndex=0; // A new confirmation always starts on Keep fighting.
			mMoveRepeatTimer=.18f;
			return result;
		}
		if (click && withdrawal.resume.Contains(input.cloudbreakHumanPointerX,input.cloudbreakHumanPointerY)) {
			ClosePanel();
			result.closedPanel=true;
			return result;
		}
		if (!canWithdraw && ((pointerClick && SystemGraphicsButton(panelX, panelY, panelW, panelH).Contains(input.mouseX, input.mouseY)) ||
			(input.interactPressed && mSelectedIndex == kSystemGraphicsRow))) {
			mSystemMenuPage = SystemMenuPage::Graphics;
			mSelectedIndex = 0;
			mFeedbackText.clear();
			mFeedbackTimer = 0.0f;
			return result;
		}
		if (input.interactPressed && mSelectedIndex<static_cast<int>(options.size())) {
			const GameUiActionKind action = options[static_cast<size_t>(mSelectedIndex)].action;
			if (action == GameUiActionKind::GameUiSetLanguageChinese) {
				mLanguage = GameUiLanguage::SimplifiedChinese;
				mFeedbackText = Localize(GameUiTextId::LanguageChangedChinese);
			}
			else if (action == GameUiActionKind::GameUiSetLanguageEnglish) {
				mLanguage = GameUiLanguage::English;
				mFeedbackText = Localize(GameUiTextId::LanguageChangedEnglish);
			}
			else if (action == GameUiActionKind::GameUiSetLanguageJapanese) {
				mLanguage = GameUiLanguage::Japanese;
				mFeedbackText = Localize(GameUiTextId::LanguageChangedJapanese);
			}
			else if (mSelectedIndex == 3) {
				mSystemMenuPage = SystemMenuPage::Controls;
				mSelectedIndex = 0;
				mFeedbackText.clear();
				mFeedbackTimer = 0.0f;
				return result;
			}
			else {
				ClosePanel();
				result.closedPanel = true;
				return result;
			}
			mFeedbackTimer = 1.8f;
		}
		return result;
	}

	if (mPanel == Panel::OriginTrouble) {
		const std::vector<NoticeBoardOption> options = BuildOriginTroubleOptions();
		mSelectedIndex = ClampSelection(options.size());
		bool mouseOptionActivated = false;
		if (input.mousePositionValid) {
			const float vw = static_cast<float>((std::max)(1, input.viewportWidth));
			const float vh = static_cast<float>((std::max)(1, input.viewportHeight));
			const bool fourRouteOrigin = GetIsekaiSandboxPlayerRpgProfile().origin ==
				IsekaiSandboxPlayerOriginKind::ArchaeologyDropout ||
				GetIsekaiSandboxPlayerRpgProfile().origin == IsekaiSandboxPlayerOriginKind::BeastClinicAssistant;
			const float panelW = fourRouteOrigin
				? (std::min)(920.0f, vw * 0.56f)
				: (std::min)(880.0f, vw * 0.54f);
			const float panelX = vw - panelW - 28.0f;
			const float optionTop = (std::max)(410.0f, vh * 0.42f);
			const float optionH = fourRouteOrigin
				? (std::min)(82.0f, (vh - optionTop - 54.0f) / 4.0f)
				: (std::min)(78.0f, (vh - optionTop - 54.0f) / 5.0f);
			for (int index = 0; index < static_cast<int>(options.size()); ++index) {
				if (PointInsideRect(input.mouseX, input.mouseY,
					panelX + 28.0f, optionTop + static_cast<float>(index) * optionH,
					panelW - 56.0f, optionH - 8.0f)) {
					mSelectedIndex = index;
					mouseOptionActivated = input.mousePrimaryPressed;
					break;
				}
			}
		}
		if (std::fabs(input.moveY) < 0.25f) {
			mMoveRepeatTimer = 0.0f;
		}
		else if (mMoveRepeatTimer <= 0.0f) {
			MoveSelection(input.moveY > 0.0f ? -1 : 1, options.size());
			mMoveRepeatTimer = 0.18f;
		}
		if ((input.interactPressed || mouseOptionActivated) && !options.empty()) {
			const NoticeBoardOption& option = options[static_cast<size_t>(mSelectedIndex)];
			if (!option.enabled) {
				mFeedbackText = LocalizeGameUiRuntimeText(option.disabledFeedback, mLanguage);
				mFeedbackTimer = 2.8f;
				return result;
			}
			result.action.kind = option.action;
			result.action.actor = focus.actor;
			result.action.target = focus.target;
			result.action.questId = option.questId;
			result.action.price = option.price;
			ClosePanel();
			result.closedPanel = true;
		}
		return result;
	}

#include "IsekaiArenaMenuInput.inl"

	const bool noticeBoardPanel = mPanel == Panel::NoticeBoard;
	const GameUiFocusContext& selectionFocus = noticeBoardPanel && mPanelFocus.target.IsValid()
		? mPanelFocus : interactionFocus;
	const std::vector<NoticeBoardOption> options = noticeBoardPanel
		? BuildNoticeBoardOptions(board, selectionFocus)
		: mPanel == Panel::Merchant
		? BuildMerchantOptions(board, inventory, interactionFocus)
		: std::vector<NoticeBoardOption>{};
	mSelectedIndex = ClampSelection(options.size());
	bool mouseActivated = false;
	if (input.mousePositionValid && (mPanel == Panel::NoticeBoard || mPanel == Panel::Merchant)) {
		const float vw = static_cast<float>((std::max)(1, input.viewportWidth));
		const float vh = static_cast<float>((std::max)(1, input.viewportHeight));
		const bool boardPanel = mPanel == Panel::NoticeBoard;
		const float panelW = (std::min)(vw * 0.84f, 1120.0f);
		const float panelH = (std::min)(vh * (boardPanel ? 0.94f : 0.80f), 760.0f);
		const float panelX = (vw - panelW) * 0.5f;
		const float panelY = (vh - panelH) * 0.5f;
		const float listX = panelX + 28.0f;
		const float listY = panelY + (boardPanel ? 138.0f : 126.0f);
		const float listW = panelW * 0.49f;
		const float rowH = boardPanel ? 88.0f : 66.0f;
		const int visibleCount = (std::max)(3,
			static_cast<int>((panelH - (boardPanel ? 206.0f : 184.0f)) / (rowH + 8.0f)));
		const int first = mPanel == Panel::NoticeBoard
			? (std::max)(0, (std::min)(mSelectedIndex - visibleCount / 2,
				(std::max)(0, static_cast<int>(options.size()) - visibleCount)))
			: 0;
		const int last = (std::min)(static_cast<int>(options.size()), first + visibleCount);
		for (int index = first; index < last; ++index) {
			if (PointInsideRect(input.mouseX, input.mouseY, listX,
				listY + static_cast<float>(index - first) * (rowH + 8.0f), listW, rowH)) {
				mSelectedIndex = index;
				mouseActivated = input.mousePrimaryPressed;
				break;
			}
		}
	}

	if (std::fabs(input.moveY) < 0.25f) {
		mMoveRepeatTimer = 0.0f;
	}
	else if (mMoveRepeatTimer <= 0.0f) {
		MoveSelection(input.moveY > 0.0f ? -1 : 1, options.size());
		mMoveRepeatTimer = 0.18f;
	}

	if (noticeBoardPanel) {
		mFocusedOptionStableId = options.empty() ? std::string{} : options[static_cast<size_t>(mSelectedIndex)].questId;
	}
	if (input.interactPressed || mouseActivated) {
		result.action = ConfirmSelection(selectionFocus, options);
	}
	return result;
}

int GameUiSystem::CloudbreakRecapOptionAt(int viewportWidth, int viewportHeight, float x, float y, bool canRematch) {
	if (viewportWidth<=0 || viewportHeight<=0 || !(x>=0.f && y>=0.f && x<viewportWidth && y<viewportHeight)) return -1;
	const float inverseScale=1.f/GameUiCanvasScale(static_cast<float>(viewportWidth),static_cast<float>(viewportHeight));
	const auto layout=IsekaiCastleBattle::BuildRecapLayout(
		static_cast<float>((std::max)(1L,std::lround(viewportWidth*inverseScale))),
		static_cast<float>((std::max)(1L,std::lround(viewportHeight*inverseScale))),canRematch);
	const auto option=layout.OptionAt(x*inverseScale,y*inverseScale);
	return option ? static_cast<int>(*option) : -1;
}

GameUiFrameDrawData GameUiSystem::BuildFrameDrawData(
	int viewportWidth,
	int viewportHeight,
	const GameUiFocusContext& rawFocus,
	const IsekaiSandboxQuestHudFeedback& quest,
	const IsekaiSandboxQuestBoardFeedback& board,
	const IsekaiSandboxTownStateFeedback& town,
	const IsekaiSandboxInventoryFeedback& inventory,
	const IsekaiSandboxCraftingFeedback& crafting,
	const IsekaiSandboxLivingWorldReactionFeedback& livingWorld,
	const std::vector<GameUiOverworldRegionLabel>& rawOverworldRegionLabels,
	const std::vector<GameUiOverworldPartyLabel>& rawOverworldPartyLabels,
	const std::vector<GameUiOverworldNodeLabel>& rawOverworldNodeLabels,
	const std::vector<GameUiOverworldIntelHint>& rawOverworldIntelHints,
	const GameUiCombatFeedback& combat) const {
	GameUiFrameDrawData data = {};
	data.hudDensity = mHudDensity;
	data.persistentPanelCoverageBudget = mHudDensity == GameUiHudDensity::Minimal
		? 0.10f
		: (mHudDensity == GameUiHudDensity::Expanded ? 0.24f : 0.18f);
	if (viewportWidth <= 0 || viewportHeight <= 0) {
		return data;
	}
	const float canvasScale = GameUiCanvasScale(
		static_cast<float>(viewportWidth), static_cast<float>(viewportHeight));
	const GameUiPhysicalCanvasScaleScope physicalCanvasScaleScope(canvasScale);
	const float inverseCanvasScale = 1.0f / canvasScale;
	viewportWidth = (std::max)(1,
		static_cast<int>(std::lround(static_cast<float>(viewportWidth) * inverseCanvasScale)));
	viewportHeight = (std::max)(1,
		static_cast<int>(std::lround(static_cast<float>(viewportHeight) * inverseCanvasScale)));
	GameUiFocusContext focus = rawFocus;
	ConvertScreenCoordinatesToUiCanvas(focus, inverseCanvasScale);
	std::vector<GameUiOverworldRegionLabel> overworldRegionLabels = rawOverworldRegionLabels;
	std::vector<GameUiOverworldPartyLabel> overworldPartyLabels = rawOverworldPartyLabels;
	std::vector<GameUiOverworldNodeLabel> overworldNodeLabels = rawOverworldNodeLabels;
	std::vector<GameUiOverworldIntelHint> overworldIntelHints = rawOverworldIntelHints;
	ConvertScreenCoordinatesToUiCanvas(overworldRegionLabels, inverseCanvasScale);
	ConvertScreenCoordinatesToUiCanvas(overworldPartyLabels, inverseCanvasScale);
	ConvertScreenCoordinatesToUiCanvas(overworldNodeLabels, inverseCanvasScale);
	ConvertScreenCoordinatesToUiCanvas(overworldIntelHints, inverseCanvasScale);
	if (IsPanelOpen() && mPanel != Panel::StrategicMap) {
		// A character presentation camera invalidates strategic screen projections.
		// Keep campaign markers on the campaign map instead of drawing their cached
		// positions over a live dialogue, recruitment, or inventory model.
		overworldRegionLabels.clear();
		overworldPartyLabels.clear();
		overworldNodeLabels.clear();
		overworldIntelHints.clear();
	}
	const bool showStatusHud = GetEnvironmentFlag(L"DX12_GAME_UI_STATUS_HUD", false);
	const bool overworldLayer = focus.isekaiActive && focus.currentLayer == "OverworldMap";
	const bool showCloudbreakSettlement = focus.isekaiActive && combat.cloudbreakSettlement && !IsPanelOpen();
	const bool showCloudbreakDeployment = focus.isekaiActive && combat.cloudbreakDeploying &&
		!showCloudbreakSettlement && !IsPanelOpen();
	const IsekaiSandboxPlayerRpgProfile& rpgProfile = GetIsekaiSandboxPlayerRpgProfile();
	// The owning round, not distance to the arena flag, controls these ambient
	// campaign reminders. The task journal and world state remain untouched.
#ifdef ISEKAI_GY31_ARENA
	const bool showAmbientCampaignHud = false; // All four entries are standalone battles.
#else
	const bool showAmbientCampaignHud = !combat.adventurerArenaRound;
#endif
	const bool hasObjectiveHudCandidate = focus.isekaiActive && showAmbientCampaignHud &&
		quest.visible && quest.hasVisibleProgress && !quest.objectiveText.empty() &&
		(!overworldLayer || mHudDensity == GameUiHudDensity::Expanded);
	const bool showOriginProblemHud = focus.isekaiActive && showAmbientCampaignHud && rpgProfile.confirmed &&
		!rpgProfile.firstProblemResolved && !focus.deferRemoteOriginHint &&
		!hasObjectiveHudCandidate && !IsPanelOpen();
	const bool showObjectiveHud = hasObjectiveHudCandidate && !IsPanelOpen();
	const bool showTownStateHud = focus.isekaiActive &&
		mHudDensity == GameUiHudDensity::Expanded &&
		town.visible &&
		(town.hudReady || town.economyChanged) &&
		!showObjectiveHud &&
		!IsPanelOpen();
	// The Living World presentation/runtime is retired from the active game.
	// Keep the data parameter for asset/API compatibility, but never submit its
	// former upper-right HUD even if stale feedback is supplied by a tool.
	const bool showLivingWorldHud = false;
	const bool foregroundFeedback=mWorldFeedbackTimer>0.f && !mWorldFeedbackText.empty();
	const auto* campaignOutcome=mCampaignOutcomes.Read(IsekaiCampaignOutcomePresentation::CanPresent(
		focus.campaignOutcomeSurface,foregroundFeedback,IsPanelOpen() || mOriginArrivalAttentionTimer>0.f ||
		showCloudbreakDeployment || showCloudbreakSettlement));
	const bool showWorldFeedbackToast = campaignOutcome || (!combat.tntArenaRound && focus.isekaiActive &&
		foregroundFeedback &&
		mOriginArrivalAttentionTimer <= 0.0f &&
		!showCloudbreakDeployment && // The new deployment's live state replaces the previous attempt toast.
		!IsPanelOpen() &&
		(mWorldFeedbackPriority ||
			(!showObjectiveHud && !showOriginProblemHud && !focus.focusValid)));
	data.visible = IsPanelOpen() || showCloudbreakSettlement || showCloudbreakDeployment ||
		(focus.isekaiActive && focus.focusValid && (focus.originProblemContact || focus.arcanePrimerContact || focus.halfHouseContact || focus.fishingBank || focus.ironfordCantContext || focus.relicAssayContact || focus.companionFieldAccordContact || focus.noticeBoard || focus.merchant || focus.adventurer || focus.oldRuinsChest || focus.reliefDistribution || focus.restRecover || focus.roamingEncounter || focus.arena || focus.townNpc || focus.frontierQuartermaster || focus.frontierSurveySite || focus.frontierCamp || focus.frontierResourceSite || focus.frontierDeepLair || focus.settlementIndustry)) ||
		(focus.isekaiActive && !overworldRegionLabels.empty()) ||
		(focus.isekaiActive && !overworldPartyLabels.empty()) ||
		(focus.isekaiActive && !overworldNodeLabels.empty()) ||
		(focus.isekaiActive && !overworldIntelHints.empty()) ||
		showWorldFeedbackToast ||
		showObjectiveHud ||
		showOriginProblemHud ||
		showTownStateHud ||
		showLivingWorldHud ||
		(focus.isekaiActive && combat.valid && !overworldLayer) ||
		overworldLayer ||
		(focus.isekaiActive && showStatusHud);
	data.capturesGameplayInput = IsPanelOpen() || showCloudbreakSettlement;
	if (!data.visible) {
		return data;
	}

	std::vector<GameUiRectCommand>& rects = data.rects;
	const float vw = static_cast<float>(viewportWidth);
	const float vh = static_cast<float>(viewportHeight);
#ifdef ISEKAI_GY31_ARENA
	// The portable application never offers the campaign map. Keep the
	// original admission progress, without its unrelated labels or E prompt.
	if (overworldLayer && !showCloudbreakSettlement && !showCloudbreakDeployment) {
		using namespace isekai::trial;
		const float u = (std::min)(vw/1584.f,vh/960.f);
		const float cx=vw*.5f,cy=vh*.5f;
		const GameUiColor gold{.92f,.75f,.44f,1.f};
		const auto name=choice==Match::Attack ? "霧堤城・攻撃側" : choice==Match::Defend ? "霧堤城・防衛側" :
			choice==Match::Trio ? "ニアと TNT の共闘" : "平原の決戦";
		PushRect(rects,0,0,vw,vh,{.051f,.086f,.153f,1.f});
		PushTextCenteredInBox(rects,0,cy-89*u,vw,67*u,name,3.1f*u,kText);
		for (float d : {-1.f,1.f}) PushRect(rects,cx+(d*125-90)*u,cy,180*u,1.2f*u,gold);
		PushRect(rects,cx-3*u,cy-4*u,6*u,9*u,gold);
		const bool progress=foregroundFeedback && mWorldFeedbackText.find("準備中")!=std::string::npos;
		PushTextCenteredInBox(rects,0,cy+24*u,vw,43*u,progress?mWorldFeedbackText:"戦場を準備しています…",1.84f*u,gold);
		PushTextCenteredInBox(rects,0,cy+87*u,vw,36*u,"F5　再戦　　 F10　戦場選択",1.7f*u,kMutedText);
		return data;
	}
#endif
	if (showCloudbreakSettlement) {
		// This result is part of GameUI. The scene owns the recap selection,
		// human input edges, availability, results and surviving combatants.
		const auto tr = [&](const char* zh, const char* en, const char* ja) -> std::string {
			return mLanguage == GameUiLanguage::English ? en : mLanguage == GameUiLanguage::Japanese ? ja : zh;
		};
		const auto layout=IsekaiCastleBattle::BuildRecapLayout(vw,vh,combat.cloudbreakRematchAvailable);
		const int optionCount=layout.optionCount;
		const int choice = (std::clamp)(combat.cloudbreakSettlementChoice, 0, optionCount - 1);
		const float u=layout.scale, panelW=layout.panel.w, panelH=layout.panel.h;
		const float x=layout.panel.x, y=layout.panel.y;
		constexpr GameUiColor solidLeather{.158f,.111f,.080f,1.f};
		constexpr GameUiColor attackColor{.98f,.61f,.40f,1.f};
		constexpr GameUiColor defenseColor{.62f,.85f,.69f,1.f};
		PushRect(rects,0.f,0.f,vw,vh,kTransparentBlack);
		PushRect(rects,x+8.f*u,y+10.f*u,panelW,panelH,kPanelShadow);
		PushRect(rects,x,y,panelW,panelH,solidLeather);
		PushRectOutline(rects,x,y,panelW,panelH,2.5f*u,kPanelEdge);
		PushRect(rects,x+3.f*u,y+3.f*u,panelW-6.f*u,89.f*u,kHeader);
		PushTextCenteredInBox(rects,x+20.f*u,y+10.f*u,panelW-40.f*u,24.f*u,
			combat.siegeMapName.empty() ? tr("战报","Battle report","戦闘報告") :
				combat.siegeMapName+tr(" · 战报"," · Battle report","・戦闘報告"),1.92f*u,kMutedText);
		PushTextCenteredInBox(rects,x+20.f*u,y+37.f*u,panelW-40.f*u,47.f*u,
			combat.cloudbreakSettlementTitle.empty() ? tr("战斗结束", "Battle over", "戦闘終了") : combat.cloudbreakSettlementTitle,
			3.95f*u,kWarnText);

		const float inset = 24.f*u, gap = 12.f*u;
		const float statW = (panelW-inset*2.f-gap)*.5f;
		const auto stat = [&](float left, const std::string& title, int alive, int initial, GameUiColor accent) {
			const float top = y+106.f*u;
			PushRect(rects,left,top,statW,62.f*u,kOption);
			PushTextCenteredInBox(rects,left+6.f*u,top+3.f*u,statW-12.f*u,22.f*u,title,1.87f*u,accent);
			PushTextCenteredInBox(rects,left+6.f*u,top+27.f*u,statW-12.f*u,26.f*u,
				std::to_string(alive)+" / "+std::to_string(initial),2.54f*u,kText);
			const float trackW = statW-14.f*u;
			PushRect(rects,left+7.f*u,top+55.f*u,trackW,3.f*u,kPanelShadow);
			const float ratio = initial > 0 ? Clamp01(static_cast<float>(alive)/static_cast<float>(initial)) : 0.f;
			if (ratio > 0.f) PushRect(rects,left+7.f*u,top+55.f*u,trackW*ratio,3.f*u,accent);
		};
		stat(x+inset,tr("攻方剩余", "ATTACKERS REMAINING", "攻撃側の残存"),
			combat.cloudbreakAttackersAlive,combat.cloudbreakAttackersInitial,attackColor);
		stat(x+inset+statW+gap,tr("守方剩余", "DEFENDERS REMAINING", "防衛側の残存"),
			combat.cloudbreakDefendersAlive,combat.cloudbreakDefendersInitial,defenseColor);

		const std::array<std::string,IsekaiCastleBattle::kWorksAssets> assets{
			tr("撞锤", "Battering ram", "破城槌"),
			tr("魔法投石机", "Arc catapult", "魔法投石機"),
			tr("西梯", "West ladder", "西の攻城梯子"),
			tr("东梯", "East ladder", "東の攻城梯子"),
			tr("城头弩炮", "Wall ballista", "城壁の弩砲"),
			tr("正门", "Main gate", "正門"),
			tr("西墙", "West wall", "西壁"),
			tr("守城投石机", "Defender catapult", "防衛投石機"),
		};
		constexpr std::size_t attackerAssetCount = 4;
		for (std::size_t i = 0; i < assets.size(); ++i) {
			if (static_cast<IsekaiCastleBattle::WorksAsset>(i)==IsekaiCastleBattle::WorksAsset::DefenseArc &&
				!combat.cloudbreakHasDefenseArc) continue;
			const bool attack = i < attackerAssetCount;
			const auto row = attack ? i : i-attackerAssetCount;
			const float left = x+inset+(attack ? 0.0f : statW+gap);
			const float top = y+(176.f+27.f*row)*u;
			const float statusW = statW*.36f;
			std::string status;
			GameUiColor accent = kMutedText;
			switch (combat.cloudbreakAssets[i]) {
			case GameUiCloudbreakAssetState::Intact: status = tr("完好", "Intact", "無傷"); accent = defenseColor; break;
			case GameUiCloudbreakAssetState::Damaged: status = tr("受损", "Damaged", "損傷"); accent = kWarnText; break;
			case GameUiCloudbreakAssetState::Lost: status = tr("失去", "Lost", "喪失"); accent = attackColor; break;
			default: status = tr("未知", "Unknown", "不明"); break;
			}
			PushRect(rects,left,top,statW,24.f*u,kOption);
			PushRect(rects,left+statW-statusW,top,statusW,24.f*u,kHeader);
			PushTextCenteredInBox(rects,left+5.f*u,top,statW-statusW-10.f*u,24.f*u,assets[i],1.62f*u,kText);
			PushTextCenteredInBox(rects,left+statW-statusW+3.f*u,top,statusW-6.f*u,24.f*u,status,1.56f*u,accent);
		}

		const std::string options[] = {
			tr("返回竞技场入口", "Return to the arena entrance", "闘技場入口へ戻る"),
			tr("原阵营再战", "Rematch on this side", "同じ陣営で再戦"),
			tr("换阵营再战", "Switch sides and rematch", "陣営を替えて再戦")
		};
		for (int i=0; i<optionCount; ++i) {
			const auto& box=layout.options[i];
			const float bx=box.x, by=box.y, bw=box.w;
			const bool selected = i == choice;
			PushRect(rects,bx,by,bw,box.h,selected ? kOptionSelected : kOption);
			PushRectOutline(rects,bx,by,bw,box.h,(selected ? 2.f : 1.f)*u,selected ? kWarnText : kPanelEdge);
			if (selected) PushRect(rects,bx+2.f*u,by+5.f*u,3.f*u,32.f*u,kWarnText);
			PushTextCenteredInBox(rects,bx+10.f*u,by,bw-20.f*u,box.h,options[i],2.25f*u,
				selected && combat.cloudbreakInputReady ? kText : kMutedText);
		}
		const std::string confirmKey = combat.cloudbreakConfirmKey.empty() ? "E" : combat.cloudbreakConfirmKey;
		const auto navigation = mGamepadConnected ? tr("左摇杆：选择", "Left stick: select", "左スティック：選択")
			: tr("W/S 或 ↑↓：选择", "W/S or ↑↓: select", "W/S または ↑↓：選択");
		const auto confirm = "["+confirmKey+"]"+(mGamepadConnected ? " / [A]" : "")+
			tr("：确认", ": confirm", "：決定");
		const auto footer = !combat.cloudbreakInputReady
			? tr("松开确认键后再继续", "Release confirm to continue", "決定ボタンを離してから続ける")
			: tr("左键点击", "Click", "クリック")+"  |  "+
				(optionCount > 1 ? navigation+"  |  " : std::string{})+confirm;
		PushTextCenteredInBox(rects,x+inset,y+panelH-30.f*u,panelW-inset*2.f,24.f*u,footer,1.82f*u,
			combat.cloudbreakInputReady ? kMutedText : kWarnText);
		return data;
	}
	if (mPanel == Panel::StrategicMap && !mTeravaAtlas.regionalTravel &&
		IsekaiTerava::SurfaceResource().Ready() && vw > 0.f && vh > 0.f) {
		const auto& state = mTeravaAtlas;
		const auto bar = BuildTeravaAtlasLayout(vw, vh);
		const auto tr = [&](const char* zh, const char* en, const char* ja) { return TeravaText(mLanguage, zh, en, ja); };
		const float s = bar.s, m = bar.margin;
		const IsekaiTerava::Camera cam{state.view, vw, vh};
		auto& terrain = IsekaiTerava::SurfaceResource();
		data.campaignSurface = terrain.Surface(cam);
		const GameUiColor ink{.075f, .110f, .114f, .96f}, gold{.96f,.86f,.63f,1.f};
		const GameUiColor light{.89f,.92f,.85f,1.f}, low{.69f,.80f,.75f,1.f};
		const auto project = [&](float x, float z) { return cam.Project(x,z,terrain.Height(x,z)); };
		if (state.mode == 2) {
			const auto& route = IsekaiTerava::Generated::Route;
			for (size_t i = 1; i < std::size(route); ++i) {
				const auto a = project(route[i-1][0],route[i-1][1]), b = project(route[i][0],route[i][1]);
				const int segments = (std::min)(160, (std::max)(1, static_cast<int>(std::hypot(b.x-a.x,b.y-a.y)/(6.f*s))));
				for (int j = 0; j <= segments; ++j) {
					const float t = static_cast<float>(j) / static_cast<float>(segments);
					PushBareUiRect(rects, a.x+(b.x-a.x)*t-1.5f*s, a.y+(b.y-a.y)*t-1.5f*s,3.f*s,3.f*s,gold);
				}
			}
		}
		struct LabelBox { float l,t,r,b; };
		std::vector<LabelBox> textBoxes;
		const auto& nodes = IsekaiTerava::Generated::Nodes;
		for (int pass = 0; pass < 2; ++pass) for (size_t i = 0; i < std::size(nodes); ++i) {
			const auto& n = nodes[i];
			if (!TeravaNodeVisible(n, cam)) continue;
			const bool picked = static_cast<int>(i)==state.picked || (state.mode==2 && std::string_view(n.id)=="PV036");
			const bool major = n.kind==0 || *n.liveKey!=0;
			if ((pass==0)!=(major||picked)) continue;
			const auto q = project(n.x,n.z);
			if (!PointInsideRect(q.x,q.y,2.f,2.f,vw-4.f,vh-4.f)) continue;
			const float r = (picked?5.5f:major?4.7f:n.kind==3?2.7f:3.5f) * s;
			const GameUiColor color = picked||major?gold:n.kind==3
				? (n.status==0 ? GameUiColor{.70f,.85f,.59f,1.f} : GameUiColor{.89f,.68f,.38f,1.f})
				: GameUiColor{.68f,.81f,.79f,1.f};
			PushDiamondSymbol(rects,q.x,q.y,r*2.f,1.3f*s,color,picked || n.kind!=3);
			if (!picked && !major && !(n.kind==1 && state.view.widthKm < 610.f)) continue;
			std::string name=tr(n.zh,n.en,n.ja);
			if (picked && n.kind==3 && *n.goodZh) name+=" · "+std::string(tr(n.goodZh,n.goodEn,n.goodJa));
			const float size=(picked?1.56f:1.27f)*s, x=q.x+r+4.f*s;
			const auto bw=TextWidth(name,size), bh=TextHeight(name,size);
			for (const auto y : {q.y-bh*.52f, q.y-bh-4.f*s, q.y+4.f*s}) {
				const LabelBox b{x,y,x+bw+5.f*s,y+bh+3.f*s};
				if (b.t<bar.y+bar.buttonH+7.f*s || b.r>vw-m || b.b>vh-72.f*s ||
					std::any_of(textBoxes.begin(),textBoxes.end(),[&](const LabelBox& o){
						return b.l<o.r&&b.r>o.l&&b.t<o.b&&b.b>o.t;
					})) continue;
				textBoxes.push_back(b);
				PushBareUiRect(rects,x-2.f*s,y-1.f*s,b.r-x+2.f*s,b.b-y,{.058f,.096f,.088f,.72f});
				PushText(rects,x,y,name,size,picked||major?gold:light);
				break;
			}
		}
		PushBareUiRect(rects,0,0,vw,bar.y+bar.buttonH+19.f*s,{.055f,.10f,.115f,.88f});
		PushText(rects,m,m-4.f*s,tr("特拉瓦大陆","TERAVA","テラヴァ大陸"),2.5f*s,gold);
		PushText(rects,m,m+24.f*s,tr("战役地图","CAMPAIGN MAP","戦略地図"),1.16f*s,low);
		const char* buttons[]={tr("全大陆","Continent","大陸"),tr("中央诸城","Heartland","中央諸都市"),
			tr("绿落村道","Greenfall","緑落周辺"),tr("等比俯图","Plan view","真上"),tr("旅行地图","Travel map","移動画面")};
		for (int i=0;i<5;++i) {
			const auto x=bar.ButtonX(i);
			const bool selected=state.mode==i;
			PushBareUiRect(rects,x,bar.y,bar.buttonW,bar.buttonH,selected?gold:ink);
			PushRectOutline(rects,x,bar.y,bar.buttonW,bar.buttonH,1.15f*s,{.63f,.67f,.53f,.85f});
			PushTextCenteredInBox(rects,x+2.f*s,bar.y,bar.buttonW-4.f*s,bar.buttonH,buttons[i],1.30f*s,selected?ink:light);
		}
		const float range=cam.Width()*IsekaiTerava::KilometersPerUnit;
		const int ruler=range>815?200:range>350?100:range>170?50:range>75?25:10;
		const float barW=vw*static_cast<float>(ruler)/range, y=vh-40.f*s;
		PushBareUiRect(rects,m,y,barW,1.5f*s,gold);
		PushBareUiRect(rects,m,y,1.5f*s,6.f*s,gold);
		PushBareUiRect(rects,m+barW-1.5f*s,y,1.5f*s,6.f*s,gold);
		PushText(rects,m,y+9.f*s,std::to_string(ruler)+" km",1.18f*s,gold);
		const float infoW=(std::min)(400.f*s,vw*.44f), infoX=vw-m-infoW, infoY=vh-118.f*s;
		PushBareUiRect(rects,infoX,infoY,infoW,99.f*s,ink);
		std::string title=tr("东西 1,155 km · 南北 750 km","1,155 km E-W / 750 km N-S","東西 1,155 km・南北 750 km");
		std::string sub=tr("陆地约 60 万平方公里","Land area: about 600,000 sq km","陸地面積：約60万平方キロ");
		if (state.mode==2) { title=tr("绿落收购路","Road to Greenfall","緑落への集荷路");sub="PV036 - Greenfall / 25.08 km"; }
		if (state.picked >= 0) {
			const auto& n=nodes[state.picked];
			title=tr(n.zh,n.en,n.ja);
			if(n.kind==3) sub=std::string(tr(n.goodZh,n.goodEn,n.goodJa))+" · "+(n.status==2?tr("季节观察","Seasonal","季節"):n.status==1?tr("条件产地","Conditional","条件付き"):tr("主产","Main produce","主産物"));
			else if(*n.liveKey) sub=tr("从「旅行地图」前往","Use Travel map to visit","移動画面から訪問");
			else sub=tr("尚未开放旅行","Travel not available","移動先は未開放");
		}
		PushText(rects,infoX+12.f*s,infoY+10.f*s,title,1.52f*s,gold);
		PushText(rects,infoX+12.f*s,infoY+35.f*s,sub,1.28f*s,light);
		PushText(rects,infoX+12.f*s,infoY+61.f*s,
			tr("滚轮缩放 · 拖动 · V 切换","Wheel zoom / Drag / V switch","ホイール・ドラッグ・V 切替"),1.19f*s,low);
		return data;
	}
	float persistentPanelArea = 0.0f;
	const auto recordPersistentPanel = [&](float width, float height) {
		persistentPanelArea += (std::max)(0.0f, width) * (std::max)(0.0f, height);
	};
	const float scale = vw < 1000.0f ? 2.0f : 3.0f;
	const auto bindingKey = [&](EcsInputBindingId binding, const char* fallback) {
		return mInputBindings
			? InputActionLayer::VirtualKeyDisplayName(mInputBindings->KeyboardBinding(binding))
			: std::string(fallback);
	};
	const auto runtimeText = [&](const std::string& stableEnglishText) {
		return LocalizeGameUiRuntimeText(stableEnglishText, mLanguage);
	};
	const auto localizeCompactGoldNotation = [&](std::string text) {
		const std::string gold = Localize(GameUiTextId::CurrencyGold);
		for (size_t index = 1; index + 4 < text.size(); ++index) {
			if (text[index] != ' ' || text[index - 1] < '0' || text[index - 1] > '9') continue;
			if (text.compare(index, 5, " gold") != 0 && text.compare(index, 5, " GOLD") != 0) continue;
			text.replace(index, 5, " " + gold);
			index += gold.size();
		}
		for (size_t index = 1; index < text.size(); ++index) {
			if (text[index] != 'G' || text[index - 1] < '0' || text[index - 1] > '9') continue;
			const bool compactSuffix = index + 1 == text.size() ||
				text[index + 1] == ' ' || text[index + 1] == ',' || text[index + 1] == '.' ||
				text[index + 1] == ')' || text[index + 1] == '|' || text[index + 1] == ';';
			if (!compactSuffix) continue;
			text.replace(index, 1, " " + gold);
			index += gold.size();
		}
		return text;
	};
	const auto displayRuntimeText = [&](const std::string& stableEnglishText) {
		std::string localized = runtimeText(stableEnglishText);
		if (localized == stableEnglishText && !stableEnglishText.empty() && stableEnglishText.front() == '[') {
			const size_t close = stableEnglishText.find(']');
			if (close != std::string::npos) {
				const std::string status = stableEnglishText.substr(1, close - 1);
				const size_t titleBegin = stableEnglishText.find_first_not_of(' ', close + 1);
				const std::string title = titleBegin == std::string::npos
					? std::string{}
					: stableEnglishText.substr(titleBegin);
				localized = "[" + runtimeText(status) + "]" +
					(title.empty() ? std::string{} : " " + runtimeText(title));
			}
		}
		// Strategic-map focus labels and structured status lines are assembled from
		// independently localizable resources. Resolve each component at draw time;
		// this also repairs labels cached as English immediately before a language
		// switch without translating internal IDs or simulation data.
		for (const char* separator : { " - ", " / " }) {
			if (localized != stableEnglishText) break;
			const std::string delimiter(separator);
			if (stableEnglishText.find(delimiter) == std::string::npos) continue;
			std::string result;
			size_t begin = 0;
			while (begin <= stableEnglishText.size()) {
				const size_t end = stableEnglishText.find(delimiter, begin);
				const std::string component = stableEnglishText.substr(
					begin, end == std::string::npos ? std::string::npos : end - begin);
				if (!result.empty()) result += delimiter;
				result += runtimeText(component);
				if (end == std::string::npos) break;
				begin = end + delimiter.size();
			}
			localized = result;
			break;
		}
		return localizeCompactGoldNotation(localized);
	};
	if (mPanel == Panel::OriginSelection) {
		const auto originText = [&](const char* zh, const char* en, const char* ja) -> std::string {
			return mLanguage == GameUiLanguage::English ? std::string(en) :
				(mLanguage == GameUiLanguage::Japanese ? std::string(ja) : std::string(zh));
		};
		struct OriginPresentation {
			const char* titleZh;
			const char* titleEn;
			const char* titleJa;
			const char* fantasyZh;
			const char* fantasyEn;
			const char* fantasyJa;
			const char* advantageZh;
			const char* advantageEn;
			const char* advantageJa;
			const char* debtZh;
			const char* debtEn;
			const char* debtJa;
			const char* contactZh;
			const char* contactEn;
			const char* contactJa;
			const char* itemsZh;
			const char* itemsEn;
			const char* itemsJa;
			const char* problemZh;
			const char* problemEn;
			const char* problemJa;
			GameUiColor accent;
		};
		static const OriginPresentation kOrigins[] = {
			{ "加班到异界的协调员", "OVERTIME COORDINATOR", "残業転生の調整役",
			  "你回复第417次“收到”后，召唤阵把它当成了勇者报名。人事系统记作自愿离职——至少有一个系统处理得很快。", "The circle read your 417th 'noted' as a hero application. HR logged a voluntary resignation; at least one system processed it quickly.", "417回目の「承知しました」を召喚陣が勇者志願と誤読。人事は自主退職で処理した。少なくとも一つのシステムは速かった。",
			  "交涉 · 统御 · 任务分诊", "Negotiation · leadership · request triage", "交渉・統率・依頼の優先整理",
			  "人人都坚信你说过“我来跟进”", "Everyone is certain you volunteered to follow up", "全員が「私が対応します」と聞いた気でいる",
			  "绿落镇仪式文员", "Greenfall ritual clerk", "グリーンフォールの儀式書記",
			  "弯折写字板 · 红笔 · 借来的短剑", "Bent clipboard · red pen · borrowed short sword", "曲がった帳板・赤ペン・借り物の短剣",
			  "三个团体同时拿来“最紧急”的委托", "Three groups deliver the most urgent request at once", "三つの団体が同時に「最優先」の依頼を持ち込む",
			  { 0.72f, 0.48f, 0.96f, 1.0f } },
			{ "保修期外维修员", "OUT-OF-WARRANTY REPAIRER", "保証外の修理屋",
			  "电梯写着“绝对安全”。你修好它，它把你送到了异世界层。售后认为这属于用户操作不当。", "The lift said 'perfectly safe.' You fixed it; it found the otherworld floor. Support classified that as user error.", "「絶対安全」の昇降機を直したら異世界階へ。サポートは利用者の操作ミスと判定した。",
			  "工艺 · 拆解 · 装备诊断", "Craft · salvage · equipment diagnosis", "工芸・分解・装備診断",
			  "村里所有坏东西现在都归你负责", "Everything broken in the village is now your responsibility", "村の故障品はすべてあなたの担当になった",
			  "绿落镇水井管理员", "Greenfall well keeper", "グリーンフォールの井戸番",
			  "异界多用工具 · 铜线 · 固执的扳手", "Otherworld multitool · copper wire · stubborn wrench", "異界工具・銅線・頑固なレンチ",
			  "水井、磨坊和诊所都在争抢同一个零件", "The well, mill, and clinic all need the same spare part", "井戸、製粉所、診療所が同じ部品を求めている",
			  { 0.42f, 0.82f, 0.52f, 1.0f } },
			{ "深夜代班厨师", "NIGHT-SHIFT COOK", "深夜勤務の料理人",
			  "你救下了最后一锅咖喱。锅没事，你转生了。店长给锅记了全勤，给你记了旷工。", "You saved the last pot of curry. It survived; you reincarnated. The manager gave the pot perfect attendance and marked you absent.", "最後のカレー鍋を救い、鍋は無事であなたは転生。店長は鍋を皆勤、あなたを欠勤扱いにした。",
			  "料理 · 炼金 · 交易", "Cooking · alchemy · trade", "料理・錬金・交易",
			  "香味会吸引饥饿的客人，也包括魔物", "The aroma attracts hungry customers, including monsters", "香りは空腹の客を呼ぶ。魔物も含めて",
			  "日市商队军需官", "Sunmarket quartermaster", "サンマーケット隊商の補給係",
			  "调味罐 · 旅行锅 · 最后一份咖喱", "Seasoning tin · travel pan · final curry sample", "調味缶・旅鍋・最後のカレー",
			  "最后的调味料该救人、赚钱，还是拿来引怪", "Use the last seasoning to feed, profit, or bait predators", "最後の調味料を食事、商売、魔物の囮のどれに使うか",
			  { 0.94f, 0.68f, 0.28f, 1.0f } },
			{ "延毕考古生", "ARCHAEOLOGY DROPOUT", "留年考古学生",
			  "你打开导师说“等我回来”的箱子。箱子毕业了，你转生了；你的论文仍在审核。", "You opened the box marked 'wait for supervisor.' The box graduated and you reincarnated; your thesis is still under review.", "「教授を待て」の箱を開けた。箱は卒業、あなたは転生。論文だけはまだ審査中。",
			  "遗物学 · 古代语 · 野外调查", "Relic lore · ancient tongue · fieldwork", "遺物学・古代語・野外調査",
			  "古代遗物已把你登记成值班人员", "An ancient relic has registered you as staff", "古代遺物に当直職員として登録された",
			  "旧遗迹探索者", "Old Ruins seeker", "旧遺跡の探索者",
			  "田野笔记 · 软毛刷 · 封印遗片", "Field notebook · soft brush · sealed relic fragment", "野帳・柔らかい刷毛・封印遺片",
			  "遗物要求交接值班：翻译、造假、上交，或直接打卡", "The relic requests a shift handover: translate, forge, surrender, or clock in", "遺物の当直引継ぎを翻訳、偽造、提出、あるいは受諾する",
			  { 0.32f, 0.78f, 0.92f, 1.0f } },
			{ "宠物急诊助理", "BEAST-CLINIC ASSISTANT", "魔獣診療助手",
			  "八只获救的猫踩中了转生确认键。它们一致拒绝负责，诊所最终判定这是团队协作事故。", "Eight rescued cats stepped on the reincarnate button. None accepted liability; the clinic filed it as a team-coordination incident.", "保護猫八匹が転生ボタンを踏んだ。誰も責任を認めず、診療所は共同作業事故として処理した。",
			  "魔物共情 · 医疗 · 驯养", "Beast empathy · medicine · taming", "魔獣共感・治療・飼育",
			  "所有流浪魔物都觉得你今天值班", "Every stray monster assumes you are on call", "野良魔獣は皆、あなたが当直だと思っている",
			  "野林兽民斥候", "Wild Forest beastfolk scout", "野林の獣人斥候",
			  "被咬过的绷带 · 零食袋 · 诊疗手套", "Chewed bandage · treat pouch · clinic gloves", "噛まれた包帯・おやつ袋・診療手袋",
			  "受伤幼兽正在逃猎人：治疗、驯服、送还，或用它谈判", "A wounded young monster flees hunters: treat, tame, return, or negotiate", "傷ついた幼獣を治療、飼育、返還、あるいは交渉に使う",
			  { 0.92f, 0.46f, 0.62f, 1.0f } },
			{ "露营装备测评员", "CAMPING-GEAR TESTER", "野営用品テスター",
			  "你给帐篷打了满分。雷电给了不同意见；品牌方仍坚持这是极端环境下的个例。", "You gave the tent five stars. Lightning posted a different review; the brand called it an extreme-condition outlier.", "テントに満点を付けたが、雷は別評価。メーカーは極端な条件の例外だと主張した。",
			  "生存 · 采集 · 路线判断", "Survival · foraging · route sense", "生存・採集・経路判断",
			  "转生帐篷偏偏少了一根主杆", "Your reincarnated tent is missing exactly one pole", "転生したテントは支柱が一本だけ足りない",
			  "野林巡林者", "Wild Forest ranger", "野林の巡林者",
			  "防水布 · 半个指南针 · 缺杆帐篷", "Weatherproof tarp · half compass · poleless tent", "防水布・半分の方位磁針・支柱なしテント",
			  "唯一干燥营地夹在巡逻路线与魔物兽径之间", "The only dry campsite lies between a patrol and a monster trail", "唯一乾いた野営地が巡回路と魔獣道の間にある",
			  { 0.34f, 0.80f, 0.68f, 1.0f } },
			{ "道场常驻陪练", "DOJO SPARRING PARTNER", "道場の常駐相手",
			  "你躲过第999拳，却被庆祝第1000拳的横幅绊倒。道场把事故剪成了招生宣传片。", "You dodged punch 999, then tripped over the banner for punch 1,000. The dojo edited it into a recruitment video.", "999発目を避け、1000発記念幕で転倒。道場は事故映像を入門募集動画に編集した。",
			  "近战 · 防护 · 训练", "Melee · guard · training", "近接・防御・訓練",
			  "守军把印刷错误当真，认定你是冠军", "A printing error convinced the guard you are a champion", "誤植を守備隊が信じ、あなたを王者だと思っている",
			  "绿落镇守备教官", "Greenfall watch trainer", "グリーンフォール守備教官",
			  "护身训练服 · 裂竹剑 · 冰袋", "Padded jacket · split bamboo sword · ice pack", "防具稽古着・割れた竹刀・氷嚢",
			  "公开决斗已经贴出：应战、找替补、揭穿，或改成民兵课", "A public duel is posted: fight, substitute, expose, or turn it into training", "公開決闘に応じる、代役を立てる、訂正する、民兵訓練に変える",
			  { 0.94f, 0.40f, 0.32f, 1.0f } },
			{ "熬夜网游团长", "LATE-NIGHT RAID LEADER", "徹夜レイドリーダー",
			  "服务器迁移时，你的账号、人和指挥麦一起被迁到了异世界。队友祝你新服开荒顺利，然后全员下线。", "During server migration, your account, body, and raid mic moved worlds together. The party wished you luck on the new server, then logged off.", "サーバー移行で本人も指揮マイクも異世界へ。仲間は新サーバー攻略を祈り、全員ログアウトした。",
			  "战术 · 招募 · 士气", "Tactics · recruitment · morale", "戦術・勧誘・士気",
			  "现实战场没有红圈，队友也看不见你的标记", "Real battle has no red circles, and allies cannot see your markers", "現実の戦場に赤円はなく、仲間にはマーカーも見えない",
			  "绿落镇冒险者招募人", "Greenfall adventurer recruiter", "グリーンフォールの冒険者勧誘人",
			  "批注攻略纸 · 润喉糖 · 木制队标", "Annotated raid sheet · lozenge · wooden party marker", "書込み攻略表・のど飴・木製隊印",
			  "先招到两名真人，再用没有提示圈的方式处理威胁", "Recruit two real people, then face a threat without telegraph circles", "二人を勧誘し、予告円のない脅威に挑む",
			  { 0.46f, 0.62f, 0.96f, 1.0f } }
		};
		static const char* kPastLifeCardZh[] = {
			"前世：项目协调", "前世：设备维修", "前世：深夜厨房", "前世：考古研究",
			"前世：动物护理", "前世：露营测评", "前世：道场陪练", "前世：网游带团"
		};
		static const char* kPastLifeCardEn[] = {
			"PAST: COORDINATION", "PAST: REPAIR", "PAST: NIGHT KITCHEN", "PAST: ARCHAEOLOGY",
			"PAST: ANIMAL CARE", "PAST: CAMPING TEST", "PAST: SPARRING", "PAST: RAID LEADING"
		};
		static const char* kPastLifeCardJa[] = {
			"前世：進行調整", "前世：設備修理", "前世：深夜厨房", "前世：考古研究",
			"前世：動物看護", "前世：野営評価", "前世：道場相手", "前世：レイド指揮"
		};
		static const char* kSpeciesZh[] = { "人类", "半身人", "兽民", "狐族", "蜥族", "霜灵", "魔裔", "哥布林", "兽人" };
		static const char* kSpeciesEn[] = { "HUMAN", "HALFLING", "BEASTFOLK", "FOXKIND", "LIZARDFOLK", "FROST SPIRIT", "DEMONKIN", "GOBLIN", "ORC" };
		static const char* kSpeciesJa[] = { "人間", "ハーフリング", "獣人", "狐族", "蜥蜴族", "霜霊", "魔族", "ゴブリン", "オーク" };

		const float uiScale = vw < 1000.0f ? 1.55f : (vw < 1500.0f ? 1.90f : 2.25f);
		const float titleScale = uiScale * 1.35f;
		const float smallScale = uiScale * 0.76f;
		const float margin = (std::max)(18.0f, vw * 0.018f);
		const float headerH = (std::max)(74.0f, vh * 0.095f);
		const float headerBottom = (std::max)(94.0f, vh * 0.13f);
		const float footerTop = vh - (std::max)(90.0f, vh * 0.12f);
		const float leftW = (std::min)(520.0f, vw * 0.34f);
		const float cardGap = 12.0f;
		const float cardW = (leftW - cardGap) * 0.5f;
		const float cardH = (footerTop - headerBottom - cardGap * 3.0f) * 0.25f;
		const float centerX = margin + leftW + 18.0f;
		const float centerW = (std::max)(260.0f, vw * 0.30f);
		const float rightX = centerX + centerW + 18.0f;
		const float rightW = (std::max)(260.0f, vw - margin - rightX);
		const float languageGroupW = (std::min)(520.0f, (std::max)(330.0f, vw * 0.28f));
		const float languageGap = 8.0f;
		const float languageButtonW = (languageGroupW - languageGap * 2.0f) / 3.0f;
		const float languageX = vw - margin - languageGroupW;
		const float languageY = margin + 15.0f;
		const float languageH = 44.0f;
		const OriginPresentation& selected = kOrigins[(std::max)(0, (std::min)(mOriginIndex, 7))];
		// The UI rectangle pass is composited as an opaque overlay by the current
		// renderer, so a single full-screen tint would hide the production character
		// even when its world submission and projection are correct. Build the modal
		// scrim around the model viewport and leave an actual producer-to-pixel window.
		const GameUiColor originScrim = { 0.015f, 0.020f, 0.028f, 0.73f };
		PushRect(rects, 0.0f, 0.0f, vw, headerBottom, originScrim);
		PushRect(rects, 0.0f, headerBottom, centerX, footerTop - headerBottom, originScrim);
		PushRect(rects, centerX + centerW, headerBottom,
			(std::max)(0.0f, vw - centerX - centerW), footerTop - headerBottom, originScrim);
		PushRect(rects, 0.0f, footerTop, vw, vh - footerTop, originScrim);
		PushRect(rects, margin + 7.0f, margin + 8.0f, vw - margin * 2.0f, headerH, kPanelShadow);
		PushRect(rects, margin, margin, vw - margin * 2.0f, headerH, kHeader);
		PushRect(rects, margin, margin, 7.0f, headerH, selected.accent);
		const std::string originTitle = originText(
			"选择你的前世履历", "CHOOSE YOUR PREVIOUS LIFE", "前世の履歴を選ぶ");
		const std::string originSubtitle = originText(
			"前世干过的事会变成今生的本领，也会带来荒唐副作用和第一个麻烦。",
			"What you did before becomes a talent, an absurd side effect, and your first problem.",
			"前世の仕事は今生の才能になり、妙な副作用と最初の問題も連れてくる。");
		const float headingTextW = (std::max)(160.0f, languageX - margin - 54.0f);
		PushText(rects, margin + 26.0f, margin + 14.0f,
			originTitle, ScaleTextToWidth(originTitle, headingTextW, titleScale, titleScale * 0.70f), kText);
		PushText(rects, margin + 28.0f, margin + 45.0f,
			originSubtitle, ScaleTextToWidth(originSubtitle, headingTextW, smallScale, smallScale * 0.68f), kMutedText);

		static constexpr const char* kOriginLanguageNames[] = { "简体中文", "English", "日本語" };
		static constexpr GameUiColor kOriginLanguageAccents[] = {
			{ 0.30f, 0.86f, 0.88f, 1.0f },
			{ 0.96f, 0.72f, 0.26f, 1.0f },
			{ 0.96f, 0.48f, 0.66f, 1.0f }
		};
		const int currentLanguageIndex = mLanguage == GameUiLanguage::English ? 1 :
			(mLanguage == GameUiLanguage::Japanese ? 2 : 0);
		for (int index = 0; index < 3; ++index) {
			const float x = languageX + static_cast<float>(index) * (languageButtonW + languageGap);
			const bool current = currentLanguageIndex == index;
			const bool focused = current && mOriginFocusArea == 3;
			const GameUiColor accent = kOriginLanguageAccents[index];
			PushRect(rects, x + 4.0f, languageY + 5.0f, languageButtonW, languageH, kPanelShadow);
			PushRect(rects, x, languageY, languageButtonW, languageH,
				current ? GameUiColor{ accent.r * 0.24f, accent.g * 0.24f, accent.b * 0.24f, 0.98f } : kOption);
			PushRectOutline(rects, x, languageY, languageButtonW, languageH,
				focused ? 4.0f : (current ? 2.5f : 1.0f), current ? accent : kMutedText);
			PushTextCenteredInBox(rects, x + 7.0f, languageY, languageButtonW - 14.0f, languageH,
				kOriginLanguageNames[index], smallScale * 0.88f, current ? accent : kText);
		}

		for (int index = 0; index < 8; ++index) {
			const int column = index % 2;
			const int row = index / 2;
			const float x = margin + static_cast<float>(column) * (cardW + cardGap);
			const float y = headerBottom + static_cast<float>(row) * (cardH + cardGap);
			const OriginPresentation& origin = kOrigins[index];
			const bool active = mOriginIndex == index;
			PushRect(rects, x + 5.0f, y + 6.0f, cardW, cardH, kPanelShadow);
			PushRect(rects, x, y, cardW, cardH, active ? kOptionSelected : kPanel);
			PushRectOutline(rects, x, y, cardW, cardH, active ? 4.0f : 1.5f,
				active ? origin.accent : GameUiColor{ 0.32f, 0.36f, 0.40f, 0.72f });
			const float artH = (std::max)(44.0f, cardH * 0.42f);
			PushRect(rects, x + 7.0f, y + 7.0f, cardW - 14.0f, artH,
				GameUiColor{ origin.accent.r * 0.22f, origin.accent.g * 0.22f, origin.accent.b * 0.22f, 0.96f });
			const float cx = x + cardW * 0.5f;
			const float cy = y + artH * 0.53f;
			const float s = (std::min)(cardW, artH) * 0.46f;
			if (index == 0) {
				PushRectOutline(rects, cx - s * 0.42f, cy - s * 0.42f, s * 0.84f, s * 0.84f, 3.0f, origin.accent);
				PushRect(rects, cx - 2.0f, cy - s * 0.50f, 4.0f, s, origin.accent);
				PushRect(rects, cx - s * 0.50f, cy - 2.0f, s, 4.0f, origin.accent);
				PushRect(rects, cx - 7.0f, cy - 7.0f, 14.0f, 14.0f, kText);
			}
			else if (index == 1) {
				PushRect(rects, cx - s * 0.42f, cy - s * 0.10f, s * 0.84f, s * 0.52f, origin.accent);
				PushRect(rects, cx - s * 0.30f, cy - s * 0.34f, s * 0.60f, s * 0.28f, origin.accent);
				PushRect(rects, cx - s * 0.08f, cy + s * 0.10f, s * 0.16f, s * 0.32f, kPanel);
				PushRect(rects, cx + s * 0.52f, cy - s * 0.18f, s * 0.12f, s * 0.60f, GameUiColor{ 0.54f, 0.34f, 0.16f, 1.0f });
				PushRect(rects, cx + s * 0.38f, cy - s * 0.42f, s * 0.40f, s * 0.26f, origin.accent);
			}
			else if (index == 2) {
				PushRect(rects, cx - s * 0.52f, cy - s * 0.16f, s * 0.86f, s * 0.46f, origin.accent);
				PushRectOutline(rects, cx - s * 0.42f, cy - s * 0.42f, s * 0.66f, s * 0.30f, 4.0f, origin.accent);
				PushRect(rects, cx - s * 0.42f, cy + s * 0.30f, s * 0.22f, s * 0.22f, kText);
				PushRect(rects, cx + s * 0.12f, cy + s * 0.30f, s * 0.22f, s * 0.22f, kText);
				PushRect(rects, cx + s * 0.34f, cy - s * 0.05f, s * 0.28f, 4.0f, origin.accent);
			}
			else if (index == 3) {
				PushRect(rects, cx - s * 0.50f, cy - s * 0.40f, s * 0.18f, s * 0.82f, origin.accent);
				PushRect(rects, cx + s * 0.32f, cy - s * 0.40f, s * 0.18f, s * 0.82f, origin.accent);
				PushRect(rects, cx - s * 0.58f, cy - s * 0.50f, s * 1.16f, s * 0.14f, origin.accent);
				PushRectOutline(rects, cx - s * 0.15f, cy - s * 0.15f, s * 0.30f, s * 0.30f, 3.0f, kText);
				PushRect(rects, cx - 2.0f, cy - s * 0.32f, 4.0f, s * 0.64f, kText);
			}
			else if (index == 4) {
				PushRect(rects, cx - s * 0.12f, cy - s * 0.04f, s * 0.24f, s * 0.30f, origin.accent);
				PushRect(rects, cx - s * 0.42f, cy - s * 0.34f, s * 0.18f, s * 0.22f, origin.accent);
				PushRect(rects, cx - s * 0.14f, cy - s * 0.48f, s * 0.18f, s * 0.24f, origin.accent);
				PushRect(rects, cx + s * 0.14f, cy - s * 0.34f, s * 0.18f, s * 0.22f, origin.accent);
				PushRect(rects, cx + s * 0.34f, cy - s * 0.10f, s * 0.16f, s * 0.20f, origin.accent);
			}
			else if (index == 5) {
				PushRect(rects, cx - s * 0.50f, cy + s * 0.26f, s, s * 0.10f, origin.accent);
				PushRect(rects, cx - s * 0.42f, cy - s * 0.18f, s * 0.08f, s * 0.50f, origin.accent);
				PushRect(rects, cx + s * 0.34f, cy - s * 0.18f, s * 0.08f, s * 0.50f, origin.accent);
				PushRect(rects, cx - s * 0.38f, cy - s * 0.18f, s * 0.76f, s * 0.08f, origin.accent);
				PushRect(rects, cx - s * 0.05f, cy - s * 0.52f, s * 0.10f, s * 0.78f, kText);
			}
			else if (index == 6) {
				PushRect(rects, cx - s * 0.48f, cy - s * 0.08f, s * 0.96f, s * 0.16f, origin.accent);
				PushRect(rects, cx - s * 0.08f, cy - s * 0.48f, s * 0.16f, s * 0.96f, origin.accent);
				PushRect(rects, cx - s * 0.23f, cy - s * 0.23f, s * 0.46f, s * 0.46f, kText);
			}
			else {
				PushRect(rects, cx - s * 0.10f, cy - s * 0.46f, s * 0.20f, s * 0.20f, origin.accent);
				PushRect(rects, cx - s * 0.46f, cy - s * 0.12f, s * 0.20f, s * 0.20f, origin.accent);
				PushRect(rects, cx + s * 0.26f, cy - s * 0.12f, s * 0.20f, s * 0.20f, origin.accent);
				PushRect(rects, cx - s * 0.18f, cy - s * 0.18f, s * 0.36f, s * 0.48f, kText);
				PushRect(rects, cx - s * 0.48f, cy + s * 0.12f, s * 0.24f, s * 0.30f, kText);
				PushRect(rects, cx + s * 0.24f, cy + s * 0.12f, s * 0.24f, s * 0.30f, kText);
			}
			const std::string title = originText(origin.titleZh, origin.titleEn, origin.titleJa);
			const char* cardLine = mLanguage == GameUiLanguage::English ? kPastLifeCardEn[index] :
				(mLanguage == GameUiLanguage::Japanese ? kPastLifeCardJa[index] : kPastLifeCardZh[index]);
			PushTextCenteredInBox(rects, x + 8.0f, y + artH + 7.0f, cardW - 16.0f, 24.0f,
				title, uiScale, active ? origin.accent : kText);
			PushTextCenteredInBox(rects, x + 10.0f, y + artH + 32.0f, cardW - 20.0f,
				(std::max)(18.0f, cardH - artH - 38.0f), cardLine, smallScale, kMutedText);
		}

		// The middle is deliberately transparent: the production CubeRig character is
		// rendered by the world behind this frame, so the screen presents the same model
		// that enters play rather than a disconnected portrait placeholder.
		PushRectOutline(rects, centerX, headerBottom, centerW, footerTop - headerBottom, 3.0f,
			mOriginFocusArea == 1 ? selected.accent : GameUiColor{ 0.38f, 0.42f, 0.46f, 0.78f });
		PushRect(rects, centerX + 8.0f, headerBottom + 8.0f, centerW - 16.0f, 34.0f,
			GameUiColor{ 0.04f, 0.06f, 0.08f, 0.82f });
		PushTextCenteredInBox(rects, centerX + 8.0f, headerBottom + 8.0f, centerW - 16.0f, 34.0f,
			originText("你的异界身躯", "YOUR OTHERWORLD BODY", "異世界での身体"), smallScale, kText);
		const float speciesGap = 7.0f;
		const float speciesW = (centerW - speciesGap * 2.0f) / 3.0f;
		const float speciesH = 34.0f;
		const float speciesTop = footerTop - speciesH * 3.0f - speciesGap * 2.0f;
		for (int index = 0; index < 9; ++index) {
			const int column = index % 3;
			const int row = index / 3;
			const float x = centerX + static_cast<float>(column) * (speciesW + speciesGap);
			const float y = speciesTop + static_cast<float>(row) * (speciesH + speciesGap);
			const bool active = mOriginSpeciesIndex == index;
			PushRect(rects, x, y, speciesW, speciesH, active ? kOptionSelected : GameUiColor{ 0.05f, 0.07f, 0.09f, 0.88f });
			PushRectOutline(rects, x, y, speciesW, speciesH, active ? 3.0f : 1.0f,
				active ? selected.accent : GameUiColor{ 0.30f, 0.34f, 0.38f, 0.72f });
			const char* speciesName = mLanguage == GameUiLanguage::English ? kSpeciesEn[index] :
				(mLanguage == GameUiLanguage::Japanese ? kSpeciesJa[index] : kSpeciesZh[index]);
			PushTextCenteredInBox(rects, x + 3.0f, y, speciesW - 6.0f, speciesH,
				FitTextToWidth(speciesName, speciesW - 10.0f, smallScale), smallScale, active ? selected.accent : kText);
		}

		PushRect(rects, rightX + 6.0f, headerBottom + 7.0f, rightW, footerTop - headerBottom, kPanelShadow);
		PushRect(rects, rightX, headerBottom, rightW, footerTop - headerBottom, kPanel);
		PushRect(rects, rightX, headerBottom, 6.0f, footerTop - headerBottom, selected.accent);
		PushText(rects, rightX + 24.0f, headerBottom + 20.0f,
			originText(selected.titleZh, selected.titleEn, selected.titleJa), titleScale, selected.accent);
		const float detailScale = uiScale * 0.82f;
		const float detailW = rightW - 48.0f;
		const float detailRowH = 68.0f;
		const float detailRowStride = 76.0f;
		const auto detailRow = [&](float y, const std::string& icon, const std::string& label,
			const std::string& value, const GameUiColor& color) {
			PushRect(rects, rightX + 20.0f, y, detailW, detailRowH, GameUiColor{ color.r * 0.13f, color.g * 0.13f, color.b * 0.13f, 0.96f });
			PushRect(rects, rightX + 20.0f, y, 5.0f, detailRowH, color);
			PushRect(rects, rightX + 34.0f, y + 16.0f, 36.0f, 36.0f, GameUiColor{ color.r, color.g, color.b, 0.28f });
			PushTextCenteredInBox(rects, rightX + 34.0f, y + 16.0f, 36.0f, 36.0f, icon, detailScale, color);
			PushText(rects, rightX + 82.0f, y + 7.0f, label, smallScale, color);
			const float valueWidth = detailW - 72.0f;
			const float fittedValueScale = ScaleTextToWidth(
				value, valueWidth * 1.72f, detailScale, smallScale * 0.58f);
			const std::vector<std::string> valueLines = WrapTextToWidth(
				value, valueWidth, fittedValueScale, 2);
			const float valueLineStride = TextHeight(value, fittedValueScale) + 2.0f;
			for (size_t line = 0; line < valueLines.size(); ++line) {
				PushText(rects, rightX + 82.0f, y + 32.0f + static_cast<float>(line) * valueLineStride,
					valueLines[line], fittedValueScale, kText);
			}
		};
		float detailY = headerBottom + 66.0f;
		const float accidentH = 104.0f;
		PushRect(rects, rightX + 20.0f, detailY, detailW, accidentH,
			GameUiColor{ selected.accent.r * 0.09f, selected.accent.g * 0.09f, selected.accent.b * 0.09f, 0.96f });
		PushText(rects, rightX + 32.0f, detailY + 8.0f,
			originText("转生事故", "REINCARNATION INCIDENT", "転生事故"), smallScale, selected.accent);
		const std::string incident = originText(selected.fantasyZh, selected.fantasyEn, selected.fantasyJa);
		const std::vector<std::string> incidentLines = WrapTextToWidth(
			incident, detailW - 24.0f, smallScale * 0.84f, 4);
		for (size_t line = 0; line < incidentLines.size(); ++line) {
			PushText(rects, rightX + 32.0f, detailY + 31.0f + static_cast<float>(line) * 16.0f,
				incidentLines[line], smallScale * 0.84f, kText);
		}
		detailY += accidentH + 8.0f;
		detailRow(detailY, "+", originText("前世专长", "PAST-LIFE TALENT", "前世の得意分野"),
			originText(selected.advantageZh, selected.advantageEn, selected.advantageJa), GameUiColor{ 0.42f, 0.86f, 0.54f, 1.0f });
		detailY += detailRowStride;
			detailRow(detailY, "!", originText("今生副作用", "NEW-LIFE SIDE EFFECT", "今生の副作用"),
			originText(selected.debtZh, selected.debtEn, selected.debtJa), GameUiColor{ 0.94f, 0.52f, 0.30f, 1.0f });
		detailY += detailRowStride;
			detailRow(detailY, "@", originText("异界接头人", "OTHERWORLD CONTACT", "異世界の連絡先"),
			originText(selected.contactZh, selected.contactEn, selected.contactJa), GameUiColor{ 0.40f, 0.74f, 0.94f, 1.0f });
		detailY += detailRowStride;
			detailRow(detailY, "[]", originText("转生行李", "REINCARNATION BAGGAGE", "転生時の荷物"),
			originText(selected.itemsZh, selected.itemsEn, selected.itemsJa), GameUiColor{ 0.86f, 0.74f, 0.36f, 1.0f });
		detailY += detailRowStride;
		const float problemH = (std::max)(70.0f, footerTop - detailY - 14.0f);
		PushRect(rects, rightX + 20.0f, detailY, detailW, problemH, GameUiColor{ selected.accent.r * 0.13f, selected.accent.g * 0.13f, selected.accent.b * 0.13f, 0.96f });
		PushRect(rects, rightX + 20.0f, detailY, detailW, 5.0f, selected.accent);
		PushText(rects, rightX + 34.0f, detailY + 14.0f,
			originText("第一个麻烦 · 转生落地后立即发生", "FIRST TROUBLE · BEGINS ON ARRIVAL", "最初の厄介事・到着直後に始まる"), smallScale, selected.accent);
		const std::vector<std::string> problemLines = WrapTextToWidth(
			originText(selected.problemZh, selected.problemEn, selected.problemJa),
			detailW - 28.0f, detailScale * 0.90f, 3);
		for (size_t line = 0; line < problemLines.size(); ++line) {
			PushText(rects, rightX + 34.0f, detailY + 43.0f + static_cast<float>(line) * 19.0f,
				problemLines[line], detailScale * 0.90f, kText);
		}

		PushRect(rects, margin, footerTop + 8.0f, vw - margin * 2.0f, vh - footerTop - margin - 8.0f, kHeader);
		const std::string originFooterHint = originText(
			"↑ 切换语言 · 方向键/摇杆选择 · E 确认 · 后续成长不会被永久锁死",
			"UP FOR LANGUAGE · ARROWS / STICK TO CHOOSE · E TO CONFIRM · FUTURE GROWTH STAYS OPEN",
			"↑ 言語切替・方向キー／スティックで選択・Eで決定・将来の成長は固定されない");
		PushText(rects, margin + 22.0f, footerTop + 27.0f,
			originFooterHint,
			ScaleTextToWidth(originFooterHint, (std::max)(160.0f, rightX - margin - 44.0f),
				smallScale, smallScale * 0.72f),
			kMutedText);
		const float actionGap = 12.0f;
		const float actionW = (rightW - actionGap) * 0.5f;
		const float actionY = footerTop + 18.0f;
		for (int index = 0; index < 2; ++index) {
			const float x = rightX + static_cast<float>(index) * (actionW + actionGap);
			const bool active = mOriginFocusArea == 2 && mOriginActionIndex == index;
			PushRect(rects, x, actionY, actionW, 52.0f, active ? kOptionSelected : kOption);
			PushRectOutline(rects, x, actionY, actionW, 52.0f, active ? 3.0f : 1.0f,
				index == 1 ? selected.accent : kMutedText);
			PushTextCenteredInBox(rects, x + 8.0f, actionY, actionW - 16.0f, 52.0f,
				index == 0 ? originText("随机命运", "RANDOM FATE", "運命に任せる") :
					originText("踏入这个世界", "ENTER THIS WORLD", "この世界へ入る"),
				uiScale, index == 1 ? selected.accent : kText);
		}
		return data;
	}
	if (mPanel == Panel::Fishing) {
		const auto fishingText = [&](const char* zh, const char* en, const char* ja) -> std::string {
			return mLanguage == GameUiLanguage::English ? std::string(en) :
				(mLanguage == GameUiLanguage::Japanese ? std::string(ja) : std::string(zh));
		};
		const IsekaiSandboxFishingFeedback fishing = BuildIsekaiSandboxFishingFeedback();
		const std::vector<NoticeBoardOption> options = BuildFishingOptions();
		const float uiScale = vw < 1200.0f ? 1.72f : 2.08f;
		const float smallScale = uiScale * 0.72f;
		const float margin = (std::max)(24.0f, vw * 0.026f);
		const float panelX = margin;
		const float panelY = (std::max)(22.0f, vh * 0.025f);
		const float panelW = vw - margin * 2.0f;
		const float panelH = vh - panelY * 2.0f;
		const float headerH = (std::max)(84.0f, vh * 0.095f);
		const float cardY = panelY + (std::max)(300.0f, vh * 0.35f);
		const float footerH = (std::max)(70.0f, vh * 0.085f);
		const float cardH = panelY + panelH - footerH - cardY - 18.0f;
		const float cardGap = 16.0f;
		const float cardW = (panelW - 64.0f - cardGap * 2.0f) / 3.0f;
		const float cardX = panelX + 32.0f;
		const GameUiColor water = { 0.08f, 0.36f, 0.50f, 0.98f };
		const GameUiColor shallow = { 0.12f, 0.58f, 0.64f, 1.0f };
		const GameUiColor reed = { 0.34f, 0.72f, 0.36f, 1.0f };
		const GameUiColor danger = { 0.94f, 0.34f, 0.26f, 1.0f };
		const GameUiColor gold = { 0.94f, 0.72f, 0.26f, 1.0f };
		const GameUiColor disabled = { 0.38f, 0.43f, 0.45f, 0.88f };
		const GameUiColor optionColors[3] = {
			{ 0.34f, 0.82f, 0.54f, 1.0f }, { 0.38f, 0.68f, 0.96f, 1.0f }, { 0.88f, 0.46f, 0.72f, 1.0f }
		};
		PushRect(rects, panelX, panelY, panelW, panelH, GameUiColor{ 0.025f, 0.055f, 0.066f, 0.45f });
		PushRectOutline(rects, panelX, panelY, panelW, panelH, 3.0f, shallow);
		PushRect(rects, panelX, panelY, panelW, headerH, GameUiColor{ 0.035f, 0.115f, 0.145f, 1.0f });
		PushRect(rects, panelX, panelY + headerH - 5.0f, panelW, 5.0f, shallow);
		PushText(rects, panelX + 28.0f, panelY + 15.0f,
			fishingText("绿落镇西南湖畔", "GREENFALL LAKESIDE", "グリーンフォールの湖畔"),
			uiScale * 1.25f, kText);
		PushText(rects, panelX + 30.0f, panelY + 53.0f,
			fishingText("公用鱼竿与鱼饵 · 免费使用", "PUBLIC ROD AND BAIT · FREE TO USE",
				"共用の竿と餌・無料で使えます"), smallScale, kMutedText);
		const std::string statusText = fishing.phase == IsekaiSandboxFishingPhase::Hooked
			? fishingText("鱼已咬钩", "LIVE LINE", "魚が掛かった")
			: fishing.phase == IsekaiSandboxFishingPhase::Landed
			? fishingText("渔获上岸", "CATCH LANDED", "釣果が上がった")
			: fishing.phase == IsekaiSandboxFishingPhase::LineBroken
			? fishingText("鱼已脱钩", "FISH GOT AWAY", "魚が逃げた")
			: fishingText("选择鱼饵", "CHOOSE BAIT", "餌を選ぶ");
		const GameUiColor statusColor = fishing.phase == IsekaiSandboxFishingPhase::LineBroken ? danger : shallow;
		PushRect(rects, panelX + panelW - 330.0f, panelY + 18.0f, 300.0f, 46.0f,
			GameUiColor{ statusColor.r * 0.14f, statusColor.g * 0.14f, statusColor.b * 0.14f, 1.0f });
		PushRectOutline(rects, panelX + panelW - 330.0f, panelY + 18.0f, 300.0f, 46.0f, 2.0f, statusColor);
		PushTextCenteredInBox(rects, panelX + panelW - 322.0f, panelY + 18.0f, 284.0f, 46.0f,
			FitTextToWidth(statusText, 280.0f, uiScale), uiScale, statusColor);

		const float riverX = panelX + 32.0f;
		const float riverY = panelY + headerH + 18.0f;
		const float riverW = panelW - 64.0f;
		const float riverH = cardY - riverY - 16.0f;
		PushRect(rects, riverX, riverY, riverW, riverH, GameUiColor{ water.r, water.g, water.b, 0.15f });
		if (fishing.phase == IsekaiSandboxFishingPhase::Hooked) {
			const float signalX = riverX + riverW * 0.50f;
			const float signalY = riverY + riverH * 0.48f;
			PushRect(rects, signalX - 3.0f, riverY + 8.0f, 6.0f, signalY - riverY - 8.0f, gold);
			PushRect(rects, signalX - 14.0f, signalY - 8.0f, 28.0f, 16.0f, danger);
			if (fishing.signal == IsekaiSandboxFishingSignal::BubbleRing) {
				PushRectOutline(rects, signalX - 44.0f, signalY - 30.0f, 88.0f, 60.0f, 4.0f, kText);
				PushRectOutline(rects, signalX - 74.0f, signalY - 50.0f, 148.0f, 100.0f, 3.0f, GameUiColor{ 0.72f, 0.94f, 0.96f, 0.72f });
			}
			else if (fishing.signal == IsekaiSandboxFishingSignal::FloatDart) {
				PushRect(rects, signalX - 110.0f, signalY - 3.0f, 220.0f, 6.0f, kText);
				PushRect(rects, signalX + 92.0f, signalY - 14.0f, 22.0f, 28.0f, kText);
			}
			else {
				for (int shake = -3; shake <= 3; ++shake) {
					PushRect(rects, signalX + shake * 18.0f - 3.0f,
						signalY - 42.0f + ((shake & 1) ? 14.0f : 0.0f), 6.0f, 30.0f, kText);
				}
			}
			const std::string signalText = fishing.signal == IsekaiSandboxFishingSignal::BubbleRing
				? fishingText("气泡环扩大：收线", "BUBBLE RING WIDENS: REEL", "泡の輪が広がる：巻く")
				: fishing.signal == IsekaiSandboxFishingSignal::FloatDart
				? fishingText("浮标横窜：放线", "FLOAT DARTS SIDEWAYS: SLACK", "浮きが横へ走る：緩める")
				: fishingText("鱼线原地颤动：稳住", "LINE TREMBLES IN PLACE: HOLD", "糸がその場で震える：耐える");
			PushTextCenteredInBox(rects, riverX + 20.0f, riverY + 12.0f, riverW - 40.0f, 36.0f,
				signalText, uiScale * 1.04f, kText);
			const float timerRatio = (std::max)(0.0f, (std::min)(1.0f,
				static_cast<float>(fishing.responseTenthsRemaining) /
				static_cast<float>((std::max)(1, fishing.catchKind == IsekaiSandboxFishingCatch::MoonleafTrout ? 42 :
					fishing.catchKind == IsekaiSandboxFishingCatch::GlassbackCarp ? 34 : 28))));
			PushRect(rects, riverX + 22.0f, riverY + riverH - 22.0f, riverW - 44.0f, 10.0f, GameUiColor{ 0.05f, 0.10f, 0.12f, 1.0f });
			PushRect(rects, riverX + 22.0f, riverY + riverH - 22.0f, (riverW - 44.0f) * timerRatio, 10.0f,
				timerRatio < 0.32f ? danger : gold);
		}
		else if (fishing.phase == IsekaiSandboxFishingPhase::Landed && !fishing.fishItemId.empty()) {
			PushItemThumbnail(rects, fishing.fishItemId, riverX + riverW * 0.5f - 70.0f,
				riverY + 22.0f, 140.0f, gold, GameUiColor{ 0.03f, 0.13f, 0.16f, 0.96f });
			PushTextCenteredInBox(rects, riverX + 20.0f, riverY + riverH - 62.0f, riverW - 40.0f, 36.0f,
				displayRuntimeText(fishing.fishName), uiScale * 1.05f, gold);
		}
		else {
			PushTextCenteredInBox(rects, riverX + 30.0f, riverY + 24.0f, riverW - 60.0f, 36.0f,
				fishing.phase == IsekaiSandboxFishingPhase::LineBroken
					? fishingText("选任意鱼饵即可再抛竿。", "PICK ANY BAIT TO CAST AGAIN.", "好きな餌で投げ直せます。")
					: fishingText("选一种公用鱼饵抛竿。", "CHOOSE A PUBLIC BAIT TO CAST.", "共用の餌を選んで投げる。"),
				uiScale * 0.92f, fishing.phase == IsekaiSandboxFishingPhase::LineBroken ? danger : kText);
		}

		static const char* kBaitZh[] = { "野生草药", "史莱姆胶", "怪物素材" };
		static const char* kBaitEn[] = { "WILD HERB", "SLIME GEL", "MONSTER MATERIAL" };
		static const char* kBaitJa[] = { "野草", "スライムジェル", "怪物素材" };
		static const char* kFishZh[] = { "月叶鳟", "镜背鲤", "收税鳗" };
		static const char* kFishEn[] = { "MOONLEAF TROUT", "GLASSBACK CARP", "TOLLKEEPER EEL" };
		static const char* kFishJa[] = { "月葉マス", "鏡背コイ", "通行税ウナギ" };
		for (int index = 0; index < static_cast<int>((std::min)(options.size(), size_t{ 3 })); ++index) {
			const float x = cardX + static_cast<float>(index) * (cardW + cardGap);
			const bool selected = index == ClampSelection(options.size());
			const GameUiColor color = optionColors[index];
			PushRect(rects, x + 6.0f, cardY + 7.0f, cardW, cardH, kPanelShadow);
			PushRect(rects, x, cardY, cardW, cardH, selected ? kOptionSelected : kOption);
			PushRectOutline(rects, x, cardY, cardW, cardH, selected ? 4.0f : 1.5f,
				options[index].enabled ? color : disabled);
			PushRect(rects, x, cardY, cardW, 7.0f, options[index].enabled ? color : disabled);
			std::string title = options[index].text;
			std::string sub;
			std::string detail;
			std::string itemId;
			if (fishing.phase == IsekaiSandboxFishingPhase::Idle || fishing.phase == IsekaiSandboxFishingPhase::LineBroken) {
				const IsekaiSandboxFishingBaitFeedback& bait = fishing.baits[static_cast<size_t>(index)];
				title = mLanguage == GameUiLanguage::English ? kBaitEn[index] :
					(mLanguage == GameUiLanguage::Japanese ? kBaitJa[index] : kBaitZh[index]);
				sub = mLanguage == GameUiLanguage::English ? kFishEn[index] :
					(mLanguage == GameUiLanguage::Japanese ? kFishJa[index] : kFishZh[index]);
				itemId = bait.fishItemId;
				detail = fishingText("公用", "PUBLIC", "共用") +
					fishingText(" · 反应 ", " · WINDOW ", "・反応 ") +
					std::to_string(bait.responseWindowTenths / 10) + "." +
					std::to_string(bait.responseWindowTenths % 10) + "s" +
					fishingText(" · 市价 ", " · VALUE ", "・相場 ") + std::to_string(bait.marketValue);
			}
			else if (fishing.phase == IsekaiSandboxFishingPhase::Hooked) {
				sub = index == 0 ? fishingText("浮标横窜时", "WHEN THE FLOAT DARTS", "浮きが横へ走る時") :
					index == 1 ? fishingText("鱼线颤动时", "WHEN THE LINE TREMBLES", "糸が震える時") :
					fishingText("气泡环扩大时", "WHEN BUBBLES WIDEN", "泡の輪が広がる時");
				detail = fishingText("正确拉力 ", "CLEAN PULLS ", "成功 ") + std::to_string(fishing.successfulPulls) + "/3" +
					fishingText(" · 线损 ", " · STRAIN ", "・負荷 ") + std::to_string(fishing.lineStrain) + "/2";
			}
			else {
				itemId = fishing.fishItemId;
				sub = index == 0 ? fishingText("实物进入背包，可在市场出售", "PHYSICAL INVENTORY ITEM · SELL AT MARKET", "現物を荷物へ・市場で売却") :
					index == 1 ? fishingText("首次放生提高河流守护与水务声望", "FIRST RELEASE: STEWARDSHIP + WATER STANDING", "初放流：保全と水務評判") :
					fishingText("双方恢复；每种鱼首次分享增加羁绊", "BOTH RECOVER · FIRST SHARE PER SPECIES BUILDS BOND", "双方回復・魚種ごとの初共有で絆上昇");
				detail = fishingText("已装包 ", "PACKED ", "荷物 ") +
					std::to_string(fishing.packedCounts[static_cast<size_t>(fishing.catchKind == IsekaiSandboxFishingCatch::GlassbackCarp ? 1 : fishing.catchKind == IsekaiSandboxFishingCatch::TollkeeperEel ? 2 : 0)]) +
					fishingText(" · 河流守护 ", " · STEWARDSHIP ", "・河川保全 ") + std::to_string(fishing.riverStewardship);
			}
			if (!itemId.empty()) PushItemThumbnail(rects, itemId, x + cardW * 0.5f - 45.0f, cardY + 24.0f, 90.0f, color);
			else {
				PushRect(rects, x + cardW * 0.5f - 34.0f, cardY + 28.0f, 68.0f, 68.0f,
					GameUiColor{ color.r * 0.20f, color.g * 0.20f, color.b * 0.20f, 1.0f });
				PushTextCenteredInBox(rects, x + cardW * 0.5f - 34.0f, cardY + 28.0f, 68.0f, 68.0f,
					index == 0 ? "~" : index == 1 ? "=" : "<", uiScale * 1.4f, color);
			}
			const float titleY = cardY + 124.0f;
			PushTextCenteredInBox(rects, x + 12.0f, titleY, cardW - 24.0f, 34.0f,
				FitTextToWidth(title, cardW - 30.0f, uiScale), uiScale, options[index].enabled ? color : disabled);
			const std::vector<std::string> subLines = WrapTextToWidth(sub, cardW - 32.0f, smallScale, 2);
			for (size_t line = 0; line < subLines.size(); ++line) {
				PushTextCenteredInBox(rects, x + 16.0f, titleY + 38.0f + static_cast<float>(line) * 19.0f,
					cardW - 32.0f, 18.0f, subLines[line], smallScale, kText);
			}
			PushRect(rects, x + 14.0f, cardY + cardH - 62.0f, cardW - 28.0f, 44.0f,
				GameUiColor{ color.r * 0.10f, color.g * 0.10f, color.b * 0.10f, 1.0f });
			PushTextCenteredInBox(rects, x + 20.0f, cardY + cardH - 62.0f, cardW - 40.0f, 44.0f,
				FitTextToWidth(detail, cardW - 44.0f, smallScale), smallScale,
				options[index].enabled ? kMutedText : disabled);
		}
		const float footerY = panelY + panelH - footerH;
		PushRect(rects, panelX, footerY, panelW, footerH, kHeader);
		PushText(rects, panelX + 28.0f, footerY + 22.0f,
			fishingText("左右选择 · E / 点击执行 · ESC 收竿",
				"LEFT/RIGHT · E/CLICK TO ACT · ESC TO PACK UP",
				"左右で選択・E／クリックで実行・ESCで納竿"), smallScale, kMutedText);
		PushText(rects, panelX + panelW - 460.0f, footerY + 22.0f,
			fishingText("尝试 ", "ATTEMPTS ", "挑戦 ") + std::to_string(fishing.attempts) +
			fishingText(" · 上岸 ", " · LANDED ", "・釣果 ") + std::to_string(fishing.catches) +
			fishingText(" · 断线 ", " · BREAKS ", "・糸切れ ") + std::to_string(fishing.failures),
			smallScale, statusColor);
		if (mFeedbackTimer > 0.0f && !mFeedbackText.empty()) {
			PushRect(rects, panelX + panelW * 0.26f, cardY - 48.0f, panelW * 0.48f, 38.0f,
				GameUiColor{ 0.08f, 0.025f, 0.02f, 0.96f });
			PushTextCenteredInBox(rects, panelX + panelW * 0.26f + 8.0f, cardY - 48.0f,
				panelW * 0.48f - 16.0f, 38.0f, FitTextToWidth(mFeedbackText, panelW * 0.48f - 24.0f, smallScale),
				smallScale, danger);
		}
		return data;
	}
	if (mPanel == Panel::IronfordCant) {
		const auto cantText = [&](const char* zh, const char* en, const char* ja) -> std::string {
			return mLanguage == GameUiLanguage::English ? std::string(en) :
				(mLanguage == GameUiLanguage::Japanese ? std::string(ja) : std::string(zh));
		};
		const IsekaiSandboxIronfordCantFeedback cant = BuildIsekaiSandboxIronfordCantFeedback();
		const std::vector<NoticeBoardOption> options = BuildIronfordCantOptions();
		const float uiScale = vw < 1200.0f ? 1.72f : 2.06f;
		const float smallScale = uiScale * 0.72f;
		const float margin = (std::max)(24.0f, vw * 0.026f);
		const float panelY = (std::max)(22.0f, vh * 0.025f);
		const float panelH = vh - panelY * 2.0f;
		const float headerH = (std::max)(98.0f, vh * 0.105f);
		const float footerH = (std::max)(76.0f, vh * 0.085f);
		const float contentY = panelY + headerH + 18.0f;
		const float contentH = panelH - headerH - footerH - 30.0f;
		const float gap = 16.0f;
		const float innerW = vw - margin * 2.0f;
		const float leftW = innerW * 0.29f;
		const float centerW = innerW * 0.34f;
		const float rightW = innerW - leftW - centerW - gap * 2.0f;
		const float leftX = margin;
		const float centerX = leftX + leftW + gap;
		const float rightX = centerX + centerW + gap;
		const GameUiColor iron = { 0.25f, 0.30f, 0.34f, 1.0f };
		const GameUiColor copper = { 0.88f, 0.50f, 0.19f, 1.0f };
		const GameUiColor brass = { 0.94f, 0.72f, 0.28f, 1.0f };
		const GameUiColor green = { 0.28f, 0.78f, 0.48f, 1.0f };
		const GameUiColor blue = { 0.32f, 0.62f, 0.92f, 1.0f };
		const GameUiColor red = { 0.92f, 0.30f, 0.20f, 1.0f };
		const GameUiColor dim = { 0.42f, 0.45f, 0.47f, 1.0f };
		const GameUiColor outcomeColor = cant.licensed ? green :
			cant.outcome == IsekaiSandboxIronfordCantOutcome::Provisional ? blue :
			cant.outcome == IsekaiSandboxIronfordCantOutcome::FurnaceFeedAuditor ? red : copper;

		PushRect(rects, 0.0f, 0.0f, vw, vh, GameUiColor{ 0.018f, 0.017f, 0.015f, 0.96f });
		PushRect(rects, margin + 8.0f, panelY + 9.0f, innerW, panelH, kPanelShadow);
		PushRect(rects, margin, panelY, innerW, panelH, GameUiColor{ 0.055f, 0.052f, 0.047f, 0.995f });
		PushRectOutline(rects, margin, panelY, innerW, panelH, 3.0f, copper);
		PushRect(rects, margin, panelY, innerW, headerH, GameUiColor{ 0.11f, 0.105f, 0.095f, 1.0f });
		PushRect(rects, margin, panelY + headerH - 5.0f, innerW, 5.0f, copper);
		PushRpgIcon(rects, "hammer", margin + 24.0f, panelY + 16.0f, 64.0f, copper);
		PushText(rects, margin + 108.0f, panelY + 18.0f,
			cantText("铁炉城 · 铁炉暗语登记", "IRONFORD · FORGE-CANT REGISTRY", "鉄炉城・鍛冶隠語登録"),
			uiScale * 1.22f, kText);
		PushText(rects, margin + 110.0f, panelY + 58.0f,
			FitTextToWidth(cantText("“免税”和“喂炉兽”只差一锤 · 观察工作，再让官僚主义替你下注",
				"ONE BLOW: 'DUTY-FREE' OR 'FEED THE FURNACE BEAST' · OBSERVE BEFORE FILING",
				"『免税』と『炉獣に餌』は一打違い・仕事を観察してから役所に賭けさせる"),
				innerW - 500.0f, smallScale), smallScale, kMutedText);
		const std::string status = cant.outcome == IsekaiSandboxIronfordCantOutcome::Corrected
			? cantText("见证改正完成", "WITNESSED CORRECTION FILED", "立会い訂正済み")
			: cant.licensed
			? cantText("正式识读", "LICENSED READER", "正式識読者")
			: cant.outcome == IsekaiSandboxIronfordCantOutcome::Provisional
			? cantText("临时工票", "PROVISIONAL CHIT", "仮作業票")
			: cant.outcome == IsekaiSandboxIronfordCantOutcome::FurnaceFeedAuditor
			? cantText("炉料审计员", "FURNACE-FEED AUDITOR", "炉餌監査官")
			: cant.evidenceMask == 0x7u
			? cantText("等待解释", "READY TO INTERPRET", "解釈待ち")
			: cantText("收集语境", "GATHER CONTEXT", "文脈収集中");
		PushRect(rects, margin + innerW - 340.0f, panelY + 22.0f, 312.0f, 48.0f,
			GameUiColor{ outcomeColor.r * 0.16f, outcomeColor.g * 0.16f, outcomeColor.b * 0.16f, 1.0f });
		PushRectOutline(rects, margin + innerW - 340.0f, panelY + 22.0f, 312.0f, 48.0f, 2.0f, outcomeColor);
		PushTextCenteredInBox(rects, margin + innerW - 332.0f, panelY + 22.0f, 296.0f, 48.0f,
			FitTextToWidth(status, 286.0f, uiScale), uiScale, outcomeColor);

		PushRect(rects, leftX, contentY, leftW, contentH, GameUiColor{ 0.075f, 0.078f, 0.078f, 0.98f });
		PushRectOutline(rects, leftX, contentY, leftW, contentH, 2.0f, iron);
		PushText(rects, leftX + 20.0f, contentY + 16.0f,
			cantText("实地语境笔记", "FIELD CONTEXT NOTEBOOK", "現場文脈ノート"), uiScale, brass);
		PushText(rects, leftX + 20.0f, contentY + 49.0f,
			cantText("已观察 ", "OBSERVED ", "観察済み ") + std::to_string(cant.evidenceCount) + "/3",
			smallScale, cant.evidenceCount == 3 ? green : kMutedText);
		static const char* kEvidenceZh[] = {
			"一锤开工，两锤应答：打击也是确认。",
			"称重后公开申报：重量不等于所有权。",
			"红铃响起便放下工具，让出危险区。"
		};
		static const char* kEvidenceEn[] = {
			"ONE BLOW STARTS WORK; TWO ANSWER IT: STRIKING ALSO CONFIRMS.",
			"WEIGHT IS DECLARED AFTER MEASURING; IT DOES NOT CLAIM OWNERSHIP.",
			"THE RED BELL MEANS RELEASE TOOLS AND YIELD THE DANGER FLOOR."
		};
		static const char* kEvidenceJa[] = {
			"一打で開始、二打で応答。打撃は確認でもある。",
			"計量後に公示する。重さは所有権ではない。",
			"赤い鐘で道具を放し、危険区画を譲る。"
		};
		const float evidenceY = contentY + 82.0f;
		const float evidenceGap = 13.0f;
		const float evidenceH = (contentH - 104.0f - evidenceGap * 2.0f) / 3.0f;
		for (int index = 0; index < 3; ++index) {
			const auto& evidence = cant.evidence[static_cast<size_t>(index)];
			const float y = evidenceY + static_cast<float>(index) * (evidenceH + evidenceGap);
			const GameUiColor color = evidence.observed ?
				(index == 0 ? copper : index == 1 ? blue : red) : dim;
			PushRect(rects, leftX + 16.0f, y, leftW - 32.0f, evidenceH,
				evidence.observed ? GameUiColor{ color.r * 0.10f, color.g * 0.10f, color.b * 0.10f, 1.0f }
					: GameUiColor{ 0.055f, 0.057f, 0.058f, 1.0f });
			PushRectOutline(rects, leftX + 16.0f, y, leftW - 32.0f, evidenceH, 2.0f, color);
			PushRpgIcon(rects, evidence.iconKind, leftX + 28.0f, y + 16.0f, 64.0f, color);
			PushText(rects, leftX + 106.0f, y + 16.0f,
				cantText(index == 0 ? "锤印" : index == 1 ? "秤印" : "停锤铃印",
					index == 0 ? "HAMMER MARK" : index == 1 ? "SCALE MARK" : "STOP-BELL MARK",
					index == 0 ? "槌印" : index == 1 ? "秤印" : "停止鐘印"), uiScale * 0.90f, color);
			const std::string observation = evidence.observed
				? cantText(kEvidenceZh[index], kEvidenceEn[index], kEvidenceJa[index])
				: cantText("尚未在天炉周围观察。", "NOT YET OBSERVED AROUND SKYFORGE.", "スカイフォージ周辺で未観察。 ");
			const std::vector<std::string> lines = WrapTextToWidth(observation,
				leftW - 138.0f, smallScale, 4);
			for (size_t line = 0; line < lines.size(); ++line) {
				PushText(rects, leftX + 106.0f, y + 52.0f + static_cast<float>(line) * 20.0f,
					lines[line], smallScale, evidence.observed ? kText : kMutedText);
			}
		}

		PushRect(rects, centerX, contentY, centerW, contentH, GameUiColor{ 0.065f, 0.060f, 0.052f, 0.98f });
		PushRectOutline(rects, centerX, contentY, centerW, contentH, 2.0f, brass);
		PushText(rects, centerX + 22.0f, contentY + 16.0f,
			cant.completed ? cantText("登记结果", "REGISTRY RESULT", "登録結果") :
			cantText("当前待译锤印", "CURRENT MARK UNDER OATH", "現在の誓約印"), uiScale, brass);
		if (!cant.completed) {
			const int step = (std::clamp)(cant.currentStep, 0, 2);
			const char* icon = step == 0 ? "hammer" : step == 1 ? "scale" : "bell";
			const GameUiColor markColor = step == 0 ? copper : step == 1 ? blue : red;
			PushRpgIcon(rects, icon, centerX + centerW * 0.5f - 82.0f, contentY + 78.0f, 164.0f, markColor);
			PushTextCenteredInBox(rects, centerX + 20.0f, contentY + 258.0f, centerW - 40.0f, 44.0f,
				cantText(step == 0 ? "锤印" : step == 1 ? "秤印" : "停锤铃印",
					step == 0 ? "HAMMER MARK" : step == 1 ? "SCALE MARK" : "STOP-BELL MARK",
					step == 0 ? "槌印" : step == 1 ? "秤印" : "停止鐘印"), uiScale * 1.08f, markColor);
			const std::string scene = step == 0
				? cantText("登记图把它放在敲击铁砧的工人头顶。", "THE REGISTRY PLACES IT ABOVE A WORKER STRIKING AN ANVIL.", "台帳では金床を打つ工員の上に置かれる。")
				: step == 1
				? cantText("登记图把它放在货箱与天平之间。", "THE REGISTRY PLACES IT BETWEEN A FREIGHT CRATE AND A BALANCE.", "台帳では荷箱と天秤の間に置かれる。")
				: cantText("登记图把它放在红色安全铃与坠落火钳下方。", "THE REGISTRY PLACES IT BELOW A RED SAFETY BELL AND FALLING TONGS.", "台帳では赤い安全鐘と落ちる火箸の下に置かれる。 ");
			const std::vector<std::string> sceneLines = WrapTextToWidth(scene, centerW - 64.0f, smallScale, 3);
			for (size_t line = 0; line < sceneLines.size(); ++line) {
				PushTextCenteredInBox(rects, centerX + 32.0f, contentY + 316.0f + static_cast<float>(line) * 22.0f,
					centerW - 64.0f, 22.0f, sceneLines[line], smallScale, kText);
			}
			PushBar(rects, centerX + 30.0f, contentY + contentH - 78.0f, centerW - 60.0f, 28.0f,
				static_cast<float>(cant.currentStep), 3.0f, markColor,
				cantText("已提交 ", "COMMITTED ", "提出済み ") + std::to_string(cant.currentStep) + "/3", smallScale);
			PushTextCenteredInBox(rects, centerX + 26.0f, contentY + contentH - 42.0f, centerW - 52.0f, 26.0f,
				cantText("提交后不会因关闭界面而撤销", "CLOSING THE PANEL DOES NOT UNFILE AN ANSWER", "画面を閉じても回答は撤回されない"),
				smallScale, kMutedText);
		}
		else {
			const std::string credential = cant.credentialItemId.empty()
				? "ironford_forge_cant_license" : cant.credentialItemId;
			PushItemThumbnail(rects, credential, centerX + centerW * 0.5f - 92.0f,
				contentY + 76.0f, 184.0f, outcomeColor);
			PushTextCenteredInBox(rects, centerX + 24.0f, contentY + 280.0f, centerW - 48.0f, 40.0f,
				status, uiScale * 1.08f, outcomeColor);
			const std::string resultLine = cant.licensed
				? cantText("永久：负重上限 +4 千克 · 铁炉声望 ", "PERMANENT: CARRY +4 KG · FORGE STANDING ", "永久：運搬 +4KG・鉄炉評価 ") + std::to_string(cant.forgeStanding)
				: cant.outcome == IsekaiSandboxIronfordCantOutcome::Provisional
				? cantText("一处误读 · 无负重许可 · 可支付 2 金币改正", "ONE MISREAD · NO CARRY PERMIT · CORRECT FOR 2 GOLD", "誤読1・運搬許可なし・2ゴールドで訂正")
				: cantText("两处误读 · 铁炉声望 -1 · 可支付 4 金币摆脱该职位", "TWO MISREADS · FORGE STANDING -1 · PAY 4 GOLD TO ESCAPE THE JOB", "誤読2・鉄炉評価-1・4ゴールドで役職解除");
			const std::vector<std::string> resultLines = WrapTextToWidth(resultLine, centerW - 62.0f, smallScale, 3);
			for (size_t line = 0; line < resultLines.size(); ++line) {
				PushTextCenteredInBox(rects, centerX + 31.0f, contentY + 338.0f + static_cast<float>(line) * 22.0f,
					centerW - 62.0f, 22.0f, resultLines[line], smallScale, kText);
			}
			PushRect(rects, centerX + 28.0f, contentY + contentH - 100.0f,
				centerW - 56.0f, 72.0f, GameUiColor{ outcomeColor.r * 0.10f, outcomeColor.g * 0.10f, outcomeColor.b * 0.10f, 1.0f });
			const std::string plateNotice = cant.outcome == IsekaiSandboxIronfordCantOutcome::Corrected
				? cantText("见证改正完成；旧错误留在页边，正式登记牌已钉上天炉外墙。",
					"WITNESSED CORRECTION FILED; THE OLD ERROR STAYS IN THE MARGIN AND THE FORMAL PLATE HANGS ON SKYFORGE.",
					"立会い訂正済み。旧誤りは余白に残り、正式登録板が外壁に掲示された。")
				: cant.licensed
				? cantText("天炉外墙已钉上你的登记牌。", "YOUR REGISTRY PLATE NOW HANGS ON SKYFORGE.", "登録板がスカイフォージ外壁に掲示された。")
				: cantText("错误身份会保留在背包与登记牌上。", "THE WRONG IDENTITY REMAINS IN YOUR PACK AND ON THE PLATE.", "誤った身分は荷物と登録板に残る。");
			const std::vector<std::string> plateLines =
				WrapTextToWidth(plateNotice, centerW - 96.0f, smallScale, 3);
			for (size_t line = 0; line < plateLines.size(); ++line) {
				PushTextCenteredInBox(rects, centerX + 48.0f,
					contentY + contentH - 91.0f + static_cast<float>(line) * 22.0f,
					centerW - 96.0f, 22.0f, plateLines[line], smallScale, outcomeColor);
			}
		}

		PushRect(rects, rightX, contentY, rightW, contentH, GameUiColor{ 0.070f, 0.069f, 0.067f, 0.98f });
		PushRectOutline(rects, rightX, contentY, rightW, contentH, 2.0f, iron);
		PushText(rects, rightX + 20.0f, contentY + 16.0f,
			cant.completed ? cantText("改正与后果", "CORRECTION & CONSEQUENCE", "訂正と結果") :
			cantText("提交一个含义", "COMMIT ONE MEANING", "意味を一つ提出"), uiScale, copper);
		PushText(rects, rightX + 20.0f, contentY + 49.0f,
			cantText("金币 ", "GOLD ", "ゴールド ") + std::to_string(cant.playerGold) +
			cantText(" · 已错 ", " · MISREADS ", "・誤読 ") + std::to_string(cant.mistakes), smallScale, kMutedText);
		const float cardY = contentY + 82.0f;
		const float cardGap = 16.0f;
		const float cardH = (std::min)(170.0f, (contentH - 106.0f - cardGap * 2.0f) / 3.0f);
		const GameUiColor optionColors[3] = { copper, blue, red };
		if (!options.empty()) {
			for (int index = 0; index < static_cast<int>(options.size()); ++index) {
				const float y = cardY + static_cast<float>(index) * (cardH + cardGap);
				const bool selected = index == ClampSelection(options.size());
				const bool correction = options[index].action == GameUiActionKind::IronfordCantCorrect;
				const GameUiColor color = correction ? outcomeColor : optionColors[index % 3];
				const std::string meaningId = options[index].questId;
				const char* icon = correction ? "scroll" :
					meaningId == "strike_work" ? "hammer" : meaningId == "weigh_declare" ? "scale" : "bell";
				PushRect(rects, rightX + 16.0f, y, rightW - 32.0f, cardH,
					selected ? kOptionSelected : kOption);
				PushRectOutline(rects, rightX + 16.0f, y, rightW - 32.0f, cardH,
					selected ? 4.0f : 1.5f, options[index].enabled ? color : dim);
				PushRpgIcon(rects, icon, rightX + 30.0f, y + 18.0f, 72.0f,
					options[index].enabled ? color : dim);
				const std::string name = correction
					? cantText("付费见证改正", "WITNESSED CORRECTION", "立会い訂正")
					: meaningId == "strike_work"
					? cantText("打击 / 开工", "STRIKE / WORK", "打撃 / 作業")
					: meaningId == "weigh_declare"
					? cantText("称重 / 申报", "WEIGH / DECLARE", "計量 / 申告")
					: cantText("停止 / 让行", "STOP / YIELD", "停止 / 譲る");
				PushText(rects, rightX + 118.0f, y + 20.0f,
					FitTextToWidth(name, rightW - 170.0f, uiScale), uiScale,
					options[index].enabled ? color : dim);
				const std::string detail = correction
					? cantText("花费 ", "COST ", "費用 ") + std::to_string(cant.correctionCost) +
						cantText(" 金币 · 最终声望 +1 · 解锁 +4 千克负重", " GOLD · FINAL STANDING +1 · UNLOCK +4 KG", "ゴールド・最終評価+1・運搬+4KG")
					: meaningId == "strike_work"
					? cantText("开始劳动、回应锤声、承认成品。", "BEGIN LABOUR, ANSWER A BLOW, ACKNOWLEDGE FINISHED WORK.", "作業開始、槌音への応答、完成確認。")
					: meaningId == "weigh_declare"
					? cantText("测量货物并向合作社公开重量。", "MEASURE CARGO AND DECLARE ITS WEIGHT TO THE COOPERATIVE.", "荷を量り、協同組合へ重量を申告。")
					: cantText("放下工具、停止运动、让出危险区。", "RELEASE TOOLS, HALT MOTION, YIELD THE DANGER FLOOR.", "道具を放し、動きを止め、危険区画を譲る。 ");
				const std::vector<std::string> details = WrapTextToWidth(detail, rightW - 166.0f, smallScale, 3);
				for (size_t line = 0; line < details.size(); ++line) {
					PushText(rects, rightX + 118.0f, y + 57.0f + static_cast<float>(line) * 20.0f,
						details[line], smallScale, options[index].enabled ? kText : kMutedText);
				}
			}
		}
		else {
			PushItemThumbnail(rects, "ironford_forge_cant_license",
				rightX + rightW * 0.5f - 80.0f, cardY + 32.0f, 160.0f, green);
			const std::string completion = cantText(
				"登记已完成。继续探索铁炉城，许可会在背包、负重和场景牌照上持续生效。",
				"REGISTRY COMPLETE. THE LICENSE PERSISTS IN YOUR PACK, CARRY LIMIT, AND SKYFORGE PLATE.",
				"登録完了。許可は荷物、運搬上限、鍛冶場の登録板に残る。");
			const std::vector<std::string> completionLines =
				WrapTextToWidth(completion, rightW - 76.0f, smallScale, 4);
			for (size_t line = 0; line < completionLines.size(); ++line) {
				PushTextCenteredInBox(rects, rightX + 38.0f,
					cardY + 218.0f + static_cast<float>(line) * 24.0f,
					rightW - 76.0f, 24.0f, completionLines[line], smallScale, kText);
			}
		}
		const float footerY = panelY + panelH - footerH;
		PushRect(rects, margin, footerY, innerW, footerH, GameUiColor{ 0.10f, 0.095f, 0.085f, 1.0f });
		PushText(rects, margin + 24.0f, footerY + 24.0f,
			cantText("上下选择 · E / 点击提交 · ESC 关闭 · 提交内容永久保留",
				"UP/DOWN · E/CLICK TO COMMIT · ESC CLOSE · FILED ANSWERS PERSIST",
				"上下で選択・E／クリックで提出・ESCで閉じる・提出内容は保存"), smallScale, kMutedText);
		PushText(rects, margin + innerW - 430.0f, footerY + 24.0f,
			cantText("铁炉声望 ", "FORGE STANDING ", "鉄炉評価 ") + std::to_string(cant.forgeStanding) +
			cantText(" · 负重加成 +", " · CARRY BONUS +", "・運搬補正 +") +
			std::to_string(static_cast<int>(cant.carryCapacityBonusKg)) + " kg", smallScale, outcomeColor);
		if (mFeedbackTimer > 0.0f && !mFeedbackText.empty()) {
			PushRect(rects, centerX + 22.0f, contentY + 18.0f, centerW - 44.0f, 56.0f,
				GameUiColor{ 0.20f, 0.045f, 0.025f, 0.98f });
			PushTextCenteredInBox(rects, centerX + 32.0f, contentY + 18.0f, centerW - 64.0f, 56.0f,
				FitTextToWidth(mFeedbackText, centerW - 76.0f, smallScale), smallScale, red);
		}
		return data;
	}
	if (mPanel == Panel::ResonantMining) {
		const auto miningText = [&](const char* zh, const char* en, const char* ja) -> std::string {
			return mLanguage == GameUiLanguage::English ? std::string(en) :
				(mLanguage == GameUiLanguage::Japanese ? std::string(ja) : std::string(zh));
		};
		const std::wstring proof = GetEnvironmentPath(L"DX12_ISEKAI_RPG_RESONANT_MINING_PROOF");
		const bool atForge = mPanelFocus.resonantMiningNodeId == "ironford_hammer_forge" ||
			proof == L"panel_forge" || proof == L"panel_pick" || proof == L"panel_frame";
		const std::string nodeId = mPanelFocus.resonantMiningNodeId.empty()
			? (proof == L"panel_active" || proof == L"panel_collapse" ? "dense_seam" : "ringing_seam")
			: mPanelFocus.resonantMiningNodeId;
		const IsekaiSandboxResonantMiningFeedback mining =
			BuildIsekaiSandboxResonantMiningFeedback(nodeId, atForge);
		const std::vector<NoticeBoardOption> options = BuildResonantMiningOptions(mPanelFocus);
		const float uiScale = vw < 1200.0f ? 1.68f : 2.02f;
		const float smallScale = uiScale * 0.70f;
		const float margin = (std::max)(24.0f, vw * 0.026f);
		const float panelY = (std::max)(22.0f, vh * 0.025f);
		const float panelH = vh - panelY * 2.0f;
		const float headerH = (std::max)(98.0f, vh * 0.105f);
		const float footerH = (std::max)(76.0f, vh * 0.085f);
		const float contentY = panelY + headerH + 18.0f;
		const float contentH = panelH - headerH - footerH - 30.0f;
		const float gap = 16.0f;
		const float innerW = vw - margin * 2.0f;
		const float leftW = innerW * 0.29f;
		const float centerW = innerW * 0.34f;
		const float rightW = innerW - leftW - centerW - gap * 2.0f;
		const float leftX = margin;
		const float centerX = leftX + leftW + gap;
		const float rightX = centerX + centerW + gap;
		const GameUiColor cyan = { 0.25f, 0.82f, 0.88f, 1.0f };
		const GameUiColor cobalt = { 0.30f, 0.54f, 0.92f, 1.0f };
		const GameUiColor amber = { 0.96f, 0.64f, 0.22f, 1.0f };
		const GameUiColor violet = { 0.67f, 0.43f, 0.94f, 1.0f };
		const GameUiColor green = { 0.30f, 0.80f, 0.49f, 1.0f };
		const GameUiColor red = { 0.94f, 0.30f, 0.22f, 1.0f };
		const GameUiColor dim = { 0.39f, 0.43f, 0.46f, 1.0f };
		const GameUiColor strainColor = mining.instability >= 4 ? red :
			(mining.instability >= 2 ? amber : cyan);

		PushRect(rects, 0.0f, 0.0f, vw, vh, GameUiColor{ 0.012f, 0.022f, 0.030f, 0.965f });
		PushRect(rects, margin + 8.0f, panelY + 9.0f, innerW, panelH, kPanelShadow);
		PushRect(rects, margin, panelY, innerW, panelH, GameUiColor{ 0.045f, 0.061f, 0.070f, 0.995f });
		PushRectOutline(rects, margin, panelY, innerW, panelH, 3.0f, atForge ? amber : cyan);
		PushRect(rects, margin, panelY, innerW, headerH, GameUiColor{ 0.070f, 0.094f, 0.106f, 1.0f });
		PushRect(rects, margin, panelY + headerH - 5.0f, innerW, 5.0f, atForge ? amber : cyan);
		PushRpgIcon(rects, atForge ? "hammer" : "resonance", margin + 24.0f, panelY + 16.0f,
			64.0f, atForge ? amber : cyan);
		PushText(rects, margin + 108.0f, panelY + 17.0f,
			atForge ? miningText("铁炉城·回声铁分支锻造", "IRONFORD · ECHO-IRON BRANCH FORGE", "鉄炉城・響鉄分岐鍛造")
				: miningText("旧遗迹·东侧共鸣矿廊", "OLD RUINS · EAST RESONANT GALLERY", "旧遺跡・東側共鳴鉱廊"),
			uiScale * 1.20f, kText);
		PushText(rects, margin + 110.0f, panelY + 57.0f,
			FitTextToWidth(atForge
				? miningText("四块封存矿只够给一份设计签字·另一份留给下一个世界线",
					"FOUR SECURED ORE SIGN ONE DESIGN · THE OTHER WAITS FOR ANOTHER WORLDLINE",
					"回収鉱4個で設計1つに署名・もう1つは次の世界線へ")
				: miningText("矿脉共用一个塌方数值·你可以带走贪心，但不能带走墙",
					"THREE SEAMS SHARE ONE COLLAPSE CLOCK · YOU MAY LEAVE WITH GREED, NOT WITH THE WALL",
					"三鉱脈は落盤値を共有・欲は持ち帰れても壁は無理"),
				innerW - 520.0f, smallScale), smallScale, kMutedText);
		const std::string phase = mining.gear != IsekaiSandboxResonantMiningGear::None
			? miningText("装备已出炉", "GEAR FORGED", "装備完成")
			: atForge ? (mining.canForge ? miningText("可锻造", "FORGE READY", "鍛造可")
				: miningText("待收获", "AWAITING HAUL", "回収待ち"))
			: mining.collapsed ? miningText("矿廊已塌", "GALLERY COLLAPSED", "鉱廊落盤")
			: mining.closed ? miningText("已封存撤离", "HAUL SECURED", "回収完了")
			: miningText("挖掘决策中", "MINING DECISION", "採掘判断中");
		PushRect(rects, margin + innerW - 338.0f, panelY + 22.0f, 310.0f, 48.0f,
			GameUiColor{ strainColor.r * 0.14f, strainColor.g * 0.14f, strainColor.b * 0.14f, 1.0f });
		PushRectOutline(rects, margin + innerW - 338.0f, panelY + 22.0f, 310.0f, 48.0f, 2.0f, strainColor);
		PushTextCenteredInBox(rects, margin + innerW - 330.0f, panelY + 22.0f, 294.0f, 48.0f,
			FitTextToWidth(phase, 284.0f, uiScale), uiScale, strainColor);

		// Left: all three physical seams remain readable even while acting on one.
		PushRect(rects, leftX, contentY, leftW, contentH, GameUiColor{ 0.052f, 0.071f, 0.080f, 0.98f });
		PushRectOutline(rects, leftX, contentY, leftW, contentH, 2.0f, cobalt);
		PushText(rects, leftX + 20.0f, contentY + 16.0f,
			miningText("三处矿脉·一个屋顶", "THREE SEAMS · ONE ROOF", "三鉱脈・屋根1つ"), uiScale, cyan);
		PushText(rects, leftX + 20.0f, contentY + 49.0f,
			miningText("已凿 ", "CUT ", "採掘 ") + std::to_string(mining.minedCount) + "/3",
			smallScale, mining.minedCount == 3 ? green : kMutedText);
		const float seamY = contentY + 82.0f;
		const float seamGap = 13.0f;
		const float seamH = (contentH - 104.0f - seamGap * 2.0f) / 3.0f;
		static const char* kSeamZh[] = { "铃鸣脉", "密实核", "承重脉" };
		static const char* kSeamEn[] = { "RINGING VEIN", "DENSE HEART", "LOAD-BEARING SEAM" };
		static const char* kSeamJa[] = { "鳴響脈", "密度核", "荷重脈" };
		static const char* kTraitZh[] = {
			"仔细凿击会追随声音：产量 +1。",
			"大力砸击能取出厚核：产量 +1。",
			"无支撑操作额外 +1 失稳；支撑凿击 +1 产量。" };
		static const char* kTraitEn[] = {
			"Careful cuts follow the tone: +1 yield.",
			"An overstrike releases the thick heart: +1 yield.",
			"Unbraced work adds +1 strain; bracing adds +1 yield." };
		static const char* kTraitJa[] = {
			"慎重な切り出しで音を追う：産出+1。",
			"強打で密度核を外す：産出+1。",
			"無支柱は不安定+1、支柱使用は産出+1。" };
		const GameUiColor seamColors[3] = { cyan, violet, amber };
		for (int index = 0; index < 3; ++index) {
			const float y = seamY + static_cast<float>(index) * (seamH + seamGap);
			const bool current = !atForge && index == mining.currentNode;
			const bool mined = mining.nodes[static_cast<size_t>(index)].mined;
			const GameUiColor color = mined ? dim : seamColors[index];
			PushRect(rects, leftX + 16.0f, y, leftW - 32.0f, seamH,
				current ? GameUiColor{ color.r * 0.18f, color.g * 0.18f, color.b * 0.18f, 1.0f }
					: GameUiColor{ 0.041f, 0.056f, 0.064f, 1.0f });
			PushRectOutline(rects, leftX + 16.0f, y, leftW - 32.0f, seamH,
				current ? 4.0f : 1.5f, color);
			PushRpgIcon(rects, mining.nodes[static_cast<size_t>(index)].iconKind,
				leftX + 28.0f, y + 16.0f, 66.0f, color);
			PushText(rects, leftX + 108.0f, y + 15.0f,
				miningText(kSeamZh[index], kSeamEn[index], kSeamJa[index]), uiScale * 0.90f, color);
			PushText(rects, leftX + 108.0f, y + 47.0f,
				mined ? miningText("已回应·不可再凿", "ANSWERED · CANNOT RECUT", "応答済み・再採掘不可")
					: current ? miningText("当前岩面", "CURRENT ROCK FACE", "現在の岩面")
					: miningText("需在场景中走近", "WALK TO THIS FACE", "この岩面へ移動"),
				smallScale, mined ? dim : color);
			const std::string trait = miningText(kTraitZh[index], kTraitEn[index], kTraitJa[index]);
			const std::vector<std::string> lines = WrapTextToWidth(trait, leftW - 140.0f, smallScale, 3);
			for (size_t line = 0; line < lines.size(); ++line) {
				PushText(rects, leftX + 108.0f, y + 75.0f + static_cast<float>(line) * 20.0f,
					lines[line], smallScale, mined ? dim : kText);
			}
		}

		// Center: resource state and failure clock, or exact equipment previews at the forge.
		PushRect(rects, centerX, contentY, centerW, contentH, GameUiColor{ 0.056f, 0.064f, 0.071f, 0.98f });
		PushRectOutline(rects, centerX, contentY, centerW, contentH, 2.0f, atForge ? amber : violet);
		PushText(rects, centerX + 22.0f, contentY + 16.0f,
			atForge ? miningText("实物设计对比", "PHYSICAL DESIGN COMPARISON", "実物設計比較")
				: miningText("共用塌方压力", "SHARED COLLAPSE PRESSURE", "共有落盤圧"), uiScale, atForge ? amber : violet);
		if (!atForge) {
			PushRpgIcon(rects, "resonance", centerX + centerW * 0.5f - 76.0f,
				contentY + 72.0f, 152.0f, strainColor);
			PushBar(rects, centerX + 30.0f, contentY + 246.0f, centerW - 60.0f, 34.0f,
				static_cast<float>(mining.instability), static_cast<float>(mining.collapseThreshold), strainColor,
				miningText("失稳 ", "INSTABILITY ", "不安定 ") + std::to_string(mining.instability) + "/5", smallScale);
			const std::string warning = mining.instability >= 4
				? miningText("再增加 1 点就会塌方：受伤、耗竭，并且只抢回一半松散矿。",
					"ONE MORE STRAIN COLLAPSES THE GALLERY: DAMAGE, EXHAUSTION, AND ONLY HALF THE LOOSE ORE.",
					"あと1で落盤：負傷・消耗・未回収鉱は半分だけ。")
				: miningText("失稳由三处矿脉共用。封存撤离可以带走全部松散矿，但本存档矿廊会永久关闭。",
					"ALL THREE SEAMS SHARE STRAIN. SECURING SAVES EVERY LOOSE ORE BUT CLOSES THIS SAVE'S GALLERY.",
					"三鉱脈は不安定値を共有。回収すれば全鉱を保存するが、このセーブの鉱廊は閉鎖。");
			const std::vector<std::string> warningLines = WrapTextToWidth(warning, centerW - 64.0f, smallScale, 4);
			for (size_t line = 0; line < warningLines.size(); ++line) {
				PushTextCenteredInBox(rects, centerX + 32.0f, contentY + 302.0f + static_cast<float>(line) * 22.0f,
					centerW - 64.0f, 22.0f, warningLines[line], smallScale,
					mining.instability >= 4 ? red : kText);
			}
			const float resourceY = contentY + contentH - 170.0f;
			const float resourceW = (centerW - 76.0f) / 3.0f;
			const char* icons[3] = { "ore", "pack", "support" };
			const int values[3] = { mining.looseOre, mining.bankedOre, mining.monsterMaterials };
			for (int index = 0; index < 3; ++index) {
				const float x = centerX + 22.0f + static_cast<float>(index) * (resourceW + 16.0f);
				const GameUiColor color = index == 0 ? cyan : index == 1 ? green : amber;
				PushRpgIcon(rects, icons[index], x + resourceW * 0.5f - 28.0f, resourceY, 56.0f, color);
				PushTextCenteredInBox(rects, x, resourceY + 62.0f, resourceW, 30.0f,
					std::to_string(values[index]), uiScale, color);
				PushTextCenteredInBox(rects, x, resourceY + 94.0f, resourceW, 40.0f,
					index == 0 ? miningText("松散矿", "LOOSE", "未回収") : index == 1
						? miningText("封存矿", "SECURED", "回収済")
						: miningText("怪物材料", "BRACE MAT.", "支柱材"), smallScale, kMutedText);
			}
		}
		else {
			const float previewY = contentY + 74.0f;
			const float previewW = (centerW - 72.0f) * 0.5f;
			PushItemThumbnail(rects, "old_ruins_echoiron_trail_pick", centerX + 24.0f,
				previewY, previewW, cyan);
			PushItemThumbnail(rects, "old_ruins_echoiron_load_frame", centerX + 48.0f + previewW,
				previewY, previewW, amber);
			PushTextCenteredInBox(rects, centerX + 20.0f, previewY + previewW + 12.0f, previewW + 8.0f, 34.0f,
				miningText("开路镐", "TRAIL PICK", "開路ツルハシ"), uiScale, cyan);
			PushTextCenteredInBox(rects, centerX + 44.0f + previewW, previewY + previewW + 12.0f,
				previewW + 8.0f, 34.0f, miningText("负重架", "LOAD FRAME", "運搬背架"), uiScale, amber);
			const std::string pickEffect = miningText("主手·近战伤害 ×1.12·实战生效",
				"MAIN HAND · MELEE ×1.12 · FIELD BONUS",
				"主手・近接×1.12・実戦補正");
			const std::string frameEffect = miningText("躯干·真实负重 +8 千克·多带战利品",
				"BODY · CARRY +8 KG · MORE FIELD LOOT",
				"胴・運搬+8KG・戦利品追加");
			const std::vector<std::string> pickLines = WrapTextToWidth(pickEffect, previewW - 18.0f, smallScale, 4);
			const std::vector<std::string> frameLines = WrapTextToWidth(frameEffect, previewW - 18.0f, smallScale, 4);
			for (size_t line = 0; line < pickLines.size(); ++line)
				PushTextCenteredInBox(rects, centerX + 28.0f, previewY + previewW + 54.0f + static_cast<float>(line) * 21.0f,
					previewW - 8.0f, 21.0f, pickLines[line], smallScale, kText);
			for (size_t line = 0; line < frameLines.size(); ++line)
				PushTextCenteredInBox(rects, centerX + 52.0f + previewW, previewY + previewW + 54.0f + static_cast<float>(line) * 21.0f,
					previewW - 8.0f, 21.0f, frameLines[line], smallScale, kText);
			PushBar(rects, centerX + 30.0f, contentY + contentH - 84.0f, centerW - 60.0f, 32.0f,
				static_cast<float>(mining.bankedOre), 4.0f, mining.canForge ? green : amber,
				miningText("封存共鸣矿 ", "SECURED RESONANT ORE ", "回収共鳴鉱 ") +
				std::to_string(mining.bankedOre) + "/4", smallScale);
			PushTextCenteredInBox(rects, centerX + 28.0f, contentY + contentH - 46.0f, centerW - 56.0f, 26.0f,
				miningText("锻造后自动装备·选择对本存档永久保留",
					"AUTO-EQUIPS AFTER FORGING · THE BRANCH PERSISTS FOR THIS SAVE",
					"鍛造後に自動装備・分岐はこのセーブに保存"), smallScale, kMutedText);
		}

		// Right: every card states cost, yield, and shared-risk change before confirmation.
		PushRect(rects, rightX, contentY, rightW, contentH, GameUiColor{ 0.054f, 0.068f, 0.074f, 0.98f });
		PushRectOutline(rects, rightX, contentY, rightW, contentH, 2.0f, atForge ? amber : cyan);
		PushText(rects, rightX + 20.0f, contentY + 16.0f,
			atForge ? miningText("签署一项设计", "SIGN ONE DESIGN", "設計1つに署名")
				: miningText("选择这一锤", "CHOOSE THIS BLOW", "この一打を選ぶ"), uiScale, atForge ? amber : cyan);
		PushText(rects, rightX + 20.0f, contentY + 49.0f,
			atForge ? miningText("锻造成本 4 封存矿", "FORGE COST 4 SECURED ORE", "鍛造費用 回収鉱4")
				: miningText("产量、失稳和消耗在确认前公开", "YIELD, STRAIN, AND COST ARE SHOWN BEFORE COMMIT", "産出・不安定・費用を事前表示"), smallScale, kMutedText);
		const float cardY = contentY + 82.0f;
		const float cardGap = 12.0f;
		const float cardH = options.empty() ? 0.0f :
			(std::min)(164.0f, (contentH - 104.0f - cardGap *
				static_cast<float>((std::max)(0, static_cast<int>(options.size()) - 1))) /
				static_cast<float>(options.size()));
		const GameUiColor optionColors[4] = { cyan, red, amber, green };
		for (int index = 0; index < static_cast<int>(options.size()); ++index) {
			const float y = cardY + static_cast<float>(index) * (cardH + cardGap);
			const bool selected = index == ClampSelection(options.size());
			const GameUiColor color = atForge ? (index == 0 ? cyan : amber) : optionColors[index % 4];
			PushRect(rects, rightX + 16.0f, y, rightW - 32.0f, cardH,
				selected ? kOptionSelected : kOption);
			PushRectOutline(rects, rightX + 16.0f, y, rightW - 32.0f, cardH,
				selected ? 4.0f : 1.5f, options[index].enabled ? color : dim);
			const char* icon = atForge ? (index == 0 ? "chisel" : "pack") :
				(index < 3 ? mining.options[static_cast<size_t>(index)].iconKind.c_str() : "pack");
			PushRpgIcon(rects, icon, rightX + 30.0f, y + 16.0f, 66.0f,
				options[index].enabled ? color : dim);
			PushText(rects, rightX + 110.0f, y + 15.0f,
				FitTextToWidth(options[index].text, rightW - 158.0f, uiScale * 0.91f),
				uiScale * 0.91f, options[index].enabled ? color : dim);
			std::string detail;
			if (atForge) detail = index == 0
				? miningText("主手·近战伤害 ×1.12·消耗 4 矿", "MAIN HAND · MELEE ×1.12 · COST 4 ORE", "主手・近接×1.12・鉱4消費")
				: miningText("躯干·负重 +8 千克·消耗 4 矿", "BODY · CARRY +8 KG · COST 4 ORE", "胴・運搬+8KG・鉱4消費");
			else {
				const IsekaiSandboxResonantMiningOptionFeedback& choice = mining.options[static_cast<size_t>(index)];
				detail = options[index].action == GameUiActionKind::ResonantMiningWithdraw
					? miningText("封存全部松散矿·本存档矿廊关闭", "SECURE ALL LOOSE ORE · CLOSE THIS SAVE'S GALLERY", "未回収鉱を全回収・鉱廊閉鎖")
					: miningText("产出 +", "YIELD +", "産出+") + std::to_string(choice.oreDelta) +
						miningText("·失稳 +", " · STRAIN +", "・不安定+") + std::to_string(choice.instabilityDelta) +
						(choice.materialCost > 0 ? miningText("·材料 -1", " · MATERIAL -1", "・素材-1") : std::string{});
			}
			const std::vector<std::string> detailLines =
				WrapTextToWidth(detail, rightW - 142.0f, smallScale, 2);
			for (size_t line = 0; line < detailLines.size(); ++line) {
				PushText(rects, rightX + 110.0f, y + 47.0f + static_cast<float>(line) * 20.0f,
					detailLines[line], smallScale, options[index].enabled ? kText : kMutedText);
			}
			std::string description = atForge
				? (index == 0 ? miningText("把更大的战斗收益带进下一段旅程。", "TAKE DIRECT COMBAT POWER INTO THE NEXT JOURNEY.", "次の旅に直接戦闘力を持ち込む。")
					: miningText("让背包容纳更多战利品和制作材料。", "CARRY MORE LOOT AND CRAFTING MATERIALS.", "戦利品と製作素材をより多く運ぶ。"))
				: miningText(index == 0 ? "跟随裂纹，不追赶落石。" : index == 1 ? "把富矿拿在现在，风险留给屋顶。" : index == 2 ? "用怪物材料做柔性楔子。" : "在贪心到 5 之前体面地离开。",
					index == 0 ? "FOLLOW THE CRACK; DO NOT CHASE FALLING STONE." : index == 1 ? "TAKE RICH ORE NOW; LEAVE THE RISK TO THE ROOF." : index == 2 ? "TURN MONSTER MATERIAL INTO A FLEXIBLE WEDGE." : "LEAVE WITH DIGNITY BEFORE GREED REACHES FIVE.",
					index == 0 ? "裂け目を追い、落石を追わない。" : index == 1 ? "富鉱は今、危険は天井へ。" : index == 2 ? "怪物素材を柔軟楔にする。" : "欲が5に達する前に退出。");
			const std::vector<std::string> lines = WrapTextToWidth(description, rightW - 142.0f, smallScale, 2);
			for (size_t line = 0; line < lines.size(); ++line)
				PushText(rects, rightX + 110.0f, y + 91.0f + static_cast<float>(line) * 20.0f,
					lines[line], smallScale, options[index].enabled ? kMutedText : dim);
		}
		if (options.empty()) {
			const std::string complete = mining.gear == IsekaiSandboxResonantMiningGear::EchoironTrailPick
				? miningText("开路镐已出炉并装备。它不是库存数字：近战伤害现在为 ×1.12。",
					"THE TRAIL PICK IS FORGED AND EQUIPPED. IT IS NOT A LEDGER NUMBER: MELEE DAMAGE IS NOW ×1.12.",
					"開路ツルハシを鍛造・装備済み。数字だけではなく近接ダメージ×1.12。")
				: miningText("负重架已出炉并装备。真实背包上限现在 +8 千克。",
					"THE LOAD FRAME IS FORGED AND EQUIPPED. REAL INVENTORY CAPACITY IS NOW +8 KG.",
					"運搬背架を鍛造・装備済み。実荷重上限が+8KG。");
			const std::string itemId = mining.gear == IsekaiSandboxResonantMiningGear::EchoironTrailPick
				? "old_ruins_echoiron_trail_pick" : "old_ruins_echoiron_load_frame";
			PushItemThumbnail(rects, itemId, rightX + rightW * 0.5f - 92.0f, cardY + 22.0f, 184.0f,
				mining.gear == IsekaiSandboxResonantMiningGear::EchoironTrailPick ? cyan : amber);
			const std::vector<std::string> lines = WrapTextToWidth(complete, rightW - 72.0f, smallScale, 5);
			for (size_t line = 0; line < lines.size(); ++line)
				PushTextCenteredInBox(rects, rightX + 36.0f, cardY + 226.0f + static_cast<float>(line) * 23.0f,
					rightW - 72.0f, 23.0f, lines[line], smallScale, kText);
		}

		const float footerY = panelY + panelH - footerH;
		PushRect(rects, margin, footerY, innerW, footerH, GameUiColor{ 0.066f, 0.086f, 0.094f, 1.0f });
		PushText(rects, margin + 24.0f, footerY + 24.0f,
			miningText("上下选择·E / 点击确认·ESC 关闭·每一锤都立即存档",
				"UP/DOWN · E/CLICK COMMIT · ESC CLOSE · EVERY BLOW PERSISTS",
				"上下選択・E／クリックで確定・ESCで閉じる・各打保存"), smallScale, kMutedText);
		PushText(rects, margin + innerW - 470.0f, footerY + 24.0f,
			miningText("松散 ", "LOOSE ", "未回収 ") + std::to_string(mining.looseOre) +
			miningText("·封存 ", " · SECURED ", "・回収 ") + std::to_string(mining.bankedOre) +
			miningText("·失稳 ", " · STRAIN ", "・不安定 ") + std::to_string(mining.instability) + "/5",
			smallScale, strainColor);
		if (mFeedbackTimer > 0.0f && !mFeedbackText.empty()) {
			PushRect(rects, centerX + 22.0f, contentY + 18.0f, centerW - 44.0f, 56.0f,
				GameUiColor{ 0.18f, 0.042f, 0.030f, 0.98f });
			PushTextCenteredInBox(rects, centerX + 32.0f, contentY + 18.0f, centerW - 64.0f, 56.0f,
				FitTextToWidth(LocalizeGameUiRuntimeText(mFeedbackText, mLanguage), centerW - 76.0f, smallScale),
				smallScale, red);
		}
		return data;
	}
	if (mPanel == Panel::MoonhornAccord) {
		const auto accordText = [&](const char* zh, const char* en, const char* ja) -> std::string {
			return mLanguage == GameUiLanguage::English ? std::string(en) :
				(mLanguage == GameUiLanguage::Japanese ? std::string(ja) : std::string(zh));
		};
		GameUiFocusContext accordFocus = mPanelFocus;
		const std::wstring proof = GetEnvironmentPath(L"DX12_ISEKAI_RPG_MOONHORN_ACCORD_PROOF");
		if (accordFocus.moonhornAccordStationId.empty()) {
			accordFocus.moonhornAccordStationId = proof == L"panel_active" ? "wind_chime" : "moonhorn_shelter";
		}
		const IsekaiSandboxMoonhornAccordFeedback accord =
			BuildIsekaiSandboxMoonhornAccordFeedback(accordFocus.moonhornAccordStationId);
		const std::vector<NoticeBoardOption> options = BuildMoonhornAccordOptions(accordFocus);
		const float uiScale = vw < 1200.0f ? 1.68f : 2.02f;
		const float smallScale = uiScale * 0.70f;
		const float margin = (std::max)(24.0f, vw * 0.026f);
		const float panelY = (std::max)(22.0f, vh * 0.025f);
		const float panelH = vh - panelY * 2.0f;
		const float headerH = (std::max)(98.0f, vh * 0.105f);
		const float footerH = (std::max)(76.0f, vh * 0.085f);
		const float contentY = panelY + headerH + 18.0f;
		const float contentH = panelH - headerH - footerH - 30.0f;
		const float gap = 16.0f;
		const float innerW = vw - margin * 2.0f;
		const float leftW = innerW * 0.29f;
		const float centerW = innerW * 0.34f;
		const float rightW = innerW - leftW - centerW - gap * 2.0f;
		const float leftX = margin;
		const float centerX = leftX + leftW + gap;
		const float rightX = centerX + centerW + gap;
		const GameUiColor cyan = { 0.28f, 0.84f, 0.86f, 1.0f };
		const GameUiColor green = { 0.32f, 0.84f, 0.52f, 1.0f };
		const GameUiColor amber = { 0.96f, 0.64f, 0.22f, 1.0f };
		const GameUiColor red = { 0.94f, 0.30f, 0.24f, 1.0f };
		const GameUiColor violet = { 0.70f, 0.46f, 0.94f, 1.0f };
		const GameUiColor dim = { 0.39f, 0.43f, 0.46f, 1.0f };
		const GameUiColor stressColor = accord.stress >= 4 ? red : accord.stress >= 2 ? amber : cyan;
		const GameUiColor roleColor = accord.role == IsekaiSandboxMoonhornRole::TrailScout ? green :
			accord.role == IsekaiSandboxMoonhornRole::PackRunner ? amber :
			accord.role == IsekaiSandboxMoonhornRole::Warden ? red : cyan;

		PushRect(rects, 0.0f, 0.0f, vw, vh, GameUiColor{ 0.010f, 0.026f, 0.025f, 0.968f });
		PushRect(rects, margin + 8.0f, panelY + 9.0f, innerW, panelH, kPanelShadow);
		PushRect(rects, margin, panelY, innerW, panelH, GameUiColor{ 0.042f, 0.068f, 0.064f, 0.995f });
		PushRectOutline(rects, margin, panelY, innerW, panelH, 3.0f, roleColor);
		PushRect(rects, margin, panelY, innerW, headerH, GameUiColor{ 0.064f, 0.104f, 0.094f, 1.0f });
		PushRect(rects, margin, panelY + headerH - 5.0f, innerW, 5.0f, roleColor);
		PushRpgIcon(rects, "companion", margin + 24.0f, panelY + 16.0f, 64.0f, roleColor);
		PushText(rects, margin + 108.0f, panelY + 17.0f,
			accordText("野林·月角兽共鸣试炼", "WILD FOREST · MOONHORN ACCORD", "野森・月角獣共鳴試練"),
			uiScale * 1.20f, kText);
		PushText(rects, margin + 110.0f, panelY + 57.0f,
			FitTextToWidth(accordText("不是送一次礼物就多一个宠物栏·读懂它，再决定你们会成为什么",
				"NOT ONE GIFT AND A PET SLOT · READ IT, THEN DECIDE WHAT YOU BECOME TOGETHER",
				"贈り物1個でペット枠ではない・読み取り、共に何になるか決める"),
				innerW - 560.0f, smallScale), smallScale, kMutedText);
		const std::string phase = accord.completed
			? accordText("共鸣已定职", "ROLE BONDED", "役割共鳴完了")
			: accord.readyToBond ? accordText("返回定职", "RETURN & CHOOSE", "帰還して役割選択")
			: accord.active ? accordText("现场试炼中", "FIELD TRIAL ACTIVE", "野外試練中")
			: accord.failureCount > 0 ? accordText("已逃回避难窝", "RETURNED TO REFUGE", "避難所へ帰還")
			: accordText("等待准备", "AWAITING PREPARATION", "準備待ち");
		PushRect(rects, margin + innerW - 338.0f, panelY + 22.0f, 310.0f, 48.0f,
			GameUiColor{ roleColor.r * 0.14f, roleColor.g * 0.14f, roleColor.b * 0.14f, 1.0f });
		PushRectOutline(rects, margin + innerW - 338.0f, panelY + 22.0f, 310.0f, 48.0f, 2.0f, roleColor);
		PushTextCenteredInBox(rects, margin + innerW - 330.0f, panelY + 22.0f, 294.0f, 48.0f,
			FitTextToWidth(phase, 284.0f, uiScale), uiScale, roleColor);

		// Left: spatial route, not a checklist that can be completed from the shelter.
		PushRect(rects, leftX, contentY, leftW, contentH, GameUiColor{ 0.048f, 0.076f, 0.070f, 0.98f });
		PushRectOutline(rects, leftX, contentY, leftW, contentH, 2.0f, green);
		PushText(rects, leftX + 20.0f, contentY + 16.0f,
			FitTextToWidth(accordText("东南林缘·三段同行", "3-STATION FIELD TRIAL", "南東林縁・三つの反応"),
				leftW - 40.0f, uiScale), uiScale, green);
		PushText(rects, leftX + 20.0f, contentY + 49.0f,
			accordText("已完成 ", "COMPLETED ", "完了 ") + std::to_string(accord.completedStations) + "/3",
			smallScale, accord.completedStations == 3 ? green : kMutedText);
		const float stationY = contentY + 82.0f;
		const float stationGap = 13.0f;
		const float stationH = (contentH - 104.0f - stationGap * 2.0f) / 3.0f;
		static const char* kStationZh[] = { "芦管风铃", "倒木跨越", "匪徒气味桩" };
		static const char* kStationEn[] = { "REED-WIND CHIME", "FALLEN-LOG CROSSING", "RAIDER-SCENT POST" };
		static const char* kStationJa[] = { "葦風鈴", "倒木渡り", "盗賊臭の杭" };
		static const char* kCueZh[] = {
			"风到之前芦管先响：耳朵压低，前蹄试探地面。",
			"窄木挡路：它在等你的重量和第二个落点。",
			"旧布有烟和铁味：看不见匪徒反而更不安心。" };
		static const char* kCueEn[] = {
			"Reeds click before the gust; ears flatten and one hoof tests soil.",
			"Narrow trunk: it waits for your weight and a safe landing.",
			"Smoke and iron on old cloth; an unseen raider feels worse." };
		static const char* kCueJa[] = {
			"風より先に葦が鳴る。耳を伏せ、前蹄で地面を探る。",
			"細い倒木が道を塞ぐ。あなたの重みと着地点を待つ。",
			"古布に煙と鉄の臭い。盗賊が見えない方が不安だ。" };
		const GameUiColor stationColors[3] = { cyan, amber, red };
		for (int index = 0; index < 3; ++index) {
			const float y = stationY + static_cast<float>(index) * (stationH + stationGap);
			const auto& station = accord.stations[static_cast<size_t>(index)];
			const bool current = accord.active && station.current && !accord.readyToBond;
			const GameUiColor color = station.completed ? green : current ? stationColors[index] : dim;
			PushRect(rects, leftX + 16.0f, y, leftW - 32.0f, stationH,
				current ? GameUiColor{ color.r * 0.18f, color.g * 0.18f, color.b * 0.18f, 1.0f }
					: GameUiColor{ 0.035f, 0.058f, 0.054f, 1.0f });
			PushRectOutline(rects, leftX + 16.0f, y, leftW - 32.0f, stationH,
				current ? 4.0f : 1.5f, color);
			PushRpgIcon(rects, station.iconKind, leftX + 28.0f, y + 16.0f, 66.0f, color);
			const char* stationName = mLanguage == GameUiLanguage::English ? kStationEn[index]
				: mLanguage == GameUiLanguage::Japanese ? kStationJa[index] : kStationZh[index];
			const char* cue = mLanguage == GameUiLanguage::English ? kCueEn[index]
				: mLanguage == GameUiLanguage::Japanese ? kCueJa[index] : kCueZh[index];
			PushText(rects, leftX + 108.0f, y + 15.0f,
				FitTextToWidth(stationName, leftW - 142.0f, uiScale * 0.88f), uiScale * 0.88f, color);
			PushText(rects, leftX + 108.0f, y + 46.0f,
				station.completed ? accordText("已共同处理", "ANSWERED TOGETHER", "共同対処済み") :
				current ? accordText("当前目的地", "CURRENT DESTINATION", "現在の目的地") :
				accordText("稍后再来", "LATER IN THE ROUTE", "後の経路"), smallScale, color);
			const std::vector<std::string> cueLines = WrapTextToWidth(cue, leftW - 142.0f, smallScale, 3);
			for (size_t line = 0; line < cueLines.size(); ++line)
				PushText(rects, leftX + 108.0f, y + 73.0f + static_cast<float>(line) * 20.0f,
					cueLines[line], smallScale, station.completed ? kMutedText : kText);
		}

		// Center: a meaningful creature portrait plus authoritative relationship meters.
		PushRect(rects, centerX, contentY, centerW, contentH, GameUiColor{ 0.052f, 0.070f, 0.068f, 0.98f });
		PushRectOutline(rects, centerX, contentY, centerW, contentH, 2.0f, cyan);
		PushText(rects, centerX + 22.0f, contentY + 16.0f,
			FitTextToWidth(accordText("幼年月角兽·行为读数", "JUVENILE MOONHORN · BEHAVIOR", "幼年月角獣・行動読取"),
				centerW - 44.0f, uiScale), uiScale, cyan);
		PushRect(rects, centerX + centerW * 0.5f - 104.0f, contentY + 68.0f, 208.0f, 178.0f,
			GameUiColor{ roleColor.r * 0.10f, roleColor.g * 0.10f, roleColor.b * 0.10f, 1.0f });
		PushRectOutline(rects, centerX + centerW * 0.5f - 104.0f, contentY + 68.0f, 208.0f, 178.0f, 2.0f, roleColor);
		PushRpgIcon(rects, "companion", centerX + centerW * 0.5f - 70.0f, contentY + 88.0f, 140.0f, roleColor);
		PushRpgIcon(rects, "resonance", centerX + centerW * 0.5f - 24.0f, contentY + 186.0f, 48.0f, cyan);
		PushBar(rects, centerX + 30.0f, contentY + 266.0f, centerW - 60.0f, 30.0f,
			static_cast<float>(accord.harmony), 8.0f, green,
			accordText("和谐 ", "HARMONY ", "調和 ") + std::to_string(accord.harmony), smallScale);
		PushBar(rects, centerX + 30.0f, contentY + 306.0f, centerW - 60.0f, 30.0f,
			static_cast<float>(accord.stress), 5.0f, stressColor,
			accordText("应激 ", "STRESS ", "緊張 ") + std::to_string(accord.stress) + "/5", smallScale);
		const std::string warning = accord.completed ? std::string{} : accord.stress >= 4
			? accordText("再加 1 点应激就会逃回避难窝·准备不返还",
				"ONE MORE STRESS: REFUGE · NO PREP REFUND",
				"緊張あと1：避難所へ・準備は返らない")
			: accordText("三种现场回应决定可选岗位",
				"FIELD RESPONSES UNLOCK ROLES",
				"三つの現場反応が役割を開放");
		if (!warning.empty()) {
			PushTextCenteredInBox(rects, centerX + 31.0f, contentY + 338.0f,
				centerW - 62.0f, 20.0f,
				FitTextToWidth(warning, centerW - 72.0f, smallScale * 0.82f),
				smallScale * 0.82f, accord.stress >= 4 ? red : kText);
		}
		const float affinityY = contentY + contentH - 190.0f;
		const float affinityW = (centerW - 76.0f) / 3.0f;
		const int affinities[3] = { accord.scoutAffinity, accord.packAffinity, accord.wardenAffinity };
		const char* affinityIcons[3] = { "compass", "pack", "shield" };
		const GameUiColor affinityColors[3] = { green, amber, red };
		for (int index = 0; index < 3; ++index) {
			const float x = centerX + 22.0f + static_cast<float>(index) * (affinityW + 16.0f);
			PushRpgIcon(rects, affinityIcons[index], x + affinityW * 0.5f - 28.0f, affinityY, 56.0f, affinityColors[index]);
			PushTextCenteredInBox(rects, x, affinityY + 60.0f, affinityW, 30.0f,
				std::to_string(affinities[index]), uiScale, affinityColors[index]);
			PushTextCenteredInBox(rects, x, affinityY + 92.0f, affinityW, 40.0f,
				index == 0 ? accordText("侦迹", "SCOUT", "斥候") : index == 1
					? accordText("驮运", "PACK", "運搬") : accordText("守卫", "WARDEN", "守護"),
				smallScale, kMutedText);
		}
		PushTextCenteredInBox(rects, centerX + 24.0f, contentY + contentH - 42.0f, centerW - 48.0f, 26.0f,
			accordText("准备：野草药 ", "PREP: HERB ", "準備：野草 ") +
			std::to_string(accord.playerHerbs) + " / " + std::to_string(accord.herbCost) +
			accordText(" · 魔物素材 ", " · MONSTER MAT. ", "・魔物素材 ") +
			std::to_string(accord.playerMonsterMaterials) + " / " + std::to_string(accord.monsterMaterialCost),
			smallScale, accord.playerHerbs >= accord.herbCost &&
				accord.playerMonsterMaterials >= accord.monsterMaterialCost ? green : red);

		// Right: every choice states immediate meters and lasting meaning before commit.
		PushRect(rects, rightX, contentY, rightW, contentH, GameUiColor{ 0.052f, 0.070f, 0.067f, 0.98f });
		PushRectOutline(rects, rightX, contentY, rightW, contentH, 2.0f, roleColor);
		PushText(rects, rightX + 20.0f, contentY + 16.0f,
			FitTextToWidth(accord.readyToBond ? accordText("建立一个长期岗位", "BOND ONE LASTING ROLE", "永続役割を一つ結ぶ") :
			accord.active ? accordText("你们怎样回应", "HOW YOU BOTH RESPOND", "二者でどう応じるか") :
			accord.completed ? accordText("共鸣结果", "ACCORD RESULT", "共鳴結果") :
			accordText("投入真实准备", "COMMIT REAL PREPARATION", "実物準備を投入"), rightW - 40.0f, uiScale), uiScale, roleColor);
		PushText(rects, rightX + 20.0f, contentY + 49.0f,
			accord.readyToBond ? accordText("三个岗位互斥·本存档不能随意洗点", "ROLES ARE EXCLUSIVE · NO FREE RESPEC", "役割は排他・自由振り直し不可") :
			accord.active ? accordText("确认前公开和谐、应激与倾向变化", "METER CHANGES ARE SHOWN BEFORE COMMIT", "確定前に変化を表示") :
			accord.completed ? accordText("永久效果已经进入采集、负重或战斗规则", "THE PERMANENT EFFECT NOW FEEDS REAL GAMEPLAY", "永続効果は採集・運搬・戦闘へ反映済み") :
			accordText("准备一经投入，失败或撤回不退款", "FAILURE OR WITHDRAWAL DOES NOT REFUND PREP", "失敗・撤回でも準備は返らない"),
			smallScale, kMutedText);
		const float cardY = contentY + 82.0f;
		const float cardGap = 12.0f;
		const float cardH = options.empty() ? 0.0f :
			(std::min)(164.0f, (contentH - 104.0f - cardGap *
				static_cast<float>((std::max)(0, static_cast<int>(options.size()) - 1))) /
				static_cast<float>(options.size()));
		for (int index = 0; index < static_cast<int>(options.size()); ++index) {
			const float y = cardY + static_cast<float>(index) * (cardH + cardGap);
			const bool selected = index == ClampSelection(options.size());
			const bool withdrawal = options[index].action == GameUiActionKind::MoonhornAccordWithdraw;
			const bool roleOption = options[index].action == GameUiActionKind::MoonhornAccordBond;
			const GameUiColor color = withdrawal ? dim : index == 0 ? green : index == 1 ? amber : red;
			PushRect(rects, rightX + 16.0f, y, rightW - 32.0f, cardH, selected ? kOptionSelected : kOption);
			PushRectOutline(rects, rightX + 16.0f, y, rightW - 32.0f, cardH,
				selected ? 4.0f : 1.5f, options[index].enabled ? color : dim);
			const char* icon = withdrawal ? "retreat" : roleOption
				? accord.roles[static_cast<size_t>((std::min)(index, 2))].iconKind.c_str()
				: accord.active && index < 3 ? accord.choices[static_cast<size_t>(index)].iconKind.c_str()
				: "heart";
			PushRpgIcon(rects, icon, rightX + 30.0f, y + 16.0f, 66.0f,
				options[index].enabled ? color : dim);
			PushText(rects, rightX + 110.0f, y + 15.0f,
				FitTextToWidth(options[index].text, rightW - 158.0f, uiScale * 0.88f),
				uiScale * 0.88f, options[index].enabled ? color : dim);
			std::string detail;
			std::string description;
			if (withdrawal) {
				detail = accordText("安全结束·准备不返还", "SAFE END · NO PREP REFUND", "安全終了・準備返却なし");
				description = accordText("不强迫定职；可重新准备再试。", "FORCE NO ROLE; PREPARE AGAIN LATER.", "役割を強制せず、再準備して挑戦可能。");
			}
			else if (roleOption) {
				const auto& role = accord.roles[static_cast<size_t>((std::min)(index, 2))];
				detail = index == 0 ? accordText("野林采草药 +1", "WILD FOREST HERB +1", "野森採草 +1") : index == 1
					? accordText("真实负重 +6 千克", "REAL CARRY +6 KG", "実運搬 +6KG")
					: accordText("危险区主动迎敌", "ACTIVE FIELD DEFENSE", "危険地帯で自律迎撃");
				description = accordText("当前倾向 ", "CURRENT AFFINITY ", "現在適性 ") + std::to_string(role.affinity) +
					accordText(" · 至少 2", " · NEED 2", "・必要2");
			}
			else if (accord.active && index < 3) {
				const auto& choice = accord.choices[static_cast<size_t>(index)];
				detail = accordText("和谐 ", "HARMONY ", "調和 ") +
					(choice.harmonyDelta >= 0 ? "+" : "") + std::to_string(choice.harmonyDelta) +
					accordText(" · 应激 ", " · STRESS ", "・緊張 ") +
					(choice.stressDelta >= 0 ? "+" : "") + std::to_string(choice.stressDelta);
				description = index == 0 ? accordText("稳定关系·倾向驮运", "STABILIZE · PACK LEAN", "安定・運搬寄り") : index == 1
					? accordText("保留压力·倾向侦迹", "KEEP PRESSURE · SCOUT LEAN", "圧を残す・斥候寄り")
					: accordText("共同突破·倾向守卫", "COMMIT TOGETHER · WARDEN LEAN", "共に突破・守護寄り");
			}
			else {
				detail = accordText("野草药 -1", "WILD HERB -1", "野草 -1") +
					(accord.monsterMaterialCost > 0 ? accordText(" · 魔物素材 -1", " · MONSTER MAT. -1", "・魔物素材 -1") :
						accordText(" · 熟悉关系免素材", " · FAMILIAR BOND WAIVES MAT.", "・既知関係で素材免除"));
				description = accordText("开始后必须亲自同行到三个实体站点。", "THEN WALK TO THREE PHYSICAL STATIONS TOGETHER.", "開始後、三つの実体地点へ共に歩く。");
			}
			const std::vector<std::string> detailLines = WrapTextToWidth(detail, rightW - 142.0f, smallScale, 2);
			for (size_t line = 0; line < detailLines.size(); ++line)
				PushText(rects, rightX + 110.0f, y + 47.0f + static_cast<float>(line) * 20.0f,
					detailLines[line], smallScale, options[index].enabled ? kText : kMutedText);
			const float descriptionScale = smallScale * 0.82f;
			const std::vector<std::string> descLines = WrapTextToWidth(description, rightW - 142.0f, descriptionScale, 2);
			for (size_t line = 0; line < descLines.size(); ++line)
				PushText(rects, rightX + 110.0f, y + 75.0f + static_cast<float>(line) * 18.0f,
					descLines[line], descriptionScale, options[index].enabled ? kMutedText : dim);
		}
		if (options.empty()) {
			const std::string complete = accord.role == IsekaiSandboxMoonhornRole::TrailScout
				? accordText("侦迹共鸣：它用耳、蹄和鼻子替你读草径。野林每次真实采集额外获得 1 份草药。",
					"TRAIL SCOUT: IT READS HERB TRAILS WITH EAR, HOOF, AND NOSE. EACH REAL WILD FOREST GATHER YIELDS +1 HERB.",
					"斥候共鳴：耳・蹄・鼻で薬草路を読む。野森の実採集ごとに薬草+1。")
				: accord.role == IsekaiSandboxMoonhornRole::PackRunner
				? accordText("驮运共鸣：合身的双轨挽具把关系变成真实负重。背包上限永久增加 6 千克。",
					"PACK RUNNER: A FITTED TWIN-RAIL HARNESS TURNS TRUST INTO REAL CARRY CAPACITY +6 KG.",
					"運搬共鳴：適合した二本枠が信頼を実運搬力へ変える。上限+6KG。")
				: accordText("守卫共鸣：额甲和肩卫不是装饰。它会跟进危险地区，寻找附近敌人并主动角击。",
					"TRAIL WARDEN: BROW AND SHOULDER GUARDS ARE NOT DECORATION. IT FOLLOWS INTO DANGER AND ACTIVELY HORN-RUSHES HOSTILES.",
					"守護共鳴：額甲と肩当ては飾りではない。危険地帯へ同行し敵を自律角撃する。");
			PushRpgIcon(rects, accord.role == IsekaiSandboxMoonhornRole::TrailScout ? "compass" :
				accord.role == IsekaiSandboxMoonhornRole::PackRunner ? "pack" : "shield",
				rightX + rightW * 0.5f - 82.0f, cardY + 24.0f, 164.0f, roleColor);
			const std::vector<std::string> lines = WrapTextToWidth(complete, rightW - 72.0f, smallScale, 6);
			for (size_t line = 0; line < lines.size(); ++line)
				PushTextCenteredInBox(rects, rightX + 36.0f, cardY + 218.0f + static_cast<float>(line) * 23.0f,
					rightW - 72.0f, 23.0f, lines[line], smallScale, kText);
		}
		const float footerY = panelY + panelH - footerH;
		PushRect(rects, margin, footerY, innerW, footerH, GameUiColor{ 0.060f, 0.094f, 0.086f, 1.0f });
		PushText(rects, margin + 24.0f, footerY + 24.0f,
			accordText("上下选择·E / 点击确认·ESC 关闭·必须让月角兽实际到达站点",
				"UP/DOWN · E/CLICK COMMIT · ESC CLOSE · THE MOONHORN MUST PHYSICALLY ARRIVE",
				"上下選択・E／クリック確定・ESC閉じる・月角獣の実到着が必要"), smallScale, kMutedText);
		PushText(rects, margin + innerW - 510.0f, footerY + 24.0f,
			accordText("和谐 ", "HARMONY ", "調和 ") + std::to_string(accord.harmony) +
			accordText(" · 应激 ", " · STRESS ", "・緊張 ") + std::to_string(accord.stress) + "/5" +
			accordText(" · 尝试 ", " · ATTEMPT ", "・試行 ") + std::to_string(accord.attempts),
			smallScale, stressColor);
		if (mFeedbackTimer > 0.0f && !mFeedbackText.empty()) {
			PushRect(rects, centerX + 22.0f, contentY + 18.0f, centerW - 44.0f, 56.0f,
				GameUiColor{ 0.18f, 0.042f, 0.030f, 0.98f });
			PushTextCenteredInBox(rects, centerX + 32.0f, contentY + 18.0f, centerW - 64.0f, 56.0f,
				FitTextToWidth(LocalizeGameUiRuntimeText(mFeedbackText, mLanguage), centerW - 76.0f, smallScale),
				smallScale, red);
		}
		return data;
	}
	if (mPanel == Panel::ArcanePrimer) {
		const auto lessonText = [&](const char* zh, const char* en, const char* ja) -> std::string {
			return mLanguage == GameUiLanguage::English ? std::string(en) :
				(mLanguage == GameUiLanguage::Japanese ? std::string(ja) : std::string(zh));
		};
		const std::vector<NoticeBoardOption> options = BuildArcanePrimerOptions();
		const float panelW = (std::min)(940.0f, vw * 0.58f);
		const float panelX = vw - panelW - 28.0f;
		const float panelY = 26.0f;
		const float panelH = vh - 52.0f;
		const float uiScale = vw < 1200.0f ? 1.72f : 2.10f;
		const float smallScale = uiScale * 0.70f;
		const float cardGap = 12.0f;
		const float cardX = panelX + 28.0f;
		const float cardY = (std::max)(188.0f, vh * 0.205f);
		const float cardW = (panelW - 56.0f - cardGap * 2.0f) / 3.0f;
		const float cardH = (std::min)(420.0f, vh * 0.48f);
		const GameUiColor accent = { 0.56f, 0.40f, 0.94f, 1.0f };
		const GameUiColor cardColors[3] = {
			{ 0.28f, 0.80f, 0.88f, 1.0f }, { 0.78f, 0.40f, 0.92f, 1.0f }, { 0.96f, 0.66f, 0.24f, 1.0f }
		};
		static const char* kNameZh[] = { "稳定法式", "野性催化", "延期学费" };
		static const char* kNameEn[] = { "STABLE SCRIPT", "WILD CATALYST", "DEFERRED TUITION" };
		static const char* kNameJa[] = { "安定術式", "野生触媒", "学費後払い" };
		static const char* kCostZh[] = { "12 金币", "2 野生草药", "今日免费 · 欠款 45" };
		static const char* kCostEn[] = { "12 GOLD", "2 WILD HERBS", "FREE TODAY · DEBT 45" };
		static const char* kCostJa[] = { "12ゴールド", "野草2個", "本日無料・借金45" };
		static const char* kFeelZh[] = {
			"稳、准、容错高。适合第一次给火球买保险的人。",
			"伤害更高，硬直更久。烧焦草药也算课程材料。",
			"出手最快，反噬最凶。学院坚信债务也是成长值。"
		};
		static const char* kFeelEn[] = {
			"Steady and forgiving. For people who insure their first fireball.",
			"Harder hit, longer commitment. Burnt herbs count as coursework.",
			"Fastest cast, fiercest backlash. The academy calls debt a growth stat."
		};
		static const char* kFeelJa[] = {
			"安定して寛容。初魔法に保険を掛けたい人向け。",
			"高威力で硬直も長い。焦げた薬草も教材扱い。",
			"最速だが反動も最大。学園では借金も成長値らしい。"
		};
		static const char* kStatsZh[][4] = {
			{ "伤害 18 · 体力 18", "定身 .48秒", "冷却 2.1秒", "负荷 22" },
			{ "伤害 28 · 体力 26", "定身 .78秒", "冷却 3.0秒", "负荷 32" },
			{ "伤害 14 · 体力 12", "定身 .25秒", "冷却 1.2秒", "负荷 46" }
		};
		static const char* kStatsEn[][4] = {
			{ "DMG 18 · STA 18", "LOCK .48s", "CD 2.1s", "STRAIN 22" },
			{ "DMG 28 · STA 26", "LOCK .78s", "CD 3.0s", "STRAIN 32" },
			{ "DMG 14 · STA 12", "LOCK .25s", "CD 1.2s", "STRAIN 46" }
		};
		static const char* kStatsJa[][4] = {
			{ "威力18・体力18", "硬直.48秒", "再使用2.1秒", "負荷22" },
			{ "威力28・体力26", "硬直.78秒", "再使用3.0秒", "負荷32" },
			{ "威力14・体力12", "硬直.25秒", "再使用1.2秒", "負荷46" }
		};
		static const char* kThumb[] = {
			"wild_forest_ley_spark_license", "wild_herb", "bent_clipboard"
		};

		PushRect(rects, panelX + 7.0f, panelY + 8.0f, panelW, panelH, kPanelShadow);
		PushRect(rects, panelX, panelY, panelW, panelH, kPanel);
		PushRect(rects, panelX, panelY, 7.0f, panelH, accent);
		PushText(rects, panelX + 28.0f, panelY + 22.0f,
			lessonText("野林法脉讲师 · 尼布·羽火", "LEY LECTURER · NIB QUILLSPARK", "霊脈講師・ニブ・クイルスパーク"),
			uiScale, accent);
		const std::vector<std::string> quoteLines = WrapTextToWidth(
			lessonText("“三座靶，按顺序。打错不扣学分——我们直接扣生命值。”",
				"'Three sigils, in order. Wrong answers cost no marks—only hit points.'",
				"「標的は三つ、順番通り。間違えても減点なし――体力が減るだけです」"),
			panelW - 56.0f, smallScale, 2);
		for (size_t line = 0; line < quoteLines.size(); ++line) {
			PushText(rects, panelX + 28.0f, panelY + 58.0f + static_cast<float>(line) * 20.0f,
				quoteLines[line], smallScale, kText);
		}
		PushText(rects, panelX + 28.0f, panelY + 112.0f,
			lessonText("选择施法契约 · 之后用 J 发射法脉火花", "CHOOSE A CONTRACT · THEN FIRE LEY SPARK WITH J",
				"術式契約を選択・その後 J で霊脈火花を発射"), smallScale, kMutedText);
		for (int index = 0; index < 3; ++index) {
			const float x = cardX + static_cast<float>(index) * (cardW + cardGap);
			const bool selected = index == mSelectedIndex;
			const bool enabled = options[static_cast<size_t>(index)].enabled;
			const GameUiColor color = enabled ? cardColors[index] : kRangeBad;
			PushRect(rects, x, cardY, cardW, cardH,
				GameUiColor{ color.r * 0.10f, color.g * 0.10f, color.b * 0.10f, 0.98f });
			PushRectOutline(rects, x, cardY, cardW, cardH, selected ? 4.0f : 1.5f, color);
			PushRect(rects, x, cardY, cardW, 7.0f, color);
			PushItemThumbnail(rects, kThumb[index], x + cardW * 0.5f - 45.0f, cardY + 24.0f, 90.0f, color);
			const char* name = mLanguage == GameUiLanguage::English ? kNameEn[index]
				: mLanguage == GameUiLanguage::Japanese ? kNameJa[index] : kNameZh[index];
			const char* cost = mLanguage == GameUiLanguage::English ? kCostEn[index]
				: mLanguage == GameUiLanguage::Japanese ? kCostJa[index] : kCostZh[index];
			const char* feel = mLanguage == GameUiLanguage::English ? kFeelEn[index]
				: mLanguage == GameUiLanguage::Japanese ? kFeelJa[index] : kFeelZh[index];
			const char* const* stats = mLanguage == GameUiLanguage::English ? kStatsEn[index]
				: mLanguage == GameUiLanguage::Japanese ? kStatsJa[index] : kStatsZh[index];
			PushTextCenteredInBox(rects, x + 8.0f, cardY + 130.0f, cardW - 16.0f, 30.0f,
				name, uiScale * 0.78f, color);
			PushTextCenteredInBox(rects, x + 8.0f, cardY + 164.0f, cardW - 16.0f, 24.0f,
				cost, smallScale, enabled ? kText : kRangeBad);
			for (size_t line = 0; line < 4; ++line) {
				PushTextCenteredInBox(rects, x + 12.0f, cardY + 196.0f + static_cast<float>(line) * 16.0f,
					cardW - 24.0f, 16.0f, stats[line], smallScale * 0.82f, color);
			}
			const std::vector<std::string> feelLines = WrapTextToWidth(feel, cardW - 24.0f, smallScale * 0.88f, 4);
			for (size_t line = 0; line < feelLines.size(); ++line) {
				PushText(rects, x + 12.0f, cardY + 270.0f + static_cast<float>(line) * 18.0f,
					feelLines[line], smallScale * 0.88f, kText);
			}
			PushRect(rects, x + 12.0f, cardY + cardH - 48.0f, cardW - 24.0f, 36.0f,
				selected ? GameUiColor{ color.r, color.g, color.b, 0.30f } : kOption);
			PushTextCenteredInBox(rects, x + 18.0f, cardY + cardH - 48.0f, cardW - 36.0f, 36.0f,
				enabled ? lessonText("签署并实操", "SIGN & BEGIN", "署名して開始") :
					lessonText("材料不足", "PAYMENT MISSING", "支払い不足"), smallScale, color);
		}
		const float briefingY = cardY + cardH + 16.0f;
		PushRect(rects, panelX + 28.0f, briefingY, panelW - 56.0f,
			(std::max)(62.0f, panelY + panelH - briefingY - 34.0f), GameUiColor{ 0.10f, 0.12f, 0.18f, 0.96f });
		PushText(rects, panelX + 42.0f, briefingY + 12.0f,
			lessonText("实操：依次击中青、紫、金法印；负荷达到 100 会反噬。",
				"PRACTICAL: HIT CYAN, VIOLET, THEN GOLD. 100 STRAIN CAUSES BACKLASH.",
				"実技：青、紫、金の順で命中。負荷100で反動。"), smallScale, kText);
		PushText(rects, panelX + 42.0f, briefingY + 38.0f,
			lessonText("鼠标/左右选择 · E 签署 · ESC 离开 · 结业后法术永久保留",
				"MOUSE / ARROWS · E SIGN · ESC LEAVE · SPELL IS PERMANENT",
				"マウス／左右・Eで署名・ESC退出・合格後も術式を保持"), smallScale, kMutedText);
		return data;
	}
	if (mPanel == Panel::RelicAssay) {
		const auto assayText = [&](const char* zh, const char* en, const char* ja) -> std::string {
			return mLanguage == GameUiLanguage::English ? std::string(en) :
				(mLanguage == GameUiLanguage::Japanese ? std::string(ja) : std::string(zh));
		};
		const IsekaiSandboxRelicAssayFeedback assay = BuildIsekaiSandboxRelicAssayFeedback();
		const std::vector<NoticeBoardOption> options = BuildRelicAssayOptions(mPanelFocus);
		const float panelW = (std::min)(1180.0f, vw * 0.68f);
		const float panelX = vw - panelW - 28.0f;
		const float panelY = 26.0f;
		const float panelH = vh - 52.0f;
		const float uiScale = vw < 1200.0f ? 1.62f : 2.00f;
		const float smallScale = uiScale * 0.69f;
		const GameUiColor routeColor[] = {
			{ 0.42f, 0.78f, 0.96f, 1.0f },
			{ 0.54f, 0.90f, 0.62f, 1.0f },
			{ 0.96f, 0.34f, 0.28f, 1.0f }
		};
		const GameUiColor accent = assay.trialActive ? routeColor[2] :
			(assay.completed ? GameUiColor{ 0.88f, 0.68f, 0.30f, 1.0f } : GameUiColor{ 0.72f, 0.52f, 0.96f, 1.0f });
		PushRect(rects, panelX + 7.0f, panelY + 8.0f, panelW, panelH, kPanelShadow);
		PushRect(rects, panelX, panelY, panelW, panelH, kPanel);
		PushRect(rects, panelX, panelY, 7.0f, panelH, accent);
		PushText(rects, panelX + 28.0f, panelY + 20.0f,
			assay.completed
				? assayText("路刃鉴定档案 · 结果永久锁定", "ROADBLADE ASSAY RECORD · RESULT LOCKED",
					"路刃鑑定記録・結果は永久固定")
				: assayText("未知路刃 · 一次永久鉴定", "UNKNOWN ROADBLADE · ONE PERMANENT ASSAY",
					"未鑑定の路刃・一度限りの永久鑑定"), uiScale, accent);
		const std::string quote = assay.completed
			? assayText("“手续已完成。现在后悔也属于装备属性。”",
				"'PAPERWORK COMPLETE. REGRET IS NOW AN EQUIPMENT ATTRIBUTE.'",
				"「手続き完了。後悔も装備属性になりました」")
			: assay.trialActive
			? assayText("“祭坛把你的脉搏收作押金。休息、倒下或卸装，都会留下永久结果。”",
				"'THE ALTAR TOOK YOUR PULSE AS COLLATERAL. REST, DEFEAT, OR UNEQUIP LEAVES A PERMANENT RESULT.'",
				"「祭壇は脈拍を担保にした。休息・敗北・解除は永久の結果を残す」")
			: assayText("“本遗物不提供试用期。请选择一种后悔方式，并在下方签字。”",
				"'THIS RELIC OFFERS NO TRIAL PERIOD. CHOOSE ONE FORM OF REGRET AND SIGN BELOW.'",
				"「この遺物に試用期間はない。後悔の種類を選び、署名せよ」");
		const std::vector<std::string> quoteLines = WrapTextToWidth(quote, panelW - 56.0f, smallScale, 2);
		for (size_t line = 0; line < quoteLines.size(); ++line) {
			PushText(rects, panelX + 28.0f, panelY + 58.0f + static_cast<float>(line) * 21.0f,
				quoteLines[line], smallScale, kText);
		}
		const std::string statusThumb = assay.trialActive ? "old_ruins_bound_roadblade" :
			(!assay.resultItemId.empty() ? assay.resultItemId : "old_ruins_unidentified_roadblade_core");
		const std::string status = assay.trialActive
			? assayText("实战击败：", "FIELD DEFEATS: ", "実戦撃破：") + std::to_string(assay.trialKills) + "/2"
			: assay.completed ? assayText("永久结果已记录 · 可保留或拆解", "PERMANENT RESULT · KEEP OR SALVAGE",
				"永久結果を記録・保持または分解")
			: assay.coreHeld ? assayText("核心在背包 · 当前地点只启用对应路线", "CORE IN PACK · LOCATION ENABLES ITS ROUTE",
				"核は所持中・現在地の経路のみ有効")
			: assayText("击败旧遗迹守卫并开启封印箱", "DEFEAT THE OLD RUINS GUARD AND OPEN THE SEALED CHEST",
				"旧遺跡の衛兵を倒し封印箱を開ける");
		PushRect(rects, panelX + 28.0f, panelY + 116.0f, panelW - 56.0f, 52.0f,
			GameUiColor{ accent.r * 0.10f, accent.g * 0.10f, accent.b * 0.10f, 0.98f });
		PushRectOutline(rects, panelX + 28.0f, panelY + 116.0f, panelW - 56.0f, 52.0f, 1.5f, accent);
		PushItemThumbnail(rects, statusThumb, panelX + 36.0f, panelY + 122.0f, 40.0f, accent);
		PushText(rects, panelX + 88.0f, panelY + 130.0f,
			FitTextToWidth(status, panelW - 132.0f, smallScale), smallScale, accent);

		const float cardGap = 14.0f;
		const float cardY = (std::max)(250.0f, vh * 0.25f);
		const float cardX = panelX + 30.0f;
		if (assay.completed) {
			const float cardW = panelW - 60.0f;
			const float cardH = (std::min)(650.0f, vh * 0.54f);
			const GameUiColor resultColor = assay.kind == IsekaiSandboxRelicAssayKind::MoonleafEcho ? routeColor[1] :
				(assay.kind == IsekaiSandboxRelicAssayKind::IronfordStable ? routeColor[0] : routeColor[2]);
			const std::string resultName = assay.kind == IsekaiSandboxRelicAssayKind::IronfordStable
				? assayText("铁炉誓约路刃", "IRONFORD OATH-GROUND ROADBLADE", "鉄炉の誓約路刃")
				: assay.kind == IsekaiSandboxRelicAssayKind::MoonleafEcho
				? assayText("月叶回响路刃", "MOONLEAF ECHO ROADBLADE", "月葉の残響路刃")
				: assay.kind == IsekaiSandboxRelicAssayKind::OldRuinsBloodproof
				? assayText("遗迹血证路刃", "OLD RUINS BLOOD-PROOF ROADBLADE", "旧遺跡の血証路刃")
				: assayText("伤痕路刃", "SCARRED ROADBLADE", "傷痕の路刃");
			const std::string resultEffect = assay.kind == IsekaiSandboxRelicAssayKind::IronfordStable
				? assayText("稳定伤害 +18% · 不需要触发条件", "STEADY DAMAGE +18% · NO CONDITION", "安定ダメージ+18%・条件なし")
				: assay.kind == IsekaiSandboxRelicAssayKind::MoonleafEcho
				? assayText("法术伤害 +8% · 体力 -4 · 负荷 -7 · 冷却 -0.22秒", "SPELL +8% · STAMINA -4 · STRAIN -7 · COOLDOWN -0.22S", "術威力+8%・体力-4・負荷-7・再使用-0.22秒")
				: assay.kind == IsekaiSandboxRelicAssayKind::OldRuinsBloodproof
				? assayText("常态伤害 +10% · 半血以下 +42%", "DAMAGE +10% · BELOW HALF HEALTH +42%", "通常+10%・半体力以下+42%")
				: assayText("伤害 -4% · 失败保留装备与历史", "DAMAGE -4% · FAILURE KEEPS ITEM AND HISTORY", "ダメージ-4%・失敗でも装備と履歴は残る");
			PushRect(rects, cardX, cardY, cardW, cardH,
				GameUiColor{ resultColor.r * 0.10f, resultColor.g * 0.10f, resultColor.b * 0.10f, 0.98f });
			PushRectOutline(rects, cardX, cardY, cardW, cardH, 3.0f, resultColor);
			PushItemThumbnail(rects, assay.resultItemId, cardX + 28.0f, cardY + 28.0f, 170.0f, resultColor);
			PushText(rects, cardX + 230.0f, cardY + 38.0f,
				FitTextToWidth(resultName, cardW - 258.0f, uiScale * 0.86f), uiScale * 0.86f, resultColor);
			const std::vector<std::string> effectLines = WrapTextToWidth(resultEffect, cardW - 258.0f, smallScale, 3);
			for (size_t line = 0; line < effectLines.size(); ++line) {
				PushText(rects, cardX + 230.0f, cardY + 90.0f + static_cast<float>(line) * 22.0f,
					effectLines[line], smallScale, kText);
			}
			const std::string resultStory = assay.kind == IsekaiSandboxRelicAssayKind::IronfordStable
				? assayText("天炉师傅把遗物的脾气磨掉了。保修涵盖怪物，不涵盖英雄式临场发挥。",
					"SKYFORGE GROUND AWAY THE RELIC'S TANTRUMS. THE WARRANTY COVERS MONSTERS, NOT HEROIC IMPROVISATION.",
					"天炉は遺物の癇癪を研ぎ落とした。保証対象は怪物で、英雄的即興ではない。")
				: assay.kind == IsekaiSandboxRelicAssayKind::MoonleafEcho
				? assayText("月叶试剂让刀柄回收浪费的法力，也让它开始纠正你的咏唱发音。",
					"MOONLEAF REAGENTS RECYCLE WASTED SPELL FORCE—AND LET THE HILT CORRECT YOUR PRONUNCIATION.",
					"月葉の試薬は無駄な術力を回収し、柄は詠唱の発音まで訂正する。")
				: assay.kind == IsekaiSandboxRelicAssayKind::OldRuinsBloodproof
				? assayText("祭坛认定：所谓勇气，是宣传得当的低血量。刀锋会在你快倒下时醒来。",
					"THE ALTAR RULED THAT COURAGE IS LOW HEALTH WITH GOOD PUBLICITY. THE EDGE WAKES WHEN YOU NEAR DEFEAT.",
					"祭壇の判定では、勇気とは宣伝上手な瀕死状態。刃は敗北寸前に目覚める。")
				: assayText("祭坛称它为失败；村卫称它比木棍强得多。伤痕和选择都不会被免费重置。",
					"THE ALTAR CALLS IT FAILURE; VILLAGE GUARDS CALL IT BETTER THAN A STICK. SCAR AND CHOICE ARE PERMANENT.",
					"祭壇は失敗、村衛は棒より大分ましと呼ぶ。傷と選択は永久に残る。");
			const float archiveY = cardY + 250.0f;
			const float archiveH = (std::max)(140.0f, cardH - 330.0f);
			PushRect(rects, cardX + 24.0f, archiveY, cardW - 48.0f, archiveH,
				GameUiColor{ resultColor.r * 0.07f, resultColor.g * 0.07f, resultColor.b * 0.07f, 0.98f });
			PushRectOutline(rects, cardX + 24.0f, archiveY, cardW - 48.0f, archiveH, 1.5f, resultColor);
			PushText(rects, cardX + 42.0f, archiveY + 16.0f,
				assayText("鉴定档案 · 公会拒绝涂改", "ASSAY RECORD · GUILD REFUSES AMENDMENTS",
					"鑑定記録・ギルドは訂正を拒否"), smallScale, resultColor);
			const std::vector<std::string> storyLines = WrapTextToWidth(resultStory, cardW - 88.0f, smallScale * 0.86f, 3);
			for (size_t line = 0; line < storyLines.size(); ++line) {
				PushText(rects, cardX + 42.0f, archiveY + 52.0f + static_cast<float>(line) * 22.0f,
					FitTextToWidth(storyLines[line], cardW - 88.0f, smallScale * 0.86f), smallScale * 0.86f, kText);
			}
			const bool salvageEnabled = !options.empty() && options[0].enabled;
			PushRect(rects, cardX + 24.0f, cardY + cardH - 60.0f, cardW - 48.0f, 42.0f,
				salvageEnabled ? GameUiColor{ resultColor.r, resultColor.g, resultColor.b, 0.30f } : kOption);
			PushTextCenteredInBox(rects, cardX + 30.0f, cardY + cardH - 60.0f, cardW - 60.0f, 42.0f,
				assay.itemSalvaged ? assayText("已永久拆解", "PERMANENTLY SALVAGED", "永久分解済み") :
				assayText("永久拆解 · 仅返还 1 怪物材料", "SALVAGE PERMANENTLY · RETURN 1 MONSTER MATERIAL",
					"永久分解・怪物素材1個のみ返却"), smallScale, salvageEnabled ? resultColor : kMutedText);
		}
		else if (assay.trialActive) {
			const float cardW = panelW - 60.0f;
			const float cardH = (std::min)(560.0f, vh * 0.52f);
			const GameUiColor trialColor = routeColor[2];
			PushRect(rects, cardX, cardY, cardW, cardH,
				GameUiColor{ trialColor.r * 0.09f, trialColor.g * 0.09f, trialColor.b * 0.09f, 0.98f });
			PushRectOutline(rects, cardX, cardY, cardW, cardH, 3.0f, trialColor);
			PushItemThumbnail(rects, "old_ruins_bound_roadblade", cardX + 28.0f, cardY + 30.0f, 170.0f, trialColor);
			PushText(rects, cardX + 230.0f, cardY + 34.0f,
				assayText("绑定路刃 · 实战证明", "BOUND ROADBLADE · FIELD PROOF", "拘束路刃・実戦証明"),
				uiScale * 0.86f, trialColor);
			PushText(rects, cardX + 230.0f, cardY + 84.0f,
				assayText("亲手击败真实敌人", "DEFEAT REAL ENEMIES PERSONALLY", "実敵を自分で撃破"), smallScale, kText);
			const float progressX = cardX + 230.0f;
			const float progressY = cardY + 126.0f;
			const float progressW = cardW - 266.0f;
			PushRect(rects, progressX, progressY, progressW, 42.0f, kOption);
			PushRect(rects, progressX, progressY,
				progressW * (static_cast<float>(assay.trialKills) / 2.0f), 42.0f,
				GameUiColor{ trialColor.r, trialColor.g, trialColor.b, 0.40f });
			PushRectOutline(rects, progressX, progressY, progressW, 42.0f, 1.5f, trialColor);
			PushTextCenteredInBox(rects, progressX, progressY, progressW, 42.0f,
				assayText("实战击败 ", "FIELD DEFEATS ", "実戦撃破 ") + std::to_string(assay.trialKills) + "/2",
				smallScale, trialColor);
			const float warningY = cardY + 190.0f;
			PushRect(rects, cardX + 24.0f, warningY, cardW - 48.0f, 120.0f,
				GameUiColor{ trialColor.r * 0.08f, trialColor.g * 0.05f, trialColor.b * 0.05f, 0.98f });
			PushRectOutline(rects, cardX + 24.0f, warningY, cardW - 48.0f, 120.0f, 1.5f, trialColor);
			PushText(rects, cardX + 42.0f, warningY + 10.0f,
				assayText("失败条件 · 任一项都会永久产出伤痕版本",
					"FAILURE · ANY ONE PERMANENTLY CREATES THE SCARRED VERSION",
					"失敗条件・一つでも満たすと永久に傷痕版になる"), smallScale, trialColor);
			const std::string failures[] = {
				assayText("休息或使用恢复服务", "REST OR USE A RECOVERY SERVICE", "休息または回復サービス"),
				assayText("战斗中倒下", "FALL IN COMBAT", "戦闘で倒れる"),
				assayText("卸下或换掉绑定路刃", "UNEQUIP OR REPLACE THE BOUND BLADE", "拘束路刃を解除または交換")
			};
			const float failureGap = 10.0f;
			const float failureW = (cardW - 84.0f - failureGap * 2.0f) / 3.0f;
			for (int index = 0; index < 3; ++index) {
				const float x = cardX + 42.0f + static_cast<float>(index) * (failureW + failureGap);
				PushRect(rects, x, warningY + 44.0f, failureW, 58.0f,
					GameUiColor{ trialColor.r, trialColor.g, trialColor.b, 0.16f });
				PushTextCenteredInBox(rects, x + 6.0f, warningY + 44.0f, failureW - 12.0f, 58.0f,
					FitTextToWidth(failures[index], failureW - 18.0f, smallScale * 0.78f),
					smallScale * 0.78f, kText);
			}
			PushRect(rects, cardX + 24.0f, cardY + cardH - 52.0f, cardW - 48.0f, 36.0f,
				GameUiColor{ trialColor.r, trialColor.g, trialColor.b, 0.20f });
			PushTextCenteredInBox(rects, cardX + 30.0f, cardY + cardH - 52.0f, cardW - 60.0f, 36.0f,
				assayText("可撤退继续 · 不可取消承诺",
					"RETREAT MAY CONTINUE IT · THE COMMITMENT CANNOT BE CANCELLED",
					"撤退して継続可能・誓約は取消不可"), smallScale, trialColor);
		}
		else {
			const float cardW = (panelW - 60.0f - cardGap * 2.0f) / 3.0f;
			const float cardH = (std::min)(520.0f, vh * 0.50f);
			static const char* kThumb[] = { "ironford_oathground_roadblade", "moonleaf_echo_roadblade", "old_ruins_bloodproof_roadblade" };
			const std::string name[] = {
				assayText("铁炉誓约打磨", "IRONFORD OATH-GROUND", "鉄炉の誓約研磨"),
				assayText("月叶回响鉴定", "MOONLEAF ECHO ASSAY", "月葉の残響鑑定"),
				assayText("旧遗迹实战证明", "OLD RUINS FIELD PROOF", "旧遺跡の実戦証明")
			};
			const std::string location[] = {
				assayText("铁炉城 · 天炉合作社", "IRONFORD · SKYFORGE", "鉄炉城・スカイフォージ"),
				assayText("绿瀑镇 · 月叶药房", "GREENFALL · MOONLEAF", "グリーンフォール・月葉薬房"),
				assayText("旧遗迹 · 维护祭坛", "OLD RUINS · ALTAR", "旧遺跡・保守祭壇")
			};
			const std::string cost[] = {
				assayText("18 金币 + 2 怪物材料", "18 GOLD + 2 MONSTER MATERIALS", "18ゴールド＋怪物素材2"),
				assayText("2 野生草药 + 1 史莱姆胶", "2 WILD HERBS + 1 SLIME GEL", "野草2＋スライムゲル1"),
				assayText("绑定后亲手击败 2 名敌人", "DEFEAT 2 ENEMIES WHILE BOUND", "拘束中に敵を2体撃破")
			};
			const std::string effect[] = {
				assayText("稳定伤害 +18% · 无触发条件", "+18% DAMAGE · NO CONDITION", "威力+18%・条件なし"),
				assayText("法术 +8% · 消耗与负荷降低 · 冷却加快", "SPELL +8% · LOWER COST/STRAIN · FASTER COOLDOWN", "術威力+8%・消費/負荷軽減・再使用短縮"),
				assayText("常态 +10% · 半血 +42% · 失败永久留疤", "+10% · +42% BELOW HALF · FAILURE SCARS IT", "通常+10%・半体力+42%・失敗で傷物化")
			};
			for (int index = 0; index < 3; ++index) {
				const float x = cardX + static_cast<float>(index) * (cardW + cardGap);
				const bool enabled = index < static_cast<int>(options.size()) && options[static_cast<size_t>(index)].enabled;
				const bool selected = index == mSelectedIndex;
				const GameUiColor visibleColor = enabled ? routeColor[index] : GameUiColor{ 0.48f, 0.48f, 0.52f, 1.0f };
				PushRect(rects, x, cardY, cardW, cardH,
					GameUiColor{ routeColor[index].r * 0.09f, routeColor[index].g * 0.09f, routeColor[index].b * 0.09f, 0.98f });
				PushRectOutline(rects, x, cardY, cardW, cardH, selected ? 4.0f : 1.5f, visibleColor);
				PushRect(rects, x, cardY, cardW, 7.0f, routeColor[index]);
				PushItemThumbnail(rects, kThumb[index], x + cardW * 0.5f - 52.0f, cardY + 20.0f, 104.0f, routeColor[index]);
				PushTextCenteredInBox(rects, x + 10.0f, cardY + 132.0f, cardW - 20.0f, 30.0f,
					FitTextToWidth(name[index], cardW - 24.0f, uiScale * 0.72f), uiScale * 0.72f, routeColor[index]);
				PushTextCenteredInBox(rects, x + 10.0f, cardY + 168.0f, cardW - 20.0f, 24.0f,
					FitTextToWidth(location[index], cardW - 24.0f, smallScale * 0.88f), smallScale * 0.88f, kMutedText);
				PushTextCenteredInBox(rects, x + 10.0f, cardY + 198.0f, cardW - 20.0f, 24.0f,
					FitTextToWidth(cost[index], cardW - 24.0f, smallScale * 0.86f), smallScale * 0.86f, kText);
				const float effectScale = smallScale * (mLanguage == GameUiLanguage::Japanese ? 0.72f : 0.84f);
				const std::vector<std::string> effectLines = WrapTextToWidth(effect[index], cardW - 28.0f, effectScale, 4);
				for (size_t line = 0; line < effectLines.size(); ++line) {
					PushText(rects, x + 14.0f, cardY + 240.0f + static_cast<float>(line) * 23.0f,
						FitTextToWidth(effectLines[line], cardW - 28.0f, effectScale), effectScale, kText);
				}
				const std::string lockReason = assay.trialActive
					? assayText("实战证明进行中", "FIELD PROOF IN PROGRESS", "実戦証明の進行中")
					: !assay.coreHeld ? assayText("先取得遗物核心", "RELIC CORE REQUIRED", "先に遺物核を取得")
					: assayText("请前往卡片标注地点", "TRAVEL TO THE MARKED LOCATION", "カード記載の場所へ移動");
				if (!enabled) {
					PushTextCenteredInBox(rects, x + 14.0f, cardY + cardH - 112.0f, cardW - 28.0f, 28.0f,
						FitTextToWidth(lockReason, cardW - 32.0f, smallScale * 0.82f), smallScale * 0.82f, kRangeBad);
				}
				PushRect(rects, x + 12.0f, cardY + cardH - 48.0f, cardW - 24.0f, 36.0f,
					enabled ? GameUiColor{ routeColor[index].r, routeColor[index].g, routeColor[index].b, 0.30f } : kOption);
				PushTextCenteredInBox(rects, x + 18.0f, cardY + cardH - 48.0f, cardW - 36.0f, 36.0f,
					enabled ? assayText("永久选择", "COMMIT PERMANENTLY", "永久決定") :
					assayText("当前不可用", "NOT AVAILABLE HERE", "現在利用不可"), smallScale, visibleColor);
			}
		}
		PushText(rects, panelX + 30.0f, panelY + panelH - 30.0f,
			assayText("鼠标/左右选择 · E 确认 · ESC 离开 · 不提供免费重置",
				"MOUSE / ARROWS · E CONFIRM · ESC LEAVE · NO FREE REROLLS",
				"マウス／左右・E決定・ESC退出・無料再抽選なし"), smallScale * 0.90f, kMutedText);
		return data;
	}
	if (mPanel == Panel::HalfHouse) {
		const auto houseText = [&](const char* zh, const char* en, const char* ja) -> std::string {
			return mLanguage == GameUiLanguage::English ? std::string(en) :
				(mLanguage == GameUiLanguage::Japanese ? std::string(ja) : std::string(zh));
		};
		const IsekaiSandboxHalfHouseFeedback house = BuildIsekaiSandboxHalfHouseFeedback();
		const std::vector<NoticeBoardOption> options = BuildHalfHouseOptions(mPanelFocus);
		const float panelW = (std::min)(1040.0f, vw * 0.62f);
		const float panelX = vw - panelW - 28.0f;
		const float panelY = 26.0f;
		const float panelH = vh - 52.0f;
		const float uiScale = vw < 1200.0f ? 1.68f : 2.05f;
		const float smallScale = uiScale * 0.70f;
		const GameUiColor roofColor = { 0.26f, 0.76f, 0.92f, 1.0f };
		const GameUiColor hearthColor = { 0.96f, 0.52f, 0.24f, 1.0f };
		const GameUiColor lockColor = { 0.44f, 0.82f, 0.56f, 1.0f };
		const GameUiColor cardColors[] = { roofColor, hearthColor, lockColor };
		const GameUiColor accent = house.completed
			? house.kind == IsekaiSandboxHalfHouseKind::WarmRefuge ? hearthColor
			: house.kind == IsekaiSandboxHalfHouseKind::TrailVault ? roofColor : lockColor
			: GameUiColor{ 0.90f, 0.72f, 0.34f, 1.0f };
		PushRect(rects, panelX + 7.0f, panelY + 8.0f, panelW, panelH, kPanelShadow);
		PushRect(rects, panelX, panelY, panelW, panelH, kPanel);
		PushRect(rects, panelX, panelY, 7.0f, panelH, accent);
		PushText(rects, panelX + 28.0f, panelY + 22.0f,
			house.completed
				? houseText("南巷半屋 · 产权已定型", "SOUTH-LANE HALF-HOUSE · DEEDED", "南路地の半屋・権利確定")
				: houseText("南巷半屋 · 三处坏了，只准修两处", "SOUTH-LANE HALF-HOUSE · FIX TWO OF THREE", "南路地の半屋・三か所から二つ修理"),
			uiScale, accent);
		const std::string quote = house.completed
			? houseText("“恭喜。剩下那处漏风从今天起叫作‘建筑个性’。”",
				"'Congratulations. The remaining defect is now architectural character.'",
				"「おめでとうございます。残った欠陥は本日より『建築の個性』です」")
			: houseText("“本镇房屋按完整度计税。它只剩一半，所以价格非常诚实。”",
				"'Greenfall taxes houses by completeness. This one is honestly priced.'",
				"「当町の家税は完成度制です。この半屋の価格だけは正直です」");
		const std::vector<std::string> quoteLines = WrapTextToWidth(quote, panelW - 56.0f, smallScale, 2);
		for (size_t line = 0; line < quoteLines.size(); ++line) {
			PushText(rects, panelX + 28.0f, panelY + 60.0f + static_cast<float>(line) * 21.0f,
				quoteLines[line], smallScale, kText);
		}
		PushText(rects, panelX + 28.0f, panelY + 112.0f,
			houseText("实体维修 · 走到对应部位才能施工 · 第二处维修永久定型",
				"PHYSICAL REPAIR · STAND AT THE PART · SECOND REPAIR IS PERMANENT",
				"現地修理・対象部位で作業・二つ目の修理で永久確定"), smallScale, kMutedText);

		const float statusY = panelY + 146.0f;
		const float statusGap = 10.0f;
		const float statusW = (panelW - 56.0f - statusGap * 2.0f) / 3.0f;
		static const char* kThumb[] = { "monster_material", "wild_herb", "bandit_token" };
		static const uint8_t kBits[] = { 0x1u, 0x2u, 0x4u };
		for (int index = 0; index < 3; ++index) {
			const float x = panelX + 28.0f + static_cast<float>(index) * (statusW + statusGap);
			const bool repaired = (house.repairMask & kBits[index]) != 0u;
			PushRect(rects, x, statusY, statusW, 52.0f,
				GameUiColor{ cardColors[index].r * 0.10f, cardColors[index].g * 0.10f, cardColors[index].b * 0.10f, 0.98f });
			PushRectOutline(rects, x, statusY, statusW, 52.0f, repaired ? 3.0f : 1.0f, cardColors[index]);
			PushItemThumbnail(rects, kThumb[index], x + 8.0f, statusY + 6.0f, 40.0f, cardColors[index]);
			const std::string partName = index == 0 ? houseText("屋顶", "ROOF", "屋根")
				: index == 1 ? houseText("火塘", "HEARTH", "炉床") : houseText("门锁", "LOCK", "錠前");
			PushText(rects, x + 58.0f, statusY + 7.0f, partName, smallScale, cardColors[index]);
			PushText(rects, x + 58.0f, statusY + 28.0f,
				repaired ? houseText("已修好", "REPAIRED", "修理済み") : houseText("仍损坏", "BROKEN", "故障中"),
				smallScale * 0.88f, repaired ? kRangeGood : kRangeBad);
		}

		if (!house.completed) {
			const float cardGap = 14.0f;
			const float cardX = panelX + 30.0f;
			const float cardY = (std::max)(220.0f, vh * 0.225f);
			const float cardW = (panelW - 60.0f - cardGap * 2.0f) / 3.0f;
			const float cardH = (std::min)(475.0f, vh * 0.49f);
			static const char* kNameZh[] = { "撑住屋顶", "清理火塘", "锻造门锁" };
			static const char* kNameEn[] = { "BRACE THE ROOF", "CLEAN THE HEARTH", "FORGE THE LOCK" };
			static const char* kNameJa[] = { "屋根を支える", "炉床を清掃", "錠前を鍛造" };
			const std::string costs[] = {
				houseText("2 怪物材料", "2 MONSTER MATERIALS", "怪物素材2個"),
				houseText("2 野生草药", "2 WILD HERBS", "野草2個"),
				houseText("1 匪徒徽记 + 5 金币", "1 BANDIT TOKEN + 5 GOLD", "山賊印1個＋5ゴールド")
			};
			const std::string stocks[] = {
				houseText("现有：", "OWNED: ", "所持：") + std::to_string(house.monsterMaterials),
				houseText("现有：", "OWNED: ", "所持：") + std::to_string(house.playerHerbs),
				houseText("现有：徽记 ", "OWNED: TOKEN ", "所持：印 ") + std::to_string(house.banditTokens) +
					houseText(" · 金币 ", " · GOLD ", "・金 ") + std::to_string(house.playerGold)
			};
			const std::string benefits[] = {
				houseText("防雨保粮；配火塘成温暖避难所，配门锁成行路仓。",
					"Stops rain and protects stores. Pair with hearth for refuge, or lock for a trail vault.",
					"雨を防ぎ物資を守る。炉床と組めば避難所、錠前なら行路倉庫。"),
				houseText("全队恢复；配屋顶成温暖避难所，配门锁成漏雨工坊。",
					"Enables party recovery. Pair with roof for refuge, or lock for a leaky workshop.",
					"一行を回復。屋根と組めば避難所、錠前なら雨漏り工房。"),
				houseText("安全存放；配屋顶负重 +5kg，配火塘制作护符包。",
					"Secures storage. Pair with roof for +5 kg capacity, or hearth to craft ward kits.",
					"保管を安全化。屋根なら容量+5kg、炉床なら護符キット製作。")
			};
			for (int index = 0; index < 3; ++index) {
				const float x = cardX + static_cast<float>(index) * (cardW + cardGap);
				const bool selected = index == mSelectedIndex;
				const bool enabled = options[static_cast<size_t>(index)].enabled;
				const bool repaired = (house.repairMask & kBits[index]) != 0u;
				const GameUiColor color = repaired ? kRangeGood : enabled ? cardColors[index] : kRangeBad;
				PushRect(rects, x, cardY, cardW, cardH,
					GameUiColor{ color.r * 0.10f, color.g * 0.10f, color.b * 0.10f, 0.98f });
				PushRectOutline(rects, x, cardY, cardW, cardH, selected ? 4.0f : 1.5f, color);
				PushRect(rects, x, cardY, cardW, 7.0f, color);
				PushItemThumbnail(rects, kThumb[index], x + cardW * 0.5f - 47.0f, cardY + 22.0f, 94.0f, color);
				const char* name = mLanguage == GameUiLanguage::English ? kNameEn[index]
					: mLanguage == GameUiLanguage::Japanese ? kNameJa[index] : kNameZh[index];
				PushTextCenteredInBox(rects, x + 8.0f, cardY + 124.0f, cardW - 16.0f, 28.0f,
					name, uiScale * 0.74f, color);
				PushTextCenteredInBox(rects, x + 8.0f, cardY + 158.0f, cardW - 16.0f, 22.0f,
					costs[index], smallScale * 0.90f, kText);
				PushTextCenteredInBox(rects, x + 8.0f, cardY + 184.0f, cardW - 16.0f, 22.0f,
					stocks[index], smallScale * 0.86f, enabled ? kRangeGood : kMutedText);
				const std::vector<std::string> lines = WrapTextToWidth(benefits[index], cardW - 24.0f, smallScale * 0.86f, 5);
				for (size_t line = 0; line < lines.size(); ++line) {
					PushText(rects, x + 12.0f, cardY + 222.0f + static_cast<float>(line) * 19.0f,
						lines[line], smallScale * 0.86f, kText);
				}
				std::string actionLabel;
				if (repaired) actionLabel = houseText("已修好", "REPAIRED", "修理済み");
				else if (enabled) actionLabel = houseText("就在这里 · 开始维修", "AT THIS PART · REPAIR", "この場所で修理");
				else if (mPanelFocus.halfHouseContact) actionLabel = houseText("走到对应部位", "WALK TO THIS PART", "この部位へ移動");
				else actionLabel = houseText("需要实体接触", "PHYSICAL CONTACT NEEDED", "現地接触が必要");
				PushRect(rects, x + 12.0f, cardY + cardH - 52.0f, cardW - 24.0f, 38.0f,
					selected ? GameUiColor{ color.r, color.g, color.b, 0.28f } : kOption);
				PushTextCenteredInBox(rects, x + 16.0f, cardY + cardH - 52.0f, cardW - 32.0f, 38.0f,
					actionLabel, smallScale * 0.84f, color);
			}
			const float footerY = cardY + cardH + 14.0f;
			PushRect(rects, panelX + 30.0f, footerY, panelW - 60.0f,
				(std::max)(58.0f, panelY + panelH - footerY - 26.0f), GameUiColor{ 0.09f, 0.11f, 0.13f, 0.98f });
			PushText(rects, panelX + 44.0f, footerY + 12.0f,
				house.repairedCount == 1
					? houseText("首修已经锁定；下一处决定永久房型。ESC 离开不会撤销维修。",
						"FIRST REPAIR LOCKED · THE NEXT PART DEFINES THE HOUSE · ESC KEEPS PROGRESS",
						"一つ目は確定済み・次の部位で家型決定・ESCでも進行保持")
					: houseText("鼠标/左右比较 · E 只维修当前实体部位 · 选择两项后获得产权",
						"MOUSE / ARROWS COMPARE · E REPAIRS THE PHYSICAL PART · CHOOSE TWO",
						"マウス／左右で比較・Eは現地部位のみ修理・二つ選んで所有"),
				smallScale, house.repairedCount == 1 ? accent : kMutedText);
			const std::string compactRoutes[] = {
				houseText("屋顶+火塘：全队恢复", "ROOF+HEARTH: PARTY RECOVERY", "屋根+炉：一行回復"),
				houseText("屋顶+门锁：负重+5kg", "ROOF+LOCK: CARRY +5KG", "屋根+錠前：容量+5kg"),
				houseText("火塘+门锁：制作护符", "HEARTH+LOCK: CRAFT WARD", "炉+錠前：護符製作")
			};
			const GameUiColor compactRouteColors[] = { hearthColor, roofColor, lockColor };
			const float compactGap = 8.0f;
			const float compactW = (panelW - 88.0f - compactGap * 2.0f) / 3.0f;
			for (int route = 0; route < 3; ++route) {
				const float x = panelX + 44.0f + static_cast<float>(route) * (compactW + compactGap);
				PushRectOutline(rects, x, footerY + 38.0f, compactW, 32.0f, 1.0f, compactRouteColors[route]);
				PushTextCenteredInBox(rects, x + 4.0f, footerY + 38.0f, compactW - 8.0f, 32.0f,
					compactRoutes[route], smallScale * 0.68f, compactRouteColors[route]);
			}
			const float footerBottom = panelY + panelH - 26.0f;
			if (footerBottom - footerY >= 250.0f) {
				PushText(rects, panelX + 44.0f, footerY + 52.0f,
					houseText("两项维修形成的永久房产", "PERMANENT PROPERTY FROM TWO REPAIRS", "二つの修理で決まる恒久物件"),
					smallScale, accent);
				const char* routeThumbA[] = { "monster_material", "monster_material", "wild_herb" };
				const char* routeThumbB[] = { "wild_herb", "bandit_token", "bandit_token" };
				const std::string routeNames[] = {
					houseText("屋顶 + 火塘 · 温暖避难所", "ROOF + HEARTH · WARM REFUGE", "屋根＋炉・暖かな避難所"),
					houseText("屋顶 + 门锁 · 行路仓", "ROOF + LOCK · TRAIL VAULT", "屋根＋錠前・街道倉庫"),
					houseText("火塘 + 门锁 · 漏雨工坊", "HEARTH + LOCK · LEAKY WORKSHOP", "炉＋錠前・雨漏り工房")
				};
				const std::string routeDetails[] = {
					houseText("全队完全恢复；初次与妮娅围炉，羁绊 +1。", "FULL PARTY RECOVERY · FIRST SHARED FIRE: NIA BOND +1", "一行全快・初回共有炉でニア絆+1"),
					houseText("永久负重 +5kg；干粮与战利品有了干燥去处。", "PERMANENT CARRY +5 KG · DRY SPOILS CACHE", "恒久携行+5kg・乾いた戦利品保管"),
					houseText("投入胶与材料，反复制作拼补护符包。", "SPEND GEL + MATERIAL TO CRAFT WARD KITS", "ジェル＋素材で護符キットを反復製作")
				};
				const GameUiColor routeColors[] = { hearthColor, roofColor, lockColor };
				const float routeGap = 10.0f;
				const float routeX = panelX + 44.0f;
				const float routeY = footerY + 82.0f;
				const float routeW = (panelW - 88.0f - routeGap * 2.0f) / 3.0f;
				for (int route = 0; route < 3; ++route) {
					const float x = routeX + static_cast<float>(route) * (routeW + routeGap);
					const GameUiColor color = routeColors[route];
					PushRect(rects, x, routeY, routeW, 152.0f,
						GameUiColor{ color.r * 0.08f, color.g * 0.08f, color.b * 0.08f, 0.98f });
					PushRectOutline(rects, x, routeY, routeW, 152.0f, 1.5f, color);
					PushItemThumbnail(rects, routeThumbA[route], x + 12.0f, routeY + 12.0f, 46.0f, color);
					PushItemThumbnail(rects, routeThumbB[route], x + 64.0f, routeY + 12.0f, 46.0f, color);
					const std::vector<std::string> nameLines = WrapTextToWidth(routeNames[route], routeW - 130.0f, smallScale * 0.82f, 2);
					for (size_t line = 0; line < nameLines.size(); ++line) {
						PushText(rects, x + 120.0f, routeY + 16.0f + static_cast<float>(line) * 18.0f,
							nameLines[line], smallScale * 0.82f, color);
					}
					const std::vector<std::string> detailLines = WrapTextToWidth(routeDetails[route], routeW - 24.0f, smallScale * 0.78f, 3);
					for (size_t line = 0; line < detailLines.size(); ++line) {
						PushText(rects, x + 12.0f, routeY + 78.0f + static_cast<float>(line) * 18.0f,
							detailLines[line], smallScale * 0.78f, kText);
					}
				}
				PushText(rects, panelX + 44.0f, routeY + 170.0f,
					houseText("注意：未选中的缺陷会永久留在房屋模型与地契上。",
						"THE UNCHOSEN DEFECT PERMANENTLY REMAINS ON THE HOUSE AND DEED.",
						"未選択の欠陥は家の外観と権利書へ永久に残る。"),
					smallScale, kRangeBad);
			}
		}
		else {
			const float serviceY = (std::max)(228.0f, vh * 0.235f);
			const float serviceH = (std::min)(330.0f, vh * 0.34f);
			const float serviceX = panelX + 30.0f;
			const float serviceW = panelW - 60.0f;
			PushRect(rects, serviceX, serviceY, serviceW, serviceH,
				GameUiColor{ accent.r * 0.09f, accent.g * 0.09f, accent.b * 0.09f, 0.98f });
			PushRectOutline(rects, serviceX, serviceY, serviceW, serviceH, 4.0f, accent);
			PushItemThumbnail(rects, "greenfall_south_lane_halfhouse_deed",
				serviceX + 30.0f, serviceY + 34.0f, 126.0f, accent);
			const std::string kindName = house.kind == IsekaiSandboxHalfHouseKind::WarmRefuge
				? houseText("温暖避难所", "WARM REFUGE", "暖かな避難所")
				: house.kind == IsekaiSandboxHalfHouseKind::TrailVault
				? houseText("行路仓", "TRAIL VAULT", "街道倉庫")
				: houseText("漏雨工坊", "LEAKY WORKSHOP", "雨漏り工房");
			const std::string serviceDetail = house.kind == IsekaiSandboxHalfHouseKind::WarmRefuge
				? houseText("使用：玩家与同行同伴完全恢复；第一次共享火塘让尼娅羁绊 +1。",
					"USE: fully restore player and present companion; first shared fire grants Nia bond +1.",
					"使用：プレイヤーと同行者を全快。初回の共有炉でニア絆+1。")
				: house.kind == IsekaiSandboxHalfHouseKind::TrailVault
				? houseText("永久收益：干燥行路仓让背包账本增加 5kg 可携重量；检查不消耗资源。",
					"PERMANENT: the dry trail cache adds 5 kg carry capacity; checking costs nothing.",
					"恒久効果：乾いた街道倉庫で携行容量+5kg。点検は無料。")
				: houseText("使用：消耗 1 史莱姆胶与 1 怪物材料，制作 1 个拼补护符包。",
					"USE: spend 1 slime gel and 1 monster material to craft 1 Patchwork Ward Kit.",
					"使用：スライム液1個と怪物素材1個で応急護符キット1個を製作。");
			PushText(rects, serviceX + 184.0f, serviceY + 36.0f, kindName, uiScale, accent);
			const std::vector<std::string> serviceLines = WrapTextToWidth(
				serviceDetail, serviceW - 216.0f, smallScale, 4);
			for (size_t line = 0; line < serviceLines.size(); ++line) {
				PushText(rects, serviceX + 184.0f, serviceY + 84.0f + static_cast<float>(line) * 22.0f,
					serviceLines[line], smallScale, kText);
			}
			if (house.kind == IsekaiSandboxHalfHouseKind::LeakyWorkshop) {
				PushText(rects, serviceX + 184.0f, serviceY + 178.0f,
					houseText("现有：史莱姆胶 ", "OWNED: SLIME GEL ", "所持：スライム液 ") + std::to_string(house.slimeGel) +
						houseText(" · 怪物材料 ", " · MONSTER MATERIAL ", "・怪物素材 ") + std::to_string(house.monsterMaterials),
					smallScale, house.canUseService ? kRangeGood : kRangeBad);
			}
			PushRect(rects, serviceX + 184.0f, serviceY + serviceH - 70.0f,
				serviceW - 214.0f, 48.0f, house.canUseService ? GameUiColor{ accent.r, accent.g, accent.b, 0.30f } : kOption);
			PushTextCenteredInBox(rects, serviceX + 192.0f, serviceY + serviceH - 70.0f,
				serviceW - 230.0f, 48.0f,
				house.canUseService ? houseText("E · 使用房屋服务", "E · USE HOUSE SERVICE", "E・家の機能を使用")
					: houseText("材料不足", "MATERIALS MISSING", "素材不足"), smallScale, accent);
			const float ledgerY = serviceY + serviceH + 18.0f;
			PushRect(rects, serviceX, ledgerY, serviceW, panelY + panelH - ledgerY - 26.0f,
				GameUiColor{ 0.08f, 0.10f, 0.12f, 0.98f });
			PushText(rects, serviceX + 18.0f, ledgerY + 14.0f,
				houseText("产权账本", "PROPERTY LEDGER", "権利台帳"), smallScale, accent);
			PushText(rects, serviceX + 18.0f, ledgerY + 44.0f,
				houseText("维修次数 2/2 · 服务使用 ", "REPAIRS 2/2 · SERVICE USES ", "修理 2/2・使用回数 ") +
					std::to_string(house.serviceUses), smallScale, kText);
			PushText(rects, serviceX + 18.0f, ledgerY + 76.0f,
				houseText("未修部位永久保留；它既是代价，也是下一次回家时最醒目的笑话。",
					"THE UNREPAIRED PART REMAINS: A REAL COST AND THE FIRST JOKE YOU SEE ON RETURN.",
					"未修理部位は残る。代償であり、帰宅時に最初に見る冗談でもある。"),
				smallScale, kMutedText);
			PushText(rects, serviceX + 18.0f, ledgerY + 108.0f,
				houseText("地契维修印记", "DEED REPAIR SEALS", "権利書の修理印"), smallScale * 0.86f, accent);
			const float sealGap = 8.0f;
			const float sealW = (serviceW - 36.0f - sealGap * 2.0f) / 3.0f;
			for (int index = 0; index < 3; ++index) {
				const bool repaired = (house.repairMask & kBits[index]) != 0u;
				const GameUiColor color = repaired ? cardColors[index] : kRangeBad;
				const float x = serviceX + 18.0f + static_cast<float>(index) * (sealW + sealGap);
				PushRect(rects, x, ledgerY + 134.0f, sealW, 52.0f,
					GameUiColor{ color.r * 0.08f, color.g * 0.08f, color.b * 0.08f, 0.98f });
				PushRectOutline(rects, x, ledgerY + 134.0f, sealW, 52.0f, 1.0f, color);
				PushItemThumbnail(rects, kThumb[index], x + 6.0f, ledgerY + 140.0f, 40.0f, color);
				const std::string partName = index == 0 ? houseText("屋顶", "ROOF", "屋根")
					: index == 1 ? houseText("火塘", "HEARTH", "炉床") : houseText("门锁", "LOCK", "錠前");
				PushText(rects, x + 54.0f, ledgerY + 140.0f, partName, smallScale * 0.76f, color);
				PushText(rects, x + 54.0f, ledgerY + 160.0f,
					repaired ? houseText("已维护", "MAINTAINED", "整備済み")
						: houseText("建筑个性", "CHARACTER", "建築の個性"),
					smallScale * 0.68f, repaired ? kRangeGood : kRangeBad);
			}
		}
		return data;
	}
	if (mPanel == Panel::OriginTrouble) {
		const auto triageText = [&](const char* zh, const char* en, const char* ja) -> std::string {
			return mLanguage == GameUiLanguage::English ? std::string(en) :
				(mLanguage == GameUiLanguage::Japanese ? std::string(ja) : std::string(zh));
		};
		if (GetIsekaiSandboxPlayerRpgProfile().origin == IsekaiSandboxPlayerOriginKind::BeastClinicAssistant) {
			const IsekaiSandboxPlayerRpgProfile& profile = GetIsekaiSandboxPlayerRpgProfile();
			const IsekaiSandboxInventoryFeedback pack = BuildIsekaiSandboxInventoryFeedback(focus.currentLayer);
			const bool hasTreats = std::find(profile.startingItemIds.begin(), profile.startingItemIds.end(),
				"animal_treat_pouch") != profile.startingItemIds.end();
			const float panelW = (std::min)(920.0f, vw * 0.56f);
			const float panelX = vw - panelW - 28.0f;
			const float panelY = 26.0f;
			const float panelH = vh - 52.0f;
			const float uiScale = vw < 1200.0f ? 1.75f : 2.15f;
			const float smallScale = uiScale * 0.72f;
			const GameUiColor accent = { 0.30f, 0.88f, 0.68f, 1.0f };
			PushRect(rects, panelX + 7.0f, panelY + 8.0f, panelW, panelH, kPanelShadow);
			PushRect(rects, panelX, panelY, panelW, panelH, kPanel);
			PushRect(rects, panelX, panelY, 7.0f, panelH, accent);
			PushText(rects, panelX + 28.0f, panelY + 22.0f,
				triageText("兽人侦察员 · 维莎·苇步", "BEASTFOLK SCOUT · VESSA REEDSTEP", "獣人斥候・ヴェッサ・リードステップ"),
				uiScale, accent);
			const std::vector<std::string> quoteLines = WrapTextToWidth(
				triageText("“病人会咬人，猎人也会。好消息是只有一边愿意看你的病历。”",
					"'The patient bites. So do the hunters. Good news: only one side reads your chart.'",
					"「患者も狩人も噛みます。朗報は、カルテを読むのが片方だけということです」"),
				panelW - 56.0f, smallScale, 2);
			for (size_t line = 0; line < quoteLines.size(); ++line) {
				PushText(rects, panelX + 28.0f, panelY + 58.0f + static_cast<float>(line) * 20.0f,
					quoteLines[line], smallScale, kText);
			}

			struct ClinicCard {
				const char* zh; const char* en; const char* ja;
				const char* detailZh; const char* detailEn; const char* detailJa;
				GameUiColor color;
			};
			static const ClinicCard kCards[] = {
				{ "月角幼兽", "WOUNDED MOONHORN", "負傷した月角獣", "泥污伤口 · 害怕 · 仍会自己选择",
				  "Muddy wound · wary · chooses", "泥の傷・警戒中・自ら選ぶ", { 0.34f, 0.82f, 0.70f, 1.0f } },
				{ "急救库存", "CARE KIT ON HAND", "手持ちの救急用品", "草药与零食会真实消耗，不是摆设",
				  "Herbs and treats are spent", "薬草と餌は実際に消費", { 0.46f, 0.70f, 0.96f, 1.0f } },
				{ "逼近的猎人", "HUNTERS CLOSING", "接近する狩人", "选择后才计时 · 超时由维莎冒险救援",
				  "Starts on choice · Vessa rescues", "選択後に開始・時間切れは斥候が救助", { 0.96f, 0.44f, 0.30f, 1.0f } }
			};
			const float cardGap = 12.0f;
			const float cardTop = panelY + 126.0f;
			const float cardW = (panelW - 56.0f - cardGap * 2.0f) / 3.0f;
			const float cardH = (std::min)(230.0f, vh * 0.22f);
			for (int index = 0; index < 3; ++index) {
				const ClinicCard& card = kCards[index];
				const float x = panelX + 28.0f + static_cast<float>(index) * (cardW + cardGap);
				PushRect(rects, x, cardTop, cardW, cardH,
					GameUiColor{ card.color.r * 0.10f, card.color.g * 0.10f, card.color.b * 0.10f, 0.98f });
				PushRectOutline(rects, x, cardTop, cardW, cardH, 2.0f, card.color);
				const float artY = cardTop + 12.0f;
				const float artH = cardH * 0.47f;
				PushRect(rects, x + 12.0f, artY, cardW - 24.0f, artH - 18.0f,
					GameUiColor{ card.color.r, card.color.g, card.color.b, 0.16f });
				if (index == 0) {
					// The dossier silhouette mirrors the authored quadruped: body, head,
					// four grounded legs, tail, two horns and a wound wrap.
					const float cx = x + cardW * 0.50f;
					PushRect(rects, cx - 42.0f, artY + 34.0f, 82.0f, 35.0f, card.color);
					PushRect(rects, cx + 25.0f, artY + 18.0f, 39.0f, 35.0f, card.color);
					PushRect(rects, cx + 55.0f, artY + 40.0f, 28.0f, 17.0f,
						GameUiColor{ card.color.r * 0.76f, card.color.g * 0.76f, card.color.b * 0.76f, 1.0f });
					for (int leg = 0; leg < 4; ++leg) {
						PushRect(rects, cx - 31.0f + static_cast<float>(leg) * 22.0f,
							artY + 63.0f, 9.0f, 25.0f, GameUiColor{ 0.26f, 0.40f, 0.37f, 1.0f });
					}
					PushRect(rects, cx - 32.0f, artY + 59.0f, 12.0f, 18.0f,
						GameUiColor{ 0.88f, 0.84f, 0.70f, 1.0f });
					PushRect(rects, cx + 34.0f, artY + 7.0f, 6.0f, 17.0f, accent);
					PushRect(rects, cx + 51.0f, artY + 7.0f, 6.0f, 17.0f, accent);
					PushRect(rects, cx - 61.0f, artY + 36.0f, 24.0f, 8.0f, card.color);
				}
				else if (index == 1) {
					PushItemThumbnail(rects, "chewed_first_aid_roll", x + cardW * 0.23f - 29.0f,
						artY + 8.0f, 58.0f, card.color);
					PushItemThumbnail(rects, "animal_treat_pouch", x + cardW * 0.59f - 29.0f,
						artY + 8.0f, 58.0f, card.color);
					PushTextCenteredInBox(rects, x + 8.0f, artY + artH - 40.0f,
						cardW * 0.50f - 8.0f, 22.0f,
						triageText(("草药 " + std::to_string(pack.playerHerbs) + " / 2").c_str(),
							("HERBS " + std::to_string(pack.playerHerbs) + " / 2").c_str(),
							("薬草 " + std::to_string(pack.playerHerbs) + " / 2").c_str()), smallScale * 0.90f, kText);
					PushTextCenteredInBox(rects, x + cardW * 0.50f, artY + artH - 40.0f,
						cardW * 0.50f - 8.0f, 22.0f,
						hasTreats ? triageText("零食 1", "TREATS 1", "餌 1") : triageText("零食 0", "TREATS 0", "餌 0"),
						smallScale * 0.90f, hasTreats ? kText : kRangeBad);
				}
				else {
					for (int hunter = 0; hunter < 2; ++hunter) {
						const float hx = x + cardW * (hunter == 0 ? 0.37f : 0.64f);
						PushRect(rects, hx - 13.0f, artY + 27.0f, 26.0f, 27.0f,
							GameUiColor{ 0.68f, 0.20f, 0.15f, 1.0f });
						PushRect(rects, hx - 17.0f, artY + 54.0f, 34.0f, 34.0f,
							GameUiColor{ 0.36f, 0.16f, 0.13f, 1.0f });
						PushRect(rects, hx + 20.0f, artY + 30.0f, 5.0f, 58.0f, card.color);
					}
				}
				PushTextCenteredInBox(rects, x + 8.0f, cardTop + artH + 2.0f, cardW - 16.0f, 30.0f,
					triageText(card.zh, card.en, card.ja), uiScale * 0.82f, card.color);
				const std::vector<std::string> details = WrapTextToWidth(
					triageText(card.detailZh, card.detailEn, card.detailJa), cardW - 24.0f, smallScale, 2);
				for (size_t line = 0; line < details.size(); ++line) {
					PushTextCenteredInBox(rects, x + 12.0f,
						cardTop + artH + 36.0f + static_cast<float>(line) * 19.0f,
						cardW - 24.0f, 19.0f, details[line], smallScale, kMutedText);
				}
			}

			const std::vector<NoticeBoardOption> options = BuildOriginTroubleOptions();
			const float optionTop = (std::max)(410.0f, vh * 0.42f);
			const float optionH = (std::min)(82.0f, (vh - optionTop - 54.0f) / 4.0f);
			static const char* kNameZh[] = { "野外治疗", "赢得信任", "送回巢穴", "划定猎界" };
			static const char* kNameEn[] = { "FIELD TREATMENT", "EARN ITS TRUST", "RETURN TO THE DEN", "BROKER A HUNTING LINE" };
			static const char* kNameJa[] = { "野外治療", "信頼を得る", "巣へ帰す", "狩猟境界を交渉" };
			static const char* kDetailZh[] = {
				"210 秒 · 取净水 + 消耗 2 草药 · 关系 +2 / 信任 +1 / 猎压 -1",
				"270 秒 · 消耗零食并护送至围栏 · 永久同行 / 信任 +3 / 猎压 +1",
				"300 秒 · 拆套索、折返领路、送入巢 · 关系 +3 / 猎压 -2",
				"150 秒 · 诊断后与猎人谈判 · +8 金 / 安全通行 / 信任 -2 / 猎压 +2"
			};
			static const char* kDetailEn[] = {
				"210s · clean water + spend 2 herbs · Scout +2 / Trust +1 / Hunt -1",
				"270s · spend treats, escort to pen · lasting companion / Trust +3 / Hunt +1",
				"300s · cut snare, return, guide home · Scout +3 / Hunt -2",
				"150s · diagnose and bargain · +8 gold / passage / Trust -2 / Hunt +2"
			};
			static const char* kDetailJa[] = {
				"210秒・清水と薬草2個・斥候 +2／信頼 +1／狩圧 -1",
				"270秒・餌を消費して囲いへ護送・恒久同行／信頼 +3／狩圧 +1",
				"300秒・罠を切り、戻って巣へ誘導・斥候 +3／狩圧 -2",
				"150秒・診断後に交渉・+8金／通行／信頼 -2／狩圧 +2"
			};
			for (int index = 0; index < static_cast<int>(options.size()); ++index) {
				const float y = optionTop + static_cast<float>(index) * optionH;
				const bool selected = index == mSelectedIndex;
				const bool enabled = options[static_cast<size_t>(index)].enabled;
				const GameUiColor rowAccent = index == 0 ? GameUiColor{ 0.36f, 0.86f, 0.74f, 1.0f }
					: index == 1 ? GameUiColor{ 0.50f, 0.72f, 0.98f, 1.0f }
					: index == 2 ? GameUiColor{ 0.76f, 0.82f, 0.42f, 1.0f }
					: GameUiColor{ 0.96f, 0.50f, 0.32f, 1.0f };
				PushRect(rects, panelX + 28.0f, y, panelW - 56.0f, optionH - 8.0f,
					selected ? kOptionSelected : kOption);
				PushRectOutline(rects, panelX + 28.0f, y, panelW - 56.0f, optionH - 8.0f,
					selected ? 3.0f : 1.0f, enabled ? rowAccent : kRangeBad);
				PushRect(rects, panelX + 40.0f, y + 12.0f, 34.0f, optionH - 32.0f,
					GameUiColor{ rowAccent.r, rowAccent.g, rowAccent.b, selected ? 0.40f : 0.16f });
				PushTextCenteredInBox(rects, panelX + 40.0f, y + 12.0f, 34.0f, optionH - 32.0f,
					std::to_string(index + 1), smallScale, enabled ? rowAccent : kRangeBad);
				const char* name = mLanguage == GameUiLanguage::English ? kNameEn[index]
					: mLanguage == GameUiLanguage::Japanese ? kNameJa[index] : kNameZh[index];
				const char* detail = mLanguage == GameUiLanguage::English ? kDetailEn[index]
					: mLanguage == GameUiLanguage::Japanese ? kDetailJa[index] : kDetailZh[index];
				PushText(rects, panelX + 88.0f, y + 9.0f,
					FitTextToWidth(name, panelW - 132.0f, uiScale * 0.84f), uiScale * 0.84f,
					enabled ? rowAccent : kRangeBad);
				const std::vector<std::string> detailLines = WrapTextToWidth(
					detail, panelW - 132.0f, smallScale * 0.94f, 2);
				for (size_t line = 0; line < detailLines.size(); ++line) {
					PushText(rects, panelX + 88.0f, y + 36.0f + static_cast<float>(line) * 17.0f,
						detailLines[line], smallScale * 0.94f, enabled ? kText : kRangeBad);
				}
			}
			PushText(rects, panelX + 28.0f, panelY + panelH - 24.0f,
				triageText("鼠标/方向键比较 · E 承担后果 · ESC 先观察现场",
					"MOUSE / ARROWS COMPARE · E ACCEPT CONSEQUENCE · ESC INSPECT THE SCENE",
					"マウス／方向キーで比較・Eで決定・ESCで現場を確認"), smallScale, kMutedText);
			return data;
		}
		if (GetIsekaiSandboxPlayerRpgProfile().origin == IsekaiSandboxPlayerOriginKind::ArchaeologyDropout) {
			const float panelW = (std::min)(920.0f, vw * 0.56f);
			const float panelX = vw - panelW - 28.0f;
			const float panelY = 26.0f;
			const float panelH = vh - 52.0f;
			const float uiScale = vw < 1200.0f ? 1.75f : 2.15f;
			const float smallScale = uiScale * 0.72f;
			const GameUiColor accent = { 0.30f, 0.82f, 0.76f, 1.0f };
			PushRect(rects, panelX + 7.0f, panelY + 8.0f, panelW, panelH, kPanelShadow);
			PushRect(rects, panelX, panelY, panelW, panelH, kPanel);
			PushRect(rects, panelX, panelY, 7.0f, panelH, accent);
			PushText(rects, panelX + 28.0f, panelY + 22.0f,
				triageText("遗迹探索者 · 佩拉·石板", "RUINS SEEKER · PELLA SLATE", "遺跡探索者・ペラ・スレート"), uiScale, accent);
			const std::vector<std::string> quoteLines = WrapTextToWidth(
				triageText("“遗物把我列成夜班主管。你的笔记能读懂它，也能把班甩给更资深的倒霉蛋。”",
					"'The relic made me night supervisor. Read it—or assign the shift to a more senior victim.'",
					"「遺物に夜勤監督へ任命されました。読解するか、もっと偉い犠牲者へ回してください」"),
				panelW - 56.0f, smallScale, 2);
			for (size_t line = 0; line < quoteLines.size(); ++line) {
				PushText(rects, panelX + 28.0f, panelY + 58.0f + static_cast<float>(line) * 20.0f,
					quoteLines[line], smallScale, kText);
			}

			struct RelicEvidenceCard {
				const char* icon;
				const char* zh;
				const char* en;
				const char* ja;
				const char* detailZh;
				const char* detailEn;
				const char* detailJa;
				GameUiColor color;
			};
			static const RelicEvidenceCard kEvidence[] = {
				{ "[]", "倒塌名册石", "FALLEN DUTY ROSTER", "倒れた当直名簿", "安全边缘附近 · 可核对或伪造", "Near safe edge · copy or forge", "安全域付近・照合か偽造", { 0.38f, 0.76f, 0.94f, 1.0f } },
				{ "^", "中央维护祭坛", "MAINTENANCE ALTAR", "中央保守祭壇", "深入敌压 · 诚实翻译所需", "Inside hostile pressure · truth", "敵圧内部・誠実な翻訳用", { 0.54f, 0.88f, 0.58f, 1.0f } },
				{ "#", "守卫封印箱", "GUARDED SEAL CHEST", "守衛付き封印箱", "必须先击败真实守卫 · 全勤所需", "Defeat real guard · full shift", "実際の守衛撃破・全勤用", { 0.94f, 0.58f, 0.32f, 1.0f } }
			};
			const float cardGap = 12.0f;
			const float cardTop = panelY + 126.0f;
			const float cardW = (panelW - 56.0f - cardGap * 2.0f) / 3.0f;
			const float cardH = (std::min)(230.0f, vh * 0.22f);
			for (int index = 0; index < 3; ++index) {
				const RelicEvidenceCard& card = kEvidence[index];
				const float x = panelX + 28.0f + static_cast<float>(index) * (cardW + cardGap);
				PushRect(rects, x, cardTop, cardW, cardH,
					GameUiColor{ card.color.r * 0.10f, card.color.g * 0.10f, card.color.b * 0.10f, 0.98f });
				PushRectOutline(rects, x, cardTop, cardW, cardH, 2.0f, card.color);
				const float artH = cardH * 0.47f;
				PushRect(rects, x + 12.0f, cardTop + 12.0f, cardW - 24.0f, artH - 18.0f,
					GameUiColor{ card.color.r, card.color.g, card.color.b, 0.18f });
				if (index == 0) {
					if (!PushItemThumbnail(rects, "sealed_relic_fragment", x + cardW * 0.5f - 31.0f,
						cardTop + 15.0f, 62.0f, card.color)) {
						PushTextCenteredInBox(rects, x + 12.0f, cardTop + 12.0f, cardW - 24.0f,
							artH - 18.0f, card.icon, uiScale * 1.8f, card.color);
					}
				}
				else {
					PushTextCenteredInBox(rects, x + 12.0f, cardTop + 12.0f, cardW - 24.0f,
						artH - 18.0f, card.icon, uiScale * 2.0f, card.color);
				}
				PushTextCenteredInBox(rects, x + 8.0f, cardTop + artH + 7.0f, cardW - 16.0f, 28.0f,
					triageText(card.zh, card.en, card.ja), uiScale * 0.82f, card.color);
				const std::vector<std::string> lines = WrapTextToWidth(
					triageText(card.detailZh, card.detailEn, card.detailJa), cardW - 24.0f, smallScale, 2);
				for (size_t line = 0; line < lines.size(); ++line) {
					PushTextCenteredInBox(rects, x + 12.0f,
						cardTop + artH + 40.0f + static_cast<float>(line) * 19.0f,
						cardW - 24.0f, 19.0f, lines[line], smallScale, kMutedText);
				}
			}

			const std::vector<NoticeBoardOption> options = BuildOriginTroubleOptions();
			const float optionTop = (std::max)(410.0f, vh * 0.42f);
			const float optionH = (std::min)(82.0f, (vh - optionTop - 54.0f) / 4.0f);
			static const char* kNameZh[] = { "诚实翻译", "伪造交接", "上交遗物", "亲自打卡" };
			static const char* kNameEn[] = { "TRANSLATE HONESTLY", "FORGE THE HANDOVER", "SURRENDER THE RELIC", "CLOCK IN PERSONALLY" };
			static const char* kNameJa[] = { "誠実に翻訳", "引継ぎを偽造", "遺物を提出", "自分で出勤" };
			static const char* kDetailZh[] = {
				"240 秒 · 名册 + 祭坛 · 学者 +2 / 压力 -1 · 古代语凭证",
				"120 秒 · 只改名册 · 学者 -2 / 压力 +1 · 风险最低但留下伪造",
				"立即安全退出 · 永久交出封印遗物 · 学者 +1 / 压力 -1",
				"300 秒 · 三项全核验 + 击败守卫 · 学者 +3 / 压力 -2 · 最高成长"
			};
			static const char* kDetailEn[] = {
				"240s · roster + altar · seeker +2 / pressure -1 · lore record",
				"120s · roster only · seeker -2 / pressure +1 · safer, remembered forgery",
				"Immediate safe exit · permanently surrender relic · seeker +1 / pressure -1",
				"300s · all 3 + real guard defeat · seeker +3 / pressure -2 · best growth"
			};
			static const char* kDetailJa[] = {
				"240秒・名簿＋祭壇・探索者 +2／圧力 -1・古語記録",
				"120秒・名簿のみ・探索者 -2／圧力 +1・安全だが偽造が残る",
				"即時安全撤退・封印遺物を永久提出・探索者 +1／圧力 -1",
				"300秒・三項＋実守衛撃破・探索者 +3／圧力 -2・最大成長"
			};
			static const GameUiColor kRouteColors[] = {
				{ 0.36f, 0.80f, 0.94f, 1.0f }, { 0.86f, 0.52f, 0.92f, 1.0f },
				{ 0.92f, 0.72f, 0.34f, 1.0f }, { 0.42f, 0.90f, 0.62f, 1.0f }
			};
			for (int index = 0; index < static_cast<int>(options.size()); ++index) {
				const float y = optionTop + static_cast<float>(index) * optionH;
				const bool selected = index == mSelectedIndex;
				const GameUiColor rowAccent = kRouteColors[index];
				PushRect(rects, panelX + 28.0f, y, panelW - 56.0f, optionH - 8.0f,
					selected ? kOptionSelected : GameUiColor{ rowAccent.r * 0.09f, rowAccent.g * 0.09f, rowAccent.b * 0.09f, 0.98f });
				PushRectOutline(rects, panelX + 28.0f, y, panelW - 56.0f, optionH - 8.0f,
					selected ? 3.0f : 1.0f, rowAccent);
				PushRect(rects, panelX + 40.0f, y + 12.0f, 34.0f, optionH - 32.0f,
					GameUiColor{ rowAccent.r, rowAccent.g, rowAccent.b, selected ? 0.42f : 0.18f });
				PushTextCenteredInBox(rects, panelX + 40.0f, y + 12.0f, 34.0f, optionH - 32.0f,
					std::to_string(index + 1), smallScale, rowAccent);
				const char* name = mLanguage == GameUiLanguage::English ? kNameEn[index] :
					(mLanguage == GameUiLanguage::Japanese ? kNameJa[index] : kNameZh[index]);
				const char* detail = mLanguage == GameUiLanguage::English ? kDetailEn[index] :
					(mLanguage == GameUiLanguage::Japanese ? kDetailJa[index] : kDetailZh[index]);
				PushText(rects, panelX + 88.0f, y + 9.0f,
					FitTextToWidth(name, panelW - 132.0f, uiScale * 0.84f), uiScale * 0.84f, rowAccent);
				const float detailScale = smallScale * (mLanguage == GameUiLanguage::English ? 0.88f : 1.0f);
				const std::vector<std::string> detailLines = WrapTextToWidth(
					detail, panelW - 132.0f, detailScale, 2);
				for (size_t line = 0; line < detailLines.size(); ++line) {
					PushText(rects, panelX + 88.0f,
						y + 35.0f + static_cast<float>(line) * 17.0f,
						detailLines[line], detailScale, kText);
				}
			}
			PushText(rects, panelX + 28.0f, panelY + panelH - 24.0f,
				triageText("鼠标/方向键比较 · E 承担后果 · ESC 先去看看遗迹",
					"MOUSE / ARROWS COMPARE · E ACCEPT CONSEQUENCE · ESC INSPECT THE RUINS",
					"マウス／方向キーで比較・Eで決定・ESCで遺跡を先に見る"), smallScale, kMutedText);
			return data;
		}
		const float panelW = (std::min)(880.0f, vw * 0.54f);
		const float panelX = vw - panelW - 28.0f;
		const float panelY = 26.0f;
		const float panelH = vh - 52.0f;
		const float uiScale = vw < 1200.0f ? 1.75f : 2.15f;
		const float smallScale = uiScale * 0.72f;
		const GameUiColor accent = { 0.72f, 0.48f, 0.96f, 1.0f };
		PushRect(rects, panelX + 7.0f, panelY + 8.0f, panelW, panelH, kPanelShadow);
		PushRect(rects, panelX, panelY, panelW, panelH, kPanel);
		PushRect(rects, panelX, panelY, 7.0f, panelH, accent);
		PushText(rects, panelX + 28.0f, panelY + 22.0f,
			triageText("仪式文书 · 莉莎", "RITUAL CLERK · LISA", "儀式書記・リサ"), uiScale, accent);
		const std::vector<std::string> clerkQuoteLines = WrapTextToWidth(
			triageText("“好消息：三份委托都盖了你的章。坏消息：章也是刚才召唤你时一起掉下来的。”",
				"'Good news: all three petitions bear your seal. Bad news: the seal fell out of your summoning circle.'",
				"「朗報です。三件ともあなたの印付き。悲報は、その印が召喚陣から一緒に落ちてきたことです」"),
			panelW - 56.0f, smallScale, 2);
		for (size_t line = 0; line < clerkQuoteLines.size(); ++line) {
			PushText(rects, panelX + 28.0f, panelY + 58.0f + static_cast<float>(line) * 20.0f,
				clerkQuoteLines[line], smallScale, kText);
		}

		struct PetitionCard {
			const char* icon;
			const char* zh;
			const char* en;
			const char* ja;
			const char* detailZh;
			const char* detailEn;
			const char* detailJa;
			GameUiColor color;
		};
		static const PetitionCard kPetitions[] = {
			{ "~", "水井停摆", "DRY WELL", "井戸停止",
			  "饮水与工坊先受影响", "Water/workshops fail first", "飲水と工房が先に止まる", { 0.34f, 0.72f, 0.94f, 1.0f } },
			{ "#", "北门缺岗", "OPEN NORTH GATE", "北門欠員",
			  "巡逻安全会继续下降", "Patrol safety keeps falling", "巡回の安全が下がり続ける", { 0.94f, 0.48f, 0.34f, 1.0f } },
			{ "$", "粮摊要断货", "EMPTY GRAIN STALL", "穀物不足",
			  "价格与供给会先波动", "Prices and supply move first", "価格と供給が先に揺れる", { 0.88f, 0.72f, 0.30f, 1.0f } }
		};
		const float cardGap = 12.0f;
		const float cardTop = panelY + 126.0f;
		const float cardW = (panelW - 56.0f - cardGap * 2.0f) / 3.0f;
		const float cardH = (std::min)(230.0f, vh * 0.22f);
		for (int index = 0; index < 3; ++index) {
			const PetitionCard& card = kPetitions[index];
			const float x = panelX + 28.0f + static_cast<float>(index) * (cardW + cardGap);
			PushRect(rects, x, cardTop, cardW, cardH,
				GameUiColor{ card.color.r * 0.10f, card.color.g * 0.10f, card.color.b * 0.10f, 0.98f });
			PushRectOutline(rects, x, cardTop, cardW, cardH, 2.0f, card.color);
			const float artH = cardH * 0.47f;
			PushRect(rects, x + 12.0f, cardTop + 12.0f, cardW - 24.0f, artH - 18.0f,
				GameUiColor{ card.color.r, card.color.g, card.color.b, 0.20f });
			// Code-native illustrated dossier: a distinct symbol, scene strip and
			// colored urgency bar make each request recognizable before reading it.
			PushRect(rects, x + cardW * 0.18f, cardTop + artH * 0.56f,
				cardW * 0.64f, 7.0f, GameUiColor{ card.color.r, card.color.g, card.color.b, 0.72f });
			PushTextCenteredInBox(rects, x + 12.0f, cardTop + 12.0f,
				cardW - 24.0f, artH - 18.0f, card.icon, uiScale * 2.1f, card.color);
			PushTextCenteredInBox(rects, x + 8.0f, cardTop + artH + 2.0f, cardW - 16.0f, 30.0f,
				triageText(card.zh, card.en, card.ja), uiScale * 0.86f, card.color);
			const std::vector<std::string> lines = WrapTextToWidth(
				triageText(card.detailZh, card.detailEn, card.detailJa), cardW - 24.0f, smallScale, 2);
			for (size_t line = 0; line < lines.size(); ++line) {
				PushTextCenteredInBox(rects, x + 12.0f,
					cardTop + artH + 36.0f + static_cast<float>(line) * 19.0f,
					cardW - 24.0f, 19.0f, lines[line], smallScale, kMutedText);
			}
		}

		const std::vector<NoticeBoardOption> options = BuildOriginTroubleOptions();
		const float optionTop = (std::max)(410.0f, vh * 0.42f);
		const float optionH = (std::min)(78.0f, (vh - optionTop - 54.0f) / 5.0f);
		static const char* kNameZh[] = { "先救水井", "先补北门", "先保市场", "自费联合跑一圈", "大声辞职" };
		static const char* kNameEn[] = { "WELL FIRST", "NORTH WATCH FIRST", "MARKET FIRST", "FUND A JOINT ROUND", "RESIGN LOUDLY" };
		static const char* kNameJa[] = { "井戸を優先", "北門を優先", "市場を優先", "自費で合同巡回", "大声で辞任" };
		static const char* kDetailZh[] = {
			"立刻去找水井管理员 · 水井 +2，守备/市场 -1",
			"立刻去找北门守卫 · 守备 +2，水井/市场 -1",
			"立刻去找粮食商人 · 市场 +2，水井/守备 -1",
			"花 4 金币，180 秒内走遍三处 · 三方 +1，经验更多",
			"立即结束麻烦 · 三方 -1，但至少没人再等你的邮件"
		};
		static const char* kDetailEn[] = {
			"Visit the wellkeeper now · Well +2, Watch/Market -1",
			"Visit the north gate guard · Watch +2, Well/Market -1",
			"Visit the grain merchant · Market +2, Well/Watch -1",
			"Spend 4 gold; visit all 3 in 180s · All +1 · bonus XP",
			"End it now · Everyone -1, but nobody waits for your email"
		};
		static const char* kDetailJa[] = {
			"井戸番へ急ぐ・井戸 +2、守備／市場 -1",
			"北門守衛へ急ぐ・守備 +2、井戸／市場 -1",
			"穀物商人へ急ぐ・市場 +2、井戸／守備 -1",
			"4金を払い180秒以内に三か所へ・全員 +1、経験値増",
			"今すぐ終了・全員 -1、少なくとも返信待ちは消える"
		};
		for (int index = 0; index < static_cast<int>(options.size()); ++index) {
			const float y = optionTop + static_cast<float>(index) * optionH;
			const bool selected = index == mSelectedIndex;
			const GameUiColor rowColor = options[static_cast<size_t>(index)].enabled ? kText : kMutedText;
			PushRect(rects, panelX + 28.0f, y, panelW - 56.0f, optionH - 8.0f,
				selected ? kOptionSelected : kOption);
			PushRectOutline(rects, panelX + 28.0f, y, panelW - 56.0f, optionH - 8.0f,
				selected ? 3.0f : 1.0f, selected ? accent : GameUiColor{ 0.34f, 0.38f, 0.42f, 0.82f });
			PushRect(rects, panelX + 40.0f, y + 12.0f, 34.0f, optionH - 32.0f,
				GameUiColor{ accent.r, accent.g, accent.b, selected ? 0.38f : 0.16f });
			PushTextCenteredInBox(rects, panelX + 40.0f, y + 12.0f, 34.0f, optionH - 32.0f,
				std::to_string(index + 1), smallScale, selected ? accent : rowColor);
			const char* name = mLanguage == GameUiLanguage::English ? kNameEn[index] :
				(mLanguage == GameUiLanguage::Japanese ? kNameJa[index] : kNameZh[index]);
			const char* detail = mLanguage == GameUiLanguage::English ? kDetailEn[index] :
				(mLanguage == GameUiLanguage::Japanese ? kDetailJa[index] : kDetailZh[index]);
			PushText(rects, panelX + 88.0f, y + 9.0f,
				FitTextToWidth(name, panelW - 132.0f, uiScale * 0.84f), uiScale * 0.84f,
				selected ? accent : rowColor);
			PushText(rects, panelX + 88.0f, y + 36.0f,
				FitTextToWidth(detail, panelW - 132.0f, smallScale), smallScale, rowColor);
		}
		PushText(rects, panelX + 28.0f, panelY + panelH - 24.0f,
			triageText("鼠标/方向键选择 · E 确认 · ESC 暂时离开",
				"MOUSE / ARROWS TO CHOOSE · E CONFIRM · ESC LEAVE FOR NOW",
				"マウス／方向キーで選択・Eで決定・ESCで保留"), smallScale, kMutedText);
		return data;
	}
	const auto questStatusText = [&](const IsekaiSandboxQuestEntryFeedback& entry) {
		if (entry.completed) return runtimeText("DONE");
		if (entry.readyToTurnIn || entry.readyToReport) return runtimeText("TURN IN");
		if (entry.accepted || entry.active) return runtimeText("ACTIVE");
		return runtimeText("AVAILABLE");
	};
	const auto questObjectiveText = [&](const IsekaiSandboxQuestEntryFeedback& entry) {
		if (entry.questId == "greenfall_herb_supply_request") {
			if (entry.completed) return Localize(GameUiTextId::QuestObjectiveHerbCompleted);
			if (entry.readyToTurnIn) return Localize(GameUiTextId::QuestObjectiveHerbReturn);
			if (entry.accepted) return Localize(GameUiTextId::QuestObjectiveHerbGather);
			if (entry.playerHerbs > 0) return Localize(GameUiTextId::QuestObjectiveHerbAcceptStored);
			return Localize(GameUiTextId::QuestObjectiveHerbAvailable);
		}
		if (entry.questId == "old_ruins_relic_report") {
			if (entry.completed) return Localize(GameUiTextId::QuestObjectiveRuinsCompleted);
			if (entry.readyToReport) return Localize(GameUiTextId::QuestObjectiveRuinsReturn);
			if (!entry.accepted) return Localize(GameUiTextId::QuestObjectiveRuinsAccept);
			if (entry.boardText.find("OPEN SEALED CHEST") != std::string::npos) {
				return Localize(GameUiTextId::QuestObjectiveRuinsOpenChest);
			}
			if (entry.boardText.find("DEFEAT THE SCOUT") != std::string::npos) {
				return Localize(GameUiTextId::QuestObjectiveRuinsDefeatScout);
			}
			return Localize(GameUiTextId::QuestObjectiveRuinsTravel);
		}
		if (entry.questId == "wild_forest_bandit_hunt") {
			if (entry.completed) return Localize(GameUiTextId::QuestObjectiveHuntCompleted);
			if (entry.readyToReport) return Localize(GameUiTextId::QuestObjectiveHuntReturn);
			if (entry.accepted) return Localize(GameUiTextId::QuestObjectiveHuntDefeat);
			return Localize(GameUiTextId::QuestObjectiveHuntAccept);
		}
		return displayRuntimeText(entry.objectiveText.empty() ? entry.feedbackText : entry.objectiveText);
	};
	const auto questInventoryText = [&](const IsekaiSandboxQuestEntryFeedback& entry) {
		if (entry.questId == "greenfall_herb_supply_request") {
			return Localize(GameUiTextId::QuestDetailHerbs) + ": " +
				std::to_string(entry.playerHerbs) + "/" + std::to_string(entry.requiredHerbs);
		}
		if (entry.questId == "old_ruins_relic_report") {
			return Localize(GameUiTextId::QuestDetailRelicShards) + ": " +
				std::to_string(entry.relicShardCount);
		}
		if (entry.questId == "wild_forest_bandit_hunt") {
			return Localize(GameUiTextId::QuestDetailBanditsDefeated) + ": " +
				std::to_string((std::max)(0, entry.primaryProgressCurrent)) + "/" +
				std::to_string((std::max)(0, entry.primaryProgressRequired));
		}
		return displayRuntimeText(entry.inventoryLine);
	};
	const auto questRewardText = [&](const IsekaiSandboxQuestEntryFeedback& entry) {
		const GameUiTextId rewardState = entry.completed
			? GameUiTextId::QuestRewardClaimed
			: (entry.readyToTurnIn || entry.readyToReport)
			? GameUiTextId::QuestRewardReady
			: GameUiTextId::QuestRewardPreview;
		if (entry.questId == "greenfall_first_steps" && !entry.rewardLine.empty()) {
			return displayRuntimeText(entry.rewardLine);
		}
		if (entry.rewardGold > 0 || entry.reputationDelta != 0) {
			return Localize(rewardState) + ": +" + std::to_string(entry.rewardGold) + " " +
				Localize(GameUiTextId::CurrencyGold) + " | +" +
				std::to_string(entry.reputationDelta) + " " + Localize(GameUiTextId::Reputation);
		}
		return displayRuntimeText(entry.rewardLine.empty() ? entry.feedbackText : entry.rewardLine);
	};
	const auto questHudInventoryText = [&](const IsekaiSandboxQuestHudFeedback& entry) {
		if (entry.questId == "greenfall_herb_supply_request" ||
			entry.questId == "greenfall_local_requests") {
			return Localize(GameUiTextId::QuestDetailHerbs) + ": " +
				std::to_string(entry.playerHerbs) + "/" + std::to_string(entry.requiredHerbs);
		}
		if (entry.questId == "old_ruins_relic_report") {
			return Localize(GameUiTextId::QuestDetailRelicShards) + ": " +
				std::to_string((std::max)(0, entry.primaryProgressCurrent));
		}
		if (entry.questId == "wild_forest_bandit_hunt") {
			return Localize(GameUiTextId::QuestDetailBanditsDefeated) + ": " +
				std::to_string((std::max)(0, entry.primaryProgressCurrent)) + "/" +
				std::to_string((std::max)(0, entry.primaryProgressRequired));
		}
		return displayRuntimeText(entry.inventoryLine);
	};
	const auto questHudRewardText = [&](const IsekaiSandboxQuestHudFeedback& entry) {
		const bool rewardReady = entry.status.find("ready_to_") != std::string::npos;
		const GameUiTextId rewardState = entry.completed
			? GameUiTextId::QuestRewardClaimed
			: rewardReady ? GameUiTextId::QuestRewardReady : GameUiTextId::QuestRewardPreview;
		if (entry.questId == "greenfall_first_steps" && !entry.rewardLine.empty()) {
			return displayRuntimeText(entry.rewardLine);
		}
		if (entry.rewardGold > 0 || entry.reputationDelta != 0) {
			return Localize(rewardState) + ": +" + std::to_string(entry.rewardGold) + " " +
				Localize(GameUiTextId::CurrencyGold) + " | +" +
				std::to_string(entry.reputationDelta) + " " + Localize(GameUiTextId::Reputation);
		}
		return displayRuntimeText(entry.rewardLine.empty() ? entry.feedbackText : entry.rewardLine);
	};
	const auto boardSummaryText = [&](const IsekaiSandboxQuestBoardFeedback& visibleBoard) {
		if (visibleBoard.boardId == "greenfall_notice_board") {
			const IsekaiSandboxQuestEntryFeedback* prologue =
				FindQuestEntry(visibleBoard, "greenfall_first_steps");
			const IsekaiSandboxQuestEntryFeedback* herb =
				FindQuestEntry(visibleBoard, "greenfall_herb_supply_request");
			const IsekaiSandboxQuestEntryFeedback* ruins =
				FindQuestEntry(visibleBoard, "old_ruins_relic_report");
			const IsekaiSandboxQuestEntryFeedback* hunt =
				FindQuestEntry(visibleBoard, "wild_forest_bandit_hunt");
			std::vector<std::string> parts;
			if (prologue) {
				parts.push_back(displayRuntimeText(prologue->questName) + " " + questStatusText(*prologue));
			}
			if (herb) parts.push_back(runtimeText("HERB") + " " + questStatusText(*herb));
			if (ruins) parts.push_back(runtimeText("OLD RUINS") + " " + questStatusText(*ruins));
			// The prologue board teaches one authored journey. Keep later guild work out of
			// its attention budget until the first invoice has actually been filed.
			if (prologue && !prologue->completed) {
				std::string text;
				for (size_t index = 0; index < parts.size(); ++index) {
					if (index > 0) text += " | ";
					text += parts[index];
				}
				return text;
			}
			if (hunt) parts.push_back(runtimeText("HUNT") + " " + questStatusText(*hunt));
			const size_t knownCount = (prologue ? 1u : 0u) + (herb ? 1u : 0u) +
				(ruins ? 1u : 0u) + (hunt ? 1u : 0u);
			if (visibleBoard.entries.size() > knownCount) {
				parts.push_back(runtimeText("GUILD") + " " +
					std::to_string(visibleBoard.entries.size() - knownCount) + " " + runtimeText("REGIONAL"));
			}
			std::string text;
			for (size_t index = 0; index < parts.size(); ++index) {
				if (index > 0) text += " | ";
				text += parts[index];
			}
			return text.empty() ? runtimeText("LOCAL WORK IS POSTED HERE.") : text;
		}
		if (!visibleBoard.summaryLine.empty()) {
			return displayRuntimeText(visibleBoard.boardTitle) + ": " +
				std::to_string(visibleBoard.entries.size()) + " " + runtimeText("ACTIVE REGIONAL REQUESTS");
		}
		return runtimeText("LOCAL WORK IS POSTED HERE.");
	};
	const auto townHerbStockText = [&](const IsekaiSandboxTownStateFeedback& visibleTown) {
		std::string text = runtimeText("HERB STOCK") + ": " + std::to_string(visibleTown.runtimeHerbStock);
		if (visibleTown.deliveredHerbStockDelta > 0) {
			text += " (+" + std::to_string(visibleTown.deliveredHerbStockDelta) + ")";
		}
		return text;
	};
	const auto townPressureText = [&](const IsekaiSandboxTownStateFeedback& visibleTown) {
		char pressure[160] = {};
		std::snprintf(
			pressure,
			sizeof(pressure),
			"%s %.2f -> %.2f | %s %.2f -> %.2f",
			runtimeText("GATHER").c_str(),
			visibleTown.baseGatheringPressure,
			visibleTown.runtimeGatheringPressure,
			runtimeText("MONSTER").c_str(),
			visibleTown.baseMonsterHuntPressure,
			visibleTown.runtimeMonsterHuntPressure);
		return std::string(pressure);
	};
	const auto replaceToken = [](std::string text, const std::string& token, const std::string& replacement) {
		const size_t position = text.find(token);
		if (position != std::string::npos) text.replace(position, token.size(), replacement);
		return text;
	};
	const auto interactionPrompt = [&](std::string text) {
		const std::string key = bindingKey(EcsInputBindingId::Interact, "E");
		if (!text.empty() && text.front() == '[') {
			const size_t close = text.find(']');
			if (close != std::string::npos) text.replace(1, close - 1, key);
			return text;
		}
		return "[" + key + "] " + text;
	};
	float rightHudStackY = 26.0f;
	const bool strategicMapOpen = mPanel == Panel::StrategicMap;
	const OverworldMarkerLod markerLod = ResolveOverworldMarkerLod(focus.overworldCameraDistance);
	const float overworldUiScale = ResolutionUiScale(vh);
	const auto mapNodeVisible = [&](const GameUiOverworldNodeLabel& label) {
		return !strategicMapOpen || mMapFilters[1u + static_cast<size_t>(label.kind)];
	};
	const auto mapPartyVisible = [&](const GameUiOverworldPartyLabel& label) {
		return OverworldPartyVisibleAtLod(label, markerLod) &&
			(!strategicMapOpen || label.isPlayerParty ||
				mMapFilters[6u + static_cast<size_t>(label.relation)]);
	};
	const bool mapIntelVisible = markerLod != OverworldMarkerLod::Far &&
		(!strategicMapOpen || mMapFilters[9]);
	const std::vector<OverworldNodeDisplayGroup> nodeGroups = BuildOverworldNodeDisplayGroups(
		overworldNodeLabels, markerLod, overworldUiScale, strategicMapOpen ? &mMapFilters : nullptr);
	const GameUiOverworldRegionLabel* selectedRegionLabel = nullptr;
	const GameUiOverworldNodeLabel* expandedNodeLabel = nullptr;
	const OverworldNodeDisplayGroup* selectedNodeCluster = nullptr;
	const GameUiOverworldPartyLabel* expandedPartyLabel = nullptr;
	const GameUiOverworldIntelHint* selectedIntelHint = nullptr;
	float expandedDistanceSq = (std::numeric_limits<float>::max)();
	if (!strategicMapOpen && focus.mousePositionValid && std::isfinite(focus.mouseX) && std::isfinite(focus.mouseY)) {
		const auto considerHover = [&](float x, float y, float radius,
			const GameUiOverworldNodeLabel* node, const GameUiOverworldPartyLabel* party) {
			const float dx = focus.mouseX - x;
			const float dy = focus.mouseY - y;
			const float distanceSq = dx * dx + dy * dy;
			if (distanceSq <= radius * radius && distanceSq < expandedDistanceSq) {
				expandedDistanceSq = distanceSq;
				expandedNodeLabel = node;
				expandedPartyLabel = party;
			}
		};
		const float nodeRadius = vw < 1000.0f ? 42.0f : 54.0f;
		for (const OverworldNodeDisplayGroup& group : nodeGroups) {
			if (!group.representative || group.IsCluster()) continue;
			considerHover(group.screenX, group.screenY, nodeRadius, group.representative, nullptr);
		}
		const float partyLabelOffset = vw < 1000.0f ? 24.0f : 32.0f;
		const float partyLabelRadius = vw < 1000.0f ? 46.0f : 58.0f;
		const float partyMarkerRadius = vw < 1000.0f ? 24.0f : 32.0f;
		if (OverworldPartyDetailAvailableAtLod(markerLod) ||
			std::any_of(overworldPartyLabels.begin(), overworldPartyLabels.end(),
				[](const GameUiOverworldPartyLabel& label) { return label.objectiveTracked; })) {
			for (const GameUiOverworldPartyLabel& label : overworldPartyLabels) {
				if (!mapPartyVisible(label) ||
					(!OverworldPartyDetailAvailableAtLod(markerLod) && !label.objectiveTracked)) continue;
				considerHover(label.screenX, label.screenY - partyLabelOffset,
					partyLabelRadius, nullptr, &label);
				considerHover(label.screenX, label.screenY, partyMarkerRadius, nullptr, &label);
			}
		}
	}
	else if (strategicMapOpen) {
		if (mMapSelectionKind == MapSelectionKind::Region && mMapFilters[0]) {
			for (const GameUiOverworldRegionLabel& label : overworldRegionLabels) {
				if (label.regionId == mMapSelectedNumericId) {
					selectedRegionLabel = &label;
					break;
				}
			}
		}
		else if (mMapSelectionKind == MapSelectionKind::Node) {
			for (const OverworldNodeDisplayGroup& group : nodeGroups) {
				if (!group.IsCluster() && group.representative && group.stableId == mMapSelectedNumericId) {
					expandedNodeLabel = group.representative;
					break;
				}
			}
		}
		else if (mMapSelectionKind == MapSelectionKind::NodeCluster) {
			for (const OverworldNodeDisplayGroup& group : nodeGroups) {
				if (group.IsCluster() && group.stableId == mMapSelectedNumericId) {
					selectedNodeCluster = &group;
					break;
				}
			}
		}
		else if (mMapSelectionKind == MapSelectionKind::Party) {
			for (const GameUiOverworldPartyLabel& label : overworldPartyLabels) {
				if (mapPartyVisible(label) && label.partyId == mMapSelectedNumericId &&
					(OverworldPartyDetailAvailableAtLod(markerLod) || label.objectiveTracked)) {
					expandedPartyLabel = &label;
					break;
				}
			}
		}
		else if (mMapSelectionKind == MapSelectionKind::Intel && mapIntelVisible) {
			for (const GameUiOverworldIntelHint& hint : overworldIntelHints) {
				if (hint.stableId == mMapSelectedStableId) {
					selectedIntelHint = &hint;
					break;
				}
			}
		}
	}

	if (focus.isekaiActive && !overworldLayer && combat.valid && combat.playerRecentlyHit) {
		PushRect(rects, 0.0f, 0.0f, vw, vh, kPlayerHitTint);
	}

	if (focus.isekaiActive && mapIntelVisible && !overworldIntelHints.empty()) {
		const float hintScale = vw < 1000.0f ? 1.5f : 2.0f;
		for (const GameUiOverworldIntelHint& hint : overworldIntelHints) {
			if (!std::isfinite(hint.screenX) ||
				!std::isfinite(hint.screenY) ||
				!std::isfinite(hint.radiusPixels) ||
				!std::isfinite(hint.ageSeconds) ||
				hint.label.empty()) {
				continue;
			}
			const float visibility = Clamp01(1.0f - hint.ageSeconds / 3.0f);
			if (visibility <= 0.001f) {
				continue;
			}
			const float radius = (std::max)(22.0f, (std::min)(hint.radiusPixels, 58.0f));
			const float x = hint.screenX - radius;
			const float y = hint.screenY - radius;
			const float diameter = radius * 2.0f;
			const float confidence = Clamp01(hint.confidence);
			const GameUiColor edge = {
				hint.color.r,
				hint.color.g,
				hint.color.b,
				(0.42f + confidence * 0.34f) * visibility
			};
			const float dash = diameter * 0.30f;
			PushRect(rects, x, y, dash, 3.0f, edge);
			PushRect(rects, x + diameter - dash, y, dash, 3.0f, edge);
			PushRect(rects, x, y + diameter - 3.0f, dash, 3.0f, edge);
			PushRect(rects, x + diameter - dash, y + diameter - 3.0f, dash, 3.0f, edge);
			PushRect(rects, x, y, 3.0f, dash, edge);
			PushRect(rects, x, y + diameter - dash, 3.0f, dash, edge);
			PushRect(rects, x + diameter - 3.0f, y, 3.0f, dash, edge);
			PushRect(rects, x + diameter - 3.0f, y + diameter - dash, 3.0f, dash, edge);
			PushRect(rects, hint.screenX - 8.0f, hint.screenY - 8.0f, 16.0f, 16.0f,
				GameUiColor{ hint.color.r, hint.color.g, hint.color.b, 0.18f * visibility });
			PushTextCentered(rects, x, y - 18.0f, diameter,
				FitTextToWidth(UpperAscii(displayRuntimeText(hint.label)), diameter, hintScale),
				hintScale,
				edge);
		}
	}

	std::vector<OverworldLabelBounds> occupiedOverworldLabels;
	std::vector<OverworldLabelBounds> occupiedOverworldMarkers;
	if (strategicMapOpen && mMapFilters[0]) {
		for (const GameUiOverworldRegionLabel& label : overworldRegionLabels) {
			const bool selected = selectedRegionLabel == &label;
			PushTerritoryBoundary(rects, label.boundaryScreenPoints,
				GameUiColor{ label.color.r, label.color.g, label.color.b, selected ? 0.96f : 0.66f }, selected);
		}
	}
	if (focus.isekaiActive && !nodeGroups.empty()) {
		const float nodeScale = (vw < 1000.0f ? 1.35f : 1.50f) * overworldUiScale;
		const float statusScale = (vw < 1000.0f ? 1.10f : 1.24f) * overworldUiScale;
		const float flagW = (markerLod == OverworldMarkerLod::Far ? 25.0f : 31.0f) * overworldUiScale;
		const float flagH = (markerLod == OverworldMarkerLod::Far ? 33.0f : 41.0f) * overworldUiScale;
		for (const OverworldNodeDisplayGroup& group : nodeGroups) {
			if (!group.representative) continue;
			const GameUiOverworldNodeLabel& label = *group.representative;
			const bool clustered = group.IsCluster();
			const bool expanded = expandedNodeLabel == &label;
			const bool important = label.kind == GameUiOverworldNodeKind::Settlement ||
				label.kind == GameUiOverworldNodeKind::DangerSite || label.activePartiesInside > 0;
			const bool showNameplate = clustered || expanded || markerLod == OverworldMarkerLod::Near ||
				(markerLod == OverworldMarkerLod::Mid && label.kind != GameUiOverworldNodeKind::Waypoint) ||
				(markerLod == OverworldMarkerLod::MidFar && important) ||
				(markerLod == OverworldMarkerLod::Far && important);
			const OverworldMarkerPlacement marker = PlaceOverworldMarker(
				group.screenX, group.screenY, flagW, flagH, vw, vh, occupiedOverworldMarkers);
			const float bannerX = marker.x;
			const float bannerY = marker.y;
			if (bannerX > vw || bannerY > vh || bannerX + flagW < 0.0f || bannerY + flagH < 0.0f) {
				continue;
			}
			const float danger = Clamp01(label.dangerLevel);
			const GameUiColor edge = danger > 0.05f
				? GameUiColor{ 0.92f, 0.30f + 0.30f * (1.0f - danger), 0.22f, expanded ? 0.90f : 0.70f }
				: GameUiColor{ label.color.r, label.color.g, label.color.b, expanded ? 0.82f : 0.62f };
			PushOverworldMarkerLeader(rects, group.screenX, group.screenY, marker, flagW, flagH,
				GameUiColor{ edge.r, edge.g, edge.b, 0.36f });
			if (clustered) {
				PushOverworldBanner(rects, bannerX - 7.0f * overworldUiScale, bannerY - 5.0f * overworldUiScale,
					flagW, flagH, GameUiColor{ label.bannerColor.r * 0.74f, label.bannerColor.g * 0.74f,
						label.bannerColor.b * 0.74f, 0.72f }, label.kind,
					GameUiColor{ edge.r, edge.g, edge.b, 0.50f });
			}
			PushOverworldBanner(rects, bannerX, bannerY, flagW, flagH,
				GameUiColor{ label.bannerColor.r, label.bannerColor.g, label.bannerColor.b, expanded ? 0.98f : 0.88f },
				label.kind, GameUiColor{ edge.r, edge.g, edge.b, expanded ? 0.98f : 0.88f });
			if (clustered) {
				const std::string countText = std::to_string(group.members.size());
				const float countScale = nodeScale * 0.82f;
				const float countW = (std::max)(18.0f * overworldUiScale,
					TextWidth(countText, countScale) + 8.0f * overworldUiScale);
				const float countH = TextHeight(countText, countScale) + 4.0f * overworldUiScale;
				PushRect(rects, bannerX + flagW - countW * 0.70f, bannerY - countH * 0.35f,
					countW, countH, kPrompt);
				PushRectOutline(rects, bannerX + flagW - countW * 0.70f, bannerY - countH * 0.35f,
					countW, countH, 1.0f, edge);
				PushTextCenteredInBox(rects, bannerX + flagW - countW * 0.70f,
					bannerY - countH * 0.35f, countW, countH, countText, countScale, kText);
			}
			if (!showNameplate) continue;

			const float maxTextW = (expanded ? 196.0f :
				(markerLod == OverworldMarkerLod::Far ? 96.0f :
				(markerLod == OverworldMarkerLod::MidFar ? 112.0f :
				(markerLod == OverworldMarkerLod::Mid ? 132.0f : 164.0f)))) * overworldUiScale;
			const std::string stableName = clustered
				? Localize(GameUiTextId::MapSiteCluster)
				: (label.shortNameText.empty() ? label.nameText : label.shortNameText);
			const std::string name = FitTextToWidth(UpperAscii(displayRuntimeText(stableName)), maxTextW, nodeScale);
			const std::string type = expanded && !clustered ? FitTextToWidth(UpperAscii(displayRuntimeText(label.typeText)), maxTextW, statusScale) : std::string{};
			const std::string status = expanded && !clustered ? FitTextToWidth(UpperAscii(displayRuntimeText(label.statusText)), maxTextW, statusScale) : std::string{};
			const float padX = (expanded ? 9.0f : 8.0f) * overworldUiScale;
			const float nameH = TextHeight(name, nodeScale);
			const float typeH = type.empty() ? 0.0f : TextHeight(type, statusScale) + 3.0f;
			const float statusH = status.empty() ? 0.0f : TextHeight(status, statusScale) + 3.0f;
			const float plateW = (std::max)(expanded ? 96.0f : 48.0f,
				(std::max)(TextWidth(name, nodeScale), (std::max)(TextWidth(type, statusScale), TextWidth(status, statusScale))) + padX * 2.0f);
			const float plateH = (std::max)(flagH - 9.0f * overworldUiScale,
				nameH + typeH + statusH + (expanded ? 14.0f : 10.0f) * overworldUiScale);
			float plateX = bannerX + flagW - 1.0f;
			if (plateX + plateW > vw - 8.0f) plateX = bannerX - plateW + 1.0f;
			const float plateY = bannerY + 2.0f;
			const OverworldLabelBounds plateBounds = { plateX, plateY, plateW, plateH };
			if (!expanded && OverworldLabelBoundsOverlap(plateBounds, occupiedOverworldLabels,
				markerLod == OverworldMarkerLod::Near ? 3.0f : 7.0f)) {
				continue;
			}
			occupiedOverworldLabels.push_back(plateBounds);
			PushRect(rects, plateX + 2.0f, plateY + 2.0f, plateW, plateH,
				GameUiColor{ 0.0f, 0.0f, 0.0f, expanded ? 0.24f : 0.16f });
			PushRect(rects, plateX, plateY, plateW, plateH,
				GameUiColor{ label.bannerColor.r * 0.42f, label.bannerColor.g * 0.42f,
					label.bannerColor.b * 0.42f, expanded ? 0.92f : 0.82f });
			PushRect(rects, plateX, plateY, plateW, 2.0f, edge);
			PushRect(rects, plateX + plateW - 5.0f, plateY + plateH * 0.22f,
				5.0f, plateH * 0.56f, GameUiColor{ edge.r, edge.g, edge.b, 0.46f });
			float textY = plateY + (expanded ? 7.0f * overworldUiScale : (plateH - nameH) * 0.5f);
			PushTextCentered(rects, plateX, textY, plateW, name, nodeScale,
				GameUiColor{ 0.92f, 0.94f, 0.86f, 0.96f });
			textY += nameH + 3.0f;
			if (!type.empty()) {
				PushTextCentered(rects, plateX, textY, plateW, type, statusScale, kMutedText);
				textY += typeH;
			}
			if (!status.empty()) PushTextCentered(rects, plateX, textY, plateW, status, statusScale, edge);
		}
	}

	if (focus.isekaiActive && !overworldPartyLabels.empty()) {
		const float compactScale = (vw < 1000.0f ? 1.40f : 1.58f) * overworldUiScale;
		const float compactStatusScale = (vw < 1000.0f ? 1.02f : 1.14f) * overworldUiScale;
		const float detailCountScale = (vw < 1000.0f ? 1.65f : 1.82f) * overworldUiScale;
		const float detailStatusScale = (vw < 1000.0f ? 1.12f : 1.28f) * overworldUiScale;
		const float nameScale = (vw < 1000.0f ? 1.28f : 1.44f) * overworldUiScale;
		for (const GameUiOverworldPartyLabel& label : overworldPartyLabels) {
			if (!mapPartyVisible(label)) continue;
			if (label.memberCount <= 0 ||
				!std::isfinite(label.screenX) ||
				!std::isfinite(label.screenY)) {
				continue;
			}
			const bool expanded = expandedPartyLabel == &label;
			const std::string text = std::to_string(label.memberCount);
			if (label.strategicEngagement &&
				label.partyId < label.strategicEngagementOpponentPartyId &&
				(markerLod == OverworldMarkerLod::Near || markerLod == OverworldMarkerLod::Mid)) {
				// Only the small clash glyph is engagement-specific. Both participants
				// continue through the ordinary party renderer below, inheriting its zoom
				// LOD, overlap suppression, filters and objective priority.
				const auto opponentIt = std::find_if(overworldPartyLabels.begin(), overworldPartyLabels.end(),
					[&](const GameUiOverworldPartyLabel& candidate) {
						return candidate.partyId == label.strategicEngagementOpponentPartyId &&
							candidate.strategicEngagement &&
							candidate.strategicEngagementId == label.strategicEngagementId;
					});
				if (opponentIt != overworldPartyLabels.end() && mapPartyVisible(*opponentIt)) {
					const float clashSize =
						(markerLod == OverworldMarkerLod::Near ? 13.0f : 10.0f) * overworldUiScale;
					const float centerX = (label.screenX + opponentIt->screenX) * 0.5f;
					const float centerY = (label.screenY + opponentIt->screenY) * 0.5f;
					PushTextCenteredInBox(rects, centerX - clashSize * 0.5f,
						centerY - clashSize * 0.5f, clashSize, clashSize, "X",
						compactStatusScale * 0.82f,
						GameUiColor{ 1.0f, 0.48f, 0.24f, 0.92f });
				}
			}
			if (markerLod == OverworldMarkerLod::Far && !label.objectiveTracked) {
				PushOverworldPlayerPartySymbol(rects, label.screenX, label.screenY,
					18.0f * overworldUiScale,
					GameUiColor{ label.color.r, label.color.g, label.color.b, 0.98f });
				continue;
			}
			if (!expanded && !label.objectiveTracked && (markerLod == OverworldMarkerLod::Mid ||
				markerLod == OverworldMarkerLod::MidFar)) {
				const float numberScale = (markerLod == OverworldMarkerLod::Mid
					? compactScale : compactScale * 0.90f);
				const float numberW = (std::max)(20.0f * overworldUiScale,
					TextWidth(text, numberScale) + 6.0f * overworldUiScale);
				const float numberH = TextHeight(text, numberScale);
				const float numberX = label.screenX - numberW * 0.5f;
				const float numberY = label.screenY - numberH * 0.5f;
				PushTextCentered(rects, numberX + 1.0f, numberY + 1.0f, numberW,
					text, numberScale, GameUiColor{ 0.0f, 0.0f, 0.0f, 0.88f });
				PushTextCentered(rects, numberX, numberY, numberW,
					text, numberScale,
					GameUiColor{ label.color.r, label.color.g, label.color.b, 0.98f });
				if (label.needsRoadsideRescue && label.woundedCount > 0) {
					const std::string woundedBadge = "+" + std::to_string(label.woundedCount);
					const float woundedScale = numberScale * 0.72f;
					const float woundedW = (std::max)(20.0f * overworldUiScale,
						TextWidth(woundedBadge, woundedScale) + 6.0f * overworldUiScale);
					const float woundedY = numberY + numberH + 1.0f * overworldUiScale;
					PushTextCentered(rects, label.screenX - woundedW * 0.5f + 1.0f, woundedY + 1.0f,
						woundedW, woundedBadge, woundedScale, GameUiColor{ 0.0f, 0.0f, 0.0f, 0.88f });
					PushTextCentered(rects, label.screenX - woundedW * 0.5f, woundedY,
						woundedW, woundedBadge, woundedScale, GameUiColor{ 1.0f, 0.48f, 0.18f, 0.98f });
				}
				continue;
			}
			if (!expanded) {
				const std::string compactStatus = displayRuntimeText(label.compactStatusResolved
					? label.compactStatusText
					: ShortOverworldStatusLabel(label.statusText));
				const bool showCompactStatus =
					!compactStatus.empty() &&
					compactStatus != "EXP" &&
					compactStatus != "SAFE" &&
					compactStatus != "GUARD" &&
					compactStatus != "TRADE" &&
					compactStatus != "QUEST" &&
					compactStatus != "CAMP";
				const bool showName = markerLod == OverworldMarkerLod::Near || label.objectiveTracked;
				const std::string name = showName
					? FitTextToWidth(UpperAscii(displayRuntimeText(label.shortNameText.empty() ? label.nameText : label.shortNameText)), 122.0f * overworldUiScale, nameScale)
					: std::string{};
				const float textW = TextWidth(text, compactScale);
				const float textH = TextHeight(text, compactScale);
				const float statusW = showCompactStatus ? TextWidth(compactStatus, compactStatusScale) : 0.0f;
				const float statusH = showCompactStatus ? TextHeight(compactStatus, compactStatusScale) + 1.0f : 0.0f;
				const float nameW = name.empty() ? 0.0f : TextWidth(name, nameScale);
				const float nameH = name.empty() ? 0.0f : TextHeight(name, nameScale) + 2.0f;
				const float bannerW = 28.0f * overworldUiScale;
				const float bannerH = 37.0f * overworldUiScale;
				const float bodyW = (std::max)(34.0f * overworldUiScale,
					(std::max)(nameW, (std::max)(textW, statusW)) + 10.0f * overworldUiScale);
				const float bodyH = (std::max)(bannerH - 9.0f * overworldUiScale,
					nameH + textH + statusH + 8.0f * overworldUiScale);
				const OverworldMarkerPlacement marker = PlaceOverworldMarker(
					label.screenX, label.screenY, bannerW, bannerH, vw, vh, occupiedOverworldMarkers);
				const float bannerX = marker.x;
				const float bannerY = marker.y;
				float bodyX = bannerX + bannerW - 1.0f;
				if (bodyX + bodyW > vw - 8.0f) bodyX = bannerX - bodyW + 1.0f;
				const float bodyY = bannerY + 2.0f;
				const OverworldLabelBounds bodyBounds = { bodyX, bodyY, bodyW, bodyH };
				if (bannerX > vw || bannerY > vh || bannerX + bannerW < 0.0f || bannerY + bannerH < 0.0f) {
					continue;
				}
				PushOverworldMarkerLeader(rects, label.screenX, label.screenY, marker, bannerW, bannerH,
					GameUiColor{ label.color.r, label.color.g, label.color.b, 0.32f });
				PushOverworldPartyBanner(rects, bannerX, bannerY, bannerW, bannerH,
					GameUiColor{ label.bannerColor.r, label.bannerColor.g, label.bannerColor.b, 0.88f },
					label.relation, label.isPlayerParty,
					GameUiColor{ label.color.r, label.color.g, label.color.b, 0.92f });
				if (!label.objectiveTracked &&
					OverworldLabelBoundsOverlap(bodyBounds, occupiedOverworldLabels, 5.0f)) continue;
				occupiedOverworldLabels.push_back(bodyBounds);
				PushRect(rects, bodyX + 2.0f, bodyY + 2.0f, bodyW, bodyH, GameUiColor{ 0.0f, 0.0f, 0.0f, 0.16f });
				PushRect(rects, bodyX, bodyY, bodyW, bodyH,
					GameUiColor{ label.bannerColor.r * 0.40f, label.bannerColor.g * 0.40f, label.bannerColor.b * 0.40f, 0.78f });
				PushRect(rects, bodyX, bodyY, bodyW, 2.0f,
					GameUiColor{ label.color.r, label.color.g, label.color.b, 0.72f });
				float textY = bodyY + 5.0f * overworldUiScale;
				if (!name.empty()) {
					PushTextCentered(rects, bodyX, textY, bodyW, name, nameScale,
						GameUiColor{ 0.92f, 0.94f, 0.86f, 0.90f });
					textY += nameH;
				}
				PushTextCentered(rects, bodyX, textY, bodyW, text, compactScale,
					GameUiColor{ label.color.r, label.color.g, label.color.b, 0.94f });
				if (showCompactStatus) {
					PushTextCentered(rects, bodyX, textY + textH + 1.0f, bodyW, compactStatus, compactStatusScale,
						(label.emergencyReliefConvoy || label.captiveCount > 0 || label.stolenCargoUnits > 0 || label.campPlunderUnits > 0 ||
							label.campRetaliation || label.stolenIntelAmbush || label.stolenIntelAmbushTarget)
							? GameUiColor{ 1.00f, 0.64f, 0.20f, 0.96f }
							: GameUiColor{ label.color.r, label.color.g, label.color.b, 0.62f });
				}
				continue;
			}
			const float textW = TextWidth(text, detailCountScale);
			const float textH = TextHeight(text, detailCountScale);
			const std::string name = FitTextToWidth(UpperAscii(displayRuntimeText(label.nameText)), 168.0f, nameScale);
			const std::string role = FitTextToWidth(UpperAscii(displayRuntimeText(label.roleText)), 168.0f, nameScale);
			const std::string status = FitTextToWidth(UpperAscii(displayRuntimeText(label.statusText)), 168.0f, detailStatusScale);
			const float nameW = name.empty() ? 0.0f : TextWidth(name, nameScale);
			const float roleW = role.empty() ? 0.0f : TextWidth(role, nameScale);
			const float statusW = status.empty() ? 0.0f : TextWidth(status, detailStatusScale);
			const float nameH = name.empty() ? 0.0f : TextHeight(name, nameScale) + 2.0f;
			const float roleH = role.empty() ? 0.0f : TextHeight(role, nameScale) + 2.0f;
			const float statusH = status.empty() ? 0.0f : TextHeight(status, detailStatusScale) + 3.0f;
			const float padX = 9.0f * overworldUiScale;
			const float padY = 7.0f * overworldUiScale;
			const float boxW = (std::max)(96.0f, (std::max)((std::max)(textW, statusW), (std::max)(nameW, roleW)) + padX * 2.0f);
			const float boxH = nameH + roleH + textH + statusH + padY * 2.0f;
			const float bannerW = 32.0f * overworldUiScale;
			const float bannerH = 43.0f * overworldUiScale;
			const OverworldMarkerPlacement marker = PlaceOverworldMarker(
				label.screenX, label.screenY, bannerW, bannerH, vw, vh, occupiedOverworldMarkers);
			const float bannerX = marker.x;
			const float bannerY = marker.y;
			float x = bannerX + bannerW - 1.0f;
			if (x + boxW > vw - 8.0f) x = bannerX - boxW + 1.0f;
			const float y = bannerY + 2.0f;
			if (bannerX > vw || bannerY > vh || x + boxW < 0.0f || y + boxH < 0.0f) {
				continue;
			}
			PushRect(rects, x + 2.0f, y + 2.0f, boxW, boxH, GameUiColor{ 0.0f, 0.0f, 0.0f, 0.24f });
			PushRect(rects, x, y, boxW, boxH,
				GameUiColor{ label.bannerColor.r * 0.42f, label.bannerColor.g * 0.42f, label.bannerColor.b * 0.42f, 0.92f });
			PushRect(rects, x, y, boxW, 2.0f, GameUiColor{ label.color.r, label.color.g, label.color.b, 0.90f });
			PushOverworldMarkerLeader(rects, label.screenX, label.screenY, marker, bannerW, bannerH,
				GameUiColor{ label.color.r, label.color.g, label.color.b, 0.38f });
			PushOverworldPartyBanner(rects, bannerX, bannerY, bannerW, bannerH, label.bannerColor,
				label.relation, label.isPlayerParty,
				GameUiColor{ label.color.r, label.color.g, label.color.b, 0.96f });
			float textY = y + padY;
			if (!name.empty()) {
				PushTextCentered(rects, x, textY, boxW, name, nameScale, GameUiColor{ 0.92f, 0.94f, 0.86f, 0.96f });
				textY += nameH;
			}
			if (!role.empty()) {
				PushTextCentered(rects, x, textY, boxW, role, nameScale, GameUiColor{ 0.82f, 0.88f, 0.82f, 0.82f });
				textY += roleH;
			}
			PushTextCentered(rects, x, textY, boxW, text, detailCountScale,
				GameUiColor{ label.color.r, label.color.g, label.color.b, 0.96f });
			if (!status.empty()) {
				PushTextCentered(rects, x, textY + textH + 3.0f, boxW, status, detailStatusScale,
					(label.emergencyReliefConvoy || label.captiveCount > 0 || label.stolenCargoUnits > 0 || label.campPlunderUnits > 0 ||
						label.campRetaliation || label.stolenIntelAmbush || label.stolenIntelAmbushTarget)
						? GameUiColor{ 1.00f, 0.64f, 0.20f, 0.96f }
						: GameUiColor{ label.color.r, label.color.g, label.color.b, 0.86f });
			}
		}
	}

	if (strategicMapOpen && mMapFilters[0] && !overworldRegionLabels.empty()) {
		const float regionScale = 1.02f * overworldUiScale;
		for (const GameUiOverworldRegionLabel& label : overworldRegionLabels) {
			const bool selected = selectedRegionLabel == &label;
			const GameUiColor edge = { label.color.r, label.color.g, label.color.b,
				selected ? 1.0f : 0.86f };
			const float badgeW = (std::max)(92.0f * overworldUiScale,
				TextWidth(UpperAscii(label.nameText), regionScale) + 42.0f * overworldUiScale);
			const float badgeH = 30.0f * overworldUiScale;
			const OverworldMarkerPlacement badge = PlaceOverworldMarker(label.screenX, label.screenY,
				badgeW, badgeH, vw, vh, occupiedOverworldLabels);
			PushRect(rects, badge.x + 2.0f, badge.y + 3.0f, badgeW, badgeH,
				GameUiColor{ 0.0f, 0.0f, 0.0f, 0.30f });
			PushRect(rects, badge.x, badge.y, badgeW, badgeH,
				GameUiColor{ label.color.r * 0.46f, label.color.g * 0.46f, label.color.b * 0.46f,
					selected ? 0.98f : 0.90f });
			PushRectOutline(rects, badge.x, badge.y, badgeW, badgeH, selected ? 3.0f : 1.0f, edge);
			PushOverworldHeraldrySymbol(rects, badge.x + 16.0f * overworldUiScale,
				badge.y + badgeH * 0.5f, 17.0f * overworldUiScale, label.heraldry, edge);
			PushTextCenteredInBox(rects, badge.x + 34.0f * overworldUiScale, badge.y,
				badgeW - 38.0f * overworldUiScale, badgeH,
				FitTextToWidth(UpperAscii(displayRuntimeText(label.nameText)), badgeW - 44.0f * overworldUiScale, regionScale),
				regionScale, GameUiColor{ 0.94f, 0.95f, 0.88f, 0.96f });
		}
	}

	if (strategicMapOpen && (selectedRegionLabel || expandedNodeLabel || selectedNodeCluster || expandedPartyLabel || selectedIntelHint)) {
		const float selectedX = selectedRegionLabel ? selectedRegionLabel->screenX :
			expandedNodeLabel ? expandedNodeLabel->screenX :
			selectedNodeCluster ? selectedNodeCluster->screenX :
			expandedPartyLabel ? expandedPartyLabel->screenX : selectedIntelHint->screenX;
		const float selectedY = selectedRegionLabel ? selectedRegionLabel->screenY :
			expandedNodeLabel ? expandedNodeLabel->screenY :
			selectedNodeCluster ? selectedNodeCluster->screenY :
			expandedPartyLabel ? expandedPartyLabel->screenY : selectedIntelHint->screenY;
		const float radius = expandedPartyLabel ? 30.0f : 34.0f;
		const float corner = 13.0f;
		const float thickness = 3.0f;
		const GameUiColor selectedColor = selectedRegionLabel ? selectedRegionLabel->color :
			expandedNodeLabel ? expandedNodeLabel->color :
			selectedNodeCluster && selectedNodeCluster->representative ? selectedNodeCluster->representative->color :
			expandedPartyLabel ? expandedPartyLabel->color : selectedIntelHint->color;
		PushRect(rects, selectedX - radius, selectedY - radius, corner, thickness, selectedColor);
		PushRect(rects, selectedX - radius, selectedY - radius, thickness, corner, selectedColor);
		PushRect(rects, selectedX + radius - corner, selectedY - radius, corner, thickness, selectedColor);
		PushRect(rects, selectedX + radius - thickness, selectedY - radius, thickness, corner, selectedColor);
		PushRect(rects, selectedX - radius, selectedY + radius - thickness, corner, thickness, selectedColor);
		PushRect(rects, selectedX - radius, selectedY + radius - corner, thickness, corner, selectedColor);
		PushRect(rects, selectedX + radius - corner, selectedY + radius - thickness, corner, thickness, selectedColor);
		PushRect(rects, selectedX + radius - thickness, selectedY + radius - corner, thickness, corner, selectedColor);
	}

	if (focus.isekaiActive && !IsPanelOpen() &&
		mHudDensity == GameUiHudDensity::Expanded &&
		!combat.targetValid &&
		!combat.enemyThreatValid &&
		(!overworldNodeLabels.empty() || !overworldPartyLabels.empty())) {
		const float legendScale = (vw < 1000.0f ? 1.42f : 1.55f) * ResolutionUiScale(vh);
		const float legendX = 24.0f;
		const float legendY = 24.0f;
		const float legendW = vw < 1000.0f ? (std::min)(vw - 48.0f, 440.0f) : 640.0f;
		const bool expandedLegend = mHudDensity == GameUiHudDensity::Expanded &&
			!showObjectiveHud &&
			!combat.targetValid &&
			!combat.enemyThreatValid;
		const float legendH = expandedLegend ? (vw < 1000.0f ? 224.0f : 258.0f) : 64.0f;
		const float headerH = vw < 1000.0f ? 42.0f : 48.0f;
		const float symbolSize = vw < 1000.0f ? 16.0f : 18.0f;
		const float rowH = vw < 1000.0f ? 34.0f : 38.0f;
		PushRect(rects, legendX + 5.0f, legendY + 7.0f, legendW, legendH, kPanelShadow);
		PushRect(rects, legendX, legendY, legendW, legendH,
			GameUiColor{ kPanel.r, kPanel.g, kPanel.b, 0.82f });
		PushRect(rects, legendX, legendY, 4.0f, legendH, kPanelEdge);
		PushRect(rects, legendX, legendY, legendW, 3.0f, kPanelEdge);
		PushRect(rects, legendX + 4.0f, legendY + 3.0f, legendW - 4.0f, headerH, kHeader);
		PushTextCenteredInBox(rects, legendX + 12.0f, legendY + 4.0f,
			legendW - 24.0f, headerH - 2.0f,
			expandedLegend ? Localize(GameUiTextId::MapLegendTitle) : "H",
			legendScale * 1.12f, kText);
		recordPersistentPanel(legendW, legendH);

		struct NodeLegendEntry {
			GameUiOverworldNodeKind kind;
			GameUiTextId label;
			GameUiColor color;
		};
		const std::array<NodeLegendEntry, 5> nodeEntries = {{
			{ GameUiOverworldNodeKind::Settlement, GameUiTextId::MapLegendSettlement, GameUiColor{ 0.58f, 0.84f, 0.72f, 1.0f } },
			{ GameUiOverworldNodeKind::AdventureSite, GameUiTextId::MapLegendAdventureSite, GameUiColor{ 0.72f, 0.68f, 0.94f, 1.0f } },
			{ GameUiOverworldNodeKind::DangerSite, GameUiTextId::MapLegendDangerSite, GameUiColor{ 0.94f, 0.34f, 0.24f, 1.0f } },
			{ GameUiOverworldNodeKind::ResourceSite, GameUiTextId::MapLegendResourceSite, GameUiColor{ 0.92f, 0.82f, 0.42f, 1.0f } },
			{ GameUiOverworldNodeKind::Waypoint, GameUiTextId::MapLegendWaypoint, GameUiColor{ 0.74f, 0.80f, 0.76f, 1.0f } }
		}};
		const float contentY = expandedLegend ? legendY + headerH + 13.0f : legendY + headerH * 0.5f;
		const float leftX = legendX + 22.0f;
		const float textOffset = symbolSize + 10.0f;
		const float columnW = legendW * 0.54f;
		for (size_t index = 0; expandedLegend && index < nodeEntries.size(); ++index) {
			const float rowY = contentY + static_cast<float>(index) * rowH;
			PushOverworldNodeSymbol(rects, leftX + symbolSize * 0.5f,
				rowY + rowH * 0.5f, symbolSize, nodeEntries[index].kind, nodeEntries[index].color);
			const std::string text = FitTextToWidth(Localize(nodeEntries[index].label),
				columnW - textOffset - 8.0f, legendScale);
			PushText(rects, leftX + textOffset,
				rowY + (rowH - TextHeight(text, legendScale)) * 0.5f,
				text, legendScale, kText);
		}

		struct PartyLegendEntry {
			GameUiOverworldPartyRelation relation;
			GameUiTextId label;
			GameUiColor color;
			bool isPlayerParty = false;
		};
		const std::array<PartyLegendEntry, 4> partyEntries = {{
			{ GameUiOverworldPartyRelation::Ally, GameUiTextId::MapLegendPlayerParty, GameUiColor{ 0.18f, 0.88f, 0.28f, 1.0f }, true },
			{ GameUiOverworldPartyRelation::Ally, GameUiTextId::MapLegendAllyParty, GameUiColor{ 0.18f, 0.88f, 0.28f, 1.0f }, false },
			{ GameUiOverworldPartyRelation::Neutral, GameUiTextId::MapLegendNeutralParty, GameUiColor{ 0.92f, 0.94f, 0.90f, 1.0f }, false },
			{ GameUiOverworldPartyRelation::Enemy, GameUiTextId::MapLegendEnemyParty, GameUiColor{ 0.92f, 0.18f, 0.13f, 1.0f }, false }
		}};
		const float rightX = legendX + columnW + 12.0f;
		for (size_t index = 0; expandedLegend && index < partyEntries.size(); ++index) {
			const float rowY = contentY + static_cast<float>(index) * rowH;
			if (partyEntries[index].isPlayerParty) {
				PushOverworldPlayerPartySymbol(rects, rightX + symbolSize * 0.5f,
					rowY + rowH * 0.5f, symbolSize, partyEntries[index].color);
			}
			else {
				PushOverworldPartySymbol(rects, rightX + symbolSize * 0.5f,
					rowY + rowH * 0.5f, symbolSize,
					partyEntries[index].relation, partyEntries[index].color);
			}
			const std::string text = FitTextToWidth(Localize(partyEntries[index].label),
				legendW - (rightX - legendX) - textOffset - 14.0f, legendScale);
			PushText(rects, rightX + textOffset,
				rowY + (rowH - TextHeight(text, legendScale)) * 0.5f,
				text, legendScale, kText);
		}
		if (!expandedLegend) {
			const float symbolY = legendY + legendH * 0.5f;
			const float firstX = legendX + 76.0f;
			for (size_t index = 0; index < nodeEntries.size(); ++index) {
				PushOverworldNodeSymbol(rects, firstX + static_cast<float>(index) * 41.0f,
					symbolY, symbolSize, nodeEntries[index].kind, nodeEntries[index].color);
			}
			for (size_t index = 0; index < partyEntries.size(); ++index) {
				const float symbolX = firstX + 224.0f + static_cast<float>(index) * 41.0f;
				if (partyEntries[index].isPlayerParty) {
					PushOverworldPlayerPartySymbol(rects, symbolX, symbolY,
						symbolSize, partyEntries[index].color);
				}
				else {
					PushOverworldPartySymbol(rects, symbolX, symbolY, symbolSize,
						partyEntries[index].relation, partyEntries[index].color);
				}
			}
		}
	}

	if (mPanel == Panel::StrategicMap) {
		PushRect(rects, 0.0f, 0.0f, vw, vh, GameUiColor{ 0.015f, 0.020f, 0.025f, 0.30f });
		const StrategicMapLayout layout = BuildStrategicMapLayout(vw, vh);
		const float margin = layout.margin;
		const float headerH = layout.headerHeight;
		const float footerH = layout.footerHeight;
		const float panelTop = layout.panelTop;
		const float panelH = layout.panelHeight;
		const float sideW = layout.sideWidth;
		const float detailW = layout.detailWidth;
		const float leftX = layout.leftX;
		const float rightX = layout.rightX;
		const float mapScale = (vw < 1000.0f ? 1.42f : 1.55f) * ResolutionUiScale(vh);

		PushRect(rects, margin + 6.0f, margin + 7.0f, vw - margin * 2.0f, headerH, kPanelShadow);
		PushRect(rects, margin, margin, vw - margin * 2.0f, headerH, kHeader);
		PushRectOutline(rects, margin, margin, vw - margin * 2.0f, headerH, 3.0f, kPanelEdge);
		PushTextCenteredInBox(rects, margin + 18.0f, margin, vw - margin * 2.0f - 36.0f, headerH,
			Localize(GameUiTextId::MapStrategicTitle), scale, kText);
		if (IsekaiTerava::SurfaceResource().Ready()) {
			const auto a = BuildTeravaAtlasLayout(vw, vh);
			PushRect(rects, a.ButtonX(4), a.y, a.buttonW, a.buttonH, kOptionSelected);
			PushTextCenteredInBox(rects,a.ButtonX(4),a.y,a.buttonW,a.buttonH,
				TeravaText(mLanguage,"返回大陆","Continent","大陸へ"),1.30f*a.s,kText);
		}

		PushRect(rects, leftX + 6.0f, panelTop + 7.0f, sideW, panelH, kPanelShadow);
		PushRect(rects, leftX, panelTop, sideW, panelH, kPanel);
		PushRectOutline(rects, leftX, panelTop, sideW, panelH, 3.0f,
			mMapFocusColumn == 0 ? kWarnText : kPanelEdge);
		PushRect(rects, leftX + 3.0f, panelTop + 3.0f, sideW - 6.0f, 42.0f, kHeader);
		PushTextCenteredInBox(rects, leftX + 10.0f, panelTop + 3.0f, sideW - 20.0f, 42.0f,
			Localize(GameUiTextId::MapFilters), mapScale, kText);

		struct MapFilterEntry {
			GameUiTextId label;
			GameUiOverworldNodeKind nodeKind;
			GameUiOverworldPartyRelation partyRelation;
			GameUiColor color;
			bool party = false;
			bool intel = false;
		};
		const std::array<MapFilterEntry, 10> filterEntries = {{
			{ GameUiTextId::MapTerritories, GameUiOverworldNodeKind::Waypoint, GameUiOverworldPartyRelation::Neutral, { 0.86f, 0.72f, 0.34f, 1.0f } },
			{ GameUiTextId::MapLegendSettlement, GameUiOverworldNodeKind::Settlement, GameUiOverworldPartyRelation::Neutral, { 0.58f, 0.84f, 0.72f, 1.0f } },
			{ GameUiTextId::MapLegendAdventureSite, GameUiOverworldNodeKind::AdventureSite, GameUiOverworldPartyRelation::Neutral, { 0.72f, 0.68f, 0.94f, 1.0f } },
			{ GameUiTextId::MapLegendDangerSite, GameUiOverworldNodeKind::DangerSite, GameUiOverworldPartyRelation::Neutral, { 0.94f, 0.34f, 0.24f, 1.0f } },
			{ GameUiTextId::MapLegendResourceSite, GameUiOverworldNodeKind::ResourceSite, GameUiOverworldPartyRelation::Neutral, { 0.92f, 0.82f, 0.42f, 1.0f } },
			{ GameUiTextId::MapLegendWaypoint, GameUiOverworldNodeKind::Waypoint, GameUiOverworldPartyRelation::Neutral, { 0.74f, 0.80f, 0.76f, 1.0f } },
			{ GameUiTextId::MapLegendAllyParty, GameUiOverworldNodeKind::Waypoint, GameUiOverworldPartyRelation::Ally, { 0.18f, 0.88f, 0.28f, 1.0f }, true },
			{ GameUiTextId::MapLegendNeutralParty, GameUiOverworldNodeKind::Waypoint, GameUiOverworldPartyRelation::Neutral, { 0.92f, 0.94f, 0.90f, 1.0f }, true },
			{ GameUiTextId::MapLegendEnemyParty, GameUiOverworldNodeKind::Waypoint, GameUiOverworldPartyRelation::Enemy, { 0.92f, 0.18f, 0.13f, 1.0f }, true },
			{ GameUiTextId::MapKnownIntel, GameUiOverworldNodeKind::Waypoint, GameUiOverworldPartyRelation::Neutral, { 0.90f, 0.82f, 0.48f, 1.0f }, false, true }
		}};
		const float listTop = layout.filterListTop;
		const float rowH = layout.filterRowHeight;
		for (size_t index = 0; index < filterEntries.size(); ++index) {
			const bool selected = mMapFocusColumn == 0 && static_cast<int>(index) == mSelectedIndex;
			const bool enabled = mMapFilters[index];
			const float rowY = listTop + static_cast<float>(index) * rowH;
			PushRect(rects, leftX + 12.0f, rowY, sideW - 24.0f, rowH - 5.0f,
				selected ? kOptionSelected : (enabled ? kOption : kDisabled));
			const MapFilterEntry& entry = filterEntries[index];
			if (index == 0) {
				PushOverworldHeraldrySymbol(rects, leftX + 32.0f, rowY + (rowH - 5.0f) * 0.5f,
					14.0f, GameUiOverworldHeraldry::Sun, entry.color);
			}
			else if (entry.intel) {
				PushDiamondSymbol(rects, leftX + 32.0f, rowY + (rowH - 5.0f) * 0.5f,
					12.0f, 2.0f, entry.color, false);
			}
			else if (entry.party) {
				PushOverworldPartySymbol(rects, leftX + 32.0f, rowY + (rowH - 5.0f) * 0.5f,
					12.0f, entry.partyRelation, entry.color);
			}
			else {
				PushOverworldNodeSymbol(rects, leftX + 32.0f, rowY + (rowH - 5.0f) * 0.5f,
					12.0f, entry.nodeKind, entry.color);
			}
			const float stateW = (std::min)(92.0f, sideW * 0.25f);
			const std::string label = FitTextToWidth(Localize(entry.label), sideW - stateW - 72.0f, mapScale * 0.82f);
			PushText(rects, leftX + 50.0f,
				rowY + ((rowH - 5.0f) - TextHeight(label, mapScale * 0.82f)) * 0.5f,
				label, mapScale * 0.82f, enabled ? kText : kMutedText);
			PushTextCenteredInBox(rects, leftX + sideW - stateW - 18.0f, rowY + 4.0f,
				stateW, rowH - 13.0f,
				enabled ? Localize(GameUiTextId::MapFilterOn) : Localize(GameUiTextId::MapFilterOff),
				mapScale * 0.68f, enabled ? entry.color : kMutedText);
		}

		PushRect(rects, rightX + 6.0f, panelTop + 7.0f, detailW, panelH, kPanelShadow);
		PushRect(rects, rightX, panelTop, detailW, panelH, kPanel);
		PushRectOutline(rects, rightX, panelTop, detailW, panelH, 3.0f,
			mMapFocusColumn == 1 ? kWarnText : kPanelEdge);
		PushRect(rects, rightX + 3.0f, panelTop + 3.0f, detailW - 6.0f, 42.0f, kHeader);
		PushTextCenteredInBox(rects, rightX + 10.0f, panelTop + 3.0f, detailW - 20.0f, 42.0f,
			Localize(GameUiTextId::MapDetails), mapScale, kText);
		float detailY = panelTop + 68.0f;
		const float detailPad = 24.0f;
		const float detailTextW = detailW - detailPad * 2.0f;
		auto pushDetailLine = [&](const std::string& value, float lineScale, GameUiColor color) {
			if (value.empty()) return;
			const std::string fitted = FitTextToWidth(UpperAscii(value), detailTextW, lineScale);
			PushText(rects, rightX + detailPad, detailY, fitted, lineScale, color);
			detailY += TextHeight(fitted, lineScale) + 18.0f;
		};
		auto pushDetailWrapped = [&](const std::string& value, float lineScale, GameUiColor color,
			size_t maxLines = 2u) {
			if (value.empty()) return;
			const std::vector<std::string> lines = WrapTextToWidth(
				UpperAscii(value), detailTextW, lineScale, maxLines);
			for (const std::string& line : lines) {
				PushText(rects, rightX + detailPad, detailY, line, lineScale, color);
				detailY += TextHeight(line, lineScale) + 6.0f;
			}
			detailY += 12.0f;
		};
		if (selectedRegionLabel) {
			auto pushFactionDetailWrapped = [&](const std::string& value, float lineScale,
				GameUiColor color, size_t maxLines = 2u) {
			if (value.empty()) return;
			const std::vector<std::string> lines = WrapTextToWidth(
					UpperAscii(displayRuntimeText(value)), detailTextW, lineScale, maxLines);
				for (const std::string& line : lines) {
					PushText(rects, rightX + detailPad, detailY, line, lineScale, color);
					detailY += TextHeight(line, lineScale) + 3.0f;
				}
				detailY += 5.0f;
			};
			PushOverworldHeraldrySymbol(rects, rightX + detailW * 0.5f, detailY + 13.0f,
				26.0f, selectedRegionLabel->heraldry, selectedRegionLabel->color);
			detailY += 42.0f;
			pushFactionDetailWrapped(selectedRegionLabel->nameText, mapScale * 1.05f,
				selectedRegionLabel->color, 1u);
			pushFactionDetailWrapped(Localize(GameUiTextId::MapMajorFaction) + " / " + selectedRegionLabel->majorFactionText +
				(selectedRegionLabel->factionKindText.empty() ? std::string{} : " / " + selectedRegionLabel->factionKindText),
				mapScale * 0.78f, selectedRegionLabel->color, 2u);
			const std::string localAuthorityLine = Localize(GameUiTextId::MapLocalAuthority) +
				" / " + selectedRegionLabel->authorityText;
			PushOverworldHeraldrySymbol(rects, rightX + detailPad + 10.0f,
				detailY + TextHeight(localAuthorityLine, mapScale * 0.78f) * 0.5f,
				18.0f, selectedRegionLabel->authorityHeraldry, selectedRegionLabel->authorityColor);
			const std::string fittedAuthority = FitTextToWidth(UpperAscii(displayRuntimeText(localAuthorityLine)),
				detailTextW - 30.0f, mapScale * 0.78f);
			PushText(rects, rightX + detailPad + 30.0f, detailY,
				fittedAuthority, mapScale * 0.78f, kMutedText);
			detailY += TextHeight(fittedAuthority, mapScale * 0.78f) + 9.0f;
			pushFactionDetailWrapped(Localize(GameUiTextId::MapCulture) + " / " + selectedRegionLabel->cultureText,
				mapScale * 0.70f, kText);
			pushFactionDetailWrapped(Localize(GameUiTextId::MapPeoples) + " / " + selectedRegionLabel->peoplesText,
				mapScale * 0.70f, kText);
			pushFactionDetailWrapped(Localize(GameUiTextId::MapHomeland) + " / " + selectedRegionLabel->homelandText,
				mapScale * 0.70f, kText);
			pushFactionDetailWrapped(Localize(GameUiTextId::MapEconomy) + " / " + selectedRegionLabel->economyText,
				mapScale * 0.66f, kText);
			pushFactionDetailWrapped(Localize(GameUiTextId::MapMilitary) + " / " + selectedRegionLabel->militaryText,
				mapScale * 0.66f, kText);
			pushFactionDetailWrapped(Localize(GameUiTextId::MapStrategicInterest) + " / " + selectedRegionLabel->strategicInterestText,
				mapScale * 0.66f, kWarnText, 3u);
			pushFactionDetailWrapped(Localize(GameUiTextId::MapAccord) + " / " + selectedRegionLabel->accordText,
				mapScale * 0.62f, kRangeGood, 3u);
			pushFactionDetailWrapped(Localize(GameUiTextId::MapFriction) + " / " + selectedRegionLabel->frictionText,
				mapScale * 0.62f, kWarnText, 3u);
			pushFactionDetailWrapped(Localize(GameUiTextId::MapTerritoryActivity) + " / " + selectedRegionLabel->territoryActivityText,
				mapScale * 0.62f, kMutedText, 2u);
			pushFactionDetailWrapped(Localize(GameUiTextId::MapFactionState) + " / " + selectedRegionLabel->factionStateText,
				mapScale * 0.66f, kText, 2u);
			pushFactionDetailWrapped(Localize(GameUiTextId::MapRegionalState) + " / " + selectedRegionLabel->statusText,
				mapScale * 0.70f, kText, 2u);
		}
		else if (expandedNodeLabel) {
			PushOverworldNodeSymbol(rects, rightX + detailW * 0.5f, detailY + 12.0f,
				22.0f, expandedNodeLabel->kind, expandedNodeLabel->color);
			detailY += 40.0f;
			pushDetailLine(displayRuntimeText(expandedNodeLabel->nameText), mapScale * 1.05f, expandedNodeLabel->color);
			pushDetailLine(displayRuntimeText(expandedNodeLabel->typeText), mapScale * 0.82f, kMutedText);
			pushDetailLine(Localize(GameUiTextId::MapDanger) + " " +
				std::to_string(static_cast<int>(std::round(Clamp01(expandedNodeLabel->dangerLevel) * 100.0f))) + "%",
				mapScale * 0.82f, expandedNodeLabel->dangerLevel > 0.05f ? kWarnText : kRangeGood);
			pushDetailLine(displayRuntimeText(expandedNodeLabel->statusText), mapScale * 0.78f, kText);
		}
		else if (selectedNodeCluster && selectedNodeCluster->representative) {
			const GameUiOverworldNodeLabel& representative = *selectedNodeCluster->representative;
			PushOverworldBanner(rects, rightX + detailW * 0.5f - 18.0f, detailY - 2.0f,
				36.0f, 46.0f, representative.bannerColor, representative.kind, representative.color);
			detailY += 54.0f;
			pushDetailLine(Localize(GameUiTextId::MapSiteCluster), mapScale * 1.05f, representative.color);
			pushDetailLine(Localize(GameUiTextId::MapSites) + " / " +
				std::to_string(selectedNodeCluster->members.size()), mapScale * 0.84f, kText);
			const size_t previewCount = (std::min)(selectedNodeCluster->members.size(), static_cast<size_t>(4));
			for (size_t index = 0; index < previewCount; ++index) {
				const GameUiOverworldNodeLabel* member = selectedNodeCluster->members[index];
				if (member) pushDetailLine(member->nameText, mapScale * 0.76f, kMutedText);
			}
			pushDetailLine(Localize(GameUiTextId::MapZoomToInspect), mapScale * 0.74f, kWarnText);
		}
		else if (expandedPartyLabel) {
			PushOverworldPartySymbol(rects, rightX + detailW * 0.5f, detailY + 12.0f,
				22.0f, expandedPartyLabel->relation, expandedPartyLabel->color);
			detailY += 40.0f;
			if (expandedPartyLabel->emergencyReliefConvoy) {
				pushDetailWrapped(
					displayRuntimeText(expandedPartyLabel->nameText),
					mapScale * 1.05f,
					expandedPartyLabel->color,
					3u);
				pushDetailWrapped(
					displayRuntimeText(expandedPartyLabel->roleText),
					mapScale * 0.82f,
					kMutedText);
			}
			else {
				pushDetailLine(displayRuntimeText(expandedPartyLabel->nameText), mapScale * 1.05f, expandedPartyLabel->color);
				if (expandedPartyLabel->normalTradeCargo) {
					pushDetailWrapped(expandedPartyLabel->normalTradeRouteText, mapScale * 0.82f, kMutedText);
					pushDetailLine(displayRuntimeText("Trade cargo") + " " +
						std::to_string(expandedPartyLabel->normalTradeCargoUnits) + "/6", mapScale * 0.82f, kText);
				}
				else pushDetailLine(displayRuntimeText(expandedPartyLabel->roleText), mapScale * 0.82f, kMutedText);
			}
			pushDetailLine(Localize(GameUiTextId::MapMembers) + " " + std::to_string(expandedPartyLabel->memberCount),
				mapScale * 0.82f, kText);
			if (expandedPartyLabel->woundedCount > 0) {
				pushDetailLine(displayRuntimeText("WOUNDED") + " " +
					std::to_string(expandedPartyLabel->woundedCount), mapScale * 0.82f, kWarnText);
			}
			if (expandedPartyLabel->emergencyReliefConvoy) {
				pushDetailLine(
					displayRuntimeText(expandedPartyLabel->emergencyReliefPlayerInvested
						? "BONDED RELIEF CRATES"
						: "EMERGENCY RELIEF CRATES") + " " +
						std::to_string(expandedPartyLabel->emergencyReliefCargoUnits),
					mapScale * 0.82f,
					GameUiColor{ 0.96f, 0.78f, 0.30f, 0.96f });
				if (!expandedPartyLabel->emergencyReliefPlayerInvested) {
					pushDetailLine(
						displayRuntimeText("RELIEF BOND") + " " +
							std::to_string(expandedPartyLabel->emergencyReliefInvestmentGold) + " " +
							displayRuntimeText("GOLD"),
						mapScale * 0.78f,
						kWarnText);
				}
				if (expandedPartyLabel->emergencyReliefBlockadeActive) {
					pushDetailLine(
						displayRuntimeText("RELIEF BLOCKADE") + " " +
							std::to_string(static_cast<int>(std::ceil(
								expandedPartyLabel->emergencyReliefBlockadeSecondsRemaining))) + "S",
						mapScale * 0.82f,
						GameUiColor{ 1.00f, 0.46f, 0.18f, 0.98f });
					if (expandedPartyLabel->emergencyReliefTributeDemandActive) {
						pushDetailLine(
							displayRuntimeText("ROAD TOLL DEMAND") + " " +
								std::to_string(expandedPartyLabel->emergencyReliefTributeDemandUnits) + " " +
								displayRuntimeText("CRATES") + " / " +
								std::to_string(static_cast<int>(std::ceil(
									expandedPartyLabel->emergencyReliefTributeDemandSecondsRemaining))) + "S",
							mapScale * 0.78f,
							GameUiColor{ 1.00f, 0.68f, 0.22f, 0.98f });
					}
					if (!expandedPartyLabel->emergencyReliefBlockerText.empty()) {
						pushDetailWrapped(
							displayRuntimeText("BLOCKER") + " " +
								displayRuntimeText(expandedPartyLabel->emergencyReliefBlockerText),
							mapScale * 0.78f,
							kWarnText);
					}
				}
				else if (expandedPartyLabel->emergencyReliefWithdrawing) {
					pushDetailLine(
						displayRuntimeText("RELIEF WITHDRAWING"),
						mapScale * 0.82f,
						GameUiColor{ 0.96f, 0.74f, 0.30f, 0.96f });
				}
				else if (expandedPartyLabel->emergencyReliefTributePaid) {
					pushDetailLine(
						displayRuntimeText("ROAD TOLL PAID") + " " +
							std::to_string(expandedPartyLabel->emergencyReliefTributeDemandUnits) + " " +
							displayRuntimeText("CRATES"),
						mapScale * 0.78f,
						GameUiColor{ 1.00f, 0.68f, 0.22f, 0.96f });
				}
			}
			if (expandedPartyLabel->stolenCargoUnits > 0) {
				pushDetailLine(
					displayRuntimeText("STOLEN CARGO CRATES") + " " +
						std::to_string(expandedPartyLabel->stolenCargoUnits),
					mapScale * 0.82f,
					GameUiColor{ 1.00f, 0.64f, 0.20f, 0.96f });
			}
			if (expandedPartyLabel->campPlunderUnits > 0) {
				pushDetailLine(
					displayRuntimeText("RAID CACHE CRATES") + " " +
						std::to_string(expandedPartyLabel->campPlunderUnits),
					mapScale * 0.82f,
					GameUiColor{ 1.00f, 0.64f, 0.20f, 0.96f });
			}
			if (expandedPartyLabel->captiveCount > 0) {
				pushDetailLine(
					displayRuntimeText("CAPTIVE INFORMANTS") + " " +
						std::to_string(expandedPartyLabel->captiveCount),
					mapScale * 0.82f,
					GameUiColor{ 1.00f, 0.50f, 0.20f, 0.96f });
				if (expandedPartyLabel->captiveDeliveredToCamp) {
					pushDetailLine(
						displayRuntimeText("INTERROGATION ETA") + " " +
							std::to_string(static_cast<int>(std::ceil(
								expandedPartyLabel->captiveSecondsRemaining))) + "S",
						mapScale * 0.82f,
						GameUiColor{ 1.00f, 0.40f, 0.18f, 0.96f });
				}
			}
			if (expandedPartyLabel->campRetaliation) {
				pushDetailLine(
					displayRuntimeText("RETALIATION ETA") + " " +
						std::to_string(static_cast<int>(std::ceil(
							expandedPartyLabel->campRetaliationSecondsRemaining))) + "S",
					mapScale * 0.82f,
					GameUiColor{ 1.00f, 0.50f, 0.20f, 0.96f });
			}
			if (expandedPartyLabel->stolenIntelAmbush || expandedPartyLabel->stolenIntelAmbushTarget) {
				pushDetailLine(
					displayRuntimeText(expandedPartyLabel->stolenIntelAmbushTarget
						? (expandedPartyLabel->stolenIntelAmbushTargetWarned
							? "CARAVAN REROUTING"
							: "CARAVAN AMBUSH WARNING")
						: (expandedPartyLabel->stolenIntelAmbushPrepared
							? "AMBUSH WINDOW"
							: "AMBUSH SETUP ETA")) + " " +
						std::to_string(static_cast<int>(std::ceil(
							expandedPartyLabel->stolenIntelAmbushSecondsRemaining))) + "S",
					mapScale * 0.82f,
					GameUiColor{ 1.00f, 0.50f, 0.20f, 0.96f });
			}
			if (expandedPartyLabel->emergencyReliefConvoy) {
				pushDetailWrapped(
					displayRuntimeText(expandedPartyLabel->statusText),
					mapScale * 0.78f,
					kText);
			}
			else {
				pushDetailLine(displayRuntimeText(expandedPartyLabel->statusText), mapScale * 0.78f, kText);
			}
		}
		else if (selectedIntelHint) {
			PushDiamondSymbol(rects, rightX + detailW * 0.5f, detailY + 12.0f,
				22.0f, 2.0f, selectedIntelHint->color, false);
			detailY += 40.0f;
			pushDetailLine(Localize(GameUiTextId::MapKnownIntel), mapScale * 1.05f, selectedIntelHint->color);
			pushDetailLine(displayRuntimeText(selectedIntelHint->label), mapScale * 0.86f, kText);
			pushDetailLine(Localize(GameUiTextId::MapConfidence) + " " +
				std::to_string(static_cast<int>(std::round(Clamp01(selectedIntelHint->confidence) * 100.0f))) + "%",
				mapScale * 0.82f, kWarnText);
		}
		else {
			PushTextCenteredInBox(rects, rightX + detailPad, panelTop + 54.0f,
				detailTextW, panelH - 84.0f,
				FitTextToWidth(
					(overworldRegionLabels.empty() && overworldNodeLabels.empty() && overworldPartyLabels.empty() && overworldIntelHints.empty())
						? Localize(GameUiTextId::MapNoObjects)
						: Localize(GameUiTextId::MapSelectObject),
					detailTextW, mapScale * 0.85f),
				mapScale * 0.85f, kMutedText);
		}

		PushRect(rects, margin, vh - margin - footerH, vw - margin * 2.0f, footerH, kPrompt);
		std::string mapControls = Localize(mGamepadConnected
			? GameUiTextId::MapControlsGamepad
			: GameUiTextId::MapControls);
		if (!mGamepadConnected) {
			mapControls = replaceToken(mapControls, "M/ESC",
				bindingKey(EcsInputBindingId::WorldMap, "M") + "/ESC");
		}
		PushTextCenteredInBox(rects, margin + 14.0f, vh - margin - footerH,
			vw - margin * 2.0f - 28.0f, footerH,
			FitTextToWidth(mapControls, vw - margin * 2.0f - 48.0f, mapScale * 0.80f),
			mapScale * 0.80f, kMutedText);
		return data;
	}

#include "IsekaiArenaMenuDraw.inl"

	if (mPanel == Panel::SystemMenu) {
		PushRect(rects, 0.0f, 0.0f, vw, vh, kTransparentBlack);
		const float panelW = (std::min)(vw * 0.70f, 760.0f);
		const float panelH = (std::min)(vh * 0.72f, 540.0f);
		const float panelX = (vw - panelW) * 0.5f;
		const float panelY = (vh - panelH) * 0.5f;
		PushRect(rects, panelX + 8.0f, panelY + 10.0f, panelW, panelH, kPanelShadow);
		PushRect(rects, panelX, panelY, panelW, panelH, kPanel);
		PushRect(rects, panelX, panelY, panelW, 5.0f, kPanelEdge);
		PushRect(rects, panelX, panelY + panelH - 5.0f, panelW, 5.0f, kPanelEdge);
		PushRect(rects, panelX, panelY, 5.0f, panelH, kPanelEdge);
		PushRect(rects, panelX + panelW - 5.0f, panelY, 5.0f, panelH, kPanelEdge);
		PushRect(rects, panelX + 18.0f, panelY + 18.0f, panelW - 36.0f, 50.0f, kHeader);
		const bool canWithdraw=focus.cloudbreakWithdrawalRound!=0;
		const auto withdrawal=IsekaiCastleBattle::BuildWithdrawalMenuLayout(panelX,panelY,panelW,panelH);
		const auto battleText=[&](const char* zh,const char* en,const char* ja) { return TeravaText(mLanguage,zh,en,ja); };
		const auto battleButton=[&](const IsekaiCastleBattle::WithdrawalButton& b,const char* label,bool selected,bool danger,bool pressed=false) {
			PushRect(rects,b.x,b.y,b.w,b.h,(selected || pressed) ? kOptionSelected : kOption);
			if (danger) PushRect(rects,b.x,b.y,3.f,b.h,kWarnText);
			if (pressed) PushRect(rects,b.x+4.f,b.y+b.h-3.f,b.w-8.f,2.f,kPanelEdge);
			const float size=ScaleTextToWidth(label,b.w-14.f,scale*.86f,scale*.54f);
			PushTextCenteredInBox(rects,b.x+7.f,b.y,b.w-14.f,b.h,label,size,(selected || pressed) ? kText : kMutedText);
		};
		if (mSystemMenuPage == SystemMenuPage::Graphics) {
			const auto& status = DlssSettings::GetStatus();
			const auto frameText = [&](unsigned multiplier) -> std::string {
				return multiplier > 1 ? std::to_string(multiplier) + "x" : battleText("关闭", "Off", "オフ");
			};
			const auto requestedQuality = DlssSettings::GetRequestedQuality();
			const auto requestedFrames = DlssSettings::GetRequestedFrameMultiplier();
			PushTextCenteredInBox(rects, panelX + 20.f, panelY + 18.f, panelW - 40.f, 50.f,
				battleText("图像设置", "Graphics settings", "グラフィック設定"), scale, kText);
			const auto setting = [&](int row, const char* label, const std::string& value, bool available) {
				const auto box = SystemGraphicsOption(panelX, panelY, panelW, panelH, row);
				const bool selected = mSelectedIndex == row;
				PushRect(rects, box.x, box.y, box.w, box.h, selected ? kOptionSelected : kOption);
				if (row == kGraphicsBackRow) {
					PushTextCenteredInBox(rects, box.x, box.y, box.w, box.h, label, scale * .85f, kText);
					return;
				}
				const float labelW = box.w * .47f;
				const auto color = available ? kText : kMutedText;
				PushTextCenteredInBox(rects, box.x + 8.f, box.y, labelW - 16.f, box.h,
					FitTextToWidth(label, labelW - 16.f, scale * .87f), scale * .87f, color);
				const std::string choice = available ? "< " + value + " >" : value;
				const float choiceW = box.w - labelW - 16.f;
				PushTextCenteredInBox(rects, box.x + labelW, box.y, choiceW, box.h,
					FitTextToWidth(choice, choiceW, scale * .88f), scale * .88f, color);
			};
			setting(kGraphicsUpscalingRow, battleText("DLSS 超分辨率", "DLSS Upscaling", "DLSS 超解像度"),
				DlssQualityText(mLanguage, requestedQuality), status.superResolutionSupported || requestedQuality != DlssRuntime::Quality::Off);
			setting(kGraphicsFrameGenRow, battleText("DLSS 帧生成", "DLSS Frame Gen", "DLSS フレーム生成"),
				frameText(requestedFrames), status.maximumFrameMultiplier > 1 || requestedFrames > 1);
			setting(kGraphicsBackRow, battleText("返回", "Back", "戻る"), {}, true);
			const std::string active = status.superResolutionSupported
				? std::string(battleText("生效中  ", "Active  ", "適用中  ")) + DlssQualityText(mLanguage, status.activeQuality) +
					"  /  " + frameText(status.activeFrameMultiplier)
				: battleText("此渲染设备未启用 DLSS 超分辨率", "DLSS Super Resolution unavailable", "DLSS 超解像度は使用できません");
			const std::string cap = status.maximumFrameMultiplier > 1
				? std::string(battleText("帧生成上限  ", "Frame Generation maximum  ", "フレーム生成の上限  ")) + frameText(status.maximumFrameMultiplier)
				: battleText("帧生成不可用", "Frame Generation unavailable", "フレーム生成は使用できません");
			const auto last = SystemGraphicsOption(panelX, panelY, panelW, panelH, kGraphicsBackRow);
			const float footerScale = (std::min)(1.f, panelH / 440.f);
			PushTextCenteredInBox(rects, panelX + 25.f, last.y + last.h + 12.f * footerScale, panelW - 50.f, 26.f * footerScale,
				FitTextToWidth(active, panelW - 50.f, scale * .73f), scale * .73f, kMutedText);
			const auto& feedback = mFeedbackTimer > 0.f ? mFeedbackText : cap;
			PushTextCenteredInBox(rects, panelX + 25.f, last.y + last.h + 42.f * footerScale, panelW - 50.f, 26.f * footerScale,
				FitTextToWidth(feedback, panelW - 50.f, scale * .73f), scale * .73f, kMutedText);
			PushTextCenteredInBox(rects, panelX + 18.f, panelY + panelH - 46.f * footerScale, panelW - 36.f, 28.f * footerScale,
				battleText("左右更改选中的设置", "Left / Right changes the selected setting", "左右で選択項目を変更"), scale * .77f, kMutedText);
			return data;
		}
		if (mSystemMenuPage==SystemMenuPage::CloudbreakWithdraw) {
			PushTextCenteredInBox(rects,panelX+18.f,panelY+18.f,panelW-36.f,50.f,
				std::string(battleText("撤离","Withdraw from ","撤退："))+
					IsekaiSiegeTestMaps::Name(IsekaiSiegeTestMaps::Selected(),battleText)+"?",scale,kText);
			const char* consequence=battleText("以撤退结束本局；菜单不暂停战斗。","This ends the round. Combat continues until confirmed.",
				"撤退で戦闘を終了します。決定まで戦闘は続きます。");
			PushTextCenteredInBox(rects,panelX+24.f,panelY+panelH*.29f,panelW-48.f,32.f,
				consequence,ScaleTextToWidth(consequence,panelW-68.f,scale*.82f,scale*.55f),kWarnText);
			PushTextCenteredInBox(rects,panelX+24.f,panelY+panelH*.39f,panelW-48.f,32.f,
				battleText("查看战报后可返回入口或重战。","Review the battle, then return or rematch.","戦闘結果を確認して帰還・再戦できます。"),
				scale*.69f,kMutedText);
			using Choice=IsekaiCastleBattle::WithdrawalChoice;
			battleButton(withdrawal.keepFighting,battleText("继续战斗","Keep fighting","戦闘を続ける"),mSelectedIndex==0,false,
				mCloudbreakConfirmation.PressedOver()==Choice::KeepFighting);
			battleButton(withdrawal.confirm,battleText("确认撤退","Confirm withdrawal","撤退を確定"),mSelectedIndex==1,true,
				mCloudbreakConfirmation.PressedOver()==Choice::Withdraw);
			PushTextCenteredInBox(rects,panelX+18.f,panelY+panelH-44.f,panelW-36.f,26.f,
				Localize(mGamepadConnected ? GameUiTextId::SystemControlsGamepad : GameUiTextId::SystemControls),
				scale*.81f,kMutedText);
			return data;
		}
		if (mSystemMenuPage == SystemMenuPage::Controls) {
			PushTextCenteredInBox(rects, panelX + 18.0f, panelY + 18.0f, panelW - 36.0f, 50.0f,
				Localize(GameUiTextId::SystemControlSettings), scale, kText);
			const std::string controlDescription = Localize(GameUiTextId::SystemControlDescription);
			const float controlDescriptionScale = ScaleTextToWidth(
				controlDescription, panelW - 72.0f, scale * 0.72f, scale * 0.48f);
			PushTextCenteredInBox(rects, panelX + 28.0f, panelY + 72.0f, panelW - 56.0f, 32.0f,
				controlDescription, controlDescriptionScale, kMutedText);
			const int bindingCount = static_cast<int>(EcsInputBindingId::Count);
			const int selected = (std::max)(0, (std::min)(mSelectedIndex, bindingCount));
			constexpr int kVisibleRows = 8;
			const int firstRow = (std::max)(0, (std::min)(selected - kVisibleRows / 2,
				bindingCount + 1 - kVisibleRows));
			const float listX = panelX + 42.0f;
			const float listY = panelY + 110.0f;
			const float listW = panelW - 84.0f;
			const float rowH = 38.0f;
			for (int visibleRow = 0; visibleRow < kVisibleRows; ++visibleRow) {
				const int optionIndex = firstRow + visibleRow;
				if (optionIndex > bindingCount) break;
				const bool isSelected = optionIndex == selected;
				const float rowY = listY + static_cast<float>(visibleRow) * (rowH + 3.0f);
				PushRect(rects, listX, rowY, listW, rowH, isSelected ? kOptionSelected : kOption);
				if (optionIndex == bindingCount) {
					PushTextCenteredInBox(rects, listX + 12.0f, rowY, listW - 24.0f, rowH,
						(isSelected ? "> " : "") + Localize(GameUiTextId::SystemControlBack),
						scale * 0.78f, kText);
					continue;
				}
				const EcsInputBindingId binding = static_cast<EcsInputBindingId>(optionIndex);
				const std::string actionName = LocalizeGameUiRuntimeText(
					InputActionLayer::BindingStableName(binding), mLanguage);
				const std::string keyName = mInputBindings
					? InputActionLayer::VirtualKeyDisplayName(mInputBindings->KeyboardBinding(binding))
					: "-";
				PushText(rects, listX + 14.0f, rowY + 10.0f,
					FitTextToWidth((isSelected ? "> " : "") + actionName, listW - 150.0f, scale * 0.78f),
					scale * 0.78f, kText);
				const float keyW = 112.0f;
				PushRect(rects, listX + listW - keyW - 10.0f, rowY + 6.0f, keyW, rowH - 12.0f,
					isSelected ? kPrompt : kHeader);
				PushTextCenteredInBox(rects, listX + listW - keyW - 10.0f, rowY + 6.0f,
					keyW, rowH - 12.0f, FitTextToWidth(keyName, keyW - 12.0f, scale * 0.72f),
					scale * 0.72f, kText);
			}
			const std::string feedback = mRebindingAction != EcsInputBindingId::Count
				? Localize(GameUiTextId::SystemControlListen)
				: (mFeedbackTimer > 0.0f ? mFeedbackText : std::string{});
			if (!feedback.empty()) {
				PushTextCentered(rects, panelX + 28.0f, panelY + panelH - 82.0f, panelW - 56.0f,
					FitTextToWidth(feedback, panelW - 92.0f, scale * 0.76f), scale * 0.76f,
					mRebindingAction != EcsInputBindingId::Count ? kWarnText : kPanelEdge);
			}
			PushRect(rects, panelX + 18.0f, panelY + panelH - 44.0f, panelW - 36.0f, 26.0f, kPrompt);
			PushTextCenteredInBox(rects, panelX + 18.0f, panelY + panelH - 44.0f,
				panelW - 36.0f, 26.0f, Localize(GameUiTextId::SystemControlFooter),
				scale * 0.78f, kMutedText);
			return data;
		}
		PushTextCenteredInBox(rects, panelX + 18.0f, panelY + 18.0f, panelW - 36.0f, 50.0f,
			Localize(GameUiTextId::SystemLanguageSettings), scale, kText);
		PushTextCenteredInBox(rects, panelX + 28.0f, panelY + 72.0f, panelW - 56.0f, 38.0f,
			Localize(GameUiTextId::SystemChooseLanguage), scale * 0.82f, kMutedText);
		const std::vector<NoticeBoardOption> options = BuildSystemMenuOptions();
		const int selected = ClampSelection(options.size() + 1);
		const float contentScale = canWithdraw ? 1.f : (std::clamp)(panelH / 480.f, .60f, 1.f);
		const float contentW = panelW - 72.0f;
		const float cardGap = 10.0f;
		const float cardW = (contentW - cardGap * 2.0f) / 3.0f;
		const float cardY = panelY + 116.0f * contentScale;
		for (size_t i = 0; i < 3; ++i) {
			const bool isSelected = static_cast<int>(i) == selected;
			const bool isCurrentLanguage =
				(i == 0 && mLanguage == GameUiLanguage::SimplifiedChinese) ||
				(i == 1 && mLanguage == GameUiLanguage::English) ||
				(i == 2 && mLanguage == GameUiLanguage::Japanese);
			const float cardX = panelX + 36.0f + static_cast<float>(i) * (cardW + cardGap);
			const GameUiColor rowColor = isSelected ? kOptionSelected : (isCurrentLanguage ? kHeader : kOption);
			PushRect(rects, cardX, cardY, cardW, 112.0f * contentScale, rowColor);
			const std::array<std::string, 3> badges = { "ZH", "EN", "JA" };
			PushRect(rects, cardX + (cardW - 48.0f) * 0.5f, cardY + 12.0f * contentScale, 48.0f, 34.0f * contentScale,
				isCurrentLanguage ? kPanelEdge : kPrompt);
			PushTextCenteredInBox(rects, cardX + (cardW - 48.0f) * 0.5f, cardY + 12.0f * contentScale, 48.0f, 34.0f * contentScale,
				badges[i], scale * 0.78f, kText);
			const float languageNameScale = ScaleTextToWidth(
				options[i].text, cardW - 16.0f, scale * 0.86f, scale * 0.52f);
			PushTextCenteredInBox(rects, cardX + 8.0f, cardY + 48.0f * contentScale, cardW - 16.0f, 38.0f * contentScale,
				options[i].text, languageNameScale, kText);
			PushTextCenteredInBox(rects, cardX + 8.0f, cardY + 82.0f * contentScale, cardW - 16.0f, 28.0f * contentScale,
				isCurrentLanguage
					? Localize(GameUiTextId::SystemCurrentLanguage)
					: Localize(GameUiTextId::SystemApplyLanguage),
				scale * 0.70f, isCurrentLanguage ? kWarnText : kMutedText);
		}
		const bool controlsSelected = selected == 3;
		const float returnY = cardY + 132.0f * contentScale;
		PushRect(rects, panelX + 36.0f, returnY, contentW, 46.0f * contentScale, controlsSelected ? kOptionSelected : kOption);
		PushTextCenteredInBox(rects, panelX + 48.0f, returnY, contentW - 24.0f, 46.0f * contentScale,
			FitTextToWidth((controlsSelected ? "> " : "") + Localize(GameUiTextId::SystemControlOpen),
				contentW - 24.0f, scale),
			scale, kText);
		const bool returnSelected = selected == 4;
		if (canWithdraw) {
			battleButton(withdrawal.resume,options[4].text.c_str(),returnSelected,false);
			battleButton(withdrawal.offer,battleText("撤离战场","Withdraw from the siege","戦場から撤退"),selected==5,true);
		} else {
			const auto graphics = SystemGraphicsButton(panelX, panelY, panelW, panelH);
			const bool graphicsSelected = selected == kSystemGraphicsRow;
			const float resumeX = graphics.x + graphics.w + 10.f;
			const char* graphicsLabel = battleText("图像设置", "Graphics settings", "グラフィック設定");
			PushRect(rects, graphics.x, graphics.y, graphics.w, graphics.h, graphicsSelected ? kOptionSelected : kOption);
			PushTextCenteredInBox(rects, graphics.x + 6.f, graphics.y, graphics.w - 12.f, graphics.h,
				FitTextToWidth(graphicsLabel, graphics.w - 12.f, scale), scale, kText);
			PushRect(rects, resumeX, graphics.y, graphics.w, graphics.h, returnSelected ? kOptionSelected : kOption);
			PushTextCenteredInBox(rects, resumeX + 6.f, graphics.y, graphics.w - 12.f, graphics.h,
				FitTextToWidth(options[4].text, graphics.w - 12.f, scale), scale, kText);
		}
		if (selected<static_cast<int>(options.size()) && !options[selected].disabledFeedback.empty()) {
			PushTextCentered(rects, panelX + 24.0f, panelY + panelH - 114.0f, panelW - 48.0f,
				FitTextToWidth(displayRuntimeText(options[selected].disabledFeedback), panelW - 96.0f, scale * 0.78f),
				scale * 0.78f, kMutedText);
		}
		if (mFeedbackTimer > 0.0f && !mFeedbackText.empty()) {
			PushTextCentered(rects, panelX, panelY + panelH - 84.0f, panelW, displayRuntimeText(mFeedbackText), scale * 0.82f, kWarnText);
		}
		PushRect(rects, panelX + 18.0f, panelY + panelH - 44.0f, panelW - 36.0f, 26.0f, kPrompt);
		PushTextCenteredInBox(rects, panelX + 18.0f, panelY + panelH - 44.0f, panelW - 36.0f, 26.0f,
			Localize(mGamepadConnected
				? GameUiTextId::SystemControlsGamepad
				: GameUiTextId::SystemControls),
			scale * 0.86f, kMutedText);
		return data;
	}

	if (mPanel == Panel::Dialogue) {
		const GameUiFocusContext& subject = mPanelFocus.actor.IsValid() ? mPanelFocus : focus;
		const std::vector<NoticeBoardOption> options = BuildDialogueOptions(board, subject);
		const bool hasRosterContext = std::any_of(options.begin(), options.end(),
			[](const NoticeBoardOption& option) { return option.questId.find("nia_roster_") == 0; });
		const IsekaiSandboxNiaRosterFeedback rosterContext = hasRosterContext
			? BuildIsekaiSandboxNiaRosterFeedback() : IsekaiSandboxNiaRosterFeedback{};
		const int selectedIndex = options.empty() ? 0 :
			(std::max)(0, (std::min)(mSelectedIndex, static_cast<int>(options.size()) - 1));
		const float uiScale = vw < 1300.0f ? 1.75f : 2.15f;
		const float margin = 28.0f;
		const float leftW = (std::min)(470.0f, vw * 0.31f);
		const float rightW = (std::min)(470.0f, vw * 0.34f);
		const float rightX = vw - rightW - margin;
		const GameUiColor accent = subject.roamingEncounter ? GameUiColor{ 0.42f, 0.80f, 0.94f, 1.0f }
			: subject.merchant ? GameUiColor{ 0.92f, 0.72f, 0.34f, 1.0f }
			: subject.guildReport ? GameUiColor{ 0.44f, 0.72f, 0.96f, 1.0f }
			: subject.adventurer ? GameUiColor{ 0.56f, 0.86f, 0.64f, 1.0f }
			: GameUiColor{ 0.76f, 0.64f, 0.96f, 1.0f };
		const GameUiColor dialogueScrim = { 0.01f, 0.016f, 0.024f, 0.70f };
		PushRect(rects, 0.0f, 0.0f, vw, 92.0f, dialogueScrim);
		PushRect(rects, 0.0f, 92.0f, leftW + margin * 2.0f, vh - 92.0f, dialogueScrim);
		PushRect(rects, rightX - 18.0f, 92.0f, vw - rightX + 18.0f, vh - 92.0f, dialogueScrim);
		PushRect(rects, margin, margin, vw - margin * 2.0f, 64.0f, kHeader);
		PushRect(rects, margin, margin, 7.0f, 64.0f, accent);
		PushText(rects, margin + 26.0f, margin + 16.0f,
			runtimeText("FACE-TO-FACE CONVERSATION"), uiScale * 1.08f, kText);
		PushText(rects, vw - margin - 330.0f, margin + 20.0f,
			displayRuntimeText(subject.currentLocation), uiScale * 0.72f, kMutedText);

		const float infoY = 116.0f;
		const float infoH = vh - infoY - 36.0f;
		PushRect(rects, margin, infoY, leftW, infoH, kPanel);
		PushRect(rects, margin, infoY, 6.0f, infoH, accent);
		PushRpgIcon(rects, subject.strategicEngagement ? "sword" : subject.roamingEncounter ? "helmet" : subject.merchant ? "pouch" : subject.guildReport ? "scroll" :
			subject.adventurer ? "sword" : "book", margin + 24.0f, infoY + 24.0f, 82.0f, accent);
		float subjectNameY = infoY + 20.0f;
		const float subjectNameScale = uiScale * 0.68f;
		for (const std::string& line : WrapTextToWidth(
			displayRuntimeText(subject.label), leftW - 150.0f, subjectNameScale, 3)) {
			PushText(rects, margin + 126.0f, subjectNameY, line, subjectNameScale, kText);
			subjectNameY += 23.0f;
		}
		PushText(rects, margin + 128.0f, (std::max)(infoY + 80.0f, subjectNameY + 2.0f),
			subject.merchant ? runtimeText("MERCHANT") : subject.guildReport ? runtimeText("GUILD CONTACT") :
			subject.adventurer ? runtimeText("ADVENTURER") :
			subject.strategicEngagement ? runtimeText("ACTIVE STRATEGIC BATTLE") :
			subject.roamingEncounter ? runtimeText("ROAMING PARTY LEADER") : runtimeText("LOCAL RESIDENT"),
			uiScale * 0.66f, accent);
		PushText(rects, margin + 24.0f, infoY + 156.0f,
			runtimeText("CURRENT TOPIC"), uiScale * 0.68f, accent);
		float lineY = infoY + 192.0f;
		const std::string subjectLine = hasRosterContext ? rosterContext.objectiveLine :
			!subject.state.empty() ? subject.state :
			!subject.prompt.empty() ? subject.prompt : subject.hint;
		for (const std::string& line : WrapTextToWidth(displayRuntimeText(subjectLine),
			leftW - 48.0f, uiScale * 0.76f, 7)) {
			PushText(rects, margin + 24.0f, lineY, line, uiScale * 0.76f, kText);
			lineY += 25.0f;
		}
		// Conversation context is gameplay information, not ornamental filler: it tells
		// the player where this person belongs, their live state, and how many decisions
		// this encounter currently exposes.
		const float contextY = (std::max)(lineY + 34.0f, infoY + 340.0f);
		PushText(rects, margin + 24.0f, contextY,
			runtimeText("CONVERSATION CONTEXT"), uiScale * 0.68f, accent);
		const std::string liveStatus = hasRosterContext
			? displayRuntimeText(rosterContext.status)
			: subject.state.size() > 72u
			? runtimeText("AVAILABLE")
			: displayRuntimeText(subject.state.empty() ? runtimeText("AVAILABLE") : subject.state);
		const std::array<std::pair<std::string, std::string>, 3> contextRows = {
			std::pair<std::string, std::string>{ runtimeText("LOCATION"), displayRuntimeText(subject.currentLocation) },
			std::pair<std::string, std::string>{ runtimeText("LIVE STATUS"), liveStatus },
			std::pair<std::string, std::string>{ runtimeText("AVAILABLE ACTIONS"),
				std::to_string((std::max)(0, static_cast<int>(options.size()) - 1)) }
		};
		const std::array<GameUiColor, 3> contextColors = {
			GameUiColor{ 0.42f, 0.84f, 0.58f, 1.0f },
			GameUiColor{ 0.96f, 0.68f, 0.24f, 1.0f },
			GameUiColor{ 0.44f, 0.72f, 0.96f, 1.0f }
		};
		for (size_t row = 0; row < contextRows.size(); ++row) {
			const float y = contextY + 36.0f + static_cast<float>(row) * 66.0f;
			const float valueScale = row == 2u ? uiScale * 1.65f : uiScale * 0.58f;
			PushRect(rects, margin + 22.0f, y, leftW - 44.0f, 56.0f, kOption);
			PushRect(rects, margin + 22.0f, y, 5.0f, 56.0f, contextColors[row]);
			PushText(rects, margin + 42.0f, y + 7.0f,
				contextRows[row].first, uiScale * 0.54f, contextColors[row]);
			PushText(rects, margin + 42.0f, row == 2u ? y + 25.0f : y + 30.0f,
				FitTextToWidth(contextRows[row].second, leftW - 88.0f, valueScale),
				valueScale, kText);
		}

		PushRectOutline(rects, leftW + margin * 2.0f, 108.0f,
			rightX - leftW - margin * 2.0f - 18.0f, vh - 144.0f, 3.0f, accent);
		PushRect(rects, leftW + margin * 2.0f + 8.0f, 116.0f,
			rightX - leftW - margin * 2.0f - 34.0f, 40.0f,
			GameUiColor{ 0.02f, 0.04f, 0.06f, 0.78f });
		PushTextCentered(rects, leftW + margin * 2.0f + 18.0f, 122.0f,
			rightX - leftW - margin * 2.0f - 54.0f,
			runtimeText("PERSON SPEAKING"), uiScale * 0.66f, kMutedText);

		const float cardH = vh < 900.0f ? 88.0f : options.size() <= 5 ? 132.0f : 104.0f;
		const float gap = 9.0f;
		const float listY = vh - 84.0f - static_cast<float>(options.size()) * (cardH + gap);
		PushText(rects, rightX, listY - 36.0f,
			runtimeText("YOUR RESPONSE"), uiScale * 0.72f, accent);
		for (int index = 0; index < static_cast<int>(options.size()); ++index) {
			const NoticeBoardOption& option = options[static_cast<size_t>(index)];
			const float y = listY + static_cast<float>(index) * (cardH + gap);
			const bool selected = index == selectedIndex;
			const bool rosterOption = option.questId.find("nia_roster_") == 0;
			const std::string optionIcon = option.questId == "open_market" ? "pouch" :
				option.questId == "open_companion_inventory" ? "pouch" :
				option.questId == "open_recruitment" ? "helmet" :
				rosterOption ? "book" :
				option.questId == "leave_dialogue" ? "map" : "scroll";
			const GameUiColor optionAccent = RpgSemanticAccent(optionIcon);
			PushRect(rects, rightX + 5.0f, y + 5.0f, rightW, cardH, kPanelShadow);
			PushRect(rects, rightX, y, rightW, cardH, selected ? kOptionSelected : kOption);
			PushRect(rects, rightX, y, 5.0f, cardH, optionAccent);
			PushRectOutline(rects, rightX, y, rightW, cardH, selected ? 3.0f : 1.0f,
				selected ? optionAccent : kMutedText);
			if (!rosterOption || !PushItemThumbnail(rects,
				"wild_forest_rain_ruined_trailguard_roster",
				rightX + 10.0f, y + 16.0f, 56.0f, optionAccent)) {
				PushRpgIcon(rects, optionIcon, rightX + 10.0f, y + 16.0f, 56.0f, optionAccent);
			}
			float responseY = y + 8.0f;
			for (const std::string& line : WrapTextToWidth(
				displayRuntimeText(option.text), rightW - 92.0f, uiScale * 0.68f, 2)) {
				PushText(rects, rightX + 76.0f, responseY, line, uiScale * 0.68f, kText);
				responseY += 22.0f;
			}
			float responseDetailY = y + 55.0f;
			for (const std::string& line : WrapTextToWidth(
				displayRuntimeText(option.disabledFeedback), rightW - 94.0f, uiScale * 0.54f,
				cardH >= 120.0f ? 3 : 2)) {
				PushText(rects, rightX + 78.0f, responseDetailY, line, uiScale * 0.54f, kMutedText);
				responseDetailY += cardH >= 120.0f ? 23.0f : 18.0f;
			}
		}
		PushTextCentered(rects, rightX, vh - 42.0f, rightW,
			runtimeText("W/S SELECT   E / CLICK RESPOND   ESC LEAVE"), uiScale * 0.64f, kMutedText);
		return data;
	}

	if (mPanel == Panel::AdventurerLicense) {
		const IsekaiSandboxAdventurerLicenseFeedback license =
			BuildIsekaiSandboxAdventurerLicenseFeedback();
		const std::vector<NoticeBoardOption> options = BuildAdventurerLicenseOptions();
		const int selectedIndex = options.empty() ? 0 :
			(std::max)(0, (std::min)(mSelectedIndex, static_cast<int>(options.size()) - 1));
		const int routeIndex = (std::min)(selectedIndex, 2);
		const auto& selectedRoute = license.routes[static_cast<size_t>(routeIndex)];
		// The compact Latin pixel atlas has a much smaller apparent x-height than
		// the square CJK glyphs. Give this information-dense panel an optical
		// correction so English evidence is readable rather than merely present.
		const float uiScale = (vw < 1300.0f ? 1.56f : 1.98f) *
			(mLanguage == GameUiLanguage::English ? 1.30f : 1.0f);
		const float margin = 28.0f;
		const float headerBottom = 110.0f;
		const float footerTop = vh - 70.0f;
		const float leftW = (std::min)(610.0f, vw * 0.41f);
		const float centerX = margin + leftW + 18.0f;
		const float centerW = vw * 0.245f;
		const float rightX = centerX + centerW + 18.0f;
		const float rightW = vw - margin - rightX;
		const GameUiColor bronze = { 0.88f, 0.55f, 0.24f, 1.0f };
		const GameUiColor silver = { 0.48f, 0.78f, 0.96f, 1.0f };
		const GameUiColor ember = { 0.92f, 0.42f, 0.30f, 1.0f };
		const GameUiColor green = { 0.34f, 0.88f, 0.60f, 1.0f };
		const std::array<GameUiColor, 4> routeColors = {{ bronze, silver, ember, kMutedText }};
		const GameUiColor scrim = { 0.008f, 0.016f, 0.025f, 0.82f };
		PushRect(rects, 0.0f, 0.0f, vw, headerBottom, scrim);
		PushRect(rects, 0.0f, headerBottom, centerX, footerTop - headerBottom, scrim);
		PushRect(rects, centerX + centerW, headerBottom, vw - centerX - centerW,
			footerTop - headerBottom, scrim);
		PushRect(rects, 0.0f, footerTop, vw, vh - footerTop, scrim);
		PushRect(rects, margin, margin, vw - margin * 2.0f, 64.0f, kHeader);
		PushRect(rects, margin, margin, 7.0f, 64.0f, green);
		PushText(rects, margin + 26.0f, margin + 13.0f,
			runtimeText("GREENFALL GUILD · FIRST FIELD LICENSE"), uiScale * 0.96f, kText);
		PushText(rects, vw - margin - 610.0f, margin + 18.0f,
			runtimeText("LEVEL") + " " + std::to_string(license.playerLevel) + " · " +
			displayRuntimeText(license.status), uiScale * 0.58f,
			license.certified ? green : bronze);

		PushRect(rects, margin, headerBottom, leftW, footerTop - headerBottom, kPanel);
		PushText(rects, margin + 18.0f, headerBottom + 13.0f,
			runtimeText("CHOOSE WHAT THE WORLD WILL RECOGNIZE"), uiScale * 0.66f, green);
		const float listY = (std::max)(112.0f, vh * 0.14f);
		const float cardH = 124.0f;
		for (int index = 0; index < static_cast<int>(options.size()); ++index) {
			const auto& option = options[static_cast<size_t>(index)];
			const float y = listY + static_cast<float>(index) * (cardH + 10.0f);
			const bool selected = index == selectedIndex;
			const GameUiColor color = routeColors[static_cast<size_t>((std::min)(index, 3))];
			PushRect(rects, margin + 14.0f, y, leftW - 28.0f, cardH,
				selected ? kOptionSelected : kOption);
			PushRect(rects, margin + 14.0f, y, 6.0f, cardH, color);
			PushRectOutline(rects, margin + 14.0f, y, leftW - 28.0f, cardH,
				selected ? 3.0f : 1.0f, selected ? color : kMutedText);
			if (index < 3) {
				const auto& route = license.routes[static_cast<size_t>(index)];
				if (!PushItemThumbnail(rects, route.badgeItemId, margin + 28.0f, y + 17.0f,
					84.0f, color)) {
					PushRpgIcon(rects, route.iconKind, margin + 28.0f, y + 17.0f, 84.0f, color);
				}
				if (route.recommended) {
					PushRect(rects, margin + leftW - 154.0f, y + 8.0f, 112.0f, 24.0f, color);
					PushTextCenteredInBox(rects, margin + leftW - 154.0f, y + 8.0f,
						112.0f, 24.0f, runtimeText("RESUME PICK"), uiScale * 0.40f, kPanel);
				}
				PushText(rects, margin + 128.0f, y + 12.0f,
					FitTextToWidth(displayRuntimeText(option.text), leftW - 190.0f, uiScale * 0.54f),
					uiScale * 0.54f, option.enabled ? kText : kMutedText);
				PushText(rects, margin + 128.0f, y + 54.0f,
					displayRuntimeText(route.progressLine), uiScale * 0.44f,
					route.readyToCertify || route.certified ? green : color);
				float lineY = y + 81.0f;
				for (const std::string& line : WrapTextToWidth(displayRuntimeText(route.benefitLine),
					leftW - 166.0f, uiScale * 0.41f, 2u)) {
					PushText(rects, margin + 128.0f, lineY, line, uiScale * 0.41f, kMutedText);
					lineY += 16.0f;
				}
			}
			else {
				PushRpgIcon(rects, "map", margin + 34.0f, y + 31.0f, 58.0f, color);
				PushText(rects, margin + 116.0f, y + 36.0f,
					displayRuntimeText(option.text), uiScale * 0.56f, kText);
				PushText(rects, margin + 116.0f, y + 73.0f,
					displayRuntimeText(option.disabledFeedback), uiScale * 0.42f, kMutedText);
			}
		}

		PushRectOutline(rects, centerX, headerBottom, centerW, footerTop - headerBottom, 3.0f, green);
		PushRect(rects, centerX + 8.0f, headerBottom + 8.0f, centerW - 16.0f, 42.0f,
			GameUiColor{ 0.02f, 0.04f, 0.06f, 0.86f });
		PushTextCenteredInBox(rects, centerX + 12.0f, headerBottom + 8.0f,
			centerW - 24.0f, 42.0f, runtimeText("THE RECEPTIONIST WHO SIGNS IT"),
			uiScale * 0.55f, kText);
		PushRect(rects, centerX + 18.0f, footerTop - 184.0f, centerW - 36.0f, 152.0f,
			GameUiColor{ 0.02f, 0.04f, 0.055f, 0.90f });
		PushTextCentered(rects, centerX + 24.0f, footerTop - 166.0f, centerW - 48.0f,
			runtimeText("GREENFALL GUILD RECEPTION"), uiScale * 0.63f, kText);
		PushTextCentered(rects, centerX + 24.0f, footerTop - 128.0f, centerW - 48.0f,
			displayRuntimeText(license.status), uiScale * 0.50f,
			license.certified ? green : bronze);
		float jokeY = footerTop - 94.0f;
		for (const std::string& line : WrapTextToWidth(displayRuntimeText(license.recommendationJoke),
			centerW - 64.0f, uiScale * 0.42f, 3u)) {
			PushTextCentered(rects, centerX + 32.0f, jokeY, centerW - 64.0f,
				line, uiScale * 0.42f, kMutedText);
			jokeY += 17.0f;
		}

		PushRect(rects, rightX, headerBottom, rightW, footerTop - headerBottom, kPanel);
		PushRect(rects, rightX, headerBottom, 6.0f, footerTop - headerBottom, green);
		PushText(rects, rightX + 24.0f, headerBottom + 15.0f,
			runtimeText("EVIDENCE, RISK AND PERMANENT BENEFIT"), uiScale * 0.64f, green);
		const std::array<std::pair<std::string, std::string>, 4> facts = {{
			{ runtimeText("PREVIOUS-LIFE RECOMMENDATION"), displayRuntimeText(license.recommendationLine) },
			{ runtimeText("FIELD OBJECTIVE"), displayRuntimeText(selectedRoute.fieldObjective) },
			{ runtimeText("FAILURE OR COST"), displayRuntimeText(selectedRoute.riskLine) },
			{ runtimeText("CERTIFIED CONSEQUENCE"), displayRuntimeText(selectedRoute.benefitLine) }
		}};
		const std::array<GameUiColor, 4> factColors = {{ bronze, silver, ember, green }};
		float factY = headerBottom + 57.0f;
		for (size_t index = 0; index < facts.size(); ++index) {
			const float factH = 112.0f;
			const GameUiColor color = factColors[index];
			PushRect(rects, rightX + 22.0f, factY, rightW - 44.0f, factH,
				GameUiColor{ color.r * 0.10f, color.g * 0.10f, color.b * 0.10f, 0.94f });
			PushRect(rects, rightX + 22.0f, factY, 5.0f, factH, color);
			PushText(rects, rightX + 36.0f, factY + 8.0f, facts[index].first,
				uiScale * 0.43f, color);
			float valueY = factY + 34.0f;
			for (const std::string& line : WrapTextToWidth(facts[index].second,
				rightW - 78.0f, uiScale * 0.47f, 4u)) {
				PushText(rects, rightX + 36.0f, valueY, line, uiScale * 0.47f, kText);
				valueY += 18.0f;
			}
			factY += factH + 8.0f;
		}
		const auto& selectedOption = options[static_cast<size_t>(selectedIndex)];
		const float actionY = footerTop - 94.0f;
		const bool selectedCertified = selectedIndex < 3 && selectedRoute.certified;
		PushRect(rects, rightX + 22.0f, actionY, rightW - 44.0f, 60.0f,
			selectedOption.enabled || selectedCertified ? kOptionSelected : kOption);
		PushRectOutline(rects, rightX + 22.0f, actionY, rightW - 44.0f, 60.0f,
			2.0f, selectedCertified ? green : selectedOption.enabled
			? routeColors[static_cast<size_t>(routeIndex)] : kRangeBad);
		PushTextCenteredInBox(rects, rightX + 30.0f, actionY, rightW - 60.0f, 60.0f,
			displayRuntimeText(selectedOption.enabled ? selectedOption.text : selectedOption.disabledFeedback),
			uiScale * 0.47f, selectedCertified ? green : selectedOption.enabled ? kText : kRangeBad);
		PushRect(rects, margin, footerTop + 8.0f, vw - margin * 2.0f,
			vh - footerTop - margin, kHeader);
		PushTextCenteredInBox(rects, margin + 12.0f, footerTop + 8.0f,
			vw - margin * 2.0f - 24.0f, vh - footerTop - margin,
			runtimeText("W/S SELECT   E / CLICK REGISTER OR CERTIFY   ESC CLOSE"),
			uiScale * 0.52f, kMutedText);
		return data;
	}

	if (mPanel == Panel::GuildFieldDispatch) {
		const IsekaiSandboxGuildFieldDispatchFeedback dispatch =
			BuildIsekaiSandboxGuildFieldDispatchFeedback();
		const std::vector<NoticeBoardOption> options = BuildGuildFieldDispatchOptions();
		const int selectedIndex = options.empty() ? 0 :
			(std::max)(0, (std::min)(mSelectedIndex, static_cast<int>(options.size()) - 1));
		const size_t licensedIndex = dispatch.licensedPath == IsekaiSandboxAdventurerLicensePath::Vanguard ? 0u
			: dispatch.licensedPath == IsekaiSandboxAdventurerLicensePath::Surveyor ? 1u : 2u;
		const auto& route = dispatch.routes[licensedIndex];
		const float uiScale = (vw < 1300.0f ? 1.56f : 1.96f) *
			(mLanguage == GameUiLanguage::English ? 1.22f : 1.0f);
		const float margin = 28.0f;
		const float headerBottom = 110.0f;
		const float footerTop = vh - 70.0f;
		const float leftW = (std::min)(620.0f, vw * 0.42f);
		const float centerX = margin + leftW + 18.0f;
		const float centerW = vw * 0.235f;
		const float rightX = centerX + centerW + 18.0f;
		const float rightW = vw - margin - rightX;
		const GameUiColor bronze = { 0.91f, 0.58f, 0.25f, 1.0f };
		const GameUiColor cyan = { 0.40f, 0.82f, 0.96f, 1.0f };
		const GameUiColor ember = { 0.94f, 0.43f, 0.30f, 1.0f };
		const GameUiColor green = { 0.34f, 0.90f, 0.61f, 1.0f };
		const GameUiColor violet = { 0.76f, 0.55f, 0.94f, 1.0f };
		const std::array<GameUiColor, 3> routeColors = {{ bronze, cyan, ember }};
		const GameUiColor activeColor = routeColors[licensedIndex];
		const GameUiColor scrim = { 0.008f, 0.016f, 0.025f, 0.83f };
		PushRect(rects, 0.0f, 0.0f, vw, headerBottom, scrim);
		PushRect(rects, 0.0f, headerBottom, centerX, footerTop - headerBottom, scrim);
		PushRect(rects, centerX + centerW, headerBottom, vw - centerX - centerW,
			footerTop - headerBottom, scrim);
		PushRect(rects, 0.0f, footerTop, vw, vh - footerTop, scrim);
		PushRect(rects, margin, margin, vw - margin * 2.0f, 64.0f, kHeader);
		PushRect(rects, margin, margin, 7.0f, 64.0f, activeColor);
		PushText(rects, margin + 26.0f, margin + 13.0f,
			runtimeText("GREENFALL GUILD · LICENSED FIELD DISPATCH"), uiScale * 0.91f, kText);
		PushText(rects, vw - margin - 650.0f, margin + 18.0f,
			displayRuntimeText(dispatch.status), uiScale * 0.55f,
			dispatch.completed || dispatch.readyToReport ? green : activeColor);

		PushRect(rects, margin, headerBottom, leftW, footerTop - headerBottom, kPanel);
		PushText(rects, margin + 18.0f, headerBottom + 13.0f,
			runtimeText("YOUR SEAL CHANGES THE RESCUE METHOD"), uiScale * 0.63f, activeColor);
		const float listY = (std::max)(112.0f, vh * 0.14f);
		const float cardH = 110.0f;
		for (int index = 0; index < static_cast<int>(options.size()); ++index) {
			const auto& option = options[static_cast<size_t>(index)];
			const float y = listY + static_cast<float>(index) * (cardH + 9.0f);
			const bool selected = index == selectedIndex;
			const bool licensed = index < 3 && dispatch.routes[static_cast<size_t>(index)].licensed;
			const GameUiColor color = index < 3 ? routeColors[static_cast<size_t>(index)]
				: index == 3 ? green : kMutedText;
			PushRect(rects, margin + 14.0f, y, leftW - 28.0f, cardH,
				selected ? kOptionSelected : kOption);
			PushRect(rects, margin + 14.0f, y, 6.0f, cardH, color);
			PushRectOutline(rects, margin + 14.0f, y, leftW - 28.0f, cardH,
				selected || licensed ? 3.0f : 1.0f, selected || licensed ? color : kMutedText);
			if (index < 3) {
				const auto& cardRoute = dispatch.routes[static_cast<size_t>(index)];
				if (!PushItemThumbnail(rects, cardRoute.badgeItemId, margin + 28.0f, y + 13.0f,
					78.0f, color)) {
					PushRpgIcon(rects, cardRoute.iconKind, margin + 28.0f, y + 13.0f, 78.0f, color);
				}
				PushText(rects, margin + 120.0f, y + 11.0f,
					FitTextToWidth(displayRuntimeText(option.text), leftW - 170.0f, uiScale * 0.49f),
					uiScale * 0.49f, licensed ? kText : kMutedText);
				PushText(rects, margin + 120.0f, y + 45.0f,
					licensed ? runtimeText("ACTIVE LICENSE METHOD") : runtimeText("OTHER FIRST-SEAL METHOD"),
					uiScale * 0.40f, licensed ? green : color);
				float textY = y + 70.0f;
				for (const std::string& line : WrapTextToWidth(
					displayRuntimeText(cardRoute.professionAction), leftW - 166.0f,
					uiScale * 0.37f, 2u)) {
					PushText(rects, margin + 120.0f, textY, line,
						uiScale * 0.37f, licensed ? kMutedText : GameUiColor{ 0.40f, 0.43f, 0.46f, 1.0f });
					textY += 15.0f;
				}
			}
			else {
				if (index == 3 && !PushItemThumbnail(rects, dispatch.recordItemId,
					margin + 31.0f, y + 16.0f, 72.0f, color)) {
					PushRpgIcon(rects, "quest", margin + 31.0f, y + 16.0f, 72.0f, color);
				}
				else if (index == 4) {
					PushRpgIcon(rects, "map", margin + 37.0f, y + 25.0f, 54.0f, color);
				}
				PushText(rects, margin + 120.0f, y + 24.0f,
					FitTextToWidth(displayRuntimeText(option.text), leftW - 164.0f, uiScale * 0.52f),
					uiScale * 0.52f, option.enabled ? kText : kMutedText);
				float detailY = y + 58.0f;
				for (const std::string& line : WrapTextToWidth(displayRuntimeText(option.disabledFeedback),
					leftW - 164.0f, uiScale * 0.39f, 2u)) {
					PushText(rects, margin + 120.0f, detailY, line, uiScale * 0.39f, kMutedText);
					detailY += 15.0f;
				}
			}
		}

		PushRectOutline(rects, centerX, headerBottom, centerW, footerTop - headerBottom, 3.0f, activeColor);
		PushRect(rects, centerX + 8.0f, headerBottom + 8.0f, centerW - 16.0f, 44.0f,
			GameUiColor{ 0.02f, 0.04f, 0.06f, 0.88f });
		PushTextCenteredInBox(rects, centerX + 12.0f, headerBottom + 8.0f,
			centerW - 24.0f, 44.0f, runtimeText("RECEPTION -> WILD FOREST -> PELL -> REPORT"),
			uiScale * 0.45f, kText);
		PushRect(rects, centerX + 18.0f, footerTop - 202.0f, centerW - 36.0f, 170.0f,
			GameUiColor{ 0.02f, 0.04f, 0.055f, 0.91f });
		PushTextCentered(rects, centerX + 24.0f, footerTop - 184.0f, centerW - 48.0f,
			displayRuntimeText(dispatch.courierName), uiScale * 0.64f, kText);
		PushTextCentered(rects, centerX + 24.0f, footerTop - 147.0f, centerW - 48.0f,
			runtimeText("HOLLOW BELL COURIER · SHRINE OVERLOOK"), uiScale * 0.43f, cyan);
		float outcomeY = footerTop - 112.0f;
		for (const std::string& line : WrapTextToWidth(displayRuntimeText(dispatch.outcomeLine),
			centerW - 64.0f, uiScale * 0.41f, 4u)) {
			PushTextCentered(rects, centerX + 32.0f, outcomeY, centerW - 64.0f,
				line, uiScale * 0.41f, kMutedText);
			outcomeY += 17.0f;
		}

		PushRect(rects, rightX, headerBottom, rightW, footerTop - headerBottom, kPanel);
		PushRect(rects, rightX, headerBottom, 6.0f, footerTop - headerBottom, activeColor);
		PushText(rects, rightX + 24.0f, headerBottom + 15.0f,
			runtimeText("LIVE CONTRACT: ACTION, RISK AND CONSEQUENCE"), uiScale * 0.59f, activeColor);
		const std::array<std::pair<std::string, std::string>, 6> facts = {{
			{ runtimeText("FIELD METHOD"), displayRuntimeText(route.professionAction) },
			{ runtimeText("PREPARE"), displayRuntimeText(route.preparationLine) },
			{ runtimeText("FAILURE OR WITHDRAWAL"), displayRuntimeText(route.riskLine) },
			{ runtimeText("CURRENT EVIDENCE"), displayRuntimeText(dispatch.evidenceLine) },
			{ runtimeText("NEXT ACTION"), displayRuntimeText(dispatch.nextAction) },
			{ runtimeText("REPORT CONSEQUENCE"), displayRuntimeText(route.consequenceLine) }
		}};
		const std::array<GameUiColor, 6> colors = {{ activeColor, violet, ember, cyan, bronze, green }};
		float factY = headerBottom + 55.0f;
		for (size_t index = 0; index < facts.size(); ++index) {
			// Six fact cards must fit above the footer at 1280x800 logical resolution.
			// Keeping this budget explicit prevents the consequence card from being
			// hidden by the input legend on high-DPI fullscreen captures.
			const float factH = 84.0f;
			const GameUiColor color = colors[index];
			PushRect(rects, rightX + 22.0f, factY, rightW - 44.0f, factH,
				GameUiColor{ color.r * 0.10f, color.g * 0.10f, color.b * 0.10f, 0.94f });
			PushRect(rects, rightX + 22.0f, factY, 5.0f, factH, color);
			PushText(rects, rightX + 36.0f, factY + 7.0f, facts[index].first,
				uiScale * 0.39f, color);
			float valueY = factY + 31.0f;
			for (const std::string& line : WrapTextToWidth(facts[index].second,
				rightW - 78.0f, uiScale * 0.42f, 3u)) {
				PushText(rects, rightX + 36.0f, valueY, line, uiScale * 0.42f, kText);
				valueY += 16.0f;
			}
			factY += factH + 6.0f;
		}
		PushRect(rects, margin, footerTop + 8.0f, vw - margin * 2.0f,
			vh - footerTop - margin, kHeader);
		PushTextCenteredInBox(rects, margin + 12.0f, footerTop + 8.0f,
			vw - margin * 2.0f - 24.0f, vh - footerTop - margin,
			runtimeText("W/S SELECT   E / CLICK ACT   ESC CLOSE"), uiScale * 0.50f, kMutedText);
		return data;
	}

	if (mPanel == Panel::ProfessionRefinement) {
		const IsekaiSandboxProfessionRefinementFeedback refinement =
			BuildIsekaiSandboxProfessionRefinementFeedback();
		const std::vector<NoticeBoardOption> options = BuildProfessionRefinementOptions();
		const int selectedIndex = options.empty() ? 0 :
			(std::max)(0, (std::min)(mSelectedIndex, static_cast<int>(options.size()) - 1));
		const int optionIndex = (std::min)(selectedIndex, 1);
		const IsekaiSandboxProfessionRefinementOptionFeedback& selectedOption =
			refinement.options[static_cast<size_t>(optionIndex)];
		const float uiScale = (vw < 1300.0f ? 1.58f : 1.96f) *
			(mLanguage == GameUiLanguage::English ? 1.48f : 1.0f);
		const float margin = 28.0f;
		const float headerBottom = 110.0f;
		const float footerTop = vh - 70.0f;
		const float leftW = (std::min)(600.0f, vw * 0.42f);
		const float centerX = margin + leftW + 18.0f;
		const float centerW = vw * 0.235f;
		const float rightX = centerX + centerW + 18.0f;
		const float rightW = vw - margin - rightX;
		const GameUiColor deliberateColor = { 0.94f, 0.62f, 0.24f, 1.0f };
		const GameUiColor swiftColor = { 0.35f, 0.82f, 0.96f, 1.0f };
		const GameUiColor silver = { 0.72f, 0.83f, 0.86f, 1.0f };
		const GameUiColor green = { 0.34f, 0.90f, 0.62f, 1.0f };
		const GameUiColor violet = { 0.76f, 0.56f, 0.96f, 1.0f };
		const std::array<GameUiColor, 3> optionColors = {{ deliberateColor, swiftColor, kMutedText }};
		const GameUiColor activeColor = refinement.unlocked ? silver : deliberateColor;
		const GameUiColor scrim = { 0.008f, 0.016f, 0.025f, 0.84f };
		PushRect(rects, 0.0f, 0.0f, vw, headerBottom, scrim);
		PushRect(rects, 0.0f, headerBottom, centerX, footerTop - headerBottom, scrim);
		PushRect(rects, centerX + centerW, headerBottom, vw - centerX - centerW,
			footerTop - headerBottom, scrim);
		PushRect(rects, 0.0f, footerTop, vw, vh - footerTop, scrim);
		PushRect(rects, margin, margin, vw - margin * 2.0f, 64.0f, kHeader);
		PushRect(rects, margin, margin, 7.0f, 64.0f, activeColor);
		PushText(rects, margin + 26.0f, margin + 13.0f,
			runtimeText("GREENFALL GUILD · SILVER-SEAL ENGRAVING"), uiScale * 0.91f, kText);
		PushText(rects, vw - margin - 560.0f, margin + 18.0f,
			displayRuntimeText(refinement.practiceLine), uiScale * 0.58f,
			refinement.unlocked ? green : deliberateColor);

		PushRect(rects, margin, headerBottom, leftW, footerTop - headerBottom, kPanel);
		PushText(rects, margin + 18.0f, headerBottom + 13.0f,
			runtimeText("FIT ONE METHOD · THE OTHER STAYS AT RECEPTION"),
			uiScale * 0.62f, silver);
		const float listY = (std::max)(132.0f, vh * 0.18f);
		const float cardH = 176.0f;
		for (int index = 0; index < static_cast<int>(options.size()); ++index) {
			const NoticeBoardOption& option = options[static_cast<size_t>(index)];
			const float y = listY + static_cast<float>((std::min)(index, 2)) * (cardH + 12.0f);
			const float h = index < 2 ? cardH : 72.0f;
			const bool selected = index == selectedIndex;
			const GameUiColor color = optionColors[static_cast<size_t>((std::min)(index, 2))];
			PushRect(rects, margin + 14.0f, y + 5.0f, leftW - 28.0f, h, kPanelShadow);
			PushRect(rects, margin + 14.0f, y, leftW - 28.0f, h,
				selected ? GameUiColor{ color.r * 0.13f, color.g * 0.13f, color.b * 0.13f, 0.98f }
					: kOption);
			PushRect(rects, margin + 14.0f, y, 6.0f, h, color);
			PushRectOutline(rects, margin + 14.0f, y, leftW - 28.0f, h,
				selected ? 3.0f : 1.0f, selected ? color : kMutedText);
			if (index < 2) {
				const auto& card = refinement.options[static_cast<size_t>(index)];
				PushRpgIcon(rects, card.iconKind, margin + 28.0f, y + 28.0f, 92.0f,
					option.enabled || card.selected ? color : kMutedText);
				if (card.selected) {
					PushRect(rects, margin + 35.0f, y + 127.0f, 78.0f, 24.0f, green);
					PushTextCenteredInBox(rects, margin + 35.0f, y + 127.0f, 78.0f, 24.0f,
						runtimeText("FITTED"), uiScale * 0.39f, kPanel);
				}
				PushText(rects, margin + 140.0f, y + 12.0f,
					FitTextToWidth(displayRuntimeText(option.text), leftW - 190.0f, uiScale * 0.55f),
					uiScale * 0.55f, option.enabled || card.selected ? kText : kMutedText);
				float textY = y + 47.0f;
				for (const std::string& line : WrapTextToWidth(displayRuntimeText(card.fantasyLine),
					leftW - 190.0f, uiScale * 0.43f, 3u)) {
					PushText(rects, margin + 140.0f, textY, line, uiScale * 0.43f, kMutedText);
					textY += 17.0f;
				}
				float costY = y + 101.0f;
				for (const std::string& line : WrapTextToWidth(displayRuntimeText(card.costLine),
					leftW - 190.0f, uiScale * 0.36f, 2u)) {
					PushText(rects, margin + 140.0f, costY, line, uiScale * 0.36f, color);
					costY += 15.0f;
				}
				float consequenceY = y + 140.0f;
				for (const std::string& line : WrapTextToWidth(displayRuntimeText(card.consequenceLine),
					leftW - 190.0f, uiScale * 0.36f, 2u)) {
					PushText(rects, margin + 140.0f, consequenceY, line, uiScale * 0.36f,
						option.enabled || card.selected ? green : kRangeBad);
					consequenceY += 15.0f;
				}
			}
			else {
				PushRpgIcon(rects, "map", margin + 30.0f, y + 10.0f, 50.0f, color);
				PushText(rects, margin + 98.0f, y + 20.0f,
					displayRuntimeText(option.text), uiScale * 0.54f, kText);
				PushText(rects, margin + 98.0f, y + 47.0f,
					displayRuntimeText(option.disabledFeedback), uiScale * 0.39f, kMutedText);
			}
		}

		PushRectOutline(rects, centerX, headerBottom, centerW, footerTop - headerBottom,
			3.0f, silver);
		PushRect(rects, centerX + 8.0f, headerBottom + 8.0f, centerW - 16.0f, 44.0f,
			GameUiColor{ 0.02f, 0.04f, 0.06f, 0.88f });
		PushTextCenteredInBox(rects, centerX + 12.0f, headerBottom + 8.0f,
			centerW - 24.0f, 44.0f, runtimeText("THE RECEPTIONIST RECUTS THE SAME G KEY"),
			uiScale * 0.45f, kText);
		const std::string badgeId = refinement.path == IsekaiSandboxAdventurerLicensePath::Vanguard
			? "greenfall_vanguard_license_badge"
			: refinement.path == IsekaiSandboxAdventurerLicensePath::Surveyor
				? "greenfall_surveyor_license_badge"
				: "greenfall_quartermaster_license_badge";
		if (!PushItemThumbnail(rects, badgeId, centerX + centerW - 116.0f,
			headerBottom + 68.0f, 88.0f, silver)) {
			PushRpgIcon(rects, "shield", centerX + centerW - 116.0f,
				headerBottom + 68.0f, 88.0f, silver);
		}
		float loadoutY = headerBottom + 78.0f;
		for (const std::string& line : WrapTextToWidth(
			displayRuntimeText(refinement.currentLoadoutLine), centerW - 158.0f,
			uiScale * 0.43f, 3u)) {
			PushText(rects, centerX + 24.0f, loadoutY, line, uiScale * 0.43f,
				refinement.selectedRefinement == IsekaiSandboxProfessionRefinement::None
					? kMutedText : green);
			loadoutY += 17.0f;
		}
		PushRect(rects, centerX + 18.0f, footerTop - 212.0f, centerW - 36.0f, 180.0f,
			GameUiColor{ 0.02f, 0.04f, 0.055f, 0.92f });
		if (refinement.path == IsekaiSandboxAdventurerLicensePath::Vanguard &&
			refinement.loanGuardIssued) {
			PushItemThumbnail(rects, "greenfall_loan_buckler",
				centerX + 34.0f, footerTop - 190.0f, 92.0f,
				refinement.loanGuardEquipped ? green : deliberateColor);
			PushText(rects, centerX + 142.0f, footerTop - 179.0f,
				runtimeText("GUILD LOAN BUCKLER"), uiScale * 0.47f, kText);
			float guardStatusY = footerTop - 151.0f;
			for (const std::string& line : WrapTextToWidth(
				refinement.loanGuardEquipped ? runtimeText("EQUIPPED IN OFF-HAND")
					: runtimeText("IN PACK · EQUIP BEFORE FIELD USE"),
				centerW - 174.0f, uiScale * 0.37f, 3u)) {
				PushText(rects, centerX + 142.0f, guardStatusY, line,
					uiScale * 0.37f, refinement.loanGuardEquipped ? green : deliberateColor);
				guardStatusY += 15.0f;
			}
		}
		else {
			PushTextCentered(rects, centerX + 28.0f, footerTop - 182.0f, centerW - 56.0f,
				runtimeText("NO EXTRA EQUIPMENT REQUIRED"), uiScale * 0.47f, silver);
		}
		float nextY = footerTop - 92.0f;
		for (const std::string& line : WrapTextToWidth(displayRuntimeText(refinement.nextFieldLine),
			centerW - 64.0f, uiScale * 0.42f, 3u)) {
			PushTextCentered(rects, centerX + 32.0f, nextY, centerW - 64.0f,
				line, uiScale * 0.42f, kMutedText);
			nextY += 17.0f;
		}

		PushRect(rects, rightX, headerBottom, rightW, footerTop - headerBottom, kPanel);
		PushRect(rects, rightX, headerBottom, 6.0f, footerTop - headerBottom,
			optionIndex == 0 ? deliberateColor : swiftColor);
		PushText(rects, rightX + 24.0f, headerBottom + 15.0f,
			runtimeText("WHAT THIS CHOICE CHANGES IN THE FIELD"), uiScale * 0.59f,
			optionIndex == 0 ? deliberateColor : swiftColor);
		const std::array<std::pair<std::string, std::string>, 5> facts = {{
			{ runtimeText("TACTICAL IDENTITY"), displayRuntimeText(selectedOption.fantasyLine) },
			{ runtimeText("VALID FIELD CONDITION"), displayRuntimeText(selectedOption.conditionLine) },
			{ runtimeText("TIMING AND COST"), displayRuntimeText(selectedOption.costLine) },
			{ runtimeText("FIELD RESULT"), displayRuntimeText(selectedOption.consequenceLine) },
			{ runtimeText("CURRENT GUILD VERDICT"), displayRuntimeText(refinement.feedbackText) }
		}};
		const std::array<GameUiColor, 5> factColors = {{
			violet, swiftColor, deliberateColor, green, silver
		}};
		float factY = headerBottom + 55.0f;
		for (size_t index = 0; index < facts.size(); ++index) {
			const float factH = 100.0f;
			const GameUiColor color = factColors[index];
			PushRect(rects, rightX + 22.0f, factY, rightW - 44.0f, factH,
				GameUiColor{ color.r * 0.10f, color.g * 0.10f, color.b * 0.10f, 0.94f });
			PushRect(rects, rightX + 22.0f, factY, 5.0f, factH, color);
			PushText(rects, rightX + 36.0f, factY + 7.0f, facts[index].first,
				uiScale * 0.39f, color);
			float valueY = factY + 31.0f;
			for (const std::string& line : WrapTextToWidth(facts[index].second,
				rightW - 78.0f, uiScale * 0.42f, 4u)) {
				PushText(rects, rightX + 36.0f, valueY, line, uiScale * 0.42f, kText);
				valueY += 16.0f;
			}
			factY += factH + 7.0f;
		}
		PushRect(rects, margin, footerTop + 8.0f, vw - margin * 2.0f,
			vh - footerTop - margin, kHeader);
		PushTextCenteredInBox(rects, margin + 12.0f, footerTop + 8.0f,
			vw - margin * 2.0f - 24.0f, vh - footerTop - margin,
			runtimeText("W/S SELECT   E / CLICK ENGRAVE   ESC CLOSE"),
			uiScale * 0.50f, kMutedText);
		return data;
	}

	if (mPanel == Panel::SilverCommission) {
		const IsekaiSandboxSilverCommissionFeedback commission =
			BuildIsekaiSandboxSilverCommissionFeedback();
		const std::vector<NoticeBoardOption> options = BuildSilverCommissionOptions();
		const int selectedIndex = options.empty() ? 0 :
			(std::max)(0, (std::min)(mSelectedIndex, static_cast<int>(options.size()) - 1));
		const float uiScale = (vw < 1300.0f ? 1.54f : 1.92f) *
			(mLanguage == GameUiLanguage::English ? 1.48f : 1.0f);
		const float margin = 28.0f;
		const float headerBottom = 110.0f;
		const float footerTop = vh - 70.0f;
		const float leftW = (std::min)(500.0f, vw * 0.36f);
		const float centerX = margin + leftW + 18.0f;
		const float centerW = vw * 0.28f;
		const float rightX = centerX + centerW + 18.0f;
		const float rightW = vw - margin - rightX;
		const GameUiColor silver = { 0.72f, 0.84f, 0.88f, 1.0f };
		const GameUiColor amber = { 0.96f, 0.64f, 0.22f, 1.0f };
		const GameUiColor cyan = { 0.36f, 0.84f, 0.96f, 1.0f };
		const GameUiColor green = { 0.34f, 0.92f, 0.62f, 1.0f };
		const GameUiColor red = { 0.96f, 0.39f, 0.29f, 1.0f };
		const GameUiColor violet = { 0.78f, 0.55f, 0.96f, 1.0f };
		const GameUiColor caseColor = commission.caseKind == IsekaiSandboxSilverCommissionCase::RoadThreat
			? red : commission.caseKind == IsekaiSandboxSilverCommissionCase::SupplyShortage
			? amber : violet;
		const GameUiColor scrim = { 0.007f, 0.014f, 0.022f, 0.85f };
		PushRect(rects, 0.0f, 0.0f, vw, headerBottom, scrim);
		PushRect(rects, 0.0f, headerBottom, centerX, footerTop - headerBottom, scrim);
		PushRect(rects, centerX + centerW, headerBottom, vw - centerX - centerW,
			footerTop - headerBottom, scrim);
		PushRect(rects, 0.0f, footerTop, vw, vh - footerTop, scrim);
		PushRect(rects, margin, margin, vw - margin * 2.0f, 64.0f, kHeader);
		PushRect(rects, margin, margin, 7.0f, 64.0f, caseColor);
		PushText(rects, margin + 26.0f, margin + 13.0f,
			displayRuntimeText(commission.title), uiScale * 0.86f, kText);
		PushText(rects, vw - margin - 630.0f, margin + 18.0f,
			displayRuntimeText(commission.status), uiScale * 0.51f,
			commission.readyToReport ? green : caseColor);

		// Left: one causal case plus tactile action cards. This is deliberately not a
		// generic quest list: the icon, snapshot and reason explain why this case exists.
		PushRect(rects, margin, headerBottom, leftW, footerTop - headerBottom, kPanel);
		PushRect(rects, margin, headerBottom, 6.0f, footerTop - headerBottom, caseColor);
		PushText(rects, margin + 22.0f, headerBottom + 15.0f,
			runtimeText("WHY THIS COMMISSION EXISTS NOW"), uiScale * 0.58f, caseColor);
		PushRect(rects, margin + 18.0f, headerBottom + 54.0f, leftW - 36.0f, 164.0f,
			GameUiColor{ caseColor.r * 0.10f, caseColor.g * 0.10f, caseColor.b * 0.10f, 0.95f });
		PushRectOutline(rects, margin + 18.0f, headerBottom + 54.0f, leftW - 36.0f,
			164.0f, 2.0f, caseColor);
		PushRpgIcon(rects, commission.iconKind, margin + 36.0f, headerBottom + 82.0f, 96.0f, caseColor);
		PushText(rects, margin + 152.0f, headerBottom + 67.0f,
			displayRuntimeText(commission.caseName), uiScale * 0.76f, kText);
		float whyY = headerBottom + 109.0f;
		for (const std::string& line : WrapTextToWidth(displayRuntimeText(commission.whyNowLine),
			leftW - 190.0f, uiScale * 0.41f, 4u)) {
			PushText(rects, margin + 152.0f, whyY, line, uiScale * 0.41f, kMutedText);
			whyY += 17.0f;
		}
		PushRect(rects, margin + 18.0f, headerBottom + 232.0f, leftW - 36.0f, 94.0f,
			GameUiColor{ 0.02f, 0.05f, 0.065f, 0.96f });
		PushText(rects, margin + 32.0f, headerBottom + 242.0f,
			runtimeText("FROZEN WORLD SNAPSHOT"), uiScale * 0.42f, cyan);
		float snapshotY = headerBottom + 270.0f;
		for (const std::string& line : WrapTextToWidth(displayRuntimeText(commission.worldStateLine),
			leftW - 64.0f, uiScale * 0.43f, 3u)) {
			PushText(rects, margin + 32.0f, snapshotY, line, uiScale * 0.43f, kText);
			snapshotY += 17.0f;
		}
		const float cardW = leftW;
		const float cardH = 92.0f;
		const float gap = 10.0f;
		const float listY = footerTop - 18.0f -
			static_cast<float>(options.size()) * (cardH + gap);
		for (int index = 0; index < static_cast<int>(options.size()); ++index) {
			const NoticeBoardOption& option = options[static_cast<size_t>(index)];
			const float y = listY + static_cast<float>(index) * (cardH + gap);
			const bool selected = index == selectedIndex;
			const GameUiColor actionColor = index + 1 == static_cast<int>(options.size())
				? silver : option.action == GameUiActionKind::SilverCommissionReport
				? green : option.action == GameUiActionKind::SilverCommissionWithdraw ? red : caseColor;
			PushRect(rects, 42.0f, y + 4.0f, cardW, cardH, kPanelShadow);
			PushRect(rects, 42.0f, y, cardW, cardH, selected ? kOptionSelected : kOption);
			PushRect(rects, 42.0f, y, 6.0f, cardH, actionColor);
			PushRectOutline(rects, 42.0f, y, cardW, cardH,
				selected ? 3.0f : 1.0f, selected ? actionColor : kMutedText);
			PushRpgIcon(rects, index + 1 == static_cast<int>(options.size()) ? "map" :
				option.action == GameUiActionKind::SilverCommissionReport ? "quest" : "seal",
				56.0f, y + 18.0f, 56.0f, actionColor);
			PushText(rects, 126.0f, y + 13.0f,
				FitTextToWidth(displayRuntimeText(option.text), cardW - 102.0f, uiScale * 0.50f),
				uiScale * 0.50f, option.enabled ? kText : kMutedText);
			float detailY = y + 48.0f;
			for (const std::string& line : WrapTextToWidth(displayRuntimeText(option.disabledFeedback),
				cardW - 104.0f, uiScale * 0.36f, 2u)) {
				PushText(rects, 126.0f, detailY, line, uiScale * 0.36f,
					option.enabled ? actionColor : kMutedText);
				detailY += 15.0f;
			}
		}

		// Center: the receptionist remains physically visible behind two graphical
		// evidence seals, making the person and the formal report route legible.
		PushRectOutline(rects, centerX, headerBottom, centerW, footerTop - headerBottom,
			3.0f, silver);
		PushRect(rects, centerX + 8.0f, headerBottom + 8.0f, centerW - 16.0f, 44.0f,
			GameUiColor{ 0.02f, 0.04f, 0.06f, 0.88f });
		PushTextCenteredInBox(rects, centerX + 12.0f, headerBottom + 8.0f,
			centerW - 24.0f, 44.0f,
			runtimeText("SIGN -> TWO FIELD RECORDS -> REPORT"), uiScale * 0.45f, kText);
		const float evidenceX = centerX + 22.0f;
		const float evidenceW = centerW - 44.0f;
		const std::array<std::pair<std::string, bool>, 2> evidence = {{
			{ "shield", commission.techniqueVerified },
			{ commission.iconKind, commission.siteConfirmed }
		}};
		const std::array<std::string, 2> evidenceTitles = {{
			commission.techniqueProgressLine, commission.siteProgressLine
		}};
		for (size_t index = 0; index < evidence.size(); ++index) {
			const float y = headerBottom + 82.0f + static_cast<float>(index) * 176.0f;
			const GameUiColor evidenceColor = evidence[index].second ? green :
				(index == 0 ? cyan : caseColor);
			PushRect(rects, evidenceX, y, evidenceW, 142.0f,
				GameUiColor{ evidenceColor.r * 0.09f, evidenceColor.g * 0.09f, evidenceColor.b * 0.09f, 0.90f });
			PushRectOutline(rects, evidenceX, y, evidenceW, 142.0f, 2.0f, evidenceColor);
			PushRpgIcon(rects, evidence[index].first, evidenceX + 22.0f, y + 24.0f, 88.0f, evidenceColor);
			PushText(rects, evidenceX + 128.0f, y + 24.0f,
				index == 0 ? runtimeText("PROFESSION PROOF") : runtimeText("PHYSICAL SITE RECORD"),
				uiScale * 0.48f, evidenceColor);
			float evidenceY = y + 61.0f;
			for (const std::string& line : WrapTextToWidth(displayRuntimeText(evidenceTitles[index]),
				evidenceW - 158.0f, uiScale * 0.40f, 3u)) {
				PushText(rects, evidenceX + 128.0f, evidenceY, line, uiScale * 0.40f,
					evidence[index].second ? green : kText);
				evidenceY += 16.0f;
			}
			PushRect(rects, evidenceX + evidenceW - 58.0f, y + 92.0f, 34.0f, 28.0f,
				evidence[index].second ? green : kOption);
			PushTextCenteredInBox(rects, evidenceX + evidenceW - 58.0f, y + 92.0f,
				34.0f, 28.0f, evidence[index].second ? runtimeText("1/1") : runtimeText("0/1"),
				uiScale * 0.38f, evidence[index].second ? kPanel : kMutedText);
		}
		PushRect(rects, centerX + 22.0f, footerTop - 132.0f, centerW - 44.0f, 100.0f,
			GameUiColor{ 0.02f, 0.04f, 0.055f, 0.92f });
		PushTextCentered(rects, centerX + 34.0f, footerTop - 114.0f, centerW - 68.0f,
			displayRuntimeText(commission.timeLine), uiScale * 0.49f,
			commission.readyToReport ? green : amber);
		float nextY = footerTop - 79.0f;
		for (const std::string& line : WrapTextToWidth(displayRuntimeText(commission.nextAction),
			centerW - 72.0f, uiScale * 0.40f, 3u)) {
			PushTextCentered(rects, centerX + 36.0f, nextY, centerW - 72.0f,
				line, uiScale * 0.40f, kMutedText);
			nextY += 16.0f;
		}

		// Right: semantic fact cards keep location, method, stakes and payoff visible
		// without folding any of them into a decorative placeholder.
		PushRect(rects, rightX, headerBottom, rightW, footerTop - headerBottom, kPanel);
		PushRect(rects, rightX, headerBottom, 6.0f, footerTop - headerBottom, caseColor);
		PushText(rects, rightX + 24.0f, headerBottom + 15.0f,
			runtimeText("WHERE, HOW, RISK AND WORLD PAYOFF"), uiScale * 0.55f, caseColor);
		const std::array<std::pair<std::string, std::string>, 5> facts = {{
			{ runtimeText("DESIGNATED LOCATION"), displayRuntimeText(commission.locationLine) },
			{ runtimeText("YOUR ENGRAVED METHOD"), displayRuntimeText(commission.professionLine) },
			{ runtimeText("TIME PRESSURE"), displayRuntimeText(commission.timeLine) },
			{ runtimeText("FAILURE OR WITHDRAWAL"), displayRuntimeText(commission.failureLine) },
			{ runtimeText("REPORT CONSEQUENCE"), displayRuntimeText(commission.consequenceLine) }
		}};
		const std::array<GameUiColor, 5> factColors = {{ caseColor, cyan, amber, red, green }};
		float factY = headerBottom + 55.0f;
		for (size_t index = 0; index < facts.size(); ++index) {
			const float factH = 96.0f;
			const GameUiColor color = factColors[index];
			PushRect(rects, rightX + 22.0f, factY, rightW - 44.0f, factH,
				GameUiColor{ color.r * 0.09f, color.g * 0.09f, color.b * 0.09f, 0.95f });
			PushRect(rects, rightX + 22.0f, factY, 5.0f, factH, color);
			PushText(rects, rightX + 36.0f, factY + 7.0f, facts[index].first,
				uiScale * 0.38f, color);
			float valueY = factY + 31.0f;
			for (const std::string& line : WrapTextToWidth(facts[index].second,
				rightW - 78.0f, uiScale * 0.40f, 3u)) {
				PushText(rects, rightX + 36.0f, valueY, line, uiScale * 0.40f, kText);
				valueY += 16.0f;
			}
			factY += factH + 7.0f;
		}
		PushRect(rects, margin, footerTop + 8.0f, vw - margin * 2.0f,
			vh - footerTop - margin, kHeader);
		PushTextCenteredInBox(rects, margin + 12.0f, footerTop + 8.0f,
			vw - margin * 2.0f - 24.0f, vh - footerTop - margin,
			runtimeText("W/S SELECT   E / CLICK ACT   ESC CLOSE"),
			uiScale * 0.49f, kMutedText);
		return data;
	}

	if (mPanel == Panel::CompanionFieldAccord) {
		const IsekaiSandboxCompanionFieldAccordFeedback accord = BuildIsekaiSandboxCompanionFieldAccordFeedback();
		const IsekaiSandboxNamedCompanionFeedback companion = BuildIsekaiSandboxNamedCompanionFeedback();
		const std::vector<NoticeBoardOption> options = BuildCompanionFieldAccordOptions();
		const int selectedIndex = options.empty() ? 0 :
			(std::clamp)(mSelectedIndex, 0, static_cast<int>(options.size()) - 1);
		const auto tr = [&](const char* zh, const char* en, const char* ja) -> std::string {
			return mLanguage == GameUiLanguage::English ? en :
				(mLanguage == GameUiLanguage::Japanese ? ja : zh);
		};
		// The Latin atlas uses an 8px source cell while the CJK atlas uses a 16px
		// cell. Equal numeric scale therefore made English roughly half the
		// perceived size in this dense three-column RPG panel. Compensate at the
		// panel level so every language meets the same readable visual hierarchy.
		const float baseUiScale = vw < 1300.0f ? 1.56f : 1.98f;
		const float uiScale = baseUiScale *
			(mLanguage == GameUiLanguage::English ? 1.90f : 1.0f);
		const float margin = 28.0f;
		const float headerBottom = 112.0f;
		const float footerTop = vh - 70.0f;
		const float leftW = (std::min)(650.0f, vw * 0.40f);
		const float centerX = margin + leftW + 18.0f;
		const float centerW = vw * 0.245f;
		const float rightX = centerX + centerW + 18.0f;
		const float rightW = vw - margin - rightX;
		const GameUiColor blue = { 0.30f, 0.76f, 1.0f, 1.0f };
		const GameUiColor orange = { 1.0f, 0.64f, 0.25f, 1.0f };
		const GameUiColor green = { 0.34f, 0.94f, 0.60f, 1.0f };
		const GameUiColor red = { 1.0f, 0.38f, 0.30f, 1.0f };
		const std::array<GameUiColor, 3> roleColors = {{ blue, orange, green }};
		const int roleIndex = accord.role == IsekaiSandboxCompanionFieldRole::Roadguard ? 0 :
			accord.role == IsekaiSandboxCompanionFieldRole::Trailstriker ? 1 :
			accord.role == IsekaiSandboxCompanionFieldRole::FieldMedic ? 2 : (std::min)(selectedIndex, 2);
		const IsekaiSandboxCompanionFieldRole role = roleIndex == 0 ? IsekaiSandboxCompanionFieldRole::Roadguard :
			roleIndex == 1 ? IsekaiSandboxCompanionFieldRole::Trailstriker : IsekaiSandboxCompanionFieldRole::FieldMedic;
		const GameUiColor roleColor = roleColors[static_cast<size_t>(roleIndex)];
		const std::string roleIcon = roleIndex == 0 ? "patchwork_ward_kit" :
			roleIndex == 1 ? "moonpath_survey_folio" : "greenfall_soothing_tonic";
		const std::string roleName = roleIndex == 0 ? tr("守路搭档", "ROADGUARD PARTNER", "街道護衛の相棒") :
			roleIndex == 1 ? tr("月径突袭手", "MOONPATH TRAILSTRIKER", "月径の急襲手") :
			tr("行路救护员", "FIELD MEDIC", "旅路の衛生兵");

		const GameUiColor scrim = { 0.006f, 0.014f, 0.022f, 0.84f };
		PushRect(rects, 0.0f, 0.0f, vw, headerBottom, scrim);
		PushRect(rects, 0.0f, headerBottom, centerX, footerTop - headerBottom, scrim);
		PushRect(rects, centerX + centerW, headerBottom, vw - centerX - centerW, footerTop - headerBottom, scrim);
		PushRect(rects, 0.0f, footerTop, vw, vh - footerTop, scrim);
		PushRect(rects, margin, margin, vw - margin * 2.0f, 66.0f, kHeader);
		PushRect(rects, margin, margin, 8.0f, 66.0f, roleColor);
		PushText(rects, margin + 26.0f, margin + 11.0f,
			tr("妮娅的野外职责协定", "NIA'S FIELD ACCORD", "ニアの野外役割協定"), uiScale * 0.94f, kText);
		PushText(rects, vw - margin - 610.0f, margin + 17.0f,
			tr("护符", "WARD", "護符") + " " + std::to_string(accord.partyWardKits) + "   " +
			tr("药剂", "TONIC", "薬") + " " + std::to_string(accord.partySoothingTonics) + "   " +
			tr("草药", "HERB", "薬草") + " " + std::to_string(accord.partyWildHerbs) + "   " +
			tr("羁绊", "BOND", "絆") + " " + std::to_string(accord.bond), uiScale * 0.58f, roleColor);

		PushRect(rects, margin, headerBottom, leftW, footerTop - headerBottom, kPanel);
		PushRect(rects, margin, headerBottom, 6.0f, footerTop - headerBottom, roleColor);
		PushText(rects, margin + 20.0f, headerBottom + 14.0f,
			accord.certified ? tr("已认证职责", "CERTIFIED DUTY", "認定済み役割") :
			accord.active ? tr("试行中的共同约定", "ACTIVE FIELD TRIAL", "試行中の共同協定") :
			tr("选择谁承担哪种风险", "CHOOSE WHO CARRIES WHICH RISK", "誰がどの危険を担うか"),
			uiScale * 0.64f, roleColor);
		const float listX = margin;
		const float listY = (std::max)(174.0f, vh * 0.21f);
		if (!accord.active && !accord.certified) {
			const float cardH = 164.0f;
			for (int index = 0; index < static_cast<int>(options.size()); ++index) {
				const NoticeBoardOption& option = options[static_cast<size_t>(index)];
				const float y = listY + static_cast<float>(index) * (cardH + 12.0f);
				const bool selected = index == selectedIndex;
				const GameUiColor color = roleColors[static_cast<size_t>((std::min)(index, 2))];
				const std::string icon = index == 0 ? "patchwork_ward_kit" :
					index == 1 ? "moonpath_survey_folio" : "greenfall_soothing_tonic";
				PushRect(rects, listX + 14.0f, y + 5.0f, leftW - 28.0f, cardH, kPanelShadow);
				PushRect(rects, listX + 14.0f, y, leftW - 28.0f, cardH, selected ? kOptionSelected : kOption);
				PushRect(rects, listX + 14.0f, y, 7.0f, cardH, color);
				PushRectOutline(rects, listX + 14.0f, y, leftW - 28.0f, cardH,
					selected ? 3.0f : 1.0f, selected ? color : kMutedText);
				PushItemThumbnail(rects, icon, listX + 32.0f, y + 27.0f, 100.0f,
					option.enabled ? color : kMutedText);
				PushText(rects, listX + 152.0f, y + 14.0f, displayRuntimeText(option.text),
					uiScale * 0.58f, option.enabled ? kText : kMutedText);
				float ty = y + 58.0f;
				for (const std::string& line : WrapTextToWidth(displayRuntimeText(option.disabledFeedback),
					leftW - 194.0f, uiScale * 0.43f, 4u)) {
					PushText(rects, listX + 152.0f, ty, line, uiScale * 0.43f, option.enabled ? color : red);
					ty += 18.0f;
				}
			}
		}
		else {
			const float heroY = listY;
			PushRect(rects, listX + 14.0f, heroY, leftW - 28.0f, 218.0f, kOption);
			PushRect(rects, listX + 14.0f, heroY, 7.0f, 218.0f, roleColor);
			PushRectOutline(rects, listX + 14.0f, heroY, leftW - 28.0f, 218.0f, 2.0f, roleColor);
			PushItemThumbnail(rects, roleIcon, listX + 34.0f, heroY + 30.0f, 145.0f, roleColor);
			PushText(rects, listX + 200.0f, heroY + 24.0f, roleName, uiScale * 0.70f, kText);
			PushText(rects, listX + 200.0f, heroY + 67.0f,
				accord.certified ? tr("永久认证", "PERSISTENTLY CERTIFIED", "永続認定") :
				tr("真实战斗试行", "REAL-COMBAT TRIAL", "実戦試行"), uiScale * 0.48f, roleColor);
			const float barX = listX + 200.0f;
			const float barY = heroY + 112.0f;
			const float barW = leftW - 238.0f;
			const float progress = accord.certified ? 1.0f : accord.proofRequired > 0
				? static_cast<float>(accord.proofCount) / static_cast<float>(accord.proofRequired) : 0.0f;
			PushRect(rects, barX, barY, barW, 36.0f, kPanelShadow);
			PushRect(rects, barX, barY, barW * (std::clamp)(progress, 0.0f, 1.0f), 36.0f,
				GameUiColor{ roleColor.r, roleColor.g, roleColor.b, 0.40f });
			PushRectOutline(rects, barX, barY, barW, 36.0f, 1.5f, roleColor);
			PushTextCenteredInBox(rects, barX, barY, barW, 36.0f,
				accord.certified ? tr("职责已写入档案", "DUTY ENTERED IN RECORD", "役割を記録済み") :
				tr("实证 ", "PROOF ", "証明 ") + std::to_string(accord.proofCount) + "/" +
					std::to_string(accord.proofRequired), uiScale * 0.46f, roleColor);
			const float actionY = heroY + 246.0f;
			for (int index = 0; index < static_cast<int>(options.size()); ++index) {
				const NoticeBoardOption& option = options[static_cast<size_t>(index)];
				const float y = actionY + static_cast<float>(index) * 128.0f;
				const bool selected = index == selectedIndex;
				const GameUiColor color = option.action == GameUiActionKind::CompanionFieldAccordWithdraw ? red : roleColor;
				PushRect(rects, listX + 14.0f, y, leftW - 28.0f, 116.0f, selected ? kOptionSelected : kOption);
				PushRectOutline(rects, listX + 14.0f, y, leftW - 28.0f, 116.0f,
					selected ? 3.0f : 1.0f, option.enabled ? color : kMutedText);
				PushRpgIcon(rects, option.action == GameUiActionKind::CompanionFieldAccordWithdraw ? "retreat" : "bond",
					listX + 30.0f, y + 27.0f, 58.0f, option.enabled ? color : kMutedText);
				PushText(rects, listX + 104.0f, y + 12.0f, displayRuntimeText(option.text),
					uiScale * 0.50f, option.enabled ? kText : kMutedText);
				float ty = y + 48.0f;
				for (const std::string& line : WrapTextToWidth(displayRuntimeText(option.disabledFeedback),
					leftW - 146.0f, uiScale * 0.38f, 3u)) {
					PushText(rects, listX + 104.0f, ty, line, uiScale * 0.38f, option.enabled ? color : kMutedText);
					ty += 16.0f;
				}
			}
		}

		PushRectOutline(rects, centerX, headerBottom, centerW, footerTop - headerBottom, 3.0f, roleColor);
		PushRect(rects, centerX + 10.0f, headerBottom + 10.0f, centerW - 20.0f, 46.0f,
			GameUiColor{ 0.01f, 0.03f, 0.045f, 0.78f });
		PushTextCenteredInBox(rects, centerX + 12.0f, headerBottom + 10.0f, centerW - 24.0f, 46.0f,
			tr("协定搭档 · 当前装备", "ACCORD PARTNER · CURRENT KIT", "協定相手・現在の装備"),
			uiScale * 0.48f, kText);
		PushRect(rects, centerX + 18.0f, footerTop - 154.0f, centerW - 36.0f, 122.0f,
			GameUiColor{ 0.01f, 0.03f, 0.045f, 0.86f });
		PushTextCentered(rects, centerX + 24.0f, footerTop - 138.0f, centerW - 48.0f,
			displayRuntimeText(companion.name), uiScale * 0.82f, kText);
		PushTextCentered(rects, centerX + 24.0f, footerTop - 101.0f, centerW - 48.0f,
			roleName, uiScale * 0.56f, roleColor);
		PushTextCentered(rects, centerX + 24.0f, footerTop - 67.0f, centerW - 48.0f,
			accord.failed ? tr("上次：妮娅倒下，训练物资不退", "LAST: NIA DOWNED · NO REFUND", "前回：ニア戦闘不能・返却なし") :
			tr("她已审核你的领导力，剩余部分可签字", "SHE REVIEWED YOUR LEADERSHIP; SURVIVING PARTS MAY SIGN", "統率を審査済み。残存部分は署名可能"),
			uiScale * 0.38f, accord.failed ? red : kMutedText);

		std::string cost;
		std::string proof;
		std::string behavior;
		std::string risk;
		if (role == IsekaiSandboxCompanionFieldRole::Roadguard) {
			cost = tr("立即消耗 1 份拼补护符包；队伍当前持有 ", "Immediately spends 1 Ward Kit; party owns ", "護符キット1個を即消費。所持 ") + std::to_string(accord.partyWardKits);
			proof = tr("在你 4 米内真实承受 2 次敌击；当前 ", "Take 2 real enemy hits within 4m of you; current ", "あなたの4m以内で実敵の攻撃を2回受ける。現在 ") + std::to_string(accord.proofCount) + "/2";
			behavior = tr("盾装模型 · 110 生命 · 近距跟随 · 14 米索敌 · 7 伤害 / 1.18 秒", "Shield model · 110 health · close follow · 14m aggro · 7 damage / 1.18s", "盾装備・体力110・近距離追従・索敵14m・7ダメージ/1.18秒");
			risk = tr("输出和追敌较弱。试行中倒下即失败，护符不退；可在营火撤销。", "Lower damage and pursuit. Downed means failure; no kit refund. Withdraw at camp.", "火力と追撃は低い。戦闘不能で失敗、護符返却なし。焚き火で撤回可能。");
		}
		else if (role == IsekaiSandboxCompanionFieldRole::Trailstriker) {
			cost = tr("不消耗物品；训练成本是轻装的真实战败风险。", "No item cost; lighter armor carries the real defeat risk.", "物資不要。軽装による実際の敗北リスクが費用。");
			proof = tr("妮娅对真实敌人成功造成 3 次伤害；当前 ", "Nia damages real enemies 3 times; current ", "ニアが実敵へ3回の有効打。現在 ") + std::to_string(accord.proofCount) + "/3";
			behavior = tr("突袭装模型 · 76 生命 · 22 米追敌 · 2.90 米/秒 · 13 伤害 / 0.72 秒", "Skirmisher model · 76 health · 22m pursuit · 2.90m/s · 13 damage / 0.72s", "急襲装備・体力76・追撃22m・2.90m/秒・13ダメージ/0.72秒");
			risk = tr("远索敌容易冲过头。试行中倒下即失败；可在营火无退款撤销。", "Long pursuit can overextend her. Downed means failure; withdraw at camp without refund.", "長い追撃で突出しやすい。戦闘不能で失敗。返却なしで撤回可能。");
		}
		else {
			cost = tr("立即消耗 1 瓶舒缓药剂；队伍当前持有 ", "Immediately spends 1 Soothing Tonic; party owns ", "鎮静薬1本を即消費。所持 ") + std::to_string(accord.partySoothingTonics);
			proof = tr("你低于 55% 生命且她在 6 米内：真实消耗草药并治疗；草药 ", "Below 55% health with her within 6m: spend a real herb and heal; herbs ", "体力55%未満かつ6m以内：薬草を実消費して治療。薬草 ") + std::to_string(accord.partyWildHerbs);
			behavior = tr("救护装模型 · 88 生命 · 自动恢复 26 · 每次 1 草药 · 冷却 22 秒", "Medic model · 88 health · automatic 26 healing · 1 herb each · 22s cooldown", "衛生装備・体力88・自動26回復・毎回薬草1個・22秒再使用");
			risk = tr("攻击降至 6；无草药便不治疗。倒下即失败，药剂与已用草药不退。", "Damage falls to 6; no herb means no heal. Downed fails; tonic and herbs are not refunded.", "攻撃6。薬草なしでは治療不可。戦闘不能で失敗、薬と薬草は返却なし。");
		}
		PushRect(rects, rightX, headerBottom, rightW, footerTop - headerBottom, kPanel);
		PushRect(rects, rightX, headerBottom, 6.0f, footerTop - headerBottom, roleColor);
		PushText(rects, rightX + 24.0f, headerBottom + 15.0f,
			tr("成本、实证、长期行为与失败", "COST, PROOF, BEHAVIOR, FAILURE", "費用・証明・行動・失敗"), uiScale * 0.60f, roleColor);
		const std::array<std::pair<std::string, std::string>, 4> facts = {{
			{ tr("现在支付什么", "WHAT YOU COMMIT NOW", "今支払うもの"), cost },
			{ tr("真实战斗证明", "REAL-COMBAT PROOF", "実戦証明"), proof },
			{ tr("认证后的实际行为", "ACTUAL CERTIFIED BEHAVIOR", "認定後の実際の行動"), behavior },
			{ tr("风险、失败与撤退", "RISK, FAILURE, WITHDRAWAL", "危険・失敗・撤退"), risk }
		}};
		const std::array<GameUiColor, 4> colors = {{ roleColor, orange, green, red }};
		float factY = headerBottom + 58.0f;
		for (size_t index = 0; index < facts.size(); ++index) {
			const float h = 118.0f;
			const GameUiColor color = colors[index];
			PushRect(rects, rightX + 22.0f, factY, rightW - 44.0f, h,
				GameUiColor{ color.r * 0.09f, color.g * 0.09f, color.b * 0.09f, 0.96f });
			PushRect(rects, rightX + 22.0f, factY, 6.0f, h, color);
			PushText(rects, rightX + 38.0f, factY + 8.0f, facts[index].first, uiScale * 0.40f, color);
			float ty = factY + 37.0f;
			for (const std::string& line : WrapTextToWidth(facts[index].second,
				rightW - 84.0f, uiScale * 0.42f, 4u)) {
				PushText(rects, rightX + 38.0f, ty, line, uiScale * 0.42f, kText);
				ty += 18.0f;
			}
			factY += h + 9.0f;
		}
		PushRect(rects, margin, footerTop + 8.0f, vw - margin * 2.0f, vh - footerTop - margin, kHeader);
		PushTextCenteredInBox(rects, margin + 12.0f, footerTop + 8.0f, vw - margin * 2.0f - 24.0f,
			vh - footerTop - margin,
			tr("W/S 选择   E / 点击行动   ESC 关闭 · 训练物资在签订时扣除",
				"W/S SELECT   E / CLICK ACT   ESC CLOSE · TRAINING SUPPLIES SPEND ON COMMIT",
				"W/S 選択   E / クリック実行   ESC 閉じる・訓練物資は開始時に消費"),
			uiScale * 0.48f, kMutedText);
		return data;
	}

	if (mPanel == Panel::CompanionExpedition) {
		const IsekaiSandboxNamedCompanionFeedback companion =
			BuildIsekaiSandboxNamedCompanionFeedback();
		const IsekaiSandboxCompanionExpeditionFeedback expedition =
			BuildIsekaiSandboxCompanionExpeditionFeedback();
		const std::vector<NoticeBoardOption> options = BuildCompanionExpeditionOptions();
		const int selectedIndex = options.empty() ? 0 :
			(std::max)(0, (std::min)(mSelectedIndex, static_cast<int>(options.size()) - 1));
		const float uiScale = vw < 1300.0f ? 1.60f : 2.02f;
		const float margin = 28.0f;
		const float headerBottom = 110.0f;
		const float footerTop = vh - 70.0f;
		const float leftW = (std::min)(540.0f, vw * 0.38f);
		const float centerX = margin + leftW + 18.0f;
		const float centerW = vw * 0.255f;
		const float rightX = centerX + centerW + 18.0f;
		const float rightW = vw - margin - rightX;
		const GameUiColor green = { 0.30f, 0.86f, 0.64f, 1.0f };
		const GameUiColor cyan = { 0.36f, 0.78f, 0.94f, 1.0f };
		const GameUiColor amber = { 0.96f, 0.66f, 0.25f, 1.0f };
		const GameUiColor violet = { 0.84f, 0.48f, 0.94f, 1.0f };
		const std::array<GameUiColor, 4> routeColors = {{ cyan, amber, violet, kMutedText }};
		const std::array<const char*, 4> routeIcons = {{ "compass", "ward", "potion", "map" }};
		const GameUiColor scrim = { 0.008f, 0.018f, 0.024f, 0.80f };
		PushRect(rects, 0.0f, 0.0f, vw, headerBottom, scrim);
		PushRect(rects, 0.0f, headerBottom, centerX, footerTop - headerBottom, scrim);
		PushRect(rects, centerX + centerW, headerBottom, vw - centerX - centerW,
			footerTop - headerBottom, scrim);
		PushRect(rects, 0.0f, footerTop, vw, vh - footerTop, scrim);
		PushRect(rects, margin, margin, vw - margin * 2.0f, 64.0f, kHeader);
		PushRect(rects, margin, margin, 7.0f, 64.0f, green);
		PushText(rects, margin + 26.0f, margin + 13.0f,
			runtimeText("MOONPATH EXPEDITION · NIA RAINPAW"), uiScale * 0.96f, kText);
		PushText(rects, vw - margin - 520.0f, margin + 17.0f,
			runtimeText("WARD") + " " + std::to_string(expedition.playerWardKits + expedition.companionWardKits) +
			"   " + runtimeText("TONIC") + " " +
			std::to_string(expedition.playerSoothingTonics + expedition.companionSoothingTonics) +
			"   " + runtimeText("BOND") + " " + std::to_string(expedition.bond),
			uiScale * 0.66f, amber);

		PushRect(rects, margin, headerBottom, leftW, footerTop - headerBottom, kPanel);
		PushText(rects, margin + 18.0f, headerBottom + 14.0f,
			runtimeText("CHOOSE WHO CARRIES THE RISK"), uiScale * 0.72f, green);
		const float listY = (std::max)(112.0f, vh * 0.14f);
		const float cardH = 112.0f;
		for (int index = 0; index < static_cast<int>(options.size()); ++index) {
			const NoticeBoardOption& option = options[static_cast<size_t>(index)];
			const float y = listY + static_cast<float>(index) * (cardH + 10.0f);
			const bool selected = index == selectedIndex;
			const GameUiColor routeColor = routeColors[static_cast<size_t>((std::min)(index, 3))];
			PushRect(rects, margin + 14.0f, y + 5.0f, leftW - 28.0f, cardH, kPanelShadow);
			PushRect(rects, margin + 14.0f, y, leftW - 28.0f, cardH,
				selected ? kOptionSelected : kOption);
			PushRect(rects, margin + 14.0f, y, 6.0f, cardH, routeColor);
			PushRectOutline(rects, margin + 14.0f, y, leftW - 28.0f, cardH,
				selected ? 3.0f : 1.0f, selected ? routeColor : kMutedText);
			PushRpgIcon(rects, routeIcons[static_cast<size_t>((std::min)(index, 3))],
				margin + 24.0f, y + 17.0f, 62.0f, option.enabled ? routeColor : kMutedText);
			float titleY = y + 10.0f;
			for (const std::string& line : WrapTextToWidth(displayRuntimeText(option.text),
				leftW - 136.0f, uiScale * 0.58f, 2u)) {
				PushText(rects, margin + 100.0f, titleY, line, uiScale * 0.58f,
					option.enabled ? kText : kMutedText);
				titleY += 21.0f;
			}
			float detailY = y + 59.0f;
			for (const std::string& line : WrapTextToWidth(displayRuntimeText(option.disabledFeedback),
				leftW - 136.0f, uiScale * 0.46f, 3u)) {
				PushText(rects, margin + 100.0f, detailY, line, uiScale * 0.46f,
					option.enabled ? routeColor : kRangeBad);
				detailY += 17.0f;
			}
		}

		PushRectOutline(rects, centerX, headerBottom, centerW, footerTop - headerBottom, 3.0f, green);
		PushRect(rects, centerX + 8.0f, headerBottom + 8.0f, centerW - 16.0f, 42.0f,
			GameUiColor{ 0.02f, 0.04f, 0.06f, 0.84f });
		PushTextCenteredInBox(rects, centerX + 12.0f, headerBottom + 8.0f,
			centerW - 24.0f, 42.0f, runtimeText("YOUR TRAILGUARD IN THE WORLD"),
			uiScale * 0.60f, kText);
		PushRect(rects, centerX + 18.0f, footerTop - 148.0f, centerW - 36.0f, 116.0f,
			GameUiColor{ 0.02f, 0.04f, 0.055f, 0.88f });
		PushTextCentered(rects, centerX + 22.0f, footerTop - 132.0f, centerW - 44.0f,
			displayRuntimeText(companion.name), uiScale * 0.86f, kText);
		PushTextCentered(rects, centerX + 22.0f, footerTop - 96.0f, centerW - 44.0f,
			displayRuntimeText(companion.species) + " · " + displayRuntimeText(companion.roleName),
			uiScale * 0.58f, green);
		PushTextCentered(rects, centerX + 22.0f, footerTop - 62.0f, centerW - 44.0f,
			runtimeText("CURRENT") + " · " + displayRuntimeText(expedition.status),
			uiScale * 0.52f, amber);

		PushRect(rects, rightX, headerBottom, rightW, footerTop - headerBottom, kPanel);
		PushRect(rects, rightX, headerBottom, 6.0f, footerTop - headerBottom, green);
		PushText(rects, rightX + 24.0f, headerBottom + 16.0f,
			runtimeText("ROUTE, RISK AND LASTING RESULT"), uiScale * 0.70f, green);
		const int routeIndex = (std::min)(selectedIndex, 2);
		const std::array<std::string, 3> fieldObjectives = {{
			"Survey 3 separated landmarks and clear one hostile trail threat before campfire settlement.",
			"Consume the ward now; survey any 2 landmarks. The warded bypass makes hostile clearing optional.",
			"Consume the tonic now; survey 3 landmarks and clear hostility. Nia begins fully recovered."
		}};
		const std::array<std::string, 3> fullResults = {{
			"Moonpath folio · bond +3 · 34 XP · Survival/Leadership practice · route credit",
			"Moonpath folio · bond +2 · 24 XP · shorter reliable route · route credit",
			"Moonpath folio · bond +5 · 42 XP · strongest shared-growth result · route credit"
		}};
		const std::array<std::pair<std::string, std::string>, 4> facts = {{
			{ runtimeText("FIELD OBJECTIVE"), displayRuntimeText(fieldObjectives[static_cast<size_t>(routeIndex)]) },
			{ runtimeText("CURRENT PARTY STATE"), displayRuntimeText(expedition.progressLine) + " · " +
				displayRuntimeText(expedition.threatLine) },
			{ runtimeText("RETREAT RULE"), runtimeText("Leave Wild Forest early to bank partial notes. Committed items are never refunded.") },
			{ runtimeText("FULL CAMPFIRE RESULT"), displayRuntimeText(fullResults[static_cast<size_t>(routeIndex)]) }
		}};
		const std::array<GameUiColor, 4> factColors = {{ cyan, amber, violet, green }};
		float factY = headerBottom + 58.0f;
		for (size_t factIndex = 0; factIndex < facts.size(); ++factIndex) {
			const float factH = 94.0f;
			const GameUiColor factColor = factColors[factIndex];
			PushRect(rects, rightX + 22.0f, factY, rightW - 44.0f, factH,
				GameUiColor{ factColor.r * 0.10f, factColor.g * 0.10f, factColor.b * 0.10f, 0.94f });
			PushRect(rects, rightX + 22.0f, factY, 5.0f, factH, factColor);
			PushText(rects, rightX + 34.0f, factY + 7.0f, facts[factIndex].first,
				uiScale * 0.46f, factColor);
			float valueY = factY + 31.0f;
			for (const std::string& line : WrapTextToWidth(facts[factIndex].second,
				rightW - 70.0f, uiScale * 0.50f, 3u)) {
				PushText(rects, rightX + 34.0f, valueY, line, uiScale * 0.50f, kText);
				valueY += 19.0f;
			}
			factY += factH + 8.0f;
		}
		if (!options.empty()) {
			const NoticeBoardOption& selected = options[static_cast<size_t>(selectedIndex)];
			const GameUiColor selectedColor = routeColors[static_cast<size_t>((std::min)(selectedIndex, 3))];
			const float actionY = footerTop - 90.0f;
			PushRect(rects, rightX + 22.0f, actionY, rightW - 44.0f, 56.0f,
				selected.enabled ? kOptionSelected : kOption);
			PushRectOutline(rects, rightX + 22.0f, actionY, rightW - 44.0f, 56.0f,
				2.0f, selected.enabled ? selectedColor : kRangeBad);
			PushTextCenteredInBox(rects, rightX + 30.0f, actionY, rightW - 60.0f, 56.0f,
				displayRuntimeText(selected.enabled ? selected.text : selected.disabledFeedback),
				uiScale * 0.52f, selected.enabled ? kText : kRangeBad);
		}
		PushRect(rects, margin, footerTop + 8.0f, vw - margin * 2.0f,
			vh - footerTop - margin, kHeader);
		PushTextCenteredInBox(rects, margin + 12.0f, footerTop + 8.0f,
			vw - margin * 2.0f - 24.0f, vh - footerTop - margin,
			runtimeText("W/S SELECT   E / CLICK COMMIT   ESC CLOSE · PROVISIONS ARE SPENT ON COMMIT"),
			uiScale * 0.54f, kMutedText);
		return data;
	}

	if (mPanel == Panel::Recruitment) {
		const GameUiFocusContext& recruitmentFocus =
			mPanelFocus.actor.IsValid() ? mPanelFocus : focus;
		if (recruitmentFocus.adventurer) {
			const bool pella = recruitmentFocus.label.find("Pella Slate") != std::string::npos;
			const IsekaiSandboxPellaPartnershipFeedback pellaPartnership =
				pella ? BuildIsekaiSandboxPellaPartnershipFeedback()
					: IsekaiSandboxPellaPartnershipFeedback{};
			const IsekaiSandboxNamedCompanionFeedback companion = pella
				? pellaPartnership.companion : BuildIsekaiSandboxNamedCompanionFeedback();
			const std::vector<NoticeBoardOption> options = BuildRecruitmentOptions(recruitmentFocus);
			const int selectedIndex = options.empty() ? 0 :
				(std::max)(0, (std::min)(mSelectedIndex, static_cast<int>(options.size()) - 1));
			const float uiScale = vw < 1300.0f ? 1.68f : 2.05f;
			const float margin = 28.0f;
			const float headerBottom = 110.0f;
			const float footerTop = vh - 70.0f;
			const float leftW = (std::min)(520.0f, vw * 0.37f);
			const float centerX = margin + leftW + 18.0f;
			const float centerW = vw * 0.27f;
			const float rightX = centerX + centerW + 18.0f;
			const float rightW = vw - margin - rightX;
			const GameUiColor teal = { 0.38f, 0.84f, 0.72f, 1.0f };
			const GameUiColor amber = { 0.94f, 0.66f, 0.28f, 1.0f };
			const GameUiColor violet = { 0.82f, 0.52f, 0.96f, 1.0f };
			const std::array<GameUiColor, 4> offerAccents = {{ amber, teal, violet, kMutedText }};
			const std::array<const char*, 4> offerIcons = pella
				? std::array<const char*, 4>{{ "pouch", "relic", "scroll", "map" }}
				: std::array<const char*, 4>{{ "pouch", "potion", "scroll", "map" }};
			const GameUiColor scrim = { 0.012f, 0.018f, 0.028f, 0.78f };
			PushRect(rects, 0.0f, 0.0f, vw, headerBottom, scrim);
			PushRect(rects, 0.0f, headerBottom, centerX, footerTop - headerBottom, scrim);
			PushRect(rects, centerX + centerW, headerBottom, vw - centerX - centerW,
				footerTop - headerBottom, scrim);
			PushRect(rects, 0.0f, footerTop, vw, vh - footerTop, scrim);
			PushRect(rects, margin, margin, vw - margin * 2.0f, 64.0f, kHeader);
			PushRect(rects, margin, margin, 7.0f, 64.0f, teal);
			PushText(rects, margin + 26.0f, margin + 13.0f,
				runtimeText(pella ? "FIELD PARTNERSHIP · PELLA SLATE" : "TRAVEL TERMS · NIA RAINPAW"),
				uiScale * 1.04f, kText);
			PushText(rects, vw - margin - 430.0f, margin + 17.0f,
				runtimeText("PARTY") + " " + std::to_string(companion.partyMembers) + "/" +
					std::to_string(companion.partyCapacity) + "   " +
					Localize(GameUiTextId::CurrencyGold) + " " + std::to_string(companion.playerGold) +
					"   " + runtimeText(pella ? "RELIC SHARDS" : "TONIC") + " " +
					std::to_string(pella ? pellaPartnership.relicShardCount : companion.soothingTonicOwned),
				uiScale * 0.69f, amber);

			PushRect(rects, margin, headerBottom, leftW, footerTop - headerBottom, kPanel);
			PushText(rects, margin + 18.0f, headerBottom + 14.0f,
				runtimeText(pella ? "CHOOSE WHAT THE FIELD CONTRACT COSTS" : "CHOOSE WHAT YOUR PROMISE COSTS"),
				uiScale * 0.73f, teal);
			const float listY = (std::max)(112.0f, vh * 0.14f);
			const float cardH = 104.0f;
			for (int index = 0; index < static_cast<int>(options.size()); ++index) {
				const NoticeBoardOption& option = options[static_cast<size_t>(index)];
				const float y = listY + static_cast<float>(index) * (cardH + 10.0f);
				const bool selected = index == selectedIndex;
				const GameUiColor optionAccent = offerAccents[static_cast<size_t>((std::min)(index, 3))];
				PushRect(rects, margin + 14.0f, y + 5.0f, leftW - 28.0f, cardH, kPanelShadow);
				PushRect(rects, margin + 14.0f, y, leftW - 28.0f, cardH,
					selected ? kOptionSelected : kOption);
				PushRect(rects, margin + 14.0f, y, 6.0f, cardH, optionAccent);
				PushRectOutline(rects, margin + 14.0f, y, leftW - 28.0f, cardH,
					selected ? 3.0f : 1.0f, selected ? optionAccent : kMutedText);
				PushRpgIcon(rects, offerIcons[static_cast<size_t>((std::min)(index, 3))],
					margin + 25.0f, y + 17.0f, 58.0f, option.enabled ? optionAccent : kMutedText);
				float titleY = y + 10.0f;
				for (const std::string& line : WrapTextToWidth(displayRuntimeText(option.text),
					leftW - 132.0f, uiScale * 0.62f, 2u)) {
					PushText(rects, margin + 98.0f, titleY, line, uiScale * 0.62f,
						option.enabled ? kText : kMutedText);
					titleY += 22.0f;
				}
				float detailY = y + 60.0f;
				for (const std::string& line : WrapTextToWidth(displayRuntimeText(option.disabledFeedback),
					leftW - 132.0f, uiScale * 0.49f, 2u)) {
					PushText(rects, margin + 98.0f, detailY, line, uiScale * 0.49f,
						option.enabled ? optionAccent : kRangeBad);
					detailY += 18.0f;
				}
			}

			PushRectOutline(rects, centerX, headerBottom, centerW, footerTop - headerBottom, 3.0f, teal);
			PushRect(rects, centerX + 8.0f, headerBottom + 8.0f, centerW - 16.0f, 40.0f,
				GameUiColor{ 0.02f, 0.04f, 0.06f, 0.82f });
			PushTextCenteredInBox(rects, centerX + 12.0f, headerBottom + 8.0f,
				centerW - 24.0f, 40.0f,
				runtimeText(pella ? "THE PERSON COUNTERSIGNING THE CONTRACT" : "THE PERSON MAKING THE DECISION"),
				uiScale * 0.64f, kText);
			PushRect(rects, centerX + 18.0f, footerTop - 122.0f, centerW - 36.0f, 90.0f,
				GameUiColor{ 0.02f, 0.04f, 0.055f, 0.86f });
			PushTextCentered(rects, centerX + 22.0f, footerTop - 108.0f, centerW - 44.0f,
				displayRuntimeText(companion.name), uiScale * 0.88f, kText);
			PushTextCentered(rects, centerX + 22.0f, footerTop - 72.0f, centerW - 44.0f,
				displayRuntimeText(companion.species) + " · " + displayRuntimeText(companion.roleName) +
					" · " + runtimeText("LEVEL") + " " + std::to_string(companion.level),
				uiScale * 0.61f, teal);

			PushRect(rects, rightX, headerBottom, rightW, footerTop - headerBottom, kPanel);
			PushRect(rects, rightX, headerBottom, 6.0f, footerTop - headerBottom, teal);
			PushText(rects, rightX + 24.0f, headerBottom + 17.0f,
				runtimeText("CANDIDATE DOSSIER AND CONSEQUENCE"), uiScale * 0.72f, teal);
			float factY = headerBottom + 58.0f;
			const std::array<std::pair<const char*, std::string>, 6> facts = {{
				{ "ROLE / SKILLS", displayRuntimeText(companion.roleName) + " · " + displayRuntimeText(companion.skillLine) },
				{ "EQUIPMENT", displayRuntimeText(companion.equipmentLine) },
				{ "CONDITION / MORALE", displayRuntimeText(companion.conditionLine) + " · " + displayRuntimeText(companion.moraleLine) },
				{ "PERSONAL GOAL", displayRuntimeText(companion.goalLine) },
				{ "SOURCE", displayRuntimeText(companion.sourceLine) },
				{ "CURRENT PARTY", std::to_string(companion.partyMembers) + "/" +
					std::to_string(companion.partyCapacity) + " · " +
					runtimeText(pella ? "OLD RUINS SITE SPECIALIST SLOT" : "ONE TRAILGUARD SLOT") }
			}};
			const std::array<GameUiColor, 6> factColors = {{ teal, amber, violet, teal, amber, violet }};
			for (size_t factIndex = 0; factIndex < facts.size(); ++factIndex) {
				const GameUiColor factAccent = factColors[factIndex];
				const float factH = 76.0f;
				PushRect(rects, rightX + 22.0f, factY, rightW - 44.0f, factH,
					GameUiColor{ factAccent.r * 0.10f, factAccent.g * 0.10f, factAccent.b * 0.10f, 0.94f });
				PushRect(rects, rightX + 22.0f, factY, 5.0f, factH, factAccent);
				PushText(rects, rightX + 34.0f, factY + 7.0f,
					runtimeText(facts[factIndex].first), uiScale * 0.47f, factAccent);
				float valueY = factY + 31.0f;
				for (const std::string& line : WrapTextToWidth(
					displayRuntimeText(facts[factIndex].second), rightW - 70.0f,
					uiScale * 0.54f, 2u)) {
					PushText(rects, rightX + 34.0f, valueY, line, uiScale * 0.54f, kText);
					valueY += 20.0f;
				}
				factY += factH + 7.0f;
			}
			if (!options.empty()) {
				const NoticeBoardOption& selected = options[static_cast<size_t>(selectedIndex)];
				const GameUiColor selectedAccent = offerAccents[static_cast<size_t>((std::min)(selectedIndex, 3))];
				const float actionY = footerTop - 94.0f;
				PushRect(rects, rightX + 22.0f, actionY, rightW - 44.0f, 58.0f,
					selected.enabled ? kOptionSelected : kOption);
				PushRectOutline(rects, rightX + 22.0f, actionY, rightW - 44.0f, 58.0f,
					2.0f, selected.enabled ? selectedAccent : kRangeBad);
				PushTextCenteredInBox(rects, rightX + 30.0f, actionY, rightW - 60.0f, 58.0f,
					displayRuntimeText(selected.enabled ? selected.text : selected.disabledFeedback),
					uiScale * 0.56f, selected.enabled ? kText : kRangeBad);
			}
			PushRect(rects, margin, footerTop + 8.0f, vw - margin * 2.0f,
				vh - footerTop - margin, kHeader);
			PushTextCenteredInBox(rects, margin + 12.0f, footerTop + 8.0f,
				vw - margin * 2.0f - 24.0f, vh - footerTop - margin,
				runtimeText("W/S SELECT   E / CLICK AGREE   ESC CLOSE · COSTS APPLY ONLY ON CONFIRM"),
				uiScale * 0.58f, kMutedText);
			return data;
		}
		const IsekaiSandboxGuildRecruitmentMarketFeedback market =
			BuildIsekaiSandboxGuildRecruitmentMarketFeedback("greenfall_notice_board", 0.0);
		const IsekaiSandboxGuildCompanyFeedback company = BuildIsekaiSandboxGuildCompanyFeedback(0.0);
		const int candidateCount = static_cast<int>(market.candidates.size());
		const int selectedCandidate = candidateCount == 0 ? 0 :
			(std::max)(0, (std::min)(mSelectedIndex, candidateCount - 1));
		const float uiScale = vw < 1300.0f ? 1.70f : 2.10f;
		const float margin = 28.0f;
		const float headerBottom = 110.0f;
		const float footerTop = vh - 70.0f;
		const float leftW = (std::min)(520.0f, vw * 0.37f);
		const float centerX = margin + leftW + 18.0f;
		const float centerW = vw * 0.27f;
		const float rightX = centerX + centerW + 18.0f;
		const float rightW = vw - margin - rightX;
		const GameUiColor accent = { 0.52f, 0.78f, 0.96f, 1.0f };
		const GameUiColor scrim = { 0.012f, 0.018f, 0.028f, 0.76f };
		PushRect(rects, 0.0f, 0.0f, vw, headerBottom, scrim);
		PushRect(rects, 0.0f, headerBottom, centerX, footerTop - headerBottom, scrim);
		PushRect(rects, centerX + centerW, headerBottom, vw - centerX - centerW, footerTop - headerBottom, scrim);
		PushRect(rects, 0.0f, footerTop, vw, vh - footerTop, scrim);
		PushRect(rects, margin, margin, vw - margin * 2.0f, 64.0f, kHeader);
		PushRect(rects, margin, margin, 7.0f, 64.0f, accent);
		PushText(rects, margin + 26.0f, margin + 15.0f,
			runtimeText("GREENFALL GUILD RECRUITMENT"), uiScale * 1.10f, kText);
		PushText(rects, vw - margin - 360.0f, margin + 18.0f,
			Localize(GameUiTextId::CurrencyGold) + " " + std::to_string(IsekaiSandboxPlayerGold()) +
			"   " + runtimeText("ROSTER") + " " + std::to_string(company.totalMembers) + "/" +
			std::to_string(company.rosterCapacity), uiScale * 0.76f, kWarnText);

		PushRect(rects, margin, headerBottom, leftW, footerTop - headerBottom, kPanel);
		if (market.rosterCreditGold <= 0) {
			PushText(rects, margin + 18.0f, headerBottom + 14.0f,
				displayRuntimeText(market.settlementName) + " · " + runtimeText("LOCAL APPLICANTS"),
				uiScale * 0.78f, accent);
		}
		const float listY = market.rosterCreditGold > 0
			? (std::max)(220.0f, vh * 0.16f)
			: (std::max)(112.0f, vh * 0.14f);
		if (market.rosterCreditGold > 0) {
			const GameUiColor rosterAccent = RpgSemanticAccent("book");
			const float bannerY = headerBottom + 10.0f;
			PushRect(rects, margin + 14.0f, bannerY, leftW - 28.0f, 84.0f,
				GameUiColor{ rosterAccent.r * 0.12f, rosterAccent.g * 0.12f, rosterAccent.b * 0.12f, 0.96f });
			PushRect(rects, margin + 14.0f, bannerY, 6.0f, 84.0f, rosterAccent);
			PushRectOutline(rects, margin + 14.0f, bannerY, leftW - 28.0f, 84.0f, 2.0f, rosterAccent);
			PushItemThumbnail(rects, "wild_forest_rain_ruined_trailguard_roster",
				margin + 28.0f, bannerY + 14.0f, 54.0f, rosterAccent);
			float creditY = bannerY + 15.0f;
			for (const std::string& line : WrapTextToWidth(
				runtimeText("ROSTER CREDIT · NEXT NAMED GREENFALL RECRUIT -4 GOLD"),
				leftW - 126.0f, uiScale * 0.46f, 2)) {
				PushText(rects, margin + 94.0f, creditY, line, uiScale * 0.46f, rosterAccent);
				creditY += 25.0f;
			}
		}
		const float cardH = 104.0f;
		for (int index = 0; index < candidateCount; ++index) {
			const auto& candidate = market.candidates[static_cast<size_t>(index)];
			const float y = listY + static_cast<float>(index) * (cardH + 10.0f);
			const bool selected = index == selectedCandidate;
			const char* roleIcon = RpgGuildRoleIcon(candidate.roleName);
			const char* traitIcon = RpgGuildTraitIcon(candidate.traitName);
			const GameUiColor roleAccent = RpgSemanticAccent(roleIcon);
			const GameUiColor traitAccent = RpgSemanticAccent(traitIcon);
			PushRect(rects, margin + 14.0f, y, leftW - 28.0f, cardH,
				selected ? kOptionSelected : kOption);
			PushRect(rects, margin + 14.0f, y, 6.0f, cardH, roleAccent);
			PushRectOutline(rects, margin + 14.0f, y, leftW - 28.0f, cardH,
				selected ? 3.0f : 1.0f, selected ? roleAccent : kMutedText);
			PushRpgIcon(rects, roleIcon, margin + 24.0f, y + 12.0f, 72.0f, roleAccent);
			PushRpgIcon(rects, traitIcon, margin + leftW - 62.0f, y + 57.0f, 34.0f, traitAccent);
			PushText(rects, margin + 112.0f, y + 13.0f,
				displayRuntimeText(candidate.name), uiScale * 0.78f, kText);
			PushText(rects, margin + 112.0f, y + 43.0f,
				runtimeText("LEVEL") + " " + std::to_string(candidate.startingLevel) + " · " +
				displayRuntimeText(candidate.roleName), uiScale * 0.64f, accent);
			PushText(rects, margin + 112.0f, y + 72.0f,
				std::to_string(candidate.signingCost) + " " + Localize(GameUiTextId::CurrencyGold) + " · " +
				runtimeText("BOND") + " " + std::to_string(candidate.startingBond) + " · " +
				runtimeText("ACCEPTANCE") + " " + std::to_string(candidate.acceptanceChancePercent) + "%",
				uiScale * 0.54f,
				candidate.canRecruit ? kWarnText : kMutedText);
		}
		const float backY = listY + static_cast<float>(candidateCount) * (cardH + 10.0f);
		const bool backSelected = mSelectedIndex >= candidateCount;
		PushRect(rects, margin + 14.0f, backY, leftW - 28.0f, 52.0f,
			backSelected ? kOptionSelected : kOption);
		PushTextCenteredInBox(rects, margin + 22.0f, backY, leftW - 44.0f, 52.0f,
			runtimeText("BACK TO RECEPTION"), uiScale * 0.72f, kText);

		PushRectOutline(rects, centerX, headerBottom, centerW, footerTop - headerBottom, 3.0f, accent);
		PushRect(rects, centerX + 8.0f, headerBottom + 8.0f, centerW - 16.0f, 40.0f,
			GameUiColor{ 0.02f, 0.04f, 0.06f, 0.82f });
		PushTextCentered(rects, centerX + 12.0f, headerBottom + 16.0f, centerW - 24.0f,
			runtimeText("APPLICANT AT THE GUILD"), uiScale * 0.70f, kText);
		if (candidateCount > 0) {
			const auto& candidate = market.candidates[static_cast<size_t>(selectedCandidate)];
			PushTextCentered(rects, centerX + 18.0f, footerTop - 76.0f, centerW - 36.0f,
				displayRuntimeText(candidate.name), uiScale * 0.86f, kText);
			PushTextCentered(rects, centerX + 18.0f, footerTop - 42.0f, centerW - 36.0f,
				displayRuntimeText(candidate.originName), uiScale * 0.62f, kMutedText);
		}

		PushRect(rects, rightX, headerBottom, rightW, footerTop - headerBottom, kPanel);
		PushRect(rects, rightX, headerBottom, 6.0f, footerTop - headerBottom, accent);
		PushText(rects, rightX + 24.0f, headerBottom + 18.0f,
			runtimeText("CONTRACT AND COMPANY"), uiScale * 0.80f, accent);
		if (candidateCount > 0) {
			const auto& candidate = market.candidates[static_cast<size_t>(selectedCandidate)];
			float y = headerBottom + 66.0f;
			const std::array<std::pair<std::string, std::string>, 4> facts = {{
				{ runtimeText("TRAIT"), displayRuntimeText(candidate.traitName) },
				{ runtimeText("ASPIRATION"), displayRuntimeText(candidate.aspirationName) },
				{ runtimeText("ORIGIN"), displayRuntimeText(candidate.originName) },
				{ runtimeText("PARTY EFFECT"), displayRuntimeText(candidate.effectLine) }
			}};
			const std::array<GameUiColor, 4> factAccents = {{
				RpgSemanticAccent(RpgGuildTraitIcon(candidate.traitName)),
				GameUiColor{ 0.92f, 0.58f, 0.96f, 1.0f },
				GameUiColor{ 0.40f, 0.84f, 0.58f, 1.0f },
				GameUiColor{ 0.46f, 0.72f, 0.98f, 1.0f }
			}};
			for (size_t factIndex = 0; factIndex < facts.size(); ++factIndex) {
				const auto& fact = facts[factIndex];
				const GameUiColor factAccent = factAccents[factIndex];
				constexpr float factHeight = 82.0f;
				PushRect(rects, rightX + 22.0f, y, rightW - 44.0f, factHeight,
					GameUiColor{ factAccent.r * 0.10f, factAccent.g * 0.10f, factAccent.b * 0.10f, 0.94f });
				PushRect(rects, rightX + 22.0f, y, 5.0f, factHeight, factAccent);
				PushText(rects, rightX + 34.0f, y + 8.0f, fact.first, uiScale * 0.58f, factAccent);
				float valueY = y + 34.0f;
				for (const std::string& line : WrapTextToWidth(
					fact.second, rightW - 68.0f, uiScale * 0.66f, 2)) {
					PushText(rects, rightX + 34.0f, valueY, line, uiScale * 0.66f, kText);
					valueY += 23.0f;
				}
				y += factHeight + 9.0f;
			}
			const float actionY = footerTop - 100.0f;
			PushRect(rects, rightX + 22.0f, actionY, rightW - 44.0f, 62.0f,
				candidate.canRecruit ? kOptionSelected : kOption);
			PushRpgIcon(rects, "scroll", rightX + 32.0f, actionY + 8.0f, 46.0f,
				candidate.canRecruit ? accent : kMutedText);
			const std::string actionText = candidate.canRecruit
				? runtimeText("SIGN THIS APPLICANT") : displayRuntimeText(candidate.disabledFeedback);
			const std::vector<std::string> actionLines = WrapTextToWidth(
				actionText, rightW - 132.0f, uiScale * 0.66f, 2);
			float actionTextY = actionY + (actionLines.size() > 1u ? 10.0f : 22.0f);
			for (const std::string& line : actionLines) {
				PushTextCentered(rects, rightX + 88.0f, actionTextY,
					rightW - 122.0f, line, uiScale * 0.66f,
					candidate.canRecruit ? kText : kMutedText);
				actionTextY += 23.0f;
			}
		}
		PushTextCentered(rects, margin, vh - 42.0f, vw - margin * 2.0f,
			runtimeText("W/S SELECT   E / CLICK SIGN   ESC CLOSE"), uiScale * 0.66f, kMutedText);
		return data;
	}

	if (mPanel == Panel::Crafting) {
		const bool campKitchen = crafting.immediateUseFacility;
		const float uiScale = (vw < 1300.0f ? 1.58f : 2.0f) *
			(mLanguage == GameUiLanguage::English ? 1.18f : 1.0f);
		const float margin = (std::max)(20.0f, vw * 0.018f);
		const float headerBottom = (std::max)(112.0f, vh * 0.12f);
		const float footerTop = vh - (std::max)(78.0f, vh * 0.085f);
		const float leftW = vw * 0.34f;
		const float centerX = margin + leftW + 16.0f;
		const float centerW = vw * 0.30f;
		const float rightX = centerX + centerW + 16.0f;
		const float rightW = vw - margin - rightX;
		const GameUiColor green = { 0.30f, 0.86f, 0.70f, 1.0f };
		const GameUiColor violet = { 0.88f, 0.42f, 0.82f, 1.0f };
		const GameUiColor amber = { 0.94f, 0.66f, 0.28f, 1.0f };
		const GameUiColor facilityAccent = campKitchen ? amber : green;
		const std::array<GameUiColor, 3> recipeColors = campKitchen
			? std::array<GameUiColor, 3>{{ amber, violet, green }}
			: std::array<GameUiColor, 3>{{ green, violet, amber }};
		if (crafting.manualAlchemyFacility) {
			const GameUiColor cyan = { 0.30f, 0.78f, 0.94f, 1.0f };
			const GameUiColor murky = { 0.68f, 0.58f, 0.28f, 1.0f };
			const float manualLeftW = vw * 0.30f;
			const float manualCenterX = margin + manualLeftW + 16.0f;
			const float manualCenterW = vw * 0.35f;
			const float manualRightX = manualCenterX + manualCenterW + 16.0f;
			const float manualRightW = vw - margin - manualRightX;
			PushRect(rects, 0.0f, 0.0f, vw, vh, GameUiColor{ 0.01f, 0.02f, 0.027f, 0.88f });
			PushRect(rects, margin, margin, vw - margin * 2.0f, 72.0f, kHeader);
			PushRect(rects, margin, margin, 7.0f, 72.0f, violet);
			PushText(rects, margin + 26.0f, margin + 10.0f,
				runtimeText("MOONLEAF MANUAL WORKSHOP"), uiScale * 1.02f, kText);
			PushText(rects, margin + 28.0f, margin + 45.0f,
				displayRuntimeText(crafting.stageLine), uiScale * 0.56f, kMutedText);
			PushText(rects, vw - margin - 420.0f, margin + 20.0f,
				runtimeText("ALCHEMY RANK") + " " + std::to_string(crafting.manualAlchemyRank) +
				"   ·   " + runtimeText("BEST WORK NEEDS OBSERVATION"),
				uiScale * 0.54f, amber);

			PushRect(rects, margin, headerBottom, manualLeftW, footerTop - headerBottom, kPanel);
			PushText(rects, margin + 18.0f, headerBottom + 15.0f,
				runtimeText("WORKSHOP ROUTE"), uiScale * 0.76f, violet);
			PushText(rects, margin + 20.0f, headerBottom + 48.0f,
				runtimeText("ONE LIVE BATCH · THREE PHYSICAL STATIONS"), uiScale * 0.47f, kMutedText);
			struct ManualStationCard {
				const char* id;
				const char* step;
				const char* title;
				const char* description;
				const char* icon;
				GameUiColor accent;
			};
			const std::array<ManualStationCard, 3> stations = {{
				{ "greenfall_apothecary_manual_mortar", "STEP 1", "MORTAR PREPARATION",
					"Read fibres, gel beads, or the ringing bowl before choosing how to work the base.", "mortar", green },
				{ "greenfall_apothecary_manual_cauldron", "STEP 2", "CAULDRON HEAT",
					"Walk the live batch to the fire and answer foam, ring, or steam before it changes.", "cauldron", amber },
				{ "greenfall_apothecary_manual_clarify", "STEP 3", "CLARIFICATION RACK",
					"Choose which settled layer reaches the bottle; the result enters your real pack.", "bottle", cyan }
			}};
			const float stationY = headerBottom + 82.0f;
			const float stationGap = 18.0f;
			const float stationH = (footerTop - stationY - 30.0f - stationGap * 2.0f) / 3.0f;
			for (int index = 0; index < 3; ++index) {
				const auto& station = stations[static_cast<size_t>(index)];
				const int stageNumber = index + 1;
				const bool current = crafting.manualAlchemyActive && crafting.manualStageIndex == stageNumber;
				const bool completed = crafting.manualAlchemyActive && crafting.manualStageIndex > stageNumber;
				const bool playerHere = crafting.manualStationId == station.id;
				const float y = stationY + static_cast<float>(index) * (stationH + stationGap);
				PushRect(rects, margin + 18.0f, y, manualLeftW - 36.0f, stationH,
					current ? kOptionSelected : kOption);
				PushRect(rects, margin + 18.0f, y, 7.0f, stationH, station.accent);
				PushRectOutline(rects, margin + 18.0f, y, manualLeftW - 36.0f, stationH,
					current ? 3.0f : 1.0f, current ? station.accent : kMutedText);
				PushRpgIcon(rects, station.icon, margin + 36.0f, y + 20.0f, 68.0f,
					completed ? green : station.accent);
				PushText(rects, margin + 126.0f, y + 18.0f, runtimeText(station.step),
					uiScale * 0.47f, station.accent);
				PushText(rects, margin + 126.0f, y + 48.0f, runtimeText(station.title),
					uiScale * 0.60f, kText);
				float stationTextY = y + 88.0f;
				for (const std::string& line : WrapTextToWidth(runtimeText(station.description),
					manualLeftW - 170.0f, uiScale * 0.47f, 3u)) {
					PushText(rects, margin + 126.0f, stationTextY, line, uiScale * 0.47f,
						current ? kText : kMutedText);
					stationTextY += 19.0f;
				}
				PushText(rects, margin + 36.0f, y + stationH - 31.0f,
					playerHere ? runtimeText("YOU ARE HERE") :
					completed ? runtimeText("STEP RESOLVED") : current ? runtimeText("BATCH WAITING HERE") : runtimeText("NEXT STATION"),
					uiScale * 0.45f, playerHere ? cyan : completed ? green : current ? amber : kMutedText);
			}

			PushRect(rects, manualCenterX, headerBottom, manualCenterW, footerTop - headerBottom, kPanel);
			PushRect(rects, manualCenterX, headerBottom, 7.0f, footerTop - headerBottom,
				crafting.manualAlchemyActive ? cyan : violet);
			PushText(rects, manualCenterX + 22.0f, headerBottom + 15.0f,
				runtimeText(crafting.manualAlchemyActive ? "LIVE WORKSHOP SIGNAL" : "MANUAL BATCH CONTRACT"),
				uiScale * 0.76f, crafting.manualAlchemyActive ? cyan : violet);
			if (crafting.manualAlchemyActive) {
				PushRect(rects, manualCenterX + 24.0f, headerBottom + 72.0f,
					manualCenterW - 48.0f, 214.0f, GameUiColor{ 0.03f, 0.09f, 0.11f, 0.94f });
				PushRectOutline(rects, manualCenterX + 24.0f, headerBottom + 72.0f,
					manualCenterW - 48.0f, 214.0f, 2.0f, cyan);
				PushRpgIcon(rects, crafting.manualStageIndex == 1 ? "mortar" :
					crafting.manualStageIndex == 2 ? "cauldron" : "bottle",
					manualCenterX + 48.0f, headerBottom + 98.0f, 112.0f, cyan);
				PushText(rects, manualCenterX + 188.0f, headerBottom + 94.0f,
					displayRuntimeText(crafting.manualSignalTitle), uiScale * 0.76f, kText);
				float signalY = headerBottom + 142.0f;
				for (const std::string& line : WrapTextToWidth(displayRuntimeText(crafting.manualSignalDescription),
					manualCenterW - 236.0f, uiScale * 0.58f, 4u)) {
					PushText(rects, manualCenterX + 188.0f, signalY, line, uiScale * 0.58f, kMutedText);
					signalY += 25.0f;
				}
				const float timerRatio = (std::clamp)(static_cast<float>(crafting.manualSecondsRemaining) / 90.0f, 0.0f, 1.0f);
				PushText(rects, manualCenterX + 30.0f, headerBottom + 312.0f,
					runtimeText("WORKSHOP CLOCK"), uiScale * 0.54f, amber);
				PushText(rects, manualCenterX + manualCenterW - 150.0f, headerBottom + 307.0f,
					std::to_string(crafting.manualSecondsRemaining) + "s", uiScale * 0.78f,
					crafting.manualSecondsRemaining <= 20 ? kRangeBad : amber);
				PushRect(rects, manualCenterX + 30.0f, headerBottom + 350.0f,
					manualCenterW - 60.0f, 18.0f, kDisabled);
				PushRect(rects, manualCenterX + 30.0f, headerBottom + 350.0f,
					(manualCenterW - 60.0f) * timerRatio, 18.0f,
					crafting.manualSecondsRemaining <= 20 ? kRangeBad : amber);
				PushText(rects, manualCenterX + 30.0f, headerBottom + 400.0f,
					runtimeText("OBSERVATIONS HELD"), uiScale * 0.54f, green);
				PushText(rects, manualCenterX + 30.0f, headerBottom + 438.0f,
					std::to_string(crafting.manualCorrectSteps) + "/3  " + runtimeText("SOUND STEPS") +
					"   ·   " + std::to_string(crafting.manualMistakes) + " " + runtimeText("MISTAKES"),
					uiScale * 0.63f, crafting.manualMistakes > 0 ? amber : green);
				PushRect(rects, manualCenterX + 30.0f, headerBottom + 490.0f,
					manualCenterW - 60.0f, 118.0f,
					GameUiColor{ violet.r * 0.10f, violet.g * 0.10f, violet.b * 0.10f, 0.94f });
				PushRect(rects, manualCenterX + 30.0f, headerBottom + 490.0f, 6.0f, 118.0f, violet);
				PushText(rects, manualCenterX + 48.0f, headerBottom + 504.0f,
					runtimeText("VISIBLE SKILL RULE"), uiScale * 0.50f, violet);
				float ruleY = headerBottom + 544.0f;
				for (const std::string& line : WrapTextToWidth(runtimeText(
					crafting.manualAlchemyRank >= 2
						? "Alchemy rank 2 corrects exactly one mistaken station when the bottle is sealed."
						: "Rank 1 receives no hidden rescue. Two correct stations still make a standard tonic."),
					manualCenterW - 104.0f, uiScale * 0.52f, 3u)) {
					PushText(rects, manualCenterX + 48.0f, ruleY, line, uiScale * 0.52f, kText);
					ruleY += 22.0f;
				}
			}
			else {
				PushItemThumbnail(rects, "moonleaf_clear_draught", manualCenterX + 34.0f,
					headerBottom + 82.0f, 142.0f, cyan, GameUiColor{ 0.02f, 0.05f, 0.07f, 0.94f });
				PushText(rects, manualCenterX + 206.0f, headerBottom + 82.0f,
					runtimeText("CLEAR DRAUGHT"), uiScale * 0.72f, cyan);
				PushText(rects, manualCenterX + 206.0f, headerBottom + 124.0f,
					runtimeText("RESTORE 50 HEALTH + 45 STAMINA"), uiScale * 0.56f, kText);
				PushText(rects, manualCenterX + 206.0f, headerBottom + 161.0f,
					runtimeText("THREE SOUND STEPS · OR RANK 2 CORRECTION"), uiScale * 0.48f, kMutedText);
				PushItemThumbnail(rects, "moonleaf_murky_draught", manualCenterX + 34.0f,
					headerBottom + 262.0f, 142.0f, murky, GameUiColor{ 0.06f, 0.05f, 0.02f, 0.94f });
				PushText(rects, manualCenterX + 206.0f, headerBottom + 262.0f,
					runtimeText("MURKY DRAUGHT"), uiScale * 0.72f, murky);
				PushText(rects, manualCenterX + 206.0f, headerBottom + 304.0f,
					runtimeText("RESTORE 18 HEALTH · LOSE 12 STAMINA"), uiScale * 0.56f, kText);
				PushText(rects, manualCenterX + 206.0f, headerBottom + 341.0f,
					runtimeText("FAILURE REMAINS USABLE · COST IS PUBLIC"), uiScale * 0.48f, kMutedText);
				PushRect(rects, manualCenterX + 30.0f, headerBottom + 438.0f,
					manualCenterW - 60.0f, 146.0f, kOption);
				PushText(rects, manualCenterX + 48.0f, headerBottom + 454.0f,
					runtimeText("LAST WORKSHOP RESULT"), uiScale * 0.52f, violet);
				float resultY = headerBottom + 493.0f;
				for (const std::string& line : WrapTextToWidth(displayRuntimeText(
					crafting.lastResultLine.empty() ? "No manual batch has been bottled yet." : crafting.lastResultLine),
					manualCenterW - 100.0f, uiScale * 0.52f, 4u)) {
					PushText(rects, manualCenterX + 48.0f, resultY, line, uiScale * 0.52f, kText);
					resultY += 22.0f;
				}
			}

			PushRect(rects, manualRightX, headerBottom, manualRightW, footerTop - headerBottom, kPanel);
			PushText(rects, manualRightX + 18.0f, headerBottom + 15.0f,
				runtimeText(crafting.manualAlchemyActive ? "CHOOSE ONE PHYSICAL ACTION" : "COMMIT THE REAGENTS"),
				uiScale * 0.72f, amber);
			if (crafting.manualAlchemyActive && crafting.manualAtCorrectStation) {
				const float optionY = headerBottom + 76.0f;
				const float optionGap = 16.0f;
				const float optionH = (footerTop - optionY - 34.0f - optionGap * 2.0f) / 3.0f;
				const int selected = crafting.manualOptions.empty() ? 0 :
					(std::clamp)(mSelectedIndex, 0, static_cast<int>(crafting.manualOptions.size()) - 1);
				for (int index = 0; index < static_cast<int>(crafting.manualOptions.size()); ++index) {
					const auto& option = crafting.manualOptions[static_cast<size_t>(index)];
					const float y = optionY + static_cast<float>(index) * (optionH + optionGap);
					const bool highlighted = index == selected;
					const GameUiColor accent = index == 0 ? green : index == 1 ? amber : violet;
					PushRect(rects, manualRightX + 22.0f, y, manualRightW - 44.0f, optionH,
						highlighted ? kOptionSelected : kOption);
					PushRect(rects, manualRightX + 22.0f, y, 7.0f, optionH, accent);
					PushRectOutline(rects, manualRightX + 22.0f, y, manualRightW - 44.0f,
						optionH, highlighted ? 3.0f : 1.0f, highlighted ? accent : kMutedText);
					PushRpgIcon(rects, option.iconKind, manualRightX + 42.0f, y + 24.0f, 72.0f, accent);
					PushText(rects, manualRightX + 138.0f, y + 22.0f,
						displayRuntimeText(option.name), uiScale * 0.63f, kText);
					float optionTextY = y + 65.0f;
					for (const std::string& line : WrapTextToWidth(displayRuntimeText(option.description),
						manualRightW - 186.0f, uiScale * 0.49f, 4u)) {
						PushText(rects, manualRightX + 138.0f, optionTextY, line, uiScale * 0.49f,
							highlighted ? kText : kMutedText);
						optionTextY += 20.0f;
					}
					PushText(rects, manualRightX + 42.0f, y + optionH - 35.0f,
						runtimeText("CLICK CARD OR PRESS E"), uiScale * 0.46f,
						highlighted ? kText : kMutedText);
				}
			}
			else if (crafting.manualAlchemyActive) {
				PushRpgIcon(rects, "route", manualRightX + manualRightW * 0.5f - 68.0f,
					headerBottom + 132.0f, 136.0f, amber);
				PushTextCentered(rects, manualRightX + 30.0f, headerBottom + 304.0f,
					manualRightW - 60.0f, runtimeText("MOVE THE LIVE BATCH"), uiScale * 0.78f, amber);
				float lockedY = headerBottom + 360.0f;
				for (const std::string& line : WrapTextToWidth(displayRuntimeText(crafting.manualDisabledFeedback),
					manualRightW - 88.0f, uiScale * 0.58f, 5u)) {
					PushTextCentered(rects, manualRightX + 44.0f, lockedY,
						manualRightW - 88.0f, line, uiScale * 0.58f, kText);
					lockedY += 26.0f;
				}
			}
			else {
				PushText(rects, manualRightX + 30.0f, headerBottom + 82.0f,
					runtimeText("REQUIRED MATERIALS"), uiScale * 0.61f, amber);
				PushRpgIcon(rects, "herb", manualRightX + 34.0f, headerBottom + 132.0f, 78.0f, green);
				PushText(rects, manualRightX + 132.0f, headerBottom + 145.0f,
					runtimeText("WILD HERB") + "  x1", uiScale * 0.61f, kText);
				PushRpgIcon(rects, "gel", manualRightX + 34.0f, headerBottom + 236.0f, 78.0f, cyan);
				PushText(rects, manualRightX + 132.0f, headerBottom + 249.0f,
					runtimeText("SLIME GEL") + "  x1", uiScale * 0.61f, kText);
				PushRect(rects, manualRightX + 24.0f, headerBottom + 352.0f,
					manualRightW - 48.0f, 154.0f, kOption);
				PushText(rects, manualRightX + 42.0f, headerBottom + 369.0f,
					runtimeText("QUALITY CONTRACT"), uiScale * 0.52f, violet);
				float contractY = headerBottom + 408.0f;
				for (const std::string& line : WrapTextToWidth(runtimeText(
					"Three signals decide clear, standard, or murky quality. Mistakes reduce quality; they do not rewind the clock."),
					manualRightW - 88.0f, uiScale * 0.52f, 4u)) {
					PushText(rects, manualRightX + 42.0f, contractY, line, uiScale * 0.52f, kText);
					contractY += 22.0f;
				}
				const float actionY = footerTop - 92.0f;
				PushRect(rects, manualRightX + 22.0f, actionY,
					manualRightW - 44.0f, 58.0f, crafting.manualCanBegin ? kOptionSelected : kOption);
				PushRpgIcon(rects, crafting.manualCanBegin ? "mortar" : "lock",
					manualRightX + 36.0f, actionY + 8.0f, 42.0f,
					crafting.manualCanBegin ? green : kMutedText);
				PushTextCenteredInBox(rects, manualRightX + 86.0f, actionY,
					manualRightW - 118.0f, 58.0f,
					crafting.manualCanBegin ? runtimeText("COMMIT AND BEGIN 90s BATCH") :
					displayRuntimeText(crafting.manualDisabledFeedback),
					uiScale * 0.54f, crafting.manualCanBegin ? kText : kMutedText);
			}
			if (mFeedbackTimer > 0.0f && !mFeedbackText.empty()) {
				PushTextCentered(rects, manualRightX + 20.0f, footerTop - 130.0f,
					manualRightW - 40.0f, displayRuntimeText(mFeedbackText), uiScale * 0.48f, kWarnText);
			}
			PushRect(rects, margin, footerTop + 8.0f, vw - margin * 2.0f,
				vh - footerTop - margin, kHeader);
			PushTextCenteredInBox(rects, margin + 12.0f, footerTop + 8.0f,
				vw - margin * 2.0f - 24.0f, vh - footerTop - margin,
				runtimeText(crafting.manualAlchemyActive
					? "UP/DOWN ACTION   E / CLICK CHOOSE   ESC CLOSE · THE CLOCK CONTINUES IN THE WORLD"
					: "E / CLICK BEGIN   ESC CLOSE · MATERIALS ARE SPENT WHEN THE LIVE BATCH STARTS"),
				uiScale * 0.60f, kMutedText);
			return data;
		}
		PushRect(rects, 0.0f, 0.0f, vw, vh, GameUiColor{ 0.01f, 0.02f, 0.027f, 0.84f });
		PushRect(rects, margin, margin, vw - margin * 2.0f, 72.0f, kHeader);
		PushRect(rects, margin, margin, 7.0f, 72.0f, facilityAccent);
		PushText(rects, margin + 26.0f, margin + 10.0f,
			displayRuntimeText(crafting.facilityName), uiScale * 1.02f, kText);
		PushText(rects, margin + 28.0f, margin + 45.0f,
			displayRuntimeText(crafting.stageLine), uiScale * 0.56f, kMutedText);
		PushText(rects, vw - margin - 360.0f, margin + 22.0f,
			runtimeText(campKitchen ? "ONE PARTY MEAL · INGREDIENTS SPENT ON CONFIRM" :
				"ONE BATCH · SPENT ONLY ON CONFIRM"), uiScale * 0.53f, amber);

		const int recipeCount = static_cast<int>(crafting.recipes.size());
		const int selectedIndex = recipeCount > 0
			? (std::max)(0, (std::min)(mSelectedIndex, recipeCount - 1)) : 0;
		PushRect(rects, margin, headerBottom, leftW, footerTop - headerBottom, kPanel);
		PushText(rects, margin + 18.0f, headerBottom + 15.0f,
			runtimeText(campKitchen ? "CAMP MENU" : "FORMULA SHELF"), uiScale * 0.76f, facilityAccent);
		PushText(rects, margin + leftW - 278.0f, headerBottom + 18.0f,
			runtimeText("EFFECTS ARE PREVIEWED, NOT HIDDEN"), uiScale * 0.44f, kMutedText);
		const float cardY = headerBottom + 60.0f;
		const float cardGap = 12.0f;
		const float cardH = (footerTop - cardY - 18.0f - cardGap * 2.0f) / 3.0f;
		for (int index = 0; index < recipeCount; ++index) {
			const auto& recipe = crafting.recipes[static_cast<size_t>(index)];
			const GameUiColor accent = recipeColors[static_cast<size_t>((std::min)(index, 2))];
			const float y = cardY + static_cast<float>(index) * (cardH + cardGap);
			const bool selected = index == selectedIndex;
			PushRect(rects, margin + 22.0f, y + 5.0f, leftW - 36.0f, cardH, kPanelShadow);
			PushRect(rects, margin + 18.0f, y, leftW - 36.0f, cardH,
				selected ? kOptionSelected : kOption);
			PushRect(rects, margin + 18.0f, y, 6.0f, cardH, accent);
			PushRectOutline(rects, margin + 18.0f, y, leftW - 36.0f, cardH,
				selected ? 3.0f : 1.0f, selected ? accent : kMutedText);
			if (!PushItemThumbnail(rects, recipe.outputItemId, margin + 34.0f, y + 15.0f,
				88.0f, accent, GameUiColor{ 0.02f, 0.04f, 0.05f, 0.92f })) {
				PushRpgIcon(rects, recipe.iconKind, margin + 34.0f, y + 15.0f, 88.0f, accent);
			}
			float nameY = y + 16.0f;
			for (const std::string& line : WrapTextToWidth(displayRuntimeText(recipe.name),
				leftW - 180.0f, uiScale * 0.62f, 2u)) {
				PushText(rects, margin + 140.0f, nameY, line, uiScale * 0.62f, kText);
				nameY += 23.0f;
			}
			PushText(rects, margin + 140.0f, y + 72.0f,
				displayRuntimeText(recipe.discipline), uiScale * 0.50f, accent);
			PushText(rects, margin + 38.0f, y + 112.0f,
				runtimeText("MATERIAL SLOTS") + "  " + std::to_string(recipe.ingredients.size()) +
				"   ·   " + runtimeText(campKitchen ? "MEALS SHARED" : "IN PACK") + "  " +
				std::to_string(recipe.outputOwned),
				uiScale * 0.47f, kMutedText);
			PushRect(rects, margin + 38.0f, y + cardH - 42.0f, leftW - 76.0f, 28.0f,
				recipe.canCraft ? GameUiColor{ accent.r, accent.g, accent.b, 0.25f } : kDisabled);
			PushTextCenteredInBox(rects, margin + 42.0f, y + cardH - 42.0f,
				leftW - 84.0f, 28.0f,
				recipe.canCraft ? runtimeText("MATERIALS READY") : runtimeText("MATERIALS MISSING"),
				uiScale * 0.47f, recipe.canCraft ? accent : kRangeBad);
		}

		PushRect(rects, centerX, headerBottom, centerW, footerTop - headerBottom, kPanel);
		PushText(rects, centerX + 18.0f, headerBottom + 15.0f,
			runtimeText("MATERIAL FLOW"), uiScale * 0.76f, amber);
		PushText(rects, centerX + 20.0f, headerBottom + 47.0f,
			runtimeText("OWNED / REQUIRED · RED SLOTS SHOW THEIR SOURCE"), uiScale * 0.44f, kMutedText);
		if (recipeCount > 0) {
			const auto& recipe = crafting.recipes[static_cast<size_t>(selectedIndex)];
			const float slotY = headerBottom + 88.0f;
			const int materialSlotCount = campKitchen
				? (std::max)(1, static_cast<int>(recipe.ingredients.size())) : 3;
			const float availableSlotH = (footerTop - slotY - 36.0f - 24.0f) /
				static_cast<float>(materialSlotCount);
			// Keep the party-status card wholly above the footer at the 16:10
			// formal-capture height. Ingredient cards still retain enough room for
			// a two-line source, but no longer push party state out of view.
			const float slotH = campKitchen ? (std::min)(185.0f, availableSlotH) : availableSlotH;
			for (int index = 0; index < materialSlotCount; ++index) {
				const auto* ingredient = index < static_cast<int>(recipe.ingredients.size())
					? &recipe.ingredients[static_cast<size_t>(index)] : nullptr;
				const float y = slotY + static_cast<float>(index) * (slotH + 12.0f);
				const GameUiColor accent = ingredient && ingredient->sufficient ? green : kRangeBad;
				PushRect(rects, centerX + 20.0f, y, centerW - 40.0f, slotH,
					ingredient ? kOption : GameUiColor{ 0.025f, 0.035f, 0.045f, 0.60f });
				PushRect(rects, centerX + 20.0f, y, 6.0f, slotH, ingredient ? accent : kMutedText);
				PushRectOutline(rects, centerX + 20.0f, y, centerW - 40.0f, slotH, 2.0f,
					ingredient ? accent : kMutedText);
				if (!ingredient) {
					PushRpgIcon(rects, "lock", centerX + centerW * 0.5f - 28.0f,
						y + 24.0f, 56.0f, kMutedText);
					PushTextCentered(rects, centerX + 30.0f, y + 96.0f, centerW - 60.0f,
						runtimeText("NO CATALYST REQUIRED"), uiScale * 0.47f, kMutedText);
					continue;
				}
				const char* role = index == 0 ? "BASE" : index == 1 ? "MAIN EFFECT" : "CATALYST";
				PushText(rects, centerX + 132.0f, y + 88.0f,
					runtimeText(role), uiScale * 0.43f, accent);
				if (!PushItemThumbnail(rects, ingredient->itemId, centerX + 36.0f, y + 17.0f,
					76.0f, accent)) {
					PushRpgIcon(rects, "material", centerX + 36.0f, y + 17.0f, 76.0f, accent);
				}
				PushText(rects, centerX + 132.0f, y + 17.0f,
					displayRuntimeText(ingredient->name), uiScale * 0.60f, kText);
				PushText(rects, centerX + 132.0f, y + 53.0f,
					std::to_string(ingredient->owned) + " / " + std::to_string(ingredient->required),
					uiScale * 0.70f, accent);
				float sourceY = y + 116.0f;
				for (const std::string& line : WrapTextToWidth(displayRuntimeText(ingredient->source),
					centerW - 72.0f, uiScale * 0.46f, 2u)) {
					PushText(rects, centerX + 36.0f, sourceY, line, uiScale * 0.46f, kMutedText);
					sourceY += 19.0f;
				}
			}
			if (campKitchen) {
				const float partyY = slotY + static_cast<float>(materialSlotCount) * (slotH + 12.0f) + 8.0f;
				PushRect(rects, centerX + 20.0f, partyY, centerW - 40.0f, 126.0f,
					GameUiColor{ amber.r * 0.10f, amber.g * 0.10f, amber.b * 0.10f, 0.94f });
				PushRect(rects, centerX + 20.0f, partyY, 6.0f, 126.0f, amber);
				PushText(rects, centerX + 38.0f, partyY + 13.0f,
					runtimeText("PARTY AT THE FIRE"), uiScale * 0.54f, amber);
				PushRpgIcon(rects, crafting.companionPresent ? "companion" : "campfire",
					centerX + 38.0f, partyY + 48.0f, 56.0f, crafting.companionPresent ? green : kMutedText);
				PushText(rects, centerX + 112.0f, partyY + 56.0f,
					runtimeText(crafting.companionPresent
						? "NIA PRESENT · CURRENT BOND" : "SOLO MEAL · RECOVERY APPLIES TO YOU") +
						(crafting.companionPresent ? "  " + std::to_string(crafting.companionBond) : std::string{}),
					uiScale * 0.48f, crafting.companionPresent ? green : kMutedText);
			}
		}

		PushRect(rects, rightX, headerBottom, rightW, footerTop - headerBottom, kPanel);
		if (recipeCount > 0) {
			const auto& recipe = crafting.recipes[static_cast<size_t>(selectedIndex)];
			const GameUiColor accent = recipeColors[static_cast<size_t>((std::min)(selectedIndex, 2))];
			PushRect(rects, rightX, headerBottom, 7.0f, footerTop - headerBottom, accent);
			PushItemThumbnail(rects, recipe.outputItemId, rightX + 24.0f, headerBottom + 20.0f,
				132.0f, accent, GameUiColor{ 0.02f, 0.04f, 0.05f, 0.92f });
			float titleY = headerBottom + 24.0f;
			for (const std::string& line : WrapTextToWidth(displayRuntimeText(recipe.name),
				rightW - 194.0f, uiScale * 0.70f, 3u)) {
				PushText(rects, rightX + 176.0f, titleY, line, uiScale * 0.70f, kText);
				titleY += 26.0f;
			}
			PushText(rects, rightX + 178.0f, headerBottom + 113.0f,
				displayRuntimeText(recipe.quality), uiScale * 0.57f, accent);
			PushText(rects, rightX + 178.0f, headerBottom + 142.0f,
				runtimeText(campKitchen ? "MEALS SHARED" : "IN PACK") + "  x" +
				std::to_string(recipe.outputOwned), uiScale * 0.50f, kMutedText);
			float factY = headerBottom + 194.0f;
			const float factHeight = campKitchen ? 100.0f : 128.0f;
			const float factStep = factHeight + (campKitchen ? 8.0f : 14.0f);
			const auto fact = [&](const char* title, const std::string& value,
				const GameUiColor& factAccent) {
				PushRect(rects, rightX + 22.0f, factY, rightW - 44.0f, factHeight,
					GameUiColor{ factAccent.r * 0.10f, factAccent.g * 0.10f, factAccent.b * 0.10f, 0.94f });
				PushRect(rects, rightX + 22.0f, factY, 5.0f, factHeight, factAccent);
				PushText(rects, rightX + 36.0f, factY + 10.0f, runtimeText(title), uiScale * 0.51f, factAccent);
				float y = factY + 43.0f;
				for (const std::string& line : WrapTextToWidth(displayRuntimeText(value),
					rightW - 76.0f, uiScale * 0.56f, 3u)) {
					PushText(rects, rightX + 36.0f, y, line, uiScale * 0.56f, kText);
					y += 23.0f;
				}
				factY += factStep;
			};
			fact("PREDICTED EFFECT", recipe.effect, green);
			fact("COST / SIDE EFFECT", recipe.sideEffect,
				selectedIndex == 1 ? violet : amber);
			const float actionY = footerTop - 94.0f;
			if (campKitchen && !crafting.lastResultLine.empty()) {
				const float resultHeight = (std::max)(70.0f, actionY - factY - 10.0f);
				PushRect(rects, rightX + 22.0f, factY, rightW - 44.0f, resultHeight,
					GameUiColor{ facilityAccent.r * 0.10f, facilityAccent.g * 0.10f,
						facilityAccent.b * 0.10f, 0.94f });
				PushRect(rects, rightX + 22.0f, factY, 5.0f, resultHeight, facilityAccent);
				PushText(rects, rightX + 36.0f, factY + 7.0f,
					runtimeText("LAST PARTY REACTION"), uiScale * 0.47f, facilityAccent);
				float resultTextY = factY + 32.0f;
				for (const std::string& line : WrapTextToWidth(displayRuntimeText(crafting.lastResultLine),
					rightW - 76.0f, uiScale * 0.44f, 4u)) {
					PushText(rects, rightX + 36.0f, resultTextY, line, uiScale * 0.44f, kText);
					resultTextY += 17.0f;
				}
			}
			PushRect(rects, rightX + 24.0f, actionY, rightW - 48.0f, 56.0f,
				recipe.canCraft ? kOptionSelected : kOption);
			PushRpgIcon(rects, recipe.canCraft ? "hammer" : "lock", rightX + 34.0f,
				actionY + 7.0f, 42.0f, recipe.canCraft ? accent : kMutedText);
			PushTextCenteredInBox(rects, rightX + 82.0f, actionY, rightW - 118.0f, 56.0f,
				recipe.canCraft ? runtimeText(campKitchen ? "COOK AND SHARE NOW" : "CRAFT ONE BATCH") :
					displayRuntimeText(recipe.disabledFeedback),
				uiScale * 0.60f, recipe.canCraft ? kText : kMutedText);
		}
		if (mFeedbackTimer > 0.0f && !mFeedbackText.empty()) {
			PushTextCentered(rects, rightX + 20.0f, footerTop - 126.0f, rightW - 40.0f,
				displayRuntimeText(mFeedbackText), uiScale * 0.50f, kWarnText);
		}
		PushRect(rects, margin, footerTop + 8.0f, vw - margin * 2.0f, vh - footerTop - margin, kHeader);
		PushTextCenteredInBox(rects, margin + 12.0f, footerTop + 8.0f,
			vw - margin * 2.0f - 24.0f, vh - footerTop - margin,
			runtimeText(campKitchen
				? "UP/DOWN MEAL   E / CLICK SHARE   ESC CLOSE · EFFECT APPLIES TO THE PRESENT PARTY"
				: "UP/DOWN FORMULA   E / CLICK CRAFT   ESC CLOSE · OUTPUT ENTERS YOUR PACK"),
			uiScale * 0.60f, kMutedText);
		return data;
	}

	if (mPanel == Panel::Party) {
		const IsekaiSandboxNamedCompanionFeedback companion =
			BuildIsekaiSandboxNamedCompanionFeedback();
		const IsekaiSandboxPellaPartnershipFeedback pella =
			BuildIsekaiSandboxPellaPartnershipFeedback();
		const IsekaiSandboxPlayerGrowthFeedback growth =
			BuildIsekaiSandboxPlayerGrowthFeedback();
		const auto tr = [&](const char* zh, const char* en, const char* ja) -> std::string {
			return mLanguage == GameUiLanguage::English ? std::string(en) :
				(mLanguage == GameUiLanguage::Japanese ? std::string(ja) : std::string(zh));
		};
		const float uiScale = (vw < 1300.0f ? 1.72f : 2.08f) *
			(mLanguage == GameUiLanguage::English ? 1.10f : 1.0f);
		const PartyPanelLayout layout = BuildPartyPanelLayout(vw, vh);
		const GameUiColor accent = { 0.34f, 0.82f, 0.92f, 1.0f };
		const GameUiColor ally = { 0.34f, 0.88f, 0.60f, 1.0f };
		const GameUiColor scholar = { 0.72f, 0.56f, 0.96f, 1.0f };
		const GameUiColor leader = { 0.96f, 0.72f, 0.30f, 1.0f };
		const int memberCount = 1 + (companion.joined ? 1 : 0) + (pella.joined ? 1 : 0);
		const int deployedCount = 1 + (companion.followsPlayer ? 1 : 0) +
			(pella.activeInOldRuins ? 1 : 0);
		const int reserveCount = (std::max)(0, memberCount - deployedCount);
		PushRect(rects, 0.0f, 0.0f, vw, vh, GameUiColor{ 0.012f, 0.018f, 0.026f, 0.86f });
		PushRect(rects, layout.margin, layout.margin, vw - layout.margin * 2.0f,
			layout.headerBottom - layout.margin - 12.0f, kHeader);
		PushRect(rects, layout.margin, layout.margin, 7.0f,
			layout.headerBottom - layout.margin - 12.0f, accent);
		PushText(rects, layout.margin + 26.0f, layout.margin + 13.0f,
			tr("队伍", "PARTY", "パーティ"), uiScale * 1.10f, kText);
		PushText(rects, layout.margin + 28.0f, layout.margin + 50.0f,
			tr("成员", "MEMBERS", "隊員") + " " + std::to_string(memberCount) + "/3   ·   " +
			tr("同行", "DEPLOYED", "同行") + " " + std::to_string(deployedCount) + "   ·   " +
			tr("留守", "RESERVE", "待機") + " " + std::to_string(reserveCount),
			uiScale * 0.57f, kMutedText);

		PushRect(rects, layout.margin, layout.headerBottom, layout.leftWidth,
			layout.footerTop - layout.headerBottom, kPanel);
		PushText(rects, layout.margin + 18.0f, layout.headerBottom + 14.0f,
			tr("成员名册", "ROSTER", "隊員名簿"), uiScale * 0.76f, accent);
		const auto rosterCard = [&](int memberIndex, const char* icon, const std::string& name,
			const std::string& role, const std::string& status, GameUiColor color, bool available) {
			const float y = layout.rosterY + static_cast<float>(memberIndex) *
				(layout.rosterCardHeight + layout.rosterGap);
			const bool selected = mRpgFocusArea == memberIndex;
			PushRect(rects, layout.rosterX, y, layout.rosterWidth, layout.rosterCardHeight,
				selected ? kOptionSelected : available ? kOption : kDisabled);
			PushRect(rects, layout.rosterX, y, 7.0f, layout.rosterCardHeight,
				available ? color : kMutedText);
			PushRectOutline(rects, layout.rosterX, y, layout.rosterWidth, layout.rosterCardHeight,
				selected ? 3.0f : 1.0f, selected ? color : kMutedText);
			PushRpgIcon(rects, available ? icon : "lock", layout.rosterX + 18.0f,
				y + 18.0f, (std::min)(82.0f, layout.rosterCardHeight - 36.0f), available ? color : kMutedText);
			const float textX = layout.rosterX + 118.0f;
			const float textWidth = layout.rosterWidth - 136.0f;
			PushText(rects, textX, y + 18.0f,
				FitTextToWidth(name, textWidth, uiScale * 0.64f), uiScale * 0.64f,
				available ? kText : kMutedText);
			PushText(rects, textX, y + 57.0f,
				FitTextToWidth(role, textWidth, uiScale * 0.49f), uiScale * 0.49f,
				available ? color : kMutedText);
			PushText(rects, textX, y + 92.0f,
				FitTextToWidth(status, textWidth, uiScale * 0.45f), uiScale * 0.45f, kMutedText);
		};
		const std::string niaMode = companion.travelMode == IsekaiSandboxCompanionTravelMode::FullAssist
			? tr("同行协战", "FULL ASSIST", "同行戦闘")
			: companion.travelMode == IsekaiSandboxCompanionTravelMode::DefensiveFollow
				? tr("谨慎同行", "DEFENSIVE FOLLOW", "慎重同行")
				: tr("留守", "RESERVE", "待機");
		rosterCard(0, "star", tr("你", "YOU", "あなた"),
			tr("队长 · 异世界冒险者", "LEADER · OTHERWORLD ADVENTURER", "隊長・異世界冒険者"),
			tr("等级", "LEVEL", "レベル") + " " + std::to_string(growth.level), leader, true);
		rosterCard(1, "companion",
			companion.joined ? runtimeText(companion.name) : tr("妮娅", "NIA", "ニア"),
			companion.joined ? runtimeText(companion.roleName) : tr("未加入", "NOT IN PARTY", "未加入"),
			companion.joined ? niaMode : tr("无队伍权限", "NO PARTY ACCESS", "部隊権限なし"),
			ally, companion.joined);
		rosterCard(2, "resonance",
			pella.joined ? runtimeText(pella.companion.name) : tr("佩拉", "PELLA", "ペラ"),
			pella.joined ? runtimeText(pella.companion.roleName) : tr("未加入", "NOT IN PARTY", "未加入"),
			pella.joined ? tr("区域协作者", "REGIONAL SPECIALIST", "地域専門家") :
				tr("无队伍权限", "NO PARTY ACCESS", "部隊権限なし"), scholar, pella.joined);

		PushRect(rects, layout.rightX, layout.headerBottom, layout.rightWidth,
			layout.footerTop - layout.headerBottom, kPanel);
		PushText(rects, layout.rightX + 18.0f, layout.headerBottom + 14.0f,
			tr("成员资料", "MEMBER", "隊員"), uiScale * 0.76f, accent);
		const bool selectedNia = mRpgFocusArea == 1;
		const bool selectedPella = mRpgFocusArea == 2;
		const GameUiColor selectedColor = selectedNia ? ally : selectedPella ? scholar : leader;
		const char* selectedIcon = selectedNia ? "companion" : selectedPella ? "resonance" : "star";
		const bool selectedAvailable = !selectedNia || companion.joined;
		const bool pellaAvailable = !selectedPella || pella.joined;
		PushRect(rects, layout.detailX, layout.detailY, layout.detailWidth, layout.detailHeight,
			GameUiColor{ 0.035f, 0.07f, 0.085f, 0.96f });
		PushRect(rects, layout.detailX, layout.detailY, 7.0f, layout.detailHeight,
			selectedAvailable && pellaAvailable ? selectedColor : kMutedText);
		PushRpgIcon(rects, selectedAvailable && pellaAvailable ? selectedIcon : "lock",
			layout.detailX + 24.0f, layout.detailY + 28.0f, 116.0f,
			selectedAvailable && pellaAvailable ? selectedColor : kMutedText,
			GameUiColor{ 0.02f, 0.035f, 0.05f, 0.95f });
		const float infoX = layout.detailX + 168.0f;
		const float infoWidth = layout.detailWidth - 194.0f;
		std::string selectedName = tr("你", "YOU", "あなた");
		std::string selectedRole = tr("队长 · 异世界冒险者", "LEADER · OTHERWORLD ADVENTURER", "隊長・異世界冒険者");
		std::string selectedStatus = tr("可行动", "READY", "行動可能");
		std::string selectedEquipment = tr("玩家装备", "PLAYER EQUIPMENT", "プレイヤー装備");
		if (selectedNia) {
			selectedName = companion.joined ? runtimeText(companion.name) : tr("妮娅", "NIA", "ニア");
			selectedRole = companion.joined ? runtimeText(companion.roleName) : tr("未加入队伍", "NOT IN PARTY", "未加入");
			selectedStatus = companion.joined ? niaMode : tr("不可部署", "UNAVAILABLE", "配備不可");
			selectedEquipment = companion.joined ? runtimeText(companion.equipmentLine) : tr("无队伍装备记录", "NO PARTY EQUIPMENT RECORD", "部隊装備記録なし");
		}
		else if (selectedPella) {
			selectedName = pella.joined ? runtimeText(pella.companion.name) : tr("佩拉", "PELLA", "ペラ");
			selectedRole = pella.joined ? runtimeText(pella.companion.roleName) : tr("未加入队伍", "NOT IN PARTY", "未加入");
			selectedStatus = pella.joined ? runtimeText(pella.statusLine) : tr("不可部署", "UNAVAILABLE", "配備不可");
			selectedEquipment = pella.joined ? runtimeText(pella.companion.equipmentLine) : tr("无队伍装备记录", "NO PARTY EQUIPMENT RECORD", "部隊装備記録なし");
		}
		PushText(rects, infoX, layout.detailY + 24.0f,
			FitTextToWidth(selectedName, infoWidth, uiScale * 0.76f), uiScale * 0.76f, kText);
		PushText(rects, infoX, layout.detailY + 67.0f,
			FitTextToWidth(selectedRole, infoWidth, uiScale * 0.52f), uiScale * 0.52f, selectedColor);
		PushText(rects, infoX, layout.detailY + 105.0f,
			tr("状态", "STATUS", "状態") + "  " +
				FitTextToWidth(selectedStatus, infoWidth * 0.72f, uiScale * 0.48f), uiScale * 0.48f, kText);
		PushText(rects, infoX, layout.detailY + 143.0f,
			tr("装备", "EQUIPMENT", "装備") + "  " +
				FitTextToWidth(selectedEquipment, infoWidth * 0.70f, uiScale * 0.44f), uiScale * 0.44f, kMutedText);
		if (selectedNia && companion.joined) {
			PushBar(rects, infoX, layout.detailY + layout.detailHeight - 40.0f,
				infoWidth * 0.66f, 22.0f, companion.health,
				(std::max)(1.0f, companion.maxHealth), ally,
				tr("生命", "HP", "HP") + " " + std::to_string(static_cast<int>(companion.health)) + "/" +
					std::to_string(static_cast<int>(companion.maxHealth)), uiScale * 0.42f);
			PushText(rects, infoX + infoWidth * 0.70f, layout.detailY + layout.detailHeight - 39.0f,
				tr("羁绊", "BOND", "絆") + " " + std::to_string(companion.bond), uiScale * 0.44f, ally);
		}

		PushText(rects, layout.detailX, layout.commandY - 40.0f,
			mRpgFocusArea == 0 ? tr("管理", "MANAGE", "管理") : tr("部署命令", "DEPLOYMENT", "配備命令"),
			uiScale * 0.68f, selectedColor);
		if (mRpgFocusArea == 0) {
			struct PlayerAction { const char* zh; const char* en; const char* ja; const char* icon; };
			const PlayerAction actions[] = {
				{ "角色成长", "CHARACTER", "キャラクター", "star" },
				{ "背包与装备", "PACK & EQUIPMENT", "荷物と装備", "pouch" }
			};
			for (int index = 0; index < 2; ++index) {
				const float y = layout.commandY + static_cast<float>(index) *
					(layout.commandHeight + layout.commandGap);
				const bool selected = mSelectedIndex == index;
				PushRect(rects, layout.detailX, y, layout.detailWidth, layout.commandHeight,
					selected ? kOptionSelected : kOption);
				PushRectOutline(rects, layout.detailX, y, layout.detailWidth, layout.commandHeight,
					selected ? 3.0f : 1.0f, selected ? leader : kMutedText);
				PushRpgIcon(rects, actions[index].icon, layout.detailX + 24.0f, y + 18.0f,
					(std::min)(72.0f, layout.commandHeight - 36.0f), leader);
				PushText(rects, layout.detailX + 120.0f, y + 24.0f,
					tr(actions[index].zh, actions[index].en, actions[index].ja), uiScale * 0.62f, kText);
			}
		}
		else if (selectedNia) {
			struct OrderCard { const char* zh; const char* en; const char* ja; const char* detailZh; const char* detailEn; const char* detailJa; const char* icon; IsekaiSandboxCompanionTravelMode mode; GameUiColor color; };
			const OrderCard orders[] = {
				{ "同行协战", "FULL ASSIST", "同行戦闘", "参战 · 可受伤 · 主动攻击", "COMBAT · CAN BE HURT · ATTACKS", "参戦・被弾あり・攻撃", "sword", IsekaiSandboxCompanionTravelMode::FullAssist, { 0.96f, 0.62f, 0.28f, 1.0f } },
				{ "谨慎同行", "DEFENSIVE FOLLOW", "慎重同行", "同行 · 不参战", "FOLLOWS · NO COMBAT", "同行・非戦闘", "shield", IsekaiSandboxCompanionTravelMode::DefensiveFollow, { 0.36f, 0.78f, 0.96f, 1.0f } },
				{ "留守", "RESERVE", "待機", "不进入遭遇战 · 保留共享背包", "NO ENCOUNTERS · SHARED PACK KEPT", "遭遇戦不参加・共有荷物維持", "campfire", IsekaiSandboxCompanionTravelMode::Reserve, { 0.56f, 0.70f, 0.82f, 1.0f } }
			};
			for (int index = 0; index < 3; ++index) {
				const float y = layout.commandY + static_cast<float>(index) *
					(layout.commandHeight + layout.commandGap);
				const bool selected = mSelectedIndex == index;
				const bool current = companion.joined && companion.travelMode == orders[index].mode;
				const GameUiColor color = companion.joined ? orders[index].color : kMutedText;
				PushRect(rects, layout.detailX, y, layout.detailWidth, layout.commandHeight,
					selected ? kOptionSelected : companion.joined ? kOption : kDisabled);
				PushRect(rects, layout.detailX, y, 7.0f, layout.commandHeight, color);
				PushRectOutline(rects, layout.detailX, y, layout.detailWidth, layout.commandHeight,
					selected ? 3.0f : 1.0f, selected ? color : kMutedText);
				PushRpgIcon(rects, companion.joined ? orders[index].icon : "lock",
					layout.detailX + 24.0f, y + 18.0f,
					(std::min)(72.0f, layout.commandHeight - 36.0f), color);
				PushText(rects, layout.detailX + 120.0f, y + 18.0f,
					tr(orders[index].zh, orders[index].en, orders[index].ja), uiScale * 0.60f, color);
				if (current) PushText(rects, layout.detailX + layout.detailWidth - 122.0f, y + 20.0f,
					tr("当前", "CURRENT", "現在"), uiScale * 0.43f, ally);
				PushText(rects, layout.detailX + 120.0f, y + 60.0f,
					tr(orders[index].detailZh, orders[index].detailEn, orders[index].detailJa),
					uiScale * 0.45f, companion.joined ? kText : kMutedText);
			}
			PushRect(rects, layout.detailX, layout.utilityY, layout.detailWidth, layout.utilityHeight,
				mSelectedIndex == 3 ? kOptionSelected : companion.joined ? kStrategicButton : kDisabled);
			PushRectOutline(rects, layout.detailX, layout.utilityY, layout.detailWidth, layout.utilityHeight,
				mSelectedIndex == 3 ? 3.0f : 1.0f, mSelectedIndex == 3 ? accent : kMutedText);
			PushRpgIcon(rects, companion.joined ? "pouch" : "lock", layout.detailX + 16.0f,
				layout.utilityY + 6.0f, 40.0f, companion.joined ? accent : kMutedText);
			PushTextCenteredInBox(rects, layout.detailX + 68.0f, layout.utilityY,
				layout.detailWidth - 84.0f, layout.utilityHeight,
				tr("共享背包", "SHARED PACK", "共有荷物"), uiScale * 0.54f,
				companion.joined ? kText : kMutedText);
		}
		else {
			PushRect(rects, layout.detailX, layout.commandY, layout.detailWidth,
				(std::min)(118.0f, layout.commandHeight), kDisabled);
			PushRpgIcon(rects, "lock", layout.detailX + 24.0f, layout.commandY + 22.0f,
				64.0f, kMutedText);
			PushText(rects, layout.detailX + 116.0f, layout.commandY + 25.0f,
				pella.joined ? tr("无可调整命令", "NO ADJUSTABLE ORDER", "変更可能な命令なし") :
					tr("未加入队伍", "NOT IN PARTY", "未加入"), uiScale * 0.58f, kMutedText);
		}
		if (mFeedbackTimer > 0.0f && !mFeedbackText.empty()) {
			PushTextCentered(rects, layout.detailX, layout.footerTop - 100.0f, layout.detailWidth,
				mFeedbackText, uiScale * 0.45f, kWarnText);
		}
		PushRect(rects, layout.margin, layout.footerTop + 8.0f, vw - layout.margin * 2.0f,
			vh - layout.footerTop - layout.margin, kHeader);
		PushTextCenteredInBox(rects, layout.margin + 12.0f, layout.footerTop + 8.0f,
			vw - layout.margin * 2.0f - 24.0f, vh - layout.footerTop - layout.margin,
			tr("左右选择成员 · 上下选择操作 · E／点击确认 · P／ESC 关闭",
				"LEFT/RIGHT MEMBER · UP/DOWN ACTION · E/CLICK CONFIRM · P/ESC CLOSE",
				"左右で隊員・上下で操作・E／クリック決定・P／ESC 閉じる"),
			uiScale * 0.60f, kMutedText);
		return data;
	}

	if (mPanel == Panel::Character) {
		const IsekaiSandboxPlayerGrowthFeedback growth = BuildIsekaiSandboxPlayerGrowthFeedback();
		const float uiScaleBase = vw < 1300.0f ? 1.62f : 2.0f;
		// The Latin atlas has a smaller apparent x-height than the CJK atlas.
		// Give English its own optical scale instead of forcing every script
		// through one nominal point size.
		const float uiScale = uiScaleBase *
			(mLanguage == GameUiLanguage::English ? 1.18f : 1.0f);
		const float margin = (std::max)(20.0f, vw * 0.018f);
		const float headerBottom = (std::max)(112.0f, vh * 0.12f);
		const float footerTop = vh - (std::max)(78.0f, vh * 0.085f);
		const float leftW = vw * 0.38f;
		const float centerX = margin + leftW + 16.0f;
		const float centerW = vw * 0.27f;
		const float rightX = centerX + centerW + 16.0f;
		const float rightW = vw - margin - rightX;
		const GameUiColor accent = { 0.70f, 0.48f, 0.96f, 1.0f };
		const GameUiColor xpAccent = { 0.36f, 0.86f, 0.70f, 1.0f };
		const GameUiColor scrim = { 0.012f, 0.018f, 0.026f, 0.78f };
		PushRect(rects, 0.0f, 0.0f, vw, headerBottom, scrim);
		PushRect(rects, 0.0f, headerBottom, centerX, footerTop - headerBottom, scrim);
		PushRect(rects, centerX + centerW, headerBottom, vw - centerX - centerW, footerTop - headerBottom, scrim);
		PushRect(rects, 0.0f, footerTop, vw, vh - footerTop, scrim);
		PushRect(rects, margin, margin, vw - margin * 2.0f, 72.0f, kHeader);
		PushRect(rects, margin, margin, 7.0f, 72.0f, accent);
		PushText(rects, margin + 26.0f, margin + 12.0f,
			runtimeText("CHARACTER & GROWTH"), uiScale * 1.06f, kText);
		PushText(rects, margin + 28.0f, margin + 46.0f,
			runtimeText("Meaningful actions shape skills; milestones change real systems."),
			uiScale * 0.60f, kMutedText);
		PushText(rects, vw - margin - 350.0f, margin + 22.0f,
			runtimeText("MILESTONE POINTS") + "  " + std::to_string(growth.unspentMilestoneChoices),
			uiScale * 0.72f, growth.unspentMilestoneChoices > 0 ? kWarnText : kMutedText);

		PushRect(rects, margin, headerBottom, leftW, footerTop - headerBottom, kPanel);
		PushText(rects, margin + 18.0f, headerBottom + 15.0f,
			runtimeText("SKILL PRACTICE"), uiScale * 0.76f, accent);
		PushText(rects, margin + leftW - 290.0f, headerBottom + 17.0f,
			runtimeText("SAFE REPETITION GIVES NO FULL CREDIT"), uiScale * 0.48f, kMutedText);
		const float skillGap = 9.0f;
		const float skillX = margin + 15.0f;
		const float skillY = headerBottom + 58.0f;
		const float skillW = (leftW - 30.0f - skillGap * 2.0f) / 3.0f;
		const float skillH = (footerTop - skillY - 18.0f - skillGap * 2.0f) / 3.0f;
		for (int index = 0; index < static_cast<int>(growth.skills.size()); ++index) {
			const auto& skill = growth.skills[static_cast<size_t>(index)];
			const float x = skillX + static_cast<float>(index % 3) * (skillW + skillGap);
			const float y = skillY + static_cast<float>(index / 3) * (skillH + skillGap);
			const GameUiColor skillAccent = RpgSemanticAccent(skill.iconKind);
			PushRect(rects, x + 3.0f, y + 4.0f, skillW, skillH, kPanelShadow);
			PushRect(rects, x, y, skillW, skillH, kOption);
			PushRect(rects, x, y, 5.0f, skillH, skillAccent);
			PushRectOutline(rects, x, y, skillW, skillH, 1.0f, kMutedText);
			PushRpgIcon(rects, skill.iconKind, x + 12.0f, y + 11.0f, 50.0f, skillAccent);
			PushText(rects, x + 73.0f, y + 11.0f,
				runtimeText(skill.name), uiScale * 0.59f, kText);
			PushText(rects, x + 73.0f, y + 39.0f,
				runtimeText("RANK") + " " + std::to_string(skill.rank),
				uiScale * 0.47f, skillAccent);
			PushText(rects, x + 12.0f, y + 71.0f,
				runtimeText("PRACTICE") + " " + std::to_string(skill.rankProgress) + "/20",
				uiScale * 0.45f, skillAccent);
			if (skill.meaningfulActions > 0) {
				PushRpgIcon(rects, "star", x + skillW - 42.0f, y + 9.0f, 30.0f,
					xpAccent, GameUiColor{ 0.02f, 0.05f, 0.06f, 0.92f });
				PushTextCenteredInBox(rects, x + skillW - 42.0f, y + 9.0f, 30.0f, 30.0f,
					std::to_string(skill.meaningfulActions), uiScale * 0.43f, kText);
			}
			PushBar(rects, x + 12.0f, y + 97.0f, skillW - 24.0f, 16.0f,
				static_cast<float>(skill.rankProgress), 20.0f, skillAccent, "", uiScale * 0.40f);
			float textY = y + 126.0f;
			for (const std::string& line : WrapTextToWidth(
				runtimeText(skill.description), skillW - 24.0f, uiScale * 0.43f, 3u)) {
				PushText(rects, x + 12.0f, textY, line, uiScale * 0.43f, kMutedText);
				textY += mLanguage == GameUiLanguage::English ? 19.0f : 16.0f;
			}
		}

		PushRectOutline(rects, centerX, headerBottom, centerW, footerTop - headerBottom, 3.0f, accent);
		PushRect(rects, centerX + 8.0f, headerBottom + 8.0f, centerW - 16.0f, 44.0f,
			GameUiColor{ 0.02f, 0.04f, 0.06f, 0.84f });
		PushTextCenteredInBox(rects, centerX + 8.0f, headerBottom + 8.0f, centerW - 16.0f, 44.0f,
			runtimeText("YOUR OTHERWORLD ADVENTURER"), uiScale * 0.69f, kText);
		const float badgeSize = 86.0f;
		const float badgeX = centerX + (centerW - badgeSize) * 0.5f;
		const float badgeY = footerTop - 215.0f;
		PushRpgIcon(rects, "star", badgeX, badgeY, badgeSize, accent,
			GameUiColor{ 0.03f, 0.04f, 0.06f, 0.82f });
		PushTextCenteredInBox(rects, badgeX, badgeY, badgeSize, badgeSize,
			std::to_string(growth.level), uiScale * 1.16f, kText);
		PushTextCentered(rects, centerX + 16.0f, badgeY + badgeSize + 8.0f, centerW - 32.0f,
			runtimeText("ADVENTURER LEVEL"), uiScale * 0.59f, accent);
		const float xpInto = static_cast<float>(growth.totalExperience - growth.currentLevelStartExperience);
		const float xpNeeded = static_cast<float>((std::max)(1,
			growth.nextLevelExperience - growth.currentLevelStartExperience));
		PushBar(rects, centerX + 26.0f, footerTop - 84.0f, centerW - 52.0f, 28.0f,
			xpInto, xpNeeded, xpAccent,
			runtimeText("XP") + " " + std::to_string(growth.totalExperience) + "/" +
				std::to_string(growth.nextLevelExperience), uiScale * 0.51f);
		PushRect(rects, centerX + 26.0f, footerTop - 52.0f, centerW - 52.0f, 42.0f,
			GameUiColor{ 0.02f, 0.04f, 0.06f, 0.82f });
		float growthSourceY = footerTop - 49.0f;
		for (const std::string& line : WrapTextToWidth(
			runtimeText(growth.lastGrowthSource), centerW - 40.0f, uiScale * 0.45f, 2u)) {
			PushTextCentered(rects, centerX + 20.0f, growthSourceY, centerW - 40.0f,
				line, uiScale * 0.45f, kMutedText);
			growthSourceY += mLanguage == GameUiLanguage::English ? 20.0f : 17.0f;
		}

		PushRect(rects, rightX, headerBottom, rightW, footerTop - headerBottom, kPanel);
		PushRect(rects, rightX, headerBottom, 6.0f, footerTop - headerBottom, accent);
		PushText(rects, rightX + 22.0f, headerBottom + 15.0f,
			runtimeText("FIRST MILESTONE"), uiScale * 0.78f, accent);
		PushText(rects, rightX + 24.0f, headerBottom + 48.0f,
			growth.unspentMilestoneChoices > 0 && growth.selectedPerk == IsekaiSandboxPlayerMilestonePerk::None
				? runtimeText("Choose one. The other path closes for this life.")
				: growth.selectedPerk == IsekaiSandboxPlayerMilestonePerk::None
				? runtimeText("Reach level 2 through a meaningful challenge.")
				: runtimeText("This milestone is now changing your world."),
			uiScale * 0.54f, kMutedText);
		struct PerkCard { const char* title; const char* icon; const char* effect; const char* system; IsekaiSandboxPlayerMilestonePerk perk; };
		static constexpr PerkCard kPerks[] = {
			{ "PACK MULE'S REVENGE", "pouch", "Carry capacity +6 kg. More tools and loot before a return trip.",
				"CHANGES: PACK LOAD AND EXPEDITION PREPARATION", IsekaiSandboxPlayerMilestonePerk::PackMulesRevenge },
			{ "READ THE FINE PRINT", "scroll", "Greenfall sells herbs for 1 less gold and buys your materials for 1 more.",
				"CHANGES: REAL MARKET OFFERS AND TRADE PLANS", IsekaiSandboxPlayerMilestonePerk::ReadTheFinePrint }
		};
		const float perkY = headerBottom + 84.0f;
		const float perkGap = 14.0f;
		const float perkH = (footerTop - perkY - perkGap - 78.0f) * 0.5f;
		for (int index = 0; index < 2; ++index) {
			const PerkCard& perk = kPerks[index];
			const float y = perkY + static_cast<float>(index) * (perkH + perkGap);
			const bool selected = mSelectedIndex == index;
			const bool chosen = growth.selectedPerk == perk.perk;
			const bool available = growth.unspentMilestoneChoices > 0 &&
				growth.selectedPerk == IsekaiSandboxPlayerMilestonePerk::None;
			const GameUiColor perkAccent = index == 0
				? GameUiColor{ 0.92f, 0.66f, 0.32f, 1.0f }
				: GameUiColor{ 0.34f, 0.76f, 0.96f, 1.0f };
			PushRect(rects, rightX + 20.0f, y, rightW - 40.0f, perkH,
				chosen || (selected && available) ? kOptionSelected : kOption);
			PushRect(rects, rightX + 20.0f, y, 6.0f, perkH, chosen ? xpAccent : perkAccent);
			PushRectOutline(rects, rightX + 20.0f, y, rightW - 40.0f, perkH,
				chosen || (selected && available) ? 3.0f : 1.0f,
				chosen ? xpAccent : selected && available ? perkAccent : kMutedText);
			PushRpgIcon(rects, perk.icon, rightX + 36.0f, y + 18.0f, 70.0f,
				available || chosen ? perkAccent : kMutedText);
			PushText(rects, rightX + 122.0f, y + 20.0f,
				runtimeText(perk.title), uiScale * 0.67f, chosen ? xpAccent : perkAccent);
			float systemY = y + 55.0f;
			for (const std::string& line : WrapTextToWidth(
				runtimeText(perk.system), rightW - 174.0f, uiScale * 0.47f, 2u)) {
				PushText(rects, rightX + 122.0f, systemY, line, uiScale * 0.47f, kMutedText);
				systemY += mLanguage == GameUiLanguage::English ? 20.0f : 17.0f;
			}
			float perkTextY = y + 108.0f;
			for (const std::string& line : WrapTextToWidth(
				runtimeText(perk.effect), rightW - 78.0f, uiScale * 0.56f, 3u)) {
				PushText(rects, rightX + 38.0f, perkTextY, line, uiScale * 0.56f, kText);
				perkTextY += mLanguage == GameUiLanguage::English ? 24.0f : 20.0f;
			}
			PushRect(rects, rightX + 38.0f, y + perkH - 48.0f, rightW - 76.0f, 34.0f,
				chosen ? GameUiColor{ xpAccent.r, xpAccent.g, xpAccent.b, 0.32f } :
					available && selected ? GameUiColor{ perkAccent.r, perkAccent.g, perkAccent.b, 0.34f } : kDisabled);
			PushTextCenteredInBox(rects, rightX + 42.0f, y + perkH - 48.0f, rightW - 84.0f, 34.0f,
				chosen ? runtimeText("CHOSEN") : available ? runtimeText("CHOOSE THIS MILESTONE") : runtimeText("LOCKED"),
				uiScale * 0.52f, chosen ? xpAccent : available ? kText : kMutedText);
		}
		if (mFeedbackTimer > 0.0f && !mFeedbackText.empty()) {
			PushTextCentered(rects, rightX + 18.0f, footerTop - 62.0f, rightW - 36.0f,
				runtimeText(mFeedbackText), uiScale * 0.50f, kWarnText);
		}
		PushRect(rects, margin, footerTop + 8.0f, vw - margin * 2.0f, vh - footerTop - margin, kHeader);
		PushTextCenteredInBox(rects, margin + 12.0f, footerTop + 8.0f,
			vw - margin * 2.0f - 24.0f, vh - footerTop - margin,
			runtimeText("UP/DOWN SELECT   E / CLICK CHOOSE   I PACK   C / ESC CLOSE"),
			uiScale * 0.64f, kMutedText);
		return data;
	}

	if (mPanel == Panel::Inventory) {
		const float margin = (std::max)(20.0f, vw * 0.018f);
		const float headerBottom = (std::max)(112.0f, vh * 0.12f);
		const float footerTop = vh - (std::max)(78.0f, vh * 0.085f);
		const float leftW = vw * 0.38f;
		const float centerX = margin + leftW + 16.0f;
		const float centerW = vw * 0.27f;
		const float rightX = centerX + centerW + 16.0f;
		const float rightW = vw - margin - rightX;
		const float uiScale = vw < 1300.0f ? 1.75f : 2.15f;
		const GameUiColor accent = kPanelEdge;
		const GameUiColor scrim = { 0.055f, 0.033f, 0.022f, 0.82f };
		PushRect(rects, 0.0f, 0.0f, vw, headerBottom, scrim);
		PushRect(rects, 0.0f, headerBottom, centerX, footerTop - headerBottom, scrim);
		PushRect(rects, centerX + centerW, headerBottom, vw - centerX - centerW, footerTop - headerBottom, scrim);
		PushRect(rects, 0.0f, footerTop, vw, vh - footerTop, scrim);
		PushRect(rects, margin, margin, vw - margin * 2.0f, headerBottom - margin - 12.0f, kHeader);
		const float titleH = headerBottom - margin - 12.f;
		PushRpgIcon(rects,"pouch",margin+28.f,margin+(titleH-42.f)*.5f,42.f,kWarnText,kHeader);
		PushTextCenteredInBox(rects, margin + 83.f, margin, 225.f, titleH,
			runtimeText("ROAD GEAR"), uiScale * 1.30f, kText);
		PushText(rects, vw - margin - 330.0f, margin + 18.0f,
			Localize(GameUiTextId::CurrencyGold) + "  " + std::to_string(inventory.gold) +
			"   " + Localize(GameUiTextId::Reputation) + "  " + std::to_string(inventory.reputation),
			uiScale * 0.82f, kWarnText);

		const std::vector<size_t> visibleItems = BuildVisibleInventoryItemIndices(
			inventory, mInventoryFilterIndex, mInventorySortIndex, mInventorySlotFilter);
		PushRect(rects, margin, headerBottom, leftW, footerTop - headerBottom, kPanel);
		PushText(rects, margin + 18.0f, headerBottom + 14.0f,
			(mInventorySlotFilter >= 0 ? runtimeText(kInventorySlotDisplay[mInventorySlotFilter]) :
				runtimeText(inventory.companionJoined ? "SHARED TRAVEL INVENTORY" : "PACK CONTENTS")) +
				"  " + std::to_string(visibleItems.size()), uiScale * 0.70f, kText);
		const float sortX = margin + leftW - 158.0f;
		const float sortY = headerBottom + 9.0f;
		PushRect(rects, sortX, sortY, 142.0f, 32.0f, kOption);
		PushRectOutline(rects, sortX, sortY, 142.0f, 32.0f, 1.0f, kMutedText);
		PushTextCenteredInBox(rects, sortX, sortY, 142.0f, 32.0f,
			runtimeText("SORT") + ": " + runtimeText(kInventorySortLabels[static_cast<size_t>(mInventorySortIndex)]),
			uiScale * 0.55f, kMutedText);
		const float filterGap = 6.0f;
		const float filterX = margin + 18.0f;
		const float filterY = headerBottom + 50.0f;
		const float filterW = (leftW - 36.0f - filterGap * 4.0f) / 5.0f;
		for (int filter = 0; filter < 5; ++filter) {
			const bool active = filter == mInventoryFilterIndex && mInventorySlotFilter < 0;
			const float x = filterX + static_cast<float>(filter) * (filterW + filterGap);
			PushRect(rects, x, filterY, filterW, 34.0f, active ? kOptionSelected : kOption);
			PushRectOutline(rects, x, filterY, filterW, 34.0f, active ? 2.0f : 1.0f,
				active ? accent : kMutedText);
			PushTextCenteredInBox(rects, x + 3.0f, filterY, filterW - 6.0f, 34.0f,
				runtimeText(kInventoryFilterLabels[static_cast<size_t>(filter)]), uiScale * 0.52f,
				active ? kText : kMutedText);
		}
		const float gridX = margin + 18.0f;
		const float gridY = headerBottom + kInventoryGridOffset;
		const float gap = kInventoryCardGap;
		const float cardW = (leftW - 36.0f - gap) / 2.0f;
		const float cardH = kInventoryCardH;
		const int selectedIndex = visibleItems.empty() ? 0 :
			(std::max)(0, (std::min)(mSelectedIndex, static_cast<int>(visibleItems.size()) - 1));
		const int pageCapacity = InventoryPageCapacity(headerBottom,footerTop);
		const int firstItem = selectedIndex/pageCapacity*pageCapacity;
		const int pastItem = (std::min)(static_cast<int>(visibleItems.size()),firstItem+pageCapacity);
		for (int index = firstItem; index < pastItem; ++index) {
			const auto& item = inventory.items[visibleItems[static_cast<size_t>(index)]];
			const GameUiColor itemAccent = RpgSemanticAccent(item.iconKind);
			const int column = (index-firstItem) % 2;
			const int row = (index-firstItem) / 2;
			const float x = gridX + static_cast<float>(column) * (cardW + gap);
			const float y = gridY + static_cast<float>(row) * (cardH + gap);
			const bool selected = index == selectedIndex;
			PushRect(rects, x + 4.0f, y + 5.0f, cardW, cardH, kPanelShadow);
			PushRect(rects, x, y, cardW, cardH, selected ? kOptionSelected : kOption);
			PushRect(rects, x, y, 5.0f, cardH, itemAccent);
			PushRectOutline(rects, x, y, cardW, cardH, selected ? 3.0f : 1.0f,
				item.equipped ? kWarnText : item.carriedByCompanion ?
					GameUiColor{ 0.76f, 0.52f, 0.96f, 1.0f } : selected ? itemAccent : kMutedText);
			if (!PushItemThumbnail(rects, item.itemId, x + 9.0f, y + 9.0f, 62.0f,
				item.equipped ? kWarnText : itemAccent)) {
				PushRpgIcon(rects, item.iconKind, x + 9.0f, y + 9.0f, 62.0f,
					item.equipped ? kWarnText : itemAccent);
			}
			const float itemNameScale = uiScale * 0.64f;
			float itemNameY = y + 8.0f;
			for (const std::string& nameLine : WrapTextToWidth(
				displayRuntimeText(item.name), cardW - 88.0f, itemNameScale, 2u)) {
				PushText(rects, x + 80.0f, itemNameY, nameLine, itemNameScale, kText);
				itemNameY += 21.0f;
			}
			PushText(rects, x + 80.f, y + 57.f,
				displayRuntimeText(item.stowed ? "STOWED" : item.equipped ? "EQUIPPED" :
					item.carriedByCompanion ? "NIA'S PACK" : item.category), uiScale*.56f,
				item.equipped ? kWarnText : kMutedText);
			if (item.count > 1) PushTextCenteredInBox(rects, x + cardW - 36.0f, y + 53.0f,
				30.0f, 28.0f, "x" + std::to_string(item.count), uiScale * 0.68f, kText);
		}
		if (static_cast<int>(visibleItems.size()) > pageCapacity) {
			const float x=margin+leftW-kInventoryPagerWidth-18.f, y=footerTop-109.f;
			const int pages=(static_cast<int>(visibleItems.size())-1)/pageCapacity+1;
			PushRect(rects,x,y,kInventoryPagerWidth,28.f,kOption);
			PushTextCenteredInBox(rects,x,y,kInventoryPagerWidth,28.f,
				"<  "+std::to_string(firstItem/pageCapacity+1)+" / "+std::to_string(pages)+"  >",uiScale*.56f,kText);
		}
		if (visibleItems.empty()) {
			PushRpgIcon(rects, "pouch", margin + leftW * 0.5f - 36.0f, gridY + 60.0f, 72.0f, kMutedText);
			PushTextCentered(rects, margin + 24.0f, gridY + 146.0f, leftW - 48.0f,
				runtimeText("NO ITEMS MATCH THIS FILTER"), uiScale * 0.68f, kMutedText);
		}
		if (inventory.companionJoined) PushBar(rects, margin + 18.0f, footerTop - 76.0f,
			leftW - 36.0f, 26.0f,
			inventory.companionWeightKg, inventory.companionCarryCapacityKg,
			GameUiColor{ 0.76f, 0.52f, 0.96f, 1.0f },
			runtimeText("NIA LOAD") + " " + FormatGameUiDecimal(inventory.companionWeightKg) + "/" +
				FormatGameUiDecimal(inventory.companionCarryCapacityKg) + " kg",
			uiScale * 0.52f);
		PushBar(rects, margin + 18.0f, footerTop - 42.0f, leftW - 36.0f, 28.0f,
			inventory.totalWeightKg, inventory.carryCapacityKg,
			inventory.overCapacity ? kRangeBad : accent,
			runtimeText("LOAD") + " " + FormatGameUiDecimal(inventory.totalWeightKg) + "/" +
				FormatGameUiDecimal(inventory.carryCapacityKg) + " kg",
			uiScale * 0.56f);

		PushRectOutline(rects, centerX, headerBottom, centerW, footerTop - headerBottom, 3.0f, accent);
		PushRect(rects, centerX + 8.0f, headerBottom + 8.0f, centerW - 16.0f, 38.0f, kHeader);
		PushTextCenteredInBox(rects, centerX + 8.0f, headerBottom + 8.0f, centerW - 16.0f, 38.0f,
			runtimeText("CURRENT ADVENTURER"), uiScale * 0.78f, kText);
		for (int index = 0; index < 4; ++index) {
			const auto box = InventorySlotBox(index,centerX,centerW,headerBottom);
			const float slotX = box.x+(box.w-48.f)*.5f;
			const float slotY = box.y+5.f;
			const IsekaiSandboxInventoryFeedback::Item* equippedItem = nullptr;
			for (const auto& candidate : inventory.items) {
				const bool slotMatches = static_cast<int>(isekai::equipment::ParseSlot(candidate.equipSlot)) == index;
				if (candidate.equipped && slotMatches) { equippedItem = &candidate; break; }
			}
			const bool active = mInventorySlotFilter == index;
			const auto surface = active ? kOptionSelected : kPrompt;
			PushRect(rects,box.x,box.y,box.w,box.h,surface);
			PushRectOutline(rects,box.x,box.y,box.w,box.h,active?2.f:1.f,active?kWarnText:kPanelEdge);
			if (!equippedItem || !PushItemThumbnail(rects,equippedItem->itemId,slotX,slotY,48.f,kWarnText,surface))
				PushRpgIcon(rects,equippedItem ? equippedItem->iconKind : kInventorySlotIcons[index],slotX,slotY,48.f,
					equippedItem && !equippedItem->stowed ? kWarnText : kMutedText,surface);
			PushTextCenteredInBox(rects,box.x,box.y+53.f,box.w,16.f,
				runtimeText(kInventorySlotDisplay[index]),uiScale*.55f,kText);
			PushTextCenteredInBox(rects,box.x,box.y+68.f,box.w,15.f,
				runtimeText(!equippedItem ? "VACANT SLOT" : equippedItem->stowed ? "STOWED" : "GEAR WORN"),uiScale*.49f,kMutedText);
		}
		PushRect(rects,centerX+8.f,footerTop-42.f,centerW-16.f,34.f,kPrompt);
		PushTextCenteredInBox(rects,centerX+8.f,footerTop-42.f,centerW-16.f,34.f,
			runtimeText("LAYERED PROTECTION")+"  "+std::to_string(inventory.layeredProtectionPercent)+"%",uiScale*.66f,kWarnText);

		PushRect(rects, rightX, headerBottom, rightW, footerTop - headerBottom, kPanel);
		PushRect(rects, rightX, headerBottom, 6.0f, footerTop - headerBottom, accent);
		if (!visibleItems.empty()) {
			const auto& item = inventory.items[visibleItems[static_cast<size_t>(selectedIndex)]];
			const GameUiColor itemAccent = RpgSemanticAccent(item.iconKind);
			if (!PushItemThumbnail(rects, item.itemId, rightX + 24.0f, headerBottom + 18.0f, 104.0f,
				item.equipped ? kWarnText : itemAccent)) {
				PushRpgIcon(rects, item.iconKind, rightX + 24.0f, headerBottom + 18.0f, 104.0f,
					item.equipped ? kWarnText : itemAccent);
			}
			float selectedNameY = headerBottom + 20.0f;
			for (const std::string& nameLine : WrapTextToWidth(
				displayRuntimeText(item.name), rightW - 170.0f, uiScale * 0.84f, 2u)) {
				PushText(rects, rightX + 146.0f, selectedNameY, nameLine, uiScale * 0.84f, kText);
				selectedNameY += 28.0f;
			}
			PushText(rects, rightX + 148.0f, (std::max)(headerBottom + 76.0f, selectedNameY + 3.0f),
				displayRuntimeText(item.category) +
					(item.equipSlot.empty() ? "" : " · " + displayRuntimeText(item.equipSlot == "Body" ? "OUTER ARMOUR" : item.equipSlot)) +
					" · " + runtimeText(item.ownerLabel),
				uiScale * 0.70f, itemAccent);
			float detailY = headerBottom + 142.0f;
			for (const std::string& line : WrapTextToWidth(displayRuntimeText(item.description),
				rightW - 52.0f, uiScale * 0.78f, 4)) {
				PushText(rects, rightX + 26.0f, detailY, line, uiScale * 0.78f, kText);
				detailY += 25.0f;
			}
			detailY += 12.0f;
			PushText(rects, rightX + 26.0f, detailY,
				runtimeText("SOURCE") + ": " + displayRuntimeText(item.source), uiScale * 0.66f, kMutedText);
			detailY += 31.0f;
			PushText(rects, rightX + 26.0f, detailY,
				runtimeText("WEIGHT") + " " + FormatGameUiDecimal(item.weightKg) + " kg   " +
				Localize(GameUiTextId::CurrencyGold) + " " + std::to_string(item.value),
				uiScale * 0.66f, kMutedText);
			detailY += 31.0f;
			PushText(rects, rightX + 26.0f, detailY,
				runtimeText("QUALITY") + "  " + runtimeText(item.quality) +
				(item.conditionPercent >= 0 ? "   "+runtimeText("CONDITION")+"  "+std::to_string(item.conditionPercent)+"%" : ""),
				uiScale * 0.66f, itemAccent);
			detailY += 38.0f;
			const IsekaiSandboxInventoryFeedback::Item* comparison = nullptr;
			if (item.canEquip && !item.equipSlot.empty()) {
				for (const auto& candidate : inventory.items) {
					if (candidate.equipped && candidate.equipSlot == item.equipSlot) { comparison = &candidate; break; }
				}
			}
			const auto statLabel = [&](const char* label, int value, int oldValue, GameUiColor color) {
				if (value <= 0 && oldValue <= 0) return;
				const int delta = value - oldValue;
				const std::string deltaText = comparison && !item.equipped
					? "  " + std::string(delta > 0 ? "+" : "") + std::to_string(delta)
					: "";
				PushBar(rects, rightX + 26.0f, detailY, rightW - 52.0f, 27.0f,
					static_cast<float>(value), 10.0f, color,
					runtimeText(label) + " " + std::to_string(value) + deltaText, uiScale * 0.55f);
				detailY += 32.0f;
			};
			statLabel("POWER", item.power, comparison ? comparison->power : 0, kRangeBad);
			const int oldProtection = comparison ? comparison->layeredProtectionPercent : 0;
			if (item.layeredProtectionPercent || oldProtection) {
				const int delta = item.layeredProtectionPercent-oldProtection;
				PushText(rects,rightX+26.f,detailY,runtimeText("LAYERED PROTECTION")+"  "+
					std::to_string(item.layeredProtectionPercent)+"%"+(comparison && !item.equipped ?
						"  ("+std::string(delta >= 0 ? "+" : "")+std::to_string(delta)+"%)" : ""),uiScale*.66f,kWarnText);
				detailY += 32.f;
			}
			statLabel("PROTECTION", item.protection, comparison ? comparison->protection : 0,
				GameUiColor{ 0.38f, 0.62f, 0.94f, 1.0f });
			statLabel("UTILITY", item.utility, comparison ? comparison->utility : 0, accent);
			const float transferY = footerTop - 160.0f;
			if (inventory.companionJoined) {
			PushRect(rects, rightX + 24.0f, transferY, rightW - 48.0f, 54.0f,
				item.canTransfer ? GameUiColor{ 0.18f, 0.28f, 0.40f, 0.98f } : kOption);
			PushRectOutline(rects, rightX + 24.0f, transferY, rightW - 48.0f, 54.0f, 2.0f,
				item.canTransfer ? GameUiColor{ 0.54f, 0.78f, 0.98f, 1.0f } : kMutedText);
			PushRpgIcon(rects, "pouch", rightX + 34.0f, transferY + 6.0f, 42.0f,
				item.canTransfer ? GameUiColor{ 0.54f, 0.78f, 0.98f, 1.0f } : kMutedText);
			const float transferTextScale = uiScale * 0.60f;
			const std::vector<std::string> transferLines = WrapTextToWidth(
				displayRuntimeText(item.canTransfer ? item.transferLabel : item.transferDisabledFeedback),
				rightW - 128.0f, transferTextScale, 2u);
			const float transferLineHeight = 19.0f;
			float transferTextY = transferY + (54.0f - transferLineHeight * transferLines.size()) * 0.5f;
			for (const std::string& line : transferLines) {
				PushTextCentered(rects, rightX + 82.0f, transferTextY, rightW - 118.0f,
					line, transferTextScale, item.canTransfer ? kText : kMutedText);
				transferTextY += transferLineHeight;
			}
			}
			const float actionY = footerTop - 94.0f;
			const bool enabled = !item.carriedByCompanion && (item.canEquip || item.canUse);
			PushRect(rects, rightX + 24.0f, actionY, rightW - 48.0f, 56.0f,
				enabled ? kOptionSelected : kOption);
			PushRpgIcon(rects, item.iconKind, rightX + 34.0f, actionY + 7.0f, 42.0f,
				enabled ? itemAccent : kMutedText);
			PushTextCenteredInBox(rects, rightX + 82.0f, actionY,
				rightW - 118.0f, 56.0f,
				item.carriedByCompanion ? runtimeText("Take it back before equipping it.") :
				item.equipped ? runtimeText("UNEQUIP THIS ITEM") :
					item.canEquip ? runtimeText("EQUIP THIS ITEM") :
					item.canUse ? runtimeText(item.useLabel) : displayRuntimeText(item.disabledFeedback),
				uiScale * 0.74f, enabled ? kText : kMutedText);
		}
		if (mFeedbackTimer > 0.0f && !mFeedbackText.empty()) {
			const auto lines = WrapTextToWidth(displayRuntimeText(mFeedbackText), rightW-44.f, uiScale*.66f, 2);
			float y=footerTop-(inventory.companionJoined ? 206.f : 148.f);
			for (const auto& line : lines) {
				PushTextCentered(rects,rightX+20.f,y,rightW-40.f,line,uiScale*.66f,kWarnText);
				y+=19.f;
			}
		}
		PushRect(rects, margin, footerTop + 8.0f, vw - margin * 2.0f, vh - footerTop - margin, kHeader);
		PushTextCenteredInBox(rects, margin + 12.0f, footerTop + 8.0f,
			vw - margin * 2.0f - 24.0f, vh - footerTop - margin,
			runtimeText("ARROWS SELECT   F SLOT   Q FILTER   R SORT   E EQUIP / USE   I / ESC CLOSE"),
			uiScale * 0.72f, kMutedText);
		return data;
	}

	if (mPanel == Panel::NoticeBoard) {
		PushRect(rects, 0.0f, 0.0f, vw, vh, kTransparentBlack);
		const float panelW = (std::min)(vw * 0.84f, 1120.0f);
		const float panelH = (std::min)(vh * 0.94f, 760.0f);
		const float panelX = (vw - panelW) * 0.5f;
		const float panelY = (vh - panelH) * 0.5f;
		const float uiScale = vw < 1300.0f ? 1.70f : 2.05f;
		const bool compactDetailLayout = panelH < 680.0f;
		const GameUiFocusContext& boardFocus = mPanelFocus.actor.IsValid() ? mPanelFocus : focus;
		const GameUiColor accent = boardFocus.label.find("Ironford") != std::string::npos
			? GameUiColor{ 0.94f, 0.52f, 0.32f, 1.0f }
			: boardFocus.label.find("Sunmarket") != std::string::npos
			? GameUiColor{ 0.94f, 0.76f, 0.34f, 1.0f }
			: GameUiColor{ 0.42f, 0.82f, 0.62f, 1.0f };
		PushRect(rects, panelX + 8.0f, panelY + 10.0f, panelW, panelH, kPanelShadow);
		PushRect(rects, panelX, panelY, panelW, panelH, kPanel);
		PushRectOutline(rects, panelX, panelY, panelW, panelH, 4.0f, accent);
		PushRect(rects, panelX + 18.0f, panelY + 18.0f, panelW - 36.0f, 96.0f, kHeader);
		PushRect(rects, panelX + 18.0f, panelY + 18.0f, 7.0f, 96.0f, accent);
		const std::string boardTitle = boardFocus.label.find("Sunglass") != std::string::npos ||
			boardFocus.label.find("Compact") != std::string::npos
			? Localize(GameUiTextId::BoardSunglassCompact)
			: boardFocus.label.find("Ironford") != std::string::npos
			? Localize(GameUiTextId::BoardIronfordGuild)
			: boardFocus.label.find("Sunmarket") != std::string::npos
			? Localize(GameUiTextId::BoardSunmarketContract)
			: Localize(GameUiTextId::BoardGreenfallNotice);
		PushText(rects, panelX + 42.0f, panelY + 30.0f, boardTitle, uiScale * 1.08f, kText);
		float boardSummaryY = panelY + 64.0f;
		for (const std::string& line : WrapTextToWidth(
			boardSummaryText(board), panelW * 0.62f, uiScale * 0.60f, 2)) {
			PushText(rects, panelX + 44.0f, boardSummaryY, line, uiScale * 0.60f, kMutedText);
			boardSummaryY += 21.0f;
		}
		PushText(rects, panelX + panelW - 330.0f, panelY + 43.0f,
			runtimeText("LOCAL PRESSURE") + "  " +
			std::to_string(static_cast<int>(std::round(town.runtimeMonsterHuntPressure * 100.0f))) + "%",
			uiScale * 0.70f, kWarnText);

		const std::vector<NoticeBoardOption> options = BuildNoticeBoardOptions(board, boardFocus);
		const int selected = ClampSelection(options.size());
		const float listX = panelX + 28.0f;
		const float listY = panelY + 138.0f;
		const float listW = panelW * 0.49f;
		const float rowH = 88.0f;
		const int visibleOptionCount = (std::max)(3,
			static_cast<int>((panelH - 206.0f) / (rowH + 8.0f)));
		const int firstOption = (std::max)(0, (std::min)(selected - visibleOptionCount / 2,
			(std::max)(0, static_cast<int>(options.size()) - visibleOptionCount)));
		const int lastOption = (std::min)(static_cast<int>(options.size()), firstOption + visibleOptionCount);
		for (int optionIndex = firstOption; optionIndex < lastOption; ++optionIndex) {
			const bool isSelected = optionIndex == selected;
			const NoticeBoardOption& option = options[static_cast<size_t>(optionIndex)];
			const float y = listY + static_cast<float>(optionIndex - firstOption) * (rowH + 8.0f);
			const GameUiColor optionColor = option.enabled
				? (isSelected ? kOptionSelected : kOption)
				: kDisabled;
			const std::string semanticId = UpperAscii(option.questId + " " + option.text);
			const std::string iconKind = option.action == GameUiActionKind::FactionAgencyEscortTrade ? "shield" :
				option.action == GameUiActionKind::FactionAgencyEnforceSeizure ? "sword" :
				option.action == GameUiActionKind::FactionAgencyBrokerReroute ? "map" :
				semanticId.find("FIRST_STEPS") != std::string::npos ||
				semanticId.find("FIRST INVOICE") != std::string::npos ? "scroll" :
				semanticId.find("HERB") != std::string::npos ||
				semanticId.find("RESOURCE") != std::string::npos ? "herb" :
				semanticId.find("HUNT") != std::string::npos || semanticId.find("BANDIT") != std::string::npos ||
				semanticId.find("CRIMSON") != std::string::npos || semanticId.find("CULL") != std::string::npos ? "sword" :
				semanticId.find("APPLICANT") != std::string::npos || semanticId.find("RECRUIT") != std::string::npos ||
				semanticId.find("MEMBER") != std::string::npos ? "helmet" :
				semanticId.find("FREIGHT") != std::string::npos || semanticId.find("TRADE") != std::string::npos ||
				semanticId.find("CARAVAN") != std::string::npos ? "pouch" :
				semanticId.find("RUIN") != std::string::npos || semanticId.find("RELIC") != std::string::npos ||
				semanticId.find("LEY") != std::string::npos ? "relic" : "map";
			const GameUiColor semanticAccent = RpgSemanticAccent(iconKind);
			PushRect(rects, listX + 4.0f, y + 5.0f, listW, rowH, kPanelShadow);
			PushRect(rects, listX, y, listW, rowH, optionColor);
			PushRect(rects, listX, y, 6.0f, rowH, semanticAccent);
			PushRectOutline(rects, listX, y, listW, rowH, isSelected ? 3.0f : 1.0f,
				isSelected ? semanticAccent : kMutedText);
			PushRpgIcon(rects, iconKind, listX + 12.0f, y + 14.0f, 58.0f, semanticAccent);
			float optionTextY = y + 10.0f;
			for (const std::string& line : WrapTextToWidth(
				displayRuntimeText(option.text), listW - 174.0f, uiScale * 0.64f, 3)) {
				PushText(rects, listX + 82.0f, optionTextY, line, uiScale * 0.64f,
					option.enabled ? kText : kMutedText);
				optionTextY += 21.0f;
			}
			PushRect(rects, listX + listW - 84.0f, y + 14.0f, 70.0f, 58.0f,
				GameUiColor{ semanticAccent.r * 0.16f, semanticAccent.g * 0.16f,
					semanticAccent.b * 0.16f, 0.96f });
			PushTextCenteredInBox(rects, listX + listW - 82.0f, y + 16.0f, 66.0f, 54.0f,
				option.action == GameUiActionKind::None ? runtimeText("INFO") :
					option.enabled ? runtimeText("READY") : runtimeText("LOCKED"),
				uiScale * 0.56f, semanticAccent);
		}

		const NoticeBoardOption* selectedOption = options.empty() ? nullptr : &options[static_cast<size_t>(selected)];
		const float detailX = listX + listW + 22.0f;
		const float detailW = panelX + panelW - 28.0f - detailX;
		PushRect(rects, detailX, listY, detailW, panelH - 196.0f, kPrompt);
		if (selectedOption) {
			const std::string semanticId = UpperAscii(selectedOption->questId + " " + selectedOption->text);
			const std::string iconKind = selectedOption->action == GameUiActionKind::FactionAgencyEscortTrade ? "shield" :
				selectedOption->action == GameUiActionKind::FactionAgencyEnforceSeizure ? "sword" :
				selectedOption->action == GameUiActionKind::FactionAgencyBrokerReroute ? "map" :
				semanticId.find("FIRST_STEPS") != std::string::npos ||
				semanticId.find("FIRST INVOICE") != std::string::npos ? "scroll" :
				semanticId.find("HERB") != std::string::npos ||
				semanticId.find("RESOURCE") != std::string::npos ? "herb" :
				semanticId.find("HUNT") != std::string::npos || semanticId.find("BANDIT") != std::string::npos ||
				semanticId.find("CRIMSON") != std::string::npos || semanticId.find("CULL") != std::string::npos ? "sword" :
				semanticId.find("APPLICANT") != std::string::npos || semanticId.find("RECRUIT") != std::string::npos ? "helmet" :
				semanticId.find("FREIGHT") != std::string::npos || semanticId.find("TRADE") != std::string::npos ||
				semanticId.find("CARAVAN") != std::string::npos ? "pouch" :
				semanticId.find("RUIN") != std::string::npos || semanticId.find("RELIC") != std::string::npos ||
				semanticId.find("LEY") != std::string::npos ? "relic" : "map";
			const GameUiColor semanticAccent = RpgSemanticAccent(iconKind);
			PushRect(rects, detailX, listY, 7.0f, panelH - 196.0f, semanticAccent);
			const float detailIconSize = compactDetailLayout ? 68.0f : 86.0f;
			const float detailTitleX = detailX + (compactDetailLayout ? 108.0f : 128.0f);
			PushRpgIcon(rects, iconKind, detailX + 24.0f,
				listY + (compactDetailLayout ? 16.0f : 22.0f), detailIconSize, semanticAccent);
			float titleY = listY + (compactDetailLayout ? 16.0f : 22.0f);
			for (const std::string& line : WrapTextToWidth(
				displayRuntimeText(selectedOption->text),
				detailW - (compactDetailLayout ? 126.0f : 146.0f), uiScale * 0.76f,
				compactDetailLayout ? 2u : 3u)) {
				PushText(rects, detailTitleX, titleY, line, uiScale * 0.76f, kText);
				titleY += compactDetailLayout ? 22.0f : 25.0f;
			}
			PushText(rects, compactDetailLayout ? detailX + 26.0f : detailX + 130.0f,
				listY + (compactDetailLayout ? 88.0f : 96.0f),
				selectedOption->action == GameUiActionKind::None ? runtimeText("NOTICE") : runtimeText("CONTRACT"),
				uiScale * 0.62f, semanticAccent);
			const IsekaiSandboxQuestEntryFeedback* questEntry = selectedOption->questId.empty()
				? nullptr : FindQuestEntry(board, selectedOption->questId.c_str());
			const float actionY = panelY + panelH - 112.0f;
			const std::string objective = !selectedOption->disabledFeedback.empty()
				? selectedOption->disabledFeedback
				: questEntry && !questEntry->objectiveText.empty() ? questEntry->objectiveText
				: runtimeText("Review the issuer, route, risk, reward, and current world conditions before committing.");
			const std::string nextStep = questEntry ? questEntry->nextAction : std::string{};
			std::string reward;
			if (questEntry && questEntry->questId == "greenfall_first_steps" && !questEntry->rewardLine.empty()) {
				reward = displayRuntimeText(questEntry->rewardLine);
			}
			else if (questEntry && (questEntry->rewardGold != 0 || questEntry->reputationDelta != 0)) {
				reward = Localize(GameUiTextId::CurrencyGold) + " +" + std::to_string(questEntry->rewardGold) +
					" · " + Localize(GameUiTextId::Reputation) + " +" +
					std::to_string(questEntry->reputationDelta);
			}
			else if (questEntry) {
				reward = questEntry->rewardLine;
			}
			const float objectiveLabelY = listY + (compactDetailLayout ? 112.0f : 132.0f);
			const float objectiveTextY = listY + (compactDetailLayout ? 136.0f : 158.0f);
			PushText(rects, detailX + 26.0f, objectiveLabelY,
				runtimeText("OBJECTIVE"), uiScale * 0.58f, semanticAccent);
			float objectiveY = objectiveTextY;
			for (const std::string& line : WrapTextToWidth(
				displayRuntimeText(objective), detailW - 52.0f, uiScale * 0.60f,
				compactDetailLayout ? 2u : 5u)) {
				PushText(rects, detailX + 26.0f, objectiveY, line, uiScale * 0.60f,
					selectedOption->enabled ? kText : kMutedText);
				objectiveY += compactDetailLayout ? 19.0f : 21.0f;
			}
			if (compactDetailLayout) {
				const float columnGap = 18.0f;
				const float columnW = (detailW - 52.0f - columnGap) * 0.5f;
				const float leftColumnX = detailX + 26.0f;
				const float rightColumnX = leftColumnX + columnW + columnGap;
				const float columnLabelY = listY + 190.0f;
				const float columnTextY = listY + 214.0f;
				if (!nextStep.empty()) {
					PushText(rects, leftColumnX, columnLabelY,
						runtimeText("NEXT STEP"), uiScale * 0.58f, kActionBar);
					float nextStepY = columnTextY;
					for (const std::string& line : WrapTextToWidth(
						displayRuntimeText(nextStep), columnW, uiScale * 0.58f, 2u)) {
						PushText(rects, leftColumnX, nextStepY, line, uiScale * 0.58f, kText);
						nextStepY += 19.0f;
					}
				}
				if (!reward.empty()) {
					const bool consequenceOnly = questEntry && questEntry->rewardGold == 0 &&
						questEntry->reputationDelta == 0;
					PushText(rects, rightColumnX, columnLabelY,
						runtimeText(consequenceOnly ? "CONSEQUENCE" : "REWARD"),
						uiScale * 0.58f, consequenceOnly ? semanticAccent : kWarnText);
					float rewardY = columnTextY;
					for (const std::string& line : WrapTextToWidth(
						displayRuntimeText(reward), columnW, uiScale * 0.58f, 2u)) {
						PushText(rects, rightColumnX, rewardY, line, uiScale * 0.58f, kText);
						rewardY += 19.0f;
					}
				}
			}
			else if (!nextStep.empty()) {
				PushText(rects, detailX + 26.0f, listY + 278.0f,
					runtimeText("NEXT STEP"), uiScale * 0.58f, kActionBar);
				float nextStepY = listY + 304.0f;
				for (const std::string& line : WrapTextToWidth(
					displayRuntimeText(nextStep), detailW - 52.0f, uiScale * 0.58f, 2)) {
					PushText(rects, detailX + 26.0f, nextStepY, line, uiScale * 0.58f, kText);
					nextStepY += 20.0f;
				}
			}
			if (!compactDetailLayout && !reward.empty()) {
				const bool consequenceOnly = questEntry && questEntry->rewardGold == 0 &&
					questEntry->reputationDelta == 0;
				PushText(rects, detailX + 26.0f, listY + 352.0f,
					runtimeText(consequenceOnly ? "CONSEQUENCE" : "REWARD"),
					uiScale * 0.58f, consequenceOnly ? semanticAccent : kWarnText);
				float rewardY = listY + 378.0f;
				for (const std::string& line : WrapTextToWidth(
					displayRuntimeText(reward), detailW - 52.0f, uiScale * 0.58f, 2)) {
					PushText(rects, detailX + 26.0f, rewardY, line, uiScale * 0.58f, kText);
					rewardY += 20.0f;
				}
			}
			int progressCurrent = questEntry ? questEntry->primaryProgressCurrent : -1;
			int progressRequired = questEntry ? questEntry->primaryProgressRequired : -1;
			if (questEntry && progressRequired <= 0 && questEntry->requiredHerbs > 0) {
				progressCurrent = questEntry->playerHerbs;
				progressRequired = questEntry->requiredHerbs;
			}
			if (progressCurrent >= 0 && progressRequired > 0) {
				PushBar(rects, detailX + 26.0f, actionY - 76.0f, detailW - 52.0f, 28.0f,
					static_cast<float>(progressCurrent), static_cast<float>(progressRequired),
					semanticAccent, runtimeText("PROGRESS") + " " + std::to_string(progressCurrent) + "/" +
					std::to_string(progressRequired), uiScale * 0.56f);
			}
			PushText(rects, detailX + 26.0f, actionY - 34.0f,
				runtimeText("SOURCE") + ": " + boardTitle, uiScale * 0.60f, kMutedText);
			const bool actionable = selectedOption->enabled && selectedOption->action != GameUiActionKind::None;
			PushRect(rects, detailX + 24.0f, actionY, detailW - 48.0f, 62.0f,
				actionable ? kOptionSelected : kOption);
			PushRpgIcon(rects, iconKind, detailX + 34.0f, actionY + 8.0f, 46.0f,
				actionable ? semanticAccent : kMutedText);
			PushTextCenteredInBox(rects, detailX + 90.0f, actionY,
				detailW - 126.0f, 62.0f,
				actionable ? runtimeText("CONFIRM THIS BOARD ACTION") :
					selectedOption->enabled ? runtimeText("READ THIS NOTICE") : runtimeText("REQUIREMENTS NOT MET"),
				uiScale * 0.68f, actionable ? kText : kMutedText);
		}

		if (mFeedbackTimer > 0.0f && !mFeedbackText.empty()) {
			PushTextCentered(rects, panelX, panelY + panelH - 42.0f, panelW, displayRuntimeText(mFeedbackText), uiScale * 0.66f, kWarnText);
		}
		PushTextCentered(rects, panelX + 24.0f, panelY + panelH - 28.0f, panelW - 48.0f,
			runtimeText("W/S SELECT   E / CLICK CONFIRM   ESC CLOSE"), uiScale * 0.64f, kMutedText);
		return data;
	}

	if (mPanel == Panel::Merchant) {
		const GameUiFocusContext& merchantFocus = mPanelFocus.actor.IsValid() ? mPanelFocus : focus;
		if (!merchantFocus.regionalService && !merchantFocus.caravanOffice && !merchantFocus.waystation) {
			const IsekaiSandboxMarketFeedback market = BuildFocusedTownMarket(merchantFocus);
			if (!market.visible) return data;
			const bool salvageOnly = merchantFocus.merchantSalvageOnly;
			const int selected = market.offers.empty() ? 0 :
				(std::clamp)(mSelectedIndex, 0, static_cast<int>(market.offers.size()) - 1);
			const MarketPanelLayout layout = BuildMarketPanelLayout(vw, vh);
			const int page = selected / layout.offersPerPage;
			const int pageCount = (std::max)(1,
				(static_cast<int>(market.offers.size()) + layout.offersPerPage - 1) / layout.offersPerPage);
			const float uiScale = vw < 1300.0f ? 1.72f : 2.12f;
			const float margin = layout.margin;
			const float headerBottom = layout.headerBottom;
			const float footerTop = layout.footerTop;
			const float leftW = layout.leftW;
			const float centerX = layout.centerX;
			const float centerW = layout.centerW;
			const float rightX = layout.rightX;
			const float rightW = layout.rightW;
			const GameUiColor accent = { 0.94f, 0.72f, 0.32f, 1.0f };
			const GameUiColor scrim = { 0.015f, 0.020f, 0.024f, 0.76f };
			const auto fullMarketText = [&](const std::string& text, float x, float y,
				float width, float textScale, GameUiColor color) {
				// These are bounded market labels, not ellipsized prose: retain the
				// complete stock, demand and refusal so the trade decision is readable.
				for (const std::string& line : WrapTextToWidth(text, width, textScale, 64u)) {
					PushText(rects, x, y, line, textScale, color);
					y += TextHeight(line, textScale) + 3.0f;
				}
				return y;
			};
			PushRect(rects, 0.0f, 0.0f, vw, headerBottom, scrim);
			PushRect(rects, 0.0f, headerBottom, centerX, footerTop - headerBottom, scrim);
			PushRect(rects, centerX + centerW, headerBottom, vw - centerX - centerW, footerTop - headerBottom, scrim);
			PushRect(rects, 0.0f, footerTop, vw, vh - footerTop, scrim);
			PushRect(rects, margin, margin, vw - margin * 2.0f, 66.0f, kHeader);
			PushRect(rects, margin, margin, 7.0f, 66.0f, accent);
			PushText(rects, margin + 26.0f, margin + 15.0f,
				salvageOnly ? std::string(SmithySalvageTitle(mLanguage)) :
				FormatGameUiRuntimeTemplate("Town market · {town}", mLanguage, {
					{ "{town}", displayRuntimeText(market.settlementName) } }), uiScale * 1.10f, kText);
			const float cashX = vw - margin - 410.0f;
			fullMarketText(FormatGameUiRuntimeTemplate("Your gold {gold}", mLanguage, {
				{ "{gold}", std::to_string(market.playerGold) } }),
				cashX, margin + 10.0f, 394.0f, uiScale * 0.76f, kWarnText);
			fullMarketText(FormatGameUiRuntimeTemplate(market.hasLocalStanding
				? "Merchant gold {gold} · Standing {standing}" : "Merchant gold {gold}", mLanguage, {
				{ "{gold}", std::to_string(market.merchantGold) },
				{ "{standing}", std::to_string(market.tradeStanding) } }),
				cashX, margin + 38.0f, 394.0f, uiScale * 0.64f, kText);

			const float detailH = (std::min)(360.0f, (footerTop - headerBottom) * 0.50f);
			PushRect(rects, margin, headerBottom, leftW, detailH, kPanel);
			PushText(rects, margin + 20.0f, headerBottom + 16.0f,
				runtimeText("SELECTED GOODS"), uiScale * 0.76f, accent);
			if (!market.offers.empty()) {
				const auto& offer = market.offers[static_cast<size_t>(selected)];
				const GameUiColor itemAccent = RpgSemanticAccent(offer.iconKind);
				if (!PushItemThumbnail(rects, offer.itemId, margin + 20.0f, headerBottom + 50.0f, 96.0f, itemAccent)) {
					PushRpgIcon(rects, offer.iconKind, margin + 20.0f, headerBottom + 50.0f, 96.0f, itemAccent);
				}
				fullMarketText(displayRuntimeText(offer.itemName), margin + 132.0f,
					headerBottom + 52.0f, leftW - 154.0f, uiScale * 0.74f, kText);
				fullMarketText(FormatGameUiRuntimeTemplate("{direction} 1 · {price} gold", mLanguage, {
					{ "{direction}", runtimeText(offer.playerBuys ? "BUY" : "SELL") },
					{ "{price}", std::to_string(offer.unitPrice) } }),
					margin + 132.0f, headerBottom + 104.0f, leftW - 154.0f, uiScale * 0.64f, itemAccent);
				float detailTextY = fullMarketText(FormatGameUiRuntimeTemplate("Owned {owned} · Counter {stock}", mLanguage, {
					{ "{owned}", std::to_string(offer.playerCount) },
					{ "{stock}", std::to_string(offer.merchantStock) } }),
					margin + 20.0f, headerBottom + 156.0f, leftW - 40.0f, uiScale * 0.66f, kText);
				detailTextY = fullMarketText(FormatGameUiRuntimeTemplate("Main source: {town}", mLanguage, {
					{ "{town}", displayRuntimeText(offer.originSettlementName) } }), margin + 20.0f,
					detailTextY + 3.0f, leftW - 40.0f, uiScale * 0.58f, kMutedText);
				detailTextY = fullMarketText(displayRuntimeText(offer.sourceLine), margin + 20.0f,
					detailTextY + 3.0f, leftW - 40.0f, uiScale * 0.62f, accent);
				// At a short viewport the source/demand is the concise explanation;
				// reserve the remaining space for the complete refusal, not duplicate prose.
				if (offer.iconKind == "potion" || detailH >= 330.0f) {
					detailTextY = fullMarketText(displayRuntimeText(offer.description), margin + 20.0f,
						detailTextY + 3.0f, leftW - 40.0f, uiScale * 0.55f, kMutedText);
				}
				if (!offer.canTrade) {
					fullMarketText(displayRuntimeText(offer.disabledFeedback), margin + 20.0f,
						detailTextY + 3.0f, leftW - 40.0f, uiScale * 0.62f, kWarnText);
				}
			}
			const float actorsY = headerBottom + detailH + 12.0f;
			const float actorH = (footerTop - actorsY - 16.0f) / 3.0f;
			for (size_t index = 0; index < market.economyActors.size() && index < 3u; ++index) {
				const auto& actor = market.economyActors[index];
				const float y = actorsY + static_cast<float>(index) * (actorH + 8.0f);
				PushRect(rects, margin, y, leftW, actorH, kPanel);
				PushRect(rects, margin, y, 4.0f, actorH, accent);
				fullMarketText(displayRuntimeText(actor.name), margin + 20.0f,
					y + 8.0f, leftW - 40.0f, uiScale * 0.70f, kText);
				fullMarketText(displayRuntimeText(actor.activity), margin + 20.0f,
					y + 29.0f, leftW - 40.0f, uiScale * 0.60f, accent);
				fullMarketText(FormatGameUiRuntimeTemplate("Stock: {item} {stock} · Gold {gold}", mLanguage, {
					{ "{item}", displayRuntimeText(actor.stockItemName) },
					{ "{stock}", std::to_string(actor.stock) },
					{ "{gold}", std::to_string(actor.gold) } }),
					margin + 20.0f, y + 47.0f, leftW - 40.0f, uiScale * 0.58f, kMutedText);
			}

			// Preserve the actual merchant-model aperture. Only its border and
			// bounded name/recent outcome captions occupy this center column.
			PushRectOutline(rects, centerX, headerBottom, centerW, footerTop - headerBottom, 3.0f, accent);
			PushRect(rects, centerX + 3.0f, headerBottom + 3.0f, centerW - 6.0f, 80.0f, kPanel);
			PushRect(rects, centerX + 3.0f, footerTop - 90.0f, centerW - 6.0f, 87.0f, kPanel);
			PushTextCenteredInBox(rects, centerX + 12.0f, headerBottom + 12.0f, centerW - 24.0f, 38.0f,
				salvageOnly ? std::string(SmithySalvageTitle(mLanguage)) : displayRuntimeText(market.merchantName), uiScale * 0.76f, kText);
			if (!salvageOnly) {
				fullMarketText(runtimeText(market.tradingDiscountActive ? "Trading discount" : "No trading discount"),
					centerX + 20.0f, headerBottom + 52.0f, centerW - 40.0f, uiScale * 0.62f, kMutedText);
			}
			fullMarketText(displayRuntimeText(market.recentTradeLine), centerX + 20.0f,
				footerTop - 76.0f, centerW - 40.0f, uiScale * 0.62f, accent);
			if (!salvageOnly) {
				fullMarketText(FormatGameUiRuntimeTemplate("{production} · Arrived {count}", mLanguage, {
					{ "{production}", displayRuntimeText(market.productionLine) },
					{ "{count}", std::to_string(market.arrivedCargoUnits) } }), centerX + 20.0f,
					footerTop - 34.0f, centerW - 40.0f, uiScale * 0.58f, kMutedText);
			}
			if (mFeedbackTimer > 0.0f && !mFeedbackText.empty()) {
				PushRect(rects, centerX + 3.0f, headerBottom + 84.0f, centerW - 6.0f, 54.0f, kPanel);
				fullMarketText(displayRuntimeText(mFeedbackText), centerX + 20.0f,
					headerBottom + 90.0f, centerW - 40.0f, uiScale * 0.62f, kWarnText);
			}

			PushRect(rects, rightX, headerBottom, rightW, footerTop - headerBottom, kPanel);
			PushRect(rects, rightX, headerBottom, 6.0f, footerTop - headerBottom, accent);
			PushText(rects, rightX + 22.0f, headerBottom + 16.0f,
				runtimeText("CURRENT OFFERS"), uiScale * 0.76f, accent);
			if (!salvageOnly) {
				PushTextCenteredInBox(rects, rightX + rightW - 130.0f, headerBottom + 10.0f, 110.0f, 32.0f,
					FormatGameUiRuntimeTemplate("Page {page}/{pages}", mLanguage, {
						{ "{page}", std::to_string(page + 1) }, { "{pages}", std::to_string(pageCount) } }),
					uiScale * 0.62f, kMutedText);
			}
			for (int row = 0; row < layout.offersPerPage; ++row) {
				const int index = page * layout.offersPerPage + row;
				if (index >= static_cast<int>(market.offers.size())) break;
				const auto& offer = market.offers[static_cast<size_t>(index)];
				const MarketHitRect card = layout.OfferRect(row);
				const bool isSelected = index == selected;
				const GameUiColor offerAccent = RpgSemanticAccent(offer.iconKind);
				PushRect(rects, card.x, card.y, card.w, card.h,
					isSelected ? GameUiColor{ 0.045f, 0.13f, 0.11f, 1.0f } : offer.canTrade ? kOption : kDisabled);
				PushRect(rects, card.x, card.y, 6.0f, card.h, offerAccent);
				PushRectOutline(rects, card.x, card.y, card.w, card.h,
					isSelected ? 3.0f : 1.0f, isSelected ? offerAccent : kMutedText);
				const float iconSize = (std::min)(68.0f, card.h - 20.0f);
				if (!PushItemThumbnail(rects, offer.itemId, card.x + 12.0f, card.y + 12.0f, iconSize,
					offer.canTrade || isSelected ? offerAccent : kMutedText)) {
					PushRpgIcon(rects, offer.iconKind, card.x + 12.0f, card.y + 12.0f, iconSize,
						offer.canTrade || isSelected ? offerAccent : kMutedText);
				}
				const float textX = card.x + 92.0f;
				const float nameBottom = fullMarketText(displayRuntimeText(offer.itemName), textX,
					card.y + 10.0f, card.w - 108.0f, uiScale * 0.68f, kText);
				const float priceBottom = fullMarketText(FormatGameUiRuntimeTemplate("{direction} 1 · {price} gold", mLanguage, {
					{ "{direction}", runtimeText(offer.playerBuys ? "BUY" : "SELL") },
					{ "{price}", std::to_string(offer.unitPrice) } }),
					textX, (std::max)(card.y + 40.0f, nameBottom + 2.0f), card.w - 108.0f, uiScale * 0.62f, offerAccent);
				fullMarketText(FormatGameUiRuntimeTemplate("Owned {owned} · Counter {stock}", mLanguage, {
					{ "{owned}", std::to_string(offer.playerCount) },
					{ "{stock}", std::to_string(offer.merchantStock) } }),
					textX, (std::max)(card.y + 66.0f, priceBottom + 2.0f), card.w - 108.0f, uiScale * 0.54f,
					offer.canTrade ? kMutedText : kWarnText);
			}
			const auto pageButton = [&](const MarketHitRect& hit, const char* label, bool enabled) {
				PushRect(rects, hit.x, hit.y, hit.w, hit.h, enabled ? kPrompt : kDisabled);
				PushRectOutline(rects, hit.x, hit.y, hit.w, hit.h, 1.0f, enabled ? accent : kMutedText);
				PushTextCenteredInBox(rects, hit.x + 6.0f, hit.y, hit.w - 12.0f, hit.h,
					runtimeText(label), uiScale * 0.64f, enabled ? kText : kMutedText);
			};
			if (!salvageOnly) {
				pageButton(layout.previousPage, "PREVIOUS PAGE", page > 0);
				pageButton(layout.nextPage, "NEXT PAGE", page + 1 < pageCount);
			}
			const std::string inputHelp = salvageOnly
				? (mLanguage == GameUiLanguage::English ? "E / CLICK SELL ONE   ESC CLOSE"
					: mLanguage == GameUiLanguage::Japanese ? "E / クリック 1個売る　ESC 閉じる" : "E / 点击 出售一份　ESC 关闭")
				: runtimeText("W/S SELECT   E / CLICK BUY OR SELL ONE   ESC CLOSE");
			PushTextCenteredInBox(rects, margin, vh - 56.0f, vw - margin * 2.0f, 36.0f,
				inputHelp, uiScale * 0.66f, kMutedText);
			return data;
		}
		PushRect(rects, 0.0f, 0.0f, vw, vh, kTransparentBlack);
		const float panelW = (std::min)(vw * 0.62f, 620.0f);
		const float requestedPanelH = focus.regionalService ? 560.0f : focus.caravanOffice ? 500.0f : 430.0f;
		const float panelH = (std::min)(vh * 0.68f, requestedPanelH);
		const float panelX = (vw - panelW) * 0.5f;
		const float panelY = (vh - panelH) * 0.5f;
		PushRect(rects, panelX + 8.0f, panelY + 10.0f, panelW, panelH, kPanelShadow);
		PushRect(rects, panelX, panelY, panelW, panelH, kPanel);
		PushRect(rects, panelX, panelY, panelW, 5.0f, kPanelEdge);
		PushRect(rects, panelX, panelY + panelH - 5.0f, panelW, 5.0f, kPanelEdge);
		PushRect(rects, panelX, panelY, 5.0f, panelH, kPanelEdge);
		PushRect(rects, panelX + panelW - 5.0f, panelY, 5.0f, panelH, kPanelEdge);
		PushRect(rects, panelX + 18.0f, panelY + 18.0f, panelW - 36.0f, 50.0f, kHeader);
		PushTextCentered(rects, panelX, panelY + 34.0f, panelW,
			focus.regionalService
				? Localize(GameUiTextId::MerchantRegionalServices)
				: focus.caravanOffice
				? Localize(GameUiTextId::MerchantSunmarketOffice)
				: Localize(GameUiTextId::MerchantGreenfall), scale, kText);

		float y = panelY + 92.0f;
		const float contentW = panelW - 64.0f;
		std::string merchantSummary;
		if (focus.regionalService) {
			merchantSummary = runtimeText("REGIONAL SERVICE LEDGER");
			for (const IsekaiSandboxRegionalServiceFeedback& service :
				BuildIsekaiSandboxRegionalServiceFeedback(focus.regionalServiceTimeSeconds)) {
				if (service.facilityId == focus.regionalServiceId) {
					merchantSummary = LocalizeRegionalServiceSummary(service, mLanguage);
					break;
				}
			}
		}
		else if (focus.caravanOffice) {
			merchantSummary = LocalizeEscortOfficeSummary(focus, mLanguage);
		}
		else {
			merchantSummary = runtimeText(
				inventory.slimeGelCount + inventory.banditTokenCount + inventory.monsterMaterialCount > 0
					? inventory.materialLine
					: (quest.objectiveText.empty() ? "DELIVERY COUNTER" : quest.objectiveText));
		}
		const std::vector<std::string> merchantSummaryLines = WrapTextToWidth(
			UpperAscii(merchantSummary), contentW, scale, focus.caravanOffice ? 2u : 1u);
		for (const std::string& line : merchantSummaryLines) {
			PushText(rects, panelX + 32.0f, y, line, scale, kMutedText);
			y += TextHeight(line, scale) + 4.0f;
		}
		y += 8.0f;
		if (inventory.slimeGelCount + inventory.banditTokenCount + inventory.monsterMaterialCount > 0 && !inventory.trophyLine.empty()) {
			PushText(rects, panelX + 32.0f, y, FitTextToWidth(UpperAscii(runtimeText(inventory.trophyLine)), contentW, scale), scale, kWarnText);
			y += 28.0f;
		}
		if (!quest.inventoryLine.empty()) {
			PushText(rects, panelX + 32.0f, y, FitTextToWidth(UpperAscii(questHudInventoryText(quest)), contentW, scale), scale, kMutedText);
			y += 28.0f;
		}
		if (!quest.rewardLine.empty()) {
			PushText(rects, panelX + 32.0f, y, FitTextToWidth(UpperAscii(questHudRewardText(quest)), contentW, scale), scale, kWarnText);
			y += 38.0f;
		}

		const std::vector<NoticeBoardOption> options = BuildMerchantOptions(board, inventory, focus);
		const int selected = ClampSelection(options.size());
		for (size_t i = 0; i < options.size(); ++i) {
			const bool isSelected = static_cast<int>(i) == selected;
			const NoticeBoardOption& option = options[i];
			const GameUiColor optionColor = option.enabled
				? (isSelected ? kOptionSelected : kOption)
				: kDisabled;
			PushRect(rects, panelX + 32.0f, y, panelW - 64.0f, 42.0f, optionColor);
			const std::string prefix = isSelected ? "> " : "  ";
			PushText(rects, panelX + 48.0f, y + 12.0f,
				FitTextToWidth(prefix + displayRuntimeText(option.text), contentW - 32.0f, scale),
				scale,
				option.enabled ? kText : kMutedText);
			y += 50.0f;
		}
		if (!options.empty()) {
			const NoticeBoardOption& selectedOption = options[static_cast<size_t>(selected)];
			const std::string selectedDetail = displayRuntimeText(selectedOption.disabledFeedback);
			const float detailBottom = panelY + panelH - 92.0f;
			if (!selectedDetail.empty() && y < detailBottom) {
				y += 2.0f;
				for (const std::string& line : WrapTextToWidth(
					UpperAscii(selectedDetail), contentW - 16.0f, scale, 3u)) {
					if (y >= detailBottom) break;
					PushText(rects, panelX + 40.0f, y, line, scale, kWarnText);
					y += TextHeight(line, scale) + 4.0f;
				}
			}
		}

		if (mFeedbackTimer > 0.0f && !mFeedbackText.empty()) {
			PushTextCentered(rects, panelX, panelY + panelH - 84.0f, panelW, displayRuntimeText(mFeedbackText), scale, kWarnText);
		}
		PushRect(rects, panelX + 18.0f, panelY + panelH - 44.0f, panelW - 36.0f, 26.0f, kPrompt);
		PushTextCentered(rects, panelX, panelY + panelH - 36.0f, panelW,
			Localize(mGamepadConnected
				? GameUiTextId::ListControlsGamepad
				: GameUiTextId::ListControls),
			scale, kMutedText);
		return data;
	}

	float promptBottomInset = 38.0f;
	if (focus.isekaiActive && !overworldLayer && combat.valid) {
		// Local interaction prompts and the combat status panel share the bottom edge.
		// Reserve the exact status-panel height before laying out prompts so their
		// leading text cannot render underneath HP / stamina at high-DPI fullscreen.
		const bool minimalCombatHud =
			mHudDensity == GameUiHudDensity::Minimal || vw < 1400.0f || vh < 800.0f;
		const bool showCombatStatusLine =
			!combat.playerAlive ||
			combat.recentStaminaEmptyValid ||
			combat.playerInvulnerable ||
			combat.playerRecentlyHit;
		const float combatPanelH = (minimalCombatHud ? 104.0f : 150.0f) +
			(showCombatStatusLine ? 26.0f : 0.0f) +
			(!minimalCombatHud && combat.playerActionValid ? 42.0f : 0.0f);
		promptBottomInset = combatPanelH + 38.0f;
	}
	if (overworldLayer && !IsPanelOpen()) {
		const bool minimalBar = mHudDensity == GameUiHudDensity::Minimal;
		const OverworldBottomBarLayout bar = BuildOverworldBottomBarLayout(vw, vh, minimalBar);
		const float resolutionScale = ResolutionUiScale(vh);
		const float barWidth = vw - bar.margin * 2.0f;
		const float toolbarScale = (vw < 1000.0f ? 1.48f : 1.65f) * resolutionScale;
		const float shortcutScale = (vw < 1000.0f ? 1.12f : 1.22f) * resolutionScale;
		const float summaryScale = (vw < 1000.0f ? 1.50f : 1.70f) * resolutionScale;
		const float secondaryScale = (vw < 1000.0f ? 1.05f : 1.16f) * resolutionScale;
		PushRect(rects, bar.margin + 5.0f, bar.y + 6.0f, barWidth, bar.height, kPanelShadow);
		PushRect(rects, bar.margin, bar.y, barWidth, bar.height, kStrategicBar);
		PushRect(rects, bar.margin, bar.y, barWidth, 3.0f, kPanelEdge);
		recordPersistentPanel(barWidth, bar.height);

		const std::array<GameUiTextId, 4> buttonLabels = {
			GameUiTextId::OverworldInventory,
			GameUiTextId::OverworldParty,
			GameUiTextId::OverworldMap,
			GameUiTextId::OverworldMenu
		};
		const std::array<std::string, 4> buttonKeys = {
			bindingKey(EcsInputBindingId::Inventory, "I"),
			"P",
			bindingKey(EcsInputBindingId::WorldMap, "M"),
			"ESC"
		};
		for (size_t index = 0; index < buttonLabels.size(); ++index) {
			const float buttonX = bar.margin + static_cast<float>(index) * (bar.buttonWidth + bar.gap);
			PushRect(rects, buttonX, bar.y + 6.0f, bar.buttonWidth, bar.height - 12.0f, kStrategicButton);
			PushRectOutline(rects, buttonX, bar.y + 6.0f, bar.buttonWidth, bar.height - 12.0f,
				1.0f, GameUiColor{ kPanelEdge.r, kPanelEdge.g, kPanelEdge.b, 0.55f });
			const float iconSize = (minimalBar ? 22.0f : 27.0f) * resolutionScale;
			const float iconX = minimalBar ? buttonX + bar.buttonWidth * 0.5f : buttonX + 24.0f * resolutionScale;
			const float iconY = bar.y + bar.height * 0.5f;
			PushOverworldToolbarIcon(rects, static_cast<int>(index), iconX, iconY, iconSize, kWarnText);
			if (minimalBar) {
				PushTextCentered(rects, buttonX, bar.y + bar.height - 15.0f, bar.buttonWidth,
					buttonKeys[index], shortcutScale, kMutedText);
			}
			else {
				const float textX = buttonX + 46.0f * resolutionScale;
				const float textW = bar.buttonWidth - 50.0f * resolutionScale;
				PushTextCenteredInBox(rects, textX, bar.y + 9.0f, textW, bar.height - 24.0f,
					FitTextToWidth(Localize(buttonLabels[index]), textW - 4.0f, toolbarScale),
					toolbarScale, kText);
				PushTextCentered(rects, buttonX, bar.y + bar.height - 14.0f, bar.buttonWidth,
					buttonKeys[index], shortcutScale, kMutedText);
			}
		}

		const float rightW = (minimalBar ? 250.0f : (vw < 1000.0f ? 300.0f : 380.0f)) * resolutionScale;
		const float rightX = vw - bar.margin - rightW;
		const float centerW = (minimalBar ? 190.0f : (vw < 1000.0f ? 230.0f : 292.0f)) * resolutionScale;
		const float centerX = (vw - centerW) * 0.5f;
		PushRect(rects, centerX, bar.y + 6.0f, centerW, bar.height - 12.0f, kStrategicButton);
		PushRectOutline(rects, centerX, bar.y + 6.0f, centerW, bar.height - 12.0f, 1.0f,
			GameUiColor{ kWarnText.r, kWarnText.g, kWarnText.b, 0.58f });
		char timeText[16] = {};
		std::snprintf(timeText, sizeof(timeText), "%02d:00", (std::max)(0, (std::min)(23, focus.overworldHour)));
		const std::string dayText = FormatLocalizedInteger(Localize(GameUiTextId::OverworldDay), (std::max)(1, focus.overworldDay));
		PushTextCenteredInBox(rects, centerX + 8.0f, bar.y + 9.0f, centerW - 16.0f,
			minimalBar ? bar.height - 18.0f : (bar.height - 16.0f) * 0.58f,
			dayText + "  " + timeText, summaryScale, kText);
		if (!minimalBar) {
			PushTextCenteredInBox(rects, centerX + 8.0f, bar.y + bar.height * 0.56f,
				centerW - 16.0f, bar.height * 0.30f,
				Localize(GameUiTextId::OverworldRunning), secondaryScale, kMutedText);
		}

		PushRect(rects, rightX, bar.y + 6.0f, rightW, bar.height - 12.0f, kStrategicButton);
		PushRectOutline(rects, rightX, bar.y + 6.0f, rightW, bar.height - 12.0f, 1.0f,
			GameUiColor{ kPanelEdge.r, kPanelEdge.g, kPanelEdge.b, 0.55f });
		const IsekaiSandboxNamedCompanionFeedback toolbarCompanion =
			BuildIsekaiSandboxNamedCompanionFeedback();
		const int partySize = 1 + (toolbarCompanion.followsPlayer ? 1 : 0);
		const std::string resourceLine =
			Localize(GameUiTextId::CurrencyGold) + " " + std::to_string(inventory.gold) +
			"   " + Localize(GameUiTextId::Reputation) + " " + std::to_string(inventory.reputation) +
			"   " + Localize(GameUiTextId::OverworldParty) + " " + std::to_string(partySize);
		PushTextCenteredInBox(rects, rightX + 12.0f, bar.y + 8.0f, rightW - 24.0f, bar.height - 16.0f,
			FitTextToWidth(resourceLine, rightW - 28.0f, minimalBar ? secondaryScale : toolbarScale),
			minimalBar ? secondaryScale : toolbarScale, kWarnText);
		promptBottomInset = vh - bar.y + 12.0f;
	}

	const IsekaiSandboxArcanePrimerFeedback arcanePrimer = BuildIsekaiSandboxArcanePrimerFeedback();
	if (focus.focusValid && focus.fishingBank) {
		const auto fishingPromptText = [&](const char* zh, const char* en, const char* ja) -> std::string {
			return mLanguage == GameUiLanguage::English ? std::string(en) :
				(mLanguage == GameUiLanguage::Japanese ? std::string(ja) : std::string(zh));
		};
		const float promptW = (std::min)(vw * 0.70f, 720.0f);
		const float promptH = 84.0f;
		const float promptX = (vw - promptW) * 0.5f;
		const float promptY = vh - promptH - promptBottomInset;
		PushRect(rects, promptX, promptY, promptW, promptH, kPrompt);
		PushRect(rects, promptX, promptY, promptW, 5.0f, GameUiColor{ 0.14f, 0.68f, 0.70f, 1.0f });
		PushTextCentered(rects, promptX + 10.0f, promptY + 14.0f, promptW - 20.0f,
			interactionPrompt(fishingPromptText("借用公用鱼竿", "BORROW THE PUBLIC FISHING ROD", "共同の釣り竿を借りる")), scale, kText);
		PushTextCentered(rects, promptX + 14.0f, promptY + 49.0f, promptW - 28.0f,
			FitTextToWidth(fishingPromptText("选择鱼饵、读三次水势，再决定渔获的去向。",
				"Choose bait, read three river signs, then decide the catch's destination.",
				"餌を選び、水面の合図を三回読み、釣果の行き先を決める。"), promptW - 40.0f, scale * 0.78f),
			scale * 0.78f, kMutedText);
	}
	else if (focus.focusValid && focus.arcanePrimerContact &&
		(!arcanePrimer.active || arcanePrimer.readyToCertify || arcanePrimer.certified)) {
		const float promptW = (std::min)(vw * 0.70f, 720.0f);
		const float promptH = 84.0f;
		const float promptX = (vw - promptW) * 0.5f;
		const float promptY = vh - promptH - promptBottomInset;
		PushRect(rects, promptX, promptY, promptW, promptH, kPrompt);
		PushRect(rects, promptX, promptY, promptW, 5.0f, GameUiColor{ 0.56f, 0.40f, 0.94f, 1.0f });
		PushTextCentered(rects, promptX + 10.0f, promptY + 14.0f, promptW - 20.0f,
			interactionPrompt(displayRuntimeText(focus.prompt)), scale, kText);
		PushTextCentered(rects, promptX + 14.0f, promptY + 49.0f, promptW - 28.0f,
			FitTextToWidth(displayRuntimeText(focus.hint), promptW - 40.0f, scale * 0.78f),
			scale * 0.78f, kMutedText);
	}
	else if (focus.focusValid && focus.originProblemContact) {
		const float promptW = (std::min)(vw * 0.70f, 680.0f);
		const float promptH = 82.0f;
		const float promptX = (vw - promptW) * 0.5f;
		const float promptY = vh - promptH - promptBottomInset;
		PushRect(rects, promptX, promptY, promptW, promptH, kPrompt);
		PushRect(rects, promptX, promptY, promptW, 5.0f, GameUiColor{ 0.72f, 0.48f, 0.96f, 1.0f });
		PushTextCentered(rects, promptX + 10.0f, promptY + 14.0f, promptW - 20.0f,
			interactionPrompt(displayRuntimeText(focus.prompt)), scale, kText);
		PushTextCentered(rects, promptX + 14.0f, promptY + 49.0f, promptW - 28.0f,
			FitTextToWidth(displayRuntimeText(focus.hint), promptW - 40.0f, scale * 0.78f),
			scale * 0.78f, kMutedText);
	}
	else if (focus.focusValid && focus.noticeBoard) {
		const float promptW = (std::min)(vw * 0.70f, 620.0f);
		const float promptH = 44.0f;
		const float promptX = (vw - promptW) * 0.5f;
		const float promptY = vh - promptH - promptBottomInset;
		PushRect(rects, promptX, promptY, promptW, promptH, kPrompt);
		PushRect(rects, promptX, promptY, promptW, 4.0f, kPanelEdge);
		PushTextCentered(rects, promptX, promptY + 15.0f, promptW,
			interactionPrompt(Localize(GameUiTextId::PromptNoticeBoard)), scale, kText);
	}
	else if (focus.focusValid && focus.merchant) {
		const float promptW = (std::min)(vw * 0.60f, 540.0f);
		const float promptH = focus.hint.empty() ? 44.0f : 86.0f;
		const float promptX = (vw - promptW) * 0.5f;
		const float promptY = vh - promptH - promptBottomInset;
		PushRect(rects, promptX, promptY, promptW, promptH, kPrompt);
		PushRect(rects, promptX, promptY, promptW, 4.0f, kPanelEdge);
		PushTextCentered(rects, promptX, promptY + 15.0f, promptW,
			interactionPrompt(focus.merchantSalvageOnly ? std::string(SmithySalvageTitle(mLanguage)) : focus.caravanOffice
				? Localize(GameUiTextId::PromptCaravanOffice)
				: Localize(GameUiTextId::PromptMerchant)), scale, kText);
		if (!focus.hint.empty()) {
			PushTextCentered(rects, promptX + 12.0f, promptY + 47.0f, promptW - 24.0f,
				FitTextToWidth(UpperAscii(displayRuntimeText(focus.hint)), promptW - 32.0f, scale * 0.82f),
				scale * 0.82f,
				kMutedText);
		}
	}
	else if (focus.focusValid && focus.tavernRumor) {
		const float promptW = (std::min)(vw * 0.66f, 620.0f);
		const float promptH = focus.hint.empty() ? 48.0f : 90.0f;
		const float promptX = (vw - promptW) * 0.5f;
		const float promptY = vh - promptH - promptBottomInset;
		PushRect(rects, promptX, promptY, promptW, promptH, kPrompt);
		PushRect(rects, promptX, promptY, promptW, 4.0f, kWarnText);
		PushTextCentered(rects, promptX, promptY + 15.0f, promptW,
			interactionPrompt(Localize(GameUiTextId::PromptRumors)), scale, kText);
		if (!focus.hint.empty()) {
			PushTextCentered(rects, promptX + 12.0f, promptY + 49.0f, promptW - 24.0f,
				FitTextToWidth(UpperAscii(displayRuntimeText(focus.hint)), promptW - 32.0f, scale * 0.82f),
				scale * 0.82f,
				kMutedText);
		}
	}
	else if (focus.focusValid && focus.guildReport) {
		const float promptW = (std::min)(vw * 0.70f, 660.0f);
		const float promptH = focus.hint.empty() ? 48.0f : 90.0f;
		const float promptX = (vw - promptW) * 0.5f;
		const float promptY = vh - promptH - promptBottomInset;
		PushRect(rects, promptX, promptY, promptW, promptH, kPrompt);
		PushRect(rects, promptX, promptY, promptW, 4.0f, kPanelEdge);
		PushTextCentered(rects, promptX, promptY + 15.0f, promptW,
			interactionPrompt(Localize(GameUiTextId::PromptGuildReports)), scale, kText);
		if (!focus.hint.empty()) {
			PushTextCentered(rects, promptX + 12.0f, promptY + 49.0f, promptW - 24.0f,
				FitTextToWidth(UpperAscii(displayRuntimeText(focus.hint)), promptW - 32.0f, scale * 0.82f),
				scale * 0.82f,
				kMutedText);
		}
	}
	else if (focus.focusValid && focus.adventurer) {
		const float promptW = (std::min)(vw * 0.64f, 600.0f);
		const float promptH = focus.hint.empty() ? 44.0f : 86.0f;
		const float promptX = (vw - promptW) * 0.5f;
		const float promptY = vh - promptH - promptBottomInset;
		PushRect(rects, promptX, promptY, promptW, promptH, kPrompt);
		PushRect(rects, promptX, promptY, promptW, 4.0f, kPanelEdge);
		PushTextCentered(rects, promptX, promptY + 15.0f, promptW,
			interactionPrompt(focus.prompt.empty()
				? Localize(GameUiTextId::PromptInviteAdventurer)
				: displayRuntimeText(focus.prompt)), scale, kText);
		if (!focus.hint.empty()) {
			PushTextCentered(rects, promptX + 12.0f, promptY + 47.0f, promptW - 24.0f,
				FitTextToWidth(UpperAscii(displayRuntimeText(focus.hint)), promptW - 32.0f, scale * 0.82f),
				scale * 0.82f,
				kMutedText);
		}
	}
	else if (focus.focusValid && focus.oldRuinsChest) {
		const float promptW = (std::min)(vw * 0.62f, 560.0f);
		const float promptH = 44.0f;
		const float promptX = (vw - promptW) * 0.5f;
		const float promptY = vh - promptH - promptBottomInset;
		std::string chestPrompt = interactionPrompt(displayRuntimeText("OLD RUINS CHEST"));
		const IsekaiSandboxQuestEntryFeedback* oldRuinsQuest =
			FindQuestEntry(board, "old_ruins_relic_report");
		if (oldRuinsQuest) {
			chestPrompt =
				oldRuinsQuest->status == "available" ? interactionPrompt(displayRuntimeText("ACCEPT REPORT AT NOTICE BOARD FIRST")) :
				oldRuinsQuest->status == "accepted" || oldRuinsQuest->status == "clear_bandit_scout" ? interactionPrompt(displayRuntimeText("CHEST SEALED - DEFEAT SCOUT")) :
				oldRuinsQuest->status == "chest_unlocked" ? interactionPrompt(displayRuntimeText("OPEN SEALED CHEST")) :
				oldRuinsQuest->status == "relic_obtained" ? interactionPrompt(displayRuntimeText("CHEST OPEN - RELIC OBTAINED")) :
				oldRuinsQuest->status == "reported" ? interactionPrompt(displayRuntimeText("CHEST ALREADY LOOTED")) :
				interactionPrompt(displayRuntimeText("OLD RUINS CHEST"));
		}
		PushRect(rects, promptX, promptY, promptW, promptH, kPrompt);
		PushRect(rects, promptX, promptY, promptW, 4.0f, kPanelEdge);
		PushTextCentered(rects, promptX, promptY + 15.0f, promptW, chestPrompt, scale, kText);
	}
	else if (focus.focusValid && focus.reliefDistribution) {
		const float promptW = (std::min)(vw * 0.72f, 680.0f);
		const float promptH = 90.0f;
		const float promptX = (vw - promptW) * 0.5f;
		const float promptY = vh - promptH - promptBottomInset;
		PushRect(rects, promptX, promptY, promptW, promptH, kPrompt);
		PushRect(rects, promptX, promptY, promptW, 4.0f, kPanelEdge);
		PushTextCentered(rects, promptX + 12.0f, promptY + 14.0f, promptW - 24.0f,
			FitTextToWidth(UpperAscii(interactionPrompt(displayRuntimeText(focus.prompt))), promptW - 34.0f, scale),
			scale, kText);
		PushTextCentered(rects, promptX + 12.0f, promptY + 50.0f, promptW - 24.0f,
			FitTextToWidth(UpperAscii(displayRuntimeText(focus.hint)), promptW - 34.0f, scale * 0.80f),
			scale * 0.80f, kMutedText);
	}
	else if (focus.focusValid && focus.restRecover) {
		const float promptW = (std::min)(vw * 0.64f, 590.0f);
		const float promptH = 44.0f;
		const float promptX = (vw - promptW) * 0.5f;
		const float promptY = vh - promptH - promptBottomInset;
		PushRect(rects, promptX, promptY, promptW, promptH, kPrompt);
		PushRect(rects, promptX, promptY, promptW, 4.0f, kPanelEdge);
		PushTextCentered(rects, promptX, promptY + 15.0f, promptW,
			interactionPrompt(Localize(GameUiTextId::PromptRest)), scale, kText);
	}
	else if (focus.focusValid && focus.townNpc) {
		const float promptW = (std::min)(vw * 0.72f, 680.0f);
		const float promptH = focus.hint.empty() ? 58.0f : 100.0f;
		const float promptX = (vw - promptW) * 0.5f;
		const float promptY = vh - promptH - promptBottomInset;
		PushRect(rects, promptX, promptY, promptW, promptH, kPrompt);
		PushRect(rects, promptX, promptY, promptW, 4.0f, kPanelEdge);
		const std::string label = interactionPrompt(focus.prompt.empty() ? "TALK" : focus.prompt);
		PushTextCentered(rects, promptX, promptY + 15.0f, promptW,
			FitTextToWidth(UpperAscii(label), promptW - 32.0f, scale),
			scale,
			kText);
		if (!focus.hint.empty()) {
			PushTextCentered(rects, promptX + 12.0f, promptY + 53.0f, promptW - 24.0f,
				FitTextToWidth(UpperAscii(displayRuntimeText(focus.hint)), promptW - 32.0f, scale * 0.82f),
				scale * 0.82f,
				kMutedText);
		}
		if (mFeedbackTimer > 0.0f && !mFeedbackText.empty()) {
			PushTextCentered(rects, promptX + 12.0f, promptY + promptH - 24.0f, promptW - 24.0f,
				FitTextToWidth(UpperAscii(displayRuntimeText(mFeedbackText)), promptW - 32.0f, scale * 0.78f),
				scale * 0.78f,
				kWarnText);
		}
	}
	else if (focus.focusValid && focus.roamingEncounter) {
		const float promptW = (std::min)(vw * 0.74f, 680.0f);
		const float promptH = mFeedbackTimer > 0.0f && !mFeedbackText.empty() ? 102.0f : 74.0f;
		const float promptX = (vw - promptW) * 0.5f;
		const float promptY = vh - promptH - promptBottomInset;
		const GameUiColor relationColor = RoamingRelationUiColor(focus.state);
		PushRect(rects, promptX, promptY, promptW, promptH, kPrompt);
		PushRect(rects, promptX, promptY, promptW, 4.0f, relationColor);
		PushTextCentered(rects, promptX, promptY + 15.0f, promptW,
			FitTextToWidth(UpperAscii(displayRuntimeText(focus.label.empty() ? "HOSTILE GROUP NEARBY" : focus.label)), promptW - 32.0f, scale),
			scale,
			kText);
		const std::string promptLine = interactionPrompt(displayRuntimeText(focus.prompt.empty() ? "ENGAGE ENCOUNTER" : focus.prompt));
		PushTextCentered(rects, promptX, promptY + 47.0f, promptW,
			FitTextToWidth(UpperAscii(promptLine), promptW - 32.0f, scale),
			scale,
			relationColor);
		if (mFeedbackTimer > 0.0f && !mFeedbackText.empty()) {
			PushTextCentered(rects, promptX, promptY + 75.0f, promptW,
				FitTextToWidth(UpperAscii(displayRuntimeText(mFeedbackText)), promptW - 32.0f, scale),
				scale,
				relationColor);
		}
	}
	else if (focus.focusValid && (focus.siegeEngine || focus.cloudbreakArrowSupply)) {
		const float resolutionScale = (std::max)(0.75f, (std::min)(1.5f, vh / 1080.0f));
		const float promptW = (std::min)(vw * 0.50f, 630.0f * resolutionScale);
		const float promptH = 96.0f * resolutionScale;
		const float promptX = (vw - promptW) * 0.5f;
		const float promptY = vh - promptH - promptBottomInset;
		const float textW = promptW - 32.0f * resolutionScale;
		const GameUiColor accent=focus.siegeAimWarning ? kWarnText : GameUiColor{ 0.37f, 0.80f, 0.95f, 1.0f };
		if (focus.state == "siege_catapult_active_aim" || focus.state == "siege_ballista_active_aim" || focus.state == "cloudbreak_aim") {
			const float x = vw * .5f, y = vh * .5f, s = resolutionScale;
			PushRect(rects, x - 11.0f*s, y - s, 7.0f*s, 2.0f*s, kText);
			PushRect(rects, x + 4.0f*s, y - s, 7.0f*s, 2.0f*s, kText);
			PushRect(rects, x - s, y - 11.0f*s, 2.0f*s, 7.0f*s, kText);
			PushRect(rects, x - s, y + 4.0f*s, 2.0f*s, 7.0f*s, kText);
			PushRect(rects, x - s, y - s, 2.0f*s, 2.0f*s, accent);
		}
		PushRect(rects, promptX, promptY, promptW, promptH, kPrompt);
		PushRect(rects, promptX, promptY, promptW, 3.0f * resolutionScale, accent);
		PushTextCentered(rects, promptX, promptY + 13.0f * resolutionScale, promptW,
			FitTextToWidth(focus.label, textW, scale * 0.76f), scale * 0.76f, kMutedText);
		const std::string action = (focus.siegeEngineActionAvailable || focus.cloudbreakArrowSupplyActionAvailable)
			? interactionPrompt(focus.prompt) : focus.prompt;
		PushTextCentered(rects, promptX, promptY + 37.0f * resolutionScale, promptW,
			FitTextToWidth(action, textW, scale), scale, kText);
		if (!focus.hint.empty()) {
			PushTextCentered(rects, promptX, promptY + 68.0f * resolutionScale, promptW,
				FitTextToWidth(focus.hint, textW, scale * 0.76f), scale * 0.76f, kMutedText);
		}
		if (focus.siegeEngineCharge > 0.0f) {
			PushRect(rects, promptX + 10.0f * resolutionScale, promptY + promptH - 4.0f * resolutionScale,
				(promptW - 20.0f * resolutionScale) * focus.siegeEngineCharge, 2.0f * resolutionScale, accent);
		}
	}
	else if (focus.focusValid && focus.arena && focus.arenaBattleActive && combat.adventurerArenaRound) {
		// Still actionable. Keep the authored combat and its feedback in the
		// picture; the idle preview card and repeated headcounts belong outside it.
		if (!combat.companionPairCinematicCaption) {
		const std::string key = bindingKey(EcsInputBindingId::Interact, "E");
		const std::string label = mLanguage == GameUiLanguage::English ? "Manage round" :
			mLanguage == GameUiLanguage::Japanese ? "戦闘管理" : "管理战局";
		const float textScale = scale * 0.82f;
		const float chipScale = ResolutionUiScale(vh);
		const float pad = 10.0f * chipScale;
		const float gap = 7.0f * chipScale;
		const float keyW = TextWidth(key, textScale) + pad * 2.0f;
		const float textH = (std::max)(TextHeight(key, textScale), TextHeight(label, textScale));
		const float promptH = textH + pad * 2.0f;
		const float promptW = keyW + gap + TextWidth(label, textScale) + pad * 2.0f;
		const float x = (vw - promptW) * 0.5f;
		const float y = vh - promptBottomInset - promptH;
		PushRect(rects, x, y, promptW, promptH, kPrompt);
		PushRect(rects, x, y, keyW, promptH, kBarBack);
		PushRect(rects, x, y + promptH - 2.0f, keyW, 2.0f, kPanelEdge);
		PushTextCentered(rects, x, y + (promptH - TextHeight(key, textScale)) * 0.5f,
			keyW, key, textScale, kText);
		PushText(rects, x + keyW + gap + pad, y + (promptH - TextHeight(label, textScale)) * 0.5f,
			label, textScale, kMutedText);
		}
	}
	else if (focus.focusValid && focus.arena) {
		// The arena is a normal map node. Keep its prompt in the same bottom
		// interaction stack as villages, ruins and roaming parties so the player
		// can discover the E entry without opening a developer page.
		const float promptW = (std::min)(vw * 0.72f, 680.0f);
		const float promptH = 104.0f;
		const float promptX = (vw - promptW) * 0.5f;
		const float promptY = vh - promptH - promptBottomInset;
		const GameUiColor accent = focus.arenaBattleActive
			? GameUiColor{ 0.98f, 0.42f, 0.24f, 1.0f }
			: GameUiColor{ 0.98f, 0.64f, 0.26f, 1.0f };
		PushRect(rects, promptX, promptY, promptW, promptH, kPrompt);
		PushRect(rects, promptX, promptY, promptW, 4.0f, accent);
		PushTextCentered(rects, promptX + 12.0f, promptY + 12.0f, promptW - 24.0f,
			FitTextToWidth(displayRuntimeText(focus.label.empty() ? "Combat Arena" : focus.label),
				promptW - 36.0f, scale), scale, kText);
		const std::string promptLine = interactionPrompt(displayRuntimeText(focus.prompt.empty()
			? "Open Combat Arena" : focus.prompt));
		PushTextCentered(rects, promptX + 12.0f, promptY + 43.0f, promptW - 24.0f,
			FitTextToWidth(promptLine, promptW - 36.0f, scale * 0.92f), scale * 0.92f, accent);
		std::string stateLine = displayRuntimeText(focus.hint.empty() ? "Press E" : focus.hint);
		if (focus.arenaBattleActive) {
			stateLine += "  ·  " + std::to_string(focus.arenaActiveAllyCount) + " vs " +
				std::to_string(focus.arenaActiveEnemyCount);
		}
		PushTextCentered(rects, promptX + 12.0f, promptY + 75.0f, promptW - 24.0f,
			FitTextToWidth(stateLine, promptW - 36.0f, scale * 0.72f), scale * 0.72f, kMutedText);
	}
	else if (showObjectiveHud) {
		const QuestHudPresentation presentation = BuildQuestHudPresentation(quest);
		const bool combatPriority = combat.targetValid || combat.enemyThreatValid;
		const bool siegeRecap = quest.questId == "siege_drill_recap" && !quest.feedbackText.empty();
		const bool minimalHud = !siegeRecap && (mHudDensity == GameUiHudDensity::Minimal || combatPriority);
		const bool expandedHud = !siegeRecap && mHudDensity == GameUiHudDensity::Expanded && !combatPriority;
		const bool showProgress = expandedHud && presentation.progress >= 0.0f;
		const int detailCount = expandedHud
			? ((!quest.inventoryLine.empty() ? 1 : 0) + (!quest.rewardLine.empty() ? 1 : 0))
			: 0;
		const auto tutorialText = [&](const char* zh, const char* en, const char* ja) -> std::string {
			return mLanguage == GameUiLanguage::English ? std::string(en) :
				(mLanguage == GameUiLanguage::Japanese ? std::string(ja) : std::string(zh));
		};
		std::vector<std::pair<std::string, std::string>> tutorialChips;
		if (quest.questId == "greenfall_first_steps" && !quest.completed) {
			const std::string& next = quest.nextAction;
			if (next == "travel_to_wild_forest_and_gather_herb") {
				tutorialChips = { { "WASD", tutorialText("移动", "MOVE", "移動") },
					{ "E", tutorialText("采集", "GATHER", "採取") },
					{ "I", tutorialText("背包", "PACK", "旅袋") } };
			}
			else if (next == "defeat_old_ruins_scout") {
				tutorialChips = { { "Z", tutorialText("锁定", "LOCK", "注視") },
					{ "LMB", tutorialText("攻击", "ATTACK", "攻撃") },
					{ "RMB", tutorialText("防御", "GUARD", "防御") },
					{ "Q", tutorialText("闪避", "DODGE", "回避") } };
			}
			else if (next == "travel_to_old_ruins_with_nia") {
				tutorialChips = { { "M", tutorialText("地图", "MAP", "地図") },
					{ "WASD", tutorialText("前往遗迹", "TRAVEL", "遺跡へ") } };
			}
			else if (next == "review_growth_and_choose_next_road") {
				tutorialChips = { { "C", tutorialText("角色成长", "CHARACTER", "成長") } };
			}
			else {
				tutorialChips = { { "E", tutorialText("互动", "INTERACT", "調べる") } };
			}
		}
		const float hudScale = vw < 1000.0f ? 1.65f : 2.15f;
		const float labelScale = vw < 1000.0f ? 1.20f : 1.55f;
		const float hudW = siegeRecap ? (std::min)(vw - 36.0f, (std::clamp)(vw * .40f, 440.0f, 680.0f)) : minimalHud
			? (vw < 1400.0f
				? (std::min)(vw * 0.40f, 520.0f)
				: (std::min)(vw * 0.32f, 500.0f))
			: (expandedHud
				? (vw < 1000.0f
					? (std::min)(vw - 36.0f, (std::max)(360.0f, vw * 0.62f))
					: (std::min)(vw * 0.38f, 680.0f))
				: (std::min)(vw * 0.36f, 620.0f));
		const float hudH = siegeRecap ? 178.0f : minimalHud
			? 58.0f
			: (expandedHud
				? 156.0f + (showProgress ? 34.0f : 0.0f) + static_cast<float>(detailCount) * 25.0f
				: 136.0f);
		const float hudX = vw - hudW - (vw < 1000.0f ? 18.0f : 26.0f);
		const float hudY = rightHudStackY;
		const float iconW = minimalHud ? 42.0f : (expandedHud ? 72.0f : 58.0f);
		const float contentX = hudX + iconW + (minimalHud ? 20.0f : 28.0f);
		const float contentW = hudW - iconW - (minimalHud ? 32.0f : 46.0f);
		PushRect(rects, hudX + 6.0f, hudY + 7.0f, hudW, hudH, kPanelShadow);
		PushRect(rects, hudX, hudY, hudW, hudH, kPanel);
		PushRect(rects, hudX, hudY, 5.0f, hudH, presentation.accent);
		recordPersistentPanel(hudW, hudH);
		const float iconY = hudY + (minimalHud ? 8.0f : 16.0f);
		const float iconH = minimalHud ? 42.0f : (expandedHud ? 72.0f : 58.0f);
		PushRect(rects, hudX + 14.0f, iconY, iconW, iconH, kPrompt);
		PushRect(rects, hudX + 14.0f, iconY, iconW, 4.0f, presentation.accent);
		PushTextCenteredInBox(rects, hudX + 14.0f, iconY, iconW, iconH,
			presentation.symbol, hudScale * (minimalHud ? 1.2f : 1.7f), presentation.accent);
		if (expandedHud) {
			PushRect(rects, hudX + 14.0f, hudY + 84.0f, iconW, 4.0f, presentation.accent);
			PushTextCentered(rects, hudX + 10.0f, hudY + 99.0f, iconW + 8.0f,
				FitTextToWidth(Localize(presentation.category), iconW + 8.0f, labelScale),
				labelScale, presentation.accent);
		}

		const std::string statusLabel = siegeRecap ? tutorialText("结束", "FINISHED", "終了") : Localize(presentation.status);
		if (!minimalHud) {
			PushText(rects, contentX, hudY + 12.0f,
				siegeRecap ? tutorialText("演习复盘", "DRILL RECAP", "演習結果") : Localize(GameUiTextId::QuestTracker), labelScale, kMutedText);
			const float statusW = (std::max)(76.0f, TextWidth(statusLabel, labelScale) + 20.0f);
			PushRect(rects, hudX + hudW - statusW - 16.0f, hudY + 9.0f, statusW, 25.0f,
				GameUiColor{ presentation.accent.r, presentation.accent.g, presentation.accent.b, 0.30f });
			PushTextCentered(rects, hudX + hudW - statusW - 16.0f, hudY + 16.0f, statusW,
				statusLabel, labelScale, presentation.accent);
		}
		PushText(rects, contentX, hudY + (minimalHud ? 9.0f : 40.0f),
			FitTextToWidth(UpperAscii(runtimeText(quest.questName.empty()
				? Localize(GameUiTextId::QuestLocalObjective)
				: quest.questName)), contentW, hudScale),
			hudScale, kText);
		if (expandedHud) {
			PushText(rects, contentX, hudY + 74.0f,
				Localize(GameUiTextId::QuestObjective), labelScale, presentation.accent);
		}
		const float objectiveY = hudY + (minimalHud ? 34.0f : (expandedHud ? 96.0f : 74.0f));
		if (siegeRecap) {
			float rowY = objectiveY;
			for (const std::string& line : WrapTextToWidth(runtimeText(quest.feedbackText), contentW, hudScale * .86f, 2u)) {
				PushText(rects, contentX, rowY, line, hudScale * .86f, kMutedText);
				rowY += TextHeight(line, hudScale * .86f) + 4.0f;
			}
			PushText(rects, contentX, hudY + 145.0f,
				FitTextToWidth(runtimeText(quest.objectiveText), contentW, labelScale), labelScale, presentation.accent);
		} else if (minimalHud) {
			PushText(rects, contentX, objectiveY,
				FitTextToWidth(UpperAscii(runtimeText(quest.objectiveText)), contentW, hudScale),
				hudScale, kMutedText);
		}
		else {
			const float objectiveScale = hudScale * 0.88f;
			float objectiveLineY = objectiveY;
			for (const std::string& line : WrapTextToWidth(
				UpperAscii(runtimeText(quest.objectiveText)), contentW, objectiveScale, 2u)) {
				PushText(rects, contentX, objectiveLineY, line, objectiveScale, kMutedText);
				objectiveLineY += TextHeight(line, objectiveScale) + 3.0f;
			}
		}

		float detailY = hudY + 152.0f;
		if (showProgress) {
			const bool mainlineProgress = quest.questId == "greenfall_first_steps" &&
				quest.primaryProgressRequired > 0;
			const std::string progressLabel = Localize(GameUiTextId::QuestProgress) + "  " +
				std::to_string(mainlineProgress ? quest.primaryProgressCurrent : quest.playerHerbs) + " / " +
				std::to_string(mainlineProgress ? quest.primaryProgressRequired : quest.requiredHerbs);
			PushText(rects, contentX, detailY, progressLabel, labelScale, kMutedText);
			PushRect(rects, contentX + 112.0f, detailY + 1.0f, contentW - 112.0f, 13.0f, kBarBack);
			PushRect(rects, contentX + 114.0f, detailY + 3.0f,
				(contentW - 116.0f) * presentation.progress, 9.0f, presentation.accent);
			detailY += 34.0f;
		}
		if (expandedHud && !quest.inventoryLine.empty()) {
			PushText(rects, contentX, detailY,
				FitTextToWidth(Localize(GameUiTextId::QuestInventory) + "  " + UpperAscii(runtimeText(quest.inventoryLine)),
					contentW, labelScale),
				labelScale, kMutedText);
			detailY += 25.0f;
		}
		if (expandedHud && !quest.rewardLine.empty()) {
			PushText(rects, contentX, detailY,
				FitTextToWidth(Localize(GameUiTextId::QuestReward) + "  " + UpperAscii(runtimeText(quest.rewardLine)),
					contentW, labelScale),
				labelScale, kWarnText);
		}
		float tutorialBottom = hudY + hudH;
		if (!tutorialChips.empty()) {
			const float tutorialY = hudY + hudH + 6.0f;
			const float tutorialH = 44.0f;
			PushRect(rects, hudX + 4.0f, tutorialY + 4.0f, hudW, tutorialH, kPanelShadow);
			PushRect(rects, hudX, tutorialY, hudW, tutorialH, kPrompt);
			PushRect(rects, hudX, tutorialY, 5.0f, tutorialH, presentation.accent);
			const float segmentW = (hudW - 18.0f) / static_cast<float>(tutorialChips.size());
			for (size_t chipIndex = 0; chipIndex < tutorialChips.size(); ++chipIndex) {
				const float segmentX = hudX + 12.0f + segmentW * static_cast<float>(chipIndex);
				const float keyW = tutorialChips[chipIndex].first.size() > 2 ? 48.0f : 32.0f;
				PushRect(rects, segmentX, tutorialY + 8.0f, keyW, 28.0f,
					GameUiColor{ presentation.accent.r, presentation.accent.g, presentation.accent.b, 0.28f });
				PushRect(rects, segmentX, tutorialY + 8.0f, keyW, 3.0f, presentation.accent);
				PushTextCenteredInBox(rects, segmentX, tutorialY + 8.0f, keyW, 28.0f,
					tutorialChips[chipIndex].first, labelScale, kText);
				PushText(rects, segmentX + keyW + 6.0f, tutorialY + 16.0f,
					FitTextToWidth(tutorialChips[chipIndex].second,
						(std::max)(28.0f, segmentW - keyW - 10.0f), labelScale),
					labelScale, kMutedText);
			}
			recordPersistentPanel(hudW, tutorialH);
			tutorialBottom = tutorialY + tutorialH;
		}
		rightHudStackY = tutorialBottom + 14.0f;
	}
	else if (showOriginProblemHud) {
		const auto originHudText = [&](const char* zh, const char* en, const char* ja) -> std::string {
			return mLanguage == GameUiLanguage::English ? std::string(en) :
				(mLanguage == GameUiLanguage::Japanese ? std::string(ja) : std::string(zh));
		};
		std::string title;
		std::string objective;
		GameUiColor accent = { 0.68f, 0.52f, 0.92f, 1.0f };
		switch (rpgProfile.origin) {
		case IsekaiSandboxPlayerOriginKind::RepairShopTinkerer:
			title = originHudText("转生麻烦 · 只有一个零件", "REINCARNATION TROUBLE · ONE SPARE PART", "転生の厄介事・部品は一つ");
			objective = originHudText("去绿落镇水井边找管理员：水井、磨坊和诊所都在争抢同一个零件。",
				"Find the Greenfall well keeper: the well, mill, and clinic all need the same spare part.",
				"井戸番を訪ねる。井戸、製粉所、診療所が同じ部品を求めている。");
			accent = { 0.42f, 0.82f, 0.52f, 1.0f };
			break;
		case IsekaiSandboxPlayerOriginKind::NightShiftCook:
			title = originHudText("转生麻烦 · 晚餐会闻回去", "REINCARNATION TROUBLE · DINNER SMELLS BACK", "転生の厄介事・夕食も嗅ぎ返す");
			objective = originHudText("在日市商路找军需官：用最后的调味料救急、赚钱，或引开饥饿魔物。",
				"Find the Sunmarket quartermaster: use the final seasoning to feed, profit, or bait hungry monsters.",
				"隊商の補給係を訪ね、最後の調味料を食事、商売、魔物の囮に使う。");
			accent = { 0.94f, 0.68f, 0.28f, 1.0f };
			break;
		case IsekaiSandboxPlayerOriginKind::ArchaeologyDropout:
			title = originHudText("转生麻烦 · 遗物把你当员工", "REINCARNATION TROUBLE · THE RELIC HIRED YOU", "転生の厄介事・遺物に雇われた");
			if (rpgProfile.relicShiftPlan == IsekaiSandboxRelicShiftPlan::None) {
				objective = originHudText("面对遗迹外的佩拉：比较翻译、伪造、上交或亲自值班。",
					"Meet Pella outside the ruins: compare translation, forgery, surrender, or a full shift.",
					"遺跡外のペラと話し、翻訳、偽造、提出、全勤を比較する。");
			}
			else {
				const uint8_t required = rpgProfile.relicShiftPlan == IsekaiSandboxRelicShiftPlan::ForgedHandover
					? 0x1u : rpgProfile.relicShiftPlan == IsekaiSandboxRelicShiftPlan::HonestTranslation
					? 0x3u : 0x7u;
				const int have = ((rpgProfile.relicShiftEvidenceMask & 0x1u) ? 1 : 0) +
					((rpgProfile.relicShiftEvidenceMask & 0x2u) ? 1 : 0) +
					((rpgProfile.relicShiftEvidenceMask & 0x4u) ? 1 : 0);
				const int need = ((required & 0x1u) ? 1 : 0) + ((required & 0x2u) ? 1 : 0) +
					((required & 0x4u) ? 1 : 0);
				const bool ready = (rpgProfile.relicShiftEvidenceMask & required) == required;
				objective = ready
					? originHudText("证据相互吻合；返回佩拉签字结班。",
						"Evidence agrees; return to Pella and sign out.",
						"証拠が一致。ペラへ戻り退勤署名する。")
					: rpgProfile.relicShiftPlan == IsekaiSandboxRelicShiftPlan::ForgedHandover
					? originHudText("在南侧倒塌名册石伪造下一班，然后返回佩拉。",
						"Forge the next shift on the south roster stone, then return to Pella.",
						"南側の倒れた名簿に次番を偽造し、ペラへ戻る。")
					: rpgProfile.relicShiftPlan == IsekaiSandboxRelicShiftPlan::HonestTranslation
					? originHudText("核对倒塌名册石与中央祭坛，然后返回佩拉。",
						"Compare the fallen roster and central altar, then return to Pella.",
						"倒れた名簿と中央祭壇を照合し、ペラへ戻る。")
					: originHudText("核验名册、祭坛与守卫封印箱；箱子前先击败真实守卫。",
						"Audit roster, altar, and guarded chest; defeat the real guard first.",
						"名簿、祭壇、守衛箱を監査。先に実際の守衛を倒す。");
				objective += " [" + std::to_string(have) + "/" + std::to_string(need) +
					" · " + std::to_string(rpgProfile.relicShiftSecondsRemaining) + "s]";
			}
			accent = { 0.32f, 0.78f, 0.92f, 1.0f };
			break;
		case IsekaiSandboxPlayerOriginKind::BeastClinicAssistant:
			title = originHudText("转生麻烦 · 病人有尖牙", "REINCARNATION TROUBLE · THE PATIENT HAS FANGS", "転生の厄介事・患者には牙がある");
			if (rpgProfile.beastClinicPlan == IsekaiSandboxBeastClinicPlan::None) {
				objective = originHudText("在野林西侧面对侦察员维莎：比较治疗、信任、送归和猎界。",
					"Meet Vessa at the west forest edge: compare treatment, trust, den return, and hunting terms.",
					"森の西端でヴェッサと話し、治療、信頼、帰巣、狩猟境界を比較する。");
			}
			else {
				const uint8_t required = rpgProfile.beastClinicPlan == IsekaiSandboxBeastClinicPlan::FieldTreatment
					? 0x3u : rpgProfile.beastClinicPlan == IsekaiSandboxBeastClinicPlan::EarnTrust
					? 0x5u : rpgProfile.beastClinicPlan == IsekaiSandboxBeastClinicPlan::ReturnToDen
					? 0x15u : 0x9u;
				const int have = ((rpgProfile.beastClinicEvidenceMask & 0x1u) ? 1 : 0) +
					((rpgProfile.beastClinicEvidenceMask & 0x2u) ? 1 : 0) +
					((rpgProfile.beastClinicEvidenceMask & 0x4u) ? 1 : 0) +
					((rpgProfile.beastClinicEvidenceMask & 0x8u) ? 1 : 0) +
					((rpgProfile.beastClinicEvidenceMask & 0x10u) ? 1 : 0);
				const int need = ((required & 0x1u) ? 1 : 0) + ((required & 0x2u) ? 1 : 0) +
					((required & 0x4u) ? 1 : 0) + ((required & 0x8u) ? 1 : 0) +
					((required & 0x10u) ? 1 : 0);
				const bool ready = (rpgProfile.beastClinicEvidenceMask & required) == required;
				objective = ready
					? originHudText("处置步骤齐备；返回维莎交接病历。",
						"Field care is complete; return the chart to Vessa.",
						"現場処置が完了。ヴェッサへカルテを返す。")
					: rpgProfile.beastClinicPlan == IsekaiSandboxBeastClinicPlan::FieldTreatment
					? originHudText("先在西侧泉水取净水，再用 2 份草药治疗幼兽。",
						"Fetch clean west spring water, then spend 2 herbs treating the moonhorn.",
						"西の泉で清水を汲み、薬草2個で月角獣を治療する。")
					: rpgProfile.beastClinicPlan == IsekaiSandboxBeastClinicPlan::EarnTrust
					? originHudText("让幼兽跟随，并亲自带到东侧临时诊疗围栏。",
						"Earn the moonhorn's follow, then personally lead it to the east clinic pen.",
						"月角獣に同行を選ばせ、東の診療囲いへ連れて行く。")
					: rpgProfile.beastClinicPlan == IsekaiSandboxBeastClinicPlan::ReturnToDen
					? originHudText("先拆巢口套索，再折返领幼兽回到北侧巢穴。",
						"Clear the den snare first, return for the moonhorn, then guide it north home.",
						"先に巣の罠を切り、戻って月角獣を北の巣へ導く。")
					: originHudText("诊断幼兽后，去西南猎界与奥伦谈出通行条款。",
						"Diagnose the moonhorn, then take evidence southwest and bargain with Oren.",
						"月角獣を診断し、南西の境界でオレンと交渉する。");
				objective += " [" + std::to_string(have) + "/" + std::to_string(need) +
					" · " + std::to_string(rpgProfile.beastClinicSecondsRemaining) + "s]";
			}
			accent = { 0.30f, 0.88f, 0.68f, 1.0f };
			break;
		case IsekaiSandboxPlayerOriginKind::CampingGearTester:
			title = originHudText("转生麻烦 · 完美营地被占用", "REINCARNATION TROUBLE · CAMPSITE OCCUPIED", "転生の厄介事・野営地は使用中");
			objective = originHudText("去野林找巡林者：唯一干燥营地夹在巡逻路线和魔物兽径之间。",
				"Find the Wild Forest ranger: the only dry camp lies between a patrol and a monster trail.",
				"巡林者を訪ねる。唯一乾いた野営地が巡回路と魔獣道の間にある。");
			accent = { 0.34f, 0.80f, 0.68f, 1.0f };
			break;
		case IsekaiSandboxPlayerOriginKind::DojoSparringPartner:
			title = originHudText("转生麻烦 · 海报写着冠军", "REINCARNATION TROUBLE · THE POSTER SAYS CHAMPION", "転生の厄介事・ポスターには王者");
			objective = originHudText("去绿落镇守备边找教官：公开决斗已经贴出，你得应战、换人或改成训练。",
				"Find the Greenfall trainer: fight the posted duel, substitute, or turn it into militia training.",
				"守備教官を訪ね、公開決闘に応じる、代役を立てる、民兵訓練に変える。");
			accent = { 0.94f, 0.40f, 0.32f, 1.0f };
			break;
		case IsekaiSandboxPlayerOriginKind::RaidPartyLeader:
			title = originHudText("转生麻烦 · 队友看不见标记", "REINCARNATION TROUBLE · NO ONE SEES MARKERS", "転生の厄介事・印は誰にも見えない");
			objective = originHudText("去绿落镇找冒险者招募人：先招到真人，再学会不用提示圈处理威胁。",
				"Find the Greenfall recruiter: form a real party, then handle a threat without telegraph circles.",
				"冒険者勧誘人を訪ね、仲間を集め、予告円なしで脅威に対処する。");
			accent = { 0.46f, 0.62f, 0.96f, 1.0f };
			break;
		case IsekaiSandboxPlayerOriginKind::OverworkedCoordinator:
		default:
			title = originHudText("转生麻烦 · 所有委托都写着最急", "REINCARNATION TROUBLE · EVERYTHING IS URGENT", "転生の厄介事・全部が最優先");
			if (rpgProfile.coordinatorTriagePlan == IsekaiSandboxCoordinatorTriagePlan::WellFirst) {
				objective = originHudText("把红色优先章送到镇中心水井管理员手里。",
					"Deliver the red priority seal to the wellkeeper in the town center.",
					"赤い優先印を町中央の井戸番へ届ける。");
			}
			else if (rpgProfile.coordinatorTriagePlan == IsekaiSandboxCoordinatorTriagePlan::WatchFirst) {
				objective = originHudText("把红色优先章送到绿落镇北门守卫手里。",
					"Deliver the red priority seal to the Greenfall north gate guard.",
					"赤い優先印をグリーンフォール北門守衛へ届ける。");
			}
			else if (rpgProfile.coordinatorTriagePlan == IsekaiSandboxCoordinatorTriagePlan::MarketFirst) {
				objective = originHudText("把红色优先章送到粮食市场的商人手里。",
					"Deliver the red priority seal to the grain market merchant.",
					"赤い優先印を穀物市場の商人へ届ける。");
			}
			else if (rpgProfile.coordinatorTriagePlan == IsekaiSandboxCoordinatorTriagePlan::JointRound) {
				const int visited =
					((rpgProfile.coordinatorVisitedMask & 1u) ? 1 : 0) +
					((rpgProfile.coordinatorVisitedMask & 2u) ? 1 : 0) +
					((rpgProfile.coordinatorVisitedMask & 4u) ? 1 : 0);
				objective = originHudText("联合跑腿：在时限内把共同日程送到水井、北门和市场。",
					"Joint round: deliver the shared schedule to the well, north gate, and market before time expires.",
					"合同巡回：期限内に共同日程を井戸、北門、市場へ届ける。") +
					" [" + std::to_string(visited) + "/3]";
			}
			else {
				objective = originHudText("去找绿落镇仪式文员：三个团体都说你已经答应优先处理他们的委托。",
					"Find the Greenfall ritual clerk: three groups insist you already promised to handle them first.",
					"儀式書記を訪ねる。三団体が、自分の依頼を最優先すると約束したと言っている。");
			}
			break;
		}
		const float hudScale = vw < 1000.0f ? 1.45f : 1.90f;
		const float labelScale = hudScale * 0.72f;
		const float hudW = (std::min)(vw * 0.40f, 660.0f);
		const float hudH = 116.0f;
		const float hudX = vw - hudW - (vw < 1000.0f ? 18.0f : 26.0f);
		const float hudY = rightHudStackY;
		PushRect(rects, hudX + 6.0f, hudY + 7.0f, hudW, hudH, kPanelShadow);
		PushRect(rects, hudX, hudY, hudW, hudH, kPanel);
		PushRect(rects, hudX, hudY, 6.0f, hudH, accent);
		PushRect(rects, hudX + 18.0f, hudY + 18.0f, 54.0f, 54.0f,
			GameUiColor{ accent.r, accent.g, accent.b, 0.24f });
		PushTextCenteredInBox(rects, hudX + 18.0f, hudY + 18.0f, 54.0f, 54.0f, "!", hudScale * 1.35f, accent);
		PushText(rects, hudX + 88.0f, hudY + 15.0f,
			FitTextToWidth(title, hudW - 108.0f, hudScale), hudScale, accent);
		PushText(rects, hudX + 88.0f, hudY + 49.0f,
			FitTextToWidth(objective, hudW - 108.0f, labelScale), labelScale, kText);
		PushText(rects, hudX + 88.0f, hudY + 84.0f,
			originHudText("这不是强制路线；你的选择会改变联系人和后续机会。",
				"This is not a forced route; your choice changes contacts and later opportunities.",
				"強制ルートではない。選択は連絡先と後の機会を変える。"), labelScale, kMutedText);
		recordPersistentPanel(hudW, hudH);
		rightHudStackY = hudY + hudH + 14.0f;
	}
	else if (showStatusHud && (quest.visible || town.visible)) {
		const float hudW = (std::min)(vw * 0.60f, 620.0f);
		const float hudX = 26.0f;
		const float hudY = 26.0f;
		PushRect(rects, hudX, hudY, hudW, 86.0f, kPrompt);
		PushText(rects, hudX + 18.0f, hudY + 16.0f,
			FitTextToWidth(UpperAscii(runtimeText(quest.questName.empty() ? "GREENFALL" : quest.questName)), hudW - 36.0f, scale),
			scale,
			kText);
		PushText(rects, hudX + 18.0f, hudY + 48.0f,
			FitTextToWidth(UpperAscii(runtimeText(quest.feedbackText.empty() ? town.statusLine : quest.feedbackText)), hudW - 36.0f, scale),
			scale,
			kMutedText);
	}

	if (showTownStateHud) {
		const float stateScale = vw < 1000.0f ? 2.0f : 2.25f;
		const bool compact = vw < 1180.0f;
		const float stateW = compact ? (std::min)(vw * 0.88f, 560.0f) : (std::min)(vw * 0.34f, 520.0f);
		const float stateH = town.economyChanged && !town.rewardImpactLine.empty() ? 142.0f : 116.0f;
		const float stateX = compact ? 26.0f : vw - stateW - 26.0f;
		const float stateY = rightHudStackY;
		PushRect(rects, stateX, stateY, stateW, stateH, kPrompt);
		recordPersistentPanel(stateW, stateH);
		PushRect(rects, stateX, stateY, stateW, 4.0f, kPanelEdge);
		PushText(rects, stateX + 16.0f, stateY + 15.0f,
			FitTextToWidth(runtimeText("GREENFALL STATE"), stateW - 32.0f, stateScale),
			stateScale,
			kText);
		PushText(rects, stateX + 16.0f, stateY + 42.0f,
			FitTextToWidth(UpperAscii(runtimeText(town.statusLine)), stateW - 32.0f, stateScale),
			stateScale,
			town.economyChanged ? kWarnText : kMutedText);
		PushText(rects, stateX + 16.0f, stateY + 68.0f,
			FitTextToWidth(UpperAscii(townHerbStockText(town)), stateW - 32.0f, stateScale),
			stateScale,
			kMutedText);
		PushText(rects, stateX + 16.0f, stateY + 94.0f,
			FitTextToWidth(UpperAscii(townPressureText(town)), stateW - 32.0f, stateScale),
			stateScale,
			kMutedText);
		if (town.economyChanged && !town.rewardImpactLine.empty()) {
			PushText(rects, stateX + 16.0f, stateY + 120.0f,
				FitTextToWidth(UpperAscii(runtimeText(town.rewardImpactLine)), stateW - 32.0f, stateScale),
				stateScale,
			kWarnText);
		}
		rightHudStackY = stateY + stateH + 14.0f;
	}

	if (showLivingWorldHud) {
		const float livingScale = vw < 1000.0f ? 1.75f : 2.05f;
		const bool compact = vw < 1180.0f;
		const float panelW = compact ? (std::min)(vw * 0.88f, 620.0f) : (std::min)(vw * 0.34f, 540.0f);
		const float panelH = 142.0f;
		const float panelX = compact ? 26.0f : vw - panelW - 26.0f;
		const float baseY = rightHudStackY;
		PushRect(rects, panelX, baseY, panelW, panelH, kPrompt);
		PushRect(rects, panelX, baseY, panelW, 4.0f, kPanelEdge);
		PushText(rects, panelX + 16.0f, baseY + 14.0f,
			FitTextToWidth(UpperAscii(displayRuntimeText(livingWorld.title.empty() ? "LIVING WORLD" : livingWorld.title)), panelW - 32.0f, livingScale),
			livingScale,
			kText);
		const std::string livingTitle = displayRuntimeText(livingWorld.summaryTitle);
		std::string livingDescription = displayRuntimeText(livingWorld.summaryDescription);
		if (mLanguage != GameUiLanguage::English &&
			livingDescription == livingWorld.summaryDescription && !livingDescription.empty()) {
			livingDescription = runtimeText("THE WORLD CHANGED AND LOCAL PEOPLE ARE REACTING.");
		}
		const std::string summaryLine = !livingTitle.empty()
			? livingTitle + ": " + livingDescription
			: livingDescription;
		if (!summaryLine.empty()) {
			PushText(rects, panelX + 16.0f, baseY + 42.0f,
				FitTextToWidth(UpperAscii(displayRuntimeText(summaryLine)), panelW - 32.0f, livingScale),
				livingScale,
				kMutedText);
		}
		if (!livingWorld.npcReactionLines.empty()) {
			PushText(rects, panelX + 16.0f, baseY + 70.0f,
				FitTextToWidth(UpperAscii(displayRuntimeText(livingWorld.npcReactionLines.front())), panelW - 32.0f, livingScale),
				livingScale,
				kWarnText);
		}
		if (!livingWorld.factsLine.empty()) {
			PushText(rects, panelX + 16.0f, baseY + 96.0f,
				FitTextToWidth(UpperAscii(runtimeText("WORLD FACTS UPDATED")), panelW - 32.0f, livingScale),
				livingScale,
				kMutedText);
		}
		if (!livingWorld.reactionsLine.empty()) {
			PushText(rects, panelX + 16.0f, baseY + 120.0f,
				FitTextToWidth(UpperAscii(runtimeText("NEW NPC REACTIONS UNLOCKED")), panelW - 32.0f, livingScale),
				livingScale,
				kMutedText);
		}
	}

	if (focus.isekaiActive && !overworldLayer && combat.valid) {
		const bool minimalHud = mHudDensity == GameUiHudDensity::Minimal || vw < 1400.0f || vh < 800.0f;
		const float hudScale = vw < 1000.0f ? 2.0f : 2.5f;
		using Crossbow = decltype(combat.crossbow);
		const float chamberRowHeight = combat.crossbow == Crossbow::Hidden ? 0.f : 24.f;
		const float targetExtraHeight = CombatShieldHud::CardExtension(combat.targetShield) +
			(combat.targetArrowsSpent ? 27.0f : 0.0f);
		const auto drawShieldRow = [&](const CombatShieldHud::Readout& shield, float x, float y, float w,
			bool stowed, bool self, const std::string& key, const std::string& footer = {}) {
			if (!shield.Visible()) return;
			using Stance = CombatShieldHud::Stance;
			const auto gold = GameUiColor{ 0.89f, 0.73f, 0.43f, 1.0f };
			const auto accent = shield.stance == Stance::Broken ? kRangeBad :
				shield.stance == Stance::Raised ? gold : kMutedText;
			PushRpgIcon(rects, "shield", x, y + 1.0f, 22.0f, accent);
			const auto state = runtimeText(shield.stance == Stance::Broken ? "SHIELD BROKEN" :
				stowed ? "SHIELD STOWED" : shield.stance == Stance::Raised ? "SHIELD UP" : "SHIELD DOWN");
			PushTextCenteredInBox(rects, x + 26.0f, y, w - 26.0f, 24.0f,
				FitTextToWidth(state, w - 26.0f, hudScale), hudScale, accent);
			if (shield.hasDurability)
				PushBar(rects, x, y + 29.0f, w, 9.0f, shield.durability, 1.0f, gold, "", hudScale);
			if (!footer.empty())
				PushTextCenteredInBox(rects, x, y + 42.0f, w, 22.0f, FitTextToWidth(footer, w, hudScale), hudScale, gold);
			else if (shield.recentPlayerBlock)
				PushTextCenteredInBox(rects, x, y + 42.0f, w, 22.0f,
					runtimeText(self ? "GUARD SUCCESS" : "BLOCKED"), hudScale, gold);
			else if (self && !stowed && shield.stance != Stance::Broken) {
				const auto hint = key.empty() ? runtimeText("NO GUARD KEY") :
					runtimeText("HOLD TO GUARD") + " [" + key + "]";
				PushTextCenteredInBox(rects, x, y + 42.0f, w, 22.0f,
					FitTextToWidth(hint, w, hudScale), hudScale, kMutedText);
			}
		};
		const float panelW = minimalHud
			? (std::min)(vw * 0.36f, 440.0f)
			: (std::min)(vw * 0.28f, 440.0f);
		const bool showCombatStatusLine =
			!combat.playerAlive ||
			combat.recentStaminaEmptyValid ||
			combat.playerInvulnerable ||
			combat.playerRecentlyHit;
		const float playerBaseH = (minimalHud ? 104.0f : 150.0f) + chamberRowHeight +
			(showCombatStatusLine ? 26.0f : 0.0f) +
			(!minimalHud && combat.playerActionValid ? 42.0f : 0.0f);
		const bool separateQuiver=combat.playerArrowCapacity!=0 && !combat.playerShield.Visible();
		const float panelH = playerBaseH + CombatShieldHud::CardExtension(combat.playerShield) + (separateQuiver ? 28.f : 0.f);
		const float panelX = 26.0f;
		const float panelY = vh - panelH - 26.0f;
		if (combat.playerAlive && !combat.cloudbreakSpectating && !IsPanelOpen()) {
			// Reserve both transient status/action rows. A hit or the end of the
			// player's swing should not make a short follow-up window jump.
			const float transientH = (showCombatStatusLine ? 0.0f : 26.0f) +
				(!minimalHud && !combat.playerActionValid ? 42.0f : 0.0f);
			if (combat.castleRiftEnabled) {
				const bool hot=combat.castleRiftAiming;
				const auto pick=[&](const char* zh,const char* en,const char* ja) {
					return mLanguage==GameUiLanguage::English?en:mLanguage==GameUiLanguage::Japanese?ja:zh;
				};
				const GameUiColor amber{1.f,.75f,.34f,1.f};
				const float y=panelY-transientH-46.f;
				const float ready=hot?std::clamp(combat.castleRiftCharge,0.f,1.f):1.f;
				PushRect(rects,panelX,y,panelW,37.f,kPrompt);
				PushRect(rects,panelX,y+35.f,panelW*ready,2.f,amber);
				std::string label=hot?pick("松开 3  ·  释放星陨","Release 3  /  Starfall","3 を離す  ·  星落とし"):
					pick("[3]  星陨  ·  长按蓄力","[3]  Starfall  /  Hold to charge","[3]  星落とし  ·  長押しで溜め");
				if (hot) label+="  "+std::to_string(int(std::round(ready*100.f)))+"%";
				if (combat.castleRiftPassages) label+=std::string(pick("    缺口 ","    Gaps ","    突破口 "))+std::to_string(combat.castleRiftPassages);
				PushTextCentered(rects,panelX,y+8.f,panelW,FitTextToWidth(label,panelW-12.f,scale*.85f),scale*.85f,ready==1.f?amber:kMutedText);
				if (hot) {
					const float x=vw*.5f,cy=vh*.5f,s=std::clamp(vh/900.f,.8f,1.8f);
					for (float v : {-1.f,1.f}) {
						PushRect(rects,x+v*10*s-4*s,cy-s,8*s,2*s,kText);
						PushRect(rects,x-s,cy+v*10*s-4*s,2*s,8*s,kText);
					}
					PushRect(rects,x-2*s,cy-2*s,4*s,4*s,amber);
				}
			}
			PushHeartfireHud(rects, combat.heartfire, mLanguage, vw, vh);
			PushNiaFollowupHud(rects, combat, mLanguage, vw, vh, panelY - transientH - 14.0f);
		}
		if (!combat.cloudbreakSpectating) {
		PushRect(rects, panelX, panelY, panelW, panelH, kPrompt);
		recordPersistentPanel(panelW, panelH);
		PushRect(rects, panelX, panelY, panelW, 4.0f, kPanelEdge);
		const std::string hpLabel =
			runtimeText("HP") + " " + std::to_string(static_cast<int>(std::round(combat.playerHealth))) +
			" / " + std::to_string(static_cast<int>(std::round(combat.playerMaxHealth)));
		const std::string staminaLabel =
			runtimeText("STA") + " " + std::to_string(static_cast<int>(std::round(combat.playerStamina))) +
			" / " + std::to_string(static_cast<int>(std::round(combat.playerMaxStamina)));
		PushBar(rects, panelX + 16.0f, panelY + 18.0f, panelW - 32.0f, 28.0f,
			combat.playerHealth, combat.playerMaxHealth, kHealthBar, hpLabel, hudScale);
		PushBar(rects, panelX + 16.0f, panelY + 60.0f, panelW - 32.0f, 24.0f,
			combat.playerStamina, combat.playerMaxStamina, kStaminaBar, staminaLabel, hudScale);
		std::string weaponLine = runtimeText("WEAPON") + " " +
			(combat.weaponLabel.empty() ? runtimeText("SWORD") :
				combat.weaponFromLoadout ? runtimeText(combat.weaponLabel) : combat.weaponLabel);
		if (combat.rangedWeaponEquipped) {
			weaponLine += combat.playerArrowCapacity && combat.playerArrows == 0
				? "  " + runtimeText("OUT OF ARROWS") : combat.bowDrawing
				? "  " + runtimeText("RELEASE TO SHOOT") : combat.rangedCooldownRemaining > 0.04f
				? "  " + runtimeText("COOLDOWN") + " " + std::to_string(static_cast<int>(std::ceil(combat.rangedCooldownRemaining * 10.0f))) + "/10"
				: "  " + runtimeText("READY");
		}
		else if (!combat.weaponFromLoadout) {
			weaponLine += "  1/2";
		}
		if (!minimalHud) {
			PushText(rects, panelX + 16.0f, panelY + 96.0f,
				FitTextToWidth(UpperAscii(weaponLine), panelW - 32.0f, hudScale),
				hudScale,
				combat.rangedWeaponEquipped || combat.crossbow == Crossbow::Loaded ? kWarnText : kMutedText);
		}
		if (chamberRowHeight > 0.f) {
			const auto state = runtimeText(combat.crossbow == Crossbow::Loaded ? "BOLT LOADED" :
				combat.crossbow == Crossbow::Loading ? "LOADING BOLT" :
				combat.crossbow == Crossbow::NoBolts ? "NO BOLTS" : "HEAVY TO LOAD");
			const float y = panelY + (minimalHud ? 92.f : 120.f);
			const auto accent = combat.crossbow == Crossbow::Loaded ? kRangeGood : kWarnText;
			PushRpgIcon(rects,"bow",panelX+16.f,y,15.f,accent);
			const float room = panelW - 53.f;
			const float textScale = ScaleTextToBox(state, room, 19.f, hudScale);
			PushText(rects,panelX+37.f,y,FitTextToWidth(state,room,textScale),textScale,accent);
		}
		if (combat.bowDrawing) {
			const float x = vw * .5f, y = vh * .5f;
			const float gap = 6.f - std::clamp(combat.bowDrawCharge, 0.f, 1.f) * 3.f;
			PushRect(rects, x - gap - 4.f, y, 4.f, 1.5f, kWarnText);
			PushRect(rects, x + gap, y, 4.f, 1.5f, kWarnText);
			PushRect(rects, x, y - gap - 4.f, 1.5f, 4.f, kWarnText);
			PushRect(rects, x, y + gap, 1.5f, 4.f, kWarnText);
		}
		if (showCombatStatusLine) {
			const std::string statusText =
				!combat.playerAlive ? runtimeText("DEFEATED") :
				combat.recentStaminaEmptyValid ? runtimeText("NOT ENOUGH STAMINA") :
				combat.playerInvulnerable && combat.professionTechniqueActive &&
					combat.professionTechniqueIconKind == "shield"
					? combat.professionTechniqueName :
				combat.playerInvulnerable ? runtimeText("DODGE I-FRAME") :
				combat.playerRecentlyHit ? runtimeText("HIT!") : "";
			const GameUiColor statusColor =
				combat.playerInvulnerable && combat.playerAlive && !combat.recentStaminaEmptyValid
				? kRangeGood
				: kWarnText;
			PushTextCentered(rects, panelX, panelY + chamberRowHeight + (minimalHud ? 92.0f : 120.0f), panelW, statusText, hudScale, statusColor);
		}
		if (!minimalHud && combat.playerActionValid) {
			const float actionY = panelY + chamberRowHeight + (showCombatStatusLine ? 154.0f : 128.0f);
			std::string actionLine = combat.playerActionLabel.empty() ? runtimeText("ACTION") : combat.playerActionLabel;
			if (!combat.playerActionPhaseLabel.empty()) {
				actionLine += " - " + combat.playerActionPhaseLabel;
			}
			const GameUiColor actionColor =
				combat.playerInvulnerable ? kRangeGood :
				combat.playerAttackHitWindow ? kWarnText :
				kMutedText;
			PushText(rects, panelX + 16.0f, actionY,
				FitTextToWidth(UpperAscii(actionLine), panelW - 32.0f, hudScale),
				hudScale,
				actionColor);
			PushRect(rects, panelX + 16.0f, actionY + 25.0f, panelW - 32.0f, 12.0f, kBarBack);
			PushRect(rects, panelX + 18.0f, actionY + 27.0f,
				(panelW - 36.0f) * Clamp01(combat.playerActionProgress),
				8.0f,
				combat.playerInvulnerable ? kRangeGood :
				combat.playerAttackHitWindow ? kHitWindowBar :
				kActionBar);
		}

		std::string quiverLine;
		if (combat.playerArrowCapacity != 0) {
			quiverLine = runtimeText("QUIVER") + " " + std::to_string(combat.playerArrows) + "/" +
				std::to_string(combat.playerArrowCapacity);
			if (combat.playerArrows == 0 && !combat.playerSwordKey.empty())
				quiverLine += "  [" + combat.playerSwordKey + "] " + runtimeText("SWORD");
		}
		drawShieldRow(combat.playerShield, panelX + 16.0f, panelY + playerBaseH, panelW - 32.0f,
			combat.playerShieldStowed, true, combat.playerShieldKey, quiverLine);
		if (separateQuiver) PushTextCenteredInBox(rects,panelX+16.f,panelY+playerBaseH,panelW-32.f,24.f,
			quiverLine,hudScale,combat.playerArrows==0 ? kWarnText : kText);
		}
		if (combat.targetValid && combat.targetMaxHealth > 0.001f) {
			const float targetW = (std::min)(vw * 0.32f, 560.0f);
			const float targetH = (combat.playerAttackAction ? 118.0f : 78.0f) + targetExtraHeight;
			const float targetX = (vw - targetW) * 0.5f;
			const float targetY = 26.0f;
			PushRect(rects, targetX, targetY, targetW, targetH, kPrompt);
			recordPersistentPanel(targetW, targetH);
			PushRect(rects, targetX, targetY, targetW, 4.0f, kPanelEdge);
			const std::string targetName = combat.targetLabel.empty() ? runtimeText("ENEMY") : combat.targetLabel;
			const std::string targetLine =
				targetName + "  " +
				std::to_string(static_cast<int>(std::round(combat.targetHealth))) +
				" / " +
				std::to_string(static_cast<int>(std::round(combat.targetMaxHealth))) +
				(combat.targetLocked ? "  " + runtimeText("LOCK") : "");
			PushTextCentered(rects, targetX, targetY + 16.0f, targetW,
				FitTextToWidth(UpperAscii(targetLine), targetW - 36.0f, hudScale),
				hudScale,
				kText);
			PushBar(rects, targetX + 24.0f, targetY + 46.0f, targetW - 48.0f, 16.0f,
				combat.targetHealth, combat.targetMaxHealth, kEnemyBar, "", hudScale);
			drawShieldRow(combat.targetShield, targetX + 24.0f, targetY + 68.0f, targetW - 48.0f,
				false, false, {});
			if (combat.targetArrowsSpent) {
				const float y = targetY + 68.0f + CombatShieldHud::CardExtension(combat.targetShield);
				PushTextCenteredInBox(rects, targetX + 24.0f, y, targetW - 48.0f, 22.0f,
					FitTextToWidth(runtimeText("OUT OF ARROWS"), targetW - 48.0f, hudScale), hudScale, kWarnText);
			}
			if (combat.playerAttackAction) {
				const std::string rangeLine = runtimeText(combat.playerAttackTargetInRange
					? "TARGET IN RANGE"
					: "TARGET OUT OF RANGE");
				const GameUiColor rangeColor = combat.playerAttackTargetInRange ? kRangeGood : kRangeBad;
				PushRect(rects, targetX + 24.0f, targetY + 74.0f + targetExtraHeight, targetW - 48.0f, 26.0f, GameUiColor{ rangeColor.r, rangeColor.g, rangeColor.b, 0.22f });
				PushTextCentered(rects, targetX + 24.0f, targetY + 82.0f + targetExtraHeight, targetW - 48.0f,
					FitTextToWidth(UpperAscii(rangeLine), targetW - 64.0f, hudScale),
					hudScale,
					rangeColor);
			}
		}

		if (combat.enemyThreatValid) {
			const float threatW = (std::min)(vw * 0.28f, 440.0f);
			const float threatH = 68.0f;
			const float threatX = (vw - threatW) * 0.5f;
			const float threatY = combat.targetValid
				? (combat.playerAttackAction ? 152.0f : 112.0f) + targetExtraHeight : 34.0f;
			const GameUiColor threatEdge = combat.enemyThreatHitWindow
				? kRangeBad
				: combat.enemyThreatPlayerInRange
				? kWarnText
				: kMutedText;
			PushRect(rects, threatX, threatY, threatW, threatH, GameUiColor{ 0.07f, 0.06f, 0.045f, 0.80f });
			recordPersistentPanel(threatW, threatH);
			PushRect(rects, threatX, threatY, threatW, 4.0f, threatEdge);
			std::string threatLine = combat.enemyThreatActionLabel.empty() ? runtimeText("ENEMY ATTACK") : combat.enemyThreatActionLabel;
			if (!combat.enemyThreatLabel.empty()) {
				threatLine = combat.enemyThreatLabel + " - " + threatLine;
			}
			if (combat.enemyThreatHitWindow) {
				threatLine += " " + runtimeText("NOW");
			}
			else if (combat.enemyThreatPlayerInRange) {
				threatLine += " " + runtimeText("SOON");
			}
			PushTextCentered(rects, threatX, threatY + 14.0f, threatW,
				FitTextToWidth(UpperAscii(threatLine), threatW - 28.0f, hudScale),
				hudScale,
				threatEdge);
			PushRect(rects, threatX + 20.0f, threatY + 44.0f, threatW - 40.0f, 10.0f, kBarBack);
			PushRect(rects, threatX + 22.0f, threatY + 46.0f,
				(threatW - 44.0f) * Clamp01(combat.enemyThreatProgress),
				6.0f,
				threatEdge);
		}

		const bool showWorksLoss=combat.cloudbreakRouteStrip && !combat.cloudbreakWorksLoss.empty();
		const bool showLocalArrowStock=combat.cloudbreakRouteStrip &&
			combat.cloudbreakNearbyArrowReserve!=IsekaiCastleBattle::ArrowReserve::None;
		const float arrowPreferredScale=std::clamp(vh/480.f,1.9f,3.4f);
		const float arrowRowHeight=8.f*arrowPreferredScale+12.f;
		const float baseRouteHeight=combat.cloudbreakRouteStrip
			? 98.f + (combat.cloudbreakNoWayIn ? 23.f : 0.f) + (showWorksLoss ? 23.f : 0.f) + (showLocalArrowStock ? arrowRowHeight+4.f : 0.f) : 0.f;
		const float spectatorHeight=combat.cloudbreakSpectating ? 34.f : 0.f;
		const float siegeNameHeight=combat.siegeMapName.empty() ? 0.f : 32.f;
		const float forceBaseHeight=(combat.encounterAlliesValid ? 154.f : 108.f)+baseRouteHeight+spectatorHeight+siegeNameHeight;
		constexpr float wardRowHeight=44.f;
		const bool showWardReport=combat.cloudbreakRouteStrip && !combat.cloudbreakSpectating && combat.highridgeWardReport &&
			vw>=480.f && forceBaseHeight+wardRowHeight+40.f<=vh;
		const float wardExtra=showWardReport ? wardRowHeight : 0.f;
		constexpr float sortieRowHeight=26.f;
		const bool showSortieNotice=combat.cloudbreakRouteStrip && !combat.cloudbreakSpectating &&
			combat.highridgeCounterpush!=IsekaiCastleBattle::CounterpushNotice::None &&
			vw>=480.f && forceBaseHeight+wardExtra+sortieRowHeight+40.f<=vh;
		const float castleRouteHeight=baseRouteHeight+wardExtra+(showSortieNotice ? sortieRowHeight : 0.f);
		const float encounterForcePanelH=combat.encounterForcesValid && combat.encounterEnemiesCommitted>0
			? (combat.encounterAlliesValid ? 154.f : 108.f)+castleRouteHeight+spectatorHeight+siegeNameHeight : 0.f;
		if (encounterForcePanelH>0.f) {
			const float forceW = (std::min)((std::max)(vw * 0.36f,
				(combat.cloudbreakRouteStrip || combat.cloudbreakSpectating) ? (std::min)(vw*.48f,292.f) : 0.f),560.f);
			const float forceH = encounterForcePanelH;
			const float forceX = vw - forceW - 26.0f;
			const float forceTop = vh - forceH - 26.0f;
			const float forceY = forceTop + siegeNameHeight;
			const float forceScale = vw < 1000.0f ? 1.75f : 2.15f;
			PushRect(rects, forceX, forceTop, forceW, forceH, GameUiColor{ 0.055f, 0.065f, 0.065f, 0.86f });
			recordPersistentPanel(forceW, forceH);
			PushRect(rects, forceX, forceTop, forceW, 4.0f,
				combat.enemySurrenderOfferActive ? kWarnText : kPanelEdge);
			if (siegeNameHeight>0.f) {
				auto title=combat.siegeMapName;
				const float titleWidth=forceW-28.f;
				float titleScale=ScaleTextToWidth(title,titleWidth,forceScale,1.0f);
				if (!combat.siegePlayerLocation.empty() && !combat.cloudbreakSpectating) {
					auto located=title+" · "+combat.siegePlayerLocation;
					const float fitted=ScaleTextToWidth(located,titleWidth,forceScale,1.25f);
					if (TextWidth(located,fitted)<=titleWidth+.01f && TextHeight(located,fitted)<=26.f) {
						title=std::move(located);
						titleScale=fitted;
					}
				}
				PushTextCenteredInBox(rects,forceX+12.f,forceTop+5.f,forceW-24.f,26.f,title,titleScale,kWarnText);
			}
			if (combat.cloudbreakRouteStrip) {
				using IsekaiCastleBattle::RouteStatus;
				const auto loc=[&](const char* zh,const char* en,const char* ja) {
					return mLanguage==GameUiLanguage::English ? en : mLanguage==GameUiLanguage::Japanese ? ja : zh;
				};
				const std::array names{loc("正门","MAIN GATE","正門"),loc("西墙","WEST WALL","西壁"),
					loc("西梯","WEST LADDER","西の梯子"),loc("东梯","EAST LADDER","東の梯子")};
				const float cellW=(forceW-36.f)*.5f;
				const float textScale=vw<1000.f ? 1.50f : 1.73f;
				for (std::size_t i=0;i<names.size();++i) {
					const auto status=combat.cloudbreakRoutes[i];
					const char* label=loc("未知","UNKNOWN","不明");
					GameUiColor accent=kMutedText;
					switch (status) {
					case RouteStatus::Sealed: label=loc("封闭","SEALED","閉鎖"); break;
					case RouteStatus::Waiting: label=loc("待命","STANDING BY","待機中"); break;
					case RouteStatus::Working: label=loc("准备中","PREPARING","準備中"); accent=kWarnText; break;
					case RouteStatus::Open: label=loc("可通行","OPEN","通行可"); accent=kRangeGood; break;
					case RouteStatus::Busy: label=loc("占用中","IN USE","使用中"); accent=kWarnText; break;
					case RouteStatus::NeedsCrew: label=loc("等工兵","NEEDS CREW","工兵待ち"); accent=kWarnText; break;
					case RouteStatus::Blocked: label=loc("受阻","BLOCKED","通行不可"); accent=kRangeBad; break;
					case RouteStatus::Lost: label=loc("失效","LOST","使用不能"); accent=kRangeBad; break;
					default: break;
					}
					const float x=forceX+14.f+static_cast<float>(i%2)*(cellW+8.f);
					const float y=forceY+11.f+static_cast<float>(i/2)*43.f;
					const float titleScale=ScaleTextToWidth(names[i],cellW-17.f,textScale,1.15f);
					const float stateScale=ScaleTextToWidth(label,cellW-17.f,textScale,1.15f);
					PushRect(rects,x,y,cellW,39.f,kBarBack);
					PushRect(rects,x,y,3.f,39.f,accent);
					PushText(rects,x+9.f,y+4.f,names[i],titleScale,kText);
					PushText(rects,x+9.f,y+6.f+TextHeight(names[i],titleScale),label,stateScale,accent);
				}
				if (combat.cloudbreakNoWayIn)
					PushTextCentered(rects,forceX,forceY+98.f,forceW,
						loc("无可用进路","NO WAY IN","侵入路なし"),textScale,kWarnText);
				if (showWorksLoss) {
					const float noticeY=forceY+(combat.cloudbreakNoWayIn ? 121.f : 98.f);
					const char* label=combat.cloudbreakWorksLoss.c_str();
					PushTextCentered(rects,forceX,noticeY,forceW,label,
						ScaleTextToWidth(label,forceW-28.f,textScale,1.1f),kWarnText);
				}
				if (showWardReport) {
					using namespace IsekaiHighridgeWardFeedback;
					const float row=forceY+98.f+(combat.cloudbreakNoWayIn ? 23.f : 0.f)+(showWorksLoss ? 23.f : 0.f);
					const float left=forceX+14.f, width=forceW-28.f;
					const auto* title=Title(loc);
					PushRect(rects,left,row,width,wardRowHeight-4.f,kBarBack);
					PushTextCenteredInBox(rects,left,row+2.f,width,17.f,title,
						ScaleTextToWidth(title,width-18.f,textScale,1.0f),kMutedText);
					std::size_t count=0;
					for (const auto street:kStreets) if (combat.highridgeWardReport&Bit(street)) ++count;
					if (count) {
						const float slotWidth=(width-8.f)/static_cast<float>(count);
						float x=left+4.f;
						for (const auto street:kStreets) if (combat.highridgeWardReport&Bit(street)) {
							const auto* label=Name(street,loc);
							PushTextCenteredInBox(rects,x,row+20.f,slotWidth,17.f,label,
								ScaleTextToWidth(label,slotWidth-8.f,textScale,1.0f),kWarnText);
							x+=slotWidth;
						}
					}
				}
				if (showSortieNotice) {
					const auto* label=IsekaiCastleBattle::CounterpushNoticeText(combat.highridgeCounterpush,loc);
					const float row=forceY+98.f+(combat.cloudbreakNoWayIn ? 23.f : 0.f)+(showWorksLoss ? 23.f : 0.f)+wardExtra;
					const float left=forceX+14.f,width=forceW-28.f;
					PushRect(rects,left,row,width,sortieRowHeight-3.f,kBarBack);
					PushTextCenteredInBox(rects,left,row,width,sortieRowHeight-3.f,label,
						ScaleTextToWidth(label,width-16.f,textScale,1.0f),kText);
				}
				if (showLocalArrowStock) {
					const char* label=IsekaiCastleBattle::ArrowReserveName(combat.cloudbreakNearbyArrowReserve,loc);
					const bool empty=combat.cloudbreakNearbyArrowStock==0u;
					const std::string value=empty ? loc("已空", "EMPTY", "在庫なし") :
						std::to_string(combat.cloudbreakNearbyArrowStock)+loc(" 支", "", " 本");
					const float row=forceY+castleRouteHeight-arrowRowHeight;
					const float scale=ScaleTextToWidth(std::string(label)+"  "+value,forceW-52.f,arrowPreferredScale,1.75f);
					const auto accent=empty ? kWarnText : kText;
					const float y=row+(arrowRowHeight-TextHeight(value,scale))*.5f;
					PushRect(rects,forceX+14.f,row,forceW-28.f,arrowRowHeight,kBarBack);
					PushText(rects,forceX+23.f,y,label,scale,kText);
					PushText(rects,forceX+forceW-23.f-TextWidth(value,scale),y,value,scale,accent);
				}
			}
			if (combat.cloudbreakSpectating) {
				const char* status=mLanguage==GameUiLanguage::English ? "SPECTATING · BATTLE CONTINUES" :
					mLanguage==GameUiLanguage::Japanese ? "観戦中・戦闘続行" : "观战中 · 战斗仍在继续";
				PushTextCenteredInBox(rects,forceX+12.f,forceY+10.f,forceW-24.f,27.f,status,
					ScaleTextToWidth(status,forceW-28.f,forceScale,1.0f),kWarnText);
			}
			float rowY = forceY + 14.0f + castleRouteHeight + spectatorHeight;
			if (combat.encounterAlliesValid) {
				const float allyRatio = combat.encounterAlliesCommitted > 0
					? Clamp01(static_cast<float>(combat.encounterAlliesAlive) /
						static_cast<float>(combat.encounterAlliesCommitted))
					: 0.0f;
				const GameUiColor allyColor = allyRatio > 0.66f
					? kRangeGood
					: allyRatio > 0.33f ? kWarnText : kRangeBad;
				const std::string allyLine =
					(combat.encounterAlliesLabel.empty() ? std::string("ALLIES") : combat.encounterAlliesLabel) +
					"  " + std::to_string(combat.encounterAlliesAlive) +
					" / " + std::to_string(combat.encounterAlliesCommitted);
				PushText(rects, forceX + 16.0f, rowY,
					FitTextToWidth(UpperAscii(allyLine), forceW - 32.0f, forceScale),
					forceScale,
					allyColor);
				PushRect(rects, forceX + 16.0f, rowY + 24.0f, forceW - 32.0f, 10.0f, kBarBack);
				PushRect(rects, forceX + 18.0f, rowY + 26.0f,
					(forceW - 36.0f) * allyRatio, 6.0f, allyColor);
				rowY += 46.0f;
			}
			const std::string enemyLine =
				(combat.encounterEnemiesLabel.empty() ? std::string("ENEMY FORCE") : combat.encounterEnemiesLabel) +
				"  " + std::to_string(combat.encounterEnemiesAlive) +
				" / " + std::to_string(combat.encounterEnemiesCommitted);
			PushText(rects, forceX + 16.0f, rowY,
				FitTextToWidth(UpperAscii(enemyLine), forceW - 32.0f, forceScale),
				forceScale,
				kWarnText);
			PushRect(rects, forceX + 16.0f, rowY + 24.0f, forceW - 32.0f, 10.0f, kBarBack);
			PushRect(rects, forceX + 18.0f, rowY + 26.0f,
				(forceW - 36.0f) * Clamp01(
					static_cast<float>(combat.encounterEnemiesAlive) /
					static_cast<float>((std::max)(1, combat.encounterEnemiesCommitted))),
				6.0f,
				kEnemyBar);
			rowY += 46.0f;
			if (combat.enemySurrenderOfferActive && !combat.enemySurrenderPrompt.empty()) {
				const std::string surrenderPrompt = UpperAscii(combat.enemySurrenderPrompt);
				const float surrenderPromptScale = ScaleTextToWidth(
					surrenderPrompt,
					forceW - 32.0f,
					forceScale,
					0.85f);
				PushTextCentered(rects, forceX, rowY, forceW,
					surrenderPrompt,
					surrenderPromptScale,
					kWarnText);
				PushRect(rects, forceX + 16.0f, rowY + 25.0f, forceW - 32.0f, 9.0f, kBarBack);
				PushRect(rects, forceX + 18.0f, rowY + 27.0f,
					(forceW - 36.0f) * Clamp01(combat.enemySurrenderDecisionProgress),
					2.0f,
					kWarnText);
				PushRect(rects, forceX + 18.0f, rowY + 31.0f,
					(forceW - 36.0f) * Clamp01(combat.enemySurrenderAcceptProgress),
					3.0f,
					kRangeGood);
			}
			else if (combat.withdrawalAvailable && !combat.withdrawalPrompt.empty()) {
				const GameUiColor withdrawalColor = combat.withdrawalHoldProgress > 0.001f
					? kWarnText
					: kMutedText;
				PushTextCentered(rects, forceX, rowY, forceW,
					FitTextToWidth(UpperAscii(combat.withdrawalPrompt), forceW - 32.0f, forceScale),
					forceScale,
					withdrawalColor);
				PushRect(rects, forceX + 16.0f, rowY + 25.0f, forceW - 32.0f, 9.0f, kBarBack);
				PushRect(rects, forceX + 18.0f, rowY + 27.0f,
					(forceW - 36.0f) * Clamp01(combat.withdrawalHoldProgress),
					5.0f,
					kWarnText);
			}
		}

		if (combat.arcanePrimerSpellVisible) {
			const float spellW = (std::min)(vw * 0.42f, 600.0f);
			const float spellH = combat.arcanePrimerPracticalActive ? 178.0f : 122.0f;
			const float spellX = vw - spellW - 26.0f;
			const float forceH = encounterForcePanelH;
			const float spellY = vh - spellH - 26.0f -
				(forceH > 0.0f ? forceH + 14.0f : 0.0f);
			const GameUiColor spellAccent = combat.arcanePrimerStrain >= 82.0f
				? GameUiColor{ 0.98f, 0.34f, 0.66f, 1.0f }
				: combat.arcanePrimerSpellReady
				? GameUiColor{ 0.34f, 0.84f, 0.96f, 1.0f }
				: GameUiColor{ 0.66f, 0.46f, 0.94f, 1.0f };
			const float spellScale = vw < 1000.0f ? 1.65f : 2.02f;
			PushRect(rects, spellX, spellY, spellW, spellH,
				GameUiColor{ 0.055f, 0.045f, 0.080f, 0.91f });
			recordPersistentPanel(spellW, spellH);
			PushRect(rects, spellX, spellY, spellW, 4.0f, spellAccent);
			PushRpgIcon(rects, "spell", spellX + 14.0f, spellY + 14.0f, 62.0f, spellAccent);
			const float textX = spellX + 90.0f;
			const float textW = spellW - 106.0f;
			const std::string spellHeader = combat.arcanePrimerSpellName +
				"  [" + combat.arcanePrimerBinding + "]  " + combat.arcanePrimerContract;
			PushText(rects, textX, spellY + 14.0f,
				FitTextToWidth(UpperAscii(spellHeader), textW, spellScale), spellScale, kText);
			PushText(rects, textX, spellY + 42.0f,
				FitTextToWidth(UpperAscii(combat.arcanePrimerStatus), textW, spellScale),
				spellScale, spellAccent);
			const float cooldownProgress = combat.arcanePrimerCooldownRemaining > 0.001f &&
				combat.arcanePrimerCooldownDuration > 0.001f
				? 1.0f - combat.arcanePrimerCooldownRemaining / combat.arcanePrimerCooldownDuration : 1.0f;
			PushRect(rects, spellX + 14.0f, spellY + 78.0f, spellW - 28.0f, 10.0f, kBarBack);
			PushRect(rects, spellX + 16.0f, spellY + 80.0f,
				(spellW - 32.0f) * Clamp01(cooldownProgress), 6.0f, spellAccent);
			PushRect(rects, spellX + 14.0f, spellY + 96.0f, spellW - 28.0f, 12.0f, kBarBack);
			PushRect(rects, spellX + 16.0f, spellY + 98.0f,
				(spellW - 32.0f) * Clamp01(combat.arcanePrimerStrain / 100.0f), 8.0f,
				combat.arcanePrimerStrain >= 82.0f ? kRangeBad : GameUiColor{ 0.70f, 0.44f, 0.94f, 1.0f });
			PushText(rects, spellX + 20.0f, spellY + 96.0f,
				runtimeText("STRAIN") + " " + std::to_string(static_cast<int>(std::round(combat.arcanePrimerStrain))) + " / 100",
				spellScale * 0.70f, kText);
			if (combat.arcanePrimerPracticalActive) {
				const std::vector<std::string> objectiveLines = WrapTextToWidth(
					combat.arcanePrimerObjective, spellW - 28.0f, spellScale * 0.76f, 2);
				for (size_t line = 0; line < objectiveLines.size(); ++line) {
					PushText(rects, spellX + 14.0f, spellY + 124.0f + static_cast<float>(line) * 19.0f,
						objectiveLines[line], spellScale * 0.76f, kMutedText);
				}
			}
		}

		if (combat.professionTechniqueVisible) {
			const float techniqueW = (std::min)(vw * 0.42f, 600.0f);
			const float techniqueH = minimalHud ? 158.0f : 178.0f;
			const float techniqueX = vw - techniqueW - 26.0f;
			const float forceH = encounterForcePanelH;
			const float arcaneH = combat.arcanePrimerSpellVisible
				? (combat.arcanePrimerPracticalActive ? 178.0f : 122.0f) : 0.0f;
			const float techniqueY = vh - techniqueH - 26.0f -
				(forceH > 0.0f ? forceH + 14.0f : 0.0f) -
				(arcaneH > 0.0f ? arcaneH + 14.0f : 0.0f);
			const GameUiColor techniqueAccent = combat.professionTechniqueActive
				? kRangeGood
				: combat.professionTechniqueReady
				? GameUiColor{ 0.30f, 0.78f, 1.0f, 1.0f }
				: kWarnText;
			PushRect(rects, techniqueX, techniqueY, techniqueW, techniqueH,
				GameUiColor{ 0.045f, 0.060f, 0.070f, 0.90f });
			recordPersistentPanel(techniqueW, techniqueH);
			PushRect(rects, techniqueX, techniqueY, techniqueW, 4.0f, techniqueAccent);
			PushRpgIcon(rects, combat.professionTechniqueIconKind,
				techniqueX + 14.0f, techniqueY + 15.0f, 66.0f, techniqueAccent);
			const float techniqueTextX = techniqueX + 94.0f;
			const float techniqueTextW = techniqueW - 110.0f;
			const float techniqueScale = vw < 1000.0f ? 1.65f : 2.05f;
			const std::string techniqueHeader =
				combat.professionTechniqueName + "  [" + combat.professionTechniqueBinding + "]";
			PushText(rects, techniqueTextX, techniqueY + 15.0f,
				FitTextToWidth(UpperAscii(techniqueHeader), techniqueTextW, techniqueScale),
				techniqueScale, kText);
			PushText(rects, techniqueTextX, techniqueY + 42.0f,
				FitTextToWidth(UpperAscii(combat.professionTechniqueStatus), techniqueTextW, techniqueScale),
				techniqueScale, techniqueAccent);
			PushText(rects, techniqueTextX, techniqueY + 68.0f,
				UpperAscii(combat.professionTechniqueCondition),
				ScaleTextToWidth(UpperAscii(combat.professionTechniqueCondition), techniqueTextW, techniqueScale, 0.72f),
				kMutedText);
			PushText(rects, techniqueX + 14.0f, techniqueY + 94.0f,
				UpperAscii(combat.professionTechniqueCost),
				ScaleTextToWidth(UpperAscii(combat.professionTechniqueCost), techniqueW - 28.0f, techniqueScale, 0.72f),
				kMutedText);
			std::string techniqueContext;
			if (!combat.professionTechniqueTargetLabel.empty()) {
				techniqueContext = combat.professionTechniqueTargetLabel + "  " +
					std::to_string(static_cast<int>(std::round(combat.professionTechniqueTargetDistance))) + " M";
			}
			else if (combat.professionTechniqueIconKind == "herb") {
				techniqueContext = runtimeText("HERBS") + "  " +
					std::to_string(combat.professionTechniqueHerbCount);
			}
			if (!techniqueContext.empty()) {
				PushText(rects, techniqueX + 14.0f, techniqueY + 120.0f,
					UpperAscii(techniqueContext),
					ScaleTextToWidth(UpperAscii(techniqueContext), techniqueW - 28.0f, techniqueScale, 0.72f),
					techniqueAccent);
			}
			const float techniqueProgress = combat.professionTechniqueActive &&
				combat.professionTechniqueActiveDuration > 0.001f
				? 1.0f - combat.professionTechniqueActiveRemaining /
					combat.professionTechniqueActiveDuration
				: combat.professionTechniqueCooldownRemaining > 0.001f &&
					combat.professionTechniqueCooldownDuration > 0.001f
				? 1.0f - combat.professionTechniqueCooldownRemaining /
					combat.professionTechniqueCooldownDuration
				: 1.0f;
			PushRect(rects, techniqueX + 14.0f, techniqueY + techniqueH - 12.0f,
				techniqueW - 28.0f, 7.0f, kBarBack);
			PushRect(rects, techniqueX + 16.0f, techniqueY + techniqueH - 10.0f,
				(techniqueW - 32.0f) * Clamp01(techniqueProgress), 3.0f, techniqueAccent);
		}

		if (combat.recentDamageValid && combat.recentDamageAge < 1.40f) {
			const float feedbackW = (std::min)(vw * 0.22f, 360.0f);
			const float feedbackH = 58.0f;
			const float feedbackX = vw - feedbackW - 28.0f;
			const float feedbackY = combat.targetValid ? 112.0f : 42.0f;
			const float fade = Clamp01(1.0f - combat.recentDamageAge / 1.40f);
			const GameUiColor feedbackColor = combat.recentDeath
				? GameUiColor{ 0.55f, 0.16f, 0.12f, 0.78f * fade }
				: GameUiColor{ 0.08f, 0.10f, 0.10f, 0.74f * fade };
			PushRect(rects, feedbackX, feedbackY, feedbackW, feedbackH, feedbackColor);
			recordPersistentPanel(feedbackW, feedbackH);
			PushRect(rects, feedbackX, feedbackY, feedbackW, 4.0f, combat.recentDeath ? kWarnText : kPanelEdge);
			const std::string feedbackText = combat.recentDeath
				? runtimeText("ENEMY DEFEATED")
				: (runtimeText(combat.recentDamageFromAlly ? "ALLY HIT" : combat.recentDamageFromPlayer ? "PLAYER HIT" : "HIT") +
					" " + std::to_string(static_cast<int>(std::round(combat.recentDamage))));
			PushTextCentered(rects, feedbackX, feedbackY + 18.0f, feedbackW,
				FitTextToWidth(UpperAscii(feedbackText), feedbackW - 24.0f, hudScale),
				hudScale,
				combat.recentDeath ? kWarnText : kText);
		}
	}
	if (showWorldFeedbackToast) {
		const auto& feedbackText=campaignOutcome ? campaignOutcome->text : mWorldFeedbackText;
		const auto& feedbackColor=campaignOutcome ? campaignOutcome->color : mWorldFeedbackColor;
		// Consequence copy is intentionally a little wider than ordinary prompts.
		// CJK punctuation must not be orphaned onto a second line when the sentence
		// only barely exceeds the former 900 logical-pixel cap.
		const float feedbackW = (std::min)(vw * 0.84f, 980.0f);
		const std::vector<std::string> feedbackLines = WrapTextToWidth(
			UpperAscii(displayRuntimeText(feedbackText)), feedbackW - 28.0f, scale, 4u);
		const float feedbackLineH = 8.0f * scale;
		const float feedbackLineGap = 6.0f;
		const float feedbackTextH = feedbackLines.empty()
			? feedbackLineH
			: feedbackLineH * static_cast<float>(feedbackLines.size()) +
				feedbackLineGap * static_cast<float>(feedbackLines.size() - 1u);
		const float feedbackH = (std::max)(58.0f, feedbackTextH + 24.0f);
		const float feedbackX = (vw - feedbackW) * 0.5f;
		const bool localSceneHud = focus.isekaiActive && focus.currentLayer != "OverworldMap";
		const float bottomInset = focus.focusValid && focus.roamingEncounter
			? 250.0f
			: (localSceneHud ? 132.0f : 220.0f);
		const float feedbackY = vh - feedbackH - bottomInset;
		PushRect(rects, feedbackX, feedbackY, feedbackW, feedbackH, kPrompt);
		recordPersistentPanel(feedbackW, feedbackH);
		PushRect(rects, feedbackX, feedbackY, feedbackW, 4.0f, feedbackColor);
		float feedbackTextY = feedbackY + (feedbackH - feedbackTextH) * 0.5f;
		for (const std::string& line : feedbackLines) {
			PushTextCentered(rects, feedbackX, feedbackTextY, feedbackW,
				line, scale, feedbackColor);
			feedbackTextY += feedbackLineH + feedbackLineGap;
		}
	}
	if (showCloudbreakDeployment) {
		// Stage progress is a readout, not a UI timer or simulated percentage.
		const auto tr = [&](const char* zh, const char* en, const char* ja) -> std::string {
			return mLanguage == GameUiLanguage::English ? en : mLanguage == GameUiLanguage::Japanese ? ja : zh;
		};
		const float w = (std::min)(vw*.62f, 515.f);
		const float u = (std::min)({1.f,w/400.f,vh/420.f});
		const float x = (vw-w)*.5f, y = vh*.055f;
		const bool haveDetail = !combat.cloudbreakDeploymentDetail.empty();
		const bool haveCancelKey = !combat.cloudbreakDeploymentCancelKey.empty();
		const float h = (64.f + (haveDetail ? 25.f : 0.f) + (haveCancelKey ? 24.f : 0.f))*u;
		PushRect(rects,x+4.f*u,y+5.f*u,w,h,kPanelShadow);
		PushRect(rects,x,y,w,h,kPrompt);
		PushRect(rects,x,y,w,2.5f*u,kWarnText);
		const auto title=combat.siegeMapName.empty() ? tr("集结部队","Mustering troops","部隊集結") :
			combat.siegeMapName+tr(" · 集结部队"," · Mustering troops","・部隊集結");
		PushTextCenteredInBox(rects,x+12.f*u,y+8.f*u,w-24.f*u,25.f*u,title,
			ScaleTextToWidth(title,w-24.f*u,2.02f*u,1.35f*u),kWarnText);
		const std::string count = combat.cloudbreakDeploymentTotal > 0
			? tr("已确认 ", "Confirmed ", "確認済み ") +
				std::to_string(combat.cloudbreakDeploymentCleared) + " / " + std::to_string(combat.cloudbreakDeploymentTotal)
			: tr("等待核验人数", "Waiting for roster checks", "兵員確認待ち");
		PushTextCenteredInBox(rects,x+12.f*u,y+35.f*u,w-24.f*u,24.f*u,count,2.04f*u,kText);
		float lineY = y+60.f*u;
		if (haveDetail) {
			PushTextCenteredInBox(rects,x+12.f*u,lineY,w-24.f*u,23.f*u,
				combat.cloudbreakDeploymentDetail,1.65f*u,kMutedText);
			lineY += 25.f*u;
		}
		if (haveCancelKey) {
			const auto cancel = "["+combat.cloudbreakDeploymentCancelKey+"] "+
				tr("取消并返回入口", "Cancel and return", "中止して入口に戻る");
			PushTextCenteredInBox(rects,x+12.f*u,lineY,w-24.f*u,23.f*u,cancel,1.61f*u,kMutedText);
		}
	}
	if (!IsPanelOpen()) {
		data.persistentPanelCoverage = persistentPanelArea / (vw * vh);
		data.persistentPanelCoverageWithinBudget =
			data.persistentPanelCoverage <= data.persistentPanelCoverageBudget + 0.0001f;
	}
	return data;
}

bool GameUiRenderer::Init() {
	if (mRootSignature) {
		return true;
	}
	mRootSignature = CreateGameUiRootSignature();
	return mRootSignature != nullptr;
}

void GameUiRenderer::Shutdown() {
	ReleasePipelineState();
	for (VertexUploadFrame& frame : mVertexFrames) {
		if (frame.resource && frame.mapped) {
			frame.resource->Unmap(0, nullptr);
			frame.mapped = nullptr;
		}
		DeferredReleaseAndNull(frame.resource, "GameUI.VertexUpload.Shutdown");
	}
	mVertexFrames.clear();
	for (FontAtlasFrame& frame : mFontAtlasFrames) {
		DeferredReleaseAndNull(frame.texture, "GameUI.FontAtlasTexture.Shutdown");
		DeferredReleaseAndNull(frame.itemTexture, "GameUI.ItemAtlasTexture.Shutdown");
		DeferredReleaseAndNull(frame.srvHeap, "GameUI.FontAtlasSrvHeap.Shutdown");
	}
	mFontAtlasFrames.clear();
	DeferredReleaseAndNull(mCampaignAtlasTexture, "GameUI.CampaignAtlasTexture.Shutdown");
	mCampaignAtlasLoadFailed = false;
	DeferredReleaseAndNull(mRootSignature, "GameUI.RootSignature");
	mActiveFrameIndex = 0;
}

void GameUiRenderer::ReleasePipelineState() {
	DeferredReleaseAndNull(mPso, "GameUI.PSO");
	mPsoColorFormat = DXGI_FORMAT_UNKNOWN;
}

bool GameUiRenderer::EnsurePipelineState(DXGI_FORMAT colorFormat) {
	if (mPso && mPsoColorFormat == colorFormat) {
		return true;
	}
	ReleasePipelineState();
	GPUProgram* program = GPUProgram::GetGPUProgram(L"Res/game_ui_vs.hlsl", L"Res/game_ui_ps.hlsl");
	if (!program) {
		return false;
	}
	mPso = CreateGameUiPso(mRootSignature, program, colorFormat);
	mPsoColorFormat = colorFormat;
	return mPso != nullptr;
}

bool GameUiRenderer::EnsureFrameSlots(size_t frameCount) {
	frameCount = (std::max)(static_cast<size_t>(1), frameCount);
	if (mVertexFrames.size() == frameCount && mFontAtlasFrames.size() == frameCount) return true;
	for (VertexUploadFrame& frame : mVertexFrames) {
		if (frame.resource && frame.mapped) {
			frame.resource->Unmap(0, nullptr);
			frame.mapped = nullptr;
		}
		DeferredReleaseAndNull(frame.resource, "GameUI.VertexUpload.FrameCountChange");
	}
	for (FontAtlasFrame& frame : mFontAtlasFrames) {
		DeferredReleaseAndNull(frame.texture, "GameUI.FontAtlasTexture.FrameCountChange");
		DeferredReleaseAndNull(frame.itemTexture, "GameUI.ItemAtlasTexture.FrameCountChange");
		DeferredReleaseAndNull(frame.srvHeap, "GameUI.FontAtlasSrvHeap.FrameCountChange");
	}
	mVertexFrames.clear();
	mFontAtlasFrames.clear();
	mVertexFrames.resize(frameCount);
	mFontAtlasFrames.resize(frameCount);
	for (FontAtlasFrame& frame : mFontAtlasFrames) {
		frame.srvHeap = CreateDescriptorHeap(
			3,
			D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
			GpuResourceOwnerKind::FeatureOwned,
			"GameUI.FontAtlasSrvHeap",
			L"Game UI Font Atlas SRV Heap");
		if (!frame.srvHeap) return false;
	}
	return true;
}

bool GameUiRenderer::EnsureVertexBuffer(size_t frameIndex, size_t vertexCount) {
	if (vertexCount == 0) {
		return true;
	}
	if (frameIndex >= mVertexFrames.size()) return false;
	VertexUploadFrame& frame = mVertexFrames[frameIndex];
	if (vertexCount <= frame.capacity && frame.resource && frame.mapped) {
		return true;
	}
	ID3D12Device* device = GetDirect3DDevice();
	if (!device) {
		return false;
	}
	const size_t newCapacity = (std::max)(vertexCount, (std::max)(frame.capacity * 2, static_cast<size_t>(4096)));
	const UINT64 byteSize = static_cast<UINT64>(newCapacity * sizeof(Vertex));
	D3D12_HEAP_PROPERTIES heap = InitD3D12HeapProperties(D3D12_HEAP_TYPE_UPLOAD);
	D3D12_RESOURCE_DESC desc = MakeBufferDesc(byteSize);
	ID3D12Resource* newBuffer = nullptr;
	const HRESULT hr = device->CreateCommittedResource(
		&heap,
		D3D12_HEAP_FLAG_NONE,
		&desc,
		D3D12_RESOURCE_STATE_GENERIC_READ,
		nullptr,
		IID_PPV_ARGS(&newBuffer));
	if (FAILED(hr)) {
		printf("[GameUI] Vertex upload buffer create failed bytes=%llu hr=0x%08X\n",
			static_cast<unsigned long long>(byteSize),
			static_cast<unsigned int>(hr));
		return false;
	}
	D3D12_RANGE readRange = { 0, 0 };
	void* newMapped = nullptr;
	if (FAILED(newBuffer->Map(0, &readRange, &newMapped)) || !newMapped) {
		printf("[GameUI] Vertex upload buffer map failed bytes=%llu\n", static_cast<unsigned long long>(byteSize));
		newBuffer->Release();
		return false;
	}
	if (frame.resource && frame.mapped) {
		frame.resource->Unmap(0, nullptr);
		frame.mapped = nullptr;
	}
	DeferredReleaseAndNull(frame.resource, "GameUI.VertexUpload.Grow");
	frame.resource = newBuffer;
	frame.mapped = newMapped;
	frame.capacity = newCapacity;
	frame.bytes = static_cast<size_t>(byteSize);
	RegisterGpuResource(
		frame.resource,
		GpuResourceCategory::UploadBuffer,
		GpuResourceOwnerKind::FeatureOwned,
		byteSize,
		"GameUI.VertexUpload");
	return true;
}

bool GameUiRenderer::EnsureUiAtlases(ID3D12GraphicsCommandList* commandList, size_t frameIndex) {
	if (!commandList || frameIndex >= mFontAtlasFrames.size()) return false;
	FontAtlasFrame& frame = mFontAtlasFrames[frameIndex];
	if (!frame.srvHeap) return false;
	GameUiFontAtlas& atlas = GetGameUiFontAtlas();
	ID3D12Device* device = GetDirect3DDevice();
	if (!device) return false;
	const UINT descriptorSize = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	if (!frame.texture || frame.version != atlas.Version()) {
		ImageData image = {};
		image.mDXGI_FORMAT = DXGI_FORMAT_R8G8B8A8_UNORM;
		image.mImageWidth = kGameUiFontAtlasSize;
		image.mImageHeight = kGameUiFontAtlasSize;
		image.mBPP = 32;
		image.mBPR = kGameUiFontAtlasSize * 4;
		image.mPixelData = const_cast<BYTE*>(atlas.Pixels().data());
		image.mPixelDataLen = static_cast<int>(atlas.Pixels().size());
		DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
		ID3D12Resource* texture = CreateTexture2DFromImageData(commandList, &image, format);
		if (!texture) {
			printf("[GameUI] Font atlas upload failed version=%llu\n",
				static_cast<unsigned long long>(atlas.Version()));
			return false;
		}
		texture->SetName(L"Game UI Font Atlas");
		D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
		srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srv.Format = format;
		srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srv.Texture2D.MostDetailedMip = 0;
		srv.Texture2D.MipLevels = 1;
		srv.Texture2D.ResourceMinLODClamp = 0.0f;
		device->CreateShaderResourceView(texture, &srv, frame.srvHeap->GetCPUDescriptorHandleForHeapStart());
		DeferredReleaseAndNull(frame.texture, "GameUI.FontAtlasTexture.Refresh");
		frame.texture = texture;
		frame.version = atlas.Version();
	}
	if (!frame.itemTexture || frame.itemVersion != GetIsekaiItemThumbnailAtlasVersion()) {
		const std::vector<uint8_t>& itemPixels = GetIsekaiItemThumbnailAtlasPixels();
		ImageData image = {};
		image.mDXGI_FORMAT = DXGI_FORMAT_R8G8B8A8_UNORM;
		image.mImageWidth = GetIsekaiItemThumbnailAtlasWidth();
		image.mImageHeight = GetIsekaiItemThumbnailAtlasHeight();
		image.mBPP = 32;
		image.mBPR = image.mImageWidth * 4;
		image.mPixelData = const_cast<BYTE*>(itemPixels.data());
		image.mPixelDataLen = static_cast<int>(itemPixels.size());
		DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
		ID3D12Resource* texture = CreateTexture2DFromImageData(commandList, &image, format);
		if (!texture) {
			printf("[GameUI] Item atlas upload failed version=%llu models=%zu\n",
				static_cast<unsigned long long>(GetIsekaiItemThumbnailAtlasVersion()),
				GetIsekaiItemVisualDefinitionCount());
			return false;
		}
		texture->SetName(L"Game UI Item Thumbnail Atlas");
		D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
		srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
		srv.Format = format;
		srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
		srv.Texture2D.MostDetailedMip = 0;
		srv.Texture2D.MipLevels = 1;
		srv.Texture2D.ResourceMinLODClamp = 0.0f;
		D3D12_CPU_DESCRIPTOR_HANDLE itemHandle = frame.srvHeap->GetCPUDescriptorHandleForHeapStart();
		itemHandle.ptr += descriptorSize;
		device->CreateShaderResourceView(texture, &srv, itemHandle);
		DeferredReleaseAndNull(frame.itemTexture, "GameUI.ItemAtlasTexture.Refresh");
		frame.itemTexture = texture;
		frame.itemVersion = GetIsekaiItemThumbnailAtlasVersion();
		printf("[GameUI] Item atlas uploaded models=%zu version=%llu.\n",
			GetIsekaiItemVisualDefinitionCount(),
			static_cast<unsigned long long>(frame.itemVersion));
	}
	return true;
}

bool GameUiRenderer::EnsureCampaignAtlas(ID3D12GraphicsCommandList* commandList, size_t frameIndex) {
	auto& frame = mFontAtlasFrames[frameIndex];
	if (frame.campaignBound) return true;
	if (mCampaignAtlasLoadFailed) return false;
	auto* device = GetDirect3DDevice();
	if (!device) return false;
	if (!mCampaignAtlasTexture) {
		DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
		mCampaignAtlasTexture = CreateTexture2D(commandList, IsekaiTerava::PaintPath, format);
		if (!mCampaignAtlasTexture) {
			mCampaignAtlasLoadFailed = true;
			return false;
		}
		mCampaignAtlasTexture->SetName(L"Terava Strategic Surface UV Paint");
		std::printf("[TeravaAtlas] native surface texture loaded.\n");
	}
	D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
	srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
	srv.Format = mCampaignAtlasTexture->GetDesc().Format;
	srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srv.Texture2D.MipLevels = 1;
	auto handle = frame.srvHeap->GetCPUDescriptorHandleForHeapStart();
	handle.ptr += 2u * device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
	device->CreateShaderResourceView(mCampaignAtlasTexture, &srv, handle);
	frame.campaignBound = true;
	return true;
}

bool GameUiRenderer::UploadVertices(size_t frameIndex, const std::vector<Vertex>& vertices) {
	if (vertices.empty() || !EnsureVertexBuffer(frameIndex, vertices.size()) ||
		frameIndex >= mVertexFrames.size() || !mVertexFrames[frameIndex].mapped) {
		return false;
	}
	std::memcpy(mVertexFrames[frameIndex].mapped, vertices.data(), vertices.size() * sizeof(Vertex));
	return true;
}

void GameUiRenderer::Draw(
	const RenderFrameContext& ctx,
	const GameUiFrameDrawData& drawData,
	int viewportWidth,
	int viewportHeight) {
	mLastSubmittedVertexCount = 0;
	if (!drawData.visible || drawData.rects.empty() || !ctx.cmd || viewportWidth <= 0 || viewportHeight <= 0) {
		return;
	}
	const FrameResourcesStats frameStats = FrameResources::GetStats();
	const size_t frameCount = static_cast<size_t>((std::max)(1, GetDefaultFrameBufferCount()));
	mActiveFrameIndex = static_cast<size_t>(frameStats.activeFrameIndex) % frameCount;
	if (!Init() || !EnsureFrameSlots(frameCount) || !EnsurePipelineState(ctx.colorFormat) ||
		!EnsureUiAtlases(ctx.cmd, mActiveFrameIndex)) {
		return;
	}

	std::vector<Vertex> vertices;
	vertices.reserve(drawData.rects.size() * 6 + (drawData.campaignSurface ? drawData.campaignSurface->size() + 6u : 0u));
	const float vw = static_cast<float>(viewportWidth);
	const float vh = static_cast<float>(viewportHeight);
	if (drawData.campaignSurface) {
		AppendQuad(vertices, 0, 0, vw, vh, { .095f,.222f,.284f,1.f }, 0, 0, 0, 0, 0, vw, vh);
		if (EnsureCampaignAtlas(ctx.cmd,mActiveFrameIndex)) {
			for (const auto& v : *drawData.campaignSurface)
				vertices.push_back({v.x/vw*2.f-1.f,1.f-v.y/vh*2.f,1.f,1.f,1.f,1.f,v.u,v.v,3.f});
		}
	}
	for (const GameUiRectCommand& rect : drawData.rects) {
		const float left = (std::max)(0.0f, rect.x);
		const float top = (std::max)(0.0f, rect.y);
		const float right = (std::min)(vw, rect.x + rect.w);
		const float bottom = (std::min)(vh, rect.y + rect.h);
		if (right > left && bottom > top) {
			AppendQuad(vertices, left, top, right, bottom, rect.color,
				rect.u0, rect.v0, rect.u1, rect.v1, static_cast<float>(rect.textureKind), vw, vh);
		}
	}
	if (vertices.empty() || !UploadVertices(mActiveFrameIndex, vertices)) {
		return;
	}

	if (ctx.colorRtv.ptr != 0) {
		ctx.cmd->OMSetRenderTargets(1, &ctx.colorRtv, FALSE, nullptr);
	}
	D3D12_VIEWPORT viewport = {};
	viewport.TopLeftX = 0.0f;
	viewport.TopLeftY = 0.0f;
	viewport.Width = vw;
	viewport.Height = vh;
	viewport.MinDepth = 0.0f;
	viewport.MaxDepth = 1.0f;
	D3D12_RECT scissor = {};
	scissor.left = 0;
	scissor.top = 0;
	scissor.right = viewportWidth;
	scissor.bottom = viewportHeight;
	ctx.cmd->RSSetViewports(1, &viewport);
	ctx.cmd->RSSetScissorRects(1, &scissor);

	if (ctx.commandStateCache) {
		ctx.commandStateCache->SetRootSignature(ctx.cmd, mRootSignature);
		ctx.commandStateCache->SetPipelineState(ctx.cmd, mPso);
		ctx.commandStateCache->SetPrimitiveTopology(ctx.cmd, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ctx.commandStateCache->SetDescriptorHeap(ctx.cmd, mFontAtlasFrames[mActiveFrameIndex].srvHeap);
		ctx.commandStateCache->SetRootDescriptorTable(ctx.cmd, 0,
			mFontAtlasFrames[mActiveFrameIndex].srvHeap->GetGPUDescriptorHandleForHeapStart());
	}
	else {
		ctx.cmd->SetGraphicsRootSignature(mRootSignature);
		ctx.cmd->SetPipelineState(mPso);
		ctx.cmd->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		ID3D12DescriptorHeap* heaps[] = { mFontAtlasFrames[mActiveFrameIndex].srvHeap };
		ctx.cmd->SetDescriptorHeaps(_countof(heaps), heaps);
		ctx.cmd->SetGraphicsRootDescriptorTable(0,
			mFontAtlasFrames[mActiveFrameIndex].srvHeap->GetGPUDescriptorHandleForHeapStart());
	}

	D3D12_VERTEX_BUFFER_VIEW vbv = {};
	vbv.BufferLocation = mVertexFrames[mActiveFrameIndex].resource->GetGPUVirtualAddress();
	vbv.SizeInBytes = static_cast<UINT>(vertices.size() * sizeof(Vertex));
	vbv.StrideInBytes = sizeof(Vertex);
	ctx.cmd->IASetVertexBuffers(0, 1, &vbv);
	ctx.cmd->DrawInstanced(static_cast<UINT>(vertices.size()), 1, 0, 0);
	mLastSubmittedVertexCount = vertices.size();
}
