# Windows and Linux in step

The rule (the user's, 2026-12-14): every feature, fix, setting and wording change made for Windows is made in `linux/` too, and tested there. This page lists what the Linux version is missing today, and what can't work on Linux and why.

How to test Linux on this PC: WSL with `GALLIUM_DRIVER=d3d12` draws on the real graphics card, and headless Sway (`WLR_RENDERER=pixman`) with `grim` shows the live wallpaper (FINDINGS.md "On the graphics card, through WSL"). Speed and memory in WSL are not Linux's.

## The same on both (checked 2026-12-14)

- The five built-in animated wallpapers (same picture as Windows).
- Videos, GIFs and pictures (libmpv on Linux).
- Speed, brightness, frame cap, fit, resolution.
- Pausing when covered and on battery; pause and resume by hand.
- Start with the desktop.
- Change wallpaper by itself from a list, on a timer or at each sign-in, in order or shuffled (2026-12-14; Linux: `-change`). The same `[rotation]` keys and rules: a pick by you restarts the wait, a change waits while paused, missing files are skipped. Shortest wait 5 minutes, as in Settings on Windows.
- Pause for apps (2026-12-14; Linux: `-pause-apps`), the same `[pause_apps]` list. Linux finds the window in front through X11, Sway or Hyprland; see below for KDE.
- A wallpaper per screen (2026-12-14; Linux: `-set <id> -screen <name>`, `-screens`), the same `[screens]` keys and design: one copy of livewall per screen with its own wallpaper. The screen id is the connector name (`DP-1`), which Linux users already know from their desktop's settings; Windows uses the monitor's device path. Windows sets it in Settings; Linux has no Settings window yet.
- Custom shaders (2026-12-14): both take `.hlsl` and `.glsl`/`.frag` (Shadertoy-style `mainImage`). Each translates the other language's common names; Windows also rewrites `vec3(x)` into a cast. What still needs a hand edit is in CUSTOM_SHADERS.md.
- The once-a-day new version check (2026-12-14), the same `[update]` keys. Windows shows a notice in Settings; Linux shows a desktop notification through `notify-send`. Checking right away (2026-12-18): Settings' **Updates › Check now** on Windows, `livewall -updates check` on Linux.
- A live lock screen wallpaper (Windows: screen saver; Linux: swaylock-plugin).
- Still pictures of any wallpaper (`-snapshot`, `-lock-picture`).
- Wallpaper Engine and Lively video, GIF and picture wallpapers, as a folder or a `.zip`, `.rar` or `.7z` (2026-12-16, `.rar` and `.7z` 2026-12-20; Linux: `-set <folder|archive>`), with the same rules: only the description and the one file it names are taken out of a `.zip`, the file must be inside the package, and scenes, web pages and programs are refused with the reason. `-list` shows the package's title beside its file. Linux needs `unzip` or `bsdtar` for a `.zip`, and `bsdtar` (libarchive-tools) for a `.rar` or `.7z`.
- Decoding in a locked-down helper (2026-12-16): videos, GIFs and pictures are decoded in a separate process that can open only the file it was given, can't use the network or start anything, may use 1.5 GB and ends with livewall. Windows uses an app container; Linux the kernel's Landlock and a system call filter. Windows keeps the frames on the graphics card; Linux does too where the driver can share them (dma-buf) and uses shared memory where it can't, which costs more (FINDINGS.md).
- Crash reports (2026-12-16): the same report (no names of files or folders), the newest 5 kept, the engine started again if it ran at least 60 s and hasn't stopped more than 3 times this hour, and a way to send it as a GitHub issue the user reads first. Windows tells in Settings and its tray; Linux with a desktop notification and `livewall -report [open]`. Windows also saves a minidump; Linux leaves that to the system's own core dumps. A stack overflow on a thread the graphics driver started can't be reported on Linux (its handler needs a stack of its own, set per thread); the system still records it.

## Missing on Linux, to catch up

Ordered from small and engine-only to large.

| Windows feature | Linux today | Notes |
|---|---|---|
| Web page wallpapers (offline by default, their settings with conditions and picked files, the mouse, music, frame cap) | Missing | Needs a browser engine: WebKitGTK. Mouse: WebKitGTK has no DevTools call like WebView2's `Input.dispatchMouseEvent`, so the nearest is sending synthetic GDK events to the web view, which needs its own test for the desktop's drag |
| Wallpaper Engine scenes | Missing | The scene player is a web page, so it needs the web page support first; the player brings its own versions of the files scenes take from Wallpaper Engine (BASE_FILES.md) |
| Settings window (gallery, the wallpaper's settings from its author, Playback rules and App settings views, Lock screen, keyboard, screen readers, high contrast, memory counter, undo) | Commands only | The largest piece. Needs a choice of toolkit |
| Tray icon | Missing | StatusNotifierItem; not every desktop shows one |
| Community gallery (download, signature check) | Missing | Comes with the Settings window |

## Can't work on Linux, or not needed

| Windows feature | Why | Linux instead |
|---|---|---|
| Drawing behind the desktop icons, sign-in picture, putting the user's own background back | Windows-only ways of showing a wallpaper | Wayland's background layer; X11 root window |
| Installing itself to `%LOCALAPPDATA%` | Windows-only; Linux users unpack it or use a package | `make install` to `~/.local/bin` |
| GNOME | GNOME doesn't let apps draw behind the windows | None yet |
| Pause for apps on KDE Plasma (Wayland) and other Wayland desktops without a way to ask | They don't tell other programs which window is in front (KDE only through a KWin script) | Works on X11, Sway and Hyprland |
