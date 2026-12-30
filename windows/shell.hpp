#pragma once
#include "pace.hpp"
#include "features.hpp"
#include "details.hpp"
#include "tray.hpp"

struct NativeWindow {
    HWND handle{};
    Scene scene;
    Surface surface;
    int hover{},pressed{},key{};
    bool tracking{};
    int pick(POINT client) const { return scene.hit(dip(client.x,surface.scale),dip(client.y,surface.scale)); }
    int atCursor() const {
        POINT p{};
        if (!IsWindowVisible(handle) || !GetCursorPos(&p) || !ScreenToClient(handle,&p)) return 0;
        return pick(p);
    }
};

struct Bench;

struct DesktopBar {
    NativeWindow bar, fly, settings;
    HWND edit{}, tip{};
    HFONT editFont{};
    HBRUSH editBrush{};
    HWINEVENTHOOK foregroundHook{};
    Model model;
    Flow preferences{};
    vector<MONITORINFO> monitors;
    NOTIFYICONDATAW icon{};
    fs::path config;
    RECT area{};
    double scale{1.}, panelScale{1.}, settingsScale{1.};
    bool ready{}, smoke{}, inMenu{}, inReflow{}, reserved{}, closing{}, manualHide{}, fullscreen{}, changingText{};
    bool editVisible{}, showSettings{}, trayAdded{}, callbackQueued{}, mediaReady{}, avatarReady{};
    int editSize{}, popupAnchor{}, drag{}, oldPanel{};
    UINT taskbarCreated{};
    DWORD lastTick{}, nextRefresh{}, playAt{};
    double animatedAt{};
    Pacer pacer;
    RECT stale{};                 // rail pixels the next frame repaints
    std::optional<int> dragTo;    // newest slider position not yet applied
    UINT beat{};
    RECT flyAt{};
    int flyShape{};
    bool flyLate{};               // icons arrived for the open panel
    wstring tooltip;
    std::optional<Target> clicked;
    // The window another program opens for a click on its tray icon.
    struct Popup {
        DWORD pid{}, until{};
        int x{}, moves{};
        HWND window{};
        HWINEVENTHOOK hook{};
    } popup;
    void followPopup(DWORD pid,int x);
    void popupMoved(DWORD event,HWND window);
    void releasePopup();
    DWORD joinAt{};
    void changeVolume(int id,int level,bool muted);
    void joinNetwork(size_t index);
    void openChat();
    void sendChat();
    void ask(int via,const wstring& text,bool alone);
    void askNews();
    void heard(const struct AskNews& news);
    void runStep(const Step& step);
    void chatAction(int id);
    void scrollChat(int amount);
    bool perform(const Target& t,int command);
    bool thinking() const { return model.chat.asking && model.flow.panel==K_ANCHOR && !model.reduced; }
    double thoughtAt{};
    std::ofstream log;
    int smokeStage{}, failed{};
    Bench* bench{};  // set only by --bench, which also sets smoke
    static constexpr UINT_PTR heartbeat=501;
    void create();
    void dispose();
    void trayIcon();
    void reserve(bool enable,int height);
    void geometry();
    void recompute(bool nextFrame=false);
    void draw(NativeWindow& window,const RECT* part=nullptr);
    void touch(int id);
    void frame();
    void startGrowth(const Scene& before,bool instant);
    void show(bool visible);
    void applyTaskbar();
    void loadBackdrop();
    void micaFor(const NativeWindow& window);
    int barHeight() const { return px(model.prefs[K_HEIGHT]+18,scale); }
    bool animated() const { return !model.reduced && (!smoke || bench); }
    RECT growArea{}, screen{}, micaScreen{};
    double growAt{}, fadeAt{}, slideAt{};
    float slideFrom{1.f};
    bool barShown{}, micaDark{}, micaKnown{};
    int flyTop{};
    bool moving() const { return model.phase<1.f || growAt || fadeAt || slideAt; }
    bool dwelling() const;
    void point(DWORD now);
    void pulse();
    void applyDrag();
    void layoutFlyout(bool activate);
    void positionEdit();
    void openSettings();
    void layoutSettings();
    void save();
    void syncPanel(bool activate);
    void dispatch(int id,int count=0);
    void external(int action,const Target* target);
    void choose(int id,int dir=1);
    void slide(NativeWindow& window,int id,int x);
    void context(NativeWindow& window,int id,POINT screen);
    void onSearch();
    void caretMoved();
    void placeCaret(int x,bool extend);
    void addStation();
    void playStation(size_t index);
    void removeStation(size_t index);
    wstring playing;  // the link 12Bar was last asked to play
    void streamNews();
    void applyTray();
    void updateNews();
    void restartToUpdate();
    bool updating{};  // replace the program once the bar has closed
    void trayChanged();
    int railIcons() const;
    void placeIcons();
    void dragIcon(NativeWindow& window,POINT at);
    void dropIcon();
    void useIcon(unsigned token,TrayClick click,POINT at);
    unsigned grabbed{}, lastIcon{};  // tray icon tokens
    DWORD lastIconAt{}, caretAt{};
    POINT grabbedAt{};
    bool carrying{}, openedForDrag{};
    int caretStart{}, iconClicks{};
    void refresh();
    void windowsListed(vector<Target> apps);
    void tick();
    void motion(NativeWindow& window,POINT p);
    void leave(NativeWindow& window);
    void hint(int id);
    void notice(const wstring& text);
    void hoverChanged(NativeWindow& window,int id);
    void select(NativeWindow& window,int dir);
    bool keyboard(NativeWindow& window,WPARAM key);
    void smokeTest();
    HWND stray{};         // smoke's own misplaced popup
    DWORD smokeWait{};
    LRESULT message(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp);
};

LRESULT CALLBACK shellProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp);
LRESULT CALLBACK editProc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data);
void CALLBACK foregroundChanged(HWINEVENTHOOK,DWORD,HWND,LONG,LONG,DWORD,DWORD);
