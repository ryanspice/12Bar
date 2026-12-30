#pragma once
#include "host.hpp"

// Windows has no call that lists other programs' tray icons. Programs send them
// to whichever window is called Shell_TrayWnd, so 12Bar keeps one in front of
// the taskbar's. Every message is passed on, which leaves the taskbar's own
// tray complete for when 12Bar closes.
bool startTray(HWND window,const wchar_t* name=L"Shell_TrayWnd");
void stopTray();
bool trayRunning();
bool readTray(Model& model);  // true when icons came, went or moved
// Screen rectangles answer programs that ask where their icon is.
void placeTray(const vector<std::pair<unsigned,RECT>>& places,const RECT& arrow);

enum class TrayClick { Select, Twice, Menu, Middle, Hover };
bool clickTray(const TrayIcon& icon,TrayClick click,POINT at);

// Windows answers taskbar questions through memory that cannot be passed on for
// a call from this same process. Hold one of these to reach the taskbar directly.
struct TaskbarCall { TaskbarCall(); ~TaskbarCall(); TaskbarCall(const TaskbarCall&)=delete; TaskbarCall& operator=(const TaskbarCall&)=delete; };
int checkTray();  // --tray-check, a few seconds with the real icons and no bar
HWND realTaskbar();  // the taskbar itself, never 12Bar's own window
inline constexpr WPARAM trayAnnounce=0x12BA;  // marks 12Bar's own request for icons
