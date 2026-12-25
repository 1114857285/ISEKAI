#include "Trial.h"
#include "Opening.h"
#include <Windows.h>
#include <cstdio>
#include <filesystem>
#include <string>

// Use the actual game entry for every fight, including normal Win32 input.
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int);
extern LPCTSTR sWindowTitle;

namespace isekai::trial {
namespace {
constexpr wchar_t title[] = L"異世界を旅したかっただけなのに、気づけば千人の兵を率いていた";
constexpr const wchar_t* rounds[]{L"--field",L"--attack",L"--defend",L"--trio"};
static_assert(sizeof(rounds)/sizeof(*rounds)==count);

int play(HINSTANCE app) {
    // Process-local startup preferences. This binary never needs a player
    // profile, an editor session, command transport or a development launcher.
    for (const auto name : {L"DX12_ISEKAI_SESSION_SAVE",L"DX12_AI_RUNTIME",
         L"DX12_AI_BRIDGE",L"DX12_AI_BRIDGE_COMMANDS",L"DX12_IMGUI",L"DX12_DEBUG_FPS_OVERLAY",
         L"DX12_ISEKAI_ARENA_AUTOMATION_INPUT_ONLY",L"DX12_PERF_TITLE"})
        SetEnvironmentVariableW(name,L"0");
    SetEnvironmentVariableW(L"DX12_GAME_UI_LANGUAGE",L"ja");
    SetEnvironmentVariableW(L"DX12_BORDERLESS_FULLSCREEN",L"1");
    SetEnvironmentVariableW(L"DX12_ISEKAI_SKIP_ORIGIN_SELECTION",L"1");
    SetEnvironmentVariableW(L"DX12_ISEKAI_SIEGE_TEST_MAP",L"city");
    SetEnvironmentVariableW(L"DX12_ISEKAI_SCENE_PREVIEW",
        siege()?L"siege-arena":choice==Match::Trio?L"tnt-arena":nullptr);
    SetEnvironmentVariableW(L"DX12_ISEKAI_ARCANE_BATTLEFIELD_AUTO_START",
        choice==Match::Field?L"1":L"0");
    SetEnvironmentVariableW(L"DX12_ISEKAI_ARCANE_BATTLEFIELD_PARTICIPANTS_PER_SIDE",L"500");
    SetEnvironmentVariableW(L"DX12_INPUT_BINDINGS_PATH",L"arena_controls.ini");
    sWindowTitle=title;
    char args[]="";
    return WinMain(app,nullptr,args,SW_SHOWNORMAL);
}

std::filesystem::path binary;

// Each battle owns its ECS/physics state. Launch from the active chooser so
// the child inherits a normal foreground launch. Keep the window responsive,
// but do not render, play audio, or tick the prologue behind the battle.
int runRound(const std::filesystem::path& binary) {
    std::wstring command=L"\""+binary.wstring()+L"\" "+rounds[static_cast<int>(choice)];
    STARTUPINFOW info{sizeof(info)};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(binary.c_str(),command.data(),nullptr,nullptr,FALSE,0,
                        nullptr,binary.parent_path().c_str(),&info,&process)) return unavailable;
    CloseHandle(process.hThread);
    DWORD result=unavailable;
    for (;;) {
        const auto wait=MsgWaitForMultipleObjectsEx(1,&process.hProcess,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
        if(wait==WAIT_OBJECT_0) {
            GetExitCodeProcess(process.hProcess,&result);
            break;
        }
        if(wait!=WAIT_OBJECT_0+1)break;
        MSG msg{};
        while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    CloseHandle(process.hProcess);
    return int(result);
}
}

int playFromTitle() {
    return runRound(binary);
}

void settle(bool defeated,bool withdrew) {
    static bool ended=false;
    if(ended)return;
    ended=true;
    PostQuitMessage(defeated?defeat:withdrew?choose:victory);
}

void observe(bool playing,bool loading,unsigned allies,unsigned enemies) {
    static bool entered=false;
    static unsigned missing=0;
    static bool finished=false;
    if(finished)return;
    DWORD pid=0;
    const auto foreground=GetForegroundWindow();
    GetWindowThreadProcessId(foreground,&pid);
    static bool armed=false;
    if(pid==GetCurrentProcessId()){
        const bool back=(GetAsyncKeyState(VK_F10)&0x8000)!=0;
        const bool again=(GetAsyncKeyState(VK_F5)&0x8000)!=0;
        if(armed && (back || again)){
            finished=true;
            PostQuitMessage(back?choose:replay);
            return;
        }
        armed=!back && !again;
    } else {
        armed=false;
    }
    if (playing) {
        if(!entered) {
            std::printf("[GY31] arena=%d allies=%u enemies=%u\n",int(choice),allies,enemies);
            std::fflush(stdout);
        }
        entered=true;
        return;
    }
    if(loading)return;
    if(entered||++missing>=120) {
        finished=true;
        PostQuitMessage(entered?choose:unavailable);
    }
}
}

int WINAPI wWinMain(HINSTANCE app,HINSTANCE,PWSTR arguments,int) {
    using namespace isekai;
    using namespace trial;
    wchar_t path[32768]{};
    const DWORD n=GetModuleFileNameW(nullptr,path,32768);
    if(!n||n>=32768)return 1;
    binary=path;
    if(!SetCurrentDirectoryW(binary.parent_path().c_str()))return 1;
    for (int i=0;i<count;++i) if(!wcscmp(arguments,rounds[i])){
        choice=Match(i);
        return play(app);
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    return dawn::Run()==dawn::Exit::Quit?0:1;
}
