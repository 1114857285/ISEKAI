// AI_NAV: AI_NAV_GAME_UI AI_NAV_PLAYER_HUD
#include "CrownHud.h"
#include "CrownLab.h"
#include "CrownTestBuild.h"
#include "GameUiSystem.h"
#include "RuntimeEnvironment.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace CrownCity {
namespace {
using Ink = GameUiColor;
constexpr Ink velvet{.066f,.047f,.085f,.87f}, black{.027f,.019f,.041f,.85f};
constexpr Ink ivory{1.f,.961f,.824f,1.f}, gold{1.f,.775f,.375f,1.f};
constexpr Ink brass{.78f,.542f,.251f,.94f}, silk{.855f,.81f,.746f,1.f};
constexpr Ink ember{1.f,.445f,.244f,1.f};

Ink Fade(Ink c, float opacity) { c.a *= opacity; return c; }
float Unit(float n) { return std::clamp(n, 0.f, 1.f); }

GameUiLanguage Language(const GameUiSystem& ui) {
    // This scene deliberately skips the campaign Tick which consumes this setting.
    const auto name = GetEnvironmentPath(L"DX12_GAME_UI_LANGUAGE");
    if (name == L"en" || name == L"english") return GameUiLanguage::English;
    if (name == L"ja" || name == L"japanese") return GameUiLanguage::Japanese;
    if (name == L"zh" || name == L"chinese") return GameUiLanguage::SimplifiedChinese;
    return ui.Language();
}

float HudScale(unsigned width,unsigned height){
    return (std::max)(.8f,(std::min)(width/1600.f,height/900.f));
}

struct ModeBox {
    float x,y;
    static constexpr float w=204.f,h=44.f;
};
ModeBox ModeBounds(float w,float h,ModeChoice choice){
    return {w*.5f+(choice==ModeChoice::Battle?72.f:-140.f),h*.66f-31.f};
}

struct Canvas {
    GameUiSystem& ui;
    const GameUiLanguage lang;
    const float s, w, h;
    GameUiFrameDrawData frame;
    float plates = 0.f;

    Canvas(GameUiSystem& system, unsigned width, unsigned height)
        : ui(system), lang(Language(ui)),
          s(HudScale(width,height)),
          w(width / s), h(height / s) {
        frame.rects.reserve(480);
        frame.visible = true;
    }

    const char* T(const char* zh, const char* en, const char* ja) const {
        return lang == GameUiLanguage::English ? en : lang == GameUiLanguage::Japanese ? ja : zh;
    }
    void Text(float x, float y, float width, float size, const std::string& value, Ink color) {
        ui.AppendHudLabel(frame, value, x*s, y*s, width*s, size*s, color);
    }
    void Box(float x, float y, float width, float height, Ink color) {
        if (width <= 0.f || height <= 0.f || color.a <= 0.f) return;
        // Round edges together so adjacent spans share an edge at fractional DPI.
        const float l = std::round(x*s), t = std::round(y*s);
        const float r = std::round((x+width)*s), b = std::round((y+height)*s);
        frame.rects.push_back({l,t,(std::max)(1.f,r-l),(std::max)(1.f,b-t),color});
    }
    void Jewel(float x, float y, float r, Ink color) {
        const float step = r/3.f;
        for (int i=-2; i<=2; ++i) {
            const float a = r - step*std::abs(i);
            Box(x-a,y+(i-.5f)*step,2.f*a,step,color);
        }
    }
    // Cut corners, a shallow wine-coloured inset and fine brass fillets.
    void Plate(float x, float y, float width, float height) {
        plates += width*height;
        Box(x+6,y+3,width-12,height,Fade(black,.46f));
        Box(x,y+6,width,height-12,velvet);
        for (int i=0; i<3; ++i) {
            const float d = 6.f-2.f*i;
            Box(x+d,y+2*i,width-2*d,2,velvet);
            Box(x+d,y+height-2*i-2,width-2*d,2,velvet);
        }
        Box(x+6,y,width-12,1.35f,brass);
        Box(x+6,y+height-1.35f,width-12,1.35f,Fade(brass,.56f));
        Box(x+4,y+4,width-8,3,{.43f,.169f,.19f,.24f});
    }
};

void Crown(Canvas& c, float x, float y, bool fallen) {
    const Ink metal = fallen ? gold : Fade(silk,.56f);
    c.Box(x-9,y+6,18,2,metal);
    c.Box(x-9,y+2,18,fallen ? 3.f : 1.5f,metal);
    for (float side : {-1.f,1.f}) {
        c.Box(x+side*9-1.5f,y-4,3,7,metal);
        c.Box(x+side*6-1.5f,y-1,3,4,metal);
        c.Box(x+side*3-1.5f,y-3,3,6,metal);
    }
    c.Box(x-1.5f,y-7,3,10,metal);
    c.Jewel(x,y-7,3,fallen ? ivory : metal);
    if (fallen) c.Jewel(x,y+2,2.7f,ember);
}

void Ledger(Canvas& c, const Hud& hud) {
    const float x=24, y=22;
    const float ruin = Unit(hud.percent / 100.f);
    const auto crowns = (std::min)(hud.crowns,3u);
    const bool excavated=hud.moved>=1.f;
    c.Plate(x,y,354,excavated?119.f:88.f);
    c.Text(x+98,y+25,178,23,c.T("金冠神都","CROWN CITY","金冠の神都"),ivory);
    c.Box(x+195,y+14,1,22,Fade(brass,.68f));
    for (unsigned i=0;i<3;++i) Crown(c,x+218+29*i,y+26,i<crowns);
    c.Text(x+317,y+25,54,19,std::to_string(crowns)+"/3",crowns==3 ? gold : ivory);
    c.Box(x+17,y+45,320,1,Fade(brass,.56f));
    c.Box(x+17,y+43,320*ruin,3,gold);
    c.Jewel(x+17+320*ruin,y+44,4.5f,ivory);
    const auto count = hud.fallen <= 9999 ? std::to_string(hud.fallen) : "9999+";
    c.Text(x+96,y+65,168,18,c.T("倒塌 ","Fallen ","倒壊 ")+count,silk);
    char percent[16]{};
    std::snprintf(percent,sizeof(percent),"%.1f%%",ruin*100.f);
    c.Text(x+259,y+65,164,18,std::string(c.T("破坏 ","Ruin ","破壊 "))+percent,gold);
    if(excavated){
        char amount[36]{};
        std::snprintf(amount,sizeof(amount),"%.0f m³",hud.moved);
        c.Box(x+17,y+83,320,1,Fade(brass,.32f));
        c.Text(x+177,y+99,320,17,std::string(c.T("累计掀起土石   ","Earth displaced   ","掘削土量   "))+amount,silk);
    }
    if (hud.chain > 1) {
        const float rise=excavated?31.f:0.f;
        const float flash = Unit(hud.impact);
        c.Plate(x,y+96+rise,186,40);
        c.Jewel(x+16,y+116+rise,5+2*flash,ember);
        c.Text(x+96,y+116+rise,144,21,c.T("连锁  ","Chain x","連鎖  ")+std::to_string(hud.chain),
            flash>.45f ? ivory : gold);
    }
}

void Reticle(Canvas& c, const Hud& hud) {
    const float x=c.w*.5f, y=c.h*.5f, charge=Unit(hud.charge), hit=Unit(hud.impact);
    const bool full = charge >= .999f;
    const float breath = .5f+.5f*std::sin(hud.time*10.f);
    const Ink focus = full ? ivory : hud.targeting ? gold : Fade(ivory,.82f);
    // A lock adds inward teeth as well as changing colour. Leave the actual
    // contact point clear except for one outlined, high-contrast centre pip.
    const float gap = (hud.targeting ? 8.f : 12.f) - 2.f*charge;
    for (float sign : {-1.f,1.f}) {
        const float dx=x+sign*(gap+4);
        c.Box(dx-5,y-2,10,4,black);
        c.Box(dx-4,y-1,8,2,focus);
        c.Box(x-2,y+sign*(gap+2)-3,4,6,black);
        c.Box(x-1,y+sign*(gap+2)-2,2,4,focus);
        if (hud.targeting) {
            c.Box(dx-sign*3-2,y-5,4,10,black);
            c.Box(dx-sign*3-1,y-4,2,8,focus);
        }
        if (hit>0.f) {
            const float spread=16+24*(1-hit);
            for (float side : {-1.f,1.f}) {
                c.Jewel(x+spread*side,y+spread*sign,3+3*hit,Fade(ember,hit));
                c.Jewel(x+spread*side,y+spread*sign,2,Fade(ivory,hit));
            }
        }
    }
    c.Box(x-2.5f,y-2.5f,5,5,black);
    c.Box(x-1.5f,y-1.5f,3,3,focus);
    if (charge<=0) return;
    c.Box(x-66,y+29,132,7,black);
    for (float side : {-1.f,1.f}) {
        const float start=side<0 ? x-6-58*charge : x+6;
        c.Box(start,y+31,58*charge,3,full ? ivory : gold);
        c.Jewel(x+side*(6+58*charge),y+32.5f,3,ivory);
    }
    c.Jewel(x,y+32.5f,8,black);
    c.Jewel(x,y+32.5f,full ? 5+2*breath : 4,full ? ivory : gold);
    char radius[32]{};
    std::snprintf(radius,sizeof(radius),"  %.0f m",hud.radius);
    c.Plate(x-86,y+45,172,30);
    c.Text(x,y+60,164,17,std::string(c.T("冲击半径","Radius","衝撃半径"))+radius,full?gold:ivory);
}

void Binding(Canvas& c, float x, float y, float keyWidth, float captionWidth,
             const char* key, std::string caption, float cooldown=0.f, bool active=false) {
    const bool cooling=cooldown>0;
    const Ink accent=cooling ? silk : active ? ivory : gold;
    c.Box(x,y-14,keyWidth,28,Fade(accent,active ? .24f : .105f));
    c.Box(x,y+13,keyWidth,1.5f,Fade(accent,.85f));
    c.Text(x+keyWidth*.5f,y,keyWidth-6,18,key,accent);
    if (cooling) {
        char seconds[20]{};
        if (cooldown>9.9f) std::snprintf(seconds,sizeof(seconds)," %.0fs",std::ceil(cooldown));
        else std::snprintf(seconds,sizeof(seconds)," %.1fs",std::ceil(cooldown*10.f)*.1f);
        caption+=seconds;
    }
    c.Text(x+keyWidth+captionWidth*.5f,y,captionWidth-4,18,caption,cooling ? silk : ivory);
}

void FlowPanel(Canvas& c,const Hud& h){
    const auto& f=h.flow;
    const float x=24,y=22;
    constexpr Ink cyan{.32f,.91f,.97f,1},rose{1,.42f,.72f,1};
    c.Box(x,y,400,202,{.014f,.029f,.056f,.92f});
    c.Box(x,y,3,202,cyan);
    const char* view=f.view==1?c.T("俯视","Plan","真上"):f.view==2?c.T("侧视","Side","側面"):
        f.view==3?c.T("下游回望","Return","下流から"):c.T("准星","Aim","照準");
    char line[150];
    std::snprintf(line,sizeof(line),"%s    %s    %s    %.2f s",
                  c.T("水流示踪","Flow lab","水流追跡"),view,f.held?c.T("定格","Held","停止"):c.T("实时","Live","再生"),f.age);
    c.Text(x+200,y+21,383,17,line,ivory);
    if(f.miss||(!f.marked&&f.age>0))
        c.Text(x+200,y+51,376,15,c.T("瞄准有水的地方再按 T","Aim at exposed water and press T","水面を狙って T"),ember);
    else{
        std::snprintf(line,sizeof(line),c.T("标记 %.1f m³     已落水 %.1f m³","Dose %.1f m³    Landed %.1f m³","標識 %.1f m³    着水 %.1f m³"),f.marked,f.hits);
        c.Text(x+200,y+51,378,15,line,gold);
    }
    std::snprintf(line,sizeof(line),c.T("上层 %.1f   空中 %.1f   下层 %.1f m³","Top %.1f   Air %.1f   Low %.1f m³","上層 %.1f   空中 %.1f   下層 %.1f m³"),f.high,f.air,f.low);
    c.Text(x+200,y+76,380,14,line,ivory);
    std::snprintf(line,sizeof(line),c.T("排水 %.2f    水量差 %+.4f m³","Drained %.2f    Error %+.4f m³","排出 %.2f    誤差 %+.4f m³"),f.drained,f.residual);
    c.Text(x+200,y+98,380,14,line,silk);
    if(f.show){
        c.Text(x+79,y+124,112,14,c.T("流速箭头","Velocity","速度"),cyan);
        c.Text(x+200,y+124,112,14,c.T("标记水","Dye","標識水"),gold);
        c.Text(x+321,y+124,112,14,c.T("入水冲击","Impact","衝撃"),rose);
    }else c.Text(x+200,y+124,375,14,c.T("原始材质","Water shading","通常の水面"),silk);
    c.Box(x+16,y+141,368,1,{.24f,.36f,.42f,.75f});
    c.Text(x+200,y+159,382,14,c.T("F2 定格    . 单步    Tab 视角    F5 着色","F2 Hold   . Step   Tab View   F5 Dye","F2 停止   . 送り   Tab 視点   F5 色"),ivory);
    c.Text(x+200,y+182,382,14,f.view?c.T("W S 远近    鼠标 环绕    F3 退出","W S Zoom   Mouse Orbit   F3 Exit","W S ズーム   マウス 回転   F3 終了"):
                                     c.T("T 重新标记    F3 退出","T New pulse    F3 Exit","T 再注入    F3 終了"),silk);
    if(!f.view)Reticle(c,h);
}

void Engagement(Canvas& c,const Hud& hud){
    auto& b=hud.battle;
    const float x=c.w*.5f;
    const float panel=(std::min)(1000.f,c.w-450.f);
    const float wing=(panel-322.f)*.5f;
    const bool duel=b.life[1]>0;
    c.Plate(x-panel*.5f,20,panel,72);
    for(unsigned i=0;i<2;++i){
        const float left=i?x+161:x-panel*.5f+16;
        const float span=wing-16;
        const auto tone=i?gold:ember;
        const char* leader=i?c.T("神明","Deity","神明"):c.T("魔王","Demon Lord","魔王");
        const std::string hp=std::to_string(unsigned(std::ceil(100*b.life[i])))+"%";
        c.Text(left+.5f*span,44,span,20,std::string(leader)+"     "+hp,tone);
        c.Box(left,62,span,8,black);
        const float health=b.life[i]*span;
        c.Box(left+(i?span-health:0),62,health,8,tone);
        c.Box(left+(i?span-health:0),62,health,2,Fade(ivory,.45f));
    }
    for(float s:{-1.f,1.f})c.Jewel(x+146*s,56,5,brass);
    const std::string count=std::string(c.T("弓卫  ","Archers  ","弓兵  "))+std::to_string(b.alive)+
        "    "+std::to_string(b.companies)+c.T(" 队"," squads"," 部隊");
    c.Text(x,41,270,20,count,gold);
    const std::string detail=b.airborne?
        std::string(c.T("击飞  ","Airborne  ","吹き飛び  "))+std::to_string(b.airborne):
        b.arrows?std::string(c.T("飞箭  ","Incoming  ","飛来中  "))+std::to_string(b.arrows):
        duel?c.T("击败神明和弓卫","Defeat the deity and archers","神明と弓兵を倒せ"):
        c.T("肃清弓卫","Hunt the archers","残りの弓兵を倒せ");
    c.Text(x,67,276,16,detail,ivory);
    if(b.warning>0){
        c.Plate(x-122,106,244,36);
        c.Text(x,123,222,17,c.T("神明蓄力    横移躲避","Divine cast    Strafe","神明の詠唱    横へ回避"),gold);
        c.Box(x-107,137,214*b.warning,3,ember);
    }
    if(b.wound>0){
        const float w=Unit(b.wound*2);
        c.Box(0,0,8,c.h,Fade(ember,w));c.Box(c.w-8,0,8,c.h,Fade(ember,w));
    }
    // The marker follows the unjittered 58 degree player view, in HUD
    // units. Keep an edge cue when the player turns away from the active target.
    const float z=b.beacon.z;
    const float k=.902f*c.h/(std::max)(.1f,z);
    float dx=k*b.beacon.x,dy=-k*b.beacon.y;
    if(z<.1f){dx=b.beacon.x<0?-c.w:c.w;dy=0;}
    float squeeze=(std::max)({1.f,std::abs(dx)/(x-40.f),std::abs(dy)/(c.h*.5f-164.f)});
    float mx=x+dx/squeeze,my=c.h*.5f+dy/squeeze;
    if(b.range>0&&(std::abs(mx-x)>32||std::abs(my-c.h*.5f)>35)){
        c.Jewel(mx,my,10,black);c.Jewel(mx,my,7,b.guardTarget?ember:gold);c.Jewel(mx,my,3,ivory);
    }
    if(b.aimed||b.scored>0){
        for(float sx:{-1.f,1.f})for(float sy:{-1.f,1.f})
            c.Jewel(x+sx*15,c.h*.5f+sy*15,b.scored>0?4.f:2.f,b.scored>0?ember:gold);
    }
}

void Result(Canvas& c,const Hud& h){
    const float x=c.w*.5f,y=c.h*.57f;
    const auto& b=h.battle;
    const bool win=b.outcome==1;
    c.Box(0,0,c.w,c.h,Fade(black,.19f));
    c.Plate(x-304,y-88,608,176);
    Crown(c,x,y-89,win);
    c.Text(x,y-47,532,30,win?c.T("神都陷落","The city has fallen","神都陥落"):
        c.T("魔王败退","The Demon Lord has fallen","魔王敗退"),win?gold:ember);
    const std::string recap=std::string(c.T("击败弓卫  ","Archers defeated  ","倒した弓兵  "))+std::to_string(1000-b.alive)+" / 1000";
    c.Text(x,y-5,540,19,recap,ivory);
    Binding(c,x-211,y+44,44,135,"R",c.T("再战","Rematch","再戦"));
    Binding(c,x-10,y+44,44,183,"B",c.T("自由破坏","Free destruction","自由破壊"));
}

// AI_NAV_CROWN_DAYS: while N is held, time runs.
void Overnight(Canvas& c,const Hud& hud,float x,float y){
    c.Plate(x,y,326,42);
    Binding(c,x+12,y+21,38,264,"N",hud.day.clock.empty()?c.T("按住，时间快走","Hold: time runs","長押しで時間を進める"):
        hud.day.clock+(hud.day.fast?"  >>":c.T("  按住快走","  hold to run","  長押しで進む")),0,hud.day.fast);
}
// The lord's own land: a name, the hour, heads, coins, and how it does.
void Holding(Canvas& c,const Hud& hud){
    const auto& d=hud.day;
    const float x=20,y=22,w=372;
    c.Plate(x,y,w,d.life.empty()?170.f:196.f);
    c.Text(x+92,y+26,160,22,d.title.empty()?c.T("开拓地","Holding","開拓地"):d.title,ivory);
    c.Box(x+184,y+14,1,24,Fade(brass,.68f));
    c.Text(x+276,y+26,170,17,d.clock+(d.fast?"  >>":""),d.fast?gold:silk);
    c.Box(x+16,y+46,w-32,1,Fade(brass,.5f));
    c.Text(x+92,y+66,166,18,c.T("人口  ","People  ","人口  ")+std::to_string(d.folk)+(d.idle?c.T("  闲 ","  idle ","  手空き ")+std::to_string(d.idle):""),d.hungry?ember:ivory);
    c.Text(x+276,y+66,176,18,c.T("金库  ","Treasury  ","金庫  ")+std::to_string(d.treasury),gold);
    c.Text(x+58,y+95,84,16,c.T("繁荣度","Prosperity","繁栄度"),silk);
    c.Box(x+108,y+91,206,8,black);
    c.Box(x+108,y+91,206*Unit(d.prosperity/100),8,d.prosperity<30?ember:gold);
    c.Text(x+342,y+95,46,17,std::to_string(int(d.prosperity+.5f)),ivory);
    // What lies in the yard, each with its colour.
    c.Box(x+16,y+113,w-32,1,Fade(brass,.35f));
    static constexpr struct { unsigned ware; const char* name[3]; Ink ink; } goods[]={{0,{"粮","Food","食"},{.80f,.64f,.33f,1}},{2,{"木","Wood","木"},{.52f,.33f,.17f,1}},{3,{"石","Stone","石"},{.62f,.60f,.56f,1}},
        {4,{"矿","Ore","鉱"},{.60f,.31f,.20f,1}},{5,{"炭","Coal","炭"},{.20f,.20f,.21f,1}},{6,{"铁","Iron","鉄"},{.50f,.56f,.62f,1}},{7,{"器","Tools","具"},{.72f,.76f,.80f,1}}};
    for(int k=0;k<7;++k){
        const auto& o=goods[k];const float at=x+36+50.f*k;
        c.Box(at-15,y+123,30,3,o.ink);
        c.Text(at,y+138,48,c.lang==GameUiLanguage::English?12.f:15.f,o.name[c.lang==GameUiLanguage::English?1:c.lang==GameUiLanguage::Japanese?2:0],silk);
        c.Text(at,y+156,48,16,std::to_string(int(d.stores[o.ware]+.5f)),d.stores[o.ware]<1?Fade(silk,.45f):ivory);
    }
    if(!d.life.empty())c.Text(x+w*.5f,y+180,w-24,16,c.T("这几天：","These days: ","この数日：")+d.life,ember);
}
// What the steward has written down while the lord was away.
void Report(Canvas& c,const Hud& hud){
    const auto& d=hud.day;
    if(d.report.empty()||hud.chat.open||hud.pause)return;
    float w=420;
    for(const auto& l:d.report)w=(std::max)(w,(std::min)(c.w-60,c.ui.HudLabelWidth(l,1e5f,17*c.s)/c.s+56));
    const float h=36.f+27.f*d.report.size(),x=(std::max)(.5f*(c.w-w),(std::min)(412.f,c.w-w-12)),y=c.h*.12f,a=std::clamp(d.reportLeft*.7f,0.f,1.f);
    c.Box(x-3,y-3,w+6,h+6,{0,0,0,.30f*a});
    c.Box(x,y,w,h,{.93f,.88f,.74f,.95f*a});
    c.Box(x,y,w,3,{.52f,.30f,.10f,a});
    for(size_t k=0;k<d.report.size();++k)c.Text(x+.5f*w,y+26+27.f*k+(k?6.f:0.f),w-30,k?17.f:21.f,d.report[k],{.16f,.10f,.05f,a});
}
// AI_NAV_CROWN_LIFE. Who is looked at: what that one is about, and what it lacks.
void Card(Canvas& c,const Hud& hud){
    const auto& d=hud.day.card;
    if(d.name.empty()||hud.chat.open||hud.pause)return;
    const float w=268,h=136;
    const bool seen=d.x>=0&&!d.hidden;
    const float x=seen?std::clamp(d.x*c.w+44+330/std::max(1.6f,d.far_),14.f,c.w-w-14):c.w-w-24,y=seen?std::clamp(d.y*c.h-40,216.f,c.h-h-90):c.h*.5f-.5f*h;
    c.Plate(x,y,w,h);
    c.Text(x+.5f*w,y+20,w-20,18,d.name+(d.title.empty()?"":"  "+d.title),gold);
    c.Text(x+.5f*w,y+43,w-16,15,d.doing,ivory);
    c.Box(x+14,y+58,w-28,1,Fade(brass,.4f));
    static constexpr const char* name[4][3]={{"饱","Food","食"},{"水","Water","水"},{"觉","Rest","眠"},{"乐","Joy","楽"}};
    const int g=c.lang==GameUiLanguage::English?1:c.lang==GameUiLanguage::Japanese?2:0;
    for(int k=0;k<4;++k){
        const float at=x+14+124.f*(k%2),up=y+72+22.f*(k/2);
        c.Text(at+16,up,34,g==1?12.f:15.f,name[k][g],silk);
        c.Box(at+36,up-4,76,7,black);
        c.Box(at+36,up-4,76*Unit(d.need[k]),7,d.need[k]<.25f?ember:Ink{.36f,.62f,.42f,1});
    }
    c.Text(x+.5f*w,y+119,w-20,14,std::string(c.T("心情 ","Mood: ","気分 "))+(d.heart<.3f?c.T("很差","miserable","最悪"):d.heart<.48f?c.T("不太好","low","いまひとつ"):d.heart<.66f?c.T("还行","fair","まあまあ"):c.T("很好","good","よい"))+
        (d.tool?c.T("    手里有铁器","    has an iron tool","    鉄の道具あり"):""),d.heart<.3f?ember:silk);
}
// J: what the will of the world has noticed, and what it made of it.
std::vector<std::string> Fold(const std::string& text,float most);
void WorldLog(Canvas& c,const Hud& hud){
    if(hud.day.log.empty())return;
    std::vector<std::pair<std::string,bool>> rows;
    for(size_t k=0;k<hud.day.log.size();++k){bool first=true;for(auto& l:Fold(hud.day.log[k],27)){rows.push_back({l,first&&k==0});first=false;}}
    if(rows.size()>26)rows.resize(26);
    const float w=470,h=22.f*rows.size()+20,x=c.w-w-24,y=66;
    c.Box(x,y,w,h,{.02f,.025f,.04f,.80f});
    float at=y+20;
    for(const auto& [l,head]:rows){c.Text(x+w*.5f,at,w-20,15,l,head?gold:silk);at+=22;}
}
void TravellerControls(Canvas& c,const Hud& hud){
    const float x=c.w*.5f,y=c.h-46.f;
    const float side=c.w<1240.f?y-58.f:y;
    if(hud.day.land){Holding(c,hud);Card(c,hud);Report(c,hud);}
    else{
        c.Plate(20,22,275,44);
        Crown(c,45,44,false);
        c.Text(169,44,230,18,hud.war?c.T("神战  /  凡人","Crown War  /  Mortal","神戦  /  人間"):
            c.T("自由破坏  /  凡人","Free destruction  /  Mortal","自由破壊  /  人間"),gold);
    }
    c.Plate(18,side-22,392,44);
    Binding(c,28,side,68,64,"WASD",c.T("移动","Move","移動"));
    Binding(c,166,side,64,72,"Shift",c.T("疾跑","Sprint","ダッシュ"),0,hud.fast);
    Binding(c,308,side,34,64,"Z",c.T("慢走","Walk","歩く"));
    c.Plate(x-193,y-25,386,50);
    Binding(c,x-177,y,44,310,"G",hud.war?
        c.T("变身魔王，开启神战","Transform and start the war","魔王に変身して開戦"):
        c.T("变身混世魔王","Become the Demon Lord","魔王に変身"),0,true);
    c.Plate(c.w-344,side-22,326,44);
    if(hud.day.land)Binding(c,c.w-332,side,38,128,"J",c.T("世界记录","World log","世界の記録"),0,!hud.day.log.empty());
    else Binding(c,c.w-332,side,38,128,"B",hud.war?
        c.T("自由破坏","Free mode","自由破壊"):c.T("神战","Crown War","神戦"));
    Binding(c,c.w-159,side,52,80,"Esc",c.T("暂停","Pause","一時停止"));
    if(Crown::TestBuild()&&!hud.war)Overnight(c,hud,c.w-344,side-73);
    if(hud.day.land){c.Plate(c.w-344,side-124,326,44);Binding(c,c.w-332,side-102,38,260,"P",c.T("铺开羊皮纸，画图造房","Unroll parchment, draw a house","羊皮紙を広げて家を描く"),0,hud.sheet.open);}
}

// AI_NAV_CROWN_ELEMENTS. The seven in a row; the one in hand is lit.
void ElementBar(Canvas& c,const Hud& hud){
    struct Row {const char* zh;const char* en;const char* ja;Ink ink;};
    static const Row rows[]={
        {"水","Water","水",{.30f,.66f,.95f,1}},{"冰","Cold","氷",{.66f,.93f,1.f,1}},{"火","Fire","火",{1.f,.47f,.13f,1}},
        {"雷","Storm","雷",{.78f,.66f,1.f,1}},{"风","Wind","風",{.72f,.95f,.80f,1}},{"土","Earth","土",{.83f,.62f,.36f,1}},{"雨","Rain","雨",{.47f,.60f,.86f,1}},{"引","Pull","引",{.86f,.52f,.98f,1}}};
    constexpr float cell=74,tall=52;
    const float w=cell*8+16,x=(c.w-w)*.5f,y=c.h-(hud.lab.station?tall+44:158.f);
    c.Plate(x,y,w,tall);
    for(unsigned k=0;k<8;++k){
        const auto& r=rows[k];
        const float mid=x+8+cell*(k+.5f);
        const bool on=hud.element==k+1;
        if(on){c.Box(mid-cell*.5f+3,y+5,cell-6,tall-10,Fade(r.ink,.20f));c.Box(mid-cell*.5f+3,y+tall-8,cell-6,3,r.ink);}
        const char digit[2]={char('1'+k),0};
        c.Text(mid-21,y+tall*.5f,20,13,digit,on?ivory:Fade(silk,.62f));
        c.Text(mid+7,y+tall*.5f,46,on?21.f:18.f,c.T(r.zh,r.en,r.ja),on?r.ink:Fade(r.ink,.66f));
    }
    c.Text(c.w*.5f,y+tall+17,620,14,c.T("按住左键施放    1–8 选择    X 收起","Hold left button to cast    1–8 choose    X put away","左ボタン長押しで発動    1–8 選択    X しまう"),Fade(ivory,.86f));
}

void Controls(Canvas& c, const Hud& hud) {
    const float y=c.h-46, x=c.w*.5f-374;
    const bool stack = c.w<1599;
    const float sideY = stack ? y-57 : y;
    c.Plate(18,sideY-22,404,44);
    Binding(c,28,sideY,68,64,"WASD",c.T("移动","Move","移動"));
    Binding(c,160,sideY,76,58,"Space",c.T("上升","Up","上昇"));
    Binding(c,294,sideY,62,62,"Ctrl",c.T("下降","Down","下降"));
    c.Plate(18,sideY-73,270,42);
    Binding(c,28,sideY-52,35,104,"E",c.T("加速飞行","Fly fast","加速飛行"),0,hud.fast);
    char height[20]{};
    std::snprintf(height,sizeof(height),"%.0f m",hud.height);
    c.Text(219,sideY-52,114,17,height,silk);
    if(hud.battle.active){
        const auto& b=hud.battle;
        c.Plate(c.w-296,sideY-124,278,42);
        std::string seek=b.tracking?
            (b.guardTarget?std::string(c.T("弓阵  ","Squad  ","弓隊  "))+std::to_string(b.inCompany)+"   ":c.T("神明  ","Deity  ","神明  "))+std::to_string(int(b.range))+" m":
            c.T("按住锁定弓阵","Hold to aim at squad","長押しで弓隊を狙う");
        Binding(c,c.w-282,sideY-103,35,216,"F",seek,0,b.tracking);
    }
    c.Plate(c.w-296,sideY-73,278,42);
    Binding(c,c.w-282,sideY-52,35,216,"B",hud.battle.active?
        c.T("返回自由破坏","Free destruction","自由破壊へ"):c.T("神战  千弓齐射","War   1,000 archers","神戦  千人の弓兵"));
    if(Crown::TestBuild()&&!hud.battle.active)Overnight(c,hud,c.w-344,sideY-124);
    c.Plate(c.w-296,sideY-22,278,44);
    Binding(c,c.w-285,sideY,35,80,"R",c.T("复原","Reset","復元"));
    Binding(c,c.w-170,sideY,51,96,"Esc",c.T("暂停","Pause","一時停止"));

    const bool charging=hud.charge>0;
    c.Plate(x,y-26,748,52);
    Binding(c,x+12,y,90,197,c.T("左键","LMB","左ボタン"),
        charging ? c.T("松开释放","Release","離して発射") :
                   c.T("点击 / 长按蓄力","Tap / Hold","単押し・長押し"),0.f,charging);
    Binding(c,x+311,y,90,141,c.T("右键","RMB","右ボタン"),
        c.T("震地","Quake","地響き"),hud.pulseCooldown);
    Binding(c,x+542,y,74,128,"Shift",c.T("冲撞","Rush","突進"),hud.rushCooldown);
}

// Fixed gauge numbers stay consistent between the client and the replay.
// Same physical and vertical scales on both centre sections. Use the real
// lower-layer sample even where suspended sediment hides the bed in 3D.
void BankProfiles(Canvas& c,const Hud::LabPanel& lab,float y,Ink panel,Ink water){
    constexpr float width=328,bar=26;
    const float left=c.w-width-24,mid=left+width*.5f;
    c.Box(left,y,width,lab.station==11?314.f:288.f,panel);
    c.Text(mid,y+17,width-12,14,c.T("纵剖面   白线为原土面   蓝色为水","Profile    White datum    Blue water","縦断面   白線は元の地盤   青は水"),ivory);
    for(int k=0;k<2;++k){
        const auto& b=lab.bank[k];
        const auto tint=b.sand?gold:ember;
        const float top=y+31+109*k;
        char line[180];
        std::snprintf(line,sizeof(line),c.T("G%u   %s    滑塌 %.1f m³","G%u   %s    Slide %.1f m³","G%u   %s    崩落 %.1f m³"),
            2+3*k,b.sand?c.T("干沙","Sand","乾砂"):c.T("黏土","Clay","粘土"),b.slide);
        c.Text(mid,top+11,width-12,15,line,tint);
        for(unsigned i=0;i<b.count;++i){
            const auto& q=b.profile[i];
            const float x=mid+bar*(float(i)-b.count*.5f);
            auto Y=[&](float value){return top+105-7.2f*std::clamp(value+3.f,0.f,11.f);};
            c.Box(x,Y(q.now),bar-1,Y(-3)-Y(q.now),Fade(tint,.79f));
            c.Box(x,Y(q.now+q.depth),bar-1,Y(q.now)-Y(q.now+q.depth),Fade(water,.68f));
            c.Box(x+2,Y(q.before)-1,bar-4,2,ivory);
        }
    }
    if(lab.station==11)c.Text(mid,y+268,width-8,14,c.T("湿沙化成泥浆   黏土泡软滑塌","Wet sand runs, soaked clay slides","濡れ砂は流れ、粘土は軟化して崩れる"),ivory);
    if(lab.station==11)c.Text(mid,y+292,width-8,14,lab.recipe==2?c.T("C  改为整段突然垮掉","C   Sudden collapse","C   一気に決壊"):c.T("C  改为慢慢冲开","C   Slow erosion","C   ゆっくり侵食"),ivory);
    else c.Text(mid,y+268,width-8,14,lab.recipe>=3?c.T("C  改为直接放水","C   Switch to flood only","C   放流のみ"):
        c.T("C  改为掏两次坡脚再放水","C   Cut twice before flood","C   法尻を二度掘って放流"),ivory);
}
void LabPanel(Canvas& c,const Hud& h){
    const auto& a=h.lab;
    const auto& f=h.flow;
    constexpr Ink slate{.011f,.021f,.038f,.89f},ice{.43f,.92f,.99f,1},pink{1,.40f,.67f,1};
    const char* names[]={c.T("三跨桥","Bridge","三連橋"),c.T("直沟","Flume","水路"),
        c.T("山谷","Valley","渓谷"),c.T("街区","Street","街路"),
        a.station==5&&a.recipe==3?c.T("完整墙","Intact wall","無傷の壁"):c.T("爆破放水","Breach","爆破放水"),
        c.T("洪水冲城","Flood","市街洪水"),
        c.T("海崖拍岸","Cliff","崖と波"),c.T("落石入水","Drop","落石"),c.T("魔弹入水","Orb","魔弾"),
        c.T("土坝对照","Banks","土堤比較"),c.T("溃堤","Levee","破堤"),c.T("元素","Elements","元素")};
    const char* eyes[]={c.T("全景","Overview","全景"),c.T("俯视","Plan","真上"),
        c.T("侧视","Side","側面"),c.T("下游","Return","下流"),c.T("近景","Detail","近景")};
    const float left=24,top=22,cx=left+185;
    if(a.station==12&&a.free){
        // On foot among the elements: the ground is the instrument.
        c.Box(left,top,362,58,slate);c.Box(left,top,3,58,ice);
        c.Text(left+182,top+19,340,17,c.T("元素实验场","Element ground","元素の実験場"),ivory);
        c.Text(left+182,top+41,346,13,c.T("G 变身   R 重来   − / = 换场   F1 观察","G Transform  R Reset  − / = Station  F1 Observe","G 変身  R やり直し  − / = 移動  F1 観察"),silk);
        return;
    }
    c.Box(left,top,370,177,slate);
    c.Box(left,top,3,177,ice);
    char line[200]{};
    std::snprintf(line,sizeof(line),"%s    %02u   /   %s",
        c.T("水与破坏实验场","Flow lab","水と破壊の実験場"),a.station,names[a.station-1]);
    c.Text(cx,top+22,352,18,line,ivory);
    const char* status=f.held?c.T("定格","Held","停止"):a.edited?c.T("自由实验","Manual","自由実験"):c.T("标准实验","Standard","標準実験");
    const char* solver=h.physics.mode==1?"GPU 120":h.physics.mode==2?"GPU 60":"Jolt";
    if(!a.edited&&!f.held&&a.station==5)status=a.tick<=180?c.T("爆破","Blast","爆破"):c.T("已放水","Flood","放水中");
    if(!a.edited&&!f.held&&a.station==6)status=c.T("仅洪水","Flood only","洪水のみ");
    if(!a.edited&&!f.held&&a.station==9&&a.recipe==2)status=c.T("双弹","Twin","二連弾");
    if(!a.edited&&!f.held&&a.station==5){
        if(a.tornCells)status=c.T("水压冲脱","Torn away","流出");
        else if(a.waterLoad.opening>0)status=c.T("裂缝受压","Loaded","加圧");
        else if(a.recipe==3)status=a.tick<=180?c.T("待放水","Ready","放流前"):c.T("仅洪水","Flood only","洪水のみ");
    }
    if(!a.edited&&!f.held&&a.station==10&&a.recipe==2)status=c.T("土质互换","Swapped","土壌交換");
    if(!a.edited&&!f.held&&a.station==10&&a.recipe>=3){
        status=a.tick<Lab::firstCut?c.T("原坡","Intact","原地盤"):
               a.tick<Lab::secondCut?c.T("初挖","Cut 1","掘削 1"):
               a.tick<=Lab::fillDelay?c.T("扩挖","Cut 2","掘削 2"):c.T("已放水","Flood","放流中");
    }
    std::snprintf(line,sizeof(line),"%s   %s   %s   %.2f s",solver,status,
        a.free?c.T("魔王","Player","魔王"):eyes[a.view],a.tick/90.);
    c.Text(cx,top+49,355,15,line,f.held?gold:ice);
    c.Box(left+17,top+66,336,1,{.22f,.39f,.51f,.72f});
    std::snprintf(line,sizeof(line),c.T("水量 %.0f m³    悬沙 %.1f m³","Water %.0f m³   Silt %.1f m³","水量 %.0f m³   浮遊砂 %.1f m³"),h.water.volume,a.silt);
    c.Text(cx,top+84,348,14,line,ivory);
    if(a.station==11){
        c.Text(cx,top+107,350,14,c.T("决口宽   /   深   /   出流","Breach width  /  depth  /  flow","決壊幅   /   深さ   /   流量"),silk);
        for(int k=0;k<2;++k){
            const auto& b=a.bank[k];
            std::snprintf(line,sizeof(line),"%s    %.0f m    %.1f m    %.0f m³/s",
                b.sand?c.T("干沙","Sand","乾砂"):c.T("黏土","Clay","粘土"),b.width,b.crestDrop,b.discharge);
            c.Text(cx,top+132+23*k,351,14,line,b.sand?gold:Ink{1,.54f,.32f,1});
        }
        if(a.pins&&!a.free)BankProfiles(c,a,top+50,slate,ice);
    }else if(a.station==10){
        c.Text(cx,top+107,350,14,c.T("中心堤顶降低量  /  当前挖方","Crest loss  /  Current cut","中央天端の低下量  /  洗掘量"),silk);
        for(int k=0;k<2;++k){
            const bool sand=a.bank[k].sand;
            const auto& soil=a.bank[k];
            std::snprintf(line,sizeof(line),"G%d–%d    %s    %.2f m    %.1f m³",1+3*k,3+3*k,
                sand?c.T("干沙","Sand","乾砂"):c.T("黏土","Clay","粘土"),soil.crestDrop,soil.cut);
            c.Text(cx,top+132+23*k,351,14,line,sand?gold:Ink{1,.54f,.32f,1});
        }
        if(a.pins&&!a.free){
            BankProfiles(c,a,top+50,slate,ice);
            c.Box(c.w-352,top+340,328,29,slate);
            c.Text(c.w-188,top+354,318,13,h.loadView?
                c.T("F4  蓝 原状   橙 挖深   绿 沉积","F4   Blue intact, orange cut, green fill","F4  青 原状   橙 洗掘   緑 堆積"):
                c.T("F4  查看挖深与沉积","F4   Show cut and fill","F4  洗掘と堆積"),h.loadView?gold:ice);
        }
    }else{
        std::snprintf(line,sizeof(line),c.T("挖方 %.0f m³   在空 %.0f   刚体 %u","Soil %.0f m³   Air %.0f   Bodies %u","掘削 %.0f m³  空中 %.0f   剛体 %u"),a.soil,a.air,h.physics.bodies);
        c.Text(cx,top+107,350,14,line,silk);
        if(f.marked>0){
            std::snprintf(line,sizeof(line),c.T("标记 %.1f m³   已落水 %.1f m³","Dye %.1f m³   Landed %.1f m³","標識 %.1f m³   着水 %.1f m³"),f.marked,f.hits);
            c.Text(cx,top+132,351,14,line,gold);
            std::snprintf(line,sizeof(line),c.T("上 %.1f   空 %.1f   下 %.1f m³","Top %.1f  Air %.1f  Low %.1f m³","上 %.1f   空 %.1f   下 %.1f m³"),f.high,f.air,f.low);
            c.Text(cx,top+155,353,14,line,ivory);
        }else{
            c.Text(cx,top+141,346,15,f.active?c.T("等待上游染色","Waiting for pulse","上流に注入待ち"):
                c.T("准备放水","Preparing inflow","放流準備"),silk);
        }
    }
    if(f.show){
        c.Box(left,top+181,370,31,slate);
        c.Text(left+70,top+196,104,14,c.T("速度箭头","Velocity","速度"),ice);
        c.Text(cx,top+196,107,14,c.T("标记水","Dye","標識水"),gold);
        c.Text(left+300,top+196,110,14,c.T("入水冲击","Impact","着水衝撃"),pink);
    }
    const auto& m=a.waterLoad;
    const bool panel=a.pins&&!a.free&&(m.site||m.released||a.station==4||a.station==6);
    float loadY=top+(f.show?216.f:181.f);
    if(a.station==5||a.station==9){
        const bool wall=a.station==5;
        const char* hint=wall?
            (a.recipe==3?c.T("C  先打一炮再放水","C   Strike once, then flood","C   一発撃ってから放流"):
                         c.T("C  完整墙 · 同量放水","C   Same flood, intact wall","C   無傷の壁に同量を放流")):
            (a.recipe==2?c.T("C  改为单发魔弹","C   Single orb","C   魔弾を一発"):
                         c.T("C  改为双弹同时入水","C   Two simultaneous orbs","C   魔弾を二発同時に着水"));
        c.Box(left,loadY,370,wall?59.f:31.f,slate);
        c.Text(cx,loadY+15,348,14,hint,gold);
        if(wall){
            std::snprintf(line,sizeof(line),c.T("水压 %.1f kPa   缝口 %.3f m²   冲脱 %u",
                "Joint %.1f kPa   %.3f m²   Torn %u","目地 %.1f kPa   %.3f m²   流出 %u"),
                m.jointLoad,m.opening,a.tornCells);
            c.Text(cx,loadY+41,354,14,line,ice);
        }
        loadY+=wall?63.f:35.f;
    }
    if(panel){
        const Ink tone=std::max(m.shear,m.tip)>=1.f?ember:ice;
        c.Box(left,loadY,370,81,slate);
        c.Box(left,loadY,3,81,tone);
        std::snprintf(line,sizeof(line),c.T("迎水建筑 %u    失稳 %u","Wet buildings %u   Yielded %u","受水建物 %u    支持喪失 %u"),m.wet,m.released);
        c.Text(cx,loadY+16,351,14,line,ivory);
        if(m.site){
            std::snprintf(line,sizeof(line),c.T("#%u   %.2f MN   滑移 %.0f%%   倾覆 %.0f%%",
                "#%u   %.2f MN   Slip %.0f%%   Tip %.0f%%","#%u   %.2f MN   滑動 %.0f%%   転倒 %.0f%%"),
                m.site,m.force*.001f,100*m.shear,100*m.tip);
            c.Text(cx,loadY+40,352,14,line,tone);
        }else c.Text(cx,loadY+40,350,14,c.T("无在位建筑受水压","No seated wall under load","支持中の壁に水圧なし"),silk);
        if(m.tracked){
            if(m.split&&m.breakKind==2)
                std::snprintf(line,sizeof(line),c.T("#%u 撞击 #%u   断为 %u 组",
                    "#%u hit #%u   %u groups","#%u が #%u に衝突   %u 群に分離"),m.tracked,m.receiver,m.pieces);
            else if(m.split&&m.breakKind)
                std::snprintf(line,sizeof(line),c.T("#%u %s   断为 %u 组",
                    "#%u %s   %u groups","#%u %s   %u 群に分離"),m.tracked,
                    m.breakKind==1?c.T("撞地","hit ground","地面に衝突"):c.T("撞到移动物","hit debris","破片に衝突"),m.pieces);
            else{
                const char* state=m.split?c.T("追踪结束","End","追跡終了"):c.T("追踪","Track","追跡");
                std::snprintf(line,sizeof(line),c.T("%s #%u   位移 %.1f m   倾角 %.1f°",
                    "%s #%u   Drift %.1f m   Tilt %.1f°","%s #%u   移動 %.1f m   傾き %.1f°"),
                    state,m.tracked,m.travel,m.tilt);
            }
            c.Text(cx,loadY+65,351,14,line,gold);
        }else c.Text(cx,loadY+65,351,14,c.T("超过 100% 并持续受力才会失稳",
            "Sustained overload above 100%","100%を超える負荷の継続で支持喪失"),silk);
        auto clear=[&](float px,float py){
            return px>65&&px<c.w-65&&py>85&&py<c.h-191&&(px>449||py>loadY+121);
        };
        // The pressure arrow follows the most stressed seated building.
        // The gold marker stays with one released body, through rotation.
        const float ax=m.x*c.w,ay=m.y*c.h;
        if(m.force>0&&clear(ax,ay)&&m.toX>=0){
            const float dx=m.toX*c.w-ax,dy=m.toY*c.h-ay;
            const float length=std::hypot(dx,dy);
            if(length>.4f){
                const float ux=dx/length,uy=dy/length;
                for(int j=0;j<10;++j)c.Jewel(ax+4*ux*j,ay+4*uy*j,2.1f,tone);
                for(int j=1;j<=4;++j)for(int d:{-1,1})
                    c.Jewel(ax+ux*(36-3*j)-uy*(d*2*j),ay+uy*(36-3*j)+ux*(d*2*j),1.9f,tone);
            }
            c.Jewel(ax,ay,5,tone);
            c.Box(ax-32,ay+10,64,21,slate);
            c.Text(ax,ay+20,61,14,"#"+std::to_string(m.site),tone);
        }
        const float bx=m.roofX*c.w,by=m.roofY*c.h;
        if(clear(bx,by)){
            c.Jewel(bx,by,6,gold);
            c.Box(bx-32,by-32,64,21,slate);
            c.Text(bx,by-22,61,14,"#"+std::to_string(m.tracked),gold);
        }
    }
    const float w=std::min(1370.f,c.w-64.f),x=(c.w-w)*.5f,y=c.h-147.f;
    constexpr int stations=sizeof(names)/sizeof(names[0]);
    const float tab=std::min(120.f,(c.w-766.f)/stations);
    if(tab>70.f)for(int k=0;k<stations;++k){
        const bool current=a.station==unsigned(k+1);
        const float mid=c.w*.5f+20+tab*(k-.5f*(stations-1));
        c.Box(mid-tab*.5f+1,top,tab-2,36,slate);
        if(current)c.Box(mid-tab*.5f+1,top+34,tab-2,2,gold);
        if(k>=10)std::snprintf(line,sizeof(line),k==10?"-  %s":"=  %s",names[k]);
        else std::snprintf(line,sizeof(line),"%d  %s",(k+1)%10,names[k]);
        c.Text(mid,top+18,tab-7,14,line,current?gold:silk);
    }
    const float step=w/6;
    if(a.pins&&!a.free){
        // Six true world anchors can project into one label-sized area.
        // Keep every anchor fixed. Fit callouts around all the dots before
        // drawing them over their leaders, as in the offline section view.
        struct Pin { float px,py,lx,ly; Ink color; bool visible,placed; };
        Pin pins[6]{};
        auto clear=[&](float px,float py,float margin){
            if(px<margin||px>c.w-margin||py<64+margin||py>y-margin)return false;
            if(px<400+margin&&py<loadY+(panel?86.f:0.f)+margin)return false;
            if(px>c.w-355-margin&&py<(a.station==10?top+410:top+84)+margin)return false;
            return true;
        };
        for(int i=0;i<6;++i){
            const auto& g=a.gauge[i];
            auto& p=pins[i];
            p.px=c.w*g.x;p.py=c.h*g.y;
            p.color=g.stain>.001f?gold:g.h>.015f?ice:silk;
            p.visible=clear(p.px,p.py,7);
        }
        for(auto& p:pins)if(p.visible){
            for(int row=0;row<6&&!p.placed;++row){
                const float ty=p.py+(row%2?1.f:-1.f)*(29.f+28.f*(row/2));
                for(float dx:{0.f,-44.f,44.f,-88.f,88.f}){
                    // Prefer straight leaders on either side of a row of
                    // gauges before sliding a label over the next gauge.
                    if(row<2&&dx!=0)continue;
                    const float tx=std::clamp(p.px+dx,23.f,c.w-23.f);
                    if(!clear(tx,ty,22))continue;
                    bool blocked=false;
                    for(const auto& q:pins){
                        if(q.visible&&std::abs(tx-q.px)<26&&std::abs(ty-q.py)<18)blocked=true;
                        if(q.placed&&std::abs(tx-q.lx)<42&&std::abs(ty-q.ly)<26)blocked=true;
                    }
                    if(blocked)continue;
                    p.lx=tx;p.ly=ty;p.placed=true;break;
                }
            }
        }
        for(const auto& p:pins)if(p.placed){
            const float bend=p.py+(p.ly>p.py?10.f:-10.f);
            const auto ink=Fade(p.color,.82f);
            c.Box(p.px-.8f,std::min(bend,p.py),1.6f,11,ink);
            c.Box(std::min(p.px,p.lx)-.8f,bend-.8f,std::abs(p.lx-p.px)+1.6f,1.6f,ink);
            c.Box(p.lx-.8f,std::min(p.ly,bend),1.6f,std::abs(p.ly-bend),ink);
        }
        for(int i=0;i<6;++i){
            const auto& p=pins[i];
            if(!p.visible)continue;
            c.Jewel(p.px,p.py,5,p.color);
            if(!p.placed)continue;
            c.Box(p.lx-19,p.ly-11,38,23,slate);
            c.Text(p.lx,p.ly,36,14,"G"+std::to_string(i+1),p.color);
        }
    }
    for(int k=0;k<6;++k){
        float mid=x+step*(k+.5f);
        const auto& g=a.gauge[k];
        const auto tint=g.stain>.001f?gold:g.h>.015f?ice:silk;
        c.Box(mid-step*.5f+1,y,step-2,69,slate);
        c.Box(mid-step*.5f+1,y,step-2,2,g.h>.015f?tint:Ink{.18f,.31f,.42f,.85f});
        const bool film=g.h>=.0001f&&g.h<=.015f;
        const char* layer=g.upper?c.T("上层","Top","上層"):g.h>.015f?
            c.T("下层","Low","下層"):film?c.T("薄水","Film","水膜"):c.T("干","Dry","乾燥");
        std::snprintf(line,sizeof(line),"G%u   %s   %.1f%%",k+1,layer,g.stain*100.);
        c.Text(mid,y+19,step-10,14,line,tint);
        std::snprintf(line,sizeof(line),film?"%.1f mm    %.1f m/s":"%.2f m    %.1f m/s",film?g.h*1000.:g.h,g.speed);
        c.Text(mid,y+46,step-9,14,line,ivory);
    }
    c.Box(x+1,y+72,w-2,53,slate);
    if(a.free){
        Reticle(c,h);
        c.Text(c.w*.5f,y+98,w-30,15,c.T("F1 回到实验   WASD 飞行   Q 洪水   左键 蓄力   右键 震地   R 重做   Esc 暂停",
            "F1 Observe    WASD Fly    Q Flood    LMB Charge    RMB Quake    R Reset    Esc Pause",
            "F1 観測   WASD 飛行   Q 洪水   左 溜め   右 地震   R 再実験   Esc 停止"),ivory);
    }else{
        c.Text(c.w*.5f,y+87,w-25,14,c.T("1–9、0 换场    R 重做    F2 定格    . 单步    Tab 视角    F3 测点    F5 着色    F1 自由操作    Esc 暂停",
            "1–9, 0 Station    R Reset    F2 Hold    . Step    Tab View    F3 Pins    F5 Dye    F1 Fly    Esc Pause",
            "1～9・0 切替    R 再実験    F2 停止    . 送り    Tab 視点    F3 測点    F5 色    F1 操作    Esc 中断"),ivory);
        c.Text(c.w*.5f,y+110,w-23,13,c.T("鼠标 环绕    W S 远近    A D 平移    空格 Ctrl 上下    G1 至 G6 显示含色率、水深和速度",
            "Mouse Orbit   W S Zoom   A D Pan   Space Ctrl Lift    G1–G6 show dye %, depth and speed",
            "マウス 回転   W S 拡大   A D 移動   空白 Ctrl 上下    G1～G6 は染色率・水深・流速"),silk);
    }
}

void Overlay(Canvas& c, const Hud& hud) {
    const float x=c.w*.5f, y=c.h*.66f;
    if (!hud.failed && !hud.ready) {
        c.Plate(x-184,y-28,368,56);
        Crown(c,x-154,y,true);
        c.Text(x+12,y,296,20,hud.lab.station?c.T("正在准备实验场","Preparing the lab","実験場を準備中"):c.T("正在载入金冠神都","Loading Crown City","金冠の神都を読込中"),ivory);
        return;
    }
    c.Box(0,0,c.w,c.h,Fade(black,.36f));
    if(hud.lab.station&&!hud.failed){
        c.Plate(x-275,y-65,550,130);
        c.Text(x,y-31,506,21,c.T("实验已暂停","Experiment paused","実験を一時停止"),gold);
        c.Text(x,y+18,504,17,c.T("Enter 继续    R 重做    Esc 离开","Enter Resume    R Reset    Esc Leave","Enter 再開   R 再実験   Esc 終了"),ivory);
        return;
    }
    const float half=hud.failed?72.f:116.f;
    c.Plate(x-310,y-half,620,2*half);
    c.Jewel(x,y-half,8,gold);
    if (hud.failed) {
        c.Text(x,y-29,554,25,hud.lab.station?c.T("实验场载入失败","Lab failed to load","実験場の読込に失敗"):c.T("神都载入失败","City failed to load","神都の読込に失敗"),ivory);
        Binding(c,x-177,y+30,45,109,"R",c.T("重试","Retry","再試行"));
    } else {
        const unsigned elapsed=static_cast<unsigned>(std::clamp(hud.time,0.f,99999999.f));
        char clock[32]{};
        std::snprintf(clock,sizeof(clock),"%02u:%02u:%02u",elapsed/3600,elapsed/60%60,elapsed%60);
        c.Text(x,y-86,578,23,hud.war?
            c.T("神都决战  /  千弓齐射","Crown War  /  A thousand bows","神都決戦  /  千の弓"):
            c.T("魔王拆城  /  金冠神都","Demon Lord  /  Crown City","魔王の城崩し  /  金冠の神都"),gold);
        c.Text(x,y-55,362,18,c.T("已暂停   ","Paused   ","一時停止   ")+std::string(clock),silk);
        Binding(c,x-284,y-9,39,94,"B",c.T("模式","Mode","モード"));
        for(auto choice:{ModeChoice::Free,ModeChoice::Battle}){
            const auto box=ModeBounds(c.w,c.h,choice);
            const bool battle=choice==ModeChoice::Battle;
            const bool active=battle==hud.war;
            const bool hover=choice==hud.hover;
            c.Box(box.x,box.y,box.w,box.h,active?gold:hover?Fade(gold,.31f):Fade(silk,.11f));
            c.Box(box.x,box.y+box.h-2,box.w,2,active?brass:hover?gold:Fade(brass,.5f));
            c.Text(box.x+box.w*.5f,box.y+box.h*.5f,box.w-10,18,
                battle?c.T("神战","Crown War","神戦"):c.T("自由破坏","Free destruction","自由破壊"),
                active?Ink{.11f,.061f,.049f,1.f}:ivory);
        }
        c.Text(x,y+35,576,16,c.T("切换模式会重置地图","Switching modes resets the map","モードを切り替えるとマップがリセットされます"),silk);
        Binding(c,x-284,y+78,82,134,"Enter",c.T("继续","Resume","再開"),0,true);
        Binding(c,x-45,y+78,45,99,"R",c.T("复原","Reset","復元"));
    }
    Binding(c,hud.failed ? x+24 : x+128,y+(hud.failed?30:78),58,112,"Esc",c.T("离开","Leave","戻る"));
}
}

ModeChoice PickMode(unsigned width,unsigned height,int x,int y){
    const float s=HudScale(width,height);
    for(auto choice:{ModeChoice::Free,ModeChoice::Battle}){
        const auto box=ModeBounds(width/s,height/s,choice);
        if(x>=std::round(box.x*s)&&x<std::round((box.x+box.w)*s)&&
           y>=std::round(box.y*s)&&y<std::round((box.y+box.h)*s))return choice;
    }
    return ModeChoice::None;
}

// AI_NAV_CROWN_DAYS.
unsigned HudLanguage(const GameUiSystem& ui) {
    const auto l=Language(ui);
    return l==GameUiLanguage::English?1u:l==GameUiLanguage::Japanese?2u:0u;
}
namespace {
// Lines of at most `most` widths (a Latin letter counts for half of one).
std::vector<std::string> Fold(const std::string& text,float most) {
    std::vector<std::string> out(1);
    float wide=0;
    for(size_t i=0;i<text.size();) {
        const unsigned char ch=static_cast<unsigned char>(text[i]);
        const size_t n=ch<0x80?1:ch<0xe0?2:ch<0xf0?3:4;
        const std::string one=text.substr(i,n);
        i+=n;
        const float w=n==1?.52f:1.f;
        const bool stop=one=="，"||one=="。"||one=="、"||one=="？"||one=="！"||one=="…"||one=="」"||one=="ー"||one=="っ";
        if(wide+w>most&&!stop&&(n>1||one==" ")) {
            out.emplace_back();wide=0;
            if(one==" ")continue;
        }
        out.back()+=one;wide+=w;
    }
    return out;
}
// What is said aloud, over whoever says it: several at a time, none over another.
void Speech(Canvas& c,const Hud& hud) {
    struct Place {float x,y,w,h;};
    std::vector<Place> taken;
    for(const auto& d:hud.day.lines) {
        if(d.say.empty()||d.x<0||d.far_>60)continue;
        const auto lines=Fold(d.say,17);
        float wide=0;
        for(const auto& l:lines) {
            float w=0;
            for(size_t i=0;i<l.size();){const unsigned char ch=static_cast<unsigned char>(l[i]);const size_t n=ch<0x80?1:ch<0xe0?2:ch<0xf0?3:4;w+=n==1?.52f:1.f;i+=n;}
            wide=(std::max)(wide,w);
        }
        constexpr float size=19,step=26;
        const float w=(std::max)(120.f,wide*size+34),h=step*lines.size()+38;
        const float x=std::clamp(d.x*c.w-.5f*w,10.f,c.w-w-10);
        float y=std::clamp(d.y*c.h-h-14,10.f,c.h-h-60);
        for(int k=0;k<4;++k)for(const auto& o:taken)if(x<o.x+o.w+8&&o.x<x+w+8&&y<o.y+o.h+8&&o.y<y+h+8)y=o.y-h-10;
        if(y<4)continue;
        taken.push_back({x,y,w,h});
        c.Box(x+3,y+3,w,h,{0,0,0,.25f});
        c.Box(x,y,w,h,{.965f,.945f,.90f,.94f});
        c.Box(x,y,3,h,{.05f,.42f,.43f,1});
        const float tail=std::clamp(d.x*c.w,x+12,x+w-12);
        for(int i=0;i<7;++i)c.Box(tail-7+i,y+h+i*1.4f,14-2.f*i,1.5f,{.965f,.945f,.90f,.94f});
        c.Text(x+.5f*w,y+15,w-20,14,d.name,{.05f,.38f,.39f,1});
        float at=y+37;
        for(const auto& l:lines){c.Text(x+.5f*w,at,w-14,size,l,{.10f,.12f,.14f,1});at+=step;}
    }
}
}

// AI_NAV_CROWN_CHAT. One line to write in, over what was said last.
namespace {
constexpr float chatWide=820,chatTall=46,chatText=20;
// The end of a line that is too long for the box.
std::string Tail(const GameUiSystem& ui,const std::string& text,float wide,float tall){
    size_t from=0;
    while(from<text.size()&&ui.HudLabelWidth(text.substr(from),1e5f,tall)>wide){++from;while(from<text.size()&&(text[from]&0xc0)==0x80)++from;}
    return text.substr(from);
}
}
namespace {
struct Paper { float x,y,w,h; };
Paper PaperAt(float w,float h){const float tall=(std::min)(h-268.f,(w-220.f)/1.5f);return {.5f*(w-1.5f*tall),58.f,1.5f*tall,tall};}
}
bool OnSheet(unsigned width,unsigned height,int x,int y,float& u,float& v){
    const float s=HudScale(width,height);const auto p=PaperAt(width/s,height/s);
    u=(x/s-p.x)/p.w;v=(y/s-p.y)/p.h;
    return u>0&&u<1&&v>0&&v<1;
}
ChatPlace PlaceChat(const GameUiSystem& ui,const Hud& hud,unsigned width,unsigned height){
    const float s=HudScale(width,height),mid=.5f*width,top=height-104*s;
    const float w=ui.HudLabelWidth(Tail(ui,hud.chat.draft+hud.chat.composing,(chatWide-60)*s,chatText*s),1e5f,chatText*s);
    return {int(mid+.5f*w),int(top+.5f*chatTall*s),int(mid-.5f*chatWide*s),int(top),int(mid+.5f*chatWide*s),int(top+chatTall*s)};
}
namespace {
void ChatLine(Canvas& c,const Hud& hud){
    const auto& d=hud.chat;
    const float mid=c.w*.5f;
    if(!d.outcome.empty()){
        const float y=d.open?c.h-196:c.h-150;
        c.Plate(mid-300,y,600,36);
        c.Text(mid,y+18,580,17,d.outcome,gold);
    }
    // The board, close by: what hangs there.
    if(d.board&&!d.pinned.empty()){
        float y=(d.open?c.h-128:c.h-148)-30.f*d.pinned.size();
        for(size_t k=0;k<d.pinned.size();++k){
            const float w=(std::min)(chatWide,c.ui.HudLabelWidth(d.pinned[k],1e5f,17*c.s)/c.s+44);
            c.Box(mid-.5f*w,y,w,27,{.93f,.88f,.74f,k?.62f:.92f});
            c.Text(mid,y+13.5f,w-20,17,d.pinned[k],{.16f,.10f,.05f,k?.8f:1.f});
            y+=30;
        }
    }
    if(!d.open){
        if(d.near_.empty())return;
        if(d.board){
            c.Plate(mid-150,c.h-124,300,40);
            Binding(c,mid-136,c.h-104,34,240,"E",c.T("在告示板上写字","Write on the board","掲示板に書く"),0,true);
            return;
        }
        if(d.gate){
            c.Plate(mid-150,c.h-124,300,40);
            Binding(c,mid-136,c.h-104,34,240,"E",c.T("离开开拓地一阵子","Leave the holding for a while","しばらく開拓地を離れる"),0,true);
            return;
        }
        const std::string line=c.lang==GameUiLanguage::English?"Talk to "+d.near_:c.lang==GameUiLanguage::Japanese?d.near_+"と話す":"和"+d.near_+"说话";
        c.Plate(mid-120,c.h-124,240,40);
        Binding(c,mid-106,c.h-104,34,180,"E",line.c_str(),0,true);
        return;
    }
    const float top=c.h-104;
    c.Box(mid-.5f*chatWide-3,top-3,chatWide+6,chatTall+6,{0,0,0,.30f});
    c.Box(mid-.5f*chatWide,top,chatWide,chatTall,{.965f,.945f,.90f,.95f});
    c.Box(mid-.5f*chatWide,top+chatTall-3,chatWide,3,{.05f,.42f,.43f,1});
    if(!d.asked.empty()){
        const std::string said=std::string(c.T("你：","You: ","あなた："))+d.asked;
        const float w=(std::min)(chatWide,c.ui.HudLabelWidth(said,1e5f,17*c.s)/c.s+34);
        c.Box(mid-.5f*w,top-40,w,30,{0,0,0,.52f});
        c.Text(mid,top-25,chatWide-30,17,said,ivory);
    }
    const Ink ink{.10f,.12f,.14f,1},faint{.10f,.12f,.14f,.48f};
    const std::string line=Tail(c.ui,d.draft+d.composing,(chatWide-60)*c.s,chatText*c.s);
    if(line.empty()&&!d.hint.empty())c.Text(mid,top+.5f*chatTall,chatWide-40,18,d.hint,faint);
    else if(line.empty())c.Text(mid,top+.5f*chatTall,chatWide-40,18,d.busy?(d.loading?c.T("本地模型正在醒来……","The local model wakes up...","ローカルモデルを起動中……"):d.name+c.T("在想……"," is thinking...","が考えています……")):
        d.gate?std::string(c.T("要离开多久？比如：三天","For how long? For example: 3 days","どのくらい離れる？ 例：3日")):
        d.board?std::string(c.T("想对大家说什么，随便写","Write whatever you want to say to them","みんなに言いたいことを自由に書く")):
        std::string(c.T("想跟","Say something to ",""))+d.name+c.T("说什么？","","に何と言う？"),faint);
    else{
        c.Text(mid,top+.5f*chatTall,chatWide-40,chatText,line,ink);
        const float w=c.ui.HudLabelWidth(line,1e5f,chatText*c.s)/c.s;
        if(!d.composing.empty()){
            const float part=c.ui.HudLabelWidth(d.composing,1e5f,chatText*c.s)/c.s;
            c.Box(mid+.5f*w-part,top+.5f*chatTall+13,part,2,{.05f,.42f,.43f,1});
        }
        if(std::fmod(d.time,1.06f)<.62f)c.Box(mid+.5f*w+2,top+.5f*chatTall-11,2,22,ink);
    }
    if(!d.footer.empty())c.Text(mid,c.h-36,900,14,d.footer,silk);
    else c.Text(mid,c.h-36,500,14,d.gate?c.T("Enter  出发      Esc  不走了","Enter  go      Esc  stay","Enter  出発      Esc  やめる"):d.board?c.T("Enter  贴出去      Esc  不写了","Enter  pin it up      Esc  leave","Enter  貼り出す      Esc  やめる"):
        c.T("Enter  说出口      Esc  离开","Enter  say it      Esc  leave","Enter  話す      Esc  離れる"),silk);
}
// AI_NAV_CROWN_SHEET. A skin, stretched and scraped, a metre a square; what he draws is ink, what the
// craftsman reads out of it is a wash under the ink.
void Parchment(Canvas& c,const Hud& hud){
    const auto& d=hud.sheet;
    if(!d.say.empty()&&!d.open){
        const std::string line=d.maker+c.T("：",": ","：")+d.say;
        const float w=(std::min)(c.w-80,c.ui.HudLabelWidth(line,1e5f,20*c.s)/c.s+60),y=c.h-(hud.chat.open?176.f:206.f);
        c.Box(.5f*(c.w-w)-3,y-3,w+6,46,{0,0,0,.30f});
        c.Box(.5f*(c.w-w),y,w,40,{.93f,.88f,.74f,.95f});
        c.Box(.5f*(c.w-w),y,w,3,{.52f,.30f,.10f,1});
        c.Text(.5f*c.w,y+21,w-30,20,line,{.16f,.10f,.05f,1});
        if(d.answer&&!hud.chat.open){
            const std::string key=c.lang==GameUiLanguage::English?"Answer "+d.maker:c.lang==GameUiLanguage::Japanese?d.maker+"に答える":"回答"+d.maker;
            c.Plate(.5f*c.w-120,y+48,240,40);Binding(c,.5f*c.w-106,y+68,34,180,"E",key.c_str(),0,true);
        }
    }
    if(!d.open)return;
    const auto p=PaperAt(c.w,c.h);
    const auto noise=[](int k){float n=std::sin(k*12.9898f)*43758.547f;return n-std::floor(n);};
    c.Box(0,0,c.w,c.h,{.02f,.015f,.01f,.38f});
    c.Box(p.x-30,p.y-26,p.w+66,p.h+62,{0,0,0,.30f});
    c.Box(p.x-34,p.y-32,p.w+68,p.h+64,{.80f,.69f,.48f,1});
    c.Box(p.x-26,p.y-24,p.w+52,p.h+48,{.86f,.77f,.57f,1});
    c.Box(p.x-14,p.y-12,p.w+28,p.h+24,{.90f,.825f,.645f,1});
    // Its edge is uneven, and it has seen some years.
    for(int k=0;k<72;++k){
        const float t=(k+noise(k))/72,l=8+26*noise(k+91),e=3+7*noise(k+37);
        const Ink dark{.60f,.46f,.27f,.55f};
        c.Box(p.x-34+t*(p.w+60),p.y-32,l,e,dark);c.Box(p.x-34+t*(p.w+60),p.y+p.h+32-e,l*.9f,e,dark);
        c.Box(p.x-34,p.y-32+t*(p.h+50),e,l*.8f,dark);c.Box(p.x+p.w+34-e,p.y-32+t*(p.h+50),e,l,dark);
    }
    for(int k=0;k<34;++k)c.Box(p.x+noise(k*3)*p.w*.93f,p.y+noise(k*3+1)*p.h*.95f,30+110*noise(k*3+2),2+9*noise(k+400),{.62f,.47f,.25f,.055f});
    for(int k=0;k<=24;++k)c.Box(p.x+p.w*k/24-.5f,p.y,1,p.h,{.45f,.32f,.16f,k%4?.11f:.24f});
    for(int k=0;k<=16;++k)c.Box(p.x,p.y+p.h*k/16-.5f,p.w,1,{.45f,.32f,.16f,k%4?.11f:.24f});
    static const Ink washes[]={{.70f,.36f,.16f,.30f},{.25f,.44f,.36f,.30f},{.62f,.50f,.14f,.32f},{.30f,.35f,.55f,.28f},{.55f,.25f,.33f,.28f},{.36f,.47f,.20f,.30f},{.50f,.40f,.30f,.30f},{.22f,.45f,.50f,.28f}};
    for(const auto& w:d.wash)c.Box(p.x+w.x0*p.w,p.y+w.y0*p.h,(w.x1-w.x0)*p.w,(w.y1-w.y0)*p.h,w.door?Ink{.75f,.20f,.08f,.55f}:washes[w.room%8]);
    const Ink ink{.115f,.075f,.045f,.93f};
    for(const auto& line:d.ink)for(size_t i=1;i<line.size();++i){
        const float ax=p.x+line[i-1].x*p.w,ay=p.y+line[i-1].y*p.h,bx=p.x+line[i].x*p.w,by=p.y+line[i].y*p.h;
        const int n=(std::max)(1,int(std::hypot(bx-ax,by-ay)/2.4f));
        for(int k=0;k<n;++k){const float t=float(k)/n,w=4.6f+1.1f*std::sin(.11f*(ax+ay)+.6f*k/n);c.Box(ax+(bx-ax)*t-.5f*w,ay+(by-ay)*t-.5f*w,w,w,ink);}
    }
    const Ink brown{.30f,.18f,.08f,.92f};
    for(const auto& l:d.labels)c.Text(p.x+l.x*p.w,p.y+l.y*p.h,160,18,l.text,brown);
    c.Text(p.x+.5f*p.w,p.y-14,400,14,c.T("远处","far side","奥"),brown);
    c.Text(p.x+.5f*p.w,p.y+p.h+14,400,14,c.T("你这一边      一格一米","your side      one square is a metre","手前      1マス 1m"),brown);
    if(!d.note.empty()){c.Box(p.x+.5f*p.w-230,p.y+.5f*p.h-22,460,44,{.16f,.08f,.05f,.90f});c.Text(p.x+.5f*p.w,p.y+.5f*p.h,440,19,d.note,{.98f,.90f,.72f,1});}
}
}
GameUiFrameDrawData MakeHud(GameUiSystem& ui, const Hud& hud, unsigned width, unsigned height,
                            float frameMs, bool hideControls, DlssRuntime::Quality quality, int frameGeneration) {
    if (!width || !height) return {};
    Canvas c(ui,width,height);
    c.frame.capturesGameplayInput = hud.pause || hud.failed || !hud.ready;
    if (c.frame.capturesGameplayInput) {
        Overlay(c,hud);
    } else if(hud.battle.outcome) {
        Result(c,hud);
    } else if(!hideControls&&!hud.transforming&&!hud.chat.open) {
        if(hud.lab.reel){
            // AI_NAV_CROWN_SHOW: only how to take over, and only at the start.
            if(hud.lab.tick<360){
            Ink faint=silk;faint.a*=.7f;
            c.Text(c.w*.5f,c.h-32,500,14,c.T("X  接管","X   Take over","X   操作する"),faint);
            }
        }else if(hud.lab.station)LabPanel(c,hud);
        else if(hud.flow.active)FlowPanel(c,hud);
        else if(hud.mortal)TravellerControls(c,hud);
        else{
            if(hud.battle.active)Engagement(c,hud);
            else Ledger(c,hud);
            Reticle(c,hud);
            Controls(c,hud);
        }
        if(hud.element){ElementBar(c,hud);if(hud.mortal)Reticle(c,hud);}
        c.frame.persistentPanelCoverage = c.plates/(c.w*c.h);
        c.frame.persistentPanelCoverageWithinBudget =
            c.frame.persistentPanelCoverage <= c.frame.persistentPanelCoverageBudget;
    }
    if(hideControls&&hud.mortal&&hud.day.land&&!hud.pause&&!hud.failed){Holding(c,hud);Card(c,hud);Report(c,hud);}
    if(!hud.pause&&!hud.failed){if(!hud.sheet.open)Speech(c,hud);Parchment(c,hud);if(!hideControls||hud.chat.open)ChatLine(c,hud);if(!hideControls)WorldLog(c,hud);}
    if(frameMs>0.f){
        char line[48];
        // With frame generation running, show what reaches the screen and,
        // separately, how many frames are really rendered (AI_NAV_DLSS_FRAME_GENERATION).
        if(frameGeneration>=2)
            std::snprintf(line,sizeof(line),"%.0f FPS  %s %.0f",frameGeneration*1000.f/frameMs,
                          c.T("渲染","render","描画"),1000.f/frameMs);
        else
            std::snprintf(line,sizeof(line),"%.0f FPS   %.1f ms",1000.f/frameMs,frameMs);
        c.Box(c.w-208,22,184,32,black);
        c.Text(c.w-116,38,180,18,line,ivory);
        // AI_NAV_CROWN_TEST_BUILD: say plainly that this is the unaccepted test build.
        if(Crown::TestBuild()){
            c.Box(c.w-336,22,124,32,black);
            c.Text(c.w-274,38,120,18,c.T("测试版","TEST BUILD","テスト版"),gold);
        }
        // AI_NAV_FRACTURE_PHYSICS_SWITCH (P0-3/P0-5): the solver, its cost and
        // the moving rubble, under the frame rate. F9 switches and restarts.
        const auto& ph=hud.physics;
        if(ph.switchable&&!hideControls&&!hud.flow.active&&!hud.lab.station){
            char row[96];
            const char* name=ph.mode==1?"GPU 1/120":ph.mode==2?"GPU 1/60":"Jolt";
            std::snprintf(row,sizeof(row),"F9   %s   %s",c.T("物理","Physics","物理"),name);
            c.Box(c.w-412,110,388,26,black);
            c.Text(c.w-218,121,382,14,row,ph.mode?gold:silk);
            if(ph.mode)
                std::snprintf(row,sizeof(row),c.T("每帧 %.1f ms   GPU %.1f ms/步","%.1f ms/frame   GPU %.1f ms/step","%.1f ms/フレーム  GPU %.1f ms/ステップ"),
                              ph.frameMs,ph.gpuStepMs);
            else
                std::snprintf(row,sizeof(row),c.T("每帧 %.1f ms","%.1f ms/frame","%.1f ms/フレーム"),ph.frameMs);
            c.Box(c.w-412,138,388,26,black);
            c.Text(c.w-218,149,382,14,row,ivory);
            std::snprintf(row,sizeof(row),c.T("醒着 %u / %u   落后 %.0f ms","awake %u / %u   behind %.0f ms","活動 %u / %u   遅れ %.0f ms"),
                          ph.active,ph.bodies,ph.behindMs);
            c.Box(c.w-412,166,388,26,black);
            c.Text(c.w-218,177,382,14,row,ph.behindMs>250.f?gold:ivory);
        }
        // AI_NAV_CROWN_SHADOW_R2: the test build's sun shadow cache, F11.
        if(hud.shadowCache>=0&&!hideControls&&!hud.lab.station&&!hud.flow.active){
            char row[96];
            if(hud.shadowCache)
                std::snprintf(row,sizeof(row),c.T("F11   阴影缓存 R2   命中 %.0f%%","F11   Shadow cache R2   hits %.0f%%","F11  影キャッシュ R2  ヒット %.0f%%"),
                              100.f*hud.shadowHit);
            else
                std::snprintf(row,sizeof(row),"F11   %s",c.T("阴影缓存 原版","Shadow cache  release","影キャッシュ  製品版"));
            c.Box(c.w-412,194,388,26,black);
            c.Text(c.w-218,205,382,14,row,hud.shadowCache?gold:silk);
            // AI_NAV_PHYSICS_WATER: Q summons a flood in giant form.
            if(hud.water.active){
                const float unit=c.T("0","1","0")[0]=='1'?1e-3f:1e-4f;   // thousands in English, 万 otherwise
                std::snprintf(row,sizeof(row),c.T("Q   洪水   %.0f 万 m³   淹没 %.1f 万 m²","Q   Flood   %.0fk m³   wet %.0fk m²","Q  洪水  %.0f 万 m³  浸水 %.1f 万 m²"),
                              hud.water.volume*unit,hud.water.area*unit);
            }else
                std::snprintf(row,sizeof(row),"Q   %s",c.T("洪水（巨人形态）","Flood (giant form)","洪水（巨人形態）"));
            c.Box(c.w-412,222,388,26,black);
            c.Text(c.w-218,233,382,14,row,hud.water.active?gold:silk);
            c.Box(c.w-412,250,388,hud.loadView?166.f:26.f,black);
            c.Text(c.w-218,261,380,14,c.T("F4   地基与承重","F4   Soil and structural loads","F4   地盤と荷重"),hud.loadView?gold:silk);
            if(hud.water.active&&!hud.loadView){
                c.Box(c.w-412,278,388,26,black);
                c.Text(c.w-218,289,380,14,hud.flow.miss?c.T("F3   请瞄准水面","F3   Aim at water","F3   水面を狙う"):
                    c.T("F3   瞄准水面示踪","F3   Trace water at aim","F3   水面を追跡"),hud.flow.miss?ember:silk);
            }
            if(hud.loadView){
                c.Box(c.w-394,283,12,12,{.12f,.54f,1.f,1.f});
                c.Text(c.w-312,288,130,13,c.T("原状土","Intact soil","未攪乱土"),ivory);
                c.Box(c.w-222,283,12,12,{1.f,.47f,.08f,1.f});
                c.Text(c.w-134,288,144,13,c.T("扰动土","Disturbed soil","攪乱土"),ivory);
                c.Box(c.w-394,310,12,12,{.16f,.87f,.42f,1.f});
                c.Text(c.w-342,315,74,13,c.T("安全","Safe","安全"),ivory);
                c.Box(c.w-281,310,12,12,{1.f,.79f,.14f,1.f});
                c.Text(c.w-224,315,86,13,"65%",ivory);
                c.Box(c.w-170,310,12,12,{1.f,.16f,.07f,1.f});
                c.Text(c.w-100,315,97,13,"100%+",ivory);
                std::snprintf(row,sizeof(row),c.T("失承 %u   历史峰值 %.0f%%   %.2f ms","Unseated %u   Peak %.0f%%   %.2f ms","支持喪失 %u   最大 %.0f%%   %.2f ms"),
                    ph.unseated,100.f*ph.loadPeak,ph.loadMs);
                c.Text(c.w-218,344,374,13,row,ivory);
                // AI_NAV_CROWN_ELEMENTS_VIEW HeatPS: decades of force on the water.
                static const Ink five[]={{.10f,.30f,.95f,1},{.08f,.75f,.80f,1},{.24f,.80f,.24f,1},{1.f,.80f,.12f,1},{1.f,.16f,.07f,1}};
                for(int k=0;k<5;++k)c.Box(c.w-206+34.f*k,366,34,10,five[k]);
                c.Text(c.w-306,371,176,13,c.T("水的推力 kN/m","Push of water kN/m","水の押す力 kN/m"),ivory);
                c.Text(c.w-190,390,40,12,"0.1",silk);c.Text(c.w-121,390,40,12,"10",silk);c.Text(c.w-52,390,54,12,"1000",silk);
                c.Text(c.w-306,404,176,13,c.T("蓝 结冰   橙 高温","Blue ice   Orange hot","青 氷   橙 高温"),ivory);
            }
        }
        if(!hideControls&&!hud.lab.station&&DlssRuntime::Snapshot().superResolutionSupported){
            using Q=DlssRuntime::Quality;
            const char* mode=quality==Q::Quality?c.T("质量","Quality","品質"):
                quality==Q::Balanced?c.T("均衡","Balanced","バランス"):
                quality==Q::Performance?c.T("性能","Performance","性能"):
                c.T("关","Off","オフ");
            std::snprintf(line,sizeof(line),"F6   DLSS   %s",mode);
            c.Box(c.w-208,54,184,26,black);
            c.Text(c.w-116,65,178,14,line,quality==Q::Off?silk:gold);
        }
        // AI_NAV_DLSS_FRAME_GENERATION
        if(!hideControls&&!hud.lab.station&&frameGeneration>=0){
            if(frameGeneration>=2)
                std::snprintf(line,sizeof(line),"F7   %s   x%d",c.T("帧生成","Frame Gen","フレーム生成"),frameGeneration);
            else
                std::snprintf(line,sizeof(line),"F7   %s   %s",c.T("帧生成","Frame Gen","フレーム生成"),
                              frameGeneration==1?c.T("启动中","Starting","起動中"):c.T("关","Off","オフ"));
            c.Box(c.w-208,82,184,26,black);
            c.Text(c.w-116,93,178,14,line,frameGeneration>=2?gold:silk);
        }
    }
    return std::move(c.frame);
}
}

