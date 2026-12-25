// Generated from greenfall-lakeside.plan.json by Tools/SettlementDesign/export-greenfall-building-anchors.mjs.
// Only explicit authored coordinates and sizes. Do not edit the transcription by hand.
static constexpr Point2 P_tavern[] = {{-33.0f,-27.0f},{-21.0f,-27.0f},{-21.0f,-16.0f},{-18.0f,-16.0f},{-18.0f,-10.0f},{-33.0f,-10.0f}};
static constexpr Point2 P_guild[] = {{20.0f,-28.0f},{34.0f,-28.0f},{34.0f,-22.0f},{37.0f,-22.0f},{37.0f,-16.0f},{34.0f,-16.0f},{34.0f,-10.0f},{20.0f,-10.0f}};
static constexpr Point2 P_granary[] = {{-35.0f,12.0f},{-25.0f,12.0f},{-25.0f,20.55f},{-35.0f,20.55f}};
static constexpr Point2 P_store[] = {{-5.0f,-37.0f},{5.0f,-37.0f},{5.0f,-28.65f},{-5.0f,-28.65f}};
static constexpr Point2 P_merchant_house[] = {{20.0f,18.0f},{28.0f,18.0f},{28.0f,26.0f},{23.0f,26.0f},{23.0f,24.0f},{20.0f,24.0f}};
static constexpr Point2 P_alley_house[] = {{-18.0f,-29.0f},{-11.0f,-29.0f},{-11.0f,-23.0f},{-18.0f,-23.0f}};
static constexpr Point2 P_boat_shed[] = {{-28.0f,38.0f},{-22.5f,38.0f},{-22.5f,43.0f},{-28.0f,43.0f}};
static constexpr Point2 P_market_awning[] = {{9.0f,1.0f},{15.0f,1.0f},{15.0f,4.3f},{9.0f,4.3f}};
static constexpr PlanBuilding Buildings[] = {
    {"tavern", P_tavern, sizeof(P_tavern)/sizeof(Point2), {-25.8f,-10.0f}, 2.4f, 5.6f, 0.14f},
    {"guild", P_guild, sizeof(P_guild)/sizeof(Point2), {26.55f,-10.0f}, 3.0f, 6.8f, 0.14f},
    {"granary", P_granary, sizeof(P_granary)/sizeof(Point2), {-27.9f,20.55f}, 2.8f, 5.0f, 0.14f},
    {"store", P_store, sizeof(P_store)/sizeof(Point2), {0.0f,-28.65f}, 2.6f, 4.6f, 0.14f},
    {"merchant-house", P_merchant_house, sizeof(P_merchant_house)/sizeof(Point2), {23.0f,18.0f}, 1.5f, 4.4f, 0.2f},
    {"alley-house", P_alley_house, sizeof(P_alley_house)/sizeof(Point2), {-11.0f,-25.5f}, 1.4f, 4.1f, 0.19f},
    {"boat-shed", P_boat_shed, sizeof(P_boat_shed)/sizeof(Point2), {-25.0f,38.0f}, 3.4f, 3.0f, 0.18f},
    {"market-awning", P_market_awning, sizeof(P_market_awning)/sizeof(Point2), {12.75f,4.3f}, 3.0f, 2.8f, 0.14f},
};
static constexpr PlanDeck Bridge = {{-17.0f,23.0f},{-21.0f,27.0f},0.47f,0.47f,2.6f};
static constexpr PlanDeck Dock[] = {
    {{-29.83f,34.44f},{-32.1f,36.0f},0.18f,0.32f,1.9f},
    {{-32.1f,36.0f},{-36.0f,36.0f},0.32f,0.37f,1.9f},
};
