#include "details.hpp"
#include "stream.hpp"
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.System.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <netlistmgr.h>
#include <sddl.h>
#include <propsys.h>
#include <propkey.h>
#include <propvarutil.h>
#include <atomic>
#include <thread>
#include <condition_variable>
#include <mutex>

using namespace winrt::Windows::Media::Control;
using namespace winrt::Windows::Storage::Streams;
using namespace winrt::Windows::System;

wstring userName() {
    wchar_t name[256]{};
    DWORD count=256;
    return GetUserNameW(name,&count)?name:L"Profile";
}
wstring nameInitials(const wstring& name) {
    wstring result;
    bool next=true;
    for (auto c:name) {
        if (iswspace(c) || c==L'.' || c==L'-') next=true;
        else if (next) { result.push_back(static_cast<wchar_t>(towupper(c))); next=false; }
        if (result.size()==2) break;
    }
    return result.empty()?L"12":result;
}

bool networkOnline() {
    ComPtr<INetworkListManager> network;
    VARIANT_BOOL connected=VARIANT_FALSE;
    return SUCCEEDED(CoCreateInstance(CLSID_NetworkListManager,nullptr,CLSCTX_ALL,IID_PPV_ARGS(&network))) &&
        SUCCEEDED(network->get_IsConnectedToInternet(&connected)) && connected==VARIANT_TRUE;
}

// Counts changes made here, so a slower background reading never undoes one.
static std::atomic<unsigned> audioChanges{};

Audio endpoint(int next,bool toggle) {
    if (next>=0 || toggle) ++audioChanges;
    ComPtr<IMMDeviceEnumerator> devices;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioEndpointVolume> volume;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_ALL,IID_PPV_ARGS(&devices))) ||
        FAILED(devices->GetDefaultAudioEndpoint(eRender,eMultimedia,&device)) ||
        FAILED(device->Activate(__uuidof(IAudioEndpointVolume),CLSCTX_ALL,nullptr,
                reinterpret_cast<void**>(volume.GetAddressOf())))) return {};
    float level=0;
    BOOL mute=FALSE;
    if (FAILED(volume->GetMute(&mute))) return {};
    if (toggle && FAILED(volume->SetMute(!mute,nullptr))) return {};
    if (next>=0 && FAILED(volume->SetMasterVolumeLevelScalar(static_cast<float>(std::min(next,100))/100.f,nullptr))) return {};
    if (FAILED(volume->GetMasterVolumeLevelScalar(&level)) || FAILED(volume->GetMute(&mute))) return {};
    return {static_cast<int>(std::lround(level*100)),mute!=FALSE};
}

static fs::path known(REFKNOWNFOLDERID folder) {
    PWSTR ptr=nullptr;
    if (FAILED(SHGetKnownFolderPath(folder,0,nullptr,&ptr))) return {};
    fs::path result(ptr);
    CoTaskMemFree(ptr);
    return result;
}

static wstring expand(const wstring& value) {
    if (value.find(L'%')==wstring::npos) return value;
    wchar_t text[2048]{};
    const DWORD count=ExpandEnvironmentStringsW(value.c_str(),text,2048);
    return count && count<=2048?text:value;
}

static void readLink(const fs::path& p,Target& out) {
    ComPtr<IShellLinkW> shortcut;
    ComPtr<IPersistFile> file;
    if (FAILED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&shortcut))) ||
        FAILED(shortcut.As(&file)) || FAILED(file->Load(p.c_str(),STGM_READ))) return;
    wchar_t text[2048]{};
    if (SUCCEEDED(shortcut->GetPath(text,2048,nullptr,SLGP_RAWPATH))) out.exe=expand(text);
    text[0]=0;
    if (SUCCEEDED(shortcut->GetArguments(text,2048))) out.args=text;
    ComPtr<IPropertyStore> store;
    if (SUCCEEDED(shortcut.As(&store))) {
        PROPVARIANT value; PropVariantInit(&value);
        if (SUCCEEDED(store->GetValue(PKEY_AppUserModel_ID,&value)) && value.vt==VT_LPWSTR && value.pwszVal) out.app=value.pwszVal;
        PropVariantClear(&value);
    }
    // The File Explorer shortcut names a shell folder, not a program.
    if (out.exe.empty() && lower(out.app)==L"microsoft.windows.explorer") out.exe=expand(L"%SystemRoot%\\explorer.exe");
    resolveAppLink(out);
}

static void collect(const fs::path& root, Source source, vector<Target>& out, int depth, std::stop_token stop) {
    std::error_code ec;
    if (root.empty() || !fs::is_directory(root,ec)) return;
    fs::directory_iterator it(root,fs::directory_options::skip_permission_denied,ec);
    for (; !ec && it!=fs::directory_iterator{} && out.size()<2048 && !stop.stop_requested(); it.increment(ec)) {
        const fs::path path=it->path();
        auto flags=GetFileAttributesW(path.c_str());
        if (flags==INVALID_FILE_ATTRIBUTES || (flags & (FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_HIDDEN|FILE_ATTRIBUTE_OFFLINE))) continue;
        if (flags & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth>0) collect(path,source,out,depth-1,stop);
            continue;
        }
        if (lower(path.extension().wstring())!=L".lnk") continue;
        wstring name=path.stem().wstring();
        if (name.empty()) continue;
        if (source==Source::Program && (lower(name).starts_with(L"uninstall") || lower(name).starts_with(L"remove "))) continue;
        Target item{name,path.wstring(),{},nullptr,0,source};
        if (source!=Source::Recent) readLink(path,item);
        out.push_back(std::move(item));
    }
}

// Store apps have no Start Menu shortcut. The Apps folder is what Start itself
// lists, so add whatever the shortcuts did not already cover.
static void collectApps(vector<Target>& out,std::stop_token stop) {
    ComPtr<IShellItem> folder;
    ComPtr<IEnumShellItems> items;
    if (FAILED(SHGetKnownFolderItem(FOLDERID_AppsFolder,KF_FLAG_DEFAULT,nullptr,IID_PPV_ARGS(&folder))) ||
        FAILED(folder->BindToHandler(nullptr,BHID_EnumItems,IID_PPV_ARGS(&items)))) return;
    std::set<wstring> known;
    for (const auto& item:out) known.insert(lower(item.title));
    ComPtr<IShellItem> next;
    while (!stop.stop_requested() && out.size()<4096 && items->Next(1,next.ReleaseAndGetAddressOf(),nullptr)==S_OK) {
        ComPtr<IShellItem2> item;
        PWSTR name=nullptr,id=nullptr;
        if (SUCCEEDED(next.As(&item)) && SUCCEEDED(item->GetDisplayName(SIGDN_NORMALDISPLAY,&name)) &&
            SUCCEEDED(item->GetString(PKEY_AppUserModel_ID,&id))) {
            const wstring title=name, folded=lower(title);
            if (!title.empty() && *id && !folded.starts_with(L"uninstall") && known.insert(folded).second)
                out.push_back({title,wstring(L"shell:AppsFolder\\")+id,{},nullptr,0,Source::Program,false,id,{}});
        }
        CoTaskMemFree(name);
        CoTaskMemFree(id);
    }
}

static vector<BYTE> avatarBytes() {
    try {
        auto user=User::GetDefault();
        if (user) {
            auto picture=user.GetPictureAsync(UserPictureSize::Size208x208).get();
            if (picture) {
                auto stream=picture.OpenReadAsync().get();
                auto size=stream.Size();
                if (size>0 && size<=8*1024*1024) {
                    DataReader reader{stream.GetInputStreamAt(0)};
                    if (reader.LoadAsync(static_cast<uint32_t>(size)).get()==size) {
                        vector<BYTE> bytes(static_cast<size_t>(size));
                        reader.ReadBytes(bytes);
                        return bytes;
                    }
                }
            }
        }
    } catch (const winrt::hresult_error&) {}
    // Only accept the signed-in account's cache, never another user's image.
    HANDLE token=nullptr;
    if (!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token)) return {};
    DWORD needed=0;
    GetTokenInformation(token,TokenUser,nullptr,0,&needed);
    vector<BYTE> bytes(needed);
    bool read=GetTokenInformation(token,TokenUser,bytes.data(),needed,&needed)!=FALSE;
    CloseHandle(token);
    if (!read) return {};
    LPWSTR sid=nullptr;
    if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(bytes.data())->User.Sid,&sid)) return {};
    const auto root=known(FOLDERID_Public);
    const auto account=root/L"AccountPictures"/sid;
    LocalFree(sid);
    if (root.empty()) return {};
    std::error_code ec;
    fs::path best;
    uintmax_t size=0;
    for (fs::directory_iterator it(account,ec); !ec && it!=fs::directory_iterator{}; it.increment(ec)) {
        auto ext=lower(it->path().extension().wstring());
        if (ext!=L".png" && ext!=L".jpg" && ext!=L".jpeg") continue;
        auto length=it->file_size(ec);
        if (!ec && length>size && length<=8*1024*1024) { size=length; best=it->path(); }
    }
    if (best.empty()) return {};
    vector<BYTE> result(static_cast<size_t>(size));
    std::ifstream file(best,std::ios::binary);
    if (!file.read(reinterpret_cast<char*>(result.data()),static_cast<std::streamsize>(size))) return {};
    return result;
}

static std::mutex mutex;
static std::condition_variable_any ready;
static int request=-1;
struct Devices { Audio sound; Link link; unsigned changes{}; };
static std::jthread catalog, sessions, devices, windows;
static bool windowsWanted{};
static std::optional<vector<Target>> latestWindows;
static std::optional<Devices> latestDevices;
static std::optional<Links> latestLinks;
static std::optional<Media> latestMedia;
static std::optional<vector<BYTE>> latestAvatar;

// Window messages are wakeups only. Own the data in-process instead of
// treating message payloads from the desktop as memory addresses.
template<class T>
static void deliver(HWND wnd, UINT msg, std::optional<T>& slot,T value) {
    std::lock_guard lock(mutex);
    slot=std::move(value);
    PostMessageW(wnd,msg,0,0);
}
bool receiveUpdate(UINT msg,Model& model) {
    std::lock_guard lock(mutex);
    if (msg==wmAvatar && latestAvatar) {
        model.avatar=std::move(*latestAvatar);
        latestAvatar.reset();
    } else if (msg==wmMedia && latestMedia) {
        model.media=std::move(*latestMedia);
        latestMedia.reset();
    } else if (msg==wmFiles && latestLinks) {
        model.links=std::move(*latestLinks);
        latestLinks.reset();
    } else if (msg==wmDevices && latestDevices) {
        const auto now=*std::exchange(latestDevices,std::nullopt);
        const auto sound=now.changes==audioChanges?now.sound:model.sound;
        if (model.sound==sound && model.link==now.link) return false;
        model.sound=sound;
        model.link=now.link;
    } else return false;
    return true;
}

// Windows owns the media session. No browser, player or decoder is started
// during shell startup. Use a worker apartment for WinRT I/O.
void startServices(HWND window) {
    catalog=std::jthread([window](std::stop_token stop) {
        SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_LOWEST);
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        Links links;
        const auto roaming=known(FOLDERID_RoamingAppData);
        if (!roaming.empty()) collect((roaming/L"Microsoft/Internet Explorer/Quick Launch/User Pinned/TaskBar").make_preferred(),Source::Pinned,links.pinned,0,stop);
        if (!stop.stop_requested()) deliver(window,wmFiles,latestLinks,links);
        if (!stop.stop_requested()) deliver(window,wmAvatar,latestAvatar,avatarBytes());
        for (auto folder:{FOLDERID_Programs,FOLDERID_CommonPrograms}) collect(known(folder),Source::Program,links.programs,6,stop);
        collectApps(links.programs,stop);
        collect(known(FOLDERID_Recent),Source::Recent,links.recent,0,stop);
        std::sort(links.programs.begin(),links.programs.end(),[](const auto& a,const auto& b){return a.title<b.title;});
        std::map<wstring,fs::file_time_type> dates;
        for (auto& item:links.recent) {
            std::error_code ec;
            dates.emplace(item.path,fs::last_write_time(item.path,ec));
        }
        std::stable_sort(links.recent.begin(),links.recent.end(),[&](const auto& a,const auto& b){
            return dates.at(a.path)>dates.at(b.path);
        });
        if (links.recent.size()>16) links.recent.resize(16);
        links.complete=true;
        if (!stop.stop_requested()) deliver(window,wmFiles,latestLinks,std::move(links));
        winrt::uninit_apartment();
    });
    sessions=std::jthread([window](std::stop_token stop) {
        SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_LOWEST);
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        {
            GlobalSystemMediaTransportControlsSessionManager manager{nullptr};
            std::optional<Media> previous;
            while (!stop.stop_requested()) {
                int command=-1;
                {
                    std::unique_lock lock(mutex);
                    if (previous) ready.wait_for(lock,stop,std::chrono::seconds(3),[]{return request>=0;});
                    command=std::exchange(request,-1);
                }
                if (stop.stop_requested()) break;
                Media current;
                try {
                    if (!manager) manager=GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
                    auto session=manager.GetCurrentSession();
                    // What 12Bar plays comes first while it can be heard.
                    if (streamSounding()) for (const auto& other:manager.GetSessions()) if (ownSession(other.SourceAppUserModelId().c_str())) { session=other; break; }
                    if (session) {
                        using Status=GlobalSystemMediaTransportControlsSessionPlaybackStatus;
                        if (command==K_PLAY) {
                            // Players report the change a moment after accepting it.
                            const auto before=session.GetPlaybackInfo().PlaybackStatus();
                            if (!session.TryTogglePlayPauseAsync().get()) PostMessageW(window,wmRefresh,K_PLAY,0);
                            else for (int i=0;i<30 && !stop.stop_requested();++i) {
                                const auto status=session.GetPlaybackInfo().PlaybackStatus();
                                if (status!=before && status!=Status::Changing) break;
                                std::this_thread::sleep_for(std::chrono::milliseconds(40));
                            }
                        }
                        if (command==K_STATION) session.TryPauseAsync().get();
                        auto info=session.GetPlaybackInfo();
                        current.available=true;
                        current.ours=ownSession(session.SourceAppUserModelId().c_str());
                        current.playing=info.PlaybackStatus()==Status::Playing;
                        auto data=session.TryGetMediaPropertiesAsync().get();
                        current.title=data.Title().c_str();
                        current.artist=data.Artist().c_str();
                        auto timeline=session.GetTimelineProperties();
                        auto duration=(timeline.EndTime()-timeline.StartTime()).count();
                        if (duration>0) {
                            // Position is a snapshot. Advance it by the time since it was taken.
                            auto position=timeline.Position()-timeline.StartTime();
                            const auto age=winrt::clock::now()-timeline.LastUpdatedTime();
                            if (current.playing && age.count()>0 && age<std::chrono::hours(12)) {
                                const auto rate=info.PlaybackRate();
                                position+=std::chrono::duration_cast<winrt::Windows::Foundation::TimeSpan>(age*(rate?rate.Value():1.0));
                            }
                            auto elapsed=position.count();
                            current.progress=std::clamp(static_cast<int>(1000.0*static_cast<double>(elapsed)/static_cast<double>(duration)),0,1000);
                        }
                    } else if (command==K_PLAY) PostMessageW(window,wmRefresh,K_PLAY,0);
                } catch (const winrt::hresult_error&) {
                    manager=nullptr;
                    if (command==K_PLAY) PostMessageW(window,wmRefresh,K_PLAY,0);
                }
                if (command>=0 || !previous || *previous!=current) {
                    previous=current;
                    if (!stop.stop_requested()) deliver(window,wmMedia,latestMedia,std::move(current));
                }
            }
        }
        winrt::uninit_apartment();
    });
}

// Each query is a few milliseconds of COM, more when a service is busy.
void startDevices(HWND window) {
    devices=std::jthread([window](std::stop_token stop) {
        SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_LOWEST);
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        while (!stop.stop_requested()) {
            {
                std::unique_lock lock(mutex);
                ready.wait_for(lock,stop,std::chrono::seconds(3),[]{return false;});
            }
            if (stop.stop_requested()) break;
            const unsigned changes=audioChanges;
            const auto sound=endpoint();
            const auto link=currentLink(networkOnline());
            deliver(window,wmDevices,latestDevices,Devices{sound,link,changes});
        }
        winrt::uninit_apartment();
    });
    windows=std::jthread([window](std::stop_token stop) {
        SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_LOWEST);
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        while (true) {
            {
                std::unique_lock lock(mutex);
                if (!ready.wait(lock,stop,[]{return windowsWanted;}) || stop.stop_requested()) break;
                windowsWanted=false;
            }
            deliver(window,wmWindows,latestWindows,listWindows());
        }
        winrt::uninit_apartment();
    });
}

void requestWindows() {
    std::lock_guard lock(mutex);
    windowsWanted=true;
    ready.notify_all();
}
std::optional<vector<Target>> takeWindows() {
    std::lock_guard lock(mutex);
    return std::exchange(latestWindows,std::nullopt);
}

void serviceRequest(int kind) {
    std::lock_guard lock(mutex);
    if (kind || request<0) request=kind;  // 0 only reads again
    ready.notify_all();
}
void stopServices() {
    catalog.request_stop();
    sessions.request_stop();
    devices.request_stop();
    windows.request_stop();
    ready.notify_all();
    joinWorker(catalog,L"app list");
    joinWorker(sessions,L"media");
    joinWorker(devices,L"sound and network");
    joinWorker(windows,L"window list");
    latestWindows.reset(); windowsWanted=false;
    latestDevices.reset();
    latestAvatar.reset();
    latestLinks.reset();
    latestMedia.reset();
}
