#include "shell.hpp"
#include "update.hpp"
#include "stream.hpp"

static wstring searchUri(const wstring& query) {
    char bytes[1024]{};
    int length=WideCharToMultiByte(CP_UTF8,0,query.data(),static_cast<int>(query.size()),bytes,sizeof(bytes),nullptr,nullptr);
    wstring target=L"search-ms:query=";
    constexpr wchar_t digits[]=L"0123456789ABCDEF";
    for (int i=0;i<length;++i) {
        auto c=static_cast<unsigned char>(bytes[i]);
        if (isalnum(c) && c<128) target+=static_cast<wchar_t>(c);
        else { target+=L'%'; target+=digits[c>>4]; target+=digits[c&15]; }
    }
    return target;
}

void DesktopBar::notice(const wstring& text) {
    if (smoke) { log<<"Unexpected action notification\n"; ++failed; return; }
    if (!trayAdded) return;
    auto note=icon;
    note.uFlags=NIF_INFO;
    note.dwInfoFlags=NIIF_INFO|NIIF_NOSOUND;
    wcscpy_s(note.szInfoTitle,appTitle);
    wcsncpy_s(note.szInfo,text.c_str(),_TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY,&note);
}

void DesktopBar::external(int action,const Target* target) {
    if (smoke) { ++failed; log<<"Unexpected external command "<<action<<std::endl; return; }
    bool ok=true;
    if (target) {
        if (action==K_TITLE) ok=toggleWindow(*target,!model.away);
        else ok=launchTarget(*target,target->source==Source::Pinned);
        if (action==K_TITLE) {
            // The rail holds still until the pointer leaves the title, so a
            // second click in the same place brings the window back.
            model.held=ok;
            model.away=ok && !model.away;
            touch(K_TITLE);
            pacer.run();
            pulse();
        }
    } else switch (action) {
        case K_START: ok=sendShortcut(VK_ESCAPE,false); break;
        case K_WIDGETS: ok=sendShortcut('W'); break;
        case K_TASKVIEW: ok=sendShortcut(VK_TAB); break;
        case K_DESKTOP: ok=sendShortcut('D'); break;
        case K_CLOCK: ok=sendShortcut('N'); break;
        case K_NOTIFY: ok=openLocation(L"ms-settings:notifications"); break;
        case K_EXPLORER: ok=sendShortcut('E'); break;
        case K_OSSETTINGS: ok=openLocation(L"ms-settings:"); break;
        case K_ACCOUNT: ok=openLocation(L"ms-settings:yourinfo"); break;
        case K_DISPLAY: ok=openLocation(L"ms-settings:display"); break;
        case K_NETSETTINGS: ok=openLocation(L"ms-settings:network"); break;
        case K_LOCATION: ok=openLocation(L"ms-settings:privacy-location"); break;
        case K_BLUETOOTH: ok=openLocation(L"ms-settings:bluetooth"); break;
        case K_AUDIO: ok=openLocation(L"ms-settings:sound"); break;
        case K_POWER: ok=openLocation(L"ms-settings:powersleep"); break;
        case K_MIXER: ok=openLocation(L"ms-settings:apps-volume"); break;
        case K_SYSTEM_SEARCH: ok=model.query.empty()?sendShortcut('S'):openLocation(searchUri(model.query)); break;
        case K_PLAY:
            if (model.finding) { stopStream(); break; }
            if (model.media.ours) { toggleStream(); break; }
            if (model.media.available) {
                if (!model.loading) {
                    model.loading=true; playAt=ticks();
                    serviceRequest(K_PLAY);
                }
                break;
            }
            // Only ever on request. Nothing plays at startup.
            playStation(model.prefs.station);
            break;
        case K_SIGNIN:
            if (signedIn()) { signOut(); model.account=signedIn(); model.linkNote=L"Signed out"; }
            else openSignIn(bar.handle);
            break;
        case K_OPEN_VIDEO:
            if (model.prefs.station<model.prefs.stations.size()) ok=openLocation(model.prefs.stations[model.prefs.station].url);
            break;
        case K_MUTE:
            model.sound=endpoint(-1,true);
            ok=model.sound.level>=0;
            break;
        default: break;
    }
    if (!ok) notice(L"Windows could not complete that action.");
}

void DesktopBar::updateNews() {
    const auto found=takeUpdate();
    if (!found) return;
    if (found->state==UpdateNews::Ready) {
        const bool fresh=std::exchange(model.update,found->version)!=found->version;
        if (fresh || found->asked) notice(L"12Bar "+found->version+L" is ready. "+
            (model.prefs[K_UPDATES]?L"It installs when you are away, or right-click the bar and choose Restart to update.":L"Right-click the bar and choose Restart to update."));
    } else if (found->asked) notice(found->state==UpdateNews::Current?L"12Bar " TB_VERSION L" is the newest version.":L"12Bar could not get the update. It will try again later.");
}

void DesktopBar::restartToUpdate() {
    if (closing || updating || model.update.empty()) return;
    updating=true;
    PostMessageW(bar.handle,WM_CLOSE,0,0);
}

void DesktopBar::addStation() {
    auto& list=model.prefs.stations;
    const auto link=webLink(model.query);
    if (link.empty()) { model.linkNote=model.query.empty()?L"Paste a link first":L"That is not a web link"; return; }
    const auto known=std::find_if(list.begin(),list.end(),[&](const Station& s){return s.url==link;});
    if (known==list.end() && list.size()>=maxStations) { model.linkNote=L"The list is full"; return; }
    const bool added=known==list.end();
    model.flow.page=static_cast<int>(known-list.begin());
    if (added) list.push_back({link,{}});
    SetWindowTextW(edit,L"");
    model.linkNote=added?L"Added":L"Already saved";
    if (!added) return;
    if (!smoke) requestTitle(bar.handle,link);
    save();
}

// 12Bar plays the sound itself. Windows then reports it as the current player,
// which the controls above the list act on. The link that is on pauses instead.
void DesktopBar::playStation(size_t index) {
    if (index>=model.prefs.stations.size()) return;
    model.prefs.station=index;
    model.linkNote.clear();
    save();
    if (smoke) return;
    const auto& s=model.prefs.stations[index];
    if (playing==s.url && model.finding) return;
    if (playing==s.url && model.media.ours) { toggleStream(); return; }
    if (model.media.playing && !model.media.ours) serviceRequest(K_STATION);  // pauses, so two do not overlap
    playing=s.url;
    model.finding=true;
    playStream(bar.handle,s.url,stationTitle(s));
}

void DesktopBar::streamNews() {
    if (const auto now=takeStream()) {
        model.finding=now->state==StreamNews::Finding;
        if (now->state==StreamNews::Failed) { model.linkNote=L"Could not play"; notice(now->text); }
    }
    model.account=signedIn();
    serviceRequest(0);
    draw(bar);
    if (model.flow.panel) draw(fly);
}

void DesktopBar::removeStation(size_t index) {
    auto& p=model.prefs;
    if (index>=p.stations.size()) return;
    p.stations.erase(p.stations.begin()+static_cast<ptrdiff_t>(index));
    if (p.station>index || p.station>=p.stations.size()) p.station=p.station?p.station-1:0;
    fly.key=0;
    model.linkNote.clear();
    save();
}

void DesktopBar::dispatch(int id,int count) {
    if (id==0 || closing) return;
    if (id==K_PLAY && !model.media.available && model.prefs.stations.empty()) {
        if (model.flow.panel==K_MEDIA) return;
        id=K_MEDIA;
    }
    if (const auto* item=model.icon(id)) {
        POINT at{}; GetCursorPos(&at);
        useIcon(item->token,TrayClick::Select,at);
        return;
    }
    if (id==K_QUIT) { PostMessageW(bar.handle,WM_CLOSE,0,0); return; }
    if (id==K_EXIT_PANEL) {
        showSettings=false;
        ShowWindow(settings.handle,SW_HIDE);
        return;
    }
    if (id>=K_THEME && id<=K_PAGE_MEDIA) { choose(id); return; }
    if (id==K_HIDE && !trayAdded && !model.hotkey && !smoke) return;
    if (id==K_HIDE) manualHide=true;
    if (id==K_REVEAL) manualHide=false;
    if (id==K_HIDE || id==K_REVEAL) applyTaskbar();
    if (model.flow.hidden && id!=K_REVEAL && id!=K_HIDE) {
        manualHide=false;
        applyTaskbar();
        tb_event(&model.flow,1,K_REVEAL,0);
        geometry();
    }
    if (id==K_SETTINGS) {
        dispatch(K_DISMISS);
        openSettings();
        return;
    }
    if (id==K_MORE || id==K_PREVIOUS) {
        int step=count;
        if (!step) if (auto tile=fly.scene.find(id)) step=tile->arg;
        if (!fly.scene.find(id)) return;
        tb_event(&model.flow,1,id,step);
        fly.key=0;
        layoutFlyout(false);
        fly.key=fly.scene.next(0,1);
        draw(fly);
        return;
    }
    if (id==K_SEARCH || id==K_WINDOWS || id==K_PINS) {
        if (model.flow.panel!=id && !smoke) model.refreshWindows(GetForegroundWindow());
    }
    auto target=model.target(id);
    std::optional<Target> stable;
    if (target && id!=K_ANCHOR) stable=*target;
    // Asking for search over a fullscreen app brings the bar back with it. The
    // next refresh hides both again once that app returns to the foreground.
    if (id==K_SEARCH && fullscreen) { fullscreen=false; recompute(); }
    const int old=model.flow.panel;
    if (auto tile=bar.scene.find(id)) popupAnchor=px(tile->x+tile->w/2,scale);
    else popupAnchor=(area.right-area.left)/2;
    if (id==K_ANCHOR && old!=K_ANCHOR) openChat();
    int action=tb_event(&model.flow,1,id,count);
    if (id==K_HIDE || id==K_REVEAL) geometry();
    // Resolve the typed query and clicked target before tearing down the old list.
    if (action>=K_SHARE && action<K_DO+10) { chatAction(action); if (old==model.flow.panel) layoutFlyout(false); return; }
    if (action==K_ADD) addStation();
    else if (action>=K_REMOVE && action<K_REMOVE+100) removeStation(static_cast<size_t>(action-K_REMOVE));
    else if (action>=K_STATION && action<K_REMOVE) playStation(static_cast<size_t>(action-K_STATION));
    else if (action>=K_SPEAKER && action<K_MIX) {
        const auto i=static_cast<size_t>(action-K_SPEAKER);
        if (i<model.sounds.size()) changeVolume(K_MIX+static_cast<int>(i),model.sounds[i].level,!model.sounds[i].muted);
    }
    else if (action>=K_LINE && action<K_WIFI) { if (!smoke) openLocation(L"ms-settings:network-ethernet"); }
    else if (action>=K_WIFI && action<K_FOLD) joinNetwork(static_cast<size_t>(action-K_WIFI));
    else if (action && !isVolume(action)) external(action,stable?&*stable:nullptr);
    if (old!=model.flow.panel || id==K_DISMISS || id==K_HIDE || id==K_REVEAL) syncPanel(true);
    else {
        recompute();
        if (id==K_FOLD || id==K_FOLD+1 || action==K_ADD || (action>=K_STATION && action<K_REMOVE+100)) { if (model.flow.panel) layoutFlyout(false); }
        else if (model.flow.panel) draw(fly);
    }
    if (id==K_HIDE && !smoke) notice(L"Double-click the 12Bar tray icon to show it again.");
}

// Moving a slider also unmutes, as it does in Windows' own mixer.
void DesktopBar::changeVolume(int id,int level,bool muted) {
    level=std::clamp(level,0,100);
    if (id==K_VOLUME) {
        if (smoke || model.sound.level<0 || (model.sound.level==level && model.sound.muted==muted)) return;
        model.sound=endpoint(level,model.sound.muted!=muted);
        draw(bar);
    } else {
        const auto index=static_cast<size_t>(id-K_MIX);
        if (index>=model.sounds.size()) return;
        auto& app=model.sounds[index];
        if (app.level==level && app.muted==muted) return;
        app.level=level; app.muted=muted;
        if (!smoke) setAppVolume(app.key,level,muted);
    }
    if (model.flow.panel) draw(fly);
}

void DesktopBar::joinNetwork(size_t index) {
    if (index>=model.network.networks.size() || smoke) return;
    const auto net=model.network.networks[index];
    if (net.connected) { dispatch(K_DISMISS); openLocation(L"ms-settings:network-wifi"); return; }
    switch (joinWifi(net)) {
    case Joined::Working: model.joining=net.name; joinAt=ticks(); break;
    case Joined::Failed: notice(L"Windows could not connect to "+net.name+L"."); break;
    // Its own window asks for the password. 12Bar never sees one.
    case Joined::NeedsWindows: dispatch(K_DISMISS); openLocation(L"ms-availablenetworks:"); break;
    }
}

void DesktopBar::choose(int id,int dir) {
    if (id>=K_PAGE_STYLE && id<=K_PAGE_MEDIA) {
        tb_event(&preferences,1,id,0);
        settings.key=id;
        layoutSettings();
        return;
    }
    if (id==K_RESET) {
        const int startup=model.prefs[K_AUTOSTART], taskbar=model.prefs[K_TASKBAR];
        model.prefs.defaults();
        applyTray();
        model.prefs.set(K_AUTOSTART,startup); model.prefs.set(K_TASKBAR,taskbar);
        if (!smoke) setUpdates(true);
    }
    else if (id==K_MONITOR) model.prefs.set(id,(model.prefs[id]+model.displays+dir)%model.displays);
    else if (id>K_OPTION && id<K_RESET) {
        model.prefs.set(id,model.prefs[id],1,dir);
        if (id==K_AUTO_HIDE && model.prefs[id]) model.prefs.set(K_RESERVE,0);
        if (id==K_RESERVE && model.prefs[id]) model.prefs.set(K_AUTO_HIDE,0);
        if (id==K_AUTOSTART && !smoke && !setStartsWithWindows(model.prefs[id]!=0)) {
            model.prefs.set(id,startsWithWindows());
            notice(L"Windows did not accept the startup change.");
        }
        if (id==K_TASKBAR) applyTaskbar();
        if (id==K_TRAY_ICONS) applyTray();
        if (id==K_UPDATES && !smoke) setUpdates(model.prefs[id]!=0);
    } else return;
    model.arrangePins();
    model.resolveStyle();
    if (model.flow.hidden && !manualHide && !model.prefs[K_AUTO_HIDE]) tb_event(&model.flow,1,K_REVEAL,0);
    geometry();
    recompute();
    if (model.flow.panel) layoutFlyout(false);
    layoutSettings();
    save();
}

void DesktopBar::slide(NativeWindow& window,int id,int x) {
    const auto* e=window.scene.find(id);
    if (!e || !isSlider(id)) return;
    int pos=sliderPosition(*e,dip(x,window.surface.scale));
    if (isVolume(id)) changeVolume(id,(pos+5)/10,false);
    else {
        int was=model.prefs[id];
        model.prefs.set(id,was,2,pos);
        if (was!=model.prefs[id]) {
            if (id!=K_OPACITY) geometry();
            recompute(); layoutSettings();
        }
    }
}

void DesktopBar::context(NativeWindow& window,int id,POINT at) {
    if (const auto* item=&window==&bar?model.railIcon(id):model.icon(id)) { hint(0); useIcon(item->token,TrayClick::Menu,at); return; }
    if (smoke || inMenu) return;
    std::optional<Target> stable;
    if (auto t=model.target(id)) stable=*t;
    inMenu=true;
    hint(0);
    // Read before the menu opens, so nothing is fetched until it is asked for.
    AppMenu app;
    if (id==K_START && window.handle==bar.handle) {
        if (!model.active.title.empty()) { stable=model.active; app=readAppMenu(model.active); }
        const auto* tile=bar.scene.find(K_START);
        if (tile) at={area.left+px(tile->x,scale),area.top+barHeight()-px(4,scale)};
    }
    const auto items=id==K_START && window.handle==bar.handle?startMenu(model,app):contextMenu(model,id);
    const MenuNode* chosen=showMenu(window.handle,model,items,at);
    inMenu=false;
    nextRefresh=ticks();
    if (!chosen) return;
    if (chosen->menu || chosen->element>=0) {
        if (!invokeAppMenu(app,*chosen)) notice(L"That app did not accept the menu command.");
        return;
    }
    const int result=chosen->id;
    if (result==MenuLinks) { sendShortcut('X'); return; }
    if (result==MenuUpdate) { if (model.update.empty()) askForUpdate(); else restartToUpdate(); return; }
    if (result>=MenuIcon) { model.prefs.set(K_START_ICON,result-MenuIcon); recompute(); layoutSettings(); save(); return; }
    if (result==0) return;
    if (result==MenuLeave) {
        for (const auto& net:model.network.networks) if (net.connected) leaveWifi(net);
        return;
    }
    if (result==MenuStop) { stopStream(); return; }
    if (result==MenuBrowse) {
        const auto index=static_cast<size_t>((id-K_STATION)%100);
        if (index<model.prefs.stations.size() && !openLocation(model.prefs.stations[index].url)) notice(L"Windows could not open that link.");
        return;
    }
    if (result<MenuPin) {
        if (result==K_SEARCH && model.flow.panel==K_SEARCH) { SetFocus(edit); return; }
        dispatch(result);
        return;
    }
    if (!stable) return;
    auto& t=*stable;
    if (result==MenuPin) {
        model.togglePin(t);
        if (!model.message.empty()) { notice(model.message); model.message.clear(); }
        save();
        if (model.flow.panel) { model.search(); layoutFlyout(false); }
        recompute();
        return;
    }
    dispatch(K_DISMISS);
    if (!perform(t,result)) notice(L"The selected app is no longer available.");
}

void DesktopBar::onSearch() {
    if (changingText) return;
    if (model.flow.panel==K_MEDIA || model.flow.panel==K_ANCHOR) {
        wchar_t link[1801]{};
        GetWindowTextW(edit,link,1801);
        model.query=link;
        model.linkNote.clear();
        fly.key=0;
        draw(fly);
        return;
    }
    if (model.flow.panel!=K_SEARCH) return;
    wchar_t value[257]{};
    GetWindowTextW(edit,value,257);
    model.query=value;
    caretMoved();
    model.flow.page=0;
    model.search();
    fly.key=0;
    layoutFlyout(false);
}

void DesktopBar::caretMoved() {
    if (model.flow.panel!=K_SEARCH) return;
    DWORD from=0,to=0;
    SendMessageW(edit,EM_GETSEL,reinterpret_cast<WPARAM>(&from),reinterpret_cast<LPARAM>(&to));
    const int limit=static_cast<int>(model.query.size());
    model.selFrom=std::min(static_cast<int>(from),limit);
    model.selTo=std::min(static_cast<int>(to),limit);
    model.caretOn=true; caretAt=ticks();
    touch(K_EDIT);
    pacer.run();
}

void DesktopBar::placeCaret(int x,bool extend) {
    const auto* field=bar.scene.find(K_EDIT);
    if (!field) return;
    const float at=static_cast<float>(dip(x,scale)-field->x)-searchInset+searchScroll(model,static_cast<float>(field->w));
    int index=0;
    float before=0;
    for (;index<static_cast<int>(model.query.size());++index) {
        const float next=measureText(model,model.query.substr(0,static_cast<size_t>(index)+1),searchSize);
        if (at<(before+next)/2) break;
        before=next;
    }
    if (!extend) caretStart=index;
    SendMessageW(edit,EM_SETSEL,static_cast<WPARAM>(caretStart),index);
    caretMoved();
}

void DesktopBar::applyTray() {
    if (smoke) return;
    if (!model.prefs[K_TRAY_ICONS]) { stopTray(); model.tray.clear(); model.dimmer.reset(); }
    else if (!trayRunning() && !startTray(bar.handle)) notice(L"Windows did not share its tray icons.");
}

int DesktopBar::railIcons() const {
    int count=0;
    for (size_t i=0;i<bar.scene.count;++i) count+=bar.scene.tiles[i].id>=K_ICON;
    return count;
}

void DesktopBar::placeIcons() {
    if (!trayRunning()) return;
    vector<std::pair<unsigned,RECT>> places;
    auto add=[&](const NativeWindow& w,LONG left,LONG top,double unit) {
        for (size_t i=0;i<w.scene.count;++i) {
            const auto& e=w.scene.tiles[i];
            if (const auto* item=&w==&bar?model.railIcon(e.id):model.icon(e.id)) places.emplace_back(item->token,
                RECT{left+px(e.x,unit),top+px(e.y,unit),left+px(e.x+e.w,unit),top+px(e.y+e.h,unit)});
        }
    };
    add(bar,area.left,area.top,scale);
    if (model.flow.panel==K_TRAY) add(fly,flyAt.left,flyAt.top,panelScale);
    RECT arrow{};
    if (const auto* e=bar.scene.find(K_TRAY)) arrow={area.left+px(e->x,scale),area.top+px(e->y,scale),area.left+px(e->x+e->w,scale),area.top+px(e->y+e->h,scale)};
    placeTray(places,arrow);
}

void DesktopBar::trayChanged() {
    if (readTray(model)) {
        recompute();
        if (model.flow.panel==K_TRAY) layoutFlyout(false);
        return;
    }
    // A changing picture, such as a meter, repaints only its own tile.
    for (int i=0;i<railIcons();++i) touch(K_ICON+i);
    if (model.dimmer) touch(K_DISPLAY);
    if (model.flow.panel==K_TRAY) flyLate=true;
    pacer.run();
}

// The icon moves as it is dragged, so letting go needs no further step.
void DesktopBar::dragIcon(NativeWindow& window,POINT p) {
    ClientToScreen(window.handle,&p);
    if (!carrying) {
        if (std::max(std::abs(p.x-grabbedAt.x),std::abs(p.y-grabbedAt.y))<px(5,scale)) return;
        carrying=true;
        model.carried=grabbed;
        if (model.flow.panel!=K_TRAY) {
            hint(0);
            tb_event(&model.flow,1,K_DISMISS,0);
            tb_event(&model.flow,1,K_TRAY,0);
            openedForDrag=true;
            syncPanel(false);
        }
    }
    const auto* arrow=bar.scene.find(K_TRAY);
    const int x=dip(p.x-area.left,scale), count=static_cast<int>(std::count_if(model.tray.begin(),model.tray.end(),[](const TrayIcon& t){return t.shown;}));
    bool moved=false;
    if (arrow && p.y>=area.top && p.y<area.top+px(model.prefs[K_HEIGHT]+12,scale) && x>=arrow->x) {
        if (x<arrow->x+arrow->w) moved=model.moveIcon(grabbed,false,0);
        else moved=model.moveIcon(grabbed,true,std::min((x-arrow->x-arrow->w)/32,railIcons()));
    } else if (model.flow.panel==K_TRAY && PtInRect(&flyAt,p)) {
        const int id=fly.scene.hit(dip(p.x-flyAt.left,panelScale),dip(p.y-flyAt.top,panelScale));
        const auto* held=std::find_if(model.tray.data(),model.tray.data()+model.tray.size(),[&](const TrayIcon& t){return t.token==grabbed;});
        const bool inside=held!=model.tray.data()+model.tray.size() && !held->shown;
        if (id>=K_ICON) moved=model.moveIcon(grabbed,false,std::max(0,id-K_ICON-count));
        else if (!inside) moved=model.moveIcon(grabbed,false,static_cast<int>(model.tray.size()));
    }
    if (!moved) { touch(window.pressed); pacer.run(); return; }
    recompute();
    if (model.flow.panel==K_TRAY) layoutFlyout(false);
}
void DesktopBar::dropIcon() {
    grabbed=0;
    if (!std::exchange(carrying,false)) return;
    model.carried=0;
    save();
    if (std::exchange(openedForDrag,false) && model.flow.panel==K_TRAY) tb_event(&model.flow,1,K_DISMISS,0);
    syncPanel(false);
}

void DesktopBar::useIcon(unsigned token,TrayClick click,POINT at) {
    const auto it=std::find_if(model.tray.begin(),model.tray.end(),[&](const TrayIcon& t){return t.token==token;});
    const TrayIcon* item=it!=model.tray.end()?&*it:model.dimmer && model.dimmer->token==token?&*model.dimmer:nullptr;
    if (!item) return;
    if (click==TrayClick::Select) {
        const auto now=ticks();
        if (lastIcon==token && now-lastIconAt<=GetDoubleClickTime()) { click=TrayClick::Twice; lastIcon=0; }
        else { lastIcon=token; lastIconAt=now; }
    }
    if (click!=TrayClick::Hover) ++iconClicks;
    if (smoke) return;
    if (click==TrayClick::Select || click==TrayClick::Twice) {
        int x=at.x;
        for (size_t i=0;i<bar.scene.count;++i) {
            const auto& e=bar.scene.tiles[i];
            if (const auto* own=model.railIcon(e.id); own && own->token==token) x=area.left+px(e.x+e.w/2,scale);
        }
        followPopup(item->pid,x);
    }
    if (!clickTray(*item,click,at) && click!=TrayClick::Hover) notice(L"That tray icon no longer responds.");
}

// Programs place such a window beside the taskbar's edge, which is not where
// this bar is. It belongs under the icon that was clicked.
static DesktopBar* follower{};
static void CALLBACK popupEvent(HWINEVENTHOOK,DWORD event,HWND window,LONG object,LONG child,DWORD,DWORD) {
    if (follower && window && object==OBJID_WINDOW && child==CHILDID_SELF) follower->popupMoved(event,window);
}
void DesktopBar::releasePopup() {
    if (popup.hook) UnhookWinEvent(popup.hook);
    popup={};
}
void DesktopBar::followPopup(DWORD pid,int x) {
    releasePopup();
    follower=this;
    popup.pid=pid; popup.x=x; popup.until=ticks()+4000;
    popup.hook=SetWinEventHook(EVENT_OBJECT_DESTROY,EVENT_OBJECT_LOCATIONCHANGE,nullptr,popupEvent,pid,0,WINEVENT_OUTOFCONTEXT);
}
void DesktopBar::popupMoved(DWORD event,HWND window) {
    if (closing || window==bar.handle || window==fly.handle || window==tip) return;
    if (window==popup.window && (event==EVENT_OBJECT_DESTROY || event==EVENT_OBJECT_HIDE)) { releasePopup(); return; }
    if ((event!=EVENT_OBJECT_SHOW && event!=EVENT_OBJECT_LOCATIONCHANGE) || (popup.window && window!=popup.window)) return;
    RECT box{};
    // Flyouts only. An app's ordinary window keeps the place it had.
    const auto style=GetWindowLongPtrW(window,GWL_STYLE), extra=GetWindowLongPtrW(window,GWL_EXSTYLE);
    if (!IsWindowVisible(window) || GetAncestor(window,GA_ROOT)!=window || !(extra&WS_EX_TOOLWINDOW) || (extra&WS_EX_TRANSPARENT) ||
        (style&WS_THICKFRAME) || (style&WS_CAPTION)==WS_CAPTION || !GetWindowRect(window,&box)) return;
    const int w=box.right-box.left, h=box.bottom-box.top, gap=px(8,scale);
    if (w<px(120,scale) || h<px(90,scale)) return;
    wchar_t name[64]{};
    GetClassNameW(window,name,64);
    if (!wcscmp(name,L"#32768") || !wcscmp(name,TOOLTIPS_CLASSW)) return;
    popup.window=window;
    const int left=std::clamp(popup.x-w/2,static_cast<int>(area.left)+gap,std::max(static_cast<int>(area.left)+gap,static_cast<int>(area.right)-w-gap));
    const int top=std::max(static_cast<int>(area.top),std::min(static_cast<int>(area.top)+barHeight(),static_cast<int>(area.bottom)-h));
    // A window that keeps insisting on its own place gets it.
    if ((box.left==left && box.top==top) || ++popup.moves>120) return;
    SetWindowPos(window,nullptr,left,top,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOOWNERZORDER|SWP_ASYNCWINDOWPOS);
}

void DesktopBar::select(NativeWindow& window,int dir) {
    int selected=window.scene.next(window.key,dir);
    if (selected==K_MORE && dir>0 && window.key>=K_RESULT) { dispatch(K_MORE); return; }
    window.key=selected;
    draw(window);
}

bool DesktopBar::keyboard(NativeWindow& window,WPARAM key) {
    if (key==VK_ESCAPE) {
        dispatch(&window==&settings?K_EXIT_PANEL:K_DISMISS);
        return true;
    }
    if (key==VK_TAB || key==VK_UP || key==VK_DOWN) {
        select(window,key==VK_UP || (key==VK_TAB && (GetKeyState(VK_SHIFT)&0x8000))?-1:1);
        return true;
    }
    if ((key==VK_RIGHT || key==VK_LEFT) && &window==&settings && window.key>K_OPTION && window.key<K_RESET) {
        choose(window.key,key==VK_RIGHT?1:-1);
        return true;
    }
    if (&window==&fly && (key==VK_LEFT || key==VK_RIGHT) && isVolume(window.key) && GetFocus()!=edit) {
        const int step=key==VK_RIGHT?2:-2;
        if (window.key==K_VOLUME) changeVolume(K_VOLUME,model.sound.level+step,false);
        else if (const auto i=static_cast<size_t>(window.key-K_MIX);i<model.sounds.size()) changeVolume(window.key,model.sounds[i].level+step,false);
        return true;
    }
    if (&window==&fly && (key==VK_PRIOR || key==VK_NEXT)) {
        dispatch(key==VK_PRIOR?K_PREVIOUS:K_MORE);
        return true;
    }
    if (key==VK_RETURN || (key==VK_SPACE && GetFocus()!=edit)) {
        if (window.key) dispatch(window.key);
        else if (GetFocus()==edit && model.flow.panel==K_MEDIA) dispatch(K_ADD);
        else if (GetFocus()==edit && model.flow.panel==K_ANCHOR && !model.chat.asking) dispatch(K_SEND);
        return true;
    }
    if (key==VK_APPS && window.key) {
        if (auto e=window.scene.find(window.key)) {
            POINT point{px(e->x+e->w/2,window.surface.scale),px(e->y+e->h,window.surface.scale)};
            ClientToScreen(window.handle,&point);
            context(window,window.key,point);
        }
        return true;
    }
    return false;
}
