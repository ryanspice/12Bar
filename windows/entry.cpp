#include "features.hpp"
#include "tray.hpp"
#include "update.hpp"
#include "ask.hpp"
#include "stream.hpp"
#include <roapi.h>

int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR cmd,int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const bool probe=wcscmp(cmd,L"--tray-check")==0;
    if (wcsncmp(cmd,L"--guard ",8)==0) return guardTaskbar(cmd+8);
    const bool check=wcscmp(cmd,L"--verify")==0;
    const bool smoke=wcscmp(cmd,L"--smoke")==0;
    const bool ask=wcsncmp(cmd,L"--ask-check",11)==0;
    const bool stream=wcsncmp(cmd,L"--stream-check ",15)==0;
    const bool bench=wcscmp(cmd,L"--bench")==0;
    if (FAILED(RoInitialize(RO_INIT_SINGLETHREADED))) return 2;
    if (blood_thread_enter()!=0) { RoUninitialize(); return 3; }
    int result=1;
    try {
        initGraphics();
        result=wcscmp(cmd,L"--ready")==0?0:wcscmp(cmd,L"--update-check")==0?checkUpdates():wcscmp(cmd,L"--sign-in-check")==0?checkSignIn():stream?checkStream(webLink(cmd+15)):ask?checkAsk(wcslen(cmd)>12?cmd+12:L""):probe?checkTray():check?verify():run(smoke,bench);
    } catch (const std::exception& e) {
        if (stream || ask || probe || check || smoke || bench) std::ofstream("verification.txt",std::ios::app)<<"Exception "<<e.what()<<"\n";
        else MessageBoxA(nullptr,e.what(),"12Bar Blood",MB_ICONERROR);
    }
    endGraphics();
    blood_thread_leave();
    RoUninitialize();
    return result;
}
