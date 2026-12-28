<p align="center"><img src="docs/images/logo.png" alt="livewall icon" width="96"></p>

<h1 align="center">livewall</h1>

<p align="center">
  <b>One small, free app for almost any live wallpaper.</b><br>
  Wallpaper Engine scenes, videos, GIFs, web pages and 3D models, on Windows 10, 11 and Linux.
</p>

<p align="center">
  <a href="https://github.com/manndevani/LiveWallpaper/releases/latest"><img alt="Download" src="https://img.shields.io/github/v/release/manndevani/LiveWallpaper?label=download&style=for-the-badge"></a>
  <img alt="Windows 10 and 11" src="https://img.shields.io/badge/Windows-10%20%7C%2011-2a78d6?style=for-the-badge">
  <img alt="Linux" src="https://img.shields.io/badge/Linux-Wayland%20%7C%20X11-2a78d6?style=for-the-badge">
  <a href="LICENSE"><img alt="MIT license" src="https://img.shields.io/badge/license-MIT-2a78d6?style=for-the-badge"></a>
</p>

<p align="center"><img src="docs/images/preview.gif" alt="five of livewall's built-in live wallpapers playing: Aurora, Dunes, Night Sky, Ripples and Glow Grid" width="820"><br><sub>Five of the seven built-in wallpapers, shown at 2× speed.</sub></p>

<p align="center"><img src="docs/images/glance.svg" alt="One 3.4 MB file, about 3 MB of memory for a built-in wallpaper, no graphics use when hidden, 60 frames a second unless you change it" width="820"></p>

## Why livewall?

- **Light.** On Windows it's one 3.4 MB file. A built-in wallpaper uses about 3 MB of memory, and livewall stops drawing behind a full-screen game.
- **Plays almost anything.** That includes your Steam Workshop scenes, without Wallpaper Engine installed. Of 62 we compared, 48 look right and 14 still differ ([see each one](docs/SCENE_RESULTS.md)).
- **Free and open.** No ads, no tracking, no account.

## Get started

| 1 | 2 | 3 |
|:---:|:---:|:---:|
| ⬇️ **[Download the zip](https://github.com/manndevani/LiveWallpaper/releases/latest)**<br>(on Linux: [guide](docs/LINUX.md)) | 📂 **Unzip, run**<br>`livewall.exe` | 🖱️ **Click a wallpaper**<br>Done. It starts with Windows |

> Windows may say "Windows protected your PC", because the app isn't code-signed yet. Click **More info → Run anyway**.

## Wallpapers

**Seven come built in.** *Ripples* and *Glow Grid* follow your mouse, *Halo* breathes with you.

<table>
  <tr>
    <td width="25%" align="center"><img src="docs/images/aurora.jpg" alt="Aurora animated wallpaper" width="200"><br><b>Aurora</b></td>
    <td width="25%" align="center"><img src="docs/images/dunes.jpg" alt="Dunes animated wallpaper" width="200"><br><b>Dunes</b></td>
    <td width="25%" align="center"><img src="docs/images/nightsky.jpg" alt="Night Sky animated wallpaper" width="200"><br><b>Night Sky</b></td>
    <td width="25%" align="center"><img src="docs/images/wave.jpg" alt="Wave animated wallpaper" width="200"><br><b>Wave</b></td>
  </tr>
  <tr>
    <td width="25%" align="center"><img src="docs/images/ripples.jpg" alt="Ripples interactive wallpaper" width="200"><br><b>Ripples 🖱️</b></td>
    <td width="25%" align="center"><img src="docs/images/glowgrid.jpg" alt="Glow Grid interactive wallpaper" width="200"><br><b>Glow Grid 🖱️</b></td>
    <td width="25%" align="center"><img src="docs/images/halo.jpg" alt="Halo breathing wallpaper: a ring of light" width="200"><br><b>Halo 🫁</b></td>
    <td width="25%" align="center"><b>+ yours</b><br>Drop a video, GIF, picture, web page or shader on Settings</td>
  </tr>
</table>

**Three more are in the download,** in the `examples` folder. Drag one onto Settings:

<table>
  <tr>
    <td width="33%"><img src="examples/ridgeline/preview.jpg" alt="Ridgeline: music drawn as a range of lines" width="265"><br><b>Ridgeline</b><br>Your music as a mountain range</td>
    <td width="33%"><img src="examples/lakeside/preview.jpg" alt="Lakeside: a lake at dusk with a cat on a jetty" width="265"><br><b>Lakeside</b><br>Dawn to night with your clock, and a cat that watches your mouse</td>
    <td width="33%"><img src="examples/columns/preview.jpg" alt="Columns: a field of 3D columns" width="265"><br><b>Columns</b><br>Rise under your mouse, move with music</td>
  </tr>
</table>

**Even more:** the **Community** tab in Settings has free wallpapers, each checked by a person. [Share yours](https://github.com/manndevani/livewall-gallery/blob/main/SHARING.md) or [request one](https://github.com/manndevani/livewall-gallery/issues/new?template=request.yml).

## What it plays

| | |
|---|---|
| 🎮 **Wallpaper Engine** | scenes, videos and web pages from the Steam Workshop |
| 🎬 **Videos** | mp4, mov, mkv, webm, wmv, avi |
| 🧊 **3D models** | glb, standing still, spinning or following your mouse; turn, move, resize and light them in Settings; in a studio or one of twelve scenes; also as dots, letters, pencil or pixels |
| 🖼️ **Pictures and GIFs** | gif, png, jpg, webp and more |
| 🌐 **Web pages** | html, and Lively wallpapers |
| ✨ **Your own shaders** | HLSL or GLSL, Shadertoy-style ([guide](docs/CUSTOM_SHADERS.md)) |

## Wallpaper Engine scenes

Your Steam Workshop scenes play in livewall's own player. **Wallpaper Engine doesn't need to be installed.** If it is, your subscribed wallpapers are already in Settings under **Steam**.

<p align="center"><img src="docs/images/scenes.svg" alt="Of 62 Steam scenes compared with Wallpaper Engine, 43 look the same, 5 are as close as Wallpaper Engine is to itself, and 14 are still different" width="760"></p>

<p align="center"><a href="docs/SCENE_RESULTS.md">Every result, scene by scene</a></p>

<details>
<summary><b>What plays, how to add scenes, heavy scenes</b></summary>

- **What plays:** pictures and effects, particles, puppet animation with moving arms and legs, 3D models, text and clocks, scene scripts, videos, the mouse, and each scene's own settings, shown in Settings under *From the author*. If you turn it on, also the scene's own sounds and music, movement to the music on your PC, and the name and cover of the song that is playing.
- **No Wallpaper Engine needed:** scenes are built partly from files that come with Wallpaper Engine. livewall has its own versions of all of them and never reads Wallpaper Engine's folder, so a scene plays the same with or without Wallpaper Engine. A few particle pictures and fonts are livewall's own, which makes a few scenes look a little different ([details](docs/BASE_FILES.md)).
- **How to add them:** if you have Wallpaper Engine on Steam, the wallpapers you subscribed to are already in Settings under **Steam**, and new ones show up there by themselves. You can also drag a wallpaper's folder, or its `.zip`, `.rar` or `.7z`, onto Settings, or drop Steam's whole Workshop folder to bring them all in. *Choose a folder…* on the Add tile does the same without dragging. Wallpaper Engine's videos, GIFs, pictures and web pages work too, and so do Lively wallpapers. Application wallpapers are programs, so livewall doesn't run them.
- **How it runs:** in a player of our own, locked away from your files and the internet. All 62 scenes play in it. If a scene is damaged and can't be shown, Aurora plays instead and the log says why.
- **Heavy scenes:** some need a strong graphics card. On a Windows PC with two, livewall moves a scene (or any other wallpaper it draws) that is too slow for the power-saving one to the faster one by itself. With only a slow card, such a scene can stutter.

</details>

## Smooth changes

<p align="center"><img src="docs/images/change.jpg" alt="Aurora fading into Dunes in five steps" width="820"></p>

The next video or scene gets ready while the old one keeps moving, then fades in. Pictures and web pages change without the fade.

## Settings

<p align="center"><img src="docs/images/settings.png" alt="livewall settings window" width="640"></p>

| | |
|---|---|
| 🖥️ **Every screen its own** | a different wallpaper on each monitor |
| 🔁 **Change wallpaper** | moves on by itself, every few minutes or at sign-in |
| 🔊 **Sound** | silent until you turn on **Play its sound** |
| 🕒 **Clock** | four styles, drag it where you like |
| 🔒 **Lock screen** | **Ctrl+Alt+L** locks with your wallpaper playing |
| 💤 **Pauses by itself** | behind games and windows, when locked, on battery if you want |
| ♿ **For everyone** | keyboard, screen readers, high contrast |

<details>
<summary><b>More about the lock screen</b></summary>

- It runs as a Windows screen saver. With **Ask for password** on (the default), Windows locks the PC when it ends.
- **Same picture on lock screen** makes the sign-in screen show a still of the same wallpaper.
- For its first 5 seconds, Windows lets anyone back in from a screen saver without a PIN. **Ask for PIN right away** turns that off (Windows asks for admin rights), and livewall puts Windows' setting back when you turn it off again.
- To go straight to the PIN box without the clock screen (Windows Pro): `gpedit.msc` → Computer Configuration → Administrative Templates → Control Panel → Personalization → **Do not display the lock screen**.

</details>

<details>
<summary><b>Keyboard, screen readers, high contrast</b></summary>

- **Keyboard:** *Tab* moves between parts of the window, arrow keys move between wallpapers and change sliders, *Enter* applies, *Delete* removes one of your own wallpapers, *Ctrl+Z* undoes a removal, *Esc* goes back.
- **Screen readers:** Narrator and others can read and use every control, and hear about changes as they happen.
- **High contrast and larger text:** Settings follows Windows' contrast themes and text size.

</details>

## How much memory it uses

<p align="center"><img src="docs/images/memory.svg" alt="Memory while a wallpaper plays: still picture 0.5 MB, built-in shader 3 MB, small GIF 3 MB, 1080p video 12 MB, 4K video 25 MB, web page 95 MB, Wallpaper Engine scene 3 to 33 MB once settled" width="760"></p>

<details>
<summary><b>Graphics memory</b></summary>

<p align="center"><img src="docs/images/graphics.svg" alt="Graphics memory while a wallpaper plays: built-in shader 61 MB, small GIF 62 MB, 1080p video 146 MB, 4K video 302 MB, web page 83 MB, Wallpaper Engine scene 150 to 975 MB" width="760"></p>

The scenes are 15 of the 62. How much one needs depends on the size of its pictures.

</details>

## Questions

| | |
|---|---|
| **Does it slow down games?** | No, it stops while a game fills the screen. |
| **My graphics card?** | AMD, Intel and NVIDIA from about 2008 on. Tested on Intel and NVIDIA so far. |
| **Is it safe?** | It never runs programs from a wallpaper, and opens files locked away from yours. |
| **What goes online?** | A daily check for a new version (you can turn it off) and the Community tab. |
| **Linux?** | Yes, as a beta: Sway, Hyprland, KDE Plasma 6 and X11 ([guide](docs/LINUX.md)). |
| **Something's wrong?** | [Tell us](https://github.com/manndevani/LiveWallpaper/issues/new). |
| **What's next?** | See the [roadmap](https://github.com/manndevani/LiveWallpaper/wiki/Roadmap). |

<details>
<summary><b>Longer answers: games, sound, safety, what goes online</b></summary>

**Does it slow down games?** Not while the game fills the screen: livewall pauses and uses no graphics power. A game in a window that leaves part of the desktop showing shares the graphics card with the wallpaper.

**Is there sound?** Yes, if you want it. Every wallpaper starts silent; turn on **Play its sound** in Settings to hear a video, web page or scene that has sound. The lock screen stays silent. Some scenes and web pages can also move with the music playing on your PC, but only if you turn on **React to sound on this PC** (in *Scene options* for a scene, in *Playback rules* for a web page); the sound never leaves your PC.

**Is it safe?** livewall never runs a program that comes with a wallpaper. Videos, pictures and Wallpaper Engine scenes are opened in a locked-down helper that can't read your files or go online. Web pages run inside Microsoft Edge's browser sandbox (on Linux: WebKit's, where the system allows it), offline unless you allow one to go online. We test the scene player with thousands of files broken on purpose. No program is ever perfectly safe, and nobody outside the project has reviewed livewall yet: if you find a problem, please tell us. See [how livewall keeps your PC safe and light](docs/SAFETY.md).

**What goes online?** Only two things: once a day it asks GitHub for the newest version number (you can turn this off, or ask right away with **Updates › Check now** under the gear in Settings), and the **Community** tab downloads the gallery list and the wallpapers you pick. Web pages go online only if you allow it. Scenes and web pages can read the sound playing on your PC, and the song title, only if you turn that on. A web page that you let go online never gets the song title. Crash and scene reports stay on your PC until you choose **Report it** and press Submit on GitHub yourself; they contain no file or folder names.

**Something's wrong?** If livewall ever stops unexpectedly, it restarts the wallpaper and Settings offers **Report it** (on Linux also `livewall -report`). For anything else, [open an issue](https://github.com/manndevani/LiveWallpaper/issues/new).

</details>

## Help test the Android app

📱 livewall is coming to Android and needs people with real phones (Android 9 or newer) for two weeks. **[Sign up to test](https://github.com/manndevani/LiveWallpaper/issues/new?template=android-tester.yml)** · [Guide for testers](docs/ANDROID_GUIDE.md)

It plays six of the built-in wallpapers, your own videos, GIFs and pictures, and the Community ones, but no web pages or Wallpaper Engine scenes.

## Support livewall

❤️ [Sponsor on GitHub](https://github.com/sponsors/manndevani) · ☕ [Buy me a coffee](https://buymeacoffee.com/manndevani) · ⭐ Star this repo · 🛠️ [Contribute](CONTRIBUTING.md)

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

The README's pictures are drawn by `node tools/readme/charts.js` (from [data.json](tools/readme/data.json)) and `tools/readme/change.ps1`.

</details>

<details>
<summary><b>Code signing policy</b></summary>

Release builds are made by [GitHub Actions](.github/workflows/build.yml) from the source code in this repository, so anyone can check what went into them. Releases are not code-signed yet; signing is planned. Committers, reviewers and approvers: [Mann Devani](https://github.com/manndevani).

</details>

## License

MIT: free for everyone to use, change and share. See [LICENSE](LICENSE).

livewall is an independent project. Wallpaper Engine, Lively Wallpaper and Steam are the names of their owners' products; livewall is not made by them or connected with them.

<details>
<summary>Third-party notices</summary>

livewall includes Microsoft's `WebView2.h` header under its own BSD-style licence: see [third_party/webview2/LICENSE.txt](third_party/webview2/LICENSE.txt). The free fonts that come with it, for scenes made for Wallpaper Engine, are in [src/scene/fonts](src/scene/fonts/LICENSES.txt) with their licences. Scenes' text is drawn with FreeType 2.15.0, part of which is in `third_party/freetype`. Portions of this software are copyright © 2026 The FreeType Project (https://freetype.org). All rights reserved. FreeType is used under the FreeType License: see [third_party/freetype/FTL.TXT](third_party/freetype/FTL.TXT). Scenes' scripts are run by Fabrice Bellard's [QuickJS](https://bellard.org/quickjs/), copyright © 2017-2021 Fabrice Bellard and Charlie Gordon, under the MIT licence: see [third_party/quickjs/LICENSE](third_party/quickjs/LICENSE). On Linux, scenes read PNG and JPEG pictures with Sean Barrett's `stb_image.h` (public domain or MIT, stated in [the file](src/native/stb_image.h)). The Wave wallpaper is adapted from [Shader Lab](https://github.com/fedesanchez0/shader-lab), copyright © 2026 Fede Sánchez, under the MIT licence: see [third_party/shader-lab/LICENSE.txt](third_party/shader-lab/LICENSE.txt).

</details>

<sub>Keywords: live wallpaper for Windows 11, animated wallpaper for Windows 10, video wallpaper, GIF wallpaper, Wallpaper Engine scenes, desktop customization, lightweight live wallpaper, free open-source wallpaper app, shader wallpaper, interactive wallpaper, live wallpaper for Linux, Wayland wallpaper.</sub>
