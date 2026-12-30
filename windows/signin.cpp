#include "stream.hpp"
#include <wrl.h>
#include <WebView2.h>
#include <dpapi.h>
#include <atomic>
#include <mutex>

using Microsoft::WRL::Callback;

// The person signs in on Google's own page. 12Bar never sees the password. It
// keeps YouTube's cookies, encrypted for this Windows account, and nothing from
// Google's other sites. The page runs in a private profile that ends with the
// window, so no browser replaces the session behind yt-dlp's back.

static constexpr wchar_t signInClass[]=L"12Bar.Blood.SignIn.v1";
static constexpr wchar_t signInPage[]=L"https://accounts.google.com/ServiceLogin?service=youtube&continue=https%3A%2F%2Fwww.youtube.com%2Fsignin%3Faction_handle_signin%3Dtrue%26app%3Ddesktop%26next%3D%252F";

static std::mutex vault;
static std::atomic<unsigned> version{};
static std::atomic<int> known{-1};

static fs::path vaultPath() { return configPath().parent_path()/L"youtube.bin"; }

static std::string crypt(const std::string& text,bool seal) {
    DATA_BLOB in{static_cast<DWORD>(text.size()),reinterpret_cast<BYTE*>(const_cast<char*>(text.data()))}, out{};
    const BOOL ok=seal?CryptProtectData(&in,L"12Bar YouTube",nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&out)
        :CryptUnprotectData(&in,nullptr,nullptr,nullptr,nullptr,CRYPTPROTECT_UI_FORBIDDEN,&out);
    if (!ok) return {};
    std::string result(reinterpret_cast<char*>(out.pbData),out.cbData);
    SecureZeroMemory(out.pbData,out.cbData);
    LocalFree(out.pbData);
    return result;
}
static bool usable(const std::string& text) { return text.starts_with("# Netscape HTTP Cookie File") && text.find("\tLOGIN_INFO\t")!=std::string::npos; }

static bool store(const std::string& text) {
    const auto sealed=crypt(text,true);
    if (sealed.empty()) return false;
    std::error_code ec;
    fs::create_directories(vaultPath().parent_path(),ec);
    const auto part=vaultPath().wstring()+L".part";
    {
        std::ofstream file(fs::path(part),std::ios::binary|std::ios::trunc);
        file.write(sealed.data(),static_cast<std::streamsize>(sealed.size()));
        file.close();
        if (!file) return false;
    }
    return MoveFileExW(part.c_str(),vaultPath().c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)!=FALSE;
}

std::string accountCookies() {
    std::lock_guard hold(vault);
    std::ifstream file(vaultPath(),std::ios::binary);
    const std::string sealed{std::istreambuf_iterator<char>(file),{}};
    auto text=sealed.empty()?sealed:crypt(sealed,false);
    return usable(text)?text:std::string();
}
bool signedIn() {
    if (known<0) known=accountCookies().empty()?0:1;
    return known==1;
}
unsigned accountVersion() { return version; }
void refreshCookies(const std::string& text,unsigned from) {
    std::lock_guard hold(vault);
    if (from==version && usable(text)) store(text);
}
void signOut() {
    std::lock_guard hold(vault);
    ++version;
    std::error_code ec;
    fs::remove(vaultPath(),ec);
    known=fs::exists(vaultPath(),ec)?1:0;
}

struct SignIn {
    HWND window{}, owner{};
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> web;
    bool done{};
};
static SignIn* open{};

static std::string narrow(LPWSTR text) {
    std::string result;
    if (text) {
        const int n=WideCharToMultiByte(CP_UTF8,0,text,-1,nullptr,0,nullptr,nullptr);
        if (n>1) { result.resize(static_cast<size_t>(n)); WideCharToMultiByte(CP_UTF8,0,text,-1,result.data(),n,nullptr,nullptr); result.pop_back(); }
        CoTaskMemFree(text);
    }
    return result;
}

static void collected(ICoreWebView2CookieList* list) {
    UINT count=0;
    if (!open || open->done || !list || FAILED(list->get_Count(&count))) return;
    std::string text="# Netscape HTTP Cookie File\n\n";
    for (UINT i=0;i<count;++i) {
        ComPtr<ICoreWebView2Cookie> cookie;
        LPWSTR name=nullptr,value=nullptr,domain=nullptr,path=nullptr;
        BOOL http=FALSE,secure=FALSE,session=FALSE;
        double expires=0;
        if (FAILED(list->GetValueAtIndex(i,&cookie))) continue;
        cookie->get_Name(&name); cookie->get_Value(&value); cookie->get_Domain(&domain); cookie->get_Path(&path);
        cookie->get_IsHttpOnly(&http); cookie->get_IsSecure(&secure); cookie->get_IsSession(&session); cookie->get_Expires(&expires);
        const auto n=narrow(name), v=narrow(value), d=narrow(domain), p=narrow(path);
        if (!d.ends_with("youtube.com") || (n+v+d+p).find_first_of("\t\r\n")!=std::string::npos) continue;
        text+=std::string(http?"#HttpOnly_":"")+d+"\t"+(d.starts_with(".")?"TRUE":"FALSE")+"\t"+p+"\t"+(secure?"TRUE":"FALSE")+"\t"+
            std::to_string(session?0:static_cast<long long>(expires))+"\t"+n+"\t"+v+"\n";
    }
    if (!usable(text)) return;
    bool saved=false;
    { std::lock_guard hold(vault); ++version; saved=store(text); if (saved) known=1; }
    SecureZeroMemory(text.data(),text.size());
    open->done=saved;
    if (!saved) { MessageBoxW(open->window,L"12Bar could not save the sign-in.",appTitle,MB_ICONWARNING); return; }
    PostMessageW(open->window,WM_CLOSE,0,0);
}

static void lookForAccount() {
    ComPtr<ICoreWebView2_2> two;
    ComPtr<ICoreWebView2CookieManager> cookies;
    if (!open || !open->web || FAILED(open->web.As(&two)) || FAILED(two->get_CookieManager(&cookies))) return;
    cookies->GetCookies(L"https://www.youtube.com/",Callback<ICoreWebView2GetCookiesCompletedHandler>([](HRESULT ok,ICoreWebView2CookieList* list)->HRESULT {
        if (SUCCEEDED(ok)) collected(list);
        return S_OK;
    }).Get());
}

static void failedToOpen() {
    if (!open) return;
    MessageBoxW(open->window,L"The sign-in page needs the Microsoft Edge WebView2 Runtime, and it did not start.",appTitle,MB_ICONWARNING);
    if (open) DestroyWindow(open->window);
}

static HRESULT arrived(HRESULT ok,ICoreWebView2Controller* controller) {
    if (!open) { if (controller) controller->Close(); return S_OK; }
    if (FAILED(ok) || !controller || FAILED(controller->get_CoreWebView2(&open->web))) { failedToOpen(); return S_OK; }
    open->controller=controller;
    RECT area{};
    GetClientRect(open->window,&area);
    controller->put_Bounds(area);
    auto* web=open->web.Get();
    ComPtr<ICoreWebView2Settings> settings;
    if (SUCCEEDED(web->get_Settings(&settings))) { settings->put_AreDevToolsEnabled(FALSE); settings->put_IsStatusBarEnabled(FALSE); }
    EventRegistrationToken token{};
    web->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>([](ICoreWebView2*,ICoreWebView2NavigationCompletedEventArgs*)->HRESULT {
        lookForAccount();
        return S_OK;
    }).Get(),&token);
    // The title names the site, so the person can see whose page asks for a password.
    web->add_SourceChanged(Callback<ICoreWebView2SourceChangedEventHandler>([](ICoreWebView2* page,ICoreWebView2SourceChangedEventArgs*)->HRESULT {
        LPWSTR address=nullptr;
        if (open && SUCCEEDED(page->get_Source(&address)) && address) {
            const wstring text=address;
            CoTaskMemFree(address);
            const auto start=text.find(L"://");
            if (start!=wstring::npos) SetWindowTextW(open->window,(L"Sign in to YouTube  ·  "+text.substr(start+3,text.find(L'/',start+3)-start-3)).c_str());
        }
        return S_OK;
    }).Get(),&token);
    web->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>([](ICoreWebView2* page,ICoreWebView2NewWindowRequestedEventArgs* args)->HRESULT {
        LPWSTR address=nullptr;
        args->put_Handled(TRUE);
        if (SUCCEEDED(args->get_Uri(&address)) && address) { if (wcsncmp(address,L"https://",8)==0) page->Navigate(address); CoTaskMemFree(address); }
        return S_OK;
    }).Get(),&token);
    web->Navigate(signInPage);
    controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
    return S_OK;
}

static LRESULT CALLBACK signInProc(HWND window,UINT msg,WPARAM wp,LPARAM lp) {
    if (open && open->window==window) switch (msg) {
    case WM_SIZE:
        if (open->controller) { RECT area{}; GetClientRect(window,&area); open->controller->put_Bounds(area); }
        return 0;
    case WM_SETFOCUS:
        if (open->controller) open->controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
        return 0;
    case WM_DPICHANGED: {
        const auto* r=reinterpret_cast<RECT*>(lp);
        SetWindowPos(window,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);
        return 0;
    }
    case WM_DESTROY: {
        const auto ended=std::unique_ptr<SignIn>(std::exchange(open,nullptr));
        if (ended->controller) ended->controller->Close();
        PostMessageW(ended->owner,wmStream,0,0);
        return 0;
    }
    default: break;
    }
    return DefWindowProcW(window,msg,wp,lp);
}

void openSignIn(HWND owner) {
    if (open) { ShowWindow(open->window,SW_RESTORE); SetForegroundWindow(open->window); return; }
    const auto instance=GetModuleHandleW(nullptr);
    static const bool registered=[&]{
        WNDCLASSEXW kind{sizeof(kind)};
        kind.lpfnWndProc=signInProc; kind.hInstance=instance; kind.lpszClassName=signInClass;
        kind.hCursor=LoadCursorW(nullptr,IDC_ARROW); kind.hIcon=LoadIconW(instance,MAKEINTRESOURCEW(1));
        kind.hbrBackground=static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH));
        return RegisterClassExW(&kind)!=0;
    }();
    if (!registered) return;
    MONITORINFO monitor{sizeof(monitor)};
    GetMonitorInfoW(MonitorFromWindow(owner,MONITOR_DEFAULTTOPRIMARY),&monitor);
    const double scale=GetDpiForWindow(owner)/96.;
    const auto& work=monitor.rcWork;
    const int w=std::min<int>(px(520,scale),work.right-work.left), h=std::min<int>(px(720,scale),work.bottom-work.top);
    open=new SignIn;
    open->owner=owner;
    open->window=CreateWindowExW(0,signInClass,L"Sign in to YouTube",WS_OVERLAPPEDWINDOW,
        (work.left+work.right-w)/2,(work.top+work.bottom-h)/2,w,h,nullptr,nullptr,instance,nullptr);
    if (!open->window) { delete std::exchange(open,nullptr); return; }
    ShowWindow(open->window,SW_SHOW);
    SetForegroundWindow(open->window);
    const auto folder=configPath().parent_path()/L"signin";
    const HRESULT ok=CreateCoreWebView2EnvironmentWithOptions(nullptr,folder.c_str(),nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>([](HRESULT made,ICoreWebView2Environment* environment)->HRESULT {
            if (!open) return S_OK;
            ComPtr<ICoreWebView2Environment10> ten;
            ComPtr<ICoreWebView2ControllerOptions> options;
            if (FAILED(made) || !environment || FAILED(environment->QueryInterface(IID_PPV_ARGS(&ten))) ||
                FAILED(ten->CreateCoreWebView2ControllerOptions(&options)) || FAILED(options->put_IsInPrivateModeEnabled(TRUE)) ||
                FAILED(ten->CreateCoreWebView2ControllerWithOptions(open->window,options.Get(),
                    Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(arrived).Get()))) failedToOpen();
            return S_OK;
        }).Get());
    if (FAILED(ok)) failedToOpen();
}
void closeSignIn() { if (open) DestroyWindow(open->window); }

int checkSignIn() {
    std::ofstream out("signin.txt");
    const std::string sample="# Netscape HTTP Cookie File\n\n#HttpOnly_.youtube.com\tTRUE\t/\tTRUE\t0\tLOGIN_INFO\tsample\n";
    const auto sealed=crypt(sample,true);
    const bool kept=usable(sample) && sealed.find("sample")==std::string::npos && crypt(sealed,false)==sample;
    const HWND owner=CreateWindowExW(0,L"STATIC",nullptr,0,0,0,0,0,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    openSignIn(owner);
    bool page=false;
    for (const double until=clockMs()+15000;clockMs()<until && open;) {
        MSG msg;
        while (PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
        wchar_t title[200]{};
        if (open) GetWindowTextW(open->window,title,200);
        page|=wcsstr(title,L"accounts.google.com")!=nullptr;
        Sleep(10);
    }
    closeSignIn();
    DestroyWindow(owner);
    out<<(kept?"PASS":"FAILED")<<" encryption\n"<<(page?"PASS":"FAILED")<<" Google's sign-in page\n";
    return kept && page?0:9;
}
