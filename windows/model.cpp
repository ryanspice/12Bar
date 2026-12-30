#include "features.hpp"
#include <shlwapi.h>
#include <propsys.h>
#include <propkey.h>
#include <propvarutil.h>
#include <appmodel.h>
#include <charconv>
#include <limits>
#include <mutex>
#include <sstream>

void require(bool condition,const char* operation) {
    if (!condition) throw std::runtime_error(operation);
}

wstring lower(wstring text) {
    if (!text.empty()) CharLowerBuffW(text.data(),static_cast<DWORD>(text.size()));
    return text;
}

static wstring tidy(wstring value) {
    auto pos=value.find_first_not_of(L" \r\n\t");
    if (pos==wstring::npos) return {};
    return value.substr(pos,value.find_last_not_of(L" \r\n\t")-pos+1);
}

fs::path configPath() {
    PWSTR root=nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData,0,nullptr,&root))) return {};
    auto path=fs::path(root)/L"12Bar Blood"/L"shell-v1.txt";
    CoTaskMemFree(root);
    return path;
}

static constexpr std::wstring_view appsFolder=L"shell:AppsFolder\\";
bool isShellPath(const wstring& path) { return path.size()>appsFolder.size() && path.starts_with(appsFolder); }

void resolveAppLink(Target& link) {
    // Such a shortcut runs Explorer. Its own icon is often a small picture
    // that Windows frames, and its program says nothing about its windows.
    if (!lower(link.exe).ends_with(L"\\explorer.exe") || !lower(link.args).starts_with(lower(wstring(appsFolder)))) return;
    link.app=link.args.substr(appsFolder.size());
    while (!link.app.empty() && link.app.back()==L' ') link.app.pop_back();
    link.path=wstring(appsFolder)+link.app;
    link.exe.clear(); link.args.clear();
}

static bool permittedPin(const wstring& name) {
    if (name.empty() || name.size()>2048 || name.find_first_of(L"\r\n")!=wstring::npos) return false;
    if (isShellPath(name)) return true;
    if (name.size()<4 || name[1]!=L':' || name[2]!=L'\\') return false;
    auto ext=lower(fs::path(name).extension().wstring());
    return ext==L".lnk" || ext==L".exe";
}

// UTF-16 avoids locale-sensitive conversions of installed application paths.
void Options::read(const fs::path& path) {
    defaults();
    favorites.clear();
    removed.clear();
    icons.clear();
    stations=Options{}.stations;
    station=0;
    dot.clear();
    share=true;
    wstring chosen;
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    if (!file) return;
    auto n=static_cast<std::streamoff>(file.tellg());
    if (n<=0 || n%2 || n>512*1024) return;
    wstring content(static_cast<size_t>(n)/2,L'\0');
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(content.data()),n) || content.find(L'\0')!=wstring::npos) return;
    std::wistringstream src(content);
    wstring line;
    if (!std::getline(src,line) || line!=L"12Bar Blood 1") return;
    while (std::getline(src,line)) {
        if (line.size()<3 || line[1]!=L' ') continue;
        if (line[0]==L'S') {
            std::wistringstream fields(line.substr(2));
            int id=0, value=0;
            if ((fields>>id>>value) && id>K_OPTION && id<K_RESET) set(id,value);
        } else {
            auto name=line.substr(2);
            if (line[0]==L'P' && permittedPin(name) && favorites.size()<64) favorites.push_back(name);
            if ((line[0]==L'V' || line[0]==L'H') && name.size()<=320 && icons.size()<256) icons.emplace_back(name,line[0]==L'V');
            // Files from before saved links have no C line and keep the built-in one.
            if (line[0]==L'C') { chosen=name; stations.clear(); }
            if (line[0]==L'U' && stations.size()<maxStations) {
                const auto tab=name.find(L'\t');
                const auto url=name.substr(0,tab);
                if (webLink(url)==url) stations.push_back({url,tab==wstring::npos?L"":name.substr(tab+1,200)});
            }
            if (line[0]==L'D' && name.size()<1024 && fs::path(name).is_absolute()) dot=name;
            if (line[0]==L'E') share=name!=L"0";
            if (line[0]==L'R' && permittedPin(name) && removed.size()<64) removed.push_back(name);
        }
    }
    for (size_t i=0;i<stations.size();++i) if (stations[i].url==chosen) station=i;
    if ((*this)[K_AUTO_HIDE]) set(K_RESERVE,0);
}

bool Options::write(const fs::path& path) const {
    if (path.empty()) return false;
    std::error_code ec;
    fs::create_directories(path.parent_path(),ec);
    if (ec) return false;
    std::wostringstream text;
    text<<L"12Bar Blood 1\n";
    for (int k=K_OPTION+1;k<K_RESET;++k) text<<L"S "<<k<<L" "<<(*this)[k]<<L"\n";
    for (auto& p:favorites) if (permittedPin(p)) text<<L"P "<<p<<L"\n";
    for (auto& p:removed) if (permittedPin(p)) text<<L"R "<<p<<L"\n";
    for (auto& [key,shown]:icons) if (key.find_first_of(L"\r\n")==wstring::npos) text<<(shown?L"V ":L"H ")<<key<<L"\n";
    if (!dot.empty()) text<<L"D "<<dot<<L"\n";
    if (!share) text<<L"E 0\n";
    text<<L"C "<<(station<stations.size()?stations[station].url:L"-")<<L"\n";
    for (auto& s:stations) text<<L"U "<<s.url<<L"\t"<<s.title<<L"\n";
    auto bytes=text.str();
    auto part=path.wstring()+L"."+std::to_wstring(GetCurrentProcessId())+L".part";
    HANDLE file=CreateFileW(part.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file==INVALID_HANDLE_VALUE) return false;
    DWORD size=static_cast<DWORD>(bytes.size()*sizeof(wchar_t)), wrote=0;
    bool ok=WriteFile(file,bytes.data(),size,&wrote,nullptr) && wrote==size && FlushFileBuffers(file);
    CloseHandle(file);
    return ok && MoveFileExW(part.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
}

wstring Target::key() const {
    return lower(!path.empty()?path:(!exe.empty()?exe:title));
}
// Store apps share a host process and web apps share a browser. Only their
// AppUserModelID tells them apart, so the executable must not be compared.
bool Target::distinct() const {
    return app.find(L'!')!=wstring::npos || app.find(L"_crx_")!=wstring::npos;
}
bool sameApp(const Target& a,const Target& b) {
    if (a.key()==b.key()) return true;
    const bool shortcuts=!a.hwnd && !b.hwnd;
    if (shortcuts && a.args!=b.args) return false;
    if (!a.app.empty() && lower(a.app)==lower(b.app)) return true;
    if (a.distinct() || b.distinct() || !a.args.empty() || !b.args.empty()) return false;
    return !a.exe.empty() && lower(a.exe)==lower(b.exe);
}
bool Target::live() const {
    DWORD current=0;
    return hwnd && IsWindow(hwnd) && GetWindowThreadProcessId(hwnd,&current) && current==pid;
}

static wstring exeFor(DWORD pid) {
    HANDLE p=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    if (!p) return {};
    wchar_t name[2048]{};
    DWORD size=static_cast<DWORD>(std::size(name));
    bool ok=QueryFullProcessImageNameW(p,0,name,&size)!=FALSE;
    CloseHandle(p);
    return ok?name:L"";
}

struct Identity { DWORD pid{}; wstring exe, app; ULONGLONG at{}; };

// Mirrors the taskbar: a window's own ID wins, then the package's.
static wstring appFor(HWND hwnd,DWORD pid) {
    wstring result;
    ComPtr<IPropertyStore> store;
    if (SUCCEEDED(SHGetPropertyStoreForWindow(hwnd,IID_PPV_ARGS(&store)))) {
        PROPVARIANT value; PropVariantInit(&value);
        if (SUCCEEDED(store->GetValue(PKEY_AppUserModel_ID,&value)) && value.vt==VT_LPWSTR && value.pwszVal) result=value.pwszVal;
        PropVariantClear(&value);
    }
    if (!result.empty()) return result;
    if (HANDLE p=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid)) {
        wchar_t id[512]{};
        UINT32 count=static_cast<UINT32>(std::size(id));
        if (GetApplicationUserModelId(p,&count,id)==ERROR_SUCCESS) result=id;
        CloseHandle(p);
    }
    return result;
}

// Windows are listed every 1.5 seconds, but who owns them rarely changes. An
// app may set its ID just after its window appears, so recheck occasionally.
static Identity identify(HWND hwnd,DWORD pid) {
    static std::mutex mutex;
    static std::map<HWND,Identity> cache;
    const auto now=GetTickCount64();
    {
        std::lock_guard lock(mutex);
        if (cache.size()>512) cache.clear();
        const auto it=cache.find(hwnd);
        if (it!=cache.end() && it->second.pid==pid && now-it->second.at<=10000) return it->second;
    }
    Identity entry{pid,exeFor(pid),appFor(hwnd,pid),now};
    std::lock_guard lock(mutex);
    return cache[hwnd]=std::move(entry);
}

static BOOL CALLBACK enumApps(HWND hwnd,LPARAM data) {
    auto& targets=*reinterpret_cast<vector<Target>*>(data);
    DWORD pid=0;
    if (!IsWindowVisible(hwnd) || !GetWindowThreadProcessId(hwnd,&pid) || pid==GetCurrentProcessId()) return TRUE;
    const auto style=GetWindowLongPtrW(hwnd,GWL_EXSTYLE);
    if ((style & WS_EX_TOOLWINDOW) || (!(style & WS_EX_APPWINDOW) && GetWindow(hwnd,GW_OWNER))) return TRUE;
    DWORD cloaked=0;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd,DWMWA_CLOAKED,&cloaked,sizeof(cloaked))) && cloaked) return TRUE;
    wchar_t text[1024]{},cls[128]{};
    if (!GetWindowTextW(hwnd,text,static_cast<int>(std::size(text)))) return TRUE;
    GetClassNameW(hwnd,cls,static_cast<int>(std::size(cls)));
    if (wcscmp(cls,L"Progman")==0 || wcscmp(cls,L"WorkerW")==0 || wcscmp(cls,L"Shell_TrayWnd")==0 ||
        wcscmp(cls,L"Windows.UI.Core.CoreWindow")==0 || wcscmp(cls,L"#32768")==0) return TRUE;
    auto title=tidy(text);
    if (title.empty() || title==L"Program Manager") return TRUE;
    const auto who=identify(hwnd,pid);
    Target item{title,who.exe,who.exe,hwnd,pid,Source::Window,IsIconic(hwnd)!=FALSE,who.app,{}};
    if (item.distinct()) item.path=wstring(appsFolder)+who.app;
    targets.push_back(std::move(item));
    return targets.size()<500?TRUE:FALSE;
}

static bool sameWindow(const Target& a,const Target& b) {
    return a.hwnd==b.hwnd && a.title==b.title && a.pid==b.pid && a.minimized==b.minimized && a.app==b.app;
}

vector<Target> listWindows() {
    vector<Target> apps;
    EnumWindows(enumApps,reinterpret_cast<LPARAM>(&apps));
    return apps;
}
Model::Change Model::refreshWindows(HWND foreground) { return applyWindows(listWindows(),foreground); }

Model::Change Model::applyWindows(vector<Target> apps,HWND foreground) {
    DWORD foregroundPid=0;
    GetWindowThreadProcessId(foreground,&foregroundPid);
    if (foregroundPid==GetCurrentProcessId()) foreground=active.hwnd;
    Target chosen;
    auto it=std::find_if(apps.begin(),apps.end(),[&](const Target& t){return t.hwnd==foreground && !t.minimized;});
    if (it!=apps.end()) { chosen=*it; apps.erase(it); }
    // Windows lists them front to back, which is their order until 12Bar has
    // seen them used. Minimizing one or losing focus does not move it.
    if (chosen.hwnd) { std::erase(recent,chosen.hwnd); recent.insert(recent.begin(),chosen.hwnd); }
    std::erase_if(recent,[&](HWND w){return w!=chosen.hwnd && std::none_of(apps.begin(),apps.end(),[&](const Target& t){return t.hwnd==w;});});
    for (const auto& t:apps) if (std::find(recent.begin(),recent.end(),t.hwnd)==recent.end()) recent.push_back(t.hwnd);
    auto rank=[&](const Target& t){return std::find(recent.begin(),recent.end(),t.hwnd);};
    std::stable_sort(apps.begin(),apps.end(),[&](const Target& a,const Target& b){return rank(a)<rank(b);});
    if (sameWindow(chosen,active) && running.size()==apps.size() &&
        std::equal(apps.begin(),apps.end(),running.begin(),sameWindow)) return Same;
    const bool titles=sameWindow(chosen,active) && running.size()==apps.size() &&
        std::equal(apps.begin(),apps.end(),running.begin(),[](const Target& a,const Target& b) {
            return a.hwnd==b.hwnd && a.pid==b.pid && a.minimized==b.minimized && a.app==b.app && a.exe==b.exe;
        });
    active=std::move(chosen);
    running=std::move(apps);
    arrangePins();
    if (titles) return Titles;
    preview=-1;
    return Windows;
}

bool Model::isPinned(const Target& t) const {
    return std::any_of(pins.begin(),pins.end(),[&](const Target& p){return sameApp(p,t);});
}

void Model::rebuildPins() {
    pins.clear();
    for (auto& name:prefs.favorites) {
        if (!permittedPin(name)) continue;
        auto it=std::find_if(links.pinned.begin(),links.pinned.end(),[&](const Target& p){return lower(p.path)==lower(name);});
        Target t{isShellPath(name)?name.substr(appsFolder.size()):fs::path(name).stem().wstring(),name,isShellPath(name)?L"":name,nullptr,0,Source::Pinned};
        if (isShellPath(name)) t.app=t.title;
        if (it!=links.pinned.end()) t=*it;
        else {
            auto p=std::find_if(links.programs.begin(),links.programs.end(),[&](const Target& item){return lower(item.path)==lower(name);});
            if (p!=links.programs.end()) { t=*p; t.source=Source::Pinned; }
        }
        if (!isPinned(t)) pins.push_back(t);
    }
    for (auto& t:links.pinned) {
        bool removed=std::any_of(prefs.removed.begin(),prefs.removed.end(),[&](const wstring& name){return lower(name)==lower(t.path);});
        if (!removed && pins.size()<256 && !isPinned(t)) pins.push_back(t);
    }
    arrangePins();
}

// A pinned app that is open leaves the pins. It is in front, or among the open
// apps, and its pin returns when its last window closes.
void Model::arrangePins() {
    opened.clear();
    if (!prefs[K_FOLLOW] || !prefs[K_SHOW_APPS]) return;
    for (size_t i=0;i<pins.size();++i)
        if ((!active.title.empty() && sameApp(pins[i],active)) ||
            std::any_of(running.begin(),running.end(),[&](const Target& t){return sameApp(pins[i],t);})) opened.push_back(static_cast<int>(i));
}

void Model::togglePin(const Target& t) {
    auto it=std::find_if(pins.begin(),pins.end(),[&](const Target& p){return sameApp(p,t);});
    if (it!=pins.end()) {
        const Target pin=*it;
        std::erase_if(prefs.favorites,[&](const wstring& p){return lower(p)==lower(pin.path);});
        for (auto& p:links.pinned) if (sameApp(p,pin) && prefs.removed.size()<64 &&
            std::none_of(prefs.removed.begin(),prefs.removed.end(),[&](const wstring& old){return lower(old)==lower(p.path);})) prefs.removed.push_back(p.path);
    } else if (prefs.favorites.size()<64 && permittedPin(t.path)) {
        prefs.favorites.insert(prefs.favorites.begin(),t.path);
    } else { message=L"Unable to pin this app"; return; }
    rebuildPins();
}

wstring Model::caption() const {
    if (preview>=0 && static_cast<size_t>(preview)<running.size()) return running[preview].title;
    return active.title;
}

wstring Model::stationName() const {
    return prefs.station<prefs.stations.size()?stationTitle(prefs.stations[prefs.station]):L"Add a link";
}

View Model::view(int w,int h,int titleWidth) const {
    return {w,h,prefs[K_OFFSET_X],static_cast<int>(std::count_if(tray.begin(),tray.end(),[](const TrayIcon& t){return t.shown;})),
        prefs[K_SHOW_PINS]?static_cast<int>(pins.size()-opened.size()):0,
        prefs[K_SHOW_APPS]?static_cast<int>(running.size()):0,
        !active.title.empty()?1:prefs[K_IDLE_SEARCH]?-1:0,titleWidth,
        prefs[K_SHOW_MEDIA]?1+prefs[K_MEDIA_TITLE]:0,prefs[K_LEFT],flow.hidden,
        flow.panel==K_SEARCH?1:0,prefs[K_CLOCK_MODE],preview+1,prefs[K_HEIGHT],prefs[K_EDGE]};
}

const Target* Model::target(int id) const {
    if ((id==K_TITLE || id==K_ANCHOR) && !active.title.empty()) return &active;
    if (id>=K_PIN && id<K_APP) {
        int i=id-K_PIN;
        for (int gone:opened) if (gone<=i) ++i;
        return static_cast<size_t>(i)<pins.size()?&pins[i]:nullptr;
    }
    if (id>=K_APP && id<K_RESULT && static_cast<size_t>(id-K_APP)<running.size()) return &running[id-K_APP];
    if (id>=K_RESULT && id<K_OPTION && static_cast<size_t>(id-K_RESULT)<results.size()) return &results[id-K_RESULT];
    return nullptr;
}

const TrayIcon* Model::icon(int id) const {
    return id>=K_ICON && static_cast<size_t>(id-K_ICON)<tray.size()?&tray[id-K_ICON]:nullptr;
}
const TrayIcon* Model::railIcon(int id) const {
    return id==K_DISPLAY && dimmer?&*dimmer:icon(id);
}
void Model::arrangeTray() {
    if (dimmer && !displaySlot) { tray.push_back(std::move(*dimmer)); dimmer.reset(); }
    if (!dimmer && displaySlot) {
        const auto it=std::find_if(tray.begin(),tray.end(),[](const TrayIcon& t){return t.key.starts_with(L"dimmernative.exe|");});
        if (it!=tray.end()) { dimmer=std::move(*it); tray.erase(it); }
    }
    auto rank=[&](const TrayIcon& t) {
        const auto it=std::find_if(prefs.icons.begin(),prefs.icons.end(),[&](const auto& p){return p.first==t.key;});
        return std::pair{it==prefs.icons.end() || !it->second,it-prefs.icons.begin()};
    };
    for (auto& t:tray) t.shown=!rank(t).first;
    std::stable_sort(tray.begin(),tray.end(),[&](const TrayIcon& a,const TrayIcon& b){return rank(a)<rank(b);});
}
// Index counts within the rail or the dropdown. Icons of programs that are not
// running keep their remembered place.
bool Model::moveIcon(unsigned token,bool shown,int index) {
    const auto it=std::find_if(tray.begin(),tray.end(),[&](const TrayIcon& t){return t.token==token;});
    if (it==tray.end()) return false;
    const auto was=it-tray.begin();
    const bool wasShown=it->shown;
    TrayIcon item=std::move(*it);
    tray.erase(it);
    const auto split=std::find_if(tray.begin(),tray.end(),[](const TrayIcon& t){return !t.shown;})-tray.begin();
    const auto first=shown?ptrdiff_t{0}:split, last=shown?split:static_cast<ptrdiff_t>(tray.size());
    const auto at=std::clamp(first+static_cast<ptrdiff_t>(index),first,last);
    item.shown=shown;
    const auto key=item.key;
    tray.insert(tray.begin()+at,std::move(item));
    if (at==was && shown==wasShown) return false;
    std::erase_if(prefs.icons,[&](const auto& p){return p.first==key;});
    auto place=prefs.icons.end();
    for (auto i=at+1;i<static_cast<ptrdiff_t>(tray.size()) && tray[i].shown==shown && place==prefs.icons.end();++i)
        place=std::find_if(prefs.icons.begin(),prefs.icons.end(),[&](const auto& p){return p.first==tray[i].key;});
    prefs.icons.insert(place,{key,shown});
    return true;
}

void Model::search() {
    results.clear();
    auto text=lower(tidy(query));
    if (flow.panel==K_PINS) { results=pins; return; }
    if (flow.panel==K_WINDOWS) {
        if (!active.title.empty()) results.push_back(active);
        results.insert(results.end(),running.begin(),running.end());
        return;
    }
    if (flow.panel!=K_SEARCH) return;
    vector<std::pair<int,const Target*>> ranked;
    std::set<wstring> known;
    auto include=[&](const Target& target,int priority) {
        auto name=lower(target.title);
        int score=tb_rank(reinterpret_cast<const uint16_t*>(name.data()),name.size(),
            reinterpret_cast<const uint16_t*>(text.data()),text.size(),priority);
        if (score>0 && known.insert(name).second) ranked.emplace_back(score,&target);
    };
    if (!active.title.empty()) include(active,7);
    for (const auto& t:pins) include(t,6);
    for (const auto& t:running) include(t,5);
    for (const auto& t:links.recent) include(t,4);
    for (const auto& t:links.programs) include(t,3);
    std::stable_sort(ranked.begin(),ranked.end(),[](const auto& a,const auto& b){return a.first>b.first;});
    for (const auto& candidate:ranked) {
        results.push_back(*candidate.second);
        if (results.size()==999) break;
    }
}

void Model::resolveStyle() {
    DWORD light=1,size=sizeof(light);
    RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme",RRF_RT_REG_DWORD,nullptr,&light,&size);
    dark=prefs[K_THEME]==2 || (prefs[K_THEME]==0 && light==0);
    BOOL animations=TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&animations,0);
    reduced=prefs[K_REDUCED] || !animations;
}

bool Model::updateClock() {
    SYSTEMTIME now{};
    GetLocalTime(&now);
    wchar_t t[96]{},d[96]{},day[96]{};
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT,TIME_NOSECONDS,&now,nullptr,t,96);
    GetDateFormatEx(LOCALE_NAME_USER_DEFAULT,0,&now,L"MMM d",d,96,nullptr);
    GetDateFormatEx(LOCALE_NAME_USER_DEFAULT,0,&now,L"ddd",day,96,nullptr);
    if (time==t && date==d && weekday==day) return false;
    time=t; date=d; weekday=day;
    return true;
}
