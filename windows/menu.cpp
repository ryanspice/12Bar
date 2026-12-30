#include "features.hpp"
#include "surface.hpp"

// Windows 11 draws its own context menus with a rounded, acrylic, 32-unit row
// style that plain Win32 menus do not get. This matches it without shipping a
// UI framework. Everywhere else the system's menu is the right one.
static constexpr wchar_t menuClass[]=L"12Bar.Blood.Menu.v1";
static constexpr float rowHeight=32, ruleHeight=9, pad=4;

static bool fluent() {
    static const bool modern=[]{
        // VerifyVersionInfo answers for the manifest, not for this PC.
        using Query=LONG(WINAPI*)(OSVERSIONINFOW*);
        const auto query=reinterpret_cast<Query>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"RtlGetVersion")));
        OSVERSIONINFOW info{sizeof(info)};
        return query && query(&info)==0 && info.dwBuildNumber>=22621;
    }();
    HIGHCONTRASTW contrast{sizeof(contrast)};
    BOOL reader=FALSE;
    SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(contrast),&contrast,0);
    SystemParametersInfoW(SPI_GETSCREENREADER,0,&reader,0);
    return modern && !(contrast.dwFlags&HCF_HIGHCONTRASTON) && !reader;
}

static HMENU nativeMenu(const vector<MenuNode>& items,vector<const MenuNode*>& ids) {
    HMENU menu=CreatePopupMenu();
    for (const auto& item:items) {
        if (item.separator) { AppendMenuW(menu,MF_SEPARATOR,0,nullptr); continue; }
        wstring text;
        for (auto c:item.text) { if (c==L'&') text+=c; text+=c; }
        if (!item.hint.empty()) text+=L"\t"+item.hint;
        const UINT flags=(item.enabled?MF_ENABLED:MF_GRAYED)|(item.checked?MF_CHECKED:0);
        if (!item.children.empty()) AppendMenuW(menu,flags|MF_POPUP,reinterpret_cast<UINT_PTR>(nativeMenu(item.children,ids)),text.c_str());
        else { ids.push_back(&item); AppendMenuW(menu,flags|MF_STRING,ids.size(),text.c_str()); }
    }
    return menu;
}

namespace {
struct Sheet {
    HWND wnd{};
    const vector<MenuNode>* items{};
    Surface surface;
    int hot{-1}, opened{-1}, scroll{}, limit{};
    float width{};
    double scale{1.};
    float top(int index) const {
        float y=pad-static_cast<float>(scroll);
        for (int i=0;i<index;++i) y+=(*items)[static_cast<size_t>(i)].separator?ruleHeight:rowHeight;
        return y;
    }
    int at(int y) const {
        const float v=static_cast<float>(y/scale);
        for (int i=0;i<static_cast<int>(items->size());++i) {
            const auto& item=(*items)[static_cast<size_t>(i)];
            const float first=top(i);
            if (!item.separator && v>=first && v<first+rowHeight) return i;
        }
        return -1;
    }
};
struct Menu {
    const Model& model;
    vector<std::unique_ptr<Sheet>> stack;
    const MenuNode* chosen{};
    bool done{};
    POINT lastPoint{-1,-1};
    explicit Menu(const Model& m):model(m) {}

    void draw(Sheet& s) {
        s.surface.begin(px(s.width,s.scale),s.limit,s.scale);
        Canvas c(s.surface,model);
        const float h=static_cast<float>(s.limit/s.scale);
        c.fill(rect(0,0,s.width,h),0,color(c.dark?0x2c2c2c:0xf9f9f9,.72f));
        for (int i=0;i<static_cast<int>(s.items->size());++i) {
            const auto& item=(*s.items)[static_cast<size_t>(i)];
            const float y=s.top(i);
            if (y>h || y+rowHeight<0) continue;
            if (item.separator) { c.fill(rect(0,y+4,s.width,1),0,c.rule); continue; }
            const auto row=rect(pad,y+1,s.width-2*pad,rowHeight-2);
            if (item.enabled && (i==s.hot || i==s.opened)) c.fill(row,4,color(c.dark?0xffffff:0x000000,c.dark?.085f:.055f));
            auto ink=c.text;
            if (!item.enabled) ink.a=.42f;
            if (item.checked) c.symbol(L"\uE73E",pad+18,y+rowHeight/2,14,ink);
            else if (!item.icon.empty()) c.symbol(item.icon,pad+18,y+rowHeight/2,16,ink);
            c.word(item.text,{pad+38,y,s.width-(item.hint.empty()?30.f:116.f),y+rowHeight},14,ink);
            if (!item.hint.empty()) c.word(item.hint,rect(s.width-114,y,102,rowHeight),12,c.muted,false,true);
            if (!item.children.empty()) c.symbol(L"\uE76C",s.width-pad-16,y+rowHeight/2,10,ink);
        }
        s.surface.finish();
        InvalidateRect(s.wnd,nullptr,FALSE);
    }
    void closeAfter(size_t count) {
        while (stack.size()>count) { DestroyWindow(stack.back()->wnd); stack.pop_back(); }
        if (!stack.empty()) stack.back()->opened=-1;
    }
    void open(const vector<MenuNode>& items,POINT at,const RECT* beside) {
        auto sheet=std::make_unique<Sheet>();
        auto& s=*sheet;
        s.items=&items;
        HMONITOR monitor=MonitorFromPoint(at,MONITOR_DEFAULTTONEAREST);
        MONITORINFO info{sizeof(info)};
        GetMonitorInfoW(monitor,&info);
        UINT dx=96,dy=96;
        GetDpiForMonitor(monitor,MDT_EFFECTIVE_DPI,&dx,&dy);
        s.scale=dx/96.;
        float widest=150, total=2*pad;
        for (const auto& item:items) {
            total+=item.separator?ruleHeight:rowHeight;
            widest=std::max(widest,measureText(model,item.text,14)+(item.hint.empty()?78.f:166.f));
        }
        s.width=std::min(widest,420.f);
        const RECT& work=info.rcWork;
        const int w=px(s.width,s.scale), full=px(total,s.scale);
        s.limit=std::min<int>(full,work.bottom-work.top);
        int x=at.x,y=at.y;
        if (beside) {
            x=beside->right-px(4,s.scale);
            if (x+w>work.right) x=beside->left-w+px(4,s.scale);
        } else if (x+w>work.right) x-=w;
        x=std::max<int>(work.left,std::min<int>(x,work.right-w));
        y=std::max<int>(work.top,std::min<int>(y,work.bottom-s.limit));
        const HWND owner=stack.empty()?nullptr:stack.front()->wnd;
        s.wnd=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW|(owner?WS_EX_NOACTIVATE:0),menuClass,L"12Bar context menu",WS_POPUP,
            x,y,w,s.limit,owner,nullptr,GetModuleHandleW(nullptr),this);
        if (!s.wnd) return;
        const BOOL dark=model.dark;
        const DWM_WINDOW_CORNER_PREFERENCE corner=DWMWCP_ROUND;
        const DWM_SYSTEMBACKDROP_TYPE acrylic=DWMSBT_TRANSIENTWINDOW;
        const MARGINS margins{-1,-1,-1,-1};
        DwmSetWindowAttribute(s.wnd,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof(dark));
        DwmSetWindowAttribute(s.wnd,DWMWA_WINDOW_CORNER_PREFERENCE,&corner,sizeof(corner));
        DwmSetWindowAttribute(s.wnd,DWMWA_SYSTEMBACKDROP_TYPE,&acrylic,sizeof(acrylic));
        DwmExtendFrameIntoClientArea(s.wnd,&margins);
        stack.push_back(std::move(sheet));
        draw(s);
        ShowWindow(s.wnd,owner?SW_SHOWNOACTIVATE:SW_SHOW);
        if (!owner) { SetForegroundWindow(s.wnd); SetFocus(s.wnd); }
        else SendMessageW(s.wnd,WM_NCACTIVATE,TRUE,0);  // keeps the acrylic lit
        UpdateWindow(s.wnd);
    }
    size_t level(HWND wnd) const {
        for (size_t i=0;i<stack.size();++i) if (stack[i]->wnd==wnd) return i;
        return stack.size();
    }
    void expand(size_t index,bool keyboard) {
        auto& s=*stack[index];
        if (s.hot<0 || s.opened==s.hot) return;
        const auto& item=(*s.items)[static_cast<size_t>(s.hot)];
        closeAfter(index+1);
        if (!item.enabled || item.children.empty()) { draw(s); return; }
        s.opened=s.hot;
        draw(s);
        RECT rc{}; GetWindowRect(s.wnd,&rc);
        open(item.children,{rc.right,rc.top+px(s.top(s.hot)-pad,s.scale)},&rc);
        if (keyboard && stack.size()>index+1) move(*stack.back(),1);
    }
    void pick(size_t index) {
        auto& s=*stack[index];
        if (s.hot<0) return;
        const auto& item=(*s.items)[static_cast<size_t>(s.hot)];
        if (!item.enabled) return;
        if (!item.children.empty()) { expand(index,false); return; }
        chosen=&item; done=true;
    }
    void move(Sheet& s,int dir) {
        const int n=static_cast<int>(s.items->size());
        int next=s.hot;
        for (int i=0;i<n;++i) {
            next=next<0?(dir>0?0:n-1):(next+dir+n)%n;
            const auto& item=(*s.items)[static_cast<size_t>(next)];
            if (!item.separator && item.enabled) break;
        }
        s.hot=next;
        reveal(s);
        draw(s);
    }
    void reveal(Sheet& s) {
        const float y=s.top(s.hot), h=static_cast<float>(s.limit/s.scale);
        if (y<pad) s.scroll+=static_cast<int>(y-pad);
        else if (y+rowHeight>h-pad) s.scroll+=static_cast<int>(y+rowHeight-h+pad);
        s.scroll=std::max(0,s.scroll);
    }
    void key(WPARAM vk) {
        auto& s=*stack.back();
        switch (vk) {
        case VK_ESCAPE: if (stack.size()>1) { closeAfter(stack.size()-1); draw(*stack.back()); } else done=true; break;
        case VK_LEFT: if (stack.size()>1) { closeAfter(stack.size()-1); draw(*stack.back()); } break;
        case VK_RIGHT: expand(stack.size()-1,true); break;
        case VK_UP: move(s,-1); break;
        case VK_DOWN: case VK_TAB: move(s,1); break;
        case VK_HOME: s.hot=-1; move(s,1); break;
        case VK_END: s.hot=-1; move(s,-1); break;
        case VK_RETURN: case VK_SPACE:
            if (s.hot>=0 && !(*s.items)[static_cast<size_t>(s.hot)].children.empty()) expand(stack.size()-1,true);
            else pick(stack.size()-1);
            break;
        case VK_MENU: case VK_F10: done=true; break;
        }
    }
    LRESULT message(HWND wnd,UINT msg,WPARAM wp,LPARAM lp) {
        const size_t index=level(wnd);
        if (index==stack.size()) return DefWindowProcW(wnd,msg,wp,lp);
        auto& s=*stack[index];
        switch (msg) {
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT info{};
            HDC dc=BeginPaint(wnd,&info);
            if (s.surface.pixelWidth()) s.surface.copy(dc);
            EndPaint(wnd,&info);
            return 0;
        }
        case WM_NCACTIVATE: return DefWindowProcW(wnd,msg,TRUE,-1);
        case WM_ACTIVATE:
            if (index==0 && LOWORD(wp)==WA_INACTIVE) done=true;
            return 0;
        case WM_MOUSEACTIVATE: return index?MA_NOACTIVATE:MA_ACTIVATE;
        case WM_SETCURSOR: SetCursor(LoadCursorW(nullptr,IDC_ARROW)); return TRUE;
        case WM_MOUSEMOVE: {
            POINT pt{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)}, screen=pt;
            ClientToScreen(wnd,&screen);
            // A window appearing under a still pointer also sends this message.
            if (screen.x==lastPoint.x && screen.y==lastPoint.y) return 0;
            lastPoint=screen;
            const int hot=s.at(pt.y);
            if (hot!=s.hot) { s.hot=hot; draw(s); SetTimer(wnd,1,220,nullptr); }
            return 0;
        }
        case WM_TIMER: KillTimer(wnd,1); if (s.hot>=0) expand(index,false); return 0;
        case WM_MOUSEWHEEL: {
            const int room=std::max(0,static_cast<int>(s.top(static_cast<int>(s.items->size()))+static_cast<float>(s.scroll)+pad-static_cast<float>(s.limit/s.scale)));
            s.scroll=std::clamp(s.scroll-GET_WHEEL_DELTA_WPARAM(wp)*2/5,0,room);
            closeAfter(index+1); draw(s);
            return 0;
        }
        case WM_LBUTTONUP: case WM_RBUTTONUP:
            s.hot=s.at(GET_Y_LPARAM(lp)); pick(index); return 0;
        }
        return DefWindowProcW(wnd,msg,wp,lp);
    }
    static LRESULT CALLBACK proc(HWND wnd,UINT msg,WPARAM wp,LPARAM lp) {
        if (msg==WM_NCCREATE) SetWindowLongPtrW(wnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams));
        auto menu=reinterpret_cast<Menu*>(GetWindowLongPtrW(wnd,GWLP_USERDATA));
        try { return menu?menu->message(wnd,msg,wp,lp):DefWindowProcW(wnd,msg,wp,lp); }
        catch (const std::exception&) { menu->done=true; return 0; }
    }
};
}

const MenuNode* showMenu(HWND parent,const Model& model,const vector<MenuNode>& items,POINT screen) {
    if (items.empty()) return nullptr;
    const HWND before=GetForegroundWindow();
    if (!fluent()) {
        vector<const MenuNode*> ids;
        HMENU menu=nativeMenu(items,ids);
        SetForegroundWindow(parent);
        const auto id=static_cast<size_t>(TrackPopupMenuEx(menu,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON,screen.x,screen.y,parent,nullptr));
        DestroyMenu(menu);
        PostMessageW(parent,WM_NULL,0,0);
        return id && id<=ids.size()?ids[id-1]:nullptr;
    }
    static const ATOM registered=[]{
        WNDCLASSEXW cls{sizeof(cls)};
        cls.hInstance=GetModuleHandleW(nullptr); cls.lpszClassName=menuClass; cls.lpfnWndProc=Menu::proc;
        return RegisterClassExW(&cls);
    }();
    if (!registered) return nullptr;
    Menu menu(model);
    GetCursorPos(&menu.lastPoint);
    menu.open(items,screen,nullptr);
    MSG msg{};
    while (!menu.done && !menu.stack.empty()) {
        const auto got=GetMessageW(&msg,nullptr,0,0);
        if (got<=0) { if (!got) PostQuitMessage(static_cast<int>(msg.wParam)); break; }
        const bool ours=menu.level(msg.hwnd)<menu.stack.size();
        if (msg.message==WM_KEYDOWN || msg.message==WM_SYSKEYDOWN) { menu.key(msg.wParam); continue; }
        if (!ours && (msg.message==WM_LBUTTONDOWN || msg.message==WM_RBUTTONDOWN || msg.message==WM_NCLBUTTONDOWN)) break;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    // Give focus back unless the person moved to another window themselves.
    const bool ours=!menu.stack.empty() && GetForegroundWindow()==menu.stack.front()->wnd;
    menu.done=true;
    menu.closeAfter(0);
    if (ours && before && IsWindow(before)) SetForegroundWindow(before);
    return menu.chosen;
}
