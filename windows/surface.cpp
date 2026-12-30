#include "surface.hpp"
#include "features.hpp"
#include <tuple>
#include <unordered_map>

static ComPtr<ID2D1Factory> d2;
static ComPtr<IDWriteFactory> dw;
static ComPtr<IWICImagingFactory> wic;
static std::map<std::tuple<int,int,bool>,ComPtr<IDWriteTextFormat>> formats;
static std::unordered_map<wstring,ComPtr<IWICBitmap>> icons;
static ComPtr<IWICBitmap> avatar;
// Pictures at the exact size they are painted, with the original kept alive.
struct Fitted { ComPtr<IWICBitmap> source, image; };
static std::map<std::pair<IWICBitmap*,UINT>,Fitted> fitted;
static ComPtr<IWICBitmap> backdrop;
static size_t avatarSize{};

void initGraphics() {
    require(SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED,d2.GetAddressOf())),"Direct2D initialization");
    require(SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown**>(dw.GetAddressOf()))),"DirectWrite initialization");
    require(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&wic))),"WIC initialization");
}
void endGraphics() {
    icons.clear(); fitted.clear(); avatar.Reset(); avatarSize=0;
    formats.clear(); backdrop.Reset(); wic.Reset(); dw.Reset(); d2.Reset();
}
Surface::~Surface() { clear(); }
void Surface::clear() {
    mica.Reset(); micaVersion=0;
    stops.clear(); rt.Reset(); pixels.Reset();
    if (saved && memory) SelectObject(memory,saved);
    if (dib) DeleteObject(dib);
    if (memory) DeleteDC(memory);
    dib=nullptr; memory=nullptr; saved=nullptr; bits=nullptr;
    width=height=0;
}
void Surface::begin(int w,int h,double factor,const RECT* area) {
    require(w>0 && w<=32768 && h>0 && h<=8192 && static_cast<int64_t>(w)*h<=50000000,"surface dimensions");
    partial=area && rt && width==w && height==h && scale==factor;
    part={0,0,w,h};
    if (partial && !IntersectRect(&part,&part,area)) part={0,0,1,1};
    if (part.right-part.left==w && part.bottom-part.top==h) partial=false;
    if (width!=w || height!=h || !rt) {
        clear();
        width=w; height=h;
        memory=CreateCompatibleDC(nullptr);
        BITMAPINFO bi{};
        bi.bmiHeader={sizeof(BITMAPINFOHEADER),w,-h,1,32,BI_RGB,0,0,0,0,0};
        dib=CreateDIBSection(memory,&bi,DIB_RGB_COLORS,&bits,nullptr,0);
        require(memory && dib && bits,"create DIB");
        saved=SelectObject(memory,dib);
        require(SUCCEEDED(wic->CreateBitmap(w,h,GUID_WICPixelFormat32bppPBGRA,WICBitmapCacheOnLoad,&pixels)),"WIC surface");
        auto props=D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED));
        require(SUCCEEDED(d2->CreateWicBitmapRenderTarget(pixels.Get(),props,&rt)),"create Direct2D target");
        rt->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    }
    scale=factor;
    float dpi=static_cast<float>(96.0*factor);
    rt->SetDpi(dpi,dpi);
    rt->BeginDraw();
    rt->SetTransform(D2D1::Matrix3x2F::Identity());
    // Whole-pixel aliased clip, so a partial frame equals the same area of a full one.
    if (partial) {
        const auto unit=static_cast<float>(1./factor);
        rt->PushAxisAlignedClip({static_cast<float>(part.left)*unit,static_cast<float>(part.top)*unit,
            static_cast<float>(part.right)*unit,static_cast<float>(part.bottom)*unit},D2D1_ANTIALIAS_MODE_ALIASED);
    } else awaiting=false;
    rt->Clear(D2D1::ColorF(0,0,0,0));
}
void Surface::finish() {
    if (partial) rt->PopAxisAlignedClip();
    require(SUCCEEDED(rt->EndDraw()),"render frame");
    const WICRect box{part.left,part.top,part.right-part.left,part.bottom-part.top};
    const auto start=4*(static_cast<size_t>(part.top)*static_cast<size_t>(width)+static_cast<size_t>(part.left));
    require(SUCCEEDED(pixels->CopyPixels(&box,width*4,static_cast<UINT>(static_cast<size_t>(width)*static_cast<size_t>(height)*4-start),
        static_cast<BYTE*>(bits)+start)),"copy alpha frame");
}
bool Surface::touches(const Tile& e) const {
    return !partial || (px(e.x+e.w+2,scale)>part.left && px(e.x-2,scale)<part.right);
}
// Building the stops costs more than filling with them, and a rail reuses few.
ID2D1GradientStopCollection* Surface::blend(const D2D1_COLOR_F& a,const D2D1_COLOR_F& b) {
    if (stops.size()>64) stops.clear();
    auto& list=stops[{a.r,a.g,a.b,a.a,b.r,b.g,b.b,b.a}];
    const D2D1_GRADIENT_STOP ends[]={{0.f,a},{1.f,b}};
    if (!list) rt->CreateGradientStopCollection(ends,2,&list);
    return list.Get();
}
bool Surface::same(const Surface& other) const {
    return bits && other.bits && width==other.width && height==other.height &&
        memcmp(bits,other.bits,static_cast<size_t>(width)*static_cast<size_t>(height)*4)==0;
}
void Surface::copy(HDC target) const { BitBlt(target,0,0,width,height,memory,0,0,SRCCOPY); }
void Surface::print(HDC target) const {
    BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
    AlphaBlend(target,0,0,width,height,memory,0,0,width,height,blend);
}
bool Surface::present(HWND wnd,int x,int y) const {
    POINT point{x,y-lift}, origin{};
    SIZE size{width,height};
    BLENDFUNCTION blend{AC_SRC_OVER,0,opacity,AC_SRC_ALPHA};
    UPDATELAYEREDWINDOWINFO info{sizeof(info)};
    info.pptDst=&point; info.psize=&size;
    info.hdcSrc=memory; info.pptSrc=&origin;
    info.pblend=&blend; info.dwFlags=ULW_ALPHA;
    info.prcDirty=partial?&part:nullptr;
    return UpdateLayeredWindowIndirect(wnd,&info)!=FALSE;
}
BYTE Surface::alpha(int x,int y) const {
    if (x<0 || y<0 || x>=width || y>=height || !bits) return 0;
    return static_cast<const BYTE*>(bits)[4*(y*width+x)+3];
}
int Surface::horizontalContrast(const Tile& tile) const {
    // A plain plate has a vertical gradient. A missing or invisible icon
    // therefore has almost no variation within any horizontal scanline.
    int maxDiff=0;
    for (int y=px(tile.y+tile.h/2-9,scale); y<px(tile.y+tile.h/2+9,scale); ++y) {
        for (int channel=0;channel<3;++channel) {
            int lo=255,hi=0;
            for (int x=px(tile.x+tile.w/2-10,scale);x<px(tile.x+tile.w/2+10,scale);++x) {
                if (x<0 || x>=width || y<0 || y>=height) continue;
                int sample=static_cast<const BYTE*>(bits)[4*(y*width+x)+channel];
                lo=std::min(lo,sample); hi=std::max(hi,sample);
            }
            maxDiff=std::max(maxDiff,hi-lo);
        }
    }
    return maxDiff;
}
void Surface::save(const fs::path& file) const {
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    require(SUCCEEDED(wic->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromFilename(file.c_str(),GENERIC_WRITE)),"create PNG");
    require(SUCCEEDED(wic->CreateEncoder(GUID_ContainerFormatPng,nullptr,&encoder)) &&
        SUCCEEDED(encoder->Initialize(stream.Get(),WICBitmapEncoderNoCache)) &&
        SUCCEEDED(encoder->CreateNewFrame(&frame,nullptr)) && SUCCEEDED(frame->Initialize(nullptr)) &&
        SUCCEEDED(frame->SetSize(width,height)) && SUCCEEDED(frame->WriteSource(pixels.Get(),nullptr)) &&
        SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit()),"PNG encode");
}

static IDWriteTextFormat* format(int type,float size,bool bold) {
    auto& font=formats[{type,static_cast<int>(size*10.f),bold}];
    if (!font) {
        const wchar_t* family=type==3?L"Segoe Fluent Icons":type==1?L"Calibri":type==2?L"Verdana":L"Segoe UI";
        require(SUCCEEDED(dw->CreateTextFormat(family,nullptr,bold?DWRITE_FONT_WEIGHT_SEMI_BOLD:DWRITE_FONT_WEIGHT_NORMAL,
            DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,size,L"en-us",&font)),"text format");
        font->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        font->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER,0,0};
        ComPtr<IDWriteInlineObject> ellipsis;
        if (SUCCEEDED(dw->CreateEllipsisTrimmingSign(font.Get(),&ellipsis))) font->SetTrimming(&trim,ellipsis.Get());
    }
    return font.Get();
}

static unsigned backdropVersion=1;
void setBackdrop(const Backdrop& image) {
    backdrop.Reset(); ++backdropVersion;
    if (image.width) wic->CreateBitmapFromMemory(image.width,image.height,GUID_WICPixelFormat32bppPBGRA,image.width*4,
        static_cast<UINT>(image.pixels.size()),const_cast<BYTE*>(image.pixels.data()),&backdrop);
}
bool Canvas::material(Rect r,float radius,float alpha) {
    if (!model.prefs[K_MATERIAL] || !backdrop || model.mica.right<=model.mica.left) return false;
    if (!surface.mica || surface.micaVersion!=backdropVersion) {
        ComPtr<ID2D1Bitmap> bitmap;
        surface.mica.Reset();
        if (FAILED(rt->CreateBitmapFromWicBitmap(backdrop.Get(),&bitmap)) ||
            FAILED(rt->CreateBitmapBrush(bitmap.Get(),D2D1::BitmapBrushProperties(D2D1_EXTEND_MODE_CLAMP,D2D1_EXTEND_MODE_CLAMP),&surface.mica))) return false;
        surface.micaVersion=backdropVersion;
    }
    ComPtr<ID2D1Bitmap> image;
    surface.mica->GetBitmap(&image);
    const auto size=image->GetSize();
    const auto& at=model.mica;
    surface.mica->SetTransform(D2D1::Matrix3x2F::Scale((at.right-at.left)/size.width,(at.bottom-at.top)/size.height)*
        D2D1::Matrix3x2F::Translation(at.left,at.top));
    surface.mica->SetOpacity(alpha);
    rt->FillRoundedRectangle(D2D1::RoundedRect(r,radius,radius),surface.mica.Get());
    return true;
}
Rect Canvas::place(const Tile& e) const {
    return shown && shown->moving?shown->shown[static_cast<size_t>(&e-shown->tiles.data())]:bounds(e);
}

float measureText(const Model& m,const wstring& text,float size) {
    ComPtr<IDWriteTextLayout> layout;
    DWRITE_TEXT_METRICS metrics{};
    if (FAILED(dw->CreateTextLayout(text.c_str(),static_cast<UINT32>(text.size()),format(m.prefs[K_FONT],size,false),4096,40,&layout)) ||
        FAILED(layout->GetMetrics(&metrics))) return 200;
    return std::ceil(metrics.widthIncludingTrailingWhitespace);
}

// Wrapped text for the conversation. The rest of the bar keeps to one line.
static ComPtr<IDWriteTextLayout> paragraph(const Model& m,const wstring& text,float width,float size) {
    ComPtr<IDWriteTextLayout> layout;
    if (FAILED(dw->CreateTextLayout(text.c_str(),static_cast<UINT32>(text.size()),format(m.prefs[K_FONT],size,false),std::max(width,20.f),100000,&layout))) return nullptr;
    layout->SetWordWrapping(DWRITE_WORD_WRAPPING_EMERGENCY_BREAK);
    layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    const DWRITE_TRIMMING none{DWRITE_TRIMMING_GRANULARITY_NONE,0,0};
    layout->SetTrimming(&none,nullptr);
    layout->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM,size*1.42f,size*1.1f);
    return layout;
}
static DWRITE_TEXT_METRICS extent(IDWriteTextLayout* layout) {
    DWRITE_TEXT_METRICS metrics{};
    if (layout) layout->GetMetrics(&metrics);
    return metrics;
}
static constexpr float chatWidth=416, chatSize=14;
// Visits every turn with its text and where it starts. Returns the full height.
static float eachTurn(const Model& m,float width,const auto& visit) {
    float y=2;
    for (const auto& t:m.chat.turns) {
        const auto body=paragraph(m,t.text.empty()?L"…":t.text,t.who==0?width*.78f-24:width-8,t.who==3?13.f:chatSize);
        const auto size=extent(body.Get());
        const float head=t.who==1 || t.who==2?18.f:0.f, pad=t.who==0?7.f:0.f;
        visit(t,body.Get(),y,head,size);
        y+=head+size.height+2*pad+10;
    }
    return m.chat.turns.empty()?0:y-6;
}
int chatHeight(const Model& m) { return static_cast<int>(std::ceil(eachTurn(m,chatWidth,[](const Turn&,IDWriteTextLayout*,float,float,const DWRITE_TEXT_METRICS&){}))); }

void Canvas::chat(const Tile& e) {
    const auto r=bounds(e);
    const float width=r.right-r.left;
    const float all=eachTurn(model,width,[](const Turn&,IDWriteTextLayout*,float,float,const DWRITE_TEXT_METRICS&){});
    const float top=r.top-std::max(0.f,all-(r.bottom-r.top))+std::min(model.chat.scroll,std::max(0.f,all-(r.bottom-r.top)));
    rt->PushAxisAlignedClip(r,D2D1_ANTIALIAS_MODE_ALIASED);
    eachTurn(model,width,[&](const Turn& t,IDWriteTextLayout* body,float y,float head,const DWRITE_TEXT_METRICS& size) {
        if (!body || top+y>r.bottom || top+y+head+size.height+24<r.top) return;
        float x=r.left+4, at=top+y;
        if (t.who==0) {
            const float wide=size.width+24;
            fill(rect(r.right-wide,at,wide,size.height+14),12,selection);
            x=r.right-wide+12; at+=7;
        } else if (head>0) {
            word(t.who==2?L"Dot":model.chat.model.empty()?L"Instant":L"Instant  ·  "+model.chat.model,rect(x,at-1,width-8,18),11.5f,accent,true);
            at+=head;
        }
        brush->SetColor(t.who==3 || t.text.empty()?muted:text);
        rt->DrawTextLayout({x,at},body,brush.Get());
    });
    rt->PopAxisAlignedClip();
    if (all>r.bottom-r.top) {
        const float high=r.bottom-r.top, bar=std::max(24.f,high*high/all), room=all-high;
        fill(rect(r.right+4,r.top+(high-bar)*(1-std::min(model.chat.scroll,room)/room),3,bar),1.5f,rule);
    }
}

int measureTitle(const Model& m) {
    if (m.active.title.empty()) return 0;
    ComPtr<IDWriteTextLayout> layout;
    auto value=m.active.title;
    DWRITE_TEXT_METRICS metrics{};
    if (FAILED(dw->CreateTextLayout(value.c_str(),static_cast<UINT32>(value.size()),
        format(m.prefs[K_FONT],14,true),2048,30,&layout)) || FAILED(layout->GetMetrics(&metrics))) return 185;
    // Steps of 12, so a spinner or counter in a title does not keep nudging the rail.
    return (static_cast<int>(std::ceil(metrics.width))+27+11)/12*12;
}

Canvas::Canvas(Surface& s,const Model& m):surface(s),rt(s.rt.Get()),model(m),dark(m.dark) {
    text=color(dark?0xf6f8fc:0x112039);
    muted=color(dark?0xc1cbdb:0x42516a);
    accent=color(dark?0x7fd5ff:0x0069bf);
    rule=color(dark?0xf5faff:0x1f3250,dark?.14f:.12f);
    hover=color(dark?0xd0ecff:0x104e8e,dark?.12f:.085f);
    selection=color(dark?0x6dc5ff:0x0079d9,dark?.18f:.115f);
    require(SUCCEEDED(rt->CreateSolidColorBrush(text,&brush)),"color brush");
}
void Canvas::fill(Rect r,float radius,Color c) {
    brush->SetColor(c);
    if (radius>0) rt->FillRoundedRectangle(D2D1::RoundedRect(r,radius,radius),brush.Get());
    else rt->FillRectangle(r,brush.Get());
}
void Canvas::stroke(Rect r,float radius,Color c,float thickness) {
    brush->SetColor(c);
    rt->DrawRoundedRectangle(D2D1::RoundedRect(r,radius,radius),brush.Get(),thickness);
}
void Canvas::line(float x1,float y1,float x2,float y2,Color c,float thickness) {
    brush->SetColor(c);
    rt->DrawLine({x1,y1},{x2,y2},brush.Get(),thickness);
}
void Canvas::gradient(Rect r,float radius,Color a,Color b,bool diagonal) {
    auto list=surface.blend(a,b);
    ComPtr<ID2D1LinearGradientBrush> grad;
    if (list &&
        SUCCEEDED(rt->CreateLinearGradientBrush(
            D2D1::LinearGradientBrushProperties({r.left,r.top},{diagonal?r.right:r.left,r.bottom}),list,&grad))) {
        rt->FillRoundedRectangle(D2D1::RoundedRect(r,radius,radius),grad.Get());
    } else fill(r,radius,a);
}
void Canvas::word(const wstring& value,Rect r,float size,Color c,bool bold,bool center,bool icon) {
    if (value.empty() || r.left>=r.right || r.top>=r.bottom) return;
    auto font=format(icon?3:model.prefs[K_FONT],size,bold);
    font->SetTextAlignment(center?DWRITE_TEXT_ALIGNMENT_CENTER:DWRITE_TEXT_ALIGNMENT_LEADING);
    brush->SetColor(c);
    rt->DrawTextW(value.c_str(),static_cast<UINT32>(value.size()),font,r,brush.Get(),D2D1_DRAW_TEXT_OPTIONS_CLIP);
}
void Canvas::symbol(const wstring& value,float x,float y,float size,Color c) {
    word(value,rect(x-size,y-size,size*2,size*2),size,c,false,true,true);
}

static bool drawImage(ID2D1RenderTarget* rt,IWICBitmap* image,Rect dest,bool circle,double scale) {
    UINT w=0,h=0;
    if (!image || FAILED(image->GetSize(&w,&h)) || !w || !h) return false;
    const float unit=static_cast<float>(scale);
    float side=(dest.right-dest.left)*unit;
    // A picture made for almost this size looks best untouched.
    if (!circle && w==h && f(static_cast<int>(w))<side && f(static_cast<int>(w))>=side*.85f) {
        const float x=midX(dest), y=midY(dest), half=f(static_cast<int>(w))/unit/2;
        dest={x-half,y-half,x+half,y+half};
        side=f(static_cast<int>(w));
    }
    const UINT size=std::max(1u,static_cast<UINT>(std::ceil(side-.01f)));
    // At rest it sits on whole pixels. While it grows it moves smoothly.
    if (std::abs(side-std::round(side))<.01f) {
        const float x=std::round(dest.left*unit)/unit, y=std::round(dest.top*unit)/unit;
        dest={x,y,x+side/unit,y+side/unit};
    }
    if (w!=size || h!=size) {
        if (fitted.size()>768) fitted.clear();
        auto& entry=fitted[{image,size}];
        if (!entry.image) entry={image,resizeIcon(wic.Get(),image,size)};
        if (entry.image) image=entry.image.Get();
    }
    ComPtr<ID2D1Bitmap> bmp;
    if (FAILED(rt->CreateBitmapFromWicBitmap(image,&bmp))) return false;
    ComPtr<ID2D1Layer> layer;
    ComPtr<ID2D1EllipseGeometry> mask;
    if (circle && SUCCEEDED(rt->CreateLayer(&layer)) &&
        SUCCEEDED(d2->CreateEllipseGeometry(D2D1::Ellipse({midX(dest),midY(dest)},(dest.right-dest.left)/2,(dest.bottom-dest.top)/2),&mask))) {
        rt->PushLayer(D2D1::LayerParameters(dest,mask.Get()),layer.Get());
    }
    rt->DrawBitmap(bmp.Get(),dest,1.f,D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    if (mask) rt->PopLayer();
    return true;
}

bool storeIcons() {
    bool changed=false;
    for (auto& [key,image]:takeIcons()) {
        auto& slot=icons[key];
        if (slot && !image.bytes.empty()) {
            if (image.guess) continue;
            UINT w=0,h=0;
            vector<BYTE> old(image.bytes.size());
            if (SUCCEEDED(slot->GetSize(&w,&h)) && w==image.width && h==image.height &&
                SUCCEEDED(slot->CopyPixels(nullptr,w*4,static_cast<UINT>(old.size()),old.data())) && old==image.bytes) continue;
            changed=true;
        }
        if (!image.bytes.empty()) wic->CreateBitmapFromMemory(image.width,image.height,GUID_WICPixelFormat32bppPBGRA,
            image.width*4,static_cast<UINT>(image.bytes.size()),image.bytes.data(),slot.ReleaseAndGetAddressOf());
    }
    return changed;
}

static wstring iconKey(const Target& t) { return t.key()+L"|"+std::to_wstring(reinterpret_cast<uintptr_t>(t.hwnd)); }

void recheckIcons(const Model& m) {
    struct Seen { wstring title; ULONGLONG due{}; };
    static std::map<HWND,Seen> seen;
    const auto now=GetTickCount64();
    if (seen.size()>256) seen.clear();
    auto look=[&](const Target& t) {
        if (!t.hwnd || isShellPath(t.path) || !isBrowser(t.exe) || !icons.contains(iconKey(t))) return;
        auto& entry=seen[t.hwnd];
        if (entry.title!=t.title) { entry.title=t.title; entry.due=0; }
        if (now<entry.due) return;
        entry.due=now+10000;
        requestIcon(iconKey(t),t);
    };
    look(m.active);
    for (const auto& t:m.running) look(t);
}

void Canvas::picture(const Target* t,float x,float y,float size) {
    if (!t) { logo(x,y,size*.86f); return; }
    const auto key=iconKey(*t);
    if (icons.size()>384) icons.clear();
    auto it=icons.find(key);
    auto dest=rect(x-size/2,y-size/2,size,size);
    if (it==icons.end()) {
        if (requestIcon(key,*t)) {
            surface.awaiting=true;
            fill(dest,size*.27f,hover);
            return;
        }
        it=icons.emplace(key,readIcon(wic.Get(),*t)).first;
    }
    if (!drawImage(rt,it->second.Get(),dest,false,surface.scale)) {
        gradient(dest,size*.27f,color(0x378cef),color(0x6147d6),true);
        word(nameInitials(t->title),dest,size*.48f,color(0xffffff),true,true);
    }
}

ComPtr<IWICBitmap> decodeIcon(HICON icon) { return convertIcon(wic.Get(),icon); }

void Canvas::trayIcon(const TrayIcon& icon,float x,float y,float size) {
    const auto dest=rect(x-size/2,y-size/2,size,size);
    if (!drawImage(rt,icon.image.Get(),dest,false,surface.scale)) fill(dest,size*.27f,hover);
}

void Canvas::profile(float x,float y,float size) {
    if (avatarSize!=model.avatar.size()) {
        avatarSize=model.avatar.size();
        avatar.Reset();
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICFormatConverter> converter;
        UINT w=0,h=0;
        if (avatarSize && SUCCEEDED(wic->CreateStream(&stream)) &&
            SUCCEEDED(stream->InitializeFromMemory(const_cast<BYTE*>(model.avatar.data()),static_cast<DWORD>(avatarSize))) &&
            SUCCEEDED(wic->CreateDecoderFromStream(stream.Get(),nullptr,WICDecodeMetadataCacheOnLoad,&decoder)) &&
            SUCCEEDED(decoder->GetFrame(0,&frame)) && SUCCEEDED(frame->GetSize(&w,&h)) && w<=4096 && h<=4096 &&
            SUCCEEDED(wic->CreateFormatConverter(&converter)) &&
            SUCCEEDED(converter->Initialize(frame.Get(),GUID_WICPixelFormat32bppPBGRA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom)))
            wic->CreateBitmapFromSource(converter.Get(),WICBitmapCacheOnLoad,&avatar);
    }
    auto r=rect(x-size/2,y-size/2,size,size);
    if (!drawImage(rt,avatar.Get(),r,true,surface.scale)) {
        gradient(r,size/2,color(0x3789da),color(0x6555ce),true);
        word(model.initials,r,size*.42f,color(0xffffff),true,true);
    }
    stroke(inset(r,.45f),size/2,color(0xffffff,.38f),.9f);
}
