// AI_NAV_CROWN_SOIL_FLUX. Included inside CrownCity by CrownMatter.cpp.
namespace {
// Loose cover available at one point, not a target amount. Only material
// actually arriving from a neighbouring column may occupy this space.
constexpr float maximumCover=20.f;
constexpr float floorLevel=-195.f;
float ScatterUnit(U key){return float(Fracture::Hash(key)&65535u)*(1.f/65535.f);}
float ClampSoil(float f){return std::clamp(f,0.f,1.f);}
float SoilRamp(float a,float b,float x){
    const float u=ClampSoil((x-a)/(b-a));
    return u*u*(3.f-2.f*u);
}
float Distance2(V d){return d.x*d.x+d.y*d.y+d.z*d.z;}
// AI_NAV_CROWN_SEEPAGE: the clods of soaked soil (CrownSeep.inl).
constexpr U maxLumps=5000;
// Share of soaked soil that stays together in clods for a while: hardly any
// of a sand, some of a clay. The rest is mud.
float Clods(U kind){return kind==0?.002f:kind==2?.010f:.006f;}
float ClodSize(U kind,float u){return kind==0?.12f+.12f*u*u:.17f+.31f*u*u;}
// fracture_skin.hlsl reads the soil, how wet it is, and 14 random bits.
U LumpSeed(U kind,float wet,U random){
    return 0x5a500000u|(kind<<18)|(U(15.f*ClampSoil(wet)+.5f)<<14)|(random&0x3fffu);
}
// Round a material interface toward the solid. A thin cover can be
// fractionally lower than its single-precision rendering sample.
float SolidTop(double y){
    const float rounded=float(y);
    return rounded>y?std::nextafter(rounded,std::numeric_limits<float>::lowest()):rounded;
}
float Faults(V p){
    // Two joint families in world metres, independent of the square grid.
    auto line=[](float f){return std::abs(f-std::round(f));};
    const float a=line(.034f*p.x+.014f*p.y-.021f*p.z);
    const float b=line(.027f*p.z-.015f*p.y+.009f*p.x);
    return ClampSoil(1.f-6.f*std::min(a,b));
}
}

bool Soil::Load(const Fracture::Heightfield& h,const std::vector<Phys::Erosion::Layer>& layers) {
    if(!h.Valid()||h.nx<16||h.nz<16)return false;
    static_cast<Fracture::Heightfield&>(*this)=h;
    original=h.heights;
    using Kind=Phys::Erosion::SoilKind;
    background=Phys::kSpectacle.soil;
    char* overrideName=nullptr;size_t bytes=0;
    if(Crown::TestBuild()&&_dupenv_s(&overrideName,&bytes,"DX12_CROWN_SOIL")==0&&overrideName){
        if(!std::strcmp(overrideName,"sand"))background=Kind::DrySand;
        else if(!std::strcmp(overrideName,"clay"))background=Kind::Clay;
        else if(!std::strcmp(overrideName,"loam"))background=Kind::Loam;
    }
    std::free(overrideName);
    const auto& soil=Phys::Erosion::Get(background);
    std::printf("[Soil] erosion soil=%s hold=%.1f rest=%.1f cohesion=%.1f kPa layers=%zu\n",
                soil.name,soil.holdDeg,soil.restDeg,soil.cohesionKPa,layers.size());
    contact.resize(original.size());support.assign(original.size(),0);
    // queued maps a touched sample to its temporary flux entry. A value
    // is valid only while bit 1 of marks is set for that sample.
    marks.resize(original.size());touched.assign(original.size(),0);delta.resize(original.size());queued.resize(original.size());
    failing.assign(original.size(),0);
    for(U z=0;z<nz;++z)for(U x=0;x<nx;++x){
        const auto id=x+nx*z;
        const float y=original[id];
        const V n=SurfaceNormal(lower.x+x*pitch,lower.z+z*pitch);
        const float top=ClampSoil(1.f-(y-147.f)*.0043f);
        const float thickness=std::max(.22f,(3.6f+top*(11.f+4.f*std::sin(x*.033f+z*.067f)))*
            ClampSoil((n.y-.53f)*2.35f));
        contact[id]=y-thickness;
    }
    strata.clear();banks.clear();
    if(!layers.empty())strata.assign(original.size(),0);
    for(const auto& l:layers){
        if(!(l.thickness>0&&l.x1>=l.x0&&l.z1>=l.z0))return false;
        const int x0=std::max(2,int(std::ceil((l.x0-lower.x)/pitch)));
        const int z0=std::max(2,int(std::ceil((l.z0-lower.z)/pitch)));
        const int x1=std::min(int(nx)-3,int(std::floor((l.x1-lower.x)/pitch)));
        const int z1=std::min(int(nz)-3,int(std::floor((l.z1-lower.z)/pitch)));
        for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x){
            const U i=U(x)+nx*U(z);
            strata[i]=std::uint8_t(U(l.material)+1+(l.breaches?0x80u:0u));
            if(l.breaches)banks.push_back(i);
            contact[i]=original[i]-l.thickness;
        }
    }
    std::sort(banks.begin(),banks.end());
    Restart();
    return true;
}
void Soil::Restart() {
    heights=original;bedrock=contact;intact=original;
    exposed.assign(((nx+3)/4)*((nz+3)/4),0);
    for(auto& volume:slipped)volume=0;
    for(U i=0;i<strata.size();++i)if(strata[i])Expose(i%nx,i/nx);
    std::fill(marks.begin(),marks.end(),std::uint8_t{});
    std::fill(failing.begin(),failing.end(),std::uint8_t{});failingCount=0;
    soilState.changedSupport.clear();
    if(Crown::TestBuild()){soilState.disturbed.assign(original.size(),0);++soilState.revision;}
    std::fill(delta.begin(),delta.end(),0.f);
    active.clear();suspended.clear();resting.clear();drawing.clear();fines.clear();drifted=0;
    perched=landed=launched=0;++bearingRevision;
    waves.clear();pending.clear();affected={};ticks=0;priorFlow=priorRemoved=0;
    report=false;clock=0;removed=deposited=inAir=net=flow=buried=scoured=0;
    lowerVolume=raisedVolume=roundedNet=peakError=0;
    blocks.clear();undercut.assign(banks.size(),0.f);breached=0;
    for(auto& volume:slid)volume=0;
    Seepage(false);
    unsupported={};dirty={0,0,nx,nz};
}
void Soil::Foundation(Fracture::Box b,bool masonry){
    auto at=[&](float p,float base,U size){return U(std::clamp(int(std::floor((p-base)/pitch)),0,int(size-1)));};
    const U x0=at(b.lo.x,lower.x,nx),z0=at(b.lo.z,lower.z,nz);
    const U x1=std::min(nx-1,at(b.hi.x,lower.x,nx)+1),z1=std::min(nz-1,at(b.hi.z,lower.z,nz)+1);
    // Roots and rock need bearing checks but may be covered by moving soil.
    for(U z=z0;z<=z1;++z)for(U x=x0;x<=x1;++x)support[z*nx+x]|=masonry?3u:1u;
}
Soil::V Soil::SurfaceNormal(float x,float z) const {
    const float d=.28f*pitch;
    V n{Sample(x-d,z)-Sample(x+d,z),d*2,Sample(x,z-d)-Sample(x,z+d)};
    return n*(1.f/std::sqrt(Distance2(n)));
}
void Soil::Wake(U id) {
    if(marks[id])return;
    marks[id]=1;
    active.push_back(id);
}
void Soil::Change(U id,double value) {
    if(value==0.)return;
    const float before=heights[id];
    // Keep the sub-ULP remainder across transfers and parcel landings.
    // Jolt, drawing and the support test all see the same rounded height.
    const double old=double(before)+delta[id],next=old+value;
    const float after=float(next);
    heights[id]=after;
    delta[id]=float(next-after);
    const double area=double(pitch)*pitch,committed=double(after)+delta[id],start=original[id];
    net+=(committed-old)*area;
    // Measure the *resulting* relief independently of how many times a
    // location has been dug, transported through, or filled in again.
    lowerVolume+=(std::max(0.,start-committed)-std::max(0.,start-old))*area;
    raisedVolume+=(std::max(0.,committed-start)-std::max(0.,old-start))*area;
    roundedNet+=(double(after)-before)*area;
    const U x=id%nx,z=id/nx;
    // A settled slide has lost its cohesion even when its surface has
    // returned to the old level. Keep that history separate from motion.
    if(!soilState.disturbed.empty()){
        const bool broken=!soilState.disturbed[id]&&(failing[id]||std::abs(after-original[id])>=.02f);
        if(broken){soilState.disturbed[id]=1;++soilState.revision;dirty.Touch(x,z);}
        if(support[id]&&(broken||after!=before))soilState.changedSupport.push_back(id);
    }
    // Disturbing virgin ground opens the unprotected soil to future floods.
    if(std::abs(after-original[id])>=.02f)Expose(x,z);
    if(after!=before){dirty.Touch(x,z);affected.Touch(x,z);}
    if(support[id]&&after!=before)unsupported.Touch(x,z);
    // Disturb, Deposit and Relax all keep two guard rows at the map edge.
    // A lowered diagonal neighbour can release an otherwise stable bank.
    Wake(id);
    Wake(id+1);Wake(id-1);Wake(id-nx);Wake(id+nx);
    Wake(id-nx-1);Wake(id-nx+1);Wake(id+nx-1);Wake(id+nx+1);
}
// AI_NAV_CROWN_SOIL_LANES. Change for one of many cells (CrownGround.h, Tally).
void Soil::Alter(U id,double value,Tally& t){
    if(value==0.)return;
    const float before=heights[id];
    const double old=double(before)+delta[id],next=old+value;
    const float after=float(next);
    heights[id]=after;
    delta[id]=float(next-after);
    const double committed=double(after)+delta[id],start=original[id];
    t.net+=committed-old;
    t.lower+=std::max(0.,start-committed)-std::max(0.,start-old);
    t.raised+=std::max(0.,committed-start)-std::max(0.,old-start);
    t.rounded+=double(after)-before;
    const U x=id%nx,z=id/nx;
    if(!soilState.disturbed.empty()){
        const bool broken=!soilState.disturbed[id]&&(failing[id]||std::abs(after-original[id])>=.02f);
        if(broken){soilState.disturbed[id]=1;++t.revised;t.dirty.Touch(x,z);}
        if(support[id]&&(broken||after!=before))t.support.push_back(id);
    }
    if(std::abs(after-original[id])>=.02f){
        auto& word=exposed[x/4+(z/4)*((nx+3)/4)];
        const auto bit=std::uint16_t(1u<<((x&3)+4*(z&3)));
        auto& shared=reinterpret_cast<std::atomic<std::uint16_t>&>(word);
        if(!(shared.load(std::memory_order_relaxed)&bit))shared.fetch_or(bit,std::memory_order_relaxed);
    }
    if(after!=before){t.dirty.Touch(x,z);t.affected.Touch(x,z);if(support[id])t.unsupported.Touch(x,z);}
    for(const U k:{id,id+1,id-1,id-nx,id+nx,id-nx-1,id-nx+1,id+nx-1,id+nx+1})Touch(k,t);
}
template<class F>void Soil::Blocks(size_t n,F&& each){
    const size_t count=(n+kBlock-1)/kBlock;
    if(tallies.size()<count)tallies.resize(count);
    Phys::Parallel(count,1,[&](size_t,size_t first,size_t last){
        for(size_t k=first;k<last;++k){
            Tally& t=tallies[k];
            auto support=std::move(t.support),special=std::move(t.special);
            support.clear();special.clear();
            t={};t.support=std::move(support);t.special=std::move(special);
            for(size_t i=k*kBlock,e=std::min(n,i+kBlock);i<e;++i)each(i,t);
        }
    });
    for(size_t k=0;k<count;++k)Join(tallies[k]);
}
void Soil::Join(Tally& t){
    const double area=double(pitch)*pitch;
    net+=t.net*area;lowerVolume+=t.lower*area;raisedVolume+=t.raised*area;roundedNet+=t.rounded*area;
    flow+=t.flow*area;removed+=t.removed*area;deposited+=t.deposited*area;
    for(U k=0;k<Phys::Erosion::kSoilKinds;++k)slipped[k]+=t.slipped[k]*area;
    soilState.revision+=t.revised;
    const auto join=[](Rect& a,const Rect& b){
        if(b.Empty())return;
        a.x0=std::min(a.x0,b.x0);a.x1=std::max(a.x1,b.x1);a.z0=std::min(a.z0,b.z0);a.z1=std::max(a.z1,b.z1);
    };
    join(dirty,t.dirty);join(affected,t.affected);join(unsupported,t.unsupported);join(wide,t.woken);
    soilState.changedSupport.insert(soilState.changedSupport.end(),t.support.begin(),t.support.end());
}
// The cells that lanes have touched, in the order of the map, which is also
// the order of memory. Clears the marks it reads.
void Soil::Gather(Rect r,std::vector<U>& out){
    out.clear();
    if(r.Empty())return;
    const size_t rows=r.z1-r.z0;
    found.resize(std::max(found.size(),Phys::LanesFor(rows,16)));
    for(auto& f:found)f.clear();
    Phys::Parallel(rows,16,[&](size_t lane,size_t first,size_t last){
        auto& own=found[lane];
        for(size_t row=first;row<last;++row){
            unsigned char* line=touched.data()+(r.z0+row)*nx;
            for(U x=r.x0;x<r.x1;){
                std::uint64_t eight=1;
                if(x+8<=r.x1){std::memcpy(&eight,line+x,8);if(!eight){x+=8;continue;}}
                const U e=std::min(x+8,r.x1);
                for(;x<e;++x)if(line[x]){line[x]=0;own.push_back(U((r.z0+row)*nx+x));}
            }
        }
    });
    for(const auto& f:found)out.insert(out.end(),f.begin(),f.end());
}
void Soil::Disturb(const Fracture::Impact& h,Fracture::PressureField pressure) {
    const V origin=h.contact;
    const float reach=pressure.reach;
    if(!pressure.samples||!h.radial||!(reach>0.f))return;
    // A later pressure front can lift loose material from a surviving roof.
    for(size_t i=0;i<resting.size();){
        const auto& item=resting[i];
        if(pressure.Sample(item.p-origin)<.035f){++i;continue;}
        const double volume=item.height*pitch*pitch;
        perched-=volume;inAir+=volume;
        suspended.push_back(item);
        resting[i]=resting.back();resting.pop_back();
    }
    for(auto& item:suspended){
        V d=item.p-origin;
        const float pulse=pressure.Sample(d);
        if(pulse>0)item.v=item.v+d*(pulse*29.f/std::max(1.f,std::sqrt(Distance2(d))*(.64f+item.diameter)));
    }
    // Borrow the pressure field only here. No debit and no change of
    // contact until the first fixed step actually finds receiving room.
    const auto edge=[&](float p,float base,U n){return std::clamp(int(std::floor((p-base)/pitch)),3,int(n)-4);};
    const int x0=edge(origin.x-reach,lower.x,nx),x1=edge(origin.x+reach,lower.x,nx);
    const int z0=edge(origin.z-reach,lower.z,nz),z1=edge(origin.z+reach,lower.z,nz);
    const int stride=x1-x0+3;
    struct Force {float depth=0,pulse=0,stone=0,shoulder=0;};
    std::vector<Force> field(size_t(stride)*(z1-z0+3));
    auto index=[&](int x,int z){return x-x0+1+(z-z0+1)*stride;};
    float radius=0;
    double cutMoment=0,cutVolume=0,priorCut=0,priorFill=0,blocked=0,capacity=0;
    // The actual exposed and deposited layers carry the impact history.
    // No counter tied to shot order, and no second force behind a shield.
    const float floorContact=1.f-SoilRamp(.6f,.18f*reach+1.f,origin.y-lower.y-floorLevel);
    for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x){
        const U i=x+z*nx;
        const V p{lower.x+x*pitch,heights[i]+lower.y,lower.z+z*pitch};
        const V offset=p-origin;
        const float pulse=pressure.Sample(offset);
        if(pulse<.005f)continue;
        const float level=heights[i];
        priorCut+=std::max(0.f,original[i]-level);
        priorFill+=std::max(0.f,level-original[i]);
        const float soil=std::max(0.f,level-bedrock[i]);
        const float loose=SoilRamp(.05f,1.8f,level-intact[i]);
        const float wear=SoilRamp(.35f,std::min(8.f,.1f*reach+1.f),original[i]-intact[i]);
        const float free=1.f-std::min(1.f,soil/6.f);
        // Intact rock resists the initial cut. Exposed fracture planes and
        // mobile cover need less work on the next passage of the front.
        const float yield=.098f+.034f*ScatterUnit(i*317)+free*.055f-.073f*wear-.026f*loose;
        const float joint=Faults(p);
        const float available=std::max(0.f,level-floorLevel);
        const float shoulder=floorContact*SoilRamp(.05f,.16f*reach+.06f,available);
        const float demand=reach*.335f*std::max(0.f,pulse-std::max(.024f,yield));
        const float compression=ClampSoil((pulse-.235f+.13f*joint+.205f*wear)*1.8f);
        const float rockYield=.31f+.41f*joint+wear*(.50f-.25f*joint);
        const float stone=std::max(0.f,demand-soil)*rockYield*compression;
        const float request=std::min(demand,soil)+stone;
        // At the lower limit, redirect some of the clipped work laterally
        // onto exposed shoulders, still inside the same sampled field.
        blocked+=std::max(0.f,request-available);
        const float amount=std::min(available,request);
        const float margin=std::min(available-amount,shoulder*reach*.092f*std::sqrt(pulse));
        if(amount+margin<.026f)continue;
        field[index(x,z)]={amount,pulse,0.f,margin};
        capacity+=margin;
    }
    const float share=capacity>0?float(std::min(1.,blocked/capacity)):0.f;
    for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x){
        auto& f=field[index(x,z)];
        const float amount=f.depth+share*f.shoulder;
        if(amount<.026f){f={};continue;}
        const U i=x+z*nx;
        f.depth=amount;
        f.stone=std::max(0.f,amount-std::max(0.f,heights[i]-bedrock[i]));
        const float dx=lower.x+x*pitch-origin.x,dz=lower.z+z*pitch-origin.z;
        const float r2=dx*dx+dz*dz;
        cutMoment+=double(amount)*r2;
        cutVolume+=amount;
        radius=std::max(radius,std::sqrt(r2)+.5f*pitch);
    }
    if(radius==0)return;
    Wave w;
    w.sequence=h.sequence;w.origin=origin;w.reach=reach;
    w.steps=U(std::ceil(std::clamp(.28f+reach*.0078f,.34f,1.33f)*30.f));
    w.lanes=reach<8*pitch?1u:std::min(32u,U(reach/pitch*.72f));
    // Set the displaced bank by the second moment of the actual cut.
    // For a conical depression <r²> = 3 R²/10. A weak, distant pressure
    // sample must not spread a shallow film over the entire district.
    const float effective=float(std::sqrt((10./3.)*cutMoment/cutVolume));
    const float baseSpan=std::max(2.6f*pitch,std::min(reach,std::max(.92f*radius,1.08f*effective)));
    // An existing lip has limited receiving space. Carry mobile earth
    // across it into a broader apron instead of refilling the same hole.
    const float used=float((priorCut+.55*priorFill)/(cutVolume+priorCut+.55*priorFill));
    const float span=baseSpan*(1.f+.62f*used);
    w.span=span;
    w.width=std::clamp(3.f*pitch/span,.38f+.13f*used,.76f);
    const float extent=(1.f+w.width)*1.14f*span;
    const int a=edge(origin.x-extent,lower.x,nx),b=edge(origin.x+extent,lower.x,nx);
    const int d=edge(origin.z-extent,lower.z,nz),e=edge(origin.z+extent,lower.z,nz);
    const float gx=std::clamp((origin.x-lower.x)/pitch,0.f,float(nx-1));
    const float gz=std::clamp((origin.z-lower.z)/pitch,0.f,float(nz-1));
    const float baseY=original[U(gx+.5f)+nx*U(gz+.5f)];
    const float lift=std::min(maximumCover,.32f+.16f*span);
    std::printf("[Soil] exposure=%u prior=%.1f bank=%.1f blocked=%.1f transport=%.3f height=%.2f\n",
        h.sequence,priorCut*pitch*pitch,priorFill*pitch*pitch,blocked*pitch*pitch,used,origin.y);
    // All receivers see the same authored relief. Bound the rise along
    // their paths once, retaining individual ray tests at unresolved ridges.
    const Phys::SoilRelief::Paths paths(original.data(),int(nx),gx,gz,a,d,b,e);
    const float clearRise=.08f*span+pitch,blockedRise=.20f*span+pitch;
    static const auto clearance=[]{
        std::array<float,11> table{};
        for(unsigned i=0;i<table.size();++i)table[i]=SoilRamp(0.f,3.1f,std::sqrt(float(i)));
        return table;
    }();
    w.cells.reserve(size_t(b-a+1)*(e-d+1));
    for(int z=d;z<=e;++z)for(int x=a;x<=b;++x){
        const U i=x+z*nx;
        const float dx=lower.x+x*pitch-origin.x,dz=lower.z+z*pitch-origin.z;
        const float radial=std::sqrt(dx*dx+dz*dz)/span;
        if(radial>=1.14f*(1.f+w.width))continue;
        const float angle=std::atan2(dz,dx);
        // The crest advances more readily down the local relief. Smooth
        // changes in joint direction avoid both grid steps and radial seams.
        const float grade=std::clamp((baseY-original[i])/(pitch+.21f*span),-1.f,1.f);
        const float seam=.037f*std::sin(5.f*angle+origin.x*.041f)+
                         .024f*std::sin(9.f*angle+origin.z*.063f);
        const float r=radial/(1.f+SoilRamp(.18f,.64f,radial)*(.071f*grade+seam));
        if(r>=1.f+w.width)continue;
        Column c;
        c.id=i;c.start=heights[i];c.r=r;
        // Compact binomial filter, clipped to the local pressure budget.
        // A shadowed cell can never be excavated by a neighbour's sample.
        if(x>=x0&&x<=x1&&z>=z0&&z<=z1){
            const int j=index(x,z);
            const auto f=field[j];
            if(f.depth>0){
                const auto row=[&](int k){return field[k-1].depth+2*field[k].depth+field[k+1].depth;};
                const float average=(row(j-stride)+2*row(j)+row(j+stride))*(1.f/16.f);
                c.depth=std::min(f.depth,.24f*f.depth+.76f*average);
                c.pulse=f.pulse;c.stone=std::max(0.f,f.stone+c.depth-f.depth);
            }
        }
        const float climb=paths.Climb(x,z,clearRise,blockedRise);
        const float path=1.f-SoilRamp(clearRise,blockedRise,climb);
        const float slope=std::max(std::abs(original[i+1]-original[i-1]),
                                   std::abs(original[i+nx]-original[i-nx]))/(2*pitch);
        // A road is a surface finish, not a vertical obstacle. Material
        // can cross and bury it. Reserve clearance only at masonry bases.
        const float clear=clearance[Phys::SoilRelief::FootingDistance2(support.data()+i,int(nx))];
        const float edgeFade=SoilRamp(2.f,6.f,float(std::min({x,z,int(nx)-x-1,int(nz)-z-1})));
        const float lip=.78f+.11f*std::sin(3.f*angle+dz*.041f)
            +.08f*std::sin(7.f*angle+dx*.07f)+.03f*std::sin(dz*.125f+angle*11.f);
        c.room=(.12f+(lift-.12f)*clear*lip)*path*(1.f-SoilRamp(.38f,.94f,slope))*edgeFade*
            (1.f-SoilRamp(1.04f,1.f+w.width,r));
        if(c.depth==0&&c.room<.001f)continue;
        // Continuous angular weights avoid a seam between discharge lanes.
        const float lane=(angle*.159154943f+.5f)*w.lanes;
        c.lane=U(lane)%w.lanes;c.blend=lane-std::floor(lane);
        w.cells.push_back(c);
    }
    std::printf("[Soil] start=%u t=%.3f reach=%.2f steps=%u footprint=%zu span=%.2f width=%.2f\n",
                w.sequence,ticks/30.,reach,w.steps,w.cells.size(),w.span,w.span*w.width);
    report=true;
    waves.push_back(std::move(w));
}
void Soil::Eject(Wave& w,Column& c){
    const U i=c.id,seed=Fracture::Hash(i+101u*w.sequence);
    const float pulse=c.pulse,reach=w.reach;
    c.pulse=0; // one inclusion trial per exposed sample and impact
    const float amount=std::min({c.depth,float(Level(i)-c.start+c.depth),float(Level(i)-floorLevel)});
    // A volume share, not a lottery for one tiny lump. Allocate from the
    // same removable column as the travelling bank and debit only material
    // actually launched. The pressure field already includes occlusion.
    if(!soilState.disturbed.empty()){
        if(amount<.026f||!(pulse>0))return;
        const float strength=ClampSoil(pulse);
        const double area=double(pitch)*pitch;
        const float rock=ClampSoil(c.stone/std::max(.001f,c.depth));
        // The surface breaks into irregular jets. Leave coherent gaps
        // between them so the crater and travelling bank remain readable.
        const U gx=(i%nx)/3,gz=(i/nx)/3;
        const float jet=ScatterUnit(gx+7919u*gz+101u*w.sequence);
        if(ScatterUnit(seed+97)>.27f+.52f*jet)return;
        const float fraction=(.021f+.116f*std::sqrt(strength))*(.68f+.66f*ScatterUnit(seed+19));
        double stock=double(amount)*area*fraction;
        const V p{lower.x+(i%nx)*pitch,heights[i]+lower.y,lower.z+(i/nx)*pitch};
        const V d=p-w.origin;
        const float outward=d.x*d.x+d.z*d.z<.0625f?6.2831853f*ScatterUnit(seed):std::atan2(d.z,d.x);
        const float scale=std::sqrt(Fracture::standardGravity*reach)*(.45f+.69f*std::sqrt(strength));
        const U packets=std::clamp(U(std::ceil(stock/7.3)),1u,6u);
        double sent=0;
        for(U k=0;k<packets&&suspended.size()+resting.size()<Fracture::maxGrains;++k){
            const U key=Fracture::Hash(seed+0x9e3779b9u*(k+1));
            const double volume=std::min({stock,16.,stock/double(packets-k)*(k+1==packets?1.:.45+.98*ScatterUnit(key))});
            if(volume<.00001)break;
            const float size=std::cbrt(float(volume));
            const bool rocky=ScatterUnit(key+9)<rock;
            const V spin{ScatterUnit(key+3)-.5f,ScatterUnit(key+4)-.5f,ScatterUnit(key+5)-.5f};
            const float azimuth=outward+1.16f*spin.x;
            const float angle=.30f+1.04f*ScatterUnit(key+6);
            const float speed=scale*(.61f+.74f*ScatterUnit(key+7))*(rocky?.86f:1.f)/(1.f+.078f*size);
            const float across=std::cos(angle)*speed;
            const V launch{std::cos(azimuth)*across,std::sin(angle)*speed,std::sin(azimuth)*across};
            const V at=p+V{spin.z*.75f*pitch,.28f*size+.12f,spin.x*.75f*pitch};
            if(size<(rocky?.21f:Fracture::looseSoilSift)){
                fines.push_back({at,size,launch,(key&0x3fffffffu)|(rocky?0x40000000u:0x80000000u)});
                drifted+=volume;w.dust+=volume;++w.powder;
            }else{
                inAir+=volume;launched+=volume;w.free+=volume;++w.packets;
                w.largest=std::max(w.largest,size);w.rock+=U(rocky);
                suspended.push_back({at,launch,spin,volume/area,0,size,(key&0x7fffffffu)|(rocky?0x80000000u:0u)});
            }
            // One locally attached plume for a sample of the breaking lip.
            if(k==0&&ScatterUnit(key+13)<.25f+.24f*strength){
                const float radius=1.75f+1.45f*size+1.65f*strength;
                fines.push_back(Fracture::DustCloud(at,radius,launch*.37f+V{0,1.4f,0},key,rocky?1u:2u));
            }
            sent+=volume;stock-=volume;
        }
        if(sent<=0)return;
        Change(i,-sent/area);
        c.taken+=sent/area;removed+=sent;w.excavated+=sent;
        const float cut=SolidTop(Level(i));
        bedrock[i]=std::min(bedrock[i],cut);intact[i]=std::min(intact[i],cut);
        w.depth=std::max(w.depth,c.start-heights[i]);
        return;
    }
    const float chance=std::min(.81f,(.13f+.33f*pulse)*ClampSoil(amount/.75f)+1.65f*pitch/reach);
    if(amount<.026f||suspended.size()>=Fracture::maxGrains||ScatterUnit(seed+31)>=chance)return;
    const bool rocky=c.stone>0&&ScatterUnit(seed+10)<c.stone/c.depth;
    const double area=double(pitch)*pitch;
    const float fraction=ScatterUnit(seed+13);
    const float size=std::min(std::cbrt(float(.34*amount*area)),
        (rocky?.34f:.16f)+(rocky?.56f:.47f)*fraction*fraction);
    const double height=double(size)*size*size/area;
    const V p{lower.x+(i%nx)*pitch,heights[i]+lower.y,lower.z+(i/nx)*pitch};
    const V offset=p-w.origin;
    const float arc=offset.x*offset.x+offset.z*offset.z<.0625f?6.2831853f*ScatterUnit(seed):
        std::atan2(offset.z,offset.x)+.57f*(ScatterUnit(seed+1)-.5f);
    const float tilt=.38f+.73f*ScatterUnit(seed+2);
    const float speed=std::sqrt(Fracture::standardGravity*reach)*(.48f+.72f*std::sqrt(pulse))*
        (.68f+.55f*ScatterUnit(seed+3))/(.90f+.26f*size)*(rocky?.79f:1.f);
    const float radial=std::cos(tilt)*speed;
    const V launch{std::cos(arc)*radial,std::sin(tilt)*speed,std::sin(arc)*radial};
    const V rotation{ScatterUnit(seed+4)-.5f,ScatterUnit(seed+5)-.5f,ScatterUnit(seed+6)-.5f};
    const V at=p+rotation*(.41f*pitch);
    Change(i,-height);
    c.taken+=height;removed+=height*area;w.excavated+=height*area;
    const float cut=SolidTop(Level(i));
    bedrock[i]=std::min(bedrock[i],cut);intact[i]=std::min(intact[i],cut);
    if(rocky?Fracture::IsPowder(size*size*size,size*2.30f):size<=Fracture::looseSoilSift){
        fines.push_back({at,size,launch,(seed&0x3fffffffu)|(rocky?0x40000000u:0x80000000u)});
        drifted+=height*area;w.dust+=height*area;++w.powder;
    }else {
        inAir+=height*area;w.free+=height*area;++w.packets;
        w.largest=std::max(w.largest,size);w.rock+=U(rocky);
        suspended.push_back({at,launch,rotation,height,0,size,(seed&0x7fffffffu)|(rocky?0x80000000u:0u)});
    }
}
void Soil::Push(Wave& w){
    const double area=double(pitch)*pitch;
    const float t=float(++w.age)/w.steps;
    const float front=t*(1.68f-.68f*t);
    const float width=w.width;
    // Each column participates in two neighbouring angular lanes. First
    // gather offers from the actual current surface and available space
    // ahead of the front. No future earthwork is reserved or pre-spent.
    double give[32]{},take[32]{};
    // What a column offers depends on that column alone.
    for(auto& c:w.cells)if(c.r<front&&c.pulse>0)Eject(w,c);
    Phys::Parallel(w.cells.size(),2048,[&](size_t,size_t a,size_t b){
    for(size_t n=a;n<b;++n){
        auto& c=w.cells[n];
        c.request=0;
        const U i=c.id;
        if(c.r<front){
            if(c.depth==0&&c.moving==0)continue;
            const double level=Level(i);
            // Another hit or a slip may already have taken this cover.
            // Relay only cover still present above the initial sample.
            c.moving=std::min(c.moving,std::max(0.,level-c.start));
            const double forward=c.moving*SoilRamp(0.f,.43f*width,front-c.r);
            const double released=c.depth*SoilRamp(0.f,.53f,t-.49f*c.r);
            const double fresh=std::clamp(released-c.taken,0.,3.*c.depth/w.steps);
            const double stock=std::max(0.,level-std::max(double(floorLevel),double(c.start)-c.depth));
            c.request=-std::min(stock,forward+fresh);
        }else if(c.r<front+width&&c.room>0){
            // A finite-width moving apron integrates over area. Limit
            // cumulative lift against the original site, even on repeat.
            const double head=std::clamp(double(original[i])+c.room-Level(i),0.,double(c.room));
            const double u=(c.r-front)/width;
            // Bias deposition toward the moving bank. The longer outer
            // tail dies smoothly without a hard ring at the runout limit.
            c.request=head*(256./27.)*u*(1.-u)*(1.-u)*(1.-u);
        }
        if(std::abs(c.request)<1.e-6)c.request=0;
    }
    });
    for(const auto& c:w.cells){
        if(c.request==0)continue;
        auto* sums=c.request<0?give:take;
        const U next=(c.lane+1)%w.lanes;
        const double right=std::abs(c.request)*c.blend;
        sums[c.lane]+=std::abs(c.request)-right;
        sums[next]+=right;
    }
    for(U k=0;k<w.lanes;++k){
        const double q=std::min(give[k],take[k]);
        give[k]=give[k]>0?q/give[k]:0;
        take[k]=take[k]>0?q/take[k]:0;
    }
    // Debit and credit the same lane volume. The new cover is already
    // real ground: gravity, another impact, and contact all see it.
    wide={};
    Blocks(w.cells.size(),[&](size_t n,Tally& t){
        auto& c=w.cells[n];
        if(c.request==0)return;
        const U i=c.id,next=(c.lane+1)%w.lanes;
        const auto* ratio=c.request<0?give:take;
        const double q=c.request*(ratio[c.lane]+(ratio[next]-ratio[c.lane])*c.blend);
        if(q==0)return;
        Alter(i,q,t);
        if(q>0){
            c.moving+=q*(1.-SoilRamp(.625f,1.02f,c.r));
            t.deposited+=q;
        }else {
            const double relay=std::min(-q,c.moving);
            const double fresh=-q-relay;
            c.moving-=relay;c.taken+=fresh;
            // Transit through the apron is lateral flow, not additional
            // excavation. Reverse the matching temporary deposit.
            t.deposited-=relay;t.flow+=relay;t.relayed+=relay;
            t.removed+=fresh;t.excavated+=fresh;
            const float cut=SolidTop(Level(i));
            bedrock[i]=std::min(bedrock[i],cut);intact[i]=std::min(intact[i],cut);
            t.depth=std::max(t.depth,c.start-heights[i]);
        }
    });
    for(size_t k=0;k<(w.cells.size()+kBlock-1)/kBlock;++k){
        w.relayed+=tallies[k].relayed*area;w.excavated+=tallies[k].excavated*area;w.depth=std::max(w.depth,tallies[k].depth);
    }
    Gather(wide,woken);
    for(U i:woken)Wake(i);
    if(w.age==1||w.age%6==0||w.age==w.steps){
        // Independently measure the current above-grade soil, not the
        // target of the forcing function. Repeated cuts include prior cover.
        double cover=0,moment=0,crest=0;
        for(const auto& column:w.cells){
            const U id=column.id;
            const double height=Level(id)-original[id];
            if(height<=0)continue;
            const float dx=lower.x+(id%nx)*pitch-w.origin.x,dz=lower.z+(id/nx)*pitch-w.origin.z;
            cover+=height;moment+=height*std::sqrt(dx*dx+dz*dz);
            crest=std::max(crest,height);
        }
        std::printf("[Soil] push=%u t=%.3f progress=%u/%u front=%.3f dug=%.3f relay=%.3f cut=%.3f fill=%.3f air=%.3f error=%.8f meanRadius=%.2f crest=%.2f\n",
            w.sequence,ticks/30.,w.age,w.steps,front,w.excavated,w.relayed,lowerVolume,raisedVolume,inAir,net+inAir+perched+drifted-buried,
            cover>0?moment/cover:0.,crest);
    }
    if(w.age==w.steps){
        std::printf("[Soil] hit=%u excavated=%.2f m3 depth=%.2f packets=%u rock=%u airborne=%.3f bulk=%.3f free=%.3f maxLength=%.3f cut=%.3f fill=%.3f dust=%u exported=%.4f error=%.7f\n",
            w.sequence,w.excavated,w.depth,w.packets,w.rock,inAir,w.excavated-w.dust-w.free,w.free,
            w.largest,lowerVolume,raisedVolume,w.powder,drifted,raisedVolume+inAir+perched+drifted-lowerVolume-buried);
    }
}
void Soil::Bury(const Fracture::Burial& b){
    // Deposit samples one grid step apart over the footprint, each with an
    // equal share; Deposit spreads each over its B-spline stencil.
    const int nxs=std::max(1,int(std::ceil(2.f*b.halfX/pitch))),nzs=std::max(1,int(std::ceil(2.f*b.halfZ/pitch)));
    const double share=double(b.volume)/(double(nxs)*nzs*pitch*pitch);
    for(int j=0;j<nzs;++j)for(int i=0;i<nxs;++i)
        Deposit({b.centre.x-b.halfX+(i+.5f)*2.f*b.halfX/nxs,0,b.centre.z-b.halfZ+(j+.5f)*2.f*b.halfZ/nzs},share);
    buried+=b.volume;
}
void Soil::Deposit(V p,double height) {
    const float x=std::clamp((p.x-lower.x)/pitch,3.f,float(nx-4));
    const float z=std::clamp((p.z-lower.z)/pitch,3.f,float(nz-4));
    const U cx=std::min(U(x),nx-5),cz=std::min(U(z),nz-5);
    // Only individual airborne parcels land here. A tensor product of
    // cubic B-splines has a continuous footprint across grid boundaries.
    auto weights=[](double t){
        const double a=1.-t;
        return std::array<double,4>{a*a*a/6.,(4.-6.*t*t+3.*t*t*t)/6.,
            (4.-6.*a*a+3.*a*a*a)/6.,t*t*t/6.};
    };
    const auto wx=weights(x-cx),wz=weights(z-cz);
    double left=height;
    for(U j=0;j<4;++j)for(U i=0;i<4;++i){
        const double amount=i==3&&j==3?left:std::min(left,height*wx[i]*wz[j]);
        Change(cx-1+i+(cz-1+j)*nx,amount);
        left-=amount;
    }
    deposited+=height*pitch*pitch;
}
// Controlled cut and fill in metres. Remove only the exposed soil within
// the cut. Spoil goes to the same conservative stencil as falling grains.
double Soil::Excavate(Fracture::Box cut,V spoilOffset){
    const int x0=std::max(2,int(std::ceil((cut.lo.x-lower.x)/pitch)));
    const int z0=std::max(2,int(std::ceil((cut.lo.z-lower.z)/pitch)));
    const int x1=std::min(int(nx)-3,int(std::floor((cut.hi.x-lower.x)/pitch)));
    const int z1=std::min(int(nz)-3,int(std::floor((cut.hi.z-lower.z)/pitch)));
    double total=0;
    for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x){
        const U i=U(x)+U(z)*nx;
        const double y=Level(i);
        if(y+lower.y>cut.hi.y)continue;
        const double base=std::max({double(cut.lo.y-lower.y),double(bedrock[i]),double(floorLevel)});
        if(base>=y)continue;
        intact[i]=std::min(intact[i],SolidTop(base));
        Change(i,base-y);
        Deposit(V{lower.x+x*pitch,0,lower.z+z*pitch}+spoilOffset,y-base);
        total+=(y-base)*pitch*pitch;
    }
    removed+=total;
    return total;
}
bool Soil::Refill(const std::vector<float>& was,V at,float reach,float metres){
    if(was.size()!=heights.size())return true;
    const int x0=std::max(2,int((at.x-reach-lower.x)/pitch)),x1=std::min(int(nx)-3,int((at.x+reach-lower.x)/pitch)+1);
    const int z0=std::max(2,int((at.z-reach-lower.z)/pitch)),z1=std::min(int(nz)-3,int((at.z+reach-lower.z)/pitch)+1);
    bool level=true;
    for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x){
        const U i=U(x)+U(z)*nx;
        const float dx=lower.x+x*pitch-at.x,dz=lower.z+z*pitch-at.z,open=was[i]-heights[i];
        if(dx*dx+dz*dz>reach*reach||open<.03f)continue;
        Change(i,std::min(open,metres));dirty.Touch(U(x),U(z));
        level&=open<=metres;
    }
    return level;
}
// AI_NAV_PHYSICS_FOOTING_SCOUR. Remove and relay one *bulk* volume.
// Suspended fines in the SWE solver have a separate finite reservoir.
// Deduplicate shared corners, and refuse a transfer without an actual
// wet receiving bed downstream or beside the obstruction.
void Soil::Scour(std::vector<Phys::WaterLoad::Sweep>& taps,const Phys::WaterLoad::Grid& water,float dt){
    if(!(dt>0)||!water.words)return;
    if(!banks.empty())Breach(water,dt);
    // Exposed beds don't need an adjacent building. Walk only the overlap
    // with the current readback, skipping 16 cells per unbroken block.
    const U stride=(nx+3)/4;
    const U endX=std::min(stride,water.x0+water.cols),endZ=std::min((nz+3)/4,water.z0+water.rows);
    for(U bz=water.z0;bz<endZ;++bz)for(U bx=water.x0;bx<endX;++bx){
        U mask=exposed[bx+bz*stride];
        if(!mask)continue;
        const auto* words=water.words+16*((bx-water.x0)+(bz-water.z0)*water.cols);
        for(U k=0;mask;++k,mask>>=1)if((mask&1u)&&words[k]){
            const U i=bx*4+(k&3)+nx*(bz*4+k/4);
            if(support[i])continue; // only the wetted footing can supply this tap
            const auto q=Phys::WaterLoad::Decode(words[k]);
            if(q.depth>0&&(q.u||q.w))taps.push_back({i,q.u,q.w,q.depth});
        }
    }
    if(taps.empty())return;
    // Keep transfers simultaneous. One packet can cross only one edge per
    // hydraulic tick regardless of traversal order or downstream direction.
    pending.clear();
    auto speed2=[](const auto& a){return a.u*a.u+a.w*a.w;};
    Phys::ParallelSort(taps.begin(),taps.end(),[&](const auto& a,const auto& b){
        if(a.source!=b.source)return a.source<b.source;
        if(speed2(a)!=speed2(b))return speed2(a)>speed2(b);
        if(a.depth!=b.depth)return a.depth>b.depth;
        return a.u==b.u?a.w>b.w:a.u>b.u;
    });
    U prev=~0u;
    for(const auto& tap:taps){
        const U i=tap.source;
        if(prev==i||i>=heights.size())continue;
        prev=i;
        const int x=i%nx,z=i/nx;
        if(x<2||z<2||x+2>=int(nx)||z+2>=int(nz))continue;
        const double y=Level(i),available=y-bedrock[i];
        if(available<=.0001||Load(i)>.02f)continue;
        const float seal=i<paving.size()&&std::abs(y-original[i])<.08?paving[i]:0.f;
        const float v2=speed2(tap);
        const float rate=Phys::WaterLoad::Scour(v2,tap.depth,seal,dt,MaterialAt(i),Standing(i));
        if(rate<.0001f)continue;
        const float inv=1.f/std::sqrt(v2);
        float best=0;U receiver=i;
        // A maximum reach of just over one cell per axis. No tunnelling
        // through an entire foundation and no sediment sent to a dry roof.
        for(int dz=-1;dz<=1;++dz)for(int dx=-1;dx<=1;++dx){
            const int a=x+dx,b=z+dz;
            if(a<2||b<2||a+2>=int(nx)||b+2>=int(nz))continue;
            const U j=U(a)+U(b)*nx;
            if(j==i||support[j]||Level(j)>y+.45||Level(j)>=original[j]+1.1)continue;
            if((marks[j]&2u)&&Level(j)+pending[queued[j]].received>=original[j]+1.0999)continue;
            const float along=inv*(tap.u*dx+tap.w*dz)*(dx&&dz?.70710678f:1.f);
            if(along<-.03f||water.At(a,b).depth<.04f)continue;
            const float score=.25f+along+.17f*float(std::clamp(y-Level(j),-1.,1.));
            if(score>best){best=score;receiver=j;}
        }
        if(receiver==i)continue;
        const double room=original[receiver]+1.1-Level(receiver)-Transfer(receiver).received;
        const double amount=std::min({double(rate),available,room});
        if(amount<=.0001)continue;
        Transfer(receiver).received+=amount;
        Transfer(i).sent=amount;
        const double volume=amount*pitch*pitch;
        removed+=volume;deposited+=volume;scoured+=volume;
    }
    for(const auto& f:pending)marks[f.cell]&=std::uint8_t(~2u);
    for(const auto& f:pending){
        const U i=f.cell;
        if(f.sent>0){
            intact[i]=std::max(bedrock[i],std::min(intact[i],SolidTop(Level(i)-f.sent)));
            Wake(i);
        }
        Change(i,f.received-f.sent);
    }
}
// AI_NAV_PHYSICS_BREACH. An overtopped clay bank goes in five stages (Visser
// 1998, Zhu 2006): the wet slope steepens from its toe, the step retreats
// upstream, the crest drops, then the breach widens. In every one of them the
// water undercuts a standing face and the block above falls all at once, which
// is why measured widths grow in steps. One 3 m sample is one block here.
void Soil::Breach(const Phys::WaterLoad::Grid& water,float dt){
    constexpr double least=1.2; // lower faces are bed load, see Scour
    static const int side[4][2]={{1,0},{-1,0},{0,1},{0,-1}};
    for(size_t n=0;n<banks.size();++n){
        const U i=banks[n];
        const auto law=Phys::WaterLoad::Bank(MaterialAt(i));
        if(!(law.plunge>0)||undercut[n]<0)continue;
        const int x=int(i%nx),z=int(i/nx);
        const double y=Level(i);
        if(y-bedrock[i]<.3||Load(i)>.02f)continue;
        const auto over=water.At(x,z);
        float best=0;U toe=i;V way{};
        for(const auto& s:side){
            const U j=U(x+s[0])+U(z+s[1])*nx;
            const double face=y-Level(j);
            if(face<least)continue;
            const auto foot=water.At(x+s[0],z+s[1]);
            const float q=over.depth*std::max(0.f,over.u*s[0]+over.w*s[1]);
            const float drop=float(face)+over.depth+(over.u*over.u+over.w*over.w)/19.62f-foot.depth;
            const float run=foot.depth>.3f?foot.u*foot.u+foot.w*foot.w:0.f;
            const float rate=Phys::WaterLoad::Undercut(law,q,drop,run);
            if(rate<=best)continue;
            best=rate;toe=j;
            const float speed=std::sqrt(run);
            way=speed>1.f?V{foot.u/speed,0,foot.w/speed}:V{float(s[0]),0,float(s[1])};
        }
        if(toe==i)continue;
        undercut[n]+=best*dt/pitch;
        // No two blocks of a real bank are the same size.
        const U seed=Fracture::Hash(i+7919*U(breached));
        if(undercut[n]<.65f+.7f*ScatterUnit(seed))continue;
        const double floor=std::max({Level(toe),double(bedrock[i]),double(floorLevel)});
        const double fall=y-floor;
        undercut[n]=0;
        if(fall<.3)continue;
        // It goes to pieces as it falls (Topple).
        breached+=fall*pitch*pitch;slid[U(MaterialAt(i))]+=fall*pitch*pitch;
        if(!seep.cells.empty()){
            // A soaked bank slides into the current and goes with it.
            Launch(i,floor,way,.1f+.25f*ScatterUnit(seed+3),1.6f);
            report=true;
            continue;
        }
        blocks.push_back({i,floor,0,way});
        undercut[n]=-1; // falling
        report=true;
    }
}
void Soil::Topple(float step){
    for(size_t k=0;k<blocks.size();){
        auto& b=blocks[k];
        const double y=Level(b.cell);
        if(b.wait>0){
            // It cracks through and settles a little before it goes.
            b.wait-=step;
            const double sag=std::min(.35*double(step),y-b.floor);
            if(sag>0){
                intact[b.cell]=std::max(bedrock[b.cell],std::min(intact[b.cell],SolidTop(y-sag)));
                Change(b.cell,-sag);removed+=sag*pitch*pitch;Mud(b.cell,sag*pitch*pitch);
            }
            ++k;continue;
        }
        b.speed=std::min(b.most,b.speed+b.pull*Fracture::standardGravity*step);
        const double drop=std::min(double(b.speed)*step,std::max(0.,y-b.floor));
        Sink(b,drop);
        if(y-drop-b.floor<.02){
            Sink(b,Level(b.cell)-b.floor);
            b.rest+=b.store;inAir-=b.rest;launched-=b.rest;
            Mud(b.cell,b.rest,true);
            const auto at=std::lower_bound(banks.begin(),banks.end(),b.cell);
            if(at!=banks.end()&&*at==b.cell)undercut[size_t(at-banks.begin())]=0;
            blocks[k]=blocks.back();blocks.pop_back();
        }else ++k;
    }
}
void Soil::Relax(const Phys::WaterLoad::Grid& water){
    // Each donor is evaluated once against the same pre-step surface.
    U breakBudget=64;
    // Incoming soil is loose, and cannot be spent until the next step.
    const int row=int(nx);
    const int neighbor[]={-1,1,-row,row,-row-1,-row+1,row-1,row+1};
    auto inside=[&](U i){
        const U x=i%nx,z=i/nx;
        return x>=2&&z>=2&&x+2<nx&&z+2<nz;
    };
    // A cell receives from at most eight donors. Bounding each donor to
    // pitch/8 keeps the simultaneous update downhill in potential energy.
    const double cap=std::min(.32,.125*pitch);
    // Separate static onset from sliding friction. Do not wake an entire
    // talus fan for a millimetre-scale remnant from a parcel landing.
    constexpr double layerTolerance=.008;
    const double slipTolerance=std::clamp(.038*pitch,.038,.16);
    // AI_NAV_PHYSICS_EROSION (P1-2): dual thresholds (Physics/PhysicsErosion.h).
    // Intact ground at rest holds at the static angle plus cohesion; loose
    // cover, and intact ground already failing, runs to the dynamic angle.
    // Each intact donor uses the material beneath the mobile cover.
    // Lanes weigh the donors, each on its own (AI_NAV_PHYSICS_PARALLEL); what
    // leaves them is entered below in the plain order, so that no sum changes.
    auto weigh=[&](U i,Slope& s){
        s.last=-1;s.still=false;s.amount=s.mobile=0;
        if(!inside(i))return;
        const U x=i%nx,z=i/nx;
        const bool border=x==2||z==2||x+3==nx||z+3==nz;
        if(Load(i)>.02f){s.still=true;return;} // it moves by itself (Surge)
        const double y=Level(i),cover=y-intact[i];
        const bool fill=cover>=layerTolerance;
        // AI_NAV_CROWN_SEEPAGE. Soaked soil that has let go moves as mud, and
        // so does what it has laid over the ground beside the bank.
        const int soaked=seep.cells.empty()?-1:seep.Find(i);
        const bool mud=soaked>=0?seep.cells[size_t(soaked)].flows:fill&&!mire.empty()&&mire[i];
        const double available=std::min(y-floorLevel,fill&&!mud?cover:y-bedrock[i]);
        if(available<layerTolerance){s.still=true;return;}
        const auto kind=mud&&soaked<0?Phys::Erosion::SoilKind(mire[i]-1):MaterialAt(i);
        // Surface abrasion alone does not remould an entire cohesive bank.
        const bool natural=strata.empty()||!strata[i];
        const bool running=fill||failing[i]||(natural&&!soilState.disturbed.empty()&&soilState.disturbed[i]);
        // Per metre of horizontal distance; the original drop still holds.
        double allowed=Phys::Erosion::AllowedDrop(kind,running,float(available),1.f);
        // The walls of a breach in clay stand until they are undercut.
        if(!fill&&Standing(i))
            allowed=std::max(allowed,double(Phys::Erosion::StandingFace(Phys::Erosion::Get(kind)))/pitch);
        if(mud)allowed=Phys::Granular::Repose(kind,soaked<0?Phys::Granular::State{1,1,0}:
            seep.cells[size_t(soaked)].Now(float(y)-seep.cells[size_t(soaked)].base));
        double (&excess)[8]=s.excess;
        double sum=0,largest=0;
        std::fill(excess,excess+8,0.);
        int last=-1;
        for(int k=0;k<8;++k){
            const auto j=i+neighbor[k];
            if(border&&!inside(j))continue;
            const double length=pitch*(k<4?1.:1.4142135623730951);
            // Preserve the original mountain gradient even under a thin
            // cover. The new differential still slides into an undercut.
            const double originalDrop=double(original[i])-original[j];
            const double limit=mud?allowed*length:std::max(allowed*length,originalDrop);
            const double target=Level(j),slide=y-target-limit;
            if(slide<slipTolerance)continue;
            // Each of the eight potential donors can spend an eighth
            // of the headroom. Use a small gap between start and stop.
            const double room=original[j]+((support[j]&2u)?.12:maximumCover)-target;
            if(room<layerTolerance)continue;
            excess[k]=std::min(slide+.66*slipTolerance,1.25*room);sum+=excess[k];
            largest=std::max(largest,excess[k]);
            last=k;
        }
        if(last<0){s.still=true;return;}
        s.last=last;s.y=y;s.sum=sum;s.largest=largest;s.kind=kind;
        s.mud=mud;s.fill=fill;s.natural=natural;
        // A single edge takes at most .1 * 1.25 of the receiver's room.
        s.amount=s.mobile=std::min({available,cap,.152*largest,.1*sum})*(mud?Phys::Granular::Of(kind).pace:1.f);
    };
    slopes.resize(active.size());
    // marks: 1 on the list, 4 lets go of something (slopes[queued]).
    Blocks(active.size(),[&](size_t n,Tally& t){
        const U i=active[n];
        Slope& s=slopes[n];
        weigh(i,s);
        queued[i]=U(n);
        marks[i]=s.last<0?1:5;
        if(s.last<0){if(s.still&&failing[i])t.special.push_back(U(n));return;}
        t.flow+=s.amount;
        if(!s.natural&&!s.fill)t.slipped[U(s.kind)]+=s.amount;
        if(s.mud||(!s.fill&&!failing[i]&&!soilState.disturbed.empty()))t.special.push_back(U(n));
    });
    // The few that do more than slide: a face that lets go or comes to rest,
    // mud. One after another; the clods of a step are rationed, so begin
    // somewhere else every time.
    specials.clear();
    for(size_t k=0;k<(active.size()+kBlock-1)/kBlock;++k)
        specials.insert(specials.end(),tallies[k].special.begin(),tallies[k].special.end());
    const size_t turn=specials.empty()?0:Fracture::Hash(ticks)%specials.size();
    for(size_t each=0;each<specials.size();++each){
        const U n=specials[(each+turn)%specials.size()],i=active[n];
        Slope& s=slopes[n];
        if(s.still&&failing[i]){failing[i]=0;--failingCount;}
        if(s.last<0)continue;
        const U x=i%nx,z=i/nx;
        const auto kind=s.kind;
        const bool mud=s.mud,fill=s.fill,natural=s.natural;
        const double (&excess)[8]=s.excess;
        const double y=s.y,sum=s.sum,largest=s.largest,amount=s.amount;
        const int last=s.last;
        (void)natural;
        const bool onset=!mud&&!fill&&!failing[i]&&!soilState.disturbed.empty();
        if(onset){failing[i]=1;++failingCount;}
        double mobile=amount;
        // Only a newly unsupported dry lip can release a coherent clod.
        // Debit the travelling fraction from the very same downhill flux.
        // Small particles stay in the bed load. The dust is optical only.
        if(onset&&breakBudget&&amount>.035&&water.At(x,z).depth<.04f&&!Soaked(i)){ // wet soil makes no dust
            int steepest=0;
            for(int k=1;k<=last;++k)if(excess[k]>excess[steepest])steepest=k;
            const U j=i+neighbor[steepest];
            const float run=pitch*(steepest<4?1.f:1.41421356f);
            const float height=float(y-Level(j));
            const V dir{(int(j%nx)-int(x))*pitch/run,0,(int(j/nx)-int(z))*pitch/run};
            const U seed=Fracture::Hash(Phys::Water::Bed::SampleCell(i,x,samplePeriod)+101*ticks);
            const V side{dir.z,0,-dir.x};
            const V lip=V{lower.x+x*pitch,lower.y+float(y),lower.z+z*pitch};
            const float speed=.43f*std::sqrt(2.f*Fracture::standardGravity*height);
            if(water.At(j%nx,j/nx).depth<.04f){
                --breakBudget;
                const auto& mat=Phys::Erosion::Get(kind);
                const float cohesion=std::min(1.f,mat.cohesionKPa/10.f);
                // Intact soil binds irregular lumps. With zero cohesion,
                // all physical volume remains in the sliding sand.
                const double area=double(pitch)*pitch;
                double budget=amount*.30*cohesion*area;
                const U pieces=1+seed%3;
                for(U k=0;k<pieces&&budget>0&&suspended.size()+resting.size()<Fracture::maxGrains;++k){
                    const U key=Fracture::Hash(seed+k*0x9e3779b9u);
                    const double volume=k+1==pieces?budget:budget*(.17+.48*ScatterUnit(key+7));
                    const float size=std::cbrt(float(volume));
                    if(size<Fracture::looseSoilSift)continue;
                    const V start=lip+side*((ScatterUnit(key+4)-.5f)*pitch*.77f)+
                        dir*((.18f+.23f*ScatterUnit(key+5))*run);
                    const V velocity=(dir*(.60f+.50f*ScatterUnit(key+2))+side*(.45f*(ScatterUnit(key+3)-.5f))+
                                      V{0,-.13f-.52f*ScatterUnit(key),0})*speed;
                    const V spin=side*(.61f+.68f*ScatterUnit(key+8))+V{0,ScatterUnit(key+9)-.5f,0};
                    const U id=Fracture::Hash(Fracture::Hash(i+101*ticks)+k*0x9e3779b9u);
                    suspended.push_back({start,velocity,spin,volume/area,0,size,id&0x7fffffffu,2});
                    budget-=volume;mobile-=volume/area;inAir+=volume;launched+=volume;removed+=volume;
                }
                const float radius=std::min(2.85f,(.78f+.32f*height)*(.66f+.84f*ScatterUnit(seed+2)));
                const V edge=lip+dir*(.33f*run)+side*(pitch*.61f*(ScatterUnit(seed+5)-.5f));
                fines.push_back(Fracture::DustCloud(edge,radius,dir*(.37f*speed)+V{0,.44f,0},seed,2));
            }
        }
        if(mud){
            float wayX=0,wayZ=0;
            for(int k=0;k<=last;++k)if(excess[k]>0){
                const U j=i+neighbor[k];
                const float w=float(excess[k]/sum)/(k<4?1.f:1.41421356f);
                wayX+=w*float(int(j%nx)-int(x));wayZ+=w*float(int(j/nx)-int(z));
                if(seep.Find(j)<0)mire[j]=std::uint8_t(U(kind)+1);
            }
            // The layer that moves is some 0.7 m thick.
            const float far=std::min(.14f,float(amount)*pitch/.7f),stir=std::min(.06f,3.f*float(amount));
            Smear(i,far*wayX,far*wayZ,stir);
            for(int k=0;k<=last;++k)if(excess[k]>.25*largest)Smear(i+neighbor[k],.6f*far*wayX,.6f*far*wayZ,.7f*stir);
            const U a=x-soakX,b=z-soakZ;
            if(a<Phys::Seepage::kWindow&&b<Phys::Seepage::kWindow&&lumps.size()<maxLumps){
                // The few clods in it, first seen as the mud around them sinks.
                auto& store=due[a+b*Phys::Seepage::kWindow];
                const double area=double(pitch)*pitch;
                store+=float(amount*area)*Clods(U(kind));
                const U key=Fracture::Hash(i*31u+ticks*7919u);
                const float size=ClodSize(U(kind),ScatterUnit(i*13u+ticks/90u));
                const double full=double(size)*size*size;
                if(store>full&&full<.6*mobile*area){
                    store-=float(full);
                    const float px=lower.x+(float(x)+ScatterUnit(key+1)-.5f)*pitch,pz=lower.z+(float(z)+ScatterUnit(key+2)-.5f)*pitch;
                    const V v=V{wayX,0,wayZ}*(.6f+.8f*ScatterUnit(key+3));
                    lumps.push_back({{px,Sample(px,pz)-.55f*size,pz},v,{ScatterUnit(key+4)*6.f-3.f,ScatterUnit(key+5)*6.f-3.f,ScatterUnit(key+6)*6.f-3.f},
                                     size,size,0,0,LumpSeed(U(kind),1.f,key>>9),ScatterUnit(key+7)<.12f,false,true});
                    mobile-=full/area;inAir+=full;launched+=full;removed+=full;
                }
            }
        }
        s.mobile=mobile;
    }
    // What each neighbour gets, exactly the whole; and who is concerned.
    wide={};
    Blocks(active.size(),[&](size_t n,Tally& t){
        Slope& s=slopes[n];
        if(s.last<0)return;
        const U i=active[n];
        Touch(i,t);
        double left=s.mobile;
        for(int k=0;k<8;++k){
            if(!(s.excess[k]>0)){s.excess[k]=0;continue;}
            const double portion=k==s.last?left:s.mobile*(s.excess[k]/s.sum);
            s.excess[k]=portion;left-=portion;
            Touch(i+neighbor[k],t);
        }
    });
    Gather(wide,cells);
    // Every cell adds up what its neighbours let go towards it.
    wide={};
    Blocks(cells.size(),[&](size_t n,Tally& t){
        const U i=cells[n];
        double received=0;
        for(int k=0;k<8;++k){
            const U from=i-neighbor[k];
            if(marks[from]&4u)received+=slopes[queued[from]].excess[k];
        }
        const double sent=marks[i]&4u?slopes[queued[i]].amount:0;
        if(sent>0){
            // A deposit can cover a freshly exposed face in the same
            // step. Only the outgoing part lowers the bonded interface.
            const double y=Level(i);
            if(sent>y-intact[i])intact[i]=std::max(bedrock[i],SolidTop(y-sent));
            Touch(i,t); // A through-flowing cell can have zero net change.
        }
        Alter(i,received-sent,t);
    });
    Phys::Parallel(active.size(),8192,[&](size_t,size_t a,size_t b){for(size_t k=a;k<b;++k)marks[active[k]]=0;});
    Gather(wide,active);
    Phys::Parallel(active.size(),8192,[&](size_t,size_t a,size_t b){for(size_t k=a;k<b;++k)marks[active[k]]=1;});
}
void Soil::Report(){
    double up=0,down=0;
    for(U z=affected.z0;z<affected.z1;++z)for(U x=affected.x0;x<affected.x1;++x){
        const U i=x+z*nx;
        const double rise=Level(i)-original[i];
        up=std::max(up,rise);down=std::min(down,rise);
    }
    std::printf("[Soil] t=%.3f active=%zu waves=%zu packets=%zu moved=%.4f dug=%.4f maxRise=%.4f maxDrop=%.4f cut=%.4f fill=%.4f air=%.4f dust=%.4f imbalance=%.8f peak=%.8f rounded=%.6f\n",
        ticks/30.,active.size(),waves.size(),suspended.size(),flow-priorFlow,removed-priorRemoved,up,down,
        lowerVolume,raisedVolume,inAir,drifted,raisedVolume+inAir+perched+drifted-lowerVolume-buried,peakError,roundedNet+inAir+perched+drifted-buried);
    if(launched>0)std::printf("[SoilFlight] launched=%.4f settled=%.4f airborne=%.4f supported=%.4f flightError=%.8f\n",
        launched,landed,inAir,perched,launched-landed-inAir-perched);
    priorFlow=flow;priorRemoved=removed;
}
void Soil::CheckResting(const Matter& world){
    for(size_t i=0;i<resting.size();){
        const auto& b=resting[i];
        const float r=.28f*b.diameter;
        if(world.Obstructed(b.p-V{0,r+.06f,0})){++i;continue;}
        const double volume=b.height*pitch*pitch;
        perched-=volume;inAir+=volume;
        suspended.push_back(b);
        resting[i]=resting.back();resting.pop_back();
    }
}
void Soil::Advance(float dt,const Matter& world,const Phys::WaterLoad::Grid& water) {
    const bool soaking=!seep.cells.empty()&&water.words;
    if(!soaking&&!HasMotion())return;
    clock+=dt;
    constexpr float step=1.f/30.f;
    while(clock>=step&&(soaking||HasMotion())){
        clock-=step;
        ++ticks;
        for(auto& w:waves)Push(w);
        waves.erase(std::remove_if(waves.begin(),waves.end(),[](const Wave& w){return w.age>=w.steps;}),waves.end());
        // Every parcel flies on its own, in lanes, against the ground as the step
        // found it. What it does to the ground follows, one after another.
        flights.resize(suspended.size());
        const bool ballistic=!soilState.disturbed.empty();
        Phys::Parallel(suspended.size(),128,[&](size_t,size_t first,size_t last){
        for(size_t i=first;i<last;++i){
            auto& b=suspended[i];auto& f=flights[i];
            const V old=b.p;
            f.old=old;
            b.p=b.p+b.v*step;b.p.y-=.5f*Fracture::standardGravity*step*step;
            b.age+=step;b.v.y-=Fracture::standardGravity*step;
            // Coarse granular drag, with smaller parcels losing speed first.
            if(!(b.seed&0x80000000u))b.v=b.v*(1.f-step*.126f/std::max(.6f,b.diameter));
            // Turn back at the guarded seam before landing. No outward
            // trajectory is collapsed onto a line of edge vertices.
            auto reflect=[&](float& p,float& speed,float base,U n){
                const float lo=base+3*pitch,hi=base+(n-4)*pitch;
                if(p<lo){p=lo+(lo-p);speed=.42f*std::abs(speed);}
                if(p>hi){p=hi-(p-hi);speed=-.42f*std::abs(speed);}
            };
            reflect(b.p.x,b.v.x,lower.x,nx);
            reflect(b.p.z,b.v.z,lower.z,nz);
            f.hit={};
            if(ballistic){
                // Sweep the actual flight segment against the surviving
                // solids, even if the centre passes right through a wall.
                const V travel=b.p-old;
                const float dist=std::sqrt(Distance2(travel));
                const float radius=.28f*b.diameter;
                f.hit=world.Trace(old,travel*(1.f/std::max(.00001f,dist)),dist,
                    V{radius,radius,radius},b.v.y<=0,false);
            }
            f.inside=!f.hit.Found()&&world.Obstructed(b.p);
        }
        });
        for(size_t i=0;i<suspended.size();){
            auto& b=suspended[i];
            const Flight f=flights[i];
            const V old=f.old;
            bool groundHit=false;
            if(ballistic){
                const auto& hit=f.hit;
                const float radius=.28f*b.diameter;
                if(hit.Found()){
                    const float normal=b.v.x*hit.normal.x+b.v.y*hit.normal.y+b.v.z*hit.normal.z;
                    const V offset=hit.normal*.014f;
                    b.p=hit.point+offset;
                    if(normal<-4.f&&ScatterUnit(b.seed+ticks)<.22f){
                        const V jet=hit.normal*std::min(6.f,-.19f*normal);
                        fines.push_back(Fracture::DustCloud(b.p,.6f+1.04f*b.diameter,jet+V{0,.66f,0},b.seed+ticks,(b.seed>>31)?1u:2u));
                    }
                    groundHit=hit.surface;
                    if(groundHit&&b.hops&&normal<-.85f){
                        // A low bounce with friction, carrying most of the
                        // remaining motion along the local slope.
                        b.v=(b.v-hit.normal*normal)*.69f-hit.normal*(normal*.16f);
                        b.p=b.p+hit.normal*(.06f*b.diameter);
                        --b.hops;
                        if(Distance2(b.v)>.55f){++i;continue;}
                    }
                    if(!groundHit){
                        b.v=(b.v-hit.normal*normal)*.58f-hit.normal*(std::min(0.f,normal)*.22f);
                        if(hit.normal.y>.9f&&Distance2(b.v)<2.25f&&
                           world.Obstructed(b.p-V{0,radius+.06f,0})){
                            // A flat structural top is not the ground below.
                            b.v={};
                            resting.push_back(b);
                            perched+=b.height*pitch*pitch;
                            inAir-=b.height*pitch*pitch;
                            suspended[i]=suspended.back();suspended.pop_back();
                flights[i]=flights.back();flights.pop_back();
                            continue;
                        }
                    }
                }else if(f.inside){
                    // Can start inside the expanded sweep when another
                    // sample is excavated directly next to a wall.
                    b.p.x=old.x;b.p.z=old.z;b.v.x*=-.18f;b.v.z*=-.18f;
                    b.v.y=std::min(-.2f,b.v.y);
                }
            }else if(f.inside){
                b.p.x=old.x;b.p.z=old.z;b.v.x*=-.095f;b.v.z*=-.095f;
                b.v.y=std::min(b.v.y,-.2f);
            }
            if(groundHit||(b.p.y<=Sample(b.p.x,b.p.z)+b.diameter*.22f&&b.v.y<=0)){
                landed+=b.height*pitch*pitch;
                Deposit(b.p,b.height);
                inAir-=b.height*pitch*pitch;
                suspended[i]=suspended.back();suspended.pop_back();
                flights[i]=flights.back();flights.pop_back();
            }else ++i;
        }
        if(soaking)Soak(step,water);
        for(const auto& c:seep.cells)if(c.flows)Wake(c.id);
        if(!blocks.empty())Topple(step);
        Tumble(step,world,water);
        if(!active.empty())Relax(water);
        if(!surge.parcels.empty()||!laden.empty())Surge(step,water);
        if(soaking)Show(step);
        const double away=inAir+perched+drifted;
        // Buried rubble (AI_NAV_CROWN_RUIN_WRITEBACK) enters the ground from outside.
        peakError=std::max({peakError,std::fabs(net+away-buried),std::fabs(raisedVolume+away-lowerVolume-buried),
                            std::fabs(removed+buried-deposited-away)});
        if(ticks%30==0||(!soaking&&!HasMotion()))Report();
    }
    drawing.clear();
    for(const auto& b:suspended){
        V p=b.p+b.v*clock;
        p.y-=.5f*Fracture::standardGravity*clock*clock;
        const V r=b.rotation*(3.5f+clock+b.age*(5.8f/std::max(.65f,b.diameter)));
        drawing.push_back({p,b.diameter,r,b.seed});
    }
    for(const auto& b:resting){
        const V r=b.rotation*(3.5f+b.age*(5.8f/std::max(.65f,b.diameter)));
        drawing.push_back({b.p,b.diameter,r,b.seed});
    }
    DrawLumps();
    if(!skin.empty())std::memcpy(&skin[6],&clock,4); // it moves on between two steps
    if(!HasMotion()&&report){
        std::printf("[Soil] rest excavated=%.3f deposited=%.3f airborne=%.5f net=%.5f transport=%.2f cut=%.3f fill=%.3f exported=%.5f maxError=%.8f rounded=%.6f\n",
            removed,deposited,inAir,net,flow,lowerVolume,raisedVolume,drifted,peakError,roundedNet);
        report=false;clock=0;
    }
}
bool Soil::Publish(Fracture::Device& d) {
    d.Sediment(drawing);
    if(dirty.Empty())return true;
    if(!d.Terrain(*this,dirty.x0,dirty.z0,dirty.x1,dirty.z1,&soilState))return false;
    if(!soilState.changedSupport.empty())++bearingRevision;
    soilState.changedSupport.clear();
    dirty={};return true;
}
