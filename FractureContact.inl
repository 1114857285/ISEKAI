// AI_NAV_FRACTURE_CONTACT. The solid is a graph with stronger ties inside a
// course than across a construction joint. On a hard contact, weigh the ties
// crossing each candidate section against the inertia on BOTH sides. Picking
// the thinnest cross section alone just clips the finial of a tapered spire.
bool Assembly::Crack(U slot,const TouchEvent& e,bool bending,bool structural) {
    const auto& body=parts[slot];
    if(body.cells.size()<8u)return true;
    const auto span=body.bounds.Span();
    const auto q=body.pose.rotation;
    const Q inv{-q.x,-q.y,-q.z,q.w};
    const V point=body.pivot+Turn(inv,e.point-body.pose.at);
    const V longAxis=span.y>=span.x&&span.y>=span.z?up:span.x>span.z?V{1,0,0}:V{0,0,1};
    const V localNormal=Turn(inv,e.normal);
    const V transverse=localNormal-longAxis*Dot(localNormal,longAxis);
    const V lever=point-body.pivot;
    const V eccentric=lever-longAxis*Dot(lever,longAxis);
    // A section under transverse load sees principal tension on an oblique
    // plane. Use projected contact shear and the lever arm, never the
    // orientation of an individual voxel, to orient the section search.
    const float shear=Norm(transverse);
    const float axial=std::abs(Dot(localNormal,longAxis));
    const float slope=std::min(.84f,std::tan(.5f*std::atan2(2.f*shear,axial+.15f)));
    const V tilt=Unit(transverse,{})*(slope*(Dot(lever,longAxis)>0?-1.f:1.f))+
                 eccentric*(.41f/std::max(1.f,Norm(span-longAxis*Longest(span))));
    const V axis=Unit(longAxis+tilt);
    const V absAxis{std::abs(axis.x),std::abs(axis.y),std::abs(axis.z)};
    const float extent=Dot(absAxis,span);
    const float base=Dot(axis,body.bounds.Center())-.5f*extent;
    if(extent<1.8f)return true;
    const float at=Clamp01((Dot(axis,point)-base)/extent);
    const float size=std::cbrt(body.volume);
    const float dv=std::min(e.speed,e.impulse/std::max(.01f,body.pose.mass));
    const float participating=std::min(dv,body.shock+.15f);
    const bool bulk=experimental&&structural&&!bending&&e.b<firstRigid;
    double elastic=0;
    const float severity=Clamp01((.46f*e.speed+std::min(dv,body.shock+1.f))*.071f);
    const int samples=std::clamp(int(std::ceil(extent*2.f)),5,320);
    const auto slice=[&](V p){
        return std::clamp(int((Dot(axis,p)-base)*samples/extent),0,samples-1);
    };
    struct Section { float mass=0, resistance=0; };
    std::vector<Section> section(samples);
    for(U i:body.cells){
        const auto& t=tiles[tileOf[i]];
        const float v=Volume(t.pitch);
        const int a=slice(Centre(i));
        const auto& surface=finishes[t.source];
        const float mass=v*Density(surface);
        section[a].mass+=mass;
        if(bulk){
            const auto id=surface.Timber()?Phys::MaterialId::Oak:
                surface.stone>1.5f?Phys::MaterialId::Granite:Phys::MaterialId::BrickMasonry;
            elastic+=mass*Phys::Impact::ElasticJPerKg(Phys::Get(id));
        }
        auto link=[&](U j,float cost){
            if(owners[j]!=slot)return;
            if(finishes[t.source].stone>1.5f){
                const V p=(Centre(i)+Centre(j))*.5f;
                const auto gap=[](float a){return std::abs(a-std::round(a));};
                const float a1=gap(Dot(p,{.034f,.014f,-.021f})),a2=gap(Dot(p,{.009f,-.015f,.027f}));
                cost*=.22f+1.14f*Clamp01(std::min(a1,a2)*7.f);
            }
            const int b=slice(Centre(j));
            for(int k=std::min(a,b);k<std::max(a,b);++k)section[k].resistance+=cost;
        };
        U j=i-t.base;
        if(j%t.n.x+1<t.n.x)link(i+1,v/t.pitch.x);
        if(j/(t.n.x*t.n.z)+1<t.n.y)link(i+t.n.x*t.n.z,v/t.pitch.y);
        if((j/t.n.x)%t.n.z+1<t.n.z)link(i+t.n.x,v/t.pitch.z);
        for(U other:adjacent[i])if(i<other) {
            auto s=tiles[tileOf[other]].pitch;
            const V d=Centre(i)-Centre(other);
            const V common=(s+t.pitch)*.5f-V{std::abs(d.x),std::abs(d.y),std::abs(d.z)};
            const V r=Max({},Min(common,Min(s,t.pitch)));
            link(other,.32f*std::max({r.x*r.y,r.y*r.z,r.x*r.z}));
        }
    }
    // A corner skimming a bed may close fast with very little work.
    // Reserve whole-member crush for a credible energy transfer. Bending,
    // local receiving-wall damage and loss of bearing remain independent.
    if(bulk&&body.pose.mass*Phys::Impact::WorkPerKg(e.speed,participating)<=elastic)return true;
    for(int j=1;j<samples;++j)section[j].mass+=section[j-1].mass;
    // Higher-energy, extended impacts can overload more than one joint.
    // The desired spacing is in metres, not in voxel indices. A missing
    // candidate is not replaced with an arbitrary cut through empty space.
    int pieces=2;
    if(structural&&extent>13.f)
        pieces=std::clamp(1+int(extent*(.55f+.85f*severity)/10.f),2,5);
    std::vector<int> seams;
    float lastMass=0;
    for(int k=1;k<pieces;++k) {
        const float target=float(k)/pieces;
        const float seek=bending?(e.speed>0?.45f:at):structural?target:std::clamp(at,.24f,.76f);
        const float margin=structural?.48f/pieces:.08f;
        float best=1.e30f;
        int seam=-1;
        for(int j=0;j<samples-1;++j) {
            if(!seams.empty()&&j<=seams.back()+std::max(1,int(2.6f*samples/extent)))continue;
            const float mass=section[j].mass/section.back().mass;
            if(mass<lastMass+margin||mass>1.f-margin*(pieces-k))continue;
            const float f=float(j+1)/samples;
            const float balance=4.f*mass*(1.f-mass);
            const float offset=structural?(mass-target)*pieces:(f-seek)*2.f;
            float cost=(section[j].resistance+.07f*size*size)*(1.f+5.f*offset*offset)/std::max(.02f,balance);
            if(cost<best){best=cost;seam=j;}
        }
        if(seam>=0) {
            seams.push_back(seam);
            lastMass=section[seam].mass/section.back().mass;
        }
    }
    // Compression shatters a local zone. A bending failure opens a joint
    // without spraying chips. Nearby long panels can separate at the corner
    // joints of the building. Keep distant courses and their trim coherent.
    const float bite=bending?0.f:std::clamp(size*severity*.77f,1.15f,5.6f);
    const float shard=std::clamp(size*.24f,1.65f,3.75f);
    for(auto i:body.cells){
        const auto p=Centre(i);
        const V d=p-point;
        const U band=1u+U(std::lower_bound(seams.begin(),seams.end(),slice(p))-seams.begin());
        const auto& t=tiles[tileOf[i]];
        const auto spanT=t.hi-t.lo;
        const auto mid=(t.lo+t.hi)*.5f;
        bool panel=std::min(spanT.x,spanT.z)*2.1f<std::max(spanT.x,spanT.z)&&spanT.y>3.f;
        if(Dot(d,d)<bite*bite){
            const V along=Unit(Cross(localNormal,std::abs(localNormal.y)>.91f?V{1,0,0}:up));
            const V q0=V{Dot(d,along),Dot(d,Cross(along,localNormal)),Dot(d,localNormal)}*(1.f/shard);
            float best=1.e20f;
            for(int x=-1;x<=1;++x)for(int y=-1;y<=1;++y)for(int z=-1;z<=1;++z){
                const int ix=int(std::floor(q0.x))+x,iy=int(std::floor(q0.y))+y,iz=int(std::floor(q0.z))+z;
                U key=Hash(U(ix)^Hash(U(iy)+49u)^Hash(U(iz)*31u+body.structure));
                const V centre{ix+.09f+.82f*Rand(key),iy+.09f+.82f*Rand(key+1),iz+.09f+.82f*Rand(key+5)};
                const V delta=centre-q0;
                const float metric=Dot(delta,delta);
                if(metric<best){best=metric;labels[i]=0x10000000u+(key&0xffffffu);}
            }
        }else if(structural&&panel&&Dot(mid-point,localNormal)>-std::max(4.5f,size*.72f)){
            labels[i]=(1u+t.source)*8u+band;
        }else labels[i]=band;
    }
    // Traverse real six-neighbour contacts and precomputed inter-tile bonds.
    // Two pieces that happen to be on the same side of a plane need not touch.
    std::vector<std::vector<U>> sets;
    for(auto first:body.cells){
        U key=labels[first];
        if(!key)continue;
        queue.clear();queue.push_back(first);labels[first]=0;
        for(size_t k=0;k<queue.size();k++){
            U i=queue[k];
            auto visit=[&](U j){if(labels[j]==key){labels[j]=0;queue.push_back(j);}};
            const auto& t=tiles[tileOf[i]];const auto n=t.n;
            U local=i-t.base,x=local%n.x,z=(local/n.x)%n.z,y=local/(n.x*n.z);
            if(x)visit(i-1);
            if(x+1<n.x)visit(i+1);
            if(z)visit(i-n.x);
            if(z+1<n.z)visit(i+n.x);
            if(y)visit(i-n.x*n.z);
            if(y+1<n.y)visit(i+n.x*n.z);
            for(U j:adjacent[i])visit(j);
        }
        sets.emplace_back(queue);
    }
    if(sets.size()<2)return true;
    Component old=body;
    Free(slot);
    U maxChild=0;
    const bool crushing=!bending&&(e.b<firstRigid||Dot(old.before.velocity,e.normal)>1.f);
    const Crush patch{e.point,e.normal,std::max(3.f,extent*.84f),std::clamp(.57f+.42f*severity,0.f,.99f),participating};
    float mass=0,kinetic=0,vy=0,largestMass=0,childMass=0;
    spawnBuriedMass=0;   // what Spawn leaves in the ground still counts as the parent's mass
    size_t newChips=birth.size();
    const double oldFineMass=fineMass,oldFineEnergy=fineEnergy;
    for(auto& group:sets){
        // The piece is the body Spawn makes, if any: some or all of its cells
        // may stay in the ground (their mass is in spawnBuriedMass) or be chips.
        const U born=nextId;
        maxChild=std::max(maxChild,U(group.size()));
        if(!Spawn(group,{e.point,e.normal,{},0.f,false,true},&old,crushing?&patch:nullptr))return Fail("crush spawn");
        const auto made=byId.find(born);
        if(nextId==born||made==byId.end())continue;
        const auto& child=parts[made->second].pose;
        mass+=child.mass;childMass+=child.mass;
        kinetic+=Energy(child);
        if(child.mass>largestMass){largestMass=child.mass;vy=child.velocity.y;}
    }
    for(size_t i=newChips;i<birth.size();++i){
        const auto& chip=birth[i];
        const V s=tiles[chip.tile].pitch;
        const float m=Volume(s)*Density(finishes[chip.tile]);
        mass+=m;
        kinetic+=.5f*m*(Dot(chip.v,chip.v)+Dot(s,s)*Dot(chip.spin,chip.spin)/18.f);
    }
    mass+=float(fineMass-oldFineMass);
    kinetic+=float(fineEnergy-oldFineEnergy);
    const auto& source=crushing?old.before:old.pose;
    changed=true;++splits;
    if(old.generation==waterTrack){
        const U kind=!e.b?1u:e.b<firstRigid?2u:3u;
        const U other=kind==2u&&e.b<=tiles.size()?tiles[e.b-1u].unused:e.b;
        waterBreak={kind,other,U(sets.size()),e.speed,e.impulse};
    }
    if(old.cells.size()>=40)
        std::printf("[Assembly] split=%u kind=%s cells=%zu groups=%zu largest=%u speed=%.2f impulse=%.2f at=%.1f,%.1f,%.1f seams=%zu cutN=%.2f,%.2f,%.2f mass=%.2f->%.2f KE=%.1f->%.1f mainVy=%.2f->%.2f\n",
            old.generation,bending?"bend":structural?"crush":"contact",old.cells.size(),sets.size(),maxChild,e.speed,e.impulse,e.point.x,e.point.y,e.point.z,seams.size(),axis.x,axis.y,axis.z,
            old.pose.mass,mass,Energy(source),kinetic,source.velocity.y,vy);
    Realign("a crack");
    mass+=spawnBuriedMass;
    if(std::fabs(mass-old.pose.mass)>=.004f*old.pose.mass+.001f&&warnings++<40){
        std::printf("[Assembly] recovered: a crack did not conserve mass: parent=%.2f t children=%.2f (in the ground %.2f, chips+fines %.2f) cells=%zu groups=%zu\n",
                    old.pose.mass,mass,spawnBuriedMass,mass-spawnBuriedMass-childMass,old.cells.size(),sets.size());
    }
    return true;
}

Phys::FrameTime Assembly::PlanFrame(float wall){
    static_assert(Phys::FrameClock::tick==Dynamics::tick);
    if(pile&&lastActive<760)pile=false;
    if(!pile&&lastActive>=1400)pile=true;
    if(!pile||lastActive<1800)relief=0;
    else if(frameClock.fraction+double(wall)/Dynamics::tick>=(relief?5.:4.))relief=60;
    nextRate=std::max(relief?3u:pile?2u:1u,physics.Mode()==PhysicsMode::Gpu60?2u:1u);
    return frameClock.Grant(wall,nextRate,physics.InFlightTicks());
}

bool Assembly::Move(bool overlap){
    const auto batch=frameClock.due;
    frameClock.due={};
    elapsed=frameClock.fraction*Dynamics::tick;
    if(!batch.count)return true;
    const float seconds=float(batch.Ticks()*Dynamics::tick);
    if(byId.empty()&&air.none()&&!guests){
        if(experimental){
            if(!struck.empty()){CloseWindow(std::max(4u,impactClock.ticks));impactClock={};}
            EvaluateLoads(seconds);
        }
        return true;
    }
    // Resolve contacts, breaks and new loads before the next dispatch.
    // Water and soil already own exactly this batch. Do not cut it short
    // based on wall time, or run any extra steps to catch up a late frame.
    static_assert(Phys::FrameClock::maxSteps==2);
    if(batch.count==2){
        if(!MoveOne(batch.width[0],batch.width[1]))return false;
        if(overlap){
            // The render snapshots are already pinned. Only the assembly
            // owns the mutable components until the next frame's join.
            tail={batch.width[1],seconds};
            tail.pending=physics.OnStepReady([](void* context){
                auto& a=*static_cast<Assembly*>(context);
                using Clock=std::chrono::steady_clock;
                const auto start=Clock::now();
                a.tail.ok=a.MoveLast(a.tail.width,a.tail.seconds);
                a.tail.cpuMs=std::chrono::duration<float,std::milli>(Clock::now()-start).count();
            },this);
            if(tail.pending)return true;
        }
    }
    return MoveLast(batch.width[batch.count-1],seconds);
}

bool Assembly::FinishMove(float& workerMs){
    physics.JoinStep();
    tail.pending=false;
    workerMs=tail.cpuMs;
    return tail.ok;
}

bool Assembly::MoveOne(U quanta,U following){
    if(quanta!=lastRate){
        lastRate=quanta;
        std::printf("[AssemblyRate] tick=%u hz=%u active=%u pulse=%u\n",
            steps,120u/quanta,lastActive,pulseTicks);
    }
    if(!Step(quanta,following))return false;
    pulseTicks-=std::min(pulseTicks,quanta);
    relief-=std::min(relief,quanta);
    return true;
}

bool Assembly::MoveLast(U quanta,float seconds){
    if(!MoveOne(quanta,nextRate))return false;
    if(experimental)EvaluateLoads(seconds);
    return true;
}

bool Assembly::Step(U quanta,U following){
    const float seconds=float(quanta*Dynamics::tick);
    using Clock=std::chrono::steady_clock;
    const auto began=Clock::now();
    if(!physics.Step(contacts,quanta))return Fail("physics step");
    const auto integrated=Clock::now();
    ++steps;
    const auto previous=splits;
    U active=0;
    // No insertion or erasure until the entire snapshot has been read.
    // Take the physics lock once even for a district-wide collapse.
    bodyKeys.clear();liveSlots.clear();
    // The live slots are densely reused. Read and update in slot order
    // rather than following two hash-map walks for each physics tick.
    for(U s=1;s<parts.size();++s)if(parts[s].generation){bodyKeys.push_back(parts[s].generation);liveSlots.push_back(s);}
    if(bodyKeys.size()!=byId.size()){
        Warn("body index rebuilt from the live bodies");
        byId.clear();
        for(U s=1;s<parts.size();++s)if(parts[s].generation)byId[parts[s].generation]=s;
    }
    if(!physics.ReadMany(bodyKeys,snapshots)||snapshots.size()!=bodyKeys.size()){Warn("pose read failed, step skipped");return true;}
    // Each body in lanes, on its own things only. Whatever goes into a common
    // list or count is noted and done below, in the order of the slots.
    enum:U{Lost=1,Queue=2,Stir=4,Leave=8,Tell=16};
    struct Note {U slot,what;float was;};
    struct Lane {std::vector<Note> notes;U active=0;};
    static std::vector<Lane> lanes;
    lanes.resize(Phys::LanesFor(liveSlots.size(),512));
    for(auto& l:lanes){l.notes.clear();l.active=0;}
    Phys::Parallel(liveSlots.size(),512,[&](size_t lane,size_t first,size_t last){
    auto& own=lanes[lane];
    for(size_t read=first;read<last;++read){
        const U slot=liveSlots[read];
        auto& c=parts[slot];
        U what=0;
        struct Say {Lane& to;U slot;U& what;float& was;~Say(){if(what)to.notes.push_back({slot,what,was});}};
        float was=c.quiet;
        const Say say{own,slot,what,was};
        c.before=c.pose;
        c.pose=snapshots[read];
        if(!Finite(c.pose.com)||!Finite(c.pose.velocity)||!Finite(c.pose.angular)){
            what=Lost;
            continue;
        }
        c.quiet+=seconds;
        if(!c.pose.active&&!c.before.active){
            c.shock=0;
            // The GPU world can move a body within one step and report it at
            // rest at both ends: rest packing sleeps it in the step it settles
            // (AI_NAV_PHYSICS_GPU_PACK), and a release can wake, move and repack
            // it. Keep the palette on the pose then (found by the palette
            // check, AI_NAV_FRACTURE_POSE_GATHER). Jolt bodies at rest stay put.
            const auto &a=c.pose,&b=c.before;
            if(a.at.x!=b.at.x||a.at.y!=b.at.y||a.at.z!=b.at.z||a.rotation.x!=b.rotation.x||
               a.rotation.y!=b.rotation.y||a.rotation.z!=b.rotation.z||a.rotation.w!=b.rotation.w){
                UpdateTransform(slot);
                c.still=0;c.queued=false;
                if(Drifted(slot))what|=Stir;
            }else{
                // AI_NAV_CROWN_SHADOW_R2: long enough at rest for the sun cache.
                c.still+=seconds;
                if(c.still>=restAfter&&!c.queued){
                    const U word=slot>>5;
                    if(word>=restBits.size()||!(restBits[word]&(1u<<(slot&31u)))){c.queued=true;what|=Queue;}
                }
            }
            continue;
        }
        c.still=0;c.queued=false;
        if(Drifted(slot))what|=Stir;
        const V span=c.bounds.Span();
        const auto vertical=Turn(c.pose.rotation,up);
        const float spin=Norm(c.before.angular);
        const float gyration=spin>.001f?std::sqrt(2.f*c.before.rotationalEnergy/c.pose.mass)/spin:.26f*Norm(span);
        const V free=c.before.velocity-up*(standardGravity*seconds);
        c.shock=Norm(c.pose.velocity-free)+.35f*Norm(c.pose.angular-c.before.angular)*gyration;
        // Count only visible departure from the original structure.
        // A nearly upright tower can move metres while still supported.
        const float distance=std::max({2.f,.36f*std::cbrt(c.volume),.23f*span.y});
        if(!c.departed&&(Norm(c.pose.at-c.pivot)>distance||vertical.y<.90f||
                         c.pivot.y-c.pose.at.y>std::max(2.f,.14f*span.y))){
            c.departed=true;
            what|=Leave;
        }
        if(c.cells.size()>240u)what|=Tell;
        own.active+=U(c.pose.active);
        UpdateTransform(slot);
    }
    });
    for(const auto& l:lanes){
        active+=l.active;
        for(const auto& n:l.notes){
            auto& c=parts[n.slot];
            if(n.what&Lost){
                // One exploded body: it leaves as dust, the rest go on.
                Warn("non-finite pose, that body removed");
                for(U i:c.cells)Own(i,earth);
                drifted+=U(c.cells.size());
                Free(n.slot);changed=true;
                continue;
            }
            if(n.what&Queue)restQueue.push_back(n.slot);
            if(n.what&Stir)Unrest(n.slot);
            if(n.what&Leave)for(U cell:c.cells)departures.push_back(tileOf[cell]);
            if(n.what&Tell)for(float t:{.045f,.18f,.6f,1.2f,2.4f,4.8f,8.f,12.f})if(n.was<t&&c.quiet>=t){
                const auto vertical=Turn(c.pose.rotation,up);
                std::printf("[Assembly] motion=%u cells=%zu t=%.2f centre=%.2f,%.2f,%.2f tilt=%.1f speed=%.2f spin=%.2f vy=%.2f KE=%.1f active=%d\n",
                    c.generation,c.cells.size(),c.quiet,c.pose.com.x,c.pose.com.y,c.pose.com.z,
                    std::acos(std::clamp(vertical.y,-1.f,1.f))*57.29578f,Norm(c.pose.velocity),
                    Norm(c.pose.angular),c.pose.velocity.y,Energy(c.pose),int(c.pose.active));
            }
        }
    }
    lastActive=active;
    peakActive=std::max(peakActive,active);
    Settle(seconds);
    const auto posed=Clock::now();
    if(!ResolveJoints(seconds))return Fail("joints");
    const auto stressed=Clock::now();
    // Each moving body feels the same normal impulse, in opposite
    // directions. Treating only the lower id made the smaller supporting
    // piece unbreakable whenever it happened to be created second.
    const size_t pairCount=contacts.size();
    for(size_t i=0;i<pairCount;++i) {
        TouchEvent peer=contacts[i];
        if(!Slot(peer.b))continue;
        std::swap(peer.a,peer.b);peer.normal=peer.normal*-1.f;
        contacts.push_back(peer);
    }
    // Evaluate the strongest point first. Never reprocess a recycled slot.
    // Ties by the pair: the same order whatever the number of lanes.
    Phys::ParallelSort(contacts.begin(),contacts.end(),[](const auto& a,const auto& b){
        return a.impulse!=b.impulse?a.impulse>b.impulse:a.a!=b.a?a.a<b.a:a.b<b.b;});
    std::vector<U> hitSites;
    for(const auto& e:contacts){
        const U slot=Slot(e.a);
        if(!slot)continue;
        const auto& c=parts[slot];
        const float dv=e.impulse/std::max(c.pose.mass,.01f);
        const U peer=Slot(e.b);
        const bool fixed=e.b<firstRigid;
        // Failure of a bearing under a much larger moving load.
        if(peer&&c.cells.size()>=8&&c.depth<3&&e.normal.y>.32f&&
            parts[peer].pose.mass>c.pose.mass*5.f&&dv>1.35f+.6f*c.depth){
            if(!Crack(slot,e,false,e.speed>4.8f&&c.volume>35.f))return Fail("bearing crack");
            continue;
        }
        if(e.speed<2.f||c.quiet<(c.depth?.014f:.052f))continue;
        U other=0;
        if(e.b>0&&e.b<=tiles.size())other=tiles[e.b-1].unused;
        const auto span=c.bounds.Span();
        const auto vertical=Turn(c.pose.rotation,up);
        const float moment=Norm(Cross(e.point-c.pose.com,e.normal))*dv;
        // Pair impulses are estimates. A tower often strikes several roof
        // faces on the same tick. Require a real closing contact plus a
        // change of linear or angular momentum in the incident body.
        const bool loaded=std::min(dv,c.shock+.25f)>.72f||(fixed&&c.shock>.85f&&dv>.32f);
        const bool structural=c.cells.size()>=24u&&c.volume>35.f&&Longest(span)>6.f&&
            c.depth<4&&loaded&&e.speed>4.65f+.64f*c.depth&&
            (c.before.velocity.y<-2.f||vertical.y<.965f||c.departed||c.quiet>.32f);
        const bool hinge=!structural&&span.y>std::max(13.f,1.45f*std::max(span.x,span.z))&&
            vertical.y>.26f&&vertical.y<.965f&&moment>span.y*.46f;
        const float applied=std::min({e.impulse,c.pose.mass*e.speed,c.pose.mass*(c.shock+.15f)});
        const float energy=applied*e.speed;
        const float r=std::min(16.f,.243f*std::cbrt(energy));
        const U contacted=other;
        const bool base=other==c.structure&&e.normal.y<-.37f&&loaded&&e.speed>4.f&&c.volume>44.f;
        const bool canBreak=base||(other!=c.structure&&e.speed>4.5f);
        if(experimental&&other){
            RecordImpact(e.b-1,e,c,applied,canBreak);
            other=0;   // only the winning contact can request a local cut
        }else if(other&&r>=3.05f&&canBreak){
            if(std::find(hitSites.begin(),hitSites.end(),other)!=hitSites.end())other=0;
            else hitSites.push_back(other);
        }else other=0;
        if(r>=1.6f&&e.speed>=3.f&&(!peer||e.a<e.b)){
            if(experimental&&loaded&&c.shock>1.1f){
                const U seed=Hash(e.a+steps*173u);
                const V drift=V{Rand(seed)*3.f-1.5f,1.2f+Rand(seed+2)*3.4f,Rand(seed+1)*3.f-1.5f};
                const bool ground=!e.b&&e.normal.y<-.4f;
                fines.push_back(DustCloud(e.point,.9f+std::min(6.3f,.78f*r),drift,seed,ground?2u:finishes[tileOf[c.cells.front()]].Timber()?3u:0u));
            }
            inbox.push_back({e.point,e.speed,e.normal,r,++landings,c.structure,other,U(c.cells.size()),.42f*applied});
            if(other||structural||c.cells.size()>=150u&&dv>.32f)
                std::printf("[Assembly] contact=%u source=%u contactSite=%u cutSite=%u cells=%zu speed=%.2f impulse=%.2f radius=%.2f shock=%.2f dv=%.2f\n",
                    c.generation,c.structure,contacted,other,c.cells.size(),e.speed,e.impulse,r,c.shock,dv);
        }
        if(c.cells.size()>=8&&c.depth<5&&
           (structural||hinge||(e.speed>6.f+float(c.depth)*1.55f&&dv>1.65f&&c.shock>.82f))){
            if(!Crack(slot,e,hinge,structural))return Fail("crack");
        }
    }
    if(experimental){
        const U ticks=impactClock.Advance(quanta);
        if(ticks)CloseWindow(ticks);
    }
    if(experimental&&!Resting(seconds))return Fail("resting loads");
    if(previous!=splits&&!RepairBindings())return Fail("repair bindings");
    const auto end=Clock::now();
    auto ms=[](auto a,auto b){return std::chrono::duration<double,std::milli>(b-a).count();};
    if((steps%120u==0&&active)||(active>180&&steps%30u==1)||ms(began,end)>24.)
        std::printf("[AssemblyTime] tick=%u bodies=%zu active=%u pairs=%zu solve=%.3f pose=%.3f stress=%.3f fracture=%.3f hz=%u pendingMs=%.1f\n",
            steps,bodyKeys.size(),active,pairCount,ms(began,integrated),ms(integrated,posed),
            ms(posed,stressed),ms(stressed,end),120u/quanta,elapsed*1000.);
    // GPU world (FracturePhysics.h): submit the next step with this step's
    // cracks, releases and loads. Jolt: nothing.
    physics.Flush(following);
    return true;
}
