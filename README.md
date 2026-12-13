<p align="center"><img src="docs/images/logo.png" alt="livewall icon" width="96"></p>

<h1 align="center">livewall</h1>

<p align="center">
  <b>Free, open-source live wallpaper for Windows 10, 11 and Linux.</b><br>
  Animated, video, GIF and picture wallpapers behind your desktop icons, using about <b>3 MB</b> of memory.
</p>

<p align="center">
  <a href="https://github.com/manndevani/LiveWallpaper/releases/latest"><img alt="Download" src="https://img.shields.io/github/v/release/manndevani/LiveWallpaper?label=download&style=for-the-badge"></a>
  <img alt="Size" src="https://img.shields.io/badge/size-280%20KB-2a78d6?style=for-the-badge">
  <img alt="Windows 10 and 11" src="https://img.shields.io/badge/Windows-10%20%7C%2011-2a78d6?style=for-the-badge">
  <img alt="Linux" src="https://img.shields.io/badge/Linux-Wayland%20%7C%20X11-2a78d6?style=for-the-badge">
  <a href="LICENSE"><img alt="MIT license" src="https://img.shields.io/badge/license-MIT-2a78d6?style=for-the-badge"></a>
</p>

<p align="center"><img src="docs/images/preview.gif" alt="livewall's five built-in live wallpapers playing: Aurora, Dunes, Night Sky, Ripples and Glow Grid" width="820"><br><sub>The five built-in wallpapers, shown at 2× speed.</sub></p>

## Why livewall

| The numbers | What they mean |
|---|---|
| 🪶 **~420 KB** | The whole app is one small file. It sets itself up with no installer and no admin rights. Nothing extra to download, no account. (It was 174 KB in version 0.4.0; web page wallpapers, Wallpaper Engine and Lively imports, a wallpaper per screen, the uninstaller, Pause for apps and Change wallpaper added up to 295 KB, and the player for Wallpaper Engine scenes about 125 KB more.) |
| 🧠 **~3 MB** | Memory while an animated wallpaper is playing. |
| 💤 **0% GPU** | When a window covers the desktop, it stops completely and uses no graphics power. |
| ⚡ **~0.1% CPU** | Barely touches your processor. The graphics card does the work. |
| 🖥️ **Sharp** | Draws at your screen's own resolution. |
| 🆓 **Free forever** | MIT-licensed, no ads, no tracking, no account. |

<p align="center"><img src="docs/images/memory.svg" alt="livewall memory use: video 14 MB, settings window 3–4 MB, shader 3 MB, still picture 0.5 MB, paused 0.3 MB" width="760"></p>

## Wallpapers

Five animated wallpapers come built in, and they repeat smoothly with no visible jump. *Ripples* and *Glow Grid* react to your mouse.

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
    <td><b>Add your own</b><br>🎬 Video wallpapers: mp4, mov, mkv, webm, wmv, avi<br>🖼️ GIF and picture wallpapers: gif, png, jpg, webp…<br>✨ Shader wallpapers: write your own in HLSL (<a href="docs/CUSTOM_SHADERS.md">guide</a>)<br>🌐 Web page wallpapers: html (uses more memory, see below)</td>
  </tr>
</table>

### Wallpapers from Wallpaper Engine and Lively

Already have wallpapers from **Wallpaper Engine** (Steam) or **Lively Wallpaper**? Drag the wallpaper's folder or its `.zip` (as Lively exports it, or as wallpaper sites hand out Wallpaper Engine wallpapers) onto the Settings window. You can even drop Steam's whole Workshop folder (*Add wallpaper* has a shortcut to it) to bring in all of them at once. livewall takes the video, GIF, picture, web page or scene inside and adds it to your library. Web pages and scenes keep the settings they came with (colors, speed and so on), and you can change them with *Customize* in Settings. Wallpaper Engine's *application* wallpapers are programs, so livewall skips them and tells you so.

**Scenes** (Wallpaper Engine's own kind, most of the Workshop) are drawn by livewall's own scene player. It needs Wallpaper Engine installed on the same PC, because scenes are built from files that come with it; livewall finds it through Steam and reads those files from there, and changes nothing in it. What works: picture layers with their effects, particles, 3D models, puppets, text and clocks, scripts, sound layers (kept silent, like every livewall wallpaper), the scene's camera and bloom. Compared with Wallpaper Engine's own output on 22 Workshop scenes, all of them look the same, apart from clocks and day/night that follow the time. Two switches, under *Ultra and sound* in Settings while a scene is chosen:
- **Ultra glow for scenes made for it**: Wallpaper Engine's Ultra setting. Off by default; it uses more graphics power and only changes scenes made for it.
- **React to sound on this PC**: for scenes that move with music. Off by default. When on, livewall listens to what the PC plays only while such a scene is on screen; the sound never leaves the PC.

### What each kind of wallpaper costs

Measured on a 1920×1080 laptop screen with an NVIDIA graphics card, while the wallpaper is playing. The bottom of the Settings window shows the same two numbers for the wallpaper you are using, live.

| Wallpaper | Memory (what Task Manager shows) | Graphics memory |
|---|---|---|
| 🖼️ Still picture | 0.5 MB | none (Windows shows it) |
| ✨ Shader (all the built-in ones) | about 3 MB | about 45 MB |
| 🎞️ Small GIF (320×180) | about 3 MB | about 45 MB |
| 🎬 Video, 1080p | about 12 MB | about 45 + 70 MB |
| 🎬 Video, 4K | about 25 MB | about 45 + 190 to 250 MB |
| 🌐 Web page (a simple animated page) | **about 95 MB** | about 90 MB |
| 🎨 Wallpaper Engine scene | **about 100 to 340 MB** (six Workshop scenes) | about 90 to 390 MB; at 4K about 280 to 570 MB |
| 💤 Paused, while a window covers the desktop | 0.3 to 1.2 MB (a web page: 45 to 80 MB) | the card does no work; a video's decoder is closed |

A web page runs inside a browser (Microsoft Edge's built-in one), which is why it costs about 30 times more than livewall's own kinds. A scene is drawn in the same browser, by livewall's scene player. Busier pages cost more. livewall asks before you add one. Paused, a web page is hidden and suspended, and the browser gives back part of its memory.

## Settings

<p align="center"><img src="docs/images/settings.png" alt="livewall settings window" width="640"></p>

Click a wallpaper to apply it. With more than one monitor, pick a screen at the top right first to give that screen a wallpaper of its own ("All" puts the same one everywhere). Drag your own files onto the window to add them. Removed one by mistake? **Undo** at the bottom (or Ctrl+Z) puts it back. Adjust speed, brightness, frame rate, resolution and fit. It follows your light/dark theme and accent color. The bottom of the window shows how much memory and graphics memory the wallpaper uses right now.

**Change wallpaper** moves on to the next wallpaper by itself: every 5 minutes up to once a day, or each time you sign in. Open it, turn on *Change automatically*, then click the wallpapers you want in the list (they get a check mark). Pick *In order* or *Shuffle*. It waits while the wallpaper is paused, so the change happens when you can see it. **Next wallpaper** in the tray menu moves on right away.

**Keyboard:** Settings works without a mouse too. *Tab* and *Shift+Tab* move between parts of the window, and a ring shows where you are. Arrow keys move between wallpapers or choices and change sliders (*Page Up/Down* and *Home/End* for big steps), *Enter* or *Space* applies, *Delete* removes one of your own wallpapers, *Ctrl+Tab* switches between Desktop and Lock screen, and *Esc* goes back or closes the window.

**Screen readers:** Narrator and other screen readers can read every control in Settings, with its name, what kind of control it is and its state (on or off, the value of a slider, which choice is picked), and can use it. They hear about each change as it happens.

**High contrast and larger text:** With a high contrast theme on (Settings → Accessibility → Contrast themes), Settings uses only that theme's colors. With bigger text (Settings → Accessibility → Text size), the whole window grows with it, as far as it still fits on your screen.

If livewall ever stops unexpectedly, it starts the wallpaper again by itself and tells you once. A short report is saved on your PC; Settings shows it with **Report it**, which opens a GitHub issue already filled in with it, for you to read and send if you want to. Nothing is sent by itself.

The version you have shows at the bottom right of Settings (click it to see what it brought). When a new version of livewall is out, Windows shows you a notification once, and Settings shows a **Get version …** link. To turn this off, switch off *Tell me about new versions*.

## Community wallpapers

The **Community** tab shows free wallpapers shared by other people in the [livewall gallery](https://github.com/manndevani/livewall-gallery). Click one to download it and use it, on the desktop or on the Lock screen tab. Each one is checked for viruses, tested and approved by a person before it shows up. The list of approved wallpapers is signed with a key that never leaves the maintainer's PC, and livewall checks that signature and every download's fingerprint (SHA-256) before using it. To share your own, see [how to add yours](https://github.com/manndevani/livewall-gallery/blob/main/SHARING.md).

**Want a wallpaper from a game or film you love?** Drop its video, GIF or picture onto the Settings window, and livewall uses it on your PC. The gallery can only share wallpapers people made themselves, because game and film art belongs to the studios that made it. Fan art you drew or animated yourself is welcome there.

## Lock screen

<p align="center"><img src="docs/images/lockscreen.png" alt="livewall settings, Lock screen tab: choose the wallpaper, show when idle, preview" width="640"></p>

livewall can also show a live wallpaper when your PC sits idle, and it can be a different one from your desktop. Open the settings, switch to **Lock screen**, pick a wallpaper and turn on **Show when idle**.

Your PC stays as safe as before. livewall never asks for or checks your password: it runs as a Windows screen saver, and with **Ask for password** on (the default), Windows locks the PC when it ends, so the normal Windows sign-in screen asks for your password. **Same picture on lock screen** makes that sign-in screen show a still picture of the same wallpaper.

**Lock with your wallpaper:** press **Ctrl+Alt+L** when you step away. Your live wallpaper plays right away, and when you come back and click, Windows asks for your PIN or password. (Windows+L belongs to Windows and keeps working as usual.)

**Ask for PIN right away:** for its first 5 seconds, Windows lets anyone back in from a screen saver with no PIN. The Lock screen tab warns about this, and the **Ask for PIN right away** switch turns it off (Windows asks for admin rights). livewall remembers what Windows had, and puts it back when you turn the switch off, turn off *Show when idle* or *Ask for password*, or choose **Exit** from the tray icon.

To go straight to the PIN box, without the Windows clock screen in between (Windows Pro): open `gpedit.msc` → Computer Configuration → Administrative Templates → Control Panel → Personalization → turn on **Do not display the lock screen**.

## Download and run

1. Download the zip from **[Releases](https://github.com/manndevani/LiveWallpaper/releases/latest)**. On Linux, see the [Linux guide](docs/LINUX.md).
2. Unzip it and run `livewall.exe`. It copies itself to `%LOCALAPPDATA%\Programs\livewall`, adds itself to the Start menu and to Windows' list of installed apps, and runs from there, so you can delete the download afterwards. No admin rights are needed. Running a newer download later updates that copy.
3. Pick a wallpaper. From now on it starts with Windows by itself, quietly, with no window: just a small icon next to the clock.

> Windows may say "Windows protected your PC", because the app isn't code-signed yet. Click **More info → Run anyway**.

## Smart pausing

livewall stops drawing whenever nobody can see it:

- a window or a game covers the screen (maximized and fullscreen apps count),
- you are using an app you picked under **Pause for apps**, even in a small window,
- the PC is locked or the display is off,
- the laptop is on battery (optional).

After a moment paused, it gives its memory back to Windows (0.3 MB). Still pictures cost nothing: Windows shows them itself.

## FAQ

**Does it slow down games?** No. Fullscreen and maximized apps cover the desktop, so livewall pauses and uses no graphics power.

**Can it pause while I work in a normal window?** Yes. In Settings, open **Pause for apps** and add the apps you use for heavy work (a 3D app, a video editor, a game in a window). While one of them is the window you are using, the wallpaper pauses. Thanks to [alvinbaek](https://github.com/alvinbaek) for the idea.

**Does it work on my graphics card?** Yes, on any graphics card from about 2008 onward: AMD, Intel or NVIDIA. If there is no graphics driver (for example in some virtual machines), it uses the processor instead. So far it's been tested on Intel + NVIDIA; AMD reports are welcome in [Issues](https://github.com/manndevani/LiveWallpaper/issues).

**Laptop with two graphics chips?** It uses the one that drives your screen. Turn on *Use integrated GPU* to save even more power.

**Is there sound?** No. Video and web page wallpapers are always muted.

**Is it safe?** livewall never runs a program that comes with a wallpaper, including ones from Wallpaper Engine or Lively. Pictures, GIFs, videos and shaders are only drawn. It uses Windows' own decoders, which Windows Update keeps fixed, and videos are opened in a locked-down helper that can't read your files or use the internet. A **web page** wallpaper is different: it runs its own code, inside Microsoft Edge's browser sandbox, so livewall asks before adding one, stops it from leaving for other websites or downloading files, and keeps it offline unless you turn on *Let it use the internet*. A **scene** is drawn by livewall's own player in the same sandbox; a scene's scripts run there too, and a scene is always offline. livewall never sees your password. See [how livewall keeps your PC safe and light](docs/SAFETY.md).

**Does it send my data anywhere?** No. livewall goes online for two things only: once a day it asks GitHub whether a new version is out (you can turn this off), and when you open the **Community** tab it downloads the gallery list and the wallpapers you pick. It sends nothing about you; if livewall stops unexpectedly, the report stays on your PC unless you choose **Report it** and send it yourself. A web page wallpaper you add yourself may go online on its own, like any web page.

## Coming next

| Platform | Status |
|---|---|
| Windows 10 / 11 | ✅ Available |
| Linux (Sway, Hyprland, KDE Plasma 6, X11 desktops) | ✅ Available, controlled from the command line ([guide](docs/LINUX.md)) |
| macOS | 🛠️ Planned |
| Android | 🛠️ Planned |
| iPhone / iPad | ⚠️ iOS doesn't allow live wallpapers; video/Live Photo export planned |

For new features too (what just arrived, what's next and what won't be added), see the **[Roadmap](https://github.com/manndevani/LiveWallpaper/wiki/Roadmap)** in the wiki.

## Support livewall

livewall is free and always will be. If it makes your desktop nicer:

- ❤️ [Sponsor on GitHub](https://github.com/sponsors/manndevani)
- ☕ [Buy me a coffee](https://buymeacoffee.com/manndevani)
- ⭐ Star this repo and tell a friend

Bug reports, wallpapers, testing on other PCs and help with the Mac and Android versions and testing on more Linux desktops are all welcome: see [CONTRIBUTING.md](CONTRIBUTING.md).

---

<details>
<summary><b>Build from source</b></summary>

You need Visual Studio 2022 (or the Build Tools) with **Desktop development with C++**. Then run:

```
build.bat
```

The output is `build\livewall.exe`. Written in plain C on Direct3D 11, with no C runtime. See [ARCHITECTURE.md](docs/ARCHITECTURE.md), [FINDINGS.md](docs/FINDINGS.md) and [STATUS.md](docs/STATUS.md).

| Command | Effect |
|---|---|
| `livewall.exe` | Start the wallpaper (or open settings if it's already running) |
| `livewall.exe -startup` | Start the wallpaper with no window (used when Windows starts) |
| `livewall.exe -settings` | Open the settings window |
| `livewall.exe -add` | Open settings and the file picker |
| `livewall.exe -quit` | Stop the wallpaper |
| `livewall.exe -snapshot <id or file> <out.png> [seconds]` | Render one frame to a PNG |
| `livewall.exe /s` | Show the lock screen wallpaper full screen, as the screen saver does |

</details>

<details>
<summary><b>What livewall changes on your PC, and how to uninstall</b></summary>

- livewall itself lives in `%LOCALAPPDATA%\Programs\livewall`, with a Start menu entry and an entry in **Settings → Apps → Installed apps**.
- **Start with Windows** (on by default) adds a scheduled task named `livewall`.
- Settings are stored in `%APPDATA%\livewall`, and wallpapers from the Community tab in its `gallery` folder.
- Choosing a **still picture** sets it as your normal Windows wallpaper. With **Start with Windows** on, a still of your live wallpaper is set too, so your desktop already looks right while Windows starts. livewall saves your own wallpaper first and puts it back when you choose **Exit**, **Stop** in the settings, or turn off **Start with Windows**.
- Only if you turn them on under **Lock screen**: **Show when idle** sets livewall as your Windows screen saver (a copy in `%LOCALAPPDATA%\livewall`), and **Same picture on lock screen** changes your Windows lock screen picture.

Nothing else: no services, no drivers.

**To uninstall:** open **Settings → Apps → Installed apps**, find **livewall** and choose **Uninstall**. It stops livewall, puts your own wallpaper back, and removes the start-up task, the screen saver, the Start menu entry and its program files. Your settings and downloaded wallpapers stay in `%APPDATA%\livewall`; delete that folder too if you don't need them.

By hand (also for versions before 0.5): turn off **Start with Windows** and, on the **Lock screen** tab, **Show when idle**; right-click the tray icon → **Exit**; then delete `livewall.exe` and the `%APPDATA%\livewall`, `%LOCALAPPDATA%\livewall` and `%LOCALAPPDATA%\Programs\livewall` folders.

If it still starts at sign-in, remove the task with:

```
schtasks /Delete /TN livewall /F
```

</details>

## Privacy

livewall collects no data and sends no information about you or your PC anywhere.

It connects to the internet in two cases only:

- **Once a day, to check for a new version.** It asks GitHub (`api.github.com`) for the number of the latest livewall release, and nothing else. Turn this off with *Tell me about new versions* in Settings.
- **When you open the Community tab.** It downloads the gallery list and preview pictures from `manndevani.github.io` (GitHub Pages), and the wallpapers you click.

If livewall stops unexpectedly, it saves a report (the version, which part stopped and where in the code, and Windows' version number) and a memory dump in `%APPDATA%\livewall\crashes`, on your PC only. **Report it** in Settings opens a GitHub issue page with the report filled in; nothing goes anywhere unless you press Submit there.

These are ordinary downloads: like any website, GitHub can see your IP address. Pictures, GIFs, videos and shaders never go online. A web page wallpaper that you add yourself stays offline too, unless you turn on *Let it use the internet* for it.

## Code signing policy

Release builds are made by [GitHub Actions](.github/workflows/build.yml) from the source code in this repository, so anyone can check what went into them. Releases are currently **not code-signed**; signing is planned.

- Committers and reviewers: [Mann Devani](https://github.com/manndevani)
- Approvers: [Mann Devani](https://github.com/manndevani)

## License

MIT: free for everyone to use, change and share. See [LICENSE](LICENSE).

livewall includes Microsoft's `WebView2.h` header (for web page wallpapers) under its own BSD-style licence: see [third_party/webview2/LICENSE.txt](third_party/webview2/LICENSE.txt).

<sub>Keywords: live wallpaper for Windows 11, animated wallpaper for Windows 10, video wallpaper, GIF wallpaper, desktop customization, lightweight live wallpaper, free open-source wallpaper app, shader wallpaper, interactive wallpaper, live wallpaper for Linux, Wayland wallpaper, Hyprland and Sway animated wallpaper.</sub>
