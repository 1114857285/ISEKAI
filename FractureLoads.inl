// AI_NAV_PHYSICS_LOAD_GRAPH. Included inside Fracture in FractureAssembly.cpp.
// The settled world owns the geometry. A graph never detaches a cell by
// itself. It can ask the normal fracture path to crush a loaded section.
void Assembly::BuildLoads(const Topology& t) {
    U count=0;
    for(const auto& tile:tiles)count=std::max(count,tile.unused+1);
    frames.assign(count,{});
    supports.resize(tiles.size());
    for(U ti=0;ti<tiles.size();++ti){
        const auto& tile=tiles[ti];
        auto& f=frames[tile.unused];
        if(f.tiles.empty())f.reach={tile.lo,tile.hi};
        else {f.reach.lo=Min(f.reach.lo,tile.lo);f.reach.hi=Max(f.reach.hi,tile.hi);}
        supports[ti].local=U(f.tiles.size());
        f.tiles.push_back(ti);
        f.nodes.push_back({0.f,0.f,.5f*(tile.lo.y+tile.hi.y),0.f});
    }
    std::unordered_map<std::uint64_t,U> pairEdge;
    U links=0;
    for(const auto& b:t.bonds){
        const U ta=tileOf[b.a],tb=tileOf[b.b];
        if(ta==tb||tiles[ta].unused!=tiles[tb].unused)continue;
        const V d=Centre(b.b)-Centre(b.a),p=tiles[ta].pitch;
        if(std::abs(d.y)<.5f*p.y||std::abs(d.x)>.75f*p.x||std::abs(d.z)>.75f*p.z)continue;
        const U lower=d.y>0?b.a:b.b,upper=d.y>0?b.b:b.a;
        const U a=tileOf[lower],c=tileOf[upper];
        auto& f=frames[tiles[a].unused];
        auto inserted=pairEdge.emplace((std::uint64_t(a)<<32)|c,U(f.edges.size()));
        if(inserted.second)f.edges.push_back({supports[a].local,supports[c].local,0.f});
        f.bonds.push_back({lower,upper,inserted.first->second});
        ++links;
    }
    for(auto& f:frames)f.schedule.Build(f.nodes,f.edges);
    std::printf("[LoadGraph] structures=%u vertical bonds=%u contacts=%zu\n",count,links,pairEdge.size());
}
void Assembly::ResetLoads() {
    loadClock=loadStrength=loadPeak=loadMs=0;
    unseated=weakened=0;
    loadRatio.assign(tiles.size(),-1.f);++loadRevision;
    loadDirty.clear();footBins.clear();footDirty.clear();crushing.clear();unload.clear();pressed.clear();restAge=0;bent=punched=0;
    for(auto& f:frames){f.geometry=f.rebuild=true;f.queued=false;f.damage=0;f.hull.clear();f.cuts.clear();f.perforations.clear();}
    for(auto& b:supports){const U local=b.local;b={};b.local=local;}
    impactClock={};windows=impacts=peaks=compressed=filtered=0;
    strikes.assign(tiles.size(),{});struck.clear();ready.clear();
}
void Assembly::DirtyLoad(U ti,bool geometry) {
    const U s=tiles[ti].unused;
    auto& f=frames[s];
    f.geometry|=geometry;
    f.rebuild|=geometry;
    if(!f.queued){f.queued=true;loadDirty.push_back(s);}
}

void Assembly::GroundLoads(const Heightfield& h,const SoilState* soil) {
    // Only the samples a footing interpolates can change its reaction. Bin
    // the bottom cells once. A slide far away touches none of these bins.
    constexpr U step=8;
    const U stride=(h.nx+step-1)/step;
    const bool init=footBins.empty();
    if(init)footBins.resize(size_t(stride)*((h.nz+step-1)/step));
    const auto began=std::chrono::steady_clock::now();
    if(!init){
        if(!soil||soil->changedSupport.empty())return;
        for(U i:soil->changedSupport){
            const U bin=(i%h.nx)/step+(i/h.nx)/step*stride;
            for(U ti:footBins[bin]){
                auto& b=supports[ti];
                if(!b.tagged){b.tagged=true;footDirty.push_back(ti);}
            }
        }
    }
    const bool states=soil&&soil->disturbed.size()==h.heights.size();
    auto sample=[&](U ti){
        const auto& tile=tiles[ti];
        auto& b=supports[ti];b.tagged=false;
        const U n=tile.n.x*tile.n.z;
        U held=0,loose=0;
        bool changed=false;
        if(init)b.feet.assign(n,0);
        for(U j=0;j<n;++j){
            const U i=tile.base+j;
            if(owners[i])continue;
            const V p=Centre(i);
            const float level=h.Sample(p.x,p.z);
            const bool buriedTree=finishes[ti].Tree()&&level>tile.lo.y+std::max(.7f,1.8f*tile.pitch.x);
            const bool seated=!buriedTree&&tile.lo.y<=level+.09f;
            if(!seated&&!b.feet[j]&&!init)continue;
            if(init&&!seated)continue;
            const float x=std::clamp((p.x-h.lower.x)/h.pitch,0.f,float(h.nx-1));
            const float z=std::clamp((p.z-h.lower.z)/h.pitch,0.f,float(h.nz-1));
            const U u=std::min(U(x),h.nx-2),v=std::min(U(z),h.nz-2);
            if(init){
                for(U iz=v/step;iz<=(v+1)/step;++iz)for(U ix=u/step;ix<=(u+1)/step;++ix){
                    auto& bin=footBins[ix+iz*stride];
                    if(bin.empty()||bin.back()!=ti)bin.push_back(ti);
                }
            }
            bool disturbed=false;
            if(states&&seated){
                // Same diagonal and barycentric interpolation as Heightfield::Sample.
                const U k=u+v*h.nx;
                const auto& state=soil->disturbed;
                const float a=x-u,c=z-v;
                const float amount=state[k]*(1.f-std::max(a,c))+state[k+h.nx+1]*std::min(a,c)
                    +state[k+(c>=a?h.nx:1)]*std::abs(a-c);
                disturbed=amount>=.5f;
            }
            const unsigned char value=seated?(disturbed?1:2):0;
            changed|=b.feet[j]!=value;
            b.feet[j]=value;
            held+=seated;loose+=disturbed;
        }
        if(init){
            b.initial=b.held=held;b.loose=float(loose);
            if(!held)b.feet.clear();
        }else if(changed){
            if(b.held&&held==0)++unseated;
            if(b.loose==0&&loose)++weakened;
            b.held=held;b.loose=float(loose);
            DirtyLoad(ti,false);
        }
    };
    if(init){
        for(U ti=0;ti<tiles.size();++ti)sample(ti);
        float demand=0;
        for(U s=0;s<frames.size();++s)demand=std::max(demand,StructureLoads(s,true));
        loadStrength=std::max(8000.f,2.f*demand);
        for(float& r:loadRatio)if(r>=0)r/=loadStrength;
        ++loadRevision;
        std::printf("[LoadGraph] calibrated demand=%.0f kN/m2 strength=%.0f kN/m2 in %.2f ms\n",demand,loadStrength,
            std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-began).count());
    }else{
        for(U ti:footDirty)sample(ti);
        footDirty.clear();
    }
}

// Heights, contacts and weakest sections change much less frequently than
// the load. A window of impacts normally only runs two linear graph passes.
float Assembly::StructureLoads(U s,bool calibrate) {
    namespace G=Phys::LoadGraph;
    auto& f=frames[s];
    if(f.tiles.empty())return 0;
    if(f.geometry){
        std::vector<U> layers;
        for(U ti:f.tiles){
            const auto& tile=tiles[ti];
            auto& b=supports[ti];
            const U plane=tile.n.x*tile.n.z;
            const float face=tile.pitch.x*tile.pitch.z;
            layers.assign(tile.n.y,0);
            U standing=0;
            b.external=0;b.held=0;b.loose=0;
            for(U j=0;j<tile.count;++j){
                const U i=tile.base+j;
                if(owners[i])continue;
                ++standing;++layers[j/plane];
                if(j>=plane)continue;
                if(!b.feet.empty()&&b.feet[j]){
                    ++b.held;
                    if(b.feet[j]==1)b.loose+=1.f;
                    continue;
                }
                // An intact contact on another structure supplies one
                // footprint at most, even if the neighbour has finer cells.
                for(U other:adjacent[i]){
                    if(!owners[other]&&tiles[tileOf[other]].unused!=s&&Centre(other).y<tile.lo.y){
                        b.external+=face;break;
                    }
                }
            }
            U weakest=standing;
            for(U layer:layers)if(layer)weakest=std::min(weakest,layer);
            b.standing=standing;
            b.section=weakest*face;
            b.weight=standing*face*tile.pitch.y*Density(finishes[ti])*standardGravity;
        }
        for(auto& e:f.edges)e.area=0.f;
        for(const auto& e:f.bonds){
            if(owners[e.lower]||owners[e.upper])continue;
            const auto& p=tiles[tileOf[e.lower]].pitch;
            f.edges[e.edge].area+=p.x*p.z;
        }
        f.geometry=false;
    }
    bool footingChanged=false;
    for(U ti:f.tiles){
        const auto& b=supports[ti];
        const auto& p=tiles[ti].pitch;
        auto& node=f.nodes[b.local];
        const float earth=b.held*p.x*p.z+b.external;
        footingChanged|=node.earth!=earth;
        node.earth=earth;
        node.weight=b.weight+b.compression+b.known;
        const float original=tiles[ti].n.x*tiles[ti].n.z*p.x*p.z;
        const float area=G::EffectiveSection(b.section,original,float(b.held),b.loose,float(b.initial));
        node.capacity=area*(calibrate?1.f:loadStrength);
    }
    f.schedule.Evaluate(f.nodes,f.edges,f.load);
    float worst=0,largestGain=0,before=0;
    U receiver=0;
    // Keep the two worst distinct live sections without allocating a list.
    G::Overload best[2]{};
    for(U ti:f.tiles){
        const auto& b=supports[ti];
        const U k=b.local;
        const auto& node=f.nodes[k];
        const float ratio=f.schedule.supported[k]>0&&node.capacity>0?f.load[k]/node.capacity:-1.f;
        const float gain=ratio-loadRatio[ti];
        if(footingChanged&&gain>largestGain&&loadRatio[ti]>=0&&b.compression==0&&b.known==0){
            largestGain=gain;before=loadRatio[ti];receiver=ti;
        }
        loadRatio[ti]=ratio;
        worst=std::max(worst,ratio);
        if(calibrate||ratio<=1.f||loadClock-b.crushedAt<2.f)continue;
        if(ratio>best[0].ratio){best[1]=best[0];best[0]={k,ratio};}
        else if(ratio>best[1].ratio)best[1]={k,ratio};
    }
    if(calibrate)return worst;
    if(largestGain>.025f)
        std::printf("[LoadGraph] footing structure=%u tile=%u ratio=%.3f->%.3f load=%.1f kN t=%.2f\n",
            s,receiver,before,loadRatio[receiver],f.load[supports[receiver].local],loadClock);
    for(const auto& o:best)if(o.ratio>1.f){
        const U ti=f.tiles[o.node];
        supports[ti].crushedAt=loadClock;
        const auto& tile=tiles[ti];
        crushing.push_back({ti,(tile.lo+tile.hi)*.5f,(tile.hi-tile.lo)*.5f,o.ratio,f.load[o.node]});
    }
    return worst;
}

void Assembly::EvaluateLoads(float seconds) {
    loadClock+=seconds;
    const auto began=std::chrono::steady_clock::now();
    // A transient force expires on the next evaluation even when the last
    // rigid body went to sleep. A later window never reuses it.
    for(U ti:unload){supports[ti].compression=0;DirtyLoad(ti,false);}
    unload.clear();
    ConsumeImpacts();
    if(loadDirty.empty()){loadMs=0;return;}
    for(U s:loadDirty){
        frames[s].queued=false;
        loadPeak=std::max(loadPeak,StructureLoads(s,false));
    }
    ++loadRevision;
    loadMs=std::chrono::duration<float,std::milli>(std::chrono::steady_clock::now()-began).count();
    if(!crushing.empty()||loadMs>1.f||int(loadClock)!=int(loadClock-seconds))
        std::printf("[LoadGraph] evaluated=%zu ms=%.3f loose=%u lost=%u peak=%.3f overload=%zu impacts=%u filtered=%u windows=%u peaks=%u dynamic=%u waiting=%zu\n",
            loadDirty.size(),loadMs,weakened,unseated,loadPeak,crushing.size(),impacts,filtered,windows,peaks,compressed,ready.size());
    loadDirty.clear();
}

// AI_NAV_PHYSICS_IMPULSE_BATCH. Both backends give tonne, m/s and kN s.
// The incident peak is never reconstructed from the sum of the impulses.
void Assembly::RecordImpact(U ti,const TouchEvent& e,const Component& c,float applied,bool canBreak) {
    const auto& finish=finishes[ti];
    const auto id=finish.Timber()?Phys::MaterialId::Oak:
        finish.stone>1.5f?Phys::MaterialId::Granite:Phys::MaterialId::BrickMasonry;
    auto& item=strikes[ti];
    const auto count=item.window.hits;
    const bool peak=item.window.Add(Phys::Get(id),Phys::TonnesToKg(c.pose.mass),e.speed,
        Phys::KiloNewtonsToNewtons(applied),e.normal.y);
    if(item.window.hits==count){++filtered;return;}
    ++impacts;
    if(!count){item.tile=ti;struck.push_back(ti);}
    if(!peak)return;
    // Preserve the old event threshold. Only work on the impacted material
    // sizes the local fracture, independently of accumulated compression.
    constexpr double gate=3.05/.243;
    const bool cuts=canBreak&&.002*item.window.peakJ>=gate*gate*gate;
    const float radius=float(Phys::Impact::LocalReach(Phys::Get(id),item.window.peakJ,Longest(tiles[ti].pitch)));
    item.peak={e.point,e.speed,e.normal,radius,0,c.structure,
        cuts&&radius>0?tiles[ti].unused:0u,U(c.cells.size()),.42f*applied,ti};
}
void Assembly::CloseWindow(U ticks) {
    if(struck.empty())return;
    ++windows;
    for(U ti:struck){
        auto& item=strikes[ti];
        item.duration=float(ticks*Dynamics::tick);
        ready.push_back(item);
        item={};
    }
    struck.clear();
}
void Assembly::ConsumeImpacts() {
    // Consume at most 64 touched tiles per rendered frame, regardless of
    // how many physics steps were needed. Overflow keeps its own window.
    U budget=64;
    while(!ready.empty()&&budget--){
        const auto& hit=ready.front();
        auto& b=supports[hit.tile];
        if(b.compression>0)break; // a second window for this tile waits one frame
        if(b.section>0){
            if(hit.peak.other&&hit.peak.count>=3){
                auto event=hit.peak;
                event.serial=++landings;
                inbox.push_back(event);++peaks;
            }
            if(hit.window.downwardNs>0){
                b.compression=float(Phys::NewtonsToKiloNewtons(hit.window.CompressionN(hit.duration)));
                unload.push_back(hit.tile);DirtyLoad(hit.tile,false);++compressed;
            }
        }
        ready.pop_front();
    }
}

// AI_NAV_FRACTURE_REST. What lies still breaks things as well, if it is heavy
// enough. The solver says with how much each pair pushes. On a building that
// is a load on the tile below, for the graph of its walls, and at the point of
// contact the tile must bear it or it goes through. A long body that lies on
// its ends, or that turns while it falls, bends: its own weight and what holds
// it make a moment in every section, and masonry takes little tension.
bool Assembly::Resting(float seconds){
    const auto& rests=physics.Rests();
    restAge+=seconds;
    if(rests.empty()&&(restAge<.07f||pressed.empty()))return true;
    const float gap=std::min(restAge,.1f),into=1-std::exp(-gap/.1f);
    restAge=0;
    forces.clear();
    const auto wear=[&](float ratio){const float x=std::min(ratio-1.f,5.f);return gap*(7.f*x+3.4f*x*x);};     // as the joints
    for(const auto& e:rests){
        const V push=e.normal*e.impulse;
        if(const U a=Slot(e.a))forces.push_back({a,e.point,push*-1.f});
        if(e.b>=firstRigid){if(const U b=Slot(e.b))forces.push_back({b,e.point,push});continue;}
        if(!e.b||e.b>tiles.size())continue;
        auto& b=supports[e.b-1];
        if(!b.pressed){b.pressed=true;pressed.push_back(e.b-1);}
        b.sum+=std::max(0.f,-push.y);
        if(e.impulse>b.most){b.most=e.impulse;b.wide=e.speed;b.where=e.point;b.way=e.normal;b.who=e.a;}
    }
    for(size_t i=0;i<pressed.size();){
        const U ti=pressed[i];
        auto& b=supports[ti];
        const auto& t=tiles[ti];
        // What has come to rest says nothing more, but it is still there.
        if(!(b.sum>0)&&b.most<=0)if(const U on=Slot(b.who);on&&!parts[on].pose.active){++i;continue;}
        b.rest+=(b.sum-b.rest)*into;
        if(std::fabs(b.rest-b.known)>25.f+.06f*b.known){b.known=b.rest;DirtyLoad(ti,false);}
        if(b.most>0){
            // Through the tile (shear around the contact) or into it.
            const V n{std::abs(b.way.x),std::abs(b.way.y),std::abs(b.way.z)},span=t.hi-t.lo;
            const int k=n.y>=n.x&&n.y>=n.z?1:n.x>n.z?0:2;
            const float thick=k==1?span.y:k==0?span.x:span.z;
            const float face=std::sqrt(k==1?t.pitch.x*t.pitch.z:k==0?t.pitch.y*t.pitch.z:t.pitch.x*t.pitch.y);
            const float q=std::max(face,2.f*b.wide);
            const float bears=std::min(loadStrength*q*q,500.f*4.f*q*thick);
            const float ratio=b.most/std::max(bears,1.f);
            if(ratio>1)b.worn+=wear(ratio);else b.worn=std::max(0.f,b.worn-gap);
            if(b.worn>=1&&b.section>0){
                b.worn=0;++punched;
                const float r=.75f*q+.35f*std::max(0.f,ratio-1)*face;
                const float cut=std::min(r,3.f*face)/.7f;       // Play::Crushes takes .7 of it
                crushing.push_back({ti,b.where+b.way*(.3f*cut),{cut,cut,cut},ratio,b.most});
                if(punched<=40)std::printf("[Rest] tile=%u of site %u gives way under %.0f kN (bears %.0f) at %.1f,%.1f,%.1f\n",
                    ti,t.unused,b.most,bears,b.where.x,b.where.y,b.where.z);
            }
        }
        b.sum=b.most=b.wide=0;
        if(b.rest<8){
            b.rest=0;b.pressed=false;b.worn=0;
            if(b.known>0){b.known=0;DirtyLoad(ti,false);}
            pressed[i]=pressed.back();pressed.pop_back();
        }else ++i;
    }
    if(forces.empty())return true;
    std::sort(forces.begin(),forces.end(),[](const Force& a,const Force& b){
        return a.slot!=b.slot?a.slot<b.slot:a.point.x!=b.point.x?a.point.x<b.point.x:a.point.z<b.point.z;});
    struct Beam {U slot;size_t first,count;float ratio;V at,way;};
    static std::vector<Beam> beams;
    beams.clear();
    for(size_t i=0;i<forces.size();){
        size_t j=i;
        while(j<forces.size()&&forces[j].slot==forces[i].slot)++j;
        const auto& c=parts[forces[i].slot];
        if(c.pose.mass>=60&&c.cells.size()>=12&&c.depth<5&&c.quiet>.1f&&Longest(c.bounds.Span())>7.f)beams.push_back({forces[i].slot,i,j-i,0,{},{}});
        i=j;
    }
    Phys::Parallel(beams.size(),4,[&](size_t,size_t first,size_t last){
        for(size_t k=first;k<last;++k){
            auto& b=beams[k];
            b.ratio=Bending(parts[b.slot],&forces[b.first],b.count,seconds,b.at,b.way);
        }
    });
    for(const auto& b:beams){
        auto& c=parts[b.slot];
        if(b.ratio<=1){c.strain=std::max(0.f,c.strain-gap);continue;}
        c.strain+=wear(b.ratio);
        if(c.strain<1)continue;
        c.strain=0;++bent;
        if(bent<=40)std::printf("[Rest] body=%u of site %u breaks under its own weight: %.0f t, %.1f m long, %.1f times what it bears, at %.1f,%.1f,%.1f\n",
            c.generation,c.structure,c.pose.mass,Longest(c.bounds.Span()),b.ratio,b.at.x,b.at.y,b.at.z);
        TouchEvent e{};
        e.a=c.generation;e.point=b.at;e.normal=b.way;
        if(!Crack(b.slot,e,true))return false;
    }
    return true;
}
// Greatest tension over strength in any section across its length, 0 if the
// forces that are known do not explain how it moves.
float Assembly::Bending(const Component& c,const Force* held,size_t count,float seconds,V& at,V& way)const{
    constexpr int most=48;
    const V span=c.bounds.Span();
    const int k=span.y>=span.x&&span.y>=span.z?1:span.x>span.z?0:2;
    const auto part=[](V v,int i){return i==0?v.x:i==1?v.y:v.z;};
    const V axis{float(k==0),float(k==1),float(k==2)},s1=k==0?V{0,1,0}:V{1,0,0},s2=k==2?V{0,1,0}:V{0,0,1};
    const float extent=part(span,k),base=part(c.bounds.Center(),k)-.5f*extent;
    const int n=std::clamp(int(extent/.8f),6,most);
    const Q q=c.pose.rotation,inv{-q.x,-q.y,-q.z,q.w};
    const V com=c.pivot+Turn(inv,c.pose.com-c.pose.at);
    const V turn=Turn(inv,c.pose.angular),spin=Turn(inv,(c.pose.angular-c.before.angular)*(1/seconds));
    const V fall=Turn(inv,V{0,-standardGravity,0}-(c.pose.velocity-c.before.velocity)*(1/seconds));
    struct Slice {V f{},m{};float mass=0;};
    struct Section {float area=0,x=0,y=0,xx=0,yy=0,xy=0,bears=0,x0=1e9f,x1=-1e9f,y0=1e9f,y1=-1e9f;};
    Slice slice[most];Section cut[most];
    const auto add=[&](V r,V f,float mass){
        auto& s=slice[std::clamp(int((part(r,k)-base)*n/extent),0,n-1)];
        s.f=s.f+f;s.m=s.m+Cross(r-com,f);s.mass+=mass;
    };
    for(U i:c.cells){
        const auto& t=tiles[tileOf[i]];
        const V p=Centre(i),r=p-com;
        const float m=Volume(t.pitch)*Density(finishes[t.source]);
        add(p,(fall-Cross(spin,r)-Cross(turn,Cross(turn,r)))*m,m);
        const float a=part(p,k),h=.5f*part(t.pitch,k),x=Dot(r,s1),y=Dot(r,s2),wx=Dot(t.pitch,s1),wy=Dot(t.pitch,s2),area=wx*wy;
        for(int j=std::max(1,int(std::ceil((a-h-base)*n/extent)));j<n&&base+j*extent/n<a+h;++j){
            auto& s=cut[j];
            s.area+=area;s.x+=area*x;s.y+=area*y;s.xy+=area*x*y;
            s.xx+=area*(x*x+wx*wx/12);s.yy+=area*(y*y+wy*wy/12);
            s.bears+=area*(finishes[t.source].Timber()?9000.f:350.f);
            s.x0=std::min(s.x0,x-.5f*wx);s.x1=std::max(s.x1,x+.5f*wx);s.y0=std::min(s.y0,y-.5f*wy);s.y1=std::max(s.y1,y+.5f*wy);
        }
    }
    for(size_t i=0;i<count;++i)add(c.pivot+Turn(inv,held[i].point-c.pose.at),Turn(inv,held[i].push),0);
    V f{},m{};
    float mass=0;
    for(int j=0;j<n;++j){f=f+slice[j].f;m=m+slice[j].m;mass+=slice[j].mass;}
    if(Norm(f)>.35f*mass*standardGravity)return 0;
    float worst=0;
    V lf{},lm{};
    float lmass=0;
    for(int j=1;j<n;++j){
        lf=lf+slice[j-1].f;lm=lm+slice[j-1].m;lmass+=slice[j-1].mass;
        const auto& s=cut[j];
        if(!(s.area>0)||lmass<.06f*mass||lmass>.94f*mass)continue;
        const float x=s.x/s.area,y=s.y/s.area;
        const V o=s1*x+s2*y+axis*(base+j*extent/n-part(com,k));
        const auto across=[&](V v){return v-axis*Dot(v,axis);};
        const V left=across(lm-Cross(o,lf)),right=across((m-lm)-Cross(o,f-lf));
        const bool first=Dot(left,left)<Dot(right,right);
        const V moment=first?left:right;
        const float size=Norm(moment);
        if(!(size>0))continue;
        const V side=Cross(axis,moment*(1/size));          // the way in which the stress changes
        const float u=Dot(side,s1),v=Dot(side,s2);
        const float inertia=u*u*(s.xx-s.area*x*x)+v*v*(s.yy-s.area*y*y)+2*u*v*(s.xy-s.area*x*y);
        const float reach=std::max(std::fabs(u)*std::max(s.x1-x,x-s.x0)+std::fabs(v)*std::max(s.y1-y,y-s.y0),.1f);
        const float squeeze=.5f*(Dot(lf,axis)-Dot(f-lf,axis))/s.area;
        const float ratio=(size*reach/std::max(inertia,1.e-3f)-squeeze)*s.area/s.bears;
        if(ratio>worst){worst=ratio;at=c.pose.at+Turn(q,com+o-c.pivot);way=Turn(q,side);}
    }
    return std::isfinite(worst)?worst:0;
}
