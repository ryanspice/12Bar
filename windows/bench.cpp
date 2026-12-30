#include "shell.hpp"
#include "bench.hpp"
#include <intrin.h>

Bench::Bench(DesktopBar& owner):app(owner),log("bench.txt") { phases.push_back({"startup"}); }
Bench::~Bench() { sampler.request_stop(); }

void Bench::begin() {
    app.model.reduced=false;
    const HMONITOR monitor=MonitorFromWindow(app.bar.handle,MONITOR_DEFAULTTOPRIMARY);
    sampler=std::jthread([this,monitor](std::stop_token stop) {
        SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_TIME_CRITICAL);
        VBlank blank;
        blank.open(monitor);
        while (!stop.stop_requested()) refreshes.push_back(blank.wait());
    });
    started=clockMs(); startTsc=__rdtsc();
    SetTimer(app.bar.handle,timer,USER_TIMER_MINIMUM,nullptr);
}

void Bench::dispatched(double from,ULONG64 cycles,int drawsBefore,UINT message) {
    const double spent=clockMs()-from;
    ULONG64 now=0;
    QueryThreadCycleTime(GetCurrentThread(),&now);
    auto& phase=phases.back();
    if (draws!=drawsBefore) { phase.work.push_back(spent); phase.cycles.push_back(now-cycles); }
    else if (spent>phase.other) { phase.other=spent; phase.otherMessage=message; }
}
void Bench::drew(bool main,const RECT& area) {
    ++draws;
    if (main) presents.emplace_back(clockMs(),static_cast<size_t>(area.right-area.left)*static_cast<size_t>(area.bottom-area.top));
}
void Bench::advance(const char* name) {
    ++stage; count=0;
    phases.push_back({name});
    next=clockMs()+400;
}

void Bench::step() {
    const double now=clockMs();
    if (now<next) return;
    auto& phase=phases.back();
    auto& model=app.model;
    switch (stage) {
    case 0:
        if ((!model.links.complete || !app.avatarReady || !app.mediaReady) && now-started<8000) return;
        log<<"Desktop "<<app.area.right-app.area.left<<" by "<<app.area.bottom-app.area.top<<", rail "
            <<app.bar.surface.pixelWidth()<<"x"<<app.bar.surface.pixelHeight()<<", "<<model.running.size()<<" windows, "
            <<model.links.programs.size()<<" programs, visible "<<(IsWindowVisible(app.bar.handle)?1:0)<<"\n";
        advance("full redraw");
        break;
    case 1:
        app.draw(app.bar);
        if (++count==120) {
            for (size_t i=0;i<app.bar.scene.count;++i) {
                const int id=app.bar.scene.tiles[i].id;
                if (id>0 && id!=K_ANCHOR) ids.push_back(id);
            }
            advance("hover");
        }
        break;
    case 2:
        if (count==60) { target=0; app.hoverChanged(app.bar,0); advance("dwell"); break; }
        target=ids[count++%ids.size()];
        phase.spans.emplace_back(now,now+145);
        app.hoverChanged(app.bar,target);
        next=now+200;
        break;
    case 3:
        if (count==10) { advance("growing"); break; }
        if (count++%2==0) {
            target=K_ANCHOR;
            phase.spans.emplace_back(now,now+1000);
            app.hoverChanged(app.bar,target);
            next=now+1200;
        } else {
            // End the span when the list opened, so the target is not overstated.
            target=0;
            app.dispatch(K_DISMISS);
            app.hoverChanged(app.bar,0);
            next=now+250;
        }
        break;
    case 4:
        // The rail glides between a short and a long window title.
        if (count==30) { advance("typing"); app.dispatch(K_SEARCH); break; }
        model.active.title=count++%2?L"Mail":L"Quarterly planning notes and budget review";
        phase.spans.emplace_back(now,now+260);
        app.recompute();
        next=now+320;
        break;
    case 5: {
        static constexpr std::array<const wchar_t*,8> words{L"notepad",L"calculator",L"settings",L"paint",L"terminal",L"system",L"microsoft",L"control"};
        int at=count++;
        size_t i=0;
        for (;i<words.size() && at>=static_cast<int>(wcslen(words[i]));++i) at-=static_cast<int>(wcslen(words[i]));
        if (i==words.size()) { app.dispatch(K_DISMISS); advance("UI calls"); break; }
        SetWindowTextW(app.edit,wstring(words[i],static_cast<size_t>(at)+1).c_str());
        next=now+45;
        break;
    }
    case 6: {
        auto time=[&](const char* name,auto call) {
            vector<double> all;
            for (int i=0;i<20;++i) { const double from=clockMs(); call(); all.push_back(clockMs()-from); }
            std::sort(all.begin(),all.end());
            log<<"Call "<<name<<": median "<<all[10]<<" ms, max "<<all.back()<<" ms\n";
        };
        time("endpoint",[]{ endpoint(); });
        time("networkOnline",[]{ networkOnline(); });
        time("geometry",[&]{ app.geometry(); });
        time("refreshWindows",[&]{ model.refreshWindows(GetForegroundWindow()); });
        time("search",[&]{ Model copy=model; copy.flow.panel=K_SEARCH; copy.query=L"s"; copy.search(); });
        app.recompute();
        sampler.request_stop();
        advance("idle");
        next=clockMs()+1500;
        break;
    }
    case 7:
        // The bench clock itself must not wake an idle process.
        KillTimer(app.bar.handle,timer);
        SetTimer(app.bar.handle,timer,15000,nullptr);
        QueryProcessCycleTime(GetCurrentProcess(),&idleCycles);
        idleTsc=__rdtsc(); idleFrom=now;
        phases.back()={"idle"};
        ++stage;
        break;
    default: {
        ULONG64 cycles=0;
        QueryProcessCycleTime(GetCurrentProcess(),&cycles);
        log<<"Idle "<<(now-idleFrom)/1000<<" s: "<<100.*static_cast<double>(cycles-idleCycles)/static_cast<double>(__rdtsc()-idleTsc)<<"% of one core\n";
        KillTimer(app.bar.handle,timer);
        report();
        PostQuitMessage(0);
    }
    }
}

void Bench::report() {
    const double perMs=static_cast<double>(__rdtsc()-startTsc)/(clockMs()-started);
    if (sampler.joinable()) sampler.join();
    if (refreshes.size()<100) { log<<"FAILED no refresh samples\n"; return; }
    vector<double> gaps;
    for (size_t i=1;i<refreshes.size();++i) gaps.push_back(refreshes[i]-refreshes[i-1]);
    std::nth_element(gaps.begin(),gaps.begin()+static_cast<ptrdiff_t>(gaps.size()/2),gaps.end());
    double period=gaps[gaps.size()/2];
    // The sampler can wake late. Refine with whole-run spacing, then index
    // frames on that grid instead of trusting single wakeups.
    // Widen the span step by step, so the count of refreshes in it stays certain.
    for (size_t i=16;;i=std::min(i*2,refreshes.size()-1)) {
        const double span=refreshes[i]-refreshes.front();
        period=span/std::round(span/period);
        if (i==refreshes.size()-1) break;
    }
    log<<"Refresh "<<1000./period<<" Hz measured, "<<period<<" ms per frame\n";
    DWM_TIMING_INFO dwm{sizeof(dwm)};
    if (SUCCEEDED(DwmGetCompositionTimingInfo(nullptr,&dwm)) && dwm.rateRefresh.uiDenominator)
        log<<"Compositor states "<<static_cast<double>(dwm.rateRefresh.uiNumerator)/dwm.rateRefresh.uiDenominator<<" Hz; "
            <<refreshes.size()<<" refresh samples\n";
    log<<"Frame work is the whole UI-thread message that drew. Presented counts refresh intervals that received a new bar frame.\n";
    for (auto& phase:phases) {
        auto& w=phase.work;
        log<<"\n["<<phase.name<<"] ";
        if (w.empty()) log<<"no frames";
        else {
            std::sort(w.begin(),w.end());
            auto at=[&](double q){ return w[std::min(w.size()-1,static_cast<size_t>(q*static_cast<double>(w.size())))]; };
            log<<w.size()<<" frames, work p50 "<<at(.5)<<" p95 "<<at(.95)<<" p99 "<<at(.99)<<" max "<<w.back()<<" ms, over one refresh "
                <<std::count_if(w.begin(),w.end(),[&](double v){return v>period;});
            std::sort(phase.cycles.begin(),phase.cycles.end());
            auto cpu=[&](double q){ return static_cast<double>(phase.cycles[std::min(w.size()-1,static_cast<size_t>(q*static_cast<double>(w.size())))])/perMs; };
            log<<"; CPU time alone p50 "<<cpu(.5)<<" p95 "<<cpu(.95)<<" p99 "<<cpu(.99)<<" max "<<cpu(1)<<" ms";
        }
        log<<"; longest other message "<<phase.other<<" ms (0x"<<std::hex<<phase.otherMessage<<std::dec<<")\n";
        if (phase.spans.empty()) continue;
        std::set<int64_t> shown;
        double length=0, pixels=0;
        size_t frames=0;
        for (auto [from,to]:phase.spans) {
            length+=to-from;
            for (auto [when,size]:presents) if (when>=from && when<to) {
                shown.insert(static_cast<int64_t>(std::floor((when-refreshes.front())/period)));
                pixels+=static_cast<double>(size); ++frames;
            }
        }
        const double expected=length/period;
        log<<"    presented "<<1000.*static_cast<double>(shown.size())/length<<" fps of "<<1000./period<<", missed "
            <<std::max(0.,expected-static_cast<double>(shown.size()))<<" of "<<expected<<" refreshes, "
            <<(frames?pixels/static_cast<double>(frames):0)<<" pixels uploaded per frame\n";
    }
}
