#pragma once

#include <string_view>

namespace isekai::hero_look {
// Subject identity, not species, profession, faction, equipment or animation.
// Both authored campaign projections of Nia share the same presentation.
enum class Style { Existing, Player, Nia };
constexpr Style Resolve(bool localPlayer, std::string_view label) noexcept {
    if (localPlayer) return Style::Player;
    return label == "Isekai.Greenfall.Npc.Adventurer.CubeRig" ||
        label == "Isekai.Greenfall.Npc.Adventurer" ||
        label == "Isekai.WildForest.Npc.Companion.Adventurer.CubeRig" ||
        label == "Isekai.WildForest.Npc.Companion.Adventurer" ? Style::Nia : Style::Existing;
}

// Cut pattern in a local grid, not metres. The factory removes all shared
// internal faces, emits real chart UVs and yields a single garment shell.
constexpr bool TravelVest(int x,int y,int z) noexcept {
    if (x<0||y<0||z<0||x>=16||y>=16||z>=16) return false;
    // Open front, real armholes and a lower back hem. The shoulder straps
    // join the back and front in the same closed mesh, not floating plates.
    const int edge = y<2 ? 2 : 1;
    if (x<edge||x>=16-edge) return false;
    if (z<2) return y<12 || (x>=3&&x<=12); // full back, narrower at collar
    if (z>=14 && y>=1 && y<12) {
        const int opening=y>=10 ? 3 : (y>=5 ? 2 : 1);
        return x<8-opening||x>=8+opening;
    }
    const bool seam = x==edge||x==15-edge;
    if (seam && y<8) return true;
    const bool shoulder=(x>=3&&x<=5)||(x>=10&&x<=12);
    if (shoulder&&y>=12&&y<=13) return true;
    return shoulder&&y>=10&&y<12&&z>=12&&z<14;
}
}
