#include "features.hpp"
#include <uiautomation.h>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>
#pragma comment(lib,"uiautomationcore.lib")

static void split(wstring raw,MenuNode& node) {
    if (auto tab=raw.find(L'\t');tab!=wstring::npos) { node.hint=raw.substr(tab+1); raw.resize(tab); }
    for (size_t i=0;i<raw.size();++i) {
        if (raw[i]==L'&') { if (i+1>=raw.size() || raw[i+1]!=L'&') continue; ++i; }
        node.text+=raw[i];
    }
}

// Menu handles are shared across the desktop, so their text can be read in
// place. Many apps fill a submenu only when told it is about to open.
static void readClassic(HWND owner,HMENU menu,int depth,int& budget,vector<MenuNode>& out) {
    MENUINFO style{sizeof(style)};
    style.fMask=MIM_STYLE;
    const bool notify=GetMenuInfo(menu,&style) && (style.dwStyle&MNS_NOTIFYBYPOS);
    const int count=GetMenuItemCount(menu);
    for (int i=0;i<count && budget>0;++i,--budget) {
        wchar_t text[512]{};
        MENUITEMINFOW info{sizeof(info)};
        info.fMask=MIIM_FTYPE|MIIM_STATE|MIIM_ID|MIIM_SUBMENU|MIIM_STRING;
        info.dwTypeData=text; info.cch=511;
        if (!GetMenuItemInfoW(menu,static_cast<UINT>(i),TRUE,&info)) continue;
        MenuNode node;
        if (info.fType&MFT_SEPARATOR) {
            if (depth && !out.empty() && !out.back().separator) { node.separator=true; out.push_back(node); }
            continue;
        }
        split(text,node);
        if (node.text.empty()) continue;  // drawn by its owner, nothing to show
        node.id=static_cast<int>(info.wID);
        node.enabled=!(info.fState&MFS_DISABLED);
        node.checked=(info.fState&MFS_CHECKED)!=0;
        node.menu=menu; node.position=static_cast<UINT>(i); node.byPosition=notify;
        if (info.hSubMenu && depth<4) {
            DWORD_PTR ignored=0;
            SendMessageTimeoutW(owner,WM_INITMENUPOPUP,reinterpret_cast<WPARAM>(info.hSubMenu),MAKELPARAM(i,FALSE),SMTO_ABORTIFHUNG|SMTO_BLOCK,60,&ignored);
            readClassic(owner,info.hSubMenu,depth+1,budget,node.children);
            if (node.children.empty()) node.enabled=false;
        }
        out.push_back(std::move(node));
    }
    while (!out.empty() && out.back().separator) out.pop_back();
}

static ComPtr<IUIAutomationElementArray> modernItems(IUIAutomation* automation,HWND owner) {
    ComPtr<IUIAutomationElement> root;
    ComPtr<IUIAutomationCondition> isBar,isItem;
    ComPtr<IUIAutomationElementArray> bars;
    VARIANT type; type.vt=VT_I4;
    type.lVal=UIA_MenuBarControlTypeId;
    if (FAILED(automation->ElementFromHandle(owner,&root)) || !root ||
        FAILED(automation->CreatePropertyCondition(UIA_ControlTypePropertyId,type,&isBar))) return {};
    type.lVal=UIA_MenuItemControlTypeId;
    if (FAILED(automation->CreatePropertyCondition(UIA_ControlTypePropertyId,type,&isItem)) ||
        FAILED(root->FindAll(TreeScope_Descendants,isBar.Get(),&bars)) || !bars) return {};
    RECT window{}; GetWindowRect(owner,&window);
    const int reach=MulDiv(130,static_cast<int>(GetDpiForWindow(owner)),96);
    int count=0; bars->get_Length(&count);
    for (int i=0;i<count;++i) {
        ComPtr<IUIAutomationElement> bar;
        ComPtr<IUIAutomationElementArray> items;
        RECT rc{}; int total=0;
        // Skip the title bar's system menu and any menu bar inside page content.
        if (FAILED(bars->GetElement(i,&bar)) || FAILED(bar->get_CurrentBoundingRectangle(&rc)) || rc.top>window.top+reach) continue;
        if (FAILED(bar->FindAll(TreeScope_Descendants,isItem.Get(),&items)) || !items || FAILED(items->get_Length(&total)) || total<2) continue;
        return items;
    }
    return {};
}

static ComPtr<IUIAutomation> automationClient() {
    ComPtr<IUIAutomation> automation;
    ComPtr<IUIAutomation2> limits;
    if (FAILED(CoCreateInstance(__uuidof(CUIAutomation8),nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&automation)))) return {};
    if (SUCCEEDED(automation.As(&limits))) { limits->put_ConnectionTimeout(400); limits->put_TransactionTimeout(400); }
    return automation;
}

// UI Automation must not run on a thread that owns windows. One worker exists
// only after the first request, so the feature costs nothing until used.
namespace {
struct Worker {
    std::mutex lock;
    std::condition_variable_any wake;
    std::function<void()> job;
    std::jthread thread;
    void post(std::function<void()> next) {
        {
            std::lock_guard hold(lock);
            job=std::move(next);
            if (!thread.joinable()) thread=std::jthread([this](std::stop_token stop) {
                if (FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED))) return;
                while (true) {
                    std::function<void()> now;
                    {
                        std::unique_lock wait(lock);
                        if (!wake.wait(wait,stop,[&]{return static_cast<bool>(job);})) break;
                        now=std::exchange(job,nullptr);
                    }
                    now();
                }
                CoUninitialize();
            });
        }
        wake.notify_all();
    }
};
struct Reply { std::mutex lock; std::condition_variable ready; bool done{}; AppMenu menu; };
}
static Worker worker;
void stopAppMenu() {
    if (!worker.thread.joinable()) return;
    worker.thread.request_stop();
    worker.wake.notify_all();
    joinWorker(worker.thread,L"app menu");
}

AppMenu readAppMenu(const Target& app,int timeoutMs) {
    if (!app.live() || IsHungAppWindow(app.hwnd)) return {};
    auto reply=std::make_shared<Reply>();
    worker.post([reply,owner=app.hwnd,pid=app.pid] {
        AppMenu menu{owner,pid,{}};
        if (HMENU bar=GetMenu(owner)) {
            int budget=600;
            readClassic(owner,bar,0,budget,menu.items);
        } else if (auto automation=automationClient()) {
            if (auto items=modernItems(automation.Get(),owner)) {
                int count=0; items->get_Length(&count);
                for (int i=0;i<std::min(count,24);++i) {
                    ComPtr<IUIAutomationElement> item;
                    BSTR name=nullptr; BOOL enabled=TRUE;
                    if (FAILED(items->GetElement(i,&item)) || FAILED(item->get_CurrentName(&name)) || !name) continue;
                    item->get_CurrentIsEnabled(&enabled);
                    MenuNode node;
                    node.text=name; node.enabled=enabled!=FALSE; node.element=i;
                    SysFreeString(name);
                    if (!node.text.empty()) menu.items.push_back(std::move(node));
                }
            }
        }
        std::lock_guard hold(reply->lock);
        reply->menu=std::move(menu); reply->done=true;
        reply->ready.notify_all();
    });
    std::unique_lock wait(reply->lock);
    if (!reply->ready.wait_for(wait,std::chrono::milliseconds(timeoutMs),[&]{return reply->done;})) return {};
    return std::move(reply->menu);
}

bool invokeAppMenu(const AppMenu& menu,const MenuNode& node) {
    DWORD pid=0;
    if (!IsWindow(menu.owner) || !GetWindowThreadProcessId(menu.owner,&pid) || pid!=menu.pid) return false;
    SetForegroundWindow(menu.owner);
    if (node.menu) {
        if (node.byPosition) return PostMessageW(menu.owner,WM_MENUCOMMAND,node.position,reinterpret_cast<LPARAM>(node.menu))!=FALSE;
        const UINT msg=node.id>=0xF000?WM_SYSCOMMAND:WM_COMMAND;
        return PostMessageW(menu.owner,msg,static_cast<WPARAM>(node.id),0)!=FALSE;
    }
    if (node.element<0) return false;
    // A modern menu only exists while open, so open it in the app itself.
    worker.post([owner=menu.owner,index=node.element,name=node.text] {
        auto automation=automationClient();
        auto items=automation?modernItems(automation.Get(),owner):nullptr;
        ComPtr<IUIAutomationElement> item;
        BSTR current=nullptr;
        if (!items || FAILED(items->GetElement(index,&item)) || FAILED(item->get_CurrentName(&current)) || !current) return;
        const bool same=name==current;
        SysFreeString(current);
        if (!same) return;
        ComPtr<IUIAutomationExpandCollapsePattern> expand;
        ComPtr<IUIAutomationInvokePattern> invoke;
        if (SUCCEEDED(item->GetCurrentPatternAs(UIA_ExpandCollapsePatternId,IID_PPV_ARGS(&expand))) && expand && SUCCEEDED(expand->Expand())) return;
        if (SUCCEEDED(item->GetCurrentPatternAs(UIA_InvokePatternId,IID_PPV_ARGS(&invoke))) && invoke) invoke->Invoke();
    });
    return true;
}
