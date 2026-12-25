// AI_NAV_CROWN_GATEWAY. The sun gate and the approach are included in Temple.
// All heights are relative to the original arch, terrace or tower foot.
namespace Gateway {
constexpr Material leaf{{1.f,.747f,.211f},.58f,.32f,0.f,2.47f};
constexpr Material satin{{.875f,.618f,.172f},.46f,.43f,0.f,2.38f};
constexpr Material gilt{{.727f,.505f,.149f},.48f,.46f,1.f,2.38f};
constexpr Material shadow{{.352f,.267f,.109f},.46f,.55f,1.f,2.44f};
constexpr Material edge{{1.23f,.984f,.473f},.39f,.26f,0.f,2.46f};
constexpr Material lapis{{.026f,.071f,.184f},.24f,.36f,1.f,2.31f};
constexpr Material night{{.007f,.022f,.057f},.16f,.42f,0.f,2.25f};
constexpr Material ivory{{.801f,.737f,.582f},.025f,.72f,1.f,2.30f};
constexpr Material pearl{{1.74f,1.26f,.509f},.12f,.27f,0.f,2.08f};

void Archivolt(const Transit& r,U host,float x,float a,float b,float dx,float depth,int i) {
    const float angle=std::atan2(b-a,dx);
    const float length=std::hypot(dx,b-a),mid=.5f*(a+b);
    // Both borders stay outside the old soffit. The blue, gold and keystone
    // courses follow the same spandrel as the adjacent section of the arch.
    auto border=[&](float up,float h,float z,float d,Material m){
        r.Face(host,x-up*std::sin(angle),mid+up*std::cos(angle),z,length+.07f,h,d,m,angle);
    };
    const float z=-depth*.5f;
    border(.83f,1.38f,z-.31f,1.04f,lapis);
    border(1.71f,.51f,z-.38f,1.36f,leaf);
    border(.02f,.47f,z-.54f,1.52f,edge);
    r.Face(host,x,mid+.71f,z-.96f,.72f,2.22f,.62f,(i%4==0||i%4==3)?ivory:satin,angle);
    if(i>1&&i<14){
        for(float side:{-.31f,0.f,.31f})
            border(-.71f,.27f,side*depth,.57f,side==0?leaf:satin);
    }
}

// Real free-standing shafts sit on the pier line. Only the capitals and
// footings meet the portal. They never narrow the clear span or reach into it.
void Colonnade(const Transit& r,float centre,float y,float depth,float sign) {
    const float x=sign*centre,z=-.5f*depth-3.14f;
    const U foot=r.Solid(x,0,z,4.33f,3.78f,6.28f,ivory);
    const U shaft=r.Solid(x,3.78f,z,2.74f,y-7.86f,3.18f,gilt,3.85f);
    const U head=r.Solid(x,y-4.08f,z,4.43f,4.08f,6.28f,leaf);
    r.Face(foot,x,.91f,z,4.95f,1.01f,6.67f,satin);
    r.Face(foot,x,3.40f,z,4.65f,.57f,6.49f,leaf);
    r.Face(shaft,x,.5f*y,z-1.59f,1.83f,y-8.57f,.38f,lapis);
    for(float t:{-.55f,.55f})
        r.Face(shaft,x+t,.5f*y,z-1.81f,.33f,y-8.76f,.35f,leaf);
    for(float t:{.11f,.82f,.87f})
        r.Face(shaft,x,t*y,z,3.35f,.72f,3.92f,edge);
    r.Face(head,x,y-3.61f,z,4.75f,.91f,6.56f,ivory);
    r.Face(head,x,y-.52f,z,5.1f,.89f,6.81f,edge);
    r.Face(head,x,y-1.99f,z-3.25f,1.76f,1.76f,.63f,lapis,.25f*pi);
}

void SunGate(const Transit& r,U deck,float level,float clear,float depth) {
    const float front=-depth*.5f;
    const float field=front-1.55f;
    for(float s:{-1.f,1.f})Colonnade(r,clear+2.94f,level-6.f,depth,s);

    // The dark register and the ascending wings have separate physical
    // backing blocks resting on the original 80 m deck behind its parapet.
    const float y=level+2.13f;
    const U centre=r.Solid(0,level,front+3.02f,12.f,8.42f,3.96f,lapis,2.62f);
    r.Face(centre,0,level+4.21f,front-.04f,12.f,8.42f,2.57f,lapis);
    r.Face(deck,0,level-1.81f,front-.04f,12.f,3.62f,2.57f,lapis);
    for(float s:{-1.f,1.f}){
        const U a=r.Solid(s*11,level,front+3.02f,10,6.01f,3.96f,lapis,2.65f);
        const U b=r.Solid(s*21,level,front+3.02f,10,7.51f,3.96f,lapis,2.65f);
        const U c=r.Solid(s*29,level,front+3.02f,6,8.96f,3.96f,gilt,2.65f);
        for(int j=0;j<3;++j){
            const U host=j==0?a:j==1?b:c;
            const float x=s*(j==0?11.f:j==1?21.f:29.f);
            const float h=j==0?6.01f:j==1?7.51f:8.96f;
            const float w=j==2?6.f:10.f;
            r.Face(host,x,level+.5f*h,front-.04f,w,h,2.57f,j==2?gilt:lapis);
            r.Face(host,x,level+h-.25f,front+1.29f,w,.63f,5.92f,leaf);
            r.Face(host,x,level+h-.79f,front-1.33f,w,.32f,.72f,edge);
            if(j==2){
                for(float offset:{-1.07f,1.07f}){
                    r.Face(host,x+offset,level+4.48f,front-1.39f,1.42f,5.03f,.44f,night);
                    r.Face(host,x+offset,level+4.62f,front-1.64f,.44f,4.78f,.29f,edge);
                }
            }
        }
        // Sweep each feather as four short facets, attached individually.
        for(int row=0;row<3;++row){
            const float start=4.03f,reach=21.4f-3.36f*row;
            for(int part=0;part<4;++part){
                const float t=(part+.5f)*.25f;
                const float x=start+reach*t;
                const float h=1.85f-row*1.55f+(.86f+.19f*row)*t+1.61f*t*t;
                const float roll=s*std::atan2(.86f+.19f*row+3.22f*t,reach);
                const U host=x<6?centre:x<16?a:b;
                r.Face(host,s*x,y+h,field,reach*.255f+.075f,1.17f-.34f*t,.83f,
                       row==1?satin:leaf,roll);
                r.Face(host,s*x,y+h+.46f-.17f*t,field-.44f,reach*.255f,.173f,.17f,
                       edge,roll);
            }
        }
    }
    r.Face(centre,0,level+8.18f,front+1.29f,12.43f,.62f,5.92f,leaf);

    // A radiant disc is made of individual short sectors in the facade
    // plane. Under the cornice, sectors stay with the deck below the crest.
    constexpr int n=24;
    const float half=pi/n;
    for(int i=0;i<n;++i){
        const float a=(2*i+1)*half;
        const float c=std::cos(a),s=std::sin(a);
        auto sector=[&](float low,float high,float z,float span,Material m){
            const float mid=.5f*(low+high);
            const U host=y+mid*s<level?deck:centre;
            r.Face(host,mid*c,y+mid*s,field-z,2.f*mid*std::tan(half)*span,
                   high-low,.93f,m,a-.5f*pi);
            r.p.detail.back().profile={(high-low)/mid,.009f,0};
        };
        sector(.11f,5.21f,.21f,1.02f,lapis);
        sector(4.75f,5.27f,.59f,1.01f,leaf);
        sector(3.97f,4.14f,.53f,1.01f,edge);
        sector(.11f,1.98f,.92f,1.012f,leaf);
        const float ray=i%3?3.66f:4.62f;
        r.Face(y+3*s<level?deck:centre,3*c,y+3*s,field-.88f,.63f,2*(ray-3)+.47f,
               .59f,i%3?leaf:edge,a-.5f*pi);
        r.p.detail.back().profile={-1.41f,.14f,0};
    }
    r.Face(centre,0,y,field-1.37f,2.49f,2.49f,.97f,pearl,.25f*pi);
}

// The near bridge has inset gilt rails and occasional real lantern posts.
// In local coordinates +X follows the crossing, Z measures across the road.
void LowerRail(const Transit& r,U rail,float side,float edgeZ,float w,float y) {
    const float z=edgeZ-side*.5f;
    const int bay=int(std::round((r.base.z+1193.f)/61.f));
    r.Face(rail,0,y+.57f,z-side*.54f,w,.72f,.21f,lapis);
    r.Face(rail,0,y+1.17f,z,w,.28f,1.31f,leaf);
    r.Face(rail,0,y+.21f,z-side*.52f,w,.16f,.28f,edge);
    for(int i=-4;i<=4;++i){
        const float x=i*w*.1f;
        r.Face(rail,x,y+.61f,z-side*.71f,.60f,.60f,.21f,leaf,.25f*pi);
        r.Face(rail,x,y+.61f,z-side*.79f,.28f,.28f,.16f,pearl,.25f*pi);
    }
    for(float s:{-1.f,1.f}){
        const float x=s*w*.414f,poleZ=z+.35f*side;
        const float h=(bay==0||bay==5?4.34f:bay%2?3.47f:2.65f);
        const U post=r.Solid(x,y+1.25f,poleZ,1.55f,h,1.55f,gilt,2.36f);
        r.Face(post,x,y+1.74f,poleZ,1.86f,.97f,1.75f,ivory);
        r.Face(post,x,y+1.25f+.50f*h,poleZ-side*.84f,.72f,h*.61f,.19f,lapis);
        r.Face(post,x,y+1.25f+.50f*h,poleZ-side*.97f,.29f,h*.55f,.18f,edge);
        r.Face(post,x,y+h+.88f,poleZ,2.05f,.51f,1.90f,leaf);
        r.Face(post,x,y+h+1.65f,poleZ,1.31f,1.31f,1.31f,pearl,pi*.25f);
    }
}

void Curtain(Plan& p,V pos,float length,float h,bool cross) {
    Transit r{p,pos,p.SiteAt(Use::Curtain,pos),cross};
    const float depth=h>=43?11.2f:8.6f;
    const int pieces=std::max(1,int(std::ceil(length/55)));
    const float run=length/pieces;
    const int bays=std::max(2,int(std::round(run/13.f)));
    const float bay=run/bays;
    const bool principal=pos.z==Basin::wallZ;
    for(int j=0;j<pieces;++j){
        const float x=(j+.5f)*run-.5f*length;
        Material stone=Shade(gilt,.90f+.11f*Pick(U(j)+85));
        stone.density=j&1?plaster.density:limestone.density;
        const U id=r.Solid(x,0,0,run,h,depth,stone,2.72f);
        for(float side:{-1.f,1.f}){
            const float z=side*depth*.5f;
            auto ledge=[&](float y,float thick,float offset,Material m){
                r.Face(id,x,y,z,run,thick,2*offset,m);
            };
            ledge(.071f*h,.142f*h,.68f,ivory);
            ledge(.159f*h,.041f*h,.88f,shadow);
            ledge(.186f*h,.012f*h,.97f,leaf);
            ledge(.646f*h,.048f*h,.54f,shadow);
            ledge(.67f*h,.013f*h,.67f,edge);
            ledge(.906f*h,.046f*h,.73f,lapis);
            ledge(.949f*h,.043f*h,1.19f,ivory);
            ledge(.984f*h,.032f*h,1.36f,leaf);
            for(int k=0;k<bays;++k){
                const float centre=x+bay*(k+.5f-.5f*bays);
                const bool broad=((k+j*bays)%3==1);
                const float w=std::min(broad?3.77f:2.59f,bay*.31f);
                const float width=.14f*bay;
                const float front=z+side*1.03f;
                const float top=h*(broad?.71f:.66f);
                // Shoulder blocks start on the splayed foot. Long pilasters
                // are plain trims so the skin compiler can split at each cell.
                r.Face(id,centre,.5f*top,front,w,top,2.13f,broad?ivory:satin);
                r.Face(id,centre,.52f*top,front+side*1.09f,w*.421f,.83f*top,.39f,
                       broad?satin:leaf);
                for(float y:{.109f*top,top-.82f})
                    r.Face(id,centre,y,front,1.32f*w,1.63f,2.81f,leaf);
                r.Face(id,centre,h*.879f,z+side*.88f,1.08f*w,.084f*h,1.68f,satin);
                for(float s:{-1.f,1.f}){
                    const float px=centre+s*.252f*bay;
                    r.Face(id,px,h*.777f,z+side*.083f,width,.133f*h,.39f,night);
                    r.Face(id,px,h*.843f,z+side*.085f,.711f*width,.711f*width,.38f,
                           night,.25f*pi);
                    if(principal||broad){
                        r.Face(id,px,h*.775f,z+side*.289f,.32f*width,.108f*h,.23f,
                               principal?leaf:lapis);
                        r.Face(id,px,h*.705f,z+side*.323f,1.25f*width,.54f,.79f,ivory);
                    }
                    const float offset=broad?-.4f:.36f;
                    r.Face(id,px,h+1.14f+offset,z-side*.84f,.281f*bay,2.79f+offset*2.f,
                           2.66f,ivory);
                    r.Face(id,px,h+2.52f+offset*2.f,z-side*.84f,.307f*bay,.54f,2.88f,satin);
                }
                if(principal&&broad){
                    const float h0=h*.465f;
                    r.Face(id,centre,h0,front+side*1.32f,3.47f,3.47f,.62f,lapis,pi*.25f);
                    r.Face(id,centre,h0,front+side*1.66f,2.17f,2.17f,.38f,leaf,pi*.25f);
                }
            }
        }
    }
}

// Cylindrical courses retain the original pier centre and first solid.
// Divide the shell by height, chord and depth instead of attaching one
// tower-high panel to the cell nearest the window.
struct Tower {
    Plan& p;
    V at;
    U site;
    float radius,pitch,y=0;
    bool major;

    void Skin(U host,float bottom,float h,float a,float b,float depth,Material m,int n) const {
        const int count=std::max(1,int(std::ceil(std::max(h,std::abs(a-b))/(major?6.4f:9.f))));
        for(int k=0;k<count;++k){
            const V base=at+V{0,bottom+h*k/count,0};
            const float low=a+(b-a)*k/count,high=a+(b-a)*(k+1)/count;
            if(major&&depth>7.4f){
                p.Ring(host,base,h/count,low,high,depth*.50f,m,n);
                p.Ring(host,base,h/count,low-depth*.50f,high-depth*.50f,depth*.50f,m,n);
            }else p.Ring(host,base,h/count,low,high,depth,m,n);
        }
    }
    void Mount(U host,float angle,float distance,float bottom,float w,float h,float d,
               Material m,float lean=0,float roll=0) const {
        p.Trim(host,at+Vector(angle)*distance+V{0,bottom+.5f*h,0},
               {w,h,d},m,{lean,angle,roll});
    }
    U Band(float a,float b,float h,Material m,int n) {
        const V foot=at+V{0,y,0};
        const float core=(n<8?1.207f:1.32f)*std::min(a,b);
        const U host=Block(p,site,foot,core,h,core,m,pitch);
        Skin(host,y,h,a,b,.465f*std::min(a,b),m,n);
        y+=h;
        return host;
    }
    void Cornice(U host,float bottom,float h,float r,Material m,int n) const {
        Skin(host,bottom,h,r,r,.118f*radius,m,n);
    }
    void Arcade(U host,float a,float b,float h,int n,bool traceries) const {
        const float slope=std::atan2((b-a)*std::cos(pi/n),h);
        const float span=2*std::min(a,b)*std::sin(pi/n);
        const float w=std::min(span*(traceries?.61f:.44f),traceries?2.52f:1.78f);
        const float top=y-.19f*h,base=y-.85f*h;
        const float depth=.43f*h;
        const auto r=[&](float atY){
            return std::cos(pi/n)*(b+(b-a)*(atY-y)/h);
        };
        for(int i=0;i<n;++i){
            const float angle=(2*i+1)*pi/n;
            const float step=std::min(.49f*w,.22f*h);
            const float launch=top-step,dy=launch-base;
            Mount(host,angle,r(base+.5f*dy)+.063f,base,w,dy,.39f,night,slope);
            Mount(host,angle,r(launch+.5f*step)+.083f,launch,.68f*w,step,.42f,lapis,slope);
            p.detail.back().profile={-.96f,-.071f,0};
            const int tiers=std::max(1,int(std::round(dy/3.8f)));
            const float level=dy/tiers,pane=std::min(2.26f,.69f*level);
            for(int j=0;j<tiers;++j){
                const float mid=base+(j+.5f)*level;
                Mount(host,angle,r(mid)+.275f,mid-.5f*pane,w*(traceries?.49f:.48f),
                      pane,.12f,(i+j)%5==1?pearl:leaf,slope);
            }
            if(traceries){
                Mount(host,angle,r(base)+.111f,base-.54f,1.31f*w,.62f,1.48f,edge);
                Mount(host,angle,r(launch)+.13f,launch-.31f,1.18f*w,.36f,.78f,leaf);
                Mount(host,angle,r(base+.5f*depth)+.45f,base,.14f*w,depth,.27f,ivory,slope);
            }
        }
    }

    // Two broad projecting ribs expose their own stone cores at street
    // level. The old centreline of the pier stays clear between the ribs.
    void Roots(float height) const {
        const float r=radius;
        for(float sign:{-1.f,1.f}){
            const float x=.35f*r*sign;
            const float h=height*.255f;
            const V start=at+V{x,0,-.901f*r};
            const U root=Block(p,site,start,.199f*r,h,.451f*r,ivory,3.44f);
            p.Trim(root,start+V{0,.09f*h,-.209f*r},{.236f*r,.18f*h,.092f*r},leaf);
            p.Trim(root,start+V{0,.54f*h,-.229f*r},{.118f*r,.72f*h,.034f*r},lapis);
            p.Trim(root,start+V{0,.54f*h,-.251f*r},{.037f*r,.72f*h,.027f*r},leaf);
            const U post=Block(p,site,start+V{0,h,.028f*r},.161f*r,.34f*h,.324f*r,gilt,3.42f);
            p.Trim(post,start+V{0,h,.033f*r},{.213f*r,1.02f,.377f*r},edge);
            p.Trim(post,start+V{0,h*1.34f,.039f*r},{.175f*r,.98f,.36f*r},satin);
        }
    }
    // This recessed lantern has twelve separate load paths between the two
    // solid plates, with a smaller narrower central core in the middle.
    void Loggia(float h) {
        const float r=radius;
        const float floor=y;
        Band(.454f*r,.424f*r,h,lapis,12);
        for(int k=0;k<12;++k){
            const float angle=(k+.5f)*pi/6.f;
            const float arm=r*.619f,w=.119f*r;
            const V pole=at+Vector(angle)*arm+V{0,floor,0};
            const U host=Block(p,site,pole,w,h,w,ivory,3.71f);
            for(float t:{.085f,.845f,.928f}){
                p.Trim(host,pole+V{0,h*t,0},{1.41f*w,.102f*h,1.41f*w},t>.9f?edge:leaf,{0,angle,0});
            }
            Mount(host,angle,arm+w*.60f,floor+.115f*h,.657f*w,.718f*h,.81f,satin);
            for(float sign:{-1.f,1.f}){
                const V shift=Vector(angle+.5f*pi)*(sign*w*.82f);
                p.Trim(host,pole+shift+V{0,.884f*h,0},{1.36f*w,.36f*w,w},satin,
                       {0,angle,sign*.62f});
            }
        }
    }
    void Roof(float h,int n,bool tiered) {
        const float r=radius;
        if(tiered){
            const U eave=Band(1.032f*r,.659f*r,h*.124f,leaf,n);
            Cornice(eave,y-.124f*h,.018f*h,1.036f*r,lapis,n);
            const U lantern=Band(.625f*r,.592f*r,h*.223f,ivory,n/2);
            Arcade(lantern,.625f*r,.592f*r,h*.223f,n/2,false);
            Band(.631f*r,.774f*r,h*.035f,shadow,n/2);
            const U upper=Band(.803f*r,.51f*r,h*.123f,leaf,n/2);
            Cornice(upper,y-.123f*h,.024f*h,.804f*r,edge,n/2);
            Band(.51f*r,.24f*r,.221f*h,satin,n/2);
            Band(.24f*r,.096f*r,.165f*h,leaf,n/2);
            Band(.096f*r,.026f*r,.109f*h,pearl,8);
        }else{
            const U eave=Band(.948f*r,.632f*r,h*.208f,leaf,n);
            Cornice(eave,y-.208f*h,.034f*h,.948f*r,lapis,n);
            Band(.632f*r,.282f*r,h*.36f,satin,n);
            Band(.282f*r,.105f*r,h*.237f,leaf,8);
            Band(.105f*r,.037f*r,h*.195f,edge,8);
        }
    }
};

void Watchtower(Plan& p,V at,float w,float height,int kind) {
    const bool major=kind==2&&at.z<Basin::wallZ;
    const float r=.5f*w;
    const int n=major?24:kind==2?16:12;
    const auto key=Fracture::Hash(U(std::abs(at.x)*9)+31u*U(std::abs(at.z)));
    Tower t{p,at,p.SiteAt(Use::Bastion,at),r,std::max(2.7f,w*.096f),0,major};
    const U base=t.Band(1.10f*r,1.01f*r,.112f*height,ivory,n);
    t.Cornice(base,.028f*height,.016f*height,1.096f*r,shadow,n);
    const U skirt=t.Band(1.01f*r,.963f*r,.25f*height,gilt,n);
    if(major)t.Roots(height);
    for(int i=0;i<n;i+=major?2:1){
        const float angle=(2*i+1)*pi/n;
        const float d=.987f*r*std::cos(pi/n);
        const float lean=std::atan2(-.047f*r,.25f*height);
        t.Mount(skirt,angle,d+.096f,.128f*height,.102f*r,.218f*height,.85f,satin,lean);
        if(major)t.Mount(skirt,angle,d+.55f,.157f*height,.031f*r,.156f*height,.25f,edge,lean);
    }
    t.Band(.985f*r,.988f*r,.017f*height,leaf,n);
    const U gallery=t.Band(.963f*r,.896f*r,.276f*height,major?ivory:satin,n);
    t.Arcade(gallery,.963f*r,.896f*r,.276f*height,n,major);
    const U corbel=t.Band(.896f*r,1.04f*r,.052f*height,shadow,n);
    for(int k=0;k<n;++k){
        const float a=(2*k+1)*pi/n;
        t.Mount(corbel,a,.975f*r,.643f*height,.119f*r,.064f*height,.14f*r,leaf);
        p.detail.back().profile={.57f,-.047f,.81f};
    }
    t.Band(1.056f*r,1.05f*r,.022f*height,leaf,n);
    if(major)t.Loggia(.189f*height);
    else{
        const float low=(key&1u?.79f:.907f)*r,high=low*.93f;
        const U host=t.Band(low,high,.189f*height,kind?ivory:gilt,n);
        t.Arcade(host,low,high,.189f*height,n,false);
    }
    const U ledge=t.Band(.965f*r,.989f*r,.046f*height,leaf,n);
    t.Cornice(ledge,t.y-.028f*height,.019f*height,1.014f*r,lapis,n);
    const U host=t.Band(.984f*r,.951f*r,.036f*height,satin,n);
    if(kind){
        t.Roof(w*(kind==2?.96f:.76f),n,major||kind==2||key%3u==1);
    }else{
        // Low stations alternate an exposed parapet with a short gilded cap.
        for(int i=0;i<n;++i){
            const float angle=(2*i+1)*pi/n;
            const float h=i%3==0?3.42f:2.45f;
            t.Mount(host,angle,.862f*r,t.y,3.27f*r/n,h,.141f*r,ivory);
            t.Mount(host,angle,.862f*r,t.y+h-.2f,3.61f*r/n,.46f,.165f*r,leaf);
        }
        if((key&3u)==0){
            t.Band(.588f*r,.51f*r,.32f*r,lapis,8);
            t.Band(.635f*r,.08f*r,.49f*r,leaf,8);
        }
    }
}
} // namespace Gateway
