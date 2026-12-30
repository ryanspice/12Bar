#include "features.hpp"
#include "tray.hpp"

static constexpr wchar_t runKey[]=L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
static constexpr wchar_t approvedKey[]=L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
static constexpr wchar_t ownKey[]=L"Software\\12Bar Blood";
static constexpr wchar_t savedState[]=L"TaskbarState";

static wstring ownPath() {
    wchar_t path[2048]{};
    const DWORD count=GetModuleFileNameW(nullptr,path,2048);
    return count && count<2048?path:L"";
}

bool startsWithWindows() {
    wchar_t command[2200]{};
    DWORD size=sizeof(command);
    if (RegGetValueW(HKEY_CURRENT_USER,runKey,appTitle,RRF_RT_REG_SZ,nullptr,command,&size)!=ERROR_SUCCESS) return false;
    // Task Manager and Settings keep their own switch. An odd first byte is off.
    BYTE state[32]{};
    size=sizeof(state);
    return RegGetValueW(HKEY_CURRENT_USER,approvedKey,appTitle,RRF_RT_REG_BINARY,nullptr,state,&size)!=ERROR_SUCCESS || !(state[0]&1);
}

bool setStartsWithWindows(bool enabled) {
    if (!enabled) {
        const auto result=RegDeleteKeyValueW(HKEY_CURRENT_USER,runKey,appTitle);
        return result==ERROR_SUCCESS || result==ERROR_FILE_NOT_FOUND;
    }
    const auto path=ownPath();
    if (path.empty()) return false;
    const auto command=L"\""+path+L"\" --startup";
    RegDeleteKeyValueW(HKEY_CURRENT_USER,approvedKey,appTitle);
    return RegSetKeyValueW(HKEY_CURRENT_USER,runKey,appTitle,REG_SZ,command.c_str(),
        static_cast<DWORD>((command.size()+1)*sizeof(wchar_t)))==ERROR_SUCCESS;
}

static vector<HWND> taskbars() {
    vector<HWND> list;
    for (auto name:{L"Shell_TrayWnd",L"Shell_SecondaryTrayWnd"})
        for (HWND w=nullptr;(w=FindWindowExW(nullptr,w,name,nullptr))!=nullptr;) {
            DWORD pid=0;
            GetWindowThreadProcessId(w,&pid);
            if (pid!=GetCurrentProcessId()) list.push_back(w);
        }
    return list;
}
static void setState(DWORD state) {
    APPBARDATA data{sizeof(data)};
    data.hWnd=realTaskbar();
    data.lParam=static_cast<LPARAM>(state);
    SHAppBarMessage(ABM_SETSTATE,&data);
}
static bool saved(DWORD& state) {
    DWORD size=sizeof(state);
    return RegGetValueW(HKEY_CURRENT_USER,ownKey,savedState,RRF_RT_REG_DWORD,nullptr,&state,&size)==ERROR_SUCCESS;
}

// A hidden taskbar must never outlive 12Bar, even if it is ended from Task
// Manager. A second copy of this program waits for that and restores it.
static void startGuard() {
    static bool started=false;
    if (started) return;
    auto command=L"\""+ownPath()+L"\" --guard "+std::to_wstring(GetCurrentProcessId());
    STARTUPINFOW info{sizeof(info)};
    PROCESS_INFORMATION process{};
    if (CreateProcessW(nullptr,command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&info,&process)) {
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        started=true;
    }
}

bool hideTaskbar() {
    const auto bars=taskbars();
    if (bars.empty()) return false;
    DWORD state=0;
    if (!saved(state)) {
        // Remember the user's own choice once. A copy left by a crash wins.
        APPBARDATA data{sizeof(data)};
        state=static_cast<DWORD>(SHAppBarMessage(ABM_GETSTATE,&data));
        if (RegSetKeyValueW(HKEY_CURRENT_USER,ownKey,savedState,REG_DWORD,&state,sizeof(state))!=ERROR_SUCCESS) return false;
    }
    startGuard();
    // Auto-hide returns the reserved strip. Hiding removes the reveal edge.
    APPBARDATA data{sizeof(data)};
    if (!(SHAppBarMessage(ABM_GETSTATE,&data)&ABS_AUTOHIDE)) setState(state|ABS_AUTOHIDE);
    for (auto bar:bars) if (IsWindowVisible(bar)) ShowWindowAsync(bar,SW_HIDE);
    return true;
}
void restoreTaskbar() {
    DWORD state=0;
    if (!saved(state)) return;
    for (auto bar:taskbars()) ShowWindowAsync(bar,SW_SHOWNOACTIVATE);
    setState(state);
    RegDeleteKeyValueW(HKEY_CURRENT_USER,ownKey,savedState);
}

int guardTaskbar(const wchar_t* pid) {
    HANDLE owner=OpenProcess(SYNCHRONIZE,FALSE,static_cast<DWORD>(wcstoul(pid,nullptr,10)));
    if (owner) {
        SetProcessWorkingSetSize(GetCurrentProcess(),static_cast<SIZE_T>(-1),static_cast<SIZE_T>(-1));
        WaitForSingleObject(owner,INFINITE);
        CloseHandle(owner);
    }
    Sleep(500);
    // A restarted 12Bar has its own guard and still wants the taskbar hidden.
    if (HANDLE next=OpenMutexW(SYNCHRONIZE,FALSE,L"Local\\12Bar.Blood.0.1")) { CloseHandle(next); return 0; }
    restoreTaskbar();
    return 0;
}
