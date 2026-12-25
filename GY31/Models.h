#pragma once
#include "Stage.h"

namespace isekai::dawn {
// Title-only set dressing in battle coordinates. No extra soldiers or colliders.
struct Forms:Geometry {
    V4 domain{};
    static V4 tint(uint32_t hex,float m=1.f){
        return {((hex>>16)&255)/255.f*m,((hex>>8)&255)/255.f*m,(hex&255)/255.f*m,1};
    }
    void quad(V3 a,V3 b,V3 c,V3 d,V4 color,V3 normal={},V2 uv0={0,0},V2 uv1={1,1}){
        if(dot(normal,normal)==0)normal=unit(cross(b-a,d-a));
        Index i=Index(vertices.size());
        vertices.insert(vertices.end(),{
            {a,normal,uv0,color,domain},{b,normal,{uv1.x,uv0.y},color,domain},
            {c,normal,uv1,color,domain},{d,normal,{uv0.x,uv1.y},color,domain}});
        indices.insert(indices.end(),{i,i+1,i+2,i,i+2,i+3});
    }
    void box(V3 c,V3 size,uint32_t paint,float angle=0){
        float a=size.x*.5f,b=size.y*.5f,d=size.z*.5f;
        V3 x{a*cosf(angle),a*sinf(angle),0},y{-b*sinf(angle),b*cosf(angle),0},z{0,0,d};
        auto pair=[&](V3 u,V3 v,V3 w){
            V3 l=c+w,r=c-w;
            quad(l-u-v,l+u-v,l+u+v,l-u+v,tint(paint));
            quad(r-v-u,r+v-u,r+v+u,r-v+u,tint(paint));
        };
        pair(x,y,z);pair(z,x,y);pair(y,z,x);
    }
    void rod(V3 from,V3 to,float r,float r2,uint32_t paint,int sides=7){
        V3 axis=unit(to-from);
        V3 u=unit(cross(axis,fabsf(axis.y)>.94f?V3{0,0,1}:V3{0,1,0}));
        V3 v=cross(axis,u);
        auto circle=[&](int n){float w=XM_2PI*n/sides;return u*cosf(w)+v*sinf(w);};
        for(int i=0;i<sides;i++){
            V3 a=circle(i),b=circle(i+1);
            quad(from+a*r,from+b*r,to+b*r2,to+a*r2,tint(paint));
            if(r2>.0001f)quad(to,to+a*r2,to+b*r2,to,tint(paint),axis);
            if(r>.0001f)quad(from,from+b*r,from+a*r,from,tint(paint),axis*(-1));
        }
    }
    void span(V3 a,V3 b,float r,uint32_t paint){rod(a,b,r,r,paint,6);}
    void banner(V3 base,float height,float width,int faction,float phase) {
        V3 top=base+V3{0,height,0};
        span(base,top,.038f,0x493337);
        rod(top,top+V3{0,.26f,0},.092f,0,0xf1c175);
        for(int i=0;i<16;i++){
            float a=i/16.f,b=(i+1)/16.f;
            for(int j=0;j<7;j++){
                float y=j/7.f,v=(j+1)/7.f;
                const auto pt=[&](float t,float h) {
                    return top+V3{width*t,-.08f-width*(h*.57f+.11f*t*t),.15f*width*t};
                };
                domain={3,phase,float(faction),width};
                quad(pt(a,y),pt(b,y),pt(b,v),pt(a,v),tint(0xffffff),{0,0,1},{a,y},{b,v});
            }
        }
        domain={};
    }
    void tower(V3 p,float h,float r,bool spire=true){
        V3 peak=p+V3{0,h,0};
        rod(p,peak,r*1.08f,r,0x716783,8);
        for(float f:{.21f,.72f,.94f}){
            V3 a=p+V3{0,h*f,0};
            rod(a,a+V3{0,.48f,0},r*1.09f,r*1.12f,0x9b8791,8);
        }
        if(spire) {
            rod(peak,peak+V3{0,r*3.7f,0},r*1.22f,0,0x414567,8);
            V3 tip=peak+V3{0,r*3.6f,0};
            span(tip,tip+V3{0,r,0},.105f,0xeaba7f);
        }
        if(!spire)for(int j=0;j<8;j++){
            float az=j*XM_PI*.25f;
            box(peak+V3{r*cosf(az),.11f,r*sinf(az)},{r*.41f,r*.39f,r*.4f},0x837687,az);
        }
        for(int i=0;i<6;i++){
            V3 s=peak+V3{r*.748f*(i%3-1),-2.8f-3.4f*(i/3),-r*.976f};
            box(s,{.36f,1.6f,.25f},0xf8be75);
        }
    }
    void fortress(V3 p,Seed& rng){
        box(p+V3{0,6,0},{27,13,9},0x75687a);
        for(int i=-2;i<=2;i++)tower(p+V3{i*5.9f,0,-3},rng(14,20),2.15f);
        tower(p+V3{0,0,4},32,4.2f);
        tower(p+V3{4.3f,0,3},26,2.6f);
        tower(p+V3{-4.5f,0,5},24,2.85f);
        for(int i=-6;i<=6;i++){
            V3 w=p+V3{i*10.f,3,-8};
            box(w,{10,6,3},0x796579);
            tower(w-V3{0,3,0},rng(7,10),1.9f,false);
            for(int n=-2;n<=2;n++)box(w+V3{n*2.f,3,0},{1,2,3.25f},0x625d76);
        }
    }
    void horizon(Seed& rng,bool skyOnly=false){
        // Faceted ridges, stratified by distance. Angular interpolation closes
        // each ring so every gallery direction has a distinct silhouette.
        for(int tier=0;tier<3;tier++){
            constexpr int steps=224;
            std::array<V3,steps> highs{},spurs{};
            for(int i=0;i<steps;i++){
                float a=XM_2PI*i/steps;
                V3 dir={cosf(a),0,sinf(a)};
                float d=504+tier*180.f+rng(-24,24);
                float h=36+51.f*tier+(24+tier*14.f)*(sinf(a*7+tier*.93f)+.45f*sinf(19*a)+rng(-.3f,.38f));
                highs[i]=dir*d+V3{0,h,0};
                spurs[i]=dir*(d-76)+V3{0,h*rng(.43f,.72f),0};
            }
            domain={6,float(tier),0,0};
            for(int i=0;i<steps;i++){
                int j=(i+1)%steps;
                auto wall=[&](V3 a,V3 b,V3 c,V3 d,uint32_t col){
                    quad(a,b,c,c,tint(col,rng(.74f,.98f)));
                    quad(a,c,d,d,tint(col,rng(.84f,1.06f)));
                };
                auto base=[](V3 p){return V3{.92f*p.x,-11,.92f*p.z};};
                wall(base(spurs[i]),base(spurs[j]),spurs[j],spurs[i],0x404360);
                wall(spurs[i],spurs[j],highs[j],highs[i],tier==2?0xe4c1b5:0x656482);
            }
        }
        domain={};
        if(skyOnly)return;
        for(int s:{-1,1}){
            for(int i=-7;i<=7;i++){
                V3 at={30.f*i,0,288.f*s};
                float h=i?6.f:9.f;
                box(at+V3{0,h*.5f,0},{30,h,3},0x525066);
                for(int j=-7;j<=7;j++)box(at+V3{j*2.f,h+.6f,0},{1,1.25f,3},0x695c69);
                tower(at+V3{15,0,0},i?9.f:13.f,2.6f,true);
            }
            for(int i=-9;i<=9;i++){
                V3 at={227.f*s,0,30.f*i};
                box(at+V3{0,3,0},{3,6,30},0x514b5b);
                for(int j=-7;j<=7;j++)box(at+V3{0,6.5f,j*2.f},{3,1.1f,1},0x665567);
                tower(at+V3{0,0,15},rng(9,16),2.2f);
            }
            fortress({-28,0,321.f*s},rng);
            for(int i=0;i<42;i++){
                float r=rng(3,9),h=rng(21,56);
                V3 base={rng(265,362)*s,0,rng(-165,164)};
                box(base+V3{0,h*.24f,0},{26,h*.5f,19},0x454059);
                tower(base,h,r,i%5>1);
            }
            tower({285.f*s,0,87.f},75,13);
        }
        floorBursts(rng);
    }
    void floorBursts(Seed& rng){
        // Pennants and exhausted standards frame the action on the lateral
        // supply lane; low debris in the centre leaves the real actors legible.
        for(int side=0;side<2;side++){
            float dir=side?1.f:-1.f;
            for(int col=-5;col<5;col++){
                float x=col*41.8f+19.f;
                banner({x,0,dir*rng(72,84)},5.3f,2.95f,side,rng(0,6));
                banner({x+5,0,dir*rng(92,98)},4.1f,2.35f,side,rng(0,6));
                banner({x-4,0,dir*rng(49,55)},4.7f,2.85f,side,rng(0,6));
                if(col==-1||col==0)continue;
                banner({x+8,0,dir*rng(23,32)},3.8f,1.98f,side,rng(0,6));
            }
        }
        banner({-31,0,-15.6f},4.2f,2.3f,0,1.62f);
        banner({28,0,-17.5f},3.64f,2.1f,0,1.9f);
        banner({-9,0,16.5f},3.96f,2.1f,1,2.7f);
        for(int i=0;i<110;i++){
            V3 p={rng(-213,212),.014f,rng(-66,66)};
            V3 d={rng(.75f,2.65f),rng(.01f,.32f),rng(-1.3f,1.3f)};
            span(p,p+d,.035f,0x302133);
            auto h=p+d*.44f;
            quad(p,p+d*.2f,h+V3{.03f,0,1},p+V3{.04f,0,.85f},tint(i%2?0x512234:0x21405c),{0,1,0});
            for(int j=0;j<6;j++)
                box(p+V3{rng(-1,1),0,rng(-1,1)},{rng(.1f,.45f),rng(.02f,.105f),rng(.11f,.24f)},0x362932,rng(-.06f,.06f));
        }
    }
    // Stage-only scene dressing, in the local frame of the recorded gate.
    void siegeDress(Seed& rng){
        for(int side:{-1,1}){
            for(float x:{6.7f,12.f,24.8f,31.8f}){
                V3 pole{side*x,8.41f,-2.07f};
                banner(pole,rng(2.15f,3.7f),rng(1.26f,2.35f),0,rng(0,6.28f));
            }
            // Both mounts stay on masonry throughout the take. The west
            // curtain section between x=-11 and -7 collapses during the push.
            for(float x:{side<0?14.6f:10.3f,27.6f}){
                V3 top{side*x,8.28f,-3.27f};
                span(top-V3{1.12f,0,0},top+V3{1.12f,0,0},.058f,0xdaaa56);
                for(float d:{-.87f,.87f}){
                    span(top+V3{d,0,0},top+V3{d,0,.76f},.061f,0x93714c);
                    box(top+V3{d,0,0},{.16f,.22f,.15f},0xe9c173);
                }
                domain={11,x*side,0,0};
                auto vertex=[&](float a,float b){
                    return top+V3{(a-.5f)*1.73f,-b*(3.65f-fabsf(a-.5f)*1.81f),
                        -.06f*sinf(a*19.4f)-.09f*b};
                };
                for(int k=0;k<11;k++)for(int j=0;j<15;j++){
                    float a=k/11.f,b=(k+1)/11.f,c=j/15.f,d=(j+1)/15.f;
                    quad(vertex(a,c),vertex(b,c),vertex(b,d),vertex(a,d),
                        tint(0xffffff),{0,0,-1},{a,c},{b,d});
                }
                domain={};
            }
            for(int j=0;j<9;j++){
                // The two lower corners sit on the original plateau.
                float x=rng(6.6f,24.f)*side, z=rng(-13.6f,-4.36f);
                for(int i=0;i<11;i++){
                    V3 at{x+rng(-1.09f,1.09f),2.412f,z+rng(-.53f,.53f)};
                    float k=rng(.05f,.29f);
                    box(at,{k,rng(.023f,.15f),k*.62f},i%2?0x61524d:0x3f3635,rng(0,3));
                }
            }
        }
    }
    void valley(){
        Seed rng;
        domain={1,0,0,0};
        quad({-600,.021f,-600},{-600,.021f,600},{600,.021f,600},{600,.021f,-600},tint(0xffffff));
        horizon(rng);
        for(int i=0;i<42000;i++){
            float x=i<19000?rng(-42,42):rng(-224,224);
            float z=i<19000?rng(-37,27):rng(-113,113);
            float cover=.55f+.27f*sinf(x*1.4f+.3f*cosf(z*2))+.2f*sinf(z*.67f);
            if(cover<.36f||fabsf(z)<4)continue;
            V3 base{x,.023f,z};
            float h=cover*rng(.07f,.26f), phase=rng(.2f,6.f);
            domain={2,phase,0,0};
            auto hue=tint(rng()<.25f?0xd89242:0x78603a,rng(.56f,1.36f));
            for(int j=0;j<3;j++){
                auto a=phase+j*1.11f;
                V3 d{cosf(a)*.038f,0,sinf(a)*.038f};
                auto top=base+V3{rng(-.08f,.08f),h,0};
                quad(base-d,base+d,top+d*.11f,top-d*.11f,hue,{0,1,0});
            }
        }
        domain={};
    }
};
} // namespace isekai::dawn
