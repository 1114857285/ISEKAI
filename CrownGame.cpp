// AI_NAV_CROWN_GAME: one native Release executable, dedicated playable scene.
// No role selection, runtime services, sandbox mutation or replay driver.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "CrownGame.h"
#include "CrownTestBuild.h"
#include "CrownShader.h"
#include "CrownFilm.h"
#include "CrownLab.h"
#include "Res/fracture_units.hlsli"
#include "Direct3D12.h"
#include "D3D12ComputeBufferUtils.h"
#include <wincodec.h>
#include <cwchar>
#pragma comment(lib,"windowscodecs.lib")
#include <imm.h>
#pragma comment(lib,"imm32.lib")
#include "DlssRasterPass.h"
#include "UploadManager.h"
#include "FractureDynamics.h"
#include "FrameBuffer.h"
#include "Camera.h"
#include "Captures.h"
#include "SkyboxRenderer.h"
#include "RenderScene.h"
#include "PrimitiveRenderer.h"
#include "GltfPreviewRenderer.h"
#include "RenderFrameContext.h"
#include "ShadowRenderer.h"
#include "GameUiSystem.h"
#include "DebugRuntimeSettings.h"
#include "RuntimeEnvironment.h"
#include "CrownPlay.h"
#include "FracturePhysics.h"
#include "Physics/PhysicsGpuWater.h"
#include "CrownElementView.h"
#include "CrownHorizon.h"
#include "Physics/PhysicsGpuAir.h"
#include "Physics/PhysicsGpuMix.h"
#include "CrownCanvas.h"
#include "CrownDeferred.h"
#include "CrownAudio.h"
#include "CrownVolleyView.inl"
#include <d3dcompiler.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <DXProgrammableCapture.h>
#include <algorithm>
#include <chrono>
#include <memory>
#include <array>
#include <cstdio>
#include <cstring>
#include <cmath>

namespace CrownCity {
namespace {
using namespace DirectX;
using Cmd=ID3D12GraphicsCommandList*;
using Clock=std::chrono::steady_clock;
// The standard DIRECT queue timer resolves at the existing frame fence.
// No additional wait, resource transitions or nested passes.
// AI_NAV_CROWN_RECORD_COST: CPU time spent recording each pass (the span to
// the next one), summed over 60 timed frames. Only runs with pass timing.
struct RecordCost {
    std::array<std::pair<const char*,double>,96> spans{};
    size_t used=0;
    unsigned frames=0;
    const char* open=nullptr;
    std::chrono::steady_clock::time_point at{};
    void Mark(const char* name){
        const auto now=std::chrono::steady_clock::now();
        if(open){
            size_t i=0;
            while(i<used&&std::strcmp(spans[i].first,open))++i;
            if(i<spans.size()){
                if(i==used)spans[used++]={open,0.};
                spans[i].second+=std::chrono::duration<double,std::milli>(now-at).count();
            }
        }
        open=name;at=now;
    }
    void Frame(){
        Mark(nullptr);
        if(++frames<60)return;
        std::sort(spans.begin(),spans.begin()+used,[](const auto& a,const auto& b){return a.second>b.second;});
        std::printf("[CrownRecord]");
        for(size_t i=0;i<std::min<size_t>(used,8);++i)std::printf(" %s=%.3f",spans[i].first,spans[i].second/frames);
        std::puts("");
        used=0;frames=0;
    }
};
struct Timings final:Fracture::PhaseTrace {
    Cmd cmd;
    Fracture::Device& device;
    U index=0;
    bool measuring=false;
    Timings(Cmd list,Fracture::Device& d):cmd(BeginD3D12GpuPassGraph(list)?list:nullptr),device(d){
        if(cmd){device.Trace(this);Cost().Mark("Begin");}
    }
    static RecordCost& Cost(){static RecordCost cost;return cost;}
    // AI_NAV_CROWN_PIX: under a PIX capture (DX12_PIX_CAPTURE_AT) each pass
    // is also a PIX event (ANSI marker, metadata 1), so the event list names
    // the calls it contains.
    bool marked=false;
    static bool Markers(){static const bool on=GetEnvironmentFloat(L"DX12_PIX_CAPTURE_AT",-1.f)>=0.f;return on;}
    void Pass(const char* name) override {
        if(!cmd)return;
        Cost().Mark(name);
        if(measuring)EndD3D12GpuPassTiming(cmd);
        if(Markers()){
            if(marked)cmd->EndEvent();
            cmd->BeginEvent(1,name,UINT(std::strlen(name)+1));marked=true;
        }
        measuring=BeginD3D12GpuPassTiming(cmd,index++,name);
    }
    ~Timings(){
        if(cmd){device.Trace(nullptr);Cost().Frame();}
        if(cmd&&marked)cmd->EndEvent();
        if(measuring)EndD3D12GpuPassTiming(cmd);
        if(cmd)EndD3D12GpuPassGraph(cmd);
    }
};
// Keyboard and pointer edges are latched separately: a tap shorter than
// one frame is still a single spell. Nothing is replayed after focus loss.
struct Controls {
    bool down[256]{},edge[256]{},captured=false,stop=false;
    float dx=0,dy=0;
    int width=0,height=0;
    int clickX=0,clickY=0;
    // AI_NAV_CROWN_CHAT. While a line is written, keys are letters and no commands. A key
    // that was held when that began or ended says nothing until it is pressed anew.
    bool typing=false,stale=false;
    std::wstring wrote,composing;
    void Letter(wchar_t ch,bool repeat){
        if(!typing||(stale&&repeat))return;
        stale=false;
        if(wrote.size()<256)wrote.push_back(ch);
    }
    static std::string Utf8(const std::wstring& w){
        std::string s(size_t(WideCharToMultiByte(CP_UTF8,0,w.data(),int(w.size()),nullptr,0,nullptr,nullptr)),0);
        WideCharToMultiByte(CP_UTF8,0,w.data(),int(w.size()),s.data(),int(s.size()),nullptr,nullptr);
        return s;
    }
    void Key(unsigned key,bool held,bool repeat=false){
        if(key<256){
            if(held&&((typing&&key!=VK_LBUTTON&&key!=VK_RBUTTON)||(stale&&repeat)))return;     // the pen writes as well
            if(held&&!repeat)stale=false;
            if(held&&!down[key])edge[key]=true;
            down[key]=held;
        }
    }
    void Clear(){
        std::fill_n(down,256,false);std::fill_n(edge,256,false);
        dx=dy=0;
    }
    Input Read(HWND w,float dt,Hud& hud,unsigned viewWidth,unsigned viewHeight){
        Input input{};
        if(w!=GetForegroundWindow()||IsIconic(w)){Clear();return input;}
        input.focus=true;
        if(typing){
            // Half of a letter beyond the first 65,536 waits for the other half.
            std::wstring now;now.swap(wrote);
            if(!now.empty()&&IS_HIGH_SURROGATE(now.back())){wrote.push_back(now.back());now.pop_back();}
            input.typed=Utf8(now);input.composing=Utf8(composing);
            if(hud.sheet.open){
                POINT mouse{};
                if(GetCursorPos(&mouse)&&ScreenToClient(w,&mouse))OnSheet(viewWidth,viewHeight,mouse.x,mouse.y,input.penX,input.penY);
                input.pen=down[VK_LBUTTON]||edge[VK_LBUTTON];input.rub=edge[VK_RBUTTON];
            }
            std::fill_n(edge,256,false);dx=dy=0;
            return input;
        }
        // Arrow aim is an ordinary, mouse-free alternative. Z permits
        // fine adjustments while hovering without changing flight speed.
        const float step=std::min(.05f,dt)*(down['Z']?95.f:595.f);
        input.lookX=dx+step*(float(down[VK_RIGHT])-down[VK_LEFT]);
        input.lookY=dy+step*(float(down[VK_DOWN])-down[VK_UP]);dx=dy=0;
        input.travel=float(down['W'])-down['S'];
        input.strafe=float(down['D'])-down['A'];
        input.rise=float(down[VK_SPACE])-down[VK_CONTROL];
        input.fast=down['E'];input.fine=down['Z'];
        auto pressed=[&](unsigned k){return down[k]||edge[k];};
        input.primary=pressed(VK_LBUTTON);
        input.secondary=pressed(VK_RBUTTON);
        input.rush=pressed(VK_SHIFT);input.reset=pressed('R');
        input.escape=pressed(VK_ESCAPE);input.confirm=pressed(VK_RETURN);
        input.inspect=pressed('V');input.hideHud=pressed(VK_F8);
        input.cycleResolution=edge[VK_F6];input.frameGeneration=edge[VK_F7];input.battle=edge['B'];input.seek=pressed('F');
        input.physicsMode=edge[VK_F9];input.shadowCache=edge[VK_F11];input.flood=edge['Q'];input.ruin=edge['K'];
        input.loadView=edge[VK_F4];
        input.inspectFlow=edge[VK_F3];input.stopFlow=edge[VK_F2];input.showDye=edge[VK_F5];
        input.changeView=edge[VK_TAB];input.pulseDye=edge['T'];input.nextStep=edge[VK_OEM_PERIOD];
        if(hud.lab.station){
            for(U k=1;k<=10&&!hud.element;k++)if(edge['0'+k%10]||edge[VK_NUMPAD0+k%10])input.station=k;
            if(edge[VK_OEM_MINUS]||edge[VK_SUBTRACT])input.station=11;
            if(edge[VK_OEM_PLUS]||edge[VK_ADD])input.station=12;
            input.pilot=edge[VK_F1];
            input.switchControl=Lab::HasControl(hud.lab.station)&&edge['C']&&!input.station;
            input.reset=edge['R']; // A held R must not bypass the fixed observation clock.
        }
        input.elements=edge['X'];input.night=down['N'];input.journal=edge['J'];input.talk=edge['E'];input.plan=edge['P'];
        input.slash=hud.element&&(edge['9']||edge[VK_NUMPAD9]);
        input.vanish=hud.element&&(edge['0']||edge[VK_NUMPAD0]);
        input.beam=hud.element&&(edge[VK_OEM_MINUS]||edge[VK_SUBTRACT]);
        if(hud.element)for(U k=1;k<=Elements::Kinds;++k)if(edge['0'+k]||edge[VK_NUMPAD0+k])input.element=k;
        input.transform=edge['G']&&!hud.pause&&!input.battle&&!input.reset;
        hud.hover=ModeChoice::None;
        if(hud.pause&&hud.ready&&!hud.failed&&!hud.lab.station){
            POINT mouse{};
            if(GetCursorPos(&mouse)&&ScreenToClient(w,&mouse))
                hud.hover=PickMode(viewWidth,viewHeight,mouse.x,mouse.y);
            if(edge[VK_LBUTTON]){
                const auto mode=PickMode(viewWidth,viewHeight,clickX,clickY);
                if(mode!=ModeChoice::None)
                    input.battle|=(mode==ModeChoice::Battle)!=hud.war;
            }
            // A click held across the switch must not charge a spell.
            down[VK_LBUTTON]=down[VK_RBUTTON]=false;
            input.primary=input.secondary=false;
            input.lookX=input.lookY=0;
        }
        std::fill_n(edge,256,false);
        return input;
    }
} controls;

// AI_NAV_CROWN_BENCH. Unattended benchmark (DX12_CROWN_BENCH=<seconds>):
// the same scripted session every run, for Jolt / GPU comparisons and
// in-game checks without a player. Transform, then a four-second cycle:
// three bolts charged for 2.4 s (power about 3.3 of 4), a ground pulse, a
// rush (the giant ramming a block), each followed by a turn of 0.55 rad
// and a second of fast flight to fresh buildings. Times follow dt, so the
// script is the same at any frame rate. Quits when it ends.
// DX12_CROWN_BENCH_SWITCH=1 (test build): F9 at a third and two thirds of
// the run, so one session goes Jolt -> GPU -> GPU 1/60 when it starts on Jolt
// (AI_NAV_FRACTURE_PHYSICS_SWITCH); each restart replays the same script.
// DX12_CROWN_BENCH_HEAVY=1: the player's worst case, bombarding the same
// district: full-power bolts (3.4 s charge) swept 0.25 rad left and right,
// a ground pulse every fifth, no flight.
struct Bench {
    float seconds=GetEnvironmentFloat(L"DX12_CROWN_BENCH",0.f);
    bool switching=GetEnvironmentFlag(L"DX12_CROWN_BENCH_SWITCH",false);
    bool heavy=GetEnvironmentFlag(L"DX12_CROWN_BENCH_HEAVY",false);
    // AI_NAV_CROWN_SHADOW_R2: after 40% of the run, stop casting and look
    // around the ruin (turning, nodding, short walks); with SHADOW_AB, F11
    // every 12 s so both shadow caches see the same ruin.
    bool look=GetEnvironmentFlag(L"DX12_CROWN_BENCH_LOOK",false);
    bool shadowAB=GetEnvironmentFlag(L"DX12_CROWN_BENCH_SHADOW_AB",false);
    bool looking=false;
    // AI_NAV_PHYSICS_WATER: Q every 20 s (first at 3 s), turning slowly.
    bool flood=GetEnvironmentFlag(L"DX12_CROWN_BENCH_FLOOD",false);
    bool loads=GetEnvironmentFlag(L"DX12_CROWN_BENCH_LOADS",false);
    float floodT=0,nextFlood=3.f;
    // AI_NAV_CROWN_RUIN: K once, this many seconds after the giant stands.
    float ruin=GetEnvironmentFloat(L"DX12_CROWN_BENCH_RUIN",0.f);
    float ruinT=0;
    // AI_NAV_CROWN_ELEMENTS: 1 the giant, 2 on foot; one spell after the other
    // through the player's own keys, turned this way and that (rad from the start).
    U cast=U(std::clamp(GetEnvironmentFloat(L"DX12_CROWN_BENCH_CAST",0.f),0.f,2.f));
    float castT=0,yaw=0,tilt=0;
    float lookT=0,nextAB=12.f;
    float t=0,cycleT=0,mortalT=0;
    U cycle=0,switches=0;
    bool started=false,finished=false,transformed=false,aimed=false;
    std::vector<float> activeMs;
    // Optional benchmark view. The scripted player still aims and casts
    // from the normal camera, the requested viewpoint affects only raster.
    V cameraEye{},cameraDir{};
    float resetAt=GetEnvironmentFloat(L"DX12_CROWN_BENCH_RESET",0.f);
    bool overrideView=false;
    float dx=0,dz=0,radius=0,doseTime=0;
    float survey=GetEnvironmentFloat(L"DX12_CROWN_BENCH_SURVEY",0.f);
    bool natural=GetEnvironmentFlag(L"DX12_CROWN_BENCH_NATURAL",false);
    bool dosed=false;
    unsigned scan=0;
    U labFrames=0;
    U swapTo=U(std::clamp(GetEnvironmentFloat(L"DX12_CROWN_LAB_SWAP",0),0.f,float(Lab::count)));
    Bench(){
        if(seconds<=0)return;
        V cameraAim{};
        const auto dye=GetEnvironmentPath(L"DX12_CROWN_BENCH_DYE");
        if(std::swscanf(dye.c_str(),L"%f,%f,%f,%f",&dx,&dz,&radius,&doseTime)!=4)doseTime=0;
        auto spec=GetEnvironmentPath(L"DX12_CROWN_BENCH_EYE");
        if(std::swscanf(spec.c_str(),L"%f,%f,%f,%f,%f,%f",&cameraEye.x,&cameraEye.y,&cameraEye.z,
                     &cameraAim.x,&cameraAim.y,&cameraAim.z)==6){
            auto dir=cameraAim-cameraEye;
            const float len=std::sqrt(dir.x*dir.x+dir.y*dir.y+dir.z*dir.z);
            if(len>.001f&&std::abs(dir.y)<.99999f*len){cameraDir=dir*(1.f/len);overrideView=true;}
        }
    }
    void ReportFrames(){
        if(activeMs.empty())return;
        double total=0;
        unsigned slow=0;
        for(float t:activeMs){total+=t;slow+=t>1000.f/60.f;}
        std::sort(activeMs.begin(),activeMs.end());
        const auto p=[&](size_t n){return activeMs[(activeMs.size()-1)*n/100];};
        std::printf("[CrownBench] after=8s frames=%zu avgFPS=%.1f median=%.3f p90=%.3f p99=%.3f worst=%.3f over16ms=%u\n",
            activeMs.size(),1000.*activeMs.size()/total,p(50),p(90),p(99),activeMs.back(),slow);
    }
    bool Active() const { return seconds>0&&!finished; }
    void Cast(Input& b,float dt){
        struct Act {float from,to;U element;float yaw,tilt;};
        static const Act acts[]={
            {1.f,5.f,3,.30f,-.20f},{5.5f,10.f,5,.30f,-.18f},          // fire, and wind behind it
            {11.f,18.f,7,.30f,-.18f},                                  // rain on it
            {18.5f,23.f,2,.30f,-.18f},                                 // cold on what is wet
            {24.f,27.f,4,-.04f,-.16f},{27.5f,30.f,6,-.04f,-.20f},     // a stroke, soil
            {31.f,37.f,8,.30f,.02f}};                                  // and the tower
        const float before=castT;
        castT+=dt;
        b.elements=before<.3f&&castT>=.3f;
        const Act* now=nullptr;
        for(const auto& a:acts)if(castT<a.to){now=&a;break;}
        if(!now)return;
        if(castT>now->from-.4f)b.element=now->element;
        b.primary=castT>=now->from;
        const float turn=std::clamp(now->yaw-yaw,-1.4f*dt,1.4f*dt),nod=std::clamp(now->tilt-tilt,-.8f*dt,.8f*dt);
        yaw+=turn;tilt+=nod;
        b.lookX=turn/.00225f;b.lookY=-nod/.00225f;
    }
    void Drive(Input& in,float dt,Play& game){
        if(!in.focus)return;   // the loop pauses behind other windows
        Input b{};b.focus=true;
        if(!started){started=true;std::printf("[CrownBench] start seconds=%.0f\n",seconds);}
        if(!game.hud.lab.station||!look)game.hud.pause=false;
        if(t>=8.f&&dt>0)activeMs.push_back(1000.f*dt);
        const bool lab=game.hud.lab.station!=0;
        if(lab)t=float(labFrames++)/Lab::rate;
        else t+=dt;
        if(t>=seconds){
            ReportFrames();
            finished=true;game.quit=true;
            std::printf("[CrownBench] end t=%.1f cycles=%u\n",t,cycle);
            std::fflush(stdout);
            in=b;return;
        }
        if(lab){
            // -Look in a lab is an input-path check, excluded from the
            // standard recorded measurements. All actions use Play::Frame.
            if(look){
                const auto k=labFrames;
                b.stopFlow=k==82||k==176;
                b.nextStep=k==113;
                b.inspectFlow=k==94||k==152;
                b.showDye=k==135;
                b.changeView=k==88||k==128;
                b.pilot=k==214||k==344;
                b.flood=k==231;
                b.escape=k==397;
                b.confirm=k==455;
                b.switchControl=Lab::HasControl(game.hud.lab.station)&&k==490;
                if(k==398||k==454||k==456)
                    std::printf("[Lab] pause frame=%u tick=%u state=%u\n",k,game.hud.lab.tick,U(game.hud.pause));
            }
            // AI_NAV_CROWN_ELEMENTS_TRIAL: when the man on foot holds W.
            static const U trial=U(GetEnvironmentFloat(L"DX12_CROWN_ELEMENT_DEMO",0));
            if(game.hud.lab.free)switch(trial){
            case 17:b.travel=(t>1.5f&&t<3.f)||(t>13.f&&t<16.6f)?1.f:0.f;break;
            case 19:b.travel=t>5.f&&t<11.f?.5f:0.f;b.fine=true;break;
            }
            if(resetAt>0&&t>=resetAt){
                if(swapTo)b.station=swapTo;else b.reset=true;
                resetAt=0;
            }
            if(survey>0&&t>=survey+.4f*scan&&scan<14){
                if(scan==0||scan==13)b.stopFlow=true;
                if(scan&&scan<=10&&(scan&1u))b.showDye=true;
                if(scan&&scan<=10&&!(scan&1u))b.changeView=true;
                if(scan==11)b.nextStep=true;
                ++scan;
            }
            if(loads&&t>1.f&&!game.hud.loadView)b.loadView=true;
            in=b;return;
        }
        if(switching&&switches<2&&t>=seconds*float(switches+1)/3.f){
            b.physicsMode=true;++switches;
            transformed=aimed=false;mortalT=cycleT=0;cycle=0;
            std::printf("[CrownBench] switch=%u t=%.1f\n",switches,t);
            in=b;return;
        }
        if(resetAt>0.f&&t>=resetAt){
            b.reset=true;resetAt=0;transformed=aimed=false;
            mortalT=floodT=cycleT=0;cycle=0;nextFlood=3.f;
            std::printf("[CrownBench] reset t=%.1f\n",t);
            in=b;return;
        }
        if(doseTime>0&&!dosed&&t>=doseTime){b.inspectFlow=dosed=true;}
        if(survey>0&&dosed&&t>=survey+.4f*scan&&scan<10){
            if(scan==0||scan==9)b.stopFlow=true;
            if(scan==0||scan==2||scan==4||scan==6)b.changeView=true;
            if(scan>0&&scan<=7&&(scan&1))b.showDye=true;
            if(scan==8)b.nextStep=true;
            ++scan;
        }
        if(loads&&t>1.f&&!game.hud.loadView)b.loadView=true;
        if(game.hud.transforming){in=b;return;}
        if(cast&&(cast==2||!game.hud.mortal)){
            Cast(b,dt);in=b;return;
        }
        if(game.hud.mortal){
            mortalT+=dt;
            // On foot among people (AI_NAV_CROWN_DAYS) he stays who he is.
            static const bool days=GetEnvironmentFloat(L"DX12_CROWN_BENCH_DAYS",0)>0;
            if(!transformed&&mortalT>1.5f&&!days&&!OnFrontier()){b.transform=true;transformed=true;}
            in=b;return;
        }
        if(!aimed){b.lookY=.22f/.00225f;aimed=true;}   // look 0.22 rad lower
        // On the mountain (Play::Assault): stand and watch.
        if(GetEnvironmentFloat(L"DX12_CROWN_BENCH_PEAK",0)>0||GetEnvironmentFloat(L"DX12_CROWN_BENCH_DAYS",0)>0){in=b;return;}
        if(ruin>0){
            const float before=ruinT;
            ruinT+=dt;b.ruin=before<ruin&&ruinT>=ruin;
            b.lookX=.03f*dt/.00225f;in=b;return;
        }
        if(flood){
            floodT+=dt;
            if(floodT>=nextFlood){nextFlood+=20.f;b.flood=true;std::printf("[CrownBench] flood t=%.1f\n",t);}
            // Flood alone reproduces the rotating approach. Flood + Heavy
            // drives both spells with the normal cooldown and charge rules.
            if(!heavy){b.lookX=.10f*dt/.00225f;in=b;return;}
        }
        if(look&&t>=seconds*.4f){
            if(!looking){looking=true;std::printf("[CrownBench] look t=%.1f\n",t);}
            lookT+=dt;
            b.lookX=.35f*dt/.00225f;                                    // 0.35 rad/s
            b.lookY=.084f*std::cos(.7f*lookT)*dt/.00225f;              // +-0.12 rad
            if(std::fmod(lookT,6.f)<1.5f)b.travel=1.f;
            if(shadowAB&&lookT>=nextAB){nextAB+=12.f;b.shadowCache=true;}
            in=b;return;
        }
        cycleT+=dt;
        const U kind=cycle%5;
        if(heavy){
            if(kind<4)b.primary=cycleT<3.4f;
            else b.secondary=cycleT<.1f;
            if(cycleT>=3.5f&&cycleT<3.8f)b.lookX=((cycle&1)?-.25f:.25f)/.3f*dt/.00225f;
            if(cycleT>=3.8f){cycleT-=3.8f;++cycle;}
            in=b;return;
        }
        if(kind<=2)b.primary=cycleT<2.4f;              // charge, release at 2.4 s
        else if(kind==3)b.secondary=cycleT<.1f;        // ground pulse
        else b.rush=cycleT<.1f;                        // ram
        if(cycleT>=2.5f&&cycleT<3.f)b.lookX=(.55f/.5f)*dt/.00225f;
        if(cycleT>=3.f){b.travel=1.f;b.fast=true;}
        if(cycleT>=4.f){cycleT-=4.f;++cycle;}
        in=b;
    }
} bench;
#include "CrownBenchCapture.inl"
// AI_NAV_CROWN_PIX. DX12_PIX_CAPTURE_AT=<bench seconds>: one programmatic
// GPU capture of the whole frame at that point of the scripted session,
// graphics and compute queues (fracture physics, water) included. Only
// does anything when PIX launched the game:
//   pixtool launch ISEKAI.exe ... programmatic-capture save-capture x.wpix
struct PixCapture {
    float at=GetEnvironmentFloat(L"DX12_PIX_CAPTURE_AT",-1.f);
    IDXGraphicsAnalysis* ga=nullptr;
    bool begun=false,done=false;
    void Before(float t){
        if(at<0||done||begun||t<at)return;
        if(FAILED(DXGIGetDebugInterface1(0,IID_PPV_ARGS(&ga)))||!ga){
            done=true;std::puts("[PIX] not launched by PIX; no capture");std::fflush(stdout);return;
        }
        ga->BeginCapture();begun=true;
        std::printf("[PIX] capture begins at bench t=%.2f\n",t);std::fflush(stdout);
    }
    void After(){
        if(!begun||done)return;
        ga->EndCapture();done=true;ga->Release();ga=nullptr;
        std::puts("[PIX] capture ends");std::fflush(stdout);
    }
} pix;
// AI_NAV_CROWN_CHAT. The input method (Pinyin, Kana) works only while a line is written:
// with it on, W is the start of a word and nobody walks. It draws no window of its own but
// the list of words, which is kept beside the line.
void PlaceWords(HWND w,const ChatPlace& at){
    if(HIMC ime=ImmGetContext(w)){
        COMPOSITIONFORM line{};line.dwStyle=CFS_POINT;line.ptCurrentPos={at.x,at.top};
        ImmSetCompositionWindow(ime,&line);
        CANDIDATEFORM list{};list.dwStyle=CFS_EXCLUDE;list.ptCurrentPos={at.x,at.top};list.rcArea={at.left,at.top,at.right,at.bottom};
        ImmSetCandidateWindow(ime,&list);
        ImmReleaseContext(w,ime);
    }
    SetCaretPos(at.x,at.top);              // some of them only ask for this
}
void ShowInputMethod(HWND w,const char* when){
    HIMC ime=ImmGetContext(w);
    DWORD mode=0,sentence=0;
    const BOOL open=ime&&ImmGetOpenStatus(ime);
    if(ime){ImmGetConversionStatus(ime,&mode,&sentence);ImmReleaseContext(w,ime);}
    const HKL keys=GetKeyboardLayout(0);
    std::printf("[Input] %s: layout=%08x ime=%d context=%d open=%d mode=%x\n",when,unsigned(reinterpret_cast<std::uintptr_t>(keys)),ImmIsIME(keys)!=0,ime!=nullptr,open!=0,unsigned(mode));
}
// Words are written in the language of the interface: with the keyboard of the player that
// speaks it, if there is one, and only while the line is open.
void Speak(HWND w,unsigned tongue,bool on){
    static HKL before=nullptr;
    if(!on){if(before)ActivateKeyboardLayout(before,0);before=nullptr;return;}
    if(tongue==1)return;
    const WORD language=tongue==2?LANG_JAPANESE:LANG_CHINESE;
    const HKL now=GetKeyboardLayout(0);
    if(PRIMARYLANGID(LOWORD(reinterpret_cast<std::uintptr_t>(now)))!=language){
        HKL all[32]{};
        const int n=GetKeyboardLayoutList(32,all);
        for(int i=0;i<n;++i)if(PRIMARYLANGID(LOWORD(reinterpret_cast<std::uintptr_t>(all[i])))==language){
            if(ActivateKeyboardLayout(all[i],0))before=now;
            break;
        }
        if(!before)return;
    }
    if(HIMC ime=ImmGetContext(w)){
        ImmSetOpenStatus(ime,TRUE);
        if(tongue==2)ImmSetConversionStatus(ime,IME_CMODE_NATIVE|IME_CMODE_FULLSHAPE|IME_CMODE_ROMAN,IME_SMODE_PHRASEPREDICT);
        ImmReleaseContext(w,ime);
    }
}
void Type(HWND w,bool on,unsigned tongue){
    static bool first=true;
    if(controls.typing==on&&!first)return;
    first=false;
    controls.typing=on;controls.stale=true;controls.wrote.clear();controls.composing.clear();
    std::fill_n(controls.down,256,false);std::fill_n(controls.edge,256,false);
    if(on){
        ImmAssociateContextEx(w,nullptr,IACE_DEFAULT);
        CreateCaret(w,nullptr,1,24);
        Speak(w,tongue,true);
        ShowInputMethod(w,"typing");
    }else{
        ShowInputMethod(w,"done");
        if(HIMC ime=ImmGetContext(w)){ImmNotifyIME(ime,NI_COMPOSITIONSTR,CPS_CANCEL,0);ImmReleaseContext(w,ime);}
        Speak(w,tongue,false);
        ImmAssociateContext(w,nullptr);
        DestroyCaret();
    }
}
std::wstring Composition(HIMC ime,DWORD what){
    const LONG bytes=ImmGetCompositionStringW(ime,what,nullptr,0);
    std::wstring s(size_t(std::max<LONG>(0,bytes))/2,0);
    if(!s.empty())ImmGetCompositionStringW(ime,what,s.data(),DWORD(bytes));
    return s;
}
void Capture(HWND w,bool capture){
    if(controls.captured==capture)return;
    if(capture){
        RECT rc{};
        GetClientRect(w,&rc);
        MapWindowPoints(w,nullptr,reinterpret_cast<POINT*>(&rc),2);
        if(rc.right<=rc.left||rc.bottom<=rc.top||!ClipCursor(&rc))return;
        SetCursor(nullptr);
    }else{
        ClipCursor(nullptr);
        SetCursor(LoadCursor(nullptr,IDC_ARROW));
    }
    controls.captured=capture;
}
} // namespace

LRESULT CALLBACK Window(HWND w,UINT msg,WPARAM wp,LPARAM lp){
    switch(msg){
    case WM_KEYDOWN: case WM_KEYUP: controls.Key(unsigned(wp),msg==WM_KEYDOWN,msg==WM_KEYDOWN&&(lp&(1LL<<30)));return 0;
    case WM_CHAR: controls.Letter(wchar_t(wp),(lp&(1LL<<30))!=0);return 0;
    case WM_IME_SETCONTEXT: return DefWindowProc(w,msg,wp,controls.typing?lp&~LPARAM(ISC_SHOWUICOMPOSITIONWINDOW):lp);
    case WM_IME_STARTCOMPOSITION: if(controls.typing){std::printf("[Input] an input method writes\n");return 0;}break;
    case WM_IME_ENDCOMPOSITION: if(controls.typing){controls.composing.clear();return 0;}break;
    case WM_IME_COMPOSITION:
        if(controls.typing){
            if(HIMC ime=ImmGetContext(w)){
                if(lp&GCS_RESULTSTR){for(wchar_t ch:Composition(ime,GCS_RESULTSTR))controls.Letter(ch,false);controls.composing.clear();}
                if(lp&GCS_COMPSTR)controls.composing=Composition(ime,GCS_COMPSTR);
                else if(!lp)controls.composing.clear();
                ImmReleaseContext(w,ime);
            }
            return 0;
        }
        break;
    case WM_LBUTTONDOWN:
        controls.clickX=static_cast<short>(LOWORD(lp));
        controls.clickY=static_cast<short>(HIWORD(lp));
        controls.Key(VK_LBUTTON,true);return 0;
    case WM_LBUTTONUP: controls.Key(VK_LBUTTON,false);return 0;
    case WM_RBUTTONDOWN: case WM_RBUTTONUP: controls.Key(VK_RBUTTON,msg==WM_RBUTTONDOWN);return 0;
    case WM_INPUT:{
        RAWINPUT raw{};UINT bytes=sizeof(raw);
        if(GetRawInputData(reinterpret_cast<HRAWINPUT>(lp),RID_INPUT,&raw,&bytes,sizeof(RAWINPUTHEADER))==sizeof(raw)&&
            raw.header.dwType==RIM_TYPEMOUSE&&!(raw.data.mouse.usFlags&MOUSE_MOVE_ABSOLUTE)&&w==GetForegroundWindow()){
            controls.dx+=float(raw.data.mouse.lLastX);controls.dy+=float(raw.data.mouse.lLastY);
        }
        break;
    }
    case WM_SETCURSOR:
        if(controls.captured&&LOWORD(lp)==HTCLIENT){SetCursor(nullptr);return TRUE;}
        break;
    case WM_ACTIVATEAPP:
        if(wp)break;
        [[fallthrough]];
    case WM_KILLFOCUS: controls.Clear();Capture(w,false);break;
    case WM_SIZE:
        if(wp!=SIZE_MINIMIZED){controls.width=LOWORD(lp);controls.height=HIWORD(lp);}
        break;
    case WM_CLOSE: case WM_DESTROY:
        Capture(w,false);controls.stop=true;return 0;
    }
    return DefWindowProc(w,msg,wp,lp);
}

namespace {
#include "CrownUpscale.inl"
#include "CrownSun.inl"
// The same metre-scale Wayfarer skin and target-skeleton clips as the
// campaign. One authored sample is shared by the shadow and colour passes.
struct TravellerView {
    GltfPreviewRenderer renderer;
    GltfRenderInstanceRuntime runtime{};
    std::vector<GltfPreviewDrawInstance> draws;
    bool Init(Cmd cmd,RenderScene& scene,const GltfPreviewIblResources& light){
        constexpr auto model=L"Res/Model/Character/AdventurerBefore/player-wayfarer-packed-game.glb";
        constexpr auto motion=L"Res/Model/Character/AdventurerBefore/player-wayfarer-combat-motion.glb";
        draws.resize(1);
        auto& instance=draws.front();
        instance.runtime=&runtime;
        instance.desc.asset=scene.RegisterGltfAsset({model});
        instance.desc.instanceKey=1;
        if(!instance.desc.asset.IsValid()||!renderer.Init(cmd,model,light,false,true)||
           !renderer.AppendAnimationClips(motion))return false;
        GltfAuthoredPoseSample sample;
        for(auto clip:{"SwordShieldIdle","SwordShieldWalk","SwordShieldRun","SwordShieldGuard"})
            if(!renderer.SampleAuthoredPose(clip,0,0,true,sample,nullptr,true)||sample.palettes.empty())return false;
        return true;
    }
    bool Sample(const Play& game){
        const auto& w=game.Walker();
        const auto& pose=game.Pose();
        auto& desc=draws.front().desc;
        const auto p=pose.foot;
        const float t=game.hud.transforming?pose.awakening:0.f;
        auto smooth=[](float x){x=std::clamp(x,0.f,1.f);return x*x*(3.f-2.f*x);};
        // The traveller grows with the armour. As the mantle closes,
        // withdraw the visible body into the chest, including its shadow.
        const float cover=smooth((t-.235f)/.115f);
        const float size=game.hud.transforming?pose.scale/travellerScale:1.f;
        const float skin=size*(1.f-.97f*cover);
        const float rise=size*1.04f*cover;
        XMStoreFloat4x4(&desc.worldTransform,XMMatrixScaling(skin,skin,skin)*
            XMMatrixRotationY(w.heading)*XMMatrixTranslation(p.x,p.y+rise,p.z));
        GltfAuthoredPoseSample sample;
        const bool idle=w.moving<.001f;
        GltfAuthoredPoseBlend blend{};
        if(game.hud.transforming){
            blend={"SwordShieldGuard",t*ascensionSeconds,0.f,true,smooth(t/.115f)};
        }else if(!idle){
            if(w.moving<.99f&&w.running<.1f)
                blend={"SwordShieldIdle",pose.clock,0.f,true,1.f-w.moving};
            else blend={"SwordShieldRun",w.phase,1.f,true,w.running};
        }
        if(!renderer.SampleAuthoredPose(idle?"SwordShieldIdle":"SwordShieldWalk",
            idle?pose.clock:w.phase,idle?0.f:1.f,true,sample,blend.weight>0?&blend:nullptr,true))return false;
        desc.authoredSkinPalettes=std::make_shared<const decltype(sample.palettes)>(std::move(sample.palettes));
        desc.authoredMorphWeights=sample.morphWeights.empty()?nullptr:
            std::make_shared<const decltype(sample.morphWeights)>(std::move(sample.morphWeights));
        return true;
    }
    void End(){
        renderer.ReleaseInstanceRuntime(runtime);
        draws.clear();renderer.Shutdown();
    }
};
#include "CrownFlow.inl"
#include "CrownLabView.inl"
#include "CrownShow.inl"
struct Stage {
    BasinObserver lab;
    Director show;
    FlowCamera probe;
    Reconstruction sr;
    UINT64 serial=0;
    float fpsSeconds=0,frameMs=0;
    U fpsFrames=0;
    ID3D12Resource *dome=nullptr,*diffuse=nullptr,*specular=nullptr,*lut=nullptr;
    SkyboxRenderer sky;
    PrimitiveRenderer primitives;
    VolleyView volley;
    ShadowSettings sun;
    ShadowRenderer shadows;
    std::array<FixedSun,2> architecture;
    // AI_NAV_CROWN_SHADOW_R2. Test build only, F11 or DX12_CROWN_SHADOW_R2=1:
    // grid-anchored mid/far cascades whose cache also holds resting rubble.
    // Off, the release image: slice-fitted cascades, the cache only while
    // the camera holds still.
    bool anchoredShadows=false;
    // AI_NAV_PHYSICS_WATER: the flood on the terrain lattice (Q in giant form).
    Phys::GpuWater water;
    bool waterReady=false;
    U waterMaterial=~0u,waterGeneration=0;
    float waterLoadT=0,waterTerrainT=0;
    U waterBearing=~0u;
    // AI_NAV_CROWN_ELEMENTS (test build): the air that burns and blows, and what
    // the elements leave to be seen.
    Phys::GpuAir air;
    Phys::GpuMix mix;
    static constexpr U deckSide=26;
    std::uint64_t Deck(const Soil& land);
    std::vector<float> deckTop;float deckAt[3]{};U deckRow=0;bool deckOn=false;
    ElementView elementView;
    bool elementsReady=false;
    U airGeneration=0;
    std::uint64_t waterBed=0;
    void Elemental(ID3D12GraphicsCommandList* cmd,float dt,D3D12PhaseTrace* timing);
    float DryLens(V eye,float dt);
    float lensUp=0;
    std::vector<Lab::Probe> dipped; // AI_NAV_WATER_BODY: the solids of the test view
    Films films;                    // AI_NAV_WATER_FILM: the water that stays on them
    void DrawDipped(const RenderFrameContext& ctx){
        for(const auto& b:dipped){
            PrimitiveDirectInstanceDesc ball;
            const XMMATRIX pose=XMMatrixRotationY(b.yaw)*XMMatrixTranslation(b.p.x,b.p.y,b.p.z);
            XMStoreFloat4x4(&ball.world,XMMatrixScaling(2*b.half.x,2*b.half.y,2*b.half.z)*pose);
            ball.color=XMFLOAT4{.62f,.09f,.045f,1};
            ball.roughness=.28f;
            if(b.deck<=0){primitives.DrawPrimitiveInstances(ctx,PrimitiveMeshKind::Sphere,&ball,1);continue;}
            // The hull the water meets (Body kind 2), in lapped planks.
            constexpr int planks=14;
            PrimitiveDirectInstanceDesc hull[planks+1];
            const float tall=b.half.y+b.deck,each=tall/planks;
            for(int k=0;k<planks;++k){
                const float at=-b.half.y+(k+.7f)*each,wide=std::sqrt(std::max(.02f,1-at*at/(b.half.y*b.half.y)));
                XMStoreFloat4x4(&hull[k].world,XMMatrixScaling(2*b.half.x*wide,1.02f*each,2*b.half.z*wide)*
                    XMMatrixTranslation(0,-b.half.y+(k+.5f)*each,0)*pose);
                const float shade=k==planks-1?.55f:.9f+.2f*float(k&1);
                hull[k].color={.30f*shade,.13f*shade,.055f*shade,1};hull[k].roughness=.5f;
            }
            XMStoreFloat4x4(&hull[planks].world,XMMatrixScaling(1.72f*b.half.x,.02f,1.84f*b.half.z)*XMMatrixTranslation(0,b.deck+.012f,0)*pose);
            hull[planks].color={.52f,.36f,.19f,1};hull[planks].roughness=.75f;
            primitives.DrawPrimitiveInstances(ctx,PrimitiveMeshKind::Cylinder,hull,planks+1);
            PrimitiveDirectInstanceDesc cabin[2];
            XMStoreFloat4x4(&cabin[0].world,XMMatrixScaling(1.05f,.62f,1.5f)*XMMatrixTranslation(0,b.deck+.31f,-.7f)*pose);
            XMStoreFloat4x4(&cabin[1].world,XMMatrixScaling(1.2f,.07f,1.7f)*XMMatrixTranslation(0,b.deck+.65f,-.7f)*pose);
            cabin[0].color={.60f,.50f,.33f,1};cabin[1].color={.23f,.11f,.06f,1};
            cabin[0].roughness=cabin[1].roughness=.8f;
            primitives.DrawPrimitiveInstances(ctx,PrimitiveMeshKind::Cube,cabin,2);
        }
    }
    // Recompute effective open areas on a load or on an edited footprint.
    void ProjectOpenings(const Fracture::FloodState& flow){
        water.SetOpenings(flow.openings,flow.screens);
        if(game.hud.lab.station&&!flow.screens.empty()){
            float wet=0,blocked=0;
            for(const auto& ray:flow.throats){
                wet+=ray.area.wet;blocked+=ray.area.blocked;
            }
            // The next step is the first one that sees this geometry.
            const auto step=game.hud.lab.tick;
            size_t internalFaces=0;
            for(const auto& face:flow.screens)if(face.adjacent.wet>0)++internalFaces;
            std::printf("[Breach] plug step=%u t=%.5f wet=%.5f blocked=%.5f faces=%zu internal=%zu\n",
                        step,step/double(Lab::rate),wet,blocked,flow.screens.size(),internalFaces);
        }
    }
    // Per-body drag at the gameplay rate. Integrate stationary panels
    // at 10 Hz using the same completed compact field as the HUD.
    void Flood(float dt){
        if(!water.Active()||water.Summary().empty())return;
        const auto sample=[](void* user,V p,float& surface,V& flow){
            return static_cast<Play*>(user)->WaterAt(p,surface,flow);
        };
        const auto entry=[](void* user,V p,V v,float radius,float speed){
            auto& player=*static_cast<Play*>(user);
            float level=0.f;V flow{};bool upper=false;
            if(player.WaterAt(p,level,flow,&upper))
                player.waterCollision->Strike(p.x,level,p.z,radius,speed,v.x,v.z,false,upper);
        };
        const auto plane=[](void* user,V p,float& level,V& flow,V& slope){
            return static_cast<Play*>(user)->WaterPlane(p,level,flow,slope);
        };
        game.device.WaterFlow(sample,&game,dt,entry,plane);
        // A submerged crack cannot launch a dry dust plume into the air.
        // Leave material particles, wet mass and physical bodies untouched.
        if(!game.fines.empty()){
            auto& debris=game.fines;
            debris.erase(std::remove_if(debris.begin(),debris.end(),[&](const Fracture::Fines& grain){
                if(grain.size>=0)return false;
                float level=0;V flow{};
                return sample(&game,grain.p,level,flow)&&level>grain.p.y+.05f;
            }),debris.end());
        }
        waterLoadT+=dt;
        if(waterLoadT+.000001f<.1f)return;
        waterLoadT-=.1f;
        game.FloodLoad(water.BedFlow(),.1f);
        ProjectOpenings(game.WaterStress());
    }
    // Trace the exposed mortar face that still carries pressure. Stay
    // inside its surviving voxel and let the ordinary opaque depth test
    // occlude the seam. There is no mark on a missing or recessed face.
    void WetJoints(V eye){
        U left=8;
        for(const auto& o:game.WaterStress().openings){
            if(!o.faceX&&!o.faceZ)continue;
            const V n{float(o.faceX),0,float(o.faceZ)},r{n.z,0,-n.x};
            const V origin=V{o.x,o.sill,o.z}-n*.031f;
            const V d=eye-origin;
            if(d.x*n.x+d.z*n.z<=0||d.x*d.x+d.y*d.y+d.z*d.z>95.f*95.f)continue;
            const float size=std::min(o.width,o.height);
            const float aperture=std::min(.115f*size,.018f+.54f*o.area/std::max(.04f,o.width));
            const float height=o.height*(.72f+.26f*o.damage);
            const float width=o.width*((o.barrier*0x9e3779b9u)&0x80000000u?-1.f:1.f);
            auto segment=[&](float ax,float ay,float bx,float by,float weight){
                const V a=origin+r*(ax*width)+V{0,ay*height,0};
                const V b=origin+r*(bx*width)+V{0,by*height,0};
                const V m=(a+b)*.5f;
                const float w=aperture*weight;
                const auto transform=XMMatrixScaling(std::hypot((by-ay)*height,(bx-ax)*width)+w*.58f,w,.012f)
                    *XMMatrixRotationZ(std::atan2((by-ay)*height,(bx-ax)*width))
                    *XMMatrixRotationY(o.faceX?float(o.faceX)*XM_PIDIV2:o.faceZ<0?XM_PI:0.f)
                    *XMMatrixTranslation(m.x,m.y,m.z);
                PrimitiveRenderDesc material{};
                material.baseColor={.038f,.027f,.018f,1};
                material.roughness=.51f;
                XMFLOAT4X4 world;XMStoreFloat4x4(&world,transform);
                scene.SubmitPrimitiveMesh(world,material,"CrownWetJoint");
            };
            segment(-.41f,-.46f,-.21f,-.35f,.36f);
            segment(-.21f,-.35f,-.24f,-.17f,.60f);
            segment(-.24f,-.17f,-.07f,-.13f,.86f);
            segment(-.07f,-.13f,0,0,1.f);
            segment(0,0,.25f,.09f,1.f);
            segment(.25f,.09f,.19f,.26f,.71f);
            segment(.19f,.26f,.37f,.47f,.35f);
            if(o.damage>.18f){
                segment(0,0,-.14f,.22f,.50f);
                segment(-.14f,.22f,-.32f,.24f,.26f);
            }
            if(!--left)break;
        }
    }
    U r2Frames=0,r2Hits=0;
    float r2Hit=0;
    Camera camera;
    FrameBuffer color;
    GameUiSystem ui;
    GameUiRenderer letters;
    RenderScene scene;
    TravellerView traveller;
    Canvas canvas;
    Horizon horizon;
    Play game;
    Audio audio;
    ID3D12PipelineState *opaque=nullptr,*depthOnly=nullptr,*moving=nullptr;
    // AI_NAV_CROWN_DEFERRED (test build; DX12_CROWN_DEFERRED=0 for forward): the city
    // writes a material G-buffer, then one fullscreen pass lights it.
    bool deferred=false;
    GBuffer gbuffer;
    ID3D12PipelineState *gbufferPso=nullptr,*gbufferOwners=nullptr,*lighting=nullptr;
    // AI_NAV_DLSS_FRAME_GENERATION. F7 request, and the HUD-less copy of the
    // graded frame that DLSS-G compares with the back buffer to keep UI sharp.
    bool frameGenWanted=false;
    U fgFrames=0;
    ID3D12Resource* hudless=nullptr;
    D3D12_RESOURCE_STATES hudlessState=D3D12_RESOURCE_STATE_COPY_DEST;
    bool Hudless(){
        if(!sr.generation){DeferredReleaseAndNull(hudless,"Crown.Hudless");return true;}
        if(hudless){
            const auto d=hudless->GetDesc();
            if(d.Width==UINT64(width)&&d.Height==UINT(height))return true;
            DeferredReleaseAndNull(hudless,"Crown.Hudless");
        }
        D3D12_RESOURCE_DESC image{};
        image.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        image.Width=UINT64(width);image.Height=UINT(height);image.DepthOrArraySize=1;image.MipLevels=1;
        image.Format=GetBackBufferFormat();image.SampleDesc.Count=1;
        const auto heap=InitD3D12HeapProperties(D3D12_HEAP_TYPE_DEFAULT);
        hudlessState=D3D12_RESOURCE_STATE_COPY_DEST;
        if(FAILED(GetDirect3DDevice()->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&image,hudlessState,
            nullptr,IID_PPV_ARGS(&hudless))))return false;
        hudless->SetName(L"Crown.HudlessColor");
        return true;
    }
    // Copy the graded back buffer before the HUD, then tag the FG inputs.
    void TagFrameGeneration(Cmd cmd,const RenderFrameContext& ctx){
        auto* back=GetCurrentBackBufferResource();
        if(!hudless||!back||!sr.guidesValid)return;
        D3D12_RESOURCE_BARRIER b[2]={
            InitResourceBarrier(back,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE),
            InitResourceBarrier(hudless,hudlessState,D3D12_RESOURCE_STATE_COPY_DEST)};
        cmd->ResourceBarrier(hudlessState==D3D12_RESOURCE_STATE_COPY_DEST?1:2,b);
        cmd->CopyResource(hudless,back);
        b[0]=InitResourceBarrier(back,D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        b[1]=InitResourceBarrier(hudless,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
        cmd->ResourceBarrier(2,b);
        hudlessState=D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
        cmd->OMSetRenderTargets(1,&ctx.colorRtv,FALSE,&ctx.depthDsv);
        DlssRuntime::SetFrameConstants(sr.Constants());
        DlssRuntime::TagFrameGeneration(cmd,{sr.pass.HardwareDepth(),D3D12_RESOURCE_STATE_GENERIC_READ},
            {sr.pass.Motion(),D3D12_RESOURCE_STATE_GENERIC_READ},sr.iw,sr.ih,{hudless,hudlessState},U(width),U(height));
    }
    int width=0,height=0;
    bool Surfaces(){
        GPUProgram code;
        auto shader=[](const wchar_t* file,const char* profile,ID3DBlob** result){
            Microsoft::WRL::ComPtr<ID3DBlob> log;
            const auto status=CrownShader::Compile(file,nullptr,"main",profile,
                D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_OPTIMIZATION_LEVEL3,result,&log);
            if(log)std::printf("[Crown] %ls: %s\n",file,static_cast<const char*>(log->GetBufferPointer()));
            return SUCCEEDED(status)&&*result;
        };
        // AI_NAV_CROWN_FRONT_FACES (test build, DX12_CROWN_FRONT_FACES=1). Off by
        // default: tapered eaves can show both faces of an axis from above, and
        // three faces drop thin edges there (PERFORMANCE_CN.md, 2026-12-22).
        const bool frontFaces=Crown::TestBuild()&&GetEnvironmentFlag(L"DX12_CROWN_FRONT_FACES",false);
        {
            Microsoft::WRL::ComPtr<ID3DBlob> log;
            const D3D_SHADER_MACRO front[]={{"CROWN_FRONT_FACES","1"},{nullptr,nullptr}};
            const auto status=CrownShader::Compile(L"Res/crown_opaque_vs.hlsl",frontFaces?front:nullptr,"main","vs_5_1",
                D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_OPTIMIZATION_LEVEL3,&code.mVertexShaderData,&log);
            if(log)std::printf("[Crown] Res/crown_opaque_vs.hlsl: %s\n",static_cast<const char*>(log->GetBufferPointer()));
            if(FAILED(status)||!code.mVertexShaderData)return false;
            game.device.SetFrontFaces(frontFaces);
        }
        if(!shader(L"Res/crown_opaque_ps.hlsl","ps_5_1",&code.mFragmentShaderData))return false;
        auto bytes=[](ID3DBlob* p){return D3D12_SHADER_BYTECODE{p->GetBufferPointer(),p->GetBufferSize()};};
        const auto vs=bytes(code.mVertexShaderData);
        depthOnly=primitives.CreateOpaqueBatchPso(Canvas::Format,FrameBuffer::DepthViewFormat,vs);
        opaque=primitives.CreateOpaqueBatchPso(Canvas::Format,FrameBuffer::DepthViewFormat,vs,bytes(code.mFragmentShaderData));
        if(DlssRuntime::Snapshot().superResolutionSupported)
            moving=primitives.CreateOpaqueBatchPso(Canvas::Format,FrameBuffer::DepthViewFormat,vs,
                                                   bytes(code.mFragmentShaderData),Reconstruction::auxiliaryFormat);
        sr.ready=moving!=nullptr;
        deferred=Crown::TestBuild()&&GetEnvironmentFlag(L"DX12_CROWN_DEFERRED",true);
        if(deferred){
            auto program=[](const char* entry,const char* profile,bool owners,ID3DBlob** result){
                Microsoft::WRL::ComPtr<ID3DBlob> log;
                const D3D_SHADER_MACRO macros[]={{"CROWN_GBUFFER_OWNERS","1"},{nullptr,nullptr}};
                const auto status=CrownShader::Compile(L"Res/crown_deferred_ps.hlsl",owners?macros:nullptr,
                    entry,profile,D3DCOMPILE_ENABLE_STRICTNESS|D3DCOMPILE_OPTIMIZATION_LEVEL3,result,&log);
                if(log)std::printf("[CrownDeferred] %s: %s\n",entry,static_cast<const char*>(log->GetBufferPointer()));
                return SUCCEEDED(status)&&*result;
            };
            Microsoft::WRL::ComPtr<ID3DBlob> material,materialOwners,screen,light;
            DXGI_FORMAT targets[GBuffer::TargetCount+1];
            for(auto& f:targets)f=GBuffer::Format;
            targets[GBuffer::TargetCount]=Reconstruction::auxiliaryFormat;
            if(program("CrownGBufferPS","ps_5_1",false,&material)&&program("CrownGBufferPS","ps_5_1",true,&materialOwners)&&
               program("CrownLightingVS","vs_5_1",false,&screen)&&program("CrownLightingPS","ps_5_1",false,&light)){
                gbufferPso=primitives.CreateGBufferBatchPso(targets,U(GBuffer::TargetCount),FrameBuffer::DepthViewFormat,vs,bytes(material.Get()));
                gbufferOwners=primitives.CreateGBufferBatchPso(targets,U(GBuffer::TargetCount)+1u,FrameBuffer::DepthViewFormat,vs,bytes(materialOwners.Get()));
                lighting=primitives.CreateFullscreenPso(Canvas::Format,bytes(screen.Get()),bytes(light.Get()));
            }
            deferred=gbufferPso&&gbufferOwners&&lighting;
            std::printf("[CrownDeferred] %s\n",deferred?"on":"unavailable, forward city");
        }
        return opaque&&depthOnly;
    }
    bool Configure(DlssRuntime::Quality quality){
        if(!color.mRTVDescriptorHeap||!color.mDSVDescriptorHeap||
           !color.mCSRVDescriptorHeap||!color.mDSRVDescriptorHeap)return false;
        sr.Configure(width,height,quality);
        if(!Hudless()){std::puts("[CrownFG] HUD-less colour unavailable");sr.generation=false;frameGenWanted=false;}
        std::fflush(stdout);
        color.SetSize(sr.iw,sr.ih);
        color.AttachColorBuffer(Canvas::Format);
        color.AttachDepthBuffer();
        const bool bound=canvas.Bind(color,width,height);
        std::printf("[CrownSR] targets=%d raster=%dx%d\n",int(bound),color.mWidth,color.mHeight);
        std::fflush(stdout);
        return bound;
    }
    bool Resize(int w,int h){
        if(w==width&&h==height)return true;
        if(width>0){
            Capture(GetForegroundWindow(),false);
            WaitForGpuIdle();
            if(!ResizeDirect3D12BackBuffers(w,h))return false;
            // AttachColorBuffer/AttachDepthBuffer replace the old images.
            // Shutdown would also destroy the descriptor heaps they need.
        }
        // Start at native resolution. On this workload DLSS costs more than
        // it saves (PERFORMANCE_CN.md benchfour01: native 88.3 FPS vs Quality
        // 77.5). F6 still cycles Off -> Quality -> Balanced -> Performance.
        // DX12_CROWN_SR_MODE=0..4 picks the first mode for unattended
        // comparisons (pixel-bound versus geometry-bound passes).
        static const unsigned firstMode=unsigned(std::clamp(GetEnvironmentFloat(L"DX12_CROWN_SR_MODE",0.f),0.f,4.f));
        const auto mode=width?sr.quality:DlssRuntime::Quality(firstMode);
        width=w;height=h;
        return Configure(mode);
    }
    bool Init(int w,int h){
        InitializeDebugRuntimeSettingsFromEnvironment();
        RHICommandList init;
        auto cmd=init.mCommandList;
        if(!cmd)return false;
        CrownShader::Boot("device");
        dome=CaptureProceduralSky(cmd,512,L"Res/crown_sky.hlsl");
        if(!dome)return false;
        diffuse=CaptureDiffuseIrradiance(cmd,dome,32,L"Res/skybox_vs.hlsl",L"Res/GenerateDiffuseIrradiance_ps.hlsl");
        specular=CapturePrefilteredColor(cmd,dome,128,L"Res/skybox_vs.hlsl",L"Res/CapturePrefilteredColor_ps.hlsl");
        lut=GenerateBRDF(cmd,512,L"Res/fsq_vs.hlsl",L"Res/GenerateBRDF_ps.hlsl");
        PrimitiveRendererLightingResources light{};
        light.diffuseIrradianceCubeMap=diffuse;
        light.prefilteredColorCubeMap=specular;light.brdfLut=lut;
        sun.enabled=true;sun.cascadeCount=3;sun.distance=1080.f;
        sun.cascadeDecimation=false;sun.resolution=2048;
        sun.lightDirection={-.81f,.375f,-.45f};sun.strength=.89f;
        auto done=[](const char* stage){CrownShader::Boot(stage);return true;};
        if(!diffuse||!specular||!lut||!done("sky")||!sky.Init(cmd,dome)||!primitives.Init(cmd,light)||!done("primitives")||
           !shadows.Init(sun)||!canvas.Init()||!done("canvas")||!Surfaces()||!done("surfaces")||!Resize(w,h)||!letters.Init())return false;
        CrownShader::Boot("targets");
        if(!traveller.Init(cmd,scene,{diffuse,specular,lut})){
            std::puts("[Crown] Wayfarer model or locomotion clips unavailable");return false;
        }
        CrownShader::Boot("traveller");
        if(!game.Begin()||!done("city")||!horizon.Init(game.Ground(),!game.hud.lab.station&&!OnFrontier()))return false;
        CrownShader::Boot("horizon");
        if(Fracture::PhysicsWorld::Switchable()){
            const auto& g=game.Ground();
            waterReady=GetEnvironmentFlag(L"DX12_CROWN_WATER",true)&&water.Init(g.nx,g.nz,g.pitch,g.lower.x,g.lower.z);
            water.FixedSampling(game.hud.lab.station!=0);
            if(!waterReady)std::puts("[Water] unavailable");
        }
        game.waterCollision=waterReady?&water:nullptr;
        if(Crown::TestBuild()&&waterReady&&GetEnvironmentFlag(L"DX12_CROWN_ELEMENTS",true)){
            elementsReady=air.Init()&&elementView.Init(game.Ground());
            if(!elementsReady)std::puts("[Elements] off");
            game.air=elementsReady?&air:nullptr;
            game.mix=elementsReady&&mix.Init()?&mix:nullptr;
            elementView.mix=game.mix;
        }
        if(game.hud.lab.station&&!waterReady){std::puts("[Lab] solver unavailable");return false;}
        CrownShader::Boot("water");
        audio.Init();
        CrownShader::Ahead::Get().Finish();
        CrownShader::Boot("audio");
        std::printf("[Crown] native city %dx%d, shadows=%u\n",width,height,sun.cascadeCount);
        return true;
    }
    void End(){
        audio.Shutdown();
        volley.End();EndArmy();traveller.End();water.Release();
        game.End();
        std::printf("[CrownSR] successful=%llu\n",DlssRuntime::Snapshot().successfulEvaluations);
        DlssRuntime::EnableFrameGeneration(false);
        DeferredReleaseAndNull(hudless,"Crown.Hudless");
        if(!IsDirect3DDeviceRemoved())DlssRuntime::ReleaseSuperResolution();
        // Not DlssRuntime::Shutdown: the direct queue is a Streamline proxy
        // (Direct3D12.cpp), and unloading Streamline here left
        // CleanUpDirect3D12's idle wait calling into freed code (an access
        // violation on every exit). CleanUpDirect3D12 shuts it down after
        // the queue is idle.
        sr.Release();
        for(U i=0;i<architecture.size();++i){
            auto& a=architecture[i];
            std::printf("[CrownSun] layer=%u saves=%u hits=%u full=%u\n",i+1,a.saves,a.hits,a.misses);
            a.End();
        }
        DeferredReleaseAndNull(gbufferPso,"Crown.GBuffer");
        DeferredReleaseAndNull(gbufferOwners,"Crown.GBufferOwners");
        DeferredReleaseAndNull(lighting,"Crown.Lighting");
        gbuffer.Shutdown();
        DeferredReleaseAndNull(moving,"Crown.Moving");
        DeferredReleaseAndNull(depthOnly,"Crown.Depth");
        DeferredReleaseAndNull(opaque,"Crown.Opaque");
        letters.Shutdown();sky.Shutdown();primitives.Shutdown();shadows.Shutdown();color.Shutdown();
        DeferredReleaseAndNull(lut,"Crown.Lut");
        DeferredReleaseAndNull(specular,"Crown.Specular");
        DeferredReleaseAndNull(diffuse,"Crown.Diffuse");
        DeferredReleaseAndNull(dome,"Crown.Dome");
    }
    // The shadow cache can request more candidates, but never selects
    // the viewer or changes the final camera-space compaction.
    bool PlanShadows(Input input){
        const bool test=Fracture::PhysicsWorld::Switchable();
        static const bool initial=GetEnvironmentFlag(L"DX12_CROWN_SHADOW_R2",false);
        static bool first=true;
        if(first){first=false;anchoredShadows=test&&initial;if(anchoredShadows)std::puts("[CrownSun] r2=1");}
        if(input.shadowCache&&input.focus&&test){
            anchoredShadows=!anchoredShadows;
            std::printf("[CrownSun] r2=%d\n",int(anchoredShadows));
        }
        sun.anchoredFrom=anchoredShadows?1u:0u;
        shadows.BeginFrame(sun,camera);
        game.hud.shadowCache=test?int(anchoredShadows):-1;
        if(!anchoredShadows||!shadows.GetShadowMapResource())return false;
        bool open=false,hit=true;
        for(U i=1;i<=architecture.size()&&i<shadows.GetCascadeCount();++i){
            auto& f=architecture[i-1];
            f.planned=f.Select(game,shadows.GetShadowMapResource(),shadows.GetCascadeLightViewProjection(i),
                               game.device.Available(),true);
            open|=f.planned==FixedSun::Use::Save;
            hit&=f.planned==FixedSun::Use::Restore;
        }
        ++r2Frames;r2Hits+=U(hit);
        r2Hit+=(float(hit)-r2Hit)*.02f;
        game.hud.shadowHit=r2Hit;
        if(r2Frames%600==0){
            const auto& a=architecture[0];const auto& b=architecture[1];
            std::printf("[CrownSun] r2=1 frames=%u hit=%.2f resting=%u misses mid material=%u rest=%u ground=%u light=%u far light=%u\n",
                        r2Frames,double(r2Hits)/600.,game.device.RestingBodies(),a.byMaterial,a.byRest,a.byGround,a.byLight,b.byLight);
            r2Hits=0;
        }
        return open;
    }
    // AI_NAV_CROWN_DEFERRED. Geometry pass into the G-buffer (and the
    // owner target the forward pass writes), then one fullscreen pass with
    // the forward lighting terms on every covered pixel. The G-buffer has
    // the raster size of the scene depth it shares.
    bool City(const RenderFrameContext& ctx,size_t owners,Timings& times){
        auto* cmd=ctx.cmd;
        auto* depth=ctx.sceneDepthResource;
        if(!depth||!ctx.camera||!ctx.projection)return false;
        const auto size=depth->GetDesc();
        if(!gbuffer.Prepare(U(size.Width),U(size.Height)))return false;
        gbuffer.Begin(cmd);
        D3D12_CPU_DESCRIPTOR_HANDLE targets[GBuffer::TargetCount+1];
        for(size_t i=0;i<GBuffer::TargetCount;++i)targets[i]=gbuffer.Targets()[i];
        targets[GBuffer::TargetCount].ptr=owners;
        const bool drawn=game.device.MainTargets(ctx,primitives,owners?gbufferOwners:gbufferPso,targets,
                                                 U(GBuffer::TargetCount)+(owners?1u:0u));
        gbuffer.End(cmd);
        if(!drawn)return false;
        times.Pass("CityLight");
        struct Constants {XMFLOAT4X4 inverse;XMFLOAT4 screen,viewDepth;} c{};
        const XMMATRIX viewProjection=ctx.camera->mViewMatrix**ctx.projection;
        XMStoreFloat4x4(&c.inverse,XMMatrixInverse(nullptr,viewProjection));
        c.screen={float(size.Width),float(size.Height),1.f/float(size.Width),1.f/float(size.Height)};
        XMFLOAT4X4 view;
        XMStoreFloat4x4(&view,ctx.camera->mViewMatrix);
        c.viewDepth={view._13,view._23,view._33,view._43};
        const auto address=UploadManager::UploadTransientConstants(&c,sizeof(c));
        if(!address)return false;
        const auto readable=D3D12_RESOURCE_STATE_DEPTH_READ|D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        auto barrier=InitResourceBarrier(depth,D3D12_RESOURCE_STATE_DEPTH_WRITE,readable);
        cmd->ResourceBarrier(1,&barrier);
        ID3D12Resource* textures[GBuffer::TargetCount+1];
        DXGI_FORMAT formats[GBuffer::TargetCount+1];
        for(size_t i=0;i<GBuffer::TargetCount;++i){textures[i]=gbuffer.Textures()[i];formats[i]=GBuffer::Format;}
        textures[GBuffer::TargetCount]=depth;formats[GBuffer::TargetCount]=DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
        const bool lit=primitives.DrawFullscreenLighting(ctx,lighting,address,textures,formats,U(GBuffer::TargetCount)+1u);
        std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter);
        cmd->ResourceBarrier(1,&barrier);
        if(ctx.commandStateCache)ctx.commandStateCache->Reset();
        return lit;
    }
    bool Depth(Cmd cmd,bool volume,Timings& times){
        times.Pass("ShadowSetup");
        // This also uploads the directional cascade constants; zero local
        // shadow casters is still a real frame and requires these uploads.
        shadows.BeginFixtureFrame({});
        if(!shadows.IsReady())return false;
        auto toDepth=InitResourceBarrier(shadows.GetShadowMapResource(),
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_DEPTH_WRITE);
        cmd->ResourceBarrier(1,&toDepth);
        bool success=true;
        for(U i=0;i<shadows.GetCascadeCount();++i){
            if(!shadows.ShouldRenderCascade(i))continue;
            times.Pass(i==0?"TerrainNear":i==1?"TerrainMid":"TerrainFar");
            shadows.BeginShadowPass(cmd,i);
            ShadowRenderContext depth{};
            depth.cmd=cmd;depth.cascadeIndex=i;depth.depthDsv=shadows.GetDsv(i);
            depth.lightViewProjection=&shadows.GetCascadeLightViewProjection(i);
            depth.shadowFrameConstants=shadows.GetCascadeConstantBufferGpuAddress(i);
            depth.depthBias=sun.depthBias;depth.slopeScaledDepthBias=sun.slopeScaledDepthBias;
            depth.mapResolution=U(shadows.GetShadowMapResource()->GetDesc().Width);
            using Casters=Fracture::Device::Casters;
            auto casters=Casters::All;
            if(i>0&&i<=architecture.size()){
                auto& fixed=architecture[i-1];
                auto* atlas=shadows.GetShadowMapResource();
                const auto action=anchoredShadows?fixed.Confirm(game,volume):
                                                  fixed.Select(game,atlas,*depth.lightViewProjection,volume);
                if(action!=FixedSun::Use::Full){
                    if(action==FixedSun::Use::Save){
                        times.Pass(i==1?"CacheMid":"CacheFar");
                        // R2 also bakes the ground (GroundRevision is in its key).
                        if(anchoredShadows&&volume&&!horizon.Shadow(depth,game.device.GroundAddress()))success=false;
                        if(!game.device.Shadow(depth,primitives,Casters::Fixed,anchoredShadows))return false;
                    }
                    times.Pass(i==1?"CopyMid":"CopyFar");
                    fixed.Transfer(cmd,atlas,i,depth.depthDsv,action);
                    casters=Casters::Moving;
                    times.Pass(i==1?"SurfaceMid":"SurfaceFar");
                }
            }
            const bool groundCached=anchoredShadows&&casters==Casters::Moving;
            if(volume&&!groundCached&&!horizon.Shadow(depth,game.device.GroundAddress()))success=false;
            times.Pass(i==0?"CityNear":i==1?"CityMid":"CityFar");
            primitives.DrawShadow(depth,scene.GetSubmissions());
            if(elementsReady&&volume&&!elementView.Shadow(depth,game.elements))success=false;
            if(game.TravellerVisible())traveller.renderer.DrawShadow(depth,traveller.draws);
            if((game.battle.active||game.days.crowd.size()==Battle::Troops)&&!ShadowArmy(depth,primitives,i))return false;
            if(volume&&!game.device.Shadow(depth,primitives,casters,anchoredShadows))success=false;
        }
        std::swap(toDepth.Transition.StateAfter,toDepth.Transition.StateBefore);
        cmd->ResourceBarrier(1,&toDepth);
        return success;
    }

    // What this process holds of the card: a model of three gigabytes comes and goes,
    // and at night a city is loaded anew (AI_NAV_CROWN_DAYS).
    static void Memory(const char* when){
        Microsoft::WRL::ComPtr<IDXGIFactory4> factory;Microsoft::WRL::ComPtr<IDXGIAdapter3> adapter;
        DXGI_QUERY_VIDEO_MEMORY_INFO info{},shared{};
        if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))||FAILED(factory->EnumAdapterByLuid(GetDirect3DDevice()->GetAdapterLuid(),IID_PPV_ARGS(&adapter)))||
           FAILED(adapter->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&info)))return;
        adapter->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL,&shared);
        std::printf("[Days] video memory %s: %llu of %llu MB, shared %llu MB\n",when,info.CurrentUsage>>20,info.Budget>>20,shared.CurrentUsage>>20);
    }
    bool Frame(Input input,float dt){
        // F7: frame generation needs guides even with SR off, so it also
        // reconfigures the render targets (AI_NAV_DLSS_FRAME_GENERATION).
        const bool toggleGeneration=input.frameGeneration&&sr.ready&&DlssRuntime::Snapshot().frameGenerationSupported;
        if(toggleGeneration){frameGenWanted=!frameGenWanted;sr.generation=frameGenWanted;}
        if(sr.dirty||(input.cycleResolution&&sr.ready)||toggleGeneration){
            // No recording is open. PreviousSubmission has fenced this
            // scene; leave the swap chain, simulation and player untouched.
            const auto mode=sr.dirty?DlssRuntime::Quality::Off:input.cycleResolution?sr.Next():sr.quality;
            if(!Configure(mode))return false;
            fpsFrames=0;fpsSeconds=frameMs=0;
        }
        // Off in pause, failure and loading screens, as the DLSS-G guide asks.
        const bool generationLive=frameGenWanted&&sr.generation&&game.hud.ready&&!game.hud.pause&&!game.hud.failed;
        DlssRuntime::EnableFrameGeneration(generationLive);
        // A night has passed that built something: another city (AI_NAV_CROWN_DAYS).
        if(game.days.rebuild){
            game.FinishSubmitted();
            WaitForGpuIdle();
            if(!game.NextDay()){std::puts("[Days] the mended city did not load");return false;}
            WaitForPreviousFrame();     // idling gave this frame's command slot back
            Memory("rebuilt");
        }
        game.tongue=HudLanguage(ui);
        if(Crown::TestBuild()&&!game.hud.lab.station){const auto sky_=game.Heaven();sun.lightDirection={sky_.light.x,sky_.light.y,sky_.light.z};sun.strength=sky_.shadow;}
        RHICommandList recording;
        auto cmd=recording.mCommandList;
        if(!cmd)return false;
        serial=GetD3D12CommandRecordingSerial();
        // The bodies of the townsfolk take seconds to load, the first time: behind the
        // loading screen, and not when they are to be seen.
        static bool woken=false;
        if(!woken&&Crown::TestBuild()&&!game.hud.lab.station){
            woken=true;
            std::vector<SoldierView> rows(Battle::Troops);
            for(auto& r:rows)r.deadTime=-1;
            rows[0].hp=rows[0].maxHp=1;rows[0].facing={0,1};rows[0].foot={0,-9000,0};
            if(!PrepareArmy(cmd,primitives,rows.data(),Battle::Troops,{},0,true)){std::puts("[Crown] townsfolk pose failed");return false;}
        }
        Timings times(cmd,game.device);
        // Split the two water buckets only in the explicit kernel profile.
        // Keep the normal timing report and the lab's two aggregate series.
        static const bool detail=GetEnvironmentFlag(L"DX12_PHYSICS_KERNEL_PROFILE",false);
        auto* waterTiming=detail&&times.cmd?&times:nullptr;
        times.Pass("Fracture");
        scene.ResetFrame();
        game.device.KeepCpuPoses(sr.Guides());   // DLSS object motion reads them (CrownUpscale.inl)
        const bool testing=game.hud.lab.station!=0;
        float simulationDt=dt;
        if(testing)show.Update(game,input);
        if(testing){lab.Update(game,input,simulationDt);show.Lead(input);}
        else if(waterReady)probe.Update(game,water,input,simulationDt);
        game.Frame(cmd,input,simulationDt,scene);
        if(testing)lab.Sync(game);
        // The city can stop without the process ending ("load failed" on
        // screen). Say so in the log, once per failure, for the benches.
        static bool failedSaid=false;
        if(game.hud.failed!=failedSaid){failedSaid=game.hud.failed;if(failedSaid){std::puts("[Crown] FAILED: the city stopped (hud.failed)");std::fflush(stdout);}}
        DlssRuntime::SetMarker(DlssRuntime::Marker::SimulationEnd);
        DlssRuntime::SetMarker(DlssRuntime::Marker::RenderSubmitStart);
        if(game.TravellerVisible()&&!traveller.Sample(game))return false;
        audio.Update(game,dt);
        auto eye=game.eye,f=game.look;
        if(bench.Active()&&!game.hud.lab.station&&!GetEnvironmentPath(L"DX12_CROWN_BENCH_EYE").size()&&GetEnvironmentFloat(L"DX12_CROWN_BENCH_PEAK",0)>0)
            bench.overrideView=game.PeakView(bench.cameraEye,bench.cameraDir);
        // Play-Test.cmd days shows it to a player too, until they move.
        static const bool days=GetEnvironmentFloat(L"DX12_CROWN_BENCH_DAYS",0)>0;
        if(days)bench.overrideView=game.DaysView(bench.cameraEye,bench.cameraDir);
        if((bench.Active()||days)&&bench.overrideView){
            eye=bench.cameraEye;
            f=bench.cameraDir;
        }
        if(testing&&bench.Active()&&bench.overrideView){
            // In the lab: relative to the station and to the ground there.
            const auto c=Lab::Centre(game.hud.lab.station);
            eye.x+=c.x;eye.z+=c.z;eye.y+=game.Ground().Sample(c.x,c.z);
            game.hud.flow.show=false;
        }else if(testing){
            if(show.Place(eye,f,game))game.hud.flow.show=false;
            else lab.Place(eye,f,game);
        }
        else probe.Place(eye,f,game.hud);
        if(elementsReady&&waterReady&&!bench.overrideView)eye.y+=DryLens(eye,dt);
        WetJoints(eye);
        camera.Update(XMVectorSet(eye.x,eye.y,eye.z,1),0,XMVectorSet(f.x,f.y,f.z,0));
        auto projection=XMMatrixPerspectiveFovLH(XMConvertToRadians(58.f),float(width)/height,.35f,6200.f);
        auto raster=sr.Begin(game,camera.mViewMatrix,projection,dt);
        // Scripted side views, flow probes and the lab override the player's
        // camera. Build the broad phase from the final raster view only.
        // Keep the existing caster margin and also cover wider aspect ratios.
        const bool allCasters=PlanShadows(input);
        const float sx=1.f/XMVectorGetX(projection.r[0]),sy=1.f/XMVectorGetY(projection.r[1]);
        const float cone=std::min(.59f,1.f/std::sqrt(1.f+sx*sx+sy*sy));
        XMFLOAT3 forward;
        XMStoreFloat3(&forward,XMMatrixTranspose(camera.mViewMatrix).r[2]);
        game.device.Sight(eye,{forward.x,forward.y,forward.z},cone,allCasters);
        RenderFrameContext ctx{};
        ctx.cmd=cmd;ctx.camera=&camera;ctx.projection=&raster;ctx.deltaTime=dt;
        ctx.sceneDepthResource=color.mDSBuffer;
        times.Pass("Indirect");
        const bool volume=game.device.Available()&&game.device.PrepareDraw(cmd,primitives,&ctx);
        if(!volume&&!game.hud.failed){std::puts("[Crown] no indirect view");return false;}
        static const bool waterStep=GetEnvironmentFlag(L"DX12_CROWN_WATER_STEP",true);   // bisect
        if(waterReady&&volume&&waterStep){
            times.Pass(waterTiming?"Water/Setup":"Water");
            const auto& st=game.Stats();
            if(st.generation!=waterGeneration){
                waterGeneration=st.generation;water.Clear();waterMaterial=~0u;
                waterLoadT=waterTerrainT=0;waterBearing=~0u;
                water.SetBasin(testing&&(Lab::Recipe(game.hud.lab.station).sealed||Lab::Dip(game.hud.lab.station)),game.Ground().samplePeriod);
            }
            for(const auto& f:game.floods)water.Pour(f.point.x,f.point.z,f.radius,f.volume,f.seconds);
            game.floods.clear();
            if(testing&&!lab.Prepare(game,water)){std::puts("[Lab] sensor setup failed");return false;}
            // Terrain can remove contact without a voxel detaching. Batch
            // those edits, but always project the final revision after rest.
            const float simulation=game.SimulationSeconds();
            waterTerrainT+=simulation;
            const auto bearing=game.Ground().bearingRevision;
            if(simulation>0&&water.Active()&&(game.device.ReleasedCells()!=waterMaterial||water.BrinkMoved()||
                (waterBearing!=bearing&&waterTerrainT>=.15f))&&game.device.WaterFootprint(water)){
                const bool topology=game.device.ReleasedCells()!=waterMaterial;
                waterMaterial=game.device.ReleasedCells();waterBearing=bearing;waterTerrainT=0;
                // New geometry is visible to this very substep. Reproject
                // lodged masonry before releasing any flux. No extra load.
                if(topology&&!water.Summary().empty()){
                    Fracture::FloodState changed;
                    game.device.WaterLoads(water.BedFlow(),0,changed);
                    ProjectOpenings(changed);
                }
            }
            if(testing)lab.Observe(game,water);
            static const bool nearWaves=Crown::TestBuild()&&GetEnvironmentFlag(L"DX12_CROWN_NEAR_WAVES",true);
            {   // Centre the window 8 m ahead: most of it then lies in view.
                const float run=std::sqrt(f.x*f.x+f.z*f.z);
                const float ahead=run>.001f?8.f/run:0.f;
                water.SetNearField(nearWaves,eye.x+f.x*ahead,eye.z+f.z*ahead);
                static const int salt=GetEnvironmentFlag(L"DX12_CROWN_SALT",false);
                water.SetSalt(salt||(testing&&Lab::Salt(game.hud.lab.station)));
            }
            if(Phys::GpuFlip::Requested()){
                // AI_NAV_WATER_BORDER: the water itself decides where, see
                // WATER_BORDER_CN.md. The camera only sets what is worth it.
                const Phys::GpuFlip::Camera view{eye.x,eye.y,eye.z,f.x,f.z,.5f*height/std::tan(XMConvertToRadians(29.f)),f.y};
                const auto& land=game.Ground();
                water.Refrain(game.elements);
                water.SetParticles(true,view,[&](float x,float z){return land.Sample(x,z);},[&](float x,float z){
                    float level=0;V flow{};
                    const float bed=land.Sample(x,z);
                    return game.WaterAt({x,bed+.05f,z},level,flow)?level:bed-1.f;
                });
            }
            {   // AI_NAV_WATER_SOAK: banks drink from the flood and muddy it.
                auto& land=game.Land();
                water.Exchange(land.trades,land.soakX,land.soakZ);
                if(water.Active()||land.trades.size()>8192)land.Traded();
            }
            dipped.clear();
            Films::Solid soaked[Phys::GpuFlip::kBodies];U soakedCount=0;
            if(const U dip=testing?Lab::Dip(game.hud.lab.station):0u){
                // The pose now; the water moves it on through the substeps.
                const auto c=Lab::Centre(game.hud.lab.station);
                const float top=game.Ground().Sample(c.x,c.z)+Lab::DripPool(),now=game.hud.lab.tick/float(Lab::rate);
                Lab::Probe before[Lab::dippers],after[Lab::dippers];
                const U all=Lab::DipAll(dip,c,top,now,after);Lab::DipAll(dip,c,top,std::max(0.f,now-simulation),before);
                Phys::GpuFlip::Body bodies[Lab::dippers];
                for(U k=0;k<all;++k){
                const auto& from=before[k];const auto& to=after[k];
                auto& b=bodies[k];
                b.x=from.p.x;b.y=from.p.y;b.z=from.p.z;
                b.halfX=to.half.x;b.halfY=to.half.y;b.halfZ=to.half.z;
                b.turn[1]=std::sin(.5f*to.yaw);b.turn[3]=std::cos(.5f*to.yaw);
                const float per=simulation>0?1.f/simulation:0.f;
                b.vx=(to.p.x-from.p.x)*per;b.vy=(to.p.y-from.p.y)*per;b.vz=(to.p.z-from.p.z)*per;
                if(b.vy>30)b.vy=0;                      // taken back up for the next throw
                if(to.deck>0){b.kind=2;b.edge=to.deck;}
                dipped.push_back(to);
                if(static bool told=false;!told){told=true;std::printf("[Dip] kind=%u centre=%.2f,%.2f,%.2f\n",dip,c.x,top,c.z);}
                if(to.deck<=0&&to.half.x>.5f){
                auto& s=soaked[soakedCount++];
                s={k+1,{to.p.x,to.p.y,to.p.z},{to.half.x,to.half.y,to.half.z},{0,b.turn[1],0,b.turn[3]},0};
                float level=top;V flow{};
                s.level=game.WaterAt({to.p.x,top-.3f,to.p.z},level,flow)?level:top;
                }
                }
                water.SetBodies(bodies,all);
                if(dip==3&&simulation>0){                // and a little rain on one side
                    const auto roll=[&](U salt){U n=game.hud.lab.tick*2654435761u^salt*2246822519u;n^=n>>15;n*=2246822519u;n^=n>>13;return float(n&65535u)/65535.f;};
                    if(roll(9)<.12f)water.Drip(c.x+6.f+6.f*roll(1),c.z+3.f+6.f*roll(2),.0004f+.0012f*roll(3),7.f);
                }
            }else if(Phys::GpuFlip::Requested()&&simulation>0){
                // Rubble, boulders: the real rigid bodies, where they are now.
                static std::vector<Fracture::Device::Wader> found;
                game.device.Waders([](void* user,V p,float& level,V& flow){return static_cast<Play*>(user)->WaterAt(p,level,flow);},
                                   &game,eye,Phys::GpuFlip::kBodies,found);
                Phys::GpuFlip::Body b[Phys::GpuFlip::kBodies];
                unsigned n=0;
                for(const auto& w:found){
                    auto& to=b[n++];
                    to.kind=1;
                    to.x=w.centre.x;to.y=w.centre.y;to.z=w.centre.z;
                    to.halfX=w.half.x;to.halfY=w.half.y;to.halfZ=w.half.z;
                    to.edge=.15f*std::min(w.half.x,std::min(w.half.y,w.half.z));
                    std::copy_n(w.turn,4,to.turn);
                    to.vx=w.velocity.x;to.vy=w.velocity.y;to.vz=w.velocity.z;
                    to.spin[0]=w.spin.x;to.spin[1]=w.spin.y;to.spin[2]=w.spin.z;
                }
                // A shot on its way down: the particles have to be there before it.
                for(const auto& shot:game.Bolts()){
                    if(n==Phys::GpuFlip::kBodies)break;
                    auto& to=b[n++];
                    to={};to.kind=3;
                    to.x=shot.p.x;to.y=shot.p.y;to.z=shot.p.z;
                    to.halfX=to.halfY=to.halfZ=.5f*shot.radius;
                    to.vx=shot.dir.x*shot.speed;to.vy=shot.dir.y*shot.speed;to.vz=shot.dir.z*shot.speed;
                }
                water.SetBodies(b,n);
            }else if(simulation>0)water.SetBodies(nullptr,0);
            films.Step(simulation,soaked,soakedCount);
            if(testing&&Lab::Drip(game.hud.lab.station)&&simulation>0){
                // One drop at 0.5 s, a pair 1.6 m apart at 3 s, then rain from 5.5 s.
                const auto c=Lab::Centre(game.hud.lab.station);
                const U tick=game.hud.lab.tick;
                if(tick==45)water.Drip(c.x,c.z,.001f,9.f);
                else if(tick==270)water.Drip(c.x-.8f,c.z,.001f,9.f);
                else if(tick==271)water.Drip(c.x+.8f,c.z,.001f,9.f);
                else if(tick>=495&&tick%5==0){
                    const auto roll=[&](U salt){U n=tick*2654435761u^salt*2246822519u;n^=n>>15;n*=2246822519u;n^=n>>13;return float(n&65535u)/65535.f;};
                    water.Drip(c.x+7.f*(roll(1)-.5f),c.z+7.f*(roll(2)-.5f),.0003f+.0007f*roll(3),6.f+5.f*roll(4));
                }
            }
            Elemental(cmd,simulation,waterTiming);
            if(!water.Step(cmd,waterBed,horizon.GroundReference(),simulation,waterTiming))std::puts("[Water] step failed");
            if(simulation>0)Flood(simulation);
            static const float lineAt=testing?GetEnvironmentFloat(L"DX12_CROWN_WATER_LINE",1.e6f):1.e6f;
            if(lineAt<1.e5f&&simulation>0&&game.hud.lab.tick%18==0){
                // Depth and speed along the approach (z) at this local x, and
                // all momentum that runs back against the flow, in t m/s.
                const auto c=Lab::Centre(game.hud.lab.station);
                const auto flow=water.BedFlow();
                const auto cell=[&](float x,float z){return flow.At(int(std::lround((x-water.OriginX())/3)),int(std::lround((z-water.OriginZ())/3)));};
                std::printf("[Line] t=%.2f",game.hud.lab.tick/90.f);
                const int last=game.hud.lab.station>=10?23:5;
                for(int k=-14;k<last;++k){const auto w=cell(c.x+lineAt,c.z+3.f*k);std::printf(" %.2f/%.1f",w.depth,w.w);}
                float back=0,volume=0;
                for(int k=-20;k<5;++k)for(int i=-14;i<15;++i){
                    const auto w=cell(c.x+3.f*i,c.z+3.f*k);
                    if(w.w<0)back-=9*w.depth*w.w;
                    volume+=9*w.depth;
                }
                std::printf(" back=%.0f volume=%.0f\n",back,volume);
                // Bed, and the speed of the lowest third and of the rest above it.
                std::printf("[Layers] t=%.2f",game.hud.lab.tick/90.f);
                for(int k=-14;k<last;++k){
                    const float x=c.x+lineAt,z=c.z+3.f*k;
                    float low[2],high[2];
                    std::printf(" %.2f",game.Ground().Sample(x,z));
                    if(water.Particles().Layers(int(std::lround((x-water.OriginX())/3)),int(std::lround((z-water.OriginZ())/3)),water.Columns(),low,high))
                        std::printf(":%.1f:%.1f",low[1],high[1]);
                }
                std::puts("");
            }
            game.hud.water={float(water.Volume()),water.WetArea(),water.Active()};
            FlowCamera::Display(game.hud,water);
            if(testing)lab.Display(game,water,camera.mViewMatrix*raster);
        }
        if(game.battle.active){
            times.Pass("ArmyPose");
            if(!volley.Init())return false;
            if(!PrepareArmy(cmd,primitives,game.battle.view.data(),Battle::Troops,
                            {eye.x,eye.y,eye.z},game.hud.time)){
                std::puts("[Crown] army pose failed");return false;
            }
        }
        if(!game.battle.active&&game.days.crowd.size()==Battle::Troops){
            times.Pass("Townsfolk");
            if(!PrepareArmy(cmd,primitives,game.days.crowd.data(),Battle::Troops,{eye.x,eye.y,eye.z},game.hud.time,true)){
                std::puts("[Crown] townsfolk pose failed");return false;
            }
        }
        const auto project=[&](auto& say){
            const auto clip=XMVector4Transform(XMVectorSet(say.mouth.x,say.mouth.y,say.mouth.z,1),camera.mViewMatrix*raster);
            const float w=XMVectorGetW(clip);
            say.x=w>.4f?.5f+.5f*XMVectorGetX(clip)/w:-1.f;say.y=.5f-.5f*XMVectorGetY(clip)/w;say.far_=w;
            if(say.x>1.02f||say.y<-.2f||say.y>1.1f)say.x=-1;
        };
        for(auto& say:game.hud.day.lines)project(say);
        project(game.hud.day.card);
        if(!Depth(cmd,volume,times)){std::puts("[Crown] no shadow view");return false;}
        times.Pass("Sky");
        std::unique_ptr<FrameBufferRT> target(color.BeginRendering(cmd));
        if(!target)return false;
        ctx.gbufferParams.y=float(color.mWidth);ctx.gbufferParams.z=float(color.mHeight);
        ctx.cameraPosition={eye.x,eye.y,eye.z,1};
        ctx.colorFormat=target->mColorBuffer.mFormat;ctx.colorRtv=target->mColorBuffer.mRTV;
        ctx.depthFormat=target->mDSBuffer.mFormat;ctx.depthDsv=target->mDSBuffer.mRTV;
        ctx.shadowsEnabled=true;ctx.shadowMap=shadows.GetShadowMapResource();
        ctx.shadowFrameConstants=shadows.GetFrameConstantBufferGpuAddress();
        ctx.shadowFrameConstantsCpu=&shadows.GetFrameConstants();
        canvas.Light(ctx,game);
        if(elementsReady&&air.Live()){
            // Fire lights what stands around it: the brightest few regions.
            float spots[4*4];
            U n=U(ctx.pointLightParams.x);
            const U found=air.Glow(spots,4);
            for(U k=0;k<found&&n<RenderFrameContext::kMaxPointLights;++k,++n){
                const float power=spots[4*k+3];
                const float flicker=.88f+.12f*std::sin(23.f*game.hud.time+2.1f*k)*std::sin(37.f*game.hud.time+k);
                ctx.pointLightPositionRadius[n]={spots[4*k],spots[4*k+1]+.5f,spots[4*k+2],std::clamp(8.f+5.f*std::sqrt(power),8.f,60.f)};
                const float bright=std::clamp(2.2f*std::sqrt(power),0.f,26.f)*flicker;
                ctx.pointLightColorIntensity[n]={1.f,.47f,.15f,bright};
            }
            ctx.pointLightParams={float(n),1,float(n!=0),0};
        }
        for(const auto& g:game.elements.glares){
            U n=U(ctx.pointLightParams.x);
            if(!elementsReady||n>=RenderFrameContext::kMaxPointLights)break;
            // A stroke comes back down its channel twice.
            const float t=g.age/g.life,a=std::exp(-6*t)+.6f*std::exp(-std::abs(t-.38f)*22)+.35f*std::exp(-std::abs(t-.62f)*26);
            ctx.pointLightPositionRadius[n]={g.p.x,g.p.y,g.p.z,g.radius};
            ctx.pointLightColorIntensity[n++]={g.tint[0],g.tint[1],g.tint[2],g.power*a};
            ctx.pointLightParams={float(n),1,1,0};
        }
        sky.Draw(ctx);
        times.Pass("Solids");
        if(volume&&!game.device.Occluders(ctx,primitives,depthOnly))return false;
        times.Pass("Terrain");
        const bool readWater=volume&&waterReady&&water.HasSurfaceTrace();
        // The ground vertex shader already reads t4. Its first read must
        // be inside the same transition as the subsequent water draws.
        if(readWater)water.BeginRead(cmd);
        // AI_NAV_CROWN_GROUND_ONCE. The ground took its colour first, behind hills
        // and houses as well, one and a half times the screen. Now only its depth
        // comes first, for the culling and the city, and the colour after them.
        static const bool groundOnce=Crown::TestBuild()&&GetEnvironmentFlag(L"DX12_CROWN_GROUND_ONCE",true);
        const auto ground=[&](Horizon::Part part){
            return !volume||horizon.Draw(ctx,game.device.GroundAddress(),game.hud.loadView?&game.Ground():nullptr,readWater?&water:nullptr,&game.Ground(),part);
        };
        if(!ground(groundOnce?Horizon::Part::Lay:Horizon::Part::All))return false;
        times.Pass("ScreenCull");
        if(volume&&!game.device.CullCamera(ctx,color.mDSRVDescriptorHeap))return false;
        // DX12_CROWN_CITY_PREPASS=1: depth of every drawn city instance first,
        // so the colour pass shades each visible pixel once (overdraw probe).
        // AI_NAV_CROWN_CITY_PREPASS: with few kept instances (street views,
        // about 20k) the depth costs ~0.3 ms and removes the overdraw of the
        // city pass; with many (aerial views, 280k+) it would cost ~3 ms of
        // pure geometry, so it is skipped. Test build: automatic; =1 forces it.
        static const bool cityPrepass=GetEnvironmentFlag(L"DX12_CROWN_CITY_PREPASS",false);
        static const bool prepassAuto=Crown::TestBuild()&&GetEnvironmentFlag(L"DX12_CROWN_CITY_PREPASS_AUTO",true);
        const bool fewInstances=game.device.KeptInstances()<60000u;
        if(volume&&(cityPrepass||(prepassAuto&&fewInstances))){
            times.Pass("CityDepth");
            if(!game.device.Prepass(ctx,primitives,depthOnly))return false;
        }
        times.Pass("City");
        primitives.Draw(ctx,scene.GetSubmissions());
        if(!game.greens.empty())primitives.DrawPrimitiveInstances(ctx,PrimitiveMeshKind::Cube,game.greens.data(),game.greens.size());
        for(U k=0;k<3;++k)if(const auto& h=game.heaps[k];!h.empty())primitives.DrawPrimitiveInstances(ctx,k==0?PrimitiveMeshKind::Cube:k==1?PrimitiveMeshKind::Sphere:PrimitiveMeshKind::Cylinder,h.data(),h.size());
        const auto owners=sr.BeginOwners(cmd);
        if(volume&&deferred){
            if(!City(ctx,owners,times)){std::puts("[Crown] no deferred city");return false;}
        }else if(volume&&!game.device.Main(ctx,primitives,owners?moving:opaque,owners)){
            std::puts("[Crown] no color view");return false;
        }
        if(groundOnce){
            times.Pass("Ground");
            if(!ground(Horizon::Part::Seen))return false;
        }
        if(game.TravellerVisible()&&game.ShowBody()){
            times.Pass("Wayfarer");
            traveller.renderer.DrawBatch(ctx,traveller.draws);
        }
        if(!dipped.empty())DrawDipped(ctx);
        if(game.battle.active||game.days.crowd.size()==Battle::Troops){
            times.Pass("Army");
            if(!DrawArmy(ctx,primitives)){std::puts("[Crown] army draw failed");return false;}
        }
        const auto elemental=[&](bool before){
            if(!waterTiming&&!game.elements.Quiet())times.Pass(before?"Elements":"Elements/Over");
            return !elementsReady||!volume||elementView.Draw(before,ctx,game.elements,game.device.GroundAddress(),readWater?&water:nullptr,
                color.mDSBuffer,U(color.mWidth),U(color.mHeight),game.hud.time,waterTiming);
        };
        if(!elemental(true))return false;
        if(volume&&waterReady&&water.Active()){
            times.Pass(waterTiming?"Flood/Copy":"Flood");
            const bool drawn=horizon.Water(ctx,waterBed?waterBed:game.device.GroundAddress(),water,game.hud.time,game.hud.flow.active&&game.hud.flow.show,
                color.mColorBuffer,specular,owners,waterTiming,films.Empty()?nullptr:&films);
            canvas.Water(horizon.DepthBeforeWater());
            if(!drawn){std::puts("[Water] surface failed");return false;}
        }else if(volume&&waterReady&&!horizon.PrepareWater(ctx,color.mColorBuffer,specular)){std::puts("[Water] pictures failed");return false;}
        if(!elemental(false))return false;
        if(elementsReady&&volume&&game.hud.loadView&&!elementView.Heat(ctx,game.device.GroundAddress(),readWater?&water:nullptr,color.mDSBuffer,U(color.mWidth),U(color.mHeight)))return false;
        if(readWater)water.EndRead(cmd);
        sr.EndOwners(cmd);
        if(elementsReady&&volume){
            const auto& l=shadows.GetFrameConstants().lightDirection;
            const float sunward[3]={l.x,l.y,l.z};
            if(!waterTiming&&!game.elements.Quiet())times.Pass("Air");
            if(!air.Draw(ctx,color.mDSBuffer,U(color.mWidth),U(color.mHeight),sunward,game.hud.time,waterTiming))return false;
        }
        times.Pass("Atmosphere");
        canvas.Sparks(ctx,game,times);
        if(game.battle.active&&!game.battle.arrows.empty()){
            times.Pass("Volley");
            const auto& a=game.battle.arrows;
            if(!volley.Draw(ctx,a.data(),U(a.size())))return false;
        }
        color.EndRendering(cmd);
        canvas.Source(sr.Resolve(cmd,color,game.device,times));

        times.Pass("Grade");
        std::unique_ptr<FrameBufferRT> swap(BeginRenderFrame(cmd));
        if(!swap)return false;
        ctx.colorFormat=swap->mColorBuffer.mFormat;ctx.colorRtv=swap->mColorBuffer.mRTV;
        ctx.depthFormat=swap->mDSBuffer.mFormat;ctx.depthDsv=swap->mDSBuffer.mRTV;
        ctx.sceneDepthResource=nullptr;
        // AI_NAV_PHYSICS_AIR_HAZE: hot air shakes what is behind it.
        Canvas::Haze haze;
        Phys::GpuAir::Season season{};
        if(elementsReady&&!game.elements.Quiet()){
            const auto& c=game.elements.climate;
            if(c.radius>0&&c.age>=Elements::kNotice)season={c.at.x,c.at.z,c.radius,c.celsius-Phys::Elements::kAir,game.Ground().Sample(c.at.x,c.at.z)};
            if(air.Hazy(season))haze=[&](D3D12_CPU_DESCRIPTOR_HANDLE to,unsigned w,unsigned h){
                return air.Haze(ctx,color.mDSBuffer,to,w,h,U(color.mWidth),U(color.mHeight),season,game.hud.time);
            };
        }
        canvas.Grade(ctx,game,width,height,times,sr.Enabled(),haze);
        if(generationLive){times.Pass("FrameGenTags");TagFrameGeneration(cmd,ctx);}
        ctx.projection=&projection;
        times.Pass("HUD");
        // Use real frame intervals, before the gameplay timestep clamp.
        if(dt>0){
            fpsSeconds+=dt;
            ++fpsFrames;
            if(fpsSeconds>=.25f){
                frameMs=1000.f*fpsSeconds/fpsFrames;
                fpsSeconds=0;fpsFrames=0;
            }
        }
        int fgHud=-1;
        if(DlssRuntime::Snapshot().frameGenerationSupported&&sr.ready){
            const auto fg=DlssRuntime::FrameGeneration();
            fgHud=!frameGenWanted?0:fg.running?int(fg.framesPerRender):1;
            if(fgFrames++%240==0&&frameGenWanted)
                std::printf("[CrownFG] requested=%d running=%d perRender=%u reason=%s\n",int(fg.requested),
                            int(fg.running),fg.framesPerRender,fg.reason);
        }
        // The city has no ticks of its own: thirtieths of a second there.
        // What the townsfolk say belongs to the picture; nothing else of the HUD does.
        static const bool rehearsal=GetEnvironmentFloat(L"DX12_CROWN_BENCH_DAYS",0)>0;
        const bool spoken=rehearsal&&bench.Active();
        const auto film=[&]{if(bench.Active())benchCapture.film.Submit(cmd,game.hud.lab.station?game.hud.lab.tick:unsigned(bench.t*30.f)*3u+1u);};
        if(!spoken)film();
        letters.Draw(ctx,MakeHud(ui,game.hud,width,height,spoken?0:frameMs,spoken||game.hide,sr.quality,fgHud),width,height);
        if(spoken)film();
        if(bench.Active())benchCapture.Copy(cmd,bench.t);
        EndRenderFrame(cmd);
        return true;
    }
};

// AI_NAV_CROWN_DRY_LENS. Whoever films this holds the camera over the water: by
// how much a lens at `eye` has to go up so that no wave closes over it. Up at
// once, down again slowly.
float Stage::DryLens(V eye,float dt){
    float need=0;
    for(int j=0;j<9;++j){
        const float x=eye.x+3.f*(j%3-1),z=eye.z+3.f*(j/3-1);
        const float bed=game.Ground().Sample(x,z);
        float level=0;V flow{};
        // From the ground up: water over a roof is not what the lens is in.
        if(game.WaterAt({x,bed+.05f,z},level,flow))need=std::max(need,level+(j==4?1.8f:1.3f)-eye.y);
    }
    if(!(need<200.f))need=0;
    lensUp+=(need-lensUp)*(1-std::exp(-dt*(need>lensUp?9.f:1.2f)));
    if(lensUp<.002f&&need<=0)lensUp=0;
    return lensUp;
}

// AI_NAV_CROWN_ELEMENTS. What the CPU found out this step, to the GPU: gas and
// heat into the air, ice into the bed of the water. Before the water moves.
void Stage::Elemental(ID3D12GraphicsCommandList* cmd,float dt,D3D12PhaseTrace* timing){
    const auto ground=game.device.GroundAddress();
    waterBed=ground;
    if(!elementsReady)return;
    auto& e=game.elements;
    if(airGeneration!=game.Stats().generation){airGeneration=game.Stats().generation;air.Clear();mix.Clear();}
    const auto& pose=game.Pose();
    const float body[4]={pose.foot.x,pose.foot.y,pose.foot.z,17.7f*pose.scale};
    std::copy_n(body,4,elementView.body);
    waterBed=elementView.Update(cmd,e,ground,game.device.GroundBuffer(),game.hud.time);
    if(!(dt>0))return;
    Phys::GpuAir::Stream winds[8];
    U n=0;
    V centre{};float weight=0;
    for(const auto& a:e.active){
        if(n==8)break;
        if(a.air==0&&a.push==0&&a.vapour<=0&&a.lift==0)continue;
        auto& w=winds[n++];
        const V from=a.length>0?a.from:a.at;
        w={from.x,from.y,from.z,a.radius,a.way.x,a.way.y,a.way.z,a.length,a.push,a.air,std::min(.5f,a.vapour*.022f),a.lift,a.at.y-6,a.at.y+(a.length>0?0.f:30.f)};
        const V mid=a.length>0?a.from+(a.at-a.from)*.5f:a.at;
        centre=centre+mid;weight+=1;
    }
    for(const auto& p:e.puffs){
        air.Add({p.p.x,p.p.y,p.p.z,p.spread,p.gas,p.vapour,p.steam,p.soot,p.heat});
        const float w=.02f*(p.gas+p.vapour+.1f*std::abs(p.heat));
        centre=centre+p.p*w;weight+=w;
    }
    air.Blow(winds,n);
    float broad=0;
    if(e.cold.weight>0){
        const float w=.3f*std::min(1.f,e.cold.weight*.02f);
        centre=centre+V{e.cold.x,game.Ground().Sample(e.cold.x,e.cold.z),e.cold.z}*w;weight+=w;
        broad=std::min(1.6f,.0245f*e.cold.wide);
        air.Keep();
    }
    if(weight>0){
        centre=centre*(1.f/weight);
        // The lowest ground around, so that a slope is all inside.
        float floor=1.e6f;
        for(int j=-2;j<=2;++j)for(int i=-2;i<=2;++i)floor=std::min(floor,game.Ground().Sample(centre.x+12.f*i,centre.z+12.f*j));
        // And over a deep valley, the part of it that the spells are in.
        const float cell=std::max(game.hud.mortal?.6f:1.2f,broad);
        air.Centre(centre.x,std::max(floor,centre.y-.35f*Phys::GpuAir::kY*cell),centre.z,cell);
    }
    air.Walls([this](float x,float z,float y0,float dy,std::uint8_t* out){
        float top=game.Ground().Sample(x,z),level=0;V flow{};
        if(game.WaterAt({x,top+.1f,z},level,flow))top=std::max(top,level);
        for(U j=0;j<Phys::GpuAir::kY;++j){
            const float y=y0+dy*j;
            out[j]=y<top||game.Solid({x,y,z})?255:0;
        }
    });
    air.Chill([this](float x,float z){
        const auto* c=game.elements.At({x,0,z});
        if(!c)return 0.f;
        return (c->ice>.02f?std::min(0.f,c->celsius):c->celsius<Phys::Elements::kAir-6?c->celsius:Phys::Elements::kAir)-Phys::Elements::kAir;
    });
    const auto& l=shadows.GetFrameConstants().lightDirection;
    const float sunward[3]={l.x,l.y,l.z};
    air.Step(cmd,dt,sunward,timing);
    if(game.mix){
        const auto& land=game.Ground();
        // AI_NAV_CROWN_MIX_DECK. The box takes the ground from the terrain; where
        // its middle is on a bridge or a roof, from what a plumb line meets.
        const auto deck=mix.Live()?Deck(land):0;
        const bool wet=!deck&&waterReady&&water.Active()&&mix.Live();
        const auto turn=[&](D3D12_RESOURCE_STATES a,D3D12_RESOURCE_STATES b){const auto x=InitResourceBarrier(water.DrawBuffer(),a,b);cmd->ResourceBarrier(1,&x);};
        if(wet)turn(D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        if(deck)mix.Step(cmd,dt,{deck,deckAt[0],deckAt[2],1.f,0.f,deckSide,deckSide,0,0,0,0,true},timing);
        else mix.Step(cmd,dt,{ground,land.lower.x,land.lower.z,land.pitch,0.f,land.nx,land.nz,wet?water.State():0,water.DepthField(),water.UField(),water.WField()},timing);
        if(wet)turn(D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    }
}

std::uint64_t Stage::Deck(const Soil& land){
    const float* at=mix.Corner();
    const float half=.5f*Phys::GpuMix::kX*Phys::GpuMix::kCell,floor=at[1]+4*Phys::GpuMix::kCell;
    const auto plumb=[&](float x,float z){
        return std::max({game.Plumb({x,floor+9,z},14.f),land.Sample(x,z),floor-14});
    };
    if(deckAt[0]!=at[0]||deckAt[1]!=at[1]||deckAt[2]!=at[2]||deckTop.empty()){
        std::copy_n(at,3,deckAt);
        const float x=at[0]+half,z=at[2]+half;
        deckOn=plumb(x,z)>land.Sample(x,z)+1.f&&std::abs(plumb(x,z)-floor)<2.5f;
        deckTop.assign(deckSide*deckSide,0.f);deckRow=0;
        if(deckOn)for(U k=0;k<deckSide*deckSide;++k)deckTop[k]=plumb(at[0]+float(k%deckSide),at[2]+float(k/deckSide));
    }
    if(!deckOn)return 0;
    // It may break under what lies on it: one row anew each time.
    deckRow=(deckRow+1)%deckSide;
    for(U i=0;i<deckSide;++i)deckTop[i+deckRow*deckSide]=plumb(at[0]+float(i),at[2]+float(deckRow));
    auto to=UploadManager::AllocateTransient(deckTop.size()*4,256);
    if(!to)return 0;
    std::memcpy(to.cpuAddress,deckTop.data(),deckTop.size()*4);
    return to.gpuAddress;
}

int Loop(HWND w,Stage& stage){
    const bool scripted=bench.Active()&&Fracture::PhysicsWorld::Switchable();
    if(scripted)benchCapture.Begin(stage.game.hud.lab.station!=0||Crown::TestBuild());
    auto prev=Clock::now();
    auto reported=prev;
    U i=0;
    bool pause=false;
    std::array<float,240> ms{};
    U samples=0,page=0;
    const bool profile=GetEnvironmentFlag(L"DX12_GPU_PASS_TIMING",false);
    // A holding is kept when its lord leaves the game (AI_NAV_CROWN_AWAY).
    struct Keeper {Play& game;~Keeper(){game.Keep();}} keeper{stage.game};
    while(!controls.stop&&!stage.game.quit){
        MSG msg{};
        while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){
            if(msg.message==WM_QUIT)return 0;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if(controls.stop)return 0;
        if(!scripted&&(GetForegroundWindow()!=w||IsIconic(w))){
            Capture(w,false);controls.Clear();
            stage.audio.Reset();
            if(i>1)pause=true;
            samples=0;
            MsgWaitForMultipleObjectsEx(0,nullptr,120,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
            prev=Clock::now();
            continue;
        }
        if(controls.width&&controls.height&&!stage.Resize(controls.width,controls.height))return 3;
        const auto beforeWait=Clock::now();
        // AI_NAV_CROWN_AHEAD (test build). Prepare a frame while the GPU still
        // draws the one before. Waiting for its end left the GPU idle until the
        // next list came, one to two milliseconds of every frame in every scene.
        // All that the CPU writes for the GPU rotates with the command slot.
        static const bool ahead=Crown::TestBuild()&&GetEnvironmentFlag(L"DX12_CROWN_AHEAD",true);
        WaitForPreviousFrame(ahead?D3D12FrameWaitPolicy::ReuseFrameSlot:D3D12FrameWaitPolicy::PreviousSubmission);
        if(IsDirect3DDeviceRemoved())return 4;
        // Resolve the submitted contact batch before driving any input,
        // switching backends, reading water loads or pinning a new pose.
        stage.game.FinishSubmitted();
        if(scripted)benchCapture.film.Collect();
        // Streamline frame: Reflex sleep + simulation-start marker, before input.
        DlssRuntime::BeginFrame();
        const auto now=Clock::now();
        const float dt=std::chrono::duration<float>(now-prev).count();
        prev=now;
        if(!i)controls.Clear(); // discard clicks received behind the loading screen
        auto input=controls.Read(w,dt,stage.game.hud,stage.width,stage.height);
        if(scripted)input.focus=true;   // the benchmark supplies all inputs
        if(bench.Active())bench.Drive(input,i>1?dt:0.f,stage.game);
        if(pause){
            pause=false;
            if(!stage.game.hud.failed)stage.game.hud.pause=true;
            input={};
        }
        Capture(w,!scripted&&!stage.game.hud.sheet.open&&input.focus&&!stage.game.hud.pause&&!stage.game.hud.failed);
        if(Crown::TestBuild()&&!scripted){
            Type(w,stage.game.hud.chat.open,stage.game.tongue);
            if(controls.typing&&i%6==0)PlaceWords(w,PlaceChat(stage.ui,stage.game.hud,stage.width,stage.height));
        }
        pix.Before(bench.t);
        if(!stage.Frame(input,i>1?dt:0.f)){
            std::printf("[Crown] draw failed frame=%u\n",i);
            return 5;
        }
        DlssRuntime::SetMarker(DlssRuntime::Marker::RenderSubmitEnd);
        const auto recorded=Clock::now();
        LARGE_INTEGER submit{};
        if(profile)QueryPerformanceCounter(&submit);
        if(!Direct3DSwapBuffers())return 6;
        const auto presented=Clock::now();
        stage.game.Submitted();
        pix.After();
        const auto simulated=Clock::now();
        if(profile||i%30u==0||dt>.05f){
            auto msOf=[](auto a,auto b){return std::chrono::duration<double,std::milli>(b-a).count();};
            // dt spans the PREVIOUS recording, its simulation and this
            // wait. Tag the current work to correlate it with the GPU.
            std::printf("[CrownFrame] frame=%u dt=%.3f wait=%.3f record=%.3f present=%.3f simulation=%.3f serial=%llu submit=%lld\n",
                i,1000*dt,msOf(beforeWait,now),msOf(now,recorded),msOf(recorded,presented),msOf(presented,simulated),
                stage.serial,submit.QuadPart);
        }
        if(i>5&&!stage.game.hud.pause&&input.focus){
            ms[samples++]=dt*1000;
            if(samples==ms.size()){
                std::sort(ms.begin(),ms.end());
                auto p=stage.game.Stats();
                std::printf("[CrownTime] lastFrame=%u n=%u p50=%.2f p95=%.2f max=%.2f newEdits=%u active=%d\n",
                    i,samples,ms[119],ms[227],ms.back(),p.sequence>=page?p.sequence-page:p.sequence,int(p.busy));
                samples=0;page=p.sequence;
            }
        }else samples=0;
        // Count only presented frames. Heavy contact can make thirty
        // displays last several seconds, obscuring real frame progress.
        if(i%30==0||now-reported>=std::chrono::milliseconds(205)){
            reported=now;
            auto p=stage.game.Stats();
            std::printf("[Crown] frame=%u dt=%.3f foot=%.1f,%.1f,%.1f aim=%.1f,%.1f,%.1f edits=%u casts=%u contacts=%u chain=%u lost=%u pause=%u\n",
                i,dt*1000,p.foot.x,p.foot.y,p.foot.z,p.target.x,p.target.y,p.target.z,
                p.sequence,p.casts,p.contacts,p.cascades,p.lost.cells,U(p.paused));
            std::fflush(stdout);
        }
        ++i;
    }
    return 0;
}
} // namespace

int Run(HWND w,int width,int height){
    SetWindowTextW(w,L"ISEKAI  |  Crown Fall");
    CrownShader::Boot("window");
    CrownShader::Ahead::Get().Start();
    if(!InitializeDirect3D12(w,width,height,D3D12Presentation::UncappedWindowed,true,true))return 1;
    auto stage=std::make_unique<Stage>();
    int status=stage->Init(width,height)?Loop(w,*stage):2;
    stage->game.FinishSubmitted();
    Capture(w,false);
    WaitForGpuIdle();
    benchCapture.Finish();
    stage->End();
    stage.reset();
    CleanUpDirect3D12();
    DestroyWindow(w);
    std::printf("[Crown] exit=%d\n",status);
    std::fflush(stdout);
    return status;
}
} // namespace CrownCity
