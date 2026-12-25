// AI_NAV_CROWN_FLOW_LAB. Instrumented basins, one world, the same
// terrain pitch, paving, breakable piers and homes used in Crown City.
namespace Lab {
namespace {
float StepUp(float a,float b,float x){
    const float t=std::clamp((x-a)/(b-a),0.f,1.f);
    return t*t*(3-2*t);
}
#include "CrownMountain.inl"
float Floor(U id,float x,float z,float& paving){
    if(id==12&&Lab::Mountain()){paving=0;return MountainFloor(x,z);}
    const float a=std::abs(x),b=std::abs(z);
    float level=0;
    paving=0;
    if(id==10){
        const float cross=std::abs(a-lane);
        const float ridge=(11.f+9.f*StepUp(19,62,-z))*StepUp(21,33,cross);
        const float head=10.f*StepUp(21,81,-z);
        // The section of the overflow experiments (Kindsvater 1964, Fritz &
        // Hager 1998, Zerihun 2004): both faces 1 : 2, a level crest. The basin
        // below is short, so that the water behind the bank rises to its crest
        // and past it: every state of the flow in one run.
        const float crest=3.f+2.4f*StepUp(12,18,cross);
        const float berm=crest*std::clamp(std::min(z+9,6-z)/6.f,0.f,1.f);
        level=std::max({ridge,head+berm,25.f*(z>0?StepUp(51,78,z):StepUp(105,132,b))});
    }else if(id==11){
        const float cross=std::abs(a-lane);
        const float hill=9.f*StepUp(21,30,cross)*(1-StepUp(9,33,z));
        const float notch=dikeNotch*(1-StepUp(3,6,cross));
        const float bank=(dike-notch)*std::clamp(std::min(z+3+2*dike,2*dike-z)/(2*dike),0.f,1.f);
        level=std::max({hill,bank,12.f*StepUp(-141,-159,z),21.f*std::max(StepUp(111,135,z),z>0?StepUp(105,132,a):0.f)});
    }else if(id==12){
        // Flat ground between low hills; the pool has sloping sides.
        const float px=std::abs(x-elementPool.x),pz=std::abs(z-elementPool.z);
        const float pool=elementDeep*(1-StepUp(15,24,std::max(px,pz)));
        const float yard=std::max(std::abs(x-elementCabin.x),std::abs(z-elementCabin.z)+1.5f);
        level=5.5f*StepUp(24,60,x-elementWood.x)+.7f*StepUp(0,40,x)*std::sin(.11f*x+.06f*z)*StepUp(7,18,yard);
        // A ramp of one in three behind the wall, to walk up to its top.
        level=std::max(level,12.f*StepUp(2,38,z-elementWall.z)*(1-StepUp(36,48,std::abs(x-elementWall.x))));
        level=std::max(level,30.f*StepUp(132,168,std::max(a,b)))+elementGround-pool;
        paving=(1-StepUp(24,30,std::max(px,pz)))*StepUp(17,21,std::max(px,pz));
        paving=std::max(paving,(1-StepUp(39,45,std::abs(x-elementWall.x)))*(1-StepUp(24,30,std::abs(z-elementWall.z+6))));
        paving=std::max(paving,1-StepUp(8,11,yard));
    }else if(id==7){
        // A long escarpment with convex and concave reaches in plan.
        // The left slope climbs over 27 m and the right face over 3 m.
        // Their crests have the same height. No artificial water mask.
        const float run=27.f-24.f*StepUp(-46,9,x);
        const float toe=32.f+2.4f*std::cos(x*.106f)+2.1f*std::sin(x*.062f);
        const float cliff=39.f+2.3f*std::cos(.086f*x)+1.6f*std::sin(.21f*x);
        level=cliff*StepUp(toe,toe+run,z);
        level=std::max(level,44.f*std::max(StepUp(99,129,a),StepUp(108,144,-z)));
        paving=1-StepUp(toe-1,toe+3,z);
    }else if(id==8||id==9){
        // Identical still-water basins to isolate solid entry and magic.
        level=22.f*StepUp(69,72,std::max(a,b));
        paving=1;
    }else if(id==1||id==6){
        // Approach fills the deck. A transverse trough under all three
        // spans receives water on both sides. The pier bases reach bed.
        const float bank=StepUp(51,57,b);
        const float width=id==1?45.f:69.f;
        const float high=27.f*bank*(1-StepUp(width,width+18,a));
        level=high;
        if(id==1){
            level+=bank*StepUp(16,35,a)*StepUp(56,72,b)*(1-StepUp(45,60,a))*13.f;
            level-=4.5f*(1-StepUp(29,51,b))*StepUp(12,24,a)*(1-StepUp(72,108,a));
            level+=StepUp(107,144,a)*18.f+StepUp(118,146,b)*16.f;
        }else{
            // Retain a short reach of flat ground for actual dwellings.
            level+=StepUp(139,185,a)*21+StepUp(142,185,b)*19;
        }
        paving=bank*(1-StepUp(9,15,a));
    }else if(id==2){
        // Thirteen 3 m wet columns. No wall occupies any fluid cell.
        level=14.f*std::max(StepUp(18,21,a),StepUp(126,129,b));
        paving=1-StepUp(18,24,a);
    }else if(id==3){
        // Symmetric tributaries. Only one carries the label.
        const float s=std::max(0.f,-z);
        const float d=std::abs(a-std::min(38.f,.52f*s));
        level=.35f*s+std::min(38.f,.86f*std::max(0.f,d-12));
        level+=StepUp(95,139,s)*23+StepUp(115,153,z)*32;
        level+=2.2f*StepUp(8,19,d)*std::sin(.105f*z+.048f*a);
    }else{
        const float width=id==4?54.f:71.f;
        level=std::max(20.f*StepUp(width,width+15,a),24.f*StepUp(112,138,b));
        level+=StepUp(30,84,-z)*(id==4?6.f:11.f);
        if(id==4)paving=1-StepUp(51,57,a);
        else{
            level+=2.8f*StepUp(21,42,a)*(1-StepUp(45,66,a))*std::cos(.089f*z);
            // Earth abutments tie the masonry into both valley sides.
            // They are ordinary erodible terrain shared by both controls.
            level=std::max(level,15.f*StepUp(11.5f,17.5f,a)*(1-StepUp(5.f,21.f,b)));
        }
    }
    const float reserve=std::max(a,b);
    const float crest=47+4*std::cos(.081f*z)+2*std::sin(.099f*x);
    return level+(crest-level)*StepUp(166,198,reserve);
}
void Staff(Plan& p,V world,float y){
    // A dry-side 1.80 m ruler with 30 cm divisions, attached to a
    // load-bearing footing. No invisible fluid obstacles.
    using namespace Temple;
    auto site=p.SiteAt(Use::Garden,world);
    U post=Block(p,site,{world.x,y-.9f,world.z},.48f,2.70f,.48f,blue,.56f);
    for(int j=0;j<6;++j)
        p.Trim(post,{world.x,y+.15f+.30f*j,world.z},{.51f,.28f,.51f},j%2?blue:limestone);
    p.Trim(post,{world.x,y+1.8f,world.z},{.7f,.056f,.7f},electrum);
}
void Buildings(Plan& p,U id){
    const auto base=Centre(id);
    auto at=[&](float x,float z){return base+V{x,0,z};};
    if(id==1||id==6){
        for(float z:{-36.f,0.f,36.f})Temple::Passage(p,at(0,z)+V{0,-1.5f,0},36,27,24,true,false);
    }
    if(id==4){
        Dwelling(p,at(0,0),18,15,0,2453,true);
        for(int side:{-1,1})for(int k=0;k<3;++k)
            Dwelling(p,at(33.f*side,-15.f+30*k),15,14,side<0?1:3,452u+U(k),false);
    }
    if(id==5){
        // All fragments originate in structural masonry and the soil.
        // Do not seed cosmetic rigid bodies to imitate a successful break.
        auto site=p.SiteAt(Use::Curtain,at(0,0));
        for(int k=-3;k<=3;k++){
            Temple::Block(p,site,at(4.5f*k,0)+V{0,-1,0},4.5f,12.f,3,Temple::limestone,1.f);
            Temple::Block(p,site,at(4.5f*k,0)+V{0,11,0},4.5f,.9f,3.3f,Temple::blue,.88f);
        }
        for(float x:{-12.f,12.f})Dwelling(p,at(x,17),13,13,0,2138,true);
    }
    if(id==6){
        for(int side:{-1,1})for(int i=0;i<4;i++)for(int j=0;j<4;j++){
            const auto home=at(side*(43.f+24*i),-34.5f+23*j);
            Dwelling(p,home,14.f+float(i&1),13,side<0?1:3,1811u+U(i+7*j),i%2==0);
        }
    }
    if(id==12&&Lab::Mountain()){Mountain(p,base);return;}
    if(id==12){
        auto site=p.SiteAt(Use::Curtain,at(elementWall.x,elementWall.z));
        for(int k=-7;k<=7;++k){
            const V foot=at(elementWall.x+4.5f*k,elementWall.z)+V{0,elementGround-1,0};
            Temple::Block(p,site,foot,4.5f,11.f,6.f,Temple::limestone,1.f);
            if(k&1)Temple::Block(p,site,foot+V{0,11.f,2.4f},4.5f,1.4f,1.2f,Temple::blue,.9f);
        }
        for(int k=0;k<34;++k){
            // A grove: spirals of five to seven metres between stems.
            const float r=4.7f*std::sqrt(k+.6f),turn=2.39996323f*k;
            const V foot=at(elementWood.x+r*std::cos(turn),elementWood.z+r*std::sin(turn));
            float unused=0;
            Gardens::Tree(p,foot+V{0,Floor(id,foot.x-base.x,foot.z-base.z,unused),0},7.5f+3.5f*float((k*7)%5)/4.f,611u+U(k),k%6==5);
        }
        float yard=0;
        Timberwork::Cabin(p,at(elementCabin.x,elementCabin.z)+V{0,Floor(id,elementCabin.x,elementCabin.z,yard),0},9,6.4f,5081u);
        Dwelling(p,at(20,30)+V{0,elementGround,0},13,13,3,871u,false);
        Dwelling(p,at(36,44)+V{0,elementGround,0},14,13,0,455u,true);
    }
    if(id==11){
        // Two homes in the way of each breach, for scale and for the load.
        for(float side:{-lane,lane})for(int k:{-1,1})
            Dwelling(p,at(side+13.5f*k,57),13,13,k<0?1:3,977u+U(k+2),false);
    }
    if(id==8){
        // One suspended limestone test block. Release all its real bonds
        // to the world, with no carve, kick, or pre-recorded trajectory.
        const V foot=at(0,0)+V{0,41,0};
        Temple::Block(p,p.SiteAt(Use::Rock,foot),foot,7.2f,6.f,7.2f,Temple::limestone,1.2f);
    }
    for(float sign:{-1.f,1.f})for(int k=-4;k<=4;k++){
        const float x=sign*(id==2?24.f:id==1?84.f:id==4?60.f:id==6?135.f:id==7?144.f:id==11?96.f:id==12?126.f:78.f);
        const float z=30.f*k;
        float paving=0;
        const float y=Floor(id,x,z,paving);
        Staff(p,at(x,z),y);
    }
}
} // namespace
Plan Build(bool swapSoils){
    Plan p;
    auto& t=p.terrain;
    t.lower={-1536,0,-1536};t.pitch=3;t.nx=t.nz=1024;
    t.heights.resize(t.nx*t.nz);p.paving.resize(t.heights.size());
    for(U j=0;j<t.nz;++j)for(U i=0;i<t.nx;++i){
        float x=t.lower.x+i*t.pitch,z=t.lower.z+j*t.pitch;
        U id=(z>=stationPitch?7:z>=0?4:1)+U(x>-.5f*stationPitch)+U(x>.5f*stationPitch);
        if(z>=2*stationPitch&&x<-.5f*stationPitch)id=10;
        else if(z>=2*stationPitch&&x<.5f*stationPitch)id=11;
        else if(z>=2*stationPitch)id=12;
        const V base=Centre(id);
        const float fringe=std::max(std::abs(x-base.x),std::abs(z-base.z));
        float& y=t.heights[i+t.nx*j];
        if(fringe<=.5f*stationPitch)y=Floor(id,x-base.x,z-base.z,p.paving[i+t.nx*j]);
        else{
            const float d=fringe-.5f*stationPitch;
            float ridge=std::sin(x*.016f)*std::cos(z*.012f)+.47f*std::sin(.041f*z+.023f*x);
            y=47+StepUp(46,681,d)*(213+147*ridge);
        }
    }
    const V mid=Centre(10);
    for(float side:{-lane,lane}){
        const bool sand=(side<0)!=swapSoils;
        p.layers.push_back({mid.x+side-bankHalf,mid.z+bankStart,mid.x+side+bankHalf,mid.z+bankEnd,
            4.5f,sand?Phys::Erosion::SoilKind::DrySand:Phys::Erosion::SoilKind::Clay});
    }
    const V low=Centre(11);
    for(float side:{-lane,lane}){
        const bool sand=(side<0)!=swapSoils;
        p.layers.push_back({low.x+side-bankHalf,low.z-3-2*dike,low.x+side+bankHalf,low.z+2*dike+6,
            dike+.5f,sand?Phys::Erosion::SoilKind::DrySand:Phys::Erosion::SoilKind::Clay,true});
    }
    for(U id=1;id<=count;++id)Buildings(p,id);
    std::printf("[Lab] schema=%u basins=%u pitch=%.2f sites=%zu masses=%zu details=%zu\n",
                version,count,t.pitch,p.sites.size(),p.masses.size(),p.detail.size());
    return p;
}
} // namespace Lab
