#include "tray.hpp"
#include "features.hpp"
#include <atomic>
#include <cwctype>
#include <future>
#include <mutex>
#include <thread>

// Fixed layout used between Shell_NotifyIcon and the taskbar. Handles are 32
// bits wide even between 64-bit programs.
#pragma pack(push,4)
struct WireIcon {
    DWORD size, window, id, flags, callback, icon;
    wchar_t tip[128];
    DWORD state, stateMask;
    wchar_t info[256];
    DWORD version;
    wchar_t title[64];
    DWORD infoFlags;
    GUID guid;
    DWORD balloon;
};
struct WireMessage { DWORD signature, command; WireIcon icon; };
struct WireQuery { DWORD signature, command, size, padding, window, id; GUID guid; };
#pragma pack(pop)
static_assert(sizeof(WireIcon)==956 && offsetof(WireMessage,icon)==8 && sizeof(WireQuery)==40);
static constexpr DWORD wireSignature=0x34753423;

struct Entry {
    unsigned token{};
    HWND window{};
    UINT id{}, callback{}, version{};
    GUID guid{};
    bool named{}, hidden{};
    DWORD pid{};
    wstring program, tip;
    HICON icon{};
    unsigned revision{};
    RECT place{};
};

static std::mutex mutex;
static vector<Entry> entries;
static RECT arrowPlace{};
static unsigned nextToken=1;
static bool posted{};
static std::thread host;
static std::atomic<HWND> tray{};
static std::atomic<int> aside{};
static HWND listener{};
static wstring trayName;

static bool isLive() { return trayName==L"Shell_TrayWnd"; }

HWND realTaskbar() {
    for (HWND w=nullptr;(w=FindWindowExW(nullptr,w,L"Shell_TrayWnd",nullptr))!=nullptr;) {
        DWORD pid=0;
        GetWindowThreadProcessId(w,&pid);
        if (pid!=GetCurrentProcessId()) return w;
    }
    return nullptr;
}

static LRESULT pass(UINT msg,WPARAM wp,LPARAM lp) {
    const HWND target=isLive()?realTaskbar():nullptr;
    DWORD_PTR result=0;
    if (!target || !SendMessageTimeoutW(target,msg,wp,lp,SMTO_ABORTIFHUNG|SMTO_NOTIMEOUTIFNOTHUNG,3000,&result)) return 0;
    return static_cast<LRESULT>(result);
}

static wstring programOf(DWORD pid) {
    HANDLE p=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if (!p) return L"unknown";
    wchar_t name[2048]{};
    DWORD size=static_cast<DWORD>(std::size(name));
    const bool ok=QueryFullProcessImageNameW(p,0,name,&size)!=FALSE;
    CloseHandle(p);
    return ok?lower(fs::path(name).filename().wstring()):L"unknown";
}

// Called with the lock held. One message covers any number of changes.
static void changed() {
    if (!std::exchange(posted,true)) PostMessageW(listener,wmTrayIcons,0,0);
}
static HWND wide(DWORD handle) { return reinterpret_cast<HWND>(static_cast<LONG_PTR>(static_cast<LONG>(handle))); }

static vector<Entry>::iterator lookup(HWND window,UINT id,const GUID& guid,bool named) {
    return std::find_if(entries.begin(),entries.end(),[&](const Entry& e) {
        return named?e.named && IsEqualGUID(e.guid,guid):e.window==window && e.id==id;
    });
}

static LRESULT receive(const COPYDATASTRUCT& data,LRESULT passed) {
    WireMessage msg{};
    if (data.cbData<offsetof(WireMessage,icon)+offsetof(WireIcon,tip) || !data.lpData) return passed;
    memcpy(&msg,data.lpData,std::min<size_t>(data.cbData,sizeof(msg)));
    if (msg.signature!=wireSignature) return passed;
    const auto& in=msg.icon;
    const bool named=(in.flags&NIF_GUID) && in.size>=offsetof(WireIcon,guid)+sizeof(GUID);
    const HWND window=wide(in.window);
    std::lock_guard lock(mutex);
    auto it=lookup(window,in.id,in.guid,named);
    switch (msg.command) {
    case NIM_ADD: case NIM_MODIFY: {
        if (it==entries.end()) {
            // A program that never repeats its request shows up on its next
            // change, provided the taskbar knows that icon.
            if ((msg.command==NIM_MODIFY && isLive() && !passed) || !IsWindow(window) || entries.size()>=512) return passed;
            Entry fresh;
            fresh.token=nextToken++;
            GetWindowThreadProcessId(window,&fresh.pid);
            fresh.program=programOf(fresh.pid);
            entries.push_back(std::move(fresh));
            it=entries.end()-1;
        }
        auto& e=*it;
        e.window=window; e.id=in.id;
        if (named) { e.named=true; e.guid=in.guid; }
        if (in.flags&NIF_MESSAGE) e.callback=in.callback;
        if (in.flags&NIF_TIP) e.tip.assign(in.tip,wcsnlen(in.tip,std::size(in.tip)));
        if (in.flags&NIF_STATE) e.hidden=((in.state&in.stateMask)|(e.hidden?NIS_HIDDEN&~in.stateMask:0u))&NIS_HIDDEN;
        if (in.flags&NIF_ICON) {
            // The sender waits for this answer, so its handle is still valid.
            const auto copy=in.icon?CopyIcon(reinterpret_cast<HICON>(static_cast<LONG_PTR>(static_cast<LONG>(in.icon)))):nullptr;
            if (copy || !in.icon) {
                if (e.icon) DestroyIcon(e.icon);
                e.icon=copy; ++e.revision;
            }
        }
        changed();
        return TRUE;
    }
    case NIM_DELETE:
        if (it==entries.end()) return passed;
        if (it->icon) DestroyIcon(it->icon);
        entries.erase(it);
        changed();
        return TRUE;
    case NIM_SETVERSION:
        if (it==entries.end()) return passed;
        it->version=in.version;
        changed();
        return TRUE;
    }
    return passed;
}

static LRESULT locate(const COPYDATASTRUCT& data,WPARAM wp,LPARAM lp) {
    if (data.cbData>=sizeof(WireQuery) && data.lpData) {
        WireQuery query{};
        memcpy(&query,data.lpData,sizeof(query));
        std::lock_guard lock(mutex);
        const auto it=lookup(wide(query.window),query.id,query.guid,!IsEqualGUID(query.guid,GUID{}));
        if (it!=entries.end() && (query.command==1 || query.command==2)) {
            const RECT& r=IsRectEmpty(&it->place)?arrowPlace:it->place;
            if (!IsRectEmpty(&r)) return query.command==1?MAKELPARAM(r.left,r.top):MAKELPARAM(r.right,r.bottom);
        }
    }
    return pass(WM_COPYDATA,wp,lp);
}

static LRESULT CALLBACK trayProc(HWND window,UINT msg,WPARAM wp,LPARAM lp) {
    if (msg==WM_COPYDATA && lp) {
        const auto& data=*reinterpret_cast<const COPYDATASTRUCT*>(lp);
        if (data.dwData==1) return receive(data,pass(msg,wp,lp));
        if (data.dwData==3) return locate(data,wp,lp);
        return pass(msg,wp,lp);
    }
    if (msg==WM_TIMER) {
        // Explorer raises its window now and then. Programs find the first one.
        if (isLive() && !aside && FindWindowW(trayName.c_str(),nullptr)!=window)
            SetWindowPos(window,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
        return 0;
    }
    if (msg==WM_CLOSE) return 0;
    if (msg==WM_DESTROY) { PostQuitMessage(0); return 0; }
    if (msg==WM_APP+99) { DestroyWindow(window); return 0; }
    if (msg==WM_COMMAND || (msg>=WM_USER && msg<0x8000)) return pass(msg,wp,lp);
    return DefWindowProcW(window,msg,wp,lp);
}

static HWND openTray() {
    WNDCLASSEXW cls{sizeof(cls)};
    cls.hInstance=GetModuleHandleW(nullptr);
    cls.lpszClassName=trayName.c_str();
    cls.lpfnWndProc=trayProc;
    if (!RegisterClassExW(&cls) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return nullptr;
    // Never shown. Its position matches the taskbar for programs that ask.
    RECT box{};
    if (const HWND taskbar=isLive()?realTaskbar():nullptr) GetWindowRect(taskbar,&box);
    const HWND window=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,trayName.c_str(),L"",WS_POPUP|WS_CLIPCHILDREN|WS_CLIPSIBLINGS,
        box.left,box.top,box.right-box.left,box.bottom-box.top,nullptr,nullptr,cls.hInstance,nullptr);
    if (!window) return nullptr;
    cls.lpszClassName=L"TrayNotifyWnd";
    cls.lpfnWndProc=DefWindowProcW;
    if (isLive() && (RegisterClassExW(&cls) || GetLastError()==ERROR_CLASS_ALREADY_EXISTS))
        CreateWindowExW(0,L"TrayNotifyWnd",nullptr,WS_CHILD,0,0,box.right-box.left,box.bottom-box.top,window,nullptr,cls.hInstance,nullptr);
    ChangeWindowMessageFilterEx(window,WM_COPYDATA,MSGFLT_ALLOW,nullptr);
    SetWindowPos(window,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
    SetTimer(window,1,250,nullptr);
    return window;
}

// Its own thread, so another program never waits for 12Bar to paint.
bool startTray(HWND window,const wchar_t* name) {
    if (host.joinable()) return true;
    listener=window; trayName=name; posted=false;
    std::promise<HWND> ready;
    auto opened=ready.get_future();
    host=std::thread([&ready] {
        const HWND own=openTray();
        ready.set_value(own);
        MSG msg{};
        if (own) while (GetMessageW(&msg,nullptr,0,0)>0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    });
    const HWND own=opened.get();
    if (!own) { host.join(); return false; }
    tray=own;
    // Programs answer this by adding their icons again, as after an Explorer restart.
    if (isLive()) SendNotifyMessageW(HWND_BROADCAST,RegisterWindowMessageW(L"TaskbarCreated"),trayAnnounce,0);
    return true;
}
void stopTray() {
    if (!host.joinable()) return;
    PostMessageW(tray.exchange(nullptr),WM_APP+99,0,0);
    joinWorker(host,L"tray");
    std::lock_guard lock(mutex);
    for (auto& e:entries) if (e.icon) DestroyIcon(e.icon);
    entries.clear();
}
static void order(HWND window,HWND after) { SetWindowPos(window,after,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE); }
TaskbarCall::TaskbarCall() {
    if (aside++==0) if (const HWND w=tray.load()) order(w,HWND_NOTOPMOST);
}
TaskbarCall::~TaskbarCall() {
    if (--aside==0) if (const HWND w=tray.load()) order(w,HWND_TOPMOST);
}
bool trayRunning() { return host.joinable(); }

static wstring keyOf(const Entry& e) {
    wchar_t guid[64]{};
    if (e.named && StringFromGUID2(e.guid,guid,64)) return e.program+L"|"+guid;
    // Some programs number their icon from a window handle, new every launch.
    return e.program+L"|"+(e.id>0xFFFF?wstring(L"*"):std::to_wstring(e.id));
}

// Start from what was chosen in Windows' own taskbar settings.
static bool promoted(const Entry& e) {
    HKEY root=nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,L"Control Panel\\NotifyIconSettings",0,KEY_READ,&root)!=ERROR_SUCCESS) return true;
    wchar_t guid[64]{};
    if (e.named) (void)StringFromGUID2(e.guid,guid,64);
    bool found=false;
    wchar_t name[128]{};
    DWORD length=128;
    for (DWORD i=0;!found && RegEnumKeyExW(root,i,name,&length,nullptr,nullptr,nullptr,nullptr)==ERROR_SUCCESS;++i,length=128) {
        DWORD on=0,size=sizeof(on),id=0;
        if (RegGetValueW(root,name,L"IsPromoted",RRF_RT_REG_DWORD,nullptr,&on,&size)!=ERROR_SUCCESS || !on) continue;
        wchar_t text[2048]{};
        size=sizeof(text);
        if (RegGetValueW(root,name,L"ExecutablePath",RRF_RT_REG_SZ,nullptr,text,&size)!=ERROR_SUCCESS ||
            lower(fs::path(text).filename().wstring())!=e.program) continue;
        if (e.named) {
            size=sizeof(text);
            found=RegGetValueW(root,name,L"IconGuid",RRF_RT_REG_SZ,nullptr,text,&size)==ERROR_SUCCESS && _wcsicmp(text,guid)==0;
        } else {
            size=sizeof(id);
            found=RegGetValueW(root,name,L"UID",RRF_RT_REG_DWORD,nullptr,&id,&size)==ERROR_SUCCESS && (id==e.id || (id>0xFFFF && e.id>0xFFFF));
        }
    }
    RegCloseKey(root);
    return found;
}

// 12Bar already draws the system's volume and network.
static bool duplicate(const Entry& e) {
    return e.named && (e.guid.Data1==0x7820AE73 || e.guid.Data1==0x7820AE74) && e.guid.Data2==0x23E3 && e.guid.Data3==0x4229;
}

bool readTray(Model& model) {
    vector<TrayIcon> now;
    const auto dimmer=std::exchange(model.dimmer,std::nullopt);
    std::lock_guard lock(mutex);
    posted=false;
    std::erase_if(entries,[](Entry& e) {
        if (IsWindow(e.window)) return false;
        if (e.icon) DestroyIcon(e.icon);
        return true;
    });
    for (const auto& e:entries) {
        if (e.hidden || !e.icon || duplicate(e) || (e.pid==GetCurrentProcessId() && isLive())) continue;
        const auto old=std::find_if(model.tray.begin(),model.tray.end(),[&](const TrayIcon& t){return t.token==e.token;});
        TrayIcon item;
        if (old!=model.tray.end()) item=*old;
        else if (dimmer && dimmer->token==e.token) item=*dimmer;
        item.token=e.token; item.window=e.window; item.id=e.id; item.callback=e.callback; item.version=e.version;
        item.pid=e.pid; item.tip=e.tip; item.key=keyOf(e);
        if (!item.image || item.revision!=e.revision) { item.image=decodeIcon(e.icon); item.revision=e.revision; }
        if (std::none_of(model.prefs.icons.begin(),model.prefs.icons.end(),[&](const auto& p){return p.first==item.key;}) && model.prefs.icons.size()<256)
            model.prefs.icons.emplace_back(item.key,isLive()?promoted(e):true);
        now.push_back(std::move(item));
    }
    const auto before=std::exchange(model.tray,std::move(now));
    model.arrangeTray();
    return (dimmer?dimmer->token:0)!=(model.dimmer?model.dimmer->token:0) || !std::equal(before.begin(),before.end(),model.tray.begin(),model.tray.end(),
        [](const TrayIcon& a,const TrayIcon& b){return a.token==b.token && a.shown==b.shown;});
}

void placeTray(const vector<std::pair<unsigned,RECT>>& places,const RECT& arrow) {
    std::lock_guard lock(mutex);
    arrowPlace=arrow;
    for (auto& e:entries) {
        const auto it=std::find_if(places.begin(),places.end(),[&](const auto& p){return p.first==e.token;});
        e.place=it==places.end()?RECT{}:it->second;
    }
}

bool clickTray(const TrayIcon& icon,TrayClick click,POINT at) {
    // Windows Security never repeats where its clicks should go.
    if (!icon.callback && icon.key.starts_with(L"securityhealthsystray.exe")) return click==TrayClick::Hover || openLocation(L"windowsdefender:");
    if (!icon.callback || !IsWindow(icon.window)) return false;
    // Lets that program bring its own menu or window forward.
    if (click!=TrayClick::Hover) AllowSetForegroundWindow(icon.pid);
    bool ok=true;
    auto send=[&](UINT event) {
        const bool modern=icon.version>=NOTIFYICON_VERSION_4;
        ok=SendNotifyMessageW(icon.window,icon.callback,modern?MAKEWPARAM(at.x,at.y):icon.id,
            modern?MAKELPARAM(event,icon.id):static_cast<LPARAM>(event))!=FALSE && ok;
    };
    switch (click) {
    case TrayClick::Hover: send(WM_MOUSEMOVE); break;
    case TrayClick::Select:
        send(WM_LBUTTONDOWN); send(WM_LBUTTONUP);
        if (icon.version>=NOTIFYICON_VERSION) send(NIN_SELECT);
        break;
    case TrayClick::Twice: send(WM_LBUTTONDBLCLK); send(WM_LBUTTONUP); break;
    case TrayClick::Middle: send(WM_MBUTTONDOWN); send(WM_MBUTTONUP); break;
    case TrayClick::Menu:
        send(WM_RBUTTONDOWN); send(WM_RBUTTONUP);
        if (icon.version>=NOTIFYICON_VERSION) send(WM_CONTEXTMENU);
        break;
    }
    return ok;
}

int checkTray() {
    std::ofstream out("tray-check.txt");
    const HWND owner=CreateWindowExW(0,L"STATIC",nullptr,0,0,0,0,0,HWND_MESSAGE,nullptr,GetModuleHandleW(nullptr),nullptr);
    auto taskbar=[] {
        const TaskbarCall direct;
        APPBARDATA data{sizeof(data)};
        const auto state=SHAppBarMessage(ABM_GETSTATE,&data);
        const auto found=SHAppBarMessage(ABM_GETTASKBARPOS,&data);
        return std::to_string(state)+" "+std::to_string(found)+" "+std::to_string(data.uEdge)+" "+std::to_string(data.rc.left)+","+
            std::to_string(data.rc.top)+","+std::to_string(data.rc.right)+","+std::to_string(data.rc.bottom);
    };
    const auto before=taskbar();
    if (!owner || !startTray(owner)) return 1;
    MSG msg{};
    for (const double until=clockMs()+4000;clockMs()<until;Sleep(5))
        while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) DispatchMessageW(&msg);
    const bool first=FindWindowW(L"Shell_TrayWnd",nullptr)==tray.load();
    const auto during=taskbar();
    Model model;
    model.prefs.defaults(); model.dark=true; model.fixture=true;
    readTray(model);
    int pictures=0;
    for (const auto& t:model.tray) {
        pictures+=t.image!=nullptr;
        const auto key=fs::path(t.key).u8string();
        out<<(t.shown?"rail     ":"dropdown ")<<reinterpret_cast<const char*>(key.c_str())<<" v"<<t.version<<(t.callback?"":" no callback")<<"\n";
    }
    Scene bar, fly;
    model.displaySlot=true; model.arrangeTray();
    bar.layout(model.view(1920,1080,0));
    out<<"display slot "<<(model.dimmer?"Dimmer":"Windows")<<"\n";
    model.flow.panel=K_TRAY;
    for (size_t i=0;i<bar.count;++i) model.flow.page+=bar.tiles[i].id>=K_ICON;
    fly.popup(model.flow,1920,800,1800,panelTotal(model));
    Surface proof;
    paintFixture(proof,bar,&fly,model,1920,fly.tiles[0].h+84,1.);
    proof.save(L"tray-check.png");
    stopTray();
    const auto after=taskbar();
    out<<"icons "<<model.tray.size()<<", pictures "<<pictures<<", first in line "<<first<<"\ntaskbar before "<<before<<"\ntaskbar during "<<during<<"\ntaskbar after  "<<after<<std::endl;
    DestroyWindow(owner);
    return first && before==during && before==after && !model.tray.empty()?0:7;
}
