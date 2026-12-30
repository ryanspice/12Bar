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

ComPtr<IWICBitmap> resizeIcon(IWICImagingFactory* wic,IWICBitmap* image,UINT size) {
    ComPtr<IWICBitmapScaler> scaler;
    ComPtr<IWICBitmap> bitmap;
    if (image && SUCCEEDED(wic->CreateBitmapScaler(&scaler)) &&
        SUCCEEDED(scaler->Initialize(image,size,size,WICBitmapInterpolationModeHighQualityCubic)))
        wic->CreateBitmapFromSource(scaler.Get(),WICBitmapCacheOnLoad,&bitmap);
    return bitmap;
}

static vector<BYTE> pixelsOf(IWICBitmap* image,UINT& w,UINT& h) {
    if (!image || FAILED(image->GetSize(&w,&h)) || !w || !h || w>1024 || h>1024) return {};
    vector<BYTE> bytes(static_cast<size_t>(w)*h*4);
    if (FAILED(image->CopyPixels(nullptr,w*4,static_cast<UINT>(bytes.size()),bytes.data()))) return {};
    return bytes;
}

// Whether two pictures show the same thing, at whatever size they come.
static bool alike(IWICImagingFactory* wic,IWICBitmap* a,IWICBitmap* b) {
    UINT w=0,h=0;
    const auto one=pixelsOf(resizeIcon(wic,a,24).Get(),w,h), two=pixelsOf(resizeIcon(wic,b,24).Get(),w,h);
    if (one.empty() || one.size()!=two.size()) return false;
    int apart=0, covered=0;
    for (size_t i=0;i<one.size();++i) { apart+=std::abs(one[i]-two[i]); if (i%4==3) covered+=4*std::max(one[i],two[i]); }
    return covered>0 && apart*100<covered*12;
}

// Windows puts a small icon in the middle of the size that was asked for.
static bool filled(IWICBitmap* image) {
    UINT w=0,h=0,left=~0u,right=0,top=~0u,bottom=0;
    const auto bytes=pixelsOf(image,w,h);
    for (UINT y=0;y<h && !bytes.empty();++y) for (UINT x=0;x<w;++x) if (bytes[(static_cast<size_t>(y)*w+x)*4+3]>16) {
        left=std::min(left,x); right=std::max(right,x); top=std::min(top,y); bottom=std::max(bottom,y);
    }
    return left<=right && std::max(right-left,bottom-top)*10>=w*6;
}

static ComPtr<IWICBitmap> shellIcon(IWICImagingFactory* wic,const wstring& path) {
    ComPtr<IShellItemImageFactory> source;
    ComPtr<IWICBitmap> bitmap;
    if (FAILED(SHCreateItemFromParsingName(path.c_str(),nullptr,IID_PPV_ARGS(&source)))) return bitmap;
    for (int size:{256,64,32}) {
        HBITMAP picture=nullptr;
        if (FAILED(source->GetImage({size,size},SIIGBF_ICONONLY,&picture))) continue;
        ComPtr<IWICBitmap> next;
        wic->CreateBitmapFromHBITMAP(picture,nullptr,WICBitmapUsePremultipliedAlpha,&next);
        DeleteObject(picture);
        if (next) bitmap=next;
        if (filled(next.Get())) break;
    }
    return bitmap;
}

static bool iconFile(const wstring& path) {
    const auto name=lower(path);
    return !name.starts_with(L"\\\\") && (name.ends_with(L".exe") || name.ends_with(L".ico") || name.ends_with(L".dll"));
}
// The largest picture a program or icon file holds.
static ComPtr<IWICBitmap> fileIcon(IWICImagingFactory* wic,const wstring& path,int index=0) {
    HICON icon=nullptr;
    UINT id=0;
    if (!iconFile(path)) return {};
    const auto count=PrivateExtractIconsW(path.c_str(),index,256,256,&icon,&id,1,0);
    if (!count || count==~0u || !icon) return {};
    auto bitmap=convertIcon(wic,icon);
    DestroyIcon(icon);
    return bitmap;
}
// What a shortcut names as its icon, else its program's. Without the arrow.
static ComPtr<IWICBitmap> linkIcon(IWICImagingFactory* wic,const wstring& path) {
    ComPtr<IShellLinkW> link;
    ComPtr<IPersistFile> file;
    wchar_t text[2048]{},full[2048]{};
    int index=0;
    ComPtr<IWICBitmap> bitmap;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&link))) &&
        SUCCEEDED(link.As(&file)) && SUCCEEDED(file->Load(path.c_str(),STGM_READ))) {
        const bool own=SUCCEEDED(link->GetIconLocation(text,2048,&index)) && *text;
        if (!own) { index=0; if (FAILED(link->GetPath(text,2048,nullptr,SLGP_RAWPATH))) text[0]=0; }
        if (ExpandEnvironmentStringsW(text,full,2048)) bitmap=fileIcon(wic,full,index);
    }
    return bitmap?bitmap:shellIcon(wic,path);
}

bool isBrowser(const wstring& exe) {
    const auto file=lower(fs::path(exe).filename().wstring());
    for (auto name:{L"chrome.exe",L"msedge.exe",L"brave.exe",L"vivaldi.exe",L"opera.exe",L"chromium.exe",L"firefox.exe"}) if (file==name) return true;
    return false;
}

// A guess is the program's icon, used because the window gave no answer about
// its own. For a website in a browser's window that is the wrong picture.
ComPtr<IWICBitmap> readIcon(IWICImagingFactory* wic,const Target& t,bool* guess) {
    ComPtr<IWICBitmap> bitmap;
    HICON icon=nullptr;
    // Installed web and Store apps are known by name, whoever hosts the window.
    if (isShellPath(t.path)) if (bitmap=shellIcon(wic,t.path); bitmap) return bitmap;
    if (t.hwnd && t.live()) {
        for (WPARAM size:{ICON_BIG,ICON_SMALL2}) {
            DWORD_PTR value=0;
            if (!SendMessageTimeoutW(t.hwnd,WM_GETICON,size,0,SMTO_ABORTIFHUNG|SMTO_BLOCK,300,&value)) { if (guess) *guess=true; break; }
            if (value && (icon=CopyIcon(reinterpret_cast<HICON>(value)))!=nullptr) break;
        }
        if (!icon) {
            auto native=reinterpret_cast<HICON>(GetClassLongPtrW(t.hwnd,GCLP_HICON));
            if (native) icon=CopyIcon(native);
        }
    }
    if (icon) {
        // Windows give 32 pixels. Their program often has the same picture larger.
        bitmap=convertIcon(wic,icon);
        DestroyIcon(icon);
        if (auto large=fileIcon(wic,t.exe); large && (!bitmap || alike(wic,bitmap.Get(),large.Get()))) return large;
        if (bitmap) return bitmap;
    }
    if (isShellPath(t.path) || t.path.empty() || t.path.starts_with(L"\\\\")) return bitmap;
    if (lower(t.path).ends_with(L".lnk")) return linkIcon(wic,t.path);
    if (bitmap=fileIcon(wic,t.path); bitmap) return bitmap;
    return shellIcon(wic,t.path);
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

// Larger than anything the bar paints, and small enough to hold hundreds.
static ComPtr<IWICBitmap> keep(IWICImagingFactory* wic,ComPtr<IWICBitmap> image) {
    UINT w=0,h=0;
    if (image && SUCCEEDED(image->GetSize(&w,&h)) && w>128) if (auto less=resizeIcon(wic,image.Get(),128)) return less;
    return image;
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
            bool guess=false;
            auto pixels=factory?copyOut(keep(factory.Get(),readIcon(factory.Get(),item.second,&guess)).Get()):Pixels{};
            pixels.guess=guess;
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
