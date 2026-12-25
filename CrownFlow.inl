// Test-build inspection follows a point in the simulation, independently
// of the player. Switching cameras never spawns or repositions any water.
struct FlowCamera {
    V anchor{},along{0,0,1};
    float yaw=0,elevation=0,range=0;
    void Preset(unsigned view){
        yaw=std::atan2(along.x,along.z)+(view==2?1.57079633f:0);
        if(view==3)yaw+=3.14159265f;
        elevation=view==1?1.555f:view==2?.12f:.275f;
        range=view==1?94.f:view==2?71.f:62.f;
    }
    void Place(V& eye,V& f,const Hud& h) const{
        if(!h.flow.view)return;
        f={std::sin(yaw)*std::cos(elevation),-std::sin(elevation),std::cos(yaw)*std::cos(elevation)};
        V centre=anchor+along*10.f;
        centre.y-=h.flow.view==1?0.f:8.f;
        eye=centre-f*range;
    }
    void Update(Play& game,Phys::GpuWater& water,Input& in,float& dt){
        auto& flow=game.hud.flow;
        if(!Crown::TestBuild())return;
        if(in.reset||in.battle||in.physicsMode||!water.Active()||(flow.active&&!water.Tracing())){
            if(flow.active)water.StopTrace();
            flow={};return;
        }
        if(!in.focus||game.hud.pause||game.hud.failed)return;
        if(in.inspectFlow&&flow.active){
            water.StopTrace();flow={};return;
        }
        const bool scripted=in.inspectFlow&&bench.Active()&&bench.doseTime>0;
        if(in.inspectFlow||(in.pulseDye&&flow.active)){
            V p=flow.view?anchor:game.Stats().target;
            if(scripted){p.x=bench.dx;p.z=bench.dz;}
            const float pitch=game.Ground().pitch;
            float vx=0,vz=0;
            if(!flow.view&&!scripted){
                // The player aims at terrain. Intersect the wet summary first
                // so a shallow camera angle doesn't pick the far bank.
                const V from=game.eye,ray=game.look;
                const V delta=p-from;
                float stop=std::sqrt(delta.x*delta.x+delta.y*delta.y+delta.z*delta.z);
                stop=std::clamp(stop+pitch,4*pitch,1300.f);
                for(float t=.5f*pitch;t<=stop;t+=pitch*.5f){
                    const V q=from+ray*t;
                    Phys::GpuWater::Block b{};
                    if(water.Sample(q.x,q.y,q.z,b)&&q.y<=b.surface+.15f&&q.y>b.surface-b.maxDepth-pitch){
                        p=q;break;
                    }
                }
            }
            const bool wet=water.NearestWet(p.x,p.z,p.y,vx,vz,scripted?pitch*2:24.f);
            if(scripted){p.x=bench.dx;p.z=bench.dz;}
            if((wet||scripted)&&water.Label(p.x,p.z,scripted?bench.radius:2.4f*pitch,scripted)){
                anchor=p;
                if(vx*vx+vz*vz<.25f){vx=game.look.x;vz=game.look.z;}
                const float speed=std::sqrt(vx*vx+vz*vz);
                along=speed>.01f?V{vx/speed,0,vz/speed}:V{0,0,1};
                const unsigned view=flow.view;
                flow={};flow.active=true;flow.view=view;flow.show=!scripted||!bench.natural;
                Preset(view);
            }else flow.miss=true;
        }
        if(!flow.active)return;
        if(in.stopFlow)flow.held=!flow.held;
        if(in.showDye)flow.show=!flow.show;
        if(in.changeView){
            flow.view=(flow.view+1)%4u;
            Preset(flow.view);
        }
        if(in.stopFlow||in.showDye||in.changeView||in.nextStep)
            std::printf("[Dye] view=%u held=%u overlay=%u step=%u\n",flow.view,unsigned(flow.held),unsigned(flow.show),water.Steps());
        if(flow.view){
            yaw+=.00225f*in.lookX;
            elevation=std::clamp(elevation+.00225f*in.lookY,-1.45f,1.56f);
            const float scale=std::min(dt,.045f)*(in.fast?2.5f:1.f);
            range=std::clamp(range*(1-1.05f*in.travel*scale),7.f,240.f);
            anchor=anchor+V{std::cos(yaw)*in.strafe,in.rise,-std::sin(yaw)*in.strafe}*(.46f*range*scale);
            in.lookX=in.lookY=in.travel=in.strafe=in.rise=0;
            in.primary=in.secondary=in.rush=in.flood=false;
        }
        in.holdFlow=flow.held&&!in.nextStep;
        if(flow.held&&in.nextStep)dt=1.f/90;
    }
    static void Display(Hud& hud,const Phys::GpuWater& water){
        auto& f=hud.flow;
        const auto& t=water.Dye();
        if(!f.active)return;
        f.age=t.age;f.marked=float(t.injected);f.high=float(t.high);f.low=float(t.low);
        f.air=float(t.air+t.spray);f.hits=float(t.returned);f.drained=float(t.drained);
        f.residual=float(t.Residual());
    }
};
