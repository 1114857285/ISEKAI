#include "../../PhysicsWorld.h"
#include "../../TerrainAsset.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

int wmain(int argc, wchar_t** argv) {
    if (argc != 2) return 2;
    int checks = 0;
    int failures = 0;
    const auto check = [&](bool ok, const char* label) {
        ++checks;
        if (!ok) {
            std::fprintf(stderr, "FAIL: %s\n", label);
            ++failures;
        }
    };

    TerrainAsset test;
    test.source.width = test.source.height = 3;
    test.source.spacing = 1.125f;
    test.source.heights = {0, 1, 1, 2, 6, 1, 0, 1, 0};
    test.source.layerWeights.assign(9, {1, 0, 0, 0});
    test.cookSettings = {1, 1, true};
    const auto aligned = BuildTerrainCookedMesh(test);
    const auto collision = BuildTerrainCollisionHeightfield(test);
    constexpr uint32_t expectedAligned[]{0, 4, 1, 0, 3, 4};
    check(aligned.indices.size() == 24 &&
        std::equal(std::begin(expectedAligned), std::end(expectedAligned), aligned.indices.begin()),
        "00--11 triangles preserve upward winding");
    check(aligned.vertices.size() == 9 && collision.heights == test.source.heights &&
        collision.spacing == test.source.spacing, "no decimation or sample loss");
    const float h00 = 0, h10 = 1, h01 = 2, h11 = 6;
    check(WalkableHeightfieldTriangle(h00, h10, h01, h11, .5f, .5f) == 3.0f &&
        (h10 + h01) * .5f == 1.5f, "noncoplanar negative case exposes wrong diagonal");
    check(WalkableHeightfieldTriangle(h00, h10, h01, h11, .75f, .25f) == 2.0f &&
        WalkableHeightfieldTriangle(h00, h10, h01, h11, .25f, .75f) == 2.5f,
        "each half uses its own plane");

    auto invalid = test;
    invalid.cookSettings.collisionDownsample = 2;
    check(BuildTerrainCookedMesh(invalid).indices.empty() &&
        BuildTerrainCollisionHeightfield(invalid).heights.empty(), "invalid aligned collision reduction fails closed");
    invalid = test;
    invalid.cookSettings.renderDownsample = 2;
    check(BuildTerrainCookedMesh(invalid).indices.empty() &&
        BuildTerrainCollisionHeightfield(invalid).heights.empty(), "invalid aligned display reduction fails closed");
    test.cookSettings.renderMatchesCollision = false;
    const auto legacy = BuildTerrainCookedMesh(test);
    constexpr uint32_t expectedLegacy[]{0, 3, 1, 1, 3, 4};
    check(legacy.indices.size() == 24 &&
        std::equal(std::begin(expectedLegacy), std::end(expectedLegacy), legacy.indices.begin()),
        "legacy default keeps its diagonal");
    PhysicsTerrainDesc snapshot{};
    snapshot.sampleRevision = 1;
    auto newSnapshot = snapshot;
    newSnapshot.orientedStaticGround = true;
    check(!SamePhysicsTerrainSnapshot(snapshot, newSnapshot) &&
        SamePhysicsTerrainSnapshot(newSnapshot, newSnapshot), "support option invalidates the prior snapshot");

    auto authored = CreateDefaultTerrainAsset();
    authored.source.width = authored.source.height = 129;
    authored.source.spacing = 1.125f;
    authored.cookSettings = {1, 1, true};
    constexpr size_t samples = 129u * 129u;
    authored.source.heights.assign(samples, .123456791f);
    authored.source.layerWeights.assign(samples, {.123456791f, .2765432f, .35f, .25f});
    authored.source.foliageDensity.assign(samples, 0.0f);
    authored.manualLayerWeights = true;
    TerrainAsset reopened{};
    const bool saved = SaveTerrainAssetText(argv[1], authored);
    check(saved && LoadTerrainAssetText(argv[1], reopened) &&
        reopened.cookSettings.renderMatchesCollision && reopened.source.heights == authored.source.heights &&
        reopened.source.layerWeights.size() == samples, "wide-grid codec retains the explicit profile and heights");
    check(reopened.source.layerWeights.size() == samples &&
        std::equal(reopened.source.layerWeights.begin(), reopened.source.layerWeights.end(), authored.source.layerWeights.begin(),
            [](const auto& a, const auto& b) { return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w; }),
        "authored weights are not normalized or rounded on reopen");
    std::ifstream input(argv[1], std::ios::binary);
    const std::string pinned((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>{});
    const std::string canonical = "cookCollisionDownsample=1";
    auto malformed = pinned;
    const auto key = malformed.find(canonical);
    if (key != std::string::npos) malformed.replace(key, canonical.size(), "cookCollisionDownsample=0");
    check(key != std::string::npos && !LoadTerrainAssetTextBytes(malformed, reopened),
        "malformed aligned profile is rejected before legacy normalization");
    authored.source.layerWeights[0].x = -1.0f;
    check(!SaveTerrainAssetText(argv[1], authored), "invalid source weights are rejected before writing");
    std::printf("Isekai siege terrain data: %d/%d checks passed\n", checks - failures, checks);
    return failures == 0 ? 0 : 1;
}
