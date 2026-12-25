// AI_NAV_CROWN_VIADUCT. Bridge piers, spandrels, decks and parapets are
// individual structural solids. The curved stonework stays pinned to them.
namespace Temple {
struct Transit {
    Plan& p;
    V base;
    U site;
    bool alongZ;
    V World(float x,float y,float z) const{
        return base+(alongZ?V{-z,y,x}:V{x,y,z});
    }
    U Solid(float x,float bottom,float z,float w,float h,float d,Material m,float pitch=3.f)const{
        return Block(p,site,World(x,bottom,z),alongZ?d:w,h,alongZ?w:d,m,pitch);
    }
    void Face(U host,float x,float y,float z,float w,float h,float d,Material m,float roll=0)const{
        p.Trim(host,World(x,y,z),{w,h,d},m,{0,alongZ?-.5f*pi:0,roll});
    }
};
#include "CrownGateway.inl"

void Passage(Plan& p,V base,float w,float level,float depth,bool cross=false,bool portal=false){
    Transit r{p,base,p.SiteAt(Use::Span,base),cross};
    const bool south=portal&&!cross&&base.z==Basin::wallZ;
    const bool approach=cross&&!portal&&level==Basin::terrace&&base.z<Basin::wallZ;
    const float beam=portal?6.f:4.6f;
    const float thick=std::min(9.f,w*.128f);
    const float y=level-base.y-beam;
    if(y<5.f)return;
    const float clear=w*.5f-thick;
    const float climb=std::min(y*.67f,.92f*clear);
    for(float s:{-1.f,1.f}){
        const float x=s*(w-thick)*.5f;
        auto leg=r.Solid(x,0,0,thick,y,depth,south?Gateway::gilt:portal?blue:plaster,4.1f);
        for(float f:{-1.f,1.f}){
            float front=f*(depth+.9f)*.5f;
            r.Face(leg,x,y*.5f,front,.84f*thick,y,1.7f,south?Gateway::satin:portal?brass:amber);
            r.Face(leg,x,y*.5f,front+f*.84f,.45f*thick,y,.54f,blue);
            for(float h:{.07f,.73f,.88f})
                r.Face(leg,x,h*y,front,thick,1.4f,2.65f,electrum);
        }
    }
    const auto deck=r.Solid(0,y,0,w,beam,depth,south?Gateway::gilt:portal?blue:limestone,4.5f);
    if(!portal){
        for(int side:{-1,1}){
            r.Face(deck,0,y+beam+.012f,side*depth*.34f,w,.022f,.61f,approach?Gateway::lapis:blue);
            r.Face(deck,0,y+beam+.023f,side*(depth*.34f-.29f),w,.025f,.105f,approach?Gateway::leaf:electrum);
        }
        for(int j=0;j<15;++j)
            r.Face(deck,(j-7)*w/15,y+beam+.008f,0,.055f,.015f,depth*.66f,approach?Gateway::satin:amber);
    }
    const auto arch=[&](float x){return y-.24f-climb*(1.f-std::sqrt(std::max(0.f,1.f-x*x)));};
    constexpr int n=16;
    for(int j=0;j<n;++j){
        float u=2.f*j/n-1.f,v=u+2.f/n;
        float x=(u+v)*.5f*clear,a=arch(u),b=arch(v);
        float h=y-std::max(a,b);
        U stone=h>.42f?r.Solid(x,y-h,0,2*clear/n,h,depth,south?Gateway::gilt:plaster,3.8f):deck;
        float length=std::hypot(2*clear/n,b-a);
        r.Face(stone,x,.5f*(a+b),0,length+.05f,1.67f,depth+.16f,limestone,std::atan2(b-a,2*clear/n));
        for(float side:{-1.f,1.f})
            r.Face(stone,x,.5f*(a+b)-.35f,side*(depth+.36f)*.5f,length+.02f,1.23f,.77f,
                   south?Gateway::leaf:j%4==0?amber:electrum,std::atan2(b-a,2*clear/n));
        if(south)Gateway::Archivolt(r,stone,x,a,b,2*clear/n,depth,j);
    }
    for(float f:{-1.f,1.f}){
        const float edge=depth*f*.5f;
        r.Face(deck,0,y+.81f,edge,w,1.52f,1.42f,south||approach?Gateway::shadow:brass);
        r.Face(deck,0,y+beam-.4f,edge,w,.8f,1.89f,south||approach?Gateway::leaf:electrum);
        auto rail=r.Solid(0,y+beam,edge-f*.5f,w,1.25f,1.f,south||approach?Gateway::satin:plaster);
        if(approach){
            Gateway::LowerRail(r,rail,f,edge,w,y+beam);
            continue;
        }
        if(south&&f<0)continue;
        for(int j=0;j<10;++j)r.Face(rail,w*((j+.5f)/10-.5f),y+beam+1.26f,edge-f*.5f,1.6f,1.4f,1.36f,gold);
        for(float s:{-1.f,1.f}){
            const float x=s*w*.414f;
            r.Face(rail,x,y+beam+2.74f,edge-f*.5f,1.75f,5.26f,1.74f,brass);
            r.Face(rail,x,y+beam+5.28f,edge-f*.5f,1.63f,1.63f,1.63f,sunlit,pi*.25f);
        }
    }
    if(south)Gateway::SunGate(r,deck,y+beam,clear,depth);
}
void Wall(Plan& p,V pos,float length,float height,bool cross=false) {
    Gateway::Curtain(p,pos,length,height,cross);
}
void Watch(Plan& p,V at,float w,float height,int kind) {
    Gateway::Watchtower(p,at,w,height,kind);
}
void Fortifications(Plan& p) {
    using namespace Basin;
    for(float sign:{-1.f,1.f}){
        Wall(p,{sign*332,gate,wallZ},584,51);
        Wall(p,{sign*330,rear,860},596,49);
        // Follow the ridge across the side wards, section by section.
        const auto climb=[&](float x,float lo,float hi,int n){
            for(int i=0;i<n;++i){
                float w=(hi-lo)/n,z=lo+(i+.5f)*w;
                const float y=Shoulder(x,z);
                Wall(p,{x,y,z},w,48+9*Pick(U(i+19)),true);
                if(i%3==1)Watch(p,{x+sign*19,y,z},31,72+38*Pick(U(i+29)),i%2);
            }
        };
        climb(sign*840,-565,591,15);
        climb(sign*675,wallZ+15,-565,4);
        climb(sign*675,591,842,4);
        for(float z:{-565.f,591.f}){
            const float y=Shoulder(sign*755,z);
            Wall(p,{sign*755,y,z},161,50);
            Watch(p,{sign*840,y,z},42,106,1);
        }
        int i=0;
        for(float x:{62.f,181.f,274.f,393.f,526.f,654.f}){
            const float a=Pick(35+33*i+U(sign>0));
            const float w=i==0?54:i==5?53:32+a*12;
            const float h=i==0?88:i==5?109:63+a*31;
            Watch(p,{x*sign,gate,wallZ-w*.41f-6},w,h,i==0?2:(i+1)%2);
            if(i)Watch(p,{x*sign,rear,879},35,73+32*Pick(75*i),i%2);
            ++i;
        }
        Wall(p,{sign*641,gate,wallZ},34,49);
        Wall(p,{sign*641,rear,860},34,48);
    }
    Passage(p,{0,gate,wallZ},80,gate+63,25,false,true);
    Passage(p,{0,rear,860},64,rear+59,18,false,true);
    // The lower bridge runs between two real banks and the upper street
    // crosses east to west above the uphill road. Their ends meet the grade.
    for(int j=0;j<6;++j){
        const float z=-1193.f+j*61.f;
        float y=std::min(-11.f,p.terrain.Sample(0,z)-2);
        Passage(p,{0,y,z},61,terrace,28,true);
    }
    for(int j=-6;j<=6;++j){
        float x=j*78.f;
        float y=std::min({p.terrain.Sample(x-35,-230),p.terrain.Sample(x+35,-230),230.f})-1.f;
        Passage(p,{x,y,-230},78,263,23);
    }
    for(const auto& g:galleries){
        const float span=(g.x1-g.x0)/g.spans;
        for(int i=0;i<g.spans;++i){
            const float x=g.x0+(i+.5f)*span;
            float foot=g.level-30;
            for(float dx:{-.44f,.44f})for(float dz:{-.4f,0.f,.4f})
                foot=std::min(foot,p.terrain.Sample(x+span*dx,g.z+g.width*dz));
            Passage(p,{x,foot-1,g.z},span,g.level,g.width);
        }
        // Crosswise open arches mark the landings. Each pair of jambs
        // bears on the bank and remains independent of the removable deck.
        for(float x:{g.x0-4.5f,g.x1+4.5f})
            Passage(p,{x,g.level-2,g.z},19,g.level+28,5.f,true,true);
    }
    // The sanctuary entrance sits under the fluted skyline. Grand stairs
    // and the last hall share an open approach from below.
    Passage(p,{0,citadel,283},77,citadel+69,24,false,true);
    for(float s:{-1.f,1.f}){
        Watch(p,{s*47,citadel-13,261},23,102,2);
        Wall(p,{s*151,citadel-37,215},192,28);
    }
}
} // namespace Temple
