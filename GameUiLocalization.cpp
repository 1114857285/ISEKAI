/*
EN: Built-in trilingual catalog for fixed player-facing UI text.
AI_NAV: AI_NAV_GAME_UI AI_NAV_GAME_UI_LOCALIZATION
*/

#include "GameUiLocalization.h"
#include "IsekaiRegionalSettlement.h"

#include <Windows.h>

#include <array>
#include <cstddef>

namespace {
	struct GameUiLocalizedEntry {
		const char* key;
		const wchar_t* chinese;
		const char* english;
		const wchar_t* japanese;
	};

	constexpr std::array<GameUiLocalizedEntry, static_cast<size_t>(GameUiTextId::Count)> kCatalog = {{
		{ "language.chinese.name", L"\x7B80\x4F53\x4E2D\x6587", "SIMPLIFIED CHINESE", L"\x7C21\x4F53\x4E2D\x56FD\x8A9E" },
		{ "language.english.name", L"ENGLISH", "ENGLISH", L"ENGLISH" },
		{ "language.japanese.name", L"\x65E5\x672C\x8A9E", "JAPANESE", L"\x65E5\x672C\x8A9E" },
		{ "language.chinese.description", L"\x83DC\x5355\x3001\x72B6\x6001\x754C\x9762\x548C\x63D0\x793A\x4F7F\x7528\x7B80\x4F53\x4E2D\x6587\x3002", "USE CHINESE FOR MENUS, HUD, AND PROMPTS.", L"\x30E1\x30CB\x30E5\x30FC\x3001\x753B\x9762\x60C5\x5831\x3001\x8868\x793A\x3092\x7C21\x4F53\x4E2D\x56FD\x8A9E\x306B\x3057\x307E\x3059\x3002" },
		{ "language.english.description", L"\x83DC\x5355\x3001\x72B6\x6001\x754C\x9762\x548C\x63D0\x793A\x4F7F\x7528\x82F1\x6587\x3002", "USE ENGLISH FOR MENUS, HUD, AND PROMPTS.", L"\x30E1\x30CB\x30E5\x30FC\x3001\x753B\x9762\x60C5\x5831\x3001\x8868\x793A\x3092\x82F1\x8A9E\x306B\x3057\x307E\x3059\x3002" },
		{ "language.japanese.description", L"\x83DC\x5355\x3001\x72B6\x6001\x754C\x9762\x548C\x63D0\x793A\x4F7F\x7528\x65E5\x6587\x3002", "USE JAPANESE FOR MENUS, HUD, AND PROMPTS.", L"\x30E1\x30CB\x30E5\x30FC\x3001\x753B\x9762\x60C5\x5831\x3001\x8868\x793A\x3092\x65E5\x672C\x8A9E\x306B\x3057\x307E\x3059\x3002" },
		{ "language.chinese.changed", L"\x5DF2\x5207\x6362\x4E3A\x7B80\x4F53\x4E2D\x6587\x3002", "LANGUAGE CHANGED TO SIMPLIFIED CHINESE.", L"\x8868\x793A\x8A00\x8A9E\x3092\x7C21\x4F53\x4E2D\x56FD\x8A9E\x306B\x5207\x308A\x66FF\x3048\x307E\x3057\x305F\x3002" },
		{ "language.english.changed", L"\x5DF2\x5207\x6362\x4E3A\x82F1\x6587\x3002", "LANGUAGE CHANGED TO ENGLISH.", L"\x8868\x793A\x8A00\x8A9E\x3092\x82F1\x8A9E\x306B\x5207\x308A\x66FF\x3048\x307E\x3057\x305F\x3002" },
		{ "language.japanese.changed", L"\x5DF2\x5207\x6362\x4E3A\x65E5\x6587\x3002", "LANGUAGE CHANGED TO JAPANESE.", L"\x65E5\x672C\x8A9E\x306B\x5207\x308A\x66FF\x3048\x307E\x3057\x305F\x3002" },
		{ "system.return", L"\x7EE7\x7EED\x6E38\x620F", "RETURN TO GAME", L"\x30B2\x30FC\x30E0\x306B\x623B\x308B" },
		{ "system.return.description", L"\x5173\x95ED\x83DC\x5355\x5E76\x7EE7\x7EED\x5F53\x524D\x884C\x52A8\x3002", "CLOSE THE MENU AND RESUME THE CURRENT ACTIVITY.", L"\x30E1\x30CB\x30E5\x30FC\x3092\x9589\x3058\x3066\x30B2\x30FC\x30E0\x306B\x623B\x308A\x307E\x3059\x3002" },
		{ "system.language.title", L"\x8BED\x8A00\x8BBE\x7F6E", "LANGUAGE SETTINGS", L"\x8A00\x8A9E\x8A2D\x5B9A" },
		{ "system.language.choose", L"\x9009\x62E9\x663E\x793A\x8BED\x8A00", "CHOOSE DISPLAY LANGUAGE", L"\x8868\x793A\x8A00\x8A9E\x3092\x9078\x629E" },
		{ "system.language.current", L"\x5F53\x524D", "CURRENT", L"\x73FE\x5728" },
		{ "system.language.apply", L"E \x5207\x6362", "E APPLY", L"E \x5207\x66FF" },
		{ "system.controls", L"W/A/S/D \x9009\x62E9   E \x786E\x8BA4   H \x754C\x9762   ESC \x8FD4\x56DE", "W/A/S/D SELECT   E CONFIRM   H HUD   ESC BACK", L"W/A/S/D \x9078\x629E   E \x6C7A\x5B9A   H \x8868\x793A   ESC \x623B\x308B" },
		{ "system.controls.gamepad", L"\u5DE6\u6447\u6746 / \u65B9\u5411\u952E \u9009\u62E9   A \u786E\u8BA4   B / MENU \u8FD4\u56DE", "LEFT STICK / D-PAD SELECT   A CONFIRM   B / MENU BACK", L"\u5DE6\u30B9\u30C6\u30A3\u30C3\u30AF / \u65B9\u5411\u30AD\u30FC \u9078\u629E   A \u6C7A\u5B9A   B / MENU \u623B\u308B" },
		{ "system.control.title", L"\u63A7\u5236\u8BBE\u7F6E", "CONTROL SETTINGS", L"\u64CD\u4F5C\u8A2D\u5B9A" },
		{ "system.control.description", L"\u67E5\u770B\u5E76\u4FEE\u6539\u952E\u9F20\u64CD\u4F5C\uFF0C\u91CD\u590D\u6309\u952E\u4F1A\u88AB\u62D2\u7EDD\u3002", "VIEW AND REBIND KEYBOARD OR MOUSE ACTIONS. DUPLICATES ARE REJECTED.", L"\u30AD\u30FC\u30DC\u30FC\u30C9\u3068\u30DE\u30A6\u30B9\u64CD\u4F5C\u3092\u5909\u66F4\u3057\u307E\u3059\u3002\u91CD\u8907\u306F\u62D2\u5426\u3055\u308C\u307E\u3059\u3002" },
		{ "system.control.open", L"\u6253\u5F00\u63A7\u5236\u8BBE\u7F6E", "OPEN CONTROL SETTINGS", L"\u64CD\u4F5C\u8A2D\u5B9A\u3092\u958B\u304F" },
		{ "system.control.listen", L"\u8BF7\u6309\u4E0B\u65B0\u6309\u952E\uFF0CESC \u53D6\u6D88", "PRESS A NEW KEY. ESC CANCELS.", L"\u65B0\u3057\u3044\u30AD\u30FC\u3092\u62BC\u3057\u3066\u304F\u3060\u3055\u3044\u3002ESC \u3067\u53D6\u6D88\u3002" },
		{ "system.control.changed_prefix", L"\u5DF2\u7ED1\u5B9A: ", "BOUND: ", L"\u5272\u308A\u5F53\u3066\u5B8C\u4E86: " },
		{ "system.control.conflict_prefix", L"\u6309\u952E\u51B2\u7A81: ", "KEY CONFLICT: ", L"\u30AD\u30FC\u91CD\u8907: " },
		{ "system.control.reserved", L"\u8BE5\u6309\u952E\u5DF2\u7531\u7CFB\u7EDF\u5360\u7528\u3002", "THAT KEY IS RESERVED BY THE SYSTEM.", L"\u305D\u306E\u30AD\u30FC\u306F\u30B7\u30B9\u30C6\u30E0\u3067\u4F7F\u7528\u4E2D\u3067\u3059\u3002" },
		{ "system.control.save_failed", L"\u65E0\u6CD5\u4FDD\u5B58\u952E\u4F4D\uFF0C\u5DF2\u4FDD\u7559\u539F\u8BBE\u7F6E\u3002", "COULD NOT SAVE THE BINDING. THE PREVIOUS SETTING WAS KEPT.", L"\u5272\u308A\u5F53\u3066\u3092\u4FDD\u5B58\u3067\u304D\u306A\u3044\u305F\u3081\u3001\u5143\u306E\u8A2D\u5B9A\u3092\u4FDD\u6301\u3057\u307E\u3057\u305F\u3002" },
		{ "system.control.back", L"\u8FD4\u56DE\u8BED\u8A00\u8BBE\u7F6E", "BACK TO LANGUAGE SETTINGS", L"\u8A00\u8A9E\u8A2D\u5B9A\u306B\u623B\u308B" },
		{ "system.control.back_description", L"\u4FDD\u7559\u5F53\u524D\u952E\u4F4D\u5E76\u8FD4\u56DE\u4E0A\u4E00\u9875\u3002", "KEEP CURRENT BINDINGS AND RETURN TO THE PREVIOUS PAGE.", L"\u73FE\u5728\u306E\u5272\u308A\u5F53\u3066\u3092\u4FDD\u6301\u3057\u3066\u524D\u306E\u30DA\u30FC\u30B8\u306B\u623B\u308A\u307E\u3059\u3002" },
		{ "system.control.footer", L"W/S \u9009\u62E9   E \u91CD\u65B0\u7ED1\u5B9A   ESC \u8FD4\u56DE", "W/S SELECT   E REBIND   ESC BACK", L"W/S \u9078\u629E   E \u518D\u8A2D\u5B9A   ESC \u623B\u308B" },
		{ "hud.density.minimal", L"\x7CBE\x7B80", "MINIMAL", L"\x6700\x5C0F" },
		{ "hud.density.standard", L"\x6807\x51C6", "STANDARD", L"\x6A19\x6E96" },
		{ "hud.density.expanded", L"\x5C55\x5F00", "EXPANDED", L"\x5C55\x958B" },
		{ "hud.density.changed_minimal", L"\x72B6\x6001\x754C\x9762\x5DF2\x6298\x53E0\x4E3A\x7CBE\x7B80\x6A21\x5F0F\x3002", "HUD COLLAPSED TO MINIMAL MODE.", L"\x753B\x9762\x60C5\x5831\x3092\x6700\x5C0F\x8868\x793A\x306B\x3057\x307E\x3057\x305F\x3002" },
		{ "hud.density.changed_standard", L"\x72B6\x6001\x754C\x9762\x5DF2\x5207\x6362\x4E3A\x6807\x51C6\x6A21\x5F0F\x3002", "HUD CHANGED TO STANDARD MODE.", L"\x753B\x9762\x60C5\x5831\x3092\x6A19\x6E96\x8868\x793A\x306B\x3057\x307E\x3057\x305F\x3002" },
		{ "hud.density.changed_expanded", L"\x72B6\x6001\x754C\x9762\x5DF2\x5C55\x5F00\x5B8C\x6574\x4FE1\x606F\x3002", "HUD EXPANDED TO FULL INFORMATION.", L"\x753B\x9762\x60C5\x5831\x306E\x8A73\x7D30\x8868\x793A\x3092\x5C55\x958B\x3057\x307E\x3057\x305F\x3002" },
		{ "inventory.title", L"\x5192\x9669\x8005\x884C\x56CA", "ADVENTURER PACK", L"\x5192\x967A\x8005\x306E\x8377\x7269" },
		{ "inventory.page_prefix", L"\x9875\x9762 ", "PAGE ", L"\x30DA\x30FC\x30B8 " },
		{ "inventory.controls", L"W/S \x7FFB\x9875   I/ESC \x5173\x95ED", "W/S PAGE   I/ESC CLOSE", L"W/S \x30DA\x30FC\x30B8   I/ESC \x9589\x3058\x308B" },
		{ "inventory.controls.gamepad", L"\u5DE6\u6447\u6746 / \u65B9\u5411\u952E \u7FFB\u9875   B \u5173\u95ED", "LEFT STICK / D-PAD PAGE   B CLOSE", L"\u5DE6\u30B9\u30C6\u30A3\u30C3\u30AF / \u65B9\u5411\u30AD\u30FC \u30DA\u30FC\u30B8   B \u9589\u3058\u308B" },
		{ "list.controls", L"W/S \x9009\x62E9   E \x786E\x8BA4   ESC \x5173\x95ED", "W/S SELECT   E CONFIRM   ESC CLOSE", L"W/S \x9078\x629E   E \x6C7A\x5B9A   ESC \x9589\x3058\x308B" },
		{ "list.controls.gamepad", L"\u5DE6\u6447\u6746 / \u65B9\u5411\u952E \u9009\u62E9   A \u786E\u8BA4   B \u5173\u95ED", "LEFT STICK / D-PAD SELECT   A CONFIRM   B CLOSE", L"\u5DE6\u30B9\u30C6\u30A3\u30C3\u30AF / \u65B9\u5411\u30AD\u30FC \u9078\u629E   A \u6C7A\u5B9A   B \u9589\u3058\u308B" },
		{ "board.sunglass_compact", L"\x65E5\x73BB\x539F\x5408\x8BAE\x516C\x544A\x677F", "SUNGLASS COMPACT BOARD", L"\x30B5\x30F3\x30B0\x30E9\x30B9\x5354\x5B9A\x63B2\x793A\x677F" },
		{ "board.ironford_guild", L"\x94C1\x7089\x57CE\x5192\x9669\x8005\x516C\x4F1A\x5206\x90E8", "IRONFORD GUILD BRANCH", L"\x30A2\x30A4\x30A2\x30F3\x30D5\x30A9\x30FC\x30C9\x30AE\x30EB\x30C9\x652F\x90E8" },
		{ "board.sunmarket_contract", L"\x65E5\x5E02\x5951\x7EA6\x516C\x544A\x677F", "SUNMARKET CONTRACT BOARD", L"\x30B5\x30F3\x30DE\x30FC\x30B1\x30C3\x30C8\x5951\x7D04\x63B2\x793A\x677F" },
		{ "board.greenfall_notice", L"\x7EFF\x843D\x9547\x516C\x544A\x677F", "GREENFALL NOTICE BOARD", L"\x30B0\x30EA\x30FC\x30F3\x30D5\x30A9\x30FC\x30EB\x63B2\x793A\x677F" },
		{ "merchant.regional_services", L"\x5730\x533A\x8BBE\x65BD\x670D\x52A1", "REGIONAL FACILITY SERVICES", L"\x5730\x57DF\x65BD\x8A2D\x30B5\x30FC\x30D3\x30B9" },
		{ "merchant.sunmarket_office", L"\x65E5\x5E02\x5546\x961F\x529E\x4E8B\x5904", "SUNMARKET CARAVAN OFFICE", L"\x30B5\x30F3\x30DE\x30FC\x30B1\x30C3\x30C8\x968A\x5546\x4E8B\x52D9\x6240" },
		{ "merchant.greenfall", L"\x7EFF\x843D\x9547\x5546\x4EBA", "GREENFALL MERCHANT", L"\x30B0\x30EA\x30FC\x30F3\x30D5\x30A9\x30FC\x30EB\x5546\x4EBA" },
		{ "prompt.notice_board", L"[E] \x67E5\x770B\x516C\x544A\x677F", "[E] OPEN NOTICE BOARD", L"[E] \x63B2\x793A\x677F\x3092\x898B\x308B" },
		{ "prompt.caravan_office", L"[E] \x8FDB\x5165\x5546\x961F\x529E\x4E8B\x5904", "[E] OPEN CARAVAN OFFICE", L"[E] \x968A\x5546\x4E8B\x52D9\x6240\x3092\x958B\x304F" },
		{ "prompt.merchant", L"[E] \x4E0E\x5546\x4EBA\x4EA4\x8C08", "[E] TALK TO MERCHANT", L"[E] \x5546\x4EBA\x3068\x8A71\x3059" },
		{ "prompt.rumors", L"[E] \x6253\x542C\x4F20\x95FB", "[E] ASK FOR RUMORS", L"[E] \x5642\x3092\x805E\x304F" },
		{ "prompt.guild_reports", L"[E] \x67E5\x770B\x516C\x4F1A\x62A5\x544A", "[E] VIEW GUILD REPORTS", L"[E] \x30AE\x30EB\x30C9\x5831\x544A\x3092\x898B\x308B" },
		{ "prompt.invite_adventurer", L"[E] \x9080\x8BF7\x5192\x9669\x8005\x5165\x961F", "[E] INVITE ADVENTURER TO JOIN", L"[E] \x5192\x967A\x8005\x3092\x52E7\x8A98\x3059\x308B" },
		{ "prompt.rest", L"[E] \x4F11\x606F - \x6062\x590D\x751F\x547D / \x8010\x529B", "[E] REST - RECOVER HP / STA", L"[E] \x4F11\x606F - \x4F53\x529B / \x30B9\x30BF\x30DF\x30CA\x56DE\x5FA9" },
		{ "sunglass.compact.prefix", L"\x65E5\x73BB\x539F\x5408\x8BAE - ", "SUNGLASS COMPACT - ", L"\x30B5\x30F3\x30B0\x30E9\x30B9\x5354\x5B9A - " },
		{ "sunglass.oath.label", L"\x7ACB\x4E0B\x6D77\x5E02\x8703\x697C\x4E4B\x8A93 - 12G", "SWEAR THE MIRAGE WELL OATH - 12G", L"\x8711\x6C17\x697C\x306E\x8A93\x3044 - 12G" },
		{ "sunglass.oath.description", L"\x6062\x590D\x8D26\x518C\x3001\x52A0\x5F3A\x6CBB\x5B89\x5E76\x63D0\x5347\x6210\x5458\x8BAD\x7EC3\x3002", "ENFORCE THE LEDGER, STRENGTHEN SECURITY, AND ADVANCE THIS MEMBER'S TRAINING.", L"\x53F0\x5E33\x3092\x56DE\x5FA9\x3057\x3001\x6CBB\x5B89\x3068\x4EF2\x9593\x306E\x8A13\x7DF4\x3092\x5F37\x5316\x3057\x307E\x3059\x3002" },
		{ "sunglass.oath.insufficient_gold", L"\u516C\u53F8\u9700\u8981 12 \u91D1\u5E01\u6062\u590D\u62A4\u7B26\u8D26\u518C\u3002", "THE COMPANY TREASURY NEEDS 12 GOLD TO RESTORE THE WARD LEDGER.", L"\u5E33\u7C3F\u306E\u56DE\u5FA9\u306B12\u30B4\u30FC\u30EB\u30C9\u5FC5\u8981\u3067\u3059\u3002" },
		{ "sunglass.mercy.label", L"\x514D\x9664\x503A\x52A1\x5E76\x5171\x4EAB\x6C34\x6E90", "FORGIVE THE DEBT AND SHARE THE WELL", L"\x50B5\x52D9\x3092\x8D66\x3057\x3001\x6C34\x6E90\x3092\x5171\x6709\x3059\x308B" },
		{ "sunglass.mercy.description", L"\x6539\x5584\x7EFF\x6D32\x4F9B\x5E94\x3001\x5546\x961F\x4FE1\x4EFB\x548C\x6210\x5458\x7F81\x7ECA\xFF0C\x4F46\x964D\x4F4E\x8BAE\x4F1A\x79E9\x5E8F\x3002", "IMPROVE OASIS SUPPLY, CARAVAN TRUST, AND THE MEMBER'S BOND AT THE COST OF STRICT COUNCIL ORDER.", L"\x30AA\x30A2\x30B7\x30B9\x306E\x4F9B\x7D66\x3001\x968A\x5546\x306E\x4FE1\x983C\x3068\x4EF2\x9593\x306E\x7D46\x3092\x9AD8\x3081\x307E\x3059\x3002" },
		{ "sunglass.report.prefix", L"\x62A5\x544A: ", "REPORT: ", L"\x5831\x544A: " },
		{ "sunglass.accept.council", L"\x63A5\x53D7: \x7A1C\x955C\x7ED3\x754C\x534F\x5B9A", "ACCEPT: PRISM WARD ACCORD", L"\x53D7\x8AFE: \x30D7\x30EA\x30BA\x30E0\x7D50\x754C\x5354\x5B9A" },
		{ "sunglass.accept.council.description", L"\x5B8C\x6210\x7ED3\x754C\x3001\x5DE1\x903B\x6216\x5371\x673A\x884C\x52A8\x3002+26G\x3001\x8BAE\x4F1A\x58F0\x671B\x4E0E\x6CBB\x5B89\x3002", "COMPLETE A REAL SUNGLASS WARD, PATROL, OR CRISIS ACTION. +26G, COUNCIL STANDING, SECURITY.", L"\x7D50\x754C\x3001\x5DE1\x56DE\x307E\x305F\x306F\x5371\x6A5F\x5BFE\x5FDC\x3092\x5B8C\x9042\x3002+26G\x3001\x8A55\x8B70\x4F1A\x8A55\x4FA1\x3068\x6CBB\x5B89\x3002" },
		{ "sunglass.accept.caravan", L"\x63A5\x53D7: \x4E5D\x5C3E\x5546\x8DEF\x5951\x7EA6", "ACCEPT: NINE-TAIL ROAD CHARTER", L"\x53D7\x8AFE: \x4E5D\x5C3E\x5546\x8DEF\x5951\x7D04" },
		{ "sunglass.accept.caravan.description", L"\x5B8C\x6210\x4E00\x6B21\x8DE8\x805A\x843D\x8D27\x8FD0\x3002+32G\x3001\x5546\x961F\x58F0\x671B\x4E0E\x4F9B\x5E94\x3002", "COMPLETE A REAL INTER-SETTLEMENT FREIGHT DELIVERY. +32G, CARAVAN STANDING, SUPPLY.", L"\x62E0\x70B9\x9593\x306E\x8CA8\x7269\x8F38\x9001\x3092\x5B8C\x4E86\x3002+32G\x3001\x968A\x5546\x8A55\x4FA1\x3068\x4F9B\x7D66\x3002" },
		{ "quest.tracker", L"\x4EFB\x52A1\x8FFD\x8E2A", "QUEST TRACKER", L"\x30AF\x30A8\x30B9\x30C8\x8FFD\x8DE1" },
		{ "quest.local_objective", L"\x5F53\x5730\x76EE\x6807", "LOCAL OBJECTIVE", L"\x5730\x57DF\x76EE\x6A19" },
		{ "quest.category.gathering", L"\x91C7\x96C6", "GATHER", L"\x63A1\x53D6" },
		{ "quest.category.exploration", L"\x63A2\x7D22", "EXPLORE", L"\x63A2\x7D22" },
		{ "quest.category.hunt", L"\x8BA8\x4F10", "HUNT", L"\x8A0E\x4F10" },
		{ "quest.category.expedition", L"\x8FDC\x5F81", "EXPEDITION", L"\x9060\x5F81" },
		{ "quest.category.contract", L"\x59D4\x6258", "CONTRACT", L"\x4F9D\x983C" },
		{ "quest.status.active", L"\x8FDB\x884C\x4E2D", "ACTIVE", L"\x9032\x884C\x4E2D" },
		{ "quest.status.return", L"\x53EF\x56DE\x62A5", "RETURN", L"\x5831\x544A\x53EF" },
		{ "quest.status.complete", L"\x5DF2\x5B8C\x6210", "COMPLETE", L"\x5B8C\x4E86" },
		{ "quest.status.available", L"\x53EF\x63A5\x53D6", "AVAILABLE", L"\x53D7\x6CE8\x53EF" },
		{ "quest.objective", L"\x76EE\x6807", "OBJECTIVE", L"\x76EE\x6A19" },
		{ "quest.progress", L"\x8FDB\x5EA6", "PROGRESS", L"\x9032\x6357" },
		{ "quest.reward", L"\x5956\x52B1", "REWARD", L"\x5831\x916C" },
		{ "quest.inventory", L"\x643A\x5E26", "CARRIED", L"\x6240\x6301" },
		{ "quest.name.greenfall_local_requests", L"\u7EFF\u843D\u9547\u5F53\u5730\u59D4\u6258", "GREENFALL LOCAL REQUESTS", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u306E\u4F9D\u983C" },
		{ "quest.name.greenfall_herb_supply", L"\u7EFF\u843D\u9547\u8349\u836F\u8865\u7ED9", "GREENFALL HERB SUPPLY", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u85AC\u8349\u88DC\u7D66" },
		{ "quest.name.old_ruins_relic_report", L"\u65E7\u9057\u8FF9\u6587\u7269\u62A5\u544A", "OLD RUINS RELIC REPORT", L"\u65E7\u907A\u8DE1\u306E\u907A\u7269\u8ABF\u67FB" },
		{ "quest.name.wild_forest_bandit_hunt", L"\u91CE\u6797\u5F3A\u76D7\u8BA8\u4F10", "WILD FOREST BANDIT HUNT", L"\u91CE\u68EE\u306E\u76D7\u8CCA\u8A0E\u4F10" },
		{ "quest.name.ironford_frontier_expedition", L"\u94C1\u7089\u57CE\u8FB9\u5883\u8FDC\u5F81", "IRONFORD FRONTIER EXPEDITION", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u8FBA\u5883\u9060\u5F81" },
		{ "quest.objective.local_requests", L"\u524D\u5F80\u7EFF\u843D\u9547\u516C\u544A\u677F\u67E5\u770B\u5F53\u5730\u59D4\u6258\u3002", "CHECK THE GREENFALL NOTICE BOARD FOR LOCAL REQUESTS.", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u63B2\u793A\u677F\u3067\u5730\u57DF\u306E\u4F9D\u983C\u3092\u78BA\u8A8D\u3059\u308B\u3002" },
		{ "quest.objective.herb.completed", L"\u8349\u836F\u5DF2\u4EA4\u4ED8\uFF0C\u7EFF\u843D\u9547\u83B7\u5F97\u4E86\u8865\u7ED9\u3002", "HERBS DELIVERED. GREENFALL HAS RECEIVED THE SUPPLIES.", L"\u85AC\u8349\u3092\u7D0D\u54C1\u3057\u3001\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u306B\u7269\u8CC7\u304C\u5C4A\u3044\u305F\u3002" },
		{ "quest.objective.herb.return", L"\u8FD4\u56DE\u7EFF\u843D\u9547\u5546\u4EBA\u5904\u4EA4\u4ED8\u8349\u836F\u3002", "RETURN TO THE GREENFALL MERCHANT AND DELIVER THE HERBS.", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u306E\u5546\u4EBA\u306B\u85AC\u8349\u3092\u5C4A\u3051\u308B\u3002" },
		{ "quest.objective.herb.gather", L"\u524D\u5F80\u91CE\u6797\u91C7\u96C6 1 \u682A\u91CE\u751F\u8349\u836F\u3002", "GATHER 1 WILD HERB IN WILD FOREST.", L"\u91CE\u68EE\u3067\u91CE\u751F\u306E\u85AC\u8349\u30921\u682A\u63A1\u53D6\u3059\u308B\u3002" },
		{ "quest.objective.herb.accept_stored", L"\u63A5\u53D7\u59D4\u6258\uFF0C\u7136\u540E\u4EA4\u4ED8\u884C\u56CA\u4E2D\u7684\u8349\u836F\u3002", "ACCEPT THE REQUEST, THEN DELIVER THE HERBS IN YOUR PACK.", L"\u4F9D\u983C\u3092\u53D7\u3051\u3001\u6240\u6301\u3057\u3066\u3044\u308B\u85AC\u8349\u3092\u7D0D\u54C1\u3059\u308B\u3002" },
		{ "quest.objective.herb.available", L"\u53EF\u968F\u65F6\u91C7\u96C6\u8349\u836F\uFF0C\u63A5\u53D7\u59D4\u6258\u540E\u53EF\u83B7\u5F97\u57CE\u9547\u62A5\u916C\u3002", "GATHER HERBS AT ANY TIME, OR ACCEPT THE REQUEST FOR TOWN REWARD CREDIT.", L"\u85AC\u8349\u306F\u3044\u3064\u3067\u3082\u63A1\u53D6\u3067\u304D\u3001\u4F9D\u983C\u3092\u53D7\u3051\u308C\u3070\u8857\u306E\u5831\u916C\u3092\u5F97\u3089\u308C\u308B\u3002" },
		{ "quest.objective.ruins.completed", L"\u65E7\u9057\u8FF9\u62A5\u544A\u5DF2\u5B8C\u6210\uFF0C\u7EFF\u843D\u9547\u66F4\u52A0\u5B89\u5168\u3002", "OLD RUINS REPORT COMPLETE. GREENFALL IS SAFER.", L"\u65E7\u907A\u8DE1\u306E\u5831\u544A\u304C\u5B8C\u4E86\u3057\u3001\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u306F\u3088\u308A\u5B89\u5168\u306B\u306A\u3063\u305F\u3002" },
		{ "quest.objective.ruins.return", L"\u8FD4\u56DE\u7EFF\u843D\u9547\u516C\u544A\u677F\uFF0C\u62A5\u544A\u6587\u7269\u788E\u7247\u3002", "RETURN TO GREENFALL NOTICE BOARD AND REPORT THE RELIC SHARD.", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u63B2\u793A\u677F\u3067\u907A\u7269\u306E\u7834\u7247\u3092\u5831\u544A\u3059\u308B\u3002" },
		{ "quest.objective.ruins.open_chest", L"\u6253\u5F00\u65E7\u9057\u8FF9\u5B9D\u7BB1\uFF0C\u53D6\u5F97\u6587\u7269\u788E\u7247\u3002", "OPEN THE OLD RUINS CHEST AND RECOVER THE RELIC SHARD.", L"\u65E7\u907A\u8DE1\u306E\u5B9D\u7BB1\u3092\u958B\u3051\u3001\u907A\u7269\u306E\u7834\u7247\u3092\u56DE\u53CE\u3059\u308B\u3002" },
		{ "quest.objective.ruins.defeat_scout", L"\u51FB\u8D25\u65E7\u9057\u8FF9\u5F3A\u76D7\u65A5\u5019\uFF0C\u89E3\u9501\u5C01\u5370\u5B9D\u7BB1\u3002", "DEFEAT THE OLD RUINS BANDIT SCOUT TO UNLOCK THE SEALED CHEST.", L"\u65E7\u907A\u8DE1\u306E\u76D7\u8CCA\u5075\u5BDF\u3092\u5012\u3057\u3001\u5C01\u5370\u3055\u308C\u305F\u5B9D\u7BB1\u3092\u958B\u653E\u3059\u308B\u3002" },
		{ "quest.objective.ruins.travel", L"\u524D\u5F80\u65E7\u9057\u8FF9\uFF0C\u8C03\u67E5\u5C01\u5370\u5B9D\u7BB1\u3002", "TRAVEL TO OLD RUINS AND INVESTIGATE THE SEALED CHEST.", L"\u65E7\u907A\u8DE1\u3078\u5411\u304B\u3044\u3001\u5C01\u5370\u3055\u308C\u305F\u5B9D\u7BB1\u3092\u8ABF\u67FB\u3059\u308B\u3002" },
		{ "quest.objective.ruins.accept", L"\u5728\u7EFF\u843D\u9547\u516C\u544A\u677F\u63A5\u53D7\u65E7\u9057\u8FF9\u6587\u7269\u62A5\u544A\u3002", "ACCEPT THE OLD RUINS RELIC REPORT FROM GREENFALL NOTICE BOARD.", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u63B2\u793A\u677F\u3067\u65E7\u907A\u8DE1\u306E\u907A\u7269\u8ABF\u67FB\u3092\u53D7\u6CE8\u3059\u308B\u3002" },
		{ "quest.objective.hunt.completed", L"\u5F3A\u76D7\u8BA8\u4F10\u5DF2\u5B8C\u6210\uFF0C\u7EFF\u843D\u9547\u9053\u8DEF\u66F4\u52A0\u5B89\u5168\u3002", "BANDIT HUNT COMPLETE. GREENFALL ROADS ARE SAFER.", L"\u76D7\u8CCA\u8A0E\u4F10\u304C\u5B8C\u4E86\u3057\u3001\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u306E\u9053\u306F\u3088\u308A\u5B89\u5168\u306B\u306A\u3063\u305F\u3002" },
		{ "quest.objective.hunt.return", L"\u8FD4\u56DE\u7EFF\u843D\u9547\u516C\u544A\u677F\uFF0C\u62A5\u544A\u5F3A\u76D7\u5DF2\u88AB\u51FB\u8D25\u3002", "RETURN TO GREENFALL NOTICE BOARD AND REPORT THE BANDIT DEFEAT.", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u63B2\u793A\u677F\u3067\u76D7\u8CCA\u8A0E\u4F10\u3092\u5831\u544A\u3059\u308B\u3002" },
		{ "quest.objective.hunt.defeat", L"\u51FB\u8D25\u91CE\u6797\u5F3A\u76D7\u3002", "DEFEAT THE WILD FOREST BANDIT.", L"\u91CE\u68EE\u306E\u76D7\u8CCA\u3092\u5012\u3059\u3002" },
		{ "quest.objective.hunt.accept", L"\u5728\u7EFF\u843D\u9547\u516C\u544A\u677F\u63A5\u53D7\u8D4F\u91D1\u59D4\u6258\u3002", "ACCEPT THE BANDIT BOUNTY AT GREENFALL NOTICE BOARD.", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u63B2\u793A\u677F\u3067\u76D7\u8CCA\u306E\u8CDE\u91D1\u4F9D\u983C\u3092\u53D7\u6CE8\u3059\u308B\u3002" },
		{ "quest.objective.expedition.completed", L"\u7070\u70EC\u5C71\u810A\u5DF2\u901A\u8FC7\u8BBE\u9632\u5546\u8DEF\u4E0E\u94C1\u7089\u57CE\u8FDE\u901A\u3002", "ASHEN RIDGE IS CONNECTED TO IRONFORD BY A GUARDED TRADE ROAD.", L"\u30A2\u30C3\u30B7\u30E5\u30F3\u30EA\u30C3\u30B8\u3068\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u304C\u8B77\u885B\u4ED8\u304D\u5546\u8DEF\u3067\u7D50\u3070\u308C\u305F\u3002" },
		{ "quest.objective.expedition.accept", L"\u5728\u94C1\u7089\u57CE\u516C\u4F1A\u63A5\u53D7\u8FB9\u5883\u8FDC\u5F81\u8BB8\u53EF\u3002", "ACCEPT THE FRONTIER CHARTER AT IRONFORD GUILD.", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u30AE\u30EB\u30C9\u3067\u8FBA\u5883\u9060\u5F81\u306E\u8A31\u53EF\u3092\u53D7\u3051\u308B\u3002" },
		{ "quest.objective.expedition.survey", L"\u643A\u5E26\u8865\u7ED9\uFF0C\u8C03\u67E5\u6708\u4E95\u3001\u98CE\u969C\u9698\u53E3\u4E0E\u7070\u70EC\u5C71\u810A\u8425\u5730\u3002", "CARRY PROVISIONS AND SURVEY MOONWELL, WINDBREAK PASS, AND THE ASHEN RIDGE CAMP.", L"\u7269\u8CC7\u3092\u643A\u3048\u3001\u30E0\u30FC\u30F3\u30A6\u30A7\u30EB\u3001\u30A6\u30A3\u30F3\u30C9\u30D6\u30EC\u30A4\u30AF\u5CE0\u3001\u30A2\u30C3\u30B7\u30E5\u30F3\u30EA\u30C3\u30B8\u91CE\u55B6\u5730\u3092\u8ABF\u67FB\u3059\u308B\u3002" },
		{ "quest.objective.expedition.establish_camp", L"\u5728\u7070\u70EC\u5C71\u810A\u5EFA\u7ACB\u8FDC\u5F81\u8425\u5730\u3002", "ESTABLISH THE ASHEN RIDGE EXPEDITION CAMP.", L"\u30A2\u30C3\u30B7\u30E5\u30F3\u30EA\u30C3\u30B8\u306B\u9060\u5F81\u91CE\u55B6\u5730\u3092\u8A2D\u55B6\u3059\u308B\u3002" },
		{ "quest.objective.expedition.acquire_three", L"\u4ECE\u94C1\u7089\u57CE\u519B\u9700\u5B98\u5904\u53D6\u5F97\u81F3\u5C11 3 \u4EFD\u8865\u7ED9\u3002", "ACQUIRE AT LEAST 3 PROVISIONS FROM THE IRONFORD QUARTERMASTER.", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u306E\u88DC\u7D66\u5B98\u304B\u3089\u7269\u8CC7\u30923\u500B\u4EE5\u4E0A\u5165\u624B\u3059\u308B\u3002" },
		{ "quest.objective.expedition.defend", L"\u51FB\u8D25\u4E24\u652F\u6E38\u8361\u4E8E\u7070\u70EC\u5C71\u810A\u7684\u654C\u5BF9\u961F\u4F0D\uFF0C\u786E\u4FDD\u8425\u5730\u5B89\u5168\u3002", "DEFEAT TWO HOSTILE COMPANIES ROAMING ASHEN RIDGE TO SECURE THE CAMP.", L"\u30A2\u30C3\u30B7\u30E5\u30F3\u30EA\u30C3\u30B8\u3092\u5F98\u5F8A\u3059\u308B\u6575\u5BFE\u90E8\u968A\u30922\u968A\u5012\u3057\u3001\u91CE\u55B6\u5730\u3092\u78BA\u4FDD\u3059\u308B\u3002" },
		{ "quest.objective.expedition.fortify", L"\u52A0\u56FA\u7070\u70EC\u5C71\u810A\u8425\u5730\uFF0C\u5F00\u901A\u5546\u961F\u9053\u8DEF\u3002", "FORTIFY THE ASHEN RIDGE CAMP AND OPEN THE CARAVAN ROAD.", L"\u30A2\u30C3\u30B7\u30E5\u30F3\u30EA\u30C3\u30B8\u91CE\u55B6\u5730\u3092\u5F37\u5316\u3057\u3001\u968A\u5546\u8DEF\u3092\u958B\u304F\u3002" },
		{ "quest.objective.expedition.bring_two", L"\u643A\u5E26 2 \u4EFD\u8865\u7ED9\uFF0C\u52A0\u56FA\u8FB9\u5883\u8425\u5730\u3002", "BRING 2 PROVISIONS TO FORTIFY THE FRONTIER CAMP.", L"\u7269\u8CC7\u30922\u500B\u6301\u3061\u8FBC\u307F\u3001\u8FBA\u5883\u91CE\u55B6\u5730\u3092\u5F37\u5316\u3059\u308B\u3002" },
		{ "quest.objective.expedition.report", L"\u5411\u94C1\u7089\u57CE\u516C\u4F1A\u62A5\u544A\u8FDC\u5F81\u5DF2\u786E\u4FDD\u5B89\u5168\u3002", "REPORT THE SECURED EXPEDITION TO IRONFORD GUILD.", L"\u5B89\u5168\u3092\u78BA\u4FDD\u3057\u305F\u9060\u5F81\u3092\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u30AE\u30EB\u30C9\u306B\u5831\u544A\u3059\u308B\u3002" },
		{ "quest.detail.herbs", L"\u8349\u836F", "HERBS", L"\u85AC\u8349" },
		{ "quest.detail.relic_shards", L"\u6587\u7269\u788E\u7247", "RELIC SHARDS", L"\u907A\u7269\u7834\u7247" },
		{ "quest.detail.bandits_defeated", L"\u51FB\u8D25\u5F3A\u76D7", "BANDITS DEFEATED", L"\u76D7\u8CCA\u8A0E\u4F10" },
		{ "quest.detail.expedition_provisions", L"\u8FDC\u5F81\u8865\u7ED9", "EXPEDITION PROVISIONS", L"\u9060\u5F81\u7269\u8CC7" },
		{ "quest.detail.survey_sites", L"\u8C03\u67E5", "SURVEY", L"\u8ABF\u67FB" },
		{ "quest.detail.threats", L"\u5A01\u80C1", "THREATS", L"\u8105\u5A01" },
		{ "quest.reward.preview", L"\u62A5\u916C\u9884\u89C8", "REWARD PREVIEW", L"\u5831\u916C\u4E88\u5B9A" },
		{ "quest.reward.ready", L"\u53EF\u9886\u53D6\u62A5\u916C", "REWARD READY", L"\u5831\u916C\u53D7\u53D6\u53EF" },
		{ "quest.reward.claimed", L"\u62A5\u916C\u5DF2\u9886\u53D6", "REWARD CLAIMED", L"\u5831\u916C\u53D7\u53D6\u6E08\u307F" },
		{ "currency.gold", L"\u91D1\u5E01", "GOLD", L"\u30B4\u30FC\u30EB\u30C9" },
		{ "reputation", L"\u58F0\u671B", "REPUTATION", L"\u8A55\u5224" },
		{ "map.legend.title", L"\u5730\u56FE\u56FE\u4F8B", "MAP LEGEND", L"\u30DE\u30C3\u30D7\u51E1\u4F8B" },
		{ "map.legend.settlement", L"\u805A\u843D / \u8BBE\u65BD", "SETTLEMENT / FACILITY", L"\u96C6\u843D / \u65BD\u8A2D" },
		{ "map.legend.adventure", L"\u63A2\u7D22\u5730\u70B9", "ADVENTURE SITE", L"\u63A2\u7D22\u5730\u70B9" },
		{ "map.legend.danger", L"\u5371\u9669\u5730\u70B9", "DANGER SITE", L"\u5371\u967A\u5730\u70B9" },
		{ "map.legend.resource", L"\u8D44\u6E90 / \u4F11\u6574", "RESOURCE / REST", L"\u8CC7\u6E90 / \u4F11\u606F" },
		{ "map.legend.waypoint", L"\u9053\u8DEF / \u5173\u53E3", "ROAD / GATE", L"\u9053\u8DEF / \u95A2\u6240" },
		{ "map.legend.ally", L"\u53CB\u519B\u961F\u4F0D", "ALLY PARTY", L"\u53CB\u8ECD\u90E8\u968A" },
		{ "map.legend.neutral", L"\u4E2D\u7ACB\u961F\u4F0D", "NEUTRAL PARTY", L"\u4E2D\u7ACB\u90E8\u968A" },
		{ "map.legend.enemy", L"\u654C\u5BF9\u961F\u4F0D", "HOSTILE PARTY", L"\u6575\u5BFE\u90E8\u968A" },
		{ "map.legend.player", L"\u73A9\u5BB6\u961F\u4F0D", "PLAYER PARTY", L"\u30D7\u30EC\u30A4\u30E4\u30FC\u90E8\u968A" },
		{ "map.strategic.title", L"\u4E16\u754C\u6218\u7565\u5730\u56FE", "WORLD STRATEGIC MAP", L"\u30EF\u30FC\u30EB\u30C9\u6226\u7565\u30DE\u30C3\u30D7" },
		{ "map.filters", L"\u5730\u56FE\u7B5B\u9009", "MAP FILTERS", L"\u30DE\u30C3\u30D7\u30D5\u30A3\u30EB\u30BF\u30FC" },
		{ "map.details", L"\u5BF9\u8C61\u8BE6\u60C5", "OBJECT DETAILS", L"\u5BFE\u8C61\u8A73\u7D30" },
		{ "map.known_intel", L"\u5DF2\u77E5\u60C5\u62A5", "KNOWN INTEL", L"\u65E2\u77E5\u60C5\u5831" },
		{ "map.members", L"\u6210\u5458", "MEMBERS", L"\u30E1\u30F3\u30D0\u30FC" },
		{ "map.danger", L"\u5371\u9669\u5EA6", "DANGER", L"\u5371\u967A\u5EA6" },
		{ "map.confidence", L"\u53EF\u4FE1\u5EA6", "CONFIDENCE", L"\u4FE1\u983C\u5EA6" },
		{ "map.filter.on", L"\u663E\u793A", "VISIBLE", L"\u8868\u793A" },
		{ "map.filter.off", L"\u9690\u85CF", "HIDDEN", L"\u975E\u8868\u793A" },
		{ "map.select_object", L"\u70B9\u9009\u5730\u533A\u3001\u5730\u70B9\u3001\u961F\u4F0D\u6216\u60C5\u62A5\u67E5\u770B\u8BE6\u60C5\u3002", "SELECT A REGION, SITE, PARTY, OR INTEL MARKER FOR DETAILS.", L"\u5730\u57DF\u3001\u62E0\u70B9\u3001\u90E8\u968A\u3001\u60C5\u5831\u3092\u9078\u629E\u3059\u308B\u3068\u8A73\u7D30\u3092\u8868\u793A\u3057\u307E\u3059\u3002" },
		{ "map.no_objects", L"\u5F53\u524D\u7B5B\u9009\u4E0B\u6CA1\u6709\u53EF\u89C1\u5BF9\u8C61\u3002", "NO VISIBLE OBJECTS MATCH THE CURRENT FILTERS.", L"\u73FE\u5728\u306E\u30D5\u30A3\u30EB\u30BF\u30FC\u306B\u4E00\u81F4\u3059\u308B\u5BFE\u8C61\u306F\u3042\u308A\u307E\u305B\u3093\u3002" },
		{ "map.controls", L"\u9F20\u6807\u70B9\u9009\u76EE\u6807 / \u7B5B\u9009   A/D \u5207\u6362\u680F   W/S \u9009\u62E9   E \u5F00\u5173\u7B5B\u9009   M/ESC \u5173\u95ED", "CLICK TARGET / FILTER   A/D COLUMN   W/S SELECT   E TOGGLE FILTER   M/ESC CLOSE", L"\u30AF\u30EA\u30C3\u30AF\u3067\u5BFE\u8C61 / \u8868\u793A\u9078\u629E   A/D \u5217\u5207\u66FF   W/S \u9078\u629E   E \u8868\u793A\u5207\u66FF   M/ESC \u9589\u3058\u308B" },
		{ "map.controls.gamepad", L"\u5DE6\u6447\u6746 / \u65B9\u5411\u952E \u9009\u62E9   A \u5F00\u5173\u7B5B\u9009   B / VIEW \u5173\u95ED", "LEFT STICK / D-PAD SELECT   A TOGGLE FILTER   B / VIEW CLOSE", L"\u5DE6\u30B9\u30C6\u30A3\u30C3\u30AF / \u65B9\u5411\u30AD\u30FC \u9078\u629E   A \u8868\u793A\u5207\u66FF   B / VIEW \u9589\u3058\u308B" },
		{ "map.territories", L"\u52BF\u529B\u8FB9\u754C", "REGION AUTHORITIES", L"\u5730\u57DF\u52E2\u529B" },
		{ "map.major_faction", L"\u6240\u5C5E\u5927\u52BF\u529B", "MAJOR FACTION", L"\u6240\u5C5E\u5927\u52E2\u529B" },
		{ "map.local_authority", L"\u5730\u65B9\u6743\u5A01", "LOCAL AUTHORITY", L"\u5730\u65B9\u7D71\u6CBB\u7D44\u7E54" },
		{ "map.culture", L"\u6587\u5316\u5236\u5EA6", "CULTURE", L"\u6587\u5316\u5236\u5EA6" },
		{ "map.peoples", L"\u4E3B\u8981\u65CF\u7FA4", "PEOPLES", L"\u4E3B\u8981\u7A2E\u65CF" },
		{ "map.homeland", L"\u6838\u5FC3\u5730\u8C8C", "HOMELAND", L"\u4E3B\u8981\u5730\u8C8C" },
		{ "map.economy", L"\u751F\u4EA7\u4E0E\u8D44\u6E90", "ECONOMY", L"\u751F\u7523\u3068\u8CC7\u6E90" },
		{ "map.military", L"\u519B\u4E8B\u7ED3\u6784", "MILITARY", L"\u8ECD\u4E8B\u69CB\u9020" },
		{ "map.strategic_interest", L"\u6218\u7565\u5229\u76CA", "STRATEGIC INTEREST", L"\u6226\u7565\u5229\u76CA" },
		{ "map.accord", L"\u4E3B\u8981\u534F\u5B9A", "KEY ACCORD", L"\u4E3B\u8981\u5354\u5B9A" },
		{ "map.friction", L"\u4E3B\u8981\u6469\u64E6", "KEY FRICTION", L"\u4E3B\u8981\u6469\u64E6" },
		{ "map.territory_activity", L"\u52BF\u529B\u9886\u5185\u52A8\u6001", "TERRITORY ACTIVITY", L"\u52E2\u529B\u9818\u5185\u52D5\u5411" },
		{ "map.faction_state", L"\u52BF\u529B\u603B\u6001\u52BF", "FACTION STATE", L"\u52E2\u529B\u7DCF\u5408\u72B6\u614B" },
		{ "map.regional_state", L"\u5730\u533A\u72B6\u6001", "REGIONAL STATE", L"\u5730\u57DF\u72B6\u614B" },
		{ "map.site_cluster", L"\u5730\u70B9\u7FA4\u7EC4", "SITE CLUSTER", L"\u62E0\u70B9\u30AF\u30E9\u30B9\u30BF\u30FC" },
		{ "map.sites", L"\u5730\u70B9\u6570", "SITES", L"\u62E0\u70B9\u6570" },
		{ "map.zoom_to_inspect", L"\u62C9\u8FD1\u89C6\u89D2\u4EE5\u5C55\u5F00\u5404\u4E2A\u5730\u70B9\u3002", "ZOOM IN TO EXPAND INDIVIDUAL SITES.", L"\u8996\u70B9\u3092\u8FD1\u3065\u3051\u308B\u3068\u500B\u5225\u306E\u62E0\u70B9\u3092\u5C55\u958B\u3057\u307E\u3059\u3002" },
		{ "overworld.inventory", L"\u884C\u56CA", "PACK", L"\u8377\u7269" },
		{ "overworld.map", L"\u6218\u7565\u5730\u56FE", "STRATEGY", L"\u6226\u7565\u5730\u56F3" },
		{ "overworld.hud", L"\u754C\u9762\u6298\u53E0", "HUD", L"\u8868\u793A\u5207\u66FF" },
		{ "overworld.menu", L"\u7CFB\u7EDF", "SYSTEM", L"\u30B7\u30B9\u30C6\u30E0" },
		{ "overworld.day", L"\u7B2C %d \u65E5", "DAY %d", L"%d\u65E5\u76EE" },
		{ "overworld.party", L"\u961F\u4F0D", "PARTY", L"\u90E8\u968A" },
		{ "overworld.running", L"\u4E16\u754C\u8FD0\u884C\u4E2D", "WORLD RUNNING", L"\u4E16\u754C\u9032\u884C\u4E2D" }
	}};

	// Exact stable runtime labels are localized only at the player-facing UI edge.
	// Simulation state, save data, JSON, and event logs keep their English identifiers.
	constexpr GameUiLocalizedEntry kRuntimeCatalog[] = {
#define GEAR(id,en,zh,ja,icon,slot,kg,coins,mask,rough,metal,height,ao) {en,zh,en,ja},
#include "GearMaterialCatalog.inc"
#undef GEAR
		{ "Review Three Urgent Petitions", L"查看三份紧急申请", "Review Three Urgent Petitions", L"三件の緊急申請を確認" },
		{ "Compare the well, north watch, and market before stamping a route", L"盖章前比较水井、北门守备和市场的后果", "Compare the well, north watch, and market before stamping a route", L"捺印前に井戸、北門守備、市場の結果を比べる" },
		{ "Deliver Joint Schedule", L"递交联合日程", "Deliver Joint Schedule", L"共同日程を届ける" },
		{ "Deliver Red Priority Seal", L"递交红色优先章", "Deliver Red Priority Seal", L"赤い優先印を届ける" },
		{ "Water and workshops are waiting", L"饮水和工坊都在等你", "Water and workshops are waiting", L"飲み水と工房が待っている" },
		{ "The north road is losing patrol coverage", L"北路的巡逻覆盖正在下降", "The north road is losing patrol coverage", L"北街道の巡回範囲が低下している" },
		{ "Grain supply and prices are already moving", L"粮食供给和价格已经开始波动", "Grain supply and prices are already moving", L"穀物供給と価格はすでに動いている" },
		{ "The three urgent petitions are no longer waiting for a decision.", L"三份紧急申请已经不再等待决定。", "The three urgent petitions are no longer waiting for a decision.", L"三件の緊急申請はもう判断を待っていない。" },
		{ "You already stamped a priority route. Now honor it in town.", L"你已经盖下优先路线，现在去镇里兑现它。", "You already stamped a priority route. Now honor it in town.", L"優先経路には捺印済みだ。町で約束を果たそう。" },
		{ "That priority stamp does not exist.", L"这个优先章并不存在。", "That priority stamp does not exist.", L"その優先印は存在しない。" },
		{ "A joint round needs 4 gold for runners, seals, and three suspiciously identical lunches.", L"联合跑腿需要4金币，用于跑腿人、印章，以及三份可疑地一模一样的午餐。", "A joint round needs 4 gold for runners, seals, and three suspiciously identical lunches.", L"合同巡回には使い走り、印章、怪しいほど同じ昼食三つのため4金が必要だ。" },
		{ "You resigned loudly. Everyone heard you, which is more communication than this office usually receives.", L"你大声辞职了。每个人都听见了——这已经超过这个办公室平时的沟通量。", "You resigned loudly. Everyone heard you, which is more communication than this office usually receives.", L"大声で辞任した。全員に聞こえた。この役所の普段の連絡量より多い。" },
		{ "The well has your red priority seal. Deliver it to the wellkeeper before the ink dries.", L"水井拿到了你的红色优先章。趁墨没干，把它送给水井管理员。", "The well has your red priority seal. Deliver it to the wellkeeper before the ink dries.", L"井戸に赤い優先印を付けた。墨が乾く前に井戸番へ届けよう。" },
		{ "The north watch has your red priority seal. Take it to the gate guard.", L"北门守备拿到了你的红色优先章。把它送给城门守卫。", "The north watch has your red priority seal. Take it to the gate guard.", L"北門守備に赤い優先印を付けた。門衛へ届けよう。" },
		{ "The market has your red priority seal. Take it to the grain merchant.", L"市场拿到了你的红色优先章。把它送给粮食商人。", "The market has your red priority seal. Take it to the grain merchant.", L"市場に赤い優先印を付けた。穀物商人へ届けよう。" },
		{ "You funded a joint round. Visit the wellkeeper, north gate guard, and market merchant within three minutes.", L"你出资安排了联合跑腿。三分钟内拜访水井管理员、北门守卫和市场商人。", "You funded a joint round. Visit the wellkeeper, north gate guard, and market merchant within three minutes.", L"合同巡回に出資した。三分以内に井戸番、北門守衛、市場商人を訪ねよう。" },
		{ "The three urgent petitions are already settled.", L"三份紧急申请已经处理完了。", "The three urgent petitions are already settled.", L"三件の緊急申請はすでに処理済みだ。" },
		{ "Meet the ritual clerk and choose a priority before promising anything else.", L"先见仪式文书并选定优先事项，再向别人承诺。", "Meet the ritual clerk and choose a priority before promising anything else.", L"まず儀式書記に会い、優先事項を決めてから約束しよう。" },
		{ "Your chosen petition is moving. Two groups noticed that theirs is not, and Greenfall now knows what your red stamp means.", L"你选择的委托开始推进。另外两方也发现自己的没有——绿落镇现在知道你的红章意味着什么。", "Your chosen petition is moving. Two groups noticed that theirs is not, and Greenfall now knows what your red stamp means.", L"選んだ申請は動き出した。残る二者は自分の分が止まったと気づき、町は赤印の意味を知った。" },
		{ "This is not the route you stamped. The correct petitioner is still waiting.", L"这不是你盖章的路线，正确的申请人还在等。", "This is not the route you stamped. The correct petitioner is still waiting.", L"これは捺印した経路ではない。正しい申請者がまだ待っている。" },
		{ "This group already has its joint schedule. The other petitioners are still watching the clock.", L"这方已经拿到联合日程，其他申请人还在看着时间。", "This group already has its joint schedule. The other petitioners are still watching the clock.", L"ここには共同日程を渡した。他の申請者はまだ時計を見ている。" },
		{ "All three groups accepted one shared schedule. You spent every coin, kept every promise, and accidentally invented municipal planning.", L"三方接受了同一份日程。你花光金币、兑现承诺，还不小心发明了市政规划。", "All three groups accepted one shared schedule. You spent every coin, kept every promise, and accidentally invented municipal planning.", L"三者が同じ日程を受け入れた。全財産を使い、約束を守り、うっかり都市計画を発明した。" },
		{ "One joint schedule delivered. Keep moving before the remaining promises become historical documents.", L"一份联合日程已送达。继续跑，别让剩余承诺变成历史文献。", "One joint schedule delivered. Keep moving before the remaining promises become historical documents.", L"共同日程を一件届けた。残りの約束が歴史文書になる前に急ごう。" },
		{ "The red ink dried before the route moved. All three groups have filed a fourth urgent request: explain yourself.", L"路线还没动，红墨已经干了。三方共同提交了第四份紧急申请：请你解释。", "The red ink dried before the route moved. All three groups have filed a fourth urgent request: explain yourself.", L"経路が動く前に赤墨が乾いた。三者は第四の緊急申請を提出した。説明せよ。" },
		{ "Old Ruins Seeker Pella Slate - refusing another unpaid relic shift", L"旧遗迹探索者佩拉·石板——拒绝再接一班无薪遗物夜勤", "Old Ruins Seeker Pella Slate - refusing another unpaid relic shift", L"旧遺跡探索者ペラ・スレート――無給の遺物夜勤を拒否中" },
		{ "Pella Slate", L"佩拉·石板", "Pella Slate", L"ペラ・スレート" },
		{ "Human", L"人类", "Human", L"人間" },
		{ "PARTY", L"队伍", "PARTY", L"部隊" },
		{ "BATTLE CONTRACTS", L"战斗契约", "BATTLE CONTRACTS", L"戦闘契約" },
		{ "ENCOUNTER + LEGION", L"遭遇战 + 军团战", "ENCOUNTER + LEGION", L"遭遇戦 + 軍団戦" },
		{ "Open Combat Arena", L"进入战斗竞技场", "OPEN COMBAT ARENA", L"戦闘競技場へ入る" },
		{ "COMBAT ARENA IS NOT AVAILABLE.", L"战斗竞技场当前不可用。", "COMBAT ARENA IS NOT AVAILABLE.", L"戦闘競技場は現在利用できません。" },
		{ "COMBAT ARENA LOCAL SCENE IS NOT CALIBRATED.", L"战斗竞技场的本地场景尚未校准。", "COMBAT ARENA LOCAL SCENE IS NOT CALIBRATED.", L"戦闘競技場のローカルシーンが未調整です。" },
		{ "ANOTHER ENCOUNTER IS ALREADY ACTIVE.", L"已有另一场遭遇战正在进行。", "ANOTHER ENCOUNTER IS ALREADY ACTIVE.", L"別の遭遇戦がすでに進行中です。" },
		{ "Press E", L"按 E 互动", "Press E", L"Eで調べる" },
		{ "Choose encounter, legion, or siege. Three maps are available in siege.", L"选择遭遇战、军团战或攻守城战；攻守城战可选三张地图。", "CHOOSE ENCOUNTER, LEGION, OR SIEGE. THREE MAPS ARE AVAILABLE IN SIEGE.", L"遭遇戦・軍団戦・攻城戦を選択。攻城戦は3つの戦場から選べます。" },
		{ "Relic Field Scholar", L"遗物现场学者", "Relic Field Scholar", L"遺物現地学者" },
		{ "Review Pella's Field Partnership", L"查看佩拉的遗迹合伙契约", "Review Pella's Field Partnership", L"ペラの遺跡共同契約を確認" },
		{ "Propose Field Partnership", L"提出遗迹现场合伙", "Propose Field Partnership", L"現地共同契約を提案" },
		{ "Talk to Pella Slate", L"与佩拉·石板交谈", "Talk to Pella Slate", L"ペラ・スレートと話す" },
		{ "REVIEW PELLA'S FIELD PARTNERSHIP", L"查看佩拉的遗迹合伙契约", "REVIEW PELLA'S FIELD PARTNERSHIP", L"ペラの遺跡共同契約を確認" },
		{ "COMPARE OLD RUINS FIELD CONTRACTS", L"比较旧遗迹现场契约", "COMPARE OLD RUINS FIELD CONTRACTS", L"旧遺跡の現地契約を比較" },
		{ "RECRUIT PELLA · COMPARE FIELD CONTRACTS", L"招募佩拉 · 比较现场契约", "RECRUIT PELLA · COMPARE FIELD CONTRACTS", L"ペラを勧誘・現地契約を比較" },
		{ "Compare a paid wage, a physical research stake, or a binding share of later specimen sales.", L"比较直接付薪、实物研究投入，或具有约束力的后续样本销售分成。", "Compare a paid wage, a physical research stake, or a binding share of later specimen sales.", L"即金、実物研究出資、後日の標本売上分配を比較する。" },
		{ "FIELD PARTNERSHIP · PELLA SLATE", L"遗迹合伙契约 · 佩拉·石板", "FIELD PARTNERSHIP · PELLA SLATE", L"遺跡共同契約・ペラ・スレート" },
		{ "RELIC SHARDS", L"遗物碎片", "RELIC SHARDS", L"遺物片" },
		{ "CHOOSE WHAT THE FIELD CONTRACT COSTS", L"选择现场契约的真实代价", "CHOOSE WHAT THE FIELD CONTRACT COSTS", L"現地契約の実費を選ぶ" },
		{ "THE PERSON COUNTERSIGNING THE CONTRACT", L"亲自会签契约的人", "THE PERSON COUNTERSIGNING THE CONTRACT", L"契約へ副署する本人" },
		{ "OLD RUINS SITE SPECIALIST SLOT", L"旧遗迹现场专家席位", "OLD RUINS SITE SPECIALIST SLOT", L"旧遺跡現地専門枠" },
		{ "PAY 6 GOLD FIELD RETAINER", L"支付 6 金币现场聘金", "PAY 6 GOLD FIELD RETAINER", L"現地手当6ゴールドを支払う" },
		{ "Immediate professional wage | starting bond 3 | no later debt", L"立即支付专业报酬｜初始羁绊 3｜没有后续欠款", "Immediate professional wage | starting bond 3 | no later debt", L"即時の専門報酬｜初期絆3｜後払いなし" },
		{ "OFFER 1 OLD RUINS RELIC SHARD", L"提供 1 枚旧遗迹遗物碎片", "OFFER 1 OLD RUINS RELIC SHARD", L"旧遺跡の遺物片を1個提供" },
		{ "Physical research stake | starting bond 6 | strongest assay strike", L"实物研究投入｜初始羁绊 6｜最强鉴定打击", "Physical research stake | starting bond 6 | strongest assay strike", L"実物研究出資｜初期絆6｜最強の鑑定打撃" },
		{ "PROMISE FIRST 6 GOLD OF SPECIMEN SALES", L"承诺先付样本销售所得的 6 金币", "PROMISE FIRST 6 GOLD OF SPECIMEN SALES", L"標本売上の最初の6ゴールドを約束" },
		{ "No cost now | later material sales pay Pella first | support improves when settled", L"现在不付钱｜后续材料销售优先付给佩拉｜结清后支援强化", "No cost now | later material sales pay Pella first | support improves when settled", L"今は無料｜後の素材売却でペラへ優先支払｜完済後に支援強化" },
		{ "KEEP THIS A PROFESSIONAL CONVERSATION", L"暂时只谈工作，不签契约", "KEEP THIS A PROFESSIONAL CONVERSATION", L"今回は業務相談だけにする" },
		{ "No contract is signed. Pella remains at the Old Ruins entrance with her own work.", L"不签订契约。佩拉继续留在旧遗迹入口处理自己的工作。", "No contract is signed. Pella remains at the Old Ruins entrance with her own work.", L"契約は結ばない。ペラは旧遺跡入口で自分の仕事を続ける。" },
		{ "Complete the Hero's First Invoice and reach level 2 before proposing another field contract.", L"先完成“勇者的第一张发票”并升到 2 级，才能提出新的现场契约。", "Complete the Hero's First Invoice and reach level 2 before proposing another field contract.", L"『勇者の最初の請求書』を完了し、レベル2になってから新たな現地契約を提案する。" },
		{ "Pella has already countersigned one permanent field contract.", L"佩拉已经会签了一份永久现场契约。", "Pella has already countersigned one permanent field contract.", L"ペラは恒久現地契約へすでに副署している。" },
		{ "A properly paid field retainer needs 6 gold.", L"一份按规矩付薪的现场聘约需要 6 金币。", "A properly paid field retainer needs 6 gold.", L"正規の現地手当には6ゴールド必要。" },
		{ "Bring one physical Old Ruins relic shard as a research sample.", L"带来 1 枚真实的旧遗迹遗物碎片作为研究样本。", "Bring one physical Old Ruins relic shard as a research sample.", L"研究標本として旧遺跡の遺物片を1個持参する。" },
		{ "Pella will discuss partnership after one witnessed expedition and its filed report.", L"完成一次有人见证的远征并提交报告后，佩拉才会讨论合伙。", "Pella will discuss partnership after one witnessed expedition and its filed report.", L"一度の立会遠征と報告提出後、ペラは共同契約を相談する。" },
		{ "Ready to compare a paid retainer, a physical research sample, or a future publication share.", L"可以比较付薪聘约、实物研究样本，或未来发表分成。", "Ready to compare a paid retainer, a physical research sample, or a future publication share.", L"有給契約、実物研究標本、将来の発表分配を比較できる。" },
		{ "Paid field partner | no outstanding wage | Old Ruins support active", L"已付薪现场合伙人｜没有欠薪｜旧遗迹支援已启用", "Paid field partner | no outstanding wage | Old Ruins support active", L"有給現地パートナー｜未払いなし｜旧遺跡支援有効" },
		{ "Relic-backed research partner | strongest assay strike | Old Ruins support active", L"遗物出资研究合伙人｜最强鉴定打击｜旧遗迹支援已启用", "Relic-backed research partner | strongest assay strike | Old Ruins support active", L"遺物出資研究パートナー｜最強鑑定打撃｜旧遺跡支援有効" },
		{ "Co-author in arrears | first 6 gold of material sales pays Pella", L"欠款中的共同作者｜材料销售前 6 金币优先付给佩拉", "Co-author in arrears | first 6 gold of material sales pays Pella", L"未払い共同著者｜素材売上の最初の6ゴールドをペラへ支払う" },
		{ "Co-author paid in full | improved assay rhythm | Old Ruins support active", L"共同作者已结清｜鉴定节奏强化｜旧遗迹支援已启用", "Co-author paid in full | improved assay rhythm | Old Ruins support active", L"共同著者へ完済｜鑑定間隔改善｜旧遺跡支援有効" },
		{ "Pella follows only inside Old Ruins, stays behind the player, and attacks only after you commit to a real fight.", L"佩拉只在旧遗迹内跟随，保持在玩家后方，并且只会在你真正开战后攻击。", "Pella follows only inside Old Ruins, stays behind the player, and attacks only after you commit to a real fight.", L"ペラは旧遺跡内だけ同行し、後方を保ち、あなたが実戦を始めてから攻撃する。" },
		{ "Pella supports your Old Ruins fights from the rear line; she withdraws instead of clearing the dungeon for you.", L"佩拉从后排支援旧遗迹战斗；她会撤退，不会替你清空地牢。", "Pella supports your Old Ruins fights from the rear line; she withdraws instead of clearing the dungeon for you.", L"ペラは後方から旧遺跡戦を支援する。代わりに攻略せず撤退する。" },
		{ "Archaeology rank 3 | 14-damage relic assay every 1.8 seconds", L"考古学 3 阶｜每 1.8 秒造成 14 点遗物鉴定伤害", "Archaeology rank 3 | 14-damage relic assay every 1.8 seconds", L"考古学3｜1.8秒ごとに遺物鑑定14ダメージ" },
		{ "Archaeology rank 2 | 10-damage assay every 2.35 seconds until paid", L"考古学 2 阶｜结清前每 2.35 秒造成 10 点鉴定伤害", "Archaeology rank 2 | 10-damage assay every 2.35 seconds until paid", L"考古学2｜完済まで2.35秒ごとに鑑定10ダメージ" },
		{ "Archaeology rank 2 | 12-damage paid assay every 2 seconds", L"考古学 2 阶｜结清后每 2 秒造成 12 点鉴定伤害", "Archaeology rank 2 | 12-damage paid assay every 2 seconds", L"考古学2｜完済後2秒ごとに鑑定12ダメージ" },
		{ "Archaeology rank 2 | 11-damage field assay every 2.1 seconds", L"考古学 2 阶｜每 2.1 秒造成 11 点现场鉴定伤害", "Archaeology rank 2 | 11-damage field assay every 2.1 seconds", L"考古学2｜2.1秒ごとに現地鑑定11ダメージ" },
		{ "Connected survey staff | slate folio | field ward kit", L"连体测绘杖｜石板档案册｜现场护符包", "Connected survey staff | slate folio | field ward kit", L"連結測量杖｜石板資料帳｜現地結界キット" },
		{ "Fit | refuses unpaid overtime", L"状态良好｜拒绝无薪加班", "Fit | refuses unpaid overtime", L"健康｜無給残業を拒否" },
		{ "Travelling under protest until the byline stops being theoretical", L"署名权益落到实处前，她会一边抗议一边同行", "Travelling under protest until the byline stops being theoretical", L"著者名が実益になるまで抗議しながら同行" },
		{ "Contract countersigned | professional suspicion under control", L"契约已会签｜职业性怀疑暂时可控", "Contract countersigned | professional suspicion under control", L"契約副署済み｜職業的疑念は制御中" },
		{ "Interested, provided the word 'partner' survives the payment section", L"她有兴趣——前提是“合伙人”三个字能活过付款条款", "Interested, provided the word 'partner' survives the payment section", L"『共同者』の語が支払条項を生き残るなら興味あり" },
		{ "Protesting until the promised byline is paid", L"承诺的署名分成结清前持续抗议", "Protesting until the promised byline is paid", L"約束した著者分配の完済まで抗議中" },
		{ "Contract signed | professional suspicion contained", L"契约已签｜职业性怀疑暂时收敛", "Contract signed | professional suspicion contained", L"契約済み｜職業的疑念は抑制中" },
		{ "Interested if 'partner' survives the payment section", L"只要“合伙人”能活过付款条款，她就有兴趣", "Interested if 'partner' survives the payment section", L"『共同者』が支払条項を生き残るなら興味あり" },
		{ "Archaeology 3 | relic assay 14 damage / 1.8 seconds", L"考古 3 阶｜遗物鉴定 14 伤害／1.8 秒", "Archaeology 3 | relic assay 14 damage / 1.8 seconds", L"考古学3｜遺物鑑定14ダメージ／1.8秒" },
		{ "Archaeology 2 | unpaid assay 10 damage / 2.35 seconds", L"考古 2 阶｜欠款鉴定 10 伤害／2.35 秒", "Archaeology 2 | unpaid assay 10 damage / 2.35 seconds", L"考古学2｜未払鑑定10ダメージ／2.35秒" },
		{ "Archaeology 2 | paid assay 12 damage / 2 seconds", L"考古 2 阶｜结清鉴定 12 伤害／2 秒", "Archaeology 2 | paid assay 12 damage / 2 seconds", L"考古学2｜完済鑑定12ダメージ／2秒" },
		{ "Archaeology 2 | field assay 11 damage / 2.1 seconds", L"考古 2 阶｜现场鉴定 11 伤害／2.1 秒", "Archaeology 2 | field assay 11 damage / 2.1 seconds", L"考古学2｜現地鑑定11ダメージ／2.1秒" },
		{ "Protesting | byline share unpaid", L"抗议中｜署名分成未结清", "Protesting | byline share unpaid", L"抗議中｜著者分配が未払い" },
		{ "Signed | professional suspicion contained", L"已签约｜职业性怀疑暂时收敛", "Signed | professional suspicion contained", L"契約済み｜職業的疑念は抑制中" },
		{ "Interested | payment clause pending", L"有兴趣｜付款条款待确认", "Interested | payment clause pending", L"関心あり｜支払条項を確認中" },
		{ "Met at the Old Ruins entrance after a witnessed expedition", L"在一次有人见证的远征后，于旧遗迹入口结识", "Met at the Old Ruins entrance after a witnessed expedition", L"立会遠征後、旧遺跡入口で出会った" },
		{ "Prove the ruins are a workplace hazard with publishable evidence", L"用可发表的证据证明遗迹属于职业危害", "Prove the ruins are a workplace hazard with publishable evidence", L"発表可能な証拠で遺跡が職業上の危険だと証明する" },
		{ "Pella counts six coins twice, signs once, and joins every Old Ruins field shift without later wages.", L"佩拉把六枚金币数了两遍，只签了一次；之后每次旧遗迹现场班都不再另收工资。", "Pella counts six coins twice, signs once, and joins every Old Ruins field shift without later wages.", L"ペラは6枚を二度数え、一度署名し、以後の旧遺跡現地班へ追加賃金なしで参加する。" },
		{ "Pella accepts the shard as a real research stake. Her assay ward now has something specific to argue with.", L"佩拉把碎片视为真正的研究投入。她的鉴定护符终于有了具体争论对象。", "Pella accepts the shard as a real research stake. Her assay ward now has something specific to argue with.", L"ペラは遺物片を実物研究出資として受理。鑑定結界に具体的な論争相手ができた。" },
		{ "Pella accepts co-authorship and records six gold of future specimen proceeds in ink large enough to survive heroism.", L"佩拉接受共同署名，并用足以熬过勇者主义的大字记下未来样本收入中的六枚金币。", "Pella accepts co-authorship and records six gold of future specimen proceeds in ink large enough to survive heroism.", L"ペラは共同著者を受け、勇者行為にも消えない大字で将来標本収益6ゴールドを記す。" },
		{ "Choose one real field partnership contract.", L"选择一份真实有效的现场合伙契约。", "Choose one real field partnership contract.", L"実在する現地共同契約を一つ選ぶ。" },
		{ "Pella's assay seal finds a documented weakness instead of inventing one in the conclusion.", L"佩拉的鉴定印找到了有记录的弱点，没有把弱点编进结论里。", "Pella's assay seal finds a documented weakness instead of inventing one in the conclusion.", L"ペラの鑑定印は結論で捏造せず、記録された弱点を見つけた。" },
		{ "Pella's publication share is paid in full. Her field rhythm improves now that the footnote has stopped chasing you.", L"佩拉的发表分成已经结清。脚注不再追债后，她的现场节奏变快了。", "Pella's publication share is paid in full. Her field rhythm improves now that the footnote has stopped chasing you.", L"ペラの発表分配は完済。脚注の追跡が止まり、現地の手数が改善した。" },
		{ "Part of the specimen sale goes to Pella. Her ledger is smaller, though still capable of following you into a ruin.", L"样本销售的一部分付给了佩拉。账目变小了，但仍能一路跟你进遗迹。", "Part of the specimen sale goes to Pella. Her ledger is smaller, though still capable of following you into a ruin.", L"標本売上の一部をペラへ支払った。台帳は小さくなったが、まだ遺跡まで追ってくる。" },
		{ "Pella received her publication share in full; her field rhythm and your bond improved.", L"佩拉已收到全部发表分成；她的现场节奏和你们的羁绊都提高了。", "Pella received her publication share in full; her field rhythm and your bond improved.", L"ペラへ発表分配を完済。現地の手数と絆が向上した。" },
		{ "Pella received part of her publication share; the remaining specimen-sale debt is still recorded.", L"佩拉收到了部分发表分成；剩余样本销售欠款仍记录在案。", "Pella received part of her publication share; the remaining specimen-sale debt is still recorded.", L"ペラへ発表分配を一部支払った。残りの標本売上債務は記録中。" },
		{ "PELLA CHECKS THE PAYMENT CLAUSE, THE EXIT ROUTE, AND YOUR SPELLING.", L"佩拉正在检查付款条款、撤离路线，以及你的拼写。", "PELLA CHECKS THE PAYMENT CLAUSE, THE EXIT ROUTE, AND YOUR SPELLING.", L"ペラは支払条項、退路、そして綴りを確認している。" },
		{ "PELLA WITHDRAWS TO THE ENTRANCE. THE HERO STILL OWNS THIS FIGHT.", L"佩拉撤回入口。这个战斗仍由勇者负责。", "PELLA WITHDRAWS TO THE ENTRANCE. THE HERO STILL OWNS THIS FIGHT.", L"ペラは入口へ撤退。この戦いはまだ勇者の責任だ。" },
		{ "PELLA ASSAY: DOCUMENTED WEAKNESS. SHE SUPPORTS; YOU LEAD.", L"佩拉鉴定：弱点已记录。她负责支援，你负责领战。", "PELLA ASSAY: DOCUMENTED WEAKNESS. SHE SUPPORTS; YOU LEAD.", L"ペラ鑑定：弱点を記録。彼女は支援、指揮はあなた。" },
		{ "Old Ruins Duty Roster - the next shift name has weathered away", L"旧遗迹值班名册——下一班姓名已经风化", "Old Ruins Duty Roster - the next shift name has weathered away", L"旧遺跡当直名簿――次番の名前は風化している" },
		{ "Old Ruins Duty Altar - compare the maintenance seal", L"旧遗迹值班祭坛——核对维护印", "Old Ruins Duty Altar - compare the maintenance seal", L"旧遺跡当直祭壇――保守印を照合" },
		{ "Review the Relic Duty Shift", L"查看遗物值班责任", "Review the Relic Duty Shift", L"遺物当直の責任を確認" },
		{ "Return the Relic Duty Record", L"交回遗物值班记录", "Return the Relic Duty Record", L"遺物当直記録を返す" },
		{ "Compare four ways to own, evade, or transfer an ancient unpaid shift", L"比较承担、逃避或转交古代无薪班次的四种办法", "Compare four ways to own, evade, or transfer an ancient unpaid shift", L"古代の無給当直を負う、逃れる、渡す四案を比較" },
		{ "Pella will only countersign the evidence required by your chosen route", L"佩拉只会会签你所选路线要求的证据", "Pella will only countersign the evidence required by your chosen route", L"ペラは選んだ経路に必要な証拠だけ副署する" },
		{ "Forge the Next Shift Name", L"伪造下一班姓名", "Forge the Next Shift Name", L"次番の名前を偽造" },
		{ "Copy the Fallen Duty Roster", L"抄录倒塌的值班名册", "Copy the Fallen Duty Roster", L"倒れた当直名簿を写す" },
		{ "The blank line may be evidence, an escape route, or both", L"空白行可能是证据，也可能是逃生路线，或两者都是", "The blank line may be evidence, an escape route, or both", L"空欄は証拠か逃げ道、あるいは両方かもしれない" },
		{ "Compare the Maintenance Seal", L"核对维护印", "Compare the Maintenance Seal", L"保守印を照合" },
		{ "This is deeper inside the ruins and within hostile pressure", L"这里更深入遗迹，也进入了敌对压力范围", "This is deeper inside the ruins and within hostile pressure", L"遺跡の奥で、敵対圧力の範囲内にある" },
		{ "Audit the Guarded Seal Chest", L"核验守卫封印箱", "Audit the Guarded Seal Chest", L"守衛付き封印箱を監査" },
		{ "The audit is invalid while the actual bandit guard still controls it", L"真实劫匪守卫仍控制箱子时，核验无效", "The audit is invalid while the actual bandit guard still controls it", L"実際の盗賊守衛が支配中なら監査は無効" },
		{ "The Old Ruins duty ledger is no longer accepting a first-shift decision.", L"旧遗迹值班簿已不再接受首班决定。", "The Old Ruins duty ledger is no longer accepting a first-shift decision.", L"旧遺跡当直台帳は最初の当直判断をもう受け付けない。" },
		{ "The relic already carved your choice into the duty slate. Stone has an unhelpful cancellation policy.", L"遗物已经把你的选择刻进值班石板。石头的取消政策很不友好。", "The relic already carved your choice into the duty slate. Stone has an unhelpful cancellation policy.", L"遺物は選択を当直石板へ刻んだ。石の取消規定は融通が利かない。" },
		{ "That shift instruction does not exist on the slate.", L"石板上没有这条值班指示。", "That shift instruction does not exist on the slate.", L"その当直指示は石板に存在しない。" },
		{ "You cannot surrender a relic fragment that is no longer in your pack.", L"无法上交已经不在背包里的遗物碎片。", "You cannot surrender a relic fragment that is no longer in your pack.", L"荷物にない遺物片は提出できない。" },
		{ "Pella takes custody of the fragment. It stops vibrating in your pack and starts assigning her overtime instead.", L"佩拉接管了碎片。它不再在你的背包里震动，改为给她安排加班。", "Pella takes custody of the fragment. It stops vibrating in your pack and starts assigning her overtime instead.", L"ペラが遺物片を預かった。荷物の振動は止まり、代わりに彼女へ残業を割り当て始めた。" },
		{ "Compare the fallen duty roster with the central altar, then bring Pella an honest translation.", L"核对倒塌名册与中央祭坛，再把诚实译文带给佩拉。", "Compare the fallen duty roster with the central altar, then bring Pella an honest translation.", L"倒れた名簿と中央祭壇を照合し、誠実な訳をペラへ届ける。" },
		{ "The blank roster line is waiting for a fictional successor. Forge it, then return before the stone checks references.", L"名册空白行正在等待一个虚构接班人。伪造后趁石头核查履历前返回。", "The blank roster line is waiting for a fictional successor. Forge it, then return before the stone checks references.", L"名簿の空欄は架空の後任待ちだ。石が経歴照会する前に偽造して戻る。" },
		{ "You accepted the full shift. Audit the roster, altar, and guarded seal chest, then clock out with Pella.", L"你接下了完整班次。核验名册、祭坛和守卫封印箱，再找佩拉下班。", "You accepted the full shift. Audit the roster, altar, and guarded seal chest, then clock out with Pella.", L"全当直を引き受けた。名簿、祭壇、守衛箱を監査し、ペラと退勤する。" },
		{ "The relic shift has already left the first-day ledger.", L"遗物值班已经离开首日记录。", "The relic shift has already left the first-day ledger.", L"遺物当直は初日台帳から外れている。" },
		{ "Speak with Pella and choose who will own the ancient shift before altering the records.", L"先与佩拉交谈并决定谁承担古代班次，再修改记录。", "Speak with Pella and choose who will own the ancient shift before altering the records.", L"記録を変える前にペラと話し、古代当直を誰が負うか決める。" },
		{ "Pella checks the notebook. Required field records are still missing; the relic does not accept estimated archaeology.", L"佩拉检查了笔记本。必要现场记录仍有缺失；遗物不接受估算考古。", "Pella checks the notebook. Required field records are still missing; the relic does not accept estimated archaeology.", L"ペラがノートを確認した。必要な現地記録が不足し、遺物は概算考古を受け付けない。" },
		{ "Your translation proves the 'curse' is a maintenance rota. Pella signs as witness and the altar stops listing both of you as absent.", L"你的译文证明“诅咒”其实是维护轮班。佩拉作为见证人签字，祭坛也不再把你们列为旷工。", "Your translation proves the 'curse' is a maintenance rota. Pella signs as witness and the altar stops listing both of you as absent.", L"訳文で『呪い』が保守当番表だと判明。ペラが証人署名し、祭壇は二人を欠勤扱いしなくなった。" },
		{ "The slate accepts 'Senior Custodian Definitely Real'. Pella escapes the shift, but now knows exactly who forged the signature.", L"石板接受了“绝对真实的高级管理员”。佩拉逃过班次，但也清楚知道是谁伪造了签名。", "The slate accepts 'Senior Custodian Definitely Real'. Pella escapes the shift, but now knows exactly who forged the signature.", L"石板は『実在確実な上級管理人』を受理。ペラは当直を逃れたが、署名偽造者を正確に知った。" },
		{ "Roster, altar, and guarded seal agree: the ruins are stable for one shift. The relic stamps your overtime before anyone mentions pay.", L"名册、祭坛和守卫封印相互吻合：遗迹至少一班内稳定。还没人提薪水，遗物先盖好了你的加班章。", "Roster, altar, and guarded seal agree: the ruins are stable for one shift. The relic stamps your overtime before anyone mentions pay.", L"名簿、祭壇、守衛封印が一致し、一当直は安定。賃金の話より先に遺物が残業印を押した。" },
		{ "Only the full shift requires a guarded seal-chest audit.", L"只有完整值班要求核验守卫封印箱。", "Only the full shift requires a guarded seal-chest audit.", L"守衛付き封印箱の監査は全当直だけに必要だ。" },
		{ "OLD RUINS CHEST", L"旧遗迹封印箱", "OLD RUINS CHEST", L"旧遺跡の封印箱" },
		{ "ACCEPT REPORT AT NOTICE BOARD FIRST", L"先在看板接取遗物报告", "ACCEPT REPORT AT NOTICE BOARD FIRST", L"先に掲示板で遺物報告を受注" },
		{ "CHEST SEALED - DEFEAT SCOUT", L"封印未解——先击败斥候", "CHEST SEALED - DEFEAT SCOUT", L"封印中・先に斥候を倒す" },
		{ "OPEN SEALED CHEST", L"打开封印箱", "OPEN SEALED CHEST", L"封印箱を開ける" },
		{ "CHEST OPEN - RELIC OBTAINED", L"封印箱已开——遗物已取得", "CHEST OPEN - RELIC OBTAINED", L"開封済み・遺物を取得" },
		{ "CHEST ALREADY LOOTED", L"封印箱已被搜刮", "CHEST ALREADY LOOTED", L"封印箱は回収済み" },
		{ "Old Ruins Bandit Scout", L"旧遗迹强盗斥候", "OLD RUINS BANDIT SCOUT", L"旧遺跡の盗賊斥候" },
		{ "Old Ruins Rest Point", L"旧遗迹休整点", "Old Ruins Rest Point", L"旧遺跡の休憩所" },
		{ "Pella's field kit recovers health and stamina", L"佩拉的野战工具包可恢复生命与耐力", "Pella's field kit recovers health and stamina", L"ペラの野戦キットで体力とスタミナを回復" },
		{ "Old Ruins Rest Point - Pella's field kit recovers health and stamina", L"旧遗迹休整点——佩拉的野战工具包可恢复生命与耐力", "Old Ruins Rest Point - Pella's field kit recovers health and stamina", L"旧遺跡の休憩所——ペラの野戦キットで体力とスタミナを回復" },
		{ "Pella classifies your defeat as field research. Returning you to the rest point...", L"佩拉已将你的战败归类为“野外研究”。正在送你回休整点……", "Pella classifies your defeat as field research. Returning you to the rest point...", L"ペラはあなたの敗北を「現地調査」に分類した。休憩所へ返送中……" },
		{ "Pella's field kit restores you. The scout and sealed chest are still waiting.", L"佩拉的野战工具包让你恢复了。斥候和封印箱还在等你。", "Pella's field kit restores you. The scout and sealed chest are still waiting.", L"ペラの野戦キットで復帰。斟候と封印箱はまだ待っている。" },
		{ "Your chosen shortcut does not require the central altar. Going deeper only gives the lie more witnesses.", L"你选择的捷径不需要中央祭坛。继续深入只会给谎话增加更多见证者。", "Your chosen shortcut does not require the central altar. Going deeper only gives the lie more witnesses.", L"選んだ近道に中央祭壇は不要だ。奥へ行けば嘘の目撃者が増えるだけだ。" },
		{ "The bandit scout still controls the seal chest. Defeat the actual guard before calling this an audit.", L"劫匪斥候仍控制封印箱。先击败真实守卫，再把这称为核验。", "The bandit scout still controls the seal chest. Defeat the actual guard before calling this an audit.", L"盗賊斥候が封印箱を支配中だ。監査と呼ぶ前に実際の守衛を倒そう。" },
		{ "That object is not part of the duty record you accepted.", L"该物体不属于你接受的值班记录。", "That object is not part of the duty record you accepted.", L"その物は受けた当直記録に含まれない。" },
		{ "That record is already copied into the field notebook. Re-reading it will not create a second shift.", L"该记录已经抄进现场笔记。重复阅读不会制造第二个班次。", "That record is already copied into the field notebook. Re-reading it will not create a second shift.", L"その記録は現地ノートへ転記済み。読み直しても当直は増えない。" },
		{ "The required evidence agrees. Return to Pella before the relic invents a night shift.", L"必要证据相互吻合。趁遗物发明夜班前返回佩拉。", "The required evidence agrees. Return to Pella before the relic invents a night shift.", L"必要証拠が一致した。遺物が夜勤を発明する前にペラへ戻る。" },
		{ "The fallen roster names duties, not a curse. One line is blank enough to tempt bad ethics.", L"倒塌名册写的是职责，不是诅咒。其中一行空得足以诱惑职业道德。", "The fallen roster names duties, not a curse. One line is blank enough to tempt bad ethics.", L"倒れた名簿は呪いでなく職務を記す。一行の空欄が倫理を誘惑する。" },
		{ "The altar seal confirms a maintenance cycle and a very dead supervisor.", L"祭坛印确认了维护周期，以及一位死了很久的主管。", "The altar seal confirms a maintenance cycle and a very dead supervisor.", L"祭壇印は保守周期と、とうに死んだ監督者を確認する。" },
		{ "The guarded chest seal matches the roster. The full shift is ready to be signed out.", L"守卫箱封印与名册吻合。完整班次可以签退了。", "The guarded chest seal matches the roster. The full shift is ready to be signed out.", L"守衛箱の封印は名簿と一致。全当直を退勤署名できる。" },
		{ "The deadline passes. Pella takes the shift herself, returns limping, and invoices you for one historically significant bad decision.", L"期限已过。佩拉亲自接班，跛着回来，并向你开出一张具有历史意义的错误决定账单。", "The deadline passes. Pella takes the shift herself, returns limping, and invoices you for one historically significant bad decision.", L"期限切れ。ペラが自ら当直し、足を引きずって戻り、歴史的な悪判断一件を請求した。" },
		{ "Old Ruins Maintenance Shift Record", L"旧遗迹维护值班记录", "Old Ruins Maintenance Shift Record", L"旧遺跡保守当直記録" },
		{ "A translated stone-duty receipt proving the relic accepted your timesheet. The listed supervisor has been dead for nine centuries.", L"一份译出的石制值班收据，证明遗物接受了你的工时表。上面列出的主管已经去世九百年。", "A translated stone-duty receipt proving the relic accepted your timesheet. The listed supervisor has been dead for nine centuries.", L"遺物が勤務表を受理した証となる翻訳済み石製当直票。記載監督者は九百年前に死亡済み。" },
		{ "Translated and countersigned at the Old Ruins duty altar", L"在旧遗迹值班祭坛完成翻译与会签", "Translated and countersigned at the Old Ruins duty altar", L"旧遺跡当直祭壇で翻訳・副署済み" },
		{ "Review the Moonhorn Patient", L"查看月角幼兽病情", "Review the Moonhorn Patient", L"月角獣の患者を確認" },
		{ "Return the Patient Chart", L"交回幼兽病历", "Return the Patient Chart", L"患者カルテを返す" },
		{ "Compare treatment, trust, den return, and hunting-boundary consequences", L"比较治疗、信任、送归巢穴与猎界条款的后果", "Compare treatment, trust, den return, and hunting-boundary consequences", L"治療、信頼、帰巣、狩猟境界の結果を比較" },
		{ "Vessa will only close a chart after the chosen field steps are real", L"只有真正完成所选现场步骤，维莎才会结案", "Vessa will only close a chart after the chosen field steps are real", L"選んだ現場手順を実行して初めてヴェッサがカルテを閉じる" },
		{ "Clean and Treat the Wound", L"清洗并治疗伤口", "Clean and Treat the Wound", L"傷を洗浄して治療" },
		{ "Record the Bite Diagnosis", L"记录咬伤诊断", "Record the Bite Diagnosis", L"咬傷診断を記録" },
		{ "Offer a Hand and Begin Guiding", L"伸手示意并开始引导", "Offer a Hand and Begin Guiding", L"手を差し出し誘導開始" },
		{ "The patient can refuse, follow, remember, and bite; it is not a loot container", L"病人会拒绝、跟随、记住你，也会咬人；它不是战利品箱", "The patient can refuse, follow, remember, and bite; it is not a loot container", L"患者は拒み、従い、覚え、噛む。戦利品箱ではない" },
		{ "Collect Clean Treatment Water", L"收集干净的治疗用水", "Collect Clean Treatment Water", L"治療用の清水を汲む" },
		{ "The wound must be washed before 2 wild herbs are consumed", L"消耗2份野生草药前必须先清洗伤口", "The wound must be washed before 2 wild herbs are consumed", L"薬草2個を使う前に傷を洗う必要がある" },
		{ "Admit the Following Moonhorn", L"让跟随的月角幼兽进入围栏", "Admit the Following Moonhorn", L"同行する月角獣を囲いへ入れる" },
		{ "The patient must physically reach this pen with you", L"幼兽必须真的跟随你到达这里", "The patient must physically reach this pen with you", L"患者を実際にここまで連れてくる必要がある" },
		{ "Cut the Den Snare", L"割断巢穴套索", "Cut the Den Snare", L"巣の罠を切る" },
		{ "Prepare a safe destination before moving an injured patient", L"移动伤员前先准备安全目的地", "Prepare a safe destination before moving an injured patient", L"負傷した患者を動かす前に安全な行き先を用意" },
		{ "Return the Following Moonhorn", L"将跟随的月角幼兽送回巢穴", "Return the Following Moonhorn", L"同行する月角獣を巣へ帰す" },
		{ "Bring the patient into the cleared den before reporting", L"报告前把幼兽真正带进已清理的巢穴", "Bring the patient into the cleared den before reporting", L"報告前に患者を安全になった巣へ連れて入る" },
		{ "Negotiate the Hunting Line", L"谈判猎界线", "Negotiate the Hunting Line", L"狩猟境界を交渉" },
		{ "A safer road grants hunters a larger claim over the herd", L"更安全的道路意味着猎人获得更大的兽群猎权", "A safer road grants hunters a larger claim over the herd", L"安全な道の代償として狩人の群れへの権利が広がる" },
		{ "The moonhorn patient is no longer waiting for a first-day treatment plan.", L"月角幼兽已不再等待首日处置方案。", "The moonhorn patient is no longer waiting for a first-day treatment plan.", L"月角獣の患者は初日の処置案をもう待っていない。" },
		{ "The moonhorn patient has already left the first-day chart.", L"月角幼兽已经离开了首日病历。", "The moonhorn patient has already left the first-day chart.", L"月角獣の患者はすでに初日カルテから離れている。" },
		{ "The scout already accepted your treatment plan. Patients dislike mid-bite paperwork changes.", L"侦察员已经接受了处置方案。病人不喜欢咬到一半还改文书。", "The scout already accepted your treatment plan. Patients dislike mid-bite paperwork changes.", L"斥候は処置案を受理済み。患者は噛んでいる途中の書類変更を嫌う。" },
		{ "That treatment plan is not written on this patient's chart.", L"这份病历上没有写过这种处置方案。", "That treatment plan is not written on this patient's chart.", L"その処置案はこの患者のカルテには書かれていない。" },
		{ "Field treatment needs 2 wild herbs. Good intentions are not an antiseptic.", L"野外治疗需要2份野生草药。善意不能代替消毒药。", "Field treatment needs 2 wild herbs. Good intentions are not an antiseptic.", L"野外治療には薬草2個が必要。善意は消毒薬ではない。" },
		{ "Trust training needs the animal treat pouch. The patient has rejected imaginary snacks.", L"建立信任需要动物零食袋。病人拒绝了想象出来的零食。", "Trust training needs the animal treat pouch. The patient has rejected imaginary snacks.", L"信頼訓練には動物用餌袋が必要。患者は想像上の餌を拒否した。" },
		{ "The animal treat pouch is no longer in your pack.", L"动物零食袋已经不在你的背包里了。", "The animal treat pouch is no longer in your pack.", L"動物用餌袋はもう荷物の中にない。" },
		{ "Speak with the beastfolk scout and choose a treatment plan before handling the patient.", L"先与兽人侦察员交谈并选择处置方案，再接触幼兽。", "Speak with the beastfolk scout and choose a treatment plan before handling the patient.", L"患者に触れる前に獣人斥候と話し、処置案を選ぶ。" },
		{ "Fetch clean spring water, then use 2 herbs on the patient before returning to the scout.", L"先取干净泉水，再用2份草药治疗幼兽，之后返回侦察员。", "Fetch clean spring water, then use 2 herbs on the patient before returning to the scout.", L"清水を汲み、薬草2個で患者を治療してから斥候へ戻る。" },
		{ "The treats have the patient's attention. Earn its trust, lead it to the clinic pen, then return to the scout.", L"零食吸引了幼兽注意。赢得信任，把它带到诊疗围栏，再返回侦察员。", "The treats have the patient's attention. Earn its trust, lead it to the clinic pen, then return to the scout.", L"餌が患者の注意を引いた。信頼を得て診療囲いへ導き、斥候へ戻る。" },
		{ "Clear the den snare first, return for the patient, then guide it home before reporting to the scout.", L"先清理巢穴套索，折返接幼兽，引导它回家后再向侦察员报告。", "Clear the den snare first, return for the patient, then guide it home before reporting to the scout.", L"先に巣の罠を除き、患者の元へ戻り、家へ導いてから斥候へ報告する。" },
		{ "Diagnose the patient, carry the bite evidence to the boundary hunter, then bring the terms back to the scout.", L"诊断幼兽，把咬伤证据带给边界猎人，再把条款带回侦察员。", "Diagnose the patient, carry the bite evidence to the boundary hunter, then bring the terms back to the scout.", L"患者を診断し、咬傷証拠を境界の狩人へ運び、条件を斥候へ持ち帰る。" },
		{ "The scout checks the patient chart. A required field step is still blank, and teeth do not accept estimates.", L"侦察员检查病历。仍有必要现场步骤空白，牙齿不接受估算。", "The scout checks the patient chart. A required field step is still blank, and teeth do not accept estimates.", L"斥候がカルテを確認。必要な現場手順が空欄で、牙は概算を受け付けない。" },
		{ "Clean water is useful, but it is not the missing step in your chosen plan.", L"净水很有用，但它不是你所选方案中缺失的步骤。", "Clean water is useful, but it is not the missing step in your chosen plan.", L"清水は役立つが、選んだ処置案の不足手順ではない。" },
		{ "The den belongs to the herd. Your chosen plan does not require entering its boundary.", L"这处巢穴属于兽群。你选择的方案不需要跨入它们的边界。", "The den belongs to the herd. Your chosen plan does not require entering its boundary.", L"巣は群れのもの。選んだ処置案にその境界へ入る必要はない。" },
		{ "The snare is clear. Return for the patient before calling the den occupied.", L"套索已清除。先回去接幼兽，别提前在病房登记上写“已入住”。", "The snare is clear. Return for the patient before calling the den occupied.", L"罠は解除済み。巣を使用中と呼ぶ前に患者を迎えに戻る。" },
		{ "The wound is muddy. Fetch clean spring water before spending the herbs.", L"伤口沾满泥污。消耗药草前先去取干净泉水。", "The wound is muddy. Fetch clean spring water before spending the herbs.", L"傷口は泥まみれ。薬草を使う前に清水を汲む。" },
		{ "Treatment still needs 2 wild herbs. The moonhorn has eaten none of the paperwork.", L"治疗仍需2份野生药草。月角幼兽一张文书也没吃，所以不能抵药费。", "Treatment still needs 2 wild herbs. The moonhorn has eaten none of the paperwork.", L"治療にはまだ薬草2個が必要。月角獣は書類を一枚も食べていない。" },
		{ "Clear the snare at the den before asking an injured patient to follow you there.", L"让受伤幼兽跟你去巢穴前，先清除那里的套索。", "Clear the snare at the den before asking an injured patient to follow you there.", L"負傷した患者に同行を求める前に、巣の罠を外す。" },
		{ "A clinic pen cannot admit a patient who has not agreed to follow you.", L"诊疗围栏不能收治尚未同意跟随你的幼兽。", "A clinic pen cannot admit a patient who has not agreed to follow you.", L"同行に同意していない患者を診療囲いに収容できない。" },
		{ "The hunters want a real diagnosis before drawing a boundary around someone else's habitat.", L"猎人想在别人的栖息地周围画界前，先要一份真正的诊断。", "The hunters want a real diagnosis before drawing a boundary around someone else's habitat.", L"他者の生息地に境界を引く前に、狩人は本物の診断を求めている。" },
		{ "That object is not part of the patient plan you accepted.", L"那个物件不在你接受的幼兽处置方案里。", "That object is not part of the patient plan you accepted.", L"その物件は受け入れた患者処置案に含まれない。" },
		{ "That field step is already signed. Repeating it will not make the patient twice as treated.", L"这一现场步骤已签字。再做一次不会让幼兽得到双倍治疗。", "That field step is already signed. Repeating it will not make the patient twice as treated.", L"その現場手順は署名済み。繰り返しても患者が二倍治療されるわけではない。" },
		{ "The field plan is complete. Return to the scout before the patient learns to bill overtime.", L"现场方案已完成。趁幼兽学会申报加班费前回去找侦察员。", "The field plan is complete. Return to the scout before the patient learns to bill overtime.", L"現場処置は完了。患者が残業代を請求する前に斥候へ戻る。" },
		{ "The fever breaks. The moonhorn keeps its distance, but leaves one careful hoofprint beside your clinic tag.", L"高烧退了。月角幼兽仍保持距离，却在你的诊疗牌旁留下一个谨慎的蹄印。", "The fever breaks. The moonhorn keeps its distance, but leaves one careful hoofprint beside your clinic tag.", L"熱が下がった。月角獣は距離を保ちつつ、診療札の横へ慎重な蹄跡を残した。" },
		{ "The moonhorn chooses your heel over the forest. The scout calls it a bond; the patient calls it a lifetime snack contract.", L"月角幼兽选择跟着你而不是回森林。侦察员称之为羁绊，病人称之为终身零食合同。", "The moonhorn chooses your heel over the forest. The scout calls it a bond; the patient calls it a lifetime snack contract.", L"月角獣は森よりあなたの後ろを選んだ。斥候は絆、患者は終身餌契約と呼ぶ。" },
		{ "The cub reaches its den without the snare. Its herd answers from the trees, and the scout quietly upgrades you from bait to clinician.", L"幼兽安全回到没有套索的巢穴。兽群从林间回应，侦察员默默把你从诱饵升级成了临床人员。", "The cub reaches its den without the snare. Its herd answers from the trees, and the scout quietly upgrades you from bait to clinician.", L"幼獣は罠のない巣へ到着。群れが森から応え、斥候はあなたを囮から臨床員へ昇格させた。" },
		{ "The hunters mark a safe road and a broader hunting claim. Travelers gain a corridor; the moonhorn herd loses an argument it never attended.", L"猎人标出了安全道路，也扩大了猎权。旅人得到通道；月角兽群输掉了一场从未被邀请参加的争论。", "The hunters mark a safe road and a broader hunting claim. Travelers gain a corridor; the moonhorn herd loses an argument it never attended.", L"狩人は安全な道と広い狩猟権を記した。旅人は通路を得て、月角獣の群れは欠席裁判に負けた。" },
		{ "The spring water is clean enough for wound care. Return to the moonhorn with 2 herbs.", L"泉水足够干净，可以处理伤口。带着2份草药返回幼兽身边。", "The spring water is clean enough for wound care. Return to the moonhorn with 2 herbs.", L"泉の水は傷の処置に使える。薬草2個を持って患者へ戻る。" },
		{ "The snare is cut and the den is safe. Return for the patient.", L"套索已割断，巢穴安全了。返回去接幼兽。", "The snare is cut and the den is safe. Return for the patient.", L"罠を切り、巣は安全になった。患者の元へ戻る。" },
		{ "The patient accepts your handling. Follow the chosen route while it still follows you.", L"幼兽接受了你的接触。趁它还愿意跟着，完成所选路线。", "The patient accepts your handling. Follow the chosen route while it still follows you.", L"患者は接触を受け入れた。同行している間に選んだ経路を進む。" },
		{ "The hunters accept a marked corridor and a broader claim. Bring those terms back to the scout.", L"猎人接受了标记通道，也获得更广的猎权。把条款带回侦察员。", "The hunters accept a marked corridor and a broader claim. Bring those terms back to the scout.", L"狩人は標識通路と広い権利を受け入れた。条件を斥候へ持ち帰る。" },
		{ "The moonhorn reaches the promised destination. Return to the scout for the handover.", L"月角幼兽到达了约定地点。返回侦察员处完成交接。", "The moonhorn reaches the promised destination. Return to the scout for the handover.", L"月角獣が目的地へ到着。斥候へ戻り引き渡す。" },
		{ "The deadline passes. The scout drags the moonhorn away and returns with a bite, a limp, and a very detailed complaint form.", L"期限已过。侦察员拖走幼兽，带着咬伤、跛腿和一份极其详细的投诉表回来。", "The deadline passes. The scout drags the moonhorn away and returns with a bite, a limp, and a very detailed complaint form.", L"期限切れ。斥候が月角獣を運び出し、咬傷と足の痛みと詳細な苦情票を持って戻った。" },
		{ "The hunters arrive first. The scout drags the moonhorn away and returns with a bite, a limp, and a very detailed complaint form.", L"猎人抢先到达。侦察员将月角幼兽拖离险地，回来时带着咬伤、跛腿和一份极其详细的投诉表。", "The hunters arrive first. The scout drags the moonhorn away and returns with a bite, a limp, and a very detailed complaint form.", L"狩人が先に到着。斥候は月角獣を運び出し、咬傷と足の痛みと詳細な苦情票を持って戻る。" },
		{ "Moonhorn Patient Care Tag", L"月角幼兽诊疗牌", "Moonhorn Patient Care Tag", L"月角獣患者の診療札" },
		{ "A bite-notched clinic tag proving the patient survived treatment. The patient added its own signature with one tooth.", L"带有咬痕缺口的诊疗牌，证明病人挺过了治疗。病人用一颗牙补上了自己的签名。", "A bite-notched clinic tag proving the patient survived treatment. The patient added its own signature with one tooth.", L"患者が治療を乗り越えた証の咬み跡付き診療札。患者は牙一本で署名を加えた。" },
		{ "Bite-signed after treating the Wild Forest moonhorn patient", L"治疗野林月角幼兽后由病人亲口签名", "Bite-signed after treating the Wild Forest moonhorn patient", L"野林の月角獣治療後、患者が牙で署名" },
		{ "Wild Forest Beastfolk Scout Vessa Reedstep", L"野林兽人侦察员维莎·苇步", "Wild Forest Beastfolk Scout Vessa Reedstep", L"野林の獣人斥候ヴェッサ・リードステップ" },
		{ "moonhorn patient handover", L"月角幼兽交接", "moonhorn patient handover", L"月角獣患者の引き渡し" },
		{ "Wild Forest Moonhorn Patient", L"野林月角幼兽患者", "Wild Forest Moonhorn Patient", L"野林の月角獣患者" },
		{ "diagnose, treat, or earn trust", L"诊断、治疗或赢得信任", "diagnose, treat, or earn trust", L"診断、治療、信頼獲得" },
		{ "Wild Forest Boundary Hunter Oren Pike", L"野林边界猎人奥伦·长矛", "Wild Forest Boundary Hunter Oren Pike", L"野林境界の狩人オレン・パイク" },
		{ "negotiate the hunting line", L"谈判猎界线", "negotiate the hunting line", L"狩猟境界を交渉" },
		{ "Wild Forest Clinic Spring", L"野林诊疗泉", "Wild Forest Clinic Spring", L"野林の診療泉" },
		{ "collect clean treatment water", L"收集干净治疗用水", "collect clean treatment water", L"治療用の清水を汲む" },
		{ "Wild Forest Clinic Pen", L"野林临时诊疗围栏", "Wild Forest Clinic Pen", L"野林の臨時診療囲い" },
		{ "admit a following moonhorn patient", L"接收跟随而来的月角幼兽", "admit a following moonhorn patient", L"同行する月角獣患者を収容" },
		{ "Wild Forest Moonhorn Den", L"野林月角兽巢穴", "Wild Forest Moonhorn Den", L"野林の月角獣の巣" },
		{ "clear snare or return patient", L"拆除套索或送回幼兽", "clear snare or return patient", L"罠を除く、または患者を帰す" },
		{ "Review Ley-Spark License", L"查看法脉火花执照", "Review Ley-Spark License", L"霊脈火花免許を確認" },
		{ "J casts the certified spell; high strain still causes backlash", L"按 J 施放已认证法术；负荷过高仍会反噬", "J casts the certified spell; high strain still causes backlash", L"Jで認定術式を発動。高負荷では今も反動が起きる" },
		{ "Choose a First-Spell Contract", L"选择第一份法术契约", "Choose a First-Spell Contract", L"最初の術式契約を選ぶ" },
		{ "Compare payment, damage, commitment, cooldown, and overload risk", L"比较费用、伤害、施法硬直、冷却与过载风险", "Compare payment, damage, commitment, cooldown, and overload risk", L"費用、威力、硬直、再使用、過負荷リスクを比較" },
		{ "Certify Ley Spark", L"认证法脉火花", "Certify Ley Spark", L"霊脈火花を認定" },
		{ "All three sigils are lit in order; Nib can countersign the license", L"三枚法印已按顺序点亮；尼布可以会签执照", "All three sigils are lit in order; Nib can countersign the license", L"三つの術印が順に点灯。ニブが免許へ副署できる" },
		{ "Review the Ley-Spark Practical", L"查看法脉火花实操考核", "Review the Ley-Spark Practical", L"霊脈火花の実技を確認" },
		{ "Press J and hit cyan, violet, then gold; let strain cool before it reaches 100", L"按 J 依次击中青、紫、金法印；负荷到 100 前先冷却", "Press J and hit cyan, violet, then gold; let strain cool before it reaches 100", L"Jで青、紫、金の順に命中。負荷100の前に冷ます" },
		{ "STABLE SCRIPT", L"稳定法式", "STABLE SCRIPT", L"安定術式" },
		{ "WILD CATALYST", L"野性催化", "WILD CATALYST", L"野生触媒" },
		{ "DEFERRED TUITION", L"延期学费", "DEFERRED TUITION", L"学費後払い" },
		{ "Needs 12 gold for ink, insurance, and one very judgmental stamp.", L"需要 12 金币购买墨水、保险和一枚极具批判性的印章。", "Needs 12 gold for ink, insurance, and one very judgmental stamp.", L"インク、保険、非常に批判的な印章に12ゴールド必要。" },
		{ "Needs 2 wild herbs. The syllabus calls the smoke educational.", L"需要 2 份野生草药。教学大纲称冒烟很有教育意义。", "Needs 2 wild herbs. The syllabus calls the smoke educational.", L"野草2個が必要。煙は教育的だとシラバスにある。" },
		{ "No payment today. Future-you inherits 45 gold of character-building debt.", L"今天无需付款。未来的你将继承 45 金币的“塑造人格”债务。", "No payment today. Future-you inherits 45 gold of character-building debt.", L"本日の支払いなし。未来の自分が人格形成用の借金45を相続。" },
		{ "STRAIN", L"魔力负荷", "STRAIN", L"魔力負荷" },
		{ "Ley Spark", L"法脉火花", "Ley Spark", L"霊脈火花" },
		{ "Ley Spark certified. Use combat-art slot J during local exploration or combat.", L"法脉火花已认证。在本地探索或战斗中按战技键 J 施放。", "Ley Spark certified. Use combat-art slot J during local exploration or combat.", L"霊脈火花を認定。地域探索や戦闘で戦技キーJを使う。" },
		{ "Resolve your first reincarnation trouble or reach level 2 before seeking an arcane license.", L"解决第一次转生麻烦或达到 2 级后，才能申请奥术执照。", "Resolve your first reincarnation trouble or reach level 2 before seeking an arcane license.", L"最初の転生トラブルを解決するかレベル2で魔術免許を申請できる。" },
		{ "Find Lecturer Nib Quillspark in the southeast Wild Forest ley hollow.", L"前往野林东南侧法脉洼地寻找尼布·羽火讲师。", "Find Lecturer Nib Quillspark in the southeast Wild Forest ley hollow.", L"野林南東の霊脈窪地でニブ・クイルスパーク講師を探す。" },
		{ "All three practice sigils hold. Return to Nib for certification.", L"三枚练习法印都已稳定。返回尼布处认证。", "All three practice sigils hold. Return to Nib for certification.", L"三つの練習術印が安定。ニブへ戻り認定を受ける。" },
		{ "Cast Ley Spark with J and strike the near, middle, then far sigil in order.", L"按 J 施放法脉火花，依次击中近、中、远法印。", "Cast Ley Spark with J and strike the near, middle, then far sigil in order.", L"Jで霊脈火花を発動し、近・中・遠の順で術印に当てる。" },
		{ "Ley Spark is still cooling. The safety form recommends patience in very small print.", L"法脉火花仍在冷却。安全表格用极小字号建议你保持耐心。", "Ley Spark is still cooling. The safety form recommends patience in very small print.", L"霊脈火花は再使用待ち。安全書類が極小文字で忍耐を勧めている。" },
		{ "Not enough stamina to cast Ley Spark.", L"体力不足，无法施放法脉火花。", "Not enough stamina to cast Ley Spark.", L"スタミナ不足で霊脈火花を発動できない。" },
		{ "Arcane overload! The shot veers, 8 health is singed, and the lecturer writes 'educational'.", L"奥术过载！法术偏射、灼伤 8 点生命，讲师在记录上写下“有教育意义”。", "Arcane overload! The shot veers, 8 health is singed, and the lecturer writes 'educational'.", L"魔力過負荷！弾道が逸れ、体力8を焦がし、講師は『教育的』と記録した。" },
		{ "Arcane overload: the shot veers and singes 8 health.", L"奥术过载：法术偏射，灼伤 8 点生命。", "Arcane overload: the shot veers and singes 8 health.", L"魔力過負荷：弾道が逸れ、体力8を焦がした。" },
		{ "Finish your first reincarnation trouble before signing an arcane safety waiver.", L"先解决第一次转生麻烦，才能签署奥术安全免责书。", "Finish your first reincarnation trouble before signing an arcane safety waiver.", L"最初の転生トラブルを解決してから魔術安全免責書へ署名する。" },
		{ "Your provisional casting license is already scorched, signed, and regrettably valid.", L"你的临时施法执照已经烧焦、签字，并且遗憾地仍然有效。", "Your provisional casting license is already scorched, signed, and regrettably valid.", L"仮免許は焦げ、署名済みで、残念ながら今も有効だ。" },
		{ "The lecturer has already filed your chosen contract. Even magic cannot unfile triplicate forms.", L"讲师已将所选契约归档。即使魔法也撤不回一式三份的表格。", "The lecturer has already filed your chosen contract. Even magic cannot unfile triplicate forms.", L"選んだ契約は提出済み。魔法でも三枚複写の書類は撤回できない。" },
		{ "The stable script costs 12 gold. The lecturer accepts coin, not heroic intent.", L"稳定法式需要 12 金币。讲师收钱，不收英雄气概。", "The stable script costs 12 gold. The lecturer accepts coin, not heroic intent.", L"安定術式は12ゴールド。講師が受け取るのは硬貨で、英雄心ではない。" },
		{ "The wild catalyst needs 2 herbs. Unlabeled pocket moss is not an approved substitute.", L"野性催化需要 2 份草药。口袋里没标签的苔藓不是批准替代品。", "The wild catalyst needs 2 herbs. Unlabeled pocket moss is not an approved substitute.", L"野生触媒には薬草2個が必要。無記名のポケット苔は代用品として未承認だ。" },
		{ "Stable script signed. Press J to cast; strike the near, middle, then far sigil.", L"稳定法式已签署。按 J 施法，依次击中近、中、远法印。", "Stable script signed. Press J to cast; strike the near, middle, then far sigil.", L"安定術式に署名。Jで発動し、近・中・遠の順で術印を撃つ。" },
		{ "Wild catalyst mixed. Your spell hits harder, chants longer, and voids several warranties.", L"野性催化已调配。法术更痛、吟唱更久，并使数项保修失效。", "Wild catalyst mixed. Your spell hits harder, chants longer, and voids several warranties.", L"野生触媒を調合。高威力、長い詠唱、複数の保証が無効になる。" },
		{ "Deferred tuition approved. The spell is fast, the strain is fierce, and the debt has excellent penmanship.", L"延期学费已批准。法术很快、负荷很凶，欠条字迹极其工整。", "Deferred tuition approved. The spell is fast, the strain is fierce, and the debt has excellent penmanship.", L"学費後払いを承認。術は速く、負荷は激しく、借用書の字だけは見事だ。" },
		{ "All practice sigils are stable. Return to Lecturer Nib for certification.", L"所有练习法印已经稳定。返回尼布讲师处认证。", "All practice sigils are stable. Return to Lecturer Nib for certification.", L"全練習術印が安定。ニブ講師へ戻り認定を受ける。" },
		{ "Arcane overload bends the shot away from the sigil. Let the violet strain bar cool.", L"奥术过载使法术偏离法印。让紫色负荷条先冷却。", "Arcane overload bends the shot away from the sigil. Let the violet strain bar cool.", L"魔力過負荷で弾道が術印から逸れた。紫の負荷ゲージを冷ます。" },
		{ "Wrong sigil order. Near first, then middle, then far; magic is bureaucracy with better lighting.", L"法印顺序错误。先近、再中、最后远；魔法只是灯光更好的官僚流程。", "Wrong sigil order. Near first, then middle, then far; magic is bureaucracy with better lighting.", L"術印の順番が違う。近、中、遠の順。魔法は照明の良い官僚制だ。" },
		{ "Near sigil bound. Step, aim, and take the middle sigil next.", L"近处法印已绑定。移动、瞄准，下一枚是中间法印。", "Near sigil bound. Step, aim, and take the middle sigil next.", L"近の術印を固定。移動して狙い、次は中の術印。" },
		{ "Middle sigil bound. The far sigil is now listening.", L"中间法印已绑定。远处法印现在开始认真听课了。", "Middle sigil bound. The far sigil is now listening.", L"中の術印を固定。遠の術印が耳を澄ませている。" },
		{ "Third sigil bound. Return to Lecturer Nib before the paperwork learns to move.", L"第三枚法印已绑定。趁文书学会走路前返回尼布讲师处。", "Third sigil bound. Return to Lecturer Nib before the paperwork learns to move.", L"三つ目を固定。書類が歩き出す前にニブ講師へ戻る。" },
		{ "The practical exam is incomplete. Bind the near, middle, and far sigils in order with J.", L"实操考核尚未完成。按 J 依次绑定近、中、远法印。", "The practical exam is incomplete. Bind the near, middle, and far sigils in order with J.", L"実技は未完了。Jで近・中・遠の順に術印を固定する。" },
		{ "Ley Spark certified. J now casts it beyond the lesson; the license confirms that all future accidents are educational.", L"法脉火花已认证。现在离开课堂也能按 J 施放；执照确认今后的事故都具有教育意义。", "Ley Spark certified. J now casts it beyond the lesson; the license confirms that all future accidents are educational.", L"霊脈火花を認定。授業外でもJで発動可能。今後の事故は全て教育目的と免許が保証する。" },
		{ "Ley-Spark Provisional Casting License", L"法脉火花临时施法执照", "Ley-Spark Provisional Casting License", L"霊脈火花仮免許" },
		{ "Permits one beginner spell and an unlimited number of educational accidents. The scorch mark is the lecturer's signature.", L"允许施放一种入门法术，以及不限次数的教育性事故。焦痕就是讲师签名。", "Permits one beginner spell and an unlimited number of educational accidents. The scorch mark is the lecturer's signature.", L"初級術式一つと無制限の教育的事故を許可。焦げ跡が講師の署名だ。" },
		{ "Signed after the Wild Forest ley-hollow practical exam", L"通过野林法脉洼地实操考试后签发", "Signed after the Wild Forest ley-hollow practical exam", L"野林の霊脈窪地実技試験後に署名" },
		{ "Wild Forest Ley Lecturer Nib Quillspark", L"野林法脉讲师尼布·羽火", "Wild Forest Ley Lecturer Nib Quillspark", L"野林の霊脈講師ニブ・クイルスパーク" },
		{ "first spell certification", L"第一种法术认证", "first spell certification", L"最初の術式認定" },
		{ "Warm Refuge", L"温暖避难所", "Warm Refuge", L"暖かな避難所" },
		{ "Trail Vault", L"旅途储藏屋", "Trail Vault", L"旅路の保管庫" },
		{ "Leaky Workshop", L"漏雨工坊", "Leaky Workshop", L"雨漏り工房" },
		{ "Use Warm Refuge", L"使用温暖避难所", "Use Warm Refuge", L"暖かな避難所を使う" },
		{ "Use Trail Vault", L"使用旅途储藏屋", "Use Trail Vault", L"旅路の保管庫を使う" },
		{ "Use Leaky Workshop", L"使用漏雨工坊", "Use Leaky Workshop", L"雨漏り工房を使う" },
		{ "Share the fire and fully recover", L"与同伴围炉休息并完全恢复", "Share the fire and fully recover", L"仲間と炉を囲み完全回復する" },
		{ "Check the dry cache (+5 kg capacity)", L"查看干燥储藏处（负重上限 +5 千克）", "Check the dry cache (+5 kg capacity)", L"乾いた保管箱を確認（容量+5kg）" },
		{ "Craft a Patchwork Ward Kit", L"制作一套拼补护具包", "Craft a Patchwork Ward Kit", L"継ぎ接ぎ守護具を作る" },
		{ "Review Repaired Part", L"查看已修好的部位", "Review Repaired Part", L"修理済み部分を確認" },
		{ "Inspect This Physical Defect", L"检查眼前的实际缺陷", "Inspect This Physical Defect", L"目の前の欠陥を調べる" },
		{ "Your next repair permanently defines the property", L"下一项维修将永久决定房产用途", "Your next repair permanently defines the property", L"次の修理で物件の用途が永久に決まる" },
		{ "Compare all three repairs; only the part under your hands can be fixed", L"比较三项维修；只有亲手检查的部位可以修复", "Compare all three repairs; only the part under your hands can be fixed", L"三つの修理を比較。手元で調べた部分だけ直せる" },
		{ "Persistent south-lane property", L"南巷永久房产", "Persistent south-lane property", L"南小路の恒久物件" },
		{ "South-Lane Half-House Roof Brace - inspect the rain problem", L"南巷半屋·屋顶支撑——检查漏雨问题", "South-Lane Half-House Roof Brace - inspect the rain problem", L"南小路の半屋・屋根支柱――雨漏りを調べる" },
		{ "South-Lane Half-House Hearth - inspect the smoke problem", L"南巷半屋·炉灶——检查排烟问题", "South-Lane Half-House Hearth - inspect the smoke problem", L"南小路の半屋・炉――煙の問題を調べる" },
		{ "South-Lane Half-House Door Lock - inspect the theft problem", L"南巷半屋·门锁——检查失窃问题", "South-Lane Half-House Door Lock - inspect the theft problem", L"南小路の半屋・錠前――盗難問題を調べる" },
		{ "Needs 1 slime gel and 1 monster material at the physical workshop.", L"需要在工坊现场投入 1 份史莱姆胶和 1 份魔物材料。", "Needs 1 slime gel and 1 monster material at the physical workshop.", L"工房でスライムジェル1個と魔物素材1個が必要。" },
		{ "This part is already repaired. Choose one remaining physical defect.", L"这个部位已经修好。请去选择一处尚未修复的实际缺陷。", "This part is already repaired. Choose one remaining physical defect.", L"ここは修理済み。残る実物の欠陥を一つ選ぶ。" },
		{ "Walk to this physical part of the half-house before repairing it.", L"维修前，请先走到半屋的这个实际部位。", "Walk to this physical part of the half-house before repairing it.", L"修理前に半屋の該当部分まで歩いて行く。" },
		{ "Needs 2 monster materials; hope is not load-bearing.", L"需要 2 份魔物材料；希望不能承重。", "Needs 2 monster materials; hope is not load-bearing.", L"魔物素材2個が必要。希望に耐荷重はない。" },
		{ "Needs 2 wild herbs for smoke-cleaning resin.", L"需要 2 份野生药草调制清烟树脂。", "Needs 2 wild herbs for smoke-cleaning resin.", L"煙取り樹脂に野草2個が必要。" },
		{ "Needs 1 bandit token and 5 gold at the door.", L"需要在门边投入 1 枚劫匪信物和 5 金币。", "Needs 1 bandit token and 5 gold at the door.", L"扉で山賊の印1個と5ゴールドが必要。" },
		{ "BRACE THE ROOF", L"加固屋顶", "BRACE THE ROOF", L"屋根を補強" },
		{ "CLEAN THE HEARTH", L"清理炉灶", "CLEAN THE HEARTH", L"炉を清掃" },
		{ "FORGE THE DOOR LOCK", L"锻造门锁", "FORGE THE DOOR LOCK", L"錠前を鍛造" },
		{ "The Greenfall clerk refuses to deed a ruin to someone who has not survived one documented local problem.", L"绿落镇书记员拒绝把废墟过户给尚未解决过一次有记录本地麻烦的人。", "The Greenfall clerk refuses to deed a ruin to someone who has not survived one documented local problem.", L"グリーンフォールの書記は、記録済みの地域問題を一件も生き延びていない者へ廃屋を譲らない。" },
		{ "The half-house already has two repairs. The third defect is protected by budget, tradition, and a very final signature.", L"半屋已经完成两项维修。第三处缺陷受到预算、传统和一枚终局签名的共同保护。", "The half-house already has two repairs. The third defect is protected by budget, tradition, and a very final signature.", L"半屋は二か所修理済み。三つ目の欠陥は予算と伝統と最終署名に守られている。" },
		{ "That is not one of the three surveyed defects.", L"那不是勘验记录中的三处缺陷之一。", "That is not one of the three surveyed defects.", L"それは調査済みの三つの欠陥に含まれない。" },
		{ "That repair is already holding. Repeated hammering is not a recognized housing benefit.", L"那项维修已经很牢固。反复敲打不属于被认可的住房福利。", "That repair is already holding. Repeated hammering is not a recognized housing benefit.", L"そこは既に直っている。繰り返し叩くことは住宅特典と認められない。" },
		{ "The roof brace needs 2 monster materials. Hope is not load-bearing.", L"屋顶支撑需要 2 份魔物材料。希望不能承重。", "The roof brace needs 2 monster materials. Hope is not load-bearing.", L"屋根支柱には魔物素材2個が必要。希望に耐荷重はない。" },
		{ "The hearth needs 2 herbs for smoke-cleaning resin. Ordinary weeds merely make indoor weather.", L"炉灶需要 2 份药草调制清烟树脂。普通杂草只会制造室内天气。", "The hearth needs 2 herbs for smoke-cleaning resin. Ordinary weeds merely make indoor weather.", L"炉の煙取り樹脂には薬草2個が必要。普通の草では室内に天候が生まれるだけだ。" },
		{ "The lock plate needs 1 bandit token and 5 gold. The smith will not accept a stern look as either.", L"锁板需要 1 枚劫匪信物和 5 金币。铁匠两样都不接受严肃的眼神代付。", "The lock plate needs 1 bandit token and 5 gold. The smith will not accept a stern look as either.", L"錠板には山賊の印1個と5ゴールドが必要。鍛冶屋は険しい目つきを代金に数えない。" },
		{ "Roof and hearth hold. The Warm Refuge is yours; even the rain now has to knock.", L"屋顶和炉灶都稳住了。温暖避难所归你；现在连雨水也得先敲门。", "Roof and hearth hold. The Warm Refuge is yours; even the rain now has to knock.", L"屋根と炉が整った。暖かな避難所はあなたのもの。雨でさえ今はノックが必要だ。" },
		{ "Roof and lock hold. The Trail Vault adds 5 kg of dry cache capacity and zero kg of indoor warmth.", L"屋顶和门锁都稳住了。旅途储藏屋增加 5 千克干燥储藏容量，以及 0 千克室内温暖。", "Roof and lock hold. The Trail Vault adds 5 kg of dry cache capacity and zero kg of indoor warmth.", L"屋根と錠前が整った。旅路の保管庫は乾燥容量を5kg増やし、室内の暖かさを0kg増やす。" },
		{ "Hearth and lock hold. The Leaky Workshop is secure, productive, and open to several parts of the sky.", L"炉灶和门锁都稳住了。漏雨工坊安全、高产，并向天空的若干部位开放。", "Hearth and lock hold. The Leaky Workshop is secure, productive, and open to several parts of the sky.", L"炉と錠前が整った。雨漏り工房は安全で生産的、そして空の数か所へ開放的だ。" },
		{ "The roof brace holds. Choose hearth or lock for the permanent second repair.", L"屋顶支撑已经稳固。选择炉灶或门锁作为永久的第二项维修。", "The roof brace holds. Choose hearth or lock for the permanent second repair.", L"屋根支柱は安定した。恒久的な二つ目として炉か錠前を選ぶ。" },
		{ "The hearth draws cleanly. Choose roof or lock for the permanent second repair.", L"炉灶已经顺畅排烟。选择屋顶或门锁作为永久的第二项维修。", "The hearth draws cleanly. Choose roof or lock for the permanent second repair.", L"炉の煙はきれいに抜ける。恒久的な二つ目として屋根か錠前を選ぶ。" },
		{ "The door lock bites. Choose roof or hearth for the permanent second repair.", L"门锁咬合牢固。选择屋顶或炉灶作为永久的第二项维修。", "The door lock bites. Choose roof or hearth for the permanent second repair.", L"錠前がしっかり噛み合った。恒久的な二つ目として屋根か炉を選ぶ。" },
		{ "Repair two physical defects before asking the remaining half of the house to provide a service.", L"先修复两处实际缺陷，再要求剩下半栋房子提供服务。", "Repair two physical defects before asking the remaining half of the house to provide a service.", L"残った半分の家に働かせる前に、実物の欠陥を二つ修理する。" },
		{ "The fire restores you and Nia. She approves of a roof that only leaks in one officially unmaintained place.", L"炉火让你和妮娅完全恢复。她认可这种只在一处官方未维护区域漏雨的屋顶。", "The fire restores you and Nia. She approves of a roof that only leaks in one officially unmaintained place.", L"炉火であなたとニアが全快。公式未整備区画一か所だけ雨漏りする屋根を彼女は評価した。" },
		{ "The fire restores you completely. The second cup remains reserved for a companion with questionable travel judgment.", L"炉火让你完全恢复。第二杯仍留给某位旅行判断值得怀疑的同伴。", "The fire restores you completely. The second cup remains reserved for a companion with questionable travel judgment.", L"炉火で完全回復。二杯目は旅の判断が怪しい仲間のために取ってある。" },
		{ "The dry cache is checked. Its permanent 5 kg capacity bonus is already reflected in your pack ledger.", L"干燥储藏处已检查。永久增加的 5 千克容量已记入背包账册。", "The dry cache is checked. Its permanent 5 kg capacity bonus is already reflected in your pack ledger.", L"乾いた保管箱を確認。恒久容量+5kgは既に荷物台帳へ反映済み。" },
		{ "The workshop needs 1 slime gel and 1 monster material. Rainwater is plentiful but structurally unhelpful.", L"工坊需要 1 份史莱姆胶和 1 份魔物材料。雨水很充足，但对结构毫无帮助。", "The workshop needs 1 slime gel and 1 monster material. Rainwater is plentiful but structurally unhelpful.", L"工房にはスライムジェル1個と魔物素材1個が必要。雨水は豊富だが構造上の助けにはならない。" },
		{ "The Leaky Workshop folds one Patchwork Ward Kit. The hole in the roof provided ventilation and editorial feedback.", L"漏雨工坊制作了 1 套拼补护具包。屋顶的洞负责通风和编辑意见。", "The Leaky Workshop folds one Patchwork Ward Kit. The hole in the roof provided ventilation and editorial feedback.", L"雨漏り工房が継ぎ接ぎ守護具を1個作成。屋根の穴は換気と編集意見を担当した。" },
		{ "Resolve your first reincarnation trouble or reach level 2 before claiming abandoned property.", L"解决第一次转生麻烦或达到 2 级后，才能认领废弃房产。", "Resolve your first reincarnation trouble or reach level 2 before claiming abandoned property.", L"最初の転生トラブルを解決するかレベル2で廃屋を取得できる。" },
		{ "Your two repairs are permanent. The third defect is now officially architectural character.", L"两项维修已经永久确定。第三处缺陷如今正式被称为建筑个性。", "Your two repairs are permanent. The third defect is now officially architectural character.", L"二つの修理は恒久確定。三つ目の欠陥は正式に建築的個性となった。" },
		{ "One repair holds. Walk to one remaining physical defect and choose the house you can live with.", L"一项维修已经稳固。走到一处剩余实际缺陷前，选择你能接受的房子。", "One repair holds. Walk to one remaining physical defect and choose the house you can live with.", L"一か所は修理済み。残る欠陥へ歩き、暮らせる家を選ぶ。" },
		{ "Inspect the roof brace, hearth, and door lock in person; only two repairs fit the first maintenance budget.", L"亲自检查屋顶支撑、炉灶和门锁；首期维修预算只够其中两项。", "Inspect the roof brace, hearth, and door lock in person; only two repairs fit the first maintenance budget.", L"屋根支柱、炉、錠前を現地確認。初回予算で直せるのは二つだけ。" },
		{ "Greenfall South-Lane Half-House Deed", L"绿落镇南巷半屋地契", "Greenfall South-Lane Half-House Deed", L"グリーンフォール南小路の半屋権利書" },
		{ "A clerk-stamped deed listing two repaired defects, one unrepaired truth, and no legal definition of indoor weather.", L"书记员盖章的地契，列有两处已修缺陷、一项未修真相，并且完全没有定义什么叫室内天气。", "A clerk-stamped deed listing two repaired defects, one unrepaired truth, and no legal definition of indoor weather.", L"修理済み二か所、未修理の真実一つ、室内天候の法的定義なしと記された書記印付き権利書。" },
		{ "Granted after repairing two defects in Greenfall's south-lane half-house", L"修复绿落镇南巷半屋两处缺陷后授予", "Granted after repairing two defects in Greenfall's south-lane half-house", L"グリーンフォール南小路の半屋を二か所修理して取得" },
		{ "Inspect the Unidentified Roadblade", L"检查未知路刃", "Inspect the Unidentified Roadblade", L"未鑑定の路刃を調べる" },
		{ "Assay the Unidentified Roadblade", L"鉴定未知路刃", "Assay the Unidentified Roadblade", L"未鑑定の路刃を鑑定する" },
		{ "Review the Bound Roadblade Proof", L"查看绑定路刃实战证明", "Review the Bound Roadblade Proof", L"拘束路刃の実戦証明を確認" },
		{ "One permanent route; rest or unequip scars an active field proof", L"只能永久选择一条路线；实战证明期间休息或卸装会留下伤痕", "One permanent route; rest or unequip scars an active field proof", L"選べる永久経路は一つ。実戦証明中の休息や解除で傷物化" },
		{ "Unidentified Roadblade Core", L"未知路刃核心", "Unidentified Roadblade Core", L"未鑑定の路刃核" },
		{ "Bound Roadblade", L"绑定路刃", "Bound Roadblade", L"拘束路刃" },
		{ "Ironford Oath-Ground Roadblade", L"铁炉誓约路刃", "Ironford Oath-Ground Roadblade", L"鉄炉の誓約路刃" },
		{ "Moonleaf Echo Roadblade", L"月叶回响路刃", "Moonleaf Echo Roadblade", L"月葉の残響路刃" },
		{ "Blood-Proof Roadblade", L"血证路刃", "Blood-Proof Roadblade", L"血証の路刃" },
		{ "Scarred Roadblade", L"伤痕路刃", "Scarred Roadblade", L"傷痕の路刃" },
		{ "A blade-shaped relic that refuses every test swing until someone signs a liability waiver in a dead language.", L"一件刀形遗物；在有人用死语言签署免责书前，它拒绝所有试挥。", "A blade-shaped relic that refuses every test swing until someone signs a liability waiver in a dead language.", L"死語で免責書へ署名されるまで試し振りを拒む、刃型の遺物。" },
		{ "The altar has accepted your pulse as collateral. Rest, defeat, or putting it down will count as a very personal laboratory result.", L"祭坛已收下你的脉搏作押金。休息、倒下或放下它，都会被算作非常私人的实验结果。", "The altar has accepted your pulse as collateral. Rest, defeat, or putting it down will count as a very personal laboratory result.", L"祭壇は脈拍を担保にした。休息、敗北、手放す行為は極めて個人的な実験結果となる。" },
		{ "Skyforge smiths grounded the relic's tantrums into a dependable edge. The warranty covers monsters, not heroic improvisation.", L"天炉铁匠把遗物的脾气磨成了可靠刀锋。保修涵盖怪物，不涵盖英雄式临场发挥。", "Skyforge smiths grounded the relic's tantrums into a dependable edge. The warranty covers monsters, not heroic improvisation.", L"天炉の鍛冶師が遺物の癇癪を堅実な刃へ研いだ。保証対象は怪物で、英雄的即興ではない。" },
		{ "Moonleaf reagents taught the blade to return wasted spell force. It still critiques your pronunciation through the hilt.", L"月叶试剂教会刀刃回收浪费的法力；它仍会通过刀柄批评你的发音。", "Moonleaf reagents taught the blade to return wasted spell force. It still critiques your pronunciation through the hilt.", L"月葉の試薬が無駄な術力の回収を教えた。柄を通じた発音批評は続いている。" },
		{ "The blade learned that courage is often just low health with good publicity. Its edge wakes when yours is nearly gone.", L"刀刃学会了：所谓勇气，往往只是宣传得当的低血量。你的命快没时，它才醒。", "The blade learned that courage is often just low health with good publicity. Its edge wakes when yours is nearly gone.", L"勇気とは宣伝上手な瀕死状態だと刃は学んだ。あなたの命が尽きかけると目覚める。" },
		{ "The failed proof left a crooked but usable edge. The altar calls this failure; village guards call it considerably better than a stick.", L"失败的证明留下了一把歪却能用的刀。祭坛称它为失败，村卫则称它比木棍强多了。", "The failed proof left a crooked but usable edge. The altar calls this failure; village guards call it considerably better than a stick.", L"失敗した証明は歪んでも使える刃を残した。祭壇は失敗、村衛は棒より大分ましと呼ぶ。" },
		{ "Choose an origin before claiming relic equipment.", L"选择出身后才能认领遗物装备。", "Choose an origin before claiming relic equipment.", L"遺物装備を取得する前に出自を選ぶ。" },
		{ "Reach level 2 before the Old Ruins chest recognizes you as an insured adventurer.", L"达到 2 级后，旧遗迹宝箱才承认你是投保过的冒险者。", "Reach level 2 before the Old Ruins chest recognizes you as an insured adventurer.", L"レベル2になると旧遺跡の箱が保険加入済み冒険者と認める。" },
		{ "Defeat the real Bandit Scout guarding the Old Ruins sealed chest.", L"击败看守旧遗迹封印箱的真实劫匪斥候。", "Defeat the real Bandit Scout guarding the Old Ruins sealed chest.", L"旧遺跡の封印箱を守る実在の山賊斥候を倒す。" },
		{ "Open the guarded sealed chest and recover its unidentified roadblade core.", L"开启有守卫的封印箱，取出其中的未知路刃核心。", "Open the guarded sealed chest and recover its unidentified roadblade core.", L"守られた封印箱を開け、未鑑定の路刃核を回収する。" },
		{ "Keep the Bound Roadblade equipped and defeat two real enemies without resting or falling.", L"持续装备绑定路刃，在不休息、不倒下的情况下亲手击败两名真实敌人。", "Keep the Bound Roadblade equipped and defeat two real enemies without resting or falling.", L"拘束路刃を装備し続け、休息も敗北もせず実敵を2体倒す。" },
		{ "The roadblade was dismantled. Its assay history remains in the guild ledger.", L"路刃已拆解；鉴定历史仍永久留在公会账册。", "The roadblade was dismantled. Its assay history remains in the guild ledger.", L"路刃は分解済み。鑑定履歴はギルド台帳に残る。" },
		{ "The assay is permanent. Equip the roadblade or dismantle it for one monster material.", L"鉴定结果永久有效。装备路刃，或将其拆成 1 份怪物材料。", "The assay is permanent. Equip the roadblade or dismantle it for one monster material.", L"鑑定結果は永久。路刃を装備するか、怪物素材1個へ分解する。" },
		{ "Choose one permanent assay: Ironford stability, Moonleaf spell echo, or the Old Ruins field proof.", L"选择一种永久鉴定：铁炉稳定、月叶法术回响，或旧遗迹实战证明。", "Choose one permanent assay: Ironford stability, Moonleaf spell echo, or the Old Ruins field proof.", L"永久鑑定を一つ選ぶ：鉄炉の安定、月葉の術式残響、旧遺跡の実戦証明。" },
		{ "The chest yields one Unidentified Roadblade Core. It refuses a test swing and recommends Ironford, Moonleaf, or a catastrophically sincere altar proof.", L"宝箱交出一枚未知路刃核心。它拒绝试挥，并推荐铁炉、月叶，或诚实得近乎灾难的祭坛证明。", "The chest yields one Unidentified Roadblade Core. It refuses a test swing and recommends Ironford, Moonleaf, or a catastrophically sincere altar proof.", L"箱から未鑑定の路刃核を一つ得た。試し振りを拒み、鉄炉、月葉、または破滅的に誠実な祭壇証明を勧める。" },
		{ "Ironford grounds the relic into an Oath-Ground Roadblade: steady damage, no mood swings, and a warranty written by someone still alive.", L"铁炉把遗物磨成誓约路刃：伤害稳定、没有情绪波动，保修书还是活人写的。", "Ironford grounds the relic into an Oath-Ground Roadblade: steady damage, no mood swings, and a warranty written by someone still alive.", L"鉄炉が遺物を誓約路刃へ研いだ。威力は安定、癇癪なし、保証書も生者が書いた。" },
		{ "Moonleaf coaxes an Echo Roadblade from the core. Equipped spells cost less stamina and strain, though the hilt now corrects your pronunciation.", L"月叶从核心中哄出一把回响路刃。装备后法术消耗和负荷更低，不过刀柄会纠正你的发音。", "Moonleaf coaxes an Echo Roadblade from the core. Equipped spells cost less stamina and strain, though the hilt now corrects your pronunciation.", L"月葉が核から残響路刃を引き出した。術の体力と負荷は減るが、柄が発音を訂正する。" },
		{ "The altar binds the core to both hands. Defeat two real enemies without resting, falling, or unequipping it; retreat remains possible, but the blade will remember.", L"祭坛把核心绑定到双手。不要休息、倒下或卸装，亲手击败两名真实敌人；你仍可撤退，但刀会记住。", "The altar binds the core to both hands. Defeat two real enemies without resting, falling, or unequipping it; retreat remains possible, but the blade will remember.", L"祭壇が核を両手へ拘束。休息、敗北、解除なしで実敵を2体倒す。撤退は可能だが刃は記憶する。" },
		{ "The Bound Roadblade records one real enemy. One more defeat remains; rest still voids the proof.", L"绑定路刃记录了一名真实敌人。还差一名；休息仍会使证明失败。", "The Bound Roadblade records one real enemy. One more defeat remains; rest still voids the proof.", L"拘束路刃が実敵一体を記録。あと一体。休息すれば証明は失敗する。" },
		{ "The second enemy falls. The altar releases a Blood-Proof Roadblade whose damage rises when your health drops below half.", L"第二名敌人倒下。祭坛释放出血证路刃；你的生命低于一半时，它的伤害会大幅上升。", "The second enemy falls. The altar releases a Blood-Proof Roadblade whose damage rises when your health drops below half.", L"二体目が倒れた。祭壇は血証路刃を解放。体力半分以下で威力が大きく上がる。" },
		{ "Rest breaks the field proof. The core hardens into a weaker Scarred Roadblade: failure kept usable, but not rerolled.", L"休息中断实战证明。核心固化成较弱的伤痕路刃：失败仍可使用，但不能重选。", "Rest breaks the field proof. The core hardens into a weaker Scarred Roadblade: failure kept usable, but not rerolled.", L"休息で実戦証明が破綻。核は弱い傷痕路刃へ硬化。失敗品は使えるが再抽選不可。" },
		{ "Defeat closes the field proof. The altar returns a Scarred Roadblade rather than deleting the attempt.", L"倒下会终止实战证明。祭坛返还一把伤痕路刃，而不是删除这次尝试。", "Defeat closes the field proof. The altar returns a Scarred Roadblade rather than deleting the attempt.", L"敗北で実戦証明は終了。祭壇は挑戦を消さず傷痕路刃を返す。" },
		{ "Putting down the Bound Roadblade closes the proof. Its scarred edge remains usable, and the failed result remains permanent.", L"放下绑定路刃会终止证明。留下的伤痕刀锋仍能使用，失败结果也永久保留。", "Putting down the Bound Roadblade closes the proof. Its scarred edge remains usable, and the failed result remains permanent.", L"拘束路刃を手放すと証明終了。傷ついた刃は使え、失敗結果も永久に残る。" },
		{ "The roadblade is dismantled into 1 monster material. Its permanent assay remains in the ledger, so the chest will not issue another.", L"路刃被拆成 1 份怪物材料。永久鉴定仍留在账册，因此宝箱不会再发一枚。", "The roadblade is dismantled into 1 monster material. Its permanent assay remains in the ledger, so the chest will not issue another.", L"路刃を怪物素材1個へ分解。永久鑑定は台帳に残るため、箱は新たな核を出さない。" },
		{ "MOVE FORWARD", L"\u5411\u524D\u79FB\u52A8", "MOVE FORWARD", L"\u524D\u9032" },
		{ "MOVE BACKWARD", L"\u5411\u540E\u79FB\u52A8", "MOVE BACKWARD", L"\u5F8C\u9000" },
		{ "MOVE LEFT", L"\u5411\u5DE6\u79FB\u52A8", "MOVE LEFT", L"\u5DE6\u79FB\u52D5" },
		{ "MOVE RIGHT", L"\u5411\u53F3\u79FB\u52A8", "MOVE RIGHT", L"\u53F3\u79FB\u52D5" },
		{ "JUMP", L"\u8DF3\u8DC3", "JUMP", L"\u30B8\u30E3\u30F3\u30D7" },
		{ "SPRINT", L"\u51B2\u523A", "SPRINT", L"\u30C0\u30C3\u30B7\u30E5" },
		{ "INTERACT", L"\u4EA4\u4E92", "INTERACT", L"\u8ABF\u3079\u308B" },
		{ "INVENTORY", L"\u884C\u56CA", "INVENTORY", L"\u8377\u7269" },
		{ "WORLD MAP", L"\u6218\u7565\u5730\u56FE", "STRATEGIC MAP", L"\u6226\u7565\u5730\u56F3" },
		{ "HUD DENSITY", L"\u754C\u9762\u6298\u53E0", "HUD DENSITY", L"\u8868\u793A\u5207\u66FF" },
		{ "WEAPON SLOT 1", L"\u6B66\u5668\u680F 1", "WEAPON SLOT 1", L"\u6B66\u5668\u30B9\u30ED\u30C3\u30C8 1" },
		{ "WEAPON SLOT 2", L"\u6B66\u5668\u680F 2", "WEAPON SLOT 2", L"\u6B66\u5668\u30B9\u30ED\u30C3\u30C8 2" },
		{ "LIGHT ATTACK", L"\u8F7B\u653B\u51FB", "LIGHT ATTACK", L"\u5F31\u653B\u6483" },
		{ "HEAVY ATTACK", L"\u91CD\u653B\u51FB", "HEAVY ATTACK", L"\u5F37\u653B\u6483" },
		{ "DODGE", L"\u95EA\u907F", "DODGE", L"\u56DE\u907F" },
		{ "DASH MODIFIER", L"\u51B2\u6B65\u4FEE\u9970\u952E", "DASH MODIFIER", L"\u30B9\u30C6\u30C3\u30D7\u4FEE\u98FE" },
		{ "LOCK ON", L"\u9501\u5B9A\u76EE\u6807", "LOCK ON", L"\u30ED\u30C3\u30AF\u30AA\u30F3" },
		{ "NEXT LOCK TARGET", L"\u5207\u6362\u9501\u5B9A\u76EE\u6807", "NEXT LOCK TARGET", L"\u30ED\u30C3\u30AF\u5BFE\u8C61\u5207\u66FF" },
		{ "COMBAT ART 1", L"\u6218\u6280 1", "COMBAT ART 1", L"\u6226\u6280 1" },
		{ "COMBAT ART 2", L"\u6218\u6280 2", "COMBAT ART 2", L"\u6226\u6280 2" },
		{ "COMBAT ART 3", L"\u6218\u6280 3", "COMBAT ART 3", L"\u6226\u6280 3" },
		{ "COMBAT ART 4", L"\u6218\u6280 4", "COMBAT ART 4", L"\u6226\u6280 4" },
		{ "DANGER", L"\u5371\u9669", "DANGER", L"\u5371\u967A" },
		{ "SUPPLY", L"\u4F9B\u5E94", "SUPPLY", L"\u4F9B\u7D66" },
		{ "SECURITY", L"\u6CBB\u5B89", "SECURITY", L"\u6CBB\u5B89" },
		{ "REQUESTS", L"\u59D4\u6258", "REQUESTS", L"\u4F9D\u983C" },
		{ "LAST VISITOR", L"\u6700\u8FD1\u8BBF\u5BA2", "LAST VISITOR", L"\u6700\u7D42\u8A2A\u554F\u8005" },
		{ "PARTIES", L"\u652F\u961F\u4F0D", "PARTIES", L"\u90E8\u968A" },
		{ "SAFE", L"\u5B89\u5168", "SAFE", L"\u5B89\u5168" },
		{ "FREIGHT OVERDUE", L"\u8D27\u8FD0\u903E\u671F", "FREIGHT OVERDUE", L"\u8CA8\u7269\u8F38\u9001\u9045\u5EF6" },
		{ "FREIGHT DUE", L"\u8D27\u8FD0\u5269\u4F59", "FREIGHT DUE", L"\u8CA8\u7269\u5230\u7740\u307E\u3067" },
		{ "ALLY GROUP NEARBY", L"\u9644\u8FD1\u6709\u53CB\u519B\u961F\u4F0D", "ALLY GROUP NEARBY", L"\u8FD1\u304F\u306B\u53CB\u8ECD\u90E8\u968A" },
		{ "NEUTRAL GROUP NEARBY", L"\u9644\u8FD1\u6709\u4E2D\u7ACB\u961F\u4F0D", "NEUTRAL GROUP NEARBY", L"\u8FD1\u304F\u306B\u4E2D\u7ACB\u90E8\u968A" },
		{ "HOSTILE GROUP NEARBY", L"\u9644\u8FD1\u6709\u654C\u5BF9\u961F\u4F0D", "HOSTILE GROUP NEARBY", L"\u8FD1\u304F\u306B\u6575\u5BFE\u90E8\u968A" },
		{ "ROUTE DANGER", L"\u9053\u8DEF\u5371\u9669\u60C5\u62A5", "ROUTE DANGER", L"\u8857\u9053\u5371\u967A\u60C5\u5831" },
		{ "ROUTE SAFE", L"\u9053\u8DEF\u5B89\u5168\u60C5\u62A5", "ROUTE SAFE", L"\u8857\u9053\u5B89\u5168\u60C5\u5831" },
		{ "CAMP RUMOR", L"\u8425\u5730\u4F20\u95FB", "CAMP RUMOR", L"\u91CE\u55B6\u5730\u306E\u5642" },
		{ "RESOURCE RUMOR", L"\u8D44\u6E90\u4F20\u95FB", "RESOURCE RUMOR", L"\u8CC7\u6E90\u306E\u5642" },
		{ "POI RUMOR", L"\u5730\u70B9\u4F20\u95FB", "POINT-OF-INTEREST RUMOR", L"\u5730\u70B9\u306E\u5642" },
		{ "HOSTILE RUMOR", L"\u654C\u60C5\u4F20\u95FB", "HOSTILE RUMOR", L"\u6575\u5F71\u306E\u5642" },
		{ "TALK TO PATROL", L"\u4E0E\u5DE1\u903B\u961F\u4EA4\u8C08", "TALK TO PATROL", L"\u5DE1\u56DE\u968A\u3068\u8A71\u3059" },
		{ "TALK TO CARAVAN", L"\u4E0E\u5546\u961F\u4EA4\u8C08", "TALK TO CARAVAN", L"\u968A\u5546\u3068\u8A71\u3059" },
		{ "ENGAGE ENCOUNTER", L"\u8FDB\u5165\u906D\u9047\u6218", "ENGAGE ENCOUNTER", L"\u906D\u9047\u6226\u3092\u958B\u59CB" },
		{ "ASSAULT STRONGHOLD", L"\u8FDB\u653B\u636E\u70B9", "ASSAULT STRONGHOLD", L"\u62E0\u70B9\u3092\u653B\u6483" },
		{ "SCOUT STRONGHOLD", L"\u4FA6\u5BDF\u636E\u70B9", "SCOUT STRONGHOLD", L"\u62E0\u70B9\u3092\u5075\u5BDF" },
		{ "GLASSGRAIN BORDER RUN", L"\u73BB\u7483\u7CAE\u8FB9\u5883\u8FD0\u8F93", "GLASSGRAIN BORDER RUN", L"\u30AC\u30E9\u30B9\u7A40\u7269\u306E\u56FD\u5883\u8F38\u9001" },
		{ "ESCORT TRADE - PROTECT THE MOVING CONVOY", L"\u62A4\u9001\u8D38\u6613 - \u4FDD\u62A4\u884C\u8FDB\u4E2D\u7684\u5546\u961F", "ESCORT TRADE - PROTECT THE MOVING CONVOY", L"\u8B77\u885B\u4EA4\u6613 - \u79FB\u52D5\u4E2D\u306E\u968A\u5546\u3092\u5B88\u308B" },
		{ "Stay close for 12 seconds and defeat the Freeblades. Improves trade, supply, and road safety.", L"\u8DDF\u968F\u5546\u961F 12 \u79D2\u5E76\u51FB\u8D25\u81EA\u7531\u5251\u5BA2\u3002\u6210\u529F\u540E\u63D0\u5347\u8D38\u6613\u3001\u4F9B\u5E94\u548C\u9053\u8DEF\u5B89\u5168\u3002", "Stay close for 12 seconds and defeat the Freeblades. Improves trade, supply, and road safety.", L"12\u79D2\u9593\u8B77\u885B\u3057\u3001\u30D5\u30EA\u30FC\u30D6\u30EC\u30A4\u30C9\u3092\u5012\u3059\u3002\u4EA4\u6613\u30FB\u4F9B\u7D66\u30FB\u8857\u9053\u5B89\u5168\u304C\u5411\u4E0A\u3059\u308B\u3002" },
		{ "ENFORCE SEIZURE - INTERCEPT THE CONVOY", L"\u6267\u884C\u6263\u62BC - \u622A\u505C\u5546\u961F", "ENFORCE SEIZURE - INTERCEPT THE CONVOY", L"\u5DEE\u3057\u62BC\u3055\u3048\u57F7\u884C - \u968A\u5546\u3092\u963B\u6B62" },
		{ "Win a real road battle before arrival. Raises Solkara security but damages Greenfall supply and bilateral standing.", L"\u5728\u5546\u961F\u5230\u8FBE\u524D\u8D62\u5F97\u771F\u5B9E\u7684\u9053\u8DEF\u6218\u6597\u3002\u7D22\u5C14\u5361\u6CBB\u5B89\u4E0A\u5347\uFF0C\u4F46\u7EFF\u843D\u9547\u4F9B\u5E94\u4E0E\u53CC\u8FB9\u5173\u7CFB\u53D7\u635F\u3002", "Win a real road battle before arrival. Raises Solkara security but damages Greenfall supply and bilateral standing.", L"\u5230\u7740\u524D\u306B\u8857\u9053\u6226\u3067\u52DD\u5229\u3059\u308B\u3002\u30BD\u30EB\u30AB\u30E9\u306E\u6CBB\u5B89\u306F\u4E0A\u304C\u308B\u304C\u3001\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u306E\u4F9B\u7D66\u3068\u4E21\u52E2\u529B\u306E\u95A2\u4FC2\u304C\u60AA\u5316\u3059\u308B\u3002" },
		{ "BROKER REROUTE", L"\u659F\u65CB\u6539\u9053", "BROKER REROUTE", L"\u8FC2\u56DE\u8DEF\u3092\u4EF2\u4ECB" },
		{ "Talk to both moving parties before contact, then keep the convoy alive on the longer bypass.", L"\u5728\u53CC\u65B9\u63A5\u89E6\u524D\u5206\u522B\u8FFD\u4E0A\u5E76\u4EA4\u6D89\uFF0C\u518D\u4FDD\u8BC1\u5546\u961F\u6CBF\u66F4\u957F\u65C1\u8DEF\u5B58\u6D3B\u5230\u8FBE\u3002", "Talk to both moving parties before contact, then keep the convoy alive on the longer bypass.", L"\u4E21\u90E8\u968A\u304C\u63A5\u89E6\u3059\u308B\u524D\u306B\u8FFD\u3044\u3064\u3044\u3066\u4EA4\u6E09\u3057\u3001\u968A\u5546\u3092\u9577\u3044\u8FC2\u56DE\u8DEF\u3067\u751F\u9084\u3055\u305B\u308B\u3002" },
		{ "The two charter houses require a 16 gold performance bond.", L"\u4E24\u5BB6\u7279\u8BB8\u5546\u884C\u8981\u6C42 16 \u91D1\u5E01\u5C65\u7EA6\u4FDD\u8BC1\u91D1\u3002", "The two charter houses require a 16 gold performance bond.", L"\u4E21\u65B9\u306E\u52C5\u8A31\u5546\u4F1A\u306F16\u30B4\u30FC\u30EB\u30C9\u306E\u5C65\u884C\u4FDD\u8A3C\u91D1\u3092\u6C42\u3081\u3066\u3044\u308B\u3002" },
		{ "FACTIONS MOVING WITHOUT YOU", L"\u5404\u65B9\u52BF\u529B\u6B63\u5728\u81EA\u4E3B\u884C\u52A8", "FACTIONS MOVING WITHOUT YOU", L"\u52E2\u529B\u306F\u30D7\u30EC\u30A4\u30E4\u30FC\u4E0D\u5728\u3067\u3082\u884C\u52D5\u4E2D" },
		{ "ESCORTING THE GLASSGRAIN CONVOY", L"\u6B63\u5728\u62A4\u9001\u73BB\u7483\u7CAE\u5546\u961F", "ESCORTING THE GLASSGRAIN CONVOY", L"\u30AC\u30E9\u30B9\u7A40\u7269\u968A\u5546\u3092\u8B77\u885B\u4E2D" },
		{ "ENFORCING THE SOLKARA SEIZURE", L"\u6B63\u5728\u6267\u884C\u7D22\u5C14\u5361\u6263\u62BC\u4EE4", "ENFORCING THE SOLKARA SEIZURE", L"\u30BD\u30EB\u30AB\u30E9\u306E\u5DEE\u3057\u62BC\u3055\u3048\u4EE4\u3092\u57F7\u884C\u4E2D" },
		{ "BROKERING A LIVE REROUTE", L"\u6B63\u5728\u659F\u65CB\u5B9E\u65F6\u6539\u9053", "BROKERING A LIVE REROUTE", L"\u79FB\u52D5\u4E2D\u306E\u8FC2\u56DE\u8DEF\u4EA4\u6E09\u4E2D" },
		{ "WORLD CONSEQUENCE RECORDED", L"\u4E16\u754C\u540E\u679C\u5DF2\u8BB0\u5F55", "WORLD CONSEQUENCE RECORDED", L"\u4E16\u754C\u306E\u7D50\u679C\u3092\u8A18\u9332\u6E08\u307F" },
		{ "TIME", L"\u65F6\u95F4", "TIME", L"\u6B8B\u308A\u6642\u9593" },
		{ "CONVOY", L"\u5546\u961F", "CONVOY", L"\u968A\u5546" },
		{ "INSPECTORS", L"\u68C0\u67E5\u961F", "INSPECTORS", L"\u67FB\u5BDF\u968A" },
		{ "ALLIES", L"\u76DF\u53CB", "ALLIES", L"\u5473\u65B9" },
		{ "CONVOY GUARDS", L"\u5546\u961F\u62A4\u536B", "CONVOY GUARDS", L"\u968A\u5546\u8B77\u885B" },
		{ "ENEMY FORCE", L"\u654C\u519B", "ENEMY FORCE", L"\u6575\u52E2" },
		{ "HOLD {key} TO WITHDRAW", L"\u957F\u6309 {key} \u64A4\u79BB", "HOLD {key} TO WITHDRAW", L"{key}\u9577\u62BC\u3057\u3067\u64A4\u9000" },
		{ "THE ENEMY LINE BREAKS. THE SURVIVORS ASK FOR QUARTER.", L"\u654C\u519B\u9635\u7EBF\u5D29\u6E83\uFF0C\u6B8B\u5175\u8BF7\u6C42\u53D7\u964D\u3002", "THE ENEMY LINE BREAKS. THE SURVIVORS ASK FOR QUARTER.", L"\u6575\u9663\u304C\u5D29\u58CA\u3057\u3001\u751F\u5B58\u8005\u304C\u964D\u4F0F\u3092\u7533\u3057\u51FA\u3066\u3044\u308B\u3002" },
		{ "SURRENDER: HOLD {key} TO ACCEPT | ATTACK TO REFUSE", L"\u53D7\u964D\uFF1A\u957F\u6309 {key} \u63A5\u53D7\uFF5C\u653B\u51FB\u5219\u62D2\u7EDD", "SURRENDER  HOLD {key}: ACCEPT | ATTACK: REFUSE", L"\u964D\u4F0F\uFF1A{key}\u9577\u62BC\u3057\u3067\u53D7\u8AFE\uFF5C\u653B\u6483\u3067\u62D2\u5426" },
		{ "YOU ACCEPTED {survivors} SURRENDERING ENEMIES. THEY DISARMED; THE ROAD IS SAFER, BUT THEIR REMAINING LOOT IS LOST.", L"\u4F60\u63A5\u53D7\u4E86 {survivors} \u540D\u6B8B\u654C\u6295\u964D\u3002\u4ED6\u4EEC\u5DF2\u7F34\u68B0\uFF1B\u9053\u8DEF\u66F4\u5B89\u5168\uFF0C\u4F46\u5176\u4F59\u6218\u5229\u54C1\u4E5F\u968F\u4E4B\u653E\u5F03\u3002", "YOU ACCEPTED {survivors} SURRENDERING ENEMIES. THEY DISARMED; THE ROAD IS SAFER, BUT THEIR REMAINING LOOT IS LOST.", L"\u964D\u4F0F\u3057\u305F {survivors} \u4EBA\u3092\u53D7\u3051\u5165\u308C\u305F\u3002\u6B66\u88C5\u89E3\u9664\u3067\u9053\u306F\u5B89\u5168\u306B\u306A\u308B\u304C\u3001\u6B8B\u308A\u306E\u6226\u5229\u54C1\u306F\u624B\u653E\u3059\u3002" },
		{ "MERCY REFUSED. {survivors} SURVIVORS RALLY FOR A DESPERATE LAST STAND.", L"\u4F60\u62D2\u7EDD\u4E86\u53D7\u964D\u3002{survivors} \u540D\u6B8B\u654C\u91CD\u65B0\u96C6\u7ED3\uFF0C\u5C06\u80CC\u6C34\u4E00\u6218\u3002", "MERCY REFUSED. {survivors} SURVIVORS RALLY FOR A DESPERATE LAST STAND.", L"\u964D\u4F0F\u3092\u62D2\u5426\u3057\u305F\u3002\u751F\u304D\u6B8B\u3063\u305F {survivors} \u4EBA\u304C\u518D\u96C6\u7D50\u3057\u3001\u6700\u5F8C\u306E\u62B5\u6297\u3092\u59CB\u3081\u308B\u3002" },
		{ "FORCES", L"\u5175\u529B", "FORCES", L"\u6226\u529B" },
		{ "RAIDERS", L"\u52AB\u63A0\u8005", "RAIDERS", L"\u7565\u596A\u8005" },
		{ "FIRST RUN: ALL SIDES ARE TESTING THE ROAD.", L"\u9996\u8F6E\uFF1A\u5404\u65B9\u6B63\u5728\u8BD5\u63A2\u8FD9\u6761\u5546\u8DEF\u3002", "FIRST RUN: ALL SIDES ARE TESTING THE ROAD.", L"\u7B2C1\u56DE\uFF1A\u5404\u52E2\u529B\u304C\u8857\u9053\u3092\u63A2\u3063\u3066\u3044\u308B\u3002" },
		{ "Choose road intervention", L"选择你要采取的道路干预方式", "CHOOSE ROAD INTERVENTION", L"街道への介入方法を選ぶ" },
		{ "A successful seizure raises Solkara security but harms trade access, Greenfall supply, and bilateral standing.", L"扣押成功会提升索尔卡拉治安，但会损害贸易通行、绿落镇供给和双方关系。", "A successful seizure raises Solkara security but harms trade access, Greenfall supply, and bilateral standing.", L"差し押さえに成功すればソルカラの治安は上がるが、交易、グリーンフォールの供給、両勢力の関係が悪化する。" },
		{ "LAST RESULT EMBOLDENED RAIDERS: EXPECT A LARGER AMBUSH.", L"\u4E0A\u6B21\u7ED3\u679C\u52A9\u957F\u4E86\u52AB\u532A\uFF1A\u4F0F\u51FB\u89C4\u6A21\u5C06\u6269\u5927\u3002", "LAST RESULT EMBOLDENED RAIDERS: EXPECT A LARGER AMBUSH.", L"\u524D\u56DE\u306E\u7D50\u679C\u3067\u7565\u596A\u8005\u304C\u52E2\u3044\u3065\u3044\u305F\u3002\u5F85\u3061\u4F0F\u305B\u306F\u62E1\u5927\u3059\u308B\u3002" },
		{ "LAST RESULT REINFORCED SOLKARA: EXPECT MORE INSPECTORS.", L"\u4E0A\u6B21\u7ED3\u679C\u5F3A\u5316\u4E86\u7D22\u5C14\u5361\u62C9\uFF1A\u68C0\u67E5\u961F\u4F1A\u589E\u5458\u3002", "LAST RESULT REINFORCED SOLKARA: EXPECT MORE INSPECTORS.", L"\u524D\u56DE\u306E\u7D50\u679C\u3067\u30BD\u30EB\u30AB\u30E9\u304C\u5897\u5F37\u3055\u308C\u305F\u3002\u67FB\u5BDF\u968A\u304C\u5897\u3048\u308B\u3002" },
		{ "LAST RESULT STRENGTHENED TRADE: MORE GUARDS, FEWER RAIDERS.", L"\u4E0A\u6B21\u7ED3\u679C\u5F3A\u5316\u4E86\u8D38\u6613\uFF1A\u62A4\u536B\u66F4\u591A\uFF0C\u52AB\u532A\u66F4\u5C11\u3002", "LAST RESULT STRENGTHENED TRADE: MORE GUARDS, FEWER RAIDERS.", L"\u524D\u56DE\u306E\u7D50\u679C\u3067\u4EA4\u6613\u304C\u5F37\u5316\u3055\u308C\u305F\u3002\u8B77\u885B\u306F\u5897\u3048\u3001\u7565\u596A\u8005\u306F\u6E1B\u308B\u3002" },
		{ "LAST RESULT WEAKENED TRADE: THE CONVOY HAS FEWER GUARDS.", L"\u4E0A\u6B21\u7ED3\u679C\u524A\u5F31\u4E86\u8D38\u6613\uFF1A\u5546\u961F\u62A4\u536B\u51CF\u5C11\u3002", "LAST RESULT WEAKENED TRADE: THE CONVOY HAS FEWER GUARDS.", L"\u524D\u56DE\u306E\u7D50\u679C\u3067\u4EA4\u6613\u304C\u5F31\u307E\u3063\u305F\u3002\u968A\u5546\u306E\u8B77\u885B\u304C\u6E1B\u308B\u3002" },
		{ "LAST RESULT QUIETED THE ROAD: THE AMBUSH IS SMALLER.", L"\u4E0A\u6B21\u7ED3\u679C\u5E73\u606F\u4E86\u9053\u8DEF\uFF1A\u4F0F\u51FB\u89C4\u6A21\u7F29\u5C0F\u3002", "LAST RESULT QUIETED THE ROAD: THE AMBUSH IS SMALLER.", L"\u524D\u56DE\u306E\u7D50\u679C\u3067\u8857\u9053\u304C\u9759\u307E\u3063\u305F\u3002\u5F85\u3061\u4F0F\u305B\u306F\u5C0F\u3055\u304F\u306A\u308B\u3002" },
		{ "LAST RESULT STRENGTHENED TRADE: THE CONVOY HIRED AN EXTRA GUARD.", L"\u4E0A\u6B21\u7ED3\u679C\u5F3A\u5316\u4E86\u8D38\u6613\uFF1A\u5546\u961F\u589E\u8058\u4E86\u4E00\u540D\u62A4\u536B\u3002", "LAST RESULT STRENGTHENED TRADE: THE CONVOY HIRED AN EXTRA GUARD.", L"\u524D\u56DE\u306E\u7D50\u679C\u3067\u4EA4\u6613\u304C\u5F37\u5316\u3055\u308C\u305F\u3002\u968A\u5546\u306F\u8B77\u885B\u3092\u4E00\u4EBA\u5897\u3084\u3057\u305F\u3002" },
		{ "THE LAST RESULT CHANGED TIMING, NOT FORCE BALANCE.", L"\u4E0A\u6B21\u7ED3\u679C\u6539\u53D8\u4E86\u884C\u52A8\u65F6\u673A\uFF0C\u4F46\u672A\u6539\u53D8\u5175\u529B\u5BF9\u6BD4\u3002", "THE LAST RESULT CHANGED TIMING, NOT FORCE BALANCE.", L"\u524D\u56DE\u306E\u7D50\u679C\u306F\u884C\u52D5\u6642\u671F\u3092\u5909\u3048\u305F\u304C\u3001\u6226\u529B\u5DEE\u306F\u5909\u3048\u3066\u3044\u306A\u3044\u3002" },
		{ "Choose a side at Greenfall or Sunmarket, or let the convoy, inspectors, and raiders decide the road without you.", L"\u5728\u7EFF\u843D\u9547\u6216\u65E5\u5E02\u9009\u62E9\u7ACB\u573A\uFF1B\u82E5\u7F6E\u4E4B\u4E0D\u7406\uFF0C\u5546\u961F\u3001\u68C0\u67E5\u961F\u548C\u52AB\u532A\u4F1A\u81EA\u884C\u51B3\u5B9A\u9053\u8DEF\u547D\u8FD0\u3002", "Choose a side at Greenfall or Sunmarket, or let the convoy, inspectors, and raiders decide the road without you.", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u304B\u30B5\u30F3\u30DE\u30FC\u30B1\u30C3\u30C8\u3067\u7ACB\u5834\u3092\u9078\u3076\u3002\u653E\u7F6E\u3059\u308C\u3070\u968A\u5546\u3001\u67FB\u5BDF\u968A\u3001\u7565\u596A\u8005\u304C\u9053\u306E\u904B\u547D\u3092\u6C7A\u3081\u308B\u3002" },
		{ "Reach the moving convoy, remain close for 12 seconds, and defeat the Freeblades; nearby convoy guards join the ambush fight.", L"\u8FFD\u4E0A\u79FB\u52A8\u5546\u961F\uFF0C\u8FD1\u8DDD\u62A4\u9001 12 \u79D2\u5E76\u51FB\u8D25\u81EA\u7531\u5251\u5BA2\uFF1B\u4F0F\u51FB\u65F6\u9644\u8FD1\u5546\u961F\u62A4\u536B\u4F1A\u53C2\u6218\u3002", "Reach the moving convoy, remain close for 12 seconds, and defeat the Freeblades; nearby convoy guards join the ambush fight.", L"\u79FB\u52D5\u4E2D\u306E\u968A\u5546\u306B\u8FFD\u3044\u3064\u304D\u300112\u79D2\u9593\u8B77\u885B\u3057\u3066\u30D5\u30EA\u30FC\u30D6\u30EC\u30A4\u30C9\u3092\u5012\u3059\u3002\u8FD1\u304F\u306E\u968A\u5546\u8B77\u885B\u306F\u5F85\u3061\u4F0F\u305B\u6226\u306B\u52A0\u308F\u308B\u3002" },
		{ "Intercept the moving Greenfall convoy before Sunmarket. Solkara inspectors only join if they close within 7 meters before battle.", L"\u5728\u5546\u961F\u62B5\u8FBE\u65E5\u5E02\u524D\u62E6\u622A\u5B83\u3002\u5F00\u6218\u524D\u8BA9\u7D22\u5C14\u5361\u62C9\u68C0\u67E5\u961F\u63A5\u8FD1\u81F3 7 \u7C73\u5185\uFF0C\u4ED6\u4EEC\u624D\u4F1A\u53C2\u6218\u3002", "Intercept the moving Greenfall convoy before Sunmarket. Solkara inspectors only join if they close within 7 meters before battle.", L"\u30B5\u30F3\u30DE\u30FC\u30B1\u30C3\u30C8\u5230\u7740\u524D\u306B\u79FB\u52D5\u4E2D\u306E\u968A\u5546\u3092\u963B\u6B62\u3059\u308B\u3002\u958B\u6226\u524D\u306B\u30BD\u30EB\u30AB\u30E9\u67FB\u5BDF\u968A\u30927\u30E1\u30FC\u30C8\u30EB\u4EE5\u5185\u307E\u3067\u8FD1\u3065\u3051\u308C\u3070\u53C2\u6226\u3059\u308B\u3002" },
		{ "Talk to both the moving convoy and the Solkara inspectors before they meet; your 16 gold bond is already committed.", L"\u5728\u53CC\u65B9\u78B0\u9762\u524D\u8FFD\u4E0A\u5546\u961F\u4E0E\u7D22\u5C14\u5361\u68C0\u67E5\u961F\u5E76\u5206\u522B\u4EA4\u6D89\uFF1B16 \u91D1\u5E01\u4FDD\u8BC1\u91D1\u5DF2\u6295\u5165\u3002", "Talk to both the moving convoy and the Solkara inspectors before they meet; your 16 gold bond is already committed.", L"\u63A5\u89E6\u524D\u306B\u79FB\u52D5\u4E2D\u306E\u968A\u5546\u3068\u30BD\u30EB\u30AB\u30E9\u67FB\u5BDF\u968A\u306E\u4E21\u65B9\u3068\u4EA4\u6E09\u3059\u308B\u300216\u30B4\u30FC\u30EB\u30C9\u306E\u4FDD\u8A3C\u91D1\u306F\u652F\u6255\u3044\u6E08\u307F\u3002" },
		{ "Both parties accepted your bond. Keep the convoy alive while it takes the longer bypass.", L"\u53CC\u65B9\u5DF2\u63A5\u53D7\u4FDD\u8BC1\u91D1\u3002\u5728\u5546\u961F\u901A\u8FC7\u66F4\u957F\u65C1\u8DEF\u65F6\u4FDD\u8BC1\u5B83\u5B58\u6D3B\u3002", "Both parties accepted your bond. Keep the convoy alive while it takes the longer bypass.", L"\u4E21\u65B9\u304C\u4FDD\u8A3C\u91D1\u3092\u53D7\u3051\u5165\u308C\u305F\u3002\u9577\u3044\u8FC2\u56DE\u8DEF\u3092\u901A\u308B\u968A\u5546\u3092\u751F\u9084\u3055\u305B\u308B\u3002" },
		{ "The last road dispute permanently changed faction relations, settlement supply, and route safety.", L"\u4E0A\u4E00\u6B21\u9053\u8DEF\u4E89\u7AEF\u5DF2\u6301\u4E45\u6539\u53D8\u52BF\u529B\u5173\u7CFB\u3001\u57CE\u9547\u4F9B\u5E94\u4E0E\u9053\u8DEF\u5B89\u5168\u3002", "The last road dispute permanently changed faction relations, settlement supply, and route safety.", L"\u524D\u56DE\u306E\u8857\u9053\u4E89\u8B70\u306F\u3001\u52E2\u529B\u95A2\u4FC2\u3001\u62E0\u70B9\u4F9B\u7D66\u3001\u8857\u9053\u5B89\u5168\u306B\u6C38\u7D9A\u7684\u306A\u5909\u5316\u3092\u6B8B\u3057\u305F\u3002" },
		{ "You pledged to keep the glassgrain convoy moving. Catch it on the road and stay close.", L"\u4F60\u627F\u8BFA\u62A4\u9001\u73BB\u7483\u7CAE\u5546\u961F\u3002\u8FFD\u4E0A\u9053\u8DEF\u4E0A\u7684\u5546\u961F\u5E76\u4FDD\u6301\u8FD1\u8DDD\u79BB\u3002", "ESCORT PLEDGED. CATCH THE MOVING CONVOY AND STAY CLOSE.", L"\u30AC\u30E9\u30B9\u7A40\u7269\u968A\u5546\u306E\u8B77\u885B\u3092\u8A93\u3063\u305F\u3002\u8857\u9053\u3067\u8FFD\u3044\u3064\u304D\u3001\u8FD1\u304F\u3092\u7DAD\u6301\u305B\u3088\u3002" },
		{ "You accepted Solkara's seizure writ. Attack now alone, or let the inspectors close within 7 meters for battle support.", L"\u4F60\u63A5\u53D7\u4E86\u7D22\u5C14\u5361\u62C9\u6263\u62BC\u4EE4\u3002\u53EF\u4EE5\u7ACB\u5373\u72EC\u81EA\u8FDB\u653B\uFF0C\u6216\u7B49\u68C0\u67E5\u961F\u63A5\u8FD1\u81F3 7 \u7C73\u5185\u83B7\u5F97\u6218\u6597\u652F\u63F4\u3002", "SEIZURE WRIT ACCEPTED. ATTACK NOW OR WAIT FOR NEARBY INSPECTORS.", L"\u30BD\u30EB\u30AB\u30E9\u306E\u5DEE\u3057\u62BC\u3055\u3048\u4EE4\u3092\u53D7\u8AFE\u3057\u305F\u3002\u5358\u72EC\u3067\u653B\u3081\u308B\u304B\u3001\u67FB\u5BDF\u968A\u304C7\u30E1\u30FC\u30C8\u30EB\u4EE5\u5185\u3078\u8FD1\u3065\u304F\u306E\u3092\u5F85\u3066\u3070\u6226\u95D8\u652F\u63F4\u3092\u5F97\u3089\u308C\u308B\u3002" },
		{ "Factor Mara Venn's nearby convoy guards formed up and joined the ambush fight.", L"\u739B\u62C9\u00B7\u7EF4\u6069\u603B\u7BA1\u7684\u9644\u8FD1\u5546\u961F\u62A4\u536B\u5DF2\u7ECF\u5217\u9635\uFF0C\u52A0\u5165\u4F0F\u51FB\u6218\u3002", "MARA VENN'S NEARBY CONVOY GUARDS JOINED THE AMBUSH FIGHT.", L"\u30DE\u30FC\u30E9\u30FB\u30F4\u30A7\u30F3\u7BA1\u7406\u5B98\u306E\u8FD1\u304F\u306E\u968A\u5546\u8B77\u885B\u304C\u9663\u5F62\u3092\u7D44\u307F\u3001\u5F85\u3061\u4F0F\u305B\u6226\u306B\u52A0\u308F\u3063\u305F\u3002" },
		{ "Writ-Captain Sava's inspectors reached the convoy and joined the seizure fight.", L"\u8428\u74E6\u4EE4\u72B6\u961F\u957F\u7684\u68C0\u67E5\u961F\u5DF2\u7ECF\u8D76\u5230\u5546\u961F\uFF0C\u52A0\u5165\u67E5\u6263\u6218\u3002", "SAVA'S INSPECTORS REACHED THE CONVOY AND JOINED THE SEIZURE.", L"\u30B5\u30FC\u30F4\u30A1\u4EE4\u72B6\u968A\u9577\u306E\u67FB\u5BDF\u968A\u304C\u968A\u5546\u3078\u5230\u7740\u3057\u3001\u5DEE\u3057\u62BC\u3055\u3048\u6226\u306B\u52A0\u308F\u3063\u305F\u3002" },
		{ "The Glassgrain convoy guard detail returned to the road after the ambush.", L"\u73BB\u9EA6\u5546\u961F\u62A4\u536B\u5206\u961F\u5728\u4F0F\u51FB\u540E\u8FD4\u56DE\u5546\u8DEF\u3002", "THE CONVOY GUARD DETAIL RETURNED TO THE ROAD AFTER THE AMBUSH.", L"\u30AC\u30E9\u30B9\u7A40\u7269\u968A\u5546\u306E\u8B77\u885B\u5206\u968A\u306F\u5F85\u3061\u4F0F\u305B\u6226\u5F8C\u306B\u8857\u9053\u3078\u623B\u3063\u305F\u3002" },
		{ "Solkara's surviving inspectors regrouped after the seizure fight.", L"\u7D22\u5C14\u5361\u62C9\u5E78\u5B58\u68C0\u67E5\u5458\u5728\u67E5\u6263\u6218\u540E\u91CD\u65B0\u96C6\u7ED3\u3002", "SOLKARA'S SURVIVING INSPECTORS REGROUPED AFTER THE SEIZURE.", L"\u30BD\u30EB\u30AB\u30E9\u306E\u751F\u304D\u6B8B\u3063\u305F\u67FB\u5BDF\u5B98\u306F\u5DEE\u3057\u62BC\u3055\u3048\u6226\u5F8C\u306B\u518D\u96C6\u7D50\u3057\u305F\u3002" },
		{ "Solkara's inspector detail was lost in the seizure fight.", L"\u7D22\u5C14\u5361\u62C9\u68C0\u67E5\u961F\u5728\u67E5\u6263\u6218\u4E2D\u5168\u5458\u9635\u4EA1\u3002", "SOLKARA'S INSPECTOR DETAIL WAS LOST IN THE SEIZURE FIGHT.", L"\u30BD\u30EB\u30AB\u30E9\u306E\u67FB\u5BDF\u968A\u306F\u5DEE\u3057\u62BC\u3055\u3048\u6226\u3067\u5168\u6EC5\u3057\u305F\u3002" },
		{ "Convoy guard report: {alive}/{committed} combat-ready; casualties {losses}. Regroup with the convoy moving toward Sunmarket.", L"\u5546\u961F\u62A4\u536B\u6218\u62A5\uFF1A{alive}/{committed}\u4EBA\u4FDD\u6301\u6218\u529B\u5F52\u961F\uFF0C\u4F24\u4EA1{losses}\u4EBA\u3002\u8FD4\u56DE\u5546\u961F\uFF0C\u7EE7\u7EED\u524D\u5F80\u65E5\u5E02\u3002", "Convoy guard report: {alive}/{committed} combat-ready; casualties {losses}. Regroup with the convoy moving toward Sunmarket.", L"\u968A\u5546\u8B77\u885B\u5831\u544A\uFF1A{alive}/{committed}\u540D\u304C\u6226\u95D8\u53EF\u80FD\u3067\u5E30\u9084\u3001\u640D\u8017{losses}\u540D\u3002\u968A\u5546\u3078\u623B\u308A\u3001\u30B5\u30F3\u30DE\u30FC\u30B1\u30C3\u30C8\u3078\u5411\u304B\u3046\u3002" },
		{ "Convoy guard report: {alive}/{committed} combat-ready; casualties {losses}. Road fight lost. Trade confidence fell; raiders grew bolder.", L"\u5546\u961F\u62A4\u536B\u6218\u62A5\uFF1A{alive}/{committed}\u4EBA\u4FDD\u6301\u6218\u529B\u5F52\u961F\uFF0C\u4F24\u4EA1{losses}\u4EBA\u3002\u9053\u8DEF\u6218\u5931\u8D25\uFF1B\u8D38\u6613\u4FE1\u5FC3\u4E0B\u964D\uFF0C\u52AB\u532A\u66F4\u52A0\u7316\u7357\u3002", "Convoy guard report: {alive}/{committed} combat-ready; casualties {losses}. Road fight lost. Trade confidence fell; raiders grew bolder.", L"\u968A\u5546\u8B77\u885B\u5831\u544A\uFF1A{alive}/{committed}\u540D\u304C\u6226\u95D8\u53EF\u80FD\u3067\u5E30\u9084\u3001\u640D\u8017{losses}\u540D\u3002\u8857\u9053\u6226\u306F\u6557\u5317\u3057\u3001\u4EA4\u6613\u306E\u4FE1\u983C\u304C\u4F4E\u4E0B\u3057\u3066\u7565\u596A\u8005\u304C\u52E2\u3044\u3065\u3044\u305F\u3002" },
		{ "Inspector report: {alive}/{committed} combat-ready; casualties {losses}. Seizure secured. Solkara authority rose; Greenfall supply and the road compact suffered.", L"\u68C0\u67E5\u961F\u6218\u62A5\uFF1A{alive}/{committed}\u4EBA\u4FDD\u6301\u6218\u529B\u5F52\u961F\uFF0C\u4F24\u4EA1{losses}\u4EBA\u3002\u67E5\u6263\u6210\u529F\uFF1B\u7D22\u5C14\u5361\u62C9\u6743\u5A01\u4E0A\u5347\uFF0C\u4F46\u7EFF\u843D\u9547\u4F9B\u7ED9\u548C\u9053\u8DEF\u534F\u5B9A\u53D7\u635F\u3002", "Inspector report: {alive}/{committed} combat-ready; casualties {losses}. Seizure secured. Solkara authority rose; Greenfall supply and the road compact suffered.", L"\u67FB\u5BDF\u968A\u5831\u544A\uFF1A{alive}/{committed}\u540D\u304C\u6226\u95D8\u53EF\u80FD\u3067\u5E30\u9084\u3001\u640D\u8017{losses}\u540D\u3002\u5DEE\u3057\u62BC\u3055\u3048\u6210\u529F\u3002\u30BD\u30EB\u30AB\u30E9\u306E\u6A29\u5A01\u306F\u4E0A\u6607\u3057\u305F\u304C\u3001\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u306E\u4F9B\u7D66\u3068\u8857\u9053\u5354\u5B9A\u306F\u640D\u306A\u308F\u308C\u305F\u3002" },
		{ "Inspector report: {alive}/{committed} combat-ready; casualties {losses}. Your company withdrew. Trade confidence fell; raiders grew bolder.", L"\u68C0\u67E5\u961F\u6218\u62A5\uFF1A{alive}/{committed}\u4EBA\u4FDD\u6301\u6218\u529B\u5F52\u961F\uFF0C\u4F24\u4EA1{losses}\u4EBA\u3002\u4F60\u7684\u961F\u4F0D\u5DF2\u7ECF\u64A4\u9000\uFF1B\u8D38\u6613\u4FE1\u5FC3\u4E0B\u964D\uFF0C\u52AB\u532A\u66F4\u52A0\u7316\u7357\u3002", "Inspector report: {alive}/{committed} combat-ready; casualties {losses}. Your company withdrew. Trade confidence fell; raiders grew bolder.", L"\u67FB\u5BDF\u968A\u5831\u544A\uFF1A{alive}/{committed}\u540D\u304C\u6226\u95D8\u53EF\u80FD\u3067\u5E30\u9084\u3001\u640D\u8017{losses}\u540D\u3002\u90E8\u968A\u306F\u64A4\u9000\u3057\u3001\u4EA4\u6613\u306E\u4FE1\u983C\u304C\u4F4E\u4E0B\u3057\u3066\u7565\u596A\u8005\u304C\u52E2\u3044\u3065\u3044\u305F\u3002" },
		{ "You placed a 16 gold bond. Speak to the convoy and inspectors before their paths cross.", L"\u4F60\u652F\u4ED8\u4E8616\u91D1\u5E01\u4FDD\u8BC1\u91D1\u3002\u5728\u53CC\u65B9\u78B0\u9762\u524D\u4E0E\u5546\u961F\u548C\u68C0\u67E5\u961F\u4EA4\u8C08\u3002", "16G BOND PAID. TALK TO CONVOY + INSPECTORS.", L"16\u30B4\u30FC\u30EB\u30C9\u3092\u652F\u6255\u3063\u305F\u3002\u63A5\u89E6\u524D\u306B\u968A\u5546\u3068\u67FB\u5BDF\u968A\u3078\u8A71\u305B\u3002" },
		{ "Both parties accepted your bond. The convoy is turning onto the longer south bypass.", L"\u53CC\u65B9\u63A5\u53D7\u4E86\u4FDD\u8BC1\u91D1\u3002\u5546\u961F\u6B63\u5728\u8F6C\u5165\u66F4\u957F\u7684\u5357\u90E8\u65C1\u8DEF\u3002", "Both parties accepted your bond. The convoy is turning onto the longer south bypass.", L"\u4E21\u8005\u304C\u4FDD\u8A3C\u91D1\u3092\u53D7\u3051\u5165\u308C\u305F\u3002\u968A\u5546\u306F\u9577\u3044\u5357\u5074\u8FC2\u56DE\u8DEF\u3078\u5411\u304B\u3046\u3002" },
		{ "The convoy accepted your bond; the Solkara inspectors still need to hear the same terms.", L"\u5546\u961F\u63A5\u53D7\u4E86\u4FDD\u8BC1\u91D1\uFF1B\u8FD8\u9700\u8981\u5411\u7D22\u5C14\u5361\u62C9\u68C0\u67E5\u961F\u8BF4\u660E\u540C\u6837\u6761\u6B3E\u3002", "The convoy accepted your bond; the Solkara inspectors still need to hear the same terms.", L"\u968A\u5546\u306F\u4FDD\u8A3C\u91D1\u3092\u53D7\u3051\u5165\u308C\u305F\u3002\u6B21\u306F\u30BD\u30EB\u30AB\u30E9\u67FB\u5BDF\u968A\u306B\u540C\u3058\u6761\u4EF6\u3092\u4F1D\u3048\u3088\u3002" },
		{ "The inspectors accepted your bond; reach the moving convoy before the checkpoint closes.", L"\u68C0\u67E5\u961F\u63A5\u53D7\u4E86\u4FDD\u8BC1\u91D1\uFF1B\u5728\u5173\u5361\u5173\u95ED\u524D\u8FFD\u4E0A\u5546\u961F\u3002", "The inspectors accepted your bond; reach the moving convoy before the checkpoint closes.", L"\u67FB\u5BDF\u968A\u306F\u4FDD\u8A3C\u91D1\u3092\u53D7\u3051\u5165\u308C\u305F\u3002\u95A2\u6240\u304C\u9589\u3058\u308B\u524D\u306B\u968A\u5546\u3078\u8FFD\u3044\u3064\u3051\u3002" },
		{ "Your chosen intervention ran out of time. The factions blamed each other, trade slowed, and the road became more dangerous.", L"\u4F60\u7684\u5E72\u9884\u8D85\u65F6\u3002\u53CC\u65B9\u4E92\u76F8\u6307\u8D23\uFF0C\u8D38\u6613\u653E\u7F13\uFF0C\u9053\u8DEF\u66F4\u52A0\u5371\u9669\u3002", "Your chosen intervention ran out of time. The factions blamed each other, trade slowed, and the road became more dangerous.", L"\u4ECB\u5165\u306F\u6642\u9593\u5207\u308C\u3068\u306A\u3063\u305F\u3002\u4E21\u52E2\u529B\u306F\u8CAC\u4EFB\u3092\u62BC\u3057\u4ED8\u3051\u5408\u3044\u3001\u4EA4\u6613\u306F\u505C\u6EDE\u3057\u3001\u8857\u9053\u306F\u5371\u967A\u306B\u306A\u3063\u305F\u3002" },
		{ "You stayed away. The convoy slipped through the inspection line and supplied Sunmarket, but the unresolved charter dispute deepened.", L"\u4F60\u6CA1\u6709\u4ECB\u5165\u3002\u5546\u961F\u7A7F\u8FC7\u68C0\u67E5\u7EBF\u5E76\u8865\u7ED9\u4E86\u65E5\u5E02\uFF0C\u4F46\u7279\u8BB8\u6743\u4E89\u7AEF\u52A0\u6DF1\u3002", "You stayed away. The convoy slipped through the inspection line and supplied Sunmarket, but the unresolved charter dispute deepened.", L"\u4ECB\u5165\u3057\u306A\u304B\u3063\u305F\u3002\u968A\u5546\u306F\u67FB\u5BDF\u7DDA\u3092\u629C\u3051\u3066\u30B5\u30F3\u30DE\u30FC\u30B1\u30C3\u30C8\u3078\u88DC\u7D66\u3057\u305F\u304C\u3001\u52C5\u8A31\u4E89\u8B70\u306F\u6DF1\u307E\u3063\u305F\u3002" },
		{ "You stayed away. Solkara inspectors seized the glassgrain cargo; Greenfall stores tightened and border friction rose.", L"\u4F60\u6CA1\u6709\u4ECB\u5165\u3002\u7D22\u5C14\u5361\u62C9\u68C0\u67E5\u961F\u6263\u62BC\u4E86\u73BB\u7483\u7CAE\uFF0C\u7EFF\u843D\u9547\u5E93\u5B58\u7D27\u5F20\uFF0C\u8FB9\u5883\u6469\u64E6\u4E0A\u5347\u3002", "You stayed away. Solkara inspectors seized the glassgrain cargo; Greenfall stores tightened and border friction rose.", L"\u4ECB\u5165\u3057\u306A\u304B\u3063\u305F\u3002\u30BD\u30EB\u30AB\u30E9\u67FB\u5BDF\u968A\u304C\u7A40\u7269\u3092\u62BC\u53CE\u3057\u3001\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u306E\u5728\u5EAB\u3068\u56FD\u5883\u95A2\u4FC2\u304C\u60AA\u5316\u3057\u305F\u3002" },
		{ "You stayed away while Freeblade raiders broke the convoy. Both settlements lost supply and the disputed road became openly dangerous.", L"\u4F60\u6CA1\u6709\u4ECB\u5165\uFF0C\u81EA\u7531\u5251\u5BA2\u51FB\u6E83\u4E86\u5546\u961F\u3002\u4E24\u5730\u4F9B\u7ED9\u4E0B\u964D\uFF0C\u4E89\u8BAE\u9053\u8DEF\u516C\u5F00\u9677\u5165\u5371\u9669\u3002", "You stayed away while Freeblade raiders broke the convoy. Both settlements lost supply and the disputed road became openly dangerous.", L"\u4ECB\u5165\u3057\u306A\u3044\u9593\u306B\u30D5\u30EA\u30FC\u30D6\u30EC\u30A4\u30C9\u304C\u968A\u5546\u3092\u7834\u3063\u305F\u3002\u4E21\u62E0\u70B9\u306E\u4F9B\u7D66\u304C\u843D\u3061\u3001\u8857\u9053\u306F\u516C\u7136\u3068\u5371\u967A\u306B\u306A\u3063\u305F\u3002" },
		{ "You broke the ambush and delivered the convoy under visible protection. Trade access, Sunmarket supply, and confidence in the road compact rose.", L"\u4F60\u51FB\u6E83\u4F0F\u51FB\u5E76\u62A4\u9001\u5546\u961F\u62B5\u8FBE\u3002\u8D38\u6613\u51C6\u5165\u3001\u65E5\u5E02\u4F9B\u7ED9\u548C\u9053\u8DEF\u534F\u5B9A\u4FE1\u5FC3\u4E0A\u5347\u3002", "You broke the ambush and delivered the convoy under visible protection. Trade access, Sunmarket supply, and confidence in the road compact rose.", L"\u5F85\u3061\u4F0F\u305B\u3092\u7834\u308A\u968A\u5546\u3092\u8B77\u9001\u3057\u305F\u3002\u4EA4\u6613\u6A29\u3001\u30B5\u30F3\u30DE\u30FC\u30B1\u30C3\u30C8\u4F9B\u7D66\u3001\u8857\u9053\u5354\u5B9A\u3078\u306E\u4FE1\u983C\u304C\u4E0A\u6607\u3057\u305F\u3002" },
		{ "The convoy reached Sunmarket, but your escort was absent or the raiders remained active; neither faction credited the intervention.", L"\u5546\u961F\u62B5\u8FBE\u65E5\u5E02\uFF0C\u4F46\u4F60\u672A\u6301\u7EED\u62A4\u9001\u6216\u52AB\u532A\u4ECD\u5728\u6D3B\u52A8\uFF1B\u53CC\u65B9\u90FD\u4E0D\u8BA4\u53EF\u8FD9\u6B21\u5E72\u9884\u3002", "The convoy reached Sunmarket, but your escort was absent or the raiders remained active; neither faction credited the intervention.", L"\u968A\u5546\u306F\u5230\u7740\u3057\u305F\u304C\u3001\u8B77\u885B\u4E0D\u8DB3\u304B\u7565\u596A\u8005\u304C\u6B8B\u3063\u305F\u305F\u3081\u3001\u3069\u3061\u3089\u306E\u52E2\u529B\u3082\u4ECB\u5165\u3092\u8A55\u4FA1\u3057\u306A\u304B\u3063\u305F\u3002" },
		{ "You stopped the glassgrain convoy under Solkara's writ. Patrol authority rose, but Greenfall supply and the old road compact suffered.", L"\u4F60\u6309\u7D22\u5C14\u5361\u62C9\u6263\u62BC\u4EE4\u62E6\u4E0B\u5546\u961F\u3002\u5DE1\u903B\u6743\u5A01\u4E0A\u5347\uFF0C\u4F46\u7EFF\u843D\u9547\u4F9B\u7ED9\u548C\u65E7\u9053\u534F\u5B9A\u53D7\u635F\u3002", "You stopped the glassgrain convoy under Solkara's writ. Patrol authority rose, but Greenfall supply and the old road compact suffered.", L"\u30BD\u30EB\u30AB\u30E9\u4EE4\u3067\u968A\u5546\u3092\u6B62\u3081\u305F\u3002\u5DE1\u56DE\u6A29\u9650\u306F\u5897\u3057\u305F\u304C\u3001\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u4F9B\u7D66\u3068\u65E7\u8857\u9053\u5354\u5B9A\u306F\u640D\u306A\u308F\u308C\u305F\u3002" },
		{ "The glassgrain convoy reached Sunmarket before you could execute the seizure writ. Solkara blamed Greenfall and the road compact frayed.", L"\u5546\u961F\u5728\u6263\u62BC\u4EE4\u6267\u884C\u524D\u62B5\u8FBE\u65E5\u5E02\u3002\u7D22\u5C14\u5361\u62C9\u8D23\u602A\u7EFF\u843D\u9547\uFF0C\u9053\u8DEF\u534F\u5B9A\u6076\u5316\u3002", "The glassgrain convoy reached Sunmarket before you could execute the seizure writ. Solkara blamed Greenfall and the road compact frayed.", L"\u5DEE\u3057\u62BC\u3055\u3048\u524D\u306B\u968A\u5546\u304C\u5230\u7740\u3057\u305F\u3002\u30BD\u30EB\u30AB\u30E9\u306F\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u3092\u8CAC\u3081\u3001\u8857\u9053\u5354\u5B9A\u306F\u5F31\u307E\u3063\u305F\u3002" },
		{ "The convoy completed your bonded bypass. Both factions kept face, the route quieted, and supply reached both markets.", L"\u5546\u961F\u5B8C\u6210\u4E86\u4FDD\u8BC1\u6539\u9053\u3002\u53CC\u65B9\u4FDD\u4F4F\u989C\u9762\uFF0C\u9053\u8DEF\u8D8B\u4E8E\u5E73\u9759\uFF0C\u4E24\u5730\u90FD\u83B7\u5F97\u4F9B\u7ED9\u3002", "The convoy completed your bonded bypass. Both factions kept face, the route quieted, and supply reached both markets.", L"\u968A\u5546\u306F\u4FDD\u8A3C\u4ED8\u304D\u8FC2\u56DE\u8DEF\u3092\u5B8C\u8D70\u3057\u305F\u3002\u4E21\u52E2\u529B\u306F\u9762\u76EE\u3092\u4FDD\u3061\u3001\u8857\u9053\u306F\u9759\u307E\u308A\u3001\u53CC\u65B9\u3078\u7269\u8CC7\u304C\u5C4A\u3044\u305F\u3002" },
		{ "The convoy reached the inspectors before you secured both signatures. Your bond was forfeit and the charter dispute worsened.", L"\u4F60\u5C1A\u672A\u53D6\u5F97\u53CC\u65B9\u7B7E\u5B57\uFF0C\u5546\u961F\u5C31\u62B5\u8FBE\u68C0\u67E5\u961F\u3002\u4FDD\u8BC1\u91D1\u88AB\u6CA1\u6536\uFF0C\u7279\u8BB8\u6743\u4E89\u7AEF\u6076\u5316\u3002", "The convoy reached the inspectors before you secured both signatures. Your bond was forfeit and the charter dispute worsened.", L"\u4E21\u8005\u306E\u7F72\u540D\u3092\u5F97\u308B\u524D\u306B\u968A\u5546\u304C\u67FB\u5BDF\u968A\u3078\u5230\u9054\u3057\u305F\u3002\u4FDD\u8A3C\u91D1\u306F\u6CA1\u53CE\u3055\u308C\u3001\u4E89\u8B70\u306F\u60AA\u5316\u3057\u305F\u3002" },
		{ "Your company withdrew from the road fight. The failed intervention damaged trade confidence and emboldened local raiders.", L"\u4F60\u7684\u961F\u4F0D\u4ECE\u9053\u8DEF\u6218\u6597\u64A4\u9000\u3002\u5931\u8D25\u5E72\u9884\u635F\u5BB3\u8D38\u6613\u4FE1\u5FC3\uFF0C\u5E76\u52A9\u957F\u5F53\u5730\u52AB\u532A\u3002", "Your company withdrew from the road fight. The failed intervention damaged trade confidence and emboldened local raiders.", L"\u4E00\u884C\u306F\u8857\u9053\u6226\u304B\u3089\u64A4\u9000\u3057\u305F\u3002\u4ECB\u5165\u5931\u6557\u3067\u4EA4\u6613\u3078\u306E\u4FE1\u983C\u304C\u843D\u3061\u3001\u7565\u596A\u8005\u304C\u52E2\u3044\u3065\u3044\u305F\u3002" },
		{ "The glassgrain convoy was lost before your plan could be completed. Supply fell and both factions blamed the road compact.", L"\u8BA1\u5212\u5B8C\u6210\u524D\u5546\u961F\u5DF2\u7ECF\u635F\u5931\u3002\u4F9B\u7ED9\u4E0B\u964D\uFF0C\u53CC\u65B9\u90FD\u6307\u8D23\u9053\u8DEF\u534F\u5B9A\u3002", "The glassgrain convoy was lost before your plan could be completed. Supply fell and both factions blamed the road compact.", L"\u8A08\u753B\u5B8C\u4E86\u524D\u306B\u968A\u5546\u3092\u5931\u3063\u305F\u3002\u4F9B\u7D66\u304C\u843D\u3061\u3001\u4E21\u52E2\u529B\u306F\u8857\u9053\u5354\u5B9A\u3092\u975E\u96E3\u3057\u305F\u3002" },
		{ "Player Party", L"\u73A9\u5BB6\u961F\u4F0D", "PLAYER PARTY", L"\u30D7\u30EC\u30A4\u30E4\u30FC\u90E8\u968A" },
		{ "Player-led Party", L"\u73A9\u5BB6\u5E26\u961F", "PLAYER-LED PARTY", L"\u30D7\u30EC\u30A4\u30E4\u30FC\u7387\u3044\u308B\u90E8\u968A" },
		{ "Greenfall Glassgrain Convoy", L"\u7EFF\u843D\u9547\u73BB\u7483\u7CAE\u5546\u961F", "GREENFALL GLASSGRAIN CONVOY", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u30AC\u30E9\u30B9\u7A40\u7269\u968A\u5546" },
		{ "Solkara Charter Inspectors", L"\u7D22\u5C14\u5361\u62C9\u7279\u8BB8\u68C0\u67E5\u961F", "SOLKARA CHARTER INSPECTORS", L"\u30BD\u30EB\u30AB\u30E9\u52C5\u8A31\u67FB\u5BDF\u968A" },
		{ "Flint Jack Freeblades", L"\u71E7\u77F3\u6770\u514B\u81EA\u7531\u5251\u5BA2", "FLINT JACK FREEBLADES", L"\u30D5\u30EA\u30F3\u30C8\u30FB\u30B8\u30E3\u30C3\u30AF\u81EA\u7531\u5263\u56E3" },
		{ "Factor Mara Venn", L"\u5546\u961F\u603B\u7BA1\u739B\u62C9\u00B7\u7EF4\u6069", "FACTOR MARA VENN", L"\u968A\u5546\u7BA1\u7406\u5B98\u30DE\u30FC\u30E9\u30FB\u30F4\u30A7\u30F3" },
		{ "Writ-Captain Sava", L"\u4EE4\u72B6\u961F\u957F\u8428\u74E6", "WRIT-CAPTAIN SAVA", L"\u4EE4\u72B6\u968A\u9577\u30B5\u30FC\u30F4\u30A1" },
		{ "Rusk Flint-Jack", L"\u62C9\u65AF\u514B\u00B7\u71E7\u77F3\u6770\u514B", "RUSK FLINT-JACK", L"\u30E9\u30B9\u30AF\u30FB\u30D5\u30EA\u30F3\u30C8\u30B8\u30E3\u30C3\u30AF" },
		{ "Greenfall Charter Commons", L"\u7EFF\u843D\u9547\u7279\u8BB8\u81EA\u6CBB\u4F53", "GREENFALL CHARTER COMMONS", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u52C5\u8A31\u81EA\u6CBB\u4F53" },
		{ "Unchartered Road Camp", L"\u65E0\u7279\u8BB8\u9053\u8DEF\u8425\u5730", "UN-CHARTERED ROAD CAMP", L"\u7121\u52C5\u8A31\u8857\u9053\u91CE\u55B6\u5730" },
		{ "Disputed cargo convoy | protect, seize, or reroute", L"\u4E89\u8BAE\u8D27\u7269\u5546\u961F | \u62A4\u9001\u3001\u67E5\u6263\u6216\u6539\u9053", "DISPUTED CARGO CONVOY | PROTECT, SEIZE, OR REROUTE", L"\u4E89\u8B70\u8CA8\u7269\u968A\u5546 | \u8B77\u885B\u30FB\u5DEE\u3057\u62BC\u3055\u3048\u30FB\u8FC2\u56DE" },
		{ "Mobile inspection writ | seeks the convoy", L"\u79FB\u52A8\u67E5\u6263\u4EE4 | \u6B63\u5728\u8FFD\u8E2A\u5546\u961F", "MOBILE INSPECTION WRIT | SEEKS THE CONVOY", L"\u79FB\u52D5\u67FB\u5BDF\u4EE4 | \u968A\u5546\u3092\u8FFD\u8DE1\u4E2D" },
		{ "Opportunistic raiders | stalking the cargo", L"\u6295\u673A\u52AB\u63A0\u8005 | \u6B63\u5728\u8FFD\u8E2A\u8D27\u7269", "OPPORTUNISTIC RAIDERS | STALKING THE CARGO", L"\u6A5F\u4F1A\u72D9\u3044\u306E\u7565\u596A\u8005 | \u8CA8\u7269\u3092\u8FFD\u8DE1\u4E2D" },
		{ "CARRYING DISPUTED GLASSGRAIN", L"\u8FD0\u9001\u4E89\u8BAE\u73BB\u7483\u7CAE", "CARRYING DISPUTED GLASSGRAIN", L"\u4E89\u8B70\u4E2D\u306E\u30AC\u30E9\u30B9\u7A40\u7269\u3092\u8F38\u9001\u4E2D" },
		{ "TAKING THE BONDED SOUTH BYPASS", L"\u901A\u8FC7\u4FDD\u8BC1\u5357\u90E8\u65C1\u8DEF", "TAKING THE BONDED SOUTH BYPASS", L"\u4FDD\u8A3C\u4ED8\u304D\u5357\u8FC2\u56DE\u8DEF\u3092\u79FB\u52D5\u4E2D" },
		{ "MOVING TO INSPECT", L"\u524D\u5F80\u6267\u884C\u68C0\u67E5", "MOVING TO INSPECT", L"\u67FB\u5BDF\u306B\u5411\u304B\u3063\u3066\u79FB\u52D5\u4E2D" },
		{ "STALKING THE GLASSGRAIN ROAD", L"\u6F5C\u8E2A\u73BB\u7483\u7CAE\u5546\u8DEF", "STALKING THE GLASSGRAIN ROAD", L"\u30AC\u30E9\u30B9\u7A40\u7269\u8857\u9053\u3092\u8FFD\u8DE1\u4E2D" },
		{ "ROAD DISPUTE RESOLVED", L"\u9053\u8DEF\u4E89\u7AEF\u5DF2\u89E3\u51B3", "ROAD DISPUTE RESOLVED", L"\u8857\u9053\u4E89\u8B70\u89E3\u6C7A\u6E08\u307F" },
		{ "LOST THE CONVOY TRAIL", L"\u5DF2\u8DDF\u4E22\u5546\u961F", "LOST THE CONVOY TRAIL", L"\u968A\u5546\u306E\u8FFD\u8DE1\u3092\u5931\u3063\u305F" },
		{ "AMBUSHED - WAITING FOR YOUR ESCORT", L"\u906D\u9047\u4F0F\u51FB - \u7B49\u5F85\u4F60\u7684\u62A4\u9001", "AMBUSHED - WAITING FOR YOUR ESCORT", L"\u5F85\u3061\u4F0F\u305B\u906D\u9047 - \u8B77\u885B\u5230\u7740\u3092\u5F85\u6A5F" },
		{ "ENGAGING THE GLASSGRAIN CONVOY", L"\u6B63\u5728\u653B\u51FB\u73BB\u7483\u7CAE\u5546\u961F", "ENGAGING THE GLASSGRAIN CONVOY", L"\u30AC\u30E9\u30B9\u7A40\u7269\u968A\u5546\u3068\u4EA4\u6226\u4E2D" },

		{ "Mira Solvale", L"\u7C73\u62C9\u00B7\u7D22\u5C14\u7EF4\u5C14", "MIRA SOLVALE", L"\u30DF\u30E9\u30FB\u30BD\u30EB\u30F4\u30A7\u30A4\u30EB" },
		{ "Theo Ashbranch", L"\u897F\u5965\u00B7\u7070\u679D", "THEO ASHBRANCH", L"\u30C6\u30AA\u30FB\u30A2\u30C3\u30B7\u30E5\u30D6\u30E9\u30F3\u30C1" },
		{ "Yuna Bellflower", L"\u4F18\u5A1C\u00B7\u94C3\u82B1", "YUNA BELLFLOWER", L"\u30E6\u30CA\u30FB\u30D9\u30EB\u30D5\u30E9\u30EF\u30FC" },
		{ "Rolf Ironmark", L"\u7F57\u5C14\u592B\u00B7\u94C1\u5370", "ROLF IRONMARK", L"\u30ED\u30EB\u30D5\u30FB\u30A2\u30A4\u30A2\u30F3\u30DE\u30FC\u30AF" },
		{ "Sera Moonglade", L"\u585E\u62C9\u00B7\u6708\u6797", "SERA MOONGLADE", L"\u30BB\u30E9\u30FB\u30E0\u30FC\u30F3\u30B0\u30EC\u30A4\u30C9" },
		{ "Galen Ward", L"\u76D6\u4F26\u00B7\u6C83\u5FB7", "GALEN WARD", L"\u30AC\u30EC\u30F3\u30FB\u30A6\u30A9\u30FC\u30C9" },
		{ "Lina Farwind", L"\u8389\u5A1C\u00B7\u8FDC\u98CE", "LINA FARWIND", L"\u30EA\u30CA\u30FB\u30D5\u30A1\u30FC\u30A6\u30A3\u30F3\u30C9" },
		{ "Kael Ormund", L"\u51EF\u5C14\u00B7\u5965\u8499\u5FB7", "KAEL ORMUND", L"\u30AB\u30A8\u30EB\u30FB\u30AA\u30FC\u30E0\u30F3\u30C9" },
		{ "Redcap Gik", L"\u7EA2\u5E3D\u5409\u514B", "REDCAP GIK", L"\u8D64\u5E3D\u30AE\u30AF" },
		{ "Murk-Eye", L"\u6697\u773C", "MURK-EYE", L"\u6FC1\u308A\u773C" },
		{ "Crooked Venn", L"\u6B6A\u7259\u7EF4\u6069", "CROOKED VENN", L"\u66F2\u304C\u308A\u30F4\u30A7\u30F3" },
		{ "Ashfang", L"\u7070\u7259", "ASHFANG", L"\u7070\u7259" },
		{ "Old Grin", L"\u8001\u54A7\u5634", "OLD GRIN", L"\u53E4\u50B7\u306E\u7B11\u307F" },
		{ "Mossback", L"\u82D4\u80CC", "MOSSBACK", L"\u82D4\u80CC" },
		{ "Arcane War Council", L"\u5965\u672F\u6218\u4E89\u8BAE\u4F1A", "ARCANE WAR COUNCIL", L"\u79D8\u8853\u6226\u4E89\u8A55\u8B70\u4F1A" },
		{ "Eastroad", L"\u4E1C\u8DEF\u9A7F\u7AD9", "EASTROAD", L"\u30A4\u30FC\u30B9\u30C8\u30ED\u30FC\u30C9" },
		{ "GOBLINS", L"\u54E5\u5E03\u6797", "GOBLINS", L"\u30B4\u30D6\u30EA\u30F3" },
		{ "SLIMES", L"\u53F2\u83B1\u59C6", "SLIMES", L"\u30B9\u30E9\u30A4\u30E0" },
		{ "LARGE BANDIT RAID", L"\u5927\u578B\u5F3A\u76D7\u88AD\u51FB\u961F", "LARGE BANDIT RAID", L"\u5927\u898F\u6A21\u76D7\u8CCA\u8972\u6483\u968A" },
		{ "NORTH", L"\u5317", "NORTH", L"\u5317" },
		{ "NORTHEAST", L"\u4E1C\u5317", "NORTHEAST", L"\u5317\u6771" },
		{ "EAST", L"\u4E1C", "EAST", L"\u6771" },
		{ "SOUTHEAST", L"\u4E1C\u5357", "SOUTHEAST", L"\u5357\u6771" },
		{ "SOUTH", L"\u5357", "SOUTH", L"\u5357" },
		{ "SOUTHWEST", L"\u897F\u5357", "SOUTHWEST", L"\u5357\u897F" },
		{ "WEST", L"\u897F", "WEST", L"\u897F" },
		{ "NORTHWEST", L"\u897F\u5317", "NORTHWEST", L"\u5317\u897F" },

		{ "HP", L"\u751F\u547D", "HP", L"\u4F53\u529B" },
		{ "STA", L"\u8010\u529B", "STA", L"\u30B9\u30BF\u30DF\u30CA" },
		{ "WEAPON", L"\u6B66\u5668", "WEAPON", L"\u6B66\u5668" },
		{ "SWORD", L"\u957F\u5251", "SWORD", L"\u5263" },
		{ "BOW", L"\u5F13", "BOW", L"\u5F13" },
		{ "COOLDOWN", L"\u51B7\u5374", "COOLDOWN", L"\u518D\u4F7F\u7528" },
		{ "READY", L"\u5DF2\u5C31\u7EEA", "READY", L"\u4F7F\u7528\u53EF\u80FD" },
		{ "DEFEATED", L"\u5DF2\u6218\u8D25", "DEFEATED", L"\u6226\u95D8\u4E0D\u80FD" },
		{ "NOT ENOUGH STAMINA", L"\u8010\u529B\u4E0D\u8DB3", "NOT ENOUGH STAMINA", L"\u30B9\u30BF\u30DF\u30CA\u4E0D\u8DB3" },
		{ "DODGE I-FRAME", L"\u95EA\u907F\u65E0\u654C\u5E27", "DODGE I-FRAME", L"\u56DE\u907F\u7121\u6575\u4E2D" },
		{ "HIT!", L"\u53D7\u51FB\uFF01", "HIT!", L"\u88AB\u5F3E\uFF01" },
		{ "ACTION", L"\u52A8\u4F5C", "ACTION", L"\u30A2\u30AF\u30B7\u30E7\u30F3" },
		{ "ENEMY", L"\u654C\u4EBA", "ENEMY", L"\u6575" },
		{ "LOCK", L"\u5DF2\u9501\u5B9A", "LOCK", L"\u30ED\u30C3\u30AF\u4E2D" },
		{ "SHIELD UP", L"举盾中", "SHIELD UP", L"盾を構えた" },
		{ "SHIELD DOWN", L"盾已放下", "SHIELD DOWN", L"盾を下ろした" },
		{ "SHIELD BROKEN", L"盾已破", "SHIELD BROKEN", L"盾破損" },
		{ "BLOCKED", L"已格挡", "BLOCKED", L"ガードされた" },
		{ "GUARD SUCCESS", L"格挡成功", "GUARD SUCCESS", L"ガード成功" },
		{ "SHIELD STOWED", L"盾已收起", "SHIELD STOWED", L"盾を収納" },
		{ "HOLD TO GUARD", L"长按举盾", "HOLD TO GUARD", L"長押しでガード" },
		{ "NO GUARD KEY", L"没有空闲的举盾键", "NO GUARD KEY", L"空きガードキーなし" },
		{ "QUIVER", L"余箭", "ARROWS", L"残り矢" },
		{ "OUT OF ARROWS", L"箭已用完", "OUT OF ARROWS", L"矢切れ" },
		{ "RELEASE TO SHOOT", L"松手放箭", "RELEASE TO SHOOT", L"離して射撃" },
		{ "TARGET IN RANGE", L"\u76EE\u6807\u5728\u653B\u51FB\u8303\u56F4\u5185", "TARGET IN RANGE", L"\u5BFE\u8C61\u306F\u653B\u6483\u7BC4\u56F2\u5185" },
		{ "TARGET OUT OF RANGE", L"\u76EE\u6807\u8D85\u51FA\u653B\u51FB\u8303\u56F4", "TARGET OUT OF RANGE", L"\u5BFE\u8C61\u306F\u653B\u6483\u7BC4\u56F2\u5916" },
		{ "ENEMY ATTACK", L"\u654C\u65B9\u653B\u51FB", "ENEMY ATTACK", L"\u6575\u306E\u653B\u6483" },
		{ "NOW", L"\u7ACB\u5373", "NOW", L"\u4ECA" },
		{ "SOON", L"\u5373\u5C06\u547D\u4E2D", "SOON", L"\u307E\u3082\u306A\u304F" },
		{ "ENEMY DEFEATED", L"\u654C\u4EBA\u5DF2\u51FB\u8D25", "ENEMY DEFEATED", L"\u6575\u3092\u6483\u7834" },
		{ "ALLY HIT", L"\u76DF\u53CB\u547D\u4E2D", "ALLY HIT", L"\u5473\u65B9\u306E\u547D\u4E2D" },
		{ "PLAYER HIT", L"\u73A9\u5BB6\u547D\u4E2D", "PLAYER HIT", L"\u30D7\u30EC\u30A4\u30E4\u30FC\u547D\u4E2D" },
		{ "HIT", L"\u547D\u4E2D", "HIT", L"\u547D\u4E2D" },
		{ "Sword Light 1", L"\u957F\u5251\u8F7B\u51FB 1", "SWORD LIGHT 1", L"\u5263\u5F31\u653B\u6483 1" },
		{ "Sword Light 2", L"\u957F\u5251\u8F7B\u51FB 2", "SWORD LIGHT 2", L"\u5263\u5F31\u653B\u6483 2" },
		{ "Sword Light 3", L"\u957F\u5251\u8F7B\u51FB 3", "SWORD LIGHT 3", L"\u5263\u5F31\u653B\u6483 3" },
		{ "Sword Finisher", L"\u957F\u5251\u7EC8\u7ED3\u51FB", "SWORD FINISHER", L"\u5263\u30D5\u30A3\u30CB\u30C3\u30B7\u30E5" },
		{ "Heavy Strike", L"\u91CD\u51FB", "HEAVY STRIKE", L"\u5F37\u653B\u6483" },
		{ "Step Thrust", L"\u8FDB\u6B65\u523A", "STEP THRUST", L"\u8E0F\u307F\u8FBC\u307F\u7A81\u304D" },
		{ "Shield Shove", L"\u76FE\u63A8", "SHIELD SHOVE", L"\u76FE\u62BC\u3057" },
		{ "Bow Shot", L"\u5F13\u5C04", "BOW SHOT", L"\u5F13\u5C04\u6483" },
		{ "Dodge", L"\u95EA\u907F", "DODGE", L"\u56DE\u907F" },
		{ "Enemy Strike", L"\u654C\u65B9\u65A9\u51FB", "ENEMY STRIKE", L"\u6575\u306E\u65AC\u6483" },
		{ "Enemy Sweep", L"\u654C\u65B9\u6A2A\u626B", "ENEMY SWEEP", L"\u6575\u306E\u85A9\u304E\u6255\u3044" },
		{ "Enemy Punch", L"\u654C\u65B9\u91CD\u62F3", "ENEMY PUNCH", L"\u6575\u306E\u6253\u6483" },
		{ "Jump Attack", L"\u8DF3\u8DC3\u653B\u51FB", "JUMP ATTACK", L"\u30B8\u30E3\u30F3\u30D7\u653B\u6483" },
		{ "Ranged Shot", L"\u8FDC\u7A0B\u5C04\u51FB", "RANGED SHOT", L"\u9060\u8DDD\u96E2\u5C04\u6483" },
		{ "WIND UP", L"\u84C4\u529B", "WIND UP", L"\u4E88\u5099\u52D5\u4F5C" },
		{ "HIT WINDOW", L"\u547D\u4E2D\u7A97\u53E3", "HIT WINDOW", L"\u547D\u4E2D\u5224\u5B9A\u4E2D" },
		{ "RECOVER", L"\u6536\u62DB", "RECOVER", L"\u5F8C\u96B7" },
		{ "I-FRAME", L"\u65E0\u654C\u5E27", "I-FRAME", L"\u7121\u6575\u6642\u9593" },
		{ "GoblinPlaceholder", L"\u54E5\u5E03\u6797\u6218\u58EB", "GOBLIN RAIDER", L"\u30B4\u30D6\u30EA\u30F3\u6226\u58EB" },
		{ "Slime", L"\u53F2\u83B1\u59C6", "SLIME", L"\u30B9\u30E9\u30A4\u30E0" },
		{ "Guard", L"\u62A4\u536B", "GUARD", L"\u8B77\u885B" },
		{ "Adventurer", L"\u5192\u9669\u8005", "ADVENTURER", L"\u5192\u967A\u8005" },
		{ "Bandit", L"\u5F3A\u76D7", "BANDIT", L"\u76D7\u8CCA" },

		// RPG foundation inventory content. These values remain stable simulation data
		// and are resolved only when the item card reaches the draw boundary.
		{ "Tool", L"工具", "TOOL", L"道具" },
		{ "Weapon", L"武器", "WEAPON", L"武器" },
		{ "Material", L"材料", "MATERIAL", L"素材" },
		{ "Ingredient", L"食材", "INGREDIENT", L"食材" },
		{ "Shield", L"盾牌", "SHIELD", L"盾" },
		{ "Consumable", L"消耗品", "CONSUMABLE", L"消耗品" },
		{ "Lore", L"知识物品", "LORE", L"資料" },
		{ "Focus", L"施法媒介", "FOCUS", L"触媒" },
		{ "Medicine", L"医疗品", "MEDICINE", L"医療品" },
		{ "Camp", L"露营用品", "CAMP", L"野営用品" },
		{ "Armor", L"护甲", "ARMOR", L"防具" },
		{ "Tactics", L"战术用品", "TACTICS", L"戦術用品" },
		{ "Curio", L"奇物", "CURIO", L"珍品" },
		{ "Main Hand", L"主手", "MAIN HAND", L"主手" },
		{ "Off Hand", L"副手", "OFF HAND", L"副手" },
		{ "Inner Layer", L"内衬", "LINING", L"下衣" },
		{ "ROAD GEAR", L"行装", "Road Gear", L"旅装" },
		{ "BARE HANDS", L"空手", "Bare hands", L"素手" },
		{ "GEAR WORN", L"已穿戴", "WORN", L"装備中" },
		{ "VACANT SLOT", L"空置", "EMPTY", L"空き" },
		{ "OUTER ARMOUR", L"外甲", "OUTER ARMOUR", L"上鎧" },
		{ "STOWED", L"已收起", "STOWED", L"収納中" },
		{ "LAYERED PROTECTION", L"护衣减伤", "LAYERED DEFENCE", L"重ね着の軽減" },
		{ "Equipped.", L"已装备。", "Equipped.", L"装備した。" },
		{ "Returned to your pack.", L"已收回行囊。", "Returned to your pack.", L"荷物に戻した。" },
		{ "Off hand stowed: main weapon takes both hands.", L"主武器需要双手，副手已收起。", "Off hand stowed: main weapon takes both hands.", L"両手武器のため、副手は収納中。" },
		{ "Take it back before equipping it.", L"先取回这件物品再装备。", "Take it back before equipping it.", L"装備するには先に受け取る。" },
		{ "Crossing kit", L"初临行囊", "Crossing kit", L"渡り人の支給品" },
		{ "Rough Flax Shirt", L"粗麻衬衣", "Rough Flax Shirt", L"粗麻の下衣" },
		{ "Undyed flax with a twice-stitched collar. Wear it beneath a vest.", L"本色粗麻，领口缝了两道线。可穿在外甲里。", "Undyed flax with a twice-stitched collar. Wear it beneath a vest.", L"無染色の粗麻。襟は二重縫いで、上着の下に着られる。" },
		{ "Patched Road Vest", L"补缀护身衣", "Patched Road Vest", L"継ぎ当ての旅胴衣" },
		{ "Salvaged cloth layers, quilted together with coarse thread.", L"几层回收旧布，用粗线绗缝在一起。", "Salvaged cloth layers, quilted together with coarse thread.", L"拾い布を重ねて太い糸で縫い合わせた胴衣。" },
		{ "Worn Hide Jerkin", L"旧皮护身衣", "Worn Hide Jerkin", L"使い古した革胴衣" },
		{ "Rain-darkened hide over a short cloth backing. Heavier than the quilted vest.", L"淋得发深的旧皮，底下缝了短布里。比绗缝衣重。", "Rain-darkened hide over a short cloth backing. Heavier than the quilted vest.", L"雨にくすんだ革に短い裏地。布の胴衣より重い。" },
		{ "Roadworn Iron Sword", L"旧铁行旅剑", "Roadworn Iron Sword", L"旅人の古い鉄剣" },
		{ "Dulled iron and a frayed grip. Plain, but it has held an edge before.", L"刃面失了光，柄绳也磨毛了。朴素，但磨一磨还能用。", "Dulled iron and a frayed grip. Plain, but it has held an edge before.", L"鉄はくすみ、柄巻きもほつれている。研げばまだ使える。" },
		{ "Splitwood Buckler", L"拼木小盾", "Splitwood Buckler", L"寄せ木の小盾" },
		{ "Three weathered boards under one old iron boss.", L"三片风化木板，中间钉着一块旧铁盾脐。", "Three weathered boards under one old iron boss.", L"風雨にさらされた三枚の板に古い鉄のボス。" },
		{ "Willow Hunting Bow", L"柳木猎弓", "Willow Hunting Bow", L"柳の狩猟弓" },
		{ "A short bow of pale willow. Takes both hands to draw.", L"一把浅色柳木短弓，开弓须用双手。", "A short bow of pale willow. Takes both hands to draw.", L"白い柳の短弓。引き絞るには両手が必要。" },
		{ "Ashwood Focus", L"白蜡木法杖", "Ashwood Focus", L"トネリコの杖" },
		{ "Whiteash Patrol Spear", L"白梣巡路枪", "Whiteash Patrol Spear", L"白梣の巡路槍" },
		{ "Splitmoon Conductor Staff", L"分月导魔杖", "Splitmoon Conductor Staff", L"割月の導魔杖" },
		{ "Spear Jab", L"短刺", "Spear Jab", L"小突き" },
		{ "Advancing Spear Thrust", L"踏刺", "Advancing Spear Thrust", L"踏み込み突き" },
		{ "Conductor Bolt", L"窄法弹", "Conductor Bolt", L"導魔弾" },
		{ "Conductor Screen", L"立障", "Conductor Screen", L"障壁" },
		{ "Ford Guard Sword", L"渡口守备剑", "Ford Guard Sword", L"渡し場の守り剣" },
		{ "Wayfarer's Short Knife", L"行旅短刀", "Wayfarer's Short Knife", L"旅人の短刀" },
		{ "Wayfarer's Off-Hand Knife", L"行旅副手短刀", "Wayfarer's Off-Hand Knife", L"旅人の左手短刀" },
		{ "Wayfarer's Paired Knives", L"行旅双短刀", "Wayfarer's Paired Knives", L"旅人の双短刀" },
		{ "Wayside Carver's Hatchet", L"沿林刻木斧", "Wayside Carver's Hatchet", L"林道の手斧" },
		{ "Free-Hand Cut", L"空手位短切", "Free-Hand Cut", L"片手の小斬り" },
		{ "Narrow Point", L"直线窄刺", "Narrow Point", L"細い突き" },
		{ "Close Knife Jab", L"贴身点刺", "Close Knife Jab", L"間近の小突き" },
		{ "Knife Follow-Through", L"短刀追刺", "Knife Follow-Through", L"短刀の追い突き" },
		{ "Off-Hand Follow-Up", L"副手补刀", "Off-Hand Follow-Up", L"左手の追い斬り" },
		{ "Compact Chop", L"紧凑斜劈", "Compact Chop", L"小さな斜め打ち" },
		{ "Committed Axe Strike", L"完整斧挥", "Committed Axe Strike", L"手斧の振り抜き" },
		{ "Ash Watch Greatsword", L"灰卫双手剑", "Ash Watch Greatsword", L"灰守りの大剣" },
		{ "Moonblade Watch Halberd", L"关路月刃戟", "Moonblade Watch Halberd", L"月刃の街道斧槍" },
		{ "Furnace Vow War Maul", L"炉誓战槌", "Furnace Vow War Maul", L"炉誓の戦鎚" },
		{ "Greatsword Return Cut", L"大剑回切", "Greatsword Return Cut", L"大剣の返し斬り" },
		{ "Greatsword Wide Sweep", L"大剑宽扫", "Greatsword Wide Sweep", L"大剣の薙ぎ払い" },
		{ "Greatsword Downcut", L"大剑直落", "Greatsword Downcut", L"大剣の振り下ろし" },
		{ "Halberd Point", L"戟尖突刺", "Halberd Point", L"斧槍の突き" },
		{ "Halberd Side Edge", L"戟刃横劈", "Halberd Side Edge", L"斧刃の薙ぎ" },
		{ "Maul Short Strike", L"战槌短敲", "Maul Short Strike", L"戦鎚の小打ち" },
		{ "Maul Overhead Crush", L"战槌重砸", "Maul Overhead Crush", L"戦鎚の振り下ろし" },
		{ "Waypost Crystal Crossbow", L"驿路晶弩", "Waypost Crystal Crossbow", L"街道の晶石弩" },
		{ "Crystal Crossbow", L"驿路晶弩", "Crystal Crossbow", L"晶石弩" },
		{ "Leafseal Wand", L"叶章短杖", "Leafseal Wand", L"葉印の短杖" },
		{ "Crossbow Load", L"装填短矢", "Crossbow Load", L"矢を装填" },
		{ "Crossbow Shot", L"晶弩射击", "Crossbow Shot", L"晶石弩の射撃" },
		{ "Leafseal Spark", L"叶章法弹", "Leafseal Spark", L"葉印の魔弾" },
		{ "BOLT LOADED", L"短矢已就位", "BOLT LOADED", L"装填済み" },
		{ "LOADING BOLT", L"正在装填", "LOADING BOLT", L"装填中" },
		{ "NO BOLTS", L"短矢用尽", "NO BOLTS", L"矢切れ" },
		{ "HEAVY TO LOAD", L"重击键装填", "HEAVY TO LOAD", L"重攻撃で装填" },
		{ "Heavy loads one bolt. Carry it while moving; light fires it. An empty shot never reloads.", L"重击键装填一枚短矢。装好后可以移动，轻击发射。空弩不会自动装填。", "Heavy loads one bolt. Carry it while moving; light fires it. An empty shot never reloads.", L"重攻撃で矢を一本装填。装填後も動ける。軽攻撃で発射し、空撃ちでは装填しない。" },
		{ "Light casts a short-range spark while moving. Keep a free off hand or carry a shield.", L"轻击可边走边放近程法弹。副手可留空或装备盾。", "Light casts a short-range spark while moving. Keep a free off hand or carry a shield.", L"軽攻撃で歩きながら短射程の魔弾。もう片方の手には盾を持てる。" },
		{ "Light: quick return cut. Heavy: vertical cut. Move sideways and press heavy for a wide sweep.", L"轻击回切，重击直落；横移时按重击改为宽扫。", "Light: quick return cut. Heavy: vertical cut. Move sideways and press heavy for a wide sweep.", L"軽攻撃で返し斬り、重攻撃で縦斬り。横移動しながら重攻撃で薙ぎ払う。" },
		{ "Light uses the point. Heavy uses the side edge. The shaft does not hurt anyone.", L"轻击用戟尖，重击用侧刃。长杆不造成伤害。", "Light uses the point. Heavy uses the side edge. The shaft does not hurt anyone.", L"軽攻撃は穂先、重攻撃は斧刃で当てる。柄ではダメージを与えない。" },
		{ "A short tap or a committed downward blow. Only the face of the hammer delivers impact.", L"短敲收手快，重砸需要完整起势。只有槌面造成伤害。", "A short tap or a committed downward blow. Only the face of the hammer delivers impact.", L"小打ちは隙が少なく、振り下ろしには溜めが要る。打撃面だけでダメージを与える。" },
		{ "A narrow steel point on white ash. Move with the short jab; advance on the committed thrust.", L"白梣枪杆配窄钢尖。短刺可走动，踏刺能进身。", "A narrow steel point on white ash. Move with the short jab; advance on the committed thrust.", L"白梣の柄と細い鋼の穂先。小突きは歩きながら、踏み込み突きは間合いを詰めて。" },
		{ "Cast a narrow bolt on the move, or plant a brief screen that stops arrows from either side.", L"可走动施放窄法弹，或站定立障，短暂挡住两边射来的箭。", "Cast a narrow bolt on the move, or plant a brief screen that stops arrows from either side.", L"歩きながら細い魔弾を放てる。足を止めて張る短時間の障壁は両側からの矢を防ぐ。" },
		{ "A cloudy riverstone bound to ashwood with a scrap of cord.", L"一块浑浊的河石，用旧绳缚在白蜡木上。", "A cloudy riverstone bound to ashwood with a scrap of cord.", L"濁った川石を古い紐でトネリコに結びつけた杖。" },
		{ "ARROWS SELECT   F SLOT   Q FILTER   R SORT   E EQUIP / USE   I / ESC CLOSE", L"方向键选择　F 槽位　Q 筛选　R 排序　E 穿脱/使用　I / ESC 关闭", "ARROWS SELECT   F SLOT   Q FILTER   R SORT   E EQUIP / USE   I / ESC CLOSE", L"方向キー 選択　F 部位　Q 絞込　R 並替　E 装備/使用　I / ESC 閉じる" },
		{ "Head", L"头部", "HEAD", L"頭部" },
		{ "Body", L"身体", "BODY", L"胴体" },
		{ "Otherworld luggage", L"前世行李", "OTHERWORLD LUGGAGE", L"異世界転移前の荷物" },
		{ "This item is carried, not equipped.", L"这件物品只能携带，不能装备。", "This item is carried, not equipped.", L"これは携行品で、装備はできない。" },
		{ "An undocumented possession from before the crossing.", L"一件穿越前没有留下任何说明的随身物品。", "An undocumented possession from before the crossing.", L"転移前の記録にない所持品。" },
		{ "No equipment use has been identified yet.", L"尚未确认这件物品的装备用途。", "No equipment use has been identified yet.", L"装備用途はまだ確認されていない。" },
		{ "Materials need a merchant, recipe, or quest contact.", L"材料需要在商人、配方或委托联系人处使用。", "Materials need a merchant, recipe, or quest contact.", L"素材は商人、レシピ、依頼相手のもとで使う。" },
		{ "PLAYER PACK", L"冒险者背包", "PLAYER PACK", L"冒険者の荷物" },

		{ "Bent Clipboard", L"弯掉的文件夹板", "BENT CLIPBOARD", L"曲がったクリップボード" },
		{ "Still holds three urgent requests and one heroic coffee stain.", L"还夹着三份紧急申请，以及一块颇具英雄气概的咖啡渍。", "Still holds three urgent requests and one heroic coffee stain.", L"緊急申請三件と、英雄的なコーヒー染み一つが残っている。" },
		{ "Red Ink Pen", L"红墨水笔", "RED INK PEN", L"赤インクのペン" },
		{ "Signs plans faster than anyone can object. The cap vanished between worlds.", L"签计划的速度快过所有反对意见。笔帽则消失在了世界夹缝里。", "Signs plans faster than anyone can object. The cap vanished between worlds.", L"誰かが反対するより早く計画へ署名できる。キャップは世界の狭間で消えた。" },
		{ "Borrowed Short Sword", L"借来的短剑", "BORROWED SHORT SWORD", L"借り物の短剣" },
		{ "A practical sword. The previous owner wrote 'temporary' on the grip.", L"实用的短剑。前任主人在剑柄上写着“暂借”。", "A practical sword. The previous owner wrote 'temporary' on the grip.", L"実用的な剣。前の持ち主が柄に「一時貸与」と書いている。" },
		{ "Otherworld Multitool", L"前世多功能工具", "OTHERWORLD MULTITOOL", L"前世のマルチツール" },
		{ "Twenty functions, fourteen mysteries, and no matching screws in this world.", L"二十种功能、十四个谜团，以及这个世界里一个都对不上的螺丝。", "Twenty functions, fourteen mysteries, and no matching screws in this world.", L"機能は二十、謎は十四。この世界で合うネジは一つもない。" },
		{ "Copper Wire Coil", L"铜线卷", "COPPER WIRE COIL", L"銅線の束" },
		{ "Enough wire to repair one machine or create two exciting new faults.", L"足够修好一台机器，或者制造两个令人兴奋的新故障。", "Enough wire to repair one machine or create two exciting new faults.", L"機械一台を直すか、刺激的な新故障を二つ作れる量。" },
		{ "Stubborn Wrench", L"倔强的扳手", "STUBBORN WRENCH", L"頑固なレンチ" },
		{ "Designed for bolts; promoted to adventuring after refusing to break.", L"原本用来拧螺栓；因为拒绝损坏，被晋升为冒险装备。", "Designed for bolts; promoted to adventuring after refusing to break.", L"ボルト用だったが、壊れるのを拒み冒険装備へ昇進した。" },
		{ "Otherworld Seasoning Tin", L"前世调味料罐", "OTHERWORLD SEASONING TIN", L"前世の香辛料缶" },
		{ "One shake improves dinner. Two shakes summon everyone within smelling distance.", L"摇一下改善晚餐，摇两下召唤所有闻得到的人。", "One shake improves dinner. Two shakes summon everyone within smelling distance.", L"一振りで夕食が改善し、二振りで匂いの届く全員を召喚する。" },
		{ "Battle-Tested Travel Pan", L"久经沙场的旅行煎锅", "BATTLE-TESTED TRAVEL PAN", L"歴戦の旅鍋" },
		{ "Breakfast on one side, emergency defense on the other.", L"一面负责早餐，另一面负责紧急防御。", "Breakfast on one side, emergency defense on the other.", L"片面は朝食、もう片面は緊急防御用。" },
		{ "Last Curry Sample", L"最后一份咖喱样品", "LAST CURRY SAMPLE", L"最後のカレー見本" },
		{ "A sealed spoonful of home with suspiciously aggressive aroma.", L"密封的一勺故乡味，香气具有可疑的攻击性。", "A sealed spoonful of home with suspiciously aggressive aroma.", L"故郷の味を一さじ密封。香りだけ妙に攻撃的だ。" },
		{ "Field Notebook", L"田野笔记本", "FIELD NOTEBOOK", L"野外ノート" },
		{ "Half academic notes, half increasingly desperate excuses to the relic.", L"一半是学术笔记，另一半是对遗物越来越绝望的辩解。", "Half academic notes, half increasingly desperate excuses to the relic.", L"半分は学術記録、残りは遺物への切迫した言い訳。" },
		{ "Very Soft Brush", L"特别柔软的刷子", "VERY SOFT BRUSH", L"とても柔らかい刷毛" },
		{ "Perfect for dust, fossils, and monsters with unexpectedly strict grooming standards.", L"适合灰尘、化石，以及对仪容有意外严格要求的魔物。", "Perfect for dust, fossils, and monsters with unexpectedly strict grooming standards.", L"埃、化石、そして毛並みに妙に厳しい魔物に最適。" },
		{ "Sealed Relic Fragment", L"封印的遗物碎片", "SEALED RELIC FRAGMENT", L"封印された遺物片" },
		{ "It vibrates whenever someone says 'unpaid internship'.", L"只要有人说“无薪实习”，它就会震动。", "It vibrates whenever someone says 'unpaid internship'.", L"誰かが「無給研修」と言うたびに振動する。" },
		{ "Chewed First-Aid Roll", L"被咬过的急救绷带", "CHEWED FIRST-AID ROLL", L"噛まれた救急包帯" },
		{ "Sterile before the patient expressed a strong opinion.", L"在患者强烈表达意见之前，它还是无菌的。", "Sterile before the patient expressed a strong opinion.", L"患者が強い意見を示すまでは無菌だった。" },
		{ "Animal Treat Pouch", L"动物零食袋", "ANIMAL TREAT POUCH", L"動物用おやつ袋" },
		{ "Works on pets, monsters, and guards who skipped lunch.", L"对宠物、魔物，以及没吃午饭的守卫都有效。", "Works on pets, monsters, and guards who skipped lunch.", L"ペット、魔物、昼食抜きの衛兵に有効。" },
		{ "Clinic Handling Gloves", L"诊所防护手套", "CLINIC HANDLING GLOVES", L"診療所の保護手袋" },
		{ "Thick enough for claws; dignified enough to pretend this is routine.", L"厚到能挡爪子，也体面到足以假装这只是日常工作。", "Thick enough for claws; dignified enough to pretend this is routine.", L"爪にも耐える厚さで、日常業務のふりができる品格もある。" },
		{ "Weatherproof Tarp", L"防风雨篷布", "WEATHERPROOF TARP", L"全天候タープ" },
		{ "Guaranteed against rain, wind, and reasonable warranty claims.", L"保证抵挡风雨，以及一切合理的保修索赔。", "Guaranteed against rain, wind, and reasonable warranty claims.", L"雨風と、妥当な保証請求を防ぐと保証されている。" },
		{ "Half-Working Compass", L"半灵的指南针", "HALF-WORKING COMPASS", L"半分だけ働く方位磁針" },
		{ "Always points somewhere interesting, which is not the same as north.", L"总会指向有趣的地方——这和指北不是一回事。", "Always points somewhere interesting, which is not the same as north.", L"いつも面白い方向を指す。北を指すとは言っていない。" },
		{ "Tent Missing One Pole", L"少一根杆的帐篷", "TENT MISSING ONE POLE", L"支柱が一本足りないテント" },
		{ "A shelter in theory and a surprisingly convincing spear in practice.", L"理论上是庇护所，实际使用时倒是一杆相当像样的长矛。", "A shelter in theory and a surprisingly convincing spear in practice.", L"理論上は住居、実用上は意外と立派な槍。" },
		{ "Padded Training Jacket", L"加垫训练服", "PADDED TRAINING JACKET", L"詰め物入り稽古着" },
		{ "Absorbs bruises, embarrassment, and a limited number of goblins.", L"能吸收淤青、尴尬，以及数量有限的哥布林。", "Absorbs bruises, embarrassment, and a limited number of goblins.", L"打撲、気まずさ、そして少数のゴブリンを吸収する。" },
		{ "Split Bamboo Sword", L"开裂的竹剑", "SPLIT BAMBOO SWORD", L"割れた竹刀" },
		{ "It survived thousands of practice defeats and expects one actual victory.", L"它经历了数千次练习败北，现在期待一次真正的胜利。", "It survived thousands of practice defeats and expects one actual victory.", L"稽古で千回負け抜き、本番で一勝する日を待っている。" },
		{ "Emergency Ice Pack", L"应急冰袋", "EMERGENCY ICE PACK", L"緊急用保冷剤" },
		{ "Cold comfort for the hero whose poster contained a printing error.", L"给那位宣传海报印错名字的英雄一点冰冷安慰。", "Cold comfort for the hero whose poster contained a printing error.", L"ポスターを誤植された英雄へ、冷たい慰めを。" },
		{ "Annotated Raid Sheet", L"写满批注的团本攻略", "ANNOTATED RAID SHEET", L"書き込みだらけの攻略表" },
		{ "Excellent arrows, perfect circles, absolutely no terrain that exists here.", L"箭头漂亮，圆圈完美，地形则一个都不属于这个世界。", "Excellent arrows, perfect circles, absolutely no terrain that exists here.", L"矢印は見事、円は完璧、ただし地形は一つもこの世界にない。" },
		{ "Command Voice Lozenge", L"指挥嗓音润喉糖", "COMMAND VOICE LOZENGE", L"指揮声のど飴" },
		{ "Honey flavor. Restores morale and a dangerous urge to call mechanics.", L"蜂蜜味。恢复士气，也恢复一种想点名机制的危险冲动。", "Honey flavor. Restores morale and a dangerous urge to call mechanics.", L"蜂蜜味。士気と、ギミック名を叫びたい危険な衝動を回復する。" },
		{ "Wooden Party Marker", L"木制队伍标记", "WOODEN PARTY MARKER", L"木製パーティーマーカー" },
		{ "Nobody else can see the glowing circle, but the stick still points with authority.", L"别人看不见发光圆圈，但这根木棍指起路来依旧很有权威。", "Nobody else can see the glowing circle, but the stick still points with authority.", L"光る円は誰にも見えないが、棒だけは威厳たっぷりに指し示す。" },

		{ "Wild Herb", L"野生草药", "WILD HERB", L"野生薬草" },
		{ "Fresh medicine stock and a useful alchemy base.", L"新鲜药材，也是实用的炼金基础材料。", "Fresh medicine stock and a useful alchemy base.", L"新鮮な薬材で、錬金術の基礎素材にもなる。" },
		{ "Gathered in Wild Forest", L"采自野林", "GATHERED IN WILD FOREST", L"野の森で採取" },
		{ "Old Ruins Relic Shard", L"旧遗迹遗物碎片", "OLD RUINS RELIC SHARD", L"旧遺跡の遺物片" },
		{ "A reportable fragment carrying a faint geometric pulse.", L"可上交的碎片，散发着微弱而规则的脉动。", "A reportable fragment carrying a faint geometric pulse.", L"報告対象となる破片。淡い幾何学的な脈動を宿す。" },
		{ "Recovered from Old Ruins", L"回收自旧遗迹", "RECOVERED FROM OLD RUINS", L"旧遺跡で回収" },
		{ "Slime Gel", L"史莱姆凝胶", "SLIME GEL", L"スライムジェル" },
		{ "Springy monster reagent prized by practical alchemists.", L"富有弹性的魔物试剂，深受务实炼金术师喜爱。", "Springy monster reagent prized by practical alchemists.", L"弾力のある魔物試薬。実務派の錬金術師に人気。" },
		{ "Looted from slimes", L"取自史莱姆", "LOOTED FROM SLIMES", L"スライムから入手" },
		{ "Bandit Token", L"强盗信物", "BANDIT TOKEN", L"盗賊の証票" },
		{ "A marked token accepted as proof by local bounty clerks.", L"带有标记的信物，当地赏金文书会将其视作凭证。", "A marked token accepted as proof by local bounty clerks.", L"刻印付きの証票。地元の賞金係が討伐証明として受け取る。" },
		{ "Looted from bandits", L"取自强盗", "LOOTED FROM BANDITS", L"盗賊から入手" },
		{ "Monster Material", L"魔物材料", "MONSTER MATERIAL", L"魔物素材" },
		{ "A mixed bundle of useful claws, hide, and magically questionable bits.", L"由爪、皮和若干魔法性质可疑的部位混成的一捆材料。", "A mixed bundle of useful claws, hide, and magically questionable bits.", L"爪、皮、魔法的に怪しい部位をまとめた素材束。" },
		{ "Looted from monsters", L"取自魔物", "LOOTED FROM MONSTERS", L"魔物から入手" },

		// RPG foundation panels: stable UI labels and interaction copy.
		{ "FACE-TO-FACE CONVERSATION", L"面对面交谈", "FACE-TO-FACE CONVERSATION", L"対面会話" },
		{ "CURRENT TOPIC", L"当前话题", "CURRENT TOPIC", L"現在の話題" },
		{ "CONVERSATION CONTEXT", L"交谈情境", "CONVERSATION CONTEXT", L"会話の状況" },
		{ "LOCATION", L"地点", "LOCATION", L"場所" },
		{ "LIVE STATUS", L"当前状态", "LIVE STATUS", L"現在の状態" },
		{ "AVAILABLE ACTIONS", L"可用行动", "AVAILABLE ACTIONS", L"選択可能な行動" },
		{ "AVAILABLE", L"可用", "AVAILABLE", L"利用可能" },
		{ "YOUR RESPONSE", L"你的回应", "YOUR RESPONSE", L"あなたの返答" },
		{ "REAL PEOPLE IN THE CURRENT SCENE", L"当前场景中的真实角色", "REAL PEOPLE IN THE CURRENT SCENE", L"現在の場面にいる実在の人物" },
		{ "PERSON SPEAKING", L"交谈对象", "PERSON SPEAKING", L"会話相手" },
		{ "ROAMING PARTY LEADER", L"行军队伍领队", "ROAMING PARTY LEADER", L"移動隊の隊長" },
		{ "ACTIVE STRATEGIC BATTLE", L"进行中的战略交战", "ACTIVE STRATEGIC BATTLE", L"進行中の戦略戦闘" },
		{ "VIEW BATTLE AND CHOOSE A SIDE", L"查看战况并选择立场", "VIEW BATTLE AND CHOOSE A SIDE", L"戦況を見て加勢先を選ぶ" },
		{ "View Battle and Choose a Side", L"查看战况并选择立场", "VIEW BATTLE AND CHOOSE A SIDE", L"戦況を見て加勢先を選ぶ" },
		{ "SUPPORT {party} · {members}", L"支援 {party} · {members}人", "SUPPORT {party} · {members}", L"{party}を支援 · {members}人" },
		{ "RELATION: {relation}. YOUR PARTY ENTERS THE BATTLE ON THIS SIDE.", L"关系：{relation}。你的队伍将加入这一方。", "RELATION: {relation}. YOUR PARTY ENTERS THE BATTLE ON THIS SIDE.", L"関係：{relation}。自隊はこの陣営で参戦する。" },
		{ "LEAVE THE BATTLE", L"离开交战", "LEAVE THE BATTLE", L"戦闘から離れる" },
		{ "BOTH PARTIES CONTINUE FIGHTING WITHOUT YOUR PARTY.", L"双方会在你的队伍离开后继续交战。", "BOTH PARTIES CONTINUE FIGHTING WITHOUT YOUR PARTY.", L"自隊が離れても両軍は戦闘を続ける。" },
		{ "Both parties are your allies; intervention is unavailable.", L"双方都是你的友军，无法介入其中一方。", "BOTH PARTIES ARE YOUR ALLIES; INTERVENTION IS UNAVAILABLE.", L"両軍とも友軍のため、一方に加勢できない。" },
		{ "You cannot support an enemy party.", L"不能支援敌对队伍。", "YOU CANNOT SUPPORT AN ENEMY PARTY.", L"敵対する部隊は支援できない。" },
		{ "Your allied party has priority.", L"必须优先支援友军。", "YOUR ALLIED PARTY HAS PRIORITY.", L"友軍への支援が優先される。" },
		{ "THE BATTLE HAS ALREADY MOVED OR ENDED.", L"交战已经转移或结束。", "THE BATTLE HAS ALREADY MOVED OR ENDED.", L"戦闘はすでに移動したか終了した。" },
		{ "YOU CANNOT SUPPORT AN ENEMY PARTY.", L"不能支援敌对队伍。", "YOU CANNOT SUPPORT AN ENEMY PARTY.", L"敵対する部隊は支援できない。" },
		{ "YOUR ALLIED PARTY HAS PRIORITY IN THIS BATTLE.", L"这场战斗必须优先支援友军。", "YOUR ALLIED PARTY HAS PRIORITY IN THIS BATTLE.", L"この戦闘では友軍への支援が優先される。" },
		{ "THE BATTLE COULD NOT BE ENTERED.", L"未能进入这场战斗。", "THE BATTLE COULD NOT BE ENTERED.", L"この戦闘には参戦できなかった。" },
		{ "YOU SUPPORTED {ally}. {opponent} NOW TREATS YOUR PARTY AS AN ENEMY.", L"你支援了{ally}。{opponent}现在将你的队伍视为敌人。", "YOU SUPPORTED {ally}. {opponent} NOW TREATS YOUR PARTY AS AN ENEMY.", L"{ally}を支援した。{opponent}は今後、自隊を敵と見なす。" },
		{ "SPEAK WITH THE PARTY LEADER", L"与队伍领队交谈", "SPEAK WITH THE PARTY LEADER", L"隊長と話す" },
		{ "LEAVE THE PARTY TO ITS ROAD", L"结束交谈，让队伍继续赶路", "LEAVE THE PARTY TO ITS ROAD", L"会話を終え、隊を旅に戻す" },
		{ "End the conversation without changing the encounter.", L"结束交谈，不改变这次相遇的状态。", "END THE CONVERSATION WITHOUT CHANGING THE ENCOUNTER.", L"遭遇の状態を変えずに会話を終える。" },
		{ "Ask about the road, the party's condition, and their current intent.", L"询问道路状况、队伍状态与当前打算。", "ASK ABOUT THE ROAD, THE PARTY'S CONDITION, AND THEIR CURRENT INTENT.", L"街道の状況、隊の状態、現在の目的を尋ねる。" },
		{ "OverworldMap", L"大地图", "OVERWORLD MAP", L"ワールドマップ" },
		{ "The person, location, and world state decide which actions appear.", L"对方身份、所在地点与世界状态共同决定可用行动。", "The person, location, and world state decide which actions appear.", L"相手、場所、世界の状態によって選べる行動が変わる。" },
		{ "MERCHANT", L"商人", "MERCHANT", L"商人" },
		{ "GUILD CONTACT", L"公会联系人", "GUILD CONTACT", L"ギルド窓口" },
		{ "LOCAL RESIDENT", L"当地居民", "LOCAL RESIDENT", L"地元住民" },
		{ "GreenfallLocalScene", L"绿落镇城区", "GREENFALL TOWN", L"グリーンフォール市街" },
		{ "Trade Greenfall Beastfolk Merchant - trade grain and herbs", L"与绿落镇兽人商人交易——粮食与草药", "TRADE WITH GREENFALL BEASTFOLK MERCHANT - GRAIN AND HERBS", L"グリーンフォールの獣人商人と取引―穀物と薬草" },
		{ "Greenfall Beastfolk Merchant - trade grain and herbs", L"绿落镇兽人商人——经营粮食与草药", "GREENFALL BEASTFOLK MERCHANT - GRAIN AND HERBS", L"グリーンフォールの獣人商人―穀物と薬草" },
		{ "Turn in supplies when the objective is ready.", L"目标所需物资备齐后，可在这里提交。", "TURN IN SUPPLIES WHEN THE OBJECTIVE IS READY.", L"目標の物資が揃ったら、ここで納品できる。" },
		{ "W/S SELECT   E / CLICK RESPOND   ESC LEAVE", L"W/S 选择　E／点击回应　ESC 离开", "W/S SELECT   E / CLICK RESPOND   ESC LEAVE", L"W/S 選択　E／クリックで返答　ESC 退出" },
		{ "ASK WHAT CHANGED ON THE ROAD", L"询问道路上发生了什么变化", "ASK WHAT CHANGED ON THE ROAD", L"街道で何が変わったか尋ねる" },
		{ "ASK WHAT THE GUILD IS WATCHING", L"询问公会正在关注什么", "ASK WHAT THE GUILD IS WATCHING", L"ギルドが警戒していることを尋ねる" },
		{ "ASK ABOUT TODAY'S MARKET", L"询问今天的行情", "ASK ABOUT TODAY'S MARKET", L"今日の相場を尋ねる" },
		{ "Ask which supplies are scarce, what travelers are buying, and why today's prices moved.", L"询问哪些物资短缺、旅行者正在购买什么，以及今天的价格为何变化。", "Ask which supplies are scarce, what travelers are buying, and why today's prices moved.", L"不足している物資、旅人の需要、今日の価格が動いた理由を尋ねる。" },
		{ "ASK ABOUT THEIR LAST JOB", L"询问对方上一份委托", "ASK ABOUT THEIR LAST JOB", L"前の仕事について尋ねる" },
		{ "ASK WHAT THEY HAVE NOTICED", L"询问对方注意到了什么", "ASK WHAT THEY HAVE NOTICED", L"気づいたことを尋ねる" },
		{ "HAND OVER THE WILD HERB DELIVERY", L"交付野生草药", "HAND OVER THE WILD HERB DELIVERY", L"野生の薬草を納品する" },
		{ "Complete Greenfall's urgent supply request and receive the posted reward.", L"完成绿落镇的紧急补给委托，并领取告示所列报酬。", "Complete Greenfall's urgent supply request and receive the posted reward.", L"グリーンフォールの緊急補給依頼を完了し、掲示された報酬を受け取る。" },
		{ "DELIVERY TURNED IN.", L"补给已交付。", "DELIVERY TURNED IN.", L"補給品を納品した。" },
		{ "BROWSE GOODS AND OFFERS", L"查看货物与报价", "BROWSE GOODS AND OFFERS", L"商品と取引条件を見る" },
		{ "Compare your holdings with current local stock and prices.", L"比较你的持有物与当地当前库存和价格。", "Compare your holdings with current local stock and prices.", L"手持ち品を現在の現地在庫と価格で比較する。" },
		{ "MEET LOCAL APPLICANTS", L"会见当地应募者", "MEET LOCAL APPLICANTS", L"地元の応募者と会う" },
		{ "Review named candidates introduced through this guild reception.", L"查看由公会接待处介绍的具名候选人。", "Review named candidates introduced through this guild reception.", L"ギルド受付が紹介する名前付き候補者を確認する。" },
		{ "INVITE THEM TO TRAVEL WITH YOU", L"邀请对方与你同行", "INVITE THEM TO TRAVEL WITH YOU", L"旅への同行を誘う" },
		{ "This specific adventurer will join and become available as a combat companion.", L"这名冒险者会正式加入，并成为可参战同伴。", "This specific adventurer will join and become available as a combat companion.", L"この冒険者が正式に加入し、戦闘仲間として行動する。" },
		{ "STEP BACK", L"结束交谈", "STEP BACK", L"会話を終える" },
		{ "End the conversation and return to the world.", L"结束对话并回到游戏世界。", "End the conversation and return to the world.", L"会話を終えて世界へ戻る。" },

		{ "GREENFALL GUILD RECRUITMENT", L"绿落镇公会招募", "GREENFALL GUILD RECRUITMENT", L"グリーンフォール・ギルド募集" },
		{ "LOCAL APPLICANTS", L"当地应募者", "LOCAL APPLICANTS", L"地元の応募者" },
		{ "APPLICANT AT THE GUILD", L"公会中的应募者", "APPLICANT AT THE GUILD", L"ギルドの応募者" },
		{ "CONTRACT AND COMPANY", L"契约与队伍", "CONTRACT AND COMPANY", L"契約と部隊" },
		{ "ROSTER", L"名册", "ROSTER", L"名簿" },
		{ "LEVEL", L"等级", "LEVEL", L"レベル" },
		{ "BOND", L"羁绊", "BOND", L"絆" },
		{ "TRAIT", L"特质", "TRAIT", L"特性" },
		{ "ASPIRATION", L"志向", "ASPIRATION", L"志望" },
		{ "ORIGIN", L"出身", "ORIGIN", L"出身" },
		{ "PARTY EFFECT", L"队伍效果", "PARTY EFFECT", L"部隊効果" },
		{ "BACK TO RECEPTION", L"返回接待处", "BACK TO RECEPTION", L"受付へ戻る" },
		{ "Keep the applicants waiting and continue the conversation.", L"暂不签约，回到接待处继续交谈。", "Keep the applicants waiting and continue the conversation.", L"契約を保留して受付との会話へ戻る。" },
		{ "SIGN THIS APPLICANT", L"签下这名应募者", "SIGN THIS APPLICANT", L"この応募者と契約する" },
		{ "W/S SELECT   E / CLICK SIGN   ESC CLOSE", L"W/S 选择　E／点击签约　ESC 关闭", "W/S SELECT   E / CLICK SIGN   ESC CLOSE", L"W/S 選択　E／クリックで契約　ESC 閉じる" },
		{ "Vanguard", L"先锋", "VANGUARD", L"前衛" },
		{ "Ranger", L"游侠", "RANGER", L"レンジャー" },
		{ "Arcanist", L"秘术师", "ARCANIST", L"秘術師" },
		{ "Priest", L"祭司", "PRIEST", L"司祭" },
		{ "Steadfast", L"坚定", "STEADFAST", L"不屈" },
		{ "Keen-Eyed", L"锐眼", "KEEN-EYED", L"慧眼" },
		{ "Mana-Touched", L"魔力眷顾", "MANA-TOUCHED", L"魔力の申し子" },
		{ "Kindhearted", L"热心肠", "KINDHEARTED", L"心優しい" },
		{ "Fortune-Seeker", L"逐利者", "FORTUNE-SEEKER", L"一攫千金狙い" },
		{ "Sunmarket Caravan Houses", L"日市商旅诸家", "SUNMARKET CARAVAN HOUSES", L"サンマーケット隊商諸家" },
		{ "Sunglass Oasis Compact", L"日玻绿洲公约", "SUNGLASS OASIS COMPACT", L"サングラス・オアシス盟約" },
		{ "Village Guardian", L"村庄守护者", "VILLAGE GUARDIAN", L"村の守り手" },
		{ "Monster-Slayer", L"魔物讨伐者", "MONSTER-SLAYER", L"魔物討伐者" },
		{ "Shrine Oath", L"神社誓约", "SHRINE OATH", L"社の誓い" },
		{ "Seeker of Lost Magic", L"失落魔法寻访者", "SEEKER OF LOST MAGIC", L"失われた魔法の探求者" },
		{ "Caravan Legend", L"商队传奇", "CARAVAN LEGEND", L"隊商の伝説" },
		{ "Oasis Oathkeeper", L"绿洲守誓者", "OASIS OATHKEEPER", L"オアシスの誓約守" },
		{ "Mirage Seeker", L"海市蜃楼追寻者", "MIRAGE SEEKER", L"蜃気楼の探求者" },
		{ "Prove My Worth", L"证明我不是凑数的", "PROVE MY WORTH", L"自分の価値を証明する" },
		{ "Forest-born: steadier in Duskwood and village defense.", L"林地出身：在暮林行动与村庄防卫中更加可靠。", "Forest-born: steadier in Duskwood and village defense.", L"森育ち：ダスクウッドでの行動と村の防衛で安定する。" },
		{ "Caravan-born: steadier on Frostmere roads and trade routes.", L"商旅出身：在霜湖道路与贸易路线上更加可靠。", "Caravan-born: steadier on Frostmere roads and trade routes.", L"隊商育ち：フロストメア街道と交易路で安定する。" },
		{ "Oasis-born: steadier against Sunglass crises and caravan ambushes.", L"绿洲出身：应对日玻危机与商队伏击时更加可靠。", "Oasis-born: steadier against Sunglass crises and caravan ambushes.", L"オアシス育ち：サングラスの危機と隊商襲撃への対処で安定する。" },
		{ "Frontier-born: steadier on Ashen Ridge and leyline ground.", L"边境出身：在灰烬山脊与灵脉区域更加可靠。", "Frontier-born: steadier on Ashen Ridge and leyline ground.", L"辺境育ち：アッシュンリッジと霊脈地帯で安定する。" },
		{ "CHARTER THE LANTERN COMPANY AT IRONFORD FIRST.", L"先去铁炉城取得提灯公司特许", "CHARTER THE LANTERN COMPANY AT IRONFORD FIRST.", L"先にアイアンフォードで灯火会社の特許を取得" },
		{ "CHARTER LANTERN COMPANY - 32G", L"组建提灯公司 · 32 金", "Charter Lantern Company · 32G", L"灯火会社を結成・32G" },
		{ "Found a company with a vanguard, a ranger, an arcanist and a priest.", L"盾卫、游侠、术士和司祭将作为创始成员加入。", "Found a company with a vanguard, a ranger, an arcanist and a priest.", L"盾衛、狩人、魔術師、司祭が創設メンバーとして加わる。" },
		{ "The Lantern Company has sworn its oath. Four adventurers are ready to march.", L"提灯公司已立誓。四名冒险者已准备出发。", "The Lantern Company has sworn its oath. Four adventurers are ready to march.", L"灯火会社は誓いを立てた。4人の冒険者が出発を待っている。" },
		{ "LEAD: DUSKWOOD SHADOW CULL", L"亲率：暮林暗影讨伐", "Lead: Duskwood Shadow Cull", L"直率：ダスクウッドの影討伐" },
		{ "LEAD: FROSTMERE SPIRIT RELIEF", L"亲率：霜湖灵体救援", "Lead: Frostmere Spirit Relief", L"直率：フロストメアの霊救援" },
		{ "LEAD: ASHEN LEYLINE SURVEY", L"亲率：灰烬地脉调查", "Lead: Ashen Leyline Survey", L"直率：灰の地脈調査" },
		{ "LEAD: SUNGLASS CARAVAN CONCORD", L"亲率：日玻商队护送", "Lead: Sunglass Caravan Concord", L"直率：サングラス商隊護衛" },
		{ "ENTER A REAL ENCOUNTER WITH EVERY READY NAMED MEMBER; ACTUAL SURVIVAL, WOUNDS AND GROWTH ARE RECORDED.", L"率全体可出战成员前往暮林。幸存者会成长，伤员需要休养。", "All ready members head to Duskwood with you. Survivors grow; the wounded need rest.", L"出撃可能な全員を連れてダスクウッドへ。生還者は成長し、負傷者には休息が必要。" },
		{ "FIGHT BESIDE THE COMPANY AGAINST A MIXED SPIRIT PACK; PRIESTS SUPPORT THE FORMATION.", L"与队员并肩迎战霜湖的灵群，司祭为队伍提供支援。", "Stand with the company against Frostmere spirits; priests support the party.", L"仲間と共に霊の群れを迎え撃つ。司祭が隊を援護する。" },
		{ "FACE A LARGE LEYLINE WARBAND WITH THE FULL NAMED ROSTER; HIGHER FIELD BOUNTY, REAL CASUALTY RISK.", L"集结队伍挑战地脉战帮。赏金更高，伤亡的风险也更大。", "Rally your company against a leyline warband: higher bounty, greater danger.", L"隊を率いて地脈の戦団に挑む。報奨は高いが、犠牲の危険も大きい。" },
		{ "ESCORT THE OASIS CONCORD AGAINST RED SCORPION REAVERS; NAMED SURVIVORS EARN THE STEPPE SEAL.", L"护送日玻商队穿越赤蝎劫匪的地盘，幸存者可获草原印记。", "Escort the Sunglass company past Red Scorpion raiders and earn the Steppe Seal.", L"赤蠍の略奪者から商隊を守り、草原の印章を得る。" },
		{ "THE ROSTER IS LOCKED UNTIL THE CURRENT EXPEDITION IS REPORTED.", L"当前远征完成汇报前，队伍名册暂时锁定。", "THE ROSTER IS LOCKED UNTIL THE CURRENT EXPEDITION IS REPORTED.", L"現在の遠征を報告するまで名簿は変更できません。" },
		{ "RESOLVE THE WAITING MEMBER REQUEST BEFORE SIGNING A RECRUIT.", L"先处理正在等待答复的队员请求，再签下新人。", "RESOLVE THE WAITING MEMBER REQUEST BEFORE SIGNING A RECRUIT.", L"保留中の仲間の相談を解決してから新人と契約してください。" },
		{ "THE CURRENT GUILD RANK HAS NO OPEN ROSTER SLOT.", L"当前公会等级没有空余名额。", "THE CURRENT GUILD RANK HAS NO OPEN ROSTER SLOT.", L"現在のギルド等級には空き枠がありません。" },
		{ "NOT ENOUGH GOLD FOR THIS APPLICANT'S SIGNING KIT.", L"金币不足，付不起这名应募者的签约装备费。", "NOT ENOUGH GOLD FOR THIS APPLICANT'S SIGNING KIT.", L"この応募者の契約支度金が足りません。" },
		{ "The applicant is no longer available.", L"这名应募者已经不再接受签约。", "THE APPLICANT IS NO LONGER AVAILABLE.", L"この応募者はもう契約できません。" },
		{ "That applicant's posting has expired; inspect the local guild board again.", L"这名应募者的告示已经过期；请重新查看当地公会看板。", "THAT APPLICANT'S POSTING HAS EXPIRED; INSPECT THE LOCAL GUILD BOARD AGAIN.", L"この応募者の掲示は期限切れです。地元ギルドの掲示板を確認してください。" },
		{ "The company treasury cannot cover this applicant's signing kit.", L"队伍金库付不起这名应募者的签约装备费。", "THE COMPANY TREASURY CANNOT COVER THIS APPLICANT'S SIGNING KIT.", L"部隊の資金ではこの応募者の契約支度金を賄えません。" },
		{ "Applicant signed. The named adventurer joined the Lantern Company.", L"签约完成。这名具名冒险者已加入提灯公司。", "APPLICANT SIGNED. THE NAMED ADVENTURER JOINED THE LANTERN COMPANY.", L"契約成立。名前を持つ冒険者が灯火会社に加わりました。" },

		{ "PACK CONTENTS", L"背包内容", "PACK CONTENTS", L"荷物の中身" },
		{ "ALL", L"全部", "ALL", L"すべて" },
		{ "EQUIPMENT", L"装备", "EQUIPMENT", L"装備" },
		{ "SUPPLIES", L"补给", "SUPPLIES", L"消耗品" },
		{ "MATERIALS", L"材料", "MATERIALS", L"素材" },
		{ "TOOLS", L"工具", "TOOLS", L"道具" },
		{ "SORT", L"排序", "SORT", L"並び順" },
		{ "TYPE", L"类别", "TYPE", L"種類" },
		{ "VALUE", L"价值", "VALUE", L"価値" },
		{ "LOAD", L"负重", "LOAD", L"積載" },
		{ "QUALITY", L"品质", "QUALITY", L"品質" },
		{ "CONDITION", L"状态", "CONDITION", L"状態" },
		{ "POWER", L"威力", "POWER", L"威力" },
		{ "PROTECTION", L"防护", "PROTECTION", L"防護" },
		{ "UTILITY", L"效用", "UTILITY", L"実用" },
		{ "Common", L"普通", "COMMON", L"一般" },
		{ "Uncommon", L"精良", "UNCOMMON", L"上質" },
		{ "Rare", L"稀有", "RARE", L"希少" },
		{ "NO ITEMS MATCH THIS FILTER", L"此分类下没有物品", "NO ITEMS MATCH THIS FILTER", L"この分類に品はない" },
		{ "CURRENT ADVENTURER", L"当前冒险者", "CURRENT ADVENTURER", L"現在の冒険者" },
		{ "Actual CubeRig and equipped weapon", L"真实角色模型与当前装备", "Actual character model and equipped weapon", L"実際のキャラクターモデルと装備中の武器" },
		{ "Choose a real item; equipping changes the adventurer standing in the center.", L"选择真实物品；装备后会改变中央角色的实际外观。", "Choose a real item; equipping changes the adventurer standing in the center.", L"実在する品を選ぶ。装備すると中央の冒険者の見た目も変わる。" },
		{ "SOURCE", L"来源", "SOURCE", L"入手元" },
		{ "WEIGHT", L"重量", "WEIGHT", L"重量" },
		{ "OWNED", L"持有", "OWNED", L"所持" },
		{ "EQUIPPED", L"已装备", "EQUIPPED", L"装備中" },
		{ "EQUIPPED ON CHARACTER", L"角色已装备", "EQUIPPED ON CHARACTER", L"キャラクター装備中" },
		{ "EQUIP THIS ITEM", L"装备此物品", "EQUIP THIS ITEM", L"この品を装備" },
		{ "UNEQUIP THIS ITEM", L"卸下此物品", "UNEQUIP THIS ITEM", L"この品を外す" },
		{ "ARROWS SELECT   Q FILTER   R SORT   E EQUIP / UNEQUIP   I / ESC CLOSE", L"方向键选择　Q 筛选　R 排序　E 装备／卸下　I／ESC 关闭", "ARROWS SELECT   Q FILTER   R SORT   E EQUIP / UNEQUIP   I / ESC CLOSE", L"方向キー選択　Q 分類　R 並べ替え　E 装備／解除　I／ESC 閉じる" },
		{ "ARROWS SELECT   Q FILTER   R SORT   E EQUIP / UNEQUIP   C CHARACTER   I / ESC CLOSE", L"方向键选择　Q 筛选　R 排序　E 装备／卸下　C 人物　I／ESC 关闭", "ARROWS SELECT   Q FILTER   R SORT   E EQUIP / UNEQUIP   C CHARACTER   I / ESC CLOSE", L"方向キー選択　Q 分類　R 並べ替え　E 装備／解除　C 成長　I／ESC 閉じる" },
		{ "ARROWS / STICK SELECT   E / CLICK EQUIP   I / ESC CLOSE", L"方向键／摇杆选择　E／点击装备　I／ESC 关闭", "ARROWS / STICK SELECT   E / CLICK EQUIP   I / ESC CLOSE", L"方向キー／スティック選択　E／クリック装備　I／ESC 閉じる" },
		{ "EQUIPMENT REMOVAL REQUESTED.", L"正在卸下装备。", "EQUIPMENT REMOVAL REQUESTED.", L"装備を外している。" },
		{ "Equipment removed. The item remains safely in your pack.", L"装备已卸下；物品仍安全留在背包中。", "Equipment removed. The item remains safely in your pack.", L"装備を外した。品は荷物に安全に残っている。" },
		{ "Choose an origin before changing equipment.", L"先选择出身，才能更换装备。", "Choose an origin before changing equipment.", L"装備を変える前に出身を選んでください。" },
		{ "That item is not currently equipped.", L"那件物品当前并未装备。", "That item is not currently equipped.", L"その品は現在装備していない。" },
		{ "USE THIS ITEM", L"使用此物品", "USE THIS ITEM", L"この品を使う" },
		{ "ARROWS SELECT   Q FILTER   R SORT   E EQUIP / USE   C CHARACTER   I / ESC CLOSE", L"方向键选择　Q 筛选　R 排序　E 装备／使用　C 人物　I／ESC 关闭", "ARROWS SELECT   Q FILTER   R SORT   E EQUIP / USE   C CHARACTER   I / ESC CLOSE", L"方向キー選択　Q 分類　R 並べ替え　E 装備／使用　C 成長　I／ESC 閉じる" },
		{ "Stable", L"稳定", "STABLE", L"安定" },
		{ "Potent / Volatile", L"强效／不稳定", "POTENT / VOLATILE", L"強力／不安定" },
		{ "Field-made", L"野外工艺", "FIELD-MADE", L"野外製" },
		{ "Greenfall Soothing Tonic", L"绿瀑镇安神药剂", "GREENFALL SOOTHING TONIC", L"グリーンフォール安息薬" },
		{ "Relic-Catalysed Hunter Tonic", L"遗物催化猎手药剂", "RELIC-CATALYSED HUNTER TONIC", L"遺物触媒の狩人薬" },
		{ "Patchwork Ward Kit", L"拼装护符套件", "PATCHWORK WARD KIT", L"継ぎ接ぎ結界キット" },
		{ "A steady field tonic. Restores 36 health and 30 stamina when used.", L"稳定的野外药剂；使用后恢复 36 点生命与 30 点体力。", "A steady field tonic. Restores 36 health and 30 stamina when used.", L"安定した野外薬。使用時に生命36とスタミナ30を回復する。" },
		{ "Restores 60 health, then drains current stamina to zero. Dramatic medicine keeps dramatic accounts.", L"恢复 60 点生命，随后把当前体力清零。戏剧性的药，自然收戏剧性的账。", "Restores 60 health, then drains current stamina to zero. Dramatic medicine keeps dramatic accounts.", L"生命を60回復後、現在のスタミナを0にする。派手な薬は勘定も派手だ。" },
		{ "A fold-out ward made from monster hide and confiscated bandit metal. Grants 4 seconds of protection.", L"由魔物皮与没收的强盗金属制成的折叠护符；提供 4 秒防护。", "A fold-out ward made from monster hide and confiscated bandit metal. Grants 4 seconds of protection.", L"魔物の皮と盗賊から没収した金属で作る展開式結界。4秒間守られる。" },
		{ "Made at Greenfall Moonleaf Apothecary", L"制作于绿瀑镇月叶药房", "MADE AT GREENFALL MOONLEAF APOTHECARY", L"グリーンフォール月葉薬房で製作" },
		{ "Use it when its displayed effect can change your current condition.", L"仅在显示的效果能改变当前状态时使用。", "Use it when its displayed effect can change your current condition.", L"表示された効果が現在の状態を変えられる時に使う。" },
		{ "Craft another batch at Greenfall Moonleaf Apothecary.", L"前往绿瀑镇月叶药房再制作一批。", "Craft another batch at Greenfall Moonleaf Apothecary.", L"グリーンフォール月葉薬房でもう一組作る。" },

		{ "GREENFALL MOONLEAF APOTHECARY", L"绿瀑镇月叶药房", "GREENFALL MOONLEAF APOTHECARY", L"グリーンフォール月葉薬房" },
		{ "Choose a formula, inspect every source and consequence, then commit one batch.", L"选择配方，确认每项来源与后果，再提交一批制作。", "Choose a formula, inspect every source and consequence, then commit one batch.", L"処方を選び、素材の入手先と結果を確かめてから一組だけ作る。" },
		{ "ONE BATCH · MATERIALS COMMIT ON CRAFT", L"每次一批 · 确认制作后才扣材料", "ONE BATCH · MATERIALS COMMIT ON CRAFT", L"一回一組・製作確定時のみ素材消費" },
		{ "ONE BATCH · SPENT ONLY ON CONFIRM", L"每次一批 · 确认后才消耗材料", "ONE BATCH · SPENT ONLY ON CONFIRM", L"一回一組・確定時のみ素材消費" },
		{ "FORMULA SHELF", L"配方架", "FORMULA SHELF", L"処方棚" },
		{ "EFFECTS ARE PREVIEWED, NOT HIDDEN", L"效果公开预览，不藏结果", "EFFECTS ARE PREVIEWED, NOT HIDDEN", L"効果は事前表示・結果は隠さない" },
		{ "MATERIALS READY", L"材料齐备", "MATERIALS READY", L"素材準備完了" },
		{ "MATERIALS MISSING", L"材料不足", "MATERIALS MISSING", L"素材不足" },
		{ "MATERIAL SLOTS", L"材料槽", "MATERIAL SLOTS", L"素材枠" },
		{ "MATERIAL FLOW", L"材料流程", "MATERIAL FLOW", L"素材工程" },
		{ "OWNED / REQUIRED · RED SLOTS SHOW THEIR SOURCE", L"持有／需求 · 红色槽位标明来源", "OWNED / REQUIRED · RED SLOTS SHOW THEIR SOURCE", L"所持／必要・赤い枠に入手先を表示" },
		{ "BASE", L"基底", "BASE", L"基剤" },
		{ "MAIN EFFECT", L"主效", "MAIN EFFECT", L"主効果" },
		{ "CATALYST", L"催化剂", "CATALYST", L"触媒" },
		{ "NO CATALYST REQUIRED", L"无需催化剂", "NO CATALYST REQUIRED", L"触媒不要" },
		{ "BATCH COMMIT", L"批次确认", "BATCH COMMIT", L"一組を確定" },
		{ "All inputs are reserved only after confirmation.", L"所有材料只会在确认后扣除。", "All inputs are reserved only after confirmation.", L"すべての素材は確定後にのみ消費される。" },
		{ "Nothing is consumed while a material slot is red.", L"只要材料槽仍为红色，就不会消耗任何物品。", "Nothing is consumed while a material slot is red.", L"素材枠が赤い間は何も消費されない。" },
		{ "IN PACK", L"背包持有", "IN PACK", L"荷物内" },
		{ "PREDICTED EFFECT", L"预计效果", "PREDICTED EFFECT", L"予測効果" },
		{ "COST / SIDE EFFECT", L"代价／副作用", "COST / SIDE EFFECT", L"代償／副作用" },
		{ "CRAFT ONE BATCH", L"制作一批", "CRAFT ONE BATCH", L"一組作る" },
		{ "Missing material: follow the source shown on the red slot.", L"材料不足：按红色槽位标出的来源去寻找。", "Missing material: follow the source shown on the red slot.", L"素材不足：赤い枠に示された入手先を追う。" },
		{ "UP/DOWN FORMULA   E / CLICK CRAFT   ESC CLOSE · OUTPUT ENTERS YOUR PACK", L"上下选择配方　E／点击制作　ESC 关闭 · 成品进入背包", "UP/DOWN FORMULA   E / CLICK CRAFT   ESC CLOSE · OUTPUT ENTERS YOUR PACK", L"上下で処方選択　E／クリック製作　ESC 閉じる・完成品は荷物へ" },
		{ "THE APOTHECARY STARTS ONE BATCH.", L"药房开始制作这一批。", "THE APOTHECARY STARTS ONE BATCH.", L"薬房が一組の製作を始める。" },
		{ "PREPARED ITEM USE REQUESTED.", L"正在使用准备物品。", "PREPARED ITEM USE REQUESTED.", L"準備品を使用する。" },
		{ "Greenfall Moonleaf Apothecary", L"绿瀑镇月叶药房", "GREENFALL MOONLEAF APOTHECARY", L"グリーンフォール月葉薬房" },
		{ "Settlement Industry - Greenfall Moonleaf Apothecary", L"聚落工坊·绿瀑镇月叶药房", "SETTLEMENT INDUSTRY - GREENFALL MOONLEAF APOTHECARY", L"集落工房・グリーンフォール月葉薬房" },
		{ "Open Formula Workbench", L"打开配方工作台", "OPEN FORMULA WORKBENCH", L"処方作業台を開く" },
		{ "Collect Crafted Goods", L"领取工坊产品", "COLLECT CRAFTED GOODS", L"工房の製品を受け取る" },
		{ "Three formulae convert gathered, hunted, and explored materials into usable preparation.", L"三张配方把采集、狩猎和探索所得变成可使用的行前准备。", "THREE FORMULAE TURN GATHERED, HUNTED, AND EXPLORED MATERIALS INTO USABLE PREPARATION.", L"三つの処方で、採集・狩猟・探索の素材を実用的な準備品に変える。" },
		{ "Wild Forest Trail Kitchen", L"野林行路炊事架", "WILD FOREST TRAIL KITCHEN", L"野森の旅人炊事場" },
		{ "Settlement Industry - Wild Forest Trail Kitchen", L"营地设施·野林行路炊事架", "SETTLEMENT INDUSTRY - WILD FOREST TRAIL KITCHEN", L"野営施設・野森の旅人炊事場" },
		{ "Open Trail Kitchen", L"打开行路炊事菜单", "OPEN TRAIL KITCHEN", L"旅人炊事場を使う" },
		{ "Three real meals trade gathered materials for party recovery, growth, and Nia's first-share reactions.", L"三道真实料理会把采集物换成队伍恢复、成长与妮娅的首次共餐反应。", "THREE REAL MEALS TRADE GATHERED MATERIALS FOR PARTY RECOVERY, GROWTH, AND NIA'S FIRST-SHARE REACTIONS.", L"三つの料理で採集物を一行の回復、成長、ニアの初回共食反応へ変える。" },
		{ "Choose a real meal, inspect who recovers and what the ingredients could have become, then share it.", L"选择一道真实料理，确认谁会恢复、材料原本还能做什么，再与队伍共享。", "Choose a real meal, inspect who recovers and what the ingredients could have become, then share it.", L"料理を選び、誰が回復するか、素材の別用途を確かめてから一行で分け合う。" },
		{ "ONE PARTY MEAL · INGREDIENTS SPENT ON CONFIRM", L"每次一道队伍餐 · 确认后才扣食材", "ONE PARTY MEAL · INGREDIENTS SPENT ON CONFIRM", L"一回一品の共食・確定時のみ食材消費" },
		{ "CAMP MENU", L"营地菜单", "CAMP MENU", L"野営献立" },
		{ "MEALS SHARED", L"已共餐", "MEALS SHARED", L"共食回数" },
		{ "LAST PARTY REACTION", L"上次队伍反应", "LAST PARTY REACTION", L"前回の一行反応" },
		{ "PARTY AT THE FIRE", L"火边队伍", "PARTY AT THE FIRE", L"火を囲む一行" },
		{ "NIA PRESENT · CURRENT BOND", L"妮娅在场 · 当前羁绊", "NIA PRESENT · CURRENT BOND", L"ニア同行中・現在の絆" },
		{ "SOLO MEAL · RECOVERY APPLIES TO YOU", L"独自用餐 · 恢复只作用于你", "SOLO MEAL · RECOVERY APPLIES TO YOU", L"一人の食事・回復は自分のみ" },
		{ "COOK AND SHARE NOW", L"烹制并立即共餐", "COOK AND SHARE NOW", L"調理して今すぐ分け合う" },
		{ "UP/DOWN MEAL   E / CLICK SHARE   ESC CLOSE · EFFECT APPLIES TO THE PRESENT PARTY", L"上下选择料理　E／点击共餐　ESC 关闭 · 效果作用于当前在场队伍", "UP/DOWN MEAL   E / CLICK SHARE   ESC CLOSE · EFFECT APPLIES TO THE PRESENT PARTY", L"上下で料理選択　E／クリック共食　ESC 閉じる・効果は現在の一行に適用" },
		{ "THE PARTY SHARES THIS MEAL NOW.", L"队伍现在开始共享这道料理。", "THE PARTY SHARES THIS MEAL NOW.", L"一行でこの料理を今すぐ分け合う。" },
		{ "Choose and confirm your otherworld origin before claiming a place at the cooking fire.", L"先选择并确认异世界出身，才能在炊火旁占一个位置。", "Choose and confirm your otherworld origin before claiming a place at the cooking fire.", L"炊事の輪に加わる前に、異世界での出身を選んで確定する。" },
		{ "Moonleaf Travel Broth", L"月叶行路汤", "MOONLEAF TRAVEL BROTH", L"月葉の旅路スープ" },
		{ "CAMP COOKING / STEADY", L"营地料理／稳定", "CAMP COOKING / STEADY", L"野営料理／安定" },
		{ "A green trail broth for people whose heroic destiny still has knees, blisters, and lunch breaks.", L"一碗绿色行路汤，献给那些英雄命运里仍然有膝盖、脚泡和午休的人。", "A green trail broth for people whose heroic destiny still has knees, blisters, and lunch breaks.", L"英雄の運命にも膝と靴ずれと昼休みがある人のための、緑の旅路スープ。" },
		{ "Warm / Reliable", L"温热／可靠", "WARM / RELIABLE", L"温かい／確実" },
		{ "SHARE: Player +30 health, +40 stamina; Nia +20 health. First shared bond +1.", L"共餐：玩家生命 +30、耐力 +40；妮娅生命 +20。首次共餐羁绊 +1。", "SHARE: Player +30 health, +40 stamina; Nia +20 health. First shared bond +1.", L"共食：プレイヤー生命+30、スタミナ+40。ニア生命+20。初回共食の絆+1。" },
		{ "SHARE + LICENSE: Player +40 health, +40 stamina; Nia +30 health. First shared bond +1.", L"共餐＋军需资格：玩家生命 +40、耐力 +40；妮娅生命 +30。首次共餐羁绊 +1。", "SHARE + LICENSE: Player +40 health, +40 stamina; Nia +30 health. First shared bond +1.", L"共食＋補給資格：プレイヤー生命+40、スタミナ+40。ニア生命+30。初回共食の絆+1。" },
		{ "TRADE-OFF: Uses two herbs that could be sold or brewed into field medicine.", L"取舍：消耗两份原本可出售或炼成野外药剂的草药。", "TRADE-OFF: Uses two herbs that could be sold or brewed into field medicine.", L"代償：売却や野外薬の調合にも使える薬草を二つ消費。" },
		{ "Seven-Boil Slime Glaze Skewers", L"七沸史莱姆釉串", "SEVEN-BOIL SLIME GLAZE SKEWERS", L"七煮スライム照り串" },
		{ "CAMP COOKING / QUESTIONABLE", L"营地料理／值得怀疑", "CAMP COOKING / QUESTIONABLE", L"野営料理／疑義あり" },
		{ "The guild classifies slime gel as technically edible after the seventh boil. The sixth remains paperwork.", L"公会规定史莱姆胶在第七次沸腾后算作“技术上可食用”；第六次仍然只算文书工作。", "The guild classifies slime gel as technically edible after the seventh boil. The sixth remains paperwork.", L"ギルドは七回煮たスライムジェルを「技術上は食用」と認定する。六回目はまだ書類扱いだ。" },
		{ "Springy / Technically Food", L"弹牙／技术上算食物", "SPRINGY / TECHNICALLY FOOD", L"弾力あり／技術上は食物" },
		{ "SHARE: Player +20 health and full stamina; Nia +25 health. First shared bond +2.", L"共餐：玩家生命 +20、耐力全满；妮娅生命 +25。首次共餐羁绊 +2。", "SHARE: Player +20 health and full stamina; Nia +25 health. First shared bond +2.", L"共食：プレイヤー生命+20、スタミナ全快。ニア生命+25。初回共食の絆+2。" },
		{ "SHARE + LICENSE: Player +30 health and full stamina; Nia +35 health. First shared bond +2.", L"共餐＋军需资格：玩家生命 +30、耐力全满；妮娅生命 +35。首次共餐羁绊 +2。", "SHARE + LICENSE: Player +30 health and full stamina; Nia +35 health. First shared bond +2.", L"共食＋補給資格：プレイヤー生命+30、スタミナ全快。ニア生命+35。初回共食の絆+2。" },
		{ "SIDE EFFECT: None hidden. The texture is already doing enough.", L"副作用：没有隐藏项目。这个口感已经承担得够多了。", "SIDE EFFECT: None hidden. The texture is already doing enough.", L"副作用：隠し要素なし。食感だけで十分仕事をしている。" },
		{ "Trailguard Hunter Stew", L"巡路人猎获炖锅", "TRAILGUARD HUNTER STEW", L"先導護衛の狩猟シチュー" },
		{ "CAMP COOKING / EXPEDITION", L"营地料理／远征级", "CAMP COOKING / EXPEDITION", L"野営料理／遠征用" },
		{ "A serious pot made from the edible half of a monster trophy bundle. Nobody audits which half.", L"用一捆魔物战利品中能吃的那一半熬成的认真炖锅。没有人审计究竟是哪一半。", "A serious pot made from the edible half of a monster trophy bundle. Nobody audits which half.", L"魔物戦利品の食べられる半分で作る本気の鍋。どちらの半分かを監査する者はいない。" },
		{ "Hearty / Expedition Grade", L"丰盛／远征级", "HEARTY / EXPEDITION GRADE", L"滋養豊富／遠征級" },
		{ "SHARE: Fully restore player and Nia. First shared bond +3; highest Survival practice.", L"共餐：玩家与妮娅完全恢复。首次共餐羁绊 +3；生存实践最高。", "SHARE: Fully restore player and Nia. First shared bond +3; highest Survival practice.", L"共食：プレイヤーとニアを全回復。初回共食の絆+3。生存訓練が最大。" },
		{ "SHARE + LICENSE: Fully restore player and Nia; the +10 health bonus is included before the cap. First shared bond +3.", L"共餐＋军需资格：玩家与妮娅完全恢复；额外 10 生命已在上限前计入。首次共餐羁绊 +3。", "SHARE + LICENSE: Fully restore player and Nia; the +10 health bonus is included before the cap. First shared bond +3.", L"共食＋補給資格：プレイヤーとニアを全回復。追加HP10は上限適用前に加算。初回共食の絆+3。" },
		{ "TRADE-OFF: Consumes a monster material that could be sold or sewn into a ward.", L"取舍：消耗一份原本可出售或缝进护符的魔物素材。", "TRADE-OFF: Consumes a monster material that could be sold or sewn into a ward.", L"代償：売却や結界への縫い込みにも使える魔物素材を一つ消費。" },
		{ "You finish the moonleaf broth alone. Warm, practical, and tragically free of witnesses.", L"你独自喝完了月叶汤。温暖、实用，而且悲惨地没有一个见证人。", "You finish the moonleaf broth alone. Warm, practical, and tragically free of witnesses.", L"月葉スープを一人で飲み干した。温かく実用的で、悲しいほど目撃者がいない。" },
		{ "Nia approves the trail-safe salt level and quietly asks for the recipe. First shared bond +1.", L"妮娅认可这份适合赶路的盐度，还悄悄问了配方。首次共餐羁绊 +1。", "Nia approves the trail-safe salt level and quietly asks for the recipe. First shared bond +1.", L"ニアは旅向けの塩加減を認め、そっと作り方を尋ねた。初回共食の絆+1。" },
		{ "Nia enjoys the broth again, but relationship meters do not accept catering invoices.", L"妮娅再次享用了汤，但关系量表不接受餐饮发票报销。", "Nia enjoys the broth again, but relationship meters do not accept catering invoices.", L"ニアは再びスープを楽しんだが、絆の計器はケータリング請求書を受理しない。" },
		{ "You confirm that seven boils make slime glaze edible. Six boils merely make it confident.", L"你确认七次沸腾能让史莱姆釉变得可食用；六次只能让它变得自信。", "You confirm that seven boils make slime glaze edible. Six boils merely make it confident.", L"七回煮れば食べられると確認した。六回ではスライムに自信を与えるだけだ。" },
		{ "Nia eats one glossy skewer, laughs at the texture, and takes a second. First shared bond +2.", L"妮娅吃下一串亮晶晶的烤串，被口感逗笑，又拿了第二串。首次共餐羁绊 +2。", "Nia eats one glossy skewer, laughs at the texture, and takes a second. First shared bond +2.", L"ニアは艶のある串を一本食べ、食感に笑い、二本目を取った。初回共食の絆+2。" },
		{ "Nia accepts another skewer. The guild still refuses to define the chewing noise.", L"妮娅又接过一串。公会仍拒绝为这种咀嚼声下定义。", "Nia accepts another skewer. The guild still refuses to define the chewing noise.", L"ニアはもう一本受け取った。ギルドは今もその咀嚼音の定義を拒んでいる。" },
		{ "The hunter stew restores everything except the audience your cooking deserved.", L"猎获炖锅恢复了一切，唯独没有恢复你这手厨艺理应拥有的观众。", "The hunter stew restores everything except the audience your cooking deserved.", L"狩猟シチューはすべてを回復した。あなたの料理にふさわしい観客以外は。" },
		{ "Nia names the hunter stew expedition-worthy and guards the last spoonful. First shared bond +3.", L"妮娅称这锅炖肉够得上远征级，还守住了最后一勺。首次共餐羁绊 +3。", "Nia names the hunter stew expedition-worthy and guards the last spoonful. First shared bond +3.", L"ニアは遠征級のシチューだと認め、最後の一匙を守った。初回共食の絆+3。" },
		{ "Nia shares the hunter stew again; trust remains earned by adventures, not unlimited refills.", L"妮娅再次共享猎获炖锅；信任仍要靠冒险赢得，而不是无限续碗。", "Nia shares the hunter stew again; trust remains earned by adventures, not unlimited refills.", L"ニアは再びシチューを分け合った。信頼はお代わり無制限ではなく、冒険で得るものだ。" },
		{ "Shared a prepared meal at the Wild Forest trail kitchen", L"在野林行路炊事架与队伍共享了料理", "SHARED A PREPARED MEAL AT THE WILD FOREST TRAIL KITCHEN", L"野森の旅人炊事場で用意した料理を一行と分け合った" },

		{ "Nia Rainpaw", L"妮娅·雨爪", "NIA RAINPAW", L"ニア・レインポウ" },
		{ "Nia Rainpaw - Greenfall Beastfolk Trailguard looking for party work", L"妮娅·雨爪——正在寻找队伍的绿瀑镇兽人寻路护卫", "NIA RAINPAW - GREENFALL BEASTFOLK TRAILGUARD LOOKING FOR PARTY WORK", L"ニア・レインポウ――同行者を探すグリーンフォールの獣人先導護衛" },
		{ "Beastfolk", L"兽人", "BEASTFOLK", L"獣人" },
		{ "Trailguard", L"寻路护卫", "TRAILGUARD", L"先導護衛" },
		{ "Survival rank 2 | Guard rank 1", L"生存阶位 2｜防护阶位 1", "SURVIVAL RANK 2 | GUARD RANK 1", L"生存ランク2｜防護ランク1" },
		{ "Notched saber | hide buckler | travel cloak", L"缺口马刀｜皮革圆盾｜旅行斗篷", "NOTCHED SABER | HIDE BUCKLER | TRAVEL CLOAK", L"刃こぼれしたサーベル｜革の小盾｜旅外套" },
		{ "Fit | no current injury", L"状态良好｜当前无伤", "FIT | NO CURRENT INJURY", L"健調｜現在負傷なし" },
		{ "Cautiously hopeful", L"谨慎地抱有期待", "CAUTIOUSLY HOPEFUL", L"慎重ながら前向き" },
		{ "Committed to the road", L"已决心同行", "COMMITTED TO THE ROAD", L"旅路に覚悟を決めた" },
		{ "Met in person outside the Greenfall Adventurer Guild", L"在绿瀑镇冒险者公会外亲自结识", "MET IN PERSON OUTSIDE THE GREENFALL ADVENTURER GUILD", L"グリーンフォール冒険者ギルドの外で本人と知り合った" },
		{ "Chart a safe trail to the forgotten Wild Forest shrine", L"绘出一条通往野林遗忘祠堂的安全路线", "CHART A SAFE TRAIL TO THE FORGOTTEN WILD FOREST SHRINE", L"野森の忘れられた祠へ続く安全な道を記す" },
		{ "DISCUSS TRAVEL TERMS WITH NIA", L"与妮娅商谈同行条件", "DISCUSS TRAVEL TERMS WITH NIA", L"ニアと同行条件を話す" },
		{ "RECRUIT NIA · COMPARE TRAVEL TERMS", L"招募妮娅 · 比较同行条件", "RECRUIT NIA · COMPARE TRAVEL TERMS", L"ニアを勧誘・同行条件を比較" },
		{ "Compare a cash retainer, prepared provisions, or a binding first-share promise before anyone joins.", L"在她加入前，比较现金定金、准备好的补给与具有约束力的首笔分成。", "COMPARE A CASH RETAINER, PREPARED PROVISIONS, OR A BINDING FIRST-SHARE PROMISE BEFORE ANYONE JOINS.", L"加入前に、現金の手付金、用意した補給品、最初の取り分の約束を比べる。" },
		{ "MANAGE SHARED TRAVEL INVENTORY", L"管理队伍旅行物资", "MANAGE SHARED TRAVEL INVENTORY", L"旅の共有荷物を管理" },
		{ "Give Nia a real item to share load, or take one back before the road changes.", L"把一件真实物品交给妮娅分担负重，或在路况变化前取回。", "GIVE NIA A REAL ITEM TO SHARE LOAD, OR TAKE ONE BACK BEFORE THE ROAD CHANGES.", L"実際の品をニアに渡して荷重を分けるか、道行きが変わる前に受け取る。" },
		{ "Talk to Nia Rainpaw", L"与妮娅·雨爪交谈", "TALK TO NIA RAINPAW", L"ニア・レインポウと話す" },
		{ "Compare three travel terms before inviting anyone.", L"邀请她之前，先比较三种同行条件。", "COMPARE THREE TRAVEL TERMS BEFORE INVITING ANYONE.", L"誘う前に、三つの同行条件を比べる。" },
		{ "Waiting outside the guild with her own goal, gear, and price.", L"她带着自己的目标、装备与开价，在公会外等候。", "WAITING OUTSIDE THE GUILD WITH HER OWN GOAL, GEAR, AND PRICE.", L"自分の目的、装備、条件を携えてギルドの外で待っている。" },
		{ "TRAVEL TERMS · NIA RAINPAW", L"同行条件 · 妮娅·雨爪", "TRAVEL TERMS · NIA RAINPAW", L"同行条件・ニア・レインポウ" },
		{ "ACCEPTANCE", L"接受概率", "ACCEPTANCE", L"承諾率" },
		{ "TONIC", L"药剂", "TONIC", L"薬" },
		{ "CHOOSE WHAT YOUR PROMISE COSTS", L"选择你的承诺要付出什么", "CHOOSE WHAT YOUR PROMISE COSTS", L"約束に何を支払うか選ぶ" },
		{ "PAY 4 GOLD ROAD RETAINER", L"支付 4 金币同行定金", "PAY 4 GOLD ROAD RETAINER", L"旅の手付金4ゴールドを払う" },
		{ "Immediate contract | starting bond 2 | no later debt", L"立即签约｜初始羁绊 2｜之后无欠款", "IMMEDIATE CONTRACT | STARTING BOND 2 | NO LATER DEBT", L"即時契約｜初期絆2｜後払いなし" },
		{ "You need 4 gold for the road retainer.", L"同行定金需要 4 金币。", "YOU NEED 4 GOLD FOR THE ROAD RETAINER.", L"旅の手付金に4ゴールド必要だ。" },
		{ "OFFER 1 SOOTHING TONIC", L"交出 1 瓶安神药剂", "OFFER 1 SOOTHING TONIC", L"安息薬を1本渡す" },
		{ "Prepared provision | starting bond 5 | the tonic is consumed", L"准备补给｜初始羁绊 5｜消耗该药剂", "PREPARED PROVISION | STARTING BOND 5 | THE TONIC IS CONSUMED", L"準備した補給品｜初期絆5｜薬を消費" },
		{ "Craft one Greenfall Soothing Tonic at the Moonleaf Apothecary first.", L"先在月叶药房制作一瓶绿瀑镇安神药剂。", "CRAFT ONE GREENFALL SOOTHING TONIC AT THE MOONLEAF APOTHECARY FIRST.", L"先に月葉薬房でグリーンフォール安息薬を1本作ろう。" },
		{ "PROMISE THE FIRST 4 GOLD OF SPOILS", L"承诺先分给她 4 金币战利品收益", "PROMISE THE FIRST 4 GOLD OF SPOILS", L"戦利品収入の最初の4ゴールドを約束" },
		{ "No cost now | Greenfall material sales pay Nia first | bond rises when settled", L"当前不付钱｜在绿瀑镇出售材料时优先偿付妮娅｜结清后羁绊提高", "NO COST NOW | GREENFALL MATERIAL SALES PAY NIA FIRST | BOND RISES WHEN SETTLED", L"今は無料｜グリーンフォールでの素材売却からニアへ優先支払い｜完済で絆上昇" },
		{ "KEEP TRAVELLING ALONE", L"继续独自旅行", "KEEP TRAVELLING ALONE", L"一人旅を続ける" },
		{ "No resources are spent and Nia remains free to consider another offer.", L"不会消耗资源，妮娅仍可继续考虑其他邀请。", "NO RESOURCES ARE SPENT AND NIA REMAINS FREE TO CONSIDER ANOTHER OFFER.", L"資源は使わず、ニアは別の誘いも検討できる。" },
		{ "The only companion slot is already filled.", L"唯一的同伴位置已经占用。", "THE ONLY COMPANION SLOT IS ALREADY FILLED.", L"唯一の仲間枠はすでに埋まっている。" },
		{ "THE PERSON MAKING THE DECISION", L"正在作决定的本人", "THE PERSON MAKING THE DECISION", L"決断する本人" },
		{ "CANDIDATE DOSSIER AND CONSEQUENCE", L"候选档案与签约后果", "CANDIDATE DOSSIER AND CONSEQUENCE", L"候補者記録と契約結果" },
		{ "ROLE / SKILLS", L"职责／技能", "ROLE / SKILLS", L"役割／技能" },
		{ "CONDITION / MORALE", L"伤势／士气", "CONDITION / MORALE", L"状態／士気" },
		{ "PERSONAL GOAL", L"个人目标", "PERSONAL GOAL", L"個人目標" },
		{ "CURRENT PARTY", L"当前队伍", "CURRENT PARTY", L"現在の部隊" },
		{ "ONE TRAILGUARD SLOT", L"一个寻路护卫位置", "ONE TRAILGUARD SLOT", L"先導護衛枠一つ" },
		{ "W/S SELECT   E / CLICK AGREE   ESC CLOSE · COSTS APPLY ONLY ON CONFIRM", L"W／S 选择　E／点击同意　ESC 关闭 · 仅在确认后结算代价", "W/S SELECT   E / CLICK AGREE   ESC CLOSE · COSTS APPLY ONLY ON CONFIRM", L"W／S 選択　E／クリック同意　ESC 閉じる・確定時のみ支払い" },
		{ "NIA CHECKS THE TERMS, NOT JUST THE HEROIC TONE.", L"妮娅在核对条件，不只是在听英雄腔。", "NIA CHECKS THE TERMS, NOT JUST THE HEROIC TONE.", L"ニアは英雄口調ではなく、条件を確かめている。" },
		{ "Nia accepted the 4-gold retainer and joined as your Trailguard.", L"妮娅收下 4 金币定金，以寻路护卫身份加入队伍。", "NIA ACCEPTED THE 4-GOLD RETAINER AND JOINED AS YOUR TRAILGUARD.", L"ニアは手付金4ゴールドを受け取り、先導護衛として加わった。" },
		{ "Nia accepted your field tonic as proof of preparation and joined with stronger trust.", L"妮娅把野外药剂视为准备充分的证明，以更高信任加入队伍。", "NIA ACCEPTED YOUR FIELD TONIC AS PROOF OF PREPARATION AND JOINED WITH STRONGER TRUST.", L"ニアは野外薬を準備の証と認め、より深い信頼と共に加わった。" },
		{ "Nia joined for the road. Your next 4 gold of Greenfall material sales belong to her first share.", L"妮娅加入了旅途；你接下来在绿瀑镇出售材料所得的前 4 金币归她作为首笔分成。", "NIA JOINED FOR THE ROAD. YOUR NEXT 4 GOLD OF GREENFALL MATERIAL SALES BELONG TO HER FIRST SHARE.", L"ニアが旅に加わった。次にグリーンフォールで素材を売った最初の4ゴールドは彼女の取り分となる。" },
		{ "Nia received her promised first share in full; your bond improved.", L"妮娅已收到完整的首笔分成；你们的羁绊提高了。", "NIA RECEIVED HER PROMISED FIRST SHARE IN FULL; YOUR BOND IMPROVED.", L"ニアは約束された最初の取り分を全額受け取り、絆が深まった。" },
		{ "Nia received part of her promised first share; the remainder is still owed.", L"妮娅已收到部分首笔分成；剩余款项仍未结清。", "NIA RECEIVED PART OF HER PROMISED FIRST SHARE; THE REMAINDER IS STILL OWED.", L"ニアは最初の取り分の一部を受け取った。残額はまだ未払いだ。" },
		{ "Nia is already travelling with you.", L"妮娅已经与你同行。", "NIA IS ALREADY TRAVELLING WITH YOU.", L"ニアはすでに同行している。" },
		{ "Nia can only settle travel terms while you are both in Greenfall.", L"只有你和妮娅都在绿瀑镇时才能商定同行条件。", "NIA CAN ONLY SETTLE TRAVEL TERMS WHILE YOU ARE BOTH IN GREENFALL.", L"同行条件を決められるのは、二人ともグリーンフォールにいる時だけだ。" },
		{ "Recruit Nia before assigning a travel order.", L"先招募妮娅，才能安排同行命令。", "RECRUIT NIA BEFORE ASSIGNING A TRAVEL ORDER.", L"旅の命令を決める前にニアを仲間にしよう。" },
		{ "Nia now travels in full assist: she will enter encounters, stay close, and attack after you commit.", L"妮娅现在采用同行协战：她会进入遭遇战、保持近距，并在你真正开战后攻击。", "NIA NOW TRAVELS IN FULL ASSIST: SHE WILL ENTER ENCOUNTERS, STAY CLOSE, AND ATTACK AFTER YOU COMMIT.", L"ニアは同行戦闘へ変更。遭遇戦に参加し、近くを保ち、あなたの開戦後に攻撃する。" },
		{ "Nia now follows defensively: she avoids starting exploration fights, but joins formal encounters.", L"妮娅现在谨慎同行：探索时不会主动挑起战斗，但进入正式遭遇后会参战。", "NIA NOW FOLLOWS DEFENSIVELY: SHE AVOIDS STARTING EXPLORATION FIGHTS, BUT JOINS FORMAL ENCOUNTERS.", L"ニアは慎重同行へ変更。探索中は戦闘を仕掛けないが、正式な遭遇戦には参戦する。" },
		{ "Nia moved to reserve. Her shared pack remains available, but she will not enter encounters.", L"妮娅已转入留守名单。共享背包仍可使用，但她不会进入遭遇战。", "NIA MOVED TO RESERVE. HER SHARED PACK REMAINS AVAILABLE, BUT SHE WILL NOT ENTER ENCOUNTERS.", L"ニアを待機名簿へ移した。共有荷物は使えるが、遭遇戦には参加しない。" },
		{ "Craft one Greenfall Soothing Tonic before offering expedition provisions.", L"先制作一瓶绿瀑镇安神药剂，才能把它作为远行补给。", "CRAFT ONE GREENFALL SOOTHING TONIC BEFORE OFFERING EXPEDITION PROVISIONS.", L"遠征用補給として渡す前に、グリーンフォール安息薬を1本作ろう。" },
		{ "Companion: Nia Rainpaw | Trailguard | following", L"同伴：妮娅·雨爪｜寻路护卫｜正在跟随", "COMPANION: NIA RAINPAW | TRAILGUARD | FOLLOWING", L"仲間：ニア・レインポウ｜先導護衛｜追従中" },
		{ "Companion: Nia Rainpaw | Trailguard | assisted in combat", L"同伴：妮娅·雨爪｜寻路护卫｜已参与协战", "COMPANION: NIA RAINPAW | TRAILGUARD | ASSISTED IN COMBAT", L"仲間：ニア・レインポウ｜先導護衛｜戦闘支援済み" },
		{ "Companion: Nia Rainpaw is considering terms in Greenfall", L"同伴：妮娅·雨爪正在绿瀑镇考虑同行条件", "COMPANION: NIA RAINPAW IS CONSIDERING TERMS IN GREENFALL", L"仲間：ニア・レインポウはグリーンフォールで条件を検討中" },
		{ "SHARED TRAVEL INVENTORY", L"队伍旅行物资", "SHARED TRAVEL INVENTORY", L"旅の共有荷物" },
		{ "YOUR PACK", L"你的背包", "YOUR PACK", L"あなたの荷物" },
		{ "NIA'S PACK", L"妮娅背包", "NIA'S PACK", L"ニアの荷物" },
		{ "NIA'S TRAIL PACK", L"妮娅的寻路背包", "NIA'S TRAIL PACK", L"ニアの先導荷物" },
		{ "NIA LOAD", L"妮娅负重", "NIA LOAD", L"ニアの荷重" },
		{ "Carried by Nia Rainpaw", L"由妮娅·雨爪携带", "CARRIED BY NIA RAINPAW", L"ニア・レインポウが所持" },
		{ "GIVE ONE TO NIA", L"交给妮娅一个", "GIVE ONE TO NIA", L"1個ニアに渡す" },
		{ "TAKE ONE FROM NIA", L"从妮娅处取回一个", "TAKE ONE FROM NIA", L"ニアから1個受け取る" },
		{ "Recruit a present companion before sharing pack weight.", L"先招募一名在场同伴，才能分担背包负重。", "RECRUIT A PRESENT COMPANION BEFORE SHARING PACK WEIGHT.", L"荷重を分担するには、その場にいる仲間を先に雇おう。" },
		{ "Unequip this item before handing it to Nia.", L"先卸下这件物品，再交给妮娅。", "UNEQUIP THIS ITEM BEFORE HANDING IT TO NIA.", L"この品を外してからニアに渡そう。" },
		{ "Nia's trail pack cannot carry that extra weight.", L"妮娅的寻路背包装不下这份额外重量。", "NIA'S TRAIL PACK CANNOT CARRY THAT EXTRA WEIGHT.", L"ニアの先導荷物には、その重さを追加できない。" },
		{ "Choose an origin before sharing party supplies.", L"先选择出身，才能分配队伍物资。", "CHOOSE AN ORIGIN BEFORE SHARING PARTY SUPPLIES.", L"隊の物資を分ける前に、出自を選ぼう。" },
		{ "That item moved before the handover could finish.", L"交接完成前，那件物品已经不在原处。", "THAT ITEM MOVED BEFORE THE HANDOVER COULD FINISH.", L"受け渡しが終わる前に、その品は移動してしまった。" },
		{ "Nia packed one item. Your load fell and her trail-pack load rose.", L"妮娅收好了一件物品：你的负重下降，她的寻路背包负重上升。", "NIA PACKED ONE ITEM. YOUR LOAD FELL AND HER TRAIL-PACK LOAD ROSE.", L"ニアが1個収納した。あなたの荷重は減り、彼女の先導荷物は重くなった。" },
		{ "Nia is not currently travelling with you.", L"妮娅目前没有与你同行。", "NIA IS NOT CURRENTLY TRAVELLING WITH YOU.", L"ニアは現在同行していない。" },
		{ "Nia no longer has that item in her trail pack.", L"妮娅的寻路背包里已经没有那件物品。", "NIA NO LONGER HAS THAT ITEM IN HER TRAIL PACK.", L"ニアの先導荷物には、もうその品がない。" },
		{ "You took one item back from Nia. Her load fell and yours rose.", L"你从妮娅处取回一件物品：她的负重下降，你的负重上升。", "YOU TOOK ONE ITEM BACK FROM NIA. HER LOAD FELL AND YOURS ROSE.", L"ニアから1個受け取った。彼女の荷重は減り、あなたの荷重は増えた。" },
		{ "ITEM RETURN REQUESTED.", L"正在取回物品。", "ITEM RETURN REQUESTED.", L"品物を受け取る。" },
		{ "ITEM HANDOVER REQUESTED.", L"正在交付物品。", "ITEM HANDOVER REQUESTED.", L"品物を渡す。" },
		{ "ARROWS SELECT   Q FILTER   R SORT   E EQUIP / USE   T GIVE / TAKE   C CHARACTER   I / ESC CLOSE", L"方向键选择　Q 筛选　R 排序　E 装备／使用　T 交付／取回　C 角色　I／ESC 关闭", "ARROWS SELECT   Q FILTER   R SORT   E EQUIP / USE   T GIVE / TAKE   C CHARACTER   I / ESC CLOSE", L"方向キー 選択　Q 絞込　R 並替　E 装備／使用　T 渡す／受取　C キャラクター　I／ESC 閉じる" },

		{ "PLAN NIA'S MOONPATH EXPEDITION", L"规划妮娅的月径远行", "PLAN NIA'S MOONPATH EXPEDITION", L"ニアの月径遠征を計画する" },
		{ "Choose who carries the risk, then chart separated Wild Forest landmarks in person.", L"决定由谁承担风险，再亲自前往野林中彼此分隔的地标绘路。", "CHOOSE WHO CARRIES THE RISK, THEN CHART SEPARATED WILD FOREST LANDMARKS IN PERSON.", L"誰が危険を負うか決め、野森に離れて点在する目印を自分たちで記録する。" },
		{ "LET NIA LEAD THE LONG SCOUT", L"让妮娅领路进行长线侦察", "LET NIA LEAD THE LONG SCOUT", L"ニアに長距離偵察を任せる" },
		{ "No item cost | survey 3 landmarks | clear hostile trail pressure | balanced bond and growth", L"不耗物品｜勘察 3 处地标｜清除沿途敌情｜羁绊与成长均衡", "NO ITEM COST | SURVEY 3 LANDMARKS | CLEAR HOSTILE TRAIL PRESSURE | BALANCED BOND AND GROWTH", L"品物消費なし｜目印3か所｜街道の敵を排除｜絆と成長は均衡" },
		{ "UNFOLD A PATCHWORK WARD SHORTCUT", L"展开拼装护符走捷径", "UNFOLD A PATCHWORK WARD SHORTCUT", L"継ぎ接ぎ結界で近道する" },
		{ "Consume 1 ward kit from either pack | survey any 2 landmarks | hostile clearing optional", L"从任一背包消耗 1 个护符套件｜任意勘察 2 处｜可绕过清敌", "CONSUME 1 WARD KIT FROM EITHER PACK | SURVEY ANY 2 LANDMARKS | HOSTILE CLEARING OPTIONAL", L"どちらかの荷物から結界具1個消費｜任意の目印2か所｜敵排除は任意" },
		{ "SHARE A SOOTHING TONIC AND PUSH DEEP", L"共享安神药并深入强探", "SHARE A SOOTHING TONIC AND PUSH DEEP", L"安息薬を分けて奥まで踏み込む" },
		{ "Consume 1 tonic from either pack | survey 3 landmarks | clear hostility | highest bond and growth", L"从任一背包消耗 1 瓶药剂｜勘察 3 处｜清除敌情｜羁绊与成长最高", "CONSUME 1 TONIC FROM EITHER PACK | SURVEY 3 LANDMARKS | CLEAR HOSTILITY | HIGHEST BOND AND GROWTH", L"どちらかの荷物から薬1本消費｜目印3か所｜敵を排除｜絆と成長が最大" },
		{ "BACK TO NIA", L"返回与妮娅交谈", "BACK TO NIA", L"ニアとの会話に戻る" },
		{ "Keep every provision and continue the face-to-face conversation.", L"保留全部补给，继续面对面交谈。", "KEEP EVERY PROVISION AND CONTINUE THE FACE-TO-FACE CONVERSATION.", L"補給品をすべて残し、対面での会話を続ける。" },
		{ "Recruit Nia in Greenfall first.", L"先在绿瀑镇亲自招募妮娅。", "RECRUIT NIA IN GREENFALL FIRST.", L"まずグリーンフォールでニアを仲間にする。" },
		{ "This Moonpath has already been charted.", L"这条月径已经绘制完成。", "THIS MOONPATH HAS ALREADY BEEN CHARTED.", L"この月径はすでに記録済みだ。" },
		{ "The party is already committed to the current route.", L"队伍已经投入当前路线。", "THE PARTY IS ALREADY COMMITTED TO THE CURRENT ROUTE.", L"一行はすでに現在の経路へ出発している。" },
		{ "Craft a Patchwork Ward Kit at the Moonleaf Apothecary or take one back from Nia's pack.", L"在月叶药房制作拼装护符套件，或从妮娅背包取回一个。", "CRAFT A PATCHWORK WARD KIT AT THE MOONLEAF APOTHECARY OR TAKE ONE BACK FROM NIA'S PACK.", L"月葉薬房で継ぎ接ぎ結界具を作るか、ニアの荷物から受け取る。" },
		{ "Brew a Greenfall Soothing Tonic or take one back from Nia's pack.", L"酿制一瓶绿瀑镇安神药，或从妮娅背包取回一瓶。", "BREW A GREENFALL SOOTHING TONIC OR TAKE ONE BACK FROM NIA'S PACK.", L"グリーンフォール安息薬を調合するか、ニアの荷物から受け取る。" },
		{ "MOONPATH EXPEDITION · NIA RAINPAW", L"月径远行 · 妮娅·雨爪", "MOONPATH EXPEDITION · NIA RAINPAW", L"月径遠征・ニア・レインポウ" },
		{ "WARD", L"护符", "WARD", L"結界具" },
		{ "CHOOSE WHO CARRIES THE RISK", L"选择由谁承担风险", "CHOOSE WHO CARRIES THE RISK", L"誰が危険を負うか選ぶ" },
		{ "YOUR TRAILGUARD IN THE WORLD", L"世界中真实存在的寻路护卫", "YOUR TRAILGUARD IN THE WORLD", L"世界に実在する先導護衛" },
		{ "ROUTE, RISK AND LASTING RESULT", L"路线、风险与持续结果", "ROUTE, RISK AND LASTING RESULT", L"経路・危険・残る結果" },
		{ "FIELD OBJECTIVE", L"野外目标", "FIELD OBJECTIVE", L"現地目標" },
		{ "CURRENT PARTY STATE", L"当前队伍状态", "CURRENT PARTY STATE", L"現在の一行状態" },
		{ "RETREAT RULE", L"撤退规则", "RETREAT RULE", L"撤退規則" },
		{ "FULL CAMPFIRE RESULT", L"营火完整结算", "FULL CAMPFIRE RESULT", L"焚き火での完全成果" },
		{ "Survey 3 separated landmarks and clear one hostile trail threat before campfire settlement.", L"勘察 3 处彼此分隔的地标，并在营火结算前清除一股沿途敌情。", "SURVEY 3 SEPARATED LANDMARKS AND CLEAR ONE HOSTILE TRAIL THREAT BEFORE CAMPFIRE SETTLEMENT.", L"離れた目印3か所を調べ、焚き火でまとめる前に街道の敵を一度排除する。" },
		{ "Consume the ward now; survey any 2 landmarks. The warded bypass makes hostile clearing optional.", L"现在消耗护符；任意勘察 2 处地标。结界绕行使清敌变为可选。", "CONSUME THE WARD NOW; SURVEY ANY 2 LANDMARKS. THE WARDED BYPASS MAKES HOSTILE CLEARING OPTIONAL.", L"今ここで結界具を消費し、任意の目印2か所を調べる。結界の迂回路なら敵排除は任意。" },
		{ "Consume the tonic now; survey 3 landmarks and clear hostility. Nia begins fully recovered.", L"现在消耗药剂；勘察 3 处并清除敌情。妮娅以完全恢复状态出发。", "CONSUME THE TONIC NOW; SURVEY 3 LANDMARKS AND CLEAR HOSTILITY. NIA BEGINS FULLY RECOVERED.", L"今ここで薬を消費し、目印3か所と敵排除を行う。ニアは全快で出発する。" },
		{ "Moonpath folio · bond +3 · 34 XP · Survival/Leadership practice · route credit", L"月径勘图册｜羁绊 +3｜34 经验｜生存／统御历练｜路线声望", "MOONPATH FOLIO · BOND +3 · 34 XP · SURVIVAL/LEADERSHIP PRACTICE · ROUTE CREDIT", L"月径調査帳｜絆+3｜経験34｜生存／統率訓練｜街道評価" },
		{ "Moonpath folio · bond +2 · 24 XP · shorter reliable route · route credit", L"月径勘图册｜羁绊 +2｜24 经验｜较短可靠路线｜路线声望", "MOONPATH FOLIO · BOND +2 · 24 XP · SHORTER RELIABLE ROUTE · ROUTE CREDIT", L"月径調査帳｜絆+2｜経験24｜短く確かな経路｜街道評価" },
		{ "Moonpath folio · bond +5 · 42 XP · strongest shared-growth result · route credit", L"月径勘图册｜羁绊 +5｜42 经验｜最高共同成长｜路线声望", "MOONPATH FOLIO · BOND +5 · 42 XP · STRONGEST SHARED-GROWTH RESULT · ROUTE CREDIT", L"月径調査帳｜絆+5｜経験42｜最大の共同成長｜街道評価" },
		{ "Leave Wild Forest early to bank partial notes. Committed items are never refunded.", L"提前离开野林会保留部分笔记；已经投入的物品绝不返还。", "LEAVE WILD FOREST EARLY TO BANK PARTIAL NOTES. COMMITTED ITEMS ARE NEVER REFUNDED.", L"野森を早く離れれば一部の記録は残る。投入した品は返却されない。" },
		{ "W/S SELECT   E / CLICK COMMIT   ESC CLOSE · PROVISIONS ARE SPENT ON COMMIT", L"W／S 选择　E／点击投入　ESC 关闭 · 确认路线即消耗补给", "W/S SELECT   E / CLICK COMMIT   ESC CLOSE · PROVISIONS ARE SPENT ON COMMIT", L"W／S 選択　E／クリック出発　ESC 閉じる・確定時に補給品を消費" },
		{ "THE PARTY COMMITS THIS PREPARATION TO THE ROAD.", L"队伍把这项准备真正投入旅途。", "THE PARTY COMMITS THIS PREPARATION TO THE ROAD.", L"一行はこの準備を旅路へ投入する。" },
		{ "available", L"可规划", "AVAILABLE", L"計画可能" },
		{ "in_progress", L"远行中", "IN PROGRESS", L"遠征中" },
		{ "partial_return", L"部分撤回", "PARTIAL RETURN", L"部分帰還" },
		{ "charted", L"已绘制", "CHARTED", L"記録完了" },
		{ "locked", L"未解锁", "LOCKED", L"未解放" },
		{ "Nia's Moonpath Survey", L"妮娅的月径勘察", "NIA'S MOONPATH SURVEY", L"ニアの月径調査" },
		{ "The Moonpath is charted. The survey folio now belongs to the travelling party.", L"月径已经绘成，勘图册现在属于旅行队伍。", "THE MOONPATH IS CHARTED. THE SURVEY FOLIO NOW BELONGS TO THE TRAVELLING PARTY.", L"月径の記録が完成し、調査帳は旅の一行のものとなった。" },
		{ "Survey separated Moonpath landmarks, meet this plan's danger condition, then regroup at the forest campfire.", L"勘察彼此分隔的月径地标，满足当前计划的危险条件，再到林中营火会合。", "SURVEY SEPARATED MOONPATH LANDMARKS, MEET THIS PLAN'S DANGER CONDITION, THEN REGROUP AT THE FOREST CAMPFIRE.", L"離れた月径の目印を調べ、計画の危険条件を満たしてから森の焚き火へ集合する。" },
		{ "Choose how the party will chart Nia's route to the forgotten Wild Forest shrine.", L"选择队伍如何绘制妮娅通往野林遗忘祠堂的路线。", "CHOOSE HOW THE PARTY WILL CHART NIA'S ROUTE TO THE FORGOTTEN WILD FOREST SHRINE.", L"野森の忘れられた祠へ向かうニアの経路を、どう記すか選ぶ。" },
		{ "Recruit Nia in person before planning her Moonpath expedition.", L"先亲自招募妮娅，才能规划她的月径远行。", "RECRUIT NIA IN PERSON BEFORE PLANNING HER MOONPATH EXPEDITION.", L"月径遠征を計画する前に、ニア本人を仲間にする。" },
		{ "Hostile trail pressure: cleared", L"沿途敌情：已清除", "HOSTILE TRAIL PRESSURE: CLEARED", L"街道の敵：排除済み" },
		{ "Hostile trail pressure: not cleared", L"沿途敌情：未清除", "HOSTILE TRAIL PRESSURE: NOT CLEARED", L"街道の敵：未排除" },
		{ "Patchwork ward route: hostile clearing optional", L"拼装护符路线：可绕过清敌", "PATCHWORK WARD ROUTE: HOSTILE CLEARING OPTIONAL", L"継ぎ接ぎ結界経路：敵排除は任意" },
		{ "Permanent session result: survey folio, party bond, growth, and Greenfall route credit.", L"本次会话持续结果：勘图册、队伍羁绊、成长与绿瀑镇路线声望。", "PERMANENT SESSION RESULT: SURVEY FOLIO, PARTY BOND, GROWTH, AND GREENFALL ROUTE CREDIT.", L"今回の継続結果：調査帳、隊の絆、成長、グリーンフォール街道評価。" },
		{ "Leaving Wild Forest early keeps partial survey credit but spends committed provisions.", L"提前离开野林会保留部分勘察，但已投入补给仍会消耗。", "LEAVING WILD FOREST EARLY KEEPS PARTIAL SURVEY CREDIT BUT SPENDS COMMITTED PROVISIONS.", L"野森を早く離れると一部調査は残るが、投入した補給品は消費される。" },
		{ "Full result: route folio, party bond, survival/leadership growth", L"完整结果：路线勘图册、队伍羁绊、生存／统御成长", "FULL RESULT: ROUTE FOLIO, PARTY BOND, SURVIVAL/LEADERSHIP GROWTH", L"完全成果：経路調査帳、隊の絆、生存／統率成長" },
		{ "Moonpath Survey Folio secured", L"已取得月径勘图册", "MOONPATH SURVEY FOLIO SECURED", L"月径調査帳を確保" },
		{ "Nia has already copied this landmark into the current route notes.", L"妮娅已经把这处地标记入本次路线笔记。", "NIA HAS ALREADY COPIED THIS LANDMARK INTO THE CURRENT ROUTE NOTES.", L"ニアはこの目印を今回の経路メモにすでに記した。" },
		{ "The west hunter cairn is entered into the Moonpath folio.", L"西侧猎径石堆已记入月径勘图册。", "THE WEST HUNTER CAIRN IS ENTERED INTO THE MOONPATH FOLIO.", L"西の狩人ケルンを月径調査帳に記した。" },
		{ "The raider signpost and its ambush angles are entered into the Moonpath folio.", L"匪徒路标及其伏击角度已记入月径勘图册。", "THE RAIDER SIGNPOST AND ITS AMBUSH ANGLES ARE ENTERED INTO THE MOONPATH FOLIO.", L"襲撃者の道標と待ち伏せ角度を月径調査帳に記した。" },
		{ "The old shrine overlook is entered into the Moonpath folio.", L"旧祠望石已记入月径勘图册。", "THE OLD SHRINE OVERLOOK IS ENTERED INTO THE MOONPATH FOLIO.", L"古祠の見晴らし所を月径調査帳に記した。" },
		{ "The hostile trail pressure is cleared. Nia marks the fight instead of pretending it was weather.", L"沿途敌情已经清除；妮娅把战斗记进地图，而不是假装那只是天气。", "THE HOSTILE TRAIL PRESSURE IS CLEARED. NIA MARKS THE FIGHT INSTEAD OF PRETENDING IT WAS WEATHER.", L"街道の敵を排除した。ニアは天気のせいにせず、戦いを地図へ記す。" },
		{ "The campfire is safe enough to breathe, but Nia still needs more route landmarks.", L"营火旁已经能喘口气，但妮娅还需要更多路线地标。", "THE CAMPFIRE IS SAFE ENOUGH TO BREATHE, BUT NIA STILL NEEDS MORE ROUTE LANDMARKS.", L"焚き火では一息つけるが、ニアにはまだ経路の目印が必要だ。" },
		{ "The notes are complete, but hostile trail pressure still blocks a trustworthy route.", L"笔记已经完整，但沿途敌情仍让这条路线无法令人信任。", "THE NOTES ARE COMPLETE, BUT HOSTILE TRAIL PRESSURE STILL BLOCKS A TRUSTWORTHY ROUTE.", L"記録は揃ったが、街道の敵が残り、信頼できる経路にならない。" },
		{ "Moonpath charted at the campfire. The survey folio, party bond, and Greenfall route credit are secured.", L"月径已在营火旁整理完成；勘图册、队伍羁绊与绿瀑镇路线声望均已获得。", "MOONPATH CHARTED AT THE CAMPFIRE. THE SURVEY FOLIO, PARTY BOND, AND GREENFALL ROUTE CREDIT ARE SECURED.", L"焚き火で月径をまとめ終えた。調査帳、隊の絆、グリーンフォール街道評価を獲得。" },
		{ "Recruit Nia in person before planning a shared expedition.", L"先亲自招募妮娅，才能规划共同远行。", "RECRUIT NIA IN PERSON BEFORE PLANNING A SHARED EXPEDITION.", L"共同遠征を計画する前に、ニア本人を仲間にする。" },
		{ "Discuss Nia's personal route while both of you are safely in Greenfall.", L"你和妮娅都安全待在绿瀑镇时，再讨论她的个人路线。", "DISCUSS NIA'S PERSONAL ROUTE WHILE BOTH OF YOU ARE SAFELY IN GREENFALL.", L"二人ともグリーンフォールで安全な時に、ニアの個人経路を相談する。" },
		{ "The party is already committed to a Moonpath attempt.", L"队伍已经投入一次月径尝试。", "THE PARTY IS ALREADY COMMITTED TO A MOONPATH ATTEMPT.", L"一行はすでに月径調査へ出発している。" },
		{ "The Moonpath survey is already complete.", L"月径勘察已经完成。", "THE MOONPATH SURVEY IS ALREADY COMPLETE.", L"月径調査はすでに完了している。" },
		{ "A Patchwork Ward Kit is required in either travel pack.", L"两人的旅行背包中至少需要一个拼装护符套件。", "A PATCHWORK WARD KIT IS REQUIRED IN EITHER TRAVEL PACK.", L"どちらかの旅荷物に継ぎ接ぎ結界具が必要だ。" },
		{ "A Greenfall Soothing Tonic is required in either travel pack.", L"两人的旅行背包中至少需要一瓶绿瀑镇安神药。", "A GREENFALL SOOTHING TONIC IS REQUIRED IN EITHER TRAVEL PACK.", L"どちらかの旅荷物にグリーンフォール安息薬が必要だ。" },
		{ "Ward committed. Survey any two Moonpath landmarks, then regroup at the Wild Forest campfire.", L"护符已投入。任意勘察两处月径地标，再到野林营火会合。", "WARD COMMITTED. SURVEY ANY TWO MOONPATH LANDMARKS, THEN REGROUP AT THE WILD FOREST CAMPFIRE.", L"結界具を投入した。月径の目印を任意に2か所調べ、野森の焚き火へ集合する。" },
		{ "Tonic shared. Survey all three landmarks, clear hostile pressure, then regroup at the campfire.", L"药剂已共享。勘察全部三处地标、清除敌情，再到营火会合。", "TONIC SHARED. SURVEY ALL THREE LANDMARKS, CLEAR HOSTILE PRESSURE, THEN REGROUP AT THE CAMPFIRE.", L"薬を分けた。目印3か所をすべて調べ、敵を排除して焚き火へ集合する。" },
		{ "Nia takes the lead. Survey all three landmarks, clear hostile pressure, then regroup at the campfire.", L"妮娅领路。勘察全部三处地标、清除敌情，再到营火会合。", "NIA TAKES THE LEAD. SURVEY ALL THREE LANDMARKS, CLEAR HOSTILE PRESSURE, THEN REGROUP AT THE CAMPFIRE.", L"ニアが先導する。目印3か所をすべて調べ、敵を排除して焚き火へ集合する。" },
		{ "Moonpath Survey Folio", L"月径勘图册", "MOONPATH SURVEY FOLIO", L"月径調査帳" },
		{ "Nia drew the route. You supplied the footprints, sword dents, and one professionally revised retreat arrow.", L"路线由妮娅绘制；你贡献了脚印、剑痕，以及一枚经过专业修订的撤退箭头。", "NIA DREW THE ROUTE. YOU SUPPLIED THE FOOTPRINTS, SWORD DENTS, AND ONE PROFESSIONALLY REVISED RETREAT ARROW.", L"経路はニアが描いた。あなたは足跡、剣傷、そして専門的に修正された撤退矢印を提供した。" },
		{ "Charted with Nia in Wild Forest", L"与妮娅在野林共同绘制", "CHARTED WITH NIA IN WILD FOREST", L"ニアと野森で共同作成" },
		{ "Wild Forest Moonpath West Cairn - survey with Nia", L"野林月径·西侧猎径石堆——与妮娅勘察", "WILD FOREST MOONPATH WEST CAIRN - SURVEY WITH NIA", L"野森月径・西の狩人ケルン――ニアと調査" },
		{ "Wild Forest Moonpath Raider Signpost - survey with Nia", L"野林月径·匪徒路标——与妮娅勘察", "WILD FOREST MOONPATH RAIDER SIGNPOST - SURVEY WITH NIA", L"野森月径・襲撃者の道標――ニアと調査" },
		{ "Wild Forest Moonpath Shrine Overlook - survey with Nia", L"野林月径·旧祠望石——与妮娅勘察", "WILD FOREST MOONPATH SHRINE OVERLOOK - SURVEY WITH NIA", L"野森月径・古祠の見晴らし所――ニアと調査" },
		{ "Nia Rainpaw - Beastfolk Trailguard follows and assists", L"妮娅·雨爪——兽人寻路护卫，跟随并协战", "NIA RAINPAW - BEASTFOLK TRAILGUARD FOLLOWS AND ASSISTS", L"ニア・レインポウ――追従し戦う獣人先導護衛" },

		{ "ALCHEMY / STABLE", L"炼金／稳定", "ALCHEMY / STABLE", L"錬金／安定" },
		{ "ALCHEMY / VOLATILE", L"炼金／不稳定", "ALCHEMY / VOLATILE", L"錬金／不安定" },
		{ "CRAFT / FIELD TOOL", L"工艺／野外工具", "CRAFT / FIELD TOOL", L"工芸／野外道具" },
		{ "A forgiving first field formula: leaf for recovery, gel for a slow release.", L"宽容的第一张野外配方：叶片负责恢复，凝胶负责缓释。", "A forgiving first field formula: leaf for recovery, gel for a slow release.", L"失敗しにくい最初の野外処方。葉で回復し、ゲルでゆっくり効かせる。" },
		{ "Ancient geometry convinces a monster extract that caution is optional.", L"古老几何学成功说服魔物提取物：谨慎属于可选项。", "Ancient geometry convinces a monster extract that caution is optional.", L"古代幾何学が魔物抽出液を説得する――慎重さは任意だ、と。" },
		{ "Stitched hide and confiscated metal unfold into one emphatic refusal to die.", L"缝合兽皮与没收金属展开后，会非常坚决地拒绝死亡。", "Stitched hide and confiscated metal unfold into one emphatic refusal to die.", L"縫った皮と没収金属を広げ、死を断固として拒否する。" },
		{ "USE: Restore 36 health and 30 stamina.", L"使用：恢复 36 点生命与 30 点体力。", "USE: Restore 36 health and 30 stamina.", L"使用：生命36とスタミナ30を回復。" },
		{ "SIDE EFFECT: None recorded. Suspiciously professional.", L"副作用：暂无记录。专业得令人不安。", "SIDE EFFECT: None recorded. Suspiciously professional.", L"副作用：記録なし。妙に職業的で怪しい。" },
		{ "USE: Restore 60 health.", L"使用：恢复 60 点生命。", "USE: Restore 60 health.", L"使用：生命を60回復。" },
		{ "SIDE EFFECT: Current stamina is drained to zero.", L"副作用：当前体力降为零。", "SIDE EFFECT: Current stamina is drained to zero.", L"副作用：現在のスタミナが0になる。" },
		{ "USE: Gain 4 seconds of protection.", L"使用：获得 4 秒防护。", "USE: Gain 4 seconds of protection.", L"使用：4秒間の防護を得る。" },
		{ "TRADE-OFF: Consumes trophies that could have been sold.", L"取舍：会消耗原本可以出售的战利品。", "TRADE-OFF: Consumes trophies that could have been sold.", L"取捨：売却できた戦利品を消費する。" },
		{ "Gather in Wild Forest or buy at Greenfall market", L"在野林采集，或在绿瀑镇市场购买", "Gather in Wild Forest or buy at Greenfall market", L"野森で採取、またはグリーンフォール市場で購入" },
		{ "Defeat slimes on wild roads", L"击败荒野道路上的史莱姆", "Defeat slimes on wild roads", L"荒野の街道でスライムを倒す" },
		{ "Defeat goblins or large monsters", L"击败哥布林或大型魔物", "Defeat goblins or large monsters", L"ゴブリンまたは大型魔物を倒す" },
		{ "Open the sealed chest in Old Ruins", L"打开旧遗迹中的封印宝箱", "Open the sealed chest in Old Ruins", L"旧遺跡の封印箱を開ける" },
		{ "Defeat road bandits", L"击败道路强盗", "Defeat road bandits", L"街道の盗賊を倒す" },
		{ "That formula is not available at this facility.", L"这个设施不提供该配方。", "That formula is not available at this facility.", L"この施設ではその処方を扱っていない。" },
		{ "That prepared item is not in your pack.", L"背包里没有这件准备物品。", "That prepared item is not in your pack.", L"その準備品は荷物にない。" },
		{ "The ward is already active. Keep this kit for the next opening.", L"护符仍在生效；把这套留给下一个破绽。", "The ward is already active. Keep this kit for the next opening.", L"結界はまだ有効だ。次の隙まで取っておこう。" },
		{ "You are already too healthy and rested for this item to change anything.", L"你现在过于健康且精力充沛，使用它不会改变任何状态。", "You are already too healthy and rested for this item to change anything.", L"今は健康で十分休めており、この品を使っても何も変わらない。" },
		{ "Soothing tonic used: health and stamina restored.", L"已使用安神药剂：生命与体力得到恢复。", "Soothing tonic used: health and stamina restored.", L"安息薬を使用：生命とスタミナが回復した。" },
		{ "Hunter tonic used: wounds close; stamina debt is collected immediately.", L"已使用猎手药剂：伤口闭合，体力欠账立即上门。", "Hunter tonic used: wounds close; stamina debt is collected immediately.", L"狩人薬を使用：傷は閉じ、スタミナの借金は即時徴収された。" },
		{ "Patchwork ward deployed: four seconds of protection are active.", L"拼装护符已展开：4 秒防护开始生效。", "Patchwork ward deployed: four seconds of protection are active.", L"継ぎ接ぎ結界を展開：4秒間の防護が有効。" },
		{ "Batch complete. The prepared item entered your pack; its displayed effect is now available.", L"制作完成；准备物品已进入背包，显示的效果现在可以实际使用。", "Batch complete. The prepared item entered your pack; its displayed effect is now available.", L"製作完了。準備品が荷物に入り、表示された効果を実際に使える。" },
		{ "Prepared a usable field item at Greenfall Moonleaf Apothecary", L"在绿瀑镇月叶药房制成了可用的野外物品", "Prepared a usable field item at Greenfall Moonleaf Apothecary", L"グリーンフォール月葉薬房で実用品を作った" },

		{ "CHARACTER & GROWTH", L"人物与成长", "CHARACTER & GROWTH", L"キャラクターと成長" },
		{ "Meaningful actions shape skills; milestones change real systems.", L"有意义的行动塑造技能；里程碑会改变真实系统。", "Meaningful actions shape skills; milestones change real systems.", L"意味ある行動が技能を育て、節目が実際の仕組みを変える。" },
		{ "MILESTONE POINTS", L"里程碑点数", "MILESTONE POINTS", L"節目ポイント" },
		{ "SKILL PRACTICE", L"技能历练", "SKILL PRACTICE", L"技能の鍛錬" },
		{ "SAFE REPETITION GIVES NO FULL CREDIT", L"安全重复不会获得完整成长", "SAFE REPETITION GIVES NO FULL CREDIT", L"安全な反復だけでは十分に成長しない" },
		{ "MELEE", L"近战", "MELEE", L"近接" },
		{ "GUARD", L"防护", "GUARD", L"防護" },
		{ "RANGED", L"远程", "RANGED", L"遠隔" },
		{ "ARCANE", L"奥术", "ARCANE", L"秘術" },
		{ "SURVIVAL", L"生存", "SURVIVAL", L"生存" },
		{ "CRAFT", L"工艺", "CRAFT", L"工芸" },
		{ "ALCHEMY", L"炼金", "ALCHEMY", L"錬金" },
		{ "NEGOTIATION", L"交涉", "NEGOTIATION", L"交渉" },
		{ "LEADERSHIP", L"统御", "LEADERSHIP", L"統率" },
		{ "Weapon timing, pressure, and close-range control.", L"掌握武器节奏、压制与近身控制。", "Weapon timing, pressure, close control.", L"武器の間合い、圧力、近距離の制御。" },
		{ "Blocking, armor use, and holding dangerous ground.", L"格挡、运用护甲并守住危险阵地。", "Blocking, armor, and holding ground.", L"防御、鎧の運用、危険な場所の維持。" },
		{ "Aiming, spacing, and ammunition discipline.", L"瞄准、距离控制与弹药规划。", "Aim, spacing, and ammunition control.", L"照準、間合い、弾薬の管理。" },
		{ "Reading, shaping, and surviving otherworld magic.", L"理解、塑造并承受异界魔法。", "Shape and survive otherworld magic.", L"異界の魔法を読み、操り、生き延びる。" },
		{ "Routes, gathering, camps, and living hazards.", L"路线、采集、营地与环境危险。", "Routes, gathering, camps, and hazards.", L"経路、採集、野営、環境の危険。" },
		{ "Repair, salvage, tools, and reliable construction.", L"修理、拆解、工具与可靠建造。", "Repair, salvage, tools, and building.", L"修理、回収、道具、確かな建造。" },
		{ "Medicine, reagents, food, and volatile mixtures.", L"药物、试剂、料理与不稳定调合物。", "Medicine, reagents, food, and mixtures.", L"薬、試薬、料理、不安定な調合物。" },
		{ "Terms, motives, prices, and difficult promises.", L"条款、动机、价格与难兑现的承诺。", "Terms, motives, prices, and promises.", L"条件、動機、価格、難しい約束。" },
		{ "Coordination, morale, training, and delegation.", L"协调、士气、训练与委派。", "Coordination, morale, and delegation.", L"連携、士気、訓練、役割分担。" },
		{ "RANK", L"阶位", "RANK", L"ランク" },
		{ "PRACTICE", L"历练", "PRACTICE", L"鍛錬" },
		{ "MEANINGFUL ACTIONS", L"有效行动", "MEANINGFUL ACTIONS", L"意味ある行動" },
		{ "YOUR OTHERWORLD ADVENTURER", L"你的异世界冒险者", "YOUR OTHERWORLD ADVENTURER", L"異世界のあなた" },
		{ "ADVENTURER LEVEL", L"冒险者等级", "ADVENTURER LEVEL", L"冒険者レベル" },
		{ "XP", L"经验", "XP", L"経験" },
		{ "FIRST MILESTONE", L"首个里程碑", "FIRST MILESTONE", L"最初の節目" },
		{ "Choose one. The other path closes for this life.", L"二选一；另一条路会在今生关闭。", "Choose one. The other path closes for this life.", L"一つを選ぶ。もう一方は今生では閉ざされる。" },
		{ "Reach level 2 through a meaningful challenge.", L"通过一次有意义的挑战升到 2 级。", "Reach level 2 through a meaningful challenge.", L"意味ある挑戦でレベル2に到達する。" },
		{ "This milestone is now changing your world.", L"这个里程碑正在改变你的世界。", "This milestone is now changing your world.", L"この節目はすでに世界を変えている。" },
		{ "PACK MULE'S REVENGE", L"驮运者的反击", "PACK MULE'S REVENGE", L"荷運び役の逆襲" },
		{ "Carry capacity +6 kg. More tools and loot before a return trip.", L"负重容量 +6 千克；返程前能多带工具与战利品。", "+6 kg carry capacity. Bring more tools and loot between return trips.", L"積載量+6kg。帰還前に道具と戦利品を多く運べる。" },
		{ "CHANGES: PACK LOAD AND EXPEDITION PREPARATION", L"改变：背包负重与远征准备", "AFFECTS: PACK LOAD / EXPEDITIONS", L"変化：積載量と遠征準備" },
		{ "READ THE FINE PRINT", L"看清小字", "READ THE FINE PRINT", L"細則まで読む" },
		{ "Greenfall sells herbs for 1 less gold and buys your materials for 1 more.", L"绿落镇卖出的草药少收 1 金，收购你的材料多付 1 金。", "Herbs cost 1 less at Greenfall; your materials sell for 1 more.", L"グリーンフォールの薬草は1ゴールド安く、素材の売値は1高くなる。" },
		{ "CHANGES: REAL MARKET OFFERS AND TRADE PLANS", L"改变：真实市场报价与交易计划", "AFFECTS: MARKET OFFERS / TRADE", L"変化：実際の市場価格と取引計画" },
		{ "CHOSEN", L"已选择", "CHOSEN", L"選択済み" },
		{ "CHOOSE THIS MILESTONE", L"选择这个里程碑", "CHOOSE THIS MILESTONE", L"この節目を選ぶ" },
		{ "UP/DOWN SELECT   E / CLICK CHOOSE   I PACK   C / ESC CLOSE", L"上下选择　E／点击确认　I 背包　C／ESC 关闭", "UP/DOWN SELECT   E / CLICK CHOOSE   I PACK   C / ESC CLOSE", L"上下選択　E／クリック決定　I 荷物　C／ESC 閉じる" },
		{ "COMPLETE A MEANINGFUL CHALLENGE TO EARN A MILESTONE.", L"完成一次有意义的挑战，才能获得里程碑。", "COMPLETE A MEANINGFUL CHALLENGE TO EARN A MILESTONE.", L"意味ある挑戦を完了すると節目を獲得できる。" },
		{ "YOUR FIRST MILESTONE IS ALREADY PART OF THIS LIFE.", L"首个里程碑已经成为今生的一部分。", "YOUR FIRST MILESTONE IS ALREADY PART OF THIS LIFE.", L"最初の節目はすでに今生の一部だ。" },
		{ "Your previous life seeded an aptitude. Meaningful action makes it real.", L"前世只播下倾向；有意义的行动才会让它成真。", "Your previous life seeded an aptitude. Meaningful action makes it real.", L"前世は素質を残しただけ。意味ある行動が本物にする。" },
		{ "Kept three competing promises on one joint route.", L"用一条联合路线兑现了三份相互竞争的承诺。", "Kept three competing promises on one joint route.", L"競合する三つの約束を一つの共同経路で果たした。" },
		{ "Ended an impossible promise before it became a quiet lie.", L"在不可能的承诺变成无声谎言前结束了它。", "Ended an impossible promise before it became a quiet lie.", L"無理な約束が静かな嘘になる前に終わらせた。" },
		{ "Delivered one priority while accepting the social cost.", L"兑现一个优先事项，也承担了社会代价。", "Delivered one priority while accepting the social cost.", L"一つの優先事項を果たし、社会的な代償も引き受けた。" },
		{ "LEVEL UP: A MILESTONE CHOICE IS WAITING ON THE CHARACTER PAGE (C).", L"升级：人物页（C）有一个里程碑选择等待确认。", "LEVEL UP: A MILESTONE CHOICE IS WAITING ON THE CHARACTER PAGE (C).", L"レベルアップ：キャラクター画面（C）で節目を選べる。" },
		{ "Choose an origin before shaping your growth.", L"先选择出身，才能塑造今生的成长。", "Choose an origin before shaping your growth.", L"成長を形作る前に出身を選ぶ。" },
		{ "No unspent milestone choice is waiting.", L"当前没有尚未分配的里程碑选择。", "No unspent milestone choice is waiting.", L"未使用の節目選択はない。" },
		{ "Your first milestone is already part of this life.", L"首个里程碑已经成为今生的一部分。", "Your first milestone is already part of this life.", L"最初の節目はすでに今生の一部だ。" },
		{ "That milestone does not exist.", L"这个里程碑并不存在。", "That milestone does not exist.", L"その節目は存在しない。" },
		{ "Milestone chosen: your pack capacity increased by 6 kg. Past burdens are finally transferable skills.", L"里程碑已选择：背包容量增加 6 千克。前世的负担终于成了可迁移技能。", "Milestone chosen: your pack capacity increased by 6 kg. Past burdens are finally transferable skills.", L"節目を選択：積載量が6kg増えた。前世の重荷がついに転用可能な技能になった。" },
		{ "Milestone chosen: Greenfall buys your goods for 1 more gold and sells herbs for 1 less. You read the small print first.", L"里程碑已选择：绿落镇收购多付 1 金，草药少收 1 金。你先看了小字。", "Milestone chosen: Greenfall buys your goods for 1 more gold and sells herbs for 1 less. You read the small print first.", L"節目を選択：グリーンフォールの買取は1高く、薬草は1安い。先に細則を読んだ成果だ。" },

		{ "GREENFALL MARKET COUNTER", L"绿落镇市场柜台", "GREENFALL MARKET COUNTER", L"グリーンフォール市場窓口" },
		{ "Town market · {town}", L"城镇市场 · {town}", "Town market · {town}", L"町の市場・{town}" },
		{ "Merchant gold {gold}", L"商人金币 {gold}", "Merchant gold {gold}", L"商人所持金 {gold}" },
		{ "Main source: {town}", L"主要来源：{town}", "Main source: {town}", L"主な供給元：{town}" },
		{ "Field loot", L"野外战利品", "Field loot", L"野外の戦利品" },
		{ "{production} · Arrived {count}", L"{production} · 已到货 {count}", "{production} · Arrived {count}", L"{production}・到着 {count}" },
		{ "Herbs and river fish", L"草药与河鱼", "Herbs and river fish", L"薬草と川魚" },
		{ "Materials and alchemy gel", L"材料与炼金胶质", "Materials and alchemy gel", L"素材と錬金用の粘液" },
		{ "Ironford Market Trader", L"铁炉城市场商人", "IRONFORD MARKET TRADER", L"アイアンフォード市場商人" },
		{ "Oren Quarry", L"奥伦·采石", "Oren Quarry", L"オーレン・クォリー" },
		{ "Iris Vial", L"艾瑞丝·药瓶", "Iris Vial", L"アイリス・ヴィアル" },
		{ "Dara Sieve", L"达拉·筛网", "Dara Sieve", L"ダラ・シーヴ" },
		{ "Catching trout", L"捕捞鳟鱼", "Catching trout", L"マスを漁獲中" },
		{ "Gathering materials", L"采集材料", "Gathering materials", L"素材を採集中" },
		{ "Gathering gel", L"采集胶质", "Gathering gel", L"粘液を採集中" },
		{ "Proof for the town watch", L"城镇守卫认可的凭证", "Proof for the town watch", L"町の衛兵が認める証票" },
		{ "Proof of spoils recognized by the town watch", L"城镇守卫认可的缴获凭证", "Proof of spoils recognized by the town watch", L"町の衛兵が認める戦利品の証票" },
		{ "Useful for local crafting", L"适合当地工匠加工", "Useful for local crafting", L"地元の製作に使える素材" },
		{ "Needed by local crafters", L"当地工匠需要这种材料", "Needed by local crafters", L"地元の職人が必要としている" },
		{ "Fresh fish for the market kitchen", L"适合市场厨房的鲜鱼", "Fresh fish for the market kitchen", L"市場の厨房向けの鮮魚" },
		{ "Your pack cannot carry that extra weight.", L"你的背包无法承受这份重量。", "Your pack cannot carry that extra weight.", L"荷物にこれ以上の重さを加えられません。" },
		{ "Trade cargo", L"贸易货舱", "Trade cargo", L"交易貨物" },
		{ "SELECTED GOODS", L"当前商品", "SELECTED GOODS", L"選択中の商品" },
		{ "PREVIOUS PAGE", L"上一页", "PREVIOUS PAGE", L"前のページ" },
		{ "NEXT PAGE", L"下一页", "NEXT PAGE", L"次のページ" },
		{ "Page {page}/{pages}", L"第 {page}/{pages} 页", "Page {page}/{pages}", L"{page}/{pages} ページ" },
		{ "Your gold {gold}", L"你的金币 {gold}", "Your gold {gold}", L"所持金 {gold}" },
		{ "Merchant gold {gold} · Standing {standing}", L"商人金币 {gold} · 当地评价 {standing}", "Merchant gold {gold} · Standing {standing}", L"商人所持金 {gold}・地域評価 {standing}" },
		{ "{direction} 1 · {price} gold", L"{direction} 1 件 · {price} 金", "{direction} 1 · {price} gold", L"{direction} 1 個・{price} ゴールド" },
		{ "Owned {owned} · Counter {stock}", L"持有 {owned} · 柜台库存 {stock}", "Owned {owned} · Counter {stock}", L"所持 {owned}・店頭在庫 {stock}" },
		{ "Stock: {item} {stock} · Gold {gold}", L"库存：{item} {stock} · 金币 {gold}", "Stock: {item} {stock} · Gold {gold}", L"在庫：{item} {stock}・所持金 {gold}" },
		{ "Nora Reed", L"诺拉·芦叶", "Nora Reed", L"ノラ・リード" },
		{ "Mara Vial", L"玛拉·药瓶", "Mara Vial", L"マーラ・ヴィアル" },
		{ "Bess Hearth", L"贝丝·灶火", "Bess Hearth", L"ベス・ハース" },
		{ "Harvesting herbs", L"采集草药", "Harvesting herbs", L"薬草を採集中" },
		{ "Selling herbs", L"出售草药", "Selling herbs", L"薬草を販売中" },
		{ "Brewing tonic", L"调制药剂", "Brewing tonic", L"薬を調合中" },
		{ "Missing ingredients", L"原料不足", "Missing ingredients", L"材料不足" },
		{ "Awaiting demand", L"等待需求", "Awaiting demand", L"注文待ち" },
		{ "Awaiting cargo", L"等货中", "Awaiting cargo", L"荷待ち" },
		{ "Buying supper", L"购买晚餐", "Buying supper", L"夕食を購入中" },
		{ "Buying medicine", L"购买药剂", "Buying medicine", L"薬を購入中" },
		{ "Low funds", L"资金不足", "Low funds", L"資金不足" },
		{ "Serving market", L"照看柜台", "Serving market", L"店番中" },
		{ "Herbs reached the counter", L"草药已到柜台", "Herbs reached the counter", L"薬草が店頭に届いた" },
		{ "A tonic was brewed", L"新药剂已调制", "A tonic was brewed", L"薬が調合された" },
		{ "A resident bought supper", L"居民购买了晚餐", "A resident bought supper", L"住民が夕食を購入した" },
		{ "A resident bought medicine", L"居民购买了药剂", "A resident bought medicine", L"住民が薬を購入した" },
		{ "Trade completed", L"交易完成", "Trade completed", L"取引完了" },
		{ "TRADE REQUESTED.", L"正在交易。", "TRADE REQUESTED.", L"取引を受付中。" },
		{ "Needed by the apothecary", L"药师需要这种原料", "Needed by the apothecary", L"薬師が必要としている" },
		{ "Needed by the market kitchen", L"市场厨房需要这种原料", "Needed by the market kitchen", L"市場の厨房が必要としている" },
		{ "Counter stock is low", L"柜台库存偏低", "Counter stock is low", L"店頭在庫が少ない" },
		{ "Counter stock is plentiful", L"柜台库存充足", "Counter stock is plentiful", L"店頭在庫は豊富" },
		{ "A useful ingredient for your own alchemy", L"适合自行炼金的原料", "A useful ingredient for your own alchemy", L"自分の錬金に使える素材" },
		{ "Restores health and stamina", L"恢复生命与耐力", "Restores health and stamina", L"体力とスタミナを回復" },
		{ "Made by the local apothecary", L"由当地药师调制", "Made by the local apothecary", L"地元の薬師が調合" },
		{ "No stock on the counter.", L"柜台上已经没有库存。", "No stock on the counter.", L"店頭に在庫がありません。" },
		{ "The merchant cannot afford this purchase.", L"商人的金币不足以收购。", "The merchant cannot afford this purchase.", L"商人に買い取る資金がありません。" },
		{ "The counter has enough of this item.", L"柜台上这种商品已经充足。", "The counter has enough of this item.", L"店頭にはこの品が十分あります。" },
		{ "Your workshop supplies are full. Finished goods remain in storage.", L"工坊补给已满；成品仍留在仓库中。", "Your workshop supplies are full. Finished goods remain in storage.", L"工房の補給は満杯です。完成品は倉庫に残っています。" },
		{ "Trading discount", L"交易优惠已生效", "Trading discount", L"取引割引あり" },
		{ "No trading discount", L"无交易优惠", "No trading discount", L"取引割引なし" },
		{ "YOUR TRADE GOODS", L"你的交易物资", "YOUR TRADE GOODS", L"あなたの取引品" },
		{ "CURRENT OFFERS", L"当前报价", "CURRENT OFFERS", L"現在の取引条件" },
		{ "Prices are rechecked against stock when you confirm.", L"确认交易时会根据库存重新核对价格。", "Prices are rechecked against stock when you confirm.", L"確定時に在庫と価格を再確認する。" },
		{ "BUY", L"购买", "BUY", L"購入" },
		{ "SELL", L"出售", "SELL", L"売却" },
		{ "LOCAL PRESSURE", L"当地压力", "LOCAL PRESSURE", L"地域圧力" },
		{ "GATHERING PRESSURE", L"采集压力", "GATHERING PRESSURE", L"採集圧力" },
		{ "W/S SELECT   E / CLICK BUY OR SELL ONE   ESC CLOSE", L"W/S 选择　E／点击买卖一件　ESC 关闭", "W/S SELECT   E / CLICK BUY OR SELL ONE   ESC CLOSE", L"W/S 選択　E／クリックで一個売買　ESC 閉じる" },
		{ "Greenfall Market Trader", L"绿落镇市场商人", "GREENFALL MARKET TRADER", L"グリーンフォール市場商人" },
		{ "Greenfall Market: 1 gold off purchases.", L"绿落镇市场购物每件减 1 金。", "Greenfall Market: 1 gold off purchases.", L"グリーンフォール市場で購入品1点につき1ゴールド引き。" },
		{ "Sell one springy alchemy reagent.", L"出售一份富有弹性的炼金试剂。", "Sell one springy alchemy reagent.", L"弾力のある錬金試薬を一つ売る。" },
		{ "Your pack -> Greenfall alchemists", L"你的背包 → 绿落镇炼金术师", "YOUR PACK -> GREENFALL ALCHEMISTS", L"あなたの荷物 → グリーンフォール錬金術師" },
		{ "Sell one marked proof token.", L"出售一枚带标记的讨伐凭证。", "Sell one marked proof token.", L"刻印付き討伐証票を一つ売る。" },
		{ "Your pack -> Greenfall watch", L"你的背包 → 绿落镇守备队", "YOUR PACK -> GREENFALL WATCH", L"あなたの荷物 → グリーンフォール守備隊" },
		{ "Sell one mixed monster material bundle.", L"出售一捆混合魔物材料。", "Sell one mixed monster material bundle.", L"混合魔物素材を一束売る。" },
		{ "Your pack -> local crafters", L"你的背包 → 当地工匠", "YOUR PACK -> LOCAL CRAFTERS", L"あなたの荷物 → 地元職人" },
		{ "Buy one local herb for medicine, alchemy, or delivery work.", L"购买一株当地草药，可用于医疗、炼金或交付委托。", "Buy one local herb for medicine, alchemy, or delivery work.", L"医療、錬金、納品仕事に使える地元薬草を一つ買う。" },
		{ "Greenfall stock -> your pack", L"绿落镇库存 → 你的背包", "GREENFALL STOCK -> YOUR PACK", L"グリーンフォール在庫 → あなたの荷物" },
		{ "You do not carry this material.", L"你没有携带这种材料。", "You do not carry this material.", L"この素材は所持していない。" },
		{ "Greenfall's herb shelf is empty. Local supply must recover.", L"绿落镇的草药货架空了，需要等待当地供给恢复。", "Greenfall's herb shelf is empty. Local supply must recover.", L"グリーンフォールの薬草棚は空だ。地域供給の回復を待つ必要がある。" },
		{ "Not enough gold for one herb.", L"金币不足，买不起一株草药。", "Not enough gold for one herb.", L"薬草一つを買う金が足りない。" },
		{ "Bought one Wild Herb. The town shelf and your pack both changed.", L"购买了一株野生草药；城镇货架与背包库存都已变化。", "Bought one Wild Herb. The town shelf and your pack both changed.", L"野生薬草を一つ購入した。町の棚と荷物の在庫がどちらも変化した。" },
		{ "Sold one Slime Gel. The offer remains while stock lasts.", L"出售了一份史莱姆凝胶；仍有库存时可以继续出售。", "Sold one Slime Gel. The offer remains while stock lasts.", L"スライムジェルを一つ売った。在庫がある限り取引を続けられる。" },
		{ "Sold one Bandit Token. The offer remains while stock lasts.", L"出售了一枚强盗信物；仍有库存时可以继续出售。", "Sold one Bandit Token. The offer remains while stock lasts.", L"盗賊の証票を一つ売った。在庫がある限り取引を続けられる。" },
		{ "Sold one Monster Material. The offer remains while stock lasts.", L"出售了一份魔物材料；仍有库存时可以继续出售。", "Sold one Monster Material. The offer remains while stock lasts.", L"魔物素材を一つ売った。在庫がある限り取引を続けられる。" },
		{ "That offer is no longer on this merchant's counter.", L"这项报价已经不在商人的柜台上。", "That offer is no longer on this merchant's counter.", L"その取引はもう商人の店頭にない。" },
		{ "You no longer carry that material.", L"你已经不再持有该材料。", "You no longer carry that material.", L"その素材はもう所持していない。" },
		{ "Equipment changed. The selected item is now visible on your adventurer.", L"装备已更换；所选物品现在会显示在冒险者身上。", "Equipment changed. The selected item is now visible on your adventurer.", L"装備を変更した。選んだ品が冒険者の外見にも反映された。" },
		{ "Choose an origin before equipping otherworld luggage.", L"先选择出身，才能装备前世行李。", "Choose an origin before equipping otherworld luggage.", L"前世の荷物を装備する前に出身を選ぶ。" },
		{ "That item is no longer in your pack.", L"那件物品已经不在背包里。", "That item is no longer in your pack.", L"その品はもう荷物にない。" },
		{ "That item is already readied.", L"那件物品已经装备好了。", "That item is already readied.", L"その品はすでに装備中だ。" },
		{ "THIS ITEM IS ALREADY EQUIPPED.", L"这件物品已经装备。", "THIS ITEM IS ALREADY EQUIPPED.", L"この品はすでに装備中。" },
		{ "EQUIPMENT CHANGE REQUESTED.", L"正在更换装备。", "EQUIPMENT CHANGE REQUESTED.", L"装備変更を実行中。" },

		{ "CONTRACT", L"契约", "CONTRACT", L"契約" },
		{ "NOTICE", L"告示", "NOTICE", L"掲示" },
		{ "CONFIRM THIS BOARD ACTION", L"确认此看板行动", "CONFIRM THIS BOARD ACTION", L"この掲示行動を確定" },
		{ "READ THIS NOTICE", L"阅读此告示", "READ THIS NOTICE", L"この掲示を読む" },
		{ "Review the issuer, route, risk, reward, and current world conditions before committing.", L"承诺前检查发布者、路线、风险、奖励与当前世界状况。", "Review the issuer, route, risk, reward, and current world conditions before committing.", L"受諾前に依頼主、経路、危険、報酬、現在の世界状況を確認する。" },
		{ "W/S SELECT   E / CLICK CONFIRM   ESC CLOSE", L"W/S 选择　E／点击确认　ESC 关闭", "W/S SELECT   E / CLICK CONFIRM   ESC CLOSE", L"W/S 選択　E／クリックで確定　ESC 閉じる" },
		{ "REQUIREMENTS NOT MET", L"条件未满足", "REQUIREMENTS NOT MET", L"条件未達成" },
		{ "NEXT STEP", L"下一步", "NEXT STEP", L"次の行動" },
		{ "CONSEQUENCE", L"后果", "CONSEQUENCE", L"結果" },
		{ "quest_complete", L"该委托已经完成", "QUEST COMPLETE", L"依頼完了" },
		{ "return_to_greenfall_merchant", L"返回绿落镇商人处交付", "RETURN TO THE GREENFALL MERCHANT", L"グリーンフォールの商人へ戻る" },
		{ "travel_to_wild_forest_and_gather_herb", L"前往野林采集草药", "TRAVEL TO WILD FOREST AND GATHER HERB", L"野の森へ行き薬草を採取" },
		{ "accept_herb_supply_request", L"接取草药补给委托", "ACCEPT THE HERB SUPPLY REQUEST", L"薬草補給依頼を受注" },
		{ "old_ruins_route_complete", L"旧遗迹路线已经完成", "OLD RUINS ROUTE COMPLETE", L"旧遺跡ルート完了" },
		{ "return_to_greenfall_notice_board", L"返回绿落镇公告板汇报", "RETURN TO THE GREENFALL NOTICE BOARD", L"グリーンフォール掲示板へ戻り報告" },
		{ "open_old_ruins_chest", L"打开旧遗迹的封印宝箱", "OPEN THE OLD RUINS CHEST", L"旧遺跡の封印宝箱を開ける" },
		{ "defeat_old_ruins_bandit_scout", L"击败看守宝箱的强盗斥候", "DEFEAT THE OLD RUINS BANDIT SCOUT", L"宝箱を守る盗賊斥候を倒す" },
		{ "travel_to_old_ruins", L"前往旧遗迹调查", "TRAVEL TO OLD RUINS", L"旧遺跡へ向かう" },
		{ "accept_old_ruins_relic_report", L"接取旧遗迹遗物调查", "ACCEPT THE OLD RUINS RELIC REPORT", L"旧遺跡の遺物調査を受注" },
		{ "wild_bandit_hunt_complete", L"野林强盗讨伐已经完成", "WILD BANDIT HUNT COMPLETE", L"野の森の盗賊討伐完了" },
		{ "travel_to_wild_forest_and_defeat_bandit", L"前往野林击败强盗", "TRAVEL TO WILD FOREST AND DEFEAT THE BANDIT", L"野の森へ行き盗賊を倒す" },
		{ "accept_wild_bandit_hunt", L"接取野林强盗讨伐", "ACCEPT THE WILD BANDIT HUNT", L"野の森の盗賊討伐を受注" },
		{ "accept_regional_guild_contract", L"接取地区公会契约", "ACCEPT THE REGIONAL GUILD CONTRACT", L"地域ギルド契約を受注" },
		{ "defeat_matching_hostile_party", L"找到并击败契约指定的敌对队伍", "DEFEAT THE MATCHING HOSTILE PARTY", L"契約対象の敵対部隊を倒す" },
		{ "report_frontier_expedition", L"返回铁炉城汇报边境远征", "REPORT THE FRONTIER EXPEDITION", L"アイアンフォードで辺境遠征を報告" },
		{ "advance_frontier_expedition", L"继续推进边境远征", "ADVANCE THE FRONTIER EXPEDITION", L"辺境遠征を進める" },
		{ "claim_crimson_moon_victory", L"领取绯月灾厄胜利奖励", "CLAIM THE CRIMSON MOON VICTORY", L"紅月災厄の勝利報酬を受領" },
		{ "intercept_crimson_moon_hosts", L"拦截绯月灾厄军势", "INTERCEPT THE CRIMSON MOON HOSTS", L"紅月災厄の軍勢を迎撃" },
		{ "accept_crimson_moon_emergency_quest", L"接取绯月紧急委托", "ACCEPT THE CRIMSON MOON EMERGENCY QUEST", L"紅月緊急依頼を受注" },
		{ "report_profession_commission", L"返回公会汇报职业委托", "REPORT THE PROFESSION COMMISSION", L"ギルドで職業依頼を報告" },
		{ "deliver_profession_resource", L"交付职业委托所需资源", "DELIVER THE PROFESSION RESOURCE", L"職業依頼の資源を納品" },
		{ "defend_frontier_stronghold", L"防守遭到反攻的边境据点", "DEFEND THE FRONTIER STRONGHOLD", L"反攻を受けた辺境拠点を防衛" },
		{ "assault_frontier_stronghold", L"进攻边境据点", "ASSAULT THE FRONTIER STRONGHOLD", L"辺境拠点を攻略" },
		{ "choose_road_intervention", L"选择你要采取的道路干预方式", "CHOOSE ROAD INTERVENTION", L"街道への介入方法を選ぶ" },
		{ "act_in_the_overworld", L"前往世界地图追踪并介入事件", "ACT IN THE OVERWORLD", L"ワールドマップで事件を追跡し介入" },
		{ "LOCKED", L"未解锁", "LOCKED", L"未解放" },
		{ "INFO", L"信息", "INFO", L"情報" },
		{ "GATHER", L"采集", "GATHER", L"採取" },
		{ "HUNT", L"讨伐", "HUNT", L"討伐" },
		{ "GOLD", L"金币", "GOLD", L"ゴールド" },

		{ "LOCAL WORK IS POSTED HERE.", L"\u8FD9\u91CC\u5F20\u8D34\u7740\u5F53\u5730\u59D4\u6258\u3002", "LOCAL WORK IS POSTED HERE.", L"\u3053\u3053\u306B\u5730\u57DF\u306E\u4F9D\u983C\u304C\u63B2\u793A\u3055\u308C\u3066\u3044\u308B\u3002" },
		{ "LOCAL REQUESTS", L"\u5F53\u5730\u59D4\u6258", "LOCAL REQUESTS", L"\u5730\u57DF\u306E\u4F9D\u983C" },
		{ "HERB", L"\u8349\u836F", "HERB", L"\u85AC\u8349" },
		{ "Greenfall Herb Supply Request", L"\u7EFF\u843D\u9547\u8349\u836F\u8865\u7ED9\u59D4\u6258", "GREENFALL HERB SUPPLY REQUEST", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u85AC\u8349\u88DC\u7D66\u4F9D\u983C" },
		{ "The Hero's First Invoice", L"勇者的第一张报销单", "THE HERO'S FIRST INVOICE", L"勇者の最初の精算書" },
		{ "ACCEPT PROLOGUE: THE HERO'S FIRST INVOICE", L"接受序章：勇者的第一张报销单", "ACCEPT PROLOGUE: THE HERO'S FIRST INVOICE", L"序章受注：勇者の最初の精算書" },
		{ "PROLOGUE: THE HERO'S FIRST INVOICE", L"序章：勇者的第一张报销单", "PROLOGUE: THE HERO'S FIRST INVOICE", L"序章：勇者の最初の精算書" },
		{ "FILE THE HERO'S FIRST INVOICE", L"提交勇者的第一张报销单", "FILE THE HERO'S FIRST INVOICE", L"勇者の最初の精算書を提出" },
		{ "PROLOGUE COMPLETE: THE HERO'S FIRST INVOICE", L"序章完成：勇者的第一张报销单", "PROLOGUE COMPLETE: THE HERO'S FIRST INVOICE", L"序章完了：勇者の最初の精算書" },
		{ "THE GUILD WILL DISCUSS HERO BENEFITS AFTER YOUR FIRST EXPENSE CLAIM.", L"公会表示：先交第一张报销单，再谈勇者待遇。", "THE GUILD WILL DISCUSS HERO BENEFITS AFTER YOUR FIRST EXPENSE CLAIM.", L"ギルド曰く、最初の精算書を出してから勇者待遇を相談する。" },
		{ "GREENFALL NOW RECOGNIZES YOU AS A LICENSED ADVENTURER, ALMOST.", L"绿落镇承认你是持证冒险者——差不多算。", "GREENFALL NOW RECOGNIZES YOU AS A LICENSED ADVENTURER, ALMOST.", L"グリーンフォールは君を公認冒険者と認めた――ほぼ。" },
		{ "Greenfall is ready to offer wider sandbox opportunities.", L"绿落镇已经准备开放更广泛的沙盒机会。", "GREENFALL IS READY TO OFFER WIDER SANDBOX OPPORTUNITIES.", L"グリーンフォールで、より広いサンドボックス活動が開放された。" },
		{ "Your trial contract is stamped. Review your new growth choice, then choose the next road.", L"试用委托已经盖章。查看新的成长选择，再决定下一条路。", "YOUR TRIAL CONTRACT IS STAMPED. REVIEW YOUR NEW GROWTH CHOICE, THEN CHOOSE THE NEXT ROAD.", L"試用契約に判が押された。新しい成長を確認し、次の道を選ぼう。" },
		{ "Read the Greenfall Notice Board and accept your trial contract.", L"阅读绿落镇公告板，接受你的试用委托。", "READ THE GREENFALL NOTICE BOARD AND ACCEPT YOUR TRIAL CONTRACT.", L"グリーンフォール掲示板を読み、試用依頼を受けよう。" },
		{ "Return to the Greenfall Notice Board and file the relic report.", L"返回绿落镇公告板，提交遗物报告。", "RETURN TO THE GREENFALL NOTICE BOARD AND FILE THE RELIC REPORT.", L"グリーンフォール掲示板へ戻り、遺物報告を提出しよう。" },
		{ "Gather 1 wild herb in Wild Forest. Expect the smell to attract trouble.", L"去野林采集 1 株野生药草。它的气味可能会招来麻烦。", "GATHER 1 WILD HERB IN WILD FOREST. EXPECT THE SMELL TO ATTRACT TROUBLE.", L"野の森で野生薬草を1株採取する。匂いが厄介事を呼ぶかもしれない。" },
		{ "Turn in Herb Supply at the Greenfall Merchant.", L"把草药补给交给绿落镇商人。", "TURN IN HERB SUPPLY AT THE GREENFALL MERCHANT.", L"薬草補給品をグリーンフォールの商人に納品する。" },
		{ "Recruit Nia on Greenfall's quiet east lane. Choose coin, tonic, or her first share.", L"去绿落镇安静的东巷招募妮娅。可选择金币、药剂或首份战利品分成。", "RECRUIT NIA ON GREENFALL'S QUIET EAST LANE. CHOOSE COIN, TONIC, OR HER FIRST SHARE.", L"グリーンフォール東の静かな路地でニアを仲間にする。硬貨、薬、最初の取り分から選ぼう。" },
		{ "Travel to Old Ruins with Nia and locate the sealed hall.", L"与妮娅一同前往旧遗迹，找到封印大厅。", "TRAVEL TO OLD RUINS WITH NIA AND LOCATE THE SEALED HALL.", L"ニアと旧遺跡へ向かい、封印された広間を探す。" },
		{ "Defeat the Old Ruins scout. Lock on, defend, and let Nia create an opening.", L"击败旧遗迹斥候。锁定、防御，并让妮娅制造破绽。", "DEFEAT THE OLD RUINS SCOUT. LOCK ON, DEFEND, AND LET NIA CREATE AN OPENING.", L"旧遺跡の斥候を倒す。注視と防御を使い、ニアに隙を作ってもらおう。" },
		{ "Open the unsealed chest and take the relic shard as physical evidence.", L"打开解除封印的宝箱，取走遗物碎片作为实物证据。", "OPEN THE UNSEALED CHEST AND TAKE THE RELIC SHARD AS PHYSICAL EVIDENCE.", L"封印の解けた宝箱を開け、物証として遺物の欠片を持ち帰る。" },
		{ "Your trial contract is stamped. Greenfall's shelves are stocked and its ruin road is safer.", L"试用委托已经盖章。绿落镇的货架补满了，遗迹道路也更安全。", "YOUR TRIAL CONTRACT IS STAMPED. GREENFALL'S SHELVES ARE STOCKED AND ITS RUIN ROAD IS SAFER.", L"試用契約に判が押された。町の棚は満ち、遺跡への道も安全になった。" },
		{ "Herbs delivered, Nia witnessed the work, and the sealed relic is in your pack. File the report.", L"药草已交付，妮娅见证了行动，封印遗物也在背包里。提交报告吧。", "HERBS DELIVERED, NIA WITNESSED THE WORK, AND THE SEALED RELIC IS IN YOUR PACK. FILE THE REPORT.", L"薬草を納品し、ニアが立ち会い、封印遺物も旅袋にある。報告を提出しよう。" },
		{ "The guild only believes field work that returns with supplies, a witness, and physical evidence.", L"公会只承认带回补给、见证人和实物证据的外勤。", "THE GUILD ONLY BELIEVES FIELD WORK THAT RETURNS WITH SUPPLIES, A WITNESS, AND PHYSICAL EVIDENCE.", L"ギルドが認めるのは、補給品、証人、物証を持ち帰った実地任務だけだ。" },
		{ "Greenfall needs medicine and proof from Old Ruins. Apparently prophecy does not waive paperwork.", L"绿落镇需要药品和旧遗迹的证据。看来预言也不能免填表。", "GREENFALL NEEDS MEDICINE AND PROOF FROM OLD RUINS. APPARENTLY PROPHECY DOES NOT WAIVE PAPERWORK.", L"町には薬と旧遺跡の証拠が必要だ。予言でも書類仕事は免除されないらしい。" },
		{ "Prologue reward ready: +32 gold | +4 reputation | +28 experience", L"序章奖励可领取：+32 金币｜+4 声望｜+28 经验", "PROLOGUE REWARD READY: +32 GOLD | +4 REPUTATION | +28 EXPERIENCE", L"序章報酬受取可能：+32ゴールド｜評判+4｜経験+28" },
		{ "Prologue reward: +32 gold | +4 reputation | +28 experience", L"序章奖励：+32 金币｜+4 声望｜+28 经验", "PROLOGUE REWARD: +32 GOLD | +4 REPUTATION | +28 EXPERIENCE", L"序章報酬：+32ゴールド｜評判+4｜経験+28" },
		{ "TRIAL CONTRACT ACCEPTED. PROPHECY BENEFITS REMAIN PENDING.", L"试用委托已接受。勇者待遇仍待审批。", "TRIAL CONTRACT ACCEPTED. PROPHECY BENEFITS REMAIN PENDING.", L"試用依頼を受注。勇者待遇は審査中。" },
		{ "FIRST INVOICE FILED. ADVENTURER STATUS: PROVISIONALLY REAL.", L"第一张报销单已提交。冒险者身份：暂定为真。", "FIRST INVOICE FILED. ADVENTURER STATUS: PROVISIONALLY REAL.", L"最初の精算書を提出。冒険者資格：暫定的に本物。" },
		{ "accept_hero_first_invoice", L"接受勇者的第一张报销单", "ACCEPT THE HERO'S FIRST INVOICE", L"勇者の最初の精算書を受注" },
		{ "file_hero_first_invoice", L"提交勇者的第一张报销单", "FILE THE HERO'S FIRST INVOICE", L"勇者の最初の精算書を提出" },
		{ "recruit_nia_in_greenfall", L"在绿落镇招募妮娅", "RECRUIT NIA IN GREENFALL", L"グリーンフォールでニアを仲間にする" },
		{ "travel_to_old_ruins_with_nia", L"与妮娅前往旧遗迹", "TRAVEL TO OLD RUINS WITH NIA", L"ニアと旧遺跡へ向かう" },
		{ "defeat_old_ruins_scout", L"击败旧遗迹斥候", "DEFEAT THE OLD RUINS SCOUT", L"旧遺跡の斥候を倒す" },
		{ "open_old_ruins_sealed_chest", L"打开旧遗迹封印宝箱", "OPEN THE OLD RUINS SEALED CHEST", L"旧遺跡の封印宝箱を開ける" },
		{ "review_growth_and_choose_next_road", L"查看成长并选择下一条路", "REVIEW GROWTH AND CHOOSE THE NEXT ROAD", L"成長を確認し次の道を選ぶ" },
		{ "OLD RUINS", L"\u65E7\u9057\u8FF9", "OLD RUINS", L"\u65E7\u907A\u8DE1" },
		{ "GUILD", L"\u516C\u4F1A", "GUILD", L"\u30AE\u30EB\u30C9" },
		{ "REGIONAL", L"\u5730\u533A\u59D4\u6258", "REGIONAL", L"\u5730\u57DF\u4F9D\u983C" },
		{ "ACTIVE REGIONAL REQUESTS", L"\u4E2A\u8FDB\u884C\u4E2D\u7684\u5730\u533A\u59D4\u6258", "ACTIVE REGIONAL REQUESTS", L"\u4EF6\u306E\u9032\u884C\u4E2D\u306E\u5730\u57DF\u4F9D\u983C" },
		{ "HERB STOCK", L"\u8349\u836F\u5E93\u5B58", "HERB STOCK", L"\u85AC\u8349\u5728\u5EAB" },
		{ "MONSTER", L"\u9B54\u7269", "MONSTER", L"\u30E2\u30F3\u30B9\u30BF\u30FC" },
		{ "COMMON MATERIALS", L"\u901A\u7528\u6750\u6599", "COMMON MATERIALS", L"\u4E00\u822C\u7D20\u6750" },
		{ "SLIME GEL", L"\u53F2\u83B1\u59C6\u51DD\u80F6", "SLIME GEL", L"\u30B9\u30E9\u30A4\u30E0\u30B8\u30A7\u30EB" },
		{ "BANDIT TOKENS", L"\u5F3A\u76D7\u4FE1\u7269", "BANDIT TOKENS", L"\u76D7\u8CCA\u306E\u8A3C" },
		{ "MONSTER MATERIALS", L"\u9B54\u7269\u7D20\u6750", "MONSTER MATERIALS", L"\u30E2\u30F3\u30B9\u30BF\u30FC\u7D20\u6750" },
		{ "MERCHANT SELL VALUE", L"\u5546\u4EBA\u6536\u8D2D\u4EF7", "MERCHANT SELL VALUE", L"\u5546\u4EBA\u8CB7\u53D6\u984D" },
		{ "HERB ROUTE", L"\u8349\u836F\u59D4\u6258", "HERB ROUTE", L"\u85AC\u8349\u4F9D\u983C" },
		{ "BANDIT HUNT", L"\u5F3A\u76D7\u8BA8\u4F10", "BANDIT HUNT", L"\u76D7\u8CCA\u8A0E\u4F10" },
		{ "COMPANION", L"\u540C\u4F34", "COMPANION", L"\u4EF2\u9593" },
		{ "GREENFALL ADVENTURER", L"\u7EFF\u843D\u9547\u5192\u9669\u8005", "GREENFALL ADVENTURER", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u306E\u5192\u967A\u8005" },
		{ "COMBAT ASSIST READY", L"\u53EF\u4EE5\u534F\u52A9\u6218\u6597", "COMBAT ASSIST READY", L"\u6226\u95D8\u652F\u63F4\u53EF\u80FD" },
		{ "FOLLOWING", L"\u8DDF\u968F\u4E2D", "FOLLOWING", L"\u540C\u884C\u4E2D" },
		{ "NONE", L"\u6682\u65E0", "NONE", L"\u306A\u3057" },
		{ "SURVEYING", L"\u8C03\u67E5\u4E2D", "SURVEYING", L"\u8ABF\u67FB\u4E2D" },
		{ "CAMP READY", L"\u53EF\u5EFA\u7ACB\u8425\u5730", "CAMP READY", L"\u91CE\u55B6\u5730\u8A2D\u55B6\u53EF" },
		{ "DEFENDING", L"\u9632\u536B\u4E2D", "DEFENDING", L"\u9632\u885B\u4E2D" },
		{ "REPORT READY", L"\u53EF\u4EE5\u62A5\u544A", "REPORT READY", L"\u5831\u544A\u53EF\u80FD" },
		{ "CRAFTED TRAVEL GOODS", L"\u5DF2\u5236\u4F5C\u65C5\u884C\u5546\u54C1", "CRAFTED TRAVEL GOODS", L"\u88FD\u4F5C\u6E08\u307F\u306E\u65C5\u884C\u7528\u54C1" },
		{ "FREIGHT", L"\u8D27\u8FD0", "FREIGHT", L"\u8CA8\u7269\u8F38\u9001" },
		{ "FRONTIER ECOLOGY", L"\u8FB9\u5883\u751F\u6001", "FRONTIER ECOLOGY", L"\u8FBA\u5883\u751F\u614B" },
		{ "moonwell elixir", L"\u6708\u4E95\u836F\u5242", "MOONWELL ELIXIR", L"\u6708\u4E95\u306E\u30A8\u30EA\u30AF\u30B5\u30FC" },
		{ "sky-iron field kit", L"\u5929\u94C1\u91CE\u5916\u5957\u88C5", "SKY-IRON FIELD KIT", L"\u7A7A\u9244\u306E\u91CE\u5916\u30AD\u30C3\u30C8" },
		{ "wyvern trail cloak", L"\u98DE\u9F99\u8FFD\u8FF9\u62AB\u98CE", "WYVERN TRAIL CLOAK", L"\u30EF\u30A4\u30D0\u30FC\u30F3\u8FFD\u8DE1\u30AF\u30ED\u30FC\u30AF" },
		{ "mooncap ward incense", L"\u6708\u76D6\u62A4\u7B26\u9999", "MOONCAP WARD INCENSE", L"\u6708\u7B20\u306E\u8B77\u7B26\u9999" },
		{ "frostward charm", L"\u971C\u62A4\u62A4\u7B26", "FROSTWARD CHARM", L"\u971C\u5B88\u308A\u306E\u8B77\u7B26" },
		{ "mirage lantern", L"\u6D77\u5E02\u8703\u697C\u63D0\u706F", "MIRAGE LANTERN", L"\u8703\u6C17\u697C\u306E\u30E9\u30F3\u30BF\u30F3" },
		{ "Moonwell Wilds", L"\u6708\u4E95\u8352\u91CE", "MOONWELL WILDS", L"\u6708\u4E95\u8352\u91CE" },
		{ "Windbreak March", L"\u98CE\u969C\u8FB9\u533A", "WINDBREAK MARCH", L"\u98A8\u907F\u3051\u8FBA\u5883" },
		{ "QUIET SEASON", L"\u5E73\u9759\u5B63", "QUIET SEASON", L"\u9759\u7A4F\u671F" },
		{ "ABUNDANCE", L"\u4E30\u9976\u671F", "ABUNDANCE", L"\u8C4A\u7A63\u671F" },
		{ "PREDATOR SURGE", L"\u6355\u98DF\u8005\u6D8C\u52A8", "PREDATOR SURGE", L"\u6355\u98DF\u8005\u6FC0\u5897" },
		{ "PRESSURE", L"\u538B\u529B", "PRESSURE", L"\u5727\u529B" },
		{ "Last reward: none yet", L"\u4E0A\u6B21\u5956\u52B1\uFF1A\u5C1A\u65E0", "LAST REWARD: NONE YET", L"\u524D\u56DE\u306E\u5831\u916C\uFF1A\u307E\u3060\u306A\u3057" },
		{ "Last reward: banked", L"\u4E0A\u6B21\u5956\u52B1\uFF1A\u5DF2\u5165\u8D26", "LAST REWARD: BANKED", L"\u524D\u56DE\u306E\u5831\u916C\uFF1A\u53D7\u53D6\u6E08\u307F" },
		{ "Living World", L"\u9C9C\u6D3B\u4E16\u754C", "LIVING WORLD", L"\u751F\u304D\u305F\u4E16\u754C" },
		{ "THE WORLD CHANGED AND LOCAL PEOPLE ARE REACTING.", L"\u4E16\u754C\u72B6\u6001\u5DF2\u6539\u53D8\uFF0C\u5F53\u5730\u5C45\u6C11\u6B63\u5728\u505A\u51FA\u53CD\u5E94\u3002", "THE WORLD CHANGED AND LOCAL PEOPLE ARE REACTING.", L"\u4E16\u754C\u306E\u72B6\u614B\u304C\u5909\u5316\u3057\u3001\u73FE\u5730\u306E\u4EBA\u3005\u304C\u53CD\u5FDC\u3057\u3066\u3044\u308B\u3002" },
		{ "WORLD FACTS UPDATED", L"\u4E16\u754C\u4E8B\u5B9E\u5DF2\u66F4\u65B0", "WORLD FACTS UPDATED", L"\u4E16\u754C\u306E\u4E8B\u5B9F\u3092\u66F4\u65B0" },
		{ "NEW NPC REACTIONS UNLOCKED", L"\u89D2\u8272\u51FA\u73B0\u4E86\u65B0\u53CD\u5E94", "NEW NPC REACTIONS UNLOCKED", L"\u4EBA\u3005\u306E\u65B0\u305F\u306A\u53CD\u5FDC\u304C\u767A\u751F" },
		{ "Guard: The road feels quieter lately.", L"\u62A4\u536B\uFF1A\u6700\u8FD1\u8FD9\u6761\u8DEF\u5B89\u9759\u591A\u4E86\u3002", "GUARD: THE ROAD FEELS QUIETER LATELY.", L"\u8B77\u885B\uFF1A\u6700\u8FD1\u3001\u3053\u306E\u8857\u9053\u306F\u305A\u3044\u3076\u3093\u9759\u304B\u3060\u3002" },
		{ "Talk to Guard", L"与守卫交谈", "TALK TO GUARD", L"衛兵と話す" },
		{ "Guard: Roads are quiet for now. Keep your blade close anyway.", L"守卫：目前道路还算安静，不过还是把武器放在手边。", "GUARD: ROADS ARE QUIET FOR NOW. KEEP YOUR BLADE CLOSE ANYWAY.", L"衛兵：今のところ街道は静かだ。それでも武器は手元に置け。" },
		{ "Merchant: That looks like a glow mushroom from the forest.", L"\u5546\u4EBA\uFF1A\u90A3\u770B\u8D77\u6765\u50CF\u662F\u68EE\u6797\u91CC\u7684\u53D1\u5149\u8611\u83C7\u3002", "MERCHANT: THAT LOOKS LIKE A GLOW MUSHROOM FROM THE FOREST.", L"\u5546\u4EBA\uFF1A\u305D\u308C\u306F\u68EE\u306E\u5149\u308B\u30AD\u30CE\u30B3\u307F\u305F\u3044\u3060\u306A\u3002" },
		{ "Villager: You went near the ruins? That place is not safe.", L"\u6751\u6C11\uFF1A\u4F60\u53BB\u9057\u8FF9\u9644\u8FD1\u4E86\uFF1F\u90A3\u5730\u65B9\u53EF\u4E0D\u5B89\u5168\u3002", "VILLAGER: YOU WENT NEAR THE RUINS? THAT PLACE IS NOT SAFE.", L"\u6751\u4EBA\uFF1A\u907A\u8DE1\u306E\u8FD1\u304F\u3078\u884C\u3063\u305F\u306E\u304B\uFF1F\u3042\u305D\u3053\u306F\u5371\u967A\u3060\u3002" },
		{ "Villager: You look like you barely made it back.", L"\u6751\u6C11\uFF1A\u770B\u4F60\u8FD9\u6837\u5B50\uFF0C\u5DEE\u70B9\u5C31\u56DE\u4E0D\u6765\u4E86\u3002", "VILLAGER: YOU LOOK LIKE YOU BARELY MADE IT BACK.", L"\u6751\u4EBA\uFF1A\u304E\u308A\u304E\u308A\u3067\u5E30\u3063\u3066\u304D\u305F\u3088\u3046\u3060\u306A\u3002" },
		{ "ActorSawThreat", L"\u6709\u4EBA\u53D1\u73B0\u5A01\u80C1", "THREAT SIGHTED", L"\u8105\u5A01\u3092\u767A\u898B" },
		{ "ActorFled", L"\u6709\u4EBA\u9003\u79BB\u5A01\u80C1", "SOMEONE FLED A THREAT", L"\u8105\u5A01\u304B\u3089\u9003\u96E2" },
		{ "ActorReachedTown", L"\u65C5\u4EBA\u5B89\u5168\u62B5\u8FBE\u57CE\u9547", "TRAVELER REACHED TOWN", L"\u65C5\u4EBA\u304C\u8857\u306B\u5230\u7740" },
		{ "ActorKilled", L"\u6709\u4EBA\u6218\u6B7B", "ACTOR KILLED", L"\u4EBA\u7269\u304C\u6226\u6B7B" },
		{ "CampCleared", L"\u8425\u5730\u5DF2\u6E05\u9664", "CAMP CLEARED", L"\u91CE\u55B6\u5730\u3092\u6392\u9664" },
		{ "PoiDiscovered", L"\u53D1\u73B0\u65B0\u5730\u70B9", "SITE DISCOVERED", L"\u65B0\u305F\u306A\u62E0\u70B9\u3092\u767A\u898B" },
		{ "ResourceCollected", L"\u8D44\u6E90\u5DF2\u91C7\u96C6", "RESOURCE COLLECTED", L"\u8CC7\u6E90\u3092\u63A1\u53D6" },
		{ "TravelerRescued", L"\u65C5\u4EBA\u5DF2\u83B7\u6551", "TRAVELER RESCUED", L"\u65C5\u4EBA\u3092\u6551\u52A9" },
		{ "PlayerReturnedLowHp", L"\u73A9\u5BB6\u91CD\u4F24\u5F52\u6765", "PLAYER RETURNED WOUNDED", L"\u30D7\u30EC\u30A4\u30E4\u30FC\u304C\u91CD\u50B7\u3067\u5E30\u9084" },
		{ "RoadEncounterResolved", L"\u9053\u8DEF\u906D\u9047\u5DF2\u89E3\u51B3", "ROAD ENCOUNTER RESOLVED", L"\u8857\u9053\u306E\u906D\u9047\u3092\u89E3\u6C7A" },
		{ "MonsterNestDiscovered", L"\u53D1\u73B0\u9B54\u7269\u5DE2\u7A74", "MONSTER NEST DISCOVERED", L"\u30E2\u30F3\u30B9\u30BF\u30FC\u306E\u5DE3\u3092\u767A\u898B" },
		{ "CaravanDelayedByThreat", L"\u5546\u961F\u56E0\u5A01\u80C1\u5EF6\u8BEF", "CARAVAN DELAYED BY THREAT", L"\u8105\u5A01\u306B\u3088\u308A\u968A\u5546\u304C\u9045\u5EF6" },
		{ "RouteTravelResumed", L"\u5546\u8DEF\u901A\u884C\u5DF2\u6062\u590D", "ROUTE TRAVEL RESUMED", L"\u8857\u9053\u306E\u901A\u884C\u304C\u518D\u958B" },
		{ "Greenfall state: herbs delivered and local economy updated.", L"\u7EFF\u843D\u9547\u72B6\u6001\uFF1A\u8349\u836F\u5DF2\u4EA4\u4ED8\uFF0C\u5F53\u5730\u7ECF\u6D4E\u5DF2\u66F4\u65B0\u3002", "GREENFALL STATE: HERBS DELIVERED AND LOCAL ECONOMY UPDATED.", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u306E\u72B6\u6CC1\uFF1A\u85AC\u8349\u7D0D\u54C1\u6E08\u307F\u3001\u5730\u57DF\u7D4C\u6E08\u66F4\u65B0\u6E08\u307F\u3002" },
		{ "Greenfall state: Old Ruins report received.", L"\u7EFF\u843D\u9547\u72B6\u6001\uFF1A\u5DF2\u6536\u5230\u65E7\u9057\u8FF9\u62A5\u544A\u3002", "GREENFALL STATE: OLD RUINS REPORT RECEIVED.", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u306E\u72B6\u6CC1\uFF1A\u65E7\u907A\u8DE1\u306E\u5831\u544A\u3092\u53D7\u7406\u6E08\u307F\u3002" },
		{ "Greenfall state: bandit hunt reported.", L"\u7EFF\u843D\u9547\u72B6\u6001\uFF1A\u5F3A\u76D7\u8BA8\u4F10\u5DF2\u62A5\u544A\u3002", "GREENFALL STATE: BANDIT HUNT REPORTED.", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u306E\u72B6\u6CC1\uFF1A\u76D7\u8CCA\u8A0E\u4F10\u3092\u5831\u544A\u6E08\u307F\u3002" },
		{ "Greenfall state: waiting for Old Ruins report.", L"\u7EFF\u843D\u9547\u72B6\u6001\uFF1A\u7B49\u5F85\u65E7\u9057\u8FF9\u62A5\u544A\u3002", "GREENFALL STATE: WAITING FOR OLD RUINS REPORT.", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u306E\u72B6\u6CC1\uFF1A\u65E7\u907A\u8DE1\u306E\u5831\u544A\u5F85\u3061\u3002" },
		{ "Greenfall state: waiting for bandit hunt report.", L"\u7EFF\u843D\u9547\u72B6\u6001\uFF1A\u7B49\u5F85\u5F3A\u76D7\u8BA8\u4F10\u62A5\u544A\u3002", "GREENFALL STATE: WAITING FOR BANDIT HUNT REPORT.", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u306E\u72B6\u6CC1\uFF1A\u76D7\u8CCA\u8A0E\u4F10\u306E\u5831\u544A\u5F85\u3061\u3002" },
		{ "Greenfall state: local requests available.", L"\u7EFF\u843D\u9547\u72B6\u6001\uFF1A\u6709\u5F53\u5730\u59D4\u6258\u53EF\u63A5\u53D7\u3002", "GREENFALL STATE: LOCAL REQUESTS AVAILABLE.", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u306E\u72B6\u6CC1\uFF1A\u5730\u57DF\u306E\u4F9D\u983C\u3092\u53D7\u6CE8\u53EF\u80FD\u3002" },
		{ "CLOSE BOARD", L"\u5173\u95ED\u516C\u544A\u677F", "CLOSE BOARD", L"\u63B2\u793A\u677F\u3092\u9589\u3058\u308B" },
		{ "CLOSE MERCHANT", L"\u7ED3\u675F\u4EA4\u6613", "CLOSE MERCHANT", L"\u53D6\u5F15\u3092\u7D42\u3048\u308B" },
		{ "CLOSE WAYSTATION", L"\u5173\u95ED\u9A7F\u7AD9\u83DC\u5355", "CLOSE WAYSTATION", L"\u9A5B\u7AD9\u3092\u9589\u3058\u308B" },
		{ "CLOSE CARAVAN OFFICE", L"\u5173\u95ED\u5546\u961F\u529E\u4E8B\u5904", "CLOSE CARAVAN OFFICE", L"\u968A\u5546\u4E8B\u52D9\u6240\u3092\u9589\u3058\u308B" },
		{ "CLOSE REGIONAL SERVICE", L"\u5173\u95ED\u5730\u533A\u670D\u52A1", "CLOSE REGIONAL SERVICE", L"\u5730\u57DF\u30B5\u30FC\u30D3\u30B9\u3092\u9589\u3058\u308B" },
		{ "THIS ENTRY IS NOT ACTIONABLE YET.", L"\u8FD9\u4E00\u9879\u76EE\u524D\u65E0\u6CD5\u6267\u884C\u3002", "THIS ENTRY IS NOT ACTIONABLE YET.", L"\u3053\u306E\u9805\u76EE\u306F\u307E\u3060\u5B9F\u884C\u3067\u304D\u306A\u3044\u3002" },
		{ "GREENFALL STATE", L"\u7EFF\u843D\u9547\u72B6\u6001", "GREENFALL STATE", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u306E\u72B6\u6CC1" },
		{ "DELIVERY COUNTER", L"\u4EA4\u4ED8\u67DC\u53F0", "DELIVERY COUNTER", L"\u7D0D\u54C1\u7A93\u53E3" },
		{ "ACTIVE", L"\u8FDB\u884C\u4E2D", "ACTIVE", L"\u9032\u884C\u4E2D" },
		{ "DONE", L"\u5DF2\u5B8C\u6210", "DONE", L"\u5B8C\u4E86" },
		{ "TURN IN", L"\u53EF\u4EA4\u4ED8", "TURN IN", L"\u5831\u544A\u53EF\u80FD" },
		{ "ACCEPT: OLD RUINS RELIC REPORT", L"\u63A5\u53D7\uFF1A\u65E7\u9057\u8FF9\u6587\u7269\u62A5\u544A", "ACCEPT: OLD RUINS RELIC REPORT", L"\u53D7\u6CE8\uFF1A\u65E7\u907A\u8DE1\u306E\u907A\u7269\u8ABF\u67FB" },
		{ "ACCEPT: WILD FOREST BANDIT HUNT", L"\u63A5\u53D7\uFF1A\u91CE\u6797\u5F3A\u76D7\u8BA8\u4F10", "ACCEPT: WILD FOREST BANDIT HUNT", L"\u53D7\u6CE8\uFF1A\u91CE\u68EE\u306E\u76D7\u8CCA\u8A0E\u4F10" },
		{ "HUNT: DEFEAT WILD FOREST BANDIT", L"\u8BA8\u4F10\uFF1A\u51FB\u8D25\u91CE\u6797\u5F3A\u76D7", "HUNT: DEFEAT WILD FOREST BANDIT", L"\u8A0E\u4F10\uFF1A\u91CE\u68EE\u306E\u76D7\u8CCA\u3092\u5012\u3059" },
		{ "HUNT: BANDIT THREAT CLEARED", L"\u8BA8\u4F10\uFF1A\u5F3A\u76D7\u5A01\u80C1\u5DF2\u6E05\u9664", "HUNT: BANDIT THREAT CLEARED", L"\u8A0E\u4F10\uFF1A\u76D7\u8CCA\u306E\u8105\u5A01\u3092\u6392\u9664\u6E08\u307F" },
		{ "HUNT: WILD FOREST BANDIT", L"\u8BA8\u4F10\uFF1A\u91CE\u6797\u5F3A\u76D7", "HUNT: WILD FOREST BANDIT", L"\u8A0E\u4F10\uFF1A\u91CE\u68EE\u306E\u76D7\u8CCA" },
		{ "REPORT: WILD FOREST BANDIT", L"\u62A5\u544A\uFF1A\u91CE\u6797\u5F3A\u76D7", "REPORT: WILD FOREST BANDIT", L"\u5831\u544A\uFF1A\u91CE\u68EE\u306E\u76D7\u8CCA" },
		{ "OLD RUINS: ENTER FROM WORLD MAP", L"\u65E7\u9057\u8FF9\uFF1A\u4ECE\u5927\u5730\u56FE\u8FDB\u5165", "OLD RUINS: ENTER FROM WORLD MAP", L"\u65E7\u907A\u8DE1\uFF1A\u30EF\u30FC\u30EB\u30C9\u30DE\u30C3\u30D7\u304B\u3089\u5165\u308B" },
		{ "OLD RUINS: DEFEAT THE SCOUT", L"\u65E7\u9057\u8FF9\uFF1A\u51FB\u8D25\u65A5\u5019", "OLD RUINS: DEFEAT THE SCOUT", L"\u65E7\u907A\u8DE1\uFF1A\u5075\u5BDF\u3092\u5012\u3059" },
		{ "OLD RUINS: OPEN SEALED CHEST", L"\u65E7\u9057\u8FF9\uFF1A\u6253\u5F00\u5C01\u5370\u5B9D\u7BB1", "OLD RUINS: OPEN SEALED CHEST", L"\u65E7\u907A\u8DE1\uFF1A\u5C01\u5370\u5B9D\u7BB1\u3092\u958B\u3051\u308B" },
		{ "OLD RUINS: READY TO REPORT", L"\u65E7\u9057\u8FF9\uFF1A\u53EF\u4EE5\u62A5\u544A", "OLD RUINS: READY TO REPORT", L"\u65E7\u907A\u8DE1\uFF1A\u5831\u544A\u53EF\u80FD" },
		{ "OLD RUINS: REPORT COMPLETE", L"\u65E7\u9057\u8FF9\uFF1A\u62A5\u544A\u5DF2\u5B8C\u6210", "OLD RUINS: REPORT COMPLETE", L"\u65E7\u907A\u8DE1\uFF1A\u5831\u544A\u5B8C\u4E86" },
		{ "OLD RUINS: INVESTIGATION ACTIVE", L"\u65E7\u9057\u8FF9\uFF1A\u8C03\u67E5\u8FDB\u884C\u4E2D", "OLD RUINS: INVESTIGATION ACTIVE", L"\u65E7\u907A\u8DE1\uFF1A\u8ABF\u67FB\u9032\u884C\u4E2D" },
		{ "SELL COMMON MATERIALS", L"\u51FA\u552E\u901A\u7528\u6750\u6599", "SELL COMMON MATERIALS", L"\u4E00\u822C\u7D20\u6750\u3092\u58F2\u308B" },
		{ "NO COMMON MATERIALS", L"\u6CA1\u6709\u901A\u7528\u6750\u6599", "NO COMMON MATERIALS", L"\u4E00\u822C\u7D20\u6750\u306A\u3057" },
		{ "TURN IN HERB SUPPLY", L"\u4EA4\u4ED8\u8349\u836F\u8865\u7ED9", "TURN IN HERB SUPPLY", L"\u85AC\u8349\u3092\u7D0D\u54C1\u3059\u308B" },
		{ "HERB SUPPLY: COMPLETED", L"\u8349\u836F\u8865\u7ED9\uFF1A\u5DF2\u5B8C\u6210", "HERB SUPPLY: COMPLETED", L"\u85AC\u8349\u88DC\u7D66\uFF1A\u5B8C\u4E86" },
		{ "HERB SUPPLY: NEED HERBS", L"\u8349\u836F\u8865\u7ED9\uFF1A\u9700\u8981\u8349\u836F", "HERB SUPPLY: NEED HERBS", L"\u85AC\u8349\u88DC\u7D66\uFF1A\u85AC\u8349\u304C\u5FC5\u8981" },
		{ "NO DELIVERY READY", L"\u5F53\u524D\u65E0\u53EF\u4EA4\u4ED8\u7269\u54C1", "NO DELIVERY READY", L"\u7D0D\u54C1\u3067\u304D\u308B\u7269\u54C1\u306A\u3057" },
		{ "CHECK THE NOTICE BOARD FOR LOCAL WORK.", L"\u524D\u5F80\u516C\u544A\u677F\u67E5\u770B\u5F53\u5730\u59D4\u6258\u3002", "CHECK THE NOTICE BOARD FOR LOCAL WORK.", L"\u63B2\u793A\u677F\u3067\u5730\u57DF\u306E\u4F9D\u983C\u3092\u78BA\u8A8D\u3059\u308B\u3002" },
		{ "DEFEAT SLIMES OR BANDITS, THEN RETURN TO SELL LOOT.", L"\u51FB\u8D25\u53F2\u83B1\u59C6\u6216\u5F3A\u76D7\uFF0C\u518D\u8FD4\u56DE\u51FA\u552E\u6218\u5229\u54C1\u3002", "DEFEAT SLIMES OR BANDITS, THEN RETURN TO SELL LOOT.", L"\u30B9\u30E9\u30A4\u30E0\u3084\u76D7\u8CCA\u3092\u5012\u3057\u3001\u6226\u5229\u54C1\u3092\u58F2\u308A\u306B\u623B\u308B\u3002" },
		{ "THIS REQUEST IS ALREADY COMPLETE.", L"\u8BE5\u59D4\u6258\u5DF2\u7ECF\u5B8C\u6210\u3002", "THIS REQUEST IS ALREADY COMPLETE.", L"\u3053\u306E\u4F9D\u983C\u306F\u5B8C\u4E86\u6E08\u307F\u3002" },
		{ "ENGAGING ENCOUNTER.", L"\u6B63\u5728\u8FDB\u5165\u906D\u9047\u6218\u3002", "ENGAGING ENCOUNTER.", L"\u906D\u9047\u6226\u3092\u958B\u59CB\u3059\u308B\u3002" },
		{ "QUEST ACCEPTED.", L"\u5DF2\u63A5\u53D7\u59D4\u6258\u3002", "QUEST ACCEPTED.", L"\u4F9D\u983C\u3092\u53D7\u6CE8\u3057\u305F\u3002" },
		{ "ESCORT PLEDGE ACCEPTED.", L"\u5DF2\u627F\u8BFA\u62A4\u9001\u5546\u961F\u3002", "ESCORT PLEDGE ACCEPTED.", L"\u968A\u5546\u8B77\u885B\u3092\u8A93\u7D04\u3057\u305F\u3002" },
		{ "SEIZURE WRIT ACCEPTED.", L"\u5DF2\u63A5\u53D7\u67E5\u6263\u4EE4\u3002", "SEIZURE WRIT ACCEPTED.", L"\u5DEE\u3057\u62BC\u3055\u3048\u4EE4\u3092\u53D7\u8AFE\u3057\u305F\u3002" },
		{ "REROUTE BOND COMMITTED.", L"\u6539\u9053\u4FDD\u8BC1\u91D1\u5DF2\u6295\u5165\u3002", "REROUTE BOND COMMITTED.", L"\u8FC2\u56DE\u8DEF\u306E\u4FDD\u8A3C\u91D1\u3092\u652F\u6255\u3063\u305F\u3002" },
		{ "Book secured coach passage. Campaign time advances and the road economy continues while you travel.", L"\u9884\u8BA2\u5B89\u5168\u7684\u9A7F\u8F66\u884C\u7A0B\u3002\u65C5\u9014\u4E2D\u6218\u5F79\u65F6\u95F4\u4F1A\u63A8\u8FDB\uFF0C\u9053\u8DEF\u7ECF\u6D4E\u4E5F\u4F1A\u7EE7\u7EED\u8FD0\u4F5C\u3002", "BOOK SECURED COACH PASSAGE. CAMPAIGN TIME ADVANCES AND THE ROAD ECONOMY CONTINUES WHILE YOU TRAVEL.", L"\u5B89\u5168\u306A\u99C5\u99AC\u8ECA\u3092\u4E88\u7D04\u3059\u308B\u3002\u79FB\u52D5\u4E2D\u3082\u6226\u5F79\u6642\u9593\u306F\u9032\u307F\u3001\u8857\u9053\u7D4C\u6E08\u306F\u52D5\u304D\u7D9A\u3051\u308B\u3002" },
		{ "GUILD ACCESS DENIED: REQUIRES A WILD FOREST REQUEST, A LOCAL GUILD REPORT, OR RECOGNIZED TRUST (20).", L"\u516C\u4F1A\u7981\u6B62\u901A\u884C\uFF1A\u9700\u8981\u91CE\u6797\u59D4\u6258\u3001\u5F53\u5730\u516C\u4F1A\u62A5\u544A\uFF0C\u6216\u8FBE\u5230\u201C\u5DF2\u8BA4\u53EF\u201D\u4FE1\u4EFB\uFF0820\uFF09\u3002", "GUILD ACCESS DENIED: REQUIRES A WILD FOREST REQUEST, A LOCAL GUILD REPORT, OR RECOGNIZED TRUST (20).", L"\u30AE\u30EB\u30C9\u901A\u884C\u4E0D\u53EF\uFF1A\u91CE\u68EE\u306E\u4F9D\u983C\u3001\u73FE\u5730\u30AE\u30EB\u30C9\u306E\u5831\u544A\u3001\u307E\u305F\u306F\u300C\u9762\u8B58\u3042\u308A\u300D\u4FE1\u983C\u5EA6\uFF0820\uFF09\u304C\u5FC5\u8981\u3002" },
		{ "GUILD ACCESS DENIED: REQUIRES THE OLD RUINS RELIC REPORT, A BANDIT REPORT, OR TRUSTED TRUST (45).", L"\u516C\u4F1A\u7981\u6B62\u901A\u884C\uFF1A\u9700\u8981\u65E7\u9057\u8FF9\u6587\u7269\u62A5\u544A\u3001\u5F3A\u76D7\u62A5\u544A\uFF0C\u6216\u8FBE\u5230\u201C\u503C\u5F97\u4FE1\u8D56\u201D\u4FE1\u4EFB\uFF0845\uFF09\u3002", "GUILD ACCESS DENIED: REQUIRES THE OLD RUINS RELIC REPORT, A BANDIT REPORT, OR TRUSTED TRUST (45).", L"\u30AE\u30EB\u30C9\u901A\u884C\u4E0D\u53EF\uFF1A\u65E7\u907A\u8DE1\u306E\u907A\u7269\u5831\u544A\u3001\u76D7\u8CCA\u5831\u544A\u3001\u307E\u305F\u306F\u300C\u4FE1\u983C\u300D\u4FE1\u983C\u5EA6\uFF0845\uFF09\u304C\u5FC5\u8981\u3002" },
		{ "Requires a Wild Forest request, a local guild report, or Recognized trust (20).", L"\u9700\u8981\u91CE\u6797\u59D4\u6258\u3001\u5F53\u5730\u516C\u4F1A\u62A5\u544A\uFF0C\u6216\u8FBE\u5230\u201C\u5DF2\u8BA4\u53EF\u201D\u4FE1\u4EFB\uFF0820\uFF09\u3002", "REQUIRES A WILD FOREST REQUEST, A LOCAL GUILD REPORT, OR RECOGNIZED TRUST (20).", L"\u91CE\u68EE\u306E\u4F9D\u983C\u3001\u73FE\u5730\u30AE\u30EB\u30C9\u306E\u5831\u544A\u3001\u307E\u305F\u306F\u300C\u9762\u8B58\u3042\u308A\u300D\u4FE1\u983C\u5EA6\uFF0820\uFF09\u304C\u5FC5\u8981\u3002" },
		{ "Requires the Old Ruins relic report, a bandit report, or Trusted trust (45).", L"\u9700\u8981\u65E7\u9057\u8FF9\u6587\u7269\u62A5\u544A\u3001\u5F3A\u76D7\u62A5\u544A\uFF0C\u6216\u8FBE\u5230\u201C\u503C\u5F97\u4FE1\u8D56\u201D\u4FE1\u4EFB\uFF0845\uFF09\u3002", "REQUIRES THE OLD RUINS RELIC REPORT, A BANDIT REPORT, OR TRUSTED TRUST (45).", L"\u65E7\u907A\u8DE1\u306E\u907A\u7269\u5831\u544A\u3001\u76D7\u8CCA\u5831\u544A\u3001\u307E\u305F\u306F\u300C\u4FE1\u983C\u300D\u4FE1\u983C\u5EA6\uFF0845\uFF09\u304C\u5FC5\u8981\u3002" },
		{ "PATROL REPORTS: {threat} SIGHTED TO THE {direction}; ESTIMATED COUNT {count}.", L"\u5DE1\u903B\u961F\u62A5\u544A\uFF1A{direction}\u65B9\u5411\u53D1\u73B0{threat}\uFF0C\u6570\u91CF\u7EA6 {count}\u3002", "PATROL REPORTS: {threat} SIGHTED TO THE {direction}; ESTIMATED COUNT {count}.", L"\u5DE1\u56DE\u968A\u5831\u544A\uFF1A{direction}\u65B9\u5411\u306B{threat}\u3001\u63A8\u5B9A {count}\u4F53\u3002" },
		{ "CARAVAN SHARES MARKET RUMORS: {threat} TO THE {direction}; ESTIMATED COUNT {count}.", L"\u5546\u961F\u5206\u4EAB\u5E02\u573A\u4F20\u95FB\uFF1A{direction}\u65B9\u5411\u6709{threat}\uFF0C\u6570\u91CF\u7EA6 {count}\u3002", "CARAVAN SHARES MARKET RUMORS: {threat} TO THE {direction}; ESTIMATED COUNT {count}.", L"\u968A\u5546\u306E\u5E02\u5834\u60C5\u5831\uFF1A{direction}\u65B9\u5411\u306B{threat}\u3001\u63A8\u5B9A {count}\u4F53\u3002" },
		{ "[{tier}] THEY REMEMBER YOUR GUILD WORK. {report}", L"\u3010{tier}\u3011\u4ED6\u4EEC\u8BB0\u5F97\u4F60\u4E3A\u516C\u4F1A\u505A\u8FC7\u7684\u4E8B\u3002{report}", "[{tier}] THEY REMEMBER YOUR GUILD WORK. {report}", L"\u3010{tier}\u3011\u5F7C\u3089\u306F\u3042\u306A\u305F\u306E\u30AE\u30EB\u30C9\u3067\u306E\u50CD\u304D\u3092\u899A\u3048\u3066\u3044\u308B\u3002{report}" },
		{ "{report} LEADER {leader}, {origin}; {temperament}; {condition}.", L"{report} \u9886\u961F {leader}\uFF0F{origin}\uFF0F{temperament}\uFF0F{condition}\u3002", "{report} LEADER {leader}, {origin}; {temperament}; {condition}.", L"{report}{leader}\uFF0F{origin}\uFF0F{temperament}\uFF0F{condition}\u3002" },
		{ "{report} LEADER {leader}, {origin}; {temperament}; {condition}. INTEL LOGGED.", L"{report} \u9886\u961F {leader}\uFF0F{origin}\uFF0F{temperament}\uFF0F{condition}\u3002\u60C5\u62A5\u5DF2\u8BB0\u5F55\u3002", "{report} LEADER {leader}, {origin}; {temperament}; {condition}. INTEL LOGGED.", L"{report}{leader}\uFF0F{origin}\uFF0F{temperament}\uFF0F{condition}\u3002\u8A18\u9332\u6E08\u307F\u3002" },
		{ "PATROL IS INVESTIGATING A CONFIRMED THREAT ON THE FOREST ROAD.", L"\u5DE1\u903B\u961F\u6B63\u5728\u8C03\u67E5\u68EE\u6797\u9053\u8DEF\u4E0A\u5DF2\u786E\u8BA4\u7684\u5A01\u80C1\u3002", "PATROL IS INVESTIGATING A CONFIRMED THREAT ON THE FOREST ROAD.", L"\u5DE1\u56DE\u968A\u306F\u68EE\u6797\u8857\u9053\u3067\u78BA\u8A8D\u3055\u308C\u305F\u8105\u5A01\u3092\u8ABF\u67FB\u4E2D\u3002" },
		{ "CARAVAN IS WAITING FOR THE FOREST ROAD TO BECOME SAFE.", L"\u5546\u961F\u6B63\u5728\u7B49\u5F85\u68EE\u6797\u9053\u8DEF\u6062\u590D\u5B89\u5168\u3002", "CARAVAN IS WAITING FOR THE FOREST ROAD TO BECOME SAFE.", L"\u968A\u5546\u306F\u68EE\u6797\u8857\u9053\u304C\u5B89\u5168\u306B\u306A\u308B\u306E\u3092\u5F85\u3063\u3066\u3044\u308B\u3002" },
		{ "PATROL IS ON ALERT FOR CAMP ACTIVITY BEYOND THE FOREST ROAD.", L"\u5DE1\u903B\u961F\u6B63\u8B66\u6212\u68EE\u6797\u9053\u8DEF\u6DF1\u5904\u7684\u8425\u5730\u6D3B\u52A8\u3002", "PATROL IS ON ALERT FOR CAMP ACTIVITY BEYOND THE FOREST ROAD.", L"\u5DE1\u56DE\u968A\u306F\u68EE\u6797\u8857\u9053\u306E\u5965\u306B\u3042\u308B\u91CE\u55B6\u5730\u306E\u6D3B\u52D5\u3092\u8B66\u6212\u4E2D\u3002" },
		{ "CARAVAN TRAVELS CAUTIOUSLY WHILE CAMP RUMORS PERSIST.", L"\u8425\u5730\u4F20\u95FB\u5C1A\u672A\u5E73\u606F\uFF0C\u5546\u961F\u6B63\u8C28\u614E\u884C\u8FDB\u3002", "CARAVAN TRAVELS CAUTIOUSLY WHILE CAMP RUMORS PERSIST.", L"\u91CE\u55B6\u5730\u306E\u5642\u304C\u6B8B\u308B\u9593\u3001\u968A\u5546\u306F\u614E\u91CD\u306B\u9032\u3080\u3002" },
		{ "PATROL REPORTS THE FOREST ROAD HAS QUIETED.", L"\u5DE1\u903B\u961F\u62A5\u544A\uFF1A\u68EE\u6797\u9053\u8DEF\u5DF2\u6062\u590D\u5E73\u9759\u3002", "PATROL REPORTS THE FOREST ROAD HAS QUIETED.", L"\u5DE1\u56DE\u968A\u5831\u544A\uFF1A\u68EE\u6797\u8857\u9053\u306F\u9759\u307E\u3063\u305F\u3002" },
		{ "CARAVAN IS RESUMING TRAVEL; THE FOREST ROAD SEEMS SAFER.", L"\u5546\u961F\u6B63\u5728\u6062\u590D\u884C\u7A0B\uFF1B\u68EE\u6797\u9053\u8DEF\u4F3C\u4E4E\u66F4\u5B89\u5168\u4E86\u3002", "CARAVAN IS RESUMING TRAVEL; THE FOREST ROAD SEEMS SAFER.", L"\u968A\u5546\u306F\u79FB\u52D5\u3092\u518D\u958B\u3002\u68EE\u6797\u8857\u9053\u306F\u5B89\u5168\u306B\u306A\u3063\u305F\u3088\u3046\u3060\u3002" },
		{ "CARAVAN SHARES MARKET RUMORS: A GOBLIN CAMP LIES BEYOND THE FOREST ROAD.", L"\u5546\u961F\u5206\u4EAB\u5E02\u573A\u4F20\u95FB\uFF1A\u68EE\u6797\u9053\u8DEF\u6DF1\u5904\u6709\u4E00\u5EA7\u54E5\u5E03\u6797\u8425\u5730\u3002", "CARAVAN SHARES MARKET RUMORS: A GOBLIN CAMP LIES BEYOND THE FOREST ROAD.", L"\u968A\u5546\u306E\u5E02\u5834\u60C5\u5831\uFF1A\u68EE\u6797\u8857\u9053\u306E\u5965\u306B\u30B4\u30D6\u30EA\u30F3\u306E\u91CE\u55B6\u5730\u304C\u3042\u308B\u3002" },
		{ "PATROL REPORTS RECENT ATTACKS ALONG THE FOREST ROAD.", L"\u5DE1\u903B\u961F\u62A5\u544A\uFF1A\u68EE\u6797\u9053\u8DEF\u8FD1\u671F\u53D1\u751F\u8FC7\u88AD\u51FB\u3002", "PATROL REPORTS RECENT ATTACKS ALONG THE FOREST ROAD.", L"\u5DE1\u56DE\u968A\u5831\u544A\uFF1A\u68EE\u6797\u8857\u9053\u3067\u6700\u8FD1\u8972\u6483\u304C\u3042\u3063\u305F\u3002" },
		{ "CARAVAN SHARES MARKET RUMORS: THE FOREST ROAD HAS SEEN RECENT ATTACKS.", L"\u5546\u961F\u5206\u4EAB\u5E02\u573A\u4F20\u95FB\uFF1A\u68EE\u6797\u9053\u8DEF\u8FD1\u671F\u53D1\u751F\u8FC7\u88AD\u51FB\u3002", "CARAVAN SHARES MARKET RUMORS: THE FOREST ROAD HAS SEEN RECENT ATTACKS.", L"\u968A\u5546\u306E\u5E02\u5834\u60C5\u5831\uFF1A\u68EE\u6797\u8857\u9053\u3067\u6700\u8FD1\u8972\u6483\u304C\u3042\u3063\u305F\u3002" },
		{ "PATROL REPORTS THE NEARBY ROAD IS CLEAR.", L"\u5DE1\u903B\u961F\u62A5\u544A\uFF1A\u9644\u8FD1\u9053\u8DEF\u76EE\u524D\u7545\u901A\u3002", "PATROL REPORTS THE NEARBY ROAD IS CLEAR.", L"\u5DE1\u56DE\u968A\u5831\u544A\uFF1A\u8FD1\u304F\u306E\u8857\u9053\u306F\u5B89\u5168\u3002" },
		{ "CARAVAN SHARES MARKET RUMORS: ROUTE SAFE FOR NOW.", L"\u5546\u961F\u5206\u4EAB\u5E02\u573A\u4F20\u95FB\uFF1A\u8FD9\u6761\u8DEF\u7EBF\u76EE\u524D\u5B89\u5168\u3002", "CARAVAN SHARES MARKET RUMORS: ROUTE SAFE FOR NOW.", L"\u968A\u5546\u306E\u5E02\u5834\u60C5\u5831\uFF1A\u3053\u306E\u7D4C\u8DEF\u306F\u4ECA\u306E\u3068\u3053\u308D\u5B89\u5168\u3002" },
		{ "Both parties accepted the performance bond. The convoy is turning onto the longer south bypass.", L"\u53CC\u65B9\u90FD\u63A5\u53D7\u4E86\u5C65\u7EA6\u4FDD\u8BC1\u91D1\u3002\u5546\u961F\u6B63\u8F6C\u5411\u66F4\u957F\u7684\u5357\u90E8\u8FC2\u56DE\u8DEF\u3002", "BOTH PARTIES ACCEPTED THE PERFORMANCE BOND. THE CONVOY IS TURNING ONTO THE LONGER SOUTH BYPASS.", L"\u4E21\u8005\u304C\u5C65\u884C\u4FDD\u8A3C\u91D1\u3092\u53D7\u3051\u5165\u308C\u305F\u3002\u968A\u5546\u306F\u9577\u3044\u5357\u8FC2\u56DE\u8DEF\u3078\u5411\u304B\u3046\u3002" },
		{ "REGIONAL SERVICE LEDGER", L"\u5730\u533A\u670D\u52A1\u53F0\u8D26", "REGIONAL SERVICE LEDGER", L"\u5730\u57DF\u30B5\u30FC\u30D3\u30B9\u53F0\u5E33" },
		{ "{facility} | {state}", L"{facility} | {state}", "{facility} | {state}", L"{facility} | {state}" },
		{ "REGIONAL CHARTER REQUIRED", L"\u5730\u533A\u7279\u8BB8\u5C1A\u672A\u53D6\u5F97", "REGIONAL CHARTER REQUIRED", L"\u5730\u57DF\u7279\u8A31\u304C\u5FC5\u8981" },
		{ "CRISIS {severity} | READY {readiness}/{required}", L"\u5371\u673A {severity} | \u51C6\u5907\u5EA6 {readiness}/{required}", "CRISIS {severity} | READY {readiness}/{required}", L"\u5371\u6A5F {severity} | \u6E96\u5099\u5EA6 {readiness}/{required}" },
		{ "WARD {ward}/3 | PATROL {patrol}/3", L"\u7ED3\u754C {ward}/3 | \u5DE1\u903B {patrol}/3", "WARD {ward}/3 | PATROL {patrol}/3", L"\u7D50\u754C {ward}/3 | \u5DE1\u56DE {patrol}/3" },
		{ "Regional lodging advances campaign time, treats the Lantern Company, and lowers fatigue.", L"\u533A\u57DF\u4F4F\u5BBF\u4F1A\u63A8\u8FDB\u6218\u5F79\u65F6\u95F4\uFF0C\u6CBB\u7597\u63D0\u706F\u516C\u53F8\u6210\u5458\u5E76\u964D\u4F4E\u75B2\u52B3\u3002", "Regional lodging advances campaign time, treats the Lantern Company, and lowers fatigue.", L"\u5730\u57DF\u306E\u5BBF\u6CCA\u3067\u6226\u5F79\u6642\u9593\u304C\u9032\u307F\u3001\u706F\u706B\u4F1A\u793E\u3092\u6CBB\u7642\u3057\u3066\u75B2\u52B4\u3092\u8EFD\u6E1B\u3059\u308B\u3002" },
		{ "Consumes one {product} to strengthen the local barrier.", L"\u6D88\u8017\u4E00\u4EFD {product}\uFF0C\u5F3A\u5316\u5F53\u5730\u7ED3\u754C\u3002", "Consumes one {product} to strengthen the local barrier.", L"{product}\u30921\u3064\u6D88\u8CBB\u3057\u3001\u5730\u57DF\u306E\u7D50\u754C\u3092\u5F37\u5316\u3059\u308B\u3002" },
		{ "Local patrols and wards can resolve a crisis without sacrificing workshop stock to a raid.", L"\u5730\u65B9\u5DE1\u903B\u961F\u4E0E\u7ED3\u754C\u53EF\u4EE5\u5E73\u606F\u5371\u673A\uFF0C\u907F\u514D\u5DE5\u574A\u5E93\u5B58\u906D\u5230\u52AB\u63A0\u3002", "Local patrols and wards can resolve a crisis without sacrificing workshop stock to a raid.", L"\u5730\u57DF\u306E\u5DE1\u56DE\u3068\u7D50\u754C\u304C\u3042\u308C\u3070\u3001\u5DE5\u623F\u306E\u5728\u5EAB\u3092\u7565\u596A\u306B\u5931\u308F\u305A\u5371\u6A5F\u3092\u89E3\u6C7A\u3067\u304D\u308B\u3002" },
		{ "{crisis} threatens the region for {seconds} more campaign seconds. Fight it personally or build readiness.", L"{crisis} \u4ECD\u5C06\u5728 {seconds} \u79D2\u7684\u6218\u5F79\u65F6\u95F4\u5185\u5A01\u80C1\u672C\u5730\u533A\u3002\u4EB2\u81EA\u8FCE\u6218\uFF0C\u6216\u5148\u63D0\u9AD8\u51C6\u5907\u5EA6\u3002", "{crisis} threatens the region for {seconds} more campaign seconds. Fight it personally or build readiness.", L"{crisis}\u306F\u3042\u3068{seconds}\u79D2\u306E\u6226\u5F79\u6642\u9593\u3001\u5730\u57DF\u3092\u8105\u304B\u3059\u3002\u81EA\u3089\u6226\u3046\u304B\u3001\u6E96\u5099\u5EA6\u3092\u9AD8\u3081\u308B\u3002" },
		{ "Prepare the region before the next ecology-driven incident.", L"\u5728\u4E0B\u4E00\u6B21\u751F\u6001\u4E8B\u4EF6\u524D\u505A\u597D\u5730\u533A\u51C6\u5907\u3002", "Prepare the region before the next ecology-driven incident.", L"\u6B21\u306E\u751F\u614B\u7531\u6765\u306E\u4E8B\u4EF6\u307E\u3067\u306B\u5730\u57DF\u3092\u5099\u3048\u308B\u3002" },
		{ "Complete and report a Duskwood Shadow Cull to earn the beastfolk wardens' regional charter.", L"\u5B8C\u6210\u5E76\u6C47\u62A5\u4E00\u6B21\u66AE\u6797\u6697\u5F71\u8BA8\u4F10\uFF0C\u83B7\u5F97\u517D\u4EBA\u5B88\u671B\u8005\u7684\u5730\u533A\u7279\u8BB8\u3002", "Complete and report a Duskwood Shadow Cull to earn the beastfolk wardens' regional charter.", L"\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u5F71\u8A0E\u4F10\u3092\u5B8C\u9042\u30FB\u5831\u544A\u3057\u3001\u7363\u4EBA\u5B88\u8B77\u8005\u306E\u5730\u57DF\u7279\u8A31\u3092\u5F97\u308B\u3002" },
		{ "Complete and report a Frostmere Spirit Relief to earn the fishing clans' aurora charter.", L"\u5B8C\u6210\u5E76\u6C47\u62A5\u4E00\u6B21\u971C\u6E56\u7075\u4F53\u6551\u6D4E\uFF0C\u83B7\u5F97\u6E14\u6C0F\u7684\u6781\u5149\u7279\u8BB8\u3002", "Complete and report a Frostmere Spirit Relief to earn the fishing clans' aurora charter.", L"\u30D5\u30ED\u30B9\u30C8\u30E1\u30A2\u970A\u6551\u63F4\u3092\u5B8C\u9042\u30FB\u5831\u544A\u3057\u3001\u6F01\u6C0F\u306E\u6975\u5149\u7279\u8A31\u3092\u5F97\u308B\u3002" },
		{ "Complete and report a Sunglass Caravan Concord to earn the oasis council's steppe seal.", L"\u5B8C\u6210\u5E76\u6C47\u62A5\u4E00\u6B21\u65E5\u73BB\u5546\u961F\u548C\u7EA6\uFF0C\u83B7\u5F97\u7EFF\u6D32\u8BAE\u4F1A\u7684\u8349\u539F\u5370\u8BB0\u3002", "Complete and report a Sunglass Caravan Concord to earn the oasis council's steppe seal.", L"\u30B5\u30F3\u30B0\u30E9\u30B9\u968A\u5546\u5354\u7D04\u3092\u5B8C\u9042\u30FB\u5831\u544A\u3057\u3001\u30AA\u30A2\u30B7\u30B9\u8A55\u8B70\u4F1A\u306E\u8349\u539F\u5370\u3092\u5F97\u308B\u3002" },
		{ "Complete the Ironford frontier expedition before organizing extraction.", L"\u7EC4\u7EC7\u91C7\u96C6\u524D\uFF0C\u5148\u5B8C\u6210\u94C1\u7089\u57CE\u8FB9\u5883\u8FDC\u5F81\u3002", "Complete the Ironford frontier expedition before organizing extraction.", L"\u63A1\u96C6\u3092\u7D44\u7E54\u3059\u308B\u524D\u306B\u3001\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u8FBA\u5883\u9060\u5F81\u3092\u5B8C\u4E86\u3059\u308B\u3002" },
		{ "This regional route has not been chartered.", L"\u8BE5\u5730\u533A\u8DEF\u7EBF\u5C1A\u672A\u83B7\u5F97\u7279\u8BB8\u3002", "This regional route has not been chartered.", L"\u3053\u306E\u5730\u57DF\u8DEF\u7DDA\u306F\u307E\u3060\u7279\u8A31\u3055\u308C\u3066\u3044\u306A\u3044\u3002" },
		{ "REST LANTERN COMPANY - {cost} GOLD", L"\u8BA9\u63D0\u706F\u516C\u53F8\u4F11\u517B - {cost} \u91D1\u5E01", "REST LANTERN COMPANY - {cost} GOLD", L"\u706F\u706B\u4F1A\u793E\u3092\u4F11\u990A - {cost} \u30B4\u30FC\u30EB\u30C9" },
		{ "FORTIFY REGIONAL WARD {ward}/3", L"\u5F3A\u5316\u5730\u533A\u7ED3\u754C {ward}/3", "FORTIFY REGIONAL WARD {ward}/3", L"\u5730\u57DF\u7D50\u754C\u3092\u5F37\u5316 {ward}/3" },
		{ "FUND LOCAL PATROL {patrol}/3 - {cost} GOLD", L"\u8D44\u52A9\u5730\u65B9\u5DE1\u903B {patrol}/3 - {cost} \u91D1\u5E01", "FUND LOCAL PATROL {patrol}/3 - {cost} GOLD", L"\u5730\u57DF\u5DE1\u56DE\u3092\u652F\u63F4 {patrol}/3 - {cost} \u30B4\u30FC\u30EB\u30C9" },
		{ "COORDINATE: {crisis}", L"\u534F\u8C03\u5E94\u5BF9\uFF1A{crisis}", "COORDINATE: {crisis}", L"\u5BFE\u5FDC\u3092\u8ABF\u6574\uFF1A{crisis}" },
		{ "NO ACTIVE REGIONAL CRISIS", L"\u5F53\u524D\u6CA1\u6709\u5730\u533A\u5371\u673A", "NO ACTIVE REGIONAL CRISIS", L"\u73FE\u5728\u3001\u5730\u57DF\u5371\u6A5F\u306F\u767A\u751F\u3057\u3066\u3044\u306A\u3044" },
		{ "Moon-Horn Beastfolk Inn", L"\u6708\u89D2\u517D\u4EBA\u65C5\u5E97", "MOON-HORN BEASTFOLK INN", L"\u6708\u89D2\u7363\u4EBA\u4EAD" },
		{ "Duskwood Ancient Wardstone", L"\u66AE\u6797\u53E4\u4EE3\u7ED3\u754C\u77F3", "DUSKWOOD ANCIENT WARDSTONE", L"\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u53E4\u4EE3\u8B77\u77F3" },
		{ "Thorn Lord Manor", L"\u8346\u68D8\u9886\u4E3B\u5E84\u56ED", "THORN LORD MANOR", L"\u8328\u537F\u306E\u9928" },
		{ "Steam Fox Hot Spring", L"\u84B8\u6C7D\u72D0\u6E29\u6CC9", "STEAM FOX HOT SPRING", L"\u84B8\u6C17\u72D0\u6E29\u6CC9" },
		{ "Frostmere Aurora Shrine", L"\u971C\u6E56\u6781\u5149\u795E\u6BBF", "FROSTMERE AURORA SHRINE", L"\u30D5\u30ED\u30B9\u30C8\u30E1\u30A2\u6975\u5149\u795E\u6BBF" },
		{ "White Pine Watch", L"\u767D\u677E\u54E8\u6240", "WHITE PINE WATCH", L"\u767D\u677E\u76E3\u8996\u6240" },
		{ "Nine-Tail Caravanserai", L"\u4E5D\u5C3E\u5546\u65C5\u9A7F\u9986", "NINE-TAIL CARAVANSERAI", L"\u4E5D\u5C3E\u968A\u5546\u5BBF" },
		{ "Sunglass Prism Obelisk", L"\u65E5\u73BB\u68F1\u955C\u65B9\u5C16\u7891", "SUNGLASS PRISM OBELISK", L"\u30B5\u30F3\u30B0\u30E9\u30B9\u30FB\u30D7\u30EA\u30BA\u30E0\u65B9\u5C16\u5854" },
		{ "Scale-Sage Oasis Council", L"\u9CDE\u8D24\u7EFF\u6D32\u8BAE\u4F1A", "SCALE-SAGE OASIS COUNCIL", L"\u9C57\u8CE2\u30AA\u30A2\u30B7\u30B9\u8A55\u8B70\u4F1A" },
		{ "Black Antler Wild Hunt", L"\u9ED1\u89D2\u72C2\u730E", "BLACK ANTLER WILD HUNT", L"\u9ED2\u89D2\u306E\u8352\u731F" },
		{ "Drowned Bell Spirit Procession", L"\u6EBA\u949F\u5E7D\u7075\u884C\u5217", "DROWNED BELL SPIRIT PROCESSION", L"\u6EBA\u9418\u306E\u970A\u5217" },
		{ "Glasswing Wyvern Sandstorm", L"\u73BB\u7FFC\u98DE\u9F99\u6C99\u66B4", "GLASSWING WYVERN SANDSTORM", L"\u785D\u5B50\u7FFC\u30EF\u30A4\u30D0\u30FC\u30F3\u7802\u5D50" },
		{ "HIRE {leader} - {cost} GOLD", L"\u96C7\u7528 {leader} - {cost} \u91D1\u5E01", "HIRE {leader} - {cost} GOLD", L"{leader}\u3092\u96C7\u7528 - {cost} \u30B4\u30FC\u30EB\u30C9" },
		{ "{leader} offers {members} blades for {cost} gold / {seconds} seconds; {condition} condition ({discount}% {tier} discount).", L"{leader} \u63D0\u4F9B {members} \u540D\u62A4\u536B\uFF0C\u8D39\u7528 {cost} \u91D1\u5E01 / {seconds} \u79D2\uFF1B\u961F\u4F0D\u72B6\u6001\uFF1A{condition}\uFF08{tier} \u5173\u7CFB\u6298\u6263 {discount}%\uFF09\u3002", "{leader} offers {members} blades for {cost} gold / {seconds} seconds; {condition} condition ({discount}% {tier} discount).", L"{leader}\u306F{members}\u540D\u306E\u8B77\u885B\u3092{cost}\u30B4\u30FC\u30EB\u30C9 / {seconds}\u79D2\u3067\u63D0\u4F9B\u3002\u90E8\u968A\u72B6\u614B\uFF1A{condition}\uFF08{tier}\u5272\u5F15 {discount}%\uFF09\u3002" },
		{ "An escort company is already traveling at your side.", L"\u5DF2\u6709\u4E00\u652F\u62A4\u536B\u961F\u6B63\u4E0E\u4F60\u540C\u884C\u3002", "AN ESCORT COMPANY IS ALREADY TRAVELING AT YOUR SIDE.", L"\u3059\u3067\u306B\u8B77\u885B\u968A\u304C\u540C\u884C\u3057\u3066\u3044\u308B\u3002" },
		{ "No trusted guard or adventurer company is waiting at Sunmarket.", L"\u65E5\u5E02\u5F53\u524D\u6CA1\u6709\u53EF\u4FE1\u8D56\u7684\u5B88\u536B\u961F\u6216\u5192\u9669\u8005\u961F\u4F0D\u5019\u547D\u3002", "NO TRUSTED GUARD OR ADVENTURER COMPANY IS WAITING AT SUNMARKET.", L"\u30B5\u30F3\u30DE\u30FC\u30B1\u30C3\u30C8\u306B\u5F85\u6A5F\u4E2D\u306E\u4FE1\u983C\u3067\u304D\u308B\u885B\u5175\u968A\u307E\u305F\u306F\u5192\u967A\u8005\u968A\u306F\u3044\u306A\u3044\u3002" },
		{ "Sworn Ally", L"\u8A93\u7EA6\u76DF\u53CB", "SWORN ALLY", L"\u76DF\u7D04\u306E\u53CB" },
		{ "Trusted", L"\u503C\u5F97\u4FE1\u8D56", "TRUSTED", L"\u4FE1\u983C" },
		{ "Recognized", L"\u5DF2\u83B7\u8BA4\u53EF", "RECOGNIZED", L"\u9762\u8B58\u3042\u308A" },
		{ "Stranger", L"\u964C\u751F", "STRANGER", L"\u898B\u77E5\u3089\u306C\u76F8\u624B" },
		{ "ESCORT COMPANIES REGISTER HERE.", L"\u62A4\u536B\u961F\u4F1A\u5728\u8FD9\u91CC\u767B\u8BB0\u3002", "ESCORT COMPANIES REGISTER HERE.", L"\u8B77\u885B\u968A\u306F\u3053\u3053\u3067\u767B\u9332\u3057\u307E\u3059\u3002" },
		{ "Lantern Company formed up. Named allies will remember this battle.", L"\u63D0\u706F\u516C\u53F8\u5DF2\u7EC4\u6210\u6218\u9635\u3002\u6709\u540D\u5B57\u7684\u76DF\u53CB\u4F1A\u8BB0\u4F4F\u8FD9\u573A\u6218\u6597\u3002", "LANTERN COMPANY FORMED UP. NAMED ALLIES WILL REMEMBER THIS BATTLE.", L"\u706F\u706B\u4F1A\u793E\u304C\u6226\u5217\u3092\u6574\u3048\u305F\u3002\u540D\u3092\u6301\u3064\u4EF2\u9593\u306F\u3053\u306E\u6226\u3044\u3092\u8A18\u61B6\u3059\u308B\u3002" },
		{ "The enemy line breaks. Surviving soldiers celebrate!", L"\u654C\u9635\u5D29\u6E83\uFF01\u5E78\u5B58\u7684\u58EB\u5175\u6B63\u5728\u5E86\u795D\u80DC\u5229\uFF01", "THE ENEMY LINE BREAKS. SURVIVING SOLDIERS CELEBRATE!", L"\u6575\u9663\u304C\u5D29\u308C\u305F\uFF01\u751F\u304D\u6B8B\u3063\u305F\u5175\u58EB\u305F\u3061\u304C\u52DD\u5229\u3092\u795D\u3063\u3066\u3044\u308B\uFF01" },
		{ "The waystation ledger has no destination marker.", L"\u9A7F\u7AD9\u8D26\u518C\u4E0A\u6CA1\u6709\u767B\u8BB0\u8FD9\u4E2A\u76EE\u7684\u5730\u3002", "THE WAYSTATION LEDGER HAS NO DESTINATION MARKER.", L"\u99C5\u53F2\u306E\u53F0\u5E33\u306B\u76EE\u7684\u5730\u304C\u767B\u9332\u3055\u308C\u3066\u3044\u306A\u3044\u3002" },
		{ "The Ashen Ridge coach remains suspended until the frontier expedition is complete.", L"\u7070\u70EC\u5C71\u810A\u7684\u9A7F\u8F66\u4ECD\u5728\u505C\u8FD0\uFF0C\u76F4\u5230\u8FB9\u5883\u8FDC\u5F81\u5B8C\u6210\u3002", "THE ASHEN RIDGE COACH REMAINS SUSPENDED UNTIL THE FRONTIER EXPEDITION IS COMPLETE.", L"\u30A2\u30C3\u30B7\u30E5\u30F3\u30EA\u30C3\u30B8\u884C\u304D\u306E\u99C5\u99AC\u8ECA\u306F\u3001\u8FBA\u5883\u9060\u5F81\u304C\u5B8C\u4E86\u3059\u308B\u307E\u3067\u904B\u4F11\u4E2D\u3060\u3002" },
		{ "The coachmaster refuses passage while a connected route is under confirmed threat.", L"\u8FDE\u901A\u9053\u8DEF\u5B58\u5728\u5DF2\u786E\u8BA4\u7684\u5A01\u80C1\uFF0C\u9A7F\u8F66\u592B\u62D2\u7EDD\u53D1\u8F66\u3002", "THE COACHMASTER REFUSES PASSAGE WHILE A CONNECTED ROUTE IS UNDER CONFIRMED THREAT.", L"\u63A5\u7D9A\u3059\u308B\u8857\u9053\u306B\u78BA\u8A8D\u6E08\u307F\u306E\u8105\u5A01\u304C\u3042\u308B\u305F\u3081\u3001\u5FA1\u8005\u306F\u51FA\u767A\u3092\u62D2\u3093\u3067\u3044\u308B\u3002" },
		{ "You cannot afford this coach passage.", L"\u4F60\u4ED8\u4E0D\u8D77\u8FD9\u6BB5\u9A7F\u8F66\u884C\u7A0B\u7684\u8D39\u7528\u3002", "YOU CANNOT AFFORD THIS COACH PASSAGE.", L"\u3053\u306E\u99C5\u99AC\u8ECA\u306E\u904B\u8CC3\u3092\u652F\u6255\u3048\u306A\u3044\u3002" },
		{ "WAYSTATION COACH REACHED {destination}. CAMPAIGN TIME ADVANCED AND REGIONAL PRODUCTION CONTINUED.", L"\u9A7F\u8F66\u5DF2\u62B5\u8FBE {destination}\u3002\u6218\u5F79\u65F6\u95F4\u5DF2\u63A8\u8FDB\uFF0C\u5404\u5730\u751F\u4EA7\u4E5F\u5728\u65C5\u9014\u4E2D\u6301\u7EED\u8FD0\u4F5C\u3002", "WAYSTATION COACH REACHED {destination}. CAMPAIGN TIME ADVANCED AND REGIONAL PRODUCTION CONTINUED.", L"\u99C5\u99AC\u8ECA\u306F{destination}\u306B\u5230\u7740\u3002\u6226\u5F79\u6642\u9593\u304C\u9032\u307F\u3001\u79FB\u52D5\u4E2D\u3082\u5730\u57DF\u751F\u7523\u306F\u7D9A\u3044\u305F\u3002" },
		{ "ESCORT CONTRACT UNAVAILABLE OR TOO EXPENSIVE.", L"\u62A4\u536B\u5951\u7EA6\u5DF2\u5931\u6548\uFF0C\u6216\u5F53\u524D\u65E0\u6CD5\u652F\u4ED8\u3002", "ESCORT CONTRACT UNAVAILABLE OR TOO EXPENSIVE.", L"\u8B77\u885B\u5951\u7D04\u306F\u7121\u52B9\u306B\u306A\u3063\u305F\u304B\u3001\u73FE\u5728\u306E\u6240\u6301\u91D1\u3067\u306F\u652F\u6255\u3048\u306A\u3044\u3002" },
		{ "ESCORT QUOTE CHANGED OR TOO EXPENSIVE.", L"\u62A4\u536B\u62A5\u4EF7\u5DF2\u53D8\u66F4\uFF0C\u6216\u5F53\u524D\u65E0\u6CD5\u652F\u4ED8\u3002", "ESCORT QUOTE CHANGED OR TOO EXPENSIVE.", L"\u8B77\u885B\u6599\u91D1\u304C\u5909\u66F4\u3055\u308C\u305F\u304B\u3001\u73FE\u5728\u306E\u6240\u6301\u91D1\u3067\u306F\u652F\u6255\u3048\u306A\u3044\u3002" },
		{ "{leader} JOINS YOUR ROAD AS ESCORT FOR {seconds} SECONDS.", L"{leader} \u5DF2\u52A0\u5165\u961F\u4F0D\uFF0C\u5C06\u968F\u884C\u62A4\u536B {seconds} \u79D2\u3002", "{leader} JOINS YOUR ROAD AS ESCORT FOR {seconds} SECONDS.", L"{leader}\u304C\u540C\u884C\u3057\u3001{seconds}\u79D2\u9593\u8B77\u885B\u3059\u308B\u3002" },
		{ "{leader} REMEMBERS YOUR WORK AND HAS JOINED THE FIGHT.", L"{leader} \u8BB0\u5F97\u4F60\u66FE\u7ECF\u7684\u5E2E\u52A9\uFF0C\u5DF2\u52A0\u5165\u6218\u6597\u3002", "{leader} REMEMBERS YOUR WORK AND HAS JOINED THE FIGHT.", L"{leader}\u306F\u3042\u306A\u305F\u306E\u50CD\u304D\u3092\u899A\u3048\u3066\u304A\u308A\u3001\u6226\u3044\u306B\u52A0\u308F\u3063\u305F\u3002" },
		{ "TRAVEL TO GREENFALL - 4G", L"\u524D\u5F80\u7EFF\u843D\u9547 - 4 \u91D1\u5E01", "TRAVEL TO GREENFALL - 4G", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u3078\u79FB\u52D5 - 4 \u30B4\u30FC\u30EB\u30C9" },
		{ "TRAVEL TO IRONFORD - 6G", L"\u524D\u5F80\u94C1\u7089\u57CE - 6 \u91D1\u5E01", "TRAVEL TO IRONFORD - 6G", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u3078\u79FB\u52D5 - 6 \u30B4\u30FC\u30EB\u30C9" },
		{ "TRAVEL TO SUNMARKET - 7G", L"\u524D\u5F80\u65E5\u5E02 - 7 \u91D1\u5E01", "TRAVEL TO SUNMARKET - 7G", L"\u30B5\u30F3\u30DE\u30FC\u30B1\u30C3\u30C8\u3078\u79FB\u52D5 - 7 \u30B4\u30FC\u30EB\u30C9" },
		{ "TRAVEL TO ASHEN CAMP - 12G", L"\u524D\u5F80\u7070\u70EC\u8425\u5730 - 12 \u91D1\u5E01", "TRAVEL TO ASHEN CAMP - 12G", L"\u30A2\u30C3\u30B7\u30E5\u30F3\u91CE\u55B6\u5730\u3078\u79FB\u52D5 - 12 \u30B4\u30FC\u30EB\u30C9" },
		{ "TRAVEL TO DUSKWOOD MANOR - 11G", L"\u524D\u5F80\u66AE\u6797\u5E84\u56ED - 11 \u91D1\u5E01", "TRAVEL TO DUSKWOOD MANOR - 11G", L"\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u90B8\u3078\u79FB\u52D5 - 11 \u30B4\u30FC\u30EB\u30C9" },
		{ "TRAVEL TO FROSTMERE VILLAGE - 12G", L"\u524D\u5F80\u971C\u6E56\u6751 - 12 \u91D1\u5E01", "TRAVEL TO FROSTMERE VILLAGE - 12G", L"\u30D5\u30ED\u30B9\u30C8\u30E1\u30A2\u6751\u3078\u79FB\u52D5 - 12 \u30B4\u30FC\u30EB\u30C9" },
		{ "TRAVEL TO SUNGLASS OASIS - 15G", L"\u524D\u5F80\u65E5\u73BB\u7EFF\u6D32 - 15 \u91D1\u5E01", "TRAVEL TO SUNGLASS OASIS - 15G", L"\u30B5\u30F3\u30B0\u30E9\u30B9\u30FB\u30AA\u30A2\u30B7\u30B9\u3078\u79FB\u52D5 - 15 \u30B4\u30FC\u30EB\u30C9" },
		{ "NOT ENOUGH GOLD.", L"\u91D1\u5E01\u4E0D\u8DB3\u3002", "NOT ENOUGH GOLD.", L"\u30B4\u30FC\u30EB\u30C9\u304C\u8DB3\u308A\u307E\u305B\u3093\u3002" },
		{ "COMPLETE THE FRONTIER EXPEDITION FIRST.", L"\u8BF7\u5148\u5B8C\u6210\u8FB9\u5883\u8FDC\u5F81\u3002", "COMPLETE THE FRONTIER EXPEDITION FIRST.", L"\u5148\u306B\u8FBA\u5883\u9060\u5F81\u3092\u5B8C\u4E86\u3057\u3066\u304F\u3060\u3055\u3044\u3002" },
		{ "EARN THE DUSKWOOD REGIONAL CHARTER FIRST.", L"\u8BF7\u5148\u53D6\u5F97\u66AE\u6797\u5730\u533A\u7279\u8BB8\u3002", "EARN THE DUSKWOOD REGIONAL CHARTER FIRST.", L"\u5148\u306B\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u5730\u57DF\u7279\u8A31\u3092\u5F97\u3066\u304F\u3060\u3055\u3044\u3002" },
		{ "EARN THE FROSTMERE AURORA CHARTER FIRST.", L"\u8BF7\u5148\u53D6\u5F97\u971C\u6E56\u6781\u5149\u7279\u8BB8\u3002", "EARN THE FROSTMERE AURORA CHARTER FIRST.", L"\u5148\u306B\u30D5\u30ED\u30B9\u30C8\u30E1\u30A2\u6975\u5149\u7279\u8A31\u3092\u5F97\u3066\u304F\u3060\u3055\u3044\u3002" },
		{ "EARN THE SUNGLASS STEPPE SEAL FIRST.", L"\u8BF7\u5148\u53D6\u5F97\u65E5\u73BB\u8349\u539F\u5370\u8BB0\u3002", "EARN THE SUNGLASS STEPPE SEAL FIRST.", L"\u5148\u306B\u30B5\u30F3\u30B0\u30E9\u30B9\u8349\u539F\u306E\u5370\u7AE0\u3092\u5F97\u3066\u304F\u3060\u3055\u3044\u3002" },
		{ "ESCORT ALREADY CONTRACTED", L"\u62A4\u536B\u5951\u7EA6\u5DF2\u5B58\u5728", "ESCORT ALREADY CONTRACTED", L"\u8B77\u885B\u5951\u7D04\u306F\u3059\u3067\u306B\u5B58\u5728\u3057\u307E\u3059" },
		{ "ONLY ONE REGIONAL ESCORT MAY BE ACTIVE.", L"\u540C\u65F6\u53EA\u80FD\u63A5\u53D7\u4E00\u4EFD\u5730\u533A\u62A4\u536B\u5951\u7EA6\u3002", "ONLY ONE REGIONAL ESCORT MAY BE ACTIVE.", L"\u540C\u6642\u306B\u53D7\u6CE8\u3067\u304D\u308B\u5730\u57DF\u8B77\u885B\u5951\u7D04\u306F1\u4EF6\u3060\u3051\u3067\u3059\u3002" },
		{ "NOT ENOUGH GOLD FOR THIS ESCORT CONTRACT.", L"\u8FD9\u4EFD\u62A4\u536B\u5951\u7EA6\u6240\u9700\u91D1\u5E01\u4E0D\u8DB3\u3002", "NOT ENOUGH GOLD FOR THIS ESCORT CONTRACT.", L"\u3053\u306E\u8B77\u885B\u5951\u7D04\u306B\u5FC5\u8981\u306A\u30B4\u30FC\u30EB\u30C9\u304C\u8DB3\u308A\u307E\u305B\u3093\u3002" },
		{ "NO ESCORT COMPANY AVAILABLE", L"\u5F53\u524D\u6CA1\u6709\u53EF\u96C7\u7528\u7684\u62A4\u536B\u961F", "NO ESCORT COMPANY AVAILABLE", L"\u73FE\u5728\u96C7\u7528\u3067\u304D\u308B\u8B77\u885B\u968A\u306F\u3044\u307E\u305B\u3093" },
		{ "WAIT FOR A GUARD OR ADVENTURER COMPANY TO REACH SUNMARKET.", L"\u7B49\u5F85\u5B88\u536B\u961F\u6216\u5192\u9669\u8005\u961F\u4F0D\u62B5\u8FBE\u65E5\u5E02\u3002", "WAIT FOR A GUARD OR ADVENTURER COMPANY TO REACH SUNMARKET.", L"\u885B\u5175\u968A\u304B\u5192\u967A\u8005\u968A\u304C\u30B5\u30F3\u30DE\u30FC\u30B1\u30C3\u30C8\u306B\u5230\u7740\u3059\u308B\u307E\u3067\u5F85\u3063\u3066\u304F\u3060\u3055\u3044\u3002" },

		{ "Greenfall Marches", L"\u7EFF\u843D\u8FB9\u533A", "GREENFALL MARCHES", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u8FBA\u5883" },
		{ "Ironford Reach", L"\u94C1\u7089\u9886", "IRONFORD REACH", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u5730\u65B9" },
		{ "Sunmarket Frontier", L"\u65E5\u5E02\u8FB9\u5883", "SUNMARKET FRONTIER", L"\u30B5\u30F3\u30DE\u30FC\u30B1\u30C3\u30C8\u8FBA\u5883" },
		{ "Old Ruins Wilds", L"\u65E7\u9057\u8FF9\u8352\u91CE", "OLD RUINS WILDS", L"\u65E7\u907A\u8DE1\u8352\u91CE" },
		{ "Ashen Ridge Frontier", L"\u7070\u70EC\u5C71\u810A\u8FB9\u5883", "ASHEN RIDGE FRONTIER", L"\u30A2\u30C3\u30B7\u30E5\u30F3\u30EA\u30C3\u30B8\u8FBA\u5883" },
		{ "Duskwood Expanse", L"\u66AE\u6797\u5E7F\u57DF", "DUSKWOOD EXPANSE", L"\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u5927\u68EE\u6797" },
		{ "Frostmere Basin", L"\u971C\u6E56\u76C6\u5730", "FROSTMERE BASIN", L"\u30D5\u30ED\u30B9\u30C8\u30E1\u30A2\u76C6\u5730" },
		{ "Sunglass Steppe", L"\u65E5\u73BB\u8349\u539F", "SUNGLASS STEPPE", L"\u30B5\u30F3\u30B0\u30E9\u30B9\u8349\u539F" },
		{ "Greenfall Commons", L"\u7EFF\u843D\u81EA\u6CBB\u4F53", "GREENFALL COMMONS", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u81EA\u6CBB\u4F53" },
		{ "Ironford Crown", L"\u94C1\u7089\u738B\u9886", "IRONFORD CROWN", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u738B\u9818" },
		{ "Nine-Tail Caravan League", L"\u4E5D\u5C3E\u5546\u65C5\u540C\u76DF", "NINE-TAIL CARAVAN LEAGUE", L"\u4E5D\u5C3E\u968A\u5546\u540C\u76DF" },
		{ "Old Ruins Free Wilds", L"\u65E7\u9057\u8FF9\u65E0\u4E3B\u8352\u91CE", "OLD RUINS FREE WILDS", L"\u65E7\u907A\u8DE1\u7121\u4E3B\u8352\u91CE" },
		{ "Ashen Frontier Compact", L"\u7070\u70EC\u8FB9\u5883\u516C\u7EA6", "ASHEN FRONTIER COMPACT", L"\u30A2\u30C3\u30B7\u30E5\u30F3\u8FBA\u5883\u5354\u5B9A" },
		{ "Duskwood Circle", L"\u66AE\u6797\u79CD\u65CF\u8BAE\u4F1A", "DUSKWOOD CIRCLE", L"\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u7A2E\u65CF\u8A55\u8B70\u4F1A" },
		{ "Frostmere Shield Holds", L"\u971C\u6E56\u76FE\u5821\u8054\u76DF", "FROSTMERE SHIELD HOLDS", L"\u30D5\u30ED\u30B9\u30C8\u30E1\u30A2\u76FE\u7826\u540C\u76DF" },
		{ "Sunglass Oasis Council", L"\u65E5\u73BB\u7EFF\u6D32\u8BAE\u4F1A", "SUNGLASS OASIS COUNCIL", L"\u30B5\u30F3\u30B0\u30E9\u30B9\u30AA\u30A2\u30B7\u30B9\u8A55\u8B70\u4F1A" },
		{ "Asterfall Kingdom", L"\u661F\u843D\u738B\u56FD", "ASTERFALL KINGDOM", L"\u30A2\u30B9\u30BF\u30FC\u30D5\u30A9\u30FC\u30EB\u738B\u56FD" },
		{ "Moonpine Confederated Crown", L"\u6708\u677E\u8054\u5408\u738B\u51A0", "MOONPINE CONFEDERATED CROWN", L"\u6708\u677E\u9023\u5408\u738B\u51A0" },
		{ "Solkara Caravan Crown", L"\u7D22\u5C14\u5361\u62C9\u5546\u65C5\u738B\u51A0", "SOLKARA CARAVAN CROWN", L"\u30BD\u30EB\u30AB\u30E9\u968A\u5546\u738B\u51A0" },
		{ "Ashen Covenant", L"\u7070\u70EC\u8A93\u7EA6\u9886", "ASHEN COVENANT", L"\u7070\u71FC\u306E\u8A93\u7D04\u9818" },
		{ "River-crown fealty and chartered frontier commons", L"\u6CB3\u8C37\u738B\u6743\u5C01\u81E3\u5236\u4E0E\u8FB9\u5730\u7279\u8BB8\u81EA\u6CBB", "RIVER-CROWN FEALTY AND CHARTERED FRONTIER COMMONS", L"\u6CB3\u8C37\u738B\u6A29\u306E\u5C01\u81E3\u5236\u3068\u8FBA\u5883\u7279\u8A31\u81EA\u6CBB" },
		{ "Humans, halflings and settled beastfolk", L"\u4EBA\u7C7B\u3001\u534A\u8EAB\u4EBA\u4E0E\u5B9A\u5C45\u517D\u4EBA", "HUMANS, HALFLINGS AND SETTLED BEASTFOLK", L"\u4EBA\u9593\u3001\u30CF\u30FC\u30D5\u30EA\u30F3\u30B0\u3001\u5B9A\u4F4F\u7363\u4EBA" },
		{ "Temperate river valleys, iron hills and old imperial roads", L"\u6E29\u5E26\u6CB3\u8C37\u3001\u94C1\u77FF\u5C71\u5730\u4E0E\u65E7\u5E1D\u56FD\u9053\u8DEF", "TEMPERATE RIVER VALLEYS, IRON HILLS AND OLD IMPERIAL ROADS", L"\u6E29\u6696\u306A\u6CB3\u8C37\u3001\u9244\u5C71\u3001\u65E7\u5E1D\u56FD\u8857\u9053" },
		{ "Oath councils, shield holds and seasonal clan assemblies", L"\u8A93\u7EA6\u8BAE\u4F1A\u3001\u76FE\u5821\u4E0E\u5B63\u8282\u6C0F\u65CF\u5927\u4F1A", "OATH COUNCILS, SHIELD HOLDS AND SEASONAL CLAN ASSEMBLIES", L"\u8A93\u7D04\u8A55\u8B70\u4F1A\u3001\u76FE\u7826\u3001\u5B63\u7BC0\u6C0F\u65CF\u4F1A\u8B70" },
		{ "Beastfolk, humans and frost spirits", L"\u517D\u4EBA\u3001\u4EBA\u7C7B\u4E0E\u971C\u7075", "BEASTFOLK, HUMANS AND FROST SPIRITS", L"\u7363\u4EBA\u3001\u4EBA\u9593\u3001\u971C\u306E\u7CBE\u970A" },
		{ "Ancient forests, spirit lakes and aurora highlands", L"\u53E4\u8001\u68EE\u6797\u3001\u7075\u6E56\u4E0E\u6781\u5149\u9AD8\u5730", "ANCIENT FORESTS, SPIRIT LAKES AND AURORA HIGHLANDS", L"\u53E4\u4EE3\u6A39\u6D77\u3001\u970A\u6E56\u3001\u6975\u5149\u9AD8\u539F" },
		{ "Oasis councils, caravan law and contract citizenship", L"\u7EFF\u6D32\u8BAE\u4F1A\u3001\u5546\u65C5\u6CD5\u4E0E\u5951\u7EA6\u516C\u6C11\u5236", "OASIS COUNCILS, CARAVAN LAW AND CONTRACT CITIZENSHIP", L"\u30AA\u30A2\u30B7\u30B9\u8A55\u8B70\u4F1A\u3001\u968A\u5546\u6CD5\u3001\u5951\u7D04\u5E02\u6C11\u5236" },
		{ "Humans, foxfolk, lizardfolk and desert clans", L"\u4EBA\u7C7B\u3001\u72D0\u4EBA\u3001\u8725\u8734\u4EBA\u4E0E\u6C99\u6F20\u6C0F\u65CF", "HUMANS, FOXFOLK, LIZARDFOLK AND DESERT CLANS", L"\u4EBA\u9593\u3001\u72D0\u4EBA\u3001\u8725\u8734\u4EBA\u3001\u7802\u6F20\u8AF8\u65CF" },
		{ "Sun-glass steppe, salt roads and prism oases", L"\u65E5\u73BB\u8349\u539F\u3001\u76D0\u9053\u4E0E\u68F1\u955C\u7EFF\u6D32", "SUN-GLASS STEPPE, SALT ROADS AND PRISM OASES", L"\u65E5\u73BB\u8349\u539F\u3001\u5869\u306E\u8857\u9053\u3001\u30D7\u30EA\u30BA\u30E0\u30AA\u30A2\u30B7\u30B9" },
		{ "Sworn clan autonomy under a negotiated demon war-crown", L"\u534F\u5546\u9B54\u738B\u6218\u51A0\u4E0B\u7684\u8A93\u7EA6\u90E8\u65CF\u81EA\u6CBB", "SWORN CLAN AUTONOMY UNDER A NEGOTIATED DEMON WAR-CROWN", L"\u5354\u8B70\u3055\u308C\u305F\u9B54\u738B\u6226\u51A0\u4E0B\u306E\u8A93\u7D04\u6C0F\u65CF\u81EA\u6CBB" },
		{ "Demons, goblins, orcs and frontier humans", L"\u9B54\u65CF\u3001\u54E5\u5E03\u6797\u3001\u517D\u4EBA\u4E0E\u8FB9\u5730\u4EBA\u7C7B", "DEMONS, GOBLINS, ORCS AND FRONTIER HUMANS", L"\u9B54\u65CF\u3001\u30B4\u30D6\u30EA\u30F3\u3001\u30AA\u30FC\u30AF\u3001\u8FBA\u5883\u4EBA" },
		{ "Volcanic ridges, monster nesting grounds and contested passes", L"\u706B\u5C71\u5C71\u810A\u3001\u9B54\u7269\u6816\u5730\u4E0E\u4E89\u593A\u4E2D\u7684\u9698\u53E3", "VOLCANIC RIDGES, MONSTER NESTING GROUNDS AND CONTESTED PASSES", L"\u706B\u5C71\u5C71\u8108\u3001\u9B54\u7269\u55B6\u5DE3\u5730\u3001\u4E89\u596A\u4E2D\u306E\u5CE0" },
		{ "Crowned Realm", L"\u738B\u51A0\u56FD\u5BB6", "CROWNED REALM", L"\u738B\u51A0\u56FD\u5BB6" },
		{ "Demon Sovereignty", L"\u9B54\u738B\u4E3B\u6743\u52BF\u529B", "DEMON SOVEREIGNTY", L"\u9B54\u738B\u4E3B\u6A29\u52E2\u529B" },
		{ "Grain, ironwork, chartered workshops and river tolls", L"\u7CAE\u98DF\u3001\u94C1\u5668\u3001\u7279\u8BB8\u5DE5\u574A\u4E0E\u6CB3\u9053\u7A0E", "GRAIN, IRONWORK, CHARTERED WORKSHOPS AND RIVER TOLLS", L"\u7A40\u7269\u3001\u9244\u5DE5\u3001\u52C5\u8A31\u5DE5\u623F\u3001\u6CB3\u5DDD\u901A\u884C\u7A0E" },
		{ "Levy shieldwalls, crown wardens and guild auxiliaries", L"\u5F81\u53EC\u76FE\u5899\u3001\u738B\u51A0\u5B88\u536B\u4E0E\u516C\u4F1A\u8F85\u5175", "LEVY SHIELDWALLS, CROWN WARDENS AND GUILD AUXILIARIES", L"\u5FB4\u52DF\u76FE\u5175\u3001\u738B\u51A0\u5B88\u5099\u968A\u3001\u30AE\u30EB\u30C9\u88DC\u52A9\u5175" },
		{ "Secure old roads and frontier charters without losing local loyalty", L"\u7EF4\u62A4\u65E7\u9053\u548C\u8FB9\u5730\u7279\u8BB8\uFF0C\u540C\u65F6\u907F\u514D\u5931\u53BB\u5730\u65B9\u5FE0\u8BDA", "SECURE OLD ROADS AND FRONTIER CHARTERS WITHOUT LOSING LOCAL LOYALTY", L"\u5730\u65B9\u306E\u5FE0\u8AA0\u3092\u5931\u308F\u305A\u65E7\u8857\u9053\u3068\u8FBA\u5883\u7279\u8A31\u3092\u5B88\u308B" },
		{ "Spirit salt, timber, cold-water fisheries and wardcraft", L"\u7075\u76D0\u3001\u6728\u6750\u3001\u51B7\u6C34\u6E14\u4E1A\u4E0E\u7ED3\u754C\u5DE5\u827A", "SPIRIT SALT, TIMBER, COLD-WATER FISHERIES AND WARDCRAFT", L"\u970A\u5869\u3001\u6728\u6750\u3001\u51B7\u6C34\u6F01\u696D\u3001\u7D50\u754C\u5DE5\u82B8" },
		{ "Clan warbands, shield-hold wardens and spirit scouts", L"\u6C0F\u65CF\u6218\u56E2\u3001\u76FE\u5821\u5B88\u536B\u4E0E\u7CBE\u7075\u65A5\u5019", "CLAN WARBANDS, SHIELD-HOLD WARDENS AND SPIRIT SCOUTS", L"\u6C0F\u65CF\u6226\u56E3\u3001\u76FE\u7826\u5B88\u5099\u968A\u3001\u7CBE\u970A\u5075\u5BDF\u5175" },
		{ "Protect spirit waters and seasonal migrations from settled expansion", L"\u4FDD\u62A4\u7075\u6027\u6C34\u57DF\u4E0E\u5B63\u8282\u8FC1\u5F99\uFF0C\u62B5\u5FA1\u5B9A\u5C45\u6269\u5F20", "PROTECT SPIRIT WATERS AND SEASONAL MIGRATIONS FROM SETTLED EXPANSION", L"\u970A\u6C34\u57DF\u3068\u5B63\u7BC0\u79FB\u52D5\u3092\u5B9A\u4F4F\u5730\u62E1\u5927\u304B\u3089\u5B88\u308B" },
		{ "Caravan finance, salt, prism glass, dyes and oasis farming", L"\u5546\u961F\u91D1\u878D\u3001\u76D0\u3001\u68F1\u955C\u73BB\u7483\u3001\u67D3\u6599\u4E0E\u7EFF\u6D32\u519C\u4E1A", "CARAVAN FINANCE, SALT, PRISM GLASS, DYES AND OASIS FARMING", L"\u968A\u5546\u91D1\u878D\u3001\u5869\u3001\u30D7\u30EA\u30BA\u30E0\u30AC\u30E9\u30B9\u3001\u67D3\u6599\u3001\u30AA\u30A2\u30B7\u30B9\u8FB2\u696D" },
		{ "Contract lancers, caravan guards and oasis militia", L"\u5951\u7EA6\u9A91\u5175\u3001\u5546\u961F\u62A4\u536B\u4E0E\u7EFF\u6D32\u6C11\u5175", "CONTRACT LANCERS, CARAVAN GUARDS AND OASIS MILITIA", L"\u5951\u7D04\u69CD\u9A0E\u5175\u3001\u968A\u5546\u8B77\u885B\u3001\u30AA\u30A2\u30B7\u30B9\u6C11\u5175" },
		{ "Keep cross-border trade open while preventing any single route monopoly", L"\u7EF4\u6301\u8DE8\u5883\u8D38\u6613\u5F00\u653E\uFF0C\u9632\u6B62\u4EFB\u4F55\u5355\u4E00\u5546\u8DEF\u5F62\u6210\u5784\u65AD", "KEEP CROSS-BORDER TRADE OPEN WHILE PREVENTING ANY SINGLE ROUTE MONOPOLY", L"\u8D8A\u5883\u8CBF\u6613\u3092\u958B\u304D\u3001\u5358\u4E00\u5546\u8DEF\u306E\u72EC\u5360\u3092\u9632\u3050" },
		{ "Volcanic ore, monster husbandry, alchemical reagents and pass tolls", L"\u706B\u5C71\u77FF\u77F3\u3001\u9B54\u7269\u9972\u80B2\u3001\u70BC\u91D1\u8BD5\u5242\u4E0E\u9698\u53E3\u7A0E", "VOLCANIC ORE, MONSTER HUSBANDRY, ALCHEMICAL REAGENTS AND PASS TOLLS", L"\u706B\u5C71\u9271\u77F3\u3001\u9B54\u7269\u98FC\u80B2\u3001\u932C\u91D1\u8A66\u85AC\u3001\u5CE0\u901A\u884C\u7A0E" },
		{ "Sworn clan hosts, monster riders and volcanic pass wardens", L"\u8A93\u7EA6\u6C0F\u65CF\u519B\u3001\u9B54\u7269\u9A91\u624B\u4E0E\u706B\u5C71\u9698\u53E3\u5B88\u536B", "SWORN CLAN HOSTS, MONSTER RIDERS AND VOLCANIC PASS WARDENS", L"\u8A93\u7D04\u6C0F\u65CF\u8ECD\u3001\u9B54\u7269\u9A0E\u5175\u3001\u706B\u5C71\u5CE0\u5B88\u5099\u968A" },
		{ "Win lawful recognition and trade while containing feral nests and resisting crusades", L"\u4E89\u53D6\u6CD5\u5F8B\u627F\u8BA4\u4E0E\u8D38\u6613\uFF0C\u540C\u65F6\u63A7\u5236\u5931\u63A7\u5DE2\u7A74\u5E76\u62B5\u5FA1\u8BA8\u4F10", "WIN LAWFUL RECOGNITION AND TRADE WHILE CONTAINING FERAL NESTS AND RESISTING CRUSADES", L"\u6CD5\u7684\u627F\u8A8D\u3068\u8CBF\u6613\u3092\u7372\u5F97\u3057\u3001\u91CE\u751F\u5316\u3057\u305F\u5DE3\u3092\u6291\u3048\u8A0E\u4F10\u306B\u62B5\u6297\u3059\u308B" },
		{ "Chartered Trade Compact", L"\u7279\u8BB8\u8D38\u6613\u534F\u5B9A", "CHARTERED TRADE COMPACT", L"\u52C5\u8A31\u8CBF\u6613\u5354\u5B9A" },
		{ "Old-road toll sharing and protected caravan passage", L"\u65E7\u9053\u5173\u7A0E\u5206\u6210\u4E0E\u5546\u961F\u901A\u884C\u4FDD\u62A4", "OLD-ROAD TOLL SHARING AND PROTECTED CARAVAN PASSAGE", L"\u65E7\u8857\u9053\u306E\u901A\u884C\u7A0E\u5206\u914D\u3068\u968A\u5546\u306E\u4FDD\u8B77\u901A\u884C" },
		{ "Competing charter houses seek exclusive control of frontier depots", L"\u7279\u8BB8\u5546\u793E\u4E89\u593A\u8FB9\u5883\u8D27\u6808\u7684\u72EC\u5360\u6743", "COMPETING CHARTER HOUSES SEEK EXCLUSIVE CONTROL OF FRONTIER DEPOTS", L"\u52C5\u8A31\u5546\u4F1A\u304C\u8FBA\u5883\u5009\u5EAB\u306E\u72EC\u5360\u6A29\u3092\u4E89\u3046" },
		{ "Seasonal Exchange", L"\u5B63\u8282\u4EA4\u6362\u534F\u5B9A", "SEASONAL EXCHANGE", L"\u5B63\u7BC0\u4EA4\u6613\u5354\u5B9A" },
		{ "Spirit salt and cold-water goods for grain, glass and caravan credit", L"\u7075\u76D0\u4E0E\u51B7\u6C34\u7269\u4EA7\u6362\u53D6\u7CAE\u98DF\u3001\u73BB\u7483\u548C\u5546\u961F\u4FE1\u8D37", "SPIRIT SALT AND COLD-WATER GOODS FOR GRAIN, GLASS AND CARAVAN CREDIT", L"\u970A\u5869\u3068\u51B7\u6C34\u7523\u54C1\u3092\u7A40\u7269\u3001\u30AC\u30E9\u30B9\u3001\u968A\u5546\u4FE1\u7528\u3068\u4EA4\u63DB" },
		{ "Oasis contracts conflict with clan limits on migration-season traffic", L"\u7EFF\u6D32\u5951\u7EA6\u4E0E\u6C0F\u65CF\u8FC1\u5F99\u5B63\u4EA4\u901A\u9650\u5236\u51B2\u7A81", "OASIS CONTRACTS CONFLICT WITH CLAN LIMITS ON MIGRATION-SEASON TRAFFIC", L"\u30AA\u30A2\u30B7\u30B9\u5951\u7D04\u304C\u6C0F\u65CF\u306E\u79FB\u52D5\u671F\u4EA4\u901A\u5236\u9650\u3068\u885D\u7A81" },
		{ "Uneasy Border Oath", L"\u8106\u5F31\u8FB9\u5883\u8A93\u7EA6", "UNEASY BORDER OATH", L"\u4E0D\u5B89\u5B9A\u306A\u56FD\u5883\u8A93\u7D04" },
		{ "Joint containment of feral nests near spirit waters", L"\u8054\u5408\u904F\u5236\u7075\u6C34\u9644\u8FD1\u7684\u5931\u63A7\u5DE2\u7A74", "JOINT CONTAINMENT OF FERAL NESTS NEAR SPIRIT WATERS", L"\u970A\u6C34\u57DF\u4ED8\u8FD1\u306E\u91CE\u751F\u5316\u3057\u305F\u5DE3\u3092\u5171\u540C\u5C01\u3058\u8FBC\u3081" },
		{ "Monster grazing and volcanic mining threaten sacred migration grounds", L"\u9B54\u7269\u653E\u7267\u4E0E\u706B\u5C71\u91C7\u77FF\u5A01\u80C1\u795E\u5723\u8FC1\u5F99\u5730", "MONSTER GRAZING AND VOLCANIC MINING THREATEN SACRED MIGRATION GROUNDS", L"\u9B54\u7269\u653E\u7267\u3068\u706B\u5C71\u63A1\u6398\u304C\u8056\u306A\u308B\u79FB\u52D5\u5730\u3092\u8105\u304B\u3059" },
		{ "Recognized Pass Accord", L"\u9698\u53E3\u627F\u8BA4\u534F\u5B9A", "RECOGNIZED PASS ACCORD", L"\u5CE0\u627F\u8A8D\u5354\u5B9A" },
		{ "Legal monster goods and protected transit through volcanic passes", L"\u9B54\u7269\u5546\u54C1\u5408\u6CD5\u8D38\u6613\u4E0E\u706B\u5C71\u9698\u53E3\u4FDD\u62A4\u901A\u884C", "LEGAL MONSTER GOODS AND PROTECTED TRANSIT THROUGH VOLCANIC PASSES", L"\u9B54\u7269\u7523\u54C1\u306E\u5408\u6CD5\u4EA4\u6613\u3068\u706B\u5C71\u5CE0\u306E\u4FDD\u8B77\u901A\u884C" },
		{ "Oasis councils dispute tribute rates and responsibility for uncontrolled nests", L"\u7EFF\u6D32\u8BAE\u4F1A\u5BF9\u8D21\u91D1\u7A0E\u7387\u4E0E\u5931\u63A7\u5DE2\u7A74\u8D23\u4EFB\u5B58\u5728\u4E89\u8BAE", "OASIS COUNCILS DISPUTE TRIBUTE RATES AND RESPONSIBILITY FOR UNCONTROLLED NESTS", L"\u30AA\u30A2\u30B7\u30B9\u8A55\u8B70\u4F1A\u304C\u8CA2\u7D0D\u7387\u3068\u66B4\u8D70\u5DE3\u306E\u8CAC\u4EFB\u3092\u4E89\u3046" },
		{ "Guarded Frontier", L"\u6212\u5907\u8FB9\u5883", "GUARDED FRONTIER", L"\u8B66\u6212\u56FD\u5883" },
		{ "Limited ward-stone access and winter relief convoys", L"\u6709\u9650\u7ED3\u754C\u77F3\u4F7F\u7528\u6743\u4E0E\u51AC\u5B63\u6551\u63F4\u8FD0\u8F93", "LIMITED WARD-STONE ACCESS AND WINTER RELIEF CONVOYS", L"\u7D50\u754C\u77F3\u306E\u9650\u5B9A\u5229\u7528\u3068\u51AC\u5B63\u6551\u63F4\u8F38\u9001" },
		{ "Crown settlement charters press against spirit waters and seasonal migration", L"\u738B\u56FD\u5B9A\u5C45\u7279\u8BB8\u4FB5\u5165\u7075\u6C34\u4E0E\u5B63\u8282\u8FC1\u5F99\u8DEF\u7EBF", "CROWN SETTLEMENT CHARTERS PRESS AGAINST SPIRIT WATERS AND SEASONAL MIGRATION", L"\u738B\u56FD\u306E\u5165\u690D\u52C5\u8A31\u304C\u970A\u6C34\u57DF\u3068\u5B63\u7BC0\u79FB\u52D5\u8DEF\u3092\u5727\u8FEB" },
		{ "Recognition Truce", L"\u627F\u8BA4\u505C\u6218\u534F\u8BAE", "RECOGNITION TRUCE", L"\u627F\u8A8D\u4F11\u6226\u5354\u5B9A" },
		{ "Controlled ore trade and coordinated suppression of feral warbands", L"\u53D7\u63A7\u77FF\u77F3\u8D38\u6613\u4E0E\u8054\u5408\u6E05\u527F\u5931\u63A7\u6218\u5E2E", "CONTROLLED ORE TRADE AND COORDINATED SUPPRESSION OF FERAL WARBANDS", L"\u7D71\u5236\u9271\u77F3\u4EA4\u6613\u3068\u91CE\u751F\u5316\u6226\u56E3\u306E\u5171\u540C\u6383\u8A0E" },
		{ "Crusader pressure and disputed pass tolls threaten the negotiated truce", L"\u8BA8\u4F10\u6D3E\u538B\u529B\u4E0E\u9698\u53E3\u7A0E\u4E89\u7AEF\u5A01\u80C1\u534F\u5546\u505C\u6218", "CRUSADER PRESSURE AND DISPUTED PASS TOLLS THREATEN THE NEGOTIATED TRUCE", L"\u8A0E\u4F10\u6D3E\u306E\u5727\u529B\u3068\u5CE0\u7A0E\u4E89\u8B70\u304C\u4F11\u6226\u3092\u8105\u304B\u3059" },
		{ "REGIONS", L"\u5730\u533A", "REGIONS", L"\u5730\u57DF" },
		{ "SITES", L"\u5730\u70B9", "SITES", L"\u62E0\u70B9" },
		{ "TRAFFIC", L"\u6D3B\u52A8\u961F\u4F0D", "TRAFFIC", L"\u6D3B\u52D5\u90E8\u968A" },
		{ "HOSTILES", L"\u654C\u5BF9\u538B\u529B", "HOSTILES", L"\u6575\u5BFE\u5727\u529B" },

		{ "Frontier Village", L"\u8FB9\u5883\u6751\u9547", "FRONTIER VILLAGE", L"\u8FBA\u5883\u306E\u6751" },
		{ "Regional Town", L"\u5730\u533A\u57CE\u9547", "REGIONAL TOWN", L"\u5730\u57DF\u90FD\u5E02" },
		{ "Safe Gate", L"\u5B89\u5168\u5173\u53E3", "SAFE GATE", L"\u5B89\u5168\u306A\u95A2\u6240" },
		{ "Forest Edge", L"\u68EE\u6797\u8FB9\u7F18", "FOREST EDGE", L"\u68EE\u6797\u5916\u7E01" },
		{ "Adventure Site", L"\u63A2\u7D22\u5730\u70B9", "ADVENTURE SITE", L"\u63A2\u7D22\u5730\u70B9" },
		{ "Combat Arena", L"\u6218\u6597\u7ADE\u6280\u573A", "COMBAT ARENA", L"\u6226\u95D8\u7AF6\u6280\u5834" },
		{ "Hostile Camp", L"\u654C\u5BF9\u8425\u5730", "HOSTILE CAMP", L"\u6575\u5BFE\u91CE\u55B6\u5730" },
		{ "Hideout", L"\u85CF\u8EAB\u5904", "HIDEOUT", L"\u96A0\u308C\u5BB6" },
		{ "Resource Point", L"\u8D44\u6E90\u70B9", "RESOURCE POINT", L"\u8CC7\u6E90\u5730\u70B9" },
		{ "Rest Point", L"\u4F11\u6574\u70B9", "REST POINT", L"\u4F11\u606F\u5730\u70B9" },
		{ "Road Point", L"\u9053\u8DEF\u8282\u70B9", "ROAD POINT", L"\u8857\u9053\u5730\u70B9" },

		{ "GreenfallVillage", L"\u7EFF\u843D\u9547", "GREENFALL", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB" },
		{ "Snowfall", L"雪落镇", "SNOWFALL", L"スノーフォール" },
		{ "Snowfall Town", L"雪落镇", "SNOWFALL TOWN", L"スノーフォールの町" },
		{ "Snowfall Foothills", L"雪落山麓", "SNOWFALL FOOTHILLS", L"スノーフォール山麓" },
		{ "Road_Sunmarket_Snowfall", L"日市至雪落镇支路", "SUNMARKET–SNOWFALL ROAD", L"サンマーケット・スノーフォール街道" },
		{ "Enter Snowfall", L"进入雪落镇", "ENTER SNOWFALL", L"スノーフォールへ入る" },
		{ "Return to Overworld from Snowfall", L"离开雪落镇，返回大地图", "LEAVE SNOWFALL", L"スノーフォールを出る" },
		{ "IronfordMajorTown", L"\u94C1\u7089\u57CE", "IRONFORD", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9" },
		{ "GreenfallGate", L"\u7EFF\u843D\u9547\u5173\u53E3", "GREENFALL GATE", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u9580" },
		{ "IronfordGate", L"\u94C1\u7089\u57CE\u5173\u53E3", "IRONFORD GATE", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u9580" },
		{ "SunmarketTradeStop", L"\u65E5\u5E02\u5546\u7AD9", "SUNMARKET TRADE STOP", L"\u30B5\u30F3\u30DE\u30FC\u30B1\u30C3\u30C8\u4EA4\u6613\u6240" },
		{ "Road_Greenfall_Ironford_Mid", L"\u7EFF\u843D-\u94C1\u7089\u9A7F\u8DEF", "GREENFALL-IRONFORD ROAD", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB-\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u8857\u9053" },
		{ "RoadAmbushPoint", L"\u4F0F\u51FB\u8DEF\u6BB5", "AMBUSH ROAD", L"\u5F85\u3061\u4F0F\u305B\u5730\u70B9" },
		{ "GoblinCamp01", L"\u54E5\u5E03\u6797\u8425\u5730", "GOBLIN CAMP", L"\u30B4\u30D6\u30EA\u30F3\u91CE\u55B6\u5730" },
		{ "ForestOuter", L"\u91CE\u6797\u5916\u7F18", "WILD FOREST EDGE", L"\u91CE\u68EE\u5916\u7E01" },
		{ "OldRuinsEntrance", L"\u65E7\u9057\u8FF9\u5165\u53E3", "OLD RUINS ENTRANCE", L"\u65E7\u907A\u8DE1\u5165\u53E3" },
		{ "GreenfallCombatArena", L"\u7EFF\u843D\u9547\u7ADE\u6280\u573A", "GREENFALL COMBAT ARENA", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u7AF6\u6280\u5834" },
		{ "MoonwellLeySpring", L"\u6708\u4E95\u7075\u6CC9", "MOONWELL LEY SPRING", L"\u30E0\u30FC\u30F3\u30A6\u30A7\u30EB\u970A\u6CC9" },
		{ "WindbreakPass", L"\u98CE\u969C\u9698\u53E3", "WINDBREAK PASS", L"\u30A6\u30A3\u30F3\u30C9\u30D6\u30EC\u30A4\u30AF\u5CE0" },
		{ "AshenRidgeExpeditionCamp", L"\u7070\u70EC\u5C71\u810A\u8FDC\u5F81\u8425\u5730", "ASHEN RIDGE EXPEDITION CAMP", L"\u30A2\u30C3\u30B7\u30E5\u30F3\u30EA\u30C3\u30B8\u9060\u5F81\u91CE\u55B6\u5730" },
		{ "RidgePilgrimCrossing", L"\u5C71\u810A\u671D\u5723\u8005\u9A7F\u7AD9", "RIDGE PILGRIM CROSSING", L"\u5C71\u7A1C\u5DE1\u793C\u8005\u306E\u4F11\u606F\u6240" },
		{ "AshenJackalFort", L"\u7070\u70EC\u8C7A\u72FC\u5821", "ASHEN JACKAL FORT", L"\u30A2\u30C3\u30B7\u30E5\u30B8\u30E3\u30C3\u30AB\u30EB\u7826" },
		{ "MoonwellChimeraNest", L"\u6708\u4E95\u5947\u7F8E\u62C9\u5DE2\u7A74", "MOONWELL CHIMERA NEST", L"\u30E0\u30FC\u30F3\u30A6\u30A7\u30EB\u30AD\u30E1\u30E9\u306E\u5DE3" },
		{ "RedcapGatehold", L"\u8D64\u5E3D\u5173\u585E", "REDCAP GATEHOLD", L"\u30EC\u30C3\u30C9\u30AD\u30E3\u30C3\u30D7\u95A2\u7826" },
		{ "DuskwoodDeepForest", L"\u66AE\u6797\u6DF1\u5904", "DUSKWOOD DEEP FOREST", L"\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u6DF1\u6797" },
		{ "DuskwoodLanternGate", L"\u66AE\u6797\u63D0\u706F\u5173", "DUSKWOOD LANTERN GATE", L"\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u706F\u9580" },
		{ "DuskwoodBeastfolkInn", L"\u66AE\u6797\u517D\u4EBA\u65C5\u5E97", "DUSKWOOD BEASTFOLK INN", L"\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u7363\u4EBA\u5BBF" },
		{ "DuskwoodAncientWardstone", L"\u66AE\u6797\u53E4\u4EE3\u7ED3\u754C\u77F3", "DUSKWOOD ANCIENT WARDSTONE", L"\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u53E4\u4EE3\u7D50\u754C\u77F3" },
		{ "DuskwoodLuminescentGrotto", L"\u66AE\u6797\u83CC\u5149\u6D1E\u7A9F", "DUSKWOOD LUMINESCENT GROTTO", L"\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u83CC\u5149\u6D1E\u7A9F" },
		{ "DuskwoodPoacherShrine", L"\u66AE\u6797\u5077\u730E\u8005\u796D\u575B", "DUSKWOOD POACHER SHRINE", L"\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u5BC6\u731F\u8005\u306E\u796D\u58C7" },
		{ "DuskwoodThornLordManor", L"\u66AE\u6797\u8346\u68D8\u9886\u4E3B\u5E84\u56ED", "DUSKWOOD THORN LORD MANOR", L"\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u834A\u68D8\u9818\u4E3B\u9928" },
		{ "FrostmereFishingVillage", L"\u971C\u6E56\u6E14\u6751", "FROSTMERE FISHING VILLAGE", L"\u30D5\u30ED\u30B9\u30C8\u30E1\u30A2\u6F01\u6751" },
		{ "FrostmereSpiritSaltReeds", L"\u971C\u6E56\u7075\u76D0\u82A6\u82C7\u5730", "FROSTMERE SPIRIT-SALT REEDS", L"\u30D5\u30ED\u30B9\u30C8\u30E1\u30A2\u970A\u5869\u8466\u539F" },
		{ "FrostmereAuroraShrine", L"\u971C\u6E56\u6781\u5149\u795E\u793E", "FROSTMERE AURORA SHRINE", L"\u30D5\u30ED\u30B9\u30C8\u30E1\u30A2\u6975\u5149\u795E\u793E" },
		{ "FrostmereDrownedBellCrypt", L"\u971C\u6E56\u6C89\u949F\u51B0\u5893", "FROSTMERE DROWNED BELL CRYPT", L"\u30D5\u30ED\u30B9\u30C8\u30E1\u30A2\u6C88\u9418\u6C37\u5893" },
		{ "FrostmereWhitePineWatch", L"\u971C\u6E56\u767D\u677E\u54E8\u6240", "FROSTMERE WHITE PINE WATCH", L"\u30D5\u30ED\u30B9\u30C8\u30E1\u30A2\u767D\u677E\u76E3\u8996\u6240" },
		{ "FrostmereSteamFoxSpring", L"\u971C\u6E56\u84B8\u6C7D\u72D0\u6E29\u6CC9", "FROSTMERE STEAM FOX SPRING", L"\u30D5\u30ED\u30B9\u30C8\u30E1\u30A2\u84B8\u6C17\u72D0\u6E29\u6CC9" },
		{ "SunglassScaleSageOasis", L"\u65E5\u73BB\u9CDE\u8D24\u7EFF\u6D32", "SUNGLASS SCALE-SAGE OASIS", L"\u30B5\u30F3\u30B0\u30E9\u30B9\u9C57\u8CE2\u8005\u306E\u30AA\u30A2\u30B7\u30B9" },
		{ "SunglassNineTailCaravanserai", L"\u65E5\u73BB\u4E5D\u5C3E\u5546\u961F\u9A7F\u7AD9", "SUNGLASS NINE-TAIL CARAVANSERAI", L"\u30B5\u30F3\u30B0\u30E9\u30B9\u4E5D\u5C3E\u968A\u5546\u5BBF" },
		{ "SunglassPrismObelisk", L"\u65E5\u73BB\u68F1\u955C\u65B9\u5C16\u7891", "SUNGLASS PRISM OBELISK", L"\u30B5\u30F3\u30B0\u30E9\u30B9\u30D7\u30EA\u30BA\u30E0\u7891" },
		{ "SunglassSunshardDunes", L"\u65E5\u73BB\u65E5\u6676\u6C99\u4E18", "SUNGLASS SUNSHARD DUNES", L"\u30B5\u30F3\u30B0\u30E9\u30B9\u967D\u6676\u7802\u4E18" },
		{ "SunglassGlassLabyrinth", L"\u65E5\u73BB\u73BB\u7483\u8FF7\u5BAB", "SUNGLASS GLASS LABYRINTH", L"\u30B5\u30F3\u30B0\u30E9\u30B9\u73BB\u7483\u8FF7\u5BAE" },
		{ "SunglassOasisCouncil", L"\u65E5\u73BB\u7EFF\u6D32\u8BAE\u4F1A", "SUNGLASS OASIS COUNCIL", L"\u30B5\u30F3\u30B0\u30E9\u30B9\u30AA\u30A2\u30B7\u30B9\u8A55\u8B70\u4F1A" },
		{ "SunglassRedScorpionCamp", L"\u65E5\u73BB\u8D64\u874E\u8425\u5730", "SUNGLASS RED SCORPION CAMP", L"\u30B5\u30F3\u30B0\u30E9\u30B9\u8D64\u880D\u91CE\u55B6\u5730" },

		{ "Village Trader", L"\u6751\u9547\u5546\u4EBA", "VILLAGE TRADER", L"\u6751\u306E\u5546\u4EBA" },
		{ "Merchant Caravan", L"\u5546\u961F", "MERCHANT CARAVAN", L"\u968A\u5546" },
		{ "Traveler Group", L"\u65C5\u4EBA\u961F\u4F0D", "TRAVELER GROUP", L"\u65C5\u4EBA\u4E00\u884C" },
		{ "Adventurer Party", L"\u5192\u9669\u8005\u5C0F\u961F", "ADVENTURER PARTY", L"\u5192\u967A\u8005\u30D1\u30FC\u30C6\u30A3" },
		{ "Guard Patrol", L"\u5B88\u536B\u5DE1\u903B\u961F", "GUARD PATROL", L"\u885B\u5175\u5DE1\u56DE\u968A" },
		{ "Reinforced Guard", L"\u5B88\u536B\u589E\u63F4\u961F", "REINFORCED GUARD", L"\u885B\u5175\u5897\u63F4\u968A" },
		{ "Guard Company", L"\u57CE\u9632\u4E2D\u961F", "GUARD COMPANY", L"\u5B88\u5099\u4E2D\u968A" },
		{ "Goblin Raiders", L"\u54E5\u5E03\u6797\u63A0\u593A\u961F", "GOBLIN RAIDERS", L"\u30B4\u30D6\u30EA\u30F3\u8972\u6483\u968A" },
		{ "Slime Pack", L"\u53F2\u83B1\u59C6\u7FA4", "SLIME PACK", L"\u30B9\u30E9\u30A4\u30E0\u7FA4" },
		{ "Monster Warband", L"\u9B54\u7269\u6218\u5E2E", "MONSTER WARBAND", L"\u9B54\u7269\u6226\u56E3" },
		{ "Bandit Raid", L"\u5F3A\u76D7\u88AD\u51FB\u961F", "BANDIT RAID", L"\u76D7\u8CCA\u8972\u6483\u968A" },
		{ "Hostile Legion", L"\u654C\u5BF9\u519B\u56E2", "HOSTILE LEGION", L"\u6575\u5BFE\u8ECD\u56E3" },
		{ "Bandits", L"\u5F3A\u76D7", "BANDITS", L"\u76D7\u8CCA" },
		{ "Bandit Ambushers", L"\u5F3A\u76D7\u4F0F\u51FB\u8005", "BANDIT AMBUSHERS", L"\u76D7\u8CCA\u5F85\u3061\u4F0F\u305B\u968A" },
		{ "Guild Expedition", L"\u516C\u4F1A\u8FDC\u5F81\u961F", "GUILD EXPEDITION", L"\u30AE\u30EB\u30C9\u9060\u5F81\u968A" },
		{ "Stronghold Garrison", L"\u636E\u70B9\u9A7B\u519B", "STRONGHOLD GARRISON", L"\u62E0\u70B9\u99D0\u5C6F\u968A" },
		{ "CONTRACT PURSUERS", L"\u5951\u7EA6\u8FFD\u51FB\u8005", "CONTRACT PURSUERS", L"\u5951\u7D04\u8FFD\u6483\u968A" },
		{ "Resource Route Ambush", L"\u8D44\u6E90\u8DEF\u7EBF\u4F0F\u51FB\u961F", "RESOURCE ROUTE AMBUSH", L"\u8CC7\u6E90\u8DEF\u5F85\u3061\u4F0F\u305B\u968A" },
		{ "Deep Lair Sovereign", L"\u6DF1\u5C42\u5DE2\u7A74\u4E4B\u4E3B", "DEEP LAIR SOVEREIGN", L"\u6DF1\u5C64\u5DE3\u306E\u4E3B" },
		{ "Regional Crisis Host", L"\u5730\u533A\u5371\u673A\u4E3B\u529B", "REGIONAL CRISIS HOST", L"\u5730\u57DF\u5371\u6A5F\u306E\u4E3B\u529B" },
		{ "Calamity Boss Host", L"\u707E\u5384\u9996\u9886\u519B", "CALAMITY BOSS HOST", L"\u707D\u53C4\u9996\u9818\u8ECD" },
		{ "Crimson Moon Invasion Host", L"\u7EA2\u6708\u4FB5\u653B\u519B", "CRIMSON MOON INVASION HOST", L"\u7D05\u6708\u4FB5\u653B\u8ECD" },

		{ "Greenfall Village Trader", L"\u7EFF\u843D\u9547\u5546\u4EBA", "GREENFALL VILLAGE TRADER", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u5546\u4EBA" },
		{ "Ironford Merchant Caravan", L"\u94C1\u7089\u57CE\u5546\u961F", "IRONFORD MERCHANT CARAVAN", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u968A\u5546" },
		{ "Greenfall-Ironford Caravan", L"\u7EFF\u843D-\u94C1\u7089\u5546\u961F", "GREENFALL-IRONFORD CARAVAN", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB-\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u968A\u5546" },
		{ "Road Travelers", L"\u9053\u8DEF\u65C5\u4EBA", "ROAD TRAVELERS", L"\u8857\u9053\u306E\u65C5\u4EBA" },
		{ "Old Ruins Adventurers", L"\u65E7\u9057\u8FF9\u5192\u9669\u8005\u961F", "OLD RUINS ADVENTURERS", L"\u65E7\u907A\u8DE1\u5192\u967A\u8005\u968A" },
		{ "Greenfall Adventurers", L"\u7EFF\u843D\u9547\u5192\u9669\u8005\u961F", "GREENFALL ADVENTURERS", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u5192\u967A\u8005\u968A" },
		{ "Sunmarket Silver Bell Company", L"\u65E5\u5E02\u94F6\u94C3\u4F63\u5175\u56E2", "SUNMARKET SILVER BELL COMPANY", L"\u30B5\u30F3\u30DE\u30FC\u30B1\u30C3\u30C8\u9280\u9234\u50AD\u5175\u56E3" },
		{ "Greenfall Road Patrol", L"\u7EFF\u843D\u9547\u9053\u8DEF\u5DE1\u903B\u961F", "GREENFALL ROAD PATROL", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u8857\u9053\u5DE1\u56DE\u968A" },
		{ "Greenfall Road Swordsman", L"绿落镇拦路剑士", "GREENFALL ROAD SWORDSMAN", L"グリーンフォール街道の剣士" },
		{ "Sword for hire", L"流浪剑客", "SWORD FOR HIRE", L"流れの剣士" },
		{ "Red Fang Strong Raid", L"\u8D64\u7259\u5927\u578B\u88AD\u51FB\u961F", "RED FANG STRONG RAID", L"\u8D64\u7259\u5927\u8972\u6483\u968A" },
		{ "Arcane Legion Warfront", L"\u5965\u672F\u519B\u56E2\u6218\u7EBF", "ARCANE LEGION WARFRONT", L"\u79D8\u8853\u8ECD\u56E3\u6226\u7DDA" },
		{ "500v500 Arcane Battlefield", L"500对500 奥术军团战场", "500V500 ARCANE BATTLEFIELD", L"500対500 秘術軍団戦場" },
		{ "Grand Legion Warfront", L"千人军团大战线", "GRAND LEGION WARFRONT", L"千人軍団大戦線" },
		{ "1000v1000 Grand Battlefield", L"1000对1000 军团大战场", "1000V1000 GRAND BATTLEFIELD", L"1000対1000 軍団大戦場" },
		{ "Ironford Gate Company", L"\u94C1\u7089\u57CE\u5173\u53E3\u5B88\u536B\u961F", "IRONFORD GATE COMPANY", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u9580\u5B88\u5099\u968A" },
		{ "Goblin Road Raiders", L"\u54E5\u5E03\u6797\u9053\u8DEF\u63A0\u593A\u961F", "GOBLIN ROAD RAIDERS", L"\u30B4\u30D6\u30EA\u30F3\u8857\u9053\u8972\u6483\u968A" },
		{ "Sunmarket Bandit Scouts", L"\u65E5\u5E02\u5F3A\u76D7\u65A5\u5019\u961F", "SUNMARKET BANDIT SCOUTS", L"\u30B5\u30F3\u30DE\u30FC\u30B1\u30C3\u30C8\u76D7\u8CCA\u5075\u5BDF\u968A" },
		{ "Forest Slime Pack", L"\u68EE\u6797\u53F2\u83B1\u59C6\u7FA4", "FOREST SLIME PACK", L"\u68EE\u306E\u30B9\u30E9\u30A4\u30E0\u7FA4" },
		{ "Ashen Jackal Company", L"\u7070\u70EC\u8C7A\u72FC\u6218\u5E2E", "ASHEN JACKAL COMPANY", L"\u30A2\u30C3\u30B7\u30E5\u30B8\u30E3\u30C3\u30AB\u30EB\u6226\u56E3" },
		{ "Moonwell Chimera Pack", L"\u6708\u4E95\u5947\u7F8E\u62C9\u7FA4", "MOONWELL CHIMERA PACK", L"\u30E0\u30FC\u30F3\u30A6\u30A7\u30EB\u30AD\u30E1\u30E9\u7FA4" },
		{ "Ironford Dawnseekers", L"\u94C1\u7089\u57CE\u5BFB\u66D9\u8005", "IRONFORD DAWNSEEKERS", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u66C1\u63A2\u3057\u968A" },
		{ "Duskwood Poachers", L"\u66AE\u6797\u5077\u730E\u8005", "DUSKWOOD POACHERS", L"\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u5BC6\u731F\u8005" },
		{ "Duskwood Moon-Horn Caravan", L"\u66AE\u6797\u6708\u89D2\u5546\u961F", "DUSKWOOD MOON-HORN CARAVAN", L"\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u6708\u89D2\u968A\u5546" },
		{ "Duskwood Thorn Wardens", L"\u66AE\u6797\u8346\u68D8\u5B88\u62A4\u961F", "DUSKWOOD THORN WARDENS", L"\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u834A\u68D8\u5B88\u8B77\u968A" },
		{ "Mooncap Shrine Pilgrims", L"\u6708\u5E3D\u795E\u793E\u671D\u5723\u961F", "MOONCAP SHRINE PILGRIMS", L"\u6708\u7B20\u795E\u793E\u5DE1\u793C\u56E3" },
		{ "Mooncap Chimera Migration", L"\u6708\u5E3D\u5947\u7F8E\u62C9\u8FC1\u5F99\u7FA4", "MOONCAP CHIMERA MIGRATION", L"\u6708\u7B20\u30AD\u30E1\u30E9\u79FB\u52D5\u7FA4" },
		{ "Black Antler Poacher Lodge", L"\u9ED1\u89D2\u5077\u730E\u8005\u56E2", "BLACK ANTLER POACHER LODGE", L"\u9ED2\u89D2\u5BC6\u731F\u56E3" },
		{ "Frostmere Salt Caravan", L"\u971C\u6E56\u76D0\u5546\u961F", "FROSTMERE SALT CARAVAN", L"\u30D5\u30ED\u30B9\u30C8\u30E1\u30A2\u5869\u968A\u5546" },
		{ "Frostmere Spirit-Salt Fishers", L"\u971C\u6E56\u7075\u76D0\u6E14\u961F", "FROSTMERE SPIRIT-SALT FISHERS", L"\u30D5\u30ED\u30B9\u30C8\u30E1\u30A2\u970A\u5869\u6F01\u5E2B\u968A" },
		{ "White Pine Frost Wardens", L"\u767D\u677E\u971C\u5730\u5B88\u62A4\u961F", "WHITE PINE FROST WARDENS", L"\u767D\u677E\u971C\u5730\u5B88\u8B77\u968A" },
		{ "Aurora Bell Pilgrims", L"\u6781\u5149\u94C3\u671D\u5723\u961F", "AURORA BELL PILGRIMS", L"\u6975\u5149\u9234\u5DE1\u793C\u56E3" },
		{ "Drowned Bell Winter Spirits", L"\u6C89\u949F\u51AC\u7075\u7FA4", "DROWNED BELL WINTER SPIRITS", L"\u6C88\u9418\u306E\u51AC\u970A\u7FA4" },
		{ "Steam Fox Shrinekeepers", L"\u84B8\u6C7D\u72D0\u5B88\u793E\u4EBA", "STEAM FOX SHRINEKEEPERS", L"\u84B8\u6C17\u72D0\u306E\u5B88\u793E\u4EBA" },
		{ "Nine-Tail Steppe Caravan", L"\u4E5D\u5C3E\u8349\u539F\u5546\u961F", "NINE-TAIL STEPPE CARAVAN", L"\u4E5D\u5C3E\u8349\u539F\u968A\u5546" },
		{ "Prism Obelisk Spellblades", L"\u68F1\u955C\u7891\u9B54\u5251\u58EB\u961F", "PRISM OBELISK SPELLBLADES", L"\u30D7\u30EA\u30BA\u30E0\u7891\u9B54\u6CD5\u5263\u58EB\u968A" },
		{ "Sunglass Sand-Skiff Harvesters", L"\u65E5\u73BB\u6C99\u821F\u91C7\u96C6\u961F", "SUNGLASS SAND-SKIFF HARVESTERS", L"\u30B5\u30F3\u30B0\u30E9\u30B9\u7802\u821F\u63A1\u53D6\u968A" },
		{ "Red Scorpion Dune Reavers", L"\u8D64\u874E\u6C99\u4E18\u63A0\u593A\u961F", "RED SCORPION DUNE REAVERS", L"\u8D64\u880D\u7802\u4E18\u7565\u596A\u968A" },
		{ "Glass Serpent Mirage Brood", L"\u73BB\u7483\u86C7\u6D77\u5E02\u8715\u7FA4", "GLASS SERPENT MIRAGE BROOD", L"\u73BB\u7483\u86C7\u8703\u6C17\u697C\u306E\u7FA4\u308C" },
		{ "Scale-Sage Concord Envoys", L"\u9CDE\u8D24\u5408\u8BAE\u4F7F\u8282\u56E2", "SCALE-SAGE CONCORD ENVOYS", L"\u9C57\u8CE2\u5354\u5B9A\u4F7F\u7BC0\u56E3" },

		{ "STEADY", L"\u6C89\u7A33", "STEADY", L"\u5805\u5B9F" },
		{ "BOLD", L"\u5927\u80C6", "BOLD", L"\u5927\u80C6" },
		{ "CAUTIOUS", L"\u8C28\u614E", "CAUTIOUS", L"\u614E\u91CD" },
		{ "VIGILANT", L"\u8B66\u60D5", "VIGILANT", L"\u8B66\u6212" },
		{ "OPPORTUNISTIC", L"\u673A\u654F", "OPPORTUNISTIC", L"\u6A5F\u654F" },
		{ "ROUTED", L"\u6E83\u9003", "ROUTED", L"\u6557\u8D70" },
		{ "BROKEN", L"\u6E83\u4E0D\u6210\u519B", "BROKEN", L"\u5D29\u58CA" },
		{ "BLOODIED", L"\u91CD\u521B", "BLOODIED", L"\u91CD\u50B7" },
		{ "WORN", L"\u75B2\u655D", "WORN", L"\u6D88\u8017" },
		{ "FRESH", L"\u72B6\u6001\u826F\u597D", "FRESH", L"\u5065\u5168" },
		{ "IDLE", L"\u5F85\u547D", "IDLE", L"\u5F85\u6A5F" },
		{ "TRAVELING", L"\u65C5\u884C\u4E2D", "TRAVELING", L"\u79FB\u52D5\u4E2D" },
		{ "CARAVAN", L"\u5546\u961F\u8FD0\u8F93", "CARAVAN", L"\u968A\u5546\u904B\u9001" },
		{ "TRADING", L"\u4EA4\u6613\u4E2D", "TRADING", L"\u53D6\u5F15\u4E2D" },
		{ "PATROL", L"\u5DE1\u903B\u4E2D", "PATROL", L"\u5DE1\u56DE\u4E2D" },
		{ "GUARDING", L"\u8B66\u6212\u9053\u8DEF", "GUARDING", L"\u8857\u9053\u8B66\u5099" },
		{ "QUESTING", L"\u6267\u884C\u59D4\u6258", "QUESTING", L"\u4F9D\u983C\u9042\u884C\u4E2D" },
		{ "EXPLORING", L"\u63A2\u7D22\u4E2D", "EXPLORING", L"\u63A2\u7D22\u4E2D" },
		{ "INVESTIGATING", L"\u8C03\u67E5\u5A01\u80C1", "INVESTIGATING", L"\u8105\u5A01\u8ABF\u67FB\u4E2D" },
		{ "INTERCEPT", L"\u62E6\u622A\u4E2D", "INTERCEPT", L"\u8FCE\u6483\u4E2D" },
		{ "CHASING", L"\u8FFD\u51FB\u4E2D", "CHASING", L"\u8FFD\u6483\u4E2D" },
		{ "FLEEING", L"\u64A4\u79BB\u4E2D", "FLEEING", L"\u9000\u907F\u4E2D" },
		{ "CALLING AID", L"\u547C\u53EB\u589E\u63F4", "CALLING AID", L"\u63F4\u8ECD\u8981\u8ACB\u4E2D" },
		{ "REINFORCING", L"\u589E\u63F4\u4E2D", "REINFORCING", L"\u5897\u63F4\u4E2D" },
		{ "RETURNING", L"\u8FD4\u7A0B\u4E2D", "RETURNING", L"\u5E30\u9084\u4E2D" },
		{ "RAIDING", L"\u52AB\u63A0\u4E2D", "RAIDING", L"\u7565\u596A\u4E2D" },
		{ "AMBUSHING", L"\u4F0F\u51FB\u4E2D", "AMBUSHING", L"\u5F85\u3061\u4F0F\u305B\u4E2D" },
		{ "TO CAMP", L"\u8FD4\u56DE\u8425\u5730", "TO CAMP", L"\u91CE\u55B6\u5730\u3078\u5E30\u9084" },
		{ "WAITING", L"\u7B49\u5F85\u4E2D", "WAITING", L"\u5F85\u6A5F\u4E2D" },
		{ "DISBANDING", L"\u89E3\u6563\u4E2D", "DISBANDING", L"\u89E3\u6563\u4E2D" },
		{ "RESUMING", L"\u6062\u590D\u884C\u7A0B", "RESUMING", L"\u79FB\u52D5\u518D\u958B" },
		{ "ALERT", L"\u9AD8\u5EA6\u8B66\u6212", "ALERT", L"\u53B3\u6212\u614B\u52E2" },
		{ "GATE WATCH", L"\u5173\u53E3\u503C\u5B88", "GATE WATCH", L"\u9580\u8B66\u5099" },
		{ "HOLDING STRONGHOLD", L"\u9A7B\u5B88\u636E\u70B9", "HOLDING STRONGHOLD", L"\u62E0\u70B9\u5B88\u5099\u4E2D" },
		{ "GUILD EXPEDITION OUTBOUND", L"\u516C\u4F1A\u8FDC\u5F81\u51FA\u53D1", "GUILD EXPEDITION OUTBOUND", L"\u30AE\u30EB\u30C9\u9060\u5F81\u51FA\u767A" },
		{ "GUILD EXPEDITION RETURNING", L"\u516C\u4F1A\u8FDC\u5F81\u8FD4\u7A0B", "GUILD EXPEDITION RETURNING", L"\u30AE\u30EB\u30C9\u9060\u5F81\u5E30\u9084\u4E2D" },
		{ "HUNTING GUILD FREIGHT", L"\u8FFD\u730E\u516C\u4F1A\u8D27\u8FD0", "HUNTING GUILD FREIGHT", L"\u30AE\u30EB\u30C9\u8CA8\u7269\u3092\u8FFD\u8DE1" },
		{ "STALKING EXTRACTION CREW", L"\u8DDF\u8E2A\u91C7\u96C6\u961F", "STALKING EXTRACTION CREW", L"\u63A1\u53D6\u968A\u3092\u8FFD\u8DE1" },
		{ "DUNGEON BOSS CHALLENGE", L"\u5730\u4E0B\u57CE\u9996\u9886\u6311\u6218", "DUNGEON BOSS CHALLENGE", L"\u30C0\u30F3\u30B8\u30E7\u30F3\u30DC\u30B9\u6226" },
		{ "REGIONAL CRISIS - PLAYER OR LOCAL RESPONSE REQUIRED", L"\u5730\u533A\u5371\u673A - \u9700\u73A9\u5BB6\u6216\u5F53\u5730\u52BF\u529B\u5E94\u5BF9", "REGIONAL CRISIS - PLAYER OR LOCAL RESPONSE REQUIRED", L"\u5730\u57DF\u5371\u6A5F - \u30D7\u30EC\u30A4\u30E4\u30FC\u307E\u305F\u306F\u73FE\u5730\u52E2\u529B\u306E\u5BFE\u5FDC\u304C\u5FC5\u8981" },
		{ "BREACHED DEFENSE", L"\u9632\u7EBF\u88AB\u7A81\u7834", "BREACHED DEFENSE", L"\u9632\u885B\u7DDA\u7A81\u7834" },
		{ "RETAKEN STRONGHOLD", L"\u5DF2\u593A\u56DE\u636E\u70B9", "RETAKEN STRONGHOLD", L"\u62E0\u70B9\u596A\u9084" },
		{ "MISSION COMPLETE - RETURNING", L"\u4EFB\u52A1\u5B8C\u6210 - \u8FD4\u7A0B\u4E2D", "MISSION COMPLETE - RETURNING", L"\u4F5C\u6226\u5B8C\u4E86 - \u5E30\u9084\u4E2D" },
		{ "MISSION FAILED - WITHDRAWING", L"\u4EFB\u52A1\u5931\u8D25 - \u64A4\u9000\u4E2D", "MISSION FAILED - WITHDRAWING", L"\u4F5C\u6226\u5931\u6557 - \u64A4\u9000\u4E2D" },
		{ "RETURNED TO GUILD", L"\u5DF2\u8FD4\u56DE\u516C\u4F1A", "RETURNED TO GUILD", L"\u30AE\u30EB\u30C9\u5E30\u7740" },
		{ "TO MARKET", L"\u524D\u5F80\u5E02\u573A", "TO MARKET", L"\u5E02\u5834\u3078\u79FB\u52D5" },
		{ "LOADING", L"\u88C5\u8D27\u4E2D", "LOADING", L"\u7A4D\u307F\u8FBC\u307F\u4E2D" },
		{ "UNLOADING", L"\u5378\u8D27\u4E2D", "UNLOADING", L"\u8377\u964D\u308D\u3057\u4E2D" },
		{ "RESTING", L"\u4F11\u6574\u4E2D", "RESTING", L"\u4F11\u606F\u4E2D" },
		{ "CHECKPOINT", L"\u68C0\u67E5\u7AD9\u503C\u5B88", "CHECKPOINT", L"\u95A2\u6240\u8B66\u5099" },
		{ "REPORTING", L"\u62A5\u544A\u4E2D", "REPORTING", L"\u5831\u544A\u4E2D" },
		{ "LURKING", L"\u6F5C\u4F0F\u4E2D", "LURKING", L"\u6F5C\u4F0F\u4E2D" },
		{ "CAMP CLEARED", L"\u8425\u5730\u5DF2\u6E05\u9664", "CAMP CLEARED", L"\u91CE\u55B6\u5730\u5236\u5727\u6E08\u307F" },
		{ "ESCORT WAITING", L"\u62A4\u536B\u5F85\u547D", "ESCORT WAITING", L"\u8B77\u885B\u5F85\u6A5F\u4E2D" },
		{ "CONTRACT COMPLETE", L"\u5408\u540C\u5B8C\u6210", "CONTRACT COMPLETE", L"\u5951\u7D04\u5B8C\u4E86" },
		{ "ESCORTING PLAYER", L"\u62A4\u536B\u73A9\u5BB6", "ESCORTING PLAYER", L"\u30D7\u30EC\u30A4\u30E4\u30FC\u8B77\u885B\u4E2D" },
		{ "REQUESTED AID", L"\u5DF2\u8BF7\u6C42\u589E\u63F4", "REQUESTED AID", L"\u63F4\u8ECD\u8981\u8ACB\u6E08\u307F" },
		{ "DISBANDED", L"\u5DF2\u89E3\u6563", "DISBANDED", L"\u89E3\u6563\u6E08\u307F" },
		{ "JOINING YOUR SIDE", L"\u6B63\u5728\u52A0\u5165\u6211\u65B9", "JOINING YOUR SIDE", L"\u5473\u65B9\u306B\u5408\u6D41\u4E2D" },
		{ "RESOLVED BY LOCAL WARDENS", L"\u7531\u5F53\u5730\u5B88\u62A4\u961F\u89E3\u51B3", "RESOLVED BY LOCAL WARDENS", L"\u73FE\u5730\u5B88\u8B77\u968A\u304C\u89E3\u6C7A" },
		{ "CRISIS OVERRAN THE REGION", L"\u5371\u673A\u5DF2\u6D78\u6CA1\u5730\u533A", "CRISIS OVERRAN THE REGION", L"\u5371\u6A5F\u304C\u5730\u57DF\u3092\u5236\u5727" },
		{ "SHORT_INVESTIGATE", L"\u67E5", "INV", L"\u8ABF" },
		{ "SHORT_AID", L"\u63F4", "AID", L"\u63F4" },
		{ "SHORT_FLEE", L"\u64A4", "FLEE", L"\u9000" },
		{ "SHORT_CHASE", L"\u8FFD", "CHASE", L"\u8FFD" },
		{ "SHORT_ALERT", L"\u8B66", "ALERT", L"\u8B66" },
		{ "SHORT_WAIT", L"\u5F85", "WAIT", L"\u5F85" },
		{ "SHORT_RETURN", L"\u5F52", "RET", L"\u5E30" },
		{ "SHORT_RAID", L"\u63A0", "RAID", L"\u7565" },
		{ "SHORT_AMBUSH", L"\u4F0F", "AMB", L"\u4F0F" },
		{ "SHORT_DISBAND", L"\u6563", "DISB", L"\u6563" },
		{ "Ashen Jackal Fort", L"\u7070\u70EC\u8C7A\u72FC\u5821", "ASHEN JACKAL FORT", L"\u30A2\u30C3\u30B7\u30E5\u30B8\u30E3\u30C3\u30AB\u30EB\u7826" },
		{ "Moonwell Chimera Nest", L"\u6708\u4E95\u5947\u7F8E\u62C9\u5DE2\u7A74", "MOONWELL CHIMERA NEST", L"\u30E0\u30FC\u30F3\u30A6\u30A7\u30EB\u30AD\u30E1\u30E9\u306E\u5DE3" },
		{ "Redcap Gatehold", L"\u8D64\u5E3D\u5173\u585E", "REDCAP GATEHOLD", L"\u30EC\u30C3\u30C9\u30AD\u30E3\u30C3\u30D7\u95A2\u7826" },
		{ "Trade Post", L"\u8D38\u6613\u7AD9", "TRADE POST", L"\u4EA4\u6613\u6240" },
		{ "Ranger Lodge", L"\u6E38\u4FA0\u9A7B\u6240", "RANGER LODGE", L"\u30EC\u30F3\u30B8\u30E3\u30FC\u5BBF\u820E" },
		{ "Arcane Workshop", L"\u5965\u672F\u5DE5\u574A", "ARCANE WORKSHOP", L"\u79D8\u8853\u5DE5\u623F" },
		{ "{stronghold} SCOUTED. RETURN OR PRESS E AGAIN TO LAUNCH THE GUILD ASSAULT.", L"{stronghold}\u4FA6\u5BDF\u5B8C\u6210\u3002\u8FD4\u56DE\u540E\u518D\u6B21\u6309 E \u5373\u53EF\u53D1\u8D77\u516C\u4F1A\u653B\u575A\u3002", "{stronghold} SCOUTED. RETURN OR PRESS E AGAIN TO LAUNCH THE GUILD ASSAULT.", L"{stronghold}\u306E\u5075\u5BDF\u5B8C\u4E86\u3002\u623B\u3063\u3066\u3082\u3046\u4E00\u5EA6 E \u3092\u62BC\u3059\u3068\u30AE\u30EB\u30C9\u653B\u7565\u3092\u958B\u59CB\u3059\u308B\u3002" },
		{ "{stronghold} LIBERATED: +{gold} GOLD, +{reputation} REPUTATION. GUILD CONTROL {control}%.", L"{stronghold}\u5DF2\u89E3\u653E\uFF1A+{gold}\u91D1\u5E01\uFF0C+{reputation}\u58F0\u671B\u3002\u516C\u4F1A\u63A7\u5236\u5EA6{control}%\u3002", "{stronghold} LIBERATED: +{gold} GOLD, +{reputation} REPUTATION. GUILD CONTROL {control}%.", L"{stronghold}\u3092\u89E3\u653E\uFF1A\u30B4\u30FC\u30EB\u30C9+{gold}\u3001\u8A55\u5224+{reputation}\u3002\u30AE\u30EB\u30C9\u652F\u914D\u5EA6{control}%\u3002" },
		{ "{stronghold} DEFENDED: +{gold} GOLD, +{reputation} REPUTATION. GUILD CONTROL {control}%.", L"{stronghold}\u5B88\u536B\u6210\u529F\uFF1A+{gold}\u91D1\u5E01\uFF0C+{reputation}\u58F0\u671B\u3002\u516C\u4F1A\u63A7\u5236\u5EA6{control}%\u3002", "{stronghold} DEFENDED: +{gold} GOLD, +{reputation} REPUTATION. GUILD CONTROL {control}%.", L"{stronghold}\u306E\u9632\u885B\u6210\u529F\uFF1A\u30B4\u30FC\u30EB\u30C9+{gold}\u3001\u8A55\u5224+{reputation}\u3002\u30AE\u30EB\u30C9\u652F\u914D\u5EA6{control}%\u3002" },
		{ "{stronghold} WAS RETAKEN AFTER THE HOSTILE COUNTERATTACK BREACHED THE GUILD LINE. SCOUT AND LIBERATE IT AGAIN.", L"\u654C\u519B\u53CD\u653B\u7A81\u7834\u516C\u4F1A\u9632\u7EBF\uFF0C\u593A\u56DE\u4E86{stronghold}\u3002\u91CD\u65B0\u4FA6\u5BDF\u5E76\u89E3\u653E\u8BE5\u636E\u70B9\u3002", "{stronghold} WAS RETAKEN AFTER THE HOSTILE COUNTERATTACK BREACHED THE GUILD LINE. SCOUT AND LIBERATE IT AGAIN.", L"\u6575\u306E\u53CD\u653B\u304C\u30AE\u30EB\u30C9\u9632\u885B\u7DDA\u3092\u7A81\u7834\u3057\u3001{stronghold}\u306F\u596A\u9084\u3055\u308C\u305F\u3002\u518D\u3073\u5075\u5BDF\u3057\u3066\u89E3\u653E\u305B\u3088\u3002" },
		{ "{stronghold} - BUILD {facility} - {cost}G", L"{stronghold} - \u5EFA\u9020{facility} - {cost}\u91D1\u5E01", "{stronghold} - BUILD {facility} - {cost}G", L"{stronghold} - {facility}\u3092\u5EFA\u8A2D - {cost}G" },
		{ "{stronghold} - UPGRADE {facility} - {cost}G", L"{stronghold} - \u5347\u7EA7{facility} - {cost}\u91D1\u5E01", "{stronghold} - UPGRADE {facility} - {cost}G", L"{stronghold} - {facility}\u3092\u5F37\u5316 - {cost}G" },
		{ "{stronghold} - SEND SUPPLY WAGON - {cost}G", L"{stronghold} - \u6D3E\u9063\u8865\u7ED9\u8F66 - {cost}\u91D1\u5E01", "{stronghold} - SEND SUPPLY WAGON - {cost}G", L"{stronghold} - \u88DC\u7D66\u99AC\u8ECA\u3092\u6D3E\u9063 - {cost}G" },
		{ "{stronghold} - HIRE {guards} GUILD GUARDS - {cost}G", L"{stronghold} - \u62DB\u52DF{guards}\u540D\u516C\u4F1A\u5B88\u536B - {cost}\u91D1\u5E01", "{stronghold} - HIRE {guards} GUILD GUARDS - {cost}G", L"{stronghold} - \u30AE\u30EB\u30C9\u885B\u5175{guards}\u540D\u3092\u96C7\u7528 - {cost}G" },
		{ "{stronghold} - COLLECT {gold}G FRONTIER REVENUE", L"{stronghold} - \u6536\u53D6{gold}\u91D1\u5E01\u8FB9\u5883\u6536\u76CA", "{stronghold} - COLLECT {gold}G FRONTIER REVENUE", L"{stronghold} - \u8FBA\u5883\u53CE\u76CA{gold}G\u3092\u56DE\u53CE" },
		{ "A FRONTIER FACILITY CHARTER REQUIRES {cost} GOLD.", L"\u636E\u70B9\u8BBE\u65BD\u7279\u8BB8\u9700\u8981{cost}\u91D1\u5E01\u3002", "A FRONTIER FACILITY CHARTER REQUIRES {cost} GOLD.", L"\u62E0\u70B9\u65BD\u8A2D\u306E\u8A8D\u53EF\u306B\u306F{cost}\u30B4\u30FC\u30EB\u30C9\u5FC5\u8981\u3002" },
		{ "NOT ENOUGH GOLD FOR THIS FACILITY RANK-UP.", L"\u91D1\u5E01\u4E0D\u8DB3\uFF0C\u65E0\u6CD5\u5347\u7EA7\u8BE5\u8BBE\u65BD\u3002", "NOT ENOUGH GOLD FOR THIS FACILITY RANK-UP.", L"\u65BD\u8A2D\u306E\u6607\u683C\u306B\u5FC5\u8981\u306A\u30B4\u30FC\u30EB\u30C9\u304C\u8DB3\u308A\u306A\u3044\u3002" },
		{ "A SUPPLY WAGON REQUIRES {cost} GOLD.", L"\u6D3E\u9063\u8865\u7ED9\u8F66\u9700\u8981{cost}\u91D1\u5E01\u3002", "A SUPPLY WAGON REQUIRES {cost} GOLD.", L"\u88DC\u7D66\u99AC\u8ECA\u306E\u6D3E\u9063\u306B\u306F{cost}\u30B4\u30FC\u30EB\u30C9\u5FC5\u8981\u3002" },
		{ "HIRING FRONTIER GUARDS REQUIRES {cost} GOLD.", L"\u62DB\u52DF\u8FB9\u5883\u5B88\u536B\u9700\u8981{cost}\u91D1\u5E01\u3002", "HIRING FRONTIER GUARDS REQUIRES {cost} GOLD.", L"\u8FBA\u5883\u885B\u5175\u306E\u96C7\u7528\u306B\u306F{cost}\u30B4\u30FC\u30EB\u30C9\u5FC5\u8981\u3002" },
		{ "{facility} ESTABLISHED AT {stronghold}. CARAVAN TAXES AND SUPPLY TRAFFIC WILL GROW OVER TIME.", L"\u5DF2\u5728{stronghold}\u5EFA\u6210{facility}\u3002\u5546\u961F\u7A0E\u6536\u4E0E\u8865\u7ED9\u8FD0\u8F93\u4F1A\u968F\u65F6\u95F4\u589E\u957F\u3002", "{facility} ESTABLISHED AT {stronghold}. CARAVAN TAXES AND SUPPLY TRAFFIC WILL GROW OVER TIME.", L"{stronghold}\u306B{facility}\u3092\u8A2D\u7ACB\u3002\u968A\u5546\u7A0E\u3068\u88DC\u7D66\u4EA4\u901A\u304C\u6642\u9593\u3068\u3068\u3082\u306B\u6210\u9577\u3059\u308B\u3002" },
		{ "{facility} ESTABLISHED AT {stronghold}. FRONTIER SCOUTS WILL REINFORCE PATROL COVERAGE AND WARN OF REPRISALS.", L"\u5DF2\u5728{stronghold}\u5EFA\u6210{facility}\u3002\u8FB9\u5883\u65A5\u5019\u4F1A\u6269\u5927\u5DE1\u903B\u8303\u56F4\u5E76\u9884\u8B66\u654C\u519B\u53CD\u653B\u3002", "{facility} ESTABLISHED AT {stronghold}. FRONTIER SCOUTS WILL REINFORCE PATROL COVERAGE AND WARN OF REPRISALS.", L"{stronghold}\u306B{facility}\u3092\u8A2D\u7ACB\u3002\u8FBA\u5883\u65A5\u5019\u304C\u5DE1\u56DE\u7BC4\u56F2\u3092\u5E83\u3052\u3001\u5831\u5FA9\u3092\u8B66\u544A\u3059\u308B\u3002" },
		{ "{facility} ESTABLISHED AT {stronghold}. LEY WARDS WILL RESTORE CONTROL AND STRENGTHEN CALAMITY DEFENSES.", L"\u5DF2\u5728{stronghold}\u5EFA\u6210{facility}\u3002\u7075\u8109\u7ED3\u754C\u4F1A\u6062\u590D\u63A7\u5236\u5E76\u52A0\u5F3A\u707E\u5384\u9632\u5FA1\u3002", "{facility} ESTABLISHED AT {stronghold}. LEY WARDS WILL RESTORE CONTROL AND STRENGTHEN CALAMITY DEFENSES.", L"{stronghold}\u306B{facility}\u3092\u8A2D\u7ACB\u3002\u970A\u8108\u7D50\u754C\u304C\u652F\u914D\u3092\u56DE\u5FA9\u3057\u3001\u707D\u5384\u9632\u885B\u3092\u5F37\u5316\u3059\u308B\u3002" },
		{ "{stronghold} {facility} ADVANCED TO RANK {rank}.", L"{stronghold}\u7684{facility}\u5DF2\u5347\u81F3{rank}\u7EA7\u3002", "{stronghold} {facility} ADVANCED TO RANK {rank}.", L"{stronghold}\u306E{facility}\u304C\u30E9\u30F3\u30AF{rank}\u306B\u6607\u683C\u3002" },
		{ "{stronghold} RECEIVED {crates} SUPPLY CRATES; CONTROL STABILIZED.", L"{stronghold}\u6536\u5230{crates}\u7BB1\u8865\u7ED9\uFF0C\u63A7\u5236\u5C40\u52BF\u8D8B\u4E8E\u7A33\u5B9A\u3002", "{stronghold} RECEIVED {crates} SUPPLY CRATES; CONTROL STABILIZED.", L"{stronghold}\u306B\u88DC\u7D66\u7BB1{crates}\u500B\u304C\u5230\u7740\u3057\u3001\u652F\u914D\u304C\u5B89\u5B9A\u3057\u305F\u3002" },
		{ "{guards} GUILD GUARDS JOINED {stronghold}; FUTURE COUNTERATTACKS WILL BE WEAKER.", L"{guards}\u540D\u516C\u4F1A\u5B88\u536B\u52A0\u5165{stronghold}\uFF0C\u4ECA\u540E\u7684\u654C\u519B\u53CD\u653B\u4F1A\u51CF\u5F31\u3002", "{guards} GUILD GUARDS JOINED {stronghold}; FUTURE COUNTERATTACKS WILL BE WEAKER.", L"\u30AE\u30EB\u30C9\u885B\u5175{guards}\u540D\u304C{stronghold}\u306B\u7740\u4EFB\u3057\u3001\u4ECA\u5F8C\u306E\u53CD\u653B\u306F\u5F31\u307E\u308B\u3002" },
		{ "{stronghold} REMITTED {gold} GOLD IN FRONTIER REVENUE.", L"{stronghold}\u4E0A\u7F34\u4E86{gold}\u91D1\u5E01\u8FB9\u5883\u6536\u76CA\u3002", "{stronghold} REMITTED {gold} GOLD IN FRONTIER REVENUE.", L"{stronghold}\u304B\u3089\u8FBA\u5883\u53CE\u76CA{gold}\u30B4\u30FC\u30EB\u30C9\u304C\u7D0D\u4ED8\u3055\u308C\u305F\u3002" },
		{ "THE STRONGHOLD ORDER COULD NOT BE COMPLETED. REVIEW ITS CURRENT STATE AT THE GUILD BOARD.", L"\u636E\u70B9\u547D\u4EE4\u672A\u80FD\u6267\u884C\u3002\u8BF7\u5728\u516C\u4F1A\u516C\u544A\u677F\u786E\u8BA4\u5176\u5F53\u524D\u72B6\u6001\u3002", "THE STRONGHOLD ORDER COULD NOT BE COMPLETED. REVIEW ITS CURRENT STATE AT THE GUILD BOARD.", L"\u62E0\u70B9\u547D\u4EE4\u3092\u5B9F\u884C\u3067\u304D\u306A\u304B\u3063\u305F\u3002\u30AE\u30EB\u30C9\u63B2\u793A\u677F\u3067\u73FE\u5728\u306E\u72B6\u614B\u3092\u78BA\u8A8D\u305B\u3088\u3002" },
		{ "YOU HAVE NO FRESH CARAVAN THREAT REPORT TO SHARE WITH THIS PATROL.", L"\u4F60\u6CA1\u6709\u53EF\u4EA4\u7ED9\u8FD9\u652F\u5DE1\u903B\u961F\u7684\u65B0\u9C9C\u5546\u961F\u5A01\u80C1\u62A5\u544A\u3002", "YOU HAVE NO FRESH CARAVAN THREAT REPORT TO SHARE WITH THIS PATROL.", L"\u3053\u306E\u5DE1\u56DE\u968A\u306B\u6E21\u305B\u308B\u65B0\u3057\u3044\u968A\u5546\u306E\u8105\u5A01\u5831\u544A\u306F\u306A\u3044\u3002" },
		{ "{patrol} IS ALREADY ACTING ON REPORT #{report}: INTERCEPT {threat}.", L"{patrol}\u5DF2\u5728\u6267\u884C\u62A5\u544A#{report}\uFF1A\u62E6\u622A{threat}\u3002", "{patrol} IS ALREADY ACTING ON REPORT #{report}: INTERCEPT {threat}.", L"{patrol}\u306F\u3059\u3067\u306B\u5831\u544A#{report}\u306B\u57FA\u3065\u304D{threat}\u3092\u8FCE\u6483\u4E2D\u3002" },
		{ "{patrol} ACCEPTED REPORT #{report}: INTERCEPT {threat}. FOLLOW THEM OR USE THE OPENING.", L"{patrol}\u63A5\u53D7\u4E86\u62A5\u544A#{report}\uFF1A\u62E6\u622A{threat}\u3002\u8DDF\u4E0A\u4ED6\u4EEC\uFF0C\u6216\u5229\u7528\u8FD9\u4E2A\u7A7A\u6863\u3002", "{patrol} ACCEPTED REPORT #{report}: INTERCEPT {threat}. FOLLOW THEM OR USE THE OPENING.", L"{patrol}\u306F\u5831\u544A#{report}\u3092\u53D7\u9818\uFF1A{threat}\u3092\u8FCE\u6483\u3059\u308B\u3002\u540C\u884C\u3059\u308B\u304B\u3001\u3053\u306E\u9699\u3092\u5229\u7528\u305B\u3088\u3002" },
		{ "{patrol} USED YOUR REPORT #{report} TO ROUT {threat}. THE ROAD IS SAFER. {source} TRUST {trust}.", L"{patrol}\u6839\u636E\u4F60\u7684\u62A5\u544A#{report}\u51FB\u6E83\u4E86{threat}\u3002\u9053\u8DEF\u66F4\u5B89\u5168\u4E86\u3002{source}\u4FE1\u4EFB\u5EA6{trust}\u3002", "{patrol} USED YOUR REPORT #{report} TO ROUT {threat}. THE ROAD IS SAFER. {source} TRUST {trust}.", L"{patrol}\u306F\u3042\u306A\u305F\u306E\u5831\u544A#{report}\u3092\u3082\u3068\u306B{threat}\u3092\u6483\u7834\u3002\u8857\u9053\u306F\u5B89\u5168\u306B\u306A\u3063\u305F\u3002{source}\u4FE1\u983C\u5EA6{trust}\u3002" },
		{ "YOUR REPORT #{report} EXPOSED A FORCE TOO STRONG FOR {patrol}; REINFORCEMENTS WERE REQUESTED.", L"\u4F60\u7684\u62A5\u544A#{report}\u53D1\u73B0\u4E86{patrol}\u65E0\u6CD5\u5E94\u5BF9\u7684\u5F3A\u654C\uFF1B\u4ED6\u4EEC\u5DF2\u8BF7\u6C42\u589E\u63F4\u3002", "YOUR REPORT #{report} EXPOSED A FORCE TOO STRONG FOR {patrol}; REINFORCEMENTS WERE REQUESTED.", L"\u5831\u544A#{report}\u306B\u3088\u308A{patrol}\u3067\u306F\u5BFE\u51E6\u3067\u304D\u306A\u3044\u5F37\u6575\u3068\u5224\u660E\u3002\u63F4\u8ECD\u3092\u8981\u8ACB\u3057\u305F\u3002" },
		{ "{reinforcement} TOOK OVER REPORT #{report} AND IS MOVING ON {threat}.", L"{reinforcement}\u63A5\u624B\u4E86\u62A5\u544A#{report}\uFF0C\u6B63\u5728\u5411{threat}\u8FDB\u519B\u3002", "{reinforcement} TOOK OVER REPORT #{report} AND IS MOVING ON {threat}.", L"{reinforcement}\u304C\u5831\u544A#{report}\u3092\u5F15\u304D\u7D99\u304E\u3001{threat}\u3078\u9032\u8ECD\u4E2D\u3002" },
		{ "REPORT #{report} CLOSED BEFORE {patrol} ARRIVED; THE TARGET LEFT THE FIELD.", L"\u62A5\u544A#{report}\u5728{patrol}\u62B5\u8FBE\u524D\u5DF2\u7ED3\u675F\uFF1B\u76EE\u6807\u5DF2\u7ECF\u79BB\u573A\u3002", "REPORT #{report} CLOSED BEFORE {patrol} ARRIVED; THE TARGET LEFT THE FIELD.", L"\u5831\u544A#{report}\u306F{patrol}\u5230\u7740\u524D\u306B\u7D42\u4E86\u3002\u6A19\u7684\u306F\u6226\u5834\u3092\u96E2\u308C\u305F\u3002" },
		{ "SOURCE CARAVAN", L"\u60C5\u62A5\u6765\u6E90\u5546\u961F", "SOURCE CARAVAN", L"\u60C5\u5831\u5143\u306E\u968A\u5546" },
		{ "STABILIZE AND GUIDE TO SAFETY", L"\u7A33\u5B9A\u4F24\u5458\u5E76\u5F15\u5BFC\u81F3\u5B89\u5168\u5904", "STABILIZE AND GUIDE TO SAFETY", L"\u8CA0\u50B7\u8005\u3092\u5B89\u5B9A\u3055\u305B\u3001\u5B89\u5168\u5730\u5E2F\u3078\u8A98\u5C0E" },
		{ "KEEP GUIDING TO THE SAFE GATE", L"\u7EE7\u7EED\u5F15\u5BFC\u961F\u4F0D\u524D\u5F80\u5B89\u5168\u95E8", "KEEP GUIDING TO THE SAFE GATE", L"\u5B89\u5168\u306A\u9580\u307E\u3067\u8A98\u5C0E\u3092\u7D9A\u3051\u308B" },
		{ "{party} LOST {losses} ABLE-BODIED MEMBERS TO {threat}; {wounded} ARE WOUNDED AND FLEEING.", L"{party}\u906D\u5230{threat}\u88AD\u51FB\uFF0C\u5931\u53BB{losses}\u540D\u53EF\u884C\u52A8\u6210\u5458\uFF1B\u73B0\u6709{wounded}\u540D\u4F24\u5458\u6B63\u5728\u64A4\u79BB\u3002", "{party} LOST {losses} ABLE-BODIED MEMBERS TO {threat}; {wounded} ARE WOUNDED AND FLEEING.", L"{party}\u306F{threat}\u306E\u8972\u6483\u3067\u884C\u52D5\u53EF\u80FD\u306A\u8981\u54E1\u3092{losses}\u540D\u5931\u3063\u305F\u3002\u8CA0\u50B7\u8005{wounded}\u540D\u3092\u9023\u308C\u3066\u9000\u5374\u4E2D\u3002" },
		{ "{party} HAS {wounded} WOUNDED. STAY WITHIN 9M AND GUIDE THEM TO {destination}; THEIR ATTACKERS MAY RETURN.", L"{party}\u6709{wounded}\u540D\u4F24\u5458\u3002\u4FDD\u6301\u57289\u7C73\u5185\u5E76\u5F15\u5BFC\u4ED6\u4EEC\u524D\u5F80{destination}\uFF1B\u88AD\u51FB\u8005\u53EF\u80FD\u518D\u6B21\u8FFD\u4E0A\u6765\u3002", "{party} HAS {wounded} WOUNDED. STAY WITHIN 9M AND GUIDE THEM TO {destination}; THEIR ATTACKERS MAY RETURN.", L"{party}\u306B\u306F\u8CA0\u50B7\u8005\u304C{wounded}\u540D\u3044\u308B\u30029\u30E1\u30FC\u30C8\u30EB\u4EE5\u5185\u3092\u4FDD\u3061\u3001{destination}\u3078\u8A98\u5C0E\u305B\u3088\u3002\u8972\u6483\u8005\u304C\u623B\u308B\u6050\u308C\u304C\u3042\u308B\u3002" },
		{ "KEEP CLOSE TO {party}. THEY ARE MOVING TO {destination}; THEIR ATTACKERS MAY RETURN.", L"\u9760\u8FD1{party}\u3002\u4ED6\u4EEC\u6B63\u524D\u5F80{destination}\uFF1B\u88AD\u51FB\u8005\u53EF\u80FD\u518D\u6B21\u8FFD\u4E0A\u6765\u3002", "KEEP CLOSE TO {party}. THEY ARE MOVING TO {destination}; THEIR ATTACKERS MAY RETURN.", L"{party}\u306E\u8FD1\u304F\u3092\u4FDD\u3066\u3002{destination}\u3078\u5411\u304B\u3063\u3066\u3044\u308B\u304C\u3001\u8972\u6483\u8005\u304C\u623B\u308B\u6050\u308C\u304C\u3042\u308B\u3002" },
		{ "{party} STOPPED FOR YOU. RETURN WITHIN 9M; THEY WILL LEAVE IN {seconds}S.", L"{party}\u505C\u4E0B\u7B49\u5F85\u4F60\u3002\u8BF7\u5728{seconds}\u79D2\u5185\u56DE\u52309\u7C73\u8303\u56F4\uFF0C\u5426\u5219\u4ED6\u4EEC\u4F1A\u72EC\u81EA\u79BB\u5F00\u3002", "{party} STOPPED FOR YOU. RETURN WITHIN 9M; THEY WILL LEAVE IN {seconds}S.", L"{party}\u306F\u3042\u306A\u305F\u3092\u5F85\u3063\u3066\u505C\u6B62\u3057\u305F\u3002{seconds}\u79D2\u4EE5\u5185\u306B9\u30E1\u30FC\u30C8\u30EB\u4EE5\u5185\u3078\u623B\u3089\u306A\u3051\u308C\u3070\u3001\u5F7C\u3089\u306F\u5358\u72EC\u3067\u96E2\u8131\u3059\u308B\u3002" },
		{ "YOU LEFT {party} BEHIND. THEY RESUMED THE RETREAT WITHOUT YOU; TRUST {trust}.", L"\u4F60\u628A{party}\u7559\u5728\u4E86\u8EAB\u540E\u3002\u4ED6\u4EEC\u6CA1\u6709\u4F60\u4E5F\u6062\u590D\u4E86\u64A4\u79BB\uFF1B\u4FE1\u4EFB\u5EA6{trust}\u3002", "YOU LEFT {party} BEHIND. THEY RESUMED THE RETREAT WITHOUT YOU; TRUST {trust}.", L"{party}\u3092\u7F6E\u304D\u53BB\u308A\u306B\u3057\u305F\u3002\u5F7C\u3089\u306F\u3042\u306A\u305F\u629C\u304D\u3067\u9000\u5374\u3092\u518D\u958B\u3057\u305F\u3002\u4FE1\u983C\u5EA6{trust}\u3002" },
		{ "{party} REACHED {destination} WITH YOUR HELP. {wounded} WOUNDED SURVIVED. TRUST {trust}; LOCAL SECURITY IMPROVED.", L"{party}\u5728\u4F60\u7684\u5E2E\u52A9\u4E0B\u62B5\u8FBE{destination}\u3002{wounded}\u540D\u4F24\u5458\u5E78\u5B58\u3002\u4FE1\u4EFB\u5EA6{trust}\uFF1B\u5F53\u5730\u6CBB\u5B89\u6539\u5584\u3002", "{party} REACHED {destination} WITH YOUR HELP. {wounded} WOUNDED SURVIVED. TRUST {trust}; LOCAL SECURITY IMPROVED.", L"{party}\u306F\u3042\u306A\u305F\u306E\u52A9\u3051\u3067{destination}\u306B\u5230\u7740\u3002\u8CA0\u50B7\u8005{wounded}\u540D\u304C\u751F\u9084\u3057\u305F\u3002\u4FE1\u983C\u5EA6{trust}\u3002\u5730\u57DF\u306E\u6CBB\u5B89\u304C\u6539\u5584\u3002" },
		{ "GUIDED TO SAFETY", L"\u5F15\u5BFC\u64A4\u79BB\u4E2D", "GUIDED TO SAFETY", L"\u5B89\u5168\u5730\u5E2F\u3078\u8A98\u5C0E\u4E2D" },
		{ "WAITING FOR YOU", L"\u6B63\u5728\u7B49\u4F60", "WAITING FOR YOU", L"\u3042\u306A\u305F\u3092\u5F85\u3063\u3066\u3044\u308B" },
		{ "WAITING FOR YOUR RETURN", L"\u7B49\u5F85\u4F60\u6218\u6597\u5F52\u6765", "WAITING FOR YOUR RETURN", L"\u3042\u306A\u305F\u306E\u6226\u95D8\u5E30\u9084\u3092\u5F85\u3063\u3066\u3044\u308B" },
		{ "SHORT_RESCUE", L"\u5F85\u6551", "RESCUE", L"\u8981\u6551\u52A9" },
		{ "WOUNDED", L"\u4F24\u5458", "WOUNDED", L"\u8CA0\u50B7\u8005" },
		{ "SAFE GATE", L"\u5B89\u5168\u5173\u53E3", "SAFE GATE", L"\u5B89\u5168\u306A\u95A2\u6240" },
		{ "CARGO RAIDER", L"\u8D27\u7269\u52AB\u532A", "CARGO RAIDER", L"\u8CA8\u7269\u7565\u596A\u8005" },
		{ "CARRYING STOLEN CARGO", L"\u6B63\u643A\u5E26\u8D43\u7269", "CARRYING STOLEN CARGO", L"\u76D7\u54C1\u3092\u904B\u642C\u4E2D" },
		{ "SHORT_LOOT", L"\u8D27", "LOOT", L"\u6226\u5229" },
		{ "STOLEN CARGO CRATES", L"\u88AB\u52AB\u8D27\u7BB1", "STOLEN CARGO CRATES", L"\u5F37\u596A\u3055\u308C\u305F\u8CA8\u7269\u7BB1" },
		{ "CAMP CACHE GUARD", L"\u8425\u5730\u8D43\u7269\u5B88\u536B", "CAMP CACHE GUARD", L"\u91CE\u55B6\u5730\u306E\u7565\u596A\u54C1\u5B88\u5099\u968A" },
		{ "GUARDING RAID CACHE", L"\u6B63\u5B88\u536B\u8425\u5730\u8D43\u7269", "GUARDING RAID CACHE", L"\u7565\u596A\u54C1\u306E\u4FDD\u7BA1\u6240\u3092\u5B88\u5099\u4E2D" },
		{ "RAID CAMP CACHE", L"\u88AD\u51FB\u8425\u5730\u8D43\u7269\u5E93", "RAID CAMP CACHE", L"\u91CE\u55B6\u5730\u306E\u7565\u596A\u54C1\u3092\u596A\u9084" },
		{ "RAIDING WITH PLUNDERED STRENGTH", L"\u643A\u8D43\u6269\u7F16\u51FA\u51FB", "RAIDING WITH PLUNDERED STRENGTH", L"\u7565\u596A\u54C1\u3067\u5897\u5F37\u3057\u51FA\u6483\u4E2D" },
		{ "SHORT_CACHE", L"\u8D43", "CACHE", L"\u6226\u5229" },
		{ "SHORT_CACHE {crates} / {seconds}S", L"\u8D43 {crates} / {seconds}\u79D2", "CACHE {crates} / {seconds}S", L"\u6226\u5229\u54C1 {crates} / {seconds}\u79D2" },
		{ "RAID CACHE CRATES", L"\u8425\u5730\u8D43\u7269\u7BB1", "RAID CACHE CRATES", L"\u91CE\u55B6\u5730\u306E\u7565\u596A\u54C1\u7BB1" },
		{ "THEIR CAMP", L"\u4ED6\u4EEC\u7684\u8425\u5730", "THEIR CAMP", L"\u5974\u3089\u306E\u91CE\u55B6\u5730" },
		{ "{crates} STOLEN CARGO CRATES / {state} / {condition}", L"{crates}\u7BB1\u88AB\u52AB\u8D27\u7269 / {state} / {condition}", "{crates} STOLEN CARGO CRATES / {state} / {condition}", L"\u5F37\u596A\u8CA8\u7269{crates}\u7BB1 / {state} / {condition}" },
		{ "{crates} RAID CACHE CRATES / {seconds}S BEFORE RAIDERS DISPERSE / {condition}", L"{crates}\u7BB1\u8425\u5730\u8D43\u7269 / \u52AB\u532A\u5C06\u5728{seconds}\u79D2\u540E\u5206\u8D43\u79BB\u5F00 / {condition}", "{crates} RAID CACHE CRATES / {seconds}S BEFORE RAIDERS DISPERSE / {condition}", L"\u91CE\u55B6\u5730\u306E\u7565\u596A\u54C1{crates}\u7BB1 / \u7565\u596A\u8005\u306F{seconds}\u79D2\u5F8C\u306B\u5206\u914D\u3057\u96E2\u8131 / {condition}" },
		{ "{threat} STOLE {crates} CARGO CRATES FROM {party}. THE WOUNDED NEED HELP, BUT THE RAIDERS ARE RETREATING TO {camp}.", L"{threat}\u4ECE{party}\u62A2\u8D70\u4E86{crates}\u7BB1\u8D27\u7269\u3002\u4F24\u5458\u6025\u9700\u5E2E\u52A9\uFF0C\u4F46\u52AB\u532A\u6B63\u64A4\u5F80{camp}\u3002", "{threat} STOLE {crates} CARGO CRATES FROM {party}. THE WOUNDED NEED HELP, BUT THE RAIDERS ARE RETREATING TO {camp}.", L"{threat}\u306F{party}\u304B\u3089\u8CA8\u7269{crates}\u7BB1\u3092\u5F37\u596A\u3057\u305F\u3002\u8CA0\u50B7\u8005\u306B\u306F\u6551\u63F4\u304C\u5FC5\u8981\u3060\u304C\u3001\u7565\u596A\u8005\u306F{camp}\u3078\u64A4\u9000\u4E2D\u3002" },
		{ "{threat} DELIVERED {crates} STOLEN CRATES TO {camp}. {recruits} RECRUITS JOINED; ROAD DANGER ROSE.", L"{threat}\u5C06{crates}\u7BB1\u8D43\u7269\u9001\u5230\u4E86{camp}\u3002{recruits}\u540D\u65B0\u5175\u52A0\u5165\uFF0C\u9053\u8DEF\u5371\u9669\u4E0A\u5347\u3002", "{threat} DELIVERED {crates} STOLEN CRATES TO {camp}. {recruits} RECRUITS JOINED; ROAD DANGER ROSE.", L"{threat}\u306F\u76D7\u54C1{crates}\u7BB1\u3092{camp}\u306B\u904B\u3073\u8FBC\u3093\u3060\u3002\u65B0\u5175{recruits}\u540D\u304C\u52A0\u308F\u308A\u3001\u8857\u9053\u306E\u5371\u967A\u304C\u5897\u3057\u305F\u3002" },
		{ "{threat} DELIVERED {crates} STOLEN CRATES TO {camp}. {recruits} RECRUITS JOINED. RAID THE CACHE WITHIN {seconds}S OR THEY WILL DEPART STRONGER.", L"{threat}\u5C06{crates}\u7BB1\u8D43\u7269\u9001\u5230\u4E86{camp}\u3002{recruits}\u540D\u65B0\u5175\u5DF2\u52A0\u5165\u3002\u8BF7\u5728{seconds}\u79D2\u5185\u88AD\u51FB\u8D43\u7269\u5E93\uFF0C\u5426\u5219\u4ED6\u4EEC\u4F1A\u5E26\u7740\u66F4\u5F3A\u961F\u4F0D\u51FA\u53D1\u3002", "{threat} DELIVERED {crates} STOLEN CRATES TO {camp}. {recruits} RECRUITS JOINED. RAID THE CACHE WITHIN {seconds}S OR THEY WILL DEPART STRONGER.", L"{threat}\u306F\u76D7\u54C1{crates}\u7BB1\u3092{camp}\u306B\u904B\u3073\u8FBC\u3093\u3060\u3002\u65B0\u5175{recruits}\u540D\u304C\u52A0\u308F\u3063\u305F\u3002{seconds}\u79D2\u4EE5\u5185\u306B\u7565\u596A\u54C1\u5EAB\u3092\u8972\u6483\u3057\u306A\u3051\u308C\u3070\u3001\u5F7C\u3089\u306F\u5F37\u5316\u3055\u308C\u305F\u968A\u3067\u51FA\u6483\u3059\u308B\u3002" },
		{ "{threat} FINISHED DIVIDING {crates} RAID-CACHE CRATES AND DEPARTED CAMP WITH MORE FIGHTERS.", L"{threat}\u5DF2\u5206\u5B8C{crates}\u7BB1\u8425\u5730\u8D43\u7269\uFF0C\u5E76\u5E26\u7740\u66F4\u591A\u6218\u6597\u4EBA\u5458\u79BB\u5F00\u8425\u5730\u3002", "{threat} FINISHED DIVIDING {crates} RAID-CACHE CRATES AND DEPARTED CAMP WITH MORE FIGHTERS.", L"{threat}\u306F\u91CE\u55B6\u5730\u306E\u7565\u596A\u54C1{crates}\u7BB1\u3092\u5206\u914D\u3057\u7D42\u3048\u3001\u3088\u308A\u591A\u304F\u306E\u6226\u95D8\u54E1\u3092\u9023\u308C\u3066\u51FA\u767A\u3057\u305F\u3002" },
		{ "CAMP RETALIATION", L"\u8425\u5730\u62A5\u590D\u961F", "CAMP RETALIATION", L"\u91CE\u55B6\u5730\u5831\u5FA9\u968A" },
		{ "RETALIATION RAID INBOUND", L"\u62A5\u590D\u88AD\u51FB\u6B63\u5728\u903C\u8FD1", "RETALIATION RAID INBOUND", L"\u5831\u5FA9\u8972\u6483\u304C\u63A5\u8FD1\u4E2D" },
		{ "INTERCEPT RETALIATION", L"\u62E6\u622A\u62A5\u590D\u961F", "INTERCEPT RETALIATION", L"\u5831\u5FA9\u968A\u3092\u8FCE\u6483" },
		{ "RETALIATION TARGET {target} / ETA {seconds}S / {condition}", L"\u62A5\u590D\u76EE\u6807 {target} / {seconds}\u79D2\u540E\u62B5\u8FBE / {condition}", "RETALIATION TARGET {target} / ETA {seconds}S / {condition}", L"\u5831\u5FA9\u76EE\u6A19 {target} / \u5230\u7740\u307E\u3067{seconds}\u79D2 / {condition}" },
		{ "SHORT_REVENGE {seconds}S", L"\u62A5\u590D {seconds}\u79D2", "REVENGE {seconds}S", L"\u5831\u5FA9 {seconds}\u79D2" },
		{ "RETALIATION ETA", L"\u62A5\u590D\u961F\u62B5\u8FBE", "RETALIATION ETA", L"\u5831\u5FA9\u968A\u5230\u7740" },
		{ "THE SETTLEMENT", L"\u76EE\u6807\u805A\u843D", "THE SETTLEMENT", L"\u5BFE\u8C61\u96C6\u843D" },
		{ "RETURNING FROM RETALIATION", L"\u62A5\u590D\u540E\u8FD4\u8425", "RETURNING FROM RETALIATION", L"\u5831\u5FA9\u5F8C\u306B\u5E30\u55B6\u4E2D" },
		{ "{camp} SENT {raiders} TOWARD {target}. INTERCEPT THEM OR RELAY REPORT #{report} TO A PATROL. ETA {seconds}S.", L"{camp}\u6D3E\u51FA{raiders}\u524D\u5F80{target}\u62A5\u590D\u3002\u4EB2\u81EA\u62E6\u622A\uFF0C\u6216\u628A#{report}\u53F7\u62A5\u544A\u8F6C\u4EA4\u5DE1\u903B\u961F\u3002\u9884\u8BA1{seconds}\u79D2\u540E\u62B5\u8FBE\u3002", "{camp} SENT {raiders} TOWARD {target}. INTERCEPT THEM OR RELAY REPORT #{report} TO A PATROL. ETA {seconds}S.", L"{camp}\u306F{raiders}\u3092{target}\u3078\u306E\u5831\u5FA9\u306B\u9001\u308A\u51FA\u3057\u305F\u3002\u81EA\u3089\u8FCE\u6483\u3059\u308B\u304B\u3001\u5831\u544A#{report}\u3092\u5DE1\u56DE\u968A\u3078\u4F1D\u3048\u3088\u3002\u5230\u7740\u307E\u3067{seconds}\u79D2\u3002" },
		{ "YOU STOPPED {raiders} BEFORE THEY REACHED {target}. SETTLEMENT SECURITY AND CARAVAN TRUST IMPROVED.", L"\u4F60\u5728{raiders}\u62B5\u8FBE{target}\u524D\u5C06\u5176\u62E6\u4E0B\u3002\u805A\u843D\u6CBB\u5B89\u548C\u5546\u961F\u4FE1\u4EFB\u6709\u6240\u63D0\u5347\u3002", "YOU STOPPED {raiders} BEFORE THEY REACHED {target}. SETTLEMENT SECURITY AND CARAVAN TRUST IMPROVED.", L"{raiders}\u304C{target}\u3078\u5230\u7740\u3059\u308B\u524D\u306B\u963B\u6B62\u3057\u305F\u3002\u96C6\u843D\u306E\u6CBB\u5B89\u3068\u968A\u5546\u306E\u4FE1\u983C\u304C\u5411\u4E0A\u3057\u305F\u3002" },
		{ "{defender} STOPPED {raiders} BEFORE THEY REACHED {target}. THE SETTLEMENT IS SAFE.", L"{defender}\u5728{raiders}\u62B5\u8FBE{target}\u524D\u5C06\u5176\u62E6\u4E0B\u3002\u805A\u843D\u5DF2\u7ECF\u5B89\u5168\u3002", "{defender} STOPPED {raiders} BEFORE THEY REACHED {target}. THE SETTLEMENT IS SAFE.", L"{defender}\u304C{raiders}\u3092{target}\u5230\u7740\u524D\u306B\u963B\u6B62\u3057\u305F\u3002\u96C6\u843D\u306F\u5B88\u3089\u308C\u305F\u3002" },
		{ "{raiders} REACHED {target}. SUPPLY AND SECURITY FELL; THE SOURCE CARAVAN LOST TRUST. THE RAIDERS ARE RETURNING TO CAMP.", L"{raiders}\u62B5\u8FBE\u4E86{target}\u3002\u4F9B\u7ED9\u548C\u6CBB\u5B89\u4E0B\u964D\uFF0C\u8D27\u7269\u6765\u6E90\u5546\u961F\u5931\u53BB\u4FE1\u4EFB\uFF1B\u52AB\u532A\u6B63\u5728\u8FD4\u56DE\u8425\u5730\u3002", "{raiders} REACHED {target}. SUPPLY AND SECURITY FELL; THE SOURCE CARAVAN LOST TRUST. THE RAIDERS ARE RETURNING TO CAMP.", L"{raiders}\u304C{target}\u3078\u5230\u9054\u3057\u305F\u3002\u7269\u8CC7\u3068\u6CBB\u5B89\u304C\u4F4E\u4E0B\u3057\u3001\u5143\u306E\u968A\u5546\u306E\u4FE1\u983C\u3082\u5931\u308F\u308C\u305F\u3002\u7565\u596A\u8005\u306F\u91CE\u55B6\u5730\u3078\u5E30\u9084\u4E2D\u3002" },
		{ "Recovered cargo provoked a camp retaliation raid against the source settlement.", L"\u593A\u56DE\u8D27\u7269\u6FC0\u6012\u4E86\u654C\u8425\uFF0C\u4E00\u652F\u62A5\u590D\u961F\u6B63\u88AD\u51FB\u8D27\u7269\u6765\u6E90\u805A\u843D\u3002", "Recovered cargo provoked a camp retaliation raid against the source settlement.", L"\u8CA8\u7269\u306E\u596A\u9084\u306B\u6575\u306E\u91CE\u55B6\u5730\u304C\u53CD\u5FDC\u3057\u3001\u5143\u306E\u96C6\u843D\u3078\u5831\u5FA9\u968A\u3092\u9001\u308A\u51FA\u3057\u305F\u3002" },
		{ "Greenfall Militia", L"\u7EFF\u7011\u6C11\u5175", "Greenfall Militia", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u6C11\u5175\u968A" },
		{ "Ironford Militia", L"\u94C1\u7089\u57CE\u6C11\u5175", "Ironford Militia", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u6C11\u5175\u968A" },
		{ "Sunmarket Militia", L"\u592A\u9633\u5E02\u96C6\u6C11\u5175", "Sunmarket Militia", L"\u30B5\u30F3\u30DE\u30FC\u30B1\u30C3\u30C8\u6C11\u5175\u968A" },
		{ "Settlement Militia", L"\u805A\u843D\u6C11\u5175", "Settlement Militia", L"\u96C6\u843D\u6C11\u5175\u968A" },
		{ "SETTLEMENT MILITIA", L"\u805A\u843D\u6C11\u5175", "SETTLEMENT MILITIA", L"\u96C6\u843D\u6C11\u5175" },
		{ "MUSTERING TO DEFEND SETTLEMENT", L"\u6B63\u5728\u96C6\u7ED3\u4FDD\u536B\u805A\u843D", "MUSTERING TO DEFEND SETTLEMENT", L"\u96C6\u843D\u9632\u885B\u306E\u305F\u3081\u53EC\u96C6\u4E2D" },
		{ "MILITIA MARCHING TO INTERCEPT", L"\u6C11\u5175\u6B63\u524D\u5F80\u622A\u51FB", "MILITIA MARCHING TO INTERCEPT", L"\u6C11\u5175\u968A\u304C\u8FCE\u6483\u3078\u9032\u8ECD\u4E2D" },
		{ "SETTLEMENT DEFENDED - RETURNING WOUNDED", L"\u805A\u843D\u5B88\u4F4F\u2014\u4F24\u5458\u8FD4\u4E61", "SETTLEMENT DEFENDED - RETURNING WOUNDED", L"\u96C6\u843D\u9632\u885B\u6210\u529F\u2014\u8CA0\u50B7\u8005\u3092\u9023\u308C\u5E30\u9084" },
		{ "SETTLEMENT DEFENDED - RETURNING", L"\u805A\u843D\u5B88\u4F4F\u2014\u6B63\u5728\u8FD4\u4E61", "SETTLEMENT DEFENDED - RETURNING", L"\u96C6\u843D\u9632\u885B\u6210\u529F\u2014\u5E30\u9084\u4E2D" },
		{ "THREAT ENDED - MILITIA RETURNING", L"\u5A01\u80C1\u89E3\u9664\u2014\u6C11\u5175\u8FD4\u4E61", "THREAT ENDED - MILITIA RETURNING", L"\u8105\u5A01\u6D88\u6EC5\u2014\u6C11\u5175\u968A\u5E30\u9084\u4E2D" },
		{ "MILITIA RETURNED - AID REQUESTED", L"\u6C11\u5175\u5DF2\u8FD4\u4E61\u5E76\u8BF7\u6C42\u63F4\u519B", "MILITIA RETURNED - AID REQUESTED", L"\u6C11\u5175\u968A\u5E30\u9084\u2014\u63F4\u8ECD\u8981\u8ACB\u6E08\u307F" },
		{ "MILITIA RETURNED - AID ALREADY EN ROUTE", L"\u6C11\u5175\u5DF2\u8FD4\u4E61\u2014\u63F4\u519B\u5728\u9014", "MILITIA RETURNED - AID ALREADY EN ROUTE", L"\u6C11\u5175\u968A\u5E30\u9084\u2014\u63F4\u8ECD\u9032\u884C\u4E2D" },
		{ "MILITIA STOOD DOWN", L"\u6C11\u5175\u5DF2\u89E3\u6563", "MILITIA STOOD DOWN", L"\u6C11\u5175\u968A\u89E3\u6563" },
		{ "MILITIA BLOODIED - STILL HOLDING", L"\u6C11\u5175\u53D7\u521B\u2014\u4ECD\u5728\u575A\u5B88", "MILITIA BLOODIED - STILL HOLDING", L"\u6C11\u5175\u968A\u640D\u8017\u2014\u306A\u304A\u9632\u885B\u4E2D" },
		{ "MILITIA STILL HOLDING", L"\u6C11\u5175\u4ECD\u5728\u575A\u5B88", "MILITIA STILL HOLDING", L"\u6C11\u5175\u968A\u306F\u9632\u885B\u7D99\u7D9A\u4E2D" },
		{ "MILITIA LINE LOST", L"\u6C11\u5175\u9632\u7EBF\u8986\u706D", "MILITIA LINE LOST", L"\u6C11\u5175\u6226\u7DDA\u5D29\u58CA" },
		{ "{state} / DEFENDING {target} / {condition}", L"{state} / \u4FDD\u536B{target} / {condition}", "{state} / DEFENDING {target} / {condition}", L"{state} / {target}\u3092\u9632\u885B / {condition}" },
		{ "SHORT_MILITIA {members}", L"\u6C11\u5175 {members}", "MILITIA {members}", L"\u6C11\u5175 {members}" },
		{ "{settlement} MUSTERED {members} MILITIA AND SPENT {supply}% SUPPLY. REACH THEM BEFORE CONTACT TO FIGHT TOGETHER.", L"{settlement}\u96C6\u7ED3\u4E86{members}\u540D\u6C11\u5175\uFF0C\u5E76\u6D88\u8017{supply}%\u4F9B\u7ED9\u3002\u8BF7\u5728\u63A5\u654C\u524D\u8D76\u5230\uFF0C\u4E0E\u4ED6\u4EEC\u5E76\u80A9\u4F5C\u6218\u3002", "{settlement} MUSTERED {members} MILITIA AND SPENT {supply}% SUPPLY. REACH THEM BEFORE CONTACT TO FIGHT TOGETHER.", L"{settlement}\u306F\u6C11\u5175{members}\u540D\u3092\u53EC\u96C6\u3057\u3001\u7269\u8CC7{supply}%\u3092\u6D88\u8CBB\u3057\u305F\u3002\u63A5\u6575\u524D\u306B\u5408\u6D41\u3059\u308C\u3070\u5171\u306B\u6226\u3048\u308B\u3002" },
		{ "{militia} JOINED YOUR DEFENSE WITH {members} FIGHTERS. THEIR CASUALTIES WILL RETURN HOME WITH THEM.", L"{militia}\u5E26\u9886{members}\u540D\u6218\u58EB\u52A0\u5165\u9632\u5B88\u3002\u4ED6\u4EEC\u7684\u4F24\u4EA1\u4F1A\u968F\u961F\u8FD4\u4E61\u3002", "{militia} JOINED YOUR DEFENSE WITH {members} FIGHTERS. THEIR CASUALTIES WILL RETURN HOME WITH THEM.", L"{militia}\u304C\u6226\u58EB{members}\u540D\u3092\u7387\u3044\u3066\u9632\u885B\u306B\u52A0\u308F\u3063\u305F\u3002\u640D\u8017\u306F\u5E30\u9084\u5F8C\u3082\u6B8B\u308B\u3002" },
		{ "{militia} COULD NOT HOLD {raiders}. THEY ARE FALLING BACK TO REQUEST PROFESSIONAL REINFORCEMENTS.", L"{militia}\u65E0\u6CD5\u6321\u4F4F{raiders}\u3002\u4ED6\u4EEC\u6B63\u64A4\u56DE\u57CE\u95E8\u8BF7\u6C42\u804C\u4E1A\u63F4\u519B\u3002", "{militia} COULD NOT HOLD {raiders}. THEY ARE FALLING BACK TO REQUEST PROFESSIONAL REINFORCEMENTS.", L"{militia}\u306F{raiders}\u3092\u963B\u6B62\u3067\u304D\u306A\u3044\u3002\u6B63\u898F\u63F4\u8ECD\u3092\u6C42\u3081\u3066\u64A4\u9000\u4E2D\u3002" },
		{ "YOU WITHDREW. {militia} STILL HAS {alive}/{committed} FIGHTERS IN THE FIELD; THE RETALIATION CONTINUES.", L"\u4F60\u5DF2\u64A4\u9000\u3002{militia}\u4ECD\u6709{alive}/{committed}\u540D\u6218\u58EB\u7559\u5728\u6218\u573A\uFF1B\u62A5\u590D\u4ECD\u5728\u7EE7\u7EED\u3002", "YOU WITHDREW. {militia} STILL HAS {alive}/{committed} FIGHTERS IN THE FIELD; THE RETALIATION CONTINUES.", L"\u3042\u306A\u305F\u306F\u64A4\u9000\u3057\u305F\u3002{militia}\u306F\u306A\u304A{alive}/{committed}\u540D\u3067\u6226\u5834\u306B\u6B8B\u308A\u3001\u5831\u5FA9\u306F\u7D9A\u3044\u3066\u3044\u308B\u3002" },
		{ "{militia} SURVIVED THE DEFENSE WITH {alive}/{committed} FIGHTERS. CASUALTIES {losses}; THE SURVIVORS ARE RETURNING HOME.", L"{militia}\u5728\u9632\u5B88\u540E\u5C1A\u6709{alive}/{committed}\u540D\u6218\u58EB\u3002\u4F24\u4EA1{losses}\u4EBA\uFF1B\u5E78\u5B58\u8005\u6B63\u5728\u8FD4\u4E61\u3002", "{militia} SURVIVED THE DEFENSE WITH {alive}/{committed} FIGHTERS. CASUALTIES {losses}; THE SURVIVORS ARE RETURNING HOME.", L"{militia}\u306F\u9632\u885B\u5F8C{alive}/{committed}\u540D\u304C\u6226\u95D8\u53EF\u80FD\u3002\u640D\u8017{losses}\u540D\u3001\u751F\u5B58\u8005\u306F\u5E30\u9084\u4E2D\u3002" },
		{ "YOU RECOVERED {crates} STOLEN CARGO CRATES. THE VICTIM'S SUPPLY AND TRUST IMPROVED.", L"\u4F60\u8FFD\u56DE\u4E86{crates}\u7BB1\u88AB\u52AB\u8D27\u7269\u3002\u53D7\u5BB3\u8005\u7684\u8865\u7ED9\u4E0E\u4FE1\u4EFB\u5747\u6709\u6240\u63D0\u5347\u3002", "YOU RECOVERED {crates} STOLEN CARGO CRATES. THE VICTIM'S SUPPLY AND TRUST IMPROVED.", L"\u5F37\u596A\u3055\u308C\u305F\u8CA8\u7269{crates}\u7BB1\u3092\u596A\u9084\u3057\u305F\u3002\u88AB\u5BB3\u8005\u306E\u7269\u8CC7\u3068\u4FE1\u983C\u304C\u5411\u4E0A\u3057\u305F\u3002" },
		{ "YOU ACCEPTED {survivors} SURRENDERING ENEMIES. THEY DISARMED; {crates} STOLEN CARGO CRATES WERE RECOVERED.", L"\u4F60\u63A5\u53D7\u4E86{survivors}\u540D\u654C\u4EBA\u7684\u6295\u964D\u3002\u4ED6\u4EEC\u5DF2\u89E3\u9664\u6B66\u88C5\uFF1B\u8FFD\u56DE\u4E86{crates}\u7BB1\u88AB\u52AB\u8D27\u7269\u3002", "YOU ACCEPTED {survivors} SURRENDERING ENEMIES. THEY DISARMED; {crates} STOLEN CARGO CRATES WERE RECOVERED.", L"\u6295\u964D\u3057\u305F\u6575{survivors}\u540D\u3092\u53D7\u3051\u5165\u308C\u305F\u3002\u5F7C\u3089\u306F\u6B66\u88C5\u89E3\u9664\u3057\u3001\u5F37\u596A\u8CA8\u7269{crates}\u7BB1\u3092\u56DE\u53CE\u3057\u305F\u3002" },
		{ "Goblin Caravan Hunters", L"\u54E5\u5E03\u6797\u5546\u961F\u730E\u624B", "Goblin Caravan Hunters", L"\u30B4\u30D6\u30EA\u30F3\u968A\u5546\u730E\u6BBA\u968A" },
		{ "Bandit Caravan Hunters", L"\u52AB\u532A\u5546\u961F\u730E\u624B", "Bandit Caravan Hunters", L"\u76D7\u8CCA\u968A\u5546\u730E\u6BBA\u968A" },
		{ "Snag-Ear Tracker", L"\u8C41\u8033\u8FFD\u8E2A\u8005", "Snag-Ear Tracker", L"\u88C2\u3051\u8033\u306E\u8FFD\u8DE1\u8005" },
		{ "Vengeance Scout", L"\u590D\u4EC7\u65A5\u5019", "Vengeance Scout", L"\u5831\u5FA9\u306E\u65A5\u5019" },
		{ "CARAVAN HUNTERS", L"\u5546\u961F\u730E\u624B", "CARAVAN HUNTERS", L"\u968A\u5546\u730E\u6BBA\u968A" },
		{ "HUNTING THE INFORMANT CARAVAN", L"\u6B63\u5728\u8FFD\u730E\u62A5\u4FE1\u5546\u961F", "HUNTING THE INFORMANT CARAVAN", L"\u60C5\u5831\u6E90\u306E\u968A\u5546\u3092\u8FFD\u8DE1\u4E2D" },
		{ "RETURNING FROM CARAVAN HUNT", L"\u5546\u961F\u730E\u6740\u540E\u8FD4\u8425", "RETURNING FROM CARAVAN HUNT", L"\u968A\u5546\u730E\u308A\u304B\u3089\u5E30\u55B6\u4E2D" },
		{ "SOURCE LOST - RETURNING TO CAMP", L"\u5931\u53BB\u76EE\u6807\u2014\u6B63\u5728\u8FD4\u8425", "SOURCE LOST - RETURNING TO CAMP", L"\u76EE\u6A19\u55AA\u5931\u2014\u5E30\u55B6\u4E2D" },
		{ "CARAVAN ESCAPED - RETURNING", L"\u5546\u961F\u5DF2\u9003\u8131\u2014\u6B63\u5728\u8FD4\u8425", "CARAVAN ESCAPED - RETURNING", L"\u968A\u5546\u9003\u8131\u2014\u5E30\u55B6\u4E2D" },
		{ "CARAVAN GUARD LINE LOST", L"\u5546\u961F\u62A4\u536B\u5168\u706D", "CARAVAN GUARD LINE LOST", L"\u968A\u5546\u8B77\u885B\u7DDA\u5D29\u58CA" },
		{ "CARAVAN BLOODIED - FLEEING", L"\u5546\u961F\u53D7\u521B\u2014\u6B63\u5728\u9003\u79BB", "CARAVAN BLOODIED - FLEEING", L"\u968A\u5546\u640D\u8017\u2014\u9003\u8D70\u4E2D" },
		{ "CARAVAN FLEEING THE HUNTERS", L"\u5546\u961F\u6B63\u9003\u79BB\u730E\u624B", "CARAVAN FLEEING THE HUNTERS", L"\u968A\u5546\u304C\u730E\u6BBA\u968A\u304B\u3089\u9003\u8D70\u4E2D" },
		{ "HUNTERS STOPPED - MOVING WOUNDED", L"\u730E\u624B\u5DF2\u88AB\u622A\u505C\u2014\u5546\u961F\u643A\u4F24\u5458\u524D\u8FDB", "HUNTERS STOPPED - MOVING WOUNDED", L"\u730E\u6BBA\u968A\u963B\u6B62\u2014\u8CA0\u50B7\u8005\u3068\u79FB\u52D5\u4E2D" },
		{ "HUNTERS STOPPED - CARAVAN MOVING", L"\u730E\u624B\u5DF2\u88AB\u622A\u505C\u2014\u5546\u961F\u7EE7\u7EED\u524D\u8FDB", "HUNTERS STOPPED - CARAVAN MOVING", L"\u730E\u6BBA\u968A\u963B\u6B62\u2014\u968A\u5546\u79FB\u52D5\u518D\u958B" },
		{ "INTERCEPT CARAVAN HUNTERS", L"\u62E6\u622A\u5546\u961F\u730E\u624B", "INTERCEPT CARAVAN HUNTERS", L"\u968A\u5546\u730E\u6BBA\u968A\u3092\u8FCE\u6483" },
		{ "HUNTING {target} / ETA {seconds}S / {condition}", L"\u8FFD\u730E{target} / {seconds}\u79D2\u540E\u63A5\u89E6 / {condition}", "HUNTING {target} / ETA {seconds}S / {condition}", L"{target}\u3092\u8FFD\u8DE1 / \u63A5\u89E6\u307E\u3067{seconds}\u79D2 / {condition}" },
		{ "SHORT_HUNT {seconds}S", L"\u8FFD\u730E {seconds}\u79D2", "HUNT {seconds}S", L"\u8FFD\u8DE1 {seconds}\u79D2" },
		{ "THE RETALIATION FORCE", L"\u62A5\u590D\u4E3B\u529B", "THE RETALIATION FORCE", L"\u5831\u5FA9\u672C\u968A" },
		{ "The retaliation force split off hunters to silence the source caravan.", L"\u62A5\u590D\u961F\u5206\u51FA\u730E\u624B\uFF0C\u8BD5\u56FE\u5C01\u9501\u62A5\u4FE1\u5546\u961F\u3002", "The retaliation force split off hunters to silence the source caravan.", L"\u5831\u5FA9\u968A\u304C\u60C5\u5831\u6E90\u306E\u968A\u5546\u3092\u53E3\u5C01\u3058\u3059\u308B\u730E\u6BBA\u968A\u3092\u5206\u96E2\u3055\u305B\u305F\u3002" },
		{ "{raiders} SPLIT OFF {members} HUNTERS TOWARD {caravan}. THE SETTLEMENT RAID CONTINUES: CHOOSE WHICH FRONT TO REACH. HUNTER ETA {seconds}S.", L"{raiders}\u5206\u51FA{members}\u540D\u730E\u624B\u8FFD\u5411{caravan}\u3002\u805A\u843D\u88AD\u51FB\u4ECD\u5728\u7EE7\u7EED\uFF1A\u4F60\u5FC5\u987B\u9009\u62E9\u8D76\u5F80\u54EA\u6761\u6218\u7EBF\u3002\u730E\u624B\u9884\u8BA1{seconds}\u79D2\u540E\u63A5\u89E6\u3002", "{raiders} SPLIT OFF {members} HUNTERS TOWARD {caravan}. THE SETTLEMENT RAID CONTINUES: CHOOSE WHICH FRONT TO REACH. HUNTER ETA {seconds}S.", L"{raiders}\u304C{members}\u540D\u306E\u730E\u6BBA\u968A\u3092{caravan}\u3078\u5206\u6D3E\u3057\u305F\u3002\u96C6\u843D\u8972\u6483\u3082\u7D99\u7D9A\u4E2D\u3060\u3002\u5411\u304B\u3046\u6226\u7DDA\u3092\u9078\u3079\u3002\u63A5\u89E6\u307E\u3067{seconds}\u79D2\u3002" },
		{ "YOU STOPPED {hunters} AND PROTECTED {caravan}. CARAVAN TRUST AND ROAD SECURITY IMPROVED; THE SETTLEMENT RAID STILL HAS ITS OWN OUTCOME.", L"\u4F60\u622A\u505C\u4E86{hunters}\u5E76\u4FDD\u4F4F{caravan}\u3002\u5546\u961F\u4FE1\u4EFB\u548C\u9053\u8DEF\u5B88\u5907\u4E0A\u5347\uFF1B\u805A\u843D\u6218\u7EBF\u4ECD\u4F1A\u72EC\u7ACB\u4EA7\u751F\u7ED3\u679C\u3002", "YOU STOPPED {hunters} AND PROTECTED {caravan}. CARAVAN TRUST AND ROAD SECURITY IMPROVED; THE SETTLEMENT RAID STILL HAS ITS OWN OUTCOME.", L"{hunters}\u3092\u963B\u6B62\u3057{caravan}\u3092\u5B88\u3063\u305F\u3002\u968A\u5546\u306E\u4FE1\u983C\u3068\u8857\u9053\u5B88\u5099\u304C\u5411\u4E0A\u3002\u96C6\u843D\u6226\u7DDA\u306F\u5225\u306B\u6C7A\u7740\u3059\u308B\u3002" },
		{ "{defender} STOPPED {hunters} BEFORE THEY REACHED {caravan}. THE SETTLEMENT RAID STILL CONTINUES.", L"{defender}\u5728{hunters}\u8FFD\u4E0A{caravan}\u524D\u5C06\u5176\u622A\u505C\u3002\u805A\u843D\u88AD\u51FB\u4ECD\u5728\u7EE7\u7EED\u3002", "{defender} STOPPED {hunters} BEFORE THEY REACHED {caravan}. THE SETTLEMENT RAID STILL CONTINUES.", L"{defender}\u304C{hunters}\u3092{caravan}\u5230\u9054\u524D\u306B\u963B\u6B62\u3057\u305F\u3002\u96C6\u843D\u8972\u6483\u306F\u306A\u304A\u7D99\u7D9A\u4E2D\u3002" },
		{ "{hunters} CAUGHT {caravan}: {losses} CASUALTIES, {crates} CARGO CRATES TAKEN. TRUST FELL; THE HUNTERS ARE RETURNING TO CAMP AND CAN STILL BE PURSUED.", L"{hunters}\u8FFD\u4E0A\u4E86{caravan}\uFF1A\u9020\u6210{losses}\u540D\u4F24\u4EA1\uFF0C\u62A2\u8D70{crates}\u7BB1\u8D27\u7269\u3002\u4FE1\u4EFB\u4E0B\u964D\uFF1B\u730E\u624B\u6B63\u8FD4\u56DE\u8425\u5730\uFF0C\u4ECD\u53EF\u8FFD\u51FB\u3002", "{hunters} CAUGHT {caravan}: {losses} CASUALTIES, {crates} CARGO CRATES TAKEN. TRUST FELL; THE HUNTERS ARE RETURNING TO CAMP AND CAN STILL BE PURSUED.", L"{hunters}\u304C{caravan}\u3092\u6355\u6349\u3002\u640D\u5BB3{losses}\u540D\u3001\u8CA8\u7269{crates}\u7BB1\u3092\u5F37\u596A\u3057\u305F\u3002\u4FE1\u983C\u304C\u4F4E\u4E0B\u3002\u730E\u6BBA\u968A\u306F\u5E30\u55B6\u4E2D\u3067\u3001\u307E\u3060\u8FFD\u6483\u3067\u304D\u308B\u3002" },
		{ "{caravan} REACHED SAFETY BEFORE {hunters}. THE HUNTERS ABANDONED THE CHASE; THE SETTLEMENT RAID CONTINUES.", L"{caravan}\u5728{hunters}\u8FFD\u4E0A\u524D\u62B5\u8FBE\u5B89\u5168\u533A\u3002\u730E\u624B\u5DF2\u653E\u5F03\u8FFD\u51FB\uFF1B\u805A\u843D\u88AD\u51FB\u4ECD\u5728\u7EE7\u7EED\u3002", "{caravan} REACHED SAFETY BEFORE {hunters}. THE HUNTERS ABANDONED THE CHASE; THE SETTLEMENT RAID CONTINUES.", L"{caravan}\u306F{hunters}\u3088\u308A\u5148\u306B\u5B89\u5168\u5730\u5E2F\u3078\u5230\u7740\u3002\u730E\u6BBA\u968A\u306F\u8FFD\u8DE1\u3092\u65AD\u5FF5\u3057\u305F\u304C\u3001\u96C6\u843D\u8972\u6483\u306F\u7D9A\u3044\u3066\u3044\u308B\u3002" },
		{ "{caravan} COMMITTED {members} GUARDS TO HELP YOU STOP ITS HUNTERS. THEIR CASUALTIES ARE PERSISTENT.", L"{caravan}\u6D3E\u51FA{members}\u540D\u62A4\u536B\u4E0E\u4F60\u5171\u540C\u62E6\u622A\u730E\u624B\u3002\u4ED6\u4EEC\u7684\u4F24\u4EA1\u4F1A\u6C38\u4E45\u5199\u56DE\u961F\u4F0D\u3002", "{caravan} COMMITTED {members} GUARDS TO HELP YOU STOP ITS HUNTERS. THEIR CASUALTIES ARE PERSISTENT.", L"{caravan}\u304C\u8B77\u885B{members}\u540D\u3092\u6295\u5165\u3057\u3001\u730E\u6BBA\u968A\u306E\u963B\u6B62\u306B\u52A0\u308F\u3063\u305F\u3002\u640D\u8017\u306F\u968A\u306B\u6C38\u7D9A\u3059\u308B\u3002" },
		{ "{caravan} GUARDS ARE HOLDING THE LINE WITH YOU.", L"{caravan}\u7684\u62A4\u536B\u6B63\u548C\u4F60\u4E00\u8D77\u575A\u5B88\u9632\u7EBF\u3002", "{caravan} GUARDS ARE HOLDING THE LINE WITH YOU.", L"{caravan}\u306E\u8B77\u885B\u304C\u3042\u306A\u305F\u3068\u5171\u306B\u6226\u7DDA\u3092\u652F\u3048\u3066\u3044\u308B\u3002" },
		{ "YOU WITHDREW. {caravan} HAS {alive}/{committed} GUARDS LEFT AND IS FLEEING; THE HUNTERS CONTINUE THE CHASE.", L"\u4F60\u5DF2\u64A4\u9000\u3002{caravan}\u7684\u62A4\u536B\u4EC5\u5269{alive}/{committed}\u4EBA\uFF0C\u6B63\u5728\u9003\u79BB\uFF1B\u730E\u624B\u4ECD\u5728\u8FFD\u51FB\u3002", "YOU WITHDREW. {caravan} HAS {alive}/{committed} GUARDS LEFT AND IS FLEEING; THE HUNTERS CONTINUE THE CHASE.", L"\u3042\u306A\u305F\u306F\u64A4\u9000\u3057\u305F\u3002{caravan}\u306E\u8B77\u885B\u306F{alive}/{committed}\u540D\u3067\u9003\u8D70\u4E2D\u3002\u730E\u6BBA\u968A\u306F\u8FFD\u8DE1\u3092\u7D9A\u3051\u308B\u3002" },
		{ "{caravan} SURVIVED WITH {alive}/{committed} GUARDS. CASUALTIES {losses}; IT RESUMED THE ROUTE WHILE THE SETTLEMENT FRONT CONTINUED.", L"{caravan}\u5C1A\u6709{alive}/{committed}\u540D\u62A4\u536B\u5E78\u5B58\uFF0C\u4F24\u4EA1{losses}\u4EBA\u3002\u5546\u961F\u5DF2\u91CD\u8FD4\u8DEF\u7EBF\uFF0C\u805A\u843D\u6218\u7EBF\u4ECD\u5728\u7EE7\u7EED\u3002", "{caravan} SURVIVED WITH {alive}/{committed} GUARDS. CASUALTIES {losses}; IT RESUMED THE ROUTE WHILE THE SETTLEMENT FRONT CONTINUED.", L"{caravan}\u306F\u8B77\u885B{alive}/{committed}\u540D\u3067\u751F\u9084\u3002\u640D\u8017{losses}\u540D\u3002\u968A\u5546\u306F\u79FB\u52D5\u3092\u518D\u958B\u3057\u3001\u96C6\u843D\u6226\u7DDA\u306F\u306A\u304A\u7D99\u7D9A\u4E2D\u3002" }
		,{ "CAPTOR", L"\u4FD8\u864F\u62BC\u9001\u8005", "CAPTOR", L"\u6355\u865C\u8B77\u9001\u8005" }
		,{ "CARRYING CAPTIVE TO CAMP", L"\u6B63\u62BC\u9001\u4FD8\u864F\u8FD4\u56DE\u8425\u5730", "CARRYING CAPTIVE TO CAMP", L"\u6355\u865C\u3092\u91CE\u55B6\u5730\u3078\u8B77\u9001\u4E2D" }
		,{ "GUARDING CAPTIVE FOR INTERROGATION", L"\u6B63\u770B\u5B88\u5F85\u5BA1\u4FD8\u864F", "GUARDING CAPTIVE FOR INTERROGATION", L"\u5C0B\u554F\u307E\u3067\u6355\u865C\u3092\u8B66\u5099\u4E2D" }
		,{ "RAIDING WITH STOLEN INTELLIGENCE", L"\u5229\u7528\u7A83\u53D6\u60C5\u62A5\u51FA\u51FB", "RAIDING WITH STOLEN INTELLIGENCE", L"\u596A\u3063\u305F\u60C5\u5831\u3067\u8972\u6483\u4E2D" }
		,{ "CAPTIVE INFORMANTS", L"\u88AB\u4FD8\u62A5\u4FE1\u4EBA", "CAPTIVE INFORMANTS", L"\u6355\u3089\u308F\u308C\u305F\u60C5\u5831\u63D0\u4F9B\u8005" }
		,{ "INTERROGATION ETA", L"\u5BA1\u8BAF\u7ED3\u675F", "INTERROGATION ETA", L"\u5C0B\u554F\u5B8C\u4E86" }
		,{ "RESCUE CAPTIVE INFORMANT", L"\u8425\u6551\u88AB\u4FD8\u62A5\u4FE1\u4EBA", "RESCUE CAPTIVE INFORMANT", L"\u6355\u3089\u308F\u308C\u305F\u60C5\u5831\u63D0\u4F9B\u8005\u3092\u6551\u51FA" }
		,{ "{captives} CAPTIVE INFORMANTS / RETURN ETA {seconds}S / {condition}", L"{captives}\u540D\u88AB\u4FD8\u62A5\u4FE1\u4EBA / {seconds}\u79D2\u540E\u5F52\u8425 / {condition}", "{captives} CAPTIVE INFORMANTS / RETURN ETA {seconds}S / {condition}", L"\u6355\u865C\u306E\u60C5\u5831\u63D0\u4F9B\u8005{captives}\u540D / \u5E30\u55B6\u307E\u3067{seconds}\u79D2 / {condition}" }
		,{ "{captives} CAPTIVE INFORMANTS / INTERROGATION {seconds}S / {condition}", L"{captives}\u540D\u88AB\u4FD8\u62A5\u4FE1\u4EBA / \u5BA1\u8BAF\u5269\u4F59{seconds}\u79D2 / {condition}", "{captives} CAPTIVE INFORMANTS / INTERROGATION {seconds}S / {condition}", L"\u6355\u865C\u306E\u60C5\u5831\u63D0\u4F9B\u8005{captives}\u540D / \u5C0B\u554F\u307E\u3067{seconds}\u79D2 / {condition}" }
		,{ "SHORT_CAPTIVE {captives} / {seconds}S", L"\u4FD8 {captives} / {seconds}\u79D2", "SHORT_CAPTIVE {captives} / {seconds}S", L"\u6355\u865C {captives} / {seconds}\u79D2" }
		,{ "YOU RESCUED {captives} INFORMANT FROM {captors}. {caravan} TRUST AND ROAD SECURITY IMPROVED.", L"\u4F60\u4ECE{captors}\u624B\u4E2D\u6551\u56DE{captives}\u540D\u62A5\u4FE1\u4EBA\u3002{caravan}\u7684\u4FE1\u4EFB\u4E0E\u9053\u8DEF\u5B88\u5907\u63D0\u5347\u3002", "YOU RESCUED {captives} INFORMANT FROM {captors}. {caravan} TRUST AND ROAD SECURITY IMPROVED.", L"{captors}\u304B\u3089\u60C5\u5831\u63D0\u4F9B\u8005{captives}\u540D\u3092\u6551\u51FA\u3057\u305F\u3002{caravan}\u306E\u4FE1\u983C\u3068\u8857\u9053\u5B88\u5099\u304C\u5411\u4E0A\u3002" }
		,{ "{defender} RESCUED {captives} INFORMANT FROM {captors}; {caravan} CAN CONTINUE WITHOUT OWING YOU THE CREDIT.", L"{defender}\u4ECE{captors}\u624B\u4E2D\u6551\u56DE{captives}\u540D\u62A5\u4FE1\u4EBA\uFF1B{caravan}\u5F97\u4EE5\u7EE7\u7EED\u524D\u8FDB\uFF0C\u4F46\u8FD9\u4EFD\u529F\u52B3\u4E0D\u5C5E\u4E8E\u4F60\u3002", "{defender} RESCUED {captives} INFORMANT FROM {captors}; {caravan} CAN CONTINUE WITHOUT OWING YOU THE CREDIT.", L"{defender}\u304C{captors}\u304B\u3089\u60C5\u5831\u63D0\u4F9B\u8005{captives}\u540D\u3092\u6551\u51FA\u3002{caravan}\u306F\u9032\u3081\u308B\u304C\u3001\u529F\u7E3E\u306F\u3042\u306A\u305F\u306E\u3082\u306E\u3067\u306F\u306A\u3044\u3002" }
		,{ "{captors} DELIVERED {captives} INFORMANT TO {camp}. {guards} GUARDS JOINED; RAID THE CAMP WITHIN {seconds}S BEFORE THE INTERROGATION ENDS.", L"{captors}\u628A{captives}\u540D\u62A5\u4FE1\u4EBA\u62BC\u5230{camp}\u3002{guards}\u540D\u5B88\u536B\u52A0\u5165\uFF1B\u8BF7\u5728{seconds}\u79D2\u5185\u653B\u5165\u8425\u5730\u963B\u6B62\u5BA1\u8BAF\u3002", "{captors} DELIVERED {captives} INFORMANT TO {camp}. {guards} GUARDS JOINED; RAID THE CAMP WITHIN {seconds}S BEFORE THE INTERROGATION ENDS.", L"{captors}\u304C\u60C5\u5831\u63D0\u4F9B\u8005{captives}\u540D\u3092{camp}\u3078\u9023\u884C\u3002\u5B88\u5175{guards}\u540D\u304C\u52A0\u308F\u3063\u305F\u3002{seconds}\u79D2\u4EE5\u5185\u306B\u91CE\u55B6\u5730\u3092\u8972\u6483\u3057\u5C0B\u554F\u3092\u6B62\u3081\u3088\u3002" }
		,{ "{captors} FINISHED INTERROGATING THE CAPTURED INFORMANT. CARAVAN TRUST FELL; ROUTE DANGER AND ENEMY READINESS INCREASED.", L"{captors}\u5B8C\u6210\u4E86\u5BF9\u88AB\u4FD8\u62A5\u4FE1\u4EBA\u7684\u5BA1\u8BAF\u3002\u5546\u961F\u4FE1\u4EFB\u4E0B\u964D\uFF1B\u9053\u8DEF\u5371\u9669\u4E0E\u654C\u65B9\u6218\u5907\u4E0A\u5347\u3002", "{captors} FINISHED INTERROGATING THE CAPTURED INFORMANT. CARAVAN TRUST FELL; ROUTE DANGER AND ENEMY READINESS INCREASED.", L"{captors}\u304C\u6355\u865C\u306E\u60C5\u5831\u63D0\u4F9B\u8005\u3078\u306E\u5C0B\u554F\u3092\u5B8C\u4E86\u3002\u968A\u5546\u306E\u4FE1\u983C\u304C\u4F4E\u4E0B\u3057\u3001\u8857\u9053\u306E\u5371\u967A\u3068\u6575\u306E\u6226\u5099\u304C\u4E0A\u6607\u3057\u305F\u3002" }
		,{ "A BOUND CARAVAN INFORMANT IS HELD BEHIND THE ENEMY LINE. DEFEAT THE CAPTORS OR ACCEPT THEIR SURRENDER TO FREE THEM.", L"\u4E00\u540D\u88AB\u7ED1\u7684\u5546\u961F\u62A5\u4FE1\u4EBA\u5C31\u5728\u654C\u9635\u540E\u65B9\u3002\u51FB\u8D25\u62BC\u9001\u8005\u6216\u63A5\u53D7\u5176\u6295\u964D\u5373\u53EF\u6551\u4EBA\u3002", "A BOUND CARAVAN INFORMANT IS HELD BEHIND THE ENEMY LINE. DEFEAT THE CAPTORS OR ACCEPT THEIR SURRENDER TO FREE THEM.", L"\u7E1B\u3089\u308C\u305F\u968A\u5546\u306E\u60C5\u5831\u63D0\u4F9B\u8005\u304C\u6575\u9663\u5F8C\u65B9\u306B\u3044\u308B\u3002\u8B77\u9001\u8005\u3092\u5012\u3059\u304B\u964D\u4F0F\u3092\u53D7\u3051\u5165\u308C\u3066\u6551\u51FA\u305B\u3088\u3002" }
		,{ "YOU ACCEPTED {survivors} SURRENDERING ENEMIES. THEY DISARMED; {captives} CAPTURED INFORMANT WAS FREED AND WILL RETURN TO THE CARAVAN.", L"\u4F60\u63A5\u53D7\u4E86{survivors}\u540D\u654C\u4EBA\u7684\u6295\u964D\u3002\u4ED6\u4EEC\u5DF2\u89E3\u9664\u6B66\u88C5\uFF1B\u6551\u51FA\u7684{captives}\u540D\u62A5\u4FE1\u4EBA\u5C06\u8FD4\u56DE\u5546\u961F\u3002", "YOU ACCEPTED {survivors} SURRENDERING ENEMIES. THEY DISARMED; {captives} CAPTURED INFORMANT WAS FREED AND WILL RETURN TO THE CARAVAN.", L"\u6295\u964D\u3057\u305F\u6575{survivors}\u540D\u3092\u53D7\u3051\u5165\u308C\u305F\u3002\u6B66\u88C5\u89E3\u9664\u3055\u308C\u3001\u6551\u51FA\u3055\u308C\u305F\u60C5\u5831\u63D0\u4F9B\u8005{captives}\u540D\u306F\u968A\u5546\u3078\u623B\u308B\u3002" }
		,{ "{hunters} CAUGHT {caravan}: {wounded} WOUNDED, {captives} INFORMANT CAPTURED, {crates} CARGO CRATES TAKEN. TRUST FELL; PURSUE THEM BEFORE THE CAMP INTERROGATION.", L"{hunters}\u8FFD\u4E0A\u4E86{caravan}\uFF1A{wounded}\u4EBA\u53D7\u4F24\uFF0C{captives}\u540D\u62A5\u4FE1\u4EBA\u88AB\u4FD8\uFF0C{crates}\u7BB1\u8D27\u7269\u88AB\u593A\u3002\u4FE1\u4EFB\u4E0B\u964D\uFF1B\u8BF7\u5728\u8425\u5730\u5BA1\u8BAF\u524D\u8FFD\u4E0A\u4ED6\u4EEC\u3002", "{hunters} CAUGHT {caravan}: {wounded} WOUNDED, {captives} INFORMANT CAPTURED, {crates} CARGO CRATES TAKEN. TRUST FELL; PURSUE THEM BEFORE THE CAMP INTERROGATION.", L"{hunters}\u304C{caravan}\u3092\u6355\u6349\u3002\u8CA0\u50B7{wounded}\u540D\u3001\u60C5\u5831\u63D0\u4F9B\u8005{captives}\u540D\u304C\u6355\u865C\u3068\u306A\u308A\u3001\u8CA8\u7269{crates}\u7BB1\u3092\u596A\u308F\u308C\u305F\u3002\u4FE1\u983C\u304C\u4F4E\u4E0B\u3002\u91CE\u55B6\u5730\u3067\u5C0B\u554F\u3055\u308C\u308B\u524D\u306B\u8FFD\u6483\u305B\u3088\u3002" }
		,{ "STOLEN-INTEL AMBUSHERS", L"\u7A83\u53D6\u60C5\u62A5\u7684\u4F0F\u51FB\u961F", "STOLEN-INTEL AMBUSHERS", L"\u596A\u53D6\u60C5\u5831\u306E\u5F85\u3061\u4F0F\u305B\u968A" }
		,{ "AMBUSH TARGET", L"\u4F0F\u51FB\u76EE\u6807", "AMBUSH TARGET", L"\u5F85\u3061\u4F0F\u305B\u76EE\u6A19" }
		,{ "DISRUPT STOLEN-INTEL AMBUSH", L"\u7834\u574F\u60C5\u62A5\u4F0F\u51FB", "DISRUPT STOLEN-INTEL AMBUSH", L"\u60C5\u5831\u5F85\u3061\u4F0F\u305B\u3092\u963B\u6B62" }
		,{ "WARN OF STOLEN-INTEL AMBUSH", L"\u8B66\u544A\u60C5\u62A5\u4F0F\u51FB", "WARN OF STOLEN-INTEL AMBUSH", L"\u60C5\u5831\u5F85\u3061\u4F0F\u305B\u3092\u8B66\u544A" }
		,{ "CHECK REROUTED CARAVAN", L"\u67E5\u770B\u6539\u9053\u5546\u961F", "CHECK REROUTED CARAVAN", L"\u8FC2\u56DE\u4E2D\u306E\u968A\u5546\u3092\u78BA\u8A8D" }
		,{ "CARAVAN REROUTING", L"\u5546\u961F\u6B63\u5728\u6539\u9053", "CARAVAN REROUTING", L"\u968A\u5546\u8FC2\u56DE\u4E2D" }
		,{ "CARAVAN AMBUSH WARNING", L"\u5546\u961F\u4F0F\u51FB\u8B66\u62A5", "CARAVAN AMBUSH WARNING", L"\u968A\u5546\u5F85\u3061\u4F0F\u305B\u8B66\u5831" }
		,{ "AMBUSH WINDOW", L"\u4F0F\u51FB\u7A97\u53E3", "AMBUSH WINDOW", L"\u5F85\u3061\u4F0F\u305B\u671F\u9650" }
		,{ "AMBUSH SETUP ETA", L"\u4F0F\u51FB\u5C31\u4F4D\u5012\u8BA1\u65F6", "AMBUSH SETUP ETA", L"\u5F85\u3061\u4F0F\u305B\u6E96\u5099\u307E\u3067" }
		,{ "MOVING TO STOLEN-INTEL AMBUSH", L"\u6B63\u524D\u5F80\u60C5\u62A5\u4F0F\u51FB\u70B9", "MOVING TO STOLEN-INTEL AMBUSH", L"\u60C5\u5831\u5F85\u3061\u4F0F\u305B\u5730\u70B9\u3078\u79FB\u52D5\u4E2D" }
		,{ "MOVING TO STALE AMBUSH - TARGET REROUTED", L"\u6B63\u524D\u5F80\u5931\u6548\u4F0F\u51FB\u70B9 - \u76EE\u6807\u5DF2\u6539\u9053", "MOVING TO STALE AMBUSH - TARGET REROUTED", L"\u7121\u52B9\u306A\u5F85\u3061\u4F0F\u305B\u5730\u70B9\u3078\u79FB\u52D5\u4E2D - \u76EE\u6A19\u306F\u8FC2\u56DE\u6E08\u307F" }
		,{ "STALE AMBUSH READY - TARGET REROUTED", L"\u5931\u6548\u4F0F\u51FB\u5DF2\u5C31\u4F4D - \u76EE\u6807\u5DF2\u6539\u9053", "STALE AMBUSH READY - TARGET REROUTED", L"\u7121\u52B9\u306A\u5F85\u3061\u4F0F\u305B\u6E96\u5099\u5B8C\u4E86 - \u76EE\u6A19\u306F\u8FC2\u56DE\u6E08\u307F" }
		,{ "STOLEN-INTEL AMBUSH READY", L"\u60C5\u62A5\u4F0F\u51FB\u5DF2\u5C31\u4F4D", "STOLEN-INTEL AMBUSH READY", L"\u60C5\u5831\u5F85\u3061\u4F0F\u305B\u6E96\u5099\u5B8C\u4E86" }
		,{ "STALE AMBUSH - TARGET REROUTED", L"\u5931\u6548\u4F0F\u51FB - \u76EE\u6807\u5DF2\u6539\u9053", "STALE AMBUSH - TARGET REROUTED", L"\u7121\u52B9\u306A\u5F85\u3061\u4F0F\u305B - \u76EE\u6A19\u306F\u8FC2\u56DE\u6E08\u307F" }
		,{ "WARNED - TAKING SOUTH BYPASS", L"\u5DF2\u83B7\u8B66\u544A - \u6B63\u8D70\u5357\u90E8\u7ED5\u884C\u9053", "WARNED - TAKING SOUTH BYPASS", L"\u8B66\u544A\u6E08\u307F - \u5357\u306E\u8FC2\u56DE\u8DEF\u3092\u79FB\u52D5\u4E2D" }
		,{ "WARNED - SHELTERING BEFORE DEPARTURE", L"\u5DF2\u83B7\u8B66\u544A - \u51FA\u53D1\u524D\u6B63\u5728\u907F\u96BE", "WARNED - SHELTERING BEFORE DEPARTURE", L"\u8B66\u544A\u6E08\u307F - \u51FA\u767A\u524D\u306B\u907F\u96E3\u4E2D" }
		,{ "AMBUSH COMPLETE - RETURNING TO CAMP", L"\u4F0F\u51FB\u5B8C\u6210 - \u6B63\u8FD4\u56DE\u8425\u5730", "AMBUSH COMPLETE - RETURNING TO CAMP", L"\u5F85\u3061\u4F0F\u305B\u5B8C\u4E86 - \u91CE\u55B6\u5730\u3078\u5E30\u9084\u4E2D" }
		,{ "AMBUSH TARGET LOST - RETURNING", L"\u4F0F\u51FB\u76EE\u6807\u4E22\u5931 - \u6B63\u5728\u8FD4\u56DE", "AMBUSH TARGET LOST - RETURNING", L"\u5F85\u3061\u4F0F\u305B\u76EE\u6A19\u3092\u55AA\u5931 - \u5E30\u9084\u4E2D" }
		,{ "REROUTE SUCCEEDED - RETURNING EMPTY", L"\u6539\u9053\u6210\u529F - \u654C\u4EBA\u7A7A\u624B\u8FD4\u56DE", "REROUTE SUCCEEDED - RETURNING EMPTY", L"\u8FC2\u56DE\u6210\u529F - \u6575\u306F\u624B\u3076\u3089\u3067\u5E30\u9084\u4E2D" }
		,{ "AMBUSH WINDOW EXPIRED - RETURNING", L"\u4F0F\u51FB\u7A97\u53E3\u5DF2\u8FC7 - \u6B63\u5728\u8FD4\u56DE", "AMBUSH WINDOW EXPIRED - RETURNING", L"\u5F85\u3061\u4F0F\u305B\u671F\u9650\u7D42\u4E86 - \u5E30\u9084\u4E2D" }
		,{ "PLAYER DRIVEN OFF - STALE AMBUSH CONTINUES", L"\u73A9\u5BB6\u88AB\u51FB\u9000 - \u5931\u6548\u4F0F\u51FB\u4ECD\u5728\u7EE7\u7EED", "PLAYER DRIVEN OFF - STALE AMBUSH CONTINUES", L"\u30D7\u30EC\u30A4\u30E4\u30FC\u3092\u6483\u9000 - \u7121\u52B9\u306A\u5F85\u3061\u4F0F\u305B\u3092\u7D99\u7D9A" }
		,{ "PLAYER DRIVEN OFF - AMBUSH STILL READY", L"\u73A9\u5BB6\u88AB\u51FB\u9000 - \u4F0F\u51FB\u4ECD\u5DF2\u5C31\u4F4D", "PLAYER DRIVEN OFF - AMBUSH STILL READY", L"\u30D7\u30EC\u30A4\u30E4\u30FC\u3092\u6483\u9000 - \u5F85\u3061\u4F0F\u305B\u306F\u4ECD\u7136\u6E96\u5099\u5B8C\u4E86" }
		,{ "PLAYER DRIVEN OFF - MARCHING TO AMBUSH", L"\u73A9\u5BB6\u88AB\u51FB\u9000 - \u6B63\u524D\u5F80\u4F0F\u51FB\u70B9", "PLAYER DRIVEN OFF - MARCHING TO AMBUSH", L"\u30D7\u30EC\u30A4\u30E4\u30FC\u3092\u6483\u9000 - \u5F85\u3061\u4F0F\u305B\u5730\u70B9\u3078\u9032\u8ECD\u4E2D" }
		,{ "CARAVAN FLEEING THE AMBUSH", L"\u5546\u961F\u6B63\u9003\u79BB\u4F0F\u51FB", "CARAVAN FLEEING THE AMBUSH", L"\u968A\u5546\u306F\u5F85\u3061\u4F0F\u305B\u304B\u3089\u9003\u8D70\u4E2D" }
		,{ "THREAT STOPPED - MOVING WOUNDED", L"\u5A01\u80C1\u5DF2\u963B\u6B62 - \u6B63\u8F6C\u79FB\u4F24\u5458", "THREAT STOPPED - MOVING WOUNDED", L"\u8105\u5A01\u3092\u963B\u6B62 - \u8CA0\u50B7\u8005\u3092\u642C\u9001\u4E2D" }
		,{ "AMBUSH BROKEN - CARAVAN MOVING", L"\u4F0F\u51FB\u5DF2\u7834 - \u5546\u961F\u7EE7\u7EED\u524D\u8FDB", "AMBUSH BROKEN - CARAVAN MOVING", L"\u5F85\u3061\u4F0F\u305B\u3092\u7834\u308A - \u968A\u5546\u306F\u79FB\u52D5\u518D\u958B" }
		,{ "STALE AMBUSH FOR {target} / TARGET REROUTED / WAIT {seconds}S / {condition}", L"\u5BF9{target}\u7684\u5931\u6548\u4F0F\u51FB / \u76EE\u6807\u5DF2\u6539\u9053 / \u7B49\u5F85{seconds}\u79D2 / {condition}", "STALE AMBUSH FOR {target} / TARGET REROUTED / WAIT {seconds}S / {condition}", L"{target}\u3078\u306E\u7121\u52B9\u306A\u5F85\u3061\u4F0F\u305B / \u76EE\u6A19\u306F\u8FC2\u56DE\u6E08\u307F / \u5F85\u6A5F{seconds}\u79D2 / {condition}" }
		,{ "AMBUSH READY FOR {target} / WINDOW {seconds}S / {condition}", L"\u5BF9{target}\u7684\u4F0F\u51FB\u5DF2\u5C31\u4F4D / \u7A97\u53E3{seconds}\u79D2 / {condition}", "AMBUSH READY FOR {target} / WINDOW {seconds}S / {condition}", L"{target}\u3078\u306E\u5F85\u3061\u4F0F\u305B\u6E96\u5099\u5B8C\u4E86 / \u671F\u9650{seconds}\u79D2 / {condition}" }
		,{ "MOVING TO STALE AMBUSH FOR {target} / ETA {seconds}S / {condition}", L"\u6B63\u524D\u5F80\u9488\u5BF9{target}\u7684\u5931\u6548\u4F0F\u51FB\u70B9 / {seconds}\u79D2\u540E\u5230\u8FBE / {condition}", "MOVING TO STALE AMBUSH FOR {target} / ETA {seconds}S / {condition}", L"{target}\u3078\u306E\u7121\u52B9\u306A\u5F85\u3061\u4F0F\u305B\u5730\u70B9\u3078\u79FB\u52D5 / \u5230\u7740{seconds}\u79D2 / {condition}" }
		,{ "MOVING TO AMBUSH {target} / SETUP ETA {seconds}S / {condition}", L"\u6B63\u524D\u5F80\u4F0F\u51FB{target} / {seconds}\u79D2\u540E\u5C31\u4F4D / {condition}", "MOVING TO AMBUSH {target} / SETUP ETA {seconds}S / {condition}", L"{target}\u306E\u5F85\u3061\u4F0F\u305B\u3078\u79FB\u52D5 / \u6E96\u5099\u307E\u3067{seconds}\u79D2 / {condition}" }
		,{ "REROUTING FROM STOLEN-INTEL AMBUSH / ENEMY WAIT {seconds}S / {condition}", L"\u6B63\u7ED5\u5F00\u60C5\u62A5\u4F0F\u51FB / \u654C\u4EBA\u7B49\u5F85{seconds}\u79D2 / {condition}", "REROUTING FROM STOLEN-INTEL AMBUSH / ENEMY WAIT {seconds}S / {condition}", L"\u60C5\u5831\u5F85\u3061\u4F0F\u305B\u3092\u8FC2\u56DE\u4E2D / \u6575\u306E\u5F85\u6A5F{seconds}\u79D2 / {condition}" }
		,{ "STOLEN-INTEL AMBUSH TARGET / WARN OR DEFEND WITHIN {seconds}S / {condition}", L"\u60C5\u62A5\u4F0F\u51FB\u76EE\u6807 / \u8BF7\u5728{seconds}\u79D2\u5185\u8B66\u544A\u6216\u9632\u5B88 / {condition}", "STOLEN-INTEL AMBUSH TARGET / WARN OR DEFEND WITHIN {seconds}S / {condition}", L"\u60C5\u5831\u5F85\u3061\u4F0F\u305B\u306E\u76EE\u6A19 / {seconds}\u79D2\u4EE5\u5185\u306B\u8B66\u544A\u307E\u305F\u306F\u9632\u885B / {condition}" }
		,{ "SHORT_REROUTE {seconds}S", L"\u6539\u9053 {seconds}\u79D2", "SHORT_REROUTE {seconds}S", L"\u8FC2\u56DE {seconds}\u79D2" }
		,{ "SHORT_WARN {seconds}S", L"\u8B66\u544A {seconds}\u79D2", "SHORT_WARN {seconds}S", L"\u8B66\u544A {seconds}\u79D2" }
		,{ "SHORT_AMBUSH {seconds}S", L"\u4F0F\u51FB {seconds}\u79D2", "SHORT_AMBUSH {seconds}S", L"\u5F85\u3061\u4F0F\u305B {seconds}\u79D2" }
		,{ "SHORT_SETUP {seconds}S", L"\u5C31\u4F4D {seconds}\u79D2", "SHORT_SETUP {seconds}S", L"\u6E96\u5099 {seconds}\u79D2" }
		,{ "{ambushers} ARE MARCHING TO AMBUSH {caravan} USING STOLEN ROUTE INTELLIGENCE. INTERCEPT THEM OR CATCH THE CARAVAN AND WARN IT BEFORE {seconds}S.", L"{ambushers}\u6B63\u5229\u7528\u7A83\u53D6\u7684\u8DEF\u7EBF\u60C5\u62A5\u524D\u5F80\u4F0F\u51FB{caravan}\u3002\u8BF7\u62E6\u622A\u4ED6\u4EEC\uFF0C\u6216\u5728{seconds}\u79D2\u5185\u8FFD\u4E0A\u5546\u961F\u53D1\u51FA\u8B66\u544A\u3002", "{ambushers} ARE MARCHING TO AMBUSH {caravan} USING STOLEN ROUTE INTELLIGENCE. INTERCEPT THEM OR CATCH THE CARAVAN AND WARN IT BEFORE {seconds}S.", L"{ambushers}\u304C\u596A\u3063\u305F\u7D4C\u8DEF\u60C5\u5831\u3092\u4F7F\u3044{caravan}\u306E\u5F85\u3061\u4F0F\u305B\u3078\u9032\u8ECD\u4E2D\u3002\u8FCE\u6483\u3059\u308B\u304B\u3001{seconds}\u79D2\u4EE5\u5185\u306B\u968A\u5546\u306B\u8FFD\u3044\u4ED8\u3044\u3066\u8B66\u544A\u305B\u3088\u3002" }
		,{ "YOU WARNED {caravan}. IT SPENT EMERGENCY SUPPLIES AND IS PHYSICALLY TAKING THE SOUTH BYPASS; {ambushers} STILL HAVE TO REACH AND WAIT AT THE STALE AMBUSH. TRUST {trust}.", L"\u4F60\u8B66\u544A\u4E86{caravan}\u3002\u5B83\u6D88\u8017\u5E94\u6025\u8865\u7ED9\uFF0C\u5E76\u5B9E\u9645\u8F6C\u5411\u5357\u90E8\u7ED5\u884C\u9053\uFF1B{ambushers}\u4ECD\u5FC5\u987B\u5230\u8FBE\u65E7\u4F0F\u51FB\u70B9\u7B49\u5F85\u3002\u4FE1\u4EFB{trust}\u3002", "YOU WARNED {caravan}. IT SPENT EMERGENCY SUPPLIES AND IS PHYSICALLY TAKING THE SOUTH BYPASS; {ambushers} STILL HAVE TO REACH AND WAIT AT THE STALE AMBUSH. TRUST {trust}.", L"{caravan}\u306B\u8B66\u544A\u3057\u305F\u3002\u968A\u5546\u306F\u7DCA\u6025\u7269\u8CC7\u3092\u6D88\u8CBB\u3057\u3001\u5B9F\u969B\u306B\u5357\u306E\u8FC2\u56DE\u8DEF\u3078\u5411\u304B\u3046\u3002{ambushers}\u306F\u4ECD\u7136\u3001\u65E7\u5F85\u3061\u4F0F\u305B\u5730\u70B9\u3078\u5230\u7740\u3057\u5F85\u3064\u5FC5\u8981\u304C\u3042\u308B\u3002\u4FE1\u983C{trust}\u3002" }
		,{ "YOU WARNED {caravan}. IT SPENT EMERGENCY SUPPLIES AND IS PHYSICALLY RETREATING TO A SAFE GATE; {ambushers} STILL HAVE TO WAIT AT THE STALE AMBUSH. TRUST {trust}.", L"\u4F60\u8B66\u544A\u4E86{caravan}\u3002\u5B83\u6D88\u8017\u5E94\u6025\u8865\u7ED9\uFF0C\u5E76\u6B63\u5B9E\u9645\u64A4\u5411\u5B89\u5168\u95E8\uFF1B{ambushers}\u4ECD\u5FC5\u987B\u5728\u65E7\u4F0F\u51FB\u70B9\u7B49\u5F85\u3002\u4FE1\u4EFB{trust}\u3002", "YOU WARNED {caravan}. IT SPENT EMERGENCY SUPPLIES AND IS PHYSICALLY RETREATING TO A SAFE GATE; {ambushers} STILL HAVE TO WAIT AT THE STALE AMBUSH. TRUST {trust}.", L"{caravan}\u306B\u8B66\u544A\u3057\u305F\u3002\u968A\u5546\u306F\u7DCA\u6025\u7269\u8CC7\u3092\u6D88\u8CBB\u3057\u3001\u5B9F\u969B\u306B\u5B89\u5168\u306A\u9580\u3078\u9000\u907F\u4E2D\u3002{ambushers}\u306F\u4ECD\u7136\u65E7\u5F85\u3061\u4F0F\u305B\u3067\u5F85\u3064\u5FC5\u8981\u304C\u3042\u308B\u3002\u4FE1\u983C{trust}\u3002" }
		,{ "YOU STOPPED {ambushers} BEFORE THEY COULD SPRING THE STOLEN-INTEL AMBUSH ON {caravan}. ROUTE SECURITY IMPROVED; TRUST {trust}.", L"\u4F60\u5728{ambushers}\u5BF9{caravan}\u53D1\u52A8\u60C5\u62A5\u4F0F\u51FB\u524D\u963B\u6B62\u4E86\u4ED6\u4EEC\u3002\u8DEF\u7EBF\u5B89\u5168\u63D0\u5347\uFF1B\u4FE1\u4EFB{trust}\u3002", "YOU STOPPED {ambushers} BEFORE THEY COULD SPRING THE STOLEN-INTEL AMBUSH ON {caravan}. ROUTE SECURITY IMPROVED; TRUST {trust}.", L"{ambushers}\u304C{caravan}\u3078\u60C5\u5831\u5F85\u3061\u4F0F\u305B\u3092\u4ED5\u639B\u3051\u308B\u524D\u306B\u963B\u6B62\u3057\u305F\u3002\u7D4C\u8DEF\u306E\u5B89\u5168\u304C\u5411\u4E0A\u3002\u4FE1\u983C{trust}\u3002" }
		,{ "{ambushers} SPRANG THE STOLEN-INTEL AMBUSH ON {caravan}. THE CARAVAN SUFFERED REAL LOSSES AND FLED; TRUST {trust}. PURSUE ANY RAIDERS CARRYING CARGO.", L"{ambushers}\u5BF9{caravan}\u53D1\u52A8\u4E86\u60C5\u62A5\u4F0F\u51FB\u3002\u5546\u961F\u906D\u53D7\u5B9E\u9645\u635F\u5931\u5E76\u9003\u79BB\uFF1B\u4FE1\u4EFB{trust}\u3002\u8FFD\u51FB\u643A\u5E26\u8D27\u7269\u7684\u88AD\u51FB\u8005\u3002", "{ambushers} SPRANG THE STOLEN-INTEL AMBUSH ON {caravan}. THE CARAVAN SUFFERED REAL LOSSES AND FLED; TRUST {trust}. PURSUE ANY RAIDERS CARRYING CARGO.", L"{ambushers}\u304C{caravan}\u306B\u60C5\u5831\u5F85\u3061\u4F0F\u305B\u3092\u4ED5\u639B\u3051\u305F\u3002\u968A\u5546\u306F\u5B9F\u969B\u306E\u640D\u5BB3\u3092\u53D7\u3051\u9003\u8D70\u3002\u4FE1\u983C{trust}\u3002\u8CA8\u7269\u3092\u904B\u3076\u8972\u6483\u8005\u3092\u8FFD\u6483\u305B\u3088\u3002" }
		,{ "{ambushers} LOST THEIR TARGET BEFORE THE AMBUSH COULD FORM AND ARE RETURNING TO CAMP.", L"{ambushers}\u5728\u4F0F\u51FB\u6210\u5F62\u524D\u4E22\u5931\u4E86\u76EE\u6807\uFF0C\u6B63\u8FD4\u56DE\u8425\u5730\u3002", "{ambushers} LOST THEIR TARGET BEFORE THE AMBUSH COULD FORM AND ARE RETURNING TO CAMP.", L"{ambushers}\u306F\u5F85\u3061\u4F0F\u305B\u306E\u6E96\u5099\u524D\u306B\u76EE\u6A19\u3092\u898B\u5931\u3044\u3001\u91CE\u55B6\u5730\u3078\u5E30\u9084\u4E2D\u3002" }
		,{ "{ambushers} REACHED THE OLD ROAD AND ARE WAITING AT A STALE AMBUSH FOR {seconds}S. THE WARNED CARAVAN IS STILL MOVING ON ITS DETOUR.", L"{ambushers}\u5DF2\u5230\u8FBE\u65E7\u8DEF\uFF0C\u5C06\u5728\u5931\u6548\u4F0F\u51FB\u70B9\u7B49\u5F85{seconds}\u79D2\u3002\u83B7\u8B66\u5546\u961F\u4ECD\u5728\u7ED5\u884C\u8DEF\u4E0A\u79FB\u52A8\u3002", "{ambushers} REACHED THE OLD ROAD AND ARE WAITING AT A STALE AMBUSH FOR {seconds}S. THE WARNED CARAVAN IS STILL MOVING ON ITS DETOUR.", L"{ambushers}\u306F\u65E7\u9053\u306B\u5230\u7740\u3057\u3001\u7121\u52B9\u306A\u5F85\u3061\u4F0F\u305B\u3067{seconds}\u79D2\u5F85\u6A5F\u4E2D\u3002\u8B66\u544A\u6E08\u307F\u306E\u968A\u5546\u306F\u4ECD\u7136\u8FC2\u56DE\u8DEF\u3092\u79FB\u52D5\u3057\u3066\u3044\u308B\u3002" }
		,{ "{ambushers} HAVE PREPARED THE AMBUSH. {caravan} CAN ARRIVE DURING THE NEXT {seconds}S; ATTACK NOW OR JOIN THE CARAVAN AT THE ROAD.", L"{ambushers}\u5DF2\u5B8C\u6210\u4F0F\u51FB\u51C6\u5907\u3002{caravan}\u53EF\u80FD\u5728\u672A\u6765{seconds}\u79D2\u5185\u5230\u8FBE\uFF1B\u7ACB\u5373\u8FDB\u653B\uFF0C\u6216\u5230\u8DEF\u4E0A\u4E0E\u5546\u961F\u6C47\u5408\u3002", "{ambushers} HAVE PREPARED THE AMBUSH. {caravan} CAN ARRIVE DURING THE NEXT {seconds}S; ATTACK NOW OR JOIN THE CARAVAN AT THE ROAD.", L"{ambushers}\u304C\u5F85\u3061\u4F0F\u305B\u3092\u6E96\u5099\u3002{caravan}\u306F\u6B21\u306E{seconds}\u79D2\u4EE5\u5185\u306B\u5230\u7740\u3059\u308B\u53EF\u80FD\u6027\u304C\u3042\u308B\u3002\u4ECA\u653B\u6483\u3059\u308B\u304B\u3001\u8857\u9053\u3067\u968A\u5546\u3068\u5408\u6D41\u305B\u3088\u3002" }
		,{ "{caravan} COMPLETED THE PHYSICAL DETOUR. {ambushers} WAITED AT THE EMPTY ROAD AND ARE RETURNING TO CAMP.", L"{caravan}\u5B8C\u6210\u4E86\u5B9E\u9645\u7ED5\u884C\u3002{ambushers}\u5728\u7A7A\u65E0\u4E00\u4EBA\u7684\u65E7\u8DEF\u7B49\u5F85\u540E\uFF0C\u6B63\u8FD4\u56DE\u8425\u5730\u3002", "{caravan} COMPLETED THE PHYSICAL DETOUR. {ambushers} WAITED AT THE EMPTY ROAD AND ARE RETURNING TO CAMP.", L"{caravan}\u304C\u5B9F\u969B\u306E\u8FC2\u56DE\u3092\u5B8C\u4E86\u3002{ambushers}\u306F\u8AB0\u3082\u6765\u306A\u3044\u65E7\u9053\u3067\u5F85\u3061\u3001\u91CE\u55B6\u5730\u3078\u5E30\u9084\u4E2D\u3002" }
		,{ "{ambushers} ABANDONED THE AMBUSH AFTER ITS WINDOW EXPIRED; {caravan} WAS NOT STRUCK.", L"{ambushers}\u5728\u4F0F\u51FB\u7A97\u53E3\u7ED3\u675F\u540E\u653E\u5F03\u4E86\u4F0F\u51FB\uFF1B{caravan}\u6CA1\u6709\u906D\u5230\u88AD\u51FB\u3002", "{ambushers} ABANDONED THE AMBUSH AFTER ITS WINDOW EXPIRED; {caravan} WAS NOT STRUCK.", L"{ambushers}\u306F\u671F\u9650\u5207\u308C\u3067\u5F85\u3061\u4F0F\u305B\u3092\u653E\u68C4\u3002{caravan}\u306F\u8972\u6483\u3055\u308C\u306A\u304B\u3063\u305F\u3002" }
		,{ "{caravan} COMMITTED {members} GUARDS TO HELP YOU BREAK THE STOLEN-INTEL AMBUSH. THEIR CASUALTIES ARE PERSISTENT.", L"{caravan}\u6295\u5165\u4E86{members}\u540D\u5B88\u536B\uFF0C\u4E0E\u4F60\u4E00\u8D77\u7A81\u7834\u60C5\u62A5\u4F0F\u51FB\u3002\u4ED6\u4EEC\u7684\u4F24\u4EA1\u4F1A\u6C38\u4E45\u4FDD\u7559\u3002", "{caravan} COMMITTED {members} GUARDS TO HELP YOU BREAK THE STOLEN-INTEL AMBUSH. THEIR CASUALTIES ARE PERSISTENT.", L"{caravan}\u304C\u60C5\u5831\u5F85\u3061\u4F0F\u305B\u3092\u7834\u308B\u305F\u3081\u5B88\u5175{members}\u540D\u3092\u6295\u5165\u3002\u305D\u306E\u640D\u5BB3\u306F\u6C38\u7D9A\u3059\u308B\u3002" }
		,{ "{caravan} GUARDS ARE BREAKING THE AMBUSH LINE WITH YOU.", L"{caravan}\u7684\u5B88\u536B\u6B63\u4E0E\u4F60\u4E00\u8D77\u7A81\u7834\u4F0F\u51FB\u7EBF\u3002", "{caravan} GUARDS ARE BREAKING THE AMBUSH LINE WITH YOU.", L"{caravan}\u306E\u5B88\u5175\u304C\u3042\u306A\u305F\u3068\u5171\u306B\u5F85\u3061\u4F0F\u305B\u306E\u7DDA\u3092\u7834\u3063\u3066\u3044\u308B\u3002" }
		,{ "YOU WITHDREW. {caravan} HAS {alive}/{committed} GUARDS LEFT AND IS FLEEING; THE STOLEN-INTEL AMBUSH REMAINS ACTIVE.", L"\u4F60\u64A4\u9000\u4E86\u3002{caravan}\u8FD8\u5269{alive}/{committed}\u540D\u5B88\u536B\uFF0C\u6B63\u5728\u9003\u79BB\uFF1B\u60C5\u62A5\u4F0F\u51FB\u4ECD\u7136\u6709\u6548\u3002", "YOU WITHDREW. {caravan} HAS {alive}/{committed} GUARDS LEFT AND IS FLEEING; THE STOLEN-INTEL AMBUSH REMAINS ACTIVE.", L"\u3042\u306A\u305F\u306F\u64A4\u9000\u3057\u305F\u3002{caravan}\u306B\u306F{alive}/{committed}\u540D\u306E\u5B88\u5175\u304C\u6B8B\u308A\u9003\u8D70\u4E2D\u3002\u60C5\u5831\u5F85\u3061\u4F0F\u305B\u306F\u4F9D\u7136\u3068\u3057\u3066\u6709\u52B9\u3002" }
		,{ "{caravan} SURVIVED THE AMBUSH WITH {alive}/{committed} GUARDS. CASUALTIES {losses}; IT RESUMED THE ROUTE.", L"{caravan}\u4ECE\u4F0F\u51FB\u4E2D\u5E78\u5B58\uFF0C\u8FD8\u6709{alive}/{committed}\u540D\u5B88\u536B\u3002\u4F24\u4EA1{losses}\uFF1B\u5546\u961F\u5DF2\u6062\u590D\u884C\u8FDB\u3002", "{caravan} SURVIVED THE AMBUSH WITH {alive}/{committed} GUARDS. CASUALTIES {losses}; IT RESUMED THE ROUTE.", L"{caravan}\u306F\u5B88\u5175{alive}/{committed}\u540D\u3067\u5F85\u3061\u4F0F\u305B\u3092\u751F\u304D\u5EF6\u3073\u305F\u3002\u640D\u5BB3{losses}\u3002\u968A\u5546\u306F\u7D4C\u8DEF\u3092\u518D\u958B\u3002" }
		,{ "Ironford Emergency Relief Convoy", L"\u94C1\u7089\u57CE\u5E94\u6025\u8865\u7ED9\u5546\u961F", "Ironford Emergency Relief Convoy", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u7DCA\u6025\u6551\u63F4\u968A\u5546" }
		,{ "Quartermaster Elia Rook", L"\u519B\u9700\u5B98\u827E\u8389\u5A05\u00B7\u9C81\u514B", "Quartermaster Elia Rook", L"\u88DC\u7D66\u5B98\u30A8\u30EA\u30A2\u30FB\u30EB\u30FC\u30AF" }
		,{ "Ironford Relief Guild", L"\u94C1\u7089\u57CE\u6551\u6D4E\u5546\u4F1A", "Ironford Relief Guild", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u6551\u63F4\u7D44\u5408" }
		,{ "Emergency relief convoy | real cargo at risk", L"\u5E94\u6025\u8865\u7ED9\u5546\u961F | \u771F\u5B9E\u8D27\u7269\u6B63\u5728\u5192\u9669", "Emergency relief convoy | real cargo at risk", L"\u7DCA\u6025\u6551\u63F4\u968A\u5546 | \u5B9F\u7269\u306E\u8CA8\u7269\u304C\u5371\u967A\u306B\u3055\u3089\u3055\u308C\u3066\u3044\u308B" }
		,{ "EMERGENCY RELIEF", L"\u5E94\u6025\u8865\u7ED9", "EMERGENCY RELIEF", L"\u7DCA\u6025\u6551\u63F4" }
		,{ "EMERGENCY RELIEF IN TRANSIT", L"\u5E94\u6025\u8865\u7ED9\u8FD0\u8F93\u4E2D", "EMERGENCY RELIEF IN TRANSIT", L"\u7DCA\u6025\u6551\u63F4\u7269\u8CC7\u3092\u8F38\u9001\u4E2D" }
		,{ "PLAYER-BONDED RELIEF IN TRANSIT", L"\u73A9\u5BB6\u627F\u4FDD\u7684\u8865\u7ED9\u8FD0\u8F93\u4E2D", "PLAYER-BONDED RELIEF IN TRANSIT", L"\u30D7\u30EC\u30A4\u30E4\u30FC\u4FDD\u8A3C\u306E\u6551\u63F4\u7269\u8CC7\u3092\u8F38\u9001\u4E2D" }
		,{ "RELIEF CONVOY LOST", L"\u8865\u7ED9\u5546\u961F\u635F\u5931", "RELIEF CONVOY LOST", L"\u6551\u63F4\u968A\u5546\u640D\u5931" }
		,{ "RELIEF DELIVERED", L"\u8865\u7ED9\u5DF2\u9001\u8FBE", "RELIEF DELIVERED", L"\u6551\u63F4\u7269\u8CC7\u5230\u7740" }
		,{ "REVIEW 12 GOLD RELIEF BOND", L"\u67E5\u770B12\u91D1\u5E01\u8865\u7ED9\u627F\u4FDD", "REVIEW 12 GOLD RELIEF BOND", L"12\u30B4\u30FC\u30EB\u30C9\u306E\u6551\u63F4\u4FDD\u8A3C\u3092\u78BA\u8A8D" }
		,{ "CONFIRM 12 GOLD RELIEF BOND", L"\u786E\u8BA412\u91D1\u5E01\u8865\u7ED9\u627F\u4FDD", "CONFIRM 12 GOLD RELIEF BOND", L"12\u30B4\u30FC\u30EB\u30C9\u306E\u6551\u63F4\u4FDD\u8A3C\u3092\u78BA\u5B9A" }
		,{ "CHECK RELIEF CONVOY", L"\u67E5\u770B\u8865\u7ED9\u5546\u961F", "CHECK RELIEF CONVOY", L"\u6551\u63F4\u968A\u5546\u3092\u78BA\u8A8D" }
		,{ "BONDED RELIEF CRATES", L"\u5DF2\u627F\u4FDD\u8865\u7ED9\u7BB1", "BONDED RELIEF CRATES", L"\u4FDD\u8A3C\u6E08\u307F\u6551\u63F4\u7269\u8CC7\u7BB1" }
		,{ "EMERGENCY RELIEF CRATES", L"\u5E94\u6025\u8865\u7ED9\u7BB1", "EMERGENCY RELIEF CRATES", L"\u7DCA\u6025\u6551\u63F4\u7269\u8CC7\u7BB1" }
		,{ "RELIEF BOND", L"\u8865\u7ED9\u627F\u4FDD", "RELIEF BOND", L"\u6551\u63F4\u4FDD\u8A3C" }
		,{ "RELIEF CONVOY GUARD LINE LOST", L"\u8865\u7ED9\u5546\u961F\u62A4\u536B\u7EBF\u5D29\u6E83", "RELIEF CONVOY GUARD LINE LOST", L"\u6551\u63F4\u968A\u5546\u306E\u8B77\u885B\u7DDA\u5D29\u58CA" }
		,{ "RELIEF CONVOY BLOODIED - FLEEING", L"\u8865\u7ED9\u5546\u961F\u53D7\u521B - \u6B63\u5728\u64A4\u79BB", "RELIEF CONVOY BLOODIED - FLEEING", L"\u6551\u63F4\u968A\u5546\u640D\u8017 - \u9000\u907F\u4E2D" }
		,{ "RELIEF DEFENDED - MOVING WOUNDED", L"\u8865\u7ED9\u5B88\u4F4F - \u6B63\u5728\u8F6C\u79FB\u4F24\u5458", "RELIEF DEFENDED - MOVING WOUNDED", L"\u6551\u63F4\u9632\u885B\u6210\u529F - \u8CA0\u50B7\u8005\u3092\u79FB\u9001\u4E2D" }
		,{ "SHORT_RELIEF {crates}", L"\u8865\u7ED9 {crates}\u7BB1", "SHORT_RELIEF {crates}", L"\u6551\u63F4 {crates}\u7BB1" }
		,{ "BONDED RELIEF TO {target} / {crates} CRATES / RETURN {gold} GOLD / {condition}", L"\u627F\u4FDD\u8865\u7ED9\u524D\u5F80{target} / {crates}\u7BB1 / \u6210\u529F\u8FD4\u8FD8{gold}\u91D1\u5E01 / {condition}", "BONDED RELIEF TO {target} / {crates} CRATES / RETURN {gold} GOLD / {condition}", L"\u4FDD\u8A3C\u6E08\u307F\u6551\u63F4 {target}\u3078 / {crates}\u7BB1 / \u6210\u529F\u6642{gold}\u30B4\u30FC\u30EB\u30C9\u8FD4\u9084 / {condition}" }
		,{ "EMERGENCY RELIEF TO {target} / {crates} CRATES / BOND OPEN {gold} GOLD / {condition}", L"\u5E94\u6025\u8865\u7ED9\u524D\u5F80{target} / {crates}\u7BB1 / \u53EF\u7528{gold}\u91D1\u5E01\u627F\u4FDD / {condition}", "EMERGENCY RELIEF TO {target} / {crates} CRATES / BOND OPEN {gold} GOLD / {condition}", L"\u7DCA\u6025\u6551\u63F4 {target}\u3078 / {crates}\u7BB1 / \u4FDD\u8A3C\u53D7\u4ED8{gold}\u30B4\u30FC\u30EB\u30C9 / {condition}" }
		,{ "{convoy} FAILED TO REACH {target}. {crates} RELIEF CRATES WERE LOST; YOUR {gold} GOLD BOND WAS FORFEITED.", L"{convoy}\u672A\u80FD\u62B5\u8FBE{target}\u3002{crates}\u7BB1\u8865\u7ED9\u635F\u5931\uFF1B\u4F60\u7684{gold}\u91D1\u5E01\u627F\u4FDD\u91D1\u88AB\u6CA1\u6536\u3002", "{convoy} FAILED TO REACH {target}. {crates} RELIEF CRATES WERE LOST; YOUR {gold} GOLD BOND WAS FORFEITED.", L"{convoy}\u306F{target}\u306B\u5230\u9054\u3067\u304D\u306A\u304B\u3063\u305F\u3002\u6551\u63F4\u7269\u8CC7{crates}\u7BB1\u3092\u5931\u3044\u3001\u4FDD\u8A3C\u91D1{gold}\u30B4\u30FC\u30EB\u30C9\u3082\u6CA1\u53CE\u3055\u308C\u305F\u3002" }
		,{ "{convoy} FAILED TO REACH {target}. {crates} RELIEF CRATES WERE LOST AND THE SHORTAGE CONTINUES.", L"{convoy}\u672A\u80FD\u62B5\u8FBE{target}\u3002{crates}\u7BB1\u8865\u7ED9\u635F\u5931\uFF0C\u77ED\u7F3A\u4ECD\u5728\u7EE7\u7EED\u3002", "{convoy} FAILED TO REACH {target}. {crates} RELIEF CRATES WERE LOST AND THE SHORTAGE CONTINUES.", L"{convoy}\u306F{target}\u306B\u5230\u9054\u3067\u304D\u306A\u304B\u3063\u305F\u3002\u6551\u63F4\u7269\u8CC7{crates}\u7BB1\u3092\u5931\u3044\u3001\u7269\u8CC7\u4E0D\u8DB3\u304C\u7D9A\u304F\u3002" }
		,{ "{convoy} REACHED {target} WITH {crates} RELIEF CRATES. SUPPLY RECOVERED; YOUR BOND RETURNED {gold} GOLD.", L"{convoy}\u5E26\u7740{crates}\u7BB1\u8865\u7ED9\u62B5\u8FBE{target}\u3002\u4F9B\u7ED9\u6062\u590D\uFF1B\u4F60\u7684\u627F\u4FDD\u8FD4\u8FD8{gold}\u91D1\u5E01\u3002", "{convoy} REACHED {target} WITH {crates} RELIEF CRATES. SUPPLY RECOVERED; YOUR BOND RETURNED {gold} GOLD.", L"{convoy}\u306F\u6551\u63F4\u7269\u8CC7{crates}\u7BB1\u3092\u6301\u3063\u3066{target}\u306B\u5230\u7740\u3002\u4F9B\u7D66\u304C\u56DE\u5FA9\u3057\u3001\u4FDD\u8A3C\u304B\u3089{gold}\u30B4\u30FC\u30EB\u30C9\u304C\u8FD4\u9084\u3055\u308C\u305F\u3002" }
		,{ "{convoy} REACHED {target} WITH {crates} RELIEF CRATES. SUPPLY AND SECURITY RECOVERED.", L"{convoy}\u5E26\u7740{crates}\u7BB1\u8865\u7ED9\u62B5\u8FBE{target}\u3002\u4F9B\u7ED9\u548C\u6CBB\u5B89\u5F97\u5230\u6062\u590D\u3002", "{convoy} REACHED {target} WITH {crates} RELIEF CRATES. SUPPLY AND SECURITY RECOVERED.", L"{convoy}\u306F\u6551\u63F4\u7269\u8CC7{crates}\u7BB1\u3092\u6301\u3063\u3066{target}\u306B\u5230\u7740\u3002\u4F9B\u7D66\u3068\u6CBB\u5B89\u304C\u56DE\u5FA9\u3057\u305F\u3002" }
		,{ "YOUR RELIEF BOND IS ACTIVE: {crates} CRATES FOR {target}. PROTECT THE CONVOY; SUCCESS RETURNS {gold} GOLD.", L"\u4F60\u7684\u8865\u7ED9\u627F\u4FDD\u5DF2\u751F\u6548\uFF1A{crates}\u7BB1\u8D27\u7269\u5C06\u9001\u5F80{target}\u3002\u4FDD\u62A4\u5546\u961F\uFF1B\u6210\u529F\u540E\u8FD4\u8FD8{gold}\u91D1\u5E01\u3002", "YOUR RELIEF BOND IS ACTIVE: {crates} CRATES FOR {target}. PROTECT THE CONVOY; SUCCESS RETURNS {gold} GOLD.", L"\u6551\u63F4\u4FDD\u8A3C\u306F\u6709\u52B9\uFF1A{target}\u3078{crates}\u7BB1\u3092\u8F38\u9001\u4E2D\u3002\u968A\u5546\u3092\u5B88\u308C\u3070\u6210\u529F\u6642\u306B{gold}\u30B4\u30FC\u30EB\u30C9\u304C\u8FD4\u9084\u3055\u308C\u308B\u3002" }
		,{ "RELIEF BOND OFFER: PAY {cost} GOLD TO ADD 2 CRATES FOR {target}. THE HEAVIER CONVOY SLOWS DOWN; ARRIVAL RETURNS {return} GOLD. TALK AGAIN WITHIN 8S TO CONFIRM.", L"\u8865\u7ED9\u627F\u4FDD\u62A5\u4EF7\uFF1A\u652F\u4ED8{cost}\u91D1\u5E01\uFF0C\u4E3A{target}\u589E\u52A02\u7BB1\u8D27\u7269\u3002\u66F4\u91CD\u7684\u5546\u961F\u4F1A\u51CF\u901F\uFF1B\u62B5\u8FBE\u540E\u8FD4\u8FD8{return}\u91D1\u5E01\u3002\u8BF7\u57288\u79D2\u5185\u518D\u6B21\u4EA4\u8C08\u786E\u8BA4\u3002", "RELIEF BOND OFFER: PAY {cost} GOLD TO ADD 2 CRATES FOR {target}. THE HEAVIER CONVOY SLOWS DOWN; ARRIVAL RETURNS {return} GOLD. TALK AGAIN WITHIN 8S TO CONFIRM.", L"\u6551\u63F4\u4FDD\u8A3C\u306E\u63D0\u6848\uFF1A{cost}\u30B4\u30FC\u30EB\u30C9\u3067{target}\u5411\u3051\u7269\u8CC7\u30922\u7BB1\u8FFD\u52A0\u3002\u91CD\u91CF\u3067\u968A\u5546\u306F\u9045\u304F\u306A\u308B\u304C\u3001\u5230\u7740\u6642{return}\u30B4\u30FC\u30EB\u30C9\u3092\u8FD4\u9084\u30028\u79D2\u4EE5\u5185\u306B\u518D\u5EA6\u8A71\u3057\u3066\u78BA\u5B9A\u3002" }
		,{ "THE RELIEF BOND REQUIRES {cost} GOLD. NO COIN WAS TAKEN; THE BASE CONVOY CONTINUES.", L"\u8865\u7ED9\u627F\u4FDD\u9700\u8981{cost}\u91D1\u5E01\u3002\u6CA1\u6709\u6263\u6B3E\uFF1B\u57FA\u7840\u5546\u961F\u7EE7\u7EED\u524D\u8FDB\u3002", "THE RELIEF BOND REQUIRES {cost} GOLD. NO COIN WAS TAKEN; THE BASE CONVOY CONTINUES.", L"\u6551\u63F4\u4FDD\u8A3C\u306B\u306F{cost}\u30B4\u30FC\u30EB\u30C9\u304C\u5FC5\u8981\u3002\u652F\u6255\u3044\u306F\u767A\u751F\u305B\u305A\u3001\u57FA\u672C\u968A\u5546\u306F\u305D\u306E\u307E\u307E\u9032\u3080\u3002" }
		,{ "RELIEF BOND CONFIRMED: {cost} GOLD COMMITTED, {crates} CRATES NOW MOVE TO {target}. THE HEAVIER CONVOY IS SLOWER; ARRIVAL RETURNS {return} GOLD.", L"\u8865\u7ED9\u627F\u4FDD\u5DF2\u786E\u8BA4\uFF1A\u6295\u5165{cost}\u91D1\u5E01\uFF0C\u73B0\u6709{crates}\u7BB1\u8D27\u7269\u524D\u5F80{target}\u3002\u66F4\u91CD\u7684\u5546\u961F\u901F\u5EA6\u66F4\u6162\uFF1B\u62B5\u8FBE\u540E\u8FD4\u8FD8{return}\u91D1\u5E01\u3002", "RELIEF BOND CONFIRMED: {cost} GOLD COMMITTED, {crates} CRATES NOW MOVE TO {target}. THE HEAVIER CONVOY IS SLOWER; ARRIVAL RETURNS {return} GOLD.", L"\u6551\u63F4\u4FDD\u8A3C\u3092\u78BA\u5B9A\uFF1A{cost}\u30B4\u30FC\u30EB\u30C9\u3092\u62E0\u51FA\u3057\u3001{crates}\u7BB1\u3092{target}\u3078\u8F38\u9001\u3002\u91CD\u304F\u306A\u3063\u305F\u968A\u5546\u306F\u9045\u3044\u304C\u3001\u5230\u7740\u6642{return}\u30B4\u30FC\u30EB\u30C9\u3092\u8FD4\u9084\u3002" }
		,{ "{source} DISPATCHED {convoy} WITH {crates} CRATES FOR SHORT-ON-SUPPLY {target}. ESCORT IT, OR REVIEW A {gold} GOLD RELIEF BOND ON THE ROAD.", L"{source}\u6D3E\u51FA{convoy}\uFF0C\u643A\u5E26{crates}\u7BB1\u8D27\u7269\u524D\u5F80\u4F9B\u7ED9\u77ED\u7F3A\u7684{target}\u3002\u62A4\u9001\u5B83\uFF0C\u6216\u5728\u8DEF\u4E0A\u67E5\u770B{gold}\u91D1\u5E01\u7684\u8865\u7ED9\u627F\u4FDD\u3002", "{source} DISPATCHED {convoy} WITH {crates} CRATES FOR SHORT-ON-SUPPLY {target}. ESCORT IT, OR REVIEW A {gold} GOLD RELIEF BOND ON THE ROAD.", L"{source}\u306F\u7269\u8CC7\u4E0D\u8DB3\u306E{target}\u3078{crates}\u7BB1\u3092\u904B\u3076{convoy}\u3092\u6D3E\u9063\u3002\u8B77\u885B\u3059\u308B\u304B\u3001\u9053\u4E2D\u3067{gold}\u30B4\u30FC\u30EB\u30C9\u306E\u6551\u63F4\u4FDD\u8A3C\u3092\u78BA\u8A8D\u305B\u3088\u3002" }
		,{ "YOU WITHDREW. {caravan} HAS {alive}/{committed} GUARDS LEFT AND IS FLEEING; RELIEF CARGO REMAINS AT RISK.", L"\u4F60\u64A4\u9000\u4E86\u3002{caravan}\u8FD8\u6709{alive}/{committed}\u540D\u62A4\u536B\uFF0C\u6B63\u5728\u9003\u79BB\uFF1B\u8865\u7ED9\u8D27\u7269\u4ECD\u9762\u4E34\u98CE\u9669\u3002", "YOU WITHDREW. {caravan} HAS {alive}/{committed} GUARDS LEFT AND IS FLEEING; RELIEF CARGO REMAINS AT RISK.", L"\u64A4\u9000\u3057\u305F\u3002{caravan}\u306E\u8B77\u885B\u306F{alive}/{committed}\u540D\u3067\u9000\u907F\u4E2D\u3002\u6551\u63F4\u7269\u8CC7\u306F\u306A\u304A\u5371\u967A\u306B\u3055\u3089\u3055\u308C\u3066\u3044\u308B\u3002" }
		,{ "{caravan} SURVIVED THE RELIEF DEFENSE WITH {alive}/{committed} GUARDS. CASUALTIES {losses}; DELIVERY RESUMED.", L"{caravan}\u5B88\u4F4F\u4E86\u8865\u7ED9\u6218\uFF0C\u5269\u4F59{alive}/{committed}\u540D\u62A4\u536B\u3002\u4F24\u4EA1{losses}\uFF1B\u8FD0\u8F93\u5DF2\u7ECF\u6062\u590D\u3002", "{caravan} SURVIVED THE RELIEF DEFENSE WITH {alive}/{committed} GUARDS. CASUALTIES {losses}; DELIVERY RESUMED.", L"{caravan}\u306F\u6551\u63F4\u9632\u885B\u3092\u751F\u304D\u5EF6\u3073\u3001\u8B77\u885B{alive}/{committed}\u540D\u304C\u6B8B\u5B58\u3002\u640D\u5BB3{losses}\u3001\u8F38\u9001\u3092\u518D\u958B\u3057\u305F\u3002" }
		,{ "PRESSING RELIEF CONVOY", L"\u8FFD\u903C\u8865\u7ED9\u5546\u961F", "PRESSING RELIEF CONVOY", L"\u6551\u63F4\u968A\u5546\u3092\u8FFD\u6483\u4E2D" }
		,{ "RELIEF ROAD BLOCKED", L"\u8865\u7ED9\u9053\u8DEF\u906D\u5C01\u9501", "RELIEF ROAD BLOCKED", L"\u6551\u63F4\u8857\u9053\u304C\u5C01\u9396\u4E2D" }
		,{ "BLOCKING RELIEF ROAD", L"\u6B63\u5728\u5C01\u9501\u8865\u7ED9\u9053\u8DEF", "BLOCKING RELIEF ROAD", L"\u6551\u63F4\u8857\u9053\u3092\u5C01\u9396\u4E2D" }
		,{ "RELIEF WITHDRAWN", L"\u8865\u7ED9\u5546\u961F\u5DF2\u64A4\u56DE", "RELIEF WITHDRAWN", L"\u6551\u63F4\u968A\u5546\u306F\u64A4\u53CE" }
		,{ "BLOCKADE CLEARED - RELIEF MOVING", L"\u5C01\u9501\u89E3\u9664 - \u8865\u7ED9\u6062\u590D\u884C\u8FDB", "BLOCKADE CLEARED - RELIEF MOVING", L"\u5C01\u9396\u89E3\u9664 - \u6551\u63F4\u8F38\u9001\u3092\u518D\u958B" }
		,{ "FORCING RELIEF PASSAGE", L"\u8865\u7ED9\u5546\u961F\u6B63\u5728\u5F3A\u884C\u901A\u8FC7", "FORCING RELIEF PASSAGE", L"\u6551\u63F4\u968A\u5546\u304C\u5F37\u884C\u7A81\u7834\u4E2D" }
		,{ "RELIEF WITHDRAWING TO IRONFORD", L"\u8865\u7ED9\u6B63\u64A4\u56DE\u94C1\u7089\u57CE", "RELIEF WITHDRAWING TO IRONFORD", L"\u6551\u63F4\u7269\u8CC7\u306F\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u3078\u64A4\u53CE\u4E2D" }
		,{ "CONFIRM RELIEF WITHDRAWAL", L"\u786E\u8BA4\u8865\u7ED9\u64A4\u56DE", "CONFIRM RELIEF WITHDRAWAL", L"\u6551\u63F4\u64A4\u53CE\u3092\u78BA\u5B9A" }
		,{ "REVIEW BLOCKADE OPTIONS", L"\u67E5\u770B\u5C01\u9501\u5E94\u5BF9\u65B9\u6848", "REVIEW BLOCKADE OPTIONS", L"\u5C01\u9396\u3078\u306E\u5BFE\u5FDC\u3092\u78BA\u8A8D" }
		,{ "CHECK WITHDRAWING RELIEF CONVOY", L"\u67E5\u770B\u64A4\u56DE\u4E2D\u7684\u8865\u7ED9\u5546\u961F", "CHECK WITHDRAWING RELIEF CONVOY", L"\u64A4\u53CE\u4E2D\u306E\u6551\u63F4\u968A\u5546\u3092\u78BA\u8A8D" }
		,{ "RELIEF BLOCKADE", L"\u8865\u7ED9\u5C01\u9501", "RELIEF BLOCKADE", L"\u6551\u63F4\u5C01\u9396" }
		,{ "BLOCKER", L"\u5C01\u9501\u8005", "BLOCKER", L"\u5C01\u9396\u8005" }
		,{ "RELIEF WITHDRAWING", L"\u8865\u7ED9\u6B63\u5728\u64A4\u56DE", "RELIEF WITHDRAWING", L"\u6551\u63F4\u7269\u8CC7\u304C\u64A4\u53CE\u4E2D" }
		,{ "THE BLOCKERS", L"\u5C01\u8DEF\u654C\u4EBA", "THE BLOCKERS", L"\u5C01\u9396\u90E8\u968A" }
		,{ "SHORT_BLOCKADE {seconds}S", L"\u5C01\u9501 {seconds}\u79D2", "SHORT_BLOCKADE {seconds}S", L"\u5C01\u9396 {seconds}\u79D2" }
		,{ "SHORT_WITHDRAW {crates}", L"\u64A4\u56DE {crates}\u7BB1", "SHORT_WITHDRAW {crates}", L"\u64A4\u53CE {crates}\u7BB1" }
		,{ "RELIEF BLOCKED BY {threat} / {crates} CRATES / DECIDE IN {seconds}S / {condition}", L"\u8865\u7ED9\u906D{threat}\u5C01\u9501 / {crates}\u7BB1 / {seconds}\u79D2\u5185\u51B3\u5B9A / {condition}", "RELIEF BLOCKED BY {threat} / {crates} CRATES / DECIDE IN {seconds}S / {condition}", L"{threat}\u304C\u6551\u63F4\u3092\u5C01\u9396 / {crates}\u7BB1 / \u3042\u3068{seconds}\u79D2\u3067\u6C7A\u65AD / {condition}" }
		,{ "WITHDRAWING RELIEF TO {source} / {crates} CRATES / {condition}", L"\u8865\u7ED9\u64A4\u56DE{source} / {crates}\u7BB1 / {condition}", "WITHDRAWING RELIEF TO {source} / {crates} CRATES / {condition}", L"{source}\u3078\u6551\u63F4\u7269\u8CC7\u3092\u64A4\u53CE / {crates}\u7BB1 / {condition}" }
		,{ "{convoy} HALTED BEFORE {threat}. ATTACK THE BLOCKERS, TAKE THEIR POSITION TO A PATROL, OR ORDER A CARGO WITHDRAWAL BEFORE {seconds}S.", L"{convoy}\u5728{threat}\u9762\u524D\u505C\u4E0B\u3002\u653B\u51FB\u5C01\u8DEF\u8005\u3001\u628A\u4F4D\u7F6E\u62A5\u544A\u7ED9\u5DE1\u903B\u961F\uFF0C\u6216\u5728{seconds}\u79D2\u524D\u4E0B\u4EE4\u4FDD\u8D27\u64A4\u56DE\u3002", "{convoy} HALTED BEFORE {threat}. ATTACK THE BLOCKERS, TAKE THEIR POSITION TO A PATROL, OR ORDER A CARGO WITHDRAWAL BEFORE {seconds}S.", L"{convoy}\u306F{threat}\u306E\u524D\u3067\u505C\u6B62\u3057\u305F\u3002\u5C01\u9396\u90E8\u968A\u3092\u653B\u6483\u3059\u308B\u304B\u3001\u4F4D\u7F6E\u3092\u5DE1\u56DE\u968A\u3078\u4F1D\u3048\u308B\u304B\u3001{seconds}\u79D2\u4EE5\u5185\u306B\u7269\u8CC7\u64A4\u53CE\u3092\u547D\u3058\u3088\u3002" }
		,{ "{convoy} RETURNED {crates} BASE CRATES TO {source}. YOUR {gold} GOLD PRINCIPAL WAS RETURNED WITHOUT PROFIT; {target} REMAINS SHORT.", L"{convoy}\u5C06{crates}\u7BB1\u57FA\u7840\u7269\u8D44\u9001\u56DE{source}\u3002\u4F60\u7684{gold}\u91D1\u5E01\u672C\u91D1\u5DF2\u9000\u8FD8\uFF0C\u4F46\u6CA1\u6709\u5229\u6DA6\uFF1B{target}\u4ECD\u7136\u77ED\u7F3A\u3002", "{convoy} RETURNED {crates} BASE CRATES TO {source}. YOUR {gold} GOLD PRINCIPAL WAS RETURNED WITHOUT PROFIT; {target} REMAINS SHORT.", L"{convoy}\u306F\u57FA\u672C\u7269\u8CC7{crates}\u7BB1\u3092{source}\u3078\u623B\u3057\u305F\u3002{gold}\u30B4\u30FC\u30EB\u30C9\u306E\u5143\u91D1\u306E\u307F\u8FD4\u9084\u3055\u308C\u3001\u5229\u76CA\u306F\u306A\u3044\u3002{target}\u306E\u4E0D\u8DB3\u306F\u7D9A\u304F\u3002" }
		,{ "{convoy} RETURNED {crates} BASE CRATES TO {source}. NO RELIEF PROFIT WAS PAID; {target} REMAINS SHORT.", L"{convoy}\u5C06{crates}\u7BB1\u57FA\u7840\u7269\u8D44\u9001\u56DE{source}\u3002\u6CA1\u6709\u8865\u7ED9\u6536\u76CA\uFF1B{target}\u4ECD\u7136\u77ED\u7F3A\u3002", "{convoy} RETURNED {crates} BASE CRATES TO {source}. NO RELIEF PROFIT WAS PAID; {target} REMAINS SHORT.", L"{convoy}\u306F\u57FA\u672C\u7269\u8CC7{crates}\u7BB1\u3092{source}\u3078\u623B\u3057\u305F\u3002\u6551\u63F4\u5229\u76CA\u306F\u652F\u6255\u308F\u308C\u305A\u3001{target}\u306E\u4E0D\u8DB3\u306F\u7D9A\u304F\u3002" }
		,{ "{threat} NO LONGER BLOCKS {convoy}. THE RELIEF DELIVERY RESUMED WITH {crates} CRATES.", L"{threat}\u5DF2\u65E0\u6CD5\u7EE7\u7EED\u5C01\u9501{convoy}\u3002\u5546\u961F\u5E26\u7740{crates}\u7BB1\u8865\u7ED9\u6062\u590D\u884C\u8FDB\u3002", "{threat} NO LONGER BLOCKS {convoy}. THE RELIEF DELIVERY RESUMED WITH {crates} CRATES.", L"{threat}\u306F{convoy}\u3092\u5C01\u9396\u3067\u304D\u306A\u304F\u306A\u3063\u305F\u3002\u6551\u63F4\u7269\u8CC7{crates}\u7BB1\u306E\u8F38\u9001\u3092\u518D\u958B\u3057\u305F\u3002" }
		,{ "{convoy} COULD NOT WAIT LONGER AND IS FORCING PAST {threat}. PROTECT THE CARGO OR PURSUE ANY THIEVES.", L"{convoy}\u65E0\u6CD5\u7EE7\u7EED\u7B49\u5F85\uFF0C\u6B63\u5F3A\u884C\u95EF\u8FC7{threat}\u3002\u4FDD\u62A4\u8D27\u7269\uFF0C\u6216\u8FFD\u51FB\u4EFB\u4F55\u593A\u8D27\u8005\u3002", "{convoy} COULD NOT WAIT LONGER AND IS FORCING PAST {threat}. PROTECT THE CARGO OR PURSUE ANY THIEVES.", L"{convoy}\u306F\u3053\u308C\u4EE5\u4E0A\u5F85\u3066\u305A\u3001{threat}\u3092\u5F37\u884C\u7A81\u7834\u4E2D\u3002\u7269\u8CC7\u3092\u5B88\u308B\u304B\u3001\u596A\u3063\u305F\u6575\u3092\u8FFD\u6483\u305B\u3088\u3002" }
		,{ "{convoy} IS WITHDRAWING {crates} CRATES TO {source}. THE CARGO IS STILL PHYSICALLY AT RISK UNTIL ARRIVAL.", L"{convoy}\u6B63\u5C06{crates}\u7BB1\u7269\u8D44\u64A4\u56DE{source}\u3002\u5728\u771F\u6B63\u62B5\u8FBE\u524D\uFF0C\u8D27\u7269\u4ECD\u4F1A\u906D\u53D7\u5B9E\u9645\u98CE\u9669\u3002", "{convoy} IS WITHDRAWING {crates} CRATES TO {source}. THE CARGO IS STILL PHYSICALLY AT RISK UNTIL ARRIVAL.", L"{convoy}\u306F\u7269\u8CC7{crates}\u7BB1\u3092{source}\u3078\u64A4\u53CE\u4E2D\u3002\u5B9F\u969B\u306B\u5230\u7740\u3059\u308B\u307E\u3067\u7269\u8CC7\u306F\u5371\u967A\u306B\u3055\u3089\u3055\u308C\u308B\u3002" }
		,{ "{convoy} IS BLOCKED BY {threat} FOR {seconds}S. ATTACK THEM, TAKE THIS REPORT TO A PATROL, OR TALK AGAIN WITHIN 8S TO ORDER WITHDRAWAL.", L"{convoy}\u88AB{threat}\u5C01\u9501\uFF0C\u8FD8\u5269{seconds}\u79D2\u3002\u653B\u51FB\u4ED6\u4EEC\u3001\u628A\u8FD9\u4EFD\u62A5\u544A\u4EA4\u7ED9\u5DE1\u903B\u961F\uFF0C\u6216\u57288\u79D2\u5185\u518D\u6B21\u4EA4\u8C08\u4E0B\u4EE4\u64A4\u56DE\u3002", "{convoy} IS BLOCKED BY {threat} FOR {seconds}S. ATTACK THEM, TAKE THIS REPORT TO A PATROL, OR TALK AGAIN WITHIN 8S TO ORDER WITHDRAWAL.", L"{convoy}\u306F{threat}\u306B\u5C01\u9396\u3055\u308C\u3001\u6B8B\u308A{seconds}\u79D2\u3002\u653B\u6483\u3059\u308B\u304B\u3001\u3053\u306E\u5831\u544A\u3092\u5DE1\u56DE\u968A\u3078\u5C4A\u3051\u308B\u304B\u30018\u79D2\u4EE5\u5185\u306B\u518D\u5EA6\u8A71\u3057\u3066\u64A4\u53CE\u3092\u547D\u3058\u3088\u3002" }
		,{ "WITHDRAWAL CONFIRMED: {convoy} IS RETURNING {crates} CRATES TO {source}. {target} REMAINS SHORT; YOUR ACTIVE BOND WILL RETURN PRINCIPAL ONLY.", L"\u64A4\u56DE\u5DF2\u786E\u8BA4\uFF1A{convoy}\u6B63\u5C06{crates}\u7BB1\u7269\u8D44\u9001\u56DE{source}\u3002{target}\u4ECD\u7136\u77ED\u7F3A\uFF1B\u5DF2\u751F\u6548\u7684\u627F\u4FDD\u53EA\u9000\u8FD8\u672C\u91D1\u3002", "WITHDRAWAL CONFIRMED: {convoy} IS RETURNING {crates} CRATES TO {source}. {target} REMAINS SHORT; YOUR ACTIVE BOND WILL RETURN PRINCIPAL ONLY.", L"\u64A4\u53CE\u3092\u78BA\u5B9A\uFF1A{convoy}\u306F\u7269\u8CC7{crates}\u7BB1\u3092{source}\u3078\u623B\u3059\u3002{target}\u306E\u4E0D\u8DB3\u306F\u7D9A\u304D\u3001\u6709\u52B9\u306A\u4FDD\u8A3C\u306F\u5143\u91D1\u306E\u307F\u8FD4\u9084\u3055\u308C\u308B\u3002" }
		,{ "WITHDRAWAL CONFIRMED: {convoy} IS RETURNING {crates} CRATES TO {source}. {target} REMAINS SHORT; NO RELIEF PROFIT WILL BE PAID.", L"\u64A4\u56DE\u5DF2\u786E\u8BA4\uFF1A{convoy}\u6B63\u5C06{crates}\u7BB1\u7269\u8D44\u9001\u56DE{source}\u3002{target}\u4ECD\u7136\u77ED\u7F3A\uFF1B\u4E0D\u4F1A\u652F\u4ED8\u8865\u7ED9\u6536\u76CA\u3002", "WITHDRAWAL CONFIRMED: {convoy} IS RETURNING {crates} CRATES TO {source}. {target} REMAINS SHORT; NO RELIEF PROFIT WILL BE PAID.", L"\u64A4\u53CE\u3092\u78BA\u5B9A\uFF1A{convoy}\u306F\u7269\u8CC7{crates}\u7BB1\u3092{source}\u3078\u623B\u3059\u3002{target}\u306E\u4E0D\u8DB3\u306F\u7D9A\u304D\u3001\u6551\u63F4\u5229\u76CA\u306F\u652F\u6255\u308F\u308C\u306A\u3044\u3002" }
		,{ "An emergency relief convoy reported the armed roadblock that stopped it.", L"\u4E00\u652F\u5E94\u6025\u8865\u7ED9\u5546\u961F\u62A5\u544A\u4E86\u62E6\u505C\u4ED6\u4EEC\u7684\u6B66\u88C5\u8DEF\u969C\u3002", "An emergency relief convoy reported the armed roadblock that stopped it.", L"\u7DCA\u6025\u6551\u63F4\u968A\u5546\u304C\u3001\u81EA\u5206\u305F\u3061\u3092\u6B62\u3081\u305F\u6B66\u88C5\u5C01\u9396\u90E8\u968A\u3092\u5831\u544A\u3057\u305F\u3002" }
		,{ "{patrol} ACCEPTED REPORT #{report}, BUT {threat} IS TOO STRONG. THE PATROL IS RETURNING FOR REINFORCEMENTS; FOLLOW THE MUSTER OR DEFEND THE ROAD.", L"{patrol}\u63A5\u53D7\u62A5\u544A#{report}\uFF0C\u4F46{threat}\u8FC7\u4E8E\u5F3A\u5927\u3002\u5DE1\u903B\u961F\u6B63\u8FD4\u56DE\u8BF7\u6C42\u589E\u63F4\uFF1B\u8DDF\u968F\u96C6\u7ED3\u961F\u4F0D\uFF0C\u6216\u5B88\u4F4F\u9053\u8DEF\u3002", "{patrol} ACCEPTED REPORT #{report}, BUT {threat} IS TOO STRONG. THE PATROL IS RETURNING FOR REINFORCEMENTS; FOLLOW THE MUSTER OR DEFEND THE ROAD.", L"{patrol}\u306F\u5831\u544A#{report}\u3092\u53D7\u7406\u3057\u305F\u304C\u3001{threat}\u306F\u5F37\u3059\u304E\u308B\u3002\u5DE1\u56DE\u968A\u306F\u63F4\u8ECD\u3092\u6C42\u3081\u3066\u5E30\u9084\u4E2D\u3002\u62DB\u96C6\u968A\u306B\u7D9A\u304F\u304B\u3001\u8857\u9053\u3092\u5B88\u308C\u3002" }
		,{ "CRATES", L"\u8D27\u7BB1", "CRATES", L"\u7BB1" }
		,{ "PARLEY WITH ROADBLOCK", L"\u4E0E\u5C01\u8DEF\u654C\u961F\u4EA4\u6D89", "PARLEY WITH ROADBLOCK", L"\u5C01\u9396\u968A\u3068\u4EA4\u6E09" }
		,{ "HAND OVER ROAD TOLL", L"\u4EA4\u4ED8\u9053\u8DEF\u8D21\u8D27", "HAND OVER ROAD TOLL", L"\u901A\u884C\u306E\u8CA2\u7D0D\u54C1\u3092\u6E21\u3059" }
		,{ "ROAD TOLL DEMAND", L"\u9053\u8DEF\u8D21\u8D27\u8981\u6C42", "ROAD TOLL DEMAND", L"\u901A\u884C\u8CA2\u7D0D\u8981\u6C42" }
		,{ "ROAD TOLL PAID", L"\u5DF2\u652F\u4ED8\u9053\u8DEF\u8D21\u8D27", "ROAD TOLL PAID", L"\u901A\u884C\u8CA2\u7D0D\u652F\u6255\u6E08\u307F" }
		,{ "RELIEF TOLL DEMANDED", L"\u8865\u7ED9\u5546\u961F\u906D\u7D22\u8D21", "RELIEF TOLL DEMANDED", L"\u6551\u63F4\u968A\u5546\u306B\u8CA2\u7D0D\u8981\u6C42" }
		,{ "AWAITING RELIEF TRIBUTE", L"\u7B49\u5F85\u8865\u7ED9\u8D21\u8D27", "AWAITING RELIEF TRIBUTE", L"\u6551\u63F4\u7269\u8CC7\u306E\u8CA2\u7D0D\u5F85\u3061" }
		,{ "RELIEF MOVING AFTER TRIBUTE", L"\u4EA4\u8D21\u540E\u8865\u7ED9\u7EE7\u7EED\u884C\u8FDB", "RELIEF MOVING AFTER TRIBUTE", L"\u8CA2\u7D0D\u5F8C\u306B\u6551\u63F4\u8F38\u9001\u3092\u518D\u958B" }
		,{ "RETURNING WITH RELIEF TRIBUTE", L"\u643A\u8865\u7ED9\u8D21\u8D27\u8FD4\u8425", "RETURNING WITH RELIEF TRIBUTE", L"\u6551\u63F4\u8CA2\u7D0D\u54C1\u3092\u6301\u3061\u5E30\u308A\u4E2D" }
		,{ "SHORT_TOLL {crates} / {seconds}S", L"\u8D21\u8D27 {crates}\u7BB1 / {seconds}\u79D2", "SHORT_TOLL {crates} / {seconds}S", L"\u8CA2\u7D0D {crates}\u7BB1 / {seconds}\u79D2" }
		,{ "{convoy} HALTED BEFORE {threat}. ATTACK OR APPROACH THEM TO PARLEY, TAKE THEIR POSITION TO A PATROL, OR ORDER A CARGO WITHDRAWAL BEFORE {seconds}S.", L"{convoy}\u5728{threat}\u9762\u524D\u505C\u4E0B\u3002\u653B\u51FB\u6216\u63A5\u8FD1\u654C\u961F\u4EA4\u6D89\u3001\u628A\u4F4D\u7F6E\u62A5\u544A\u7ED9\u5DE1\u903B\u961F\uFF0C\u6216\u5728{seconds}\u79D2\u524D\u4E0B\u4EE4\u4FDD\u8D27\u64A4\u56DE\u3002", "{convoy} HALTED BEFORE {threat}. ATTACK OR APPROACH THEM TO PARLEY, TAKE THEIR POSITION TO A PATROL, OR ORDER A CARGO WITHDRAWAL BEFORE {seconds}S.", L"{convoy}\u306F{threat}\u306E\u524D\u3067\u505C\u6B62\u3002\u653B\u6483\u307E\u305F\u306F\u63A5\u8FD1\u3057\u3066\u4EA4\u6E09\u3059\u308B\u304B\u3001\u4F4D\u7F6E\u3092\u5DE1\u56DE\u968A\u3078\u4F1D\u3048\u308B\u304B\u3001{seconds}\u79D2\u4EE5\u5185\u306B\u7269\u8CC7\u64A4\u53CE\u3092\u547D\u3058\u3088\u3002" }
		,{ "{threat} DEMANDS {demand} OF {crates} RELIEF CRATES. RETURN TO {convoy} WITHIN 8S TO HAND THEM OVER, OR ENGAGE THE BLOCKERS. THEY WILL CARRY ANY TRIBUTE BACK TO CAMP.", L"{threat}\u7D22\u8981{crates}\u7BB1\u8865\u7ED9\u4E2D\u7684{demand}\u7BB1\u30028\u79D2\u5185\u8FD4\u56DE{convoy}\u4EA4\u8D27\uFF0C\u6216\u4E0E\u5C01\u8DEF\u654C\u961F\u5F00\u6218\uFF1B\u4EFB\u4F55\u8D21\u8D27\u90FD\u4F1A\u88AB\u4ED6\u4EEC\u771F\u5B9E\u8FD0\u56DE\u8425\u5730\u3002", "{threat} DEMANDS {demand} OF {crates} RELIEF CRATES. RETURN TO {convoy} WITHIN 8S TO HAND THEM OVER, OR ENGAGE THE BLOCKERS. THEY WILL CARRY ANY TRIBUTE BACK TO CAMP.", L"{threat}\u306F\u6551\u63F4\u7269\u8CC7{crates}\u7BB1\u306E\u3046\u3061{demand}\u7BB1\u3092\u8981\u6C42\u30028\u79D2\u4EE5\u5185\u306B{convoy}\u3078\u623B\u3063\u3066\u6E21\u3059\u304B\u3001\u5C01\u9396\u968A\u3068\u6226\u3048\u3002\u8CA2\u7D0D\u54C1\u306F\u5B9F\u969B\u306B\u6575\u55B6\u3078\u904B\u3070\u308C\u308B\u3002" }
		,{ "{convoy} IS BLOCKED BY {threat} FOR {seconds}S. ATTACK OR APPROACH THEM TO PARLEY, TAKE THIS REPORT TO A PATROL, OR TALK AGAIN WITHIN 8S TO ORDER WITHDRAWAL.", L"{convoy}\u88AB{threat}\u5C01\u9501\uFF0C\u8FD8\u5269{seconds}\u79D2\u3002\u653B\u51FB\u6216\u63A5\u8FD1\u654C\u961F\u4EA4\u6D89\u3001\u628A\u62A5\u544A\u4EA4\u7ED9\u5DE1\u903B\u961F\uFF0C\u6216\u57288\u79D2\u5185\u518D\u6B21\u4EA4\u8C08\u4E0B\u4EE4\u64A4\u56DE\u3002", "{convoy} IS BLOCKED BY {threat} FOR {seconds}S. ATTACK OR APPROACH THEM TO PARLEY, TAKE THIS REPORT TO A PATROL, OR TALK AGAIN WITHIN 8S TO ORDER WITHDRAWAL.", L"{convoy}\u306F{threat}\u306B\u5C01\u9396\u3055\u308C\u3001\u6B8B\u308A{seconds}\u79D2\u3002\u653B\u6483\u307E\u305F\u306F\u63A5\u8FD1\u3057\u3066\u4EA4\u6E09\u3059\u308B\u304B\u3001\u5831\u544A\u3092\u5DE1\u56DE\u968A\u3078\u5C4A\u3051\u308B\u304B\u30018\u79D2\u4EE5\u5185\u306B\u518D\u5EA6\u8A71\u3057\u3066\u64A4\u53CE\u3092\u547D\u3058\u3088\u3002" }
		,{ "{convoy} HANDED {tribute} CRATES TO {threat} AND RESUMED WITH {remaining}. ESCORT THE REDUCED RELIEF, OR PURSUE THE MARKED EXTORTIONISTS BEFORE THEY REACH CAMP.", L"{convoy}\u5411{threat}\u4EA4\u51FA{tribute}\u7BB1\uFF0C\u5E26\u7740\u5269\u4F59{remaining}\u7BB1\u7EE7\u7EED\u524D\u8FDB\u3002\u62A4\u9001\u7F29\u6C34\u7684\u6551\u6D4E\uFF0C\u6216\u5728\u88AB\u6807\u8BB0\u7684\u52D2\u7D22\u8005\u62B5\u8FBE\u8425\u5730\u524D\u8FFD\u4E0A\u4ED6\u4EEC\u3002", "{convoy} HANDED {tribute} CRATES TO {threat} AND RESUMED WITH {remaining}. ESCORT THE REDUCED RELIEF, OR PURSUE THE MARKED EXTORTIONISTS BEFORE THEY REACH CAMP.", L"{convoy}\u306F{threat}\u3078{tribute}\u7BB1\u3092\u6E21\u3057\u3001\u6B8B\u308A{remaining}\u7BB1\u3067\u518D\u51FA\u767A\u3002\u6E1B\u3063\u305F\u6551\u63F4\u7269\u8CC7\u3092\u8B77\u885B\u3059\u308B\u304B\u3001\u6A19\u7684\u5316\u3055\u308C\u305F\u6050\u559D\u8005\u3092\u6575\u55B6\u5230\u7740\u524D\u306B\u8FFD\u3048\u3002" }
		,{ "ROAD TOLL DEMAND BY {threat} / {demand} OF {crates} CRATES / CONFIRM {offerSeconds}S / BLOCKADE {seconds}S / {condition}", L"\u8D21\u8D27{demand}/{crates}\u7BB1 / \u786E\u8BA4{offerSeconds}\u79D2 / \u5C01\u9501{seconds}\u79D2 / {threat} / {condition}", "TOLL {demand}/{crates} CRATES / ACCEPT {offerSeconds}S / BLOCK {seconds}S / {threat} / {condition}", L"\u901A\u884C\u6599{demand}/{crates}\u7BB1 / \u78BA\u5B9A{offerSeconds}\u79D2 / \u5C01\u9396{seconds}\u79D2 / {threat} / {condition}" }
		,{ "TRIBUTE-REDUCED RELIEF TO {target} / PAID {tribute} CRATES / {crates} REMAIN / {condition}", L"\u8865\u7ED9\u5269{crates}\u7BB1 / \u5DF2\u4EA4{tribute}\u7BB1 / \u524D\u5F80{target} / {condition}", "RELIEF {crates} CRATES / PAID {tribute} / TO {target} / {condition}", L"\u6551\u63F4\u6B8B\u308A{crates}\u7BB1 / \u652F\u6255\u6E08\u307F{tribute}\u7BB1 / {target}\u3078 / {condition}" }
		,{ "Sunmarket Free Provisioners", L"\u65E5\u5E02\u81EA\u7531\u8865\u7ED9\u5546\u56E2", "Sunmarket Free Provisioners", L"\u30B5\u30F3\u30DE\u30FC\u30B1\u30C3\u30C8\u81EA\u7531\u88DC\u7D66\u5546\u56E3" }
		,{ "Factor Nima Vey", L"\u5546\u56E2\u4EE3\u7406\u59AE\u739B\u00B7\u7EF4", "Factor Nima Vey", L"\u5546\u4F1A\u4EE3\u7406\u30CB\u30DE\u30FB\u30F4\u30A7\u30A4" }
		,{ "Nine-Tail Free Caravan League", L"\u4E5D\u5C3E\u81EA\u7531\u5546\u961F\u8054\u76DF", "Nine-Tail Free Caravan League", L"\u4E5D\u5C3E\u81EA\u7531\u30AD\u30E3\u30E9\u30D0\u30F3\u9023\u76DF" }
		,{ "Shortage market competitor | fast private supply", L"\u77ED\u7F3A\u5E02\u573A\u7ADE\u4E89\u8005 | \u5FEB\u901F\u79C1\u4EBA\u8865\u7ED9", "Shortage market competitor | fast private supply", L"\u4E0D\u8DB3\u5E02\u5834\u306E\u7AF6\u4E89\u8005 | \u9AD8\u901F\u306A\u6C11\u9593\u88DC\u7D66" }
		,{ "SHORTAGE RUN LOST", L"\u77ED\u7F3A\u8FD0\u8F93\u5931\u8D25", "SHORTAGE RUN LOST", L"\u4E0D\u8DB3\u5E02\u5834\u8F38\u9001\u5931\u6557" }
		,{ "JOINT RATIONS DELIVERED", L"\u8054\u5408\u914D\u7ED9\u5DF2\u9001\u8FBE", "JOINT RATIONS DELIVERED", L"\u5171\u540C\u914D\u7D66\u5230\u7740" }
		,{ "SHORTAGE CARGO DELIVERED", L"\u77ED\u7F3A\u8D27\u7269\u5DF2\u9001\u8FBE", "SHORTAGE CARGO DELIVERED", L"\u4E0D\u8DB3\u7269\u8CC7\u5230\u7740" }
		,{ "AWAITING JOINT RATION CHARTER", L"\u7B49\u5F85\u8054\u5408\u914D\u7ED9\u5951\u7EA6", "AWAITING JOINT RATION CHARTER", L"\u5171\u540C\u914D\u7D66\u5951\u7D04\u3092\u5F85\u6A5F\u4E2D" }
		,{ "JOINT-CAPPED RELIEF IN TRANSIT", L"\u8054\u5408\u9650\u4EF7\u6551\u6D4E\u8FD0\u8F93\u4E2D", "JOINT-CAPPED RELIEF IN TRANSIT", L"\u5171\u540C\u4FA1\u683C\u4E0A\u9650\u306E\u6551\u63F4\u8F38\u9001\u4E2D" }
		,{ "JOINT RATION CARGO IN TRANSIT", L"\u8054\u5408\u914D\u7ED9\u8D27\u7269\u8FD0\u8F93\u4E2D", "JOINT RATION CARGO IN TRANSIT", L"\u5171\u540C\u914D\u7D66\u7269\u8CC7\u3092\u8F38\u9001\u4E2D" }
		,{ "RACING FOR SHORTAGE PRICES", L"\u4E89\u62A2\u77ED\u7F3A\u9AD8\u4EF7\u5E02\u573A", "RACING FOR SHORTAGE PRICES", L"\u4E0D\u8DB3\u4FA1\u683C\u3092\u5DE1\u3063\u3066\u7AF6\u8D70\u4E2D" }
		,{ "SHORTAGE MARKET RIVAL", L"\u77ED\u7F3A\u5E02\u573A\u7ADE\u4E89\u5546\u961F", "SHORTAGE MARKET RIVAL", L"\u4E0D\u8DB3\u5E02\u5834\u306E\u7AF6\u5408\u5546\u968A" }
		,{ "CHECK JOINT RATION CARAVAN", L"\u67E5\u770B\u8054\u5408\u914D\u7ED9\u5546\u961F", "CHECK JOINT RATION CARAVAN", L"\u5171\u540C\u914D\u7D66\u30AD\u30E3\u30E9\u30D0\u30F3\u3092\u78BA\u8A8D" }
		,{ "RETURN TO PUBLIC RELIEF", L"\u8FD4\u56DE\u516C\u5171\u6551\u6D4E\u5546\u961F", "RETURN TO PUBLIC RELIEF", L"\u516C\u5171\u6551\u63F4\u968A\u5546\u3078\u623B\u308B" }
		,{ "REVIEW JOINT PRICE CAP", L"\u5546\u8C08\u8054\u5408\u9650\u4EF7", "REVIEW JOINT PRICE CAP", L"\u5171\u540C\u4FA1\u683C\u4E0A\u9650\u3092\u4EA4\u6E09" }
		,{ "CONFIRM JOINT PRICE CAP", L"\u786E\u8BA4\u8054\u5408\u9650\u4EF7", "CONFIRM JOINT PRICE CAP", L"\u5171\u540C\u4FA1\u683C\u4E0A\u9650\u3092\u78BA\u5B9A" }
		,{ "PUBLIC RELIEF", L"\u516C\u5171\u6551\u6D4E\u5546\u961F", "PUBLIC RELIEF", L"\u516C\u5171\u6551\u63F4\u968A\u5546" }
		,{ "{caravan} LOST ITS SHORTAGE CARGO. THE OTHER SUPPLY LINE STILL MOVES; RECOVER STOLEN CRATES OR CHANGE YOUR PRIORITY.", L"{caravan}\u4E22\u5931\u4E86\u77ED\u7F3A\u8865\u7ED9\u8D27\u7269\u3002\u53E6\u4E00\u6761\u8865\u7ED9\u7EBF\u4ECD\u5728\u79FB\u52A8\uFF1B\u8FFD\u56DE\u8D43\u8D27\uFF0C\u6216\u6539\u53D8\u4F60\u7684\u4F18\u5148\u76EE\u6807\u3002", "{caravan} LOST ITS SHORTAGE CARGO. THE OTHER SUPPLY LINE STILL MOVES; RECOVER STOLEN CRATES OR CHANGE YOUR PRIORITY.", L"{caravan}\u306F\u4E0D\u8DB3\u7269\u8CC7\u3092\u5931\u3063\u305F\u3002\u3082\u3046\u4E00\u65B9\u306E\u88DC\u7D66\u7DDA\u306F\u9032\u884C\u4E2D\u3002\u596A\u308F\u308C\u305F\u7BB1\u3092\u53D6\u308A\u623B\u3059\u304B\u3001\u512A\u5148\u76EE\u6A19\u3092\u5909\u3048\u3088\u3002" }
		,{ "{caravan} REACHED {target} WITH {crates} JOINT-RATION CRATES. SUPPLY IMPROVED WITHOUT A SHORTAGE PRICE SHOCK.", L"{caravan}\u5E26\u7740{crates}\u7BB1\u8054\u5408\u914D\u7ED9\u62B5\u8FBE{target}\u3002\u4F9B\u7ED9\u6539\u5584\uFF0C\u4E14\u6CA1\u6709\u5F15\u53D1\u77ED\u7F3A\u4EF7\u683C\u51B2\u51FB\u3002", "{caravan} REACHED {target} WITH {crates} JOINT-RATION CRATES. SUPPLY IMPROVED WITHOUT A SHORTAGE PRICE SHOCK.", L"{caravan}\u304C\u5171\u540C\u914D\u7D66\u7269\u8CC7{crates}\u7BB1\u3092{target}\u3078\u5C4A\u3051\u305F\u3002\u4E0D\u8DB3\u4FA1\u683C\u306E\u6025\u9A30\u3092\u8D77\u3053\u3055\u305A\u88DC\u7D66\u304C\u6539\u5584\u3057\u305F\u3002" }
		,{ "{caravan} REACHED {target} FIRST WITH {crates} CRATES. SUPPLY IMPROVED, BUT SHORTAGE PRICING HURT SECURITY AND CREATED NEW LOCAL WORK.", L"{caravan}\u5E26\u7740{crates}\u7BB1\u8D27\u7269\u62A2\u5148\u62B5\u8FBE{target}\u3002\u4F9B\u7ED9\u6709\u6240\u6539\u5584\uFF0C\u4F46\u77ED\u7F3A\u9AD8\u4EF7\u635F\u5BB3\u6CBB\u5B89\u5E76\u4EA7\u751F\u4E86\u65B0\u7684\u672C\u5730\u59D4\u6258\u3002", "{caravan} REACHED {target} FIRST WITH {crates} CRATES. SUPPLY IMPROVED, BUT SHORTAGE PRICING HURT SECURITY AND CREATED NEW LOCAL WORK.", L"{caravan}\u304C{crates}\u7BB1\u3092\u7A4D\u3093\u3067{target}\u3078\u5148\u7740\u3057\u305F\u3002\u88DC\u7D66\u306F\u6539\u5584\u3057\u305F\u304C\u3001\u4E0D\u8DB3\u4FA1\u683C\u304C\u6CBB\u5B89\u3092\u640D\u306A\u3044\u65B0\u305F\u306A\u4F9D\u983C\u3092\u751F\u3093\u3060\u3002" }
		,{ "{caravan} REACHED {target} AFTER PUBLIC RELIEF WITH {crates} CRATES. THE SHORTAGE PREMIUM WAS GONE; ORDINARY SUPPLY IMPROVED.", L"{caravan}\u5728\u516C\u5171\u6551\u6D4E\u540E\u5E26\u7740{crates}\u7BB1\u8D27\u7269\u62B5\u8FBE{target}\u3002\u77ED\u7F3A\u6EA2\u4EF7\u5DF2\u7ECF\u6D88\u5931\uFF0C\u666E\u901A\u4F9B\u7ED9\u5F97\u5230\u6539\u5584\u3002", "{caravan} REACHED {target} AFTER PUBLIC RELIEF WITH {crates} CRATES. THE SHORTAGE PREMIUM WAS GONE; ORDINARY SUPPLY IMPROVED.", L"{caravan}\u304C\u516C\u5171\u6551\u63F4\u306E\u5F8C\u306B{crates}\u7BB1\u3092{target}\u3078\u5C4A\u3051\u305F\u3002\u4E0D\u8DB3\u30D7\u30EC\u30DF\u30A2\u30E0\u306F\u6D88\u3048\u3001\u901A\u5E38\u306E\u88DC\u7D66\u304C\u6539\u5584\u3057\u305F\u3002" }
		,{ "JOINT PRICE CAP ACTIVE: {caravan} CARRIES {crates} CRATES TO {target}. BOTH SUPPLY LINES REMAIN EXPOSED ON SEPARATE ROADS.", L"\u8054\u5408\u9650\u4EF7\u5DF2\u751F\u6548\uFF1A{caravan}\u6B63\u643A\u5E26{crates}\u7BB1\u8D27\u7269\u524D\u5F80{target}\u3002\u4E24\u6761\u8865\u7ED9\u7EBF\u4ECD\u5206\u522B\u66B4\u9732\u5728\u4E0D\u540C\u9053\u8DEF\u98CE\u9669\u4E2D\u3002", "JOINT PRICE CAP ACTIVE: {caravan} CARRIES {crates} CRATES TO {target}. BOTH SUPPLY LINES REMAIN EXPOSED ON SEPARATE ROADS.", L"\u5171\u540C\u4FA1\u683C\u4E0A\u9650\u304C\u6709\u52B9\uFF1A{caravan}\u306F{crates}\u7BB1\u3092{target}\u3078\u8F38\u9001\u4E2D\u3002\u4E8C\u3064\u306E\u88DC\u7D66\u7DDA\u306F\u5225\u3005\u306E\u9053\u8DEF\u3067\u5371\u967A\u306B\u3055\u3089\u3055\u308C\u3066\u3044\u308B\u3002" }
		,{ "{caravan} WILL CAP SHORTAGE PRICES IF {relief} CONTRIBUTES 1 REAL CRATE TO A JOINT RATION CHARTER. REACH THE MOVING RELIEF CONVOY WITHIN 12S TO CONFIRM.", L"\u5982\u679C{relief}\u62FF\u51FA1\u7BB1\u771F\u5B9E\u8D27\u7269\u52A0\u5165\u8054\u5408\u914D\u7ED9\u5951\u7EA6\uFF0C{caravan}\u5C31\u4F1A\u9650\u5236\u77ED\u7F3A\u4EF7\u683C\u300212\u79D2\u5185\u8FFD\u4E0A\u4ECD\u5728\u79FB\u52A8\u7684\u6551\u6D4E\u5546\u961F\u786E\u8BA4\u3002", "{caravan} WILL CAP SHORTAGE PRICES IF {relief} CONTRIBUTES 1 REAL CRATE TO A JOINT RATION CHARTER. REACH THE MOVING RELIEF CONVOY WITHIN 12S TO CONFIRM.", L"{relief}\u304C\u5B9F\u72691\u7BB1\u3092\u5171\u540C\u914D\u7D66\u5951\u7D04\u3078\u62E0\u51FA\u3059\u308C\u3070\u3001{caravan}\u306F\u4E0D\u8DB3\u4FA1\u683C\u306B\u4E0A\u9650\u3092\u8A2D\u3051\u308B\u300212\u79D2\u4EE5\u5185\u306B\u79FB\u52D5\u4E2D\u306E\u6551\u63F4\u968A\u5546\u3078\u8FFD\u3044\u3064\u304D\u78BA\u5B9A\u305B\u3088\u3002" }
		,{ "{relief} CANNOT SPARE THE REQUIRED CRATE. NO CARGO MOVED; THE TWO CONVOYS CONTINUE THEIR UNCOORDINATED RACE.", L"{relief}\u65E0\u6CD5\u62FF\u51FA\u6240\u9700\u8D27\u7BB1\u3002\u6CA1\u6709\u8D27\u7269\u8F6C\u79FB\uFF1B\u4E24\u652F\u5546\u961F\u7EE7\u7EED\u672A\u534F\u8C03\u7684\u7ADE\u901F\u3002", "{relief} CANNOT SPARE THE REQUIRED CRATE. NO CARGO MOVED; THE TWO CONVOYS CONTINUE THEIR UNCOORDINATED RACE.", L"{relief}\u306F\u5FC5\u8981\u306A\u7BB1\u3092\u63D0\u4F9B\u3067\u304D\u306A\u3044\u3002\u7269\u8CC7\u306F\u79FB\u52D5\u305B\u305A\u3001\u4E8C\u3064\u306E\u968A\u5546\u306F\u672A\u8ABF\u6574\u306E\u7AF6\u8D70\u3092\u7D9A\u3051\u308B\u3002" }
		,{ "JOINT RATION CHARTER SEALED: 1 CRATE MOVED FROM {relief} TO {caravan}. PUBLIC RELIEF HAS {publicCrates}; THE PRICE-CAPPED CARAVAN HAS {privateCrates}. BOTH STILL MUST SURVIVE THEIR ROADS.", L"\u8054\u5408\u914D\u7ED9\u5951\u7EA6\u5DF2\u7B7E\u8BA2\uFF1A1\u7BB1\u8D27\u7269\u4ECE{relief}\u8F6C\u4EA4\u7ED9{caravan}\u3002\u516C\u5171\u6551\u6D4E\u5269{publicCrates}\u7BB1\uFF1B\u9650\u4EF7\u5546\u961F\u6709{privateCrates}\u7BB1\u3002\u4E24\u961F\u4ECD\u5FC5\u987B\u5404\u81EA\u95EF\u8FC7\u9053\u8DEF\u98CE\u9669\u3002", "JOINT RATION CHARTER SEALED: 1 CRATE MOVED FROM {relief} TO {caravan}. PUBLIC RELIEF HAS {publicCrates}; THE PRICE-CAPPED CARAVAN HAS {privateCrates}. BOTH STILL MUST SURVIVE THEIR ROADS.", L"\u5171\u540C\u914D\u7D66\u5951\u7D04\u3092\u7DE0\u7D50\uFF1A{relief}\u304B\u3089{caravan}\u30781\u7BB1\u3092\u79FB\u3057\u305F\u3002\u516C\u5171\u6551\u63F4\u306F{publicCrates}\u7BB1\u3001\u4FA1\u683C\u4E0A\u9650\u968A\u5546\u306F{privateCrates}\u7BB1\u3002\u4E21\u968A\u3068\u3082\u9053\u8DEF\u306E\u5371\u967A\u3092\u5207\u308A\u629C\u3051\u306D\u3070\u306A\u3089\u306A\u3044\u3002" }
		,{ "{caravan} ENTERED THE {target} SHORTAGE RACE WITH {crates} CRATES ON THE SOUTH BYPASS. PUBLIC RELIEF OFFERS STRONGER RECOVERY; PRIVATE FIRST ARRIVAL BRINGS A PRICE SHOCK UNLESS YOU BROKER A JOINT CAP.", L"{caravan}\u5E26\u7740{crates}\u7BB1\u8D27\u7269\u4ECE\u5357\u4FA7\u65C1\u8DEF\u52A0\u5165{target}\u77ED\u7F3A\u7ADE\u901F\u3002\u516C\u5171\u6551\u6D4E\u6062\u590D\u66F4\u5F3A\uFF1B\u79C1\u4EBA\u5546\u961F\u82E5\u5148\u5230\u4F1A\u5F15\u53D1\u4EF7\u683C\u51B2\u51FB\uFF0C\u9664\u975E\u4F60\u4FC3\u6210\u8054\u5408\u9650\u4EF7\u3002", "{caravan} ENTERED THE {target} SHORTAGE RACE WITH {crates} CRATES ON THE SOUTH BYPASS. PUBLIC RELIEF OFFERS STRONGER RECOVERY; PRIVATE FIRST ARRIVAL BRINGS A PRICE SHOCK UNLESS YOU BROKER A JOINT CAP.", L"{caravan}\u304C{crates}\u7BB1\u3092\u7A4D\u307F\u3001\u5357\u8FC2\u56DE\u8DEF\u304B\u3089{target}\u306E\u4E0D\u8DB3\u7AF6\u8D70\u3078\u53C2\u5165\u3057\u305F\u3002\u516C\u5171\u6551\u63F4\u306F\u56DE\u5FA9\u52B9\u679C\u304C\u9AD8\u3044\u304C\u3001\u6C11\u9593\u968A\u5546\u306E\u5148\u7740\u306F\u4FA1\u683C\u885D\u6483\u3092\u8D77\u3053\u3059\u3002\u5171\u540C\u4E0A\u9650\u3092\u4EF2\u4ECB\u3059\u308C\u3070\u9632\u3052\u308B\u3002" }
		,{ "JOINT PRICE-CAPPED SUPPLY TO {target} / {crates} CRATES / SEPARATE ROAD RISK / {condition}", L"\u8054\u5408\u9650\u4EF7\u8865\u7ED9\u524D\u5F80{target} / {crates}\u7BB1 / \u72EC\u7ACB\u9053\u8DEF\u98CE\u9669 / {condition}", "JOINT PRICE-CAPPED SUPPLY TO {target} / {crates} CRATES / SEPARATE ROAD RISK / {condition}", L"\u5171\u540C\u4FA1\u683C\u4E0A\u9650\u88DC\u7D66 {target}\u3078 / {crates}\u7BB1 / \u5225\u7D4C\u8DEF\u306E\u5371\u967A / {condition}" }
		,{ "JOINT CAP OFFER / REACH {relief} IN {seconds}S / {crates} CRATES / {condition}", L"\u8054\u5408\u9650\u4EF7\u6761\u4EF6 / {seconds}\u79D2\u5185\u8FFD\u4E0A{relief} / {crates}\u7BB1 / {condition}", "JOINT CAP OFFER / REACH {relief} IN {seconds}S / {crates} CRATES / {condition}", L"\u5171\u540C\u4E0A\u9650\u306E\u63D0\u6848 / {seconds}\u79D2\u4EE5\u5185\u306B{relief}\u3078 / {crates}\u7BB1 / {condition}" }
		,{ "RACING PUBLIC RELIEF TO {target} / {crates} HIGH-PRICE CRATES / SOUTH BYPASS / {condition}", L"\u4E0E\u516C\u5171\u6551\u6D4E\u7ADE\u901F\u524D\u5F80{target} / {crates}\u7BB1\u9AD8\u4EF7\u8D27 / \u5357\u4FA7\u65C1\u8DEF / {condition}", "RACING PUBLIC RELIEF TO {target} / {crates} HIGH-PRICE CRATES / SOUTH BYPASS / {condition}", L"\u516C\u5171\u6551\u63F4\u3068{target}\u3078\u7AF6\u8D70 / \u9AD8\u5024\u7269\u8CC7{crates}\u7BB1 / \u5357\u8FC2\u56DE\u8DEF / {condition}" }
		,{ "JOINT-CAPPED PUBLIC RELIEF TO {target} / {crates} CRATES / PRIVATE PARTNER ACTIVE / {condition}", L"\u8054\u5408\u9650\u4EF7\u516C\u5171\u6551\u6D4E\u524D\u5F80{target} / {crates}\u7BB1 / \u79C1\u4EBA\u4F19\u4F34\u5DF2\u884C\u52A8 / {condition}", "JOINT-CAPPED PUBLIC RELIEF TO {target} / {crates} CRATES / PRIVATE PARTNER ACTIVE / {condition}", L"\u5171\u540C\u4FA1\u683C\u4E0A\u9650\u306E\u516C\u5171\u6551\u63F4 {target}\u3078 / {crates}\u7BB1 / \u6C11\u9593\u5354\u529B\u968A\u304C\u884C\u52D5\u4E2D / {condition}" }
		,{ "SHORT_CAPPED {crates}", L"\u9650\u4EF7 {crates}\u7BB1", "SHORT_CAPPED {crates}", L"\u4E0A\u9650\u4FA1\u683C {crates}\u7BB1" }
		,{ "SHORT_CAP_OFFER {seconds}S", L"\u9650\u4EF7\u6761\u4EF6 {seconds}\u79D2", "SHORT_CAP_OFFER {seconds}S", L"\u4E0A\u9650\u63D0\u6848 {seconds}\u79D2" }
		,{ "SHORT_RACE {crates}", L"\u7ADE\u901F {crates}\u7BB1", "SHORT_RACE {crates}", L"\u7AF6\u8D70 {crates}\u7BB1" }
		,{ "THE JOINT RATION OFFER IS ALREADY RUNNING. REACH {relief} WITHIN {seconds}S; REPEATED TALKS CANNOT EXTEND THE WINDOW.", L"\u8054\u5408\u914D\u7ED9\u63D0\u6848\u5DF2\u5728\u8BA1\u65F6\u3002{seconds}\u79D2\u5185\u8FFD\u4E0A{relief}\uFF1B\u91CD\u590D\u4EA4\u8C08\u4E0D\u4F1A\u5EF6\u957F\u65F6\u9650\u3002", "THE JOINT RATION OFFER IS ALREADY RUNNING. REACH {relief} WITHIN {seconds}S; REPEATED TALKS CANNOT EXTEND THE WINDOW.", L"\u5171\u540C\u914D\u7D66\u306E\u63D0\u6848\u306F\u3059\u3067\u306B\u6642\u9593\u5236\u9650\u4E2D\u3002{seconds}\u79D2\u4EE5\u5185\u306B{relief}\u3078\u8FFD\u3044\u3064\u3051\u3002\u7E70\u308A\u8FD4\u3057\u8A71\u3057\u3066\u3082\u5236\u9650\u6642\u9593\u306F\u5EF6\u3073\u306A\u3044\u3002" }
		,{ "PRICE CAPPED / {crates} CRATES / SPLIT ROADS / {condition}", L"\u5DF2\u9650\u4EF7 / {crates}\u7BB1 / \u5206\u8DEF\u8FD0\u8F93 / {condition}", "PRICE CAPPED / {crates} CRATES / SPLIT ROADS / {condition}", L"\u4FA1\u683C\u4E0A\u9650 / {crates}\u7BB1 / \u5225\u7D4C\u8DEF / {condition}" }
		,{ "CAP OFFER {seconds}S / REACH PUBLIC RELIEF / {crates} CRATES / {condition}", L"\u9650\u4EF7\u6761\u4EF6 {seconds}\u79D2 / \u8FFD\u4E0A\u516C\u5171\u6551\u6D4E / {crates}\u7BB1 / {condition}", "CAP OFFER {seconds}S / REACH PUBLIC RELIEF / {crates} CRATES / {condition}", L"\u4E0A\u9650\u63D0\u6848 {seconds}\u79D2 / \u516C\u5171\u6551\u63F4\u3078 / {crates}\u7BB1 / {condition}" }
		,{ "SHORTAGE RACE / {crates} CRATES / SOUTH ROAD / {condition}", L"\u77ED\u7F3A\u7ADE\u901F / {crates}\u7BB1 / \u5357\u8DEF / {condition}", "SHORTAGE RACE / {crates} CRATES / SOUTH ROAD / {condition}", L"\u4E0D\u8DB3\u7AF6\u8D70 / {crates}\u7BB1 / \u5357\u8DEF / {condition}" }
		,{ "Sunmarket Rationers", L"\u65E5\u5E02\u914D\u7ED9\u5546\u56E2", "Sunmarket Rationers", L"\u30B5\u30F3\u30DE\u30FC\u30B1\u30C3\u30C8\u914D\u7D66\u5546\u56E3" }
		,{ "Factor Nima", L"\u4EE3\u7406\u59AE\u739B", "Factor Nima", L"\u5546\u4F1A\u4EE3\u7406\u30CB\u30DE" }
		,{ "Shortage rival | private supply", L"\u77ED\u7F3A\u7ADE\u4E89\u5546\u961F | \u79C1\u4EBA\u8865\u7ED9", "Shortage rival | private supply", L"\u4E0D\u8DB3\u5E02\u5834\u306E\u7AF6\u5408 | \u6C11\u9593\u88DC\u7D66" }
		,{ "CAP {seconds}S / PUBLIC RELIEF / {crates} CRATES / {condition}", L"\u9650\u4EF7 {seconds}\u79D2 / \u516C\u5171\u6551\u6D4E / {crates}\u7BB1 / {condition}", "CAP {seconds}S / PUBLIC RELIEF / {crates} CRATES / {condition}", L"\u4E0A\u9650 {seconds}\u79D2 / \u516C\u5171\u6551\u63F4 / {crates}\u7BB1 / {condition}" }
		,{ "Sunmarket Rations", L"\u65E5\u5E02\u914D\u7ED9\u961F", "Sunmarket Rations", L"\u30B5\u30F3\u30DE\u30FC\u30B1\u30C3\u30C8\u914D\u7D66\u968A" }
		,{ "Nima", L"\u59AE\u739B", "Nima", L"\u30CB\u30DE" }
		,{ "TWO PRIORITY RELIEF CRATES ARE WAITING AT GREENFALL GATE. DELIVER THEM BEFORE MARKET PORTERS CLAIM THEM.", L"\u7EFF\u7011\u9547\u95E8\u53E3\u6709\u4E24\u7BB1\u4F18\u5148\u6551\u6D4E\u7269\u8D44\u3002\u8BF7\u5728\u5E02\u573A\u642C\u8FD0\u5DE5\u62FF\u8D70\u524D\u5B8C\u6210\u5206\u914D\u3002", "TWO PRIORITY RELIEF CRATES ARE WAITING AT GREENFALL GATE. DELIVER THEM BEFORE MARKET PORTERS CLAIM THEM.", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u9580\u306B\u512A\u5148\u6551\u63F4\u7269\u8CC7\u304C2\u7BB1\u3042\u308B\u3002\u5E02\u5834\u306E\u904B\u642C\u4EBA\u306B\u78BA\u4FDD\u3055\u308C\u308B\u524D\u306B\u914D\u5206\u305B\u3088\u3002" }
		,{ "NO PRIORITY RELIEF DELIVERY IS WAITING.", L"\u76EE\u524D\u6CA1\u6709\u7B49\u5F85\u5206\u914D\u7684\u4F18\u5148\u6551\u6D4E\u7269\u8D44\u3002", "NO PRIORITY RELIEF DELIVERY IS WAITING.", L"\u73FE\u5728\u3001\u914D\u5206\u5F85\u3061\u306E\u512A\u5148\u6551\u63F4\u7269\u8CC7\u306F\u306A\u3044\u3002" }
		,{ "PRIORITY CRATE RETURNED TO THE GATE DEPOT.", L"\u4F18\u5148\u7269\u8D44\u7BB1\u5DF2\u653E\u56DE\u57CE\u95E8\u8D27\u6808\u3002", "PRIORITY CRATE RETURNED TO THE GATE DEPOT.", L"\u512A\u5148\u7269\u8CC7\u7BB1\u3092\u9580\u306E\u96C6\u7A4D\u6240\u3078\u623B\u3057\u305F\u3002" }
		,{ "CRATE SECURED IN BOTH HANDS. CHOOSE THE GRANARY, WATCH, OR MARKET.", L"\u5DF2\u7528\u53CC\u624B\u62B1\u7A33\u8D27\u7BB1\u3002\u9009\u62E9\u7CAE\u4ED3\u3001\u5B88\u5907\u5C97\u6216\u5E02\u573A\u3002", "CRATE SECURED IN BOTH HANDS. CHOOSE THE GRANARY, WATCH, OR MARKET.", L"\u4E21\u624B\u3067\u7BB1\u3092\u78BA\u4FDD\u3057\u305F\u3002\u7A40\u5009\u3001\u885B\u5175\u8A70\u6240\u3001\u5E02\u5834\u304B\u3089\u9078\u3079\u3002" }
		,{ "THE GATE DEPOT HAS NO CRATES LEFT.", L"\u57CE\u95E8\u8D27\u6808\u5DF2\u7ECF\u6CA1\u6709\u8D27\u7BB1\u3002", "THE GATE DEPOT HAS NO CRATES LEFT.", L"\u9580\u306E\u96C6\u7A4D\u6240\u306B\u7BB1\u306F\u6B8B\u3063\u3066\u3044\u306A\u3044\u3002" }
		,{ "COLLECT A PRIORITY CRATE FROM GREENFALL GATE FIRST.", L"\u5148\u53BB\u7EFF\u7011\u9547\u57CE\u95E8\u9886\u53D6\u4E00\u7BB1\u4F18\u5148\u7269\u8D44\u3002", "COLLECT A PRIORITY CRATE FROM GREENFALL GATE FIRST.", L"\u5148\u306B\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u9580\u3067\u512A\u5148\u7269\u8CC7\u7BB1\u3092\u53D7\u3051\u53D6\u308C\u3002" }
		,{ "THIS ALLOCATION POINT ALREADY RECEIVED A PRIORITY CRATE.", L"\u8FD9\u4E2A\u5206\u914D\u70B9\u5DF2\u7ECF\u6536\u5230\u4E00\u7BB1\u4F18\u5148\u7269\u8D44\u3002", "THIS ALLOCATION POINT ALREADY RECEIVED A PRIORITY CRATE.", L"\u3053\u306E\u914D\u5206\u5148\u306F\u3059\u3067\u306B\u512A\u5148\u7269\u8CC7\u7BB1\u3092\u53D7\u3051\u53D6\u3063\u3066\u3044\u308B\u3002" }
		,{ "PRIORITY CRATE DELIVERED TO THE {destination}. THE TOWN WILL REMEMBER THIS ALLOCATION.", L"\u4F18\u5148\u7269\u8D44\u5DF2\u9001\u5230{destination}\u3002\u57CE\u9547\u4F1A\u8BB0\u4F4F\u8FD9\u6B21\u5206\u914D\u3002", "PRIORITY CRATE DELIVERED TO THE {destination}. THE TOWN WILL REMEMBER THIS ALLOCATION.", L"\u512A\u5148\u7269\u8CC7\u7BB1\u3092{destination}\u3078\u5C4A\u3051\u305F\u3002\u753A\u306F\u3053\u306E\u914D\u5206\u3092\u8A18\u61B6\u3059\u308B\u3002" }
		,{ "GRANARY", L"\u7CAE\u4ED3", "GRANARY", L"\u7A40\u5009" }
		,{ "WATCH", L"\u5B88\u5907\u5C97", "WATCH", L"\u885B\u5175\u8A70\u6240" }
		,{ "MARKET", L"\u5E02\u573A", "MARKET", L"\u5E02\u5834" }
		,{ "YOU LEFT GREENFALL; THE PRIORITY CRATE WAS RETURNED TO THE GATE DEPOT.", L"\u4F60\u79BB\u5F00\u4E86\u7EFF\u7011\u9547\uFF1B\u4F18\u5148\u7269\u8D44\u7BB1\u5DF2\u9001\u56DE\u57CE\u95E8\u8D27\u6808\u3002", "YOU LEFT GREENFALL; THE PRIORITY CRATE WAS RETURNED TO THE GATE DEPOT.", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u3092\u96E2\u308C\u305F\u305F\u3081\u3001\u512A\u5148\u7269\u8CC7\u7BB1\u306F\u9580\u306E\u96C6\u7A4D\u6240\u3078\u623B\u3055\u308C\u305F\u3002" }
		,{ "RELIEF ALLOCATION STARTED: 95 SECONDS, TWO CRATES, THREE COMPETING NEEDS.", L"\u6551\u6D4E\u5206\u914D\u5F00\u59CB\uFF1A95\u79D2\u3001\u4E24\u7BB1\u7269\u8D44\u3001\u4E09\u4E2A\u4E92\u76F8\u7ADE\u4E89\u7684\u9700\u6C42\u3002", "RELIEF ALLOCATION STARTED: 95 SECONDS, TWO CRATES, THREE COMPETING NEEDS.", L"\u6551\u63F4\u914D\u5206\u958B\u59CB\uFF1A95\u79D2\u30012\u7BB1\u3001\u7AF6\u5408\u3059\u308B3\u3064\u306E\u9700\u8981\u3002" }
		,{ "30 SECONDS: MARKET PORTERS ARE MOVING TOWARD THE UNCLAIMED RELIEF.", L"\u8FD8\u526930\u79D2\uFF1A\u5E02\u573A\u642C\u8FD0\u5DE5\u6B63\u8D76\u5F80\u65E0\u4EBA\u8BA4\u9886\u7684\u6551\u6D4E\u7269\u8D44\u3002", "30 SECONDS: MARKET PORTERS ARE MOVING TOWARD THE UNCLAIMED RELIEF.", L"\u6B8B\u308A30\u79D2\uFF1A\u5E02\u5834\u306E\u904B\u642C\u4EBA\u304C\u672A\u914D\u5206\u306E\u6551\u63F4\u7269\u8CC7\u3078\u5411\u304B\u3063\u3066\u3044\u308B\u3002" }
		,{ "10 SECONDS: DELIVER NOW OR THE PORTERS TAKE THE REMAINING CRATES.", L"\u8FD8\u526910\u79D2\uFF1A\u7ACB\u523B\u9001\u8FBE\uFF0C\u5426\u5219\u642C\u8FD0\u5DE5\u4F1A\u62FF\u8D70\u5269\u4F59\u8D27\u7BB1\u3002", "10 SECONDS: DELIVER NOW OR THE PORTERS TAKE THE REMAINING CRATES.", L"\u6B8B\u308A10\u79D2\uFF1A\u4ECA\u5C4A\u3051\u306A\u3051\u308C\u3070\u904B\u642C\u4EBA\u304C\u6B8B\u308A\u306E\u7BB1\u3092\u78BA\u4FDD\u3059\u308B\u3002" }
		,{ "TIME EXPIRED. MARKET PORTERS CLAIMED THE REMAINING RELIEF; SUPPLY ROSE, BUT PUBLIC TRUST AND SECURITY SUFFERED.", L"\u65F6\u95F4\u5DF2\u5230\u3002\u5E02\u573A\u642C\u8FD0\u5DE5\u62FF\u8D70\u4E86\u5269\u4F59\u6551\u6D4E\u7269\u8D44\uFF1B\u4F9B\u7ED9\u4E0A\u5347\uFF0C\u4F46\u516C\u5171\u4FE1\u4EFB\u4E0E\u6CBB\u5B89\u53D7\u635F\u3002", "TIME EXPIRED. MARKET PORTERS CLAIMED THE REMAINING RELIEF; SUPPLY ROSE, BUT PUBLIC TRUST AND SECURITY SUFFERED.", L"\u6642\u9593\u5207\u308C\u3002\u5E02\u5834\u306E\u904B\u642C\u4EBA\u304C\u6B8B\u308A\u306E\u6551\u63F4\u7269\u8CC7\u3092\u78BA\u4FDD\u3057\u305F\u3002\u4F9B\u7D66\u306F\u5897\u3048\u305F\u304C\u3001\u516C\u5171\u306E\u4FE1\u983C\u3068\u6CBB\u5B89\u306F\u60AA\u5316\u3057\u305F\u3002" }
		,{ "Return Priority Relief Crate", L"\u653E\u56DE\u4F18\u5148\u7269\u8D44\u7BB1", "Return Priority Relief Crate", L"\u512A\u5148\u7269\u8CC7\u7BB1\u3092\u623B\u3059" }
		,{ "Collect Priority Relief Crate", L"\u9886\u53D6\u4F18\u5148\u7269\u8D44\u7BB1", "Collect Priority Relief Crate", L"\u512A\u5148\u7269\u8CC7\u7BB1\u3092\u53D7\u3051\u53D6\u308B" }
		,{ "Deliver Priority Relief Crate", L"\u4EA4\u4ED8\u4F18\u5148\u7269\u8D44\u7BB1", "Deliver Priority Relief Crate", L"\u512A\u5148\u7269\u8CC7\u7BB1\u3092\u5C4A\u3051\u308B" }
		,{ "Inspect Relief Allocation Point", L"\u67E5\u770B\u6551\u6D4E\u5206\u914D\u70B9", "Inspect Relief Allocation Point", L"\u6551\u63F4\u7269\u8CC7\u306E\u914D\u5206\u5148\u3092\u78BA\u8A8D" }
		,{ "{seconds}s left | {depot} at depot | {delivered}/2 delivered", L"\u5269\u4F59{seconds}\u79D2 | \u8D27\u6808{depot}\u7BB1 | \u5DF2\u9001\u8FBE{delivered}/2", "{seconds}s left | {depot} at depot | {delivered}/2 delivered", L"\u6B8B\u308A{seconds}\u79D2 | \u96C6\u7A4D\u6240{depot}\u7BB1 | \u914D\u9054{delivered}/2" }
		,{ "No priority relief delivery is waiting.", L"\u76EE\u524D\u6CA1\u6709\u7B49\u5F85\u5206\u914D\u7684\u4F18\u5148\u6551\u6D4E\u7269\u8D44\u3002", "No priority relief delivery is waiting.", L"\u73FE\u5728\u3001\u914D\u5206\u5F85\u3061\u306E\u512A\u5148\u6551\u63F4\u7269\u8CC7\u306F\u306A\u3044\u3002" }
		,{ "Granary eases shortage; watch raises security; market boosts trade but may empower price capture.", L"\u7CAE\u4ED3\u7F13\u89E3\u77ED\u7F3A\uFF1B\u5B88\u5907\u5C97\u63D0\u5347\u6CBB\u5B89\uFF1B\u5E02\u573A\u4FC3\u8FDB\u8D38\u6613\uFF0C\u4F46\u53EF\u80FD\u5F3A\u5316\u4EF7\u683C\u63A7\u5236\u3002", "Granary eases shortage; watch raises security; market boosts trade but may empower price capture.", L"\u7A40\u5009\u306F\u4E0D\u8DB3\u3092\u548C\u3089\u3052\u3001\u885B\u5175\u8A70\u6240\u306F\u6CBB\u5B89\u3092\u9AD8\u3081\u3001\u5E02\u5834\u306F\u4EA4\u6613\u3092\u4F38\u3070\u3059\u304C\u4FA1\u683C\u652F\u914D\u3092\u5F37\u3081\u308B\u6050\u308C\u304C\u3042\u308B\u3002" }
		,{ "Greenfall Hunger Foragers", L"\u7EFF\u7011\u9547\u9965\u8352\u91C7\u7CAE\u961F", "Greenfall Hunger Foragers", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u98E2\u9913\u63A1\u96C6\u968A" }
		,{ "Mara Reedhand", L"\u739B\u62C9\u00B7\u82A6\u624B", "Mara Reedhand", L"\u30DE\u30FC\u30E9\u30FB\u30EA\u30FC\u30C9\u30CF\u30F3\u30C9" }
		,{ "Greenfall Granary Commons", L"\u7EFF\u7011\u9547\u7CAE\u4ED3\u516C\u793E", "Greenfall Granary Commons", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u7A40\u5009\u5171\u540C\u4F53" }
		,{ "Village foragers | granary need unanswered", L"\u6751\u5E84\u91C7\u7CAE\u961F | \u7CAE\u4ED3\u9700\u6C42\u672A\u83B7\u56DE\u5E94", "Village foragers | granary need unanswered", L"\u6751\u306E\u63A1\u96C6\u968A | \u7A40\u5009\u306E\u8981\u8ACB\u306F\u672A\u5BFE\u5FDC" }
		,{ "Wild Forest Hunger Band", L"\u8352\u91CE\u68EE\u6797\u9965\u997F\u56E2\u4F19", "Wild Forest Hunger Band", L"\u30EF\u30A4\u30EB\u30C9\u30D5\u30A9\u30EC\u30B9\u30C8\u98E2\u9913\u56E3" }
		,{ "Grubfang", L"\u86F4\u7259", "Grubfang", L"\u30B0\u30E9\u30D6\u30D5\u30A1\u30F3\u30B0" }
		,{ "Wild Forest Hunger Camp", L"\u8352\u91CE\u68EE\u6797\u9965\u997F\u8425\u5730", "Wild Forest Hunger Camp", L"\u30EF\u30A4\u30EB\u30C9\u30D5\u30A9\u30EC\u30B9\u30C8\u98E2\u9913\u91CE\u55B6\u5730" }
		,{ "Goblin foragers | hunting village food", L"\u54E5\u5E03\u6797\u91C7\u7CAE\u8005 | \u730E\u53D6\u6751\u5E84\u98DF\u7269", "Goblin foragers | hunting village food", L"\u30B4\u30D6\u30EA\u30F3\u63A1\u96C6\u8005 | \u6751\u306E\u98DF\u6599\u3092\u72D9\u3046" }
		,{ "SEEKING WILD FOOD", L"\u5BFB\u627E\u91CE\u5916\u98DF\u7269", "SEEKING WILD FOOD", L"\u91CE\u5916\u306E\u98DF\u6599\u3092\u63A2\u7D22\u4E2D" }
		,{ "AWAITING SEED STORE DECISION", L"\u7B49\u5F85\u79CD\u7CAE\u4ED3\u51B3\u5B9A", "AWAITING SEED STORE DECISION", L"\u7A2E\u3082\u307F\u5EAB\u306E\u6C7A\u5B9A\u5F85\u3061" }
		,{ "HARVESTING WILD FOOD", L"\u91C7\u96C6\u91CE\u5916\u98DF\u7269", "HARVESTING WILD FOOD", L"\u91CE\u5916\u306E\u98DF\u6599\u3092\u63A1\u96C6\u4E2D" }
		,{ "HARVESTING WILD FOOD - RAIDERS CLEARED", L"\u91C7\u96C6\u91CE\u5916\u98DF\u7269 - \u88AD\u51FB\u8005\u5DF2\u6E05\u9664", "HARVESTING WILD FOOD - RAIDERS CLEARED", L"\u91CE\u5916\u306E\u98DF\u6599\u3092\u63A1\u96C6\u4E2D - \u8972\u6483\u8005\u6392\u9664\u6E08\u307F" }
		,{ "RETURNING WITH FORAGED FOOD", L"\u643A\u5E26\u91C7\u96C6\u98DF\u7269\u8FD4\u7A0B", "RETURNING WITH FORAGED FOOD", L"\u63A1\u96C6\u3057\u305F\u98DF\u6599\u3092\u904B\u3093\u3067\u5E30\u9084\u4E2D" }
		,{ "RAIDED - RETURNING EMPTY AND WOUNDED", L"\u906D\u5230\u88AD\u51FB - \u8D1F\u4F24\u7A7A\u624B\u8FD4\u7A0B", "RAIDED - RETURNING EMPTY AND WOUNDED", L"\u8972\u6483\u88AB\u5BB3 - \u8CA0\u50B7\u3057\u624B\u3076\u3089\u3067\u5E30\u9084\u4E2D" }
		,{ "CARRYING STOLEN FORAGED FOOD", L"\u643A\u5E26\u62A2\u6765\u7684\u91C7\u96C6\u98DF\u7269", "CARRYING STOLEN FORAGED FOOD", L"\u596A\u3063\u305F\u63A1\u96C6\u98DF\u6599\u3092\u904B\u642C\u4E2D" }
		,{ "RETURNING TO FOREST HUNGER CAMP", L"\u8FD4\u56DE\u68EE\u6797\u9965\u997F\u8425\u5730", "RETURNING TO FOREST HUNGER CAMP", L"\u68EE\u306E\u98E2\u9913\u91CE\u55B6\u5730\u3078\u5E30\u9084\u4E2D" }
		,{ "HUNTING GREENFALL FORAGERS", L"\u8FFD\u730E\u7EFF\u7011\u9547\u91C7\u7CAE\u961F", "HUNTING GREENFALL FORAGERS", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u63A1\u96C6\u968A\u3092\u8FFD\u8DE1\u4E2D" }
		,{ "EMERGENCY SEED STORE OPENED", L"\u5E94\u6025\u79CD\u7CAE\u4ED3\u5DF2\u5F00\u653E", "EMERGENCY SEED STORE OPENED", L"\u7DCA\u6025\u7A2E\u3082\u307F\u5EAB\u3092\u958B\u653E" }
		,{ "FOOD DELIVERED - PARTY STOOD DOWN", L"\u98DF\u7269\u5DF2\u4EA4\u4ED8 - \u961F\u4F0D\u89E3\u6563", "FOOD DELIVERED - PARTY STOOD DOWN", L"\u98DF\u6599\u642C\u5165\u5B8C\u4E86 - \u968A\u306F\u89E3\u6563" }
		,{ "RETURNED EMPTY - PARTY STOOD DOWN", L"\u7A7A\u624B\u8FD4\u56DE - \u961F\u4F0D\u89E3\u6563", "RETURNED EMPTY - PARTY STOOD DOWN", L"\u624B\u3076\u3089\u3067\u5E30\u9084 - \u968A\u306F\u89E3\u6563" }
		,{ "PLAYER DRIVEN OFF - HUNTING FORAGERS", L"\u51FB\u9000\u73A9\u5BB6 - \u7EE7\u7EED\u8FFD\u730E\u91C7\u7CAE\u961F", "PLAYER DRIVEN OFF - HUNTING FORAGERS", L"\u30D7\u30EC\u30A4\u30E4\u30FC\u3092\u6483\u9000 - \u63A1\u96C6\u968A\u3092\u8FFD\u8DE1\u4E2D" }
		,{ "CHECK WILD FOOD HARVEST", L"\u67E5\u770B\u91CE\u5916\u91C7\u7CAE", "CHECK WILD FOOD HARVEST", L"\u91CE\u5916\u63A1\u96C6\u3092\u78BA\u8A8D" }
		,{ "CHECK RETURNING FORAGERS", L"\u67E5\u770B\u8FD4\u7A0B\u91C7\u7CAE\u961F", "CHECK RETURNING FORAGERS", L"\u5E30\u9084\u4E2D\u306E\u63A1\u96C6\u968A\u3092\u78BA\u8A8D" }
		,{ "CONFIRM OPENING SEED STORE", L"\u786E\u8BA4\u5F00\u653E\u79CD\u7CAE\u4ED3", "CONFIRM OPENING SEED STORE", L"\u7A2E\u3082\u307F\u5EAB\u306E\u958B\u653E\u3092\u78BA\u5B9A" }
		,{ "REVIEW EMERGENCY SEED STORE", L"\u5546\u8BAE\u5E94\u6025\u79CD\u7CAE\u4ED3", "REVIEW EMERGENCY SEED STORE", L"\u7DCA\u6025\u7A2E\u3082\u307F\u5EAB\u3092\u691C\u8A0E" }
		,{ "INTERCEPT HUNGER BAND", L"\u622A\u51FB\u9965\u997F\u56E2\u4F19", "INTERCEPT HUNGER BAND", L"\u98E2\u9913\u56E3\u3092\u8FCE\u6483" }
		,{ "GREENFALL FORAGING RESPONSE", L"\u7EFF\u7011\u9547\u91C7\u7CAE\u5E94\u5BF9", "GREENFALL FORAGING RESPONSE", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u63A1\u96C6\u5BFE\u5FDC" }
		,{ "HUNGER BAND", L"\u9965\u997F\u56E2\u4F19", "HUNGER BAND", L"\u98E2\u9913\u56E3" }
		,{ "WILD FOOD HARVEST / {seconds}S / THREAT {threat} / {condition}", L"\u91CE\u5916\u91C7\u7CAE / {seconds}\u79D2 / \u5A01\u80C1{threat} / {condition}", "WILD FOOD HARVEST / {seconds}S / THREAT {threat} / {condition}", L"\u91CE\u5916\u63A1\u96C6 / {seconds}\u79D2 / \u8105\u5A01{threat} / {condition}" }
		,{ "RETURNING TO GREENFALL / {food} FOOD / {condition}", L"\u8FD4\u56DE\u7EFF\u7011\u9547 / {food}\u4EFD\u98DF\u7269 / {condition}", "RETURNING TO GREENFALL / {food} FOOD / {condition}", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u3078\u5E30\u9084 / \u98DF\u6599{food} / {condition}" }
		,{ "SEED STORE DECISION / CONFIRM {seconds}S / {condition}", L"\u79CD\u7CAE\u4ED3\u51B3\u5B9A / {seconds}\u79D2\u5185\u786E\u8BA4 / {condition}", "SEED STORE DECISION / CONFIRM {seconds}S / {condition}", L"\u7A2E\u3082\u307F\u5EAB\u306E\u6C7A\u5B9A / {seconds}\u79D2\u4EE5\u5185\u306B\u78BA\u5B9A / {condition}" }
		,{ "GRANARY NEGLECTED / FORAGING TO WILD FOREST / {condition}", L"\u7CAE\u4ED3\u88AB\u5FFD\u7565 / \u524D\u5F80\u8352\u91CE\u68EE\u6797\u91C7\u7CAE / {condition}", "GRANARY NEGLECTED / FORAGING TO WILD FOREST / {condition}", L"\u7A40\u5009\u306F\u672A\u6551\u63F4 / \u30EF\u30A4\u30EB\u30C9\u30D5\u30A9\u30EC\u30B9\u30C8\u3078\u63A1\u96C6 / {condition}" }
		,{ "STOLE {food} FOOD / RETURNING TO FOREST / {condition}", L"\u62A2\u8D70{food}\u4EFD\u98DF\u7269 / \u8FD4\u56DE\u68EE\u6797 / {condition}", "STOLE {food} FOOD / RETURNING TO FOREST / {condition}", L"\u98DF\u6599{food}\u3092\u5F37\u596A / \u68EE\u3078\u5E30\u9084 / {condition}" }
		,{ "HUNTING GREENFALL FORAGERS / INTERCEPT NOW / {condition}", L"\u8FFD\u730E\u7EFF\u7011\u9547\u91C7\u7CAE\u961F / \u7ACB\u5373\u622A\u51FB / {condition}", "HUNTING GREENFALL FORAGERS / INTERCEPT NOW / {condition}", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u63A1\u96C6\u968A\u3092\u8FFD\u8DE1 / \u4ECA\u3059\u3050\u8FCE\u6483 / {condition}" }
		,{ "SHORT_HARVEST {seconds}S", L"\u91C7\u7CAE {seconds}\u79D2", "SHORT_HARVEST {seconds}S", L"\u63A1\u96C6 {seconds}\u79D2" }
		,{ "SHORT_FOOD_RETURN {food}", L"\u98DF\u7269\u8FD4\u7A0B {food}", "SHORT_FOOD_RETURN {food}", L"\u98DF\u6599\u5E30\u9084 {food}" }
		,{ "SHORT_FORAGING", L"\u91C7\u7CAE\u51FA\u53D1", "SHORT_FORAGING", L"\u63A1\u96C6\u51FA\u767A" }
		,{ "SHORT_STOLEN_FOOD {food}", L"\u593A\u7CAE {food}", "SHORT_STOLEN_FOOD {food}", L"\u596A\u53D6\u98DF\u6599 {food}" }
		,{ "SHORT_HUNGER_BAND", L"\u9965\u997F\u56E2\u4F19", "SHORT_HUNGER_BAND", L"\u98E2\u9913\u56E3" }
		,{ "Ironford Shaken Deserters", L"\u94C1\u7089\u57CE\u52A8\u6447\u9003\u5175", "Ironford Shaken Deserters", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u52D5\u63FA\u8131\u8D70\u5175" }
		,{ "Sergeant Hal Veyr", L"\u54C8\u5C14\u00B7\u7EF4\u5C14\u519B\u58EB", "Sergeant Hal Veyr", L"\u30CF\u30EB\u30FB\u30F4\u30A7\u30A4\u30EB\u8ECD\u66F9" }
		,{ "Ironford Casualty Column", L"\u94C1\u7089\u57CE\u4F24\u4EA1\u7EB5\u961F", "Ironford Casualty Column", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u640D\u8017\u7E26\u968A" }
		,{ "Shaken survivors | fleeing toward Old Ruins", L"\u52A8\u6447\u7684\u5E78\u5B58\u8005 | \u6B63\u9003\u5F80\u65E7\u9057\u8FF9", "Shaken survivors | fleeing toward Old Ruins", L"\u52D5\u63FA\u3057\u305F\u751F\u5B58\u8005 | \u53E4\u304D\u907A\u8DE1\u3078\u9003\u8D70\u4E2D" }
		,{ "FLEEING DISCIPLINE - AMNESTY POSSIBLE", L"\u9003\u79BB\u519B\u7EAA - \u53EF\u529D\u5176\u63A5\u53D7\u8D66\u514D", "FLEEING DISCIPLINE - AMNESTY POSSIBLE", L"\u8ECD\u898F\u304B\u3089\u9003\u8D70\u4E2D - \u6069\u8D66\u53EF\u80FD" }
		,{ "FIELD AMNESTY OFFERED - 9 SECONDS", L"\u5DF2\u63D0\u51FA\u6218\u5730\u8D66\u514D - 9\u79D2", "FIELD AMNESTY OFFERED - 9 SECONDS", L"\u6226\u5730\u6069\u8D66\u3092\u63D0\u793A - 9\u79D2" }
		,{ "AMNESTIED - RETURNING AS CIVILIANS", L"\u5DF2\u83B7\u8D66\u514D - \u4EE5\u5E73\u6C11\u8EAB\u4EFD\u8FD4\u56DE", "AMNESTIED - RETURNING AS CIVILIANS", L"\u6069\u8D66\u6E08\u307F - \u5E02\u6C11\u3068\u3057\u3066\u5E30\u9084\u4E2D" }
		,{ "AMNESTY LAPSED - FLEEING TO OUTLAWS", L"\u8D66\u514D\u5931\u6548 - \u6B63\u9003\u5411\u532A\u5F92", "AMNESTY LAPSED - FLEEING TO OUTLAWS", L"\u6069\u8D66\u5931\u52B9 - \u7121\u6CD5\u8005\u3078\u9003\u8D70\u4E2D" }
		,{ "AMNESTIED - RETURNED AS CIVILIANS", L"\u5DF2\u83B7\u8D66\u514D - \u4EE5\u5E73\u6C11\u8EAB\u4EFD\u5F52\u6765", "AMNESTIED - RETURNED AS CIVILIANS", L"\u6069\u8D66\u6E08\u307F - \u5E02\u6C11\u3068\u3057\u3066\u5E30\u9084" }
		,{ "Old Ruins Deserter Band", L"\u65E7\u9057\u8FF9\u9003\u5175\u532A\u5E2E", "Old Ruins Deserter Band", L"\u53E4\u304D\u907A\u8DE1\u306E\u8131\u8D70\u5175\u56E3" }
		,{ "Old Ruins Outlaw Camp", L"\u65E7\u9057\u8FF9\u532A\u5F92\u8425\u5730", "Old Ruins Outlaw Camp", L"\u53E4\u304D\u907A\u8DE1\u306E\u7121\u6CD5\u8005\u91CE\u55B6\u5730" }
		,{ "Hardened deserters | raiding Ironford road", L"\u987D\u56FA\u9003\u5175 | \u88AD\u51FB\u94C1\u7089\u57CE\u9053\u8DEF", "Hardened deserters | raiding Ironford road", L"\u5F37\u786C\u5316\u3057\u305F\u8131\u8D70\u5175 | \u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u8857\u9053\u3092\u8972\u6483" }
		,{ "DESERTERS JOINED THE OUTLAWS", L"\u9003\u5175\u5DF2\u52A0\u5165\u532A\u5F92", "DESERTERS JOINED THE OUTLAWS", L"\u8131\u8D70\u5175\u304C\u7121\u6CD5\u8005\u306B\u5408\u6D41" }
		,{ "PLAYER REPORT - INTERCEPTING DESERTERS", L"\u73A9\u5BB6\u62A5\u544A - \u6B63\u622A\u51FB\u9003\u5175", "PLAYER REPORT - INTERCEPTING DESERTERS", L"\u30D7\u30EC\u30A4\u30E4\u30FC\u5831\u544A - \u8131\u8D70\u5175\u3092\u8FCE\u6483\u4E2D" }
		,{ "PLAYER DRIVEN OFF - FLEEING TO OLD RUINS", L"\u5DF2\u51FB\u9000\u73A9\u5BB6 - \u6B63\u9003\u5F80\u65E7\u9057\u8FF9", "PLAYER DRIVEN OFF - FLEEING TO OLD RUINS", L"\u30D7\u30EC\u30A4\u30E4\u30FC\u3092\u6483\u9000 - \u53E4\u304D\u907A\u8DE1\u3078\u9003\u8D70\u4E2D" }
		,{ "Force Deserter Surrender", L"\u8FEB\u4F7F\u9003\u5175\u6295\u964D", "Force Deserter Surrender", L"\u8131\u8D70\u5175\u3092\u964D\u4F0F\u3055\u305B\u308B" }
		,{ "Confront Deserters", L"\u62E6\u4E0B\u9003\u5175", "Confront Deserters", L"\u8131\u8D70\u5175\u3092\u547C\u3073\u6B62\u3081\u308B" }
		,{ "FORCE DESERTER SURRENDER", L"\u8FEB\u4F7F\u9003\u5175\u6295\u964D", "FORCE DESERTER SURRENDER", L"\u8131\u8D70\u5175\u3092\u964D\u4F0F\u3055\u305B\u308B" }
		,{ "CHECK AMNESTIED RETURN", L"\u67E5\u770B\u83B7\u8D66\u8FD4\u7A0B", "CHECK AMNESTIED RETURN", L"\u6069\u8D66\u5E30\u9084\u3092\u78BA\u8A8D" }
		,{ "CONFIRM FIELD AMNESTY", L"\u786E\u8BA4\u6218\u5730\u8D66\u514D", "CONFIRM FIELD AMNESTY", L"\u6226\u5730\u6069\u8D66\u3092\u78BA\u5B9A" }
		,{ "CONFRONT IRONFORD DESERTERS", L"\u62E6\u4E0B\u94C1\u7089\u57CE\u9003\u5175", "CONFRONT IRONFORD DESERTERS", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u8131\u8D70\u5175\u3092\u547C\u3073\u6B62\u3081\u308B" }
		,{ "WANTED DESERTERS", L"\u901A\u7F09\u9003\u5175", "WANTED DESERTERS", L"\u6307\u540D\u624B\u914D\u306E\u8131\u8D70\u5175" }
		,{ "SHAKEN DESERTERS", L"\u52A8\u6447\u7684\u9003\u5175", "SHAKEN DESERTERS", L"\u52D5\u63FA\u3057\u305F\u8131\u8D70\u5175" }
		,{ "AMNESTIED / RETURNING TO IRONFORD / ETA {eta}S / {condition}", L"\u5DF2\u83B7\u8D66\u514D / \u8FD4\u56DE\u94C1\u7089\u57CE / \u9884\u8BA1{eta}\u79D2 / {condition}", "AMNESTIED / RETURNING TO IRONFORD / ETA {eta}S / {condition}", L"\u6069\u8D66\u6E08\u307F / \u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u3078\u5E30\u9084 / \u5230\u7740{eta}\u79D2 / {condition}" }
		,{ "WANTED / OLD RUINS ETA {eta}S / {report} / {condition}", L"\u5DF2\u901A\u7F09 / \u9884\u8BA1{eta}\u79D2\u62B5\u8FBE\u65E7\u9057\u8FF9 / {report} / {condition}", "WANTED / OLD RUINS ETA {eta}S / {report} / {condition}", L"\u6307\u540D\u624B\u914D / \u53E4\u304D\u907A\u8DE1\u307E\u3067{eta}\u79D2 / {report} / {condition}" }
		,{ "FIELD AMNESTY / CONFIRM {seconds}S / OLD RUINS ETA {eta}S / {condition}", L"\u6218\u5730\u8D66\u514D / {seconds}\u79D2\u5185\u786E\u8BA4 / \u9884\u8BA1{eta}\u79D2\u62B5\u8FBE\u65E7\u9057\u8FF9 / {condition}", "FIELD AMNESTY / CONFIRM {seconds}S / OLD RUINS ETA {eta}S / {condition}", L"\u6226\u5730\u6069\u8D66 / {seconds}\u79D2\u4EE5\u5185\u306B\u78BA\u5B9A / \u53E4\u304D\u907A\u8DE1\u307E\u3067{eta}\u79D2 / {condition}" }
		,{ "SHAKEN SURVIVORS / OLD RUINS ETA {eta}S / CONFRONT NOW / {condition}", L"\u52A8\u6447\u7684\u5E78\u5B58\u8005 / \u9884\u8BA1{eta}\u79D2\u62B5\u8FBE\u65E7\u9057\u8FF9 / \u7ACB\u5373\u62E6\u4E0B / {condition}", "SHAKEN SURVIVORS / OLD RUINS ETA {eta}S / CONFRONT NOW / {condition}", L"\u52D5\u63FA\u3057\u305F\u751F\u5B58\u8005 / \u53E4\u304D\u907A\u8DE1\u307E\u3067{eta}\u79D2 / \u4ECA\u3059\u3050\u547C\u3073\u6B62\u3081\u308B / {condition}" }
		,{ "PATROL INTERCEPT ASSIGNED", L"\u5DE1\u903B\u961F\u5DF2\u53D7\u547D\u622A\u51FB", "PATROL INTERCEPT ASSIGNED", L"\u5DE1\u56DE\u968A\u304C\u8FCE\u6483\u3092\u62C5\u5F53" }
		,{ "REPORT OR FORCE SURRENDER", L"\u62A5\u544A\u6216\u8FEB\u4F7F\u5176\u6295\u964D", "REPORT OR FORCE SURRENDER", L"\u5831\u544A\u307E\u305F\u306F\u964D\u4F0F\u3055\u305B\u308B" }
		,{ "SHORT_AMNESTY_RETURN {seconds}S", L"\u8D66\u514D\u8FD4\u7A0B {seconds}\u79D2", "SHORT_AMNESTY_RETURN {seconds}S", L"\u6069\u8D66\u5E30\u9084 {seconds}\u79D2" }
		,{ "SHORT_WANTED_DESERTERS {seconds}S", L"\u901A\u7F09\u9003\u5175 {seconds}\u79D2", "SHORT_WANTED_DESERTERS {seconds}S", L"\u624B\u914D\u8131\u8D70\u5175 {seconds}\u79D2" }
		,{ "SHORT_SHAKEN_DESERTERS {seconds}S", L"\u52A8\u6447\u9003\u5175 {seconds}\u79D2", "SHORT_SHAKEN_DESERTERS {seconds}S", L"\u52D5\u63FA\u8131\u8D70\u5175 {seconds}\u79D2" }
		,{ "{count} SURVIVORS DESERTED {source} AFTER HEAVY LOSSES. THEY FLEE TO OLD RUINS. CATCH THEM FOR AMNESTY, REPORT TO A PATROL, OR LET THEM JOIN OUTLAWS.", L"{source}\u906D\u53D7\u91CD\u521B\u540E\uFF0C{count}\u540D\u5E78\u5B58\u8005\u8131\u961F\u9003\u4EA1\u3002\u4ED6\u4EEC\u6B63\u524D\u5F80\u65E7\u9057\u8FF9\uFF1B\u8FFD\u4E0A\u53BB\u7ED9\u4E88\u8D66\u514D\u3001\u5411\u5DE1\u903B\u961F\u62A5\u544A\uFF0C\u6216\u4EFB\u5176\u52A0\u5165\u532A\u5F92\u3002", "{count} SURVIVORS DESERTED {source} AFTER HEAVY LOSSES. THEY FLEE TO OLD RUINS. CATCH THEM FOR AMNESTY, REPORT TO A PATROL, OR LET THEM JOIN OUTLAWS.", L"{source}\u304C\u5927\u304D\u304F\u640D\u8017\u3057\u3001\u751F\u5B58\u8005{count}\u540D\u304C\u96E2\u8131\u3057\u305F\u3002\u53E4\u304D\u907A\u8DE1\u3078\u9003\u8D70\u4E2D\u3060\u3002\u8FFD\u3044\u3064\u3044\u3066\u6069\u8D66\u3092\u4E0E\u3048\u308B\u304B\u3001\u5DE1\u56DE\u968A\u3078\u5831\u544A\u3059\u308B\u304B\u3001\u7121\u6CD5\u8005\u3078\u306E\u5408\u6D41\u3092\u8A31\u3059\u304B\u9078\u3079\u3002" }
		,{ "THE DESERTERS REACHED IRONFORD UNDER YOUR AMNESTY. THEY RETURNED AS DISCHARGED CIVILIANS: PUBLIC PRESSURE EASED, BUT THE WATCH LOST EXPERIENCED HANDS.", L"\u9003\u5175\u5728\u4F60\u7684\u8D66\u514D\u4E0B\u62B5\u8FBE\u94C1\u7089\u57CE\uFF0C\u4EE5\u9000\u5F79\u5E73\u6C11\u8EAB\u4EFD\u5F52\u6765\uFF1A\u6C11\u4F17\u538B\u529B\u7F13\u89E3\uFF0C\u4F46\u5B88\u5907\u961F\u5931\u53BB\u4E86\u7ECF\u9A8C\u4E30\u5BCC\u7684\u4EBA\u624B\u3002", "THE DESERTERS REACHED IRONFORD UNDER YOUR AMNESTY. THEY RETURNED AS DISCHARGED CIVILIANS: PUBLIC PRESSURE EASED, BUT THE WATCH LOST EXPERIENCED HANDS.", L"\u8131\u8D70\u5175\u306F\u3042\u306A\u305F\u306E\u6069\u8D66\u306E\u4E0B\u3067\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u3078\u5230\u7740\u3057\u3001\u9664\u968A\u3057\u305F\u5E02\u6C11\u3068\u3057\u3066\u623B\u3063\u305F\u3002\u6C11\u8846\u306E\u5727\u529B\u306F\u548C\u3089\u3044\u3060\u304C\u3001\u885B\u5175\u968A\u306F\u719F\u7DF4\u8005\u3092\u5931\u3063\u305F\u3002" }
		,{ "THE DESERTERS REACHED OLD RUINS AND JOINED THE OUTLAWS. A NEW BAND NOW RAIDS THE IRONFORD ROAD; ROUTE DANGER AND TOWN PRESSURE INCREASED.", L"\u9003\u5175\u62B5\u8FBE\u65E7\u9057\u8FF9\u5E76\u52A0\u5165\u532A\u5F92\u3002\u65B0\u7684\u532A\u5E2E\u5F00\u59CB\u88AD\u51FB\u94C1\u7089\u57CE\u9053\u8DEF\uFF1B\u8DEF\u7EBF\u5371\u9669\u548C\u57CE\u9547\u538B\u529B\u4E0A\u5347\u3002", "THE DESERTERS REACHED OLD RUINS AND JOINED THE OUTLAWS. A NEW BAND NOW RAIDS THE IRONFORD ROAD; ROUTE DANGER AND TOWN PRESSURE INCREASED.", L"\u8131\u8D70\u5175\u306F\u53E4\u304D\u907A\u8DE1\u3078\u5230\u9054\u3057\u3066\u7121\u6CD5\u8005\u306B\u5408\u6D41\u3057\u305F\u3002\u65B0\u305F\u306A\u4E00\u56E3\u304C\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u8857\u9053\u3092\u8972\u3044\u3001\u8857\u9053\u306E\u5371\u967A\u5EA6\u3068\u753A\u306E\u5727\u529B\u304C\u4E0A\u6607\u3057\u305F\u3002" }
		,{ "THE FIELD-AMNESTY WINDOW EXPIRED. THE DESERTERS PANICKED AND ARE NOW HOSTILE; FORCE THEM TO YIELD OR REPORT THEM TO AN IRONFORD PATROL BEFORE THEY REACH OLD RUINS.", L"\u6218\u5730\u8D66\u514D\u671F\u9650\u5DF2\u8FC7\u3002\u9003\u5175\u9677\u5165\u6050\u614C\u5E76\u8F6C\u4E3A\u654C\u5BF9\uFF1B\u5728\u4ED6\u4EEC\u62B5\u8FBE\u65E7\u9057\u8FF9\u524D\u8FEB\u4F7F\u5176\u6295\u964D\uFF0C\u6216\u5411\u94C1\u7089\u57CE\u5DE1\u903B\u961F\u62A5\u544A\u3002", "THE FIELD-AMNESTY WINDOW EXPIRED. THE DESERTERS PANICKED AND ARE NOW HOSTILE; FORCE THEM TO YIELD OR REPORT THEM TO AN IRONFORD PATROL BEFORE THEY REACH OLD RUINS.", L"\u6226\u5730\u6069\u8D66\u306E\u671F\u9650\u304C\u5207\u308C\u305F\u3002\u8131\u8D70\u5175\u306F\u6050\u614C\u3057\u3066\u6575\u5BFE\u5316\u3057\u305F\u3002\u53E4\u304D\u907A\u8DE1\u3078\u7740\u304F\u524D\u306B\u964D\u4F0F\u3055\u305B\u308B\u304B\u3001\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u5DE1\u56DE\u968A\u3078\u5831\u544A\u305B\u3088\u3002" }
		,{ "THE DESERTERS ALREADY ACCEPTED AMNESTY AND ARE RETURNING TO IRONFORD AS DISCHARGED CIVILIANS.", L"\u9003\u5175\u5DF2\u63A5\u53D7\u8D66\u514D\uFF0C\u6B63\u4EE5\u9000\u5F79\u5E73\u6C11\u8EAB\u4EFD\u8FD4\u56DE\u94C1\u7089\u57CE\u3002", "THE DESERTERS ALREADY ACCEPTED AMNESTY AND ARE RETURNING TO IRONFORD AS DISCHARGED CIVILIANS.", L"\u8131\u8D70\u5175\u306F\u3059\u3067\u306B\u6069\u8D66\u3092\u53D7\u3051\u5165\u308C\u3001\u9664\u968A\u3057\u305F\u5E02\u6C11\u3068\u3057\u3066\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u3078\u5E30\u9084\u4E2D\u3060\u3002" }
		,{ "THE DESERTERS REFUSE TO PARLEY. FORCE THEM TO YIELD, OR REPORT THEIR POSITION TO AN IRONFORD PATROL.", L"\u9003\u5175\u62D2\u7EDD\u4EA4\u6D89\u3002\u8FEB\u4F7F\u4ED6\u4EEC\u6295\u964D\uFF0C\u6216\u5411\u94C1\u7089\u57CE\u5DE1\u903B\u961F\u62A5\u544A\u5176\u4F4D\u7F6E\u3002", "THE DESERTERS REFUSE TO PARLEY. FORCE THEM TO YIELD, OR REPORT THEIR POSITION TO AN IRONFORD PATROL.", L"\u8131\u8D70\u5175\u306F\u4EA4\u6E09\u3092\u62D2\u3093\u3067\u3044\u308B\u3002\u964D\u4F0F\u3055\u305B\u308B\u304B\u3001\u4F4D\u7F6E\u3092\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u5DE1\u56DE\u968A\u3078\u5831\u544A\u305B\u3088\u3002" }
		,{ "FIELD AMNESTY GRANTED. THE DESERTERS WILL RETURN TO IRONFORD AS DISCHARGED CIVILIANS; PUBLIC PRESSURE WILL EASE, BUT THE WATCH WILL LOSE EXPERIENCED HANDS.", L"\u5DF2\u7ED9\u4E88\u6218\u5730\u8D66\u514D\u3002\u9003\u5175\u5C06\u4EE5\u9000\u5F79\u5E73\u6C11\u8EAB\u4EFD\u8FD4\u56DE\u94C1\u7089\u57CE\uFF1B\u6C11\u4F17\u538B\u529B\u4F1A\u7F13\u89E3\uFF0C\u4F46\u5B88\u5907\u961F\u5C06\u5931\u53BB\u7ECF\u9A8C\u4E30\u5BCC\u7684\u4EBA\u624B\u3002", "FIELD AMNESTY GRANTED. THE DESERTERS WILL RETURN TO IRONFORD AS DISCHARGED CIVILIANS; PUBLIC PRESSURE WILL EASE, BUT THE WATCH WILL LOSE EXPERIENCED HANDS.", L"\u6226\u5730\u6069\u8D66\u3092\u4E0E\u3048\u305F\u3002\u8131\u8D70\u5175\u306F\u9664\u968A\u3057\u305F\u5E02\u6C11\u3068\u3057\u3066\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u3078\u623B\u308B\u3002\u6C11\u8846\u306E\u5727\u529B\u306F\u548C\u3089\u3050\u304C\u3001\u885B\u5175\u968A\u306F\u719F\u7DF4\u8005\u3092\u5931\u3046\u3002" }
		,{ "OFFER FIELD AMNESTY? TALK AGAIN WITHIN 9 SECONDS TO LET THEM RETURN AS DISCHARGED CIVILIANS. IRONFORD PRESSURE WILL EASE, BUT SECURITY WILL FALL; WAITING MAKES THEM HOSTILE.", L"\u8981\u63D0\u51FA\u6218\u5730\u8D66\u514D\u5417\uFF1F9\u79D2\u5185\u518D\u6B21\u4EA4\u8C08\uFF0C\u53EF\u8BA9\u4ED6\u4EEC\u4EE5\u9000\u5F79\u5E73\u6C11\u8EAB\u4EFD\u5F52\u6765\u3002\u94C1\u7089\u57CE\u538B\u529B\u4F1A\u7F13\u89E3\u4F46\u6CBB\u5B89\u4F1A\u4E0B\u964D\uFF1B\u7B49\u5F85\u5C06\u4F7F\u5176\u8F6C\u4E3A\u654C\u5BF9\u3002", "OFFER FIELD AMNESTY? TALK AGAIN WITHIN 9 SECONDS TO LET THEM RETURN AS DISCHARGED CIVILIANS. IRONFORD PRESSURE WILL EASE, BUT SECURITY WILL FALL; WAITING MAKES THEM HOSTILE.", L"\u6226\u5730\u6069\u8D66\u3092\u63D0\u793A\u3059\u308B\uFF1F 9\u79D2\u4EE5\u5185\u306B\u518D\u5EA6\u8A71\u3057\u304B\u3051\u308C\u3070\u3001\u9664\u968A\u3057\u305F\u5E02\u6C11\u3068\u3057\u3066\u5E30\u9084\u3055\u305B\u3089\u308C\u308B\u3002\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u306E\u5727\u529B\u306F\u548C\u3089\u3050\u304C\u6CBB\u5B89\u306F\u4F4E\u4E0B\u3057\u3001\u5F85\u3066\u3070\u6575\u5BFE\u5316\u3059\u308B\u3002" }
		,{ "DESERTER POSITION REPORTED. THIS PATROL IS MOVING TO INTERCEPT; KEEP THE FLEEING PARTY IN SIGHT OR FORCE THEM TO YIELD YOURSELF.", L"\u9003\u5175\u4F4D\u7F6E\u5DF2\u62A5\u544A\u3002\u8BE5\u5DE1\u903B\u961F\u6B63\u524D\u5F80\u622A\u51FB\uFF1B\u76EF\u4F4F\u9003\u4EA1\u961F\u4F0D\uFF0C\u6216\u4EB2\u81EA\u8FEB\u4F7F\u4ED6\u4EEC\u6295\u964D\u3002", "DESERTER POSITION REPORTED. THIS PATROL IS MOVING TO INTERCEPT; KEEP THE FLEEING PARTY IN SIGHT OR FORCE THEM TO YIELD YOURSELF.", L"\u8131\u8D70\u5175\u306E\u4F4D\u7F6E\u3092\u5831\u544A\u3057\u305F\u3002\u3053\u306E\u5DE1\u56DE\u968A\u306F\u8FCE\u6483\u3078\u5411\u304B\u3046\u3002\u9003\u8D70\u968A\u3092\u898B\u5931\u3046\u306A\u3002\u81EA\u3089\u964D\u4F0F\u3055\u305B\u3066\u3082\u3088\u3044\u3002" }
		,{ "THE DESERTERS YIELDED ALIVE. IRONFORD SECURITY RECOVERED, BUT THEIR PUBLIC TRIAL WILL KEEP PRESSURE HIGH.", L"\u9003\u5175\u6D3B\u7740\u6295\u964D\u3002\u94C1\u7089\u57CE\u6CBB\u5B89\u6709\u6240\u6062\u590D\uFF0C\u4F46\u516C\u5F00\u5BA1\u5224\u4F1A\u8BA9\u6C11\u4F17\u538B\u529B\u7EF4\u6301\u9AD8\u4F4D\u3002", "THE DESERTERS YIELDED ALIVE. IRONFORD SECURITY RECOVERED, BUT THEIR PUBLIC TRIAL WILL KEEP PRESSURE HIGH.", L"\u8131\u8D70\u5175\u306F\u751F\u304D\u3066\u964D\u4F0F\u3057\u305F\u3002\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u306E\u6CBB\u5B89\u306F\u56DE\u5FA9\u3057\u305F\u304C\u3001\u516C\u958B\u88C1\u5224\u3067\u5727\u529B\u306F\u9AD8\u6B62\u307E\u308A\u3059\u308B\u3002" }
		,{ "THE PATROL USED YOUR REPORT TO ARREST THE DESERTERS BEFORE OLD RUINS. IRONFORD SECURITY RECOVERED; THE CRACKDOWN RAISED PUBLIC PRESSURE.", L"\u5DE1\u903B\u961F\u6839\u636E\u4F60\u7684\u62A5\u544A\uFF0C\u5728\u9003\u5175\u62B5\u8FBE\u65E7\u9057\u8FF9\u524D\u5C06\u5176\u902E\u6355\u3002\u94C1\u7089\u57CE\u6CBB\u5B89\u6062\u590D\uFF0C\u4F46\u9547\u538B\u63D0\u9AD8\u4E86\u6C11\u4F17\u538B\u529B\u3002", "THE PATROL USED YOUR REPORT TO ARREST THE DESERTERS BEFORE OLD RUINS. IRONFORD SECURITY RECOVERED; THE CRACKDOWN RAISED PUBLIC PRESSURE.", L"\u5DE1\u56DE\u968A\u306F\u3042\u306A\u305F\u306E\u5831\u544A\u3092\u4F7F\u3044\u3001\u53E4\u304D\u907A\u8DE1\u3078\u7740\u304F\u524D\u306B\u8131\u8D70\u5175\u3092\u902E\u6355\u3057\u305F\u3002\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u306E\u6CBB\u5B89\u306F\u56DE\u5FA9\u3057\u305F\u304C\u3001\u5F37\u786C\u63AA\u7F6E\u3067\u6C11\u8846\u306E\u5727\u529B\u304C\u9AD8\u307E\u3063\u305F\u3002" }
		,{ "YOU FORCED THE DESERTERS INTO CUSTODY BEFORE OLD RUINS. IRONFORD SECURITY RECOVERED; THE CRACKDOWN RAISED PUBLIC PRESSURE.", L"\u4F60\u5728\u9003\u5175\u62B5\u8FBE\u65E7\u9057\u8FF9\u524D\u5F3A\u884C\u5C06\u5176\u62D8\u62BC\u3002\u94C1\u7089\u57CE\u6CBB\u5B89\u6062\u590D\uFF0C\u4F46\u9547\u538B\u63D0\u9AD8\u4E86\u6C11\u4F17\u538B\u529B\u3002", "YOU FORCED THE DESERTERS INTO CUSTODY BEFORE OLD RUINS. IRONFORD SECURITY RECOVERED; THE CRACKDOWN RAISED PUBLIC PRESSURE.", L"\u53E4\u304D\u907A\u8DE1\u3078\u7740\u304F\u524D\u306B\u8131\u8D70\u5175\u3092\u529B\u305A\u304F\u3067\u62D8\u675F\u3057\u305F\u3002\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u306E\u6CBB\u5B89\u306F\u56DE\u5FA9\u3057\u305F\u304C\u3001\u5F37\u786C\u63AA\u7F6E\u3067\u6C11\u8846\u306E\u5727\u529B\u304C\u9AD8\u307E\u3063\u305F\u3002" }
		,{ "GREENFALL'S GRANARY RECEIVED NO PRIORITY CRATE. MARA'S FORAGERS ARE LEAVING FOR WILD FOREST. OPEN THE EMERGENCY SEED STORE BEFORE THEY REACH IT, OR INTERCEPT ANY RAIDERS DRAWN TO THE HARVEST.", L"\u7EFF\u7011\u9547\u7CAE\u4ED3\u6CA1\u6709\u6536\u5230\u4F18\u5148\u7269\u8D44\u3002\u739B\u62C9\u7684\u91C7\u7CAE\u961F\u6B63\u524D\u5F80\u8352\u91CE\u68EE\u6797\uFF1B\u5728\u4ED6\u4EEC\u62B5\u8FBE\u524D\u5F00\u653E\u5E94\u6025\u79CD\u7CAE\u4ED3\uFF0C\u6216\u622A\u51FB\u88AB\u6536\u6210\u5438\u5F15\u6765\u7684\u88AD\u51FB\u8005\u3002", "GREENFALL'S GRANARY RECEIVED NO PRIORITY CRATE. MARA'S FORAGERS ARE LEAVING FOR WILD FOREST. OPEN THE EMERGENCY SEED STORE BEFORE THEY REACH IT, OR INTERCEPT ANY RAIDERS DRAWN TO THE HARVEST.", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u306E\u7A40\u5009\u306B\u306F\u512A\u5148\u7269\u8CC7\u304C\u5C4A\u304B\u306A\u304B\u3063\u305F\u3002\u30DE\u30FC\u30E9\u306E\u63A1\u96C6\u968A\u306F\u30EF\u30A4\u30EB\u30C9\u30D5\u30A9\u30EC\u30B9\u30C8\u3078\u5411\u304B\u3046\u3002\u5230\u7740\u524D\u306B\u7DCA\u6025\u7A2E\u3082\u307F\u5EAB\u3092\u958B\u304F\u304B\u3001\u53CE\u7A6B\u3092\u72D9\u3046\u8972\u6483\u8005\u3092\u8FCE\u6483\u305B\u3088\u3002" }
		,{ "YOU BROKE THE HUNGER BAND BEFORE IT REACHED MARA'S FORAGERS. THEIR HARVEST CAN CONTINUE AND THE FOREST ROAD IS SAFER.", L"\u4F60\u5728\u9965\u997F\u56E2\u4F19\u63A5\u89E6\u739B\u62C9\u7684\u91C7\u7CAE\u961F\u524D\u51FB\u6E83\u4E86\u4ED6\u4EEC\u3002\u91C7\u96C6\u53EF\u4EE5\u7EE7\u7EED\uFF0C\u68EE\u6797\u9053\u8DEF\u4E5F\u66F4\u5B89\u5168\u4E86\u3002", "YOU BROKE THE HUNGER BAND BEFORE IT REACHED MARA'S FORAGERS. THEIR HARVEST CAN CONTINUE AND THE FOREST ROAD IS SAFER.", L"\u30DE\u30FC\u30E9\u306E\u63A1\u96C6\u968A\u306B\u5C4A\u304F\u524D\u306B\u98E2\u9913\u56E3\u3092\u6253\u3061\u7834\u3063\u305F\u3002\u63A1\u96C6\u306F\u7D9A\u884C\u3067\u304D\u3001\u68EE\u306E\u9053\u3082\u5B89\u5168\u306B\u306A\u3063\u305F\u3002" }
		,{ "A REGIONAL DEFENDER BROKE THE HUNGER BAND. MARA'S FORAGERS CAN CONTINUE THEIR HARVEST.", L"\u4E00\u652F\u5730\u533A\u9632\u536B\u961F\u51FB\u6E83\u4E86\u9965\u997F\u56E2\u4F19\u3002\u739B\u62C9\u7684\u91C7\u7CAE\u961F\u53EF\u4EE5\u7EE7\u7EED\u91C7\u96C6\u3002", "A REGIONAL DEFENDER BROKE THE HUNGER BAND. MARA'S FORAGERS CAN CONTINUE THEIR HARVEST.", L"\u5730\u57DF\u306E\u9632\u885B\u968A\u304C\u98E2\u9913\u56E3\u3092\u7834\u3063\u305F\u3002\u30DE\u30FC\u30E9\u306E\u63A1\u96C6\u968A\u306F\u53CE\u7A6B\u3092\u7D9A\u3051\u3089\u308C\u308B\u3002" }
		,{ "THE HUNGER BAND REACHED MARA'S FORAGERS. SURVIVORS ARE RETURNING WOUNDED AND EMPTY; THE GOBLINS ARE CARRYING TWO FOOD BUNDLES BACK TOWARD THE FOREST. YOU CAN STILL RECOVER THEM.", L"\u9965\u997F\u56E2\u4F19\u8FFD\u4E0A\u4E86\u739B\u62C9\u7684\u91C7\u7CAE\u961F\u3002\u5E78\u5B58\u8005\u8D1F\u4F24\u7A7A\u624B\u8FD4\u7A0B\uFF1B\u54E5\u5E03\u6797\u6B63\u628A\u4E24\u4EFD\u98DF\u7269\u8FD0\u56DE\u68EE\u6797\uFF0C\u4F60\u4ECD\u53EF\u8FFD\u56DE\u5B83\u4EEC\u3002", "THE HUNGER BAND REACHED MARA'S FORAGERS. SURVIVORS ARE RETURNING WOUNDED AND EMPTY; THE GOBLINS ARE CARRYING TWO FOOD BUNDLES BACK TOWARD THE FOREST. YOU CAN STILL RECOVER THEM.", L"\u98E2\u9913\u56E3\u304C\u30DE\u30FC\u30E9\u306E\u63A1\u96C6\u968A\u306B\u8FFD\u3044\u3064\u3044\u305F\u3002\u751F\u5B58\u8005\u306F\u8CA0\u50B7\u3057\u624B\u3076\u3089\u3067\u5E30\u9084\u4E2D\u3002\u30B4\u30D6\u30EA\u30F3\u306F\u98DF\u65992\u675F\u3092\u68EE\u3078\u904B\u3093\u3067\u3044\u308B\u304C\u3001\u307E\u3060\u596A\u9084\u3067\u304D\u308B\u3002" }
		,{ "MARA'S FORAGERS RETURNED WITH {food} FOOD BUNDLES. GREENFALL SUPPLY IMPROVED, AND THE NEGLECTED GRANARY'S PRESSURE EASED.", L"\u739B\u62C9\u7684\u91C7\u7CAE\u961F\u5E26\u7740{food}\u4EFD\u98DF\u7269\u8FD4\u56DE\u3002\u7EFF\u7011\u9547\u4F9B\u7ED9\u6539\u5584\uFF0C\u88AB\u5FFD\u7565\u7CAE\u4ED3\u7684\u538B\u529B\u5F97\u5230\u7F13\u89E3\u3002", "MARA'S FORAGERS RETURNED WITH {food} FOOD BUNDLES. GREENFALL SUPPLY IMPROVED, AND THE NEGLECTED GRANARY'S PRESSURE EASED.", L"\u30DE\u30FC\u30E9\u306E\u63A1\u96C6\u968A\u304C\u98DF\u6599{food}\u675F\u3092\u6301\u3061\u5E30\u3063\u305F\u3002\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u306E\u4F9B\u7D66\u304C\u6539\u5584\u3057\u3001\u672A\u6551\u63F4\u306E\u7A40\u5009\u3078\u306E\u5727\u529B\u3082\u548C\u3089\u3044\u3060\u3002" }
		,{ "OPEN GREENFALL'S EMERGENCY SEED STORE? THIS CANCELS THE FOREST EXPEDITION AND EASES HUNGER NOW, BUT CONSUMES FUTURE RESERVES AND LOWERS SECURITY. TALK TO MARA AGAIN WITHIN 9 SECONDS TO CONFIRM.", L"\u8981\u5F00\u653E\u7EFF\u7011\u9547\u7684\u5E94\u6025\u79CD\u7CAE\u4ED3\u5417\uFF1F\u8FD9\u4F1A\u53D6\u6D88\u68EE\u6797\u91C7\u96C6\u5E76\u7ACB\u5373\u7F13\u89E3\u9965\u997F\uFF0C\u4F46\u4F1A\u6D88\u8017\u672A\u6765\u50A8\u5907\u3001\u964D\u4F4E\u6CBB\u5B89\u30029\u79D2\u5185\u518D\u6B21\u4E0E\u739B\u62C9\u4EA4\u8C08\u4EE5\u786E\u8BA4\u3002", "OPEN GREENFALL'S EMERGENCY SEED STORE? THIS CANCELS THE FOREST EXPEDITION AND EASES HUNGER NOW, BUT CONSUMES FUTURE RESERVES AND LOWERS SECURITY. TALK TO MARA AGAIN WITHIN 9 SECONDS TO CONFIRM.", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u306E\u7DCA\u6025\u7A2E\u3082\u307F\u5EAB\u3092\u958B\u304F\uFF1F \u68EE\u3078\u306E\u63A1\u96C6\u3092\u4E2D\u6B62\u3057\u3066\u4ECA\u306E\u98E2\u3048\u3092\u548C\u3089\u3052\u308B\u304C\u3001\u5C06\u6765\u306E\u5099\u84C4\u3092\u6D88\u8CBB\u3057\u6CBB\u5B89\u304C\u4F4E\u4E0B\u3059\u308B\u30029\u79D2\u4EE5\u5185\u306B\u30DE\u30FC\u30E9\u3078\u518D\u5EA6\u8A71\u3057\u304B\u3051\u3066\u78BA\u5B9A\u305B\u3088\u3002" }
		,{ "EMERGENCY SEED STORE OPENED. HUNGER EASED WITHOUT A FOREST EXPEDITION, BUT GREENFALL SECURITY FELL AS FUTURE RESERVES WERE CONSUMED.", L"\u5E94\u6025\u79CD\u7CAE\u4ED3\u5DF2\u5F00\u653E\u3002\u65E0\u9700\u68EE\u6797\u91C7\u96C6\u4FBF\u7F13\u89E3\u4E86\u9965\u997F\uFF0C\u4F46\u672A\u6765\u50A8\u5907\u88AB\u6D88\u8017\uFF0C\u7EFF\u7011\u9547\u6CBB\u5B89\u4E0B\u964D\u3002", "EMERGENCY SEED STORE OPENED. HUNGER EASED WITHOUT A FOREST EXPEDITION, BUT GREENFALL SECURITY FELL AS FUTURE RESERVES WERE CONSUMED.", L"\u7DCA\u6025\u7A2E\u3082\u307F\u5EAB\u3092\u958B\u653E\u3057\u305F\u3002\u68EE\u3078\u306E\u63A1\u96C6\u306A\u3057\u3067\u98E2\u3048\u306F\u548C\u3089\u3044\u3060\u304C\u3001\u5C06\u6765\u306E\u5099\u84C4\u3092\u6D88\u8CBB\u3057\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u306E\u6CBB\u5B89\u304C\u4F4E\u4E0B\u3057\u305F\u3002" }
		,{ "THE FORAGERS HAVE REACHED WILD FOREST. THE SEED STORE CAN NO LONGER STOP THIS EXPEDITION; WATCH FOR RAIDERS.", L"\u91C7\u7CAE\u961F\u5DF2\u62B5\u8FBE\u8352\u91CE\u68EE\u6797\uFF0C\u79CD\u7CAE\u4ED3\u5DF2\u7ECF\u65E0\u6CD5\u53D6\u6D88\u8FD9\u6B21\u884C\u52A8\uFF1B\u7559\u610F\u88AD\u51FB\u8005\u3002", "THE FORAGERS HAVE REACHED WILD FOREST. THE SEED STORE CAN NO LONGER STOP THIS EXPEDITION; WATCH FOR RAIDERS.", L"\u63A1\u96C6\u968A\u306F\u30EF\u30A4\u30EB\u30C9\u30D5\u30A9\u30EC\u30B9\u30C8\u3078\u5230\u7740\u3057\u305F\u3002\u7A2E\u3082\u307F\u5EAB\u3067\u306F\u3082\u3046\u9060\u5F81\u3092\u6B62\u3081\u3089\u308C\u306A\u3044\u3002\u8972\u6483\u8005\u3092\u8B66\u6212\u305B\u3088\u3002" }
		,{ "MARA'S FORAGING DECISION IS ALREADY SET. FOLLOW THE MOVING PARTIES TO SEE ITS CONSEQUENCES.", L"\u739B\u62C9\u7684\u91C7\u7CAE\u51B3\u5B9A\u5DF2\u7ECF\u786E\u5B9A\u3002\u8DDF\u968F\u79FB\u52A8\u4E2D\u7684\u961F\u4F0D\uFF0C\u89C1\u8BC1\u5B83\u7684\u540E\u679C\u3002", "MARA'S FORAGING DECISION IS ALREADY SET. FOLLOW THE MOVING PARTIES TO SEE ITS CONSEQUENCES.", L"\u30DE\u30FC\u30E9\u306E\u63A1\u96C6\u65B9\u91DD\u306F\u3059\u3067\u306B\u6C7A\u307E\u3063\u305F\u3002\u79FB\u52D5\u3059\u308B\u968A\u3092\u8FFD\u3044\u3001\u305D\u306E\u7D50\u679C\u3092\u898B\u5C4A\u3051\u3088\u3002" }
		,{ "GOBLIN FORAGERS HAVE SCENTED MARA'S HARVEST. THE WILD FOREST HUNGER BAND IS MOVING TO SEIZE IT; INTERCEPT THEM BEFORE THEY REACH THE VILLAGERS.", L"\u54E5\u5E03\u6797\u91C7\u7CAE\u8005\u55C5\u5230\u4E86\u739B\u62C9\u7684\u6536\u6210\u3002\u8352\u91CE\u68EE\u6797\u9965\u997F\u56E2\u4F19\u6B63\u6765\u62A2\u593A\uFF1B\u5728\u4ED6\u4EEC\u63A5\u89E6\u6751\u6C11\u524D\u622A\u4F4F\u4ED6\u4EEC\u3002", "GOBLIN FORAGERS HAVE SCENTED MARA'S HARVEST. THE WILD FOREST HUNGER BAND IS MOVING TO SEIZE IT; INTERCEPT THEM BEFORE THEY REACH THE VILLAGERS.", L"\u30B4\u30D6\u30EA\u30F3\u63A1\u96C6\u8005\u304C\u30DE\u30FC\u30E9\u306E\u53CE\u7A6B\u3092\u55C5\u304E\u3064\u3051\u305F\u3002\u30EF\u30A4\u30EB\u30C9\u30D5\u30A9\u30EC\u30B9\u30C8\u98E2\u9913\u56E3\u304C\u596A\u3044\u306B\u6765\u308B\u3002\u6751\u4EBA\u3078\u5C4A\u304F\u524D\u306B\u8FCE\u6483\u305B\u3088\u3002" }
		,{ "MARA'S FORAGERS GATHERED {food} FOOD BUNDLES AND ARE RETURNING TO GREENFALL. KEEP THE RETURN ROAD CLEAR UNTIL THEY REACH THE GATE.", L"\u739B\u62C9\u7684\u91C7\u7CAE\u961F\u6536\u96C6\u4E86{food}\u4EFD\u98DF\u7269\uFF0C\u6B63\u5728\u8FD4\u56DE\u7EFF\u7011\u9547\u3002\u5728\u4ED6\u4EEC\u62B5\u8FBE\u57CE\u95E8\u524D\u4FDD\u6301\u8FD4\u7A0B\u9053\u8DEF\u5B89\u5168\u3002", "MARA'S FORAGERS GATHERED {food} FOOD BUNDLES AND ARE RETURNING TO GREENFALL. KEEP THE RETURN ROAD CLEAR UNTIL THEY REACH THE GATE.", L"\u30DE\u30FC\u30E9\u306E\u63A1\u96C6\u968A\u306F\u98DF\u6599{food}\u675F\u3092\u96C6\u3081\u3001\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u3078\u5E30\u9084\u4E2D\u3002\u9580\u3078\u7740\u304F\u307E\u3067\u5E30\u8DEF\u3092\u5B88\u308C\u3002" }
		,{ "Duskwood Wounded Tracker", L"\u66AE\u6797\u8D1F\u4F24\u8FFD\u8E2A\u8005", "Duskwood Wounded Tracker", L"\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u306E\u8CA0\u50B7\u8FFD\u8DE1\u8005" }
		,{ "Rill Ashstep", L"\u91CC\u5C14\u00B7\u7070\u6B65", "Rill Ashstep", L"\u30EA\u30EB\u30FB\u30A2\u30C3\u30B7\u30E5\u30B9\u30C6\u30C3\u30D7" }
		,{ "Wounded eyewitness | knows the true attacker", L"\u8D1F\u4F24\u76EE\u51FB\u8005 | \u77E5\u9053\u771F\u6B63\u7684\u88AD\u51FB\u8005", "Wounded eyewitness | knows the true attacker", L"\u8CA0\u50B7\u3057\u305F\u76EE\u6483\u8005 | \u771F\u306E\u8972\u6483\u8005\u3092\u77E5\u308B" }
		,{ "Duskwood Thorn Blood-Debt Hunt", L"\u66AE\u6797\u8346\u68D8\u8840\u503A\u8FFD\u730E\u961F", "Duskwood Thorn Blood-Debt Hunt", L"\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u68D8\u306E\u8840\u50B5\u8FFD\u8DE1\u968A" }
		,{ "Captain Sable Thorn", L"\u585E\u5E03\u5C14\u00B7\u7D22\u6069\u961F\u957F", "Captain Sable Thorn", L"\u30BB\u30FC\u30D6\u30EB\u30FB\u30BD\u30FC\u30F3\u968A\u9577" }
		,{ "Vengeance hunters | pursuing an unverified rumor", L"\u590D\u4EC7\u8FFD\u730E\u8005 | \u6B63\u8FFD\u9010\u672A\u7ECF\u8BC1\u5B9E\u7684\u4F20\u95FB", "Vengeance hunters | pursuing an unverified rumor", L"\u5FA9\u8B90\u306E\u8FFD\u8DE1\u8005 | \u672A\u78BA\u8A8D\u306E\u5642\u3092\u8FFD\u8DE1\u4E2D" }
		,{ "Hear Wounded Testimony", L"\u542C\u53D6\u4F24\u5458\u8BC1\u8BCD", "Hear Wounded Testimony", L"\u8CA0\u50B7\u8005\u306E\u8A3C\u8A00\u3092\u805E\u304F" }
		,{ "Challenge Blood-Debt Hunt", L"\u62E6\u4E0B\u8840\u503A\u8FFD\u730E\u961F", "Challenge Blood-Debt Hunt", L"\u8840\u50B5\u8FFD\u8DE1\u968A\u3092\u547C\u3073\u6B62\u3081\u308B" }
		,{ "Warn Moon-Horn Caravan", L"\u8B66\u544A\u6708\u89D2\u5546\u961F", "Warn Moon-Horn Caravan", L"\u6708\u89D2\u968A\u5546\u306B\u8B66\u544A\u3059\u308B" }
		,{ "WOUNDED EYEWITNESS", L"\u8D1F\u4F24\u76EE\u51FB\u8005", "WOUNDED EYEWITNESS", L"\u8CA0\u50B7\u3057\u305F\u76EE\u6483\u8005" }
		,{ "VERIFIED HUNT", L"\u5DF2\u6838\u5B9E\u7684\u8FFD\u730E", "VERIFIED HUNT", L"\u78BA\u8A8D\u6E08\u307F\u306E\u8FFD\u8DE1" }
		,{ "UNVERIFIED BLOOD-DEBT", L"\u672A\u7ECF\u8BC1\u5B9E\u7684\u8840\u503A", "UNVERIFIED BLOOD-DEBT", L"\u672A\u78BA\u8A8D\u306E\u8840\u50B5" }
		,{ "RUMOR TARGET", L"\u4F20\u95FB\u76EE\u6807", "RUMOR TARGET", L"\u5642\u306E\u6A19\u7684" }
		,{ "TRUE CHIMERA THREAT", L"\u771F\u6B63\u7684\u5947\u7F8E\u62C9\u5A01\u80C1", "TRUE CHIMERA THREAT", L"\u771F\u306E\u30AD\u30E1\u30E9\u8105\u5A01" }
		,{ "WOUNDED WITNESS / TESTIMONY {seconds}S / IDENTIFIES TRUE ATTACKER", L"\u8D1F\u4F24\u8BC1\u4EBA / \u8BC1\u8BCD\u5269\u4F59{seconds}\u79D2 / \u53EF\u6307\u8BA4\u771F\u51F6", "WOUNDED WITNESS / TESTIMONY {seconds}S / IDENTIFIES TRUE ATTACKER", L"\u8CA0\u50B7\u3057\u305F\u8A3C\u4EBA / \u8A3C\u8A00\u307E\u3067{seconds}\u79D2 / \u771F\u72AF\u4EBA\u3092\u7279\u5B9A\u53EF\u80FD" }
		,{ "WOUNDED WITNESS RETURNING TO DUSKWOOD", L"\u8D1F\u4F24\u8BC1\u4EBA\u6B63\u8FD4\u56DE\u66AE\u6797", "WOUNDED WITNESS RETURNING TO DUSKWOOD", L"\u8CA0\u50B7\u3057\u305F\u8A3C\u4EBA\u306F\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u3078\u5E30\u9084\u4E2D" }
		,{ "HOLDING FOR PROOF {hold}S / CHASE ETA {eta}S", L"\u7B49\u5F85\u8BC1\u636E{hold}\u79D2 / \u9884\u8BA1{eta}\u79D2\u8FFD\u4E0A\u76EE\u6807", "HOLDING FOR PROOF {hold}S / CHASE ETA {eta}S", L"\u8A3C\u62E0\u5F85\u3061{hold}\u79D2 / \u8FFD\u3044\u3064\u304F\u307E\u3067{eta}\u79D2" }
		,{ "TESTIMONY VERIFIED / HUNTING TRUE CHIMERAS / ETA {eta}S", L"\u8BC1\u8BCD\u5DF2\u6838\u5B9E / \u8FFD\u730E\u771F\u6B63\u7684\u5947\u7F8E\u62C9 / \u9884\u8BA1{eta}\u79D2", "TESTIMONY VERIFIED / HUNTING TRUE CHIMERAS / ETA {eta}S", L"\u8A3C\u8A00\u78BA\u8A8D\u6E08\u307F / \u771F\u306E\u30AD\u30E1\u30E9\u3092\u8FFD\u8DE1 / \u3042\u3068{eta}\u79D2" }
		,{ "UNVERIFIED BLOOD-DEBT / CHASING MOON-HORN CARAVAN / ETA {eta}S", L"\u672A\u7ECF\u8BC1\u5B9E\u7684\u8840\u503A / \u8FFD\u9010\u6708\u89D2\u5546\u961F / \u9884\u8BA1{eta}\u79D2", "UNVERIFIED BLOOD-DEBT / CHASING MOON-HORN CARAVAN / ETA {eta}S", L"\u672A\u78BA\u8A8D\u306E\u8840\u50B5 / \u6708\u89D2\u968A\u5546\u3092\u8FFD\u8DE1 / \u3042\u3068{eta}\u79D2" }
		,{ "WARNED / ESCAPING TO LANTERN GATE / ETA {eta}S", L"\u5DF2\u83B7\u8B66\u544A / \u9003\u5F80\u63D0\u706F\u5173 / \u9884\u8BA1{eta}\u79D2", "WARNED / ESCAPING TO LANTERN GATE / ETA {eta}S", L"\u8B66\u544A\u6E08\u307F / \u706F\u9580\u3078\u9000\u907F / \u3042\u3068{eta}\u79D2" }
		,{ "FALSELY ACCUSED / WARN BEFORE THE HUNT ARRIVES", L"\u906D\u5230\u8BEC\u9677 / \u5728\u8FFD\u730E\u961F\u8D76\u5230\u524D\u53D1\u51FA\u8B66\u544A", "FALSELY ACCUSED / WARN BEFORE THE HUNT ARRIVES", L"\u6FE1\u308C\u8863 / \u8FFD\u8DE1\u968A\u304C\u7740\u304F\u524D\u306B\u8B66\u544A\u305B\u3088" }
		,{ "TRUE ATTACKER / DEFEAT FOR PROOF OR REDIRECT THE HUNT", L"\u771F\u6B63\u7684\u88AD\u51FB\u8005 / \u51FB\u8D25\u4EE5\u53D6\u8BC1\u6216\u5F15\u5BFC\u8FFD\u730E\u961F", "TRUE ATTACKER / DEFEAT FOR PROOF OR REDIRECT THE HUNT", L"\u771F\u306E\u8972\u6483\u8005 / \u5012\u3057\u3066\u8A3C\u62E0\u3092\u5F97\u308B\u304B\u8FFD\u8DE1\u968A\u3092\u5C0E\u3051" }
		,{ "SHORT_TESTIMONY {seconds}S", L"\u8BC1\u8BCD {seconds}\u79D2", "TESTIMONY {seconds}S", L"\u8A3C\u8A00 {seconds}\u79D2" }
		,{ "SHORT_WITNESS_RETURN", L"\u8BC1\u4EBA\u8FD4\u7A0B", "WITNESS RETURN", L"\u8A3C\u4EBA\u5E30\u9084" }
		,{ "SHORT_TRUE_HUNT {seconds}S", L"\u8FFD\u730E\u771F\u51F6 {seconds}\u79D2", "TRUE HUNT {seconds}S", L"\u771F\u72AF\u4EBA\u8FFD\u8DE1 {seconds}\u79D2" }
		,{ "SHORT_HOLD {seconds}S", L"\u6682\u7F13 {seconds}\u79D2", "HOLD {seconds}S", L"\u5F85\u6A5F {seconds}\u79D2" }
		,{ "SHORT_FALSE_HUNT {seconds}S", L"\u9519\u8BEF\u8FFD\u730E {seconds}\u79D2", "FALSE HUNT {seconds}S", L"\u8AA4\u8FFD\u8DE1 {seconds}\u79D2" }
		,{ "SHORT_ESCAPE {seconds}S", L"\u9003\u5F80\u5B89\u5168\u5730 {seconds}\u79D2", "ESCAPE {seconds}S", L"\u5B89\u5168\u5730\u3078 {seconds}\u79D2" }
		,{ "SHORT_RUMOR_TARGET", L"\u88AB\u8BEC\u5546\u961F", "RUMOR TARGET", L"\u6FE1\u308C\u8863\u306E\u968A\u5546" }
		,{ "SHORT_TRUE_THREAT", L"\u771F\u6B63\u5A01\u80C1", "TRUE THREAT", L"\u771F\u306E\u8105\u5A01" }
		,{ "HEAR WOUNDED TESTIMONY", L"\u542C\u53D6\u4F24\u5458\u8BC1\u8BCD", "HEAR WOUNDED TESTIMONY", L"\u8CA0\u50B7\u8005\u306E\u8A3C\u8A00\u3092\u805E\u304F" }
		,{ "CHECK WOUNDED TRACKER", L"\u67E5\u770B\u8D1F\u4F24\u8FFD\u8E2A\u8005", "CHECK WOUNDED TRACKER", L"\u8CA0\u50B7\u3057\u305F\u8FFD\u8DE1\u8005\u3092\u78BA\u8A8D" }
		,{ "CORRECT THE BLOOD-DEBT HUNT", L"\u7EA0\u6B63\u8840\u503A\u8FFD\u730E\u76EE\u6807", "CORRECT THE BLOOD-DEBT HUNT", L"\u8840\u50B5\u8FFD\u8DE1\u306E\u6A19\u7684\u3092\u6B63\u3059" }
		,{ "HUNT DEMANDS PROOF", L"\u8FFD\u730E\u961F\u8981\u6C42\u8BC1\u636E", "HUNT DEMANDS PROOF", L"\u8FFD\u8DE1\u968A\u306F\u8A3C\u62E0\u3092\u8981\u6C42" }
		,{ "ASK THE HUNT TO HOLD", L"\u8BF7\u6C42\u8FFD\u730E\u961F\u6682\u7F13", "ASK THE HUNT TO HOLD", L"\u8FFD\u8DE1\u968A\u306B\u5F85\u6A5F\u3092\u6C42\u3081\u308B" }
		,{ "CHECK FLEEING MOON-HORN CARAVAN", L"\u67E5\u770B\u9003\u79BB\u4E2D\u7684\u6708\u89D2\u5546\u961F", "CHECK FLEEING MOON-HORN CARAVAN", L"\u9000\u907F\u4E2D\u306E\u6708\u89D2\u968A\u5546\u3092\u78BA\u8A8D" }
		,{ "WARN THE FALSELY ACCUSED CARAVAN", L"\u8B66\u544A\u906D\u5230\u8BEC\u9677\u7684\u5546\u961F", "WARN THE FALSELY ACCUSED CARAVAN", L"\u6FE1\u308C\u8863\u306E\u968A\u5546\u306B\u8B66\u544A" }
		,{ "DEFEAT TRUE CHIMERA ATTACKERS FOR PROOF", L"\u51FB\u8D25\u771F\u6B63\u7684\u5947\u7F8E\u62C9\u88AD\u51FB\u8005\u4EE5\u53D6\u8BC1", "DEFEAT TRUE CHIMERA ATTACKERS FOR PROOF", L"\u771F\u306E\u30AD\u30E1\u30E9\u8972\u6483\u8005\u3092\u5012\u3057\u3066\u8A3C\u62E0\u3092\u5F97\u308B" }
		,{ "WOUNDED WITNESS - TESTIMONY 45 SECONDS", L"\u8D1F\u4F24\u8BC1\u4EBA - \u8BC1\u8BCD\u9650\u65F645\u79D2", "WOUNDED WITNESS - TESTIMONY 45 SECONDS", L"\u8CA0\u50B7\u3057\u305F\u8A3C\u4EBA - \u8A3C\u8A00\u671F\u965045\u79D2" }
		,{ "BLOOD-DEBT HUNT - RUMOR UNVERIFIED", L"\u8840\u503A\u8FFD\u730E - \u4F20\u95FB\u672A\u7ECF\u8BC1\u5B9E", "BLOOD-DEBT HUNT - RUMOR UNVERIFIED", L"\u8840\u50B5\u8FFD\u8DE1 - \u5642\u306F\u672A\u78BA\u8A8D" }
		,{ "UNKNOWING RUMOR TARGET", L"\u4E0D\u77E5\u60C5\u7684\u4F20\u95FB\u76EE\u6807", "UNKNOWING RUMOR TARGET", L"\u4F55\u3082\u77E5\u3089\u306A\u3044\u5642\u306E\u6A19\u7684" }
		,{ "TESTIMONY GIVEN - RETURNING WOUNDED", L"\u8BC1\u8BCD\u5DF2\u4EA4\u4ED8 - \u8D1F\u4F24\u8FD4\u7A0B", "TESTIMONY GIVEN - RETURNING WOUNDED", L"\u8A3C\u8A00\u6E08\u307F - \u8CA0\u50B7\u5E30\u9084\u4E2D" }
		,{ "WITNESS DEPARTED - RETURNING WOUNDED", L"\u8BC1\u4EBA\u5DF2\u79BB\u5F00 - \u8D1F\u4F24\u8FD4\u7A0B", "WITNESS DEPARTED - RETURNING WOUNDED", L"\u8A3C\u4EBA\u96E2\u8131 - \u8CA0\u50B7\u5E30\u9084\u4E2D" }
		,{ "TRUE THREAT DEFEATED", L"\u771F\u6B63\u5A01\u80C1\u5DF2\u88AB\u51FB\u8D25", "TRUE THREAT DEFEATED", L"\u771F\u306E\u8105\u5A01\u3092\u6483\u7834" }
		,{ "PLAYER PROOF ACCEPTED - RETURNING", L"\u5DF2\u63A5\u53D7\u73A9\u5BB6\u8BC1\u636E - \u6B63\u5728\u8FD4\u7A0B", "PLAYER PROOF ACCEPTED - RETURNING", L"\u30D7\u30EC\u30A4\u30E4\u30FC\u306E\u8A3C\u62E0\u3092\u53D7\u7406 - \u5E30\u9084\u4E2D" }
		,{ "TRUE THREAT DEFEATED - RETURNING WOUNDED", L"\u771F\u6B63\u5A01\u80C1\u5DF2\u6D88\u706D - \u8D1F\u4F24\u8FD4\u7A0B", "TRUE THREAT DEFEATED - RETURNING WOUNDED", L"\u771F\u306E\u8105\u5A01\u3092\u6483\u7834 - \u8CA0\u50B7\u5E30\u9084\u4E2D" }
		,{ "CARAVAN ESCAPED - RETURNING UNSATISFIED", L"\u5546\u961F\u5DF2\u9003\u8131 - \u672A\u590D\u4EC7\u800C\u8FD4\u7A0B", "CARAVAN ESCAPED - RETURNING UNSATISFIED", L"\u968A\u5546\u306F\u9000\u907F\u6210\u529F - \u5FA9\u8B90\u3092\u679C\u305F\u305B\u305A\u5E30\u9084" }
		,{ "SAFE AT LANTERN GATE - TRUE THREAT REMAINS", L"\u5DF2\u5B89\u5168\u62B5\u8FBE\u63D0\u706F\u5173 - \u771F\u6B63\u5A01\u80C1\u4ECD\u5728", "SAFE AT LANTERN GATE - TRUE THREAT REMAINS", L"\u706F\u9580\u3067\u5B89\u5168\u78BA\u4FDD - \u771F\u306E\u8105\u5A01\u306F\u6B8B\u5B58" }
		,{ "FALSE BLOOD-DEBT STRUCK - RETURNING WOUNDED", L"\u9519\u8BEF\u8840\u503A\u5DF2\u917F\u6210\u4F24\u4EA1 - \u8D1F\u4F24\u8FD4\u7A0B", "FALSE BLOOD-DEBT STRUCK - RETURNING WOUNDED", L"\u8AA4\u3063\u305F\u8840\u50B5\u3067\u88AB\u5BB3\u767A\u751F - \u8CA0\u50B7\u5E30\u9084\u4E2D" }
		,{ "WRONGLY ATTACKED - FLEEING WOUNDED", L"\u906D\u5230\u8BEF\u88AD - \u8D1F\u4F24\u9003\u79BB", "WRONGLY ATTACKED - FLEEING WOUNDED", L"\u8AA4\u8972\u3092\u53D7\u3051\u305F - \u8CA0\u50B7\u9000\u907F\u4E2D" }
		,{ "TESTIMONY VERIFIED - HUNTING TRUE CHIMERAS", L"\u8BC1\u8BCD\u5DF2\u6838\u5B9E - \u8FFD\u730E\u771F\u6B63\u7684\u5947\u7F8E\u62C9", "TESTIMONY VERIFIED - HUNTING TRUE CHIMERAS", L"\u8A3C\u8A00\u78BA\u8A8D\u6E08\u307F - \u771F\u306E\u30AD\u30E1\u30E9\u3092\u8FFD\u8DE1" }
		,{ "HELD FOR TESTIMONY - 10 SECONDS", L"\u7B49\u5F85\u8BC1\u8BCD - \u6682\u7F1310\u79D2", "HELD FOR TESTIMONY - 10 SECONDS", L"\u8A3C\u8A00\u5F85\u3061 - 10\u79D2\u5F85\u6A5F" }
		,{ "PLAYER WARNING - FLEEING TO LANTERN GATE", L"\u6536\u5230\u73A9\u5BB6\u8B66\u544A - \u9003\u5F80\u63D0\u706F\u5173", "PLAYER WARNING - FLEEING TO LANTERN GATE", L"\u30D7\u30EC\u30A4\u30E4\u30FC\u306E\u8B66\u544A - \u706F\u9580\u3078\u9000\u907F" }
		,{ "WOUNDED WITNESS - TESTIMONY AVAILABLE", L"\u8D1F\u4F24\u8BC1\u4EBA - \u53EF\u542C\u53D6\u8BC1\u8BCD", "WOUNDED WITNESS - TESTIMONY AVAILABLE", L"\u8CA0\u50B7\u3057\u305F\u8A3C\u4EBA - \u8A3C\u8A00\u53EF\u80FD" }
		,{ "WOUNDED TRACKER REACHED CARE", L"\u8D1F\u4F24\u8FFD\u8E2A\u8005\u5DF2\u5F97\u5230\u6551\u6CBB", "WOUNDED TRACKER REACHED CARE", L"\u8CA0\u50B7\u3057\u305F\u8FFD\u8DE1\u8005\u306F\u6CBB\u7642\u6240\u3078\u5230\u7740" }
		,{ "HOLD EXPIRED - RESUMING BLOOD-DEBT HUNT", L"\u6682\u7F13\u7ED3\u675F - \u6062\u590D\u8840\u503A\u8FFD\u730E", "HOLD EXPIRED - RESUMING BLOOD-DEBT HUNT", L"\u5F85\u6A5F\u7D42\u4E86 - \u8840\u50B5\u8FFD\u8DE1\u3092\u518D\u958B" }
		,{ "RUMOR TARGET LEFT FIELD - RETURNING", L"\u4F20\u95FB\u76EE\u6807\u5DF2\u79BB\u573A - \u6B63\u5728\u8FD4\u7A0B", "RUMOR TARGET LEFT FIELD - RETURNING", L"\u5642\u306E\u6A19\u7684\u304C\u96E2\u8131 - \u5E30\u9084\u4E2D" }
		,{ "BLOODIED - RETURNING TO DUSKWOOD", L"\u906D\u53D7\u91CD\u521B - \u8FD4\u56DE\u66AE\u6797", "BLOODIED - RETURNING TO DUSKWOOD", L"\u5927\u640D\u5BB3 - \u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u3078\u5E30\u9084" }
		,{ "PLAYER DRIVEN OFF - TRUE ATTACKER ESCAPES", L"\u73A9\u5BB6\u88AB\u51FB\u9000 - \u771F\u51F6\u6B63\u5728\u9003\u79BB", "PLAYER DRIVEN OFF - TRUE ATTACKER ESCAPES", L"\u30D7\u30EC\u30A4\u30E4\u30FC\u3092\u6483\u9000 - \u771F\u306E\u8972\u6483\u8005\u304C\u9003\u8D70" }
		,{ "DUSKWOOD WARDENS LOST {losses} TO {threat}. RUMOR BLAMES {caravan}, BUT A WOUNDED TRACKER REMAINS FOR 45 SECONDS. FIND THE WITNESS, WARN THE CARAVAN, OR LET THE BLOOD-DEBT HUNT STRIKE.", L"\u66AE\u6797\u5B88\u536B\u961F\u906D{threat}\u91CD\u521B\uFF0C\u635F\u5931{losses}\u4EBA\u3002\u4F20\u95FB\u5374\u602A\u7F6A{caravan}\uFF0C\u4E00\u540D\u8D1F\u4F24\u8FFD\u8E2A\u8005\u53EA\u4F1A\u505C\u755945\u79D2\u3002\u5BFB\u627E\u8BC1\u4EBA\u3001\u8B66\u544A\u5546\u961F\uFF0C\u5426\u5219\u8840\u503A\u8FFD\u730E\u961F\u5C06\u52A8\u624B\u3002", "DUSKWOOD WARDENS LOST {losses} TO {threat}. RUMOR BLAMES {caravan}, BUT A WOUNDED TRACKER REMAINS FOR 45 SECONDS. FIND THE WITNESS, WARN THE CARAVAN, OR LET THE BLOOD-DEBT HUNT STRIKE.", L"\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u5B88\u8B77\u968A\u306F{threat}\u306B{losses}\u540D\u3092\u5931\u3063\u305F\u3002\u5642\u306F{caravan}\u3092\u8CAC\u3081\u3066\u3044\u308B\u304C\u3001\u8CA0\u50B7\u3057\u305F\u8FFD\u8DE1\u8005\u304C45\u79D2\u3060\u3051\u73FE\u5834\u306B\u6B8B\u308B\u3002\u8A3C\u4EBA\u3092\u63A2\u3059\u304B\u968A\u5546\u3078\u8B66\u544A\u305B\u3088\u3002\u3055\u3082\u306A\u304F\u3070\u8840\u50B5\u8FFD\u8DE1\u968A\u304C\u8972\u3046\u3002" }
		,{ "YOUR CHIMERA PROOF STOPPED THE FALSE BLOOD-DEBT. THE MOON-HORN CARAVAN IS SAFE; DUSKWOOD SECURITY AND TRUST IMPROVED.", L"\u4F60\u7684\u5947\u7F8E\u62C9\u8BC1\u636E\u963B\u6B62\u4E86\u9519\u8BEF\u8840\u503A\u3002\u6708\u89D2\u5546\u961F\u5B89\u7136\u65E0\u6059\uFF0C\u66AE\u6797\u7684\u6CBB\u5B89\u4E0E\u4FE1\u4EFB\u5F97\u5230\u6539\u5584\u3002", "YOUR CHIMERA PROOF STOPPED THE FALSE BLOOD-DEBT. THE MOON-HORN CARAVAN IS SAFE; DUSKWOOD SECURITY AND TRUST IMPROVED.", L"\u3042\u306A\u305F\u306E\u30AD\u30E1\u30E9\u306E\u8A3C\u62E0\u304C\u8AA4\u3063\u305F\u8840\u50B5\u3092\u6B62\u3081\u305F\u3002\u6708\u89D2\u968A\u5546\u306F\u6551\u308F\u308C\u3001\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u306E\u6CBB\u5B89\u3068\u4FE1\u983C\u304C\u6539\u5584\u3057\u305F\u3002" }
		,{ "THE WOUNDED TRACKER'S TESTIMONY REDIRECTED THE HUNT. THE TRUE CHIMERA THREAT WAS DEFEATED, THE CARAVAN WAS SPARED, AND DUSKWOOD SECURITY IMPROVED.", L"\u8D1F\u4F24\u8FFD\u8E2A\u8005\u7684\u8BC1\u8BCD\u7EA0\u6B63\u4E86\u8FFD\u730E\u76EE\u6807\u3002\u771F\u6B63\u7684\u5947\u7F8E\u62C9\u5A01\u80C1\u88AB\u6D88\u706D\uFF0C\u5546\u961F\u5E78\u514D\uFF0C\u66AE\u6797\u6CBB\u5B89\u5F97\u5230\u6539\u5584\u3002", "THE WOUNDED TRACKER'S TESTIMONY REDIRECTED THE HUNT. THE TRUE CHIMERA THREAT WAS DEFEATED, THE CARAVAN WAS SPARED, AND DUSKWOOD SECURITY IMPROVED.", L"\u8CA0\u50B7\u3057\u305F\u8FFD\u8DE1\u8005\u306E\u8A3C\u8A00\u3067\u8FFD\u8DE1\u5148\u304C\u6B63\u3055\u308C\u305F\u3002\u771F\u306E\u30AD\u30E1\u30E9\u8105\u5A01\u306F\u5012\u3055\u308C\u3001\u968A\u5546\u306F\u6551\u308F\u308C\u3001\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u306E\u6CBB\u5B89\u304C\u6539\u5584\u3057\u305F\u3002" }
		,{ "YOU DEFEATED THE TRUE CHIMERA THREAT AND SECURED PROOF. CATCH THE THORN BLOOD-DEBT HUNT BEFORE IT REACHES THE MOON-HORN CARAVAN.", L"\u4F60\u51FB\u8D25\u4E86\u771F\u6B63\u7684\u5947\u7F8E\u62C9\u5A01\u80C1\u5E76\u53D6\u5F97\u8BC1\u636E\u3002\u5728\u8346\u68D8\u8840\u503A\u8FFD\u730E\u961F\u8D76\u4E0A\u6708\u89D2\u5546\u961F\u524D\u8FFD\u4E0A\u4ED6\u4EEC\u3002", "YOU DEFEATED THE TRUE CHIMERA THREAT AND SECURED PROOF. CATCH THE THORN BLOOD-DEBT HUNT BEFORE IT REACHES THE MOON-HORN CARAVAN.", L"\u771F\u306E\u30AD\u30E1\u30E9\u8105\u5A01\u3092\u5012\u3057\u3066\u8A3C\u62E0\u3092\u5F97\u305F\u3002\u68D8\u306E\u8840\u50B5\u8FFD\u8DE1\u968A\u304C\u6708\u89D2\u968A\u5546\u3078\u5C4A\u304F\u524D\u306B\u8FFD\u3044\u3064\u3051\u3002" }
		,{ "THE WARNED MOON-HORN CARAVAN REACHED LANTERN GATE BEFORE THE HUNT. ITS PEOPLE ARE SAFE, BUT THE TRUE CHIMERA THREAT REMAINS AND DUSKWOOD PRESSURE ROSE.", L"\u5F97\u5230\u8B66\u544A\u7684\u6708\u89D2\u5546\u961F\u62A2\u5728\u8FFD\u730E\u961F\u524D\u62B5\u8FBE\u63D0\u706F\u5173\u3002\u4EBA\u5458\u5B89\u5168\u4E86\uFF0C\u4F46\u771F\u6B63\u7684\u5947\u7F8E\u62C9\u5A01\u80C1\u4ECD\u5728\uFF0C\u66AE\u6797\u538B\u529B\u4E0A\u5347\u3002", "THE WARNED MOON-HORN CARAVAN REACHED LANTERN GATE BEFORE THE HUNT. ITS PEOPLE ARE SAFE, BUT THE TRUE CHIMERA THREAT REMAINS AND DUSKWOOD PRESSURE ROSE.", L"\u8B66\u544A\u3092\u53D7\u3051\u305F\u6708\u89D2\u968A\u5546\u306F\u8FFD\u8DE1\u968A\u3088\u308A\u5148\u306B\u706F\u9580\u3078\u7740\u3044\u305F\u3002\u4EBA\u3005\u306F\u5B89\u5168\u3060\u304C\u3001\u771F\u306E\u30AD\u30E1\u30E9\u8105\u5A01\u306F\u6B8B\u308A\u3001\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u306E\u5727\u529B\u304C\u9AD8\u307E\u3063\u305F\u3002" }
		,{ "THE UNVERIFIED BLOOD-DEBT HUNT STRUCK {caravan}. {losses} TRADERS BECAME CASUALTIES; THE TRUE CHIMERA ESCAPED, TRADE FRICTION ROSE, AND DUSKWOOD SECURITY FELL.", L"\u672A\u7ECF\u6838\u5B9E\u7684\u8840\u503A\u8FFD\u730E\u961F\u88AD\u51FB\u4E86{caravan}\uFF0C\u9020\u6210{losses}\u540D\u5546\u4EBA\u4F24\u4EA1\uFF1B\u771F\u6B63\u7684\u5947\u7F8E\u62C9\u9003\u8131\uFF0C\u8D38\u6613\u6469\u64E6\u4E0A\u5347\uFF0C\u66AE\u6797\u6CBB\u5B89\u4E0B\u964D\u3002", "THE UNVERIFIED BLOOD-DEBT HUNT STRUCK {caravan}. {losses} TRADERS BECAME CASUALTIES; THE TRUE CHIMERA ESCAPED, TRADE FRICTION ROSE, AND DUSKWOOD SECURITY FELL.", L"\u672A\u78BA\u8A8D\u306E\u8840\u50B5\u8FFD\u8DE1\u968A\u304C{caravan}\u3092\u8972\u3044\u3001\u5546\u4EBA{losses}\u540D\u304C\u6B7B\u50B7\u3057\u305F\u3002\u771F\u306E\u30AD\u30E1\u30E9\u306F\u9003\u3052\u3001\u4EA4\u6613\u6469\u64E6\u304C\u5897\u3057\u3001\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u306E\u6CBB\u5B89\u304C\u4F4E\u4E0B\u3057\u305F\u3002" }
		,{ "THE WOUNDED TRACKER HAS ALREADY LEFT THE CASUALTY SITE. WARN THE CARAVAN OR CATCH THE HUNT BEFORE THE FALSE BLOOD-DEBT LANDS.", L"\u8D1F\u4F24\u8FFD\u8E2A\u8005\u5DF2\u79BB\u5F00\u4F24\u4EA1\u73B0\u573A\u3002\u8B66\u544A\u5546\u961F\uFF0C\u6216\u5728\u9519\u8BEF\u8840\u503A\u917F\u6210\u4F24\u4EA1\u524D\u8FFD\u4E0A\u8FFD\u730E\u961F\u3002", "THE WOUNDED TRACKER HAS ALREADY LEFT THE CASUALTY SITE. WARN THE CARAVAN OR CATCH THE HUNT BEFORE THE FALSE BLOOD-DEBT LANDS.", L"\u8CA0\u50B7\u3057\u305F\u8FFD\u8DE1\u8005\u306F\u3059\u3067\u306B\u73FE\u5834\u3092\u53BB\u3063\u305F\u3002\u968A\u5546\u3078\u8B66\u544A\u3059\u308B\u304B\u3001\u8AA4\u3063\u305F\u8840\u50B5\u304C\u4E0B\u308B\u524D\u306B\u8FFD\u8DE1\u968A\u3078\u8FFD\u3044\u3064\u3051\u3002" }
		,{ "THE WOUNDED TRACKER IDENTIFIED MOONCAP CHIMERA SPOOR, NOT CARAVAN TRACKS. CATCH THE THORN BLOOD-DEBT HUNT AND DELIVER THE TESTIMONY.", L"\u8D1F\u4F24\u8FFD\u8E2A\u8005\u8BA4\u51FA\u7684\u662F\u6708\u5E3D\u5947\u7F8E\u62C9\u7684\u8E2A\u8FF9\uFF0C\u5E76\u975E\u5546\u961F\u8F66\u8F99\u3002\u8FFD\u4E0A\u8346\u68D8\u8840\u503A\u8FFD\u730E\u961F\u5E76\u4EA4\u4ED8\u8BC1\u8BCD\u3002", "THE WOUNDED TRACKER IDENTIFIED MOONCAP CHIMERA SPOOR, NOT CARAVAN TRACKS. CATCH THE THORN BLOOD-DEBT HUNT AND DELIVER THE TESTIMONY.", L"\u8CA0\u50B7\u3057\u305F\u8FFD\u8DE1\u8005\u304C\u898B\u305F\u306E\u306F\u6708\u7B20\u30AD\u30E1\u30E9\u306E\u75D5\u8DE1\u3067\u3001\u968A\u5546\u306E\u8F4D\u3067\u306F\u306A\u3044\u3002\u68D8\u306E\u8840\u50B5\u8FFD\u8DE1\u968A\u306B\u8FFD\u3044\u3064\u304D\u8A3C\u8A00\u3092\u5C4A\u3051\u3088\u3002" }
		,{ "THE HUNT ACCEPTED YOUR CHIMERA PROOF AND ABANDONED THE FALSE BLOOD-DEBT.", L"\u8FFD\u730E\u961F\u63A5\u53D7\u4E86\u4F60\u7684\u5947\u7F8E\u62C9\u8BC1\u636E\uFF0C\u653E\u5F03\u4E86\u9519\u8BEF\u8840\u503A\u3002", "THE HUNT ACCEPTED YOUR CHIMERA PROOF AND ABANDONED THE FALSE BLOOD-DEBT.", L"\u8FFD\u8DE1\u968A\u306F\u3042\u306A\u305F\u306E\u30AD\u30E1\u30E9\u306E\u8A3C\u62E0\u3092\u8A8D\u3081\u3001\u8AA4\u3063\u305F\u8840\u50B5\u3092\u653E\u68C4\u3057\u305F\u3002" }
		,{ "THE HUNT ACCEPTED THE TESTIMONY; THE TRUE THREAT HAS ALREADY LEFT THE FIELD, SO THE FALSE BLOOD-DEBT WAS ABANDONED.", L"\u8FFD\u730E\u961F\u63A5\u53D7\u4E86\u8BC1\u8BCD\uFF1B\u771F\u6B63\u5A01\u80C1\u5DF2\u7ECF\u79BB\u573A\uFF0C\u56E0\u6B64\u9519\u8BEF\u8840\u503A\u88AB\u653E\u5F03\u3002", "THE HUNT ACCEPTED THE TESTIMONY; THE TRUE THREAT HAS ALREADY LEFT THE FIELD, SO THE FALSE BLOOD-DEBT WAS ABANDONED.", L"\u8FFD\u8DE1\u968A\u306F\u8A3C\u8A00\u3092\u8A8D\u3081\u305F\u3002\u771F\u306E\u8105\u5A01\u306F\u3059\u3067\u306B\u53BB\u3063\u305F\u305F\u3081\u3001\u8AA4\u3063\u305F\u8840\u50B5\u306F\u653E\u68C4\u3055\u308C\u305F\u3002" }
		,{ "TESTIMONY ACCEPTED. THE THORN HUNT HAS ABANDONED THE CARAVAN RUMOR AND IS INTERCEPTING THE TRUE MOONCAP CHIMERAS. FOLLOW THEM OR STRIKE FIRST.", L"\u8BC1\u8BCD\u5DF2\u88AB\u63A5\u53D7\u3002\u8346\u68D8\u8FFD\u730E\u961F\u653E\u5F03\u4E86\u9488\u5BF9\u5546\u961F\u7684\u4F20\u95FB\uFF0C\u6B63\u53BB\u622A\u51FB\u771F\u6B63\u7684\u6708\u5E3D\u5947\u7F8E\u62C9\u3002\u8DDF\u968F\u4ED6\u4EEC\uFF0C\u6216\u62A2\u5148\u51FA\u624B\u3002", "TESTIMONY ACCEPTED. THE THORN HUNT HAS ABANDONED THE CARAVAN RUMOR AND IS INTERCEPTING THE TRUE MOONCAP CHIMERAS. FOLLOW THEM OR STRIKE FIRST.", L"\u8A3C\u8A00\u304C\u53D7\u7406\u3055\u308C\u305F\u3002\u68D8\u306E\u8FFD\u8DE1\u968A\u306F\u968A\u5546\u306E\u5642\u3092\u6368\u3066\u3001\u771F\u306E\u6708\u7B20\u30AD\u30E1\u30E9\u3092\u8FCE\u6483\u4E2D\u3060\u3002\u8FFD\u3046\u304B\u3001\u5148\u306B\u4ED5\u7559\u3081\u3088\u3002" }
		,{ "THE THORN HUNT WILL HOLD FOR 10 SECONDS WHILE YOU SEEK PROOF. THIS DELAY CANNOT BE EXTENDED; FIND THE WOUNDED TRACKER OR WARN THE CARAVAN.", L"\u8346\u68D8\u8FFD\u730E\u961F\u4F1A\u6682\u7F1310\u79D2\u8BA9\u4F60\u5BFB\u627E\u8BC1\u636E\u3002\u65E0\u6CD5\u518D\u6B21\u5EF6\u957F\uFF1B\u5BFB\u627E\u8D1F\u4F24\u8FFD\u8E2A\u8005\uFF0C\u6216\u8B66\u544A\u5546\u961F\u3002", "THE THORN HUNT WILL HOLD FOR 10 SECONDS WHILE YOU SEEK PROOF. THIS DELAY CANNOT BE EXTENDED; FIND THE WOUNDED TRACKER OR WARN THE CARAVAN.", L"\u68D8\u306E\u8FFD\u8DE1\u968A\u306F\u8A3C\u62E0\u3092\u63A2\u3059\u959310\u79D2\u5F85\u3064\u3002\u5EF6\u9577\u306F\u3067\u304D\u306A\u3044\u3002\u8CA0\u50B7\u3057\u305F\u8FFD\u8DE1\u8005\u3092\u63A2\u3059\u304B\u968A\u5546\u3078\u8B66\u544A\u305B\u3088\u3002" }
		,{ "THE THORN HUNT REFUSES ANOTHER DELAY WITHOUT EVIDENCE. FIND THE WOUNDED TRACKER, WARN THE CARAVAN, OR INTERCEPT THE TRUE CHIMERAS.", L"\u6CA1\u6709\u8BC1\u636E\uFF0C\u8346\u68D8\u8FFD\u730E\u961F\u62D2\u7EDD\u518D\u6B21\u5EF6\u8FDF\u3002\u5BFB\u627E\u8D1F\u4F24\u8FFD\u8E2A\u8005\u3001\u8B66\u544A\u5546\u961F\uFF0C\u6216\u622A\u51FB\u771F\u6B63\u7684\u5947\u7F8E\u62C9\u3002", "THE THORN HUNT REFUSES ANOTHER DELAY WITHOUT EVIDENCE. FIND THE WOUNDED TRACKER, WARN THE CARAVAN, OR INTERCEPT THE TRUE CHIMERAS.", L"\u8A3C\u62E0\u304C\u306A\u3044\u305F\u3081\u68D8\u306E\u8FFD\u8DE1\u968A\u306F\u518D\u5EA6\u306E\u5F85\u6A5F\u3092\u62D2\u3093\u3060\u3002\u8CA0\u50B7\u3057\u305F\u8FFD\u8DE1\u8005\u3092\u63A2\u3059\u304B\u3001\u968A\u5546\u3078\u8B66\u544A\u3059\u308B\u304B\u3001\u771F\u306E\u30AD\u30E1\u30E9\u3092\u8FCE\u6483\u305B\u3088\u3002" }
		,{ "THE MOON-HORN CARAVAN IS ALREADY FLEEING TO LANTERN GATE. THE TRUE CHIMERA THREAT STILL NEEDS PROOF OR DEFEAT.", L"\u6708\u89D2\u5546\u961F\u5DF2\u5728\u9003\u5F80\u63D0\u706F\u5173\u3002\u771F\u6B63\u7684\u5947\u7F8E\u62C9\u5A01\u80C1\u4ECD\u9700\u53D6\u8BC1\u6216\u6D88\u706D\u3002", "THE MOON-HORN CARAVAN IS ALREADY FLEEING TO LANTERN GATE. THE TRUE CHIMERA THREAT STILL NEEDS PROOF OR DEFEAT.", L"\u6708\u89D2\u968A\u5546\u306F\u3059\u3067\u306B\u706F\u9580\u3078\u9000\u907F\u4E2D\u3060\u3002\u771F\u306E\u30AD\u30E1\u30E9\u8105\u5A01\u306B\u306F\u307E\u3060\u8A3C\u62E0\u304B\u8A0E\u4F10\u304C\u5FC5\u8981\u3060\u3002" }
		,{ "THE MOON-HORN CARAVAN BELIEVED YOUR WARNING AND IS SPRINTING TO LANTERN GATE. REACHING SAFETY PREVENTS THE FALSE STRIKE, BUT THE CHIMERAS WILL REMAIN.", L"\u6708\u89D2\u5546\u961F\u76F8\u4FE1\u4E86\u4F60\u7684\u8B66\u544A\uFF0C\u6B63\u5168\u901F\u8D76\u5F80\u63D0\u706F\u5173\u3002\u5B89\u5168\u62B5\u8FBE\u53EF\u907F\u514D\u8BEF\u88AD\uFF0C\u4F46\u5947\u7F8E\u62C9\u4ECD\u4F1A\u7559\u4E0B\u3002", "THE MOON-HORN CARAVAN BELIEVED YOUR WARNING AND IS SPRINTING TO LANTERN GATE. REACHING SAFETY PREVENTS THE FALSE STRIKE, BUT THE CHIMERAS WILL REMAIN.", L"\u6708\u89D2\u968A\u5546\u306F\u8B66\u544A\u3092\u4FE1\u3058\u3001\u706F\u9580\u3078\u6025\u884C\u3057\u3066\u3044\u308B\u3002\u5B89\u5168\u306B\u7740\u3051\u3070\u8AA4\u8972\u306F\u9632\u3052\u308B\u304C\u3001\u30AD\u30E1\u30E9\u306F\u6B8B\u308B\u3002" }
		,{ "THE WOUNDED TRACKER LEFT THE CASUALTY SITE. VERIFIED TESTIMONY IS NO LONGER AVAILABLE; WARN THE CARAVAN OR DEFEAT THE CHIMERAS FOR PROOF.", L"\u8D1F\u4F24\u8FFD\u8E2A\u8005\u5DF2\u7ECF\u79BB\u5F00\u4F24\u4EA1\u73B0\u573A\uFF0C\u65E0\u6CD5\u518D\u53D6\u5F97\u8BC1\u8BCD\uFF1B\u8B66\u544A\u5546\u961F\uFF0C\u6216\u51FB\u8D25\u5947\u7F8E\u62C9\u53D6\u5F97\u8BC1\u636E\u3002", "THE WOUNDED TRACKER LEFT THE CASUALTY SITE. VERIFIED TESTIMONY IS NO LONGER AVAILABLE; WARN THE CARAVAN OR DEFEAT THE CHIMERAS FOR PROOF.", L"\u8CA0\u50B7\u3057\u305F\u8FFD\u8DE1\u8005\u306F\u73FE\u5834\u3092\u53BB\u308A\u3001\u8A3C\u8A00\u306F\u3082\u3046\u5F97\u3089\u308C\u306A\u3044\u3002\u968A\u5546\u3078\u8B66\u544A\u3059\u308B\u304B\u3001\u30AD\u30E1\u30E9\u3092\u5012\u3057\u3066\u8A3C\u62E0\u3092\u5F97\u3088\u3002" }
		,{ "Ironford Oathforge Batch", L"\u94C1\u7089\u57CE\u8A93\u7EA6\u7089\u6279\u6B21", "Ironford Oathforge Batch", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u8A93\u7D04\u7089\u30ED\u30C3\u30C8" }
		,{ "Master Riveter Orsa Vale", L"\u94C6\u5DE5\u5927\u5E08\u5965\u5C14\u838E\u00B7\u7EF4\u5C14", "Master Riveter Orsa Vale", L"\u92F2\u5DE5\u5320\u9577\u30AA\u30EB\u30B5\u30FB\u30F4\u30A7\u30A4\u30EB" }
		,{ "Ironford Chartered Oathforge", L"\u94C1\u7089\u57CE\u7279\u8BB8\u8A93\u7EA6\u7089", "Ironford Chartered Oathforge", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u516C\u8A8D\u8A93\u7D04\u7089" }
		,{ "One furnace batch | four tempered fitting sets", L"\u5355\u7089\u6279\u6B21 | \u56DB\u5957\u6DEC\u706B\u914D\u4EF6", "One furnace batch | four tempered fitting sets", L"\u4E00\u7089\u5206 | \u713C\u5165\u308C\u91D1\u51774\u7D44" }
		,{ "Ironford Gate Quartermasters", L"\u94C1\u7089\u57CE\u95E8\u519B\u9700\u5B98", "Ironford Gate Quartermasters", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u9580\u885B\u8ECD\u9700\u5B98" }
		,{ "Quartermaster Bren Coil", L"\u519B\u9700\u5B98\u5E03\u4F26\u00B7\u79D1\u5C14", "Quartermaster Bren Coil", L"\u8ECD\u9700\u5B98\u30D6\u30EC\u30F3\u30FB\u30B3\u30A4\u30EB" }
		,{ "Military claimant | three sets for a road-clearing sortie", L"\u519B\u5907\u7533\u9886\u65B9 | \u4E09\u5957\u7528\u4E8E\u6E05\u527F\u9053\u8DEF", "Military claimant | three sets for a road-clearing sortie", L"\u8ECD\u5099\u8ACB\u6C42\u5074 | \u9053\u8DEF\u6383\u8A0E\u51FA\u6483\u306B3\u7D44" }
		,{ "Duskwood Lantern Menders", L"\u66AE\u6797\u706F\u95E8\u4FEE\u7F2E\u961F", "Duskwood Lantern Menders", L"\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u706F\u9580\u4FEE\u7E55\u968A" }
		,{ "Lampwright Nemi Moss", L"\u706F\u5320\u5185\u7C73\u00B7\u83AB\u65AF", "Lampwright Nemi Moss", L"\u706F\u8077\u4EBA\u30CD\u30DF\u30FB\u30E2\u30B9" }
		,{ "Duskwood Lantern Gate", L"\u66AE\u6797\u63D0\u706F\u5173", "Duskwood Lantern Gate", L"\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u706F\u9580" }
		,{ "Civic claimant | three sets to repair the lantern ward", L"\u6C11\u751F\u7533\u9886\u65B9 | \u4E09\u5957\u7528\u4E8E\u4FEE\u590D\u706F\u95E8\u7ED3\u754C", "Civic claimant | three sets to repair the lantern ward", L"\u6C11\u751F\u8ACB\u6C42\u5074 | \u706F\u9580\u7D50\u754C\u306E\u4FEE\u7E55\u306B3\u7D44" }
		,{ "Inspect Oathforge Batch", L"\u68C0\u67E5\u8A93\u7EA6\u7089\u6279\u6B21", "Inspect Oathforge Batch", L"\u8A93\u7D04\u7089\u30ED\u30C3\u30C8\u3092\u8ABF\u3079\u308B" }
		,{ "Negotiate Military Claim", L"\u534F\u5546\u519B\u5907\u7533\u9886", "Negotiate Military Claim", L"\u8ECD\u5099\u8ACB\u6C42\u3092\u4EA4\u6E09\u3059\u308B" }
		,{ "Negotiate Lantern Claim", L"\u534F\u5546\u706F\u95E8\u7533\u9886", "Negotiate Lantern Claim", L"\u706F\u9580\u8ACB\u6C42\u3092\u4EA4\u6E09\u3059\u308B" }
		,{ "ONE FURNACE - TWO PROMISES", L"\u4E00\u7089\u4E24\u8BFA", "ONE FURNACE - TWO PROMISES", L"\u4E00\u7089\u4E8C\u7D04" }
		,{ "OATHFORGE-EQUIPPED SORTIE", L"\u8A93\u7EA6\u7089\u6B66\u88C5\u51FA\u51FB\u961F", "OATHFORGE-EQUIPPED SORTIE", L"\u8A93\u7D04\u7089\u88C5\u5099\u306E\u51FA\u6483\u968A" }
		,{ "MILITARY CLAIMANT", L"\u519B\u5907\u7533\u9886\u65B9", "MILITARY CLAIMANT", L"\u8ECD\u5099\u8ACB\u6C42\u5074" }
		,{ "LANTERN FITTING SHIPMENT", L"\u706F\u95E8\u914D\u4EF6\u8FD0\u8F93\u961F", "LANTERN FITTING SHIPMENT", L"\u706F\u9580\u91D1\u5177\u8F38\u9001\u968A" }
		,{ "CIVIC CLAIMANT", L"\u6C11\u751F\u7533\u9886\u65B9", "CIVIC CLAIMANT", L"\u6C11\u751F\u8ACB\u6C42\u5074" }
		,{ "4 FITTING SETS - TWO PROMISES - DECIDE IN 55 SECONDS", L"4\u5957\u914D\u4EF6 - \u4E24\u4EFD\u627F\u8BFA - 55\u79D2\u5185\u51B3\u5B9A", "4 FITTING SETS - TWO PROMISES - DECIDE IN 55 SECONDS", L"\u91D1\u51774\u7D44 - \u4E8C\u3064\u306E\u7D04\u675F - 55\u79D2\u3067\u6C7A\u65AD" }
		,{ "MILITARY CLAIM - 3 OF 4 SETS", L"\u519B\u5907\u7533\u9886 - \u9700\u89814\u5957\u4E2D\u76843\u5957", "MILITARY CLAIM - 3 OF 4 SETS", L"\u8ECD\u5099\u8ACB\u6C42 - 4\u7D44\u4E2D3\u7D44\u5FC5\u8981" }
		,{ "LANTERN-GATE CLAIM - 3 OF 4 SETS", L"\u706F\u95E8\u7533\u9886 - \u9700\u89814\u5957\u4E2D\u76843\u5957", "LANTERN-GATE CLAIM - 3 OF 4 SETS", L"\u706F\u9580\u8ACB\u6C42 - 4\u7D44\u4E2D3\u7D44\u5FC5\u8981" }
		,{ "LANTERN FITTINGS LOST", L"\u706F\u95E8\u914D\u4EF6\u4E22\u5931", "LANTERN FITTINGS LOST", L"\u706F\u9580\u91D1\u5177\u3092\u55AA\u5931" }
		,{ "LANTERN WARD REPAIRED", L"\u706F\u95E8\u7ED3\u754C\u5DF2\u4FEE\u590D", "LANTERN WARD REPAIRED", L"\u706F\u9580\u7D50\u754C\u3092\u4FEE\u5FA9" }
		,{ "FORGE BATCH ALLOCATED", L"\u7089\u6279\u6B21\u5DF2\u5206\u914D", "FORGE BATCH ALLOCATED", L"\u7089\u30ED\u30C3\u30C8\u914D\u5206\u6E08\u307F" }
		,{ "OATHFORGE-EQUIPPED - CLEARING IRONFORD ROAD", L"\u5DF2\u83B7\u8A93\u7EA6\u7089\u88C5\u5907 - \u6E05\u527F\u94C1\u7089\u57CE\u9053\u8DEF", "OATHFORGE-EQUIPPED - CLEARING IRONFORD ROAD", L"\u8A93\u7D04\u7089\u88C5\u5099\u6E08\u307F - \u8857\u9053\u6383\u8A0E\u4E2D" }
		,{ "OATHFORGE-EQUIPPED ROAD PATROL", L"\u8A93\u7EA6\u7089\u6B66\u88C5\u9053\u8DEF\u5DE1\u903B\u961F", "OATHFORGE-EQUIPPED ROAD PATROL", L"\u8A93\u7D04\u7089\u88C5\u5099\u306E\u8857\u9053\u5DE1\u56DE\u968A" }
		,{ "UNDER-EQUIPPED - SORTIE CANCELLED", L"\u88C5\u5907\u4E0D\u8DB3 - \u51FA\u51FB\u53D6\u6D88", "UNDER-EQUIPPED - SORTIE CANCELLED", L"\u88C5\u5099\u4E0D\u8DB3 - \u51FA\u6483\u4E2D\u6B62" }
		,{ "2 FITTING SETS - NIGHT-SHIFT SHIPMENT TO DUSKWOOD", L"2\u5957\u914D\u4EF6 - \u591C\u73ED\u8FD0\u8F93\u81F3\u66AE\u6797", "2 FITTING SETS - NIGHT-SHIFT SHIPMENT TO DUSKWOOD", L"\u91D1\u51772\u7D44 - \u591C\u52E4\u3067\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u3078\u8F38\u9001" }
		,{ "4 FITTING SETS - FULL SHIPMENT TO DUSKWOOD", L"4\u5957\u914D\u4EF6 - \u5168\u6570\u8FD0\u8F93\u81F3\u66AE\u6797", "4 FITTING SETS - FULL SHIPMENT TO DUSKWOOD", L"\u91D1\u51774\u7D44 - \u5168\u6570\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u3078\u8F38\u9001" }
		,{ "OATH BROKEN - RETURNING TO DUSKWOOD EMPTY", L"\u627F\u8BFA\u7834\u88C2 - \u7A7A\u624B\u8FD4\u56DE\u66AE\u6797", "OATH BROKEN - RETURNING TO DUSKWOOD EMPTY", L"\u7D04\u675F\u7834\u68C4 - \u624B\u3076\u3089\u3067\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u3078\u5E30\u9084" }
		,{ "4 FITTING SETS / TWO CLAIMS NEED 3 EACH / REQUISITION {seconds}S", L"4\u5957\u914D\u4EF6 / \u4E24\u65B9\u5404\u97003\u5957 / {seconds}\u79D2\u540E\u5F81\u7528", "4 FITTING SETS / TWO CLAIMS NEED 3 EACH / REQUISITION {seconds}S", L"\u91D1\u51774\u7D44 / \u4E21\u8005\u3068\u30823\u7D44\u5FC5\u8981 / {seconds}\u79D2\u3067\u5FB4\u767A" }
		,{ "{sets} OATHFORGE SETS / {state} / TARGET {target}", L"{sets}\u5957\u8A93\u7EA6\u7089\u88C5\u5907 / {state} / \u76EE\u6807{target}", "{sets} OATHFORGE SETS / {state} / TARGET {target}", L"\u8A93\u7D04\u7089\u88C5\u5099{sets}\u7D44 / {state} / \u76EE\u6A19{target}" }
		,{ "MILITARY CLAIM / CONFIRM {seconds}S / 4 SETS OR CROSS-PLEDGE 14 GOLD", L"\u519B\u5907\u7533\u9886 / {seconds}\u79D2\u5185\u786E\u8BA4 / \u5168\u7ED94\u5957\u6216\u82B114\u91D1\u5E01\u517C\u987E\u4E24\u8BFA", "MILITARY CLAIM / CONFIRM {seconds}S / 4 SETS OR CROSS-PLEDGE 14 GOLD", L"\u8ECD\u5099\u8ACB\u6C42 / {seconds}\u79D2\u3067\u78BA\u5B9A / 4\u7D44\u5168\u6E21\u3057\u304B14\u30B4\u30FC\u30EB\u30C9\u3067\u4E21\u7D04\u7DAD\u6301" }
		,{ "MILITARY CLAIM / NEEDS 3 OF 4 SETS / TALK TO COMMIT", L"\u519B\u5907\u7533\u9886 / \u9700\u89814\u5957\u4E2D\u76843\u5957 / \u4EA4\u8C08\u4EE5\u627F\u8BFA", "MILITARY CLAIM / NEEDS 3 OF 4 SETS / TALK TO COMMIT", L"\u8ECD\u5099\u8ACB\u6C42 / 4\u7D44\u4E2D3\u7D44\u5FC5\u8981 / \u8A71\u3057\u3066\u7D04\u675F" }
		,{ "{sets} FITTING SETS TO DUSKWOOD LANTERN GATE / ETA {seconds}S / {condition}", L"{sets}\u5957\u914D\u4EF6\u8FD0\u5F80\u66AE\u6797\u63D0\u706F\u5173 / \u9884\u8BA1{seconds}\u79D2 / {condition}", "{sets} FITTING SETS TO DUSKWOOD LANTERN GATE / ETA {seconds}S / {condition}", L"\u91D1\u5177{sets}\u7D44\u3092\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u706F\u9580\u3078 / \u3042\u3068{seconds}\u79D2 / {condition}" }
		,{ "LANTERN CLAIM / CONFIRM {seconds}S / 4 SETS OR CROSS-PLEDGE 14 GOLD", L"\u706F\u95E8\u7533\u9886 / {seconds}\u79D2\u5185\u786E\u8BA4 / \u5168\u7ED94\u5957\u6216\u82B114\u91D1\u5E01\u517C\u987E\u4E24\u8BFA", "LANTERN CLAIM / CONFIRM {seconds}S / 4 SETS OR CROSS-PLEDGE 14 GOLD", L"\u706F\u9580\u8ACB\u6C42 / {seconds}\u79D2\u3067\u78BA\u5B9A / 4\u7D44\u5168\u6E21\u3057\u304B14\u30B4\u30FC\u30EB\u30C9\u3067\u4E21\u7D04\u7DAD\u6301" }
		,{ "LANTERN CLAIM / NEEDS 3 OF 4 SETS / TALK TO COMMIT", L"\u706F\u95E8\u7533\u9886 / \u9700\u89814\u5957\u4E2D\u76843\u5957 / \u4EA4\u8C08\u4EE5\u627F\u8BFA", "LANTERN CLAIM / NEEDS 3 OF 4 SETS / TALK TO COMMIT", L"\u706F\u9580\u8ACB\u6C42 / 4\u7D44\u4E2D3\u7D44\u5FC5\u8981 / \u8A71\u3057\u3066\u7D04\u675F" }
		,{ "FORGE 4 / {seconds}S", L"\u7089\u8D274 / {seconds}\u79D2", "FORGE 4 / {seconds}S", L"\u70894 / {seconds}\u79D2" }
		,{ "ARMED {sets}", L"\u5DF2\u88C5\u5907{sets}\u5957", "ARMED {sets}", L"\u88C5\u5099{sets}\u7D44" }
		,{ "MILITARY CLAIM", L"\u519B\u5907\u7533\u9886", "MILITARY CLAIM", L"\u8ECD\u5099\u8ACB\u6C42" }
		,{ "LANTERN {sets} / {seconds}S", L"\u706F\u95E8{sets}\u5957 / {seconds}\u79D2", "LANTERN {sets} / {seconds}S", L"\u706F\u9580{sets}\u7D44 / {seconds}\u79D2" }
		,{ "OATH BROKEN", L"\u627F\u8BFA\u7834\u88C2", "OATH BROKEN", L"\u7D04\u675F\u7834\u68C4" }
		,{ "LANTERN CLAIM", L"\u706F\u95E8\u7533\u9886", "LANTERN CLAIM", L"\u706F\u9580\u8ACB\u6C42" }
		,{ "CHECK ALLOCATED OATHFORGE BATCH", L"\u67E5\u770B\u5DF2\u5206\u914D\u7684\u8A93\u7EA6\u7089\u6279\u6B21", "CHECK ALLOCATED OATHFORGE BATCH", L"\u914D\u5206\u6E08\u307F\u8A93\u7D04\u7089\u30ED\u30C3\u30C8\u3092\u78BA\u8A8D" }
		,{ "INSPECT FOUR-SET OATHFORGE BATCH", L"\u68C0\u67E5\u56DB\u5957\u8A93\u7EA6\u7089\u6279\u6B21", "INSPECT FOUR-SET OATHFORGE BATCH", L"\u8A93\u7D04\u70894\u7D44\u30ED\u30C3\u30C8\u3092\u8ABF\u3079\u308B" }
		,{ "CHECK OATHFORGE-EQUIPPED SORTIE", L"\u67E5\u770B\u8A93\u7EA6\u7089\u6B66\u88C5\u51FA\u51FB\u961F", "CHECK OATHFORGE-EQUIPPED SORTIE", L"\u8A93\u7D04\u7089\u88C5\u5099\u306E\u51FA\u6483\u968A\u3092\u78BA\u8A8D" }
		,{ "COMMIT TO IRONFORD MILITARY CLAIM", L"\u627F\u8BFA\u94C1\u7089\u57CE\u519B\u5907\u7533\u9886", "COMMIT TO IRONFORD MILITARY CLAIM", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u8ECD\u5099\u8ACB\u6C42\u306B\u7D04\u675F" }
		,{ "CHECK DUSKWOOD FITTING SHIPMENT", L"\u67E5\u770B\u66AE\u6797\u914D\u4EF6\u8FD0\u8F93\u961F", "CHECK DUSKWOOD FITTING SHIPMENT", L"\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u91D1\u5177\u8F38\u9001\u968A\u3092\u78BA\u8A8D" }
		,{ "CHECK DUSKWOOD LANTERN MENDERS", L"\u67E5\u770B\u66AE\u6797\u706F\u95E8\u4FEE\u7F2E\u961F", "CHECK DUSKWOOD LANTERN MENDERS", L"\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u706F\u9580\u4FEE\u7E55\u968A\u3092\u78BA\u8A8D" }
		,{ "COMMIT TO DUSKWOOD LANTERN CLAIM", L"\u627F\u8BFA\u66AE\u6797\u706F\u95E8\u7533\u9886", "COMMIT TO DUSKWOOD LANTERN CLAIM", L"\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u706F\u9580\u8ACB\u6C42\u306B\u7D04\u675F" }
		,{ "IRONFORD OATHFORGE HAS 4 FITTING SETS BUT PROMISED 3 TO THE GATE COMPANY AND 3 TO DUSKWOOD. COMMIT TO ONE CLAIM TWICE, OR REACH THE OTHER CLAIMANT WITHIN 12 SECONDS AND PAY 14 GOLD FOR A 2+2 NIGHT SHIFT. THE QUARTERMASTER REQUISITIONS ALL IN 55 SECONDS.", L"\u94C1\u7089\u57CE\u8A93\u7EA6\u7089\u53EA\u67094\u5957\u914D\u4EF6\uFF0C\u5374\u5411\u57CE\u95E8\u5B88\u536B\u548C\u66AE\u6797\u5404\u627F\u8BFA3\u5957\u3002\u8FDE\u7EED\u4E24\u6B21\u786E\u8BA4\u540C\u4E00\u7533\u9886\uFF0C\u6216\u572812\u79D2\u5185\u8D76\u5230\u53E6\u4E00\u65B9\u5E76\u652F\u4ED814\u91D1\u5E01\u542F\u52A82+2\u591C\u73ED\u300255\u79D2\u540E\u519B\u9700\u5B98\u4F1A\u5168\u90E8\u5F81\u7528\u3002", "IRONFORD OATHFORGE HAS 4 FITTING SETS BUT PROMISED 3 TO THE GATE COMPANY AND 3 TO DUSKWOOD. COMMIT TO ONE CLAIM TWICE, OR REACH THE OTHER CLAIMANT WITHIN 12 SECONDS AND PAY 14 GOLD FOR A 2+2 NIGHT SHIFT. THE QUARTERMASTER REQUISITIONS ALL IN 55 SECONDS.", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u8A93\u7D04\u7089\u306E\u91D1\u5177\u306F4\u7D44\u3060\u304C\u3001\u9580\u885B\u968A\u3068\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u3078\u54043\u7D44\u3092\u7D04\u675F\u3057\u3066\u3044\u308B\u3002\u540C\u3058\u8ACB\u6C42\u30922\u56DE\u78BA\u5B9A\u3059\u308B\u304B\u300112\u79D2\u4EE5\u5185\u306B\u3082\u3046\u4E00\u65B9\u3078\u884C\u304D14\u30B4\u30FC\u30EB\u30C9\u3092\u6255\u30442+2\u306E\u591C\u52E4\u3092\u59CB\u3081\u3088\u300255\u79D2\u5F8C\u3001\u8ECD\u9700\u5B98\u304C\u5168\u6570\u3092\u5FB4\u767A\u3059\u308B\u3002" }
		,{ "THE DUSKWOOD LANTERN FITTINGS WERE LOST BEFORE DELIVERY. THE GATE REMAINS WEAK; ANY STOLEN SETS STILL EXIST WITH THEIR RAIDERS AND CAN BE RECOVERED.", L"\u66AE\u6797\u706F\u95E8\u914D\u4EF6\u5728\u9001\u8FBE\u524D\u4E22\u5931\u3002\u5173\u53E3\u4ECD\u7136\u8584\u5F31\uFF1B\u88AB\u62A2\u914D\u4EF6\u4ECD\u7531\u88AD\u51FB\u8005\u643A\u5E26\uFF0C\u53EF\u4EE5\u8FFD\u56DE\u3002", "THE DUSKWOOD LANTERN FITTINGS WERE LOST BEFORE DELIVERY. THE GATE REMAINS WEAK; ANY STOLEN SETS STILL EXIST WITH THEIR RAIDERS AND CAN BE RECOVERED.", L"\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u706F\u9580\u306E\u91D1\u5177\u306F\u5230\u7740\u524D\u306B\u5931\u308F\u308C\u305F\u3002\u9580\u306F\u5F31\u3044\u307E\u307E\u3060\u304C\u3001\u596A\u308F\u308C\u305F\u91D1\u5177\u306F\u8972\u6483\u8005\u304C\u6240\u6301\u3057\u3066\u304A\u308A\u596A\u9084\u3067\u304D\u308B\u3002" }
		,{ "{party} DELIVERED {sets} OATHFORGE FITTING SETS. DUSKWOOD'S LANTERN WARD, ROAD SECURITY, AND CROSS-BORDER TRADE IMPROVED.", L"{party}\u9001\u8FBE\u4E86{sets}\u5957\u8A93\u7EA6\u7089\u914D\u4EF6\u3002\u66AE\u6797\u706F\u95E8\u7ED3\u754C\u3001\u9053\u8DEF\u6CBB\u5B89\u548C\u8DE8\u5883\u8D38\u6613\u5747\u83B7\u6539\u5584\u3002", "{party} DELIVERED {sets} OATHFORGE FITTING SETS. DUSKWOOD'S LANTERN WARD, ROAD SECURITY, AND CROSS-BORDER TRADE IMPROVED.", L"{party}\u304C\u8A93\u7D04\u7089\u91D1\u5177{sets}\u7D44\u3092\u5C4A\u3051\u305F\u3002\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u306E\u706F\u9580\u7D50\u754C\u3001\u8857\u9053\u6CBB\u5B89\u3001\u56FD\u5883\u4EA4\u6613\u304C\u6539\u5584\u3057\u305F\u3002" }
		,{ "YOU FUNDED THE 14-GOLD NIGHT SHIFT. IRONFORD RECEIVED 2 FITTING SETS AND DUSKWOOD'S 2-SET SHIPMENT HAS DEPARTED; BOTH PROMISES ARE WEAKER BUT INTACT.", L"\u4F60\u8D44\u52A9\u4E8614\u91D1\u5E01\u7684\u591C\u73ED\u3002\u94C1\u7089\u57CE\u83B7\u5F972\u5957\u914D\u4EF6\uFF0C\u66AE\u6797\u76842\u5957\u8FD0\u8F93\u961F\u5DF2\u7ECF\u51FA\u53D1\uFF1B\u4E24\u4EFD\u627F\u8BFA\u90FD\u88AB\u524A\u5F31\uFF0C\u4F46\u90FD\u5F97\u4EE5\u7EF4\u6301\u3002", "YOU FUNDED THE 14-GOLD NIGHT SHIFT. IRONFORD RECEIVED 2 FITTING SETS AND DUSKWOOD'S 2-SET SHIPMENT HAS DEPARTED; BOTH PROMISES ARE WEAKER BUT INTACT.", L"14\u30B4\u30FC\u30EB\u30C9\u3067\u591C\u52E4\u3092\u652F\u63F4\u3057\u305F\u3002\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u306F\u91D1\u51772\u7D44\u3092\u53D7\u3051\u53D6\u308A\u3001\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u5411\u30512\u7D44\u3082\u51FA\u767A\u3057\u305F\u3002\u4E21\u65B9\u306E\u7D04\u675F\u306F\u5F31\u307E\u3063\u305F\u304C\u5B88\u3089\u308C\u3066\u3044\u308B\u3002" }
		,{ "THE FULL 4-SET BATCH LEFT FOR DUSKWOOD. THE LANTERN WARD IMPROVES ONLY IF THE SHIPMENT ARRIVES; IRONFORD'S UNDER-EQUIPPED SORTIE WAS CANCELLED.", L"\u5168\u90E84\u5957\u914D\u4EF6\u5DF2\u8FD0\u5F80\u66AE\u6797\u3002\u53EA\u6709\u8FD0\u8F93\u961F\u62B5\u8FBE\uFF0C\u706F\u95E8\u7ED3\u754C\u624D\u4F1A\u6539\u5584\uFF1B\u94C1\u7089\u57CE\u88C5\u5907\u4E0D\u8DB3\u7684\u51FA\u51FB\u5DF2\u7ECF\u53D6\u6D88\u3002", "THE FULL 4-SET BATCH LEFT FOR DUSKWOOD. THE LANTERN WARD IMPROVES ONLY IF THE SHIPMENT ARRIVES; IRONFORD'S UNDER-EQUIPPED SORTIE WAS CANCELLED.", L"\u91D1\u51774\u7D44\u3059\u3079\u3066\u304C\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u3078\u5411\u304B\u3063\u305F\u3002\u706F\u9580\u7D50\u754C\u304C\u6539\u5584\u3059\u308B\u306E\u306F\u8F38\u9001\u968A\u304C\u5230\u7740\u3057\u305F\u5834\u5408\u3060\u3051\u3067\u3001\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u306E\u88C5\u5099\u4E0D\u8DB3\u306E\u51FA\u6483\u306F\u4E2D\u6B62\u3055\u308C\u305F\u3002" }
		,{ "THE 55-SECOND WINDOW CLOSED. IRONFORD'S QUARTERMASTER REQUISITIONED ALL 4 SETS AND LAUNCHED A ROAD-CLEARING SORTIE; DUSKWOOD RECORDS A BROKEN OATH.", L"55\u79D2\u7A97\u53E3\u5DF2\u7ECF\u5173\u95ED\u3002\u94C1\u7089\u57CE\u519B\u9700\u5B98\u5F81\u7528\u4E86\u5168\u90E84\u5957\u914D\u4EF6\u5E76\u6D3E\u51FA\u9053\u8DEF\u6E05\u527F\u961F\uFF1B\u66AE\u6797\u8BB0\u4E0B\u4E86\u4E00\u7B14\u6BC1\u7EA6\u3002", "THE 55-SECOND WINDOW CLOSED. IRONFORD'S QUARTERMASTER REQUISITIONED ALL 4 SETS AND LAUNCHED A ROAD-CLEARING SORTIE; DUSKWOOD RECORDS A BROKEN OATH.", L"55\u79D2\u306E\u7336\u4E88\u304C\u7D42\u308F\u3063\u305F\u3002\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u8ECD\u9700\u5B98\u306F4\u7D44\u3059\u3079\u3066\u3092\u5FB4\u767A\u3057\u3066\u8857\u9053\u6383\u8A0E\u968A\u3092\u51FA\u3057\u3001\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u306B\u306F\u7834\u3089\u308C\u305F\u7D04\u675F\u304C\u6B8B\u3063\u305F\u3002" }
		,{ "IRONFORD RECEIVED ALL 4 FITTING SETS AND LAUNCHED A ROAD-CLEARING SORTIE. DUSKWOOD'S LANTERN MENDERS RETURN EMPTY AND THE BORDER OATH WEAKENS.", L"\u94C1\u7089\u57CE\u83B7\u5F97\u5168\u90E84\u5957\u914D\u4EF6\u5E76\u6D3E\u51FA\u9053\u8DEF\u6E05\u527F\u961F\u3002\u66AE\u6797\u706F\u95E8\u4FEE\u7F2E\u961F\u7A7A\u624B\u8FD4\u56DE\uFF0C\u8FB9\u5883\u76DF\u7EA6\u56E0\u6B64\u524A\u5F31\u3002", "IRONFORD RECEIVED ALL 4 FITTING SETS AND LAUNCHED A ROAD-CLEARING SORTIE. DUSKWOOD'S LANTERN MENDERS RETURN EMPTY AND THE BORDER OATH WEAKENS.", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u306F\u91D1\u51774\u7D44\u3059\u3079\u3066\u3092\u5F97\u3066\u8857\u9053\u6383\u8A0E\u968A\u3092\u51FA\u3057\u305F\u3002\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u706F\u9580\u4FEE\u7E55\u968A\u306F\u624B\u3076\u3089\u3067\u5E30\u308A\u3001\u56FD\u5883\u306E\u76DF\u7D04\u304C\u5F31\u307E\u3063\u305F\u3002" }
		,{ "THE OATHFORGE BATCH HAS ALREADY BEEN ALLOCATED; FOLLOW THE EQUIPPED SORTIE OR THE DUSKWOOD SHIPMENT ON THE MAP.", L"\u8A93\u7EA6\u7089\u6279\u6B21\u5DF2\u7ECF\u5206\u914D\uFF1B\u5728\u5730\u56FE\u4E0A\u8DDF\u968F\u6B66\u88C5\u51FA\u51FB\u961F\u6216\u66AE\u6797\u8FD0\u8F93\u961F\u67E5\u770B\u540E\u679C\u3002", "THE OATHFORGE BATCH HAS ALREADY BEEN ALLOCATED; FOLLOW THE EQUIPPED SORTIE OR THE DUSKWOOD SHIPMENT ON THE MAP.", L"\u8A93\u7D04\u7089\u30ED\u30C3\u30C8\u306F\u3059\u3067\u306B\u914D\u5206\u6E08\u307F\u3060\u3002\u5730\u56F3\u3067\u88C5\u5099\u51FA\u6483\u968A\u304B\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u8F38\u9001\u968A\u3092\u8FFD\u3044\u3001\u7D50\u679C\u3092\u78BA\u8A8D\u305B\u3088\u3002" }
		,{ "OATHFORGE BATCH: {sets} SETS. MILITARY AND CIVIC CLAIMS EACH NEED 3. COMMIT TO A CLAIMANT TWICE, OR CROSS TO THE OTHER WITHIN 12 SECONDS AND PAY 14 GOLD FOR A 2+2 NIGHT SHIFT. {seconds}S BEFORE REQUISITION.", L"\u8A93\u7EA6\u7089\u6279\u6B21\uFF1A{sets}\u5957\u3002\u519B\u5907\u4E0E\u6C11\u751F\u5404\u97003\u5957\u3002\u8FDE\u7EED\u4E24\u6B21\u786E\u8BA4\u4E00\u65B9\uFF0C\u6216\u572812\u79D2\u5185\u8D76\u5230\u53E6\u4E00\u65B9\u5E76\u652F\u4ED814\u91D1\u5E01\u542F\u52A82+2\u591C\u73ED\u3002\u8DDD\u5F81\u7528\u8FD8\u6709{seconds}\u79D2\u3002", "OATHFORGE BATCH: {sets} SETS. MILITARY AND CIVIC CLAIMS EACH NEED 3. COMMIT TO A CLAIMANT TWICE, OR CROSS TO THE OTHER WITHIN 12 SECONDS AND PAY 14 GOLD FOR A 2+2 NIGHT SHIFT. {seconds}S BEFORE REQUISITION.", L"\u8A93\u7D04\u7089\u30ED\u30C3\u30C8\uFF1A{sets}\u7D44\u3002\u8ECD\u5099\u3068\u6C11\u751F\u306F\u54043\u7D44\u5FC5\u8981\u3002\u540C\u3058\u5074\u30782\u56DE\u7D04\u675F\u3059\u308B\u304B\u300112\u79D2\u4EE5\u5185\u306B\u3082\u3046\u4E00\u65B9\u3078\u884C\u304D14\u30B4\u30FC\u30EB\u30C9\u30672+2\u591C\u52E4\u3092\u59CB\u3081\u3088\u3002\u5FB4\u767A\u307E\u3067{seconds}\u79D2\u3002" }
		,{ "MILITARY PRIORITY RECORDED FOR 12 SECONDS. CONFIRM WITH QUARTERMASTER BREN TO GIVE IRONFORD ALL 4 SETS, OR REACH NEMI AND PAY 14 GOLD FOR A 2+2 NIGHT SHIFT.", L"\u519B\u5907\u4F18\u5148\u627F\u8BFA\u4FDD\u755912\u79D2\u3002\u518D\u6B21\u4E0E\u519B\u9700\u5B98\u5E03\u4F26\u786E\u8BA4\uFF0C\u5C064\u5957\u5168\u7ED9\u94C1\u7089\u57CE\uFF1B\u6216\u8D76\u5230\u5185\u7C73\u5904\u652F\u4ED814\u91D1\u5E01\u542F\u52A82+2\u591C\u73ED\u3002", "MILITARY PRIORITY RECORDED FOR 12 SECONDS. CONFIRM WITH QUARTERMASTER BREN TO GIVE IRONFORD ALL 4 SETS, OR REACH NEMI AND PAY 14 GOLD FOR A 2+2 NIGHT SHIFT.", L"\u8ECD\u5099\u512A\u5148\u306E\u7D04\u675F\u309212\u79D2\u9593\u8A18\u9332\u3057\u305F\u3002\u8ECD\u9700\u5B98\u30D6\u30EC\u30F3\u3078\u518D\u78BA\u8A8D\u3057\u30664\u7D44\u3059\u3079\u3066\u3092\u6E21\u3059\u304B\u3001\u30CD\u30DF\u3078\u884C\u304D14\u30B4\u30FC\u30EB\u30C9\u30672+2\u591C\u52E4\u3092\u59CB\u3081\u3088\u3002" }
		,{ "LANTERN-REPAIR PRIORITY RECORDED FOR 12 SECONDS. CONFIRM WITH NEMI TO SEND ALL 4 SETS TO DUSKWOOD, OR REACH BREN AND PAY 14 GOLD FOR A 2+2 NIGHT SHIFT.", L"\u706F\u95E8\u4FEE\u590D\u4F18\u5148\u627F\u8BFA\u4FDD\u755912\u79D2\u3002\u518D\u6B21\u4E0E\u5185\u7C73\u786E\u8BA4\uFF0C\u5C064\u5957\u5168\u9001\u5F80\u66AE\u6797\uFF1B\u6216\u8D76\u5230\u5E03\u4F26\u5904\u652F\u4ED814\u91D1\u5E01\u542F\u52A82+2\u591C\u73ED\u3002", "LANTERN-REPAIR PRIORITY RECORDED FOR 12 SECONDS. CONFIRM WITH NEMI TO SEND ALL 4 SETS TO DUSKWOOD, OR REACH BREN AND PAY 14 GOLD FOR A 2+2 NIGHT SHIFT.", L"\u706F\u9580\u4FEE\u7E55\u512A\u5148\u306E\u7D04\u675F\u309212\u79D2\u9593\u8A18\u9332\u3057\u305F\u3002\u30CD\u30DF\u3078\u518D\u78BA\u8A8D\u3057\u30664\u7D44\u3059\u3079\u3066\u3092\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u3078\u9001\u308B\u304B\u3001\u30D6\u30EC\u30F3\u3078\u884C\u304D14\u30B4\u30FC\u30EB\u30C9\u30672+2\u591C\u52E4\u3092\u59CB\u3081\u3088\u3002" }
		,{ "MILITARY PRIORITY CONFIRMED. ALL 4 SETS EQUIP THE IRONFORD SORTIE; DUSKWOOD'S PROMISE IS BROKEN.", L"\u519B\u5907\u4F18\u5148\u5DF2\u786E\u8BA4\u3002\u5168\u90E84\u5957\u7528\u4E8E\u6B66\u88C5\u94C1\u7089\u57CE\u51FA\u51FB\u961F\uFF1B\u5BF9\u66AE\u6797\u7684\u627F\u8BFA\u7834\u88C2\u3002", "MILITARY PRIORITY CONFIRMED. ALL 4 SETS EQUIP THE IRONFORD SORTIE; DUSKWOOD'S PROMISE IS BROKEN.", L"\u8ECD\u5099\u512A\u5148\u3092\u78BA\u5B9A\u30024\u7D44\u3059\u3079\u3066\u3067\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u51FA\u6483\u968A\u3092\u88C5\u5099\u3057\u3001\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u3078\u306E\u7D04\u675F\u306F\u7834\u3089\u308C\u305F\u3002" }
		,{ "LANTERN-REPAIR PRIORITY CONFIRMED. ALL 4 SETS LEAVE FOR DUSKWOOD; DELIVERY STILL DEPENDS ON THE ROAD.", L"\u706F\u95E8\u4FEE\u590D\u4F18\u5148\u5DF2\u786E\u8BA4\u3002\u5168\u90E84\u5957\u8FD0\u5F80\u66AE\u6797\uFF1B\u80FD\u5426\u5151\u73B0\u4ECD\u53D6\u51B3\u4E8E\u9053\u8DEF\u8FD0\u8F93\u3002", "LANTERN-REPAIR PRIORITY CONFIRMED. ALL 4 SETS LEAVE FOR DUSKWOOD; DELIVERY STILL DEPENDS ON THE ROAD.", L"\u706F\u9580\u4FEE\u7E55\u512A\u5148\u3092\u78BA\u5B9A\u30024\u7D44\u3059\u3079\u3066\u304C\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u3078\u5411\u304B\u3046\u304C\u3001\u7D04\u675F\u306E\u9054\u6210\u306F\u8857\u9053\u8F38\u9001\u306B\u304B\u304B\u3063\u3066\u3044\u308B\u3002" }
		,{ "THE NIGHT SHIFT NEEDS 14 GOLD FOR FUEL AND EXTRA HANDS. YOUR FIRST COMMITMENT REMAINS UNTIL ITS 12-SECOND WINDOW CLOSES.", L"\u591C\u73ED\u9700\u898114\u91D1\u5E01\u8D2D\u4E70\u71C3\u6599\u5E76\u96C7\u4F63\u5E2E\u624B\u3002\u4F60\u7684\u7B2C\u4E00\u4EFD\u627F\u8BFA\u4F1A\u4FDD\u7559\u523012\u79D2\u7A97\u53E3\u7ED3\u675F\u3002", "THE NIGHT SHIFT NEEDS 14 GOLD FOR FUEL AND EXTRA HANDS. YOUR FIRST COMMITMENT REMAINS UNTIL ITS 12-SECOND WINDOW CLOSES.", L"\u591C\u52E4\u306B\u306F\u71C3\u6599\u3068\u5897\u54E1\u306E\u305F\u308114\u30B4\u30FC\u30EB\u30C9\u5FC5\u8981\u3060\u3002\u6700\u521D\u306E\u7D04\u675F\u306F12\u79D2\u306E\u7336\u4E88\u304C\u7D42\u308F\u308B\u307E\u3067\u6B8B\u308B\u3002" }
		,{ "NIGHT SHIFT FUNDED: 2 SETS EQUIP IRONFORD AND 2 SETS LEAVE FOR DUSKWOOD. BOTH BENEFITS ARE SMALLER, AND THE SHIPMENT STILL FACES THE ROAD.", L"\u591C\u73ED\u5DF2\u83B7\u8D44\u52A9\uFF1A2\u5957\u6B66\u88C5\u94C1\u7089\u57CE\uFF0C2\u5957\u8FD0\u5F80\u66AE\u6797\u3002\u53CC\u65B9\u6536\u76CA\u90FD\u8F83\u5C0F\uFF0C\u8FD0\u8F93\u961F\u4ECD\u9700\u9762\u5BF9\u9053\u8DEF\u98CE\u9669\u3002", "NIGHT SHIFT FUNDED: 2 SETS EQUIP IRONFORD AND 2 SETS LEAVE FOR DUSKWOOD. BOTH BENEFITS ARE SMALLER, AND THE SHIPMENT STILL FACES THE ROAD.", L"\u591C\u52E4\u3092\u652F\u63F4\uFF1A2\u7D44\u3067\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u3092\u88C5\u5099\u3057\u30012\u7D44\u304C\u30C0\u30B9\u30AF\u30A6\u30C3\u30C9\u3078\u51FA\u767A\u3002\u53CC\u65B9\u306E\u52B9\u679C\u306F\u5C0F\u3055\u304F\u3001\u8F38\u9001\u968A\u306F\u306A\u304A\u8857\u9053\u306E\u5371\u967A\u306B\u76F4\u9762\u3059\u308B\u3002" }
		,{ "IRONFORD ROAD", L"\u94C1\u7089\u57CE\u9053\u8DEF", "IRONFORD ROAD", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u8857\u9053" }
		,{ "ONE FURNACE, FOUR FITTING SETS, TWO PROMISES NEED THREE EACH. CHOOSE ONE CLAIM OR FUND THE 14-GOLD NIGHT SHIFT.", L"\u4E00\u5EA7\u7089\u3001\u56DB\u5957\u914D\u4EF6\u3001\u4E24\u4EFD\u627F\u8BFA\u5404\u9700\u4E09\u5957\u3002\u9009\u62E9\u4E00\u65B9\uFF0C\u6216\u652F\u4ED814\u91D1\u5E01\u542F\u52A8\u591C\u73ED\u517C\u987E\u4E24\u8BFA\u3002", "ONE FURNACE, FOUR FITTING SETS, TWO PROMISES NEED THREE EACH. CHOOSE ONE CLAIM OR FUND THE 14-GOLD NIGHT SHIFT.", L"\u4E00\u3064\u306E\u7089\u3001\u91D1\u51774\u7D44\u3001\u4E8C\u3064\u306E\u7D04\u675F\u306F\u54043\u7D44\u5FC5\u8981\u3002\u4E00\u65B9\u3092\u9078\u3076\u304B\u300114\u30B4\u30FC\u30EB\u30C9\u3067\u591C\u52E4\u3092\u652F\u63F4\u305B\u3088\u3002" }

		,{ "Oathforge Batch", L"\u8A93\u7EA6\u7089\u6279\u6B21", "Oathforge Batch", L"\u8A93\u7D04\u7089\u30ED\u30C3\u30C8" }
		,{ "Gate Quartermasters", L"\u57CE\u95E8\u519B\u9700\u5B98", "Gate Quartermasters", L"\u9580\u885B\u8ECD\u9700\u5B98" }
		,{ "Lantern Menders", L"\u706F\u95E8\u4FEE\u7F2E\u961F", "Lantern Menders", L"\u706F\u9580\u4FEE\u7E55\u968A" }

		,{ "Oathforge", L"\u8A93\u7EA6\u7089", "Oathforge", L"\u8A93\u7D04\u7089" }
		,{ "Gate Supply", L"\u57CE\u95E8\u519B\u9700", "Gate Supply", L"\u9580\u885B\u88DC\u7D66" }
		,{ "Lantern Crew", L"\u706F\u95E8\u5DE5\u961F", "Lantern Crew", L"\u706F\u9580\u4F5C\u696D\u968A" }
		,{ "Flintstep Search", L"\u5F17\u6797\u7279\u6B65\u5BB6\u65CF\u641C\u7D22\u961F", "Flintstep Search", L"\u30D5\u30EA\u30F3\u30C8\u30B9\u30C6\u30C3\u30D7\u635C\u7D22\u968A" }
		,{ "Mara's Search", L"\u739B\u62C9\u641C\u7D22\u961F", "Mara's Search", L"\u30DE\u30FC\u30E9\u635C\u7D22\u968A" }
		,{ "Mara Flintstep", L"\u739B\u62C9\u00B7\u5F17\u6797\u7279\u6B65", "Mara Flintstep", L"\u30DE\u30FC\u30E9\u30FB\u30D5\u30EA\u30F3\u30C8\u30B9\u30C6\u30C3\u30D7" }
		,{ "Ironford Flintstep Household", L"\u94C1\u7089\u57CE\u5F17\u6797\u7279\u6B65\u5BB6\u65CF", "Ironford Flintstep Household", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u306E\u30D5\u30EA\u30F3\u30C8\u30B9\u30C6\u30C3\u30D7\u5BB6" }
		,{ "Named family search | three traces | one missing scout", L"\u5177\u540D\u4EB2\u5C5E\u641C\u7D22\uFF5C\u4E09\u5904\u8E2A\u8FF9\uFF5C\u4E00\u540D\u5931\u8E2A\u65A5\u5019", "Named family search | three traces | one missing scout", L"\u540D\u306E\u3042\u308B\u5BB6\u65CF\u635C\u7D22\uFF5C\u75D5\u8DE13\u304B\u6240\uFF5C\u65A5\u50191\u540D\u884C\u65B9\u4E0D\u660E" }
		,{ "SEARCHING THREE TRACES FOR TOVIN", L"\u6B63\u5728\u6CBF\u4E09\u5904\u8E2A\u8FF9\u5BFB\u627E\u6258\u6587", "SEARCHING THREE TRACES FOR TOVIN", L"3\u3064\u306E\u75D5\u8DE1\u304B\u3089\u30C8\u30F4\u30A3\u30F3\u3092\u635C\u7D22\u4E2D" }
		,{ "Broken Red Cord", L"\u65AD\u88C2\u7684\u7EA2\u7EF3", "Broken Red Cord", L"\u5207\u308C\u305F\u8D64\u3044\u7D10" }
		,{ "Red Cord", L"\u7EA2\u7EF3", "Red Cord", L"\u8D64\u3044\u7D10" }
		,{ "Bootprints at Culvert", L"\u6DB5\u6D1E\u65C1\u7684\u9774\u5370", "Bootprints at Culvert", L"\u6697\u6E20\u8107\u306E\u8DB3\u8DE1" }
		,{ "Culvert Prints", L"\u6DB5\u6D1E\u9774\u5370", "Culvert Prints", L"\u6697\u6E20\u306E\u8DB3\u8DE1" }
		,{ "Cold Campfire", L"\u7184\u706D\u7684\u8425\u706B", "Cold Campfire", L"\u51B7\u3048\u305F\u711A\u304D\u706B" }
		,{ "Tovin Flintstep Search Area", L"\u6258\u6587\u00B7\u5F17\u6797\u7279\u6B65\u641C\u7D22\u533A\u57DF", "Tovin Flintstep Search Area", L"\u30C8\u30F4\u30A3\u30F3\u30FB\u30D5\u30EA\u30F3\u30C8\u30B9\u30C6\u30C3\u30D7\u635C\u7D22\u533A\u57DF" }
		,{ "Physical search trace | inspect in person", L"\u5B9E\u4F53\u641C\u7D22\u8E2A\u8FF9\uFF5C\u9700\u4EB2\u81EA\u68C0\u67E5", "Physical search trace | inspect in person", L"\u73FE\u5834\u306E\u635C\u7D22\u75D5\u8DE1\uFF5C\u76F4\u63A5\u8ABF\u67FB\u304C\u5FC5\u8981" }
		,{ "UNINSPECTED SEARCH TRACE", L"\u5C1A\u672A\u68C0\u67E5\u7684\u641C\u7D22\u8E2A\u8FF9", "UNINSPECTED SEARCH TRACE", L"\u672A\u8ABF\u67FB\u306E\u635C\u7D22\u75D5\u8DE1" }
		,{ "Tovin Flintstep", L"\u6258\u6587\u00B7\u5F17\u6797\u7279\u6B65", "Tovin Flintstep", L"\u30C8\u30F4\u30A3\u30F3\u30FB\u30D5\u30EA\u30F3\u30C8\u30B9\u30C6\u30C3\u30D7" }
		,{ "Ironford Gate Scouts", L"\u94C1\u7089\u57CE\u95E8\u65A5\u5019\u961F", "Ironford Gate Scouts", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u9580\u885B\u65A5\u5019\u968A" }
		,{ "Missing named scout | wounded and concealed", L"\u5931\u8E2A\u7684\u5177\u540D\u65A5\u5019\uFF5C\u8D1F\u4F24\u5E76\u9690\u853D", "Missing named scout | wounded and concealed", L"\u884C\u65B9\u4E0D\u660E\u306E\u65A5\u5019\uFF5C\u8CA0\u50B7\u3057\u3066\u6F5C\u4F0F\u4E2D" }
		,{ "HIDDEN AT THE TRUE TRACE", L"\u85CF\u5728\u771F\u6B63\u7684\u8E2A\u8FF9\u9644\u8FD1", "HIDDEN AT THE TRUE TRACE", L"\u771F\u306E\u75D5\u8DE1\u306E\u5148\u306B\u6F5C\u4F0F\u4E2D" }
		,{ "Old Ruins Scavengers", L"\u65E7\u9057\u8FF9\u62FE\u8352\u8005", "Old Ruins Scavengers", L"\u65E7\u907A\u8DE1\u306E\u6F01\u308A\u5C4B" }
		,{ "Carrion-Captain Vask", L"\u98DF\u8150\u961F\u957F\u74E6\u65AF\u514B", "Carrion-Captain Vask", L"\u5C4D\u8089\u968A\u9577\u30F4\u30A1\u30B9\u30AF" }
		,{ "Old Ruins Culvert Camp", L"\u65E7\u9057\u8FF9\u6DB5\u6D1E\u8425\u5730", "Old Ruins Culvert Camp", L"\u65E7\u907A\u8DE1\u306E\u6697\u6E20\u91CE\u55B6\u5730" }
		,{ "Carrion hunters | blocking Tovin's rescue", L"\u98DF\u8150\u730E\u624B\uFF5C\u963B\u65AD\u6258\u6587\u7684\u6551\u63F4", "Carrion hunters | blocking Tovin's rescue", L"\u5C4D\u8089\u72E9\u308A\uFF5C\u30C8\u30F4\u30A3\u30F3\u6551\u51FA\u3092\u59A8\u5BB3\u4E2D" }
		,{ "CLOSING ON THE SEARCHERS", L"\u6B63\u5728\u903C\u8FD1\u641C\u7D22\u961F", "CLOSING ON THE SEARCHERS", L"\u635C\u7D22\u968A\u3078\u63A5\u8FD1\u4E2D" }
		,{ "Discuss Flintstep Search", L"\u5546\u8BAE\u5F17\u6797\u7279\u6B65\u5BB6\u65CF\u641C\u7D22", "Discuss Flintstep Search", L"\u30D5\u30EA\u30F3\u30C8\u30B9\u30C6\u30C3\u30D7\u635C\u7D22\u306B\u3064\u3044\u3066\u8A71\u3059" }
		,{ "Inspect Search Trace", L"\u68C0\u67E5\u641C\u7D22\u8E2A\u8FF9", "Inspect Search Trace", L"\u635C\u7D22\u75D5\u8DE1\u3092\u8ABF\u3079\u308B" }
		,{ "Help Tovin Stand", L"\u6276\u6258\u6587\u8D77\u8EAB", "Help Tovin Stand", L"\u30C8\u30F4\u30A3\u30F3\u3092\u52A9\u3051\u8D77\u3053\u3059" }
		,{ "Check Search Patrol", L"\u67E5\u770B\u641C\u7D22\u5DE1\u903B\u961F", "Check Search Patrol", L"\u635C\u7D22\u5DE1\u56DE\u968A\u3092\u78BA\u8A8D" }
		,{ "TOVIN FLINTSTEP IS MISSING AFTER {source}'S VICTORY. HIS SISTER MARA IS FORMING A FAMILY SEARCH NEAR THE BATTLE SITE.", L"{source}\u83B7\u80DC\u540E\uFF0C\u6258\u6587\u00B7\u5F17\u6797\u7279\u6B65\u4ECD\u4E0B\u843D\u4E0D\u660E\u3002\u4ED6\u7684\u59D0\u59D0\u739B\u62C9\u6B63\u5728\u6218\u573A\u9644\u8FD1\u7EC4\u7EC7\u5BB6\u65CF\u641C\u7D22\u3002", "TOVIN FLINTSTEP IS MISSING AFTER {source}'S VICTORY. HIS SISTER MARA IS FORMING A FAMILY SEARCH NEAR THE BATTLE SITE.", L"{source}\u306E\u52DD\u5229\u5F8C\u3082\u30C8\u30F4\u30A3\u30F3\u30FB\u30D5\u30EA\u30F3\u30C8\u30B9\u30C6\u30C3\u30D7\u306F\u884C\u65B9\u4E0D\u660E\u3060\u3002\u59C9\u30DE\u30FC\u30E9\u304C\u6226\u5834\u4ED8\u8FD1\u3067\u5BB6\u65CF\u635C\u7D22\u968A\u3092\u7DE8\u6210\u3057\u3066\u3044\u308B\u3002" }
		,{ "MARA FLINTSTEP IS SEARCHING THREE TRACES FOR HER MISSING BROTHER TOVIN. INSPECT THE TRACES, ASK MARA FOR A 15-SECOND REPORT TO DIVERT A PATROL, OR TALK TO HER AGAIN TO CALL THE FAMILY BACK.", L"\u739B\u62C9\u6B63\u5728\u6CBF\u4E09\u5904\u8E2A\u8FF9\u5BFB\u627E\u5931\u8E2A\u7684\u5F1F\u5F1F\u6258\u6587\u3002\u68C0\u67E5\u8E2A\u8FF9\u3001\u9886\u53D615\u79D2\u62A5\u544A\u4EE5\u8C03\u52A8\u5DE1\u903B\u961F\uFF0C\u6216\u518D\u6B21\u4EA4\u8C08\u8BA9\u5BB6\u4EBA\u64A4\u56DE\u3002", "MARA FLINTSTEP IS SEARCHING THREE TRACES FOR HER MISSING BROTHER TOVIN. INSPECT THE TRACES, ASK MARA FOR A 15-SECOND REPORT TO DIVERT A PATROL, OR TALK TO HER AGAIN TO CALL THE FAMILY BACK.", L"\u30DE\u30FC\u30E9\u306F\u5F1F\u30C8\u30F4\u30A3\u30F3\u30923\u3064\u306E\u75D5\u8DE1\u304B\u3089\u635C\u3057\u3066\u3044\u308B\u3002\u75D5\u8DE1\u3092\u8ABF\u3079\u308B\u304B\u300115\u79D2\u5831\u544A\u3067\u5DE1\u56DE\u968A\u3092\u56DE\u3059\u304B\u3001\u518D\u5EA6\u8A71\u3057\u3066\u5BB6\u65CF\u3092\u5E30\u9084\u3055\u305B\u3088\u3046\u3002" }
		,{ "THE TRUE TRACE LED TO WOUNDED TOVIN, BUT OLD RUINS SCAVENGERS ARE CLOSING. DEFEAT THEM, THEN PHYSICALLY HELP TOVIN STAND.", L"\u771F\u6B63\u7684\u8E2A\u8FF9\u901A\u5411\u8D1F\u4F24\u7684\u6258\u6587\uFF0C\u4F46\u65E7\u9057\u8FF9\u62FE\u8352\u8005\u6B63\u5728\u903C\u8FD1\u3002\u51FB\u8D25\u4ED6\u4EEC\uFF0C\u7136\u540E\u4EB2\u81EA\u6276\u6258\u6587\u8D77\u8EAB\u3002", "THE TRUE TRACE LED TO WOUNDED TOVIN, BUT OLD RUINS SCAVENGERS ARE CLOSING. DEFEAT THEM, THEN PHYSICALLY HELP TOVIN STAND.", L"\u771F\u306E\u75D5\u8DE1\u306F\u8CA0\u50B7\u3057\u305F\u30C8\u30F4\u30A3\u30F3\u3078\u7D9A\u3044\u3066\u3044\u305F\u304C\u3001\u65E7\u907A\u8DE1\u306E\u6F01\u308A\u5C4B\u304C\u8FEB\u3063\u3066\u3044\u308B\u3002\u5012\u3057\u305F\u5F8C\u3001\u76F4\u63A5\u52A9\u3051\u8D77\u3053\u305B\u3002" }
		,{ "{trace} IS A FALSE LEAD. {remaining} SEARCH TRACE(S) REMAIN.", L"{trace}\u662F\u9519\u8BEF\u7EBF\u7D22\u3002\u8FD8\u5269{remaining}\u5904\u641C\u7D22\u8E2A\u8FF9\u3002", "{trace} IS A FALSE LEAD. {remaining} SEARCH TRACE(S) REMAIN.", L"{trace}\u306F\u5916\u308C\u3060\u3063\u305F\u3002\u6B8B\u308B\u635C\u7D22\u75D5\u8DE1\u306F{remaining}\u304B\u6240\u3002" }
		,{ "THE SCAVENGERS ARE DOWN. TOVIN IS STILL WOUNDED: REACH HIM AND HELP HIM STAND TO COMPLETE THE RESCUE.", L"\u62FE\u8352\u8005\u5DF2\u88AB\u51FB\u8D25\u3002\u6258\u6587\u4ECD\u7136\u8D1F\u4F24\uFF1A\u9760\u8FD1\u5E76\u6276\u4ED6\u8D77\u8EAB\u624D\u80FD\u5B8C\u6210\u6551\u63F4\u3002", "THE SCAVENGERS ARE DOWN. TOVIN IS STILL WOUNDED: REACH HIM AND HELP HIM STAND TO COMPLETE THE RESCUE.", L"\u6F01\u308A\u5C4B\u306F\u5012\u3057\u305F\u3002\u30C8\u30F4\u30A3\u30F3\u306F\u307E\u3060\u8CA0\u50B7\u3057\u3066\u3044\u308B\u3002\u8FD1\u3065\u3044\u3066\u52A9\u3051\u8D77\u3053\u3057\u3001\u6551\u51FA\u3092\u5B8C\u4E86\u305B\u3088\u3002" }
		,{ "THE TRUE TRACE REVEALED TOVIN'S HIDING PLACE AND THE SCAVENGERS CLOSING ON HIM.", L"\u771F\u6B63\u7684\u8E2A\u8FF9\u63ED\u793A\u4E86\u6258\u6587\u7684\u85CF\u8EAB\u5904\uFF0C\u4EE5\u53CA\u6B63\u5728\u903C\u8FD1\u4ED6\u7684\u62FE\u8352\u8005\u3002", "THE TRUE TRACE REVEALED TOVIN'S HIDING PLACE AND THE SCAVENGERS CLOSING ON HIM.", L"\u771F\u306E\u75D5\u8DE1\u304B\u3089\u30C8\u30F4\u30A3\u30F3\u306E\u96A0\u308C\u5834\u6240\u3068\u8FEB\u308B\u6F01\u308A\u5C4B\u304C\u5224\u660E\u3057\u305F\u3002" }
		,{ "THIS SEARCH TRACE WAS ALREADY INSPECTED.", L"\u8FD9\u5904\u641C\u7D22\u8E2A\u8FF9\u5DF2\u7ECF\u68C0\u67E5\u8FC7\u3002", "THIS SEARCH TRACE WAS ALREADY INSPECTED.", L"\u3053\u306E\u635C\u7D22\u75D5\u8DE1\u306F\u8ABF\u67FB\u6E08\u307F\u3060\u3002" }
		,{ "TOVIN'S LOCATION HAS NOT BEEN DISCOVERED YET.", L"\u5C1A\u672A\u53D1\u73B0\u6258\u6587\u7684\u4F4D\u7F6E\u3002", "TOVIN'S LOCATION HAS NOT BEEN DISCOVERED YET.", L"\u30C8\u30F4\u30A3\u30F3\u306E\u5C45\u5834\u6240\u306F\u307E\u3060\u5224\u660E\u3057\u3066\u3044\u306A\u3044\u3002" }
		,{ "THE SCAVENGERS ARE STILL TOO CLOSE. DEFEAT THEM BEFORE HELPING TOVIN STAND.", L"\u62FE\u8352\u8005\u4ECD\u79BB\u5F97\u592A\u8FD1\u3002\u5148\u51FB\u8D25\u4ED6\u4EEC\uFF0C\u518D\u6276\u6258\u6587\u8D77\u8EAB\u3002", "THE SCAVENGERS ARE STILL TOO CLOSE. DEFEAT THEM BEFORE HELPING TOVIN STAND.", L"\u6F01\u308A\u5C4B\u304C\u307E\u3060\u8FD1\u3059\u304E\u308B\u3002\u5148\u306B\u5012\u3057\u3066\u304B\u3089\u30C8\u30F4\u30A3\u30F3\u3092\u52A9\u3051\u8D77\u3053\u305B\u3002" }
		,{ "THE FLINTSTEP SEARCH IS ALREADY OVER.", L"\u5F17\u6797\u7279\u6B65\u5BB6\u65CF\u641C\u7D22\u5DF2\u7ECF\u7ED3\u675F\u3002", "THE FLINTSTEP SEARCH IS ALREADY OVER.", L"\u30D5\u30EA\u30F3\u30C8\u30B9\u30C6\u30C3\u30D7\u635C\u7D22\u306F\u3059\u3067\u306B\u7D42\u4E86\u3057\u305F\u3002" }
		,{ "MARA GAVE YOU A 15-SECOND FIELD REPORT. FIND AN ALLIED PATROL TO DIVERT IT FROM ROAD DUTY, OR TALK TO MARA AGAIN TO CALL THE FAMILY BACK AND ABANDON TOVIN.", L"\u739B\u62C9\u4EA4\u7ED9\u4F60\u4E00\u4EFD15\u79D2\u73B0\u573A\u62A5\u544A\u3002\u627E\u5230\u53CB\u65B9\u5DE1\u903B\u961F\u8BA9\u5176\u6682\u79BB\u9053\u8DEF\u6267\u52E4\uFF1B\u6216\u518D\u6B21\u4EA4\u8C08\uFF0C\u8BA9\u5BB6\u4EBA\u64A4\u56DE\u5E76\u653E\u5F03\u6258\u6587\u3002", "MARA GAVE YOU A 15-SECOND FIELD REPORT. FIND AN ALLIED PATROL TO DIVERT IT FROM ROAD DUTY, OR TALK TO MARA AGAIN TO CALL THE FAMILY BACK AND ABANDON TOVIN.", L"\u30DE\u30FC\u30E9\u304B\u308915\u79D2\u306E\u73FE\u5834\u5831\u544A\u3092\u53D7\u3051\u53D6\u3063\u305F\u3002\u5473\u65B9\u5DE1\u56DE\u968A\u3092\u8857\u9053\u4EFB\u52D9\u304B\u3089\u56DE\u3059\u304B\u3001\u518D\u5EA6\u8A71\u3057\u3066\u5BB6\u65CF\u3092\u5E30\u9084\u3055\u305B\u30C8\u30F4\u30A3\u30F3\u3092\u8AE6\u3081\u308B\u304B\u9078\u3079\u3002" }
		,{ "MARA'S FIELD REPORT EXPIRED BEFORE YOU REACHED A PATROL. THE FAMILY CONTINUES THE SEARCH WITHOUT SUPPORT.", L"\u5DE1\u903B\u961F\u6536\u5230\u524D\uFF0C\u739B\u62C9\u7684\u73B0\u573A\u62A5\u544A\u5DF2\u7ECF\u5931\u6548\u3002\u5BB6\u4EBA\u5C06\u5728\u6CA1\u6709\u652F\u63F4\u7684\u60C5\u51B5\u4E0B\u7EE7\u7EED\u641C\u7D22\u3002", "MARA'S FIELD REPORT EXPIRED BEFORE YOU REACHED A PATROL. THE FAMILY CONTINUES THE SEARCH WITHOUT SUPPORT.", L"\u5DE1\u56DE\u968A\u3078\u5C4A\u3051\u308B\u524D\u306B\u5831\u544A\u306F\u5931\u52B9\u3057\u305F\u3002\u5BB6\u65CF\u306F\u652F\u63F4\u306A\u3057\u3067\u635C\u7D22\u3092\u7D9A\u3051\u308B\u3002" }
		,{ "{patrol} ACCEPTED MARA'S REPORT AND LEFT ROAD DUTY TO SEARCH THE THREE TRACES. PATROL COVERAGE FELL WHILE THE FAMILY HOLDS BACK.", L"{patrol}\u63A5\u53D7\u4E86\u739B\u62C9\u7684\u62A5\u544A\uFF0C\u79BB\u5F00\u9053\u8DEF\u6267\u52E4\u53BB\u68C0\u67E5\u4E09\u5904\u8E2A\u8FF9\u3002\u5BB6\u4EBA\u5728\u540E\u65B9\u7B49\u5F85\uFF0C\u5DE1\u903B\u8986\u76D6\u7387\u4E0B\u964D\u3002", "{patrol} ACCEPTED MARA'S REPORT AND LEFT ROAD DUTY TO SEARCH THE THREE TRACES. PATROL COVERAGE FELL WHILE THE FAMILY HOLDS BACK.", L"{patrol}\u306F\u5831\u544A\u3092\u53D7\u3051\u3001\u8857\u9053\u4EFB\u52D9\u3092\u96E2\u308C\u30663\u3064\u306E\u75D5\u8DE1\u3092\u635C\u7D22\u3059\u308B\u3002\u5BB6\u65CF\u306F\u5F8C\u65B9\u306B\u7559\u307E\u308A\u3001\u5DE1\u56DE\u7BC4\u56F2\u306F\u4F4E\u4E0B\u3057\u305F\u3002" }
		,{ "MARA'S 15-SECOND FIELD REPORT EXPIRED. NO PATROL WAS DIVERTED; THE FAMILY CONTINUES THE SEARCH ALONE.", L"\u739B\u62C9\u768415\u79D2\u73B0\u573A\u62A5\u544A\u5DF2\u7ECF\u5931\u6548\u3002\u6CA1\u6709\u5DE1\u903B\u961F\u88AB\u8C03\u52A8\uFF1B\u5BB6\u4EBA\u72EC\u81EA\u7EE7\u7EED\u641C\u7D22\u3002", "MARA'S 15-SECOND FIELD REPORT EXPIRED. NO PATROL WAS DIVERTED; THE FAMILY CONTINUES THE SEARCH ALONE.", L"\u30DE\u30FC\u30E9\u306E15\u79D2\u73FE\u5834\u5831\u544A\u306F\u5931\u52B9\u3057\u305F\u3002\u5DE1\u56DE\u968A\u306F\u56DE\u3055\u308C\u305A\u3001\u5BB6\u65CF\u3060\u3051\u3067\u635C\u7D22\u3092\u7D9A\u3051\u308B\u3002" }
		,{ "YOU RETURNED TOVIN FLINTSTEP TO MARA. FLINTSTEP TRUST {trust}; IRONFORD PRESSURE AND OLD RUINS ROAD DANGER FELL.", L"\u4F60\u5C06\u6258\u6587\u5E26\u56DE\u739B\u62C9\u8EAB\u8FB9\u3002\u5F17\u6797\u7279\u6B65\u5BB6\u65CF\u4FE1\u4EFB{trust}\uFF1B\u94C1\u7089\u57CE\u538B\u529B\u4E0E\u65E7\u9057\u8FF9\u9053\u8DEF\u5371\u9669\u4E0B\u964D\u3002", "YOU RETURNED TOVIN FLINTSTEP TO MARA. FLINTSTEP TRUST {trust}; IRONFORD PRESSURE AND OLD RUINS ROAD DANGER FELL.", L"\u30C8\u30F4\u30A3\u30F3\u3092\u30DE\u30FC\u30E9\u306E\u5143\u3078\u623B\u3057\u305F\u3002\u4FE1\u983C{trust}\u3002\u8857\u306E\u5727\u529B\u3068\u65E7\u907A\u8DE1\u8857\u9053\u306E\u5371\u967A\u304C\u4F4E\u4E0B\u3057\u305F\u3002" }
		,{ "THE DIVERTED PATROL RETURNED TOVIN ALIVE. FLINTSTEP TRUST {trust}; THE ROAD IS SAFER, BUT PATROL COVERAGE WAS SPENT ON THE SEARCH.", L"\u8C03\u6765\u7684\u5DE1\u903B\u961F\u5C06\u6258\u6587\u6D3B\u7740\u5E26\u56DE\u3002\u5BB6\u65CF\u4FE1\u4EFB{trust}\uFF1B\u9053\u8DEF\u66F4\u5B89\u5168\uFF0C\u4F46\u641C\u7D22\u6D88\u8017\u4E86\u5DE1\u903B\u8986\u76D6\u3002", "THE DIVERTED PATROL RETURNED TOVIN ALIVE. FLINTSTEP TRUST {trust}; THE ROAD IS SAFER, BUT PATROL COVERAGE WAS SPENT ON THE SEARCH.", L"\u56DE\u3055\u308C\u305F\u5DE1\u56DE\u968A\u304C\u30C8\u30F4\u30A3\u30F3\u3092\u751F\u9084\u3055\u305B\u305F\u3002\u4FE1\u983C{trust}\u3002\u8857\u9053\u306F\u5B89\u5168\u306B\u306A\u3063\u305F\u304C\u5DE1\u56DE\u7BC4\u56F2\u3092\u6D88\u8CBB\u3057\u305F\u3002" }
		,{ "MARA'S FAMILY FOUND TOVIN WITHOUT THE PLAYER. FLINTSTEP TRUST {trust}; THE WORLD ACTED WHILE YOU WERE ELSEWHERE.", L"\u739B\u62C9\u7684\u5BB6\u4EBA\u5728\u73A9\u5BB6\u7F3A\u5E2D\u65F6\u627E\u5230\u4E86\u6258\u6587\u3002\u5BB6\u65CF\u4FE1\u4EFB{trust}\uFF1B\u4F60\u4E0D\u5728\u573A\u65F6\u4E16\u754C\u4ECD\u5728\u884C\u52A8\u3002", "MARA'S FAMILY FOUND TOVIN WITHOUT THE PLAYER. FLINTSTEP TRUST {trust}; THE WORLD ACTED WHILE YOU WERE ELSEWHERE.", L"\u5BB6\u65CF\u306F\u30D7\u30EC\u30A4\u30E4\u30FC\u4E0D\u5728\u306E\u307E\u307E\u30C8\u30F4\u30A3\u30F3\u3092\u767A\u898B\u3057\u305F\u3002\u4FE1\u983C{trust}\u3002\u5225\u306E\u5834\u6240\u3067\u3082\u4E16\u754C\u306F\u52D5\u3044\u305F\u3002" }
		,{ "YOU CALLED MARA'S FAMILY BACK BEFORE THEY WERE HURT, BUT TOVIN REMAINS MISSING. FLINTSTEP TRUST {trust}; IRONFORD PRESSURE AND ROAD DANGER INCREASED.", L"\u4F60\u5728\u5BB6\u4EBA\u53D7\u4F24\u524D\u8BA9\u4ED6\u4EEC\u64A4\u56DE\uFF0C\u4F46\u6258\u6587\u4ECD\u7136\u5931\u8E2A\u3002\u5BB6\u65CF\u4FE1\u4EFB{trust}\uFF1B\u94C1\u7089\u57CE\u538B\u529B\u548C\u9053\u8DEF\u5371\u9669\u4E0A\u5347\u3002", "YOU CALLED MARA'S FAMILY BACK BEFORE THEY WERE HURT, BUT TOVIN REMAINS MISSING. FLINTSTEP TRUST {trust}; IRONFORD PRESSURE AND ROAD DANGER INCREASED.", L"\u5BB6\u65CF\u304C\u50B7\u3064\u304F\u524D\u306B\u5E30\u9084\u3055\u305B\u305F\u304C\u30C8\u30F4\u30A3\u30F3\u306F\u884C\u65B9\u4E0D\u660E\u3060\u3002\u4FE1\u983C{trust}\u3002\u8857\u306E\u5727\u529B\u3068\u5371\u967A\u5EA6\u304C\u4E0A\u6607\u3057\u305F\u3002" }
		,{ "THE FLINTSTEP SEARCH FAILED AND TOVIN WAS LOST. FLINTSTEP TRUST {trust}; IRONFORD SECURITY FELL WHILE ROAD DANGER AND QUEST PRESSURE ROSE.", L"\u641C\u7D22\u5931\u8D25\uFF0C\u6258\u6587\u5931\u8E2A\u672A\u5F52\u3002\u5BB6\u65CF\u4FE1\u4EFB{trust}\uFF1B\u94C1\u7089\u57CE\u6CBB\u5B89\u4E0B\u964D\uFF0C\u9053\u8DEF\u5371\u9669\u4E0E\u4EFB\u52A1\u538B\u529B\u4E0A\u5347\u3002", "THE FLINTSTEP SEARCH FAILED AND TOVIN WAS LOST. FLINTSTEP TRUST {trust}; IRONFORD SECURITY FELL WHILE ROAD DANGER AND QUEST PRESSURE ROSE.", L"\u635C\u7D22\u306F\u5931\u6557\u3057\u30C8\u30F4\u30A3\u30F3\u306F\u5931\u308F\u308C\u305F\u3002\u4FE1\u983C{trust}\u3002\u6CBB\u5B89\u304C\u4F4E\u4E0B\u3057\u8857\u9053\u5371\u967A\u5EA6\u3068\u4F9D\u983C\u5727\u529B\u304C\u4E0A\u6607\u3057\u305F\u3002" }
		,{ "ONE NAMED SCOUT IS MISSING. CHECK THREE PHYSICAL TRACES, CARRY MARA'S 15-SECOND REPORT TO A PATROL, OR CALL THE FAMILY BACK.", L"\u4E00\u540D\u5177\u540D\u65A5\u5019\u5931\u8E2A\u3002\u68C0\u67E5\u4E09\u5904\u5B9E\u4F53\u8E2A\u8FF9\uFF0C\u5C06\u739B\u62C9\u768415\u79D2\u62A5\u544A\u4EA4\u7ED9\u5DE1\u903B\u961F\uFF0C\u6216\u8BA9\u5BB6\u4EBA\u64A4\u56DE\u3002", "ONE NAMED SCOUT IS MISSING. CHECK THREE PHYSICAL TRACES, CARRY MARA'S 15-SECOND REPORT TO A PATROL, OR CALL THE FAMILY BACK.", L"\u540D\u306E\u3042\u308B\u65A5\u50191\u540D\u304C\u884C\u65B9\u4E0D\u660E\u3060\u30023\u3064\u306E\u75D5\u8DE1\u3092\u8ABF\u3079\u300115\u79D2\u5831\u544A\u3092\u5DE1\u56DE\u968A\u3078\u904B\u3076\u304B\u5BB6\u65CF\u3092\u5E30\u9084\u3055\u305B\u3088\u3046\u3002" }
		,{ "NAMED FAMILY SEARCH", L"\u5177\u540D\u4EB2\u5C5E\u641C\u7D22", "NAMED FAMILY SEARCH", L"\u540D\u306E\u3042\u308B\u5BB6\u65CF\u635C\u7D22" }
		,{ "PHYSICAL SEARCH TRACE", L"\u5B9E\u4F53\u641C\u7D22\u8E2A\u8FF9", "PHYSICAL SEARCH TRACE", L"\u73FE\u5834\u306E\u635C\u7D22\u75D5\u8DE1" }
		,{ "MISSING NAMED SCOUT", L"\u5931\u8E2A\u7684\u5177\u540D\u65A5\u5019", "MISSING NAMED SCOUT", L"\u884C\u65B9\u4E0D\u660E\u306E\u65A5\u5019" }
		,{ "TOVIN RESCUE THREAT", L"\u6258\u6587\u6551\u63F4\u5A01\u80C1", "TOVIN RESCUE THREAT", L"\u30C8\u30F4\u30A3\u30F3\u6551\u51FA\u306E\u8105\u5A01" }
		,{ "DIVERTED SEARCH PATROL", L"\u8C03\u6765\u7684\u641C\u7D22\u5DE1\u903B\u961F", "DIVERTED SEARCH PATROL", L"\u56DE\u3055\u308C\u305F\u635C\u7D22\u5DE1\u56DE\u968A" }
		,{ "SEARCHING FOR TOVIN / {clues}/3 TRACES CHECKED / REPORT {report}S / FAILURE {seconds}S", L"\u5BFB\u627E\u6258\u6587\uFF0F\u5DF2\u67E5{clues}/3\u5904\uFF0F\u62A5\u544A{report}\u79D2\uFF0F\u5931\u8D25{seconds}\u79D2", "SEARCHING FOR TOVIN / {clues}/3 TRACES CHECKED / REPORT {report}S / FAILURE {seconds}S", L"\u30C8\u30F4\u30A3\u30F3\u635C\u7D22\uFF0F\u75D5\u8DE1{clues}/3\uFF0F\u5831\u544A{report}\u79D2\uFF0F\u5931\u6557\u307E\u3067{seconds}\u79D2" }
		,{ "SEARCHING FOR TOVIN / {clues}/3 TRACES CHECKED / FAILURE {seconds}S", L"\u5BFB\u627E\u6258\u6587\uFF0F\u5DF2\u67E5{clues}/3\u5904\uFF0F\u5931\u8D25{seconds}\u79D2", "SEARCHING FOR TOVIN / {clues}/3 TRACES CHECKED / FAILURE {seconds}S", L"\u30C8\u30F4\u30A3\u30F3\u635C\u7D22\uFF0F\u75D5\u8DE1{clues}/3\uFF0F\u5931\u6557\u307E\u3067{seconds}\u79D2" }
		,{ "SEARCH TRACE INSPECTED", L"\u641C\u7D22\u8E2A\u8FF9\u5DF2\u68C0\u67E5", "SEARCH TRACE INSPECTED", L"\u635C\u7D22\u75D5\u8DE1\u3092\u8ABF\u67FB\u6E08\u307F" }
		,{ "TOVIN FOUND / SCAVENGERS BLOCK RESCUE", L"\u5DF2\u627E\u5230\u6258\u6587\uFF0F\u62FE\u8352\u8005\u963B\u65AD\u6551\u63F4", "TOVIN FOUND / SCAVENGERS BLOCK RESCUE", L"\u30C8\u30F4\u30A3\u30F3\u767A\u898B\uFF0F\u6F01\u308A\u5C4B\u304C\u6551\u51FA\u3092\u59A8\u5BB3" }
		,{ "TOVIN SAFE / HELP HIM STAND", L"\u6258\u6587\u5DF2\u5B89\u5168\uFF0F\u6276\u4ED6\u8D77\u8EAB", "TOVIN SAFE / HELP HIM STAND", L"\u30C8\u30F4\u30A3\u30F3\u5B89\u5168\uFF0F\u52A9\u3051\u8D77\u3053\u305B" }
		,{ "SCAVENGERS CLOSING ON TOVIN'S SEARCHERS", L"\u62FE\u8352\u8005\u6B63\u5728\u903C\u8FD1\u6258\u6587\u7684\u641C\u7D22\u961F", "SCAVENGERS CLOSING ON TOVIN'S SEARCHERS", L"\u6F01\u308A\u5C4B\u304C\u635C\u7D22\u968A\u3078\u63A5\u8FD1\u4E2D" }
		,{ "DIVERTED FROM ROAD DUTY / {clues}/3 TRACES CHECKED / {seconds}S", L"\u5DF2\u79BB\u5F00\u9053\u8DEF\u6267\u52E4\uFF0F\u5DF2\u67E5{clues}/3\u5904\uFF0F{seconds}\u79D2", "DIVERTED FROM ROAD DUTY / {clues}/3 TRACES CHECKED / {seconds}S", L"\u8857\u9053\u4EFB\u52D9\u304B\u3089\u8EE2\u7528\uFF0F\u75D5\u8DE1{clues}/3\uFF0F{seconds}\u79D2" }
		,{ "TOVIN {clues}/3 / {seconds}S", L"\u6258\u6587{clues}/3\uFF0F{seconds}\u79D2", "TOVIN {clues}/3 / {seconds}S", L"\u30C8\u30F4\u30A3\u30F3{clues}/3\uFF0F{seconds}\u79D2" }
		,{ "TRACE CHECKED", L"\u8E2A\u8FF9\u5DF2\u67E5", "TRACE CHECKED", L"\u75D5\u8DE1\u8ABF\u67FB\u6E08\u307F" }
		,{ "CHECK TRACE", L"\u68C0\u67E5\u8E2A\u8FF9", "CHECK TRACE", L"\u75D5\u8DE1\u3092\u8ABF\u67FB" }
		,{ "TOVIN BLOCKED", L"\u6258\u6587\u53D7\u963B", "TOVIN BLOCKED", L"\u30C8\u30F4\u30A3\u30F3\u6551\u51FA\u963B\u5BB3" }
		,{ "HELP TOVIN", L"\u5E2E\u52A9\u6258\u6587", "HELP TOVIN", L"\u30C8\u30F4\u30A3\u30F3\u3092\u6551\u52A9" }
		,{ "RESCUE THREAT", L"\u6551\u63F4\u5A01\u80C1", "RESCUE THREAT", L"\u6551\u51FA\u306E\u8105\u5A01" }
		,{ "SEARCH PATROL {clues}/3", L"\u641C\u7D22\u5DE1\u903B{clues}/3", "SEARCH PATROL {clues}/3", L"\u635C\u7D22\u5DE1\u56DE{clues}/3" }
		,{ "ASK MARA FOR A 15-SECOND FIELD REPORT", L"\u5411\u739B\u62C9\u7D22\u53D615\u79D2\u73B0\u573A\u62A5\u544A", "ASK MARA FOR A 15-SECOND FIELD REPORT", L"\u30DE\u30FC\u30E9\u304B\u308915\u79D2\u73FE\u5834\u5831\u544A\u3092\u53D7\u3051\u53D6\u308B" }
		,{ "CALL THE FAMILY BACK AND ABANDON TOVIN", L"\u8BA9\u5BB6\u4EBA\u64A4\u56DE\u5E76\u653E\u5F03\u6258\u6587", "CALL THE FAMILY BACK AND ABANDON TOVIN", L"\u5BB6\u65CF\u3092\u5E30\u9084\u3055\u305B\u30C8\u30F4\u30A3\u30F3\u3092\u8AE6\u3081\u308B" }
		,{ "INSPECT TOVIN'S SEARCH TRACE", L"\u68C0\u67E5\u6258\u6587\u7684\u641C\u7D22\u8E2A\u8FF9", "INSPECT TOVIN'S SEARCH TRACE", L"\u30C8\u30F4\u30A3\u30F3\u306E\u635C\u7D22\u75D5\u8DE1\u3092\u8ABF\u3079\u308B" }
		,{ "CHECK INSPECTED SEARCH TRACE", L"\u67E5\u770B\u5DF2\u68C0\u67E5\u7684\u641C\u7D22\u8E2A\u8FF9", "CHECK INSPECTED SEARCH TRACE", L"\u8ABF\u67FB\u6E08\u307F\u306E\u635C\u7D22\u75D5\u8DE1\u3092\u78BA\u8A8D" }
		,{ "DEFEAT SCAVENGERS BEFORE RESCUE", L"\u6551\u63F4\u524D\u5148\u51FB\u8D25\u62FE\u8352\u8005", "DEFEAT SCAVENGERS BEFORE RESCUE", L"\u6551\u51FA\u524D\u306B\u6F01\u308A\u5C4B\u3092\u5012\u3059" }
		,{ "CHECK DIVERTED SEARCH PATROL", L"\u67E5\u770B\u8C03\u6765\u7684\u641C\u7D22\u5DE1\u903B\u961F", "CHECK DIVERTED SEARCH PATROL", L"\u56DE\u3055\u308C\u305F\u635C\u7D22\u5DE1\u56DE\u968A\u3092\u78BA\u8A8D" }
		,{ "HAND MARA'S FIELD REPORT TO PATROL", L"\u5C06\u739B\u62C9\u7684\u73B0\u573A\u62A5\u544A\u4EA4\u7ED9\u5DE1\u903B\u961F", "HAND MARA'S FIELD REPORT TO PATROL", L"\u30DE\u30FC\u30E9\u306E\u73FE\u5834\u5831\u544A\u3092\u5DE1\u56DE\u968A\u3078\u6E21\u3059" }
		,{ "THE FLINTSTEP SEARCH STATE CHANGED.", L"\u5F17\u6797\u7279\u6B65\u5BB6\u65CF\u641C\u7D22\u72B6\u6001\u5DF2\u6539\u53D8\u3002", "THE FLINTSTEP SEARCH STATE CHANGED.", L"\u30D5\u30EA\u30F3\u30C8\u30B9\u30C6\u30C3\u30D7\u635C\u7D22\u306E\u72B6\u6CC1\u304C\u5909\u5316\u3057\u305F\u3002" }
		,{ "FIELD REPORT ISSUED - FAMILY STILL SEARCHING", L"\u73B0\u573A\u62A5\u544A\u5DF2\u53D1\u51FA\uFF0D\u5BB6\u4EBA\u4ECD\u5728\u641C\u7D22", "FIELD REPORT ISSUED - FAMILY STILL SEARCHING", L"\u73FE\u5834\u5831\u544A\u767A\u884C\u6E08\u307F\uFF0D\u5BB6\u65CF\u306F\u635C\u7D22\u4E2D" }
		,{ "FIELD REPORT EXPIRED - FAMILY SEARCHING ALONE", L"\u73B0\u573A\u62A5\u544A\u5DF2\u5931\u6548\uFF0D\u5BB6\u4EBA\u72EC\u81EA\u641C\u7D22", "FIELD REPORT EXPIRED - FAMILY SEARCHING ALONE", L"\u5831\u544A\u5931\u52B9\uFF0D\u5BB6\u65CF\u3060\u3051\u3067\u635C\u7D22\u4E2D" }
		,{ "PATROL TOOK OVER - FAMILY HOLDING BACK", L"\u5DE1\u903B\u961F\u5DF2\u63A5\u7BA1\uFF0D\u5BB6\u4EBA\u5728\u540E\u65B9\u7B49\u5F85", "PATROL TOOK OVER - FAMILY HOLDING BACK", L"\u5DE1\u56DE\u968A\u304C\u5F15\u7D99\u304E\uFF0D\u5BB6\u65CF\u306F\u5F8C\u65B9\u5F85\u6A5F" }
		,{ "DIVERTED TO FLINTSTEP SEARCH", L"\u5DF2\u8C03\u5F80\u5F17\u6797\u7279\u6B65\u5BB6\u65CF\u641C\u7D22", "DIVERTED TO FLINTSTEP SEARCH", L"\u30D5\u30EA\u30F3\u30C8\u30B9\u30C6\u30C3\u30D7\u635C\u7D22\u3078\u8EE2\u7528" }
		,{ "TOVIN FOUND - SCAVENGERS BLOCK THE RESCUE", L"\u5DF2\u627E\u5230\u6258\u6587\uFF0D\u62FE\u8352\u8005\u963B\u65AD\u6551\u63F4", "TOVIN FOUND - SCAVENGERS BLOCK THE RESCUE", L"\u30C8\u30F4\u30A3\u30F3\u767A\u898B\uFF0D\u6F01\u308A\u5C4B\u304C\u6551\u51FA\u3092\u59A8\u5BB3" }
		,{ "WOUNDED - SCAVENGERS CLOSE BY", L"\u8D1F\u4F24\uFF0D\u62FE\u8352\u8005\u5C31\u5728\u9644\u8FD1", "WOUNDED - SCAVENGERS CLOSE BY", L"\u8CA0\u50B7\uFF0D\u6F01\u308A\u5C4B\u304C\u63A5\u8FD1\u4E2D" }
		,{ "SAFE - HELP TOVIN STAND", L"\u5B89\u5168\uFF0D\u6276\u6258\u6587\u8D77\u8EAB", "SAFE - HELP TOVIN STAND", L"\u5B89\u5168\uFF0D\u30C8\u30F4\u30A3\u30F3\u3092\u52A9\u3051\u8D77\u3053\u305B" }
		,{ "SAFE - SEARCHERS REACHING TOVIN", L"\u5B89\u5168\uFF0D\u641C\u7D22\u961F\u6B63\u5728\u63A5\u8FD1\u6258\u6587", "SAFE - SEARCHERS REACHING TOVIN", L"\u5B89\u5168\uFF0D\u635C\u7D22\u968A\u304C\u30C8\u30F4\u30A3\u30F3\u3078\u63A5\u8FD1\u4E2D" }
		,{ "PATROL INSPECTING SEARCH TRACES", L"\u5DE1\u903B\u961F\u6B63\u5728\u68C0\u67E5\u641C\u7D22\u8E2A\u8FF9", "PATROL INSPECTING SEARCH TRACES", L"\u5DE1\u56DE\u968A\u304C\u635C\u7D22\u75D5\u8DE1\u3092\u8ABF\u67FB\u4E2D" }
		,{ "FAMILY INSPECTING SEARCH TRACES", L"\u5BB6\u4EBA\u6B63\u5728\u68C0\u67E5\u641C\u7D22\u8E2A\u8FF9", "FAMILY INSPECTING SEARCH TRACES", L"\u5BB6\u65CF\u304C\u635C\u7D22\u75D5\u8DE1\u3092\u8ABF\u67FB\u4E2D" }
		,{ "PATROL ENGAGING TOVIN'S SCAVENGERS", L"\u5DE1\u903B\u961F\u6B63\u5728\u4EA4\u6218\u4EE5\u6551\u63F4\u6258\u6587", "PATROL ENGAGING TOVIN'S SCAVENGERS", L"\u5DE1\u56DE\u968A\u304C\u30C8\u30F4\u30A3\u30F3\u6551\u51FA\u306E\u6575\u3068\u4EA4\u6226\u4E2D" }
		,{ "FAMILY STANDING BETWEEN TOVIN AND SCAVENGERS", L"\u5BB6\u4EBA\u6321\u5728\u6258\u6587\u4E0E\u62FE\u8352\u8005\u4E4B\u95F4", "FAMILY STANDING BETWEEN TOVIN AND SCAVENGERS", L"\u5BB6\u65CF\u304C\u30C8\u30F4\u30A3\u30F3\u3068\u6F01\u308A\u5C4B\u306E\u9593\u3092\u5B88\u3063\u3066\u3044\u308B" }
		,{ "Old Ruins Watchfire Council", L"\u65E7\u9057\u8FF9\u9884\u8B66\u5854\u8BAE\u4E8B\u56E2", "Old Ruins Watchfire Council", L"\u65E7\u907A\u8DE1\u306E\u8B66\u6212\u5854\u8A55\u8B70\u4F1A" }
		,{ "Engineer-Captain Elian Voss", L"\u5DE5\u7A0B\u961F\u957F\u4F0A\u5229\u5B89\u00B7\u6C83\u65AF", "Engineer-Captain Elian Voss", L"\u5DE5\u5175\u968A\u9577\u30A4\u30EA\u30A2\u30F3\u30FB\u30F4\u30A9\u30B9" }
		,{ "Ironford-Greenfall Joint Works", L"\u94C1\u7089\u57CE\u2014\u7EFF\u843D\u9547\u8054\u5408\u5DE5\u7A0B\u961F", "Ironford-Greenfall Joint Works", L"\u30A2\u30A4\u30A2\u30F3\u30D5\u30A9\u30FC\u30C9\u30FB\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u5171\u540C\u5DE5\u5175\u968A" }
		,{ "Two oil crews | three approaches | one permanent blind spot", L"\u4E24\u652F\u71C3\u6CB9\u73ED\u7EC4\uFF5C\u4E09\u6761\u63A5\u8FD1\u8DEF\u7EBF\uFF5C\u5FC5\u7559\u4E00\u5904\u6C38\u4E45\u76F2\u533A", "Two oil crews | three approaches | one permanent blind spot", L"\u6CB9\u73ED2\u968A\uFF5C\u9032\u5165\u8DEF3\u672C\uFF5C\u6052\u4E45\u7684\u306A\u6B7B\u89D21\u304B\u6240" }
		,{ "Trade Road Watchfire", L"\u5546\u8DEF\u70FD\u706B\u5854", "Trade Road Watchfire", L"\u4EA4\u6613\u8DEF\u306E\u70FD\u706B\u53F0" }
		,{ "Greenfall Approach Bell", L"\u7EFF\u843D\u9547\u5165\u53E3\u8B66\u949F", "Greenfall Approach Bell", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u9032\u5165\u8DEF\u306E\u8B66\u9418" }
		,{ "Old Ruins Mouth Beacon", L"\u65E7\u9057\u8FF9\u5165\u53E3\u4FE1\u6807", "Old Ruins Mouth Beacon", L"\u65E7\u907A\u8DE1\u5165\u53E3\u306E\u6A19\u706B" }
		,{ "Old Ruins Warning Site", L"\u65E7\u9057\u8FF9\u9884\u8B66\u5DE5\u5730", "Old Ruins Warning Site", L"\u65E7\u907A\u8DE1\u306E\u8B66\u6212\u8A2D\u5099\u4E88\u5B9A\u5730" }
		,{ "Old Ruins Joint Warning Works", L"\u65E7\u9057\u8FF9\u8054\u5408\u9884\u8B66\u5DE5\u7A0B", "Old Ruins Joint Warning Works", L"\u65E7\u907A\u8DE1\u5171\u540C\u8B66\u6212\u5DE5\u4E8B" }
		,{ "Fixed warning infrastructure | covers TRADE ROAD", L"\u56FA\u5B9A\u9884\u8B66\u8BBE\u65BD\uFF5C\u8986\u76D6\u5546\u8DEF", "Fixed warning infrastructure | covers TRADE ROAD", L"\u56FA\u5B9A\u8B66\u6212\u8A2D\u5099\uFF5C\u4EA4\u6613\u8DEF\u3092\u76E3\u8996" }
		,{ "Fixed warning infrastructure | covers GREENFALL APPROACH", L"\u56FA\u5B9A\u9884\u8B66\u8BBE\u65BD\uFF5C\u8986\u76D6\u7EFF\u843D\u9547\u5165\u53E3", "Fixed warning infrastructure | covers GREENFALL APPROACH", L"\u56FA\u5B9A\u8B66\u6212\u8A2D\u5099\uFF5C\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u9032\u5165\u8DEF\u3092\u76E3\u8996" }
		,{ "Fixed warning infrastructure | covers OLD RUINS MOUTH", L"\u56FA\u5B9A\u9884\u8B66\u8BBE\u65BD\uFF5C\u8986\u76D6\u65E7\u9057\u8FF9\u5165\u53E3", "Fixed warning infrastructure | covers OLD RUINS MOUTH", L"\u56FA\u5B9A\u8B66\u6212\u8A2D\u5099\uFF5C\u65E7\u907A\u8DE1\u5165\u53E3\u3092\u76E3\u8996" }
		,{ "Ash-Knife Watchfire Saboteurs", L"\u7070\u5203\u70FD\u706B\u7834\u574F\u961F", "Ash-Knife Watchfire Saboteurs", L"\u7070\u5203\u306E\u70FD\u706B\u53F0\u7834\u58CA\u968A" }
		,{ "Soot-Cut Rell", L"\u70DF\u75D5\u00B7\u96F7\u5C14", "Soot-Cut Rell", L"\u7164\u50B7\u306E\u30EC\u30EB" }
		,{ "Old Ruins Smuggler Cells", L"\u65E7\u9057\u8FF9\u8D70\u79C1\u56E2\u4F19", "Old Ruins Smuggler Cells", L"\u65E7\u907A\u8DE1\u306E\u5BC6\u8F38\u7D44\u7E54" }
		,{ "Infrastructure counterattack | extinguish first flame", L"\u8BBE\u65BD\u53CD\u51FB\u884C\u52A8\uFF5C\u6251\u706D\u7B2C\u4E00\u5EA7\u70FD\u706B", "Infrastructure counterattack | extinguish first flame", L"\u65BD\u8A2D\u3078\u306E\u53CD\u6483\uFF5C\u6700\u521D\u306E\u706B\u3092\u6D88\u305B" }
		,{ "Watchfire Council", L"\u70FD\u706B\u8BAE\u4E8B\u56E2", "Watchfire Council", L"\u70FD\u706B\u8A55\u8B70\u4F1A" }
		,{ "Road Watchfire", L"\u5546\u8DEF\u70FD\u706B", "Road Watchfire", L"\u4EA4\u6613\u8DEF\u306E\u70FD\u706B" }
		,{ "Greenfall Bell", L"\u7EFF\u843D\u8B66\u949F", "Greenfall Bell", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u306E\u8B66\u9418" }
		,{ "Ruins Beacon", L"\u9057\u8FF9\u4FE1\u6807", "Ruins Beacon", L"\u907A\u8DE1\u306E\u6A19\u706B" }
		,{ "Ash-Knife Saboteurs", L"\u7070\u5203\u7834\u574F\u961F", "Ash-Knife Saboteurs", L"\u7070\u5203\u306E\u7834\u58CA\u968A" }
		,{ "TRADE ROAD", L"\u5546\u8DEF", "TRADE ROAD", L"\u4EA4\u6613\u8DEF" }
		,{ "GREENFALL APPROACH", L"\u7EFF\u843D\u9547\u5165\u53E3", "GREENFALL APPROACH", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u9032\u5165\u8DEF" }
		,{ "OLD RUINS MOUTH", L"\u65E7\u9057\u8FF9\u5165\u53E3", "OLD RUINS MOUTH", L"\u65E7\u907A\u8DE1\u5165\u53E3" }
		,{ "UNKNOWN APPROACH", L"\u672A\u77E5\u63A5\u8FD1\u8DEF\u7EBF", "UNKNOWN APPROACH", L"\u4E0D\u660E\u306A\u9032\u5165\u8DEF" }
		,{ "TRADE ROAD + GREENFALL", L"\u5546\u8DEF\uFF0B\u7EFF\u843D\u9547", "TRADE ROAD + GREENFALL", L"\u4EA4\u6613\u8DEF\uFF0B\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB" }
		,{ "TRADE ROAD + OLD RUINS", L"\u5546\u8DEF\uFF0B\u65E7\u9057\u8FF9", "TRADE ROAD + OLD RUINS", L"\u4EA4\u6613\u8DEF\uFF0B\u65E7\u907A\u8DE1" }
		,{ "GREENFALL + OLD RUINS", L"\u7EFF\u843D\u9547\uFF0B\u65E7\u9057\u8FF9", "GREENFALL + OLD RUINS", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\uFF0B\u65E7\u907A\u8DE1" }
		,{ "TRADE ROAD ONLY", L"\u4EC5\u5546\u8DEF", "TRADE ROAD ONLY", L"\u4EA4\u6613\u8DEF\u306E\u307F" }
		,{ "GREENFALL ONLY", L"\u4EC5\u7EFF\u843D\u9547", "GREENFALL ONLY", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u306E\u307F" }
		,{ "OLD RUINS ONLY", L"\u4EC5\u65E7\u9057\u8FF9", "OLD RUINS ONLY", L"\u65E7\u907A\u8DE1\u306E\u307F" }
		,{ "NO ACTIVE WATCHFIRES", L"\u6CA1\u6709\u542F\u7528\u7684\u70FD\u706B", "NO ACTIVE WATCHFIRES", L"\u7A3C\u50CD\u4E2D\u306E\u70FD\u706B\u306A\u3057" }
		,{ "Discuss Watchfire Plan", L"\u5546\u8BAE\u70FD\u706B\u8BA1\u5212", "Discuss Watchfire Plan", L"\u70FD\u706B\u8A08\u753B\u3092\u5354\u8B70\u3059\u308B" }
		,{ "Inspect Lit Watchfire", L"\u68C0\u67E5\u70B9\u71C3\u7684\u70FD\u706B", "Inspect Lit Watchfire", L"\u70B9\u706B\u6E08\u307F\u306E\u70FD\u706B\u3092\u8ABF\u3079\u308B" }
		,{ "Inspect Broken Watchfire", L"\u68C0\u67E5\u635F\u6BC1\u7684\u70FD\u706B", "Inspect Broken Watchfire", L"\u7834\u58CA\u3055\u308C\u305F\u70FD\u706B\u3092\u8ABF\u3079\u308B" }
		,{ "Ignite Watchfire", L"\u70B9\u71C3\u70FD\u706B", "Ignite Watchfire", L"\u70FD\u706B\u306B\u70B9\u706B\u3059\u308B" }
		,{ "Intercept Watchfire Saboteurs", L"\u62E6\u622A\u70FD\u706B\u7834\u574F\u961F", "Intercept Watchfire Saboteurs", L"\u70FD\u706B\u7834\u58CA\u968A\u3092\u8FCE\u6483\u3059\u308B" }
		,{ "REVIEW WATCHFIRE CONSEQUENCES", L"\u67E5\u770B\u70FD\u706B\u7F51\u7EDC\u540E\u679C", "REVIEW WATCHFIRE CONSEQUENCES", L"\u70FD\u706B\u7DB2\u306E\u7D50\u679C\u3092\u78BA\u8A8D" }
		,{ "REVIEW TWO-CREW WATCHFIRE PLAN", L"\u67E5\u770B\u53CC\u73ED\u7EC4\u70FD\u706B\u8BA1\u5212", "REVIEW TWO-CREW WATCHFIRE PLAN", L"2\u73ED\u7DE8\u6210\u306E\u70FD\u706B\u8A08\u753B\u3092\u78BA\u8A8D" }
		,{ "TAKE TWO OIL CREWS FOR THREE SITES", L"\u5E26\u9886\u4E24\u652F\u71C3\u6CB9\u73ED\u7EC4\u90E8\u7F72\u4E09\u5904\u5DE5\u5730", "TAKE TWO OIL CREWS FOR THREE SITES", L"3\u304B\u6240\u306B\u5BFE\u3057\u3066\u6CB9\u73ED2\u968A\u3092\u5F15\u304D\u53D7\u3051\u308B" }
		,{ "INSPECT SABOTAGED WATCHFIRE", L"\u68C0\u67E5\u906D\u7834\u574F\u7684\u70FD\u706B", "INSPECT SABOTAGED WATCHFIRE", L"\u7834\u58CA\u3055\u308C\u305F\u70FD\u706B\u3092\u8ABF\u3079\u308B" }
		,{ "INSPECT ACTIVE WATCHFIRE COVERAGE", L"\u68C0\u67E5\u542F\u7528\u7684\u70FD\u706B\u8986\u76D6", "INSPECT ACTIVE WATCHFIRE COVERAGE", L"\u7A3C\u50CD\u4E2D\u306E\u70FD\u706B\u306E\u76E3\u8996\u7BC4\u56F2\u3092\u78BA\u8A8D" }
		,{ "IGNITE THIS WATCHFIRE WITH ONE OIL CREW", L"\u6D3E\u4E00\u652F\u71C3\u6CB9\u73ED\u7EC4\u70B9\u71C3\u6B64\u5904\u70FD\u706B", "IGNITE THIS WATCHFIRE WITH ONE OIL CREW", L"\u6CB9\u73ED1\u968A\u3067\u3053\u306E\u70FD\u706B\u306B\u70B9\u706B" }
		,{ "INSPECT UNSTAFFED WATCHFIRE SITE", L"\u68C0\u67E5\u65E0\u4EBA\u9A7B\u5B88\u7684\u70FD\u706B\u5DE5\u5730", "INSPECT UNSTAFFED WATCHFIRE SITE", L"\u7121\u4EBA\u306E\u70FD\u706B\u4E88\u5B9A\u5730\u3092\u8ABF\u3079\u308B" }
		,{ "INTERCEPT ASH-KNIFE WATCHFIRE SABOTEURS", L"\u62E6\u622A\u7070\u5203\u70FD\u706B\u7834\u574F\u961F", "INTERCEPT ASH-KNIFE WATCHFIRE SABOTEURS", L"\u7070\u5203\u306E\u70FD\u706B\u7834\u58CA\u968A\u3092\u8FCE\u6483" }
		,{ "THREE SITES - TWO OIL CREWS", L"\u4E09\u5904\u5DE5\u5730\uFF0D\u4E24\u652F\u71C3\u6CB9\u73ED\u7EC4", "THREE SITES - TWO OIL CREWS", L"\u4E88\u5B9A\u57303\u304B\u6240\uFF0D\u6CB9\u73ED2\u968A" }
		,{ "FIXED WARNING INFRASTRUCTURE", L"\u56FA\u5B9A\u9884\u8B66\u8BBE\u65BD", "FIXED WARNING INFRASTRUCTURE", L"\u56FA\u5B9A\u8B66\u6212\u8A2D\u5099" }
		,{ "WATCHFIRE SABOTEURS", L"\u70FD\u706B\u7834\u574F\u961F", "WATCHFIRE SABOTEURS", L"\u70FD\u706B\u7834\u58CA\u968A" }
		,{ "WATCHFIRE RESULT / {pair} / ONE APPROACH BLIND", L"\u70FD\u706B\u7ED3\u679C\uFF0F{pair}\uFF0F\u4E00\u6761\u8DEF\u7EBF\u6210\u4E3A\u76F2\u533A", "WATCHFIRE RESULT / {pair} / ONE APPROACH BLIND", L"\u70FD\u706B\u306E\u7D50\u679C\uFF0F{pair}\uFF0F\u9032\u5165\u8DEF1\u672C\u304C\u6B7B\u89D2" }
		,{ "PLAYER PLAN / {lit}/3 LIT / {oil} OIL CREW(S) REMAIN", L"\u73A9\u5BB6\u65B9\u6848\uFF0F\u5DF2\u70B9\u71C3{lit}/3\uFF0F\u5269\u4F59\u71C3\u6CB9\u73ED\u7EC4{oil}", "PLAYER PLAN / {lit}/3 LIT / {oil} OIL CREW(S) REMAIN", L"\u30D7\u30EC\u30A4\u30E4\u30FC\u6848\uFF0F\u70B9\u706B{lit}/3\uFF0F\u6B8B\u308A\u6CB9\u73ED{oil}" }
		,{ "TWO CREWS FOR THREE SITES / COUNCIL ACTS IN {seconds}S", L"\u4E24\u652F\u73ED\u7EC4\u4E09\u5904\u5DE5\u5730\uFF0F\u8BAE\u4E8B\u56E2\u5C06\u5728{seconds}\u79D2\u540E\u884C\u52A8", "TWO CREWS FOR THREE SITES / COUNCIL ACTS IN {seconds}S", L"3\u304B\u6240\u306B2\u73ED\uFF0F\u8A55\u8B70\u4F1A\u306F{seconds}\u79D2\u5F8C\u306B\u884C\u52D5" }
		,{ "SABOTAGED / {coverage} COVERAGE LOST", L"\u906D\u7834\u574F\uFF0F\u5931\u53BB{coverage}\u8986\u76D6", "SABOTAGED / {coverage} COVERAGE LOST", L"\u7834\u58CA\u6E08\u307F\uFF0F{coverage}\u306E\u76E3\u8996\u3092\u55AA\u5931" }
		,{ "LIT / {coverage} COVERAGE ACTIVE", L"\u5DF2\u70B9\u71C3\uFF0F{coverage}\u8986\u76D6\u751F\u6548", "LIT / {coverage} COVERAGE ACTIVE", L"\u70B9\u706B\u6E08\u307F\uFF0F{coverage}\u3092\u76E3\u8996\u4E2D" }
		,{ "UNLIT / COVERS {coverage} / IGNITE WITH ONE OF {oil} CREWS", L"\u672A\u70B9\u71C3\uFF0F\u8986\u76D6{coverage}\uFF0F\u53EF\u6D3E\u5269\u4F59{oil}\u652F\u73ED\u7EC4\u4E4B\u4E00\u70B9\u71C3", "UNLIT / COVERS {coverage} / IGNITE WITH ONE OF {oil} CREWS", L"\u672A\u70B9\u706B\uFF0F{coverage}\u3092\u76E3\u8996\uFF0F\u6B8B\u308A{oil}\u73ED\u306E1\u968A\u3067\u70B9\u706B" }
		,{ "UNLIT / COVERS {coverage} / NO OIL CREW ASSIGNED", L"\u672A\u70B9\u71C3\uFF0F\u8986\u76D6{coverage}\uFF0F\u672A\u5206\u914D\u71C3\u6CB9\u73ED\u7EC4", "UNLIT / COVERS {coverage} / NO OIL CREW ASSIGNED", L"\u672A\u70B9\u706B\uFF0F{coverage}\u3092\u76E3\u8996\uFF0F\u6CB9\u73ED\u672A\u914D\u5099" }
		,{ "COUNTERATTACK / TARGET {target} / INTERCEPT BEFORE THE FIRE IS EXTINGUISHED", L"\u53CD\u51FB\u884C\u52A8\uFF0F\u76EE\u6807{target}\uFF0F\u5728\u70FD\u706B\u88AB\u6251\u706D\u524D\u62E6\u622A", "COUNTERATTACK / TARGET {target} / INTERCEPT BEFORE THE FIRE IS EXTINGUISHED", L"\u53CD\u6483\uFF0F\u76EE\u6A19{target}\uFF0F\u706B\u3092\u6D88\u3055\u308C\u308B\u524D\u306B\u8FCE\u6483" }
		,{ "FIRES {lit}/2 / OIL {oil}", L"\u70FD\u706B{lit}/2\uFF0F\u71C3\u6CB9\u73ED\u7EC4{oil}", "FIRES {lit}/2 / OIL {oil}", L"\u70FD\u706B{lit}/2\uFF0F\u6CB9\u73ED{oil}" }
		,{ "BROKEN FIRE", L"\u70FD\u706B\u635F\u6BC1", "BROKEN FIRE", L"\u70FD\u706B\u7834\u58CA" }
		,{ "FIRE ACTIVE", L"\u70FD\u706B\u542F\u7528", "FIRE ACTIVE", L"\u70FD\u706B\u7A3C\u50CD" }
		,{ "FIRE UNLIT", L"\u70FD\u706B\u672A\u70B9\u71C3", "FIRE UNLIT", L"\u70FD\u706B\u672A\u70B9\u706B" }
		,{ "STOP SABOTEURS", L"\u963B\u6B62\u7834\u574F\u961F", "STOP SABOTEURS", L"\u7834\u58CA\u968A\u3092\u963B\u6B62" }
		,{ "PLANNING THREE WATCHFIRES WITH TWO CREWS", L"\u6B63\u5728\u89C4\u5212\u7528\u4E24\u652F\u73ED\u7EC4\u90E8\u7F72\u4E09\u5EA7\u70FD\u706B", "PLANNING THREE WATCHFIRES WITH TWO CREWS", L"\u6CB9\u73ED2\u968A\u3067\u70FD\u706B3\u57FA\u3092\u8A08\u753B\u4E2D" }
		,{ "UNLIT WATCHFIRE - NEEDS ONE OF TWO OIL CREWS", L"\u70FD\u706B\u672A\u70B9\u71C3\uFF0D\u9700\u8981\u4E24\u652F\u71C3\u6CB9\u73ED\u7EC4\u4E2D\u7684\u4E00\u652F", "UNLIT WATCHFIRE - NEEDS ONE OF TWO OIL CREWS", L"\u70FD\u706B\u672A\u70B9\u706B\uFF0D\u6CB9\u73ED2\u968A\u306E\u3046\u30611\u968A\u304C\u5FC5\u8981" }
		,{ "WAITING FOR THE FIRST FIRE", L"\u7B49\u5F85\u7B2C\u4E00\u5EA7\u70FD\u706B\u70B9\u71C3", "WAITING FOR THE FIRST FIRE", L"\u6700\u521D\u306E\u70FD\u706B\u3092\u5F85\u6A5F\u4E2D" }
		,{ "TWO WATCH CREWS DEPLOYED - ONE APPROACH BLIND", L"\u4E24\u652F\u9884\u8B66\u73ED\u7EC4\u5DF2\u90E8\u7F72\uFF0D\u4E00\u6761\u8DEF\u7EBF\u6210\u4E3A\u76F2\u533A", "TWO WATCH CREWS DEPLOYED - ONE APPROACH BLIND", L"\u8B66\u6212\u73ED2\u968A\u3092\u914D\u5099\uFF0D\u9032\u5165\u8DEF1\u672C\u304C\u6B7B\u89D2" }
		,{ "WATCHFIRE PROJECT DAMAGED - HOLDING ONE OR FEWER SITES", L"\u70FD\u706B\u5DE5\u7A0B\u53D7\u635F\uFF0D\u4EC5\u63A7\u5236\u4E00\u5904\u6216\u66F4\u5C11\u5DE5\u5730", "WATCHFIRE PROJECT DAMAGED - HOLDING ONE OR FEWER SITES", L"\u70FD\u706B\u8A08\u753B\u304C\u640D\u50B7\uFF0D\u78BA\u4FDD\u5730\u70B9\u306F1\u304B\u6240\u4EE5\u4E0B" }
		,{ "SABOTAGED WATCHFIRE - COVERAGE LOST", L"\u70FD\u706B\u906D\u7834\u574F\uFF0D\u8986\u76D6\u4E22\u5931", "SABOTAGED WATCHFIRE - COVERAGE LOST", L"\u70FD\u706B\u7834\u58CA\uFF0D\u76E3\u8996\u7BC4\u56F2\u3092\u55AA\u5931" }
		,{ "STAFFED WATCHFIRE - COVERAGE ACTIVE", L"\u70FD\u706B\u6709\u4EBA\u9A7B\u5B88\uFF0D\u8986\u76D6\u751F\u6548", "STAFFED WATCHFIRE - COVERAGE ACTIVE", L"\u70FD\u706B\u306B\u4EBA\u54E1\u914D\u5099\uFF0D\u76E3\u8996\u4E2D" }
		,{ "UNSTAFFED BLIND APPROACH", L"\u65E0\u4EBA\u9A7B\u5B88\u7684\u76F2\u533A\u8DEF\u7EBF", "UNSTAFFED BLIND APPROACH", L"\u7121\u4EBA\u306E\u6B7B\u89D2\u9032\u5165\u8DEF" }
		,{ "WATCHFIRE SABOTEURS DEFEATED", L"\u70FD\u706B\u7834\u574F\u961F\u5DF2\u88AB\u51FB\u8D25", "WATCHFIRE SABOTEURS DEFEATED", L"\u70FD\u706B\u7834\u58CA\u968A\u3092\u6483\u7834" }
		,{ "WATCHFIRE EXTINGUISHED - RETURNING TO OLD RUINS", L"\u70FD\u706B\u5DF2\u88AB\u6251\u706D\uFF0D\u6B63\u5728\u8FD4\u56DE\u65E7\u9057\u8FF9", "WATCHFIRE EXTINGUISHED - RETURNING TO OLD RUINS", L"\u70FD\u706B\u3092\u6D88\u706B\uFF0D\u65E7\u907A\u8DE1\u3078\u5E30\u9084\u4E2D" }
		,{ "ENGINEERS MOVING TO DEFEND THE FIRST FIRE", L"\u5DE5\u7A0B\u961F\u6B63\u5728\u524D\u5F80\u5B88\u536B\u7B2C\u4E00\u5EA7\u70FD\u706B", "ENGINEERS MOVING TO DEFEND THE FIRST FIRE", L"\u5DE5\u5175\u968A\u304C\u6700\u521D\u306E\u70FD\u706B\u306E\u9632\u885B\u3078\u79FB\u52D5\u4E2D" }
		,{ "SABOTAGING THE FIRST WATCHFIRE", L"\u6B63\u5728\u7834\u574F\u7B2C\u4E00\u5EA7\u70FD\u706B", "SABOTAGING THE FIRST WATCHFIRE", L"\u6700\u521D\u306E\u70FD\u706B\u3092\u7834\u58CA\u4E2D" }
		,{ "WATCHFIRE LIT - COVERAGE ACTIVE", L"\u70FD\u706B\u5DF2\u70B9\u71C3\uFF0D\u8986\u76D6\u751F\u6548", "WATCHFIRE LIT - COVERAGE ACTIVE", L"\u70FD\u706B\u70B9\u706B\uFF0D\u76E3\u8996\u4E2D" }
		,{ "PLAYER HOLDS TWO OIL CREWS - THREE SITES WAIT", L"\u73A9\u5BB6\u638C\u63E1\u4E24\u652F\u71C3\u6CB9\u73ED\u7EC4\uFF0D\u4E09\u5904\u5DE5\u5730\u7B49\u5F85\u90E8\u7F72", "PLAYER HOLDS TWO OIL CREWS - THREE SITES WAIT", L"\u30D7\u30EC\u30A4\u30E4\u30FC\u304C\u6CB9\u73ED2\u968A\u3092\u6307\u63EE\uFF0D3\u304B\u6240\u304C\u914D\u5099\u5F85\u3061" }
		,{ "COUNCIL CHOSE TWO HIGHEST-PRESSURE APPROACHES", L"\u8BAE\u4E8B\u56E2\u9009\u62E9\u4E86\u538B\u529B\u6700\u9AD8\u7684\u4E24\u6761\u8DEF\u7EBF", "COUNCIL CHOSE TWO HIGHEST-PRESSURE APPROACHES", L"\u8A55\u8B70\u4F1A\u304C\u5727\u529B\u306E\u9AD8\u3044\u9032\u5165\u8DEF2\u672C\u3092\u9078\u629E" }
		,{ "PLAYER DRIVEN OFF - WATCHFIRE SABOTAGE CONTINUES", L"\u73A9\u5BB6\u88AB\u51FB\u9000\uFF0D\u70FD\u706B\u7834\u574F\u4ECD\u5728\u7EE7\u7EED", "PLAYER DRIVEN OFF - WATCHFIRE SABOTAGE CONTINUES", L"\u30D7\u30EC\u30A4\u30E4\u30FC\u64A4\u9000\uFF0D\u70FD\u706B\u7834\u58CA\u306F\u7D99\u7D9A" }
		,{ "OLD RUINS WATCHFIRE COUNCIL HAS TWO OIL CREWS FOR THREE APPROACHES. MEET THE COUNCIL, CHOOSE TWO FIXED SITES, AND EXPECT A VISIBLE COUNTERATTACK AFTER THE FIRST FIRE.", L"\u65E7\u9057\u8FF9\u9884\u8B66\u8BAE\u4E8B\u56E2\u53EA\u6709\u4E24\u652F\u71C3\u6CB9\u73ED\u7EC4\uFF0C\u5374\u8981\u8986\u76D6\u4E09\u6761\u63A5\u8FD1\u8DEF\u7EBF\u3002\u4E0E\u8BAE\u4E8B\u56E2\u4F1A\u5408\uFF0C\u5728\u4E09\u5904\u56FA\u5B9A\u5DE5\u5730\u4E2D\u9009\u62E9\u4E24\u5904\uFF1B\u7B2C\u4E00\u5EA7\u70FD\u706B\u70B9\u71C3\u540E\uFF0C\u654C\u4EBA\u4F1A\u53D1\u52A8\u770B\u5F97\u89C1\u7684\u53CD\u51FB\u3002", "OLD RUINS WATCHFIRE COUNCIL HAS TWO OIL CREWS FOR THREE APPROACHES. MEET THE COUNCIL, CHOOSE TWO FIXED SITES, AND EXPECT A VISIBLE COUNTERATTACK AFTER THE FIRST FIRE.", L"\u65E7\u907A\u8DE1\u306E\u8A55\u8B70\u4F1A\u306B\u306F3\u672C\u306E\u9032\u5165\u8DEF\u306B\u5BFE\u3057\u3066\u6CB9\u73ED\u304C2\u968A\u3057\u304B\u306A\u3044\u3002\u8A55\u8B70\u4F1A\u3068\u5408\u6D41\u3057\u3066\u56FA\u5B9A\u8A2D\u50992\u304B\u6240\u3092\u9078\u3079\u3002\u6700\u521D\u306E\u70FD\u706B\u3092\u70B9\u3051\u308B\u3068\u3001\u76EE\u306B\u898B\u3048\u308B\u53CD\u6483\u304C\u59CB\u307E\u308B\u3002" }
		,{ "WATCHFIRE NETWORK COMPLETE: {pair}. THE SABOTEURS WERE DEFEATED, BUT {blind} REMAINS THE PERMANENT BLIND APPROACH.", L"\u70FD\u706B\u7F51\u7EDC\u5B8C\u6210\uFF1A{pair}\u3002\u7834\u574F\u961F\u5DF2\u88AB\u51FB\u8D25\uFF0C\u4F46{blind}\u5C06\u6C38\u4E45\u6210\u4E3A\u76F2\u533A\u8DEF\u7EBF\u3002", "WATCHFIRE NETWORK COMPLETE: {pair}. THE SABOTEURS WERE DEFEATED, BUT {blind} REMAINS THE PERMANENT BLIND APPROACH.", L"\u70FD\u706B\u7DB2\u304C\u5B8C\u6210\uFF1A{pair}\u3002\u7834\u58CA\u968A\u306F\u6483\u7834\u3057\u305F\u304C\u3001{blind}\u306F\u6052\u4E45\u7684\u306A\u6B7B\u89D2\u3068\u3057\u3066\u6B8B\u308B\u3002" }
		,{ "THE ASH-KNIFE SABOTEURS ARE DOWN. ONE OIL CREW REMAINS: CHOOSE A SECOND WATCHFIRE TO COMPLETE THE NETWORK.", L"\u7070\u5203\u7834\u574F\u961F\u5DF2\u88AB\u51FB\u8D25\u3002\u8FD8\u5269\u4E00\u652F\u71C3\u6CB9\u73ED\u7EC4\uFF1A\u9009\u62E9\u7B2C\u4E8C\u5EA7\u70FD\u706B\u6765\u5B8C\u6210\u7F51\u7EDC\u3002", "THE ASH-KNIFE SABOTEURS ARE DOWN. ONE OIL CREW REMAINS: CHOOSE A SECOND WATCHFIRE TO COMPLETE THE NETWORK.", L"\u7070\u5203\u306E\u7834\u58CA\u968A\u3092\u5012\u3057\u305F\u3002\u6CB9\u73ED\u304C1\u968A\u6B8B\u3063\u3066\u3044\u308B\u30022\u57FA\u76EE\u306E\u70FD\u706B\u3092\u9078\u3073\u3001\u8B66\u6212\u7DB2\u3092\u5B8C\u6210\u3055\u305B\u308D\u3002" }
		,{ "THE ASH-KNIVES EXTINGUISHED {site}. ONLY {count} WATCHFIRE(S) REMAIN; THE FAILED COVERAGE NOW INCREASES REGIONAL PRESSURE.", L"\u7070\u5203\u7834\u574F\u961F\u6251\u706D\u4E86{site}\u3002\u73B0\u5728\u53EA\u5269{count}\u5EA7\u70FD\u706B\uFF1B\u8986\u76D6\u5931\u8D25\u5C06\u6301\u7EED\u589E\u52A0\u533A\u57DF\u538B\u529B\u3002", "THE ASH-KNIVES EXTINGUISHED {site}. ONLY {count} WATCHFIRE(S) REMAIN; THE FAILED COVERAGE NOW INCREASES REGIONAL PRESSURE.", L"\u7070\u5203\u304C{site}\u3092\u6D88\u706B\u3057\u305F\u3002\u6B8B\u308B\u70FD\u706B\u306F{count}\u57FA\u3002\u76E3\u8996\u5931\u6557\u306B\u3088\u308A\u5730\u57DF\u5727\u529B\u304C\u4E0A\u6607\u3059\u308B\u3002" }
		,{ "THE FIRST FIRE EXPOSED THE NETWORK. ASH-KNIFE SABOTEURS ARE MOVING ON {site}: INTERCEPT THEM OR RISK LOSING THE TOWER WHILE YOU PLACE THE SECOND CREW.", L"\u7B2C\u4E00\u5EA7\u70FD\u706B\u66B4\u9732\u4E86\u6574\u4E2A\u8BA1\u5212\u3002\u7070\u5203\u7834\u574F\u961F\u6B63\u903C\u8FD1{site}\uFF1A\u5728\u90E8\u7F72\u7B2C\u4E8C\u652F\u73ED\u7EC4\u7684\u540C\u65F6\u62E6\u622A\u4ED6\u4EEC\uFF0C\u5426\u5219\u8FD9\u5EA7\u5854\u53EF\u80FD\u5931\u5B88\u3002", "THE FIRST FIRE EXPOSED THE NETWORK. ASH-KNIFE SABOTEURS ARE MOVING ON {site}: INTERCEPT THEM OR RISK LOSING THE TOWER WHILE YOU PLACE THE SECOND CREW.", L"\u6700\u521D\u306E\u70FD\u706B\u3067\u8A08\u753B\u304C\u9732\u898B\u3057\u305F\u3002\u7070\u5203\u306E\u7834\u58CA\u968A\u304C{site}\u3078\u63A5\u8FD1\u4E2D\u30022\u968A\u76EE\u3092\u914D\u5099\u3057\u3064\u3064\u8FCE\u6483\u3057\u306A\u3051\u308C\u3070\u5854\u3092\u5931\u3046\u3002" }
		,{ "{site} IS LIT. {oil} OIL CREW(S) REMAIN; {lit}/3 APPROACHES NOW HAVE COVERAGE.", L"{site}\u5DF2\u70B9\u71C3\u3002\u5269\u4F59{oil}\u652F\u71C3\u6CB9\u73ED\u7EC4\uFF1B\u76EE\u524D{lit}/3\u6761\u8DEF\u7EBF\u5F97\u5230\u8986\u76D6\u3002", "{site} IS LIT. {oil} OIL CREW(S) REMAIN; {lit}/3 APPROACHES NOW HAVE COVERAGE.", L"{site}\u306B\u70B9\u706B\u3057\u305F\u3002\u6B8B\u308A\u6CB9\u73ED{oil}\u968A\u3002\u73FE\u5728{lit}/3\u672C\u306E\u9032\u5165\u8DEF\u3092\u76E3\u8996\u4E2D\u3002" }
		,{ "YOU TOOK COMMAND OF TWO OIL CREWS. TRADE ROAD LOWERS ROUTE DANGER; GREENFALL PROTECTS THE SETTLEMENT APPROACH; OLD RUINS SUPPRESSES HOSTILE MUSTERS. IGNITE ONLY TWO. THE FIRST FIRE WILL EXPOSE THE PLAN.", L"\u4F60\u63A5\u7BA1\u4E86\u4E24\u652F\u71C3\u6CB9\u73ED\u7EC4\u3002\u5546\u8DEF\u70FD\u706B\u964D\u4F4E\u8DEF\u7EBF\u5371\u9669\uFF1B\u7EFF\u843D\u9547\u8B66\u949F\u4FDD\u62A4\u805A\u843D\u5165\u53E3\uFF1B\u65E7\u9057\u8FF9\u4FE1\u6807\u538B\u5236\u654C\u5BF9\u96C6\u7ED3\u3002\u53EA\u80FD\u70B9\u71C3\u4E24\u5904\uFF0C\u7B2C\u4E00\u5EA7\u70FD\u706B\u4F1A\u66B4\u9732\u8BA1\u5212\u3002", "YOU TOOK COMMAND OF TWO OIL CREWS. TRADE ROAD LOWERS ROUTE DANGER; GREENFALL PROTECTS THE SETTLEMENT APPROACH; OLD RUINS SUPPRESSES HOSTILE MUSTERS. IGNITE ONLY TWO. THE FIRST FIRE WILL EXPOSE THE PLAN.", L"\u6CB9\u73ED2\u968A\u306E\u6307\u63EE\u3092\u5F15\u304D\u53D7\u3051\u305F\u3002\u4EA4\u6613\u8DEF\u306F\u8857\u9053\u5371\u967A\u5EA6\u3092\u4E0B\u3052\u3001\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u306F\u96C6\u843D\u3078\u306E\u63A5\u8FD1\u3092\u5B88\u308A\u3001\u65E7\u907A\u8DE1\u306F\u6575\u306E\u96C6\u7D50\u3092\u6291\u3048\u308B\u3002\u70B9\u706B\u3067\u304D\u308B\u306E\u306F2\u304B\u6240\u3060\u3051\u3002\u6700\u521D\u306E\u706B\u3067\u8A08\u753B\u304C\u9732\u898B\u3059\u308B\u3002" }
		,{ "YOU HAVE {oil} OIL CREW(S). {lit}/3 SITES ARE LIT. THERE IS NO THIRD CREW: THE FINAL UNLIT APPROACH WILL REMAIN BLIND.", L"\u4F60\u8FD8\u6709{oil}\u652F\u71C3\u6CB9\u73ED\u7EC4\uFF0C{lit}/3\u5904\u5DE5\u5730\u5DF2\u7ECF\u70B9\u71C3\u3002\u4E0D\u5B58\u5728\u7B2C\u4E09\u652F\u73ED\u7EC4\uFF1A\u6700\u540E\u4E00\u6761\u672A\u70B9\u71C3\u8DEF\u7EBF\u5C06\u6210\u4E3A\u76F2\u533A\u3002", "YOU HAVE {oil} OIL CREW(S). {lit}/3 SITES ARE LIT. THERE IS NO THIRD CREW: THE FINAL UNLIT APPROACH WILL REMAIN BLIND.", L"\u6B8B\u308A\u6CB9\u73ED{oil}\u968A\u3001\u70B9\u706B\u6E08\u307F{lit}/3\u30023\u968A\u76EE\u306F\u5B58\u5728\u3057\u306A\u3044\u3002\u6700\u5F8C\u306E\u672A\u70B9\u706B\u9032\u5165\u8DEF\u306F\u6B7B\u89D2\u3068\u3057\u3066\u6B8B\u308B\u3002" }
		,{ "THIS FIXED WATCHFIRE HAS NO OIL CREW. MEET THE OLD RUINS WATCHFIRE COUNCIL BEFORE CHOOSING TWO OF THE THREE SITES.", L"\u8FD9\u5EA7\u56FA\u5B9A\u70FD\u706B\u5C1A\u672A\u5206\u914D\u71C3\u6CB9\u73ED\u7EC4\u3002\u5148\u4E0E\u65E7\u9057\u8FF9\u9884\u8B66\u8BAE\u4E8B\u56E2\u4F1A\u5408\uFF0C\u518D\u4ECE\u4E09\u5904\u5DE5\u5730\u4E2D\u9009\u62E9\u4E24\u5904\u3002", "THIS FIXED WATCHFIRE HAS NO OIL CREW. MEET THE OLD RUINS WATCHFIRE COUNCIL BEFORE CHOOSING TWO OF THE THREE SITES.", L"\u3053\u306E\u56FA\u5B9A\u70FD\u706B\u306B\u306F\u6CB9\u73ED\u304C\u3044\u306A\u3044\u3002\u65E7\u907A\u8DE1\u306E\u8A55\u8B70\u4F1A\u3068\u5408\u6D41\u3057\u3066\u304B\u30893\u304B\u6240\u306E\u3046\u30612\u304B\u6240\u3092\u9078\u3079\u3002" }
		,{ "THIS WATCHFIRE WAS SABOTAGED. ITS COVERAGE IS LOST FOR THIS PROJECT AND THE REGIONAL CONSEQUENCE PERSISTS.", L"\u8FD9\u5EA7\u70FD\u706B\u906D\u5230\u7834\u574F\u3002\u672C\u6B21\u5DE5\u7A0B\u5DF2\u7ECF\u5931\u53BB\u5B83\u7684\u8986\u76D6\uFF0C\u533A\u57DF\u540E\u679C\u5C06\u6301\u7EED\u5B58\u5728\u3002", "THIS WATCHFIRE WAS SABOTAGED. ITS COVERAGE IS LOST FOR THIS PROJECT AND THE REGIONAL CONSEQUENCE PERSISTS.", L"\u3053\u306E\u70FD\u706B\u306F\u7834\u58CA\u3055\u308C\u305F\u3002\u4ECA\u56DE\u306E\u8A08\u753B\u3067\u306F\u76E3\u8996\u7BC4\u56F2\u3092\u5931\u3044\u3001\u5730\u57DF\u3078\u306E\u5F71\u97FF\u304C\u6B8B\u308A\u7D9A\u3051\u308B\u3002" }
		,{ "{site} IS ACTIVE AND COVERS {coverage}. {oil} OIL CREW(S) REMAIN.", L"{site}\u6B63\u5728\u8FD0\u884C\u5E76\u8986\u76D6{coverage}\u3002\u8FD8\u5269{oil}\u652F\u71C3\u6CB9\u73ED\u7EC4\u3002", "{site} IS ACTIVE AND COVERS {coverage}. {oil} OIL CREW(S) REMAIN.", L"{site}\u306F\u7A3C\u50CD\u4E2D\u3067{coverage}\u3092\u76E3\u8996\u3057\u3066\u3044\u308B\u3002\u6B8B\u308A\u6CB9\u73ED{oil}\u968A\u3002" }
		,{ "NO OIL CREW REMAINS. {coverage} IS THE BLIND APPROACH CREATED BY YOUR TWO-SITE PLAN.", L"\u5DF2\u7ECF\u6CA1\u6709\u71C3\u6CB9\u73ED\u7EC4\u3002{coverage}\u5C31\u662F\u4F60\u7684\u53CC\u5DE5\u5730\u65B9\u6848\u7559\u4E0B\u7684\u76F2\u533A\u8DEF\u7EBF\u3002", "NO OIL CREW REMAINS. {coverage} IS THE BLIND APPROACH CREATED BY YOUR TWO-SITE PLAN.", L"\u6CB9\u73ED\u306F\u6B8B\u3063\u3066\u3044\u306A\u3044\u3002{coverage}\u304C2\u304B\u6240\u914D\u5099\u306B\u3088\u3063\u3066\u751F\u3058\u305F\u6B7B\u89D2\u3060\u3002" }
		,{ "YOU DID NOT TAKE THE OIL CREWS. THE COUNCIL AUTONOMOUSLY CHOSE {pair} FROM CURRENT PRESSURE; ASH-KNIFE SABOTEURS ARE ALREADY RESPONDING.", L"\u4F60\u6CA1\u6709\u63A5\u7BA1\u71C3\u6CB9\u73ED\u7EC4\u3002\u8BAE\u4E8B\u56E2\u6839\u636E\u5F53\u524D\u538B\u529B\u81EA\u884C\u9009\u62E9\u4E86{pair}\uFF1B\u7070\u5203\u7834\u574F\u961F\u5DF2\u7ECF\u5F00\u59CB\u53CD\u5E94\u3002", "YOU DID NOT TAKE THE OIL CREWS. THE COUNCIL AUTONOMOUSLY CHOSE {pair} FROM CURRENT PRESSURE; ASH-KNIFE SABOTEURS ARE ALREADY RESPONDING.", L"\u6CB9\u73ED\u3092\u5F15\u304D\u53D7\u3051\u306A\u304B\u3063\u305F\u305F\u3081\u3001\u8A55\u8B70\u4F1A\u306F\u73FE\u5728\u306E\u5727\u529B\u304B\u3089{pair}\u3092\u81EA\u5F8B\u7684\u306B\u9078\u3093\u3060\u3002\u7070\u5203\u306E\u7834\u58CA\u968A\u306F\u3059\u3067\u306B\u52D5\u3044\u3066\u3044\u308B\u3002" }
		,{ "TWO OIL CREWS, THREE FIXED APPROACHES. THE ROAD FIRE IS LIT; ASH-KNIFE SABOTEURS ARE VISIBLE AND THE SECOND CREW STILL NEEDS A SITE.", L"\u4E24\u652F\u71C3\u6CB9\u73ED\u7EC4\uFF0C\u4E09\u6761\u56FA\u5B9A\u8DEF\u7EBF\u3002\u5546\u8DEF\u70FD\u706B\u5DF2\u7ECF\u70B9\u71C3\uFF1B\u7070\u5203\u7834\u574F\u961F\u6E05\u6670\u53EF\u89C1\uFF0C\u800C\u7B2C\u4E8C\u652F\u73ED\u7EC4\u4ECD\u9700\u9009\u62E9\u5DE5\u5730\u3002", "TWO OIL CREWS, THREE FIXED APPROACHES. THE ROAD FIRE IS LIT; ASH-KNIFE SABOTEURS ARE VISIBLE AND THE SECOND CREW STILL NEEDS A SITE.", L"\u6CB9\u73ED2\u968A\u3001\u56FA\u5B9A\u9032\u5165\u8DEF3\u672C\u3002\u4EA4\u6613\u8DEF\u306E\u70FD\u706B\u306F\u70B9\u706B\u6E08\u307F\u3002\u7070\u5203\u306E\u7834\u58CA\u968A\u304C\u898B\u3048\u3066\u304A\u308A\u30012\u968A\u76EE\u306E\u914D\u5099\u5148\u306F\u307E\u3060\u672A\u6C7A\u3060\u3002" }
		,{ "THE WATCHFIRE DECISION IS SET: {pair}. WORLD ROUTES AND REGIONAL PRESSURES NOW USE THIS COVERAGE.", L"\u70FD\u706B\u65B9\u6848\u5DF2\u7ECF\u786E\u5B9A\uFF1A{pair}\u3002\u4E16\u754C\u8DEF\u7EBF\u4E0E\u533A\u57DF\u538B\u529B\u73B0\u5728\u4F1A\u4F7F\u7528\u8FD9\u5957\u8986\u76D6\u7ED3\u679C\u3002", "THE WATCHFIRE DECISION IS SET: {pair}. WORLD ROUTES AND REGIONAL PRESSURES NOW USE THIS COVERAGE.", L"\u70FD\u706B\u306E\u914D\u7F6E\u304C\u78BA\u5B9A\uFF1A{pair}\u3002\u4E16\u754C\u306E\u7D4C\u8DEF\u3068\u5730\u57DF\u5727\u529B\u306F\u3053\u306E\u76E3\u8996\u7BC4\u56F2\u3092\u53CD\u6620\u3059\u308B\u3002" }
		,{ "THE WATCHFIRE NETWORK STATE CHANGED.", L"\u70FD\u706B\u7F51\u7EDC\u72B6\u6001\u5DF2\u53D1\u751F\u53D8\u5316\u3002", "THE WATCHFIRE NETWORK STATE CHANGED.", L"\u70FD\u706B\u7DB2\u306E\u72B6\u614B\u304C\u5909\u5316\u3057\u305F\u3002" }
		,{ "Inspect Briar Checkpoint", L"\u68C0\u67E5\u8346\u68D8\u5173\u5361", "Inspect Briar Checkpoint", L"\u834A\u306E\u691C\u554F\u6240\u3092\u8ABF\u3079\u308B" }
		,{ "Review Checkpoint Rule", L"\u67E5\u770B\u5173\u5361\u89C4\u5219", "Review Checkpoint Rule", L"\u691C\u554F\u6240\u306E\u898F\u5247\u3092\u78BA\u8A8D" }
		,{ "Sign Emergency Levy", L"\u7B7E\u7F72\u7D27\u6025\u5F81\u7A0E\u4EE4", "Sign Emergency Levy", L"\u7DCA\u6025\u5FB4\u7A0E\u4EE4\u306B\u7F72\u540D" }
		,{ "Hear Captain's Levy", L"\u542C\u53D6\u961F\u957F\u7684\u5F81\u7A0E\u63D0\u6848", "Hear Captain's Levy", L"\u968A\u9577\u306E\u5FB4\u7A0E\u6848\u3092\u805E\u304F" }
		,{ "Question Line Watch", L"\u8BE2\u95EE\u4E00\u7EBF\u5B88\u536B", "Question Line Watch", L"\u73FE\u5834\u885B\u5175\u306B\u5C0B\u306D\u308B" }
		,{ "Inspect Unpaid Ledger", L"\u68C0\u67E5\u6B20\u85AA\u8D26\u518C", "Inspect Unpaid Ledger", L"\u672A\u6255\u3044\u5E33\u7C3F\u3092\u8ABF\u3079\u308B" }
		,{ "Inspect Seized Medicine", L"\u68C0\u67E5\u88AB\u6263\u836F\u54C1", "Inspect Seized Medicine", L"\u62BC\u53CE\u85AC\u3092\u8ABF\u3079\u308B" }
		,{ "Open Seized Medicine", L"\u6253\u5F00\u88AB\u6263\u836F\u7BB1", "Open Seized Medicine", L"\u62BC\u53CE\u85AC\u7BB1\u3092\u958B\u3051\u308B" }
		,{ "Ring Open-Charter Bell", L"\u6572\u54CD\u5F00\u653E\u7AE0\u7A0B\u949F", "Ring Open-Charter Bell", L"\u958B\u653E\u61B2\u7AE0\u306E\u9418\u3092\u9CF4\u3089\u3059" }
		,{ "Inspect Charter Bell", L"\u68C0\u67E5\u7AE0\u7A0B\u949F", "Inspect Charter Bell", L"\u61B2\u7AE0\u306E\u9418\u3092\u8ABF\u3079\u308B" }
		,{ "Fund Twelve-Gold Wages", L"\u652F\u4ED8\u5341\u4E8C\u91D1\u5E01\u519B\u9977", "Fund Twelve-Gold Wages", L"\u8CC3\u91D112\u30B4\u30FC\u30EB\u30C9\u3092\u652F\u6255\u3046" }
		,{ "Inspect Empty Wage Chest", L"\u68C0\u67E5\u7A7A\u519B\u9977\u7BB1", "Inspect Empty Wage Chest", L"\u7A7A\u306E\u8CC3\u91D1\u7BB1\u3092\u8ABF\u3079\u308B" }
		,{ "Inspect Briar Tollhouse", L"\u68C0\u67E5\u8346\u68D8\u7A0E\u5361", "Inspect Briar Tollhouse", L"\u834A\u306E\u5FB4\u7A0E\u6240\u3092\u8ABF\u3079\u308B" }
		,{ "Duskwood Briar Tollhouse - local checkpoint control and guard loyalty", L"\u66AE\u6797\u8346\u68D8\u7A0E\u5361\u2014\u2014\u672C\u5730\u5173\u5361\u63A7\u5236\u4E0E\u5B88\u536B\u5FE0\u8BDA", "Duskwood Briar Tollhouse - local checkpoint control and guard loyalty", L"\u8584\u66AE\u68EE\u306E\u834A\u5FB4\u7A0E\u6240\u2015\u2015\u5730\u57DF\u691C\u554F\u3068\u885B\u5175\u5FE0\u8AA0" }
		,{ "Briar Tollhouse", L"\u8346\u68D8\u7A0E\u5361", "Briar Tollhouse", L"\u834A\u306E\u5FB4\u7A0E\u6240" }
		,{ "Captain Veyra's Toll Guard", L"\u7EF4\u62C9\u961F\u957F\u7684\u7A0E\u5361\u5B88\u536B", "Captain Veyra's Toll Guard", L"\u30F4\u30A7\u30A4\u30E9\u968A\u9577\u306E\u5FB4\u7A0E\u885B\u5175" }
		,{ "Captain Veyra", L"\u7EF4\u62C9\u961F\u957F", "Captain Veyra", L"\u30F4\u30A7\u30A4\u30E9\u968A\u9577" }
		,{ "Briar Line Watch", L"\u8346\u68D8\u4E00\u7EBF\u5B88\u536B", "Briar Line Watch", L"\u834A\u306E\u73FE\u5834\u885B\u5175" }
		,{ "Line Watch", L"\u4E00\u7EBF\u5B88\u536B", "Line Watch", L"\u73FE\u5834\u885B\u5175" }
		,{ "Warden Sella", L"\u5B88\u536B\u957F\u585E\u62C9", "Warden Sella", L"\u885B\u5175\u9577\u30BB\u30E9" }
		,{ "Seized Mooncap Medicine", L"\u88AB\u6263\u62BC\u7684\u6708\u5E3D\u836F\u54C1", "Seized Mooncap Medicine", L"\u62BC\u53CE\u3055\u308C\u305F\u6708\u5098\u85AC" }
		,{ "Seized Medicine", L"\u88AB\u6263\u836F\u54C1", "Seized Medicine", L"\u62BC\u53CE\u85AC" }
		,{ "Lantern Open-Charter Bell", L"\u706F\u95E8\u5F00\u653E\u7AE0\u7A0B\u949F", "Lantern Open-Charter Bell", L"\u706F\u9580\u306E\u958B\u653E\u61B2\u7AE0\u9418" }
		,{ "Charter Bell", L"\u7AE0\u7A0B\u949F", "Charter Bell", L"\u61B2\u7AE0\u306E\u9418" }
		,{ "Briar Watch Wage Chest", L"\u8346\u68D8\u5B88\u536B\u519B\u9977\u7BB1", "Briar Watch Wage Chest", L"\u834A\u885B\u5175\u306E\u8CC3\u91D1\u7BB1" }
		,{ "Wage Chest", L"\u519B\u9977\u7BB1", "Wage Chest", L"\u8CC3\u91D1\u7BB1" }
		,{ "Local Power Node", L"\u672C\u5730\u6743\u529B\u8282\u70B9", "Local Power Node", L"\u5730\u57DF\u6A29\u529B\u62E0\u70B9" }
		,{ "Emergency Levy Faction", L"\u7D27\u6025\u5F81\u7A0E\u6D3E", "Emergency Levy Faction", L"\u7DCA\u6025\u5FB4\u7A0E\u6D3E" }
		,{ "Unpaid Gate Wardens", L"\u6B20\u85AA\u5173\u5361\u5B88\u536B", "Unpaid Gate Wardens", L"\u672A\u6255\u3044\u306E\u9580\u885B" }
		,{ "Physical Evidence", L"\u5B9E\u7269\u8BC1\u636E", "Physical Evidence", L"\u7269\u7684\u8A3C\u62E0" }
		,{ "Public Rule Choice", L"\u516C\u5171\u89C4\u5219\u9009\u62E9", "Public Rule Choice", L"\u516C\u5171\u898F\u5247\u306E\u9078\u629E" }
		,{ "Twelve-Gold Settlement", L"\u5341\u4E8C\u91D1\u5E01\u548C\u89E3\u65B9\u6848", "Twelve-Gold Settlement", L"12\u30B4\u30FC\u30EB\u30C9\u306E\u6E05\u7B97" }
		,{ "Lantern Gate Petitioners", L"\u706F\u95E8\u8BF7\u613F\u8005", "Lantern Gate Petitioners", L"\u706F\u9580\u306E\u8ACB\u9858\u8005" }
		,{ "Duskwood Forest Households", L"\u66AE\u6797\u5C45\u6C11\u5BB6\u5EAD", "Duskwood Forest Households", L"\u8584\u66AE\u68EE\u306E\u4F4F\u6C11\u4E16\u5E2F" }
		,{ "Charter Petitioners", L"\u7AE0\u7A0B\u8BF7\u613F\u8005", "Charter Petitioners", L"\u61B2\u7AE0\u8ACB\u9858\u8005" }
		,{ "Mooncap Healer Cart", L"\u6708\u5E3D\u533B\u5E08\u8D27\u8F66", "Mooncap Healer Cart", L"\u6708\u5098\u6CBB\u7642\u5E2B\u306E\u8377\u8ECA" }
		,{ "Sunmarket Healers", L"\u65E5\u5E02\u533B\u5E08\u56E2", "Sunmarket Healers", L"\u967D\u5E02\u5834\u306E\u6CBB\u7642\u5E2B" }
		,{ "Licensed Medicine Trader", L"\u6301\u8BC1\u836F\u54C1\u5546\u4EBA", "Licensed Medicine Trader", L"\u8A8D\u53EF\u85AC\u5546" }
		,{ "Briar Toll Defectors", L"\u8346\u68D8\u7A0E\u5361\u53DB\u9003\u8005", "Briar Toll Defectors", L"\u834A\u5FB4\u7A0E\u6240\u306E\u96E2\u53CD\u8005" }
		,{ "Rogue Toll Loyalists", L"\u53DB\u9003\u7684\u5F81\u7A0E\u6D3E", "Rogue Toll Loyalists", L"\u5FB4\u7A0E\u6D3E\u306E\u96E2\u53CD\u5175" }
		,{ "Broken Briar Tollhouse", L"\u5D29\u574F\u7684\u8346\u68D8\u7A0E\u5361", "Broken Briar Tollhouse", L"\u5D29\u58CA\u3057\u305F\u834A\u5FB4\u7A0E\u6240" }
		,{ "EMERGENCY LEVY BAR CLOSED", L"\u7D27\u6025\u5F81\u7A0E\u680F\u6746\u5DF2\u5173\u95ED", "EMERGENCY LEVY BAR CLOSED", L"\u7DCA\u6025\u5FB4\u7A0E\u306E\u906E\u65AD\u68D2\u304C\u9589\u9396" }
		,{ "OPEN CHARTER BAR RAISED", L"\u5F00\u653E\u7AE0\u7A0B\u751F\u6548\uFF0C\u680F\u6746\u5347\u8D77", "OPEN CHARTER BAR RAISED", L"\u958B\u653E\u61B2\u7AE0\u304C\u767A\u52B9\u3057\u906E\u65AD\u68D2\u4E0A\u6607" }
		,{ "FAIR WATCH BAR RAISED", L"\u516C\u5E73\u5B88\u536B\u5C31\u4F4D\uFF0C\u680F\u6746\u5347\u8D77", "FAIR WATCH BAR RAISED", L"\u516C\u6B63\u306A\u885B\u5175\u304C\u5C31\u304D\u906E\u65AD\u68D2\u4E0A\u6607" }
		,{ "MUTINY BROKE THE TOLL BAR", L"\u54D7\u53D8\u6467\u6BC1\u4E86\u7A0E\u5361\u680F\u6746", "MUTINY BROKE THE TOLL BAR", L"\u53CD\u4E71\u3067\u5FB4\u7A0E\u68D2\u304C\u7834\u58CA" }
		,{ "CAPTAIN CONTROLS EMERGENCY LEVY", L"\u961F\u957F\u638C\u63A7\u7D27\u6025\u5F81\u7A0E", "CAPTAIN CONTROLS EMERGENCY LEVY", L"\u968A\u9577\u304C\u7DCA\u6025\u5FB4\u7A0E\u3092\u638C\u63E1" }
		,{ "CAPTAIN DISMISSED BY OPEN CHARTER", L"\u961F\u957F\u88AB\u5F00\u653E\u7AE0\u7A0B\u7F62\u514D", "CAPTAIN DISMISSED BY OPEN CHARTER", L"\u968A\u9577\u306F\u958B\u653E\u61B2\u7AE0\u3067\u89E3\u4EFB" }
		,{ "CAPTAIN SERVES PAID JOINT WATCH", L"\u961F\u957F\u52A0\u5165\u5DF2\u4ED8\u85AA\u8054\u5408\u5B88\u536B", "CAPTAIN SERVES PAID JOINT WATCH", L"\u968A\u9577\u306F\u6709\u7D66\u306E\u5171\u540C\u8B66\u5099\u306B\u5F93\u4E8B" }
		,{ "CAPTAIN LED LOYALISTS OUT", L"\u961F\u957F\u5E26\u9886\u8FFD\u968F\u8005\u79BB\u5F00", "CAPTAIN LED LOYALISTS OUT", L"\u968A\u9577\u304C\u5FE0\u8AA0\u6D3E\u3092\u7387\u3044\u3066\u96E2\u8131" }
		,{ "LINE WATCH OBEYS UNDER PROTEST", L"\u4E00\u7EBF\u5B88\u536B\u6297\u8BAE\u4E2D\u670D\u4ECE", "LINE WATCH OBEYS UNDER PROTEST", L"\u73FE\u5834\u885B\u5175\u306F\u6297\u8B70\u3057\u3064\u3064\u670D\u5F93" }
		,{ "LINE WATCH KEEPS OPEN PASSAGE", L"\u4E00\u7EBF\u5B88\u536B\u7EF4\u6301\u5F00\u653E\u901A\u9053", "LINE WATCH KEEPS OPEN PASSAGE", L"\u73FE\u5834\u885B\u5175\u304C\u901A\u884C\u3092\u958B\u653E" }
		,{ "LINE WATCH PAID AND LOYAL", L"\u4E00\u7EBF\u5B88\u536B\u5DF2\u9886\u9977\u5E76\u4FDD\u6301\u5FE0\u8BDA", "LINE WATCH PAID AND LOYAL", L"\u73FE\u5834\u885B\u5175\u306F\u652F\u6255\u3044\u3092\u53D7\u3051\u5FE0\u8AA0" }
		,{ "LINE WATCH HOLDS THE BROKEN GATE", L"\u4E00\u7EBF\u5B88\u536B\u5B88\u4F4F\u7834\u635F\u5173\u5361", "LINE WATCH HOLDS THE BROKEN GATE", L"\u73FE\u5834\u885B\u5175\u304C\u58CA\u308C\u305F\u9580\u3092\u7DAD\u6301" }
		,{ "CARRYING SEIZED GOODS TO THE POACHER ROAD", L"\u6B63\u628A\u6263\u62BC\u7269\u8D44\u8FD0\u5F80\u5077\u730E\u8005\u9053\u8DEF", "CARRYING SEIZED GOODS TO THE POACHER ROAD", L"\u62BC\u53CE\u54C1\u3092\u5BC6\u731F\u8005\u8857\u9053\u3078\u642C\u9001\u4E2D" }
		,{ "BROKEN BAR CLEARED - PROVISIONAL OPEN PASSAGE", L"\u7834\u635F\u680F\u6746\u5DF2\u6E05\u7406\u2014\u2014\u4E34\u65F6\u5F00\u653E\u901A\u884C", "BROKEN BAR CLEARED - PROVISIONAL OPEN PASSAGE", L"\u7834\u640D\u3057\u305F\u906E\u65AD\u68D2\u3092\u64A4\u53BB\u2015\u2015\u66AB\u5B9A\u901A\u884C" }
		,{ "LINE WATCH HOLDS PROVISIONAL OPEN PASSAGE", L"\u4E00\u7EBF\u5B88\u536B\u7EF4\u6301\u4E34\u65F6\u5F00\u653E\u901A\u9053", "LINE WATCH HOLDS PROVISIONAL OPEN PASSAGE", L"\u73FE\u5834\u885B\u5175\u304C\u66AB\u5B9A\u901A\u884C\u3092\u7DAD\u6301" }
		,{ "EMERGENCY LEVY AWAITS YOUR SIGNATURE", L"\u7D27\u6025\u5F81\u7A0E\u4EE4\u7B49\u5F85\u4F60\u7684\u7B7E\u540D", "EMERGENCY LEVY AWAITS YOUR SIGNATURE", L"\u7DCA\u6025\u5FB4\u7A0E\u4EE4\u306F\u7F72\u540D\u5F85\u3061" }
		,{ "UNPAID LEDGER EXPOSED - THREE WATCH WAGES MISSING", L"\u6B20\u85AA\u8D26\u518C\u5DF2\u63ED\u9732\u2014\u2014\u4E09\u540D\u5B88\u536B\u7684\u519B\u9977\u5931\u8E2A", "UNPAID LEDGER EXPOSED - THREE WATCH WAGES MISSING", L"\u672A\u6255\u3044\u5E33\u7C3F\u3092\u66B4\u9732\u2015\u2015\u885B\u51753\u540D\u5206\u306E\u8CC3\u91D1\u304C\u6D88\u5931" }
		,{ "SEIZED MOONCAP MEDICINE - NO CONTRABAND FOUND", L"\u88AB\u6263\u6708\u5E3D\u836F\u54C1\u2014\u2014\u672A\u53D1\u73B0\u8FDD\u7981\u54C1", "SEIZED MOONCAP MEDICINE - NO CONTRABAND FOUND", L"\u62BC\u53CE\u3055\u308C\u305F\u6708\u5098\u85AC\u2015\u2015\u7981\u5236\u54C1\u306A\u3057" }
		,{ "HELD AT BRIAR TOLLHOUSE", L"\u88AB\u8346\u68D8\u7A0E\u5361\u6263\u7559", "HELD AT BRIAR TOLLHOUSE", L"\u834A\u5FB4\u7A0E\u6240\u3067\u62D8\u675F\u4E2D" }
		,{ "LINE WATCH NEAR MUTINY", L"\u4E00\u7EBF\u5B88\u536B\u6FD2\u4E34\u54D7\u53D8", "LINE WATCH NEAR MUTINY", L"\u73FE\u5834\u885B\u5175\u306F\u53CD\u4E71\u5BF8\u524D" }
		,{ "LINE LOYALTY 2/3 AFTER SEIZED MEDICINE", L"\u6263\u836F\u540E\u7684\u4E00\u7EBF\u5FE0\u8BDA\u5EA6\u4E3A2/3", "LINE LOYALTY 2/3 AFTER SEIZED MEDICINE", L"\u85AC\u62BC\u53CE\u5F8C\u306E\u73FE\u5834\u5FE0\u8AA0\u5EA62/3" }
		,{ "BRIAR TOLLHOUSE UNRESOLVED", L"\u8346\u68D8\u7A0E\u5361\u5C1A\u672A\u89E3\u51B3", "BRIAR TOLLHOUSE UNRESOLVED", L"\u834A\u5FB4\u7A0E\u6240\u306F\u672A\u89E3\u6C7A" }
		,{ "PLAYER DRIVEN OFF - TOLL DEFECTORS RAID THE ROAD", L"\u73A9\u5BB6\u88AB\u51FB\u9000\u2014\u2014\u7A0E\u5361\u53DB\u9003\u8005\u6B63\u5728\u88AD\u8DEF", "PLAYER DRIVEN OFF - TOLL DEFECTORS RAID THE ROAD", L"\u30D7\u30EC\u30A4\u30E4\u30FC\u64A4\u9000\u2015\u2015\u5FB4\u7A0E\u6240\u306E\u96E2\u53CD\u5175\u304C\u8857\u9053\u8972\u6483" }
		,{ "SIGN EMERGENCY LEVY", L"\u7B7E\u7F72\u7D27\u6025\u5F81\u7A0E\u4EE4", "SIGN EMERGENCY LEVY", L"\u7DCA\u6025\u5FB4\u7A0E\u4EE4\u306B\u7F72\u540D" }
		,{ "HEAR CAPTAIN VEYRA'S LEVY", L"\u542C\u53D6\u7EF4\u62C9\u961F\u957F\u7684\u5F81\u7A0E\u63D0\u6848", "HEAR CAPTAIN VEYRA'S LEVY", L"\u30F4\u30A7\u30A4\u30E9\u968A\u9577\u306E\u5FB4\u7A0E\u6848\u3092\u805E\u304F" }
		,{ "QUESTION THE LINE WATCH", L"\u8BE2\u95EE\u4E00\u7EBF\u5B88\u536B", "QUESTION THE LINE WATCH", L"\u73FE\u5834\u885B\u5175\u306B\u5C0B\u306D\u308B" }
		,{ "INSPECT UNPAID PAY LEDGER", L"\u68C0\u67E5\u6B20\u85AA\u8D26\u518C", "INSPECT UNPAID PAY LEDGER", L"\u672A\u6255\u3044\u8CC3\u91D1\u5E33\u7C3F\u3092\u8ABF\u3079\u308B" }
		,{ "INSPECT SEIZED MOONCAP MEDICINE", L"\u68C0\u67E5\u88AB\u6263\u6708\u5E3D\u836F\u54C1", "INSPECT SEIZED MOONCAP MEDICINE", L"\u62BC\u53CE\u3055\u308C\u305F\u6708\u5098\u85AC\u3092\u8ABF\u3079\u308B" }
		,{ "RING OPEN-CHARTER BELL WITH TWO PROOFS", L"\u51ED\u4E24\u9879\u8BC1\u636E\u6572\u54CD\u5F00\u653E\u7AE0\u7A0B\u949F", "RING OPEN-CHARTER BELL WITH TWO PROOFS", L"2\u3064\u306E\u8A3C\u62E0\u3067\u958B\u653E\u61B2\u7AE0\u306E\u9418\u3092\u9CF4\u3089\u3059" }
		,{ "FUND TWELVE-GOLD LINE WATCH WAGES", L"\u652F\u4ED8\u4E00\u7EBF\u5B88\u536B\u5341\u4E8C\u91D1\u5E01\u519B\u9977", "FUND TWELVE-GOLD LINE WATCH WAGES", L"\u73FE\u5834\u885B\u5175\u306B\u8CC3\u91D112\u30B4\u30FC\u30EB\u30C9\u3092\u652F\u6255\u3046" }
		,{ "INSPECT BRIAR TOLLHOUSE RULE", L"\u68C0\u67E5\u8346\u68D8\u7A0E\u5361\u89C4\u5219", "INSPECT BRIAR TOLLHOUSE RULE", L"\u834A\u5FB4\u7A0E\u6240\u306E\u898F\u5247\u3092\u8ABF\u3079\u308B" }
		,{ "STOP BRIAR TOLL DEFECTORS", L"\u963B\u6B62\u8346\u68D8\u7A0E\u5361\u53DB\u9003\u8005", "STOP BRIAR TOLL DEFECTORS", L"\u834A\u5FB4\u7A0E\u6240\u306E\u96E2\u53CD\u5175\u3092\u963B\u6B62" }
		,{ "LOCAL POWER NODE", L"\u672C\u5730\u6743\u529B\u8282\u70B9", "LOCAL POWER NODE", L"\u5730\u57DF\u6A29\u529B\u62E0\u70B9" }
		,{ "EMERGENCY LEVY FACTION", L"\u7D27\u6025\u5F81\u7A0E\u6D3E", "EMERGENCY LEVY FACTION", L"\u7DCA\u6025\u5FB4\u7A0E\u6D3E" }
		,{ "UNPAID LINE WATCH", L"\u6B20\u85AA\u4E00\u7EBF\u5B88\u536B", "UNPAID LINE WATCH", L"\u672A\u6255\u3044\u306E\u73FE\u5834\u885B\u5175" }
		,{ "PHYSICAL EVIDENCE", L"\u5B9E\u7269\u8BC1\u636E", "PHYSICAL EVIDENCE", L"\u7269\u7684\u8A3C\u62E0" }
		,{ "OPEN-CHARTER CHOICE", L"\u5F00\u653E\u7AE0\u7A0B\u9009\u62E9", "OPEN-CHARTER CHOICE", L"\u958B\u653E\u61B2\u7AE0\u306E\u9078\u629E" }
		,{ "TWELVE-GOLD WAGE CHOICE", L"\u5341\u4E8C\u91D1\u5E01\u519B\u9977\u9009\u62E9", "TWELVE-GOLD WAGE CHOICE", L"\u8CC3\u91D112\u30B4\u30FC\u30EB\u30C9\u306E\u9078\u629E" }
		,{ "ROGUE TOLL LOYALISTS", L"\u53DB\u9003\u7684\u5F81\u7A0E\u6D3E", "ROGUE TOLL LOYALISTS", L"\u5FB4\u7A0E\u6D3E\u306E\u96E2\u53CD\u5175" }
		,{ "EMERGENCY LEVY", L"\u7D27\u6025\u5F81\u7A0E", "EMERGENCY LEVY", L"\u7DCA\u6025\u5FB4\u7A0E" }
		,{ "OPEN CHARTER", L"\u5F00\u653E\u7AE0\u7A0B", "OPEN CHARTER", L"\u958B\u653E\u61B2\u7AE0" }
		,{ "FAIR PAID WATCH", L"\u516C\u5E73\u4ED8\u85AA\u5B88\u536B", "FAIR PAID WATCH", L"\u516C\u6B63\u306A\u6709\u7D66\u8B66\u5099" }
		,{ "PROVISIONAL RECOVERY", L"\u4E34\u65F6\u6062\u590D", "PROVISIONAL RECOVERY", L"\u66AB\u5B9A\u5FA9\u65E7" }
		,{ "WATCH MUTINY", L"\u5B88\u536B\u54D7\u53D8", "WATCH MUTINY", L"\u885B\u5175\u53CD\u4E71" }
		,{ "CHECKPOINT RESULT / {outcome} / {inspections} PRIOR SEIZURE(S)", L"\u5173\u5361\u7ED3\u679C\uFF0F{outcome}\uFF0F\u6B64\u524D\u6263\u62BC{inspections}\u6B21", "CHECKPOINT RESULT / {outcome} / {inspections} PRIOR SEIZURE(S)", L"\u691C\u554F\u7D50\u679C\uFF0F{outcome}\uFF0F\u904E\u53BB\u306E\u62BC\u53CE{inspections}\u56DE" }
		,{ "UNRESOLVED CHECKPOINT / INSPECTIONS {inspections}/3 / LOYALTY {loyalty}/3 / EVIDENCE {evidence}/2", L"\u5173\u5361\u672A\u89E3\u51B3\uFF0F\u68C0\u67E5{inspections}/3\uFF0F\u5FE0\u8BDA{loyalty}/3\uFF0F\u8BC1\u636E{evidence}/2", "UNRESOLVED CHECKPOINT / INSPECTIONS {inspections}/3 / LOYALTY {loyalty}/3 / EVIDENCE {evidence}/2", L"\u691C\u554F\u672A\u89E3\u6C7A\uFF0F\u691C\u67FB{inspections}/3\uFF0F\u5FE0\u8AA0{loyalty}/3\uFF0F\u8A3C\u62E0{evidence}/2" }
		,{ "SEIZED GOODS / RAIDING DUSKWOOD APPROACH / PARTIAL RECOVERY POSSIBLE", L"\u643A\u5E26\u6263\u62BC\u7269\uFF0F\u6B63\u88AD\u51FB\u66AE\u6797\u5165\u53E3\uFF0F\u4ECD\u53EF\u90E8\u5206\u633D\u56DE", "SEIZED GOODS / RAIDING DUSKWOOD APPROACH / PARTIAL RECOVERY POSSIBLE", L"\u62BC\u53CE\u54C1\u6240\u6301\uFF0F\u8584\u66AE\u68EE\u9032\u5165\u8DEF\u3092\u8972\u6483\uFF0F\u90E8\u5206\u633D\u56DE\u53EF\u80FD" }
		,{ "LEVY RULE", L"\u5F81\u7A0E\u89C4\u5219", "LEVY RULE", L"\u5FB4\u7A0E\u898F\u5247" }
		,{ "OPEN PASSAGE", L"\u5F00\u653E\u901A\u884C", "OPEN PASSAGE", L"\u901A\u884C\u958B\u653E" }
		,{ "FAIR WATCH", L"\u516C\u5E73\u5B88\u536B", "FAIR WATCH", L"\u516C\u6B63\u306A\u8B66\u5099" }
		,{ "PASSAGE RECOVERED", L"\u901A\u884C\u5DF2\u6062\u590D", "PASSAGE RECOVERED", L"\u901A\u884C\u5FA9\u65E7" }
		,{ "WATCH BROKEN", L"\u5B88\u536B\u74E6\u89E3", "WATCH BROKEN", L"\u885B\u5175\u5D29\u58CA" }
		,{ "TOLL {inspections}/3 / LOYALTY {loyalty}", L"\u6263\u62BC{inspections}/3\uFF0F\u5FE0\u8BDA{loyalty}", "TOLL {inspections}/3 / LOYALTY {loyalty}", L"\u5FB4\u53CE{inspections}/3\uFF0F\u5FE0\u8AA0{loyalty}" }
		,{ "STOP DEFECTORS", L"\u963B\u6B62\u53DB\u9003\u8005", "STOP DEFECTORS", L"\u96E2\u53CD\u5175\u3092\u963B\u6B62" }
		,{ "BRIAR TOLLHOUSE RESULT: {outcome}. {inspections} UNJUST INSPECTION(S) ALREADY SHAPED DUSKWOOD; LINE LOYALTY {loyalty}/3.", L"\u8346\u68D8\u7A0E\u5361\u7ED3\u679C\uFF1A{outcome}\u3002\u5DF2\u6709{inspections}\u6B21\u4E0D\u516C\u68C0\u67E5\u6539\u53D8\u4E86\u66AE\u6797\uFF1B\u4E00\u7EBF\u5FE0\u8BDA{loyalty}/3\u3002", "BRIAR TOLLHOUSE RESULT: {outcome}. {inspections} UNJUST INSPECTION(S) ALREADY SHAPED DUSKWOOD; LINE LOYALTY {loyalty}/3.", L"\u834A\u5FB4\u7A0E\u6240\u306E\u7D50\u679C\uFF1A{outcome}\u3002\u4E0D\u5F53\u691C\u67FB{inspections}\u56DE\u304C\u8584\u66AE\u68EE\u3092\u5909\u3048\u305F\u3002\u73FE\u5834\u5FE0\u8AA0{loyalty}/3\u3002" }
		,{ "CAPTAIN VEYRA OFFERS AN EMERGENCY LEVY: SIGN AGAIN TO CLOSE THE BAR, RAISE GUARD COVERAGE, AND ACCEPT LOWER TRADE, SUPPLY, AND LINE-WATCH TRUST. YOU MAY STILL INSPECT THE LEDGER AND MEDICINE INSTEAD.", L"\u7EF4\u62C9\u961F\u957F\u63D0\u51FA\u7D27\u6025\u5F81\u7A0E\uFF1A\u518D\u6B21\u7B7E\u7F72\u5373\u53EF\u5173\u95ED\u680F\u6746\u3001\u52A0\u5F3A\u5B88\u536B\uFF0C\u4F46\u8D38\u6613\u3001\u8865\u7ED9\u4E0E\u4E00\u7EBF\u4FE1\u4EFB\u4F1A\u4E0B\u964D\u3002\u4F60\u4ECD\u53EF\u6539\u4E3A\u68C0\u67E5\u8D26\u518C\u548C\u836F\u54C1\u3002", "CAPTAIN VEYRA OFFERS AN EMERGENCY LEVY: SIGN AGAIN TO CLOSE THE BAR, RAISE GUARD COVERAGE, AND ACCEPT LOWER TRADE, SUPPLY, AND LINE-WATCH TRUST. YOU MAY STILL INSPECT THE LEDGER AND MEDICINE INSTEAD.", L"\u30F4\u30A7\u30A4\u30E9\u968A\u9577\u304C\u7DCA\u6025\u5FB4\u7A0E\u3092\u63D0\u6848\u3002\u518D\u5EA6\u7F72\u540D\u3059\u308C\u3070\u906E\u65AD\u68D2\u3092\u9589\u3058\u8B66\u5099\u3092\u5F37\u5316\u3059\u308B\u304C\u3001\u4EA4\u6613\u30FB\u88DC\u7D66\u30FB\u73FE\u5834\u306E\u4FE1\u983C\u306F\u4F4E\u4E0B\u3059\u308B\u3002\u4EE3\u308F\u308A\u306B\u5E33\u7C3F\u3068\u85AC\u3092\u8ABF\u3079\u3066\u3082\u3088\u3044\u3002" }
		,{ "YOU SIGNED THE EMERGENCY LEVY. THE BRIAR BAR IS CLOSED AND BETTER GUARDED, BUT MERCHANTS NOW PAY THE COST IN SUPPLY, ACCESS, AND TRUST.", L"\u4F60\u7B7E\u7F72\u4E86\u7D27\u6025\u5F81\u7A0E\u4EE4\u3002\u8346\u68D8\u680F\u6746\u5DF2\u5173\u95ED\u5E76\u83B7\u5F97\u52A0\u5F3A\u5B88\u536B\uFF0C\u4F46\u5546\u4EBA\u5C06\u4EE5\u8865\u7ED9\u3001\u901A\u884C\u548C\u4FE1\u4EFB\u627F\u62C5\u4EE3\u4EF7\u3002", "YOU SIGNED THE EMERGENCY LEVY. THE BRIAR BAR IS CLOSED AND BETTER GUARDED, BUT MERCHANTS NOW PAY THE COST IN SUPPLY, ACCESS, AND TRUST.", L"\u7DCA\u6025\u5FB4\u7A0E\u4EE4\u306B\u7F72\u540D\u3057\u305F\u3002\u834A\u306E\u906E\u65AD\u68D2\u306F\u9589\u3058\u8B66\u5099\u304C\u5F37\u5316\u3055\u308C\u305F\u304C\u3001\u5546\u4EBA\u306F\u88DC\u7D66\u30FB\u901A\u884C\u30FB\u4FE1\u983C\u3067\u4EE3\u511F\u3092\u6255\u3046\u3002" }
		,{ "THE PAY LEDGER SHOWS THREE LINE GUARDS ARE OWED TWELVE GOLD WHILE CAPTAIN VEYRA RECORDED THE TOLL AS PAID. THIS EVIDENCE ENABLES A PAID FAIR WATCH AND COUNTS TOWARD AN OPEN CHARTER.", L"\u519B\u9977\u8D26\u518C\u663E\u793A\u4E09\u540D\u4E00\u7EBF\u5B88\u536B\u88AB\u6B20\u5341\u4E8C\u91D1\u5E01\uFF0C\u800C\u7EF4\u62C9\u961F\u957F\u5374\u8BB0\u8F7D\u7A0E\u91D1\u5DF2\u652F\u4ED8\u3002\u8FD9\u4EFD\u8BC1\u636E\u53EF\u5EFA\u7ACB\u4ED8\u85AA\u516C\u5E73\u5B88\u536B\uFF0C\u4E5F\u53EF\u7528\u4E8E\u5F00\u653E\u7AE0\u7A0B\u3002", "THE PAY LEDGER SHOWS THREE LINE GUARDS ARE OWED TWELVE GOLD WHILE CAPTAIN VEYRA RECORDED THE TOLL AS PAID. THIS EVIDENCE ENABLES A PAID FAIR WATCH AND COUNTS TOWARD AN OPEN CHARTER.", L"\u8CC3\u91D1\u5E33\u7C3F\u3067\u306F\u73FE\u5834\u885B\u51753\u540D\u306B12\u30B4\u30FC\u30EB\u30C9\u306E\u672A\u6255\u3044\u304C\u3042\u308B\u4E00\u65B9\u3001\u30F4\u30A7\u30A4\u30E9\u968A\u9577\u306F\u5FB4\u53CE\u91D1\u3092\u652F\u6255\u6E08\u307F\u3068\u8A18\u9332\u3057\u3066\u3044\u308B\u3002\u3053\u306E\u8A3C\u62E0\u3067\u6709\u7D66\u306E\u516C\u6B63\u8B66\u5099\u3092\u4F5C\u308C\u3001\u958B\u653E\u61B2\u7AE0\u306B\u3082\u4F7F\u3048\u308B\u3002" }
		,{ "THE LINE WATCH HAS {loyalty}/3 LOYALTY AFTER {inspections} UNJUST INSPECTION(S). A THIRD WILL BREAK THE WATCH.", L"\u7ECF\u5386{inspections}\u6B21\u4E0D\u516C\u68C0\u67E5\u540E\uFF0C\u4E00\u7EBF\u5B88\u536B\u5FE0\u8BDA\u4E3A{loyalty}/3\u3002\u7B2C\u4E09\u6B21\u4F1A\u8BA9\u5B88\u536B\u74E6\u89E3\u3002", "THE LINE WATCH HAS {loyalty}/3 LOYALTY AFTER {inspections} UNJUST INSPECTION(S). A THIRD WILL BREAK THE WATCH.", L"\u4E0D\u5F53\u691C\u67FB{inspections}\u56DE\u5F8C\u3001\u73FE\u5834\u885B\u5175\u306E\u5FE0\u8AA0\u306F{loyalty}/3\u30023\u56DE\u76EE\u3067\u8B66\u5099\u968A\u306F\u5D29\u58CA\u3059\u308B\u3002" }
		,{ "THE SEIZED CRATES HOLD MARKED MOONCAP FEVER MEDICINE, NOT CONTRABAND. WITH THE UNPAID LEDGER, THIS PROVES THE BAR IS SERVING PRIVATE TOLLS RATHER THAN PUBLIC SAFETY.", L"\u88AB\u6263\u7BB1\u4E2D\u662F\u5E26\u6807\u8BB0\u7684\u6708\u5E3D\u9000\u70E7\u836F\uFF0C\u5E76\u975E\u8FDD\u7981\u54C1\u3002\u7ED3\u5408\u6B20\u85AA\u8D26\u518C\uFF0C\u53EF\u8BC1\u660E\u6B64\u680F\u6746\u670D\u52A1\u4E8E\u79C1\u8BBE\u6536\u8D39\uFF0C\u800C\u975E\u516C\u5171\u5B89\u5168\u3002", "THE SEIZED CRATES HOLD MARKED MOONCAP FEVER MEDICINE, NOT CONTRABAND. WITH THE UNPAID LEDGER, THIS PROVES THE BAR IS SERVING PRIVATE TOLLS RATHER THAN PUBLIC SAFETY.", L"\u62BC\u53CE\u7BB1\u306E\u4E2D\u8EAB\u306F\u5370\u4ED8\u304D\u306E\u6708\u5098\u71B1\u75C5\u85AC\u3067\u3001\u7981\u5236\u54C1\u3067\u306F\u306A\u3044\u3002\u672A\u6255\u3044\u5E33\u7C3F\u3068\u5408\u308F\u305B\u308C\u3070\u3001\u3053\u306E\u906E\u65AD\u68D2\u304C\u516C\u5171\u5B89\u5168\u3067\u306A\u304F\u79C1\u7684\u5FB4\u53CE\u306E\u305F\u3081\u3060\u3068\u8A3C\u660E\u3067\u304D\u308B\u3002" }
		,{ "THE OPENED CRATES STILL SHOW LEGITIMATE MOONCAP MEDICINE SEIZED UNDER CAPTAIN VEYRA'S TOLL.", L"\u6253\u5F00\u7684\u7BB1\u5B50\u4ECD\u663E\u793A\uFF0C\u7EF4\u62C9\u961F\u957F\u7684\u7A0E\u5361\u6263\u62BC\u4E86\u5408\u6CD5\u6708\u5E3D\u836F\u54C1\u3002", "THE OPENED CRATES STILL SHOW LEGITIMATE MOONCAP MEDICINE SEIZED UNDER CAPTAIN VEYRA'S TOLL.", L"\u958B\u3044\u305F\u7BB1\u306B\u306F\u3001\u30F4\u30A7\u30A4\u30E9\u968A\u9577\u306E\u5FB4\u7A0E\u6240\u304C\u62BC\u53CE\u3057\u305F\u6B63\u898F\u306E\u6708\u5098\u85AC\u304C\u6B8B\u3063\u3066\u3044\u308B\u3002" }
		,{ "THE CHARTER BELL CANNOT REMOVE A SWORN CAPTAIN ON RUMOR ALONE. INSPECT BOTH THE LINE WATCH PAY LEDGER AND THE SEIZED MEDICINE.", L"\u4EC5\u51ED\u4F20\u95FB\uFF0C\u7AE0\u7A0B\u949F\u65E0\u6CD5\u7F62\u514D\u5BA3\u8A93\u961F\u957F\u3002\u8BF7\u540C\u65F6\u68C0\u67E5\u4E00\u7EBF\u5B88\u536B\u519B\u9977\u8D26\u518C\u548C\u88AB\u6263\u836F\u54C1\u3002", "THE CHARTER BELL CANNOT REMOVE A SWORN CAPTAIN ON RUMOR ALONE. INSPECT BOTH THE LINE WATCH PAY LEDGER AND THE SEIZED MEDICINE.", L"\u5642\u3060\u3051\u3067\u306F\u61B2\u7AE0\u306E\u9418\u3067\u5BA3\u8A93\u968A\u9577\u3092\u89E3\u4EFB\u3067\u304D\u306A\u3044\u3002\u73FE\u5834\u885B\u5175\u306E\u8CC3\u91D1\u5E33\u7C3F\u3068\u62BC\u53CE\u85AC\u306E\u4E21\u65B9\u3092\u8ABF\u3079\u3088\u3002" }
		,{ "YOU RANG THE OPEN-CHARTER BELL WITH BOTH PIECES OF EVIDENCE. VEYRA LOST THE BAR; THE LINE WATCH OPENED PASSAGE, IMPROVING TRADE AT THE COST OF A LIGHTER GUARD PRESENCE.", L"\u4F60\u51ED\u4E24\u9879\u8BC1\u636E\u6572\u54CD\u5F00\u653E\u7AE0\u7A0B\u949F\u3002\u7EF4\u62C9\u5931\u53BB\u5173\u5361\uFF1B\u4E00\u7EBF\u5B88\u536B\u5F00\u653E\u901A\u9053\uFF0C\u4EE5\u8F83\u5F31\u7684\u5B88\u536B\u529B\u91CF\u6362\u6765\u8D38\u6613\u6539\u5584\u3002", "YOU RANG THE OPEN-CHARTER BELL WITH BOTH PIECES OF EVIDENCE. VEYRA LOST THE BAR; THE LINE WATCH OPENED PASSAGE, IMPROVING TRADE AT THE COST OF A LIGHTER GUARD PRESENCE.", L"2\u3064\u306E\u8A3C\u62E0\u3067\u958B\u653E\u61B2\u7AE0\u306E\u9418\u3092\u9CF4\u3089\u3057\u305F\u3002\u30F4\u30A7\u30A4\u30E9\u306F\u691C\u554F\u3092\u5931\u3044\u3001\u73FE\u5834\u885B\u5175\u306F\u901A\u884C\u3092\u958B\u653E\u3002\u8B66\u5099\u3092\u8584\u304F\u3059\u308B\u4EE3\u308F\u308A\u306B\u4EA4\u6613\u304C\u6539\u5584\u3057\u305F\u3002" }
		,{ "THE WAGE CHEST HAS NO AUTHORIZED CLAIM. INSPECT THE LINE WATCH PAY LEDGER TO LEARN WHO IS OWED AND WHY.", L"\u519B\u9977\u7BB1\u5C1A\u65E0\u6838\u51C6\u7684\u652F\u4ED8\u4F9D\u636E\u3002\u68C0\u67E5\u4E00\u7EBF\u5B88\u536B\u519B\u9977\u8D26\u518C\uFF0C\u786E\u8BA4\u6B20\u85AA\u5BF9\u8C61\u4E0E\u539F\u56E0\u3002", "THE WAGE CHEST HAS NO AUTHORIZED CLAIM. INSPECT THE LINE WATCH PAY LEDGER TO LEARN WHO IS OWED AND WHY.", L"\u8CC3\u91D1\u7BB1\u306B\u306F\u8A8D\u53EF\u3055\u308C\u305F\u8ACB\u6C42\u304C\u306A\u3044\u3002\u73FE\u5834\u885B\u5175\u306E\u8CC3\u91D1\u5E33\u7C3F\u3092\u8ABF\u3079\u3001\u8AB0\u306B\u4F55\u306E\u672A\u6255\u3044\u304C\u3042\u308B\u304B\u78BA\u8A8D\u305B\u3088\u3002" }
		,{ "THE THREE LINE GUARDS ARE OWED 12 GOLD. YOU HOLD {gold}; EARN THE DIFFERENCE OR CHOOSE ANOTHER RULE.", L"\u4E09\u540D\u4E00\u7EBF\u5B88\u536B\u88AB\u6B20\u5341\u4E8C\u91D1\u5E01\u3002\u4F60\u6301\u6709{gold}\uFF1B\u8D5A\u8DB3\u5DEE\u989D\u6216\u9009\u62E9\u5176\u4ED6\u89C4\u5219\u3002", "THE THREE LINE GUARDS ARE OWED 12 GOLD. YOU HOLD {gold}; EARN THE DIFFERENCE OR CHOOSE ANOTHER RULE.", L"\u73FE\u5834\u885B\u51753\u540D\u3078\u306E\u672A\u6255\u3044\u306F12\u30B4\u30FC\u30EB\u30C9\u3002\u6240\u6301\u91D1\u306F{gold}\u3002\u4E0D\u8DB3\u5206\u3092\u7A3C\u3050\u304B\u5225\u306E\u898F\u5247\u3092\u9078\u3079\u3002" }
		,{ "YOU PAID TWELVE GOLD IN DOCUMENTED WAGE ARREARS. THE FULL WATCH STAYS TOGETHER UNDER A FAIR-PASSAGE COMPACT: STRONG COVERAGE WITHOUT THE PRIVATE TOLL, AT YOUR EXPENSE.", L"\u4F60\u652F\u4ED8\u4E86\u8D26\u9762\u8BB0\u5F55\u7684\u5341\u4E8C\u91D1\u5E01\u6B20\u85AA\u3002\u5B8C\u6574\u5B88\u536B\u961F\u5728\u516C\u5E73\u901A\u884C\u534F\u8BAE\u4E0B\u7EE7\u7EED\u5408\u4F5C\uFF1A\u6CA1\u6709\u79C1\u8BBE\u6536\u8D39\uFF0C\u8B66\u6212\u4ECD\u7136\u5F3A\u5927\uFF0C\u4EE3\u4EF7\u7531\u4F60\u627F\u62C5\u3002", "YOU PAID TWELVE GOLD IN DOCUMENTED WAGE ARREARS. THE FULL WATCH STAYS TOGETHER UNDER A FAIR-PASSAGE COMPACT: STRONG COVERAGE WITHOUT THE PRIVATE TOLL, AT YOUR EXPENSE.", L"\u8A18\u9332\u3055\u308C\u305F\u8CC3\u91D1\u6EDE\u7D0D12\u30B4\u30FC\u30EB\u30C9\u3092\u652F\u6255\u3063\u305F\u3002\u5168\u8B66\u5099\u968A\u306F\u516C\u6B63\u901A\u884C\u5354\u5B9A\u306E\u4E0B\u3067\u56E3\u7D50\u3057\u3001\u79C1\u7684\u5FB4\u53CE\u306A\u3057\u306B\u5F37\u3044\u8B66\u5099\u3092\u7DAD\u6301\u3059\u308B\u3002\u8CBB\u7528\u306F\u3042\u306A\u305F\u6301\u3061\u3060\u3002" }
		,{ "BRIAR TOLLHOUSE IS UNSETTLED: {inspections} UNJUST INSPECTION(S), LINE LOYALTY {loyalty}/3, EVIDENCE {evidence}/2. SIGN VEYRA'S LEVY, PROVE AN OPEN CHARTER, OR FUND 12 GOLD OF WAGES.", L"\u8346\u68D8\u7A0E\u5361\u5C1A\u672A\u89E3\u51B3\uFF1A\u4E0D\u516C\u68C0\u67E5{inspections}\u6B21\uFF0C\u4E00\u7EBF\u5FE0\u8BDA{loyalty}/3\uFF0C\u8BC1\u636E{evidence}/2\u3002\u7B7E\u7F72\u7EF4\u62C9\u7684\u5F81\u7A0E\u4EE4\u3001\u8BC1\u660E\u5F00\u653E\u7AE0\u7A0B\uFF0C\u6216\u652F\u4ED8\u5341\u4E8C\u91D1\u5E01\u519B\u9977\u3002", "BRIAR TOLLHOUSE IS UNSETTLED: {inspections} UNJUST INSPECTION(S), LINE LOYALTY {loyalty}/3, EVIDENCE {evidence}/2. SIGN VEYRA'S LEVY, PROVE AN OPEN CHARTER, OR FUND 12 GOLD OF WAGES.", L"\u834A\u5FB4\u7A0E\u6240\u306F\u672A\u89E3\u6C7A\u3002\u4E0D\u5F53\u691C\u67FB{inspections}\u56DE\u3001\u73FE\u5834\u5FE0\u8AA0{loyalty}/3\u3001\u8A3C\u62E0{evidence}/2\u3002\u30F4\u30A7\u30A4\u30E9\u306E\u5FB4\u7A0E\u4EE4\u306B\u7F72\u540D\u3059\u308B\u304B\u3001\u958B\u653E\u61B2\u7AE0\u3092\u8A3C\u660E\u3059\u308B\u304B\u3001\u8CC3\u91D112\u30B4\u30FC\u30EB\u30C9\u3092\u652F\u6255\u3048\u3002" }
		,{ "{traveler} WAS HELD AT BRIAR TOLLHOUSE. UNJUST INSPECTIONS {inspections}/3; LINE LOYALTY {loyalty}/3. THE THIRD WILL BREAK THE WATCH.", L"{traveler}\u88AB\u8346\u68D8\u7A0E\u5361\u6263\u7559\u3002\u4E0D\u516C\u68C0\u67E5{inspections}/3\uFF1B\u4E00\u7EBF\u5FE0\u8BDA{loyalty}/3\u3002\u7B2C\u4E09\u6B21\u4F1A\u8BA9\u5B88\u536B\u74E6\u89E3\u3002", "{traveler} WAS HELD AT BRIAR TOLLHOUSE. UNJUST INSPECTIONS {inspections}/3; LINE LOYALTY {loyalty}/3. THE THIRD WILL BREAK THE WATCH.", L"{traveler}\u304C\u834A\u5FB4\u7A0E\u6240\u3067\u62D8\u675F\u3055\u308C\u305F\u3002\u4E0D\u5F53\u691C\u67FB{inspections}/3\u3001\u73FE\u5834\u5FE0\u8AA0{loyalty}/3\u30023\u56DE\u76EE\u3067\u8B66\u5099\u968A\u306F\u5D29\u58CA\u3059\u308B\u3002" }
		,{ "A THIRD UNJUST INSPECTION BROKE THE LINE WATCH. CAPTAIN VEYRA AND TWO LOYALISTS TORE DOWN THE BAR AND LEFT WITH SEIZED GOODS; THE ROAD IS NOW MORE DANGEROUS. THEY CAN STILL BE STOPPED, BUT THE HARM WILL NOT VANISH.", L"\u7B2C\u4E09\u6B21\u4E0D\u516C\u68C0\u67E5\u51FB\u57AE\u4E86\u4E00\u7EBF\u5B88\u536B\u3002\u7EF4\u62C9\u961F\u957F\u548C\u4E24\u540D\u8FFD\u968F\u8005\u62C6\u6BC1\u680F\u6746\uFF0C\u5E26\u7740\u6263\u62BC\u7269\u79BB\u5F00\uFF1B\u9053\u8DEF\u73B0\u5728\u66F4\u5371\u9669\u3002\u4ED6\u4EEC\u4ECD\u53EF\u88AB\u963B\u6B62\uFF0C\u4F46\u4F24\u5BB3\u4E0D\u4F1A\u6D88\u5931\u3002", "A THIRD UNJUST INSPECTION BROKE THE LINE WATCH. CAPTAIN VEYRA AND TWO LOYALISTS TORE DOWN THE BAR AND LEFT WITH SEIZED GOODS; THE ROAD IS NOW MORE DANGEROUS. THEY CAN STILL BE STOPPED, BUT THE HARM WILL NOT VANISH.", L"3\u56DE\u76EE\u306E\u4E0D\u5F53\u691C\u67FB\u3067\u73FE\u5834\u885B\u5175\u306F\u5D29\u58CA\u3057\u305F\u3002\u30F4\u30A7\u30A4\u30E9\u968A\u9577\u3068\u5FE0\u8AA0\u6D3E2\u540D\u306F\u906E\u65AD\u68D2\u3092\u58CA\u3057\u3001\u62BC\u53CE\u54C1\u3092\u6301\u3063\u3066\u96E2\u8131\u3002\u8857\u9053\u306F\u3088\u308A\u5371\u967A\u306B\u306A\u3063\u305F\u3002\u6B62\u3081\u308B\u3053\u3068\u306F\u3067\u304D\u308B\u304C\u3001\u88AB\u5BB3\u306F\u6D88\u3048\u306A\u3044\u3002" }
		,{ "YOU STOPPED THE BRIAR TOLL DEFECTORS. THE LINE WATCH REOPENED A PROVISIONAL PASSAGE, BUT THE EARLIER SEIZURES AND LOST TRUST REMAIN.", L"\u4F60\u963B\u6B62\u4E86\u8346\u68D8\u7A0E\u5361\u53DB\u9003\u8005\u3002\u4E00\u7EBF\u5B88\u536B\u91CD\u65B0\u5F00\u653E\u4E34\u65F6\u901A\u9053\uFF0C\u4F46\u5148\u524D\u7684\u6263\u62BC\u4E0E\u5931\u53BB\u7684\u4FE1\u4EFB\u4ECD\u7136\u5B58\u5728\u3002", "YOU STOPPED THE BRIAR TOLL DEFECTORS. THE LINE WATCH REOPENED A PROVISIONAL PASSAGE, BUT THE EARLIER SEIZURES AND LOST TRUST REMAIN.", L"\u834A\u5FB4\u7A0E\u6240\u306E\u96E2\u53CD\u5175\u3092\u6B62\u3081\u305F\u3002\u73FE\u5834\u885B\u5175\u306F\u66AB\u5B9A\u901A\u884C\u3092\u518D\u958B\u3057\u305F\u304C\u3001\u904E\u53BB\u306E\u62BC\u53CE\u3068\u5931\u308F\u308C\u305F\u4FE1\u983C\u306F\u6B8B\u308B\u3002" }
		,{ "DUSKWOOD'S BRIAR TOLLHOUSE HAS SEIZED LAWFUL MEDICINE. INSPECT THE PAY LEDGER AND CRATES, SIGN THE EMERGENCY LEVY, OR FUND TWELVE GOLD OF WAGES BEFORE TWO MORE REAL TRAVELERS BREAK THE LINE WATCH.", L"\u66AE\u6797\u7684\u8346\u68D8\u7A0E\u5361\u6263\u62BC\u4E86\u5408\u6CD5\u836F\u54C1\u3002\u68C0\u67E5\u519B\u9977\u8D26\u518C\u4E0E\u8D27\u7BB1\u3001\u7B7E\u7F72\u7D27\u6025\u5F81\u7A0E\u4EE4\uFF0C\u6216\u5728\u518D\u6709\u4E24\u961F\u771F\u5B9E\u65C5\u4EBA\u51FB\u57AE\u4E00\u7EBF\u5B88\u536B\u524D\u652F\u4ED8\u5341\u4E8C\u91D1\u5E01\u6B20\u85AA\u3002", "DUSKWOOD'S BRIAR TOLLHOUSE HAS SEIZED LAWFUL MEDICINE. INSPECT THE PAY LEDGER AND CRATES, SIGN THE EMERGENCY LEVY, OR FUND TWELVE GOLD OF WAGES BEFORE TWO MORE REAL TRAVELERS BREAK THE LINE WATCH.", L"\u8584\u66AE\u68EE\u306E\u834A\u5FB4\u7A0E\u6240\u304C\u6B63\u898F\u306E\u85AC\u3092\u62BC\u53CE\u3057\u305F\u3002\u8CC3\u91D1\u5E33\u7C3F\u3068\u7BB1\u3092\u8ABF\u3079\u308B\u304B\u3001\u7DCA\u6025\u5FB4\u7A0E\u4EE4\u306B\u7F72\u540D\u3059\u308B\u304B\u3001\u3042\u30682\u7D44\u306E\u65C5\u4EBA\u3067\u73FE\u5834\u885B\u5175\u304C\u5D29\u58CA\u3059\u308B\u524D\u306B\u8CC3\u91D112\u30B4\u30FC\u30EB\u30C9\u3092\u652F\u6255\u3048\u3002" }
		,{ "BRIAR TOLLHOUSE: LAWFUL MEDICINE AND AN UNPAID LEDGER ARE EXPOSED. SIGN THE LEVY, RING THE OPEN-CHARTER BELL, OR FUND TWELVE GOLD BEFORE TWO MORE TRAVELERS BREAK THE WATCH.", L"\u8346\u68D8\u7A0E\u5361\uFF1A\u5408\u6CD5\u836F\u54C1\u4E0E\u6B20\u85AA\u8D26\u518C\u5DF2\u7ECF\u63ED\u9732\u3002\u7B7E\u7F72\u5F81\u7A0E\u4EE4\u3001\u6572\u54CD\u5F00\u653E\u7AE0\u7A0B\u949F\uFF0C\u6216\u5728\u518D\u6709\u4E24\u961F\u65C5\u4EBA\u8BA9\u5B88\u536B\u74E6\u89E3\u524D\u652F\u4ED8\u5341\u4E8C\u91D1\u5E01\u3002", "BRIAR TOLLHOUSE: LAWFUL MEDICINE AND AN UNPAID LEDGER ARE EXPOSED. SIGN THE LEVY, RING THE OPEN-CHARTER BELL, OR FUND TWELVE GOLD BEFORE TWO MORE TRAVELERS BREAK THE WATCH.", L"\u834A\u5FB4\u7A0E\u6240\uFF1A\u6B63\u898F\u306E\u85AC\u3068\u672A\u6255\u3044\u5E33\u7C3F\u304C\u9732\u898B\u3057\u305F\u3002\u5FB4\u7A0E\u4EE4\u306B\u7F72\u540D\u3059\u308B\u304B\u3001\u958B\u653E\u61B2\u7AE0\u306E\u9418\u3092\u9CF4\u3089\u3059\u304B\u3001\u3042\u30682\u7D44\u306E\u65C5\u4EBA\u3067\u8B66\u5099\u968A\u304C\u5D29\u58CA\u3059\u308B\u524D\u306B12\u30B4\u30FC\u30EB\u30C9\u3092\u652F\u6255\u3048\u3002" }
		,{ "Briar Tollhouse held another lawful traveler; line-watch loyalty fell.", L"\u8346\u68D8\u7A0E\u5361\u53C8\u6263\u7559\u4E86\u4E00\u961F\u5408\u6CD5\u65C5\u4EBA\uFF1B\u4E00\u7EBF\u5B88\u536B\u5FE0\u8BDA\u4E0B\u964D\u3002", "Briar Tollhouse held another lawful traveler; line-watch loyalty fell.", L"\u834A\u5FB4\u7A0E\u6240\u304C\u307E\u305F\u6B63\u898F\u306E\u65C5\u4EBA\u3092\u62D8\u675F\u3057\u3001\u73FE\u5834\u885B\u5175\u306E\u5FE0\u8AA0\u304C\u4F4E\u4E0B\u3057\u305F\u3002" }
		,{ "Three unjust inspections broke the Briar Tollhouse watch; Captain Veyra and loyalists deserted with seized goods", L"\u4E09\u6B21\u4E0D\u516C\u68C0\u67E5\u51FB\u57AE\u8346\u68D8\u7A0E\u5361\u5B88\u536B\uFF1B\u7EF4\u62C9\u961F\u957F\u4E0E\u8FFD\u968F\u8005\u5E26\u7740\u6263\u62BC\u7269\u53DB\u9003", "Three unjust inspections broke the Briar Tollhouse watch; Captain Veyra and loyalists deserted with seized goods", L"3\u56DE\u306E\u4E0D\u5F53\u691C\u67FB\u3067\u834A\u5FB4\u7A0E\u6240\u306E\u8B66\u5099\u304C\u5D29\u58CA\u3057\u3001\u30F4\u30A7\u30A4\u30E9\u968A\u9577\u3068\u5FE0\u8AA0\u6D3E\u306F\u62BC\u53CE\u54C1\u3092\u6301\u3063\u3066\u96E2\u53CD\u3057\u305F" }
		,{ "The player legalized Captain Veyra's emergency toll, strengthening the gate while burdening Duskwood trade and line-watch trust", L"\u73A9\u5BB6\u5C06\u7EF4\u62C9\u961F\u957F\u7684\u7D27\u6025\u7A0E\u5361\u5408\u6CD5\u5316\uFF1B\u5173\u5361\u66F4\u575A\u56FA\uFF0C\u4F46\u66AE\u6797\u8D38\u6613\u4E0E\u4E00\u7EBF\u4FE1\u4EFB\u53D7\u635F", "The player legalized Captain Veyra's emergency toll, strengthening the gate while burdening Duskwood trade and line-watch trust", L"\u30D7\u30EC\u30A4\u30E4\u30FC\u306F\u30F4\u30A7\u30A4\u30E9\u968A\u9577\u306E\u7DCA\u6025\u5FB4\u53CE\u3092\u5408\u6CD5\u5316\u3057\u3001\u9580\u3092\u5F37\u5316\u3059\u308B\u4E00\u65B9\u3067\u8584\u66AE\u68EE\u306E\u4EA4\u6613\u3068\u73FE\u5834\u306E\u4FE1\u983C\u306B\u8CA0\u62C5\u3092\u8AB2\u3057\u305F" }
		,{ "The player presented the unpaid ledger and lawful medicine, rang the charter bell, dismissed Captain Veyra, and opened passage under the line watch", L"\u73A9\u5BB6\u51FA\u793A\u6B20\u85AA\u8D26\u518C\u4E0E\u5408\u6CD5\u836F\u54C1\uFF0C\u6572\u54CD\u7AE0\u7A0B\u949F\uFF0C\u7F62\u514D\u7EF4\u62C9\u961F\u957F\uFF0C\u5E76\u7531\u4E00\u7EBF\u5B88\u536B\u5F00\u653E\u901A\u9053", "The player presented the unpaid ledger and lawful medicine, rang the charter bell, dismissed Captain Veyra, and opened passage under the line watch", L"\u30D7\u30EC\u30A4\u30E4\u30FC\u306F\u672A\u6255\u3044\u5E33\u7C3F\u3068\u6B63\u898F\u85AC\u3092\u793A\u3057\u3001\u61B2\u7AE0\u306E\u9418\u3092\u9CF4\u3089\u3057\u3066\u30F4\u30A7\u30A4\u30E9\u968A\u9577\u3092\u89E3\u4EFB\u3057\u3001\u73FE\u5834\u885B\u5175\u306E\u4E0B\u3067\u901A\u884C\u3092\u958B\u653E\u3057\u305F" }
		,{ "The player paid twelve gold in documented wage arrears, keeping Captain Veyra and the line watch together under a fair-passage compact", L"\u73A9\u5BB6\u652F\u4ED8\u8D26\u9762\u8BB0\u5F55\u7684\u5341\u4E8C\u91D1\u5E01\u6B20\u85AA\uFF0C\u4F7F\u7EF4\u62C9\u961F\u957F\u4E0E\u4E00\u7EBF\u5B88\u536B\u5728\u516C\u5E73\u901A\u884C\u534F\u8BAE\u4E0B\u7EE7\u7EED\u5408\u4F5C", "The player paid twelve gold in documented wage arrears, keeping Captain Veyra and the line watch together under a fair-passage compact", L"\u30D7\u30EC\u30A4\u30E4\u30FC\u306F\u8A18\u9332\u3055\u308C\u305F\u8CC3\u91D1\u6EDE\u7D0D12\u30B4\u30FC\u30EB\u30C9\u3092\u6255\u3044\u3001\u30F4\u30A7\u30A4\u30E9\u968A\u9577\u3068\u73FE\u5834\u885B\u5175\u3092\u516C\u6B63\u901A\u884C\u5354\u5B9A\u306E\u4E0B\u3067\u56E3\u7D50\u3055\u305B\u305F" }
		,{ "The player stopped Briar Toll defectors; the line watch reopened a provisional passage, but earlier seizures still burden Duskwood", L"\u73A9\u5BB6\u963B\u6B62\u8346\u68D8\u7A0E\u5361\u53DB\u9003\u8005\uFF1B\u4E00\u7EBF\u5B88\u536B\u91CD\u5F00\u4E34\u65F6\u901A\u9053\uFF0C\u4F46\u65E9\u5148\u6263\u62BC\u4ECD\u7ED9\u66AE\u6797\u5E26\u6765\u8D1F\u62C5", "The player stopped Briar Toll defectors; the line watch reopened a provisional passage, but earlier seizures still burden Duskwood", L"\u30D7\u30EC\u30A4\u30E4\u30FC\u306F\u834A\u5FB4\u7A0E\u6240\u306E\u96E2\u53CD\u5175\u3092\u6B62\u3081\u305F\u3002\u73FE\u5834\u885B\u5175\u306F\u66AB\u5B9A\u901A\u884C\u3092\u518D\u958B\u3057\u305F\u304C\u3001\u904E\u53BB\u306E\u62BC\u53CE\u306F\u8584\u66AE\u68EE\u306B\u91CD\u304F\u6B8B\u308B" }
		,{ "World guards stopped Briar Toll defectors; the line watch reopened a provisional passage without erasing earlier seizures", L"\u4E16\u754C\u5B88\u536B\u963B\u6B62\u8346\u68D8\u7A0E\u5361\u53DB\u9003\u8005\uFF1B\u4E00\u7EBF\u5B88\u536B\u91CD\u5F00\u4E34\u65F6\u901A\u9053\uFF0C\u4F46\u65E9\u5148\u6263\u62BC\u5E76\u672A\u6D88\u9664", "World guards stopped Briar Toll defectors; the line watch reopened a provisional passage without erasing earlier seizures", L"\u4E16\u754C\u306E\u885B\u5175\u304C\u834A\u5FB4\u7A0E\u6240\u306E\u96E2\u53CD\u5175\u3092\u6B62\u3081\u305F\u3002\u73FE\u5834\u885B\u5175\u306F\u66AB\u5B9A\u901A\u884C\u3092\u518D\u958B\u3057\u305F\u304C\u3001\u904E\u53BB\u306E\u62BC\u53CE\u306F\u6D88\u3048\u306A\u3044" }
		,{ "THE BRIAR TOLLHOUSE STATE CHANGED.", L"\u8346\u68D8\u7A0E\u5361\u72B6\u6001\u5DF2\u6539\u53D8\u3002", "THE BRIAR TOLLHOUSE STATE CHANGED.", L"\u834A\u5FB4\u7A0E\u6240\u306E\u72B6\u614B\u304C\u5909\u5316\u3057\u305F\u3002" }
		,{ "A lawful traveler was held at Briar Tollhouse; line-watch loyalty fell.", L"\u4E00\u961F\u5408\u6CD5\u65C5\u4EBA\u88AB\u8346\u68D8\u7A0E\u5361\u6263\u7559\uFF1B\u4E00\u7EBF\u5B88\u536B\u5FE0\u8BDA\u4E0B\u964D\u3002", "A lawful traveler was held at Briar Tollhouse; line-watch loyalty fell.", L"\u6B63\u898F\u306E\u65C5\u4EBA\u304C\u834A\u5FB4\u7A0E\u6240\u3067\u62D8\u675F\u3055\u308C\u3001\u73FE\u5834\u885B\u5175\u306E\u5FE0\u8AA0\u304C\u4F4E\u4E0B\u3057\u305F\u3002" }
		,{ "Captain Veyra raised an emergency toll bar after seizing lawful medicine; unpaid line guards now hold two of three loyalty", L"\u7EF4\u62C9\u961F\u957F\u6263\u62BC\u5408\u6CD5\u836F\u54C1\u540E\u8BBE\u7ACB\u7D27\u6025\u7A0E\u5361\uFF1B\u6B20\u85AA\u4E00\u7EBF\u5B88\u536B\u5F53\u524D\u5FE0\u8BDA\u4E3A2/3", "Captain Veyra raised an emergency toll bar after seizing lawful medicine; unpaid line guards now hold two of three loyalty", L"\u30F4\u30A7\u30A4\u30E9\u968A\u9577\u306F\u6B63\u898F\u85AC\u3092\u62BC\u53CE\u3057\u305F\u5F8C\u3001\u7DCA\u6025\u5FB4\u7A0E\u6240\u3092\u8A2D\u7F6E\u3002\u672A\u6255\u3044\u306E\u73FE\u5834\u885B\u5175\u306E\u5FE0\u8AA0\u306F2/3\u3060" }
		,{ "Captain Veyra and two loyalists deserted the broken tollhouse with seized goods and began raiding the Duskwood approach", L"\u7EF4\u62C9\u961F\u957F\u4E0E\u4E24\u540D\u8FFD\u968F\u8005\u5E26\u7740\u6263\u62BC\u7269\u9003\u79BB\u5D29\u574F\u7A0E\u5361\uFF0C\u5F00\u59CB\u88AD\u51FB\u66AE\u6797\u5165\u53E3", "Captain Veyra and two loyalists deserted the broken tollhouse with seized goods and began raiding the Duskwood approach", L"\u30F4\u30A7\u30A4\u30E9\u968A\u9577\u3068\u5FE0\u8AA0\u6D3E2\u540D\u306F\u62BC\u53CE\u54C1\u3092\u6301\u3063\u3066\u58CA\u308C\u305F\u5FB4\u7A0E\u6240\u304B\u3089\u96E2\u53CD\u3057\u3001\u8584\u66AE\u68EE\u9032\u5165\u8DEF\u306E\u8972\u6483\u3092\u59CB\u3081\u305F" }
		,{ "Briar Toll defectors were stopped after the mutiny", L"\u8346\u68D8\u7A0E\u5361\u53DB\u9003\u8005\u5728\u54D7\u53D8\u540E\u88AB\u963B\u6B62", "Briar Toll defectors were stopped after the mutiny", L"\u53CD\u4E71\u5F8C\u3001\u834A\u5FB4\u7A0E\u6240\u306E\u96E2\u53CD\u5175\u306F\u963B\u6B62\u3055\u308C\u305F" }

		,{ "Inspect Greenfall Watch Muster", L"\u67E5\u770B\u7EFF\u843D\u9547\u5B88\u671B\u96C6\u7ED3", "Inspect Greenfall Watch Muster", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u5B88\u5099\u62DB\u96C6\u3092\u898B\u308B" }
		,{ "Review Lantern-Watch Charter", L"\u67E5\u770B\u706F\u706B\u5B88\u671B\u7AE0\u7A0B", "Review Lantern-Watch Charter", L"\u706F\u706B\u5B88\u5099\u61B2\u7AE0\u3092\u78BA\u8A8D" }
		,{ "Review Failed Watch Drill", L"\u590D\u76D8\u5931\u8D25\u7684\u5B88\u671B\u64CD\u7EC3", "Review Failed Watch Drill", L"\u5931\u6557\u3057\u305F\u5B88\u5099\u8A13\u7DF4\u3092\u632F\u308A\u8FD4\u308B" }
		,{ "Enter Non-Lethal Spar", L"\u8FDB\u5165\u975E\u81F4\u547D\u5207\u78CB", "Enter Non-Lethal Spar", L"\u975E\u6BBA\u50B7\u6A21\u64EC\u6226\u306B\u5165\u308B" }
		,{ "Accept Non-Lethal Spar", L"\u63A5\u53D7\u975E\u81F4\u547D\u5207\u78CB", "Accept Non-Lethal Spar", L"\u975E\u6BBA\u50B7\u6A21\u64EC\u6226\u3092\u53D7\u3051\u308B" }
		,{ "Ring Citizen Muster Bell", L"\u6572\u54CD\u5C45\u6C11\u96C6\u7ED3\u949F", "Ring Citizen Muster Bell", L"\u4F4F\u6C11\u62DB\u96C6\u306E\u9418\u3092\u9CF4\u3089\u3059" }
		,{ "Review Two Enlistment Seals", L"\u67E5\u770B\u4E24\u679A\u5F81\u52DF\u5370", "Review Two Enlistment Seals", L"\u4E8C\u3064\u306E\u52DF\u5175\u5370\u3092\u78BA\u8A8D" }
		,{ "Review Field-Hand Enlistment", L"\u67E5\u770B\u519C\u6237\u5F81\u52DF", "Review Field-Hand Enlistment", L"\u8FB2\u592B\u306E\u52DF\u5175\u3092\u78BA\u8A8D" }
		,{ "Offer Field Hands a Seal", L"\u5411\u519C\u6237\u4EA4\u4ED8\u5F81\u52DF\u5370", "Offer Field Hands a Seal", L"\u8FB2\u592B\u306B\u52DF\u5175\u5370\u3092\u6E21\u3059" }
		,{ "Review Courier Enlistment", L"\u67E5\u770B\u4FE1\u4F7F\u5F81\u52DF", "Review Courier Enlistment", L"\u4F1D\u4EE4\u306E\u52DF\u5175\u3092\u78BA\u8A8D" }
		,{ "Offer Couriers a Seal", L"\u5411\u4FE1\u4F7F\u4EA4\u4ED8\u5F81\u52DF\u5370", "Offer Couriers a Seal", L"\u4F1D\u4EE4\u306B\u52DF\u5175\u5370\u3092\u6E21\u3059" }
		,{ "Review Hunter Enlistment", L"\u67E5\u770B\u730E\u4EBA\u5F81\u52DF", "Review Hunter Enlistment", L"\u72E9\u4EBA\u306E\u52DF\u5175\u3092\u78BA\u8A8D" }
		,{ "Offer Hunters a Seal", L"\u5411\u730E\u4EBA\u4EA4\u4ED8\u5F81\u52DF\u5370", "Offer Hunters a Seal", L"\u72E9\u4EBA\u306B\u52DF\u5175\u5370\u3092\u6E21\u3059" }
		,{ "Sign Curfew Watch Writ", L"\u7B7E\u7F72\u5BB5\u7981\u5B88\u671B\u4EE4", "Sign Curfew Watch Writ", L"\u591C\u9593\u5916\u51FA\u7981\u6B62\u4EE4\u306B\u7F72\u540D" }
		,{ "Read Curfew Watch Writ", L"\u9605\u8BFB\u5BB5\u7981\u5B88\u671B\u4EE4", "Read Curfew Watch Writ", L"\u591C\u9593\u5916\u51FA\u7981\u6B62\u4EE4\u3092\u8AAD\u3080" }
		,{ "PROFESSIONAL DRILL WATCH", L"\u804C\u4E1A\u64CD\u7EC3\u5B88\u671B\u961F", "PROFESSIONAL DRILL WATCH", L"\u8077\u696D\u8A13\u7DF4\u5B88\u5099\u968A" }
		,{ "TWO-SEAL CITIZEN WATCH", L"\u53CC\u5370\u5C45\u6C11\u5B88\u671B\u961F", "TWO-SEAL CITIZEN WATCH", L"\u4E8C\u5370\u4F4F\u6C11\u5B88\u5099\u968A" }
		,{ "CURFEW NIGHT WATCH", L"\u5BB5\u7981\u591C\u5DE1\u961F", "CURFEW NIGHT WATCH", L"\u591C\u9593\u5916\u51FA\u7981\u6B62\u8B66\u5099\u968A" }
		,{ "LIMITED AUTONOMOUS NIGHT WATCH", L"\u6709\u9650\u81EA\u6CBB\u591C\u5DE1\u961F", "LIMITED AUTONOMOUS NIGHT WATCH", L"\u9650\u5B9A\u81EA\u6CBB\u591C\u8B66\u968A" }
		,{ "UNRESOLVED LANTERN-WATCH MUSTER", L"\u706F\u706B\u5B88\u671B\u96C6\u7ED3\u5C1A\u672A\u51B3\u5B9A", "UNRESOLVED LANTERN-WATCH MUSTER", L"\u706F\u706B\u5B88\u5099\u62DB\u96C6\u306F\u672A\u6C7A" }
		,{ "Master Tera", L"\u7279\u62C9\u6559\u5B98", "Master Tera", L"\u30C6\u30E9\u6559\u5B98" }
		,{ "Muster Bell", L"\u96C6\u7ED3\u949F", "Muster Bell", L"\u62DB\u96C6\u306E\u9418" }
		,{ "Field Hands", L"\u519C\u6237", "Field Hands", L"\u8FB2\u592B\u305F\u3061" }
		,{ "Road Couriers", L"\u9053\u8DEF\u4FE1\u4F7F", "Road Couriers", L"\u8857\u9053\u4F1D\u4EE4" }
		,{ "Forest Hunters", L"\u68EE\u6797\u730E\u4EBA", "Forest Hunters", L"\u68EE\u306E\u72E9\u4EBA" }
		,{ "Curfew Writ", L"\u5BB5\u7981\u4EE4", "Curfew Writ", L"\u591C\u9593\u5916\u51FA\u7981\u6B62\u4EE4" }
		,{ "Master Tera's Drill Watch", L"\u7279\u62C9\u6559\u5B98\u64CD\u7EC3\u961F", "Master Tera's Drill Watch", L"\u30C6\u30E9\u6559\u5B98\u306E\u8A13\u7DF4\u968A" }
		,{ "Professional Sparring Route", L"\u804C\u4E1A\u5207\u78CB\u8DEF\u7EBF", "Professional Sparring Route", L"\u8077\u696D\u6A21\u64EC\u6226\u30EB\u30FC\u30C8" }
		,{ "Greenfall Lantern Square", L"\u7EFF\u843D\u9547\u706F\u706B\u5E7F\u573A", "Greenfall Lantern Square", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u706F\u706B\u5E83\u5834" }
		,{ "Greenfall Defense Edge", L"\u7EFF\u843D\u9547\u9632\u536B\u8FB9\u7F18", "Greenfall Defense Edge", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u9632\u885B\u5916\u7E01" }
		,{ "Greenfall Muster Bell", L"\u7EFF\u843D\u9547\u96C6\u7ED3\u949F", "Greenfall Muster Bell", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u62DB\u96C6\u306E\u9418" }
		,{ "Two-Seal Citizen Route", L"\u53CC\u5370\u5C45\u6C11\u8DEF\u7EBF", "Two-Seal Citizen Route", L"\u4E8C\u5370\u4F4F\u6C11\u30EB\u30FC\u30C8" }
		,{ "Greenfall Field Hands", L"\u7EFF\u843D\u9547\u519C\u6237", "Greenfall Field Hands", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u8FB2\u592B\u968A" }
		,{ "More Bodies / Farm Cost", L"\u66F4\u591A\u4EBA\u624B / \u519C\u4E1A\u4EE3\u4EF7", "More Bodies / Farm Cost", L"\u4EBA\u6570\u5897\u52A0 / \u8FB2\u696D\u8CA0\u62C5" }
		,{ "Greenfall Road Couriers", L"\u7EFF\u843D\u9547\u9053\u8DEF\u4FE1\u4F7F", "Greenfall Road Couriers", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u8857\u9053\u4F1D\u4EE4" }
		,{ "Faster Muster / Trade Cost", L"\u5FEB\u901F\u96C6\u7ED3 / \u8D38\u6613\u4EE3\u4EF7", "Faster Muster / Trade Cost", L"\u9AD8\u901F\u62DB\u96C6 / \u4EA4\u6613\u8CA0\u62C5" }
		,{ "Greenfall Forest Hunters", L"\u7EFF\u843D\u9547\u68EE\u6797\u730E\u4EBA", "Greenfall Forest Hunters", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u68EE\u306E\u72E9\u4EBA" }
		,{ "Ranged Quality / Food Cost", L"\u8FDC\u7A0B\u6218\u529B / \u98DF\u7269\u4EE3\u4EF7", "Ranged Quality / Food Cost", L"\u5C04\u6483\u6226\u529B / \u98DF\u6599\u8CA0\u62C5" }
		,{ "Greenfall Curfew Writ", L"\u7EFF\u843D\u9547\u5BB5\u7981\u4EE4", "Greenfall Curfew Writ", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u591C\u9593\u5916\u51FA\u7981\u6B62\u4EE4" }
		,{ "Strongest Watch / Town-Life Cost", L"\u6700\u5F3A\u5B88\u671B / \u57CE\u9547\u751F\u6D3B\u4EE3\u4EF7", "Strongest Watch / Town-Life Cost", L"\u6700\u5F37\u8B66\u5099 / \u753A\u306E\u66AE\u3089\u3057\u306E\u8CA0\u62C5" }
		,{ "NON-LETHAL DRILL ROUTE", L"\u975E\u81F4\u547D\u64CD\u7EC3\u8DEF\u7EBF", "NON-LETHAL DRILL ROUTE", L"\u975E\u6BBA\u50B7\u8A13\u7DF4\u30EB\u30FC\u30C8" }
		,{ "TWO-SEAL CITIZEN ROUTE", L"\u53CC\u5370\u5C45\u6C11\u8DEF\u7EBF", "TWO-SEAL CITIZEN ROUTE", L"\u4E8C\u5370\u4F4F\u6C11\u30EB\u30FC\u30C8" }
		,{ "MORE BODIES / FARM COST", L"\u66F4\u591A\u4EBA\u624B / \u519C\u4E1A\u4EE3\u4EF7", "MORE BODIES / FARM COST", L"\u4EBA\u6570\u5897\u52A0 / \u8FB2\u696D\u8CA0\u62C5" }
		,{ "FASTER MUSTER / TRADE COST", L"\u5FEB\u901F\u96C6\u7ED3 / \u8D38\u6613\u4EE3\u4EF7", "FASTER MUSTER / TRADE COST", L"\u9AD8\u901F\u62DB\u96C6 / \u4EA4\u6613\u8CA0\u62C5" }
		,{ "RANGED QUALITY / FOOD COST", L"\u8FDC\u7A0B\u6218\u529B / \u98DF\u7269\u4EE3\u4EF7", "RANGED QUALITY / FOOD COST", L"\u5C04\u6483\u6226\u529B / \u98DF\u6599\u8CA0\u62C5" }
		,{ "STRONGEST WATCH / TOWN-LIFE COST", L"\u6700\u5F3A\u5B88\u671B / \u57CE\u9547\u751F\u6D3B\u4EE3\u4EF7", "STRONGEST WATCH / TOWN-LIFE COST", L"\u6700\u5F37\u8B66\u5099 / \u753A\u306E\u66AE\u3089\u3057\u306E\u8CA0\u62C5" }
		,{ "GREENFALL WATCH CHARTER UNRESOLVED", L"\u7EFF\u843D\u9547\u5B88\u671B\u7AE0\u7A0B\u5C1A\u672A\u51B3\u5B9A", "GREENFALL WATCH CHARTER UNRESOLVED", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u5B88\u5099\u61B2\u7AE0\u306F\u672A\u6C7A" }
		,{ "DRILL FAILED - CITIZEN OR CURFEW ROUTES REMAIN", L"\u64CD\u7EC3\u5931\u8D25\u2014\u2014\u4ECD\u53EF\u9009\u62E9\u5C45\u6C11\u6216\u5BB5\u7981\u8DEF\u7EBF", "DRILL FAILED - CITIZEN OR CURFEW ROUTES REMAIN", L"\u8A13\u7DF4\u5931\u6557\u2014\u4F4F\u6C11\u307E\u305F\u306F\u591C\u9593\u5916\u51FA\u7981\u6B62\u30EB\u30FC\u30C8\u304C\u6B8B\u308B" }
		,{ "FIELD HANDS SEALED - MORE BODIES, LOWER PRODUCTION", L"\u519C\u6237\u5DF2\u83B7\u5370\u2014\u2014\u4EBA\u624B\u66F4\u591A\uFF0C\u751F\u4EA7\u964D\u4F4E", "FIELD HANDS SEALED - MORE BODIES, LOWER PRODUCTION", L"\u8FB2\u592B\u3092\u9078\u629E\u2014\u4EBA\u6570\u5897\u52A0\u3001\u751F\u7523\u4F4E\u4E0B" }
		,{ "COURIERS SEALED - FASTER MUSTER, ROUTE LABOR COST", L"\u4FE1\u4F7F\u5DF2\u83B7\u5370\u2014\u2014\u96C6\u7ED3\u66F4\u5FEB\uFF0C\u5360\u7528\u9053\u8DEF\u52B3\u529B", "COURIERS SEALED - FASTER MUSTER, ROUTE LABOR COST", L"\u4F1D\u4EE4\u3092\u9078\u629E\u2014\u62DB\u96C6\u9AD8\u901F\u5316\u3001\u8857\u9053\u52B4\u50CD\u3092\u6D88\u8CBB" }
		,{ "HUNTERS SEALED - RANGED QUALITY, FOREST LABOR COST", L"\u730E\u4EBA\u5DF2\u83B7\u5370\u2014\u2014\u8FDC\u7A0B\u66F4\u5F3A\uFF0C\u5360\u7528\u68EE\u6797\u52B3\u529B", "HUNTERS SEALED - RANGED QUALITY, FOREST LABOR COST", L"\u72E9\u4EBA\u3092\u9078\u629E\u2014\u5C04\u6483\u5F37\u5316\u3001\u68EE\u6797\u52B4\u50CD\u3092\u6D88\u8CBB" }
		,{ "NON-LETHAL SPAR READY - INTERACT AGAIN TO ENTER", L"\u975E\u81F4\u547D\u5207\u78CB\u5C31\u7EEA\u2014\u2014\u518D\u6B21\u4E92\u52A8\u8FDB\u5165", "NON-LETHAL SPAR READY - INTERACT AGAIN TO ENTER", L"\u975E\u6BBA\u50B7\u6A21\u64EC\u6226\u6E96\u5099\u5B8C\u4E86\u2014\u518D\u5EA6\u64CD\u4F5C\u3067\u958B\u59CB" }
		,{ "CURFEW WRIT AWAITS SECOND SIGNATURE", L"\u5BB5\u7981\u4EE4\u7B49\u5F85\u518D\u6B21\u786E\u8BA4", "CURFEW WRIT AWAITS SECOND SIGNATURE", L"\u591C\u9593\u5916\u51FA\u7981\u6B62\u4EE4\u306F\u518D\u7F72\u540D\u5F85\u3061" }
		,{ "THE GREENFALL WATCH CHARTER STATE CHANGED.", L"\u7EFF\u843D\u9547\u5B88\u671B\u7AE0\u7A0B\u72B6\u6001\u5DF2\u6539\u53D8\u3002", "THE GREENFALL WATCH CHARTER STATE CHANGED.", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u5B88\u5099\u61B2\u7AE0\u306E\u72B6\u614B\u304C\u5909\u5316\u3057\u305F\u3002" }
		,{ "GREENFALL WATCH RESULT: {outcome}. FUTURE MILITIA MUSTERS NOW USE THIS CHARTER; SUPPLY, SECURITY, SPEED, AND COMPOSITION HAVE CHANGED.", L"\u7EFF\u843D\u9547\u5B88\u671B\u7ED3\u679C\uFF1A{outcome}\u3002\u4ECA\u540E\u7684\u6C11\u5175\u96C6\u7ED3\u5C06\u6267\u884C\u8BE5\u7AE0\u7A0B\uFF1B\u4F9B\u7ED9\u3001\u6CBB\u5B89\u3001\u901F\u5EA6\u4E0E\u7F16\u5236\u5747\u5DF2\u6539\u53D8\u3002", "GREENFALL WATCH RESULT: {outcome}. FUTURE MILITIA MUSTERS NOW USE THIS CHARTER; SUPPLY, SECURITY, SPEED, AND COMPOSITION HAVE CHANGED.", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u5B88\u5099\u7D50\u679C\uFF1A{outcome}\u3002\u4ECA\u5F8C\u306E\u6C11\u5175\u62DB\u96C6\u306F\u3053\u306E\u61B2\u7AE0\u306B\u5F93\u3044\u3001\u7269\u8CC7\u30FB\u6CBB\u5B89\u30FB\u901F\u5EA6\u30FB\u7DE8\u6210\u304C\u5909\u5316\u3059\u308B\u3002" }
		,{ "THIS GROUP ALREADY HOLDS ONE OF GREENFALL'S TWO ENLISTMENT SEALS. RING THE MUSTER BELL AFTER CHOOSING EXACTLY TWO GROUPS.", L"\u8BE5\u7FA4\u4F53\u5DF2\u6301\u6709\u4E24\u679A\u5F81\u52DF\u5370\u4E4B\u4E00\u3002\u9009\u6EE1\u4E24\u4E2A\u7FA4\u4F53\u540E\u6572\u54CD\u96C6\u7ED3\u949F\u3002", "THIS GROUP ALREADY HOLDS ONE OF GREENFALL'S TWO ENLISTMENT SEALS. RING THE MUSTER BELL AFTER CHOOSING EXACTLY TWO GROUPS.", L"\u3053\u306E\u96C6\u56E3\u306F\u4E8C\u3064\u306E\u52DF\u5175\u5370\u306E\u4E00\u3064\u3092\u6301\u3064\u3002\u4E8C\u96C6\u56E3\u3092\u9078\u3093\u3060\u3089\u9418\u3092\u9CF4\u3089\u305B\u3002" }
		,{ "BOTH ENLISTMENT SEALS ARE ALREADY PLEDGED. YOUR THIRD CHOICE IS EXCLUDED; RING THE MUSTER BELL TO COMMIT THE TRADE-OFF.", L"\u4E24\u679A\u5F81\u52DF\u5370\u5747\u5DF2\u4EA4\u4ED8\u3002\u7B2C\u4E09\u4E2A\u7FA4\u4F53\u88AB\u6392\u9664\uFF1B\u6572\u54CD\u96C6\u7ED3\u949F\u786E\u8BA4\u53D6\u820D\u3002", "BOTH ENLISTMENT SEALS ARE ALREADY PLEDGED. YOUR THIRD CHOICE IS EXCLUDED; RING THE MUSTER BELL TO COMMIT THE TRADE-OFF.", L"\u4E8C\u3064\u306E\u52DF\u5175\u5370\u306F\u6E21\u3057\u305F\u3002\u7B2C\u4E09\u96C6\u56E3\u306F\u9664\u5916\u3055\u308C\u308B\u3002\u9418\u3092\u9CF4\u3089\u3057\u3066\u78BA\u5B9A\u305B\u3088\u3002" }
		,{ "THE FIELD HANDS TAKE A SEAL: FUTURE WATCHES GAIN MORE BODIES, BUT GREENFALL LOSES FARM PRODUCTION WHILE THEY SERVE.", L"\u519C\u6237\u63A5\u53D7\u5F81\u52DF\u5370\uFF1A\u672A\u6765\u5B88\u671B\u961F\u4EBA\u6570\u589E\u52A0\uFF0C\u4F46\u670D\u5F79\u671F\u95F4\u519C\u4E1A\u4EA7\u91CF\u4E0B\u964D\u3002", "THE FIELD HANDS TAKE A SEAL: FUTURE WATCHES GAIN MORE BODIES, BUT GREENFALL LOSES FARM PRODUCTION WHILE THEY SERVE.", L"\u8FB2\u592B\u304C\u5370\u3092\u53D7\u3051\u305F\u3002\u5B88\u5099\u968A\u306F\u5897\u54E1\u3055\u308C\u308B\u304C\u4EFB\u52D9\u4E2D\u306F\u8FB2\u696D\u751F\u7523\u304C\u4F4E\u4E0B\u3059\u308B\u3002" }
		,{ "THE ROAD COURIERS TAKE A SEAL: FUTURE WATCHES MUSTER AND REACH THREATS FASTER, BUT TRADE AND DELIVERY LABOR IS DIVERTED.", L"\u9053\u8DEF\u4FE1\u4F7F\u63A5\u53D7\u5F81\u52DF\u5370\uFF1A\u672A\u6765\u5B88\u671B\u961F\u96C6\u7ED3\u66F4\u5FEB\uFF0C\u4F46\u8D38\u6613\u4E0E\u8FD0\u8F93\u52B3\u529B\u4F1A\u88AB\u62BD\u8C03\u3002", "THE ROAD COURIERS TAKE A SEAL: FUTURE WATCHES MUSTER AND REACH THREATS FASTER, BUT TRADE AND DELIVERY LABOR IS DIVERTED.", L"\u8857\u9053\u4F1D\u4EE4\u304C\u5370\u3092\u53D7\u3051\u305F\u3002\u5B88\u5099\u968A\u306F\u7D20\u65E9\u304F\u62DB\u96C6\u3055\u308C\u308B\u304C\u4EA4\u6613\u3068\u914D\u9001\u306E\u4EBA\u624B\u304C\u6E1B\u308B\u3002" }
		,{ "THE FOREST HUNTERS TAKE A SEAL: FUTURE WATCHES GAIN RANGED SKIRMISHERS AND FOREST SAFETY, BUT HUNTING LABOR LEAVES THE FOOD CHAIN.", L"\u68EE\u6797\u730E\u4EBA\u63A5\u53D7\u5F81\u52DF\u5370\uFF1A\u672A\u6765\u5B88\u671B\u961F\u83B7\u5F97\u8FDC\u7A0B\u6563\u5175\uFF0C\u4F46\u72E9\u730E\u52B3\u529B\u5C06\u79BB\u5F00\u98DF\u7269\u751F\u4EA7\u3002", "THE FOREST HUNTERS TAKE A SEAL: FUTURE WATCHES GAIN RANGED SKIRMISHERS AND FOREST SAFETY, BUT HUNTING LABOR LEAVES THE FOOD CHAIN.", L"\u68EE\u306E\u72E9\u4EBA\u304C\u5370\u3092\u53D7\u3051\u305F\u3002\u5B88\u5099\u968A\u306F\u5C04\u6483\u6563\u5175\u3092\u5F97\u308B\u304C\u72E9\u731F\u306E\u4EBA\u624B\u304C\u98DF\u6599\u751F\u7523\u304B\u3089\u96E2\u308C\u308B\u3002" }
		,{ "THE PROFESSIONAL DRILL ROUTE IS CLOSED AFTER YOUR DEFEAT. RECOVER BY ENLISTING TWO CITIZEN GROUPS OR SIGNING THE CURFEW WRIT.", L"\u6218\u8D25\u540E\u804C\u4E1A\u64CD\u7EC3\u8DEF\u7EBF\u5DF2\u5173\u95ED\u3002\u53EF\u5F81\u52DF\u4E24\u4E2A\u5C45\u6C11\u7FA4\u4F53\u6216\u7B7E\u7F72\u5BB5\u7981\u4EE4\u8865\u6551\u3002", "THE PROFESSIONAL DRILL ROUTE IS CLOSED AFTER YOUR DEFEAT. RECOVER BY ENLISTING TWO CITIZEN GROUPS OR SIGNING THE CURFEW WRIT.", L"\u6557\u5317\u3067\u8077\u696D\u8A13\u7DF4\u30EB\u30FC\u30C8\u306F\u9589\u3058\u305F\u3002\u4F4F\u6C11\u4E8C\u96C6\u56E3\u306E\u52DF\u5175\u304B\u591C\u9593\u5916\u51FA\u7981\u6B62\u4EE4\u3067\u7ACB\u3066\u76F4\u305B\u3002" }
		,{ "MASTER TERA ACCEPTS A NON-LETHAL FIELD DRILL. INTERACT AGAIN TO ENTER REAL COMBAT: WIN FOR A SMALLER, TOUGHER PROFESSIONAL WATCH; LOSS CLOSES THIS ROUTE BUT LEAVES CITIZEN AND CURFEW RECOVERY.", L"\u7279\u62C9\u6559\u5B98\u63A5\u53D7\u975E\u81F4\u547D\u5B9E\u6218\u64CD\u7EC3\u3002\u518D\u6B21\u4E92\u52A8\u8FDB\u5165\u6218\u6597\uFF1A\u83B7\u80DC\u53EF\u5EFA\u7ACB\u5C11\u800C\u7CBE\u7684\u804C\u4E1A\u5B88\u671B\u961F\uFF1B\u6218\u8D25\u4F1A\u5173\u95ED\u6B64\u8DEF\u7EBF\uFF0C\u4F46\u4ECD\u53EF\u6539\u9009\u5C45\u6C11\u5F81\u52DF\u6216\u5BB5\u7981\u3002", "MASTER TERA ACCEPTS A NON-LETHAL FIELD DRILL. INTERACT AGAIN TO ENTER REAL COMBAT: WIN FOR A SMALLER, TOUGHER PROFESSIONAL WATCH; LOSS CLOSES THIS ROUTE BUT LEAVES CITIZEN AND CURFEW RECOVERY.", L"\u30C6\u30E9\u6559\u5B98\u304C\u975E\u6BBA\u50B7\u8A13\u7DF4\u3092\u53D7\u3051\u305F\u3002\u518D\u5EA6\u64CD\u4F5C\u3067\u6226\u95D8\u958B\u59CB\u3002\u52DD\u3066\u3070\u5C11\u6570\u7CBE\u92ED\u3001\u8CA0\u3051\u308C\u3070\u3053\u306E\u30EB\u30FC\u30C8\u306F\u9589\u3058\u308B\u304C\u4F4F\u6C11\u52DF\u5175\u3068\u591C\u9593\u5916\u51FA\u7981\u6B62\u3067\u633D\u56DE\u3067\u304D\u308B\u3002" }
		,{ "GREENFALL ISSUED TWO ENLISTMENT SEALS. {chosen}/2 ARE PLEDGED: CHOOSE FIELD HANDS, ROAD COURIERS, OR FOREST HUNTERS. THE THIRD GROUP WILL REMAIN IN CIVILIAN WORK.", L"\u7EFF\u843D\u9547\u53D1\u653E\u4E24\u679A\u5F81\u52DF\u5370\uFF0C\u5DF2\u4EA4\u4ED8{chosen}/2\uFF1A\u5728\u519C\u6237\u3001\u4FE1\u4F7F\u548C\u730E\u4EBA\u4E2D\u9009\u62E9\u3002\u7B2C\u4E09\u7EC4\u7559\u5728\u6C11\u751F\u5C97\u4F4D\u3002", "GREENFALL ISSUED TWO ENLISTMENT SEALS. {chosen}/2 ARE PLEDGED: CHOOSE FIELD HANDS, ROAD COURIERS, OR FOREST HUNTERS. THE THIRD GROUP WILL REMAIN IN CIVILIAN WORK.", L"\u52DF\u5175\u5370\u306F\u4E8C\u3064\u3002\u9078\u629E\u6E08\u307F{chosen}/2\u3002\u8FB2\u592B\u3001\u4F1D\u4EE4\u3001\u72E9\u4EBA\u304B\u3089\u9078\u3079\u3002\u7B2C\u4E09\u96C6\u56E3\u306F\u6C11\u9593\u306B\u6B8B\u308B\u3002" }
		,{ "YOU RANG THE CITIZEN MUSTER BELL. TWO CHOSEN GROUPS WILL SHAPE EVERY FUTURE GREENFALL MILITIA; THE THIRD REMAINS IN CIVILIAN WORK, AND THE TOWN PAYS THE SELECTED LABOR COSTS.", L"\u4F60\u6572\u54CD\u5C45\u6C11\u96C6\u7ED3\u949F\u3002\u4E24\u4E2A\u5165\u9009\u7FA4\u4F53\u5C06\u5851\u9020\u672A\u6765\u6C11\u5175\uFF1B\u7B2C\u4E09\u7EC4\u7559\u5728\u6C11\u751F\u5C97\u4F4D\uFF0C\u57CE\u9547\u627F\u62C5\u76F8\u5E94\u52B3\u529B\u4EE3\u4EF7\u3002", "YOU RANG THE CITIZEN MUSTER BELL. TWO CHOSEN GROUPS WILL SHAPE EVERY FUTURE GREENFALL MILITIA; THE THIRD REMAINS IN CIVILIAN WORK, AND THE TOWN PAYS THE SELECTED LABOR COSTS.", L"\u4F4F\u6C11\u62DB\u96C6\u306E\u9418\u3092\u9CF4\u3089\u3057\u305F\u3002\u9078\u3093\u3060\u4E8C\u96C6\u56E3\u304C\u4ECA\u5F8C\u306E\u6C11\u5175\u3092\u5F62\u4F5C\u308A\u3001\u7B2C\u4E09\u96C6\u56E3\u306F\u6C11\u9593\u306B\u6B8B\u308B\u3002\u753A\u306F\u52B4\u50CD\u8CA0\u62C5\u3092\u6255\u3046\u3002" }
		,{ "THE CURFEW WRIT PROMISES THE STRONGEST AND FASTEST NIGHT COVERAGE, BUT CLOSES STALLS, REDUCES SUPPLY, AND RAISES TOWN PRESSURE. SIGN AGAIN TO ACCEPT THAT COST.", L"\u5BB5\u7981\u4EE4\u63D0\u4F9B\u6700\u5F3A\u6700\u5FEB\u7684\u591C\u95F4\u8B66\u6212\uFF0C\u4F46\u4F1A\u5173\u95ED\u644A\u4F4D\u3001\u51CF\u5C11\u4F9B\u7ED9\u5E76\u589E\u52A0\u57CE\u9547\u538B\u529B\u3002\u518D\u6B21\u7B7E\u7F72\u4EE5\u63A5\u53D7\u4EE3\u4EF7\u3002", "THE CURFEW WRIT PROMISES THE STRONGEST AND FASTEST NIGHT COVERAGE, BUT CLOSES STALLS, REDUCES SUPPLY, AND RAISES TOWN PRESSURE. SIGN AGAIN TO ACCEPT THAT COST.", L"\u591C\u9593\u5916\u51FA\u7981\u6B62\u4EE4\u306F\u6700\u5F37\u6700\u901F\u306E\u591C\u8B66\u3092\u5F97\u308B\u304C\u9732\u5E97\u3092\u9589\u3058\u3001\u7269\u8CC7\u3092\u6E1B\u3089\u3057\u3001\u753A\u306E\u5727\u529B\u3092\u9AD8\u3081\u308B\u3002\u518D\u7F72\u540D\u3067\u78BA\u5B9A\u305B\u3088\u3002" }
		,{ "YOU SIGNED THE CURFEW WATCH WRIT. GREENFALL GAINS ITS FASTEST, STRONGEST NIGHT MUSTER, BUT CLOSED STALLS AND REQUISITIONED SUPPLY WILL PRESSURE DAILY LIFE.", L"\u4F60\u7B7E\u7F72\u4E86\u5BB5\u7981\u5B88\u671B\u4EE4\u3002\u7EFF\u843D\u9547\u83B7\u5F97\u6700\u5FEB\u6700\u5F3A\u7684\u591C\u95F4\u96C6\u7ED3\uFF0C\u4F46\u5173\u95ED\u644A\u4F4D\u548C\u5F81\u7528\u4F9B\u7ED9\u4F1A\u6324\u538B\u65E5\u5E38\u751F\u6D3B\u3002", "YOU SIGNED THE CURFEW WATCH WRIT. GREENFALL GAINS ITS FASTEST, STRONGEST NIGHT MUSTER, BUT CLOSED STALLS AND REQUISITIONED SUPPLY WILL PRESSURE DAILY LIFE.", L"\u591C\u9593\u5916\u51FA\u7981\u6B62\u4EE4\u306B\u7F72\u540D\u3057\u305F\u3002\u6700\u901F\u6700\u5F37\u306E\u591C\u9593\u62DB\u96C6\u3092\u5F97\u308B\u304C\u3001\u9732\u5E97\u9589\u9396\u3068\u7269\u8CC7\u5FB4\u767A\u304C\u751F\u6D3B\u3092\u5727\u8FEB\u3059\u308B\u3002" }
		,{ "YOU WON THE NON-LETHAL DRILL. GREENFALL WILL MUSTER A SMALLER BUT TOUGHER PROFESSIONAL WATCH WITH BETTER DISCIPLINE AND SUPPORT QUALITY.", L"\u4F60\u8D62\u5F97\u975E\u81F4\u547D\u64CD\u7EC3\u3002\u7EFF\u843D\u9547\u5C06\u96C6\u7ED3\u4EBA\u6570\u8F83\u5C11\u4F46\u66F4\u7CBE\u9510\u3001\u7EAA\u5F8B\u4E0E\u652F\u63F4\u8D28\u91CF\u66F4\u9AD8\u7684\u804C\u4E1A\u5B88\u671B\u961F\u3002", "YOU WON THE NON-LETHAL DRILL. GREENFALL WILL MUSTER A SMALLER BUT TOUGHER PROFESSIONAL WATCH WITH BETTER DISCIPLINE AND SUPPORT QUALITY.", L"\u975E\u6BBA\u50B7\u8A13\u7DF4\u306B\u52DD\u5229\u3057\u305F\u3002\u5C11\u6570\u3067\u3082\u9811\u5F37\u3067\u898F\u5F8B\u3068\u652F\u63F4\u54C1\u8CEA\u306B\u512A\u308C\u305F\u8077\u696D\u5B88\u5099\u968A\u3092\u62DB\u96C6\u3059\u308B\u3002" }
		,{ "YOU LOST THE NON-LETHAL DRILL. THE PROFESSIONAL WATCH WILL NOT ACCEPT YOUR PLAN, BUT GREENFALL CAN STILL ENLIST TWO CITIZEN GROUPS OR SIGN THE COSTLY CURFEW WRIT.", L"\u4F60\u8F93\u6389\u975E\u81F4\u547D\u64CD\u7EC3\u3002\u804C\u4E1A\u5B88\u671B\u961F\u62D2\u7EDD\u65B9\u6848\uFF0C\u4F46\u4ECD\u53EF\u5F81\u52DF\u4E24\u4E2A\u5C45\u6C11\u7FA4\u4F53\u6216\u7B7E\u7F72\u4EE3\u4EF7\u9AD8\u6602\u7684\u5BB5\u7981\u4EE4\u3002", "YOU LOST THE NON-LETHAL DRILL. THE PROFESSIONAL WATCH WILL NOT ACCEPT YOUR PLAN, BUT GREENFALL CAN STILL ENLIST TWO CITIZEN GROUPS OR SIGN THE COSTLY CURFEW WRIT.", L"\u975E\u6BBA\u50B7\u8A13\u7DF4\u306B\u6557\u308C\u305F\u3002\u8077\u696D\u5B88\u5099\u968A\u306F\u62D2\u5426\u3057\u305F\u304C\u4F4F\u6C11\u4E8C\u96C6\u56E3\u306E\u52DF\u5175\u304B\u9AD8\u30B3\u30B9\u30C8\u306E\u591C\u9593\u5916\u51FA\u7981\u6B62\u4EE4\u3092\u9078\u3079\u308B\u3002" }
		,{ "GREENFALL ACTED WITHOUT YOU. THE COUNCIL FORMED A LIMITED NIGHT WATCH: MODEST COVERAGE, MODEST SUPPLY COST, AND NO SPECIALIZED CITIZEN OR PROFESSIONAL ADVANTAGE.", L"\u7EFF\u843D\u9547\u5728\u6CA1\u6709\u4F60\u7684\u60C5\u51B5\u4E0B\u884C\u52A8\u3002\u8BAE\u4F1A\u7EC4\u5EFA\u6709\u9650\u591C\u5DE1\u961F\uFF1A\u8B66\u6212\u548C\u4F9B\u7ED9\u4EE3\u4EF7\u9002\u4E2D\uFF0C\u4F46\u6CA1\u6709\u4E13\u957F\u4F18\u52BF\u3002", "GREENFALL ACTED WITHOUT YOU. THE COUNCIL FORMED A LIMITED NIGHT WATCH: MODEST COVERAGE, MODEST SUPPLY COST, AND NO SPECIALIZED CITIZEN OR PROFESSIONAL ADVANTAGE.", L"\u30B0\u30EA\u30FC\u30F3\u30D5\u30A9\u30FC\u30EB\u306F\u3042\u306A\u305F\u629C\u304D\u3067\u52D5\u3044\u305F\u3002\u9650\u5B9A\u591C\u8B66\u968A\u306F\u8B66\u5099\u3068\u8CA0\u62C5\u304C\u4E2D\u7A0B\u5EA6\u3067\u5C02\u9580\u512A\u4F4D\u306F\u306A\u3044\u3002" }
		,{ "GREENFALL'S LANTERN-WATCH MUSTER IS OPEN. WIN THE NON-LETHAL DRILL, GIVE TWO SEALS TO THREE CITIZEN GROUPS, OR SIGN THE COSTLY CURFEW WRIT. IF IGNORED, THE COUNCIL WILL FORM A LIMITED NIGHT WATCH.", L"\u7EFF\u843D\u9547\u706F\u706B\u5B88\u671B\u96C6\u7ED3\u5DF2\u5F00\u653E\u3002\u8D62\u5F97\u64CD\u7EC3\u3001\u628A\u4E24\u679A\u5F81\u52DF\u5370\u4EA4\u7ED9\u4E09\u7EC4\u4E2D\u7684\u4E24\u7EC4\uFF0C\u6216\u7B7E\u7F72\u9AD8\u4EE3\u4EF7\u5BB5\u7981\u4EE4\u3002\u82E5\u4E0D\u4ECB\u5165\uFF0C\u8BAE\u4F1A\u5C06\u81EA\u884C\u7EC4\u5EFA\u6709\u9650\u591C\u5DE1\u961F\u3002", "GREENFALL'S LANTERN-WATCH MUSTER IS OPEN. WIN THE NON-LETHAL DRILL, GIVE TWO SEALS TO THREE CITIZEN GROUPS, OR SIGN THE COSTLY CURFEW WRIT. IF IGNORED, THE COUNCIL WILL FORM A LIMITED NIGHT WATCH.", L"\u706F\u706B\u5B88\u5099\u62DB\u96C6\u304C\u59CB\u307E\u3063\u305F\u3002\u8A13\u7DF4\u306B\u52DD\u3064\u304B\u3001\u4E09\u96C6\u56E3\u306E\u4E8C\u3064\u306B\u5370\u3092\u6E21\u3059\u304B\u3001\u9AD8\u30B3\u30B9\u30C8\u306E\u591C\u9593\u5916\u51FA\u7981\u6B62\u4EE4\u306B\u7F72\u540D\u305B\u3088\u3002\u653E\u7F6E\u3059\u308C\u3070\u8A55\u8B70\u4F1A\u304C\u9650\u5B9A\u591C\u8B66\u968A\u3092\u4F5C\u308B\u3002" }
		,{ "GREENFALL LANTERN-WATCH: WIN A NON-LETHAL DRILL, ASSIGN TWO OF THREE CITIZEN SEALS, OR ACCEPT THE CURFEW'S SUPPLY AND TOWN-LIFE COST. THE FIELD HANDS CURRENTLY HOLD ONE SEAL.", L"\u7EFF\u843D\u9547\u706F\u706B\u5B88\u671B\uFF1A\u8D62\u5F97\u64CD\u7EC3\u3001\u628A\u4E24\u679A\u5F81\u52DF\u5370\u5206\u7ED9\u4E09\u7EC4\u4E2D\u7684\u4E24\u7EC4\uFF0C\u6216\u63A5\u53D7\u5BB5\u7981\u7684\u4F9B\u7ED9\u4E0E\u751F\u6D3B\u4EE3\u4EF7\u3002\u519C\u6237\u76EE\u524D\u6301\u6709\u4E00\u679A\u5370\u3002", "GREENFALL LANTERN-WATCH: WIN A NON-LETHAL DRILL, ASSIGN TWO OF THREE CITIZEN SEALS, OR ACCEPT THE CURFEW'S SUPPLY AND TOWN-LIFE COST. THE FIELD HANDS CURRENTLY HOLD ONE SEAL.", L"\u706F\u706B\u5B88\u5099\u3002\u8A13\u7DF4\u306B\u52DD\u3064\u304B\u3001\u4E09\u96C6\u56E3\u306E\u4E8C\u3064\u306B\u5370\u3092\u6E21\u3059\u304B\u3001\u591C\u9593\u5916\u51FA\u7981\u6B62\u306E\u7269\u8CC7\u3068\u751F\u6D3B\u306E\u4EE3\u511F\u3092\u53D7\u3051\u5165\u308C\u3088\u3002\u8FB2\u592B\u304C\u4E00\u5370\u3092\u6301\u3064\u3002" }
		,{ "WATCH CHARTER RESULT / {outcome} / FUTURE MILITIA CHANGED", L"\u5B88\u671B\u7AE0\u7A0B\u7ED3\u679C / {outcome} / \u672A\u6765\u6C11\u5175\u5DF2\u6539\u53D8", "WATCH CHARTER RESULT / {outcome} / FUTURE MILITIA CHANGED", L"\u5B88\u5099\u61B2\u7AE0\u7D50\u679C / {outcome} / \u4ECA\u5F8C\u306E\u6C11\u5175\u304C\u5909\u5316" }
		,{ "DRILL OR CURFEW / CITIZEN SEALS {seals}/2 / COUNCIL ACTS IN {seconds}S", L"\u64CD\u7EC3\u6216\u5BB5\u7981 / \u5C45\u6C11\u5F81\u52DF\u5370 {seals}/2 / \u8BAE\u4F1A\u5C06\u5728{seconds}\u79D2\u540E\u884C\u52A8", "DRILL OR CURFEW / CITIZEN SEALS {seals}/2 / COUNCIL ACTS IN {seconds}S", L"\u8A13\u7DF4\u307E\u305F\u306F\u591C\u9593\u5916\u51FA\u7981\u6B62 / \u4F4F\u6C11\u5370 {seals}/2 / \u8A55\u8B70\u4F1A\u307E\u3067{seconds}\u79D2" }
		,{ "SEALS {seals}/2 / CHOOSE RULE", L"\u5F81\u52DF\u5370 {seals}/2 / \u9009\u62E9\u89C4\u5219", "SEALS {seals}/2 / CHOOSE RULE", L"\u5370 {seals}/2 / \u898F\u5247\u3092\u9078\u629E" }

		,{ "The player won Greenfall's non-lethal watch drill; trained wardens now anchor the lantern roads", L"\u73A9\u5BB6\u8D62\u5F97\u7EFF\u843D\u9547\u975E\u81F4\u547D\u5B88\u671B\u64CD\u7EC3\uFF1B\u53D7\u8BAD\u5B88\u536B\u73B0\u5DF2\u9A7B\u5B88\u706F\u706B\u9053\u8DEF", "The player won Greenfall's non-lethal watch drill; trained wardens now anchor the lantern roads", L"\u30D7\u30EC\u30A4\u30E4\u30FC\u306F\u975E\u6BBA\u50B7\u5B88\u5099\u8A13\u7DF4\u306B\u52DD\u3061\u3001\u8A13\u7DF4\u6E08\u307F\u885B\u5175\u304C\u706F\u706B\u8857\u9053\u3092\u652F\u3048\u308B" }
		,{ "The player rang Greenfall's muster bell after assigning two citizen enlistment seals; the excluded group remained at civilian work", L"\u73A9\u5BB6\u5206\u914D\u4E24\u679A\u5C45\u6C11\u5F81\u52DF\u5370\u540E\u6572\u54CD\u96C6\u7ED3\u949F\uFF1B\u672A\u5165\u9009\u7FA4\u4F53\u7559\u5728\u6C11\u751F\u5C97\u4F4D", "The player rang Greenfall's muster bell after assigning two citizen enlistment seals; the excluded group remained at civilian work", L"\u4F4F\u6C11\u52DF\u5175\u5370\u4E8C\u3064\u3092\u5272\u308A\u5F53\u3066\u3066\u9418\u3092\u9CF4\u3089\u3057\u3001\u9078\u5916\u96C6\u56E3\u306F\u6C11\u9593\u306E\u4ED5\u4E8B\u306B\u6B8B\u3063\u305F" }
		,{ "The player signed Greenfall's curfew writ; night security rose while stalls, supply, and town life paid the cost", L"\u73A9\u5BB6\u7B7E\u7F72\u7EFF\u843D\u9547\u5BB5\u7981\u4EE4\uFF1B\u591C\u95F4\u6CBB\u5B89\u63D0\u9AD8\uFF0C\u644A\u4F4D\u3001\u4F9B\u7ED9\u4E0E\u57CE\u9547\u751F\u6D3B\u627F\u62C5\u4EE3\u4EF7", "The player signed Greenfall's curfew writ; night security rose while stalls, supply, and town life paid the cost", L"\u591C\u9593\u5916\u51FA\u7981\u6B62\u4EE4\u306B\u7F72\u540D\u3057\u3001\u6CBB\u5B89\u306F\u5411\u4E0A\u3057\u305F\u304C\u9732\u5E97\u30FB\u7269\u8CC7\u30FB\u753A\u306E\u66AE\u3089\u3057\u304C\u4EE3\u511F\u3092\u6255\u3063\u305F" }
		,{ "Without player intervention, Greenfall's council formed a limited night watch that modestly improves roads while straining daily life", L"\u73A9\u5BB6\u672A\u4ECB\u5165\uFF0C\u7EFF\u843D\u9547\u8BAE\u4F1A\u81EA\u884C\u7EC4\u5EFA\u6709\u9650\u591C\u5DE1\u961F\uFF1B\u9053\u8DEF\u7565\u6709\u6539\u5584\uFF0C\u65E5\u5E38\u751F\u6D3B\u627F\u53D7\u538B\u529B", "Without player intervention, Greenfall's council formed a limited night watch that modestly improves roads while straining daily life", L"\u4ECB\u5165\u306A\u3057\u306B\u8A55\u8B70\u4F1A\u304C\u9650\u5B9A\u591C\u8B66\u968A\u3092\u7DE8\u6210\u3057\u3001\u8857\u9053\u3092\u5C11\u3057\u6539\u5584\u3059\u308B\u4E00\u65B9\u3067\u751F\u6D3B\u306B\u8CA0\u62C5\u3092\u304B\u3051\u305F" }
		,{ "Greenfall opened a public lantern-watch muster: win a non-lethal drill, enlist exactly two citizen groups, or sign a costly curfew", L"\u7EFF\u843D\u9547\u5F00\u542F\u516C\u5F00\u706F\u706B\u5B88\u671B\u96C6\u7ED3\uFF1A\u8D62\u5F97\u975E\u81F4\u547D\u64CD\u7EC3\u3001\u51C6\u786E\u5F81\u52DF\u4E24\u4E2A\u5C45\u6C11\u7FA4\u4F53\uFF0C\u6216\u7B7E\u7F72\u4EE3\u4EF7\u9AD8\u6602\u7684\u5BB5\u7981\u4EE4", "Greenfall opened a public lantern-watch muster: win a non-lethal drill, enlist exactly two citizen groups, or sign a costly curfew", L"\u516C\u958B\u706F\u706B\u5B88\u5099\u62DB\u96C6\u304C\u59CB\u307E\u3063\u305F\u3002\u975E\u6BBA\u50B7\u8A13\u7DF4\u3001\u4F4F\u6C11\u4E8C\u96C6\u56E3\u306E\u52DF\u5175\u3001\u9AD8\u30B3\u30B9\u30C8\u306E\u591C\u9593\u5916\u51FA\u7981\u6B62\u304B\u3089\u9078\u3079" }
		,{ "APPLY FOR A FIRST FIELD LICENSE", L"申领第一份实地资格", "APPLY FOR A FIRST FIELD LICENSE", L"最初の実地資格を申請" }
		,{ "FIRST FIELD LICENSE AVAILABLE", L"第一份实地资格可申请", "FIRST FIELD LICENSE AVAILABLE", L"最初の実地資格を申請可能" }
		,{ "FIELD TRIAL IN PROGRESS", L"实地试炼进行中", "FIELD TRIAL IN PROGRESS", L"実地試験進行中" }
		,{ "RETURN FOR GUILD CERTIFICATION", L"返回公会接受认证", "RETURN FOR GUILD CERTIFICATION", L"ギルド認定のため帰還" }
		,{ "FIRST FIELD LICENSE CERTIFIED", L"第一份实地资格已认证", "FIRST FIELD LICENSE CERTIFIED", L"最初の実地資格を認定済み" }
		,{ "GREENFALL GUILD · FIRST FIELD LICENSE", L"绿落镇公会 · 第一份实地资格", "GREENFALL GUILD · FIRST FIELD LICENSE", L"グリーンフォールギルド · 最初の実地資格" }
		,{ "CHOOSE WHAT THE WORLD WILL RECOGNIZE", L"选择这个世界将承认的身份", "CHOOSE WHAT THE WORLD WILL RECOGNIZE", L"この世界に認めさせる役割を選ぶ" }
		,{ "RESUME PICK", L"履历推荐", "RESUME PICK", L"前世の履歴推薦" }
		,{ "THE RECEPTIONIST WHO SIGNS IT", L"为资格签印的接待员", "THE RECEPTIONIST WHO SIGNS IT", L"資格に署名する受付係" }
		,{ "GREENFALL GUILD RECEPTION", L"绿落镇冒险者公会前台", "GREENFALL GUILD RECEPTION", L"グリーンフォール冒険者ギルド受付" }
		,{ "EVIDENCE, RISK AND PERMANENT BENEFIT", L"证据、风险与永久收益", "EVIDENCE, RISK AND PERMANENT BENEFIT", L"証拠・危険・恒久効果" }
		,{ "PREVIOUS-LIFE RECOMMENDATION", L"前世履历推荐", "PREVIOUS-LIFE RECOMMENDATION", L"前世の履歴推薦" }
		,{ "FAILURE OR COST", L"失败条件或代价", "FAILURE OR COST", L"失敗条件または代価" }
		,{ "CERTIFIED CONSEQUENCE", L"认证后的实际结果", "CERTIFIED CONSEQUENCE", L"認定後の実効果" }
		,{ "W/S SELECT   E / CLICK REGISTER OR CERTIFY   ESC CLOSE", L"W/S 选择   E / 单击 登记或认证   ESC 关闭", "W/S SELECT   E / CLICK REGISTER OR CERTIFY   ESC CLOSE", L"W/S 選択   E / クリック 登録または認定   ESC 閉じる" }
		,{ "VANGUARD FIELD WITNESS", L"前线见证人", "VANGUARD FIELD WITNESS", L"前衛実地証人" }
		,{ "MOONPATH SURVEYOR", L"月径测绘员", "MOONPATH SURVEYOR", L"月径測量士" }
		,{ "HEARTH QUARTERMASTER", L"炉火军需员", "HEARTH QUARTERMASTER", L"炉辺補給士" }
		,{ "With Nia present, defeat one real Wild Forest hostile pressure after registration.", L"登记后带妮娅进入野林，亲自击败一股真实敌对压力。", "With Nia present, defeat one real Wild Forest hostile pressure after registration.", L"登録後、ニアを伴って野森の敵対勢力を一つ撃破する。" }
		,{ "Inspect any 2 distinct Moonpath landmarks with Nia after registration.", L"登记后与妮娅亲自检查任意两处不同的月径地标。", "Inspect any 2 distinct Moonpath landmarks with Nia after registration.", L"登録後、ニアと異なる月径の目印を二か所調査する。" }
		,{ "Cook and share 2 different trail meals with Nia after registration.", L"登记后在林间炊事架制作并与妮娅分享两道不同料理。", "Cook and share 2 different trail meals with Nia after registration.", L"登録後、異なる野外料理を二品作りニアと分け合う。" }
		,{ "Combat risk | retreat without a victory records no evidence", L"战斗风险｜未获胜便撤退不会留下证据", "Combat risk | retreat without a victory records no evidence", L"戦闘リスク｜勝利せず撤退すると証拠なし" }
		,{ "Route commitment | repeated landmarks do not count | early retreat erases field notes", L"路线投入｜重复地标不计数｜过早撤退会作废笔记", "Route commitment | repeated landmarks do not count | early retreat erases field notes", L"経路への覚悟｜同じ目印は無効｜早期撤退で記録消失" }
		,{ "Material opportunity cost | repeating the same meal does not count", L"消耗真实材料｜重复同一道料理不计数", "Material opportunity cost | repeating the same meal does not count", L"素材の機会費用｜同じ料理の反復は無効" }
		,{ "+15 maximum health | Vanguard field seal | Melee and Guard practice", L"最大生命 +15｜先锋行会印｜近战与防御历练", "+15 maximum health | Vanguard field seal | Melee and Guard practice", L"最大HP +15｜前衛実地印｜近接・防御訓練" }
		,{ "+20 maximum stamina | Survey field seal | Survival practice", L"最大耐力 +20｜测绘行会印｜生存历练", "+20 maximum stamina | Survey field seal | Survival practice", L"最大スタミナ +20｜測量実地印｜生存訓練" }
		,{ "+4 kg carry | future shared meals restore +10 HP | Quartermaster seal", L"负重 +4 千克｜今后共餐额外恢复 10 生命｜军需行会印", "+4 kg carry | future shared meals restore +10 HP | Quartermaster seal", L"積載 +4kg｜今後の共食でHPを追加10回復｜補給士印" }
		,{ "Your previous-life record recommends Vanguard Field Witness. It is advice, not a restriction.", L"前世履历推荐前线见证人；这只是建议，不会锁定选择。", "Your previous-life record recommends Vanguard Field Witness. It is advice, not a restriction.", L"前世の履歴は前衛実地証人を推薦。助言であり制限ではない。" }
		,{ "Your previous-life record recommends Moonpath Surveyor. It is advice, not a restriction.", L"前世履历推荐月径测绘员；这只是建议，不会锁定选择。", "Your previous-life record recommends Moonpath Surveyor. It is advice, not a restriction.", L"前世の履歴は月径測量士を推薦。助言であり制限ではない。" }
		,{ "Your previous-life record recommends Hearth Quartermaster. It is advice, not a restriction.", L"前世履历推荐炉火军需员；这只是建议，不会锁定选择。", "Your previous-life record recommends Hearth Quartermaster. It is advice, not a restriction.", L"前世の履歴は炉辺補給士を推薦。助言であり制限ではない。" }
		,{ "Greenfall Guild has reclassified unpaid probation as supervised professional development.", L"绿落镇公会已把“无薪试用期”重新归类为“有人监督的职业发展”。", "Greenfall Guild has reclassified unpaid probation as supervised professional development.", L"ギルドは「無給試用期間」を「監督付き職業開発」に再分類した。" }
		,{ "Choose one practical path. The recommendation never locks the form.", L"选择一条亲自实践的方向；履历推荐绝不会锁住申请表。", "Choose one practical path. The recommendation never locks the form.", L"実践する道を一つ選ぶ。履歴推薦が申請を縛ることはない。" }
		,{ "FIELD EVIDENCE READY - RETURN TO RECEPTION", L"实地证据齐全——返回公会前台", "FIELD EVIDENCE READY - RETURN TO RECEPTION", L"実地証拠完了——受付へ戻る" }
		,{ "CERTIFIED", L"已认证", "CERTIFIED", L"認定済み" }
		,{ "BACK TO GUILD RECEPTION", L"返回公会接待对话", "BACK TO GUILD RECEPTION", L"ギルド受付の会話へ戻る" }
		,{ "Keep the current evidence and return to conversation.", L"保留当前实地证据并返回当面对话。", "Keep the current evidence and return to conversation.", L"現在の証拠を保持して対面会話へ戻る。" }
		,{ "Reach level 2 through meaningful play before applying.", L"先通过有意义的实际行动达到 2 级。", "Reach level 2 through meaningful play before applying.", L"意味のある行動でレベル2に達してから申請する。" }
		,{ "Recruit Nia in person; every first field trial needs a witness.", L"先当面招募妮娅；第一份实地资格必须有人见证。", "Recruit Nia in person; every first field trial needs a witness.", L"まずニアを対面で勧誘する。最初の実地試験には証人が必要。" }
		,{ "Confirm an otherworld origin first.", L"先确认异世界出身。", "Confirm an otherworld origin first.", L"先に異世界の出自を確定する。" }
		,{ "Register this path at the Greenfall reception.", L"在绿落镇公会前台登记这条方向。", "Register this path at the Greenfall reception.", L"グリーンフォール受付でこの道を登録する。" }
		,{ "This record already holds its first field license. Advanced cross-training comes later.", L"这份档案已经取得第一资格；高阶兼修将在之后开放。", "This record already holds its first field license. Advanced cross-training comes later.", L"この記録は最初の資格を取得済み。上級兼修は後に開放される。" }
		,{ "Field evidence already exists. Finish the registered path before changing the form.", L"已有实地证据；先完成当前登记方向，不能临时改表。", "Field evidence already exists. Finish the registered path before changing the form.", L"実地証拠がある。登録した道を終えるまで変更できない。" }
		,{ "Greenfall Vanguard Field Seal", L"绿落镇先锋实地印", "Greenfall Vanguard Field Seal", L"グリーンフォール前衛実地印" }
		,{ "Greenfall Moonpath Survey Seal", L"绿落镇月径测绘印", "Greenfall Moonpath Survey Seal", L"グリーンフォール月径測量印" }
		,{ "Greenfall Hearth Quartermaster Seal", L"绿落镇炉火军需印", "Greenfall Hearth Quartermaster Seal", L"グリーンフォール炉辺補給印" }
		,{ "Credential", L"个人凭证", "Credential", L"個人資格証" }
		,{ "Certified in the Greenfall Guild ledger", L"绿落镇冒险者公会登记认证", "Certified in the Greenfall Guild ledger", L"グリーンフォール冒険者ギルド台帳で認定" }
		,{ "Continue the registered field objective; return here when the evidence is complete.", L"继续已登记的实地目标；证据齐全后返回这里。", "Continue the registered field objective; return here when the evidence is complete.", L"登録済みの実地目標を続け、証拠が揃ったらここへ戻る。" }
		,{ "This first field license is certified and its permanent benefit is active.", L"第一份实地资格已经认证，永久收益现已生效。", "This first field license is certified and its permanent benefit is active.", L"最初の実地資格は認定済みで、恒久効果が有効になっている。" }
		,{ "A bronze guild shield stamped after real field danger. The reverse calls survival 'satisfactory paperwork'.", L"经历真实危险后盖印的青铜公会盾；背面把幸存称作“文书基本合格”。", "A bronze guild shield stamped after real field danger. The reverse calls survival 'satisfactory paperwork'.", L"実地の危険を越えて刻印された青銅盾。裏面では生還を「書類上良好」と呼ぶ。" }
		,{ "A silver compass seal earned with muddy boots and two landmarks that could not be filed remotely.", L"靠沾泥的靴子和两处无法远程填表的地标换来的银色罗盘印。", "A silver compass seal earned with muddy boots and two landmarks that could not be filed remotely.", L"泥だらけの靴と遠隔申請できない二つの目印で得た銀の羅針印。" }
		,{ "A copper kettle seal certifying that feeding an adventuring party is logistics, not suspiciously armed catering.", L"铜壶印证明：喂饱冒险队属于后勤，不是可疑的武装餐饮。", "A copper kettle seal certifying that feeding an adventuring party is logistics, not suspiciously armed catering.", L"冒険隊を養うのは兵站であり怪しい武装給食ではない、と証明する銅鍋印。" }
		,{ "THE FIELD TRIAL IS ENTERED IN THE LEDGER.", L"实地试炼已登记入册。", "THE FIELD TRIAL IS ENTERED IN THE LEDGER.", L"実地試験を台帳に登録した。" }
		,{ "THE GUILD CHECKS YOUR FIELD EVIDENCE.", L"公会正在核验你的实地证据。", "THE GUILD CHECKS YOUR FIELD EVIDENCE.", L"ギルドが実地証拠を確認している。" }
		,{ "First Field License", L"第一份实地资格", "First Field License", L"最初の実地資格" }
		,{ "The receptionist will only certify evidence earned in the world.", L"接待员只会认证你在真实世界行动中取得的证据。", "The receptionist will only certify evidence earned in the world.", L"受付係が認定するのは、実際の世界で得た証拠だけだ。" }
		,{ "Vanguard trial registered. Take Nia into Wild Forest and survive a real hostile victory.", L"前线试炼已登记。带妮娅进入野林，亲自赢下一场真实敌对战斗。", "Vanguard trial registered. Take Nia into Wild Forest and survive a real hostile victory.", L"前衛試験を登録。ニアを伴い野森で実際の敵対戦に勝利せよ。" }
		,{ "Surveyor trial registered. Inspect two different Moonpath landmarks with Nia.", L"测绘试炼已登记。与妮娅亲自调查两处不同的月径地标。", "Surveyor trial registered. Inspect two different Moonpath landmarks with Nia.", L"測量試験を登録。ニアと異なる月径の目印を二か所調査せよ。" }
		,{ "Quartermaster trial registered. Share two different trail meals with Nia.", L"军需试炼已登记。与妮娅分享两道不同的野外料理。", "Quartermaster trial registered. Share two different trail meals with Nia.", L"補給試験を登録。ニアと異なる野外料理を二品分け合え。" }
		,{ "Certified as a Vanguard Field Witness. Maximum health increased by 15.", L"已认证为前线见证人；最大生命提高 15。", "Certified as a Vanguard Field Witness. Maximum health increased by 15.", L"前衛実地証人に認定。最大HPが15増加した。" }
		,{ "Certified as a Moonpath Surveyor. Maximum stamina increased by 20.", L"已认证为月径测绘员；最大耐力提高 20。", "Certified as a Moonpath Surveyor. Maximum stamina increased by 20.", L"月径測量士に認定。最大スタミナが20増加した。" }
		,{ "Certified as a Hearth Quartermaster. Carry capacity increased by 4 kg and shared meals recover 10 extra health.", L"已认证为炉火军需员；负重提高 4 千克，共餐额外恢复 10 生命。", "Certified as a Hearth Quartermaster. Carry capacity increased by 4 kg and shared meals recover 10 extra health.", L"炉辺補給士に認定。積載が4kg増え、共食でHPを追加10回復する。" }
		,{ "A real Wild Forest hostile victory is witnessed. Return to Greenfall reception for certification.", L"一场真实的野林战斗胜利已由同伴见证；返回绿落镇前台认证。", "A real Wild Forest hostile victory is witnessed. Return to Greenfall reception for certification.", L"野森での実戦勝利が証言された。認定のため受付へ戻れ。" }
		,{ "One distinct Moonpath landmark verified. Inspect another landmark before returning.", L"已核验一处月径地标；返回前再调查另一处。", "One distinct Moonpath landmark verified. Inspect another landmark before returning.", L"月径の目印を一か所確認。帰還前に別の目印を調査せよ。" }
		,{ "Two distinct Moonpath landmarks verified. Return to Greenfall reception for certification.", L"已核验两处不同的月径地标；返回绿落镇前台认证。", "Two distinct Moonpath landmarks verified. Return to Greenfall reception for certification.", L"異なる月径の目印を二か所確認。認定のため受付へ戻れ。" }
		,{ "The survey trial ended after one landmark. The guild requires two observations from the same committed field outing.", L"测绘试炼在一处地标后便结束；公会要求同一次投入的实地外出完成两项观察。", "The survey trial ended after one landmark. The guild requires two observations from the same committed field outing.", L"目印一か所で測量試験を終了した。同じ実地外出中の二観測が必要だ。" }
		,{ "One distinct trail meal was shared for the quartermaster trial. Prepare a different recipe next.", L"军需试炼已完成一道不同料理的共餐；下一次须准备另一种配方。", "One distinct trail meal was shared for the quartermaster trial. Prepare a different recipe next.", L"補給試験で一品を共食した。次は異なる料理を用意せよ。" }
		,{ "Two different trail meals were shared with Nia. Return to Greenfall reception for certification.", L"已与妮娅分享两道不同的野外料理；返回绿落镇前台认证。", "Two different trail meals were shared with Nia. Return to Greenfall reception for certification.", L"ニアと異なる野外料理を二品共食した。認定のため受付へ戻れ。" }
		,{ "Register a field trial before asking the guild to certify it.", L"先在前台登记一项实地试炼，公会才能认证。", "Register a field trial before asking the guild to certify it.", L"認定を求める前に実地試験を登録せよ。" }
		,{ "This record already has its first field license.", L"这份档案已经持有第一份实地资格。", "This record already has its first field license.", L"この記録は最初の実地資格を取得済みだ。" }
		,{ "A personal guild credential stays with the adventurer named in its ledger.", L"公会个人凭证必须由台账中登记的冒险者本人保管。", "A personal guild credential stays with the adventurer named in its ledger.", L"ギルドの個人資格証は台帳に記された冒険者本人が携帯する。" }
		,{ "REVIEW FIRST FIELD LICENSE", L"查看第一份实地资格", "REVIEW FIRST FIELD LICENSE", L"最初の実地資格を確認" }
		,{ "OPEN LICENSED FIELD DISPATCH", L"查看资格专属实地委托", "OPEN LICENSED FIELD DISPATCH", L"資格専用の実地依頼を開く" }
		,{ "GREENFALL GUILD · LICENSED FIELD DISPATCH", L"绿落镇公会 · 资格专属实地委托", "GREENFALL GUILD · LICENSED FIELD DISPATCH", L"グリーンフォールギルド · 資格専用実地依頼" }
		,{ "YOUR SEAL CHANGES THE RESCUE METHOD", L"你的行会印会改变救援方法", "YOUR SEAL CHANGES THE RESCUE METHOD", L"あなたの印が救助方法を変える" }
		,{ "RECEPTION -> WILD FOREST -> PELL -> REPORT", L"前台 → 野林 → 佩尔 → 回报", "RECEPTION -> WILD FOREST -> PELL -> REPORT", L"受付 → 野森 → ペル → 報告" }
		,{ "HOLLOW BELL COURIER · SHRINE OVERLOOK", L"空铃驿差 · 月径神龛眺望台", "HOLLOW BELL COURIER · SHRINE OVERLOOK", L"空鐘の配達人 · 月径の祠展望台" }
		,{ "LIVE CONTRACT: ACTION, RISK AND CONSEQUENCE", L"当前委托：行动、风险与后果", "LIVE CONTRACT: ACTION, RISK AND CONSEQUENCE", L"進行中の依頼：行動・危険・結果" }
		,{ "FIELD METHOD", L"资格专属方法", "FIELD METHOD", L"資格専用の方法" }
		,{ "PREPARE", L"出发准备", "PREPARE", L"出発準備" }
		,{ "FAILURE OR WITHDRAWAL", L"失败或撤销代价", "FAILURE OR WITHDRAWAL", L"失敗または辞退の代価" }
		,{ "CURRENT EVIDENCE", L"当前现场证据", "CURRENT EVIDENCE", L"現在の現場証拠" }
		,{ "NEXT ACTION", L"下一项行动", "NEXT ACTION", L"次の行動" }
		,{ "REPORT CONSEQUENCE", L"回报奖励与持续后果", "REPORT CONSEQUENCE", L"報告報酬と持続結果" }
		,{ "W/S SELECT   E / CLICK ACT   ESC CLOSE", L"W/S 选择   E / 单击 执行   ESC 关闭", "W/S SELECT   E / CLICK ACT   ESC CLOSE", L"W/S 選択   E / クリック 実行   ESC 閉じる" }
		,{ "ACTIVE LICENSE METHOD", L"当前资格可用方法", "ACTIVE LICENSE METHOD", L"現在の資格で使える方法" }
		,{ "OTHER FIRST-SEAL METHOD", L"其他第一行会印的方法", "OTHER FIRST-SEAL METHOD", L"別の第一印の方法" }
		,{ "HOLLOW BELL COURIER RESCUE", L"空铃驿差救援", "HOLLOW BELL COURIER RESCUE", L"空鐘の配達人救助" }
		,{ "LICENSED WORK AVAILABLE", L"已有资格专属工作", "LICENSED WORK AVAILABLE", L"資格専用の仕事あり" }
		,{ "FIELD DISPATCH ACTIVE", L"实地委托进行中", "FIELD DISPATCH ACTIVE", L"実地依頼進行中" }
		,{ "PELL IS SAFE · REPORT TO GREENFALL", L"佩尔已经安全 · 返回绿落镇回报", "PELL IS SAFE · REPORT TO GREENFALL", L"ペルは安全 · グリーンフォールへ報告" }
		,{ "FIRST LICENSED DISPATCH RECORDED", L"首份资格委托已经入档", "FIRST LICENSED DISPATCH RECORDED", L"最初の資格依頼を記録済み" }
		,{ "FIRST FIELD LICENSE REQUIRED", L"需要第一份实地资格", "FIRST FIELD LICENSE REQUIRED", L"最初の実地資格が必要" }
		,{ "VANGUARD CLEARING ORDER", L"先锋清场令", "VANGUARD CLEARING ORDER", L"前衛の掃討命令" }
		,{ "SURVEYOR RETURN LINE", L"测绘返程线", "SURVEYOR RETURN LINE", L"測量士の帰還線" }
		,{ "QUARTERMASTER RELIEF SERVING", L"军需救援餐", "QUARTERMASTER RELIEF SERVING", L"補給士の救援食" }
		,{ "VANGUARD CLEARING ORDER · YOUR FIELD METHOD", L"先锋清场令 · 你的实地方法", "VANGUARD CLEARING ORDER · YOUR FIELD METHOD", L"前衛の掃討命令 · あなたの実地方法" }
		,{ "SURVEYOR RETURN LINE · YOUR FIELD METHOD", L"测绘返程线 · 你的实地方法", "SURVEYOR RETURN LINE · YOUR FIELD METHOD", L"測量士の帰還線 · あなたの実地方法" }
		,{ "QUARTERMASTER RELIEF SERVING · YOUR FIELD METHOD", L"军需救援餐 · 你的实地方法", "QUARTERMASTER RELIEF SERVING · YOUR FIELD METHOD", L"補給士の救援食 · あなたの実地方法" }
		,{ "VANGUARD CLEARING ORDER · OTHER LICENSE", L"先锋清场令 · 其他资格", "VANGUARD CLEARING ORDER · OTHER LICENSE", L"前衛の掃討命令 · 別資格" }
		,{ "SURVEYOR RETURN LINE · OTHER LICENSE", L"测绘返程线 · 其他资格", "SURVEYOR RETURN LINE · OTHER LICENSE", L"測量士の帰還線 · 別資格" }
		,{ "QUARTERMASTER RELIEF SERVING · OTHER LICENSE", L"军需救援餐 · 其他资格", "QUARTERMASTER RELIEF SERVING · OTHER LICENSE", L"補給士の救援食 · 別資格" }
		,{ "Defeat one real Wild Forest hostile pressure, then reach Pell at the Shrine Overlook.", L"击败一股真实的野林敌对压力，再前往月径神龛眺望台寻找佩尔。", "Defeat one real Wild Forest hostile pressure, then reach Pell at the Shrine Overlook.", L"野森の敵対勢力を一つ撃破し、祠展望台のペルへ向かう。" }
		,{ "Inspect two different Moonpath landmarks, then guide Pell from the Shrine Overlook.", L"调查两处不同的月径地标，再从神龛眺望台为佩尔引路。", "Inspect two different Moonpath landmarks, then guide Pell from the Shrine Overlook.", L"異なる月径の目印を二つ調べ、祠展望台からペルを案内する。" }
		,{ "Cook one real trail meal after accepting, then carry its relief to Pell at the Shrine Overlook.", L"签收后在林间厨房制作一道真实料理，再把救援餐带给神龛眺望台的佩尔。", "Cook one real trail meal after accepting, then carry its relief to Pell at the Shrine Overlook.", L"受注後に野外料理を一品作り、祠展望台のペルへ届ける。" }
		,{ "Bring health, a working weapon, and Nia; the guild does not accept dramatic limping as a battle plan.", L"带上生命补给、能用的武器和妮娅；公会不承认“气势十足地跛行”属于作战计划。", "Bring health, a working weapon, and Nia; the guild does not accept dramatic limping as a battle plan.", L"回復、使える武器、ニアを連れて行け。派手な足取りは作戦として受理されない。" }
		,{ "Your two landmarks choose a sheltered ridge, quick ravine, or intercepted trail result.", L"你选择的两处地标会形成庇护山脊、快速沟道或拦截小径三种返程结果。", "Your two landmarks choose a sheltered ridge, quick ravine, or intercepted trail result.", L"二つの目印の組合せで、庇護の尾根・速い谷・迎撃路の帰還結果が決まる。" }
		,{ "Broth is steady, slime skewers are fast and questionable, hunter stew spends the rarest material.", L"月叶汤稳妥，史莱姆串恢复快但很可疑，猎手炖锅会消耗最稀有的材料。", "Broth is steady, slime skewers are fast and questionable, hunter stew spends the rarest material.", L"月葉スープは堅実、スライム串は速く怪しく、狩人シチューは希少素材を使う。" }
		,{ "Real combat and defeat risk | withdrawing loses 1 guild reputation", L"真实战斗与战败风险｜撤销委托损失 1 点公会声誉", "Real combat and defeat risk | withdrawing loses 1 guild reputation", L"実戦と敗北の危険｜辞退でギルド評判を1失う" }
		,{ "Route and hostile pressure | repeated landmarks do not count | withdrawal erases notes and 1 reputation", L"路线与敌对压力｜重复地标不计数｜撤销会抹除笔记并损失 1 点声誉", "Route and hostile pressure | repeated landmarks do not count | withdrawal erases notes and 1 reputation", L"経路と敵対圧力｜同じ目印は無効｜辞退で記録と評判1を失う" }
		,{ "Materials are consumed normally | withdrawal refunds neither dinner nor 1 reputation", L"材料照常消耗｜撤销不会退还晚餐，还会损失 1 点声誉", "Materials are consumed normally | withdrawal refunds neither dinner nor 1 reputation", L"素材は通常消費｜辞退しても食事も評判1も戻らない" }
		,{ "Greenfall Watch +2 | the courier returns behind a cleared road", L"绿落镇守望关系 +2｜驿差沿已清理的道路返程", "Greenfall Watch +2 | the courier returns behind a cleared road", L"グリーンフォール守備関係 +2｜掃討済みの道から帰還" }
		,{ "Greenfall Market +2 | the chosen return line enters the guild ledger", L"绿落镇市场关系 +2｜所选返程线写入公会台账", "Greenfall Market +2 | the chosen return line enters the guild ledger", L"グリーンフォール市場関係 +2｜選んだ帰還線を台帳に記録" }
		,{ "Greenfall Market +2 | Nia bond +2 | the chosen meal becomes part of Pell's rescue story", L"绿落镇市场关系 +2｜妮娅羁绊 +2｜所选料理成为佩尔救援经历的一部分", "Greenfall Market +2 | Nia bond +2 | the chosen meal becomes part of Pell's rescue story", L"市場関係 +2｜ニア絆 +2｜選んだ料理がペル救助譚の一部になる" }
		,{ "CLEARING EVIDENCE 1/1 · PELL CAN BE REACHED", L"清场证据 1/1 · 可以前往佩尔所在地", "CLEARING EVIDENCE 1/1 · PELL CAN BE REACHED", L"掃討証拠 1/1 · ペルへ向かえる" }
		,{ "CLEARING EVIDENCE 0/1 · DEFEAT A REAL FOREST HOSTILE", L"清场证据 0/1 · 击败一名真实野林敌人", "CLEARING EVIDENCE 0/1 · DEFEAT A REAL FOREST HOSTILE", L"掃討証拠 0/1 · 野森の実敵を撃破" }
		,{ "RELIEF MEAL 0/1 · COOK AT THE WILD FOREST KITCHEN", L"救援料理 0/1 · 前往野林厨房制作", "RELIEF MEAL 0/1 · COOK AT THE WILD FOREST KITCHEN", L"救援食 0/1 · 野森の台所で調理" }
		,{ "Accept at Greenfall reception; your certified field seal determines the rescue method.", L"在绿落镇前台签收；你已认证的行会印会决定救援方法。", "Accept at Greenfall reception; your certified field seal determines the rescue method.", L"受付で受注する。認定済みの印が救助方法を決める。" }
		,{ "Return to the same Greenfall receptionist and file the rescue report.", L"返回同一位绿落镇接待员处提交救援报告。", "Return to the same Greenfall receptionist and file the rescue report.", L"同じ受付係へ戻り救助報告を提出する。" }
		,{ "Reach Pell Thistlepost at the Moonpath Shrine Overlook and apply your professional evidence.", L"前往月径神龛眺望台找到佩尔·蓟邮，并使用你的专业证据完成救援。", "Reach Pell Thistlepost at the Moonpath Shrine Overlook and apply your professional evidence.", L"月径の祠展望台でペル・シスルポストに会い、専門証拠を救助に使う。" }
		,{ "Pell returned. Your first licensed dispatch is now part of the Greenfall ledger.", L"佩尔已经返城；你的首份资格委托现已写入绿落镇台账。", "Pell returned. Your first licensed dispatch is now part of the Greenfall ledger.", L"ペルは帰還した。最初の資格依頼が台帳に記された。" }
		,{ "Sign the dispatch or step back without penalty.", L"签收委托，或者不承担代价地暂时离开。", "Sign the dispatch or step back without penalty.", L"依頼に署名するか、代償なしで離れる。" }
		,{ "Report at Greenfall reception.", L"返回绿落镇公会前台回报。", "Report at Greenfall reception.", L"グリーンフォール受付で報告する。" }
		,{ "Interact with Pell at the Shrine Overlook.", L"在神龛眺望台与佩尔互动。", "Interact with Pell at the Shrine Overlook.", L"祠展望台でペルと交流する。" }
		,{ "Complete the licensed field action in Wild Forest.", L"在野林完成资格专属的实地行动。", "Complete the licensed field action in Wild Forest.", L"野森で資格専用の実地行動を完了する。" }
		,{ "A silver-rank follow-up will build on this record.", L"之后的银级工作会继续使用这份记录。", "A silver-rank follow-up will build on this record.", L"次の銀級任務はこの記録を土台にする。" }
		,{ "+18 gold | +2 guild reputation | growth | Hollow Bell record seal", L"+18 金｜+2 公会声誉｜成长历练｜空铃委托记录章", "+18 gold | +2 guild reputation | growth | Hollow Bell record seal", L"+18ゴールド｜ギルド評判+2｜成長｜空鐘依頼記録印" }
		,{ "No rescue outcome has been filed yet.", L"尚未登记任何救援结果。", "No rescue outcome has been filed yet.", L"救助結果はまだ記録されていない。" }
		,{ "SIGN THE HOLLOW BELL DISPATCH", L"签收空铃驿差救援委托", "SIGN THE HOLLOW BELL DISPATCH", L"空鐘の配達人救助を受注" }
		,{ "WITHDRAW FIELD DISPATCH", L"撤销当前实地委托", "WITHDRAW FIELD DISPATCH", L"実地依頼を辞退" }
		,{ "FILE PELL'S RESCUE REPORT", L"提交佩尔救援报告", "FILE PELL'S RESCUE REPORT", L"ペル救助報告を提出" }
		,{ "HOLLOW BELL RESCUE · RECORDED", L"空铃救援 · 已入档", "HOLLOW BELL RESCUE · RECORDED", L"空鐘救助 · 記録済み" }
		,{ "FIELD ACTION REQUIRED", L"需要完成实地行动", "FIELD ACTION REQUIRED", L"実地行動が必要" }
		,{ "Erase current evidence | lose 1 guild reputation | spent materials are not refunded", L"清除当前证据｜损失 1 点公会声誉｜已消耗材料不退还", "Erase current evidence | lose 1 guild reputation | spent materials are not refunded", L"証拠を消去｜評判を1失う｜消費素材は返却なし" }
		,{ "This method belongs to a different first field seal; it remains visible so the earlier choice has a legible consequence.", L"这个方法属于另一枚第一行会印；保留显示是为了让先前选择的后果清楚可读。", "This method belongs to a different first field seal; it remains visible so the earlier choice has a legible consequence.", L"この方法は別の第一印に属する。以前の選択結果を読めるよう表示している。" }
		,{ "Hollow Bell Rescue Record", L"空铃驿差救援记录", "Hollow Bell Rescue Record", L"空鐘の配達人救助記録" }
		,{ "A waxed field docket proving that one missing courier became one returned courier. The guild has billed the miracle under routine postage.", L"一份上蜡的实地文书，证明失踪驿差确实变成了归来的驿差；公会把这场奇迹记在“常规邮务”名下。", "A waxed field docket proving that one missing courier became one returned courier. The guild has billed the miracle under routine postage.", L"行方不明の配達人が帰還したことを証明する蝋引き文書。ギルドは奇跡を通常郵便として処理した。" }
		,{ "Filed after returning Pell Thistlepost to Greenfall", L"将佩尔·蓟邮安全送回绿落镇后登记", "Filed after returning Pell Thistlepost to Greenfall", L"ペル・シスルポストを帰還させた後に記録" }
		,{ "Pell Thistlepost", L"佩尔·蓟邮", "Pell Thistlepost", L"ペル・シスルポスト" }
		,{ "Keep the current dispatch state and return to conversation.", L"保留当前委托进度并返回接待对话。", "Keep the current dispatch state and return to conversation.", L"現在の依頼状態を保持して受付会話へ戻る。" }
		,{ "Your field seal determines how Pell can be brought home.", L"你的实地行会印决定如何把佩尔带回家。", "Your field seal determines how Pell can be brought home.", L"あなたの実地印がペルを帰還させる方法を決める。" }
		,{ "The Hollow Bell rescue is already recorded.", L"空铃驿差救援已经入档。", "The Hollow Bell rescue is already recorded.", L"空鐘の配達人救助は記録済みだ。" }
		,{ "Earn and certify a first field license before accepting licensed work.", L"先取得并认证第一份实地资格，才能签收资格专属工作。", "Earn and certify a first field license before accepting licensed work.", L"資格専用の仕事を受ける前に最初の実地資格を取得・認定せよ。" }
		,{ "Dispatch signed. Pell Thistlepost missed the Hollow Bell check-in; follow your licensed field method in Wild Forest.", L"委托已签收。佩尔·蓟邮错过了空铃报到；前往野林执行你的资格专属方法。", "Dispatch signed. Pell Thistlepost missed the Hollow Bell check-in; follow your licensed field method in Wild Forest.", L"依頼を受注。ペル・シスルポストが空鐘の定時連絡を逃した。野森で資格専用の方法を実行せよ。" }
		,{ "There is no unresolved field dispatch that can be withdrawn here.", L"这里没有可撤销的未结实地委托。", "There is no unresolved field dispatch that can be withdrawn here.", L"ここで辞退できる未解決の実地依頼はない。" }
		,{ "Dispatch withdrawn. Field evidence was struck from the ledger; consumed supplies were not refunded. Guild reputation -1.", L"委托已撤销。现场证据从台账中划去；已消耗补给不退还。公会声誉 -1。", "Dispatch withdrawn. Field evidence was struck from the ledger; consumed supplies were not refunded. Guild reputation -1.", L"依頼を辞退。現場証拠は台帳から抹消され、消費物資は返却されない。ギルド評判 -1。" }
		,{ "Pell has not been aided yet. Complete the field method and find the courier at Shrine Overlook.", L"佩尔尚未获救；先完成实地方法，再去神龛眺望台寻找驿差。", "Pell has not been aided yet. Complete the field method and find the courier at Shrine Overlook.", L"ペルはまだ救助されていない。実地方法を完了し、祠展望台で配達人を探せ。" }
		,{ "No rescued courier is waiting to be reported.", L"目前没有等待回报的获救驿差。", "No rescued courier is waiting to be reported.", L"報告を待つ救助済みの配達人はいない。" }
		,{ "Hollow Bell rescue filed: +18 gold, +2 guild reputation, professional growth, and one permanent dispatch record.", L"空铃救援已入档：+18 金、+2 公会声誉、专业成长，以及一份永久委托记录。", "Hollow Bell rescue filed: +18 gold, +2 guild reputation, professional growth, and one permanent dispatch record.", L"空鐘救助を記録：+18ゴールド、ギルド評判+2、専門成長、永久依頼記録を獲得。" }
		,{ "Two distinct return marks are recorded. Reach Pell at Shrine Overlook and choose the route.", L"已记录两处不同返程标记；前往神龛眺望台找到佩尔并确定路线。", "Two distinct return marks are recorded. Reach Pell at Shrine Overlook and choose the route.", L"異なる帰還標識を二つ記録した。祠展望台のペルへ向かい経路を決めよ。" }
		,{ "First return mark recorded. Inspect a different Moonpath landmark before finding Pell.", L"已记录第一处返程标记；寻找佩尔前再调查一处不同的月径地标。", "First return mark recorded. Inspect a different Moonpath landmark before finding Pell.", L"最初の帰還標識を記録。ペルを探す前に別の月径の目印を調査せよ。" }
		,{ "Pell has no active dispatch bearing your seal. Ask the Greenfall receptionist before improvising official rescue paperwork.", L"佩尔身上没有与你行会印对应的有效委托；即兴编造官方救援文书前，请先询问绿落镇接待员。", "Pell has no active dispatch bearing your seal. Ask the Greenfall receptionist before improvising official rescue paperwork.", L"あなたの印が付いた有効依頼はない。公式救助書類を即興で作る前に受付係へ確認せよ。" }
		,{ "Pell is already moving under your field plan. Return to Greenfall reception and file the result.", L"佩尔已经按照你的实地方案返程；回到绿落镇前台登记结果。", "Pell is already moving under your field plan. Return to Greenfall reception and file the result.", L"ペルは実地計画に従って移動中だ。受付へ戻り結果を報告せよ。" }
		,{ "Pell is found, but your licensed rescue evidence is incomplete. Complete your professional evidence before applying aid.", L"已经找到佩尔，但资格救援证据尚不完整；先完成专业证据，再实施救助。", "Pell is found, but your licensed rescue evidence is incomplete. Complete your professional evidence before applying aid.", L"ペルを発見したが資格救助の証拠が不足している。専門証拠を完成してから救助せよ。" }
		,{ "Pell rises behind your cleared line. The courier can return under Vanguard cover; report to Greenfall.", L"佩尔沿你清理出的防线起身；驿差可在先锋掩护下返程，回绿落镇报告。", "Pell rises behind your cleared line. The courier can return under Vanguard cover; report to Greenfall.", L"ペルは掃討線の後方で立ち上がった。前衛の援護で帰還できる。グリーンフォールへ報告せよ。" }
		,{ "Pell follows the two-mark return line. The chosen route is now evidence, not a map-menu guess; report to Greenfall.", L"佩尔沿双标记返程线行动；所选路线已成为现场证据，而不是地图菜单里的猜测。回绿落镇报告。", "Pell follows the two-mark return line. The chosen route is now evidence, not a map-menu guess; report to Greenfall.", L"ペルは二標識の帰還線を進む。選んだ経路は地図メニューの推測ではなく現場証拠になった。報告へ戻れ。" }
		,{ "Pell accepts the packed relief meal and regains the road. Nia insists the recipe name stay out of the medical report.", L"佩尔吃下打包的救援餐并重新上路；妮娅坚持别把配方名写进医疗报告。", "Pell accepts the packed relief meal and regains the road. Nia insists the recipe name stay out of the medical report.", L"ペルは救援食を受け取り再び歩き出した。ニアは治療報告から料理名を外せと言っている。" }
		,{ "The Wild Forest line is clear. Find Pell at Shrine Overlook before returning to Greenfall.", L"野林路线已经清理；返回绿落镇前，先去神龛眺望台找到佩尔。", "The Wild Forest line is clear. Find Pell at Shrine Overlook before returning to Greenfall.", L"野森の経路を掃討した。戻る前に祠展望台でペルを探せ。" }
		,{ "A real trail meal is packed for Pell. Carry it to the Hollow Bell courier at Shrine Overlook.", L"已为佩尔打包一道真实野外料理；把它送到神龛眺望台的空铃驿差手中。", "A real trail meal is packed for Pell. Carry it to the Hollow Bell courier at Shrine Overlook.", L"ペル用の本物の野外食を詰めた。祠展望台の空鐘配達人へ届けよ。" }
		,{ "cleared_road_with_vanguard_cover", L"先锋掩护下沿清理道路返程", "cleared road with Vanguard cover", L"前衛の援護で掃討路を帰還" }
		,{ "sheltered_ridge_return", L"沿庇护山脊安全返程", "sheltered ridge return", L"庇護の尾根から安全帰還" }
		,{ "quick_ravine_return", L"沿快速沟道及时返程", "quick ravine return", L"速い谷筋から帰還" }
		,{ "intercept_trail_return", L"沿拦截小径谨慎返程", "intercept trail return", L"迎撃路から慎重に帰還" }
		,{ "steady_broth_recovery", L"月叶汤带来的稳妥恢复", "steady broth recovery", L"月葉スープによる堅実な回復" }
		,{ "questionable_fast_recovery", L"史莱姆串带来的可疑快速恢复", "questionable fast recovery", L"スライム串による怪しく速い回復" }
		,{ "expedition_stew_recovery", L"猎手炖锅带来的远征级恢复", "expedition stew recovery", L"狩人シチューによる遠征級回復" }
		,{ "THE DISPATCH TAKES YOUR FIELD SEAL.", L"委托已经登记你的实地行会印。", "THE DISPATCH TAKES YOUR FIELD SEAL.", L"依頼に実地印を登録した。" }
		,{ "THE RECEPTIONIST FILES PELL'S RETURN.", L"接待员正在登记佩尔的归来。", "THE RECEPTIONIST FILES PELL'S RETURN.", L"受付係がペルの帰還を記録する。" }
		,{ "THE LEDGER STRIKES THE ACTIVE DISPATCH.", L"台账正在注销当前实地委托。", "THE LEDGER STRIKES THE ACTIVE DISPATCH.", L"台帳から進行中の依頼を抹消する。" }
		,{ "PROFESSION TECHNIQUE", L"职业技", "PROFESSION TECHNIQUE", L"職業技" }
		,{ "LICENSED FIELD TECHNIQUE", L"持证实地职业技", "LICENSED FIELD TECHNIQUE", L"認定実地職業技" }
		,{ "OATH-BRACE", L"誓卫架势", "OATH-BRACE", L"誓衛の構え" }
		,{ "MOONPATH TRACE", L"月径寻迹", "MOONPATH TRACE", L"月径追跡" }
		,{ "FIELD DRESSING", L"战地包扎", "FIELD DRESSING", L"野戦手当" }
		,{ "Earn a first Greenfall field license.", L"先取得一枚绿落镇初级实地资格印。", "Earn a first Greenfall field license.", L"最初のグリーンフォール実地資格を取得する。" }
		,{ "File the Hollow Bell rescue before the guild recognizes a field technique.", L"先登记空铃驿差救援，公会才会承认你的实地职业技。", "File the Hollow Bell rescue before the guild recognizes a field technique.", L"ギルドに実地技を認めさせるには、空鐘救助を記録する。" }
		,{ "Plant the shield before the blow; paperwork calls this advanced risk transfer.", L"在打击落下前立稳盾牌；公文把这叫作“高级风险转移”。", "Plant the shield before the blow; paperwork calls this advanced risk transfer.", L"一撃の前に盾を据える。書類上は『高度な危険移転』だ。" }
		,{ "FIELD ONLY · REAL HOSTILE WITHIN 8.5 M", L"仅限野外 · 8.5 米内存在真实敌人", "FIELD ONLY · REAL HOSTILE WITHIN 8.5 M", L"野外限定 · 8.5M以内に実敵" }
		,{ "18 STAMINA · 0.85 S COMMITMENT · 12 S COOLDOWN", L"18 耐力 · 0.85 秒架势承诺 · 12 秒冷却", "18 STAMINA · 0.85 S COMMITMENT · 12 S COOLDOWN", L"スタミナ18 · 0.85秒固定 · 12秒再使用" }
		,{ "A real blocked hit refunds 10 stamina and grants Guard practice.", L"真正挡住一次攻击返还 10 耐力，并获得防御历练。", "A real blocked hit refunds 10 stamina and grants Guard practice.", L"実際の攻撃を防ぐとスタミナ10を返却し、防御経験を得る。" }
		,{ "Ask the road one precise question before it answers with several new expenses.", L"先向道路问一个精确的问题，免得它用好几笔新开销回答你。", "Ask the road one precise question before it answers with several new expenses.", L"道が複数の出費で答える前に、正確な質問を一つ投げる。" }
		,{ "WILD FOREST / OLD RUINS · REAL TARGET 3-45 M", L"野林／旧遗迹 · 3—45 米内真实目标", "WILD FOREST / OLD RUINS · REAL TARGET 3-45 M", L"野森／旧遺跡 · 3〜45Mの実対象" }
		,{ "14 STAMINA · 6 S TRACE · 10 S COOLDOWN", L"14 耐力 · 6 秒寻迹 · 10 秒冷却", "14 STAMINA · 6 S TRACE · 10 S COOLDOWN", L"スタミナ14 · 6秒追跡 · 10秒再使用" }
		,{ "Reach and interact with the marked entity before the trace fades.", L"在痕迹消失前抵达并互动标记目标。", "Reach and interact with the marked entity before the trace fades.", L"痕跡が消える前に標的へ到達し、交流する。" }
		,{ "Apply one herb, two hands, and the confidence of someone who read half the label.", L"用一株草药、两只手，以及只读了半张说明书的人特有的自信。", "Apply one herb, two hands, and the confidence of someone who read half the label.", L"薬草一本、両手、説明書を半分だけ読んだ者の自信を投入する。" }
		,{ "FIELD ONLY · PLAYER OR PRESENT NIA BELOW 90% HEALTH", L"仅限野外 · 玩家或在场妮娅生命低于 90%", "FIELD ONLY · PLAYER OR PRESENT NIA BELOW 90% HEALTH", L"野外限定 · プレイヤーか同行中のニアがHP90%未満" }
		,{ "1 REAL HERB · 1.15 S INTERRUPTIBLE · 18 S COOLDOWN", L"1 株真实草药 · 1.15 秒可中断 · 18 秒冷却", "1 REAL HERB · 1.15 S INTERRUPTIBLE · 18 S COOLDOWN", L"実薬草1 · 1.15秒中断可 · 18秒再使用" }
		,{ "Complete safely: player +22 HP, present Nia +18 HP, Craft/Alchemy practice.", L"安全完成：玩家 +22 生命，在场妮娅 +18 生命，并获得制作／炼金历练。", "Complete safely: player +22 HP, present Nia +18 HP, Craft/Alchemy practice.", L"安全に完了：プレイヤーHP+22、同行中のニアHP+18、制作／錬金経験。" }
		,{ "The Greenfall ledger does not recognize a Quartermaster field technique here.", L"绿落镇台账不承认你能在这里使用军需实地职业技。", "The Greenfall ledger does not recognize a Quartermaster field technique here.", L"グリーンフォール台帳はここでの補給実地技を認めない。" }
		,{ "Field dressing needs one real wild herb in your pack.", L"战地包扎需要背包里有一株真实野生草药。", "Field dressing needs one real wild herb in your pack.", L"野戦手当には所持品の実在する野生薬草が一本必要だ。" }
		,{ "One wild herb committed to the field dressing. Interruption does not refund medicine.", L"一株野生草药已投入包扎；受到干扰不会退还药材。", "One wild herb committed to the field dressing. Interruption does not refund medicine.", L"野生薬草一本を手当に投入した。中断されても薬は返らない。" }
		,{ "OATH-BRACE READY: WAIT FOR A REAL ATTACK.", L"誓卫架势已就绪：等一次真正的攻击。", "OATH-BRACE READY: WAIT FOR A REAL ATTACK.", L"誓衛の構え：実際の攻撃を待て。" }
		,{ "OATH-BRACE COMMITTED: HOLD THE LINE.", L"誓卫架势已立稳：守住这一线。", "OATH-BRACE COMMITTED: HOLD THE LINE.", L"誓衛の構え固定：戦線を守れ。" }
		,{ "OATH-BRACE VERIFIED: DAMAGE BLOCKED, 10 STAMINA RETURNED.", L"誓卫验证成功：伤害已挡下，返还 10 耐力。", "OATH-BRACE VERIFIED: DAMAGE BLOCKED, 10 STAMINA RETURNED.", L"誓衛成功：ダメージを防ぎ、スタミナ10を返却。" }
		,{ "OATH-BRACE EXPIRED: STAMINA AND COOLDOWN STILL SPENT.", L"誓卫架势落空：耐力与冷却仍然消耗。", "OATH-BRACE EXPIRED: STAMINA AND COOLDOWN STILL SPENT.", L"誓衛不発：スタミナと再使用時間は消費済み。" }
		,{ "NO REAL HOSTILE IS CLOSE ENOUGH TO BRACE AGAINST.", L"附近没有足够接近、值得架盾的真实敌人。", "NO REAL HOSTILE IS CLOSE ENOUGH TO BRACE AGAINST.", L"構えを向けるほど近い実敵がいない。" }
		,{ "NOT ENOUGH STAMINA FOR THE LICENSED TECHNIQUE.", L"耐力不足，无法使用持证职业技。", "NOT ENOUGH STAMINA FOR THE LICENSED TECHNIQUE.", L"認定職業技に必要なスタミナが足りない。" }
		,{ "MOONPATH TRACE VERIFIED: THE MARK LED TO REAL FIELD EVIDENCE.", L"月径寻迹验证成功：标记确实通向真实现场证据。", "MOONPATH TRACE VERIFIED: THE MARK LED TO REAL FIELD EVIDENCE.", L"月径追跡成功：印は実在する現場証拠へ導いた。" }
		,{ "MOONPATH TRACE FADED BEFORE YOU REACHED THE MARK.", L"你抵达前，月径痕迹已经消散。", "MOONPATH TRACE FADED BEFORE YOU REACHED THE MARK.", L"到達前に月径の痕跡が消えた。" }
		,{ "NO FIELD EVIDENCE IS BETWEEN 3 AND 45 METERS.", L"3—45 米内没有可追踪的真实现场证据。", "NO FIELD EVIDENCE IS BETWEEN 3 AND 45 METERS.", L"3〜45M内に追跡できる実在の現場証拠がない。" }
		,{ "FIELD DRESSING STARTED: ONE HERB COMMITTED. DO NOT GET HIT.", L"战地包扎开始：已投入一株草药，别挨打。", "FIELD DRESSING STARTED: ONE HERB COMMITTED. DO NOT GET HIT.", L"野戦手当開始：薬草一本を投入。攻撃を受けるな。" }
		,{ "FIELD DRESSING INTERRUPTED: THE HERB IS NOT REFUNDED.", L"战地包扎被打断：草药不予退还。", "FIELD DRESSING INTERRUPTED: THE HERB IS NOT REFUNDED.", L"野戦手当中断：薬草は返らない。" }
		,{ "FIELD DRESSING COMPLETE: PLAYER +22 HP.", L"战地包扎完成：玩家 +22 生命。", "FIELD DRESSING COMPLETE: PLAYER +22 HP.", L"野戦手当完了：プレイヤーHP+22。" }
		,{ "FIELD DRESSING COMPLETE: PLAYER +22 HP, NIA +18 HP.", L"战地包扎完成：玩家 +22 生命，妮娅 +18 生命。", "FIELD DRESSING COMPLETE: PLAYER +22 HP, NIA +18 HP.", L"野戦手当完了：プレイヤーHP+22、ニアHP+18。" }
		,{ "FIELD DRESSING NEEDS AN INJURED PLAYER OR PRESENT NIA.", L"战地包扎需要玩家或在场妮娅确实受伤。", "FIELD DRESSING NEEDS AN INJURED PLAYER OR PRESENT NIA.", L"野戦手当には負傷したプレイヤーか同行中のニアが必要だ。" }
		,{ "THE LICENSED TECHNIQUE IS STILL ON COOLDOWN.", L"持证职业技仍在冷却。", "THE LICENSED TECHNIQUE IS STILL ON COOLDOWN.", L"認定職業技はまだ再使用待ちだ。" }
		,{ "LICENSED TECHNIQUES ONLY WORK IN FIELD SCENES.", L"持证职业技只能在实地场景使用。", "LICENSED TECHNIQUES ONLY WORK IN FIELD SCENES.", L"認定職業技は実地場面でのみ使用できる。" }
		,{ "YOU CANNOT USE A LICENSED TECHNIQUE WHILE CARRYING RELIEF.", L"搬运救援物资时无法使用持证职业技。", "YOU CANNOT USE A LICENSED TECHNIQUE WHILE CARRYING RELIEF.", L"救援物資を運搬中は認定職業技を使えない。" }
		,{ "FINISH THE CURRENT COMBAT ACTION FIRST.", L"先完成当前战斗动作。", "FINISH THE CURRENT COMBAT ACTION FIRST.", L"現在の戦闘行動を先に終える。" }
		,{ "MOONPATH TRACE ACTIVE: REACH THE MARK BEFORE IT FADES.", L"月径寻迹已展开：在标记消失前抵达。", "MOONPATH TRACE ACTIVE: REACH THE MARK BEFORE IT FADES.", L"月径追跡中：印が消える前に到達せよ。" }
		,{ "FIELD DRESSING NEEDS ONE REAL WILD HERB.", L"战地包扎需要一株真实野生草药。", "FIELD DRESSING NEEDS ONE REAL WILD HERB.", L"野戦手当には実在する野生薬草が一本必要だ。" }
		,{ "FIELD EVIDENCE", L"现场证据", "FIELD EVIDENCE", L"現場証拠" }
		,{ "HERBS", L"草药", "HERBS", L"薬草" }
		,{ "REVIEW SILVER-SEAL ENGRAVING", L"检查银签职业技刻印", "REVIEW SILVER-SEAL ENGRAVING", L"銀印の職業技刻印を確認" }
		,{ "GREENFALL GUILD · SILVER-SEAL ENGRAVING", L"绿瀑镇公会 · 银签刻印台", "GREENFALL GUILD · SILVER-SEAL ENGRAVING", L"グリーンフォールギルド · 銀印刻印台" }
		,{ "SILVER-SEAL ENGRAVING", L"银签刻印", "SILVER-SEAL ENGRAVING", L"銀印刻印" }
		,{ "VERIFIED FIELD PRACTICE 0 / 2", L"已验证实地练习 0／2", "VERIFIED FIELD PRACTICE 0 / 2", L"検証済み実地訓練 0／2" }
		,{ "VERIFIED FIELD PRACTICE 1 / 2", L"已验证实地练习 1／2", "VERIFIED FIELD PRACTICE 1 / 2", L"検証済み実地訓練 1／2" }
		,{ "VERIFIED FIELD PRACTICE 2 / 2", L"已验证实地练习 2／2", "VERIFIED FIELD PRACTICE 2 / 2", L"検証済み実地訓練 2／2" }
		,{ "CURRENT LOADOUT · BASE FIELD SEAL", L"当前负载 · 基础实地签章", "CURRENT LOADOUT · BASE FIELD SEAL", L"現在の装備 · 基本実地印" }
		,{ "CURRENT LOADOUT · DELIBERATE ENGRAVING", L"当前负载 · 稳健刻印", "CURRENT LOADOUT · DELIBERATE ENGRAVING", L"現在の装備 · 慎重刻印" }
		,{ "CURRENT LOADOUT · SWIFT ENGRAVING", L"当前负载 · 迅捷刻印", "CURRENT LOADOUT · SWIFT ENGRAVING", L"現在の装備 · 迅速刻印" }
		,{ "File the Hollow Bell rescue before asking the guild to recut a field seal.", L"先登记空铃救援，再请公会重刻实地签章。", "File the Hollow Bell rescue before asking the guild to recut a field seal.", L"実地印の再刻印を頼む前に空鐘救助を記録する。" }
		,{ "Complete two meaningful uses of the licensed field technique; safe air and interrupted work do not count.", L"完成两次有意义的持证职业技；安全空挥与中断操作不计数。", "Complete two meaningful uses of the licensed field technique; safe air and interrupted work do not count.", L"認定実地技を有意義に二回成功させる。空振りと中断は数えない。" }
		,{ "Choose one engraving. The other remains available only when you return to this receptionist.", L"选择一种刻印；另一种只能回到这名接待员处再换。", "Choose one engraving. The other remains available only when you return to this receptionist.", L"刻印を一つ選ぶ。もう一方への変更はこの受付係の所でのみ可能。" }
		,{ "Silver-seal engraving fitted. The other technique remains available only at this receptionist.", L"银签刻印已装配；另一项技术只能回到这名接待员处更换。", "Silver-seal engraving fitted. The other technique remains available only at this receptionist.", L"銀印刻印を装着した。別技への変更はこの受付係の所でのみ可能。" }
		,{ "Silver-seal engraving fitted. The loan buckler is now in your pack; equip it in the off-hand before field use.", L"银签刻印已装配；借用圆盾已放入背包，实地使用前请装备到副手。", "Silver-seal engraving fitted. The loan buckler is now in your pack; equip it in the off-hand before field use.", L"銀印刻印を装着。貸与小盾を荷物に入れたので実地使用前に副手へ装備する。" }
		,{ "This engraving is already fitted.", L"这项刻印已经装配。", "This engraving is already fitted.", L"この刻印は装着済みだ。" }
		,{ "That engraving is already fitted to the field seal.", L"该刻印已经装配在实地签章上。", "That engraving is already fitted to the field seal.", L"その刻印は実地印に装着済みだ。" }
		,{ "Choose one of the two engraved field techniques.", L"请选择两项刻印职业技之一。", "Choose one of the two engraved field techniques.", L"二つの刻印実地技から一つ選ぶ。" }
		,{ "Keep the fitted engraving and return to face-to-face conversation.", L"保留当前刻印并返回当面对话。", "Keep the fitted engraving and return to face-to-face conversation.", L"現在の刻印を保持して対面会話へ戻る。" }
		,{ "THE RECEPTIONIST RECUTS ONE FIELD TECHNIQUE INTO THE SILVER SEAL.", L"接待员正在把一项实地职业技重刻进银签。", "THE RECEPTIONIST RECUTS ONE FIELD TECHNIQUE INTO THE SILVER SEAL.", L"受付係が実地技一つを銀印へ再刻印する。" }
		,{ "FIT ONE METHOD · THE OTHER STAYS AT RECEPTION", L"只装配一种方法 · 另一种留在接待处", "FIT ONE METHOD · THE OTHER STAYS AT RECEPTION", L"一方式のみ装着 · もう一方は受付に残る" }
		,{ "THE RECEPTIONIST RECUTS THE SAME G KEY", L"接待员重刻的仍是同一个 G 键", "THE RECEPTIONIST RECUTS THE SAME G KEY", L"受付係は同じGキー技を再刻印する" }
		,{ "FITTED", L"已装配", "FITTED", L"装着中" }
		,{ "GUILD LOAN BUCKLER", L"公会借用圆盾", "GUILD LOAN BUCKLER", L"ギルド貸与小盾" }
		,{ "EQUIPPED IN OFF-HAND", L"已装备到副手", "EQUIPPED IN OFF-HAND", L"副手に装備中" }
		,{ "IN PACK · EQUIP BEFORE FIELD USE", L"位于背包 · 实地使用前装备", "IN PACK · EQUIP BEFORE FIELD USE", L"荷物内 · 実地使用前に装備" }
		,{ "NO EXTRA EQUIPMENT REQUIRED", L"无需额外装备", "NO EXTRA EQUIPMENT REQUIRED", L"追加装備は不要" }
		,{ "WHAT THIS CHOICE CHANGES IN THE FIELD", L"这项选择会怎样改变实地操作", "WHAT THIS CHOICE CHANGES IN THE FIELD", L"この選択が実地行動をどう変えるか" }
		,{ "TACTICAL IDENTITY", L"战术定位", "TACTICAL IDENTITY", L"戦術的な立ち位置" }
		,{ "VALID FIELD CONDITION", L"有效实地条件", "VALID FIELD CONDITION", L"有効な実地条件" }
		,{ "TIMING AND COST", L"时机与代价", "TIMING AND COST", L"タイミングと代償" }
		,{ "FIELD RESULT", L"实地结果", "FIELD RESULT", L"実地での結果" }
		,{ "CURRENT GUILD VERDICT", L"当前公会判定", "CURRENT GUILD VERDICT", L"現在のギルド判定" }
		,{ "W/S SELECT   E / CLICK ENGRAVE   ESC CLOSE", L"W/S 选择   E／点击刻印   ESC 关闭", "W/S SELECT   E / CLICK ENGRAVE   ESC CLOSE", L"W/S 選択   E／クリックで刻印   ESC 閉じる" }
		,{ "BASTION REPRISAL", L"堡垒反击", "BASTION REPRISAL", L"城塞反撃" }
		,{ "FLEET INTERCEPT", L"疾步截击", "FLEET INTERCEPT", L"迅速迎撃" }
		,{ "FAR-THREAD NEEDLE", L"远线测针", "FAR-THREAD NEEDLE", L"遠糸測針" }
		,{ "LIGHT-CHALK CHECK", L"轻装粉笔", "LIGHT-CHALK CHECK", L"軽粉筆調査" }
		,{ "DEEP DRESSING", L"深层敷治", "DEEP DRESSING", L"深層手当" }
		,{ "QUICK WRAP", L"快缠急救", "QUICK WRAP", L"応急早巻き" }
		,{ "A patient guard that returns a real blow with superior stamina recovery.", L"耐心接住真实攻击，并换取更高耐力返还的守势。", "A patient guard that returns a real blow with superior stamina recovery.", L"実際の一撃を待ち受け、大きなスタミナ回復へ変える守り。" }
		,{ "A narrow, frequent interception for players willing to read the exact instant.", L"窗口更窄但更常用，适合愿意精确读招的玩家。", "A narrow, frequent interception for players willing to read the exact instant.", L"狭いが頻繁に使え、正確な瞬間を読む者向けの迎撃。" }
		,{ "Pay more stamina to ask the road a useful question before danger is nearby.", L"多付耐力，在危险靠近前先向道路问出有用的问题。", "Pay more stamina to ask the road a useful question before danger is nearby.", L"多くのスタミナを払い、危険が近づく前に道へ有用な質問をする。" }
		,{ "A quick local survey that refuses to invent details beyond twenty-eight metres.", L"快速核查附近，并拒绝编造二十八米外的细节。", "A quick local survey that refuses to invent details beyond twenty-eight metres.", L"周辺を素早く調べ、二十八メートル外の詳細は捏造しない。" }
		,{ "A thorough treatment whose excellent bedside manner is standing perfectly still.", L"彻底治疗；它优秀的床边礼仪就是一动不动。", "A thorough treatment whose excellent bedside manner is standing perfectly still.", L"徹底治療。優れた手当作法とは完全に立ち止まることだ。" }
		,{ "A rapid knot for danger that will not pause while you read the remaining label.", L"危险不会等你读完标签，所以先快速打结。", "A rapid knot for danger that will not pause while you read the remaining label.", L"危険は説明書を読み終えるまで待たないため、素早く結ぶ。" }
		,{ "REQUIRES AN EQUIPPED OFF-HAND GUARD", L"需要实际装备副手护具", "REQUIRES AN EQUIPPED OFF-HAND GUARD", L"副手防具の装備が必要" }
		,{ "NO OFF-HAND GUARD REQUIRED", L"不需要副手护具", "NO OFF-HAND GUARD REQUIRED", L"副手防具は不要" }
		,{ "REAL INTERACTABLE IN WILD FOREST / OLD RUINS", L"野林／旧遗迹内存在真实交互目标", "REAL INTERACTABLE IN WILD FOREST / OLD RUINS", L"野森／旧遺跡に実在の交流対象" }
		,{ "PLAYER OR PRESENT NIA BELOW 90% HEALTH", L"玩家或在场妮娅生命低于 90%", "PLAYER OR PRESENT NIA BELOW 90% HEALTH", L"プレイヤーか同行中のニアがHP90%未満" }
		,{ "22 STAMINA · 1.15 S WINDOW · 15 S COOLDOWN", L"22 耐力 · 1.15 秒窗口 · 15 秒冷却", "22 STAMINA · 1.15 S WINDOW · 15 S COOLDOWN", L"スタミナ22 · 1.15秒窓 · 15秒再使用" }
		,{ "13 STAMINA · 0.60 S WINDOW · 8 S COOLDOWN", L"13 耐力 · 0.60 秒窗口 · 8 秒冷却", "13 STAMINA · 0.60 S WINDOW · 8 S COOLDOWN", L"スタミナ13 · 0.60秒窓 · 8秒再使用" }
		,{ "19 STAMINA · 3-60 M · 9 S TRACE · 14 S COOLDOWN", L"19 耐力 · 3—60 米 · 9 秒寻迹 · 14 秒冷却", "19 STAMINA · 3-60 M · 9 S TRACE · 14 S COOLDOWN", L"スタミナ19 · 3〜60M · 9秒追跡 · 14秒再使用" }
		,{ "8 STAMINA · 3-28 M · 4 S TRACE · 6 S COOLDOWN", L"8 耐力 · 3—28 米 · 4 秒寻迹 · 6 秒冷却", "8 STAMINA · 3-28 M · 4 S TRACE · 6 S COOLDOWN", L"スタミナ8 · 3〜28M · 4秒追跡 · 6秒再使用" }
		,{ "1 HERB · 1.55 S INTERRUPTIBLE · 25 S COOLDOWN", L"1 株草药 · 1.55 秒可中断 · 25 秒冷却", "1 HERB · 1.55 S INTERRUPTIBLE · 25 S COOLDOWN", L"薬草1 · 1.55秒中断可 · 25秒再使用" }
		,{ "1 HERB · 0.65 S INTERRUPTIBLE · 10 S COOLDOWN", L"1 株草药 · 0.65 秒可中断 · 10 秒冷却", "1 HERB · 0.65 S INTERRUPTIBLE · 10 S COOLDOWN", L"薬草1 · 0.65秒中断可 · 10秒再使用" }
		,{ "BLOCK REFUND 16 · ISSUES ONE GUILD LOAN BUCKLER", L"格挡返还 16 · 发放一面公会借用圆盾", "BLOCK REFUND 16 · ISSUES ONE GUILD LOAN BUCKLER", L"防御返還16 · ギルド貸与小盾を一面支給" }
		,{ "BLOCK REFUND 5 · LESS FORGIVING TIMING", L"格挡返还 5 · 时机容错更低", "BLOCK REFUND 5 · LESS FORGIVING TIMING", L"防御返還5 · タイミング猶予が小さい" }
		,{ "LONG PLANNING WINDOW · HIGHER COMMITMENT", L"更长规划窗口 · 更高投入", "LONG PLANNING WINDOW · HIGHER COMMITMENT", L"長い計画窓 · 高い負担" }
		,{ "FAST LOCAL CHECK · DISTANT EVIDENCE STAYS HIDDEN", L"快速近距核查 · 远处证据保持隐藏", "FAST LOCAL CHECK · DISTANT EVIDENCE STAYS HIDDEN", L"高速近距確認 · 遠方証拠は非表示" }
		,{ "PLAYER +36 HP · NIA +30 HP", L"玩家 +36 生命 · 妮娅 +30 生命", "PLAYER +36 HP · NIA +30 HP", L"プレイヤーHP+36 · ニアHP+30" }
		,{ "PLAYER +14 HP · NIA +10 HP", L"玩家 +14 生命 · 妮娅 +10 生命", "PLAYER +14 HP · NIA +10 HP", L"プレイヤーHP+14 · ニアHP+10" }
		,{ "NEXT FIELD STEP · EQUIP THE LOAN BUCKLER IN YOUR OFF-HAND", L"下一步实地准备 · 将借用圆盾装备到副手", "NEXT FIELD STEP · EQUIP THE LOAN BUCKLER IN YOUR OFF-HAND", L"次の実地準備 · 貸与小盾を副手へ装備" }
		,{ "NEXT FIELD STEP · TEST THE ENGRAVING AGAINST A REAL HOSTILE", L"下一步实地行动 · 用真实敌人测试刻印", "NEXT FIELD STEP · TEST THE ENGRAVING AGAINST A REAL HOSTILE", L"次の実地行動 · 実敵で刻印を試す" }
		,{ "NEXT FIELD STEP · COMPARE NEAR AND DISTANT EVIDENCE IN THE WILDS", L"下一步实地行动 · 在野外比较近处与远处证据", "NEXT FIELD STEP · COMPARE NEAR AND DISTANT EVIDENCE IN THE WILDS", L"次の実地行動 · 野外で近距離と遠距離の証拠を比較" }
		,{ "NEXT FIELD STEP · DECIDE WHETHER NIA NEEDS SPEED OR EFFICIENCY", L"下一步实地行动 · 决定妮娅需要速度还是药效", "NEXT FIELD STEP · DECIDE WHETHER NIA NEEDS SPEED OR EFFICIENCY", L"次の実地行動 · ニアに速度か効率かを選ぶ" }
		,{ "Greenfall Loan Buckler", L"绿瀑镇借用圆盾", "Greenfall Loan Buckler", L"グリーンフォール貸与小盾" }
		,{ "A compact guild shield issued for deliberate reprisals. Every dent is free; losing it creates forms with their own forms.", L"公会为稳健反击发放的小圆盾；每个凹痕免费，弄丢后要填写会繁殖的表格。", "A compact guild shield issued for deliberate reprisals. Every dent is free; losing it creates forms with their own forms.", L"慎重反撃用に支給された小盾。へこみは無料だが、紛失すると書類のための書類が生まれる。" }
		,{ "Issued at the Greenfall silver-seal engraving desk", L"由绿瀑镇银签刻印台发放", "Issued at the Greenfall silver-seal engraving desk", L"グリーンフォール銀印刻印台で支給" }
		,{ "Let the shield receive the complaint, then return it with sixteen points of interest.", L"让盾牌先接下投诉，再连本带十六点利息退回。", "Let the shield receive the complaint, then return it with sixteen points of interest.", L"苦情は盾で受け、利息十六点を付けて返却する。" }
		,{ "FIELD · REAL HOSTILE WITHIN 8.5 M · OFF-HAND GUARD EQUIPPED", L"野外 · 8.5 米内真实敌人 · 已装备副手护具", "FIELD · REAL HOSTILE WITHIN 8.5 M · OFF-HAND GUARD EQUIPPED", L"野外 · 8.5M以内の実敵 · 副手防具装備" }
		,{ "A real blocked hit refunds 16 stamina; the equipped guard is mandatory.", L"真正挡住攻击返还 16 耐力；必须实际装备护具。", "A real blocked hit refunds 16 stamina; the equipped guard is mandatory.", L"実攻撃を防ぐとスタミナ16返還。防具の実装備が必須。" }
		,{ "A shorter form, a narrower window, and considerably less time to regret either.", L"架势更短、窗口更窄，也更没时间后悔。", "A shorter form, a narrower window, and considerably less time to regret either.", L"構えも窓も短く、後悔する時間もずっと少ない。" }
		,{ "A real blocked hit refunds 5 stamina; no off-hand guard is required.", L"真正挡住攻击返还 5 耐力；不要求副手护具。", "A real blocked hit refunds 5 stamina; no off-hand guard is required.", L"実攻撃を防ぐとスタミナ5返還。副手防具は不要。" }
		,{ "Spend extra breath now so the road may deliver its bad news sixty metres early.", L"现在多喘几口气，让道路提前六十米送来坏消息。", "Spend extra breath now so the road may deliver its bad news sixty metres early.", L"今多く息を使い、道の悪い知らせを六十メートル早く受け取る。" }
		,{ "WILD FOREST / OLD RUINS · REAL TARGET 3-60 M", L"野林／旧遗迹 · 3—60 米真实目标", "WILD FOREST / OLD RUINS · REAL TARGET 3-60 M", L"野森／旧遺跡 · 3〜60Mの実対象" }
		,{ "19 STAMINA · 9 S TRACE · 14 S COOLDOWN", L"19 耐力 · 9 秒寻迹 · 14 秒冷却", "19 STAMINA · 9 S TRACE · 14 S COOLDOWN", L"スタミナ19 · 9秒追跡 · 14秒再使用" }
		,{ "Long planning window; still requires touching the marked evidence yourself.", L"规划窗口更长；仍需亲自抵达并触碰标记证据。", "Long planning window; still requires touching the marked evidence yourself.", L"計画窓は長いが、印の証拠へ自分で触れる必要がある。" }
		,{ "Ask a smaller question quickly; the road is less likely to invoice you for philosophy.", L"快速问个小问题，道路就不太会收你哲学咨询费。", "Ask a smaller question quickly; the road is less likely to invoice you for philosophy.", L"小さな質問を素早くすれば、道から哲学相談料を請求されにくい。" }
		,{ "WILD FOREST / OLD RUINS · REAL TARGET 3-28 M", L"野林／旧遗迹 · 3—28 米真实目标", "WILD FOREST / OLD RUINS · REAL TARGET 3-28 M", L"野森／旧遺跡 · 3〜28Mの実対象" }
		,{ "8 STAMINA · 4 S TRACE · 6 S COOLDOWN", L"8 耐力 · 4 秒寻迹 · 6 秒冷却", "8 STAMINA · 4 S TRACE · 6 S COOLDOWN", L"スタミナ8 · 4秒追跡 · 6秒再使用" }
		,{ "Fast local check; distant evidence remains responsibly unguessed.", L"快速核查附近；对远处证据保持负责任的不瞎猜。", "Fast local check; distant evidence remains responsibly unguessed.", L"周辺を高速確認。遠方証拠は責任を持って推測しない。" }
		,{ "Use the whole label, both hands, and enough time for danger to file an objection.", L"读完整张标签、用上两只手，并留足危险提出异议的时间。", "Use the whole label, both hands, and enough time for danger to file an objection.", L"説明書全部と両手を使い、危険が異議を出す時間まで確保する。" }
		,{ "FIELD · PLAYER OR PRESENT NIA BELOW 90% HEALTH", L"野外 · 玩家或在场妮娅生命低于 90%", "FIELD · PLAYER OR PRESENT NIA BELOW 90% HEALTH", L"野外 · プレイヤーか同行中のニアがHP90%未満" }
		,{ "1 REAL HERB · 1.55 S INTERRUPTIBLE · 25 S COOLDOWN", L"1 株真实草药 · 1.55 秒可中断 · 25 秒冷却", "1 REAL HERB · 1.55 S INTERRUPTIBLE · 25 S COOLDOWN", L"実薬草1 · 1.55秒中断可 · 25秒再使用" }
		,{ "Complete safely: player +36 HP and present Nia +30 HP.", L"安全完成：玩家 +36 生命，在场妮娅 +30 生命。", "Complete safely: player +36 HP and present Nia +30 HP.", L"安全に完了：プレイヤーHP+36、同行中のニアHP+30。" }
		,{ "Tie first, explain the knot later, and accept that efficiency consumes the same herb.", L"先打结、之后再解释，并接受高效率仍会用掉同一株草药。", "Tie first, explain the knot later, and accept that efficiency consumes the same herb.", L"先に結び、結び目の説明は後。速さでも同じ薬草一本を使う。" }
		,{ "1 REAL HERB · 0.65 S INTERRUPTIBLE · 10 S COOLDOWN", L"1 株真实草药 · 0.65 秒可中断 · 10 秒冷却", "1 REAL HERB · 0.65 S INTERRUPTIBLE · 10 S COOLDOWN", L"実薬草1 · 0.65秒中断可 · 10秒再使用" }
		,{ "Complete safely: player +14 HP and present Nia +10 HP.", L"安全完成：玩家 +14 生命，在场妮娅 +10 生命。", "Complete safely: player +14 HP and present Nia +10 HP.", L"安全に完了：プレイヤーHP+14、同行中のニアHP+10。" }
		,{ "BASTION REPRISAL VERIFIED: DAMAGE BLOCKED, 16 STAMINA RETURNED.", L"堡垒反击验证成功：伤害已挡下，返还 16 耐力。", "BASTION REPRISAL VERIFIED: DAMAGE BLOCKED, 16 STAMINA RETURNED.", L"城塞反撃成功：ダメージを防ぎ、スタミナ16返還。" }
		,{ "FLEET INTERCEPT VERIFIED: DAMAGE BLOCKED, 5 STAMINA RETURNED.", L"疾步截击验证成功：伤害已挡下，返还 5 耐力。", "FLEET INTERCEPT VERIFIED: DAMAGE BLOCKED, 5 STAMINA RETURNED.", L"迅速迎撃成功：ダメージを防ぎ、スタミナ5返還。" }
		,{ "BASTION REPRISAL NEEDS A REAL OFF-HAND GUARD. EQUIP THE GUILD LOAN BUCKLER IN YOUR PACK.", L"堡垒反击需要真实副手护具；请把背包里的公会借用圆盾装备到副手。", "BASTION REPRISAL NEEDS A REAL OFF-HAND GUARD. EQUIP THE GUILD LOAN BUCKLER IN YOUR PACK.", L"城塞反撃には実在の副手防具が必要。荷物のギルド貸与小盾を副手へ装備する。" }
		,{ "NO FIELD EVIDENCE IS WITHIN THIS ENGRAVING'S RANGE.", L"这项刻印的有效距离内没有现场证据。", "NO FIELD EVIDENCE IS WITHIN THIS ENGRAVING'S RANGE.", L"この刻印の有効距離内に現場証拠がない。" }
		,{ "DEEP DRESSING COMPLETE: PLAYER +36 HP, NIA +30 HP.", L"深层敷治完成：玩家 +36 生命，妮娅 +30 生命。", "DEEP DRESSING COMPLETE: PLAYER +36 HP, NIA +30 HP.", L"深層手当完了：プレイヤーHP+36、ニアHP+30。" }
		,{ "DEEP DRESSING COMPLETE: PLAYER +36 HP.", L"深层敷治完成：玩家 +36 生命。", "DEEP DRESSING COMPLETE: PLAYER +36 HP.", L"深層手当完了：プレイヤーHP+36。" }
		,{ "QUICK WRAP COMPLETE: PLAYER +14 HP, NIA +10 HP.", L"快缠急救完成：玩家 +14 生命，妮娅 +10 生命。", "QUICK WRAP COMPLETE: PLAYER +14 HP, NIA +10 HP.", L"応急早巻き完了：プレイヤーHP+14、ニアHP+10。" }
		,{ "QUICK WRAP COMPLETE: PLAYER +14 HP.", L"快缠急救完成：玩家 +14 生命。", "QUICK WRAP COMPLETE: PLAYER +14 HP.", L"応急早巻き完了：プレイヤーHP+14。" }
		,{ "BASTION REPRISAL COMMITTED: HOLD THE HEAVY LINE.", L"堡垒反击已立稳：守住重线。", "BASTION REPRISAL COMMITTED: HOLD THE HEAVY LINE.", L"城塞反撃を固定：重い戦線を守れ。" }
		,{ "FLEET INTERCEPT COMMITTED: READ THE NARROW WINDOW.", L"疾步截击已出手：读准狭窄窗口。", "FLEET INTERCEPT COMMITTED: READ THE NARROW WINDOW.", L"迅速迎撃を開始：狭い窓を読め。" }
		,{ "BASTION REPRISAL EXPIRED: STAMINA AND COOLDOWN STILL SPENT.", L"堡垒反击落空：耐力与冷却仍然消耗。", "BASTION REPRISAL EXPIRED: STAMINA AND COOLDOWN STILL SPENT.", L"城塞反撃不発：スタミナと再使用時間は消費済み。" }
		,{ "FLEET INTERCEPT EXPIRED: STAMINA AND COOLDOWN STILL SPENT.", L"疾步截击落空：耐力与冷却仍然消耗。", "FLEET INTERCEPT EXPIRED: STAMINA AND COOLDOWN STILL SPENT.", L"迅速迎撃不発：スタミナと再使用時間は消費済み。" }
		,{ "DEEP DRESSING STARTED: ONE HERB COMMITTED. HOLD THE LONG TREATMENT.", L"深层敷治开始：已投入一株草药，坚持完成长疗程。", "DEEP DRESSING STARTED: ONE HERB COMMITTED. HOLD THE LONG TREATMENT.", L"深層手当開始：薬草一本を投入。長い処置を完了せよ。" }
		,{ "QUICK WRAP STARTED: ONE HERB COMMITTED. FINISH THE KNOT.", L"快缠急救开始：已投入一株草药，赶紧打完结。", "QUICK WRAP STARTED: ONE HERB COMMITTED. FINISH THE KNOT.", L"応急早巻き開始：薬草一本を投入。結び目を完成せよ。" }
		,{ "REVIEW MISFILED LANTERN SILVER COMMISSION", L"查看“错址银灯”白银委托", "REVIEW MISFILED LANTERN SILVER COMMISSION", L"『誤配の銀灯』銀級依頼を確認" }
		,{ "MISFILED LANTERN · SILVER COMMISSION", L"错址银灯 · 白银委托", "MISFILED LANTERN · SILVER COMMISSION", L"誤配の銀灯 · 銀級依頼" }
		,{ "ROAD TEETH", L"路生獠牙", "ROAD TEETH", L"道の牙" }
		,{ "SHORT SHELF", L"短缺货架", "SHORT SHELF", L"空の棚" }
		,{ "QUIET RUIN", L"沉默遗迹", "QUIET RUIN", L"静かな遺跡" }
		,{ "WHY THIS COMMISSION EXISTS NOW", L"这份委托为何现在出现", "WHY THIS COMMISSION EXISTS NOW", L"この依頼が今現れた理由" }
		,{ "FROZEN WORLD SNAPSHOT", L"已冻结的世界快照", "FROZEN WORLD SNAPSHOT", L"固定された世界状態" }
		,{ "WHY NOW · CONNECTED ROUTE RISK HAS CROSSED THE GUILD'S SILVER THRESHOLD", L"当前原因 · 相连道路风险已越过公会白银阈值", "WHY NOW · CONNECTED ROUTE RISK HAS CROSSED THE GUILD'S SILVER THRESHOLD", L"発生理由 · 接続街道の危険度がギルド銀級基準を超えた" }
		,{ "WHY NOW · GREENFALL SUPPLY HAS FALLEN BELOW THE GUILD'S SAFE SHELF", L"当前原因 · 绿瀑镇供给已跌破公会安全库存线", "WHY NOW · GREENFALL SUPPLY HAS FALLEN BELOW THE GUILD'S SAFE SHELF", L"発生理由 · グリーンフォールの供給が安全在庫を下回った" }
		,{ "WHY NOW · NO EMERGENCY WON THE ARGUMENT, SO THE OLDEST UNRESOLVED RISK DID", L"当前原因 · 没有紧急事故抢赢排期，于是最老的遗留风险终于排上号", "WHY NOW · NO EMERGENCY WON THE ARGUMENT, SO THE OLDEST UNRESOLVED RISK DID", L"発生理由 · 緊急案件が競り勝たず、最古の未解決危険が順番を得た" }
		,{ "SIGN THIS WORLD-STATE COMMISSION", L"签署这份世界状态委托", "SIGN THIS WORLD-STATE COMMISSION", L"この世界状態依頼を受注" }
		,{ "WITHDRAW THIS SILVER COMMISSION", L"撤回当前白银委托", "WITHDRAW THIS SILVER COMMISSION", L"この銀級依頼を辞退" }
		,{ "FILE THE TWO-RECORD REPORT", L"提交双重记录报告", "FILE THE TWO-RECORD REPORT", L"二記録報告を提出" }
		,{ "SILVER COMMISSION · FIELD ACTION REQUIRED", L"白银委托 · 需要实地行动", "SILVER COMMISSION · FIELD ACTION REQUIRED", L"銀級依頼 · 実地行動が必要" }
		,{ "Guild reputation -1 · Greenfall absorbs a smaller version of the unresolved consequence", L"公会声望 -1 · 绿瀑镇承担较轻版本的未解决后果", "Guild reputation -1 · Greenfall absorbs a smaller version of the unresolved consequence", L"ギルド評判-1 · グリーンフォールが軽度の未解決結果を負う" }
		,{ "Keep the current case snapshot and return to face-to-face conversation.", L"保留当前案件快照并返回当面对话。", "Keep the current case snapshot and return to face-to-face conversation.", L"現在の案件状態を保持して対面会話へ戻る。" }
		,{ "SIGN -> TWO FIELD RECORDS -> REPORT", L"签署 → 两份实地记录 → 回报", "SIGN -> TWO FIELD RECORDS -> REPORT", L"受注 → 二つの実地記録 → 報告" }
		,{ "PROFESSION PROOF", L"职业技证明", "PROFESSION PROOF", L"職業技証明" }
		,{ "PHYSICAL SITE RECORD", L"实体地点记录", "PHYSICAL SITE RECORD", L"現地点記録" }
		,{ "FIELD METHOD · VANGUARD · DELIBERATE ENGRAVING", L"实地方法 · 先锋卫士 · 稳健刻印", "FIELD METHOD · VANGUARD · DELIBERATE ENGRAVING", L"実地手段 · 前衛士 · 慎重刻印" }
		,{ "FIELD METHOD · VANGUARD · SWIFT ENGRAVING", L"实地方法 · 先锋卫士 · 迅捷刻印", "FIELD METHOD · VANGUARD · SWIFT ENGRAVING", L"実地手段 · 前衛士 · 迅速刻印" }
		,{ "FIELD METHOD · SURVEYOR · DELIBERATE ENGRAVING", L"实地方法 · 勘路师 · 稳健刻印", "FIELD METHOD · SURVEYOR · DELIBERATE ENGRAVING", L"実地手段 · 調査士 · 慎重刻印" }
		,{ "FIELD METHOD · SURVEYOR · SWIFT ENGRAVING", L"实地方法 · 勘路师 · 迅捷刻印", "FIELD METHOD · SURVEYOR · SWIFT ENGRAVING", L"実地手段 · 調査士 · 迅速刻印" }
		,{ "FIELD METHOD · QUARTERMASTER · DELIBERATE ENGRAVING", L"实地方法 · 军需官 · 稳健刻印", "FIELD METHOD · QUARTERMASTER · DELIBERATE ENGRAVING", L"実地手段 · 補給士 · 慎重刻印" }
		,{ "FIELD METHOD · QUARTERMASTER · SWIFT ENGRAVING", L"实地方法 · 军需官 · 迅捷刻印", "FIELD METHOD · QUARTERMASTER · SWIFT ENGRAVING", L"実地手段 · 補給士 · 迅速刻印" }
		,{ "PROFESSION PROOF · VERIFIED", L"职业技证明 · 已验证", "PROFESSION PROOF · VERIFIED", L"職業技証明 · 検証済み" }
		,{ "PROFESSION PROOF · USE YOUR ENGRAVED TECHNIQUE SUCCESSFULLY", L"职业技证明 · 成功使用你的刻印职业技", "PROFESSION PROOF · USE YOUR ENGRAVED TECHNIQUE SUCCESSFULLY", L"職業技証明 · 刻印職業技を成功させる" }
		,{ "SITE RECORD · CONFIRMED", L"地点记录 · 已确认", "SITE RECORD · CONFIRMED", L"地点記録 · 確認済み" }
		,{ "SITE RECORD · INTERACT WITH THE NAMED WORLD OBJECT", L"地点记录 · 与指定世界物件互动", "SITE RECORD · INTERACT WITH THE NAMED WORLD OBJECT", L"地点記録 · 指定された世界物件と交流" }
		,{ "CLOCK · STARTS ONLY AFTER YOU SIGN", L"计时 · 仅在签署后开始", "CLOCK · STARTS ONLY AFTER YOU SIGN", L"制限時間 · 受注後にのみ開始" }
		,{ "CLOCK · FROZEN WHEN BOTH RECORDS CLEARED", L"计时 · 两份记录齐全后冻结", "CLOCK · FROZEN WHEN BOTH RECORDS CLEARED", L"制限時間 · 二記録完了時に停止" }
		,{ "WHERE, HOW, RISK AND WORLD PAYOFF", L"地点、做法、风险与世界回报", "WHERE, HOW, RISK AND WORLD PAYOFF", L"場所・手段・危険・世界への結果" }
		,{ "DESIGNATED LOCATION", L"指定地点", "DESIGNATED LOCATION", L"指定地点" }
		,{ "YOUR ENGRAVED METHOD", L"你的刻印方法", "YOUR ENGRAVED METHOD", L"刻印された手段" }
		,{ "TIME PRESSURE", L"时间压力", "TIME PRESSURE", L"時間制限" }
		,{ "FIELD SITE · WILD FOREST · MOONPATH RAIDER SIGNPOST", L"实地地点 · 野林 · 月径劫匪路标", "FIELD SITE · WILD FOREST · MOONPATH RAIDER SIGNPOST", L"実地地点 · 野森 · 月径の盗賊標識" }
		,{ "FIELD SITE · WILD FOREST · TRAIL KITCHEN", L"实地地点 · 野林 · 小径炊事台", "FIELD SITE · WILD FOREST · TRAIL KITCHEN", L"実地地点 · 野森 · 街道炊事場" }
		,{ "FIELD SITE · OLD RUINS · SEALED RELIC CHEST", L"实地地点 · 旧遗迹 · 封印遗物箱", "FIELD SITE · OLD RUINS · SEALED RELIC CHEST", L"実地地点 · 旧遺跡 · 封印遺物箱" }
		,{ "FAILURE · GREENFALL SECURITY FALLS AND REQUEST PRESSURE RISES", L"失败 · 绿瀑镇治安下降，委托压力上升", "FAILURE · GREENFALL SECURITY FALLS AND REQUEST PRESSURE RISES", L"失敗 · グリーンフォールの治安低下、依頼圧上昇" }
		,{ "FAILURE · GREENFALL SUPPLY FALLS AND REQUEST PRESSURE RISES", L"失败 · 绿瀑镇供给下降，委托压力上升", "FAILURE · GREENFALL SUPPLY FALLS AND REQUEST PRESSURE RISES", L"失敗 · グリーンフォールの供給低下、依頼圧上昇" }
		,{ "FAILURE · OLD-RUIN REQUEST PRESSURE RISES", L"失败 · 旧遗迹委托压力上升", "FAILURE · OLD-RUIN REQUEST PRESSURE RISES", L"失敗 · 旧遺跡の依頼圧上昇" }
		,{ "SUCCESS · GREENFALL SECURITY +7% · REQUEST PRESSURE -6%", L"成功 · 绿瀑镇治安 +7% · 委托压力 -6%", "SUCCESS · GREENFALL SECURITY +7% · REQUEST PRESSURE -6%", L"成功 · グリーンフォール治安+7% · 依頼圧-6%" }
		,{ "SUCCESS · GREENFALL SUPPLY +7% · REQUEST PRESSURE -6%", L"成功 · 绿瀑镇供给 +7% · 委托压力 -6%", "SUCCESS · GREENFALL SUPPLY +7% · REQUEST PRESSURE -6%", L"成功 · グリーンフォール供給+7% · 依頼圧-6%" }
		,{ "SUCCESS · SUPPLY +3% · SECURITY +3% · REQUEST PRESSURE -8%", L"成功 · 供给 +3% · 治安 +3% · 委托压力 -8%", "SUCCESS · SUPPLY +3% · SECURITY +3% · REQUEST PRESSURE -8%", L"成功 · 供給+3% · 治安+3% · 依頼圧-8%" }
		,{ "ACTIVE · TWO INDEPENDENT FIELD RECORDS REQUIRED", L"进行中 · 需要两份相互独立的实地记录", "ACTIVE · TWO INDEPENDENT FIELD RECORDS REQUIRED", L"進行中 · 独立した二つの実地記録が必要" }
		,{ "READY · BOTH RECORDS ARE SEALED", L"可回报 · 两份记录均已封签", "READY · BOTH RECORDS ARE SEALED", L"報告可能 · 二つの記録を封印済み" }
		,{ "AVAILABLE · THE NEXT CASE READS GREENFALL'S CURRENT CONDITION", L"可接取 · 下一案件读取绿瀑镇当前状况", "AVAILABLE · THE NEXT CASE READS GREENFALL'S CURRENT CONDITION", L"受注可能 · 次案件は現在のグリーンフォール状態を参照" }
		,{ "LOCKED · COMPLETE THE FIELD-LICENSE CHAIN AND ENGRAVE A TECHNIQUE", L"未解锁 · 完成实地资格链并刻印一项职业技", "LOCKED · COMPLETE THE FIELD-LICENSE CHAIN AND ENGRAVE A TECHNIQUE", L"未解放 · 実地資格連鎖を完了し職業技を刻印" }
		,{ "Secure one real technique success and inspect the named site before time expires.", L"在时限内完成一次真实职业技成功，并检查指定地点。", "Secure one real technique success and inspect the named site before time expires.", L"制限時間内に実在する職業技成功と指定地点の確認を行う。" }
		,{ "Both records are complete; the remote field cannot pay you.", L"两份记录已经齐全；远在野外不能直接领钱。", "Both records are complete; the remote field cannot pay you.", L"二記録は完了したが、遠隔地では報酬を受け取れない。" }
		,{ "Accept at reception, then complete both evidence cards in either order.", L"在接待处签署，然后以任意顺序完成两张证据卡。", "Accept at reception, then complete both evidence cards in either order.", L"受付で受注し、二つの証拠札を好きな順で完了する。" }
		,{ "Finish the Hollow Bell dispatch and fit one silver-seal engraving.", L"完成空铃委托并装配一项银签刻印。", "Finish the Hollow Bell dispatch and fit one silver-seal engraving.", L"空鐘依頼を完了し、銀印刻印を一つ装着する。" }
		,{ "Sign this commission at Greenfall reception.", L"在绿瀑镇公会接待处签署这份委托。", "Sign this commission at Greenfall reception.", L"グリーンフォール受付でこの依頼を受注する。" }
		,{ "Return to Greenfall reception and file the report.", L"返回绿瀑镇公会接待处提交报告。", "Return to Greenfall reception and file the report.", L"グリーンフォール受付へ戻り報告を提出する。" }
		,{ "Use the engraved field technique at the designated scene.", L"在指定场景使用刻印实地职业技。", "Use the engraved field technique at the designated scene.", L"指定場面で刻印実地技を使う。" }
		,{ "Interact with the designated world object before the clock expires.", L"在计时结束前与指定世界物件互动。", "Interact with the designated world object before the clock expires.", L"制限時間終了前に指定世界物件と交流する。" }
		,{ "+30 GOLD · +3 GUILD REPUTATION · PROFESSIONAL GROWTH", L"+30 金币 · +3 公会声望 · 职业成长", "+30 GOLD · +3 GUILD REPUTATION · PROFESSIONAL GROWTH", L"+30ゴールド · ギルド評判+3 · 職業成長" }
		,{ "+24 GOLD · +2 GUILD REPUTATION · PROFESSIONAL GROWTH", L"+24 金币 · +2 公会声望 · 职业成长", "+24 GOLD · +2 GUILD REPUTATION · PROFESSIONAL GROWTH", L"+24ゴールド · ギルド評判+2 · 職業成長" }
		,{ "THE RECEPTIONIST FREEZES THIS WORLD SNAPSHOT UNDER YOUR SEAL.", L"接待员已将这份世界快照冻结在你的签章下。", "THE RECEPTIONIST FREEZES THIS WORLD SNAPSHOT UNDER YOUR SEAL.", L"受付係がこの世界状態をあなたの印の下で固定した。" }
		,{ "THE TWO RECORDS ARE FILED AND GREENFALL CHANGES WITH THEM.", L"两份记录已归档，绿瀑镇也随之改变。", "THE TWO RECORDS ARE FILED AND GREENFALL CHANGES WITH THEM.", L"二記録を提出し、グリーンフォールも変化する。" }
		,{ "THE GUILD REASSIGNS THE CASE AND CHARGES THE FAILURE TO YOUR RECORD.", L"公会重新指派案件，并把失败记在你的履历上。", "THE GUILD REASSIGNS THE CASE AND CHARGES THE FAILURE TO YOUR RECORD.", L"ギルドは案件を再配属し、失敗をあなたの記録へ付ける。" }
		,{ "Roadguard Partner", L"守路搭档", "Roadguard Partner", L"街道護衛の相棒" }
		,{ "Moonpath Trailstriker", L"月径突袭手", "Moonpath Trailstriker", L"月径の急襲手" }
		,{ "Field Medic", L"行路救护员", "Field Medic", L"旅路の衛生兵" }
		,{ "Unassigned", L"尚未分工", "Unassigned", L"未割り当て" }
		,{ "Review Nia's Field Accord", L"查看妮娅的野外职责协定", "Review Nia's Field Accord", L"ニアの野外役割協定を確認" }
		,{ "Certify Nia's Proven Field Duty", L"认证妮娅已经实证的职责", "Certify Nia's Proven Field Duty", L"実証済みのニアの役割を認定" }
		,{ "Review Nia's Field Trial", L"查看妮娅的实战试行", "Review Nia's Field Trial", L"ニアの実戦試行を確認" }
		,{ "Agree Nia's Field Duty", L"商定妮娅的野外职责", "Agree Nia's Field Duty", L"ニアの野外役割を相談" }
		,{ "Press E at the Moonpath campfire", L"在月径营火旁按 E", "Press E at the Moonpath campfire", L"月径の焚き火で E" }
		,{ "Wild Forest Campfire - Nia field accord proof", L"野林营火－妮娅职责协定验证", "Wild Forest Campfire - Nia field accord proof", L"野森の焚き火－ニア役割協定検証" }
		,{ "The field accord is part of Nia's identity. Her equipment and decisions now carry it into every fight.", L"这份职责协定已经成为妮娅的一部分；她会把对应装备与判断带进每场战斗。", "The field accord is part of Nia's identity. Her equipment and decisions now carry it into every fight.", L"役割協定はニアの個性になった。装備と判断は以後すべての戦闘へ持ち込まれる。" }
		,{ "The field proof is complete. Return to the Moonpath campfire and certify it face to face.", L"实战证明已经完成；返回月径营火，当面完成认证。", "The field proof is complete. Return to the Moonpath campfire and certify it face to face.", L"実戦証明は完了。月径の焚き火へ戻り、対面で認定する。" }
		,{ "Fight near Nia and let hostile pressure meet her shield twice.", L"在妮娅附近作战，让敌人的压力两次撞上她的盾。", "Fight near Nia and let hostile pressure meet her shield twice.", L"ニアの近くで戦い、敵の圧力を二度彼女の盾で受ける。" }
		,{ "Enter a real enemy fight and create room for Nia to land three strikes.", L"进入真实敌战，为妮娅创造三次有效攻击的空间。", "Enter a real enemy fight and create room for Nia to land three strikes.", L"実敵との戦闘で、ニアが三回攻撃できる隙を作る。" }
		,{ "Carry at least one Wild Herb and let Nia respond when your health falls below 55%.", L"携带至少一株野生草药，在生命低于 55% 时让妮娅实施救护。", "Carry at least one Wild Herb and let Nia respond when your health falls below 55%.", L"野草を一つ以上携帯し、体力55%未満でニアの救護を受ける。" }
		,{ "At the Moonpath campfire, agree on one field duty and prove it together in a real fight.", L"在月径营火商定一项职责，再在真实战斗中共同证明它。", "At the Moonpath campfire, agree on one field duty and prove it together in a real fight.", L"月径の焚き火で役割を一つ決め、実戦で共に証明する。" }
		,{ "No field duty certified", L"尚无已认证职责", "No field duty certified", L"認定済み役割なし" }
		,{ "Persistent: shield kit, 110 health, close formation, slower 7-damage strikes.", L"长期生效：盾装、110 生命、贴身队形、较慢的 7 伤害攻击。", "Persistent: shield kit, 110 health, close formation, slower 7-damage strikes.", L"永続：盾装備、体力110、近接隊形、遅めの7ダメージ攻撃。" }
		,{ "Persistent: skirmisher kit, 76 health, 22m pursuit, fast 13-damage strikes.", L"长期生效：突袭装、76 生命、22 米追击、快速的 13 伤害攻击。", "Persistent: skirmisher kit, 76 health, 22m pursuit, fast 13-damage strikes.", L"永続：急襲装備、体力76、22m追撃、高速13ダメージ攻撃。" }
		,{ "Persistent: medic kit, 26 healing below 55%, 1 herb per heal, 22s cooldown.", L"长期生效：救护装、低于 55% 时治疗 26、每次消耗一株草药、冷却 22 秒。", "Persistent: medic kit, 26 healing below 55%, 1 herb per heal, 22s cooldown.", L"永続：衛生装備、55%未満で26回復、毎回薬草一つ、再使用22秒。" }
		,{ "Choose a duty to see its persistent equipment, AI, resource, and risk changes.", L"选择职责后可查看长期装备、行为、资源与风险变化。", "Choose a duty to see its persistent equipment, AI, resource, and risk changes.", L"役割を選ぶと永続装備、行動、資源、危険の変化を確認できる。" }
		,{ "Complete a Moonpath expedition with Nia before negotiating field duties.", L"先与妮娅完成一次月径远征，才能商定野外职责。", "Complete a Moonpath expedition with Nia before negotiating field duties.", L"野外役割を相談する前に、ニアと月径遠征を完了する。" }
		,{ "Field duties must be agreed beside the Wild Forest Moonpath campfire.", L"野外职责必须在野林月径营火旁商定。", "Field duties must be agreed beside the Wild Forest Moonpath campfire.", L"野外役割は野森の月径焚き火で相談する。" }
		,{ "Nia's field duty is already certified for this journey.", L"妮娅本次旅程的职责已经认证。", "Nia's field duty is already certified for this journey.", L"この旅でのニアの役割は認定済み。" }
		,{ "Finish or withdraw the current field trial before choosing another duty.", L"先完成或撤销当前试行，再选择其他职责。", "Finish or withdraw the current field trial before choosing another duty.", L"別の役割を選ぶ前に、現在の試行を完了または撤回する。" }
		,{ "Choose an actual field duty.", L"请选择一项实际职责。", "Choose an actual field duty.", L"実際の野外役割を選ぶ。" }
		,{ "Roadguard training needs one Patchwork Ward Kit in either travel pack.", L"守路训练需要任一行囊中有一份拼补护符包。", "Roadguard training needs one Patchwork Ward Kit in either travel pack.", L"街道護衛訓練には、どちらかの旅袋に補修護符キット一つが必要。" }
		,{ "Field medic training needs one Greenfall Soothing Tonic in either travel pack.", L"救护训练需要任一行囊中有一瓶绿瀑镇舒缓药剂。", "Field medic training needs one Greenfall Soothing Tonic in either travel pack.", L"衛生兵訓練には、どちらかの旅袋にグリーンフォール鎮静薬一本が必要。" }
		,{ "Ward kit fitted. Stay within four metres while Nia receives two real enemy hits.", L"护符装已经穿好；妮娅承受两次真实敌击时，请保持在四米内。", "Ward kit fitted. Stay within four metres while Nia receives two real enemy hits.", L"護符装備を装着。ニアが実敵の攻撃を二回受ける間、四メートル以内にいる。" }
		,{ "Light kit fitted. Create room for Nia to land three real hostile strikes.", L"轻装已经穿好；为妮娅创造三次真实敌击的空间。", "Light kit fitted. Create room for Nia to land three real hostile strikes.", L"軽装を装着。ニアが実敵へ三回攻撃できる隙を作る。" }
		,{ "Medic kit fitted. Carry a Wild Herb and let Nia answer a real low-health moment.", L"救护装已经穿好；携带野生草药，让妮娅应对一次真实的低生命危机。", "Medic kit fitted. Carry a Wild Herb and let Nia answer a real low-health moment.", L"衛生装備を装着。野草を携帯し、実際の低体力危機をニアに処置させる。" }
		,{ "Nia holds the second hostile impact beside you. The Roadguard proof is ready for campfire certification.", L"妮娅在你身边挡住了第二次敌击；守路实证可以回营火认证。", "Nia holds the second hostile impact beside you. The Roadguard proof is ready for campfire certification.", L"ニアが隣で二度目の敵撃を受けた。街道護衛の証明を焚き火で認定できる。" }
		,{ "Nia meets a real hostile impact beside you. One more guarded hit is needed.", L"妮娅在你身边承受了一次真实敌击；还需要再挡一次。", "Nia meets a real hostile impact beside you. One more guarded hit is needed.", L"ニアが隣で実敵の攻撃を受けた。あと一回防ぐ必要がある。" }
		,{ "Nia lands the third real strike. The Trailstriker proof is ready for campfire certification.", L"妮娅完成第三次真实攻击；突袭手实证可以回营火认证。", "Nia lands the third real strike. The Trailstriker proof is ready for campfire certification.", L"ニアが三回目の実攻撃に成功。急襲手の証明を焚き火で認定できる。" }
		,{ "Nia's hostile strike counts. Keep pressure on the same real fight.", L"妮娅的敌击已经计入；继续维持这场真实战斗的压力。", "Nia's hostile strike counts. Keep pressure on the same real fight.", L"ニアの敵撃を記録。同じ実戦で圧力を維持する。" }
		,{ "Nia reaches for the medic pouch, but neither travel pack has a Wild Herb.", L"妮娅伸手去拿救护包，但两个行囊里都没有野生草药。", "Nia reaches for the medic pouch, but neither travel pack has a Wild Herb.", L"ニアは救護袋へ手を伸ばしたが、どちらの旅袋にも野草がない。" }
		,{ "Nia spends a real Wild Herb and stabilizes you. The medic proof is ready for campfire certification.", L"妮娅真实消耗一株野生草药并稳住了你；救护实证可以回营火认证。", "Nia spends a real Wild Herb and stabilizes you. The medic proof is ready for campfire certification.", L"ニアが野草を実消費してあなたを安定させた。衛生兵の証明を焚き火で認定できる。" }
		,{ "Nia spends one party Wild Herb and restores 26 health under the certified field accord.", L"妮娅按已认证协定消耗队伍一株野生草药，恢复 26 生命。", "Nia spends one party Wild Herb and restores 26 health under the certified field accord.", L"ニアが認定協定に従い隊の野草一つを消費し、体力を26回復。" }
		,{ "Nia was downed during the field trial. Training supplies stay spent; regroup at the campfire to choose again.", L"妮娅在试行中倒下；训练物资不会返还，请回营火整队后重新选择。", "Nia was downed during the field trial. Training supplies stay spent; regroup at the campfire to choose again.", L"ニアが試行中に戦闘不能。訓練物資は返却されない。焚き火で立て直し再選択する。" }
		,{ "Withdraw a field trial face to face at the Moonpath campfire.", L"请在月径营火当面撤销试行。", "Withdraw a field trial face to face at the Moonpath campfire.", L"月径の焚き火で対面して試行を撤回する。" }
		,{ "There is no active field trial to withdraw.", L"当前没有可撤销的职责试行。", "There is no active field trial to withdraw.", L"撤回できる実戦試行はない。" }
		,{ "The trial is withdrawn without refunding its committed training supplies. Nia is ready to discuss another duty.", L"试行已撤销，投入的训练物资不退；妮娅可以商量另一项职责。", "The trial is withdrawn without refunding its committed training supplies. Nia is ready to discuss another duty.", L"訓練物資を返却せず試行を撤回。ニアは別の役割を相談できる。" }
		,{ "Certify the proven duty face to face at the Moonpath campfire.", L"请在月径营火当面认证已经实证的职责。", "Certify the proven duty face to face at the Moonpath campfire.", L"月径の焚き火で対面して実証済み役割を認定する。" }
		,{ "The current duty still needs its real field proof.", L"当前职责仍需要真实实战证明。", "The current duty still needs its real field proof.", L"現在の役割にはまだ実戦証明が必要。" }
		,{ "Nia signs the field accord after checking that your leadership still has surviving sections.", L"妮娅确认你的领导力还有几段幸存内容后，签下了职责协定。", "Nia signs the field accord after checking that your leadership still has surviving sections.", L"あなたの統率力にまだ生き残った部分があると確認し、ニアは役割協定へ署名した。" }
		,{ "Survival rank 2 | Roadguard accord | close protection", L"生存 2 级｜守路协定｜贴身保护", "Survival rank 2 | Roadguard accord | close protection", L"生存ランク2｜街道護衛協定｜近接護衛" }
		,{ "Survival rank 2 | Trailstriker accord | pursuit pressure", L"生存 2 级｜突袭手协定｜追击压制", "Survival rank 2 | Trailstriker accord | pursuit pressure", L"生存ランク2｜急襲手協定｜追撃圧力" }
		,{ "Survival rank 2 | Field Medic accord | herb triage", L"生存 2 级｜救护员协定｜草药分诊", "Survival rank 2 | Field Medic accord | herb triage", L"生存ランク2｜衛生兵協定｜薬草処置" }
		,{ "Connected saber and shield | reinforced road cloak", L"结构完整的军刀与盾｜加固行路斗篷", "Connected saber and shield | reinforced road cloak", L"接続済み軍刀と盾｜補強旅装" }
		,{ "Connected skirmisher blades | light Moonpath rig", L"结构完整的突袭刃｜月径轻装", "Connected skirmisher blades | light Moonpath rig", L"接続済み急襲刃｜月径軽装" }
		,{ "Connected medic staff and satchel | travel cloak", L"结构完整的救护杖与挎包｜旅行斗篷", "Connected medic staff and satchel | travel cloak", L"接続済み救護杖と鞄｜旅装" }
		,{ "Field accord certified | expects you to honor the same job description", L"职责协定已认证｜她也要求你遵守同一份职位说明", "Field accord certified | expects you to honor the same job description", L"役割協定認定済み｜あなたにも同じ職務記述の遵守を要求" }
		,{ "Rain-Ruined Trailguard Roster", L"雨蚀守路队名册", "Rain-Ruined Trailguard Roster", L"雨濡れの街道護衛名簿" }
		,{ "A water-swollen roll of names that survived an ambush, three winters, and one bandit's attempt to use page one as a pot mat.", L"一卷泡涨的姓名，熬过伏击、三个冬天，以及某个劫匪把第一页拿来垫锅的尝试。", "A water-swollen roll of names that survived an ambush, three winters, and one bandit's attempt to use page one as a pot mat.", L"待ち伏せと三度の冬、さらに一頁目を鍋敷きにした盗賊まで生き延びた、水で膨れた名簿。" }
		,{ "Recovered from the roster thief at the Wild Forest raider signpost", L"从野林劫匪路标旁的名册窃贼处夺回", "Recovered from the roster thief at the Wild Forest raider signpost", L"野生林の襲撃者標識にいた名簿泥棒から回収" }
		,{ "Nia's Rain-Ruined Roster", L"妮娅的雨蚀名册", "Nia's Rain-Ruined Roster", L"ニアの雨濡れ名簿" }
		,{ "remembered", L"名字已被记住", "remembered", L"名は記憶された" }
		,{ "choose_custodian", L"选择名册保管人", "choose_custodian", L"名簿の預け先を選ぶ" }
		,{ "recover_at_signpost", L"在劫匪路标取回名册", "recover_at_signpost", L"襲撃者標識で名簿を回収" }
		,{ "hunt_roster_thief", L"追捕名册窃贼", "hunt_roster_thief", L"名簿泥棒を追う" }
		,{ "Nia carries the restored names and enters every fight with eight more maximum health.", L"妮娅随身保管复原的姓名；此后每次参战都额外获得 8 点最大生命。", "Nia carries the restored names and enters every fight with eight more maximum health.", L"ニアが復元された名を携え、以後の戦闘では最大体力が8増える。" }
		,{ "The guild archives the names and will subtract four gold from the next named Greenfall applicant.", L"公会把姓名归档；下一名绿落镇实名应募者的签约费减少 4 金。", "The guild archives the names and will subtract four gold from the next named Greenfall applicant.", L"ギルドが名を保管し、次のグリーンフォールの記名応募者は契約金が4ゴールド安くなる。" }
		,{ "The Gate Caller is notifying the families. Greenfall Watch standing and Nia's bond remember the choice.", L"守门传令员正在通知家属；绿落镇守望声望与妮娅的羁绊都会记住这次选择。", "The Gate Caller is notifying the families. Greenfall Watch standing and Nia's bond remember the choice.", L"門の呼び手が遺族へ知らせている。グリーンフォール衛士の評判とニアの絆に選択が残る。" }
		,{ "Certify Nia's field duty before asking her to reopen a private Trailguard loss.", L"先认证妮娅的实战职责，才适合请她重提守路队的私人伤痛。", "Certify Nia's field duty before asking her to reopen a private Trailguard loss.", L"ニアの実戦役割を認定してから、街道護衛隊の個人的な喪失を聞こう。" }
		,{ "Speak with Nia in Greenfall when you are ready to recover the names her old patrol lost.", L"准备好找回旧巡逻队遗失的姓名后，在绿落镇当面找妮娅。", "Speak with Nia in Greenfall when you are ready to recover the names her old patrol lost.", L"旧巡回隊が失った名を取り戻す覚悟ができたら、グリーンフォールでニアと話す。" }
		,{ "Choose one custodian in person: Nia, Greenfall guild reception, or the Gate Caller.", L"当面选择一名永久保管人：妮娅、绿落镇公会前台，或守门传令员。", "Choose one custodian in person: Nia, Greenfall guild reception, or the Gate Caller.", L"対面で恒久的な預け先を選ぶ：ニア、グリーンフォールのギルド受付、門の呼び手。" }
		,{ "Inspect the Wild Forest raider signpost and recover the rain-ruined roster.", L"检查野林的劫匪路标，取回雨蚀名册。", "Inspect the Wild Forest raider signpost and recover the rain-ruined roster.", L"野生林の襲撃者標識を調べ、雨濡れの名簿を回収する。" }
		,{ "Find and defeat the Roster Thief beside the Wild Forest raider signpost.", L"找到并击败野林劫匪路标旁的名册窃贼。", "Find and defeat the Roster Thief beside the Wild Forest raider signpost.", L"野生林の襲撃者標識にいる名簿泥棒を見つけて倒す。" }
		,{ "ROSTER 1/1 · CUSTODIAN 1/1", L"名册 1/1 · 保管人 1/1", "ROSTER 1/1 · CUSTODIAN 1/1", L"名簿 1/1・預け先 1/1" }
		,{ "THIEF 1/1 · ROSTER 1/1 · CUSTODIAN 0/1", L"窃贼 1/1 · 名册 1/1 · 保管人 0/1", "THIEF 1/1 · ROSTER 1/1 · CUSTODIAN 0/1", L"泥棒 1/1・名簿 1/1・預け先 0/1" }
		,{ "THIEF 1/1 · ROSTER 0/1 · CUSTODIAN 0/1", L"窃贼 1/1 · 名册 0/1 · 保管人 0/1", "THIEF 1/1 · ROSTER 0/1 · CUSTODIAN 0/1", L"泥棒 1/1・名簿 0/1・預け先 0/1" }
		,{ "THIEF 0/1 · ROSTER 0/1 · CUSTODIAN 0/1", L"窃贼 0/1 · 名册 0/1 · 保管人 0/1", "THIEF 0/1 · ROSTER 0/1 · CUSTODIAN 0/1", L"泥棒 0/1・名簿 0/1・預け先 0/1" }
		,{ "NOT ACCEPTED", L"尚未接受", "NOT ACCEPTED", L"未受注" }
		,{ "Nia keeps: bond +4 and +8 max health · Guild archives: next Greenfall named recruit -4 gold · Families: bond +2 and Watch standing +2", L"妮娅保管：羁绊 +4、最大生命 +8 · 公会归档：下一名绿落镇实名招募 -4 金 · 通知家属：羁绊 +2、守望声望 +2", "Nia keeps: bond +4 and +8 max health · Guild archives: next Greenfall named recruit -4 gold · Families: bond +2 and Watch standing +2", L"ニア保管：絆+4、最大体力+8・ギルド保管：次の記名雇用-4ゴールド・遺族へ：絆+2、衛士評判+2" }
		,{ "Nia will not reopen the old roster until you have proven one field accord together.", L"在你们共同实证一项职责协定前，妮娅不会重新翻开旧名册。", "Nia will not reopen the old roster until you have proven one field accord together.", L"共に一つの役割協定を実証するまで、ニアは古い名簿を開かない。" }
		,{ "The rain-ruined roster already has a permanent custodian.", L"雨蚀名册已经有永久保管人。", "The rain-ruined roster already has a permanent custodian.", L"雨濡れの名簿には既に恒久的な預け先がある。" }
		,{ "The roster search is already active.", L"名册搜寻已经开始。", "The roster search is already active.", L"名簿捜索は既に進行中。" }
		,{ "Nia marks the raider signpost. The bandits used page one as a pot mat; she would like the names back before lunch.", L"妮娅标出了劫匪路标。劫匪拿第一页垫了锅；她希望午饭前把姓名拿回来。", "Nia marks the raider signpost. The bandits used page one as a pot mat; she would like the names back before lunch.", L"ニアが襲撃者標識に印を付けた。盗賊は一頁目を鍋敷きにしたらしい。昼食前に名を取り戻したいそうだ。" }
		,{ "The Roster Thief is down. The names are still wedged behind the raider signpost; inspect it in person.", L"名册窃贼倒下了。姓名仍卡在劫匪路标后面；请亲自检查。", "The Roster Thief is down. The names are still wedged behind the raider signpost; inspect it in person.", L"名簿泥棒を倒した。名はまだ襲撃者標識の裏に挟まっている。自分で調べよう。" }
		,{ "Nia has not asked you to recover a roster.", L"妮娅还没有委托你取回名册。", "Nia has not asked you to recover a roster.", L"ニアから名簿回収を頼まれていない。" }
		,{ "The Roster Thief still controls the signpost. Defeat the real hostile first.", L"名册窃贼仍控制着路标；先击败这个真实敌人。", "The Roster Thief still controls the signpost. Defeat the real hostile first.", L"名簿泥棒がまだ標識を押さえている。先に実在する敵を倒す。" }
		,{ "The rain-ruined roster is already in the travelling party's care.", L"雨蚀名册已经由旅行队伍保管。", "The rain-ruined roster is already in the travelling party's care.", L"雨濡れの名簿は既に旅の一行が保管している。" }
		,{ "You pull a swollen leather roster from the signpost. The ink survived better than the bandit's lunch.", L"你从路标里抽出一本泡涨的皮革名册。墨迹活得比劫匪的午饭更久。", "You pull a swollen leather roster from the signpost. The ink survived better than the bandit's lunch.", L"標識から水で膨れた革の名簿を引き抜いた。インクは盗賊の昼食より長生きした。" }
		,{ "Choose a real custodian for the roster.", L"请为名册选择一名真实的保管人。", "Choose a real custodian for the roster.", L"名簿の実在する預け先を選ぶ。" }
		,{ "The roster's permanent custodian is already recorded.", L"名册的永久保管人已经登记。", "The roster's permanent custodian is already recorded.", L"名簿の恒久的な預け先は既に記録済み。" }
		,{ "Recover the physical roster before deciding who keeps its names.", L"先取回实体名册，再决定由谁保管这些姓名。", "Recover the physical roster before deciding who keeps its names.", L"誰が名を預かるか決める前に、実物の名簿を回収する。" }
		,{ "The physical roster is not in your pack.", L"实体名册不在你的背包里。", "The physical roster is not in your pack.", L"実物の名簿が自分の荷物にない。" }
		,{ "Nia keeps the names in her trail pack. Remembering who stood beside her adds 8 maximum health to every field duty.", L"妮娅把姓名收进行路背包。记住曾与她并肩的人，使她在每项实战职责中增加 8 点最大生命。", "Nia keeps the names in her trail pack. Remembering who stood beside her adds 8 maximum health to every field duty.", L"ニアが名を旅袋へ収めた。共に立った者を覚えていることで、全ての実戦役割で最大体力が8増える。" }
		,{ "Greenfall Guild archives the names and issues a 4-gold signing credit for the next named local applicant. They call this grief-adjusted recruitment accounting.", L"绿落镇公会归档姓名，并为下一名本地实名应募者签发 4 金优惠。他们称之为“悲伤调整后的招募会计”。", "Greenfall Guild archives the names and issues a 4-gold signing credit for the next named local applicant. They call this grief-adjusted recruitment accounting.", L"グリーンフォールのギルドが名を保管し、次の地元記名応募者に4ゴールドの契約割引を出した。名目は『悲嘆調整済み採用会計』。" }
		,{ "The Gate Caller begins carrying the names home. Nia's bond rises by 2 and Greenfall Watch standing rises by 2.", L"守门传令员开始把姓名送回家。妮娅羁绊 +2，绿落镇守望声望 +2。", "The Gate Caller begins carrying the names home. Nia's bond rises by 2 and Greenfall Watch standing rises by 2.", L"門の呼び手が名を故郷へ届け始めた。ニアの絆+2、グリーンフォール衛士の評判+2。" }
		,{ "I'LL BRING THE LOST NAMES BACK", L"我会把遗失的姓名带回来", "I'LL BRING THE LOST NAMES BACK", L"失われた名を取り戻す" }
		,{ "Wild Forest signpost · defeat the real thief · recover the roster · choose its permanent keeper.", L"野林路标 · 击败真实窃贼 · 取回名册 · 选择永久保管人。", "Wild Forest signpost · defeat the real thief · recover the roster · choose its permanent keeper.", L"野生林の標識・実在する泥棒を倒す・名簿を回収・恒久的な預け先を選ぶ。" }
		,{ "GIVE THE ROSTER BACK TO NIA", L"把名册交还妮娅", "GIVE THE ROSTER BACK TO NIA", L"名簿をニアへ返す" }
		,{ "Permanent: Nia carries the names, bond +4, and every certified field duty gains 8 maximum health.", L"永久后果：妮娅随身保管姓名，羁绊 +4；所有已认证实战职责获得 8 点最大生命。", "Permanent: Nia carries the names, bond +4, and every certified field duty gains 8 maximum health.", L"恒久効果：ニアが名を携え、絆+4。認定済みの全実戦役割で最大体力+8。" }
		,{ "NIA'S RAIN-RUINED ROSTER · IN THE FIELD", L"妮娅的雨蚀名册 · 搜寻中", "NIA'S RAIN-RUINED ROSTER · IN THE FIELD", L"ニアの雨濡れ名簿・捜索中" }
		,{ "THE LOST NAMES HAVE A CUSTODIAN", L"遗失的姓名已有归处", "THE LOST NAMES HAVE A CUSTODIAN", L"失われた名には預け先がある" }
		,{ "ARCHIVE NIA'S RAIN-RUINED ROSTER", L"归档妮娅的雨蚀名册", "ARCHIVE NIA'S RAIN-RUINED ROSTER", L"ニアの雨濡れ名簿を保管" }
		,{ "Permanent: the next named Greenfall guild applicant costs 4 less gold. Nia does not keep the names herself.", L"永久后果：下一名绿落镇公会实名应募者少花 4 金；姓名不由妮娅亲自保管。", "Permanent: the next named Greenfall guild applicant costs 4 less gold. Nia does not keep the names herself.", L"恒久効果：次のグリーンフォールの記名応募者は4ゴールド安い。名はニア自身の手元には残らない。" }
		,{ "TRAILGUARD ROSTER · ARCHIVED", L"守路队名册 · 已归档", "TRAILGUARD ROSTER · ARCHIVED", L"街道護衛名簿・保管済み" }
		,{ "ASK THE GATE CALLER TO FIND THE FAMILIES", L"请守门传令员寻找家属", "ASK THE GATE CALLER TO FIND THE FAMILIES", L"門の呼び手に遺族捜しを頼む" }
		,{ "Permanent: Nia bond +2 and Greenfall Watch standing +2. The names leave your pack and begin travelling home.", L"永久后果：妮娅羁绊 +2、绿落镇守望声望 +2；姓名离开背包，踏上归家路。", "Permanent: Nia bond +2 and Greenfall Watch standing +2. The names leave your pack and begin travelling home.", L"恒久効果：ニアの絆+2、グリーンフォール衛士の評判+2。名は荷物を離れ、故郷へ向かう。" }
		,{ "THE NAMES ARE TRAVELLING HOME", L"姓名正在归家途中", "THE NAMES ARE TRAVELLING HOME", L"名は故郷へ向かっている" }
		,{ "Roster Thief - carrying Nia's rain-ruined Trailguard names beside the raider signpost", L"名册窃贼——在劫匪路标旁携带妮娅雨蚀的守路队姓名", "Roster Thief - carrying Nia's rain-ruined Trailguard names beside the raider signpost", L"名簿泥棒――襲撃者標識のそばでニアの雨濡れ街道護衛名簿を所持" }
		,{ "Discuss the Rain-Ruined Trailguard Roster", L"商量雨蚀守路队名册", "Discuss the Rain-Ruined Trailguard Roster", L"雨濡れの街道護衛名簿を相談" }
		,{ "ROSTER CREDIT · NEXT NAMED GREENFALL RECRUIT -4 GOLD", L"名册优惠 · 下一名绿落镇实名招募 -4 金", "ROSTER CREDIT · NEXT NAMED GREENFALL RECRUIT -4 GOLD", L"名簿割引・次のグリーンフォール記名雇用 -4ゴールド" }
		,{ "Returned the lost Trailguard names to Nia", L"把遗失的守路队姓名交还妮娅", "Returned the lost Trailguard names to Nia", L"失われた街道護衛隊の名をニアへ返した" }
		,{ "Archived the lost Trailguard roster with Greenfall Guild", L"把遗失的守路队名册交给绿落镇公会归档", "Archived the lost Trailguard roster with Greenfall Guild", L"失われた街道護衛名簿をグリーンフォールのギルドへ保管した" }
		,{ "Returned the lost Trailguard names to their families", L"把遗失的守路队姓名送还家属", "Returned the lost Trailguard names to their families", L"失われた街道護衛隊の名を遺族へ返した" }
		,{ "Nia Rainpaw - Beastfolk Trailguard", L"妮娅·雨爪——兽人守路人", "Nia Rainpaw - Beastfolk Trailguard", L"ニア・レインポウ――獣人の街道護衛" }
		,{ "Greenfall Adventurer Guild Reception - speak with receptionist", L"绿落镇冒险者公会前台——与接待员交谈", "Greenfall Adventurer Guild Reception - speak with receptionist", L"グリーンフォール冒険者ギルド受付――受付係と話す" }
		,{ "Greenfall Human Gate Caller - listening for road news", L"绿落镇人类守门传令员——倾听道路消息", "Greenfall Human Gate Caller - listening for road news", L"グリーンフォールの人間門呼び――街道の知らせを聞く" }
		,{ "Applicant signed with the archived Trailguard roster credit. The named adventurer joined the Lantern Company.", L"名册归档优惠已抵扣签约费；这名实名冒险者加入了灯火旅团。", "Applicant signed with the archived Trailguard roster credit. The named adventurer joined the Lantern Company.", L"街道護衛名簿の保管割引で契約成立。記名冒険者が灯火団へ加入した。" }
		,{ "Greenfall Southwest Riverbank", L"绿瀑镇西南河岸", "Greenfall Southwest Riverbank", L"グリーンフォール南西の川岸" }
		,{ "Moonleaf Trout", L"月叶鳟", "Moonleaf Trout", L"月葉マス" }
		,{ "Glassback Carp", L"镜背鲤", "Glassback Carp", L"鏡背コイ" }
		,{ "Tollkeeper Eel", L"收税鳗", "Tollkeeper Eel", L"通行税ウナギ" }
		,{ "Fish", L"鱼类", "Fish", L"魚類" }
		,{ "A cool river trout with leaf-shaped fins. It looks more employable than the public fishing rod.", L"一尾带叶形鳍的清凉河鳟；看起来比那根公用鱼竿更适合就业。", "A cool river trout with leaf-shaped fins. It looks more employable than the public fishing rod.", L"葉形のひれを持つ冷たい川マス。共同竿より働き者に見える。" }
		,{ "A broad carp whose translucent ridge catches green light and extremely specific market interest.", L"宽背鲤鱼，半透明背脊会接住绿光，也会接住极其具体的市场兴趣。", "A broad carp whose translucent ridge catches green light and extremely specific market interest.", L"半透明の背が緑光と妙に具体的な市場需要を受け止める幅広のコイ。" }
		,{ "A copper-striped eel said to assess every traveller's income before deciding whether to bite.", L"带铜色条纹的鳗鱼，据说下口前会先评估每位旅人的收入。", "A copper-striped eel said to assess every traveller's income before deciding whether to bite.", L"噛む前に旅人の所得を査定すると噂される、銅縞のウナギ。" }
		,{ "Caught at the Greenfall southwest riverbank", L"钓自绿瀑镇西南河岸", "Caught at the Greenfall southwest riverbank", L"グリーンフォール南西の川岸で釣獲" }
		,{ "Sell one fresh, leaf-finned river trout.", L"出售一尾带叶形鳍的新鲜河鳟。", "Sell one fresh, leaf-finned river trout.", L"葉形のひれを持つ新鮮な川マスを一尾売る。" }
		,{ "Sell one broad carp with a translucent green ridge.", L"出售一尾带半透明绿脊的宽背鲤。", "Sell one broad carp with a translucent green ridge.", L"半透明の緑の背を持つ幅広のコイを一尾売る。" }
		,{ "Sell one copper-striped eel after it finishes auditing you.", L"等铜纹鳗审计完你之后，把它卖掉。", "Sell one copper-striped eel after it finishes auditing you.", L"銅縞ウナギの監査終了後に一尾売る。" }
		,{ "Greenfall riverbank -> market kitchen", L"绿瀑河岸 → 市场厨房", "Greenfall riverbank -> market kitchen", L"グリーンフォール川岸 → 市場厨房" }
		,{ "Greenfall riverbank -> apothecary buyers", L"绿瀑河岸 → 药房买家", "Greenfall riverbank -> apothecary buyers", L"グリーンフォール川岸 → 薬房の買い手" }
		,{ "Greenfall riverbank -> suspicious restaurateurs", L"绿瀑河岸 → 可疑餐馆老板", "Greenfall riverbank -> suspicious restaurateurs", L"グリーンフォール川岸 → 怪しい料理店" }
		,{ "The public rod is not yet available.", L"公用鱼竿尚未开放。", "The public rod is not yet available.", L"共同の釣り竿はまだ利用できない。" }
		,{ "You do not carry this bait.", L"你没有携带这种鱼饵。", "You do not carry this bait.", L"この餌を持っていない。" }
		,{ "A fish is already on this line.", L"这根线上已经有鱼咬钩。", "A fish is already on this line.", L"すでに魚が掛かっている。" }
		,{ "Decide where the landed catch goes before casting again.", L"先决定上岸渔获的去向，再次抛竿。", "Decide where the landed catch goes before casting again.", L"次に投げる前に、釣果の行き先を決める。" }
		,{ "That item is not accepted by the public bait tin.", L"公用鱼饵罐不接受这种物品。", "That item is not accepted by the public bait tin.", L"共同餌箱ではその品を受け付けない。" }
		,{ "That bait is no longer in your pack.", L"那份鱼饵已经不在背包里。", "That bait is no longer in your pack.", L"その餌はもう荷物にない。" }
		,{ "Bait committed. The float sinks and the first readable river sign appears.", L"鱼饵已经投入；浮标下沉，第一道可读水势出现。", "Bait committed. The float sinks and the first readable river sign appears.", L"餌を投入。浮きが沈み、最初の読める川の合図が現れた。" }
		,{ "Public rod and bait are ready at the lake.", L"湖边备有公用鱼竿和鱼饵。", "Public rod and bait are ready at the lake.", L"湖畔に共用の竿と餌があります。" }
		,{ "The float dips. Watch how the line moves.", L"浮标一沉，注意鱼线的动静。", "The float dips. Watch how the line moves.", L"浮きが沈んだ。糸の動きを見よう。" }
		,{ "You reel in the line and return the rod.", L"你收起鱼线，归还了鱼竿。", "You reel in the line and return the rod.", L"糸を巻き、竿を返した。" }
		,{ "The public rod and all three baits are available here.", L"公用鱼竿和三种鱼饵均可使用。", "The public rod and all three baits are available here.", L"共用の竿と三種の餌を使えます。" }
		,{ "The fish got away. Choose any public bait to try again.", L"鱼跑了。任选一种公用鱼饵再试。", "The fish got away. Choose any public bait to try again.", L"魚が逃げた。好きな共用の餌で再挑戦できます。" }
		,{ "Correct line control. The fish changes its pull; read the next sign.", L"控线正确；鱼改变了拉力，读取下一道水势。", "Correct line control. The fish changes its pull; read the next sign.", L"糸さばき成功。魚の引きが変わった。次の合図を読む。" }
		,{ "The response window closes. The line takes one full measure of strain.", L"反应窗口结束；鱼线承受一格完整损伤。", "The response window closes. The line takes one full measure of strain.", L"反応時間終了。糸に一段階の負荷が掛かった。" }
		,{ "The chosen line action fights the visible sign. The line takes one measure of strain.", L"所选控线动作违背了可见水势；鱼线承受一格损伤。", "The chosen line action fights the visible sign. The line takes one measure of strain.", L"選んだ操作が見える合図に逆らった。糸に一段階の負荷が掛かった。" }
		,{ "The second strain breaks the line; committed bait is not returned.", L"第二格损伤扯断鱼线；已经投入的鱼饵不会返还。", "The second strain breaks the line; committed bait is not returned.", L"二度目の負荷で糸が切れ、投入済みの餌は戻らない。" }
		,{ "Three clean pulls land the Moonleaf Trout.", L"三次正确控线让月叶鳟成功上岸。", "Three clean pulls land the Moonleaf Trout.", L"三回の正しい操作で月葉マスを釣り上げた。" }
		,{ "Three clean pulls land the Glassback Carp.", L"三次正确控线让镜背鲤成功上岸。", "Three clean pulls land the Glassback Carp.", L"三回の正しい操作で鏡背コイを釣り上げた。" }
		,{ "Three clean pulls land the Tollkeeper Eel.", L"三次正确控线让收税鳗成功上岸。", "Three clean pulls land the Tollkeeper Eel.", L"三回の正しい操作で通行税ウナギを釣り上げた。" }
		,{ "Land a fish before assigning its destination.", L"先让鱼上岸，再决定它的去向。", "Land a fish before assigning its destination.", L"行き先を決める前に魚を釣り上げる。" }
		,{ "Moonleaf Trout enters your pack as a physical market item. The fish objects on procedural grounds.", L"月叶鳟作为实体市场物品进入背包；它以程序问题提出异议。", "Moonleaf Trout enters your pack as a physical market item. The fish objects on procedural grounds.", L"月葉マスが市場で売れる現物として荷物へ入った。魚は手続上の異議を申し立てた。" }
		,{ "Glassback Carp enters your pack as a physical market item. The fish objects on procedural grounds.", L"镜背鲤作为实体市场物品进入背包；它以程序问题提出异议。", "Glassback Carp enters your pack as a physical market item. The fish objects on procedural grounds.", L"鏡背コイが市場で売れる現物として荷物へ入った。魚は手続上の異議を申し立てた。" }
		,{ "Tollkeeper Eel enters your pack as a physical market item. The fish objects on procedural grounds.", L"收税鳗作为实体市场物品进入背包；它以程序问题提出异议。", "Tollkeeper Eel enters your pack as a physical market item. The fish objects on procedural grounds.", L"通行税ウナギが市場で売れる現物として荷物へ入った。魚は手続上の異議を申し立てた。" }
		,{ "First release recorded: river stewardship +1 and Greenfall water standing +1.", L"首次放生已记录：河流守护 +1，绿瀑水务声望 +1。", "First release recorded: river stewardship +1 and Greenfall water standing +1.", L"初放流を記録：河川保全+1、グリーンフォール水務評判+1。" }
		,{ "The fish returns to the river. Stewardship appreciates repetition but does not print infinite certificates.", L"鱼回到河里；河流守护感谢重复行动，但不会无限打印证书。", "The fish returns to the river. Stewardship appreciates repetition but does not print infinite certificates.", L"魚は川へ戻った。保全活動は反復を喜ぶが、証明書を無限発行はしない。" }
		,{ "Nia must be travelling with you before a catch can be shared.", L"妮娅必须与你同行，才能分享渔获。", "Nia must be travelling with you before a catch can be shared.", L"釣果を分けるにはニアが同行している必要がある。" }
		,{ "You share the first catch of this species with Nia. Both travellers recover and bond rises by 1.", L"你与妮娅分享了这种鱼的首次渔获；双方恢复，羁绊 +1。", "You share the first catch of this species with Nia. Both travellers recover and bond rises by 1.", L"この魚種の初釣果をニアと分けた。双方回復し、絆+1。" }
		,{ "You share the catch again. Both travellers recover; Nia notes that friendship is not a fish subscription.", L"你再次分享渔获；双方恢复。妮娅提醒你，友谊不是鱼类订阅服务。", "You share the catch again. Both travellers recover; Nia notes that friendship is not a fish subscription.", L"再び釣果を分け、双方回復。ニアは友情が魚の定期便ではないと指摘した。" }
		,{ "You withdraw the live line. The committed bait stays in the river and the fish keeps the anecdote.", L"你收回了仍在搏斗的鱼线；鱼饵留在河里，鱼保留了这段笑谈。", "You withdraw the live line. The committed bait stays in the river and the fish keeps the anecdote.", L"掛かった糸を引き上げた。餌は川に残り、魚は笑い話を持ち帰った。" }
		// AI_NAV_MOONLEAF_MANUAL_ALCHEMY_R22
		,{ "MOONLEAF MANUAL WORKSHOP", L"月叶手作炼金工坊", "MOONLEAF MANUAL WORKSHOP", L"月葉の手作業錬金工房" }
		,{ "ALCHEMY RANK", L"炼金等级", "ALCHEMY RANK", L"錬金ランク" }
		,{ "BEST WORK NEEDS OBSERVATION", L"好药要靠观察，不靠祈祷", "BEST WORK NEEDS OBSERVATION", L"良い薬には観察が要る" }
		,{ "WORKSHOP ROUTE", L"工坊流程", "WORKSHOP ROUTE", L"工房工程" }
		,{ "ONE LIVE BATCH · THREE PHYSICAL STATIONS", L"同一锅活性药液 · 三座实体工位", "ONE LIVE BATCH · THREE PHYSICAL STATIONS", L"一つの生きた仕込み・三つの実作業台" }
		,{ "STEP 1", L"第 1 步", "STEP 1", L"手順 1" }
		,{ "STEP 2", L"第 2 步", "STEP 2", L"手順 2" }
		,{ "STEP 3", L"第 3 步", "STEP 3", L"手順 3" }
		,{ "MORTAR PREPARATION", L"研钵预处理", "MORTAR PREPARATION", L"乳鉢で下処理" }
		,{ "CAULDRON HEAT", L"坩埚控火", "CAULDRON HEAT", L"大釜の火加減" }
		,{ "CLARIFICATION RACK", L"澄清架分离", "CLARIFICATION RACK", L"清澄棚で分離" }
		,{ "Read fibres, gel beads, or the ringing bowl before choosing how to work the base.", L"观察叶脉胶珠与研钵回响后再选择药底处理方式", "Read fibres, gel beads, or the ringing bowl before choosing how to work the base.", L"葉脈、ゲル粒、乳鉢の響きを読み、薬の土台の扱い方を決める。" }
		,{ "Walk the live batch to the fire and answer foam, ring, or steam before it changes.", L"把活性药液带到火边，识别泡沫色环与蒸汽后及时处理", "Walk the live batch to the fire and answer foam, ring, or steam before it changes.", L"生きた仕込みを火へ運び、泡、輪、蒸気が変わる前に対処する。" }
		,{ "Choose which settled layer reaches the bottle; the result enters your real pack.", L"选择沉淀后装瓶的药液层，成品会进入真实背包", "Choose which settled layer reaches the bottle; the result enters your real pack.", L"沈殿したどの層を瓶へ入れるか決める。完成品は実際の荷物に入る。" }
		,{ "YOU ARE HERE", L"你在这里", "YOU ARE HERE", L"現在地" }
		,{ "STEP RESOLVED", L"本步已完成", "STEP RESOLVED", L"手順完了" }
		,{ "BATCH WAITING HERE", L"药液正在此处等待", "BATCH WAITING HERE", L"仕込みがここで待機中" }
		,{ "NEXT STATION", L"后续工位", "NEXT STATION", L"次の作業台" }
		,{ "LIVE WORKSHOP SIGNAL", L"当前工坊信号", "LIVE WORKSHOP SIGNAL", L"現在の工房サイン" }
		,{ "MANUAL BATCH CONTRACT", L"手作批次规则", "MANUAL BATCH CONTRACT", L"手作業仕込みの規約" }
		,{ "WORKSHOP CLOCK", L"工坊倒计时", "WORKSHOP CLOCK", L"工房時計" }
		,{ "OBSERVATIONS HELD", L"已掌握观察", "OBSERVATIONS HELD", L"観察記録" }
		,{ "SOUND STEPS", L"正确步骤", "SOUND STEPS", L"正しい手順" }
		,{ "MISTAKES", L"次失误", "MISTAKES", L"回の失敗" }
		,{ "VISIBLE SKILL RULE", L"公开的技能规则", "VISIBLE SKILL RULE", L"公開スキル規則" }
		,{ "Alchemy rank 2 corrects exactly one mistaken station when the bottle is sealed.", L"炼金等级 2 会在封瓶时修正恰好一次工位失误。", "Alchemy rank 2 corrects exactly one mistaken station when the bottle is sealed.", L"錬金ランク2なら、封栓時に作業台での失敗を一度だけ修正する。" }
		,{ "Rank 1 receives no hidden rescue. Two correct stations still make a standard tonic.", L"等级 1 没有隐藏保底；做对两个工位仍能得到标准药剂。", "Rank 1 receives no hidden rescue. Two correct stations still make a standard tonic.", L"ランク1に隠し救済はない。二工程正しければ標準薬になる。" }
		,{ "CLEAR DRAUGHT", L"澄澈药剂", "CLEAR DRAUGHT", L"澄明薬" }
		,{ "RESTORE 50 HEALTH + 45 STAMINA", L"恢复 50 生命 + 45 耐力", "RESTORE 50 HEALTH + 45 STAMINA", L"体力50 + スタミナ45回復" }
		,{ "THREE SOUND STEPS · OR RANK 2 CORRECTION", L"三步正确 · 或等级 2 纠错", "THREE SOUND STEPS · OR RANK 2 CORRECTION", L"三工程成功・またはランク2補正" }
		,{ "MURKY DRAUGHT", L"浑浊药剂", "MURKY DRAUGHT", L"濁り薬" }
		,{ "RESTORE 18 HEALTH · LOSE 12 STAMINA", L"恢复 18 生命 · 损失 12 耐力", "RESTORE 18 HEALTH · LOSE 12 STAMINA", L"体力18回復・スタミナ12消費" }
		,{ "FAILURE REMAINS USABLE · COST IS PUBLIC", L"失误成品仍可使用 · 代价公开", "FAILURE REMAINS USABLE · COST IS PUBLIC", L"失敗作も使用可・代償は公開" }
		,{ "LAST WORKSHOP RESULT", L"上次工坊结果", "LAST WORKSHOP RESULT", L"前回の工房結果" }
		,{ "No manual batch has been bottled yet.", L"尚未封装过手作批次。", "No manual batch has been bottled yet.", L"手作業の仕込みはまだ瓶詰めされていない。" }
		,{ "CHOOSE ONE PHYSICAL ACTION", L"选择一项实际操作", "CHOOSE ONE PHYSICAL ACTION", L"実作業を一つ選ぶ" }
		,{ "COMMIT THE REAGENTS", L"投入炼金材料", "COMMIT THE REAGENTS", L"試薬を投入" }
		,{ "CLICK CARD OR PRESS E", L"点击卡片或按 E", "CLICK CARD OR PRESS E", L"カードをクリック / E" }
		,{ "MOVE THE LIVE BATCH", L"移动活性药液", "MOVE THE LIVE BATCH", L"生きた仕込みを運ぶ" }
		,{ "REQUIRED MATERIALS", L"所需材料", "REQUIRED MATERIALS", L"必要素材" }
		,{ "QUALITY CONTRACT", L"品质规则", "QUALITY CONTRACT", L"品質規約" }
		,{ "Three signals decide clear, standard, or murky quality. Mistakes reduce quality; they do not rewind the clock.", L"三道信号决定澄澈、标准或浑浊品质。失误会降低品质，但不会倒转计时。", "Three signals decide clear, standard, or murky quality. Mistakes reduce quality; they do not rewind the clock.", L"三つのサインで澄明、標準、濁りが決まる。失敗は品質を下げるが、時計は巻き戻らない。" }
		,{ "COMMIT AND BEGIN 90s BATCH", L"投入材料并开始 90 秒批次", "COMMIT AND BEGIN 90s BATCH", L"投入して90秒の仕込み開始" }
		,{ "UP/DOWN ACTION   E / CLICK CHOOSE   ESC CLOSE · THE CLOCK CONTINUES IN THE WORLD", L"上下选择动作   E / 点击执行   ESC 关闭 · 世界中的计时仍会继续", "UP/DOWN ACTION   E / CLICK CHOOSE   ESC CLOSE · THE CLOCK CONTINUES IN THE WORLD", L"上下で操作選択   E / クリックで実行   ESC 閉じる・世界の時計は進み続ける" }
		,{ "E / CLICK BEGIN   ESC CLOSE · MATERIALS ARE SPENT WHEN THE LIVE BATCH STARTS", L"E / 点击开始   ESC 关闭 · 活性批次开始时才消耗材料", "E / CLICK BEGIN   ESC CLOSE · MATERIALS ARE SPENT WHEN THE LIVE BATCH STARTS", L"E / クリックで開始   ESC 閉じる・生きた仕込み開始時に素材を消費" }
		,{ "REAGENTS COMMITTED · WORKSHOP CLOCK LIVE", L"材料已投入 · 工坊计时开始", "REAGENTS COMMITTED · WORKSHOP CLOCK LIVE", L"試薬投入済み・工房時計作動中" }
		,{ "Manual workshop: commit one herb and one slime gel, then carry the same live batch through three physical stations.", L"手作工坊：投入一份野生药草和一份史莱姆胶，再把同一锅活性药液依次带过三座实体工位。", "Manual workshop: commit one herb and one slime gel, then carry the same live batch through three physical stations.", L"手作工房：野草薬とスライムゲルを一つずつ投入し、同じ生きた仕込みを三つの実作業台へ運ぶ。" }
		,{ "STEP 1/3 · Read the mortar, then choose how the leaf and gel should be prepared.", L"第 1/3 步 · 观察研钵，再决定怎样处理叶片和胶体。", "STEP 1/3 · Read the mortar, then choose how the leaf and gel should be prepared.", L"手順1/3・乳鉢を読み、葉とゲルの下処理を選ぶ。" }
		,{ "STEP 2/3 · Read the cauldron before heat turns medicine into municipal paperwork.", L"第 2/3 步 · 在火候把药变成市政事故报告前读懂坩埚。", "STEP 2/3 · Read the cauldron before heat turns medicine into municipal paperwork.", L"手順2/3・熱が薬を役所の事故報告書に変える前に大釜を読む。" }
		,{ "STEP 3/3 · Read the settling vessel and decide what actually enters the bottle.", L"第 3/3 步 · 观察沉淀容器，决定真正装进瓶里的部分。", "STEP 3/3 · Read the settling vessel and decide what actually enters the bottle.", L"手順3/3・沈殿容器を読み、実際に瓶へ入れる層を決める。" }
		,{ "Choose and confirm an otherworld origin before handling licensed workshop reagents.", L"先选择并确认异世界出身，才能处理工坊许可材料。", "Choose and confirm an otherworld origin before handling licensed workshop reagents.", L"工房の認可試薬を扱う前に異世界での来歴を選び確定する。" }
		,{ "Complete one ordinary Moonleaf formula first, or reach Alchemy rank 2 through meaningful practice.", L"先完成一份普通月叶配方，或通过有效实践达到炼金等级 2。", "Complete one ordinary Moonleaf formula first, or reach Alchemy rank 2 through meaningful practice.", L"通常の月葉処方を一度完成するか、有意義な実践で錬金ランク2に達する。" }
		,{ "A manual batch begins at the mortar, not at this station.", L"手作批次要从研钵开始，不是这里。", "A manual batch begins at the mortar, not at this station.", L"手作業の仕込みはこの台ではなく乳鉢から始める。" }
		,{ "Missing one Wild Herb. Gather in Wild Forest or buy at Greenfall market.", L"缺少一份野生药草。前往野林采集，或在绿落镇市场购买。", "Missing one Wild Herb. Gather in Wild Forest or buy at Greenfall market.", L"野草薬が一つ足りない。野生林で採取するか、グリーンフォール市場で買う。" }
		,{ "Missing one Slime Gel. Defeat slimes on the wild roads.", L"缺少一份史莱姆胶。去野外道路击败史莱姆。", "Missing one Slime Gel. Defeat slimes on the wild roads.", L"スライムゲルが一つ足りない。荒野の街道でスライムを倒す。" }
		,{ "The live batch is waiting at the cauldron. Move there before the timer expires.", L"活性药液正在坩埚处等待；计时结束前移动过去。", "The live batch is waiting at the cauldron. Move there before the timer expires.", L"生きた仕込みは大釜で待っている。時間切れ前に移動する。" }
		,{ "The live batch is waiting at the clarification rack. Move there before the timer expires.", L"活性药液正在澄清架处等待；计时结束前移动过去。", "The live batch is waiting at the clarification rack. Move there before the timer expires.", L"生きた仕込みは清澄棚で待っている。時間切れ前に移動する。" }
		,{ "The committed reagents are still waiting at the mortar.", L"已经投入的材料仍在研钵处等待。", "The committed reagents are still waiting at the mortar.", L"投入済みの試薬はまだ乳鉢で待っている。" }
		,{ "Grind along the leaf fibres", L"顺着叶脉细磨", "Grind along the leaf fibres", L"葉脈に沿って細かく挽く" }
		,{ "Turn broad veins into a fine paste before they knot around the pestle.", L"趁宽叶脉还没缠住杵，把它们磨成细腻药泥。", "Turn broad veins into a fine paste before they knot around the pestle.", L"太い葉脈が乳棒に絡む前に、細かなペーストへ挽く。" }
		,{ "Fold the pearl gel slowly", L"慢慢折入珍珠胶珠", "Fold the pearl gel slowly", L"真珠状ゲルをゆっくり折り込む" }
		,{ "Preserve the pale beads so they release medicine over time.", L"保留浅色胶珠，让药力逐步释放。", "Preserve the pale beads so they release medicine over time.", L"淡い粒を残し、薬効を時間をかけて放出させる。" }
		,{ "Tap the ringing rim and rest", L"轻敲回响的钵沿并静置", "Tap the ringing rim and rest", L"鳴る縁を叩いて休ませる" }
		,{ "Stop grinding when the bowl rings; another turn would bruise the extract.", L"研钵发出清响时停止；再转一圈就会伤到药液。", "Stop grinding when the bowl rings; another turn would bruise the extract.", L"乳鉢が鳴ったら止める。もう一回すれば抽出液を傷める。" }
		,{ "Bank the coals", L"拨开炭火", "Bank the coals", L"炭火を遠ざける" }
		,{ "Pull heat away before the foam carries medicine over the rim.", L"在泡沫把药液顶出锅沿前撤走热量。", "Pull heat away before the foam carries medicine over the rim.", L"泡が薬を縁から運び出す前に熱を引く。" }
		,{ "Follow the amber ring", L"顺着琥珀色环搅拌", "Follow the amber ring", L"琥珀の輪に沿って混ぜる" }
		,{ "Keep the heavier extract moving without breaking its bright ring.", L"让较重的药液持续流动，同时别打散明亮色环。", "Keep the heavier extract moving without breaking its bright ring.", L"明るい輪を壊さず、重い抽出液を動かし続ける。" }
		,{ "Vent the blue steam", L"放出蓝色蒸汽", "Vent the blue steam", L"青い蒸気を逃がす" }
		,{ "Lift the lid just enough to release volatile blue vapour.", L"只把盖子抬到刚好能放出挥发性蓝雾的高度。", "Lift the lid just enough to release volatile blue vapour.", L"揮発性の青い蒸気だけ逃がせる程度に蓋を上げる。" }
		,{ "Draw the clear lower layer", L"抽取下层清液", "Draw the clear lower layer", L"下層の澄んだ液を抜く" }
		,{ "Use the low tap while the medicine sits beneath its cloudy cap.", L"趁药液沉在浑浊顶层下方时使用低位龙头。", "Use the low tap while the medicine sits beneath its cloudy cap.", L"薬液が濁った上層の下にある間に低い栓を使う。" }
		,{ "Catch the silver motes", L"滤住银色微粒", "Catch the silver motes", L"銀の微粒を受け止める" }
		,{ "Pass the draught through cloth before the bright particles redissolve.", L"趁亮粒重新溶解前，让药液通过滤布。", "Pass the draught through cloth before the bright particles redissolve.", L"光る粒が再び溶ける前に薬を布へ通す。" }
		,{ "Skim and seal the oil crown", L"撇去油冠并封瓶", "Skim and seal the oil crown", L"油膜をすくって封栓する" }
		,{ "Remove the floating oil, then cork the bottle while it is calm.", L"除去浮油，再趁药液平静时塞紧瓶口。", "Remove the floating oil, then cork the bottle while it is calm.", L"浮いた油を除き、薬が静かなうちに栓をする。" }
		,{ "Broad leaf fibres", L"宽阔叶脉", "Broad leaf fibres", L"太い葉脈" }
		,{ "Pearl gel beads", L"珍珠状胶珠", "Pearl gel beads", L"真珠状のゲル粒" }
		,{ "Mortar rim ringing", L"研钵边缘清响", "Mortar rim ringing", L"乳鉢の縁が鳴る" }
		,{ "The leaf veins remain broad enough to knot around the pestle unless ground fine.", L"叶脉仍宽得足以缠住杵，必须细磨。", "The leaf veins remain broad enough to knot around the pestle unless ground fine.", L"葉脈はまだ乳棒に絡むほど太い。細かく挽く必要がある。" }
		,{ "Pale gel beads are intact; crushing them would release everything too early.", L"浅色胶珠仍完整；压碎会让药性过早释放。", "Pale gel beads are intact; crushing them would release everything too early.", L"淡いゲル粒は無傷だ。潰すと全てが早く出すぎる。" }
		,{ "The mortar has begun to ring cleanly. The extract is ready to rest, not take another turn.", L"研钵已经发出清亮回响；药液该静置了，不该再转一圈。", "The mortar has begun to ring cleanly. The extract is ready to rest, not take another turn.", L"乳鉢が澄んだ音を立てた。抽出液はもう回さず休ませる段階だ。" }
		,{ "White foam climbing", L"白色泡沫上升", "White foam climbing", L"白い泡が上昇" }
		,{ "Amber ring holding", L"琥珀色环保持", "Amber ring holding", L"琥珀の輪を維持" }
		,{ "Blue steam knocking", L"蓝色蒸汽顶盖", "Blue steam knocking", L"青い蒸気が蓋を叩く" }
		,{ "The white foam is rising toward the rim; more heat will spill the recovery extract.", L"白泡正逼近锅沿；继续加热会溢出恢复药液。", "The white foam is rising toward the rim; more heat will spill the recovery extract.", L"白い泡が縁へ上がっている。さらに熱すれば回復成分がこぼれる。" }
		,{ "An amber ring circles the pot and keeps the heavier extract suspended.", L"琥珀色环绕着锅旋转，使较重药液保持悬浮。", "An amber ring circles the pot and keeps the heavier extract suspended.", L"琥珀の輪が釜を巡り、重い抽出液を浮かせている。" }
		,{ "Blue vapour taps the lid; pressure is carrying the volatile fraction upward.", L"蓝雾敲击锅盖；压力正把挥发成分推向上方。", "Blue vapour taps the lid; pressure is carrying the volatile fraction upward.", L"青い蒸気が蓋を叩く。圧力が揮発成分を上へ運んでいる。" }
		,{ "Clear layer settled low", L"清液沉在下层", "Clear layer settled low", L"澄んだ層が下へ沈殿" }
		,{ "Silver motes drifting", L"银色微粒漂浮", "Silver motes drifting", L"銀の微粒が漂う" }
		,{ "Oil crown floating", L"油冠浮在上层", "Oil crown floating", L"油膜が上に浮く" }
		,{ "The useful clear layer has settled below a cloudy cap and can be drawn from the low tap.", L"有效清液已经沉到浑浊顶层下方，可从低位龙头抽取。", "The useful clear layer has settled below a cloudy cap and can be drawn from the low tap.", L"有効な澄明層が濁りの下に沈み、低い栓から抜ける。" }
		,{ "Silver motes are still drifting; cloth can catch them before they sour the dose.", L"银色微粒仍在漂浮；滤布能在它们败坏药剂前截住。", "Silver motes are still drifting; cloth can catch them before they sour the dose.", L"銀の微粒はまだ漂っている。薬を損なう前に布で捕らえられる。" }
		,{ "A thin oil crown floats on top and will turn bitter if it enters the bottle.", L"薄薄的油冠浮在上层；装进瓶里会使药剂发苦。", "A thin oil crown floats on top and will turn bitter if it enters the bottle.", L"薄い油膜が上に浮き、瓶へ入ると薬が苦くなる。" }
		,{ "Reagents committed. Read the mortar signal and choose one preparation; the ninety-second workshop clock is live.", L"材料已投入。读取研钵信号并选择一种处理方式；90 秒工坊计时已经开始。", "Reagents committed. Read the mortar signal and choose one preparation; the ninety-second workshop clock is live.", L"試薬を投入した。乳鉢のサインを読み処理を選ぶ。90秒の工房時計が動き出した。" }
		,{ "The preparation holds. Carry the live batch to the cauldron and read the heat signal.", L"预处理保持稳定。把活性药液带到坩埚并观察火候信号。", "The preparation holds. Carry the live batch to the cauldron and read the heat signal.", L"下処理は安定した。生きた仕込みを大釜へ運び、熱のサインを読む。" }
		,{ "The heat settles cleanly. Carry the live batch to the clarification rack.", L"火候稳定下来。把活性药液带到澄清架。", "The heat settles cleanly. Carry the live batch to the clarification rack.", L"火加減はきれいに落ち着いた。生きた仕込みを清澄棚へ運ぶ。" }
		,{ "The preparation clouds, but the batch remains usable. Carry it to the cauldron; later choices still matter.", L"预处理变浑，但这锅仍可使用。把它带到坩埚；后续选择仍然重要。", "The preparation clouds, but the batch remains usable. Carry it to the cauldron; later choices still matter.", L"下処理は濁ったが仕込みは使える。大釜へ運ぶ。後の選択もまだ重要だ。" }
		,{ "The extract loses clarity, but the final separation can still rescue a standard dose.", L"药液失去了一些澄澈度，但最后分离仍能救回标准剂量。", "The extract loses clarity, but the final separation can still rescue a standard dose.", L"抽出液は透明度を失ったが、最後の分離で標準薬を救える。" }
		,{ "Clear draught bottled: three observations, three deliberate answers, and no committee meeting.", L"澄澈药剂封瓶：三次观察、三次明确处理，而且没开一次会。", "Clear draught bottled: three observations, three deliberate answers, and no committee meeting.", L"澄明薬を瓶詰め。三回観察し、三回答え、会議は一度もなし。" }
		,{ "Clear draught bottled. Alchemy rank 2 caught one bad step before it became a permanent flavour.", L"澄澈药剂封瓶。炼金等级 2 在错误变成永久风味前救回了一步。", "Clear draught bottled. Alchemy rank 2 caught one bad step before it became a permanent flavour.", L"澄明薬を瓶詰め。錬金ランク2が失敗を永久風味になる前に一度救った。" }
		,{ "Clear draught bottled: three observations, three deliberate answers, and no committee meeting. Moonleaf now keeps one labelled bottle on the public shelf; Greenfall market standing +1.", L"澄澈药剂封瓶：三次观察、三次明确处理，而且没开一次会。月叶药房现在把一瓶带标签的成品摆上公开货架；绿落镇市场声望 +1。", "Clear draught bottled: three observations, three deliberate answers, and no committee meeting. Moonleaf now keeps one labelled bottle on the public shelf; Greenfall market standing +1.", L"澄明薬を瓶詰め。三回観察し、三回答え、会議は一度もなし。月葉薬房はラベル付きの一本を公開棚へ置いた。市場評判+1。" }
		,{ "Clear draught bottled. Alchemy rank 2 caught one bad step before it became a permanent flavour. Moonleaf now keeps one labelled bottle on the public shelf; Greenfall market standing +1.", L"澄澈药剂封瓶。炼金等级 2 在错误变成永久风味前救回了一步。月叶药房现在把一瓶带标签的成品摆上公开货架；绿落镇市场声望 +1。", "Clear draught bottled. Alchemy rank 2 caught one bad step before it became a permanent flavour. Moonleaf now keeps one labelled bottle on the public shelf; Greenfall market standing +1.", L"澄明薬を瓶詰め。錬金ランク2が失敗を一度救った。月葉薬房はラベル付きの一本を公開棚へ置いた。市場評判+1。" }
		,{ "Standard tonic bottled. Two sound decisions kept the batch stable; the label politely ignores the third.", L"标准药剂封瓶。两次正确处理保住了稳定性；标签礼貌地忽略第三次。", "Standard tonic bottled. Two sound decisions kept the batch stable; the label politely ignores the third.", L"標準薬を瓶詰め。二つの正しい判断で安定した。ラベルは三つ目を丁寧に無視する。" }
		,{ "Murky draught bottled. It still heals, but twelve stamina will be collected as tuition.", L"浑浊药剂封瓶。它仍能治疗，但会收取 12 点耐力作为学费。", "Murky draught bottled. It still heals, but twelve stamina will be collected as tuition.", L"濁り薬を瓶詰め。治療はするが、授業料としてスタミナ12を徴収する。" }
		,{ "The unattended batch settled into a murky draught. It still heals, but charges twelve stamina for administrative neglect.", L"无人照看的药液沉成了浑浊药剂。它仍能治疗，但会因行政怠慢收取 12 点耐力。", "The unattended batch settled into a murky draught. It still heals, but charges twelve stamina for administrative neglect.", L"放置された仕込みは濁り薬になった。治療はするが、管理怠慢料としてスタミナ12を取る。" }
		,{ "Clear draught bottled. Moonleaf now keeps one labelled bottle on the public shelf.", L"澄澈药剂已封瓶。月叶药房现在把一瓶带标签的成品摆上公开货架。", "Clear draught bottled. Moonleaf now keeps one labelled bottle on the public shelf.", L"澄明薬を瓶詰め。月葉薬房はラベル付きの一本を公開棚へ置いた。" }
		,{ "The saved workshop timer had expired; the batch returned as a usable murky draught.", L"恢复记录时工坊计时已经结束；这锅药液结成了一瓶仍可使用的浑浊药剂。", "The saved workshop timer had expired; the batch returned as a usable murky draught.", L"保存された工房時計はすでに切れていた。仕込みは使用可能な濁り薬になって戻った。" }
		,{ "The mortar cannot accept another live batch yet.", L"研钵目前不能再接收一锅活性药液。", "The mortar cannot accept another live batch yet.", L"乳鉢はまだ次の生きた仕込みを受け入れられない。" }
		,{ "No live manual batch is waiting. Begin at the mortar.", L"当前没有等待处理的手作批次；请从研钵开始。", "No live manual batch is waiting. Begin at the mortar.", L"待機中の手作業仕込みはない。乳鉢から始める。" }
		,{ "The live batch is at the cauldron, not this station.", L"活性药液在坩埚，不在这个工位。", "The live batch is at the cauldron, not this station.", L"生きた仕込みはこの台ではなく大釜にある。" }
		,{ "The live batch is at the clarification rack, not this station.", L"活性药液在澄清架，不在这个工位。", "The live batch is at the clarification rack, not this station.", L"生きた仕込みはこの台ではなく清澄棚にある。" }
		,{ "The live batch is still at the mortar.", L"活性药液仍在研钵处。", "The live batch is still at the mortar.", L"生きた仕込みはまだ乳鉢にある。" }
		,{ "Completed a clear three-station Moonleaf draught by reading workshop signals", L"读懂工坊信号并完成三工位月叶澄澈药剂", "Completed a clear three-station Moonleaf draught by reading workshop signals", L"工房のサインを読み三工程の月葉澄明薬を完成" }
		,{ "Recovered a stable Moonleaf tonic from a manual workshop batch", L"从手作工坊批次中完成一瓶稳定月叶药剂", "Recovered a stable Moonleaf tonic from a manual workshop batch", L"手作業の工房仕込みから安定した月葉薬を完成" }
		,{ "Learned from a usable but costly Moonleaf workshop mistake", L"从仍可使用但代价不小的月叶工坊失误中学到经验", "Learned from a usable but costly Moonleaf workshop mistake", L"使用はできるが代償のある月葉工房の失敗から学習" }
		,{ "Moonleaf Clear Draught", L"月叶澄澈药剂", "MOONLEAF CLEAR DRAUGHT", L"月葉の澄明薬" }
		,{ "Moonleaf Murky Draught", L"月叶浑浊药剂", "MOONLEAF MURKY DRAUGHT", L"月葉の濁り薬" }
		,{ "A deliberately clarified workshop dose. Restores 50 health and 45 stamina when used.", L"经过认真澄清的工坊药剂。使用时恢复 50 生命和 45 耐力。", "A deliberately clarified workshop dose. Restores 50 health and 45 stamina when used.", L"意図して清澄した工房薬。使用時に体力50、スタミナ45を回復。" }
		,{ "A recoverable workshop mistake. Restores 18 health, then charges 12 current stamina as tuition.", L"尚可挽救的工坊失误品。恢复 18 生命，随后收取当前 12 耐力作为学费。", "A recoverable workshop mistake. Restores 18 health, then charges 12 current stamina as tuition.", L"救済可能な工房の失敗作。体力18を回復し、授業料として現在スタミナ12を取る。" }
		,{ "Clear / Hand-finished", L"澄澈 / 手工精制", "CLEAR / HAND-FINISHED", L"澄明 / 手仕上げ" }
		,{ "Murky / Usable", L"浑浊 / 可用", "MURKY / USABLE", L"濁り / 使用可能" }
		,{ "Clear draught used: deliberate workshop care restores health and stamina.", L"已使用澄澈药剂：细致工序恢复了生命和耐力。", "Clear draught used: deliberate workshop care restores health and stamina.", L"澄明薬を使用。丁寧な工房作業が体力とスタミナを回復した。" }
		,{ "Murky draught used: wounds ease; twelve stamina is collected as tuition.", L"已使用浑浊药剂：伤势缓解；12 点耐力作为学费被收走。", "Murky draught used: wounds ease; twelve stamina is collected as tuition.", L"濁り薬を使用。傷は和らぎ、授業料としてスタミナ12を徴収された。" }
		,{ "Work the Live Alchemy Batch", L"操作活性炼金批次", "Work the Live Alchemy Batch", L"生きた錬金仕込みを扱う" }
		,{ "Press E to operate the workshop", L"按 E 操作工坊", "PRESS E TO OPERATE THE WORKSHOP", L"Eで工房を操作" }
		,{ "Commit one herb and one slime gel, then work one live batch across all three stations.", L"投入一份药草和一份史莱姆胶，再让同一锅活性药液完成三个工位。", "Commit one herb and one slime gel, then work one live batch across all three stations.", L"野草薬とスライムゲルを一つずつ投入し、一つの生きた仕込みを三工程で扱う。" }
		,{ "Settlement Industry - Moonleaf Manual Mortar", L"聚落产业——月叶手作研钵", "Settlement Industry - Moonleaf Manual Mortar", L"集落産業――月葉の手作業乳鉢" }
		,{ "Settlement Industry - Moonleaf Manual Cauldron", L"聚落产业——月叶手作坩埚", "Settlement Industry - Moonleaf Manual Cauldron", L"集落産業――月葉の手作業大釜" }
		,{ "Settlement Industry - Moonleaf Manual Clarification Rack", L"聚落产业——月叶手作澄清架", "Settlement Industry - Moonleaf Manual Clarification Rack", L"集落産業――月葉の手作業清澄棚" }
		,{ "Ironford Forge-Cant License", L"铁炉城铁炉暗语许可证", "IRONFORD FORGE-CANT LICENSE", L"鉄炉城の鍛冶隠語許可証" }
		,{ "Ironford Provisional Work Chit", L"铁炉城临时工票", "IRONFORD PROVISIONAL WORK CHIT", L"鉄炉城の仮作業票" }
		,{ "Furnace-Feed Auditor Tag", L"炉料审计员挂牌", "FURNACE-FEED AUDITOR TAG", L"炉餌監査官の名札" }
		,{ "Three work marks, correctly read and legally hammered. The reverse forbids feeding auditors to furnaces, which feels oddly specific.", L"三枚工作印记均被正确识读，并依法敲章。背面特别禁止把审计员喂给熔炉——规定具体得令人不安。", "Three work marks, correctly read and legally hammered. The reverse forbids feeding auditors to furnaces, which feels oddly specific.", L"三つの作業印を正しく読み、合法的に打刻した許可証。裏面には監査官を炉へ与えるなと妙に具体的に書かれている。" }
		,{ "One doubtful translation permits supervised lifting, supervised sweating, and absolutely no independent interpretation of bells.", L"一处可疑翻译允许你在监督下搬运、在监督下流汗，并绝对禁止独立解释任何铃声。", "One doubtful translation permits supervised lifting, supervised sweating, and absolutely no independent interpretation of bells.", L"疑わしい訳が一つあるため、監督下での運搬と発汗だけ許可され、鐘の独自解釈は厳禁。" }
		,{ "Two bad readings registered you as the official inspector of things fed to the furnace. Ironford insists this is a real job until you pay the correction fee.", L"两处误读让你被登记成熔炉投料物的官方检查员。铁炉城坚持这是真实职业——至少在你付改正费以前。", "Two bad readings registered you as the official inspector of things fed to the furnace. Ironford insists this is a real job until you pay the correction fee.", L"二つの誤読で炉へ与える物の公式監査官に登録された。訂正料を払うまで鉄炉城は実在する職だと言い張る。" }
		,{ "Registered from physical work marks at Ironford Skyforge", L"根据铁炉城天炉周围的实体工作印记登记", "Registered from physical work marks at Ironford Skyforge", L"鉄炉城スカイフォージの実作業印から登録" }
		,{ "Review the Copied Forge-Cant Context", L"查看已抄录的铁炉暗语语境", "REVIEW THE COPIED FORGE-CANT CONTEXT", L"記録済みの鍛冶隠語文脈を確認" }
		,{ "Observe the Forge-Cant Work Context", L"观察铁炉暗语的工作语境", "OBSERVE THE FORGE-CANT WORK CONTEXT", L"鍛冶隠語の作業文脈を観察" }
		,{ "Press E to copy physical evidence into the field notebook", L"按 E 将实体证据抄入实地笔记", "PRESS E TO COPY PHYSICAL EVIDENCE INTO THE FIELD NOTEBOOK", L"Eで実物証拠を現場ノートへ記録" }
		,{ "Ironford ignores unsigned beginners: resolve your first trouble or reach level 2.", L"铁炉城不理会没有签字的新手：先解决第一个麻烦，或升到 2 级。", "Ironford ignores unsigned beginners: resolve your first trouble or reach level 2.", L"鉄炉城は署名のない初心者を相手にしない。最初の問題を解決するかレベル2へ。" }
		,{ "This work context is already copied; inspecting it never consumes or resets evidence.", L"这处工作语境已经抄录；再次观察不会消耗或重置证据。", "This work context is already copied; inspecting it never consumes or resets evidence.", L"この作業文脈は記録済み。再観察しても証拠は消費も初期化もされない。" }
		,{ "Read the supported tools and worker response, not the mark in isolation.", L"要读懂支撑工具与工人的回应，不能只看孤零零的印记。", "Read the supported tools and worker response, not the mark in isolation.", L"印だけを孤立して見ず、支える道具と職人の反応を読め。" }
		,{ "Open the Forge-Cant Registry", L"打开铁炉暗语登记簿", "OPEN THE FORGE-CANT REGISTRY", L"鍛冶隠語台帳を開く" }
		,{ "Your filed Ironford identity can be reviewed or corrected here.", L"你在铁炉城登记的身份可在此查看或改正。", "Your filed Ironford identity can be reviewed or corrected here.", L"鉄炉城に登録された身分をここで確認、訂正できる。" }
		,{ "Three physical contexts copied. Commit the hammer, scale, and stop-bell meanings.", L"三处实体语境已抄录。依次提交锤印、秤印和停锤铃印的含义。", "Three physical contexts copied. Commit the hammer, scale, and stop-bell meanings.", L"三つの実物文脈を記録した。槌印、秤印、停止鐘印の意味を提出せよ。" }
		,{ "Ironford Forge Cant Context - Hammer Mark - observe striking work", L"铁炉城暗语语境——锤印——观察敲击作业", "Ironford Forge Cant Context - Hammer Mark - observe striking work", L"鉄炉城の隠語文脈――槌印――打撃作業を観察" }
		,{ "Ironford Forge Cant Context - Scale Mark - observe declared weight", L"铁炉城暗语语境——秤印——观察重量申报", "Ironford Forge Cant Context - Scale Mark - observe declared weight", L"鉄炉城の隠語文脈――秤印――重量申告を観察" }
		,{ "Ironford Forge Cant Context - Bell Mark - observe stop-hammer safety", L"铁炉城暗语语境——铃印——观察停锤安全规程", "Ironford Forge Cant Context - Bell Mark - observe stop-hammer safety", L"鉄炉城の隠語文脈――鐘印――停止安全手順を観察" }
		,{ "Resolve your first otherworld problem or reach level 2 before Ironford lets you sign industrial language paperwork.", L"先解决第一个异世界麻烦，或升到 2 级，铁炉城才允许你签工业语言文件。", "Resolve your first otherworld problem or reach level 2 before Ironford lets you sign industrial language paperwork.", L"最初の異世界問題を解決するかレベル2になれば、鉄炉城で産業言語書類へ署名できる。" }
		,{ "Inspect the hammer floor, cargo scale, and stop-bell around Skyforge before committing any translation.", L"提交翻译前，先检查天炉周围的敲击工位、货秤和停锤铃。", "Inspect the hammer floor, cargo scale, and stop-bell around Skyforge before committing any translation.", L"訳を提出する前に、スカイフォージ周辺の打撃場、荷秤、停止鐘を調べる。" }
		,{ "Commit one meaning for the displayed mark. Ironford files answers before discussing them.", L"为当前印记提交一个含义。铁炉城的办事员会先归档，再讨论。", "Commit one meaning for the displayed mark. Ironford files answers before discussing them.", L"表示された印へ意味を一つ提出する。鉄炉城は相談より先に回答を綴じる。" }
		,{ "Your three readings are accepted. Skyforge work crews now treat you as literate cargo.", L"三处识读均获接受。天炉工班现在把你当成识字货物对待。", "Your three readings are accepted. Skyforge work crews now treat you as literate cargo.", L"三つの読みが受理された。スカイフォージの班は君を読み書きできる荷物として扱う。" }
		,{ "One reading failed. You may work under supervision or pay 2 gold to correct the registry.", L"一处识读错误。你可以在监督下工作，或支付 2 金币改正登记。", "One reading failed. You may work under supervision or pay 2 gold to correct the registry.", L"一つ誤読した。監督下で働くか、2ゴールドで台帳を訂正できる。" }
		,{ "Two readings failed. The registry now employs you as Furnace-Feed Auditor until corrected for 4 gold.", L"两处识读错误。登记簿现已聘你为炉料审计员，支付 4 金币改正前一直有效。", "Two readings failed. The registry now employs you as Furnace-Feed Auditor until corrected for 4 gold.", L"二つ誤読した。4ゴールドで訂正するまで台帳は君を炉餌監査官として雇用する。" }
		,{ "Hammer mark copied: begin work, answer a blow, and acknowledge the finished strike.", L"锤印已抄录：开始劳动、回应锤声，并确认敲击成品。", "Hammer mark copied: begin work, answer a blow, and acknowledge the finished strike.", L"槌印を記録：作業開始、打撃への応答、打ち終えた品の確認。" }
		,{ "Scale mark copied: measured weight becomes a public declaration, not a claim of ownership.", L"秤印已抄录：测得的重量会成为公开申报，并不代表所有权。", "Scale mark copied: measured weight becomes a public declaration, not a claim of ownership.", L"秤印を記録：測定重量は公開申告となり、所有権の主張ではない。" }
		,{ "Stop-bell mark copied: release tools, halt motion, and yield the floor to danger.", L"停锤铃印已抄录：放下工具、停止运动，并让出危险区。", "Stop-bell mark copied: release tools, halt motion, and yield the floor to danger.", L"停止鐘印を記録：道具を放し、動きを止め、危険区画を譲る。" }
		,{ "That object carries no registered Ironford work mark.", L"这个物体上没有已登记的铁炉城工作印记。", "That object carries no registered Ironford work mark.", L"その物体には登録済みの鉄炉城作業印がない。" }
		,{ "The clerk refuses an interpretation that is not printed on the form.", L"办事员拒绝接受表格上没有印好的解释。", "The clerk refuses an interpretation that is not printed on the form.", L"係員は用紙に印刷されていない解釈を受け付けない。" }
		,{ "The clerk stamps the reading without looking impressed. One mark is legally understood.", L"办事员面无表情地盖章。一枚印记在法律意义上被你读懂了。", "The clerk stamps the reading without looking impressed. One mark is legally understood.", L"係員は感心もせず押印する。印を一つ法的に理解した。" }
		,{ "The clerk stamps the reading before correcting your pronunciation. This is legally concerning.", L"办事员先盖章，再纠正你的发音。这在法律上令人担忧。", "The clerk stamps the reading before correcting your pronunciation. This is legally concerning.", L"係員は押印してから発音を直した。法的にかなり不安である。" }
		,{ "All three readings hold. Ironford issues a Forge-Cant License: forge standing +2 and carry capacity +4 kg.", L"三处识读全部成立。铁炉城颁发暗语许可证：铁炉声望 +2，负重上限 +4 千克。", "All three readings hold. Ironford issues a Forge-Cant License: forge standing +2 and carry capacity +4 kg.", L"三つの読みが成立。鉄炉城が鍛冶隠語許可証を発行：鉄炉評価+2、運搬上限+4kg。" }
		,{ "One reading failed. Ironford issues a Provisional Work Chit; supervised lifting is permitted, independent bell interpretation is not.", L"一处识读失败。铁炉城颁发临时工票：允许在监督下搬运，不允许独立解释铃声。", "One reading failed. Ironford issues a Provisional Work Chit; supervised lifting is permitted, independent bell interpretation is not.", L"一つ誤読。鉄炉城は仮作業票を発行。監督下の運搬は可、鐘の独自解釈は不可。" }
		,{ "The registry confidently files you as Furnace-Feed Auditor. Forge standing -1; apparently the title is real until corrected.", L"登记簿自信地把你归档为炉料审计员。铁炉声望 -1；显然改正前这真是你的职业。", "The registry confidently files you as Furnace-Feed Auditor. Forge standing -1; apparently the title is real until corrected.", L"台帳は自信満々に君を炉餌監査官として綴じた。鉄炉評価-1。訂正までは本当に職業らしい。" }
		,{ "The registry is already correct; Ironford declines to charge you twice.", L"登记已经正确；铁炉城难得拒绝向你收第二次钱。", "The registry is already correct; Ironford declines to charge you twice.", L"台帳は既に正しい。鉄炉城は珍しく二重請求を断った。" }
		,{ "No completed forge-cant registration exists to correct.", L"目前没有已经完成、可供改正的铁炉暗语登记。", "No completed forge-cant registration exists to correct.", L"訂正できる完了済み鍛冶隠語登録がない。" }
		,{ "The corrected registry has already consumed its one allowed amendment.", L"这份登记已经用掉唯一一次允许的改正机会。", "The corrected registry has already consumed its one allowed amendment.", L"この台帳は許された一度の訂正を既に使った。" }
		,{ "Registry corrected under witness. The old mistake remains in the margin; Forge-Cant License granted, standing +1, carry capacity +4 kg.", L"登记已在见证下改正。旧错误留在页边；获得铁炉暗语许可证，声望 +1，负重上限 +4 千克。", "Registry corrected under witness. The old mistake remains in the margin; Forge-Cant License granted, standing +1, carry capacity +4 kg.", L"立会いの下で台帳を訂正。旧誤りは余白に残る。鍛冶隠語許可、評価+1、運搬上限+4kg。" }
		,{ "Committed an Ironford forge-cant interpretation from physical work evidence", L"根据实体工作证据提交了一套铁炉城暗语解释", "Committed an Ironford forge-cant interpretation from physical work evidence", L"実作業証拠から鉄炉城の鍛冶隠語解釈を提出" }
		,{ "One doubtful reading remains on the provisional work chit.", L"临时工票上仍留有一处可疑识读。", "One doubtful reading remains on the provisional work chit.", L"仮作業票には疑わしい読みが一つ残る。" }
		,{ "The registry confidently lists you as Furnace-Feed Auditor.", L"登记簿自信地将你列为炉料审计员。", "The registry confidently lists you as Furnace-Feed Auditor.", L"台帳は自信満々に君を炉餌監査官と記載している。" }
		,{ "Registry corrected under witness; the old Furnace-Feed title survives only in the margin.", L"登记已在见证下改正；旧炉料审计员头衔只活在页边。", "Registry corrected under witness; the old Furnace-Feed title survives only in the margin.", L"立会いの下で訂正。旧炉餌監査官の肩書は余白だけに生き残る。" }
		,{ "The clerk keeps the wrong title on file: you need 2 gold for a witnessed correction.", L"办事员继续保留错误头衔：你需要 2 金币进行见证改正。", "The clerk keeps the wrong title on file: you need 2 gold for a witnessed correction.", L"係員は誤った肩書を残す。立会い訂正には2ゴールド必要。" }
		,{ "The clerk keeps the wrong title on file: you need 4 gold for a witnessed correction.", L"办事员继续保留错误头衔：你需要 4 金币进行见证改正。", "The clerk keeps the wrong title on file: you need 4 gold for a witnessed correction.", L"係員は誤った肩書を残す。立会い訂正には4ゴールド必要。" }
		,{ "Provisional identity | no carry permit | correction 2 gold", L"临时身份｜无负重许可｜改正费 2 金币", "PROVISIONAL IDENTITY | NO CARRY PERMIT | CORRECTION 2 GOLD", L"仮身分｜運搬許可なし｜訂正2ゴールド" }
		,{ "Forge standing -1 | Furnace-Feed Auditor | correction 4 gold", L"铁炉声望 -1｜炉料审计员｜改正费 4 金币", "FORGE STANDING -1 | FURNACE-FEED AUDITOR | CORRECTION 4 GOLD", L"鉄炉評価-1｜炉餌監査官｜訂正4ゴールド" }
		,{ "Forge standing 1 | Carry capacity +4 kg | permanent forge-cant license", L"铁炉声望 1｜负重上限 +4 千克｜永久铁炉暗语许可", "FORGE STANDING 1 | CARRY CAPACITY +4 KG | PERMANENT FORGE-CANT LICENSE", L"鉄炉評価1｜運搬上限+4kg｜永久鍛冶隠語許可" }
		,{ "Forge standing 2 | Carry capacity +4 kg | permanent forge-cant license", L"铁炉声望 2｜负重上限 +4 千克｜永久铁炉暗语许可", "FORGE STANDING 2 | CARRY CAPACITY +4 KG | PERMANENT FORGE-CANT LICENSE", L"鉄炉評価2｜運搬上限+4kg｜永久鍛冶隠語許可" }
		,{ "Echo-Iron Trail Pick", L"回声铁开路镐", "ECHO-IRON TRAIL PICK", L"響鉄の開路ツルハシ" }
		,{ "Echo-Iron Load Frame", L"回声铁负重架", "ECHO-IRON LOAD FRAME", L"響鉄の運搬背架" }
		,{ "Old Ruins Resonant Ore", L"旧遗迹共鸣矿", "OLD RUINS RESONANT ORE", L"旧遺跡の共鳴鉱" }
		,{ "A mining pick balanced for monsters that mistake prospectors for soft targets. The ore still hums whenever a wall looks load-bearing.", L"一把专治“矿工很好欺”这种怪物误判的均衡矿镐。遇到承重墙时，共鸣矿仍会很有责任心地哼起来。", "A mining pick balanced for monsters that mistake prospectors for soft targets. The ore still hums whenever a wall looks load-bearing.", L"採掘者を軟い標的と勘違いする怪物用に調整されたツルハシ。荷重壁の近くでは鉱がまだ唄る。" }
		,{ "A riveted back frame that turns four dangerous chunks of ruin into eight extra kilograms of regrettable optimism.", L"用铆钉连成的背架，把四块危险遗迹矿转换成额外八千克“带多了才后悔”的乐观。", "A riveted back frame that turns four dangerous chunks of ruin into eight extra kilograms of regrettable optimism.", L"危険な遺跡鉱4個を8kg分の後悔する楽観に変えるリベット背架。" }
		,{ "A secured echo-iron seam fragment. It hums near weak masonry and particularly confident accountants.", L"已封存的回声铁矿脉碎片。靠近脆弱砖墙和过度自信的会计时，它都会发出低鸣。", "A secured echo-iron seam fragment. It hums near weak masonry and particularly confident accountants.", L"回収済みの響鉄鉱脈片。弱い石積みと自信過剰な会計係の近くで唄る。" }
		,{ "Secured from the Old Ruins east mining gallery", L"从旧遗迹东侧矿廊封存取得", "SECURED FROM THE OLD RUINS EAST MINING GALLERY", L"旧遺跡東側鉱廊から回収" }
		,{ "Old Ruins Ringing Vein - careful cuts follow its forked song", L"旧遗迹铃鸣脉——仔细凿击会追随分叉鸣响", "Old Ruins Ringing Vein - careful cuts follow its forked song", L"旧遺跡の鳴響脈―慎重な採掘は分岐する音を追う" }
		,{ "Old Ruins Dense Heart - overstrikes free the thick core", L"旧遗迹密实核——大力砸击可取出厚重矿核", "Old Ruins Dense Heart - overstrikes free the thick core", L"旧遺跡の密度核―強打で厚い核を外す" }
		,{ "Old Ruins Load-Bearing Seam - brace before separating the pillar", L"旧遗迹承重脉——分离矿柱前先做支撑", "Old Ruins Load-Bearing Seam - brace before separating the pillar", L"旧遺跡の荷重脈―鉱柱分離前に支柱を置く" }
		,{ "Assess the Resonant Seam", L"评估共鸣矿脉", "ASSESS THE RESONANT SEAM", L"共鳴鉱脈を評価" }
		,{ "Press E to compare yield, shared collapse pressure, bracing cost, and withdrawal.", L"按 E 比较产量、共用塌方压力、支撑成本与撤离。", "PRESS E TO COMPARE YIELD, SHARED COLLAPSE PRESSURE, BRACING COST, AND WITHDRAWAL.", L"Eで産出、共有落盤圧、支柱費用、退出を比較。" }
		,{ "Forge the Secured Resonant Haul", L"锻造已封存的共鸣矿", "FORGE THE SECURED RESONANT HAUL", L"回収済み共鳴鉱を鍛造" }
		,{ "Press E to compare the two permanent echo-iron equipment branches.", L"按 E 比较两条永久回声铁装备分支。", "PRESS E TO COMPARE THE TWO PERMANENT ECHO-IRON EQUIPMENT BRANCHES.", L"Eで2つの永続響鉄装備分岐を比較。" }
		,{ "Open the Old Ruins route, resolve a first otherworld problem, or reach level 2 before entering the mining gallery.", L"先打开旧遗迹路线、解决第一个异世界麻烦，或成长到 2 级，才能进入矿廊。", "Open the Old Ruins route, resolve a first otherworld problem, or reach level 2 before entering the mining gallery.", L"旧遺跡路を開き、最初の異世界問題を解決するかレベル2になってから鉱廊へ。" }
		,{ "Choose yield, shared instability, or a material-backed brace. You may secure the haul before greed reaches five.", L"在产量、共用失稳与材料支撑之间选择。贪心到 5 以前可以封存收获。", "Choose yield, shared instability, or a material-backed brace. You may secure the haul before greed reaches five.", L"産出、共有不安定、素材支柱から選ぶ。欲が5に達する前に回収可能。" }
		,{ "This face is already cut. Walk to another seam or secure the current haul.", L"这处岩面已经凿过。走向另一处矿脉，或封存当前收获。", "This face is already cut. Walk to another seam or secure the current haul.", L"この岩面は採掘済み。別の鉱脈へ行くか現在の収穫を回収。" }
		,{ "Secure at least four resonant ore and close the gallery before using the Ironford hammer.", L"至少封存 4 块共鸣矿并关闭矿廊，才能使用铁炉城的锤台。", "Secure at least four resonant ore and close the gallery before using the Ironford hammer.", L"共鳴鉱4個以上を回収し鉱廊を閉じてから鉄炉城の槌を使う。" }
		,{ "Commit four secured ore to one permanent equipment branch. The other design remains a new-save choice.", L"把 4 块封存矿投入一条永久装备分支。另一份设计留给新存档选择。", "Commit four secured ore to one permanent equipment branch. The other design remains a new-save choice.", L"回収鉱4個を1つの永続装備分岐に投入。もう1つは新規セーブの選択。" }
		,{ "One monster material is required for the flexible brace.", L"柔性支撑需要 1 份怪物材料。", "One monster material is required for the flexible brace.", L"柔軟支柱には怪物素材1個が必要。" }
		,{ "Cut at least one seam before securing the haul.", L"至少凿开一处矿脉后才能封存收获。", "Cut at least one seam before securing the haul.", L"鉱脈を1か所以上切り出してから回収。" }
		,{ "The echo-iron trail pick is finished. Equip it for a real melee damage increase.", L"回声铁开路镐已完成。装备后会真实提高近战伤害。", "The echo-iron trail pick is finished. Equip it for a real melee damage increase.", L"響鉄の開路ツルハシ完成。装備すると近接ダメージが実際に上がる。" }
		,{ "The echo-iron load frame is finished. Equip it for +8 kg real carry capacity.", L"回声铁负重架已完成。装备后真实负重上限 +8 千克。", "The echo-iron load frame is finished. Equip it for +8 kg real carry capacity.", L"響鉄の運搬背架完成。装備すると実運搬上限+8kg。" }
	};

	std::string WideToUtf8(const wchar_t* text) {
		if (!text || !*text) return {};
		const int byteCount = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
		if (byteCount <= 1) return {};
		std::string result(static_cast<size_t>(byteCount), '\0');
		WideCharToMultiByte(CP_UTF8, 0, text, -1, result.data(), byteCount, nullptr, nullptr);
		result.resize(static_cast<size_t>(byteCount - 1));
		return result;
	}

	const GameUiLocalizedEntry* FindEntry(GameUiTextId id) {
		const size_t index = static_cast<size_t>(id);
		return index < kCatalog.size() ? &kCatalog[index] : nullptr;
	}

	std::string ResolveEntry(const GameUiLocalizedEntry& entry, GameUiLanguage language) {
		if (language == GameUiLanguage::English) {
			return entry.english ? entry.english : "";
		}
		return WideToUtf8(language == GameUiLanguage::Japanese ? entry.japanese : entry.chinese);
	}

	bool EqualAsciiIgnoringCase(const std::string& left, const char* right) {
		if (!right) return false;
		const size_t rightLength = std::char_traits<char>::length(right);
		if (left.size() != rightLength) return false;
		for (size_t index = 0; index < left.size(); ++index) {
			const unsigned char leftValue = static_cast<unsigned char>(left[index]);
			const unsigned char rightValue = static_cast<unsigned char>(right[index]);
			const unsigned char foldedLeft = leftValue >= 'a' && leftValue <= 'z'
				? static_cast<unsigned char>(leftValue - 'a' + 'A') : leftValue;
			const unsigned char foldedRight = rightValue >= 'a' && rightValue <= 'z'
				? static_cast<unsigned char>(rightValue - 'a' + 'A') : rightValue;
			if (foldedLeft != foldedRight) return false;
		}
		return true;
	}

	std::string TryLocalizeGuildMemberName(const std::string& stableEnglishText, GameUiLanguage language) {
		if (language == GameUiLanguage::English) return {};
		const size_t separator = stableEnglishText.find(' ');
		if (separator == std::string::npos || stableEnglishText.find(' ', separator + 1) != std::string::npos) {
			return {};
		}
		struct NamePart {
			const char* english;
			const wchar_t* chinese;
			const wchar_t* japanese;
		};
		static constexpr NamePart kGivenNames[] = {
			{ "Haru", L"春", L"ハル" }, { "Mio", L"美绪", L"ミオ" },
			{ "Ren", L"莲", L"レン" }, { "Yuna", L"优奈", L"ユナ" },
			{ "Sora", L"空", L"ソラ" }, { "Kaede", L"枫", L"カエデ" },
			{ "Theo", L"西奥", L"テオ" }, { "Lina", L"莉娜", L"リナ" },
			{ "Aster", L"阿斯特", L"アスター" }, { "Nia", L"妮娅", L"ニア" },
			{ "Kaito", L"海斗", L"カイト" }, { "Elise", L"艾莉丝", L"エリーゼ" },
			{ "Rin", L"凛", L"リン" }, { "Noel", L"诺艾尔", L"ノエル" },
			{ "Shiori", L"诗织", L"シオリ" }, { "Felix", L"菲利克斯", L"フェリックス" }
		};
		static constexpr NamePart kFamilyNames[] = {
			{ "Windmere", L"风湖", L"ウィンドメア" }, { "Ashbell", L"灰铃", L"アッシュベル" },
			{ "Moonbrook", L"月溪", L"ムーンブルック" }, { "Ironleaf", L"铁叶", L"アイアンリーフ" },
			{ "Silverpath", L"银路", L"シルバーパス" }, { "Dawnveil", L"晨幕", L"ドーンヴェイル" },
			{ "Starling", L"星羽", L"スターリング" }, { "Emberfall", L"烬落", L"エンバーフォール" },
			{ "Frostwillow", L"霜柳", L"フロストウィロー" }, { "Skyward", L"天望", L"スカイワード" },
			{ "Raincrest", L"雨冠", L"レインクレスト" }, { "Oakheart", L"橡心", L"オークハート" }
		};
		const std::string given = stableEnglishText.substr(0, separator);
		const std::string family = stableEnglishText.substr(separator + 1);
		const NamePart* givenPart = nullptr;
		const NamePart* familyPart = nullptr;
		for (const NamePart& part : kGivenNames) {
			if (given == part.english) { givenPart = &part; break; }
		}
		for (const NamePart& part : kFamilyNames) {
			if (family == part.english) { familyPart = &part; break; }
		}
		if (!givenPart || !familyPart) return {};
		const wchar_t* localizedGiven = language == GameUiLanguage::Japanese ? givenPart->japanese : givenPart->chinese;
		const wchar_t* localizedFamily = language == GameUiLanguage::Japanese ? familyPart->japanese : familyPart->chinese;
		return WideToUtf8(localizedGiven) + "·" + WideToUtf8(localizedFamily);
	}
}

const char* GameUiTextKey(GameUiTextId id) {
	const GameUiLocalizedEntry* entry = FindEntry(id);
	return entry && entry->key ? entry->key : "invalid.game_ui_text_id";
}

std::string LocalizeGameUiText(GameUiTextId id, GameUiLanguage language) {
	const GameUiLocalizedEntry* entry = FindEntry(id);
	if (!entry) return "[MISSING:invalid.game_ui_text_id]";
	const std::string text = ResolveEntry(*entry, language);
	return text.empty() ? "[MISSING:" + std::string(entry->key) + "]" : text;
}

std::string LocalizeGameUiRuntimeText(const std::string& stableEnglishText, GameUiLanguage language) {
	// Typed regional portals share the same node key as the strategic flag.
	// Resolve on draw so a language change also updates an already focused door.
	const std::string_view text{stableEnglishText};
	constexpr std::string_view enter = "Enter settlement: ", leave = "Leave settlement: ";
	const bool entering = text.substr(0, enter.size()) == enter;
	if (entering || text.substr(0, leave.size()) == leave) {
		const auto node = text.substr(entering ? enter.size() : leave.size());
		if (IsekaiRegionalSettlement::FindByNode(node)) {
			const auto name = LocalizeGameUiRuntimeText(std::string(node), language);
			if (language == GameUiLanguage::Japanese) return name + WideToUtf8(entering ? L"に入る" : L"を出る");
			if (language == GameUiLanguage::SimplifiedChinese) return WideToUtf8(entering ? L"进入" : L"离开") + name;
			return (entering ? "Enter " : "Leave ") + name;
		}
	}
	// Presentation data often carries the already-resolved English value from the
	// typed catalog (quest names/objectives, board summaries). Reuse that same
	// resource instead of requiring a duplicate runtime entry or leaking English.
	for (const GameUiLocalizedEntry& entry : kCatalog) {
		if (entry.english && EqualAsciiIgnoringCase(stableEnglishText, entry.english)) {
			const std::string text = ResolveEntry(entry, language);
			return text.empty() ? stableEnglishText : text;
		}
	}
	for (const GameUiLocalizedEntry& entry : kRuntimeCatalog) {
		// Some scene producers run before a language change is consumed by the UI
		// and may therefore hand the draw layer the catalog's English display value
		// instead of its stable key. Treat both forms as the same resource so the
		// final pixels always follow the current language.
		if (EqualAsciiIgnoringCase(stableEnglishText, entry.key) ||
			(entry.english && EqualAsciiIgnoringCase(stableEnglishText, entry.english))) {
			const std::string text = ResolveEntry(entry, language);
			return text.empty() ? stableEnglishText : text;
		}
	}
	// Guild homecoming rows are assembled from live party state, so the complete
	// sentence cannot live in the fixed catalog. Localize the semantic parts here
	// and keep the row useful even when no eligible local companion exists.
	constexpr const char* kHomecomingPrefix = "HOMECOMING: ";
	constexpr const char* kHomecomingSeparator = " - ";
	if (stableEnglishText.rfind(kHomecomingPrefix, 0) == 0) {
		const size_t contentBegin = std::char_traits<char>::length(kHomecomingPrefix);
		const size_t separator = stableEnglishText.find(kHomecomingSeparator, contentBegin);
		if (separator != std::string::npos) {
			const std::string title = stableEnglishText.substr(contentBegin, separator - contentBegin);
			const std::string state = stableEnglishText.substr(
				separator + std::char_traits<char>::length(kHomecomingSeparator));
			const auto localizeHomecomingPart = [language](const std::string& part) {
				if (EqualAsciiIgnoringCase(part, "NO LOCAL COMPANY MEMBER")) {
					if (language == GameUiLanguage::SimplifiedChinese) return std::string("没有本地公会成员");
					if (language == GameUiLanguage::Japanese) return std::string("この土地出身の団員なし");
				}
				if (EqualAsciiIgnoringCase(part, "UNAVAILABLE") ||
					EqualAsciiIgnoringCase(part, "COMPANY UNAVAILABLE")) {
					if (language == GameUiLanguage::SimplifiedChinese) return std::string("暂不可用");
					if (language == GameUiLanguage::Japanese) return std::string("現在利用不可");
				}
				return LocalizeGameUiRuntimeText(part, language);
			};
		if (language == GameUiLanguage::SimplifiedChinese) {
				return "归乡任务：" + localizeHomecomingPart(title) + " · " + localizeHomecomingPart(state);
			}
			if (language == GameUiLanguage::Japanese) {
				return "帰郷任務：" + localizeHomecomingPart(title) + "・" + localizeHomecomingPart(state);
			}
		}
		return stableEnglishText;
	}
	// Consequence values are authored by runtime simulation. Translate the field
	// labels while preserving the authoritative signed values produced by it.
	constexpr const char* kPersistentChangePrefix = "Persistent change: standing ";
	constexpr const char* kPersistentTradeSeparator = " | trade ";
	constexpr const char* kPersistentDangerSeparator = " | road danger ";
	if (stableEnglishText.rfind(kPersistentChangePrefix, 0) == 0) {
		const size_t standingBegin = std::char_traits<char>::length(kPersistentChangePrefix);
		const size_t trade = stableEnglishText.find(kPersistentTradeSeparator, standingBegin);
		const size_t danger = trade == std::string::npos ? std::string::npos :
			stableEnglishText.find(kPersistentDangerSeparator,
				trade + std::char_traits<char>::length(kPersistentTradeSeparator));
		if (trade != std::string::npos && danger != std::string::npos) {
			const std::string standing = stableEnglishText.substr(standingBegin, trade - standingBegin);
			const size_t tradeBegin = trade + std::char_traits<char>::length(kPersistentTradeSeparator);
			const std::string tradeValue = stableEnglishText.substr(tradeBegin, danger - tradeBegin);
			const size_t dangerBegin = danger + std::char_traits<char>::length(kPersistentDangerSeparator);
			std::string dangerValue = stableEnglishText.substr(dangerBegin);
			if (!dangerValue.empty() && dangerValue.back() == '.') dangerValue.pop_back();
			if (language == GameUiLanguage::SimplifiedChinese) {
				return "持续后果：关系 " + standing + "｜贸易 " + tradeValue + "｜道路危险 " + dangerValue + "。";
			}
			if (language == GameUiLanguage::Japanese) {
				return "持続する影響：関係 " + standing + "｜交易 " + tradeValue + "｜街道危険度 " + dangerValue + "。";
			}
		}
		return stableEnglishText;
	}
	constexpr const char* kPrologueStepsPrefix = "Prologue steps ";
	if (stableEnglishText.rfind(kPrologueStepsPrefix, 0) == 0) {
		const std::string value = stableEnglishText.substr(std::char_traits<char>::length(kPrologueStepsPrefix));
		if (language == GameUiLanguage::SimplifiedChinese) return "序章进度 " + value;
		if (language == GameUiLanguage::Japanese) return "序章進行 " + value;
		return "PROLOGUE STEPS " + value;
	}
	constexpr const char* kGoldPrefix = "Gold: ";
	constexpr const char* kReputationSeparator = " | Reputation: ";
	if (stableEnglishText.rfind(kGoldPrefix, 0) == 0 &&
		stableEnglishText.find(kReputationSeparator) != std::string::npos) {
		const size_t separator = stableEnglishText.find(kReputationSeparator);
		const std::string gold = stableEnglishText.substr(
			std::char_traits<char>::length(kGoldPrefix),
			separator - std::char_traits<char>::length(kGoldPrefix));
		const std::string reputation = stableEnglishText.substr(
			separator + std::char_traits<char>::length(kReputationSeparator));
		if (language == GameUiLanguage::SimplifiedChinese) return "金币：" + gold + "｜声望：" + reputation;
		if (language == GameUiLanguage::Japanese) return "ゴールド：" + gold + "｜評判：" + reputation;
		return stableEnglishText;
	}
	// Recruitment descriptions combine authored terms with a live probability.
	// Translate the probability field while preserving the authoritative number;
	// the demonstration guarantee intentionally stays outside player-facing text.
	constexpr const char* kAcceptanceSeparator = " | Acceptance ";
	const size_t acceptanceSeparator = stableEnglishText.rfind(kAcceptanceSeparator);
	if (acceptanceSeparator != std::string::npos) {
		const std::string terms = LocalizeGameUiRuntimeText(
			stableEnglishText.substr(0, acceptanceSeparator), language);
		const std::string chance = stableEnglishText.substr(
			acceptanceSeparator + std::char_traits<char>::length(kAcceptanceSeparator));
		if (language == GameUiLanguage::SimplifiedChinese) return terms + "｜接受概率 " + chance;
		if (language == GameUiLanguage::Japanese) return terms + "｜承諾率 " + chance;
		return stableEnglishText;
	}
	constexpr const char* kIronfordAllContextsSuffix =
		" All three contexts are now in your notebook; return to the Skyforge registry.";
	if (stableEnglishText.size() > std::char_traits<char>::length(kIronfordAllContextsSuffix) &&
		stableEnglishText.compare(stableEnglishText.size() -
			std::char_traits<char>::length(kIronfordAllContextsSuffix),
			std::char_traits<char>::length(kIronfordAllContextsSuffix),
			kIronfordAllContextsSuffix) == 0) {
		const std::string observation = LocalizeGameUiRuntimeText(stableEnglishText.substr(
			0, stableEnglishText.size() - std::char_traits<char>::length(kIronfordAllContextsSuffix)), language);
		if (language == GameUiLanguage::SimplifiedChinese) {
			return observation + " 三处语境现已全部记入笔记；返回天炉登记簿。";
		}
		if (language == GameUiLanguage::Japanese) {
			return observation + " 三つの文脈をノートへ記録した。スカイフォージ台帳へ戻れ。";
		}
		return stableEnglishText;
	}
	// R19 progress is deliberately data-bearing (role + proof count), so it cannot
	// be represented by one fixed catalog entry. Localize the stable role prefix
	// and connective text while preserving the authoritative numeric fraction.
	struct FieldAccordProgressPrefix {
		const char* english;
		const wchar_t* chinese;
		const wchar_t* japanese;
	};
	constexpr FieldAccordProgressPrefix kFieldAccordProgressPrefixes[] = {
		{ "Roadguard Partner", L"守路搭档", L"街道護衛の相棒" },
		{ "Moonpath Trailstriker", L"月径突袭手", L"月径の急襲手" },
		{ "Field Medic", L"行路救护员", L"旅路の衛生兵" }
	};
	for (const FieldAccordProgressPrefix& prefix : kFieldAccordProgressPrefixes) {
		const std::string proofPrefix = std::string(prefix.english) + " proof ";
		if (stableEnglishText.rfind(proofPrefix, 0) == 0) {
			if (language == GameUiLanguage::English) return stableEnglishText;
			return WideToUtf8(language == GameUiLanguage::Japanese ? prefix.japanese : prefix.chinese) +
				(language == GameUiLanguage::Japanese ? " 証明 " : " 实证 ") +
				stableEnglishText.substr(proofPrefix.size());
		}
		const std::string certifiedText = std::string(prefix.english) + " | certified";
		if (EqualAsciiIgnoringCase(stableEnglishText, certifiedText.c_str())) {
			if (language == GameUiLanguage::English) return stableEnglishText;
			return WideToUtf8(language == GameUiLanguage::Japanese ? prefix.japanese : prefix.chinese) +
				(language == GameUiLanguage::Japanese ? "｜認定済み" : "｜已认证");
		}
	}
	constexpr const char* kNiaFieldAccordPrefix = "NIA'S FIELD ACCORD · ";
	if (stableEnglishText.rfind(kNiaFieldAccordPrefix, 0) == 0) {
		const std::string role = LocalizeGameUiRuntimeText(
			stableEnglishText.substr(std::char_traits<char>::length(kNiaFieldAccordPrefix)), language);
		if (language == GameUiLanguage::SimplifiedChinese) return "妮娅的职责协定 · " + role;
		if (language == GameUiLanguage::Japanese) return "ニアの役割協定・" + role;
		return stableEnglishText;
	}
	if (stableEnglishText.rfind("SUPPLY ", 0) == 0) {
		std::string localized = stableEnglishText;
		const auto replaceAll = [&](const char* from, const char* to) {
			size_t position = 0;
			while ((position = localized.find(from, position)) != std::string::npos) {
				localized.replace(position, std::char_traits<char>::length(from), to);
				position += std::char_traits<char>::length(to);
			}
		};
		if (language == GameUiLanguage::SimplifiedChinese) {
			replaceAll("SUPPLY ", "供给 ");
			replaceAll("SECURITY ", "治安 ");
			replaceAll("PRESSURE ", "委托压力 ");
			replaceAll("ROUTE RISK ", "道路风险 ");
		}
		else if (language == GameUiLanguage::Japanese) {
			replaceAll("SUPPLY ", "供給 ");
			replaceAll("SECURITY ", "治安 ");
			replaceAll("PRESSURE ", "依頼圧 ");
			replaceAll("ROUTE RISK ", "街道危険度 ");
		}
		return localized;
	}
	constexpr const char* kCommissionClockPrefix = "CLOCK · ";
	constexpr const char* kCommissionClockSuffix = " SECONDS REMAIN";
	if (stableEnglishText.rfind(kCommissionClockPrefix, 0) == 0 &&
		stableEnglishText.size() > std::char_traits<char>::length(kCommissionClockSuffix) &&
		stableEnglishText.compare(stableEnglishText.size() -
			std::char_traits<char>::length(kCommissionClockSuffix),
			std::char_traits<char>::length(kCommissionClockSuffix),
			kCommissionClockSuffix) == 0) {
		const size_t begin = std::char_traits<char>::length(kCommissionClockPrefix);
		const std::string value = stableEnglishText.substr(begin,
			stableEnglishText.size() - begin - std::char_traits<char>::length(kCommissionClockSuffix));
		if (language == GameUiLanguage::SimplifiedChinese) return "计时 · 剩余 " + value + " 秒";
		if (language == GameUiLanguage::Japanese) return "制限時間 · 残り" + value + "秒";
		return stableEnglishText;
	}
	if (stableEnglishText.rfind("PROFESSION PROOF ", 0) == 0 &&
		stableEnglishText.find(" · SITE RECORD ") != std::string::npos) {
		std::string localized = stableEnglishText;
		const auto replaceOnce = [&](const char* from, const char* to) {
			const size_t position = localized.find(from);
			if (position != std::string::npos) {
				localized.replace(position, std::char_traits<char>::length(from), to);
			}
		};
		if (language == GameUiLanguage::SimplifiedChinese) {
			replaceOnce("PROFESSION PROOF", "职业技证明");
			replaceOnce("SITE RECORD", "地点记录");
		}
		else if (language == GameUiLanguage::Japanese) {
			replaceOnce("PROFESSION PROOF", "職業技証明");
			replaceOnce("SITE RECORD", "地点記録");
		}
		return localized;
	}
	constexpr const char* kMoonpathProgressPrefix = "Moonpath landmarks ";
	if (stableEnglishText.rfind(kMoonpathProgressPrefix, 0) == 0) {
		const std::string value = stableEnglishText.substr(std::char_traits<char>::length(kMoonpathProgressPrefix));
		if (language == GameUiLanguage::SimplifiedChinese) return "月径地标 " + value;
		if (language == GameUiLanguage::Japanese) return "月径の目印 " + value;
		return "MOONPATH LANDMARKS " + value;
	}
	constexpr const char* kLicenseEvidencePrefix = "FIELD EVIDENCE ";
	if (stableEnglishText.rfind(kLicenseEvidencePrefix, 0) == 0) {
		const std::string value = stableEnglishText.substr(std::char_traits<char>::length(kLicenseEvidencePrefix));
		if (language == GameUiLanguage::SimplifiedChinese) return "实地证据 " + value;
		if (language == GameUiLanguage::Japanese) return "実地証拠 " + value;
		return stableEnglishText;
	}
	constexpr const char* kRegisterPrefix = "REGISTER ";
	if (stableEnglishText.rfind(kRegisterPrefix, 0) == 0) {
		const std::string value = LocalizeGameUiRuntimeText(
			stableEnglishText.substr(std::char_traits<char>::length(kRegisterPrefix)), language);
		if (language == GameUiLanguage::SimplifiedChinese) return "登记：" + value;
		if (language == GameUiLanguage::Japanese) return "登録：" + value;
		return stableEnglishText;
	}
	constexpr const char* kCertifyPrefix = "CERTIFY ";
	if (stableEnglishText.rfind(kCertifyPrefix, 0) == 0) {
		const std::string value = LocalizeGameUiRuntimeText(
			stableEnglishText.substr(std::char_traits<char>::length(kCertifyPrefix)), language);
		if (language == GameUiLanguage::SimplifiedChinese) return "认证：" + value;
		if (language == GameUiLanguage::Japanese) return "認定：" + value;
		return stableEnglishText;
	}
	constexpr const char* kRegisteredSuffix = " · REGISTERED";
	if (stableEnglishText.size() > std::char_traits<char>::length(kRegisteredSuffix) &&
		stableEnglishText.compare(stableEnglishText.size() - std::char_traits<char>::length(kRegisteredSuffix),
			std::char_traits<char>::length(kRegisteredSuffix), kRegisteredSuffix) == 0) {
		const std::string value = LocalizeGameUiRuntimeText(stableEnglishText.substr(
			0, stableEnglishText.size() - std::char_traits<char>::length(kRegisteredSuffix)), language);
		if (language == GameUiLanguage::SimplifiedChinese) return value + " · 已登记";
		if (language == GameUiLanguage::Japanese) return value + " · 登録済み";
		return stableEnglishText;
	}
	constexpr const char* kCertifiedSuffix = " · CERTIFIED";
	if (stableEnglishText.size() > std::char_traits<char>::length(kCertifiedSuffix) &&
		stableEnglishText.compare(stableEnglishText.size() - std::char_traits<char>::length(kCertifiedSuffix),
			std::char_traits<char>::length(kCertifiedSuffix), kCertifiedSuffix) == 0) {
		const std::string value = LocalizeGameUiRuntimeText(stableEnglishText.substr(
			0, stableEnglishText.size() - std::char_traits<char>::length(kCertifiedSuffix)), language);
		if (language == GameUiLanguage::SimplifiedChinese) return value + " · 已认证";
		if (language == GameUiLanguage::Japanese) return value + " · 認定済み";
		return stableEnglishText;
	}
	constexpr const char* kQuartermasterEvidenceOneSuffix =
		" Quartermaster evidence 1/2: repeat recipes do not count.";
	if (stableEnglishText.size() > std::char_traits<char>::length(kQuartermasterEvidenceOneSuffix) &&
		stableEnglishText.compare(
			stableEnglishText.size() - std::char_traits<char>::length(kQuartermasterEvidenceOneSuffix),
			std::char_traits<char>::length(kQuartermasterEvidenceOneSuffix),
			kQuartermasterEvidenceOneSuffix) == 0) {
		const std::string reaction = LocalizeGameUiRuntimeText(stableEnglishText.substr(
			0, stableEnglishText.size() - std::char_traits<char>::length(kQuartermasterEvidenceOneSuffix)), language);
		if (language == GameUiLanguage::SimplifiedChinese) {
			return reaction + " 军需试炼证据 1/2：重复料理不计数。";
		}
		if (language == GameUiLanguage::Japanese) {
			return reaction + " 補給試験の証拠 1/2。同じ料理は数えない。";
		}
		return stableEnglishText;
	}
	constexpr const char* kQuartermasterEvidenceReadySuffix =
		" Quartermaster evidence 2/2: return to Greenfall reception.";
	if (stableEnglishText.size() > std::char_traits<char>::length(kQuartermasterEvidenceReadySuffix) &&
		stableEnglishText.compare(
			stableEnglishText.size() - std::char_traits<char>::length(kQuartermasterEvidenceReadySuffix),
			std::char_traits<char>::length(kQuartermasterEvidenceReadySuffix),
			kQuartermasterEvidenceReadySuffix) == 0) {
		const std::string reaction = LocalizeGameUiRuntimeText(stableEnglishText.substr(
			0, stableEnglishText.size() - std::char_traits<char>::length(kQuartermasterEvidenceReadySuffix)), language);
		if (language == GameUiLanguage::SimplifiedChinese) {
			return reaction + " 军需试炼证据 2/2：返回绿落镇前台认证。";
		}
		if (language == GameUiLanguage::Japanese) {
			return reaction + " 補給試験の証拠 2/2。認定のため受付へ戻れ。";
		}
		return stableEnglishText;
	}
	constexpr const char* kRouteMarksPrefix = "DISTINCT ROUTE MARKS ";
	if (stableEnglishText.rfind(kRouteMarksPrefix, 0) == 0) {
		const std::string value = stableEnglishText.substr(
			std::char_traits<char>::length(kRouteMarksPrefix));
		if (language == GameUiLanguage::SimplifiedChinese) return "不同路线标记 " + value;
		if (language == GameUiLanguage::Japanese) return "異なる経路標識 " + value;
		return stableEnglishText;
	}
	constexpr const char* kReliefMealPrefix = "RELIEF MEAL PACKED 1/1 · ";
	if (stableEnglishText.rfind(kReliefMealPrefix, 0) == 0) {
		const std::string recipeId = stableEnglishText.substr(
			std::char_traits<char>::length(kReliefMealPrefix));
		const char* meal = recipeId == "cook_moonleaf_travel_broth" ? "Moonleaf Travel Broth"
			: recipeId == "cook_seven_boil_slime_glaze" ? "Seven-Boil Slime Glaze Skewers"
			: "Trailguard Hunter Stew";
		const std::string localizedMeal = LocalizeGameUiRuntimeText(meal, language);
		if (language == GameUiLanguage::SimplifiedChinese) return "救援料理已打包 1/1 · " + localizedMeal;
		if (language == GameUiLanguage::Japanese) return "救援食を梱包 1/1 · " + localizedMeal;
		return "RELIEF MEAL PACKED 1/1 · " + localizedMeal;
	}
	// AI_NAV_OLD_RUINS_RESONANT_SEAM_R24: the mining loop emits quantities at
	// runtime, so translate its sentence structure without baking every possible
	// ore/strain value into the exact-string catalog.
	if (language != GameUiLanguage::English &&
		(stableEnglishText.find("loose ore") != std::string::npos ||
		 stableEnglishText.find("resonant ore") != std::string::npos ||
		 stableEnglishText.find("east gallery") != std::string::npos ||
		 stableEnglishText.find("Echo-Iron") != std::string::npos ||
		 stableEnglishText.find("Bracing needs") != std::string::npos ||
		 stableEnglishText.find("resonant seams") != std::string::npos)) {
		std::string localized = stableEnglishText;
		const auto replaceAll = [&](const std::string& from, const std::string& to) {
			if (from.empty()) return;
			size_t offset = 0;
			while ((offset = localized.find(from, offset)) != std::string::npos) {
				localized.replace(offset, from.size(), to);
				offset += to.size();
			}
		};
		if (language == GameUiLanguage::SimplifiedChinese) {
			replaceAll("CAREFUL CHISEL", "仔细凿击");
			replaceAll("OVERSTRIKE", "大力砸击");
			replaceAll("BRACE & CUT", "支撑凿击");
			replaceAll("loose ore", "松散矿");
			replaceAll("instability", "失稳");
			replaceAll("The shared seam reaches five and the east gallery folds inward.", "共用失稳达到 5，东侧矿廊向内塌落。");
			replaceAll("Half the loose ore is salvaged", "抢回一半松散矿");
			replaceAll("the collapse deals 18 health and 20 stamina damage.", "塌方造成 18 生命和 20 耐力损失。");
			replaceAll("You brace the satchel, mark the remaining wall unsafe, and secure ", "你系紧矿袋、标记剩余岩面不安全，并封存 ");
			replaceAll(" resonant ore. The one-pass gallery is now closed.", " 块共鸣矿。单次矿廊现已关闭。");
			replaceAll("Four secured ore become an Echo-Iron Trail Pick. Equipped: melee damage x1.12; the unused load-frame design remains a new-save branch.",
				"4 块封存矿锻成回声铁开路镐。已装备：近战伤害 ×1.12；未采用的负重架留作新存档分支。");
			replaceAll("Four secured ore become an Echo-Iron Load Frame. Equipped: real carry capacity +8 kg; the unused trail-pick design remains a new-save branch.",
				"4 块封存矿锻成回声铁负重架。已装备：真实负重上限 +8 千克；未采用的开路镐留作新存档分支。");
			replaceAll("Bracing needs one monster material; the wall declines optimism as a substitute.",
				"支撑需要 1 份怪物材料；墙体拒绝用乐观主义替代。");
			replaceAll("That rock face is not one of the three registered resonant seams.", "这处岩面不属于登记的三处共鸣矿脉。");
			replaceAll("This face has already answered your pick. Move to another seam or secure the haul.", "这处岩面已经回应过你的矿镐。走向另一处矿脉，或封存收获。");
		}
		else {
			replaceAll("CAREFUL CHISEL", "慎重採掘");
			replaceAll("OVERSTRIKE", "強打");
			replaceAll("BRACE & CUT", "支柱採掘");
			replaceAll("loose ore", "未回収鉱");
			replaceAll("instability", "不安定");
			replaceAll("The shared seam reaches five and the east gallery folds inward.", "共有不安定値が5に達し、東側鉱廊が内側へ崩落。");
			replaceAll("Half the loose ore is salvaged", "未回収鉱の半分を回収");
			replaceAll("the collapse deals 18 health and 20 stamina damage.", "落盤で体力18、スタミナ20を失う。");
			replaceAll("You brace the satchel, mark the remaining wall unsafe, and secure ", "鉱袋を締め、残る壁を危険と記録し、");
			replaceAll(" resonant ore. The one-pass gallery is now closed.", "個の共鳴鉱を回収。一度限りの鉱廊は閉鎖。");
			replaceAll("Four secured ore become an Echo-Iron Trail Pick. Equipped: melee damage x1.12; the unused load-frame design remains a new-save branch.",
				"回収鉱4個が響鉄の開路ツルハシになった。装備済み：近接ダメージ×1.12。未選択の背架は新規セーブ分岐。");
			replaceAll("Four secured ore become an Echo-Iron Load Frame. Equipped: real carry capacity +8 kg; the unused trail-pick design remains a new-save branch.",
				"回収鉱4個が響鉄の運搬背架になった。装備済み：実運搬上限+8kg。未選択のツルハシは新規セーブ分岐。");
			replaceAll("Bracing needs one monster material; the wall declines optimism as a substitute.",
				"支柱には怪物素材1個が必要。壁は楽観主義の代用を拒否する。");
		}
		return localized;
	}
	if (const std::string memberName = TryLocalizeGuildMemberName(stableEnglishText, language);
		!memberName.empty()) {
		return memberName;
	}
	return stableEnglishText;
}

size_t GameUiLocalizationCatalogEntryCount() {
	return kCatalog.size() + std::size(kRuntimeCatalog);
}

bool ValidateGameUiLocalizationCatalog(std::string* errorMessage) {
	for (size_t index = 0; index < kCatalog.size(); ++index) {
		const GameUiLocalizedEntry& entry = kCatalog[index];
		if (!entry.key || !*entry.key || !entry.chinese || !*entry.chinese ||
			!entry.english || !*entry.english || !entry.japanese || !*entry.japanese) {
			if (errorMessage) {
				*errorMessage = "Incomplete Game UI localization entry at index " + std::to_string(index);
			}
			return false;
		}
		for (size_t previous = 0; previous < index; ++previous) {
			if (std::string(entry.key) == kCatalog[previous].key) {
				if (errorMessage) {
					*errorMessage = "Duplicate Game UI localization key: " + std::string(entry.key);
				}
				return false;
			}
		}
	}
	for (size_t index = 0; index < std::size(kRuntimeCatalog); ++index) {
		const GameUiLocalizedEntry& entry = kRuntimeCatalog[index];
		if (!entry.key || !*entry.key || !entry.chinese || !*entry.chinese ||
			!entry.english || !*entry.english || !entry.japanese || !*entry.japanese) {
			if (errorMessage) {
				*errorMessage = "Incomplete Game UI runtime localization entry at index " + std::to_string(index);
			}
			return false;
		}
		for (size_t previous = 0; previous < index; ++previous) {
			if (std::string(entry.key) == kRuntimeCatalog[previous].key) {
				if (errorMessage) {
					*errorMessage = "Duplicate Game UI runtime localization key: " + std::string(entry.key);
				}
				return false;
			}
		}
	}
	if (errorMessage) errorMessage->clear();
	return true;
}
