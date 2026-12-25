// AI_NAV_CROWN_PAVILION. A procession can cross the hall in both axes.
// Included inside namespace CrownCity. See CrownCity/WARDS_CN.md.
namespace Pavilion {
constexpr float pi=3.14159265359f;
constexpr Material marble{{.981f,.741f,.367f},.215f,.51f,1.f,2.53f};
constexpr Material frost{{1.f,.684f,.185f},.67f,.33f,1.f,2.51f};
constexpr Material rose{{.959f,.536f,.123f},.441f,.434f,1.f,2.21f};
constexpr Material biscuit{{.863f,.54f,.223f},.382f,.478f,1.f,2.24f};
constexpr Material umber{{.025f,.051f,.093f},.127f,.42f,1.f,2.34f};
constexpr Material amber{{1.f,.605f,.121f},.735f,.283f,0.f,2.51f};
constexpr Material celadon{{.031f,.135f,.143f},.34f,.37f,0.f,2.30f};
constexpr Material shade{{.048f,.036f,.055f},0,.87f,1.f,2.28f};
constexpr Material onyx{{.015f,.012f,.025f},.11f,.56f,0.f};
constexpr Material lamp{{1.91f,.749f,.148f},.05f,.30f,0.f};
constexpr Material gesso{{.997f,.659f,.248f},.346f,.416f,1.f,2.37f};

struct Axis {
    Plan& plan;
    V origin;
    float scale;
    U site;
    int turn;
    bool east;

    Material Stone() const {return east ? biscuit : rose;}
    Material Enamel() const {return east ? celadon : umber;}
    V At(float x,float y,float z) const {
        const V d=turn==0?V{x,y,z}:turn==1?V{-z,y,x}:turn==2?V{-x,y,-z}:V{z,y,-x};
        return origin+d*scale;
    }
    Axis Side(int i) const {return {plan,origin,scale,site,(turn+i)&3,east};}
    Axis Offset(float x,float y,float z) const {return {plan,At(x,y,z),scale,site,turn,east};}
    U Add(float x,float y,float z,float w,float h,float d,Material m,float grid=4.8f) const {
        return plan.Add(site,At(x,y+.5f*h,z),(turn&1 ? V{d,h,w}:V{w,h,d})*scale,m,grid*scale);
    }
    void Trim(U host,float x,float y,float z,float w,float h,float d,Material m,float angle=0) const {
        plan.Trim(host,At(x,y,z),V{w,h,d}*scale,m,{0.f,-.5f*pi*turn,angle});
    }
};

// A turned drum may stand on eight touching sections. Each curved tile is
// pinned to its own nearest section, including the diagonal corner tiles.
struct Course {U first;int count;};
Course Shell(const Axis& a,float y,float h,float radius,Material m,bool close=false) {
    if(radius<8.f||close){
        const float width=radius*1.344f;
        return {a.Add(0,y,0,width,h,width,m,radius<4.f?3.25f:4.4f),1};
    }
    const U first=U(a.plan.masses.size());
    for(int i=0;i<4;++i){
        Axis q=a.Side(i);
        q.Add(0,y,-.731f*radius,.75f*radius,h,.366f*radius,m);
        q.Add(.534f*radius,y,-.534f*radius,.318f*radius,h,.318f*radius,m);
    }
    return {first,8};
}
void Turned(const Axis& a,Course core,float y,float h,float r0,float r1,float wall,Material m,int sides) {
    auto& p=a.plan;
    const auto begin=p.detail.size();
    p.Ring(core.first,a.At(0,y,0),h*a.scale,r0*a.scale,r1*a.scale,wall*a.scale,m,sides);
    if(core.count==1)return;
    for(auto i=begin;i<p.detail.size();++i){
        auto& part=p.detail[i];
        float best=1.e30f;
        for(int j=0;j<core.count;++j){
            const U host=core.first+j;
            const auto& box=p.masses[host].shape;
            V pin=Fracture::Max(box.lo,Fracture::Min(box.hi,part.centre));
            const V d=pin-part.centre;
            const float gap=d.x*d.x+d.y*d.y+d.z*d.z;
            if(gap<best){best=gap;part.host=host;part.pin=pin;}
        }
    }
}

void CrownPin(const Axis& a,float y,float h,float radius) {
    const float neck=radius*.31f;
    const U rod=a.Add(0,y,0,neck,h,neck,amber,3.5f);
    const Course c{rod,1};
    Turned(a,c,y,.16f*h,radius*.69f,radius,.64f*radius,amber,10);
    Turned(a,c,y+.16f*h,.19f*h,radius,radius*.33f,.42f*radius,amber,10);
    Turned(a,c,y+.35f*h,.32f*h,.31f*radius,.19f*radius,.25f*radius,amber,8);
    Turned(a,c,y+.67f*h,.33f*h,.19f*radius,.075f,.16f*radius,amber,8);
}

// Samples describe a flared base, broad shoulder, reverse curvature at the
// top, then a short gilt neck. Small kiosks use fewer structural courses.
void Cupola(const Axis& a,float y,float radius,float height,Material stone) {
    constexpr float t[]={0,.06f,.14f,.23f,.32f,.41f,.50f,.59f,.68f,.77f,.86f,.94f,1};
    constexpr float r[]={.80f,.876f,.95f,.992f,1.f,.976f,.91f,.79f,.63f,.431f,.236f,.108f,.052f};
    const int sides=radius>16 ? 40 : radius>8 ? 28 : 16;
    const int stride=radius>8 ? 1 : 2;
    for(int i=0;i<12;i+=stride){
        const float bottom=y+height*t[i],h=height*(t[i+stride]-t[i]);
        const float r0=r[i]*radius,r1=r[i+stride]*radius;
        const float small=std::min(r0,r1);
        const Course core=Shell(a,bottom,h,small,i>=10?amber:stone,i>=6);
        Turned(a,core,bottom,h,r0,r1,(core.count>1?.32f:.48f)*small+.59f*std::fabs(r1-r0),i>=10?amber:stone,sides);
        if(i==0){
            Turned(a,core,bottom,.42f*h,1.033f*r0,1.04f*r0,.12f*r0,amber,sides);
        }
    }
    CrownPin(a,y+height,std::max(2.7f,.48f*radius),std::max(.53f,.077f*radius));
}

// A small open lantern has four separate piers beneath a common canopy.
void Lantern(const Axis& a,float y,float radius,float h,Material stone) {
    const float w=.30f*radius;
    for(int k=0;k<4;++k){
        const Axis face=a.Side(k);
        const U p=face.Add(.52f*radius,y,-.52f*radius,w,h,w,marble,3.6f);
        const Axis col=face.Offset(.52f*radius,0,-.52f*radius);
        Turned(col,{p,1},y,.09f*h,.91f*w,.74f*w,.46f*w,amber,8);
        Turned(col,{p,1},y+.86f*h,.14f*h,.76f*w,1.14f*w,.49f*w,gesso,8);
    }
    const float band=.26f*radius;
    auto cap=Shell(a,y+h,band,.99f*radius,stone);
    Turned(a,cap,y+h,band,1.09f*radius,1.04f*radius,.5f*radius,stone,16);
    Cupola(a,y+h+band,radius,1.28f*radius,stone);
}

// Straight and pointed reveals. The dark pane lies behind the outer bevel.
void Lights(const Axis& a,U host,float x,float y,float z,float w,float h,bool warm) {
    a.Trim(host,x,y,z-.09f,w,h,.26f,onyx);
    a.Trim(host,x,y+h*.48f,z-.08f,.705f*w,.705f*w,.22f,onyx,.785398f);
    a.Trim(host,x,y-.04f*h,z-.23f,.66f*w,.82f*h,.12f,warm ? lamp : a.Enamel());
    a.Trim(host,x,y-.5f*h,z-.26f,1.27f*w,.13f*w,.79f,marble);
    a.Trim(host,x,y,z-.30f,.064f*w,.88f*h,.09f,amber);
}

void Fillet(const Axis& a,U host,float x0,float y0,float x1,float y1,float z,
            float thick,float depth,Material m) {
    const float dx=x1-x0,dy=y1-y0;
    a.Trim(host,.5f*(x0+x1),.5f*(y0+y1),z,std::sqrt(dx*dx+dy*dy)+.065f,thick,depth,m,std::atan2(dy,dx));
}

// Real corbels narrow each portal as it rises. Fillets are short sections
// carried by the very stones bordering that part of the aperture.
void Shoulders(const Axis& a,float centre,float y,float z,float opening,float rise,float depth) {
    constexpr float xx[]={1,.968f,.859f,.659f,.365f,0};
    constexpr float yy[]={0,.26f,.49f,.685f,.858f,1};
    for(float s:{-1.f,1.f})for(int k=0;k<5;++k){
        const float inner=.5f*(xx[k]+xx[k+1])*opening;
        const float x0=centre+s*xx[k]*opening,x1=centre+s*xx[k+1]*opening;
        const float y0=y+yy[k]*rise,y1=y+yy[k+1]*rise;
        const float edge=z-.5f*depth;
        const U step=a.Add(centre+s*.5f*(opening+inner),y0,z,opening-inner,y1-y0,depth,gesso,3.6f);
        const float line=std::max(.54f,opening*.105f);
        Fillet(a,step,x0,y0,x1,y1,z,line+.44f*std::fabs(x1-x0),depth+.44f,marble);
        Fillet(a,step,x0,y0,x1,y1,edge-.33f,line*.32f,.27f,amber);
        Fillet(a,step,x0+s*line,y0+.38f*line,x1+s*line,y1+.38f*line,edge-.13f,line*.34f,.31f,a.Enamel());
    }
}

void Terrace(const Axis& a,float y,float radius,float h) {
    const float w=2*radius;
    const U deck=a.Add(0,y,0,w,h,w,a.Stone(),5.5f);
    for(int q=0;q<4;++q){
        const Axis f=a.Side(q);
        f.Trim(deck,0,y+.82f*h,-radius-.21f,w+.66f,.35f*h,.72f,marble);
        f.Trim(deck,0,y+.42f*h,-radius-.23f,w+.48f,.09f*h,.55f,amber);
        f.Trim(deck,0,y+.16f*h,-radius-.12f,w+.32f,.15f*h,.36f,shade);
        const int count=2*int(radius/2);
        const float step=w/count;
        for(int j=0;j<count;++j){
            const float x=-radius+(j+.5f)*step;
            f.Trim(deck,x,y+.42f*h,-radius-.41f,.34f*step,.29f*h,.39f,marble);
        }
    }
}

// A deep, darker second portal leaves an independent cross passage. No
// decorative backplane masks the opening when the front facade is removed.
void Vestibule(const Axis& a,float r,float h,float gap) {
    const float thickness=.14f*r;
    const float z=-r+thickness*.5f;
    const float head=h*.45f;
    for(int q=0;q<4;++q){
        auto f=a.Side(q);
        const float run=r-((q&1)?thickness:0.f);
        for(float s:{-1.f,1.f}){
            U jamb=f.Add(s*(run+gap)*.5f,0,z,run-gap,h,thickness,shade);
            f.Trim(jamb,s*(gap+.21f),head*.5f,-r-.11f,.44f,head,.32f,amber);
        }
        U crown=f.Add(0,head,z,2*gap,h-head,thickness,shade);
        f.Trim(crown,0,head+.26f,-r-.14f,2*gap+.7f,.56f,.33f,amber);
        for(int j=-1;j<=1;++j)
            Lights(f,crown,j*.5f*gap,.627f*h,-r,.23f*gap,.19f*h,j!=0);
    }
}
void Portico(const Axis& a,float r,float h,float gap,float depth) {
    const float z=-r+depth*.5f,spring=.540f*h,rise=.342f*h;
    for(int q=0;q<4;++q){
        const Axis f=a.Side(q);
        const float run=r-((q&1)?depth:0.f);
        for(float s:{-1.f,1.f}){
            const float width=run-gap;
            U wall=f.Add(s*(run+gap)*.5f,0,z,width,h,depth,a.Stone());
            const float band=std::min(.122f*gap,1.52f);
            for(float edge:{gap+.55f*band,run-.65f*band}){
                f.Trim(wall,s*edge,h*.5f,-r-.23f,band,h,.47f,marble);
                f.Trim(wall,s*edge,h*.5f,-r-.5f,.19f*band,h,.17f,amber);
                for(float row:{.06f,.46f,.925f})
                    f.Trim(wall,s*edge,h*row,-r-.47f,1.6f*band,.068f*h,.88f,gesso);
            }
            for(float row:{.055f,.47f,.89f})
                f.Trim(wall,s*(run+gap)*.5f,h*row,-r-.07f,width,.019f*h,.21f,marble);
            const int n=width>14.f?3:2;
            for(int i=0;i<n;++i){
                const float delta=(width-2*band)/n;
                const float x=s*(gap+band+(i+.5f)*delta);
                for(int j=0;j<2;++j){
                    Lights(f,wall,x,h*(.247f+.405f*j),-r,.44f*delta,.236f*h,
                           ((i*7+j+q+(s>0))%4)==0);
                }
            }
            f.Trim(wall,s*(gap+.24f),spring*.5f,-r-.60f,.51f,spring,.21f,amber);
            const float frieze=h*.805f;
            for(int i=0;i<n*3;++i)
                f.Trim(wall,s*(gap+(i+.5f)*width/(n*3)),frieze,-r-.12f,
                       .033f*h,.033f*h,.27f,i%3 ? gesso : amber,.785398f);
        }
        Shoulders(f,0,spring,z,gap,rise,depth);
        const float head=spring+rise;
        const U beam=f.Add(0,head,z,2*gap,h-head,depth,marble);
        f.Trim(beam,0,(head+h)*.5f,-r-.18f,2*gap,.045f*h,.42f,a.Enamel());
        f.Trim(beam,0,(head+h)*.5f,-r-.46f,.19f*gap,.19f*gap,.42f,amber,.785398f);
    }
}

// Place a carved drum on the roof, with separated dark bays and pilasters.
void Drum(const Axis& a,float y,float h,float radius,bool large) {
    const int n=large?32:20;
    const int levels=int(std::ceil(h/5.f));
    const float dh=h/levels;
    for(int k=0;k<levels;++k){
        const float at=y+k*dh;
        const Course band=Shell(a,at,dh,radius,marble);
        Turned(a,band,at,dh,radius,radius,.355f*radius,marble,n);
        if(k==0||k==levels-1){
            const bool low=k==0;
            Turned(a,band,at+(low?0:.61f*dh),.39f*dh,1.054f*radius,1.045f*radius,
                   .22f*radius,low?a.Enamel():gesso,n);
            Turned(a,band,at+(low?.32f:.55f)*dh,.12f*dh,1.062f*radius,1.062f*radius,
                   .22f*radius,amber,n);
        }
        const float lower=at+(k==0?.49f*dh:0.f);
        const float upper=at+(k==levels-1?.52f:1.f)*dh;
        const float angle=pi/n;
        const float step=2*radius*std::sin(angle);
        for(int j=0;j<n;++j){
            const float phi=(2*j+1)*angle;
            V radial{std::sin(phi),0,std::cos(phi)};
            const float mid=.5f*(lower+upper);
            const float hPanel=upper-lower;
            const float r=radius*std::cos(angle);
            const int quarter=(j+n/8)/(n/4);
            // Even offsets are cardinal faces, odd offsets are corners.
            const int relative=j-quarter*(n/4);
            const int corner=std::abs(relative)>n/16?(relative<0?-1:1):0;
            const U host=band.first+U((4-2*quarter-corner+8)%band.count);
            const auto bay=[&](float depth,float width,float height,Material m){
                const V pos=a.At(0,mid,0)+radial*((r+depth*.29f)*a.scale);
                a.plan.Trim(host,pos,V{width,height,depth}*a.scale,m,{0,phi,0});
            };
            if(j&1)bay(.59f,.34f*step,hPanel,gesso);
            else{
                bay(.29f,.78f*step,hPanel,onyx);
                bay(.59f,.42f*step,hPanel,j%6==0 ? lamp : a.Enamel());
            }
        }
    }
}

void MainHall(const Axis& a) {
    Portico(a,38,48,14.1f,5.5f);
    Vestibule(a,23,48,8.4f);
    Terrace(a,48,41,3.5f);
    const Axis upper=a.Offset(0,51.5f,0);
    Portico(upper,27,39,10.8f,4.3f);
    Vestibule(upper,16,39,6.4f);
    Terrace(a,90.5f,30.5f,3.5f);
    for(int q=0;q<4;++q){
        Lantern(a.Side(q).Offset(34.5f,0,-34.5f),51.5f,5.7f,9.4f,marble);
        Lantern(a.Side(q).Offset(24.8f,0,-24.8f),94.f,4.24f,8.3f,a.east ? marble : frost);
    }
    const float h=a.east ? 19.5f : 17.f;
    Drum(a,94.f,h,19.06f,true);
    Cupola(a,94.f+h,23.5f,a.east?42.f:39.5f,a.east?amber:frost);
}

void SideHall(const Axis& a,float h) {
    Portico(a,18,h,6.8f,3.7f);
    Vestibule(a,10,h,4.7f);
    Terrace(a,h,20.f,2.5f);
    Drum(a,h+2.5f,9.5f,11.1f,false);
    Cupola(a,h+12.f,13.4f,19.7f,amber);
}

void Needle(const Axis& a,float height,float root) {
    const float plinth=1.6f*root;
    U foot=a.Add(0,0,0,1.97f*root,plinth,1.97f*root,a.Stone());
    for(int k=0;k<4;++k){
        const Axis q=a.Side(k);
        q.Trim(foot,0,.13f*plinth,-root,root*2.15f,.26f*plinth,.83f,marble);
        q.Trim(foot,0,.92f*plinth,-root,root*2.09f,.15f*plinth,.74f,amber);
        for(int i=-1;i<=1;++i)
            Lights(q,foot,i*.47f*root,.54f*plinth,-root,.26f*root,.39f*plinth,i==0);
    }
    float y=plinth;
    const float balcony=2.3f;
    const float run=height-plinth-3*balcony;
    for(int stage=0;stage<3;++stage){
        const float width=root*(.98f-.137f*stage);
        const float span=run*(stage==0?.421f:stage==1?.347f:.232f);
        const int count=int(std::ceil(span/5.4f));
        for(int j=0;j<count;++j){
            const float start=y+span*j/count;
            const float h=span/count;
            const float r0=width-.137f*root*j/count;
            const float r1=width-.137f*root*(j+1)/count;
            const auto c=Shell(a,start,h,r1,marble);
            const Material body=stage==1?a.Stone():marble;
            Turned(a,c,start,h,r0,r1,.49f*r1,body,16);
            if(j==0||j==count-1||j==count/2){
                Turned(a,c,start+.08f*h,.13f*h,r0+.18f,r0+.15f,.26f*r1,
                       j==count/2?a.Enamel():amber,16);
            }
            if(j+1==count){
                for(int k=0;k<8;++k){
                    const float angle=2*pi*k/8;
                    const V place{std::sin(angle),0,std::cos(angle)};
                    const V middle=a.At(0,start+.58f*h,0)+place*(r0*a.scale);
                    a.plan.Trim(c.first,middle,V{.38f*r1,.57f*h,.5f}*a.scale,onyx,{0,angle,0});
                    a.plan.Trim(c.first,middle+place*(.215f*a.scale),V{.22f*r1,.44f*h,.24f}*a.scale,
                                k&1 ? a.Enamel() : lamp,{0,angle,0});
                }
            }
        }
        y+=span;
        const float deck=width+1.48f;
        const auto c=Shell(a,y,balcony,deck*.97f,marble);
        Turned(a,c,y,1.16f,width+.16f,deck,.56f*deck,gesso,16);
        Turned(a,c,y+1.16f,.33f,deck,deck+.25f,.45f*deck,amber,16);
        Turned(a,c,y+1.49f,.81f,deck+.15f,deck+.08f,.52f*deck,marble,16);
        for(int k=0;k<16;++k){
            const float angle=2*pi*k/16;
            const V p=a.At(0,y+2.47f,0)+V{std::sin(angle),0,std::cos(angle)}*((deck-.24f)*a.scale);
            a.plan.Trim(c.first,p,V{.147f*deck,.98f,.47f}*a.scale,gesso,{0,angle,0});
        }
        y+=balcony;
    }
    Lantern(a,y,.655f*root,.107f*height+1.4f,a.east ? amber : frost);
}

void Arcade(const Axis& a) {
    constexpr float step=12.f,pier=2.36f,spring=14.2f,rise=5.8f;
    for(int side:{0,2}){
        const Axis f=a.Side(side);
        for(int j=-3;j<=3;++j){
            const float x=j*step;
            const U column=f.Add(x,0,-3.2f,pier,spring+rise,2.6f,gesso,3.4f);
            for(float band:{1.2f,12.8f,13.8f}){
                f.Trim(column,x,band,-3.2f,pier+.54f,.59f,3.07f,band>13.f?amber:marble);
            }
            f.Trim(column,x,7.1f,-4.6f,.34f,10.74f,.29f,a.Enamel());
        }
        for(int j=-3;j<3;++j)
            Shoulders(f,(j+.5f)*step,spring,-3.2f,(step-pier)*.5f,rise,2.6f);
    }
    const U roof=a.Add(0,20,0,75,2.45f,10,a.Stone());
    for(int side:{0,2}){
        const Axis f=a.Side(side);
        f.Trim(roof,0,21.36f,-5.24f,75.5f,.51f,.62f,marble);
        f.Trim(roof,0,22.23f,-5.12f,75.25f,.22f,.43f,amber);
        for(int k=-18;k<=18;++k)
            f.Trim(roof,k*2.f,22.65f,-4.6f,1.02f,.53f,.86f,gesso);
    }
}
} // namespace Pavilion

void Palace(Plan& p,V base,float scale,bool east) {
    auto station=[&](Use use,float x,float z) {
        const V here=base+V{x,0,z}*scale;
        return Pavilion::Axis{p,here,scale,p.SiteAt(use,here),0,east};
    };
    Pavilion::MainHall(station(Use::Hall,0.f,15.f));
    for(float sign:{-1.f,1.f}){
        const bool near=(sign<0.f)!=east;
        Pavilion::SideHall(station(Use::Hall,67*sign,14.f),near?34.f:30.f);
        Pavilion::Needle(station(Use::Spire,102*sign,-42.f),near?72.f:79.f,5.4f);
        Pavilion::Needle(station(Use::Spire,102*sign,66.f),near?112.f:104.f,6.2f);
        Pavilion::Arcade(station(Use::Span,61*sign,-72.f));
    }
}
