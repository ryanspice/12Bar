#include "bench.hpp"
#include "shell.hpp"
#include "stream.hpp"
#include "update.hpp"
#include "ask.hpp"
#include "version.hpp"
#include <thread>

static HWND subscriber{};
void CALLBACK foregroundChanged(HWINEVENTHOOK,DWORD,HWND hwnd,LONG,LONG,DWORD,DWORD) {
    if (subscriber && hwnd) PostMessageW(subscriber,wmForeground,0,0);
}

static bool idleFor(DWORD ms) {
    LASTINPUTINFO input{sizeof(input),0};
    return GetLastInputInfo(&input) && GetTickCount()-input.dwTime>=ms;
}
static bool due(DWORD now,DWORD when) { return static_cast<LONG>(now-when)>=0; }

// Listing windows asks other processes who they are, so a worker does it and
// answers with wmWindows.
void DesktopBar::refresh() {
    if (inMenu || drag || (smoke && !bench) || !ready || bar.pressed || fly.pressed || model.held) return;
    requestWindows();
}

void DesktopBar::windowsListed(vector<Target> apps) {
    if (inMenu || drag || bar.pressed || fly.pressed || model.held) return;
    HWND current=GetForegroundWindow();
    const auto& monitor=monitors[model.prefs[K_MONITOR]].rcMonitor;
    RECT rc{};
    bool full=current && current!=GetDesktopWindow() && current!=GetShellWindow() && current!=bar.handle &&
        current!=fly.handle && current!=settings.handle && !IsZoomed(current) && !IsIconic(current) &&
        GetWindowRect(current,&rc) && rc.left<=monitor.left && rc.right>=monitor.right &&
        rc.top<=monitor.top && rc.bottom>=monitor.bottom &&
        (GetWindowLongPtrW(current,GWL_STYLE)&WS_CAPTION)==0;
    if (full) {
        wchar_t cls[96]{};
        GetClassNameW(current,cls,96);
        if (!wcscmp(cls,L"WorkerW") || !wcscmp(cls,L"Progman")) full=false;
    }
    const bool change=fullscreen!=full;
    fullscreen=full;
    const auto updated=model.applyWindows(std::move(apps),current);
    recheckIcons(model);
    if (fullscreen && change) {
        tb_event(&model.flow,1,K_DISMISS,0);
        syncPanel(false);
    } else if (updated!=Model::Same || change) {
        if (model.flow.panel==K_WINDOWS || model.flow.panel==K_SEARCH) {
            model.search();
            layoutFlyout(false);
        }
        if (updated==Model::Windows || change || model.preview>=0) recompute();
    }
}

void DesktopBar::hint(int id) {
    if (!tip) return;
    TOOLINFOW tool{sizeof(tool)};
    tool.hwnd=bar.handle;
    tool.uId=1;
    tool.uFlags=TTF_TRACK|TTF_ABSOLUTE;
    if (!id) {
        SendMessageW(tip,TTM_TRACKACTIVATE,FALSE,reinterpret_cast<LPARAM>(&tool));
        tooltip.clear();
        return;
    }
    if (model.flow.panel || smoke || drag || inMenu || !tooltip.empty()) return;
    auto tile=bar.scene.find(id);
    if (!tile) return;
    tooltip=model.describe(id);
    if (tooltip.empty()) return;
    tool.lpszText=tooltip.data();
    SendMessageW(tip,TTM_UPDATETIPTEXTW,0,reinterpret_cast<LPARAM>(&tool));
    int left=area.left+px(tile->x,scale);
    SendMessageW(tip,TTM_TRACKPOSITION,0,MAKELPARAM(left,area.top+barHeight()-px(2,scale)));
    SendMessageW(tip,TTM_TRACKACTIVATE,TRUE,reinterpret_cast<LPARAM>(&tool));
}

void DesktopBar::hoverChanged(NativeWindow& window,int id) {
    if (window.hover==id) return;
    const int old=std::exchange(window.hover,id);
    if (&window!=&bar) { draw(window); return; }
    hint(0);
    if (const auto* item=model.railIcon(id)) { POINT at{}; GetCursorPos(&at); useIcon(item->token,TrayClick::Hover,at); }
    const int preview=id>=K_APP && id<K_RESULT?id-K_APP:-1;
    if (preview!=std::exchange(model.preview,preview)) touch(K_TITLE);
    model.phase=model.reduced || !id?1.f:0.f;
    animatedAt=clockMs();
    touch(old); touch(id);
    if (id) pulse();
    pacer.run();
}

// Everything a tile paints stays within two units of its bounds.
void DesktopBar::touch(int id) {
    const auto* e=bar.scene.find(id);
    if (!e) return;
    const RECT box{px(e->x-2,scale),0,px(e->x+e->w+2,scale),barHeight()};
    UnionRect(&stale,&stale,&box);
}

// The line under the center icon fills while the pointer rests there.
bool DesktopBar::dwelling() const {
    return !model.reduced && !model.flow.panel && !model.flow.hidden && !fullscreen && !inMenu && !drag && !bar.pressed &&
        bar.hover==K_ANCHOR && model.flow.hover==K_ANCHOR && model.flow.elapsed>=0 && model.flow.elapsed<1000;
}

void DesktopBar::applyDrag() {
    if (!dragTo) return;
    const int x=*std::exchange(dragTo,std::nullopt);
    if (drag) slide(settings.pressed==drag?settings:fly,drag,x);
}

// One display refresh. Runs only while something on the bar is moving.
void DesktopBar::frame() {
    applyDrag();
    if (model.phase<1.f) {
        model.phase=std::min(1.f,static_cast<float>((clockMs()-animatedAt)/145.));
        touch(bar.hover);
    }
    if (bar.hover==K_ANCHOR && !model.reduced && !inMenu) {
        point(ticks());
        if (dwelling()) touch(K_ANCHOR);
    }
    const double now=clockMs();
    auto ease=[now](double from,double ms) { const auto left=1.f-std::clamp(static_cast<float>((now-from)/ms),0.f,1.f); return 1.f-left*left*left; };
    if (growAt) {
        const float t=ease(growAt,260);
        bar.scene.mix(t);
        UnionRect(&stale,&stale,&growArea);
        if (t>=1.f) { growAt=0; bar.scene.moving=false; }
    }
    if (slideAt) {
        const float t=ease(slideAt,barShown?220:150), at=slideFrom+((barShown?1.f:0.f)-slideFrom)*t;
        bar.surface.opacity=static_cast<BYTE>(std::lround(255*at));
        bar.surface.lift=static_cast<int>(std::lround((1.f-at)*static_cast<float>(barHeight())*.6f));
        if (t>=1.f) { slideAt=0; if (!barShown) ShowWindow(bar.handle,SW_HIDE); }
        if (barShown) stale={0,0,area.right-area.left,barHeight()};
        else bar.surface.present(bar.handle,area.left,area.top);
    }
    if (fadeAt) {
        const float t=ease(fadeAt,180);
        RECT rc{}; GetWindowRect(fly.handle,&rc);
        SetLayeredWindowAttributes(fly.handle,0,static_cast<BYTE>(std::lround(255*t)),LWA_ALPHA);
        SetWindowPos(fly.handle,nullptr,rc.left,flyTop-static_cast<int>(std::lround((1.f-t)*px(12,panelScale))),0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
        if (t>=1.f || !model.flow.panel) fadeAt=0;
    }
    if (thinking() && now-thoughtAt>=33) { thoughtAt=now; flyLate=true; }
    if (std::exchange(flyLate,false) && model.flow.panel) draw(fly);
    if (!IsRectEmpty(&stale)) { const RECT box=stale; draw(bar,&box); }
    if (!moving() && !dwelling() && !thinking()) pacer.rest();
}

// Nothing needs the quick heartbeat unless the pointer or a panel is involved.
void DesktopBar::pulse() {
    const bool lively=bar.hover || model.held || model.flow.hover || model.flow.panel || (model.prefs[K_AUTO_HIDE] && !manualHide);
    const UINT want=smoke && !bench?160:lively && !fullscreen?75:500;
    if (beat!=want && SetTimer(bar.handle,heartbeat,want,nullptr)) beat=want;
}
void DesktopBar::motion(NativeWindow& window,POINT p) {
    if (drag && GetCapture()==window.handle) { dragTo=p.x; pacer.run(); return; }
    if (grabbed && window.pressed>=K_ICON) { dragIcon(window,p); return; }
    if (&window==&bar && window.pressed==K_EDIT) { placeCaret(p.x,true); return; }
    if (!window.tracking) {
        TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,window.handle,0};
        TrackMouseEvent(&track);
        window.tracking=true;
    }
    hoverChanged(window,window.pick(p));
}
void DesktopBar::leave(NativeWindow& window) {
    window.tracking=false;
    if (!drag) hoverChanged(window,0);
}

void DesktopBar::tick() {
    if (smoke && !bench) { smokeTest(); return; }
    if (!ready || inMenu) return;
    const auto now=ticks();
    // Windows reports the pointer as gone after a click releases its capture,
    // so ask where it really is before letting the title go.
    if (model.held && !bar.pressed && bar.atCursor()!=K_TITLE) {
        model.held=model.away=false;
        touch(K_TITLE); pacer.run();
        nextRefresh=now;
    }
    // Listing windows can wait for a short animation, but not indefinitely.
    if (due(now,nextRefresh) && ((!moving() && !dwelling()) || due(now,nextRefresh+1500))) {
        nextRefresh=now+1500;
        refresh();
        if (model.prefs[K_TASKBAR]) applyTaskbar();
        if ((model.dimmer && !IsWindow(model.dimmer->window)) || std::any_of(model.tray.begin(),model.tray.end(),[](const TrayIcon& t){return !IsWindow(t.window);})) trayChanged();
        if (model.updateClock()) draw(bar);
        if (!model.update.empty() && model.prefs[K_UPDATES] && !model.flow.panel && !showSettings && !fullscreen && !streamSounding() && !model.finding && idleFor(TB_AWAY_MS)) restartToUpdate();
    }
    if (model.loading && now-playAt>=3500) {
        model.loading=false;
        draw(bar);
    }
    if (model.flow.panel==K_SEARCH) {
        const UINT blink=GetCaretBlinkTime();
        const bool on=!blink || blink==INFINITE || ((now-caretAt)/blink)%2==0;
        if (on!=std::exchange(model.caretOn,on)) { touch(K_EDIT); pacer.run(); }
    }
    if (popup.hook && (popup.window?!IsWindowVisible(popup.window):due(now,popup.until))) releasePopup();
    if (!model.joining.empty() && due(now,joinAt+15000)) { model.joining.clear(); if (model.flow.panel==K_NETWORK) draw(fly); }
    point(now);
    if (thinking()) pacer.run();
    if (dwelling()) pacer.run();
    pulse();
}

void DesktopBar::point(DWORD now) {
    const int dt=static_cast<int>(std::min<DWORD>(now-lastTick,200));
    lastTick=now;
    if (smoke && !bench) return;
    if (fullscreen || drag || bar.pressed || fly.pressed) return;
    if (model.flow.hidden) {
        if (!manualHide && model.prefs[K_AUTO_HIDE]) {
            POINT pt{};
            if (GetCursorPos(&pt) && pt.x>=area.left && pt.x<area.right && pt.y>=area.top-px(model.prefs[K_OFFSET_Y],scale)
                && pt.y<area.top-px(model.prefs[K_OFFSET_Y],scale)+3) dispatch(K_REVEAL);
        }
        return;
    }
    int target=bench?bench->target:bar.atCursor();
    if (!target && model.flow.panel) {
        POINT pt{}; RECT box{};
        if (GetCursorPos(&pt) && GetWindowRect(fly.handle,&box) && PtInRect(&box,pt)) target=K_EDIT;
    }
    const auto hidden=model.flow.hidden;
    const bool change=tb_step(&model.flow,1,target,dt,model.prefs[K_AUTO_HIDE] && !showSettings && !popup.window?1:0)!=0;
    if (change) {
        if (hidden!=model.flow.hidden) geometry();
        syncPanel(false);
    }
    if (model.flow.elapsed>=550 && target>0 && target!=K_ANCHOR && target!=K_EDIT) hint(target);
}

LRESULT CALLBACK editProc(HWND wnd,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data) {
    auto host=reinterpret_cast<DesktopBar*>(data);
    if (msg==WM_KEYDOWN && host->keyboard(host->fly,wp)) return 0;
    if (msg==WM_CHAR && (wp==VK_RETURN || wp==VK_ESCAPE || wp==VK_TAB)) return 0;
    if (msg==WM_KEYDOWN && wp=='A' && (GetKeyState(VK_CONTROL)&0x8000)) {
        SendMessageW(wnd,EM_SETSEL,0,-1);
        host->caretMoved();
        return 0;
    }
    const auto result=DefSubclassProc(wnd,msg,wp,lp);
    if (msg==WM_KEYDOWN || msg==WM_CHAR || msg==WM_PASTE) host->caretMoved();
    return result;
}

LRESULT DesktopBar::message(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    bool main=hwnd==bar.handle;
    bool prefs=hwnd==settings.handle;
    NativeWindow& window=main?bar:prefs?settings:fly;
    // The bench supplies its own pointer.
    if (bench && ((msg>=WM_MOUSEFIRST && msg<=WM_MOUSELAST) || msg==WM_MOUSELEAVE)) return 0;
    if (taskbarCreated && msg==taskbarCreated && main) {
        if (wp==trayAnnounce) return 0;
        trayIcon(); reserved=false; applyTaskbar(); geometry(); recompute(); return 0;
    }
    switch (msg) {
    case WM_CLOSE:
        if (main) PostQuitMessage(0);
        else if (prefs) dispatch(K_EXIT_PANEL);
        else dispatch(K_DISMISS);
        return 0;
    case WM_QUERYENDSESSION: return TRUE;
    case WM_ENDSESSION:
        if (wp && main) PostQuitMessage(0);
        return 0;
    case WM_GETMINMAXINFO:
        if (prefs) {
            auto limits=reinterpret_cast<MINMAXINFO*>(lp);
            limits->ptMinTrackSize={px(458,settingsScale),px(700,settingsScale)};
            return 0;
        }
        break;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT info{};
        HDC dc=BeginPaint(hwnd,&info);
        if (!main && window.surface.pixelWidth()>0) window.surface.copy(dc);
        EndPaint(hwnd,&info);
        return 0;
    }
    case WM_PRINTCLIENT:
        if (window.surface.pixelWidth()>0) window.surface.copy(reinterpret_cast<HDC>(wp));
        return 0;
    case WM_CTLCOLOREDIT:
        if (reinterpret_cast<HWND>(lp)==edit) {
            auto dc=reinterpret_cast<HDC>(wp);
            SetTextColor(dc,model.dark?RGB(246,248,252):RGB(17,32,57));
            SetBkColor(dc,model.dark?RGB(17,25,39):RGB(255,255,255));
            return reinterpret_cast<LRESULT>(editBrush);
        }
        break;
    case WM_NCHITTEST:
        if (main) {
            POINT point{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            ScreenToClient(hwnd,&point);
            return window.pick(point)?HTCLIENT:HTTRANSPARENT;
        }
        break;
    case WM_MOUSEACTIVATE:
        if (main) return MA_NOACTIVATE;
        if (hwnd==fly.handle) model.flow.passive=0;
        return MA_ACTIVATE;
    case WM_ACTIVATE:
        if (hwnd==fly.handle && LOWORD(wp)==WA_INACTIVE && !inMenu && !smoke &&
            !model.flow.passive && model.flow.panel && reinterpret_cast<HWND>(lp)!=bar.handle) {
            tb_event(&model.flow,1,K_DISMISS,0);
            syncPanel(false);
        }
        break;
    case WM_SETCURSOR:
        if (LOWORD(lp)==HTCLIENT && window.atCursor()>0) {
            SetCursor(LoadCursorW(nullptr,window.atCursor()==K_EDIT?IDC_IBEAM:IDC_HAND)); return TRUE;
        }
        break;
    case WM_SIZE:
        if (prefs && wp!=SIZE_MINIMIZED) layoutSettings();
        return 0;
    case WM_DPICHANGED:
        if (prefs) {
            settingsScale=static_cast<double>(HIWORD(wp))/96.;
            RECT r=*reinterpret_cast<RECT*>(lp);
            SetWindowPos(hwnd,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOZORDER|SWP_NOACTIVATE);
            layoutSettings();
        } else if (main && !inReflow) PostMessageW(hwnd,wmRefresh,0,0);
        return 0;
    case WM_DISPLAYCHANGE:
        if (main && !monitors.empty()) pacer.follow(MonitorFromWindow(hwnd,MONITOR_DEFAULTTOPRIMARY),true);
        [[fallthrough]];
    case WM_SETTINGCHANGE: case WM_THEMECHANGED:
        if (main && msg==WM_SETTINGCHANGE && wp==SPI_SETDESKWALLPAPER) micaKnown=false;
        if (main && !inReflow && !callbackQueued) {
            callbackQueued=true; PostMessageW(hwnd,wmRefresh,0,0);
        }
        break;
    case wmBar:
        if (wp==ABN_POSCHANGED && reserved && !inReflow && !callbackQueued) {
            callbackQueued=true; PostMessageW(hwnd,wmRefresh,0,0);
        }
        return 0;
    case wmRefresh:
        callbackQueued=false;
        if (wp==K_PLAY) { notice(L"That player did not accept playback control."); return 0; }
        model.resolveStyle(); geometry(); recompute(); layoutSettings();
        if (model.flow.panel) layoutFlyout(false);
        return 0;
    case wmBackdrop:
        setBackdrop(takeBackdrop());
        draw(bar); if (model.flow.panel) draw(fly);
        return 0;
    case wmTitles: {
        if (!main) return 0;
        bool changed=false;
        for (auto& found:takeTitles()) for (auto& s:model.prefs.stations)
            if (s.url==found.url && s.title!=found.title) { s.title=found.title; changed=true; }
        if (changed) { save(); draw(bar); if (model.flow.panel) draw(fly); }
        return 0;
    }
    case wmAsk: if (main) askNews(); return 0;
    case wmStream: if (main) streamNews(); return 0;
    case wmSelection:
        if (auto text=main?takeSelection():std::nullopt) {
            model.chat.selection=std::move(*text);
            if (model.flow.panel==K_ANCHOR) draw(fly);
        }
        return 0;
    case wmDetails:
        if (!main) return 0;
        // Rows hold still while one of them is being used.
        if (drag || fly.pressed) return 0;
        {
            const bool first=model.listed!=model.flow.panel;
            const bool fresh=takeDetails(model);
            if (std::any_of(model.network.networks.begin(),model.network.networks.end(),[&](const WifiNet& n){return n.connected && n.name==model.joining;})) model.joining.clear();
            if ((fresh || first) && model.listed==model.flow.panel) layoutFlyout(false);
        }
        return 0;
    case wmUpdate: if (main) updateNews(); return 0;
    case wmTrayIcons: if (main) trayChanged(); return 0;
    case wmForeground: refresh(); return 0;
    case wmFrame:
        if (!main) return 0;
        frame();
        pacer.handled();
        return 0;
    case wmIcons: {
        if (!main) return 0;
        const bool changed=storeIcons();
        if (changed || bar.surface.awaiting) stale={0,0,bar.surface.pixelWidth(),bar.surface.pixelHeight()};
        flyLate|=(changed || fly.surface.awaiting) && model.flow.panel;
        pacer.run();
        return 0;
    }
    case wmWindows: {
        auto apps=main?takeWindows():std::nullopt;
        if (apps) windowsListed(std::move(*apps));
        return 0;
    }
    case wmDevices:
        if (!main || !receiveUpdate(msg,model)) return 0;
        draw(bar);
        if (model.flow.panel) draw(fly);
        return 0;
    case wmOpen:
        dispatch(K_REVEAL); return 0;
    case wmAvatar: case wmFiles: case wmMedia: {
        if (!main || !receiveUpdate(msg,model)) return 0;
        if (msg==wmFiles) {
            model.rebuildPins();
            recompute();
            if (model.flow.panel) { model.search(); layoutFlyout(false); }
        } else {
            if (msg==wmMedia) { model.loading=false; mediaReady=true; }
            if (msg==wmAvatar) avatarReady=true;
            draw(bar);
            if (model.flow.panel) draw(fly);
        }
        return 0;
    }
    case wmTray:
        if (lp==WM_RBUTTONUP) { POINT pos{}; GetCursorPos(&pos); context(bar,0,pos); }
        if (lp==WM_LBUTTONDBLCLK) {
            if (model.flow.hidden) dispatch(K_REVEAL);
            else dispatch(K_SETTINGS);
        }
        return 0;
    case WM_HOTKEY:
        if (wp==1) dispatch(K_SEARCH);
        return 0;
    case WM_COMMAND:
        if (reinterpret_cast<HWND>(lp)==edit && HIWORD(wp)==EN_CHANGE) onSearch();
        return 0;
    case WM_TIMER:
        if (wp==heartbeat) tick();
        if (bench && wp==Bench::timer) bench->step();
        return 0;
    case WM_MOUSEMOVE:
        motion(window,{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)});
        return 0;
    case WM_MOUSELEAVE:
        leave(window); return 0;
    case WM_LBUTTONDOWN: {
        POINT pt{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        int id=window.pick(pt);
        if (!id) return 0;
        hint(0);
        window.pressed=id;
        if (!main) window.key=id;
        if (hwnd==fly.handle) model.flow.passive=0;
        if (hwnd==fly.handle && id==K_EDIT) { window.key=0; SetFocus(edit); }
        if (auto item=model.target(id)) clicked=*item; else clicked.reset();
        if (const auto* item=main?model.railIcon(id):model.icon(id)) { grabbed=item->token; grabbedAt=pt; ClientToScreen(hwnd,&grabbedAt); }
        SetCapture(hwnd);
        if (main && id==K_EDIT) {
            if (!smoke) { SetForegroundWindow(fly.handle); SetFocus(edit); }
            placeCaret(pt.x,false);
        }
        if (isSlider(id)) {
            drag=id;
            slide(window,id,pt.x);
        }
        draw(window);
        return 0;
    }
    case WM_LBUTTONUP: {
        int selected=window.pressed;
        int hit=window.pick({GET_X_LPARAM(lp),GET_Y_LPARAM(lp)});
        applyDrag();
        const int moving=drag;
        drag=window.pressed=0;
        if (GetCapture()==hwnd) ReleaseCapture();
        if (moving && !isVolume(moving)) save();
        const unsigned token=grabbed;
        const bool carried=carrying;
        dropIcon();
        if (token || selected==K_EDIT) {
            POINT at{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            ClientToScreen(hwnd,&at);
            if (!carried && selected==hit) useIcon(token,TrayClick::Select,at);
        } else if (selected && selected==hit && !moving) {
            auto t=model.target(hit);
            if (!clicked || (t && t->hwnd==clicked->hwnd && t->key()==clicked->key())) dispatch(hit);
        }
        clicked.reset();
        if (!main && IsWindowVisible(hwnd)) draw(window);
        if (main) draw(bar);
        return 0;
    }
    case WM_CAPTURECHANGED:
        if (window.pressed || drag) {
            applyDrag();
            window.pressed=drag=0;
            dropIcon();
            draw(window);
        }
        return 0;
    case WM_MBUTTONUP: {
        POINT at{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        const int id=window.pick(at);
        const auto* item=main?model.railIcon(id):model.icon(id);
        ClientToScreen(hwnd,&at);
        if (item) useIcon(item->token,TrayClick::Middle,at);
        return 0;
    }
    case WM_CONTEXTMENU: {
        if (reinterpret_cast<HWND>(wp)==edit) break;
        POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        if (p.x==-1 && p.y==-1) GetCursorPos(&p);
        POINT local=p;
        ScreenToClient(hwnd,&local);
        context(window,window.pick(local),p);
        return 0;
    }
    case WM_MOUSEWHEEL: {
        int amount=GET_WHEEL_DELTA_WPARAM(wp)>0?1:-1;
        POINT p{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd,&p);
        int id=window.pick(p);
        if (prefs && isSlider(id)) choose(id,amount);
        else if (hwnd==fly.handle && model.flow.panel==K_ANCHOR) scrollChat(amount);
        else if (id>=K_SPEAKER && id<K_LINE) {
            const auto i=static_cast<size_t>((id-K_SPEAKER)%100);
            if (i<model.sounds.size()) changeVolume(K_MIX+static_cast<int>(i),model.sounds[i].level+amount*2,model.sounds[i].muted);
        }
        else if ((id==K_SOUND || id==K_VOLUME || id==K_MEDIA || id==K_PLAY || id==K_MUTE) && !smoke) {
            if (model.sound.level>=0) {
                model.sound=endpoint(std::clamp(model.sound.level+amount*2,0,100));
                draw(bar); if (model.flow.panel) draw(fly);
                hint(0); hint(K_SOUND);
            }
        } else if (hwnd==fly.handle && fly.scene.find(amount>0?K_PREVIOUS:K_MORE)) {
            // Scroll from the rows on screen, not from a page past the end.
            for (size_t i=0;i<fly.scene.count;++i) {
                const auto& e=fly.scene.tiles[i];
                if ((e.id>=K_RESULT && e.id<K_OPTION) || (e.id>=K_STATION && e.id<K_REMOVE) || (e.id>=K_SPEAKER && e.id<K_MIX) || (e.id>=K_WIFI && e.id<K_FOLD)) { model.flow.page=e.arg; break; }
            }
            dispatch(amount>0?K_PREVIOUS:K_MORE,3);
        }
        return 0;
    }
    case WM_KEYDOWN: if (keyboard(window,wp)) return 0; break;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}

LRESULT CALLBACK shellProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    if (msg==WM_NCCREATE) {
        auto info=reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(info->lpCreateParams));
    }
    auto app=reinterpret_cast<DesktopBar*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if (!app || !app->ready) return DefWindowProcW(hwnd,msg,wp,lp);
    try { return app->message(hwnd,msg,wp,lp); }
    catch (const std::exception& ex) {
        if (app->smoke) app->log<<"Shell error "<<ex.what()<<std::endl;
        else app->notice(L"Drawing failed. 12Bar will exit.");
        PostQuitMessage(4);
        return 0;
    }
}

// Another program can keep a worker waiting for good. The taskbar and settings
// are safe by then, so after a while closing, and an update, go on without it.
struct Deadline {
    std::atomic<bool> taken{};
    std::jthread clock;
    Deadline(HANDLE single,const DesktopBar& app):clock([this,single,updating=app.updating,smoke=app.smoke](std::stop_token stop) {
        for (int i=0;i<80 && !stop.stop_requested();++i) Sleep(100);
        if (stop.stop_requested() || taken.exchange(true)) return;
        std::wofstream(smoke?fs::path(L"stuck.txt"):configPath().parent_path()/L"stuck.txt")<<L"12Bar " TB_VERSION L" stopped waiting for: "<<joining.load()<<L"\n";
        if (smoke) TerminateProcess(GetCurrentProcess(),9);
        restoreTaskbar();
        CloseHandle(single);
        if (updating) relaunch(installUpdate());
        TerminateProcess(GetCurrentProcess(),0);
    }) {}
    ~Deadline() { if (taken.exchange(true)) Sleep(INFINITE); }  // it is ending the process
};

int run(bool smoke,bool measure) {
    HANDLE single=CreateMutexW(nullptr,FALSE,measure?L"Local\\12Bar.Blood.Bench":smoke?L"Local\\12Bar.Blood.Test":L"Local\\12Bar.Blood.0.1");
    if (!single) return 5;
    if (GetLastError()==ERROR_ALREADY_EXISTS) {
        if (!smoke && !measure) {
            if (auto existing=FindWindowW(mainClass,appTitle)) PostMessageW(existing,wmOpen,0,0);
        }
        CloseHandle(single);
        return smoke || measure?6:0;
    }
    // Frames are short and rare, but late ones show. Direct2D rasterizes on its
    // own threads, so raising only this one leaves it waiting for them on a busy
    // PC. Browsers draw at this class too. Workers here step back down, and
    // programs the bar starts do not inherit it.
    SetPriorityClass(GetCurrentProcess(),ABOVE_NORMAL_PRIORITY_CLASS);
    DesktopBar app;
    app.smoke=smoke || measure;
    std::unique_ptr<Bench> bench;
    if (measure) bench=std::make_unique<Bench>(app);
    app.bench=bench.get();
    const bool updated=wcsstr(GetCommandLineW(),L" --updated")!=nullptr;
    int code=0;
    try {
        app.create();
        subscriber=app.bar.handle;
        if (updated && !app.smoke) app.notice(L"Updated to version " TB_VERSION L".");
        MSG msg{};
        while (GetMessageW(&msg,nullptr,0,0)>0) {
            const double from=measure?clockMs():0;
            const int draws=measure?bench->draws:0;
            ULONG64 cycles=0;
            if (measure) QueryThreadCycleTime(GetCurrentThread(),&cycles);
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (measure) bench->dispatched(from,cycles,draws,msg.message);
        }
        code=static_cast<int>(msg.wParam);
    } catch (...) {
        app.dispose();
        CloseHandle(single);
        throw;
    }
    subscriber=nullptr;
    { const Deadline limit(single,app); app.dispose(); }
    CloseHandle(single);
    // The bar comes back either way. Without the new files it is this version.
    if (app.updating) relaunch(installUpdate());
    return code;
}
