<p align="center"><img src="docs/images/logo.png" alt="livewall icon" width="96"></p>

<h1 align="center">livewall</h1>

<p align="center">
  <b>Free, open-source live wallpaper for Windows 10, 11 and Linux.</b><br>
  Plays your Wallpaper Engine scenes from the Steam Workshop, plus animated, video, GIF and web page wallpapers, behind your desktop icons.
</p>

<p align="center">
  <a href="https://github.com/manndevani/LiveWallpaper/releases/latest"><img alt="Download" src="https://img.shields.io/github/v/release/manndevani/LiveWallpaper?label=download&style=for-the-badge"></a>
  <img alt="Windows 10 and 11" src="https://img.shields.io/badge/Windows-10%20%7C%2011-2a78d6?style=for-the-badge">
  <img alt="Linux" src="https://img.shields.io/badge/Linux-Wayland%20%7C%20X11-2a78d6?style=for-the-badge">
  <a href="LICENSE"><img alt="MIT license" src="https://img.shields.io/badge/license-MIT-2a78d6?style=for-the-badge"></a>
</p>

<p align="center"><img src="docs/images/preview.gif" alt="five of livewall's built-in live wallpapers playing: Aurora, Dunes, Night Sky, Ripples and Glow Grid" width="820"><br><sub>Five of the seven built-in wallpapers, shown at 2× speed.</sub></p>

## Why livewall

- 🪶 **Small.** One 2.4 MB file. No admin rights, no account.
- 🧠 **Light.** The built-in wallpapers use about 3 MB of memory, and Steam scenes 3 to 33 MB. Web pages use more ([numbers](#how-much-memory-it-uses)).
- 💤 **Stops when hidden.** When a window or game covers the desktop, it uses no graphics power at all.
- 🎨 **Plays Wallpaper Engine scenes.** Bring your Steam Workshop scenes along: 48 of the 62 we tested look the same as in Wallpaper Engine, and Wallpaper Engine doesn't need to be installed ([see below](#wallpaper-engine-scenes)).
- 🎞️ **Smooth.** Up to 60 frames a second, or fewer if you want to save power.
- 🔊 **Sound if you want it.** Wallpapers are silent until you turn on **Play its sound**.
- 🆓 **Free forever.** MIT licence. No ads, no tracking.

## Get started

1. Download the zip from **[Releases](https://github.com/manndevani/LiveWallpaper/releases/latest)** (Linux: see the [Linux guide](docs/LINUX.md)).
2. Unzip it and run `livewall.exe`. It copies itself to `%LOCALAPPDATA%\Programs\livewall`.
3. Click a wallpaper. That's it: from now on it starts with Windows, with a small icon next to the clock. You can turn **Start with Windows** off in Settings.

> Windows may say "Windows protected your PC", because the app isn't code-signed yet. Click **More info → Run anyway**.

## Wallpapers

Seven animated wallpapers come built in, and they loop with no visible jump. *Ripples* and *Glow Grid* react to your mouse. *Halo* opens and closes at the pace of slow breathing: breathe along when you want a quiet minute, in the rhythm you choose.

<table>
  <tr>
    <td><img src="docs/images/aurora.jpg" alt="Aurora animated wallpaper" width="400"><br><b>Aurora</b></td>
    <td><img src="docs/images/dunes.jpg" alt="Dunes animated wallpaper" width="400"><br><b>Dunes</b></td>
  </tr>
  <tr>
    <td><img src="docs/images/nightsky.jpg" alt="Night Sky animated wallpaper" width="400"><br><b>Night Sky</b></td>
    <td><img src="docs/images/wave.jpg" alt="Wave animated wallpaper" width="400"><br><b>Wave</b></td>
  </tr>
  <tr>
    <td><img src="docs/images/ripples.jpg" alt="Ripples interactive wallpaper" width="400"><br><b>Ripples</b> (interactive)</td>
    <td><img src="docs/images/glowgrid.jpg" alt="Glow Grid interactive wallpaper" width="400"><br><b>Glow Grid</b> (interactive)</td>
  </tr>
  <tr>
    <td><img src="docs/images/halo.jpg" alt="Halo breathing wallpaper: a ring of light" width="400"><br><b>Halo</b> (breathing)</td>
    <td><b>Add your own</b> by dragging it onto the Settings window:<br>🎬 Videos: mp4, mov, mkv, webm, wmv, avi<br>🖼️ GIFs and pictures: gif, png, jpg, webp…<br>✨ Shaders you write in HLSL or GLSL, Shadertoy-style (<a href="docs/CUSTOM_SHADERS.md">guide</a>)<br>🌐 Web pages: html</td>
  </tr>
</table>

**Three more come in the download,** in its `examples` folder. They do what the best Steam wallpapers do, and each has its own settings. Keep the folder somewhere safe, then drag one onto Settings:

<table>
  <tr>
    <td><img src="examples/ridgeline/preview.jpg" alt="Ridgeline: music drawn as a range of lines" width="265"><br><b>Ridgeline</b><br>Your music as a mountain range, with the song, its cover and its colours</td>
    <td><img src="examples/lakeside/preview.jpg" alt="Lakeside: a lake at dusk with a cat on a jetty" width="265"><br><b>Lakeside</b><br>Follows your clock from dawn to night. Weather, lanterns, depth, a clock, and a cat that watches your mouse</td>
    <td><img src="examples/columns/preview.jpg" alt="Columns: a field of 3D columns" width="265"><br><b>Columns</b><br>3D columns that rise under your mouse and move with music</td>
  </tr>
</table>

These are web pages, so they use more memory than the built-in ones. They work offline.

**A clock on your desktop**, if you want one: Bold, Thin, Hands or Small. Turn it on in Settings under **Clock**, drag it where you like, on any monitor, and pick its size. It follows your computer's 12 or 24-hour clock and date style.

## Wallpaper Engine scenes

livewall plays Wallpaper Engine's Steam Workshop wallpapers, scenes included, with its own scene player.

- **How close it gets:** we compared 62 Workshop scenes frame by frame with Wallpaper Engine itself (December 2026). 43 look the same, 5 more differ only as much as Wallpaper Engine differs from itself between two runs, and 14 still differ in some way ([every result](docs/SCENE_RESULTS.md)).
- **What plays:** pictures and effects, particles, puppet animation with moving arms and legs, 3D models, text and clocks, scene scripts, videos, the mouse, and each scene's own settings, shown in Settings under *From the author*. If you turn it on, also the scene's own sounds and music, movement to the music on your PC, and the name and cover of the song that is playing.
- **No Wallpaper Engine needed:** scenes are built partly from files that come with Wallpaper Engine. livewall has its own versions of all of them and never reads Wallpaper Engine's folder, so a scene plays the same with or without Wallpaper Engine. A few particle pictures and fonts are livewall's own, which makes a few scenes look a little different ([details](docs/BASE_FILES.md)).
- **How to add them:** if you have Wallpaper Engine on Steam, the wallpapers you subscribed to are already in Settings under **Steam**, and new ones show up there by themselves. You can also drag a wallpaper's folder, or its `.zip`, `.rar` or `.7z`, onto Settings, or drop Steam's whole Workshop folder to bring them all in. *Choose a folder…* on the Add tile does the same without dragging. Wallpaper Engine's videos, GIFs, pictures and web pages work too, and so do Lively wallpapers. Application wallpapers are programs, so livewall doesn't run them.
- **How it runs:** in a player of our own, locked away from your files and the internet. All 62 scenes play in it. If a scene is damaged and can't be shown, Aurora plays instead and the log says why.
- **Heavy scenes:** some need a strong graphics card. On a Windows PC with two, livewall moves a scene that is too slow for the power-saving one to the faster one by itself. With only a slow card, such a scene can stutter.

**Community wallpapers:** the **Community** tab has free wallpapers shared in the [livewall gallery](https://github.com/manndevani/livewall-gallery). Each one is checked for viruses and approved by a person, and livewall checks every download's signature. [Share your own](https://github.com/manndevani/livewall-gallery/blob/main/SHARING.md).

**Want one that isn't there?** [Request a wallpaper](https://github.com/manndevani/livewall-gallery/issues/new?template=request.yml): paste its link, from the Steam Workshop or any other site. You get an answer there within a few minutes, with a link if the gallery already has it. We can add a wallpaper when its maker allows sharing.

## Settings

<p align="center"><img src="docs/images/settings.png" alt="livewall settings window" width="640"></p>

Click a wallpaper to apply it. The panel beside it shows that wallpaper: speed, brightness, sound if it has any, and the settings its author made, such as colours or a picture of your own. **Playback rules** holds when it pauses, frame rate and fit, and **Change wallpaper**, which moves on by itself. The gear holds livewall's own settings. You can also give each monitor its own wallpaper.

- **Web pages and the mouse:** a web page wallpaper sees the mouse move over the desktop and a left click on an empty part of it or an icon, as in Wallpaper Engine. Clicks on windows stay with the windows, and the desktop still drags and selects as usual.

- **Sound:** **Play its sound**, under Brightness, lets videos, web pages and scenes be heard. It is off to start with, and the switch shows only for wallpapers that can have sound. The sound stops when the wallpaper pauses.
- **Frame rate:** 60 frames a second to start with. **Playback rules** lets you pick a lower one.
- **Smooth changes:** a new wallpaper fades in over half a second, whether you pick it or **Change wallpaper** moves on. A video waits a moment for its first frame, showing the old wallpaper's last frame until then. Pictures are shown by Windows itself, and web pages and scenes have a window of their own, so changes to and from these are instant.
- **Smart pausing:** it stops when nobody can see it (a window or game covers the screen, an app you listed under **Pause for apps** is in use, the PC is locked) and, if you want, on battery.
- **Lock screen:** Settings → **Lock screen** plays a wallpaper when your PC sits idle. Press **Ctrl+Alt+L** to lock with it playing. Windows' own sign-in screen asks for your password; livewall never sees it.
- **Keyboard, screen readers and high contrast** all work.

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

| Wallpaper | Memory | Graphics memory |
|---|---|---|
| Built-in animated | about 3 MB | about 60 MB |
| Video (1080p to 4K) | 12–25 MB | 150–300 MB |
| Web page | 45–95 MB once settled, depending on the page | about 85 MB |
| Wallpaper Engine scene | 3–33 MB once settled | 150–975 MB, depending on the size of its pictures |

Measured on Windows at 1920×1080 with an NVIDIA card; the scenes are 15 of the 62. Paused, it gives its memory back to Windows. The bottom of the Settings window shows what the wallpaper uses right now.

<details>
<summary><b>Charts</b></summary>

<p align="center"><img src="docs/images/memory.svg" alt="Memory while a wallpaper plays: still picture 0.5 MB, built-in shader 3 MB, small GIF 3 MB, 1080p video 12 MB, 4K video 25 MB, web page 95 MB, Wallpaper Engine scene 3 to 33 MB once settled" width="760"></p>

<p align="center"><img src="docs/images/graphics.svg" alt="Graphics memory while a wallpaper plays: built-in shader 61 MB, small GIF 62 MB, 1080p video 146 MB, 4K video 302 MB, web page 83 MB, Wallpaper Engine scene 150 to 975 MB" width="760"></p>

</details>

## Questions

**Does it slow down games?** Not while the game fills the screen: livewall pauses and uses no graphics power. A game in a window that leaves part of the desktop showing shares the graphics card with the wallpaper.

**Does it work on my graphics card?** Yes, on AMD, Intel and NVIDIA cards from about 2008 onward. It has been tested on Intel + NVIDIA so far; reports from AMD users are welcome.

**Is there sound?** Yes, if you want it. Every wallpaper starts silent; turn on **Play its sound** in Settings to hear a video, web page or scene that has sound. The lock screen stays silent. Some scenes and web pages can also move with the music playing on your PC, but only if you turn on **React to sound on this PC** (in *Scene options* for a scene, in *Playback rules* for a web page); the sound never leaves your PC.

**Is it safe?** livewall never runs a program that comes with a wallpaper. Videos, pictures and Wallpaper Engine scenes are opened in a locked-down helper that can't read your files or go online. Web pages run inside Microsoft Edge's browser sandbox (on Linux: WebKit's, where the system allows it), offline unless you allow one to go online. We test the scene player with thousands of files broken on purpose. No program is ever perfectly safe, and nobody outside the project has reviewed livewall yet: if you find a problem, please tell us. See [how livewall keeps your PC safe and light](docs/SAFETY.md).

**What goes online?** Only two things: once a day it asks GitHub for the newest version number (you can turn this off, or ask right away with **Updates › Check now** under the gear in Settings), and the **Community** tab downloads the gallery list and the wallpapers you pick. Web pages go online only if you allow it. Scenes and web pages can read the sound playing on your PC, and the song title, only if you turn that on. A web page that you let go online never gets the song title. Crash and scene reports stay on your PC until you choose **Report it** and press Submit on GitHub yourself; they contain no file or folder names.

**Something's wrong?** If livewall ever stops unexpectedly, it restarts the wallpaper and Settings offers **Report it** (on Linux also `livewall -report`). For anything else, [open an issue](https://github.com/manndevani/LiveWallpaper/issues/new).

**Does it run on Linux?** Yes, as a beta (it has been tried on far fewer computers than the Windows version), on Sway, Hyprland, KDE Plasma 6 and X11 desktops, with the same Settings window and Wallpaper Engine scenes, and web pages too if WebKitGTK is installed ([Linux guide](docs/LINUX.md)). Android is [being tested](#help-test-the-android-app) and macOS is planned; see the **[Roadmap](https://github.com/manndevani/LiveWallpaper/wiki/Roadmap)**.

## Help test the Android app

livewall is coming to Android, and it needs people with real phones: so far it has only run on virtual ones.

- **What it does:** six of the animated wallpapers (not Halo), your own videos, GIFs and pictures, and the Community wallpapers. It draws only while you can see it. It doesn't play web pages or Wallpaper Engine scenes.
- **What you need:** a phone or tablet with Android 9 or newer, and a free GitHub account to sign up.
- **What to do:** use it as your wallpaper for two weeks, then say how it went: is it smooth, does it use much battery, do your own videos play?

**[Sign up to test](https://github.com/manndevani/LiveWallpaper/issues/new?template=android-tester.yml)**. You can't download it yet: you'll get an answer there when your place is ready. The [guide for testers](docs/ANDROID_GUIDE.md) says what to try.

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
