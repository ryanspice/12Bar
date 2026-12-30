#pragma once
#include "host.hpp"

// Plays a saved link's sound inside 12Bar. yt-dlp finds the audio and Windows'
// own player plays it, so there is no browser, no window and no video.
struct StreamNews {
    enum State { Idle, Finding, Playing, Failed } state{};
    wstring text;  // what went wrong
};
void playStream(HWND window,const wstring& link,const wstring& title);  // answers with wmStream
void toggleStream();
void stopStream();
void closeStream();
std::optional<StreamNews> takeStream();
bool streamSounding();
bool ownSession(const wstring& app);  // whether Windows' media session is 12Bar's
int checkStream(const wstring& link);  // --stream-check, a few muted seconds

// A YouTube account, used only for links that YouTube refuses without one.
void openSignIn(HWND window);  // answers with wmStream
bool signedIn();
void signOut();
void closeSignIn();
int checkSignIn();  // --sign-in-check, shows the page for 15 seconds
unsigned accountVersion();
std::string accountCookies();  // in the text format yt-dlp reads
void refreshCookies(const std::string& text,unsigned version);

// Pieces of a live stream.
struct SoundList {
    long long first{};
    double target{2};
    bool ended{}, sealed{};  // sealed: encrypted, or not plain segments
    vector<wstring> parts;
};
SoundList readSoundList(const wstring& text,const wstring& base);
struct SoundFormat { unsigned rate{}, channels{}; };
SoundFormat splitSound(const BYTE* data,size_t size,vector<vector<BYTE>>& frames);  // rate 0 when it is not AAC
