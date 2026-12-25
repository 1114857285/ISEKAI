// AI_NAV_CROWN_FRONTIER. A holding of one's own on the continent of Terava: fourteen
// cabins about a square with a notice board, fields, a well, a wood. The ground is the
// continent's own (Res/Frontier/terava.grid, 601 x 401 samples of 3.2 m, from the level
// of 2026-11-25), five times as wide and three times as high as on that table of a map.
// In metres; the board faces south, -Z.
namespace Frontier {
namespace {
constexpr float wide=5,tall=3,middleX=-29,middleZ=10;
struct Continent {
    static constexpr int nx=601,nz=401;
    std::vector<float> h;
    bool Load(){
        std::ifstream in("Res/Frontier/terava.grid",std::ios::binary);
        char head[36]{};
        h.resize(size_t(nx)*nz);
        return in.read(head,36)&&!std::memcmp(head,"TRVLHD01",8)&&in.read(reinterpret_cast<char*>(h.data()),std::streamsize(h.size()*4));
    }
    // Smooth between its samples: a facet of 16 m would show.
    float At(float x,float z) const {
        const float u=(middleX+x/wide+960)/3.2f,v=(middleZ+z/wide+640)/3.2f;
        const int i=int(std::floor(u)),j=int(std::floor(v));
        const auto w=[](float t,float* o){const float a=1-t;o[0]=a*a*a/6;o[1]=(4-6*t*t+3*t*t*t)/6;o[2]=(4-6*a*a+3*a*a*a)/6;o[3]=t*t*t/6;};
        float a[4],b[4],y=0;
        w(u-i,a);w(v-j,b);
        for(int q=0;q<4;++q)for(int p=0;p<4;++p)y+=a[p]*b[q]*h[size_t(std::clamp(i-1+p,0,nx-1))+size_t(nx)*std::clamp(j-1+q,0,nz-1)];
        return tall*y;
    }
};
float Ease(float a,float b,float x){const float t=std::clamp((x-a)/(b-a),0.f,1.f);return t*t*(3-2*t);}
float Wave(float x,float z){return std::sin(x*.043f+1.7f*std::sin(z*.021f))*std::cos(z*.037f+1.1f*std::sin(x*.017f));}
constexpr Material pole{{.215f,.130f,.070f},0,.90f,-3.f,.55f},plank{{.300f,.190f,.100f},0,.88f,-3.f,.55f},
    soil{{.088f,.054f,.030f},0,.97f,0,1.4f},paper{{.83f,.76f,.58f},0,.94f,-3.f,.5f},fieldstone{{.42f,.40f,.36f},0,.86f,1.f,2.4f};
}
float Lot(U k,U a,U b){return float(Fracture::Hash(k*a+b)&1023u)/1023.f;}
V StoneAt(U k){return {-46+70*Lot(k,53,3),0,84+26*Lot(k,97,1)};}
V TreeAt(U k){const float a=.38f+1.75f*Lot(k,77,5),r=74+118*Lot(k,131,9);return {r*std::sin(a),0,r*std::cos(a)};}
constexpr U stones=26,trees=130;
constexpr float boardZ=frontierBoard;      // before the northern row
// Rows of soil. What grows on them is Play::Grow's.
void Field(Plan& p,V at,float x,float z){
    const U site=p.SiteAt(Use::Garden,at,Gilding::None);
    const int rows=int(z/1.35f);
    for(int k=0;k<rows;++k){
        const V c{at.x,at.y+.05f,at.z-.5f*z+1.35f*(k+.5f)};
        p.Add(site,c,{x,.34f,.62f},soil,1.2f);
    }
}
void Fence(Plan& p,const Fracture::Heightfield& land,V a,V b){
    const U site=p.SiteAt(Use::Garden,(a+b)*.5f,Gilding::None);
    const float l=std::sqrt((b.x-a.x)*(b.x-a.x)+(b.z-a.z)*(b.z-a.z));const int n=std::max(1,int(l/2.6f+.5f));
    const bool x=std::abs(b.x-a.x)>std::abs(b.z-a.z);
    for(int k=0;k<=n;++k){
        V q=a+(b-a)*(float(k)/n);q.y=land.Sample(q.x,q.z);
        p.Add(site,q+V{0,.35f,0},{.16f,1.9f,.16f},pole,1.1f);
        if(k==n)break;
        V m=a+(b-a)*((k+.5f)/n);m.y=land.Sample(m.x,m.z);
        for(float y:{.55f,1.02f})p.Add(site,m+V{0,y,0},x?V{l/n-.16f,.13f,.08f}:V{.08f,.13f,l/n-.16f},plank,1.1f);
    }
}
Plan Make(){
    Plan p;
    Continent c;
    if(!c.Load())std::puts("[Frontier] Res/Frontier/terava.grid is missing");
    auto& t=p.terrain;
    t.lower={-1536,0,-1536};t.pitch=3;t.nx=t.nz=1024;
    t.heights.resize(size_t(t.nx)*t.nz);p.paving.assign(t.heights.size(),0.f);
    const float base=c.At(0,0)+60;             // the sea lies well below
    for(U j=0;j<t.nz;++j)for(U i=0;i<t.nx;++i){
        const float x=t.lower.x+3*i,z=t.lower.z+3*j,r=std::sqrt(x*x+z*z);
        const float y=c.At(x,z)+60+(1.3f*Wave(x,z)+.4f*Wave(3.1f*x,2.7f*z))*Ease(60,150,r);
        t.heights[i+size_t(t.nx)*j]=base+(y-base)*Ease(70,190,r);
        // Trodden: the street and the square.
        const float way=std::min(std::abs(x+1.5f*std::sin(z*.05f)),r<14?0.f:1e3f+r);
        p.paving[i+size_t(t.nx)*j]=0*way;
    }
    const auto on=[&](float x,float z){return V{x,t.Sample(x,z),z};};
    U key=7;
    for(const auto& [z,xs]:{std::pair<float,std::vector<float>>{17.f,{-28,-15,15,28}},{34.f,{-28,-15,15,28}},{-22.f,{-28,-15,15,28}},{-39.f,{-15,15}}})
        for(float x:xs)Timberwork::Cabin(p,on(x+1.2f*std::sin(key*2.1f),z+1.1f*std::cos(key*1.7f)),8.2f+.9f*float(key%3u),6.2f,900u+13u*key++);
    // The board: two posts, planks, a little roof, and what is pinned to it.
    {
        const V at=on(0,boardZ);
        const U site=p.SiteAt(Use::Garden,at,Gilding::None);
        for(float x:{-1.55f,1.55f})p.Add(site,at+V{x,1.05f,0},{.2f,3.3f,.2f},pole,1.1f);
        const U host=p.Add(site,at+V{0,1.62f,0},{2.9f,1.5f,.12f},plank,1.f);
        p.Add(site,at+V{0,2.78f,0},{3.7f,.14f,.95f},pole,1.1f);
        for(int k=0;k<3;++k)p.Trim(host,at+V{-.95f+.93f*k,1.62f+.10f*std::sin(k*2.f),-.075f},{.62f,.82f-.08f*k,.02f},paper,{0,0,.05f*std::sin(k*3.f+1)});
    }
    // A well, in the square's corner.
    {
        const V at=on(-7.5f,-3.5f);
        const U site=p.SiteAt(Use::Garden,at,Gilding::None);
        for(float s:{-1.f,1.f}){
            p.Add(site,at+V{s*.85f,.3f,0},{.35f,1.3f,2.05f},fieldstone,.7f);p.Add(site,at+V{0,.3f,s*.85f},{1.35f,1.3f,.35f},fieldstone,.7f);
            p.Add(site,at+V{s*.85f,1.75f,0},{.16f,1.6f,.16f},pole,1.1f);
        }
        p.Add(site,at+V{0,2.62f,0},{2.3f,.14f,1.7f},plank,1.f);
    }
    // The yard: rails on three sides, a roof over the food, a bench.
    {
        const U site=p.SiteAt(Use::Garden,on(yardAt.x,yardAt.z),Gilding::None);
        const auto pole_=[&](float x,float z,float tall,float w){const V q=on(yardAt.x+x,yardAt.z+z);p.Add(site,q+V{0,.5f*tall-.3f,0},{w,tall+.6f,w},pole,1.1f);};
        const auto rail=[&](float x0,float z0,float x1,float z1){const V a=on(yardAt.x+x0,yardAt.z+z0),b=on(yardAt.x+x1,yardAt.z+z1);for(float y:{.45f,.95f})p.Add(site,(a+b)*.5f+V{0,y,0},{std::abs(x1-x0)+.1f,.13f,std::abs(z1-z0)+.1f},plank,1.1f);};
        for(float x:{-6.4f,-2.1f,2.1f,6.4f})pole_(x,3.1f,x<-2?2.5f:1.35f,.16f);
        for(float x:{-6.4f,-2.75f})pole_(x,-1.3f,3.1f,.16f);
        pole_(6.4f,-.6f,1.35f,.16f);
        rail(-6.3f,3.1f,-2.2f,3.1f);rail(-2.f,3.1f,2.f,3.1f);rail(2.2f,3.1f,6.3f,3.1f);rail(6.4f,-.5f,6.4f,3.f);rail(-6.4f,-1.2f,-6.4f,3.f);
        for(int k=0;k<6;++k){const V q=on(yardAt.x-4.55f,yardAt.z-1.75f+.95f*k);p.Add(site,q+V{0,3.22f-.125f*k,0},{4.6f,.12f,1.0f},plank,1.1f);}
        const V bench=on(yardAt.x+8.6f,yardAt.z+.4f);
        p.Add(site,bench+V{0,.86f,0},{2.2f,.12f,.85f},plank,1.f);
        for(float x:{-.95f,.95f})p.Add(site,bench+V{x,.35f,0},{.14f,.9f,.7f},pole,1.f);
    }
    // The northern slope: stones with rust in them.
    for(U k=0;k<stones;++k){
        const float a=float(Fracture::Hash(k*53u+3u)&1023u)/1023.f,b=float(Fracture::Hash(k*97u+1u)&1023u)/1023.f,s=.7f+1.9f*a*b;
        const V at=on(StoneAt(k).x,StoneAt(k).z);
        const U site=p.SiteAt(Use::Garden,at,Gilding::None);
        p.Add(site,at+V{0,.25f*s,0},{1.5f*s,1.1f*s,1.2f*s},{k%3?V{.34f,.17f,.10f}*(.8f+.4f*b):V{.30f,.29f,.27f},0,.93f,1.f,2.9f},.8f);
    }
    for(const auto& at:{V{-56,0,14},V{-56,0,-12},V{56,0,16},V{56,0,-10}}){
        const V q=on(at.x,at.z);
        Field(p,q,17,19);
        Fence(p,t,{q.x-9.6f,0,q.z-10.8f},{q.x+9.6f,0,q.z-10.8f});
    }
    for(U k=0;k<trees;++k){
        // Woods to the north and east, thinner towards the village.
        const V at=TreeAt(k);
        Gardens::Tree(p,on(at.x,at.z),7.f+5.f*float((k*7)%5)/4.f,611u+k,k%5==2);
    }
    std::printf("[Frontier] ground %.1f m, sites=%zu masses=%zu details=%zu\n",base,p.sites.size(),p.masses.size(),p.detail.size());
    return p;
}
} // namespace Frontier
std::vector<V> FrontierMarks(unsigned what){
    std::vector<V> out;
    for(U k=0;k<(what?Frontier::stones:Frontier::trees);++k)out.push_back(what?Frontier::StoneAt(k):Frontier::TreeAt(k));
    return out;
}
