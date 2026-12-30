#include <winsock2.h>
#include <ws2tcpip.h>
#include "details.hpp"
#include <iphlpapi.h>
#include <netioapi.h>
#include <wlanapi.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <functiondiscoverykeys_devpkey.h>
#include <tlhelp32.h>
#include <condition_variable>
#include <mutex>
#include <thread>

// ---- Sound ----

static wstring programPath(DWORD pid) {
    wchar_t path[2048]{};
    DWORD size=2048;
    const HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
    const bool ok=process && QueryFullProcessImageNameW(process,0,path,&size);
    if (process) CloseHandle(process);
    return ok?path:L"";
}

// Apps built on WebView play through a helper. Name the app, not the helper.
static wstring hostPath(DWORD pid) {
    auto path=programPath(pid);
    auto helper=[](const wstring& p) { return lower(fs::path(p).filename().wstring())==L"msedgewebview2.exe"; };
    if (!helper(path)) return path;
    const HANDLE list=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if (list==INVALID_HANDLE_VALUE) return path;
    std::map<DWORD,DWORD> parents;
    PROCESSENTRY32W entry{sizeof(entry)};
    for (BOOL more=Process32FirstW(list,&entry);more;more=Process32NextW(list,&entry)) parents[entry.th32ProcessID]=entry.th32ParentProcessID;
    CloseHandle(list);
    for (int i=0;i<6 && helper(path);++i) {
        pid=parents[pid];
        const auto above=programPath(pid);
        if (above.empty()) break;
        path=above;
    }
    return path;
}

static wstring programName(const wstring& path) {
    DWORD ignored=0;
    const DWORD size=GetFileVersionInfoSizeW(path.c_str(),&ignored);
    vector<BYTE> block(size);
    struct Page { WORD language,codepage; }* pages=nullptr;
    UINT length=0;
    if (size && GetFileVersionInfoW(path.c_str(),0,size,block.data()) &&
        VerQueryValueW(block.data(),L"\\VarFileInfo\\Translation",reinterpret_cast<void**>(&pages),&length) && length>=sizeof(Page)) {
        wchar_t query[64]{};
        swprintf_s(query,L"\\StringFileInfo\\%04x%04x\\FileDescription",pages->language,pages->codepage);
        wchar_t* text=nullptr;
        if (VerQueryValueW(block.data(),query,reinterpret_cast<void**>(&text),&length) && length>1 && text[0]) {
            const wstring name(text,wcsnlen(text,length));
            if (name.find_first_not_of(L' ')!=wstring::npos) return name;
        }
    }
    return fs::path(path).stem().wstring();
}

struct Change { int level; bool muted; };
static constexpr wchar_t systemKey[]=L"*system";

// Windows keeps a volume per app and output. An app that uses several outputs
// or processes is one row here, and a change reaches all of them.
static void eachSession(const auto& visit) {
    ComPtr<IMMDeviceEnumerator> devices;
    ComPtr<IMMDeviceCollection> outputs;
    UINT count=0;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(&devices))) ||
        FAILED(devices->EnumAudioEndpoints(eRender,DEVICE_STATE_ACTIVE,&outputs)) || FAILED(outputs->GetCount(&count))) return;
    for (UINT d=0;d<count;++d) {
        ComPtr<IMMDevice> device;
        ComPtr<IAudioSessionManager2> manager;
        ComPtr<IAudioSessionEnumerator> sessions;
        int total=0;
        if (FAILED(outputs->Item(d,&device)) ||
            FAILED(device->Activate(__uuidof(IAudioSessionManager2),CLSCTX_ALL,nullptr,reinterpret_cast<void**>(manager.GetAddressOf()))) ||
            FAILED(manager->GetSessionEnumerator(&sessions)) || FAILED(sessions->GetCount(&total))) continue;
        for (int i=0;i<total;++i) {
            ComPtr<IAudioSessionControl> basic;
            ComPtr<IAudioSessionControl2> session;
            ComPtr<ISimpleAudioVolume> volume;
            AudioSessionState state{};
            if (FAILED(sessions->GetSession(i,&basic)) || FAILED(basic.As(&session)) || FAILED(basic.As(&volume)) ||
                FAILED(session->GetState(&state)) || state==AudioSessionStateExpired) continue;
            DWORD pid=0;
            wstring path;
            const bool system=session->IsSystemSoundsSession()==S_OK;
            if (!system) {
                // More than one process still gives an ID, as a success code.
                if (FAILED(session->GetProcessId(&pid)) || !pid) continue;
                path=hostPath(pid);
                if (path.empty()) continue;
            }
            visit(system?wstring(systemKey):lower(path),path,*session.Get(),*volume.Get(),state==AudioSessionStateActive);
        }
    }
}

static vector<AppSound> readSounds() {
    vector<AppSound> list;
    static std::map<wstring,wstring> names;  // worker thread only
    eachSession([&](const wstring& key,const wstring& path,IAudioSessionControl2& session,ISimpleAudioVolume& volume,bool active) {
        float level=0;
        BOOL muted=FALSE;
        if (FAILED(volume.GetMasterVolume(&level)) || FAILED(volume.GetMute(&muted))) return;
        const int percent=static_cast<int>(std::lround(level*100));
        const auto known=std::find_if(list.begin(),list.end(),[&](const AppSound& a){return a.key==key;});
        if (known!=list.end()) {
            known->level=std::max(known->level,percent);
            known->muted=known->muted && muted;
            known->active=known->active || active;
            return;
        }
        AppSound app;
        app.key=key; app.level=percent; app.muted=muted!=FALSE; app.active=active;
        if (key==systemKey) app.face.title=L"System sounds";
        else {
            auto& name=names[key];
            if (name.empty()) {
                PWSTR given=nullptr;
                if (SUCCEEDED(session.GetDisplayName(&given)) && given && given[0] && given[0]!=L'@') name=given;
                else name=programName(path);
                CoTaskMemFree(given);
            }
            app.face={name,path,path,nullptr,0,Source::Program};
        }
        list.push_back(std::move(app));
    });
    // A fixed order, so rows stay under the pointer. System sounds go last.
    std::sort(list.begin(),list.end(),[](const AppSound& a,const AppSound& b) {
        const bool x=a.key==systemKey, y=b.key==systemKey;
        const int order=x!=y?0:_wcsicmp(a.face.title.c_str(),b.face.title.c_str());
        return x!=y?y:order?order<0:a.key<b.key;
    });
    if (list.size()>100) list.resize(100);
    return list;
}

static wstring outputName() {
    ComPtr<IMMDeviceEnumerator> devices;
    ComPtr<IMMDevice> device;
    ComPtr<IPropertyStore> store;
    wstring name;
    PROPVARIANT value; PropVariantInit(&value);
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(&devices))) &&
        SUCCEEDED(devices->GetDefaultAudioEndpoint(eRender,eMultimedia,&device)) && SUCCEEDED(device->OpenPropertyStore(STGM_READ,&store)) &&
        SUCCEEDED(store->GetValue(PKEY_Device_DeviceDesc,&value)) && value.vt==VT_LPWSTR && value.pwszVal) name=value.pwszVal;
    PropVariantClear(&value);
    return name;
}

// ---- Wired and wireless ----

struct Port { wstring name, address; bool wifi{}, up{}, gateway{}; ULONG metric{}; ULONG64 speed{}; };

// Only real hardware. Virtual switches and VPN tunnels also call themselves
// Ethernet, and a VPN is often the default route of a wired PC.
static vector<Port> ports() {
    ULONG size=16*1024;
    vector<BYTE> block;
    ULONG result=ERROR_BUFFER_OVERFLOW;
    for (int i=0;i<4 && result==ERROR_BUFFER_OVERFLOW;++i) {
        block.resize(size);
        result=GetAdaptersAddresses(AF_UNSPEC,GAA_FLAG_INCLUDE_GATEWAYS|GAA_FLAG_SKIP_ANYCAST|GAA_FLAG_SKIP_MULTICAST|GAA_FLAG_SKIP_DNS_SERVER,
            nullptr,reinterpret_cast<IP_ADAPTER_ADDRESSES*>(block.data()),&size);
    }
    vector<Port> list;
    if (result!=NO_ERROR) return list;
    for (auto* a=reinterpret_cast<IP_ADAPTER_ADDRESSES*>(block.data());a;a=a->Next) {
        if (a->IfType!=IF_TYPE_ETHERNET_CSMACD && a->IfType!=IF_TYPE_IEEE80211) continue;
        MIB_IF_ROW2 row{};
        row.InterfaceLuid=a->Luid;
        if (GetIfEntry2(&row)!=NO_ERROR || !row.InterfaceAndOperStatusFlags.HardwareInterface ||
            row.PhysicalMediumType==NdisPhysicalMediumBluetooth) continue;
        Port port;
        port.name=a->FriendlyName?a->FriendlyName:L"Ethernet";
        port.wifi=a->IfType==IF_TYPE_IEEE80211;
        port.up=a->OperStatus==IfOperStatusUp;
        port.gateway=a->FirstGatewayAddress!=nullptr;
        port.metric=a->Ipv4Metric;
        port.speed=row.TransmitLinkSpeed==~0ull?0:row.TransmitLinkSpeed;
        for (auto* u=a->FirstUnicastAddress;u && port.address.empty();u=u->Next) if (u->Address.lpSockaddr->sa_family==AF_INET) {
            wchar_t text[INET_ADDRSTRLEN]{};
            if (InetNtopW(AF_INET,&reinterpret_cast<sockaddr_in*>(u->Address.lpSockaddr)->sin_addr,text,INET_ADDRSTRLEN)) port.address=text;
        }
        list.push_back(std::move(port));
    }
    std::stable_sort(list.begin(),list.end(),[](const Port& a,const Port& b) {
        return std::tuple(!a.up,!a.gateway,a.metric)<std::tuple(!b.up,!b.gateway,b.metric);
    });
    return list;
}

static wstring speedText(ULONG64 bits) {
    if (!bits) return {};
    const double mega=static_cast<double>(bits)/1e6;
    wchar_t text[32]{};
    if (mega>=1000) swprintf_s(text,L"%.3g Gbps",mega/1000);
    else swprintf_s(text,L"%.0f Mbps",mega);
    return text;
}

struct Wlan {
    HANDLE handle{};
    Wlan() { DWORD version=0; if (WlanOpenHandle(2,nullptr,&version,&handle)!=ERROR_SUCCESS) handle=nullptr; }
    ~Wlan() { if (handle) WlanCloseHandle(handle,nullptr); }
    Wlan(const Wlan&)=delete;
    Wlan& operator=(const Wlan&)=delete;
    vector<GUID> adapters() const {
        vector<GUID> list;
        WLAN_INTERFACE_INFO_LIST* found=nullptr;
        if (handle && WlanEnumInterfaces(handle,nullptr,&found)==ERROR_SUCCESS && found) {
            for (DWORD i=0;i<found->dwNumberOfItems;++i) list.push_back(found->InterfaceInfo[i].InterfaceGuid);
            WlanFreeMemory(found);
        }
        return list;
    }
};
static int barsOf(ULONG quality) { return std::clamp(static_cast<int>(quality+24)/25,1,4); }
static wstring ssidText(const DOT11_SSID& id) {
    wchar_t text[DOT11_SSID_MAX_LENGTH+1]{};
    const int bytes=static_cast<int>(std::min<ULONG>(id.uSSIDLength,DOT11_SSID_MAX_LENGTH));
    const auto* raw=reinterpret_cast<const char*>(id.ucSSID);
    int count=bytes?MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,raw,bytes,text,DOT11_SSID_MAX_LENGTH):0;
    if (bytes && !count) count=MultiByteToWideChar(CP_ACP,0,raw,bytes,text,DOT11_SSID_MAX_LENGTH);
    return {text,static_cast<size_t>(count)};
}

Link currentLink(bool online) {
    Link link;
    link.online=online;
    const auto all=ports();
    if (all.empty() || !all.front().up) { link.kind=online?Link::Other:Link::None; return link; }
    link.kind=all.front().wifi?Link::Wifi:Link::Ethernet;
    link.name=all.front().name;
    if (link.kind!=Link::Wifi) return link;
    link.bars=4;
    const Wlan wlan;
    for (const auto& id:wlan.adapters()) {
        DWORD size=0;
        WLAN_CONNECTION_ATTRIBUTES* now=nullptr;
        // Refused while Windows' location setting is off. The icon then shows full bars.
        if (WlanQueryInterface(wlan.handle,&id,wlan_intf_opcode_current_connection,nullptr,&size,reinterpret_cast<void**>(&now),nullptr)!=ERROR_SUCCESS || !now) continue;
        link.bars=barsOf(now->wlanAssociationAttributes.wlanSignalQuality);
        link.name=ssidText(now->wlanAssociationAttributes.dot11Ssid);
        WlanFreeMemory(now);
        break;
    }
    return link;
}

wstring linkGlyph(const Link& link) {
    switch (link.kind) {
    case Link::Ethernet: return link.online?L"\uE839":L"\uEB56";
    case Link::Wifi: return !link.online?L"\uEB63":link.bars<=1?L"\uE872":link.bars==2?L"\uE873":link.bars==3?L"\uE874":L"\uE701";
    case Link::Other: return L"\uE774";
    default: return L"\uF384";
    }
}

static void readWifi(NetworkInfo& out,bool scan) {
    const Wlan wlan;
    const auto adapters=wlan.adapters();
    if (adapters.empty()) { out.wifi=NetworkInfo::NoAdapter; return; }
    out.wifi=NetworkInfo::Off;
    for (const auto& id:adapters) {
        DWORD size=0;
        WLAN_RADIO_STATE* radio=nullptr;
        bool on=true;
        if (WlanQueryInterface(wlan.handle,&id,wlan_intf_opcode_radio_state,nullptr,&size,reinterpret_cast<void**>(&radio),nullptr)==ERROR_SUCCESS && radio) {
            on=false;
            for (DWORD i=0;i<std::min<DWORD>(radio->dwNumberOfPhys,WLAN_MAX_PHY_INDEX);++i)
                on|=radio->PhyRadioState[i].dot11SoftwareRadioState==dot11_radio_state_on && radio->PhyRadioState[i].dot11HardwareRadioState==dot11_radio_state_on;
            WlanFreeMemory(radio);
        }
        if (!on) continue;
        if (out.wifi==NetworkInfo::Off) out.wifi=NetworkInfo::Ready;
        if (scan) WlanScan(wlan.handle,&id,nullptr,nullptr,nullptr);
        WLAN_AVAILABLE_NETWORK_LIST* found=nullptr;
        const DWORD result=WlanGetAvailableNetworkList(wlan.handle,&id,0,nullptr,&found);
        if (result==ERROR_ACCESS_DENIED) out.wifi=NetworkInfo::Refused;
        if (result!=ERROR_SUCCESS || !found) continue;
        for (DWORD i=0;i<found->dwNumberOfItems;++i) {
            const auto& n=found->Network[i];
            WifiNet net;
            net.name=ssidText(n.dot11Ssid);
            if (net.name.empty()) continue;
            net.adapter=id;
            net.profile=n.strProfileName;
            net.ssid.assign(n.dot11Ssid.ucSSID,n.dot11Ssid.ucSSID+std::min<ULONG>(n.dot11Ssid.uSSIDLength,DOT11_SSID_MAX_LENGTH));
            net.bars=barsOf(n.wlanSignalQuality);
            net.secured=n.bSecurityEnabled!=FALSE;
            net.connected=(n.dwFlags&WLAN_AVAILABLE_NETWORK_CONNECTED)!=0;
            // Windows repeats a saved network, once with its profile.
            const auto same=std::find_if(out.networks.begin(),out.networks.end(),[&](const WifiNet& o){return o.ssid==net.ssid;});
            if (same==out.networks.end()) out.networks.push_back(std::move(net));
            else {
                same->bars=std::max(same->bars,net.bars);
                same->connected|=net.connected;
                if (same->profile.empty()) { same->profile=net.profile; same->adapter=net.adapter; }
            }
        }
        WlanFreeMemory(found);
    }
    std::stable_sort(out.networks.begin(),out.networks.end(),[](const WifiNet& a,const WifiNet& b) {
        return std::tuple(!a.connected,a.profile.empty(),-a.bars,lower(a.name))<std::tuple(!b.connected,b.profile.empty(),-b.bars,lower(b.name));
    });
    if (out.networks.size()>98) out.networks.resize(98);
}

static NetworkInfo readNetwork(bool scan) {
    NetworkInfo info;
    for (const auto& p:ports()) {
        if (p.wifi) continue;
        wstring detail=p.up?L"Connected":L"Not connected";
        if (p.up) for (const auto& part:{speedText(p.speed),p.address}) if (!part.empty()) detail+=L"  ·  "+part;
        info.wired.push_back({p.name,detail,p.up});
    }
    if (info.wired.size()>9) info.wired.resize(9);
    readWifi(info,scan);
    return info;
}

Joined joinWifi(const WifiNet& net) {
    if (net.profile.empty() && net.secured) return Joined::NeedsWindows;
    const Wlan wlan;
    if (!wlan.handle) return Joined::Failed;
    DOT11_SSID id{};
    id.uSSIDLength=static_cast<ULONG>(std::min<size_t>(net.ssid.size(),DOT11_SSID_MAX_LENGTH));
    std::copy_n(net.ssid.begin(),id.uSSIDLength,id.ucSSID);
    WLAN_CONNECTION_PARAMETERS how{};
    how.wlanConnectionMode=net.profile.empty()?wlan_connection_mode_discovery_unsecure:wlan_connection_mode_profile;
    how.strProfile=net.profile.empty()?nullptr:net.profile.c_str();
    how.pDot11Ssid=&id;
    how.dot11BssType=dot11_BSS_type_infrastructure;
    return WlanConnect(wlan.handle,&net.adapter,&how,nullptr)==ERROR_SUCCESS?Joined::Working:Joined::Failed;
}
void leaveWifi(const WifiNet& net) {
    const Wlan wlan;
    if (wlan.handle) WlanDisconnect(wlan.handle,&net.adapter,nullptr);
}

// ---- Worker ----

static std::mutex mutex;
static std::condition_variable_any wake;
static std::jthread worker;
static HWND listener{};
static int watched{};
static bool hurry{};
static unsigned changes{};  // made here, so an older reading never undoes one
static std::map<wstring,Change> wanted;
struct Details { int panel{}; unsigned changes{}; vector<AppSound> sounds; wstring output; NetworkInfo network; };
static std::optional<Details> latest;

static void work(std::stop_token stop) {
    SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_BELOW_NORMAL);
    const HRESULT com=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    HWND window=nullptr;
    double scanned=-1e9;
    while (!stop.stop_requested()) {
        Details now;
        std::map<wstring,Change> apply;
        {
            std::unique_lock lock(mutex);
            if (!watched && wanted.empty()) { scanned=-1e9; wake.wait(lock,stop,[]{return watched || !wanted.empty();}); }
            else wake.wait_for(lock,stop,std::chrono::milliseconds(1000),[]{return hurry || !wanted.empty();});
            if (stop.stop_requested()) break;
            hurry=false;
            now.panel=watched; now.changes=changes;
            apply.swap(wanted);
            window=listener;
        }
        if (!apply.empty()) eachSession([&](const wstring& key,const wstring&,IAudioSessionControl2&,ISimpleAudioVolume& volume,bool) {
            const auto it=apply.find(key);
            if (it==apply.end()) return;
            volume.SetMasterVolume(static_cast<float>(std::clamp(it->second.level,0,100))/100.f,nullptr);
            volume.SetMute(it->second.muted,nullptr);
        });
        if (now.panel==K_SOUND) { now.sounds=readSounds(); now.output=outputName(); }
        else if (now.panel==K_NETWORK) {
            const bool scan=clockMs()-scanned>15000;
            if (scan) scanned=clockMs();
            now.network=readNetwork(scan);
        } else continue;
        std::lock_guard lock(mutex);
        latest=std::move(now);
        PostMessageW(window,wmDetails,0,0);
    }
    if (SUCCEEDED(com)) CoUninitialize();
}

void watchDetails(HWND window,int panel) {
    std::lock_guard lock(mutex);
    listener=window;
    if (watched==panel) return;
    watched=panel; hurry=panel!=0;
    if (panel && !worker.joinable()) worker=std::jthread(work);
    wake.notify_all();
}

bool takeDetails(Model& model) {
    std::lock_guard lock(mutex);
    if (!latest) return false;
    auto now=*std::exchange(latest,std::nullopt);
    model.listed=now.panel;
    if (now.panel==K_NETWORK) return std::exchange(model.network,now.network)!=now.network;
    if (now.changes!=changes) return false;
    const bool fresh=model.sounds!=now.sounds || model.output!=now.output;
    model.sounds=std::move(now.sounds);
    model.output=std::move(now.output);
    return fresh;
}

void setAppVolume(const wstring& key,int level,bool muted) {
    std::lock_guard lock(mutex);
    wanted[key]={level,muted};
    ++changes;
    wake.notify_all();
}

void stopDetails() {
    if (!worker.joinable()) return;
    worker.request_stop();
    wake.notify_all();
    joinWorker(worker,L"sound and network lists");
    latest.reset(); wanted.clear(); watched=0;
}
