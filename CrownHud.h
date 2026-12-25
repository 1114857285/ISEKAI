#pragma once

#include "FracturePhysicsReport.h"
#include "DlssRuntime.h"
#include <DirectXMath.h>
#include <string>
#include <vector>
class GameUiSystem;
struct GameUiFrameDrawData;

namespace CrownCity {
struct BattleHud {
    bool active=false, aimed=false, tracking=false, guardTarget=false;
    unsigned outcome=0, alive=0, airborne=0, arrows=0, companies=0, inCompany=0;
    float life[2]{}, range=0, warning=0, wound=0, scored=0, wait=0;
    DirectX::XMFLOAT3 beacon{}; // view-space right, up, forward (metres)
};
enum class ModeChoice { None, Free, Battle };
unsigned HudLanguage(const GameUiSystem&);     // 0 Chinese, 1 English, 2 Japanese
ModeChoice PickMode(unsigned width,unsigned height,int x,int y);
struct Hud {
    // AI_NAV_CROWN_DAYS: the hour, who speaks, and how the lord's own land does.
    struct DayPanel {
        std::string clock,title,life;
        bool fast=false,land=false,thinking=false;
        unsigned folk=0;
        long long treasury=0;
        float prosperity=50;
        struct Line {
            std::string name,say;
            DirectX::XMFLOAT3 mouth{};
            float x=-1,y=-1,far_=0;             // on the screen, 0..1; m from the eye
        };
        std::vector<Line> lines;
        std::vector<std::string> log;           // J
        // AI_NAV_CROWN_LIFE: what lies in the yard, and the one that is looked at.
        float stores[8]{};
        std::vector<std::string> report;        // what has become of the holding while its lord was away
        float reportLeft=0;
        unsigned idle=0,hungry=0;
        struct Card {
            std::string name,title,doing;
            float need[4]{},heart=0;            // 0..1: food, water, rest, joy; how it feels
            bool tool=false,hidden=false;       // with an iron tool; indoors
            DirectX::XMFLOAT3 mouth{};
            float x=-1,y=-1,far_=0;
        } card;
    } day{};
    // AI_NAV_CROWN_CHAT: who can be spoken to, and the line that is being typed.
    struct ChatPanel {
        bool open=false,busy=false,loading=false,board=false,gate=false;      // board: a notice, to everybody
        std::vector<std::string> pinned;        // what hangs there, the newest first
        std::string near_,name,draft,composing,asked,outcome;
        float time=0;
        std::string hint,footer;                // instead of what is written there otherwise
    } chat{};
    // AI_NAV_CROWN_SHEET: the parchment, the ink on it, and what the craftsman makes of it. 0..1 from its upper left corner.
    struct SheetPanel {
        bool open=false,answer=false;           // answer: E
        std::vector<std::vector<DirectX::XMFLOAT2>> ink;
        struct Wash { float x0,y0,x1,y1; unsigned room; bool door; };
        std::vector<Wash> wash;
        struct Label { float x,y; std::string text; };
        std::vector<Label> labels;
        std::string note,maker,say;
        float time=0;
    } sheet{};
    ModeChoice hover=ModeChoice::None;
    BattleHud battle{};
    bool mortal=true,war=false,transforming=false;
    float charge=0.f, percent=0.f, impact=0.f, pulseCooldown=0.f, floodCooldown=0.f, rushCooldown=0.f, time=0.f;
    unsigned crowns=0, fallen=0, chain=0;
    float radius=0.f,height=0.f,moved=0.f;
    bool fast=false;
    bool targeting=false, pause=false, ready=true, failed=false;
    Fracture::PhysicsReport physics{};   // AI_NAV_FRACTURE_PHYSICS_SWITCH: the test build's physics panel
    bool loadView=false;
    unsigned element=0;     // AI_NAV_CROWN_ELEMENTS: 1..8 while they are in hand
    struct Flow {
        bool active=false,held=false,show=true,miss=false;
        unsigned view=0;
        float age=0,marked=0,high=0,low=0,air=0,hits=0,drained=0,residual=0;
    } flow{};
    struct LabPanel {
        unsigned station=0,tick=0,view=0,recipe=1,tornCells=0;
        unsigned reel=0;       // AI_NAV_CROWN_SHOW: what Play::Demo plays; ~0u: a film without hands
        bool free=false,edited=false,pins=true;
        float soil=0,air=0,ground=0,silt=0;
        struct Bank {
            float crestDrop=0,cut=0,fill=0,deepest=0,slide=0,width=0,discharge=0;
            bool sand=false;
            struct Slice {float before,now,depth;};
            static constexpr unsigned count=11;
            Slice profile[count]{};
        } bank[2]{};
        struct Failure {
            unsigned wet=0,site=0,released=0,tracked=0;
            bool split=false;
            unsigned breakKind=0,receiver=0,pieces=0;
            float force=0,shear=0,tip=0,travel=0,tilt=0,jointLoad=0,opening=0;
            float x=-1,y=-1,toX=-1,toY=-1,roofX=-1,roofY=-1;
        } waterLoad;
        struct Gauge{float h=0,speed=0,stain=0,x=-1,y=-1;bool upper=false;} gauge[6]{};
    } lab{};
    struct Water { float volume=0, area=0; bool active=false; } water{};   // AI_NAV_PHYSICS_WATER
    int shadowCache=-1;    // AI_NAV_CROWN_SHADOW_R2: -1 hidden (release), 0 off, 1 on (F11)
    float shadowHit=0;     // share of frames whose mid and far cascades both reuse the cache
};

// The line that is typed, in pixels: x,y of its caret, and the box (for an input method's list of words).
struct ChatPlace { int x=0,y=0,left=0,top=0,right=0,bottom=0; };
// Where on the parchment a point of the window is; false: beside it.
bool OnSheet(unsigned width,unsigned height,int x,int y,float& u,float& v);
ChatPlace PlaceChat(const GameUiSystem&,const Hud&,unsigned width,unsigned height);
// Use the presentation viewport (not the internal HDR / DLSS dimensions).
GameUiFrameDrawData MakeHud(GameUiSystem&, const Hud&, unsigned width, unsigned height,
                            float frameMs=0.f, bool hideControls=false,
                            DlssRuntime::Quality quality=DlssRuntime::Quality::Off,
                            int frameGeneration=-1);  // -1 unsupported, 0 off, 1 starting, n>=2 frames per render
}
