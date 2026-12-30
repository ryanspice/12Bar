#include "features.hpp"
#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Web.Http.h>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

// Turns typed text into a web address, or nothing. Only http and https pass,
// because the result is handed to Windows to open.
wstring webLink(const wstring& typed) {
    const auto first=typed.find_first_not_of(L" \t\r\n");
    if (first==wstring::npos) return {};
    auto link=typed.substr(first,typed.find_last_not_of(L" \t\r\n")-first+1);
    const auto scheme=link.find(L"://");
    if (scheme==wstring::npos) link=L"https://"+link;
    else {
        const auto name=lower(link.substr(0,scheme));
        if (name!=L"http" && name!=L"https") return {};
        link=name+link.substr(scheme);
    }
    if (link.size()>1024) return {};
    for (auto c:link) if (c<=L' ' || c==L'"' || c==L'<' || c==L'>' || c==L'\\' || c==0x7f) return {};
    const auto host=linkHost(link);
    const auto dot=host.find(L'.');
    if (dot==wstring::npos || dot==0 || host.back()==L'.' || host.find(L'@')!=wstring::npos) return {};
    return link;
}

wstring linkHost(const wstring& link) {
    const auto start=link.find(L"://");
    if (start==wstring::npos) return {};
    auto host=lower(link.substr(start+3,link.find_first_of(L"/?#",start+3)-start-3));
    return host.starts_with(L"www.")?host.substr(4):host;
}

wstring stationTitle(const Station& s) {
    if (!s.title.empty()) return s.title;
    const auto start=s.url.find(L"://");
    auto text=s.url.substr(start==wstring::npos?0:start+3);
    return text.starts_with(L"www.")?text.substr(4):text;
}

static std::mutex guard;
static std::condition_variable_any wake;
static std::deque<wstring> wanted;
static vector<Station> named;
static std::jthread worker;

// YouTube names its own videos. No other site is contacted.
static wstring youtubeTitle(const wstring& link) {
    using namespace winrt::Windows::Foundation;
    try {
        const Uri ask(L"https://www.youtube.com/oembed?format=json&url="+winrt::hstring(Uri::EscapeComponent(link)));
        auto reply=winrt::Windows::Web::Http::HttpClient().GetStringAsync(ask);
        if (reply.wait_for(std::chrono::seconds(6))!=AsyncStatus::Completed) { reply.Cancel(); return {}; }
        wstring title{winrt::Windows::Data::Json::JsonObject::Parse(reply.GetResults()).GetNamedString(L"title",L"")};
        for (auto& c:title) if (c<L' ') c=L' ';
        return title.substr(0,200);
    } catch (const winrt::hresult_error&) { return {}; }
}

void requestTitle(HWND window,const wstring& link) {
    const auto host=linkHost(link);
    if (host!=L"youtube.com" && host!=L"youtu.be" && host!=L"m.youtube.com" && host!=L"music.youtube.com") return;
    std::lock_guard lock(guard);
    wanted.push_back(link);
    if (!worker.joinable()) worker=std::jthread([window](std::stop_token stop) {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        while (true) {
            wstring next;
            {
                std::unique_lock hold(guard);
                if (!wake.wait(hold,stop,[]{return !wanted.empty();})) break;
                next=std::move(wanted.front());
                wanted.pop_front();
            }
            auto title=youtubeTitle(next);
            if (stop.stop_requested()) break;
            if (title.empty()) continue;
            std::lock_guard hold(guard);
            named.push_back({next,std::move(title)});
            PostMessageW(window,wmTitles,0,0);
        }
        winrt::uninit_apartment();
    });
    wake.notify_one();
}
vector<Station> takeTitles() {
    std::lock_guard lock(guard);
    return std::exchange(named,{});
}
void stopTitles() {
    if (worker.joinable()) { worker.request_stop(); joinWorker(worker,L"link titles"); }
}
