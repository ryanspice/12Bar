#pragma once
#include "host.hpp"

// One entry of any menu 12Bar shows, including one mirrored from another app.
struct MenuNode {
    wstring text, hint, icon;
    int id{};
    bool enabled{true}, checked{}, separator{};
    vector<MenuNode> children;
    HMENU menu{};       // classic source menu
    UINT position{};
    bool byPosition{};
    int element{-1};    // index in a modern app's menu bar
};
struct AppMenu {
    HWND owner{};
    DWORD pid{};
    vector<MenuNode> items;
};

// Reads the menu bar on a worker. A slow or hung app gives an empty result.
AppMenu readAppMenu(const Target& app,int timeoutMs=450);
bool invokeAppMenu(const AppMenu& menu,const MenuNode& node);
void stopAppMenu();

// Fluent menu on Windows 11. Older systems, high contrast and screen readers
// get the system's own menu. Returns null when dismissed.
const MenuNode* showMenu(HWND parent,const Model& model,const vector<MenuNode>& items,POINT screen);

// The search text sits this far inside its field and scrolls with the caret.
inline constexpr float searchInset=14.f, searchSize=15.f;
float searchScroll(const Model& model,float fieldWidth);
float measureText(const Model& model,const wstring& text,float size);
int chatHeight(const Model& model);  // of the whole conversation, at its painted width
wstring stepLabel(const Step& step,const Model& model);
int panelTotal(const Model& model);  // what tb_panel wants to know about the open panel

struct Backdrop { UINT width{},height{}; vector<BYTE> pixels; };
Backdrop readBackdrop(const RECT& monitor,bool dark);
void requestBackdrop(HWND window,const RECT& monitor,bool dark);  // answers with wmBackdrop
Backdrop takeBackdrop();
void stopBackdrop();
void setBackdrop(const Backdrop& image);  // used by every rail painted after this

wstring webLink(const wstring& typed);
wstring linkHost(const wstring& link);
wstring stationTitle(const Station& s);
void requestTitle(HWND window,const wstring& link);  // answers with wmTitles
vector<Station> takeTitles();
void stopTitles();

vector<MenuNode> contextMenu(const Model& model,int id);
vector<MenuNode> startMenu(const Model& model,const AppMenu& app);

bool startsWithWindows();
bool setStartsWithWindows(bool enabled);

bool hideTaskbar();     // safe to repeat
void restoreTaskbar();
int guardTaskbar(const wchar_t* pid);  // body of the --guard process
