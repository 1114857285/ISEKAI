// AI_NAV_CROWN_DAYS: see CrownDays.h. Included in CrownPlay.cpp.
// The books (what is missing, where the ground has a hole), the clock, and how what was laid
// by hand becomes part of the city at night.
namespace {
float Bulk(V s){return s.x*s.y*s.z;}
const char* Tongue(U language,const char* zh,const char* en,const char* ja){return language==1?en:language==2?ja:zh;}
struct Citizen { const char* id; const char* name[3]; const char* who[3]; };
constexpr Citizen citizens[Days::named]={
    {"Ada",{"艾妲","Ada","エイダ"},{"老妇人，寡居，屋顶是亡夫亲手盖的。慢声细语，先问人有没有事，再心疼房子","an old widow, her husband built her roof; soft and slow, asks after people first, then grieves for the house","老婆で未亡人。自宅の屋根は亡き夫の手作り。ゆっくり話し、まず人の無事を尋ね、それから家を惜しむ。語尾は「〜かい」「〜ねえ」"}},
    {"Ren",{"雷恩","Ren","レン"},{"年轻木匠，急性子，话短，主张先用木板顶上、能住人再说，和石匠合不来","a young carpenter, hasty and short: boards first, people must sleep dry; quarrels with the mason","若い大工。せっかちで言葉が短い。まず板でふさいで住めるようにしたい。石工とは馬が合わない。語尾は「〜だろ」「〜ぜ」"}},
    {"Alma",{"阿尔玛","Alma","アルマ"},{"女石匠，说话硬，不信木板，看断口就知道是怎么裂的，要修就用石头修到底","a mason, a blunt woman who distrusts boards and reads a break at a glance; stone or nothing","石工の女。口は悪いが腕は確か。割れ口を見れば壊れ方が分かる。板を信用せず、直すなら石。語尾は「〜だよ」「〜さ」"}},
    {"Hagen",{"哈根","Hagen","ハーゲン"},{"卫兵队长，像审问一样说话，只想查出是谁干的，从现场的痕迹推断","captain of the guard, talks like an interrogation, reasons from the traces who did it","衛兵隊長。尋問のように話し、現場の跡から犯人を推理する。語尾は「〜だな」「〜か」"}},
    {"Mia",{"米娅","Mia","ミア"},{"面包店的女儿，嘴快爱打听，三句话绕回面包，担心今天开不了炉","the baker's daughter, a quick and curious tongue that always comes back to bread; can the oven be lit today?","パン屋の娘。おしゃべりで噂好き、すぐパンの話に戻る。今日窯に火が入るか心配。語尾は「〜よね」「〜かな」"}},
};
// Where in the city: the south gate is at z=-790, the palace over z=0.
std::string Quarter(V p,U language){
    const char* side=std::abs(p.x)<90?Tongue(language,"正中","middle of the ","中央の"):p.x<0?Tongue(language,"西侧","west side of the ","西側の"):Tongue(language,"东侧","east side of the ","東側の");
    const char* part=p.z<-640?Tongue(language,"南门街","south gate street","南門通り"):p.z<-330?Tongue(language,"下城","lower town","下町"):
        p.z<-90?Tongue(language,"中城","middle town","中町"):p.z<260?Tongue(language,"王宫区","palace quarter","王宮地区"):Tongue(language,"北坡","north slope","北の坂");
    return language==1?std::string(side)+part:language==2?std::string(side)+part:std::string(part)+side;
}
std::string Home(U who,U g);                 // CrownTalk.inl
V Room(U block);bool Closed(U block);        // CrownWorld.inl
float OfDay(double hour){return float(hour-24.*std::floor(hour/24.));}
bool Light(double hour){const float h=OfDay(hour);return h>6.2f&&h<19.4f;}
const char* Kind(Use use,U language){
    switch(use){
    case Use::House:return Tongue(language,"民居","house","民家");
    case Use::Hall:return Tongue(language,"厅堂","hall","広間");
    case Use::Curtain:return Tongue(language,"城墙","town wall","城壁");
    case Use::Bastion:return Tongue(language,"角楼","bastion","櫓");
    case Use::Spire:return Tongue(language,"尖塔","tower","尖塔");
    case Use::Crown:return Tongue(language,"王冠塔","crown tower","王冠塔");
    case Use::Span:return Tongue(language,"桥","bridge","橋");
    default:return Tongue(language,"石作","stonework","石造物");
    }
}
template<class... A> std::string Say(const char* form,A... a){
    char line[640];
    std::snprintf(line,sizeof(line),form,a...);
    return line;
}
// Boxes of all cells of one state, the longest runs first along x, then z, then y.
void Merge(const Days::Worn& w,std::uint8_t state,const Box& b,std::vector<Box>& out){
    std::vector<std::uint8_t> done(w.cell.size());
    const V s=b.hi-b.lo,c{s.x/w.nx,s.y/w.ny,s.z/w.nz};
    const auto free_=[&](U x,U y,U z){const U i=x+w.nx*(z+w.nz*y);return !done[i]&&w.cell[i]==state;};
    for(U y=0;y<w.ny;++y)for(U z=0;z<w.nz;++z)for(U x=0;x<w.nx;++x){
        if(!free_(x,y,z))continue;
        U X=x+1,Z=z+1,Y=y+1;
        while(X<w.nx&&free_(X,y,z))++X;
        const auto row=[&](U k,U h){for(U a=x;a<X;++a)if(!free_(a,h,k))return false;return true;};
        while(Z<w.nz&&row(Z,y))++Z;
        for(;Y<w.ny;++Y){
            U k=z;while(k<Z&&row(k,Y))++k;
            if(k!=Z)break;
        }
        for(U h=y;h<Y;++h)for(U k=z;k<Z;++k)for(U a=x;a<X;++a)done[a+w.nx*(k+w.nz*h)]=1;
        const V lo{b.lo.x+c.x*x,b.lo.y+c.y*y,b.lo.z+c.z*z};
        out.push_back({lo,{X==w.nx?b.hi.x:b.lo.x+c.x*X,Y==w.ny?b.hi.y:b.lo.y+c.y*Y,Z==w.nz?b.hi.z:b.lo.z+c.z*Z}});
    }
}
}
// What is missing, block by block, against the city as it was planned.
void Play::Reckon(){
    auto& d=days;
    d.harms.clear();d.pits.clear();d.harmed=0;d.lost=0;++d.measured;
    if(!d.first)return;
    const Plan& a=*d.first;
    std::unordered_map<U,std::vector<U>> parts;
    for(U m=0;m<matter.contact.size();++m)if(matter.contact[m].volume.Revision()&&d.from[m]!=~0u)parts[d.from[m]];
    for(U m=0;m<matter.contact.size();++m){
        const auto it=parts.find(d.from[m]);
        if(it!=parts.end())it->second.push_back(m);
    }
    for(const auto& [home,kids]:parts){
        auto& w=d.worn[home];
        const Box& b=a.masses[home].shape;
        const V s=b.Span();
        if(w.cell.empty()){
            Fracture::Brick grid;
            if(!grid.Reset(b,a.masses[home].pitch))continue;
            const auto n=grid.Dimensions();
            w.nx=n.x;w.ny=n.y;w.nz=n.z;
            w.cell.assign(size_t(n.x)*n.y*n.z,1);w.age.assign(w.cell.size(),0);
        }
        for(U y=0;y<w.ny;++y)for(U z=0;z<w.nz;++z)for(U x=0;x<w.nx;++x){
            const U i=x+w.nx*(z+w.nz*y);
            if(!w.cell[i])continue;
            const V p=b.lo+V{s.x*(x+.5f)/w.nx,s.y*(y+.5f)/w.ny,s.z*(z+.5f)/w.nz};
            bool stands=false;
            for(U m:kids)if(matter.contact[m].volume.Occupied(p)){stands=true;break;}
            if(stands)continue;
            w.cell[i]=w.age[i]=0;
        }
    }
    std::vector<float> whole(a.sites.size());
    for(const auto& m:a.masses)whole[m.site]+=Bulk(m.shape.Span());
    std::unordered_map<U,Days::Harm> all;
    for(const auto& [home,w]:d.worn){
        const auto& m=a.masses[home];
        const auto use=a.sites[m.site].use;
        if(use==Use::Rock||use==Use::Garden)continue;
        const V s=m.shape.Span(),c{s.x/w.nx,s.y/w.ny,s.z/w.nz};
        for(size_t i=0;i<w.cell.size();++i){
            if(w.cell[i]==1)continue;
            auto& h=all[m.site];
            if(!h.whole){h.site=m.site;h.whole=whole[m.site];h.gap=h.patch={{1e9f,1e9f,1e9f},{-1e9f,-1e9f,-1e9f}};}
            const U x=U(i%w.nx),z=U(i/w.nx%w.nz),y=U(i/w.nx/w.nz);
            const V lo=m.shape.lo+V{c.x*x,c.y*y,c.z*z};
            if(w.cell[i]){
                h.mended+=Bulk(c);h.patched=h.patched+(lo+c*.5f)*Bulk(c);
                if(w.cell[i]==2)h.boards+=Bulk(c);
                h.patch.lo=Fracture::Min(h.patch.lo,lo);h.patch.hi=Fracture::Max(h.patch.hi,lo+c);
                continue;
            }
            h.gap.lo=Fracture::Min(h.gap.lo,lo);h.gap.hi=Fracture::Max(h.gap.hi,lo+c);
            h.lost+=Bulk(c);h.heart=h.heart+(lo+c*.5f)*Bulk(c);
        }
    }
    for(auto& [site,h]:all){
        d.lost+=h.lost;
        if(h.lost<.4f&&h.mended<.4f)continue;
        ++d.harmed;
        h.fallen=h.lost>.55f*h.whole;
        const bool open=h.lost>.4f;
        if(!open){h.gap=h.patch;h.heart=h.patched;}
        {
            h.heart=h.heart*(1/(open?h.lost:h.mended));
            const V c=(h.gap.lo+h.gap.hi)*.5f;
            h.burnt=elements.Charred(c)||elements.Charred({c.x,h.gap.lo.y,c.z});
        }
        const auto had=d.before.find(site);
        h.recent=std::max(0.f,h.lost-(had==d.before.end()?0.f:had->second));
        d.harms.push_back(h);
    }
    // Homes before walls of the same loss: people live there.
    const auto worth=[&](const Days::Harm& h){return h.lost*(a.sites[h.site].use==Use::House?3.f:1.f)+h.mended*.2f;};
    std::sort(d.harms.begin(),d.harms.end(),[&](const auto& x,const auto& y){return worth(x)>worth(y);});
    // People have names for places: whoever lives there gives it.
    for(size_t i=0;i<d.harms.size();++i){
        auto& h=d.harms[i];
        const V c=(h.gap.lo+h.gap.hi)*.5f;
        const U g=tongue;
        const auto use=a.sites[h.site].use;
        const std::string at=Quarter(c,g);
        const auto o=d.owner.find(h.site);
        const auto sign=d.signs.find(h.site);
        if(o!=d.owner.end())h.name=Home(o->second,g);
        else if(sign!=d.signs.end())h.name=sign->second;
        else if(d.lord)h.name=Kind(use,g);
        else h.name=g==1?std::string("the ")+Kind(use,g)+" on the "+at:at+(g==2?"の":"的")+Kind(use,g);
    }
    // Holes in the ground, the deepest of each 40 m.
    const auto& now=matter.land;
    const auto& was=a.terrain.heights;
    if(now.heights.size()==was.size()){
        std::unordered_map<U,Days::Pit> bins;
        for(U z=0;z<now.nz;++z)for(U x=0;x<now.nx;++x){
            const float deep=was[x+size_t(now.nx)*z]-now.heights[x+size_t(now.nx)*z];
            if(deep<.7f)continue;
            const V p{now.lower.x+x*now.pitch,now.heights[x+size_t(now.nx)*z],now.lower.z+z*now.pitch};
            auto& b=bins[U(int(p.x/40)+500)+1000u*U(int(p.z/40)+500)];
            b.across+=now.pitch*now.pitch;
            if(deep>b.deep){b.deep=deep;b.at=p;}
        }
        for(auto& [k,b]:bins)if(b.across>12){b.across=2.f*std::sqrt(b.across/3.1416f);d.pits.push_back(b);}
        std::sort(d.pits.begin(),d.pits.end(),[](const auto& x,const auto& y){return x.deep>y.deep;});
    }
    std::printf("[World] measured: harmed=%u lost=%.0f m3 pits=%zu\n",d.harmed,d.lost,d.pits.size());
    for(size_t i=0;i<std::min<size_t>(d.harms.size(),6);++i){
        const auto& h=d.harms[i];
        std::printf("[World]   #%zu site=%u kind=%u lost=%.0f of %.0f mended=%.0f recent=%.0f fallen=%d burnt=%d at %.0f,%.0f,%.0f\n",i+1,h.site,U(a.sites[h.site].use),
            h.lost,h.whole,h.mended,h.recent,h.fallen,h.burnt,h.gap.lo.x,h.gap.lo.y,h.gap.lo.z);
    }
}
#include "CrownTalk.inl"
#include "CrownTownsfolk.inl"
#include "CrownWorld.inl"
#include "CrownLife.inl"
#include "CrownAway.inl"
#include "CrownSheet.inl"
// The city with what was laid by hand in it, and the ground as it lies now.
// A tree that has grown again stands where the old one stood.
void Play::Regrow(){
    auto& d=days;
    if(d.lord&&d.posts.size()>2)for(auto& s:d.posts[2].spots)if(s.stage==3){d.worn.erase(s.stem);d.worn.erase(s.crown);s.stage=0;s.grown=0;s.left=10;}
}
std::shared_ptr<Plan> Play::City(){
    auto& d=days;
    Adopt();
    Regrow();
    const Plan& a=*d.first;
    const int today=int(d.hour/24),gone=std::max(1,today-d.merged);
    d.merged=today;
    for(auto& [home,w]:d.worn)for(size_t i=0;i<w.cell.size();++i)if(w.cell[i]>1)w.age[i]=std::uint8_t(std::min(250,int(w.age[i])+gone));
    for(const auto& p:d.put)if(p.state)if(const auto it=d.worn.find(p.home);it!=d.worn.end()&&p.cell<it->second.cell.size()){it->second.cell[p.cell]=std::uint8_t(p.state);it->second.age[p.cell]=1;}
    for(auto& h:d.harms)h.going=std::any_of(d.sent.begin(),d.sent.end(),[&](const auto& s){return s.state&&s.state<9&&!s.thing.kind&&s.thing.site==h.site;});
    d.built=d.worn;
    auto next=std::make_shared<Plan>();
    auto& p=*next;
    p.terrain=a.terrain;p.layers=a.layers;p.sites=a.sites;p.peaks=a.peaks;
    p.paving=matter.land.paving.size()==a.paving.size()?matter.land.paving:a.paving;
    if(matter.land.heights.size()==a.terrain.heights.size())p.terrain.heights=matter.land.heights;
    std::vector<U> at(a.masses.size(),~0u);
    std::unordered_map<U,std::vector<std::pair<U,std::uint8_t>>> bits;
    d.from.clear();d.from.reserve(a.masses.size()+4096);p.masses.reserve(a.masses.size()+4096);
    std::vector<Box> boxes;
    for(U home=0;home<a.masses.size();++home){
        const auto& m=a.masses[home];
        const auto it=d.worn.find(home);
        if(it==d.worn.end()){at[home]=U(p.masses.size());p.masses.push_back(m);d.from.push_back(home);continue;}
        const auto& w=it->second;
        for(std::uint8_t state=1;state<4;++state){
            boxes.clear();Merge(w,state,m.shape,boxes);
            if(state==2){
                // Boards, not a slab: courses of about 40 cm, no two of one tone.
                const size_t whole_=boxes.size();
                for(size_t i=0;i<whole_;++i){
                    const Box b=boxes[i];
                    const U n=std::min(24u,std::max(1u,U((b.hi.y-b.lo.y)/.42f+.5f)));
                    const float each=(b.hi.y-b.lo.y)/n;
                    for(U k=0;k<n;++k){Box q=b;q.lo.y=b.lo.y+each*k;if(k+1<n)q.hi.y=q.lo.y+each;if(k)boxes.push_back(q);else boxes[i]=q;}
                }
            }
            for(const auto& b:boxes){
                auto part=m;
                part.shape=b;
                if(a.sites[m.site].use==Use::Rock&&m.material.metal<0)part.material.metal=-34953.f;
                if(state==2){
                    const float shade=.62f+.62f*float(Fracture::Hash(home*7u+U(b.lo.y*8)*2654435761u)&255u)/255.f;
                    part.material={V{.37f,.215f,.100f}*shade,0,.88f,-3.f,.55f};
                }else if(state==3){
                    // New stone is pale and grows like the old within weeks.
                    U age=250;
                    for(size_t i=0;i<w.cell.size();++i)if(w.cell[i]==3)age=std::min<U>(age,w.age[i]);
                    const float fresh=age<2?.85f:age<4?.62f:age<8?.34f:age<14?.15f:0.f;
                    part.material.rgb=m.material.rgb*(1-fresh)+V{.86f,.82f,.72f}*fresh;
                    part.material.metal=m.material.metal*(1-fresh);
                }
                bits[home].push_back({U(p.masses.size()),state});
                if(state==1&&at[home]==~0u)at[home]=U(p.masses.size());
                p.masses.push_back(part);d.from.push_back(home);
            }
        }
    }
    // A stone on top of a mountain knows the one it leans on by number.
    for(U m=0;m<p.masses.size();++m){
        auto& f=p.masses[m].material;
        if(p.sites[p.masses[m].site].use!=Use::Rock||f.metal>=0||f.rough<2.f)continue;
        const U heir=U(f.rough-2.f);
        f.rough=2.f+float(heir<at.size()&&at[heir]!=~0u?at[heir]:m);
    }
    p.detail.reserve(a.detail.size());
    for(const auto& f:a.detail){
        const auto it=bits.find(f.host);
        if(it==bits.end()&&at[f.host]!=~0u){p.detail.push_back(f);p.detail.back().host=at[f.host];continue;}
        if(it==bits.end())continue;
        for(const auto& [m,state]:it->second)if(state==1){
            const Box& b=p.masses[m].shape;
            const V q=Fracture::Max(b.lo,Fracture::Min(f.pin,b.hi))-f.pin;
            if(Dot(q,q)>.0009f)continue;
            p.detail.push_back(f);p.detail.back().host=m;
            break;
        }
    }
    U posts=0;
    for(const auto& h:d.harms)if(h.going&&h.lost-Laid(h.site)>1.f&&posts<900)posts+=Scaffold(p,h);
    d.from.resize(p.masses.size(),~0u);
    std::printf("[World] city of day %u: blocks=%zu of %zu, details=%zu of %zu, poles=%u\n",U(d.hour/24)+1,p.masses.size(),a.masses.size(),p.detail.size(),a.detail.size(),posts);
    return next;
}
// Poles and boards around what is still open. It stands by itself.
U Play::Scaffold(Plan& p,const Days::Harm& h){
    const Material pole{{.33f,.215f,.115f},0,.9f,-3.f,.55f},deck{{.45f,.31f,.17f},0,.9f,-3.f,.5f};
    const V lo=h.gap.lo-V{1.1f,0,1.1f},hi=h.gap.hi+V{1.1f,1.0f,1.1f};
    const auto& land=p.terrain;
    if(hi.x-lo.x>46||hi.z-lo.z>46)return 0;
    const U site=p.SiteAt(Use::House,(lo+hi)*.5f,Gilding::None);
    const size_t first=p.masses.size();
    constexpr float t=.24f;
    const auto side=[&](V a,V b){
        const float length=Length(b-a);
        const int n=std::max(1,int(std::ceil(length/4.2f)));
        const V step=(b-a)*(1.f/n);
        float ground=1e9f;
        for(int k=0;k<=n;++k){const V q=a+step*float(k);ground=std::min(ground,land.Sample(q.x,q.z));}
        const float top=std::min(hi.y,ground+34.f);
        if(top-ground<2.5f)return;
        for(int k=0;k<n;++k){                       // the last corner belongs to the next side
            const V q=a+step*float(k);
            const float foot_=land.Sample(q.x,q.z)-.35f;
            p.Add(site,{q.x,.5f*(foot_+top),q.z},{t,top-foot_,t},pole,1.7f);
        }
        const bool x=std::abs(b.x-a.x)>std::abs(b.z-a.z);
        for(float y=ground+2.6f;y<top;y+=2.7f){
            // Between the poles, so that they touch and hold.
            for(int k=0;k<n;++k){
                const V m=a+step*(k+.5f);
                const float span=length/n-t;
                p.Add(site,{m.x,y,m.z},x?V{span,.14f,t}:V{t,.14f,span},pole,1.7f);
                p.Add(site,{m.x,y+.12f,m.z},x?V{span,.10f,.95f}:V{.95f,.10f,span},deck,1.7f);
            }
        }
    };
    side({lo.x,0,lo.z},{hi.x,0,lo.z});side({hi.x,0,lo.z},{hi.x,0,hi.z});
    side({hi.x,0,hi.z},{lo.x,0,hi.z});side({lo.x,0,hi.z},{lo.x,0,lo.z});
    return U(p.masses.size()-first);
}
// R: the city is again as it was built, and so are the books. B: only the city is.
void Play::Rewind(){
    auto& d=days;
    Hush();
    for(auto& p:d.people)p.physical=false;
    d.worn=d.built;d.put.clear();d.works.clear();d.sent.clear();d.things.clear();d.harms.clear();d.pits.clear();d.people.clear();d.crowd.clear();
    d.before.clear();d.graded=d.framed=false;d.reprobe=-1;d.voice={};d.lines.clear();d.rate=Days::calmRate;
    d.asking=0;d.question=0;d.wish.clear();
    if(!d.keep){
        d.worn.clear();d.built.clear();d.hour=Days::start;d.merged=0;d.pondered=-9;d.dawn=0;d.giant=d.seen=false;d.feeling.clear();
        d.chronicle={};d.will={};d.design={};for(auto& k:d.knows)k.clear();
        d.notices.clear();d.jobs.clear();d.absence.clear();d.leave=0;d.adopted=0;d.throve=-1;d.grew=-99;d.signs.clear();d.treasury=2000;d.prosperity=50;d.life=d.lifeOf=d.thoughts=0;d.lifeUntil=0;
        if(d.first&&d.planned[1]){d.first->sites.resize(d.planned[0]);d.first->masses.resize(d.planned[1]);d.first->detail.resize(d.planned[2]);}
    }
    d.keep=false;
}
// The weights come when there is something to think about or somebody to speak to.
void Play::Rouse(float dt){
    auto& d=days;
    const bool rules=GetEnvironmentFlag(L"DX12_CROWN_DAYS_RULES",false);
    const bool wanted=!d.people.empty()&&!battle.active&&(d.asking||d.chat.open||d.chronicle.Fresh()>=1||!d.sent.empty()||!d.absence.empty()||(d.lord&&!d.notices.empty())||(hud.mortal&&Length(d.stand-foot)<(d.lonely>0?60.f:110.f)));
    d.lonely=wanted?0.f:d.lonely+dt;
    const auto now=d.mind?d.mind->Now():LocalMind::State::Off;
    if(wanted&&!rules&&now==LocalMind::State::Off&&!d.rebuild){
        if(!d.mind)d.mind=std::make_unique<LocalMind::Mind>();
        d.mind->Wake(LocalMind::Installed());
    }
    if(d.lonely>40&&(now==LocalMind::State::Ready||now==LocalMind::State::Loading))d.mind->Doze();
}
bool Play::Dumb() const {return !days.mind||days.mind->Now()==LocalMind::State::Failed||GetEnvironmentFlag(L"DX12_CROWN_DAYS_RULES",false);}
void Play::Pass(Input& input,float dt){
    auto& d=days;
    auto& view=hud.day;
    if(hud.lab.station||!d.first)return;
    if(input.journal)d.journal=!d.journal;
    // What a war came to is known in the whole city.
    if(battle.active){
        if(battle.Finished()&&d.wars!=generation){d.wars=generation;Tidings(true);}
        view.clock.clear();view.fast=false;view.log.clear();view.lines.clear();
        return;
    }
    if(!hud.mortal&&!d.giant){
        d.giant=true;
        for(const auto& p:d.people)d.seen|=p.Out()&&Length(p.foot-foot)<60;
        if(d.seen)Did(Days::Deed::Change,foot,14);
    }
    const float h=OfDay(d.hour);
    const bool hold=input.night&&!d.chat.open&&!d.pinning&&!d.leaving&&!hud.transforming;
    // While the will thinks, the hours do not run away from it.
    float want=hold?d.haste>0?d.haste:(h>5.2f&&h<20.8f?Days::fastRate:2.6f*Days::fastRate):Days::calmRate;
    if(hold&&(d.asking==1||d.asking==4||d.asking==5))want=std::min(want,.16f);
    d.rate+=(want-d.rate)*Blend(dt,want>d.rate?1.9f:4.5f);
    if(view.reportLeft>0&&(view.reportLeft-=dt)<=0)view.report.clear();
    const float hours=dt*d.rate;
    d.hour+=hours;d.since+=dt;
    if((d.look-=dt)<=0){
        d.look=.8f;
        // One quarter lives at a time: the one that the traveller is in.
        const float r=Length(V{foot.x-d.stand.x,0,foot.z-d.stand.z});
        const bool idle=d.sent.empty()&&!d.asking&&!d.chat.open&&!d.lord;
        if(!hud.transforming&&(d.people.empty()||(r>200&&idle&&!d.lord)))Inhabit();
    }
    Rouse(dt);
    if(!Parchment(input,dt))Converse(input,dt);
    Attend(dt);
    if(d.leave>0){
        d.leaving_+=dt;
        view.report={Tongue(tongue,"大家还在商量，等他们定下来再走……","They are still talking it over; you wait until it is settled...","みんながまだ相談中。決まるまで待ってから出る……")};view.reportLeft=1.5f;
        Depart(d.leave);
    }
    for(size_t i=0;i<d.sent.size();++i)if(d.sent[i].who<d.people.size())Errand(d.sent[i],d.people[d.sent[i].who],dt,hours);
    d.sent.erase(std::remove_if(d.sent.begin(),d.sent.end(),[](const auto& s){return s.state==9;}),d.sent.end());
    Stroll(dt,hours);
    Muster(dt);
    Regard();
    if(d.lord&&(greenTick-=dt)<=0){greenTick=hold?.08f:.4f;Grow();}
    // In the dead of night, what hands have laid is taken into the city itself.
    if(!d.people.empty()&&h>1.6f&&h<4.4f&&!d.asking&&!d.chat.open&&!hud.transforming&&!pending&&int(d.hour/24)!=d.merged&&(d.sheet.stage==Days::Sheet::Closed||d.sheet.stage==Days::Sheet::Waiting)&&
       (d.graded||d.spoil>2||(d.lord&&d.posts.size()>2&&std::any_of(d.posts[2].spots.begin(),d.posts[2].spots.end(),[](const auto& s){return s.stage==3;}))||std::any_of(d.put.begin(),d.put.end(),[](const auto& p){return p.state!=0;})||std::any_of(d.jobs.begin(),d.jobs.end(),[](const auto& j){return !j.real&&j.next==j.cells.size();}))){
        for(auto& p:d.people)if(p.physical){device.LandActor(p.who);p.physical=false;p.way=Days::Person::Inside;}
        Reckon();
        d.next=City();
        if(d.mind)d.mind->Rest();               // its memory goes to the city that is loaded now
        d.rebuild=true;
    }
    view.clock=d.people.empty()?std::string{}:Clock();
    view.fast=hold;view.lines.clear();view.log.clear();
    view.land=d.lord;view.folk=U(d.people.size());view.treasury=d.treasury;view.prosperity=d.prosperity;view.title=d.design.name;
    view.life=d.life&&d.hour<d.lifeUntil?World::Name(World::Life(d.life),tongue):"";
    view.thinking=d.asking==1||d.asking>=4;
    const auto speaks=[&](U who,std::string say){
        const auto& p=d.people[who];
        view.lines.push_back({Called(who,tongue),std::move(say),{p.foot.x,p.foot.y+2.05f,p.foot.z}});
    };
    for(auto& l:d.lines)l.left-=dt*(hold?9.f:1.f);
    d.lines.erase(std::remove_if(d.lines.begin(),d.lines.end(),[&](const auto& l){return l.left<=0||l.who>=d.people.size()||!d.people[l.who].Out();}),d.lines.end());
    if(d.chat.open){if(d.chat.waiting)speaks(d.chat.who,Front("……",1+size_t(d.chat.since*3)%2));else if(!d.chat.said.empty())speaks(d.chat.who,Front(d.chat.said,size_t(d.chat.shown)));}
    else for(const auto& l:d.lines)speaks(l.who,l.say);
    if(d.journal)Journal(view.log);
}
// The GPU is idle: the old city goes, the mended one comes. Nobody else notices.
bool Play::NextDay(){
    auto& d=days;
    d.rebuild=false;
    for(auto& j:d.jobs)j.fresh=false;
    const bool mortal=hud.mortal;
    const auto panel=hud.day;
    const U element=hud.element;
    const V at=foot;const float y=yaw,p=pitch,time=clock;
    const auto began=std::chrono::steady_clock::now();
    const auto stakes=[&]{std::vector<Days::Put> keep;for(auto& q:d.put)if(!q.state)keep.push_back(q);return keep;}();
    if(!Begin())return false;
    if(mortal)hud.mortal=true;
    foot=at;yaw=y;pitch=p;hud.day=panel;hud.element=element;clock=time;
    // The trunks and the rubble of the day are cleared away; what was still in them lies on the heap.
    if(d.lord&&d.posts.size()>2)for(auto& s:d.posts[2].spots)if(s.stage==1){d.posts[2].stock[2]+=s.left;s.left=0;s.stage=2;s.grown=0;}
    d.spoil=0;
    d.built=d.worn;d.put=stakes;d.works.clear();d.graded=false;d.before.clear();
    Reckon();
    for(const auto& h:d.harms)d.before[h.site]=h.lost;
    if(!d.people.empty())Survey(d.stand);
    for(auto& l:d.lamps)l.panes=~0u;
    for(auto& p:d.people)if(p.way==Days::Person::Walk&&!p.steps.empty())SetOut(p);
    std::printf("[World] %s: the city took over what was laid, %.0f ms\n",Clock().c_str(),std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-began).count());
    return true;
}
bool Play::Vantage(V aim,V from,float nearest,float farthest,float up,const std::vector<V>& see,V& eye_,V& unit) const {
    const V side{from.z,0,-from.x};
    float best=-1e9f;
    for(int k=0;k<17;++k)for(int j=0;j<4;++j)for(int h=0;h<3;++h){
        if(best>float(see.size())+.9f)break;            // all of it, and near enough
        const float q=(k+1)/2*(k%2?1.f:-1.f)*.17f,r=nearest+(farthest-nearest)*j/3.f;
        V at=aim+(from*std::cos(q)+side*std::sin(q))*r;
        at.y=std::max(matter.land.Sample(at.x,at.z)+1.3f,aim.y-2.4f+up*(1.f+.8f*h));
        // Nobody's head before the lens.
        if(std::any_of(days.people.begin(),days.people.end(),[&](const Days::Person& p){return Length(p.spot+Up*1.5f-at)<3.2f;}))continue;
        V look=Unit(aim-at);
        // Turned so that all of it lies about the middle of the frame.
        for(int turn_=0;turn_<2;++turn_){
            const V right=Unit(V{look.z,0,-look.x});
            float lo[2]={9,9},hi[2]={-9,-9};
            for(const auto& p:see){
                const V to=p-at;const float ahead=std::max(.5f,Dot(to,look)),u=Dot(to,right)/ahead,v=(to.y-look.y*ahead)/ahead;
                lo[0]=std::min(lo[0],u);hi[0]=std::max(hi[0],u);lo[1]=std::min(lo[1],v);hi[1]=std::max(hi[1],v);
            }
            look=Unit(look+right*std::clamp(.5f*(lo[0]+hi[0]),-1.f,1.f)+V{0,std::clamp(.5f*(lo[1]+hi[1]),-.6f,.6f),0});
        }
        float score=-.5f*std::abs(q)-.10f*j-.12f*h;
        // A wall close by fills a side of the frame.
        for(float u:{-.62f,-.35f,.35f,.62f}){
            const Hit close=matter.Trace(at,Unit(look+Unit(V{look.z,0,-look.x})*u),9.f,{},true,true);
            if(close.Found())score-=1.7f*(1-close.distance/9.f);
        }
        if(matter.Obstructed(at)||matter.Trace(at,Up,.6f,{.5f,.5f,.5f},true,true).Found())continue;
        for(const auto& p:see){
            const V to=p-at;const float far_=Length(to);
            const V dir=to*(1/far_);
            const float ahead=Dot(dir,look);
            const V right=Unit(V{look.z,0,-look.x});
            if(ahead<.3f||std::abs(Dot(dir,right))>.70f*ahead||std::abs(dir.y-look.y*ahead)>.40f*ahead)continue;   // out of the frame
            const float weight=&p-see.data()<2?1.8f:1.f;
            const Hit wall=matter.Trace(at,dir,far_-.4f,{},true,true);
            float reach=far_-.4f;V normal;U id=0;
            if(!wall.Found()&&!device.CastDebris(at,dir,{.05f,.05f,.05f},reach,normal,id,.2f))score+=weight;
            else if(&p==&see[0])score+=.5f*(wall.Found()?wall.distance/far_:.5f);
        }
        if(score>best){best=score;eye_=at;unit=look;}
    }
    return best>-1e8f;
}
// The lens of a film: a tripod, or over the shoulder of the one who asks.
bool Play::DaysView(V& eye_,V& unit) const {
    const auto& d=days;
    if(d.led)return false;
    if(d.chat.open&&d.chat.who<d.people.size()){
        const V at=d.people[d.chat.who].foot,to=Unit(V{at.x-foot.x,0,at.z-foot.z}),side{to.z,0,-to.x};
        eye_=foot-to*1.9f+side*1.15f+Up*1.95f;
        eye_.y=std::max(eye_.y,matter.land.Sample(eye_.x,eye_.z)+.4f);
        unit=Unit(at+Up*1.62f+side*-.18f-eye_);
        return true;
    }
    if(d.framed){eye_=d.lens;unit=d.sight;return true;}
    return false;
}
// On the lord's own land: DX12_CROWN_BENCH_DAYS_POST="notice @x,z,yaw,hold,rest | next one": it is
// typed at the board the way a player would. Then the lord stands at x,z and looks along yaw
// (degrees, 0 is north) for `rest` s, holds N for `hold` s, and goes to write the next. A
// text that begins with ! is a blast at x,z instead; #7 goes along with person 7 (x: how near); =10 is ten days away.
void Play::RehearseLand(Input& input,float dt,float trial){
    static const bool filmed=GetEnvironmentFloat(L"DX12_CROWN_BENCH",0)>0;
    if(!filmed&&(input.travel||input.strafe||input.primary||input.transform||input.elements||input.talk||input.night)){days.led=true;return;}
    struct Act {std::string text;float x=2,z=-9,yaw=0,hold=0,rest=18,up=0,tilt=0,haste=0;};    // up: a tripod that high over the ground there; haste: h/s while N is held
    static std::vector<Act> acts;
    static float t=0,hand=0,along=0;static size_t at=0,letter=0,stroke=0;static U stage=0;
    static std::vector<std::vector<DirectX::XMFLOAT2>> strokes;
    if(!t){
        wchar_t text[2048]{};
        GetEnvironmentVariableW(L"DX12_CROWN_BENCH_DAYS_POST",text,2048);
        std::string all(size_t(WideCharToMultiByte(CP_UTF8,0,text,-1,nullptr,0,nullptr,nullptr)),0);
        WideCharToMultiByte(CP_UTF8,0,text,-1,all.data(),int(all.size()),nullptr,nullptr);
        all.resize(std::strlen(all.c_str()));
        for(size_t a=0;a<all.size();){
            const size_t b=std::min(all.find('|',a),all.size());
            Act act;act.text=all.substr(a,b-a);a=b+1;
            const size_t q=act.text.find('@');
            if(q!=std::string::npos){sscanf_s(act.text.c_str()+q+1,"%f,%f,%f,%f,%f,%f,%f,%f",&act.x,&act.z,&act.yaw,&act.hold,&act.rest,&act.up,&act.tilt,&act.haste);act.text.resize(q);}
            act.text=Trim(act.text);
            acts.push_back(act);
        }
    }
    t+=dt;
    const auto stand=[&](float x,float z,float turn_){foot={x,matter.land.Sample(x,z),z};speed={};yaw=turn_*.01745329f;pitch=.02f;walker.heading=yaw;};
    if(t<trial||days.people.empty()||at>=acts.size())return;
    const auto& a=acts[at];
    hand-=dt;
    days.haste=a.haste;
    if(stage>=3&&days.tail<days.people.size()){
        // Behind one of them, wherever that one goes; `yaw` is from which side.
        const auto& p=days.people[days.tail];
        const float turn_=a.yaw*.01745329f,k=Blend(dt,3.2f);
        static V way{0,0,1};
        way=Unit(way+(p.look-way)*Blend(dt,1.1f)+V{.0003f,0,0});
        const V from=V{way.x*std::cos(turn_)+way.z*std::sin(turn_),0,way.z*std::cos(turn_)-way.x*std::sin(turn_)}*-1.f;
        V at=p.foot+from*(a.x>0?a.x:5.2f);at.y=std::max(matter.land.Sample(at.x,at.z)+.9f,p.foot.y+(a.up>0?a.up:2.3f));
        // Not through a wall.
        const V head=p.foot+Up*1.5f,line=at-head;const float far_=Length(line);
        const Hit wall=matter.Trace(head,line*(1/far_),far_,{.2f,.2f,.2f},false,false);
        if(wall.Found())at=head+line*(std::max(1.1f,wall.distance-.3f)/far_);
        days.lens=days.lens+(at-days.lens)*(Length(at-days.lens)>18?1.f:k);
        days.sight=Unit(p.foot+Up*1.15f-days.lens);days.framed=true;
        foot=p.foot-p.look*14.f+V{9,0,0};foot.y=matter.land.Sample(foot.x,foot.z);speed={};
    }
    const auto lens=[&]{
        days.framed=a.up>0;
        if(!days.framed)return;
        const float turn_=a.yaw*.01745329f,dip=a.tilt*.01745329f;
        days.lens={a.x,matter.land.Sample(a.x,a.z)+a.up,a.z};days.sight={std::sin(turn_)*std::cos(dip),std::sin(dip),std::cos(turn_)*std::cos(dip)};
    };
    if(!stage){
        if(a.text.empty()||a.text[0]!='>'){days.framed=false;days.tail=~0u;}
        if(!a.text.empty()&&a.text[0]=='#'){days.tail=U(std::atoi(a.text.c_str()+1));hand=a.rest;stage=3;return;}       // go with one of them
        if(a.text.rfind("=",0)==0){Depart(std::atof(a.text.c_str()+1));hand=a.rest;stage=2;return;}       // away for so many days
        if(a.text.empty()){stand(a.x,a.z,a.yaw);lens();hand=a.rest;stage=3;return;}      // only to look
        if(a.text[0]=='~'){                      // he draws: ~x,z x,z x,z/x,z x,z~what he writes; m from the near left corner
            stand(a.x,a.z,a.yaw);strokes.clear();
            const size_t end=std::min(a.text.find('~',1),a.text.size());
            for(size_t b=1;b<end;){
                const size_t e=std::min(a.text.find('/',b),end);std::vector<DirectX::XMFLOAT2> one;
                for(size_t q=b;q<e;){const size_t f=std::min(a.text.find(' ',q),e);DirectX::XMFLOAT2 p{};if(sscanf_s(a.text.c_str()+q,"%f,%f",&p.x,&p.y)==2)one.push_back(p);q=f+1;}
                if(one.size()>1)strokes.push_back(one);
                b=e+1;
            }
            letter=std::min(end+1,a.text.size());stroke=0;along=0;input.plan=true;hand=1.2f;stage=6;return;
        }
        if(a.text[0]=='<'){stand(a.x,a.z,a.yaw);lens();stage=7;return;}               // looks on until the house is done
        if(a.text[0]=='>'){if(a.up>0)lens();letter=1;hand=.6f;input.talk=true;stage=5;return;}          // he answers the craftsman
        if(a.text[0]=='!'){Hit h;h.point={a.x,matter.land.Sample(a.x,a.z)+2,a.z};h.normal=Up;h.travel=Up*-1.f;Burst(h,7,Flash::Type::Orb);hand=a.rest;stage=3;return;}
        stand(days.board.x+.3f,days.board.z-2.3f,0);letter=0;hand=.7f;stage=1;
    }else if(stage==1){
        if(hand>0)return;
        if(!days.pinning&&!letter){input.talk=true;hand=.5f;return;}
        if(letter<a.text.size()){do input.typed+=a.text[letter++];while(letter<a.text.size()&&(a.text[letter]&0xc0)==0x80);hand=tongue==1?.04f:.09f;if(letter>=a.text.size())hand=.7f;}
        else{input.typed="\r";hand=1.2f;stage=2;}
    }else if(stage==5){
        // Whatever he has to say goes out letter by letter; the answer waits until he is asked.
        if(days.sheet.stage!=Days::Sheet::Waiting||(!days.sheet.typing&&letter<=1)){if(letter>1){hand=a.rest;stage=3;}else{input.talk=days.sheet.stage==Days::Sheet::Waiting&&days.sheet.wait<=0&&hand<0;if(hand<0)hand=.4f;}return;}
        if(hand>0)return;
        if(letter<a.text.size()){do input.typed+=a.text[letter++];while(letter<a.text.size()&&(a.text[letter]&0xc0)==0x80);hand=tongue==1?.04f:.10f;if(letter>=a.text.size())hand=.6f;}
        else{input.typed="\r";letter=2;hand=a.rest;stage=3;}
    }else if(stage==6){
        if(hand>0)return;
        if(days.sheet.stage!=Days::Sheet::Drawing){if(days.sheet.stage==Days::Sheet::Closed){input.plan=true;hand=1;}return;}
        if(stroke<strokes.size()){
            // At the pace of a hand, and not quite straight.
            const auto& p=strokes[stroke];float left=along;size_t k=1;
            for(;k<p.size();++k){const float l=std::hypot(p[k].x-p[k-1].x,p[k].y-p[k-1].y);if(left<=l)break;left-=l;}
            if(k>=p.size()){++stroke;along=0;hand=.35f;return;}
            const float l=std::hypot(p[k].x-p[k-1].x,p[k].y-p[k-1].y),u=left/std::max(l,.01f);
            const auto shake=[&](float o){return .07f*std::sin(along*.61f+o)+.045f*std::sin(along*1.43f+2.3f*o)+.03f*std::sin(along*3.7f+5.1f*o);};
            input.penX=(p[k-1].x+(p[k].x-p[k-1].x)*u+shake(1.f+stroke))/24;
            input.penY=1-(p[k-1].y+(p[k].y-p[k-1].y)*u+shake(4.f+1.7f*stroke))/16;
            input.pen=true;along+=dt*10.5f;
        }else if(letter<a.text.size()){do input.typed+=a.text[letter++];while(letter<a.text.size()&&(a.text[letter]&0xc0)==0x80);hand=tongue==1?.04f:.10f;if(letter>=a.text.size())hand=1.1f;}
        else{input.typed="\r";hand=a.rest;stage=3;}
    }else if(stage==7){if(days.sheet.stage==Days::Sheet::Closed&&!days.rebuild){hand=a.rest;stage=3;}
    }else if(stage==2){if(hand<=0){stand(a.x,a.z,a.yaw);lens();hand=a.rest;stage=3;}}
    else if(stage==3){if(hand<=0){hand=a.hold;stage=4;}}
    else if(hand>0)input.night=true;
    else{stage=0;++at;}
}
// DX12_CROWN_BENCH_DAYS=s: that long after the start something is done to a street (_WHAT, bits:
// 1 two houses are hit, 2 the road before them, 4 fire), and then nothing but time: N is held for
// _HOLD s, let go for _REST s, _TIMES over. _SAY="3:what|and then": in the first rest that is
// typed to person 3 the way a player would. Nothing that the people do is written here.
void Play::Rehearse(Input& input,float dt){
    static const float trial=GetEnvironmentFloat(L"DX12_CROWN_BENCH_DAYS",0);
    if(!(trial>0)||hud.lab.station||!days.first||days.led)return;
    if(days.lord){RehearseLand(input,dt,trial);return;}
    static const bool filmed=GetEnvironmentFloat(L"DX12_CROWN_BENCH",0)>0;        // its script moves by itself
    if(!filmed&&(input.travel||input.strafe||input.rise||input.primary||input.secondary||input.transform||input.elements||input.battle||input.talk||input.night)){days.led=true;return;}
    static float t=0;
    const float before=t;
    t+=dt;
    static const float power=GetEnvironmentFloat(L"DX12_CROWN_BENCH_DAYS_POWER",7);
    static const U what=U(GetEnvironmentFloat(L"DX12_CROWN_BENCH_DAYS_WHAT",3));
    const auto due=[&](float at){return before<at&&t>=at;};
    static V home{},next{},out{};
    static float high=10,half=6;
    if(due(.4f)){
        // A house with a square before it, on the side that the sun is on.
        const auto& plan=*days.first;
        std::vector<Box> of(plan.sites.size(),Box{{1e9f,1e9f,1e9f},{-1e9f,-1e9f,-1e9f}});
        for(const auto& m:plan.masses){auto& b=of[m.site];b.lo=Fracture::Min(b.lo,m.shape.lo);b.hi=Fracture::Max(b.hi,m.shape.hi);}
        const V sun=Unit(V{-.81f,0,-.45f});
        float best=-1e9f;
        for(size_t i=0;i<of.size();++i){
            const V s=of[i].Span(),c=(of[i].lo+of[i].hi)*.5f;
            if(plan.sites[i].use!=Use::House||s.y<7||s.y>17||std::max(s.x,s.z)>20)continue;
            for(int k=0;k<8;++k){
                const V dir{std::cos(k*.785398f),0,std::sin(k*.785398f)},side{dir.z,0,-dir.x};
                if(Dot(dir,sun)<.3f)continue;
                const float edge=std::min(.5f*s.x/std::max(.01f,std::abs(dir.x)),.5f*s.z/std::max(.01f,std::abs(dir.z)));
                const V door=c+dir*edge;
                const float base=matter.land.Sample(door.x+dir.x*2,door.z+dir.z*2);
                float score=.6f*Dot(dir,sun);
                if(!matter.Trace({door.x+dir.x,base+.5f*s.y,door.z+dir.z},Unit(V{-.81f,.375f,-.45f}),260.f,{},false,true).Found())score+=3.f;   // lit
                U flat=0;
                for(float far_:{5.f,10.f,15.f,20.f,25.f})for(float w:{-7.f,0.f,7.f}){
                    const V p=door+dir*far_+side*w;
                    if(std::abs(matter.land.Sample(p.x,p.z)-base)<.9f)++flat;
                }
                if(flat<12)continue;
                score+=.25f*flat;
                for(float far_:{12.f,20.f,27.f})for(float up:{.35f,.8f}){
                    const V p{door.x+dir.x*far_,base+3.f,door.z+dir.z*far_},to=V{door.x,base+up*s.y,door.z}-p;
                    const float l=Length(to);
                    const Hit h=matter.Trace(p,to*(1/l),l-.6f,{.2f,.2f,.2f},false,true);
                    if(!h.Found())score+=1.f;
                }
                if(score>best){best=score;home={c.x,base,c.z};out=dir;high=s.y;half=edge;}
            }
        }
        float near_=1e9f;
        next=home;
        for(size_t i=0;i<of.size();++i){
            const V c=(of[i].lo+of[i].hi)*.5f;
            const float q=Length(V{c.x-home.x,0,c.z-home.z});
            if(plan.sites[i].use==Use::House&&q>4&&q<near_){near_=q;next=c;}
        }
        const V door=home+out*half;
        days.framed=Vantage({door.x,home.y+.5f*high,door.z},out,20,34,3,{{door.x,home.y+.8f*high,door.z},{door.x,home.y+.4f*high,door.z},door+Up*2.f},days.lens,days.sight);
        foot=door+out*(what&8u?15.f:24.f);foot.y=matter.land.Sample(foot.x,foot.z);yaw=std::atan2(-out.x,-out.z);speed={};
        days.look=0;
        std::printf("[World] rehearsal at %.0f,%.0f,%.0f (score %.1f), %.0f m high, next %.0f m away\n",home.x,home.y,home.z,best,high,near_);
    }
    const auto charge=[&](V from,V unit,float size){
        const Hit h=matter.Trace(from,unit,60.f,{},true,false);
        if(h.Found())Burst(h,size,Flash::Type::Orb);
        std::printf("[World] charge %.1f at %.1f,%.1f,%.1f\n",size,h.point.x,h.point.y,h.point.z);
    };
    const V side{out.z,0,-out.x};
    if(what&1u){
        if(due(trial+1.5f))charge(home+out*(half+12.f)+side*1.f+Up*(.42f*high),out*-1.f,1.3f*power);
        if(due(trial+4.f))charge(next+Up*60.f,Up*-1.f,.45f*power);
    }
    if(what&2u&&due(trial+2.6f))charge(home+out*(half+9.f)-side*9.f+Up*12.f,Up*-1.f,.8f*power);
    static const float hold=GetEnvironmentFloat(L"DX12_CROWN_BENCH_DAYS_HOLD",34),rest=GetEnvironmentFloat(L"DX12_CROWN_BENCH_DAYS_REST",9),lead=GetEnvironmentFloat(L"DX12_CROWN_BENCH_DAYS_LEAD",9);
    static const U times=U(GetEnvironmentFloat(L"DX12_CROWN_BENCH_DAYS_TIMES",2));
    static float turn_=0;static U round_=0;
    static std::vector<std::string> lines;
    static U partner=~0u;
    static size_t line=0,letter=0;
    static float hand=0;
    static bool asked=false,read=false;
    if(!read){
        read=true;
        wchar_t text[1024]{};
        if(GetEnvironmentVariableW(L"DX12_CROWN_BENCH_DAYS_SAY",text,1024)>2){
            std::string s(size_t(WideCharToMultiByte(CP_UTF8,0,text,-1,nullptr,0,nullptr,nullptr)),0);
            WideCharToMultiByte(CP_UTF8,0,text,-1,s.data(),int(s.size()),nullptr,nullptr);
            s.pop_back();
            partner=U(std::atoi(s.c_str()))%Days::souls;
            for(size_t a=s.find(':')+1;a<s.size();){const size_t b=std::min(s.find('|',a),s.size());lines.push_back(s.substr(a,b-a));a=b+1;}
        }
    }
    if(t<trial+lead||days.people.empty())return;
    // Something to say comes first, when that one is in the street by day.
    if(line<lines.size()&&partner<days.people.size()&&(days.chat.open||(Light(days.hour)&&days.people[partner].way==Days::Person::Stand&&days.people[partner].speed<.1f&&!days.asking))){
        auto& c=days.chat;
        auto& p=days.people[partner];
        hand-=dt;
        if(!c.open){
            if(hand<-1){
                // Beside them on free ground, with nobody else nearer and room for the lens.
                float best=-1e9f;V at=foot,to{0,0,1};
                for(int k=0;k<24;++k)for(float r:{1.45f,1.75f}){
                    const V n{std::cos(k*.2618f),0,std::sin(k*.2618f)};
                    V q=p.foot+n*r;
                    if(!Floor(q.x,q.z,q.y))continue;
                    float room=3;
                    for(const auto& o:days.people)if(o.who!=p.who&&o.Out())room=std::min(room,Length(o.foot-q));
                    const Hit wall=matter.Trace(q+Up*1.7f,n,4.f,{.2f,.2f,.2f},false,false);
                    const float score=room+(wall.Found()?wall.distance:4.f)+1.2f*Dot(n,Unit(V{-.81f,0,-.45f}));
                    if(score>best){best=score;at=q;to=n;}
                }
                foot=at;speed={};yaw=std::atan2(-to.x,-to.z);
                days.call=partner;input.talk=true;hand=.9f;letter=0;asked=false;
            }
        }else if(!asked){
            if(hand<=0){
                const auto& s=lines[line];
                if(letter<s.size()){do input.typed+=s[letter++];while(letter<s.size()&&(s[letter]&0xc0)==0x80);hand=tongue==1?.045f:.10f;if(letter>=s.size())hand=.5f;}
                else{input.typed="\r";asked=true;}
            }
        }else if(!c.waiting&&!c.said.empty()&&c.shown>Letters(c.said)+(tongue==1?115.f:58.f)){asked=false;letter=0;hand=.4f;if(++line==lines.size()){input.typed="\x1b";days.call=~0u;}}
        return;
    }
    if(round_>=times){if(!filmed)days.led=true;return;}
    turn_+=dt;
    if(turn_<hold)input.night=true;
    else if(turn_>=hold+rest){turn_=0;++round_;}
}
