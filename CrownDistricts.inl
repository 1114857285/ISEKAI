// AI_NAV_CROWN_NEIGHBOURHOODS. Walk each street in frontage metres,
// reserving civic compounds before individual shops. The direction, depth
// and age of each street determine which lots fit its irregular shoulders.
namespace Districts {
using namespace Temple;
struct Streets {
    static constexpr int n=128;
    std::vector<std::vector<Box>> lots;
    U rng=53134,homes=0,manors=0;
    Plan& p;
    static int Bin(float x){return std::clamp(int(std::floor(x/24.f))+n/2,0,n-1);}
    bool Lot(Box b,bool write){
        for(int z=Bin(b.lo.z);z<=Bin(b.hi.z);++z)for(int x=Bin(b.lo.x);x<=Bin(b.hi.x);++x){
            auto& column=lots[z*n+x];
            if(write)column.push_back(b);
            else for(const auto& old:column)if(old.Intersects(b))return false;
        }
        return true;
    }
    static Box Plot(float x,float z,float w,float d){
        return {{x-.5f*w,-300,z-.5f*d},{x+.5f*w,1550,z+.5f*d}};
    }
    explicit Streets(Plan& plan):lots(n*n),p(plan){
        p.paving.resize(p.terrain.heights.size());
        // Leave a landing and turning space for each level of the west viaduct.
        Lot(Plot(-356,31,116,37),true);
        Lot(Plot(-330,-64,62,52),true);
        Lot(Plot(-40,-55,48,33),true);
        Lot(Plot(-42,46,42,65),true);
        for(const auto& m:p.masses){
            const V c=m.shape.Center(),s=m.shape.Span();
            Lot(Plot(c.x,c.z,s.x+1.7f,s.z+1.7f),true);
        }
        Lot(Plot(0,478,565,520),true);
        Lot(Plot(-470,160,285,242),true);
        Lot(Plot(505,18,257,209),true);
        Lot(Plot(0,-575,69,1670),true);
        Lot(Plot(-181,-22,262,154),true);
        Lot(Plot(500,202,386,98),true);
        Lot(Plot(0,-230,1150,48),true);
        Lot(Plot(-306,-132,101,94),true);
        Lot(Plot(392,385,124,136),true);
        Lot(Plot(0,-790,1260,72),true);
        Lot(Plot(0,855,1320,74),true);
    }
    float Pick01(){rng=Fracture::Hash(rng+471u);return float(rng&65535u)/65535.f;}
    // Pavement follows the surveyed street, plaza or garden edge. Its
    // mask lives on the same triangle lattice as the cuttable hillside.
    void Pave(float x,float z,float width,float depth,float strength=1.f){
        const auto& t=p.terrain;
        float h=.5f*width,k=.5f*depth;
        int x0=std::max(0,int((x-h-4-t.lower.x)/t.pitch)),x1=std::min(int(t.nx)-1,int((x+h+4-t.lower.x)/t.pitch));
        int z0=std::max(0,int((z-k-4-t.lower.z)/t.pitch)),z1=std::min(int(t.nz)-1,int((z+k+4-t.lower.z)/t.pitch));
        for(int j=z0;j<=z1;++j)for(int i=x0;i<=x1;++i){
            const float a=std::max(0.f,std::abs(t.lower.x+i*t.pitch-x)-h);
            const float b=std::max(0.f,std::abs(t.lower.z+j*t.pitch-z)-k);
            float& amount=p.paving[i+t.nx*j];
            amount=std::max(amount,strength*(1-Basin::Ease(0,4.f,std::sqrt(a*a+b*b))));
        }
    }
    void Walk(V a,V b,float width,float strength=1.f){
        int n0=std::max(1,int(std::ceil(std::hypot(b.x-a.x,b.z-a.z)/2.2f)));
        for(int i=0;i<=n0;++i){
            V q=a+(b-a)*(float(i)/n0);
            Pave(q.x,q.z,width,width,strength);
        }
    }
    // On a hillside the front of the podium often overhangs the lower lane.
    // Carry the jutting floor on a fan of actual pillars down to that lane.
    void Veranda(float x,float z,float w,float d,U site){
        const V seat=p.sites[site].centre;
        const float front=z-d*.5f;
        float depth=p.terrain.Sample(x,front-12.f);
        if(seat.y-depth<4.5f)return;
        const float lip=front-6.7f;
        U deck=Block(p,site,{x,seat.y-1.5f,lip+2},w+2.f,1.5f,10.5f,limestone,3.5f);
        p.Trim(deck,{x,seat.y-.7f,lip-3.45f},{w+3.f,.8f,.71f},electrum);
        const int count=std::max(2,int(w/10.f));
        float bay=(w-3)/count;
        for(int k=0;k<=count;++k){
            const float a=x+bay*(k-count*.5f);
            const float floor=p.terrain.Sample(a,lip-1.8f)-1.61f;
            const float h=seat.y-floor-1.5f;
            if(h>1.f){
                U col=Block(p,site,{a,floor,lip-1.8f},2.36f,h,2.89f,plaster,3.2f);
                p.Trim(col,{a,floor+.49f*h,lip-3.28f},{1.27f,h*.95f,.62f},blue);
                p.Trim(col,{a,floor+.52f*h,lip-3.62f},{.36f,h*.87f,.18f},gold);
                p.Trim(col,{a,floor+.91f*h,lip-1.85f},{3.44f,1.21f,4.5f},limestone);
                for(float dir:{-1.f,1.f}){
                    if((dir<0&&k==0)||(dir>0&&k==count))continue;
                    p.Trim(col,{a+dir*bay*.253f,floor+h-bay*.152f,lip-1.82f},
                        {bay*.61f,1.11f,3.74f},limestone,{0,0,.51f*dir});
                }
            }
            p.Trim(deck,{a,seat.y+.76f,lip-2.5f},{1.16f,1.83f,1.16f},brass);
            if(k<count&&std::abs(a+bay*.5f-x)>3.f){
                p.Trim(deck,{a+bay*.5f,seat.y+.93f,lip-2.5f},{bay,.31f,.59f},gold);
                p.Trim(deck,{a+bay*.5f,seat.y+.44f,lip-2.5f},{bay,.84f,.31f},limestone);
            }
        }
    }
    bool Estate(float x,float z,float w,float d,float h,int type){
        auto b=Plot(x,z,w+10,d+11);
        if(!Lot(b,false))return false;
        Lot(b,true);Pick01();
        const U site=U(p.sites.size());
        Civic::Landmark(p,x,z,w,d,h,rng,type);
        Pave(x,z,w+11,d+16);
        Veranda(x,z,w,d,site);
        ++manors;return true;
    }
    #include "CrownTerraces.inl"
    void Seats(){
        // Near the gate a staggered entrance, rather than a mirrored pair.
        Estate(-152,-639,94,55,115,0); Estate(206,-603,64,59,152,1);
        Estate(423,-639,88,52,117,2); Estate(-474,-588,95,67,157,1);
        Estate(-349,-448,111,74,183,2); Estate(133,-412,95,65,123,0);
        Estate(553,-369,69,52,165,1);Estate(-706,-384,109,82,128,0);
        Estate(356,-288,68,48,116,2);
        Estate(-147,-166,86,48,137,0); Estate(-526,-83,92,82,201,1);
        Estate(259,17,90,67,166,1); Estate(91,-113,64,45,99,3);
        Estate(-193,130,123,82,174,2); Estate(110,150,101,74,121,0);
        Estate(-644,402,111,81,218,0); Estate(686,340,102,74,143,2);
        Estate(579,622,83,93,140,0); Estate(-353,629,78,64,115,2);
        // The road continues outside the curtain. Leave the central
        // chasm itself open to the light and a long approach to the gate.
        Estate(342,-1059,73,62,96,3); Estate(-510,-966,93,48,125,0);
        Estate(918,-344,62,52,91,2); Estate(-906,-18,57,75,142,1);
        Estate(-217,934,61,42,84,4); Estate(253,945,68,46,77,2);
        CliffStreets();
        for(int i=0;i<242&&manors<55;++i){
            const float x=(Pick01()-.5f)*1509,z=Pick01()*1490.f-718.f;
            const float w=32+Pick01()*34,d=26+Pick01()*26;
            if((std::abs(x)>608&&std::abs(z)>505)||std::abs(z+230)<73)continue;
            if(std::abs(x)<119&&z<-112)continue;
            Estate(x,z,w,d,46+Pick01()*52,Pick01()<.42f?4:3);
        }
    }
    float SpanHeight(float x,float z,float rx,float rz){
        const auto& t=p.terrain;
        const float y=t.Sample(x,z);
        float diff=0;
        for(float a:{-rx,rx})for(float b:{-rz,rz})diff=std::max(diff,std::abs(y-t.Sample(x+a,z+b)));
        return diff;
    }
    bool Home(float x,float z,float w,float d,int door,float margin){
        const float width=door%2?d:w,depth=door%2?w:d;
        if(homes>=1430||std::abs(x)>1020||z<-1310||z>1076)return false;
        Box b=Plot(x,z,width+margin,depth+margin);
        if(!Lot(b,false)||SpanHeight(x,z,width*.51f,depth*.51f)>6.6f)return false;
        const float y=std::round(p.terrain.Sample(x,z)*2.f)*.5f;
        Lot(b,true);
        Basin::Pad(p,x,z,width+6.15f,depth+6.15f,y,5.5f);
        Dwelling(p,{x,y,z},w,d,door,rng,(x<0)^(z>356));
        Pave(x,z,width+3.7f,depth+4.2f,.94f);
        ++homes;
        return true;
    }
    // Walk the two sides of an arc independently. Frontage is measured
    // along the curve. Short, tight runs alternate with garden setbacks.
    void Lane(V centre,float radius,float a,float b,float street,bool bazaar,bool both=true){
        const float length=radius*(b-a);
        for(float side:{-1.f,1.f}){
            if(!both&&side<0)continue;
            float curb=Pick01()*8.f;
            int group=0;
            while(curb<length-6){
                if(!group){
                    if(curb>0)curb+=6.f+22.f*Pick01();
                    group=2+int(Pick01()*6);
                }
                const float type=Pick01()+(bazaar?-.16f:.08f);
                const float w=type<.25f?7.8f+4.3f*Pick01():type<.57f?12+5*Pick01():16+9.6f*Pick01();
                const float d=type<.25f?14.f+8.7f*Pick01():type>.68f?8.5f+6.f*Pick01():13+10.f*Pick01();
                const float angle=a+(curb+w*.5f)/radius;
                const V normal=Vector(angle)*side;
                const int face=std::abs(normal.z)>std::abs(normal.x)?(normal.z>0?0:2):(normal.x>0?3:1);
                const float setback=street*.5f+d*.5f+(bazaar?1.8f:8.4f)*Pick01();
                const V front=centre+Vector(angle)*radius;
                const V pos=front+normal*setback;
                const float gap=3.85f+(bazaar?2.f:7.2f)*Pick01();
                bool placed=Home(pos.x,pos.z,w,d,face,gap);
                if(!placed&&w>12){
                    const V alt=pos+normal*4.4f;
                    placed=Home(alt.x,alt.z,8.f+3.8f*Pick01(),d,face,4.4f);
                }
                if(placed){
                    Walk(pos,front,3.3f,.976f);
                    const float slice=.69f*w/radius;
                    const auto r=std::min(street*.63f,8.1f);
                    Walk(centre+Vector(angle-slice)*radius,centre+Vector(angle+slice)*radius,r,.889f);
                }
                curb+=placed?(w+gap)*1.04f:9+4*Pick01();
                --group;
            }
        }
    }
    void Suburbs(){
        // The outer valley has its own receiving road to each shrine.
        for(float sign:{-1.f,1.f}){
            auto road=[&](float u){
                float z=-1310+438*u+48*std::sin(5.86f*u);
                return V{sign*(32.f+738*u),0,z};
            };
            for(int j=0;j<40;++j){
                const V a=road(j/40.f),b=road((j+1)/40.f);
                Walk(a,b,10);
                if(j%2==0)Lot(Plot(a.x,a.z,14,13),true);
            }
        }
        Lane({-648,0,-1532},491,-.034f,1.41f,14.f,true);
        Lane({676,0,-1487},447,-1.362f,.248f,9.f,true);
        Lane({413,0,-1361},384,-.448f,1.42f,13.f,false);
        Lane({-350,0,-1360},238,-1.28f,.728f,14.f,true);
        Lane({-522,0,-1391},470,-.695f,.67f,13.f,false);
        Lane({-180,0,945},157,-1.6f,2.41f,13.f,true);
        Lane({305,0,956},103,-1.68f,1.59f,14.f,false);
        Lane({-322,0,-88},592,-2.23f,-.78f,9.f,false);
        Lane({319,0,42},609,.768f,2.31f,8.f,true);
    }
    void Orchard(){
        U trees=0;
        auto plant=[&](float x,float z,float h,bool cypress,bool reserved=false){
            float dim=h*(cypress?.256f:.603f)+.82f;
            auto plot=Plot(x,z,dim,dim);
            if((!reserved&&!Lot(plot,false))||SpanHeight(x,z,dim*.34f,dim*.34f)>9.7f||trees>=1690)return;
            auto y=p.terrain.Sample(x,z);
            if(!reserved){
                auto& t=p.terrain;
                U ix=U((x-t.lower.x)/t.pitch+.5f),iz=U((z-t.lower.z)/t.pitch+.5f);
                if(p.paving[ix+t.nx*iz]>.65f)return;
            }
            Lot(plot,true);
            Gardens::Tree(p,{x,y,z},h,rng,cypress);
            ++trees;
        };
        // Procession groves cluster at stairs and withdraw at crossings.
        for(float s:{-1.f,1.f}){
            for(float z=-729.f;z<195;z+=7+14*Pick01()){
                if(std::abs(z+230)<39)continue;
                if(s<0&&(std::abs(z+42)<14||std::abs(z-63)<14))continue;
                const float x=Basin::Avenue(z)+s*(20+5*Pick01());
                if(std::abs(x)>30)continue;
                plant(x,z,15+13*Pick01(),Pick01()>.63f,true);
                if(Pick01()<.64f&&std::abs(x+s*4.8f)<29)plant(x+s*4.8f,z+4.f,8+9*Pick01(),false,true);
            }
            for(float z=-1385;z<-1237;z+=12+7*Pick01()){
                for(float j:{0.f,1.f,2.f})plant(s*(51+15*j+6*Pick01()),z+3*Pick01(),16+15*Pick01(),j==1);
            }
        }
        // Cluster the tall gardens at the feet of the lower arcades.
        // A building or a pavement mask always gets the site first.
        for(int k=0;k<183;++k){
            const float x=1131*Pick01()-563,z=-741+652*Pick01();
            for(int j=0;j<12;++j)
                plant(x+32*Pick01(),z+18*Pick01(),10.5f+18*Pick01(),j%5==0);
        }
        const auto sites=p.sites.size();
        for(size_t i=0;i<sites;++i){
            const auto site=p.sites[i];
            if(site.use!=Use::Hall&&site.use!=Use::Crown)continue;
            for(int n0=0;n0<15;++n0){
                const float angle=2*pi*Pick01();
                const auto a=site.centre+Vector(angle)*(30.f+38.f*Pick01());
                plant(a.x,a.z,9+16*Pick01(),Pick01()<.4f);
            }
        }
        for(int k=0;k<605;++k){
            const float x=1810*Pick01()-905,z=-1307+2260*Pick01();
            for(int j=0;j<11;++j)
                plant(x+41*Pick01(),z+27*Pick01(),8.f+15*Pick01(),j%6==0);
        }
        std::printf("[Groves] trees=%u\n",trees);
    }
    void Inner(){
        // Cloth market, ivory road, guild steps, bell square, palace garden.
        Lane({-191,0,-323},385,2.64f,4.86f,12,true);
        Lane({190,0,-452},261,1.7f,3.809f,11,true);
        Lane({342,0,-512},177,-.91f,3.953f,9,false);
        Lane({-317,0,-414},171,-1.53f,2.94f,10,true);
        Lane({-306,0,-132},106,0,2*pi,16,false);
        Lane({392,0,385},136,0,2*pi,13,false);
        Lane({-470,0,155},191,-2.91f,2.86f,12,true);
        Lane({505,0,18},168,-.975f,3.624f,13,false);
        for(float side:{-1.f,1.f}){
            // Rise beside the main avenue, then peel away to the courtyards.
            for(float u:{0.f,1.f}){
                float r=1130.f-62*u;
                float a=side>0?-pi*.5f:pi*.5f;
                Lane({side*1208,0,-342},r,a-.385f,a+.46f,10,true);
            }
        }
        for(int k=0;k<62&&homes<1400;++k){
            const float x=std::copysign(162+Pick01()*464,Pick01()-.5f);
            const float z=-602.f+Pick01()*1294.f;
            const float r=47.f+Pick01()*142;
            const float a=2*pi*Pick01();
            Lane({x,0,z},r,a,a+1.6f+Pick01()*2.2f,9+9*Pick01(),z<0||Pick01()<.46f);
        }
    }
};
void Habitat(Plan& p) {
    Streets streets(p);
    streets.Seats();
    U core=streets.homes;
    streets.Suburbs();
    U outside=streets.homes-core;
    streets.Inner();
    Basin::FinishRoads(p);
    streets.Orchard();
    std::printf("[Streets] estates=%u exterior=%u city=%u\n",streets.manors,outside,streets.homes-outside);
}

void Seat(Plan& p){
    std::vector<float> floor(p.sites.size(),1.e5f);
    for(const auto& mass:p.masses)floor[mass.site]=std::min(floor[mass.site],mass.shape.lo.y);
    for(const auto& mass:p.masses){
        const auto kind=p.sites[mass.site].use;
        if(kind==Use::House||kind==Use::Rock||kind==Use::Garden||mass.shape.lo.y>floor[mass.site]+.01f)continue;
        const auto c=mass.shape.Center(),s=mass.shape.Span();
        if(kind==Use::Span&&(c.z<-843||floor[mass.site]<p.terrain.Sample(c.x,c.z)-1.4f))continue; // piers extend into the dry banks
        Basin::Pad(p,c.x,c.z,s.x+6.1f,s.z+6.1f,floor[mass.site],7.f);
    }
}
} // namespace Districts
