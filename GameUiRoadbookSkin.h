#pragma once

// Player-facing palette only; engine diagnostic overlays and world textures
// never pass through this skin.
namespace isekai::roadbook {
inline constexpr GameUiColor Shade{.086f,.055f,.037f,.67f};
inline constexpr GameUiColor Leather{.158f,.111f,.080f,.96f};
inline constexpr GameUiColor Bronze{.68f,.49f,.27f,.96f};
inline constexpr GameUiColor Shadow{.035f,.019f,.012f,.47f};
inline constexpr GameUiColor Binding{.245f,.152f,.089f,.99f};
inline constexpr GameUiColor Row{.218f,.161f,.119f,.98f};
inline constexpr GameUiColor Selection{.399f,.255f,.120f,.99f};
inline constexpr GameUiColor Disabled{.194f,.155f,.123f,.83f};
inline constexpr GameUiColor Ivory{.99f,.935f,.81f,1.f};
inline constexpr GameUiColor Parchment{.83f,.748f,.627f,1.f};
inline constexpr GameUiColor Gold{.993f,.793f,.438f,1.f};
inline constexpr GameUiColor Prompt{.149f,.101f,.071f,.94f};
inline constexpr GameUiColor Inlay{.49f,.313f,.161f,.76f};
}
