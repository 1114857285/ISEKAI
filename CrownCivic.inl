// AI_NAV_CROWN_CIVIC. Stackable wings, lamp courts and council chambers.
// Units are metres. load paths meet at the same caps that carry the skyline.
namespace Civic {
using namespace Temple;
constexpr Material ink{{.027f,.049f,.077f},.13f,.34f,0,1.74f};
constexpr Material violet{{.168f,.063f,.136f},.33f,.32f,0,2.34f};
constexpr Material alabaster{{1.f,.772f,.436f},.197f,.52f,1,2.48f};
constexpr Material jade{{.053f,.221f,.19f},.38f,.39f,0,2.39f};
constexpr Material enamel{{.046f,.107f,.244f},.37f,.35f,0,2.4f};
struct Builder {
    Plan& p;
    V base;
    U site,seed;
    Material stone,roof;

    U BoxAt(float x,float y,float z,float w,float h,float d,Material m)const{
        return Block(p,site,base+V{x,y,z},w,h,d,m,3.84f);
    }
    void Trim(U id,V centre,V size,Material m,V rotation={}) const{
        p.Trim(id,base+centre,size,m,rotation);
    }
    void TrimRing(U id,float x,float y,float z,float r,float dy,float depth,Material m)const{
        p.Ring(id,base+V{x,y,z},dy,r,r,depth,m,12);
    }
    // A cylinder is backed by a stepped solid down the middle. Its
    // mouldings, steps and lamps are pinned to separate axial courses.
    void Turret(float x,float y,float z,float r,float h,int top)const{
        const int count=top==2?12:10;
        const auto drum=[&](float a,float b,float length,Material m,int n){
            const float w=std::min(a,b)*1.358f;
            const U id=BoxAt(x,y,z,w,length,w,m);
            V o=base+V{x,y,z};
            p.Ring(id,o,length,a,b,std::min(a,b)*.52f,m,count);
            for(int k=0;k<n;++k){
                const float angle=(2*k+1)*pi/n;
                const V dir=Vector(angle);
                const auto c=o+dir*(.5f*(a+b)*std::cos(pi/n))+V{0,length*.5f,0};
                p.Trim(id,c,{a*.245f,length*.754f,.63f},ink,{std::atan2(b-a,length),angle,0});
                p.Trim(id,c+dir*.35f,{a*.057f,length*.687f,.278f},k%3?gold:sunlit,{std::atan2(b-a,length),angle,0});
            }
            y+=length;
            return id;
        };
        drum(r,r*.93f,h*.27f,stone,count);
        drum(r,r*.96f,h*.049f,amber,0);
        drum(r*.914f,r*.839f,h*.197f,stone,count);
        drum(r*.839f,r*1.077f,h*.052f,brass,0);
        drum(r*1.077f,r*1.047f,h*.121f,alabaster,count);
        drum(r*1.053f,r*1.117f,h*.026f,gold,0);
        if(top==1){
            drum(r*.86f,r*.94f,h*.112f,roof,0);
            drum(r*.94f,r*.799f,h*.079f,roof,0);
            drum(r*.799f,r*.363f,h*.055f,roof,0);
            drum(r*.363f,r*.09f,h*.039f,gold,0);
        }else{
            drum(r,r*.409f,h*.19f,roof,0);
            drum(r*.409f,r*.101f,h*.095f,electrum,0);
        }
        drum(r*.09f,r*.048f,h*.067f,sunlit,0);
    }
    void Dial(U host,float x,float y,float z,float r) const{
        constexpr int n=24;
        for(int k=0;k<n;++k){
            const float a=2*pi*k/n;
            const V dir{std::cos(a),std::sin(a),0};
            for(float s:{1.f,.71f})
                Trim(host,V{x,y,z}+dir*(r*s),{r*.065f,r*.273f*s,r*.112f},s==1?gold:electrum,{0,0,a});
            Trim(host,V{x,y,z-.26f}+dir*(r*.848f),{r*(k%3?.09f:.274f),.29f,.5f},sunlit,{0,0,a});
        }
        Trim(host,{x,y,z-.53f},{.62f,r*1.84f,.62f},alabaster,{0,0,.85f});
        Trim(host,{x,y,z-.53f},{.62f,r*1.19f,.7f},gold,{0,0,-1.14f});
        Trim(host,{x,y,z-.94f},{.36f*r,.36f*r,.58f},sunlit,{0,0,pi*.25f});
    }
    // Four pier walls leave a clear interior under the roof. A portico
    // replaces the entire front wall on an assembly hall.
    void Hall(float x,float y,float z,float w,float h,float d,bool open,bool clock)const{
        const float a=w*.5f,b=d*.5f,t=std::min(2.32f,w*.174f);
        const float span=h-1.8f;
        auto side=[&](int face,U host,float width){
            const float theta=pi*.5f*face;
            const V n=Vector(theta),l=Vector(theta+pi*.5f);
            const V f=V{x,y,z}+n*((face%2?a:b)+.12f);
            const int panes=std::max(2,int(width/4.6f));
            const float pitch=width/panes;
            for(int j=0;j<panes;++j){
                V q=f+l*((j+.5f)*pitch-width*.5f);
                const float lean=std::min(pitch*.50f,2.16f);
                Trim(host,q+V{0,span*.5f,0},{lean,span*.69f,.45f},ink,{0,theta,0});
                Trim(host,q+n*.21f+V{0,span*.838f,0},{lean*.71f,lean*.71f,.28f},ink,{0,theta,pi*.25f});
                const int tiers=std::max(1,int(std::round(span*.64f/3.9f)));
                const float level=span*.64f/tiers;
                for(int k=0;k<tiers;++k){
                    const float sill=span*.175f+(k+.5f)*level;
                    Trim(host,q+n*.21f+V{0,sill,0},{lean*.56f,std::min(2.44f,.72f*level),.28f},
                         (j+seed+k)%5?amber:sunlit,{0,theta,0});
                }
                Trim(host,q+l*pitch*.483f+V{0,span*.502f,0},{1.08f,span,1.236f},face%2?gold:electrum,{0,theta,0});
            }
            for(float f0:{.12f,.40f,.66f,.932f})
                Trim(host,f+n*.42f+V{0,span*f0,0},{width,.76f,1.39f},f0>.85f?electrum:gold,{0,theta,0});
            if(face==2&&clock){
                const float r=std::min(.346f*width,.352f*span);
                Trim(host,{x,y+span*.54f,z-b-1.2f},{2.18f*r,2.18f*r,.43f},ink);
                Dial(host,x,y+span*.54f,z-b-1.55f,r);
            }
        };
        for(float s:{-1.f,1.f}){
            auto end=BoxAt(x+s*(a-.5f*t),y,z,t,span,d,stone);
            side(s<0?3:1,end,d);
        }
        if(open){
            // The colonnade and the exit have matching centre lines.
            // Odd bay counts keep an actual opening on the central axis.
            const int count=w>97?5:3;
            const float stride=(w-2*t)/count;
            const float radius=.5f*stride-1.19f;
            const float arc=std::min(radius*1.28f,.446f*span);
            for(float bank:{-1.f,1.f}){
                const float axis=z+bank*(b-.5f*t);
                const float front=z+bank*b;
                for(int j=0;j<count;++j){
                    const float px=x-a+t+(j+.5f)*stride;
                    for(float sign:{-1.f,1.f}){
                        const float u=px+sign*(stride*.5f-.595f);
                        U column=BoxAt(u,y,axis,1.19f,span,t,alabaster);
                        Trim(column,{u,y+span*.5f,front},{.86f,span,.84f},enamel);
                        Trim(column,{u,y+span*.5f,front+.41f*bank},{.37f,span,.29f},electrum);
                        for(float h0:{.056f,.57f,.624f})
                            Trim(column,{u,y+h0*span,axis},{1.94f,.74f,t+1.72f},amber);
                        for(int k=0;k<5;++k){
                            const float u0=1.570796f*k/5,u1=1.570796f*(k+1)/5;
                            const float dx=radius*(std::sin(u1)-std::sin(u0));
                            const float dy=arc*(std::cos(u0)-std::cos(u1));
                            const float midX=px+sign*(radius*std::sin(u0)+.5f*dx);
                            const float midY=y+span-.31f-arc*(1-std::cos(u0))-.5f*dy;
                            const float length=std::hypot(dx,dy);
                            const float turn=-sign*std::atan2(dy,dx);
                            const float rise=y+span-midY;
                            U host=column;
                            if(rise>1.06f&&dx>.16f)
                                host=BoxAt(midX,midY,axis,dx,rise,t,stone);
                            Trim(host,{midX,midY,axis},{length+.11f,1.49f,t+.85f},limestone,{0,0,turn});
                            Trim(host,{midX,midY,front+bank*.51f},{length+.11f,.79f,.39f},
                                k==0?enamel:gold,{0,0,turn});
                        }
                    }
                }
            }
        }else{
            side(0,BoxAt(x,y,z+b-.5f*t,w-2*t,span,t,stone),w);
            side(2,BoxAt(x,y,z-b+.5f*t,w-2*t,span,t,stone),w);
        }
        const U cap=BoxAt(x,y+span,z,w,1.8f,d,brass);
        Trim(cap,{x,y+span+.52f,z},{w+1.77f,1.04f,d+1.77f},enamel);
        Trim(cap,{x,y+span+1.24f,z},{w+2.26f,.44f,d+2.26f},electrum);
        Trim(cap,{x,y+h-.13f,z},{w+1.92f,.25f,d+1.92f},roof);
    }
};
void Landmark(Plan& p,float x,float z,float w,float d,float h,U key,int role){
    const float y=std::round(p.terrain.Sample(x,z));
    const V base{x,y,z};
    Basin::Pad(p,x,z,w+7,d+7,y,13.f);
    const Material stone[]={plaster,alabaster,limestone,Shade(limestone,.85f),alabaster};
    const Material roof[]={gold,Shade(amber,1.057f),electrum,Shade(gold,.93f),amber};
    Builder b{p,base,p.SiteAt(Use::Hall,base),key,stone[key%5],roof[(key/3)%5]};
    const float podium=std::min(33.f,h*.385f);
    b.Hall(0,0,0,w,podium,d,role==0||role==2,false);
    const float hand=key%2?1.f:-1.f;
    if(role==0){
        const float level=h*.228f;
        b.Hall(0,podium,0,w*.852f,level,d*.73f,false,x==-152.f);
        const float y0=podium+level;
        b.Turret(0,y0,0,std::min(d*.32f,w*.213f),h-y0,1);
        for(float sign:{-1.f,1.f})b.Turret(sign*w*.347f,y0,0,w*.072f,(h-y0)*.745f,0);
    }else if(role==1){
        b.Hall(-hand*.18f*w,podium,0,.525f*w,.374f*h,.86f*d,false,x==259.f);
        b.Turret(-hand*.18f*w,podium+.374f*h,0,w*.228f,h*.364f,2);
        b.Turret(hand*.287f*w,podium,-.16f*d,w*.14f,h*.475f,1);
    }else if(role==2){
        // The fly-through court is open on both sides of the roof.
        for(float s:{-1.f,1.f})b.Turret(w*.29f*s,podium,0,std::min(.171f*w,.429f*d),
            (h-podium)*(s==hand?1.f:.74f),s<0?2:0);
    }else{
        b.Hall(-hand*.141f*w,podium,.104f*d,w*.592f,.34f*h,d*.584f,false,false);
        b.Turret(hand*.317f*w,podium,-.245f*d,.136f*w,h-podium,key%2);
        const float floor=podium+.34f*h;
        if(role==4)b.Turret(-hand*.166f*w,floor,.104f*d,std::min(.169f*w,.262f*d),h*.293f,1);
        else{
            U g=b.BoxAt(-hand*.14f*w,floor,.104f*d,.55f*w,2.3f,.53f*d,b.roof);
            b.Trim(g,{-hand*.14f*w,floor+2.25f,.104f*d},{.56f*w,.61f,.54f*d},gold);
        }
    }
}
} // namespace Civic

