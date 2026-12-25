// AI_NAV_CROWN_BATTLE. Included by CrownPlay.cpp inside CrownCity.
// All gameplay events come from the displayed actors, material publications
// and swept world queries. A volley never deals damage at draw time.
namespace SkyBattle {
constexpr float wind=.46f,shootCycle=1.15f,recover=.55f,vanish=2.85f;
constexpr U companiesPerWave=4;
static_assert(companyCount%companiesPerWave==0);
constexpr float waveGap=1.04f,volleyPeriod=waveGap*(companyCount/companiesPerWave);
float Random(U id){return float(Fracture::Hash(77683u+id)&65535u)/65535.f;}
float XZ(V v){return std::sqrt(v.x*v.x+v.z*v.z);}
V Flat(V v){return {v.x,0,v.z};}
V Limit(V v,float top){return v*std::min(1.f,top/std::max(.0001f,Length(v)));}
V Arc(V from,V delta,float lift,float t){return from+delta*t+Up*(4.f*lift*t*(1.f-t));}
float Gap(V p,V start,V end){
    const auto ab=end-start;
    const float s=std::clamp(Dot(p-start,ab)/std::max(.0001f,Dot(ab,ab)),0.f,1.f);
    return Length(p-(start+ab*s));
}
// What a blast does to a man in the open, soldier or neighbour: none, or the impulse
// (t m/s) of an exposed mass, outward and up as the ground under it breaks.
bool Shove(V centre,const Fracture::Impact& hit,float exposure,U salt,V& impulse){
    const float force=std::sqrt(exposure);
    const V d=centre-hit.contact;
    const V radial=Unit(d+hit.travel*std::max(0.f,1.5f-Length(d)));
    const float speed=(23.f+2.9f*std::sqrt(hit.carve.radii.x))*force;
    if(!(speed>2.6f))return false;
    impulse=Unit(radial+Up*(.48f+.22f*Random(salt^hit.sequence)))*(.091f*speed);
    return true;
}
// Distance to the first point on the upright capsule, including an origin
// already inside it. A projectile may cross a whole rank in one frame.
bool Intersect(V o,V d,V a,V b,float r,float& hit,V& normal){
    const V q=o-a;
    const float h=b.y-a.y;
    const float rr=r*r;
    const V flat=Flat(q);
    float t=hit;
    const float y=std::clamp(q.y,0.f,h);
    if(Dot(flat,flat)+(y-q.y)*(y-q.y)<=rr)t=0;
    else {
        const float aa=Dot(Flat(d),d),bb=Dot(flat,d),cc=Dot(flat,flat)-rr;
        const float disc=bb*bb-aa*cc;
        if(aa>1.e-7f&&disc>=0){
            const float s=(-bb-std::sqrt(disc))/aa;
            if(s>=0&&s<t&&q.y+s*d.y>=0&&q.y+s*d.y<=h)t=s;
        }
        for(auto c:{a,b}){
            const V delta=o-c;
            const float beta=Dot(delta,d),inside=beta*beta-Dot(delta,delta)+rr;
            if(beta>=0||inside<0)continue;
            const float s=-beta-std::sqrt(inside);
            if(s>=0&&s<t)t=s;
        }
    }
    if(t>=hit)return false;
    hit=t;
    const auto p=q+d*t;
    normal=t>0?Unit(p-Up*std::clamp(p.y,0.f,h)):d*-1.f;
    return true;
}
} // namespace SkyBattle

V Battle::Centre(U i)const{return actors[i].p+Up*(i>=Troops?giantAimHeight:1.07f);}

bool Battle::Survey(const Matter& m,const Plan& plan){
    survey.clear();
    // Golden avenue. Keep the shoulder camera, both avatars and the first
    // sightline clear even if a later city revision raises a terrace.
    start={15,270,-375};
    for(U n=0;n<40;++n,start.y+=8){
        throne=start+V{giantShoulder,5.f,100.f};
        auto free=[&](V p){
            return p.y>m.land.Sample(p.x,p.z)+1.f&&
                !m.Trace(p+Up*giantMid,Up,.1f,giantHalf).Found();
        };
        if(!free(start)||!free(throne))continue;
        const V camera=start+V{giantShoulder,giantFocus,-giantRetreat};
        const V through=throne+Up*giantAimHeight-camera;
        if(m.Trace(camera,Unit(through),Length(through),{.8f,.8f,.8f},true).Found())continue;
        return PlaceArchers(m,plan,start,survey)&&survey.size()==Troops;
    }
    return false;
}
void Battle::Arrange(const Matter& world,V origin,float& yaw,float& pitch){
    // Survey selects the permanent roof formations only. The player may
    // have walked away from the avenue by the time they choose to fight.
    start=origin;
    float best=1.e9f,heading=yaw;
    for(float offset:{0.f,.4f,-.4f,.9f,-.9f,1.55f,-1.55f,2.3f,-2.3f,3.14159265f}){
        const float a=yaw+offset;
        const V f{std::sin(a),0,std::cos(a)},r{f.z,0,-f.x};
        for(float range:{100.f,70.f,43.f}){
            V p=start+f*range+r*giantShoulder;
            if(std::abs(p.x)>1420||std::abs(p.z)>1420)continue;
            p.y=std::max(start.y+5.f,world.land.Sample(p.x,p.z)+3.f);
            p.y=world.ClearHeight(p,giantHalf);
            const V from=start+Up*giantPivot,to=p+Up*giantAimHeight-from;
            const bool blocked=world.Trace(from,Unit(to),Length(to),{.45f,.45f,.45f},true,false).Found();
            const float score=(blocked?2000.f:0.f)+std::abs(offset)*50.f+.3f*(100.f-range)+p.y-start.y;
            if(score<best){best=score;throne=p;heading=a;}
        }
    }
    yaw=heading;
    pitch=std::atan2(throne.y+giantAimHeight-start.y-giantFocus,Dot(throne-start,V{std::sin(yaw),0,std::cos(yaw)}));
}
void Battle::Reset(Play& g){
    using namespace SkyBattle;
    shots.clear();arrows.clear();deity={};view.fill({});
    deity.scale=giantScale;
    outcome=0;
    if(!active)return;
    if(survey.size()!=Troops){active=false;g.hud.failed=true;return;}
    shots.reserve(Troops*3);arrows.reserve(Troops*3);
    data={};actors.fill({});divineDir=divineAim={};
    strategy=volleyId=rushId=0;tracked=None;living=Troops;
    round=g.generation;
    ending=elapsed=power=since=nextLog=divineWave=divineRam=divineRelease=warning=0;
    delay=2.45f;nextVolley=1.18f;
    for(U i=0;i<Troops;++i){
        auto& a=actors[i];
        a.p=survey[i].foot;a.tile=survey[i].tile;
        a.f=Unit(Flat(start-a.p));
        if(XZ(a.f)<.01f)a.f={0,0,1};
        a.hp=a.maximum=65.f+10.f*Random(i);
        a.mass=.078f+.027f*Random(i+8913);
    }
    companies.fill({});
    for(U j=0;j<companyCount;++j){
        auto& c=companies[j];
        const auto i=j*companySize;
        c.centre=(actors[i].p+actors[i+companySize-1].p)*.5f;
        c.axis=Unit(actors[i+1].p-actors[i].p);
    }
    auto& lord=actors[Lord];
    lord.hp=lord.maximum=10000.f;lord.p=start;lord.f={std::sin(g.yaw),0,std::cos(g.yaw)};
    auto& god=actors[Deity];
    god.hp=god.maximum=6200.f;god.p=throne;god.f=Unit(Flat(start-throne));
    deity.foot={throne.x,throne.y,throne.z};deity.yaw=std::atan2(god.f.x,god.f.z);
    g.hud.battle.active=true;
    std::printf("[CrownBattle] start=%u lords=1 deities=1 archers=%u startFoot=%.1f,%.1f,%.1f\n",
        round,living,start.x,start.y,start.z);
    // Advance publishes the first HUD and army pose after Camera is updated.
}
void Battle::Guide(Play& g,float dt,bool seek){
    using namespace SkyBattle;
    if(!seek){tracked=None;return;}
    if(!Alive(tracked)||actors[tracked].airborne){
        // Retain a particular living guard throughout the windup. Prefer
        // an exposed perch near the player and close to the reticle.
        tracked=None;
        float best=1.e10f;
        for(U i=0;i<Troops;++i){
            if(!Alive(i)||actors[i].airborne)continue;
            const V d=Centre(i)-g.eye;
            const float r=Length(d);
            const float inner=Length(actors[i].p-companies[i/companySize].centre);
            const float score=r*(1.58f-.58f*Dot(g.look,Unit(d)))+inner*2.1f;
            if(score>=best)continue;
            const V ray=Unit(d);
            const float occlusion=g.matter.Trace(g.eye,ray,r,{},true,false).Found()?3.1f:1.f;
            if(score*occlusion<best){best=score*occlusion;tracked=i;}
        }
        if(tracked==None&&Alive(Deity))tracked=Deity;
    }
    if(!Alive(tracked))return;
    const V d=Centre(tracked)-g.foot;
    const float horizontal=XZ(d),shoulder=std::min(giantShoulder,.95f*horizontal);
    const float yaw=std::atan2(d.x,d.z)-std::asin(shoulder/std::max(.01f,horizontal));
    const float pitch=std::atan2(d.y-giantFocus,std::sqrt(std::max(.05f,horizontal*horizontal-shoulder*shoulder)));
    g.yaw+=std::remainder(yaw-g.yaw,6.2831853f)*Blend(dt,10.f);
    g.pitch+=(std::clamp(pitch,-1.425f,1.305f)-g.pitch)*Blend(dt,10.f);
}
void Battle::Aim(Hit& h,V o,V d,float expand,bool guard)const{
    using namespace SkyBattle;
    for(U i=0;i<Count;++i){
        if((i==Lord)!=guard||!Alive(i))continue;
        const bool leader=i>=Troops;
        const V root=actors[i].p;
        const V lo=root+Up*(leader?giantLow:.38f),hi=root+Up*(leader?giantHigh:1.49f);
        const float r=(leader?giantRadius:.39f)+expand;
        if(!Intersect(o,d,lo,hi,r,h.distance,h.normal))continue;
        h.point=o+d*h.distance;h.travel=d;h.tile=None;h.body=0;h.surface=false;h.combatant=i;
    }
}



void Battle::Harm(Play& g,U i,float amount){
    if(!Alive(i)||Finished()||!(amount>0))return;
    auto& a=actors[i];
    const float paid=std::min(amount,a.hp);
    a.hp-=paid;
    a.flash=.18f;
    auto& hud=g.hud.battle;
    if(i==Lord)hud.wound=std::max(hud.wound,std::min(.65f,.09f+paid*.0015f));
    else hud.scored=.23f;
    if(a.hp>0)return;
    a.draw=a.death=0;
    if(i<Troops){
        --living;
        auto& c=companies[i/companySize];
        if(!--c.members)--data.formations;
        auto& hero=actors[Lord];
        if(hero.hp>0){
            const float regain=std::min(7.f,hero.maximum-hero.hp);
            hero.hp+=regain;data.restored+=regain;
        }
    }else std::printf("[CrownBattle] down=%u t=%.3f\n",i,elapsed);
}

void Battle::Toss(Play& g,U i,V impulse,bool loss){
    auto& a=actors[i];
    // A dead archer still has mass. The previous flight body receives a
    // second impulse in place rather than jumping to its last drawing pose.
    if(!g.device.LaunchActor(i,a.p,impulse,a.mass)){
        std::printf("[CrownBattle] missing body row=%u\n",i);
        g.hud.failed=true;
        return;
    }
    if(!a.airborne){
        a.flight=0;a.apex=a.origin=a.p.y;
        ++data.air;
        if(loss)++data.dropped;else ++data.launched;
        data.peakAir=std::max(data.peakAir,data.air);
    }
    a.airborne=a.physical=true;a.rest=a.landing=a.draw=a.death=0;
    a.tile=None;
    a.v=a.v+impulse*(1.f/a.mass);
    if(data.launched+data.dropped<=6)
        std::printf("[CrownLift] row=%u edit=%u lost=%d mass=%.4f foot=%.2f,%.2f,%.2f v=%.2f,%.2f,%.2f hp=%.1f\n",
            i,g.sequence,int(loss),a.mass,a.p.x,a.p.y,a.p.z,a.v.x,a.v.y,a.v.z,a.hp);
}
void Battle::Sync(Play& g,U i,float dt){
    using namespace SkyBattle;
    auto& a=actors[i];
    if(!a.airborne&&!Alive(i)){
        a.death+=dt;
        if(a.death>=vanish){
            if(a.physical){g.device.LandActor(i);a.physical=false;}
            return;
        }
    }
    a.landing=Decay(a.landing,dt);
    if(!a.physical){
        // Probe inside this exact patch, never the height of another floor.
        const bool fixed=a.tile!=None?
            g.matter.contact[a.tile].volume.Occupied(a.p-Up*.05f):
            std::abs(g.matter.land.Sample(a.p.x,a.p.z)-a.p.y)<.08f;
        if(!fixed)Toss(g,i,{},true);
        return;
    }
    bool supported=false;
    if(!g.device.ActorFlight(i,a.p,a.v,supported)){
        std::printf("[CrownBattle] lost body row=%u\n",i);
        g.hud.failed=true;
        return;
    }
    if(!a.airborne){
        // A soldier standing on a loose slab is still solver-owned. If
        // it falls again, leave the recovery pose immediately.
        if(!supported||a.v.y<-2.f)Toss(g,i,{},true);
        return;
    }
    a.flight+=dt;
    a.apex=std::max(a.apex,a.p.y);
    data.rise=std::max(data.rise,a.apex-a.origin);
    data.vertical=std::max(data.vertical,a.v.y);
    const bool steady=supported&&std::abs(a.v.y)<1.4f&&XZ(a.v)<3.25f;
    a.rest=steady?a.rest+dt:0.f;
    // Only a supporting solver contact can end flight. A side strike
    // or the velocity zero at the top of the arc is not a landing.
    const bool outside=a.p.y<g.matter.land.lower.y-48.f||std::max(std::abs(a.p.x),std::abs(a.p.z))>1550;
    if(!outside&&a.rest<.07f)return;
    const float fall=std::max(0.f,a.apex-a.p.y);
    if(outside||fall>4.f)Harm(g,i,outside?a.hp:(fall-4.f)*4.5f);
    a.airborne=false;a.landing=recover;a.death=0;
    --data.air;
    ++data.landed;
    if(!Alive(i))++data.deadAir;
    const auto base=g.matter.Trace(a.p+Up*.23f,Up*-1.f,.48f,{},true,false);
    if(outside||(base.Found()&&base.normal.y>.55f&&std::abs(base.point.y-a.p.y)<.11f)){
        g.device.LandActor(i);a.physical=false;a.v={};
        if(base.Found()&&std::abs(base.point.y-a.p.y)<.11f){a.p=base.point;a.tile=base.tile;}
        if(outside)a.death=vanish;
    }
    if(data.landed<=6)
        std::printf("[CrownLand] row=%u fall=%.2f flight=%.3f foot=%.2f,%.2f,%.2f live=%u supported=%u outside=%u\n",
            i,fall,a.flight,a.p.x,a.p.y,a.p.z,U(Alive(i)),U(supported),U(outside));
}
void Battle::Impact(Play& g,const Fracture::Impact& hit,U type,bool divine,U direct,Fracture::PressureField field){
    using namespace SkyBattle;
    const float radius=hit.carve.radii.x;
    const bool ram=type==U(Type::Charge);
    if(Finished()||!(radius>0))return;
    U lifted=0;
    for(U i=0;i<Count;++i){
        if((i>=Troops&&(i==Lord)!=divine)||(!Alive(i)&&(i>=Troops||actors[i].death>=vanish)))continue;
        auto& a=actors[i];
        if(ram&&a.rush==(divine?data.plunges:rushId))continue;
        const bool large=i>=Troops;
        const V spine=a.p+Up*std::clamp(hit.contact.y-a.p.y,large?giantLow:.38f,large?giantHigh:1.49f);
        const V off=spine-hit.contact;
        const float edge=std::max(0.f,Length(off)-(large?giantRadius:.39f));
        if(edge>=radius&&i!=direct)continue;
        const float exposure=i==direct?1.f:hit.radial?field.Sample(off):1.f-edge/radius;
        if(exposure<=.002f)continue;
        const float force=std::sqrt(exposure);
        if(large){
            if(divine)++data.divineHits;else ++data.playerHits;
            Harm(g,i,(125.f+7.65f*radius)*force);
        }else{
            V impulse;
            if(Shove(Centre(i),hit,exposure,i,impulse)){
                // The solver subsequently owns gravity, friction and debris impacts.
                Toss(g,i,impulse);
                ++lifted;
            }
            // A divine blast can dislodge guards with the masonry but
            // never deals direct friendly damage.
            if(!divine)Harm(g,i,(54.f+1.37f*radius)*force);
        }
    }
    if(lifted)std::printf("[CrownBurst] edit=%u t=%.3f radius=%.2f launched=%u alive=%u\n",
        hit.sequence,elapsed,radius,lifted,living);
}
void Battle::Charge(Play& g,V from,V to,bool divine,bool begin){
    using namespace SkyBattle;
    if(begin){
        if(divine)++data.plunges;
        else ++rushId;
    }
    for(U i=0;i<Count;++i){
        auto& a=actors[i];
        if(!Alive(i)||(i==Lord)!=divine||a.rush==(divine?data.plunges:rushId))continue;
        const bool big=i>=Troops;
        const auto p=Centre(i);
        if(Gap(p,from+Up*giantMid,to+Up*giantMid)>(big?giantMid+giantRadius:giantMid+1.1f))continue;
        if(Gap(Flat(p),Flat(from),Flat(to))>(big?2.f*giantRadius:giantWidth+1.8f))continue;
        a.rush=divine?data.plunges:rushId;
        if(!big)Toss(g,i,Unit(Unit(to-from)+Up*.63f)*3.9f);
        Harm(g,i,big?389.f:162.f);
    }
}

// The first companies on the grand crossing fire together. Thereafter
// neighbouring roof lines answer in turn. Camera motion never rearranges
// the sequence or changes any point already chosen at the start of a draw.
void Battle::Order(){
    using namespace SkyBattle;
    ++volleyId;
    std::array<bool,companyCount> booked{};
    for(U wave=0;wave<companyCount/companiesPerWave;++wave){
        U anchor=0;
        while(booked[anchor])++anchor;
        std::array<U,companiesPerWave> selected{},leaders{};
        const V p=companies[anchor].centre;
        for(U lane=0;lane<companiesPerWave;++lane){
            float best=1.e10f;
            U chosen=None;
            for(U j=0;j<companyCount;++j)if(!booked[j]){
                const float cost=Length(companies[j].centre-p);
                if(cost<best){best=cost;chosen=j;}
            }
            booked[chosen]=true;
            selected[lane]=chosen;
        }
        // One continuous bridge front stays simultaneous. Independent
        // rooftops take turns within the beat, near to far, so opposing
        // lines don't all cross the player in the same instant.
        const V target=Centre(Lord);
        std::sort(selected.begin(),selected.end(),[&](U a,U b){
            return Length(companies[a].centre-target)<Length(companies[b].centre-target);
        });
        U rows=0;
        for(U j:selected){
            auto& c=companies[j];
            c.order=wave;
            c.round=volleyId;
            U r=0;
            for(;r<rows;++r){
                const auto& lead=companies[leaders[r]];
                const V diff=c.centre-lead.centre;
                if(std::abs(Dot(c.axis,lead.axis))>=.99f&&
                   Length(diff-lead.axis*Dot(diff,lead.axis))<=5.f)break;
            }
            if(r==rows)leaders[rows++]=j;
            c.row=r;
        }
        constexpr float rowGap=.22f;
        for(U j:selected){
            auto& c=companies[j];
            const float ahead=wave?.5f*(rows-1):0.f;
            c.delay=wave*waveGap+rowGap*(float(c.row)-ahead);
        }
    }
    nextVolley+=volleyPeriod;
}
// Choose one strip across the torso and both flanks at draw time.
// Adjacent companies divide it in order. Projecting their bridge spacing
// all the way to the target used to send the wings far past the player.
bool Battle::Sight(const Matter& world,U j){
    using namespace SkyBattle;
    auto& c=companies[j];
    if(!c.members)return false;
    V origin{};
    U count=0,before=0;
    for(const auto& other:companies){
        if(other.order!=c.order||other.row!=c.row||!other.members)continue;
        const float offset=Dot(other.centre-c.centre,c.axis);
        origin=origin+other.centre;
        ++count;
        if(offset<-.01f)++before;
    }
    if(!count)return false;
    origin=origin*(1.f/count);
    const U key=volleyId*6971u+c.order*797u;
    const V centre=Centre(Lord)+Up*(1.8f*Random(key)-.9f);
    const V axis=centre-origin;
    const float range=Length(axis),distance=XZ(axis);
    c.lateral=distance>.01f?Unit(V{axis.z,0,-axis.x}):c.axis;
    if(Dot(c.lateral,c.axis)<0)c.lateral=c.lateral*-1.f;
    const float half=std::clamp(15.f+.012f*range+1.75f*(count-1),16.f,25.f);
    c.pitch=2.f*half/(count*companySize);
    const float offset=(float(before)-.5f*(count-1))*companySize*c.pitch;
    c.aim=centre+c.lateral*(offset+2.4f*Random(key+41u)-1.2f);
    c.travel=std::max(1.25f+.00032f*range,range/560.f);
    const float low=std::clamp(.136f*distance+.28f*std::max(0.f,-axis.y),4.f,252.f);

    // Look over the parapet once per draw. Sample living guards from
    // three parts of the row. Per-frame sweeps still decide every hit.
    U probes[3]{None,None,None},samples=0;
    for(U k=0;k<companySize;++k){
        const U i=j*companySize+k,band=k*3/companySize;
        const auto& a=actors[i];
        if(!Alive(i)||a.airborne||a.landing>0)continue;
        const int mid=int((2*band+1)*companySize/6);
        auto& p=probes[band];
        if(p==None){p=k;++samples;}
        else if(std::abs(int(k)-mid)<std::abs(int(p)-mid))p=k;
    }
    if(!samples)return false;
    auto clear=[&](U k,float lift){
        const V foot=actors[j*companySize+k].p;
        const V to=c.Target(k);
        const V from=foot+Up*1.39f+Unit(Flat(to-foot))*.43f;
        const V delta=to-from;
        V prev=from;
        constexpr U slices=16;
        for(U q=1;q<=slices;++q){
            const V next=Arc(from,delta,lift,float(q)/slices);
            const V step=next-prev;
            const float len=Length(step);
            if(len>.0001f&&world.Trace(prev,step*(1.f/len),len,{},true,false).Found())return false;
            prev=next;
        }
        return true;
    };
    U best=0;
    c.lift=low;
    for(float lift:{low,low+std::min(96.f,6.f+.13f*distance),low+std::min(200.f,14.f+.32f*distance)}){
        U open=0;
        for(U k:probes)if(k!=None&&clear(k,lift))++open;
        if(open>best){best=open;c.lift=lift;}
        if(best==samples)break;
    }
    if(!best){++data.masked;return false;}
    if(c.lift>low){
        ++data.raised;
        c.travel*=std::sqrt(c.lift/low);
    }
    return true;
}
void Battle::Archers(Play& g,float dt){
    using namespace SkyBattle;
    if(elapsed>=nextVolley&&Alive(Lord))Order();
    const auto& hero=actors[Lord];
    for(U j=0;j<companyCount;++j){
        auto& c=companies[j];
        c.delay=Decay(c.delay,dt);
        const bool due=c.round&&!c.delay;
        const bool signal=due&&Alive(Lord)&&Sight(g.matter,j);
        if(due){
            c.round=0;c.ready=0;c.released=0;c.drawAt=elapsed;c.firstShot=c.lastShot=0;
        }
        U pending=0;
        const U seed=volleyId*23761u+j*1033u;
        for(U k=0;k<companySize;++k){
            const U i=j*companySize+k;
            auto& a=actors[i];
            Sync(g,i,dt);
            if(!Alive(i)||a.airborne||a.landing>0||!Alive(Lord))continue;
            a.flash=Decay(a.flash,dt);
            const V toward=Flat((signal||a.draw?c.Target(k):hero.p)-a.p);
            if(XZ(toward)>.01f)a.f=Unit(toward);
            if(signal){
                // Small correlated differences in when neighbours raise
                // their bows. The clip releases at the usual authored frame.
                const float lag=.052f*Random(seed+61u)+.071f*Random(seed+k/5)+.043f*Random(seed+11u+k);
                a.draw=-.0001f-lag;a.fired=false;++c.ready;
            }
            if(!a.draw)continue;
            a.draw+=dt;
            if(!a.draw)a.draw=.0001f;
            if(!a.fired&&a.draw>=wind){
                Shoot(i);
                a.fired=true;
                if(!c.released)c.firstShot=elapsed;
                c.lastShot=elapsed;++c.released;
            }
            if(!a.fired)++pending;
            if(a.draw>=shootCycle)a.draw=0;
        }
        if(c.ready&&!pending){
            if(volleyId==1||c.released!=c.ready||j==0)
                std::printf("[CrownSalvo] t=%.3f cycle=%u wave=%u squad=%u ready=%u shots=%u arc=%.1f flight=%.3f "
                    "delayMs=%.2f spanMs=%.2f fixed=%.1f,%.1f,%.1f playerNow=%.1f,%.1f,%.1f pitch=%.3f\n",
                    elapsed,volleyId,c.order,j,c.ready,c.released,c.lift,c.travel,
                    c.released?1000.f*(c.firstShot-c.drawAt):0.f,1000.f*(c.lastShot-c.firstShot),c.aim.x,c.aim.y,c.aim.z,
                    hero.p.x,hero.p.y,hero.p.z,c.pitch);
            c.ready=0;
        }
    }
}
void Battle::Shoot(U i){
    const auto& c=companies[i/companySize];
    const auto& a=actors[i];
    const V from=a.p+Up*1.39f+a.f*.43f;
    // Only these release-time values survive. Rain samples a fixed arc.
    shots.push_back({from,c.Target(i%companySize)-from,from,0,c.travel,c.lift,.5f,volleyId==1&&c.order==0});
    ++data.shots;
}
void Battle::Rain(Play& g,float dt){
    using namespace SkyBattle;
    arrows.clear();
    const auto& lord=actors[Lord];
    size_t kept=0;
    for(auto& s:shots){
        if(s.age>s.duration+.40f)continue;
        const V old=s.head;
        s.age+=dt;
        const float u=s.age/s.duration;
        auto arc=[&](float t){return Arc(s.from,s.delta,s.lift,t);};
        s.head=arc(u);
        const V step=s.head-old;
        const float length=Length(step);
        if(length>.00001f){
            const V dir=step*(1.f/length);
            // Stems, masonry and the current height field stop a shot.
            // Do not visit every decorative crown of every tree per arrow.
            auto wall=g.matter.Trace(old,dir,length,{},true,false);
            if(Length(old-lord.p)<80.f&&g.device.CastDebris(old,dir,{},wall.distance,wall.normal,wall.body,0))
                wall.point=old+dir*wall.distance;
            float reach=wall.distance;
            V normal{};
            if(Alive(Lord)&&Intersect(old,dir,lord.p+Up*giantLow,lord.p+Up*giantHigh,giantRadius,reach,normal)){
                const float paid=std::min(2.5f,lord.hp);
                Harm(g,Lord,paid);
                ++data.hits;data.arrowDamage+=paid;
                if(s.opening)++data.openingHits;
                continue;
            }
            if(wall.Found()){++data.stopped;continue;}
        }
        const float derivative=Length(s.delta+Up*(4.f*s.lift*(1.f-2.f*u)));
        const float speed=derivative/s.duration;
        const float tailLength=std::clamp(7.f+.047f*speed,8.f,24.f);
        const V tail=arc(std::max(0.f,u-tailLength/std::max(.1f,derivative)));
        arrows.push_back({{s.head.x,s.head.y,s.head.z},{tail.x,tail.y,tail.z},speed,s.glow});
        shots[kept++]=s;
    }
    shots.resize(kept);
    data.peak=std::max(data.peak,U(kept));
}

void Battle::God(Play& g,float dt){
    using namespace SkyBattle;
    if(!Alive(Deity)){deity.charge=0;warning=0;return;}
    auto& god=actors[Deity];
    const auto& hero=actors[Lord];
    const V toward=hero.p-god.p;
    const float range=Length(toward);
    const float horizontal=XZ(toward);
    delay=Decay(delay,dt);divineRelease=Decay(divineRelease,dt);
    auto turn=[&](V point){
        if(XZ(point-god.p)>.01f)god.f=Unit(Flat(point-god.p));
        deity.yaw=std::atan2(god.f.x,god.f.z);
        deity.pitch=std::clamp(std::atan2(point.y-Centre(Deity).y,std::max(1.f,XZ(point-god.p))),-.86f,.93f);
    };
    if(!power&&!divineRam&&!divineWave&&!divineRelease){
        turn(Centre(Lord));
        if(!delay){
            divineAim=Centre(Lord);
            if(range<23.f){
                divineWave=.78f;delay=3.75f;
            }else if(strategy%3==2&&range<80.f){
                divineRam=duration;divineDir=Unit(toward);delay=3.15f;
            }else{
                power=.001f;since=0;delay=3.55f;
            }
            ++strategy;
        }
    }
    const V before=god.p;
    const V line=horizontal>.1f?Unit(Flat(toward)):god.f;
    const V side={line.z,0,-line.x};
    V move=line*std::clamp((horizontal-49.f)*1.37f,-17.f,99.f)+side*(13.f*std::sin(elapsed*.64f));
    move.y=std::clamp((toward.y+5.f+4.f*std::cos(elapsed))*.84f,-50.f,57.f);
    if(elapsed<1.85f)move={};
    if(divineWave||power)move=Limit(move,4.f);
    if(divineRam)move=divineDir*rushSpeed;
    const float step=divineRam?std::min(dt,divineRam):dt;
    V p=before+move*step;
    p.x=std::clamp(p.x,-1420.f,1420.f);p.z=std::clamp(p.z,-1420.f,1420.f);
    p.y=std::clamp(p.y,g.matter.land.Sample(p.x,p.z)+.12f,1510.f);
    const V path=p-before;
    if(Length(path)>.0001f){
        const V half=sweepHalf,root=before+Up*giantMid;
        auto hit=g.matter.Trace(root,Unit(path),Length(path),half);
        if(hit.Found()){
            p=before+Unit(path)*std::max(0.f,hit.distance-.03f);
            if(divineRam){
                hit.point=hit.point-V{hit.normal.x*half.x,hit.normal.y*half.y,hit.normal.z*half.z};
                g.Burst(hit,rushRadius,Type::Charge,true);divineRam=step;
            }
            else if(hit.normal.y<.45f){
                const auto above=g.matter.Trace(root,Up,step*38.f+.08f,half);
                p=before+Up*std::max(0.f,above.distance-.08f);
            }
        }
    }
    god.p=p;god.v=(p-before)*(1.f/std::max(.0001f,dt));
    if(divineRam){
        Charge(g,before,p,true,divineRam==duration);
        divineRam=Decay(divineRam,dt);
    }
    if(divineWave>.48f&&divineWave-dt<=.48f){
        Hit h;h.point=p+god.f*(4.66f*deity.scale);h.normal=Up;h.travel=god.f;
        g.Burst(h,waveRadius*(40.f/53.f),Type::Wave,true);
    }
    divineWave=Decay(divineWave,dt);
    deity.foot={p.x,p.y,p.z};deity.clock=elapsed;
    deity.forward=std::clamp(Dot(god.v,god.f)/14.f,-1.f,1.f);
    deity.lateral=std::clamp(Dot(god.v,V{god.f.z,0,-god.f.x})/14.f,-1.f,1.f);
    deity.rise=std::clamp(god.v.y/14.f,-1.f,1.f);
    deity.ram=std::min(1.f,std::min((duration-divineRam)*9.f,divineRam*4.3f));
    deity.pulse=divineWave/.78f;
    if(power>0){
        since+=dt;
        const float windup=strategy%4==0?1.84f:1.22f;
        if(since<windup-.43f)divineAim=Centre(Lord);
        turn(divineAim);
        warning=std::min(1.f,since/windup);
        power=std::max(.001f,std::min(1.f,since/windup)*(windup>1.5f?1.54f:.96f));
        deity.charge=std::min(1.f,power);
        if(since>=windup){
            const V hand=From(CastingPoint(deity));
            const V start=p+Up*(9.f*deity.scale),lip=hand-start;
            auto h=g.Trace(start,Unit(lip),Length(lip),{.24f,.24f,.24f});
            Aim(h,start,Unit(lip),.24f,true);
            if(h.Found())g.Burst(h,BlastRadius(power),Type::Orb,true);
            else g.bolts.push_back({hand,Unit(divineAim-hand),426.f+112.f*power,power,viewRange,BlastRadius(power),0,true});
            ++data.casts;power=warning=0;divineRelease=.48f;
        }
    }else if(!divineRelease)deity.charge=0;
    deity.release=divineRelease/.48f;
}



void Battle::Advance(Play& g,float dt){
    elapsed+=dt;
    actors[Lord].p=g.foot;actors[Lord].v=g.speed;
    g.hud.battle.scored=Decay(g.hud.battle.scored,dt);
    g.hud.battle.wound=Decay(g.hud.battle.wound,dt);
    if(Alive(Lord))God(g,dt);
    Archers(g,dt);
    Rain(g,dt);
    if(!Alive(Lord))outcome=2;
    else if(!Alive(Deity)&&!living){
        ending+=dt;
        if(ending>.8f&&(!data.air||ending>6.f))outcome=1;
    }
    Status(g);
}

void Battle::Status(Play& g){
    using namespace SkyBattle;
    auto& hud=g.hud.battle;
    hud.alive=living;hud.airborne=data.air;hud.arrows=U(arrows.size());
    U closest=None;
    float nearest=1.e10f;
    for(U i=0;i<Troops;++i){
        const auto& a=actors[i];
        SoldierView& v=view[i];
        v.foot={a.p.x,a.p.y,a.p.z};v.facing={a.f.x,a.f.z};
        v.hp=a.hp;v.maxHp=a.maximum;v.deadTime=a.death;
        v.actionTime=std::max(0.f,a.draw);v.actionDuration=a.draw>0?shootCycle:0;v.hitFlash=a.flash;
        v.airborne=a.airborne;v.airVelocity={a.v.x,a.v.y,a.v.z};
        v.airTime=a.flight;v.landingTime=a.landing;
        if(!Alive(Deity)&&Alive(i)){
            const float r=Length(a.p-g.foot);
            if(r<nearest){closest=i;nearest=r;}
        }
    }
    hud.wait=std::max(0.f,nextVolley+wind-elapsed);
    hud.life[0]=actors[Lord].hp/actors[Lord].maximum;
    hud.life[1]=actors[Deity].hp/actors[Deity].maximum;
    hud.warning=warning;hud.aimed=g.focus.combatant!=None;
    hud.tracking=Alive(tracked);
    const U target=hud.tracking?tracked:Alive(Deity)?Deity:closest;
    hud.guardTarget=target<Troops;
    hud.companies=data.formations;
    hud.inCompany=hud.guardTarget?companies[target/companySize].members:0;
    hud.range=Alive(target)?Length(Centre(target)-g.foot):0;
    const V delta=Alive(target)?actors[target].p+Up*(hud.guardTarget?2.4f:19.f)-g.eye:V{};
    const V right=Unit(V{g.look.z,0,-g.look.x});
    const V up=V{-right.z*g.look.y,XZ(g.look),right.x*g.look.y};
    hud.beacon={Dot(delta,right),Dot(delta,up),Dot(delta,g.look)};
    hud.outcome=outcome;
    if(elapsed>=nextLog||outcome){
        Log(g);nextLog=std::floor(elapsed)+1.f;
    }
}
void Battle::Log(const Play& g)const{
    const auto& god=actors[Deity];
    std::printf("[CrownBattle] generation=%u t=%.2f alive=%u hp=%.1f,%.1f god=%.1f,%.1f,%.1f aim=%u "
        "track=%u range=%.1f casts=%u divineHits=%u playerHits=%u rush=%u outcome=%u\n",
        round,elapsed,living,actors[Lord].hp,god.hp,god.p.x,god.p.y,god.p.z,g.focus.combatant,
        tracked,g.hud.battle.range,data.casts,data.divineHits,data.playerHits,data.plunges,outcome);
    std::printf("[CrownRain] t=%.2f volley=%u shots=%u hits=%u stopped=%u flying=%zu peak=%u "
        "squads=%u damage=%.1f healed=%.1f launched=%u dropped=%u landed=%u "
        "deadOnLanding=%u air=%u peakAir=%u rise=%.1f up=%.1f openingHits=%u raised=%u masked=%u\n",
        elapsed,volleyId,data.shots,data.hits,data.stopped,shots.size(),data.peak,data.formations,
        data.arrowDamage,data.restored,data.launched,data.dropped,data.landed,data.deadAir,
        data.air,data.peakAir,data.rise,data.vertical,data.openingHits,data.raised,data.masked);
}
void Battle::Draw(Play&,RenderScene& scene)const{
    if(Alive(Deity))DrawDeity(scene,deity);
}
