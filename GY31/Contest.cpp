// Standalone class build: no engine or launcher.
#include <Windows.h>
#include "Opening.h"


int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    return isekai::dawn::Run() == isekai::dawn::Exit::Unavailable ? 1 : 0;
}
