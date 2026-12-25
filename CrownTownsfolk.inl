// AI_NAV_CROWN_TOWNSFOLK: see CrownDays.h. Included in CrownDays.inl.
// The streets and the legs: where one can walk, and what a blast does to people. One look
// at the streets for all of them, and one table of steps for each goal; nobody searches a
// way alone. Time that runs (N) takes longer strides over the same squares.
namespace {
float Dice(U a,U b){return float(Fracture::Hash(a*2654435761u^(b*40503u+977u))&65535u)/65535.f;}
}
bool Play::Floor(float x,float z,float& y) const {
    y=matter.land.Sample(x,z);
    const float e=1.2f;
    for(int k=0;k<4;++k)if(std::abs(matter.land.Sample(x+(k<2?(k?e:-e):0),z+(k<2?0:(k==2?e:-e)))-y)>.75f)return false;
    const Hit hit=matter.Trace({x,y+14.f,z},Up*-1.f,20.f,{.32f,.1f,.32f},false,false);
    if(hit.Found()){
        if(hit.point.y>y+1.1f)return false;         // under a roof, on a wall
        y=std::max(y,hit.point.y);
    }
    if(matter.Obstructed({x,y+1.0f,z})||matter.Obstructed({x,y+1.7f,z}))return false;
    // Not on or in a loose stone either.
    float reach=3.6f;V normal;U id=0;
    return !device.CastDebris({x,y+4.f,z},Up*-1.f,{.38f,.1f,.38f},reach,normal,id,.05f);
}
// Steps (tenths of a square) from everywhere to a goal; 65535: no way. `until`: only as far as
// that square, for a way that one alone will take.
std::vector<std::uint16_t> Play::Steps(V goal,U until) const {
    const auto& s=days.streets;
    const U n=s.n;
    std::vector<std::uint16_t> cost(size_t(n)*n,65535);
    const U from=s.At(goal.x,goal.z);
    if(from==~0u)return cost;
    std::vector<std::vector<U>> ring(16);           // a queue for whole costs under 16
    cost[from]=0;ring[0].push_back(from);
    size_t left=1;
    for(U at=0;left;++at){
        auto& now=ring[at%16];
        for(size_t k=0;k<now.size();++k){
            const U i=now[k];--left;
            if(cost[i]!=at)continue;
            if(i==until)return cost;
            const int x=int(i%n),z=int(i/n);
            for(int b=-1;b<=1;++b)for(int a=-1;a<=1;++a){
                const int X=x+a,Z=z+b;
                if((!a&&!b)||X<0||Z<0||X>=int(n)||Z>=int(n))continue;
                const U j=U(X)+n*U(Z);
                if(!s.open[j]||std::abs(s.y[j]-s.y[i])>(a&&b?.85f:.62f))continue;
                if(a&&b&&(!s.open[U(X)+n*U(z)]||!s.open[U(x)+n*U(Z)]))continue;       // no corner is cut
                const U c=at+(a&&b?14u:10u);
                if(c<cost[j]){cost[j]=std::uint16_t(c);ring[c%16].push_back(j);++left;}
            }
        }
        now.clear();
        if(at>60000)break;
    }
    return cost;
}
// Look at the streets about `at`: all of them, or again where something changed.
void Play::Survey(V at,float reach){
    auto& s=days.streets;
    const U n=s.n;
    if(!(reach>0)){
        s.lo={at.x-.5f*n*s.cell,0,at.z-.5f*n*s.cell};
        s.y.assign(size_t(n)*n,0);s.open.assign(size_t(n)*n,0);
    }
    for(U i=0;i<n*n;++i){
        const V p=s.Middle(i);
        if(reach>0&&Length(V{p.x-at.x,0,p.z-at.z})>reach)continue;
        s.open[i]=Floor(p.x,p.z,s.y[i]);
    }
    // What is only laid by hand yet is in the way too.
    const auto shut=[&](const Days::Job& j,V r){for(U i=0;i<n*n;++i){const V p=s.Middle(i);if(std::abs(p.x-j.at.x)<r.x+.3f&&std::abs(p.z-j.at.z)<r.z+.3f)s.open[i]=0;}};
    for(const auto& j:days.jobs)if(!j.real&&j.next&&(j.half.x>0||Closed(j.block)))shut(j,j.half.x>0?j.half:Room(j.block));
    if(days.sheet.stage>=Days::Sheet::Raising)shut(days.sheet.work,days.sheet.work.half);
    s.steps.resize(s.goal.size());s.stale.assign(s.goal.size(),1);
    for(size_t k=0;k<s.goal.size();++k)if(!(reach>0)||!k||s.steps[k].size()!=size_t(n)*n){s.steps[k]=Steps(s.goal[k]);s.stale[k]=0;}
}
// The square nearest to `p` from which the people can be reached.
bool Play::Reachable(V p,float within,V& at) const {
    const auto& s=days.streets;
    if(s.steps.empty())return false;
    float best=within;
    for(U i=0;i<s.open.size();++i)if(s.open[i]&&s.steps[0][i]<65535){
        const V m=s.Middle(i);
        const float far_=Length(V{m.x-p.x,0,m.z-p.z});
        if(far_<best){best=far_;at=m;}
    }
    return best<within;
}
namespace {
// The nearest square to `p` from which a table leads on.
U Beside(const Days::Streets& s,V p,const std::vector<std::uint16_t>& table){
    const U c=s.At(p.x,p.z);
    if(c==~0u||table[c]<65535)return c;
    float near_=5;U best=~0u;
    for(int b=-3;b<=3;++b)for(int a=-3;a<=3;++a){
        const int x=int(c%s.n)+a,z=int(c/s.n)+b;
        if(x<0||z<0||x>=int(s.n)||z>=int(s.n)||table[U(x)+s.n*U(z)]==65535)continue;
        const V m=s.Middle(U(x)+s.n*U(z));const float r=Length(V{m.x-p.x,0,m.z-p.z});
        if(r<near_&&std::abs(m.y-p.y)<1.9f){near_=r;best=U(x)+s.n*U(z);}
    }
    return best;
}
}
void Play::Scare(Days::Person& p,V from){
    auto& s=days.streets;
    p.move=0;
    if(!p.Out()||p.way==Days::Person::Thrown)return;
    Drop(p);
    // To the door that is near them and far from it.
    float best=-1e9f;U door=~0u;
    const U here=s.steps.empty()?~0u:Beside(s,p.foot,s.steps[0]);
    for(U k=1;k<s.doors&&here!=~0u;++k){
        if(s.steps[k][here]==65535)continue;
        const float score=1.2f*std::min(60.f,Length(s.goal[k]-from))-.125f*s.steps[k][here];
        if(score>best){best=score;door=k;}
    }
    // Whatever it was about waits.
    for(auto& e:days.sent)if(e.who==p.who&&e.state&&e.state<9){e.state=0;e.due=days.hour+.4+.8*Dice(p.who,3);}
    p.task=0;p.faces=false;
    p.way=Days::Person::Flee;p.goal=door;p.wait=.12f+.05f*(p.who%7u);
    p.look=Unit(V{p.foot.x-from.x,0,p.foot.z-from.z}+V{.01f,0,0});
}
// Something was done, wherever in the game that is.
void Play::Did(U kind,V at,float reach){
    static constexpr const char* what[Days::Deed::Change+1][3]={
        {"%s用光弹炸了这里","%s set off a blast here","%sがここを光弾で吹き飛ばした"},{"%s一头撞了过来","%s charged through here","%sがここへ突っ込んだ"},
        {"%s挥出一刀，把东西切断了","%s cut something clean through","%sが一太刀で切り裂いた"},{"%s用光柱打穿了东西","%s bored through with a beam of light","%sが光の柱で撃ち抜いた"},
        {"%s在这里放火","%s set fire here","%sがここに火を放った"},{"%s在这里放出大水","%s let water loose here","%sがここに水を放った"},
        {"%s在这里放出寒气","%s let frost loose here","%sがここに冷気を放った"},{"%s在这里引来雷电和狂风","%s called lightning and wind down here","%sがここに雷と風を呼んだ"},
        {"%s在大家眼前变成了巨人","%s became a giant before everybody's eyes","%sがみんなの前で巨人になった"}};
    if(kind>Days::Deed::Change)return;
    const char* who=hud.mortal||kind==Days::Deed::Change?(days.lord?Tongue(tongue,"领主","the lord","領主"):Tongue(tongue,"旅人","the traveller","旅人")):Tongue(tongue,"巨人","the giant","巨人");
    Witness(kind,Say(what[kind][tongue],who),at,std::clamp(.55f*reach,1.2f,6.f),34,true,34+3*reach);
}
// A blast, in the hand of the same publication that takes the wall away (as for the soldiers).
void Play::Startle(const Fracture::Impact& hit,Type type,Fracture::PressureField field){
    auto& d=days;
    const float radius=hit.carve.radii.x;
    if(!Crown::TestBuild()||!(radius>0))return;
    Did(type==Type::Charge?Days::Deed::Ram:Days::Deed::Blast,hit.contact,radius);
    if(d.lord)Ravage(hit.contact,radius);
    // What was only laid by hand goes with it.
    const auto gone=[&](const Days::Put& p){const V c=(p.b.lo+p.b.hi)*.5f;return Length(c-hit.contact)<radius;};
    const size_t had=d.put.size();
    d.put.erase(std::remove_if(d.put.begin(),d.put.end(),gone),d.put.end());
    for(auto& j:d.jobs)if(!j.real&&j.next&&Length(j.at-hit.contact)<radius+12){
        // The cells that are gone come to the end of what is still to be laid.
        const auto keep=std::stable_partition(j.cells.begin(),j.cells.begin()+std::ptrdiff_t(j.next),[&](const auto& p){return !gone(p);});
        j.next=size_t(keep-j.cells.begin());
    }
    if(had!=d.put.size()){d.works.clear();std::printf("[World] %zu laid cells blown away\n",had-d.put.size());}
    if(d.people.empty())return;
    U thrown=0,ran=0;
    for(auto& p:d.people)if(p.Out()){
        const V spine=p.foot+Up*std::clamp(hit.contact.y-p.foot.y,.38f,1.49f),off=spine-hit.contact;
        const float edge=std::max(0.f,Length(off)-.39f);
        if(edge<radius){
            const float exposure=hit.radial?field.Sample(off):1.f-edge/radius;
            V impulse;
            if(exposure>.002f&&SkyBattle::Shove(p.foot+Up*.95f,hit,exposure,p.who,impulse)&&device.LaunchActor(p.who,p.foot,impulse,.091f)){
                if(!p.physical)p.flight=0;
                Scare(p,hit.contact);p.physical=true;p.way=Days::Person::Thrown;p.rest=p.landing=p.speed=0;++thrown;
                continue;
            }
        }
        if(Length(off)<3.f*radius+32.f){Scare(p,hit.contact);++ran;}
    }
    if(thrown+ran){
        d.calm=0;d.lines.clear();
        std::printf("[World] blast %.1f m: %u thrown, %u run\n",radius,thrown,ran);
    }
    if(Length(V{hit.contact.x-d.stand.x,0,hit.contact.z-d.stand.z})<70+radius)d.reprobe=2.5f;
}
// Who stands in which tile, once a frame.
void Play::Tiles(){
    auto& d=days;auto& s=d.streets;
    s.first.assign(size_t(s.n/2)*(s.n/2),-1);
    for(const auto& p:d.people)if(p.Out()){auto& f=s.first[s.Tile(p.foot.x,p.foot.z)];s.after[p.who]=f;f=int(p.who);}
}
void Play::Stroll(float dt,float hours){
    auto& d=days;
    auto& s=d.streets;
    if(d.people.empty()||s.steps.empty()||dt<=0)return;
    using P=Days::Person;
    static const TownsfolkGait gait=MeasureTownsfolkGait();
    // Strides: as fast as time runs, or a way would take longer of the day than it does.
    const float legs=std::clamp(d.rate/Days::calmRate,1.f,70.f);
    d.calm+=dt*legs;
    if(d.reprobe>0&&(d.reprobe-=dt)<=0)Survey(d.stand,75);
    for(size_t k=0,made=0;k<s.stale.size()&&made<2;++k)if(s.stale[k]){s.steps[k]=Steps(s.goal[k]);s.stale[k]=0;++made;}
    Tiles();
    // Nobody stays when the giant comes.
    if(!hud.mortal&&!hud.transforming&&Length(foot-d.stand)<120){
        d.calm=std::min(d.calm,8.f);
        for(auto& p:d.people)if(p.Out()&&p.way!=P::Flee&&!p.physical&&Length(foot-p.foot)<95)Scare(p,foot);
    }
    for(auto& p:d.people){
        p.landing=Decay(p.landing,dt);
        if(p.physical){
            V at,v;bool on=false;
            if(!device.ActorFlight(p.who,at,v,on)){p.physical=false;p.way=P::Stand;continue;}
            p.flight+=dt;p.foot=at;p.air=v;
            const bool steady=on&&std::abs(v.y)<1.4f&&std::sqrt(v.x*v.x+v.z*v.z)<3.25f;
            p.rest=steady?p.rest+dt:0.f;
            if(p.rest<.07f&&p.flight<14)continue;
            device.LandActor(p.who);
            p.physical=false;p.landing=.55f;p.way=P::Stand;p.wait=.9f;p.rest=0;
            const float ground=matter.land.Sample(at.x,at.z);
            if(p.foot.y<ground)p.foot.y=ground;
            continue;
        }
        const bool asked=d.chat.open&&d.chat.who==p.who;
        if(p.way==P::Inside){
            if(!d.lord&&!p.task&&d.calm>20&&d.hour>=p.next)Habit(p);
            if(p.way==P::Inside)continue;
        }
        float want=0;
        V to{};
        // They make room for the traveller, and for him and the one he speaks to.
        V away{};
        if(hud.mortal&&!asked&&legs<2){
            V a=foot,b=foot;float room=.72f;
            if(d.chat.open){
                const V partner=d.people[d.chat.who].foot,line=Unit(V{partner.x-foot.x,0,partner.z-foot.z}+V{.0001f,0,0});
                a=foot-line*3.4f;b=partner;room=1.35f;
            }
            const V ab{b.x-a.x,0,b.z-a.z},ap{p.foot.x-a.x,0,p.foot.z-a.z};
            const V off=ap-ab*std::clamp(Dot(ap,ab)/std::max(.0001f,Dot(ab,ab)),0.f,1.f);
            const float r=Length(off);
            if(r<room&&std::abs(p.foot.y-foot.y)<2)away=r>.02f?off*(1/r):V{ab.z,0,-ab.x}*(1/std::max(.01f,Length(ab)))+V{.01f,0,0};
        }
        if(p.way==P::Stand&&Dot(away,away)>.01f&&d.calm>=20){to=away;want=gait.walkSpeed*.9f;}
        else if(p.way==P::Stand){
            if(d.calm<20&&p.landing<=0&&(p.wait-=dt)<=0)Scare(p,p.foot-p.look);
            else if(!d.lord&&!asked&&!p.task&&d.calm>=20&&d.hour>=p.next)Habit(p);
        }
        if(p.way==P::Walk||p.way==P::Flee){
            if(p.wait>0&&p.way==P::Flee){p.wait-=dt;continue;}
            if(asked&&p.way==P::Walk){p.speed+=(0-p.speed)*Blend(dt,9.f);if(p.speed<.03f)p.speed=0;continue;}
            bool there=false,lost=p.goal>=s.steps.size();
            // In steps that no wall fits between.
            const float pace=p.way==P::Flee?gait.runSpeed*(.94f+.16f*Dice(p.who,40)):gait.walkSpeed*(.92f+.22f*Dice(p.who,40))*(p.load<Days::goods?.86f:1.f)*legs;
            want=std::min(pace,legs>2?gait.runSpeed:9.f);
            float left=(legs>2?pace:std::min(pace,p.speed+4.f*dt))*dt,walked=0;
            V last=p.look;
            for(U n=0;n<16&&left>1e-4f&&!there&&!lost;++n){
                const U c=s.At(p.foot.x,p.foot.z);
                const auto& f=s.steps[p.goal];
                const V own{p.spot.x-p.foot.x,0,p.spot.z-p.foot.z};
                if(p.aimed){to=own;there=Length(own)<.16f;}
                else if(!p.trail.empty()){
                    // A way of his own, two squares ahead; the last of it straight to the spot.
                    while(p.stride<p.trail.size()&&Length(V{s.Middle(p.trail[p.stride]).x-p.foot.x,0,s.Middle(p.trail[p.stride]).z-p.foot.z})<.8f)++p.stride;
                    if(p.stride>=p.trail.size()){p.aimed=true;p.trail.clear();continue;}
                    const V m=s.Middle(p.trail[p.stride]),k=s.Middle(p.trail[std::min<size_t>(p.stride+1,p.trail.size()-1)]);
                    to=(m+k)*.5f-p.foot;
                    const U mid=s.At(p.foot.x+.5f*to.x,p.foot.z+.5f*to.z);
                    if(mid==~0u||!s.open[mid])to=m-p.foot;
                }
                else if(c==~0u||f[c]==65535){
                    // Off the known ground: to the nearest square of it.
                    const U j=Beside(s,p.foot,f);
                    if(j==~0u)lost=true;else to=s.Middle(j)-p.foot;
                }else if(f[c]<=(p.indoors||p.way==P::Flee?4u:24u)){
                    if(p.indoors||p.way==P::Flee)there=true;
                    else{
                        // A place of one's own about the goal, not on somebody's feet; or the one that he came for.
                        if(p.marked){p.aimed=true;continue;}
                        const V g=s.goal[p.goal];
                        p.spot=p.foot;p.aimed=true;
                        const bool post=p.at<d.posts.size()&&!p.task;
                        const float wide=post?d.posts[p.at].wide:p.goal==d.boardGoal&&d.lord?4.2f:p.goal?2.6f:d.lord?8.5f:4.6f;
                        for(U k=0;k<9;++k){
                            const float q=6.2832f*Dice(p.who*31u+k,U(d.hour*9)),r=wide*(.35f+.65f*Dice(p.who*17u+k,U(d.hour*7)));
                            const V at{g.x+r*std::cos(q),0,g.z+r*std::sin(q)};
                            const U j=s.At(at.x,at.z);
                            if(j==~0u||!s.open[j]||f[j]>50)continue;
                            bool taken=false;
                            d.Near(at,.8f,[&](U o,float){taken|=o!=p.who;});
                            // Nor where somebody else is about to stand.
                            if(post&&d.lord)for(const auto& o:d.people)taken|=o.who!=p.who&&o.at==p.at&&o.aimed&&Length(V{o.spot.x-at.x,0,o.spot.z-at.z})<.8f;
                            if(taken)continue;
                            p.spot=at;break;
                        }
                        continue;
                    }
                }else{
                    // Down the table, two squares ahead where that is straight.
                    const auto down=[&](U i){
                        U b_=i;
                        for(int b=-1;b<=1;++b)for(int a=-1;a<=1;++a){
                            const int X=int(i%s.n)+a,Z=int(i/s.n)+b;
                            if(X<0||Z<0||X>=int(s.n)||Z>=int(s.n))continue;
                            const U j=U(X)+s.n*U(Z);
                            if(f[j]<f[b_]&&(!(a&&b)||(s.open[U(X)+s.n*(i/s.n)]&&s.open[i%s.n+s.n*U(Z)])))b_=j;
                        }
                        return b_;
                    };
                    const U one=down(c),two=down(one);
                    const V m=s.Middle(one),k=s.Middle(two);
                    to=(m+k)*.5f-p.foot;
                    const U mid=s.At(p.foot.x+.5f*to.x,p.foot.z+.5f*to.z);
                    if(mid==~0u||!s.open[mid])to=m-p.foot;
                }
                if(there||lost)break;
                to.y=0;
                const float far_=Length(to);
                if(far_<1e-4f){there=p.aimed;break;}
                const float go=std::min({left,far_,.6f});
                const V step=to*(go/far_);
                const U in=s.At(p.foot.x+step.x,p.foot.z+step.z);
                if(p.aimed&&in!=~0u&&in!=c&&!s.open[in]&&c!=~0u&&s.open[c]){there=true;break;}
                p.foot=p.foot+step;left-=go;walked+=go;last=to*(1/far_);
                const U now=s.At(p.foot.x,p.foot.z);
                if(now!=~0u&&s.open[now]&&legs>2)p.foot.y=s.y[now];
            }
            if(lost){
                // Thrown onto a roof: after a while they are in by a window.
                if(p.task)for(auto& e:d.sent)if(e.id==p.task){e.state=0;e.due=d.hour+1;}
                Drop(p);p.task=0;p.way=P::Inside;p.goal=p.home;p.foot=s.goal[p.home];p.next=d.hour+.6;p.speed=0;continue;
            }
            p.speed+=(want-p.speed)*Blend(dt*legs,4.f);
            p.look=Unit(p.look+(last-p.look)*Blend(dt*std::min(legs,4.f),p.way==P::Flee?12.f:7.f)+V{last.z*.0005f,0,-last.x*.0005f});
            const float run=Ramp(gait.walkSpeed*1.08f,gait.runSpeed*.88f,p.speed);
            p.gait=std::fmod(p.gait+std::min(walked/std::max(.2f,gait.walk+(gait.run-gait.walk)*run),.09f),1.f);
            if(there){
                p.speed=legs>2?0.f:p.speed;p.aimed=false;
                if(p.way==P::Flee){p.way=P::Inside;p.next=d.hour+.35+.5*Dice(p.who,U(clock));}
                else{p.way=p.indoors?P::Inside:P::Stand;if(p.way==P::Stand)Arrive(p);}
            }
        }else{
            p.speed+=(want-p.speed)*Blend(dt,want>p.speed?4.f:9.f);
            if(p.speed<.03f)p.speed=0;
            if(p.speed>0&&want>0){
                const V step=to*(p.speed*dt);
                const U in=s.At(p.foot.x+step.x,p.foot.z+step.z);
                if(in!=~0u&&s.open[in])p.foot=p.foot+step;
                p.gait=std::fmod(p.gait+p.speed*dt/std::max(.2f,gait.walk),1.f);
                p.look=Unit(p.look+(to-p.look)*Blend(dt,7.f));
            }
        }
        // Elbows.
        if(legs<2&&p.speed>0){
            V push{};
            d.Near(p.foot,.62f,[&](U o,float r){if(o!=p.who&&!d.people[o].physical&&r>.001f)push=push+V{p.foot.x-d.people[o].foot.x,0,p.foot.z-d.people[o].foot.z}*((.62f-r)*Blend(dt,8.f)/r);});
            const U in=s.At(p.foot.x+push.x,p.foot.z+push.z);
            if(in!=~0u&&s.open[in]){p.foot.x+=push.x;p.foot.z+=push.z;}
        }
        const U c=s.At(p.foot.x,p.foot.z);
        if(c!=~0u&&s.open[c]&&p.speed>0){
            const V m=s.Middle(c);
            const float ground=matter.land.Sample(p.foot.x,p.foot.z)+std::max(0.f,m.y-matter.land.Sample(m.x,m.z));
            p.foot.y+=(ground-p.foot.y)*Blend(dt,14.f);
        }
    }
    if(d.lord)Days_(hours);
    for(auto& p:d.people)Busy(p,dt,legs);
    Kindle(dt);
}
// What the renderer sees of them. Who stands looks at what it came for, at whoever speaks
// near by, or at the next neighbour.
void Play::Muster(float dt){
    auto& d=days;
    if(d.crowd.size()!=Battle::Troops)return;
    using P=Days::Person;
    const U who=d.lines.empty()?~0u:d.lines.back().who;
    for(auto& p:d.people){
        auto& r=d.crowd[p.who];
        bool seen=p.Out();
        if(seen&&hud.mortal){
            // Whoever stands between the lens and the traveller is not shown.
            const V to=foot+Up*1.4f-eye,at=p.foot+Up*1.2f-eye;
            const float t=std::clamp(Dot(at,to)/std::max(.01f,Dot(to,to)),0.f,1.f);
            const V off=at-to*t;
            seen=t>.84f||off.x*off.x+off.z*off.z>.55f;
        }
        if(!seen){r.hp=0;r.deadTime=-1;r.airborne=false;continue;}
        const bool asked=d.chat.open&&d.chat.who==p.who;
        if((asked&&p.speed<.4f)||(p.way==P::Stand&&p.speed<=0&&!p.physical)){
            V at=p.toward;bool turn=p.faces;
            if(asked){at=foot;turn=true;}
            else if(who!=~0u&&who!=p.who&&Length(d.people[who].foot-p.foot)<9&&!p.task){at=d.people[who].foot;turn=true;}
            else if(!turn){
                float near_=4.5f;
                d.Near(p.foot,4.5f,[&](U o,float q){if(o!=p.who&&!d.people[o].physical&&q<near_){near_=q;at=d.people[o].foot;turn=true;}});
                if(d.lord&&p.goal==d.boardGoal){at=d.board;turn=true;}
            }
            if(turn){
                const V want=Unit(V{at.x-p.foot.x,0,at.z-p.foot.z}+V{.0001f,0,0});
                p.look=Unit(p.look+(want-p.look)*Blend(dt,asked?6.f:3.f)+V{want.z*.0005f,0,-want.x*.0005f});
            }
        }
        r.foot={p.foot.x,p.foot.y,p.foot.z};r.facing={p.look.x,p.look.z};
        r.hp=r.maxHp=1;r.deadTime=0;
        r.airborne=p.physical;r.airVelocity={p.air.x,p.air.y,p.air.z};r.airTime=p.flight;r.landingTime=p.landing;
        r.speed=p.speed;r.gait=p.gait;
        r.work=asked||p.physical||p.way==P::Flee?0u:p.move;r.workTime=p.moved;
    }
}
