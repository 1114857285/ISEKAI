#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "Opening.h"
#include "Canvas.h"
#include "Lettering.h"
#include "Music.h"
#ifdef ISEKAI_GY31_ARENA
#include "TrialPicker.h"
#include "TrialCover.h"
#include <future>
#endif
#include <chrono>
#include <Xinput.h>
#pragma comment(lib,"xinput.lib")

namespace isekai::dawn {
namespace {
using Clock=std::chrono::steady_clock;
constexpr wchar_t tag[]=L"Isekai.Dawn.Title";
constexpr wchar_t caption[]=L"異世界を旅したかっただけなのに、気づけば千人の兵を率いていた";
struct Controls {
    bool quit=false,focus=false,gallery=false,start=false;
    int angle=-1;
    unsigned key=0;
    bool muted=false;
    float musicHint=0;
    float hint=0;
    WORD previous=0;
#ifdef ISEKAI_GY31_ARENA
    trial::Picker picker;
#endif
    void down(unsigned vk) {
        if(!focus||start||quit)return;
        if(vk=='M') {muted=!muted;musicHint=2.35f;return;}
#ifdef ISEKAI_GY31_ARENA
        if(trial::selecting){
            if(picker.press(vk)){start=true;key=vk;}
            return;
        }
#endif
        if(vk==VK_ESCAPE) {
            if(gallery) {gallery=false;angle=-1;}
            else quit=true;
            return;
        }
        if(vk==VK_SHIFT||vk==VK_CONTROL||vk==VK_MENU||vk==VK_TAB||
            vk==VK_LWIN||vk==VK_RWIN||vk==VK_SNAPSHOT||vk==VK_CAPITAL)return;
        if(gallery) {
            if(vk>='0'&&vk<='4')angle=int(vk)-'1';
            else if(vk==VK_LEFT)angle=angle<1?3:angle-1;
            else if(vk==VK_RIGHT)angle=(angle+1)%4;
            else angle=-1;
            hint=2.65f;
            return;
        }
#if defined(ISEKAI_GY31_ARENA)
        if(vk!=VK_F2){trial::selecting=true;picker.preview=0;picker.anchorPointer();return;}
#elif !defined(ISEKAI_TITLE_STANDALONE)
        if(vk!=VK_F2) {start=true;key=vk;return;}
#endif
        gallery=true;hint=3.5f;
    }
    void pad() {
        XINPUT_STATE pad{};
        WORD buttons=XInputGetState(0,&pad)==ERROR_SUCCESS?pad.Gamepad.wButtons:0;
        WORD edge=buttons&~previous;
        previous=buttons;
#ifdef ISEKAI_GY31_ARENA
        if(edge&(XINPUT_GAMEPAD_DPAD_UP|XINPUT_GAMEPAD_DPAD_DOWN)){
            down(edge&XINPUT_GAMEPAD_DPAD_UP?VK_UP:VK_DOWN);return;
        }
#endif
        if(edge)down(edge&XINPUT_GAMEPAD_B?VK_ESCAPE:edge&XINPUT_GAMEPAD_DPAD_LEFT?VK_LEFT:
            edge&XINPUT_GAMEPAD_DPAD_RIGHT?VK_RIGHT:VK_RETURN);
    }
};
LRESULT CALLBACK input(HWND wnd,UINT msg,WPARAM w,LPARAM l){
    auto* c=reinterpret_cast<Controls*>(GetWindowLongPtrW(wnd,GWLP_USERDATA));
    if(msg==WM_NCCREATE) {
        c=static_cast<Controls*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
        SetWindowLongPtrW(wnd,GWLP_USERDATA,LONG_PTR(c));
    }
    if(c) {
        switch(msg){
        case WM_CLOSE:c->quit=true;return 0;
        case WM_ACTIVATEAPP:c->focus=w!=0;return 0;
        case WM_ERASEBKGND:return 1;
        case WM_SETCURSOR:
#ifdef ISEKAI_GY31_ARENA
            if(trial::selecting){SetCursor(LoadCursor(nullptr,IDC_ARROW));return TRUE;}
#endif
            SetCursor(nullptr);return TRUE;
        case WM_KEYDOWN:if(!(l&(1<<30)))c->down(unsigned(w));return 0;
        case WM_LBUTTONDOWN:
#ifdef ISEKAI_GY31_ARENA
        case WM_MOUSEMOVE:
            if(trial::selecting&&(!c->focus||c->start||!c->picker.hover(wnd,l,msg==WM_LBUTTONDOWN)))return 0;
            if(msg==WM_MOUSEMOVE)return 0;
#endif
            c->down(VK_LBUTTON);return 0;
        case WM_RBUTTONDOWN:c->down(c->gallery?VK_ESCAPE:VK_RBUTTON);return 0;
        case WM_MBUTTONDOWN:c->down(VK_MBUTTON);return 0;
        }
    }
    return DefWindowProcW(wnd,msg,w,l);
}
struct Window {
    HINSTANCE app=GetModuleHandleW(nullptr);
    HWND hwnd=nullptr;
    Controls control;
    HRESULT com=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    void create() {
        WNDCLASSW wc{};
        wc.lpfnWndProc=input;
        wc.hInstance=app;
        wc.lpszClassName=tag;
        wc.hIcon=LoadIconW(nullptr,IDI_APPLICATION);
        if(!RegisterClassW(&wc))throw std::runtime_error("Title window class");
        hwnd=CreateWindowExW(0,tag,caption,WS_POPUP,0,0,GetSystemMetrics(SM_CXSCREEN),
            GetSystemMetrics(SM_CYSCREEN),nullptr,nullptr,app,&control);
        if(!hwnd)throw std::runtime_error("Title window");
    }
    ~Window(){
        if(hwnd)DestroyWindow(hwnd);
        UnregisterClassW(tag,app);
        if(SUCCEEDED(com))CoUninitialize();
    }
};
fs::path binaryDir() {
    wchar_t path[32768]{};
    if(!GetModuleFileNameW(nullptr,path,DWORD(std::size(path))))throw std::runtime_error("Executable directory");
    return fs::path(path).parent_path();
}
Exit present() {
    Window win;
    win.create();
#ifdef ISEKAI_GY31_ARENA
    win.control.picker.anchorPointer();
    ShowWindow(win.hwnd,SW_SHOW);
    UpdateWindow(win.hwnd);
    trial::cover(win.hwnd,false);
#endif
    RECT rect{};
    GetClientRect(win.hwnd,&rect);
    Playback playback,siege;
    ArmyFrame army;
    Canvas canvas;
#ifdef ISEKAI_GY31_ARENA
    auto programs=binaryDir()/L"GY31";
#elif defined(ISEKAI_TITLE_STANDALONE)
    auto programs=binaryDir()/L"Dawn";
#else
    auto base=binaryDir().parent_path().parent_path();
    if(!fs::exists(base/L"GY31"/L"Dawn.hlsl"))base=fs::current_path();
    auto programs=base/L"GY31";
#endif
#ifdef GY31_FILM
    auto& film=canvas.film;
    film.open(rect.right,rect.bottom);
    film.connect();
#endif
#ifdef ISEKAI_GY31_ARENA
    // Decompress both sets and upload while the owning thread services
    // DXGI window messages. No title/game clock runs during this handoff.
    auto prepare=std::async(std::launch::async,[&]{
        struct Apartment {
            HRESULT hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
            ~Apartment(){if(SUCCEEDED(hr))CoUninitialize();}
        } apartment;
        canvas.init(win.hwnd,rect.right,rect.bottom,playback,siege,programs,Lettering().plate());
    });
    while(prepare.wait_for(std::chrono::milliseconds(0))!=std::future_status::ready){
        MsgWaitForMultipleObjectsEx(0,nullptr,25,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        MSG m{};
        while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){
            if(m.message==WM_QUIT)win.control.quit=true;
            // No confirmation clicks on an as-yet invisible menu.
            if(m.message==WM_KEYDOWN||m.message==WM_LBUTTONDOWN||m.message==WM_RBUTTONDOWN||
               m.message==WM_MBUTTONDOWN||m.message==WM_MOUSEMOVE)continue;
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    prepare.get();
    if(win.control.quit)return Exit::Quit;
    win.control.picker.anchorPointer();
#else
    canvas.init(win.hwnd,rect.right,rect.bottom,playback,siege,programs,Lettering().plate());
#endif
    Music soundtrack;
    bool audible=soundtrack.open(programs);
    auto& control=win.control;
    Frame frame{};
#ifndef ISEKAI_GY31_ARENA
    ShowWindow(win.hwnd,SW_SHOW);
    UpdateWindow(win.hwnd);
#endif
    auto last=Clock::now();
#ifdef GY31_FILM
    // A fast encoder should not turn the visible performance into fast-forward.
    // Wait on the input queue between deadlines, not on the GPU or a busy loop.
    const auto cadence=std::chrono::duration_cast<Clock::duration>(
        std::chrono::duration<double>(1.0/Film::rate));
    auto due=last;
#endif
    float clear=0;
    double elapsed=0;
    MSG m{};
    for(;;) {
        while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)) {
            if(m.message==WM_QUIT)return Exit::Quit;
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        control.pad();
        if(control.quit)return Exit::Quit;
        // Wait for release: the game samples button *levels* when it opens
        // origin selection. Never carry a held title confirm into a new save.
        if(control.start&&control.focus&&!control.previous&&
           !(GetAsyncKeyState(int(control.key))&0x8000)){
#ifdef ISEKAI_GY31_ARENA
            if(GetForegroundWindow()==win.hwnd) {
                soundtrack.active(false,control.muted);
                trial::result=trial::playFromTitle();
                if(!trial::result||control.quit)return Exit::Quit;
                if(trial::result==trial::replay)continue;
                if(trial::result!=trial::choose&&trial::result!=trial::victory&&trial::result!=trial::defeat){
                    MessageBoxW(win.hwnd,L"戦場を開けませんでした。ZIP をすべて展開し、Game フォルダーの内容を確認してください。",caption,MB_OK|MB_ICONERROR);
                }
                last=Clock::now();
                control.picker.preview=0;
                control.picker.anchorPointer();
            }
            control.start=false;
            continue;
#else
            return Exit::Begin;
#endif
        }
        const bool active=control.focus&&!IsIconic(win.hwnd);
        soundtrack.active(active,control.muted);
        if(!active){
            MsgWaitForMultipleObjects(0,nullptr,FALSE,90,QS_ALLINPUT);
            last=Clock::now();
#ifdef GY31_FILM
            due=last; // no catching up the time spent out of focus
#endif
            continue;
        }
        GetClientRect(win.hwnd,&rect);
        if(rect.right<=0||rect.bottom<=0)continue;
        canvas.resize(rect.right,rect.bottom);
        auto now=Clock::now();
        double dt=std::min(.12,std::chrono::duration<double>(now-last).count());
        last=now;
        elapsed+=dt;
#ifdef GY31_FILM
        if(now<due){
            const auto remaining=std::chrono::ceil<std::chrono::milliseconds>(due-now);
            MsgWaitForMultipleObjectsEx(0,nullptr,DWORD(remaining.count()),QS_ALLINPUT,MWMO_INPUTAVAILABLE);
            continue;
        }
        if(now-due>=cadence)due=now;
        due+=cadence;
        // Capture the same automatic edit as the interactive title, once.
        // Fade into its clean gallery and back without rewinding the scene.
        elapsed=double(film.start+film.index)/film.rate;
        dt=1.0/film.rate;
        control.gallery=elapsed>=entrance-.24f&&elapsed<Loop-4;
        // A partial pickup starts at the same plate opacity as a whole take.
        if(!film.index&&film.start)clear=sat(float(elapsed-entrance+.24)*4.f)-
            sat(float(elapsed-Loop+4)*4.f);
        control.hint=0;
        control.angle=-1;
#endif
        float time=float(fmod(elapsed,double(Loop)));
#ifdef ISEKAI_GY31_ARENA
        if(trial::selecting)time=control.picker.advance(dt,entrance,showcase);
#endif
        clear=sat(clear+float(dt)*(control.gallery?4.2f:-4.2f));
        control.hint=std::max(0.f,control.hint-float(dt));
        frame.controls={ease(clear)+(clear==1?gate(0,.45f,control.hint):0),0,0,0};
        // Preserve the whole silhouette when the cast crosses the lower-left
        // title safe area. This is a dissolve on the plate only: Enter, Escape,
        // volume and gallery state continue to work through the action.
        const float clean=gate(entrance-.27f,entrance,time)*
            (1-gate(entrance+showcase,entrance+showcase+.36f,time));
        frame.controls.x=std::max(frame.controls.x,clean);
#ifdef ISEKAI_GY31_ARENA
        if(trial::selecting){
            const int previous=trial::result==trial::victory?1:trial::result==trial::defeat?2:0;
            frame.controls.x=3.f+int(trial::choice)+4*previous;
        }
#endif
        control.musicHint=std::max(0.f,control.musicHint-float(dt));
        frame.controls.z=gate(0,.45f,control.musicHint);
        frame.controls.w=!audible?2.f:control.muted?1.f:0.f;
        auto camera=frameAt(time,control.angle);
        playback.frameRun(camera,control.angle);
        compose(frame,camera,time,float(rect.right),float(rect.bottom));
        if(camera.theatre>=0){
            army.instances.clear();
            army.fx.clear();
            army.ends={};
            frame.fires={};
        }else (camera.city?siege:playback).play(army,frame,camera.elapsed);
        canvas.draw(frame,army,camera.elapsed);
#ifdef GY31_FILM
        if(film.index==film.total)return Exit::Quit;
#endif
    }
}
} // namespace
Exit Run(){
    try {return present();}
    catch(const std::exception& e) {
        OutputDebugStringA(e.what());
#if defined(ISEKAI_TITLE_STANDALONE) || defined(ISEKAI_GY31_ARENA)
        MessageBoxA(nullptr,e.what(),"ISEKAI - Dawn",MB_ICONERROR);
#endif
        return Exit::Unavailable;
    }
}
} // namespace isekai::dawn
