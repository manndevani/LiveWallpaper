# Windows and Linux in step

The rule (the user's, 2026-12-14): every feature, fix, setting and wording change made for Windows is made in `linux/` too, and tested there. This page lists what the Linux version is missing today, and what can't work on Linux and why.

How to test Linux on this PC: WSL with `GALLIUM_DRIVER=d3d12` draws on the real graphics card, and headless Sway (`WLR_RENDERER=pixman`) with `grim` shows the live wallpaper (FINDINGS.md "On the graphics card, through WSL"). Speed and memory in WSL are not Linux's.

## The same on both (checked 2026-12-14)

- The five built-in animated wallpapers (same picture as Windows).
- Videos, GIFs and pictures (libmpv on Linux).
- Speed, brightness, frame cap, fit, resolution.
- Pausing when covered and on battery; pause and resume by hand.
- Start with the desktop.
- A live lock screen wallpaper (Windows: screen saver; Linux: swaylock-plugin).
- Still pictures of any wallpaper (`-snapshot`, `-lock-picture`).

## Missing on Linux, to catch up

Ordered from small and engine-only to large.

| Windows feature | Linux today | Notes |
|---|---|---|
| A wallpaper per screen | One wallpaper on every screen (Wayland already draws one surface per screen) | Config and drawing only |
| Change wallpaper (rotation through a list) | Missing | Config and a timer |
| Pause for apps | Missing | Needs the focused window's program: Sway/Hyprland IPC, KDE, X11 `_NET_ACTIVE_WINDOW` |
| New version notice | Missing | Same GitHub check, shown as a desktop notification |
| Wallpaper Engine and Lively video/picture packages (`project.json`, `LivelyInfo.json`) | Missing | Reading the package is plain file work |
| Custom shaders | Linux takes `.glsl`, Windows `.hlsl` | Each should accept both, so a shared shader works anywhere |
| Crash reports | Missing | Windows saves a report and restarts the wallpaper |
| Decoding in a sandboxed helper | libmpv runs inside the engine | Windows decodes videos and pictures in a locked-down helper process (SAFETY.md) |
| Web page wallpapers (offline by default, their settings, frame cap) | Missing | Needs a browser engine: WebKitGTK |
| Wallpaper Engine scenes | Missing | The scene player is a web page, so it needs the web page support first; it also needs Wallpaper Engine's files (often there through Steam's Proton) |
| Settings window (gallery, Customize, Lock screen, keyboard, screen readers, high contrast, memory counter, undo) | Commands only | The largest piece. Needs a choice of toolkit |
| Tray icon | Missing | StatusNotifierItem; not every desktop shows one |
| Community gallery (download, signature check) | Missing | Comes with the Settings window |

## Can't work on Linux, or not needed

| Windows feature | Why | Linux instead |
|---|---|---|
| Drawing behind the desktop icons, sign-in picture, putting the user's own background back | Windows-only ways of showing a wallpaper | Wayland's background layer; X11 root window |
| Installing itself to `%LOCALAPPDATA%` | Windows-only; Linux users unpack it or use a package | `make install` to `~/.local/bin` |
| GNOME | GNOME doesn't let apps draw behind the windows | None yet |
