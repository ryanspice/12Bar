#include "update.hpp"
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Security.Cryptography.h>
#include <winrt/Windows.Security.Cryptography.Core.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Web.Http.h>
#include <winrt/Windows.Web.Http.Filters.h>
#include <winrt/Windows.Web.Http.Headers.h>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

namespace wf=winrt::Windows::Foundation;
namespace web=winrt::Windows::Web::Http;
using winrt::Windows::Storage::Streams::IBuffer;

static constexpr wchar_t latest[]=L"https://api.github.com/repos/ryanspice/12Bar/releases/latest";
static constexpr wchar_t downloads[]=L"https://github.com/ryanspice/12Bar/releases/download/";
static constexpr wchar_t programName[]=L"12Bar-Blood.exe", libraryName[]=L"twelve.dll";
static constexpr uint64_t largest=64*1024*1024;

std::optional<std::array<int,3>> parseVersion(const wstring& tag) {
    std::array<int,3> v{};
    size_t at=tag.starts_with(L"v")?1:0;
    for (size_t part=0;part<3;++part) {
        const size_t from=at;
        while (at<tag.size() && tag[at]>=L'0' && tag[at]<=L'9' && at-from<6) v[part]=v[part]*10+(tag[at++]-L'0');
        if (at==from) return {};
        if (part<2 && (at>=tag.size() || tag[at++]!=L'.')) return {};
    }
    if (at!=tag.size()) return {};
    return v;
}
wstring versionText(const std::array<int,3>& v) {
    return std::to_wstring(v[0])+L"."+std::to_wstring(v[1])+L"."+std::to_wstring(v[2]);
}

std::optional<Release> readRelease(const wstring& json) {
    try {
        const auto root=winrt::Windows::Data::Json::JsonObject::Parse(json);
        const auto version=parseVersion(wstring{root.GetNamedString(L"tag_name")});
        if (!version) return {};
        Release found{*version,{},{}};
        for (const auto& value:root.GetNamedArray(L"assets")) {
            const auto item=value.GetObject();
            const wstring name{item.GetNamedString(L"name")};
            if (name!=programName && name!=libraryName) continue;
            const wstring url{item.GetNamedString(L"browser_download_url")}, digest{item.GetNamedString(L"digest")};
            const double size=item.GetNamedNumber(L"size");
            if (!url.starts_with(downloads) || !digest.starts_with(L"sha256:") || digest.size()!=7+64 || !(size>0 && size<=static_cast<double>(largest))) return {};
            (name==programName?found.program:found.library)={url,lower(digest.substr(7)),static_cast<uint64_t>(size)};
        }
        if (found.program.url.empty() || found.library.url.empty()) return {};
        return found;
    } catch (const winrt::hresult_error&) { return {}; }
}

static fs::path ownFile() {
    wchar_t path[2048]{};
    const DWORD count=GetModuleFileNameW(nullptr,path,2048);
    return count && count<2048?fs::path(path):fs::path{};
}
static fs::path stagingFolder() { return ownFile().parent_path()/L"update"; }
static fs::path retired(fs::path file) { return file+=L".old"; }

static std::mutex guard;
static std::condition_variable_any wake;
static bool automatic{}, asked{}, changed{};
static std::optional<UpdateNews> news;
static std::jthread worker;

// Blocks this worker only, and lets 12Bar close without waiting for the network.
// Asks for the status, because an operation can be waited on just once.
template<class Operation>
static auto finish(Operation work,std::stop_token stop,int seconds) {
    const double until=clockMs()+seconds*1000.;
    while (work.Status()==wf::AsyncStatus::Started) {
        if (stop.stop_requested() || clockMs()>until) { work.Cancel(); throw winrt::hresult_canceled(); }
        Sleep(50);
    }
    return work.GetResults();
}
static web::HttpClient client() {
    web::Filters::HttpBaseProtocolFilter filter;
    filter.AllowUI(false);
    filter.CacheControl().ReadBehavior(web::Filters::HttpCacheReadBehavior::NoCache);
    filter.CacheControl().WriteBehavior(web::Filters::HttpCacheWriteBehavior::NoCache);
    web::HttpClient http(filter);
    http.DefaultRequestHeaders().UserAgent().TryParseAdd(L"12Bar-Blood/" TB_VERSION);  // GitHub refuses requests without one
    return http;
}

static bool fetch(const web::HttpClient& http,const Asset& asset,const fs::path& to,std::stop_token stop) {
    const auto reply=finish(http.GetAsync(wf::Uri(asset.url),web::HttpCompletionOption::ResponseHeadersRead),stop,30);
    reply.EnsureSuccessStatusCode();
    const auto length=reply.Content().Headers().ContentLength();
    if (!length || length.Value()!=asset.size) return false;
    const IBuffer data=finish(reply.Content().ReadAsBufferAsync(),stop,300);
    if (data.Length()!=asset.size) return false;
    using namespace winrt::Windows::Security::Cryptography;
    const auto hash=Core::HashAlgorithmProvider::OpenAlgorithm(Core::HashAlgorithmNames::Sha256()).HashData(data);
    if (wstring{CryptographicBuffer::EncodeToHexString(hash)}!=asset.sha256) return false;
    std::ofstream file(to,std::ios::binary|std::ios::trunc);
    file.write(reinterpret_cast<const char*>(data.data()),static_cast<std::streamsize>(data.Length()));
    file.close();
    return !file.fail();
}

// Starts the new copy far enough to load its library and graphics.
static bool starts(const fs::path& program) {
    auto command=L"\""+program.wstring()+L"\" --ready";
    STARTUPINFOW info{sizeof(info)};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(program.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,program.parent_path().c_str(),&info,&process)) return false;
    DWORD code=1;
    if (WaitForSingleObject(process.hProcess,20000)!=WAIT_OBJECT_0) TerminateProcess(process.hProcess,1);
    else GetExitCodeProcess(process.hProcess,&code);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return code==0;
}

static UpdateNews check(wstring& staged,std::stop_token stop) {
    try {
        const auto http=client();
        const auto found=readRelease(wstring{finish(http.GetStringAsync(wf::Uri(latest)),stop,30)});
        if (!found) return {UpdateNews::Failed,{}};
        if (found->version<=ownVersion) return {UpdateNews::Current,{}};
        const auto version=versionText(found->version);
        if (staged==version) return {UpdateNews::Ready,version};
        staged.clear();
        const auto folder=stagingFolder();
        std::error_code ec;
        fs::create_directories(folder,ec);
        if (ec || !fetch(http,found->library,folder/libraryName,stop) || !fetch(http,found->program,folder/programName,stop) ||
            !starts(folder/programName)) return {UpdateNews::Failed,version};
        staged=version;
        return {UpdateNews::Ready,version};
    } catch (const winrt::hresult_error&) { return {UpdateNews::Failed,{}}; }
}

int checkUpdates() {
    std::ofstream report("update.txt");
    int result=8;
    std::thread([&] {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        try {
            const auto http=client();
            const auto found=readRelease(wstring{finish(http.GetStringAsync(wf::Uri(latest)),{},30)});
            report<<"Running " TB_VERSION ", newest "<<(found?winrt::to_string(versionText(found->version)):"unreadable")<<std::endl;
            if (found && fetch(http,found->library,libraryName,{}) && fetch(http,found->program,programName,{}) && starts(fs::current_path()/programName)) {
                report<<"PASS downloaded, verified and started"<<std::endl;
                result=0;
            }
        } catch (const winrt::hresult_error& e) { report<<"FAIL "<<winrt::to_string(e.message())<<std::endl; }
        winrt::uninit_apartment();
    }).join();
    return result;
}

// What the previous update left. The old copy can still be closing at first.
static void tidy() {
    const auto file=ownFile();
    std::error_code ec;
    for (const auto& old:{retired(file),retired(file.parent_path()/libraryName),stagingFolder()/programName,stagingFolder()/libraryName}) fs::remove(old,ec);
    fs::remove(stagingFolder(),ec);  // only when empty
}

void startUpdates(HWND window,bool on) {
    if (worker.joinable()) return;
    automatic=on;
    worker=std::jthread([window](std::stop_token stop) {
        SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_LOWEST);
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        wstring staged;
        auto pause=std::chrono::seconds(20);
        bool first=true;
        while (true) {
            bool manual=false, allowed=false;
            {
                std::unique_lock lock(guard);
                wake.wait_for(lock,stop,pause,[]{return asked || changed;});
                if (stop.stop_requested()) break;
                manual=std::exchange(asked,false);
                changed=false;
                allowed=automatic;
            }
            if (std::exchange(first,false)) tidy();
            pause=std::chrono::hours(6);
            if (!manual && !allowed) continue;
            auto result=check(staged,stop);
            if (stop.stop_requested()) break;
            if (result.state==UpdateNews::Failed) pause=std::chrono::minutes(10);
            result.asked=manual;
            std::lock_guard lock(guard);
            news=std::move(result);
            PostMessageW(window,wmUpdate,0,0);
        }
        winrt::uninit_apartment();
    });
}
void setUpdates(bool on) {
    std::lock_guard lock(guard);
    if (on && !automatic) changed=true;
    automatic=on;
    wake.notify_all();
}
void askForUpdate() {
    std::lock_guard lock(guard);
    asked=true;
    wake.notify_all();
}
std::optional<UpdateNews> takeUpdate() {
    std::lock_guard lock(guard);
    return std::exchange(news,std::nullopt);
}
void stopUpdates() {
    if (worker.joinable()) { worker.request_stop(); joinWorker(worker,L"updates"); }
}

// Windows lets a running program be renamed but not overwritten.
bool swapFiles(const fs::path& staged,const fs::path& home,const vector<std::pair<wstring,wstring>>& names) {
    for (const auto& [from,to]:names) if (!fs::is_regular_file(staged/from) || !fs::is_regular_file(home/to)) return false;
    size_t aside=0, placed=0;
    for (const auto& [from,to]:names) {
        if (!MoveFileExW((home/to).c_str(),retired(home/to).c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) break;
        ++aside;
        if (!MoveFileExW((staged/from).c_str(),(home/to).c_str(),MOVEFILE_WRITE_THROUGH)) break;
        ++placed;
    }
    if (placed==names.size()) return true;
    for (size_t i=aside;i-->0;) MoveFileExW(retired(home/names[i].second).c_str(),(home/names[i].second).c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
    return false;
}

bool installUpdate() {
    const auto file=ownFile();
    return !file.empty() && swapFiles(stagingFolder(),file.parent_path(),{{libraryName,libraryName},{programName,file.filename().wstring()}});
}
bool relaunch(bool updated) {
    // A renamed program still reports the name it started with.
    static const auto file=ownFile();
    auto command=L"\""+file.wstring()+(updated?L"\" --updated":L"\" --startup");
    STARTUPINFOW info{sizeof(info)};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(file.c_str(),command.data(),nullptr,nullptr,FALSE,0,nullptr,file.parent_path().c_str(),&info,&process)) return false;
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}
