# livewall on Linux

The same seven animated wallpapers as on Windows, plus your own videos, GIFs, pictures, web pages, shaders and Wallpaper Engine scenes, drawn behind your windows. Like on Windows, it stops drawing when nobody can see it. The Linux version is a beta: it has been tried on far fewer computers than the Windows one, so please [report](https://github.com/manndevani/LiveWallpaper/issues/new) what does not work.

## Which desktops work

| Desktop | Works? | Notes |
|---|---|---|
| Sway, Hyprland, river, Wayfire, niri, labwc and other wlroots-style desktops | ✅ | Pauses by itself when a fullscreen window covers it or you switch to another workspace. |
| KDE Plasma 6 (Wayland) | ✅ | Pauses when every screen has a fullscreen or maximized window. For this, livewall adds a small script to KDE's window manager while it runs; it only reads which windows are open. |
| X11 desktops (XFCE, MATE, Cinnamon, KDE on X11, i3, Openbox…) | ✅ | Pauses when the active window is fullscreen or maximized. If your desktop shows icons, livewall may cover them. |
| GNOME | ❌ | GNOME doesn't let apps draw behind the windows. |

## Install

1. Download `livewall-…-linux-x64.tar.gz` from [Releases](https://github.com/manndevani/LiveWallpaper/releases/latest) and unpack it.
2. For videos, GIFs and pictures, install **libmpv** (shaders work without it):
   - Ubuntu, Debian, Mint: `sudo apt install libmpv2`
   - Fedora: `sudo dnf install mpv-libs`
   - Arch: `sudo pacman -S mpv`
3. For web pages, install **WebKitGTK** and **gtk-layer-shell** (everything else works without them), and keep `livewall-web`, `livewall-scene`, `livewall-model` and `livewall-playing` in the same folder as `livewall`. Wallpaper Engine scenes are drawn by `livewall-scene`, 3D models by `livewall-model`; neither needs WebKitGTK:
   - Ubuntu, Debian, Mint: `sudo apt install libwebkit2gtk-4.1-0 libgtk-layer-shell0`
   - Fedora: `sudo dnf install webkit2gtk4.1 gtk-layer-shell`
   - Arch: `sudo pacman -S webkit2gtk-4.1 gtk-layer-shell`

   Pages with videos in them also need GStreamer's decoders (Ubuntu: `gstreamer1.0-plugins-good gstreamer1.0-plugins-bad gstreamer1.0-libav`).
4. For the Settings window, keep `livewall-settings` in the same folder too. It needs **GTK 3**, which nearly every desktop has.
5. Run `./livewall-settings` (or `./livewall` for the wallpaper alone). The wallpaper starts and adds itself to your desktop's startup programs, and **livewall** appears in your applications menu.

On Sway or Hyprland, the startup entry isn't read; add a line to your config instead:

```
exec /path/to/livewall -startup          # Sway
exec-once = /path/to/livewall -startup   # Hyprland
```

## Settings window

Open **livewall** from the applications menu, or run `livewall -settings`. It looks and works like the one on Windows:

- Click a wallpaper to use it. There is no Save button.
- Add your own with **Add wallpaper**, or drop files or folders on the window. The ✕ on a card (or the Delete key) takes it out of the list; your file stays, and **Undo** brings it back.
- On the right: pause, stop, speed, brightness, the settings a page or scene comes with, playback rules, and changing the wallpaper by itself.
- **Community** shows wallpapers shared by others. Each download is checked against a signed list (this needs GnuTLS, which most systems have, and `curl` or `wget`).
- **Lock screen** chooses the wallpaper for `livewall -lock`, with its own speed and brightness if you like, and can make a still picture of it.

## Tray icon

While livewall runs, its icon is in the panel's tray. Click it for Settings, or right-click for the menu: choose a wallpaper, pause, start with the desktop, or exit.

KDE Plasma, Xfce, Cinnamon, MATE, LXQt and Waybar can show it (Waybar needs its `tray` module). Sway's own bar shows the icon without the menu, so there a right click opens Settings too. Where there is no tray, livewall works the same without the icon.

Everything can also be done with commands:

## Commands

| Command | What it does |
|---|---|
| `livewall` | Start the wallpaper |
| `livewall -settings` | Open the Settings window |
| `livewall -list` | Show the built-in wallpapers and your own files |
| `livewall -set dunes` | Switch to a built-in wallpaper |
| `livewall -set ~/Videos/rain.mp4` | Use your own video, GIF, picture or shader (`.glsl`, or a `.hlsl` made for Windows) |
| `livewall -set ~/Downloads/rain.zip` | A Wallpaper Engine or Lively wallpaper (scene, web page, video, GIF or picture): its folder, its `project.json` or `LivelyInfo.json`, or its `.zip`, `.rar` or `.7z` (a `.zip` needs `unzip` or `bsdtar`, the others `bsdtar`) |
| `livewall -set ~/robot.glb` | A 3D model. The *3D* tab in Settings has all its settings and a preview you can drag |
| `livewall -model` | How this model is set up, and what each setting can be |
| `livewall -model scene water` | Change one: `move` (still, spin, mouse), `spin` (how fast), `scale`, `turn`, `tilt`, `lean`, `x`, `y`, `light`, `scene`. `default` puts one back, `-model reset` all |
| `livewall -look pencil` | How every model is drawn: studio, dots, letters, pencil, pixels |
| `livewall -set ~/page/index.html` | A web page (see [Web pages and scenes](#web-pages-and-scenes)) |
| `livewall -speed 150` | Animation speed in percent (10–400) |
| `livewall -clock bold` | A clock on the desktop: `bold`, `thin`, `hands`, `small` or `off`. `-clock size 150` (percent), `-clock place 50 20` (percent across and down), `-clock screen DP-1`, `-clock reset`. On X11 without a compositor it can't show over web pages and scenes |
| `livewall -breathing calm` | Halo's rhythm: `calm` (5 s in, 5 out), `box` (4 in, hold, out, hold) or `4-7-8` (4 in, hold 7, 8 out) |
| `livewall -brightness 70` | Darken the wallpaper (10–100) |
| `livewall -fps 30` | Frame rate cap |
| `livewall -fit cover` | `cover`, `contain` or `stretch` for videos and pictures |
| `livewall -pause`, `-resume` | Pause or resume drawing |
| `livewall -autostart off` | Don't start with the desktop |
| `livewall -quit` | Stop the wallpaper |
| `livewall -lock` | Lock now (see [Lock screen](#lock-screen)) |
| `livewall -lock-set nightsky` | The lock screen wallpaper (`same` = as the desktop) |
| `livewall -lock-brightness 50` | The lock screen's own brightness; also `-lock-speed` and `-lock-breathing` (`same` = as the desktop) |
| `livewall -lock-model light night` | A 3D model set up differently on the lock screen; also `-lock-look` (`same` = as the desktop) |
| `livewall -lock-picture` | A still picture of it, for lockers that take a picture |

**Change wallpaper by itself**, from a list you make:

| Command | What it does |
|---|---|
| `livewall -change add dunes` | Add a wallpaper (or a file) to the list |
| `livewall -change remove dunes` | Take one off the list |
| `livewall -change on`, `off` | Turn it on or off (it needs at least two in the list) |
| `livewall -change every 60` | How often, in minutes (5 or more); `every signin` changes it each time you sign in |
| `livewall -change order`, `shuffle` | Go down the list, or pick at random |
| `livewall -change next` | Change to the next one now |
| `livewall -change` | Show the list and the timing |

The wait starts again whenever you pick a wallpaper yourself, and a change waits while the wallpaper is paused, so it happens when you can see it.

Every change, by hand or by itself, fades from the old wallpaper to the new one over half a second. A Steam scene or a video is made ready first, while the old wallpaper keeps moving.

**Pause for apps**: the wallpaper pauses while one of these programs is the window in front, for example a game or a video editor.

| Command | What it does |
|---|---|
| `livewall -pause-apps add blender` | Add a program by its file name (a full path works too) |
| `livewall -pause-apps remove blender` | Take it off the list |
| `livewall -pause-apps` | Show the list |

This works on X11 desktops, Sway, Hyprland and KDE Plasma 6. Some other Wayland desktops don't tell other programs which window is in front, so there the list does nothing (the log says so).

**A wallpaper per screen**:

| Command | What it does |
|---|---|
| `livewall -screens` | Show your screens and the wallpaper on each |
| `livewall -set dunes -screen DP-1` | A wallpaper for just this screen (names as `-screens` shows them) |
| `livewall -set same -screen DP-1` | Back to the wallpaper of the other screens |

A plain `livewall -set` puts one wallpaper on every screen again. Each screen with its own wallpaper runs as a second livewall process, so a video on one screen and a shader on another play side by side. This needs a desktop that names its screens: on Wayland through version 4 of the screen protocol (tested on Sway), and on X11 through XRandR 1.5, which current X servers have. `livewall -screens` says if yours doesn't.

**New versions**: once a day livewall asks GitHub for the latest version number, and shows a desktop notification once when a newer one is out (through `notify-send`, if it is installed). Nothing about you or your PC is sent. Turn it off with `livewall -updates off`. `livewall -updates check` asks right away and says what it found.

**If livewall stops unexpectedly**, it writes a short report to `~/.config/livewall/crashes` (the newest 5 are kept), shows a desktop notification, and starts the wallpaper again if it had been running for a minute or more (at most 3 times an hour). `livewall -report` shows the newest report; `livewall -report open` opens a GitHub issue with it filled in, which is sent only if you press Submit. The report holds the livewall and Linux versions, your desktop's name, what went wrong and where in the program: no names of your files or folders.

Settings are kept in `~/.config/livewall/config.ini`, and problems are written to `~/.config/livewall/livewall.log`.

## Web pages and scenes

| Command | What it does |
|---|---|
| `livewall -page` | Show the settings the wallpaper comes with, and their values |
| `livewall -page speed 12` | Change one (`-page speed default` puts it back) |
| `livewall -page reset` | Put them all back |
| `livewall -web-internet on`, `off` | Let web pages use the internet (off to start with; scenes never can) |
| `livewall -react-to-sound on`, `off` | Let pages and scenes move with the sound your PC plays (off to start with; needs PulseAudio's or PipeWire's libpulse) |
| `livewall -show-playing on`, `off` | Let scenes show the song another app plays: its name, artist and cover (off to start with). livewall asks your players only while such a scene is on screen, and nothing leaves your PC |
| `livewall -sound on`, `off` | Play the sound of a video, web page or scene that has one (off to start with; videos and scenes need PulseAudio's or PipeWire's libpulse) |
| `livewall -check <file>` | Can this shader be shown? Says why not, with the line |
| `livewall -ultra on`, `off` | Ultra glow, for scenes made for it (uses more graphics power) |

Add `-screen <name>` to `-page` for a screen with its own wallpaper.

- A page sees the mouse over the desktop, is silent unless you turn on `-sound`, and can't open windows, download files or leave its own page.
- It can read only the files in its own folder and the ones you pick for its settings.
- It stops completely while you can't see it, and starts again if it stops responding.
- It runs in WebKit's sandbox if `bubblewrap` and `xdg-dbus-proxy` are installed and your system lets ordinary programs use them. Ubuntu 24.04 and newer may not. livewall then says so when you set the page, and the page runs without that extra protection: only use pages you trust.

## Lock screen

livewall never asks for or checks your password. A real screen locker does that, and livewall only draws the picture behind it.

**Live wallpaper on the lock screen** (Sway, Hyprland, river, niri, labwc and other desktops with the Wayland lock protocol):

1. Install **swaylock-plugin**, a version of swaylock that can show an animated background. Arch: `swaylock-plugin` from the AUR. Other systems: build it from [its source](https://github.com/mstoeckl/swaylock-plugin).
2. Choose the lock wallpaper, or leave it the same as the desktop:
   ```
   livewall -lock-set nightsky       # or a file; "same" follows the desktop
   ```
3. Lock with `livewall -lock`. To lock when you step away, let your idle tool run it:
   ```
   # Sway (in ~/.config/sway/config)
   exec swayidle -w timeout 300 'livewall -lock -f' before-sleep 'livewall -lock -f'
   ```
   ```
   # Hyprland (in ~/.config/hypr/hypridle.conf)
   general {
       lock_cmd = pidof swaylock-plugin || livewall -lock -f
       before_sleep_cmd = loginctl lock-session
   }
   listener {
       timeout = 300
       on-timeout = loginctl lock-session
   }
   ```

Web pages and scenes can't be shown on the lock screen; Aurora is shown instead. With "same", a screen that has a wallpaper of its own shows that one.

While the screen is locked, the desktop wallpaper stops drawing (the desktop is hidden), so only the lock screen one runs. When you unlock, it closes by itself.

**Other lockers** (swaylock, hyprlock, KDE, X11 desktops): `livewall -lock` uses your desktop's own lock screen. To give it the same look, make a still picture of the lock wallpaper and point your locker at it:

```
livewall -lock-picture                       # writes ~/.cache/livewall/lock.png
swaylock -i ~/.cache/livewall/lock.png       # swaylock
background { path = ~/.cache/livewall/lock.png }   # hyprlock.conf
```

Add a size if your screen isn't 1920x1080: `livewall -lock-picture ~/lock.png 2560x1440`.

## Your own shaders

Shadertoy shaders work almost unchanged on Linux, because both use GLSL: save one with a `mainImage()` function as a `.glsl` file and run `livewall -set file.glsl`. See [`examples/plasma.glsl`](../examples/plasma.glsl) and [CUSTOM_SHADERS.md](CUSTOM_SHADERS.md). A `.hlsl` shader made for the Windows version works too, and a `.glsl` one works on Windows.

## Build from source

```
sudo apt install build-essential pkg-config libwayland-dev wayland-protocols libegl-dev libgles-dev libx11-dev libxrandr-dev libmpv-dev libdbus-1-dev
sudo apt install libwebkit2gtk-4.1-dev libgtk-layer-shell-dev   # for web pages
sudo apt install libgtk-3-dev   # for the Settings window (comes with the line above)
make -C linux
```

The result is `linux/build/livewall` (about 270 KB), `linux/build/livewall-scene` (about 3.2 MB, most of it the pictures and shaders scenes share), `linux/build/livewall-model` (about 2 MB, for 3D models), `linux/build/livewall-playing` (about 31 KB, reads the playing song for scenes; needs `libglib2.0-dev`, which comes with the lines above), `linux/build/livewall-web` (about 1.8 MB, most of it the scene player) and `linux/build/livewall-settings` (about 590 KB). What can't be built is left out, and `make` says so. `make -C linux install` puts them in `~/.local/bin`.

## Uninstall

1. `livewall -autostart off`, then `livewall -quit`
2. Delete the `livewall`, `livewall-scene`, `livewall-model`, `livewall-playing`, `livewall-web` and `livewall-settings` files, `~/.local/share/applications/livewall-settings.desktop`, `~/.config/livewall`, `~/.local/share/livewall` and `~/.cache/livewall`
