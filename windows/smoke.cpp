#include "shell.hpp"
#include "ask.hpp"

// A bounded desktop test. It never dispatches an external command, moves
// the pointer, sends keys to other programs, or writes personal settings.
void DesktopBar::smokeTest() {
    if (smokeStage==0 && (!model.links.complete || !avatarReady || !mediaReady) && ticks()-lastTick<8000) return;
    auto check=[&](bool ok,const char* name){
        log<<(ok?"PASS ":"FAIL ")<<name<<std::endl;
        if (!ok) ++failed;
    };
    auto press=[&](NativeWindow& window,int id){
        auto e=window.scene.find(id);
        if (!e) { check(false,"required control in current layout"); return; }
        int x=px(e->x+e->w/2,window.surface.scale), y=px(e->y+e->h/2,window.surface.scale);
        LPARAM local=MAKELPARAM(x,y);
        SendMessageW(window.handle,WM_LBUTTONDOWN,MK_LBUTTON,local);
        SendMessageW(window.handle,WM_LBUTTONUP,0,local);
    };
    auto passThrough=[&]() {
        auto e=bar.scene.find(K_SEARCH);
        if (!e) return false;
        POINT gap{area.left+px(e->x-5,scale),area.top+px(31,scale)};
        auto h=WindowFromPoint(gap);
        return h!=bar.handle && h!=fly.handle && bar.surface.alpha(gap.x-area.left,gap.y-area.top)==0;
    };
    switch (smokeStage++) {
    case 0: {
        log<<"Inventory "<<model.links.pinned.size()<<" system pins, "<<model.links.programs.size()
           <<" Start items, "<<model.running.size()<<" other windows, "
           <<(model.avatar.empty()?"initials":"account picture")<<", "
           <<(model.media.available?"media session":"no current player")<<std::endl;
        check(model.links.complete && !model.links.programs.empty(),"live Windows shell inventory");
        const auto packaged=std::count_if(model.links.programs.begin(),model.links.programs.end(),[](const Target& t){return isShellPath(t.path);});
        log<<"Apps folder added "<<packaged<<std::endl;
        check(packaged>0,"Store apps are in the inventory");
        for (auto& t:model.links.pinned) if (lower(t.app)==L"microsoft.windows.explorer") check(!t.exe.empty(),"File Explorer pin resolves to its program");
        check(avatarReady && mediaReady,"profile and media queries completed");
        bar.surface.save(L"native-rail.png");
        RECT r{}; GetWindowRect(bar.handle,&r);
        log<<"Desktop "<<area.right-area.left<<" by "<<area.bottom-area.top<<", scale "<<scale
            <<", top "<<r.top<<", rail height "<<r.bottom-r.top<<std::endl;
        check(IsWindowVisible(bar.handle) && r.bottom-r.top==px(62,scale),"real layered window at requested height");
        POINT mid{(area.right+area.left)/2,area.top+px(31,scale)};
        check(WindowFromPoint(mid)==bar.handle,"actual center belongs to 12Bar");
        check(passThrough(),"actual transparent gap belongs to another window");
        check(SendMessageW(bar.handle,WM_MOUSEACTIVATE,0,0)==MA_NOACTIVATE,"inactive click is delivered without activation");
        // Synthetic icons, because only the running bar may collect real ones.
        for (unsigned i=0;i<10;++i) {
            TrayIcon item;
            item.token=i+1; item.window=bar.handle; item.key=L"smoke"+std::to_wstring(i); item.tip=L"Icon"; item.image=decodeIcon(LoadIconW(nullptr,IDI_SHIELD));
            model.prefs.icons.emplace_back(item.key,i<3);
            model.tray.push_back(std::move(item));
        }
        model.arrangeTray(); recompute();
        check(railIcons()==3,"tray icons on the rail");
        press(bar,K_ICON+1);
        check(iconClicks==1 && !model.flow.panel,"tray icon click reaches its program once");
        {
            auto pull=[&](NativeWindow& from,int id,POINT to) {
                const auto* e=from.scene.find(id);
                if (!e) { check(false,"draggable icon"); return; }
                const POINT at{px(e->x+e->w/2,from.surface.scale),px(e->y+e->h/2,from.surface.scale)};
                SendMessageW(from.handle,WM_LBUTTONDOWN,MK_LBUTTON,MAKELPARAM(at.x,at.y));
                SendMessageW(from.handle,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(at.x+px(9,scale),at.y));
                ScreenToClient(from.handle,&to);
                SendMessageW(from.handle,WM_MOUSEMOVE,MK_LBUTTON,MAKELPARAM(to.x,to.y));
                if (from.handle==bar.handle) fly.surface.save(L"native-tray.png");
                SendMessageW(from.handle,WM_LBUTTONUP,0,MAKELPARAM(to.x,to.y));
            };
            auto spot=[&](const NativeWindow& w,int id) {
                const auto* e=w.scene.find(id);
                POINT p{e?px(e->x+e->w/2,w.surface.scale):0,e?px(e->y+e->h/2,w.surface.scale):0};
                ClientToScreen(w.handle,&p);
                return p;
            };
            const auto first=model.tray[0].token;
            pull(bar,K_ICON,spot(bar,K_ICON+2));
            check(model.tray[2].token==first && railIcons()==3 && !model.flow.panel,"drag reorders the rail");
            pull(bar,K_ICON+2,spot(bar,K_TRAY));
            check(railIcons()==2 && !model.tray[2].shown && model.tray[2].token==first,"drag onto the arrow tucks an icon away");
            press(bar,K_TRAY);
            check(fly.scene.find(K_ICON+2) && fly.scene.find(K_ICON+9),"dropdown lists the other icons");
            const auto tucked=model.tray[5].token;
            pull(fly,K_ICON+5,spot(bar,K_ICON+1));
            check(railIcons()==3 && std::any_of(model.tray.begin(),model.tray.begin()+3,[&](const TrayIcon& t){return t.token==tucked;}),"drag from the dropdown puts an icon on the rail");
            check(iconClicks==1 && !grabbed && !carrying && !model.carried,"dragging is never a click");
            dispatch(K_DISMISS);
        }
        {
            const auto order=model.tray.size();
            TrayIcon item;
            item.token=99; item.window=bar.handle; item.key=L"dimmernative.exe|1"; item.tip=L"Dimmer"; item.image=decodeIcon(LoadIconW(nullptr,IDI_INFORMATION));
            model.prefs.icons.emplace_back(item.key,true);
            model.tray.push_back(std::move(item));
            model.arrangeTray(); recompute();
            const bool room=bar.scene.find(K_DISPLAY)!=nullptr;
            check(model.dimmer.has_value()==room && model.tray.size()==order+(room?0:1),"Dimmer takes the Display slot when there is one");
            if (room) {
                const int clicks=iconClicks;
                press(bar,K_DISPLAY);
                check(iconClicks==clicks+1 && !model.flow.panel,"Display slot click reaches Dimmer once");
                bar.surface.save(L"native-dimmer.png");
            }
            model.dimmer.reset();
            std::erase_if(model.tray,[](const TrayIcon& t){return t.token==99;});
            recompute();
        }
        press(bar,K_SEARCH);
        break;
    }
    case 1: {
        {
            const auto* field=bar.scene.find(K_EDIT);
            check(field && !bar.scene.find(K_ANCHOR) && !bar.scene.find(K_TITLE),"the center rail becomes the search field");
            SetWindowTextW(edit,L"hello world");
            bar.surface.save(L"native-search-rail.png");
            placeCaret(px(field?field->x+field->w-4:0,scale),false);
            check(model.selTo==11,"clicking past the text puts the caret at its end");
            placeCaret(px(field?field->x:0,scale),true);
            check(model.selFrom==0 && model.selTo==11,"dragging selects text");
            SendMessageW(edit,WM_CHAR,L'x',0);
            check(model.query==L"x" && model.selTo==1,"typing replaces the selection");
            RECT box{}, panel{}; GetWindowRect(edit,&box); GetWindowRect(fly.handle,&panel);
            check(box.bottom<=panel.top,"only the painted field shows");
        }
        check(IsWindowVisible(fly.handle) && IsWindowVisible(edit) && model.flow.panel==K_SEARCH,"first click opens native edit");
        SetWindowTextW(edit,L"12BarTestNoMatchesFFF");
        check(model.query==L"12BarTestNoMatchesFFF" && model.results.empty(),"native edit updates Blood results");
        check(passThrough(),"gap remains clickable with search open");
        RECT pos{}; GetWindowRect(fly.handle,&pos);
        HWND under=WindowFromPoint({area.left+2,pos.top+40});
        check(under!=fly.handle && under!=bar.handle,"search does not cover full monitor");
        SendMessageW(edit,WM_KEYDOWN,VK_ESCAPE,0);
        check(!IsWindowVisible(fly.handle) && fly.scene.count==0,"escape removes search and all hit regions");
        check(bar.scene.find(K_ANCHOR) && !bar.scene.find(K_EDIT) && bar.scene.find(K_SEARCH) && bar.scene.find(K_SEARCH)->w<=42,"search collapses to its icon");
        press(bar,K_ANCHOR);
        check(model.flow.panel==K_ANCHOR && IsWindowVisible(fly.handle),"launcher opens from center");
        {
            check(IsWindowVisible(edit) && fly.scene.find(K_SEND) && fly.scene.find(K_START) && fly.scene.find(K_WINDOWS),"center panel has its field and shortcuts");
            const int low=fly.scene.tiles[0].h;
            press(fly,K_SEND);
            check(model.chat.turns.empty(),"an empty question is not sent");
            SetWindowTextW(edit,L"How do I line these up?");
            press(fly,K_SEND);
            check(model.chat.asking && model.chat.turns.size()==2 && model.query.empty() && fly.scene.tiles[0].h>low,"a question joins the conversation");
            model.chat.asking=false;
            model.chat.turns.back().text=L"Snap one to each side.";
            model.chat.steps={{Step::Left,{}}};
            layoutFlyout(false);
            check(fly.scene.find(K_STEP) && fly.scene.find(K_COPY),"suggested steps are offered");
            fly.surface.save(L"native-center.png");
            {
                RECT panel{};
                GetWindowRect(fly.handle,&panel);
                DWORD affinity=1;
                const auto jpeg=takeScreen(MonitorFromWindow(fly.handle,MONITOR_DEFAULTTONEAREST),fly.handle);
                std::ofstream("screen.jpg",std::ios::binary).write(jpeg.data(),static_cast<std::streamsize>(jpeg.size()));
                check(jpeg.size()>5000 && jpeg.starts_with("\xFF\xD8\xFF"),"a question can take the screen along");
                check(GetWindowDisplayAffinity(fly.handle,&affinity) && affinity==WDA_NONE && IsWindowVisible(fly.handle),"the panel stays after its screenshot");
            }
            press(fly,K_COPY);
            check(model.chat.copied,"copy the last answer");
            press(fly,K_MODE+1);
            check(model.chat.mode==0 && model.chat.turns.back().who==3,"Dot explains itself until it is set up");
            {
                // One press of Send runs the whole Together round.
                auto& c=model.chat;
                c.mode=2;
                SetWindowTextW(edit,L"Which side is better?");
                press(fly,K_SEND);
                const auto before=c.turns.size();
                check(c.asking && c.stage==1 && c.turns.back().who==1,"Together starts with Instant");
                heard({AskNews::Done,L"The left.",L"Model",{}});
                check(c.asking && c.stage==2 && c.turns.size()==before+1 && c.turns.back().who==2 && c.draft==L"The left.","Dot checks without another click");
                heard({AskNews::Writing,{},{},L"Dot is thinking"});
                check(c.asking && c.progress==L"Dot is thinking","Dot's progress shows");
                heard({AskNews::Done,L"Mostly right.",L"Dot",{}});
                check(c.asking && c.stage==3 && c.turns.back().who==1 && c.check==L"Mostly right.","Instant finishes without another click");
                heard({AskNews::Done,L"Left, usually.",L"Model",{}});
                check(!c.asking && !c.stage && c.turns.back().text==L"Left, usually." && c.turns.size()==before+2,"a Together round ends with one answer");
                SetWindowTextW(edit,L"And now?");
                press(fly,K_SEND);
                heard({AskNews::Done,L"The right.",L"Model",{}});
                heard({AskNews::Failed,L"Dot is away.",{},{}});
                check(!c.asking && !c.stage && c.turns.back().who==3 && c.turns[c.turns.size()-2].text==L"The right.","the draft stays when Dot cannot check it");
                c.mode=0;
            }
            const bool shared=model.prefs.share;
            press(fly,K_SHARE);
            check(model.prefs.share!=shared && model.flow.panel==K_ANCHOR,"sharing can be turned off");
            press(fly,K_SHARE);
            press(fly,K_CLEAR);
            check(model.chat.turns.empty() && model.chat.steps.empty() && fly.scene.tiles[0].h==low,"clearing empties the panel");
        }
        SendMessageW(fly.handle,WM_KEYDOWN,VK_TAB,0);
        check(fly.key!=0,"keyboard navigation");
        press(bar,K_PROFILE);
        break;
    }
    case 2: {
        RECT r{}; GetWindowRect(fly.handle,&r);
        check(model.flow.panel==K_PROFILE && IsWindowVisible(fly.handle) && area.right-r.right<=px(16,panelScale),"profile hugs right edge");
        press(fly,K_SETTINGS);
        check(!IsWindowVisible(fly.handle) && IsWindowVisible(settings.handle),"settings is a separate framed window");
        press(settings,K_PAGE_SHELL);
        check(settings.scene.find(K_SHOW_APPS)!=nullptr,"settings section changes");
        check(settings.scene.find(K_AUTOSTART) && settings.scene.find(K_TASKBAR) && settings.scene.find(K_EDGE) && settings.scene.find(K_UPDATES),"desktop controls present");
        settings.surface.save(L"native-desktop.png");
        press(settings,K_PAGE_STYLE);
        for (int percent:{125,150,100}) {
            model.prefs.set(K_SCALE,percent);
            geometry(); recompute();
            auto e=bar.scene.find(K_ANCHOR);
            check(e && std::abs(px(e->x+e->w/2,scale)-(area.right-area.left)/2)<=2 && passThrough(),"scaled center and gap");
        }
        for (int tall:{36,64,44}) {
            model.prefs.set(K_HEIGHT,tall);
            geometry(); recompute();
            RECT box{}; GetWindowRect(bar.handle,&box);
            check(box.bottom-box.top==px(tall+18,scale) && passThrough(),"bar height follows its slider");
        }
        for (int edge:{120,0,14}) {
            model.prefs.set(K_EDGE,edge);
            geometry(); recompute();
            auto e=bar.scene.find(K_PROFILE);
            check(e && dip(area.right-area.left,scale)-e->x-e->w==edge,"bar keeps its distance from the screen edge");
        }
        check(settings.scene.find(K_HEIGHT) && settings.scene.find(K_MATERIAL) && settings.scene.find(K_START_ICON),"appearance controls present");
        settings.surface.save(L"native-settings.png");
        press(settings,K_THEME);
        check(model.prefs[K_THEME]==1,"theme state applied in memory");
        press(settings,K_EXIT_PANEL);
        check(!IsWindowVisible(settings.handle),"settings closes");
        press(bar,K_PROFILE); press(fly,K_TRAY);
        check(model.flow.panel==K_TRAY && fly.scene.find(K_VOLUME),"quick controls open");
        break;
    }
    case 3:
        dispatch(K_MEDIA);
        check(IsWindowVisible(fly.handle) && fly.scene.find(K_STATION),"media opens without starting playback");
        check(IsWindowVisible(edit) && GetParent(edit)==fly.handle,"link field is ready");
        SetWindowTextW(edit,L"file:///C:/Windows/notepad.exe");
        press(fly,K_ADD);
        check(model.prefs.stations.size()==1 && !model.linkNote.empty(),"only web links are accepted");
        SetWindowTextW(edit,L"youtube.com/watch?v=test");
        press(fly,K_ADD);
        check(model.prefs.stations.size()==2 && model.prefs.stations[1].url==L"https://youtube.com/watch?v=test" && model.query.empty(),"link added and field cleared");
        press(fly,K_STATION+1);
        check(model.prefs.station==1 && model.flow.panel==K_MEDIA && IsWindowVisible(fly.handle),"picking a link selects it and keeps the controls open");
        fly.surface.save(L"native-media.png");
        press(fly,K_REMOVE+1);
        check(model.prefs.stations.size()==1 && model.prefs.station==0 && !fly.scene.find(K_STATION+1),"link removed");
        press(fly,K_REMOVE);
        check(model.prefs.stations.empty() && fly.scene.find(K_EMPTY),"an empty list stays usable");
        dispatch(K_DISMISS);
        tb_step(&model.flow,1,K_ANCHOR,0,0);
        tb_step(&model.flow,1,K_ANCHOR,999,0);
        check(model.flow.panel==0,"dropdown remains closed until dwell completes");
        tb_step(&model.flow,1,K_ANCHOR,1,0);
        syncPanel(false);
        check(IsWindowVisible(fly.handle) && model.flow.passive && model.flow.panel==K_WINDOWS,"one-second passive window list");
        dispatch(K_DISMISS);
        press(bar,K_SEARCH);
        SetWindowTextW(edit,L"notepad");
        check(!model.results.empty() || GetUserDefaultUILanguage()!=0x0409,"native indexed search rerun");
        for (auto name:{L"Calculator",L"Settings"}) {
            SetWindowTextW(edit,name);
            check(!model.results.empty() && lower(model.results.front().title)==lower(name),"Store app is the first search result");
        }
        fly.surface.save(L"native-search.png");
        check(IsWindowVisible(fly.handle) && fly.scene.count && fly.key!=0,"reopened search accepts keyboard selection");
        dispatch(K_HIDE);
        check(!IsWindowVisible(bar.handle) && !IsWindowVisible(fly.handle) && !bar.scene.count && !fly.scene.count,"hidden bar and flyout are inert");
        dispatch(K_REVEAL);
        fullscreen=true; recompute();
        check(!IsWindowVisible(bar.handle),"bar yields to a fullscreen app");
        dispatch(K_SEARCH);
        check(IsWindowVisible(bar.handle) && IsWindowVisible(fly.handle) && model.flow.panel==K_SEARCH,"search opens over a fullscreen app");
        dispatch(K_DISMISS);
        break;
    case 4:
        dispatch(K_DISMISS);
        press(bar,K_SOUND);
        check(model.flow.panel==K_SOUND && IsWindowVisible(fly.handle),"sound opens its own panel");
        smokeWait=ticks();
        // What a tray program does: a flyout in the far corner of the screen.
        stray=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE|WS_EX_TOPMOST,L"STATIC",L"Smoke flyout",WS_POPUP,area.right-500,area.bottom-420,400,300,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        followPopup(GetCurrentProcessId(),area.right-300);
        ShowWindow(stray,SW_SHOWNOACTIVATE);
        break;
    case 5: {
        if (model.listed!=K_SOUND && ticks()-smokeWait<8000) { --smokeStage; break; }
        check(model.listed==K_SOUND,"Windows lists app volumes");
        log<<"Apps with a volume "<<model.sounds.size()<<std::endl;
        fly.surface.save(L"native-sound.png");
        const int before=model.sounds.empty()?0:model.sounds[0].level;
        if (!model.sounds.empty()) {
            model.sounds[0].muted=false;
            press(fly,K_SPEAKER);
            check(model.sounds[0].muted && model.flow.panel==K_SOUND,"an app's icon mutes it and the panel stays");
            press(fly,K_MIX);
            check(!model.sounds[0].muted && model.sounds[0].level>30 && model.sounds[0].level<70,"an app's slider sets its volume");
            model.sounds[0].level=before;
        }
        RECT box{}; GetWindowRect(stray,&box);
        check(box.top==area.top+barHeight() && box.left>area.left && box.right<=area.right,"a tray program's flyout moves under the bar");
        check((box.left+box.right)/2==std::min<LONG>(area.right-300,area.right-px(8,scale)-200),"and lines up with its icon");
        SetWindowPos(stray,nullptr,area.left+5,area.top+5,0,0,SWP_NOSIZE|SWP_NOZORDER|SWP_NOACTIVATE);
        dispatch(K_NETWORK);
        smokeWait=ticks();
        break;
    }
    case 6: {
        if (model.listed!=K_NETWORK && ticks()-smokeWait<8000) { --smokeStage; break; }
        RECT box{}; GetWindowRect(stray,&box);
        check(box.top==area.top+barHeight(),"it is kept there while open");
        DestroyWindow(stray);
        check(model.listed==K_NETWORK && fly.scene.find(K_FOLD) && fly.scene.find(K_FOLD+1),"Windows lists connections");
        log<<"Wired adapters "<<model.network.wired.size()<<", Wi-Fi state "<<model.network.wifi<<", networks "<<model.network.networks.size()<<", rail icon kind "<<model.link.kind<<std::endl;
        fly.surface.save(L"native-network.png");
        press(fly,K_FOLD);
        check(model.flow.panel==K_NETWORK && !fly.scene.find(K_LINE),"Ethernet list folds");
        press(fly,K_FOLD);
        dispatch(K_DISMISS);
        break;
    }
    case 7:
        check(!popup.hook,"a closed flyout is let go");
        [[fallthrough]];
    default:
        check(IsWindowVisible(bar.handle) && passThrough() && !model.flow.panel,"restored hit map");
        check(blood_last_trap_code()==0,"no runtime trap");
        log<<"Failures "<<failed<<std::endl;
        PostQuitMessage(failed?7:0);
        break;
    }
}
