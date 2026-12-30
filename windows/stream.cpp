#include "stream.hpp"
#include "child.hpp"
#include "features.hpp"
#include <winrt/base.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.h>
#include <winrt/Windows.Media.Core.h>
#include <winrt/Windows.Media.MediaProperties.h>
#include <winrt/Windows.Media.Playback.h>
#include <winrt/Windows.Media.Streaming.Adaptive.h>
#include <winrt/Windows.Security.Cryptography.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Web.Http.h>
#include <winrt/Windows.Web.Http.Filters.h>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

using namespace winrt::Windows::Data::Json;
using namespace winrt::Windows::Foundation;
using namespace winrt::Windows::Media::Core;
using namespace winrt::Windows::Media::Playback;
using namespace winrt::Windows::Media::Streaming::Adaptive;
using namespace winrt::Windows::Web::Http;
using std::chrono::milliseconds;

// ---- Live streams ----
// YouTube sends live sound as bare AAC segments, which Windows' own playlist
// reader never starts. They are fetched here and handed over frame by frame.

SoundList readSoundList(const wstring& text,const wstring& base) {
    SoundList list;
    std::wistringstream lines(text);
    wstring line;
    if (!std::getline(lines,line) || !line.starts_with(L"#EXTM3U")) { list.sealed=true; return list; }
    while (std::getline(lines,line)) {
        while (!line.empty() && line.back()<=L' ') line.pop_back();
        if (line.empty()) continue;
        if (line.starts_with(L"#EXT-X-MEDIA-SEQUENCE:")) list.first=_wtoi64(line.c_str()+22);
        else if (line.starts_with(L"#EXT-X-TARGETDURATION:")) list.target=std::clamp(_wtof(line.c_str()+22),1.,20.);
        else if (line.starts_with(L"#EXT-X-ENDLIST")) list.ended=true;
        else if (line.starts_with(L"#EXT-X-STREAM-INF") || line.starts_with(L"#EXT-X-MAP") || line.starts_with(L"#EXT-X-BYTERANGE") ||
            (line.starts_with(L"#EXT-X-KEY") && line.find(L"METHOD=NONE")==wstring::npos)) list.sealed=true;
        else if (line[0]!=L'#') {
            if (line.find(L"://")!=wstring::npos) list.parts.push_back(line);
            else try { list.parts.emplace_back(Uri(base,line).AbsoluteUri()); } catch (const winrt::hresult_error&) { list.sealed=true; }
        }
    }
    return list;
}

SoundFormat splitSound(const BYTE* d,size_t size,vector<vector<BYTE>>& frames) {
    static constexpr unsigned rates[]={96000,88200,64000,48000,44100,32000,24000,22050,16000,12000,11025,8000,7350};
    size_t at=0;
    while (at+10<=size && memcmp(d+at,"ID3",3)==0)
        at+=10+(static_cast<size_t>(d[at+6]&127)<<21|static_cast<size_t>(d[at+7]&127)<<14|static_cast<size_t>(d[at+8]&127)<<7|(d[at+9]&127));
    SoundFormat format;
    while (at+7<=size && d[at]==0xff && (d[at+1]&0xf6)==0xf0) {
        const size_t length=static_cast<size_t>(d[at+3]&3)<<11|static_cast<size_t>(d[at+4])<<3|d[at+5]>>5;
        const unsigned rate=(d[at+2]>>2)&15;
        if (length<7 || length>size-at || rate>=std::size(rates)) break;
        if (!format.rate) format={rates[rate],static_cast<unsigned>((d[at+2]&1)<<2|d[at+3]>>6)};
        frames.emplace_back(d+at,d+at+length);
        at+=length;
    }
    return format;
}

// Waits for a Windows request without outliving the reason for it. Its status is
// read, because C++/WinRT's own timed wait works only once for each request.
template<class Operation,class Stop>
static bool finished(const Operation& work,int timeoutMs,Stop stopped) {
    const double until=clockMs()+timeoutMs;
    while (work.Status()==AsyncStatus::Started) {
        if (stopped() || clockMs()>until) { work.Cancel(); return false; }
        Sleep(10);
    }
    return work.Status()==AsyncStatus::Completed;
}

struct Feed {
    std::mutex lock;
    std::condition_variable_any changed;
    std::deque<vector<BYTE>> frames;
    SoundFormat format;
    bool ended{}, closed{}, foreign{};  // foreign: Windows' reader has to try
    long long sent{};
    std::jthread reader;
    ~Feed() { close(); }
    void close() {
        { std::lock_guard hold(lock); closed=true; frames.clear(); }
        changed.notify_all();
        if (reader.joinable()) { reader.request_stop(); reader.join(); }
    }
    double buffered() const { return format.rate?static_cast<double>(frames.size())*1024./format.rate:0; }
    void finish(bool other=false) {
        { std::lock_guard hold(lock); ended=true; foreign=other; }
        changed.notify_all();
    }
    void read(std::stop_token stop,const wstring& link);
    void fill(const MediaStreamSourceSampleRequest& request);
};

void Feed::read(std::stop_token stop,const wstring& link) {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    try {
        Filters::HttpBaseProtocolFilter filter;
        filter.CacheControl().ReadBehavior(Filters::HttpCacheReadBehavior::NoCache);
        filter.CacheControl().WriteBehavior(Filters::HttpCacheWriteBehavior::NoCache);
        filter.AllowUI(false);
        const HttpClient web(filter);
        const auto gone=[&]{return stop.stop_requested();};
        const auto rest=[&](double seconds) {
            std::unique_lock hold(lock);
            changed.wait_for(hold,stop,milliseconds(static_cast<int>(seconds*1000)),[]{return false;});
        };
        long long next=-1;
        int misses=0;
        while (!gone()) {
            SoundList list;
            bool got=false;
            try {
                const auto ask=web.GetStringAsync(Uri(link));
                if (finished(ask,10000,gone)) { list=readSoundList(wstring(ask.GetResults()),link); got=true; }
            } catch (const winrt::hresult_error&) {}
            if (!got) {
                if (++misses>=5) break;
                rest(1);
                continue;
            }
            if (list.sealed) { finish(true); break; }
            const auto end=list.first+static_cast<long long>(list.parts.size());
            // A few seconds behind the newest part, or from the top of a finished one.
            const auto start=list.ended?list.first:std::max(list.first,end-std::max(3ll,static_cast<long long>(6/list.target)));
            if (next<list.first || next>end+30) next=start;
            for (;next<end && !gone();++next) {
                {
                    std::unique_lock hold(lock);
                    if (!changed.wait(hold,stop,[&]{return closed || buffered()<12;}) || closed) return;
                }
                vector<vector<BYTE>> fresh;
                SoundFormat found;
                bool arrived=false;
                try {
                    const auto ask=web.GetBufferAsync(Uri(list.parts[static_cast<size_t>(next-list.first)]));
                    if (finished(ask,10000,gone)) {
                        const auto bytes=ask.GetResults();
                        found=splitSound(bytes.data(),bytes.Length(),fresh);
                        arrived=true;
                    }
                } catch (const winrt::hresult_error&) {}
                if (gone()) break;
                if (!arrived) {
                    // An hour of parts stays listed, so a refusal means the link expired.
                    if (++misses>=5) { finish(); return; }
                    rest(.5);
                    continue;
                }
                if (!found.rate) { finish(!format.rate); return; }
                misses=0;
                {
                    std::lock_guard hold(lock);
                    if (!format.rate) format=found;
                    // A new format needs a new player.
                    if (format.rate!=found.rate || format.channels!=found.channels) { ended=true; }
                    else for (auto& frame:fresh) frames.push_back(std::move(frame));
                }
                changed.notify_all();
                if (ended) return;
            }
            if (list.ended) break;
            rest(std::clamp(list.target/2,.5,5.));
        }
    } catch (const winrt::hresult_error&) {}
    finish(foreign);
}

// No sample means the end, which the owner answers by looking the link up again.
void Feed::fill(const MediaStreamSourceSampleRequest& request) {
    vector<BYTE> frame;
    long long index=0;
    {
        std::unique_lock hold(lock);
        changed.wait_for(hold,std::chrono::seconds(20),[&]{return closed || ended || !frames.empty();});
        if (closed || frames.empty()) return;
        frame=std::move(frames.front());
        frames.pop_front();
        index=sent++;
    }
    changed.notify_all();
    const auto at=[&](long long n){return TimeSpan(n*1024*10'000'000/format.rate);};
    const auto sample=MediaStreamSample::CreateFromBuffer(winrt::Windows::Security::Cryptography::CryptographicBuffer::CreateFromByteArray(frame),at(index));
    sample.Duration(at(index+1)-at(index));
    request.Sample(sample);
}

// ---- Looking a link up ----

struct Found { wstring url, title, artist, image; bool live{}, playlist{}; double from{}; };  // from: refused before this Unix time
struct Trouble { wstring text; bool account{}, missing{}; };

static wstring finder() {
    if (auto path=onPath(L"yt-dlp.exe");!path.empty()) return path;
    wchar_t folder[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA",folder,MAX_PATH)) return {};
    const auto path=fs::path(folder)/L"Microsoft/WinGet/Links/yt-dlp.exe";
    std::error_code ec;
    return fs::exists(path,ec)?path.wstring():L"";
}

static wstring field(const JsonObject& o,const wchar_t* key) {
    return o.HasKey(key) && o.Lookup(key).ValueType()==JsonValueType::String?wstring(o.GetNamedString(key)):L"";
}

static Trouble explain(const std::string& output) {
    const auto low=[&]{ auto s=output; for (auto& c:s) c=static_cast<char>(tolower(static_cast<unsigned char>(c))); return s; }();
    const auto has=[&](const char* text){return low.find(text)!=std::string::npos;};
    if (has("not currently live") || has("live event will begin") || has("premieres in") || has("live event has ended")) return {L"That channel is not live right now."};
    if (has("sign in") || has("not a bot") || has("log in") || has("login") || has("cookies") || has("private video") || has("members") || has("premium"))
        return {L"YouTube wants an account for that link.",true};
    const auto from=output.find("ERROR: ");
    auto line=from==std::string::npos?std::string():output.substr(from+7,output.find_first_of("\r\n",from)-from-7);
    // yt-dlp starts with "[site] id: ".
    if (const auto tag=line.find("] "), name=line.find(": ",tag==std::string::npos?0:tag); line.starts_with("[") && name!=std::string::npos) line=line.substr(name+2);
    if (line.size()>140) line=line.substr(0,140);
    return {L"12Bar could not find sound at that link. "+(line.empty()?wstring(L"Updating yt-dlp may help."):wstring(winrt::to_hstring(line))),false,has("does not exist") || has("unavailable")};
}

static fs::path streamFolder() {
    const auto folder=configPath().parent_path()/L"stream";
    std::error_code ec;
    fs::create_directories(folder,ec);
    return folder;
}

template<class Stop>
static std::optional<Found> lookUp(const wstring& tool,const wstring& link,bool account,Trouble& trouble,Stop stopped) {
    const auto folder=streamFolder();
    const auto jar=folder/(L"session-"+std::to_wstring(GetCurrentProcessId())+L".txt");
    // yt-dlp reads an account only from a plain file. It exists while yt-dlp runs.
    struct Erase { fs::path path; ~Erase() { std::error_code ec; fs::remove(path,ec); } } erase{jar};
    const auto version=accountVersion();
    auto command=L"\""+tool+L"\" --ignore-config --no-plugin-dirs --no-playlist --playlist-items 1 --no-warnings --socket-timeout 10 --skip-download "
        L"-f \"ba[ext=m4a][protocol=https]/ba[protocol^=m3u8]/ba[protocol^=http][protocol!*=dash]/b[protocol^=http][protocol!*=dash]/ba/b\" "
        L"--print \"%(.{url,protocol,title,fulltitle,uploader,channel,artist,is_live,thumbnail,available_at})j\" ";
    if (account) {
        std::ofstream file(jar,std::ios::binary|std::ios::trunc);
        file<<accountCookies();
        file.close();
        command+=L"--cookies \""+jar.wstring()+L"\" ";
    }
    Child child;
    trouble={L"12Bar could not start yt-dlp."};
    if (!child.start(command+L"-- \""+link+L"\"",folder,true)) return {};
    child.endInput();
    std::string output,line;
    const double until=clockMs()+45000;
    for (int state=0;(state=child.line(line))>=0;) {
        if (state) { output+=line+"\n"; continue; }
        if (stopped()) return {};
        if (clockMs()>until) { trouble={L"That link took too long to answer."}; return {}; }
        Sleep(20);
    }
    output+=child.rest();
    child.exitCode(3000);
    if (account) {
        std::ifstream file(jar,std::ios::binary);
        refreshCookies({std::istreambuf_iterator<char>(file),{}},version);
    }
    trouble=explain(output);
    const auto from=output.find("{\"");
    if (from==std::string::npos) return {};
    try {
        const auto o=JsonObject::Parse(winrt::to_hstring(output.substr(from,output.find('\n',from)-from)));
        Found f;
        f.url=field(o,L"url");
        if (!f.url.starts_with(L"https://") && !f.url.starts_with(L"http://")) return {};
        f.live=o.HasKey(L"is_live") && o.Lookup(L"is_live").ValueType()==JsonValueType::Boolean && o.GetNamedBoolean(L"is_live");
        f.playlist=field(o,L"protocol").starts_with(L"m3u8");
        f.title=field(o,L"title");
        // yt-dlp dates a live title, as in "Name 2026-12-30 03:05".
        if (f.live && f.title.size()>17 && f.title[f.title.size()-3]==L':' && f.title[f.title.size()-6]==L' ' && f.title[f.title.size()-17]==L' ') f.title.resize(f.title.size()-17);
        for (auto key:{L"artist",L"channel",L"uploader"}) if (f.artist.empty()) f.artist=field(o,key);
        f.image=field(o,L"thumbnail");
        if (o.HasKey(L"available_at") && o.Lookup(L"available_at").ValueType()==JsonValueType::Number) f.from=o.GetNamedNumber(L"available_at");
        return f;
    } catch (const winrt::hresult_error&) { return {}; }
}

// ---- The player ----

struct Order {
    enum Kind { Play, Toggle, Stop, Ended, Broken } kind{};
    wstring link, title;
    unsigned player{};  // which source an Ended or Broken is about
};
static std::mutex guard;
static std::condition_variable_any wake;
static std::deque<Order> orders;
static std::optional<StreamNews> news;
static std::jthread worker;
static std::atomic<HWND> listener{};
static std::atomic<unsigned> serial{};     // rises with every Play and Stop
static std::atomic<bool> sounding{};
static bool muted{};                       // --stream-check
static std::atomic<long long> checkedAt{};
static wstring lastError;                  // guarded

static void tell(StreamNews::State state,wstring text={}) {
    std::lock_guard hold(guard);
    news=StreamNews{state,std::move(text)};
    PostMessageW(listener,wmStream,0,0);
}
static void give(Order order) {
    std::lock_guard hold(guard);
    if (order.kind==Order::Play || order.kind==Order::Stop) ++serial;
    orders.push_back(std::move(order));
    wake.notify_all();
}

class Player {
    MediaPlayer player{nullptr};
    std::shared_ptr<Feed> feed;
    std::stop_token stop;
    wstring link, name;
    unsigned source{}, order{};
    int tries{};
    double openedAt{};
    bool live{};

    bool stale() const { return stop.stop_requested() || order!=serial; }

    void prepare() {
        if (player) return;
        player=MediaPlayer();
        player.AudioCategory(MediaPlayerAudioCategory::Media);
        player.IsMuted(muted);
        player.MediaEnded([this](auto&&,auto&&){give({Order::Ended,{},{},current});});
        player.MediaFailed([this](auto&&,const MediaPlayerFailedEventArgs& args) {
            wchar_t code[64]{};
            swprintf_s(code,L"error %d, 0x%08X",static_cast<int>(args.Error()),static_cast<unsigned>(args.ExtendedErrorCode()));
            give({Order::Broken,code,{},current});
        });
        player.PlaybackSession().PlaybackStateChanged([](const MediaPlaybackSession& session,auto&&) {
            const auto state=session.PlaybackState();
            sounding=state==MediaPlaybackState::Playing || state==MediaPlaybackState::Buffering;
            PostMessageW(listener,wmStream,0,0);
        });
    }
    std::atomic<unsigned> current{};

    void clear() {
        current=++source;
        // The feed closes first, because the player waits for its samples.
        if (feed) feed->close();
        if (player) player.Source(nullptr);
        feed.reset();
        sounding=false;
    }

    MediaSource liveSource(const Found& found) {
        feed=std::make_shared<Feed>();
        feed->reader=std::jthread([raw=feed.get(),url=found.url](std::stop_token token){raw->read(token,url);});
        SoundFormat format;
        {
            std::unique_lock hold(feed->lock);
            const double until=clockMs()+20000;
            while (feed->frames.empty() && !feed->ended && !stale() && clockMs()<until) feed->changed.wait_for(hold,milliseconds(100));
            format=feed->format;
            if (feed->frames.empty() && !feed->foreign) return nullptr;
        }
        if (!format.rate) {
            feed->close();
            feed.reset();
            const auto ask=AdaptiveMediaSource::CreateFromUriAsync(Uri(found.url));
            if (!finished(ask,15000,[&]{return stale();}) || ask.GetResults().Status()!=AdaptiveMediaSourceCreationStatus::Success) return nullptr;
            return MediaSource::CreateFromAdaptiveMediaSource(ask.GetResults().MediaSource());
        }
        const auto kind=winrt::Windows::Media::MediaProperties::AudioEncodingProperties::CreateAacAdts(format.rate,format.channels?format.channels:2,128000);
        MediaStreamSource stream{AudioStreamDescriptor(kind)};
        stream.CanSeek(false);
        stream.IsLive(found.live);
        stream.BufferTime(milliseconds(500));
        stream.SampleRequested([held=std::weak_ptr(feed)](auto&&,const MediaStreamSourceSampleRequestedEventArgs& args) {
            if (const auto f=held.lock()) f->fill(args.Request());
        });
        return MediaSource::CreateFromMediaStreamSource(stream);
    }

    void open(TimeSpan from) {
        clear();
        tell(StreamNews::Finding);
        const auto tool=finder();
        if (tool.empty()) { tell(StreamNews::Failed,L"Background sound needs yt-dlp. Install it with: winget install yt-dlp.yt-dlp"); return; }
        Trouble trouble;
        const auto stopped=[&]{return stale();};
        const auto host=linkHost(link);
        const bool youtube=host==L"youtu.be" || host==L"youtube.com" || host.ends_with(L".youtube.com");
        auto found=lookUp(tool,link,false,trouble,stopped);
        // The account goes along only when YouTube refuses without one.
        if (!found && !stale() && youtube && (trouble.account || trouble.missing) && signedIn()) found=lookUp(tool,link,true,trouble,stopped);
        if (stale()) return;
        if (!found) {
            if (trouble.account && !youtube) trouble.text=L"That site wants an account, and 12Bar can only sign in to YouTube.";
            else if (trouble.account) trouble.text+=signedIn()?L" Your account may not have access, or needs signing in again.":L" Sign in from the media panel and try again.";
            tell(StreamNews::Failed,trouble.text);
            return;
        }
        live=found->live;
        // YouTube turns a new link away for its first few seconds.
        const auto unixNow=[]{return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();};
        for (const double until=std::min(found->from+.3,unixNow()+20);unixNow()<until;Sleep(50)) if (stale()) return;
        try {
            prepare();
            const auto media=found->playlist?liveSource(*found):MediaSource::CreateFromUri(Uri(found->url));
            if (stale()) { clear(); return; }
            if (!media) { clear(); tell(StreamNews::Failed,L"That stream did not start."); return; }
            MediaPlaybackItem item(media);
            const auto show=item.GetDisplayProperties();
            show.Type(winrt::Windows::Media::MediaPlaybackType::Music);
            show.MusicProperties().Title(found->title.empty()?name:found->title);
            show.MusicProperties().Artist(found->artist);
            if (found->image.starts_with(L"https://")) try {
                show.Thumbnail(winrt::Windows::Storage::Streams::RandomAccessStreamReference::CreateFromUri(Uri(found->image)));
            } catch (const winrt::hresult_error&) {}
            item.ApplyDisplayProperties(show);
            player.Source(item);
            if (from.count()>0 && !live && !feed) player.PlaybackSession().Position(from);
            player.Play();
            openedAt=clockMs();
            tell(StreamNews::Playing);
        } catch (const winrt::hresult_error&) {
            clear();
            tell(StreamNews::Failed,L"Windows could not play that link.");
        }
    }

    void recover(bool broken,const wstring& why) {
        if (broken) { std::lock_guard hold(guard); lastError=why; }
        // A live link expires after some hours, and a paused one may too.
        const auto at=player?player.PlaybackSession().Position():TimeSpan{};
        if (!broken && !live) { clear(); tell(StreamNews::Idle); return; }
        if (clockMs()-openedAt>60000) tries=0;
        if (++tries>3) { clear(); tell(StreamNews::Failed,L"The stream stopped and did not come back."); return; }
        for (int i=0;i<(tries-1)*30 && !stale();++i) Sleep(100);
        if (!stale()) open(at);
    }

public:
    explicit Player(std::stop_token token):stop(std::move(token)) {}
    void run(const Order& next,unsigned at) {
        switch (next.kind) {
        case Order::Play:
            order=at; link=next.link; name=next.title; tries=0;
            if (!stale()) open({});
            break;
        case Order::Stop: clear(); tell(StreamNews::Idle); break;
        case Order::Ended: case Order::Broken:
            if (next.player==source && !stale()) recover(next.kind==Order::Broken,next.link);
            break;
        case Order::Toggle: {
            if (!player || !player.Source()) break;
            const auto state=player.PlaybackSession().PlaybackState();
            if (state==MediaPlaybackState::Playing || state==MediaPlaybackState::Buffering || state==MediaPlaybackState::Opening) player.Pause();
            else player.Play();
            break;
        }
        }
        if (muted && player) checkedAt=player.PlaybackSession().Position().count();
    }
    void poll() { if (muted && player) checkedAt=player.PlaybackSession().Position().count(); }
    void close() { clear(); if (player) player.Close(); player=nullptr; }
};

static void begin() {
    if (worker.joinable()) return;
    worker=std::jthread([](std::stop_token stop) {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        {
            // Left behind only if 12Bar was killed during a lookup.
            std::error_code ec;
            for (const auto& file:fs::directory_iterator(streamFolder(),ec)) if (file.path().filename().wstring().starts_with(L"session-")) fs::remove(file.path(),ec);
            Player player(stop);
            while (!stop.stop_requested()) {
                Order next;
                unsigned at=0;
                {
                    std::unique_lock hold(guard);
                    const auto some=[]{return !orders.empty();};
                    if (muted) wake.wait_for(hold,stop,milliseconds(200),some);
                    else wake.wait(hold,stop,some);
                    if (stop.stop_requested()) break;
                    if (orders.empty()) { hold.unlock(); player.poll(); continue; }
                    next=std::move(orders.front());
                    orders.pop_front();
                    // Only the newest Play matters. An older one finds itself stale.
                    unsigned later=0;
                    for (const auto& o:orders) later+=o.kind==Order::Play || o.kind==Order::Stop;
                    at=serial-later;
                }
                try { player.run(next,at); } catch (const winrt::hresult_error&) { tell(StreamNews::Failed,L"Windows could not play that link."); }
            }
            try { player.close(); } catch (const winrt::hresult_error&) {}
        }
        winrt::uninit_apartment();
    });
}

void playStream(HWND window,const wstring& link,const wstring& title) {
    listener=window;
    begin();
    give({Order::Play,link,title});
}
void toggleStream() { if (worker.joinable()) give({Order::Toggle}); }
void stopStream() { if (worker.joinable()) give({Order::Stop}); }
void closeStream() {
    if (!worker.joinable()) return;
    ++serial;
    worker.request_stop();
    joinWorker(worker,L"background sound");
    std::lock_guard hold(guard);
    orders.clear(); news.reset(); sounding=false;
}
std::optional<StreamNews> takeStream() { std::lock_guard hold(guard); return std::exchange(news,std::nullopt); }
bool streamSounding() { return sounding; }

bool ownSession(const wstring& app) {
    static const wstring mine=[]{
        wchar_t path[2048]{};
        GetModuleFileNameW(nullptr,path,2048);
        return lower(fs::path(path).filename().wstring());
    }();
    return lower(app).ends_with(mine);
}

int checkStream(const wstring& link) {
    std::ofstream out("stream.txt");
    muted=true;
    const HWND owner=CreateWindowExW(0,L"STATIC",nullptr,0,0,0,0,0,HWND_MESSAGE,nullptr,GetModuleHandleW(nullptr),nullptr);
    const double from=clockMs();
    playStream(owner,link,L"Check");
    double began=0;
    bool ok=false, paused=false, resumed=false;
    long long held=0;
    for (;clockMs()-from<90000;Sleep(50)) {
        if (const auto now=takeStream()) {
            out<<static_cast<int>(clockMs()-from)<<" ms, state "<<now->state<<" "<<winrt::to_string(now->text);
            { std::lock_guard hold(guard); if (!lastError.empty()) out<<" ("<<winrt::to_string(std::exchange(lastError,{}))<<")"; }
            out<<std::endl;
            if (now->state==StreamNews::Failed) break;
            if (now->state==StreamNews::Playing) began=clockMs();
        }
        if (!began) continue;
        const double age=clockMs()-began;
        if (age>12000 && !paused) { out<<"after 12 s, position "<<static_cast<double>(checkedAt)/1e7<<std::endl; paused=true; toggleStream(); }
        if (age>13000 && !held) { held=checkedAt; if (sounding) { out<<"did not pause\n"; break; } }
        if (age>16000 && !resumed) { if (checkedAt>held+2'000'000) { out<<"moved while paused\n"; break; } resumed=true; toggleStream(); }
        if (age>20000) {
            out<<"after resuming, position "<<static_cast<double>(checkedAt)/1e7<<", held "<<static_cast<double>(held)/1e7<<std::endl;
            ok=held>80'000'000 && checkedAt>held+20'000'000 && sounding;
            break;
        }
    }
    const double closing=clockMs();
    closeStream();
    out<<(ok?"PASS":"FAILED")<<", closed in "<<static_cast<int>(clockMs()-closing)<<" ms\n";
    DestroyWindow(owner);
    return ok?0:8;
}
