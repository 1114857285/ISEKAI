// Shared metre-space envelopes for the detached fine material. Convex
// supporting planes on the host and the rotated GPU support function use
// exactly the same vertices. No scaling of intact bricks.
#ifdef __cplusplus
#define StonePoint(x,y,z) DirectX::XMFLOAT3{x,y,z}
static const DirectX::XMFLOAT3 rockVertices[36]={
#else
#define StonePoint(x,y,z) float3(x,y,z)
static const float3 rockVertices[36]={
#endif
    // Spall with a broken corner and a rough bedding surface
    StonePoint(-.49f,-.34f,-.32f), StonePoint(-.32f,-.50f,.18f),
    StonePoint(.22f,-.44f,.35f),   StonePoint(.42f,-.29f,-.26f),
    StonePoint(-.37f,.06f,-.49f), StonePoint(-.48f,.28f,.22f),
    StonePoint(.16f,.01f,.50f),   StonePoint(.49f,.13f,.13f),
    StonePoint(.26f,.38f,-.32f),  StonePoint(-.27f,.49f,-.12f),
    StonePoint(-.12f,.27f,.38f),  StonePoint(.12f,-.27f,-.42f),
    // Long, asymmetric wedge
    StonePoint(-.50f,-.23f,-.24f),StonePoint(-.46f,-.31f,.28f),
    StonePoint(.15f,-.38f,.19f),  StonePoint(.50f,-.15f,-.07f),
    StonePoint(-.34f,.11f,-.41f), StonePoint(-.39f,.42f,.04f),
    StonePoint(-.16f,.15f,.37f),  StonePoint(.36f,.18f,.13f),
    StonePoint(.39f,.02f,-.32f),  StonePoint(-.15f,.37f,-.18f),
    StonePoint(-.44f,.23f,.31f),  StonePoint(.20f,-.31f,-.25f),
    // Slate with two wide shear planes
    StonePoint(-.49f,-.16f,-.08f),StonePoint(-.31f,-.14f,.45f),
    StonePoint(.27f,-.26f,.39f),  StonePoint(.49f,-.17f,-.27f),
    StonePoint(-.25f,-.20f,-.47f),StonePoint(-.14f,.25f,-.39f),
    StonePoint(-.41f,.19f,.32f),  StonePoint(.50f,.06f,.14f),
    StonePoint(.22f,.17f,-.43f),  StonePoint(.01f,.13f,.49f),
    StonePoint(-.47f,.21f,-.19f), StonePoint(.40f,.04f,.31f)
};
#undef StonePoint
