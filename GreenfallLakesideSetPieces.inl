// Include in GameplaySceneProfileConfig.cpp's local helper scope. This authors the
// local town only: no new interactions, gameplay state, terrain caps or SDK operations.
namespace GreenfallLakeTown {
using V3 = DirectX::XMFLOAT3;
using Color = DirectX::XMFLOAT4;
struct Point2 { float x,z; };
struct PlanBuilding { const char* id; const Point2* vertex; size_t count; Point2 door; float width,height,top; };
struct PlanDeck { Point2 a,b; float ay,by,width; };
#include "GreenfallLakesidePlan.inc"
inline V3 At(float x,float y,float z){return {IsekaiSandboxScale::GreenfallOriginX+x,y,IsekaiSandboxScale::GreenfallOriginZ+z};}
inline Color Shade(Color c,float s){return {c.x*s,c.y*s,c.z*s,c.w};}
struct Builder {
    GameplayTestLevelDesc& desc;
    const IsekaiTownVoxelAssetPalette& k;
    std::string prefix;
    int seq=0;
    std::string Key(const char* role){return "Isekai.Greenfall.Lakeside."+prefix+"."+role+"."+std::to_string(++seq);}
    void Paint(const char* role,float x,float y,float z,float w,float h,float d,Color c,V3 rot={}){
        AddIsekaiVisualPrimitiveRotated(desc,Key(role).c_str(),PrimitiveMeshKind::Cube,At(x,y,z),{w,h,d},rot,c);
    }
    void Solid(const char* role,float x,float y,float z,float w,float h,float d,Color c,PhysicsColliderRole use=PhysicsColliderRole::Wall,V3 rot={}){
        const std::string id=Key(role);
        AddIsekaiVisualPrimitiveRotated(desc,id.c_str(),PrimitiveMeshKind::Cube,At(x,y,z),{w,h,d},rot,c);
        AddIsekaiColliderProxy(desc,id.c_str(),At(x,y,z),{w,h,d},use);
        desc.primitives.back().rotationEulerRadians=rot;
    }
};
// Each panel is an explicit architected footprint rectangle (not an assumed
// bounding box). L-shaped corners remain outdoors; no internal divider.
struct Panel {float x0,z0,x1,z1;};
struct Skin {Color render, roof, trim, floor; float rise; bool open; };
inline void PanelShell(Builder& w,Panel r,const PlanBuilding& b,const Skin& s){
    const float x=(r.x0+r.x1)*.5f,z=(r.z0+r.z1)*.5f,ww=r.x1-r.x0,dd=r.z1-r.z0;
    w.Solid("Floor",x,b.top-.075f,z,ww,.15f,dd,s.floor,PhysicsColliderRole::Ground);
    const float slope=std::atan2(s.rise,ww*.5f),h=b.top+b.height;
    const float roofThickness=.15f,signs[2]={-1,1};
    for(float side:signs){
        w.Paint("Roof.Slope",x+side*ww*.25f,h-s.rise*.5f-roofThickness*.5f,z,
            std::hypot(ww*.5f,s.rise)+.12f,roofThickness,dd+.34f,s.roof,{0,0,-side*slope});
    }
    w.Paint("Ridge",x,h-.06f,z,.17f,.12f,dd+.34f,s.trim);
}
inline void Perimeter(Builder& w,const PlanBuilding& b,const Skin& s){
    const float eave=b.top+b.height-s.rise-.09f, thick=.18f,clear=2.30f;
    for(size_t i=0;i<b.count;i++){
        const Point2 v=b.vertex[i], e=b.vertex[(i+1)%b.count];const bool alongX=std::abs(v.z-e.z)<.0001f;
        const float v0=alongX?v.x:v.z, v1=alongX?e.x:e.z,lo=(std::min)(v0,v1),hi=(std::max)(v0,v1);
        const float fix=alongX?v.z:v.x,doorFix=alongX?b.door.z:b.door.x, d=alongX?b.door.x:b.door.z;
        const bool isDoor=std::abs(fix-doorFix)<.001f && d-b.width*.5f>=lo-.001f && d+b.width*.5f<=hi+.001f;
        auto span=[&](const char* tag,float a,float z,float bottom,float top,float dep,Color c,bool physical,float offset=0.f){
            if(z-a<=.015f||top-bottom<=.015f)return;
            const float m=(a+z)*.5f,xx=alongX?m:fix+offset,zz=alongX?fix+offset:m;
            const V3 size={alongX?z-a:dep,top-bottom,alongX?dep:z-a};
            if(physical)w.Solid(tag,xx,(bottom+top)*.5f,zz,size.x,size.y,size.z,c);
            else w.Paint(tag,xx,(bottom+top)*.5f,zz,size.x,size.y,size.z,c);
        };
        if(s.open){
            // Open fishing shed and awning: structural posts sit at their actual
            // corners. No invisible "room" walls or counter in the ECS target.
            w.Solid("Canopy.Post",v.x,(b.top+eave)/2,v.z,.15f,eave-b.top,.15f,s.trim);
            span("Canopy.Beam",lo,hi,eave-.14f,eave,.18f,s.trim,false);
            continue;
        }
        const bool tavern=std::string_view(b.id)=="tavern";
        auto wall=[&](float a,float z){
            if(z-a<.015f)return;
            // The two established tavern idle positions stand very close to the
            // west and front wall. A closed projecting bay gives each a recess,
            // without creating another through-door or relocating an actor.
            const bool westBay=tavern&&!alongX&&std::abs(fix+33.f)<.01f;
            const bool frontBay=tavern&&alongX&&std::abs(fix+10.f)<.01f;
            const float bay=westBay?-13.32f:-28.56f;
            if((westBay||frontBay)&&bay-.82f>a&&bay+.82f<z){
                const float delta=westBay?-.47f:.47f;
                span("Wall",a,bay-.82f,b.top,eave,thick,s.render,true);
                span("Wall",bay+.82f,z,b.top,eave,thick,s.render,true);
                span("Bay.Back",bay-.82f,bay+.82f,b.top,eave,thick,s.render,true,delta);
                for(float end:{bay-.82f,bay+.82f})
                    w.Solid("Bay.Return",alongX?end:fix+delta*.5f,(b.top+eave)*.5f,alongX?fix+delta*.5f:end,
                        alongX?thick:std::abs(delta),eave-b.top,alongX?std::abs(delta):thick,s.trim);
                return;
            }
            if(z-a<3.3f){
                span("Wall",a,z,b.top,eave,thick,s.render,true);
            }else{
                // An actual opening: sill/lintel and two cheeks, no black
                // painted rectangles behind the glass or external observer.
                const float m=(a+z)*.5f, win=(std::min)(1.15f,(z-a)*.21f), sill=b.top+1.04f;
                const float lintel=(std::min)(eave-.20f,b.top+2.07f);
                span("Wall.L",a,m-win,b.top,eave,thick,s.render,true);
                span("Wall.R",m+win,z,b.top,eave,thick,s.render,true);
                span("Window.Sill",m-win,m+win,b.top,sill,thick,s.render,true);
                span("Window.Head",m-win,m+win,lintel,eave,thick,s.render,true);
                span("Window.Frame",m-win,m+win,sill,sill+.08f,.27f,s.trim,false);
                span("Window.Mullion",m-.045f,m+.045f,sill,lintel,.15f,s.trim,false);
            }
            span("Plinth",a,z,b.top,b.top+.32f,thick+.09f,w.k.stone,false);
        };
        if(isDoor){
            const float l=d-b.width*.5f,r=d+b.width*.5f;
            wall(lo,l);wall(r,hi);
            span("Door.JambL",l-.13f,l,b.top,eave,.25f,s.trim,false);
            span("Door.JambR",r,r+.13f,b.top,eave,.25f,s.trim,false);
            span("Door.Lintel",l,r,b.top+clear,eave,.23f,s.trim,true);
        }else wall(lo,hi);
        span("TieBeam",lo,hi,eave-.12f,eave+.04f,.26f,s.trim,false);
        w.Paint("CornerPost",v.x,(b.top+eave)*.5f,v.z,.22f,eave-b.top,.22f,s.trim);
    }
}
inline void Furnish(Builder& w,unsigned i,float top){
    const auto& k=w.k;
    auto box=[&](const char* name,float x,float z,float y,float width,float height,float depth,Color color){
        w.Solid(name,x,top+y,z,width,height,depth,color);
    };
    if(i==0){ // Keep both the old tavern counter target and west bay NPC clear.
        box("ServingBar",-24.0f,-14.8f,.51f,2.2f,1.02f,.67f,k.tavernDeck);
        box("Hearth",-30.7f,-25.7f,.52f,2.3f,1.04f,.92f,k.stone);
        w.Paint("Hearth.Embers",-30.7f,top+.44f,-25.20f,.95f,.28f,.12f,k.warmLight);
        box("FireBench",-31.78f,-21.5f,.25f,.52f,.5f,2.7f,k.wood);
        w.Paint("Chimney",-30.7f,top+4.75f,-25.8f,.82f,2.4f,.80f,k.stone);
        w.Paint("Sign.Bracket",-30.1f,top+2.51f,-9.62f,.11f,.12f,.72f,k.darkWood);
        w.Paint("Sign.Tankard",-30.1f,top+2.16f,-9.34f,.53f,.52f,.12f,k.grain);
    }else if(i==1){
        box("ReceptionDesk",24.45f,-14.05f,.52f,2.1f,1.04f,.66f,k.guildTrim);
        box("ReportWall",33.15f,-14.35f,1.08f,.24f,2.16f,1.55f,k.darkWood);
        w.Paint("PinnedSheet",33.00f,top+1.46f,-14.26f,.05f,.73f,.62f,k.parchment);
        box("MapTable",24.48f,-22.6f,.44f,2.10f,.88f,1.12f,k.wood);
        w.Paint("Flag.Blue",29.20f,top+2.83f,-9.81f,.85f,1.45f,.1f,k.blueBanner);
        w.Paint("Flag.Mark",29.20f,top+2.82f,-9.74f,.20f,.61f,.06f,k.parchment);
    }else if(i==2||i==3){
        const float x=i==2?-34.f:-3.8f,z=i==2?13.1f:-35.4f;
        for(int n=0;n<3;n++)box("Stores",x+n*.91f,z,.42f,.84f,.84f,.72f,n%2?k.grain:k.leather);
        w.Paint("Stack.Strap",x+.91f,top+.49f,z+.38f,.60f,.075f,.05f,k.darkWood);
    }else if(i==4||i==5){
        const float x=i==4?26.7f:-16.95f,z=i==4?22.6f:-27.5f;
        box("Table",x,z,.41f,1.26f,.82f,.61f,k.wood);
        box("Stool",x+.2f,z+.95f,.23f,.54f,.46f,.5f,k.tavernDeck);
    }else if(i==6){
        box("MendingBench",-27.24f,41.5f,.42f,.64f,.84f,1.80f,k.tavernDeck);
        for(int n=0;n<5;n++)w.Paint("DryNet",-27.3f+n*.23f,top+1.41f,42.78f,.043f,.84f,.045f,k.leather);
        w.Paint("Net.Rail",-26.82f,top+1.86f,42.78f,1.38f,.10f,.12f,k.darkWood);
    }else{
        box("SideDisplay",9.75f,2.68f,.40f,.70f,.80f,2.0f,k.board);
        w.Paint("Produce",9.72f,top+.94f,2.65f,.53f,.26f,1.44f,k.herb);
    }
}
inline void BoardRun(Builder& w,PlanDeck d,bool dock,int run){
    const float dx=d.b.x-d.a.x,dz=d.b.z-d.a.z,dy=d.by-d.ay,dist=std::hypot(dx,dz),len=std::hypot(dist,dy);
    const float ux=dx/dist,uz=dz/dist,pitch=-std::atan2(dy,dist),yaw=std::atan2(dx,dz),thick=dock?.085f:.10f;
    const V3 rot={pitch,yaw,0}, normal={std::sin(yaw)*std::sin(pitch),std::cos(pitch),std::cos(yaw)*std::sin(pitch)};
    const int count=static_cast<int>(std::ceil(dist/.27f));
    for(int i=0;i<count;i++){
        const float t=(i+.5f)/count;
        // Individual boards really support the feet. Top centres follow the signed
        // surface (including pitch); do not fit one giant unrotated AABB around it.
        w.Solid(dock?"Dock.Plank":"Bridge.Plank",d.a.x+t*dx-normal.x*thick*.5f,d.ay+t*dy-normal.y*thick*.5f,
            d.a.z+t*dz-normal.z*thick*.5f,d.width,thick,len/count,
            Shade(w.k.tavernDeck,.90f+.048f*((i+run)%3)),PhysicsColliderRole::Ground,rot);
    }
    for(float t:{.10f,.88f})for(float side:{-1.f,1.f}){
        const float top=d.ay+t*dy-thick, foot=top-(dock?.66f:.39f);
        // Below the walking surface, never disguised as handrails or end barriers.
        w.Paint(dock?"Dock.Pile":"Bridge.Foot",d.a.x+dx*t+side*uz*(d.width*.38f),(top+foot)*.5f,
            d.a.z+dz*t-side*ux*(d.width*.38f),.13f,top-foot,.13f,w.k.darkWood);
    }
}
inline void CropsAndOrchard(Builder& w){
    // The painted crop beds already are earth. Sample the real terrain under
    // each plant (not the field's nominal "top"); don't add a second soil slab.
    int misses=0;w.prefix="GrainBeds";
    for(float x:{-39.5f,-37.5f,-35.5f,-33.5f})for(int n=0;n<7;n++){
        const float z=26.7f+n*.57f;V3 p=At(x,0,z);
        if(!GreenfallTerrain::SampleWorldHeight(p.x,p.z,p.y)){++misses;continue;}
        const float height=.56f+.045f*((n+1)%3);
        AddIsekaiStaticVisual(w.desc,w.Key("Stalk").c_str(),PrimitiveMeshKind::Cylinder,
            {p.x,p.y+height*.5f,p.z},{.055f,height,.055f},w.k.herb);
        AddIsekaiStaticVisual(w.desc,w.Key("Seed").c_str(),PrimitiveMeshKind::Octahedron,
            {p.x,p.y+height+.06f,p.z},{.19f,.27f,.16f},w.k.grain);
    }
    w.prefix="DryOrchard";int variant=0;
    // Both trunks lie on the signed orchard slope. The old half-house plot
    // remains at (11.4,33) with all repair proxies; its front stays clear.
    for(Point2 t:{Point2{20.8f,34.1f},Point2{31.0f,36.0f}}){
        V3 p=At(t.x,0,t.z);if(!GreenfallTerrain::SampleWorldHeight(p.x,p.z,p.y)){++misses;continue;}
        AddIsekaiTreeAsset(w.desc,w.Key("Tree").c_str(),p,w.k.wood,{.18f,.55f,.24f,1.f},{.12f,.42f,.18f,1.f},++variant);
    }
    if(misses)std::printf("[Greenfall] %d planting anchors lacked source terrain; omitted, not placed at Y=0.\n",misses);
}
inline void Add(Builder& w){
    struct Shape{Panel a,b; bool two;};
    // Meter-authored main wing + annex sections, matching the signed polygons.
    static constexpr Shape shapes[]={
        {{-33,-27,-21,-10},{-21,-16,-18,-10},true},{{20,-28,34,-10},{34,-22,37,-16},true},
        {{-35,12,-25,20.55f},{},false},{{-5,-37,5,-28.65f},{},false},
        {{20,18,28,24},{23,24,28,26},true},{{-18,-29,-11,-23},{},false},
        {{-28,38,-22.5f,43},{},false},{{9,1,15,4.3f},{},false}};
    const auto& k=w.k;
    const Skin skins[]={
        {{.74f,.57f,.38f,1},k.roof,k.darkWood,k.tavernDeck,1.50f,false},
        {{.67f,.71f,.69f,1},k.guildTrim,k.darkWood,k.guildStone,1.72f,false},
        {{.69f,.52f,.29f,1},k.leather,k.darkWood,k.wood,1.33f,false},
        {{.65f,.63f,.49f,1},k.guildTrim,k.darkWood,k.stone,1.21f,false},
        {{.78f,.65f,.45f,1},k.roof,k.darkWood,k.wood,1.18f,false},
        {{.64f,.66f,.48f,1},k.leather,k.darkWood,k.wood,1.10f,false},
        {k.wood,k.tavernDeck,k.darkWood,k.wood,.61f,true},
        {k.wood,k.cloth,k.darkWood,k.tavernDeck,.34f,true}};
    static_assert(sizeof(shapes)/sizeof(Shape)==sizeof(Buildings)/sizeof(PlanBuilding),"update signed wings");
    for(unsigned i=0;i<sizeof(Buildings)/sizeof(PlanBuilding);i++){
        const auto& b=Buildings[i];w.prefix=b.id;
        PanelShell(w,shapes[i].a,b,skins[i]);if(shapes[i].two)PanelShell(w,shapes[i].b,b,skins[i]);
        Perimeter(w,b,skins[i]);Furnish(w,i,b.top);
    }
    w.prefix="PlankBridge";BoardRun(w,Bridge,false,0);
    w.prefix="FishingJetty";int r=0;for(auto d:Dock)BoardRun(w,d,true,r++);
    CropsAndOrchard(w);
}
} // namespace GreenfallLakeTown
inline void AddGreenfallLakesideSetPieces(GameplayTestLevelDesc& desc,const IsekaiSandboxState&,const IsekaiTownVoxelAssetPalette& k){
    GreenfallLakeTown::Builder b{desc,k,{}};GreenfallLakeTown::Add(b);
}
