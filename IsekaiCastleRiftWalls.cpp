#include "IsekaiCastleRiftWalls.h"

#include "IsekaiCastleBattlefield.h"
#include "IsekaiCastleBreach.h"
#include "IsekaiCastleWallSupplyArt.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <numeric>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace IsekaiCastleRift {
namespace {
using Fracture::Box;
using Fracture::V;
using IsekaiSiegeTestMaps::Map;
using Visual = GameplayStaticVisualDesc;
using Role = PhysicsColliderRole;
using Surface = RigidSurfaceCut::Snapshot;
namespace Castle = IsekaiCastleMap;

// The X origin is 8120 m; the same authored edge can round differently on
// adjoining ECS bodies. Do not bridge a real gap or support via a lone edge.
constexpr float kJoin = .0015f;
constexpr float kCell = .34f;
constexpr size_t kNoVisual = static_cast<size_t>(-1);

V Local(DirectX::XMFLOAT3 p) {
    return {p.x-Castle::kWorldOriginX,p.y,p.z-Castle::kWorldOriginZ};
}
DirectX::XMFLOAT3 World(V v) {
    const auto p=Castle::ToWorld({v.x,v.y,v.z});
    return {p.x,p.y,p.z};
}
Box Local(Castle::Bounds b) {
    return {{b.lower.x,b.lower.y,b.lower.z},{b.upper.x,b.upper.y,b.upper.z}};
}
template<class Desc> void Place(Desc& d,Box box) {
    d.position=World(box.Center());
    const auto s=box.Span();
    d.scale={s.x,s.y,s.z};
}
bool Same(EcsEntity a,EcsEntity b) {return a.id==b.id && a.generation==b.generation;}
bool Starts(std::string_view s,std::string_view prefix) {return s.substr(0,prefix.size())==prefix;}
std::string IndexAfter(const std::string& s,std::string_view prefix) {
    return s.substr(prefix.size(),s.find('.',prefix.size())-prefix.size());
}

enum Art { Curtain, Battlement, Ward, Bay, Gatehouse, Supply, ArtCount, Primitive };
struct Part {
    std::string name,node;
    EcsEntity source{};
    Role role=Role::Wall;
    Art art=Primitive;
    size_t visual=kNoVisual;
    Fracture::Brick brick;
    std::vector<Box> solid;
    std::vector<EcsEntity> fragments;
    bool Edited() const {return brick.Revision()!=0;}
    bool Init(Box b) {
        if (!brick.Reset(b,kCell)) return false;
        solid={b};
        return true;
    }
    // Transfer load across masonry and up through the walk and parapets.
    // A thin handrail, roof or coping cannot suspend an entire severed wall.
    int Level() const {
        if (!source.IsValid() || art==Supply) return 3;
        if (role==Role::Ground && brick.Bounds().lo.y<=Castle::kCourtY+kJoin) return 0;
        if (brick.Bounds().lo.y>=Castle::kWallWalkY-kJoin) return 2;
        if (role==Role::Ground || (art==Curtain &&
            brick.Bounds().lo.y>=Castle::kCurtainSolids[6].lower.y-kJoin)) return 1;
        return 0;
    }
};

bool WallName(std::string_view name) {
    for (auto prefix:{"Cloudbreak.Curtain.","Cloudbreak.Parapet.","Cloudbreak.CourtStair.","Cloudbreak.Arrows.",
                     "SiegeTest.WallStair.","SiegeTest.Curtain.",
                     "SiegeTest.Corner.","SiegeTest.Bastion.","SiegeTest.FrontPier.",
                     "Highridge.DefenseArc.","Mistbank.DefenseBattery.","Mistbank.GateFoot.",
                     "Mistbank.SouthCurtainFoot.","Mistbank.Rampart.Rail."})
        if (Starts(name,prefix)) return true;
    // The rampart access flights include their own grounded cheeks.
    return Starts(name,"Mistbank.Rampart.") && (name.find(".Bay")!=name.npos ||
        name.find(".SupplyDeck")!=name.npos || name.find(".Stair.")!=name.npos ||
        name.find(".ArrowCrate")!=name.npos);
}

void AssignSurface(Part& p,Map map) {
    const auto& name=p.name;
    if (Starts(name,"Cloudbreak.Arrows.") || name.find(".ArrowCrate")!=name.npos) {
        p.art=Supply;
    } else if (Starts(name,"Cloudbreak.CourtStair.")) {
        // The original castle retains static treads; only the shared south
        // asset on the expanded maps includes the two authored flights.
        if (map!=Map::Original) {
            p.art=Curtain;
            p.node=Starts(name,Castle::CourtTreadPrefix(1)) ?
                "court_stair_west_tread_" : "court_stair_east_tread_";
            const auto tread=name.substr(name.rfind('.')+1);
            if (tread.size()<2) p.node+='0';
            p.node+=tread;
        }
    } else if (Starts(name,"Cloudbreak.Curtain.")) {
        p.art=Curtain;
        p.node="curtain_"+IndexAfter(name,"Cloudbreak.Curtain.")+
            (p.role==Role::Ground ? "_deck" : "_body");
    } else if (Starts(name,"Cloudbreak.Parapet.")) {
        p.art=Battlement;
        auto span=IndexAfter(name,"Cloudbreak.Parapet.");
        if (span=="Gatehouse") span=std::to_string(Castle::kFrontParapetSpans.size()-1);
        p.node=name.find(".Merlon.")==name.npos ? "sill_"+span+"_0" :
            "pier_"+span+"_"+name.substr(name.rfind('.')+1);
    } else if (map==Map::Castle && Starts(name,"SiegeTest.")) {
        p.art=Ward;
        if (Starts(name,"SiegeTest.WallStair."))
            p.node=name.find(".West.")!=name.npos ? "HighridgeStairWest" : "HighridgeStairEast";
        else if (Starts(name,"SiegeTest.FrontPier."))
            p.node=name.find(".West.")!=name.npos ? "HighridgeSouthFootingWest" : "HighridgeSouthFootingEast";
        else if (Starts(name,"SiegeTest.Bastion."))
            p.node="HighridgeBastion"+IndexAfter(name,"SiegeTest.Bastion.");
        else if (Starts(name,"SiegeTest.Corner.")) {
            const auto i=IndexAfter(name,"SiegeTest.Corner.");
            p.node="HighridgeCurtain"+i;
            if (name.find(".Guard")!=name.npos)
                for (size_t n=1;n+1<std::size(IsekaiSiegeTestMaps::CastleWalls);++n)
                    if (i==std::to_string(n))
                        p.node="HighridgeCornerGuard"+i+(IsekaiHighridgeWallJoints::At(n).outer ? "Outer" : "Inner");
        } else p.node="HighridgeCurtain"+IndexAfter(name,"SiegeTest.Curtain.");
    }
}

Box VisualBounds(const Visual& v) {
    const auto mid=Local(v.position);
    const auto half=V{v.scale.x,v.scale.y,v.scale.z}*.5f;
    return {mid-half,mid+half};
}
Box PhysicalBounds(const EcsTransformComponent& pose,const EcsColliderComponent& c) {
    const auto s=pose.scale;
    const V center=Local(pose.position)+V{c.center.x*s.x,c.center.y*s.y,c.center.z*s.z};
    const V r{c.halfExtents.x*s.x,c.halfExtents.y*s.y,c.halfExtents.z*s.z};
    return {center-r,center+r};
}

// Non-solid roof courses only supply material to the fracture graph. A
// detached top must never become another walkable floor or support the tower.
// HighridgeWardCourt.py authors a short ridge and a 23 cm overhang. Mistbank
// instead has an existing cornice box and a pyramid with a single peak.
bool RoofCourses(std::vector<Part>& parts,const std::string& name,const std::string& node,
                 Box envelope,V ridge,size_t visual=kNoVisual) {
    const auto size=envelope.Span();
    const auto center=envelope.Center();
    const auto n=static_cast<unsigned>(std::ceil(size.y/kCell));
    for (unsigned i=0;i<n;++i) {
        const float fraction=float(i)/n;
        const auto half=size*(.5f*(1.f-fraction))+ridge*fraction;
        auto& p=parts.emplace_back();
        p.name=name;
        p.node=node;
        p.art=visual==kNoVisual ? Ward : Primitive;
        p.visual=visual;
        const float y0=envelope.lo.y+fraction*size.y;
        const float y1=i+1==n ? envelope.hi.y : envelope.lo.y+float(i+1)/n*size.y;
        if (!p.Init({{center.x-half.x,y0,center.z-half.z},{center.x+half.x,y1,center.z+half.z}}))
            return false;
    }
    return true;
}

// Read the mounted native proxies, not a second guess about which fallback
// art survived admission. Entity IDs, transforms and accepted visuals come
// from this visit. Non-colliding trim comes from the original wall recipe.
bool Collect(const EcsWorld& world,const Castle::Geometry& geometry,Map map,
             const IsekaiCastleBreach::Panel& panel,std::vector<Part>& parts) {
    const auto& visuals=geometry.StaticVisuals();
    std::unordered_multimap<std::string_view,size_t> byName;
    for (size_t i=0;i<visuals.size();++i)
        if (WallName(visuals[i].name)) byName.emplace(visuals[i].name,i);
    for (auto root:geometry.OwnedCollisionRoots()) {
        const auto* name=world.GetName(root);
        if (!name || !WallName(name->name)) continue;
        const auto* pose=world.GetTransform(root);
        const auto* c=world.GetCollider(root);
        if (!pose || !c || !c->enabled || c->isTrigger || c->shape!=EcsColliderShape::Box ||
            (c->role!=Role::Wall && c->role!=Role::Ground)) return false;
        auto& part=parts.emplace_back();
        part.name=name->name;
        part.source=root;
        part.role=c->role;
        if (!part.Init(PhysicalBounds(*pose,*c))) return false;
        AssignSurface(part,map);
        const auto range=byName.equal_range(part.name);
        for (auto it=range.first;it!=range.second;++it) {
            const auto& v=visuals[it->second];
            if (v.position.x==pose->position.x && v.position.y==pose->position.y &&
                v.position.z==pose->position.z) {
                part.visual=it->second;
                break;
            }
        }
        if (part.art==Primitive && part.visual==kNoVisual) return false;
    }
    if (parts.empty()) return false;
    if (map==Map::Castle) {
        using namespace IsekaiSiegeTestMaps;
        for (size_t i=1;i<std::size(CastleWalls);++i) {
            bool ok=true;
            ForEachCurtainPart(CastleWalls[i-1],CastleWalls[i],true,
                [&](const char* tag,Castle::Bounds b,MasonryKind,bool solid) {
                    if (solid) return;
                    auto& p=parts.emplace_back();
                    p.art=Ward;
                    p.name="SiegeTest.Curtain."+std::to_string(i)+tag;
                    p.node="HighridgeCurtain"+std::to_string(i);
                    if (!p.Init(Local(b))) ok=false;
                });
            if (!ok) return false;
        }
        for (int side:{-1,1}) {
            auto& cap=parts.emplace_back();
            cap.name=side<0 ? "SiegeTest.FrontPier.West.Cap" : "SiegeTest.FrontPier.East.Cap";
            AssignSurface(cap,map);
            if (!cap.Init(Local(IsekaiSiegeCastleDetail::SouthWallPierCap(side)))) return false;
        }
        for (size_t i=1;i+1<std::size(CastleWalls);++i) {
            const auto tower=IsekaiHighridgeBastion::At(i);
            const auto b=Local(tower.body);
            const auto id=std::to_string(i);
            const bool alongX=i==1 || i==4 || i==5 || i==8;
            constexpr float eave=.23f,beam=.065f;
            if (!RoofCourses(parts,"SiegeTest.Bastion."+id+".Roof","HighridgeBastion"+id,
                {{b.lo.x-eave-beam,b.hi.y-beam,b.lo.z-eave-beam},
                 {b.hi.x+eave+beam,tower.roofTop,b.hi.z+eave+beam}},
                alongX ? V{.68f,0,beam} : V{beam,0,.68f})) return false;
        }
    } else if (map==Map::City) {
        for (size_t i=0;i<visuals.size();++i) {
            const auto& v=visuals[i];
            if (!Starts(v.name,"SiegeTest.Bastion.")) continue;
            if (v.kind==PrimitiveMeshKind::Pyramid) {
                if (!RoofCourses(parts,v.name,{},VisualBounds(v),{},i)) return false;
            } else if (v.name.find(".Cornice")!=v.name.npos) {
                auto& cornice=parts.emplace_back();
                cornice.name=v.name;
                cornice.visual=i;
                if (!cornice.Init(VisualBounds(v))) return false;
            }
        }
    }
    if (!panel.RouteOpen()) {
        const auto section=Castle::kIntactBreachSection;
        for (bool deck:{false,true}) {
            auto& p=parts.emplace_back();
            p.source=deck ? panel.DeckCap() : panel.Wall();
            p.role=deck ? Role::Ground : Role::Wall;
            p.art=Bay;
            p.node=deck ? "breakaway_panel_deck" : "breakaway_panel_body";
            const auto* c=world.GetCollider(p.source);
            const auto* name=world.GetName(p.source);
            if (!c || !name || !c->enabled || c->role!=p.role ||
                !p.Init(Local(deck ? section.deck : section.masonry))) return false;
            p.name=name->name;
        }
    }
    return true;
}

void Append(Change& change,Fracture::Delta delta) {
    change.cut+=delta.cut;
    change.detached+=delta.detached;
    for (const Box& b:delta.rubble) {
        if (change.rubble.empty()) change.bounds=b;
        else change.bounds={Fracture::Min(change.bounds.lo,b.lo),Fracture::Max(change.bounds.hi,b.hi)};
        change.rubble.push_back(b);
    }
}
void Refresh(Part& part) {
    part.solid.clear();
    part.brick.Boxes(true,part.solid);
}

bool Bonded(Box a,Box b) {
    const auto overlap=Fracture::Min(a.hi,b.hi)-Fracture::Max(a.lo,b.lo);
    return overlap.x>=-kJoin && overlap.y>=-kJoin && overlap.z>=-kJoin &&
           (int(overlap.x>kJoin)+int(overlap.y>kJoin)+int(overlap.z>kJoin)>=2);
}

bool Seated(const Part& part,const Box& b,Map map) {
    if (part.Level()!=0) return false;
    // The original curtain has a level foundation even above graded ground.
    // Extended wall sections and footings continue below their terrain mesh.
    if (b.lo.y<=part.brick.Bounds().lo.y+kJoin && part.brick.Bounds().lo.y<=Castle::kCourtY+kJoin)
        return true;
    const auto at=b.Center();
    return b.lo.y<=IsekaiSiegeTestMaps::TriangleHeight(map,at.x,at.z)+kJoin;
}

bool Available(const Part& part,bool bayLive) {return part.art!=Bay || bayLive;}

// The first pass removes isolated interiors within each brick. Resolve
// cross-brick bonds on its merged solids, not on the entire city voxel grid.
// Reachability is recomputed from the ground: two floating pieces cannot
// support one another merely because neither has been processed yet.
Change Excise(std::vector<Part>& parts,Map map,bool bayLive,const Fracture::Carve& op) {
    Change result;
    for (auto& part:parts) {
        if (!Available(part,bayLive) || !part.brick.Bounds().Intersects(op.Extent())) continue;
        auto delta=part.brick.Apply(op,[](Box){return true;});
        if (!delta.Changed()) continue;
        Refresh(part);
        Append(result,std::move(delta));
    }
    if (!result.Changed()) return result;

    struct Node {
        Box b;
        int level;
        bool seated;
        std::vector<size_t> next;
    };
    std::vector<Node> nodes;
    std::vector<size_t> queue;
    for (const auto& part:parts) {
        if (!Available(part,bayLive)) continue;
        for (Box b:part.solid) {
            const bool seated=Seated(part,b,map);
            if (seated) queue.push_back(nodes.size());
            nodes.push_back({b,part.Level(),seated,{}});
        }
    }
    std::vector<size_t> order(nodes.size());
    std::iota(order.begin(),order.end(),size_t{0});
    std::sort(order.begin(),order.end(),[&](size_t a,size_t b){return nodes[a].b.lo.x<nodes[b].b.lo.x;});
    for (size_t i=0;i<order.size();++i) {
        auto& a=nodes[order[i]];
        for (size_t j=i+1;j<order.size();++j) {
            auto& b=nodes[order[j]];
            if (b.b.lo.x>a.b.hi.x+kJoin) break;
            if (!Bonded(a.b,b.b)) continue;
            if (a.level<=b.level) a.next.push_back(order[j]);
            if (b.level<=a.level) b.next.push_back(order[i]);
        }
    }
    for (size_t i=0;i<queue.size();++i) {
        for (size_t n:nodes[queue[i]].next) {
            if (nodes[n].seated) continue;
            nodes[n].seated=true;
            queue.push_back(n);
        }
    }
    size_t first=0;
    for (auto& part:parts) {
        if (!Available(part,bayLive)) continue;
        const size_t end=first+part.solid.size();
        bool lost=false;
        for (size_t i=first;i<end;++i) lost|=!nodes[i].seated;
        if (lost) {
            // Replaying the identical spatial key is idempotent. The extra
            // support pass drops only newly stranded islands, including any
            // in a previously unedited neighbouring cap.
            auto delta=part.brick.Apply(op,[&](Box cell) {
                const auto p=cell.Center();
                for (size_t i=first;i<end;++i)
                    if (nodes[i].seated && nodes[i].b.Contains(p)) return true;
                return false;
            },true);
            Append(result,std::move(delta));
            Refresh(part);
        }
        first=end;
    }
    return result;
}

using Plans=std::array<RigidSurfaceCut::Plan,ArtCount>;
using Surfaces=std::array<Surface,ArtCount>;

void Clip(Plans& plans,Art art,const std::string& node,Box box) {
    constexpr V eps{kJoin,kJoin,kJoin};
    plans[art].push_back({node,{World(box.lo-eps),World(box.hi+eps)}});
}

Box Wrap(Box gap,Box bounds,V margin) {
    // Extend relief only at an original exterior boundary, never through
    // the adjacent solid inside the hole.
    if (gap.lo.x<=bounds.lo.x+kJoin) gap.lo.x-=margin.x;
    if (gap.hi.x>=bounds.hi.x-kJoin) gap.hi.x+=margin.x;
    if (gap.lo.y<=bounds.lo.y+kJoin) gap.lo.y-=margin.y;
    if (gap.hi.y>=bounds.hi.y-kJoin) gap.hi.y+=margin.y;
    if (gap.lo.z<=bounds.lo.z+kJoin) gap.lo.z-=margin.z;
    if (gap.hi.z>=bounds.hi.z-kJoin) gap.hi.z+=margin.z;
    return gap;
}

// Highridge batches each end joint with the incoming straight section. A
// corner overlaps that run over half its width and the two voxel grids need
// not line up. Subtract surviving neighbours before cutting their shared node.
void KeepSolid(std::vector<Box>& gaps,Box solid) {
    const auto append=[&](V lo,V hi) {
        const auto d=hi-lo;
        if (d.x>kJoin && d.y>kJoin && d.z>kJoin) gaps.push_back({lo,hi});
    };
    for (size_t i=gaps.size();i>0;--i) {
        const Box a=gaps[i-1];
        const V l=Fracture::Max(a.lo,solid.lo),h=Fracture::Min(a.hi,solid.hi);
        if (h.x-l.x<=kJoin || h.y-l.y<=kJoin || h.z-l.z<=kJoin) continue;
        gaps[i-1]=gaps.back();
        gaps.pop_back();
        append(a.lo,{l.x,a.hi.y,a.hi.z});
        append({h.x,a.lo.y,a.lo.z},a.hi);
        append({l.x,a.lo.y,a.lo.z},{h.x,l.y,a.hi.z});
        append({l.x,h.y,a.lo.z},{h.x,a.hi.y,a.hi.z});
        append({l.x,l.y,a.lo.z},{h.x,h.y,l.z});
        append({l.x,l.y,h.z},{h.x,h.y,a.hi.z});
    }
}

// Only the new internal faces need stone. A complete replacement cube under
// a GLB would fill the authored mortar and cover undamaged relief. Extrude
// the shared rectangle into the surviving solid, not across the passage.
void LineFace(std::vector<Visual>& out,Box gap,Box solid) {
    auto lo=Fracture::Max(gap.lo,solid.lo);
    auto hi=Fracture::Min(gap.hi,solid.hi);
    const auto d=hi-lo;
    if (d.x<-kJoin || d.y<-kJoin || d.z<-kJoin ||
        int(d.x>kJoin)+int(d.y>kJoin)+int(d.z>kJoin)!=2) return;
    constexpr float skin=.042f;
    if (d.x<=kJoin) {if (hi.x==solid.hi.x) lo.x=hi.x-skin; else hi.x=lo.x+skin;}
    if (d.y<=kJoin) {if (hi.y==solid.hi.y) lo.y=hi.y-skin; else hi.y=lo.y+skin;}
    if (d.z<=kJoin) {if (hi.z==solid.hi.z) lo.z=hi.z-skin; else hi.z=lo.z+skin;}
    Visual face{};
    face.name="Castle.Rift.BrokenStone";
    face.color={.43f,.36f,.29f,1.f};
    face.materialFlags=PrimitiveMaterialFlag_BlockSurface;
    face.textureTiling=2.0f;
    Place(face,{lo,hi});
    out.push_back(std::move(face));
}

bool SamePlan(const Surface& current,const RigidSurfaceCut::Plan& next) {
    if (!current) return next.empty();
    if (current->size()!=next.size()) return false;
    const auto equal=[](auto a,auto b) {return a.x==b.x && a.y==b.y && a.z==b.z;};
    for (size_t i=0;i<next.size();++i) {
        const auto& a=current->at(i);
        const auto& b=next[i];
        if (a.node!=b.node || !equal(a.world.lower,b.world.lower) || !equal(a.world.upper,b.world.upper))
            return false;
    }
    return true;
}

float StockSeat(Box whole,bool trough) {
    return trough ? whole.lo.y+Castle::kSupplyVisualSlots[0].y+Castle::kSupplyBundleMinimumY : whole.hi.y;
}

// The live trough and its stock are distinct instances. Mistbank instead
// uses a level primitive for the chest, two non-solid straps and the same
// stock mesh on its lid. Project the real remaining lid, not an HP flag.
void SupplyVisuals(Plans& plans,const Part& p,const std::vector<Box>& gaps,
                   const std::vector<Visual>& original,std::vector<bool>& replaced,std::vector<Visual>& out) {
    const auto b=p.brick.Bounds();
    const bool trough=p.visual==kNoVisual;
    const float seat=StockSeat(b,trough);
    for (auto gap:gaps) {
        if (trough)
            for (const auto* node:{"raised_wooden_base","dropped_front","lined_slots","supply_badge"})
                Clip(plans,Supply,node,gap);
        if (gap.lo.y<=seat+kJoin && gap.hi.y>=seat-kJoin) {
            gap.lo.y=seat-.01f;
            gap.hi.y=seat+.10f; // existing bundle spans 80 mm above its binding
            Clip(plans,Supply,"visible_stock",gap);
        }
    }
    if (trough) return;
    const auto prefix=p.name.substr(0,p.name.rfind('.'));
    const auto west=prefix+".StrapW",east=prefix+".StrapE";
    for (size_t i=0;i<original.size();++i) {
        const auto& strap=original[i];
        if (strap.name!=west && strap.name!=east) continue;
        replaced[i]=true;
        const auto strapBox=VisualBounds(strap);
        for (auto s:p.solid) {
            const auto seated=Wrap(s,b,{0.f,.012f,.012f});
            const Box slice{Fracture::Max(strapBox.lo,seated.lo),Fracture::Min(strapBox.hi,seated.hi)};
            if (!slice.Valid()) continue;
            auto v=strap;
            Place(v,slice);
            out.push_back(std::move(v));
        }
    }
}

void Rebuild(StaticWorldLayer& layer,const std::vector<Visual>& original,
             const std::vector<Part>& parts,Surfaces& snapshots) {
    Plans plans;
    std::vector<Visual> visuals;
    std::vector<bool> replaced(original.size()),damagedRoof(original.size());
    for (const auto& p:parts) {
        if (p.Edited() && p.visual!=kNoVisual && original[p.visual].kind==PrimitiveMeshKind::Pyramid)
            damagedRoof[p.visual]=true;
    }
    visuals.reserve(original.size());
    std::vector<Box> gaps,neighbours;
    for (const auto& part:parts) {
        const bool steppedRoof=part.visual!=kNoVisual && damagedRoof[part.visual];
        if (!part.Edited() && !steppedRoof) continue;
        const auto b=part.brick.Bounds();
        const bool tower=part.source.IsValid() && Starts(part.name,"SiegeTest.Bastion.");
        if (part.visual!=kNoVisual) {
            replaced[part.visual]=true;
            for (Box s:part.solid) {
                Visual v=original[part.visual];
                // Only the touched city pyramid is rebuilt. Keep the peak if
                // intact; lower surviving courses stay flat, not mini-roofs.
                if (steppedRoof && (part.Edited() || b.hi.y<VisualBounds(v).hi.y-kJoin))
                    v.kind=PrimitiveMeshKind::Cube;
                Place(v,s);
                visuals.push_back(std::move(v));
            }
        }
        if (part.art==Primitive) continue;
        gaps.clear();
        part.brick.Boxes(false,gaps);
        if (part.art==Supply) {
            SupplyVisuals(plans,part,gaps,original,replaced,visuals);
            continue;
        }
        neighbours.clear();
        if (part.art==Ward || (part.art==Curtain && part.visual==kNoVisual)) {
            for (const auto& other:parts) {
                if (&other==&part || other.art!=part.art ||
                    (part.art==Ward && other.node!=part.node) ||
                    !Bonded(b,other.brick.Bounds())) continue;
                // Shared stair skins omit the hidden face against a neighbour
                // and the 30 cm landing. Close it when that neighbour is lost.
                if (part.art==Curtain && !Starts(part.name,"Cloudbreak.CourtStair.") &&
                    !Starts(other.name,"Cloudbreak.CourtStair.")) continue;
                for (Box s:other.solid) {
                    if (!Bonded(b,s)) continue;
                    neighbours.push_back(s);
                    KeepSolid(gaps,s);
                }
            }
        }
        for (auto gap:gaps) {
            Clip(plans,part.art,part.node,tower ? Wrap(gap,b,{.32f,0,.32f}) : gap);
            if (part.art==Curtain) {
                // batched_fronts extends 89 mm past the original two faces.
                constexpr Box facade{{Castle::kGateX-4.98f,Castle::kCourtY,Castle::kFrontOuterZ-.09f},
                    {Castle::kGateX+4.98f,Castle::kWallWalkY,Castle::kFrontInnerZ+.09f}};
                if (gap.Intersects(facade))
                    Clip(plans,Gatehouse,"batched_fronts",Wrap(gap,b,{0,0,.1f}));
            }
            if (part.visual==kNoVisual) {
                for (auto s:part.solid) LineFace(visuals,gap,s);
                for (auto s:neighbours) LineFace(visuals,gap,s);
            }
        }
    }
    for (size_t i=0;i<original.size();++i) if (!replaced[i]) visuals.push_back(original[i]);
    for (size_t i=0;i<plans.size();++i) {
        if (SamePlan(snapshots[i],plans[i])) continue;
        if (plans[i].empty()) snapshots[i].reset();
        else snapshots[i]=std::make_shared<const RigidSurfaceCut::Plan>(std::move(plans[i]));
    }
    layer.BuildFromGameplayStaticVisuals(visuals,Castle::kLayer);
}

// Stage all replacement roots before mutating the old solid. Only touched
// bricks rotate their owners; an unrelated deck retains its support keys.
bool Replace(EcsWorld& world,const std::vector<Part>& old,std::vector<Part>& next,bool takeBay) {
    GameplayTestLevelDesc desc{};
    desc.name="Castle.Rift.Remainder";
    std::vector<size_t> changed;
    for (size_t i=0;i<next.size();++i) {
        const auto& p=next[i];
        if (!p.source.IsValid() || (p.brick.Revision()==old[i].brick.Revision() && !(takeBay && p.art==Bay)))
            continue;
        if (!world.GetCollider(p.source)) return false;
        changed.push_back(i);
        for (Box b:p.solid) {
            auto& root=desc.primitives.emplace_back();
            root.name=p.name;
            root.colliderRole=p.role;
            root.hasRenderable=false;
            Place(root,b);
        }
    }
    std::vector<EcsEntity> spawned;
    if (!desc.primitives.empty() && !SpawnGameplaySceneContents(world,desc,spawned)) return false;
    size_t offset=0;
    for (size_t i:changed) {
        auto& p=next[i];
        world.GetCollider(p.source)->enabled=false;
        RetireGameplaySceneContents(world,p.fragments);
        p.fragments.assign(spawned.begin()+offset,spawned.begin()+offset+p.solid.size());
        offset+=p.solid.size();
    }
    return true;
}
} // namespace

struct Walls::State {
    EcsWorld* world=nullptr;
    IsekaiCastleBattle::BattlefieldVisit* visit=nullptr;
    IsekaiCastleBreach::Panel* panel=nullptr;
    EcsEntity anchor{},bayWall{},bayDeck{};
    std::uint64_t epoch=0;
    Map map=Map::Original;
    bool editedBay=false,wasDamageable=false,hadHurtbox=false;
    std::vector<Part> parts;
    std::vector<EcsEntity> extra;
    struct Owner {EcsEntity root; bool bay;};
    std::unordered_map<std::uint64_t,Owner> owners;
    Surfaces cuts{};

    bool Live() const {
        return epoch==world->GetWorldLifetimeEpoch() && world->IsAlive(anchor) &&
            visit->ActiveStaticLayer() && !visit->Structure().OwnedCollisionRoots().empty() &&
            Same(visit->Structure().OwnedCollisionRoots().front(),anchor);
    }
    bool BayLive() const {
        const auto phase=panel->CurrentPhase();
        return (phase==IsekaiCastleBreach::Phase::Intact || phase==IsekaiCastleBreach::Phase::SealedAfterFailure)
            && Same(panel->Wall(),bayWall) && Same(panel->DeckCap(),bayDeck) &&
            world->IsAlive(bayWall) && world->IsAlive(bayDeck);
    }
    void Index() {
        extra.clear();
        owners.clear();
        for (const auto& p:parts) {
            if (!p.source.IsValid()) continue;
            const bool bay=p.art==Bay;
            if (!p.Edited() && !(bay && editedBay)) owners.emplace(p.source.id,Owner{p.source,bay});
            for (auto root:p.fragments) {
                extra.push_back(root);
                owners.emplace(root.id,Owner{root,bay});
            }
        }
    }
};

Walls::Walls()=default;
Walls::~Walls()=default;

bool Walls::Bind(EcsWorld& world,IsekaiCastleBattle::BattlefieldVisit& visit,IsekaiCastleBreach::Panel& panel) {
    if (state_) {
        if (state_->world!=&world || state_->Live()) return false;
        Clear(world);
    }
    const auto& geometry=visit.Structure();
    if (!geometry.Mounted() || !visit.ActiveStaticLayer() || !visit.ActiveStaticLayer()->IsEnabled() ||
        panel.CurrentPhase()==IsekaiCastleBreach::Phase::Empty ||
        panel.CurrentPhase()==IsekaiCastleBreach::Phase::AwaitingPublication || !world.IsAlive(panel.Wall()) ||
        !world.IsAlive(panel.DeckCap())) return false;
    auto pending=std::make_unique<State>();
    pending->map=IsekaiSiegeTestMaps::Selected();
    pending->world=&world;
    pending->epoch=world.GetWorldLifetimeEpoch();
    pending->visit=&visit;
    pending->panel=&panel;
    pending->anchor=geometry.OwnedCollisionRoots().front();
    pending->bayWall=panel.Wall();
    pending->bayDeck=panel.DeckCap();
    if (!pending->Live() || !Collect(world,geometry,pending->map,panel,pending->parts)) return false;
    pending->Index();
    std::vector<Fracture::Layout> src;
    auto area=pending->parts.front().brick.Bounds();
    for(const auto& p:pending->parts) {
        src.emplace_back(p.brick,p.Level(),!Available(p,pending->BayLive()));
        area.lo=Fracture::Min(area.lo,p.brick.Bounds().lo);
        area.hi=Fracture::Max(area.hi,p.brick.Bounds().hi);
    }
    Fracture::Topology topo;
    if(topo.Build(src,[map=pending->map](const Fracture::Tile& t,float x,float z) {
        const auto g=IsekaiSiegeTestMaps::TriangleHeight(map,x,z);
        return t.lo.y<=Castle::kCourtY+kJoin?std::max(t.lo.y,g):g;
    })) {
        for(auto& t:topo.tiles)if(pending->parts[t.source].art==Bay)t.mask|=2u;
        Fracture::Heightfield h;
        h.lower={std::floor(area.lo.x)-56.f,0,std::floor(area.lo.z)-56.f};
        h.pitch=.5f;
        h.nx=unsigned(std::ceil((area.hi.x+56.f-h.lower.x)/h.pitch))+1;
        h.nz=unsigned(std::ceil((area.hi.z+56.f-h.lower.z)/h.pitch))+1;
        h.heights.reserve(size_t(h.nx)*h.nz);
        for(unsigned z=0;z<h.nz;++z)for(unsigned x=0;x<h.nx;++x)
            h.heights.push_back(IsekaiSiegeTestMaps::TriangleHeight(pending->map,h.lower.x+x*h.pitch,h.lower.z+z*h.pitch));
        gpu_.Init(topo,h,{Castle::kWorldOriginX,0.f,Castle::kWorldOriginZ});
    }
    state_=std::move(pending);
    return true;
}

void Walls::Clear(EcsWorld& world) {
    if (!state_ || state_->world!=&world) return;
    gpu_.Reset();
    auto old=std::move(state_);
    if (old->epoch!=world.GetWorldLifetimeEpoch()) return;
    if (!old->Live()) return;
    old->visit->PublishWallFragments(world,{});
    RetireGameplaySceneContents(world,old->extra);
    bool dirty=false;
    for (const auto& p:old->parts) {
        if (!p.Edited() && !(old->editedBay && p.art==Bay)) continue;
        dirty=true;
        if (!p.source.IsValid() || (p.art==Bay && !old->BayLive())) continue;
        if (auto* c=world.GetCollider(p.source)) c->enabled=true;
    }
    if (old->editedBay && old->BayLive()) {
        if (auto* hp=world.GetDamageableWorld(old->bayWall)) hp->enabled=old->wasDamageable;
        if (auto* h=world.GetHurtbox(old->bayWall)) h->enabled=old->hadHurtbox;
    }
    if (dirty) old->visit->ActiveStaticLayer()->BuildFromGameplayStaticVisuals(
        old->visit->Structure().StaticVisuals(),Castle::kLayer);
}

bool Walls::BayLive() const {return state_ && state_->Live() && state_->BayLive();}
Change Walls::Apply(EcsWorld& world,const Fracture::Carve& op) {
    return Edit(world,&op,nullptr);
}
Change Walls::Publish(EcsWorld& world,const Fracture::Publication& record) {
    return Edit(world,nullptr,&record);
}
Change Walls::Edit(EcsWorld& world,const Fracture::Carve* op,const Fracture::Publication* record) {
    Change failed;
    failed.failed=true;
    if (!state_ || state_->world!=&world || !state_->Live() || (!record && (!op || !op->Valid()))) return failed;
    auto& state=*state_;
    const bool bayLive=state.BayLive();
    if (state.editedBay && !bayLive) return failed;
    auto next=state.parts;
    Change result;
    if(record) {
        if(record->removed.size()!=next.size())return failed;
        result.cut=record->cut;
        result.detached=record->detached;
        for(size_t i=0;i<next.size();++i) {
            auto& p=next[i];
            const auto& ids=record->removed[i];
            if(ids.empty()||!Available(p,bayLive))continue;
            Fracture::Delta delta;
            if(!p.brick.Publish(ids,delta.rubble))return failed;
            Append(result,std::move(delta));
            Refresh(p);
        }
        if(result.rubble.empty())return {};
    } else result=Excise(next,state.map,bayLive,*op);
    if (!result.Changed()) return result;
    const bool takeBay=!state.editedBay && std::any_of(next.begin(),next.end(),
        [](const Part& p){return p.art==Bay && p.Edited();});
    if (!Replace(world,state.parts,next,takeBay)) return failed;
    if (takeBay) {
        state.editedBay=true;
        // The old single-panel hurtbox would otherwise catch a shot even
        // through air. The caller resolves subsequent hits on actual solids.
        if (auto* hp=world.GetDamageableWorld(state.bayWall)) {
            state.wasDamageable=hp->enabled;
            hp->enabled=false;
        }
        if (auto* h=world.GetHurtbox(state.bayWall)) {
            state.hadHurtbox=h->enabled;
            h->enabled=false;
        }
    }
    state.parts=std::move(next);
    state.Index();
    state.visit->PublishWallFragments(world,state.extra);
    Rebuild(*state.visit->ActiveStaticLayer(),state.visit->Structure().StaticVisuals(),state.parts,state.cuts);
    return result;
}

bool Walls::Owns(std::uint64_t owner) const {
    if (!state_ || !owner || !state_->Live()) return false;
    const auto found=state_->owners.find(owner);
    if (found==state_->owners.end() || (found->second.bay && !state_->BayLive())) return false;
    const auto* shape=state_->world->GetCollider(found->second.root);
    return shape && shape->enabled && !shape->isTrigger;
}
bool Walls::OwnsBay(std::uint64_t owner) const {
    return Owns(owner) && state_->owners.at(owner).bay;
}
bool Walls::BayEdited() const {return state_ && state_->Live() && state_->editedBay;}
const std::vector<EcsEntity>& Walls::ExtraRoots() const {
    static const std::vector<EcsEntity> empty;
    return state_ && state_->Live() ? state_->extra : empty;
}

Surface Walls::CurtainCuts() const {return state_ && state_->Live() ? state_->cuts[Curtain] : Surface{};}
Surface Walls::BattlementCuts() const {return state_ && state_->Live() ? state_->cuts[Battlement] : Surface{};}
Surface Walls::WardCuts() const {return state_ && state_->Live() ? state_->cuts[Ward] : Surface{};}
Surface Walls::BayCuts() const {return BayEdited() ? state_->cuts[Bay] : Surface{};}
Surface Walls::GatehouseCuts() const {return state_ && state_->Live() ? state_->cuts[Gatehouse] : Surface{};}
Surface Walls::SupplyCuts() const {return state_ && state_->Live() ? state_->cuts[Supply] : Surface{};}

std::array<std::uint8_t,4> Walls::SupplySlots(const EcsWorld& world,const Castle::Geometry& structure) {
    static_assert(Castle::kWallSupplySites.size()==2 && IsekaiMistbankRampart::kAccess.size()==2);
    static_assert(Castle::kSupplyArtSlots<=8);
    static const auto names=[] {
        std::array<std::string,4> ids;
        for (size_t i=0;i<2;++i) {
            ids[i]=Castle::kWallSupplySites[i].bin.id;
            ids[i+2]=std::string(IsekaiMistbankRampart::kAccess[i].id)+".ArrowCrate";
        }
        return ids;
    }();
    std::array<std::uint8_t,4> slots{};
    for (auto entity:structure.OwnedCollisionRoots()) {
        const auto* name=world.GetName(entity);
        if (!name) continue;
        const auto found=std::find(names.begin(),names.end(),name->name);
        if (found==names.end()) continue;
        const auto* c=world.GetCollider(entity);
        const auto* pose=world.GetTransform(entity);
        if (!pose || !c || !c->enabled || c->isTrigger || c->role!=Role::Wall || c->shape!=EcsColliderShape::Box)
            continue;
        const auto index=static_cast<size_t>(found-names.begin());
        const auto whole=Local(index<2 ? IsekaiCastleInterior::Footprint(Castle::kWallSupplySites[index].bin)
            : IsekaiMistbankRampart::CrateBounds(IsekaiMistbankRampart::kAccess[index-2]));
        const auto bearing=PhysicalBounds(*pose,*c);
        const auto seat=StockSeat(whole,index<2);
        if (!bearing.Valid() || bearing.lo.y>=seat || bearing.hi.y<seat-kJoin) continue;
        // Test the centre binding of each row, not any surviving splinter
        // of the same named proxy. The deck below is not the stock support.
        for (size_t row=0;row<Castle::kSupplyArtSlots;++row) {
            const auto at=Castle::kSupplyVisualSlots[row];
            const auto x=whole.Center().x+at.x,z=whole.Center().z+at.z;
            if (x>=bearing.lo.x-kJoin && x<=bearing.hi.x+kJoin &&
                z>=bearing.lo.z-kJoin && z<=bearing.hi.z+kJoin)
                slots[index]|=static_cast<std::uint8_t>(1u<<row);
        }
    }
    return slots;
}
}
