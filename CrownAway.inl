// AI_NAV_CROWN_AWAY. The lord is somewhere else. Of the holding only its numbers are kept: who lives
// there and what he lacks, what lies where, which tree is cut, how far a house is up. Nothing runs
// meanwhile. When he comes back the same rules (CrownLife.inl) make up for the time in one go: ways
// take as long as they are, but nobody walks them, no tree falls and no stone breaks to be seen.
// Then the city is built once, as it has become. The file of a game that is closed is the same thing.
namespace {
// Writes or reads, whichever: the fields stand in one place only.
struct Ledger {
    std::string data;size_t at=0;bool reads=false,good=true;
    void Raw(void* p,size_t n){
        if(!reads){data.append(static_cast<const char*>(p),n);return;}
        if(!good||at+n>data.size()){good=false;return;}
        std::memcpy(p,data.data()+at,n);at+=n;
    }
    size_t Count(size_t n,size_t each){
        auto k=std::uint32_t(n);Raw(&k,sizeof k);
        if(reads&&(!good||size_t(k)*each>data.size()-at)){good=false;return 0;}
        return k;
    }
    template<class... T> void operator()(T&... v){(One(v),...);}
    template<class T> void One(T& v){static_assert(std::is_trivially_copyable_v<T>&&!std::is_pointer_v<T>);Raw(&v,sizeof v);}
    void One(std::string& s){s.resize(Count(s.size(),1));if(!s.empty())Raw(s.data(),s.size());}
    template<class T> void One(std::vector<T>& v){
        if constexpr(std::is_trivially_copyable_v<T>){v.resize(Count(v.size(),sizeof(T)));if(!v.empty())Raw(v.data(),v.size()*sizeof(T));}
        else{v.resize(Count(v.size(),1));for(auto& x:v)One(x);}
    }
    template<class K,class T> void One(std::unordered_map<K,T>& m){
        size_t n=Count(m.size(),1);
        if(!reads){for(auto& [k,v]:m){K key=k;One(key);One(v);}return;}
        m.clear();while(n--&&good){K k{};One(k);One(m[k]);}
    }
    void One(Days::Worn& w){(*this)(w.nx,w.ny,w.nz,w.cell,w.age);}
    void One(Days::Person& p){
        (*this)(p.foot,p.look,p.spot,p.who,p.way,p.goal,p.home,p.next,p.purse,p.notice,p.mood,p.due,p.spoke,p.day,p.felt,p.toward,p.indoors,p.faces,p.title,p.works,p.hours,p.bench);
        (*this)(p.duty,p.spare,p.need,p.heart,p.tool,p.steps,p.chore,p.left,p.act,p.at,p.load,p.many,p.road,p.idle,p.posted,p.asleep,p.visited,p.mark,p.marked);
    }
    void One(Days::Post& p){(*this)(p.name,p.at,p.face,p.wide,p.goal,p.room,p.job,p.block,p.act,p.heads,p.hands,p.store,p.strip,p.home,p.site,p.stock,p.want,p.coming,p.claimed,p.spots,p.walls);}
    void One(Days::Job& j){(*this)(j.block,j.goal,j.at,j.name,j.why,j.notice,j.cells,j.parts,j.next,j.part,j.post,j.cost,j.used,j.real,j.rank,j.half,j.fire,j.smoke);}
    void One(Days::Opening& o){(*this)(o.post,o.why,o.all,o.who);}
    void One(World::Reading& r){(*this)(r.says,r.meant,r.all,r.each,r.daily,r.stop,r.build,r.work);}
    void One(Days::Notice& n){(*this)(n.id,n.hour,n.text,n.heard,n.read,n.lasting,n.whom,n.thought,n.each,n.paid,n.short_,n.daily,n.over,n.closed);}
    void One(World::Event& e){(*this)(e.hour,e.last,e.what,e.place,e.found,e.at,e.weight,e.count,e.kind,e.id,e.player,e.told);}
    void One(World::Chronicle& c){(*this)(c.all,c.next);}
    void One(World::Beat& b){(*this)(b.actor,b.verb,b.thing,b.other,b.hours,b.why);}
    void One(World::Verdict& v){(*this)(v.kind,v.life,v.mood,v.days,v.build,v.read,v.thread,v.beats);}
    void One(World::Design::Part& p){(*this)(p.block,p.count,p.place,p.why);}
    void One(World::Design& p){(*this)(p.plan,p.name,p.parts);}
    void One(Days& d){
        (*this)(d.hour,d.merged,d.folk,d.stand,d.board,d.boardGoal,d.fields,d.watch,d.streets.goal,d.streets.doors,d.people,d.posts,d.openings,d.rites,d.made,d.eaten,d.sold,d.lamps);
        (*this)(d.treasury,d.prosperity,d.life,d.lifeOf,d.lifeUntil,d.jobs,d.adopted,d.design,d.wish,d.wished,d.thoughts,d.giant,d.seen,d.chronicle,d.will,d.feeling,d.pondered,d.dawn);
        (*this)(d.worn,d.owner,d.houses,d.notices,d.sentCount,d.throve,d.grew,d.slack);
        for(auto& k:d.knows)One(k);
    }
};
constexpr std::uint32_t ledgerMark=0x31444c48u;        // "HLD1"
std::uint32_t LedgerForm(){
    std::uint32_t h=8;
    for(size_t n:{sizeof(Days::Step),sizeof(Days::Chore),sizeof(Days::Spot),sizeof(Days::Put),sizeof(Days::Job::Part),sizeof(Days::Lamp),sizeof(Days::Rite),size_t(Days::goods),size_t(Days::souls),size_t(Acts),size_t(Blocks)})h=h*131u+std::uint32_t(n);
    return h;
}
std::filesystem::path HoldingFile(){
    wchar_t path[1024]{};
    if(const DWORD n=GetEnvironmentVariableW(L"DX12_CROWN_HOLDING",path,1024);n&&n<1024)return path;
    if(GetEnvironmentFloat(L"DX12_CROWN_BENCH",0)>0)return {};      // a film begins with the first morning
    const DWORD n=GetModuleFileNameW(nullptr,path,1024);
    return n&&n<1024?std::filesystem::path(path).parent_path()/L"Saves"/L"holding.sav":std::filesystem::path{};
}
}
// The holding as numbers. The city itself is not in it: only where it differs from the plan.
std::string Play::Pack(){
    auto& d=days;
    for(auto& p:d.people)if(p.physical){device.LandActor(p.who);p.physical=false;p.way=Days::Person::Stand;}
    Reckon();City();                       // what broke and what was mended by hand goes into `worn`
    Ledger l;
    std::uint32_t mark=ledgerMark,form=LedgerForm();
    l(mark,form,d);
    std::vector<std::pair<U,float>> dug;
    const auto& now=matter.land.heights;const auto& was=d.first->terrain.heights;
    if(now.size()==was.size())for(U i=0;i<now.size();++i)if(std::abs(now[i]-was[i])>.01f)dug.push_back({i,now[i]});
    U n=U(dug.size());l(n);
    for(auto& [i,y]:dug)l(i,y);
    return std::move(l.data);
}
// The other way, and then `hours` that nobody has seen.
bool Play::Unpack(const std::string& data,double hours){
    auto& d=days;
    Ledger l;l.data=data;l.reads=true;
    std::uint32_t mark=0,form=0;
    l(mark,form);
    if(!l.good||mark!=ledgerMark||form!=LedgerForm()){std::printf("[Away] the file is of another version; a new holding begins\n");return false;}
    auto fresh=std::make_unique<Days>();
    l(*fresh);
    U n=0;l(n);
    std::vector<std::pair<U,float>> dug(l.good&&size_t(n)*8<=data.size()-l.at?n:0);
    for(auto& [i,y]:dug)l(i,y);
    if(!l.good||fresh->people.empty()||fresh->posts.size()<=AtYard){std::printf("[Away] the file is damaged; a new holding begins\n");return false;}
    Hush();
    auto& f=*fresh;
#define TAKE(x) d.x=std::move(f.x)
    TAKE(hour);TAKE(merged);TAKE(folk);TAKE(stand);TAKE(board);TAKE(boardGoal);TAKE(fields);TAKE(watch);TAKE(people);TAKE(posts);TAKE(openings);TAKE(rites);TAKE(eaten);TAKE(sold);TAKE(lamps);
    TAKE(treasury);TAKE(prosperity);TAKE(life);TAKE(lifeOf);TAKE(lifeUntil);TAKE(jobs);TAKE(adopted);TAKE(design);TAKE(wish);TAKE(wished);TAKE(thoughts);TAKE(giant);TAKE(seen);TAKE(chronicle);TAKE(will);
    TAKE(feeling);TAKE(pondered);TAKE(dawn);TAKE(worn);TAKE(owner);TAKE(houses);TAKE(notices);TAKE(sentCount);TAKE(throve);TAKE(grew);TAKE(slack);
#undef TAKE
    std::copy(std::begin(f.made),std::end(f.made),std::begin(d.made));
    for(U k=0;k<Days::souls;++k)d.knows[k]=std::move(f.knows[k]);
    d.streets.goal=std::move(f.streets.goal);d.streets.doors=f.streets.doors;d.streets.n=160;
    std::fill(std::begin(d.sheet.slot),std::end(d.sheet.slot),~0u);
    d.sent.clear();d.things.clear();d.lines.clear();d.put.clear();d.works.clear();d.harms.clear();d.pits.clear();d.asking=0;d.question=0;d.audited=-9;d.calm=99;
    for(auto& p:d.people){p.task=0;p.physical=false;p.trail.clear();p.aimed=false;if(p.way>=Days::Person::Flee)p.way=Days::Person::Stand;}
    d.crowd.assign(Battle::Troops,{});for(auto& r:d.crowd)r.deadTime=-1;
    // What was built since is added to the plan in the same order as then, or `worn` would mean other blocks.
    auto& plan=*d.first;
    plan.sites.resize(d.planned[0]);plan.masses.resize(d.planned[1]);plan.detail.resize(d.planned[2]);d.signs.clear();
    std::vector<Days::Job*> stands;
    for(auto& j:d.jobs)if(j.real)stands.push_back(&j);
    std::sort(stands.begin(),stands.end(),[](const auto* a,const auto* b){return a->rank<b->rank;});
    for(auto* j:stands)Plant(*j);
    auto& land=matter.land.heights;
    if(land.size()==plan.terrain.heights.size()){land=plan.terrain.heights;for(const auto& [i,y]:dug)if(i<land.size())land[i]=y;}
    Survey(d.stand);
    if(hours>0)Elapse(hours);
    d.next=City();
    if(d.mind)d.mind->Rest();
    d.rebuild=true;
    return true;
}
// A block of the plan: all of it is gone.
void Play::Blank(U home){
    auto& d=days;
    if(home>=d.first->masses.size())return;
    auto& w=d.worn[home];
    if(w.cell.empty()){
        Fracture::Brick grid;
        const auto& m=d.first->masses[home];
        if(!grid.Reset(m.shape,m.pitch)){d.worn.erase(home);return;}
        const auto n=grid.Dimensions();
        w.nx=n.x;w.ny=n.y;w.nz=n.z;w.cell.assign(size_t(n.x)*n.y*n.z,1);w.age.assign(w.cell.size(),0);
    }
    std::fill(w.cell.begin(),w.cell.end(),std::uint8_t(0));
}
// Hours that nobody sees, by the same rules: 1.2 minutes at a time. A way takes as long as it is.
void Play::Elapse(double hours){
    auto& d=days;
    using P=Days::Person;
    static const TownsfolkGait gait=MeasureTownsfolkGait();
    const auto began=std::chrono::steady_clock::now();
    const double from=d.hour;
    constexpr float step=.02f;
    d.away=true;d.calm=99;
    const auto pace=[&](const P& p){return gait.walkSpeed*(.92f+.22f*Dice(p.who,40))*(p.load<Days::goods?.86f:1.f)/Days::calmRate;};    // m/h
    for(auto& p:d.people)if(p.way==P::Walk)p.road=20/pace(p);
    U tick=0;
    for(const double until=d.hour+hours;d.hour<until;++tick){
        d.hour+=step;
        for(auto& p:d.people)if(p.way==P::Walk&&(p.road-=step)<=0){
            p.way=p.indoors?P::Inside:P::Stand;p.road=0;p.speed=0;p.aimed=false;
            const V g=d.streets.goal[p.goal<d.streets.goal.size()?p.goal:0u];
            const float q=6.2832f*Dice(p.who,U(d.hour*9)),r=p.indoors?0.f:1.8f*Dice(p.who,U(d.hour*7));
            p.foot=p.marked&&!p.indoors?p.spot:g+V{r*std::cos(q),0,r*std::sin(q)};
            p.foot.y=matter.land.Sample(p.foot.x,p.foot.z);p.spot=p.foot;
            if(p.way==P::Stand)Arrive(p);
        }
        if(tick%12u==0){d.lampTick=0;Kindle(0);}
        Days_(step);
        // Trees that have grown again stand at once: there is no city to be built for them each night.
        if(tick%600u==0)Regrow();
        while(!d.openings.empty()){const auto o=d.openings.front();d.openings.erase(d.openings.begin());Vacancy(o);Hire({},o);}
    }
    d.away=false;d.rate=Days::calmRate;d.sent.clear();
    std::printf("[Away] %.1f days made up in %.0f ms: %s\n",(d.hour-from)/24,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-began).count(),Clock().c_str());
}
// He goes, for so many days: all of it is written down, let go, read again, and made up for.
void Play::Depart(double dayslong){
    auto& d=days;
    if(!d.lord||d.people.empty()||d.rebuild)return;
    // What he has written last is settled first, or the time would pass without it.
    if(!Dumb()&&d.leaving_<50&&(d.asking||!d.wish.empty()||!d.openings.empty()||std::any_of(d.notices.begin(),d.notices.end(),[](const auto& n){return !n.thought;}))){d.leave=dayslong;return;}
    d.leave=0;d.leaving_=0;
    // A house that he has not settled with the craftsman: the sheet is rolled up, the money goes back.
    if(d.sheet.stage!=Days::Sheet::Closed){d.treasury+=d.sheet.paid;d.sheet.paid=0;d.sheet.work={};d.sheet.stage=Days::Sheet::Closed;d.sheet.typing=false;Dismiss();}
    // Two months by the rules; what is longer is for the will to tell.
    dayslong=std::clamp(dayslong,.05,60.);
    const U g=tongue;
    const auto book=[&]{
        std::array<float,Days::goods> n{};
        for(U w=0;w<Wares;++w)n[w]=Supply(w);
        return n;
    };
    const auto had=book();
    const U folk=d.folk;const float bloom=d.prosperity;const long long gold=d.treasury;
    std::vector<std::string> titles;for(const auto& p:d.people)titles.push_back(p.title);
    d.absentFolk=folk;d.absentTitles=titles;d.absent=dayslong;
    const auto stands=[&]{std::vector<bool> s;for(const auto& j:d.jobs)s.push_back(j.next>=j.cells.size());return s;}();
    const auto cut=[&]{U n=0;for(const auto& s:d.posts[AtWood].spots)n+=s.stage>0;return n;};
    const U felled=cut();
    const auto data=Pack();
    std::printf("[Away] %s: he leaves for %.1f days; %zu bytes are all that stays\n",Clock().c_str(),dayslong,data.size());
    if(!Unpack(data,dayslong*24)){std::printf("[Away] it did not come back\n");return;}
    // What the steward has written down.
    auto& v=hud.day.report;
    v.clear();
    v.push_back(dayslong<1.5?Say(Tongue(g,"你离开了%d个钟头","You were away for %d hours","%d時間留守にした"),int(dayslong*24+.5)):Say(Tongue(g,"你离开了%d天","You were away for %d days","%d日間留守にした"),int(dayslong+.5)));
    v.push_back(Say(Tongue(g,"人口 %u → %u    繁荣度 %d → %d    金库 %lld → %lld","People %u → %u    Prosperity %d → %d    Treasury %lld → %lld","人口 %u → %u    繁栄度 %d → %d    金庫 %lld → %lld"),folk,d.folk,int(bloom+.5f),int(d.prosperity+.5f),gold,d.treasury));
    std::string up,still;
    for(size_t i=0;i<d.jobs.size();++i){
        const auto& j=d.jobs[i];
        if(j.next<j.cells.size())still+=(still.empty()?"":Tongue(g,"、",", ","、"))+j.name+" "+std::to_string(100*j.next/std::max<size_t>(1,j.cells.size()))+"%";
        else if(i>=stands.size()||!stands[i])up+=(up.empty()?"":Tongue(g,"、",", ","、"))+j.name;
    }
    if(!up.empty())v.push_back(Tongue(g,"盖好了：","Built: ","完成：")+up);
    if(!still.empty())v.push_back(Tongue(g,"还在盖：","Being built: ","建設中：")+still);
    std::string moved;U many=0;
    for(size_t i=0;i<d.people.size();++i)if(i>=titles.size()||titles[i]!=d.people[i].title){if(++many<=4)moved+=(moved.empty()?"":Tongue(g,"、",", ","、"))+Called(U(i),g)+Tongue(g,"（"," (","（")+d.people[i].title+Tongue(g,"）",")","）");}
    if(many)v.push_back(Tongue(g,"换了活计：","New work: ","仕事が変わった：")+moved+(many>4?Tongue(g,"等"," and others","ほか"):""));
    const auto has=book();std::string wares_;
    for(U w=0;w<Wares;++w)if(w!=Water&&std::abs(has[w]-had[w])>=1)wares_+=std::string(wares_.empty()?"":"   ")+wares[w][g]+(has[w]>had[w]?" +":" -")+std::to_string(int(std::abs(has[w]-had[w])+.5f));
    if(!wares_.empty())v.push_back(wares_);
    if(cut()>felled)v.push_back(Say(Tongue(g,"树林里少了%u棵树","%u trees fewer in the wood","森の木が%u本減った"),cut()-felled));
    U hungry=0;for(const auto& p:d.people)hungry+=p.need[Days::Fed]<25;
    if(hungry)v.push_back(Say(Tongue(g,"%u个人在挨饿","%u of them go hungry","%u人が飢えている"),hungry));
    for(const auto& line:v)std::printf("[Away]   %s\n",line.c_str());
    hud.day.reportLeft=22;
    // The rest is not in the numbers: the will thinks of it (Meanwhile), as soon as it is awake.
    d.absence.clear();
    if(dayslong>=1){
        for(const auto& line:v)d.absence+=line+"\n";
        for(const auto& e:d.chronicle.all)if(!e.told&&!e.player)d.absence+="- "+e.what+"\n";
    }
    for(auto& e:d.chronicle.all)if(!e.player)e.told=true;
    // He comes up the road.
    foot=d.posts[AtGate].at+V{1.5f,0,-7};foot.y=matter.land.Sample(foot.x,foot.z);yaw=.0f;pitch=.02f;speed={};
}
// AI_NAV_WORLD_MEANWHILE. What may have come between people, out of how things really stand: who waits
// for whose wares, whose barrel is empty, who has moved in. Each is true; what they made of it is not here.
void Play::Causes(World::Scene& s){
    auto& d=days;
    const U g=tongue;
    using P=Days::Person;
    struct Maybe { float rank; U who,other; bool change; std::string text; };
    std::vector<Maybe> all;
    const auto say=[&](U who,U other,std::string text,float weight=1,bool change=false){
        all.push_back({Dice(who*17u+U(all.size()),d.chronicle.next+3u)*weight,who,other,change,std::move(text)});
    };
    const auto name=[&](U who){return Called(who,g);};
    const auto who_=[&](const auto& f)->U{U best=~0u;float top=-1;for(const P& p:d.people)if(f(p)){const float r=Dice(p.who,d.chronicle.next);if(r>top){top=r;best=p.who;}}return best;};
    const auto larder=[&](U home)->const Days::Post*{for(const auto& q:d.posts)if(q.home&&q.goal==home)return &q;return nullptr;};
    const auto next=[&](U home,const auto& f)->U{
        U best=~0u;float far_=1e9f;
        for(const P& p:d.people)if(p.home!=home&&f(p)){const float r=Length(Flat(d.streets.goal[p.home]-d.streets.goal[home]));if(r<far_){far_=r;best=p.who;}}
        return best;
    };
    const auto any=[](const P&){return true;};
    // Work that waits for work.
    for(U i=0;i<d.posts.size();++i){
        const auto& q=d.posts[i];const auto* r=q.home||q.site?nullptr:CraftOf(q.block);
        if(!r)continue;
        const U hand=who_([&](const P& p){return p.bench==i&&p.works[0]==Crafting;});
        if(hand==~0u)continue;
        for(U k=0;k<2;++k)if(r->in[k]<Wares&&q.stock[r->in[k]]<r->of[k]&&Supply(r->in[k])<3){
            const U w=r->in[k];
            const U maker=who_([&](const P& p){
                if(p.works[0]==Crafting&&p.bench<d.posts.size()){const auto* c=CraftOf(d.posts[p.bench].block);return c&&c->out==w;}
                return (w==Wood&&p.works[0]==Felling)||(w==Ore&&p.works[0]==Quarrying);
            });
            if(maker!=~0u&&maker!=hand)say(hand,maker,Say(Tongue(g,"%s老是停下来等%s，%s归%s管","the %s keeps standing still for want of %s, and the %s is up to %s","%sはいつも%sを待って止まる。%sは%sの受け持ち"),q.name.c_str(),wares[w][g],wares[w][g],name(maker).c_str()),1.5f);
        }
    }
    U cut=0;for(const auto& t:d.posts[AtWood].spots)cut+=t.stage>0;
    const U picks=who_([](const P& p){return p.works[0]==Gathering;}),axe=who_([](const P& p){return p.works[0]==Felling;});
    if(cut>8&&picks!=~0u&&axe!=~0u)say(picks,axe,Say(Tongue(g,"树林边砍空了一片，采果子得走得更远，树是%s砍的","the edge of the wood is cut bare, one has to go farther for berries; it was %s who cut it","林のほとりが切り開かれ、木の実採りに遠くまで行く。切ったのは%s"),name(axe).c_str()));
    // Two under one roof, one iron tool.
    for(const P& p:d.people)if(Manual(p)&&p.tool<=0&&Supply(Tools)<1)for(const P& o:d.people)if(o.home==p.home&&o.who!=p.who&&o.tool>0){say(p.who,o.who,Say(Tongue(g,"同住的%s手里有铁器，自己没有，堆场也领不到了","%s, who lives under the same roof, has an iron tool; there is none left in the yard for this one","同居の%sは鉄の道具を持っているが、自分にはなく、置き場にももうない"),name(o.who).c_str()),.8f);break;}
    // An empty barrel, a cold hearth, an empty larder.
    for(const P& p:d.people)if(const auto* q=larder(p.home)){
        const bool lone=q->heads==1;
        const U near_=next(p.home,any);if(near_==~0u)continue;
        if(q->stock[Food]<.6f){const U rich=next(p.home,[&](const P& o){const auto* l=larder(o.home);return l&&l->stock[Food]>3;});if(rich!=~0u)say(p.who,rich,Say(Tongue(g,"家里没粮了，隔壁%s家还有余粮","there is no food left at home; %s next door has some to spare","家に食べ物がない。隣の%sの家にはまだある"),name(rich).c_str()),1.4f);}
        else if(lone&&q->stock[Water]<.7f)say(p.who,near_,Say(Tongue(g,"一个人住，家里的水桶见底了，隔壁住着%s","lives alone, the water barrel is nearly empty; %s lives next door","一人暮らしで水桶が底をつきそう。隣は%s"),name(near_).c_str()),1.1f);
        else if(lone&&q->stock[Wood]<.4f)say(p.who,near_,Say(Tongue(g,"一个人住，家里没柴烧了，隔壁住着%s","lives alone and is out of firewood; %s lives next door","一人暮らしで薪が切れた。隣は%s"),name(near_).c_str()),1.1f);
    }
    for(const P& p:d.people)if(p.who>=d.absentFolk){const U near_=next(p.home,[&](const P& o){return o.who<d.absentFolk;});if(near_!=~0u)say(p.who,near_,Say(Tongue(g,"刚搬来，还没几个熟人，隔壁住着%s","has just moved in and hardly knows anybody; %s lives next door","越してきたばかりで知り合いが少ない。隣は%s"),name(near_).c_str()),1.3f);}
    // New work; and one who cannot get used to it.
    bool one=d.absent<3;
    for(const P& p:d.people)if(p.posted&&p.who<d.absentTitles.size()&&d.absentTitles[p.who]!=p.title){
        if(!one&&Dice(p.who,d.chronicle.next+9u)<.34f){one=true;say(p.who,~0u,Say(Tongue(g,"当了%s以后干不惯，总想着换个活","has been a %s for a while, cannot get used to it and would rather do something else","%sになったが慣れず、別の仕事がしたいと思っている"),p.title.c_str()),2.2f,true);}
        else say(p.who,~0u,Say(Tongue(g,"原来是%s，刚当上%s，手还生","was a %s and is a %s now, still new to it","もとは%s、%sになったばかりでまだ不慣れ"),d.absentTitles[p.who].c_str(),p.title.c_str()),.9f);
    }
    if(Supply(Food)>7.f*d.folk)if(const U f=who_([](const P& p){return p.works[0]==Farming;});f!=~0u)say(f,~0u,Tongue(g,"粮食多得堆场快放不下了，数他种得多","there is so much food that the yard hardly holds it, and most of it is of this one's growing","食べ物が置き場に入りきらないほどあり、一番作ったのはこの人"),1.1f);
    U poor=~0u,rich=~0u;
    for(const P& p:d.people){if(poor==~0u||p.purse<d.people[poor].purse)poor=p.who;if(rich==~0u||p.purse>d.people[rich].purse)rich=p.who;}
    if(poor!=~0u&&rich!=poor&&d.people[rich].purse-d.people[poor].purse>25)say(poor,rich,Say(Tongue(g,"兜里只剩%d块钱，村里数%s钱最多","has only %d coins left; %s has more than anybody","懐には%d枚しかない。村で一番持っているのは%s"),d.people[poor].purse,name(rich).c_str()),.9f);
    for(const P& p:d.people)if(p.works[0]==Duty&&p.duty!=Rest)for(const P& o:d.people)if(o.home==p.home&&o.who!=p.who&&o.spare==Frolic){say(p.who,o.who,Say(Tongue(g,"夜里守着村子，白天要补觉，同住的%s偏爱玩闹","keeps watch by night and has to sleep by day, but %s under the same roof likes to make merry","夜は村を守り昼に眠るのに、同居の%sは騒ぐのが好き"),name(o.who).c_str()));break;}
    std::sort(all.begin(),all.end(),[](const auto& a,const auto& b){return a.rank>b.rank;});
    d.cast.clear();
    const auto actor=[&](U who)->U{
        if(who==~0u)return ~0u;
        for(U k=0;k<d.cast.size();++k)if(d.cast[k]==who)return k;
        d.cast.push_back(who);s.actors.push_back({name(who),Nature(d.people[who]),""});return U(d.cast.size()-1);
    };
    // Each about somebody else, and no two of the same sort.
    std::vector<U> had;std::vector<std::string> sorts;
    for(const auto& m:all){
        if(s.causes.size()>=5)break;
        const std::string sort=Front(m.text,g==1?14:5);
        if(std::find(had.begin(),had.end(),m.who)!=had.end()||std::find(sorts.begin(),sorts.end(),sort)!=sorts.end())continue;
        had.push_back(m.who);sorts.push_back(sort);
        const U a=actor(m.who),b=actor(m.other);
        s.causes.push_back({m.text,a,b,m.change});
    }
}
// What the books do not hold.
void Play::Meanwhile(){
    auto& d=days;
    const U g=tongue;
    World::Scene s;s.language=g;
    Causes(s);
    d.absence.clear();
    if(s.causes.empty())return;
    auto ask=World::Meanwhile(s);
    ask.seed=d.chronicle.next*13u+1u;
    if(GetEnvironmentFlag(L"DX12_CROWN_DAYS_TRACE",false))std::printf("[Away] asked:\n%s\n",ask.user.c_str());
    d.voiceKnown=ask.user;for(const auto& l:hud.day.report)d.voiceKnown+=l;
    d.question=d.mind->Submit(std::move(ask));
    if(d.question){d.asking=7;d.asked_=0;d.scene=std::move(s);}
}
void Play::Befall(const std::vector<World::Happening>& all){
    auto& d=days;
    const U g=tongue;
    for(const auto& h:all){
        if(h.who>=d.cast.size())continue;
        if(const char* why=Unfounded(h.what,d.voiceKnown)){std::printf("[Away] not so (%s): %s\n",why,h.what.c_str());continue;}
        auto& p=d.people[d.cast[h.who]];
        p.mood=h.mood;p.felt=d.hour;Learn(p,h.what);
        if(h.other<d.cast.size())Learn(d.people[d.cast[h.other]],h.what);
        for(auto& o:d.people)if(o.home==p.home&&o.who!=p.who)Learn(o,h.what);
        Witness(700+p.who,h.what,p.foot,.4f,60,false,0);
        d.chronicle.all.back().told=true;
        std::printf("[Away] %s%s | %s\n",h.what.c_str(),h.change?" (wants other work)":"",World::Name(World::Mood(h.mood),g));
        hud.day.report.push_back(Tongue(g,"听说，","They say: ","聞くところでは、")+h.what);
        hud.day.reportLeft=std::max(hud.day.reportLeft,16.f);
        if(!h.change)continue;
        // It is settled like any other work; whoever is needed at the place that he leaves is found next.
        const U bench=p.posted?p.bench:~0u;
        d.openings.push_back({~0u,h.what,false,p.who});
        if(bench<d.posts.size()&&!d.posts[bench].strip&&CraftOf(d.posts[bench].block))d.openings.push_back({bench,"",false});
    }
}
// The game is closed: it goes on from here the next time.
void Play::Keep(){
    if(!days.lord||days.people.empty()||!ready||!days.resumed)return;
    const auto file=HoldingFile();
    if(file.empty())return;
    std::error_code e;
    std::filesystem::create_directories(file.parent_path(),e);
    days.treasury+=days.sheet.paid;                       // a house half done is not kept, nor paid
    const auto data=Pack();
    days.treasury-=days.sheet.paid;
    const auto part=std::filesystem::path(file).concat(L".part");
    {std::ofstream out(part,std::ios::binary);out.write(data.data(),std::streamsize(data.size()));if(!out){std::printf("[Away] could not write the file\n");return;}}
    std::filesystem::rename(part,file,e);
    std::printf("[Away] kept: %zu bytes, %s%s\n",data.size(),Clock().c_str(),e?" (not renamed)":"");
}
void Play::Resume(){
    if(days.resumed)return;
    days.resumed=true;
    const auto file=HoldingFile();
    if(file.empty()||GetEnvironmentFlag(L"DX12_CROWN_HOLDING_NEW",false))return;
    std::ifstream in(file,std::ios::binary);
    if(!in)return;
    const std::string data((std::istreambuf_iterator<char>(in)),{});
    if(Unpack(data,0))std::printf("[Away] goes on: %s\n",Clock().c_str());
}
