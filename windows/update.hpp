#pragma once
#include "host.hpp"
#include "version.hpp"

// Updates come from the newest GitHub release of this repository. A worker
// downloads and tries it beside the running copy. Nothing is replaced until
// the bar closes to restart.
struct Asset { wstring url, sha256; uint64_t size{}; };
struct Release { std::array<int,3> version{}; Asset program, library; };
inline constexpr std::array<int,3> ownVersion{TB_MAJOR,TB_MINOR,TB_PATCH};

// How long nobody has touched the PC before an update restarts the bar.
#ifndef TB_AWAY_MS
#define TB_AWAY_MS 180000
#endif

std::optional<std::array<int,3>> parseVersion(const wstring& tag);
wstring versionText(const std::array<int,3>& v);
std::optional<Release> readRelease(const wstring& json);  // nothing unless complete and from this repository

struct UpdateNews { enum State { Current, Ready, Failed } state{}; wstring version; bool asked{}; };
void startUpdates(HWND window,bool automatic);  // answers with wmUpdate
void setUpdates(bool automatic);
void askForUpdate();                            // the answer has asked set
std::optional<UpdateNews> takeUpdate();
void stopUpdates();

// Puts files from one folder in place of another's, or leaves all as they were.
bool swapFiles(const fs::path& staged,const fs::path& home,const vector<std::pair<wstring,wstring>>& names);
int checkUpdates();                             // --update-check, downloads the newest release into this folder
bool installUpdate();                           // after the bar has closed
bool relaunch(bool updated);
