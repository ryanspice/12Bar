# 12Bar Blood

A floating top bar for Windows 11: Start, search, pinned and running apps, media, tray icons and quick settings in one place.

![12Bar on a dark desktop](assets/bar.png)

The layout, hit testing, menu state and search ranking are written in [Blood](https://github.com/anomalyco/blood). A small C++ layer handles drawing and Windows. It is based on the idea and artwork of [12Bar by Futur3Sn0w](https://github.com/Futur3Sn0w/12Bar), rebuilt as a native app.

## Install

1. Download `12Bar-Blood-v….zip` from the [latest release](https://github.com/ryanspice/12Bar/releases/latest).
2. Extract it to a folder you can write to, such as `%LOCALAPPDATA%\Programs\12Bar Blood`.
3. Run `12Bar-Blood.exe`. The program is not code-signed, so Windows may ask you to confirm the first time.

Right-click the bar for settings, updates and Quit. **Start with Windows** and **Hide Windows taskbar** are under Settings > Desktop.

## Updates

12Bar asks GitHub for the newest release shortly after it starts and every six hours. It downloads a new version, checks it against the SHA-256 that GitHub lists, and starts it once out of sight to make sure it runs. It then restarts into the new version when you have been away for three minutes. To do it sooner, right-click the bar and choose **Restart to update**.

You can turn this off with **Settings > Desktop > Automatic updates** and still use **Check for updates** in the menu. The previous version comes back if the files cannot be replaced.

## What it contacts

- GitHub, for updates.
- YouTube, for the title of a YouTube link you add to the media list.

Settings stay in `%LOCALAPPDATA%\12Bar Blood`.

## Build

You need PowerShell 7.4, the Visual Studio 2022 C++ Build Tools, LLVM and Blood 0.0.25. The defaults in `build.ps1` are the author's folders, so pass your own:

```powershell
.\build.ps1 -Work C:\build\12bar -Kit C:\tools\blood-0.0.25 -LLVM C:\tools\llvm\bin
```

It runs the Blood tests, compiles everything and checks the result offscreen. `12Bar-Blood.exe --smoke` then runs a short test on the real desktop.

## Release

Raise the version in `windows/version.hpp`, commit, then run `.\release.ps1`. It builds, tags `vX.Y.Z`, pushes and publishes the files that installed copies update from.

Third-party notices are in [THIRD-PARTY.txt](THIRD-PARTY.txt).
