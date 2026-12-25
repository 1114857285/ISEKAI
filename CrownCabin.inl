// AI_NAV_CROWN_CABIN. A house of wood on a stone footing, the one thing in this
// city that burns: posts, plates and thin boards, a stepped roof under shingles.
// `stone` -3 is sawn timber: strength and weight of oak, floats, breaks like any
// wall and not like a tree (Fracture::Finish::Tree). In metres; the front is -Z.
namespace Timberwork {
namespace {
constexpr Material beam{{.150f,.086f,.045f},0,.86f,-3.f,.57f};
constexpr Material board{{.250f,.152f,.078f},0,.88f,-3.f,.55f};
constexpr Material shingle{{.175f,.120f,.074f},0,.93f,-3.f,.50f};
constexpr float bay=.2f,sill=.30f,top=3.10f;         // thickness of a wall, height of the footing and of the plates

struct Frame {
    Plan& p;
    V foot;
    U site,key;
    float Roll(U k) const {return float(Fracture::Hash(key+2053u*k)&65535u)*(1.f/65535.f);}
    Material Shade(Material m,U k) const {m.rgb=m.rgb*(.78f+.42f*Roll(k));return m;}
    U Solid(V lo,V hi,Material m,float pitch) const {return p.Add(site,foot+(lo+hi)*.5f,hi-lo,m,pitch);}
    void Face(U host,V c,V size,Material m,V angles={}) const {
        p.Trim(host,foot+c,size,m,angles);
        const auto& b=p.masses[host].shape;
        constexpr V inset{.01f,.01f,.01f};
        p.detail.back().pin=Fracture::Max(b.lo+inset,Fracture::Min(foot+c,b.hi-inset));
    }
    // A piece of wall between two posts, clad in lying boards. `along`: 0 x, 1 z;
    // `at`: where it stands across that; `out`: which way is outside.
    void Panel(int along,float a,float b,float lo,float hi,float at,float out) const {
        const V l=along?V{at-.5f*bay,lo,a}:V{a,lo,at-.5f*bay},h=along?V{at+.5f*bay,hi,b}:V{b,hi,at+.5f*bay};
        const U host=Solid(l,h,board,.72f);
        const int n=std::max(1,int((hi-lo)/.27f+.5f));
        for(int k=0;k<n;++k){
            const float high=(hi-lo)/n,y=lo+high*(k+.5f),off=out*(.5f*bay+.02f);
            const V c=along?V{at+off,y,.5f*(a+b)}:V{.5f*(a+b),y,at+off};
            const U grain=U(host*31u+k);
            Face(host,c,along?V{.075f,high-.022f,b-a}:V{b-a,high-.022f,.075f},Shade(board,grain),along?V{0,0,-out*.07f}:V{out*.07f,0,0});
        }
    }
    // A bay with an opening from u to v, between the heights s and t.
    void Bay(int along,float a,float b,float at,float out,float u,float v,float s,float t) const {
        Panel(along,a,u,sill,top,at,out);
        Panel(along,v,b,sill,top,at,out);
        if(s>sill+.05f)Panel(along,u,v,sill,s,at,out);
        Panel(along,u,v,t,top,at,out);
    }
};
} // namespace

void Cabin(Plan& p,V foot,float width,float depth,U key){
    const float a=.5f*width,b=.5f*depth,x=a-.2f,z=b-.2f;
    const Frame f{p,foot,p.SiteAt(Use::House,foot,Gilding::None),key};
    f.Solid({-a-.15f,-1.2f,-b-.15f},{a+.15f,sill,b+.15f},Temple::limestone,1.6f);
    for(const float i:{-x,0.f,x})for(const float k:{-z,z})f.Solid({i-.2f,sill,k-.2f},{i+.2f,top,k+.2f},beam,.95f);
    // Front: a door and a window. Back: two windows. One in each end.
    f.Bay(0,-a+.4f,-.2f,-z,-1,-2.9f,-1.55f,sill,2.45f);
    f.Bay(0,.2f,a-.4f,-z,-1,1.45f,2.85f,1.15f,2.35f);
    f.Bay(0,-a+.4f,-.2f,z,1,-2.85f,-1.45f,1.15f,2.35f);
    f.Bay(0,.2f,a-.4f,z,1,1.45f,2.85f,1.15f,2.35f);
    for(const float s:{-1.f,1.f})f.Bay(1,-b+.4f,b-.4f,s*x,s,-.65f,.65f,1.15f,2.35f);
    constexpr float plate=.30f;
    for(const float k:{-z,z})f.Solid({-a,top,k-.2f},{a,top+plate,k+.2f},beam,1.1f);
    for(const float i:{-x,0.f,x})f.Solid({i-.15f,top,-b+.4f},{i+.15f,top+plate,b-.4f},beam,1.1f);
    // The roof: five steps from each eave up to the ridge, each let into the next.
    constexpr int steps=5;
    constexpr float rise=.44f,thick=.62f,over=.5f;
    const float out=b+over,run=out/steps,eave=top+plate,slope=std::atan2(rise,run),length=std::sqrt(rise*rise+run*run);
    for(const float s:{-1.f,1.f})for(int k=0;k<steps;++k){
        const float far_=out-run*k,near_=far_-run,low=eave+rise*k;
        const float z0=s>0?near_:-far_,z1=s>0?far_:-near_;
        const U host=f.Solid({-a-over,low,z0},{a+over,low+thick,z1},beam,1.05f);
        // Gables, and a frame in the middle, carry it.
        if(k)for(const float i:{-x,0.f,x})f.Solid({i-.1f,eave,z0},{i+.1f,low,z1},board,.72f);
        const int n=int((width+2*over)/.62f);
        const float wide=(width+2*over)/n;
        for(int j=0;j<n;++j){
            const U grain=host*67u+j;
            f.Face(host,{-a-over+wide*(j+.5f),low+thick+.5f*rise+.035f+.03f*f.Roll(grain+7),s*.5f*(far_+near_)},
                   {wide-.025f,.075f,length+.16f},f.Shade(shingle,grain),{s*slope+.03f*(f.Roll(grain+3)-.5f),0,0});
        }
        if(k==steps-1&&s>0)f.Face(host,{0,low+thick+rise+.09f,0},{width+2*over+.1f,.14f,.40f},beam);
        if(!k)f.Face(host,{0,low+.5f*thick,s*(far_+.03f)},{width+2*over+.06f,thick+.04f,.07f},f.Shade(beam,host));
    }
}
} // namespace Timberwork
