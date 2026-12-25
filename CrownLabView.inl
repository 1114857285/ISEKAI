// AI_NAV_CROWN_FLOW_LAB. Stable observer, independent from the avatar.
// One script tick per 1/90 s on the standard input path. The unattended
// run renders every tick. Measured frame cost always uses wall time.
struct BasinObserver {
    float timeLeft=0,yaw=0,elevation=0,range=0;
    V pivot{};
    U generation=0,reported=0;
    // The station and time reset, but the comparison keeps the same lens.
    U repeat=0,repeatView=0;
    bool repeatInk=false,repeatPins=false;
    bool sample=GetEnvironmentFlag(L"DX12_CROWN_LAB_RECORD",false);
    bool instrument=GetEnvironmentFlag(L"DX12_CROWN_LAB_PROBES",true);
    U initialView=U(std::clamp(GetEnvironmentFloat(L"DX12_CROWN_LAB_VIEW",5),0.f,5.f));
    void Preset(Hud& hud,const Soil& terrain){
        auto& lab=hud.lab;
        const auto& s=Lab::Recipe(lab.station);
        pivot=Lab::Centre(lab.station)+V{0,s.focusY,s.focusZ};
        bool bridge=lab.station==1||lab.station==6;
        const float sc=lab.station==6?1.31f:1.f;
        switch(lab.view){
        case 0:yaw=bridge?1.06f:.82f;elevation=.58f;range=157.f*sc;
            if(lab.station==10){yaw=0;elevation=.92f;range=163.f;}
            else if(lab.station==11){yaw=2.7f;elevation=.62f;range=150.f;pivot=pivot+V{0,0,15};}
            else if(lab.station>=8){yaw=-.72f;elevation=.84f;range=lab.station==8?54.f:114.f;}
            break;
        case 1:yaw=0;elevation=1.565f;range=lab.station==8?80.f:lab.station==9?142.f:233.f*sc;break;
        case 2:yaw=1.57079633f;elevation=bridge?.035f:.37f;range=(bridge?80.f:127.f)*sc;
            if(lab.station==5){
                yaw=-.4f;elevation=.31f;range=30.f;
                pivot=Lab::Centre(5)+V{0,3.5f,-.8f};
            }
            if(lab.station==7){yaw=-1.24f;elevation=.36f;range=94; pivot=Lab::Centre(7)+V{4,17,16};}
            if(lab.station==10){pivot=pivot+V{-Lab::lane,-9,0};yaw=.32f;elevation=.42f;range=40;}
            else if(lab.station==11){pivot=pivot+V{-Lab::lane,-2,6};yaw=2.45f;elevation=.30f;range=46;}
            else if(lab.station>=8){yaw=.77f;elevation=.12f;range=lab.station==8?64.f:109.f;}
            break;
        case 3:yaw=3.14159265f;elevation=bridge?.49f:.26f;range=136*sc;
            if(lab.station==10){elevation=.48f;range=130;}
            if(lab.station==5){
                yaw=2.986f;elevation=.19f;range=26.f;
                pivot=Lab::Centre(5)+V{0,4.f,3.f};
            }
            break;
        default:
            yaw=bridge?.72f:-.71f;elevation=.28f;range=65.f;
            // Look obliquely upstream from the open channel, keeping
            // both ends of the fall in view without entering either bank.
            if(lab.station==5){
                // From the dry side, through the gap between the houses.
                yaw=2.772f;elevation=.165f;range=13.2f;
                pivot=Lab::Centre(5)+V{0,2.55f,3.3f};
            }else if(lab.station==6){
                // The near bank and the following row share the shot.
                yaw=2.25f;elevation=.53f;range=70.f;
                pivot=Lab::Centre(lab.station)+V{43,10,-24};
            }else if(lab.station==7){
                pivot=Lab::Centre(7)+V{10,13,23};
                yaw=1.30f;elevation=.38f;range=87.f;
            }else if(lab.station==10){
                yaw=0;elevation=.54f;range=89.f;
            }else if(lab.station==11){
                // From the dry side, half way up, onto the clay breach.
                pivot=pivot+V{Lab::lane,-2,6};yaw=3.75f;elevation=.30f;range=46.f;
            }else if(lab.station>=8){
                yaw=-.55f;elevation=.47f;range=lab.station==8?65.f:112.f;
            }else if(bridge){
                yaw=1.99f;elevation=.26f;range=53.f*sc;
                pivot=Lab::Centre(lab.station)+V{-13,17,-23};
            }
            break;
        }
        if(lab.station==2&&lab.recipe==2){
            pivot=Lab::Centre(2)+V{0,0,-39};
            range=lab.view==1?36.f:28.f;
            if(lab.view!=1){yaw=.19f;elevation=.58f;}
        }
        // Climb just high enough to see the working section over the near
        // bank. Only on a preset change, never chase a moving water surface.
        float reach=range*std::cos(elevation);
        const V towardsEye{-std::sin(yaw),0,-std::cos(yaw)};
        for(float d=reach;d>5.f;d-=.5f*terrain.pitch){
            V p=pivot+towardsEye*d;
            float rise=terrain.Sample(p.x,p.z)-pivot.y+std::min(.12f*d,5.f);
            if(rise>0)elevation=std::max(elevation,std::atan2(rise,d));
        }
    }
    void Sync(Play& game){
        const auto id=game.Stats().generation;
        if(generation==id)return;
        generation=id;timeLeft=0;reported=0;
        auto& h=game.hud;
        // Start the pressure test at the downstream houses. A recorded
        // camera selection always wins over the live viewing default.
        const bool close=h.lab.station>=5;
        const bool same=repeat&&repeat==h.lab.station;
        repeat=0;
        const bool ink=same?repeatInk:GetEnvironmentFlag(L"DX12_CROWN_LAB_INK",!close);
        h.flow.show=ink;h.lab.view=same?repeatView:(initialView<5?initialView:(close?4u:0u));
        if(same)h.lab.pins=repeatPins;
        std::printf("[Lab] observer view=%u ink=%u instruments=%u record=%u\n",
                    h.lab.view,U(ink),U(instrument),U(sample));
        if(!same)Preset(h,game.Ground());
    }
    void Update(Play& game,Input& in,float& dt){
        auto& h=game.hud;
        auto& lab=h.lab;
        Sync(game);
        if(!in.focus||h.pause||h.failed){timeLeft=0;return;}
        if(in.switchControl&&!in.station&&!lab.free&&Lab::HasControl(lab.station)){
            repeat=lab.station;repeatView=lab.view;repeatInk=h.flow.show;repeatPins=lab.pins;
        }
        if(in.reset||in.station||in.physicsMode||in.switchControl){timeLeft=0;return;}
        if(in.stopFlow)h.flow.held=!h.flow.held;
        if(in.inspectFlow)lab.pins=!lab.pins;
        if(in.showDye)h.flow.show=!h.flow.show;
        if(in.pilot){lab.free=!lab.free;lab.edited=true;}
        if(in.changeView){
            lab.free=false;
            lab.view=(lab.view+1)%5;
            Preset(h,game.Ground());
        }
        if(!lab.free){
            if(!bench.Active()){
                const float scale=std::min(.035f,dt)*(in.fast?2.5f:1.f);
                yaw+=.00225f*in.lookX;
                elevation=std::clamp(elevation+.00225f*in.lookY,-1.45f,1.565f);
                range=std::clamp(range*(1-1.05f*in.travel*scale),7.f,935.f);
                pivot=pivot+V{std::cos(yaw)*in.strafe,in.rise,-std::sin(yaw)*in.strafe}*(.49f*range*scale);
            }
            in.lookX=in.lookY=in.travel=in.strafe=in.rise=0;
            in.primary=in.secondary=in.rush=in.flood=in.transform=false;
        }
        if(in.changeView||in.stopFlow||in.inspectFlow||in.showDye||in.nextStep||in.pilot)
            std::printf("[Lab] control station=%u tick=%u view=%u ink=%u hold=%u free=%u\n",
                        lab.station,lab.tick,lab.view,U(h.flow.show),U(h.flow.held),U(lab.free));
        if(h.flow.held){
            in.holdFlow=!in.nextStep;dt=Lab::step;return;
        }
        if(!lab.free||bench.Active()){
            if(!bench.Active()){
                timeLeft=std::min(4*Lab::step,timeLeft+dt);
                in.holdFlow=timeLeft<Lab::step;
                if(!in.holdFlow)timeLeft-=Lab::step;
            }
            dt=Lab::step;
        }
    }
    void Place(V& eye,V& f,const Play& game) const{
        if(game.hud.lab.free)return;
        if(const U dip=Lab::Dip(game.hud.lab.station)){
            const auto c=Lab::Centre(game.hud.lab.station);
            const float top=game.Ground().Sample(c.x,c.z)+Lab::DripPool();
            const V to=dip==1?V{c.x,top+.25f,c.z}:V{c.x+1.f,top-.5f,c.z+1.f};
            eye=dip==1?V{c.x+1.6f,top+1.9f,c.z-5.4f}:V{c.x-5.f,top+8.5f,c.z-17.f};
            const V d=to-eye;
            f=d*(1.f/std::max(.01f,std::sqrt(d.x*d.x+d.y*d.y+d.z*d.z)));
            return;
        }
        if(Lab::Drip(game.hud.lab.station)){
            // 3 m above the still pool, looking down at the landing point.
            const auto c=Lab::Centre(game.hud.lab.station);
            const float top=game.Ground().Sample(c.x,c.z)+Lab::DripPool();
            eye={c.x,top+3.f,c.z-4.5f};
            f=V{0,-.5547f,.83205f};
            return;
        }
        f={std::sin(yaw)*std::cos(elevation),-std::sin(elevation),std::cos(yaw)*std::cos(elevation)};
        eye=pivot-f*range;
    }
    bool Prepare(Play& game,Phys::GpuWater& water){
        auto& hud=game.hud;
        const auto& lab=hud.lab;
        const auto id=lab.station;
        water.LabTick(lab.tick);
        const auto& s=Lab::Recipe(id);
        const auto centre=Lab::Centre(id);
        if(lab.tick==1&&!water.Active()&&id==11){
            // Still water up to one level behind both dikes.
            constexpr unsigned columns=45,rows=50;
            const auto& soil=game.Ground();
            const float z=centre.z-73.5f;
            double volume=0;
            for(unsigned j=0;j<rows;++j)for(unsigned i=0;i<columns;++i)
                volume+=9.*std::max(0.f,Lab::DikePool(lab.recipe)-soil.Sample(centre.x+3.f*(float(i)-22.f),z+3.f*(float(j)-25.f)));
            if(!water.Reservoir(centre.x,z,columns,rows,Lab::DikePool(lab.recipe),volume))return false;
            std::printf("[Lab] reservoir level=%.2f volume=%.1f\n",Lab::DikePool(lab.recipe),volume);
        }
        if(lab.tick==1&&!water.Active()&&id==12&&Lab::Mountain()){
            constexpr unsigned columns=69,rows=37;
            const auto& soil=game.Ground();
            const float z=centre.z+159.f,level=Lab::mountainShelf+Lab::mountainLake;
            double volume=0;
            for(unsigned j=0;j<rows;++j)for(unsigned i=0;i<columns;++i)
                volume+=9.*std::max(0.f,level-soil.Sample(centre.x+3.f*(float(i)-34.f),z+3.f*(float(j)-18.f)));
            if(!water.Reservoir(centre.x,z,columns,rows,level,volume))return false;
            std::printf("[Mountain] lake level=%.1f volume=%.0f\n",level,volume);
        }
        if(lab.tick==1&&!water.Active()&&id==12&&!Lab::Mountain()&&lab.reel!=23){            // 23: the ice brings its own water
            constexpr unsigned side=17;
            const auto& soil=game.Ground();
            const float x=centre.x+Lab::elementPool.x,z=centre.z+Lab::elementPool.z,level=Lab::elementGround-.3f;
            double volume=0;
            for(unsigned j=0;j<side;++j)for(unsigned i=0;i<side;++i)
                volume+=9.*std::max(0.f,level-soil.Sample(x+3.f*(float(i)-8.f),z+3.f*(float(j)-8.f)));
            if(!water.Reservoir(x,z,side,side,level,volume))return false;
        }
        if(lab.tick==1&&!water.Active()&&((id==2&&lab.recipe==1)||(id>=7&&id<=9))){
            const unsigned columns=id==2?13:id==7?55:47,rows=id==2?31:id==7?19:47;
            const float offset=id==2?-78.f:id==7?-27.f:0.f,h=id==2?10.f:id==7?37.f:id==8?Lab::DripPool():12.f;
            if(!water.Reservoir(centre.x,centre.z+offset,columns,rows,h))return false;
            std::printf("[Lab] reservoir columns=%u rows=%u depth=%.2f volume=%.1f\n",columns,rows,h,water.Poured());
        }
        if(!instrument||water.Tracing()||lab.tick==0)return true;
        if(!water.Active())water.Watch(centre.x,centre.z);
        Phys::GpuWater::TraceLayout layout{};
        layout.version=lab.recipe;layout.station=id;layout.startTick=lab.tick;
        const U tagTick=s.tagTick+(id==10&&lab.recipe>=3?Lab::fillDelay:0);
        layout.tagStep=tagTick>lab.tick?tagTick-lab.tick:0;
        layout.centreX=centre.x;layout.centreZ=centre.z;
        for(U k=0;k<6;k++){
            layout.points[2*k]=centre.x+s.probes[k].x;
            layout.points[2*k+1]=centre.z+s.probes[k].z;
        }
        hud.flow.active=water.Label(centre.x+s.dyeX,centre.z+s.dyeZ,s.dyeRadius,
                                    bench.Active()&&sample,&layout);
        std::printf("[Lab] sensors=%u start=%u dye=%u\n",U(hud.flow.active),lab.tick,tagTick);
        return hud.flow.active;
    }
    static void Observe(const Play& game,Phys::GpuWater& water){
        if(!water.WantsNodes())return;
        const auto& land=game.Ground();
        for(const auto& p:land.suspended){
            V at=p.p+p.v*land.clock;
            at.y-=.5f*Fracture::standardGravity*land.clock*land.clock;
            water.Observe({p.seed,1,at.x,at.y,at.z,float(p.height*land.pitch*land.pitch)});
        }
        for(const auto& p:land.resting)
            water.Observe({p.seed,2,p.p.x,p.p.y,p.p.z,float(p.height*land.pitch*land.pitch)});
        game.device.VisitBodies([](void* ctx,unsigned id,V p,float volume){
            static_cast<Phys::GpuWater*>(ctx)->Observe({id,3,p.x,p.y,p.z,volume});
        },&water);
    }
    void Display(Play& game,const Phys::GpuWater& water,const XMMATRIX& vp){
        auto& h=game.hud;
        auto& a=h.lab;
        const auto& soil=game.Ground();
        const auto& s=Lab::Recipe(a.station);
        a.soil=float(soil.removed);a.air=float(soil.inAir);a.ground=float(soil.deposited);
        a.silt=float(water.Sediment());
        if(a.station==11&&reported!=a.tick&&a.tick%9==1){
            // The breach itself: its width and lowest bed on the crest line,
            // and the water through it. Width counts samples a metre down.
            const V base=Lab::Centre(a.station);
            const auto flow=water.BedFlow();
            for(int k=0;k<2;++k){
                auto& bank=a.bank[k];bank={};
                const float x=base.x+(k?Lab::lane:-Lab::lane);
                float deepest=Lab::dike,discharge=0,fast=0,deep=0,weir=0;
                // What a broad crest at these sills would pass: 1.7 B H^1.5.
                const auto lake=flow.At(int(std::lround((x-soil.lower.x)/soil.pitch)),int(std::lround((base.z-30-soil.lower.z)/soil.pitch)));
                const float level=lake.depth+soil.Sample(x,base.z-30);
                for(float dx=-Lab::bankHalf;dx<=Lab::bankHalf;dx+=soil.pitch){
                    float top=0;U cell=0;
                    for(float dz:{-3.f,0.f}){
                        const U i=U(std::lround((x+dx-soil.lower.x)/soil.pitch))+soil.nx*U(std::lround((base.z+dz-soil.lower.z)/soil.pitch));
                        if(soil.heights[i]>=top){top=soil.heights[i];cell=i;}
                    }
                    const auto w=flow.At(int(cell%soil.nx),int(cell/soil.nx));
                    float sill=0;
                    for(float dz=-12;dz<=12;dz+=soil.pitch)sill=std::max(sill,soil.Sample(x+dx,base.z+dz));
                    weir+=1.7f*std::pow(std::max(0.f,level-sill),1.5f)*soil.pitch;
                    discharge+=w.depth*std::max(0.f,w.w)*soil.pitch;
                    if(w.depth>.2f)fast=std::max(fast,std::hypot(w.u,w.w));
                    deep=std::max(deep,w.depth);
                    if(top<Lab::dike-1.f)bank.width+=soil.pitch;
                    deepest=std::min(deepest,top);
                }
                float front=0; // farthest wet sample on the centre line
                for(float dz=0;dz<108;dz+=soil.pitch)
                    if(flow.At(int(std::lround((x-soil.lower.x)/soil.pitch)),int(std::lround((base.z+dz-soil.lower.z)/soil.pitch))).depth>.05f)front=dz;
                bank.crestDrop=Lab::dike-deepest;bank.discharge=discharge;
                unsigned sampleId=0;
                for(float dz=-15;sampleId<bank.count;dz+=soil.pitch){
                    const U i=U(std::lround((x-soil.lower.x)/soil.pitch))+soil.nx*U(std::lround((base.z+dz-soil.lower.z)/soil.pitch));
                    bank.sand=soil.MaterialAt(i)==Phys::Erosion::SoilKind::DrySand;
                    bank.profile[sampleId++]={soil.original[i],soil.heights[i],flow.At(int(i%soil.nx),int(i/soil.nx)).depth};
                }
                bank.slide=bank.sand?float(soil.slid[U(Phys::Erosion::SoilKind::DrySand)]+soil.slipped[U(Phys::Erosion::SoilKind::DrySand)]):float(soil.breached-soil.slid[U(Phys::Erosion::SoilKind::DrySand)]);
                if(a.tick%90==1||(a.recipe==1&&a.tick<2700&&a.tick%18==1))std::printf("[Breach] t=%.1f %s width=%.0f drop=%.2f Q=%.1f weir=%.1f depth=%.2f speed=%.1f pool=%.2f tail=%.2f front=%.0f mid=%.2f\n",
                    a.tick/90.f,bank.sand?"sand":"clay",bank.width,bank.crestDrop,discharge,weir,deep,fast,
                    flow.At(int(std::lround((x-soil.lower.x)/soil.pitch)),int(std::lround((base.z-36-soil.lower.z)/soil.pitch))).depth,
                    flow.At(int(std::lround((x-soil.lower.x)/soil.pitch)),int(std::lround((base.z+36-soil.lower.z)/soil.pitch))).depth,front,flow.At(int(std::lround((x-soil.lower.x)/soil.pitch)),int(std::lround((base.z-soil.lower.z)/soil.pitch))).depth);
            }
        }
        if(a.station==10&&reported!=a.tick&&a.tick%9==1){
            // Read back the changed terrain, never the cumulative throughput.
            // The crest is the highest remaining bed on the centreline.
            const V base=Lab::Centre(a.station);
            const auto flow=water.BedFlow();
            for(int k=0;k<2;++k){
                auto& bank=a.bank[k];bank={};
                unsigned sampleId=0;
                float crest=-1.e6f,reference=crest;
                const float x=base.x+(k?Lab::lane:-Lab::lane);
                for(float dz=Lab::bankStart;dz<=Lab::bankEnd;dz+=soil.pitch){
                    const U row=U(std::lround((base.z+dz-soil.lower.z)/soil.pitch))*soil.nx;
                    for(float dx=-Lab::bankHalf;dx<=Lab::bankHalf;dx+=soil.pitch){
                        const U i=row+U(std::lround((x+dx-soil.lower.x)/soil.pitch));
                        const float drop=soil.original[i]-soil.heights[i];
                        bank.cut+=std::max(0.f,drop)*soil.pitch*soil.pitch;
                        bank.fill+=std::max(0.f,-drop)*soil.pitch*soil.pitch;
                        bank.deepest=std::max(bank.deepest,drop);
                        if(std::abs(dx)<.5f*soil.pitch){
                            crest=std::max(crest,soil.heights[i]);
                            reference=std::max(reference,soil.original[i]);
                            const unsigned material=U(soil.MaterialAt(i));
                            bank.sand=material==U(Phys::Erosion::SoilKind::DrySand);
                            bank.slide=float(soil.slipped[material]);
                            const float depth=flow.At(int(i%soil.nx),int(i/soil.nx)).depth;
                            if(sampleId<bank.count)bank.profile[sampleId++]={soil.original[i],soil.heights[i],depth};
                        }
                    }
                }
                bank.crestDrop=reference-crest;
            }
        }
        for(U i=0;i<6;++i){
            const auto& g=water.GaugeAt(i);
            const bool top=g.topH>.015f||(g.h<.0001f&&g.topH>=.0001f);
            const float depth=top?g.topH:g.h;
            a.gauge[i]={depth,top?std::hypot(g.topU,g.topW):std::hypot(g.u,g.w),
                        std::clamp((top?g.topTag:g.tag)/std::max(.00001f,depth),0.f,1.f)};
            a.gauge[i].upper=top;
            if(depth<.0001f){a.gauge[i].speed=0;a.gauge[i].stain=0;}
            const auto pos=Lab::Centre(a.station)+s.probes[i];
            const float y=water.Dye().steps?(top?g.upper+depth:g.stage):soil.Sample(pos.x,pos.z);
            auto clip=XMVector4Transform(XMVectorSet(pos.x,y+.15f,pos.z,1),vp);
            if(const float w=XMVectorGetW(clip);w>.4f){
                a.gauge[i].x=.5f+.5f*XMVectorGetX(clip)/w;
                a.gauge[i].y=.5f-.5f*XMVectorGetY(clip)/w;
            }
        }
        const auto& force=game.WaterStress();
        const auto& high=force.peak;
        const auto& m=force.motion;
        auto& u=a.waterLoad;
        u={};
        u.wet=force.wet;u.released=force.buildings;u.site=high.site;
        u.force=high.force;u.shear=high.shear;u.tip=high.tip;
        u.jointLoad=force.localLoad;u.opening=force.localArea;
        u.tracked=m.id?m.site:0;u.travel=m.travel;u.tilt=m.tilt;u.split=m.lost;
        u.breakKind=m.fracture.kind;u.receiver=m.fracture.other;u.pieces=m.fracture.pieces;
        auto project=[&](V pos,float& x,float& y){
            const auto clip=XMVector4Transform(XMVectorSet(pos.x,pos.y,pos.z,1),vp);
            if(const float w=XMVectorGetW(clip);w>.4f){
                x=.5f+.5f*XMVectorGetX(clip)/w;
                y=.5f-.5f*XMVectorGetY(clip)/w;
            }
        };
        if(a.pins&&high.force>0){
            project(high.centre,u.x,u.y);
            project(high.centre+high.action*8.f,u.toX,u.toY);
        }
        if(a.pins&&m.id&&!m.lost)project(m.roof,u.roofX,u.roofY);
        if(reported==a.tick||!a.tick||a.tick%9!=1)return;
        reported=a.tick;
        const auto& p=h.physics;
        const V origin=Lab::Centre(a.station);
        const V centre=high.site?high.centre-origin:V{};
        const V body=m.id?m.centre-origin:V{};
        std::printf("[LabFrame] run=%u station=%u tick=%u sensor=%u volume=%.4f silt=%.5f removed=%.4f airborne=%.4f deposited=%.4f buried=%.4f bodies=%u active=%u released=%u fallen=%u ruin=%.6f load=%.4f unseated=%u edited=%u wetSites=%u waterKN=%.2f shear=%.5f tip=%.5f pressureSite=%u yields=%u scour=%.5f wetHouses=%u freed=%u weightKN=%.2f damage=%.4f px=%.3f py=%.3f pz=%.3f dx=%.4f dz=%.4f house=%u bodyKey=%u lost=%u tilt=%.3f travel=%.4f speed=%.4f bx=%.4f by=%.4f bz=%.4f breakKind=%u receiver=%u pieces=%u hitSpeed=%.3f hitKNs=%.3f dropL=%.5f dropR=%.5f cutL=%.4f cutR=%.4f fillL=%.4f fillR=%.4f deepL=%.5f deepR=%.5f netSoil=%.7f relief=%.6f slideL=%.5f slideR=%.5f\n",
          generation,a.station,a.tick,water.Dye().steps,water.Volume(),water.Sediment(),soil.removed,
          soil.inAir,soil.deposited,soil.buried,p.bodies,p.active,game.device.ReleasedCells(),h.fallen,h.percent,
          p.loadPeak,p.unseated,U(a.edited),U(force.readings.size()),high.force,high.shear,high.tip,high.site,force.submitted,soil.scoured,
          u.wet,u.released,high.weight,high.damage,centre.x,centre.y,centre.z,high.action.x,high.action.z,
          m.site,m.id,U(m.lost),m.tilt,m.travel,m.speed,body.x,body.y,body.z,
          m.fracture.kind,m.fracture.other,m.fracture.pieces,m.fracture.speed,m.fracture.impulse,
          a.bank[0].crestDrop,a.bank[1].crestDrop,a.bank[0].cut,a.bank[1].cut,a.bank[0].fill,a.bank[1].fill,
          a.bank[0].deepest,a.bank[1].deepest,soil.net,soil.raisedVolume-soil.lowerVolume,a.bank[0].slide,a.bank[1].slide);
    }
};
