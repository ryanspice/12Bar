#include "features.hpp"
#include <mutex>
#include <thread>

// Mica is the desktop picture, heavily blurred and tinted. Windows only draws
// it behind framed rectangular windows, so the floating rails compute the same
// thing once per wallpaper at 1/16 size. Painting then costs one bitmap fill.
static void blur(vector<float>& image,int w,int h,int radius) {
    vector<float> line(static_cast<size_t>(std::max(w,h))*3);
    auto pass=[&](int count,int lines,size_t step,size_t stride) {
        for (int j=0;j<lines;++j) {
            float* row=image.data()+static_cast<size_t>(j)*stride;
            for (int c=0;c<3;++c) {
                auto at=[&](int i){return row[static_cast<size_t>(std::clamp(i,0,count-1))*step+c];};
                float sum=0;
                for (int i=-radius;i<=radius;++i) sum+=at(i);
                for (int i=0;i<count;++i) {
                    line[static_cast<size_t>(i)]=sum/static_cast<float>(2*radius+1);
                    sum+=at(i+radius+1)-at(i-radius);
                }
                for (int i=0;i<count;++i) row[static_cast<size_t>(i)*step+c]=line[static_cast<size_t>(i)];
            }
        }
    };
    for (int i=0;i<3;++i) {
        pass(w,h,3,static_cast<size_t>(w)*3);
        pass(h,w,static_cast<size_t>(w)*3,3);
    }
}

Backdrop readBackdrop(const RECT& monitor,bool dark) {
    Backdrop result;
    ComPtr<IDesktopWallpaper> desktop;
    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_DesktopWallpaper,nullptr,CLSCTX_ALL,IID_PPV_ARGS(&desktop))) ||
        FAILED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory)))) return result;
    wstring path;
    UINT count=0;
    desktop->GetMonitorDevicePathCount(&count);
    for (UINT i=0;i<count && path.empty();++i) {
        PWSTR id=nullptr,file=nullptr;
        RECT area{};
        if (SUCCEEDED(desktop->GetMonitorDevicePathAt(i,&id)) && SUCCEEDED(desktop->GetMonitorRECT(id,&area)) &&
            EqualRect(&area,&monitor) && SUCCEEDED(desktop->GetWallpaper(id,&file)) && file) path=file;
        CoTaskMemFree(id);
        CoTaskMemFree(file);
    }
    const int w=std::max<int>(8,(monitor.right-monitor.left)/16), h=std::max<int>(8,(monitor.bottom-monitor.top)/16);
    vector<float> image(static_cast<size_t>(w)*h*3);
    bool loaded=false;
    if (!path.empty()) {
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICBitmapScaler> scaler;
        ComPtr<IWICFormatConverter> converter;
        UINT iw=0,ih=0;
        if (SUCCEEDED(factory->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,&decoder)) &&
            SUCCEEDED(decoder->GetFrame(0,&frame)) && SUCCEEDED(frame->GetSize(&iw,&ih)) && iw && ih) {
            // Same crop as the default "Fill" position.
            const double fit=std::max(static_cast<double>(w)/iw,static_cast<double>(h)/ih);
            const int sw=std::max(w,static_cast<int>(std::lround(iw*fit))), sh=std::max(h,static_cast<int>(std::lround(ih*fit)));
            vector<BYTE> raw(static_cast<size_t>(w)*h*4);
            WICRect crop{(sw-w)/2,(sh-h)/2,w,h};
            if (SUCCEEDED(factory->CreateBitmapScaler(&scaler)) &&
                SUCCEEDED(scaler->Initialize(frame.Get(),static_cast<UINT>(sw),static_cast<UINT>(sh),WICBitmapInterpolationModeFant)) &&
                SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
                SUCCEEDED(converter->Initialize(scaler.Get(),GUID_WICPixelFormat32bppBGR,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)) &&
                SUCCEEDED(converter->CopyPixels(&crop,static_cast<UINT>(w)*4,static_cast<UINT>(raw.size()),raw.data()))) {
                for (size_t i=0;i<static_cast<size_t>(w)*h;++i) for (size_t c=0;c<3;++c) image[i*3+c]=raw[i*4+c];
                loaded=true;
            }
        }
    }
    if (!loaded) {
        COLORREF solid=0;
        desktop->GetBackgroundColor(&solid);
        const float bgr[3]={static_cast<float>(GetBValue(solid)),static_cast<float>(GetGValue(solid)),static_cast<float>(GetRValue(solid))};
        for (size_t i=0;i<image.size();++i) image[i]=bgr[i%3];
    }
    blur(image,w,h,7);
    // Keep the picture's hue, take the theme's brightness, then tint.
    const float tint=dark?32.f:243.f, mix=dark?.42f:.38f;
    result.width=static_cast<UINT>(w); result.height=static_cast<UINT>(h);
    result.pixels.resize(static_cast<size_t>(w)*h*4);
    for (size_t i=0;i<static_cast<size_t>(w)*h;++i) {
        const float* p=&image[i*3];
        const float light=.114f*p[0]+.587f*p[1]+.299f*p[2];
        for (size_t c=0;c<3;++c) {
            const float hue=std::clamp(p[c]+(tint-light),0.f,255.f);
            result.pixels[i*4+c]=static_cast<BYTE>(std::lround(hue+(tint-hue)*mix));
        }
        result.pixels[i*4+3]=255;
    }
    return result;
}

static std::jthread loader;
static std::mutex lock;
static Backdrop latest;
void requestBackdrop(HWND window,const RECT& monitor,bool dark) {
    loader=std::jthread([window,monitor,dark] {
        if (FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED))) return;
        auto image=readBackdrop(monitor,dark);
        CoUninitialize();
        { std::lock_guard hold(lock); latest=std::move(image); }
        PostMessageW(window,wmBackdrop,0,0);
    });
}
Backdrop takeBackdrop() { std::lock_guard hold(lock); return std::exchange(latest,{}); }
void stopBackdrop() { if (loader.joinable()) loader.join(); }
