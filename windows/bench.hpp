#pragma once
#include "pace.hpp"

struct DesktopBar;

// --bench drives the real event paths with a scripted pointer target. It shares
// the smoke test's guards, so it runs no command and saves no preference.
struct Bench {
    struct Phase {
        const char* name;
        vector<double> work;                          // messages that drew
        vector<ULONG64> cycles;                       // their CPU time alone
        double other{};                               // longest message that did not
        UINT otherMessage{};
        vector<std::pair<double,double>> spans;       // when motion was expected
        double pixels{};                              // average uploaded per bar frame
    };
    DesktopBar& app;
    vector<Phase> phases;
    vector<std::pair<double,size_t>> presents;        // bar frames handed to the compositor
    vector<double> refreshes;
    std::jthread sampler;
    std::ofstream log;
    int target{}, stage{}, count{}, draws{};
    double next{}, started{}, idleFrom{};
    ULONG64 idleCycles{}, idleTsc{}, startTsc{};
    vector<int> ids;
    static constexpr UINT_PTR timer=503;
    explicit Bench(DesktopBar& owner);
    ~Bench();
    void begin();
    void step();
    void dispatched(double from,ULONG64 cycles,int drawsBefore,UINT message);
    void drew(bool main,const RECT& area);
    void advance(const char* name);
    void report();
};
