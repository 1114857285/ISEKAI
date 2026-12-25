// AI_NAV_CROWN_SHOW (DX12_CROWN_SHOW, Play-Test.cmd show [n]). Films that the
// game plays by itself: a camera path and the hands of Play::Demo. No words on
// the picture: a film gets its captions afterwards, not from the game. Everything else that is seen is the simulation, live; X takes
// over at any time. 99: one after another. See ELEMENTS_CN.md.
struct Director {
    struct Key {float t;V eye,aim;};                 // from the middle of the station and the ground there
    struct Reel {
        U station,demo;float length;
        std::vector<Key> path;
        bool cut=false;                              // the banks of station 10 with a hole in the toe
        float loads=0;                               // from here on with the overlay of loads and heat (F4)
        U solver=0;                                  // 1 Jolt, 2 this game's own on the GPU; what they take goes to the log
    };
    std::vector<Reel> reels;
    // When the man of a film walks ahead, by the number of its script.
    bool walks=false;
    void Lead(Input& in) const {if(on&&walks)in.travel=1;}     // after BasinObserver::Update, which takes his hands off
    static bool Walks(U demo,float t){return demo==21&&((t>9&&t<14.f)||(t>25&&t<36));}
    static constexpr U films=14;                     // that follow each other; the rest are asked for by number
    U at=0;
    U since=0;
    // The two solvers on one collapse: ms of physics for each 1/90 s, blocks.
    float worst[2]={};U most=0;
    bool ready=false,on=false,all=false,asked=false;
    void Init(){
        const U wanted=Crown::TestBuild()?U(std::max(0.f,GetEnvironmentFloat(L"DX12_CROWN_SHOW",0))):0u;
        if(!wanted)return;
        reels={
        {12,1,20.5f,{{0,{-22,10,-76},{-43,-2,-41}},{9,{-27,7,-68},{-43,-2,-41}},{13,{-30,8,-66},{-41,-1,-41}},{20.5f,{-20,9,-70},{-41,-1,-40}}}},
        {12,2,23.f,{{0,{-2,9,4},{-30,6,44}},{12,{-9,7,14},{-30,3,41}},{23,{-14,6,17},{-30,3,40}}}},
        {12,3,12.f,{{0,{-16,8,-74},{-42,1,-42}},{7,{-20,6,-70},{-42,2,-42}},{12,{-14,8,-76},{-42,4,-42}}}},
        {12,4,17.f,{{0,{30,12,-62},{62,3,-26}},{8,{34,14,-58},{64,3,-24}},{17,{30,17,-52},{68,3,-22}}}},
        {12,13,19.f,{{0,{58,3.4f,-59},{62,5.2f,-43}},{12,{59,3.4f,-59},{64,5,-43}},{19,{56,6,-68},{66,4,-40}}}},
        {12,8,15.f,{{0,{40,12,-6},{17,9,26}},{7,{37,13,-4},{14,10,24}},{15,{30,13,-20},{-8,8,32}}}},
        {12,9,12.f,{{0,{-4,10,-80},{-42,4,-38}},{12,{-10,8,-76},{-40,6,-34}}}},
        {12,11,14.f,{{0,{-34,7,8},{-33,1.5f,27}},{7,{-37,5.5f,11},{-33,1.5f,27}},{14,{-32,5,12},{-33,1.2f,28}}}},
        {12,5,14.f,{{0,{4,4,-45},{0,4.5f,-20}},{14,{-3,2.6f,-40},{0,2.4f,-20}}}},
        {10,0,20.f,{{0,{0,46,-88},{0,3,0}},{7,{0,36,-66},{0,3,2}},{20,{0,33,-60},{0,2,4}}},true},
        {12,14,18.f,{{0,{47,14,-2},{29,8,42}},{9,{45,12,2},{29,7,42}},{18,{49,13,-4},{27,5,42}}},false,.1f},
        {4,0,16.f,{{0,{-52,26,-66},{0,6,-10}},{6,{-44,20,-44},{4,5,0}},{16,{-30,17,-34},{10,4,12}}}},
        {12,16,20.f,{{0,{35,6,1},{19,5,19}},{7.5f,{33,5,2},{19,5,19}},{20,{29,6,-2},{19,4.5f,20}}}},
        {12,20,95.f,{{0,{-66,24,40},{-30,7,66}},{16,{-65,22,50},{-30,6,65}},{28,{-62,20,56},{-31,5,63}},{40,{-55,15,56},{-31,4,60}},{95,{-50,12,54},{-31,4,60}}}},
        {6,15,12.f,{{0,{-26,62,-64},{-78,6,0}},{12,{-34,50,-52},{-80,4,0}}},false,0,1},
        {6,15,12.f,{{0,{-26,62,-64},{-78,6,0}},{12,{-34,50,-52},{-80,4,0}}},false,0,2},
        {12,21,36.f,{{0,{-48,11,53},{-30,3,62}},{9,{-42,7.5f,52},{-30,3,58}},{14,{-42,8.5f,53},{-30,3.5f,60}},{25,{-42,8.5f,53},{-30,3.5f,60}},{36,{-44,13,60},{-30,8.5f,72}}}},
        {6,22,60.f,{{0,{-22,56,-66},{-78,4,0}},{8,{-22,50,-70},{-76,2,-4}},{17,{-25,44,-66},{-75,2,-8}},{30,{-28,40,-62},{-75,2,-8}},{60,{-26,38,-58},{-76,0,-6}}}},
        {12,23,50.f,{{0,{-19,9,-74},{-42,1,-42}},{7,{-22,6,-68},{-42,0,-43}},{14,{-27,2.4f,-61},{-42,-.6f,-44}},{30,{-28,2.2f,-59},{-42,-1.4f,-45}},{50,{-24,6,-66},{-42,-2.2f,-44}}}},
        {12,25,56.f,{{0,{14,7,-44},{31,4,-24}},{12,{15,6.5f,-42},{31,4,-24}},{27,{14,7,-43},{31,4.5f,-24}},{33,{17,9,-47},{38,4,-24}},{56,{16,10,-48},{37,3.5f,-24}}}},
        {12,26,40.f,{{0,{16,7,-46},{38,4,-24}},{14,{14,6,-42},{36,4,-24}},{40,{15,7,-43},{32,3.5f,-24}}}},
        {12,24,40.f,{{0,{-31,8.2f,-62},{-42,4.4f,-43}},{6,{-33,6.0f,-55},{-42,4.4f,-43}},{13,{-34.5f,5.7f,-53},{-41,4.4f,-43}},{40,{-32,6.6f,-57},{-41,4.4f,-43}}}},
        {12,27,24.f,{{0,{46,11,-78},{66,2,-50}},{6,{48,9,-74},{66,1,-50}},{24,{47,10,-76},{65,1,-50}}}},
        {12,28,22.f,{{0,{6,6,-48},{21,5,-35}},{4,{7,6.5f,-47},{25,4,-29}},{6.5f,{6,6,-48},{21,6,-35}},{11,{7,6.5f,-47},{26,5,-29}},{13,{5,9,-50},{28,9,-24}},{22,{6,8.5f,-49},{28,4,-25}}}},
        {12,29,16.f,{{0,{64,15,5},{40,13,44}},{8,{61,14,8},{42,11,44}},{16,{56,13,8},{26,8,34}}}},
        {12,30,17.f,{{0,{64,15,5},{40,14,44}},{17,{60,14,3},{40,13,44}}}},
        {12,31,30.f,{{0,{-106,36,-176},{2,28,0}},{5,{-100,33,-170},{1,26,0}},{12,{-98,31,-166},{0,20,-8}},{30,{-80,26,-148},{0,16,-14}}}},
        {12,32,27.f,{{0,{-106,40,-170},{4,38,0}},{9,{-98,40,-160},{4,42,0}},{27,{-98,40,-160},{4,30,0}}}},
        };
        on=true;
        all=wanted>reels.size();
        at=all?wanted>100&&wanted<=100+reels.size()?wanted-101:0:wanted-1;     // 113: all of them from the 13th
        std::printf("[Show] %zu reels, %s %u\n",reels.size(),all?"all from":"only",at+1);
    }
    // Before BasinObserver::Update.
    void Update(Play& game,Input& in){
        if(!ready){ready=true;Init();}
        if(!on||!game.hud.ready)return;
        auto& lab=game.hud.lab;
        if(in.elements||in.station||in.pilot||in.escape){
            on=false;lab.reel=0;
            if(lab.station==12)lab.free=true;
            std::puts("[Show] over to the player");
            return;
        }
        const Reel* r=&reels[at];
        const float t=lab.tick*Lab::step;
        if(asked&&since++&&lab.station==r->station&&lab.tick<Lab::rate)asked=false;
        using Mode=Fracture::PhysicsMode;
        const auto wanted=[&]{return reels[at].solver==1?Mode::Jolt:Mode::Gpu;};
        if(!asked&&(lab.station!=r->station||t>r->length||game.CutBanks()!=r->cut||Fracture::PhysicsWorld::Requested()!=wanted())){
            if(lab.station==r->station&&t>r->length&&all)at=at+1<films?at+1:0;
            r=&reels[at];
            game.CutBanks(r->cut);
            Fracture::PhysicsWorld::Request(wanted());
            asked=true;since=0;
            if(r->solver)worst[r->solver-1]=0;
            most=0;
            std::printf("[Show] reel %u at station %u\n",at+1,r->station);
        }
        lab.reel=r->demo?r->demo:~0u;
        lab.free=false;game.hud.element=0;                // the fixed clock, and nobody's hands
        in.primary=in.secondary=in.rush=in.flood=in.transform=in.battle=in.reset=in.seek=in.ruin=in.changeView=false;
        in.lookX=in.lookY=in.travel=in.strafe=in.rise=0;
        walks=Walks(r->demo,t)&&!asked;
        const bool loads=r->loads>0&&t>r->loads;
        if(asked)in.station=r->station;
        else if(loads!=game.hud.loadView)in.loadView=true;
        if(!asked&&r->solver&&t>(r->solver==1?3:5)){
            const auto& ph=game.hud.physics;
            const U k=r->solver-1;
            worst[k]=std::max(worst[k],ph.frameMs);most=std::max(most,ph.bodies);
            if(lab.tick%Lab::rate==0)std::printf("[Show] solver %u t=%.0f blocks %u, %.2f ms a step, worst %.2f\n",r->solver,t,ph.bodies,ph.frameMs,worst[k]);
        }
    }
    bool Place(V& eye,V& f,const Play& game) const {
        if(!on||reels.empty())return false;
        const auto& r=reels[at];
        const float t=std::clamp(game.hud.lab.tick*Lab::step,0.f,r.length);
        size_t k=1;
        while(k+1<r.path.size()&&t>r.path[k].t)++k;
        const auto &a=r.path[k-1],&b=r.path[k];
        float w=std::clamp((t-a.t)/std::max(.01f,b.t-a.t),0.f,1.f);
        w=w*w*(3-2*w);
        const auto c=Lab::Centre(r.station);
        const V base{c.x,game.Ground().Sample(c.x,c.z),c.z};
        eye=base+a.eye+(b.eye-a.eye)*w;
        const V d=base+a.aim+(b.aim-a.aim)*w-eye;
        f=d*(1.f/std::max(.01f,std::sqrt(d.x*d.x+d.y*d.y+d.z*d.z)));
        return true;
    }
};
