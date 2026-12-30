#include "pace.hpp"
#pragma comment(lib,"dxgi.lib")

double clockMs() {
    static const double rate=[]{ LARGE_INTEGER f{}; QueryPerformanceFrequency(&f); return 1000./static_cast<double>(f.QuadPart); }();
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    return static_cast<double>(now.QuadPart)*rate;
}

VBlank::VBlank() {
    timer=CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS);
}
VBlank::~VBlank() { if (timer) CloseHandle(timer); }

void VBlank::open(HMONITOR monitor) {
    output.Reset();
    failed=true;
    period=1000./60.;
    MONITORINFOEXW info{};
    info.cbSize=sizeof(info);
    DEVMODEW mode{};
    mode.dmSize=sizeof(mode);
    if (GetMonitorInfoW(monitor,&info) && EnumDisplaySettingsW(info.szDevice,ENUM_CURRENT_SETTINGS,&mode) && mode.dmDisplayFrequency>1)
        period=1000./static_cast<double>(mode.dmDisplayFrequency);
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return;
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT i=0;!output && factory->EnumAdapters1(i,adapter.ReleaseAndGetAddressOf())==S_OK;++i) {
        ComPtr<IDXGIOutput> item;
        for (UINT j=0;!output && adapter->EnumOutputs(j,item.ReleaseAndGetAddressOf())==S_OK;++j) {
            DXGI_OUTPUT_DESC desc{};
            if (SUCCEEDED(item->GetDesc(&desc)) && desc.Monitor==monitor) { output=item; failed=false; }
        }
    }
}

double VBlank::wait() {
    // Virtual, remote and sleeping displays can fail or return at once. Fall
    // back to a timer at the display's stated rate so a tick is never a spin.
    if (output) {
        failed=FAILED(output->WaitForVBlank());
        const double now=clockMs();
        if (!failed && now-last>period*.1) return last=now;
    }
    LARGE_INTEGER due{};
    due.QuadPart=-static_cast<LONGLONG>(period*10000.);
    if (timer && SetWaitableTimer(timer,&due,0,nullptr,nullptr,FALSE)) WaitForSingleObject(timer,100);
    else Sleep(static_cast<DWORD>(period)+1);
    return last=clockMs();
}

void Pacer::start(HWND target,UINT msg) {
    window=target; message=msg;
    wake=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    require(wake!=nullptr,"animation clock");
    thread=std::thread([this]{ loop(); });
}
void Pacer::stop() {
    closing=true;
    if (wake) SetEvent(wake);
    if (thread.joinable()) thread.join();
    if (wake) CloseHandle(wake);
    wake=nullptr;
}
void Pacer::follow(HMONITOR display,bool changed) {
    if (monitor.exchange(display)!=display || changed) ++epoch;
}
void Pacer::loop() {
    // The thread only waits and posts. Priority buys punctual ticks on a busy PC.
    SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_TIME_CRITICAL);
    VBlank blank;
    unsigned opened=0;
    while (!closing) {
        if (!active) { WaitForSingleObject(wake,INFINITE); if (blank.lost()) opened=0; continue; }
        if (const auto now=epoch.load(); opened!=now) { opened=now; blank.open(monitor); }
        blank.wait();
        if (active && !closing && !pending.exchange(true) && !PostMessageW(window,message,0,0)) pending=false;
    }
}
