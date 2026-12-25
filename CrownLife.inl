// AI_NAV_CROWN_LIFE. How people live on the lord's land, by rules alone: the model is not asked.
// Everybody has needs that fall by the hour, hours for sleep, meals, work and leisure, and a few
// kinds of work, the first one first. Who has nothing in hand looks what there is to do (Habit):
// what the body cannot wait for, then what the hour is for. Work is taken from what there is:
// a ripe furrow, a tree, a load that lies in one place and is wanted in another. Whoever takes
// it speaks for it, so nobody else sets out for the same (Days::Chore), and then does one step
// after another: go there, be at it for so long, and something comes of it (Conclude).
// Wares are where they lie: food is eaten out of the larder of a home, water is carried from
// the well, iron takes ore and charcoal that somebody brought, a house takes wood and stone.
// Order of decision, the order in which work is chosen (urgency, trade, distance), and the
// hours that needs last are those of MountainCore's goals, jobs and needs (Rocket Jump
// Technology, MIT: ThirdParty/MountainCore), with three meals in the place of two.
// The will (World::Arrange) may later change trades and hours; it changes this data, no code.
// Included in CrownDays.inl.
namespace {
enum Act:std::uint8_t { Rest, Eat, Till, Fell, Mine, Forge, Stoke, Sell, Fetch, Stand, Rounds, Chat, Drink, Pray, Raise_, Pick, Frolic, Acts };
struct Deed { const char* name[3]; std::uint8_t body[3]; bool yields; };     // body: TownWork, one after another
constexpr Deed acts[Acts]={
    {{"在家歇着","rest at home","家で休む"},{},false},{{"吃饭","eat","食べる"},{},false},
    {{"下田","work the field","畑仕事"},{Hoeing,Hoeing,Pulling},true},{{"砍柴","fell and split wood","木を切る"},{Chopping,Chopping,Chopping},true},
    {{"挖矿","dig ore","鉱石を掘る"},{Digging,Digging,Digging},true},{{"打铁","work the anvil","鉄を打つ"},{Hammering,Hammering,Holding},true},
    {{"烧火","tend the fire","火の番"},{Kneeling,Holding,Kneeling},true},{{"卖东西","sell things","物を売る"},{Joyful,Holding,Nodding},true},
    {{"搬东西","carry things","物を運ぶ"},{Pulling,Pulling,Pulling},true},{{"站岗","stand guard","見張りに立つ"},{},false},
    {{"巡逻","make the rounds","見回る"},{},false},{{"闲聊","talk","おしゃべり"},{Joyful,Nodding,Refusing},false},
    {{"喝酒","drink","酒を飲む"},{Drinking,Drinking,Joyful},false},{{"祈祷","pray","祈る"},{Kneeling},false},
    {{"盖房子","build","建てる"},{Hammering,Hammering,Holding},true},{{"采果子","gather","木の実を採る"},{Pulling,Pulling,Kneeling},true},
    {{"玩闹","play and dance","遊ぶ"},{Dancing,Joyful,Dancing},false}};
enum Ware:U { Food, Water, Wood, Stone, Ore, Coal, Iron, Tools, Wares };
constexpr const char* wares[Wares][3]={{"粮食","food","食べ物"},{"水","water","水"},{"木头","wood","木"},{"石头","stone","石"},{"矿石","ore","鉱石"},{"木炭","charcoal","木炭"},{"铁","iron","鉄"},{"铁器","ironware","鉄器"}};
constexpr float loads[Wares]={6,2,6,4,4,6,4,6};              // that one brings at a time
constexpr float ample[Wares]={180,0,80,40,36,30,24,24};      // in the yard: more is not made
// What one can be good for. The order in Person::works is the order in which one looks.
enum Toil_:std::uint8_t { NoToil, Farming, Felling, Quarrying, Watering_, Building, Crafting, Gathering, Hauling, Duty };
enum End:std::uint8_t { Nothing, Take, Give, Reaped, Made, Shift, Ate, Drank, Slept, Equipped, Served, Sold };
// What a finished block is for: what one does there, what goes in, what comes out, h for one round.
struct Craft { U block; Act act; U in[2]; float of[2]; U out; float gives,hours; U room; };
constexpr Craft crafts[]={{1,Till,{Wares,Wares},{},Wares,0,0,1},{3,Stand,{Wares,Wares},{},Wares,0,0,1},{4,Mine,{Wares,Wares},{},Ore,1,.45f,2},{5,Stoke,{Ore,Coal},{2,1},Iron,1,1.1f,1},{6,Forge,{Iron,Coal},{1,1},Tools,1,1.2f,1},
    {7,Stoke,{Wood,Wares},{2,0},Coal,2,1.3f,1},{8,Fetch,{Wares,Wares},{},Wares,0,0,1},{9,Sell,{Tools,Food},{1,1},Wares,0,.6f,1},{10,Sell,{Food,Water},{1,1},Wares,0,.6f,1},{11,Fetch,{Wares,Wares},{},Wares,0,0,1},{12,Pray,{Wares,Wares},{},Wares,0,0,1},{15,Chat,{Wares,Wares},{},Wares,0,0,2}};
const Craft* CraftOf(U block){for(const auto& c:crafts)if(c.block==block)return &c;return nullptr;}
// What the sites still wait for, and how much of a ware is enough: little of what nobody uses.
float Owed(const Days& d,U ware){
    float n=0;
    for(const auto& q:d.posts)if(q.site){const auto& j=d.jobs[q.job];n+=std::max(0.f,j.cost[ware]-j.used[ware]-q.stock[ware]-q.coming[ware]);}
    return n;
}
float Enough(const Days& d,U ware){
    if(ware<Ore||ware==Tools)return ample[ware]+Owed(d,ware);
    for(const auto& q:d.posts)if(!q.store&&!q.site&&q.want[ware]>0)return ample[ware];
    return 8;
}
// Whose home it is; on the lord's land the bakery of the city is a cabin like the others.
std::string Hearth(U who,U g){return g==1?Called(who,g)+"'s home":Called(who,g)+Tongue(g,"家","","の家");}
// Wood and stone that a block takes.
constexpr float bills[][2]={{14,6},{2,0},{8,0},{8,0},{8,2},{2,12},{8,6},{2,5},{16,8},{5,0},{22,10},{12,0},{3,3},{0,4},{1,2},{10,10}};
enum Spot:U { AtHome=~0u, AtSquare=0, AtWell, AtWood, AtSlope, AtGate, AtYard, AtField };
struct Trade { const char* title[3]; U heads; std::uint8_t works[5]; float from,to; };
constexpr Trade trades0[]={
    {{"农夫","farmer","農夫"},5,{Farming,Hauling},6,18},{{"樵夫","woodcutter","きこり"},2,{Felling,Hauling},7,18},
    {{"挑水工","water carrier","水くみ"},1,{Watering_,Hauling},6,17},{{"木匠","carpenter","大工"},1,{Building,Felling,Hauling},7,18},
    {{"采集人","gatherer","採集人"},1,{Gathering,Farming,Hauling},7,17},{{"民兵","militiaman","自警団員"},1,{Duty},17,5},
    {{"帮工","day labourer","手伝い"},4,{Hauling,Building,Farming,Felling},7,18},{{"老人","elder","年寄り"},0,{Farming},9,16},
    {{"石匠","mason","石工"},0,{Building,Quarrying,Hauling},7,18}};
constexpr U Labourer=6,Farmer=0;
// Which hours are for what, for work from `from` to `to` o'clock.
std::array<std::uint8_t,24> Daily(float from,float to){
    std::array<std::uint8_t,24> h;h.fill(Days::Free);
    float span=to-from;if(span<=0)span+=24;
    const auto set=[&](float a,float b,U bits){for(float t=std::floor(a+.5f);t<b-.4f;t+=1)h[size_t(int(t)+48)%24]=std::uint8_t(bits);};
    set(from+24-9,from+24-1,Days::Asleep);
    set(from-1,from,Days::Meals);
    set(from,from+span,Days::Working);
    if(span>6){const float noon=from<11.5f&&from+span>13.5f?12.f:from+.5f*span;set(noon,noon+1,Days::Meals);}
    set(from+span,from+span+1,Days::Meals|Days::Free);
    return h;
}
V Flat(V a){return {a.x,0,a.z};}
// Where the pile of one ware is, from where a store or a heap has its things.
V Lane(U ware){static constexpr float x[Wares]={-4.4f,0,-1.6f,1.1f,3.0f,4.6f,3.0f,4.6f},z[Wares]={0,0,0,0,-.6f,-.6f,1.5f,1.5f};return {x[ware],0,z[ware]};}
}
// The square nearest to `at`, not nearer than `lo`, on which one can stand and work at it.
bool Play::Foothold(V at,V side,float lo,float hi,V& stand) const {
    const auto& s=days.streets;
    if(s.steps.empty())return false;
    float best=1e9f;
    const int r=int(hi/s.cell)+1,x=int((at.x-s.lo.x)/s.cell),z=int((at.z-s.lo.z)/s.cell);
    for(int b=z-r;b<=z+r;++b)for(int a=x-r;a<=x+r;++a){
        if(a<0||b<0||a>=int(s.n)||b>=int(s.n))continue;
        const U i=U(a)+s.n*U(b);
        if(!s.open[i]||s.steps[0][i]==65535)continue;
        const V m=s.Middle(i);const float l=Length(Flat(m-at));
        if(l<lo||l>hi)continue;
        const float score=l-.5f*Dot(Unit(Flat(m-at)+V{.001f,0,0}),side);
        if(score<best){best=score;stand=m;}
    }
    return best<1e8f;
}
// The places that are there from the start, and who does what. Called once people live here.
void Play::Settle(){
    auto& d=days;
    const U g=tongue;
    d.posts.clear();d.openings.clear();d.rites.clear();
    for(auto& m:d.made)m=0;d.eaten=0;d.sold=d.spoil=0;d.audited=d.hour;
    const auto post=[&](std::string name,V at,V face,float wide,U room)->Days::Post&{
        Days::Post p;V stand;
        p.name=std::move(name);p.face=face;p.wide=wide;p.room=room;
        at.y=matter.land.Sample(at.x,at.z);
        p.at=at;p.goal=Reachable(at,12,stand)?Goal(stand):0;
        if(p.goal)p.at=stand;
        else std::printf("[Life] no way to %s\n",p.name.c_str());
        d.posts.push_back(std::move(p));
        return d.posts.back();
    };
    const auto near_=[&](Days::Post& p,unsigned what,float left){
        U k=0;
        for(V m:FrontierMarks(what)){
            ++k;
            if(Length(Flat(m-p.at))>(what?58:95)||std::abs(m.x)>97||std::abs(m.z)>99)continue;
            m.y=matter.land.Sample(m.x,m.z);
            Days::Spot s;s.at=m;s.left=left;s.grown=what&&(k-1)%3u?1.f:0.f;
            if(Foothold(m,Unit(Flat(p.at-m)+V{.001f,0,0}),what?.9f:.75f,what?3.4f:2.6f,s.stand))p.spots.push_back(s);
        }
    };
    const V c=d.board;
    post(Tongue(g,"村中间","the square","広場"),c+V{0,0,-9},c+V{0,0,-9},7.5f,99);
    post(Tongue(g,"水井","the well","井戸"),V{-7.5f,0,-5.8f},V{-7.5f,0,-3.5f},1.6f,8);
    near_(post(Tongue(g,"树林边","the edge of the wood","林のそば"),V{51,0,51},V{66,0,66},3.f,40),0,10);
    // The blocks of each tree, by which it is taken out of the city and put back.
    for(auto& s:d.posts[AtWood].spots)for(const auto& t:matter.trees)if(Length(Flat(t.foot-s.at))<1.6f&&t.stem<d.from.size()&&t.tile<d.from.size()){s.stem=d.from[t.stem];s.crown=d.from[t.tile];break;}
    near_(post(Tongue(g,"北坡","the northern slope","北の坂"),V{-12,0,79},V{-12,0,96},3.f,20),1,8);
    post(Tongue(g,"村口","the entrance","村の入口"),V{0,0,-60},V{0,0,-90},4.f,8);
    auto& yard=post(Tongue(g,"堆场","the yard","置き場"),yardAt+V{0,0,-2.6f},yardAt,1.8f,20);
    yard.store=true;for(U w=0;w<Wares;++w)yard.want[w]=ample[w];
    // What the first carts brought.
    yard.stock[Food]=46;yard.stock[Wood]=34;yard.stock[Stone]=18;yard.stock[Tools]=6;
    U field=0;
    for(const V f:{V{-56,0,14},V{-56,0,-12},V{56,0,16},V{56,0,-10}}){
        auto& p=post(Tongue(g,"农田","the field","畑"),f+V{f.x<0?10.6f:-10.6f,0,0},f,2.4f,6);
        p.strip=true;Furrows(p,f,17,14,1.35f,-9.5f+.675f,.27f*float(field)+.06f);++field;
    }
    // Homes: a larder, a barrel, firewood by the wall.
    for(U k=1;k<d.streets.doors;++k){
        Days::Post p;
        p.goal=k;p.at=p.face=d.streets.goal[k];p.wide=.9f;p.home=true;p.room=2;
        for(const auto& o:d.people)if(o.home==k){if(!p.heads)p.name=Hearth(o.who,g);++p.heads;}
        p.room=std::max(1u,p.heads);          // who comes needs a new cabin
        p.walls=d.houses[k];p.face=(p.walls.lo+p.walls.hi)*.5f;
        if(p.heads){p.stock[Food]=1.2f*p.heads+2.4f*Dice(k,61);p.stock[Water]=.6f*p.heads+2.f*Dice(k,62);p.stock[Wood]=1+3*Dice(k,63);}
        d.posts.push_back(std::move(p));
    }
    // The five and their trades: the watch is Hagen's, the bench Ren's; Alma is a mason, Ada is old.
    static constexpr U known[Days::named]={7,3,8,5,2};
    U taken[std::size(trades0)]{};
    const auto give=[&](Days::Person& p,U k){
        const auto& t=trades0[k];
        p.title=t.title[g];std::copy(std::begin(t.works),std::end(t.works),p.works.begin());p.hours=Daily(t.from,t.to);
        p.bench=~0u;p.duty=Chat;p.spare=std::uint8_t(p.who%5u==1?Drink:p.who%7u==3?Pray:Chat);p.posted=false;
        if(t.works[0]==Farming)p.bench=AtField+taken[k]%4u;
        if(t.works[0]==Duty){p.bench=AtGate;p.duty=Stand;}
        ++taken[k];
    };
    for(auto& p:d.people)if(p.who<Days::named)give(p,known[p.who]);
    if(d.people.size()>3)d.people[3].hours=Daily(6,17);        // he has the day, the other the night
    for(auto& p:d.people)if(p.who>=Days::named){
        // Spread over the households, so that no door lets out one trade alone.
        const U who=((p.who-Days::named)*7u+3u)%U(d.people.size()-Days::named);U kind=Labourer,left=0;
        for(U k=0;k<std::size(trades0);++k){left+=trades0[k].heads;if(who<left){kind=k;break;}}
        give(p,kind);
    }
    Audit();
    std::printf("[Life] %zu places;",d.posts.size());
    for(U k=0;k<std::size(trades0);++k)std::printf(" %s %u",trades0[k].title[1],taken[k]);
    std::printf("; %zu trees, %zu stones in reach\n",d.posts[AtWood].spots.size(),d.posts[AtSlope].spots.size());
    // The day has begun: they are up, have eaten, and are where they are at this hour.
    for(auto& p:d.people){
        p.next=0;p.way=Days::Person::Inside;p.goal=p.home;p.steps.clear();p.chore={};
        p.need[Days::Fed]=80+18*Dice(p.who,71);p.need[Days::Quenched]=74+22*Dice(p.who,72);p.need[Days::Rested]=82+12*Dice(p.who,73);p.need[Days::Merry]=40+40*Dice(p.who,74);
        p.heart=50+18*Dice(p.who,75);
        Habit(p);
        if(p.way==Days::Person::Walk&&p.goal<d.streets.goal.size()&&Dice(p.who,31)<.8f){
            const V to=p.marked?p.spot:d.streets.goal[p.goal];
            p.foot=to+(p.marked?V{}:V{1.6f*Dice(p.who,33)-.8f,0,1.6f*Dice(p.who,34)-.8f});
            p.foot.y=matter.land.Sample(p.foot.x,p.foot.z);p.trail.clear();
            if(p.marked)p.aimed=true;
        }
    }
}
// Rows of a field, in pieces that one works at in one go. `age`: how far it is grown.
void Play::Furrows(Days::Post& p,V at,float x,int rows,float apart,float first_,float age){
    for(int k=0;k<rows;++k)for(int j=0;j<6;++j){
        Days::Spot s;
        s.at={at.x-.5f*x+x*(j+.5f)/6,0,at.z+first_+apart*k};
        s.at.y=matter.land.Sample(s.at.x,s.at.z);s.stand=s.at+V{0,0,-.62f};
        if(age>=0){s.grown=std::fmod(age+.16f*float(k)/rows+.05f*Dice(U(k*7+j),81),1.12f);s.stage=s.grown>=1?2:1;s.grown=std::min(1.f,s.grown);}
        p.spots.push_back(s);
    }
}
// How much there is of something, wherever it may be taken from or is on its way.
float Play::Supply(U ware) const {
    float n=0;
    for(const auto& q:days.posts)if(!q.home&&!q.site&&(q.store||q.want[ware]<=0))n+=q.stock[ware];
    for(const auto& p:days.people)if(p.load==ware)n+=p.many;
    return n;
}
// The claims are held against what people really do, as work that nobody is at would wait for ever.
void Play::Audit(){
    auto& d=days;
    U sites=0;
    for(auto& q:d.posts){
        std::fill(std::begin(q.coming),std::end(q.coming),0.f);std::fill(std::begin(q.claimed),std::end(q.claimed),0.f);
        q.hands=0;for(auto& s:q.spots)s.who=~0u;
        if(q.home){const float n=float(q.heads);q.want[Food]=n?1.5f+2.5f*n:0;q.want[Water]=n?1.f+2.f*n:0;q.want[Wood]=n?4.f:0;}
        if(q.site){
            // Three at a time; the first one that was wanted comes first.
            const auto& j=d.jobs[q.job];const bool open=sites++<3;
            for(U w=0;w<Wares;++w)q.want[w]=open?std::max(0.f,j.cost[w]-j.used[w]):0.f;
        }
    }
    for(const auto& p:d.people){
        const auto& c=p.chore;
        if(c.to<d.posts.size()&&c.ware<Wares)d.posts[c.to].coming[c.ware]+=c.many;
        if(c.from<d.posts.size()&&c.ware<Wares&&!c.took)d.posts[c.from].claimed[c.ware]+=c.many;
        if(c.post<d.posts.size()){
            auto& q=d.posts[c.post];
            if(c.spot<q.spots.size())q.spots[c.spot].who=p.who;
            if(c.hands){++q.hands;if(c.work==Crafting)if(const auto* r=CraftOf(q.block))for(U k=0;k<2;++k)if(r->in[k]<Wares&&r->act!=Sell)q.claimed[r->in[k]]+=r->of[k];}
        }
    }
}
// What somebody had set out to do is left; what is in his hands stays there.
void Play::Drop(Days::Person& p){
    auto& d=days;
    auto& c=p.chore;
    if(c.to<d.posts.size()&&c.ware<Wares)d.posts[c.to].coming[c.ware]-=c.many;
    if(c.from<d.posts.size()&&c.ware<Wares&&!c.took)d.posts[c.from].claimed[c.ware]-=c.many;
    if(c.post<d.posts.size()){
        auto& q=d.posts[c.post];
        if(c.spot<q.spots.size())q.spots[c.spot].who=~0u;
        if(c.hands){q.hands-=q.hands>0;if(c.work==Crafting)if(const auto* r=CraftOf(q.block))for(U k=0;k<2;++k)if(r->in[k]<Wares&&r->act!=Sell)q.claimed[r->in[k]]-=r->of[k];}
    }
    c={};p.steps.clear();p.trail.clear();p.asleep=p.marked=false;p.left=0;p.at=~0u;p.act=Rest;
}
// The first of the steps begins: off to where it is.
void Play::SetOut(Days::Person& p){
    Turn(p);
    auto& d=days;
    if(!d.away||p.way!=Days::Person::Walk)return;
    // Nobody sees him go: only how long it takes, by the tables of steps where there is one.
    static const TownsfolkGait gait=MeasureTownsfolkGait();
    const auto& s=d.streets;
    const U c=s.At(p.foot.x,p.foot.z);
    float way=p.marked?1.22f*Length(Flat(p.spot-p.foot)):0.f;
    if(!p.marked&&p.goal<s.steps.size())way=c!=~0u&&s.steps[p.goal][c]<65535?.1f*Days::Streets::cell*s.steps[p.goal][c]:1.3f*Length(Flat(s.goal[p.goal]-p.foot));
    p.road=std::max(0.f,way-1)*Days::calmRate/(gait.walkSpeed*(.92f+.22f*Dice(p.who,40))*(p.load<Days::goods?.86f:1.f));
    p.aimed=false;
}
void Play::Turn(Days::Person& p){
    auto& d=days;
    using P=Days::Person;
    if(p.steps.empty())return;
    const auto& s=p.steps.front();
    const bool there=p.way!=P::Walk&&p.goal==s.goal&&(p.way==P::Inside)==s.indoors;
    p.left=s.hours;p.act=s.act;p.at=s.post;p.asleep=false;p.trail.clear();p.stride=0;
    p.aimed=p.faces=p.marked=false;p.goal=s.goal;p.indoors=s.indoors;
    if(s.post<d.posts.size()){
        const auto& q=d.posts[s.post];
        if(s.spot<q.spots.size()){
            const auto& o=q.spots[s.spot];
            p.spot=o.stand;p.mark=o.at;p.marked=true;
            if(Length(Flat(p.spot-p.foot))>.3f){Route(p,p.spot);p.way=P::Walk;p.aimed=p.trail.empty()&&Length(Flat(p.spot-p.foot))<6;}
            else p.way=P::Stand;
            return;
        }
        if(q.store&&p.chore.ware<Wares&&(s.end==Take||s.end==Give||s.end==Equipped)){
            // Before the pile that it is about.
            p.mark=yardAt+Lane(p.chore.ware);p.marked=true;
            for(U k=0;k<7;++k){
                p.spot=p.mark+V{((k+1)/2)*(k%2?.72f:-.72f)+.2f*Dice(p.who,U(d.hour*7))-.1f,0,-2.05f};
                if(std::none_of(d.people.begin(),d.people.end(),[&](const P& o){return o.who!=p.who&&o.Out()&&Length(Flat(o.spot-p.spot))<.62f&&(o.way==P::Stand||o.marked);}))break;
            }
            p.way=P::Walk;return;
        }
    }
    if(!there)p.way=P::Walk;
}
// A way of one's own to a place that has no table: looked for from there, and no farther than need be.
bool Play::Route(Days::Person& p,V to){
    if(days.away)return false;
    const auto& s=days.streets;
    p.trail.clear();p.stride=0;
    U from=s.At(p.foot.x,p.foot.z);
    if(from!=~0u&&!s.open[from])from=Beside(s,p.foot,s.steps[0]);
    const U end=s.At(to.x,to.z);
    if(from==~0u||end==~0u||!s.open[end])return false;
    const auto cost=Steps(to,from);
    if(cost[from]==65535)return false;
    for(U at=from;at!=end&&p.trail.size()<600;){
        U best=at;
        for(int b=-1;b<=1;++b)for(int a=-1;a<=1;++a){
            const int x=int(at%s.n)+a,z=int(at/s.n)+b;
            if(x<0||z<0||x>=int(s.n)||z>=int(s.n))continue;
            const U j=U(x)+s.n*U(z);
            if(cost[j]<cost[best]&&(!(a&&b)||(s.open[U(x)+s.n*(at/s.n)]&&s.open[at%s.n+s.n*U(z)])))best=j;
        }
        if(best==at)break;
        p.trail.push_back(best);at=best;
    }
    return !p.trail.empty();
}
// His own hour: some are early, some late.
U Play::PartOf(const Days::Person& p) const {
    const float h=OfDay(days.hour+.9f*Dice(p.who,21)-.45f);
    return p.hours[size_t(h)%24];
}
namespace {
// How well somebody works: as he feels, with iron in hand better.
float Pace(const Days::Person& p){return (.62f+.007f*p.heart)*(p.tool>0?1.35f:1.f);}
bool Manual(const Days::Person& p){return p.works[0]>=Farming&&p.works[0]<=Crafting&&p.works[0]!=Watering_;}
}
// What somebody does next. Asked when he has done with the last.
void Play::Habit(Days::Person& p){
    auto& d=days;
    if(!d.lord||d.posts.empty()){Drift(p);return;}
    const float h=OfDay(d.hour);
    const bool night=h<5||h>21.5f;
    const U day=U(d.hour/24);
    U part=PartOf(p);
    p.idle=false;
    const auto go=[&](Days::Step s){p.steps.push_back(s);};
    const auto start=[&]{SetOut(p);};
    const auto at=[&](U post,float hours,U act,U end=Nothing){Days::Step s;s.post=post;s.goal=d.posts[post].goal;s.hours=hours;s.act=std::uint8_t(act);s.end=std::uint8_t(end);return s;};
    const auto home=[&](float hours,U act,U end=Nothing){Days::Step s;s.goal=p.home;s.hours=hours;s.act=std::uint8_t(act);s.end=std::uint8_t(end);s.indoors=true;return s;};
    // What he carries is brought where it belongs before anything else.
    if(p.load<Wares){
        const U to=Wanted(p.load,p);
        p.chore.work=Hauling;p.chore.ware=p.load;p.chore.many=p.many;p.chore.to=to;p.chore.took=true;
        d.posts[to].coming[p.load]+=p.many;
        go(at(to,.03f,Fetch,Give));start();return;
    }
    U larder=0;for(U i=AtField+4;i<d.posts.size();++i)if(d.posts[i].home&&d.posts[i].goal==p.home){larder=i;break;}
    auto& own=d.posts[larder];
    // Out of the larder; if that is empty he fetches some from the yard first, and there may be none.
    const auto eat=[&]{
        if(larder&&own.stock[Food]>=.4f){go(home(.45f,Eat,Ate));start();return true;}
        const U from=Source(Food,p.foot,1);
        if(!larder||from==~0u)return false;
        const float n=std::min(loads[Food],std::floor(d.posts[from].stock[Food]-d.posts[from].claimed[Food]));
        Claim(p,Food,from,larder,n);
        go(at(from,.05f,Fetch,Take));go(at(larder,.02f,Fetch,Give));go(home(.45f,Eat,Ate));start();return true;
    };
    const auto drink=[&]{
        if(larder&&own.stock[Water]>=.3f&&Length(own.at-p.foot)<1.4f*Length(d.posts[AtWell].at-p.foot)){go(home(.08f,Eat,Drank));start();return true;}
        go(at(AtWell,.10f,Fetch,Drank));start();return true;
    };
    const auto sleep=[&]{go(home(24,Rest,Slept));start();};
    // The body does not wait.
    if(p.need[Days::Rested]<=10){sleep();return;}
    if(p.need[Days::Fed]<=25&&eat())return;
    if(p.need[Days::Quenched]<=25&&drink())return;
    // Coins to fetch do not wait; coins to bring, and the board, lie on the way of the day:
    // between one part of it and the next.
    if(p.due&&d.notices[p.due-1].over)p.due=0;
    const auto board=[&]{Days::Step s;s.goal=d.boardGoal;s.hours=.05f;go(s);start();};
    const int now=int(part)+16*int(day);
    if(p.due&&!night&&(d.notices[p.due-1].each>0||now!=p.visited)){p.visited=now;board();return;}
    if(now!=p.visited){
        p.visited=now;
        if(!p.due&&p.day<int(day))for(auto& n:d.notices)if(n.daily&&!n.over&&p.notice>=n.id&&(n.whom==~0u||n.whom==p.who))p.due=n.id;
        if(!night&&!(part&Days::Asleep)&&p.notice<d.notices.size()&&Dice(p.who+977u*U(d.hour*4),7)<.4f){board();return;}
    }
    // What all of them have agreed to do at this hour.
    for(const auto& r:d.rites)if(r.to>r.from?h>=r.from&&h<r.to:h>=r.from||h<r.to){
        const float left=std::max(.1f,std::min(1.f,r.to>h?r.to-h:r.to+24-h));
        go(r.post<d.posts.size()?at(r.post,left,r.act):home(left,r.act));start();return;
    }
    // Days that are not like others: for those who heed what is said (some never do).
    if(d.hour<d.lifeUntil&&(!d.lifeOf||p.notice>=d.lifeOf)&&Dice(p.who*11u+d.lifeOf,6)<.86f)switch(d.life){
    case World::Shut:if(!(part&(Days::Asleep|Days::Meals))){go(home(1.f,Rest));start();return;}break;
    case World::Watch:if(p.who%4u==1u&&!(part&Days::Meals)){Watch(p);return;}break;
    case World::Gather:if(h>16&&h<21&&!(part&Days::Meals)){go(at(AtSquare,.8f,Chat));start();return;}break;
    case World::Feast:if(part&Days::Working)part=Days::Free;break;
    case World::Labour:if(part==Days::Free)part=Days::Working;break;
    default:break;
    }
    // What the hour is for.
    if(part&Days::Asleep&&p.need[Days::Rested]<=93){sleep();return;}
    if(part&Days::Meals){
        if(p.need[Days::Fed]<=86&&eat())return;
        if(p.need[Days::Quenched]<=80&&drink())return;
    }
    if(part&Days::Working&&p.need[Days::Fed]>12&&p.need[Days::Rested]>12){
        // An iron tool out of the yard, when there is one to spare.
        if(p.tool<=0&&Manual(p)&&d.posts[AtYard].stock[Tools]-d.posts[AtYard].claimed[Tools]>=1){
            p.chore.ware=Tools;p.chore.from=AtYard;p.chore.many=1;d.posts[AtYard].claimed[Tools]+=1;
            go(at(AtYard,.05f,Fetch,Equipped));start();return;
        }
        for(const U work:p.works){
            if(work&&TakeUp(p,work)){start();return;}
            // Who builds and has nothing to build with goes and gets it.
            if(work==Building)for(const U w:{U(Stone),U(Wood)})if(Owed(d,w)>Supply(w)&&TakeUp(p,w==Stone?Quarrying:Felling)){start();return;}
        }
        // His own work is done: he lends a hand where the most is lacking. Not the old, nor the guard.
        if(p.works[1]!=NoToil){
            const bool stone=Supply(Stone)/Enough(d,Stone)<Supply(Wood)/Enough(d,Wood);
            for(const U work:{stone?U(Quarrying):U(Felling),stone?U(Felling):U(Quarrying),U(Gathering),U(Farming)})if(TakeUp(p,work)){start();return;}
        }
        p.idle=true;
    }
    if(part&Days::Asleep){go(home(.5f,Rest));start();return;}
    Leisure(p);
}
// Time of his own: whatever there is, by what he likes and what he lacks.
void Play::Leisure(Days::Person& p){
    auto& d=days;
    const float h=OfDay(d.hour);
    const U turn_=U(d.hour*3);
    float best=0;Days::Step out;
    const auto offer=[&](U post,U act,float weight,bool indoors=false,U goal=~0u,U end=Nothing){
        weight*=.35f+Dice(p.who*31u+turn_,post*17u+act);
        if(act==p.spare)weight*=1.6f;
        if(weight<=best)return;
        best=weight;out={};out.post=post;out.goal=goal!=~0u?goal:d.posts[post].goal;out.act=std::uint8_t(act);out.indoors=indoors;out.end=std::uint8_t(end);
        out.hours=p.idle?.25f:.45f+.7f*Dice(p.who,turn_);
    };
    offer(AtSquare,Chat,1.f);
    offer(~0u,Rest,h>20?1.1f:.45f,true,p.home);
    offer(~0u,Chat,.55f,true,d.people[(p.who*7+U(d.hour/24)*3+1)%d.people.size()].home);
    if(!p.idle){offer(AtSquare,Frolic,p.who%3u?.12f:.45f);offer(AtField+p.who%4u,Rest,.3f);}
    for(U i=AtField+4;i<d.posts.size();++i){
        const auto& q=d.posts[i];
        if(q.site||q.home||p.idle)continue;
        if(q.block==10&&q.stock[Food]>=1)offer(i,Drink,2.4f,false,~0u,Served);
        if(q.block==12)offer(i,Pray,.7f);
        if(q.block==14)offer(i,Chat,h>17.5f?1.9f:.4f);
        if(q.block==13)offer(i,Pray,.35f);
    }
    p.steps.push_back(out);SetOut(p);
}
void Play::Watch(Days::Person& p){
    auto& d=days;
    // An hour at the gate, then from one end of the village to another.
    Days::Step s;
    const U turn_=U(d.hour*1.6f)+p.who;
    if(p.bench<d.posts.size()&&turn_%3u==0){s.post=p.bench;s.goal=d.posts[p.bench].goal;s.act=Stand;s.hours=.7f;}
    else{s.goal=d.watch.empty()?0u:d.watch[turn_%d.watch.size()];s.act=Rounds;s.hours=.12f;}
    p.steps.push_back(s);SetOut(p);
}
// So much of a ware is his to bring.
void Play::Claim(Days::Person& p,U ware,U from,U to,float many){
    auto& c=p.chore;
    c.work=Hauling;c.ware=ware;c.from=from;c.to=to;c.many=many;c.took=false;
    days.posts[from].claimed[ware]+=many;days.posts[to].coming[ware]+=many;
}
// The nearest place where at least `least` of it lies that nobody needs there.
U Play::Source(U ware,V near_,float least) const {
    U best=~0u;float far_=1e9f;
    for(U i=0;i<days.posts.size();++i){
        const auto& q=days.posts[i];
        if(q.home||q.site||(!q.store&&q.want[ware]>0)||q.stock[ware]-q.claimed[ware]<least||(!q.goal&&i))continue;
        const float l=Length(Flat(q.at-near_));
        if(l<far_){far_=l;best=i;}
    }
    return best;
}
// Where what somebody holds is wanted most, else the nearest store.
U Play::Wanted(U ware,const Days::Person& p) const {
    U best=AtYard;float score=1e9f;
    for(U i=0;i<days.posts.size();++i){
        const auto& q=days.posts[i];
        if(q.want[ware]-q.stock[ware]-q.coming[ware]<(q.store?-1e9f:.5f*p.many))continue;
        const float s=Length(Flat(q.at-p.foot))+(q.store?60.f:0.f);
        if(s<score){score=s;best=i;}
    }
    return best;
}
// A load from where it lies to where it is wanted: first what presses, then what is near.
// `only`: for this post alone; `ware_`: this ware alone.
bool Play::Haul(Days::Person& p,U only,U ware_){
    auto& d=days;
    float best=1e9f,take=0;U from=~0u,to=~0u,what=0;
    const bool short_=Supply(Food)<5.f*d.folk;       // nobody sells what they need themselves
    bool carts=false;for(const auto& q:d.posts)carts|=q.block==11&&!q.site;
    for(U i=0;i<d.posts.size();++i){
        const auto& q=d.posts[i];
        if(only!=~0u&&i!=only)continue;
        for(U w=0;w<Wares;++w){
            if(q.want[w]<=0||(ware_<Wares&&w!=ware_)||(w==Food&&short_&&q.block==9))continue;
            const float lacks=q.want[w]-q.stock[w]-q.coming[w],load=loads[w]*(carts?1.5f:1.f);
            // A larder is filled when it is half empty, not after every meal.
            if(lacks<(q.site?.9f:q.home?.5f*q.want[w]:std::min(load,.4f*q.want[w])))continue;
            float press=q.site?1.f+.2f*float(q.job%8u):q.home?(q.stock[w]<.35f*q.heads?w==Wood?.9f:0.f:1.3f):q.store?3.f:q.block==9||q.block==10?2.f:1.1f;
            if(w==Water&&ware_!=Water&&press>0)press+=1.5f;         // there is somebody for that
            const auto offer=[&](U k,float has){
                if(k==i||has<(q.store?std::min(3.f,load):1.f))return;
                const float n=std::floor(std::min({load,has,std::max(1.f,std::ceil(lacks))})+.01f);
                const float score=150*press+Length(Flat(d.posts[k].at-p.foot))+Length(Flat(d.posts[k].at-q.at))-7*n;
                if(n>=1&&score<best){best=score;from=k;to=i;what=w;take=n;}
            };
            if(w==Water){offer(AtWell,99);continue;}
            for(U k=0;k<d.posts.size();++k){
                const auto& o=d.posts[k];
                if(o.home||o.site||(o.store?q.store:o.want[w]>0))continue;
                offer(k,o.stock[w]-o.claimed[w]);
            }
        }
    }
    if(from==~0u)return false;
    Claim(p,what,from,to,take);
    Days::Step a,b;
    a.post=from;a.goal=d.posts[from].goal;a.hours=from==AtWell?.09f:.05f;a.act=Fetch;a.end=Take;
    b.post=to;b.goal=d.posts[to].goal;b.hours=.04f;b.act=Fetch;b.end=Give;
    p.steps.push_back(a);p.steps.push_back(b);
    return true;
}
// Something to do of this kind, if there is any: it is his from now on.
bool Play::TakeUp(Days::Person& p,U work){
    auto& d=days;
    const bool light=Light(d.hour);
    const auto spot=[&](U post,U k,float hours,U act,U body=0){
        auto& q=d.posts[post];
        q.spots[k].who=p.who;p.chore.work=work;p.chore.post=post;p.chore.spot=k;
        Days::Step s;s.post=post;s.spot=k;s.goal=q.goal;s.hours=hours;s.act=std::uint8_t(act);s.body=std::uint8_t(body);s.end=Reaped;
        p.steps.push_back(s);return true;
    };
    switch(work){
    case Farming:{
        // What is ripe, then what is bare, then what nobody has looked after today.
        if(!light)return false;
        const int today=int(d.hour/12);          // once in the morning, once in the afternoon
        const bool full=Supply(Food)>1.3f*std::max(ample[Food],9.f*d.folk);     // they sow no more than they can eat or sell
        float best=1e9f;U post=0,at=0,todo=0;
        for(U i=AtField;i<d.posts.size();++i){
            const auto& q=d.posts[i];
            if(!q.strip||q.site)continue;
            for(U k=0;k<q.spots.size();++k){
                const auto& s=q.spots[k];
                const U need=s.stage==2?0u:!s.stage?1u:s.tended<today?2u:3u;
                if(need==3||s.who!=~0u||(need==1&&full))continue;
                const float score=34.f*need+Length(Flat(s.stand-p.foot))+(i==p.bench?0.f:26.f);
                if(score<best){best=score;post=i;at=k;todo=need;}
            }
        }
        if(best>1e8f)return false;
        return spot(post,at,todo==0?.11f:todo==1?.17f:.07f,Till,todo==0?U(Pulling):todo==1?U(Hoeing):U(Watering));
    }
    case Felling:{
        if(!light||Supply(Wood)>=Enough(d,Wood))return false;
        const auto& q=d.posts[AtWood];
        float best=1e9f;U at=0;
        for(U k=0;k<q.spots.size();++k){
            const auto& s=q.spots[k];
            if(s.who!=~0u||s.stage>1)continue;
            const float score=Length(Flat(s.stand-p.foot))+Length(Flat(s.stand-q.at))-(s.stage==1?60.f:0.f);
            if(score<best){best=score;at=k;}
        }
        if(best>1e8f)return false;
        return spot(AtWood,at,q.spots[at].stage?.42f:.9f,Fell);
    }
    case Quarrying:{
        if(!light)return false;
        const float stone=(Supply(Stone)-Owed(d,Stone))/ample[Stone],ore=Supply(Ore)/Enough(d,Ore);
        if(stone>=1&&ore>=1)return false;
        const auto& q=d.posts[AtSlope];
        float best=1e9f;U at=0;
        for(U k=0;k<q.spots.size();++k){
            const auto& s=q.spots[k];
            if(s.who!=~0u||s.left<=0)continue;
            const float score=Length(Flat(s.stand-p.foot))+90*(s.grown>.5f?ore:stone);
            if((s.grown>.5f?ore:stone)<1&&score<best){best=score;at=k;}
        }
        if(best>1e8f)return false;
        return spot(AtSlope,at,.5f,Mine);
    }
    case Gathering:{
        if(!light||Supply(Food)>=ample[Food])return false;
        const auto& q=d.posts[AtWood];
        const U n=U(q.spots.size());
        for(U j=0;j<6&&n;++j){const U k=U(Dice(p.who+j,U(d.hour*6))*.999f*n);if(q.spots[k].who==~0u&&!q.spots[k].stage)return spot(AtWood,k,.55f,Pick);}
        return false;
    }
    case Building:{
        if(!light)return false;
        for(U i=0;i<d.posts.size();++i){
            auto& q=d.posts[i];
            if(!q.site||q.hands>=3||d.jobs[q.job].next>=Allowed(q))continue;
            ++q.hands;p.chore.work=work;p.chore.post=i;p.chore.hands=true;
            Days::Step s;s.post=i;s.goal=q.goal;s.hours=.9f;s.act=Raise_;s.end=Shift;p.steps.push_back(s);
            return true;
        }
        return false;
    }
    case Crafting:{
        if(p.bench>=d.posts.size())return false;
        auto& q=d.posts[p.bench];
        const auto* r=CraftOf(q.block);
        if(!r||q.site)return false;
        const auto has=[&](U k){return r->in[k]>=Wares||q.stock[r->in[k]]-q.claimed[r->in[k]]>=r->of[k];};
        const bool sells=r->act==Sell;
        if((sells?has(0)||has(1):has(0)&&has(1))&&(r->out>=Wares||(q.stock[r->out]<14&&Supply(r->out)<1.4f*Enough(d,r->out)))&&(!q.room||q.hands<q.room)){
            ++q.hands;p.chore.work=work;p.chore.post=p.bench;p.chore.hands=true;
            if(!sells)for(U k=0;k<2;++k)if(r->in[k]<Wares)q.claimed[r->in[k]]+=r->of[k];
            Days::Step s;s.post=p.bench;s.goal=q.goal;s.hours=r->hours;s.act=std::uint8_t(r->act);s.end=std::uint8_t(sells?Sold:Made);p.steps.push_back(s);
            return true;
        }
        // Without ore no iron: he goes and fetches some himself.
        return Haul(p,p.bench,Wares);
    }
    case Watering_:return Haul(p,~0u,Water);
    case Hauling:return Haul(p,~0u,Wares);
    case Duty:{
        if(p.duty==Stand||p.duty==Rounds){Watch(p);return !p.steps.empty();}
        Days::Step s;
        if(p.bench<d.posts.size()){s.post=p.bench;s.goal=d.posts[p.bench].goal;}else{s.goal=p.home;s.indoors=true;}
        s.act=p.duty;s.hours=.8f;p.steps.push_back(s);return true;
    }
    default:return false;
    }
}
// So many cells can be laid with what has been brought.
size_t Play::Allowed(const Days::Post& q) const {
    const auto& j=days.jobs[q.job];
    float share=1;
    for(U w=0;w<Wares;++w)if(j.cost[w]>0)share=std::min(share,(j.used[w]+q.stock[w]+.01f)/j.cost[w]);
    return std::min(j.cells.size(),size_t(share*float(j.cells.size())+.01f));
}
// Hands on something that is being built; false when there is nothing to lay just now.
bool Play::Build(Days::Post& q,float hours){
    auto& d=days;
    auto& j=d.jobs[q.job];
    const size_t most=Allowed(q);
    j.part+=hours*24.f;
    while(j.part>=1&&j.next<most){j.part-=1;++j.next;}
    j.part=std::min(j.part,1.f);
    const float done=float(j.next)/float(std::max<size_t>(1,j.cells.size()));
    for(U w=0;w<Wares;++w)if(j.cost[w]>0){const float use=std::max(0.f,j.cost[w]*done-j.used[w]);j.used[w]+=use;q.stock[w]=std::max(0.f,q.stock[w]-use);}
    return j.next<most;
}
// For somebody whom the will has sent to lend a hand.
bool Play::Raise(Days::Person& p,float hours){
    auto& d=days;
    if(!Light(d.hour))return false;
    for(U i=0;i<d.posts.size();++i)if(d.posts[i].site&&d.jobs[d.posts[i].job].next<Allowed(d.posts[i])){
        auto& q=d.posts[i];
        if(p.goal!=q.goal||p.way==Days::Person::Inside){p.goal=q.goal;p.way=Days::Person::Walk;p.indoors=p.aimed=p.marked=false;p.trail.clear();return true;}
        if(p.way!=Days::Person::Stand)return true;
        p.faces=true;p.toward=q.face;
        Build(q,hours);
        if(d.jobs[q.job].next>=d.jobs[q.job].cells.size())Completed(i);
        return true;
    }
    return false;
}
// A step is over: what has come of it. False: it came to nothing, and the rest is off.
bool Play::Conclude(Days::Person& p,const Days::Step& s){
    auto& d=days;
    auto& c=p.chore;
    Days::Post* larder=nullptr;
    if(s.end==Ate||s.end==Drank)for(auto& q:d.posts)if(q.home&&q.goal==p.home){larder=&q;break;}
    const auto sip=[&](Days::Post& q){const float n=std::min(q.stock[Water],(100-p.need[Days::Quenched])/85);q.stock[Water]-=n;p.need[Days::Quenched]+=85*n;};
    switch(s.end){
    case Take:{
        auto& q=d.posts[c.from];
        const float n=c.from==AtWell?c.many:std::min(c.many,q.stock[c.ware]);
        q.claimed[c.ware]-=c.many;d.posts[c.to].coming[c.ware]-=c.many-n;
        c.many=n;c.took=true;
        if(c.from!=AtWell)q.stock[c.ware]-=n;
        if(n<=0)return false;
        p.load=c.ware;p.many=n;
        return true;
    }
    case Give:{
        auto& q=d.posts[c.to];
        q.coming[c.ware]-=c.many;q.stock[c.ware]+=p.many;
        p.load=~0u;p.many=0;c={};
        return true;
    }
    case Reaped:{
        auto& q=d.posts[c.post];auto& o=q.spots[c.spot];
        const auto got=[&](U ware,float n){q.stock[ware]+=n;First(ware,p.foot);d.made[ware]+=n;};
        switch(c.work){
        case Farming:
            o.tended=int(d.hour/12);
            if(o.stage==2){got(Food,.32f);o.stage=0;o.grown=0;}
            else if(!o.stage){o.stage=1;o.grown=0;}
            else o.grown=std::min(1.f,o.grown+.02f);
            break;
        case Felling:
            if(!o.stage){o.stage=1;if(d.away){Blank(o.stem);Blank(o.crown);}else Topple(o.at,p.foot);++d.spoil;}
            else{got(Wood,2);if((o.left-=2)<=0){o.stage=2;o.grown=0;}}      // and sets a young one in its place
            break;
        case Quarrying:
            got(o.grown>.5f?Ore:Stone,1);
            if((o.left-=1)==4||o.left<=0){Chip(o.at,o.left<=0?1.f:.6f);++d.spoil;}
            break;
        case Gathering:got(Food,.8f);break;
        default:break;
        }
        o.who=~0u;c={};
        return true;
    }
    case Made:{
        auto& q=d.posts[c.post];
        const auto* r=CraftOf(q.block);
        q.hands-=q.hands>0;
        for(U k=0;k<2;++k)if(r->in[k]<Wares){q.claimed[r->in[k]]-=r->of[k];q.stock[r->in[k]]=std::max(0.f,q.stock[r->in[k]]-r->of[k]);}
        if(r->out<Wares){q.stock[r->out]+=r->gives;First(r->out,p.foot);d.made[r->out]+=r->gives;if(r->out==Ore){q.stock[Stone]+=.5f;d.made[Stone]+=.5f;}}
        c={};
        return true;
    }
    case Sold:{
        // To whoever comes along the road: this is where coins come from.
        auto& q=d.posts[c.post];
        q.hands-=q.hands>0;c={};
        for(const U w:{U(Tools),U(Food)})if(q.stock[w]>=1&&(q.block==9||w==Food)){q.stock[w]-=1;const int coins=w==Tools?7:2;d.treasury+=coins;p.purse+=1;d.prosperity=std::min(100.f,d.prosperity+.05f*coins);++d.sold;break;}
        return true;
    }
    case Shift:{
        auto& q=d.posts[c.post];
        q.hands-=q.hands>0;
        const U post=c.post;c={};
        if(q.site&&d.jobs[q.job].next>=d.jobs[q.job].cells.size())Completed(post);
        return true;
    }
    case Ate:
        if(!larder)return false;
        {const float n=std::min(larder->stock[Food],(100-p.need[Days::Fed])/45);larder->stock[Food]-=n;p.need[Days::Fed]+=45*n;d.eaten+=n;sip(*larder);}
        // At the table one hears what the others of the house have heard.
        for(const auto& o:d.people)if(o.home==p.home&&o.notice>p.notice){const U known=o.notice,from=o.who;Heed(p,known,from);break;}
        return true;
    case Drank:
        if(s.indoors&&larder)sip(*larder);else p.need[Days::Quenched]=100;
        return true;
    case Equipped:{
        auto& q=d.posts[AtYard];
        q.claimed[Tools]-=1;c={};
        if(q.stock[Tools]<1)return false;
        q.stock[Tools]-=1;p.tool=70;
        return true;
    }
    case Served:
        if(s.post<d.posts.size()){
            auto& q=d.posts[s.post];
            const float n=std::min(q.stock[Food],.6f);
            q.stock[Food]-=n;d.eaten+=n;p.need[Days::Fed]=std::min(100.f,p.need[Days::Fed]+45*n);p.need[Days::Quenched]=std::min(100.f,p.need[Days::Quenched]+30);
            if(p.purse>1){p.purse-=2;d.treasury+=2;}
        }
        return true;
    default:return true;
    }
}
// Hours go by for one of them.
void Play::Live(Days::Person& p,float hours){
    auto& d=days;
    using P=Days::Person;
    const auto& now=p.steps.empty()?Days::Step{}:p.steps.front();
    const bool toils=!p.steps.empty()&&p.way==P::Stand&&(now.end==Reaped||now.end==Made||now.end==Shift||now.end==Take||now.end==Give);
    p.need[Days::Fed]-=(p.asleep?1.5f:2.6f)*hours;p.need[Days::Quenched]-=(p.asleep?1.7f:3.2f)*hours;
    p.need[Days::Rested]+=(p.asleep?11.5f:-4.f)*hours;p.need[Days::Merry]-=(p.asleep?.6f:toils?3.f:1.4f)*hours;
    if(p.way!=P::Walk&&(p.act==Chat||p.act==Frolic||p.act==Pray))p.need[Days::Merry]+=11*hours;
    if(p.way!=P::Walk&&p.act==Drink)p.need[Days::Merry]+=20*hours;
    for(float& n:p.need)n=std::clamp(n,0.f,100.f);
    // How it feels comes from that, and slowly.
    float want=62+.25f*(p.need[Days::Merry]-50);
    if(p.need[Days::Fed]<30)want-=26;
    if(p.need[Days::Quenched]<30)want-=20;
    if(p.need[Days::Rested]<25)want-=18;
    if(d.hour-p.felt<24)want+=p.mood==World::Glad||p.mood==World::Thankful?14.f:p.mood==World::Amused?6.f:p.mood==World::Afraid?-18.f:p.mood==World::Angry?-22.f:p.mood==World::Worried?-9.f:0.f;
    p.heart+=(std::clamp(want,0.f,100.f)-p.heart)*(1-std::exp(-.22f*hours));
    if(toils&&p.tool>0&&Manual(p))p.tool-=hours;
    if(p.task||p.physical||p.way>=P::Flee||p.aimed||d.calm<20||(d.chat.open&&d.chat.who==p.who))return;
    // Several short things in a long moment.
    float time=hours;
    for(U k=0;k<4&&p.way!=P::Walk;++k){
        if(p.steps.empty()){
            if(d.hour<p.next)return;
            Habit(p);
            if(p.steps.empty()){p.next=d.hour+.2;return;}
            continue;
        }
        const auto s=p.steps.front();
        if(s.post<d.posts.size()&&p.way==P::Stand){
            const auto& q=d.posts[s.post];
            p.faces=p.marked||s.end||s.act==Pray||s.act==Stand;p.toward=p.marked?p.mark:q.face;
        }
        const bool work=s.end==Reaped||s.end==Made||s.end==Sold;
        if(s.end==Slept){
            // Until he has slept enough, or it is day, or hunger wakes him.
            const bool night=PartOf(p)&Days::Asleep;
            p.asleep=p.need[Days::Rested]<(night?99.9f:66.f)&&p.need[Days::Fed]>12;
            if(p.asleep)return;
        }else if(s.end==Shift){
            if(p.chore.post>=d.posts.size()){Drop(p);return;}
            auto& q=d.posts[p.chore.post];
            if(!q.site||!Build(q,time*Pace(p))||!Light(d.hour))p.left=0;else p.left-=time;
            if(p.left>0)return;
        }else if((p.left-=time*(work?Pace(p):1.f))>0){
            // Who only passes the time gets up when the hour is for something else.
            if(s.end==Nothing&&!p.task&&(p.act==Chat||p.act==Rest||p.act==Frolic||p.act==Pray)&&p.left>.1f&&(PartOf(p)&Days::Working)&&!p.idle&&p.works[0]!=Duty&&d.rites.empty())p.left=.1f*Dice(p.who,U(d.hour));
            return;
        }
        time=0;
        if(!Conclude(p,s)){Drop(p);return;}
        if(!p.steps.empty())p.steps.erase(p.steps.begin());
        if(!p.steps.empty())SetOut(p);
        else{p.at=~0u;p.act=Rest;p.marked=false;}
    }
}
// What grows, and what everybody does: once a step of the world.
void Play::Days_(float hours){
    auto& d=days;
    if(d.posts.empty())return;
    const float grow=Light(d.hour)?hours/46.f:hours/150.f;
    for(auto& q:d.posts){
        if(q.strip&&!q.site)for(auto& s:q.spots)if(s.stage==1&&(s.grown+=grow)>=1){s.grown=1;s.stage=2;}
        // A young tree is as high as the others in nine days; the city has it the night after.
        if(&q==&d.posts[AtWood])for(auto& s:q.spots)if(s.stage==2&&(s.grown+=hours/216)>=1)s.stage=3;
        // A hearth takes wood while somebody is in.
        if(q.home&&q.heads&&q.stock[Wood]>0&&std::any_of(d.lamps.begin(),d.lamps.end(),[&](const auto& l){return l.home==q.goal&&l.wantSmoke>0;}))q.stock[Wood]=std::max(0.f,q.stock[Wood]-.16f*hours);
    }
    if(d.hour-d.audited>.5){d.audited=d.hour;Audit();}
    if(Light(d.hour))for(const auto& p:d.people)if(p.idle)d.slack+=hours;
    if(int(d.hour/24)!=d.throve){if(d.throve>=0)Thrive();d.throve=int(d.hour/24);}
    for(auto& p:d.people)Live(p,hours);
    if(GetEnvironmentFlag(L"DX12_CROWN_DAYS_TRACE",false)||GetEnvironmentFloat(L"DX12_CROWN_BENCH",0)>0){
        // Every three hours what there is, for the log.
        static int last=-1;const int three=d.away?8*int(d.hour/24):int(d.hour/3);
        if(three!=last){
            last=three;
            float need[Days::Needs]{},heart=0;U idle=0,doing[10]{};
            for(const auto& p:d.people){for(U k=0;k<Days::Needs;++k)need[k]+=p.need[k];heart+=p.heart;idle+=p.idle;++doing[std::min(9u,p.chore.work)];}
            const float n=float(std::max<size_t>(1,d.people.size()));
            std::string line;for(U w=0;w<Wares;++w)if(w!=Water){char t[64];std::snprintf(t,64," %s %.0f(+%.0f)",wares[w][1],Supply(w),d.made[w]);line+=t;}
            U ripe=0,bare=0;for(const auto& q:d.posts)if(q.strip)for(const auto& s:q.spots){ripe+=s.stage==2;bare+=!s.stage;}
            float larder=0,barrel=0,fire=0;for(const auto& q:d.posts)if(q.home){larder+=q.stock[Food];barrel+=q.stock[Water];fire+=q.stock[Wood];}
            std::printf("[Life] %s |%s | eaten %.0f sold %u | homes: food %.0f water %.0f wood %.0f | fed %.0f water %.0f rest %.0f joy %.0f heart %.0f | farm %u fell %u stone %u water %u build %u craft %u gather %u carry %u duty %u, idle %u | ripe %u bare %u\n",
                Clock().c_str(),line.c_str(),d.eaten,d.sold,larder,barrel,fire,need[0]/n,need[1]/n,need[2]/n,need[3]/n,heart/n,doing[Farming],doing[Felling],doing[Quarrying],doing[Watering_],doing[Building],doing[Crafting],doing[Gathering],doing[Hauling],doing[Duty],idle,ripe,bare);
        }
    }
}
// Once a day: how the place does, by how its people feel and by what there is; and when there is
// plenty they build a cabin by themselves, as somebody always looks for a place to live.
void Play::Thrive(){
    auto& d=days;
    float heart=0,most=0;U kinds=0,open=0,beds=0,hungry=0;
    for(const auto& p:d.people){heart+=p.heart;hungry+=p.need[Days::Fed]<25;}
    heart/=float(std::max<size_t>(1,d.people.size()));
    for(U w=0;w<Wares;++w)if(w!=Water)kinds+=Supply(w)>=4;
    for(const auto& q:d.posts){open+=q.site;if(q.home)beds+=q.room>q.heads?q.room-q.heads:0;}
    U works_=0;for(const auto& q:d.posts)works_+=!q.home&&!q.site&&q.job!=~0u;
    most=std::clamp(.62f*heart+2.6f*kinds+1.4f*std::min(8u,works_)-3.f*hungry,0.f,100.f);
    d.prosperity+=(most-d.prosperity)*.10f;
    // A pedlar comes along the road every other day and takes of what there is too much.
    if(int(d.hour/24)%2==1)for(const U w:{U(Tools),U(Iron),U(Food),U(Coal),U(Ore),U(Stone),U(Wood)}){
        auto& q=d.posts[AtYard];const float over=std::floor(q.stock[w]-q.claimed[w]-(w==Food?7.f*d.folk:w>=Iron?.3f*ample[w]:.75f*ample[w]));
        if(over<2)continue;
        const float n=std::min(over,w==Food||w==Stone?40.f:20.f);
        q.stock[w]-=n;d.sold+=U(n);const int coins=int(n*(w==Tools?7:w==Iron?4:w==Coal?2:1));d.treasury+=coins;
        std::printf("[Life] %s | a pedlar takes %.0f %s for %d\n",Clock().c_str(),n,wares[w][1],coins);
    }
    const float slack=d.slack/12;d.slack=0;          // so many had nothing to do all day
    if(open||hungry||d.jobs.size()>=60||Supply(Wood)<26||Supply(Stone)<8)return;
    // Hands to spare, and some work that keeps waiting for one ware, of which there would be enough
    // to make it from: one place more that makes it.
    if(slack>=3&&d.hour-d.grew>=36){
        const auto count=[&](U block){return U(std::count_if(d.posts.begin(),d.posts.end(),[&](const auto& q){return !q.site&&!q.home&&q.block==block;}));};
        for(const auto& c:crafts)if(c.out<Wares&&c.out>=Ore&&count(c.block)&&Supply(c.out)<4&&count(c.block)<1+d.folk/12u){
            bool wanted=false,from=true;
            for(const auto& q:d.posts)if(!q.site&&!q.home)if(const auto* r=CraftOf(q.block))wanted|=r->act!=Sell&&(r->in[0]==c.out||r->in[1]==c.out);
            for(const U in:c.in)from&=in>=Wares||Supply(in)>=.5f*ample[in];
            if(!wanted||!from)continue;
            const auto line=Say(Tongue(tongue,"%s老是不够用，手头又有人闲着，大家自己动手再起一座%s","there is never enough %s, and hands to spare: they set about one more %s by themselves","%sがいつも足りないので、手の空いた人たちが%sをもう一つ作り始めた"),wares[c.out][tongue],blocks[c.block][0][tongue]);
            if(Extend(c.block,line))return;
        }
        // Then what a place of this size likes to have.
        if(!count(9)&&Supply(Tools)>=10&&Extend(9,Tongue(tongue,"铁器攒了不少，大家自己动手搭个摊位来卖","a good deal of ironware has piled up; they put up a stall for it by themselves","鉄の道具がたまってきたので、みんなで露店を作り始めた")))return;
        if(!count(10)&&d.prosperity>=62&&d.folk>=22&&Extend(10,Tongue(tongue,"日子好过了，大家凑料要盖一家酒馆","life has become easier; they bring together what a tavern takes","暮らしに余裕が出てきたので、みんなで材料を出し合って酒場を建て始めた")))return;
    }
    if(d.people.size()+2>34||beds>=2||d.prosperity<56||Supply(Food)<4.f*d.folk||d.hour-d.grew<60)return;
    Extend(0,Tongue(tongue,"村里粮食和木料有富余，大家自己动手再盖一座木屋","there is food and timber to spare, and they set about one more cabin by themselves","食べ物も木材も余っているので、みんなで家をもう一軒建て始めた"));
}
// One building more, that nobody has asked for.
bool Play::Extend(U block,std::string line){
    auto& d=days;
    Days::Job j;
    j.block=block;j.name=blocks[block][0][tongue];j.why=line;
    const float a=6.2832f*Dice(U(d.jobs.size()),71);
    V want=d.stand+V{42*std::cos(a),0,-18+36*std::sin(a)};
    if(block==9)want=d.board+V{9,0,-9};
    for(const auto& q:d.posts)if(block&&!q.site&&!q.home&&q.block==block){want=q.at;break;}       // beside the other one
    if(!Plot(want,block,j.at,j.goal))return false;
    d.grew=d.hour;
    Shape(j,U(d.jobs.size())*97u+11u);
    d.jobs.push_back(std::move(j));Site(U(d.jobs.size()-1));
    std::printf("[Life] %s | %s, at %.0f,%.0f\n",Clock().c_str(),line.c_str(),d.jobs.back().at.x,d.jobs.back().at.z);
    Witness(656,line,d.jobs.back().at,.4f,400,false,0);
    return true;
}
void Play::First(U ware,V at){
    auto& d=days;
    if(d.made[ware]>0||ware<Coal)return;
    const auto line=Say(Tongue(tongue,"村里出了第一份%s","the village has its first %s","村で初めての%sができた"),wares[ware][tongue]);
    std::printf("[Life] %s | %s\n",Clock().c_str(),line.c_str());
    Witness(660+ware,line,at,.6f,400,false,0);
}
// The tree is cut through: it falls away from him, as trees fall here (AI_NAV_CROWN_ELEMENTS_TREES).
void Play::Topple(V at,V from){
    U best=~0u;float near_=1.6f;
    for(U i=0;i<matter.trees.size();++i){const float l=Length(Flat(matter.trees[i].foot-at));if(l<near_){near_=l;best=i;}}
    if(best==~0u||!matter.Alone(best)||matter.contact[matter.trees[best].stem].solids.empty()){std::printf("[Life] no tree at %.0f,%.0f\n",at.x,at.z);return;}
    const auto& c=matter.trees[best];
    windfall.push_back({c.foot+Up*.55f,Unit(Flat(at-from)+V{.01f,0,0}),best,.05f,.5f});
    elements.noises.push_back({1,c.foot+Up*.55f,.4f});
}
// A stone comes apart under the pick.
void Play::Chip(V at,float radius){
    const Hit h=matter.Trace(at+Up*3.5f,Up*-1.f,5,{},false,false);
    if(days.away){if(radius>=1&&h.Found()&&!h.body&&h.tile<days.from.size())Blank(days.from[h.tile]);return;}
    if(h.Found()&&!h.body&&h.tile<matter.contact.size())Burst(h,radius,Type::Collapse,false,matter.contact[h.tile].structure+1,h.tile);
}
// A blast: what grew and what lay there is gone.
void Play::Ravage(V at,float radius){
    auto& d=days;
    for(auto& q:d.posts){
        for(auto& s:q.spots)if(Length(s.at-at)<radius+.5f){if(q.strip){s.stage=0;s.grown=0;}else if(&q==&d.posts[AtWood])s.stage=2;else s.left=0;}
        const V heap=q.store?yardAt:q.at;
        if(!q.home&&Length(Flat(heap-at))<radius)for(U w=0;w<Wares;++w)q.stock[w]*=.25f;
    }
}
// A cabin more: somebody moves in, who heard on the road that there is room and work here.
void Play::Welcome(const Days::Job& j){
    auto& d=days;
    const U g=tongue;
    std::string names;
    Days::Post home;home.home=true;home.goal=j.goal;home.at=d.streets.goal[j.goal];home.face=j.at;home.walls=j.half.x>0?Box{j.at-V{j.half.x,0,j.half.z},j.at+j.half}:Box{j.at-V{4.2f,0,3.2f},j.at+V{4.2f,3.f,3.2f}};home.wide=.9f;home.room=2;home.block=0;
    for(U k=0;k<2&&d.people.size()<Days::souls;++k){
        Days::Person p;
        p.who=U(d.people.size());p.home=p.goal=j.goal;p.foot=p.spot=d.posts[AtGate].at+V{1.3f*k,0,-3.f*k};p.look={0,0,1};
        p.way=Days::Person::Walk;p.indoors=true;p.next=d.hour+.5+k;p.purse=4+int(12*Dice(p.who,9));p.notice=U(d.notices.size());
        const auto& t=trades0[Labourer];
        p.title=t.title[g];std::copy(std::begin(t.works),std::end(t.works),p.works.begin());p.hours=Daily(t.from,t.to);p.spare=Chat;
        p.need[Days::Fed]=55;p.need[Days::Quenched]=50;p.need[Days::Rested]=62;p.heart=66;
        if(!k)home.name=Hearth(p.who,g);
        ++home.heads;
        names+=(k?Tongue(g,"和"," and ","と"):"")+Called(p.who,g);
        d.people.push_back(p);
        Learn(d.people.back(),Tongue(g,"刚从外面搬来，听说这里有房子住、有活干","has just moved here, having heard of a roof and work","ここには住む家と仕事があると聞いて越してきたばかり"));
    }
    d.folk=U(d.people.size());
    if(names.empty())return;
    Days::Lamp l;l.home=j.goal;l.p=j.at+V{0,1.7f,-3.3f};l.top=j.at+V{2.2f,4.4f,0};l.tint={1.f,.52f,.19f};if(j.half.x>0){l.p=j.fire;l.top=j.smoke;}d.lamps.push_back(l);
    d.posts.push_back(std::move(home));
    const auto line=Say(Tongue(g,"%s搬进了新木屋","%s moved into the new cabin","%sが新しい家に越してきた"),names.c_str());
    std::printf("[Life] %s | %s, %u live here now\n",Clock().c_str(),line.c_str(),d.folk);
    Witness(655,line,j.at,.4f,400,false,0);
}
// What one place makes some other has to use, and what it uses somebody has to make: a link that the
// drawing leaves out is put in. Who eats what is known; it is nothing to think about.
void Play::Close(World::Design& plan){
    auto& d=days;
    const auto has=[&](U block){
        return std::any_of(plan.parts.begin(),plan.parts.end(),[&](const auto& p){return p.block==block;})||std::any_of(d.jobs.begin(),d.jobs.end(),[&](const auto& j){return j.block==block;});
    };
    // No more workshops than there are hands for them: one of a kind for every 24 people.
    std::vector<World::Design::Part> kept;
    for(auto p:plan.parts){
        const auto* r=CraftOf(p.block);
        if(p.block>=4&&r&&r->room){
            U had=0;for(const auto& o:kept)had+=o.block==p.block?o.count:0;
            for(const auto& j:d.jobs)had+=j.block==p.block;
            const U most=1+d.folk/24u;
            if(had>=most){std::printf("[World] enough of them: %s\n",blocks[p.block][0][1]);continue;}
            p.count=std::min(p.count,most-had);
        }
        kept.push_back(p);
    }
    plan.parts=std::move(kept);
    const auto uses=[](const Craft& c,U w){return c.act!=Sell&&(c.in[0]==w||c.in[1]==w);};
    for(size_t k=0;k<plan.parts.size()&&plan.parts.size()<14;++k){
        const auto from=plan.parts[k];
        const auto* r=CraftOf(from.block);
        if(!r)continue;
        const auto add=[&](const Craft& c,U ware){
            World::Design::Part p;p.block=c.block;p.place=from.place;
            p.why=Say(Tongue(tongue,"%s要有个去处，也要有个来处","what is made of %s, and what makes it, belong together","%sは、作る場所と使う場所の両方が必要だ"),wares[ware][tongue]);
            plan.parts.push_back(p);
            std::printf("[World] a link was missing: %s, for the %s\n",blocks[c.block][0][1],wares[ware][1]);
        };
        // Ore, charcoal and iron are of no use by themselves.
        const U w=r->out;
        if(w==Ore||w==Coal||w==Iron){
            bool used=false;for(const auto& c:crafts)used|=uses(c,w)&&has(c.block);
            if(!used)for(const auto& c:crafts)if(uses(c,w)){add(c,w);break;}
        }
        if(r->act!=Sell)for(const U in:r->in)if(in==Ore||in==Coal||in==Iron){
            bool made=false;for(const auto& c:crafts)made|=c.out==in&&has(c.block);
            if(!made)for(const auto& c:crafts)if(c.out==in){add(c,in);break;}
        }
    }
}
// Ground is staked out: from now on wood and stone are wanted there.
void Play::Site(U job){
    auto& d=days;
    auto& j=d.jobs[job];
    Days::Post p;
    p.name=j.name;p.at=d.streets.goal[j.goal];p.face=j.at;p.goal=j.goal;p.wide=2.4f;p.job=job;p.block=j.block;p.site=true;
    j.cost[Wood]=bills[j.block][0];j.cost[Stone]=bills[j.block][1];
    j.post=U(d.posts.size());
    d.posts.push_back(std::move(p));
    d.audited=-9;
}
// The last cell is laid.
void Play::Completed(U post){
    auto& d=days;
    auto& j=d.jobs[d.posts[post].job];
    if(!d.posts[post].site)return;
    const auto line=Say(Tongue(tongue,"新的%s盖好了","the new %s is finished","新しい%sができあがった"),j.name.c_str());
    std::printf("[World] %s | %s\n",Clock().c_str(),line.c_str());
    for(auto& o:d.people)if(Length(o.foot-j.at)<40)Learn(o,line);
    Witness(640+j.block,line,j.at,.3f,400,false,0);
    d.prosperity=std::min(100.f,d.prosperity+1.5f);
    Survey(j.at,14);
    Open(post);
}
// A new building stands: it wants people, and is a place to go to.
void Play::Open(U post){
    auto& d=days;
    const U job=d.posts[post].job;
    const auto j=d.jobs[job];
    {
        auto& p=d.posts[post];
        p.site=false;
        // What is left over goes back to the yard by hand.
        std::fill(std::begin(p.want),std::end(p.want),0.f);
        if(!j.block)p.job=job;
    }
    if(!j.block){d.posts[post].block=~0u;Welcome(j);return;}
    // What burns in it: where the light comes from, and where the smoke goes.
    static constexpr struct { U block; V fire,top; float reach; } fires[]={{5,{0,.9f,-2.5f},{0,5.4f,0},13},{6,{2.4f,1.9f,1.5f},{2.4f,5.2f,2.2f},11},{7,{0,.6f,-2.7f},{0,3.1f,0},8},{10,{0,2.f,-4.6f},{4.1f,8.5f,1.9f},13},{14,{0,1.7f,0},{0,1.5f,0},14}};
    if(j.half.x>0){
        Days::Lamp l;l.p=j.fire;l.top=j.smoke;l.reach=12;l.block=j.block;l.tint={1.f,.52f,.19f};l.post=post;d.lamps.push_back(l);
    }else for(const auto& f:fires)if(f.block==j.block){
        Days::Lamp l;
        l.p=j.at+f.fire;l.top=j.at+f.top;l.reach=f.reach;l.block=j.block;l.tint=j.block==10?V{1.f,.55f,.22f}:V{1.f,.40f,.11f};l.post=j.block==14?~0u:post;
        d.lamps.push_back(l);
    }
    const auto* r=CraftOf(j.block);
    if(!r)return;
    auto& p=d.posts[post];
    p.room=r->room;p.act=r->act;
    for(U k=0;k<2;++k)if(r->in[k]<Wares)p.want[r->in[k]]=r->act==Sell?8.f:std::max(4.f,6*r->of[k]);
    if(j.block==8){p.store=true;for(U w=0;w<Wares;++w)p.want[w]=.6f*ample[w];}
    if(j.block==1){p.strip=true;Furrows(p,j.at,15,9,1.4f,-5.6f,-1);}
    d.openings.push_back({post,j.notice,false});
}
// Who takes the work, and how his day goes from now on: the will writes both.
World::Scene Play::Vacancy(const Days::Opening& o){
    auto& d=days;
    const U g=tongue;
    auto s=Stage();
    s.acts.clear();s.places.clear();
    // Who wants other work is not offered his own again; nobody tends a fire that there is not.
    U own=~0u;
    if(o.who<d.people.size()){
        const auto& p=d.people[o.who];
        switch(p.works[0]){case Farming:own=Till;break;case Felling:own=Fell;break;case Quarrying:own=Mine;break;case Building:own=Raise_;break;case Gathering:own=Pick;break;case Watering_:case Hauling:own=Fetch;break;
            case Crafting:own=p.bench<d.posts.size()?d.posts[p.bench].act:~0u;break;default:own=p.duty;}
    }
    d.deeds.clear();
    for(U k=0;k<Acts;++k){
        const bool needs=k==Stoke||k==Forge||k==Sell||k==Drink;
        if(k==own||(o.who!=~0u&&(k==Rest||k==Eat))||(needs&&std::none_of(d.posts.begin(),d.posts.end(),[&](const auto& q){return !q.site&&!q.home&&(q.act==k||(k==Drink&&q.block==10));})))continue;
        d.deeds.push_back(k);s.acts.push_back(acts[k].name[g]);
    }
    s.places.push_back(Tongue(g,"家","home","家"));
    d.spots={~0u};
    for(U i=0;i<d.posts.size();++i){
        if(d.posts[i].home||d.posts[i].site||(d.posts[i].job!=~0u&&!d.posts[i].block))continue;
        std::string n=d.posts[i].name;
        U same=0;for(U k=0;k<i;++k)same+=!d.posts[k].home&&!d.posts[k].site&&d.posts[k].name.compare(0,n.size(),n)==0;
        if(same)n+=std::to_string(same+1);
        s.places.push_back(n);d.spots.push_back(i);
        if(i==o.post)s.site=n;
    }
    if(o.who<d.people.size()){
        const auto& p=d.people[o.who];
        d.cast={p.who};s.actors.push_back({Called(p.who,g),Nature(p),""});
        s.room=1;
        s.wish=Say(Tongue(g,"%s不想再当%s了。%s。给他另找一样活，照他的年纪、力气和脾气来挑","%s no longer wants to be a %s. %s. Find some other work for that one, by age, strength and temper","%sはもう%sを続けたくない。%s。年、力、気性に合う別の仕事を探す"),Called(p.who,g).c_str(),p.title.c_str(),o.why.c_str());
        return s;
    }
    // Ten to choose from: whom the lord named, day labourers, then whoever comes to mind.
    d.cast.clear();
    std::vector<std::pair<float,U>> order;
    for(const auto& p:d.people)if(!p.posted)order.push_back({Dice(p.who*7u+d.chronicle.next,17)+(o.why.find(Called(p.who,g))!=std::string::npos?-9.f:0.f)+(p.title==trades0[Labourer].title[g]?-.55f:p.title==trades0[7].title[g]?.9f:p.works[0]==Building||p.works[0]==Felling||p.works[0]==Watering_?.6f:p.who<Days::named?.35f:0.f),p.who});
    std::sort(order.begin(),order.end());
    for(size_t k=0;k<std::min<size_t>(10,order.size());++k){
        const auto& p=d.people[order[k].second];
        d.cast.push_back(p.who);
        s.actors.push_back({Called(p.who,g),Self(p),""});
    }
    if(o.post<d.posts.size()){
        const auto& q=d.posts[o.post];
        const auto* r=CraftOf(q.block);
        s.wish=Say(Tongue(g,"新的%s盖好了，要%u个人去干活","the new %s is finished and wants %u people","新しい%sができ、%u人の働き手が要る"),s.site.c_str(),std::max(1u,q.room));
        s.wish+=std::string(Tongue(g,"，那里的活是：","; the work there is: ","。そこの仕事："))+acts[q.act].name[g];
        if(r&&r->in[0]<Wares)s.wish+=std::string(Tongue(g,"，要用到","; it needs ","、要るもの："))+wares[r->in[0]][g];
        if(r&&r->out<Wares)s.wish+=std::string(Tongue(g,"，做出来的是","; it gives ","、できるもの："))+wares[r->out][g];
        if(!o.why.empty())s.wish+=Say(Tongue(g,"。当初领主写的是：“%s”",". What the lord once wrote: \"%s\"","。もとは領主がこう書いた：「%s」"),o.why.c_str());
        s.room=std::max(1u,q.room);s.work=acts[q.act].name[g];
    }else s.wish=Say(Tongue(g,"领主写了：“%s”","the lord wrote: \"%s\"","領主がこう書いた：「%s」"),o.why.c_str())+
        (o.all?Tongue(g,"。全村都照办，from、to 只写这件事占的时辰，who 写带头的人",". The whole village will do so; from and to are only the hours that this takes, who is whoever sets the example","。村全員がそうする。from と to はこのことに使う時間だけ、who は手本になる人"):"");
    return s;
}
void Play::Hire(World::Roster r,const Days::Opening& o){
    auto& d=days;
    const U g=tongue;
    if(!r.people.empty()&&r.act<d.deeds.size()&&r.spare<d.deeds.size()){r.act=d.deeds[r.act];r.spare=d.deeds[r.spare];}      // it chose from fewer
    const bool post=o.post<d.posts.size();
    // Without a model the first who are free take it. Work at a place is done at that place.
    if(r.people.empty()&&!post)return;
    // What is known what it is called needs nobody to think of a name for it.
    static constexpr struct { U block; const char* title[3]; } called[]={{1,{"农夫","farmer","農夫"}},{3,{"瞭望哨","lookout","見張り"}},{4,{"矿工","miner","鉱夫"}},{5,{"炼铁工","smelter","製鉄工"}},{6,{"铁匠","smith","鍛冶屋"}},
        {7,{"烧炭工","charcoal burner","炭焼き"}},{8,{"库管","storekeeper","倉番"}},{9,{"摊主","stallkeeper","売り子"}},{10,{"酒馆掌柜","innkeeper","酒場の主人"}},{11,{"马夫","groom","馬番"}},{12,{"守祠人","shrine keeper","祠守"}},{14,{"守火人","fire keeper","火の番"}}};
    const auto trade=[&](U at_,U act_){if(at_<d.posts.size()&&d.posts[at_].act==act_&&!d.posts[at_].home)for(const auto& c:called)if(c.block==d.posts[at_].block)r.title=c.title[g];};
    if(post){
        const auto& q=d.posts[o.post];
        if(r.title.empty())r.title=q.name+Tongue(g,"的人"," hand","の人");
        if(r.people.empty())for(U k=0;k<std::max(1u,q.room)&&k<d.cast.size();++k)r.people.push_back({k,Tongue(g,"正好有空","free just now","ちょうど手が空いていた")});
        r.act=q.act;for(U i=0;i<d.spots.size();++i)if(d.spots[i]==o.post)r.place=i;
    }
    if(!o.all)trade(r.place<d.spots.size()?d.spots[r.place]:~0u,r.act);
    for(const char* mark:{"，","。","、","：","；",",","."," "}){const size_t n=std::strlen(mark);while(r.title.size()>n&&r.title.compare(r.title.size()-n,n,mark)==0)r.title.resize(r.title.size()-n);}
    const U act=std::min<U>(r.act,Acts-1),at=r.place<d.spots.size()?d.spots[r.place]:~0u;
    if(o.all){
        // An hour that all of them give to it, every day.
        const float to=r.to>r.from&&r.to-r.from<=6?r.to:r.from+2;
        d.rites.erase(std::remove_if(d.rites.begin(),d.rites.end(),[&](const auto& x){return x.from<to&&r.from<x.to;}),d.rites.end());
        d.rites.push_back({r.from,to,std::uint8_t(act),at});
        const auto line=Say(Tongue(g,"从现在起，全村每天%02d:%02d到%02d:%02d%s","from now on everybody, every day from %02d:%02d to %02d:%02d: %s","これからは村の全員が毎日%02d:%02dから%02d:%02dまで%s"),int(r.from),int(r.from*60)%60,int(to),int(to*60)%60,acts[act].name[g]);
        std::printf("[Life] %s | %s\n",Clock().c_str(),line.c_str());
        for(auto& p:d.people)Learn(p,line);
        Witness(679,line,d.board,.4f,60,false,0);
        return;
    }
    float span=r.to-r.from;if(span<=0)span+=24;
    if(span<4||span>14)span=std::clamp(span,9.f,14.f);
    const bool craft=at<d.posts.size()&&d.posts[at].block!=~0u&&!d.posts[at].strip&&CraftOf(d.posts[at].block)&&CraftOf(d.posts[at].block)->act==act&&(act==Sell||CraftOf(d.posts[at].block)->out<Wares);
    const U work=craft?U(Crafting):act==Till?U(Farming):act==Fell?U(Felling):act==Mine?U(Quarrying):act==Raise_?U(Building):act==Pick?U(Gathering):act==Fetch?(at==AtWell?U(Watering_):U(Hauling)):U(Duty);
    // Who takes up a common trade is called as the others in it are.
    static constexpr const char* common[][3]={{"","",""},{"农夫","farmer","農夫"},{"樵夫","woodcutter","きこり"},{"石匠","mason","石工"},{"挑水工","water carrier","水くみ"},{"木匠","carpenter","大工"},{"","",""},{"采集人","gatherer","採集人"},{"帮工","day labourer","手伝い"}};
    if(o.who!=~0u&&work<std::size(common)&&*common[work][0])r.title=common[work][g];
    for(const auto& c:r.people){
        if(c.who>=d.cast.size())continue;
        auto& p=d.people[d.cast[c.who]];
        const std::string was=p.title;
        const bool farmer=p.works[0]==Farming&&!p.posted;
        Drop(p);
        p.works={std::uint8_t(work),std::uint8_t(work==Duty?NoToil:Hauling)};p.bench=at;p.duty=std::uint8_t(act);
        p.spare=std::uint8_t(r.spare<Acts&&!acts[r.spare].yields&&r.spare!=Eat?r.spare:U(Chat));
        p.hours=Daily(r.from,std::fmod(r.from+span,24.f));
        p.title=r.title;p.posted=true;p.next=d.hour;
        const auto line=Say(Tongue(g,"%s不当%s了，从现在起是%s：%s","%s, once a %s, is a %s now: %s","%sは%sをやめて、%sになった：%s"),Called(p.who,g).c_str(),was.c_str(),r.title.c_str(),c.why.c_str());
        std::printf("[Life] %s | %s | %s@%s %02d:%02d +%.0f h\n",Clock().c_str(),line.c_str(),acts[act].name[g],at<d.posts.size()?d.posts[at].name.c_str():Tongue(g,"家","home","家"),int(r.from),int(r.from*60)%60,span);
        Learn(p,Say(Tongue(g,"我现在是%s了，因为：%s","I am a %s now, because: %s","今は%sになった。理由：%s"),r.title.c_str(),c.why.c_str()));
        Witness(680+p.who,line,p.foot,.4f,60,false,0);
        // Somebody has to see to the field that he leaves.
        if(farmer)for(auto& n:d.people)if(!n.posted&&n.title==trades0[Labourer].title[g]&&n.who!=p.who){
            const auto& t=trades0[Farmer];
            n.title=t.title[g];std::copy(std::begin(t.works),std::end(t.works),n.works.begin());n.bench=AtField+n.who%4u;n.hours=Daily(t.from,t.to);
            Learn(n,Say(Tongue(g,"%s去当%s了，他的田现在归我种","%s is a %s now, and the field is mine to work","%sが%sになったので、畑を引き継いだ"),Called(p.who,g).c_str(),r.title.c_str()));
            std::printf("[Life]   %s takes over the field\n",Called(n.who,1).c_str());
            break;
        }
    }
}
// What lies where: one thing for each that there is.
void Play::ShowWares(RenderScene& scene) const {
    using namespace DirectX;
    for(auto& h:heaps)h.clear();
    PrimitiveRenderDesc desc{};
    const auto put=[&](PrimitiveMeshKind kind,V at,V s,V rgb,float yaw_=0,float roll=0){
        desc.kind=kind;desc.baseColor={rgb.x,rgb.y,rgb.z,1};desc.roughness=.92f;
        XMFLOAT4X4 world;
        XMStoreFloat4x4(&world,XMMatrixScaling(s.x,s.y,s.z)*XMMatrixRotationZ(roll)*XMMatrixRotationY(yaw_)*XMMatrixTranslation(at.x,at.y,at.z));
        // One of them in the scene costs a draw in each cascade: only what is near casts a shadow.
        const V to=at-eye;
        if(Dot(to,to)<26*26){scene.SubmitPrimitiveMesh(world,desc,"CrownWork");return;}
        PrimitiveDirectInstanceDesc one;one.world=world;one.color=desc.baseColor;one.roughness=desc.roughness;
        heaps[kind==PrimitiveMeshKind::Cube?0:kind==PrimitiveMeshKind::Sphere?1:2].push_back(one);
    };
    const auto cube=PrimitiveMeshKind::Cube,round_=PrimitiveMeshKind::Sphere,pipe=PrimitiveMeshKind::Cylinder;
    // `n` of a ware about `at`, `wide` across, the first ones at the bottom.
    const auto pile=[&](U ware,V at,U n,float wide,float turn_){
        const auto on=[&](float x,float y,float z){V p=at+V{x*std::cos(turn_)+z*std::sin(turn_),0,z*std::cos(turn_)-x*std::sin(turn_)};p.y=matter.land.Sample(p.x,p.z)+y;return p;};
        const V c=on(0,0,0);
        if(Length(c-eye)>170)n=std::min(n,8u);
        for(U k=0;k<n;++k){
            const float r=Dice(k*7u+ware,U(at.x*3+at.z*5)),q=Dice(k*13u+ware,17);
            if(ware==Wood){
                // Logs across, each course one shorter.
                U row=std::max(2u,U(wide/.27f)),i=k,up=0;while(i>=row&&row>1){i-=row;--row;++up;}
                put(pipe,on((float(i)-.5f*(row-1))*.27f,.13f+.235f*up,.05f*(q-.5f)),{.25f,1.7f+.2f*r,.25f},V{.29f,.175f,.090f}*(.75f+.5f*r),turn_+1.5708f,1.5708f);
                continue;
            }
            const float s=ware==Food?.47f:ware==Stone?.44f:ware==Iron?.30f:ware==Tools?.50f:.36f;
            const U row=std::max(1u,U(wide/(s*1.12f))),deep=2+(n>row*6),up=k/(row*deep),i=k%row,j=k/row%deep;
            const V p=on((float(i)-.5f*(row-1)+.12f*(r-.5f))*s*1.12f,0,(float(j)-.5f*(deep-1)+.12f*(q-.5f))*s*1.12f);
            switch(ware){
            case Food:put(round_,p+Up*(.21f+.33f*up),{.46f,.42f,.40f},V{.60f,.49f,.27f}*(.8f+.35f*r),turn_+.6f*q);put(cube,p+Up*(.44f+.33f*up),{.09f,.08f,.09f},{.34f,.25f,.13f},r);break;
            case Stone:put(cube,p+Up*(.19f+.37f*up),{.42f,.38f,.40f},V{.45f,.43f,.39f}*(.75f+.45f*r),turn_+.35f*(q-.5f));break;
            case Ore:put(cube,p+Up*(.15f+.28f*up),{.34f,.29f,.32f},V{.36f,.19f,.12f}*(.7f+.6f*r),1.5f*q,.3f*(r-.5f));break;
            case Coal:put(cube,p+Up*(.13f+.25f*up),{.33f,.26f,.30f},V{.052f,.049f,.047f}*(.7f+.7f*r),1.5f*q,.3f*(r-.5f));break;
            case Iron:put(cube,p+Up*(.07f+.13f*up),{.27f,.12f,.62f},V{.36f,.38f,.41f}*(.8f+.3f*r),turn_);break;
            case Tools:put(cube,p+Up*(.21f+.43f*up),{.48f,.42f,.46f},V{.34f,.22f,.12f}*(.8f+.4f*r),turn_);put(cube,p+Up*(.44f+.43f*up),{.07f,.10f,.60f},{.45f,.47f,.50f},turn_+1.f*q);break;
            default:break;
            }
        }
    };
    for(size_t i=0;i<days.posts.size();++i){
        const auto& q=days.posts[i];
        if(q.store){
            const V at=i==AtYard?yardAt:q.face+V{0,0,-Room(q.block).z-2.6f};
            for(U w=0;w<Wares;++w)if(q.stock[w]>=.5f)pile(w,at+Lane(w),std::min(w==Wood?60u:40u,U(q.stock[w]/(w==Food?2.f:1.f)+.5f)),w==Food?2.4f:w==Wood?2.4f:1.7f,0);
            continue;
        }
        if(q.home){
            if(!q.heads)continue;
            // By the door: firewood on one side, the barrel on the other.
            // Along the wall where one goes in, under the eaves.
            const V half=(q.walls.hi-q.walls.lo)*.5f,off=Flat(q.at-q.face);
            const bool gable=std::abs(off.x)-half.x>std::abs(off.z)-half.z;
            const V out=gable?V{off.x>0?1.f:-1.f,0,0}:V{0,0,off.z>0?1.f:-1.f},side{out.z,0,-out.x};
            const float reach=(gable?half.x:half.z)-.12f,along=(gable?half.z:half.x)-1.5f,turn_=Dot(off,side)>0?-1.f:1.f;
            if(q.stock[Wood]>=.5f)pile(Wood,Flat(q.face)+out*reach+side*(turn_*along),U(1.5f*q.stock[Wood]+.5f),.8f,std::atan2(side.x,side.z));
            V b=q.face+out*(reach+.05f)-side*(turn_*(along+.5f));b.y=matter.land.Sample(b.x,b.z)+.40f;
            put(pipe,b,{.62f,.80f,.62f},{.25f,.155f,.080f});
            const float full=std::min(1.f,q.stock[Water]/std::max(1.f,q.want[Water]));
            put(pipe,b+Up*(-.26f+.66f*full+.01f),{.54f,.02f,.54f},{.10f,.24f,.30f});
            continue;
        }
        // A heap beside the way in, not on it.
        const V side=q.job!=~0u?V{(days.jobs[q.job].at.x>q.at.x?-1.f:1.f)*2.6f,0,-.4f}:q.strip?V{0,0,3.2f}:V{2.8f,0,1.6f};
        U n=0;
        for(U w=0;w<Wares;++w)if(w!=Water&&q.stock[w]>=.5f)pile(w,q.at+side+V{(side.x<0?-1.7f:1.7f)*float(n++),0,0},std::min(28u,U(q.stock[w]/(w==Food?2.f:1.f)+.99f)),1.4f,0);
    }
}
// What grows in the fields, piece by piece: many small things that cast no shadow.
void Play::Grow(){
    auto& d=days;
    if(!d.lord||d.posts.empty()){greens.clear();return;}
    using namespace DirectX;
    greens.clear();
    // Stumps, and the young trees beside them.
    for(const auto& s:d.posts[AtWood].spots)if(s.stage==2){
        const auto put=[&](V at,V size,V rgb,float turn_){
            PrimitiveDirectInstanceDesc one;
            XMStoreFloat4x4(&one.world,XMMatrixScaling(size.x,size.y,size.z)*XMMatrixRotationY(turn_)*XMMatrixTranslation(at.x,at.y,at.z));
            one.color=XMFLOAT4{rgb.x,rgb.y,rgb.z,1};one.roughness=.92f;greens.push_back(one);
        };
        const float tall=.5f+3.1f*s.grown,a=6.28f*Dice(U(s.at.x*7),U(s.at.z*5));
        put(s.at+Up*.14f,{.52f,.34f,.50f},{.33f,.21f,.11f},a);put(s.at+Up*.32f,{.44f,.03f,.42f},{.58f,.43f,.25f},a);
        const V c=s.at+V{.9f*std::cos(a),0,.9f*std::sin(a)};
        put(c+Up*(.5f*tall),{.05f+.10f*s.grown,tall,.05f+.10f*s.grown},{.30f,.19f,.10f},a);
        for(U k=0;k<5;++k){const float b=a+2.4f*k,r=(.10f+.42f*s.grown)*(k?1.f:0.f),w=.24f+.85f*s.grown;put(c+V{r*std::cos(b),tall*(.62f+.10f*k),r*std::sin(b)},{w,.62f*w,w},V{.09f,.24f,.11f}*(.8f+.11f*k),b);}
    }
    for(const auto& q:d.posts)if(q.strip&&!q.site)for(size_t k=0;k<q.spots.size();++k){
        const auto& s=q.spots[k];
        if(!s.stage)continue;
        const U key=U(k)*31u+q.goal*977u;
        const float ripe=std::clamp((s.grown-.62f)/.38f,0.f,1.f);
        const V to=s.at-eye;
        const bool fine=Dot(to,to)<34*34;
        const auto put=[&](float x,float y,float z,float wide,float tall,float a,float b,V rgb){
            PrimitiveDirectInstanceDesc one;
            XMStoreFloat4x4(&one.world,XMMatrixScaling(wide,tall,wide)*XMMatrixRotationRollPitchYaw(.26f*(a-.5f),3.f*b,.26f*(b-.5f))*XMMatrixTranslation(x,y,z));
            one.color=XMFLOAT4{rgb.x,rgb.y,rgb.z,1};one.roughness=.92f;
            greens.push_back(one);
        };
        for(U j=0;j<(fine?11u:5u);++j){
            const float a=Dice(key+j,3),b=Dice(key+j,5),tall=(.10f+.72f*s.grown)*(.75f+.5f*a);
            const V rgb=(V{.13f,.25f,.055f}*(1-ripe)+V{.56f,.39f,.10f}*ripe)*(.72f+.55f*b);
            if(!fine){put(s.at.x+.50f*(float(j)-2)+.12f*(b-.5f),s.at.y+.20f+.5f*tall,s.at.z+.22f*(a-.5f),.07f+.10f*s.grown,tall,a,b,rgb);continue;}
            // Near by: thin stalks, and the ears on them once it ripens.
            const float x=s.at.x+.225f*(float(j)-5)+.12f*(b-.5f),z=s.at.z+.34f*(Dice(key+j,9)-.5f);
            put(x,s.at.y+.18f+.5f*tall,z,.028f+.022f*s.grown,tall,a,b,rgb*.86f);
            if(s.grown>.5f)put(x+.13f*tall*(.5f-b),s.at.y+.18f+tall,z+.13f*tall*(a-.5f),.06f+.035f*ripe,.15f+.09f*ripe,a,b,rgb*1.12f);
            else put(x,s.at.y+.18f+.55f*tall,z,.11f*(.4f+s.grown),.03f,b,a,rgb*1.1f);
        }
    }
}
// What has come of all the work, for the will and for J.
std::string Yielded(const Days& d,U g){
    std::string s;
    if(d.posts.empty())return s;
    s=Tongue(g,"\n堆场里有：","\nIn the yard: ","\n置き場にあるもの：");
    bool any=false;
    for(U k=0;k<Wares;++k)if(k!=Water){s+=(any?Tongue(g,"、",", ","、"):"")+std::string(wares[k][g])+" "+std::to_string(int(d.posts[AtYard].stock[k]));any=true;}
    if(d.sold)s+=Say(Tongue(g,"；卖出去%u份","; sold: %u","、売れたもの：%u"),d.sold);
    s+=Tongue(g,"。",".","。");
    U hungry=0,idle=0;for(const auto& p:d.people){hungry+=p.need[Days::Fed]<25;idle+=p.idle;}
    if(hungry)s+=Say(Tongue(g,"%u个人在挨饿。"," %u of them go hungry.","%u人が腹をすかせている。"),hungry);
    if(idle>1)s+=Say(Tongue(g,"%u个人没活干。"," %u of them have nothing to do.","%u人は仕事がない。"),idle);
    for(const auto& q:d.posts)if(!q.home&&!q.site)if(const auto* r=CraftOf(q.block);r&&r->in[0]<Wares&&q.stock[r->in[0]]<1)s+=Say(Tongue(g,"%s缺%s。"," The %s lacks %s.","%sには%sが足りない。"),q.name.c_str(),wares[r->in[0]][g]);
    return s;
}
// What this one is about just now, in a few words.
std::string Play::Doing(const Days::Person& p) const {
    const auto& d=days;
    const U g=tongue;
    const auto name=[&](U post){return post<d.posts.size()?d.posts[post].name:std::string();};
    if(p.task==Days::Sheet::Task)return Tongue(g,"照领主的图纸盖房子","building by the lord's drawing","領主の図面で家を建てている");
    if(p.task)return Tongue(g,"有事在身","on an errand","用事をしている");
    if(p.way==Days::Person::Flee)return Tongue(g,"在逃命","running for his life","逃げている");
    if(p.steps.empty())return Tongue(g,"在想接下来做什么","wondering what to do next","次に何をするか考えている");
    const auto& s=p.steps.front();const auto& c=p.chore;
    const bool goes=p.way==Days::Person::Walk;
    if(c.ware<Wares&&c.to<d.posts.size()){
        const char* ware=wares[c.ware][g];const U many=U(c.many+.5f);
        return c.took?Say(Tongue(g,"把%u份%s送到%s","bringing %u %s to %s","%u個の%sを%sへ運ぶ"),many,ware,name(c.to).c_str()):
            Say(Tongue(g,"去%s取%s，要送到%s","off to %s for %s, wanted at %s","%sへ%sを取りに行く。届け先は%s"),name(c.from).c_str(),ware,name(c.to).c_str());
    }
    if(s.end==Slept)return goes?Tongue(g,"回家睡觉","going home to sleep","家へ帰って寝る"):Tongue(g,"睡着了","asleep","眠っている");
    if(s.end==Ate)return goes?Tongue(g,"回家吃饭","going home to eat","家へ帰って食事"):Tongue(g,"正在吃饭","eating","食事中");
    if(s.end==Drank)return goes?Tongue(g,"口渴，去喝水","thirsty, going for water","のどが渇いて水を飲みに行く"):Tongue(g,"在喝水","drinking","水を飲んでいる");
    if(s.end==Equipped)return Tongue(g,"去堆场领一件铁器","off to the yard for an iron tool","置き場へ鉄の道具を取りに行く");
    if(c.work==Farming){const char* what=s.body==Pulling?Tongue(g,"收割","reaping","収穫"):s.body==Hoeing?Tongue(g,"翻地播种","sowing","種まき"):Tongue(g,"浇水除草","watering and weeding","水やりと草取り");return goes?Say(Tongue(g,"下田去%s","off to the field: %s","畑へ。%s"),what):std::string(what);}
    if(c.work==Felling&&c.post<d.posts.size()&&c.spot<d.posts[c.post].spots.size()){const bool lies=d.posts[c.post].spots[c.spot].stage;return lies?Tongue(g,"把倒下的树劈成木料","cutting up the fallen tree","倒した木を切り分ける"):goes?Tongue(g,"去砍树","off to fell a tree","木を切りに行く"):Tongue(g,"砍树","felling a tree","木を切る");}
    if(!s.act)return s.goal==d.boardGoal?Tongue(g,"去看告示板","going to read the board","掲示板を見に行く"):goes?Tongue(g,"回家","going home","家に帰る"):Tongue(g,"歇着","resting","休んでいる");
    const auto where=name(s.post);
    if(p.idle)return Tongue(g,"没活干，闲着","nothing to do","仕事がなくて暇にしている");
    return where.empty()?std::string(acts[s.act].name[g]):Say(goes?Tongue(g,"去%s%s","off to %s: %s","%sへ。%s"):Tongue(g,"在%s%s","at %s: %s","%sで%s"),where.c_str(),acts[s.act].name[g]);
}
// Who this one is, by what it does here; in the city by the trades of the street.
std::string Play::Self(const Days::Person& p) const {
    const U g=tongue;
    if(p.title.empty())return Part(p.who,g);
    std::string s=Nature(p);
    s+=Tongue(g,"，这会儿",", just now ","。今は")+Doing(p);
    if(p.need[Days::Fed]<25)s+=Tongue(g,"，饿着肚子",", hungry","。空腹");
    if(p.need[Days::Rested]<20)s+=Tongue(g,"，累坏了",", worn out","。疲れきっている");
    return s;
}
std::string Play::Nature(const Days::Person& p) const {
    const U g=tongue;
    std::string s=p.who<Days::named?std::string(citizens[p.who].who[g])+Say(Tongue(g,"，在这个村子当%s",", here a %s","。この村では%s"),p.title.c_str()):p.title+Tongue(g,"，",", ","。")+tempers[(p.who*3+p.who/5)%5][g];
    // As old and as strong as they are: it decides what one is good for.
    const U age=p.who==0?68u:p.who==1?23u:p.who==2?41u:p.who==3?47u:p.who==4?19u:p.title==trades0[7].title[g]?61u+p.who%14u:17u+U(41*Dice(p.who,51));
    const float strong=Dice(p.who,52)-(age>55?.6f:0.f);
    s+=Say(Tongue(g,"，%u岁，%s",", %u years old, %s","。%u歳、%s"),age,strong<.05f?Tongue(g,"没什么力气","weak","力はない"):strong<.62f?Tongue(g,"力气一般","of common strength","力は人並み"):Tongue(g,"力气大","strong","力が強い"));
    return s;
}
// The body of whoever is at something: one movement after the other, with breaks.
void Play::Busy(Days::Person& p,float dt,float legs){
    auto& d=days;
    using P=Days::Person;
    static const std::array<float,TownWorks> seconds=[]{std::array<float,TownWorks> s{};for(U k=0;k<TownWorks;++k)s[k]=std::max(.2f,TownWorkSeconds(k));return s;}();
    if(p.way==P::Walk){
        p.move=p.load>=Wares?U(NoWork):p.load==Food||p.load==Water||p.load==Iron||p.load==Tools?U(Carrying):U(Wheeling);
        p.moved=p.gait;p.pause=0;
        if(p.speed<.1f)p.move=NoWork;
        return;
    }
    if(p.way!=P::Stand||p.physical||p.speed>0||p.aimed){p.move=NoWork;return;}
    const std::uint8_t* body=nullptr;bool steady=true;
    std::uint8_t one[3]{};
    if(p.task==Days::Sheet::Task){if(p.way==Days::Person::Stand&&d.sheet.stage!=Days::Sheet::Waiting)body=acts[Raise_].body;}
    else if(p.task){for(const auto& s:d.sent)if(s.id==p.task&&s.state==2&&s.verb==World::Work)body=acts[Raise_].body;}
    else if(!p.steps.empty()){
        const auto& s=p.steps.front();
        if(s.body){one[0]=one[1]=s.body;one[2]=s.body==Watering?U(Pulling):s.body;body=one;}
        else if(s.end==Take||s.end==Give||s.end==Drank||s.end==Equipped){one[0]=one[1]=one[2]=s.end==Drank?U(Drinking):U(Pulling);body=one;}
        else body=acts[s.act].body;
        steady=s.act!=Chat&&s.act!=Sell&&s.act!=Drink;
    }
    if(!body||!body[0]){p.move=NoWork;return;}
    if(p.move==NoWork||p.move==Carrying||p.move==Wheeling){
        if((p.pause-=dt*legs)>0)return;
        // The first of the three is what one does mostly.
        const float q=Dice(p.who*5u,U(clock*3));
        p.move=body[q<.55f?0:q<.8f?1:2];p.moved=0;
        if(!p.move)return;
    }
    p.moved+=dt*std::min(legs,2.5f)*(.92f+.16f*Dice(p.who,41))/seconds[p.move];
    if(p.moved<1)return;
    p.moved=0;p.move=NoWork;p.pause=steady?.05f+.3f*Dice(p.who,U(clock)):2.f+9.f*Dice(p.who,U(clock));
    // Who stands together tells what is new.
    if(p.act==Chat||p.act==Drink)d.Near(p.foot,4.2f,[&](U o,float){if(o!=p.who&&d.people[o].notice<p.notice)Heed(d.people[o],p.notice,p.who);});
}
// Where the light of a house comes out: along its walls, whatever is open at the height of the eyes
// and closed below. A hole that somebody has blown into it does as well.
void Play::Panes(Days::Lamp& l){
    auto& d=days;
    l.panes=0;
    Box b;bool known=false;
    if(const auto it=d.houses.find(l.home);it!=d.houses.end()){b=it->second;known=true;}
    else for(const auto& j:d.jobs)if(l.home!=~0u?j.goal==l.home&&!j.block:l.post<d.posts.size()&&j.post==l.post&&j.half.x>0){
        b={j.at+V{-3.8f,0,-2.8f},j.at+V{3.8f,3,2.8f}};known=true;
        if(j.half.x>0)b={j.at-j.half,j.at+j.half};
    }
    if(!known)return;
    const V mid{(b.lo.x+b.hi.x)*.5f,0,(b.lo.z+b.hi.z)*.5f};const float hx=.5f*(b.hi.x-b.lo.x)+.3f,hz=.5f*(b.hi.z-b.lo.z)+.3f;
    for(int side=0;side<4&&l.panes<std::size(l.pane);++side){
        const V out=side==0?V{0,0,-1}:side==1?V{1,0,0}:side==2?V{0,0,1}:V{-1,0,0},along{-out.z,0,out.x};
        const float reach=out.x!=0?hx:hz,half=(out.x!=0?hz:hx)-.5f;
        float open=0,sum=0,deep=0;
        for(float t=-half;t<=half+.3f;t+=.3f){
            V p=mid+out*reach+along*t;p.y=matter.land.Sample(p.x,p.z);
            const Hit low=matter.Trace(p+Up*.75f,out*-1.f,2.6f,{},false,false);
            const float wall=low.Found()?Length(low.point-(p+Up*.75f)):0;
            const bool window=t<=half&&low.Found()&&!matter.Trace(p+Up*1.75f,out*-1.f,wall+.45f,{},false,false).Found();
            if(window){open+=1;sum+=t;deep+=wall;continue;}
            if(open>=1&&open<=8&&l.panes<std::size(l.pane)){
                const float wall_=deep/open;
                V q=mid+out*reach+along*(sum/open);const float ground=matter.land.Sample(q.x,q.z);
                float lo=1.75f,hi=1.75f;
                const auto through=[&](float y){q.y=ground+y;return !matter.Trace(q,out*-1.f,wall_+.45f,{},false,false).Found();};
                while(lo>.8f&&through(lo-.15f))lo-=.15f;
                while(hi<3.4f&&through(hi+.15f))hi+=.15f;
                q=q-out*(wall_-.06f);q.y=ground+.5f*(lo+hi);
                l.pane[l.panes++]={q,.5f*(open*.3f),.5f*(hi-lo)+.07f,U(side)+1};
            }
            open=sum=deep=0;
        }
    }
    std::printf("[Life] windows of %u: %u\n",l.home,l.panes);
}
// Hearths, windows and chimneys: they burn where somebody is, and where there is wood.
void Play::Kindle(float dt){
    auto& d=days;
    if(d.lamps.empty())return;
    if((d.lampTick-=dt)<=0){
        d.lampTick=.4f;
        const float h=OfDay(d.hour);
        d.dark=1-Ramp(5.4f,6.9f,h)+Ramp(17.9f,19.3f,h);
        const auto drawn_=[&](const Days::Lamp& l){return l.post<d.posts.size()&&std::any_of(d.jobs.begin(),d.jobs.end(),[&](const auto& j){return j.post==l.post&&j.half.x>0;});};
        for(auto& l:d.lamps)if(l.panes==~0u&&!d.away&&(l.home!=~0u||drawn_(l))){Panes(l);break;}        // one house at a time
        std::unordered_map<U,U> in,up,at,awake;for(const auto& p:d.people)awake[p.home]+=!p.asleep;
        std::unordered_map<U,const Days::Post*> home;
        for(const auto& p:d.people){if(p.way==Days::Person::Inside){++in[p.goal];up[p.goal]+=!p.asleep;}else if(p.way==Days::Person::Stand&&p.chore.hands)++at[p.chore.post];}
        for(const auto& q:d.posts)if(q.home)home[q.goal]=&q;
        for(auto& l:d.lamps){
            if(l.home!=~0u){
                const auto it=home.find(l.home);
                const bool wood_=it==home.end()||it->second->stock[Wood]>.2f;
                // Somebody up and about in it; the fire kept in for those who are still out; embers when all are asleep.
                const bool lives=it!=home.end()&&it->second->heads;
                l.wantLit=!lives?0.f:d.dark*(up.count(l.home)&&up[l.home]?1.f:awake[l.home]?.62f:in.count(l.home)?.14f:0.f);
                l.wantSmoke=in.count(l.home)&&wood_&&((h>5.f&&h<7.8f)||(h>11.3f&&h<13.4f)||(h>17.4f&&h<21.5f))?.62f+.3f*Dice(l.home,5):0.f;
            }else if(l.block==14){l.wantLit=d.dark;l.wantSmoke=.35f*d.dark;}
            else if(l.block>=8&&l.block!=10&&l.block!=14&&l.block!=9){l.wantLit=h<1||h>5?d.dark:.12f*d.dark;l.wantSmoke=0;}
            else if(l.block==10){l.wantLit=h<1||h>5?d.dark:0.f;l.wantSmoke=h>9&&h<23?.8f:0.f;}
            else{
                const auto* r=l.post<d.posts.size()?CraftOf(d.posts[l.post].block):nullptr;
                const bool on=at.count(l.post)!=0,banked=r&&r->in[0]<Wares&&d.posts[l.post].stock[r->in[0]]>=1;
                l.wantLit=on?1.f:banked?.3f:0.f;l.wantSmoke=on?1.15f:banked?.35f:0.f;
            }
            if(l.home==~0u&&drawn_(l))l.wantLit=std::max(l.wantLit,.35f);        // a lantern hangs in it, and there is somebody to look after it
        }
    }
    const float k=Blend(dt,1.1f*std::clamp(d.rate/Days::calmRate,1.f,12.f));
    for(auto& l:d.lamps){l.lit+=(l.wantLit-l.lit)*k;l.smoke+=(l.wantSmoke-l.smoke)*k;}
}
// Who the traveller, or the lens of a film, looks at: how that one is and what he is about.
void Play::Regard(){
    auto& d=days;auto& v=hud.day;
    v.card={};
    if(!d.lord||d.posts.empty())return;
    std::fill(std::begin(v.stores),std::end(v.stores),0.f);
    for(const auto& q:d.posts)if(q.store)for(U w=0;w<Wares;++w)v.stores[w]+=q.stock[w];
    v.idle=v.hungry=0;for(const auto& p:d.people){v.idle+=p.idle;v.hungry+=p.need[Days::Fed]<25;}
    if(hud.transforming||!hud.mortal)return;
    U best=d.tail<d.people.size()?d.tail:~0u;
    float most=.955f;
    if(best==~0u&&!d.framed)for(const auto& p:d.people){
        if(!p.Out()||p.physical)continue;
        const V to=p.foot+Up*1.1f-eye;const float r=Length(to),c=Dot(to,look)/std::max(.1f,r)-.0011f*r;
        if(r<26&&c>most){most=c;best=p.who;}
    }
    if(best==~0u)return;
    const auto& p=d.people[best];
    v.card.name=Called(best,tongue);v.card.title=p.title;v.card.doing=Doing(p);
    for(U k=0;k<Days::Needs;++k)v.card.need[k]=p.need[k]/100;
    v.card.heart=p.heart/100;v.card.tool=p.tool>0;
    v.card.mouth={p.foot.x,p.foot.y+2.05f,p.foot.z};v.card.hidden=!p.Out();
}
