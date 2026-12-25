// AI_NAV_CROWN_SKYLINE. A crown reads from across a valley as a continuous
// figure. Each buttress remains a free load path with its own material.
namespace Temple {
constexpr float pi=3.14159265359f;
constexpr Material plaster{{.977f,.604f,.191f},.34f,.47f,1.f,2.33f};
constexpr Material limestone{{.989f,.748f,.397f},.223f,.55f,1.f,2.21f};
constexpr Material rose{{.737f,.416f,.096f},.46f,.429f,1.f,2.46f};
constexpr Material blue{{.068f,.095f,.132f},.08f,.7f,1.f,2.57f};
constexpr Material gold{{.999f,.599f,.094f},.769f,.258f,0.f,2.66f};
constexpr Material electrum{{1.f,.755f,.298f},.683f,.305f,0.f,2.49f};
constexpr Material amber{{.934f,.483f,.066f},.656f,.315f,0.f,2.52f};
constexpr Material brass{{.551f,.258f,.049f},.64f,.426f,0.f,2.58f};
constexpr Material obsidian{{.018f,.025f,.051f},.34f,.29f,0.f,2.88f};
constexpr Material turquoise{{.024f,.108f,.117f},.34f,.48f,0.f,1.85f};
constexpr Material sunlit{{1.62f,.748f,.167f},.17f,.29f,0.f,1.21f};
Material Shade(Material m,float k){m.rgb=m.rgb*k;return m;}
float Pick(U k){return (Fracture::Hash(k)&65535u)/65535.f;}
U Block(Plan& p,U site,V foot,float x,float y,float z,Material m,float cell){
    return p.Add(site,foot+V{0,.5f*y,0},{x,y,z},m,cell);
}
V Vector(float a){return {std::sin(a),0,std::cos(a)};}
void Baluster(Plan& p,V base,float width,float height,Material tint,bool goal=false,bool gate=false){
    const U site=p.SiteAt(goal?Use::Crown:gate?Use::Bastion:Use::Spire,base,Gilding::Royal);
    const float cell=std::clamp(width*.108f,2.35f,5.4f);
    const int sides=goal?20:gate?12:10;
    const float radius=width*.5f;
    const float wall=std::max(.55f,.12f*radius);
    const float turns[]={0,.052f,.102f,.31f,.57f,.61f,.696f,.737f,.79f,.848f,.936f,.963f,1};
    const float radii[]={1.05f,1.03f,.81f,.758f,.684f,.85f,.84f,.93f,.693f,.542f,.235f,.22f,.038f};
    const Material cladding[]={blue,brass,limestone,plaster,gold,tint,electrum,amber,tint,gold,brass,sunlit};
    for(int k=0;k<12;++k){
        const float r0=radius*radii[k],r1=radius*radii[k+1];
        const float h=height*(turns[k+1]-turns[k]);
        const int sections=std::max(1,int(std::ceil(h/(goal?15.f:12.f))));
        for(int j=0;j<sections;++j){
            const float dh=h/sections;
            const float a=r0+(r1-r0)*j/sections,b=r0+(r1-r0)*(j+1)/sections;
            const float r=.5f*(a+b);
            const auto material=cladding[k];
            V origin=base+V{0,turns[k]*height+j*dh,0};
            // The solid core follows the drum. The surrounding skin and its
            // restrained ribs follow the host at the corresponding azimuth.
            const float size=std::min(a,b)*1.35f;
            const U host=Block(p,site,origin,size,dh,size,material,cell);
            p.Ring(host,origin,dh,a,b,std::max(.3f,r*.38f),material,sides);
            if((k==2||k==3||k==5||k==8||k==9)&&r>.6f){
                for(int i=0;i<sides;i++){
                    float ang=i*2*pi/sides;
                    const V n=Vector(ang);
                    const float slope=std::atan2(b-a,dh);
                    const V centre=origin+V{0,dh*.5f,0}+n*(r+.025f);
                    const float step=std::hypot(dh,b-a);
                    p.Trim(host,centre,{r*(k==5?.244f:.102f),step,.7f*wall},i%2?gold:electrum,{slope,ang,0});
                    if((k==5||k==3)&&i%2==0)
                        p.Trim(host,centre+n*(wall*.37f),{r*.067f,step*.86f,.14f},k==5?sunlit:brass,{slope,ang,0});
                }
            }
            if(j==0&&(k==2||k==5||k==6||k==8))
                p.Ring(host,origin,std::min(dh*.44f,wall*1.55f),a+wall*.48f,a+wall*.43f,wall,gold,sides);
        }
    }
}
// Individual stepped flutes share a tapered envelope. Very tall shafts
// are hollow piers. Loads descend around the opening, not down its axis.
void Reed(Plan& p,V base,float w,float h,int rank,bool goal,U variation){
    const auto site=p.SiteAt(goal?Use::Crown:Use::Span,base,Gilding::Royal);
    const float unit=std::clamp(w*.155f,3.2f,7.3f);
    const float v=Pick(variation);
    const Material main=Shade(v<.31f?amber:v<.75f?gold:electrum,.79f+.208f*Pick(variation+1));
    const Material skirt=Shade(v<.52f?blue:brass,.42f+.44f*v);
    const float section[]={0,.07f,.28f,.69f,.87f,.938f,.976f,1};
    const float width[]={1.f,.97f,.92f,.88f,.82f,.59f,.23f};
    const float fade=.095f*Pick(variation+2);
    for(int i=0;i<7;++i){
        float y=section[i]*h,end=section[i+1]*h;
        const float a=width[i]*w;
        const float b=a*.49f;
        const float thick=std::min(.31f*a,std::max(3.2f,.166f*w));
        const int n=std::max(1,int(std::ceil((end-y)/40.f)));
        const float dy=(end-y)/n;
        Material m=i==0?skirt:i==1?limestone:i==6?electrum:i==2?Shade(main,.76f):main;
        for(int k=0;k<n;++k){
            V floor=base+V{0,y+dy*k,0};
            const bool hollow=a>=12&&i<5;
            U core=hollow?0:Block(p,site,floor,a,dy,a,m,unit);
            for(int face=0;face<4;++face){
                const float theta=face*pi*.5f;
                const V r=Vector(theta),l=Vector(theta+pi*.5f);
                const V shift=r*((a-thick)*.5f);
                const U host=!hollow?core:Block(p,site,floor+shift,face%2?thick:a,
                    dy,face%2?a-thick*2:thick,m,unit);
                if(i==6)continue;
                const V f=floor+V{0,dy*.5f,0}+r*(a*.5f);
                const float recess=a*(i==1?.71f:.328f+fade);
                // Continuous narrow shadows and highlights define the ribs
                // even at grazing angles. The joins are actual projecting fins.
                p.Trim(host,f+r*(.009f*a),{recess,dy,.022f*a},i<2?obsidian:skirt,{0,theta,0});
                p.Trim(host,f+r*(.032f*a),{recess*.182f,dy,.061f*a},i==1?amber:electrum,{0,theta,0});
                for(float sign:{-1.f,1.f}){
                    const V offset=l*(sign*b*.868f);
                    p.Trim(host,f+offset+r*(.016f*a),{.112f*a,dy,.112f*a},i==0?plaster:gold,{0,theta+sign*.56f,0});
                    if(goal||rank<2)
                        p.Trim(host,f+offset+r*(.095f*a),{.033f*a,dy,.08f*a},electrum,{0,theta+sign*.78f,0});
                }
                if(i<3&&dy>12){
                    for(int j=0;j<3;++j){
                        const V sash=f+r*(.031f*a)+V{0,(j-1)*dy*.298f,0};
                        p.Trim(host,sash,{.48f*a,.4f,.064f*a},i==2?gold:brass,{0,theta,0});
                    }
                }
            }
            if(i==5){
                const float r=.694f*a;
                p.Ring(core,floor,dy,r,std::max(.06f,r*.44f),r*.28f,main,8);
            }
        }
    }
}
void Acropolis(Plan& p){
    constexpr float base=Basin::citadel;
    // Asymmetry in depth preserves perspective when viewed from the flank.
    // The rising north ridge is composed of actual independent piers.
    for(int z=-4;z<=4;++z)for(int x=-5;x<=5;++x){
        const float r=std::sqrt(.82f*x*x+1.17f*z*z);
        const U seed=U(5488+31*x+71*z);
        if(r>4.86f+.31f*Pick(seed))continue;
        if(!x&&z<=-3)continue;
        const float step=43.f;
        const float taper=std::clamp(1.f-r/5.7f,0.f,1.f);
        const float h=r==0?627.f:37.f+538.f*std::pow(taper,1.78f)+43.f*Pick(seed+19);
        const float w=r==0?43.f:step*(.78f+.12f*Pick(seed));
        const float rise=r<.2f?42.f:r<1.8f?29.f:r<2.7f?16.f:r>4.3f?-13.f:0.f;
        auto where=V{step*x,base+rise,464.f+step*z};
        Basin::Pad(p,where.x,where.z,w+6.5f,w+6.5f,where.y,6.5f);
        Reed(p,where,w,h,int(r),r==0,seed);
    }
    for(float sign:{-1.f,1.f}){
        for(int j=0;j<6;++j){
            float h=153.f-14.8f*j;
            Baluster(p,{sign*254,base-24,311.f+j*73.f},20.f,h,brass);
        }
        for(int j=0;j<4;++j)Baluster(p,{sign*(78+j*48.f),base-13,249},19.f,136.f-j*14.f,amber);
    }
    Baluster(p,{-306,Basin::bell,-132},46,299,amber,true);
    Baluster(p,{392,Basin::watch,385},52,373,turquoise,true);
}
} // namespace Temple
