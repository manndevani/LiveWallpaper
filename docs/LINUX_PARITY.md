# Windows and Linux in step

The rule (the user's, 2026-12-14): every feature, fix, setting and wording change made for Windows is made in `linux/` too, and tested there. This page lists what the Linux version is missing today, and what can't work on Linux and why.

How to test Linux on this PC: WSL with `GALLIUM_DRIVER=d3d12` draws on the real graphics card, and headless Sway (`WLR_RENDERER=pixman`) with `grim` shows the live wallpaper (FINDINGS.md "On the graphics card, through WSL"). Speed and memory in WSL are not Linux's.

## The same on both (checked 2026-12-14)

- The seven built-in animated wallpapers (same picture as Windows), and Halo's breathing rhythm (2026-12-24; Linux: `-breathing`), the same `[wallpaper] breathing` key.
- The desktop clock (2026-12-24; Linux also: `-clock`), the same `[clock]` keys, styles and drawing (`src/clockface.c`). The font is the desktop's own.
- Videos, GIFs and pictures (libmpv on Linux).
- Speed, brightness, frame cap, fit, resolution.
- Pausing when covered and on battery; pause and resume by hand.
- Start with the desktop.
- Change wallpaper by itself from a list, on a timer or at each sign-in, in order or shuffled (2026-12-14; Linux: `-change`). The same `[rotation]` keys and rules: a pick by you restarts the wait, a change waits while paused, missing files are skipped. Shortest wait 5 minutes, as in Settings on Windows.
- Pause for apps (2026-12-14; Linux: `-pause-apps`), the same `[pause_apps]` list. Linux finds the window in front through X11, Sway, Hyprland or a script in KDE's KWin.
- A wallpaper per screen (2026-12-14; Linux: `-set <id> -screen <name>`, `-screens`), the same `[screens]` keys and design: one copy of livewall per screen with its own wallpaper. The screen id is the connector name (`DP-1`), which Linux users already know from their desktop's settings; Windows uses the monitor's device path.
- Custom shaders (2026-12-14): both take `.hlsl` and `.glsl`/`.frag` (Shadertoy-style `mainImage`). Each translates the other language's common names; Windows also rewrites `vec3(x)` into a cast. What still needs a hand edit is in CUSTOM_SHADERS.md.
- The once-a-day new version check (2026-12-14), the same `[update]` keys. Both show it in Settings; Linux also shows a desktop notification through `notify-send`. Checking right away (2026-12-18): Settings' **Updates › Check now** on Windows, the same on Linux, or `livewall -updates check`.
- A live lock screen wallpaper (Windows: screen saver; Linux: swaylock-plugin), with its own speed, brightness and breathing (2026-12-27).
- Still pictures of any wallpaper (`-snapshot`, `-lock-picture`).
- Wallpaper Engine and Lively video, GIF and picture wallpapers, as a folder or a `.zip`, `.rar` or `.7z` (2026-12-16, `.rar` and `.7z` 2026-12-20; Linux: `-set <folder|archive>`), with the same rules: only the description and the one file it names are taken out of a `.zip`, the file must be inside the package, and programs are refused with the reason (scenes and web pages are taken since 2026-12-22). `-list` shows the package's title beside its file. Linux needs `unzip` or `bsdtar` for a `.zip`, and `bsdtar` (libarchive-tools) for a `.rar` or `.7z`.
- Web page wallpapers (2026-12-22): offline unless allowed, their own settings and picked files (`-page`), the mouse, sound (`-react-to-sound`), frame cap, brightness, one per screen, restarted when they stop responding. The page scripts are the same file on both (`src/page_js.h`), and so is the sound analysis (`src/spectrum.c`). Windows uses WebView2, Linux WebKitGTK in `livewall-web`. Windows' frame cap and sound rules are the same; a page fades in on Linux and changes at once on Windows. WebKit's sandbox needs bubblewrap and the system's leave; without it the page runs unsandboxed and livewall says so.
- The wallpaper's own sound (2026-12-26; Linux also: `-sound`), the same `[wallpaper] sound` key, off to start with. Different on Linux: the helper only decodes, livewall plays.
- Wallpaper Engine scenes (2026-12-22): Ultra (`-ultra`) and sound.
- No browser for Steam scenes on either (2026-12-26): the same player, the same second try and then Aurora; WebKitGTK is for web pages only.
- Steam scenes played in C, on both since 2026-12-25, the same scenes, jointed figures, scripts, text, 3D, lights and videos included (parts 6 to 10 of [NATIVE_SCENES.md](NATIVE_SCENES.md)). Different on Linux: the player is a program of its own, `livewall-scene`; videos inside scenes are played by mpv instead of Media Foundation; what was not checked is listed there.
- Decoding in a locked-down helper (2026-12-16): videos, GIFs and pictures are decoded in a separate process that can open only the file it was given, can't use the network or start anything, may use 1.5 GB and ends with livewall. Windows uses an app container; Linux the kernel's Landlock and a system call filter. Windows keeps the frames on the graphics card; Linux does too where the driver can share them (dma-buf) and uses shared memory where it can't, which costs more (FINDINGS.md).
- Crash reports (2026-12-16): the same report (no names of files or folders), the newest 5 kept, the engine started again if it ran at least 60 s and hasn't stopped more than 3 times this hour, and a way to send it as a GitHub issue the user reads first. Windows tells in Settings and its tray; Linux in Settings, with a desktop notification and with `livewall -report [open]`. Windows also saves a minidump; Linux leaves that to the system's own core dumps. A stack overflow on a thread the graphics driver started can't be reported on Linux (its handler needs a stack of its own, set per thread); the system still records it.
- The Settings window (2026-12-22; `livewall-settings`): the wallpapers with their pictures and filters, adding by dropping, by file or by folder, removing with undo, a wallpaper per screen, the wallpaper's settings from its author, Playback rules, Pause for apps, Change wallpaper, Scene options with **Report it**, App settings, the Lock screen tab, memory, crash notice, new version, keyboard and screen readers. It looks as on Windows (2026-12-23): the same colors, switches, sliders and cards, light or dark as the desktop is, with the desktop's accent color, font and text size. In high contrast it keeps the desktop's own colors and controls. Menus, questions, file dialogs and the title bar are the desktop's. What differs is below.
- The tray icon and its menu (2026-12-22): the wallpapers, Next wallpaper, Add wallpaper, Settings, Pause, Start with the desktop, Exit. Not every desktop shows tray icons (see docs/LINUX.md).
- The community gallery (2026-12-22): the same signed list, fingerprints and rules.

- The song that is playing, in web pages that show it (2026-12-25), never in a page that may go online, under the same switch.
- The song that is playing, in scenes that show it (2026-12-22; Linux: `-show-playing`, or **Show what's playing** in Settings, with a scene chosen that can show it), the same `[scene] media` key, off to start with. Windows asks its media session, Linux the players themselves (MPRIS on D-Bus). A cover that is only on the internet isn't fetched on Linux, because a scene never uses the internet; Windows gets the picture from the player. Since 2026-12-26 the scene player in C shows the song on both: on Windows the engine reads it, on Linux a small program beside the engine (`livewall-playing`), because that takes GLib. On Linux it reads covers in PNG and JPEG; one in another format, such as WebP, stays empty there.
- Frames a second and the drawing size at the bottom of Settings, and the reason a shader can't be shown (2026-12-22; Linux also: `livewall -check <file>`). A repaired shader file is shown again without choosing it anew. Linux doesn't show graphics memory.

## Missing on Linux, to catch up

- **3D models (`.glb`, 2026-12-24)** their looks, their tab in Settings, and the preview, movement, size, place and lighting, and drawing only the part that moves (2026-12-27), the twelve scenes, and shapes that change (cloth, faces) and shadows of see-through parts, and a scene that shows early on the lock screen (2026-12-28): Windows only so far. Linux is step 7 of [STAGE.md](STAGE.md), begun 2026-12-28: models are drawn as on Windows by `livewall-model`, moving, of glass and in every look, but not yet in the twelve scenes, and livewall doesn't start it yet. The Letters look has another font there (Monofur), as Consolas is Windows' own.

- The speed guard: Windows draws a shader less often when it keeps the graphics card more than half busy. Linux has none, so a shader that is too heavy runs as fast as the card can; the user can lower the frame limit or choose Half. The resolution is never lowered by itself on either (2026-12-27).

## Can't work on Linux, or not needed

| Windows feature | Why | Linux instead |
|---|---|---|
| Drawing behind the desktop icons, sign-in picture, putting the user's own background back | Windows-only ways of showing a wallpaper | Wayland's background layer; X11 root window |
| Installing itself to `%LOCALAPPDATA%` | Windows-only; Linux users unpack it or use a package | `make install` to `~/.local/bin` |
| Graphics card switch in Settings | Linux has no per-program choice livewall could set | The desktop's or driver's own setting (`DRI_PRIME`, `prime-run`) |
| A Steam scene that is too slow moves to the faster graphics card (2026-12-26) | The same reason. Not tried: starting only `livewall-scene` on the other card, which needs a real Linux PC with two | The same settings, for all of livewall |
| Lock screen tab: waiting time and the screen saver switch | The screen locker or idle tool decides when to lock | Choosing the wallpaper, **Lock now**, and a still picture |
| The clock over web pages and scenes on X11 without a compositor | See-through windows don't exist there, and the page draws its own window | The clock works over every other wallpaper there, and over all of them with a compositor (most desktops have one) or on Wayland |
| GNOME | GNOME doesn't let apps draw behind the windows | None yet |
| Pause for apps on Wayland desktops without a way to ask (river, niri…) | They don't tell other programs which window is in front | Works on X11, Sway, Hyprland and KDE Plasma 6 |
