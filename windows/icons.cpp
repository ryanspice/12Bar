#include "host.hpp"
#include <mutex>
#include <thread>

// HICON decodes to straight BGRA on Windows. Direct2D needs PBGRA.
ComPtr<IWICBitmap> convertIcon(IWICImagingFactory* wic,HICON icon) {
    ComPtr<IWICBitmap> raw, bitmap;
    ComPtr<IWICFormatConverter> converter;
    if (icon && SUCCEEDED(wic->CreateBitmapFromHICON(icon,&raw)) &&
        SUCCEEDED(wic->CreateFormatConverter(&converter)) &&
        SUCCEEDED(converter->Initialize(raw.Get(),GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)))
        wic->CreateBitmapFromSource(converter.Get(),WICBitmapCacheOnLoad,&bitmap);
    return bitmap;
}

ComPtr<IWICBitmap> readIcon(IWICImagingFactory* wic,const Target& t) {
    ComPtr<IWICBitmap> bitmap;
    HICON icon=nullptr;
    if (t.hwnd && t.live()) {
        DWORD_PTR value=0;
        if (SendMessageTimeoutW(t.hwnd,WM_GETICON,ICON_BIG,0,SMTO_ABORTIFHUNG|SMTO_BLOCK,18,&value) && value)
            icon=CopyIcon(reinterpret_cast<HICON>(value));
        if (!icon) {
            auto native=reinterpret_cast<HICON>(GetClassLongPtrW(t.hwnd,GCLP_HICON));
            if (native) icon=CopyIcon(native);
        }
    }
    if (!icon && (isShellPath(t.path) || lower(t.path).ends_with(L".lnk"))) {  // also avoids the shortcut arrow
        ComPtr<IShellItemImageFactory> source;
        HBITMAP picture=nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(t.path.c_str(),nullptr,IID_PPV_ARGS(&source))) &&
            SUCCEEDED(source->GetImage({64,64},SIIGBF_ICONONLY,&picture))) {
            wic->CreateBitmapFromHBITMAP(picture,nullptr,WICBitmapUsePremultipliedAlpha,&bitmap);
            DeleteObject(picture);
            if (bitmap) return bitmap;
        }
    }
    if (!icon && !t.path.empty() && !isShellPath(t.path) && !t.path.starts_with(L"\\\\")) {
        SHFILEINFOW info{};
        if (SHGetFileInfoW(t.path.c_str(),0,&info,sizeof(info),SHGFI_ICON|SHGFI_LARGEICON)) icon=info.hIcon;
    }
    if (icon) {
        bitmap=convertIcon(wic,icon);
        DestroyIcon(icon);
    }
    return bitmap;
}

static std::mutex mutex;
static std::jthread worker;
static HANDLE wake{};
static vector<std::pair<wstring,Target>> wanted;
static wstring current;
static std::map<wstring,Pixels> done;
static constexpr size_t backlog=24;  // a full rail and one page of results

static Pixels copyOut(IWICBitmap* image) {
    Pixels out;
    WICPixelFormatGUID kind{};
    if (!image || FAILED(image->GetPixelFormat(&kind)) || kind!=GUID_WICPixelFormat32bppPBGRA ||
        FAILED(image->GetSize(&out.width,&out.height)) || !out.width || !out.height || out.width>1024 || out.height>1024) return {};
    out.bytes.resize(static_cast<size_t>(out.width)*out.height*4);
    if (FAILED(image->CopyPixels(nullptr,out.width*4,static_cast<UINT>(out.bytes.size()),out.bytes.data()))) return {};
    return out;
}

static void load(HWND window,std::stop_token stop) {
    SetThreadPriority(GetCurrentThread(),THREAD_PRIORITY_LOWEST);
    if (FAILED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED|COINIT_DISABLE_OLE1DDE))) return;
    {
        ComPtr<IWICImagingFactory> factory;
        CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory));
        while (!stop.stop_requested()) {
            std::pair<wstring,Target> item;
            {
                std::lock_guard lock(mutex);
                if (!wanted.empty()) { item=std::move(wanted.back()); wanted.pop_back(); }
                current=item.first;  // newest is on screen
            }
            if (item.first.empty()) {
                // Shell extensions may leave windows here, so keep answering them.
                MsgWaitForMultipleObjectsEx(1,&wake,INFINITE,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
                MSG msg{};
                while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) DispatchMessageW(&msg);
                continue;
            }
            auto pixels=factory?copyOut(readIcon(factory.Get(),item.second).Get()):Pixels{};
            std::lock_guard lock(mutex);
            const bool first=done.empty();
            current.clear();
            done[item.first]=std::move(pixels);
            if (first) PostMessageW(window,wmIcons,0,0);
        }
    }
    CoUninitialize();
}

void startIcons(HWND window) {
    wake=CreateEventW(nullptr,FALSE,FALSE,nullptr);
    require(wake!=nullptr,"icon worker");
    worker=std::jthread([window](std::stop_token stop){ load(window,stop); });
}
void stopIcons() {
    if (!worker.joinable()) return;
    worker.request_stop();
    SetEvent(wake);
    joinWorker(worker,L"icons");
    CloseHandle(wake); wake=nullptr;
    wanted.clear(); done.clear();
}
bool requestIcon(const wstring& key,const Target& target) {
    if (!worker.joinable()) return false;
    std::lock_guard lock(mutex);
    if (key==current || done.contains(key)) return true;
    // Typing passes many results. Forget the oldest; they ask again if painted.
    const auto it=std::find_if(wanted.begin(),wanted.end(),[&](const auto& item){return item.first==key;});
    if (it!=wanted.end()) { std::rotate(it,it+1,wanted.end()); return true; }
    if (wanted.size()>=backlog) wanted.erase(wanted.begin());
    wanted.emplace_back(key,target);
    SetEvent(wake);
    return true;
}
std::map<wstring,Pixels> takeIcons() {
    std::lock_guard lock(mutex);
    return std::exchange(done,{});
}
