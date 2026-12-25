// AI_NAV_FRACTURE_JOINTS. Material points, not body ids, own the unbroken
// connections. A point constraint transmits a world-space impulse. Multiple
// anchor positions on the same cut give a resisting moment about the cut.
Fracture::V Assembly::AtRestPoint(U i,V p) const {
    if(i==earth||!owners[i]||(owners[i]&fragment))return p;
    const auto& c=parts[owners[i]];
    return c.pose.at+Turn(c.pose.rotation,p-c.pivot);
}
Assembly::U Assembly::BodyOf(U i) const {
    if(i==earth||!owners[i])return 0;
    const U slot=owners[i];
    return (slot&fragment)?earth:parts[slot].generation;
}
Assembly::U Assembly::CellAt(U tile,V p) const {
    if(tile>=tiles.size())return earth;
    const auto& t=tiles[tile];
    const auto at=[](float v,float lo,float pitch,U n){return U(std::clamp(int(std::floor((v-lo)/pitch)),0,int(n)-1));};
    return Topology::Index(t,at(p.x,t.lo.x,t.pitch.x,U(t.n.x)),at(p.y,t.lo.y,t.pitch.y,U(t.n.y)),at(p.z,t.lo.z,t.pitch.z,U(t.n.z)));
}
Assembly::U Assembly::Follow(U cell,V& p,V& n) const {
    if(cell>=total)return 2;
    const U slot=owners[cell];
    if(!slot)return 0;
    if(slot&fragment)return 2;
    const auto& c=parts[slot];
    p=c.pose.at+Turn(c.pose.rotation,p-c.pivot);
    n=Turn(c.pose.rotation,n);
    return 1;
}
void Assembly::DropTie(size_t k,const char* why){
    if(ties[k].id)physics.Disconnect(ties[k].id);
    ties[k]=ties.back();ties.pop_back();
    Warn(why);
}
bool Assembly::RepairBindings(){
    for(size_t k=0;k<ties.size();){
        auto& t=ties[k];
        const U a=BodyOf(t.a),b=BodyOf(t.b);
        if(t.id&&a==t.bodyA&&b==t.bodyB){++k;continue;}
        if(t.id)physics.Disconnect(t.id);
        if(a==earth||b==earth||a==b){
            ties[k]=ties.back();ties.pop_back();
            continue;
        }
        const V u=AtRestPoint(t.a,t.point),v=AtRestPoint(t.b,t.point);
        // A lost end or an open gap is never welded back from a rest key.
        if(Norm(v-u)>.075f){
            ties[k]=ties.back();ties.pop_back();
            continue;
        }
        t.id=nextTie++;
        t.bodyA=a;t.bodyB=b;
        if(!physics.Connect(t.id,a,b,(u+v)*.5f)){
            Warn("a tie could not be reconnected, dropped");
            ties[k]=ties.back();ties.pop_back();
            continue;
        }
        ++k;
    }
    return true;
}

void Assembly::Shock(const Impact& h){
    // Only the local comminuted zone actually obliterates existing mortar.
    // Outside it the solver still decides whether the joint will part.
    if(ties.empty())return;
    const float reach=Longest(h.carve.radii);
    const float core=.12f*reach+.37f;
    for(size_t k=0;k<ties.size();){
        auto& t=ties[k];
        const V d=AtRestPoint(t.a,t.point)-h.contact;
        const float distance=Norm(d);
        if(distance<core){
            physics.Disconnect(t.id);
            ties[k]=ties.back();ties.pop_back();
            continue;
        }
        const float w=Clamp01(1.f-(distance-core)/(.44f*reach));
        t.damage+=.7f*(1.f-t.damage)*(h.radial?Exposure(d):w*w);
        ++k;
    }
    until=steps+180;
}

bool Assembly::Connect(const std::vector<Selection>& batch,const Impact& h,const Component* parent){
    // A new bond can only have existed inside the very same uncut parent.
    // Labels are temporary membership flags. Old neighbours, even at zero
    // distance, have already separated and cannot regain cohesion.
    for(const auto& s:batch)labels[s.cell&~fragment]=(s.cell&fragment)?1u:2u;
    const auto before=ties.size();
    const auto reach=Longest(h.carve.radii);
    const V dir=Unit(h.travel,h.normal*-1.f);
    struct Patch {
        U i=0,j=0;
        V centre,normal;
        float area=0,residual=0,quality=0,largest=0;
    };
    using Key=std::tuple<U,U,int,int,int,int>;
    // The key order is part of joint creation. Bulk-release the temporary
    // face map at the end of this hit, retaining its exact traversal order.
    std::pmr::monotonic_buffer_resource staging;
    std::pmr::map<Key,Patch> patches(&staging);
    const auto member=[](U id){return id!=0&&!(id&fragment);};
    auto face=[&](U i,U j){
        const bool ground=j==earth;
        // The failed interface has exhausted its shear/overturn capacity.
        // Actual ground contacts still carry compression in the solver.
        if(ground&&(h.flooded||h.breach))return;
        const U a=owners[i],b=ground?0:owners[j];
        if(!member(a)||a==b||(b&fragment))return;
        if(b&&(!labels[j]||i>j))return;
        if(!b&&(parent||h.breach||!h.stems.empty()))return;      // a stem that broke has nothing left to hang on to
        const U ti=tileOf[i],tj=ground?ti:tileOf[j];
        const auto& first=tiles[ti];const auto& second=tiles[tj];
        const V one=Centre(i),two=ground?V{one.x,one.y-first.pitch.y,one.z}:Centre(j);
        const V half=first.pitch*.5f,other=second.pitch*.5f;
        const V lo=Max(one-half,two-other),hi=Min(one+half,two+other);
        const V overlap=hi-lo;
        const V p=(hi+lo)*.5f;
        // Contact must have area. Touching at only an edge or corner
        // transmits collision forces but is not a mortar bed.
        if(std::min({overlap.x,overlap.y,overlap.z})<-.006f)return;
        V n{};float area=0;
        int axis=0;
        if(overlap.x<std::min(overlap.y,overlap.z)){
            n.x=two.x>one.x?1.f:-1.f;area=overlap.y*overlap.z;axis=1;
        }else if(overlap.y<overlap.z){
            n.y=two.y>one.y?1.f:-1.f;area=overlap.x*overlap.z;axis=2;
        }else{
            n.z=two.z>one.z?1.f:-1.f;area=overlap.x*overlap.y;axis=3;
        }
        if(area<.012f)return;
        const V w=AtRestPoint(i,p);
        const V d=w-h.contact;
        const float axial=Dot(dir,d);
        const float lateral=Norm(d-dir*axial);
        const bool direct=labels[i]==2u||(!ground&&labels[j]==2u);
        // Do not weld a displaced plate back into the advancing hull.
        if(h.squeeze&&direct)return;
        if((direct||ground)&&(finishes[ti].Tree()||finishes[tj].Tree()))return;
        const float exposure=h.settlement?0.f:h.radial?Exposure(d):Clamp01(1.f-Norm(d)/(reach+.3f));
        float remaining=1.f-.36f*exposure;
        if(direct){
            const float diameter=(h.collision?.64f:.322f)*reach+.71f;
            const float z=(axial-.31f*reach)/(.53f*reach+1.f);
            const float edge=h.radial?Clamp01((1.f-exposure)*1.68f):
                Clamp01(std::sqrt(lateral*lateral/(diameter*diameter)+z*z));
            if(Norm(d)<.135f*reach+.4f||edge<.43f)return;
            remaining*=.045f+.41f*edge*edge;
        }
        const float density=std::min(Density(finishes[ti]),Density(finishes[tj]));
        float quality=std::clamp(density/2.42f,.39f,1.2f)*(ti==tj?1.f:.76f);
        if(finishes[ti].stone>1.5f){
            const auto gap=[](float a){return std::abs(a-std::round(a));};
            const float ja=gap(Dot(p,{.034f,.014f,-.021f})),jb=gap(Dot(p,{.009f,-.015f,.027f}));
            quality*=.45f+1.23f*Clamp01(std::min(ja,jb)*6.f);
        }
        // Aggregate adjacent patches of one interface. Retain separate
        // eccentric reactions on opposite sides, including narrow piers.
        auto bin=[](float x){return int(std::floor(x/2.35f));};
        auto& patch=patches[{a,b,axis*(Dot(n,V{1,1,1})>0?1:-1),bin(p.x),bin(p.y),bin(p.z)}];
        patch.area+=area;
        patch.residual+=area*remaining;
        patch.quality+=area*quality;
        patch.centre=patch.centre+p*area;
        patch.normal=n;
        if(area>patch.largest){patch.i=i;patch.j=j;patch.largest=area;}
    };
    for(const auto& s:batch){
        const U i=s.cell&~fragment;
        if(!member(owners[i]))continue;
        const auto& t=tiles[tileOf[i]];
        const U row=t.n.x*t.n.z,l=i-t.base;
        const U x=l%t.n.x,y=l/row,z=(l/t.n.x)%t.n.z;
        if(x)face(i,i-1);
        if(x+1<t.n.x)face(i,i+1);
        if(z)face(i,i-t.n.x);
        if(z+1<t.n.z)face(i,i+t.n.x);
        if(y)face(i,i-row);
        if(y+1<t.n.y)face(i,i+row);
        if(!y&&!parent){
            const V centre=Centre(i);
            const float height=groundSurface.heights.empty()?0.f:groundSurface.Sample(centre.x,centre.z);
            if(std::abs(height-t.lo.y)<.09f)face(i,earth);
        }
        for(auto other:adjacent[i])face(i,other);
    }
    float bonded=0,fixed=0;
    for(const auto& entry:patches){
        const auto& p=entry.second;
        const auto r=1.f/p.area;
        Tie tie{};
        tie.a=p.i;tie.b=p.j;
        tie.point=p.centre*r;tie.normal=p.normal;
        tie.quality=p.quality*r;tie.area=p.area;
        tie.damage=Clamp01(1.f-p.residual*r);
        bonded+=p.area;
        if(BodyOf(p.j)==0)fixed+=p.area;
        ties.push_back(tie);
    }
    for(const auto& s:batch)labels[s.cell&~fragment]=0;
    if(!RepairBindings())return Fail("repair bindings");
    until=steps+180;
    std::printf("[Mortar] edit=%u tick=%u patches=%zu area=%.1f base=%.1f previous=%zu live=%zu\n",
        h.sequence,steps,patches.size(),bonded,fixed,before,ties.size());
    return true;
}

bool Assembly::ResolveJoints(float dt){
    if(ties.empty())return true;
    float fixed=0,area=0,maxT=0,maxS=0,maxP=0,normalForce=0;
    U sliding=0,soft=0;
    const U before=failedTies;
    for(size_t i=0;i<ties.size();){
        auto& j=ties[i];
        const U a=owners[j.a];
        if(!a||a&fragment){DropTie(i,"a tie end was not on a live body, tie dropped");continue;}
        V impulse{};
        if(!physics.Reaction(j.id,impulse)||!Finite(impulse)){DropTie(i,"a tie reaction was unreadable, tie dropped");continue;}
        // Jolt applies +lambda to B and -lambda to A. For n from A to B,
        // positive normal traction therefore means compression.
        const V n=Turn(parts[a].pose.rotation,j.normal);
        const V reaction=impulse*(1.f/(dt*j.area));
        const float normal=Dot(reaction,n);
        const float pressure=std::max(0.f,normal);
        const float tension=std::max(0.f,-normal);
        const float shear=Norm(reaction-n*normal);
        // A brittle bed cannot support repeated excursions past yield
        // indefinitely. Inelastic work reduces tensile cohesion. Friction
        // still resists slip on the compressed part of a damaged joint.
        const float remaining=std::max(.001f,1.f-j.damage);
        const float q=j.quality;
        const float cohesion=490.f*q*remaining;
        const float friction=.61f*pressure;
        const float pull=350.f*q*remaining;
        const float cap=8300.f*q*(.56f+.44f*remaining);
        const float rt=tension/pull,rs=shear/(cohesion+friction),rp=pressure/cap;
        const float peak=std::max({rt,rs,rp});
        if(!std::isfinite(peak)){DropTie(i,"a tie traction was not finite, tie dropped");continue;}
        if(peak>1.f){
            // Softening time is a material parameter in the game. Damage
            // depends on excess traction, not on age or a prescribed fall.
            const float excess=peak-1.f;
            const float rate=dt*(7.f*excess+3.4f*excess*excess);
            j.damage+=rate;
            sliding+=U(shear>cohesion&&shear<=cohesion+friction);
        }
        j.tension=std::max(tension,j.tension);
        j.press=std::max(pressure,j.press);
        j.shear=std::max(shear,j.shear);
        if(j.damage>=1.f){
            if(rp>=rt&&rp>=rs)++crushedJoints;
            else if(rt>rs)++tensionCracks;
            else ++shearCracks;
            if(experimental&&Rand(Hash(j.a+j.id))<std::min(.7f,.06f+.068f*j.area)){
                const U seed=Hash(j.id+steps);
                const V pos=AtRestPoint(j.a,j.point);
                const V vel=parts[a].pose.velocity;
                const auto& f=finishes[tileOf[j.a]];
                const V drift=vel*(3.5f/std::max(12.f,Norm(vel)))+n*(Rand(seed)*3.f-1.5f)+V{0,2.2f,0};
                fines.push_back(DustCloud(pos,std::min(5.2f,1.5f+.8f*std::sqrt(j.area)),drift,seed,f.Timber()?3u:0u));
            }
            physics.Disconnect(j.id);
            ties[i]=ties.back();ties.pop_back();
            ++failedTies;
            continue;
        }
        if(!j.bodyB){
            fixed+=j.area;
            normalForce-=impulse.y/dt;
        }
        maxT=std::max(maxT,tension);maxS=std::max(maxS,shear);maxP=std::max(maxP,pressure);
        area+=j.area;
        soft+=U(j.damage>.25f);
        ++i;
    }
    if((steps<=until&&((steps%12==1)||(failedTies!=before&&steps-lastReport>=3)))||
       (failedTies!=before&&steps-lastReport>=40)){
        std::printf("[Mortar] tick=%u live=%zu damaged=%u totalArea=%.1f base=%.1f up=%.1f peakT=%.1f peakS=%.1f peakP=%.1f friction=%u failures=%u tension=%u shear=%u crush=%u\n",
            steps,ties.size(),soft,area,fixed,normalForce,maxT,maxS,maxP,sliding,failedTies,tensionCracks,shearCracks,crushedJoints);
        lastReport=steps;
    }
    return true;
}
