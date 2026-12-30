#pragma once
#include "host.hpp"

// The center panel's two correspondents. Instant is the person's own Codex CLI
// with every tool turned off. Dot is one message through a caller script named
// in the settings file. Nothing is sent before the person presses Send.
struct Shot {
    HMONITOR monitor{};
    HWND without{};            // the panel, which stays out of the picture
    std::string jpeg;          // filled when it is first sent
};
struct AskJob {
    int via{};                 // K_MODE is Instant, K_MODE+1 is Dot
    wstring text;
    bool alone{};              // without the conversation so far
    vector<std::pair<wstring,wstring>> earlier;  // question and answer, for a restarted Codex
    wstring caller;            // Dot's script
    std::shared_ptr<Shot> shot;  // a Together round sends the same one three times
    bool dotNext{};            // Dot is asked right after this, so its room opens meanwhile
};
struct AskNews {
    enum State { Writing, Done, Failed } state{};
    wstring text;              // the whole answer so far, or what went wrong
    wstring model;
    wstring progress;          // while there is no text yet
};
// Starts Codex so the first answer is quick, and with a script opens Dot's room.
// Sends nothing and uses no allowance.
void warmAsk(HWND window,const wstring& dotCaller=L"");
bool startAsk(HWND window,AskJob job);  // answers with wmAsk. False while one is running.
void cancelAsk();
void forgetAsk();              // drops the conversation Codex holds
std::optional<AskNews> takeAsk();
void stopAsk();
bool codexInstalled();
int checkAsk(const wstring& dotCaller);  // --ask-check, one short question without the bar

// What the app in front shares. Text comes later, because the app may be slow.
std::string takeScreen(HMONITOR monitor,HWND without);  // empty if Windows refuses
void readSelection(HWND window,const Target& app,int graceMs=160);  // answers with wmSelection
std::optional<wstring> takeSelection();

// Splits the closing block of suggestions from an answer. Unknown lines are dropped.
wstring splitSteps(const wstring& answer,vector<Step>& steps);
wstring askMessage(const wstring& question,const wstring& app,const wstring& title,const wstring& selection);
wstring checkMessage(const wstring& question,const wstring& draft);
wstring finishMessage(const wstring& question,const wstring& draft,const wstring& check);
inline constexpr size_t askLimit=1800, dotLimit=4000;
wstring excerpt(const wstring& text,size_t limit);
