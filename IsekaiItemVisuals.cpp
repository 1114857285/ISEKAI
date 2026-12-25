/*
EN: Shared metre-scale voxel item models and a cached orthographic thumbnail atlas.
AI_NAV: AI_NAV_ISEKAI_ITEM_VISUALS AI_NAV_RPG_INVENTORY_THUMBNAILS
*/

#include "IsekaiItemVisuals.h"
#include "Utils.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <unordered_map>
#include <utility>

namespace {
	constexpr int kAtlasSize = 1024;
	constexpr int kTileSize = 128;
	constexpr int kAtlasColumns = kAtlasSize / kTileSize;
	constexpr size_t kNiaPortraitTile = kAtlasColumns * kAtlasColumns - 1;
	constexpr uint64_t kAtlasVersion = 21;
	constexpr auto kNiaPortraitPath = L"Assets/UI/nia_followup_portrait.png";
	constexpr auto kWayfarerPortraitPath = L"Assets/UI/wayfarer_followup_portrait.png";
	constexpr auto kNiaMotionPath = L"Assets/UI/nia_followup_motion.png";
	constexpr int kNiaMotionColumns = 4;
	constexpr int kNiaMotionRows = 2;
	constexpr int kNiaMotionFrameWidth = 192;
	constexpr int kNiaMotionFrameHeight = 128;
	constexpr int kNiaMotionWidth = kNiaMotionColumns * kNiaMotionFrameWidth;
	constexpr int kNiaMotionHeight = kNiaMotionRows * kNiaMotionFrameHeight;
	static_assert(kNiaMotionWidth <= kAtlasSize);
	static_assert(kNiaMotionWidth + kTileSize <= kAtlasSize);

	struct Vec3 { float x; float y; float z; };
	struct ProjectedVertex { float x; float y; float depth; };
	struct Triangle {
		ProjectedVertex a;
		ProjectedVertex b;
		ProjectedVertex c;
		uint8_t red;
		uint8_t green;
		uint8_t blue;
	};

	IsekaiItemVisualPart Part(float x, float y, float z, float hx, float hy, float hz,
		uint8_t red, uint8_t green, uint8_t blue) {
		IsekaiItemVisualPart part = {};
		part.centerXMetres = x;
		part.centerYMetres = y;
		part.centerZMetres = z;
		part.halfXMetres = hx;
		part.halfYMetres = hy;
		part.halfZMetres = hz;
		part.red = red;
		part.green = green;
		part.blue = blue;
		return part;
	}

	void Add(IsekaiItemVisualDefinition& model, float x, float y, float z,
		float hx, float hy, float hz, uint8_t red, uint8_t green, uint8_t blue) {
		model.parts.push_back(Part(x, y, z, hx, hy, hz, red, green, blue));
	}

	IsekaiItemVisualDefinition MakeModel(const char* itemId) {
		IsekaiItemVisualDefinition model = {};
		model.itemId = itemId;
		return model;
	}

	std::vector<IsekaiItemVisualDefinition> BuildModels() {
		std::vector<IsekaiItemVisualDefinition> models;
		models.reserve(63);
		auto push = [&](IsekaiItemVisualDefinition&& model) {
			models.push_back(std::move(model));
		};

		{
			auto m = MakeModel("bent_clipboard");
			Add(m, 0.00f, 0.02f, 0.00f, 0.34f, 0.46f, 0.045f, 126, 82, 47);
			Add(m, 0.00f, 0.04f, -0.06f, 0.29f, 0.38f, 0.018f, 231, 220, 176);
			Add(m, 0.00f, 0.43f, -0.09f, 0.12f, 0.07f, 0.026f, 160, 168, 174);
			Add(m, -0.17f, 0.20f, -0.09f, 0.06f, 0.025f, 0.018f, 206, 72, 61);
			Add(m, 0.05f, 0.08f, -0.09f, 0.16f, 0.018f, 0.014f, 75, 74, 67);
			Add(m, 0.02f, -0.06f, -0.09f, 0.18f, 0.018f, 0.014f, 75, 74, 67);
			Add(m, 0.07f, -0.20f, -0.09f, 0.13f, 0.018f, 0.014f, 75, 74, 67);
			push(std::move(m));
		}
		{
			auto m = MakeModel("red_ink_pen");
			Add(m, 0.00f, 0.03f, 0.00f, 0.055f, 0.44f, 0.055f, 164, 38, 43);
			Add(m, 0.00f, 0.49f, 0.00f, 0.07f, 0.06f, 0.07f, 72, 25, 29);
			Add(m, 0.00f, -0.44f, 0.00f, 0.035f, 0.06f, 0.035f, 218, 182, 82);
			Add(m, 0.00f, -0.53f, 0.00f, 0.012f, 0.04f, 0.012f, 59, 61, 68);
			Add(m, 0.075f, 0.28f, 0.00f, 0.018f, 0.17f, 0.018f, 225, 155, 62);
			push(std::move(m));
		}
		{
			auto m = MakeModel("borrowed_short_sword");
			Add(m, 0.00f, 0.31f, 0.00f, 0.075f, 0.48f, 0.022f, 194, 210, 219);
			Add(m, 0.00f, 0.82f, 0.00f, 0.045f, 0.08f, 0.018f, 224, 235, 240);
			Add(m, 0.00f, 0.34f, -0.026f, 0.018f, 0.35f, 0.008f, 121, 151, 171);
			Add(m, 0.00f, -0.20f, 0.00f, 0.29f, 0.045f, 0.06f, 203, 156, 60);
			Add(m, 0.00f, -0.42f, 0.00f, 0.065f, 0.18f, 0.065f, 89, 55, 36);
			Add(m, 0.00f, -0.64f, 0.00f, 0.105f, 0.065f, 0.085f, 178, 122, 50);
			Add(m, 0.00f, -0.37f, -0.07f, 0.08f, 0.018f, 0.012f, 238, 228, 194);
			push(std::move(m));
		}
		{
			auto m = MakeModel("otherworld_multitool");
			Add(m, 0.00f, 0.00f, 0.00f, 0.33f, 0.17f, 0.10f, 179, 55, 49);
			Add(m, 0.00f, 0.00f, -0.115f, 0.25f, 0.11f, 0.025f, 48, 55, 62);
			Add(m, -0.27f, 0.00f, -0.15f, 0.045f, 0.045f, 0.035f, 211, 187, 83);
			Add(m, 0.27f, 0.00f, -0.15f, 0.045f, 0.045f, 0.035f, 211, 187, 83);
			Add(m, -0.18f, 0.31f, 0.00f, 0.035f, 0.23f, 0.035f, 184, 199, 206);
			Add(m, 0.18f, 0.30f, 0.00f, 0.04f, 0.22f, 0.04f, 93, 164, 154);
			Add(m, 0.18f, 0.54f, 0.00f, 0.10f, 0.045f, 0.045f, 93, 164, 154);
			push(std::move(m));
		}
		{
			auto m = MakeModel("copper_wire_coil");
			for (int i = 0; i < 12; ++i) {
				const float a = static_cast<float>(i) * 6.2831853f / 12.0f;
				Add(m, std::cos(a) * 0.29f, std::sin(a) * 0.29f, 0.0f,
					0.075f, 0.075f, 0.095f, 190, 101, 48);
			}
			Add(m, 0.00f, 0.00f, 0.00f, 0.09f, 0.09f, 0.14f, 78, 66, 56);
			Add(m, 0.38f, -0.14f, 0.00f, 0.15f, 0.035f, 0.035f, 214, 126, 57);
			push(std::move(m));
		}
		{
			auto m = MakeModel("stubborn_wrench");
			Add(m, 0.00f, -0.12f, 0.00f, 0.075f, 0.48f, 0.065f, 101, 112, 120);
			Add(m, 0.00f, -0.54f, 0.00f, 0.14f, 0.11f, 0.075f, 73, 83, 91);
			Add(m, -0.17f, 0.39f, 0.00f, 0.17f, 0.08f, 0.075f, 151, 163, 170);
			Add(m, 0.17f, 0.39f, 0.00f, 0.17f, 0.08f, 0.075f, 151, 163, 170);
			Add(m, 0.00f, 0.47f, 0.00f, 0.085f, 0.12f, 0.10f, 31, 40, 45);
			Add(m, 0.00f, -0.13f, -0.07f, 0.035f, 0.28f, 0.012f, 220, 180, 59);
			push(std::move(m));
		}
		{
			auto m = MakeModel("seasoning_tin");
			Add(m, 0.00f, 0.00f, 0.00f, 0.24f, 0.32f, 0.18f, 191, 73, 44);
			Add(m, 0.00f, 0.35f, 0.00f, 0.26f, 0.04f, 0.20f, 225, 180, 68);
			Add(m, 0.00f, -0.35f, 0.00f, 0.25f, 0.035f, 0.19f, 93, 77, 58);
			Add(m, 0.00f, 0.00f, -0.19f, 0.20f, 0.13f, 0.015f, 236, 205, 127);
			Add(m, 0.00f, 0.00f, -0.21f, 0.035f, 0.035f, 0.012f, 72, 126, 68);
			push(std::move(m));
		}
		{
			auto m = MakeModel("travel_pan");
			Add(m, 0.00f, 0.16f, 0.00f, 0.36f, 0.28f, 0.055f, 61, 69, 73);
			Add(m, 0.00f, 0.16f, -0.07f, 0.27f, 0.20f, 0.025f, 98, 105, 106);
			Add(m, 0.00f, -0.23f, 0.00f, 0.095f, 0.12f, 0.08f, 92, 56, 34);
			Add(m, 0.00f, -0.53f, 0.00f, 0.075f, 0.22f, 0.065f, 112, 67, 39);
			Add(m, 0.00f, 0.16f, -0.11f, 0.055f, 0.055f, 0.018f, 218, 171, 55);
			push(std::move(m));
		}
		{
			auto m = MakeModel("last_curry_sample");
			Add(m, 0.00f, -0.02f, 0.00f, 0.24f, 0.25f, 0.20f, 232, 139, 41);
			Add(m, 0.00f, 0.27f, 0.00f, 0.18f, 0.055f, 0.17f, 239, 221, 177);
			Add(m, 0.00f, 0.36f, 0.00f, 0.20f, 0.045f, 0.19f, 99, 65, 40);
			Add(m, 0.00f, -0.02f, -0.21f, 0.13f, 0.08f, 0.016f, 178, 42, 34);
			Add(m, 0.28f, -0.12f, 0.00f, 0.06f, 0.18f, 0.045f, 189, 194, 197);
			push(std::move(m));
		}
		{
			auto m = MakeModel("field_notebook");
			Add(m, 0.00f, 0.00f, 0.00f, 0.32f, 0.42f, 0.07f, 70, 103, 83);
			Add(m, 0.03f, 0.00f, -0.075f, 0.27f, 0.37f, 0.025f, 228, 216, 172);
			Add(m, -0.30f, 0.00f, 0.00f, 0.035f, 0.42f, 0.085f, 43, 63, 52);
			Add(m, 0.13f, -0.45f, -0.09f, 0.035f, 0.16f, 0.015f, 168, 50, 55);
			Add(m, 0.05f, 0.10f, -0.11f, 0.13f, 0.018f, 0.012f, 77, 72, 60);
			push(std::move(m));
		}
		{
			auto m = MakeModel("soft_brush");
			Add(m, 0.00f, -0.16f, 0.00f, 0.065f, 0.42f, 0.065f, 138, 87, 45);
			Add(m, 0.00f, 0.27f, 0.00f, 0.12f, 0.08f, 0.10f, 171, 178, 181);
			for (int i = -2; i <= 2; ++i) Add(m, static_cast<float>(i) * 0.065f, 0.46f, 0.00f,
				0.025f, 0.14f, 0.045f, 225, 211, 170);
			Add(m, 0.00f, -0.60f, 0.00f, 0.09f, 0.055f, 0.09f, 89, 55, 33);
			push(std::move(m));
		}
		{
			auto m = MakeModel("sealed_relic_fragment");
			Add(m, 0.00f, 0.08f, 0.00f, 0.20f, 0.38f, 0.17f, 88, 173, 212);
			Add(m, 0.00f, 0.47f, 0.00f, 0.13f, 0.10f, 0.11f, 142, 228, 240);
			Add(m, -0.17f, -0.30f, 0.04f, 0.11f, 0.17f, 0.10f, 65, 118, 168);
			Add(m, 0.17f, -0.30f, -0.02f, 0.11f, 0.17f, 0.10f, 65, 118, 168);
			Add(m, 0.00f, 0.08f, -0.19f, 0.27f, 0.045f, 0.025f, 216, 171, 59);
			Add(m, 0.00f, -0.08f, -0.19f, 0.27f, 0.045f, 0.025f, 216, 171, 59);
			push(std::move(m));
		}
		{
			auto m = MakeModel("chewed_first_aid_roll");
			Add(m, 0.00f, 0.00f, 0.00f, 0.34f, 0.30f, 0.23f, 232, 224, 200);
			Add(m, 0.00f, 0.00f, -0.24f, 0.16f, 0.13f, 0.025f, 94, 82, 68);
			Add(m, 0.00f, 0.00f, -0.27f, 0.075f, 0.065f, 0.016f, 40, 34, 30);
			Add(m, -0.13f, 0.06f, -0.28f, 0.045f, 0.13f, 0.012f, 176, 48, 44);
			Add(m, 0.13f, 0.06f, -0.28f, 0.045f, 0.13f, 0.012f, 176, 48, 44);
			push(std::move(m));
		}
		{
			auto m = MakeModel("animal_treat_pouch");
			Add(m, 0.00f, -0.06f, 0.00f, 0.30f, 0.31f, 0.18f, 154, 101, 56);
			Add(m, 0.00f, 0.28f, 0.00f, 0.21f, 0.075f, 0.15f, 112, 67, 41);
			Add(m, 0.00f, 0.39f, 0.00f, 0.24f, 0.035f, 0.18f, 223, 177, 68);
			Add(m, -0.26f, 0.30f, 0.00f, 0.12f, 0.025f, 0.025f, 226, 192, 98);
			Add(m, 0.26f, 0.30f, 0.00f, 0.12f, 0.025f, 0.025f, 226, 192, 98);
			Add(m, -0.10f, 0.50f, 0.00f, 0.045f, 0.10f, 0.045f, 99, 135, 66);
			push(std::move(m));
		}
		{
			auto m = MakeModel("clinic_gloves");
			Add(m, -0.15f, -0.02f, 0.00f, 0.14f, 0.30f, 0.09f, 69, 139, 128);
			Add(m, 0.15f, 0.02f, -0.02f, 0.14f, 0.30f, 0.09f, 82, 156, 142);
			for (int i = 0; i < 4; ++i) {
				Add(m, -0.25f + static_cast<float>(i) * 0.07f, 0.35f + static_cast<float>(i % 2) * 0.03f,
					0.0f, 0.027f, 0.14f, 0.035f, 82, 156, 142);
				Add(m, 0.05f + static_cast<float>(i) * 0.07f, 0.40f - static_cast<float>(i % 2) * 0.03f,
					-0.02f, 0.027f, 0.14f, 0.035f, 94, 171, 155);
			}
			push(std::move(m));
		}
		{
			auto m = MakeModel("weatherproof_tarp");
			for (int i = 0; i < 5; ++i) Add(m, 0.00f, -0.18f + static_cast<float>(i) * 0.09f,
				0.00f, 0.38f - static_cast<float>(i) * 0.025f, 0.035f, 0.24f, 61, 113, 103);
			Add(m, -0.20f, 0.00f, -0.26f, 0.035f, 0.32f, 0.025f, 212, 157, 62);
			Add(m, 0.20f, 0.00f, -0.26f, 0.035f, 0.32f, 0.025f, 212, 157, 62);
			push(std::move(m));
		}
		{
			auto m = MakeModel("half_compass");
			Add(m, 0.00f, 0.00f, 0.00f, 0.33f, 0.33f, 0.07f, 199, 151, 58);
			Add(m, 0.00f, 0.00f, -0.085f, 0.25f, 0.25f, 0.025f, 219, 225, 204);
			Add(m, 0.00f, 0.00f, -0.12f, 0.035f, 0.20f, 0.015f, 189, 48, 43);
			Add(m, 0.00f, 0.00f, -0.14f, 0.18f, 0.028f, 0.012f, 45, 67, 73);
			Add(m, 0.00f, 0.39f, 0.03f, 0.12f, 0.06f, 0.065f, 116, 78, 41);
			Add(m, 0.00f, 0.49f, 0.03f, 0.045f, 0.06f, 0.045f, 209, 169, 73);
			push(std::move(m));
		}
		{
			auto m = MakeModel("missing_pole_tent");
			Add(m, 0.00f, 0.00f, 0.00f, 0.055f, 0.62f, 0.055f, 134, 89, 51);
			Add(m, 0.00f, 0.67f, 0.00f, 0.12f, 0.10f, 0.09f, 187, 193, 198);
			Add(m, 0.00f, 0.79f, 0.00f, 0.055f, 0.08f, 0.045f, 222, 229, 231);
			Add(m, 0.00f, -0.53f, 0.00f, 0.13f, 0.08f, 0.09f, 77, 116, 91);
			Add(m, 0.00f, -0.12f, -0.07f, 0.13f, 0.035f, 0.018f, 223, 166, 61);
			Add(m, 0.00f, 0.06f, -0.07f, 0.13f, 0.035f, 0.018f, 223, 166, 61);
			push(std::move(m));
		}
		{
			auto m = MakeModel("padded_training_jacket");
			Add(m, 0.00f, 0.02f, 0.00f, 0.33f, 0.40f, 0.15f, 86, 120, 156);
			Add(m, -0.40f, 0.08f, 0.00f, 0.10f, 0.31f, 0.13f, 101, 137, 173);
			Add(m, 0.40f, 0.08f, 0.00f, 0.10f, 0.31f, 0.13f, 101, 137, 173);
			for (int i = -2; i <= 2; ++i) Add(m, 0.00f, static_cast<float>(i) * 0.15f,
				-0.17f, 0.29f, 0.025f, 0.018f, 207, 169, 71);
			Add(m, 0.00f, 0.42f, 0.00f, 0.18f, 0.08f, 0.16f, 60, 87, 116);
			push(std::move(m));
		}
		{
			auto m = MakeModel("split_bamboo_sword");
			for (int i = -1; i <= 1; ++i) Add(m, static_cast<float>(i) * 0.055f, 0.25f,
				0.00f, 0.022f, 0.52f, 0.035f, 198, 165, 77);
			Add(m, 0.00f, -0.25f, 0.00f, 0.27f, 0.045f, 0.055f, 86, 61, 37);
			Add(m, 0.00f, -0.47f, 0.00f, 0.07f, 0.18f, 0.06f, 61, 45, 31);
			Add(m, 0.00f, 0.02f, -0.045f, 0.13f, 0.025f, 0.018f, 66, 47, 32);
			Add(m, 0.00f, 0.32f, -0.045f, 0.13f, 0.025f, 0.018f, 66, 47, 32);
			push(std::move(m));
		}
		{
			auto m = MakeModel("ice_pack");
			Add(m, 0.00f, 0.00f, 0.00f, 0.33f, 0.32f, 0.14f, 91, 174, 211);
			Add(m, 0.00f, 0.34f, 0.00f, 0.14f, 0.06f, 0.12f, 222, 231, 232);
			Add(m, 0.00f, 0.00f, -0.15f, 0.055f, 0.21f, 0.016f, 229, 239, 240);
			Add(m, 0.00f, 0.00f, -0.17f, 0.20f, 0.055f, 0.014f, 229, 239, 240);
			Add(m, 0.21f, 0.20f, -0.16f, 0.055f, 0.055f, 0.014f, 57, 125, 172);
			push(std::move(m));
		}
		{
			auto m = MakeModel("annotated_raid_sheet");
			Add(m, 0.00f, 0.00f, 0.00f, 0.38f, 0.43f, 0.035f, 224, 217, 181);
			Add(m, 0.00f, 0.00f, -0.05f, 0.32f, 0.37f, 0.016f, 194, 209, 174);
			Add(m, -0.14f, 0.12f, -0.08f, 0.12f, 0.025f, 0.012f, 179, 54, 48);
			Add(m, 0.13f, -0.13f, -0.08f, 0.025f, 0.17f, 0.012f, 179, 54, 48);
			Add(m, -0.20f, -0.22f, -0.09f, 0.045f, 0.045f, 0.016f, 224, 171, 48);
			Add(m, 0.21f, 0.22f, -0.09f, 0.045f, 0.045f, 0.016f, 76, 126, 186);
			push(std::move(m));
		}
		{
			auto m = MakeModel("voice_lozenge");
			Add(m, 0.00f, 0.00f, 0.00f, 0.31f, 0.25f, 0.10f, 210, 169, 65);
			Add(m, 0.00f, 0.00f, -0.115f, 0.25f, 0.19f, 0.018f, 226, 215, 150);
			Add(m, 0.00f, 0.00f, -0.14f, 0.10f, 0.07f, 0.014f, 127, 73, 43);
			Add(m, -0.20f, 0.24f, 0.00f, 0.055f, 0.055f, 0.07f, 224, 191, 83);
			Add(m, 0.20f, 0.24f, 0.00f, 0.055f, 0.055f, 0.07f, 224, 191, 83);
			push(std::move(m));
		}
		{
			auto m = MakeModel("wooden_party_marker");
			Add(m, 0.00f, -0.08f, 0.00f, 0.065f, 0.61f, 0.065f, 121, 78, 41);
			Add(m, 0.00f, 0.55f, 0.00f, 0.31f, 0.08f, 0.055f, 80, 149, 201);
			Add(m, 0.24f, 0.69f, 0.00f, 0.09f, 0.10f, 0.06f, 105, 187, 225);
			Add(m, 0.00f, -0.68f, 0.00f, 0.16f, 0.07f, 0.13f, 70, 53, 39);
			Add(m, 0.00f, 0.55f, -0.08f, 0.13f, 0.025f, 0.015f, 230, 235, 216);
			push(std::move(m));
		}

		// World resources use the same formal model and atlas path as origin luggage.
		{
			auto m = MakeModel("wild_herb");
			Add(m, 0.00f, -0.25f, 0.00f, 0.055f, 0.35f, 0.055f, 60, 116, 54);
			Add(m, -0.18f, 0.05f, 0.00f, 0.18f, 0.07f, 0.10f, 81, 161, 70);
			Add(m, 0.18f, 0.19f, -0.03f, 0.18f, 0.07f, 0.10f, 99, 182, 78);
			Add(m, -0.11f, 0.38f, 0.02f, 0.13f, 0.065f, 0.09f, 121, 196, 84);
			Add(m, 0.00f, -0.53f, 0.00f, 0.20f, 0.09f, 0.13f, 91, 66, 39);
			push(std::move(m));
		}
		{
			auto m = MakeModel("old_ruins_relic_shard");
			Add(m, 0.00f, 0.08f, 0.00f, 0.17f, 0.38f, 0.14f, 84, 167, 211);
			Add(m, 0.00f, 0.49f, 0.00f, 0.09f, 0.11f, 0.08f, 147, 229, 241);
			Add(m, -0.19f, -0.27f, 0.03f, 0.10f, 0.18f, 0.09f, 68, 120, 174);
			Add(m, 0.18f, -0.32f, -0.04f, 0.09f, 0.14f, 0.08f, 68, 120, 174);
			Add(m, 0.00f, -0.48f, 0.00f, 0.30f, 0.05f, 0.23f, 56, 61, 73);
			push(std::move(m));
		}
		{
			auto m = MakeModel("slime_gel");
			Add(m, 0.00f, -0.16f, 0.00f, 0.32f, 0.18f, 0.25f, 76, 197, 177);
			Add(m, -0.18f, 0.06f, 0.02f, 0.18f, 0.18f, 0.18f, 106, 224, 202);
			Add(m, 0.17f, 0.12f, -0.02f, 0.20f, 0.22f, 0.20f, 91, 212, 193);
			Add(m, 0.02f, 0.30f, 0.00f, 0.13f, 0.12f, 0.13f, 145, 236, 218);
			Add(m, 0.09f, 0.10f, -0.22f, 0.045f, 0.045f, 0.02f, 231, 245, 238);
			push(std::move(m));
		}
		{
			auto m = MakeModel("bandit_token");
			Add(m, 0.00f, 0.00f, 0.00f, 0.32f, 0.32f, 0.07f, 155, 83, 54);
			Add(m, 0.00f, 0.00f, -0.085f, 0.23f, 0.23f, 0.02f, 208, 111, 66);
			Add(m, -0.11f, 0.00f, -0.12f, 0.045f, 0.17f, 0.014f, 57, 38, 32);
			Add(m, 0.11f, 0.00f, -0.12f, 0.045f, 0.17f, 0.014f, 57, 38, 32);
			Add(m, 0.00f, 0.00f, -0.13f, 0.19f, 0.045f, 0.012f, 57, 38, 32);
			push(std::move(m));
		}
		{
			auto m = MakeModel("monster_material");
			Add(m, -0.15f, -0.18f, 0.00f, 0.17f, 0.28f, 0.16f, 104, 74, 56);
			Add(m, 0.16f, -0.12f, -0.02f, 0.18f, 0.32f, 0.17f, 122, 84, 61);
			Add(m, -0.16f, 0.23f, 0.00f, 0.08f, 0.24f, 0.07f, 222, 211, 164);
			Add(m, 0.15f, 0.31f, -0.02f, 0.075f, 0.28f, 0.065f, 226, 216, 176);
			Add(m, 0.00f, -0.45f, 0.00f, 0.35f, 0.055f, 0.23f, 61, 86, 61);
			Add(m, 0.00f, -0.27f, -0.19f, 0.31f, 0.045f, 0.025f, 205, 149, 60);
			push(std::move(m));
		}
		{
			auto m = MakeModel("greenfall_soothing_tonic");
			Add(m, 0.00f, -0.09f, 0.00f, 0.24f, 0.34f, 0.20f, 70, 169, 145);
			Add(m, 0.00f, 0.29f, 0.00f, 0.14f, 0.08f, 0.13f, 151, 224, 194);
			Add(m, 0.00f, 0.43f, 0.00f, 0.11f, 0.07f, 0.10f, 118, 75, 43);
			Add(m, 0.00f, 0.53f, 0.00f, 0.15f, 0.035f, 0.13f, 211, 165, 63);
			Add(m, 0.00f, -0.10f, -0.22f, 0.17f, 0.12f, 0.018f, 224, 236, 196);
			Add(m, -0.13f, -0.08f, -0.245f, 0.035f, 0.075f, 0.012f, 58, 113, 57);
			Add(m, 0.13f, -0.08f, -0.245f, 0.035f, 0.075f, 0.012f, 58, 113, 57);
			push(std::move(m));
		}
		{
			auto m = MakeModel("greenfall_hunter_tonic");
			Add(m, 0.00f, -0.08f, 0.00f, 0.25f, 0.35f, 0.20f, 167, 62, 55);
			Add(m, 0.00f, 0.30f, 0.00f, 0.14f, 0.08f, 0.13f, 231, 124, 68);
			Add(m, 0.00f, 0.44f, 0.00f, 0.11f, 0.07f, 0.10f, 80, 47, 37);
			Add(m, 0.00f, 0.54f, 0.00f, 0.15f, 0.035f, 0.13f, 206, 160, 59);
			Add(m, 0.00f, -0.09f, -0.22f, 0.18f, 0.13f, 0.018f, 241, 207, 137);
			Add(m, -0.14f, 0.00f, -0.247f, 0.035f, 0.11f, 0.012f, 105, 34, 30);
			Add(m, 0.14f, 0.00f, -0.247f, 0.035f, 0.11f, 0.012f, 105, 34, 30);
			push(std::move(m));
		}
		{
			auto m = MakeModel("moonleaf_clear_draught");
			// A complete apothecary bottle: broad stable base, stepped glass
			// shoulders, connected neck/cork, metal collar, framed label and a
			// readable moonleaf emblem. No decorative part floats off the vessel.
			Add(m, 0.00f, -0.16f, 0.00f, 0.27f, 0.28f, 0.22f, 70, 181, 196);
			Add(m, 0.00f, 0.10f, 0.00f, 0.22f, 0.10f, 0.19f, 94, 207, 213);
			Add(m, 0.00f, 0.24f, 0.00f, 0.14f, 0.09f, 0.13f, 126, 224, 220);
			Add(m, 0.00f, 0.39f, 0.00f, 0.105f, 0.09f, 0.10f, 114, 196, 190);
			Add(m, 0.00f, 0.50f, 0.00f, 0.14f, 0.035f, 0.13f, 191, 151, 65);
			Add(m, 0.00f, 0.59f, 0.00f, 0.105f, 0.055f, 0.095f, 112, 73, 43);
			Add(m, 0.00f, -0.18f, -0.225f, 0.18f, 0.14f, 0.018f, 230, 224, 181);
			Add(m, 0.00f, -0.18f, -0.249f, 0.205f, 0.018f, 0.012f, 182, 138, 52);
			Add(m, 0.00f, -0.18f, -0.249f, 0.018f, 0.165f, 0.012f, 182, 138, 52);
			Add(m, -0.065f, -0.18f, -0.265f, 0.055f, 0.075f, 0.010f, 54, 139, 84);
			Add(m, 0.045f, -0.18f, -0.265f, 0.055f, 0.075f, 0.010f, 76, 174, 95);
			Add(m, 0.00f, -0.48f, 0.00f, 0.30f, 0.035f, 0.24f, 48, 109, 121);
			push(std::move(m));
		}
		{
			auto m = MakeModel("moonleaf_murky_draught");
			// The mistake is visible in the model: sediment and a stained label are
			// contained inside/on a fully connected bottle rather than represented by
			// loose debris around it.
			Add(m, 0.00f, -0.17f, 0.00f, 0.28f, 0.29f, 0.22f, 118, 109, 58);
			Add(m, 0.00f, 0.09f, 0.00f, 0.23f, 0.10f, 0.19f, 146, 132, 66);
			Add(m, 0.00f, 0.24f, 0.00f, 0.14f, 0.09f, 0.13f, 157, 143, 76);
			Add(m, 0.00f, 0.39f, 0.00f, 0.105f, 0.09f, 0.10f, 130, 111, 57);
			Add(m, 0.00f, 0.50f, 0.00f, 0.14f, 0.035f, 0.13f, 156, 104, 45);
			Add(m, 0.00f, 0.59f, 0.00f, 0.105f, 0.055f, 0.095f, 91, 61, 38);
			Add(m, 0.00f, -0.35f, -0.205f, 0.255f, 0.075f, 0.020f, 81, 70, 41);
			Add(m, -0.11f, -0.27f, -0.222f, 0.06f, 0.035f, 0.014f, 72, 61, 37);
			Add(m, 0.10f, -0.31f, -0.222f, 0.05f, 0.025f, 0.014f, 72, 61, 37);
			Add(m, 0.00f, -0.14f, -0.225f, 0.18f, 0.14f, 0.018f, 211, 193, 142);
			Add(m, -0.07f, -0.14f, -0.249f, 0.045f, 0.085f, 0.012f, 94, 111, 58);
			Add(m, 0.07f, -0.14f, -0.249f, 0.045f, 0.085f, 0.012f, 112, 92, 49);
			Add(m, 0.00f, -0.49f, 0.00f, 0.31f, 0.035f, 0.24f, 68, 61, 40);
			push(std::move(m));
		}
		{
			auto m = MakeModel("patchwork_ward_kit");
			Add(m, 0.00f, -0.05f, 0.00f, 0.36f, 0.31f, 0.20f, 107, 75, 57);
			Add(m, 0.00f, 0.27f, 0.00f, 0.29f, 0.055f, 0.18f, 74, 53, 43);
			Add(m, -0.25f, 0.38f, 0.00f, 0.035f, 0.15f, 0.035f, 201, 151, 59);
			Add(m, 0.25f, 0.38f, 0.00f, 0.035f, 0.15f, 0.035f, 201, 151, 59);
			Add(m, 0.00f, -0.05f, -0.22f, 0.17f, 0.17f, 0.025f, 184, 101, 61);
			Add(m, -0.09f, -0.05f, -0.255f, 0.025f, 0.12f, 0.012f, 50, 39, 34);
			Add(m, 0.09f, -0.05f, -0.255f, 0.025f, 0.12f, 0.012f, 50, 39, 34);
			Add(m, 0.00f, -0.05f, -0.258f, 0.13f, 0.025f, 0.012f, 50, 39, 34);
			push(std::move(m));
		}
		{
			auto m = MakeModel("moonpath_survey_folio");
			// A field folio with layered covers, a raised trail chart, landmark
			// studs, a compass rose and Nia's green route cord. The parts share
			// the same metre/Y-up definition used by world item previews.
			Add(m, 0.00f, 0.00f, 0.00f, 0.36f, 0.46f, 0.075f, 78, 105, 83);
			Add(m, 0.025f, 0.00f, -0.085f, 0.31f, 0.405f, 0.025f, 226, 211, 161);
			Add(m, -0.34f, 0.00f, 0.00f, 0.035f, 0.44f, 0.095f, 43, 64, 50);
			Add(m, -0.23f, 0.18f, -0.125f, 0.045f, 0.045f, 0.016f, 194, 143, 54);
			Add(m, 0.16f, 0.27f, -0.125f, 0.055f, 0.055f, 0.016f, 83, 161, 139);
			Add(m, 0.20f, -0.22f, -0.125f, 0.05f, 0.05f, 0.016f, 174, 76, 55);
			Add(m, -0.04f, 0.13f, -0.128f, 0.19f, 0.018f, 0.012f, 63, 126, 92);
			Add(m, 0.10f, -0.05f, -0.128f, 0.018f, 0.20f, 0.012f, 63, 126, 92);
			Add(m, -0.13f, -0.27f, -0.13f, 0.10f, 0.018f, 0.012f, 63, 126, 92);
			Add(m, 0.05f, -0.03f, -0.15f, 0.06f, 0.06f, 0.012f, 54, 76, 68);
			Add(m, 0.05f, -0.03f, -0.164f, 0.018f, 0.09f, 0.008f, 204, 158, 57);
			Add(m, 0.05f, -0.03f, -0.164f, 0.09f, 0.018f, 0.008f, 204, 158, 57);
			Add(m, 0.27f, 0.00f, 0.10f, 0.025f, 0.48f, 0.025f, 87, 166, 124);
			Add(m, 0.27f, -0.47f, 0.10f, 0.10f, 0.045f, 0.025f, 87, 166, 124);
			push(std::move(m));
		}
		{
			auto m = MakeModel("camp_moonleaf_broth");
			// Broad ceramic bowl, visible broth surface, leaves and a spoon all
			// physically overlap so the thumbnail never reads as floating parts.
			Add(m, 0.00f, -0.18f, 0.00f, 0.38f, 0.10f, 0.31f, 72, 92, 77);
			Add(m, 0.00f, -0.04f, 0.00f, 0.47f, 0.08f, 0.38f, 214, 191, 137);
			Add(m, -0.40f, 0.10f, 0.00f, 0.07f, 0.17f, 0.34f, 214, 191, 137);
			Add(m, 0.40f, 0.10f, 0.00f, 0.07f, 0.17f, 0.34f, 214, 191, 137);
			Add(m, 0.00f, 0.10f, 0.30f, 0.39f, 0.17f, 0.07f, 214, 191, 137);
			Add(m, 0.00f, 0.10f, -0.30f, 0.39f, 0.17f, 0.07f, 214, 191, 137);
			Add(m, 0.00f, 0.12f, 0.00f, 0.35f, 0.025f, 0.27f, 91, 144, 75);
			Add(m, -0.12f, 0.16f, -0.04f, 0.09f, 0.025f, 0.055f, 55, 117, 66);
			Add(m, 0.12f, 0.16f, 0.07f, 0.075f, 0.025f, 0.05f, 126, 172, 71);
			Add(m, 0.27f, 0.32f, -0.06f, 0.035f, 0.25f, 0.035f, 173, 181, 175);
			Add(m, 0.27f, 0.12f, -0.06f, 0.09f, 0.045f, 0.075f, 192, 200, 194);
			push(std::move(m));
		}
		{
			auto m = MakeModel("camp_slime_glaze_skewers");
			Add(m, 0.00f, -0.22f, 0.00f, 0.48f, 0.07f, 0.35f, 73, 93, 82);
			Add(m, 0.00f, -0.12f, 0.00f, 0.41f, 0.04f, 0.29f, 229, 211, 157);
			for (int row = -1; row <= 1; row += 2) {
				const float z = static_cast<float>(row) * 0.12f;
				Add(m, 0.00f, -0.01f, z, 0.47f, 0.025f, 0.025f, 144, 94, 48);
				for (int piece = -1; piece <= 1; ++piece) {
					const float x = static_cast<float>(piece) * 0.20f;
					Add(m, x, 0.05f, z, 0.085f, 0.09f, 0.085f,
						row < 0 ? 178 : 132, row < 0 ? 80 : 62, row < 0 ? 190 : 165);
					Add(m, x, 0.135f, z - 0.01f, 0.06f, 0.015f, 0.06f, 225, 127, 223);
				}
			}
			push(std::move(m));
		}
		{
			auto m = MakeModel("camp_trailguard_hunter_stew");
			Add(m, 0.00f, -0.18f, 0.00f, 0.40f, 0.22f, 0.33f, 63, 67, 65);
			Add(m, 0.00f, 0.04f, 0.00f, 0.47f, 0.06f, 0.39f, 105, 112, 108);
			Add(m, 0.00f, 0.11f, 0.00f, 0.37f, 0.025f, 0.29f, 132, 70, 36);
			Add(m, -0.18f, 0.16f, -0.05f, 0.10f, 0.06f, 0.09f, 175, 102, 50);
			Add(m, 0.12f, 0.16f, 0.08f, 0.12f, 0.06f, 0.09f, 109, 59, 37);
			Add(m, 0.24f, 0.17f, -0.11f, 0.07f, 0.035f, 0.05f, 68, 135, 70);
			Add(m, -0.05f, 0.18f, 0.13f, 0.06f, 0.035f, 0.05f, 107, 161, 71);
			Add(m, -0.55f, -0.03f, 0.00f, 0.16f, 0.055f, 0.08f, 87, 92, 89);
			Add(m, 0.55f, -0.03f, 0.00f, 0.16f, 0.055f, 0.08f, 87, 92, 89);
			Add(m, 0.26f, 0.36f, -0.12f, 0.035f, 0.24f, 0.035f, 184, 190, 185);
			Add(m, 0.26f, 0.17f, -0.12f, 0.09f, 0.045f, 0.07f, 205, 211, 207);
			push(std::move(m));
		}
		{
			auto m = MakeModel("greenfall_vanguard_license_badge");
			// Layered shield seal: every rim, rivet, sword and ribbon overlaps the
			// plaque instead of hovering in thumbnail or world preview space.
			Add(m, 0.00f, 0.00f, 0.00f, 0.34f, 0.42f, 0.075f, 101, 59, 35);
			Add(m, 0.00f, 0.02f, -0.09f, 0.28f, 0.35f, 0.025f, 202, 126, 53);
			Add(m, -0.29f, 0.04f, -0.10f, 0.045f, 0.33f, 0.018f, 236, 175, 76);
			Add(m, 0.29f, 0.04f, -0.10f, 0.045f, 0.33f, 0.018f, 236, 175, 76);
			Add(m, 0.00f, 0.34f, -0.10f, 0.25f, 0.045f, 0.018f, 236, 175, 76);
			Add(m, -0.08f, 0.00f, -0.14f, 0.035f, 0.25f, 0.018f, 224, 228, 216);
			Add(m, -0.08f, -0.19f, -0.15f, 0.12f, 0.035f, 0.02f, 76, 53, 39);
			Add(m, 0.08f, 0.00f, -0.14f, 0.035f, 0.25f, 0.018f, 224, 228, 216);
			Add(m, 0.08f, -0.19f, -0.15f, 0.12f, 0.035f, 0.02f, 76, 53, 39);
			Add(m, -0.14f, -0.45f, 0.00f, 0.11f, 0.12f, 0.035f, 154, 45, 38);
			Add(m, 0.14f, -0.45f, 0.00f, 0.11f, 0.12f, 0.035f, 154, 45, 38);
			push(std::move(m));
		}
		{
			auto m = MakeModel("greenfall_surveyor_license_badge");
			Add(m, 0.00f, 0.00f, 0.00f, 0.35f, 0.40f, 0.07f, 48, 72, 79);
			Add(m, 0.00f, 0.00f, -0.085f, 0.30f, 0.35f, 0.022f, 145, 190, 202);
			Add(m, -0.29f, 0.00f, -0.12f, 0.035f, 0.29f, 0.018f, 221, 232, 225);
			Add(m, 0.29f, 0.00f, -0.12f, 0.035f, 0.29f, 0.018f, 221, 232, 225);
			Add(m, 0.00f, -0.29f, -0.12f, 0.27f, 0.035f, 0.018f, 221, 232, 225);
			Add(m, 0.00f, 0.29f, -0.12f, 0.27f, 0.035f, 0.018f, 221, 232, 225);
			Add(m, 0.00f, 0.00f, -0.145f, 0.055f, 0.23f, 0.018f, 232, 180, 64);
			Add(m, 0.00f, 0.00f, -0.146f, 0.23f, 0.055f, 0.018f, 232, 180, 64);
			Add(m, -0.16f, 0.16f, -0.146f, 0.065f, 0.065f, 0.018f, 70, 132, 89);
			Add(m, 0.16f, -0.16f, -0.146f, 0.065f, 0.065f, 0.018f, 188, 73, 57);
			Add(m, -0.13f, -0.43f, 0.00f, 0.10f, 0.11f, 0.035f, 55, 116, 92);
			Add(m, 0.13f, -0.43f, 0.00f, 0.10f, 0.11f, 0.035f, 55, 116, 92);
			push(std::move(m));
		}
		{
			auto m = MakeModel("greenfall_quartermaster_license_badge");
			Add(m, 0.00f, 0.00f, 0.00f, 0.36f, 0.39f, 0.075f, 79, 58, 43);
			Add(m, 0.00f, 0.00f, -0.09f, 0.31f, 0.34f, 0.023f, 196, 109, 58);
			Add(m, 0.00f, -0.07f, -0.14f, 0.20f, 0.15f, 0.025f, 59, 67, 63);
			Add(m, 0.00f, 0.08f, -0.14f, 0.24f, 0.045f, 0.025f, 105, 116, 108);
			Add(m, -0.23f, 0.00f, -0.14f, 0.045f, 0.12f, 0.025f, 105, 116, 108);
			Add(m, 0.23f, 0.00f, -0.14f, 0.045f, 0.12f, 0.025f, 105, 116, 108);
			Add(m, 0.00f, 0.24f, -0.14f, 0.17f, 0.035f, 0.025f, 227, 170, 70);
			Add(m, -0.12f, -0.08f, -0.17f, 0.045f, 0.07f, 0.018f, 232, 159, 54);
			Add(m, 0.00f, -0.08f, -0.17f, 0.045f, 0.10f, 0.018f, 244, 192, 64);
			Add(m, 0.12f, -0.08f, -0.17f, 0.045f, 0.07f, 0.018f, 232, 159, 54);
			Add(m, -0.13f, -0.42f, 0.00f, 0.10f, 0.11f, 0.035f, 156, 43, 39);
			Add(m, 0.13f, -0.42f, 0.00f, 0.10f, 0.11f, 0.035f, 156, 43, 39);
			push(std::move(m));
		}
		{
			auto m = MakeModel("greenfall_hollow_bell_dispatch_record");
			// Waxed folded dispatch docket with a physically overlapping bell seal.
			Add(m, 0.00f, 0.00f, 0.00f, 0.42f, 0.31f, 0.055f, 205, 181, 129);
			Add(m, 0.00f, 0.00f, -0.070f, 0.37f, 0.26f, 0.020f, 238, 220, 171);
			Add(m, -0.29f, 0.00f, -0.095f, 0.024f, 0.23f, 0.012f, 132, 74, 43);
			Add(m, 0.29f, 0.00f, -0.095f, 0.024f, 0.23f, 0.012f, 132, 74, 43);
			Add(m, -0.08f, 0.10f, -0.105f, 0.19f, 0.020f, 0.010f, 112, 96, 68);
			Add(m, -0.03f, 0.01f, -0.105f, 0.24f, 0.018f, 0.010f, 112, 96, 68);
			Add(m, -0.10f, -0.08f, -0.105f, 0.17f, 0.018f, 0.010f, 112, 96, 68);
			Add(m, 0.21f, -0.12f, -0.118f, 0.105f, 0.105f, 0.018f, 166, 48, 42);
			Add(m, 0.21f, -0.11f, -0.143f, 0.060f, 0.052f, 0.012f, 230, 170, 54);
			Add(m, 0.21f, -0.06f, -0.145f, 0.045f, 0.020f, 0.010f, 245, 202, 88);
			Add(m, 0.21f, -0.16f, -0.145f, 0.055f, 0.018f, 0.010f, 245, 202, 88);
			push(std::move(m));
		}
		{
			auto m = MakeModel("greenfall_loan_buckler");
			// Compact metre-scale guild buckler.  The stepped oak face, steel rim,
			// boss, crossed straps and serial tag all overlap physically so the same
			// definition remains readable as an inventory thumbnail and world prop.
			Add(m, 0.00f, 0.00f, 0.00f, 0.36f, 0.36f, 0.075f, 95, 64, 42);
			Add(m, 0.00f, 0.00f, -0.085f, 0.29f, 0.29f, 0.025f, 129, 84, 49);
			Add(m, -0.31f, 0.00f, -0.10f, 0.055f, 0.25f, 0.025f, 113, 125, 128);
			Add(m, 0.31f, 0.00f, -0.10f, 0.055f, 0.25f, 0.025f, 113, 125, 128);
			Add(m, 0.00f, -0.31f, -0.10f, 0.25f, 0.055f, 0.025f, 113, 125, 128);
			Add(m, 0.00f, 0.31f, -0.10f, 0.25f, 0.055f, 0.025f, 113, 125, 128);
			Add(m, 0.00f, 0.00f, -0.145f, 0.13f, 0.13f, 0.045f, 178, 190, 190);
			Add(m, 0.00f, 0.00f, -0.195f, 0.065f, 0.065f, 0.025f, 224, 177, 68);
			Add(m, -0.23f, 0.23f, -0.145f, 0.035f, 0.035f, 0.025f, 213, 221, 216);
			Add(m, 0.23f, 0.23f, -0.145f, 0.035f, 0.035f, 0.025f, 213, 221, 216);
			Add(m, -0.23f, -0.23f, -0.145f, 0.035f, 0.035f, 0.025f, 213, 221, 216);
			Add(m, 0.23f, -0.23f, -0.145f, 0.035f, 0.035f, 0.025f, 213, 221, 216);
			Add(m, -0.14f, 0.00f, 0.10f, 0.055f, 0.25f, 0.035f, 62, 42, 31);
			Add(m, 0.14f, 0.00f, 0.10f, 0.055f, 0.25f, 0.035f, 62, 42, 31);
			Add(m, 0.00f, 0.20f, 0.11f, 0.20f, 0.045f, 0.035f, 80, 51, 34);
			Add(m, 0.18f, -0.18f, -0.16f, 0.075f, 0.055f, 0.018f, 49, 112, 91);
			push(std::move(m));
		}
		{
			auto m = MakeModel("old_ruins_maintenance_shift_record");
			// A slate-backed maintenance docket: chipped stone, luminous translated
			// rows, a physically embedded clock glyph, wax tie and field-notebook tab.
			Add(m, 0.00f, 0.00f, 0.00f, 0.39f, 0.47f, 0.070f, 54, 65, 66);
			Add(m, 0.00f, 0.00f, 0.085f, 0.34f, 0.41f, 0.022f, 113, 146, 138);
			Add(m, -0.23f, 0.23f, 0.120f, 0.070f, 0.070f, 0.018f, 58, 187, 173);
			Add(m, 0.00f, 0.23f, 0.120f, 0.070f, 0.070f, 0.018f, 58, 187, 173);
			Add(m, 0.23f, 0.23f, 0.120f, 0.070f, 0.070f, 0.018f, 58, 187, 173);
			Add(m, -0.19f, 0.06f, 0.122f, 0.12f, 0.027f, 0.014f, 202, 230, 191);
			Add(m, 0.08f, 0.06f, 0.122f, 0.14f, 0.027f, 0.014f, 202, 230, 191);
			Add(m, -0.09f, -0.07f, 0.122f, 0.22f, 0.025f, 0.014f, 183, 217, 186);
			Add(m, -0.12f, -0.21f, 0.122f, 0.17f, 0.025f, 0.014f, 183, 217, 186);
			Add(m, 0.22f, -0.20f, 0.145f, 0.105f, 0.105f, 0.020f, 139, 54, 52);
			Add(m, 0.22f, -0.20f, 0.172f, 0.055f, 0.055f, 0.012f, 236, 181, 63);
			Add(m, 0.22f, -0.15f, 0.184f, 0.014f, 0.040f, 0.010f, 245, 211, 107);
			Add(m, 0.25f, -0.20f, 0.184f, 0.035f, 0.014f, 0.010f, 245, 211, 107);
			Add(m, -0.34f, -0.28f, 0.105f, 0.055f, 0.13f, 0.020f, 191, 158, 93);
			Add(m, -0.29f, -0.37f, 0.128f, 0.08f, 0.025f, 0.014f, 225, 207, 153);
			push(std::move(m));
		}
		{
			auto m = MakeModel("wild_forest_moonhorn_care_tag");
			// Bite-notched leather clinic tag. Layered hide panels, stitched rim,
			// moonhorn portrait, herb clasp and tooth-signed corner remain legible
			// through the shared thumbnail atlas instead of becoming a text-only token.
			Add(m, -0.20f, 0.00f, 0.00f, 0.21f, 0.40f, 0.055f, 121, 78, 49);
			Add(m, 0.20f, 0.10f, 0.00f, 0.19f, 0.30f, 0.055f, 121, 78, 49);
			Add(m, 0.00f, 0.35f, 0.00f, 0.39f, 0.055f, 0.060f, 151, 104, 61);
			Add(m, -0.08f, -0.35f, 0.00f, 0.31f, 0.055f, 0.060f, 151, 104, 61);
			Add(m, -0.24f, 0.02f, -0.070f, 0.030f, 0.29f, 0.016f, 218, 188, 119);
			Add(m, 0.05f, 0.30f, -0.070f, 0.25f, 0.025f, 0.016f, 218, 188, 119);
			Add(m, -0.05f, -0.29f, -0.070f, 0.23f, 0.025f, 0.016f, 218, 188, 119);
			Add(m, -0.02f, 0.02f, -0.085f, 0.16f, 0.13f, 0.020f, 95, 170, 145);
			Add(m, -0.16f, -0.12f, -0.090f, 0.075f, 0.13f, 0.018f, 73, 132, 113);
			Add(m, 0.12f, -0.12f, -0.090f, 0.075f, 0.13f, 0.018f, 73, 132, 113);
			Add(m, -0.09f, 0.19f, -0.100f, 0.045f, 0.12f, 0.016f, 198, 226, 204);
			Add(m, 0.09f, 0.19f, -0.100f, 0.045f, 0.12f, 0.016f, 198, 226, 204);
			Add(m, -0.02f, 0.04f, -0.110f, 0.030f, 0.030f, 0.014f, 37, 57, 53);
			Add(m, 0.30f, -0.16f, -0.100f, 0.055f, 0.13f, 0.020f, 227, 220, 182);
			Add(m, 0.30f, -0.28f, -0.110f, 0.080f, 0.045f, 0.018f, 240, 232, 194);
			Add(m, -0.30f, 0.47f, 0.02f, 0.035f, 0.12f, 0.035f, 77, 149, 83);
			Add(m, -0.21f, 0.53f, 0.02f, 0.10f, 0.045f, 0.055f, 92, 176, 96);
			push(std::move(m));
		}
		{
			auto m = MakeModel("wild_forest_ley_spark_license");
			// A rolled field license with two wooden spindles, purple ley seal,
			// three exam marks and a deliberately visible scorch-signed corner.
			Add(m, 0.00f, 0.00f, 0.00f, 0.34f, 0.43f, 0.045f, 220, 207, 160);
			Add(m, 0.00f, 0.00f, -0.055f, 0.29f, 0.37f, 0.020f, 238, 226, 184);
			Add(m, -0.39f, 0.00f, 0.00f, 0.065f, 0.49f, 0.065f, 92, 57, 38);
			Add(m, 0.39f, 0.00f, 0.00f, 0.065f, 0.49f, 0.065f, 92, 57, 38);
			Add(m, 0.00f, 0.13f, -0.095f, 0.15f, 0.15f, 0.018f, 100, 67, 180);
			Add(m, 0.00f, 0.13f, -0.120f, 0.075f, 0.075f, 0.012f, 188, 147, 242);
			Add(m, -0.13f, 0.13f, -0.126f, 0.025f, 0.025f, 0.010f, 98, 213, 226);
			Add(m, 0.13f, 0.13f, -0.126f, 0.025f, 0.025f, 0.010f, 98, 213, 226);
			Add(m, 0.00f, -0.12f, -0.105f, 0.22f, 0.018f, 0.012f, 94, 82, 70);
			Add(m, 0.00f, -0.22f, -0.105f, 0.18f, 0.018f, 0.012f, 94, 82, 70);
			Add(m, -0.17f, 0.33f, -0.110f, 0.035f, 0.035f, 0.012f, 75, 226, 202);
			Add(m, 0.00f, 0.33f, -0.110f, 0.035f, 0.035f, 0.012f, 75, 226, 202);
			Add(m, 0.17f, 0.33f, -0.110f, 0.035f, 0.035f, 0.012f, 75, 226, 202);
			Add(m, 0.27f, -0.31f, -0.112f, 0.09f, 0.10f, 0.015f, 78, 36, 45);
			Add(m, 0.30f, -0.35f, -0.132f, 0.035f, 0.040f, 0.010f, 236, 96, 54);
			push(std::move(m));
		}
		{
			auto m = MakeModel("greenfall_south_lane_halfhouse_deed");
			// A timber-backed deed whose house silhouette and three repair seals remain
			// readable in the shared atlas. Two bright seals overlap the paper while
			// one dark seal records the defect the maintenance budget left behind.
			Add(m, 0.00f, 0.00f, 0.04f, 0.40f, 0.46f, 0.055f, 102, 65, 39);
			Add(m, 0.00f, 0.00f, -0.03f, 0.35f, 0.41f, 0.022f, 235, 218, 166);
			Add(m, -0.35f, 0.00f, 0.02f, 0.045f, 0.45f, 0.070f, 70, 43, 28);
			Add(m, 0.35f, 0.00f, 0.02f, 0.045f, 0.45f, 0.070f, 70, 43, 28);
			// House body, roof and door emblem.
			Add(m, 0.00f, 0.02f, -0.085f, 0.20f, 0.15f, 0.016f, 111, 83, 56);
			Add(m, -0.10f, 0.20f, -0.088f, 0.17f, 0.045f, 0.016f, 48, 145, 168);
			Add(m, 0.10f, 0.20f, -0.088f, 0.17f, 0.045f, 0.016f, 48, 145, 168);
			Add(m, 0.06f, -0.04f, -0.108f, 0.055f, 0.11f, 0.012f, 50, 82, 72);
			// Roof, hearth and lock seals; the black square is the intentionally
			// unrepaired third feature printed into the contract.
			Add(m, -0.20f, -0.27f, -0.105f, 0.070f, 0.070f, 0.016f, 57, 180, 205);
			Add(m, 0.00f, -0.27f, -0.105f, 0.070f, 0.070f, 0.016f, 233, 119, 48);
			Add(m, 0.20f, -0.27f, -0.105f, 0.070f, 0.070f, 0.016f, 55, 124, 96);
			Add(m, 0.20f, -0.27f, -0.125f, 0.028f, 0.028f, 0.010f, 30, 32, 31);
			Add(m, 0.25f, 0.34f, -0.105f, 0.075f, 0.075f, 0.018f, 151, 49, 44);
			Add(m, 0.25f, 0.34f, -0.128f, 0.038f, 0.038f, 0.010f, 235, 181, 68);
			push(std::move(m));
		}
		{
			auto m = MakeModel("old_ruins_unidentified_roadblade_core");
			// The relic is a complete, usable silhouette even before appraisal: a wrapped
			// roadblade whose cloudy iron, three attached seal bands and amber core make
			// "unknown state" readable without scattering decorative cubes around it.
			Add(m, 0.00f, 0.30f, 0.00f, 0.105f, 0.55f, 0.040f, 78, 86, 91);
			Add(m, -0.070f, 0.30f, -0.050f, 0.032f, 0.50f, 0.018f, 121, 133, 137);
			Add(m, 0.078f, 0.30f, -0.050f, 0.025f, 0.50f, 0.018f, 49, 55, 59);
			Add(m, 0.00f, 0.91f, 0.00f, 0.065f, 0.075f, 0.036f, 153, 163, 164);
			Add(m, 0.00f, -0.30f, 0.00f, 0.33f, 0.055f, 0.075f, 68, 49, 40);
			Add(m, 0.00f, -0.57f, 0.00f, 0.070f, 0.23f, 0.060f, 77, 52, 40);
			Add(m, 0.00f, -0.57f, -0.070f, 0.078f, 0.045f, 0.018f, 177, 132, 55);
			Add(m, 0.00f, -0.78f, 0.00f, 0.12f, 0.070f, 0.080f, 53, 46, 43);
			Add(m, 0.00f, -0.05f, -0.070f, 0.13f, 0.045f, 0.025f, 113, 67, 48);
			Add(m, 0.00f, 0.30f, -0.070f, 0.13f, 0.045f, 0.025f, 113, 67, 48);
			Add(m, 0.00f, 0.65f, -0.070f, 0.13f, 0.045f, 0.025f, 113, 67, 48);
			Add(m, 0.00f, 0.30f, -0.105f, 0.045f, 0.080f, 0.018f, 224, 159, 55);
			push(std::move(m));
		}
		{
			auto m = MakeModel("old_ruins_bound_roadblade");
			// Altar-bound trial blade: dark iron remains continuous from pommel to tip;
			// violet oath rails and two amber tally studs are fixed to its centre ridge.
			Add(m, 0.00f, 0.31f, 0.00f, 0.105f, 0.57f, 0.040f, 66, 64, 82);
			Add(m, -0.070f, 0.31f, -0.050f, 0.030f, 0.52f, 0.018f, 133, 112, 181);
			Add(m, 0.070f, 0.31f, -0.050f, 0.030f, 0.52f, 0.018f, 91, 72, 136);
			Add(m, 0.00f, 0.93f, 0.00f, 0.060f, 0.070f, 0.035f, 190, 164, 224);
			Add(m, 0.00f, -0.30f, 0.00f, 0.34f, 0.055f, 0.075f, 91, 70, 44);
			Add(m, 0.00f, -0.57f, 0.00f, 0.072f, 0.23f, 0.060f, 74, 49, 37);
			Add(m, 0.00f, -0.79f, 0.00f, 0.13f, 0.070f, 0.080f, 71, 53, 87);
			Add(m, 0.00f, -0.03f, -0.077f, 0.058f, 0.058f, 0.020f, 231, 166, 52);
			Add(m, 0.00f, 0.28f, -0.077f, 0.058f, 0.058f, 0.020f, 231, 166, 52);
			Add(m, 0.00f, 0.59f, -0.077f, 0.030f, 0.16f, 0.020f, 177, 132, 222);
			push(std::move(m));
		}
		{
			auto m = MakeModel("ironford_oathground_roadblade");
			// Skyforge appraisal: broad blue-steel faces, a bright central fuller and a
			// reinforced gold crossguard communicate the dependable, no-surprise route.
			Add(m, 0.00f, 0.31f, 0.00f, 0.115f, 0.57f, 0.045f, 110, 145, 168);
			Add(m, -0.082f, 0.31f, -0.052f, 0.028f, 0.52f, 0.018f, 193, 216, 226);
			Add(m, 0.082f, 0.31f, -0.052f, 0.028f, 0.52f, 0.018f, 61, 91, 116);
			Add(m, 0.00f, 0.31f, -0.067f, 0.022f, 0.48f, 0.018f, 218, 232, 235);
			Add(m, 0.00f, 0.94f, 0.00f, 0.068f, 0.075f, 0.038f, 221, 235, 239);
			Add(m, 0.00f, -0.30f, 0.00f, 0.36f, 0.060f, 0.082f, 203, 151, 48);
			Add(m, -0.29f, -0.30f, 0.00f, 0.075f, 0.10f, 0.082f, 155, 105, 34);
			Add(m, 0.29f, -0.30f, 0.00f, 0.075f, 0.10f, 0.082f, 155, 105, 34);
			Add(m, 0.00f, -0.57f, 0.00f, 0.074f, 0.23f, 0.064f, 87, 56, 36);
			Add(m, 0.00f, -0.57f, -0.072f, 0.082f, 0.040f, 0.018f, 224, 178, 65);
			Add(m, 0.00f, -0.80f, 0.00f, 0.14f, 0.075f, 0.085f, 182, 129, 38);
			push(std::move(m));
		}
		{
			auto m = MakeModel("moonleaf_echo_roadblade");
			// Moonleaf appraisal: pale metal encloses a green reagent channel. The leaf
			// shoulders and violet phial-pommel are attached weapon parts, not floaters.
			Add(m, 0.00f, 0.31f, 0.00f, 0.108f, 0.57f, 0.042f, 149, 181, 165);
			Add(m, -0.075f, 0.31f, -0.050f, 0.030f, 0.52f, 0.018f, 207, 226, 210);
			Add(m, 0.075f, 0.31f, -0.050f, 0.030f, 0.52f, 0.018f, 63, 127, 104);
			Add(m, 0.00f, 0.31f, -0.070f, 0.026f, 0.49f, 0.020f, 82, 211, 155);
			Add(m, 0.00f, 0.94f, 0.00f, 0.063f, 0.075f, 0.036f, 215, 235, 218);
			Add(m, 0.00f, -0.30f, 0.00f, 0.34f, 0.058f, 0.078f, 78, 121, 79);
			Add(m, -0.27f, -0.23f, -0.010f, 0.095f, 0.11f, 0.070f, 116, 176, 91);
			Add(m, 0.27f, -0.23f, -0.010f, 0.095f, 0.11f, 0.070f, 116, 176, 91);
			Add(m, 0.00f, -0.57f, 0.00f, 0.072f, 0.23f, 0.062f, 70, 48, 42);
			Add(m, 0.00f, -0.78f, 0.00f, 0.13f, 0.10f, 0.085f, 104, 67, 151);
			Add(m, 0.00f, -0.78f, -0.095f, 0.070f, 0.055f, 0.020f, 210, 129, 226);
			push(std::move(m));
		}
		{
			auto m = MakeModel("old_ruins_bloodproof_roadblade");
			// Completed field proof: blackened iron, an ember fuller and two inset kill
			// notches. Every mark is embedded in the blade so the silhouette stays solid.
			Add(m, 0.00f, 0.31f, 0.00f, 0.112f, 0.57f, 0.045f, 62, 55, 57);
			Add(m, -0.080f, 0.31f, -0.052f, 0.028f, 0.52f, 0.018f, 128, 75, 68);
			Add(m, 0.080f, 0.31f, -0.052f, 0.028f, 0.52f, 0.018f, 31, 30, 34);
			Add(m, 0.00f, 0.31f, -0.072f, 0.025f, 0.49f, 0.020f, 218, 73, 49);
			Add(m, 0.00f, 0.94f, 0.00f, 0.064f, 0.075f, 0.038f, 167, 77, 64);
			Add(m, 0.00f, -0.30f, 0.00f, 0.35f, 0.060f, 0.082f, 89, 49, 42);
			Add(m, 0.00f, -0.57f, 0.00f, 0.074f, 0.23f, 0.064f, 55, 37, 34);
			Add(m, 0.00f, -0.57f, -0.073f, 0.083f, 0.040f, 0.018f, 151, 60, 48);
			Add(m, 0.00f, -0.80f, 0.00f, 0.14f, 0.075f, 0.086f, 84, 43, 42);
			Add(m, -0.065f, 0.05f, -0.098f, 0.030f, 0.060f, 0.014f, 244, 150, 75);
			Add(m, 0.065f, 0.05f, -0.098f, 0.030f, 0.060f, 0.014f, 244, 150, 75);
			push(std::move(m));
		}
		{
			auto m = MakeModel("old_ruins_scarred_roadblade");
			// Failed trial result: still one honest weapon, with a riveted repair plate,
			// chipped tip and ash-stained grip. Failure changes play; it does not delete loot.
			Add(m, 0.00f, 0.27f, 0.00f, 0.105f, 0.53f, 0.045f, 82, 72, 68);
			Add(m, -0.072f, 0.27f, -0.052f, 0.030f, 0.47f, 0.018f, 124, 104, 91);
			Add(m, 0.075f, 0.23f, -0.052f, 0.027f, 0.43f, 0.018f, 48, 44, 43);
			Add(m, -0.025f, 0.85f, 0.00f, 0.070f, 0.085f, 0.038f, 105, 88, 78);
			Add(m, 0.00f, -0.30f, 0.00f, 0.33f, 0.058f, 0.078f, 83, 61, 48);
			Add(m, 0.00f, -0.57f, 0.00f, 0.072f, 0.23f, 0.062f, 61, 44, 37);
			Add(m, 0.00f, -0.80f, 0.00f, 0.13f, 0.075f, 0.083f, 65, 52, 47);
			Add(m, 0.00f, 0.25f, -0.080f, 0.13f, 0.18f, 0.022f, 105, 73, 52);
			Add(m, -0.085f, 0.10f, -0.108f, 0.024f, 0.024f, 0.012f, 189, 155, 97);
			Add(m, 0.085f, 0.10f, -0.108f, 0.024f, 0.024f, 0.012f, 189, 155, 97);
			Add(m, -0.085f, 0.38f, -0.108f, 0.024f, 0.024f, 0.012f, 189, 155, 97);
			Add(m, 0.085f, 0.38f, -0.108f, 0.024f, 0.024f, 0.012f, 189, 155, 97);
			push(std::move(m));
		}
		{
			auto m = MakeModel("wild_forest_rain_ruined_trailguard_roster");
			// A hand-sized, water-swollen field ledger. Covers, pages, spine, straps,
			// corner guards, title plate and ink rows all overlap their supports: the
			// thumbnail reads as one battered object, never a cloud of floating marks.
			Add(m, 0.00f, 0.00f, 0.00f, 0.38f, 0.49f, 0.070f, 78, 52, 35);
			Add(m, 0.015f, 0.00f, -0.082f, 0.345f, 0.445f, 0.020f, 210, 195, 150);
			Add(m, -0.34f, 0.00f, -0.010f, 0.055f, 0.49f, 0.082f, 54, 36, 28);
			Add(m, 0.00f, 0.29f, -0.116f, 0.38f, 0.055f, 0.022f, 116, 69, 42);
			Add(m, 0.00f, -0.25f, -0.116f, 0.38f, 0.055f, 0.022f, 116, 69, 42);
			Add(m, -0.23f, 0.00f, -0.139f, 0.045f, 0.43f, 0.018f, 132, 82, 46);
			Add(m, 0.00f, 0.10f, -0.142f, 0.145f, 0.075f, 0.018f, 178, 139, 63);
			Add(m, -0.01f, 0.10f, -0.164f, 0.095f, 0.022f, 0.010f, 68, 58, 50);
			for (int row = 0; row < 5; ++row) {
				Add(m, 0.075f, 0.15f - static_cast<float>(row) * 0.075f, -0.132f,
					0.19f - static_cast<float>(row % 2) * 0.035f, 0.012f, 0.010f,
					64, 70, 65);
			}
			Add(m, -0.33f, 0.43f, -0.105f, 0.060f, 0.060f, 0.025f, 173, 125, 48);
			Add(m, 0.33f, 0.43f, -0.105f, 0.060f, 0.060f, 0.025f, 173, 125, 48);
			Add(m, -0.33f, -0.43f, -0.105f, 0.060f, 0.060f, 0.025f, 173, 125, 48);
			Add(m, 0.33f, -0.43f, -0.105f, 0.060f, 0.060f, 0.025f, 173, 125, 48);
			Add(m, 0.25f, -0.32f, -0.140f, 0.070f, 0.085f, 0.016f, 86, 128, 118);
			push(std::move(m));
		}
		{
			auto m = MakeModel("greenfall_moonleaf_trout");
			// One connected horizontal silhouette: overlapping body bands taper into the
			// head and tail, while leaf fins are socketed into the body instead of floating.
			Add(m, 0.00f, 0.00f, 0.00f, 0.39f, 0.22f, 0.16f, 88, 166, 132);
			Add(m, 0.34f, 0.00f, 0.00f, 0.22f, 0.18f, 0.145f, 112, 190, 150);
			Add(m, 0.53f, 0.00f, 0.00f, 0.13f, 0.13f, 0.12f, 151, 213, 174);
			Add(m, -0.39f, 0.00f, 0.00f, 0.14f, 0.14f, 0.12f, 68, 135, 111);
			Add(m, -0.58f, 0.10f, 0.00f, 0.17f, 0.12f, 0.075f, 71, 148, 114);
			Add(m, -0.58f, -0.10f, 0.00f, 0.17f, 0.12f, 0.075f, 63, 128, 105);
			Add(m, -0.03f, 0.22f, 0.00f, 0.16f, 0.09f, 0.075f, 107, 194, 126);
			Add(m, 0.04f, -0.20f, 0.00f, 0.13f, 0.08f, 0.07f, 74, 151, 104);
			Add(m, 0.51f, 0.055f, -0.115f, 0.035f, 0.035f, 0.025f, 24, 34, 31);
			Add(m, 0.61f, -0.045f, -0.105f, 0.06f, 0.018f, 0.016f, 48, 82, 66);
			push(std::move(m));
		}
		{
			auto m = MakeModel("greenfall_glassback_carp");
			Add(m, -0.02f, 0.00f, 0.00f, 0.43f, 0.29f, 0.19f, 76, 132, 136);
			Add(m, 0.36f, 0.00f, 0.00f, 0.24f, 0.23f, 0.17f, 99, 160, 154);
			Add(m, 0.56f, 0.00f, 0.00f, 0.13f, 0.16f, 0.13f, 132, 184, 170);
			Add(m, -0.42f, 0.00f, 0.00f, 0.14f, 0.17f, 0.14f, 59, 108, 116);
			Add(m, -0.61f, 0.14f, 0.00f, 0.18f, 0.15f, 0.085f, 57, 117, 124);
			Add(m, -0.61f, -0.14f, 0.00f, 0.18f, 0.15f, 0.085f, 48, 96, 108);
			// The pale glass ridge overlaps the broad back from head to tail root.
			for (int ridge = -2; ridge <= 2; ++ridge) {
				Add(m, static_cast<float>(ridge) * 0.15f, 0.285f, 0.00f,
					0.09f, 0.065f, 0.10f, 157, 225, 217);
			}
			Add(m, 0.02f, -0.27f, 0.00f, 0.18f, 0.10f, 0.08f, 68, 125, 117);
			Add(m, 0.55f, 0.07f, -0.13f, 0.038f, 0.038f, 0.025f, 22, 31, 34);
			Add(m, 0.66f, -0.05f, -0.10f, 0.07f, 0.02f, 0.02f, 63, 84, 74);
			push(std::move(m));
		}
		{
			auto m = MakeModel("greenfall_tollkeeper_eel");
			// A segmented, overlapping eel body gives a long curve without disconnected
			// beads; copper toll stripes are inset into the same continuous silhouette.
			for (int segment = -4; segment <= 3; ++segment) {
				const float x = static_cast<float>(segment) * 0.14f;
				const float y = 0.055f * std::sin(static_cast<float>(segment + 4) * 0.82f);
				const float half = 0.105f - static_cast<float>((std::max)(0, -segment - 1)) * 0.008f;
				Add(m, x, y, 0.00f, 0.105f, half, half * 0.78f, 63, 103, 89);
				if ((segment & 1) == 0) Add(m, x, y, -half * 0.79f, 0.035f, half * 0.92f, 0.018f, 196, 126, 52);
			}
			Add(m, 0.54f, 0.02f, 0.00f, 0.19f, 0.15f, 0.115f, 82, 124, 99);
			Add(m, 0.70f, 0.02f, 0.00f, 0.10f, 0.11f, 0.095f, 108, 143, 109);
			Add(m, -0.65f, 0.07f, 0.00f, 0.15f, 0.10f, 0.065f, 47, 82, 79);
			Add(m, -0.76f, 0.13f, 0.00f, 0.10f, 0.08f, 0.05f, 44, 78, 75);
			Add(m, 0.69f, 0.065f, -0.09f, 0.032f, 0.032f, 0.022f, 18, 26, 24);
			Add(m, 0.77f, -0.035f, -0.07f, 0.05f, 0.018f, 0.016f, 53, 68, 57);
			Add(m, 0.30f, -0.12f, 0.00f, 0.15f, 0.07f, 0.055f, 176, 103, 44);
			push(std::move(m));
		}
		{
			auto m = MakeModel("ironford_forge_cant_license");
			// A thick brass registry plate with a dark iron frame, central anvil,
			// three connected work-mark studs, and a green acceptance bar.
			Add(m, 0.00f, 0.00f, 0.00f, 0.42f, 0.30f, 0.055f, 75, 61, 49);
			Add(m, 0.00f, 0.00f, 0.065f, 0.36f, 0.24f, 0.025f, 210, 158, 56);
			Add(m, 0.00f, -0.02f, 0.100f, 0.18f, 0.07f, 0.018f, 55, 63, 68);
			Add(m, 0.00f, 0.08f, 0.100f, 0.10f, 0.07f, 0.018f, 66, 75, 80);
			Add(m, 0.00f, -0.13f, 0.100f, 0.07f, 0.05f, 0.018f, 47, 54, 58);
			for (int i = -1; i <= 1; ++i) {
				Add(m, static_cast<float>(i) * 0.22f, 0.20f, 0.102f,
					0.045f, 0.045f, 0.016f, 230, 199, 91);
			}
			Add(m, 0.00f, -0.23f, 0.102f, 0.28f, 0.025f, 0.016f, 60, 146, 104);
			Add(m, -0.36f, 0.00f, 0.01f, 0.055f, 0.31f, 0.075f, 46, 50, 53);
			Add(m, 0.36f, 0.00f, 0.01f, 0.055f, 0.31f, 0.075f, 46, 50, 53);
			push(std::move(m));
		}
		{
			auto m = MakeModel("ironford_provisional_work_chit");
			// A folded work chit clamped to an iron backing. The blue cross-band and
			// single amber error rivet communicate supervised status without text.
			Add(m, 0.00f, 0.00f, 0.00f, 0.38f, 0.43f, 0.045f, 67, 62, 57);
			Add(m, 0.00f, 0.00f, 0.055f, 0.32f, 0.37f, 0.022f, 219, 205, 159);
			Add(m, 0.00f, 0.00f, 0.087f, 0.055f, 0.36f, 0.016f, 71, 122, 166);
			Add(m, 0.00f, 0.04f, 0.087f, 0.30f, 0.045f, 0.016f, 71, 122, 166);
			Add(m, -0.19f, 0.22f, 0.092f, 0.055f, 0.055f, 0.017f, 219, 139, 49);
			Add(m, 0.15f, 0.24f, 0.087f, 0.12f, 0.018f, 0.014f, 79, 74, 62);
			Add(m, 0.11f, -0.15f, 0.087f, 0.15f, 0.018f, 0.014f, 79, 74, 62);
			Add(m, -0.32f, 0.34f, 0.01f, 0.06f, 0.07f, 0.065f, 157, 111, 47);
			Add(m, 0.32f, -0.34f, 0.01f, 0.06f, 0.07f, 0.065f, 157, 111, 47);
			push(std::move(m));
		}
		{
			auto m = MakeModel("ironford_furnace_feed_auditor_tag");
			// A deliberately embarrassing red iron tag: furnace mouth, cargo tooth,
			// and two error bolts are all socketed into one heavy plate.
			Add(m, 0.00f, -0.02f, 0.00f, 0.39f, 0.34f, 0.070f, 56, 49, 46);
			Add(m, 0.00f, -0.02f, 0.082f, 0.32f, 0.27f, 0.025f, 151, 57, 43);
			Add(m, 0.00f, -0.06f, 0.114f, 0.20f, 0.14f, 0.018f, 35, 31, 29);
			Add(m, 0.00f, -0.02f, 0.135f, 0.13f, 0.07f, 0.014f, 231, 116, 44);
			Add(m, -0.08f, 0.05f, 0.145f, 0.045f, 0.06f, 0.012f, 241, 171, 51);
			Add(m, 0.08f, 0.05f, 0.145f, 0.045f, 0.06f, 0.012f, 241, 171, 51);
			Add(m, -0.23f, 0.22f, 0.120f, 0.065f, 0.065f, 0.018f, 230, 75, 57);
			Add(m, 0.23f, 0.22f, 0.120f, 0.065f, 0.065f, 0.018f, 230, 75, 57);
			Add(m, 0.00f, -0.26f, 0.120f, 0.24f, 0.025f, 0.016f, 222, 175, 61);
			Add(m, 0.00f, 0.38f, 0.00f, 0.09f, 0.08f, 0.08f, 80, 68, 54);
			Add(m, 0.00f, 0.49f, 0.00f, 0.035f, 0.08f, 0.035f, 190, 144, 53);
			push(std::move(m));
		}
		{
			auto m = MakeModel("old_ruins_resonant_ore");
			// Overlapping crystal blocks form one grounded chunk; cyan veins are inset
			// into the dark host rock instead of floating around it.
			Add(m, 0.00f, -0.12f, 0.00f, 0.38f, 0.22f, 0.28f, 58, 65, 72);
			Add(m, -0.23f, 0.09f, 0.00f, 0.18f, 0.25f, 0.18f, 73, 91, 103);
			Add(m, 0.08f, 0.14f, 0.02f, 0.17f, 0.31f, 0.17f, 74, 169, 189);
			Add(m, 0.28f, 0.05f, -0.02f, 0.15f, 0.23f, 0.16f, 91, 196, 209);
			Add(m, 0.05f, 0.35f, 0.00f, 0.09f, 0.15f, 0.09f, 159, 234, 236);
			Add(m, -0.08f, -0.13f, -0.295f, 0.24f, 0.045f, 0.018f, 92, 213, 221);
			push(std::move(m));
		}
		{
			auto m = MakeModel("old_ruins_echoiron_trail_pick");
			// A connected field pick: leather-wrapped ash handle enters a steel collar,
			// then a broad asymmetric head. Every crystal/rivet overlaps its socket.
			Add(m, 0.00f, -0.19f, 0.00f, 0.075f, 0.62f, 0.075f, 112, 70, 39);
			Add(m, 0.00f, -0.42f, -0.078f, 0.085f, 0.20f, 0.022f, 66, 48, 39);
			Add(m, 0.00f, 0.40f, 0.00f, 0.13f, 0.13f, 0.105f, 88, 102, 111);
			Add(m, -0.27f, 0.47f, 0.00f, 0.30f, 0.105f, 0.095f, 111, 135, 146);
			Add(m, 0.29f, 0.47f, 0.00f, 0.31f, 0.085f, 0.075f, 151, 174, 180);
			Add(m, -0.54f, 0.47f, 0.00f, 0.10f, 0.055f, 0.050f, 180, 201, 205);
			Add(m, 0.56f, 0.47f, 0.00f, 0.09f, 0.050f, 0.045f, 201, 216, 216);
			Add(m, 0.13f, 0.47f, -0.10f, 0.10f, 0.075f, 0.025f, 69, 208, 218);
			Add(m, 0.13f, 0.47f, -0.13f, 0.035f, 0.035f, 0.018f, 178, 244, 238);
			Add(m, 0.00f, -0.79f, 0.00f, 0.11f, 0.065f, 0.10f, 73, 79, 82);
			push(std::move(m));
		}
		{
			auto m = MakeModel("old_ruins_echoiron_load_frame");
			// Full harness silhouette: two rails join three crossbars, the bottom shelf,
			// padded back plate, shoulder straps, and an echo-iron locking brace.
			Add(m, -0.29f, 0.00f, 0.00f, 0.075f, 0.62f, 0.075f, 77, 91, 98);
			Add(m, 0.29f, 0.00f, 0.00f, 0.075f, 0.62f, 0.075f, 77, 91, 98);
			Add(m, 0.00f, 0.50f, 0.00f, 0.36f, 0.070f, 0.075f, 102, 120, 126);
			Add(m, 0.00f, 0.00f, 0.00f, 0.33f, 0.065f, 0.075f, 90, 107, 113);
			Add(m, 0.00f, -0.50f, 0.00f, 0.36f, 0.075f, 0.085f, 102, 120, 126);
			Add(m, 0.00f, -0.61f, 0.12f, 0.43f, 0.065f, 0.20f, 67, 78, 82);
			Add(m, 0.00f, 0.02f, -0.09f, 0.24f, 0.40f, 0.050f, 102, 70, 48);
			Add(m, -0.19f, 0.02f, -0.17f, 0.075f, 0.46f, 0.030f, 164, 111, 55);
			Add(m, 0.19f, 0.02f, -0.17f, 0.075f, 0.46f, 0.030f, 164, 111, 55);
			Add(m, 0.00f, 0.23f, -0.20f, 0.27f, 0.070f, 0.025f, 65, 204, 215);
			Add(m, 0.00f, 0.23f, -0.23f, 0.055f, 0.050f, 0.018f, 174, 241, 235);
			Add(m, -0.29f, -0.62f, 0.18f, 0.075f, 0.075f, 0.14f, 55, 64, 68);
			Add(m, 0.29f, -0.62f, 0.18f, 0.075f, 0.075f, 0.14f, 55, 64, 68);
			push(std::move(m));
		}

		return models;
	}

	const std::vector<IsekaiItemVisualDefinition>& Models() {
		static const std::vector<IsekaiItemVisualDefinition> models = BuildModels();
		return models;
	}

	ProjectedVertex Project(const Vec3& value) {
		constexpr float yaw = -0.68f;
		constexpr float pitch = 0.48f;
		const float yawX = std::cos(yaw) * value.x + std::sin(yaw) * value.z;
		const float yawZ = -std::sin(yaw) * value.x + std::cos(yaw) * value.z;
		ProjectedVertex result = {};
		result.x = yawX;
		result.y = -(std::cos(pitch) * value.y - std::sin(pitch) * yawZ);
		result.depth = std::sin(pitch) * value.y + std::cos(pitch) * yawZ;
		return result;
	}

	float Edge(float ax, float ay, float bx, float by, float px, float py) {
		return (px - ax) * (by - ay) - (py - ay) * (bx - ax);
	}

	void RasterizeTriangle(const Triangle& triangle, int tileX, int tileY, float scale,
		float offsetX, float offsetY, std::vector<float>& depth,
		std::vector<uint8_t>& pixels) {
		const float ax = static_cast<float>(tileX) + offsetX + triangle.a.x * scale;
		const float ay = static_cast<float>(tileY) + offsetY + triangle.a.y * scale;
		const float bx = static_cast<float>(tileX) + offsetX + triangle.b.x * scale;
		const float by = static_cast<float>(tileY) + offsetY + triangle.b.y * scale;
		const float cx = static_cast<float>(tileX) + offsetX + triangle.c.x * scale;
		const float cy = static_cast<float>(tileY) + offsetY + triangle.c.y * scale;
		const float area = Edge(ax, ay, bx, by, cx, cy);
		if (std::abs(area) < 0.0001f) return;
		const int minX = (std::max)(tileX + 5, static_cast<int>(std::floor((std::min)({ ax, bx, cx }))));
		const int maxX = (std::min)(tileX + kTileSize - 6, static_cast<int>(std::ceil((std::max)({ ax, bx, cx }))));
		const int minY = (std::max)(tileY + 5, static_cast<int>(std::floor((std::min)({ ay, by, cy }))));
		const int maxY = (std::min)(tileY + kTileSize - 6, static_cast<int>(std::ceil((std::max)({ ay, by, cy }))));
		for (int y = minY; y <= maxY; ++y) {
			for (int x = minX; x <= maxX; ++x) {
				const float px = static_cast<float>(x) + 0.5f;
				const float py = static_cast<float>(y) + 0.5f;
				const float wa = Edge(bx, by, cx, cy, px, py) / area;
				const float wb = Edge(cx, cy, ax, ay, px, py) / area;
				const float wc = 1.0f - wa - wb;
				if (wa < -0.001f || wb < -0.001f || wc < -0.001f) continue;
				const float z = wa * triangle.a.depth + wb * triangle.b.depth + wc * triangle.c.depth;
				const int localX = x - tileX;
				const int localY = y - tileY;
				const size_t depthIndex = static_cast<size_t>(localY) * kTileSize + static_cast<size_t>(localX);
				if (z <= depth[depthIndex]) continue;
				depth[depthIndex] = z;
				const size_t pixel = (static_cast<size_t>(y) * kAtlasSize + static_cast<size_t>(x)) * 4u;
				pixels[pixel + 0u] = triangle.red;
				pixels[pixel + 1u] = triangle.green;
				pixels[pixel + 2u] = triangle.blue;
				pixels[pixel + 3u] = 255u;
			}
		}
	}

	std::vector<Triangle> BuildTriangles(const IsekaiItemVisualDefinition& model) {
		std::vector<Triangle> triangles;
		triangles.reserve(model.parts.size() * 12u);
		constexpr int faceIndices[6][4] = {
			{ 0, 1, 3, 2 }, { 4, 6, 7, 5 }, { 0, 4, 5, 1 },
			{ 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 5, 7, 3 }
		};
		constexpr float shade[6] = { 0.72f, 1.00f, 0.84f, 0.93f, 0.65f, 0.80f };
		for (const IsekaiItemVisualPart& part : model.parts) {
			const std::array<Vec3, 8> corners = {{
				{ part.centerXMetres - part.halfXMetres, part.centerYMetres - part.halfYMetres, part.centerZMetres - part.halfZMetres },
				{ part.centerXMetres + part.halfXMetres, part.centerYMetres - part.halfYMetres, part.centerZMetres - part.halfZMetres },
				{ part.centerXMetres - part.halfXMetres, part.centerYMetres + part.halfYMetres, part.centerZMetres - part.halfZMetres },
				{ part.centerXMetres + part.halfXMetres, part.centerYMetres + part.halfYMetres, part.centerZMetres - part.halfZMetres },
				{ part.centerXMetres - part.halfXMetres, part.centerYMetres - part.halfYMetres, part.centerZMetres + part.halfZMetres },
				{ part.centerXMetres + part.halfXMetres, part.centerYMetres - part.halfYMetres, part.centerZMetres + part.halfZMetres },
				{ part.centerXMetres - part.halfXMetres, part.centerYMetres + part.halfYMetres, part.centerZMetres + part.halfZMetres },
				{ part.centerXMetres + part.halfXMetres, part.centerYMetres + part.halfYMetres, part.centerZMetres + part.halfZMetres }
			}};
			std::array<ProjectedVertex, 8> projected = {};
			for (size_t i = 0; i < corners.size(); ++i) projected[i] = Project(corners[i]);
			for (int face = 0; face < 6; ++face) {
				const uint8_t red = static_cast<uint8_t>((std::min)(255.0f, part.red * shade[face]));
				const uint8_t green = static_cast<uint8_t>((std::min)(255.0f, part.green * shade[face]));
				const uint8_t blue = static_cast<uint8_t>((std::min)(255.0f, part.blue * shade[face]));
				const int* f = faceIndices[face];
				triangles.push_back({ projected[f[0]], projected[f[1]], projected[f[2]], red, green, blue });
				triangles.push_back({ projected[f[0]], projected[f[2]], projected[f[3]], red, green, blue });
			}
		}
		return triangles;
	}

	IsekaiItemThumbnailUv TileUv(size_t index, int atlasHeight) {
		const float invWidth = 1.0f / static_cast<float>(kAtlasSize);
		const float invHeight = 1.0f / static_cast<float>(atlasHeight);
		const int tileX = static_cast<int>(index % kAtlasColumns) * kTileSize;
		const int tileY = static_cast<int>(index / kAtlasColumns) * kTileSize;
		constexpr float inset = 2.0f;
		return { (tileX + inset) * invWidth, (tileY + inset) * invHeight,
			(tileX + kTileSize - inset) * invWidth, (tileY + kTileSize - inset) * invHeight, true };
	}

	void ReleaseDecodedImage(ImageData* image) {
		std::free(image->mPixelData);
		delete image;
	}

	bool CopyAuthoredPortrait(std::vector<uint8_t>& pixels, const wchar_t* path, int tileX, int tileY) {
		const std::unique_ptr<ImageData, decltype(&ReleaseDecodedImage)> image(
			LoadImageDataFromFile(path), ReleaseDecodedImage);
		const bool bgra = image && image->mDXGI_FORMAT == DXGI_FORMAT_B8G8R8A8_UNORM;
		if (!image || !image->mPixelData || (!bgra && image->mDXGI_FORMAT != DXGI_FORMAT_R8G8B8A8_UNORM) ||
			image->mImageWidth != image->mImageHeight || image->mImageWidth < kTileSize ||
			image->mImageWidth > 1024 || image->mBPR < image->mImageWidth * 4 ||
			image->mPixelDataLen < image->mBPR * image->mImageHeight ||
			tileX < 0 || tileX + kTileSize > kAtlasSize || tileY < 0 ||
			static_cast<size_t>(tileY + kTileSize) * kAtlasSize * 4u > pixels.size()) {
			return false;
		}
		constexpr int inset = 2;
		constexpr int portraitSize = kTileSize - inset * 2;
		constexpr float radius = portraitSize * 0.5f;
		bool hasOpaquePixel = false;
		for (int y = 0; y < portraitSize; ++y) {
			const float fy = (y + 0.5f) * image->mImageHeight / portraitSize - 0.5f;
			const int sy = static_cast<int>(fy);
			const float vy = fy - sy;
			for (int x = 0; x < portraitSize; ++x) {
				const float dx = x + 0.5f - radius, dy = y + 0.5f - radius;
				const float mask = std::clamp(radius - std::sqrt(dx * dx + dy * dy), 0.0f, 1.0f);
				if (mask <= 0.0f) continue;
				const float fx = (x + 0.5f) * image->mImageWidth / portraitSize - 0.5f;
				const int sx = static_cast<int>(fx);
				const float vx = fx - sx;
				const auto* p00 = image->mPixelData + sy * image->mBPR + sx * 4;
				const auto* p01 = p00 + image->mBPR;
				const size_t to = (static_cast<size_t>(tileY + y + inset) * kAtlasSize + tileX + x + inset) * 4u;
				const float weights[] = { (1.0f - vx) * (1.0f - vy), vx * (1.0f - vy),
					(1.0f - vx) * vy, vx * vy };
				const BYTE* samples[] = { p00, p00 + 4, p01, p01 + 4 };
				float weightedAlpha = 0.0f;
				float weightedRgb[3] = {};
				for (size_t sample = 0; sample < 4; ++sample) {
					const float w = weights[sample] * samples[sample][3];
					weightedAlpha += w;
					for (int channel = 0; channel < 3; ++channel)
						weightedRgb[channel] += w * samples[sample][bgra ? 2 - channel : channel];
				}
				if (weightedAlpha <= 0.0f) continue;
				for (int channel = 0; channel < 3; ++channel)
					pixels[to + channel] = static_cast<uint8_t>(std::clamp(std::lround(weightedRgb[channel] / weightedAlpha), 0L, 255L));
				pixels[to + 3] = static_cast<uint8_t>(std::clamp(std::lround(weightedAlpha * mask), 0L, 255L));
				hasOpaquePixel |= pixels[to + 3] > 127;
			}
		}
		return hasOpaquePixel;
	}

	struct ThumbnailAtlas {
		std::vector<uint8_t> pixels;
		int height = kAtlasSize;
		bool hasNiaPortrait = false;
		bool hasWayfarerPortrait = false;
	};

	void AppendNiaMotionRows(ThumbnailAtlas& atlas) {
		const std::unique_ptr<ImageData, decltype(&ReleaseDecodedImage)> image(
			LoadImageDataFromFile(kNiaMotionPath), ReleaseDecodedImage);
		const bool bgra = image && image->mDXGI_FORMAT == DXGI_FORMAT_B8G8R8A8_UNORM;
		if (!image || !image->mPixelData || (!bgra && image->mDXGI_FORMAT != DXGI_FORMAT_R8G8B8A8_UNORM) ||
			image->mImageWidth != kNiaMotionWidth || image->mImageHeight != kNiaMotionHeight ||
			image->mBPR < kNiaMotionWidth * 4 || image->mPixelDataLen / kNiaMotionHeight < image->mBPR) {
			std::printf("[GameUI] Optional Nia follow-up motion missing or not a 768x256 RGBA asset.\n");
			return;
		}
		std::array<bool, kNiaMotionColumns * kNiaMotionRows> visibleFrames = {};
		for (int y = 0; y < kNiaMotionHeight; ++y) {
			const BYTE* source = image->mPixelData + static_cast<size_t>(y) * image->mBPR;
			for (int x = 0; x < kNiaMotionWidth; ++x) {
				if (source[x * 4 + 3] != 0) {
					visibleFrames[(y / kNiaMotionFrameHeight) * kNiaMotionColumns + x / kNiaMotionFrameWidth] = true;
				}
			}
		}
		if (std::find(visibleFrames.begin(), visibleFrames.end(), false) != visibleFrames.end()) {
			std::printf("[GameUI] Optional Nia follow-up motion has an empty frame.\n");
			return;
		}
		// Preserve the original item's pixel locations and add only two rows of motion frames.
		atlas.height = kAtlasSize + kNiaMotionHeight;
		atlas.pixels.resize(static_cast<size_t>(kAtlasSize) * atlas.height * 4u, 0u);
		for (int y = 0; y < kNiaMotionHeight; ++y) {
			const BYTE* source = image->mPixelData + static_cast<size_t>(y) * image->mBPR;
			uint8_t* dest = atlas.pixels.data() + static_cast<size_t>(kAtlasSize + y) * kAtlasSize * 4u;
			if (!bgra) {
				std::memcpy(dest, source, kNiaMotionWidth * 4u);
				continue;
			}
			for (int x = 0; x < kNiaMotionWidth; ++x, source += 4, dest += 4) {
				dest[0] = source[2]; dest[1] = source[1]; dest[2] = source[0]; dest[3] = source[3];
			}
		}
		std::printf("[GameUI] Nia follow-up motion packed: 8x192x128 RGBA frames.\n");
	}

	ThumbnailAtlas BuildAtlas() {
		ThumbnailAtlas atlas;
		atlas.pixels.resize(static_cast<size_t>(kAtlasSize) * kAtlasSize * 4u, 0u);
		const auto& models = Models();
		// Current authored item models occupy tiles 0..62. Keep their coordinates intact.
		for (size_t modelIndex = 0; modelIndex < models.size() && modelIndex <= kNiaPortraitTile; ++modelIndex) {
			const int tileX = static_cast<int>(modelIndex % kAtlasColumns) * kTileSize;
			const int tileY = static_cast<int>(modelIndex / kAtlasColumns) * kTileSize;
			std::vector<Triangle> triangles = BuildTriangles(models[modelIndex]);
			float minX = std::numeric_limits<float>::max();
			float maxX = -std::numeric_limits<float>::max();
			float minY = std::numeric_limits<float>::max();
			float maxY = -std::numeric_limits<float>::max();
			for (const Triangle& triangle : triangles) {
				for (const ProjectedVertex* point : { &triangle.a, &triangle.b, &triangle.c }) {
					minX = (std::min)(minX, point->x); maxX = (std::max)(maxX, point->x);
					minY = (std::min)(minY, point->y); maxY = (std::max)(maxY, point->y);
				}
			}
			const float width = (std::max)(0.01f, maxX - minX);
			const float height = (std::max)(0.01f, maxY - minY);
			const float scale = (std::min)(static_cast<float>(kTileSize - 22) / width,
				static_cast<float>(kTileSize - 22) / height);
			const float offsetX = (static_cast<float>(kTileSize) - (minX + maxX) * scale) * 0.5f;
			const float offsetY = (static_cast<float>(kTileSize) - (minY + maxY) * scale) * 0.5f;
			std::vector<float> depth(static_cast<size_t>(kTileSize) * kTileSize,
				-std::numeric_limits<float>::max());
			for (const Triangle& triangle : triangles) {
				RasterizeTriangle(triangle, tileX, tileY, scale, offsetX, offsetY, depth, atlas.pixels);
			}
		}
		if (models.size() <= kNiaPortraitTile) {
			atlas.hasNiaPortrait = CopyAuthoredPortrait(atlas.pixels, kNiaPortraitPath,
				static_cast<int>(kNiaPortraitTile % kAtlasColumns) * kTileSize,
				static_cast<int>(kNiaPortraitTile / kAtlasColumns) * kTileSize);
		}
		else {
			std::printf("[GameUI] No spare thumbnail atlas tile for the Nia follow-up portrait.\n");
		}
		AppendNiaMotionRows(atlas);
		if (atlas.height >= kAtlasSize + kTileSize)
			atlas.hasWayfarerPortrait = CopyAuthoredPortrait(atlas.pixels, kWayfarerPortraitPath, kNiaMotionWidth, kAtlasSize);
		return atlas;
	}

	const ThumbnailAtlas& Atlas() {
		static const ThumbnailAtlas atlas = BuildAtlas();
		return atlas;
	}
}

const IsekaiItemVisualDefinition* FindIsekaiItemVisualDefinition(const std::string& itemId) {
	for (const IsekaiItemVisualDefinition& definition : Models()) {
		if (definition.itemId == itemId) return &definition;
	}
	return nullptr;
}

bool GetIsekaiItemThumbnailUv(const std::string& itemId, IsekaiItemThumbnailUv& uv) {
	const auto& models = Models();
	for (size_t index = 0; index < models.size() && index <= kNiaPortraitTile; ++index) {
		if (models[index].itemId != itemId) continue;
		uv = TileUv(index, Atlas().height);
		return true;
	}
	uv = {};
	return false;
}

bool GetIsekaiNiaFollowupPortraitUv(IsekaiItemThumbnailUv& uv) {
	const auto& atlas = Atlas();
	uv = atlas.hasNiaPortrait ? TileUv(kNiaPortraitTile, atlas.height) : IsekaiItemThumbnailUv{};
	return uv.valid;
}

bool GetIsekaiWayfarerPairPortraitUv(IsekaiItemThumbnailUv& uv) {
	const auto& atlas = Atlas();
	uv = atlas.hasWayfarerPortrait
		? IsekaiItemThumbnailUv{ (kNiaMotionWidth + .5f) / kAtlasSize, (kAtlasSize + .5f) / atlas.height,
			(kNiaMotionWidth + kTileSize - .5f) / kAtlasSize, (kAtlasSize + kTileSize - .5f) / atlas.height, true }
		: IsekaiItemThumbnailUv{};
	return uv.valid;
}

bool GetIsekaiNiaFollowupMotionUv(unsigned frame, IsekaiItemThumbnailUv& uv) {
	uv = {};
	if (frame >= kNiaMotionColumns * kNiaMotionRows) return false;
	const auto& atlas = Atlas();
	if (atlas.height == kAtlasSize) return false;
	const int x = static_cast<int>(frame % kNiaMotionColumns) * kNiaMotionFrameWidth;
	const int y = kAtlasSize + static_cast<int>(frame / kNiaMotionColumns) * kNiaMotionFrameHeight;
	// Clamp linear filtering to the first/last texel centres of this frame.
	uv = { (x + 0.5f) / kAtlasSize, (y + 0.5f) / atlas.height,
		(x + kNiaMotionFrameWidth - 0.5f) / kAtlasSize,
		(y + kNiaMotionFrameHeight - 0.5f) / atlas.height, true };
	return true;
}

const std::vector<uint8_t>& GetIsekaiItemThumbnailAtlasPixels() {
	return Atlas().pixels;
}

int GetIsekaiItemThumbnailAtlasWidth() { return kAtlasSize; }
int GetIsekaiItemThumbnailAtlasHeight() { return Atlas().height; }
uint64_t GetIsekaiItemThumbnailAtlasVersion() { return kAtlasVersion; }
size_t GetIsekaiItemVisualDefinitionCount() { return Models().size(); }
