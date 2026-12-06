# Status

Last updated: 2026-12-06

## Done and verified on the user's PC (Windows 11 25H2, hybrid Intel + NVIDIA)

- [x] Wallpaper renders behind the desktop icons (24H2+ layout). The user confirmed it visually in v1.
- [x] Five built-in shaders: Aurora, Dunes, Night Sky, Ripples (interactive), Glow Grid (interactive). Each checked with `-snapshot`.
- [x] Custom HLSL shaders (Shadertoy-style `mainImage`): `examples/plasma.hlsl` compiles and renders.
- [x] Still images (PNG), animated GIF and MP4 video: each renders correctly through `-snapshot`, using generated test files.
- [x] Settings window:
  - library grid with real thumbnails for every type, and filters;
  - inspector: status, Pause/Stop, speed, brightness, toggles, FPS cap, quality/fit;
  - footer telemetry.
  - Follows dark mode and the Windows accent color.
- [x] Clicking a card writes `config.ini` and the engine switches (`livewall.reload`).
- [x] Start at sign-in: Task Scheduler logon task `livewall` registered on first run (`schtasks /Query /TN livewall` → Ready).
- [x] Engine cost measured (see FINDINGS.md): ~3 MB / ~0.1% CPU for shaders while drawing (14 MB before the 2026-11-20 trim work); 0 GPU when covered.
- [x] Memory while drawing (2026-11-20): one trim 5 s after drawing starts takes shaders from 14.5 to ~3 MB, steady over 3 minutes, ~1 page fault/s. Video in real-time mode is 14 MB instead of 36 at the same 29–30 fps. `tools/wsdetail.ps1` shows where memory goes.
- [x] Software rendering fallback (2026-11-20, forced with `-DLW_FORCE_WARP=1`). Shaders, GIF and MP4 all run on it. Snapshots of the shader and the video are correct, and both hold 29 fps live. A shader at Auto (640×360) costs ~2.6% of 24 threads (~60% of one core) and 0.7 MB; video costs ~0.6% CPU.
- [x] Settings window memory (2026-11-20): ~19 MB while building thumbnails, then ~3–4 MB while open (was ~18 MB the whole time). The window still draws and clicks correctly after the trim (captured and clicked).
- [x] `-quit` waits for the engine to exit, so stop-then-start works in scripts.
- [x] Idle memory (2026-11-20):
  - paused shader **0.3 MB**;
  - paused video **1.2 MB**: the decoder is freed after 10 s and playback resumes at the same position (verified);
  - still picture **0.5 MB**: handed to Windows' own wallpaper, with brightness applied through a dimmed copy (verified).
- [x] If Windows refuses a picture, livewall falls back to drawing it itself (seen in testing).

- [x] Public release v0.1.0 on GitHub (2026-11-20), with the zip attached; a fresh download matched the local build.
- [x] Shader resolution **Auto** (default), Full or Half (2026-11-20):
  - Auto renders 1:1 on this 1920×1080 screen, measured at ~100 ms/s GPU vs ~27 at half.
  - The settings switch saves `resolution=` and removes the old `scale=` key; both directions were clicked and checked.
  - Released in v0.1.1.
- [x] Animated preview in the README (`docs/images/preview.gif`, 2026-11-20): five built-ins at 2× speed, made from `-snapshot` frames. An MP4 version for posts is made the same way (not in the repo).
- [x] `livewall.exe` carries version info (product name `livewall`, version from `src/version.h`).
- [x] Community tab in Settings (2026-11-22, `gallery.c`): lists the gallery from GitHub Pages with previews; one click downloads, checks the SHA-256 and applies. Verified with Settings using the real `%APPDATA%`: listing; install to the desktop (file saved under `gallery\soft-waves\`, the engine showed it, green dot); install from the Lock screen tab (sets only the lock wallpaper); "Couldn't reach the gallery" plus Try again (test build with `-DLW_TEST_NO_GALLERY=1`, both attempts logged). A thumbnail that failed before its file was installed is rebuilt after the install. In 0.3.0.
- [x] Gallery web page and likes (2026-11-22, in the gallery repo: `web/`, `tools/likes.ps1`): a page that lists the gallery from the same index.json (search, type filter, most liked or by name, a details window with download and "View the code", a link per wallpaper as `#w/<id>`). It loads nothing from other sites (strict Content-Security-Policy), and shows list text as plain text only: a hostile entry in a test list ran no code and its outside links were dropped. Checked at desktop and phone width, dark and light, from a local server. Likes are upvotes on one Discussions post per wallpaper; the publish job makes the posts and writes `likes` into index.json every 6 hours. livewall's Community tab sorts by likes and shows "♥ N" (checked with a test build reading a local copy). On GitHub (2026-11-22): Discussions turned on with an open-ended "Wallpapers" category; a publish run made one post per wallpaper (as github-actions), wrote `likes` and `discussion` into the live index.json, and kept the signed files unchanged. Not yet seen: a real upvote showing up as a like, and the web page on Pages checked by eye.
- [x] Gallery checks with a video (2026-11-22, run locally: `prepare.sh` in WSL with a stand-in for ClamAV, then `check.ps1` and `build-index.ps1`): ffmpeg's copy drops the sound track, the title and the GPS location; the check passes it as a video; index.json lists it, and the published file is the rebuilt copy.
- [x] Video previews no longer use the first frame (2026-11-22): `-snapshot`, `-check` and the "Same picture on lock screen" picture jump to the requested time, or a third of the way into shorter videos. Before, a video that fades in from black was judged blank by `-check`, so the gallery would have refused it; now a 12 s fade-in is pictured at 4 s and passes.
- [x] Custom shader errors in Settings (2026-11-22): the footer says why the chosen `.hlsl` can't be shown, e.g. "broken.hlsl can't be shown: line 3: undeclared identifier 'wobble'", that it has no mainImage function, or that the file is missing. Settings compiles the file itself (once per file, and again when the window is brought back), so it shows even while the engine is paused. Checked with three broken files.
- [x] Light theme of the settings window (2026-11-22, test build with `-DLW_TEST_LIGHT=1`): the library, Community and Lock screen views were captured and look right.
- [x] Safety review (2026-11-22): threats, what livewall does and what is still open are written up in [SAFETY.md](SAFETY.md). Fixes from it:
  - DLLs and `reg.exe` only from System32: 7 of 8 fake DLLs placed next to the exe were loaded before; after the fix none of 9 are, and videos, pictures and custom shaders still work.
  - Memory handed back after a switch: shader after a video 18.1 MB → 1.1 MB working set.
  - A wallpaper that makes Windows reset the graphics card twice within 2 minutes is replaced by a built-in until livewall restarts. Checked with a test build that fakes the reset (`-DLW_TEST_LOST=1`); a real reset was not caused on purpose.
  - Speed guard for shaders: the engine times each shader frame on the graphics card. It uses timestamp queries and reads them a few frames later, so nothing waits.
    - A shader that keeps the card more than 50% busy for 5 seconds in a row is lowered in steps: half resolution, then also 15 fps, then quarter resolution.
    - The Settings footer then says so in amber: "lowered: this shader is heavy for your graphics card". The level resets when another wallpaper is chosen.
    - Checked with made-up test shaders. One at 27% busy was left alone. One at 98% busy (16 fps) went to half resolution and settled at 46% busy, 28 fps.
    - Built-ins cost far less: Aurora takes 0.06 ms per frame.
  - Drag and drop onto Settings adds files to the library (a folder and a `.txt` were skipped, a shader and a video added). Checked with a test build that fakes the drop (`-DLW_TEST_DROP=1`); **not yet dragged by hand** from File Explorer.
- [x] Cheaper video drawing (2026-11-22). Checked with generated test videos on the 1920×1080 screen, old build against new, two runs each:
  - A video smaller than the screen gets a buffer at its own size, and Windows stretches it, as with half-resolution shaders. A 720p video draws into 1280×720, and the drawing time on the graphics card falls from 133–135 to 79–85 ms per second.
  - Videos follow the frame cap. A 60 fps video with the cap at 30 now shows 29 fps instead of 59, and its drawing time falls from 87–94 to 39 ms per second.
  - Decoding costs the same as before; the file decides that.
  - Buffer sizes checked for every fit mode: 720p is 1280×720 in all three. A 4:3 640×480 video is 640×360 when it fills the screen and 853×480 with black bars. Going back to a shader returns to 1920×1080, and `-snapshot` of a video still works.
  - Not yet looked at on the real desktop by eye. Windows' stretch is a simple one, so a small video may look a little softer than before.
- [x] Videos decoded in a sandboxed helper process (2026-11-22): `livewall.exe -decode`, see ARCHITECTURE.md and SAFETY.md. Checked with generated test videos:
  - The helper's token: AppContainer, low integrity, no capabilities, in a job.
  - A test build (`-DLW_TEST_SANDBOX=1`) has the helper try to read livewall's config.ini, list the Documents folder and connect to 1.1.1.1:443. All three were refused (5, 5, 10013).
  - 1080p, 720p, 4:3, 4K 30 and 4K 60 fps all play. The fit modes give the same buffer sizes as before. `-snapshot` gives the same picture byte for byte. `-check` passes a 4K video and fails a broken file.
  - Paused for 13 s, the helper is closed and the engine is at 0.2 MB. On resume a new helper starts and playback goes on.
  - A broken `.mp4` is reported ("broken.mp4 failed while playing (0xC00D36C4)") and a built-in is shown instead.
  - Costs: about the same graphics card time as decoding in the engine, and less memory (numbers in FINDINGS.md).
  - **Not yet checked:** the screen saver with a video; the gallery's `-check` on GitHub's Windows machines (it will run on the next gallery change); whether playback resumes at the exact same point after a park (it is asked to); AV1, which comes from the Store and may not load inside the sandbox (HEVC from the Store did, on this machine).
  - Correction (2026-11-23): files with B-frames, which almost every encoder makes, gave a white `-snapshot` (the test videos above had none). Fixed with the change below; playing was not affected.
- [x] Brightness below 100% applied inside the shaders, pictures and GIFs instead of a second pass (2026-11-23): about 12 ms less graphics time per second on the Intel chip at 60%. Full-brightness pictures unchanged to the byte; video still uses the pass. Not yet looked at by eye on the desktop, and the screen saver path not run.
- [x] Sign-in picture and putting the user's background back (2026-11-23, `deskwall.c`, `-bootstill`). With *Start with Windows* on, Windows' own wallpaper becomes the first frame of the live wallpaper, so sign-in shows the right picture before the engine starts. Checked on this PC with Soft Waves at 1920×1080 (log and Windows' `IDesktopWallpaper::GetWallpaper` after each step):
  - start: the user's Home.png saved, `livewall_boot_a.png` set; a restart with `-quit` makes no new picture and keeps it;
  - **Stop** in Settings (posted as the engine gets it): Home.png back, `[desktop]` cleared;
  - *Start with Windows* off: Home.png back while the shader keeps playing; on again: the picture set again 3 s later;
  - a background picked in Windows while livewall runs: it becomes the saved one, the sign-in picture is set again (`_b`), and Stop puts that picture back, not Home.png;
  - engine memory after its usual trim: 2.5 MB working set, as before.
  - **Not yet checked:** a real power-on (that the picture and the first live frame look the same by eye); videos and GIFs (only a shader was used); the tray **Exit** item (same code as Stop); slideshows, solid colours and several monitors (written, never run); the Spotlight check (registry values, not documented by Microsoft: Spotlight never on here).
- [x] Video helper rewritten on the source reader (2026-11-23), the media engine kept as a fallback. Checked with generated test videos, old player forced by a test build:
  - Graphics memory about halves: 4K 60 fps 292 → 147 MB on the NVIDIA card; 1080p 84 → 48 MB; on the Intel chip (`integrated_gpu=1`) 4K 343 → 178 MB of RAM. CPU at 720p 1.85% → 0.49%. Commit is higher (4K 160 → ~250 MB, barely touched). Numbers in FINDINGS.md.
  - Same picture as the old player for turned phone videos (90/180/270°), non-square pixels, full-range colour, 10-bit HEVC and VP9 WebM; better colours for standard-definition BT.601 files.
  - Loops without a hitch (30 fps through two loop points), pause / park / resume, broken file, 4:3 fit modes, `-snapshot` at several times: as before.
  - Falls back to the media engine by itself on a software device (`-DLW_FORCE_WARP=1`), logged once.
  - **Not yet checked:** a file whose size changes mid-stream, interlaced video, HDR (PQ/HLG) files, playback speed other than 1, and a long run (hours) for steady memory.
- [x] Wallpapers made for Wallpaper Engine and Lively (2026-11-23, `import.c`, Settings only). A package folder, its `project.json` / `LivelyInfo.json`, or a Lively `.zip` (unpacked with Windows' own `tar.exe` to `%APPDATA%\livewall\imported\<name>`) is turned into its video, GIF, picture or web page file, which is added like any other file. Dropping Steam's whole Workshop folder (`steamapps\workshop\content\431960`, found from `HKCU\Software\Valve\Steam\SteamPath`) adds every usable item. Checked with generated packages through a test harness and a drop test build (`-DLW_TEST_DROP`, fake APPDATA): videos, GIFs, pictures, Lively zips, a nested file, a `..` escape (refused), scene and application packages (one message: "made for another app's own engine"), a missing file. The real config was not touched. **Not yet checked:** real packages from the Workshop or Lively's library (none on this PC).
- [x] Memory counter in the Settings footer (2026-11-23, `memuse.c`): "memory X · graphics Y" for the engine and every helper it started (video decoder, web page browser), as Task Manager counts them (private working set; GPU dedicated + shared from the `GPU Process Memory` counters, `pdh.dll` loaded by Settings only). Graphics figure matched Windows' own counters (44 MB for a shader).
- [x] Web page wallpapers (2026-11-23, `web.c`): `.html` files and Wallpaper Engine / Lively web packages, shown by a helper process (`livewall.exe -web`) with Microsoft Edge WebView2, loaded without Microsoft's loader DLL (FINDINGS.md). Settings asks once before adding one (memory, and that a page runs its own code and can go online). Checked with a generated page (canvas animation, script in a subfolder, `project.json` type web) through a test engine with its own APPDATA:
  - the page draws behind the icons (PrintWindow of the helper's window), scripts in subfolders load through `https://wallpaper.livewall/`;
  - covered → paused (status 7), Pause and Resume from the engine: the browser's CPU falls from ~3.8 s to ~0.1 s per 10 s; memory 98 → 78 MB a few seconds after pausing;
  - brightness 100 → 30 → 100 % applied live without restarting the page (average picture level 36.8 → 10.9 → 36.9);
  - the helper killed: started again 3 times, the 4th time within a minute shows Aurora with the error status; no browser processes are left behind;
  - switching to a built-in ends the helper and its browser processes; switching back starts it; `-quit` ends everything;
  - the engine itself stays at 1.4 MB while a page shows (no Direct3D device).
  - On screen (drop test build, fake APPDATA): dropping the page's folder asks "…Add it anyway?" with **No** as the default; No adds nothing, Yes adds its `index.html`, tagged WEB, with the shader resolution row hidden.
  - Names (2026-11-23): a package's file is shown by the package's title (`title` in `project.json`, `Title` in `LivelyInfo.json`, `import_title`), in the library, the side panel, the add question and the tray menu, but only if the package one to three folders up names that very file. Checked on screen: "Test page", "Web", "Gif" (file in a subfolder), "Ночь 夜 café" (UTF-8, also with a BOM, non-English file name), a package with no title and a stray video in a package folder keep their file names. A description saved in the PC's code page ("é" as one byte) used to swallow the letters after it; now the byte is taken as Latin-1 ("Tést"). The tray menu itself was not opened. Without a preview picture a web page's thumbnail is the default browser's file icon.
  - **Not yet checked:** a PC without WebView2 (the skip message); Explorer restarting while a page shows; real Wallpaper Engine web wallpapers (sound data is not provided, so audio visualizers stay still); the screen saver (shows a built-in instead).
- [x] Imported web pages get the settings they came with (2026-12-06, `page_properties` in `web.c`). Wallpaper Engine: `general.properties` from `project.json` go to the page's `wallpaperPropertyListener.applyUserProperties`, and the frame cap to `applyGeneralProperties({fps})`. Lively: each entry of `LivelyProperties.json` goes to `livelyPropertyListener(name, value)`. Both use the default values, after the page has loaded, as those apps do. The file is looked for beside the page and one folder up.
  - Checked with generated packages through the helper (results saved by the page in `localStorage`):
    - Wallpaper Engine: color `1 0 0`, slider 7, checkbox, combo `b` and a text with quotes, a backslash, `</script>`, a line break, `é ✓` and an attempt to break out of the string all arrived exactly; nothing in the file ran. `fps: 30` arrived. `wallpaperRegisterAudioListener` exists, so a page calling it no longer stops with an error.
    - `project.json` one folder up from the page: found.
    - Lively: slider 43, color `#C0C0C0`, checkbox, dropdown index 1, folderDropdown as `tex/a.png`, textbox; button and label skipped.
    - A broken `project.json`: the page loads as before. A page with no settings file: nothing added.
  - **Customize panel (2026-12-06, `props.c`, `settings.cpp`).** A web page with settings of its own shows "Customize ›" under "web page" in the side panel. It opens the page's settings in place of the side panel: sliders, switches, colors (Windows' color dialog), choices and Lively's folder pictures (menus), and text (a text box: Enter or a click elsewhere keeps it, Esc doesn't), with Back and Reset. Rows scroll with the mouse wheel. A changed value goes to `config.ini` `[page.<hash>]` (props.h), the engine passes the reload to the helper (`livewall.web.props`), and the page gets only what changed, without starting again (Wallpaper Engine: `applyUserProperties` with the changed ones; Lively: `livelyPropertyListener` for each).
    - Checked on screen with a test-screens engine and its own APPDATA (captured and clicked): the link, the panel, a switch, a slider drag (7 → 2), a choice from the menu, text with quotes and `é`, a color from the dialog (0, 128, 255 → `"0 0.502 1"`; Lively `#FFFF00`), a Lively folder picture (`b.png`), Reset (back to the defaults, the section removed) and scrolling through 16 sliders. The running page got each change live; with saved values, it starts with them.
    - **Found and fixed:** Windows' color dialog takes the window out of the front, and Settings re-reads the page's settings when it comes back. The first version forgot which page it was showing at that moment and saved the color under an empty path; it now only marks them to be read again.
  - **Not yet done:** sound data for audio visualizers (no audio, by design); Wallpaper Engine `file` and `directory` properties (not shown); Lively buttons (not shown); Wallpaper Engine's `condition` (rows that show only with another value; all are shown).
  - **Not yet checked:** two real screens, each with a page; a real Workshop page's settings; high-contrast themes for the text box.
  - **Not yet checked:** real Workshop and Lively gallery pages.
- [x] New version notice (2026-11-23, `update.c`): 3 minutes after start and then every 6 hours, the engine starts `livewall.exe -update`, which asks `api.github.com` for the latest release at most once a day (`[update] checked`, day number) and stores it (`[update] latest`). If it is newer than this build and not yet told (`[update] told`), the engine shows one Windows notification from its tray icon; clicking it opens the releases page. Settings shows "Get version X" next to Open folder, and has the switch *Tell me about new versions* (`[update] check`). Checked: against the real GitHub release (0.4.0, nothing shown), and with a copy built as 0.3.9 (told once, logged, a second check stayed quiet). On screen: the switch fits in the panel, "Get version 0.4.0" shows next to Open folder, and the Windows notification reads "A new version of livewall is out / Version 0.4.0 is ready. Click here to get it. You have 0.3.9." **Not yet checked:** clicking the notification.

- [x] A wallpaper per screen (2026-11-23, see ARCHITECTURE "A wallpaper per screen"). Checked with a test build that splits this 1920×1080 screen into two halves (`LW_TEST_SCREENS`), its own APPDATA:
  - Aurora on the left half and Dunes on the right, each in its own window of 960×1080; captured. The one-screen window sits right under the icons, the engine's below it.
  - Changing the right half's wallpaper reloads the copy; pause and resume reach it (status 3, then 1); a killed copy is back within 2 s; removing the screen's own wallpaper stops the copy and the engine takes the whole desktop again; stopping the engine stops the copy.
  - Web pages: a page on the right half (`-web 100 960,0,960,1080,1`) above a shader, and a page on the left half below a shader on the right.
  - Settings: the picker shows "All" and then "2"; clicking Dunes with screen 2 chosen writes only `[screens]`, with the green dot on Dunes; choosing screen 1 too makes its wallpaper the main one; "All screens" clears `[screens]` and the copy stops.
  - **Not yet checked:** two real monitors (plugging and unplugging, different scaling), the older Explorer layout, "pause when covered" with one screen covered and the other not (this PC's open windows covered both halves during the test), and the tray menu.

- [x] Installs itself (2026-11-23, `install.c`). Started from anywhere else, the engine copies itself to `%LOCALAPPDATA%\Programs\livewall`, adds a Start menu entry and an entry in Installed apps (per user, `HKCU`), and starts that copy with the same arguments. Checked with a test build (`LW_TEST_INSTALL`: its own folder, list entry `livewall_test` and shortcut name, and it leaves the real start-up task and screen saver alone), with its own APPDATA:
  - First run from a download folder: copied (228 KB), list entry with version 0.4.0, size and the uninstall command, Start menu shortcut, and the engine running from the installed copy.
  - The same file again: nothing copied, the installed engine keeps running.
  - A changed file while the installed engine runs: that engine stopped, the new file copied, the new engine started, and the old file it renamed was deleted on that start.
  - Uninstall: OK in the question, engine stopped, list entry and shortcut gone, and the program folder deleted once the last message was closed. The first version deleted the folder on a 3-second timer started before that message, so a message left open kept the folder; now the timer starts after it.
  - An open Settings window closes on an update and opens again from the new copy (2026-12-06; before, it kept running the old version's code, and opening Settings again only brought it forward: the user couldn't see *Pause for apps* after updating to 0.5.0). Checked with a test-install build, which now has its own window names and lock (`livewall_engine_itest`, `livewall_settings_itest`, `livewall.engine_itest`) so it runs beside the user's livewall: copy A installed, Settings opened from it; copy B (one byte longer) run as the update → the old Settings process ended, a new one opened from the installed copy, the engine restarted from it; run again with Settings closed → no Settings window opened. The user's engine kept running throughout.
  - `tools\measure.ps1` now finds the engine by its command line, since the process it starts hands over.
  - **Checked 2026-12-06, the real install on this PC:** the sign-in task started `build\livewall.exe -startup`, which installed version 0.4.0 into `%LOCALAPPDATA%\Programs\livewall` (same file, hash checked), moved the sign-in task to it (`schtasks /Query` shows the installed path), wrote the uninstall entry (livewall 0.4.0) and handed over; the user's video wallpaper kept playing. **Not yet checked:** Windows' Installed apps page itself (only the registry entry was read); uninstall with a settings window still open (its exe would stay behind); SmartScreen on the copied file.

- [x] Pictures and GIFs decoded in the sandbox (2026-11-23, `picdec.c`, `src_image.c`). Checked: a 4000×3000 JPEG (scaled down), a half-transparent PNG, a BMP and a 20-frame GIF give the same `-snapshot` files byte for byte as the build before; `-check` on the GIF lands on the same later frame as before (both differ from the first frame), at 149 µs per frame instead of 226 (decoding left the drawing process); the helper runs in the AppContainer (token checked) at 3.5 MB; killing a GIF's helper makes the engine log it and show Aurora. **Not yet checked:** the GIF moving on the live desktop (the display was off during the test, so the engine was paused); WebP, HEIC and AVIF pictures; the screen saver and the Settings thumbnails with a picture (same source code).

- [x] Web pages offline by default (2026-11-23, checked 2026-11-30; `web.c`, `[web] internet`, switch "Let it use the internet" in Settings for a web page). Every request outside the page's own folder gets 403, the browser is pointed at a proxy that isn't there (`WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS`, read even without the loader DLL), and WebRTC is held to that proxy by a setting written into the offline profile. Details in FINDINGS.md.
  - Test page, offline: fetch, image, CSS, font, EventSource, beacon, iframe, worker fetch and WebSockets to 127.0.0.1, the LAN address and the internet all failed, and a listener on 127.0.0.1 saw nothing. The page's own script, image, fetch and worker file loaded. With the internet allowed, the same page reached the listener 9 ways and the internet.
  - **Found and fixed:** WebRTC went around the proxy. Offline, a page still learned the PC's public address from a STUN server, because Edge ignores the `--force-webrtc-ip-handling-policy` switch. The offline profile now carries `webrtc.ip_handling_policy = disable_non_proxied_udp` (no candidates at all), and pages allowed online use a separate folder (`%LOCALAPPDATA%\livewall\web-online`) so that limit doesn't follow them.
  - Engine and Settings (test-screens build, own APPDATA, beside the real engine): the switch shows under "web page" and fits. Clicking it writes `[web] internet=1`, and the engine restarts the helper with `1` in the online folder. Clicking again goes back to `0` and the offline folder, and the old browser processes end. `-quit` leaves nothing behind.
  - **Not yet checked:** a real page that needs the internet (a weather or clock site), and DNS lookups watched at the network level (only Windows' DNS cache was checked).
- [x] **Web pages follow the frame cap (2026-12-06, branch `web-speed`; `web.c`, `engine.c`).** The engine passes Settings' frame cap (default 30) to the `-web` helper. When it is below the screen's refresh rate, a script that runs before the page's own calls the page's requestAnimationFrame callbacks at most that many times a second. Found by measuring only (`tools/webbench`), at native resolution.
  - Measured with the page as the visible desktop (the user's engine stopped), 3 interleaved rounds, medians against the main build (`tools/webbench/results-2026-12-06.csv`, `summary-2026-12-06.txt`): canvas CPU −43% and memory −76% (530 → 125 MB, less garbage); WebGL CPU −52% and graphics time −50%. CSS animation and video barely change, because they don't run on requestAnimationFrame. Without the cap, the new build costs the same as main. Same chip (one LUID) in every run. One GPU counter reading in canvas round 1 is garbage (99604939592534); the medians don't use it.
  - Checked end to end with a test-screens engine (its own APPDATA): `fps=30` gives the helper `30`, and the page draws 30 fps. A reload with nothing changed keeps the same helper. `fps=20` restarts it, and the page draws 20. `fps=240` (above this 60 Hz screen) adds no script, and the page draws 60. `-quit` leaves nothing behind.
  - **Rejected after measuring:**
    - `--disable-direct-composition` looked like −35 to −65% graphics time, but the page never reached the screen. The user looked at the desktop twice: with it they saw their normal picture, and with the main build they saw the page. Details in FINDINGS.md.
    - `--in-process-gpu`: probably the same effect, not used.
    - Low-end device mode: more CPU, and WebGL dropped frames.
    - No accessibility, no background networking: no gain.
    - Half resolution: blurry; the user decided on native resolution only (2026-12-01).
  - The helper now replaces any `WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS` already set on the PC (offline: only the dead proxy; online: none), because a switch set elsewhere could take an offline page online or keep a page off the screen. Rechecked offline with `--no-proxy-server` already set: fetch, image, WebSocket and WebRTC reached nothing (a TCP and a UDP listener on 127.0.0.1 saw nothing, and the page got no ICE candidates). The same page allowed online reached both listeners.
  - **Not yet checked:** a frame cap above 60 on a faster screen; a page that draws with setTimeout instead of requestAnimationFrame (not capped).
- [x] Test builds (`LW_TEST_SCREENS`) use their own engine window name and single-instance lock (2026-11-30), so a test engine runs beside the user's real one without stopping it.
- [x] Pause for apps (2026-12-06, GitHub issue 1). The user lists up to 10 programs (Settings → *Pause for apps*). While one of them is the window in front, the wallpaper pauses (status *Paused · app in use*, `ST_APP`), even if its window doesn't fill the screen. Stored as `[pause_apps] count`, `appN` (file name, `blender.exe`) and `nameN` (what Settings shows). The engine checks on its usual 500 ms poll, and only while the list isn't empty: one `GetForegroundWindow` per poll; the program's name is looked up only when the window in front changes. The desktop and the taskbar don't count as File Explorer. *Add app* lists the programs with a window open now (by their own description, read with version.dll in Settings only), then *Browse for a program…*. The Settings window is 24 px taller for the new row.
  - Checked with a test-screens engine and two generated test programs: `PauseTest.exe` on the list (different case) in front → paused; the other program in front → running; back → paused; the desktop in front with `explorer.exe` listed → running; taking the app off the list while it's in front → running after the reload. A web page wallpaper paused the same way. In Settings (captures): the row shows *None* / *1 app* / *10 apps*; *Add app* listed the open programs (not livewall itself) and added the picked one; *Browse* added a program; ✕ removed it and the section left config.ini; ten long names fit and are cut with "…"; a full list says *The list is full*.
  - **Not yet checked:** a program running as administrator (its name should still be readable with `PROCESS_QUERY_LIMITED_INFORMATION`), and two real screens.

## Lock screen on Windows (screen saver, 2026-11-20)

- [x] `livewall.exe /s` draws the lock wallpaper full screen over every monitor, animates (~1% of one core for Aurora), hides the cursor, and closes on a key press or mouse movement. Memory drops from 35 MB to 2.5 MB after 5 s.
- [x] `/p <hwnd>` draws inside a host window and exits when the host closes (tested with a stand-in window, not yet in Windows' own dialog).
- [x] Settings window: new Desktop / Lock screen switch. On the Lock screen tab, clicking a card sets `[lockscreen] wallpaper=` and leaves the desktop alone; *Same as desktop*; *Preview* runs `/s` with the chosen wallpaper (captured and clicked). `/c` opens settings on that tab.
- [ ] **Not yet clicked: *Show when idle*, *start after*, *Ask for password*.** They change Windows' own screen saver and lock settings, so the user turns them on. Then check: the setting shows in Windows' Screen Saver Settings, the screen saver starts after the wait, and Windows asks for the password when it ends.
- [ ] **Not yet clicked: *Same picture on lock screen*** (WinRT `LockScreen.SetImageFileAsync` from an unpackaged app). Turning it off does not bring the old picture back; the user picks one again in Windows Settings.
- [x] Lock shortcut Ctrl+Alt+L: the engine holds the keys while running (another app could not take them; free again with the engine stopped). The user pressed it with the screen saver still off: it locked directly, as designed (log: "screen saver is off, locking directly"). Since then its switch shows only once "Show when idle" is on, and a note says so before that.
- [x] Ctrl+Alt+L with the screen saver on and "Ask for password" on (user, 2026-11-20): the wallpaper showed within 500 ms each time and stayed until clicked. Clicking within 3 s let the user back in without the PIN: Windows' 5 s grace period. Fixed by locking as soon as the shortcut's screen saver closes. The first version of that fix looked for the saver window, never found it, and only locked after the 5 s fallback (user saw the desktop for a few seconds). It now looks for the `livewall.scr` process: confirmed, the log shows the lock about 1 s after the click. To remove that last second, the saver locks the PC itself on the click when the shortcut started it. The user still saw their open windows for a moment, because the saver closed before the lock screen appeared; it now stays up until Windows reports the lock (confirmed: no windows showed). That felt slow, since Windows takes about 1 s to lock. A fade to black did not help, and freezing the frame still showed the desktop: Windows passes through it after `LockWorkStation()`. Now livewall locks nothing itself: the saver keeps playing through the grace period and then ends, and Windows locks natively from its screen-saver desktop. Not yet confirmed by the user.
- [x] "Ask for PIN right away" switch and its warning drawn on the Lock screen tab (capture, 2026-11-20). Not clicked: the UAC prompt and the reg.exe change, the put-back on switch off, and on tray Exit (`-put-back-grace`) are untested.
- [ ] The settings switch for the shortcut was drawn but not clicked against the real engine.
- [ ] Battery (one still frame) and display-off pausing in the screen saver: written, not tested.
- [ ] Multiple monitors in the screen saver: one window over the whole virtual screen, like the engine; untested.

## Linux (`linux/`, 2026-11-20): verified in WSL2 Ubuntu 26.04 without a GPU

- [x] Builds with no warnings (~80 KB). The version comes from `src/version.h`.
- [x] All five built-ins render through `-snapshot` and match the Windows pictures; `examples/plasma.glsl` (Shadertoy-style) works.
- [x] Video, GIF and PNG through libmpv (`-snapshot` and live under Sway).
- [x] Wayland (headless Sway): draws on the background layer, `-set` switches while running, pauses when a fullscreen window covers it and resumes when it closes, `-pause`/`-resume`, `-quit`.
- [x] X11 (Xvfb): draws, the pointer moves Glow Grid, `-quit`.
- [x] Lock screen commands (2026-11-22, headless Sway): `-lock-set` (and `same`), `-lock-picture` (default and given path and size; a silly size is refused), `-lockbg` draws the lock wallpaper (Dunes) while the desktop shows Aurora, `-lock` hands swaylock-plugin a correctly quoted command even for a path with a `'` in it (tested with a stand-in script), and falls back to `loginctl lock-session` without it. When Sway quits, both the engine and the lock background log "the connection to the desktop was closed" and exit (before this fix the engine would have spun on the dead connection).
- [ ] The real swaylock-plugin hasn't been run yet (it isn't packaged for Ubuntu). Not checked: that it accepts `-lockbg` as its background, and unlock closing it.
- [ ] Not yet tried on a real Linux PC with a GPU: cost, multi-monitor, HiDPI scale, KDE Plasma, Hyprland, a real X11 desktop with icons, libmpv hardware decoding, the XDG autostart entry, pause on battery.
- [ ] No settings window or tray icon on Linux yet; everything is a command.
- [ ] GNOME can't be supported this way (no layer-shell).

## Releasing

1. Bump `src/version.h`.
2. Commit and push.
3. `git tag -a vX.Y.Z -m "livewall vX.Y.Z"` and `git push origin vX.Y.Z`.

GitHub Actions (`.github/workflows/build.yml`) builds the Windows exe and the Linux binary (and checks every built-in renders on Linux), then creates the release with both downloads. Every push to `main` also builds, and the zip is kept as a downloadable workflow artifact.

**Code signing:** SignPath Foundation (free for open source) **turned the application down on 2026-11-20**. The reason was not enough public visibility yet: they look for stars, forks, contributors, articles and discussions (Reddit, YouTube…). They invited a new application once the project is better known; a paid SignPath plan is the other route. If approved later:
- add a signing step to the workflow, after Package and before Publish;
- add the line "Free code signing provided by SignPath.io, certificate by SignPath Foundation" to the README's Code signing policy section.

SignPath's conditions: the build must be verifiable from source, each signing needs manual approval, product name and version must be set, GitHub needs MFA, and the README needs a code signing policy, privacy statement and uninstall steps.

- [x] Signed gallery list (2026-11-22, `gallery.c`, and `tools/sign.ps1` in the gallery repo; see SAFETY.md). Tested against a local copy of the gallery with a throwaway key: a good list shows all 3 wallpapers; a changed fingerprint in index.json hides that one; one changed letter in signed.txt, a missing signed.txt, or an older list (lower seq) after a newer one shows "The gallery's list doesn't carry the right signature"; installing still works; a second publish keeps the published files byte for byte; `sign.ps1` refuses to build on a signed.txt changed without the key. The real key was made on 2026-11-22 (in the maintainer's Windows key store, not exportable, password on every use) and its public half is in `gallery_keys`. Verified live on 2026-11-22: the gallery was pushed and published with source fingerprints, the maintainer signed both wallpapers (seq 1), and the next publish kept the files byte for byte; the release build's Community tab lists both from Pages.

## Implemented but not yet verified
- [ ] Wallpaper gallery (2026-11-22): separate repo https://github.com/manndevani/livewall-gallery (local copy at `C:\Projects\livewall-gallery`) with sharing rules, `tools/check.ps1` (uses `livewall.exe -check`), `tools/prepare.sh` (scope rule, ClamAV, ffmpeg rebuild), `tools/build-index.ps1` and the `gallery.yml` workflow (checks on pull requests, publishes to GitHub Pages from main). Checked on this PC: two example shaders pass; `#include`, a flat colour, a 28x-heavy shader, a stray .exe, bad info.json and bad folder names are refused; a fork PR touching README or using a folder name with `$(...)` is refused without running it. On GitHub (first push to main): the ClamAV scan, the check with livewall built from main (on WARP, no GPU) and the Pages publish all passed; https://manndevani.github.io/livewall-gallery/index.json lists both wallpapers and every file matches its SHA-256. Not yet seen on GitHub: a pull request, and a media file going through ffmpeg. Next: a gallery website, and likes through GitHub Discussions.
- [x] Faster start at sign-in (2026-11-22): full speed and 100 ms checks until the wallpaper is on the desktop; the startup task is no longer re-registered at every sign-in (a bug), and housekeeping waits until the wallpaper shows. Warm start: 250–300 ms. Cold start (power-on): 4.7 s before the bug fix, 3.0 s after it (user, 2026-11-22). Most of the rest is the first Direct3D device.

- [x] **Start after a reboot** (2026-11-20): the sign-in task started the engine 19 s after boot, and the wallpaper attached. That first boot opened the settings window, because the real config did not exist yet (see FINDINGS.md). Fixed with `-startup`: tested with no config at all through `schtasks /Run`, and no window appeared. A second sign-in start exits silently, and opening the exe by hand still shows settings.
- [ ] Interactive shaders reacting to the real mouse and clicks on the desktop. The shaders render with a simulated cursor, but live input has not been checked by eye.
- [ ] Tray menu: switching wallpapers, Add, Pause, Start with Windows, Exit. The code path is shared with the settings window, but the menu itself has not been clicked.
- [ ] The hover ✕ that removes a library item. Can't be shown with synthetic mouse messages, because `TrackMouseEvent` sends `WM_MOUSELEAVE` at once.
- [ ] Per-monitor DPI change (moving the settings window to a monitor with different scaling).
- [ ] Explorer restart while running: worked in v1, not re-tested after the refactor.
- [ ] Pause on battery, display off and session lock: worked in v1, not re-tested.
- [ ] "Use integrated GPU" switching at runtime.
- [ ] Windows 10 and pre-24H2 Windows 11 (legacy WorkerW layout). Written but untested; no such machine is available.
- [ ] AMD GPUs. There is no vendor-specific code (standard D3D11 at feature level 10_0+, DXVA through Media Foundation), but it has only run on Intel and NVIDIA so far.
- [ ] Windows on ARM (Snapdragon). The release is x64 only, so it would run under emulation; untested.

## Known limitations

- The engine's window spans the box around the screens it shows. With three screens where only the middle one has its own wallpaper, the engine still draws under the middle one (hidden by the copy's window).
- The sign-in picture (`-bootstill`) shows the main wallpaper on every screen; a screen with its own wallpaper switches to it when the engine starts its copy.
- Video `Stretch` is applied by the video processor's destination rect. Some codecs may still letterbox.
- Video is the most expensive type (~14 MB and ~140 ms/s GPU for a small 640×360 clip). Larger 4K files will cost more.
- No audio, by design. Web page wallpapers are muted too.
- Wallpaper Engine scene and application wallpapers can't be shown (they need that app's own engine); only its video, GIF, picture and web page wallpapers can.
- A web page wallpaper costs much more than livewall's own kinds (about 100 MB of memory for a simple page, against about 3 MB), because it runs in a browser.
- Windows Spotlight as the desktop background is never replaced by the sign-in picture (it can't be put back), so Spotlight users see Spotlight for the few seconds before livewall starts. Choosing a still picture does replace it, and Exit can't bring Spotlight back.
- Settings for a still picture (fit and brightness) are applied by Windows. The cover/contain/stretch modes map to Fill/Fit/Stretch.
- The tray menu has still not been clicked by hand (2026-11-22): a right-click sent from a script didn't show the menu, probably because Windows only lets the program the user last clicked bring a menu to the front.

## Ideas / next

- From the safety review (details in [SAFETY.md](SAFETY.md)): share wallpapers through an issue form instead of a pull request; accept `.glsl` on Windows; show names without `.hlsl`; measure Linux memory on a real graphics card.

- Other platforms: Android and macOS next. They will reuse `shaders/glsl/`.
- Lock screen on the other platforms, always through the system's own lock (never a home-made password screen):
  - Linux: done through swaylock-plugin or the desktop's own locker (see the Linux section above);
  - Android: a live wallpaper shows on the lock screen by itself;
  - macOS: a `.saver` plus "Require password";
  - iOS: export a video or Live Photo only.
