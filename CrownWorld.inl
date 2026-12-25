// AI_NAV_CROWN_WORLD: see CrownDays.h and WorldWill.h. Included in CrownDays.inl.
// Time goes on by itself, and faster while N is held: the same rules then only take longer
// steps. Whatever is done, and whatever the lord writes on the board, goes into the
// chronicle; the will reads it and says how people take it. What follows is made of a few
// plain things that know nothing of the reason: to go and look, to tell, to work, to keep
// watch, to hide, to come to the lord; the days of a whole village; coins; blocks to build.
// The sun rises in the east at six; at the first hour it is where the city was always lit from.
Days::Heaven Play::Heaven() const {
    Days::Heaven s;
    constexpr float deg=.01745329f;
    const float h=OfDay(std::floor(days.hour*150)/150);
    const auto path=[&](float t,V& dir){
        const float high=45.4f*std::sin((t-6)*15*deg),round=(-90-15*(t-12))*deg,e=std::max(high,9.f)*deg;
        dir={std::cos(e)*std::cos(round),std::sin(e),std::cos(e)*std::sin(round)};
        return high;
    };
    const float high=path(h,s.light);
    s.turn=-15*(h-Days::start)*deg;
    s.night=.985f*(1-Ramp(-7,7,high));
    s.dusk=std::exp(-(high-2)*(high-2)/38.f);
    s.shadow=.89f*Ramp(0,5,std::abs(high));
    if(high<0){path(h<12?h+12:h-12,s.light);s.turn=-15*((h<12?h+12:h-12)-Days::start)*deg;s.shadow*=.75f;}
    if(std::abs(days.hour-Days::start)<.02)s.light={-.81f,.375f,-.45f};
    return s;
}
std::string Play::Clock() const {
    const float h=OfDay(days.hour);
    const U day=U(days.hour/24)+1;
    return Say(Tongue(tongue,"第 %u 天  %02u:%02u","Day %u  %02u:%02u","%u日目  %02u:%02u"),day,U(h),U(h*60)%60u);
}
// Whatever does something calls this, in whatever part of the game it is.
void Play::Witness(U kind,std::string what,V at,float weight,float reach,bool player,float sight){
    if(!Crown::TestBuild()||hud.lab.station)return;
    auto& d=days;
    World::Event e;
    e.hour=d.hour;e.kind=kind;e.at[0]=at.x;e.at[1]=at.y;e.at[2]=at.z;e.weight=weight;e.player=player;
    if(!d.lord)e.place=Quarter(at,tongue);
    if(player)d.since=0;
    // Those who were there know it from their own eyes; those who live near have heard it.
    if(sight>0)for(auto& p:d.people){
        const float r=Length(p.foot-at);
        if(p.Out()&&r<sight)Learn(p,std::string(Tongue(tongue,"亲眼看见：","saw it: ","自分の目で見た："))+what);
        else if(r<2.4f*sight&&weight>=3)Learn(p,Tongue(tongue,"听见外面一声巨响","heard a great noise outside","外で大きな音がするのを聞いた"));
    }
    e.what=std::move(what);
    d.chronicle.Note(std::move(e),reach);
}
void Play::Learn(Days::Person& p,std::string line){
    auto& k=days.knows[p.who];
    if(std::find(k.begin(),k.end(),line)!=k.end())return;
    if(k.size()>=9)k.erase(k.begin());
    k.push_back(std::move(line));
}
// Somebody has read notice `id`, or was told of it: from now on it is part of that one's days.
void Play::Heed(Days::Person& p,U id,U from){
    auto& d=days;
    if(id<=p.notice||id>d.notices.size())return;
    const auto& n=d.notices[id-1];
    const U g=tongue;
    for(U k=p.notice+1;k<=id;++k)Learn(p,from<Days::souls?Say(Tongue(g,"听%s说，领主在告示板上写了：“%s”","%s says that the lord wrote on the board: \"%s\"","%sから聞いた。領主が掲示板に書いたこと：「%s」"),Called(from,g).c_str(),d.notices[k-1].text.c_str()):
        Say(Tongue(g,"亲眼读到，领主在告示板上写了：“%s”","read it: the lord wrote on the board: \"%s\"","自分で読んだ。領主が掲示板に書いたこと：「%s」"),d.notices[k-1].text.c_str()));
    p.notice=id;
    if(n.thought&&d.lifeOf==id){
        // Not all of them feel alike.
        p.mood=Dice(p.who*3u+id,5)<.72f?d.will.mood:Dice(p.who+id,8)<.5f?U(World::Curious):U(World::Unmoved);p.felt=d.hour;
        if(d.life&&!p.task)p.next=std::min(p.next,d.hour+.15*Dice(p.who,id));
    }
    if(n.each&&(n.whom==~0u||n.whom==p.who))Owe(p,id);
}
// Coins change hands at the board: whoever has some to fetch or to bring goes there.
void Play::Owe(Days::Person& p,U id){
    auto& d=days;
    p.due=id;
    if(!p.Out()||p.way!=Days::Person::Stand||Length(p.foot-d.board)>8){if(!p.task&&d.notices[id-1].each>0)p.next=std::min(p.next,d.hour+1.6*Dice(p.who,id));return;}
    Settle(p,id);
}
// Somebody has come to where it was going.
void Play::Arrive(Days::Person& p){
    auto& d=days;
    if(!d.lord||p.goal!=d.boardGoal)return;
    Heed(p,U(d.notices.size()),~0u);
    if(p.due)Settle(p,p.due);
}
// Coins go from hand to hand: out of the treasury and into a pocket, or back.
void Play::Settle(Days::Person& p,U id){
    auto& d=days;
    auto& n=d.notices[id-1];
    const U g=tongue;
    p.due=0;
    if(!n.each||n.over)return;
    p.day=int(d.hour/24);
    if(n.each>0){
        // As many as the treasury can pay get theirs, first come, first served.
        if(d.treasury<n.each){++n.short_;p.mood=World::Angry;p.felt=d.hour;Learn(p,Say(Tongue(g,"说好每人%d块，轮到我的时候金库已经空了，一块也没拿到","%d coins each were promised; when it was my turn the treasury was empty","一人%d枚のはずが、自分の番には金庫が空で一枚ももらえなかった"),n.each));return;}
        d.treasury-=n.each;p.purse+=n.each;++n.paid;
        Learn(p,Say(Tongue(g,"从领主那里领到了%d块钱，现在兜里有%d块","got %d coins from the lord and have %d now","領主から%d枚もらい、今は%d枚持っている"),n.each,p.purse));
        d.prosperity=std::min(100.f,d.prosperity+12.f*std::min(1.f,n.each/20.f)/float(d.folk));
    }else{
        const int due=-n.each,gave=std::min(due,p.purse);
        p.purse-=gave;d.treasury+=gave;
        if(gave<due){++n.short_;p.mood=World::Afraid;p.felt=d.hour;Learn(p,Say(Tongue(g,"该交%d块钱，兜里只剩%d块，交不齐","owed %d coins but had only %d","%d枚払うはずが、%d枚しか無かった"),due,gave));}
        else{++n.paid;Learn(p,Say(Tongue(g,"交了%d块钱给领主，现在兜里还剩%d块","paid %d coins to the lord and have %d left","領主に%d枚払い、残りは%d枚"),due,p.purse));}
        d.prosperity=std::max(0.f,d.prosperity-14.f*std::min(1.f,due/20.f)/float(d.folk));
    }
    // What came of it is known once all of them have been there.
    if(n.whom!=~0u){if(!n.daily)n.over=n.closed=true;return;}
    if(!n.closed&&n.paid+n.short_>=int(d.folk)*9/10){
        n.closed=true;if(!n.daily)n.over=n.paid+n.short_>=int(d.folk);
        if(n.short_)Witness(9000+n.id,n.each>0?Say(Tongue(g,"领主说要给每人%d块，金库不够，只有%d个人领到，%d个人白跑一趟","the lord promised %d coins each; the treasury paid %d people and %d went away with nothing","領主は一人%d枚と言ったが金庫が足りず、もらえたのは%d人、%d人は無駄足だった"),n.each,n.paid,n.short_):
            Say(Tongue(g,"领主要每人交%d块，%d个人交了，%d个人交不出来","the lord asked %d coins of everyone; %d paid, %d could not","領主は一人%d枚の税を求め、%d人が払い、%d人は払えなかった"),-n.each,n.paid,n.short_),d.board,2.4f,0,true,0);
    }
}
// The lord pins up what he has written.
void Play::Post(std::string text){
    auto& d=days;
    Days::Notice n;
    n.id=U(d.notices.size())+1;n.hour=d.hour;n.text=text;
    std::printf("[Notice] %s | %s\n",Clock().c_str(),text.c_str());
    d.notices.push_back(n);
    Witness(8192+n.id,Say(Tongue(tongue,"领主在告示板上写了：“%s”","the lord wrote on the notice board: \"%s\"","領主が掲示板に書いた：「%s」"),text.c_str()),d.board,3,0,true,0);
    // Whoever is close by and has nothing in hand looks up. The others come past it some time
    // in their day (Habit), or are told by somebody (Busy).
    for(auto& p:d.people)if(p.Out()&&!p.task&&!p.physical&&p.load>=Days::goods&&!p.chore.work&&Length(p.foot-d.board)<16&&Dice(p.who,n.id)<.7f){Drop(p);Days::Step s;s.goal=d.boardGoal;s.hours=.1f;p.steps.push_back(s);SetOut(p);}
}
U Play::Goal(V at){
    auto& s=days.streets;
    for(U i=0;i<s.goal.size();++i)if(Length(s.goal[i]-at)<1.6f)return i;
    s.goal.push_back(at);s.steps.push_back(Steps(at));s.stale.push_back(0);
    return U(s.goal.size()-1);
}
// People live where there are houses, and the first time that the traveller comes near some.
void Play::Inhabit(){
    auto& d=days;
    const Plan& a=*d.first;
    std::unordered_map<U,Box> homes;
    U near_=~0u;float best=130;
    for(const auto& s:a.sites)if(s.use==Use::House){
        const float r=Length(V{s.centre.x-foot.x,0,s.centre.z-foot.z});
        if(r<best){best=r;near_=U(&s-a.sites.data());}
    }
    if(near_==~0u)return;
    const V middle=a.sites[near_].centre;
    const auto began=std::chrono::steady_clock::now();
    // A square: open ground among them.
    V square{};
    if(d.lord)square=d.board-V{0,0,3.4f};
    else{
        float top=-1e9f;
        for(int ring=0;ring<10;++ring)for(int k=0;k<28;++k){
            const float r=6.f+3.4f*ring,x=middle.x+r*std::cos(k*.2244f),z=middle.z+r*std::sin(k*.2244f);
            float y,ground;
            if(!Floor(x,z,y))continue;
            U room=0;
            for(int j=0;j<16;++j)room+=Floor(x+(j%2?9.f:4.5f)*std::cos(j*.3927f),z+(j%2?9.f:4.5f)*std::sin(j*.3927f),ground)&&std::abs(ground-y)<2.2f;
            if(room-.12f*ring>top){top=room-.12f*ring;square={x,y,z};}
        }
        if(top<4)return;
    }
    d.stand=square;d.people.clear();d.lamps.clear();d.houses.clear();
    d.streets.goal={square};d.streets.n=d.lord?160:88;d.streets.stale.clear();
    Survey(square);
    for(const auto& m:a.masses){
        const auto& s=a.sites[m.site];
        if(s.use!=Use::House||std::max(std::abs(s.centre.x-square.x),std::abs(s.centre.z-square.z))>52)continue;
        auto it=homes.try_emplace(m.site,m.shape).first;
        it->second.lo=Fracture::Min(it->second.lo,m.shape.lo);it->second.hi=Fracture::Max(it->second.hi,m.shape.hi);
    }
    std::vector<std::pair<float,U>> order;
    for(const auto& [site,b]:homes)order.push_back({Length(V{(b.lo.x+b.hi.x)*.5f-square.x,0,(b.lo.z+b.hi.z)*.5f-square.z}),site});
    std::sort(order.begin(),order.end());
    auto& s=d.streets;
    std::vector<std::pair<U,U>> doors;          // goal, site
    for(const auto& [far_,site]:order){
        const Box& b=homes[site];
        U door=~0u;
        for(U i=0;i<s.open.size();++i)if(s.open[i]&&s.steps[0][i]<65535){
            const V m=s.Middle(i);
            if(m.x<b.lo.x-1.9f||m.x>b.hi.x+1.9f||m.z<b.lo.z-1.9f||m.z>b.hi.z+1.9f)continue;
            if(door==~0u||s.steps[0][i]<s.steps[0][door])door=i;
        }
        if(door!=~0u&&doors.size()<16){
            doors.push_back({Goal(s.Middle(door)),site});d.houses[doors.back().first]=b;
            if(d.lord){Days::Lamp l;const V m=s.Middle(door);l.home=doors.back().first;l.p=m+Unit(V{(b.lo.x+b.hi.x)*.5f-m.x,0,(b.lo.z+b.hi.z)*.5f-m.z})*.35f+Up*1.75f;l.top={b.lo.x+.72f*(b.hi.x-b.lo.x),b.hi.y-.25f,(b.lo.z+b.hi.z)*.5f};l.tint={1.f,.52f,.19f};d.lamps.push_back(l);}
        }
    }
    if(doors.empty())return;
    s.doors=U(s.goal.size());
    if(d.lord){
        V at;
        d.boardGoal=Goal(Reachable(d.board-V{0,0,1.9f},3,at)?at:square);
        d.fields.clear();d.watch.clear();
        for(const V f:{V{-45,0,12},V{-45,0,-12},V{45,0,14},V{45,0,-10}})if(Reachable(f,9,at))d.fields.push_back(Goal(at));
        for(const V f:{V{-9,0,-58},V{11,0,-58},V{-34,0,58},V{34,0,58}})if(Reachable(f,9,at))d.watch.push_back(Goal(at));
    }
    d.owner.clear();
    for(U who=0;who<d.folk;++who){
        Days::Person p;
        const auto& [goal,site]=doors[who<Days::named?who%doors.size():who%doors.size()];
        p.who=who;p.home=goal;p.goal=goal;p.foot=p.spot=s.goal[goal];p.look={0,0,1};p.way=Days::Person::Inside;p.next=d.hour+.35f*Dice(who,3);
        if(d.lord&&who%5u<2){p.way=Days::Person::Stand;p.foot=square+V{17*Dice(who,11)-8.5f,0,5*Dice(who,12)-3.f};p.foot.y=matter.land.Sample(p.foot.x,p.foot.z);p.goal=0;p.look=Unit(V{Dice(who,13)-.5f,0,Dice(who,14)-.5f});}      // it is morning
        p.purse=14+int(40*Dice(who,9));
        d.owner.try_emplace(site,who);
        d.people.push_back(p);
    }
    if(d.lord)Settle();
    d.crowd.assign(Battle::Troops,{});
    for(auto& r:d.crowd)r.deadTime=-1;
    if(d.lord)Resume();
    std::printf("[World] %zu people in %zu homes about %.0f,%.0f,%.0f, %.1f ms\n",d.people.size(),doors.size(),square.x,square.y,square.z,
        std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-began).count());
}
// What there is to be seen and handled: measured, never told by the model.
void Play::Measure(){
    auto& d=days;
    const U g=tongue;
    Reckon();
    Survey(d.stand,d.lord?140:75);
    d.things.clear();
    const auto put=[&](U kind,U site,std::string name,std::string state,V at,float reach){
        V stand;
        if(!Reachable(at,reach,stand))return;
        d.things.push_back({kind,site,Goal(stand),at,kind==1?.5f*reach:reach,std::move(name),std::move(state)});
    };
    for(size_t i=0;i<d.harms.size()&&d.things.size()<6;++i){
        const auto& h=d.harms[i];
        const float open=h.lost-Laid(h.site);
        std::string state=h.fallen?Tongue(g,"整座塌了","collapsed","全体が崩れた"):open>.4f?
            Say(Tongue(g,"缺了一大块，口子宽约%.0f米","a great piece is gone, about %.0f metres wide","大きく欠け、幅はおよそ%.0fメートル"),std::max(1.f,std::max(h.gap.Span().x,h.gap.Span().z))):Tongue(g,"口子补好了","mended","穴はふさがった");
        if(h.burnt)state+=Tongue(g,"，有烧焦的痕迹",", charred","、焦げ跡がある");
        if(open>.4f)state+=Laid(h.site)+h.mended>.4f?Tongue(g,"，修到一半",", half mended","、修理の途中"):Tongue(g,"，没人修过",", untouched","、手つかず");
        else if(h.boards>.4f||Boards(h.site))state+=Tongue(g,"，用的是木板，还没换成石头",", with boards, not yet stone","、板のまま、石ではない");
        put(0,h.site,h.name,state,h.heart,26);
        if(h.recent>.4f){
            // The nearest thing that was done is what did it.
            World::Event* by=nullptr;float r=60;
            for(auto& e:d.chronicle.all)if(e.player&&!e.told){const float q=Length(V{e.at[0],e.at[1],e.at[2]}-h.heart);if(q<r){r=q;by=&e;}}
            if(by){by->weight=std::min(10.f,by->weight+2.5f);by->found.push_back(h.name+Tongue(g,"：",": ","：")+state);}
            d.before[h.site]=h.lost;
        }
    }
    U holes=0;
    for(const auto& p:d.pits)if(holes<3&&Length(p.at-d.stand)<60){
        ++holes;
        put(1,~0u,std::string(Tongue(g,"地上的坑","the hole in the ground ","地面の穴"))+std::to_string(holes),
            Say(Tongue(g,"宽约%.0f米，深约%.0f米","about %.0f metres wide, %.0f deep","幅およそ%.0fメートル、深さおよそ%.0fメートル"),p.across,p.deep),p.at,p.across+12);
    }
    if(d.lord)put(2,~0u,Tongue(g,"告示板","the notice board","掲示板"),"",d.board-V{0,0,1.8f},4);
    for(const auto& [name,at]:Places())put(2,~0u,name,"",at,30);
    put(2,~0u,Tongue(g,"广场","the square","広場"),"",d.stand,4);
    for(auto& t:d.things)std::printf("[World] %s: %s\n",t.name.c_str(),t.state.c_str());
}
float Play::Laid(U site) const {float v=0;for(const auto& p:days.put)if(p.site==site&&p.state&&!p.over)v+=Bulk(p.b.Span());return v;}
bool Play::Boards(U site) const {
    for(const auto& p:days.put)if(p.site==site&&p.state==2)return true;
    for(const auto& [home,w]:days.worn)if(days.first->masses[home].site==site)for(auto c:w.cell)if(c==2)return true;
    return false;
}
// One cell after the other, from the ground up. Stone comes also into the place of boards.
float Play::Labour(U site,U state,float m3){
    auto& d=days;
    const Plan& a=*d.first;
    auto& w=d.works[site*4u+state];
    if(w.state!=state||w.of!=d.measured){
        w={};w.state=state;w.of=d.measured;
        std::unordered_set<std::uint64_t> laid;
        for(const auto& p:d.put)if(p.site==site&&(p.state==state||p.state==3))laid.insert(std::uint64_t(p.home)<<32|p.cell);
        for(const auto& [home,o]:d.worn){
            if(a.masses[home].site!=site)continue;
            const Box& b=a.masses[home].shape;const V s=b.Span();
            for(size_t i=0;i<o.cell.size();++i){
                if(o.cell[i]&&!(state==3&&o.cell[i]==2))continue;
                if(laid.count(std::uint64_t(home)<<32|i))continue;
                const V c{s.x/o.nx,s.y/o.ny,s.z/o.nz},lo=b.lo+V{c.x*(i%o.nx),c.y*(i/o.nx/o.nz),c.z*(i/o.nx%o.nz)};
                w.gaps.push_back({home,U(i),{lo,lo+c},o.cell[i]==2});
            }
        }
        std::sort(w.gaps.begin(),w.gaps.end(),[](const auto& x,const auto& y){
            const int m=int(x.b.lo.y/1.3f),n=int(y.b.lo.y/1.3f);return m!=n?m<n:x.b.lo.x+x.b.lo.z<y.b.lo.x+y.b.lo.z;});
    }
    if(w.gaps.empty())return -2.f;
    w.part+=m3;
    float done=0;
    while(w.next<w.gaps.size()){
        const auto& q=w.gaps[w.next];const float v=Bulk(q.b.Span());
        if(w.part<v)break;
        ++w.next;
        const auto& m=a.masses[q.home];
        const auto had=std::find_if(d.put.begin(),d.put.end(),[&](const auto& p){return p.home==q.home&&p.cell==q.cell&&p.state;});
        if(had!=d.put.end()&&had->state>=state)continue;
        w.part-=v;done+=v;
        Days::Put p{site,q.home,q.cell,state,q.b,m.material.rgb,.9f,q.over||had!=d.put.end()};
        if(state==3){p.rgb=m.material.rgb*.15f+V{.86f,.82f,.72f}*.85f;if(had!=d.put.end())*had=p;else d.put.push_back(p);}
        else d.put.push_back(p);
    }
    return w.next<w.gaps.size()?done:-1.f;
}
void Play::ShowWorks(RenderScene& scene) const {
    const auto draw=[&](V c,V s,V rgb,float rough){
        PrimitiveRenderDesc desc{};
        desc.kind=PrimitiveMeshKind::Cube;desc.baseColor={rgb.x,rgb.y,rgb.z,1};desc.roughness=rough;
        DirectX::XMFLOAT4X4 world;
        DirectX::XMStoreFloat4x4(&world,DirectX::XMMatrixScaling(s.x,s.y,s.z)*DirectX::XMMatrixTranslation(c.x,c.y,c.z));
        scene.SubmitPrimitiveMesh(world,desc,"CrownWork");
    };
    const auto lay=[&](const Days::Put& p){
        const V s=p.b.Span(),c=(p.b.lo+p.b.hi)*.5f;
        const float more=p.over?.03f:0.f;
        if(p.state!=2){draw(c,s+V{more,more,more},p.rgb,p.rough);return;}
        const U n=std::max(1u,U(s.y/.42f+.5f));
        for(U k=0;k<n;++k){
            const float shade=.62f+.62f*float(Fracture::Hash(p.home*7u+U((p.b.lo.y+s.y*k/n)*8)*2654435761u)&255u)/255.f;
            draw({c.x,p.b.lo.y+s.y*(k+.5f)/n,c.z},{s.x,s.y/n-.012f,s.z},V{.37f,.215f,.100f}*shade,.88f);
        }
    };
    for(const auto& p:days.put)lay(p);
    const auto site=[&](const Days::Job& j){
        for(size_t k=0;k<j.next&&k<j.cells.size();++k)lay(j.cells[k]);
        if(j.next>=j.cells.size())return;
        // Staked out, with a line from peg to peg.
        const V r=j.half.x>0?j.half+V{.5f,0,.5f}:Room(j.block);
        for(int k=0;k<4;++k){
            const float a=k==1||k==2?1.f:-1.f,b=k>1?1.f:-1.f;
            V peg=j.at+V{a*r.x,0,b*r.z};peg.y=matter.land.Sample(peg.x,peg.z)+.32f;
            draw(peg,{.09f,.80f,.09f},{.40f,.27f,.14f},.9f);
            const bool x=k%2==0;
            draw(j.at+V{x?0.f:a*r.x,.52f,x?b*r.z:0.f},x?V{2*r.x,.025f,.025f}:V{.025f,.025f,2*r.z},{.78f,.70f,.50f},.95f);
        }
    };
    for(const auto& j:days.jobs)if(!j.real||j.fresh)site(j);
    if(days.sheet.stage>=Days::Sheet::Raising)site(days.sheet.work);
    ShowWares(scene);
    // What the lord has pinned up, the newest in front.
    if(days.lord)for(size_t k=0;k<std::min<size_t>(days.notices.size(),4);++k)
        draw(days.board+V{-1.05f+.70f*float(k)+.03f*std::sin(k*5.f),1.60f+.05f*std::cos(k*7.f),-.10f-.004f*k},{.58f,.74f,.012f},V{.95f,.89f,.72f},.95f);
}
// What the village is made of when it grows: cells from the ground up.
namespace {
constexpr const char* blocks[][2][3]={
    {{"木屋","cabin","木の家"},{"住两口人，盖好就有新人搬来，多两双手","two live in one; when it stands, two newcomers bring their hands","二人が住む。建つと新しい人が二人越してきて人手が増える"}},
    {{"农田","field","畑"},{"种粮食","grows food","食べ物を育てる"}},
    {{"栅栏","palisade","柵"},{"围住一段边界，挡野兽和敌人","closes a stretch of the edge","村の境を囲って、獣や敵を防ぐ"}},
    {{"瞭望台","lookout","見張り台"},{"看远处，早发现敌人","sees far, warns early","遠くを見て早く気づく"}},
    {{"矿坑","mine","鉱山"},{"在有矿的坡上挖石头和矿","digs stone and ore out of a slope","斜面から石と鉱石を掘る"}},
    {{"炼铁炉","furnace","製鉄炉"},{"把矿石炼成铁，要矿石和木炭","makes iron of ore, needs charcoal","鉱石を鉄にする。木炭が要る"}},
    {{"铁匠铺","smithy","鍛冶屋"},{"把铁打成工具和武器","makes tools and arms of iron","鉄を道具や武器にする"}},
    {{"木炭窑","charcoal kiln","炭焼き窯"},{"把木头烧成木炭","burns wood to charcoal","木を炭にする"}},
    {{"仓库","store","倉庫"},{"存粮食和货","keeps food and goods","食べ物と荷をしまう"}},
    {{"摊位","stall","露店"},{"摆着卖东西","sells things","物を売る"}},
    {{"酒馆","tavern","酒場"},{"吃饭喝酒，能住外人","food, drink and beds for strangers","食事と酒、よそ者も泊まれる"}},
    {{"马厩","stable","馬小屋"},{"歇马和车","rests horses and carts","馬と荷車を休ませる"}},
    {{"神龛","shrine","祠"},{"拜神，纪念死去的人","for prayer and for the dead","祈り、亡くなった人をしのぶ"}},
    {{"石碑","stone stele","石碑"},{"刻字留念","words cut in stone to be remembered","字を刻んで残す"}},
    {{"篝火台","fire bowl","かがり火"},{"晚上照亮、聚在一起","light and company at night","夜を照らし、人が集まる"}},
    {{"屋子","house","家"},{"领主自己画的","as the lord has drawn it","領主が描いたもの"}}};
constexpr U Blocks=U(std::size(blocks));
// Colour and substance: -3 is wood (it burns), 1 stone, 0 neither.
struct Tone { V rgb; float skin=-3,weight=.55f; Tone operator*(float f) const {return {rgb*f,skin,weight};} };
struct Mason {
    Days::Job& job;V at;U key;
    // A solid in cells of about `cell` metres.
    void Solid(V lo,V hi,Tone tone,float cell=.8f,float rough=.9f,bool trim=false) const {
        const V rgb=tone.rgb;
        job.parts.push_back({{at+lo,at+hi},rgb*(.88f+.24f*Dice(key*61u+U(job.parts.size()),5)),rough,tone.skin,tone.weight,trim});
        const V s=hi-lo;const int nx=std::max(1,int(s.x/cell+.5f)),ny=std::max(1,int(s.y/cell+.5f)),nz=std::max(1,int(s.z/cell+.5f));
        for(int y=0;y<ny;++y)for(int z=0;z<nz;++z)for(int x=0;x<nx;++x){
            const V a{lo.x+s.x*x/nx,lo.y+s.y*y/ny,lo.z+s.z*z/nz},b{lo.x+s.x*(x+1)/nx,lo.y+s.y*(y+1)/ny,lo.z+s.z*(z+1)/nz};
            const float shade=.82f+.36f*Dice(key*61u+U(x)+13u*U(y)+71u*U(z),3);
            job.cells.push_back({~0u,0,0,1,{at+a,at+b},rgb*shade,rough,false});
        }
    }
    void Walls(float x,float z,float lo,float hi,Tone rgb,float thick=.22f) const {     // an opening to the south
        Solid({-x,lo,z-thick},{x,hi,z},rgb,1.f);Solid({-x,lo,-z},{-x+thick,hi,z-thick},rgb,1.f);Solid({x-thick,lo,-z},{x,hi,z-thick},rgb,1.f);
        Solid({-x+thick,lo,-z},{-.75f,hi,-z+thick},rgb,1.f);Solid({.75f,lo,-z},{x-thick,hi,-z+thick},rgb,1.f);Solid({-.75f,std::min(hi,lo+2.2f),-z},{.75f,hi,-z+thick},rgb,1.f);
    }
    void Roof(float x,float z,float y,Tone rgb,int steps=4,float rise=.42f) const {
        for(int k=0;k<steps;++k){const float e=z+.45f-(z+.45f)*k/float(steps);Solid({-x-.4f,y+rise*k,-e},{x+.4f,y+rise*(k+1),e},rgb,1.3f);}
    }
};
const Tone wood{{.27f,.165f,.085f}},dark{{.15f,.092f,.050f}},thatch{{.40f,.30f,.13f}},stone{{.42f,.40f,.36f},1,2.4f},soot{{.055f,.050f,.048f},1,2.2f},ember{{1.9f,.50f,.09f},0,2},iron{{.20f,.21f,.23f},0,4},red{{.42f,.085f,.050f}},earth{{.12f,.075f,.045f},0,1.5f},crop{{.16f,.27f,.07f},-3,.3f},pale{{.74f,.70f,.60f},1,2.4f},ore{{.36f,.20f,.13f},1,2.8f},brick{{.33f,.20f,.15f},1,2},bread{{.50f,.28f,.09f},-3,.5f},sign{{.55f,.36f,.08f}},slate{{.30f,.31f,.32f},1,2.6f},carved{{.18f,.19f,.20f},1,2.6f};
// Half extents of the ground that it takes.
V Room(U block){static const float r[Blocks][2]={{4.4f,3.4f},{8,6.5f},{8,1},{1.8f,1.8f},{4.5f,4},{2.2f,2.2f},{4,3.4f},{2.4f,2.4f},{4.6f,3.6f},{1.8f,1.4f},{6,4.4f},{5,3},{1.6f,1.6f},{1.1f,.9f},{1,1},{6,5}};return {r[block][0],0,r[block][1]};}
bool Closed(U block){return block!=1;}         // one can walk over a field
void Shape(Days::Job& job,U key){
    job.cells.clear();job.parts.clear();
    const Mason m{job,job.at,key};
    const U block=job.block;
    switch(block){
    case 0:m.Solid({-4,-.6f,-3},{4,.28f,3},stone,1.3f);m.Walls(3.8f,2.8f,.28f,2.9f,wood);m.Roof(3.8f,2.8f,2.9f,thatch);break;
    case 1:for(int k=0;k<9;++k)m.Solid({-7.5f,-.2f,-5.6f+1.4f*k-.3f},{7.5f,.16f,-5.6f+1.4f*k+.3f},earth,2.4f);break;     // what grows there is Play::Grow's
    case 2:for(int k=0;k<20;++k){const float h=2.3f+.35f*Dice(key+k,2);m.Solid({-8+.8f*k+.04f,-.7f,-.17f},{-8+.8f*k+.74f,h,.17f},k%3?wood:dark,3);}m.Solid({-8,1.2f,.17f},{8,1.4f,.30f},dark,4);break;
    case 3:for(float x:{-1.4f,1.4f})for(float z:{-1.4f,1.4f})m.Solid({x-.15f,-.7f,z-.15f},{x+.15f,6.4f,z+.15f},dark,1.8f);
        m.Solid({-1.8f,6.2f,-1.8f},{1.8f,6.4f,1.8f},wood,1.2f);for(float q:{-1.7f,1.7f}){m.Solid({-1.8f,6.4f,q-.07f},{1.8f,7.4f,q+.07f},wood,1.2f);m.Solid({q-.07f,6.4f,-1.7f},{q+.07f,7.4f,1.7f},wood,1.2f);}
        for(float x:{-1.5f,1.5f})for(float z:{-1.5f,1.5f})m.Solid({x-.09f,7.4f,z-.09f},{x+.09f,8.6f,z+.09f},dark,2);m.Roof(1.6f,1.6f,8.6f,thatch,3,.4f);break;
    case 4:for(float x:{-1.5f,1.5f})for(float z:{-1.6f,.2f,2.f})m.Solid({x-.17f,-.5f,z-.17f},{x+.17f,2.6f,z+.17f},dark,1.6f);
        for(float z:{-1.6f,.2f,2.f})m.Solid({-1.8f,2.6f,z-.2f},{1.8f,2.95f,z+.2f},dark,2);m.Solid({-1.9f,2.95f,-1.8f},{1.9f,3.15f,3.4f},wood,1.2f);
        m.Solid({-2.2f,-.5f,2.4f},{2.2f,3.f,3.9f},soot*1.2f,1.2f);m.Solid({-4.2f,-.3f,-1.5f},{-2.4f,1.f,1.2f},stone*.8f,.7f);m.Solid({-3.9f,1.f,-1.f},{-2.8f,1.7f,.6f},ore,.7f);
        m.Solid({2.6f,.1f,-2.8f},{4.f,.9f,-1.2f},wood,.8f);m.Solid({2.7f,.9f,-2.6f},{3.9f,1.2f,-1.4f},ore,.6f);break;
    case 5:for(int k=0;k<6;++k){const float r=1.9f-.17f*k;m.Solid({-r,-.4f+.75f*k,-r},{r,.35f+.75f*k,r},k%2?stone*.75f:brick,.9f);}m.Solid({-.55f,.2f,-1.98f},{.55f,1.1f,-1.86f},ember,.6f);m.Solid({-.6f,4.1f,-.6f},{.6f,5.5f,.6f},soot,.8f);break;
    case 6:m.Solid({-3.8f,-.6f,-3.2f},{3.8f,.2f,3.2f},stone*.8f,1.3f);for(float x:{-3.5f,3.5f})for(float z:{-2.9f,0.f,2.9f})m.Solid({x-.17f,.2f,z-.17f},{x+.17f,2.9f,z+.17f},dark,1.5f);
        m.Solid({-3.5f,.2f,2.75f},{3.5f,2.9f,2.95f},wood,1.1f);m.Solid({1.6f,.2f,1.f},{3.2f,1.4f,2.5f},stone*.7f,.7f);m.Solid({1.9f,1.4f,1.3f},{2.9f,1.6f,2.2f},ember,.5f);m.Solid({1.8f,1.6f,1.8f},{3.f,5.2f,2.7f},stone*.6f,.9f);
        m.Solid({-.8f,.2f,-.4f},{0,.75f,.2f},dark,.6f);m.Solid({-.95f,.75f,-.35f},{.2f,1.05f,.15f},iron,.5f,.4f);m.Roof(3.8f,3.2f,2.9f,dark);break;
    case 7:for(int k=0;k<5;++k){const float r=2.2f-.40f*k;m.Solid({-r,-.3f+.62f*k,-r},{r,.32f+.62f*k,r},earth*(1.f+.14f*k),.9f);}m.Solid({-.3f,2.8f,-.3f},{.3f,3.2f,.3f},soot,.5f);m.Solid({-.35f,.1f,-2.28f},{.35f,.6f,-2.16f},ember,.5f);break;
    case 8:m.Solid({-4.4f,-.6f,-3.4f},{4.4f,.5f,3.4f},stone,1.4f);m.Walls(4.2f,3.2f,.5f,3.9f,dark);m.Roof(4.2f,3.2f,3.9f,wood);break;
    case 9:for(float x:{-1.5f,1.5f})for(float z:{-1.1f,1.1f})m.Solid({x-.08f,-.5f,z-.08f},{x+.08f,z<0?2.2f:2.6f,z+.08f},dark,1.6f);m.Solid({-1.5f,.85f,-1.1f},{1.5f,1.f,-.2f},wood,.8f);m.Solid({-1.2f,1.f,-.95f},{1.1f,1.25f,-.4f},bread,.4f);
        for(int k=0;k<6;++k)m.Solid({-1.8f+.6f*k,2.25f+.0f*k,-1.5f},{-1.2f+.6f*k,2.42f,1.4f},k%2?red:pale,1.5f);break;
    case 10:m.Solid({-5.6f,-.6f,-4},{5.6f,.3f,4},stone,1.5f);m.Walls(5.4f,3.8f,.3f,5.4f,wood);m.Solid({-5.5f,2.9f,-3.95f},{5.5f,3.15f,-3.78f},dark,2);m.Roof(5.4f,3.8f,5.4f,red,5);m.Solid({3.6f,5.4f,1.4f},{4.6f,8.6f,2.4f},stone,.9f);m.Solid({1.4f,2.5f,-4.9f},{1.55f,2.65f,-3.8f},dark,2);m.Solid({1.05f,1.6f,-4.85f},{1.9f,2.4f,-4.72f},sign,.5f);break;
    case 11:for(float x:{-4.5f,-1.5f,1.5f,4.5f})for(float z:{-2.5f,2.5f})m.Solid({x-.14f,-.6f,z-.14f},{x+.14f,2.6f,z+.14f},dark,1.6f);m.Solid({-4.6f,0,2.4f},{4.6f,2.5f,2.6f},wood,1.2f);for(float x:{-1.5f,1.5f})m.Solid({x-.08f,0,-2.2f},{x+.08f,1.5f,2.3f},wood,1.2f);m.Solid({-4.2f,0,1.4f},{4.2f,.5f,2.2f},thatch,1);m.Roof(4.6f,2.8f,2.6f,thatch,3);break;
    case 12:m.Solid({-1.5f,-.5f,-1.5f},{1.5f,.3f,1.5f},stone,.8f);m.Solid({-1.1f,.3f,-1.1f},{1.1f,.6f,1.1f},pale,.8f);for(float x:{-.8f,.8f})for(float z:{-.8f,.8f})m.Solid({x-.13f,.6f,z-.13f},{x+.13f,2.4f,z+.13f},dark,1);m.Solid({-.35f,.6f,.0f},{.35f,1.7f,.5f},pale,.5f);m.Solid({-.10f,.75f,-.55f},{.10f,1.f,-.35f},ember,.4f);m.Roof(1.1f,1.1f,2.4f,dark,3,.32f);break;
    case 13:m.Solid({-1.f,-.5f,-.8f},{1.f,.35f,.8f},stone*.8f,.7f);m.Solid({-.6f,.35f,-.22f},{.6f,2.7f,.22f},slate,.6f);m.Solid({-.45f,.95f,-.25f},{.45f,2.3f,-.22f},carved,.5f);break;
    default:m.Solid({-.7f,-.4f,-.7f},{.7f,.5f,.7f},stone*.8f,.7f);m.Solid({-.5f,.5f,-.5f},{.5f,.9f,.5f},iron,.5f);m.Solid({-.4f,.9f,-.4f},{.4f,1.35f,.4f},ember,.4f);break;
    }
    // From the ground up; within a course from one end to the other.
    std::stable_sort(job.cells.begin(),job.cells.end(),[](const auto& a,const auto& b){return int(a.b.lo.y/.7f)<int(b.b.lo.y/.7f);});
}
}
// Where something may stand, as people here call it.
std::vector<std::pair<std::string,V>> Play::Places() const {
    if(!days.lord)return {};
    const U g=tongue;const V c=days.stand;
    return {{Tongue(g,"村中间","the middle of the village","村の真ん中"),c+V{0,0,-12}},{Tongue(g,"村口路边","the road at the entrance","村の入口の道端"),c+V{12,0,-56}},{Tongue(g,"北坡","the northern slope","北の坂"),c+V{-8,0,66}},
        {Tongue(g,"树林边","the edge of the wood","林のそば"),c+V{64,0,52}},{Tongue(g,"田边","beside the fields","畑のそば"),c+V{-52,0,34}},{Tongue(g,"村子外圈","the rim of the village","村の外れ"),c+V{-44,0,-50}},{Tongue(g,"安静的高处","a quiet place higher up","静かな高台"),c+V{44,0,72}}};
}
// Free, level ground for a block, as near as can be to where it was wanted.
bool Play::Plot(V want,U block,V& at,U& goal){
    auto& d=days;
    const V room=Room(block);
    float best=1e9f;
    for(int k=0;k<420;++k){
        const float r=1.9f*std::sqrt(float(k)),a=2.39996f*k,x=want.x+r*std::cos(a),z=want.z+r*std::sin(a);
        if(r>best)break;
        const float y=matter.land.Sample(x,z);
        // The square before the board stays free.
        bool good=std::abs(x-d.board.x)>room.x+7||z>d.board.z+room.z+5||z<d.board.z-room.z-15;
        for(int i=-2;i<=2&&good;++i)for(int j=-2;j<=2&&good;++j){
            const float X=x+.5f*i*(room.x+.9f),Z=z+.5f*j*(room.z+.9f),h=matter.land.Sample(X,Z);
            good=std::abs(h-y)<1.1f&&!matter.Trace({X,h+9,Z},Up*-1.f,8.7f,{.3f,.1f,.3f},false,false).Found();
        }
        if(d.sheet.stage>=Days::Sheet::Raising){const V q=d.sheet.work.half;good=good&&(std::abs(d.sheet.work.at.x-x)>room.x+q.x+1.3f||std::abs(d.sheet.work.at.z-z)>room.z+q.z+1.3f);}
        for(const auto& o:d.jobs)if(good){const V q=o.half.x>0?o.half:Room(o.block);good=std::abs(o.at.x-x)>room.x+q.x+1.3f||std::abs(o.at.z-z)>room.z+q.z+1.3f;}
        V stand;
        if(!good||!Reachable({x,y,z-room.z-1.6f},9,stand))continue;
        at={x,y,z};goal=Goal(stand);best=r;
    }
    return best<1e9f;
}
// The will has thought of what such a place needs.
void Play::Lay(){
    auto& d=days;
    const U g=tongue;
    std::printf("[World] draws: %s | %s\n",d.design.name.c_str(),d.design.plan.c_str());
    Close(d.design);
    std::string list;
    for(const auto& part:d.design.parts)for(U k=0;k<part.count&&d.jobs.size()<60;++k){
        Days::Job j;
        j.block=part.block;j.name=blocks[part.block][0][g];j.why=part.why;j.notice=d.wished;
        const auto places=Places();
        if(places.empty()||!Plot(places[std::min<size_t>(part.place,places.size()-1)].second,part.block,j.at,j.goal)){std::printf("[World]   no ground for %s\n",j.name.c_str());continue;}
        Shape(j,U(d.jobs.size())*97u+11u);
        std::printf("[World]   %s at %.0f,%.0f (%zu cells): %s\n",j.name.c_str(),j.at.x,j.at.z,j.cells.size(),part.why.c_str());
        if(!k)list+=(list.empty()?"":Tongue(g,"、",", ","、"))+j.name;
        d.jobs.push_back(std::move(j));
        Site(U(d.jobs.size()-1));
    }
    if(!list.empty()){
        const auto line=Say(Tongue(g,"大家商量好了，要盖%s","it is settled: %s will be built","相談がまとまり、%sを建てることになった"),list.c_str());
        for(auto& p:d.people)if(p.notice==d.notices.size())Learn(p,line);
        Witness(600,line,d.board,.5f,0,false,0);
    }
}
// What stands finished goes into the plan of the city, which breaks, burns and is mended.
void Play::Adopt(){
    for(auto& j:days.jobs)if(!j.real&&j.next==j.cells.size()){
        j.real=j.fresh=true;j.rank=++days.adopted;Plant(j);
        std::printf("[World] the city has the new %s\n",j.name.c_str());
    }
}
void Play::Plant(const Days::Job& j){
    auto& plan=*days.first;
    const U site=plan.SiteAt(j.block?Use::Hall:Use::House,j.at,Gilding::None);
    days.signs[site]=j.name;
    U host=~0u;
    for(const auto& q:j.parts){
        const Material m{q.rgb,0,q.rough,q.skin,q.weight};
        const V c=(q.b.lo+q.b.hi)*.5f,s=q.b.Span();
        if(q.trim){if(host!=~0u)plan.Trim(host,c,s,m);}
        else host=plan.Add(site,c,s,m,q.skin==-3?.95f:1.1f);
    }
}
// The will has spoken: this is how the next days go, and whoever it named has something to do.
void Play::Dispatch(){
    auto& d=days;
    const auto& w=d.will;
    const U g=tongue;
    std::printf("[World] %s | %s | %s | %s %u | build=%d | %s\n",World::Name(World::Kind(w.kind),g),w.read.c_str(),World::Name(World::Mood(w.mood),g),World::Name(World::Life(w.life),g),w.days,w.build,w.thread.c_str());
    U id=0;
    ++d.thoughts;
    for(auto& n:d.notices)if(!n.thought){
        n.thought=true;id=n.id;
        const auto& r=n.heard;
        if(r.stop)for(auto& o:d.notices)if(o.daily){o.over=true;std::printf("[Notice] no more: %s\n",o.text.c_str());}
        // Of one person: whoever is named in it. Whoever does something is still to be found.
        if(!r.all)for(const auto& p:d.people)if(n.text.find(Called(p.who,g))!=std::string::npos){n.whom=p.who;break;}
        n.each=r.all||n.whom!=~0u?r.each:0;n.daily=n.each&&r.daily;
        if(n.daily)for(auto& o:d.notices)if(o.daily&&o.id!=n.id&&o.whom==n.whom&&(o.each<0)==(n.each<0))o.over=true;       // a new rate, not a second one
        if(n.each)std::printf("[Notice] %+d for %s%s, treasury %lld\n",n.each,n.whom==~0u?"each":Called(n.whom,g).c_str(),n.daily?" every day":"",d.treasury);
        if(r.build||(w.build&&r.meant))d.wish=n.text;
        else if(r.work)d.openings.push_back({~0u,n.text,r.all});
    }
    // A joke does not end the days of fear; news that all is well does.
    if(w.life){d.life=w.life;d.lifeOf=id;d.lifeUntil=d.hour+24.*std::max(1u,w.days);}
    else if(id&&(w.kind==World::News||w.kind==World::Order||w.kind==World::Holiday)){d.life=World::Usual;d.lifeUntil=d.hour;}
    if(id&&!w.life)d.lifeOf=id;
    // Those who have read it already now know what to make of it.
    for(auto& p:d.people)if(id&&p.notice>=id){p.notice=id-1;Heed(p,id,~0u);}
        else if(!id&&(p.Out()||w.life)){p.mood=Dice(p.who,U(d.hour))<.7f?w.mood:U(World::Unmoved);p.felt=d.hour;if(w.life&&!p.task)p.next=std::min(p.next,d.hour+.2*Dice(p.who,7));}
    for(const auto& b:w.beats){
        if(b.actor>=d.cast.size())continue;
        Days::Sent s;
        s.who=d.cast[b.actor];s.verb=b.verb;s.other=b.other<d.cast.size()?d.cast[b.other]:~0u;s.due=d.hour+.5*b.hours;s.why=b.why;
        if(b.thing<d.asked.size())s.thing=d.asked[b.thing];
        else{s.thing.at=s.other<d.people.size()?d.people[s.other].foot:d.stand;s.thing.goal=0;}
        s.id=++d.sentCount;
        std::printf("[World]   +%.0fh %s %s %s: %s\n",b.hours,Called(s.who,g).c_str(),World::Name(World::Do(s.verb),g),!s.thing.name.empty()?s.thing.name.c_str():s.other<Days::souls?Called(s.other,g).c_str():"-",s.why.c_str());
        d.sent.erase(std::remove_if(d.sent.begin(),d.sent.end(),[&](const auto& o){return o.who==s.who&&!o.state;}),d.sent.end());
        if(d.sent.size()<14)d.sent.push_back(std::move(s));
    }
}
std::string Yielded(const Days&,U language);     // CrownLife.inl
World::Scene Play::Stage(){
    auto& d=days;
    const U g=tongue;
    World::Scene s;
    s.language=g;
    const float h=OfDay(d.hour);
    long long pockets=0;for(const auto& p:d.people)pockets+=p.purse;
    if(d.lord)s.now=Say(Tongue(g,"第 %u 天，%u 点，一块小开拓地，旅人是这里的领主。村民 %u 人，每人兜里平均 %d 块钱。领主金库 %lld 块。繁荣度 %.0f（满 100）。","Day %u, %u o'clock. A small holding; the traveller is its lord. %u people, about %d coins in each pocket. The lord's treasury: %lld coins. Prosperity %.0f of 100.","%u日目、%u時。小さな開拓地。旅人が領主。村人%u人、一人の手持ちは平均%d枚。領主の金庫%lld枚。繁栄度%.0f（最大100）。"),
        U(d.hour/24)+1,U(h),d.folk,int(pockets/std::max<size_t>(1,d.people.size())),d.treasury,d.prosperity);
    else s.now=Say(Tongue(g,"第 %u 天，%u 点，金冠神都的一条街。告示板没有，领主指的就是旅人。","Day %u, %u o'clock, a street of the Golden Crown city. There is no notice board; the lord means the traveller.","%u日目、%u時、金冠の都の通り。掲示板はない。領主とは旅人のこと。"),U(d.hour/24)+1,U(h));
    s.now+=h<6||h>20.5f?Tongue(g,"夜里，大家多半在家睡觉。"," It is night; most are asleep at home.","夜で、ほとんどの人は家で寝ている。"):Tongue(g,"白天，外面有人。"," It is day; there are people about.","昼で、外に人がいる。");
    if(d.lord){
        std::unordered_map<std::string,U> have;U open=0;
        for(const auto& j:d.jobs){if(j.next>=j.cells.size())++have[j.name];else ++open;}
        s.now+=Tongue(g,"\n现在有：木屋 14 座、农田 4 块、水井 1 口","\nThere are: 14 cabins, 4 fields, a well","\n今あるもの：木の家14軒、畑4枚、井戸1つ");
        for(const auto& [n,k]:have)s.now+=Tongue(g,"、",", ","、")+n+" "+std::to_string(k);
        if(open)s.now+=Say(Tongue(g,"，还有 %u 处正在盖","; %u more are being built","、建設中が%uか所"),open);
        s.now+=Tongue(g,"。附近有：树林、北坡（石头里带红锈，像有铁矿）、通到大路的土路。",". Near by: a wood, the northern slope (rusty stones, maybe iron), a track to the high road.","。近くにあるもの：林、北の坂（石に赤さびがあり鉄鉱らしい）、街道への土の道。");
        for(const auto& n:d.notices)if(n.daily&&!n.over&&n.whom==~0u){s.now+=Say(n.each>0?Tongue(g,"\n现在每天给每人发%d块。","\nEvery day each of them is given %d coins.","\n今は毎日一人%d枚を配っている。"):Tongue(g,"\n现在每天每人交税%d块。","\nEvery day each of them pays %d coins of tax.","\n今は毎日一人%d枚の税を取っている。"),std::abs(n.each));}
    }
    if(d.lord&&!d.posts.empty()){
        // Who does what here, and what has come of it.
        std::vector<std::pair<U,std::string>> who;
        for(const auto& p:d.people){auto it=std::find_if(who.begin(),who.end(),[&](const auto& o){return o.second==p.title;});if(it==who.end())who.push_back({1,p.title});else ++it->first;}
        std::sort(who.begin(),who.end(),[](const auto& a,const auto& b){return a.first>b.first;});
        s.now+=Tongue(g,"\n大家的行当：","\nTheir trades: ","\nみんなの仕事：");
        for(size_t k=0;k<who.size()&&k<14;++k)s.now+=(k?Tongue(g,"、",", ","、"):"")+who[k].second+" "+std::to_string(who[k].first);
        s.now+=Tongue(g,"。",".","。");
        s.now+=Yielded(d,g);
    }
    if(d.life&&d.hour<d.lifeUntil)s.now+=std::string(Tongue(g,"\n大家这几天的日子：","\nTheir days at present: ","\nこの数日の暮らし："))+World::Name(World::Life(d.life),g);
    if(d.giant&&!d.seen&&!d.lord)s.secret=Tongue(g,"那个巨人就是旅人变的，这里没有人知道。","The giant is the traveller in another shape. Nobody here knows.","あの巨人は旅人が姿を変えたもの。ここの誰も知らない。");
    return s;
}
void Play::Consider(){
    auto& d=days;
    const U g=tongue;
    // First what it says, by itself; then what comes of it.
    if(!Dumb())for(auto& n:d.notices)if(!n.thought&&!n.read){
        d.question=d.mind->Submit(n.lasting?World::Standing(g,n.text):World::Listen(g,n.text));
        if(d.question){d.asking=5;d.asked_=0;}
        return;
    }
    Measure();
    auto s=Stage();
    for(const auto& n:d.notices)if(!n.thought&&n.read)s.heard.push_back(n.heard);
    // Not all of them each time: the five, and three more.
    d.cast={0,1,2,3,4};
    for(U k=0;k<3;++k)d.cast.push_back(Days::named+(d.chronicle.next*5u+k*7u)%std::min(19u,d.folk-Days::named));
    for(U who:d.cast){
        World::Actor a{Called(who,g),who<d.people.size()?Self(d.people[who]):Part(who,g),""};
        const auto o=std::find_if(d.sent.begin(),d.sent.end(),[&](const auto& x){return x.who==who;});
        if(o!=d.sent.end())a.doing=std::string(World::Name(World::Do(o->verb),g))+(g==1?" ":"")+o->thing.name;
        s.actors.push_back(std::move(a));
    }
    if(d.lord)s.actors[3].who=Tongue(g,"民兵队长，说话像审问，管村口的守夜","captain of the militia, talks like an interrogation, keeps the watch","自警団長。尋問のように話し、村の見張りを仕切る");
    d.asked=d.things;
    for(const auto& t:d.things)s.things.push_back({t.name,t.state});
    for(const auto& x:d.sent)s.afoot.push_back(Called(x.who,g)+(g==1?" ":"")+World::Name(World::Do(x.verb),g)+(g==1?" ":"")+x.thing.name);
    s.chronicle=&d.chronicle;s.thread=d.will.thread;
    d.pondered=d.hour;d.scene=s;d.scene.chronicle=nullptr;
    if(Dumb()){d.chronicle.Told();Plainly();return;}
    auto ask=World::Ponder(s);
    ask.seed=d.chronicle.next*13u+1u;
    if(GetEnvironmentFlag(L"DX12_CROWN_DAYS_TRACE",false))std::printf("[World] asked:\n%s\n",ask.user.c_str());
    d.question=d.mind->Submit(std::move(ask));
    if(d.question){d.asking=1;d.asked_=0;d.chronicle.Told();}
}
// Without a model somebody still goes and looks, and Ren still has boards.
void Play::Plainly(){
    auto& d=days;
    d.will={};
    d.will.mood=World::Curious;
    if(d.lord){
        // On the lord's land what he calls by its name is built; the rest goes on as it does.
        static constexpr U where[]={5,4,5,6,2,5,0,3,0,1,0,1,6,0,0,0};
        d.design={};
        for(const auto& n:d.notices)if(!n.thought){
            for(U b=0;b<Blocks;++b)for(const char* name:blocks[b][0])if(n.text.find(name)!=std::string::npos){
                d.design.parts.push_back({b,1,where[b],""});d.wished=n.text;break;}
        }
        Dispatch();
        if(!d.design.parts.empty())Lay();
        return;
    }
    U k=0;
    for(U t=0;t<d.asked.size()&&k<3;++t)if(!d.asked[t].kind){d.will.beats.push_back({k?1u:3u,U(k?World::Work:World::Look),t,~0u,float(k),""});++k;}
    if(d.will.beats.empty())d.will.beats.push_back({4,World::Tell,0,~0u,0,""});
    Dispatch();
}
void Play::Attend(float dt){
    auto& d=days;
    if(d.people.empty())return;
    d.asked_+=dt;
    LocalMind::Reply r;
    if(d.mind&&d.mind->Take(r)&&d.asking&&r.id==d.question){
        const U was=d.asking;
        d.asking=0;d.question=0;
        if(!r.error.empty())std::printf("[World] the model: %s\n",r.error.c_str());
        if(was==1){
            World::Verdict v;
            if(r.error.empty()&&World::Read(r.text,d.scene,v)){d.will=std::move(v);std::printf("[World] %.1f s, %u+%u tokens\n%s",d.asked_,r.read,r.wrote,r.thought.c_str());Dispatch();}
            else Plainly();
        }else if(was==2){
            size_t b;
            auto say=Spoken(ValueOf(r.text,0,"say",b));
            const char* why=say.empty()?"empty":Unfounded(say,d.voiceKnown);
            if(why)std::printf("[Talk] not said (%s): %s\n",why,say.c_str());
            else{std::printf("[Talk] %s: %s\n",Called(d.voice.who,1).c_str(),say.c_str());d.lines.push_back({d.voice.who,say,2.4f+(tongue==1?.06f:.14f)*Letters(say)});}
        }else if(was==3)Answered(&r);
        else if(was==5){
            for(auto& n:d.notices)if(!n.read){
                if(n.lasting){n.read=true;n.lasting=false;n.heard.work=r.error.empty()&&World::Stands(r.text,tongue);std::printf("[Notice] work for good: %d\n",n.heard.work);break;}
                if(!r.error.empty()||!World::Read(r.text,tongue,n.heard))n.heard={};
                n.lasting=n.heard.meant&&!n.heard.each&&!n.heard.build&&!n.heard.stop;n.read=!n.lasting;
                std::printf("[Notice] read in %.1f s: %s | %s, %s, %+d%s%s%s\n",d.asked_,n.heard.says.c_str(),n.heard.meant?"meant":"only talk",n.heard.all?"all":"one",n.heard.each,n.heard.daily?" daily":"",n.heard.stop?" stop":"",n.heard.build?" build":"");
                break;
            }
        }else if(was==4){if(r.error.empty()&&World::Read(r.text,d.scene,d.design))Lay();else std::printf("[World] no drawing: %s\n",r.text.c_str());}
        else if(was==6&&!d.openings.empty()){
            World::Roster o;
            const auto open=d.openings.front();d.openings.erase(d.openings.begin());
            if(!r.error.empty()||!World::Read(r.text,d.scene,o)){std::printf("[Life] no roster: %s\n",r.text.c_str());o={};}
            else std::printf("[Life] %.1f s, %u+%u tokens\n%s",d.asked_,r.read,r.wrote,r.thought.c_str());
            Hire(std::move(o),open);
        }else if(was==7){
            std::vector<World::Happening> all;
            if(r.error.empty()&&World::Read(r.text,d.scene,all)){std::printf("[Away] %.1f s, %u+%u tokens\n%s",d.asked_,r.read,r.wrote,r.thought.c_str());Befall(all);}
            else std::printf("[Away] nothing told: %s\n",r.text.c_str());
        }else if(was==8){
            if(r.error.empty())std::printf("[Sheet] %.1f s, %u+%u tokens\n%s",d.asked_,r.read,r.wrote,r.thought.c_str());
            d.sheet.got=r.error.empty()?r.text:std::string{};d.sheet.back=true;
        }
    }
    if(d.asking&&(d.asked_>75||Dumb())){const U was=d.asking;d.asking=0;d.question=0;if(was==1)Plainly();if(was==8){d.sheet.got.clear();d.sheet.back=true;}if(was==3)Answered(nullptr);if(was==5)for(auto& n:d.notices)n.read=true;if(was==6&&!d.openings.empty()){const auto open=d.openings.front();d.openings.erase(d.openings.begin());Hire({},open);}}
    if(d.asking||d.chat.open)return;
    const bool ready=Dumb()||(d.mind&&d.mind->Now()==LocalMind::State::Ready);
    if(!ready)return;
    if(!d.absence.empty()){if(Dumb())d.absence.clear();else{Meanwhile();return;}}
    if(!d.wish.empty()&&d.lord&&!Dumb()){
        auto s=Stage();
        for(U b=0;b+1<Blocks;++b)s.blocks.push_back({blocks[b][0][tongue],blocks[b][1][tongue]});      // the last is for drawings
        for(const auto& [name,at]:Places())s.places.push_back(name);
        auto ask=World::Draw(s,d.wish);
        ask.seed=d.chronicle.next*7u+3u;
        d.question=d.mind->Submit(std::move(ask));
        if(d.question){d.asking=4;d.asked_=0;d.scene=std::move(s);d.wished=std::move(d.wish);d.wish.clear();}
        return;
    }
    if(!d.openings.empty()&&d.lord&&(d.openings.front().all||std::any_of(d.people.begin(),d.people.end(),[](const auto& p){return !p.posted;}))&&std::none_of(d.notices.begin(),d.notices.end(),[](const auto& n){return !n.thought;})){
        auto s=Vacancy(d.openings.front());
        if(Dumb()){const auto open=d.openings.front();d.openings.erase(d.openings.begin());Hire({},open);return;}
        auto ask=World::Arrange(s);
        ask.seed=d.chronicle.next*11u+5u;
        if(GetEnvironmentFlag(L"DX12_CROWN_DAYS_TRACE",false))std::printf("[Life] asked:\n%s\n",ask.user.c_str());
        d.question=d.mind->Submit(std::move(ask));
        if(d.question){d.asking=6;d.asked_=0;d.scene=std::move(s);}
        return;
    }
    float fresh=0,echo=0;bool note=false;
    for(const auto& e:d.chronicle.all)if(!e.told){(e.player?fresh:echo)+=e.weight;note|=e.kind>=4096;}
    // A notice is read at once; what falls has to lie still first.
    const bool still=note||(d.since>(d.rate>.05f?1.4f:4.f)&&hud.physics.active<220&&!pending);
    if((fresh>=1&&still)||(echo>=2.2f&&d.hour-d.pondered>5&&Light(d.hour))){Consider();return;}
    // Near the traveller, whoever feels something about the latest says so, once.
    if(d.rate<.05f&&d.lines.size()<3&&hud.mortal&&!d.pinning)for(U k=0;k<d.people.size();++k){
        const auto& p=d.people[(k*37u+U(clock*3))%d.people.size()];
        if(!p.Out()||p.physical||p.way>=Days::Person::Flee||p.spoke>d.thoughts||Length(p.foot-foot)>17||p.mood==World::Unmoved||d.hour-p.felt>3||d.knows[p.who].empty())continue;
        if(std::any_of(d.lines.begin(),d.lines.end(),[&](const auto& l){return Length(d.people[l.who].foot-p.foot)<2.2f;}))continue;
        Voice(p,Tongue(tongue,"旁边的邻居","a neighbour","隣の人"),Say(Tongue(tongue,"你现在的心情：%s。你站在路上跟邻居议论这件事。","You feel %s, and talk it over with a neighbour.","今の気持ち：%s。道で隣の人とこのことを話している。"),World::Name(World::Mood(p.mood),tongue)));
        break;
    }
}
// What a war came to.
void Play::Tidings(bool over){
    const U g=tongue,fallen=Battle::Troops-battle.Living();
    const auto line=battle.Outcome()==1?Say(Tongue(g,"一个巨人在王宫上空和天上的神打了一仗，巨人赢了，%u 个弓箭手倒下","a giant fought the god of the sky over the palace and won; %u archers fell","巨人が王宮の空で天の神と戦い、巨人が勝った。弓兵%u人が倒れた"),fallen):
        Say(Tongue(g,"一个巨人在王宫上空和天上的神打了一仗，巨人倒下了，%u 个弓箭手也倒下","a giant fought the god of the sky over the palace and fell; so did %u archers","巨人が王宮の空で天の神と戦い、巨人は倒れた。弓兵も%u人倒れた"),fallen);
    if(over)std::printf("[World] %s\n",line.c_str());
    days.giant=true;
    for(auto& k:days.knows){k.push_back(std::string(Tongue(g,"远远看见：","saw from afar: ","遠くから見た："))+line);if(k.size()>9)k.erase(k.begin());}
    Witness(Days::Deed::War,line,foot,9,900,true,0);
}
// J: what the will has noticed, and what it made of it.
void Play::Journal(std::vector<std::string>& out) const {
    const auto& d=days;
    const U g=tongue;
    out.push_back(Tongue(g,"世界意志","The will of the world","世界の意志"));
    if(d.asking==1||d.asking>=4)out.push_back(Tongue(g,"（正在想）","(thinking)","（考えている）"));
    if(!d.will.read.empty())out.push_back(d.will.read+(g==1?" ":"")+"— "+World::Name(World::Mood(d.will.mood),g)+(g==1?", ":"，")+World::Name(World::Life(d.will.life),g));
    if(!d.design.plan.empty())out.push_back(d.design.name+(g==1?": ":"：")+d.design.plan);
    for(const auto& s:d.sent)out.push_back(Called(s.who,g)+(g==1?" ":"")+World::Name(World::Do(s.verb),g)+(g==1?" ":"")+s.thing.name+(s.why.empty()?"":(g==1?": ":"：")+s.why));
    for(size_t i=d.chronicle.all.size()>7?d.chronicle.all.size()-7:0;i<d.chronicle.all.size();++i){
        const auto& e=d.chronicle.all[i];const float h=OfDay(e.hour);
        out.push_back(Say(Tongue(g,"第%u天 %02u:%02u  ","Day %u %02u:%02u  ","%u日目 %02u:%02u  "),U(e.hour/24)+1,U(h),U(h*60)%60u)+e.what);
    }
}
void Play::Finish(Days::Sent& s,std::string what,float weight){
    s.state=9;
    if(s.who<days.people.size()){auto& p=days.people[s.who];p.task=0;p.faces=false;p.next=days.hour+.2;}
    std::printf("[World] %s | %s\n",Clock().c_str(),what.c_str());
    Witness(500+s.verb*128+s.who,std::move(what),s.thing.at,weight,60,false,0);
}
void Play::Errand(Days::Sent& s,Days::Person& p,float dt,float hours){
    auto& d=days;
    const U g=tongue;
    const auto name=Called(s.who,g);
    const auto done=[&](const char* zh,const char* en,const char* ja,float weight){Finish(s,Say(Tongue(g,zh,en,ja),name.c_str(),s.thing.name.empty()?Tongue(g,"那里","there","そこ"):s.thing.name.c_str()),weight);};
    const auto go=[&](U goal){p.goal=goal;p.way=Days::Person::Walk;p.aimed=p.indoors=false;s.state=1;};
    const auto home=[&]{p.goal=p.home;if(p.way!=Days::Person::Inside)p.way=Days::Person::Walk;p.indoors=true;p.aimed=p.faces=false;p.task=0;s.state=0;s.due=d.hour+.5;};
    if(!s.state){
        if(d.hour<s.due||p.task||p.physical||p.way==Days::Person::Flee||(d.chat.open&&d.chat.who==p.who))return;
        if(s.verb!=World::Hide&&!Light(d.hour))return;
        if(s.verb==World::Meet&&(!hud.mortal||d.rate>.05f||Length(foot-p.foot)>95)){if(d.hour-s.due>20)s.state=9;return;}
        Drop(p);p.task=s.id;s.wait=0;
        if(s.verb==World::Hide){go(p.home);p.indoors=true;}
        else if(s.verb==World::Tell)go(0);
        else if(s.verb==World::Meet)go(p.goal);
        else go(s.thing.goal);
        return;
    }
    if(s.verb==World::Meet){
        if(!hud.mortal||d.rate>.05f){p.task=0;s.state=0;return;}
        const float r=Length(foot-p.foot);
        if(s.state==1){
            if((s.wait-=dt)<=0){
                s.wait=.8f;V at;
                if(Reachable(foot,5,at)){
                    if(s.slot==~0u){s.slot=U(d.streets.goal.size());d.streets.goal.push_back(at);d.streets.steps.push_back(Steps(at));d.streets.stale.push_back(0);}
                    else{d.streets.goal[s.slot]=at;d.streets.steps[s.slot]=Steps(at);}
                    p.goal=s.slot;p.way=Days::Person::Walk;p.aimed=false;
                }
            }
            if(r<2.7f){s.state=2;s.wait=24;s.round=0;p.way=Days::Person::Stand;p.faces=true;}
        }else{
            p.toward=foot;
            if(!s.round&&!d.asking){Voice(p,Tongue(g,"领主","the lord","領主"),Tongue(g,"你专门来找领主，当面说这件事。","You came to say this to the lord's face.","この件を領主に直接言いに来た。"));s.round=d.asking==2;}
            if((s.wait-=dt)<=0&&!(d.chat.open&&d.chat.who==p.who))done("%s当面找领主说了话","%s has spoken to the lord","%sは領主と直接話した",.4f);
        }
        return;
    }
    if(s.state==1){
        if(p.way==Days::Person::Walk)return;
        s.state=2;s.until=d.hour+(s.verb==World::Look?.4:s.verb==World::Tell?.6:s.verb==World::Guard?6.:s.verb==World::Hide?10.:3.);
        p.faces=true;p.toward=s.thing.at;
        if(s.verb==World::Look&&!s.thing.name.empty())Learn(p,std::string(Tongue(g,"亲自去看过","went to see ","見に行った："))+s.thing.name+(s.thing.state.empty()?"":Tongue(g,"：",": ","："))+s.thing.state);
        if(s.verb==World::Hide)p.way=Days::Person::Inside;
    }
    if(s.verb==World::Tell){
        const U all=U(d.notices.size());
        for(auto& o:d.people)if(o.who!=p.who&&o.Out()&&!o.physical&&Length(o.foot-p.foot)<7){
            if(all)Heed(o,p.notice,p.who);
            else if(!d.knows[p.who].empty()&&d.knows[o.who].size()<4){auto line=d.knows[p.who].back();const auto colon=line.find(g==1?": ":"：");Learn(o,Say(Tongue(g,"听%s说：","%s says: ","%sから聞いた："),Called(p.who,g).c_str())+(colon==std::string::npos?line:line.substr(colon+(g==1?2:3))));}
        }
        if(d.hour<s.until)return;
        if(++s.round<4){s.state=1;p.goal=d.people[(s.who*5+s.round*7+U(d.hour))%d.people.size()].home;p.way=Days::Person::Walk;p.aimed=p.indoors=false;return;}
        done("%s把消息传遍了","%s has spread the word","%sが知らせて回った",.4f);
        return;
    }
    if(s.verb==World::Work){
        if(!Light(d.hour)){home();return;}
        float left=-2;
        // What there is to do depends on what is there, not on why somebody came.
        if(!s.thing.kind){
            const bool boards=p.who!=2;
            left=Labour(s.thing.site,boards?2u:3u,(boards?(p.who==1?9.f:5.f):3.2f)*(hud.mortal&&Length(foot-p.foot)<7?1.5f:1.f)*hours);
            if(left==-1){
                const auto say=Say(boards?Tongue(g,"%s的口子用木板补好了","%s is closed with boards","%sの穴は板でふさがった"):Tongue(g,"%s用新石头砌好了","%s is rebuilt in new stone","%sは新しい石で直った"),s.thing.name.c_str());
                for(auto& o:d.people)if(Length(o.foot-p.foot)<30)Learn(o,say);
                Finish(s,name+Tongue(g,"干完了：",": ","が仕上げた：")+say,1.2f);return;
            }
        }else if(s.thing.kind==1){
            if(matter.land.Refill(d.first->terrain.heights,s.thing.at,s.thing.reach,hours*.55f)){d.graded=true;done("%s把%s填平了","%s has filled in %s","%sは%sを埋めた",1);return;}
            d.graded=true;left=0;
        }else if(d.lord)Raise(p,hours);
        if(left<0&&d.hour>=s.until)done("%s在%s干了半天活","%s worked at %s","%sは%sで働いた",.3f);
        return;
    }
    if(d.hour<s.until)return;
    if(s.verb==World::Look)done("%s去看了%s","%s went and saw %s","%sは%sを見に行った",.4f);
    else if(s.verb==World::Guard)done("%s在%s守了半天","%s stood watch at %s","%sは%sで見張りをした",.4f);
    else done("%s在家躲了一天","%s stayed in, afraid","%sは家に隠れていた",.3f);
}
// In a street of the city, where nobody has a trade yet: what one does at this hour.
void Play::Drift(Days::Person& p){
    auto& d=days;
    const float h=OfDay(d.hour),up=5.7f+1.7f*Dice(p.who,1),bed=20.1f+1.9f*Dice(p.who,2),q=Dice(p.who+977u*U(d.hour*4),7),o=Dice(p.who*7u+U(d.hour*3),4);
    p.aimed=p.faces=false;
    const bool heeds=d.hour<d.lifeUntil&&(!d.lifeOf||p.notice>=d.lifeOf)&&Dice(p.who*11u+d.lifeOf,6)<.86f;     // some never do
    const U life=heeds?d.life:U(World::Usual);
    const auto go=[&](U goal,bool in,double stay){p.goal=goal;p.indoors=in;p.next=d.hour+stay;if(!(in&&p.way==Days::Person::Inside&&goal==p.home))p.way=Days::Person::Walk;};
    if(h<up||h>bed){
        if(life==World::Watch&&p.who%5u==U(d.hour/24)%5u){go(d.watch.empty()?0u:d.watch[p.who%d.watch.size()],false,2.5);return;}
        go(p.home,true,h>bed?24-h+up:up-h);return;
    }
    switch(life){
    case World::Shut:go(p.home,true,2+4*q);return;
    case World::Watch:if(p.who%2u){go(d.watch.empty()?0u:d.watch[p.who%d.watch.size()],false,1.5+2*q);return;}go(q<.5f?0u:p.home,q>=.5f,.8+q);return;
    case World::Gather:if(q<.72f){go(0,false,.6+1.4*q);return;}break;
    case World::Feast:if(q<.88f){go(0,false,1.2+2*q);return;}break;
    case World::Labour:if(q<.7f){go(d.fields.empty()?0u:d.fields[p.who%d.fields.size()],false,1.5+2*q);return;}break;
    default:break;
    }
    if(!d.fields.empty()&&q<.42f){go(d.fields[(p.who+U(d.hour))%d.fields.size()],false,1+2.5*o);return;}
    if(q<.58f)go(0,false,.3+.8*o);
    else if(q<.78f)go(U(o*977)%d.streets.doors,false,.2+.3*o);
    else go(q<.9f?p.home:d.people[(p.who*7+U(d.hour/24))%d.people.size()].home,true,.8+1.6*o);
}
