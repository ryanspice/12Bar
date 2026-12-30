#include "ask.hpp"
#include <wincodec.h>
#include <shlwapi.h>

// One monitor as a JPEG, small enough to send and sharp enough to read. It stays
// in memory. Runs on a worker, so it has its own imaging factory.
static constexpr UINT longest=2048;

static bool copyScreen(const RECT& area,vector<BYTE>& pixels) {
    const int w=area.right-area.left, h=area.bottom-area.top;
    BITMAPINFO info{};
    info.bmiHeader={sizeof(BITMAPINFOHEADER),w,-h,1,32,BI_RGB,0,0,0,0,0};
    void* bits=nullptr;
    const HDC screen=GetDC(nullptr);
    const HDC memory=CreateCompatibleDC(screen);
    const HBITMAP dib=CreateDIBSection(memory,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    bool ok=false;
    if (memory && dib && bits) {
        const auto saved=SelectObject(memory,dib);
        ok=BitBlt(memory,0,0,w,h,screen,area.left,area.top,SRCCOPY)!=FALSE;
        GdiFlush();
        if (ok) pixels.assign(static_cast<BYTE*>(bits),static_cast<BYTE*>(bits)+static_cast<size_t>(w)*static_cast<size_t>(h)*4);
        SelectObject(memory,saved);
    }
    if (dib) DeleteObject(dib);
    if (memory) DeleteDC(memory);
    if (screen) ReleaseDC(nullptr,screen);
    return ok;
}

std::string takeScreen(HMONITOR monitor,HWND without) {
    MONITORINFO info{sizeof(info)};
    if (!GetMonitorInfoW(monitor,&info)) return {};
    // The panel the question is typed in would cover what it is about.
    const bool hidden=without && IsWindowVisible(without) && SetWindowDisplayAffinity(without,WDA_EXCLUDEFROMCAPTURE);
    if (hidden) for (int i=0;i<3;++i) DwmFlush();
    vector<BYTE> pixels;
    const bool copied=copyScreen(info.rcMonitor,pixels);
    if (hidden) SetWindowDisplayAffinity(without,WDA_NONE);
    if (!copied) return {};
    const UINT w=static_cast<UINT>(info.rcMonitor.right-info.rcMonitor.left), h=static_cast<UINT>(info.rcMonitor.bottom-info.rcMonitor.top);
    const double scale=std::min(1.,static_cast<double>(longest)/std::max(w,h));
    const UINT tw=std::max(1u,static_cast<UINT>(w*scale+.5)), th=std::max(1u,static_cast<UINT>(h*scale+.5));

    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICBitmap> source;
    ComPtr<IWICBitmapScaler> scaled;
    ComPtr<IWICFormatConverter> plain;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    ComPtr<IPropertyBag2> options;
    ComPtr<IStream> out;
    out.Attach(SHCreateMemStream(nullptr,0));
    if (!out || FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&wic))) ||
        FAILED(wic->CreateBitmapFromMemory(w,h,GUID_WICPixelFormat32bppBGR,w*4,static_cast<UINT>(pixels.size()),pixels.data(),&source)) ||
        FAILED(wic->CreateBitmapScaler(&scaled)) || FAILED(scaled->Initialize(source.Get(),tw,th,WICBitmapInterpolationModeFant)) ||
        FAILED(wic->CreateFormatConverter(&plain)) ||
        FAILED(plain->Initialize(scaled.Get(),GUID_WICPixelFormat24bppBGR,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)) ||
        FAILED(wic->CreateEncoder(GUID_ContainerFormatJpeg,nullptr,&encoder)) || FAILED(encoder->Initialize(out.Get(),WICBitmapEncoderNoCache)) ||
        FAILED(encoder->CreateNewFrame(&frame,&options))) return {};
    wchar_t name[]=L"ImageQuality";
    PROPBAG2 quality{};
    quality.pstrName=name;
    VARIANT value{};
    value.vt=VT_R4; value.fltVal=.85f;
    options->Write(1,&quality,&value);
    auto format=GUID_WICPixelFormat24bppBGR;
    STATSTG size{};
    if (FAILED(frame->Initialize(options.Get())) || FAILED(frame->SetSize(tw,th)) || FAILED(frame->SetPixelFormat(&format)) ||
        FAILED(frame->WriteSource(plain.Get(),nullptr)) || FAILED(frame->Commit()) || FAILED(encoder->Commit()) ||
        FAILED(out->Stat(&size,STATFLAG_NONAME))) return {};
    std::string jpeg(static_cast<size_t>(size.cbSize.QuadPart),'\0');
    ULONG got=0;
    if (FAILED(out->Seek({},STREAM_SEEK_SET,nullptr)) || FAILED(out->Read(jpeg.data(),static_cast<ULONG>(jpeg.size()),&got)) || got!=jpeg.size()) return {};
    return jpeg;
}
