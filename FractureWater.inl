// AI_NAV_PHYSICS_WATER_LOAD. Included in FractureAssembly.cpp.
// Cache the exposed outlines of the remaining bearing courses. Slice at
// actual jambs and piers first, then at water pitch. Each projected strip
// contributes at most one face per side, even with internal rooms.
void Assembly::WaterProfile(Frame& f){
    f.rebuild=false;
    f.hull.clear();f.centre={};f.weight=0;f.base=1.e8f;f.rooted=true;
    std::vector<Box> columns;
    auto previous=std::move(f.cuts);
    f.cuts.clear();
    f.perforations.clear();
    std::vector<U> damaged;
    const float pitch=groundSurface.pitch;
    for(U ti:f.tiles){
        const auto& t=tiles[ti];
        const auto& b=supports[ti];
        f.rooted&=finishes[ti].Tree();
        // StructureLoads counted the standing cells. Use an exact box for
        // undamaged tiles, reslicing only those with missing material.
        if(!f.geometry){
            if(!b.standing)continue;
            if(b.standing==t.count){
                f.centre=f.centre+((t.lo+t.hi)*.5f-f.reach.lo)*b.weight;
                f.weight+=b.weight;
                if(b.initial){
                    columns.push_back({t.lo,t.hi});
                    f.base=std::min(f.base,t.lo.y);
                }
                continue;
            }
        }
        const float weight=Volume(t.pitch)*Density(finishes[ti])*standardGravity;
        const U row=t.n.x*t.n.z;
        U removed=0;
        for(U j=0;j<t.count;++j){
            const U i=t.base+j;
            if(owners[i]){++removed;continue;}
            f.centre=f.centre+(Centre(i)-f.reach.lo)*weight;
            f.weight+=weight;
            if(j>=row||!b.initial)continue;
            U levels=1;
            while(levels<t.n.y&&!owners[i+levels*row])++levels;
            V lo=Centre(i)-t.pitch*.5f;
            f.base=std::min(f.base,lo.y);
            columns.push_back({lo,lo+V{t.pitch.x,t.pitch.y*levels,t.pitch.z}});
        }
        if(b.initial&&removed&&removed<t.count)damaged.push_back(ti);
    }
    if(!f.weight||columns.empty())return;
    // Retain only the weakest connected throat in each damaged bearing
    // block. Rebuild on a geometry edit, never each simulation substep.
    // Examine both exposed faces along the short horizontal axis.
    for(U ti:damaged){
        const auto& t=tiles[ti];
        if(!t.unused||finishes[ti].Timber()||finishes[ti].stone>1.5f)continue;
        const V span=t.hi-t.lo;
        const bool z=span.z<=span.x;
        const float thick=z?span.z:span.x;
        if(span.y<thick||thick>2.3f*pitch)continue;
        const U transverse=z?t.n.x:t.n.z,depth=z?t.n.z:t.n.x;
        const float width=z?t.pitch.x:t.pitch.z;
        const U step=z?t.n.x:1u;
        WeakSection cut{};
        float best=0;
        for(U y=0;y<t.n.y;++y)for(U x=0;x<transverse;++x){
            const U lo=t.base+y*t.n.x*t.n.z+x*(z?1u:t.n.x);
            U left=0,right=0;
            while(left<depth&&owners[lo+left*step])++left;
            while(right<depth-left&&owners[lo+(depth-right-1)*step])++right;
            if(!left&&!right)continue;
            const float loss=float(left+right)/depth;
            if(loss<.4f)continue;
            V mid=Centre(lo);
            if(z)mid.z=.5f*(t.lo.z+t.hi.z);
            else mid.x=.5f*(t.lo.x+t.hi.x);
            const float floor=groundSurface.Sample(mid.x,mid.z);
            if(mid.y<floor+.06f)continue;
            // Record the cut even when a loose block still occupies its
            // original location. Only the frontmost exposed material in a
            // ray can see the differential pressure.
            bool openBed=false;
            if(left==depth){
                openBed=true;
                for(U h=y;h>0&&openBed;--h){
                    const U prev=lo-h*t.n.x*t.n.z;
                    if(Centre(prev).y+.5f*t.pitch.y<=floor+.04f)continue;
                    for(U d=0;d<depth;++d)if(!owners[prev+d*step]){openBed=false;break;}
                }
                f.perforations.push_back({lo,openBed});
            }
            float score=loss/(1.f+.023f*(mid.y-floor)+.047f*std::abs((x+.5f)-.5f*transverse));
            // A sub-grid hole at the bed is a fallback for a still closed
            // mask only. If a loaded web survives above it, prefer the web.
            if(openBed)score*=.2f;
            if(score<=best)continue;
            best=score;
            // As the aperture clears, pressure and shear act on its sill
            // and jambs. The failed box stays local to the actual scar.
            float halfWidth=std::min(.48f*(z?span.x:span.z),
                                      std::max(.68f*width,(left==depth?.66f:.42f)*pitch));
            float low=left==depth?std::max(t.lo.y,floor-.56f*t.pitch.y):mid.y-1.28f*t.pitch.y;
            float high=std::min(t.hi.y,mid.y+(left==depth?1.88f:1.24f)*t.pitch.y);
            V extent=z?V{halfWidth,.5f*(high-low),thick*.496f}:V{thick*.496f,.5f*(high-low),halfWidth};
            cut={ti,mid,extent,width,thick,loss,0,z};
            cut.carveY=.5f*(low+high);
            if(left==depth)cut.ray=U(f.perforations.size()-1);
            cut.face=left==depth|| (left&&right)?0:(left?1:-1);
            cut.slotHeight=openBed?t.pitch.y:0.f;
        }
        if(!best)continue;
        for(const auto& old:previous)if(old.tile==ti&&old.loss==cut.loss&&
           Norm(old.centre-cut.centre)<.01f){cut.damage=old.damage;break;}
        f.cuts.push_back(cut);
    }
    f.centre=f.reach.lo+f.centre*(1.f/f.weight);
    for(int axis=0;axis<2;++axis){
        const auto along=[axis](V v){return axis?v.z:v.x;};
        const auto across=[axis](V v){return axis?v.x:v.z;};
        std::vector<float> cuts;
        for(auto& c:columns){cuts.push_back(across(c.lo));cuts.push_back(across(c.hi));}
        std::sort(cuts.begin(),cuts.end());
        for(size_t i=1;i<cuts.size();++i){
            const float width=cuts[i]-cuts[i-1];
            if(width<.002f)continue;
            const float side=.5f*(cuts[i]+cuts[i-1]);
            const Box *nearEnd=nullptr,*farEnd=nullptr;
            for(const auto& c:columns)if(side>=across(c.lo)&&side<=across(c.hi)){
                if(!nearEnd||along(c.lo)<along(nearEnd->lo))nearEnd=&c;
                if(!farEnd||along(c.hi)>along(farEnd->hi))farEnd=&c;
            }
            if(!nearEnd)continue;
            const int n=std::max(1,int(std::ceil(width/pitch)));
            const float strip=width/n;
            for(int j=0;j<n;++j){
                const float a=cuts[i-1]+(j+.5f)*strip;
                for(int k=0;k<=1;++k){
                    const auto& c=k?*farEnd:*nearEnd;
                    const float d=along(k?c.hi:c.lo),sign=k?1.f:-1.f;
                    const V p=axis?V{a,c.lo.y,d}:V{d,c.lo.y,a};
                    f.hull.push_back({p,axis?V{0,0,sign}:V{sign,0,0},strip,c.hi.y});
                }
            }
        }
    }
}

// Centre of pressure and direction come from the two exterior columns.
// No site, level name, shot time or absolute position enters the law.
void Assembly::WaterCuts(Frame& f,U site,const Phys::WaterLoad::Grid& grid,float dt,FloodState& out){
    namespace W=Phys::WaterLoad;
    const auto& bed=groundSurface;
    struct Probe {U id;float eta,normal,ground;};
    auto sensor=[&](V p,Probe& q,bool zAxis){
        int x=int(std::floor((p.x-bed.lower.x)/bed.pitch+.5f));
        int z=int(std::floor((p.z-bed.lower.z)/bed.pitch+.5f));
        if(x<0||x>=int(bed.nx)||z<0||z>=int(bed.nz))return false;
        U i=U(x)+U(z)*bed.nx;
        float floor=bed.lower.y+bed.heights[i];
        auto water=grid.At(x,z);
        q={i,floor+water.depth,zAxis?water.w:water.u,floor};
        return true;
    };
    auto heads=[&](V centre,bool z,float half,Probe& a,Probe& b,Probe& mid,V& normal,bool wetOnly=false){
        normal=z?V{0,0,1}:V{1,0,0};
        V r=normal*(half+.57f*bed.pitch);
        if(!sensor(centre-r,a,z)||!sensor(centre+r,b,z)||!sensor(centre,mid,z))return false;
        if(a.id==b.id||mid.id==a.id||mid.id==b.id)return false;
        if(a.eta<b.eta){std::swap(a,b);normal=normal*-1.f;}
        if(wetOnly)return a.eta>std::max({a.ground,b.ground,mid.ground})+.015f;
        return a.eta>std::max({a.ground,b.ground,mid.ground,b.eta})+.015f;
    };
    // One resultant per plug. Reuse material-point transforms so a
    // recycled body id or an old empty cut cannot acquire a ghost load.
    struct Reaction {U slot;V normal;float force;V moment;};
    std::vector<Reaction> reactions;
    for(auto& ray:f.perforations){
        const U line=ray.line;
        ray.free=1.f;
        const auto& t=tiles[tileOf[line]];
        const bool z=t.hi.z-t.lo.z<=t.hi.x-t.lo.x;
        const U depth=z?t.n.z:t.n.x,step=z?t.n.x:1u;
        const float spacing=z?t.pitch.z:t.pitch.x;
        float half=.5f*depth*spacing,width=z?t.pitch.x:t.pitch.z;
        const V centre=(Centre(line)+Centre(line+(depth-1)*step))*.5f;
        V n{};Probe a,b,mid;
        if(!heads(centre,z,half,a,b,mid,n,true))continue;
        const float low=std::max({a.ground,b.ground,mid.ground,centre.y-.5f*t.pitch.y});
        const float high=centre.y+.5f*t.pitch.y;
        if(std::min(a.eta,high)<=low)continue;
        W::Cover area{width*(std::min(a.eta,high)-low),0};
        const bool reverse=n.z+n.x<0;
        for(U k=0;k<depth;++k){
            U i=line+step*(reverse?depth-1-k:k);
            U slot=owners[i];
            if(!slot)break;
            if(slot&fragment)continue;
            const auto& block=parts[slot];
            V p=AtRestPoint(i,Centre(i));
            const V d=p-centre;
            float rem=half+.5f*spacing-std::abs(Dot(d,n));
            if(rem<=0||std::abs(d.y)>=t.pitch.y)continue;
            float span=width-std::abs(z?d.x:d.z);
            if(span<=0)continue;
            const float bottom=std::max(low,p.y-.5f*t.pitch.y);
            const float top=std::min(high,p.y+.5f*t.pitch.y);
            area=W::Obscured(width,low,high,a.eta,span,bottom,top,rem/spacing);
            if(!(area.blocked>0))continue;
            if(dt==0)break; // topology refresh only, never apply a second impulse
            const auto load=W::Plug(span*std::min(1.f,rem/spacing),bottom,top,a.eta,b.eta,
                                    Dot(block.pose.velocity,n));
            if(load.force<=0)break;
            p.y=bottom+load.moment/load.force;
            auto it=std::find_if(reactions.begin(),reactions.end(),[&](const Reaction& r){
                return slot==r.slot&&Dot(r.normal,n)>.99f;
            });
            if(it==reactions.end())reactions.push_back({slot,n,load.force,p*load.force});
            else{it->force+=load.force;it->moment=it->moment+p*load.force;}
            break;
        }
        ray.free=area.Free();
        if(ray.openBed)out.throats.push_back({mid.id,z,area});
    }
    for(const auto& r:reactions){
        const auto& c=parts[r.slot];
        const float force=std::min(35.f*c.pose.mass,r.force);
        physics.Load(c.generation,r.normal*force,r.moment*(1.f/r.force),dt);
    }
    for(auto& c:f.cuts){
        const float half=.5f*c.thickness;
        V normal{};Probe a,b,mid;
        if(!heads(c.centre,c.normalZ,half,a,b,mid,normal))continue;
        const V outlet=c.centre+normal*(half+.035f);
        const float bottom=std::max({a.ground,b.ground,mid.ground});
        const float clear=c.ray<f.perforations.size()?f.perforations[c.ray].free:1.f;
        if(c.slotHeight>0){
            // If the SWE mesh resolves this lane, the GPU rejects the
            // transfer. Otherwise retain a finite hydraulic section instead
            // of treating a real but sub-cell through-hole as solid.
            float floor=std::max(bottom,c.centre.y-.5f*c.slotHeight);
            float height=std::min(c.centre.y+.5f*c.slotHeight,a.eta)-floor;
            if(height>.04f&&clear>0)out.openings.push_back({a.id,b.id,mid.id,outlet.x,outlet.z,
                                                    floor+.5f*height,.57f*c.width*height*clear});
            continue;
        }
        float sill=c.centre.y;
        if(bottom+.04f>=sill)continue;
        const float head=W::DrivingHead(a.eta,b.eta,sill);
        if(head<=.015f)continue;
        auto patch=W::Joint(c.loss,c.width,c.thickness,head,
                         a.normal*(normal.z+normal.x),c.damage,dt);
        c.damage=patch.damage;
        patch.area*=clear;
        if(patch.area>0){
            auto& o=out.openings.emplace_back(W::Aperture{a.id,b.id,mid.id,outlet.x,outlet.z,sill,patch.area});
            if(c.face&&(normal.x+normal.z)*c.face>0){
                o.faceX=int(normal.x);o.faceZ=int(normal.z);
                o.width=c.width;o.height=tiles[c.tile].pitch.y;o.damage=c.damage;
            }
        }
        if(patch.demand>out.localLoad){
            out.localSite=site;out.localHead=head;out.localDamage=c.damage;
            out.localArea=patch.area;out.localLoad=patch.demand;
        }
        if(dt==0||c.damage<1||patch.demand<=patch.resistance)continue;
        // The hydrostatic load tears out this web in the downstream
        // direction. Limit the impulse once across all recovered groups.
        const float area=4.f*c.extent.y*(c.normalZ?c.extent.x:c.extent.z);
        const float impulse=patch.demand*area*.23f;
        if(impulse<=out.tear.impulse)continue;
        Impact h{};
        h.breach=h.squeeze=h.collision=true;h.struck=site;
        h.normal=normal*-1.f;h.travel=normal;h.contact=c.centre-normal*half;
        V top=c.centre;top.y=c.carveY;
        h.carve={top,c.extent,0,0};
        h.closing=W::JetExit(head,W::g);h.impulse=impulse;
        out.tear=h;
    }
}

void Assembly::WaterLoads(const Phys::WaterLoad::Grid& grid,float dt,FloodState& out){
    namespace W=Phys::WaterLoad;
    out.yield={};out.sweeps.clear();out.readings.clear();out.wet=0;
    out.peak={};out.giving={};
    out.openings.clear();out.tear={};out.localSite=0;
    out.throats.clear();out.screens.clear();
    out.localHead=out.localDamage=out.localArea=out.localLoad=0;
    auto& mark=out.motion;
    if(mark.site&&!mark.lost){
        if(!mark.id){
            float best=0;
            for(const auto& c:parts){
                if(c.generation&&c.hydraulic&&!c.depth&&c.structure==mark.site&&c.volume>best){
                    mark.id=c.generation;best=c.volume;
                }
            }
        }
        if(mark.id){
            const auto j=byId.find(mark.id);
            waterTrack=mark.id;
            if(j==byId.end()){
                mark.lost=true; // a replacement is never joined to the old trace
                mark.fracture=waterBreak;
            }
            else{
                const auto& c=parts[j->second];
                const V up=Turn(c.pose.rotation,{0,1,0});
                const V d=c.pose.at-c.pivot;
                mark.centre=c.pose.com;
                mark.roof=c.pose.at+up*(c.bounds.hi.y-c.pivot.y);
                mark.tilt=std::acos(std::clamp(up.y,-1.f,1.f))*57.29577951f;
                mark.travel=std::hypot(d.x,d.z);
                mark.speed=Norm(c.pose.velocity);
            }
        }
    }
    if(!experimental||!grid.words||!(dt>=0)||groundSurface.heights.empty())return;
    const auto& bed=groundSurface;
    const float pitch=bed.pitch,inv=1.f/pitch;
    const float x0=bed.lower.x+(4.f*grid.x0-2)*pitch,z0=bed.lower.z+(4.f*grid.z0-2)*pitch;
    const float x1=x0+4.f*(grid.cols+1)*pitch,z1=z0+4.f*(grid.rows+1)*pitch;
    float worst=0;
    for(U s=0;s<frames.size();++s){
        auto& f=frames[s];
        const auto& b=f.reach;
        if(f.tiles.empty()||b.hi.x<x0||b.lo.x>x1||b.hi.z<z0||b.lo.z>z1){
            f.damage=W::Advance(f.damage,0,dt);continue;
        }
        if(f.rebuild)WaterProfile(f);
        if(!f.cuts.empty()||!f.perforations.empty())WaterCuts(f,s,grid,dt,out);
        if(dt==0)continue;
        if(f.hull.empty())continue;
        V resultant{},bending{},centroid{};
        float total=0,area=0,submerged=0;
        for(const auto& face:f.hull){
            // The first clear water sample beyond this exterior face.
            const V n=face.outward;
            const V p=f.rooted?V{f.centre.x,face.point.y,f.centre.z}:face.point+n*(.68f*pitch);
            const int x=int(std::floor((p.x-bed.lower.x)*inv+.5f));
            const int z=int(std::floor((p.z-bed.lower.z)*inv+.5f));
            if(x<0||x>=int(bed.nx)||z<0||z>=int(bed.nz))continue;
            const auto q=grid.At(x,z);
            area+=face.width*(face.top-face.point.y);
            if(q.depth<.05f)continue;
            const float ground=bed.heights[x+z*bed.nx]+bed.lower.y;
            const float floor=std::max(face.point.y,ground);
            const float eta=ground+q.depth;
            const float incoming=-q.u*n.x-q.w*n.z;
            const auto load=W::Face(face.width,floor,face.top,eta,incoming,f.base);
            if(load.force<=0)continue;
            resultant=resultant-n*load.force;
            bending=bending-n*load.moment;
            total+=load.force;
            centroid=centroid+(face.point-f.centre)*load.force;
            submerged+=face.width*(std::min(eta,face.top)-floor);
            if(incoming>0&&std::abs(ground-face.point.y)<pitch&&q.u*q.u+q.w*q.w>20){
                const int ix=int(std::floor((face.point.x-bed.lower.x)*inv+.5f));
                const int iz=int(std::floor((face.point.z-bed.lower.z)*inv+.5f));
                if(ix>=2&&iz>=2&&ix+2<int(bed.nx)&&iz+2<int(bed.nz))
                    out.sweeps.push_back({U(ix)+U(iz)*bed.nx,q.u,q.w,q.depth});
            }
        }
        if(total<=0){
            f.damage=W::Advance(f.damage,0,dt);continue;
        }
        const float force=Norm(resultant);
        if(force<.01f||area<=0){
            out.readings.push_back({s,0,0,0,f.weight,0,f.centre,{}});
            f.damage=W::Advance(f.damage,0,dt);continue;
        }
        const V direction=resultant*(1.f/force);
        // Project the surviving contact polygon on the bending axis.
        const float moment=Norm(bending);
        const V tipAxis=moment>.001f?bending*(1.f/moment):direction;
        float toe=-1.e8f,bearing=0,initial=0,loose=0;
        for(U ti:f.tiles){
            const auto& wall=tiles[ti];
            const auto& foot=supports[ti];
            const float patch=wall.pitch.x*wall.pitch.z;
            initial+=foot.initial*patch;
            const float edge=.5f*(std::abs(tipAxis.x)*wall.pitch.x+std::abs(tipAxis.z)*wall.pitch.z);
            for(U j=0;j<foot.feet.size();++j)if(foot.feet[j]&&!owners[wall.base+j]){
                toe=std::max(toe,Dot(Centre(wall.base+j)-f.centre,tipAxis)+edge);
                bearing+=patch;
                if(foot.feet[j]==1)loose+=patch;
            }
        }
        if(!(bearing>0))continue; // existing settlement path owns loss of all support
        // Only submerged masonry displaces water. Rooms are not sealed tanks.
        const float buoyancy=f.weight*std::min(.75f,submerged/(area*2.42f));
        const auto safety=f.rooted?W::Rooted(force,moment,f.weight,bearing/std::max(.001f,initial),loose/bearing)
            :W::Check(force,moment,f.weight,buoyancy,bearing,toe,loose/bearing);
        const float ratio=safety.Ratio();
        f.damage=W::Advance(f.damage,ratio,dt);
        V at=f.centre+centroid*(1.f/total);
        at.y=f.base+std::clamp(Dot(bending,direction)/force,0.f,b.hi.y-f.base);
        out.readings.push_back({s,safety.shear,safety.tip,force,f.weight,f.damage,at,direction});
        if(f.damage<1||ratio<=1.f||force<=worst)continue;
        // One topology edit at a time. A needle-sized pole with a small
        // restoring moment must not starve a failing facade for seconds.
        worst=force;
        out.giving=out.readings.back();
        Impact h{};
        h.ReleaseSupport(s);h.contact=at;h.travel=direction;h.normal=direction*-1.f;
        h.carve={at,{1.f,1.f,1.f},0,0}; // required legacy envelope, never used to cut
        out.yield=h;
    }
    W::Screens(out.throats,bed.nx,bed.nz,out.screens);
}

// Absolute projections of a moving oriented box. Take the projected
// areas from the three faces, not from the much larger enclosing AABB.
struct WaterExtent {
    V centre,box,projected;
    explicit WaterExtent(const Assembly::Component& c){
        const auto& pose=c.pose;
        const V half=c.bounds.Span()*.5f;
        centre=pose.at+Turn(pose.rotation,c.bounds.Center()-c.pivot);
        auto absTurn=[&](V a){const V v=Turn(pose.rotation,a);return Max(v,v*-1.f);};
        const V ex=absTurn({1,0,0}),ey=absTurn({0,1,0}),ez=absTurn({0,0,1});
        box=ex*half.x+ey*half.y+ez*half.z;
        projected=(ex*(half.y*half.z)+ey*(half.x*half.z)+ez*(half.x*half.y))*4.f;
    }
};

// Once freed, pressure is evaluated again at the *moving* body's wetted
// section, in the world frame. Nothing sets its translation or rotation.
// Limit work to a handful of face samples for large carried assemblies.
void Assembly::Drift(const Component& c,FlowSampler sample,void* user,float seconds,std::vector<Shove>& out,bool lifted)const{
    namespace W=Phys::WaterLoad;
    const auto& pose=c.pose;
    const WaterExtent shape(c);
    const V centre=shape.centre,box=shape.box,projected=shape.projected;
    const float bottom=centre.y-box.y,top=centre.y+box.y;
    const float pitch=groundSurface.pitch;
    float area=0,wet=0;
    for(int axis=0;axis<2;++axis){
        const float width=2*(axis?box.x:box.z);
        const float length=axis?box.z:box.x;
        const int count=std::clamp(int(std::ceil(width/pitch)),1,5);
        const float strip=(axis?projected.z:projected.x)/(count*(top-bottom));
        const V direction=axis?V{0,0,1}:V{1,0,0};
        const V transverse=axis?V{1,0,0}:V{0,0,1};
        const bool narrow=2*length<pitch;
        struct Side { float force=0,across=0,height=0; } sides[2];
        for(int j=0;j<count;++j)for(int sign:{-1,1}){
            const float offset=((j+.5f)/count-.5f)*width;
            const V point=centre+transverse*offset;
            const V sensor=narrow?point:point+direction*(sign*(length+.55f*pitch));
            float surface=0;V flow{};
            area+=strip*(top-bottom);
            if(!sample(user,{sensor.x,bottom,sensor.z},surface,flow))continue;
            const float floor=std::max(bottom,groundSurface.Sample(sensor.x,sensor.z));
            const float h=std::min(surface,top)-floor;
            if(h<=0)continue;
            wet+=strip*h;
            const float y=floor+.5f*h;
            const V velocity=pose.velocity+Cross(pose.angular,V{point.x,y,point.z}-pose.com);
            const float speed=std::max(0.f,-sign*Dot(flow-velocity,direction));
            // Two probes cannot resolve a pressure difference across a
            // sub-cell thickness. In that case use only relative drag.
            auto load=narrow?W::Load{}:W::Face(strip,floor,top,surface,0,bottom);
            const float drag=speed*W::DragGain(speed,strip*h,pose.mass/count,seconds);
            load.force+=drag;
            load.moment+=drag*(y-bottom);
            auto& side=sides[sign>0];
            side.force+=load.force;
            side.height+=load.moment;
            side.across+=offset*load.force;
        }
        // Opposite forces may cancel in translation but still make a
        // couple. Apply each at its own pressure centre, with a common
        // scale for under-resolved loads on a very thin shell.
        const float peak=std::max(sides[0].force,sides[1].force);
        if(peak<=.001f)continue;
        const float gain=std::min(1.f,35.f*pose.mass/peak);
        for(int i=0;i<2;++i){
            const Side& side=sides[i];
            if(side.force<=.001f)continue;
            V at=centre+transverse*(side.across/side.force);
            at.y=bottom+side.height/side.force;
            out.push_back({c.generation,direction*(side.force*(i?-gain:gain)),at,seconds});
        }
    }
    if(wet>0&&area>0&&!lifted){
        const float lift=std::min(.95f*pose.mass,c.volume*wet/area)*standardGravity;
        out.push_back({c.generation,V{0,lift,0},pose.com,seconds});
    }
}
