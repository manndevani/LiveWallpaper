<p align="center"><img src="docs/images/logo.png" alt="livewall icon" width="96"></p>

<h1 align="center">livewall</h1>

<p align="center">
  <b>Free, open-source live wallpaper for Windows 10, 11 and Linux.</b><br>
  Animated, video, GIF, web page and Wallpaper Engine wallpapers behind your desktop icons.<br>The built-in animated ones use about <b>3 MB</b> of memory.
</p>

<p align="center">
  <a href="https://github.com/manndevani/LiveWallpaper/releases/latest"><img alt="Download" src="https://img.shields.io/github/v/release/manndevani/LiveWallpaper?label=download&style=for-the-badge"></a>
  <img alt="Size" src="https://img.shields.io/badge/size-590%20KB-2a78d6?style=for-the-badge">
  <img alt="Windows 10 and 11" src="https://img.shields.io/badge/Windows-10%20%7C%2011-2a78d6?style=for-the-badge">
  <img alt="Linux" src="https://img.shields.io/badge/Linux-Wayland%20%7C%20X11-2a78d6?style=for-the-badge">
  <a href="LICENSE"><img alt="MIT license" src="https://img.shields.io/badge/license-MIT-2a78d6?style=for-the-badge"></a>
</p>

<p align="center"><img src="docs/images/preview.gif" alt="livewall's five built-in live wallpapers playing: Aurora, Dunes, Night Sky, Ripples and Glow Grid" width="820"><br><sub>The five built-in wallpapers, shown at 2× speed.</sub></p>

## At a glance

| | |
|---|---|
| 🪶 **590 KB** | One small file. No admin rights, no account. On first run it copies itself to `%LOCALAPPDATA%\Programs\livewall`. |
| 🧠 **3 MB** | Memory while a built-in animated wallpaper plays. Videos use 12–25 MB, web pages about 95 MB, Wallpaper Engine scenes 100–380 MB. Graphics memory comes on top: about 60 MB for a built-in, 150–300 MB for a video, 250–560 MB for a scene (charts below). |
| 💤 **0% GPU** | When a window or game covers the desktop, it stops completely. |
| 🎨 **Wallpaper Engine scenes** | Plays scenes from the Steam Workshop, on Windows, if Wallpaper Engine is installed on the same PC. Of 62 we tested, 48 look the same as in Wallpaper Engine (or as close as Wallpaper Engine is to itself); 14 still differ ([list](#from-wallpaper-engine-and-lively)). |
| 🆓 **Free forever** | MIT licence. No ads, no tracking. It asks GitHub once a day for new versions; you can turn that off. |

<p align="center"><img src="docs/images/memory.svg" alt="Memory while a wallpaper plays: still picture 0.5 MB, built-in shader 3 MB, small GIF 3 MB, 1080p video 12 MB, 4K video 25 MB, web page 95 MB, Wallpaper Engine scene 100 to 380 MB" width="760"></p>

<p align="center"><img src="docs/images/graphics.svg" alt="Graphics memory while a wallpaper plays: built-in shader 61 MB, small GIF 62 MB, 1080p video 146 MB, 4K video 302 MB, web page 83 MB, Wallpaper Engine scene 250 to 560 MB" width="760"></p>

## Get started

1. Download the zip from **[Releases](https://github.com/manndevani/LiveWallpaper/releases/latest)** (Linux: see the [Linux guide](docs/LINUX.md)).
2. Unzip it and run `livewall.exe`.
3. Click a wallpaper. That's it: from now on it starts with Windows, quietly, with a small icon next to the clock. You can turn **Start with Windows** off in Settings.

> Windows may say "Windows protected your PC", because the app isn't code-signed yet. Click **More info → Run anyway**.

## Wallpapers

Five animated wallpapers come built in, and they loop with no visible jump. *Ripples* and *Glow Grid* react to your mouse.

<table>
  <tr>
    <td><img src="docs/images/aurora.jpg" alt="Aurora animated wallpaper" width="400"><br><b>Aurora</b></td>
    <td><img src="docs/images/dunes.jpg" alt="Dunes animated wallpaper" width="400"><br><b>Dunes</b></td>
  </tr>
  <tr>
    <td><img src="docs/images/nightsky.jpg" alt="Night Sky animated wallpaper" width="400"><br><b>Night Sky</b></td>
    <td><img src="docs/images/ripples.jpg" alt="Ripples interactive wallpaper" width="400"><br><b>Ripples</b> (interactive)</td>
  </tr>
  <tr>
    <td><img src="docs/images/glowgrid.jpg" alt="Glow Grid interactive wallpaper" width="400"><br><b>Glow Grid</b> (interactive)</td>
    <td><b>Add your own</b> by dragging it onto the Settings window:<br>🎬 Videos: mp4, mov, mkv, webm, wmv, avi<br>🖼️ GIFs and pictures: gif, png, jpg, webp…<br>✨ Shaders you write in HLSL (<a href="docs/CUSTOM_SHADERS.md">guide</a>)<br>🌐 Web pages: html</td>
  </tr>
</table>

### From Wallpaper Engine and Lively

Drag a wallpaper's folder or `.zip` onto Settings, or drop Steam's whole Workshop folder to bring in all of them at once (*Add wallpaper* has a shortcut to it). Videos, GIFs, pictures, web pages and **scenes** all work, with their own settings (colors, speed and so on) under *Customize*.

Scenes are drawn by livewall's own scene player. It needs Wallpaper Engine installed on the same PC, because scenes are built from files that come with it; livewall only reads them. livewall is not made by, or connected with, Wallpaper Engine, Lively, Valve or Steam.

**How we check scenes.** A test tool opens each scene in Wallpaper Engine and in livewall at the same moment, and measures how different the two pictures are. Moving particles are random in Wallpaper Engine too, so each scene is also compared with a second Wallpaper Engine run of itself, and livewall should be no further off than that.

| Result | Scenes |
|---|---|
| ✅ The same as Wallpaper Engine | 43 |
| ✅ As close as Wallpaper Engine is to itself | 5 |
| ⚠️ Still different | 14 |

<details><summary>The scenes that are still different, and why</summary>

Difference: the average difference per colour channel, 0 to 255, measured at 1296×759 (December 2026). Wallpaper Engine: how much two runs of Wallpaper Engine itself differ.

| Scene | Difference | Wallpaper Engine | Why |
|---|---|---|---|
| [麻匪 音频识别 Media Player](https://steamcommunity.com/sharedfiles/filedetails/?id=2938612768) | 60.1 | 0.2 | Its colours follow the music; Wallpaper Engine still saw a song that had stopped |
| [Angel - Lady Demon (4K)](https://steamcommunity.com/sharedfiles/filedetails/?id=3402234131) | 10.7 | 9.2 | Moves at random: Wallpaper Engine's own two runs differ nearly as much |
| [rain](https://steamcommunity.com/sharedfiles/filedetails/?id=1444077782) | 8.1 | 7.2 | Moves at random: Wallpaper Engine's own two runs differ nearly as much |
| [Winter Сomfy](https://steamcommunity.com/sharedfiles/filedetails/?id=2282120494) | 8.1 | 6.8 | Moves at random: Wallpaper Engine's own two runs differ nearly as much |
| [Persona 3 Reload [4K + Day/Night cycle]](https://steamcommunity.com/sharedfiles/filedetails/?id=3151551777) | 7.3 | 6.7 | Shows what is playing; Wallpaper Engine still showed a song that had stopped, and its birds fly at random |
| [Pixels](https://steamcommunity.com/sharedfiles/filedetails/?id=3122339805) | 5.5 | 2.3 | Shows what is playing; Wallpaper Engine still showed a song that had stopped |
| [银河大帝——安和昴（常驻眨眼动画） Galactic Emperor - An and Sub…](https://steamcommunity.com/sharedfiles/filedetails/?id=3554354268) | 4.8 | 3.4 | Not known yet |
| [熠烛 御剑驭龙-红鸾樱落 Red Warbler-Sakura falls](https://steamcommunity.com/sharedfiles/filedetails/?id=3233141951) | 3.4 | 2.8 | Not known yet |
| [Shin Godzilla [Audio Responsive + Puppet Warp]](https://steamcommunity.com/sharedfiles/filedetails/?id=3094637759) | 3.4 | 1.9 | Flickers with the music; Wallpaper Engine still saw a song that had stopped |
| [Momo Ayase nb](https://steamcommunity.com/sharedfiles/filedetails/?id=3358993827) | 3.3 | 1.0 | Shows what is playing; Wallpaper Engine still showed a song that had stopped |
| [Happy 10k Chips TRiGGERPHiSH](https://steamcommunity.com/sharedfiles/filedetails/?id=3491889918) | 3.2 | 2.5 | Not known yet |
| [Genshin Impact / Raiden Shogun [4K]](https://steamcommunity.com/sharedfiles/filedetails/?id=2975469561) | 2.8 | 2.6 | Lightning strikes at random places; the result changes from run to run |
| [麻匪 金克丝 jinx 音频识别 Media Player](https://steamcommunity.com/sharedfiles/filedetails/?id=3078285611) | 2.6 | 1.8 | Shows what is playing; Wallpaper Engine still showed a song that had stopped |
| [Gaze](https://steamcommunity.com/sharedfiles/filedetails/?id=1195626192) | 2.5 | 1.2 | Not known yet |

</details>

**There are more than a million Workshop wallpapers, and we have tested a few dozen.** If one looks different from Wallpaper Engine, please tell us: choose the scene in Settings, open *Scene options* and click **Report it** next to *Looks different?*. It opens a GitHub issue already filled in with what we need (the scene, your livewall and Windows versions, your graphics card, and what livewall's player noticed). You add a sentence and, ideally, a screenshot from each app. Nothing is sent until you press Submit.

Wallpaper Engine's *application* wallpapers are programs, so livewall doesn't run them and tells you so.

## Settings

<p align="center"><img src="docs/images/settings.png" alt="livewall settings window" width="640"></p>

Click a wallpaper to apply it. Adjust speed, brightness, frame rate and fit, give each monitor its own wallpaper, or let **Change wallpaper** move on by itself (every few minutes up to once a day, in order or shuffled). The bottom of the window shows how much memory the wallpaper uses right now.

<details>
<summary><b>Keyboard, screen readers, high contrast</b></summary>

- **Keyboard:** *Tab* moves between parts of the window, arrow keys move between wallpapers and change sliders, *Enter* applies, *Delete* removes one of your own wallpapers, *Ctrl+Z* undoes a removal, *Esc* goes back.
- **Screen readers:** Narrator and others can read and use every control, and hear about changes as they happen.
- **High contrast and larger text:** Settings follows Windows' contrast themes and text size.

</details>

## Smart pausing

livewall stops drawing whenever nobody can see it: a window or game covers the screen, you're using an app you listed under **Pause for apps**, the PC is locked, or (if you want) the laptop is on battery. Paused, it gives its memory back to Windows.

## Lock screen

livewall can also play a wallpaper when your PC sits idle, and it can differ from your desktop one. Open Settings → **Lock screen**, pick a wallpaper and turn on **Show when idle**. Press **Ctrl+Alt+L** to lock with your wallpaper playing. livewall never asks for or sees your password: Windows' own sign-in screen does that.

<details>
<summary><b>More about the lock screen</b></summary>

- It runs as a Windows screen saver. With **Ask for password** on (the default), Windows locks the PC when it ends.
- **Same picture on lock screen** makes the sign-in screen show a still of the same wallpaper.
- For its first 5 seconds, Windows lets anyone back in from a screen saver without a PIN. **Ask for PIN right away** turns that off (Windows asks for admin rights), and livewall puts Windows' setting back when you turn it off again.
- To go straight to the PIN box without the clock screen (Windows Pro): `gpedit.msc` → Computer Configuration → Administrative Templates → Control Panel → Personalization → **Do not display the lock screen**.

</details>

## Questions

**Does it slow down games?** Not while the game fills the screen: livewall pauses and uses no graphics power. A game in a window that leaves part of the desktop showing shares the graphics card with the wallpaper.

**Does it work on my graphics card?** Yes, on AMD, Intel and NVIDIA cards from about 2008 onward. It has been tested on Intel + NVIDIA so far; reports from AMD users are welcome.

**Is there sound?** No. Every wallpaper is muted. Some scenes can move with the music playing on your PC, but only if you turn on **React to sound on this PC** in *Scene options*; the sound never leaves your PC.

**Is it safe?** livewall never runs a program that comes with a wallpaper. Videos are opened in a locked-down helper. Web pages and scenes run inside Microsoft Edge's browser sandbox, offline unless you allow a web page to go online. See [how livewall keeps your PC safe and light](docs/SAFETY.md).

**Something's wrong?** If livewall ever stops unexpectedly, it restarts the wallpaper and Settings offers **Report it**. For anything else, [open an issue](https://github.com/manndevani/LiveWallpaper/issues/new).

## Privacy

livewall collects no data. It goes online for two things only: once a day it asks GitHub for the newest version number (you can turn this off), and the **Community** tab downloads the gallery list and the wallpapers you pick. Web pages go online only if you allow it. Scenes can read the sound and the song title playing on your PC, only if you turn that on, and nothing of it leaves your PC. Crash and scene reports stay on your PC until you choose **Report it** and press Submit on GitHub yourself; they contain no file or folder names.

## Platforms

| Platform | Status |
|---|---|
| Windows 10 / 11 | ✅ Available |
| Linux (Sway, Hyprland, KDE Plasma 6, X11) | ✅ Available, from the command line, without web pages or Wallpaper Engine scenes ([guide](docs/LINUX.md)) |
| macOS, Android | 🛠️ Planned |

What's next: see the **[Roadmap](https://github.com/manndevani/LiveWallpaper/wiki/Roadmap)**.

## Community wallpapers

The **Community** tab shows free wallpapers shared by other people in the [livewall gallery](https://github.com/manndevani/livewall-gallery). Each one is checked for viruses and approved by a person, and livewall checks every download's signature before using it. [Share your own](https://github.com/manndevani/livewall-gallery/blob/main/SHARING.md).

## Support livewall

livewall is free and always will be. If you like it: ❤️ [Sponsor on GitHub](https://github.com/sponsors/manndevani) · ☕ [Buy me a coffee](https://buymeacoffee.com/manndevani) · ⭐ star this repo. Bug reports, wallpapers and testing on other PCs are welcome too: see [CONTRIBUTING.md](CONTRIBUTING.md).

---

<details>
<summary><b>Uninstall, and what livewall changes on your PC</b></summary>

- livewall lives in `%LOCALAPPDATA%\Programs\livewall`, with a Start menu entry and an entry in **Settings → Apps → Installed apps**. **Start with Windows** (on by default) adds a scheduled task named `livewall`.
- Settings are in `%APPDATA%\livewall`, and Community wallpapers in its `gallery` folder.
- A **still picture** becomes your normal Windows wallpaper. With **Start with Windows** on, a still of your live wallpaper is set too, so your desktop looks right while Windows starts. Your own wallpaper is saved first and put back when you choose **Exit** or **Stop**.
- Only if you turn them on: **Show when idle** sets livewall as your screen saver, and **Same picture on lock screen** changes your lock screen picture.

Nothing else: no services, no drivers.

**To uninstall:** **Settings → Apps → Installed apps** → **livewall** → **Uninstall**. It puts your own wallpaper back and removes everything except your settings in `%APPDATA%\livewall` (delete that folder too if you like). If it still starts at sign-in: `schtasks /Delete /TN livewall /F`.

</details>

<details>
<summary><b>Build from source</b></summary>

You need Visual Studio 2022 (or the Build Tools) with **Desktop development with C++**. Run `build.bat`; the output is `build\livewall.exe`. Written in plain C on Direct3D 11, with no C runtime. See [ARCHITECTURE.md](docs/ARCHITECTURE.md), [FINDINGS.md](docs/FINDINGS.md) and [STATUS.md](docs/STATUS.md).

| Command | Effect |
|---|---|
| `livewall.exe` | Start the wallpaper (or open Settings if it's running) |
| `livewall.exe -startup` | Start with no window (used when Windows starts) |
| `livewall.exe -settings` | Open Settings |
| `livewall.exe -quit` | Stop the wallpaper |
| `livewall.exe -snapshot <id or file> <out.png> [seconds]` | Render one frame to a PNG |
| `livewall.exe /s` | Show the lock screen wallpaper full screen |

The README's charts are drawn from [tools/readme/data.json](tools/readme/data.json) by `node tools/readme/charts.js`.

</details>

## Code signing policy

Release builds are made by [GitHub Actions](.github/workflows/build.yml) from the source code in this repository, so anyone can check what went into them. Releases are not code-signed yet; signing is planned. Committers, reviewers and approvers: [Mann Devani](https://github.com/manndevani).

## License

livewall is an independent project. Wallpaper Engine, Lively Wallpaper and Steam are the names of their owners' products; livewall is not made by them or connected with them.

MIT: free for everyone to use, change and share. See [LICENSE](LICENSE). livewall includes Microsoft's `WebView2.h` header under its own BSD-style licence: see [third_party/webview2/LICENSE.txt](third_party/webview2/LICENSE.txt). Its scenes draw text with FreeType 2.15.0, built into `src/scene/freetype.wasm` by `tools/freetype`. Portions of this software are copyright © 2026 The FreeType Project (https://freetype.org). All rights reserved. FreeType is used under the FreeType License: see [third_party/freetype/FTL.TXT](third_party/freetype/FTL.TXT).

<sub>Keywords: live wallpaper for Windows 11, animated wallpaper for Windows 10, video wallpaper, GIF wallpaper, Wallpaper Engine scenes, desktop customization, lightweight live wallpaper, free open-source wallpaper app, shader wallpaper, interactive wallpaper, live wallpaper for Linux, Wayland wallpaper.</sub>
