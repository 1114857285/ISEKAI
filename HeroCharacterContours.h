#pragma once

// Editable mesh sections, not stacked primitives. Y spans the actual fit of
// the source part; X/Z are the breadth and depth relative to its published bind.
// Each section is an eight-vertex convex loop joined to its neighbours by quads.
namespace isekai::hero_look::contour {
#define ISEKAI_HERO_RING(y, x, cut, rear, front, shift) \
    {{(shift)-(x),y,(rear)+(cut)}, {(shift)-(x)+(cut),y,rear}, \
     {(shift)+(x)-(cut),y,rear}, {(shift)+(x),y,(rear)+(cut)}, \
     {(shift)+(x),y,(front)-(cut)}, {(shift)+(x)-(cut),y,front}, \
     {(shift)-(x)+(cut),y,front}, {(shift)-(x),y,(front)-(cut)}}

inline constexpr float kSkull[][8][3] = {
    ISEKAI_HERO_RING(-.50f,.305f,.100f,-.35f,.382f,0.f),
    ISEKAI_HERO_RING(-.24f,.474f,.083f,-.43f,.500f,0.f),
    ISEKAI_HERO_RING( .23f,.500f,.067f,-.50f,.500f,0.f),
    ISEKAI_HERO_RING( .50f,.443f,.082f,-.465f,.456f,0.f),
};

inline constexpr float SkullFront(float y) noexcept {
    if (y<-.24f) return .382f+.118f*(y+.50f)/.26f;
    if (y>.23f) return .500f-.044f*(y-.23f)/.27f;
    return .5f;
}

inline constexpr float kSweep[][8][3] = {
    ISEKAI_HERO_RING(-.50f,.31f,.105f,-.43f,-.16f,-.028f),
    ISEKAI_HERO_RING(-.25f,.464f,.105f,-.50f,.20f,-.018f),
    ISEKAI_HERO_RING( .035f,.490f,.084f,-.480f,.500f,0.f),
    ISEKAI_HERO_RING( .31f,.455f,.118f,-.450f,.486f,.012f),
    ISEKAI_HERO_RING( .50f,.320f,.108f,-.343f,.362f,-.076f),
};
inline constexpr float kNiaBob[][8][3] = {
    ISEKAI_HERO_RING(-.50f,.36f,.092f,-.46f,-.16f,0.f),
    ISEKAI_HERO_RING(-.31f,.466f,.110f,-.50f,.03f,0.f),
    ISEKAI_HERO_RING( .05f,.480f,.082f,-.49f,.50f,0.f),
    ISEKAI_HERO_RING( .32f,.457f,.105f,-.463f,.47f,-.015f),
    ISEKAI_HERO_RING( .50f,.350f,.109f,-.350f,.33f,-.033f),
};
inline constexpr float kLock[][8][3] = {
    ISEKAI_HERO_RING(-.50f,.08f,.042f,-.249f,.015f,.11f),
    ISEKAI_HERO_RING(-.17f,.354f,.110f,-.38f,.410f,.033f),
    ISEKAI_HERO_RING( .17f,.500f,.152f,-.50f,.50f,0.f),
    ISEKAI_HERO_RING( .50f,.309f,.09f,-.37f,.294f,-.068f),
};
inline constexpr float kTunic[][8][3] = {
    ISEKAI_HERO_RING(-.50f,.444f,.110f,-.439f,.450f,0.f),
    ISEKAI_HERO_RING(-.42f,.456f,.095f,-.490f,.480f,0.f),
    ISEKAI_HERO_RING(-.11f,.411f,.079f,-.420f,.435f,0.f),
    ISEKAI_HERO_RING( .30f,.494f,.093f,-.478f,.497f,0.f),
    ISEKAI_HERO_RING( .50f,.466f,.120f,-.402f,.370f,0.f),
};
inline constexpr float kShoulder[][8][3] = {
    ISEKAI_HERO_RING(-.50f,.400f,.097f,-.342f,.342f,0.f),
    ISEKAI_HERO_RING(-.18f,.495f,.100f,-.447f,.417f,0.f),
    ISEKAI_HERO_RING( .23f,.462f,.104f,-.461f,.463f,0.f),
    ISEKAI_HERO_RING( .50f,.365f,.080f,-.352f,.350f,0.f),
};
inline constexpr float kSleeve[][8][3] = {
    ISEKAI_HERO_RING(-.50f,.355f,.076f,-.345f,.352f,0.f),
    ISEKAI_HERO_RING(-.41f,.408f,.082f,-.415f,.402f,0.f),
    ISEKAI_HERO_RING(-.24f,.417f,.092f,-.418f,.416f,0.f),
    ISEKAI_HERO_RING( .37f,.491f,.105f,-.480f,.484f,0.f),
    ISEKAI_HERO_RING( .50f,.442f,.108f,-.438f,.45f,0.f),
};
#undef ISEKAI_HERO_RING
}
