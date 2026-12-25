// AI_NAV_CROWN_BASIN. Heights and building sites are authored in the same
// world metres. All relief inside the boundary participates in soil edits.
namespace Basin {
float Ease(float a,float b,float x){
    float t=std::clamp((x-a)/(b-a),0.f,1.f);
    return t*t*(3.f-2.f*t);
}
float Noise(float x,float z){
    const int i=int(std::floor(x)),j=int(std::floor(z));
    auto value=[](int a,int b){
        return float(Fracture::Hash(U(a)*713851u+U(b)*544571u+701u)&65535u)/65535.f;
    };
    const float u=Ease(0,1,x-i),v=Ease(0,1,z-j);
    return ((1-u)*value(i,j)+u*value(i+1,j))*(1-v)+((1-u)*value(i,j+1)+u*value(i+1,j+1))*v;
}
// The processional grade is a succession of shelves. The shoulder paths
// wander across the slope, but the throat of each gate is kept walkable.
constexpr float citadel=452.f,west=334.f,east=308.f;
constexpr float terrace=26.f,gate=37.f,wallZ=-790.f;
constexpr float bell=250.f,watch=403.f;
constexpr float rear=337.f;
float Grade(float z){
    return gate+62.f*Ease(-755,-625,z)+53.f*Ease(-651,-468,z)
        +51.f*Ease(-487,-279,z)+55.f*Ease(-210,11,z)
        +105.f*Ease(-16,151,z)+89.f*Ease(134,253,z);
}
float Avenue(float z){
    const float arc=z<-230?std::clamp((z+790)/560.f,0.f,1.f):std::clamp((z+230)/476.f,0.f,1.f);
    const float u=std::sin(arc*3.14159265f);
    return z<-230?17*u*u:-16*u*u;
}
float Shoulder(float x,float z) {
    float a=std::abs(x);
    float y=Grade(z);
    y-=75.f*Ease(300,802,a)*Ease(-510,473,z);
    y-=38.f*Ease(580,845,z);
    y+=26.f*Ease(620,880,a)*(1-Ease(-565,122,z));
    return y;
}
float Elevation(float x,float z) {
    const float a=std::abs(x);
    const float n=Noise(x/204,z/154),m=Noise(x/59+13,z/62);
    const float q=Noise(x/23,z/23);
    const float porch=Ease(-900,-801,z);
    const float road=1-Ease(17,55,std::abs(x-Avenue(z)));
    const float brook=Ease(-1244,-1151,z)*(1-Ease(-927,-838,z));
    const float approach=Ease(94,315,a+(n-.45f)*74)*(1-Ease(-1015,-811,z));
    const float south=terrace+11*porch-(65.f-11*n)*brook
        +approach*(45.f+77*n+21*(m-.5f))+40.f*approach*Ease(440,677,a)
        +(.25f+.75f*Ease(0,405,a))*(40*(n-.5f)+18*(m-.5f)+5*(q-.5f));
    const float u=z+Ease(-769,-510,z)*(49*(n-.5f)+21*(m-.5f)+x*.058f);
    float y=Shoulder(x,u);
    const float bank=Ease(-782,-654,z);
    y+=bank*((n-.5f)*52.f+(m-.5f)*12.f+(q-.5f)*2.4f);
    // Steep tributaries separate the hill courts. Secondary terraces
    // rise into the buttresses instead of meeting a level perimeter.
    auto landform=[&](float a0,float b0,float dx,float dz,float skew){
        return 1-Ease(.17f,1,std::hypot((x-a0+skew*(z-b0))/dx,(z-b0)/dz));
    };
    y+=bank*(84*landform(-362,-464,205,289,.57f)
        +54*landform(252,-551,170,183,-.52f)
        -73*landform(509,-423,89,197,.27f)
        -127*landform(-188,-56,124,276,-.125f)
        -95*landform(-220,60,153,172,-.216f)
        -112*landform(505,188,154,187,.143f)
        +87*landform(228,48,151,206,.09f)
        +123*landform(-692,378,195,328,-.4f)
        +94*landform(681,365,161,291,.67f)
        -97*landform(483,543,123,204,-.37f));
    // Broken flanks carry two districts at different heights. The long
    // west/east bridge joins them over a much lower central avenue.
    const float shelf=1-Ease(40,154,std::abs(z+230));
    y+=shelf*69.f*Ease(235,486,a);
    y+=(Grade(z)-y)*road;
    y=south+(y-south)*Ease(-865,-767,z);
    // The upper edge of the settlement follows two unrelated watersheds.
    // Leave the southern approach, inner streets and north gate untouched.
    const float headland=a-(804.f+60.f*(n-.5f)+16.f*(m-.5f)+39.f*(1-Ease(-1080,-655,z)));
    const float flank=Ease(0,263,headland);
    const float retreat=Ease(911,1455,z-87*n-41*m);
    const float rim=flank+(1-flank)*retreat;
    if(rim<=0)return y;

    // Survey lines in metres: distance north, unsigned easting, crest height.
    // Profile corners remain sharp. Short saddles separate the connected peaks.
    struct Station { float north,across,level; };
    static constexpr Station left[]={
        {-1700,1410,133},{-1268,1340,247},{-967,1190,188},{-724,1260,402},
        {-566,1197,526},{-388,1298,369},{-180,1361,743},{-82,1273,567},
        {112,1183,922},{202,1144,729},{329,1192,994},{377,1197,927},
        {430,1220,1198},{515,1294,1045},{650,1326,785},{787,1228,966},
        {978,1270,651},{1196,1356,794},{1720,1570,356}
    };
    static constexpr Station right[]={
        {-1700,1480,258},{-1215,1376,291},{-886,1282,182},{-650,1254,406},
        {-442,1165,540},{-281,1264,354},{-120,1366,387},{85,1452,585},
        {220,1348,395},{406,1307,697},{511,1215,609},{616,1249,817},
        {664,1275,727},{733,1287,947},{861,1355,753},{1084,1411,823},
        {1278,1365,538},{1720,1517,264}
    };
    const Station* line=x<0?left:right;
    const float anchor=x<0?std::abs(a-1220)+std::abs(z-430):
        std::min(std::abs(a-1165)+std::abs(z+442),std::abs(a-1287)+std::abs(z-733));
    const float distort=Ease(0,86,anchor);
    const float along=std::clamp(z+distort*(69*(n-.5f)+21*(q-.5f)),-1700.f,1720.f);
    const float across=a+distort*(45*(m-.5f)+11*(q-.5f));
    const Station* above=line+1;
    while(above->north<along)++above;
    const auto& below=above[-1];
    const float fraction=(along-below.north)/(above->north-below.north);
    const float axis=below.across+fraction*(above->across-below.across);
    const float crest=below.level+fraction*(above->level-below.level);

    // Broad apron, abrupt scarp, then a narrower broken crest. Interior
    // scree runs into the outer wards. Outward shoulders continue off-map.
    const float width=across<axis?axis-797+95*(n-.5f):573+88*m;
    const float r=std::abs(across-axis)/width;
    const float skirt=1-Ease(.25f,1.09f,r);
    const float cliff=1-Ease(.186f,.49f,r+distort*.086f*(q-.5f));
    const float cap=std::max(0.f,1-r/.34f);
    const float rolling=24+112*n+34*m+11*q;
    const float base=y+(rolling-y)*retreat;
    float mountain=base+(crest-base)*(.34f*skirt+.40f*cliff+.26f*cap);

    // A few oblique spurs cross the main strike and open a chain of
    // hanging valleys. Their free ends taper into the neighbouring grade.
    auto fork=[&](Station start,Station end,float slope) {
        const float dx=end.across-start.across,dz=end.north-start.north;
        const float ux=across-start.across,uz=along-start.north;
        const float t=std::clamp((ux*dx+uz*dz)/(dx*dx+dz*dz),0.f,1.f);
        const float d=std::sqrt((ux-t*dx)*(ux-t*dx)+(uz-t*dz)*(uz-t*dz));
        mountain=std::max(mountain,start.level+(end.level-start.level)*t-slope*d);
    };
    if(x<0){
        fork({419,1224,1137},{134,952,456},2.75f);
        fork({-185,1353,724},{-406,999,271},1.84f);
        fork({801,1251,923},{1099,916,303},2.18f);
    }else{
        fork({743,1296,909},{474,974,462},2.64f);
        fork({-458,1170,506},{-622,942,162},1.97f);
        fork({53,1467,532},{266,1008,367},1.64f);
    }
    float rib=0,scale=1;
    float fx=across*.0057f+n*.36f,fz=along*.0093f+m*.18f;
    for(int i=0;i<4;++i){
        const float k=1.f-std::abs(Noise(fx,fz)*2-1);
        rib+=(k*k-.44f)*scale;
        scale*=.46f;
        const float b=fx;
        fx=1.59f*fx+1.41f*fz+7;
        fz=-1.41f*b+1.59f*fz;
    }
    mountain+=distort*(rib*(11+.105f*std::abs(mountain-base))+24*(m-.5f)+5*(q-.5f));
    const float hillside=rolling+(mountain-rolling)*(flank/rim);
    return y+(hillside-y)*rim;
}
void Pad(Plan& p,float x,float z,float w,float d,float y,float shoulder) {
    auto& t=p.terrain;
    auto lo=[&](float s,float base){return std::clamp(int((s-shoulder-base)/t.pitch),0,int(t.nx));};
    auto hi=[&](float s,float base){return std::clamp(int((s+shoulder-base)/t.pitch)+1,0,int(t.nx));};
    int x0=lo(x-.5f*w,t.lower.x),x1=hi(x+.5f*w,t.lower.x);
    int z0=lo(z-.5f*d,t.lower.z),z1=hi(z+.5f*d,t.lower.z);
    for(int j=z0;j<z1;++j)for(int i=x0;i<x1;++i){
        const float a=std::max(0.f,std::abs(t.lower.x+i*t.pitch-x)-w*.5f);
        const float b=std::max(0.f,std::abs(t.lower.z+j*t.pitch-z)-d*.5f);
        float& h=t.heights[i+j*t.nx];
        h=y+(h-y)*Ease(0.f,shoulder,std::sqrt(a*a+b*b));
    }
}
// The structural spans, their landings and the two cuts into the banks all
// use these same stations. Heights are finished deck elevations, not pier feet.
struct Gallery { float x0,x1,z,level,width; int spans; };
constexpr Gallery galleries[]={
    {-319,-62,-55,bell,15,3},
    {-320,-56,31,306,19,3},
    {342,662,201,374,22,4}
};

// Stamp only the affected grid vertices. No permanent floor is layered over
// the soil. The player, destructive edits and the street shader share it.
template<class F>
void RoadPatch(Plan& p,float left,float right,float nearZ,float farZ,F stamp){
    auto& t=p.terrain;
    const int x0=std::max(0,int((left-t.lower.x)/t.pitch));
    const int x1=std::min(int(t.nx)-1,int((right-t.lower.x)/t.pitch)+1);
    const int z0=std::max(0,int((nearZ-t.lower.z)/t.pitch));
    const int z1=std::min(int(t.nz)-1,int((farZ-t.lower.z)/t.pitch)+1);
    for(int j=z0;j<=z1;++j)for(int i=x0;i<=x1;++i){
        const U index=i+j*t.nx;
        float pavement=stamp(t.lower.x+i*t.pitch,t.lower.z+j*t.pitch,t.heights[index]);
        if(!p.paving.empty())p.paving[index]=std::max(p.paving[index],pavement);
    }
}
void Banks(Plan& p){
    for(auto g:galleries){
        const float half=.5f*g.width;
        RoadPatch(p,g.x0-19,g.x1+19,g.z-half-11,g.z+half+11,[&](float x,float z,float& h){
            const float along=std::min(x-g.x0,g.x1-x);
            const float side=std::abs(z-g.z);
            const float edge=1-Ease(half+2,half+10,side);
            // Keep a footprint under the sill. Slightly recess earth under
            // the deck to prevent coplanar flashes. Beyond the first pier
            // carve only the obstructing rock, never fill the ravine.
            const float lip=g.level-.075f*Ease(-5,0,along);
            const float drop=Ease(5,33,along);
            const float cut=std::min(h,lip-42*drop);
            const float target=lip+(cut-lip)*Ease(5,22,along);
            h+=(target-h)*edge*Ease(-18,-12,along);
            return (1-Ease(half-1,half+2,side))*Ease(-18,-12,along)*(1-Ease(0,5,along));
        });
    }
}
void FinishRoads(Plan& p){
    // House plots flatten their own ground. Reconcile the approaches after
    // the last foundation and before planting trees, never during play.
    const auto path=[&](V a,V b,float half){
        const float dx=b.x-a.x,dz=b.z-a.z,margin=half+6;
        RoadPatch(p,std::min(a.x,b.x)-margin,std::max(a.x,b.x)+margin,
                  std::min(a.z,b.z)-margin,std::max(a.z,b.z)+margin,[&](float x,float z,float& h){
            const float u=std::clamp(((x-a.x)*dx+(z-a.z)*dz)/(dx*dx+dz*dz),0.f,1.f);
            const float d=std::hypot(x-a.x-u*dx,z-a.z-u*dz);
            const float target=a.y+(b.y-a.y)*Ease(0,1,u);
            h+=(target-h)*(1-Ease(half,margin,d));
            return 1-Ease(half-2,half+1,d);
        });
    };
    const auto& low=galleries[0];
    const auto& high=galleries[1];
    // Bell square and the lower gallery meet the avenue on its 250 m contour.
    path({-337,bell,-98},{-337,bell,low.z},9);
    path({-337,bell,low.z},{low.x0,bell,low.z},9);
    path({low.x1,bell,low.z},{-44,bell,low.z},9);
    path({-44,bell,low.z},{-30,Grade(-42),-42},8);
    path({-30,Grade(-42),-42},{Avenue(-42),Grade(-42),-42},8);
    // The upper road turns uphill before reaching the axial paving. At
    // the opposite end it climbs 28 m along the edge of the academy court.
    path({-401,west,high.z},{-401,west,54},9);
    path({-334,high.level,high.z},{high.x0,high.level,high.z},10);
    path({-401,west,high.z},{-334,high.level,high.z},10);
    path({high.x1,high.level,high.z},{-43,high.level,high.z},10);
    path({-43,high.level,high.z},{-43,high.level,53},9);
    path({-43,high.level,53},{-31,Grade(63),63},8);
    path({-31,Grade(63),63},{Avenue(63),Grade(63),63},8);
    const auto& e=galleries[2];
    for(float end:{e.x0-18,e.x1+18}){
        path({end,e.level,e.z-21},{end,e.level,e.z+21},9);
        path({end-12,e.level,e.z},{end+12,e.level,e.z},10);
    }
    Banks(p);
    // The gilded inlay in crown_ground is 14.5 m either side of Avenue.
    // Reserve one more terrain cell so the edge triangles never climb a pad.
    RoadPatch(p,-43,44,-755,344,[](float x,float z,float& h){
        const float side=std::abs(x-Avenue(z));
        const float join=Ease(-755,-741,z)*(1-Ease(330,344,z));
        // The two streets run side by side for 22 m below the upper
        // junction. Confine this shoulder to the strip between them.
        const float ledge=x<0?Ease(10,24,z)*(1-Ease(49,63,z)):0.f;
        h+=(Grade(z)-h)*(1-Ease(18,27-4*ledge,side))*join;
        return (1-Ease(14,17,side))*join;
    });
}
void Ground(Plan& p) {
    auto& t=p.terrain;
    t.lower={-1536,0,-1536};t.pitch=3;
    t.nx=t.nz=1024;
    t.heights.resize(t.nx*t.nz);
    for(U z=0;z<t.nz;++z)for(U x=0;x<t.nx;++x)
        t.heights[x+t.nx*z]=Elevation(t.lower.x+x*t.pitch,t.lower.z+z*t.pitch);
    Pad(p,0,-1317,169,185,terrace,41);
    Pad(p,0,-859,75,25,terrace,34);
    Pad(p,0,wallZ,1288,57,gate,43);
    Pad(p,0,860,1290,98,rear,80);
    for(float s:{-1.f,1.f}){
        Pad(p,s*656,wallZ,65,60,gate,39);
        Pad(p,s*656,860,65,64,rear,44);
        Pad(p,s*546,-230,87,76,263,54);
    }
    Pad(p,-470,160,277,224,west,54);
    Pad(p,505,18,246,200,east,54);
    Pad(p,-306,-132,106,97,bell,36);
    Pad(p,392,385,137,154,watch,42);
    // The upper courts are inset into four different shoulders. Preserve
    // the rock gullies between the sanctum, the observatory and the cloister.
    Pad(p,0,488,427,413,citadel,50);
    Pad(p,0,257,363,70,citadel-13,27);
    Pad(p,0,294,89,67,citadel,28);
    for(float sign:{-1.f,1.f})Pad(p,sign*234,472,67,334,citadel-24,52);
    Pad(p,-363,31,51,52,west,24);
    Pad(p,-53,31,24,42,306,13);
    Pad(p,-308,-55,45,40,250,31);
    Pad(p,-53,-55,46,40,250,31);
    Pad(p,347,201,70,77,374,34);
    Pad(p,667,201,61,73,374,40);
    Banks(p); // Seat the real piers in the already cut banks.
}
} // namespace Basin
