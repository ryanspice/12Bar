#include "shell.hpp"
#include "ask.hpp"

// The center panel: what the open window shares, the conversation, and the steps
// a person can approve. ask.cpp does the talking.

static wstring programTitle(const Target& t) {
    // "Notes - Notepad" and "Inbox — Mail" both end with the program's name.
    const auto dash=t.title.find_last_of(L"-–—");
    if (dash!=wstring::npos && dash+2<t.title.size() && t.title[dash+1]==L' ' && t.title.size()-dash<40) return t.title.substr(dash+2);
    const auto stem=fs::path(t.exe).stem().wstring();
    return stem.empty() || t.distinct()?t.title:stem;
}

wstring stepLabel(const Step& step,const Model& m) {
    const auto& app=m.chat.app;
    switch (step.kind) {
    case Step::NewWindow: return L"New "+app+L" window";
    case Step::Left: return L"Snap "+app+L" to the left";
    case Step::Right: return L"Snap "+app+L" to the right";
    case Step::Maximize: return L"Maximize "+app;
    case Step::Minimize: return L"Minimize "+app;
    case Step::Close: return L"Close "+app;
    case Step::Switch: return L"Switch to "+step.name;
    case Step::Open: return L"Open "+step.name;
    default: return {};
    }
}

static const Target* namedTarget(const Model& m,const Step& step) {
    const auto name=lower(step.name);
    if (step.kind==Step::Switch) {
        for (const auto& t:m.running) if (lower(t.title)==name) return &t;
        for (const auto& t:m.running) if (lower(t.title).find(name)!=wstring::npos) return &t;
        return nullptr;
    }
    for (const auto* list:{&m.links.pinned,&m.links.programs}) for (const auto& t:*list) if (lower(t.title)==name) return &t;
    return nullptr;
}

int panelTotal(const Model& m) {
    switch (m.flow.panel) {
    case K_TRAY: return static_cast<int>(m.tray.size());
    case K_MEDIA: return static_cast<int>(m.prefs.stations.size());
    case K_SOUND: return static_cast<int>(m.sounds.size());
    case K_NETWORK: return m.network.count();
    case K_ANCHOR: return std::min(chatHeight(m),900)*10+static_cast<int>(std::min<size_t>(m.chat.steps.size(),3))+(m.chat.subject.title.empty()?0:5);
    default: return static_cast<int>(std::min<size_t>(m.results.size(),999));
    }
}

void DesktopBar::openChat() {
    auto& c=model.chat;
    // Steps belong to the window they were suggested for.
    if (!c.asking && (c.subject.hwnd!=model.active.hwnd || c.subject.key()!=model.active.key()))
        std::erase_if(c.steps,[](const Step& s){return s.kind<Step::Switch;});
    c.subject=model.active;
    c.app=c.subject.title.empty()?L"":programTitle(c.subject);
    c.selection.clear();
    c.scroll=0; c.copied=false;
    if (smoke) return;
    if (model.prefs.share && !c.subject.title.empty()) readSelection(bar.handle,c.subject);
    warmAsk(bar.handle,c.mode?model.prefs.dot:L"");
}

void DesktopBar::ask(int via,const wstring& text,bool alone) {
    auto& c=model.chat;
    AskJob job;
    job.via=via; job.text=text; job.alone=alone; job.caller=model.prefs.dot; job.shot=model.prefs.share?c.shot:nullptr; job.dotNext=c.stage==1;
    if (!alone) {
        // The person's own words and Instant's answers. Dot's stay out.
        const wstring* asked=nullptr;
        for (size_t i=0;i+1<c.turns.size();++i) {
            if (c.turns[i].who==0) asked=&c.turns[i].text;
            if (c.turns[i].who!=1 || !asked) continue;
            if (!job.earlier.empty() && job.earlier.back().first==*asked) job.earlier.back().second=c.turns[i].text;
            else job.earlier.emplace_back(*asked,c.turns[i].text);
        }
        if (job.earlier.size()>6) job.earlier.erase(job.earlier.begin(),job.earlier.end()-6);
    }
    c.steps.clear();
    c.turns.push_back({via==K_MODE?1:2,L""});
    c.progress=via==K_MODE?c.stage==1?L"Instant is drafting":c.stage==3?L"Instant is putting it together":L"Instant is answering":L"Asking Dot";
    c.asking=true; c.copied=false; c.scroll=0; c.since=clockMs();
    if (!smoke && !startAsk(bar.handle,std::move(job))) { c.turns.back()={3,L"Still finishing the last question."}; c.asking=false; }
    pacer.run();
}

void DesktopBar::sendChat() {
    auto& c=model.chat;
    if (c.asking) { cancelAsk(); return; }
    auto question=model.query;
    while (!question.empty() && iswspace(question.back())) question.pop_back();
    if (question.empty()) return;
    const bool shares=model.prefs.share && !c.subject.title.empty();
    const bool dot=c.mode==1;
    const auto text=askMessage(question,shares?c.app:L"",shares?excerpt(c.subject.title,300):L"",shares?(dot?excerpt(c.selection,1500):c.selection):L"");
    c.question=question; c.draft.clear(); c.check.clear();
    c.stage=c.mode==2?1:0;
    // The screen the window is on, or the bar's. The worker takes it right away.
    c.shot=model.prefs.share?std::make_shared<Shot>(Shot{MonitorFromWindow(shares && c.subject.live()?c.subject.hwnd:bar.handle,MONITOR_DEFAULTTONEAREST),fly.handle,{}}):nullptr;
    c.turns.push_back({0,question});
    SetWindowTextW(edit,L"");
    ask(dot?K_MODE+1:K_MODE,text,c.mode!=0);
    if (c.turns.size()>60) c.turns.erase(c.turns.begin(),c.turns.begin()+20);
}

void DesktopBar::askNews() { if (const auto news=takeAsk()) heard(*news); }

void DesktopBar::heard(const AskNews& news) {
    auto& c=model.chat;
    if (!c.asking || c.turns.empty()) return;
    auto& turn=c.turns.back();
    vector<Step> found;
    if (news.state==AskNews::Failed) {
        // Keep what had arrived, and say why it ends there.
        if (turn.text.empty()) turn={3,news.text}; else c.turns.push_back({3,news.text});
        c.asking=false; c.stage=0;
    } else {
        turn.text=turn.who==1?splitSteps(news.text,found):news.text;
        if (turn.who==1 && !news.model.empty()) c.model=news.model;
        if (!news.progress.empty()) c.progress=news.progress;
    }
    if (news.state==AskNews::Done) {
        c.asking=false;
        // A Together round goes on by itself: draft, Dot's check, final answer.
        const int stage=turn.text.empty()?0:c.stage;
        const auto said=turn.text;
        if (turn.text.empty()) turn.text=found.empty()?L"No answer came back.":L"This can do it:";
        if (stage==1) { c.draft=said; c.stage=2; ask(K_MODE+1,checkMessage(c.question,c.draft),true); }
        else if (stage==2) { c.check=said; c.stage=3; ask(K_MODE,finishMessage(c.question,c.draft,c.check),true); }
        else {
            std::erase_if(found,[&](const Step& s){return s.kind>=Step::Switch?!namedTarget(model,s):!c.subject.live();});
            c.steps=std::move(found);
            c.stage=0;
        }
    }
    if (model.flow.panel==K_ANCHOR) layoutFlyout(false);
}

void DesktopBar::runStep(const Step& step) {
    auto& c=model.chat;
    if (c.asking) return;
    std::optional<Target> target;
    if (step.kind>=Step::Switch) { if (const auto* t=namedTarget(model,step)) target=*t; }
    else target=c.subject;
    std::erase(c.steps,step);
    dispatch(K_DISMISS);
    if (smoke) return;
    bool ok=false;
    if (target) switch (step.kind) {
        case Step::NewWindow: ok=perform(*target,MenuNew); break;
        case Step::Left: ok=perform(*target,MenuLeft); break;
        case Step::Right: ok=perform(*target,MenuRight); break;
        case Step::Maximize: ok=IsZoomed(target->hwnd) || perform(*target,MenuMaximize); break;
        case Step::Minimize: ok=perform(*target,MenuMinimize); break;
        case Step::Close: ok=perform(*target,MenuClose); break;
        default: ok=launchTarget(*target,true); break;
    }
    if (!ok) notice(L"The selected app is no longer available.");
}

static bool snap(const Target& t,bool right) {
    if (!t.live() || IsHungAppWindow(t.hwnd)) return false;
    if (IsIconic(t.hwnd) || IsZoomed(t.hwnd)) ShowWindow(t.hwnd,SW_RESTORE);
    MONITORINFO info{sizeof(info)};
    RECT outer{}, inner{};
    if (!GetMonitorInfoW(MonitorFromWindow(t.hwnd,MONITOR_DEFAULTTONEAREST),&info) || !GetWindowRect(t.hwnd,&outer)) return false;
    // Windows gives most windows an invisible border. Line up what is visible.
    if (FAILED(DwmGetWindowAttribute(t.hwnd,DWMWA_EXTENDED_FRAME_BOUNDS,&inner,sizeof(inner)))) inner=outer;
    const auto& work=info.rcWork;
    const LONG middle=(work.left+work.right)/2;
    const RECT want{(right?middle:work.left)-(inner.left-outer.left),work.top-(inner.top-outer.top),
        (right?work.right:middle)+(outer.right-inner.right),work.bottom+(outer.bottom-inner.bottom)};
    SetForegroundWindow(t.hwnd);
    return SetWindowPos(t.hwnd,nullptr,want.left,want.top,want.right-want.left,want.bottom-want.top,SWP_NOZORDER|SWP_NOACTIVATE|SWP_ASYNCWINDOWPOS)!=FALSE;
}

bool DesktopBar::perform(const Target& t,int command) {
    switch (command) {
    case MenuShow: return launchTarget(t,false);
    case MenuMinimize: return toggleWindow(t,true);
    case MenuMaximize: return t.live() && ShowWindowAsync(t.hwnd,IsZoomed(t.hwnd)?SW_RESTORE:SW_MAXIMIZE);
    case MenuClose: return t.live() && PostMessageW(t.hwnd,WM_CLOSE,0,0);
    case MenuLeft: case MenuRight: return snap(t,command==MenuRight);
    case MenuFolder: return !t.path.empty() && openLocation(fs::path(t.path).parent_path().wstring());
    case MenuNew: {
        const auto file=lower(fs::path(t.exe).filename().wstring());
        if (file==L"explorer.exe") return sendShortcut('E');
        if (file==L"firefox.exe") return openLocation(t.exe,L"-new-window about:blank");
        if (file==L"code.exe" || file==L"chrome.exe" || file==L"msedge.exe") return openLocation(t.exe,L"--new-window");
        return openLocation(t.path.empty()?t.exe:t.path);
    }
    default: return false;
    }
}

// Everything in the panel that keeps it open.
void DesktopBar::chatAction(int id) {
    auto& c=model.chat;
    switch (id) {
    case K_SHARE:
        model.prefs.share=!model.prefs.share;
        save();
        if (model.prefs.share && !smoke && !c.subject.title.empty()) c.selection.clear();
        break;
    case K_SEND: sendChat(); break;
    case K_COPY:
        for (auto t=c.turns.rbegin();t!=c.turns.rend();++t) if ((t->who==1 || t->who==2) && !t->text.empty()) {
            if (smoke) { c.copied=true; break; }
            if (!OpenClipboard(bar.handle)) break;
            EmptyClipboard();
            const size_t bytes=(t->text.size()+1)*sizeof(wchar_t);
            if (const HGLOBAL block=GlobalAlloc(GMEM_MOVEABLE,bytes)) {
                memcpy(GlobalLock(block),t->text.c_str(),bytes);
                GlobalUnlock(block);
                c.copied=SetClipboardData(CF_UNICODETEXT,block)!=nullptr;
                if (!c.copied) GlobalFree(block);
            }
            CloseClipboard();
            break;
        }
        break;
    case K_CLEAR:
        if (c.asking) cancelAsk();
        c.shot.reset();
        c.turns.clear(); c.steps.clear(); c.question.clear(); c.draft.clear(); c.check.clear();
        c.stage=0; c.asking=false; c.scroll=0;
        forgetAsk();
        break;
    default:
        if (id>=K_MODE && id<K_MODE+3) {
            if (id>K_MODE && model.prefs.dot.empty()) c.turns.push_back({3,L"Dot is not set up here. Its caller script goes in 12Bar's settings file, as the README describes."});
            else {
                c.mode=id-K_MODE;
                if (c.mode && !smoke) warmAsk(bar.handle,model.prefs.dot);
            }
        } else if (id>=K_STEP && id<K_STEP+3) {
            if (const auto i=static_cast<size_t>(id-K_STEP);i<c.steps.size()) { const auto step=c.steps[i]; runStep(step); }
        } else if (id>=K_DO && id<K_DO+6) runStep({static_cast<Step::Kind>(Step::NewWindow+id-K_DO),{}});
        break;
    }
    if (model.flow.panel!=K_ANCHOR) return;
    // Typing goes on where it was.
    fly.key=0;
    if (!smoke) SetFocus(edit);
}

void DesktopBar::scrollChat(int amount) {
    const auto* box=fly.scene.find(K_CHAT);
    if (!box) return;
    const float most=static_cast<float>(std::max(0,chatHeight(model)-box->h));
    model.chat.scroll=std::clamp(model.chat.scroll+static_cast<float>(amount)*54.f,0.f,most);
    draw(fly);
}
