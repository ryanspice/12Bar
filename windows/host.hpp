#pragma once
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <shellscalingapi.h>
#include <wrl/client.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>
#include "twelve.h"
#include "commands.h"

using Microsoft::WRL::ComPtr;
using std::wstring;
using std::vector;
namespace fs = std::filesystem;
using Tile = twelve_Element;
using Flow = twelve_Flow;
using View = twelve_View;

static_assert(sizeof(Tile) == 24 && offsetof(Tile, arg) == 20);
static_assert(sizeof(Flow) == 32 && offsetof(Flow, section) == 28);
static_assert(sizeof(View) == 64 && offsetof(View, edge) == 60);
static_assert(sizeof(wchar_t) == sizeof(uint16_t));

inline int px(double dip, double scale) { return static_cast<int>(std::lround(dip*scale)); }
inline int dip(int pixels, double scale) { return static_cast<int>(std::floor(pixels/scale)); }
inline constexpr wchar_t appTitle[] = L"12Bar Blood";
inline constexpr wchar_t mainClass[] = L"12Bar.Blood.Surface.v1";
inline constexpr wchar_t profileClass[] = L"12Bar.Blood.Flyout.v1";
inline constexpr wchar_t settingsClass[] = L"12Bar.Blood.Settings.v1";
inline constexpr UINT wmTray=WM_APP+1, wmForeground=WM_APP+2, wmRefresh=WM_APP+3, wmMedia=WM_APP+4, wmFiles=WM_APP+5, wmAvatar=WM_APP+6, wmBar=WM_APP+7, wmOpen=WM_APP+8, wmFrame=WM_APP+9, wmIcons=WM_APP+10, wmDevices=WM_APP+11, wmWindows=WM_APP+12, wmBackdrop=WM_APP+13, wmTrayIcons=WM_APP+14, wmTitles=WM_APP+15, wmUpdate=WM_APP+16, wmDetails=WM_APP+17, wmAsk=WM_APP+18, wmSelection=WM_APP+19, wmStream=WM_APP+20;
inline constexpr int settingsWidth=776, settingsHeight=716;

struct Scene {
    std::array<Tile,64> tiles{};
    size_t count{};
    // What each tile shows, so an icon keeps its identity when its position in
    // the list changes. Empty for controls, which their id already tells apart.
    std::array<wstring,64> who{};
    // While the rail grows or shrinks, tiles are painted here instead. Clicks
    // always use the final layout.
    std::array<D2D1_RECT_F,64> shown{}, from{};
    std::array<bool,64> fresh{};    // has no earlier place to glide from
    std::array<bool,64> waiting{};  // not painted until its place is free
    bool moving{};
    // Starts a movement out of an earlier layout and returns the span it covers,
    // or an empty one when nothing moves. mix places every tile, from 0 to 1.
    D2D1_RECT_F glide(const Scene& before);
    void mix(float t);
    int hit(int x, int y) const { return tb_hit(tiles.data(), count, x, y); }
    int next(int id, int dir) const { return tb_next(tiles.data(), count, id, dir); }
    const Tile* find(int id) const {
        for (size_t i=0; i<count; ++i) if (tiles[i].id==id) return &tiles[i];
        return nullptr;
    }
    void layout(const View& v) { count=tb_frame(tiles.data(),tiles.size(),&v,1); who.fill({}); }
    void layout(const struct Model& m,int w,int h,int titleWidth);
    void popup(const Flow& f, int w, int h, int anchor, int total) {
        count=tb_panel(tiles.data(),tiles.size(),&f,1,w,h,anchor,total);
    }
};

// A saved link for the media panel. The title is empty until it is known.
struct Station {
    wstring url, title;
    bool operator==(const Station&) const = default;
};
inline constexpr size_t maxStations=100;

struct Options {
    std::array<int,K_RESET-K_OPTION> values{};
    vector<wstring> favorites, removed;
    vector<std::pair<wstring,bool>> icons;  // tray order, and whether each is on the rail
    // A channel's live link follows restarts. A stream's own video ID dies with it.
    vector<Station> stations{{L"https://www.youtube.com/@Meisio/live",L"World of Warcraft"}};
    size_t station{};  // the selected one
    wstring dot;       // Dot's caller script. Without one, only Instant answers.
    bool share{true};  // questions take a screenshot and the window's name along
    int operator[](int id) const { return values.at(id-K_OPTION); }
    void set(int id, int v, int op=0, int delta=0) {
        values.at(id-K_OPTION)=tb_setting(id,v,op,delta);
    }
    void defaults() { for (int k=K_OPTION+1; k<K_RESET; ++k) set(k,0,3); }
    void read(const fs::path& path);
    bool write(const fs::path& path) const;
};

enum class Source { Window, Pinned, Program, Recent, Builtin };
struct Target {
    wstring title;
    wstring path;
    wstring exe;
    HWND hwnd{};
    DWORD pid{};
    Source source{Source::Window};
    bool minimized{};
    wstring app;   // AppUserModelID, the identity Windows' own taskbar groups by
    wstring args;  // shortcut arguments
    wstring key() const;
    bool distinct() const;
    bool live() const;
};

bool sameApp(const Target& a,const Target& b);
bool isShellPath(const wstring& path);
void resolveAppLink(Target& link);  // a shortcut that only opens an installed app becomes that app

// Another program's notification area icon.
struct TrayIcon {
    unsigned token{}, revision{};
    HWND window{};
    UINT id{}, callback{}, version{};
    DWORD pid{};
    wstring key, tip;
    ComPtr<IWICBitmap> image;
    bool shown{};
};
ComPtr<IWICBitmap> decodeIcon(HICON icon);

struct Links { vector<Target> pinned, programs, recent; bool complete{}; };
struct Media {
    wstring title;
    wstring artist;
    bool playing{};
    bool available{};
    bool ours{};  // 12Bar plays it
    int progress{-1};
    bool operator==(const Media&) const = default;
};

struct Audio {
    int level{-1};
    bool muted{};
    bool operator==(const Audio&) const = default;
};

// The connection the rail shows: this PC's own hardware, not a VPN over it.
struct Link {
    enum Kind { None, Ethernet, Wifi, Other } kind{};
    bool online{};
    int bars{};
    wstring name;
    bool operator==(const Link&) const = default;
};
struct AppSound {
    wstring key;
    Target face;  // name and icon. No path means Windows' own sounds.
    int level{};
    bool muted{}, active{};
    bool operator==(const AppSound& o) const { return key==o.key && face.title==o.face.title && level==o.level && muted==o.muted && active==o.active; }
};
struct WiredPort {
    wstring name, detail;
    bool up{};
    bool operator==(const WiredPort&) const = default;
};
struct WifiNet {
    wstring name, profile;  // a profile means Windows remembers it
    vector<BYTE> ssid;
    GUID adapter{};
    int bars{};
    bool secured{}, connected{};
    bool operator==(const WifiNet& o) const { return ssid==o.ssid && profile==o.profile && bars==o.bars && secured==o.secured && connected==o.connected; }
};
struct NetworkInfo {
    enum Wifi { NoAdapter, Off, Refused, Ready } wifi{};
    vector<WiredPort> wired;
    vector<WifiNet> networks;
    int count() const { return static_cast<int>(wired.size())*100+(wifi==Refused?99:static_cast<int>(networks.size())); }
    bool operator==(const NetworkInfo&) const = default;
};

// A step the person can approve with one click. Only these exist.
struct Step {
    enum Kind { None, NewWindow, Left, Right, Maximize, Minimize, Close, Switch, Open } kind{};
    wstring name;  // the window or program for Switch and Open
    bool operator==(const Step&) const = default;
};
struct Turn {
    int who{};            // 0 the person, 1 Instant, 2 Dot, 3 a note from 12Bar
    wstring text;
};
// The center panel's conversation. It lives in memory only.
struct Chat {
    vector<Turn> turns;
    vector<Step> steps;
    Target subject;       // the window in front when the panel opened
    wstring app, selection, model, progress;  // what the running request is doing
    wstring question, draft, check;  // a Together round
    int mode{};           // Instant, Dot, Together
    int stage{};          // of a Together round: 1 drafting, 2 checking, 3 finishing
    bool asking{}, copied{};
    float scroll{};       // from the newest line up
    double since{};       // when the running request began
    std::shared_ptr<struct Shot> shot;  // of the running or last question
};

struct Model {
    Chat chat;
    Options prefs;
    Flow flow{};
    Target active;
    vector<Target> running, pins, results;  // running starts with the last used
    vector<HWND> recent;    // every window, the last used first
    vector<int> opened;     // pins that the rail shows among the open apps instead
    Links links;
    vector<TrayIcon> tray;  // the rail's first, then the dropdown's
    // Dimmer, while it runs, in place of the rail's Display shortcut. Kept out
    // of the list above. A rail too narrow for that shortcut leaves it there.
    std::optional<TrayIcon> dimmer;
    bool displaySlot{};
    unsigned carried{};     // the one being dragged
    int selFrom{}, selTo{}; // selection in the search text
    bool caretOn{true};
    Media media;
    Audio sound;
    Link link;
    vector<AppSound> sounds;
    wstring output, joining;  // default speaker, and the Wi-Fi network being joined
    NetworkInfo network;
    int listed{};             // panel whose list has arrived
    vector<BYTE> avatar;
    wstring user, initials, time, date, weekday;
    wstring query, message, linkNote;
    wstring update;  // version waiting for a restart
    int hover{}, focus{}, pressed{}, preview{-1}, displays{1};
    D2D1_RECT_F mica{};  // the monitor, in this surface's units
    bool held{}, away{};  // title kept in place after a click
    bool dark{}, reduced{}, fixture{}, loading{}, finding{}, account{}, hotkey{}, framed{};
    float phase{1.0f};
    wstring caption() const;
    wstring stationName() const;
    wstring describe(int id) const;
    wstring value(int id) const;
    const Target* target(int id) const;
    const TrayIcon* icon(int id) const;
    const TrayIcon* railIcon(int id) const;  // also Dimmer in the Display slot
    void arrangeTray();
    bool moveIcon(unsigned token,bool shown,int index);
    void search();
    void rebuildPins();
    void arrangePins();
    bool isPinned(const Target& t) const;
    void togglePin(const Target& t);
    View view(int w, int h, int titleWidth) const;
    enum Change { Same, Titles, Windows };  // Titles: only of windows the rail shows as icons
    Change refreshWindows(HWND foreground);
    Change applyWindows(vector<Target> apps, HWND foreground);
    bool updateClock();
    void resolveStyle();
};

fs::path configPath();
// Waits for a worker while still answering it. A shell extension it loaded may
// need this thread, and a plain join would leave each waiting for the other.
inline std::atomic<const wchar_t*> joining{L"windows"};  // named if closing gets stuck
template<class Thread> void joinWorker(Thread& worker,const wchar_t* name) {
    if (!worker.joinable()) return;
    joining=name;
    HANDLE handle=worker.native_handle();
    DWORD index=0;
    CoWaitForMultipleHandles(COWAIT_DISPATCH_CALLS|COWAIT_DISPATCH_WINDOW_MESSAGES,INFINITE,1,&handle,&index);
    worker.join();
}
wstring lower(wstring value);
wstring userName();
wstring nameInitials(const wstring& name);
bool networkOnline();
bool sendShortcut(WORD key, bool withWin=true);
bool openLocation(const wstring& target, const wchar_t* args=nullptr);
bool toggleWindow(const Target& t, bool minimize);
Audio endpoint(int next=-1, bool toggle=false);
bool launchTarget(const Target& t, bool preferOpen);
void startServices(HWND window);
vector<Target> listWindows();
void startDevices(HWND window);
void requestWindows();
std::optional<vector<Target>> takeWindows();
void serviceRequest(int kind);
bool receiveUpdate(UINT msg,Model& model);
void stopServices();
enum MenuCommand { MenuPin=6001, MenuShow, MenuMinimize, MenuMaximize, MenuNew, MenuClose, MenuFolder, MenuLinks, MenuUpdate, MenuLeave, MenuLeft, MenuRight, MenuBrowse, MenuStop, MenuIcon=6100 };
wstring label(int id);
wstring glyph(int id);
bool isSlider(int id);
bool isVolume(int id);  // the PC's or an app's
int sliderPosition(const Tile& e, int x);
int sliderStart(const Tile& e);
int sliderEnd(const Tile& e);
void require(bool condition, const char* operation);

class Surface {
    HBITMAP dib{};
    HDC memory{};
    HGDIOBJ saved{};
    void* bits{};
    int width{},height{};
    RECT part{};
    bool partial{};
    ComPtr<IWICBitmap> pixels;
    std::map<std::array<float,8>,ComPtr<ID2D1GradientStopCollection>> stops;
public:
    ComPtr<ID2D1RenderTarget> rt;
    ComPtr<ID2D1BitmapBrush> mica;
    unsigned micaVersion{};
    BYTE opacity{255};  // of the whole window, while it slides in or out
    int lift{};
    double scale{1.0};
    bool awaiting{};  // an icon on this surface is still loading
    Surface()=default;
    Surface(const Surface&)=delete;
    Surface& operator=(const Surface&)=delete;
    ~Surface();
    void clear();
    // With an area, everything outside it is kept from the previous frame.
    void begin(int w, int h, double factor, const RECT* area=nullptr);
    ID2D1GradientStopCollection* blend(const D2D1_COLOR_F& a, const D2D1_COLOR_F& b);
    bool touches(const Tile& tile) const;
    bool same(const Surface& other) const;
    void finish();
    void save(const fs::path& path) const;
    bool present(HWND wnd, int x, int y) const;
    void copy(HDC target) const;
    void print(HDC target) const;
    const RECT& painted() const { return part; }
    int pixelWidth() const { return width; }
    int pixelHeight() const { return height; }
    BYTE alpha(int x,int y) const;
    int horizontalContrast(const Tile& tile) const;
};

// Icons arrive from other processes and shell extensions. The desktop bar reads
// them on a worker that hands back plain pixels.
struct Pixels { UINT width{},height{}; vector<BYTE> bytes; bool guess{}; };
ComPtr<IWICBitmap> convertIcon(IWICImagingFactory* factory,HICON icon);
ComPtr<IWICBitmap> readIcon(IWICImagingFactory* factory,const Target& target,bool* guess=nullptr);
bool isBrowser(const wstring& exe);
ComPtr<IWICBitmap> resizeIcon(IWICImagingFactory* factory,IWICBitmap* image,UINT size);
void startIcons(HWND window);
void stopIcons();
bool requestIcon(const wstring& key,const Target& target);  // false without a worker
std::map<wstring,Pixels> takeIcons();
bool storeIcons();  // whether a picture already shown has changed
void recheckIcons(const Model& model);  // sites in browser windows set theirs late

void initGraphics();
void endGraphics();
int measureTitle(const Model& m);
void paint(Surface& surface, const Scene& s, const Model& model, int kind);
void paintFixture(Surface& target, const Scene& bar, const Scene* popup, const Model& m, int width, int height, double factor);
int verify();
int run(bool smoke,bool bench);
double clockMs();  // high-resolution monotonic milliseconds
inline DWORD ticks() { return static_cast<DWORD>(static_cast<uint64_t>(clockMs())); }
