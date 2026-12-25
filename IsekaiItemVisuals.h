#pragma once

#include <cstdint>
#include <string>
#include <vector>

// AI_NAV: AI_NAV_ISEKAI_ITEM_VISUALS AI_NAV_RPG_INVENTORY_THUMBNAILS
// Authoritative visual descriptions use metres and the project's Y-up world convention.
// They are deliberately renderer-neutral so the same parts can feed thumbnails, previews,
// world pickups, and character attachments instead of creating UI-only fake items.
struct IsekaiItemVisualPart {
	float centerXMetres = 0.0f;
	float centerYMetres = 0.0f;
	float centerZMetres = 0.0f;
	float halfXMetres = 0.0f;
	float halfYMetres = 0.0f;
	float halfZMetres = 0.0f;
	uint8_t red = 255;
	uint8_t green = 255;
	uint8_t blue = 255;
};

struct IsekaiItemVisualDefinition {
	std::string itemId;
	std::vector<IsekaiItemVisualPart> parts;
};

struct IsekaiItemThumbnailUv {
	float u0 = 0.0f;
	float v0 = 0.0f;
	float u1 = 0.0f;
	float v1 = 0.0f;
	bool valid = false;
};

const IsekaiItemVisualDefinition* FindIsekaiItemVisualDefinition(const std::string& itemId);
bool GetIsekaiItemThumbnailUv(const std::string& itemId, IsekaiItemThumbnailUv& uv);
bool GetIsekaiNiaFollowupPortraitUv(IsekaiItemThumbnailUv& uv);
bool GetIsekaiWayfarerPairPortraitUv(IsekaiItemThumbnailUv& uv);
// Optional 4-by-2 sheet; frame indices 0..7 are row-major. Invalid/missing art clears uv.
bool GetIsekaiNiaFollowupMotionUv(unsigned frame, IsekaiItemThumbnailUv& uv);
const std::vector<uint8_t>& GetIsekaiItemThumbnailAtlasPixels();
int GetIsekaiItemThumbnailAtlasWidth();
int GetIsekaiItemThumbnailAtlasHeight();
uint64_t GetIsekaiItemThumbnailAtlasVersion();
size_t GetIsekaiItemVisualDefinitionCount();

