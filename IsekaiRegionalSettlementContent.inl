// Project-owned gameplay binding. Included once, after the ordinary scene
// descriptor helpers: this consumes complete native boxes; it never solves a layout.
enum class LocalWorkshopProp { Anvil, Loom, Cask, Salt, Lamp, Council };
struct RegionalCounterBinding {
    const char* node;
    const char* room;
    const char* actionLabel; // same existing focus / state / transaction as its overworld counterpart
    LocalWorkshopProp prop;
    DirectX::XMFLOAT4 floor, wall, accent;
};
static constexpr RegionalCounterBinding kRegionalCounters[]{
    {"IronfordMajorTown","r-forge","Settlement Industry - Ironford Skyforge Cooperative",LocalWorkshopProp::Anvil,
        {.37f,.33f,.30f,1},{.48f,.42f,.38f,1},{.68f,.36f,.19f,1}},
    {"SunmarketTradeStop","r-loom","Settlement Industry - Sunmarket Scaleweaver Row",LocalWorkshopProp::Loom,
        {.69f,.54f,.35f,1},{.62f,.42f,.24f,1},{.23f,.53f,.50f,1}},
    {"DuskwoodThornLordManor","r-pantry","Settlement Industry - Duskwood Mooncap Fermentary",LocalWorkshopProp::Cask,
        {.29f,.37f,.27f,1},{.31f,.25f,.25f,1},{.69f,.58f,.34f,1}},
    {"FrostmereFishingVillage","r-lodge","Settlement Industry - Frostmere Frostward Lodge",LocalWorkshopProp::Salt,
        {.44f,.54f,.58f,1},{.39f,.36f,.32f,1},{.55f,.77f,.80f,1}},
    {"SunglassScaleSageOasis","r-glass","Settlement Industry - Sunglass Mirage Lantern Works",LocalWorkshopProp::Lamp,
        {.67f,.49f,.30f,1},{.61f,.42f,.29f,1},{.56f,.77f,.64f,1}},
    {"SunglassOasisCouncil","r-hall","Regional Service - Sunglass Scale-Sage Oasis Council",LocalWorkshopProp::Council,
        {.54f,.45f,.36f,1},{.59f,.52f,.43f,1},{.42f,.59f,.74f,1}}
};
static_assert(std::size(kRegionalCounters)==IsekaiRegionalSettlement::Locations.size(), "every regional town needs a real service");

static DirectX::XMFLOAT4 RegionalPartColor(const std::string& role, const RegionalCounterBinding& town) {
    if(role=="floor_slab") return town.floor;
    if(role=="door_lintel") return town.accent;
    if(role=="roof_slab") return {.24f,.25f,.27f,1};
    if(role=="site_guard") return {town.wall.x*.78f,town.wall.y*.80f,town.wall.z*.78f,1};
    return town.wall;
}
static void AddRegionalWorkshopService(GameplayTestLevelDesc& desc, const RegionalCounterBinding& town,
    const std::string& stem, const DirectX::XMFLOAT3& point) {
    auto part=[&](const char* id,PrimitiveMeshKind kind,float x,float y,float z,float w,float h,float d,DirectX::XMFLOAT4 tint){
        AddIsekaiStaticVisual(desc,(stem+id).c_str(),kind,{point.x+x,point.y+y,point.z+z},{w,h,d},tint);
    };
    const DirectX::XMFLOAT4 dark{.23f,.17f,.14f,1}, cloth{.70f,.57f,.36f,1};
    part(".Plinth",PrimitiveMeshKind::Cube,0,.33f,0,1.15f,.66f,.66f,dark);
    switch(town.prop){
    case LocalWorkshopProp::Anvil:
        part(".Block",PrimitiveMeshKind::Cube,0,.82f,0,.65f,.32f,.40f,{.26f,.30f,.35f,1});
        part(".Face",PrimitiveMeshKind::Cube,-.09f,1.04f,0,.98f,.14f,.44f,{.45f,.48f,.50f,1});break;
    case LocalWorkshopProp::Loom:
        for(float x:{-.44f,.44f})part(x<0?".Left":".Right",PrimitiveMeshKind::Cube,x,1.13f,0,.12f,.96f,.14f,dark);
        part(".Beam",PrimitiveMeshKind::Cube,0,1.60f,0,.98f,.11f,.14f,dark);
        part(".Cloth",PrimitiveMeshKind::Cube,0,1.19f,0,.63f,.72f,.07f,town.accent);break;
    case LocalWorkshopProp::Cask:
        part(".Vat",PrimitiveMeshKind::Cylinder,0,.99f,0,.73f,.65f,.72f,cloth);
        part(".Hoop",PrimitiveMeshKind::Cylinder,0,1.16f,0,.76f,.07f,.75f,dark);break;
    case LocalWorkshopProp::Salt:
        part(".SaltBox",PrimitiveMeshKind::Cube,0,.75f,0,.84f,.19f,.52f,dark);
        part(".Salt",PrimitiveMeshKind::Octahedron,0,.98f,0,.56f,.44f,.42f,town.accent);break;
    case LocalWorkshopProp::Lamp:
        part(".LampBase",PrimitiveMeshKind::Cylinder,0,.78f,0,.56f,.24f,.56f,dark);
        part(".Lamp",PrimitiveMeshKind::Octahedron,0,1.18f,0,.56f,.70f,.54f,town.accent);break;
    case LocalWorkshopProp::Council:
        part(".Tablet",PrimitiveMeshKind::Cube,0,.89f,0,.89f,.42f,.18f,cloth);
        part(".Seal",PrimitiveMeshKind::Octahedron,.26f,1.15f,0,.22f,.26f,.20f,town.accent);break;
    }
    AddIsekaiStaticInteractable(desc,(stem+".Interact").c_str(),town.actionLabel,EcsInteractableKind::Pickup,
        point,0,.48f,.52f,false,false);
}
static void AddRegionalSettlementContent(GameplayTestLevelDesc& desc, const IsekaiSandboxState& sandbox) {
    using namespace IsekaiRegionalSettlement;
    // Unapproved content belongs to the independent Test World, not to the
    // shipping scene. The empty ledger incurs no file IO or invisible actors.
    if constexpr(AcceptedMaps.empty())return;
    for(const auto& town:kRegionalCounters){
        const auto* location=FindByNode(town.node);
        if(!location)continue;
        NativeContent native; std::string error;
        const auto* approval=ReadReviewedGeometry(AcceptedMaps,*location,ReadNativeContent,native,error);
        if(!approval){
            if(!error.empty())OutputDebugStringA((std::string("Regional settlement not loaded: ")+town.node+" "+error+"\n").c_str());
            continue;
        }
        const NativePart* support=nullptr;
        for(const auto& part:native.parts) {
            if(part.room!=town.room || part.role!="floor_slab" || !part.collider) continue;
            if(support) {support=nullptr;break;} // no ambiguous service placement on a split/upper floor
            support=&part;
        }
        if(!support || support->size.x<4 || support->size.z<4) {
            OutputDebugStringA((std::string("Regional settlement service lacks unique floor: ")+town.node+"\n").c_str());continue;
        }
        // Mismatched strategic seed, anchors, identity or an existing duplicate
        // exit rejects the entire town BEFORE any geometry or economy binding.
        const IsekaiTownDesc* seeded=std::string_view(town.node)=="IronfordMajorTown"?FindIsekaiSandboxTownById(sandbox,"town_ironford"):
            std::string_view(town.node)=="SunmarketTradeStop"?FindIsekaiSandboxTownById(sandbox,"town_sunmarket"):nullptr;
        const auto center=IsekaiSandboxOverworldPosition(sandbox,seeded?seeded->position:DirectX::XMFLOAT2{location->mapX,location->mapZ},0);
        if(!AppendAcceptedPortals(desc,*location,native.sha256,center,approval->anchors))continue;
        const auto stem=std::string("Isekai.RegionalSettlement.")+town.node;
        for(const auto& p:native.parts) {
            const std::string id=stem+"."+p.level+"."+p.room+"."+p.source+"."+p.role+"."+p.id;
            const auto world=Meters(*location,p.position.x,p.position.y,p.position.z);
            AddIsekaiVisualPrimitiveRotated(desc,id.c_str(),PrimitiveMeshKind::Cube,world,p.size,p.rotation,RegionalPartColor(p.role,town));
            if(p.collider) AddIsekaiColliderProxy(desc,(id+".Collider").c_str(),world,p.size,
                p.role=="floor_slab"?PhysicsColliderRole::Ground:PhysicsColliderRole::Wall);
        }
        // Furniture and interaction share one floor-relative position. The
        // room's centerline stays clear. Neither block mutates industry state.
        const auto station=Meters(*location,support->position.x+.25f*support->size.x,
            support->position.y+.5f*support->size.y,support->position.z+.22f*support->size.z);
        AddRegionalWorkshopService(desc,town,stem+".Service",station);

    }
}
