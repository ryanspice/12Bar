# 12Bar Blood

A floating top bar for Windows 11: Start, search, pinned and running apps, media, tray icons and quick settings in one place.

![12Bar on a dark desktop](assets/bar.png)

The layout, hit testing, menu state and search ranking are written in [Blood](https://github.com/anomalyco/blood). A small C++ layer handles drawing and Windows. It is based on the idea and artwork of [12Bar by Futur3Sn0w](https://github.com/Futur3Sn0w/12Bar), rebuilt as a native app.

## Install

1. Download `12Bar-Blood-v….zip` from the [latest release](https://github.com/ryanspice/12Bar/releases/latest).
2. Extract it to a folder you can write to, such as `%LOCALAPPDATA%\Programs\12Bar Blood`.
3. Run `12Bar-Blood.exe`. The program is not code-signed, so Windows may ask you to confirm the first time.

Right-click the bar for settings, updates and Quit. **Start with Windows** and **Hide Windows taskbar** are under Settings > Desktop. So is **Move open pins to the right**: a pinned app that is open leaves the pins and joins the open apps. The app in front is first, the others follow with the last used one nearest, and a pin returns when its app closes.

## Panels

- **Center icon**: ask about the app in front, or launch something. See below.
- **Sound**: the PC's volume and one slider for every app that can make a sound. Click an app's icon to mute it.
- **Media**: plays the links you save. See below.
- **Network**: Ethernet adapters and Wi-Fi networks. Saved and open networks connect from the list. For a new network with a password, Windows' own window opens.
- **Tray icons**: a small window that a program opens from its tray icon is moved under that icon, below the bar.

### The center panel

**Instant** uses the [Codex CLI](https://github.com/openai/codex) you already have installed and signed in, and its usage counts toward that account. 12Bar runs it with its tools, plugins and MCP servers turned off. An answer can suggest up to three steps, such as snapping the window or opening an app. A step runs only when you click it.

Each question takes a screenshot along, made when you press Send. It shows the whole screen the window is on, without the center panel, so anything visible there goes to Instant or Dot. The line under the window's name says what else is sent: the app's name, the window title and any selected text. The eye button turns all of that off, and it stays off until you turn it on again. 12Bar does not read selected text from password fields, but a screenshot shows whatever is on the screen. Close or cover anything private first. The conversation and the last screenshot stay in memory until you clear them or close 12Bar. For Dot, the screenshot is also a file in the settings folder until the reply arrives.

**Dot** and **Together** need a caller script and stay off without one. To set it, quit 12Bar and add a line `D C:\path\to\run_dot.py` to `shell-v1.txt` in the settings folder. 12Bar runs `<script folder>\.venv\Scripts\python.exe run_dot.py --cortana-id <uuid>`, writes the message to its input and expects `{"id", "state": "reply", "reply"}` back. With a screenshot it adds `--image <path to a JPEG>`. A message is sent once and never repeated.

If the script also accepts `--cortana-session`, 12Bar uses that instead and Dot answers sooner, because its room is already open. The room opens when you open the panel with Dot or Together selected, or when you pick one of them, and nothing is sent until you press Send. It closes after three minutes without a question. While it is open, Dot's room cannot be opened elsewhere. The session reads and writes one JSON object per line: 12Bar sends `{"id", "text", "image"}` or `{"stop": id}`, and the script reports the states `opening`, `ready`, `taken`, `sent`, `reply`, `failed` and `closed`.

**Together** sends your question to both with one press of Send: Instant drafts, Dot checks the draft, and Instant writes the final answer. If Dot cannot answer, the draft stays.

### Background sound

Click a saved link and 12Bar plays its sound itself, with no browser and no video. YouTube videos, live streams and most internet radio work. The media rail, keyboard media keys and the volume mixer control it like any other player. Right-click a link to open it in the browser instead. A playlist link plays its first item.

This needs [yt-dlp](https://github.com/yt-dlp/yt-dlp): `winget install yt-dlp.yt-dlp`. When YouTube changes something and links stop working, updating yt-dlp usually fixes it.

**Sign in to YouTube**, at the bottom of the media panel, is optional. It opens Google's own page, and 12Bar never sees your password. It keeps YouTube's cookies, encrypted for your Windows account, and uses them only for links that YouTube refuses without an account, such as private or age-restricted ones. yt-dlp warns that YouTube can restrict accounts used this way. While it looks such a link up, the cookies are briefly in a plain file in the settings folder. Signing out deletes them from this PC.

## Updates

12Bar asks GitHub for the newest release shortly after it starts and every six hours. It downloads a new version, checks it against the SHA-256 that GitHub lists, and starts it once out of sight to make sure it runs. It then restarts into the new version when you have been away for three minutes. To do it sooner, right-click the bar and choose **Restart to update**.

You can turn this off with **Settings > Desktop > Automatic updates** and still use **Check for updates** in the menu. The previous version comes back if the files cannot be replaced.

## What it contacts

- GitHub, for updates.
- OpenAI, through your Codex CLI, when you send a question from the center panel, with a screenshot unless the eye button is off. Opening the panel also starts Codex, which signs in and lists its models.
- YouTube, for the title of a YouTube link you add to the media list.
- The site behind a saved link, through yt-dlp, when you play it.
- Google, when you open the YouTube sign-in page.

Settings stay in `%LOCALAPPDATA%\12Bar Blood`.

## Build

You need PowerShell 7.4, the Visual Studio 2022 C++ Build Tools, LLVM, Blood 0.0.25 and the Microsoft.Web.WebView2 NuGet package (`-WebView` is its `build\native` folder). The defaults in `build.ps1` are the author's folders, so pass your own:

```powershell
.\build.ps1 -Work C:\build\12bar -Kit C:\tools\blood-0.0.25 -LLVM C:\tools\llvm\bin
```

It runs the Blood tests, compiles everything and checks the result offscreen. `12Bar-Blood.exe --smoke` then runs a short test on the real desktop.

## Release

Raise the version in `windows/version.hpp`, commit, then run `.\release.ps1`. It builds, tags `vX.Y.Z`, pushes and publishes the files that installed copies update from.

Third-party notices are in [THIRD-PARTY.txt](THIRD-PARTY.txt).
