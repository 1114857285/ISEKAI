// AI_NAV_CROWN_ELEMENTS_PLAY. How the player holds the elements, and what the
// ground and the flood do to feet. Part of CrownPlay.cpp.

// Where the reticle meets something: stone, soil, ice or the top of water.
bool Play::Point(float reach,V& at) const {
    Hit h=Trace(eye,look,reach);
    float best=h.Found()?h.distance:reach;
    bool found=h.Found();
    if(waterCollision&&waterCollision->Active()){
        const int n=std::max(1,int(best/1.4f));
        for(int k=1;k<=n;++k){
            const float s=best*k/n;
            const V p=eye+look*s;
            float level=0;V flow{};
            if(!WaterAt(p,level,flow)||p.y>level)continue;
            float lo=best*(k-1)/n,hi=s;
            for(int e=0;e<8;++e){
                const float mid=.5f*(lo+hi);const V q=eye+look*mid;
                if(WaterAt(q,level,flow)&&q.y<=level)hi=mid;else lo=mid;
            }
            best=hi;found=true;break;
        }
    }
    at=eye+look*best;
    return found;
}
// A held button feeds the chosen element. X takes the elements in hand or puts
// them away; 1 to 7 choose one.
void Play::Elemental(Input& input,float dt){
    if(!Crown::TestBuild())return;
    // For pictures of the player's own way in: 1..7, held from 2 s to 7 s.
    static const U shown=U(std::clamp(GetEnvironmentFloat(L"DX12_CROWN_ELEMENT_HAND",0),0.f,8.f));
    if(shown){input.element=shown;input.primary=clock>2&&(shown==8?clock<7:std::fmod(clock-2,3.2f)<1.5f&&clock<11);pitch=-.13f;}
    if(input.elements&&!last.elements)hud.element=hud.element?0:std::max(1u,heldElement);
    if(!hud.element){if(casting)elements.Fizzle(casting);casting=0;return;}
    // 9: one cut through what is looked at, down to the right.
    if(input.slash){const V right=Unit(V{look.z,0,-look.x});Slash(eye,look,right*.77f+Up*-.64f,hud.mortal?160.f:420.f);}
    // 0: a ball of what is looked at is gone. -: a bore from the hand through all of it.
    if(input.vanish){
        const Hit h=matter.Trace(eye,look,hud.mortal?160.f:420.f,{},false,false);
        if(h.Found())Hole(h.point+look*(hud.mortal?2.5f:7.f),{},hud.mortal?5.f:14.f,0);
    }
    if(input.beam)Beam(foot+Up*(hud.mortal?1.3f:13.f)+look*(hud.mortal?1.5f:8.f),look,hud.mortal?2.f:6.f,hud.mortal?200.f:500.f);
    if(input.element)hud.element=heldElement=input.element;
    heldElement=hud.element;
    const bool cast=input.primary&&dt>0;
    input.primary=false;                       // no bolt from the same button
    if(!cast){if(casting&&dt>0){elements.Loose(casting);casting=0;}return;}
    V at;
    const float scale=hud.mortal?1.f:3.f;
    if(!Point(hud.mortal?160.f:420.f,at))at=eye+look*(hud.mortal?60.f:180.f);
    const V side{look.z,0,-look.x};
    const V hand=hud.mortal?foot+Up*1.35f+Unit(side)*.34f+look*.8f:foot+(Up*13.f+Unit(side)*4.f)*pose.scale+look*7.f;
    // The way is that of the reticle; the target may be nearer than the hand.
    const Hit stone=matter.Trace(eye,look,Length(at-eye)+.5f,{},false,false);
    const V target=Dot(at-hand,look)>1.f?at:hand+look*4.f;
    // What pulls is a hand for as long as it is held. All else gathers while the
    // button is down and goes when it is let go (AI_NAV_CROWN_ELEMENTS_CAST).
    if(hud.element-1==Elements::Pull){elements.Hold(Elements::Pull,target,hand,look,scale,stone.tile!=~U{});return;}
    if(!casting){
        casting=elements.Begin(hud.element-1,hand,scale);
        // The trace that it leaves (AI_NAV_CROWN_DAYS).
        static constexpr U trace[]={Days::Deed::Flood,Days::Deed::Frost,Days::Deed::Fire,Days::Deed::Storm,Days::Deed::Storm,Days::Deed::Ram,Days::Deed::Flood};
        if(casting&&hud.element-1<std::size(trace))Did(trace[hud.element-1],target,9.f*scale);
    }
    if(casting&&!elements.Aim(casting,hand,target,look))casting=0;
}

// The buildings around, the tallest first.
static std::vector<Box> Tall(const Matter& matter,V base){
    std::vector<Box> all(matter.structures.size(),Box{{1.e8f,1.e8f,1.e8f},{-1.e8f,-1.e8f,-1.e8f}});
    for(const auto& c:matter.contact)if(!c.bedrock&&c.structure<all.size()){
        const Box b=c.volume.Bounds();
        all[c.structure].lo=Fracture::Min(all[c.structure].lo,b.lo);all[c.structure].hi=Fracture::Max(all[c.structure].hi,b.hi);
    }
    all.erase(std::remove_if(all.begin(),all.end(),[&](const Box& b){const V m=(b.lo+b.hi)*.5f;return !(b.hi.y>b.lo.y+9)||std::abs(m.x-base.x)>100||std::abs(m.z-base.z)>100||b.hi.x-b.lo.x>40||b.hi.z-b.lo.z>40;}),all.end());
    std::sort(all.begin(),all.end(),[](const Box& a,const Box& b){return a.hi.y-a.lo.y>b.hi.y-b.lo.y;});
    for(const auto& b:all)std::printf("[Demo] building %.0f,%.0f, %.0f x %.0f m, %.0f m high\n",.5f*(b.lo.x+b.hi.x)-base.x,.5f*(b.lo.z+b.hi.z)-base.z,b.hi.x-b.lo.x,b.hi.z-b.lo.z,b.hi.y-b.lo.y);
    return all;
}
bool Play::Slash(V from,V way,V edge,float reach){
    const Hit h=matter.Trace(from,way,reach,{},false,false);
    if(!h.Found()||h.tile>=matter.contact.size()||h.body)return false;
    V n=Unit(V{way.y*edge.z-way.z*edge.y,way.z*edge.x-way.x*edge.z,way.x*edge.y-way.y*edge.x});
    if(n.y<0)n=n*-1.f;
    const auto& part=matter.contact[h.tile];
    const auto use=matter.structures[part.structure].use;
    if(n.y<.2f||use==Use::Rock||part.bedrock)return false;
    Fracture::Impact edit{};
    edit.slice=edit.settlement=true;
    edit.struck=part.structure+1;edit.contact=h.point;edit.normal=edit.travel=n;
    edit.carve={h.point,{1,1,1},0,0};
    shots.push_front({std::move(edit),Type::Collapse});
    Did(Days::Deed::Cut,h.point,18.f);
    std::printf("[Slash] site %u at %.1f,%.1f,%.1f, %.0f degrees from level\n",part.structure,h.point.x,h.point.y,h.point.z,57.29578f*std::acos(std::min(1.f,n.y)));
    return true;
}

U Play::Hole(V at,V axis,float radius,float length){
    const bool bore=Length(axis)>.5f;
    if(bore)axis=Unit(axis);
    std::vector<U> sites;
    for(const auto& c:matter.contact){
        if(std::find(sites.begin(),sites.end(),c.structure)!=sites.end())continue;
        const Box b=c.volume.Bounds();
        const auto near_=[&](V p){return Length(Fracture::Max(b.lo,Fracture::Min(b.hi,p))-p)<radius;};
        bool met=!bore&&near_(at);
        if(bore){
            // Only the part of the line that is beside the box.
            const V m=(b.lo+b.hi)*.5f-at;
            const float along=Dot(m,axis),half=.5f*Length(b.hi-b.lo)+radius;
            if(along<-half||along>length+half||Length(m-axis*along)>half)continue;
            for(float s=std::max(0.f,along-half);s<=std::min(length,along+half)&&!met;s+=.4f*radius)met=near_(at+axis*s);
        }
        if(met)sites.push_back(c.structure);
    }
    for(U s:sites){
        Fracture::Impact edit{};
        edit.slice=edit.settlement=true;
        edit.struck=s+1;edit.contact=at;edit.normal=Up;
        edit.travel=bore?axis:V{};edit.hole=radius;edit.length=length;
        edit.carve={at,{1,1,1},0,0};
        shots.push_front({std::move(edit),Type::Collapse});
    }
    if(!sites.empty())Did(Days::Deed::Bore,at,radius);
    if(bore)for(float s=2*radius;s<std::min(length,260.f);s+=2*radius)if(matter.Obstructed(at+axis*s))Did(Days::Deed::Bore,at+axis*s,radius);
    std::printf("[Hole] %s of %.1f m at %.1f,%.1f,%.1f meets %zu structures\n",bore?"bore":"ball",radius,at.x,at.y,at.z,sites.size());
    if(!bore&&!sites.empty()){
        elements.glares.push_back({at,6.f*radius,60.f*radius,0,.30f,{.62f,.50f,1.f}});
        elements.noises.push_back({2,at,radius});
    }
    return U(sites.size());
}
// From the side of the city, aside of the way that all is thrown at it.
bool Play::PeakView(V& eye,V& unit) const {
    if(peaks.empty())return false;
    const auto& b=peaks[0].box;
    const V c=(b.lo+b.hi)*.5f,way=Unit(V{c.x,0,c.z}),side{-way.z,0,way.x};
    eye=c-way*360.f+side*210.f;eye.y=b.hi.y+30;
    V aim=c;aim.y=b.hi.y-75;
    unit=Unit(aim-eye);
    return true;
}
// AI_NAV_CROWN_MOUNTAIN. Two charges, a bore, one cut over it, and then all that the
// part over the cut lies on.
void Play::Assault(float before,float t,V way,bool bore){
    if(peaks.empty())return;
    const Box& b=peaks[0].box;
    const auto due=[&](float at){return before<at&&t>=at;};
    const V side{-way.z,0,way.x},c=(b.lo+b.hi)*.5f;
    const float high=b.hi.y-b.lo.y,wide=b.hi.x-b.lo.x,s=std::clamp(high/113.f,.5f,1.8f);
    for(int k=0;k<2;++k)if(due(2+1.5f*k)){
        V at=c+side*((k?.17f:-.17f)*wide)-way*(.20f*wide);
        at.y=b.hi.y+20;
        Hit h=matter.Trace(at,Up*-1.f,high+30.f,{},false,false);
        // In a chamber driven into the rock: on the face of it most of the blast is lost to the air.
        if(h.Found()){
            const V in=Unit(V{c.x,h.point.y-34.f*s,c.z}-h.point);
            h.point=h.point+in*(30.f*s);
            Burst(h,120.f*s,Flash::Type::Orb);
        }
        std::printf("[Assault] charge at %.0f,%.0f,%.0f found=%d\n",h.point.x,h.point.y,h.point.z,int(h.Found()));
    }
    if(bore&&due(6)){
        V at=c;at.y=b.lo.y+.34f*high;
        Beam(at-way*(wide+90.f),way,24.f,2*wide+180.f);
    }
    const float slope=43/57.29578f;
    V on=c-way*(.08f*wide);on.y=b.lo.y+.65f*high;
    const V n=Up*std::cos(slope)-way*std::sin(slope),down=way*-std::cos(slope)-Up*std::sin(slope);
    if(due(9)){
        Fracture::Impact edit{};
        edit.slice=edit.settlement=true;
        edit.struck=peaks[0].site+1;edit.contact=on;edit.normal=edit.travel=n;
        edit.carve={on,{1,1,1},0,0};
        edit.length=std::clamp(.75f*wide,90.f,240.f);
        std::printf("[Assault] cut at %.0f,%.0f,%.0f, %.0f m about it\n",on.x,on.y,on.z,edit.length);
        shots.push_front({std::move(edit),Type::Collapse});
    }
    for(int k=0;k<6;++k)if(due(14+.6f*k))Hole(on+side*(33.f*s*float(k%3-1))+down*((k/3?-14.f:24.f)*s)-n*(20.f*s),{},32.f*s,0);
}
void Play::Beam(V from,V way,float radius,float length){
    way=Unit(way);
    // It ends in the ground; stone does not stop it.
    for(float s=2;s<length;s+=2){const V p=from+way*s;if(p.y<matter.land.Sample(p.x,p.z)){length=s;break;}}
    const Hit first=matter.Trace(from,way,length,{},false,false);
    Hole(from,way,radius,length);
    const bool great=radius>10;             // as thick as the hole, and longer to look at
    elements.arcs.push_back({from,from+way*length,(great?.40f:.36f)*radius,0,great?1.5f:.55f,true});
    radius=std::min(radius,10.f);           // of the light and the smoke
    elements.noises.push_back({2,from+way*3.f,2.f*radius});
    for(float s=4;s<std::min(length,150.f);s+=18)elements.glares.push_back({from+way*s,14.f*radius,55.f*radius,0,.40f,{.62f,.84f,1.f}});
    // What it burned out of the wall comes out in front as hot smoke.
    if(first.Found())elements.puffs.push_back({first.point-way*1.f,0,.10f*radius*radius,0,.03f*radius*radius,3.f*radius*radius,radius});
}

// AI_NAV_WATER_BLOB. A body of water against a wall: the pressure is rho U^2,
// and a wall gives as a plate that bends, by its thickness over its span
// squared. (Boards and joints of wood carry some 10 MPa, masonry half of one.)
void Play::Slam(const Elements::Slam& s){
    const float u=Length(s.v);
    if(u<3)return;
    const V way=s.v*(1/u);
    // It is as wide as a door: what gives first is looked for over all of its width.
    const V side=Unit(std::abs(way.y)<.9f?V{way.z,0,-way.x}:V{1,0,0});
    const V over{side.y*way.z-side.z*way.y,side.z*way.x-side.x*way.z,side.x*way.y-side.y*way.x};
    const float push=u*u,span=3;                                                                    // kPa; m
    Hit h;float thick=0,holds=1.e9f;bool wood=false;
    for(int k=0;k<13;++k){
        const float r=.8f*s.radius*std::sqrt(k/12.f),turn=2.39996f*k;
        const Hit q=matter.Trace(s.p+side*(r*std::cos(turn))+over*(r*std::sin(turn)),way,1.6f*s.radius+u*.05f,{},false,false);
        if(!q.Found()||q.tile>=matter.contact.size())continue;
        float deep=0;
        while(deep<5&&matter.Obstructed(q.point+way*(deep+.1f)))deep+=.2f;
        // A block of timber stands for boards on posts: a tenth of it is wood in one plane.
        const bool boards=matter.contact[q.tile].timber;
        const float plate=boards?.03f+.1f*deep:deep,bears=1.33f*(boards?10000.f:500.f)*plate*plate/(span*span);
        if(bears<holds){h=q;holds=bears;thick=deep;wood=boards;}
    }
    if(!h.Found())return;
    std::printf("[Slam] %.1f t at %.1f m/s, %.0f kPa on %.1f m of %s that holds %.0f\n",s.tonnes,u,push,thick,wood?"wood":"stone",holds);
    if(push<holds)return;
    Hit at=h;at.travel=way;at.normal=way*-1.f;at.impulse=.5f*s.tonnes*u;at.closing=u;
    Burst(at,s.radius*std::min(1.1f,.6f+.3f*std::sqrt(push/holds-1)),Type::Collapse,false,matter.contact[h.tile].structure+1,h.tile);
}

// The laws at work, once per step of the world. After the soil has moved and
// before its surface goes to the solvers.
void Play::Nature(float dt){
    if(!Crown::TestBuild()||dt<=0)return;
    Elements::Scene scene{matter.land,matter,device,waterCollision,air,
        [](const void* user,V p,float& level,V& flow){return static_cast<const Play*>(user)->WaterAt(p,level,flow);},this,mix,
        [](const void* user,V p,float& level,V& flow,V& slope){return static_cast<const Play*>(user)->WaterPlane(p,level,flow,slope);}};
    elements.Step(scene,dt);
    // One list for every solver (AI_NAV_CROWN_FIELDS).
    if(!elements.fields.empty()||!elements.hands.empty()||fielded){
        fielded=!elements.fields.empty()||!elements.hands.empty();
        device.Fields(elements.fields.data(),U(elements.fields.size()));
        elements.hands.insert(elements.hands.end(),elements.fields.begin(),elements.fields.end());
        if(waterCollision)waterCollision->Fields(elements.hands.data(),U(elements.hands.size()));
        if(mix)mix->Fields(elements.fields.data(),U(elements.fields.size()));
    }
    Tear(dt);
    Crack(dt);
    for(const auto& p:elements.pours)floods.push_back({p.p,p.radius,p.volume,p.seconds});
    for(const auto& tree:elements.felled){
        if(matter.Alone(tree.tree)){windfall.push_back(tree);continue;}
        // It shares its roots with a building: one cut into that stem alone.
        const V p=tree.p,way=tree.way;
        // From behind, so that it falls the way it was bent.
        const V to=Length(way)>.5f?way:V{-1,0,0};
        const Hit h=matter.Trace(p-to*2.5f,to,5.f,{},false,false);
        if(!h.Found())continue;
        // The stem gives way where it has burned through; nothing flashes.
        Fracture::Impact cut;
        cut.carve={h.point,{1.25f,1.25f,1.25f},0xc7721u,.115f};
        cut.contact=h.point;cut.normal=h.normal;cut.travel=h.travel;cut.body=h.body;
        if(!h.body&&Together()){
            // Of that building alone, so it goes with the others (AI_NAV_CROWN_STRIKES).
            cut.collision=true;cut.struck=matter.contact[h.tile].structure+1;
            cut.closing=1.5f;cut.impulse=4.f;
            Struck(std::move(cut),h.tile);
            continue;
        }
        cut.radial=true;
        shots.push_back({cut,Type::Collapse});
    }
    for(const auto& b:elements.slams)Slam(b);
    for(const auto& b:elements.blasts){
        const float radius=std::min(26.f,Phys::Elements::Breaks(b.energy));
        // The wave in the open air pushes a dish into the water below it, and
        // whoever stands near off his feet.
        float level=0;V flow{};
        const V under{b.p.x,matter.land.Sample(b.p.x,b.p.z)+.1f,b.p.z};
        if(waterCollision&&WaterAt(under,level,flow)){
            const float height=std::max(0.f,b.p.y-level)/(2.4f*radius);
            if(height<1)waterCollision->Strike(b.p.x,level,b.p.z,1.25f*radius,26.f*(1-height),0,0,true,false);
        }
        const V away=foot+Up-b.p;
        const float far_=Length(away),push=30.f/((far_/radius+.4f)*(far_/radius+.4f));
        hud.impact=std::max(hud.impact,std::min(1.f,1.6f*radius/(far_+radius)));
        if(hud.mortal&&push>1.5f){
            speed=speed+Unit(V{away.x,0,away.z})*std::min(push,26.f);
            stagger=std::max(stagger,std::min(1.6f,.12f*push));
            walker.fall=std::min(walker.fall,-std::min(9.f,.4f*push));
        }
        std::printf("[Elements] blast %.1f MJ, breaks %.1f m at %.1f,%.1f,%.1f\n",b.energy,radius,b.p.x,b.p.y,b.p.z);
        elements.Shatter(matter.land,b.p,1.3f*radius,Up*std::min(16.f,3.f+radius));
        if(radius<.9f)continue;
        Hit h=Trace(b.p+Up*.5f,Up*-1.f,40.f);
        // In the open it acts on what is nearest; the wave is that of any blast.
        h.point=b.p;h.normal=Up;h.travel=Up*-1.f;h.tile=~U{};h.body=0;h.surface=true;h.distance=0;
        Burst(h,radius,Type::Orb);
    }
}

// A pull is a load like any other: a lump of masonry hangs on its mortar, and
// where the pull on it is more than that can hold, it comes away.
void Play::Tear(float dt){
    for(const auto& a:elements.active)if(a.pull>0){
        if((tearing-=dt)>0)return;
        tearing=.12f;
        const auto roll=[&]{tears=tears*1664525u+1013904223u;return 2.f*float(tears>>8)*(1.f/16777216.f)-1.f;};
        // Feel around for stone, two dozen ways at a time.
        Hit h;V way{};
        for(int k=0;k<24&&h.tile==~U{};++k){
            way=V{roll(),.7f*roll(),roll()};
            const float n=Length(way);
            if(n<.1f||n>1)continue;
            way=way*(1/n);
            h=matter.Trace(a.at,way,a.radius,{},false,false);
        }
        if(h.tile==~U{})return;
        const float r=h.distance/a.radius,hold=1-std::clamp((r-.6f)/.4f,0.f,1.f);
        const float size=std::clamp(.21f*a.radius,1.2f,5.f)*(.75f+.35f*std::abs(roll()));
        if(matter.contact[h.tile].bedrock)return;
        const float lump=std::max(size,Lump(h.tile));
        if(1.e-3f*Phys::Elements::Of(Phys::Elements::Stuff::Limestone).density*a.pull*hold*lump<Phys::Elements::kMortar)return;
        std::printf("[Elements] tore %.1f m of stone at %.1f of %.1f m\n",lump,h.distance,a.radius);
        Pry(h,size,way);
        return;
    }
}

// Out of the wall comes not less than one of the blocks that it is made of: a
// great tower is made of great ones. The cut takes a block if its middle is
// within .6 of the size.
float Play::Lump(U tile) const {return .95f*Length(matter.contact[tile].volume.Pitch());}
void Play::Pry(const Hit& h,float size,V way,bool gently){
    const V block=matter.contact[h.tile].volume.Pitch();
    const float course=std::abs(h.normal.x)*block.x+std::abs(h.normal.y)*block.y+std::abs(h.normal.z)*block.z;
    size=std::max(size,Lump(h.tile));
    Fracture::Impact cut;
    cut.carve={h.point-h.normal*std::min(.4f*size,.5f*course),{size,size,size},0xc7721u,.115f};
    cut.contact=h.point;cut.normal=h.normal;cut.travel=way*-1.f;cut.body=h.body;
    if(gently){
        // Nothing pushes it: what held it has gone, and it drops where it was.
        cut.collision=true;cut.closing=.4f;cut.impulse=.2f;
        if(!h.body&&Together()){cut.struck=matter.contact[h.tile].structure+1;Struck(std::move(cut),h.tile);return;}
    }else cut.radial=true;
    shots.push_back({cut,Type::Collapse});
}
// Stone that was hot and is suddenly cold comes out of the wall block by block.
void Play::Crack(float dt){
    if((cracking-=dt)>0||pending||!shots.empty())return;
    const auto* f=elements.Spent();
    if(!f)return;
    cracking=.10f;
    const V p=f->p,n=f->n;
    const float cracked=f->skin.cracked;
    const bool burned=f->wood;
    const Hit h=matter.Trace(p+n*.6f,n*-1.f,1.6f,{},false,false);
    if(h.tile==~U{}||h.body){elements.Bare(p,.1f);return;}
    const float size=std::max(1.3f,Lump(h.tile));
    std::printf("[Elements] cracked %.2f: %.1f m of the wall at %.1f,%.1f,%.1f\n",cracked,size,p.x,p.y,p.z);
    Pry(h,size,n*-1.f,burned);
    elements.Loosened(h.point,.62f*size);
    elements.noises.push_back({1,h.point,size});
}

// Feet on ice, and a man in a flood. The usual gait steers the speed as it
// likes; here the ground gives no more than friction allows, and running
// water and a slope take what they want.
void Play::Footing(V& wanted,float dt){
    adrift=0;
    if(!Crown::TestBuild()||dt<=0)return;
    const float ground=matter.land.Sample(foot.x,foot.z);
    const bool onGround=foot.y<ground+.15f;
    float grip=onGround?elements.Grip(foot):1.f;
    if(hud.mortal)for(const auto& d:elements.drops)if(!d.down&&d.frozen>.5f){
        // A hailstone on the head: a parcel stands for the dozen around it.
        const V at=d.p-(foot+Up*1.7f);
        if(at.x*at.x+at.z*at.z<.8f&&std::abs(at.y)<.5f+.6f*dt*Length(d.v)){
            stagger=std::min(1.4f,stagger+.35f);hud.impact=std::max(hud.impact,.38f);
        }
    }
    if(stagger>0){stagger=std::max(0.f,stagger-dt);grip=std::min(grip,.12f);wanted=wanted*.25f;}
    float level=0;V flow{};
    const bool wet=WaterAt(foot+Up*.1f,level,flow)&&level>foot.y+.05f;
    const float deep=wet?std::min(1.8f,level-foot.y):0.f;
    float kelvin=0;
    V wind=elements.Air(foot+Up*1.1f,kelvin);
    if(air){float w[3];air->Wind(foot.x,foot.y+1.1f,foot.z,w);wind=wind+V{w[0],0,w[2]};}
    const float blow=Length(wind);
    if(grip>.95f&&deep<.25f&&blow<9.f)return;
    adrift=grip>.95f?2:1;
    // Per unit of weight: what is left of it in the water, times friction.
    const float weight=1-.93f*std::clamp(deep/1.65f,0.f,1.f);
    const float mu=.85f*grip,most=mu*Fracture::standardGravity*weight;
    const V change=wanted-speed;
    const float asked=Length(change)/dt;
    V next=speed+change*(asked>most?most/asked:1.f);
    if(onGround&&grip<.6f){
        // Down the slope, less what friction holds.
        const V n=matter.land.SurfaceNormal(foot.x,foot.z);
        const V down{n.x*n.y,0,n.z*n.y};
        const float pull=Fracture::standardGravity*Length(down),hold=most*n.y;
        if(pull>hold||Length(speed)>.4f)next=next+Unit(down)*(std::max(0.f,pull-.6f*hold)*dt);
    }
    if(deep>0){
        const V rel{flow.x-next.x,0,flow.z-next.z};
        const float push=.5f*1.1f*.45f*deep/.078f*Length(rel);     // per second, for 78 kg
        next=next+rel*(1-std::exp(-push*dt));
        if(deep>1.25f)walker.fall=std::min(walker.fall,0.f);
    }
    if(blow>1){
        const V rel{wind.x-next.x,0,wind.z-next.z};
        next=next+rel*(1-std::exp(-.5f*.0012f*.9f/.078f*Length(rel)*dt));
    }
    const float fastest=Length(next);
    wanted=fastest>42.f?next*(42.f/fastest):next;
}

// AI_NAV_CROWN_ELEMENTS_DEMO (DX12_CROWN_ELEMENT_DEMO=1..7, station 12): hands
// that hold the same spells as the player's, at given times. Nothing else is
// scripted; what follows is up to the laws.
void Play::Demo(U tick){
    static const U asked=U(std::clamp(GetEnvironmentFloat(L"DX12_CROWN_ELEMENT_DEMO",0),0.f,32.f));
    const U which=hud.lab.reel?hud.lab.reel:asked;
    if(!which||which>32||hud.lab.station!=(which==15||which==22?6u:12u))return;
    const V base=Lab::Centre(hud.lab.station);
    const float t=tick/float(Lab::rate);
    const auto hold=[&](U kind,float x,float z,float up=0,V from={0,19,-70},float scale=1.f){
        V p=base+V{x,0,z};
        p.y=matter.land.Sample(p.x,p.z)+up;
        float level=0;V flow{};
        if(WaterAt(p+Up*.05f,level,flow))p.y=std::max(p.y,level);
        const V hand=base+from;
        elements.Hold(kind,p,hand,Unit(p-hand),scale,up>4);
    };
    const auto strike=[&](float x,float z,float radius){
        V p=base+V{x,0,z};p.y=matter.land.Sample(p.x,p.z);
        if(elements.Shatter(matter.land,p,radius,{0,9,0}))std::printf("[Demo] struck the ice at %.1f\n",t);
    };
    if(((which>=17&&which<=19)||which==21)&&tick%15==0){
        float level=0;V flow{};
        const bool wet=WaterAt(foot+Up*.1f,level,flow);
        std::printf("[Trial] t=%.2f at=%.2f,%.2f,%.2f v=%.2f,%.2f grip=%.2f deep=%.2f flow=%.2f,%.2f stagger=%.2f\n",t,foot.x-base.x,foot.y,foot.z-base.z,
            speed.x,speed.z,elements.Grip(foot),wet?level-foot.y:0.f,flow.x,flow.z,stagger);
    }
    using E=Elements;
    const float px=Lab::elementPool.x,pz=Lab::elementPool.z;
    switch(which){
    case 1:   // freeze a pool, break it, melt it
        if(t>1&&t<9){const float a=1.4f*(t-1);hold(E::Cold,px+7.f*std::sin(a),pz+7.f*std::cos(a));}
        if(tick==U(10.5f*Lab::rate))strike(px-2,pz-2,5.5f);
        if(tick==U(11.3f*Lab::rate))strike(px+7,pz+4,4.f);
        if(t>14&&t<20)hold(E::Fire,px+3,pz+3,0,{px-21,8,pz+7});
        break;
    case 2:   // water over the wall, frozen on its way, then soil on the slope
        if(t>1&&t<14)hold(E::Water,Lab::elementWall.x,Lab::elementWall.z-4.5f,0,{0,19,-70},1.35f);
        if(t>2.2f&&t<16)hold(E::Cold,Lab::elementWall.x,Lab::elementWall.z-10,0,{0,19,-70},1.35f);
        if(t>17&&t<21)hold(E::Earth,Lab::elementWall.x,Lab::elementWall.z-9);
        break;
    case 3:   // lightning into the pool, then a flame
        if(t>1&&t<6.5f)hold(E::Storm,px,pz);
        if(t>8.f&&t<9.5f)hold(E::Fire,px,pz,1.5f,{px-20,7,pz+8});
        break;
    case 4:   // the wood, and a wind
        if(t>1&&t<3)hold(E::Fire,Lab::elementWood.x-19,Lab::elementWood.z-12,.5f,{Lab::elementWood.x-34,4,Lab::elementWood.z-24});
        if(t>5&&t<16)hold(E::Wind,Lab::elementWood.x+10,Lab::elementWood.z,3,{Lab::elementWood.x-44,6,Lab::elementWood.z-8});
        break;
    case 5:   // rain, and then cold in its way
        if(t>1&&t<13)hold(E::Rain,0,-20);
        if(t>2.4f&&t<13)hold(E::Cold,0,-20,0,{0,19,-70},2.2f);     // as wide as the shower
        break;
    case 6:   // rain on a fire
        if(t>1&&t<3)hold(E::Fire,Lab::elementWood.x-19,Lab::elementWood.z-12,.5f,{Lab::elementWood.x-34,4,Lab::elementWood.z-24});
        if(t>6&&t<16)hold(E::Rain,Lab::elementWood.x-10,Lab::elementWood.z-6);
        break;
    case 7:   // every element once, for the frame time
        if(t>1&&t<15)hold(E::Fire,px,pz,1,{px+20,7,pz-14});
        if(t>1&&t<15)hold(E::Cold,Lab::elementWall.x,Lab::elementWall.z-10);
        if(t>2&&t<15)hold(E::Rain,0,-20);
        if(t>3&&t<15)hold(E::Storm,px+6,pz+6);
        break;
    case 8:   // a pull on a house, then let go towards the pool
        if(t>1&&t<11){
            const float k=std::clamp((t-7.5f)/2.f,0.f,1.f);
            hold(E::Pull,20-26*k,23.4f-9*k,7.5f+4*k,{14,3,-8},2.1f);     // the giant's
        }else if(t>=11&&t<11.05f)hold(E::Pull,-30,48,6,{14,3,-8},2.1f);
        break;
    case 9:   // the same hand over water, then at the wall
        if(t>1&&t<8.5f)hold(E::Pull,px+4*std::clamp(t-6,0.f,2.f),pz+9*std::clamp(t-6,0.f,2.f),0,{px+6,9,pz-32});
        break;
    case 11:  // one solver: water, sand, soil, snow; then a wave into them
        if(mix&&tick==U(.5f*Lab::rate)){
            const float y=matter.land.Sample(base.x-33,base.z+26);
            mix->Centre(base.x-33,y,base.z+26);
            using M=Phys::GpuMix;
            const M::Kind kinds[]={M::Water,M::Sand,M::Soil,M::Snow};
            for(int k=0;k<4;++k)mix->Block(kinds[k],base.x-42+6.f*k,y,base.z+24,1.6f,4.f);
        }
        if(mix&&t>7&&t<9.5f&&tick%3==0){
            const float y=matter.land.Sample(base.x-33,base.z+35),v[3]={0,-1,-9};
            for(int k=0;k<3;++k)mix->Ball(Phys::GpuMix::Water,base.x-39+6.f*k,y+1.4f,base.z+35,1.1f,.55f,v);
        }
        break;
    case 22:  // the same district; then water over it, and a frost as of deep space
        if(tick==U(3.2f*Lab::rate)){
            V p=base+V{-78,0,0};p.y=matter.land.Sample(p.x,p.z);
            floods.push_back({p,46.f,15000.f,3.f});
        }
        if(tick==U(10*Lab::rate)){elements.Season(base+V{-78,0,0},84.f,-180.f,4.f);std::puts("[Demo] frost");}
        if(tick==U(17*Lab::rate)){elements.Season(base+V{-78,0,0},104.f,60.f,2.f);std::puts("[Demo] thaw");}
        [[fallthrough]];
    case 15:  // a district of houses, all charges within a second (station 6)
        for(int side:{-1,1})for(int i=0;i<4;++i)for(int j=0;j<4;++j)for(int k=0;k<4;++k)if(tick==U(Lab::rate*(1+1.1f*k)+6*(i+j))){
            // First at the foot, then into what is left of it.
            constexpr float up[]={3,9,5,2},aside[]={0,4,-4,2};
            Hit h;
            h.point=base+V{side*(43.f+24*i)+aside[k],0,-34.5f+23*j-aside[k]};
            h.point.y=matter.land.Sample(h.point.x,h.point.z)+up[k];h.normal=Up;h.travel=Up*-1.f;
            Burst(h,13.f,Type::Orb);
        }
        break;
    case 23:  // a heap of clean ice in the dry basin; then it gets warm, until none is left
        // In layers that do not touch: three as large as a cart, then what fills the gaps.
        for(U k=0;k<120;++k){
            const auto roll_=[&](float a){const float x=std::sin(a*(k+1.f))*43758.547f;return x-std::floor(x);};
            const U kind=k<4?0u:k<40?1u:2u,n=kind==1?k-4:k-40,layer=kind==1?n/9:n/16,cell=kind==1?n%9:n%16;
            const float when=kind==0?(k<3?.2f:1.6f):kind==1?.9f+.55f*layer:3.2f+.35f*layer;
            if(tick!=U(when*Lab::rate))continue;
            const float size=kind==0?1.9f+.3f*roll_(12.99f):kind==1?.75f+.5f*roll_(12.99f):.32f+.32f*roll_(12.99f);
            const float gap=kind==1?3.3f:2.f,mid=kind==1?1.f:1.5f;
            V at=kind==0?(k<3?V{3.4f*std::cos(2.094f*k+.5f),2.2f,3.4f*std::sin(2.094f*k+.5f)}:V{0,8.5f,0}):
                 V{gap*(float(cell%(kind==1?3:4))-mid),kind==1?6.5f+.8f*layer:7.5f+.5f*layer,gap*(float(cell/(kind==1?3:4))-mid)};
            if(kind)at=at+V{.9f*(roll_(17.3f)-.5f),0,.9f*(roll_(83.9f)-.5f)}*(kind==1?1.f:.7f);
            const V c=base+V{px,0,pz};
            at=at+V{c.x,matter.land.Sample(c.x,c.z),c.z};
            elements.Chunk(at,{size*(.85f+.3f*roll_(91.7f)),size*(.65f+.3f*roll_(27.1f)),size*(.8f+.2f*roll_(63.1f))},6.2831853f*roll_(55.3f));
        }
        if(tick==U(7*Lab::rate)){elements.Season(base+V{px,0,pz},50.f,45.f,.7f);std::puts("[Demo] thaw");}
        break;
    case 24:  // clean ice into a full pool: how deep it rides, a pole that lies down, and then the thaw
        for(U k=0;k<34;++k){
            const auto roll_=[&](float a){const float x=std::sin(a*(k+1.f))*43758.547f;return x-std::floor(x);};
            if(tick!=U((.4f+.07f*k)*Lab::rate))continue;
            const U kind=k<3?0u:k<13?1u:2u;
            const float turn=2.39996f*k,far_=k<3?3.6f:3.2f+1.55f*std::sqrt(float(k)),size=kind==0?1.05f:kind==1?.55f+.25f*roll_(12.99f):.22f+.16f*roll_(12.99f);
            const V c=base+V{px+far_*std::cos(turn),0,pz+far_*std::sin(turn)};
            const V half=k%6==5?V{.45f*size,1.7f*size,.45f*size}:V{size*(.9f+.3f*roll_(91.7f)),size*(.6f+.3f*roll_(27.1f)),size*(.8f+.2f*roll_(63.1f))};
            elements.Chunk({c.x,base.y+Lab::elementGround+1.8f+half.y,c.z},half,6.2831853f*roll_(55.3f));
        }
        if(tick==U(13*Lab::rate)){elements.Season(base+V{px,0,pz},50.f,45.f,.7f);std::puts("[Demo] thaw");}
        break;
    case 25:  // no flame at all: the air over a wooden house and some trees gets as hot as an oven
        // One circle over the meadow, the house and the trees, all as hot as each other:
        // what takes fire when is up to what each is made of.
        if(tick==U(1.5f*Lab::rate))elements.Season(base+V{Lab::elementCabin.x+12,0,Lab::elementCabin.z},30.f,Phys::Elements::kAir,.02f);
        if(t>1.9f){
            auto& c=elements.climate;
            const float since=t-1.9f;
            c.celsius=Phys::Elements::kAir+std::clamp(std::min(since*21.f,(48-t)*60.f),0.f,405.f);
            if(tick%Lab::rate==0)std::printf("[Demo] t=%.0f air %.0f C\n",t,c.celsius);
        }
        break;
    case 26:  // a burning wood upwind of the house: what its embers can do, and what they cannot
        if(t>1&&t<3.5f)hold(E::Fire,Lab::elementWood.x-21,Lab::elementWood.z-3,1.5f,{Lab::elementWood.x-6,6,Lab::elementWood.z-16});
        if(t>5&&t<34)hold(E::Wind,Lab::elementCabin.x+4,Lab::elementCabin.z,3,{Lab::elementWood.x+4,9,Lab::elementWood.z+2},.55f);
        break;
    case 27:  // trees are blown down, then a flood picks them up: how deep wood rides, how far it goes
        if(tick==U(1.f*Lab::rate)){
            V p=base+V{Lab::elementWood.x+3,0,Lab::elementWood.z-12};p.y=matter.land.Sample(p.x,p.z)+2;
            elements.Gust(p,4000.f);
        }
        if(tick==U(5.f*Lab::rate)){
            V p=base+V{Lab::elementWood.x+3,0,Lab::elementWood.z-8};p.y=matter.land.Sample(p.x,p.z);
            floods.push_back({p,22.f,4200.f,2.5f});
            std::puts("[Demo] flood");
        }
        break;
    case 29:  // one cut through a tower, steeper than stone holds on stone; then one that is not
        for(int k=0;k<2;++k)if(tick==U((k?9.f:2.f)*Lab::rate)){
            const auto all=Tall(matter,base);
            if(size_t(k)>=all.size())break;
            const Box* tower=&all[k];
            const V mid=(tower->lo+tower->hi)*.5f,way=Unit(V{mid.x-base.x-64,0,mid.z-base.z-5}),right{-way.z,0,way.x};
            const float roll=(k?18.f:40.f)/57.29578f;
            const V aim{mid.x,tower->lo.y+(tower->hi.y-tower->lo.y)*(k?.45f:.42f),mid.z};
            Slash(aim-way*60.f,way,right*std::cos(roll)+Up*std::sin(roll),120.f);
        }
        break;
    case 30:{  // a ball of the tower gone, a beam through what is over it, and then all that it stands on
        const auto all=Tall(matter,base);
        static Box tower;
        if(tick==1&&!all.empty())tower=all[0];
        const V mid=(tower.lo+tower.hi)*.5f;
        const float high=tower.hi.y-tower.lo.y;
        if(tick==U(2.f*Lab::rate))Hole({mid.x,tower.lo.y+.37f*high,mid.z},{},7.2f,0);
        if(tick==U(6.f*Lab::rate)){
            const V from=base+V{67,0,-1},to{mid.x,tower.lo.y+.79f*high,mid.z};
            const V start{from.x,tower.lo.y+.62f*high,from.z};
            Beam(start,to-start,2.6f,170.f);
        }
        if(tick==U(11.f*Lab::rate))Hole({mid.x,tower.lo.y+.14f*high,mid.z},{},11.5f,0);
        break;
    }
    case 32:Assault((tick-1)/float(Lab::rate),t,{0,0,1},false);break;
    case 31:   // through a mountain, with a lake behind it
        if(tick==U(5.f*Lab::rate))Beam(base+V{0,Lab::mountainShelf+18.f,-205.f},{0,0,1},24.f,460.f);
        break;
    case 28:{  // water out of nothing but a hand: thrown at a house, frozen as it flies, and tipped over a roof
        static U ball=0;static V was{};
        const V home=base+V{Lab::elementCabin.x,0,Lab::elementCabin.z};
        const float floor_=matter.land.Sample(home.x,home.z);
        struct Act {float from,till;V at;float full;V go;float freeze;};
        static const Act acts[]={
            {.6f,2.6f,{-9.f,4.2f,-13.f},1.5f,{7.6f,2.2f,11.f},0},
            {6.f,8.f,{-9.f,4.2f,-13.f},1.5f,{5.f,9.5f,3.f},9.f},
            {12.5f,15.5f,{0,13.f,0},3.6f,{},0}};
        for(const auto& a:acts){
            const V at=home+V{a.at.x,floor_-home.y+a.at.y,a.at.z};
            if(tick==U(a.from*Lab::rate)){ball=elements.Gather(at,a.full);was=at;std::printf("[Demo] ball %u of %.1f m\n",ball,a.full);}
            if(t>a.from&&t<a.till){
                // Held as a hand holds it: never quite still.
                const V now=at+V{.12f*std::sin(1.9f*t),.10f*std::sin(2.6f*t),.10f*std::cos(1.6f*t)};
                elements.Lift(ball,now,(now-was)*float(Lab::rate),(t-a.from)/(.75f*(a.till-a.from)));was=now;
            }
            if(tick==U(a.till*Lab::rate)){elements.Throw(ball,a.go);std::puts("[Demo] let go");}
            if(a.freeze>0&&tick==U(a.freeze*Lab::rate)){const U ice=elements.Freeze(ball);std::printf("[Demo] frozen as it flies, lump %u\n",ice);}
        }
        break;
    }
    case 14:  // the ground under one side of a house, bite by bite
        for(int k=0;k<5;++k)if(tick==U((3+2.2f*k)*Lab::rate)){
            const V p=base+V{27.4f+2.5f*k,0,44};
            const float y=matter.land.Sample(p.x-2,p.z);
            const double moved=matter.land.Excavate({{p.x,y-3.4f,p.z-8.5f},{p.x+2.5f,y+20,p.z+8.5f}},{0,0,60});
            std::printf("[Demo] bite %d, %.1f m3 out from under the house\n",k+1,moved);
        }
        break;
    case 13:  // trees: a wind that rises until they break, then a blast
        if((t>1&&t<4.6f)||(t>8.5f&&t<12)){
            // First so that they bend and spring back, then as the giant's.
            const V hand=base+V{Lab::elementWood.x-36,8,Lab::elementWood.z-24};
            V p=base+V{Lab::elementWood.x-4,0,Lab::elementWood.z-20};p.y=matter.land.Sample(p.x,p.z)+5;
            elements.Hold(E::Wind,p,hand,Unit(p-hand),t<5?2.1f:3.f);
        }
        if(tick==U(14.5f*Lab::rate)){
            V p=base+V{Lab::elementWood.x+3,0,Lab::elementWood.z-12};p.y=matter.land.Sample(p.x,p.z)+2;
            elements.Gust(p,4000.f);
        }
        break;
    case 16:  // fire against a house, then rain on the hot stone
        if(t>1&&t<7){const float a=1.5f*(t-1);hold(E::Fire,20+2.5f*std::sin(a),23,5.2f+1.2f*std::cos(.7f*a),{12,8,4});}
        if(t>8.5f&&t<14)hold(E::Rain,20,20);
        break;
    case 12:  // soil out of a hand, on the flat
        if(t>1&&t<9)hold(E::Earth,-33,26);
        if(t>13&&t<18)hold(E::Pull,-33,26);
        break;
    // AI_NAV_CROWN_ELEMENTS_TRIAL. A man on foot in it; the bench holds W.
    case 17:  // runs onto stone and stops, then onto a frozen pool and stops
        if(tick==1){foot=base+V{px,5,pz-34};yaw=walker.heading=0;pitch=-.12f;}
        if(t>1&&t<12){const float a=1.4f*(t-1);hold(E::Cold,px+3.f*std::sin(a),pz-14+7.f*std::cos(a),0,{0,19,-70},1.35f);}
        break;
    case 18:  // stands in the way of a jet, then of a flood
        if(tick==1){foot=base+V{0,5,-20};yaw=walker.heading=0;pitch=-.12f;}
        if(t>1&&t<5)hold(E::Water,0,-13);
        if(tick==U(11*Lab::rate)){
            V p=base+V{0,0,22};p.y=matter.land.Sample(p.x,p.z);
            floods.push_back({p,14.f,2600.f,1.2f});
        }
        break;
    case 20:  // the giant's soil on the ramp behind the wall, then a long rain on it
        if(t>.5f&&t<6.f)hold(E::Earth,Lab::elementWall.x,Lab::elementWall.z+23,0,{0,19,-70},3.f);
        if(t>6.f&&t<20)hold(E::Rain,Lab::elementWall.x,Lab::elementWall.z+26,0,{0,19,-70},1.25f);
        break;
    case 21:{ // up the ramp behind the wall: over ice, and over soil on the ice
        const float x=Lab::elementWall.x,z=Lab::elementWall.z;
        const V hand{x-30,24,z+34};
        if(tick==1){foot=base+V{x,3,z+4};yaw=walker.heading=0;pitch=-.1f;}
        if(t>.3f&&t<5.6f)hold(E::Water,x+7*std::sin(2.6f*t),z+25+1.2f*std::sin(1.1f*t),0,hand,.72f);
        if(t>3.4f&&t<8.4f)hold(E::Cold,x,z+9+2.6f*(t-3.4f),0,hand,2.f);
        if(tick==U(14.6f*Lab::rate))strike(x+4,z+21,2.6f);
        if(t>18&&t<23.5f)hold(E::Earth,x,z+8+3.2f*(t-18),0,hand,.8f);
        break;
    }
    case 19:  // walks under a hailstorm
        if(tick==1){foot=base+V{0,5,-24};yaw=walker.heading=0;pitch=-.02f;}
        if(t>1&&t<13)hold(E::Rain,0,-20);
        if(t>2.4f&&t<13)hold(E::Cold,0,-20,0,{0,19,-70},2.2f);
        break;
    case 10:  // a wind on rain, and on loose stone
        if(t>1&&t<12)hold(E::Rain,0,-20);
        if(t>4&&t<12)hold(E::Wind,0,-20,6,{-38,6,-34});
        break;
    }
}
