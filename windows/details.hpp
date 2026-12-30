#pragma once
#include "host.hpp"

// What the Sound and Network panels list. One worker reads it, and only while
// one of them is open.
void watchDetails(HWND window,int panel);  // K_SOUND, K_NETWORK, or 0 to rest. Answers with wmDetails.
bool takeDetails(Model& model);            // true when something shown has changed
void setAppVolume(const wstring& key,int level,bool muted);
enum class Joined { Working, NeedsWindows, Failed };
Joined joinWifi(const WifiNet& net);       // NeedsWindows: a new network that wants a password
void leaveWifi(const WifiNet& net);
void stopDetails();

Link currentLink(bool online);  // for the rail, a few system calls
wstring linkGlyph(const Link& link);
