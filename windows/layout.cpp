#include "bench.hpp"
#include "shell.hpp"
#include "stream.hpp"
#include "update.hpp"
#include "ask.hpp"

static void registerWindow(const wchar_t* name) {
    WNDCLASSEXW cls{sizeof(cls)};
    cls.hInstance=GetModuleHandleW(nullptr);
    cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    cls.hIcon=LoadIconW(cls.hInstance,MAKEINTRESOURCEW(1));
    cls.hIconSm=cls.hIcon;
    cls.lpszClassName=name;
    cls.lpfnWndProc=shellProc;
    require(RegisterClassExW(&cls)!=0,"register shell window");
}
static BOOL CALLBACK collectDisplay(HMONITOR monitor,HDC,LPRECT,LPARAM results) {
    auto& list=*reinterpret_cast<vector<MONITORINFO>*>(results);
    MONITORINFO info{sizeof(info)};
    if (GetMonitorInfoW(monitor,&info)) {
        if (info.dwFlags & MONITORINFOF_PRIMARY) list.insert(list.begin(),info);
        else list.push_back(info);
    }
    return TRUE;
}

void DesktopBar::create() {
    INITCOMMONCONTROLSEX controls{sizeof(controls),ICC_STANDARD_CLASSES|ICC_WIN95_CLASSES};
    InitCommonControlsEx(&controls);
    config=configPath();
    if (smoke) {
        if (!bench) log.open("smoke.txt");
        model.prefs.defaults();
        model.prefs.set(K_IDLE_SEARCH,0);  // the checks expect a centered icon whatever has focus
    } else model.prefs.read(config);
    model.resolveStyle();
    model.user=userName(); model.initials=nameInitials(model.user);
    model.updateClock();
    model.refreshWindows(GetForegroundWindow());
    model.sound=endpoint();
    model.link=currentLink(networkOnline());
    registerWindow(mainClass);
    registerWindow(profileClass);
    registerWindow(settingsClass);
    HINSTANCE instance=GetModuleHandleW(nullptr);
    bar.handle=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_LAYERED|WS_EX_TOPMOST|WS_EX_NOACTIVATE,mainClass,appTitle,WS_POPUP,
        0,0,1,1,nullptr,nullptr,instance,this);
    require(bar.handle!=nullptr,"create desktop bar");
    fly.handle=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_TOPMOST|WS_EX_LAYERED,profileClass,L"12Bar menu",WS_POPUP|WS_CLIPCHILDREN,
        0,0,1,1,bar.handle,nullptr,instance,this);
    require(fly.handle!=nullptr,"create popup");
    SetLayeredWindowAttributes(fly.handle,0,255,LWA_ALPHA);
    settings.handle=CreateWindowExW(WS_EX_APPWINDOW,settingsClass,L"12Bar settings",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,
        CW_USEDEFAULT,CW_USEDEFAULT,settingsWidth,settingsHeight,nullptr,nullptr,instance,this);
    require(settings.handle!=nullptr,"create settings");
    edit=CreateWindowExW(0,L"EDIT",nullptr,WS_CHILD|ES_LEFT|ES_AUTOHSCROLL|WS_TABSTOP,0,0,1,1,fly.handle,nullptr,instance,nullptr);
    require(edit!=nullptr,"create search input");
    SendMessageW(edit,EM_SETLIMITTEXT,256,0);
    SendMessageW(edit,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(L"Search apps, windows and files"));
    SetWindowSubclass(edit,editProc,1,reinterpret_cast<DWORD_PTR>(this));
    tip=CreateWindowExW(WS_EX_TOPMOST|WS_EX_NOACTIVATE|WS_EX_TRANSPARENT,TOOLTIPS_CLASSW,nullptr,
        WS_POPUP|TTS_NOPREFIX|TTS_ALWAYSTIP,0,0,0,0,bar.handle,nullptr,instance,nullptr);
    if (tip) {
        TOOLINFOW tool{sizeof(tool)};
        tool.uFlags=TTF_TRACK|TTF_ABSOLUTE;
        tool.hwnd=bar.handle; tool.uId=1; tool.lpszText=const_cast<wchar_t*>(L"12Bar");
        SendMessageW(tip,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tool));
        SendMessageW(tip,TTM_SETMAXTIPWIDTH,0,360);
    }
    if (!smoke) {
        model.prefs.set(K_AUTOSTART,startsWithWindows());
        applyTaskbar();
        taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");
        trayIcon();
        applyTray();
        model.hotkey=RegisterHotKey(bar.handle,1,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,VK_SPACE)!=FALSE;
        foregroundHook=SetWinEventHook(EVENT_SYSTEM_FOREGROUND,EVENT_SYSTEM_FOREGROUND,nullptr,foregroundChanged,
            0,0,WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS);
    }
    pacer.start(bar.handle,wmFrame);
    startIcons(bar.handle);
    ready=true;
    geometry();
    recompute();
    startServices(bar.handle);
    startDevices(bar.handle);
    if (!smoke) model.account=signedIn();
    if (!smoke) startUpdates(bar.handle,model.prefs[K_UPDATES]!=0);
    if (bench) {
        // The person's own clicks go to whatever is under the test bar.
        SetWindowLongPtrW(bar.handle,GWL_EXSTYLE,GetWindowLongPtrW(bar.handle,GWL_EXSTYLE)|WS_EX_TRANSPARENT);
        bench->begin();
    }
    lastTick=ticks();
    nextRefresh=lastTick+1350;
    pulse();
}

void DesktopBar::dispose() {
    if (closing) return;
    closing=true; ready=false;
    if (foregroundHook) UnhookWinEvent(foregroundHook);
    if (model.hotkey) UnregisterHotKey(bar.handle,1);
    releasePopup();
    pacer.stop();  // before the window it posts to
    if (bar.handle) KillTimer(bar.handle,heartbeat);
    if (trayAdded) Shell_NotifyIconW(NIM_DELETE,&icon);
    stopTray();
    if (reserved) reserve(false,0);
    if (!smoke) restoreTaskbar();
    closeSignIn();
    if (fly.handle) DestroyWindow(fly.handle);
    if (settings.handle) DestroyWindow(settings.handle);
    if (bar.handle) DestroyWindow(bar.handle);
    if (editFont) DeleteObject(editFont);
    if (editBrush) DeleteObject(editBrush);
    stopIcons();
    stopBackdrop();
    stopAppMenu();
    stopTitles();
    stopUpdates();
    stopServices();
    stopDetails();
    stopAsk();
    closeStream();
}

void DesktopBar::trayIcon() {
    icon={sizeof(icon)};
    icon.hWnd=bar.handle; icon.uID=1;
    icon.uFlags=NIF_ICON|NIF_MESSAGE|NIF_TIP;
    icon.uCallbackMessage=wmTray;
    icon.hIcon=LoadIconW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(1));
    wcscpy_s(icon.szTip,L"12Bar Blood");
    trayAdded=Shell_NotifyIconW(NIM_ADD,&icon)!=FALSE;
}

void DesktopBar::reserve(bool enable,int height) {
    APPBARDATA data{sizeof(data)};
    data.hWnd=bar.handle;
    if (!enable) {
        if (reserved) {
            reserved=false;
            SHAppBarMessage(ABM_REMOVE,&data);
        }
        return;
    }
    if (!reserved) {
        data.uCallbackMessage=wmBar;
        reserved=SHAppBarMessage(ABM_NEW,&data)!=0;
    }
    if (!reserved) { model.prefs.set(K_RESERVE,0); notice(L"Could not reserve the top edge"); return; }
    const TaskbarCall direct;
    data.uEdge=ABE_TOP;
    data.rc=area;
    data.rc.bottom=data.rc.top+height;
    SHAppBarMessage(ABM_QUERYPOS,&data);
    data.rc.bottom=data.rc.top+height;
    SHAppBarMessage(ABM_SETPOS,&data);
    area.top=data.rc.top;
}

void DesktopBar::geometry() {
    if (inReflow || !ready) return;
    inReflow=true;
    const bool wants=model.prefs[K_RESERVE] && !model.flow.hidden && !model.prefs[K_AUTO_HIDE] && !smoke;
    if (reserved && !wants) reserve(false,0);
    monitors.clear();
    EnumDisplayMonitors(nullptr,nullptr,collectDisplay,reinterpret_cast<LPARAM>(&monitors));
    require(!monitors.empty(),"monitor enumeration");
    model.displays=static_cast<int>(monitors.size());
    if (model.prefs[K_MONITOR]>=model.displays) model.prefs.set(K_MONITOR,0);
    const auto& info=monitors[model.prefs[K_MONITOR]];
    area=info.rcWork;
    screen=info.rcMonitor;
    HMONITOR monitor=MonitorFromRect(&info.rcMonitor,MONITOR_DEFAULTTOPRIMARY);
    pacer.follow(monitor,false);
    UINT dx=96,dy=96;
    GetDpiForMonitor(monitor,MDT_EFFECTIVE_DPI,&dx,&dy);
    double dpi=static_cast<double>(dx)/96.0;
    const int screenWidth=area.right-area.left;
    scale=std::min(dpi*model.prefs[K_SCALE]/100.0,screenWidth/240.);
    if (wants) {
        area.top=info.rcMonitor.top;
        reserve(true,barHeight()+px(model.prefs[K_OFFSET_Y],scale));
    }
    area.top+=px(model.prefs[K_OFFSET_Y],scale);
    panelScale=std::min({scale,screenWidth/240.,(area.bottom-area.top-barHeight())/370.});
    panelScale=std::max(.40,panelScale);
    if (!showSettings) settingsScale=std::min({dpi,screenWidth/460.,(area.bottom-area.top)/770.});
    BOOL dark=model.dark;
    DwmSetWindowAttribute(fly.handle,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof(dark));
    DwmSetWindowAttribute(settings.handle,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof(dark));
    DWM_SYSTEMBACKDROP_TYPE backdrop=model.prefs[K_MATERIAL]?DWMSBT_MAINWINDOW:DWMSBT_NONE;
    model.framed=SUCCEEDED(DwmSetWindowAttribute(settings.handle,DWMWA_SYSTEMBACKDROP_TYPE,&backdrop,sizeof(backdrop))) && model.prefs[K_MATERIAL];
    const int glass=model.framed?-1:0;
    MARGINS margins{glass,glass,glass,glass};
    DwmExtendFrameIntoClientArea(settings.handle,&margins);
    loadBackdrop();
    if (editBrush) DeleteObject(editBrush);
    editBrush=CreateSolidBrush(dark?RGB(17,25,39):RGB(255,255,255));
    inReflow=false;
}

void DesktopBar::draw(NativeWindow& w,const RECT* part) {
    if (!ready || !w.scene.count) return;
    const bool main=&w==&bar;
    const bool prefs=&w==&settings;
    const int kind=main?0:prefs?K_SETTINGS:model.flow.panel;
    int width=area.right-area.left,height=barHeight();
    double zoom=scale;
    if (!main) {
        RECT client{};
        GetClientRect(w.handle,&client);
        width=client.right; height=client.bottom;
        zoom=prefs?settingsScale:panelScale;
    }
    if (width<2 || height<2) return;
    w.surface.begin(width,height,zoom,part);
    if (main) stale={};
    const auto flow=model.flow;
    if (prefs) model.flow=preferences;
    model.hover=w.hover;
    model.pressed=w.pressed;
    model.focus=w.key;
    micaFor(w);
    paint(w.surface,w.scene,model,kind);
    model.flow=flow;
    if (main) {
        if (!w.surface.present(w.handle,area.left,area.top)) {
            throw std::runtime_error("Windows rejected the transparent 12Bar surface");
        }
    } else InvalidateRect(w.handle,nullptr,FALSE);
    if (bench) bench->drew(main,w.surface.painted());
}

// The next frame may paint a rail that is already up, so opening a panel does
// not put both windows into one refresh.
void DesktopBar::recompute(bool nextFrame) {
    if (!ready) return;
    auto v=model.view(dip(area.right-area.left,scale),dip(area.bottom-area.top,scale),measureTitle(model));
    const Scene before=bar.scene;
    bar.scene.layout(v);
    if (const bool slot=bar.scene.find(K_DISPLAY)!=nullptr; slot!=model.displaySlot) {
        model.displaySlot=slot;
        model.arrangeTray();
        v=model.view(v.width,v.height,measureTitle(model));
        bar.scene.layout(v);
    }
    placeIcons();
    if (model.flow.hidden || fullscreen || !bar.scene.count) { show(false); return; }
    startGrowth(before,!barShown);
    show(true);
    if (nextFrame && IsWindowVisible(bar.handle)) {
        stale={0,0,bar.surface.pixelWidth(),bar.surface.pixelHeight()};
        pacer.run();
        return;
    }
    draw(bar);
    if (!IsWindowVisible(bar.handle)) {
        SetWindowPos(bar.handle,HWND_TOPMOST,area.left,area.top,0,0,SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW);
    }
}

// Rails glide from where they are painted now, so a change part way through a
// movement carries on from there.
void DesktopBar::startGrowth(const Scene& before,bool instant) {
    auto& now=bar.scene;
    now.moving=false; growAt=0;
    if (instant || !before.count || !animated()) return;
    D2D1_RECT_F box{1e6f,0,-1e6f,0};
    for (size_t i=0;i<now.count;++i) {
        const auto& e=now.tiles[i];
        const D2D1_RECT_F end{static_cast<float>(e.x),static_cast<float>(e.y),static_cast<float>(e.x+e.w),static_cast<float>(e.y+e.h)};
        growFrom[i]=end;
        for (size_t j=0;j<before.count;++j) {
            const auto& old=before.tiles[j];
            // Rails share one id and are told apart by what they hold.
            if (old.id!=e.id || ((e.id==K_BACK || e.id==K_DIVIDER) && old.arg!=e.arg)) continue;
            if (e.id==K_DIVIDER && std::abs(old.x-e.x)>200) continue;
            growFrom[i]=before.moving?before.shown[j]:D2D1_RECT_F{static_cast<float>(old.x),static_cast<float>(old.y),
                static_cast<float>(old.x+old.w),static_cast<float>(old.y+old.h)};
            break;
        }
        // The search field unfolds from its icon.
        if (e.id==K_EDIT || e.id==K_DISMISS) if (!before.find(e.id)) if (const auto* old=before.find(K_SEARCH))
            growFrom[i]={static_cast<float>(old->x),end.top,static_cast<float>(old->x+old->w),end.bottom};
        const auto& from=growFrom[i];
        if (std::abs(from.left-end.left)+std::abs(from.right-end.right)+std::abs(from.bottom-end.bottom)<.5f) continue;
        box.left=std::min({box.left,from.left,end.left});
        box.right=std::max({box.right,from.right,end.right});
    }
    if (box.right<box.left) return;
    now.shown=growFrom;
    now.moving=true;
    growArea={px(box.left-3,scale),0,px(box.right+3,scale),barHeight()};
    growAt=clockMs();
    pacer.run();
}

void DesktopBar::show(bool visible) {
    const bool seen=IsWindowVisible(bar.handle)!=FALSE;
    if (barShown==visible && (seen==visible || slideAt)) return;
    const float at=!seen?0.f:static_cast<float>(bar.surface.opacity)/255.f;
    barShown=visible;
    if (animated()) {
        slideFrom=at; slideAt=clockMs();
        if (visible) { bar.surface.opacity=static_cast<BYTE>(std::lround(255*at)); bar.surface.lift=0; }
        pacer.run();
    } else {
        bar.surface.opacity=255; bar.surface.lift=0;
        if (!visible) ShowWindow(bar.handle,SW_HIDE);
    }
}

void DesktopBar::applyTaskbar() {
    if (smoke) return;
    // Hiding 12Bar by hand also returns the taskbar, or its tray icon would
    // be out of reach.
    if (model.prefs[K_TASKBAR] && !manualHide) {
        if (!hideTaskbar()) notice(L"Windows did not let 12Bar hide the taskbar.");
    } else restoreTaskbar();
}

void DesktopBar::loadBackdrop() {
    if (!model.prefs[K_MATERIAL] || (micaKnown && EqualRect(&micaScreen,&screen) && micaDark==model.dark)) return;
    micaKnown=true; micaScreen=screen; micaDark=model.dark;
    requestBackdrop(bar.handle,screen,model.dark);
}
void DesktopBar::micaFor(const NativeWindow& w) {
    POINT origin{area.left,area.top};
    if (&w!=&bar) { RECT rc{}; GetWindowRect(w.handle,&rc); origin={rc.left,rc.top}; }
    const double unit=w.surface.scale;
    auto at=[unit](LONG a,LONG b){ return static_cast<float>((a-b)/unit); };
    model.mica={at(screen.left,origin.x),at(screen.top,origin.y),at(screen.right,origin.x),at(screen.bottom,origin.y)};
}

void DesktopBar::positionEdit() {
    // It sits behind the painted field, just outside this window, so input
    // methods still open beside the text.
    // The media panel's field is the control itself, inside its painted frame.
    const bool link=model.flow.panel==K_MEDIA || model.flow.panel==K_ANCHOR;
    const double unit=link?panelScale:scale;
    const auto* field=link?fly.scene.find(K_EDIT):model.flow.panel==K_SEARCH?bar.scene.find(K_EDIT):nullptr;
    if (!field) { if (editVisible) ShowWindow(edit,SW_HIDE); editVisible=false; return; }
    int fontHeight=px(link?14.f:searchSize,unit);
    if (editSize!=fontHeight) {
        HFONT font=CreateFontW(-fontHeight,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
            CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        SendMessageW(edit,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
        if (editFont) DeleteObject(editFont);
        editFont=font;
        editSize=fontHeight;
    }
    if (link) SetWindowPos(edit,HWND_TOP,px(field->x+12,unit),px(field->y+field->h/2-10,unit),px(field->w-24,unit),px(21,unit),SWP_NOACTIVATE|SWP_SHOWWINDOW);
    else SetWindowPos(edit,HWND_TOP,area.left+px(field->x+searchInset,scale)-flyAt.left,
        std::min<int>(area.top+px(field->y+field->h/2-12,scale)-flyAt.top,-px(24,scale)),std::max(1,px(field->w-2*searchInset,scale)),px(24,scale),SWP_NOACTIVATE|SWP_SHOWWINDOW);
    editVisible=true;
}

void DesktopBar::layoutFlyout(bool activate) {
    if (model.flow.panel==0 || model.flow.hidden || fullscreen) { ShowWindow(fly.handle,SW_HIDE); return; }
    const bool searching=model.flow.panel==K_SEARCH, tucked=model.flow.panel==K_TRAY;
    int top=area.top+(searching?px(model.prefs[K_HEIGHT]+13,scale):barHeight()-px(1,scale));
    const bool opening=!IsWindowVisible(fly.handle);
    flyTop=top;
    int width=dip(area.right-area.left,panelScale);
    int budget=dip(area.bottom-top,panelScale);
    int anchor=popupAnchor;
    const auto* target=bar.scene.find(model.flow.panel);
    if (model.flow.panel==K_WINDOWS || model.flow.panel==K_PINS) target=bar.scene.find(K_ANCHOR);
    if (target) anchor=px(target->x+target->w/2,scale);
    if (const auto* close=searching?bar.scene.find(K_DISMISS):nullptr; close && target) anchor=px((target->x+close->x+close->w)/2,scale);
    if (tucked) model.flow.page=railIcons();
    fly.scene.popup(model.flow,width,budget,dip(anchor,panelScale),panelTotal(model));
    if (!fly.scene.count) {
        tb_event(&model.flow,1,K_DISMISS,0);
        ShowWindow(fly.handle,SW_HIDE);
        if (searching) recompute(true);
        return;
    }
    const auto& frame=fly.scene.tiles[0];
    int w=px(frame.w,panelScale),h=px(frame.h,panelScale);
    // Typing usually leaves the panel where it is. Moving and clipping a window
    // are round trips to the window manager, so only do what changed.
    const int left=area.left+px(frame.arg,panelScale);
    const RECT place{left,top,left+w,top+h};
    const int diameter=px(28,panelScale);
    const bool resized=place.right-place.left!=flyAt.right-flyAt.left || place.bottom-place.top!=flyAt.bottom-flyAt.top || diameter!=flyShape;
    if (activate || !EqualRect(&place,&flyAt) || !IsWindowVisible(fly.handle)) {
        SetWindowPos(fly.handle,HWND_TOPMOST,left,top,w,h,
            SWP_NOACTIVATE|SWP_NOREDRAW|SWP_NOCOPYBITS|(!activate && IsWindowVisible(fly.handle)?SWP_NOZORDER:0u));
        flyAt=place;
    }
    if (resized) {
        HRGN clip=CreateRoundRectRgn(0,0,w+1,h+1,diameter,diameter);
        if (clip && !SetWindowRgn(fly.handle,clip,FALSE)) DeleteObject(clip);
        flyShape=diameter;
    }
    if (fly.key && !fly.scene.find(fly.key)) fly.key=0;
    if (model.flow.panel==K_SEARCH && !fly.key) fly.key=fly.scene.next(0,1);
    draw(fly);
    positionEdit();
    placeIcons();
    SetWindowTextW(fly.handle,label(model.flow.panel).c_str());
    if (opening && animated()) {
        fadeAt=clockMs();
        SetLayeredWindowAttributes(fly.handle,0,0,LWA_ALPHA);
        pacer.run();
    }
    if (opening) ShowWindow(fly.handle,SW_SHOWNOACTIVATE);
    RedrawWindow(fly.handle,nullptr,nullptr,RDW_INVALIDATE|RDW_UPDATENOW|RDW_ALLCHILDREN);
    if (activate && !smoke) {
        SetForegroundWindow(fly.handle);
        SetFocus(editVisible?edit:fly.handle);
    }
}

void DesktopBar::layoutSettings() {
    if (!showSettings || IsIconic(settings.handle)) return;
    RECT rc{}; GetClientRect(settings.handle,&rc);
    int w=dip(rc.right,settingsScale), h=dip(rc.bottom,settingsScale);
    settings.scene.popup(preferences,w,h,0,0);
    draw(settings);
}

void DesktopBar::openSettings() {
    if (!showSettings) {
        preferences.panel=K_SETTINGS;
        RECT box{0,0,px(settingsWidth,settingsScale),px(settingsHeight,settingsScale)};
        AdjustWindowRectExForDpi(&box,WS_OVERLAPPEDWINDOW,FALSE,WS_EX_APPWINDOW,static_cast<UINT>(px(96,settingsScale)));
        int w=std::min<int>(box.right-box.left,area.right-area.left);
        int h=std::min<int>(box.bottom-box.top,area.bottom-area.top);
        SetWindowPos(settings.handle,HWND_NOTOPMOST,area.left+(area.right-area.left-w)/2,area.top+(area.bottom-area.top-h)/2,w,h,SWP_NOACTIVATE);
        showSettings=true;
    }
    layoutSettings();
    ShowWindow(settings.handle,smoke?SW_SHOWNOACTIVATE:IsIconic(settings.handle)?SW_RESTORE:SW_SHOW);
    if (!smoke) SetForegroundWindow(settings.handle);
}

void DesktopBar::syncPanel(bool activate) {
    if (oldPanel!=model.flow.panel) {
        fly.key=fly.pressed=fly.hover=0;
        hint(0);
        model.query.clear();
        model.selFrom=model.selTo=0; model.caretOn=true; caretAt=ticks();
        changingText=true;
        SetWindowTextW(edit,L"");
        changingText=false;
        const bool link=model.flow.panel==K_MEDIA;
        const bool talk=model.flow.panel==K_ANCHOR;
        SendMessageW(edit,EM_SETLIMITTEXT,talk?askLimit:link?1100:256,0);
        const auto cue=talk?(model.chat.app.empty()?L"Ask anything":L"Ask about "+model.chat.app):wstring(link?L"Paste a link to add":L"Search apps, windows and files");
        SendMessageW(edit,EM_SETCUEBANNER,TRUE,reinterpret_cast<LPARAM>(cue.c_str()));
        model.linkNote.clear();
        model.listed=0;
        watchDetails(bar.handle,model.flow.panel==K_SOUND || model.flow.panel==K_NETWORK?model.flow.panel:0);
        oldPanel=model.flow.panel;
        model.search();
    }
    if (!model.flow.panel) {
        fly.scene.count=0;
        ShowWindow(fly.handle,SW_HIDE);
    }
    recompute(true);  // first, because panels line up with the rail
    if (model.flow.panel) layoutFlyout(activate);
}

void DesktopBar::save() {
    if (!smoke && !model.prefs.write(config)) notice(L"Could not save preferences");
}
