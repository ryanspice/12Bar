#include "features.hpp"
#include "version.hpp"

static const wchar_t* startIconName(int style) {
    constexpr const wchar_t* names[]={L"Colorful",L"Windows blue",L"Monochrome",L"Orb",L"Dots"};
    return names[std::clamp(style,0,4)];
}

wstring label(int id) {
    switch (id) {
    case K_START: return L"Start";
    case K_ANCHOR: return L"12Bar";
    case K_SEARCH: return L"Search";
    case K_TITLE: return L"Minimize";
    case K_WINDOWS: return L"Windows";
    case K_PINS: return L"Pinned";
    case K_TASKVIEW: return L"Task view";
    case K_WIDGETS: return L"Widgets";
    case K_MEDIA: return L"Media";
    case K_PLAY: return L"Play or pause";
    case K_PROFILE: return L"Profile";
    case K_CLOCK: return L"Calendar";
    case K_DISPLAY: return L"Display";
    case K_NETWORK: return L"Network";
    case K_SOUND: return L"Sound";
    case K_TRAY: return L"Quick settings";
    case K_SETTINGS: return L"12Bar settings";
    case K_OSSETTINGS: return L"Windows Settings";
    case K_ACCOUNT: return L"Manage account";
    case K_DESKTOP: return L"Desktop";
    case K_EXPLORER: return L"Files";
    case K_NOTIFY: return L"Alerts";
    case K_BLUETOOTH: return L"Bluetooth";
    case K_POWER: return L"Power";
    case K_MIXER: return L"Volume mixer";
    case K_MUTE: return L"Mute";
    case K_AUDIO: return L"Output and sound settings";
    case K_NETSETTINGS: return L"Network settings";
    case K_LOCATION: return L"Turn on location to list Wi-Fi";
    case K_SEND: return L"Send";
    case K_SHARE: return L"What the panel shares";
    case K_COPY: return L"Copy the last answer";
    case K_CLEAR: return L"Clear the conversation";
    case K_MODE: return L"Instant";
    case K_MODE+1: return L"Dot";
    case K_MODE+2: return L"Together";
    case K_DO: return L"New window";
    case K_DO+1: return L"Snap to the left";
    case K_DO+2: return L"Snap to the right";
    case K_DO+3: return L"Maximize";
    case K_DO+4: return L"Minimize";
    case K_DO+5: return L"Close window";
    case K_FOLD: return L"Ethernet";
    case K_FOLD+1: return L"Wi-Fi";
    case K_VOLUME: return L"Volume";
    case K_SYSTEM_SEARCH: return L"Search Windows";
    case K_OPEN_VIDEO: return L"Open in browser";
    case K_ADD: return L"Add link";
    case K_SIGNIN: return L"YouTube sign-in";
    case K_HIDE: return L"Hide 12Bar";
    case K_QUIT: return L"Quit 12Bar";
    case K_REVEAL: return L"Show 12Bar";
    case K_PREVIOUS: return L"Previous";
    case K_MORE: return L"More";
    case K_THEME: return L"Theme";
    case K_SCALE: return L"Scale";
    case K_OFFSET_X: return L"Center offset";
    case K_OFFSET_Y: return L"Distance from top";
    case K_OPACITY: return L"Rail opacity";
    case K_LEFT: return L"Start and widgets";
    case K_SHOW_PINS: return L"Pinned shortcuts";
    case K_FOLLOW: return L"Move open pins to the right";
    case K_SHOW_APPS: return L"Running apps";
    case K_SHOW_MEDIA: return L"Media rail";
    case K_MEDIA_TITLE: return L"Show title";
    case K_AUTO_HIDE: return L"Auto-hide";
    case K_REDUCED: return L"Reduce motion";
    case K_RESERVE: return L"Reserve top edge";
    case K_PROGRESS: return L"Playback progress";
    case K_FONT: return L"Typeface";
    case K_HEIGHT: return L"Bar height";
    case K_EDGE: return L"Distance from sides";
    case K_MATERIAL: return L"Background";
    case K_START_ICON: return L"Start icon";
    case K_IDLE_SEARCH: return L"Center when idle";
    case K_TRAY_ICONS: return L"App tray icons";
    case K_DISMISS: return L"Close search";
    case K_AUTOSTART: return L"Start with Windows";
    case K_TASKBAR: return L"Hide Windows taskbar";
    case K_CLOCK_MODE: return L"Clock";
    case K_MONITOR: return L"Display";
    case K_UPDATES: return L"Automatic updates  ·  " TB_VERSION;
    case K_RESET: return L"Reset layout";
    case K_EXIT_PANEL: return L"Done";
    case K_PAGE_STYLE: return L"Appearance";
    case K_PAGE_SHELL: return L"Desktop";
    case K_PAGE_MEDIA: return L"Media";
    default: return {};
    }
}

wstring glyph(int id) {
    switch (id) {
    case K_SEARCH: case K_SYSTEM_SEARCH: return L"\uE721";
    case K_PINS: return L"\uE718";
    case K_TASKVIEW: return L"\uE7C4";
    case K_WINDOWS: return L"\uE8A9";
    case K_MEDIA: case K_PAGE_MEDIA: return L"\uE8D6";
    case K_PLAY: return L"\uE768";
    case K_TRAY: return L"\uE9E9";
    case K_PROFILE: case K_ACCOUNT: case K_SIGNIN: return L"\uE77B";
    case K_CLOCK: return L"\uE787";
    case K_NETWORK: return L"\uE701";
    case K_SOUND: case K_VOLUME: return L"\uE767";
    case K_DISPLAY: case K_PAGE_SHELL: return L"\uE7F4";
    case K_OSSETTINGS: case K_NETSETTINGS: case K_AUDIO: return L"\uE713";
    case K_SEND: return L"\uE724";
    case K_COPY: return L"\uE8C8";
    case K_CLEAR: return L"\uE74D";
    case K_DO: return L"\uE78B";
    case K_DO+1: return L"\uE90C";
    case K_DO+2: return L"\uE90D";
    case K_DO+3: return L"\uE922";
    case K_DO+4: return L"\uE921";
    case K_DO+5: return L"\uE8BB";
    case K_LOCATION: return L"\uE707";
    case K_FOLD: return L"\uE839";
    case K_FOLD+1: return L"\uE701";
    case K_SETTINGS: return L"\uE771";
    case K_DESKTOP: return L"\uE8A5";
    case K_EXPLORER: return L"\uE8B7";
    case K_NOTIFY: return L"\uEA8F";
    case K_BLUETOOTH: return L"\uE702";
    case K_POWER: return L"\uE7E8";
    case K_MIXER: return L"\uE9E9";
    case K_MUTE: return L"\uE74F";
    case K_OPEN_VIDEO: return L"\uE8A7";
    case K_ADD: return L"\uE710";
    case K_HIDE: return L"\uED1A";
    case K_QUIT: case K_DISMISS: return L"\uE8BB";
    case K_PREVIOUS: return L"\uE70E";
    case K_MORE: return L"\uE70D";
    case K_PAGE_STYLE: return L"\uE790";
    default: return L"\uE8A5";
    }
}

wstring Model::value(int id) const {
    const auto v=prefs[id];
    switch (id) {
    case K_THEME: return v==2?L"Dark":v==1?L"Light":L"System";
    case K_SCALE: case K_OPACITY: return std::to_wstring(v)+L"%";
    case K_IDLE_SEARCH: return v?L"Search bar":L"Start icon";
    case K_MATERIAL: return v?L"Mica":L"Solid";
    case K_START_ICON: return startIconName(v);
    case K_OFFSET_X: case K_OFFSET_Y: case K_HEIGHT: case K_EDGE: return std::to_wstring(v)+L" px";
    case K_FONT: return v==1?L"Calibri":v==2?L"Verdana":L"Segoe UI";
    case K_MONITOR: return L"Display "+std::to_wstring(1+v);
    default: return v?L"On":L"Off";
    }
}

wstring Model::describe(int id) const {
    if (auto t=railIcon(id)) return t->tip;
    if (auto t=target(id)) {
        if (id==K_ANCHOR) return L"Ask about this app  ·  Hold here to see all windows";
        if (id==K_TITLE) return (away?L"Bring back  ·  ":L"Minimize  ·  ")+t->title;
        return t->title;
    }
    switch (id) {
    case K_SEARCH: return hotkey?L"Search apps, files and windows  ·  Ctrl+Alt+Space":L"Search apps, files and windows";
    case K_SOUND: return sound.level<0?L"No sound output":(sound.muted?L"Muted  ·  ":L"Volume  ·  ")+std::to_wstring(sound.level)+L"%";
    case K_PLAY: return finding?L"Stop loading  ·  "+stationName():!media.available?L"Play  ·  "+stationName():wstring(media.playing?L"Pause":L"Play");
    case K_MEDIA: return finding || media.title.empty()?stationName():media.title;
    case K_NETWORK: return link.kind==Link::None?L"Not connected":link.kind==Link::Other?L"Connected":
        (link.kind==Link::Wifi?L"Wi-Fi":L"Ethernet")+(link.name.empty() || link.name==L"Ethernet"?wstring():L"  ·  "+link.name)+(link.online?L"":L"  ·  No internet");
    case K_PROFILE: return user;
    case K_ANCHOR: return L"Ask or launch  ·  Hold here to see all windows";
    case K_TRAY: return L"Tray icons and quick settings";
    case K_SIGNIN: return account?L"Sign out of YouTube":L"Sign in to YouTube";
    default: return label(id);
    }
}

bool isVolume(int id) { return id==K_VOLUME || (id>=K_MIX && id<K_LINE); }
bool isSlider(int id) { return isVolume(id) || (id>=K_SCALE && id<=K_OPACITY) || id==K_HEIGHT || id==K_EDGE; }
int sliderStart(const Tile& e) { return e.x+(isVolume(e.id)?10:std::min(e.w/2,212)); }
int sliderEnd(const Tile& e) { return e.x+e.w-(isVolume(e.id)?59:82); }
int sliderPosition(const Tile& e,int x) {
    const int first=sliderStart(e), last=sliderEnd(e);
    return 1000*(std::clamp(x,first,last)-first)/std::max(last-first,1);
}

bool sendShortcut(WORD key,bool withWin) {
    INPUT keys[4]{};
    for (auto& k:keys) k.type=INPUT_KEYBOARD;
    keys[0].ki.wVk=withWin?VK_LWIN:VK_CONTROL;
    keys[1].ki.wVk=key;
    keys[2].ki.wVk=key; keys[2].ki.dwFlags=KEYEVENTF_KEYUP;
    keys[3].ki.wVk=keys[0].ki.wVk; keys[3].ki.dwFlags=KEYEVENTF_KEYUP;
    return SendInput(4,keys,sizeof(INPUT))==4;
}

bool openLocation(const wstring& target,const wchar_t* args) {
    if (target.empty()) return false;
    SHELLEXECUTEINFOW info{sizeof(info)};
    info.fMask=SEE_MASK_FLAG_NO_UI|SEE_MASK_NOASYNC;
    info.lpFile=target.c_str();
    info.lpParameters=args;
    info.nShow=SW_SHOWNORMAL;
    return ShellExecuteExW(&info)!=FALSE;
}

bool toggleWindow(const Target& t,bool minimize) {
    if (!t.live()) return false;
    if (minimize && !IsIconic(t.hwnd)) return ShowWindowAsync(t.hwnd,SW_MINIMIZE)!=FALSE;
    if (IsIconic(t.hwnd)) ShowWindowAsync(t.hwnd,SW_RESTORE);
    if (SetForegroundWindow(t.hwnd)) return true;
    FLASHWINFO attention{sizeof(attention),t.hwnd,FLASHW_TRAY,2,0};
    FlashWindowEx(&attention);
    return false;
}

bool launchTarget(const Target& t,bool preferOpen) {
    if (t.hwnd) return toggleWindow(t,false);
    if (preferOpen) {
        Model inventory;
        inventory.refreshWindows(GetForegroundWindow());
        if (!inventory.active.title.empty() && sameApp(inventory.active,t)) return toggleWindow(inventory.active,true);
        for (auto& win:inventory.running) if (sameApp(win,t)) return toggleWindow(win,false);
    }
    return openLocation(t.path);
}

static void entry(vector<MenuNode>& menu,int id,const wstring& title,bool enabled=true,const wstring& icon={}) {
    MenuNode node;
    node.id=id; node.text=title; node.enabled=enabled; node.icon=icon;
    menu.push_back(std::move(node));
}
static void line(vector<MenuNode>& menu) {
    if (menu.empty() || menu.back().separator) return;
    MenuNode node; node.separator=true; menu.push_back(node);
}
static void shellEntries(vector<MenuNode>& m,const Model& model) {
    line(m);
    entry(m,K_SEARCH,label(K_SEARCH),true,glyph(K_SEARCH));
    if (model.hotkey) m.back().hint=L"Ctrl+Alt+Space";
    entry(m,K_SETTINGS,label(K_SETTINGS),true,glyph(K_SETTINGS));
    const int shown=model.flow.hidden?K_REVEAL:K_HIDE;
    entry(m,shown,label(shown),true,glyph(K_HIDE));
    entry(m,MenuUpdate,model.update.empty()?L"Check for updates":L"Restart to update to "+model.update,true,L"\uE777");
    entry(m,K_QUIT,label(K_QUIT),true,glyph(K_QUIT));
}
static void windowEntries(vector<MenuNode>& m,const Target& t) {
    entry(m,MenuMinimize,L"Minimize",!IsIconic(t.hwnd),L"\uE921");
    entry(m,MenuMaximize,IsZoomed(t.hwnd)?L"Restore size":L"Maximize",true,IsZoomed(t.hwnd)?L"\uE923":L"\uE922");
    entry(m,MenuClose,L"Close window",true,L"\uE8BB");
}

// Right-clicking Start gives the focused app's own menu bar a home.
vector<MenuNode> startMenu(const Model& model,const AppMenu& app) {
    vector<MenuNode> m;
    if (model.active.live()) {
        entry(m,0,model.active.title,false);
        for (const auto& item:app.items) m.push_back(item);
        if (app.items.empty()) entry(m,0,L"This app has no menu bar",false);
        line(m);
        windowEntries(m,model.active);
    }
    line(m);
    entry(m,MenuLinks,L"Windows quick links",true,L"\uE8A7");
    entry(m,0,L"Start icon",true,L"\uE790");
    for (int i=0;i<=tb_range(K_START_ICON,1);++i) {
        entry(m.back().children,MenuIcon+i,startIconName(i));
        m.back().children.back().checked=model.prefs[K_START_ICON]==i;
    }
    shellEntries(m,model);
    return m;
}

// Built once from the clicked snapshot. The HWND and PID are checked again
// before any operation.
vector<MenuNode> contextMenu(const Model& model,int id) {
    vector<MenuNode> m;
    if (const Target* found=model.target(id)) {
        const Target& t=*found;
        const auto file=lower(fs::path(t.exe).filename().wstring());
        if (t.source!=Source::Recent) {
            const bool pinned=model.isPinned(t);
            entry(m,MenuPin,pinned?L"Unpin from 12Bar":L"Pin to 12Bar",!t.path.empty(),pinned?L"\uE77A":L"\uE718");
            line(m);
        }
        entry(m,MenuShow,!t.hwnd?L"Open":IsIconic(t.hwnd)?L"Restore":L"Switch to",true,L"\uE8A7");
        if (file==L"msedge.exe" || file==L"chrome.exe" || file==L"firefox.exe" || file==L"code.exe" || file==L"explorer.exe")
            entry(m,MenuNew,L"New window",true,L"\uE78B");
        if (!t.path.empty() && !isShellPath(t.path)) entry(m,MenuFolder,L"Open file location",true,L"\uE838");
        if (id==K_ANCHOR) entry(m,K_WINDOWS,L"All windows",true,glyph(K_WINDOWS));
        if (t.hwnd) { line(m); windowEntries(m,t); }
    } else if (id==K_SOUND || id==K_TRAY || id==K_DISPLAY || id==K_NETWORK) {
        entry(m,K_MUTE,model.sound.muted?L"Unmute":L"Mute",model.sound.level>=0,glyph(K_MUTE));
        for (int item:{K_MIXER,K_AUDIO,K_DISPLAY,K_NETSETTINGS,K_BLUETOOTH,K_TRAY}) entry(m,item,label(item),true,glyph(item));
    } else if (id==K_MEDIA || id==K_PLAY) {
        entry(m,K_PLAY,model.describe(K_PLAY),true,glyph(K_PLAY));
        if (model.media.ours && !model.finding) entry(m,MenuStop,L"Stop",true,L"\uE71A");
        if (!model.prefs.stations.empty()) entry(m,K_OPEN_VIDEO,label(K_OPEN_VIDEO),true,glyph(K_OPEN_VIDEO));
        entry(m,K_SIGNIN,model.describe(K_SIGNIN),true,glyph(K_SIGNIN));
        entry(m,K_MIXER,label(K_MIXER),true,glyph(K_MIXER));
    } else if (id>=K_STATION && id<K_REMOVE+100) {
        const int index=(id-K_STATION)%100;
        entry(m,K_STATION+index,L"Play",true,glyph(K_PLAY));
        entry(m,MenuBrowse,L"Open in browser",true,glyph(K_OPEN_VIDEO));
        entry(m,K_REMOVE+index,L"Remove from list",true,L"\uE74D");
    } else if (id>=K_WIFI && id<K_FOLD && static_cast<size_t>(id-K_WIFI)<model.network.networks.size()) {
        if (model.network.networks[static_cast<size_t>(id-K_WIFI)].connected) entry(m,MenuLeave,L"Disconnect",true,L"\uE8BB");
        else entry(m,id,L"Connect",true,glyph(K_FOLD+1));
        entry(m,K_NETSETTINGS,label(K_NETSETTINGS),true,glyph(K_NETSETTINGS));
    } else if (id==K_PROFILE) {
        entry(m,K_ACCOUNT,label(K_ACCOUNT),true,glyph(K_ACCOUNT));
        entry(m,K_OSSETTINGS,label(K_OSSETTINGS),true,glyph(K_OSSETTINGS));
    } else if (id>0 && id<K_PIN && id!=K_SEARCH && id!=K_SETTINGS && id!=K_HIDE && id!=K_QUIT && !label(id).empty()) entry(m,id,label(id),true,glyph(id));
    shellEntries(m,model);
    return m;
}
