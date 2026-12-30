#include "stream.hpp"
#include "features.hpp"
#include "update.hpp"
#include "pace.hpp"
#include "tray.hpp"
#include "ask.hpp"
#include "surface.hpp"
#include <thread>

static Model example(bool dark) {
    Model m;
    m.fixture=true;
    m.prefs.defaults();
    m.prefs.set(K_THEME,dark?2:1);
    m.dark=dark;
    m.user=L"Alex Morgan"; m.initials=L"AM";
    m.time=L"5:12 PM"; m.date=L"Dec 29"; m.weekday=L"Tue";
    m.sound={64,false};
    m.link=dark?Link{Link::Ethernet,true,0,L"Ethernet"}:Link{Link::Wifi,true,3,L"Harbour"};
    m.output=L"Speakers";
    const auto sounds=[](const wchar_t* key,const wchar_t* title,const wchar_t* path,int level,bool muted,bool active) {
        return AppSound{key,{title,path,path,nullptr,0,Source::Program},level,muted,active};
    };
    m.sounds={sounds(L"a",L"File Explorer",L"C:\\Windows\\explorer.exe",100,false,false),sounds(L"b",L"Notepad",L"C:\\Windows\\System32\\notepad.exe",45,false,true),
        sounds(L"c",L"A program with a rather long descriptive name",L"C:\\Windows\\System32\\mspaint.exe",70,true,false),sounds(L"*system",L"System sounds",L"",30,false,false)};
    m.network.wifi=NetworkInfo::Ready;
    m.network.wired={{L"Ethernet",L"Connected  ·  1 Gbps  ·  192.168.1.20",true},{L"Ethernet 2",L"Not connected",false}};
    const auto wifi=[](const wchar_t* name,int bars,bool secured,bool saved,bool connected) {
        WifiNet n; n.name=name; for (auto* c=name;*c;++c) n.ssid.push_back(static_cast<BYTE>(*c)); n.profile=saved?name:L""; n.bars=bars; n.secured=secured; n.connected=connected; return n;
    };
    m.network.networks={wifi(L"Harbour",3,true,true,!dark),wifi(L"Harbour 5G",4,true,true,false),wifi(L"Neighbour with a very long network name",2,true,false,false),wifi(L"Cafe guest",1,false,false,false)};
    m.listed=K_SOUND;
    m.chat.app=L"File Explorer"; m.chat.selection=L"Quarterly notes.docx"; m.chat.model=L"GPT-6 Luna";
    m.prefs.dot=L"C:\\Dot\\run_dot.py";
    m.chat.turns={{0,L"What is a good way to sort this folder?"},{1,L"Group by year first, then by project. Dated names such as 2026-12-30 sort correctly on their own, so you can drop the extra folders for months.\n\nI can put the window beside your notes if that helps."},
        {0,L"Yes, on the left"},{1,L"Click below to move it."}};
    m.chat.steps={{Step::Left,{}},{Step::Open,L"Notepad"}};
    m.chat.asking=!dark; m.chat.since=0; m.chat.progress=L"Instant is answering";
    wchar_t dir[MAX_PATH]{};
    GetWindowsDirectoryW(dir,MAX_PATH);
    const fs::path root(dir);
    auto item=[&](const wchar_t* text,const wchar_t* path,Source type) {
        auto file=(root/path).make_preferred().wstring();
        return Target{text,file,file,nullptr,0,type};
    };
    m.active=item(L"Documents – File Explorer",L"explorer.exe",Source::Window);
    m.chat.subject=m.active;
    m.links.pinned={
        item(L"Notepad",L"system32/notepad.exe",Source::Pinned),
        item(L"Terminal",L"system32/cmd.exe",Source::Pinned),
        item(L"Calculator",L"system32/calc.exe",Source::Pinned),
        item(L"Settings",L"system32/control.exe",Source::Pinned)
    };
    m.rebuildPins();
    m.running={
        item(L"Sketch – Paint",L"system32/mspaint.exe",Source::Window),
        item(L"System settings",L"system32/control.exe",Source::Window),
        item(L"Notes – Notepad",L"system32/notepad.exe",Source::Window),
        item(L"Task Manager",L"system32/Taskmgr.exe",Source::Window),
        item(L"Display",L"system32/desk.cpl",Source::Window)
    };
    m.running[1].minimized=true;
    const LPCWSTR faces[]={IDI_INFORMATION,IDI_WARNING,IDI_SHIELD,IDI_QUESTION,IDI_ERROR,IDI_APPLICATION};
    for (unsigned i=0;i<14;++i) {
        TrayIcon icon;
        icon.token=i+1; icon.key=L"app"+std::to_wstring(i)+L".exe|1"; icon.tip=L"App "+std::to_wstring(i);
        icon.image=decodeIcon(LoadIconW(nullptr,faces[i%6]));
        m.prefs.icons.emplace_back(icon.key,i<6);
        m.tray.push_back(std::move(icon));
    }
    m.arrangeTray();
    m.prefs.stations.push_back({L"https://www.youtube.com/watch?v=abc",L"Tavern music for a long evening of questing"});
    m.prefs.stations.push_back({L"https://radio.example.com/ambient",L""});
    m.prefs.station=1;
    m.media={L"World of Warcraft",L"Saved stream",false,true,false,425};
    return m;
}

int verify() {
    std::ofstream report(L"verification.txt");
    auto check=[&](bool value,const char* op){
        if (!value) { report<<"FAILED "<<op<<", Blood trap "<<blood_last_trap_code()<<std::endl; throw std::runtime_error(op); }
    };
    int frames=0, hits=0, panels=0;
    for (bool dark:{false,true}) {
        auto m=example(dark);
        Scene bar, fly;
        const int title=measureTitle(m);
        for (int w:{240,320,390,480,640,800,960,1024,1280,1366,1536,1920,2560,3840,5120}) {
            for (double dpi:{1.,1.25,1.5,2.}) {
                for (int offset:{-300,0,300}) {
                    m.prefs.set(K_OFFSET_X,offset);
                    bar.layout(m.view(w,1080,title));
                    check(bar.count>0 && !blood_last_trap_code(),"Blood layout");
                    auto center=bar.find(K_ANCHOR);
                    check(center && (offset!=0 || center->x+center->w/2==w/2),"fixed center");
                    for (size_t i=0;i<bar.count;++i) {
                        const auto& e=bar.tiles[i];
                        if (e.id<=0) continue;
                        int x=dip(px(e.x+e.w/2,dpi),dpi), y=dip(px(e.y+e.h/2,dpi),dpi);
                        check(bar.hit(x,y)==e.id,"pixel to target round trip");
                        ++hits;
                    }
                    if (offset==0) {
                        Surface surface;
                        surface.begin(px(w,dpi),px(62,dpi),dpi);
                        paint(surface,bar,m,0);
                        check(surface.alpha(px(w/2,dpi),px(31,dpi))>100,"painted center");
                        check(surface.horizontalContrast(*center)>40,"real center icon has detail over the plate");
                        for (int x=0;x<surface.pixelWidth();x+=7) {
                            check(surface.alpha(x,0)==0 && surface.alpha(x,surface.pixelHeight()-1)==0,"unclipped transparent envelope");
                        }
                        check(surface.alpha(0,px(31,dpi))==0,"edge is transparent");
                        ++frames;
                    }
                }
            }
        }
        report<<"PASS "<<(dark?"dark":"light")<<" frame and pointer coverage"<<std::endl;
        m.prefs.set(K_OFFSET_X,0);
        for (int id:{K_SEARCH,K_WINDOWS,K_PINS,K_ANCHOR,K_PROFILE,K_TRAY,K_MEDIA,K_SOUND,K_NETWORK,K_SETTINGS}) {
            tb_event(&m.flow,1,id,0);
            m.search();
            for (int w:{390,800,1366,1920}) {
                int width=id==K_SETTINGS?settingsWidth:w;
                bar.layout(m.view(w,768,title));
                if (id==K_TRAY) m.flow.page=static_cast<int>(std::count_if(bar.tiles.begin(),bar.tiles.begin()+static_cast<ptrdiff_t>(bar.count),[](const Tile& t){return t.id>=K_ICON;}));
                fly.popup(m.flow,width,settingsHeight,w/2,panelTotal(m));
                check(fly.count>1 && fly.tiles[0].w+fly.tiles[0].arg<=width,"panel screen bounds");
                for (size_t i=1;i<fly.count;++i) {
                    auto& e=fly.tiles[i];
                    if (e.id>0) check(fly.hit(e.x+e.w/2,e.y+e.h/2)==e.id,"panel hit");
                }
                ++panels;
                if (w==1366) {
                    Surface proof;
                    if (id==K_SETTINGS) {
                        proof.begin(width,settingsHeight,1.);
                        paint(proof,fly,m,id);
                    } else {
                        bar.layout(m.view(w,768,title));
                        paintFixture(proof,bar,&fly,m,w,fly.tiles[0].h+84,1.);
                    }
                    proof.save(fs::path((dark?L"dark-":L"light-")+std::to_wstring(id)+L".png"));
                }
            }
            tb_event(&m.flow,1,K_DISMISS,0);
        }
        for (int w:{390,1024,1536,1920,3840}) {
            Surface proof;
            bar.layout(m.view(w,1080,title));
            paintFixture(proof,bar,nullptr,m,w,62,1.);
            proof.save(fs::path((dark?L"dark-rail-":L"light-rail-")+std::to_wstring(w)+L".png"));
        }
        // Animation repaints single tiles. The result must equal a full frame.
        for (double dpi:{1.,1.25,1.5,1.75,2.}) {
            bar.layout(m.view(1536,1080,title));
            Surface moving, whole;
            const int w=px(1536,dpi), h=px(62,dpi);
            moving.begin(w,h,dpi); paint(moving,bar,m,0);
            for (size_t i=0;i<bar.count;++i) {
                const auto e=bar.tiles[i];
                if (e.id<=0) continue;
                for (float phase:{.4f,1.f}) {
                    m.hover=e.id; m.phase=phase; m.flow.elapsed=600;
                    const RECT area{px(e.x-2,dpi),0,px(e.x+e.w+2,dpi),h};
                    moving.begin(w,h,dpi,&area); paint(moving,bar,m,0);
                    whole.begin(w,h,dpi); paint(whole,bar,m,0);
                    check(moving.same(whole),"partial frame equals a full frame");
                }
                m.hover=0; m.flow.elapsed=0;
                const RECT area{px(e.x-2,dpi),0,px(e.x+e.w+2,dpi),h};
                moving.begin(w,h,dpi,&area); paint(moving,bar,m,0);
            }
        }
        m.phase=1.f;
        report<<"PASS "<<(dark?"dark":"light")<<" partial frames match full frames"<<std::endl;
        // Every height, distance and scale keeps clicks on what is painted.
        int sizes=0;
        for (int tall:{36,44,52,64}) for (int edge:{0,14,240}) for (double dpi:{1.,1.25,2.}) for (int w:{390,1536,3840}) {
            m.prefs.set(K_HEIGHT,tall); m.prefs.set(K_EDGE,edge);
            bar.layout(m.view(w,1080,title));
            check(bar.count>0 && !blood_last_trap_code(),"sized rail");
            Surface sized;
            const int high=px(tall+18,dpi);
            sized.begin(px(w,dpi),high,dpi); paint(sized,bar,m,0);
            const auto* icon=bar.find(K_ANCHOR);
            check(icon!=nullptr,"sized center");
            check(sized.alpha(px(icon->x+icon->w/2,dpi),high/2)>100,"sized center is painted");
            for (int x=0;x<sized.pixelWidth();x+=7) check(sized.alpha(x,0)==0 && sized.alpha(x,high-1)==0,"sized rail is not cut off");
            for (size_t i=0;i<bar.count;++i) if (bar.tiles[i].id>0)
                check(sized.alpha(px(bar.tiles[i].x+bar.tiles[i].w/2,dpi),high/2)>0,"sized target is painted");
            ++sizes;
        }
        // A movement ends on exactly the pixels a still rail has.
        m.prefs.set(K_HEIGHT,44); m.prefs.set(K_EDGE,14);
        bar.layout(m.view(1536,1080,title));
        {
            Surface still, ended;
            still.begin(1536,62,1.); paint(still,bar,m,0);
            for (size_t i=0;i<bar.count;++i) { const auto& e=bar.tiles[i];
                bar.shown[i]={static_cast<float>(e.x),static_cast<float>(e.y),static_cast<float>(e.x+e.w),static_cast<float>(e.y+e.h)}; }
            bar.moving=true; ended.begin(1536,62,1.); paint(ended,bar,m,0); bar.moving=false;
            check(still.same(ended),"movement ends in place");
        }
        report<<"PASS "<<(dark?"dark ":"light ")<<sizes<<" height, distance and scale combinations"<<std::endl;
        // Real wallpaper, so the proof images show the material.
        const RECT whole{0,0,GetSystemMetrics(SM_CXSCREEN),GetSystemMetrics(SM_CYSCREEN)};
        setBackdrop(readBackdrop(whole,dark));
        m.mica={0,0,1536,864};
        for (int tall:{36,44,64}) {
            m.prefs.set(K_HEIGHT,tall);
            for (int style=0;style<=4;++style) {
                if (style && tall!=44) continue;
                m.prefs.set(K_START_ICON,style);
                bar.layout(m.view(1536,1080,title));
                Surface proof;
                paintFixture(proof,bar,nullptr,m,1536,tall+18,1.);
                proof.save(fs::path((dark?L"dark-mica-":L"light-mica-")+std::to_wstring(tall)+L"-"+std::to_wstring(style)+L".png"));
            }
        }
        m.prefs.set(K_HEIGHT,44); m.prefs.set(K_START_ICON,0); m.mica={};
        setBackdrop({});
        m.active=Target{};
        bar.layout(m.view(1536,1080,0));
        check(!bar.find(K_TITLE) && bar.find(K_ANCHOR),"resting state");
        Surface idle;
        paintFixture(idle,bar,nullptr,m,1536,62,1.);
        idle.save(fs::path(dark?L"dark-rest.png":L"light-rest.png"));
        check(bar.find(K_SEARCH)->w>200 && bar.find(K_SEARCH)->x==768-150 && bar.find(K_ANCHOR)->arg<0,"idle search bar");
        m.prefs.set(K_IDLE_SEARCH,0);
        bar.layout(m.view(1536,1080,0));
        check(bar.find(K_SEARCH)->w<=42 && bar.find(K_ANCHOR)->x+bar.find(K_ANCHOR)->w/2==768,"idle Start icon");
        m.prefs.set(K_IDLE_SEARCH,1);
        m.flow.panel=K_SEARCH;
        m.query=L"notepad"; m.search();
        check(!m.results.empty() && m.results.front().title==L"Notepad","exact text beats contained text");
        m.query=L"no_result_96A"; m.search();
        check(m.results.empty(),"no phantom result");
        auto pinned=m.pins[0];
        m.togglePin(pinned);
        check(!m.isPinned(pinned),"unpin snapshot");
        m.togglePin(pinned);
        check(m.isPinned(pinned),"pin snapshot");
        m.prefs.share=dark;
        m.prefs.set(K_OFFSET_X,-107);
        const auto path=fs::current_path()/(dark?L"dark-preferences.txt":L"light-preferences.txt");
        check(m.prefs.write(path),"save preferences");
        Options stored;
        stored.read(path);
        check(stored.values==m.prefs.values && stored.favorites==m.prefs.favorites && stored.removed==m.prefs.removed && stored.stations==m.prefs.stations && stored.station==1 && stored.share==dark,"settings round trip");
        check(!blood_last_trap_code(),"no Blood trap");
    }
    {
        // Clicking around rearranges the rail. In no frame of any change, or of
        // one that interrupts another, may two icons lie on top of each other.
        auto m=example(true);
        const auto windows=m.running;
        const auto front=m.active;
        vector<Scene> states;
        vector<Model> models;
        auto add=[&](int width,int title) { Scene s; s.layout(m,width,1080,title); states.push_back(s); models.push_back(m); };
        for (int width:{800,1366,3840}) for (size_t apps:{0,1,2,5}) for (int kind=0;kind<8;++kind) {
            m.running.assign(windows.begin(),windows.begin()+static_cast<ptrdiff_t>(apps));
            // The last three have a pinned app in front, and what was in front before it comes next.
            m.active=kind<2?front:kind<5?Target{}:m.pins[kind==5?0:kind==6?2:3];
            if (kind>4) m.running.insert(m.running.begin(),front);
            if (kind==7 && apps>1) std::rotate(m.running.begin(),m.running.begin()+2,m.running.begin()+3);
            m.prefs.set(K_FOLLOW,1);
            m.arrangePins();
            m.prefs.set(K_IDLE_SEARCH,kind==3?0:1);
            m.flow.panel=kind==4?K_SEARCH:0;
            add(width,kind==0?120:kind==1?380:kind<5?0:200);
            for (size_t i=0;i<states.back().count;++i) if (const int id=states.back().tiles[i].id; id>=K_PIN && id<K_APP)
                check(m.target(id) && !sameApp(*m.target(id),m.active),"the app in front is not also a pin");
        }
        auto stacked=[](const Scene& s) {
            auto icon=[&](size_t i){ const int id=s.tiles[i].id; return id>0 && id!=K_EDIT && id!=K_DISMISS && !s.waiting[i]; };
            for (size_t i=0;i<s.count;++i) for (size_t j=i+1;j<s.count;++j) if (icon(i) && icon(j) &&
                std::min(s.shown[i].right,s.shown[j].right)-std::max(s.shown[i].left,s.shown[j].left)>7) return true;
            return false;
        };
        auto ease=[](float t){ return 1-(1-t)*(1-t)*(1-t); };
        int changes=0;
        for (size_t a=0;a<states.size();++a) for (size_t b=0;b<states.size();++b) {
            if (a/32!=b/32) continue;  // only within one width
            Scene now=states[b];
            now.glide(states[a]);
            if (!now.moving) continue;
            ++changes;
            for (int step=0;step<=16;++step) {
                now.mix(ease(static_cast<float>(step)/16.f));
                check(!stacked(now),"icons stay apart while the rail changes");
                if (step%5!=2) continue;
                Scene turned=states[(b+7)%32+b/32*32];
                turned.glide(now);
                for (int more=0;turned.moving && more<=8;++more) {
                    turned.mix(ease(static_cast<float>(more)/8.f));
                    check(!stacked(turned),"icons stay apart when a change interrupts another");
                }
            }
            check(std::none_of(now.waiting.begin(),now.waiting.begin()+static_cast<ptrdiff_t>(now.count),[](bool w){return w;}),"every icon has arrived");
        }
        check(changes>200,"rail changes covered");
        // Proof images: an app comes to the front, and the desktop does.
        for (const auto [name,a,b]:{std::tuple{L"dark-glide-focus.png",size_t{64+18},size_t{64+16}},std::tuple{L"dark-glide-rest.png",size_t{64+16},size_t{64+18+8}},
            std::tuple{L"dark-glide-pinned.png",size_t{64+16},size_t{64+16+5}},std::tuple{L"dark-glide-next-pin.png",size_t{64+16+7},size_t{64+16+5}},std::tuple{L"dark-glide-unpinned.png",size_t{64+16+5},size_t{64+16}}}) {
            Scene now=states[b];
            now.glide(states[a]);
            Surface strip;
            strip.begin(1100,8*62,1.);
            Canvas c(strip,models[b]);
            c.shown=&now;
            c.gradient(rect(0,0,1100,8*62),0,color(0x18235c),color(0x32539d),true);
            for (int step=0;step<8;++step) {
                now.mix(ease(static_cast<float>(step)/7.f));
                strip.rt->SetTransform(D2D1::Matrix3x2F::Translation(550.f-1920.f,static_cast<float>(step)*62.f));
                for (size_t i=0;i<now.count;++i) if (!now.waiting[i]) c.rail(now.tiles[i]);
            }
            strip.rt->SetTransform(D2D1::Matrix3x2F::Identity());
            strip.finish();
            strip.save(name);
        }
        report<<"PASS "<<changes<<" rail changes without stacked icons"<<std::endl;
    }
    {
        auto m=example(true);
        auto shown=[&]{ return std::count_if(m.tray.begin(),m.tray.end(),[](const TrayIcon& t){return t.shown;}); };
        check(shown()==6 && m.tray.size()==14,"remembered rail icons");
        check(m.moveIcon(10,true,2) && m.tray[2].token==10 && shown()==7,"dropdown icon joins the rail where dropped");
        check(!m.moveIcon(10,true,2),"dropping in place changes nothing");
        check(m.moveIcon(1,true,99) && m.tray[6].token==1,"rail icons reorder");
        check(m.moveIcon(2,false,0) && m.tray[6].token==2 && !m.tray[6].shown,"rail icon goes to the dropdown");
        vector<unsigned> order;
        for (auto& t:m.tray) order.push_back(t.token);
        const auto file=fs::current_path()/L"tray-preferences.txt";
        check(m.prefs.write(file),"save tray order");
        m.prefs.read(file);
        std::reverse(m.tray.begin(),m.tray.end());
        m.arrangeTray();
        for (size_t i=0;i<order.size();++i) check(m.tray[i].token==order[i],"tray order survives a restart");
        report<<"PASS tray icon moves and remembered order"<<std::endl;
    }
    {
        auto m=example(true);
        TrayIcon icon;
        icon.token=50; icon.key=L"dimmernative.exe|1"; icon.tip=L"Dimmer";
        m.prefs.icons.emplace(m.prefs.icons.begin(),icon.key,true);
        m.tray.push_back(std::move(icon));
        m.arrangeTray();
        check(!m.dimmer && m.tray.size()==15 && m.tray[0].token==50,"without a Display slot Dimmer is an ordinary icon");
        m.displaySlot=true; m.arrangeTray();
        check(m.dimmer && m.tray.size()==14 && m.railIcon(K_DISPLAY)->token==50 && m.describe(K_DISPLAY)==L"Dimmer","Dimmer replaces the Display shortcut");
        check(!m.icon(K_DISPLAY),"Quick settings keeps Windows display settings");
        m.displaySlot=false; m.arrangeTray();
        check(!m.dimmer && m.tray.size()==15 && m.tray[0].token==50,"Dimmer returns to its remembered place");
        report<<"PASS Dimmer in the Display slot"<<std::endl;
    }
    {
        // The same bytes Shell_NotifyIcon sends, to a tray with a private name.
        const wchar_t name[]=L"12Bar.Blood.TestTray";
        HWND owner=CreateWindowExW(0,L"STATIC",nullptr,0,0,0,0,0,HWND_MESSAGE,nullptr,GetModuleHandleW(nullptr),nullptr);
        check(owner && startTray(owner,name),"private tray");
        const HWND host=FindWindowW(name,nullptr);
        check(host!=nullptr,"tray can be found by name");
        vector<DWORD> wire(241);
        auto send=[&](DWORD command,DWORD id,DWORD flags,HICON icon,const wchar_t* tip,DWORD state=0,DWORD version=0) {
            std::fill(wire.begin(),wire.end(),0u);
            wire[0]=0x34753423; wire[1]=command; wire[2]=956;
            wire[3]=static_cast<DWORD>(reinterpret_cast<uintptr_t>(owner)); wire[4]=id; wire[5]=flags; wire[6]=WM_APP+50;
            wire[7]=static_cast<DWORD>(reinterpret_cast<uintptr_t>(icon));
            wcscpy_s(reinterpret_cast<wchar_t*>(&wire[8]),128,tip);
            wire[72]=state; wire[73]=NIS_HIDDEN; wire[202]=version;
            COPYDATASTRUCT data{1,964,wire.data()};
            return SendMessageW(host,WM_COPYDATA,0,reinterpret_cast<LPARAM>(&data));
        };
        const HICON face=LoadIconW(nullptr,IDI_SHIELD);
        Model m; m.prefs.defaults();
        check(send(NIM_ADD,7,NIF_MESSAGE|NIF_ICON|NIF_TIP,face,L"First")==TRUE,"icon accepted");
        check(send(NIM_ADD,8,NIF_MESSAGE|NIF_ICON|NIF_TIP,face,L"Second")==TRUE && readTray(m) && m.tray.size()==2,"icons listed");
        check(m.tray[0].image && m.tray[0].tip==L"First" && m.tray[0].id==7 && m.tray[0].pid==GetCurrentProcessId(),"icon picture, name and owner");
        check(send(NIM_MODIFY,7,NIF_TIP,nullptr,L"Renamed")==TRUE && !readTray(m) && m.tray[0].tip==L"Renamed" && m.tray[0].image,"a new name keeps the picture");
        check(send(NIM_SETVERSION,7,0,nullptr,L"",0,4)==TRUE,"version accepted");
        readTray(m);
        check(m.tray[0].version==4,"version stored");
        placeTray({{m.tray[0].token,RECT{100,20,132,52}}},RECT{40,20,76,52});
        DWORD query[10]{0x34753423,1,40,0,wire[3],7};
        COPYDATASTRUCT ask{3,sizeof(query),query};
        check(SendMessageW(host,WM_COPYDATA,0,reinterpret_cast<LPARAM>(&ask))==MAKELPARAM(100,20),"programs can locate a rail icon");
        query[5]=8;
        check(SendMessageW(host,WM_COPYDATA,0,reinterpret_cast<LPARAM>(&ask))==MAKELPARAM(40,20),"a tucked icon is at the arrow");
        check(send(NIM_MODIFY,8,NIF_STATE,nullptr,L"",NIS_HIDDEN)==TRUE && readTray(m) && m.tray.size()==1,"hidden icon leaves");
        check(send(NIM_MODIFY,8,NIF_STATE,nullptr,L"",0)==TRUE && readTray(m) && m.tray.size()==2,"hidden icon returns");
        check(send(NIM_DELETE,8,0,nullptr,L"")==TRUE && readTray(m) && m.tray.size()==1,"icon removed");
        ask.cbData=6; SendMessageW(host,WM_COPYDATA,0,reinterpret_cast<LPARAM>(&ask));
        COPYDATASTRUCT torn{1,20,wire.data()}; SendMessageW(host,WM_COPYDATA,0,reinterpret_cast<LPARAM>(&torn));
        check(IsWindow(host)!=FALSE,"short messages are ignored");
        DestroyWindow(owner);
        check(readTray(m) && m.tray.empty(),"icons of a closed program leave");
        stopTray();
        check(!IsWindow(host),"tray closes");
        report<<"PASS notification area protocol"<<std::endl;
    }
    auto link=[](const wchar_t* name,const wchar_t* exe,const wchar_t* args,const wchar_t* app) {
        Target t{name,wstring(L"C:\\Links\\")+name+L".lnk",exe,nullptr,0,Source::Pinned};
        t.args=args; t.app=app; return t;
    };
    auto window=[](const wchar_t* title,const wchar_t* exe,const wchar_t* app) {
        Target t{title,exe,exe,GetDesktopWindow(),1,Source::Window};
        t.app=app; if (t.distinct()) t.path=wstring(L"shell:AppsFolder\\")+app; return t;
    };
    constexpr wchar_t shellExe[]=L"C:\\Windows\\explorer.exe", web[]=L"C:\\Web\\msedge.exe", host[]=L"C:\\Windows\\System32\\ApplicationFrameHost.exe";
    Model identity;
    identity.prefs.defaults();
    identity.links.pinned={link(L"Files",shellExe,L"",L"Microsoft.Windows.Explorer"),link(L"Logs",L"C:\\Windows\\System32\\cmd.exe",L"/k logs",L""),
        link(L"Build",L"C:\\Windows\\System32\\cmd.exe",L"/k build",L""),link(L"Edge",web,L"",L"MSEdge")};
    identity.rebuildPins();
    check(identity.pins.size()==4,"shortcuts sharing a program stay separate");
    check(sameApp(identity.pins[0],window(L"Documents",L"C:\\WINDOWS\\Explorer.EXE",L"")),"Explorer pin finds its window");
    check(sameApp(identity.pins[3],window(L"Page",web,L"MSEdge.UserData.Profile1")),"browser pin finds a profile window");
    check(!sameApp(identity.pins[3],window(L"Mail",web,L"MSEdge._crx_abc")),"web app is not its browser");
    check(!sameApp(window(L"Calculator",host,L"Calc!App"),window(L"Settings",host,L"Settings!App")),"Store apps stay separate");
    auto store=window(L"Calculator",host,L"Calc!App");
    identity.togglePin(store);
    check(identity.isPinned(store) && identity.pins.size()==5,"pin a Store app");
    check(identity.prefs.write(fs::current_path()/L"store-preferences.txt"),"save Store pin");
    Options reread; reread.read(fs::current_path()/L"store-preferences.txt");
    check(reread.favorites==identity.prefs.favorites,"Store pin survives a restart");
    identity.togglePin(store);
    check(!identity.isPinned(store),"unpin a Store app");
    {
        // The taskbar's shortcut to an installed web app only names it.
        auto pin=link(L"Chat",shellExe,L"shell:AppsFolder\\chat.example-1_abc!App",L"");
        resolveAppLink(pin);
        check(pin.path==L"shell:AppsFolder\\chat.example-1_abc!App" && pin.exe.empty() && pin.args.empty() && pin.title==L"Chat","web app shortcut becomes its app");
        auto plain=link(L"Files",shellExe,L"C:\\Work",L"");
        resolveAppLink(plain);
        check(plain.exe==shellExe && plain.args==L"C:\\Work","other Explorer shortcuts are left alone");
        Model apps;
        apps.prefs.defaults(); apps.prefs.set(K_FOLLOW,1);
        apps.prefs.favorites={pin.path};
        apps.links.pinned={link(L"Edge",web,L"--profile-directory=Default",L"MSEdge"),pin};
        apps.rebuildPins();
        check(apps.pins.size()==2 && apps.pins[0].title==L"Chat","a web app pinned twice shows once");
        auto front=[&] { apps.arrangePins(); return apps.opened.empty()?-1:apps.opened[0]; };
        apps.active=window(L"Chat",web,L"chat.example-1_abc!App");
        check(front()==0,"web app window belongs to its pin");
        apps.active=window(L"News",web,L"MSEdge");
        check(front()==1,"browser window belongs to the browser");
        apps.active=window(L"Other",web,L"other.example-2_abc!App");
        check(front()==-1,"another web app belongs to neither");
        apps.togglePin(pin);
        check(apps.pins.size()==1,"unpinning removes both copies");
    }
    {
        // Pins leave for the right while they are open. The app in front is
        // first and the others follow, the last used one nearest.
        Model m;
        m.prefs.defaults(); m.prefs.set(K_FOLLOW,1);
        m.links.pinned={link(L"One",L"C:\\One.exe",L"",L""),link(L"Two",L"C:\\Two.exe",L"",L""),link(L"Three",L"C:\\Three.exe",L"",L"")};
        m.rebuildPins();
        auto open=[&](int n,const wchar_t* title,const wchar_t* exe) { auto t=window(title,exe,L""); t.hwnd=reinterpret_cast<HWND>(static_cast<INT_PTR>(n)); return t; };
        const auto one=open(1000001,L"One",L"C:\\One.exe"), two=open(1000002,L"Two",L"C:\\Two.exe"), other=open(1000003,L"Other",L"C:\\Other.exe");
        auto rail=[&] {
            wstring out;
            const auto v=m.view(1920,1080,100);
            for (int i=0;i<v.pins;++i) out+=m.target(K_PIN+i)->title+L" ";
            out+=L"| "+m.active.title+L" |";
            for (int i=0;i<v.apps;++i) out+=L" "+m.target(K_APP+i)->title;
            return out;
        };
        check(rail()==L"One Two Three |  |","closed pins rest on the left");
        m.applyWindows({two,other},two.hwnd);
        check(rail()==L"One Three | Two | Other","an open pin moves to the front");
        m.applyWindows({one,two,other},one.hwnd);
        check(rail()==L"Three | One | Two Other","the one before it comes next");
        m.applyWindows({other,one,two},other.hwnd);
        check(rail()==L"Three | Other | One Two","last used order");
        auto tucked=one; tucked.minimized=true;
        m.applyWindows({other,two,tucked},other.hwnd);
        check(rail()==L"Three | Other | One Two","minimizing keeps its place in the order");
        m.applyWindows({two,other,tucked},nullptr);
        check(rail()==L"Three |  | Other One Two","the desktop in front changes no order");
        m.applyWindows({other,two},other.hwnd);
        check(rail()==L"One Three | Other | Two","a closed app's pin returns to its place");
        m.prefs.set(K_FOLLOW,0); m.arrangePins();
        check(rail()==L"One Two Three | Other | Two","every pin stays when this is off");
        m.prefs.set(K_FOLLOW,1); m.prefs.set(K_SHOW_APPS,0); m.arrangePins();
        check(rail()==L"One Two Three | Other |","pins stay when open apps are not shown");
        report<<"PASS open pins and last used order"<<std::endl;
    }
    report<<"PASS app identity, shared programs and Store pins"<<std::endl;
    {
        // A site's window that is slow to answer must not pass for its browser.
        ComPtr<IWICImagingFactory> factory;
        check(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))),"icon factory");
        HWND site=CreateWindowExW(0,L"STATIC",L"Site",WS_OVERLAPPED,0,0,10,10,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        SendMessageW(site,WM_SETICON,ICON_BIG,reinterpret_cast<LPARAM>(LoadIconW(nullptr,IDI_SHIELD)));
        Target t{L"Site",web,web,site,GetCurrentProcessId(),Source::Window};
        bool guess=false;
        check(readIcon(factory.Get(),t,&guess) && !guess,"a window's own icon is certain");
        std::thread([&] { readIcon(factory.Get(),t,&guess); }).join();  // this thread is busy, so nobody answers
        check(guess,"no answer is marked as a guess");
        DestroyWindow(site);
        check(isBrowser(L"C:\\Web\\MSEdge.exe") && isBrowser(L"C:\\Web\\chrome.exe") && !isBrowser(L"C:\\Web\\msedgewebview2.exe"),"browsers are recognised");
        report<<"PASS site icons"<<std::endl;
    }
    {
        // No monitor has this handle, so this is the timer used for displays
        // that cannot report a refresh.
        VBlank blind;
        blind.open(nullptr);
        const double from=clockMs();
        for (int i=0;i<20;++i) blind.wait();
        const double spent=clockMs()-from;
        check(blind.lost() && spent>250 && spent<1500,"fallback clock neither spins nor stalls");

        HWND sink=CreateWindowExW(0,L"STATIC",nullptr,0,0,0,0,0,HWND_MESSAGE,nullptr,GetModuleHandleW(nullptr),nullptr);
        check(sink!=nullptr,"clock test window");
        const POINT origin{};
        Pacer pacer;
        pacer.follow(MonitorFromPoint(origin,MONITOR_DEFAULTTOPRIMARY),false);
        pacer.start(sink,wmFrame);
        auto count=[&](double ms,bool answer) {
            int seen=0;
            MSG msg{};
            for (const double until=clockMs()+ms;clockMs()<until;Sleep(1))
                while (PeekMessageW(&msg,sink,wmFrame,wmFrame,PM_REMOVE)) { ++seen; if (answer) pacer.handled(); }
            return seen;
        };
        check(count(100,true)==0,"no ticks before motion");
        pacer.run();
        check(count(400,true)>5,"ticks while moving");
        check(count(200,false)<=1,"an unanswered tick is not repeated");
        pacer.rest(); pacer.handled();
        count(50,true);
        check(count(150,true)==0,"no ticks at rest");
        pacer.run();
        const double closing=clockMs();
        pacer.stop();
        check(clockMs()-closing<1000,"clock stops promptly");
        DestroyWindow(sink);
        report<<"PASS animation clock cadence, coalescing, rest and shutdown"<<std::endl;
    }
    {
        check(webLink(L" youtu.be/abc ")==L"https://youtu.be/abc" && webLink(L"HTTP://example.com")==L"http://example.com","links are completed");
        for (auto bad:{L"",L"hello",L"file:///C:/a.exe",L"javascript:alert(1)",L"https://",L"https://a b.com",L"C:\\a.exe",L"https://good.com@evil"}) check(webLink(bad).empty(),"other text is refused");
        Options none; none.defaults(); none.stations.clear();
        check(none.write(fs::current_path()/L"no-links.txt"),"save an empty list");
        Options again; again.read(fs::current_path()/L"no-links.txt");
        check(again.stations.empty(),"an emptied list stays empty");
        std::filesystem::remove(L"old.txt");
        std::ofstream old(L"old.txt",std::ios::binary);
        const wstring before=L"12Bar Blood 1\nS 4002 110\n";
        old.write(reinterpret_cast<const char*>(before.data()),static_cast<std::streamsize>(before.size()*2)); old.close();
        again.read(fs::current_path()/L"old.txt");
        check(again.stations.size()==1 && again[K_SCALE]==110,"older settings keep the built-in link");
        report<<"PASS saved links"<<std::endl;
    }
    {
        const auto list=readSoundList(L"#EXTM3U\r\n#EXT-X-TARGETDURATION:5\n#EXT-X-MEDIA-SEQUENCE:7235747\n#EXTINF:5.0,\nhttps://a.example/1\n#EXTINF:5.0,\nnext/2.aac\r\n",L"https://b.example/live/list.m3u8");
        check(list.first==7235747 && list.target==5 && !list.ended && !list.sealed && list.parts==vector<wstring>{L"https://a.example/1",L"https://b.example/live/next/2.aac"},"live playlist");
        check(readSoundList(L"<html>",L"https://b.example/").sealed && readSoundList(L"#EXTM3U\n#EXT-X-KEY:METHOD=AES-128,URI=\"k\"\n",L"https://b.example/").sealed,"other playlists are left to Windows");
        // An ID3 tag of three bytes, two frames of nine bytes and a cut-off third.
        vector<BYTE> sound{'I','D','3',3,0,0,0,0,0,3,1,2,3};
        for (int i=0;i<2;++i) sound.insert(sound.end(),{0xff,0xf1,0x50,0x80,0x01,0x20,0xfc,0x21,0x22});
        sound.insert(sound.end(),{0xff,0xf1,0x50,0x80,0x7f,0x20,0xfc});
        vector<vector<BYTE>> pieces;
        const auto format=splitSound(sound.data(),sound.size(),pieces);
        check(format.rate==44100 && format.channels==2 && pieces.size()==2 && pieces[1].size()==9,"live sound frames");
        for (size_t n=0;n<=sound.size();++n) splitSound(sound.data(),n,pieces);
        check(splitSound(reinterpret_cast<const BYTE*>("G@garbage bytes"),15,pieces).rate==0,"other sound is refused");
        report<<"PASS live sound"<<std::endl;
    }
    {
        check(parseVersion(L"v0.1.0")==std::array{0,1,0} && parseVersion(L"12.30.4")==std::array{12,30,4} && *parseVersion(L"v0.10.0")>*parseVersion(L"v0.9.9"),"versions compare by number");
        for (auto bad:{L"",L"v",L"v1.2",L"v1.2.3.4",L"v1.2.3-beta",L"1..3",L"v1.2.",L"v9999999.0.0"}) check(!parseVersion(bad),"other tags are refused");
        const wstring sum(64,L'A');
        auto listing=[&](wstring host,wstring digest,wstring second) {
            auto asset=[&](wstring name){return L"{\"name\":\""+name+L"\",\"size\":9,\"digest\":\""+digest+L"\",\"browser_download_url\":\""+host+name+L"\"}";};
            return L"{\"tag_name\":\"v1.2.3\",\"assets\":["+asset(L"12Bar-Blood.exe")+L","+asset(second)+L"]}";
        };
        const wstring home=L"https://github.com/ryanspice/12Bar/releases/download/v1.2.3/";
        const auto good=readRelease(listing(home,L"sha256:"+sum,L"twelve.dll"));
        check(good && good->version==std::array{1,2,3} && good->program.size==9 && good->library.sha256==wstring(64,L'a'),"a complete release is read");
        check(!readRelease(listing(L"https://example.com/",L"sha256:"+sum,L"twelve.dll")) && !readRelease(listing(home,L"",L"twelve.dll")) &&
            !readRelease(listing(home,L"sha256:"+sum,L"notes.txt")) && !readRelease(L"{}") && !readRelease(L"<html>"),"partial, unsigned or foreign releases are refused");
        const auto root=fs::current_path()/L"swap", staged=root/L"update";
        fs::create_directories(staged);
        auto put=[](const fs::path& p,const char* text){ std::ofstream(p,std::ios::trunc)<<text; };
        auto get=[](const fs::path& p){ std::string s; std::ifstream(p)>>s; return s; };
        put(root/L"a.dll","old"); put(root/L"b.exe","old"); put(staged/L"a.dll","new");
        const vector<std::pair<wstring,wstring>> names{{L"a.dll",L"a.dll"},{L"n.exe",L"b.exe"}};
        check(!swapFiles(staged,root,names) && get(root/L"a.dll")=="old","a missing file changes nothing");
        put(staged/L"n.exe","new");
        {
            // Held without delete sharing, so the second file cannot be moved.
            const HANDLE held=CreateFileW((root/L"b.exe").c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,0,nullptr);
            const bool swapped=swapFiles(staged,root,names);
            CloseHandle(held);
            check(!swapped && get(root/L"a.dll")=="old" && get(root/L"b.exe")=="old","a blocked update is undone");
        }
        put(staged/L"a.dll","new");
        check(swapFiles(staged,root,names) && get(root/L"a.dll")=="new" && get(root/L"b.exe")=="new" && get(root/L"b.exe.old")=="old","update replaces both files");
        report<<"PASS update versions, release checks and file replacement"<<std::endl;
    }
    {
        // While closing, a worker may still need this thread to answer.
        const HWND own=CreateWindowExW(0,L"STATIC",nullptr,0,0,0,0,0,HWND_MESSAGE,nullptr,GetModuleHandleW(nullptr),nullptr);
        bool answered=false;
        std::jthread worker([&]{ DWORD_PTR value=0; Sleep(50); answered=SendMessageTimeoutW(own,WM_NULL,0,0,SMTO_NORMAL,3000,&value)!=0; });
        joinWorker(worker,L"test");
        check(answered,"a worker is answered while closing");
        DestroyWindow(own);
        report<<"PASS closing answers its workers"<<std::endl;
    }
    {
        vector<Step> steps;
        check(splitSteps(L"Sure.\n```12bar\nsnap left\nopen Notepad\nformat disk\nsnap left\n```",steps)==L"Sure." && steps==vector<Step>{{Step::Left,{}},{Step::Open,L"Notepad"}},"only known steps are read, once each");
        check(splitSteps(L"Say ```12bar\nclose window\n``` to close it.",steps)!=L"Say" && steps.empty(),"a quoted block suggests nothing");
        check(splitSteps(L"Sure.\n```12bar\nclose win",steps)==L"Sure." && steps.empty(),"an unfinished block is hidden, not run");
        check(askMessage(L"Why?",L"",L"",L"")==L"Why?","without sharing only the question is sent");
        const auto told=askMessage(L"Why?",L"Notes",L"Plan - Notes",L"alpha");
        check(told.find(L"alpha")<told.find(L"Question: Why?") && told.find(L"Plan - Notes")!=wstring::npos,"shared text is quoted before the question");
        const wstring longer(9000,L'x');
        check(checkMessage(wstring(askLimit,L'q'),longer).size()<=dotLimit && excerpt(longer,100).size()==100 && excerpt(L"short",100)==L"short","a review fits one Dot message");
        report<<"PASS suggested steps and what a question carries"<<std::endl;
    }
    Options recovery;
    std::ofstream("invalid-preferences.txt",std::ios::binary)<<"corrupt";
    recovery.read(fs::current_path()/L"invalid-preferences.txt");
    check(recovery[K_SCALE]==100 && !recovery[K_RESERVE],"bad preferences recovery");
    report<<"PASS "<<frames<<" rendered rails, "<<hits<<" physical hit points, "<<panels<<" panel layouts"<<std::endl;
    report<<"PASS search, pin, unpin, native settings round trip and corrupt-file recovery"<<std::endl;
    std::ofstream("pass.txt")<<"OK\n";
    return 0;
}
