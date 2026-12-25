// AI_NAV_CROWN_CORNICHE. Included by Districts::Streets. An oriel can be a
// garden belvedere or a covered lookout. Its usable floor extends out over
// the ravine. The piers, balcony and lantern share a load frame, not an HP.
U terraces=0,loggias=0,links=0;
void Ivy(U host,V lip,float width,float drop,U key){
    const Material leaves[]={
        {{.027f,.135f,.049f},0,.89f,0,.125f},{{.087f,.204f,.064f},0,.86f,0,.125f},
        {{.28f,.105f,.022f},0,.88f,0,.128f},{{.452f,.081f,.063f},0,.89f,0,.125f}};
    float run=-.5f*width;
    int j=0;
    while(run<.42f*width&&j<12){
        U code=Fracture::Hash(key+2551*j++);
        float gap=.58f+Pick(code)*1.56f;
        float len=(.22f+.87f*Pick(code+314))*drop;
        const auto fill=(code%6==0)?leaves[2+((code>>4)&1)]:leaves[(code>>3)&1];
        p.Trim(host,lip+V{run+.5f*gap,-.44f*len+.2f,-.27f},
               {gap*1.31f,len+.7f,.87f+1.17f*Pick(code+45)},fill,
               {.16f,Pick(code+6)-.5f,.336f*(.5f-Pick(code+5))});
        p.detail.back().profile={1.21f,.14f,.13f};
        p.Trim(host,lip+V{run+.37f*gap,.18f+.62f*Pick(code+35),-.09f},
               {1.82f*gap,.79f+1.27f*Pick(code+125),1.82f},Shade(fill,1.27f),
               {Pick(code+15),.43f,.35f-Pick(code+57)});
        p.detail.back().profile={-.95f,.44f,.12f};
        run+=gap;
    }
}
void Belvedere(U site,float x,float y,float rim,float r,U key,bool pavilion){
    float d=1.314f*r;
    float z=rim-.5f*d;
    float ground=p.terrain.Sample(x,z);
    float base=std::min({ground-1.85f,p.terrain.Sample(x,z-.46f*d)-1.3f,y-4.5f});
    V axis{x,base,z};
    const int sides=pavilion?16:12;
    const float h=y-1.19f-base;
    const U pier=Block(p,site,axis,d,h,d,plaster,3.43f);
    for(int k=0;k<3;++k){
        const float f=k==0?0:k==1?.085f:.86f;
        const float g=k==0?.085f:k==1?.86f:1.f;
        p.Ring(pier,axis+V{0,h*f,0},(g-f)*h,r*(k==0?1.16f:.944f),r*(k==2?1.097f:.944f),
            r*.437f,k==0?blue:k==1?limestone:gold,sides);
    }
    for(int j=sides/4;j<sides-sides/4;j++){
        float ang=(2*j+1)*pi/sides;
        V dir=Vector(ang);
        V f=axis+dir*(r*.942f);
        p.Trim(pier,f+V{0,h*.496f,0},{.222f*r,h*.668f,.52f},blue,{0,ang,0});
        p.Trim(pier,f+dir*.31f+V{0,h*.518f,0},{.095f*r,h*.63f,.47f},amber,{0,ang,0});
        if(h>12.f){
            p.Trim(pier,f+V{0,h*.81f,0},{.257f*r,1.78f,.86f},brass,{0,ang,.785398f});
            p.Trim(pier,f+dir*.39f+V{0,h*.81f,0},{.164f*r,1.18f,.58f},electrum,{0,ang,.785398f});
        }
    }
    const U cap=Block(p,site,{x,y-1.19f,z},d,1.19f,d,limestone,3.41f);
    p.Ring(cap,{x,y-1.19f,z},.72f,r*1.062f,r*1.141f,r*.626f,gold,sides);
    p.Ring(cap,{x,y-.47f,z},.47f,r*1.149f,r*1.162f,r*.622f,limestone,sides);
    for(int j=0;j<sides;++j){
        float ang=(2*j+1)*pi/sides;
        V dir=Vector(ang);
        if(dir.z>.49f)continue;
        V f=V{x,y,z}+dir*(r*1.036f);
        float w=2*std::sin(pi/sides)*r*1.11f;
        p.Trim(cap,f+V{0,.46f,0},{w,.88f,.54f},limestone,{0,ang,0});
        p.Trim(cap,f+V{0,1.01f,0},{w,.31f,.69f},gold,{0,ang,0});
        p.Trim(cap,f+V{0,1.27f,0},{.78f,.90f,.75f},electrum,{0,ang,0});
        if(dir.z<-.7f&&j%2==0)
            Ivy(cap,f+dir*.58f+V{0,.82f,0},w+.25f,std::min(5.6f,h*.39f),key+31*j);
    }
    ++terraces;
    if(!pavilion){
        // A tree on the belvedere roots into the slab. It must join that
        // frame rather than look for a separate terrain contact in midair.
        Gardens::Tree(p,{x,y,z},r*(1.05f+.71f*Pick(key)),key,false,site);
        return;
    }
    ++loggias;
    float rise=r*(.77f+.47f*Pick(key+301));
    for(float s:{-1.f,1.f})for(float t:{-1.f,1.f}){
        float u=x+s*r*.454f,v=z+t*r*.454f;
        U pillar=Block(p,site,{u,y,v},1.06f,rise,1.06f,limestone,2.77f);
        p.Trim(pillar,{u,y+.48f*rise,v-.51f},{.48f,.87f*rise,.33f},gold);
        p.Trim(pillar,{u,y+rise-.56f,v},{1.88f,1.14f,1.88f},amber);
        p.Trim(pillar,{u,y+rise-.96f,v},{1.77f,.27f,1.77f},blue);
    }
    const float f=y+rise;
    float level=f;
    auto tent=[&](float top,float bot,float dh,Material mat){
        const float width=r*std::min(top,bot)*1.308f;
        U id=Block(p,site,{x,level,z},width,dh,width,mat,3.1f);
        p.Ring(id,{x,level,z},dh,r*bot,r*top,r*std::min(top,bot)*.61f,mat,8);
        level+=dh;
    };
    tent(.958f,.937f,.53f,blue);
    tent(.991f,.952f,.24f,electrum);
    tent(.474f,.976f,r*.208f,amber);
    tent(.358f,.474f,r*.137f,gold);
    tent(.607f,.605f,.29f,blue);
    tent(.241f,.62f,r*.355f,gold);
    tent(.088f,.25f,r*.388f,electrum);
    tent(.046f,.092f,1.71f,sunlit);
}
