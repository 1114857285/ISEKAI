// Offline only. Preserve the last living outfit and blend into a settled
// pose from this game's actual field recording. Never feed it back to ECS.
struct Aftermath {
    using Basis=DirectX::XMFLOAT4X4;
    using Body=std::unordered_map<uint32_t,Part>;
    std::vector<Body> poses;
    struct ActorState {
        Body last;
        Point position{};
        unsigned generation=0;
        bool seen=false,alive=false;
    };
    struct Fallen {
        unsigned actor{},life{};
        float since{},duration{};
        Point anchor{};
        std::vector<Part> start,rest;
    };
    std::vector<Fallen> remains;
    unsigned exchanges=0, between=0, frozen=0;
    bool started=false;
    std::unordered_map<unsigned,ActorState> saved;
    std::unordered_set<unsigned> unavailable;
    void learn(const std::filesystem::path& source){
        Stream input(source.c_str(),L"rb");
        Raw take;
        while(take.read(input,false)){
            if(take.h.seconds<40)continue;
            std::unordered_map<unsigned,Actor> dead;
            for(auto& a:take.soldiers)if(a.hp<=0&&a.position.y<.11f)dead.emplace(a.id,a);
            std::unordered_map<unsigned,Body> cast;
            for(auto p:take.parts){
                auto it=dead.find(p.actor);
                if(it==dead.end())continue;
                p.world._41-=it->second.position.x;
                p.world._42-=it->second.position.y;
                p.world._43-=it->second.position.z;
                cast[p.actor][p.id]=p;
            }
            for(const auto& actor:take.soldiers){
                auto it=cast.find(actor.id);
                if(it==cast.end())continue;
                Body& p=it->second;
                if(!p.count(4)||!p.count(14)||!p.count(17)||!p.count(1))continue;
                float h=p[4].world._42;
                if(h>.56f||h<.25f||fabsf(p[1].world._42-h)>.096f)continue;
                poses.push_back(p);
                if(poses.size()>=12)return;
            }
        }
        require(!poses.empty(),"Missing grounded pose references");
    }
    static bool bodyPart(unsigned id){
        return id<=17||(id>=60&&id<=63)||(id>=360&&id<=375);
    }
    // Close the lifetime before an arena slot is reused. A fall has its own
    // world-space endpoint; the next explosion, slot relocation or formation
    // update cannot modify any of its transforms, including the shadow.
    void fall(const ActorState& state,const Actor& a,float clock,bool city) {
        using namespace DirectX;
        Fallen f;
        f.actor=a.id;f.life=state.generation;f.since=clock;
        f.anchor=state.position;
        if(!city)f.anchor.y=.025f; // matches Warfront's flat .021m surface
        f.duration=.54f+std::min(.45f,std::max(0.f,state.position.y-f.anchor.y)*.13f);
        const auto& goal=poses[(a.id+state.generation*7)%poses.size()];
        // Turn the recorded torso about the vertical to match the last shoulder
        // line. The two arms, legs and head keep a common landing basis.
        auto yaw=[](const Body& body){
            auto& m=body.at(1).world;
            return atan2f(-m._13,m._11);
        };
        const auto spin=XMMatrixRotationY(yaw(state.last)-yaw(goal));
        float underside=100;
        for(auto& [k,source]:goal){
            auto it=state.last.find(k);
            if(it==state.last.end()||!bodyPart(k))continue;
            auto part=it->second;
            auto landing=XMLoadFloat4x4(&source.world)*spin;
            XMVECTOR s,r,p,d,q,t;
            if(!XMMatrixDecompose(&s,&r,&p,XMLoadFloat4x4(&part.world))||
                !XMMatrixDecompose(&d,&q,&t,landing))continue;
            f.start.push_back(part);
            XMStoreFloat4x4(&part.world,XMMatrixScalingFromVector(s)*XMMatrixRotationQuaternion(q)*
                XMMatrixTranslationFromVector(t));
            const auto& m=part.world;
            if(k<=17)underside=std::min(underside,m._42-.5f*(fabsf(m._12)+fabsf(m._22)+fabsf(m._32)));
            f.rest.push_back(part);
        }
        require(underside<2&&!f.start.empty(),"No compatible casualty pose");
        for(auto& piece:f.rest){
            auto& m=piece.world;
            m._41+=f.anchor.x;
            m._42+=f.anchor.y-underside;
            m._43+=f.anchor.z;
        }
        remains.push_back(std::move(f));
    }
    void pose(Raw& raw,const Fallen& f,bool firstSample){
        using namespace DirectX;
        float age=raw.h.seconds-f.since;
        float t=isekai::dawn::ease(age/f.duration);
        if(firstSample||age==0)
            raw.landingMarks.push_back({f.actor,f.actor,99,f.anchor,{0,1,0},age,0});
        if(t>=1){
            for(auto& part:f.rest)raw.retained.push_back({part,f.life});
            ++frozen;
            return;
        }
        for(size_t j=0;j<f.start.size();j++){
            Part piece=f.start[j];
            XMVECTOR size{},rotation{},pos{},dummy{},target{},xyz{};
            require(XMMatrixDecompose(&size,&rotation,&pos,XMLoadFloat4x4(&piece.world))&&
                XMMatrixDecompose(&dummy,&target,&xyz,XMLoadFloat4x4(&f.rest[j].world)),"Invalid fall basis");
            const auto q=XMQuaternionSlerp(rotation,target,t);
            // A bending arc, not a uniform shrink toward the ground.
            float elbow=XMVectorGetY(pos)-XMVectorGetY(xyz);
            auto at=XMVectorLerp(pos,xyz,t);
            at=XMVectorSetY(at,XMVectorGetY(at)+std::clamp(elbow,0.f,1.3f)*t*(1-t)*.68f);
            XMStoreFloat4x4(&piece.world,XMMatrixScalingFromVector(size)*XMMatrixRotationQuaternion(q)*
                XMMatrixTranslationFromVector(at));
            raw.retained.push_back({piece,f.life});
        }
    }
    void visit(Raw& raw,bool city,bool emit){
        raw.landingMarks.clear();
        raw.life.clear();
        raw.retained.clear();
        const float clock=raw.h.seconds;
        std::unordered_set<unsigned> died;
        for(auto& e:raw.hits)if(e.kind==2)died.insert(e.target);
        for(auto& a:raw.soldiers){
            auto& state=saved[a.id];
            const bool up=a.hp>0;
            // Health alone misses death + reuse between 15 Hz samples. Several
            // events can also describe one death; consume once per actor.
            bool skipped=state.seen&&state.alive&&up&&died.count(a.id);
            if(state.alive&&(!up||skipped)){
                if(state.last.count(1))fall(state,a,clock,city);
                else unavailable.insert(a.id);
            }
            if(up&&state.seen&&(!state.alive||skipped)){
                ++state.generation;
                if(emit){++exchanges;if(skipped)++between;}
            }
            if(!state.seen&&!up)unavailable.insert(a.id);
            state.seen=true;
            state.alive=up;
            state.position=a.position;
            state.last.clear();
            raw.life.emplace(a.id,state.generation);
        }
        raw.parts.erase(std::remove_if(raw.parts.begin(),raw.parts.end(),[&](auto& p){
            auto found=saved.find(p.actor);
            if(found==saved.end()||!found->second.alive)return true;
            if(bodyPart(p.id))found->second.last[p.id]=p;
            return false;
        }),raw.parts.end());
        if(!started){
            // Only bodies still present at cut-in plus deaths during this take.
            remains.erase(std::remove_if(remains.begin(),remains.end(),[&](const auto& f){
                return saved.at(f.actor).generation!=f.life&&(!emit||f.since!=clock);
            }),remains.end());
        }
        if(!emit)return;
        for(const auto& f:remains)pose(raw,f,!started);
        started=true;
    }
};
