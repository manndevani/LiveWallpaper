# Architecture

## One executable, several roles

| Command | Role | Lifetime |
|---|---|---|
| `livewall.exe` | **Engine**: wallpaper window, tray icon. Started from outside `%LOCALAPPDATA%\Programs\livewall`, it first installs itself there and hands over (`install.c`) | always running |
| `livewall.exe -startup` | Engine, started by the sign-in task: never opens a window | always running |
| `livewall.exe -settings` | **Settings window** | only while open |
| `livewall.exe -add` | Settings window, opening the file picker | only while open |
| `livewall.exe -quit` | Stops the engine and waits until it has exited | instant |
| `livewall.exe -snapshot <id> <out.png> [sec]` | Renders one frame offscreen (testing) | instant |
| `livewall.exe -check <file> <out.png>` | The gallery's safety check: opens and draws a wallpaper file the way the engine does, saves the frame at 8 s, and writes `<out.png>.txt` (`ok`, `kind`, `us_per_frame` over 30 frames at 960x540, `blank`). Exit code 0 only if it drew. | a second or two |
| `livewall.exe -bootstill` | Started by the engine 3 s after a change: draws the first frame of the live wallpaper at the size of the whole desktop and gives it to Windows as its own wallpaper (spanned), so the desktop already looks right at sign-in before the engine runs | a second or two |
| `livewall.exe -decode <share> <kick> <parent>` | **Video helper** (`decoder.c`), started by whichever process shows a video (engine, screen saver, `-snapshot`, `-check`), never by hand. It runs sandboxed (`sandbox.c`): an AppContainer with no capabilities, low integrity, in a job (no child processes, 1.5 GB memory, ends with its parent). | while that video is open and not parked |
| `livewall.exe -screen <id> <engine pid> <paused>` | **A copy of the engine for one screen** that has its own wallpaper (see below). No tray icon, no shortcut, no version check, never writes `config.ini`. | while that screen has its own wallpaper |
| `livewall.exe -model <share> <kick> <done> <parent>` | **3D model helper** (`glbdec.c`, layout in `model.h`), in the same sandbox: checks a `.glb`, turns it into plain triangles and compressed pictures, and ends before the engine reads them. |
| `livewall.exe -picture <share> <kick> <done> <parent>` | **Picture helper** (`picdec.c`), started by whichever process shows a picture or GIF, in the same sandbox as the video helper. Decodes with WIC and writes plain pixels into shared memory (`picdec.h` has the handshake). A still's helper ends once its picture is read; a GIF's stays and prepares the next frame while the current one shows | a moment for a picture, while a GIF shows |
| `livewall.exe -scene <share> <kick> <parent>` | **Scene helper** (`scenehelp.c`), started by whichever process shows a Steam scene the C player can draw (engine, `-snapshot`, Settings' previews), in the same sandbox as the video helper. It gets the scene's `project.json` and package as open handles, plays them with `src/native/` and draws into a texture shared with the engine. It draws only when asked, so pauses and the frame cap are the engine's. The ten Windows fonts scenes use come as open handles too. What a scene's scripts keep for the next time goes back to the engine, which writes it (`%LOCALAPPDATA%\livewall\scenes\*.saved`, 32 KB at most). What it can't show it says itself, also while it plays, and the browser player (`-web`) takes over |
| `livewall.exe -web <brightness> <area> <internet> <fps> "<file>"` | **Web page helper** (`web.c`), started by the engine for an `.html` wallpaper. A child window of Explorer's desktop like the engine's own, with Microsoft Edge WebView2 inside (its browser processes are its children). Hands an imported page the settings it came with (Wallpaper Engine `project.json`, Lively `LivelyProperties.json`), with the values picked in Settings, and later changes live (`livewall.web.props` from the engine on a reload). Caps the page's requestAnimationFrame at `<fps>` (Settings' frame cap) when that is below the screen's rate. Takes pause and brightness from the engine through two registered messages to its message-only window (`livewall_webmsg`). If it stops, the engine starts it again up to 3 times a minute, then shows a built-in. | while that page is the wallpaper |
| `livewall.exe -uninstall` | From Windows' list of installed apps (`install.c`): asks, stops the engine (the user's background goes back), removes the start-up task, livewall's screen saver, the Start menu entry, the list entry, the video sandbox profile, and then, from a hidden `cmd` a few seconds after it ends, the program folder and `%LOCALAPPDATA%ivewall`. Keeps `%APPDATA%ivewall` | until the user answers |
| `livewall.exe -update [open]` | **Version check** (`update.c`), started by the engine every 6 hours: at most once a day asks GitHub for the latest release and, if it is newer, tells the engine (`livewall.update`). Settings' **Check now** runs the same check (`update_check`) on a thread of its own, at any time. `open` opens the releases page. | a second or two |
| `livewall.exe -crash <pid> <thread> <pointers> <part> <seconds>` | **Crash helper** (`crash.c`), started by a part of livewall that has just faulted (its unhandled exception filter), which waits for it: saves a minidump and a short report of the stopped process in `%APPDATA%\livewall\crashes` (newest 5), ends it, records `[crash] report=` in config.ini, and starts the engine again (`-startup`) if it was the engine, had run 60 s and hasn't stopped 3 times this hour | a second |
| `livewall.scr /s`, `/p <hwnd>`, `/c` | **Screen saver** (`saver.c`): full screen, the preview in Windows' dialog, or settings on the Lock screen tab | while the PC is idle |

The UI lives in a separate process so the engine never pays for Direct2D, DirectWrite, the shell or thumbnails.
Closing the settings window returns all of that memory. While it is open it hands back what it no longer touches (after 3 s without input, or when it goes to the background): ~3–4 MB instead of ~18.
Running `livewall.exe` while the engine is already up opens settings instead of starting a second engine.

```
           config.ini (UTF-16, %APPDATA%\livewall)   <- single source of truth
             ^ write                     ^ read
             |                           |
  +----------+---------+  livewall.reload  +--+-------------------------+
  |  settings process  | ----------------> |  engine process            |
  |  settings.cpp      |  livewall.status  |  engine.c  tray, timers    |
  |  D2D + DirectWrite | <---------------- |  desktop.c WorkerW/Progman |
  |  preview.c thumbs  |  livewall.pause   |  gfx.c     D3D11 swapchain |
  +--------------------+  WM_CLOSE (stop)  |  src_*.c   sources         |
                                           +----------------------------+
```

IPC uses registered window messages to the engine's hidden window (class `livewall_engine`); see `ipc.c`.
`livewall.status` returns a packed `LRESULT`: status in bits 0–7, fps in 8–23, width in 24–39, height in 40–55, and the speed guard level in 56–57 (0–3: how far a heavy shader has been lowered).

## Modules (`src/`)

| File | Responsibility |
|---|---|
| `version.h`, `livewall.rc` | Version number and the exe's file details |
| `main.c` | `entry()`: argument parsing and role dispatch, per-monitor DPI v2 |
| `crash.c/.h` | Crash reports: `crash_watch()` (the filter, set in `entry()` for every part but the sandboxed decoders), the `-crash` helper, and `crash_pending()` and friends for the engine's one notification and Settings' Report it |
| `util.c` | CRT replacements (`memset/memcpy`, strings), app dir, log file, drawn app icon, dark popup menus |
| `config.c/.h` | `Config` load/save, built-in list, `kind_of()` by extension, library add/remove |
| `ipc.c/.h` | Finding, querying, reloading, pausing, starting and stopping the engine from another process |
| `autostart.c/.h` | Per-user logon task through `schtasks /Create /XML` |
| `desktop.c/.h` | Getting behind the icons (both Explorer layouts); "is the desktop (or an area of it) fully covered"; "is the cursor over the desktop"; the order of livewall's windows under the icons |
| `install.c/.h` | Installing into `%LOCALAPPDATA%\Programs\livewall` (Microsoft's folder for one user's programs) and uninstalling. A different file there (byte for byte) is replaced: an open Settings window is closed (and opened again from the new copy afterwards), the running engine is stopped, and the old exe is renamed to `livewall.old.exe` (a running exe can be renamed, not overwritten), which the next start deletes |
| `screens.c/.h` | The monitors and their lasting ids. Test builds with `LW_TEST_SCREENS` split the main monitor into `test-left` and `test-right` |
| `gfx.c/.h` | D3D11 device on the chosen adapter, swap chain, constants, fullscreen draw, brightness (dim pass for video) |
| `source.h` | `Source` vtable: `open / close / draw / play / failed / park` + `SourceInfo` |
| `sandbox.c/.h` | Starts a copy of livewall.exe in the `livewall.decoder` AppContainer (registered once with `CreateAppContainerProfile`; this makes `%LOCALAPPDATA%\Packages\livewall.decoder`), with only the handles it is given, extension points, non-system fonts and remote images blocked, and in a job |
| `decoder.c/.h` | The video helper. Shares one block of memory (`DecodeShare`) with the process that started it, plus an event to wake it. It reads the file through an `IStream` over the handle it was given, decodes on the same graphics card (by LUID) and draws each frame, fitted, into a texture shared with an NT handle and a keyed mutex (key 1 = new frame, key 0 = taken). Neither side waits for the other. It writes no log; errors go into `DecodeShare` and the engine logs them. Two players behind one face (`p_*`): normally a Media Foundation source reader (low-latency, NV12 or P010 out) whose frames the card's video processor converts, scales, turns and letterboxes straight into the shared texture, with livewall's own clock for pacing, looping, speed and seeking; if that can't open the file or the card has no video processor, the media engine (about twice the graphics memory). |
| `src_shader.c` | Built-in shaders (bytecode embedded at build time); custom `.hlsl` files compiled at load with `d3dcompiler_47.dll`, which is freed right after. `shader_problem()` turns a compiler error into a short sentence for the settings footer |
| `src_video.c` | The engine side of video: opens the file, starts the helper (`decoder.c`) with that one handle, makes the shared texture at the back buffer size and copies each new frame into the back buffer on the card. Parking ends the helper; unparking starts a new one at the same position. Media Foundation is never loaded into the engine. |
| `src_scene.c` | The engine side of a Steam scene in C: starts the helper, shares a texture the size of the back buffer (RGBA, keyed mutex), each tick shows the frame asked for a tick ago and asks for the next, with the time, the mouse, the sound and the user's settings. Keeps the scene's compiled shaders in `%LOCALAPPDATA%\livewall\scenes` (at most 40 scenes), and in `scenes.ini` there which scenes need the browser player, as long as the scene, its settings and livewall.exe stay the same. A scene that is too slow on the card in use moves to the PC's fastest one (`scene_guard` in `engine.c`), also remembered in `scenes.ini`. A helper that stops: the browser player until another scene is chosen or livewall starts again. For a scene that shows the playing song, and only with *Show what's playing* on, it reads the song (`nowplaying.c`) and hands the helper the newest news of each kind, the cover as a read-only block of memory; the helper decodes it in its sandbox (`src/native/song.c`) |
| `scenehelp.c/.h` | The sandboxed helper behind it, and the memory the two share |
| `native/` | The scene player in C ([NATIVE_SCENES.md](NATIVE_SCENES.md)); knows nothing of livewall. Videos inside scenes come through `clip.h` (`clip_mf.c` on Windows, `clip_mpv.c` on Linux). `gfx.h` there is its own drawing interface, not `src/gfx.h`. `base.pkg` holds livewall's own scene files, written from `src/scene/base.js` by `tools/native/basepack.js`. Scripts (`script.c`) run in QuickJS (`third_party/quickjs`, copied by `tools/quickjs/patch.js`) with the browser player's own `values.js` and `scripts.js`; `host.js` gives those what a page would. Run `basepack.js` after changing any of the three. Text (`text.c`) is drawn with FreeType (`third_party/freetype`, copied by `tools/freetype/copy.sh`). `build.bat` compiles both once into `build\third`: delete that folder after changing them |
| `libc.c/.h` | Scene helper only: the parts of Windows' own C library (`ucrtbase.dll`) that QuickJS and FreeType call. They are loaded when the helper starts and never in the engine; if one is missing, the browser player shows the scene |
| `src_image.c` | Still images (one immutable texture) and animated GIFs (a dynamic texture, one upload per frame), with the pixels from the sandboxed picture helper (`picdec.c`) |
| `still.c/.h` | Hands still pictures to the Windows wallpaper (zero-cost mode) |
| `clock.c/.h` | The desktop clock: its own see-through child window (`overlay.cpp`, DirectComposition with a small software device) above every wallpaper and under the icons, only in the main engine. Drawn from the 500 ms poll when the minute changes, or on a one-shot timer to the next second (Hands); not while it is covered. Text through GDI |
| `clockface.c/.h` | How the clock looks: styles, places, shadows, the dial. Shared with Linux; the text comes from the platform |
| `deskwall.c/.h` | Windows' own wallpaper: sets livewall's picture, saves the user's background in `config.ini` `[desktop]` the first time (one picture per monitor, position, colour, or a slideshow), and puts it back |
| `preview.c/.h` | Offscreen rendering through the same sources: settings thumbnails, `-snapshot`, `-check` and the lock screen picture. Videos jump to the requested time first (or a third of the way into a shorter video), so a fade-in from black still gives a picture |
| `engine.c/.h` | Message loop, tray menu, scheduling, pause logic, recovery |
| `lock.c/.h` | Turning livewall's screen saver on and off in Windows, keeping the `.scr` copy up to date |
| `saver.c` | The screen saver window and its draw loop (same sources as the engine) |
| `settings.cpp` | Custom-drawn settings window |
| `props.c/.h` | A web page's own settings: finds and reads Wallpaper Engine's `project.json` (`general.properties`) or Lively's `LivelyProperties.json` beside the page or one folder up, and keeps the user's values in `config.ini` `[page.<FNV-1a of the lower-case path>]` as `p.<key>=v<JSON>` (the `v` keeps the profile API from dropping quotes). Used by Settings (*From the author* in the Desktop view, with `condition` honoured by `props_shown`) and the web helper. A Wallpaper Engine `file` value reaches the page as `https://file.livewall/<key>/<hash of the path>.<ext>` (`props_page_json`; a new pick is a new address), served by the web helper from the path the user picked (`props_picked_file`): pictures whole, videos in parts of 4 MB as they ask ("Range"). |
| `import.c/.h` | Settings only: turns Wallpaper Engine (`project.json`) and Lively (`LivelyInfo.json`, folder or `.zip`) packages, as a folder or a `.zip` (the package at the top or in one folder of it), into the file they show (video, GIF, picture or web page). A zip's description is taken out first and the rest only for a kind livewall can show (the one file it names, or all of a web page), so a scene's big `scene.pkg` is never unpacked. Zips are unpacked by Windows' `tar.exe` into `%APPDATA%\livewall\imported\`; paths from a package may not leave its folder |
| `memuse.c/.h` | Settings only: the memory counter in the footer (the engine's process tree, private working set, GPU memory through PDH loaded on first use) |
| `web.c/.h` | The web page helper (see the table above). Loads WebView2's `EmbeddedBrowserWebView.dll` from the installed runtime (found in the registry) and calls `CreateWebViewEnvironmentWithOptionsInternal`, so no `WebView2Loader.dll` is shipped; the C header is `third_party/webview2/WebView2.h` (BSD licence). The page's folder is served as `https://wallpaper.livewall/`; sound, pop-ups, menus, dev tools and zoom are off; paused, the page is hidden and suspended |
| `scenepack.c/.h` | Web helper only: unpacks the scene player (`src/scene/*.html`, `*.js`, and `freetype.wasm`, FreeType for text, built by `tools/freetype/build.bat` and kept in the repository), kept in livewall.exe as the `PLAYER` resource and packed with LZMS by `tools/pack.c` at build time, into `%LOCALAPPDATA%\livewall\player`, writing only files that changed. `cabinet.dll` is loaded on demand, so the engine never imports it. |
| `nowplaying.c/.h` | What another app is playing, from Windows' media session (Windows.Media.Control), for the web helper and, since 2026-12-26, for the engine (`src_scene.c`). Event handlers post to a window; the values are read there and handed on as small JSON objects for the scene player's `livewallMedia`, the cover as the picture file it is. Runs only while a scene with media callbacks is showing, not paused, and the *Show what's playing* switch is on. |
| `audiocap.c/.h` | Web helper only: WASAPI loopback of the default output on its own thread, a windowed FFT and 64 bands per channel for the scene player's `livewallAudio`. Runs only while a scene that uses sound is showing, not paused, and the *React to sound* switch is on. |
| `update.c/.h` | The version check (see the table above); uses `gallery.c`'s WinHTTP |
| `gallery.c/.h` | Community tab downloads (settings process only, on worker threads): `index.json`, previews and wallpapers over HTTPS from `manndevani.github.io/livewall-gallery/` only, with size limits (list 1 MB, preview 8 MB, file 60 MB). Each file goes to a `.part` file, is checked against the SHA-256 in the list, then moved into place as `%APPDATA%\livewall\gallery\<id>\<name><ext>` (previews in `gallery\previews\`); file names come from livewall, never from the download. Only wallpapers in the maintainer's signed list (`signed.txt`: id, file SHA-256 and preview SHA-256 per line, ECDSA P-256 signature over the SHA-256 of the rest) are listed; the public keys are `gallery_keys` in `gallery.c`. The last accepted list is kept as `gallery\signed.txt`, and a list with a lower `seq` is refused. WinHTTP and BCrypt are loaded from System32 on first use, so the engine never loads them. Installed wallpapers are added to the library like any other file |
| `shaders/` | HLSL. `fullscreen.hlsl` (VS), `blit` (textures + fit), `dim` (brightness), one file per built-in. A built-in marked `breathes` (Halo) gets `breath` from `breath_at` (gfx.c), ignores Speed, and is drawn once per screen (`gfx.part`) |

**Scenes** (`KIND_SCENE`, a Wallpaper Engine `project.json`) go to the same helper (`KIND_IN_HELPER`). In scene mode the helper serves the scene folder as `wallpaper.livewall` (cross-origin reads allowed), the unpacked player as `player.livewall` and `%WINDIR%\Fonts` as `fonts.livewall` (never Wallpaper Engine's own folder: the player has its own versions of those files, `base.js`), opens `player.html?scene=…`, keeps the page offline, polls the player's report every 250 ms until it has loaded (written to the log), and passes `[scene] ultra` and `sound` from config.ini to the page on every reload without starting it again. With an output file (`-snapshot`, `-check`) it draws in an off-screen window with its own profile (`web-snapshot`) and saves a `CapturePreview` PNG.

## Change wallpaper: rotation (since 2026-12-06)

- `config.ini` `[rotation]`: `on`, `every` (minutes; 0 = at each sign-in), `shuffle`, `count`, `0..N` (wallpaper ids), and `changed` (minutes since 1601 UTC, `config_minutes()`). Settings owns everything but `changed`; only the engine writes that, through `config_rotated(id)`, which touches nothing but `[wallpaper] current` and `changed`. `config_save` writes `[rotation]` key by key (never deleting the section) so a save from Settings keeps `changed`.
- The engine (never a `-screen` copy) checks in `rot_check()` at the end of each poll: when `every` minutes have passed and the status isn't a pause, it posts `WM_APP+2` to itself, and `rotate_now()` picks `rot_next()` (the next existing one after current, or a random other one), writes it and reloads, as if the user had picked it. `rotate_now()` first re-reads `current` from disk: if the user picked one meanwhile, that wins.
- A reload where `current`, `on` or `every` changed (not by a rotation), and a tray pick, restart the wait (`changed` = now). A missing or future `changed` is set to now.
- *Each sign-in*: in `run()` with `-startup`, before the first `load_source`.
- Settings re-reads `[wallpaper] current` once a second while rotation is on, so its copy of the config never puts the old wallpaper back.

## A wallpaper per screen (since 2026-11-23)

- `config.ini` `[screens]`: `count`, then `id<n>` and `wall<n>` for each screen with a wallpaper of its own. Every other screen shows `[wallpaper] current`. The id is the monitor's device path (`\\?\DISPLAY#...`, from `EnumDisplayDevices` with `EDD_GET_DEVICE_INTERFACE_NAME`), which stays the same across ports, restarts and resolution changes (`screens.c`).
- The engine draws `current` over the screens without their own (the box around them), and starts `livewall.exe -screen <id> <pid> <paused>` for each connected screen with its own. A copy is the same engine code with `e.screen` set: after every read of `config.ini` it puts its screen's wallpaper in `cfg.current`, and it stops when that is gone, when its screen is unplugged, or when the engine stops. It draws pictures itself (Windows' wallpaper stays the engine's).
- The engine forwards `livewall.reload` and `livewall.pause` to the copies (their hidden windows are class `livewall_screen`, titled with the screen id), starts a copy again if it stops while still wanted (3 times a minute at most), and stops them on exit.
- Order under the icons (24H2 layout): one-screen windows first (marked with the window property `livewall.one_screen`), then the engine's window (`desktop_keep_order`). Web pages follow the same rule; their area goes to `-web` as `x,y,w,h` (`,1` for one screen) or `-`.
- "Covered" is checked per screen the window shows: the engine pauses when each of its screens is covered, a copy when its own is.
- Settings: a screen picker at the right of the filter bar (only with two or more screens). A card click applies to the chosen screen; "All screens" (and the tray menu) clears every screen's own wallpaper. If every connected screen would have its own, one of them becomes `current`, so the engine always has something to show.
- `-bootstill` (the sign-in picture) still shows `current` on every screen; the copies start a moment after the engine.

## Engine loop

`MsgWaitForMultipleObjectsEx` waits on a high-resolution waitable timer, and the timer is armed only while something animates. A still image draws once, and then the engine just sleeps.

- **Frame tick** (`fps` from the config; 60 for video, which presents only when a new frame arrives, and no more often than the `fps` cap, through `source_fps`) → `render()`.
- **Poll** (500 ms, coalescable timer): attach or re-attach to the desktop, fix the z-order, check whether the desktop is covered, resize, check the source for failure, update the fps counter.
- **Pause reasons** (any one stops the frame timer and video playback):
  - user pause;
  - desktop fully covered;
  - session locked;
  - display off;
  - on battery.
  The last frame stays on screen.
- **Memory:**
  - 5 s after drawing starts, the working set is handed back once (`trim_memory`). Most of a fresh device's memory is only touched during setup; the per-frame set is ~2–3 MB.
  - 2 s after drawing stops, it is handed back again, and again every 60 s while idle.
  - After 10 s, a source with `park()` (video) frees its decoder. On resume it reopens at the same position.
- **Still pictures** never get a device: `still.c` hands them to Windows (`IDesktopWallpaper`, with a dimmed copy when brightness < 100%). The engine then keeps only its tray icon. If Windows refuses, the engine draws the picture itself.
- **Device loss / GPU switch** → `recover()` rebuilds the device and reopens the source.
- **No GPU driver** (some virtual machines, a missing or broken driver) → `gfx_init` falls back to Direct3D's CPU renderer (WARP). `gfx.software` is set (also for the "Microsoft Basic Render Driver"), and Auto resolution then aims at 640×360 instead of the screen's size. Build with `-DLW_FORCE_WARP=1` to test it on a normal PC. Other test builds: `-DLW_TEST_NO_GALLERY=1` (the gallery never answers, as when offline), `-DLW_TEST_LOCAL_GALLERY=1` (reads the gallery from `http://127.0.0.1:8765/`, a test copy of the site), `-DLW_TEST_LIGHT=1` (light theme in Settings), `-DLW_TEST_DROP=1` (Settings fakes a drop of the files in the `LW_DROP` variable, separated by `|`), `-DLW_TEST_LOST=1` (the engine pretends the graphics card was reset every 90 frames) and `-DLW_TEST_KEY=<128 hex>` (also trust this public key for the gallery list; for a throwaway key from `sign.ps1 -NewKey -KeyName <test name> -NoPassword`). From a shell, `set CL=/DLW_TEST_LIGHT=1` before `build.bat`.
- The process runs at BELOW_NORMAL priority with EcoQoS (power throttling) on, from the moment the wallpaper is first on the desktop. Before that (at sign-in) it runs at normal priority and checks for the desktop every 100 ms instead of 500 ms, for at most 60 s, so a busy sign-in doesn't hold it back. The log line "on the desktop N ms after start" shows where the start-up time went.

## Rendering

- One swap chain covers the whole virtual desktop: FLIP_DISCARD with `DXGI_SCALING_STRETCH`.
- Shader resolution is chosen from the display by default (`resolution=0`, Auto): 1:1 on any screen (since 2026-12-24; before that 1/2 or less above 2560×1600 pixels in total, which looked blurry on 4K and on two 1080p monitors). The speed guard steps down a shader that is too heavy. On Linux, which has no guard, a shader that isn't built in keeps the old limit. Full (`1`) and Half (`2`) can be picked in settings.
- Video and images ignore the shader resolution setting. A video that the fit mode would stretch up (smaller than the screen) asks for a back buffer at its own size with `gfx_content_size`, and DWM stretches it. `TransferVideoFrame` then only converts colours, and every frame is presented at the smaller size. `v_close` forgets the size, and the next `gfx_resize` goes back to the window size.
- `FrameConsts` (64 bytes) carries:
  - resolution;
  - `phase` (loops every 120 s) and `time`;
  - mouse, click and click age;
  - dim;
  - the fit transform.
- Brightness: shaders, pictures and GIFs multiply their colour by `1 − dim` as they draw (`source_dim`, set from the config). Only video, which is copied rather than drawn, gets a second fullscreen pass with blend `dst × (1 − a)`; `gfx_dim` skips it when the frame was drawn already dimmed.
- Fit (cover/contain/stretch) is a uv scale and offset computed by `gfx_fit`.

## Start at sign-in

`autostart.c` registers a Task Scheduler task named `livewall`:
- logon trigger for the current user;
- least privilege and interactive token;
- no time limit;
- allowed on battery;
- priority 4.

Logon tasks start before Explorer runs its staggered Run-key and Startup-folder apps, so the wallpaper appears early. The engine waits in state *Waiting for desktop* until Explorer's `Progman` window exists.
The task runs `livewall.exe -startup`. With `-startup` the engine never opens a window, not even on a first run, and a second copy started that way exits silently. Without it (the user opening the exe), a first run opens settings and a second copy opens settings too.

The config stores the full task command (`autostart_exe`). If it differs from "<this exe> -startup" (the exe moved, or the task predates `-startup`), the next start re-registers the task.

## Lock screen (screen saver, since 2026-11-20)

livewall never draws its own lock screen and never checks passwords. It plugs into what Windows already has:

- **Screen saver.** Turning on *Show when idle* copies the exe to `%LOCALAPPDATA%\livewall\livewall.scr` and sets `SCRNSAVE.EXE`, the timeout and `ScreenSaverIsSecure` ("Ask for password") in `HKCU\Control Panel\Desktop` through `SystemParametersInfo`. Windows starts it when the PC is idle. When it closes and *Ask for password* is on, Windows locks the PC and its own sign-in screen asks for the password. *Ask for password* is on by default.
- **These settings live in Windows, not `config.ini`**, because Windows is what reads them. The settings window reads them back every time it is activated, so changes made in Windows' own Screen Saver Settings show up.
- The `.scr` is a copy (Windows needs a fixed path). The engine refreshes it at start if it differs from the running exe (size or date), so updates reach it.
- **Which wallpaper:** `[lockscreen] wallpaper=` in `config.ini`, empty for "same as desktop".
- **Several monitors:** one window covers them all and follows monitor changes. With "same as desktop", each screen that has a wallpaper of its own gets a disabled child window, in which the saver starts itself as Windows' preview does (`/p <window> "<screen id>"`); input passes through to the main window, and the copy ends with its window.
- **Matching lock screen picture** (optional, `match_picture=1`): the settings window renders the lock wallpaper at screen size to `%APPDATA%\livewall\lockscreen.png` and hands it to `Windows.System.UserProfile.LockScreen.SetImageFileAsync` (WinRT ABI from C++, no C++/WinRT). So the screen saver and the sign-in screen behind it look alike.
- The saver draws like the engine: the same sources, speed, brightness and frame cap; one still frame on battery when *Pause on battery* is on; no frames while the display is off. It trims its memory once after 5 s (35 MB to 2.5 MB). Any key, click, or mouse movement over 10 px ends it (movement in the first 0.6 s is ignored).
- The engine needs nothing special: the saver's topmost full-screen window covers the desktop, so the engine pauses as it does for any full-screen app.
- **Lock shortcut, Ctrl+Alt+L** (`[lockscreen] shortcut=1`, default on): the engine holds it with `RegisterHotKey` (no keyboard hook, no polling). `lock_now()` sends `WM_SYSCOMMAND / SC_SCREENSAVE` to the desktop window, so Windows starts its configured screen saver exactly as after the idle time and stays in charge of locking when it ends. Every 100 ms `lock_check()` looks for the running `livewall.scr` process (Toolhelp snapshot; the saver window can't be found from the engine's desktop when Windows starts it); if it doesn't show up within 5 s, it calls `LockWorkStation()`. **Windows does the locking itself:** a password-protected screen saver that Windows starts runs on Windows' own locked screen-saver desktop, and when it ends Windows goes straight to the lock screen, with no desktop in between. The only gap is Windows' grace period (`ScreenSaverGracePeriod` in HKLM `...\Winlogon`, 5 s when unset): a screen saver that ends sooner returns to the desktop with no password. So the shortcut sets a named event (`Local\livewall_lock_shortcut`); the saver reads and clears it when it starts, and if input comes during the grace period (plus 0.5 s), it keeps playing until the grace period is over and only then closes. As a backup, a thread-pool wait (`RegisterWaitForSingleObject`) on the saver process checks 2 s after it ends whether Windows has locked (by comparing the count of `WTS_SESSION_LOCK` events the engine has seen, so a quick Windows Hello unlock is never undone) and calls `LockWorkStation()` if not. Tried and dropped: the saver calling `LockWorkStation()` itself on the click. Windows then takes 1–2 s and shows the desktop on the way, whether the saver closes at once, stays frozen, or fades to black. Started any other way (idle, Preview), the saver closes at once on input, as Windows expects. If livewall is not the screen saver, or *Ask for password* is off, the shortcut calls `LockWorkStation()` at once. So the shortcut always ends in a locked PC. The saver ignores key repeats and keys in its first 0.6 s, so the held Ctrl and Alt don't close it.
- **Ask for PIN right away** (only shown with the screen saver and *Ask for password* on): sets `ScreenSaverGracePeriod` to 0, so Windows asks for the PIN on any input. It is a machine-wide value, so the settings window runs `reg.exe` with the `runas` verb (UAC); livewall itself never runs elevated. Before the first change it stores Windows' value in `[lockscreen] grace_before=` (`-` = not set). That value is put back when the switch is turned off, when the screen saver or its password is turned off, and on **Exit** from the tray: the engine re-reads config.ini and starts `livewall.exe -put-back-grace`, a separate process that asks for admin rights (the engine doesn't load the shell). `-quit` (updates, rebuilds) leaves it alone. If the admin prompt is cancelled, `grace_before` stays, so it can still be put back later. While the grace period is not 0, the Lock screen tab shows a warning in the accent color.
- Windows+L can't be taken over: it is handled by Windows itself, and the only way around that (turning off Windows' own lock and catching the keys) would weaken the PC's lock, so it is not done.

## Linux (`linux/`, since 2026-11-20)

A separate, small C program (~245 KB) with the same ideas as the Windows engine, `livewall-scene`, which plays Steam scenes in C, `livewall-web`, one for web pages and the scenes `livewall-scene` can't show yet, and `livewall-settings`, the Settings window. From `src/` they use the page scripts (`page_js.h`), the sound analysis (`spectrum.c`) and the scene player (`scene/`); the rest is only the same config format and shaders.

| File | Responsibility |
|---|---|
| `main.c` | Commands (`-set`, `-list`, `-quit`, `-pause`, `-snapshot`, `-lock`, `-change`, `-pause-apps`, `-screens`, `-updates`…), the engine loop (`poll()` on the display, a timerfd for frames, a signalfd, libmpv's wake-up eventfd), EGL setup, battery check, XDG autostart entry, rotation, the screen copies, the `-update` check (curl or wget, then `notify-send`) |
| `apps.c` | Pause for apps: the program of the window in front (X11 `_NET_WM_PID`, Sway `GET_TREE`, Hyprland `j/activewindow`) |
| `config.c` | `~/.config/livewall/config.ini` (same sections and keys as Windows; `autostart` instead of `start_with_windows`). Written atomically (temp file + rename); every change is load, change, save under an `flock` on `config.lock`, so the engine (rotation, version check) and a command never lose each other's change |
| `gl.c` | OpenGL ES 2.0: builds shaders as `prelude.glsl` + body + `epilogue.glsl`; Shadertoy-style custom files get a small adapter (`.hlsl` ones the HLSL names, and casts turned into calls, `hlsl_casts`). Lower resolution renders into a texture that is then stretched. Brightness is a black quad with alpha |
| `media.c` | Videos, GIFs and pictures, the engine's side: opens the file, starts `livewall -decode` (through `frames.c`) and draws the newest frame fitted (`tex_draw` in gl.c). Frames from before the last seek are given back unseen. A still picture's helper ends once its frame is here. libmpv is never loaded into the engine |
| `frames.c/.h` | The engine's side of any helper: starts the program with only its file (fd 3) and a `SOCK_SEQPACKET` socket (fd 4), imports the frame buffers it sends (dma-bufs through `EGL_EXT_image_dma_buf_import`, or a shared memory block copied into one texture; the block must be sealed against shrinking) and keeps the newest. It trusts nothing it is told: sizes, indexes and repeats are checked, at most 64 messages at a time are taken and 200 log lines |
| `helper.c/.h` | The helpers' own side: the lock-in (below, with `decoder.c`), the messages (`DecMsg`) and the 3 frame buffers |
| `scene.c` | Steam scenes, the engine's side, the twin of `src_scene.c`: one `livewall-scene` for each size of screen, one frame asked ahead, settings and *Ultra* live, the sound the PC plays while a scene that hears it is seen. What the C player can't show goes to `page.c`; the answer and the compiled shaders are kept in `~/.cache/livewall/scenes`. For a scene that shows the playing song, with that switch on, it starts `livewall-playing` and passes its news on to every copy |
| `songhelp.c` | `livewall-playing` (31 KB): tells `scene.c` the playing song over the helpers' socket, each change as a file in memory. A program of its own because `playing.c` needs GLib, which the engine doesn't load. Without it scenes play, but show no song |
| `scenehelp.c` | `livewall-scene`: `src/native` with OpenGL ES 3, locked in like the video helper. Draws only when asked. `scenebase.S` (made by the Makefile) puts the shared scene files inside |
| `egl.c` | EGL setup, for every program that draws |
| `decoder.c` | The helper (`livewall -decode`). Locks itself in first: Landlock (read-only system folders, `/dev`, a few `/proc` files; network and signals from Landlock 4 and 6), a seccomp blocklist (exec, `socket`, new processes, ptrace and kernel features), `RLIMIT_DATA` 1.5 GB, no new privileges, ends with its parent. Then libmpv (`fd://3`, `keepaspect=no`) on a surfaceless EGL context, drawing into 3 frame buffers at the video's size made smaller to just cover the largest area drawn (`DEC_SIZE`). Buffers go out as dma-bufs (`EGL_MESA_image_dma_buf_export`) or, where the driver can't (or the engine can't import them), a `memfd` it reads each frame back into. It writes no log: lines go to the engine (`DEC_LOG`) |
| `wayland.c` | One wlr-layer-shell surface per monitor on the *background* layer, on the monitors `screen_wanted()` names (by `wl_output` v4 name). Draws only after the compositor's frame callback, so it stops by itself when hidden |
| `clock.c` | The desktop clock: a surface of its own (Wayland's *bottom* layer; on X11 a see-through window, or drawn into the wallpaper where there is no compositor). Styles with text are drawn once a minute by a short-lived copy of livewall (`-clock-draw`), so fonts never load into the engine |
| `clocktext.c` | The clock's text through Pango and Cairo, loaded with `dlopen`; for that copy and for Settings |
| `x11.c` | One `_NET_WM_WINDOW_TYPE_DESKTOP` window over the box around the wanted monitors (XRandR 1.5 `XRRGetMonitors`, loaded with `dlopen`), kept below. "Covered" = the active window is fullscreen or maximized |
| `png.c` | Tiny PNG writer for `-snapshot` |
| `import.c` | Wallpaper Engine (`project.json`) and Lively (`LivelyInfo.json`) packages, as a folder or a `.zip`, turned into the video, GIF or picture they show (Windows' `import.c` rules) |
| `json.c` | The small JSON reader for package descriptions and page settings |
| `props.c` | A page's own settings: reads them, shows and changes them for `-page`, and gives the page the user's values. Kept in `[page.<hash>]` as on Windows |
| `page.c` | Web pages and scenes, the engine's side: starts `livewall-web -show <page>` with a `SOCK_SEQPACKET` socket as fd 3 and starts it again if it stops (3 times a minute at most) |
| `web.c` | `livewall-web`, the page's side (below) |
| `playing.c` | `livewall-web` and `livewall-playing`: what another app is playing, for scenes that show it. Listens to the players on D-Bus (MPRIS) while such a scene is on screen, plays and `[scene] media` is on; nothing is asked on a timer (a song's position is asked at a change and counted on from there). It alone may reach the session's D-Bus (`playing_keep_bus`), so WebKit can't announce the wallpaper as a player |
| `sound.c` | `livewall-web` only: the sound the PC plays, from PulseAudio or PipeWire (`libpulse-simple`, loaded when needed), on a thread of its own, into `spectrum_feed` |
| `player.sh` | Build only: puts the scene player's files inside `livewall-web` |
| `ctl.c` | What the engine, the commands and Settings share: the lock file (process id; the state on line 2: running, paused, covered, battery, app, error; frames a second and the drawing size on line 3), signals, the startup entry, finding the other livewall programs, running a program and reading its output |
| `tray.c` | The icon in the panel's tray and its menu (below) |
| `kwin.c` | KDE Plasma on Wayland: which screens are covered and which window is in front, told by a small script it loads into KWin; `kwin_hides()`, `kwin_pid()` |
| `bus.c`, `bus.h` | libdbus loaded at runtime, for `tray.c` and `kwin.c`; each has its own connection |
| `settings.c` | `livewall-settings`, the Settings window (below) |
| `gallery.c` | `livewall-settings` only: the community gallery, with the rules of `src/gallery.c` |
| `crash.c` | Crash reports: `crash_watch()` (a signal handler on its own stack, set first thing in the engine, a screen's copy and the lock screen part), the `-crash` helper (report, notification, start again) and `-report` |

- The shaders live in `shaders/glsl/` and are GLSL ES 1.00 twins of `src/shaders/*.hlsl`. `pos` is in pixels with y down, like Direct3D, so the two versions match line for line. Android and macOS will use the same files.
- Commands talk to the running engine with signals: they write `config.ini` and send `SIGHUP` (reload), `SIGUSR1` (pause), `SIGUSR2` (resume) or `SIGTERM` (quit). The pid file is `$XDG_RUNTIME_DIR/livewall.pid`, held with `flock`.
- **Lock screen** (since 2026-11-22). livewall never checks a password. `-lock` runs `swaylock-plugin --command '<livewall> -lockbg'` when that locker is installed: swaylock-plugin locks the session with the Wayland lock protocol and runs `-lockbg` inside its own small Wayland server as the background. `-lockbg` is the normal engine with the `[lockscreen] wallpaper` (same key as Windows; empty = the desktop's), no pid file and no autostart, Wayland only, and it exits when the locker closes its server on unlock. Without swaylock-plugin, `-lock` runs `loginctl lock-session` (the desktop's own locker). `-lock-picture` renders a still of the lock wallpaper for lockers that take a picture.
- **A wallpaper per screen** (since 2026-12-14), the Windows design: `[screens]` `id<n>`/`wall<n>` with the connector name (`DP-1`) as the id. The engine draws `current` on the other screens and starts `livewall -screen <id> <paused>` for each connected screen with its own (by the exe's real path, so `ps`/`pkill` see "livewall"); a copy draws only its screen, ends with the engine (`PR_SET_PDEATHSIG`), when its screen goes, or when the screen has no wallpaper of its own any more. The engine forwards `SIGHUP`/`SIGUSR1`/`SIGUSR2` to the copies, starts a copy again if it stops (3 times a minute at most), and reaps children with `waitpid` on its 0.5 s poll. One process per video also keeps `media.c`'s single libmpv player as it is. On X11 the copy's window is mapped after the engine's, so it is above it when the engine's box covers its screen (a middle screen of three).
- **Web pages and scenes** (since 2026-12-22). `livewall-web` is a GTK 3 and WebKitGTK program, so `livewall` stays small and starts without WebKitGTK; if the libraries are missing the loader ends it with 127 and the command says what to install.
  - *Messages*, one line each: to the page `pause 0|1`, `reload` (it reads `config.ini` itself), `screens <names>` (none, or `*`: all); from it `shown`. The engine then drops its own surfaces (`page_shown`), and when the wallpaper changes the old page stays until the new wallpaper has drawn.
  - *Windows*: one per screen, layer-shell background on Wayland, a desktop-type window on X11. GTK 3 doesn't give the Wayland screen names, so `web.c` binds `wl_output` v4 on GTK's own connection.
  - *Files*: `lwpage://wallpaper/` (the page's folder, links out of it refused), `lwfile://picked/` (only files picked for its settings), `lwplayer://` and `lwfonts://` (scenes). WebKitGTK can't play a video from such an address, so `PAGE_JS_MEDIA` gives it to the page as a blob.
  - *Offline*: a WebKit content filter refuses `http`, `ws` and `ftp`, and the browser's proxy is a port nothing listens on. The page loads only once the filter is in place. Pages allowed online keep their storage apart (`web-online`).
  - *Pausing*: the page's processes are stopped (`SIGSTOP`), so nothing runs and the last picture stays. Wayland doesn't say when a window is covered; an unanswered frame request for a second means it is.
  - *Not answering*: asked every 10 s; after 30 s without an answer its processes are killed and the engine starts it again.
- **Settings window** (since 2026-12-22). `livewall-settings` is a GTK 3 program with the layout and words of the Windows one, so the engine never loads a UI library and nothing stays in memory once it is closed. GTK 3 because `livewall-web` already needs it.
  - *Changes* go the way the commands go: load, change and save `config.ini` under the lock, then `SIGHUP`. It watches the file, so a command or the engine changing it shows at once.
  - *What the engine is doing* is line 2 of its lock file, read once a second. Settings then also sends `SIGURG`, which asks the engine to write how many frames it drew since the last time (line 3); nobody asks while Settings is closed, so nothing is written then. Why a shader can't be shown comes from `livewall -check`, run once per version of the file. Memory is what livewall and the programs it started use, shared memory counted once (`Pss`).
  - *Pictures* are drawn by `livewall -snapshot`, one at a time, and kept in `~/.cache/livewall/thumbnails` under a name made from the file's path, time and size. Web pages and scenes show their package's own preview.
  - *Adding* looks into folders and archives on a worker thread (one level down in a folder of wallpapers), then asks once per batch about web pages and scenes.
  - *Gallery:* the list's signature is checked with GnuTLS, loaded when Community is opened; without it only the gallery is off.
  - *Menu entry:* if no package installed one, it writes `~/.local/share/applications/livewall-settings.desktop` for the folder it runs from. `TryExec` hides the entry once that folder is gone.
  - Tests: `LW_TEST_OPEN=1` prints addresses instead of opening them; `-DLW_GALLERY_URL` and `-DLW_GALLERY_KEY` point a build at a gallery on this PC.
- **Tray icon** (since 2026-12-22, `tray.c`). Part of the engine, as on Windows. It speaks StatusNotifierItem and `com.canonical.dbusmenu` through `libdbus-1.so.3`, loaded at runtime; the connection's file descriptor is one more in the engine's `poll()`, so nothing is asked on a timer. The panel draws the menu itself, so an open menu can't stop the wallpaper.
  - The icon is announced to `org.kde.StatusNotifierWatcher` at start and again whenever that name gets a new owner (a panel that starts late or again). No session bus, no library or no tray: no icon, and nothing else changes. It never starts a bus.
  - A choice changes `config.ini` under the lock and signals the engine itself, like the commands. Settings opens as a program that isn't the engine's child, so its memory isn't counted as the wallpaper's.
  - Wallpapers in the menu are numbered by a hash of their path, so a menu that is open while the list changes can't pick another one. The panel is told of a change only when something in the menu changed.
- When the Wayland connection closes (the desktop or the locker went away), `dispatch` returns false and the engine exits instead of polling a dead connection.
- `make -C linux` needs the dev packages listed in `docs/LINUX.md`. The layer-shell protocol XML is kept in `linux/protocols/` (from the wlroots project, permissive license).

## Windows' own wallpaper (since 2026-11-23)

Windows draws its own wallpaper from sign-in until the engine's window is on the desktop (about 3 s after a power-on). livewall makes that the first frame of the live wallpaper, so nothing changes when the engine takes over: it starts on that same frame (shaders at time 0, videos and GIFs at their first frame).

- `engine.c` `boot_sync()` runs once the wallpaper is first on the desktop, after a wallpaper or setting change, and after a display change. With *Start with Windows* on and an animated wallpaper, it compares `[desktop] boot_for` with what the picture should be made from (file, fit, brightness, desktop size) and checks that Windows still shows `[desktop] ours`. If either differs, a 3 s timer starts `-bootstill`, so quick changes make one picture. The rendering happens there, not in the engine.
- `-bootstill` alternates `livewall_boot_a.png` and `_b.png` in `%APPDATA%\livewall` (so Windows' "Recent images" list gets at most two of them), with brightness applied on the CPU.
- `deskwall_set()` (also used for still pictures by `still.c`) first saves what Windows shows, unless it is livewall's own last picture. A background the user picked while livewall ran becomes the saved one. livewall's own pictures (`livewall_boot_*`, `livewall_still_*`) are never saved as the user's.
- Put back (`deskwall_restore()`): tray **Exit**, **Stop** in Settings (WM_CLOSE with wParam `ENGINE_STOP_BY_USER`), and turning *Start with Windows* off while an animated wallpaper is shown. Nothing is put back on `-quit` (updates, rebuilds) or at shutdown. If Windows no longer shows livewall's picture, the user changed it, and it is left alone. The same picture on every monitor is put back for all monitors at once, as Windows' Settings does.
- Windows Spotlight can't be turned back on by any documented call, so a Spotlight desktop is never replaced by the sign-in picture.
