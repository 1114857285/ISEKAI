// AI_NAV_CROWN_GARDEN. Branching garden trees in metres. Included inside CrownCity.
// See Docs/IsekaiSandbox/CrownCity/WARDS_CN.md for reference and extent checks.
namespace Gardens {
namespace {
constexpr float turn=6.28318530718f;
constexpr float spiral=2.39996323f;

V Out(float a,float radius){return {std::sin(a)*radius,0,std::cos(a)*radius};}
V Up(float h){return {0,h,0};}

Material Tint(Material m,float value){
    m.rgb=m.rgb*value;
    return m;
}

struct Joint {U host;V root;};

struct Arbor {
    Plan& plan;
    V foot;
    U key;
    float height,limit;
    Material leaf,bark;
    float Unit(U salt) const {return (Fracture::Hash(key+salt*2053u)&65535u)*(1.f/65535.f);}
    float Signed(U salt) const {return 2.f*Unit(salt)-1.f;}

    // Pin the whole branch, including the smaller fork and its outer leaves,
    // at the cell where it joins the bearing stem. The next bough is independent.
    void Piece(Joint root,V centre,V size,V rotation,V profile,Material surface) const {
        plan.Trim(root.host,foot+centre,size,surface,rotation);
        auto& part=plan.detail.back();
        part.profile=profile;
        const auto& b=plan.masses[root.host].shape;
        part.pin=Fracture::Max(b.lo,Fracture::Min(foot+root.root,b.hi));
    }

    void Limb(Joint attach,V a,V b,float width,float value) const {
        const V d=b-a;
        const float run=std::sqrt(d.x*d.x+d.z*d.z);
        const float angle=std::atan2(run,d.y);
        Piece(attach,(a+b)*.5f,{width,std::sqrt(run*run+d.y*d.y)+.43f*width,.74f*width},
              {angle,std::atan2(d.x,d.z),0},{-1.03f,.19f,0},Tint(bark,value));
    }

    // Evaluate the actual eight tapered corners with the same roll/pitch/yaw
    // order as the material shader. Shrink only wayward tufts, keeping the
    // path clear below and the uneven outline within the booked crown radius.
    void Leaf(Joint joint,V c,V size,V angles,V profile,Material surface) const {
        const float sr=std::sin(angles.z),cr=std::cos(angles.z);
        const float sp=std::sin(angles.x),cp=std::cos(angles.x);
        const float sy=std::sin(angles.y),cy=std::cos(angles.y);
        float high=0,low=0,radial=0;
        for(float y:{-.5f,.5f})for(float z:{-.5f,.5f}){
            const float x=.5f*size.x*(1.f+profile.x*y+profile.y*z);
            const float depth=size.z*(z+profile.z*y);
            for(float edge:{-x,x}){
                const float a=edge*cr-size.y*y*sr,b=edge*sr+size.y*y*cr;
                const float v=b*cp-depth*sp,w=b*sp+depth*cp;
                const float px=c.x+a*cy+w*sy,pz=c.z+w*cy-a*sy;
                high=std::max(high,v);
                low=std::min(low,v);
                radial=std::max(radial,px*px+pz*pz);
            }
        }
        const float scale=radial>limit*limit ? limit/std::sqrt(radial) : 1.f;
        const float k=std::min(scale,(height-2.30f)/(high-low));
        const float bottom=2.30f-low*k;
        c={c.x*k,std::clamp(c.y,bottom,std::max(bottom,height-high*k)),c.z*k};
        Piece(joint,c,size*k,angles,profile,surface);
    }

    // A shaded underskirt and two or three crossing sprays with independent
    // bearings, lifted tips and unequal inclinations. No large, flat top cap.
    void Tuft(Joint joint,V c,float r,float h,float light,U salt,int sprays) const {
        const float a=turn*Unit(salt);
        const auto shade=Tint(leaf,light);
        Leaf(joint,c-Up(.21f*h),{1.39f*r,1.24f*h,1.26f*r},
             {.27f*Signed(salt+1),a,.36f*Signed(salt+2)},
             {.93f,-.46f,.135f},Tint(shade,.62f));
        for(int j=0;j<sprays;++j){
            const U k=salt+4u+U(j)*12u;
            const float theta=a+j*turn/sprays+.43f*Signed(k);
            const V tip=c+Out(theta,r*(.39f+.102f*Signed(k+1)))+Up(h*(.19f+.24f*Signed(k+2)));
            const V size{r*(1.07f+.27f*Signed(k+3)),h*(1.33f+.25f*Signed(k+4)),
                         r*(.91f+.18f*Signed(k+5))};
            const V angles{.53f*Signed(k+6),theta,.46f*Signed(k+7)};
            const V shape{-.94f-.31f*Unit(k+8),.48f*Signed(k+9),.28f*Signed(k+10)};
            auto highlight=Tint(shade,.86f+.47f*Unit(k+11));
            highlight.rgb=highlight.rgb+V{.024f,.026f,.004f}*light;
            Leaf(joint,tip,size,angles,shape,highlight);
        }
    }

    // Buttress roots and a bent transition hide the straight joint between
    // the two structural boxes while keeping the collision trunk narrow.
    void Trunk(U stem,V pivot,float width,float phase) const {
        for(U i=0;i<4;++i){
            const float a=phase+(i+.27f*Signed(80+i))*turn*.25f;
            const V start=Out(a,width*(.99f+.54f*Unit(84+i)))+Up(.19f*width);
            const V end=Up(width*(1.73f+1.62f*Unit(88+i)));
            Limb({stem,Up(.51f*width)},start,end,.66f*width,.72f+.38f*Unit(92+i));
        }
        Limb({stem,Up(.72f*pivot.y)},Up(.59f*pivot.y),pivot+Up(width),.93f*width,1.08f);
    }

    void Broad(U top,V pivot,float phase,float wood,float spread) const {
        const float length=height-pivot.y;
        const float flatten=.079f*Signed(7);
        const U count=4u+(key&1u);
        for(U i=0;i<count;++i){
            const U k=200+179*i;
            const float a=phase+i*spiral+.23f*Signed(k);
            const float t=i/float(count-1);
            const V join=pivot+Up((.032f+.183f*t)*length);
            const Joint root{top,join};
            const float reach=(.49f+.126f*Unit(k+1))*spread;
            const float rise=(.413f+.166f*t+.078f*Signed(k+2)+flatten)*length;
            const V outside=Out(a,reach)+Up(pivot.y+rise);
            const V elbow=join+(outside-join)*.54f+Out(a+1.35f,.107f*spread*Signed(k+3));
            const float side=a+(i&1u?.55f:-.55f)+.14f*Signed(k+4);
            const V fork=Out(side,spread*(.596f+.114f*Unit(k+5)))+
                         Up(pivot.y+rise-(.033f+.113f*Unit(k+6))*length);
            Limb(root,join,elbow,.69f*wood,.78f);
            Limb(root,elbow,outside,.427f*wood,.94f);
            Limb(root,elbow,fork,.348f*wood,1.14f);
            const float r=(.395f+.085f*Unit(k+7))*spread;
            const float h=(.179f+.057f*Unit(k+8))*length;
            Tuft(root,outside,r,h,.83f+.21f*t+.19f*Signed(k+9),k+20,3);
            Tuft(root,fork,.61f*r,.71f*h,.70f+.20f*Unit(k+10),k+75,2);
        }
        for(U i=0;i<3;++i){
            const U k=1200+71*i;
            const float a=phase+i*2.13f+.29f*Signed(k);
            const float t=.64f+.066f*i;
            const V start=pivot+Up(length*(t-.21f));
            const Joint root{top,start};
            const V tip=Out(a,spread*(.131f+.135f*Unit(k+1)))+Up(pivot.y+length*t);
            Limb(root,start,tip,.34f*wood,1.05f);
            Tuft(root,tip,spread*(.417f+.086f*Unit(k+2)),length*(.18f+.039f*Unit(k+3)),
                 1.13f+.15f*i,k+4,3);
        }
    }

    void Cypress(U top,V pivot,float phase,float wood,float spread) const {
        const float length=height-pivot.y;
        const float sweep=.155f*Signed(97);
        const U count=10+(key&1u);
        for(U i=0;i<count;++i){
            const U k=200+i*71;
            const float a=phase+i*spiral+.23f*Signed(k);
            const float t=.117f+.683f*i/(count-1)+.024f*Signed(k+1);
            const float r=spread*(1.04f-.155f*t-.69f*t*t);
            const V start=pivot+Up(std::max(.016f,t-.18f)*length);
            const Joint joint{top,start};
            const V tip=Out(a,r*(.357f+.145f*Unit(k+2)))+Up(pivot.y+t*length)+
                        Out(phase,sweep*t*spread);
            Limb(joint,start,tip,.43f*wood,.89f);
            Tuft(joint,tip,r*(.549f+.104f*Unit(k+3)),length*(.127f+.089f*Unit(k+4)),
                 .67f+.47f*t+.13f*Signed(k+5),k+10,3);
        }
        for(U i=0;i<2;++i){
            const V tip=Up(pivot.y+length*(.796f+.087f*i))+Out(phase,sweep*spread);
            Tuft({top,pivot+Up(.69f*length)},tip,spread*(.48f-.19f*i),
                 length*(.165f-.029f*i),1.11f+.17f*i,1200+i*62,3);
        }
    }
};
} // namespace

void Tree(Plan& p,V foot,float height,U seed,bool cypress,U bearer=~0u) {
    const U key=Fracture::Hash(seed^0xccfad37bu);
    const float phase=turn*float(key&2047u)/2048.f;
    const bool autumn=!cypress&&key%8u==3u;
    const V hue=autumn ? V{.67f,.304f,.039f} : cypress ? V{.021f,.107f,.062f} :
                key%3u==0 ? V{.031f,.161f,.158f} : key%3u==1 ? V{.077f,.172f,.067f}
                                                               : V{.035f,.126f,.083f};
    const auto leaf=Tint({hue,0,.94f,0,.12f},.86f+.041f*((key>>16)&7u));
    const Material bark{{.124f,.067f,.037f},0,.88f,0,.57f};
    const Arbor tree{p,foot,key,height,height*(cypress?.15f:.36f),leaf,bark};
    const float spread=tree.limit*(.88f+.119f*tree.Unit(2));
    const float wood=height*(cypress?.022f:.029f)+.063f;
    const float clear=std::max(2.47f,height*((cypress?.14f:.227f)+.117f*tree.Unit(3)));
    const float peak=clear+(height-clear)*(cypress?.855f:.743f);
    const V pivot=Up(clear)+Out(phase,.372f*wood);
    const float pitch=std::max(1.84f,.178f*height);
    const U site=bearer==~0u?p.SiteAt(Use::Garden,foot):bearer;
    // Only the load-bearing wood can let go. The visible branches remain
    // attached to the exact cells selected by Piece, also on rooftop gardens.
    Material trunk=bark,crown=Tint(bark,.85f);
    trunk.stone=-1.f;crown.stone=-2.f;
    const U stem=p.Add(site,foot+Up(.5f*clear),{wood,clear,wood},trunk,pitch);
    const U top=p.Add(site,foot+pivot+Up(.5f*(peak-clear)),
                      {.67f*wood,peak-clear,.67f*wood},crown,pitch);
    tree.Trunk(stem,pivot,wood,phase);
    if(cypress)tree.Cypress(top,pivot,phase,wood,spread);
    else tree.Broad(top,pivot,phase,wood,spread);
}
} // namespace Gardens
