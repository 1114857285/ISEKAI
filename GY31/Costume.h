#pragma once
#include "Models.h"
#include "../PrimitiveMeshFactory.h"

namespace isekai::dawn::wardrobe {
// Decoration is authored in the chart of an existing head, shoulder or
// tunic. A helmet is ~.35 m wide on a 1.80 m soldier. No new skeleton.
enum Style:unsigned { Helm, Scout, Vanguard, Comet, Collar, Mantle, Shoulder, Bracer, Count };
constexpr uint32_t ink=0x202034,iron=0x434962,edge=0x8e97a9,gold=0xd8994a,
                   rim=0xffda8b,leather=0x442127,linen=0xeae0cf;
struct Tailor:Forms {
    // Palette zero = literal, one = unit cloth, two = unit trim.
    void dye(float slot=0,float flutter=0){domain={slot,flutter,0,0};}
    void ring(float y,float sx,float sz,float top,float h,uint32_t paint){
        for(int i=0;i<8;++i){
            auto p=[&](int k,float high,float factor){
                float a=(k+.5f)*XM_PIDIV4;
                return V3{sx*sinf(a)*factor,high,sz*cosf(a)*factor};
            };
            quad(p(i,y,1),p(i+1,y,1),p(i+1,y+h,top),p(i,y+h,top),tint(paint));
        }
    }
    void skull(Style style) {
        bool champion=style==Vanguard;
        if(style==Scout){
            dye(1);
            ring(.27f,.593f,.59f,1.01f,.115f,0xe3d6cc);
            dye();ring(.263f,.604f,.604f,1,.03f,gold);
            box({0,.331f,.565f},{.164f,.164f,.04f},rim,.7854f);
            for(int i=0;i<2;++i){
                V3 a={.49f,.31f,-.4f},b={.66f+.17f*i,.81f+.14f*i,-.89f};
                rod(a,b,.092f,.012f,i?gold:linen,5);
            }
            return;
        }
        if(style==Comet){
            dye(1);rod({0,.31f,0},{0,.46f,0},.98f,1.07f,0xb3adc5,10);
            rod({0,.46f,0},{0,.82f,-.1f},.76f,.43f,0xdbc6f0,9);
            rod({0,.82f,-.1f},{.24f,1.03f,-.72f},.435f,0,0x8776ac,9);
            dye();rod({0,.47f,0},{0,.52f,-.01f},.79f,.75f,gold,10);
            box({0,.556f,.696f},{.24f,.24f,.06f},rim,.7854f);
            return;
        }
        // Open eye band. No surface over the live facial features.
        ring(.2f,.613f,.635f,1.03f,.34f,champion?iron:0x555971);
        ring(.54f,.631f,.655f,.72f,.17f,edge);
        ring(.71f,.455f,.474f,.02f,.075f,iron);
        ring(.218f,.642f,.67f,.998f,.067f,champion?gold:edge);
        for(int s:{-1,1}){
            box({s*.521f,.005f,.23f},{.094f,.645f,.48f},iron,.065f*s);
            box({s*.487f,-.081f,.481f},{.125f,.485f,.068f},champion?gold:edge,.124f*s);
            rod({s*.541f,.098f,.245f},{s*.633f,.098f,.245f},.145f,.12f,gold,6);
            if(champion){
                for(int i=0;i<3;i++){
                    V3 base{s*.556f,.14f,-.13f*i};
                    V3 tip{s*(.74f+.035f*i),1.f-.21f*i,-.54f-.2f*i};
                    rod(base,tip,.156f-.024f*i,.012f,i==0?rim:gold,5);
                }
            }
        }
        if(champion){
            box({0,.31f,.624f},{.309f,.31f,.065f},gold,.7854f);
            dye(2);box({0,.31f,.662f},{.188f,.188f,.053f},0xfff3de,.7854f);
            dye(1);rod({0,.711f,.26f},{0,1.06f,-.18f},.137f,.25f,0xf7ecda,7);
            rod({0,1.05f,-.16f},{0,.94f,-.783f},.256f,.18f,0xdfd8de,7);
            rod({0,.94f,-.76f},{0,.49f,-1.43f},.18f,.02f,0x938998,7);
        } else {
            box({0,.328f,.608f},{.102f,.269f,.047f},iron);
            dye(1);ring(.458f,.636f,.655f,1,.077f,0xe6dfcc);
        }
    }
    void jacket(bool cape){
        ring(-.39f,.501f,.591f,1,.14f,leather);
        ring(-.383f,.512f,.607f,1,.028f,gold);
        box({0,-.307f,.56f},{.232f,.161f,.08f},gold);
        box({0,-.307f,.607f},{.121f,.079f,.034f},ink);
        box({.302f,-.36f,.49f},{.221f,.232f,.226f},leather,-.15f);
        box({.31f,-.32f,.608f},{.184f,.087f,.03f},0x965e45,-.15f);
        for(int s:{-1,1}){
            V3 start{s*.36f,.401f,.414f},end{s*.024f,.13f,.579f};
            span(start,end,.041f,gold);
            if(!cape||s>0)box({.13f*s,.229f,.549f},{.111f,.609f,.082f},leather,-s*.716f);
        }
        dye(1);
        ring(.27f,.566f,.708f,1.f,.107f,0xada8ab);
        ring(.363f,.573f,.72f,.754f,.102f,0xfffaf0);
        dye();
        box({0,.104f,.611f},{.197f,.172f,.074f},rim,.7854f);
        dye(2);
        box({0,.104f,.661f},{.119f,.111f,.059f},0xfffffa,.7854f);
        if(!cape)return;
        for(int i=0;i<10;i++){
            float a=i*.2f-1,b=a+.2f;
            for(int j=0;j<8;j++){
                float y=j/8.f,v=y+.125f;
                auto c=[](float x,float h){
                    return V3{x*(.475f+.247f*h),.388f-h*(1.197f+.351f*(1-std::abs(x))),
                        -.59f-h*h*.727f+.103f*sinf(x*12.85f+h*2)};
                };
                dye(j==6?0.f:1.f,1.f);
                quad(c(a,y),c(b,y),c(b,v),c(a,v),tint(j==6?gold:i%2?0xeae6e1:0xc6bdca),{0,.2f,-1},
                    {a,y},{b,v});
            }
        }
    }
    void make(Style style){
        if(style<=Comet)skull(style);
        else if(style<=Mantle)jacket(style==Mantle);
        else if(style==Shoulder){
            ring(.125f,.75f,.732f,.631f,.39f,iron);
            ring(.083f,.789f,.765f,.941f,.11f,gold);
            ring(-.087f,.647f,.665f,.994f,.218f,edge);
            for(int i=-1;i<=1;i++)box({i*.291f,.121f,.703f},{.084f,.084f,.065f},rim,.785f);
        } else {
            ring(-.335f,.563f,.573f,1.04f,.388f,leather);
            for(float y:{-.334f,-.182f,.051f})
                ring(y,.608f,.609f,1,.051f,y==-.182f?edge:gold);
        }
    }
};
inline constexpr unsigned Base=unsigned(kPrimitiveMeshKindCount);
inline constexpr unsigned Meshes=Base+Count;
inline unsigned extra(uint32_t part,unsigned role,uint32_t actor) {
    switch(part){
    case 4:
        if(role==8||role==6)return Base+Comet;
        if(role==7)return Base+Vanguard;
        if(role==3||role==9||role==10||actor%7==3)return Base+Scout;
        return Base+Helm;
    case 2:return Base+(role>=7?Mantle:Collar);
    case 61:case 62:return Base+Shoulder;
    case 7:case 10:return Base+Bracer;
    default:return 0;
    }
}
} // namespace isekai::dawn::wardrobe
