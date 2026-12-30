#pragma once
#include "host.hpp"
#include <dxgi.h>
#include <atomic>
#include <thread>

// The refresh of one monitor. Mixed-refresh desktops need the output the bar
// is on, so this follows a monitor rather than the primary display. One thread
// owns each instance.
class VBlank {
    ComPtr<IDXGIOutput> output;
    HANDLE timer{};
    bool failed{};
    double last{};
public:
    double period{1000./60.};
    VBlank();
    ~VBlank();
    VBlank(const VBlank&)=delete;
    VBlank& operator=(const VBlank&)=delete;
    void open(HMONITOR monitor);
    bool lost() const { return failed; }
    double wait();   // returns the time of the refresh, in clockMs()
};

// Posts one message per refresh while something moves, and sleeps otherwise.
// A tick is only posted after the last one was handled, so a slow frame drops
// refreshes instead of queueing them ahead of the pointer and keyboard.
class Pacer {
    std::thread thread;
    HANDLE wake{};
    HWND window{};
    UINT message{};
    std::atomic<HMONITOR> monitor{};
    std::atomic<unsigned> epoch{1};
    std::atomic<bool> active{}, pending{}, closing{};
    void loop();
public:
    Pacer()=default;
    ~Pacer() { stop(); }
    Pacer(const Pacer&)=delete;
    Pacer& operator=(const Pacer&)=delete;
    void start(HWND target,UINT msg);
    void stop();
    void follow(HMONITOR display,bool changed);
    void run() { if (!active.exchange(true) && wake) SetEvent(wake); }
    void rest() { active=false; }
    void handled() { pending=false; }
};
