# Findings

Facts learned while building livewall, with dates. Add to this file; don't rewrite history.

## Getting behind the desktop icons (2026-11)

- Sending `0x052C` to `Progman` (wParam `0xD`, lParam `1`, then `0, 0`) makes Explorer split the wallpaper layer from the icon layer. The message is undocumented but has been stable since Windows 8.
- **Windows 11 24H2+ (verified on 25H2, build 26200): the layout changed.** `SHELLDLL_DefView` (the icons) and a `WorkerW` are now **children of `Progman`**; nothing is a top-level `WorkerW` any more.
  - What works: create our window as a child of `Progman`, then `SetWindowPos(wall, icons, ...)` to put it directly under `SHELLDLL_DefView`.
  - Explorer sometimes reorders its children, so the 500 ms poll re-asserts that z-order.
- **Older builds:** after the message, `SHELLDLL_DefView` lives in a top-level `WorkerW`. The *next* top-level `WorkerW` is the empty wallpaper layer, and we parent to it.
- Explorer restarting destroys our window (it was a child of Progman). The poll notices and attaches again.

## Reentrancy bug (2026-11)

- `SendMessageTimeout` (used for `0x052C`) dispatches *incoming sent messages* while it waits. A timer-driven `poll()` could re-enter itself through that path and create a **second wallpaper window**.
- Fix: a static `busy` guard in `poll()`. Any code path that calls `SendMessageTimeout` must assume it can be re-entered.

## Hybrid GPUs (Optimus) (2026-11)

- On the user's laptop the **NVIDIA RTX A3000 drives the internal display**; the Intel UHD is also present. Creating the device with a null adapter loaded **both** drivers' user-mode DLLs.
- Fix:
  - Pick the adapter whose output is the primary monitor, or `IDXGIFactory6::EnumAdapterByGpuPreference(MINIMUM_POWER)` when "Use integrated GPU" is on.
  - Add `D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS`, which also cut threads.
- Get the factory from the device's adapter, otherwise `CreateSwapChain` can fail across adapters.
- `D3D11_CREATE_DEVICE_SINGLETHREADED` breaks Media Foundation, which needs multithreaded access, so it is not used. `VIDEO_SUPPORT` is requested, with a fallback to creating the device without it.

## Measurements (2026-11-20, Windows 11 25H2, RTX A3000, 1920×1080, 30 fps cap)

Measured with `tools/measure.ps1 -Render`, forced to render even though windows covered the desktop:

| Wallpaper | Private WS | CPU (all cores) | GPU time |
|---|---|---|---|
| Built-in shaders (half res) | 14.3–14.4 MB | 0.08–0.14 % | 26–34 ms/s |
| Custom shader `examples/plasma.hlsl` | 14.4 MB | 0.11 % | 25 ms/s |
| Still image (PNG), before handing it to Windows | 18.1 MB | 0.01 % | 0 (drawn once) |
| Animated GIF 320×180 | 15.8 MB | 0.03 % | 42 ms/s |
| H.264 MP4 640×360 30 fps | **58.9 MB** | 0.21 % | **150 ms/s** |
| Any wallpaper, desktop covered (paused), before trimming | 14.2 MB | ~0.01 % | 0 |

### After the idle-memory work (2026-11-20, same machine)

| State | Private WS | Threads | Notes |
|---|---|---|---|
| Shader, paused (covered) | **0.3 MB** | 16 | working set handed back 2 s after pausing |
| Video, paused | **1.2 MB** | 20 | Media Foundation pipeline closed after 10 s paused; resumes at the same position (verified 29–30 fps right after resume) |
| Still picture (also dimmed) | **0.5 MB** | 9 | handed to Windows; no D3D device, no window |
| Shader, rendering | 14.3 MB | 16 | at the time; see "Memory while drawing" below (now ~2–3 MB) |
| Video, rendering | 59–68 MB | 26 | at the time; now ~14 MB (see below) |

- "Private WS" is what Task Manager shows as Memory. Trimming (`SetProcessWorkingSetSize(-1, -1)` plus `HeapCompact`) moves pages to the standby list. They come back as soft faults when drawing resumes, which is cheap. Committed memory does not shrink. Freeing the decoder (video) and handing pictures to Windows does shrink it.
- An earlier note here said that less than ~10 MB while *rendering* was not reachable, because the GPU driver alone is that big. That was wrong: most of the driver memory is touched only once; see "Memory while drawing" below.

### Shader resolution: half vs full (2026-11-20, same machine, 1920×1080)

Half resolution (960×540, stretched by DWM) looked visibly soft on a 1080p screen, so the default became Auto (full resolution up to 2560×1600).

| Shader | Half: GPU | Full: GPU | Memory (both) |
|---|---|---|---|
| Aurora | 27 ms/s | 98 ms/s | 14.4 MB |
| Dunes | 28 ms/s | 104 ms/s | 14.4 MB |

- Full resolution costs about 3.7× the GPU time: roughly 4× the pixels, minus fixed per-frame overhead.
- That is about 3.3 ms of GPU work per frame at 30 fps. Memory and CPU don't change.
- It still pauses at zero cost when covered or on battery.
- Measure with `tools\measure.ps1 -Render -Resolution 1|2`.

## Memory while drawing (2026-11-20, same machine, 1920×1080, full-res shaders)

**Where the 14 MB went.** `tools\wsdetail.ps1` walks the process with `VirtualQueryEx` and `QueryWorkingSetEx` and groups the private resident pages by owner:

| Owner | NVIDIA (default) | Intel (`integrated_gpu=1`) |
|---|---|---|
| Private allocations (driver and D3D heaps) | 9.9 MB | 10.3 MB |
| `nvwgf2umx.dll` + `nvgpucomp64.dll` (NVIDIA driver and shader compiler data) | 2.5 MB | – |
| `igc64.dll` (Intel shader compiler) | 0.7 MB | 0.7 MB |
| Everything else, livewall.exe included | < 1 MB | < 1 MB |
| **Total** | 14.8 MB | 12.4 MB |

livewall's own code and data are a rounding error. It's all the graphics driver, and most of that is **touched once**: creating the device and compiling shaders. Measured by emptying the working set once, from outside, while it kept drawing:

| | Before | Steady state after one trim |
|---|---|---|
| NVIDIA | 14.5 MB, 16 threads | **3.0 MB**, stays there for minutes |
| Intel | 12.1 MB, 6 threads | **1.6 MB** |

Page faults afterwards: ~1/s on average (0 most of the time). The per-frame set is small, so nothing thrashes.

So the engine now trims once **5 s after drawing starts** (`trim_memory` in engine.c). It's the same call it already used while paused. Results with the engine doing it itself:

| Wallpaper | NVIDIA | Intel |
|---|---|---|
| Built-in shaders | 2.0 MB at 25 s, ~3.0 MB plateau from 60 s to 3 min | 1.0–1.1 MB |
| GIF 320×180 | 3.2 MB | 2.2 MB |
| MP4 640×360 | 34–38 MB (see below) | 10.8 MB |

**Video.** Decoding does run on the GPU (the `videodecode` engine is busy). The 36 MB is Media Foundation's frame queue.
- `MF_MEDIA_ENGINE_REAL_TIME_MODE` (low-latency mode, fewer buffered frames) brings it to **14 MB** at the same 29–30 fps.
- `MF_MEDIA_ENGINE_FORCEMUTE` saves only ~5 MB on its own and nothing on top of real-time mode, so it isn't used.

**Snapshot gotcha (fixed).** With real-time mode, the video size is known before the first frame is decoded. A forced `TransferVideoFrame` at that point copies black. `-snapshot` of a video now waits for a real frame (`OnVideoStreamTick == S_OK`).

**What trimming is and isn't.**
- Trimmed pages go to the standby/modified lists. Windows keeps them in RAM (compressed if needed) until something else wants the memory.
- Task Manager's Memory column (private working set) shows the real resident cost.
- Commit charge does not shrink.

**Picking the GPU matters too.** The integrated GPU is lighter in every way here: half the memory, 6 threads instead of 16, and ~55 ms/s GPU time instead of ~95 for the same shader.

## Software rendering (WARP) fallback (2026-11-20, same machine, forced)

| Wallpaper | Render size | Private WS | CPU (24 threads) | fps |
|---|---|---|---|---|
| Aurora | 640×360 (Auto on CPU) | 0.7 MB | 2.6–2.7 % (~60 % of one core) | 29 |
| Ripples | 640×360 | 0.7 MB | 0.7 % | – |
| GIF 320×180 | 1920×1080 | 1.6 MB | 1.3 % | – |
| MP4 640×360 | 1920×1080 | 25.5 MB | 0.5–0.7 % | 29 |

- The GPU Engine counters still show time for WARP processes (presentation and composition through DWM). It isn't comparable with hardware numbers.
- Video still plays on WARP: Media Foundation decodes on the CPU, and `TransferVideoFrame` works with a WARP device.
- `DXGI_ADAPTER_FLAG_SOFTWARE` identifies both WARP and the "Microsoft Basic Render Driver" (what Windows uses with no display driver installed).

## Packaged-app AppData redirection (2026-11-20)

- When livewall is launched from inside a packaged (MSIX) app, such as a terminal hosted by a Store-packaged app, Windows redirects its `%APPDATA%` writes to `%LOCALAPPDATA%\Packages\<app>\LocalCache\Roaming\`. That folder is invisible to Explorer and to the same exe launched normally.
- Result: `IDesktopWallpaper::SetWallpaper` on a file in our AppData fails with `0x80070002` (file not found). `still.c` retries with a copy in `%TEMP%`, which is not redirected.
- It also means the config used during development sessions is not the one the sign-in task will read. Confirmed 2026-11-20: after a reboot the real `%APPDATA%\livewall` had no config yet, so the sign-in start acted as a first run and opened the settings window. Since then the task runs `livewall.exe -startup`, which never opens a window.
- The redirection only applies to files the packaged process creates. Writing to a file that already exists in the real `%APPDATA%` changes the real file (2026-11-22: a `WritePrivateProfileString` from a packaged shell to `%APPDATA%\livewall\config.ini` changed the user's real config). Test with a config path in the scratchpad, never the AppData one.
- Testing from PowerShell: `FindWindowW("livewall_engine", $null)` finds nothing, because PowerShell passes `$null` to a string parameter as `""`, which asks for a window with an empty title. Use `[NullString]::Value`. The same goes for `WritePrivateProfileStringW(section, $null, $null, ini)`: it doesn't delete the section (2026-12-06).
- The window in front (`GetForegroundWindow`) can be the desktop (`Progman` / `WorkerW`) or the taskbar (`Shell_TrayWnd`, `Shell_SecondaryTrayWnd`), and all of them belong to explorer.exe, as File Explorer's windows do. Pause for apps leaves them out, so listing explorer.exe doesn't pause the wallpaper while you look at the desktop (2026-12-06). Store apps' windows belong to ApplicationFrameHost.exe, which hosts all of them, so *Add app* doesn't offer it.

- "GPU time" is the sum of `\GPU Engine(pid_*)\Running Time` across all engines. For video that includes the decode and video-processor engines.
- Shader cost is almost the same whichever shader is used. Present and composition dominate, not the pixel shader.
- **Video is by far the most expensive type.**
  - The Media Foundation pipeline adds ~45 MB and ~10 threads.
  - `TransferVideoFrame` color-converts and scales every frame to the full back buffer. Since 2026-11-22 it skips the scaling for a video smaller than the screen; see below.
  - It is still small next to any browser tab, and it pauses like everything else.
- **Where video time goes on the graphics card** (2026-11-22, generated H.264 test files, 1920×1080, engine on the NVIDIA RTX A3000, which drives the screen; earlier versions of this note said Intel, which was wrong). Split by engine type from `\GPU Engine(pid_*_engtype_*)\Running Time`:
  - The `videodecode` engine takes 230–600 ms per second, and the `3d` engine (colour conversion, scaling, present) takes 90–150 ms per second.
  - Decoding is the larger part, and only the file decides it. The numbers jump between runs because the card changes its own clock, so compare builds in alternating runs.
  - 720p drawn into a 1280×720 buffer instead of a 1920×1080 one: 3d time 133–135 → 79–85 ms/s.
  - A 60 fps video held to a 30 fps cap: 3d time 87–94 → 39 ms/s, CPU 0.94% → 0.70%. Skipping a frame after `OnVideoStreamTick` returned `S_OK` is fine; the next call reports the next new frame.
  - A 640×480 or 720p test video encoded with the MF Sink Writer is a quick C program (`MFCreateSinkWriterFromURL`, RGB32 in, H.264 out). In C, `MFSetAttributeSize` and `MFSetAttributeRatio` don't exist (they are C++ inline helpers); set `MF_MT_FRAME_SIZE` and the ratios with `SetUINT64((hi << 32) | lo)`.
- The settings process used ~18 MB while open, and 0 once closed. Since 2026-11-20 it hands memory back once thumbnails are built and the window has had no input for 3 s, or as soon as it goes to the background. It is ~19 MB for the first second or two, then ~3–4 MB while open (sampled every second with the window in front). Drawing it with Direct2D's software renderer instead was worse: it held ~9.6 MB, because it keeps and redraws a full CPU copy of the window every second (the fps readout).
- Exe size: 283 KB (290,304 bytes) on 2026-12-06 with Undo and the version in Settings (+2.5 KB; 281 KB with high contrast and text size, +2 KB; 279 KB with screen readers, +10 KB; 269 KB with keyboard use, +3 KB; 266 KB with Pause for apps and Change wallpaper, 252 KB before them; 174 KB at version 0.4.0; the 78 KB since then are web pages, Wallpaper Engine and Lively imports, a wallpaper per screen, the installer, sandboxed picture decoding and the Customize panel). The GitHub build stops at 300 KB. Earlier: ~114 KB, everything included (~94 KB before the Explorer icon was added on 2026-11-20; the icon is PNG entries 16–128 px, about 20 KB, and the 256 px size alone would have added another ~26 KB). The engine-only v1 was 16 KB.

## Misc

- `IShellItemImageFactory::GetImage` gives Explorer's cached thumbnail for videos. It is a cheap way to preview MP4s without starting Media Foundation in the UI.
- The accent color comes from `HKCU\...\Explorer\Accent\AccentPalette`. Windows itself uses index 1 (lighter) on dark backgrounds and index 4 (darker) on light backgrounds.
- `DWMWA_USE_IMMERSIVE_DARK_MODE` (20) plus `DWMWA_CAPTION_COLOR` (35) give a caption bar that matches the custom-drawn client area.
- Dark tray menus: uxtheme ordinals 135 (`SetPreferredAppMode(AllowDark)`) and 136 (`FlushMenuThemes`). Undocumented but widely used.
- `config.ini` is created with a UTF-16 BOM so that `WritePrivateProfileStringW` stores Unicode paths correctly.
- Other processes (indexer or antivirus) briefly lock `config.ini` now and then. Writers outside the app must retry.
- Animated README preview (2026-11-20): `-snapshot` now moves a pretend cursor over time (it clicks every 3 s), so frame series of Ripples and Glow Grid show them reacting. WIC's own GIF palette (`IWICPalette::InitializeFromBitmap`) bands these dark gradients badly without dithering, and error diffusion makes the GIF ~2× bigger. A median-cut palette per frame plus a 4×4 ordered dither looked smooth: 480×270, 10 fps, 134 frames = 4.9 MB.

## Safety review (2026-11-22, same Windows 11 machine)

- **DLL search order.** Without the C runtime there is no load config table, so `/DEPENDENTLOADFLAG` alone does nothing (the linker warns LNK4266). Defining `_load_config_used` by hand with `DependentLoadFlags = LOAD_LIBRARY_SEARCH_SYSTEM32` makes it work. Before: 7 of 8 fake DLLs next to the exe were loaded (a broken one shows a "Bad Image" box to the user; suppress it in tests with `SetErrorMode`).
- **Private bytes vs. working set.** A fresh engine shows ~102 MB private bytes but a 0.9 MB working set. The private bytes are almost all memory the graphics driver commits for the device and swap chain; it isn't touched. Report the working set as "RAM in use".
- **Media Foundation stays loaded** after a video (MFPlat and the media engine DLLs stay in the process). Their pages can still be trimmed: the working set fell from 18.1 MB to 1.1 MB once a switch re-armed the trim.
- **Clean config for test processes:** set `APPDATA` to an empty folder before starting a test exe; it then makes its own `config.ini` there. Put `start_with_windows=0` in it before starting a test *engine*, or it re-registers the startup task to point at the test exe. Its `livewall.reload` still reaches the user's real engine, which just re-reads the real config.
- **Timing shaders on the graphics card.** D3D11 timestamp queries cost nothing and never stall: a DISJOINT query around two TIMESTAMPs, in a ring of 4, read with `D3D11_ASYNC_GETDATA_DONOTFLUSH`. Aurora takes 0.06 ms per frame at 1920×1080.
  - **The two times can come after the DISJOINT answer (2026-12-27).** On a fully loaded Intel UHD that is nearly always so: `GetData` for the times is not `S_OK` yet though the DISJOINT one is. Giving the measurement up then left 0 to 4 of about 40 a second; asking again at the next frame gives all of them.
- **The same frame measures slower when the card is lightly loaded**, because the card lowers its own clock.
  - A test shader read 3.5 ms per frame, then 9.6 ms a few seconds later, with nothing else changed.
  - So a limit of 20% busy also lowered shaders that were fine.
  - At 50% busy for 5 seconds, only a really heavy shader trips it: 98% busy did, 27% didn't.
- **The poll path and the per-frame helpers are cheap** (2026-12-15, a throwaway `/O1` probe linking `desktop.c`, on a desktop with 20 visible top-level windows):
  - `desktop_covered` (a full window enumeration plus one GDI region per window): **~70 µs a call**, so ~0.14 ms/s at the 2 Hz poll. Its cost grows with the number of open windows.
  - `desktop_under` (a hit test, once a frame for interactive shaders): **~3.6 µs a call**, ~0.11 ms/s at 30 fps.
  - The running engine while covered (status 7) measured **1.2 MB working set and 0.020 % of all cores** in a 10 s sample, with its 1920×1080 back buffer still made.
- **A test engine started with `Start-Process` can outlive `Stop-Process $p`**. Stop it by name and wait. If the real engine starts while a test engine still has its window, the real one quits at once (only one engine runs at a time), and no wallpaper is left running.
- From PowerShell, `cmd /c build.bat` can fail with "not recognized" even after `cd`: cmd starts in the process's current folder, not PowerShell's location. Use the full path.
- **A packaged shell also *reads* a redirected copy.** Once a packaged process has created `%APPDATA%\livewall\livewall.log`, that shell sees its own copy in `%LOCALAPPDATA%\Packages\<app>\LocalCache\Roaming\` from then on. It looked as if the real engine had stopped logging. Ask the engine itself (`livewall.status`) instead of reading its log from such a shell.

## Sandboxed video helper (2026-11-22, same machine, 1920×1080, engine and helper on the NVIDIA RTX A3000 (LUID 0x1438c; this heading said Intel at first, which was wrong))

- **AppContainer start-up.**
  - A process can't be started in an AppContainer that is only derived from a name (`DeriveAppContainerSidFromAppContainerName`). It has to be registered once with `CreateAppContainerProfile`, which makes `%LOCALAPPDATA%\Packages\livewall.decoder`.
  - The exe did not need an extra permission, even when started from a folder in the user's profile (Temp). `sandbox.c` still grants the container read access to livewall.exe if `CreateProcess` ever says "access denied".
- **Handles instead of names.** Handles given to the helper (inherited through `PROC_THREAD_ATTRIBUTE_HANDLE_LIST`, or duplicated into it) work even though the AppContainer couldn't open the same objects by name. This covers the file, the shared memory, the event, and the texture's NT handle.
- **Media Foundation in an AppContainer.**
  - H.264 decodes on the GPU inside the container.
  - The media engine reads the file through `MFCreateMFByteStreamOnStream` over a hand-written `IStream` on the file handle. The URL passed to `SetSourceFromByteStream` only needs the right extension.
  - A broken file fails with `0xC00D36C4` (unsupported byte stream).
- **Brightness inside the shaders (2026-11-23).** Below 100% brightness, a second fullscreen pass darkened every frame. Doing it in the shaders instead (multiply by `1 − dim`): Aurora at 60% on the Intel chip went from 86.8–90.6 to 76.2–77.8 ms of graphics time per second (four runs each), the same as at 100%. Full-brightness snapshots are identical to before; dimmed ones are 60% of the full picture within 1 level of 255. Video still uses the pass.
- **Ideas from an outside review that measured no better (2026-11-23):**
  - Creating the engine's device without `D3D11_CREATE_DEVICE_VIDEO_SUPPORT` (or with `SINGLETHREADED`): same memory, same 16 threads, and device creation took ~205 ms either way.
  - A faster "is the desktop covered" check: it takes 0.5–1 ms twice a second (~0.1% of one core) and already stops at the first windows that cover everything.
  - A counter so the engine skips `AcquireSync` when no new video frame is there: at most ~30 failed checks a second, far below what the measurements here can see. The copy-engine time it was meant to remove comes from presenting (next point).
- **Correction (2026-11-23): not the keyed mutex.** A test engine showing Aurora, with no video at all, keeps the NVIDIA copy engine busy for the same ~100 ms per second; on the Intel chip (`integrated_gpu=1`) there is no copy at all. So the copy comes from presenting on this hybrid laptop (frames rendered on the NVIDIA card are copied for the display), not from the hand-over below.
- **The keyed mutex costs copy-engine time.**
  - Passing the shared texture between the processes keeps the GPU's copy engine busy for 80–110 ms per second at 30 fps (1080p texture), counted against the engine.
  - This happens even when the engine takes the frame and draws nothing, so it is the hand-over itself, not our copy.
  - Drawing the frame with a shader instead of `CopyResource` cost the same, so the plain copy stays.
- **Cost, helper against decoding in the engine** (two runs each, alternating builds):

| Video | Memory in use (engine + helper) | CPU | GPU 3d + copy (ms/s) |
|---|---|---|---|
| 1080p 30 fps, in the engine | 17.5–20.4 MB | 0.5% | 150 + 1 |
| 1080p 30 fps, helper | 1.8 + 10.5 MB | 0.7% | 70–78 + 80–90 |
| 4K 30 fps, in the engine | 69.5 MB | 0.55% | 57 + 0 |
| 4K 30 fps, helper | 1.6 + 22.0 MB | 0.85% | 32 + 26 |
| 4K 60 fps (cap 30), in the engine | 45.1 MB | 0.9% | 34 + 0 |
| 4K 60 fps (cap 30), helper | 1.7 + 9.4 MB | 1.4% | 15 + 18 |

- The helper hands its memory back 5 s into playing, as the engine does: from 44.5 MB to ~10 MB.
- **4K 60 fps keeps the RTX A3000's video decoder 82–86% busy** (the `videodecode` engine), with or without the helper. 4K 30 fps takes ~50%. Not yet measured on the Intel UHD (`integrated_gpu=1`).

## Where memory still goes (2026-11-23, same machine, 1920×1080)

Measured after the 5 s trim. "Graphics memory" is `\GPU Process Memory(pid_*)\Dedicated Usage` and `Shared Usage`, per chip. Task Manager's Memory column doesn't include it. On an integrated chip the shared part is ordinary RAM.

| | Private WS | Commit | Graphics memory |
|---|---|---|---|
| Engine, shader, default (NVIDIA) | 1.8 MB | 103 MB | 25 card + 17 shared (NVIDIA) + 19 shared (Intel) |
| Engine, any wallpaper, `integrated_gpu=1` | 0.8 MB | 27 MB | 33 shared (Intel), nothing on NVIDIA; 6 threads instead of 16 |
| Helper, 1080p 30 fps (NVIDIA) | 10.3 MB | 92 MB | 84 card + 22 shared |
| Helper, 4K 30 fps (NVIDIA) | 9–21 MB | 158 MB | **292 card + 62 shared** |
| Helper, 4K 30 fps, `integrated_gpu=1` | 18 MB | 146 MB | **343 shared = RAM** |

- **The engine is at the floor.** A ten-line test program with only a D3D11 device on the NVIDIA adapter and one 1920×1080 flip swap chain shows the same 25.2 + 16.7 + 18.7 MB. The 18.7 MB on the Intel chip, and the Intel driver DLL being loaded, come from creating *any* swap chain on this hybrid laptop. An HWND swap chain and a DirectComposition one behave the same. This is DXGI's doing, not livewall's.
- **The video decoder's frames are the big part.** Decoding the same files with a source reader (`MF_SOURCE_READER_D3D_MANAGER`, NV12 out, one frame held at a time) instead of the media engine:

| | Media engine (now) | Source reader | + `MF_LOW_LATENCY` |
|---|---|---|---|
| 4K 30 fps | 292 + 62 MB | 140 + 142 MB | **128 + 21 MB** |
| 1080p 30 fps | 84 + 22 MB | 43 + 37 MB | **40 + 18 MB** |

  - The decoder's surfaces come back as one texture array (one distinct texture).
  - Setting `MF_SA_MINIMUM_OUTPUT_SAMPLE_COUNT` to 4 on the decoder's output changed nothing.
  - `MF_LOW_LATENCY` on the reader is what removes the shared part.
  - Telling the media engine to output NV12 instead of BGRA (`MF_MEDIA_ENGINE_VIDEO_OUTPUT_FORMAT`) changed nothing, to the byte. The extra ~150 MB is inside the media engine, and no attribute reaches it.
  - So a helper built on the source reader plus `ID3D11VideoProcessor` (for colour conversion, scaling and the fit) would save roughly 200 MB of graphics memory per 4K video and ~45 MB per 1080p one. The media engine does several things for free that the source reader would leave to us: pacing, looping, playback speed, rotation of phone videos (`MF_MT_VIDEO_ROTATION`), format changes mid-stream, padded surfaces (display aperture), and 10-bit HDR (P010).

## The source-reader player (2026-11-23, same machine)

The helper now decodes with the source reader and converts with the graphics card's video processor; the media engine is kept as a fallback (decoder.c). Measured after the 5 s trim, the old player forced with a test build (`-DLW_FORCE_MEDIA_ENGINE=1`):

| Helper | Media engine (old) | Source reader (new) |
|---|---|---|
| 4K 60 fps, NVIDIA | 292 card + 62 shared MB, commit 150–160 MB | **147 card + 38–98 shared MB**, commit 240–267 MB |
| 1080p 30 fps, NVIDIA | 84 card + 22 shared MB, commit 90 MB | **48 card + 20 shared MB**, commit 113 MB |
| 4K 60 fps, `integrated_gpu=1` | 343 MB shared (= RAM) | **178 MB shared** |
| 1080p 30 fps, `integrated_gpu=1` | 119 MB shared | **73 MB shared** |
| 720p 30 fps, CPU | 1.85% | **0.49%** |

- **Graphics memory roughly halves.** On the integrated chip that is ordinary RAM: 165 MB less for a 4K video.
- **Commit goes up, working set doesn't.** The source reader reserves ~90 MB more at 4K (~20 MB at 1080p) that it barely touches: the private working set stays 5–20 MB. The shared part moves up and down in steps of ~12 MB (one 4K NV12 frame) while playing; it does not grow over 45 s. No copies to the CPU: the copy engine stays idle and CPU use is lower than before.
- **`MF_LOW_LATENCY` matters:** without it the same 4K video takes 160 card + 134 shared MB and 350 MB commit.
- **Picture checks** (`-snapshot` of ffmpeg-made test files against the old player): turned phone videos (90°, 180°, 270°), non-square pixels (720×576 at 16:11) and full-range colour come out the same. `MF_MT_VIDEO_ROTATION` is the counter-clockwise turn already applied to the content; turning it back clockwise with `D3D11_VIDEO_PROCESSOR_ROTATION` by the same amount is right. The video processor's source rectangle is in the decoded frame, before the turn.
- A standard-definition file tagged BT.601 is now shown with BT.601 colours; the media engine used the HD (BT.709) formula on it (green 0,216,0 instead of 0,255,0). Untagged files use BT.709 from 720 lines up and BT.601 below, as players do.
- 10-bit HEVC (P010 out) and VP9 in WebM play on the new path inside the sandbox on this machine.
- **The media engine and B-frames:** for a moment after starting or after a jump, `TransferVideoFrame` succeeds but hands over a blank (white) picture on files with B-frames (almost every encoder makes them; the earlier test videos from the MF sink writer had none). The sandboxed helper drew right after a jump, so `-snapshot` of such files was white. Fixed by drawing only when `OnVideoStreamTick` reports a new frame while playing, and by keeping on asking for frames during a jump (the media engine finishes a jump on such files only while it is asked).
- **Checked against what others found (web search, 2026-11-23):**
  - Microsoft's driver docs confirm the source rectangle is before the turn and the destination after it. They also say turning is optional for drivers (`D3D11_VIDEO_PROCESSOR_FEATURE_CAPS_ROTATION`); the helper now checks it and gives turned videos to the media engine where it is missing.
  - Microsoft advises against `MF_LOW_LATENCY` for local playback, and a Mozilla bug and NVIDIA forum threads mention B-frames coming out in the wrong order in low-latency modes. Not so here: reading H.264 and HEVC files with B-frames, and VP9, with and without it, gave timestamps that never went backwards (scratchpad `ordertest.cpp`).
  - Chromium and mpv draw decoded NV12 frames through the video processor too (or hand NV12 straight to the compositor). VP9 frames come as ~15 separate textures, not one array; the helper's view cache holds 32.
  - A possible next step that others use: the helper presents into a DirectComposition surface (`DCompositionCreateSurfaceHandle` + `CreateSwapChainForCompositionSurfaceHandle`, handle duplicated into the engine, which shows it with `CreateSurfaceFromHandle`). That would drop the engine's copy and the keyed mutex and lets Windows use a hardware overlay. **Not done:** the likely gain is small. The hand-over costs 25–110 ms/s on the copy engine, which runs alongside drawing. A hardware overlay is unlikely for a wallpaper, because the desktop icons sit on top of it. On a hybrid laptop Windows copies between the chips anyway. It is also unknown whether DirectComposition works in the window behind the icons.
- The fallback takes over by itself where the new path can't work: on a software device (`-DLW_FORCE_WARP=1`) there is no video device (E_NOINTERFACE), and the media engine plays at 30 fps. The engine logs which player is used when it isn't the new one.

## Linux port (2026-11-20, tested in WSL2 Ubuntu 26.04, Mesa llvmpipe, no GPU)

- **Same picture as Windows.** `-snapshot` of Aurora and Dunes at 9 s on Linux and on Windows look identical by eye. The GLSL versions use `mod(float)` for HLSL's integer `%`, and y-down pixel positions (`res.y - gl_FragCoord.y`).
- **Headless test setup:** Sway with `WLR_BACKENDS=headless WLR_RENDERER=pixman`, screenshots with `grim`; X11 with `Xvfb` and `xwd`. A fullscreen `foot` window covers the desktop.
- **Pausing on Wayland needs no code.** Drawing waits for the compositor's frame callback. Sway sends none while a fullscreen window hides the background: 1 CPU tick in 3–5 s while covered, against ~250 per 3 s drawing on the CPU. It resumed as soon as the window closed.
- `-pause`/`-resume`, `-set` while running (switching shader → video), and `-quit` all verified under Sway; X11 drawing, mouse (Glow Grid follows the pointer) and `-quit` verified under Xvfb.
- The CPU numbers above are software rendering (llvmpipe). They say nothing about cost on a real GPU, which is not measured yet. Video under llvmpipe is very expensive (mpv's shaders run on the CPU), and RSS was ~330 MB; `profile=fast` was added afterwards.
- WSL quirk: commands passed through `wsl -- sh -c "…"` from PowerShell lose `$variables`. Put test steps in a script file and run `wsl -- bash file.sh`.
- Ubuntu has no package with `wlr-layer-shell-unstable-v1.xml`; it was taken from gitlab.freedesktop.org/wlroots/wlr-protocols.

### On the graphics card, through WSL (2026-12-14, Intel UHD and NVIDIA RTX A3000 through Mesa's D3D12 driver)

- **WSL can draw on the real graphics card.** `/dev/dxg` and Mesa's D3D12 driver translate OpenGL to DirectX 12. livewall's offscreen `-snapshot` (EGL surfaceless) does not pick it on its own: it falls back to llvmpipe unless `GALLIUM_DRIVER=d3d12` is set; `MESA_D3D12_DEFAULT_ADAPTER_NAME=NVIDIA` (or `Intel`) picks the card. This is a WSL detail, not how a Linux PC with its own driver behaves. GL ES 3.0 on Intel, 3.1 on NVIDIA.
- **Same picture as Windows on the card.** The five built-ins at 8 s, 960×540, against Windows' `-snapshot`: Aurora, Dunes and Night Sky on Intel within 1 level per channel (mean 0.03); on NVIDIA Aurora and Dunes the same. Ripples 3 at most (mean 0.2). Glow Grid differs only in the glow under the pointer: the snapshot's made-up pointer is not where Windows' is.
- **Night Sky's stars sit in other places on NVIDIA** (4,678 pixels). Software drawing (llvmpipe) and Intel match Windows; only NVIDIA differs. The star placement comes from `hash21` (`fract` of large products), whose last bits depend on how a card rounds or fuses multiply-adds. The stars still twinkle and stay put from frame to frame; they are only laid out differently. Windows on the NVIDIA card was not tried.
- **Found and fixed: the offscreen picture of a video, GIF or picture was upside down** on every driver, llvmpipe included, so since the port. The live wallpaper drew libmpv's frame with `FLIP_Y` on, `-snapshot` with it off, and `-snapshot` then turns the rows over as it does for shaders. Now both draw the same way. This also fixes the Linux lock screen picture (`-lock-picture`) of a video or picture. Checked against a frame taken by ffmpeg itself (a generated `testsrc2` video).
- **Found and fixed: `-snapshot` of a video at a given time showed the first frame.** After the seek it took the next frame libmpv announced, which was still the old one; a `PLAYBACK_RESTART` left over from loading the file arrived after the seek command and ended the wait as well. It now waits for `MPV_EVENT_SEEK` and then the restart after it. A 1080p H.264 with B-frames at 2 s and 4.5 s, a GIF at 1 s (frame 15) and a PNG come out right on both cards and on llvmpipe; at 0 s it still takes the first frame without seeking.
- **Live under Sway (headless, pixman):** livewall drew Aurora on the Intel card (log: `GPU: D3D12 (Intel(R) UHD Graphics)`, grim picture right), `-set` switched to the video while running and it looped (frames 183, then 43), `-quit` stopped it. With Sway's own renderer set to `gles2` the compositor fell back to software and sent no frames, so livewall drew nothing and used no CPU (as designed: it only draws on the compositor's frame callback).
- **Cost in WSL is not Linux's cost.** Aurora live: about 3.5% of one CPU core and 48 MB private memory (Pss 131 MB, most of it Mesa's D3D12 and LLVM libraries, shared). Every frame goes through the DirectX translation and is copied for a software compositor, so these numbers say nothing about a Linux PC.
- WSL ends a background program when the `wsl.exe` command that started it ends: start it with `setsid nohup … < /dev/null &`. `pkill -f build/livewall` matches the shell running it; use `pkill -x livewall`.

### Catching up with Windows (2026-12-14, WSL, headless Sway and Xvfb)

- **Block signals before the graphics driver starts.** `sigprocmask` only sets the mask of the calling thread; threads started later copy it. The engine blocked SIGHUP/SIGUSR1/… only after EGL was up, and Mesa (D3D12 driver here) had already started threads with the signals open. The kernel may hand a process signal to any thread that doesn't block it, so `livewall -pause` (SIGUSR1) sometimes landed on a driver thread and ended the engine with "User defined signal 1". Blocking at the top of `engine_run` fixed it. Any engine signal must be blocked before the first library call that may start a thread.
- **Rotation times are whole minutes, on both systems.** `[rotation] changed` is minutes since 1601, so a change at 16:53:57 counts as 16:53 and "every 1 minute" is due 3 seconds later. Harmless at Settings' shortest choice (5 minutes, at most a minute early); the Linux command takes 5 minutes or more for the same reason.
- **Which window is in front, by desktop.** X11: `_NET_ACTIVE_WINDOW` on the root, then that window's `_NET_WM_PID` (set by nearly every toolkit; a window without it is not matched). Sway (and i3): i3-ipc `GET_TREE` (message type 4) on `$SWAYSOCK`; the node with `"focused": true` carries `pid` (and `app_id`). Hyprland: send `j/activewindow` to `$XDG_RUNTIME_DIR/hypr/$HYPRLAND_INSTANCE_SIGNATURE/.socket.sock` (`/tmp/hypr/…` before 0.40); the JSON has `pid`. KDE Plasma on Wayland offers no plain way (only a KWin script). The program name is the file name of `/proc/<pid>/exe`; `/proc/<pid>/comm` (cut to 15 characters) only when the exe link can't be read.
- **A process started through `/proc/self/exe` is named "exe".** The kernel takes the process name (`comm`) from the file name given to `execve`, so screen copies started that way were invisible to `pgrep livewall` and `pkill livewall`. Start them by `readlink("/proc/self/exe")` (with `/proc/self/exe` only as the fallback when the file was replaced while running).
- **Screen names.** Wayland: `wl_output` version 4 sends `name` ("DP-1", "HDMI-A-1"; headless Sway "HEADLESS-1") before `done`, so a surface is made on `done`, when the name is known. X11: `XRRGetMonitors` (RandR 1.5) gives monitor names and boxes. Monitors made with `XRRSetMonitor` (`xrandr --setmonitor`) disappear when the client that made them disconnects (seen on Xvfb), and one without an output sits beside the output's own whole-screen monitor; give it the output to replace that one.
- **Version check.** GitHub's `releases/latest` answers without a login through `curl` or `wget`; Ubuntu's minimal WSL image has both but no `notify-send` (package `libnotify-bin`), so the notice falls back to the log.

## Screen saver (2026-11-20, same Windows 11 machine)

- A screen saver is any exe Windows starts with `/s` (full screen), `/p <hwnd>` (draw inside the preview box of Screen Saver Settings) or `/c` (configure; also no arguments when the file is a `.scr`). Some callers write `/p:1234` or `/c:1234`, so both forms are parsed.
- Windows only checks "Ask for password" (`ScreenSaverIsSecure`) as the screen saver ends: it locks the session and shows its own sign-in screen. The screen saver never needs to handle passwords.
- `SPI_GETSCREENSAVEACTIVE` reports TRUE even with "(None)" chosen, so whether a screen saver is really on also needs `SCRNSAVE.EXE` from `HKCU\Control Panel\Desktop`.
- Policy keys under `HKCU\Software\Policies\Microsoft\Windows\Control Panel\Desktop` override the user's choice. The settings window shows a note instead of switches when that key has values.
- Like `scrnsave.lib`, the full-screen window closes when the app loses activation. Started by hand from a script while another window was taking focus, it sometimes closed at once; started from the settings window (Preview) it stays until real input.
- With the same 5 s trim as the engine, the full-screen saver drops from 35.5 MB to 2.5 MB. Aurora at 1920×1080 used 62 ms of CPU over 5 s.
- Testing tip: in PowerShell, `$null` passed to a `string` P/Invoke parameter becomes `""`, so `FindWindow("class", $null)` finds nothing. Declare the title as `IntPtr` and pass `[IntPtr]::Zero`.
- Windows+L is handled by Windows itself: `RegisterHotKey` can't take it and keyboard hooks don't see it. The only way to reuse it is the `DisableLockWorkstation` policy plus a hook, which turns off Windows' own lock, so livewall uses Ctrl+Alt+L instead.
- `WM_SYSCOMMAND / SC_SCREENSAVE` sent to `GetDesktopWindow()` asks Windows to start the configured screen saver now, so it is handled like an idle start (including "Ask for password"). Windows does not ask for the password if the screen saver ends within `ScreenSaverGracePeriod` (5 s by default) of starting.
- Reading the real log from a session whose `%APPDATA%` is redirected (see "Packaged-app AppData redirection"): `\localhost\c$\Users\<name>\AppData\Roaming\livewall\livewall.log` is not redirected; `C:\...` and `\?\C:\...` are.
- First real test of Ctrl+Alt+L (2026-11-20): after `SC_SCREENSAVE`, `SPI_GETSCREENSAVERRUNNING` was still FALSE 1.5 s later, so the safety check locked the PC under the screen saver. The check now also looks for the saver's window and waits up to 5 s, and the log records when it showed.
- Confirmed by the user (2026-11-20): with "Ask for password" on, a screen saver started through `SC_SCREENSAVE` and ended after 2–3 s went back to the desktop with no password. That is the 5 s grace period, which also applies to `SC_SCREENSAVE` starts. Its value isn't in `HKCU\Control Panel\Desktop` by default (an `HKLM\...\Winlogon` value can change it).
- `log_line` uses static buffers, so it must not be called from thread-pool callbacks. The engine logs `PC locked` / `PC unlocked` from `WM_WTSSESSION_CHANGE` instead.
- When Windows starts the screen saver (idle or `SC_SCREENSAVE`), `FindWindow` from the engine does not find the saver's window, although it does when `livewall.exe /s` is run by hand. Most likely Windows runs it on its own screen-saver desktop. The process is still visible: Toolhelp lists it as `livewall.scr`.
- `LockWorkStation()` returns at once, but Windows reports `WTS_SESSION_LOCK` and shows the lock screen about 1 s later (log, 2026-11-20), the same as Windows+L. A screen saver that closes right after calling it shows the desktop during that second.
- A password-protected screen saver started by Windows runs on its own "Screen-saver" desktop, and Windows treats the PC as locked while it runs (Microsoft's old "Security and Screen Savers" note; confirmed by `FindWindow` failing from the engine). With `ScreenSaverGracePeriod` = 0 (HKLM `...\Winlogon`, admin), Windows goes from that desktop straight to the lock screen on input, without livewall's help. Confirmed by the user (2026-11-20): with it set to 0, Ctrl+Alt+L then a mouse move went straight to the PIN screen, with no wait.
- Calling `LockWorkStation()` from inside a screen saver started by Windows (2026-11-20): Windows took 1–2 s to report the lock, and the user saw the desktop on the way, even with the saver held on screen until `WTS_SESSION_LOCK`. Ending the screen saver after the grace period, so Windows locks by itself, is the clean path.
- Start-up after a power-on with fast startup (2026-11-22): the sign-in task started the engine at 17:56:45, but the wallpaper was only on the desktop at 17:56:50, so the user saw Windows' own wallpaper for about 5 s. The log didn't show whether the wait was for the graphics device, for Explorer's desktop (`Progman`), or the engine being slowed by below-normal priority plus EcoQoS while the PC was busy. Since then the engine starts at full speed, checks every 100 ms, and logs the timings ("graphics ready at", "desktop found at"). A warm restart takes about 0.35 s. Next cold start: read that line.
- First cold start with the timing log (2026-11-22, power-on at 18:06:28, sign-in 18:06:47): "on the desktop 4656 ms after start", with the graphics device and the desktop both found at the first check, 4313 ms in. So Explorer was not the hold-up: the engine's own start-up work came before the first check. Part of it was a bug: the "has the exe moved?" check copied the new task command into the config and then compared it with itself, so it never saved, and every sign-in re-registered the startup task through `schtasks.exe` (about 1 s on a busy PC). Fixed, and that check and the screen saver copy update no longer come before the wallpaper: they run once it is on screen. Warm start now: 250–300 ms, about 240 ms of it creating the Direct3D device.
- Cold start after the fix (2026-11-22, power-on, sign-in 18:26:25 → engine 18:26:26): "engine started (469 ms)", graphics ready at 2251 ms, on the desktop at 2953 ms, down from 4656 ms. What is left is mostly Windows loading the graphics driver for the first Direct3D device (about 1.8 s while the PC is busy signing in), then about 0.7 s for the window and the first frame. Explorer's desktop was ready by the first check.

## Windows' own wallpaper (2026-11-23, same Windows 11 25H2 machine, one 1920×1080 monitor)

- **What shows at sign-in** is Windows' cached copy of its wallpaper, not the file. A test on 2026-11-22 switched the running engine to a test picture; livewall handed it to Windows, and the next sign-in showed that picture for a few seconds, long after the engine had moved on. Nothing was saved to put back. This is why `deskwall.c` exists.
- **Two caches.** `SetWallpaper(NULL, path)` (all monitors, as Settings does) writes `%APPDATA%\Microsoft\Windows\Themes\TranscodedWallpaper`. `SetWallpaper(<monitor id>, path)` writes `Transcoded_000` (one per monitor) and leaves `TranscodedWallpaper` alone. The first put-back here used the per-monitor call: `GetWallpaper` reported Home.png, but `TranscodedWallpaper` still held livewall's picture, which looked like a failed restore. So: the same picture on every monitor is put back with `NULL`.
- **`HKCU\Control Panel\Desktop\WallPaper` is not updated by `IDesktopWallpaper`.** It kept naming Home.png while Windows showed livewall's picture. Check with `IDesktopWallpaper::GetWallpaper`, not the registry.
- **Spotlight** has no documented on/off call. The background type is in `HKCU\Software\Microsoft\Windows\CurrentVersion\Explorer\Wallpapers` `BackgroundType` (0 picture here) and `...\DesktopSpotlight\Settings` `EnabledState` (0 here). That 3 means Spotlight comes from community write-ups, not Microsoft; not seen on this machine. Slideshows can be saved and restored with `GetSlideshow`/`SetSlideshow` (Microsoft Q&A reports it works; not run here).
- **Packaged shells see a different log.** A shell inside a packaged app (for example a terminal hosted by a Store app) has its own copy of `%APPDATA%\livewall\livewall.log` once it has written there, so it saw a log that stopped the day before while the engine was logging normally. Read the real one through `\localhost\c$\Users\<name>\AppData\Roaming\livewall\livewall.log`.

## Web page wallpapers through WebView2 (2026-11-23, same machine, 1920×1080, runtime 157.0.4341.60)

- **No loader DLL needed.** Microsoft's `WebView2Loader.dll` only finds the runtime and calls one export of it. The installed runtime is named in `HKLM` or `HKCU` `Software\Microsoft\EdgeUpdate\ClientState\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}`, value `EBWebView` (a folder; checked in both 32- and 64-bit registry views). The DLL is `<folder>\EBWebView\x64\EmbeddedBrowserWebView.dll`, and its export `CreateWebViewEnvironmentWithOptionsInternal(BOOL, int runtimeType = 0, PCWSTR userDataFolder, IUnknown *options, handler)` makes the environment. OpenWebView2Loader and the webview/webview library do the same. It is not documented by Microsoft, so a future runtime could change it; the helper then exits with "failed" and the engine shows a built-in.
- `WebView2.h` from the NuGet package (1.0.4370.26) has C interfaces and `COBJMACROS`, so it works from plain C. It needs `<objbase.h>` first (for `interface`).
- **Costs** (a simple full-screen canvas animation, 40 circles, 60 fps by the page's own `requestAnimationFrame`; in this run the page also changed its title every frame, which adds some CPU in the browser process):

| State | Processes | Memory (private WS, all of them) | Graphics memory | CPU |
|---|---|---|---|---|
| Running | 7–8 (helper + browser) | 92–98 MB | 87–96 MB | ~38 % of one core |
| Paused (hidden + `TrySuspend`), after a few seconds | 7 | 43–78 MB | 78 MB | ~1 % of one core |
| The engine itself while a page shows | 1 | 1.4 MB | 0 (no device) | – |

  For comparison, from the sections above: a shader ~2–3 MB and a 1080p video ~14 MB of memory while drawing. Since 2026-12-06 web pages follow the frame cap in Settings (see "Making web pages cheaper" below).
- **Paused by the display.** A measuring run while the screen was off gave status 5 (`ST_DISPLAY_OFF`) for every wallpaper even with "pause when covered" off: the display state wins, as it should. Measure with the screen on.
- Killing the helper ends its browser processes too (they are its children and exit when their parent's environment goes away); none were left after four kills in a row.

### Keeping a page offline (2026-11-30, runtime 158.0.4370.45)

Checked with a test page that tries every way out and saves what it saw in its own `localStorage`, plus a listener on 127.0.0.1 that logs every request reaching it. With the internet allowed, the same page reached the listener 9 ways (fetch, beacon, image, iframe, CSS, EventSource, font, worker fetch, WebSocket) and the internet (fetch, image, `wss://`, a STUN server), so the test does see a request that gets through.
- **`WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS` works without the loader DLL.** Set in the helper before `CreateWebViewEnvironmentWithOptionsInternal`, the flags show up on `msedgewebview2.exe`'s command line.
- **The dead proxy (`--proxy-server=http://127.0.0.1:9 --proxy-bypass-list=<-loopback>`) plus the 403 for anything outside the page's folder** blocked all of these: fetch, image, CSS, font, EventSource, beacon, iframe, a fetch from a web worker, and WebSockets, to 127.0.0.1, the LAN address and the internet. The listener logged nothing. The page's own script, image, fetch and worker file still loaded. A `no-cors` fetch to the internet "succeeds" with status 0 (opaque): that is the helper's own 403 answer, which a no-cors request can't read. No lookup of a unique host name (dns-prefetch, preconnect, fetch) showed up in Windows' DNS cache. That is weak evidence, since the browser may use its own DNS client, but with a fixed proxy it hands host names to the proxy.
- **WebRTC ignores the proxy, and Edge ignores `--force-webrtc-ip-handling-policy`.** With both, a page still got a `srflx` candidate from `stun:stun.l.google.com:19302`, so it learned the PC's public address. Chromium reads that switch only in its own test shell. The browser takes the profile preference `webrtc.ip_handling_policy` (what Edge's `WebRtcLocalhostIpHandling` policy and extensions set). Written as `{"webrtc":{"ip_handling_policy":"disable_non_proxied_udp"}}` into `<data>\EBWebView\Default\Preferences` before the browser starts, it gave no candidates at all. The browser keeps the value when it rewrites the file. Because the value would follow every page in that folder, pages allowed online use their own data folder (`web-online`).

### Making web pages cheaper (2026-11-30 to 2026-12-06, runtime 158, 1920×1080 at 60 Hz)

- **Measure with the page as the visible desktop.** A wallpaper window under another one (the user's own engine sat above the test window) and a page that never reaches the screen both look cheap. `tools/webbench` adds up CPU, `GPU Engine\Running Time`, private memory and `GPU Process Memory` over the helper and every browser process, and reads the page's real frame rate back from its `localStorage` (leveldb locks part of its file while the browser runs, so read it after the page closes).
- **`--disable-direct-composition` keeps the page off the screen.** It measured −35 to −65% graphics time and up to −55% graphics memory at the same page frame rate, but the user, looking at the desktop, saw their normal picture with it and the page with the main build (2 minutes each, Win+D). PrintWindow on `Progman` showed the same: the page with DirectComposition, only Windows' wallpaper without. The page still runs (its requestAnimationFrame counts 60), so a frame rate checked inside the page proves nothing about the screen. `--in-process-gpu` gave a similar cut and is suspected of the same cause; it was not used.
- **The frame cap is a real saving.** Calling the page's requestAnimationFrame callbacks at most 30 times a second, with the page on screen, against the main build (3 interleaved rounds, medians): canvas CPU −43% and memory −76% (the page makes half the garbage); WebGL CPU −52% and graphics time −50%. CSS animations and `<video>` are not driven by requestAnimationFrame, and the browser still composites at 60, so they change little. A cap at or above the screen's rate adds no script.
- **Rejected:** low-end device mode (memory −80% on canvas, but CPU +19–35% and WebGL fell to 53 fps); no renderer accessibility and no background networking (no measurable gain); half resolution (−32 to −72% graphics time, but blurry; the user chose native resolution only).
- **A `WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS` already set on the PC is replaced.** Appending to it would let a later `--no-proxy-server` take an offline page online, or `--disable-direct-composition` hide the page. Checked: with `--no-proxy-server` set beforehand, an offline page still reached nothing.

### Settings that come with imported pages (2026-12-06)

- **Wallpaper Engine** keeps a web wallpaper's settings in `project.json` under `general.properties`, each as `{type, value, ...}`. The page sets `window.wallpaperPropertyListener` and gets `applyUserProperties(properties)` with all of them on load (later calls carry only changed ones), each read as `properties.<key>.value`. Colors are `"r g b"` with 0–1 parts, e.g. `"1 0 0"`. `applyGeneralProperties({fps})` carries the user's frame limit. Pages call `wallpaperRegisterAudioListener` at the end of the body; without it, that script stops with an error. (docs.wallpaperengine.io, web: properties, fps, audio.)
- **Lively** keeps them in `LivelyProperties.json` beside the page and calls the page's `livelyPropertyListener(name, value)` once per entry when the page has loaded: slider a number, color `#RRGGBB`, checkbox true/false, dropdown the item's index, `folderDropdown` a path relative to the page (the wiki doesn't say which slash; `/` works in a URL), textbox a string. Buttons and labels have no value to give. (Lively wiki, Web Guide IV.)
- Passing the file's text into the page as a JavaScript string for `JSON.parse` keeps the settings from running as code: a value written to break out of the string arrived as plain text.

- **`GetPrivateProfileString` drops the quotes around a whole value**, so a JSON string like `"1 0 0"` would come back as `1 0 0`. Values are stored with a `v` in front.
- **Windows' color dialog (`ChooseColorW`) deactivates the window that opened it**, so its `WM_ACTIVATE` runs again when the dialog closes, before the code after the call. Anything `WM_ACTIVATE` resets is gone by then. Found by a test that saved a color under an empty page path.
- Clicking into a Settings window from a script: `PostMessage` of `WM_LBUTTONDOWN`/`UP` at DIPs × DPI/96 works, and so do `TrackPopupMenu` menus (`WM_KEYDOWN` posted to the `#32768` window) and the color dialog (`WM_SETTEXT` on its Red/Green/Blue boxes, 706–708, then `IDOK`).

## Version check (2026-11-23)

- `GET https://api.github.com/repos/manndevani/LiveWallpaper/releases/latest` with `Accept: application/vnd.github+json` answers with the newest non-draft, non-prerelease release; GitHub requires a User-Agent (WinHTTP sends "livewall"). Without signing in, GitHub allows 60 requests an hour per IP address; livewall makes at most one a day. Only `tag_name` is read (`v0.4.0` here); a tag that isn't a plain `X.Y.Z` is ignored.

## A wallpaper per screen (2026-11-23)

- **Several windows under the icons work.** On the 24H2 layout, two livewall windows (and a web page window) can sit side by side between the icon layer (`SHELLDLL_DefView`) and the `WorkerW`, each covering part of the desktop; both draw and Explorer leaves them alone. Their order has to be kept by hand: the window for one screen right under the icons, the one for the rest below it.
- **One process per screen, not one swap chain per screen.** The engine's sources (shader, video, picture) are single objects, "one open at a time", so each screen with its own wallpaper gets a copy of the engine (`-screen`). On this PC a copy showing Dunes at 960×1080 measured 48 µs of graphics time per frame, the same as the engine's own half.
- **The monitor id.** `\.\DISPLAY1` changes with the port. The device interface path from `EnumDisplayDevicesW(szDevice, 0, &dd, EDD_GET_DEVICE_INTERFACE_NAME)` (`\?\DISPLAY#<model>#...`) is the same id Windows' own `IDesktopWallpaper` uses per monitor.

## Pictures in the sandbox (2026-11-23)

- WIC works inside the app container with no capabilities: `CreateDecoderFromFileHandle` on the one inherited file handle decodes JPEG, PNG, BMP and GIF there.
- A GIF's frames are composited in the helper and copied as a whole canvas into shared memory for each frame (a 4096×4096 limit keeps that under 64 MB). The drawing side's cost per frame in `-check` fell from 226 to 149 µs, because WIC's decoding no longer runs there.

## Screen readers and a drawn window (2026-12-06, same Windows 11 25H2 machine)

- UI Automation asks the object that `GetPatternProvider` returns for the pattern's interface again (`QueryInterface(IID_IToggleProvider)` and so on). An element that hands out `static_cast<IToggleProvider *>(this)` but doesn't answer that `QueryInterface` shows no patterns at all: every control looked like a plain button with no actions.
- Windows asks a window for its `WM_GETOBJECT` answer even with no screen reader running: on this PC something already listens system-wide, so a Settings window answering it loads `uiautomationcore.dll` within seconds of opening. The cost was nothing measurable: 13.6–14.1 MB working set and 83–85 MB private with or without it (two runs each, 40 s after opening).
- The .NET client returns an empty name, rather than an error, for an element whose control has gone; its patterns do fail (`InvalidOperationException`).
- Once, before the copy of the hits was added, a Toggle failed with "element not available" on a control that was on screen; it didn't happen again in later runs either way, so the cause isn't proven. The likely one is a question arriving mid-paint (the hit list is rebuilt during each paint), which the copy taken after each paint rules out.

## High contrast and text size (2026-12-06, same machine)

- DirectWrite doesn't apply Windows' *Text size* on its own (Microsoft's text scaling page: only menus, icons and toolbars get it in Win32); an app reads `UISettings.TextScaleFactor` itself. Reading it in Settings loads `Windows.UI.dll` and cost nothing measurable (13.4–14.2 MB working set with or without, two runs each).
- On a 1920×1080 screen at 100 % scale, the 780×588 window can grow to about 169 % before it no longer fits the work area, so the top text sizes (up to 225 %) are cut down there.

## Crash reports (2026-12-06, same machine)

- An unhandled exception filter (`SetUnhandledExceptionFilter`) set in `entry()` sees faults on any thread, and with a stack overflow too, as long as it does its work on a **new thread**: the faulting thread has only a few KB left. Starting a thread and a process from the filter worked after a deliberate stack overflow in Settings (`0xC00000FD`).
- The minidump is written from a second process (the `-crash` helper, with `ClientPointers=TRUE` and the faulting thread's id), as Breakpad and Crashpad do: their documentation calls writing it inside the crashed process "generally considered unsafe", since that process's memory may be damaged. The helper also ends the stopped process with `TerminateProcess`, so Windows' own error dialog never shows.
- Dump sizes with `MiniDumpNormal | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules`: about 100 KB for the engine; 1.1 MB after a stack overflow (the full 1 MB stack is in it).
- This PC reports Windows build **26300** through `RtlGetVersion`, which the report uses.
- `/Zi /DEBUG /PDBALTPATH:%_PDB%` (`%%_PDB%%` in a .bat) leaves the exe at the same size (301,056 bytes) and puts only `livewall.pdb` in it, not the build folder. dbghelp's `SymLoadModuleExW` with the exe and the pdb in the search path turns `livewall.exe+0x3B3C` into `test_fault+0x2C`, `crash.c:83`.
- The exe grew from 290,816 to 301,056 bytes with crash reports; CI's limit is 300 KB (307,200 bytes).

## A Wallpaper Engine scene, looked inside (2026-12-08)

One real scene package (a 4K space scene with a clock and an app dock), read with a small reader of the public `scene.pkg` format, to see what playing scenes would take. Nothing in it was run.

- `scene.pkg` is a plain archive (`PKGV0023`, then a table of name, offset and size): 165 files, 152 MB. Of that, 111 MB is one MP3 (background music) and 40 MB is 24 textures; the rest is JSON (scene, models, materials, effects, particles) and 24 shader pairs.
- `scene.json`: 64 layers. 19 pictures with effects, 5 particle systems, 3 text layers (clock, day, date), 2 sounds, 24 app dock buttons, and group layers. 33 layers carry scripts (SceneScript, JavaScript); every clock and dock layer does. Scene-wide settings include bloom, HDR, camera parallax, shake and wind.
- Textures (`TEXV0005`, then `TEXB0003` or `TEXB0004`): the big pictures hold a whole image file (a PNG inside `Background.tex`, checked; a 3840×2160 picture is 3.3 MB, far less than raw pixels), plus a few masks in R8, RG88 or DXT5.
- Shaders come as source: GLSL with Wallpaper Engine's own `#include`s, macros and JSON notes on each uniform. The `shaders/blobsSM40/*.dxs` beside the package are Direct3D bytecode, useless outside Direct3D.
- Some files the scene refers to are **not in the package**: they come with Wallpaper Engine itself. They are the basic picture and particle shaders (`genericimage2/4`, `genericparticle`), the shared shader headers (`common*.h`), particle textures (`particle/halo*`, `particle/drop`), `util/white` and two layer models. The effects themselves, built-in ones like tint, opacity, shake and water flow included, **are in the package** with their shader source (corrected 2026-12-08: an earlier count here said 8 built-in effects were missing; reading the whole package showed their `effect.json`, material and `.frag`/`.vert` inside). Effects made by Workshop authors (`effects/workshop/<id>/`) are in the package too. See SCENES.md, "Test set", for the same count over 17 scenes.
- The app dock starts programs and uses textures the user picks: something livewall doesn't do.

## Wallpaper Engine textures, byte by byte (2026-12-08)

No public document describes `.tex`, so this is read from the 440 textures in a Wallpaper Engine 2.8.42 install, cross-checked against the `.tex-json` files beside some of them. livewall's reader (`src/scene/player.js`) reads all 440 with the right byte counts.

- Little-endian. `TEXV0005\0`, `TEXI0001\0`, then int32s: format, flags, texture width, texture height, picture width, picture height, one unknown. The picture can sit in the top-left of a bigger texture (3840×2160 in 4096×4096).
- Formats seen: 0 RGBA8 (also used for files marked `rgb888`), 4 DXT5, 8 RG88, 9 R8. None of DXT1 or DXT3 in this install; generated test files (2026-12-10, below) show 6 is DXT3 and 7 is DXT1.
- Flags: 0x40 marks colour lookup tables (`materials/lut`). They carry one more int32 after the texture height and one more per mipmap.
- The other flag bits, matched against the `.tex-json` settings files beside most of the textures (2026-12-10): 1 `nointerpolation`, 2 `clampuvs`, 4 a sprite sheet or image sequence, 0x10 `srgb`, 0x80000 `alphachannelpriority`. Settings with no bit of their own (`nomip`, `nonpoweroftwo`, `bleedtransparentcolors`) show only in how the file was made.
- Then `TEXB000n\0` and the number of pictures (more than one: an animated texture). From version 3, an int32 that is -1 for raw pixels or a FreeImage file type (13 PNG, 2 JPEG) when each mipmap is a whole picture file. From version 4, an int32 that marks a video (none in this install).
- Per picture: the number of mipmaps; per mipmap: width, height, then (from version 2) "packed" and the unpacked size, then the byte count and the bytes. Packed means an LZ4 block.

### Step 1 tested again (2026-12-10)

- **DXT1 and DXT3.** A generated test picture (two-colour blocks, smooth ramps, see-through holes, an alpha ramp) saved as RGBA, DXT5, DXT3 (format 6) and DXT1 (format 7), drawn unsmoothed at 4 screen pixels per texel and smoothed at 2.5. Wallpaper Engine shows DXT3's 16 alpha steps and DXT1's see-through-or-solid alpha, so the format numbers are right. livewall's colours match to the value in every format.
- **`scene.pkg`.** The same 25 files packed as a `PKGV0023` package: Wallpaper Engine and livewall both draw it exactly as the loose folder. Stellar Silence is the one real package in the test set.
- **All 440 textures in the install.** 412 load with no error; the other 28 are the colour lookup tables, which only Wallpaper Engine's own colour-correction setting (`ccsimple`) uses, not scenes. None has more than one picture (animation comes as sprite sheets: 61, all loading). 37 hold a PNG or JPEG.
- **The sRGB flag (0x10) changes nothing.** The same textures with and without it are identical to the pixel in Wallpaper Engine, in a plain scene and in an HDR scene. Razer Bedroom and Razer Vortex carry it; livewall ignores it, which is right.
- **Open: Wallpaper Engine's texel edges are not evenly spaced in captures.** At exactly 4 screen pixels per texel, livewall's edges fall every 4 pixels; Wallpaper Engine's are mostly 4 apart but some 3 or 5 (x 376, 379, 383 … 395, 400; y 111, 126, 143), the same in all four formats. Colours are exact, only edges move, so it looks like Wallpaper Engine's picture being resampled slightly on its way to the window. It costs 0.3 to 0.6 in every comparison (the test scenes: 0.34 to 0.62) and was not traced further.
- Not covered: a texture with several pictures that is not a sprite sheet (none exist here; livewall shows the first and reports it), video textures inside `.tex` (none here; checked earlier on a generated MP4), and other real packages (this PC has no Workshop folder).

### Step 2 tested again (2026-12-10)

All 44 effect previews in the install were captured in Wallpaper Engine (1296 × 759) and compared with livewall one by one. Where a gap was found, edited copies of the preview were captured to isolate it.

- **Layer colour and opacity go on before the effects, not after.** The light shafts preview's layer has colour 0.569 and an effect that adds light. In a copy whose shader writes the effect's coordinates, Wallpaper Engine's values were exactly livewall's divided by 0.569: livewall had put the colour on the result. A copy whose shader adds 0.3 to its input gave 221 on white (1 × 0.569 + 0.3), not 145. With opacity 0.5 and a shader that writes full alpha, the white came out at 255, so the opacity went into the alpha the shader overwrote. livewall now multiplies the picture by colour and opacity before the first effect. The layer's material still puts the result on the scene: `genericimage2` with a blend mode reads the screen behind the layer, and drawing the whole material into the effect picture showed shrunken copies of the room in Razer Bedroom. Light shafts 21.4 → 0.55, Stellar 10.4 → 2.4; the other 16 scenes and 43 previews are unchanged.
- **Engine inputs livewall never filled, all read as zero before:**
  - `g_Frametime`: seconds since the last frame. The fluid simulation multiplies its emitters' push by it, so nothing moved. The cursor ripple reads it too.
  - `g_EffectTextureProjectionMatrix` and its inverse: from the effect picture's −1..1 space (y up, top of the picture at +1) to the screen's. livewall builds it as the layer's screen transform times its half size. Cursor ripple, the fluid and x-ray use the inverse to find the cursor on the layer, and depth parallax uses it for the layer's turn.
  - `g_ModelViewProjectionMatrixInverse`: the x-ray preview ships an older shader that finds the cursor with it.
  - `g_ParallaxPosition`: the cursor, with y measured from the bottom, **held inside the window**. A search over cursor positions found the best match for depth parallax at (1.000, 0.631) with the cursor recorded at (1.04, 0.632): Wallpaper Engine pins the value at the window's edge when the cursor is outside it. With the value held inside 0..1, depth parallax 21.4 → 0.69. Whether Wallpaper Engine smooths it over time was not checked; the cursor stood still.
  - `g_PointerState`: Wallpaper Engine's shaders read only its third value, which adds force while a button is held. livewall gave zero until 2026-12-26 and gives 1 there now while the left button is held (see "The mouse in effects" at the end).
- **The capture tool now records the cursor.** Wallpaper Engine follows the real cursor even when it is outside its window. The cursor's position on the window is saved next to each capture (`we_ref_ptr.txt`) and given to livewall for the comparison. In these captures it stood just right of the window (1.04, 0.63), which is where Wallpaper Engine drew the x-ray circle. X-ray 10.0 → 2.6.
- **Frame-by-frame play for comparisons.** Stills set the time and draw once, so whatever builds up over frames was missing. The player can now play a still page forward in 1/30-second steps (`runTo`). With it: motion blur 8.2 → 2.4 and the fluid 91.8 → 11.8, with no other change. The rest of the fluid gap is its chaotic flow, which no two runs share.
- **An effect's "unique" buffer is its own.** The clouds preview runs tint, clouds, a precise blur and motion blur. Copies cut after the clouds (0.55) and after the blur (0.42) matched, so the speckles came from motion blur. Its running average lives in `_rt_FullCompoBuffer1`, marked `"unique": true`; the precise blur writes its half-way picture into a buffer of the same name every frame. livewall kept one buffer per name for each layer, so the blur overwrote the average and left horizontal streaks. A unique buffer is now kept per effect, under the name the scene uses for it from outside (`<buffer>_<layer id>_<effect id>`). Clouds 3.8 → 0.45. Only motion blur and the fluid simulation declare unique buffers in the install; motion blur alone stays at 2.4 and the fluid at 11.7.
- **Wallpaper Engine runs at Ultra here.** Its `config.json` says `postprocessing: ultra`, so scenes with `hdr: true` get HDR bloom in every capture. All comparisons now run livewall with Ultra on.
- **A layer's HDR brightness goes on at the end.** Effect pictures hold 0..1, so applying a brightness above 1 before the effects clipped it. Razer Bedroom's light strips lost their glow. livewall now applies the brightness when the layer is drawn onto the scene. Razer Bedroom 4.2 → 0.8.
- **Scripts that read the clock.** Razer Bedroom's glow colours come from `Date.now()` in a script. The capture tool now saves the time of each capture (`we_ref_time.txt`), and the comparison gives that time to livewall's scripts.
- **Result**, taking the better of a 0.25-second and a 0.02-second time search, or frame-by-frame play: 32 of the 44 previews now differ by under 1 (out of 255 per channel). 8 more are under 2.5: blend, scroll, water ripple, edge detection, perspective, transform, motion blur and foliage sway. Fast-moving previews need the fine search (blend 22.9 → 1.9, Nitro 3.5 → 0.6). The other 4 are listed below.
- **Scenes** (17, with Ultra and the capture clock): 13 under 1.5 (Razer Bedroom 0.8, Eagle Flag 1.5, Ricepod 1.4, the rest under 1). Dino Run 2.1 and DNA Fragment 2.1 as before, Stellar 2.4.
- **Open:**
  - Film grain 20.1 and shine 27.1: both draw new random noise every frame, which a single capture cannot match.
  - X-ray 2.6 and the fluid 11.7 (above).
  - Neon Sunset 1.2 (from 3.6, fixed later the same day). The mountains were never wrong: their outline matches column for column. There were two causes. (1) The sky shader takes its aspect from `g_Texture0Resolution`, slot 0 being the screen copy, which it never samples. livewall gave unsampled slots no size, so the aspect was 0/0 and the clouds were lost. Unsampled screen-copy slots now get the screen's size, without making a copy. A copy without the random layers went 1.89 → 0.73. (2) The sun's stripes showed over the far mountains: see "Draw order of 3D objects". A copy of the sun shader that writes its own numbers matched Wallpaper Engine to 0.02, so the sun's maths is right. What is left is the film grain layer and the random stars (the copy without them: 0.62).
  - Shimmering Particles 10.5: its particles are placed at random. livewall runs with different random seeds differ from each other by as much (13.3 to 25.0 against Wallpaper Engine's picture, earlier measure).

## Wallpaper Engine shaders in WebGL 2 (2026-12-08)

Found by running every shader in a Wallpaper Engine 2.8.42 install through livewall's scene player (`src/scene/player.js`) in WebView2's WebGL 2. 45 of 59 shader pairs and 43 of 44 effect previews now run; see SCENES.md, "Step 2 results".

- The shaders are GLSL in the old style (`attribute`, `varying`, `gl_FragColor`), with `#include`, `// [COMBO] {json}` lines and a JSON note after each uniform (`material` name, `default`, `combo`). The macros the docs list (`texSample2D`, `CAST2`, `frac`, `saturate`, `mul`, `atan2`, `ddx` and the rest) are **not** defined in the install's headers; the player defines its own from the docs. `mul(a, b)` must be `b * a`.
- Things Direct3D accepts and WebGL 2 refuses, each found in a real shader: whole numbers in decimal maths (`x * 2`), an integer used as a test (`if (n)`, `n ? a : b`), a `vec4` put into a `vec2`, `pow(vec3, float)`, `#require` lines, names that GLSL ES reserves (`sample`), a uniform used in an included file before the shader declares it, the same uniform with different types in the two halves, and a varying with different sizes in the two halves (or read by the fragment half only). The player fixes the first four only on the lines the compiler names, and the rest before compiling.
- CRLF line endings in shader files: normalise them first, or line-based fixes miss.
- Engine values a shader can ask for include `g_Time`, `g_TextureNResolution` (texture width, height, then picture width, height), `g_TexelSize`, `g_Screen`, `g_PointerPosition` and `g_TextureReductionScale`; combos `TEXnFORMAT` and `BLENDMODE` come from the texture and the layer.
- Effect passes: see SCENES.md, "Step 2 results", for the two kinds of quad. `previous` in a pass means the effect's input; an effect's own buffers (`fbos`) have a `scale` that divides the picture size, or `fit` for the longest side.

## Wallpaper Engine particles: textures and shaders (2026-12-08)

Read from a Wallpaper Engine 2.8.42 install (302 particle files, 52 sprite-sheet textures) and checked by drawing them in livewall's scene player (`src/scene/particles.js`).

- **Sprite sheets** sit at the end of the `.tex` file, after the pictures: `TEXS0003\0`, frame count, frame width, frame height, then 32 bytes per frame (int32 image, float frame time, float x, y, then two float vectors for the frame's width and height axes). `TEXS0002` is the same without the frame width and height. The `.tex-json` beside them agrees (`spritesheetsequences`).
- **The particle shaders work without geometry shaders.** `genericparticle` and `genericropeparticle` have a second path (`GS_ENABLED` 0) that takes four corners per particle or per trail segment and builds the quad in the vertex shader. That is the path WebGL can use. Sprite corners carry centre, (u, v, rotation z, size), (rotation x, y), colour, and with `THICKFORMAT` (velocity, life 0..1). Rope corners carry start point and size, end point, spline handles, end size, end colour, corner (u, v) and start colour.
- **Rope renderers keep `genericparticle` in their material.** The player has to switch to `genericropeparticle` itself when the renderer is `rope` or `ropetrail`.
- **The shaders read engine values** `g_RenderVar0` (trail lengths, or trail segment counts) and `g_RenderVar1` (sprite sheet: frame width and height as a share of the texture, frame count, frame height/width).
- **Files leave out values that equal the default,** and the docs don't give the defaults. A shooting-star system in a real scene has no emission rate and no box size at all. The defaults had to come from Wallpaper Engine itself; see the next section.

## Wallpaper Engine particle defaults (2026-12-08)

Source: the program itself (`wallpaper64.exe`, version 2.8.42), read with Visual Studio's `dumpbin /disasm`. Only the numbers were taken, no code. Each particle part has one function that fills in every setting a file left out. It runs right after the part's name is recognised. It looks up each setting by name and, if it is missing, writes a fixed value. So the values can be read straight from the instructions next to each name.

- **Two sets of defaults.** Most of these functions get a yes/no argument and pick one of two values:
  - one set is in pixels with z = 0 (a sphere emitter's `distancemax` 256, `directions` "1 1 0", random velocity "-32 -32 0".."32 32 0");
  - the other is near 1 and includes z ("1 1 1", "-1 -1 -1").

  The pixel set is the one for 2D scenes. That is what livewall plays, so it uses that set.
- **Emitters:**
  - all: `rate` 10, `origin` "0 0 0", `directions` "1 1 0", `sign` "0 0 0", `speedmin`/`speedmax` 0; `duration`, `delay`, `instantaneous` and `controlpoint` 0;
  - sphere: `distancemin` 0, `distancemax` 256, `cone` 0;
  - box: `distancemin` "0 0 0", `distancemax` "256 256 0";
  - every emitter also gets periodic emission values: on for 2..3 s, off for 1..2 s. What switches periodic emission on was not looked into.
- **Starting values:**
  - lifetime 0..1 s; size 5..50; alpha 0.05..1;
  - colour "0 0 0".."255 255 255";
  - velocity "-32 -32 0".."32 32 0"; rotation "0 0 0".."0 0 2π"; spin "0 0 -5".."0 0 5";
  - every `exponent` 1;
  - HSV colour: hue 0..1, `huesteps` 6, saturation and value 0.5..1;
  - gusts (turbulent velocity): speed 100..250, phase 0..0.1, `timescale` 1, `scale` 1, `offset` 0, `forward` "0 1 0", `right` "0 0 1";
  - position offset: `distance` 100, `scale` 0.001, `timescale` 1, `octaves` 6;
  - control point velocity: 0.1..0.2.
- **Operators:**
  - movement: `gravity` "0 0 0", `drag` 0. The same for spin;
  - alpha fade: `fadeintime` 0.5, `fadeouttime` 0.5;
  - size change and alpha change share one function: 1 to 0, from time 0 to 1;
  - colour change: "1 1 1" to "0 0 0";
  - oscillate alpha: frequency 1..10, scale 0..1;
  - oscillate size: frequency 1..10, scale 0.8..1.2;
  - oscillate position: frequency 1..5, scale 0..10, mask "1 1 0";
  - all oscillator phases: 0..2π;
  - turbulence: `timescale` 20, `scale` 0.01, speed 500..1000, mask "1 1 0", phase 0..0;
  - vortex: `offset` "0 0 0", `axis` "0 0 1", distance 500..650, speed 2500 inside and 0 outside;
  - control point attract: `offset` "0 0 0" (the file key is `offset`), `scale` 512, `threshold` 512, `deletethreshold` 15;
  - cap velocity: `maxspeed` 100;
  - boids, collisions and "reduce movement near control point" have defaults there too. livewall doesn't run those parts yet.
- **Renderers:**
  - sprite trail: `length` 0.05, `maxlength` 10;
  - rope: `subdivision` 4;
  - rope trail: `length` 1, `segments` 4, `subdivision` 1, `uvscale` 1.
- **Child systems:** `type` "static", `maxcount` 10, `probability` 1, `scale` "1 1 1".
- **Not settled here.** These are the values the program stores, not how it uses them. Still open:
  - what `huesteps` 6 does when a file doesn't ask for it (settled: "Particle oscillators, turbulence, gusts, colours and emitter timing");
  - when periodic emission is used (settled: emitter flag 4, same section);
  - a sprite trail's `minlength`;
  - the formulas themselves, such as what turbulence's `timescale` and `scale` multiply (settled for oscillators, turbulence and gusts, same section).

## Wallpaper Engine bloom, camera shake and sound layers (2026-12-09)

**Bloom: the standard chain.**
- **Order:** set by the four materials in `assets/materials/util`, each naming the target it reads. Checked against how linux-wallpaperengine (GPL; read, not copied) chains them.
  1. `downsample_quarter_bloom` turns the full frame into a quarter-size target. It averages four samples and keeps only what is brighter than `bloomthreshold`, times `bloomstrength` and `bloomtint`.
  2. `downsample_eighth_blur_v` writes an eighth-size target, blurring across.
  3. `blur_h_bloom` blurs down into another eighth-size target.
  4. `combine` adds that onto the frame.
- **Sample spacing:** every pass is given one full-frame pixel as `g_TexelSize`. The blur shaders multiply it by 8, which is one pixel of the eighth-size target.
- **The tint is used as stored.** Wallpaper Engine starts it at 1 1 1. A scene file's value replaces that, and the bloom pass receives it unchanged. Read from `wallpaper64.exe`: the settings table loads `bloomtint`, and the code that fills the bloom material passes the three numbers as they are. So Stellar's stored "0 0 0" really turns its standard bloom off.

**Bloom: HDR scenes.**
- The docs say HDR bloom is drawn only at the Ultra post-processing setting; below that, the standard chain runs.
- The HDR passes (`hdr_downsample*`, `combine_hdr_upsample`) get a "blend" value worked out from the HDR threshold *t* and feather *f*: (*t*, *t* − *t·f*, 2·*t·f*, a constant ÷ (*t·f* + a small constant)). This is a soft knee. The strength is divided by a value worked out from the iteration count.
- Decoded fully since, see "Wallpaper Engine HDR bloom and audio input". Built as livewall's own Ultra option, off by default like Wallpaper Engine's.

**Camera shake (flat scenes).**
- **Formula,** read from `wallpaper64.exe`:
  - *t* = `camerashakespeed`² × scene seconds.
  - The direction is (cos *t*, sin 1.333*t*).
  - If `camerashakeroughness`³ is above 0.001 and not 1, the direction's length is raised to that power.
  - The result is multiplied by `camerashakeamplitude` × 0.1 × 0.1 × the scene's height (`orthogonalprojection.height`). The first version of this note left out one 0.1 (corrected 2026-12-09; see "Camera shake" under 3D models).
- **What moves:** the camera, and so the whole scene, by that many scene units.
- **3D scenes:** they use a third part, sin *t*, and no height factor. Done; see "Camera shake" under 3D models.
- **Unsure:** which of the program's two maths calls is sine and which is cosine is inferred from their order in the program. Swapping them would only change where the circle starts.
- **Open-source projects:** none draws shake. linux-wallpaperengine only reads the values.

**Camera parallax** (read from wallpaper64.exe and checked against Wallpaper Engine, 2026-12-10).
- **Settings:** the scene keeps `cameraparallax` as flag 0x100 of its flag word (+0xE0), and amount, delay and mouse influence at +0x334, +0x338 and +0x33C (read at 0x14019B0D9 onwards). A layer's `parallaxDepth` is at +0x170; it is 1 1 when the file has none (constructor near 0x1401DDCE1).
- **Only 2D scenes move layers.** Scene flag 0x8 means "orthographic size set" (cleared at 0x1401875D5 when the width or height is 0). The draw loop (0x14018AAC0) takes its parallax branch only when both 0x100 and 0x8 are set.
- **The point that follows the cursor** (frame update, 0x140189B42–0x140189CEA):
  - cursor x and 1 − cursor y, each held inside 0..1 (y up);
  - target = size × 0.5 × (1 − influence) + size × cursor × influence, plus the camera's own offset (+0xF0, set by camera paths; 0 otherwise). Size is the orthographic width and height (+0x354, +0x358);
  - with a delay above 0 the point moves min(1, (1 − delay ÷ 3) × 10 × dt) of the way to the target each frame; with 0 it jumps there. It starts at the middle of the scene (0x140188728).
  - The influence is taken as 0 while one of the app's flags 0x200200 is set, and x is mirrored with its flag 0x800; both are Wallpaper Engine's own state, not scene content.
- **Each layer moves** by amount × (origin − point) × parallax depth, in x and y, z 0. The origin and depth are those of the layer's top parent (the loop climbs the parent links, 0x14018B051), and the move is added to the view before the layer draws (0x14018B099–0x14018B14E). So children move with their top parent, which matches the docs ("only layers without a parent have a depth").
- `g_ParallaxPosition` is this point divided by the size, held inside 0..1 (0x140189CBE). That is why it looked like "the cursor held inside the window" on the depth parallax preview, which has camera parallax on.
- **Checked:** two edited copies of the depth parallax preview were captured in Wallpaper Engine with the cursor outside the window:
  - depth 1 1 at amount 0.5: the layer is shifted about a third of the screen. livewall 1.03.
  - depth 1.5 0.4, amount 0.25, influence 0.6: livewall 0.68.
- **Not checked:** the delay over time (the cursor stood still); 3D scenes, where the program moves no layers.

**Cursor hit test** (read from wallpaper64.exe, 2026-12-10).
- **Which layers:** a layer's flag word (+0x120) starts as 0x2001 (constructor, 0x1401DDC72). Bit 0x2000 is `solid` (setter 0x14019C3F0), so **layers are solid unless the file says `"solid": false`**. Bit 0x4000 is `disablepropagation` (setter 0x14019BB40).
- **The search** (frame update, 0x14018A024–0x14018A40B) goes through the scene's layers from the top down and tests only solid ones:
  - pictures and text: the ray through the cursor against the layer's rectangle (0x14019DBB0 → 0x14019D5A0). There is **no transparency test**: a see-through part of a picture still takes the click. A layer that fills the screen (+0x304 bit 2) is always hit.
  - models: the ray against the model's box in its own space (slab test, 0x140185520).
  - particle systems are not tested.
  - The rectangle is moved by camera parallax first, as it is drawn.
- **After a hit the search goes on** to the layers below, so every solid layer under the cursor gets its events. It stops after a layer that has `disablepropagation` and is visible with all its parents (0x14018A86F, 0x140185010).
- **Hidden layers:** the loop checks visibility only for that stop, not before the test, so hidden solid layers take cursor events too. Inferred from the code; no test scene shows it.
- livewall does the same (`scripts.js`, `nodesUnderPointer`). The model box comes from the vertex positions. Checked on Ricepod: the ship and the skybox at the screen's middle, the orbit ring at a corner.

**Sound layers.**
- **Fields:** `sound` (a list of files), `playbackmode`, `mintime`/`maxtime`, `startsilent` and `volume` (may be tied to a setting).
- **What is known about them:**
  - **Random mode** (from a Steam forum, not official): after each sound, wait a random time between `mintime` and `maxtime`.
  - **startsilent** (docs): without it, a sound plays when the wallpaper loads.
  - **Single mode** plays once and can be restarted by a script. This matches Dino Run's jump and coin sounds.
- **Not used:** no open-source project uses `mintime`/`maxtime` or `startsilent`.

**Settings changed while a scene runs.**
- Scenes keep their settings in `project.json` in the same form as web pages, so livewall's Customize panel and `wallpaperPropertyListener.applyUserProperties` apply to scenes too.
- **Script settings:** a script's settings (`scriptproperties`) can be tied to scene settings with `{user, value}`, like any other value. Stellar's dock switches are tied this way.

## Wallpaper Engine 3D models, cameras and lights (2026-12-09)

Read from the eight test scenes that have models (Arsenal, Audiophile, Demon Core, DNA Fragment, Fantastic Car, Neon Sunset, Retro, Techno) and checked by drawing them. No open-source project reads 3D model files. catsout's wallpaper-scene-renderer reads only the 2D "puppet" kind; linux-wallpaperengine (GPL; read, not copied) reads none.

**The model file (`.mdl`), as these scenes have it.**
- **Header:**
  - `MDLV` and four digits, then a zero byte. Seen: 0004 (Audiophile), 0013, 0014 and 0023 (Techno).
  - Three 32-bit numbers: which parts each vertex has (flags), the number of skins (material sets, usually 1) and the number of meshes. Audiophile's `grid.mdl` has two skins, and its scene object picks the second with `"skin": 1`.
- **Each mesh:**
  - one material path per skin, each ending in a zero byte;
  - a 32-bit 0;
  - the vertex data's size in bytes, then the vertices;
  - the index data's size in bytes, then 16-bit indices, three to a triangle.
- **A vertex** holds, in this order, the parts its flags name:
  - 1: position (3 floats);
  - 2: normal (3);
  - 4: tangent (4, the last giving the side);
  - 8: one texture position (2), or 0x20: two (4), the second for the light map.
- **Sizes seen:** flags 0xB = 32 bytes, 0xF = 48, 0x9 = 20, 0x27 = 56.
- **Meshes:** a file may hold several, each with its own material. Arsenal's `pistols.mdl` has six.
- **Version 0023** adds three things to each mesh:
  - after the 32-bit 0, its bounding box (six floats: lowest x, y, z, then highest);
  - then its vertex parts again (the same flags as the header);
  - after the indices, six bytes (zero in every file seen).
  - Checked on all six meshes of Techno's three 0023 files: each file then ends exactly. Versions 0015–0022 were not seen.
- **The end:** files end with one more zero byte (0014 and 0023). Puppets (2D models with bones) have more sections; they are not covered here.

**Shader inputs.**
- The vertex parts reach shaders as `a_Position`, `a_Normal`, `a_Tangent4` and `a_TexCoord`. Light-mapped shaders read both texture positions as `a_TexCoordVec4`.
- **Per frame:**
  - `g_ModelMatrix`, `g_ViewProjectionMatrix` and `g_EyePosition`;
  - `g_LightsPosition[4]`, and `g_LightsColorRadius[4]` (colour × intensity, then radius);
  - `g_LightAmbientColor` and `g_LightSkylightColor`, from the scene's `ambientcolor` and `skylightcolor`.
- **Lighting:** `generic`'s lighting (`common_fragment.h`) fades a light to nothing at its radius. The shaders written for the scenes themselves mostly do their own thing.
- **Lights:** objects with `"light": "point"`, a colour, an intensity, a radius and an origin. The docs allow four at most. These feed the older four-light arrays only; the "4" lighting takes `lpoint` lights ("Light kinds", 2026-12-09).
- **Full-screen models:** some models are full-screen backgrounds whose vertex shader ignores the camera (DNA Fragment's and Retro's `bg`). They read `g_TexelSize` as one screen pixel.

**Which side is the front, and depth.**
- **Front:** clockwise triangles face the camera, as in Direct3D. Checked on Arsenal: the other way round shows only the insides.
- **Material passes may set:**
  - `cullmode`: `normal` or `nocull`;
  - `depthtest` and `depthwrite`: `enabled` or `disabled`;
  - `blending`.
- **Depth comes from the material and the blending** (read from `wallpaper64.exe`, 2026-12-10; this corrects the 2026-12-09 note "from the material alone"):
  - A pass keeps four bytes at +0x1F0: blending, alphawriting, depthtest, depthwrite. The pass constructor zeroes all four (0x140151680), so a missing key means `normal` and **enabled**. depthtest and depthwrite: 1 means `disabled`. blending: `normal` 0, `translucent` 1, `additive` 2, `alphatocoverage` 3 (the name list at 0x140157D82).
  - When a pass starts (0x140157160), a byte of 1 calls the renderer's depth-test (+0xC8) or depth-write (+0xD0) switch with "off". Blending 1–3 goes to its blend switch (+0x128). Nothing in the scene code rewrites the bytes; the model drawer only saves and restores them (0x1401EC202, 0x1401EC68B).
  - The Direct3D 11 renderer (vtable 0x140485B90) keeps the two depth switches as bits of one byte (+0x24): bit 0 = writing off (0x14009AFD0), bit 1 = testing off (0x14009AFB0). The blend mode is a byte at +0x26 (0x14009B1F0).
  - At device setup (0x140099050) it makes four depth states, indexed by those bits: 0 = test and write, 1 = test without writing, 2 and 3 = neither. The comparison is "greater": Wallpaper Engine uses reversed depth, which orders the same as livewall's "less".
  - **At every draw (0x140099F84) the index is the depth bits OR 1 when the blend mode is 1 or 2.** So `translucent` and `additive` draws never write depth, whatever the material asks. `normal` and `alphatocoverage` follow the material. This is the renderer's own state, so it holds for particles as well as models.
  - This explains the measurement below: Neon Sunset's sun is `translucent` and asks for depth writing, but writes none, so the grid drawn after it is not hidden.
- **Draw order of 3D objects** (read from the program, the split checked against WE, 2026-12-09):
  - The scene's objects are drawn in file order. Objects whose word at +0x120 has bit 0x100 set are skipped in that pass and collected in a second list (+0x170).
  - The second list is drawn after everything else, sorted first with a stable insertion sort (0x1401865C0), largest key first. The key is the object's `origin` · a vector V from the camera object (+0x160). Objects with bit 0x200 get −∞ and so come last.
  - **Models, read from the program 2026-12-10 (replaces the model rule below):**
    - The scene's object factory (0x14018FF60) makes the object (a light gets 0x100 here, a model 0x800), calls its load method, adds it to the object list, and only then decides the second list: if 0x100 is set at that moment, the object joins it (0x140190952). The main pass skips the objects in that list; the list is drawn last, sorted (0x14018AE3F).
    - A model's setup (vtable 0x140491308, slot +0x70, which calls 0x140224C70) sets 0x100 and clears it again for any mesh whose blending is `normal` or `alphatocoverage` (0x140225231). So it marks models with no solid mesh. But Wallpaper Engine draws such models in file order: Ricepod's orbit effect (all additive, before the ship in the file) and Neon Sunset's sun and grid (all translucent). So the setup runs after the object is added, and **models keep their place in the file**. The setup is reached through a property-change dispatcher (0x1401E0xxx), so the timing itself was not traced. Putting those models in the sorted list made every 3D scene worse, with either sign of the key (Ricepod 0.09 → 0.96, DNA Fragment 1.89 → 2.14–2.30).
    - **Inside a model, meshes are sorted solid before see-through.** The setup sorts its meshes (0x140228440, the standard library's sort) with a compare (0x14021A620) that puts a mesh first only when its blending is `normal` or `alphatocoverage` and the other's is `translucent` or `additive`. Below 32 meshes that sort is an insertion sort, so each group keeps file order. 32 or more would not keep it; no scene here has that many.
    - Translucent and additive draws write no depth (above).
    - Measured before the program was read: Neon Sunset settled it. Its sun is first in the file, at z −0.711. A copy of the grid that writes its depth as a colour put the far ridge in front of the sun's lower stripes at z ≈ −2.0, fully opaque. Wallpaper Engine still shows the ridge over the stripes. Drawing the grid first can't do that, because the sun is nearer. Drawing the sun first while it writes depth hides the grid in the sun's whole square (7.59). Only the sun first without depth writing matches. Against Wallpaper Engine (old rule → new): Neon Sunset without its random layers 0.73 → 0.62 (full scene 3.62 → 1.2, with the sky fix in "Step 2 tested again"), Ricepod 1.37 → 0.09, DNA Fragment 2.14 → 1.89, DNA Fragment reordered 2.58 → 1.90, Fantastic Car 0.32 → 0.32. The other 13 scenes are unchanged. Each half alone is worse: file order with depth writing gives Neon 7.59 and Ricepod 2.87; whole models in file order without depth writing give Fantastic Car 1.41. Particles follow the same depth rule since the program was read; all 17 scenes scored the same after that change.
  - (Old, 2026-12-09.) Lights set bit 0x100 when they are created. Particle systems were read as setting it too, but Wallpaper Engine does not draw them last: checked 2026-12-09 ("Particles in 3D scenes" below). For models, livewall put the parts with a blended (not `normal`) material in the second list, with V = the view direction; a model's solid parts keep its place in the file (per part since 2026-12-09, from Fantastic Car below). This part is inferred, but it is the only rule that matches WE on all of these: DNA Fragment (solid DNA, see-through curve rectangles that write depth: the DNA must come first), Neon Sunset (the grid before the sun), Razer Bedroom, and DNA Fragment with the DNA moved after the curves in the file (2.28 against WE; file order gives 5.93). The earlier rule (every model sorted by view direction) hid the DNA behind its own background.
  - Lights are put in order the same way (a key of kind and `origin` · V) before the first four are taken. This order is not matched yet: no test scene has more than three lights.
- **Light values** (read from the program):
  - A light object keeps its colour at 0x2CC, intensity at 0x2E4 and radius at 0x2E8.
  - `g_LightsColorRadius[i]` = (colour × intensity, radius).
  - A new light starts with colour and intensity 0 and radius 1. Every light in the test scenes sets all three.
  - `g_LightsColorPremultiplied` (used only by `genericimage2` with layer lighting) packs four lights' colours, the fourth spread over the `.w` parts. What it is multiplied by is not known; no test scene uses it, and the player names it when a shader reads it.

**Rotation order** (read from the program): the object's `angles` (x at 0x140, y at 0x144, z at 0x148) build the rotation Rz · Ry · Rx with the usual signs, so x turns first. Our `trs3` gives the same matrix (checked numerically, difference 2e-8).

**The 3D camera** (read from `wallpaper64.exe`).
- **Where it is set:** `scene.json` `camera` holds `eye`, `center` and `up`. A scene with no `orthogonalprojection` is 3D.
- **Defaults:** `fov` 50, `nearz` 0.1, `farz` 10000, `perspectiveoverridefov` 95. None of the test scenes sets the first three.
- **The fov is vertical.** It is clamped to 0.1–179.9 and turned into radians. The projection is DirectXMath's right-handed perspective, with aspect = width ÷ height.
- **Orthographic:** a camera with the flat flag uses near −2000 and far 2000. This is the camera of every flat (2D) scene, so anything more than 2000 in front of or behind the camera is not drawn, although depth does not move it on screen. Checked 2026-12-09 with one particle in Shimmering Particles' scene: at z ±1990 it shows, at ±2010 it does not. livewall's flat projection does the same, measured along the scene camera's view direction from its eye.

**Camera paths** (`camera.paths`, a file like `scripts/camera_00.json`), read from the program.
- **The file** holds shots (`paths`). Each shot has a `duration` and keyframes (`transforms`: `eye`, `center`, `up`, `timestamp`, `zoom`).
  - Shots and keyframes with `"disabled": true` are left out.
  - A keyframe without a timestamp gets index ÷ (count − 1) × duration.
  - Keyframe `zoom` defaults to 1 (0x14019937C). The program blends it between keyframes and stores it on the scene (+0x114, 0x140189A4E), but it changes nothing visible: two copies of the lit test scene with every keyframe at zoom 2 and at 0.5 came out the same in Wallpaper Engine (0.08 apart, noise level) (2026-12-10). The player ignores it.
- **Playback:** the camera keeps a shot, a keyframe k and a time T in the shot.
  - While T is before keyframe k, the camera holds k; that step ends at tₖ + tₖ₊₁ (tₖ when k is the last).
  - While k has a next keyframe, the camera moves from k to k + 1 on a curve; the step ends at tₖ₊₁.
  - At the last keyframe, the camera holds it; the step ends at duration − tₖ.
  - T then grows by the frame's time. Past the step's end, k moves on if the next keyframe comes before the shot's duration. Otherwise the next shot starts at T = 0, and after the last shot the first.
- **The curve** is a Hermite curve between the two keyframes whose slopes at both ends are (b − a) ÷ 2. It is read from the constants 0.5, 3 and 1, and the s², s³ terms.
- **Demon Core:** keyframes end at 40 in shots of 300–450, so the camera moves for about 40 seconds and then holds.

**Camera shake** (read from the program; one function serves flat and 3D scenes).
- t = `camerashakespeed`² × scene seconds. The direction is (cos t, sin 1.333t, sin t). A flat camera uses 0 for the third part.
- If `camerashakeroughness`³ is above 0.001 and not 1, the direction's length is raised to that power.
- **Scale:** amplitude × 0.1 in 3D. A flat scene also multiplies by its height × 0.1. The first flat note left out that 0.1, so flat shake was ten times too strong; fixed.
- The offset is added to both the eye and the point it looks at, after the path (or the still camera) has placed them. It runs for every kind of camera.

**Reflections** (read from the program).
- **What draws into it:** objects with `"reflected": true` are drawn into `_rt_Reflection`, a screen-sized target, before the scene. It is cleared to the scene's `clearcolor` with alpha 1, and its depth is cleared too.
- **The reflection camera:** the view is multiplied by the mirror in the plane y = 0 (scale 1, −1, 1). The program also negates the projection's y scale and turns the triangle winding over, for its own target layout.
- **Who reads it:** materials list `_rt_Reflection` as a texture and sample it at the pixel's own screen position: Fantastic Car's and Audiophile's floors (`grid`), and `generic2` with `REFLECTION`.
- **In our player:** the reflection camera is built as WE builds it (y scale negated), and with the y turn at the end of every vertex shader (below) its triangles keep the normal winding. Checked on Fantastic Car (1.73 against WE): the car and its wheel show in the floor under it.

- **Corrected 2026-12-11** (see "Twenty-two Workshop scenes"): a missing `reflected` counts as true, and the flag-8 objects left out are those whose own material samples `_rt_Reflection`. The note below is the first reading.
- **When the pass runs:** the program reads `"reflected"` per object and keeps those objects in a list. The pass (clear, then draw) is guarded by a scene flag that is set when any object reports a certain flag bit (8), which was not identified. A material may sample `_rt_Reflection` with nothing reflected: Arsenal's floor (`generic` with `REFLECTION`) adds the target × 0.35. With nothing drawn into it, the target can only hold the clear colour, black in Arsenal, so it adds nothing. The player makes the target whenever a model material samples it, and clears it every frame.

**Tilted layers in flat scenes.** Any object, not only a model, keeps x, y and z angles and gets the same Rz · Ry · Rx rotation. Under the flat camera depth is dropped, so a flat layer tilted in x or y looks squeezed, and particles' own z movement shows on screen. Shimmering Particles tilts three particle systems by about 23°, −17° and 3° around y. The player now builds every layer's full 3D transform. For flat layers it keeps only the x, y and translation columns, which equals the old 2D matrix when nothing is tilted (checked on 1000 random parent and child pairs, difference 4e-7).

**Engine aliases.** `_alias_lightCookie` is the default texture of a slot (`g_Texture7`, or 5 in particles) that only the `LIGHTS_COOKIE` combo uses. No shader in this version samples it, so nothing needs to be loaded for it. The player now names an `_alias_` texture only if the compiled shader really reads it.

## Wallpaper Engine HDR bloom and audio input (2026-12-09)

Read from wallpaper64.exe 2.8.42 and scenescript64.dll. Written in our own words; nothing copied.

**HDR bloom** (Ultra post-processing only, which is off by default):
- It runs whenever the scene asks for HDR. *Corrected 2026-12-14* (this first said "only with Ultra on"; see "Closing the rest"): without Ultra it runs on the normal frame, so only what reaches its threshold glows. Ultra adds the floating-point frame and the layer brightness. Scenes without HDR get the standard chain.
- Materials, all from `materials/util`: `hdr_downsample_bloom` (bright pass), `hdr_downsample`, `hdr_upsample`, `hdr_upsample_cubic`, then `combine_hdr_upsample`. A display in HDR mode uses `combine_dhdr_upsample` instead.
- Defaults when the scene leaves them out: strength 2, threshold 1, feather 0.1, scatter 1.619, iterations 8.
- Level targets: the smaller side of the screen is halved until it reaches 0, at most 8 levels, each a float texture half the size of the one before. The number used is the scene's `bloomhdriterations`, at least 1 and at most the levels there are.
- The bright pass gets:
  - strength = `bloomhdrstrength` ÷ (*f*(`bloomhdrscatter`, max(levels, 2) − 2) + 1), where *f* is the C runtime's `powf` (its code was recognised);
  - a soft knee from threshold *t* and feather *k*: (*t*, *t* − *t·k*, 2·*t·k*, 0.25 ÷ (*t·k* + 0.00001));
  - `bloomtint`.
- Passes and their sample offsets (`g_RenderVar0` = (+x, +y, −x, −y), sampled at the four diagonal corners):
  - bright pass: the frame into level 0, offsets of 1 full-size pixel;
  - each smaller level *i* from level *i* − 1, offsets of 2^*i* full-size pixels (one pixel of the level read);
  - back up, for *i* from the smallest to 1: level *i* added onto level *i* − 1, offsets of 2^*i* full-size pixels (half a pixel of the level read), times `bloomhdrscatter`. The bicubic version is used while *i* ≥ levels − 2, so for the two smallest.
  - last: level 0 added onto the frame.
- The last pass converts to linear light and multiplies by a value the renderer gives it, for a screen that takes linear light. livewall uses the material's `LINEAR` version instead, which gives the same picture on a normal screen. *Inferred:* the program's value there was not read.
- The frame for these scenes is a floating-point target (format numbers 22 or 26 by a flag, the levels 27), so layers can be brighter than white.

**HDR brightness** (the per-layer brightness of HDR scenes):
- The docs: it over-brightens a layer and changes the picture only when the user has HDR on.
- Older image materials (no `version` combo) multiply by `g_Brightness` themselves, with a 0..2 slider that is older than HDR, so it works without Ultra too.
- Newer ones (`"version": 2`, as Razer Bedroom's waves) have no brightness input; they multiply only by `g_Color4`. So with Ultra the brightness has to come in through that colour. *Inferred* from the shader and the docs; where the program fills `g_Color4` was not found.
- With Ultra on, Razer Bedroom's waves (brightness 3 and 4) reach about 14 × white in the frame and glow.
- Seen in scenes: Razer Bedroom (threshold 1, feather 0.1, scatter 1.62, strength 2.5); Shimmering Particles (threshold 0.7, feather 0, scatter 1.13, strength from its glow setting).

**Audio input, capture side** (a thread in wallpaper64.exe, using WASAPI loopback itself):
- Gain is `audioinputvolume` (config.json, default 50) × 0.02.
- FFT length N = 64 × max(sample rate ÷ 44100, 1) × a size factor; M = 64 × a bin factor frequency bins are used. Where those two factors are set was not found (no direct writes); they matter only for the step-6 capture.
- Bins 1..M−1 go into 64 slots per channel. The slot grows as a power of the bin's position (so low frequencies get more slots) and never jumps more than one slot past the last. Each bin is weighted by a raised cosine window term and the slot keeps the largest weighted magnitude.
- All 128 values (left 64, then right 64; a mono device copies left to right) are scaled by gain × 0.001 × M ÷ (N ÷ 2), then handed over under a lock. There is no smoothing here.

**Audio input, per frame** (the render side, for each wallpaper):
- The 128 values form 16 groups of 8. A group's peak is the largest of its 8, but at least 0.333 × the overall peak.
- If the overall peak is below 0.0001, everything shown is 0 (silence). When sound starts after silence, every group's gain starts at 1.
- Each group's gain moves toward its peak by at most the frame time, at full rate going up and half rate going down (the frame time is capped at 1 s).
- Each value is divided by its group's gain (at least 0.001), then followed with rate min(20 × frame time, 1). The shown value moves toward that by at most 40 × frame time per frame, up or down.
- The 64-value spectra are the shown values. The 32-value ones take the larger of each pair of neighbours, and the 16-value ones the larger of each pair of those. They feed the shader inputs `g_AudioSpectrum16/32/64Left/Right`.
- Scripts get `registerAudioBuffers(16|32|64)` with `left`, `right` and `average` arrays, read from the same data each frame. The average is (left + right) ÷ 2.

## Particle head start (2026-12-09)

- A particle system's `starttime` runs it ahead before the scene starts. Shimmering Particles' dust motes have 50 s.
- The player ran those 50 s and left the system's clock at 50. The next frame, at a few seconds, looked like a step back in time, so the system started over and ran the 50 s again: 1,500 steps every frame, about 204 ms. Shimmering ran at about 2 frames a second.
- Fixed: the clock goes back to 0 after the head start. A frame now takes about 2 ms of processor time.
- In the browser pane even an empty animation callback runs only about twice a second while the page is emulated at a fixed size, so frame rates must be measured with `gl.finish()` around `render()`, not by counting frames there.

## Wallpaper Engine's "4" lighting, and the last shader fixes (2026-12-09)

Read from `wallpaper64.exe` 2.8.42 and checked by compiling every shader in the install with its own default settings (not with none: `LIGHTING` defaults to 1 in the "4" shaders, so a test with no settings missed them).

- **PerformLighting_V1 is not in any file.** `generic4`, `chroma4`, `foliage4`, `fur4`, `genericimage4` and the particle shaders call it, but Wallpaper Engine writes it into the shader itself. The program holds it as pieces of text: one block per light, with the light's number as a constant. Each block adds `ComputePBRLightShadow` (from `common_pbr_2.h`) for that light. The `ambient` parameter is passed on as the base reflectance.
- **One array per light kind**, each a `vec4` per light:
  - point: `g_LPoint_Color` = (colour × intensity, radius) and `g_LPoint_Origin` = (position, exponent);
  - spot: `g_LSpot_Color` (as point), `g_LSpot_Origin` = (position, cos(inner cone)), `g_LSpot_Direction` = (the light's x axis, cos(outer cone)), `g_LSpot_Exponent.x` = exponent. The light fades between the two cones with `smoothstep`. Cone angles are in degrees.
  - tube (`g_LTube_OriginA/OriginB/Color`) and directional (`g_LDirectional_Color/Direction`) also exist; their packing was not traced in full.
  - shadow and cookie versions (`g_LFeature_Shadow…`, combos `LIGHTS_SHADOW_MAPPING`, `LIGHTS_COOKIE`) also exist.
- **Light fields:** colour 0x2CC, intensity 0x2E4, radius 0x2E8, exponent 0x2EC (JSON `exponent`, 2 when not given), inner cone 0x2F0, outer cone 0x2F4.
- **What the player does:** it writes its own `PerformLighting_V1` for point lights (`"light": "lpoint"`; see "Light kinds" below), with arrays sized to the scene's `lpoint` lights. A hidden light gets colour 0. Other kinds are named as missing; they come with step 9.
- **Other fixes, each from a real shader:**
  - Direct3D system values declared as `gl_` names (`in uint gl_InstanceID;`, `varying uint gl_ViewportIndex;`): the declaration of a GLSL built-in is dropped, and any other `gl_` name becomes a plain variable.
  - `texSample2DBackBuffer(s, uv, size)` and `texLoad2D(s, uv, size)`: the program defines them only for Direct3D (`Load` at uv × size). The player maps them to `texture` and `texelFetch`.
  - Also handled: `clip(x)` (drop the pixel when any part is below 0), a decimal given to a vector (`vec2 t = 1.0;`), a `uint` compared with a decimal, and a function of the shader's own given a longer vector (overloads that pass on the first parts).
- **Result:** 53 of 54 shaders compile, with lighting on and off. The one left is `puppettexturechannels`, which needs `BLENDROWCOUNT`, a value the engine sets for puppets.
- **Texture slots a shader never reads** are left empty. Stellar's material names `_rt_shadowAtlas` in a slot its compiled shader doesn't use, so the player had reported missing shadows that were never drawn. Fixing that also cut Stellar's frame copies from 19 to 9.
- **`g_NormalModelMatrix`** (a `mat3`, read only by the "4" shaders) was never set, so normals were zero and lit models drew black. The player now gives it the inverse transpose of the model matrix's 3×3 part, the usual normal matrix. How Wallpaper Engine builds it was not traced: its uniform switch sends that id to the default case. Test (a generated copy of Arsenal with `generic4` materials): frame mean 16.7 with the two point lights, and 0.7 with their intensity at 0, from the sky light alone.
- **Regression caught by the scene test:** the overloads for a shader's own functions had also caught built-ins (`clamp(x, 0, y)` in `hdr_downsample_bloom`), which skipped the older whole-number fix and broke HDR bloom in Razer Bedroom and Shimmering. Overloads are now made only for functions the shader defines.

## Particle parts decoded from Wallpaper Engine's program (2026-12-09)

Read from `wallpaper64.exe` 2.8.42 (each operator's step code and the code that fills in its defaults), then checked against the program's own preview scenes in `assets\scenes\particleelementpreviews`. Our code in `particles.js` is written from these notes, not copied.

**Movement.** Each step: speed += gravity × dt, position += speed × dt, then speed × (1 − min(drag × dt2, 0.9999999)). `dt2` is a second, scaled step that some parts use; its scale is not decoded yet, so the player uses dt.

**Boids.** For each particle, with stride = ⌊count ÷ 200⌋ + 1, it looks at every stride-th other particle, starting at (frame + index) mod stride, so each frame sees a different set.
- Separation: a neighbour closer than the separation threshold adds (offset) × (threshold ÷ distance − 1).
- Alignment and cohesion: neighbours closer than the neighbour threshold give their average speed and place.
- Change in speed = separation average × separation factor + (average speed − own speed) × alignment factor + (average place − own place) × cohesion factor, all × stride × dt2.
- Flag 1 (on by default): if the new speed is above both the old speed and the max speed, it is cut to the max speed.

**Collisions.** A hit particle is put back on the surface, then: bounce adds normal × (normal · speed) × (−1 − bounce factor); slide removes the speed along the normal; stop zeroes the speed; delete ends the particle. Flag 2 also stops its spin; flag 1 makes the shape follow the control point.
- Plane: hit when normal · position < distance (default plane 0 1 0, distance −150).
- Sphere: hit inside the radius (default origin 0 −200 0, radius 50).
- Bounds: the scene's four edges as planes, moved into the layer's own space.
- Quad: only a particle that crossed the rectangle since the last step, front to back, inside both half-sizes, is hit; it is pushed back 1.05 × its depth. Default origin 0 −150 0, size 200 × 200 (half of each is used), plane 0 1 0, forward 0 0 1.
- Box: read from the file but does nothing in 2.8.
- Model: the model's skeleton becomes capsules, one per bone (a segment with a radius). A particle inside one is pushed to its surface; the last capsule hit wins. With more than 10000 particles only every n-th group of four is tested per frame (n = ⌊count ÷ 10000⌋ + 1). A model with no skeleton gives no capsules, so nothing collides; how a bone's capsule size is worked out was not traced, since the player doesn't load skeletons yet.

**Map sequence around a control point** (initializer). Defaults: count 32, bounds 0..1, repeat, axis 0 0 1. The k-th particle sits at angle (bounds start + range × t) × 2π on a ring around the axis, t stepping by 1 ÷ count; repeat wraps t, mirror turns the step around. Speeds are drawn per axis as min + random × max (that is how the program does it): x along the ring, y outwards, z along the axis.

**Map sequence between control points.** t steps by 1 ÷ (count − 1) from the start point to the end point. bulge = 1 − (2t − 1)². Flags: 1 scales the sideways spread by bulge, 8 adds an arc (arc direction × bulge × length × arc amount, default 0.3 and 0 1 0), 2 scales the speed by bulge, 4 makes the middle bigger (size × (1 − r + r × bulge), r default 0.9).

**Vortex v2.** Defaults in 2D: distances 500..650, speeds 2500..0, centre force 1, ring radius 300, ring width 50, ring pull distance 50, ring pull force 10; an empty axis means 0 0 1. Flag 1 measures distance across the axis only, flag 2 holds particles at their distance (centre force), flag 4 pulls them onto the ring.

**Remap value and remap initial value.** One value (lifetime fraction, size, opacity, speed, rotation, angular speed, distance to or place between control points, times, time of day, colour, position, velocity, a control point, the offset or direction to it, the layer origin) is read, mapped from its input range to 0..1 (flag 1 clamps), shaped (none, sine, square, saw, triangle, simplex noise, fractal noise; scale default 2, octaves 3), mapped to the output range (flag 2 clamps), then set into, multiplied with, added to or taken from the output value. The initial version does it once, on the birth values. Noise lanes x, y and z use the particle's own random number with fixed different seeds. Lifetime fraction and the times can't be written.

**Inherit value from event.** A child made by a particle's event copies (or multiplies, or adds) colour, opacity, both, speed, size, rotation or spin from that particle. The operator does it every step (default: colour and opacity); the initializer once at birth (default: colour).

**Layer image emitter.** The source layer is drawn as usual (with its effects), read back from the GPU, and every pixel with alpha ≥ 127 is kept with its colour and its place (pixels from the layer's centre, y down, at the middle of the texel). Each new particle starts on a random kept pixel, moved by the source layer's transform into the particle layer. Emitter `flags`:
- 0x10000: the particle's colour is multiplied by its pixel's colour;
- 0x20000: the picture is read again every second (for moving layers);
- 0x40000: the particle gets the speed of its pixel as the layer moves (place now minus place last frame, over the frame time), times speedmin..speedmax;
- 0x80000: the start is moved by a random offset in offsetmin..offsetmax.
For puppet layers each pixel also follows its bone (see "Puppets: the file and the motion, checked in WE").

**Particle file `flags` (top level):** bit 1 is world space. This is inferred: the editor's labels are "Worldspace", "No frame blending" and "Perspective", and the scenes that set bit 1 (firework hit bursts) are the ones that must stay where they were made.

## Particle time steps (2026-12-09)

Read from `wallpaper64.exe` 2.8.42: the operator step takes the frame time `dt` and a second value, `dt2`.
- `dt2` = min(0.025 ÷ T, 1)^0.7 × `dt`. Below 1/40 s per frame it equals `dt`; at 30 frames a second it is 0.82 × `dt`, at 20 it is 0.62 × `dt`. Movement drag, boids and the vortex v2 spin use it, so slow frames don't damp too hard.
- T is a scene value that is also what the layer image emitter divides a pixel's movement by to get a speed, so it is the frame time.
- When another scene value is between 1 and 20, the whole operator step runs twice with half of `dt` and half of `dt2`. What that value is was not found. The player instead cuts any frame longer than 1/30 s into steps of at most 1/30 s, which only matters for frames slower than 30 a second.

## Particle oscillators, turbulence, gusts, colours and emitter timing (2026-12-09)

Read from `wallpaper64.exe` 2.8.42. "r" below is the particle's one random number (the same one the remap noise uses as its seed); "age" is the particle's age in seconds.

- **Oscillate alpha and size:**
  - frequency f = min + r × (max − min) and phase φ = min + r × (max − min) use the same r;
  - value = scalemin + r × (scalemax − scalemin) × (1 + sin((φ + age) × f)) / 2. The phase is added to the age before multiplying by f, and r also shrinks the swing.
  - Alpha is multiplied by the value; when blended, by lerp(1, value, weight).
  - Size is multiplied by the value; when blended, by 1 + weight × value (not a lerp).
- **Oscillate position:**
  - amplitude A = scalemin + r × range (times the blend weight when blended);
  - each frame it moves by A × (sin(P × f) − sin((P − dt) × f)) with P = φ + age;
  - x and z use that P; y uses P + 2π × r. Each axis is multiplied by its mask.
- **When an operator is "blended":** WE runs a separate blended version only when the blend-in end is above 0.01 or the blend-out start is below 0.99, and one of the ramps (or the gap between them) is longer than 0.01. The weight itself is the usual in-ramp × out-ramp over the life fraction.
- **Turbulence:**
  - speed = (speedmin + r × (speedmax − speedmin)) × audio level × blend weight × dt2;
  - phase = r × (phasemax − phasemin) + scene time × timescale. `phasemin` itself is never added.
  - Noise inputs are (position + phase) × scale. The x velocity reads noise(x, y, z), y reads noise(z, x, y) and z reads noise(y, z, x). Only axes with a non-zero mask are read.
  - The noise is the textbook 3D simplex noise: Perlin's permutation table with a mod-12 copy, 12 edge gradients, corner falloff (0.6 − d²)⁴ and a final factor 32.
- **Gust (turbulent velocity random):**
  - phase = phasemin + random × (phasemax − phasemin) × audio level;
  - angle = noise1D((phase + scene time) × timescale) × π × scale + offset. noise1D is the textbook 1D simplex noise with the same table: falloff (1 − d²)⁴, gradients ±1..8 and a factor 0.395.
  - "forward" is turned by the angle around "right" (the standard counter-clockwise axis-angle matrix) and times speedmin + random × (speedmax − speedmin).
  - The result also goes through the emitter control point's rotation; livewall's control points have none.
- **Audio response:**
  - Available on emitters (rate), gusts (phase range), turbulence (speed), vortex and vortex v2 (both speeds).
  - `audioprocessingmode` 1 reads the left channel, 2 the right and 3 the average of both. The peak is taken over `audioprocessingfrequencystart`..`end` (bands 0..15 of a 16-band spectrum, swapped if reversed).
  - t = (peak − bounds[0]) / (bounds[1] − bounds[0]), clamped to 0..1, then (3 − 2t)t², raised to `audioprocessingexponent` (2 when missing) and clamped to 0..1.
  - No WE asset or test scene uses it, so it is untested against WE.
- **HSV colour random:**
  - The hue step is (huemax − huemin) / (huesteps − 1), or / huesteps when the range is a whole number of turns (within 1/360). The hue is huemin + k × step, with k a random whole number 0..huesteps.
  - With the stored default of 6 steps, a range that is not whole turns can reach past huemax. huesteps 0 gives a single hue.
  - The colour is HSV→RGB with hue × 6 wrapped by fmod; a negative or invalid hue gives grey.
  - Like colour random and colour list, it multiplies the particle's colour instead of setting it.
- **Emitter timing:**
  - Order: emit; then, while the delay is above 0, count it down; otherwise count the duration down when it is above 0. When the duration reaches 0 it becomes −1, and rate emission stops. Duration 0 means forever.
  - **Periodic emission is on when the emitter's flags have 4** (all six periodic emitters in WE's assets set it). It is on for a random time from the min/max periodic duration. Each "on" brings the instantaneous burst back and resets the per-period count; then it is off for a random time from the min/max periodic delay. It starts on, at the first frame.
  - The burst count is subtracted from the rate's running count, so a burst delays the steady stream by burst ÷ rate seconds.
  - Flag 2 allows at most one particle per frame from the rate. `maxtoemitperperiod` caps only a periodic emitter's rate particles.
  - The rate is multiplied by the audio level.
- **Simpler operators checked the same day:**
  - alpha fade (in until `fadeintime`, out after `fadeouttime`, both fractions of the life) and size/alpha/colour change match what livewall had. Where fade-in and fade-out overlap, WE joins the two values by OR-ing their float bits; livewall now does the same.
  - Cap velocity matches; blended, it is lerp(1, min(1, maxspeed / speed), weight).
- **Vortex (the first one):**
  - centre = control point + `offset`; flag 1 removes the part of the offset along the axis (the axis is normalised when loaded);
  - speed = speedinner + t × (speedouter − speedinner), with t = (distance − distanceinner) / (distanceouter − distanceinner) clamped to 0..1, times audio level and dt2;
  - velocity += normalise(offset) × axis × speed every frame. It is a push, not a steer. livewall had it turning the velocity, the other way round, and without `offset`.
- **Control point attract:**
  - inside `threshold`, velocity moves toward the point by scale × (1 − distance / threshold) × dt2. livewall had a constant pull with dt and added `offset`, which WE reads but never uses.
  - Flag 2: the pull is never more than the distance.
  - Flag 1: a particle whose path this frame (previous to current position) passes within `deletethreshold` of the point gets its age set to its lifetime, so it dies.

### Particle child systems: origin, angles and scale (2026-12-09)

Read from WE's program (the child loader and the code that makes a child system):
- **The matrix:** each child entry gets a 4×4 matrix: rotation from `angles` (radians; X first, then Y, then Z, the same order as object angles), each of its three axes multiplied by `scale`, and `origin` as the move. Also read: `type`, `probability`, `maxcount` and `controlpointstartindex`.
- **Placement:** a new child system keeps this matrix. Its own transform is translate(place) × matrix, where the place is the particle's position for event children.
- **Drawing:** the particle vertex shader builds each sprite in the system's own space and then applies the model matrix. So in a child that is not in world space, the scale shrinks everything: sprite size, spread and movement. Rotation turns the sprites too.
- **Emission:** the emitter applies a control point's matrix to new particles' places and directions only when the system is in world space or the control point is not 0. The direction is turned, then normalised and given back its speed.
- **Assets:** only the magic glyphs preset uses this (a static child at 0.55). Its preview now shows the smaller glyph ring that WE shows.

### Light kinds, and lit particles (2026-12-09)

Read from WE's program:
- **Two kinds of point light.** The program maps light names to kinds with a table: `lpoint` 0, `lspot` 1, `ltube` 2, `ldirectional` 3, and `point` 5. A new light starts as kind 5.
- **The "4" lighting.** The code that packs lights for `PerformLighting_V1` switches on the kind: 0 point, 1 spot, 2 tube, 3 directional. Any other kind is skipped, so a `point` light never lights the "4" shaders or lit particles.
- **Which scenes use which.** Scenes made with the current editor use `lpoint` (the model editor template, the collision-model particle preview). Older scenes with `generic` materials use `point`.
- **Our player was wrong:** it gave `point` lights to the "4" lighting. It now gives `lpoint` lights to the "4" lighting and `point` lights to the older arrays. Whether WE's older arrays also take `lpoint` lights was not traced.
- **The generated `generic4` test scenes** (copies of Arsenal) were changed to `lpoint`. With `point` lights WE would have left them unlit.
- **Lit particles** (`genericparticle` with `LIGHTING` 1): the shader turns each sprite's normal toward the eye (or uses its normal map), then adds `PerformLighting_V1` to ambient × colour.
  - The player compiled this already, but never passed the light values to particle draws. It does now.
  - The collision-model preview (the only asset with lit particles) shows its orange halos lit by its one `lpoint` light over a black ambient; before, they drew black.

### Light kinds and the light config (2026-12-10)

Read from wallpaper64.exe and checked against Wallpaper Engine on edited copies of the lit test scene.
- **How many lights the "4" shaders get comes from the scene file**, `general.lightconfig`: `point`, `spot`, `tube`, `directional` (and `pointshadow`, `spotshadow`, `spotcookie`, `spotshadowcookie`, `directionalshadow`). The values are packed 4 bits each (0x140187B7A onwards), so 15 per kind at most. The editor writes the number of lights; WE's model editor scene has `{"point": 2}`.
  - **Without it there are no lights at all** in `PerformLighting_V1`: the lit test scene (two `lpoint` lights, no light config) captured in WE comes out almost black (mean brightness about 1, against 17 with `{"point": 2}`). livewall now does the same: 0.02 and 0.10 against WE.
- **Packing** (0x140190C80, a switch on the kind at 0x1401910F2): the scene's light list is sorted (0x140186990: kind, then the light's shadow and cookie flags, then origin · a camera vector), hidden lights are skipped (0x1401910D6), and each kind fills its slots in that order:
  - point: `Color` = (colour × intensity, radius), `Origin` = (position, exponent).
  - spot: `Color` as point; `Origin` = (position, cos inner cone); `Direction` = (the light's x axis, cos outer cone); `Exponent.x` = exponent. The cones are in degrees, 20 and 30 when not given.
  - tube: `Color` as point; `OriginA` = (position, exponent); `OriginB` = the light's transform applied to (2, 0, 0): **the tube runs 2 units along the light's x axis**. That vector is set when the light is made (0x140190474) and no scene key changes it.
  - directional: `Color` = (colour × intensity, 1); `Direction` = minus the light's x axis.
  - Defaults when the file has none: radius 1, exponent 2.
- **The shader text** (strings in the program) has one loop per kind. Spot: `spotCookie = smoothstep(cos outer, cos inner, −dot(normalize(lightDelta), Direction))`, multiplied into the colour. Tube: `lightDelta = PointSegmentDelta(worldPos, A, B)`. Directional: `ComputePBRLightShadowInfinite`. Both functions are in `common_pbr_2.h`.
  - The player put its generated function right after `ComputePBRLightShadow`, before the directional helper in that file, so directional lights failed to compile. It now goes after the last helper.
- **Checked against WE** (edited copies of the lit test scene): two spot lights with different cones 0.03, two tubes at different angles 0.05, one directional light 0.14.
- **Not done:** shadows and cookies (the `…shadow` and `…cookie` counts). The sort order is not matched: the player keeps file order. That only matters when a scene has more lights of a kind than its light config allows.

### Layer lighting and the older four-light values (2026-12-10)

Read from wallpaper64.exe and checked against Wallpaper Engine.
- **Slots:** each `point` light has a slot 0..3 (+0x2C8). Every frame it writes its slot (0x14025D1F0): colour × intensity and radius into `g_LightsColorRadius`, and its position into `g_LightsPosition`. A hidden light writes colour 0 and radius 1 and keeps its slot (0x14025D288). livewall gives the slots to the first four `point` lights in file order; how the program hands out slots was not traced.
- **`g_LightsColorPremultiplied`** (`genericimage2` with `LIGHTING`, a lit picture layer) is built from those slots (0x1400D99B1): entry k = colour k × radius k², for k = 0..2. The fourth light's colour × radius² goes into the w parts of the three entries (red, green, blue), which is how the shader reads it. The shader has no falloff of its own (`ComputePBRLight` in `common_pbr.h`), so the radius² is the only size term.
- livewall now gives these values to picture layers as well as to models.
- **Checked:** a flat preview scene with its picture's material switched to `genericimage2` with `LIGHTING` 1 and four `point` lights of different colours and sizes: livewall 0.4 against WE, all four lights showing.

### Puppets: what is known so far (2026-12-10)

Checked later the same day against WE on generated test puppets and on two Workshop puppets (see "Puppets: the file and the motion, checked in WE" below).
- **Vertices** use the same flag-driven layout as 3D models, with two more parts: 0x800000 bone indices (4 × uint32) and 0x1000000 bone weights (4 × float), after position, normal and tangent and before the texture position. The common flags are 0x01800009 (52 bytes: position, indices, weights, UV) and 0x0180000F (80 bytes, with normal and tangent).
- **Skeleton section** (`MDLS`, read at 0x1402624AF; only the first 4 letters are compared, and the version comes from the digits): a 32-bit bone count (at most 128). Each bone has a name string, a 32-bit flags word (bone +0x64), a 32-bit parent index (+0x60), a size-prefixed 64-byte rest matrix (+0x20) and a JSON string (physics settings, +0x68). Versions 2 and up add a block after the bones.
- **Animation section** (`MDLA`, 0x140263970): an animation count. Each animation has an 8-byte id field, a name, a mode string (loop, mirror, single), fps (float), a length in frames, a 32-bit value, and one track per bone. A track is a 32-bit flags word, then a byte size, then frames of 9 floats (position, angles, scale). The program then bakes the frames into tables of (length + 1) entries per bone (from 0x140263F84). Versions 2 and up add per-bone data first.
- **Shader side:** `genericimage2` with `SKINNING` and `BONECOUNT` reads `g_Bones[BONECOUNT]` (one 4×3 matrix per bone) and blends four bones per vertex. `SKINNING_ALPHA` adds `g_BonesAlpha`, and `MORPHING` adds blend shapes.
- **Scene side:** the image's model file names the puppet (`"puppet"`), and the layer lists its playing animations in `animationlayers`. The program also has an editor-data section `PUED0002` and `morph_` names.
- Read for ideas only (GPL-2.0, not copied): catsout's wallpaper-scene-renderer reads versions up to these. It leaves the version-2+ blocks unexplained, and in it rotations are slerped and position and scale are blended linearly.
- **Loader read further (2026-12-10).** An image model's `puppet` must be a string. It is skipped on `fullscreen` (layer flag 2) and `passthrough` (0x20) layers (0x1401FBB91). The file goes to its own loader (0x140261880), not the 3D one. In order:
  - Header: `MDLV` with the version digits, vertex flags, skin count, mesh count.
  - Each mesh: the skins' material strings; from version 4, a 32-bit word (another one if its bit 2 is set); from 15, the mesh's own flags; from 17, floats; then the vertex and index blocks, each prefixed with its byte size. Version 23 adds a further per-mesh block (0x140261BD7).
  - From version 13, tagged sections follow, of which only the first 4 letters are compared. `MDLS` and `MDLA` each start with a 32-bit end offset into the file (0x140261770).
  - Each animation: an 8-byte id, name, mode, fps, length, a 32-bit word and a track count. Each track: a 32-bit word, then a byte-size-prefixed run of 9-float frames. From `MDLA` version 2, a per-bone block follows.
  - The program's own tags are MDLV0023, MDLS0004, MDLA0006, MDAT0001, MDLE0002, MDMP0001 and PUED0002 (editor data, used only in the editor). **MDMP0001 holds a puppet's blend shapes (morphs)** (2026-12-13): the one Workshop scene found that says it uses blend shapes (3491889918, MDLV0023) has an MDMP0001 section, and its meshes' morph counts are 0. 146 models on this PC and 24 from eight scenes that blink have no MDMP: most puppets blink with bones or texture channels.
- **Why the first test file was ignored (2026-12-10).** It was named `models/pup.mdl` beside the image's `models/pup.json`. When the scene is opened for editing, WE first looks for `<puppet path without its extension>.json` as the editor's own puppet data (PUED), and this found the image's model file instead. Renamed to `pupmesh.mdl`, the same file deforms. Probes with 200 bones, a missing file and a broken header all gave the same plain picture, which pointed to this.

### Painted mask parts (2026-12-11)

A texture slot whose shader note lists `components` (genericimage2's PBR mask: metallic, roughness, reflection and emissive in R, G, B and A) turns on each part's combo (`METALLIC_MAP` and so on) when the texture file marks that part as painted: TEXI flag bit 0x100000 for the first part, 0x200000 for the second, and so on. The material's own combos don't list them. The Knight demo's mask has flags 0x00300002 (metallic and roughness painted), the plain masks 0x2.
- **Checked in WE (2.9.0.3)** on still copies of the Knight demo. With the mask as saved, roughness 0 and 1 look the same (0.3, noise). Adding bit 0x400000 (reflection map, whose blue channel is 0) removes the reflection exactly like turning reflection off (0.15). With only 0x100000, roughness changes the picture again (10.8).
- The player had left these combos off and drew the armour with the material's single metallic and roughness values. The difference from WE was 9.7, and 0.5 after the fix. The program's list of parts is read at 0x1402A763B; the code that checks the bits was not traced.

### Mip-mapped screen copy (2026-12-11)

`_rt_MipMappedFrameBuffer` is made at the screen's size asking for 15 mip levels (0x14017223A). Measured in WE on the Knight demo:
- **It holds the last finished frame,** not the screen so far: the reflection then shows the knight's own dark armour, as in WE. Difference with reflection on: 1.4 using the screen so far, 0.5 using the last frame (the same as with reflection off). The scene has no bloom, so whether the copy is taken before or after bloom is not known. The player takes it before.
- **`g_Texture3MipMapInfo` is the level count less 5:** with only the metallic part painted and roughness 1, the best blur level is 6 at 1296×759 (11 levels) and 5 at 656×399 (10 levels). Neighbouring values are clearly worse. The value-filling code was not found.

### Puppets: the file and the motion, checked in WE (2026-12-10)

Read from WE's reader (0x140261880 and the section readers after it), then checked on generated puppets captured in WE 2.8.42 and on two Workshop puppets in WE 2.9.0.3 ("Puppet Warp Test" 2541606883 and "Knight (Puppet Warp PBR Demo)" 2515150033, both MDLV0013/MDLS0001/MDLA0001).
- **Vertex parts,** in memory order, as mask:bytes (tables at 0x140484A20 and 0x1404849B0): 1:12, 0x10000:16, 0x2000000:12, 2:12, 4:16, 0x800000:16 (bone indices, 4 × uint32), 0x1000000:16 (weights), 8:8, 0x10:12, 0x20:16, 0x40:8, 0x80:12, 0x100:16, 0x200:8, 0x400:12, 0x800:16, 0x1000:8, 0x2000:12, 0x4000:16, 0x20000:8, 0x40000:12, 0x80000:16, 0x100000:8, 0x200000:12, 0x400000:16, 0x8000:16. Each mesh has its own flags from version 15.
- **Each mesh:** skin strings; from version 4 a word (and another if its bit 2 is set); from 17 six floats; from 15 the mesh's flags; the vertex and index blocks; from 21 two optional blocks, each behind a flag byte; from 23 a morph count.
- **Sections:** a tag string, then a 32-bit absolute end offset. WE continues from that end after each section, so unknown parts are skipped safely; an empty tag ends the list. Both Workshop files are padded to exactly 1 MiB (the knight with 0xCD fill bytes after the last section).
- **Skeleton (`MDLS`):** per bone a name, a word, the parent (all ones for none), a 64-byte column-major rest matrix **relative to the parent**, and a JSON string. From version 2: attachments, an optional inverse-matrix block, and morph entries.
- **Animation (`MDLA`):** id (8 bytes), name, mode, fps, length, flags, track count; each track a word and (length + 1) frames of 9 floats (position, angles in radians, scale). Versions 2 to 6 add blocks listed in the code. **Every version then ends each animation with its events: a count, then a time (float) and a name for each.** A generator that left this count out made WE read the second animation from the wrong place.
- **Angles to rotation:** R = Rz·Ry·Rx (0x140263F84 bakes a quaternion per bone per frame).
- **Skinning:** bone matrix = (parent's animated world × the frame's local pose) × inverse(rest world), where rest world = parent's rest world × rest. The frame holds the whole local pose, rest offset included (`sh_pupk`, a three-bone chain: difference 0).
- **Timing:** frame = time × fps, wrapped by the length; frames floor(f) and floor(f) + 1 are mixed (frame "length" leads back to 0). Ten frames captured 2.4 s apart all fit (`sh_pupt`).
- **Mixing two frames:** position and scale linearly; rotation as a straight mix of the quaternions, then normalised (nlerp). Mean difference 0.012 against 0.675 for slerp and about 2.2 unnormalised.
- **Animation layers:** the pose starts at the rest pose; each visible layer, in the file's order, moves it toward its own pose by its blend (nlerp after each step). Blends 1 then 0.5: half and half (difference 0). 0.6 then 0.5: 0.3, 0.5 and 0.2 of the rest pose (0.016; normalising only once at the end gives 0.883; weighting the first layer first gives 2.9). One layer at 0.5: half way from the rest pose (0.033).
- **Workshop puppets in the player:** the Puppet Warp Test matches WE within 1.3 (two moments). The knight's puppet bends the same. Its armour lighting differed (13.6) until the painted mask parts and the mip-mapped copy were fixed (2026-12-11): now 2.8 and 4.7 at two moments, the rest being random particles.
- **Play modes, checked in WE 2.9 (2026-12-11).** The mode string sets bits of the animation's flags (0x14029C221): "mirror" 1, "single" 2. Generated puppets at 0.2 frames a second, 24 captures 2.9 s apart, each fitted to a frame number:
  - **mirror** runs from frame 0 to frame "length" and back (a period of 2 × length frames); one start time fits all 24 captures within 0.004 of a frame. Bouncing at length − 1 is off by 2 frames.
  - **single** runs once and stays on frame "length" (difference 0 from then on).
- **Turning the shorter way (2026-12-11):** a bone turning 0 → 3.6 rad between two frames goes through −1.34 rad half way (the shorter way, by flipping the second quaternion when their dot product is negative), not +1.8; five captures fit within 0.07.
- **Effects on a puppet (2026-12-11):** the effects work on the puppet's texture, and the posed mesh then shows the result with the layer's material. A tint and a skew effect matched WE exactly (difference 0). Drawing the posed mesh into the layer's picture first was wrong: parts bent outside the layer's rectangle were cut off, and overlapping parts lost their blending (5.9 and 13.5).
- **Off-centre puppets (2026-12-11):** an anchor other than the centre moves the mesh as it moves an image's quad (top-left: difference 0).
- **WE 2.9 crashes on a puppet file that ends right after its last section** (fast fail at 0x1402BE58E: it reads one more tag string and finds no end). 2.8.42 read them. The program's own files are padded to 1 MiB; generated test files now end with an empty tag.
- **An effect whose material and shaders aren't in the project** (WE 2.9 keeps them in the effect's own folder under assets, and the editor copies them into the project) is silently left out by WE. The player still finds them under assets.
- **Not checked yet:** the flags-bit-1 animation block and morphs.

### Cast shadows: spot, point and directional lights (2026-12-10)

None of the 19 default projects casts shadows, so this was checked on edited copies of the pistols preview scene (`sh_spot`, `sh_point`, `sh_dir`, each with a copy that has no shadow), captured in WE at 1296×759.
- **Which lights:** `lightconfig` keys `spotshadow`, `pointshadow` and `directionalshadow` (2 bits each, at most the kind's own count) give the shadow slots. A light needs `castshadow: true` (default false). Lights that cast shadows sort first in their kind (0x140186990), and the shader's loops run the shadow slots first. A model casts unless `castshadow` is false; see-through (`alphatocoverage`) parts are cut by their albedo.
- **The atlas** `_rt_shadowAtlas` is one depth texture packed in rows up to 8192 wide (0x14019371B). A square is 256 (quality 1–2), 512 (3) or 1024 (4) pixels (0x14025D3E0). Order: point lights, spot lights, then three squares per directional light. Read with comparison and linear filtering; `PerformShadowMapping` takes 9 samples about one texel apart.
- **Drawing it:** the shadow rasterizer states (made at 0x1400991BD) carry a slope-scaled depth bias of −4 for WE's depth direction. In ours +4 matches WE in all four test scenes; −4 or none leaves dotted self-shadow on the floor.
- **Spot:** the light's camera looks along its x axis with a 1/tan(outer cone) perspective, from 0.05 to its radius. The look-up matrix has −0.0005 added to its z offset.
- **Point:** six faces packed 2 × 3 in its square, field of view 94° (quality 1–2), 92° (3) or 91.2° (4) (0x140193344). The look-up values are the projection's depth terms, with −0.00333 on the offset.
- **Directional: three cascades** (0x1401912A0). From `cascadedistance0..2` (c0, c1, c2) each cascade gets a width d and depth e (0x14025D370): (c0, 4·c1), (c1, 4·c1), (c2, max(1.5·c2, 4·c1)). The box is centred d/2 ahead of the camera, along its forward direction with half its part along the light removed. It is moved back to whole texels (d / square size) along the light's y and z axes, and is orthographic: ±d/2 wide, ±e/2 deep. The shader picks the first cascade that holds the point (`CalculateProjectedCoordsCascades`); outside all three is lit.
- **Result:** mean difference against WE is spot 0.030, point 0.041, directional 0.069; the same scenes without shadows differ by 0.03–0.05. Switching the shadow on or off in WE changes the picture by 0.11 (point) to 1.05 (directional).

### Fur shells and alpha-to-coverage (2026-12-10)

Checked on an edited copy of the pistols scene (`sh_fur`: one pistol part switched to `fur4`, 9 shells), captured in WE.
- **Shells:** a shader with an `INSTANCECOUNT` combo is drawn that many times in one instanced draw. WE keeps the combo's value with the compiled shader (0x1400D5A52). `fur4.vert` pushes shell `gl_InstanceID` out along the normal by `id / (INSTANCECOUNT − 1) × furdistance × albedo alpha`. The material's fur-quality choices are 5, 9, 13 and 21 shells.
- **Alpha-to-coverage:** a pass whose blending is `alphatocoverage` (blend value 3) is compiled with `ALPHATOCOVERAGE=1` (0x140154BC1). With `GLSL` set, `ApplyAlphaToCoverage` drops pixels under half alpha. The player did not set the combo before, so fur shells (and any other alpha-to-coverage material) were drawn solid.
- **Shadows:** fur casts through `shadowcasterfur4`, whose pixel shader is empty, so the whole base mesh casts with no alpha cut.
- **Result:** mean difference 0.15 against WE (0.05 for the same scene without fur); the rest is along single hair edges.

### Lighting in Wallpaper Engine 2.9 (2026-12-11)

WE 2.9.0.3 changed how the "4" shaders are lit; the player's 2.8 code stopped compiling on its shaders (shadowed scenes drew nothing). Read from its program and headers, then checked against captures in WE 2.9.0.3.
- **`SHADERVERSION` is 82** (0x1402A8089). Headers switch on `SHADERVERSION >= 70`: the shadow atlas and light cookie become named samplers `g_TextureShadowAtlas` and `g_TextureLightCookie` in `common_pbr_2.h` (the shaders' own `g_Texture6`/`g_Texture7` are only declared below 70). Morph data comes from a Direct3D byte buffer under `HLSL && SHADERVERSION >= 70`; WebGL has none, so the player takes the texture path there.
- **`PerformLighting_V1`** is still written into the shader by the program (generator at 0x1402A3000–0x1402A4C80), but as one loop over a list of all point and spot lights (`g_LCluster_Origin/Color/Direction/Extra`, counts in `g_LCluster_Counts`: x point+spot, y tubes after them), not one loop per kind. Direct3D picks each pixel's lights from a grid (`g_LClusterData`, 256 lights); the OpenGL text loops over the whole list (32 lights, `LEGACY_CLUSTER_LIGHTS` in `common_pbr_legacy.h`). Directional lights keep `g_LDirectional_Color/Direction`.
- **A light's four values:** Origin = position, radius; Color = colour × intensity, exponent; Direction = spot axis, cone scale (a tube's far end); Extra = cone offset, flags, shadow index, penumbra. The cone is smoothstep(0, 1, −cos × scale + offset) (a point light: scale 0, offset 1). Flags: 1 shadow, 2 cookie, 4 spot projection (else point faces).
- **Shadows:** spot and point shadows read `g_LCluster_Projection`, `g_LCluster_ProjectionTransform` and `g_LCluster_PointProjection` by the light's shadow index; `g_LFeature_ShadowProjection*` now hold only directional cascades, three per light from index 0. `CalculateProjectedCoordsPoint` takes a per-face scale in Direction.xy (1/tan of half the face's field of view). The soft-shadow (PCSS) branches need `SHADOW_PCSS_ENABLED`; captures match the plain path, so the player leaves them out.
- **`NATIVEBLENDPREP`** replaces `ALPHATOCOVERAGE`: 1 for additive (fog turns black), 2 for alpha to coverage (0x14027264C), 3 and 4 for other blend modes (jump table at 0x1401F7F7C). Without it fur shells drew their cut-away parts (fur 0.66).
- **Result against WE 2.9:** spot 0.03, point 0.04, directional 0.07, fur 0.19, Knight 1.13; lit scenes and the other demos unchanged.

### Text: outline, blur, drop shadow and background (2026-12-09)

Read from WE's program (the text object's property table, its constructor, the style builder and the font material setup). The font shader itself is `assets/shaders/font.frag`.
- **Options and defaults:** `msdf`, `outline`, `blur` and `dropshadow` are bits 1, 2, 4 and 8 of one flag word. `opaquebackground` is bit 2 of another word; that word also holds `limitwidth` (4), `limitrows` (8) and two more. Defaults:
  - `outlinethickness` 4, `outlinecolor` black;
  - `blursize` 6;
  - `dropshadowsize` 6, `dropshadowopacity` 1, `dropshadowcolor` black, `dropshadowoffset` (4, 4);
  - `backgroundcolor` black, `backgroundbrightness` 1, `padding` 32 a side, `maxwidth` 500, `maxrows` 1.
- **The style:** outline = max(thickness, 1) when on; blur = max(blursize, 0.01) when on; shadow = max(size, 0.01) when on; the offset counts only with the shadow.
- **Combos:** any of the four flags draws the text from a distance field (`MSDF` 1).
  - `OUTLINE_ENABLED` when the outline is at least 1;
  - `BLUR_ENABLED` when blur > 0;
  - `DROP_SHADOW_ENABLED` when the shadow size > 0 or the offset is not zero.
- **The glyph atlas:** glyphs are drawn at 32 pixels per em, with 24 pixels added to each cell (12 a side). The distance range is 24 pixels, as `MSDF_RANGE`.
- **Render values:** sizes are multiplied by 32 / point size × 0.24 (= 7.68 / point size). Since text is drawn at point size × 300 / 72 pixels per em, and 0.24 × 300 / 72 = 1, this means the thickness, blur, shadow size and offset in the file are in layer pixels, turned into atlas pixels. Then:
  - `g_RenderVar0` = (24, outline ≤ 5.1, blur ≤ 6, shadow ≤ 6). If outline + blur > 5.1, the outline becomes max(5.1 − blur, 0).
  - `g_RenderVar1` = (outline colour, offset x ≤ 6); `g_RenderVar2` = (shadow colour, offset y ≤ 6). The offset has only an upper limit.
  - `g_RenderVar3.x` = shadow opacity.
- **Background:** a flat-colour quad (`materials/fonts/fontbackground.json`, shader `flat`) in `backgroundcolor` at the layer's opacity. With effects, the layer's target is cleared to that colour instead. `backgroundbrightness` multiplies the colour only in HDR scenes. Padding (at most 512 a side) is added to the text's size only with the background. **Wrong, corrected 2026-12-14:** the text's picture is padded without a background too ("Text glyph advances").
- **Scene flag 0x2000 is HDR** (the flag that adds the `HDR` combo). The same test makes particle `instanceoverride.brightness` count only in HDR scenes; livewall applied it always and now follows WE.
  - The colour override has a further path (flag 0x200000, then a step through HSV) that was not traced; it is listed as open in SCENES.md.
- **What livewall does:** instead of WE's per-glyph MSDF atlas, it builds one distance field of the whole text from the drawn coverage (an exact Euclidean distance transform). The field is 4 times finer than WE's atlas, and it reports the atlas-sized resolution to the shader, so all of WE's distances come out the same. A single-channel field rounds very sharp corners a little where WE's three-channel field keeps them.
  - Test (a generated scene with WE's NotoSans): outline, drop shadow, blur, background and `msdf` alone all draw.
- **Particle instance colour at run time (2026-12-09):** WE applies an instance's overrides through a small per-system list of steps (14 kinds) that rescale the initializers' values (counts, sizes, lifetimes, speeds, colours).
  - The colour step re-tints the `colorrandom` and `hsvcolorrandom` colours in HSV: hue + (new hue − the system's base hue), wrapped; saturation and value shifted the same way and kept in 0..1.
  - This runs only when the system has a colour set while the scene runs that differs from the instance colour by more than 0.0035 in a channel (for example, from a script). Static scenes never take it, so livewall's plain multiply by the instance colour matches them. **Wrong, corrected 2026-12-11:** an `instanceoverride` colour does re-tint ("Twenty-two Workshop scenes", Shadows' light shafts).
  - The system's base colour is `colorn` in the particle file (and `hascolor`); neither appears in any of WE's own particle files.
- **The re-tint, read in full (2026-12-10, 0x1401D15A0):** the step's colour mode depends on whether the particle file sets `hascolor`. Without it (every one of WE's own files) the system gets flag 0x200000 (0x1401C5AF9) and particles are **multiplied** by the set colour × brightness, as livewall did. With it, the multiplier is the brightness alone and the set colour **re-tints** the colour initializers instead:
  - `colorrandom` (0x1401D1A71): min and max are turned into HSV (grey or black gives hue and saturation 0), moved by (set colour − the file's `colorn`) in HSV, the hue wrapped with floor and saturation and value clamped to 0..1, and turned back.
  - `hsvcolorrandom` (0x1401D212B): the three ranges are centred on the set colour: hue min = set hue − range/2 (not wrapped); saturation and value start at set − range/2 clamped to 0..1, and their range is cut so it ends at 1.
  - livewall now does both. No test scene has `hascolor`, so nothing here was compared with WE.

### Twenty-two Workshop scenes side by side with WE 2.9 (2026-12-11)

Eighteen scenes were added to the four already tested, all subscribed from the Workshop, copied (never changed in place) and captured in WE 2.9.0.3 (`wecap.ps1`). Each was then compared with the player at the best-fitting time (mean difference out of 255; table in SCENES.md). What the comparison showed:

- **Package name.** A scene's package is its scene file's name with `.pkg` (`gifscene.json` → `gifscene.pkg`, 0x14012A5C0), not always `scene.pkg`.
- **System fonts.** A font path `systemfont_<name>` maps to a fixed table of Windows font files (0x140593270): arial, calibri, cambria (`.ttc`), comic, consola, micross (for `sansserif`), segoeui and verdana; anything else falls back to `arial.ttf` (0x1401B8969).
- **TEXS0001** stores the frame rectangle (x, y, width, height) as 32-bit integers; versions 2 and 3 use floats.
- **GIF textures** hold one picture per frame, each in its own image of the texture, and the frame list's `image` picks it.
- **Video textures in TEXB0003.** That version has no video field. Flag 0x20 marks a texture whose first mipmap is a whole MP4 file. The program's header check accepts flag 0x20 only with format 0 (raw bytes) and without flag 0x40 (0x14016818B). Among 2,347 textures (the install plus 22 scenes), exactly the 3 TEXB0003 files with MP4 data have it.
- **`orthogonalprojection` `auto`** (0x14017989B) skips width and height and sets flags 0x18: the scene takes the size of what it holds. Taking the bounding box of the picture layers matched WE on Aesthetic City (125 → 0.05).
- **Unique buffers on a fullscreen layer** are named `<buffer>_fullscreen_<effect id>`, not after the layer id.
- **A passthrough layer** (`composelayer`, `passthrough: true`) with effects and a `colorBlendMode` is put on screen through `materials/util/effectpassthrough` (genericimage3, normal blending, `g_Texture4` = `_rt_FullFrameBuffer`, mixed by `ApplyBlending`). With all its effects off it draws nothing: its own material fills its picture, not the screen. Drawing it anyway covered Lonely Cat with a magnified corner (41.6 → 1.9).
- **A layer that names its own `_rt_imageLayerComposite_<id>_a`** gets its current effect input.
- **Solid layers** (`models/util/solidlayer.json`, shader `flat`, bit 0x200 of +0x3D0, 0x140260F2A) give their colour and alpha to their effects. The program treats them like `passthrough` layers when choosing how to draw (bits 0x220, 0x140246512). Pixels draws its audio bars on a solid layer with alpha 0; drawing the flat colour without the effects made a white box.
- **A `text` user setting** is only a label in the settings panel (the Workshop scenes' 15 `text` settings hold HTML text and pictures; typed input is `textinput`, 13 of them). A value bound to it keeps its own value (Pixels binds an empty text to one whose stored value is `false`; WE shows nothing).
- **Script volume.** `thisLayer.volume` exists on sound layers. `instanceoverride` values can have their own scripts.
- **Direct3D's lenient shader rules** that Workshop effects rely on, now converted:
  - float op int gives float, and uint against int gives uint;
  - a vec3 used as a vec2 is cut short;
  - `%` on floats is a truncating fmod;
  - `.r` on a scalar is allowed;
  - a repeated varying is ignored;
  - `texSample2D` with 3 or 4 coordinates uses `.xy`;
  - the HLSL names `float2`…`float4x4`, `int2`…, `uint2`… and `bool2`… exist.
- **Blend modes** 26 = Hue and 30 = Tint (max(base) × blend), from WE's `shaders/common_blending.h`.

- **Reflections, corrected.** A missing `reflected` key counts as true (0x140184BE0); lights and sounds are never drawn. The program leaves out objects with flag 8 (0x140184BEF). **Read in the program (2026-12-11):** a model gets flag 8 when one of its mesh materials samples `_rt_Reflection` (0x14025C9AA). Each material pass looks up the names of the texture slots its compiled shader actually uses (the slot list ending in 0xFF, 0x140199BFC) in a table of screen pictures (0x140001AC0: `_rt_Reflection` 1, `_rt_FullFrameBuffer` 2, `_rt_MipMappedFrameBuffer` 8, `_rt_FullDepthBuffer` 0x20) and ORs the numbers into its flags. Any object with flag 8 makes the scene create the mirror picture (0x14017A6C9 → 0x14017219F). The same pass flags give object flag 0x40 (mip-mapped copy) and 0x2000 (depth). Measured:
  - Tank's floor (its own object) mirrors the tank, which sets nothing: 6.8 → 2.2.
  - Arsenal's pistols share a model with the floor that samples the mirror and stay out: 0.50, against 0.93 when mirrored.
  - Only a slot the compiled shader samples counts: `generic2` lists `_rt_Reflection` as a default slot even with REFLECTION off.
  - Fantastic Car went 1.61 → 0.46 with the same rule.
- **Instance colour on particles, corrected.** An `instanceoverride` colour does re-tint, also in scenes that never change it. Measured on edited copies of Shadows' light shafts (additive, override 0.6 0.73 0.77):
  - without the override the shafts are yellow, like the file (29.6, 23.4, 6.8 added);
  - with it they are blue at the override's own hue, 0.60 : 0.90 : 1;
  - red shafts (200..220, 20..40, 20..40) with the same override come out at 0.61 : 0.93 : 1.
  - **Read in the program (2026-12-11):** it runs when the set colour (the instance override's at +0x88C, or a script's) differs from the system's own colour by 0.0035 or more in a channel (0x1402060D4). `colorrandom`'s reference is the middle of its range / 255 (0x1401D8EF2). At spawn each end of the range is moved in HSV by (set − reference): hue wrapped, saturation and value clamped to 0..1, and an end with saturation under 0.01 takes the set hue as it is (0x1401E764D–0x1401E78E2). A system without `hascolor` (flag 0x200000, 0x1401DA068) is then also multiplied by the set colour × brightness, one with it by brightness alone (0x1401E71A3). The earlier `hascolor` note (moved from `colorn`) was wrong: the reference is always the range's middle. `hsvcolorrandom` (0x1401E7C9F) matches the earlier note. A colour operator also has a re-tint step (0x1401E7DA3); not yet followed.
  - The measured rule agrees: each colour initializer's range is moved in HSV by (set colour − the middle of its own range), then multiplied by the set colour as before. That gives about the override squared (0.60 : 0.90 : 1), and 1.9× the old brightness against 2.06× measured. A white override changes nothing. Shadows 4.06 → 3.13, Angel 16.9 → 12.8. Not checked: `hsvcolorrandom` and colour operators (`colorchange`) under an override.
- **Refracting particles** (`REFRACT` 1, `genericparticle`) multiply by `g_Texture3`, whose default is `_rt_FullFrameBuffer`, the screen so far. Particles must get named targets like layers do. Left empty, they drew black drops in rain.
- **Composition layers with children.** Read in the program (2026-12-11): each object adds itself to its parent's list of children (+0x1A8, 0x1401770C6). An image layer with children draws them into its own picture (0x140248690); with `passthrough` (bit 0x20 of +0x3D0) it keeps the scene's camera, so the children land where they would on screen (0x1402487DF). A layer without `passthrough` uses its own flat camera instead; livewall doesn't do that case yet. Measured: a passthrough layer with effects takes in its children: they are drawn into a clear picture, which its effects work on, and the screen behind is kept. Workshop authors use an "Adjustable Composition Layer" this way to move a group with one effect. Lofi's sign is small and corner-pinned by its composition's `perspective` effect. Drawn the other way it was large and showed the background inside the warp. Lofi 5.9 → 0.75. With every effect off, or hidden, the children draw as usual. (Corrected 2026-12-27: the picture starts clear only with `"copybackground": false`, as in Lofi; see "See-through in pictures and groups".)
- **Scenes that follow the clock.** Day and night pictures (Bunk), "time adaptive" colours (Balatro) and clocks (Godzilla) depend on the time of day. A comparison must run the scene at the moment WE was captured. The capture tool saves it (`we_ref_time.txt`), and the test player now takes `clock=<ms>`. Run at noon against night captures, Bunk scored 27.2 and Balatro 31.1; at the capture's time, 1.39 and 0.95.
- **How close WE is to itself.** A second capture of the same scene sets the floor for scenes with random particles or motion (no time alignment): rain 9.3, Jinx 12.5, Angel 18.8, Godzilla 18.9, Tank 9.9, Pixels 5.4, Shadows 4.1, Lofi 2.6, Gaze 2.2. Our rain (10.0), Jinx (5.5), Pixels (5.7) and Shadows (3.1) are within it.
- **Angel: the fire was not the gap (checked again the same day).** The "+22 red in WE, +10 in livewall" was measured in one region of one capture. The fire is a few huge random sprites, and WE's two captures put its glow on opposite sides of the figure. Over the whole frame, the fire adds +6.4 to +9.7 red in WE's two captures and +5.8 to +7.9 in livewall. A WE copy without the fires and the post-processing layer scores 13.5 against livewall, with WE against itself at 12.3. The whole scene's 12.8 is below WE's own 18.8. Nothing was changed.
  - The post-processing layer is a white `tint` (blend mode 0, so the layer turns white) put on screen with `colorBlendMode` 26 (Hue). That recolours the whole picture to hue 0 (red) with its own saturation and lightness, as WE's `BlendHue` in `common_blending.h` does.
  - **Pre-run (`starttime`), read in the program:** `starttime` is stored with the system (0x1401D9C3D). Before the first frame the system is stepped until that time in steps of 0.05 s, or 0.2 s with 500 or more particles (0x140209320). These steps are not multiplied by the instance's `rate`. Frame steps are (`[+0x884]`, 0x14020A461). livewall does the same. So Angel's smoke (`rate` 0.24) takes about 18 s to fill up, in WE as well.
  - A colour range re-tint also exists for a system-wide offset (step type at 0x1401E7DA3: set − a stored reference HSV, kept per system). What reads it was not found. The editor code at 0x1401D8AA0 works out a system's "own colour" from its first colour initializer (range middle, HSV middle or list), or from `colorchange` when there is none. Whether the player uses that as the system colour wasn't traced. For Angel's fire it makes no difference, because re-tint then red multiply gives pure red either way.

### Animation `random` and timeline events (2026-12-10)

- **`random`** (in an animation's `options`) sets flag 4 on the animation (0x1401A8CA5); nothing that reads it was found. In WE, two layers with the same 100-second slide, one with `random`, stayed exactly in step, in two separate runs. It changes nothing visible for a keyframe animation; livewall ignores it.
- **Events** are stored in the animation's `options` as `events: [{ frame, name }]` (WE's editor, `EditorAnimationEventsModalCtrl`); the player had looked one level up. WE's script runtime (`scenescript64.dll`) has the callback `animationEvent`, and WE's docs say it goes to the scripts on the same layer as the animation, with the script's own value, for timeline, puppet, model and camera-path animations. What it returns is written back as from `update()`.
  - livewall fires an event when the animation's time passes its frame (going forwards or, in mirror mode, backwards) and calls `animationEvent({ name, frame }, value)` on every script of that layer. Checked on a generated scene: two events reached the layer's script in order.

## Step 5: animations, video textures, playback control (2026-12-09)

- **Keyframe animations** (`"animation"` on any value): `options` holds `fps`, `length` (frames), `mode` (mirror, single, else loop), `startpaused`, `random`, `wraploop` and `name`; ignored unless fps > 0. Channels `c0`..`c3` hold keys (`frame`, `value`, `back`/`front` handles used only when `enabled`, `step`). `relative` adds the still value to each key. With `wraploop`, a closing key at the length copies the first key. The program bakes one value per whole frame (cubic Bezier, solved for t by halving steps until |x − f| < 0.01), then blends linearly between frames. Time moves by dt × rate: single stops at the end, loop wraps, mirror turns at each end. Implemented in `src/scene/animation.js`.
- **Particle instance `rate`** is the system's speed (it multiplies the time step, at least 0.01), not an emission factor; `count` alone scales emission. The player had this wrong; fixed.
- **Video textures:** TEXB0004 adds an int after the picture-file type; non-zero means the mipmap is a whole MP4 file, and only then each mipmap starts with three ints and a text before width and height (program, and RePKG, MIT). Played in a muted looping video element; checked with an ffmpeg-made test texture.
- **Scene colour correction is not scene content.** Keys `wec_e`, `wec_con`, `wec_brs`, `wec_sa` (value / 50), `wec_hue` (value / 100 − 0.5), `wcc_v` (LUT name under `lut/`) and `wcc_amt` (/ 100) are added to every wallpaper's properties by WE's own settings screen and stripped on save. The shader `ccsimple` gets params = (brightness², contrast^0.5, saturation^0.5, hue). The pass runs only when enabled and something differs from neutral, or when a LUT is named with an amount above 0. livewall would need its own per-wallpaper setting for this.

## Side-by-side with Wallpaper Engine: how to capture it (2026-12-09)

- `wallpaper32.exe -control openWallpaper -file "<project.json>" -playInWindow <title> -width W -height H -borderless` opens a wallpaper in its own window and leaves the desktop alone; the running WE takes the command. The window's picture is 16 × 39 pixels bigger than asked (1280 × 720 gives 1296 × 759). `PrintWindow(hwnd, dc, 3)` captures it. Closing the window (WM_CLOSE) leaves WE running.
- `-control pause` does not pause that window, so frames are lined up afterwards: the player's time is searched (0–15 s in 0.25 s steps, then 0.02 s) for the smallest average difference. Scenes captured 5 s after opening line up at about 6.36 s, the same for every scene, so WE's clock starts about 1 s before its window is ready.
- First results at 1296 × 759 (mean difference per channel, out of 255, at the best time): Audiophile 0.21, Demon Core 0.16, Razer Vortex 0.20, Arsenal 0.80, Beach 0.94, Deep Space 0.97, Stellar 1.41, Fantastic Car 1.86, Ricepod 2.90, Retro 3.05, Neon Sunset 3.64, Eagle Flag 4.21, Dino Run 4.24, Razer Bedroom 4.60, Techno 8.57, DNA Fragment 22.9, Shimmering Particles 75.9. Scenes with random particles cannot reach 0; anything above about 3 needs a look.
- Shimmering Particles: the `dust motes` system is far too bright and its circles far too big. Not caused by the instance alpha override (our output is the same with alpha 1 or 10; WE gets only slightly brighter with 10). Particles at z > 0 lie behind the camera (eye at z 0 looking at −z); hiding them brings the tone closer but the circle sizes and spread still differ. Open.
- **Don't open WE's own preview scenes from inside its `assets` folder with `-control openWallpaper`** (2026-12-09): the first try opened no window, and WE (wallpaper32.exe) then crashed with an access violation reading address 0. Copy a scene to the scratchpad and open the copy instead; edited copies of real scenes open fine.
- **Fixed (2026-12-09): particle size and `sphererandom` placement, found by the side-by-side check.**
  - **Birth values:** a new particle starts with lifetime 1, size 0.5 (both its starting and current size) and the system's base colour and alpha (function at 0x14023B340). The birth steps then run from a jump table at RVA 0x23FA78, indexed by step type − 1. `lifetimerandom` (type 1) sets the lifetime, at least 0.001. `sizerandom` (type 2) and `alpharandom` (type 6) **multiply**. So a particle's size is half its `sizerandom` value. livewall set it directly, so every particle was drawn twice too big. Shown in WE with every size set to 300: its circles were half the diameter of ours.
  - **`sphererandom` (emitter type 1, code before the birth call at 0x140238185):** θ = 2π·r; u = r·(1 − c) + c, where c comes from the `cone` key (full sphere by default); radius = cube root of r (0x1402EDFB0 is `cbrtf`). This spreads points evenly through the ball. The point (R·u, R·√(1−u²)·sin θ, R·√(1−u²)·cos θ) is multiplied by `directions` per axis. Its length L sets the distance, `distancemin + (distancemax − distancemin)·L`, along its direction, so stretched directions can reach past `distancemax`. The speed points the same way, or in a random direction stretched by `directions` when the offset is almost 0. livewall used a uniform distance, which bunched particles toward the centre.
  - Shimmering Particles went from 75.9 to 10.9 against WE. Two WE runs of that scene differ from each other by 12.3, so what's left is random placement.
- **Fixed (2026-12-09): screen layout as Direct3D has it, found on DNA Fragment.**
  - **The cause:** DNA Fragment's background shader writes its screen position directly (`gl_Position = vec4(uv * 2 - 1, 0.5, 1)`). livewall turned y over inside its camera and layer matrices, so anything that skipped those matrices came out upside down.
  - **WE's layout:** shaders are compiled for Direct3D 11 with `#define HLSL 1` and `#define HLSL_SM40 1` (both strings are in wallpaper64.exe). Clip-space y = +1 is the top row, and texture row 0 is the top. The `HLSL` branches in WE's shaders (25 files) turn y over for screen positions (`composelayer`, `common_particles.h`, `generic3`), normal maps (`generic3.frag`, `model_fragment_v1.h`), and the like.
  - **livewall now does the same:** matrices and full-screen quads use WE's layout. Every vertex shader's `main` is renamed, and a new `main` calls it and then turns `gl_Position.y` over for WebGL. Shaders are compiled with both defines. The reflection camera negates its projection's y as WE's does.
  - **Results against WE:** DNA Fragment 22.9 → 1.78 (with the draw order above), Retro 3.05 → 0.74, Ricepod 2.90 → 1.39, Razer Bedroom 4.6 → 4.5, Fantastic Car 1.86 → 1.73, Stellar 1.41 → 1.29. No scene got worse.
  - **Fantastic Car's windows (fixed 2026-12-09):** the car's inside didn't show through its glass. It was not culling but draw order: the glass is the car model's second part, `translucent`, and writes depth, so drawn before the seats it hid them. Tried against WE: glass without depth writing 1.41, no culling 1.17, the model's blended parts drawn in the second list 0.32 (from 1.61). The headlight covers are the same glass and now match too.
- **Fixed (2026-12-09): bloom is on unless the scene says no, found on Techno.**
  - Techno's scene file has no `bloom` key, and it is the only test scene without one. Wallpaper Engine draws it with bloom: soft glow around the bright hexagon edges.
  - Checked in WE: the hexagon sphere alone glows; the same test with `"bloom": false` added does not, and matches livewall's render without bloom (2.79).
  - So a missing `bloom` key means on. livewall had read it as off. Strength and threshold, when missing, are the bloom shader's own defaults (2 and 0.65); with them Techno went from 8.57 to 3.54 against WE. What is left there is mostly where the bright spot sits at the capture moment.
  - How it was found: a test copy with the shader writing out its inputs (pattern, edge gradient, eye term) matched WE at 3.1, and its result scaled by 0.1 matched at 0.94. So the shader's maths was right and the difference came after it, on values above 1.
- **Fixed (2026-12-09): a texture could load into the wrong texture.** A `.tex` holding a whole PNG/JPEG binds its texture, then waits for the picture to decode. Other textures loading at the same time bound their own, so the decoded picture went into whichever texture was bound last, leaving that one black or wrong. It showed in a Techno test scene where the hexagon texture came out black. The loader now binds its texture again after the wait.
- **Fixed (2026-12-09): the flat camera's depth range, found on Shimmering Particles.**
  - Shimmering's motes are spread ±2500 in depth. Wallpaper Engine drops the ones more than 2000 away (the flat camera's near and far planes, above); livewall drew them all. Those motes sit mostly in the middle of the cloud, where the screen looks, so livewall showed about 10% more motes there.
  - How it was found. A scene this random can't be compared frame by frame, so totals were compared over many runs. Wallpaper Engine picks new random values each run; the player now takes `seed=N` in its address to do the same.
    - With fewer motes in the test copies, each piece matched Wallpaper Engine on its own: placement for one axis, a ball and a stretched ball; mote size; mote count when everything is on screen; lifetime and start time.
    - The test copies with Shimmering's real spread (5000 motes, additive, three runs each side) were 8% brighter in livewall (2.95 against 2.73). The extra light sat in the middle rows and the middle columns, which is where the deepest motes of a ball are.
    - One mote at z ±1500 shows in Wallpaper Engine; at ±2200 it does not.
  - Wallpaper Engine's random numbers come from a Mersenne Twister (constant 0x9908B0DF, 624 words, function 0x14007F5B0), the top 24 bits divided by 2^24. Its sphere placement code (0x140237D71 to 0x140237F1D) does the same steps as livewall's.
  - After the fix: the 5000-mote copy 2.66 against 2.73. Over 20 runs each, Shimmering itself averages 18.96 ± 0.92 in livewall and 18.35 ± 0.62 in Wallpaper Engine (mean red level; was 15% brighter before). Its side-by-side score is 10.5, nearly all random placement: two Wallpaper Engine runs differ by about as much.
  - Small motes came out 1–3% dimmer (one 28-pixel mote: 1908 against 1934 summed red). Fixed by the texture filtering below: now 1934 against 1934.
- **Fixed (2026-12-09): texture filtering, found on Eagle Flag.**
  - Eagle Flag's cloth weave was soft in livewall and crisp in Wallpaper Engine, even with the flag's wave stopped (speed 0: still 4.22), so it was not timing. The textures are DXT5 with their own mip levels in the file, the same data in both.
  - Tried in livewall against Wallpaper Engine's capture: no mip levels 3.17, nearest mip level 3.83, anisotropic filtering 2× 1.59, 4×, 8× and 16× all 1.49.
  - Read from `wallpaper64.exe`: the sampler builder (0x140099980) fills a `D3D11_SAMPLER_DESC`: filter, address modes, LOD bias 0, MaxAnisotropy 8 when the filter is anisotropic (0x55) and 1 otherwise, LOD range 0 to the largest float. The filter is point when the .tex flags have bit 0, a comparison filter with bit 27, and otherwise 0x55 (anisotropic) or 0x15 (trilinear) by its third argument. The texture loader for files (call at 0x1400ED023) passes bit 1 of the texture's byte at +0x10, which is clear for loaded files; textures made in code (constructor at 0x1400EB440 sets bits 0 and 1) and the other callers pass trilinear.
  - livewall now sets 8× anisotropic filtering on textures from files (fewer if the graphics card allows fewer); render targets stay trilinear.
  - Results: Techno 3.54 → 0.39, Eagle Flag 4.21 → 1.49, Arsenal 0.80 → 0.43, Beach 1.05 → 0.83, Fantastic Car 1.73 → 1.61, Razer Bedroom 4.52 → 4.34. No scene got worse beyond noise (DNA Fragment 1.78 → 1.81).
- **Checked (2026-12-09): a flat scene's camera position does not move the view.** Eagle Flag's camera sits at x −378, y −186. One mote with the camera moved to (300, 200) lands on the same pixel in Wallpaper Engine as with the camera at 0, as livewall already draws it. (Its depth still counts for the depth range above.)
- **Fixed (2026-12-09): particles in 3D scenes.**
  - Before: livewall drew a 3D scene's particle systems through the flat camera, facing the screen, so they came out tiny or off screen. A 3D scene with particles but no models got no 3D camera at all.
  - Wallpaper Engine draws them through the scene's 3D camera. The sprites face the camera: `g_OrientationRight`, `g_OrientationUp` and `g_OrientationForward` (and `g_ViewRight`, `g_ViewUp`) are the camera's own axes, and `g_EyePosition` is the camera's eye. A particle material's `depthtest` and `depthwrite` apply as for models.
  - Draw order: particles keep their place in the file, also in a 3D scene. Test (DNA Fragment's camera and models, two fixed particles of size 0.25 in front of the strand): with the particles first in the file, the background drawn after them covers them in Wallpaper Engine; with them last, they show.
  - Results against Wallpaper Engine: two particles alone in a 3D scene 0.00 (pixel exact); the four order variants 1.61, 1.24, 0.36, 1.62 (the scene's own level). DNA Fragment 1.81 → 2.14 and Neon Sunset 3.57 → 3.62: their particles are now visible and land at other random places than in the single capture.
  - Not checked yet: a particle material that asks for depth testing (none of the test scenes has one).
- **Open (2026-12-09): Stellar scores 1.29 or 1.55 depending on the test page.** The same code gives a steady 1.29 in one browser tab and a steady 1.55 in a fresh one. Something before the snapshot (frames run while the page was shown or hidden) changes the frame that `sceneAt` renders, so the snapshot is not fully repeatable.
- **Added (2026-12-09): particle control point angles, tested on the vortex orb preset.**
  - A scene's `instanceoverride` can give `controlpointangle0`..`7` (radians, x y z), fixed or keyframed; scripts can set them too. They turn the axis of the vortex operators that use that control point, around x first, then y, then z (the order of object angles).
  - Tests: the vortex orb with a still angle, captured in Wallpaper Engine. (0.6 0.9 0.3) and (1.2 0 0): same shapes; (0 1.2 0): the same tilt direction; (0.8 0 1.2) tells the orders apart (z·y·x turns the axis to 0.67 −0.26 0.70, x·y·z to 0 −0.72 0.70): x then y then z matches.
  - A control point's `angles` in the particle file change nothing in Wallpaper Engine (the orb with `angles` "0 1.2 0" there stays a flat ring), so livewall ignores them too.
  - The preset itself spins its angle a full turn every 3 s. Stepped frame by frame from the start, livewall's orb has Wallpaper Engine's shape.
- **Fixed (2026-12-10): the vortex orb was about 3 times dimmer in livewall. Cause: in a world-space particle system, particle size does not follow the layer's scale.**
  - The orb's particle file sets top-level flag 1 ("worldspace") and the layer is scaled to 0.557. Wallpaper Engine scales where the particles are, but not how big they are; livewall scaled both. Sprite trail length grows with size, so the orb's ring came out thin and short.
  - How it was narrowed down (WE captures of edited copies, compared by ring brightness against distance from the centre):
    - Without the start speed, or without the fade, WE's ring was still about twice as wide as livewall's, so neither was the cause.
    - Plain sprites instead of trails: the ring had the same radius in both, but WE's sprites were wider. The places were right, so the size was wrong.
    - Sprites at instance size 0.1, 0.36 and 1: WE about twice as wide at all three, so the instance size is applied correctly.
    - At layer scale 0.3 and 0.557: WE wider by 3.3 and 1.8–1.9 times, which is 1 ÷ scale.
    - The same file with the world-space flag cleared: WE's sprites shrink with the scale, as in livewall (12 against 11 pixels wide). The trail test at scale 0.102 (not world space) also has scaled sizes in both.
    - Single trails in a sparse copy have the same length in both, so trail length follows the size.
  - WE's particle shaders have no step that undoes the scale, so WE does this before drawing; the program code was not traced. livewall divides the size by the layer's scale (the mean length of its x and y axes) for world-space systems.
  - Results: the orb 1.93 → 0.68; sprites at scale 0.557 1.79 → 0.92, at size 1 5.73 → 0.77, at scale 0.3 15.91 → 1.06. The 17 test scenes are unchanged (none has a world-space particle file of its own).
  - Settled on 2026-12-27 ("Where a particle lives", at the end): turned and unevenly scaled world-space layers, and world-space children. Still not checked: trails short enough that their length comes from the speed rather than the maximum.
  - Still different: WE's ring has a faint outer edge about 6 pixels wider (with trails only; plain sprites match). Where it comes from is not known.
  - On the way, from WE's program: maintain distance to control point and vortex v2 match livewall step for step. Both use the processor's fast, approximate inverse square root (`rsqrtps`, about 1 part in 2700); livewall uses the exact one.
- **Fixed (2026-12-10): Dino Run's pixel art was blurred and its grass smeared. Two rules about a layer's effect pictures** (a layer with effects is drawn into a picture of its own first; Wallpaper Engine sizes that picture from the layer's size plus an optional margin, not its scale: the image layer's size function at 0x140258AB0, called from the picture builder at 0x1401EA500).
  - **A texture marked "no smoothing" (texture flag 1) stays unsmoothed through the layer's effects.** Dino Run's sky alone with its scroll effect: Wallpaper Engine draws the moon with hard pixel steps, livewall drew them smoothed over one texel (about 4 screen pixels). The same copy with the flag cleared in the texture file: Wallpaper Engine smooths it exactly as livewall did. livewall now samples the layer's effect pictures without smoothing when its texture has the flag.
  - **The last effect pass is drawn straight onto the screen.** Dino Run's grass repeats a 32×32 tile 14 times with one scroll effect. Alone in a copy at two widths, Wallpaper Engine keeps every texel (about 3 and 1 screen pixels each); livewall ran the pass in the 32×32 picture, so each tile got about 2 pixels across and smeared. The same copy with a second, do-nothing scroll after the first: Wallpaper Engine turns blocky, one 32-pixel picture per layer width. So only the last pass reads its input at the layer's size on screen. livewall now gives the last pass a picture of the layer's size on screen, wherever that is bigger than the layer's own picture.
  - Not where the layer is shrunk on screen: doing it there too made Razer Vortex (a 3840×2160 picture shrunk to the window) 0.20 → 1.04 and Stellar 1.53 → 2.54, because Wallpaper Engine likely reads the texture itself with its mipmaps there, which a screen-sized picture without them does not match. Not done for layers other layers read (`_rt_imageLayerComposite`), nor for 3D layers; not checked.
  - Results: Dino Run 4.25 → 2.67; the sky copy 0.54; the grass copies 0.31 to 3.86 (the rest is how far the scroll has moved at the matched time; the texels match). The other 16 scenes are unchanged.
  - Still different in Dino Run: the score text (fixed below); the god rays over the moon are stronger; the coin is missing.
- **Fixed (2026-12-10): text placement. Dino Run's score was cut off at the window's right edge.** Measured by the box round the text's pixels in Wallpaper Engine captures (1296 × 759) of edited copies: Dino Run's label alone at the scene's centre at two scales, and "HHH" in three fonts with different proportions (NotoSans, Alcubierre, Atami), each top, centre and bottom aligned.
  - **"anchor" ties a layer to an edge of the screen, not the text to its box.** The scene is 343 × 193 (16:9). A 1296 × 759 window is narrower, so Wallpaper Engine crops 26.5 screen pixels off each side. A layer anchored right (topright, bottomright) moves left by exactly that, anchored left moves right by it. Vertically nothing moved, as nothing is cropped there. The amount stayed the same at scales 0.2 and 0.4, at point sizes 16 and 32, and with another `size`. In Wallpaper Engine's program the anchor names are one list: none, center, top, topright, right, bottomright, bottom, bottomleft, left, topleft. In Dino Run only its two text layers use it.
  - **The alignment places the text against the layer's origin.** Right-aligned text ends there, left-aligned text starts there. The layer's `size` box does not move it.
  - **A line is as wide as its last glyph's ink reaches.** Segment7's "0" is 78 pixels wide, but its ink ends at 72. Right-aligned, Wallpaper Engine's ink ends at the origin, about 6 text pixels further right than when the full width is used. Centred "HHH" fits the same rule.
  - **Vertical placement uses the font's `hhea` ascender and descender.** Top-aligned: the baseline is one ascender below the origin. Bottom-aligned: one descender above it. Centred: half an ascender below it, so the descender is left out. Alcubierre rules out the other metric sets: its Windows (`win`) descender would put bottom-aligned text 7 pixels off.
  - livewall now does all of this. All 17 copies match within 1–2 screen pixels; before, they were off by up to 150. Dino Run 2.67 → 2.14. The other 16 scenes are unchanged.
  - Not checked: line spacing for several lines, where the padded background box sits, anchors on layers with a parent, and anchors in 3D scenes.
- **Dino Run, what is left (2026-12-10): all of it comes from the scene's script running over time, not from drawing.** At 2.13, the blocks that differ most are the coin, the dino and the grass under it.
  - The coin: the script makes one every 5 seconds at x 360 and moves it left at 50 per second. Wallpaper Engine's coin at 6.4 seconds sits where that puts it (x 192). livewall's stills set the time and run the scripts once, with no time passing, so no coin is made. In live play livewall makes and draws the coins on time (at 9 seconds: one at x 72, one just made).
  - The dino: "Follow Cursor" moves it toward the mouse over time, so in a still it stays at its start. The grass and trees around it line up to the pixel.
  - "HI 00002" in livewall: the script keeps its high score in the scene's saved storage, and livewall's earlier live runs had collected two coins.
  - The god rays: the script sets their threshold and strength from the "level" setting when the scene starts (0.52 and 0.4 for the mountains). livewall does too. With the scene file's own values (0.72 and 0.67) instead, the difference doubles, to 4.46.
  - Comparing these needs stills that run the scripts frame by frame from the start (see "Snapshot limit"), with the mouse placed where it was in Wallpaper Engine.
- **Snapshot limit (2026-12-09):** `sceneAt(t)` sets each keyframed value straight to its value at t, and particles then run the whole time with that one value. For a keyframed particle override (like the orb's spinning angle) the still differs from live play, which changes the value every frame. Comparisons of such scenes must step from 0 in frame steps.

## Scenes in livewall: finding Wallpaper Engine, the helper, sound and cost (2026-12-11)

**Finding Wallpaper Engine's folder** (used by `tools/scenetest/scenetest.ps1` to capture it; livewall itself no longer looks):
- Steam writes an uninstall entry for every game: `HKLM\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\Steam App 431960`, value `InstallLocation` (431960 is Wallpaper Engine's Steam app id). On this PC it points at `C:\Program Files (x86)\Steam\steamapps\common\wallpaper_engine`.
- When that is missing: `HKCU\Software\Valve\Steam` `SteamPath`, then `steamapps\libraryfolders.vdf`, whose `"path"` entries (backslashes doubled) are the libraries; the game is in `<library>\steamapps\common\wallpaper_engine`.
- A folder counts only if it holds `assets\shaders\common.h`, the file every scene shader includes.

**WebView2 virtual hosts:**
- A page on one virtual host can `fetch()` files from another when that host is mapped with `COREWEBVIEW2_HOST_RESOURCE_ACCESS_KIND_ALLOW` (checked: the player on `player.livewall` reads the scene on `wallpaper.livewall` and the assets on `assets.livewall`). With `DENY_CORS` (what web page wallpapers get) the same fetch fails.
- `CapturePreview` in a window that is off the screen returns a picture only with the browser switch `--disable-features=CalculateNativeWinOcclusion`; without it the browser thinks the window is covered and stops drawing. The snapshot helper uses its own profile folder (`web-snapshot`), so it can run while the live helper holds `web`.

**Wallpaper Engine's sound capture** (WE 2.9.0.3, read from the program; not copied):
- It runs on its own thread and needs 32-bit samples (the error text "WASAPI processor requires 32 bit per sample.").
- Its constructor sets four floats: 0.25, 0.501, 30.0 and 10.0. The device set-up computes two sizes from them, `int(64 × max(rate / 44100, 1) × 0.25)` and `int(64 × 0.501)`. What those sizes mean for the band layout is not settled; livewall's own capture (`audiocap.c`) uses a 1024-point FFT (2048 at 48 kHz), a Hann window and 64 bands spaced by the square root of the frequency up to about 11 kHz. Checked with pure tones: 50 Hz lands in band 1, 1 kHz in band 19, 10 kHz in band 61, each about 0.47 for a half-scale sine. Matching Wallpaper Engine's bands exactly is still open.
- Its settings keys: `audioinputdevice`, `audioinputvolume` (50 means ×1, the value × 0.02), `audioinputthreshold`, `audioprocessing*`.

**Scenes in livewall: cost** (1920×1080, 30 fps, NVIDIA RTX A3000, the web helper and its browser processes together, 10 s after a 12 s settle; private working set):

| Scene | Memory | CPU (of the whole PC) | 3D engine busy |
|---|---|---|---|
| Puppet Warp Test | 102 MB | 0.40% | 19% |
| SouredAppleClouds | 126 MB | 0.54% | 20% |
| Aesthetic City | 140 MB | 0.41% | 7% |
| Gaze | 189 MB | 0.69% | 18% |
| Pixels | 291 MB | 1.36% | 20% |
| Jimbo's (Balatro) | 341 MB | 0.95% | 18% |

- Ultra on a scene made for it (Razer Bedroom): the 3D engine went from 22% to 28% busy, memory unchanged (122 MB). On scenes not made for it (Gaze, Razer Vortex) nothing changes.
- **4K and graphics memory (2026-12-13).** The helper was given a 3840×2160 window on the 1920×1080 screen (half of it off the screen; the browser still draws all of it, as the doubled graphics work shows). Graphics memory is the dedicated memory of the helper's processes (Windows' "GPU Process Memory" counter):

  | Scene | 1080p: graphics memory, 3D busy | 4K: memory, graphics memory, 3D busy |
  |---|---|---|
  | Puppet Warp Test | 91 MB, 21% | 106 MB, 283 MB, 24% |
  | SouredAppleClouds | 138 MB, 16% | 131 MB, 355 MB, 30% |
  | Aesthetic City | 126 MB, 7% | 160 MB, 287 MB, 26% |
  | Gaze | 388 MB, 13% | 196 MB, 572 MB, 41% |
  | Pixels | 151 MB, 23% | 300 MB, 362 MB, 32% |
  | Jimbo's (Balatro) | 131 MB, 18% | 355 MB, 465 MB, 36% |

  Memory barely changes with the size; graphics memory grows by about 150–300 MB at 4K, and the 3D engine works about twice as hard. Ultra on Razer Bedroom at 4K: 3D busy 42% → 44%, graphics memory 416 → 531 MB.
- The player adds about 125 KB to livewall.exe (295 → 427 KB): 108 KB of packed player and the helper's scene, sound and unpacking code.

## Wallpaper Engine's sound bands, read from the program (2026-12-13)

Read in WE 2.9.0.3 (`wallpaper64.exe`): the capture thread at 0x14010EEE0; the capture object is a global at 0x1405FC4E8, made at start-up (0x140067F57 → constructor 0x140100AA0).

- **Input:** for each sample `s` of a channel the FFT gets the pair `127·(s + 1)` and `1 / (127·(s + 1))`. The bins are then checked for infinity, which this can produce. There is **no window** on the samples. Left and right go through the FFT separately (a plan whose size is the object's field 0xF4).
- **Sizes:** when the device opens, field 0xF4 = `int(64 · max(rate / 44100, 1) · [0xEC])` and field 0xF8 = `int(64 · [0xF0])`; 0xEC is 0.25 and 0xF0 is 0.501 (read live from the running program as well as from its constructor). Field 0xE0 holds the channel count.
- **Bands:** for each bin `b` from 1 to `N − 1` (N = field 0xF8), with `t = (b − 1) / (N − 1)`:
  - power `re² + im²`, set to 0 when not finite;
  - band = `int(64 · t^p)`, wrapped to 0..63, and never more than one past the previous bin's band (p is field 0xE4);
  - value = `sqrt(power · (a − (1 − a) · cos(π · t)))`, a weighting across the spectrum (a is field 0xE8);
  - a band keeps the largest value.
- **Scale:** all 128 values are multiplied by `gain · 0.001 · N / (M · 0.5)`, where gain is the object's field 0x0C and M is field 0xF4.
- **Settled 2026-12-26: the fields here are read 8 bytes off; the right values are under "Scenes against Wallpaper Engine again" below.** At the time not settled: the values of p (0xE4) and a (0xE8) while capturing. In the idle program they read 0 and an integer 2, which can't be the running values (an exponent of 0 puts every bin in band 0), and the two sizes still held their starting values (30.0 and 10.0) because no device was open. Showing a sound scene in Wallpaper Engine's own preview window did not open the device. It seems to need a sound scene as Wallpaper Engine's desktop wallpaper.
- The per-scene keys `audioprocessingmode`, `audioprocessingexponent` (default 2.0), `audioprocessingbounds` (default "0.8 1.0") and `audioprocessingfrequencystart` / `audioprocessingfrequencyend` (each at most 15) are read at 0x1401D5E00. They belong to the scene side (the player's per-group processing), not to this capture.
- What livewall does differently (`audiocap.c`): a Hann window, FFT size 1024 (2048 at 48 kHz), bins up to about 11 kHz, p = 0.5, no weighting, and plain samples. The band rule (power-curve placement, never skipping a band, keeping the largest) is the same. The scene player scales each group of bands by its own peak, so only the spectrum's shape matters.

## Puppet morphs: no test scene (2026-12-13)

Morph targets exist only in model files of version 23 and later (`MDLV0023`). The 14 puppet models in the 24 Workshop items on this PC are versions 4 to 21, so none has morphs, and morphs can't be checked against Wallpaper Engine here.

## Scene regression test: what the measurements showed (2026-12-13)

- **Wallpaper Engine's window is a frame larger than asked and draws over all of it.** `-playInWindow` with 1280 × 720 gives a 1296 × 759 client area, and the scene fills it with the same "cover" fit as a screen of that shape. So the test draws livewall at the captured size. A scale-and-shift search between the two Angel frames found scale 1.000 and shift 0, 0: the fit is the same.
- **Two frames captured back to back are not a floor.** They differ only by one frame's motion (Angel 1.6). Wallpaper Engine's own second run, time-aligned by the smallest MAE within ±1 s, differs by much more where particles are random: Angel 8.7 to 10.3, rain 7.4, Jinx 2.7 to 4.1, Shadows 3.5 to 5.1. One second run is too few for these: the floor moved up to 50% between two test runs.
- **Wallpaper Engine starts a scene's videos when they have loaded,** not at scene time 0. Pixels' Eyes clip (3.78 s, with wipes and fades) showed a full picture in Wallpaper Engine where livewall, seeking to scene time, showed a wipe. A video's point in its clip can't be matched by the test.
- **A Wallpaper Engine capture can be torn.** One Angel capture had a straight horizontal seam across the figure: PrintWindow caught parts of two frames.
- **Snapshot fixes in the player, found by the test:** with `at=`, the page clock follows scene time and reads `clock=` at the frame drawn (scripts that wait for `Date.now()` to move on, such as Pixels' log and number panels, did nothing before); and each video texture is sought to its frame for that time before the frame is drawn (they were blank).
- **The metrics checked on known pictures:** a picture against itself gives MAE 0, SSIM 1. The same picture +5 on every channel gives MAE 4.971 (44,461 of 2,764,800 values were already over 250 and clip), RMSE 4.977 and PSNR 34.19 dB, as 20·log10(255 / 4.977) gives.

## Wallpaper Engine's own files, read to break the scene player (2026-12-13)

Source: Wallpaper Engine 2.9's install folder, read only. Nothing from it is copied into the repo; where the player now uses one of its files, it reads the user's installed copy at run time, as it does with the shaders.

- **The script library ships as plain JavaScript.**
  - `assets/scripts/jsclasses/baseclasses.js` holds Vec2, Vec3, Vec4, Mat3, Mat4, the event classes (`MediaPlaybackEvent`, `CameraEvent`, `AnimationEvent`, `MediaPropertiesEvent`), the constant tables (`IMaterial`, `ITextLayer`, `IImageLayer`, `ISoundLayer`, `ICamera`, `ILightLayer`, `IScene`, `IAnimationLayer`, `IEngineAnimationOptions`) and `createScriptProperties`.
  - `assets/scripts/jsmodules/` holds the importable modules: `wemath.js`, `wecolor.js`, `wevector.js` and `quickeffects.js` (the weather "quick effects").
  - `ui/dist/monaco/autocomplete/lib.sceneScript.d.ts` is the full type list of the script API, newer than the online docs. `CameraTransforms` is `{eye, center, up: Vec3, zoom: Number}`.
- **The vectors, compared on random inputs** (40 random vectors and numbers per method, every method, both sets of classes run in node). After the fixes below, every method gives the same result.
  - `perpendicular()` is (y, −x); the player had (−y, x).
  - Spherical coordinates have y up: `toSpherical()` is (r, the angle from +y, atan2(z, x)) in degrees, and `fromSpherical(r, θ, φ)` is (r·sinθ·cosφ, r·cosθ, r·sinθ·sinφ). The player had z up.
  - `min`, `max` take one argument; `clamp(lo, hi)` is max(lo, min(hi, v)), so lo wins when lo > hi.
  - A vector string with too few parts gives NaN in Wallpaper Engine; the player keeps 0 (safer, and no scene was seen relying on NaN).
- **Script settings:** `addCombo` starts at its first option whatever `value` says; `addColor` keeps the value as given; when the scene's saved values are applied, a colour becomes a Vec3 only if the default already was one. Scene settings handed to `applyUserProperties` turn colours into Vec3 and user shortcuts into `{isbound, commandtype, file}`.
- **The script callbacks the program knows** (scenescript64.dll's name list): init, update, destroy, resizeScreen, applyUserProperties, applyGeneralSettings, animationEvent, cursorHitTest, cursorEnter, cursorLeave, cursorMove, cursorClick, cursorDown, cursorUp, mediaStatusChanged, mediaPlaybackChanged, mediaPropertiesChanged, mediaThumbnailChanged, mediaTimelineChanged.
- **What 65 Workshop scenes' scripts use** (counted over every script in them): update 25 scenes, engine.frametime 15, init 14, registerAudioBuffers 12, the cursor callbacks 9–11, the media callbacks 7–9, WEMath 11, WEColor 2, WEVector 2, Mat3/Mat4 none.
- **Built-in effects live in folders of their own.** `assets/effects/pulse/` holds `effect.json`, `materials/effects/pulse.json` and `shaders/effects/pulse.*`; there is no `assets/materials/effects/`. A published scene carries copies at its own root: all 1078 uses of built-in effects in the 65 test scenes do.
- **Some textures come only as source pictures.** Of the 312 `.tex-json` files in the assets, 279 have a compiled `.tex` beside them; 33 have only a `.png` (the refraction, water flow and water ripple effects' default maps among them). The `.tex-json` keys seen: format (rgba8888, r8, rg88, rgba8888n, rgb888, dxt5, dxt5n), nomip, clampuvs, nonpoweroftwo, nointerpolation, alphachannelpriority, bleedtransparentcolors, halfmip and sprite sheet sequences.
- **Text layer values in the program** (property table at 0x14028AAA4 onwards; layout set-up at 0x140288535): a flags word at +0x664. The layout takes `maxwidth` (a float at +0x5D8) only when flag 0x4 (`limitwidth`) is set, and `maxrows` (a whole number at +0x5E0) only when flag 0x8 (`limitrows`) is set; flags 0x10 and 0x20 go along with them (not yet matched to names; `limituseellipsis` and `blockalign` are the likely two). The text is laid out again when any of them changes (0x140288040 compares each with its last value), by the text builder at 0x1401BC2D0. How it breaks lines was not read yet.
- **A compose layer another layer reads is kept even with no effects.** The Day/Night Switcher (2983846453) masks its switch with `_rt_imageLayerComposite_<id>_a` of a compose layer that has no effects: its picture is the screen under it (the plain background), which covers the clouds outside the switch. The player had dropped the layer, and the mask drew black.

How the player was tested against these files (all in the browser pane, `sound=0`):
- every built-in effect with its default switches and with each other value of each switch its shaders declare: 286 layers, 0 shader errors, nothing missing;
- every particle system in the assets and in the presets: 120 layers, 0 errors;
- the 16 scene wallpapers that come with Wallpaper Engine (`projects/defaultprojects`): all load, 0 shader, script or frame errors.

- **Particle systems with several renderers (2026-12-13).** Wallpaper Engine makes one renderer per entry in a particle file's `renderer` list (reader loop at 0x1401E5A7F), so every entry draws the same particles. Snowy Plains (2406282996, snow_3: sprite + spritetrail) at t=7.4: bright spots WE 2733/2744, livewall sprite only 2268, trail only 2436, both 2563. livewall now draws each renderer with its own material; about 6% fewer spots than WE is still unexplained.
- **Camera layers (2026-12-13).** A layer with a `camera` key is a camera object (made at 0x14018488D by 0x14024F710; defaults fov 50 at +0x2F8, zoom 1 at +0x2FC), kept in the scene's camera list.
  - **Which one is used:** each frame the program looks through the camera list from the last back and takes the first that shows (0x1401701B3). With none, the scene's own camera and zoom are used.
  - **Zoom and fov:** an active camera's zoom (or, while one of its paths plays, the path's) replaces the scene's `zoom`; its fov replaces the scene's fov (0x1401703C7).
  - **3D scenes:** the view comes from the camera's own transform: eye at its origin, looking down its −z axis, its y axis up, plus shake (0x14017B81B).
  - **Flat scenes,** measured in Wallpaper Engine with still copies of 3521337568: origin 0 0 gives the same picture as no camera; 600 300 moves the view by 600 and 300 scene units (the picture moves left and down, and empty space shows past the scene's edge); zoom 2 shows half the width, around the middle of the screen. A flat scene's own saved eye is not used (Snowy Plains has 184 91 and matches without it).
  - **Parallax** is not applied to a camera layer: it moves layers as they are drawn, and a camera is not drawn. Applying it moved the view by up to half the scene.
  - **Not done:** a camera layer's own paths file (`path`; this scene's is empty).
- **Puppet animation layers in scripts (2026-12-13).** A script on an animation layer's `visible` gets that layer as `thisObject` (IAnimationLayer: fps, frameCount, duration, rate, blend, visible, play, pause, stop, isPlaying, getFrame, setFrame, addEndedCallback). 3521337568 uses it to start each animation part-way. livewall gives each animation layer its own clock.
- **Text width and row limits (2026-12-13),** measured in Wallpaper Engine with a silent copy of 2902406982: five text layers, 16 pt, left and top aligned, maxwidth 900.
  - `limitwidth` wraps at `maxwidth` layer units (900 units = 316 pixels at that window's scale of 0.351). A line breaks at a space, or between any two characters of a wide script (Chinese), or inside a word too long for a line. Greedy: as many words as fit.
  - `limitrows` keeps `maxrows` rows. The last row is filled from where it starts, character by character, as far as the width allows, so it may end inside a word ("…lazy dog, th").
  - With `limituseellipsis` it holds as much as fits with "..." added; the "..." then ends it ("…lazy dog,...").
  - livewall now matches every break and the line spacing (MAE 11.5 → 4.5). **Still open:** livewall's letters are about 1.4% wider than WE's (970 against 984 pixels for an 80-letter line), so a cut row can hold one letter fewer.

- **Media integration: what another app is playing (2026-12-13),** read from Wallpaper Engine's `bin/winrtutil64.exe`, a separate helper that wallpaper64.exe starts and reads JSON from.
  - The source is Windows' media session (Windows.Media.Control, the one the volume flyout shows): the current session's playback status, timeline, and media properties with the thumbnail.
  - Scripts get five callbacks: `mediaStatusChanged` (enabled), `mediaPlaybackChanged` (state: 0 stopped or none, 1 playing, 2 paused), `mediaPropertiesChanged` (title, artist, subTitle, albumTitle, albumArtist, genres joined by "," with no space, contentType), `mediaThumbnailChanged` and `mediaTimelineChanged` (position and duration in whole seconds).
  - **Cover colours** (the function at 0x14009F850): pixels with alpha below 16, or with no colour (max − min < 0.00001), are skipped. The others go into 360 hue bins, each adding its saturation, its value, a score of whole (saturation × value × 100), and one to a count. Primary: the bin with the highest score (the first one on a tie). Secondary: the highest score × (hue distance to the primary / 180). Tertiary: the highest score × (distance to primary / 180 × distance to secondary / 180)². Each colour is the bin's hue with the bin's mean saturation and value, turned to RGB and cut to whole 0..255 values. No colourful pixel gives black.
  - **Text and high-contrast colours** (0x14006F650): contrast is the WCAG ratio (sRGB linearised with the 0.03928 knee, luminance 0.2126/0.7152/0.0722, (lighter + 0.05) / (darker + 0.05)). High contrast is black if the primary's contrast with black is 2.5 or more, else white. Text is the secondary if its contrast with the primary is 2.5 or more and above the tertiary's, else the tertiary if it reaches 2.5, else the high-contrast colour.
  - Spotify's covers get a special case (0x140065530): its transparent border is cropped first. livewall does not do this yet.
  - livewall does the same thing in the web helper (`nowplaying.c`). Windows tells it of every change through event handlers, so nothing is polled. The cover's bytes go to the page, and the player works out the colours (`scene/scripts.js`). Checked on a test helper with its own APPDATA against a silent generated track played through Windows' MediaPlayer: status, playing/paused, new session, title changes (with quotes), the timeline and the cover colours arrive (220,30,30 comes out 0.8627 = 220/255). Pause stops the watching, and switching it off tells the scene it is off.
  - Test notes: Windows has no title for a MediaPlayer whose DisplayUpdater is set by hand (the player overwrites it; use `MediaPlaybackItem.ApplyDisplayProperties`). A thumbnail made with `CreateFromUri(file:///...)` or from a .NET stream never reaches the session; `CreateFromFile(StorageFile)` does. An Electron browser passes a page's title on, but not its artwork. Genres set on a MediaPlayer item don't reach the session either.
  - A sum of 800 float values can drift: one test colour came out 219 instead of 220. Wallpaper Engine sums in floats too, but in which order and width was not checked.

- **Puppet morphs (blend shapes), 2026-12-13,** read from wallpaper64.exe (MDMP0001 reader at 0x1402BE6FC) and WE's shaders (genericimage4.vert, base/morph_vertex_v1.h), checked in WE with 3491889918 ("puppet warps and blend shapes", a blink).
  - **The mesh:** a morphing puppet has no 12-byte position (vertex part 1). It has a 16-byte one (part 0x10000, the shader's `a_PositionVec4`): xyz the position, w the vertex's place in the morph data, counting from 1 (0 = never morphed). Before this, livewall drew such a puppet with no positions: the whole character was missing, with no error.
  - **The file (MDMP0001):** per mesh a 16-bit target count (at most 256). If there are any: the position scale (a float), the number of morphed vertices, then per target an 8-byte id, a zero-ended name and the position deltas, three signed 16-bit fractions a vertex (÷ 32767). Then come more blobs, chosen by the mesh's own word (the 32-bit word after its material names, WE's mesh record +0x18; 0x1000 on this puppet), not by its vertex parts: 0x400 normals (6 bytes a vertex), 0x1000 one 16-bit value a vertex (the alpha factor, 32767 everywhere here), 0x2000 a bone rule (two words, two floats). The reader ends exactly on the section's end offset.
  - **The weights:** the animation's version-4 block holds them: per mesh a flag (bit 1), the position scale again, a 16-bit count, then per target its number and one weight a frame (length + 1 floats). 3491889918's "Plink" layer (additive, rate 0.7) weighs both targets 0 except frames 53–57 (up to about 0.9): a blink.
  - **The shader:** each target adds delta × weight, the sum times the position scale; the delta's 4th value fades the vertex's alpha by its weight. WE has two layouts: with SHADERVERSION 70 or more, arrays of 16 and the count and scale in their own uniforms; before, arrays of 12 whose slot 0 holds the count (offsets) and the scale (weights). livewall's WebGL build of genericimage4 declares the arrays of 12, so the player picks the layout from what the compiled shader declares.
  - **Checked in WE:** three silent, still copies (Idle layer off; blink weights set to 0, 0.5 and 1 for every frame in the model file), captured twice each in WE and once in livewall. On the 10,298 pixels where WE's open and shut copies differ and its two runs agree, livewall against WE (mean difference, 0–255):

    | livewall | WE open | WE half | WE shut |
    |---|---|---|---|
    | open | **4.87** | 72.66 | 101.03 |
    | half | 71.51 | **5.16** | 55.89 |
    | shut | 99.11 | 55.65 | **4.08** |

    Each copy matches its own weight, and the blink adds no error beyond the open copy's. The whole picture is 8.4 against a WE floor of 2–3 in all three copies; that gap is in other layers.
  - **Not measured:** how weights mix across several layers with blend shapes (this scene has one). livewall moves a weight toward a layer's by its blend, as the bones do, and adds for additive layers. Bone rules (0x2000, `MORPHING_MODIFIERS`) and morphed normals are read past but not drawn.
  - **Finding a test scene:** none of 146 puppet models on this PC, nor 24 from eight Workshop scenes that blink, had blend shapes (they blink with bones or texture channels). Searching the Workshop for "blend shape" found 3491889918.

- **Shape layers (2026-12-13),** measured in Wallpaper Engine. A layer with `"shape": "quad"` has no picture: its effect draws it with the `DIRECTDRAW` combo (light shafts start from transparent and write their own alpha). wallpaper64.exe makes a separate object type for it (built at 0x140291860, which reads point0 to point3 and DIRECTDRAW). Ten such layers in four Workshop scenes on this PC (3299228616, 3383204832, 3491889918, 3521337568), all light shafts, none with a `size`. livewall used to drop them without a word.
  - **How it was measured:** copies of 3491889918 whose shape draws a test effect of our own that writes its texture coordinates as colour (scaled to stay within 0 to 1). Wallpaper Engine reused a compiled test shader of the same name after edits, so each change got a new shader name.
  - **Quad:** square, centred on the layer's origin, the scene's height on a side before the layer's scale. Measured 1,445 across and 1,432 down with height 1,440, and 2,169 with the height changed to 2,160. Every scene seen is wider than tall, so "height" and "shorter side" are not told apart.
  - **Blending:** scene + colour × alpha. With the material's "normal" blending, a test colour at alpha 1 and 0.5 added onto the clear colour (blue 0 read 178, the clear colour 0.7; blue 0.4 at alpha 0.5 read 229).
  - **livewall now:** the effect pass draws straight onto the scene with that blending, with no picture of its own. Against WE: rays alone 0.045 (was 6.5, floor 0), the test copies 0.03 to 0.05. All of 3491889918 drops from 8.4 to 3.0 to 4.3, against a WE floor of 3.2 to 3.5.
  - **The other three scenes (silent copies against WE, old build then new):** 3521337568 (rotated shapes under a parent) 13.12 to 1.145, 3383204832 1.80 to 0.52, 3299228616 4.01 to 3.35 (270 layers; the rest of its gap is elsewhere).
  - **Not measured:** layer colour and opacity on a shape; shapes with several effects (reported as missing).

## Full retest of 62 Workshop scenes, and what it found (2026-12-14)

- **The retest** (build d87cb29, every test scene against Wallpaper Engine 2.9 with scenetest): 26 the same, 5 within WE's own run-to-run range, 31 different. Looked at side by side, about 19 of the 31 look the same to the eye (particles land elsewhere, or the moment differs). The rest had real faults, found one by one in the browser player:
- **Script values that are not numbers.** 3078285611's hair effects set their speed from a script that returns `scriptProperties + 1`, which is text ("[object Object]1"). livewall passed it on as NaN and the whole puppet (Jinx) drew as nothing. WE shows the layer unchanged, so a number setting now keeps its last value when `update()` returns anything but a finite number, and the scene report lists it.
- **Pictures in 3D scenes.** Scenes with no `orthogonalprojection` place their image layers in the 3D world (3013702907: a room picture at z −7.9, scale 0.01). livewall drew them with the flat camera, off screen. They now go through the 3D camera with the full 3D transform and their material's `depthtest`/`depthwrite` (default on, as for models), keeping their place in the file. 3013702907's room and characters, and 3662790108's text screen, now show as in WE. The models drawn earlier in the file hide what lies behind them (the room's material tests depth but, being translucent, writes none).
- **Shader text.** Two Workshop effects failed to build and were skipped: `1e-6` became `1e-6.0` in the whole-number fix (the exponent is now left alone), and a pixel shader read `v_TexCoordOpacity`, which only the vertex shader declares. WE builds the passed values from the vertex shader, so that works there; livewall now declares such a value in the pixel shader too. 3601699317 showed its plain picture instead of the procedural noise.
- **Big models: 32-bit indices.** A mesh with more than 65,536 vertices stores 32-bit indices (2854680269's angel: 605,689 vertices; read as 32-bit, the largest index is exactly the last vertex; the small second mesh in the same file is 16-bit). Read as 16-bit it drew as a few broken triangles.
- **Video inside a texture.** A TEXB0004 texture can say video 0 while its first mip is an MP4 (3714466840). The player now looks for `ftyp` at byte 4 of the first mip.
- **More shader text** (found by loading all 62 scenes and reading each scene report): `float divisor = 0, weight;` was rewritten as `float(0, weight)` (2936703786's blur; the type fix now stops at the first comma), and `dot(vec4, vec3)` (2975469561's fog) now cuts both to the shorter size, as Direct3D does. After these, none of the 62 scenes reports a shader that fails to build.
- **Sprite sheets on a mesh.** 2936703786's face is a 50-frame sheet over nine pictures, drawn on a puppet mesh with no bones. The mesh's texture coordinates cover one frame (0.38 to 0.64 across), and the `SPRITESHEET` shader maps them onto the current frame with `g_Texture0Translation` and `g_Texture0Rotation`. livewall gave the whole picture there, so the mesh read an empty part of the sheet and the face was missing (the white eye sheet under it showed as a pale patch). Puppets now get the current frame in those two values; plain layers still get the frame in their quad.
- **False alarms in the triage:** 2185197772's jellyfish is there in both; only its colour cycle differs at the captured moment.
- **Keyframed light intensity.** 2975469561 animates two point lights' `intensity` (2.25 to 1.5, and 0 to 0.5, over 180 frames). livewall reported it as not supported and kept the start values; lights read their intensity every frame, so it is now one more animated layer value. Still not supported: a keyframed `maxwidth` on a text layer (2902406982's "Now playing", which shows only with media).
- **Known remaining differences:** 3509243656's star clusters (two particle systems are drawn but nothing shows; the scene scores 1.3 times Wallpaper Engine's own variation), and small pose or timing differences on puppets (Jinx 3078285611, 3001969809's hand).
- **Retest after these fixes** (all 62 again, before the items below): 33 the same, 4 within WE's own range, 25 different.

### Closing the rest (2026-12-14)

- **Additive puppet animation layers.** A layer's `additive` key is flag 2 of a word at +0xD8 of the layer (set by its property setter, 0x14018F3B0; `visible` and `blendin` are bits of the same word). The posing loop tests it (0x14026489D) and calls the same blend routine (0x1402CA970) with an extra reference pose and a final flag 1, which picks the additive path (0x1402CB250); for the first layer the reference is the pose being written, so it blends as usual. livewall had mixed every layer toward its own pose, so with four additive layers (3001969809) only the last one showed. Checked on edited copies of 3001969809 in WE 2.9: the layer adds its change from a reference pose, times its blend (positions and scales add; the turn from the reference is mixed with no turn by the blend, then applied), and the first layer that poses a bone mixes in as usual. The reference was first guessed as the bone's rest turn and size with the layer's first-frame position (corrected below):
  - Mouth alone: already the same (0.74).
  - Mouth + Cap: 3.19 → 0.89. Cap at blend 0.5: 2.46 → 1.02. Blink + Mouth: the same.
  - Mouth + Rot (rate 0.61): 1.28 in the browser.
  - Blink + Mouth: 7.7 with the layer's own frame 0 as the reference, 1.04 with the rest turn. All four layers pose all 25 bones, but only Mouth starts with the hand turned (up to 0.66 radians); measured from its own frame 0, that turn was lost under Blink.
  - The whole rest pose is not the reference: for 8 bones the animations' positions are far from the file's rest positions (bone 1: 153, 594 against −320, 436), and adding from those blew the puppet up (MAE 80).
  - The whole scene: 7.5 (normal mixing) → 1.26 at its best time, inside WE's own range of 2.3.
  - **Corrected (2026-12-14), read from the program: the reference is a fixed pose per bone.** At setup (0x140263DF0) WE fills one 10-float pose per bone (model +0x340) from 0x14025FDB0, which returns the skeleton's optional transform block (the 64-byte matrices after the attachments) when the file has it, else the bone's rest matrix; the additive call (0x140264D33) passes that array. The block is the bone's own local pose, not relative to its parent. 3001969809 has the block, and its values match the animations, which is why a rest reference blew it up and the layer's first frame happened to work. Two scenes the earlier rule broke, found by the full rerun: 3521337568 (Lucy, a one-time intro layer that ends at rest: 22.6 in the rerun, "same" before additive layers) and 3078285611 (Jinx, whose first layer does not start at rest: 12.2). With the program's rule, in the browser at the captured times: Lucy 25.9 → 9.8, Jinx 12.9 → 5.5, the 3001969809 copies unchanged (0.89, 1.02, 4.56). Guessed rules tried first, each failing one of the three: the layer's own first-frame position, the first layer's first-frame position, the rest position.
- **Number settings with a leading zero.** 3601699317's `shift_hue` declares `"range":[0,01]`. WE reads the line, so its "Speed" (a user setting, 0.03) turns the hue. livewall's strict reader dropped the line and left the speed at 0. A copy cut after each effect of the chain showed where it went wrong: the first four effects matched (0.15 to 0.60), and adding `shift_hue` jumped to 55.6. The loose reader now drops the leading zero: 0.76 for that copy, and the whole scene 54 → about 1.3 in the browser.
- **The shader clock.** A copy whose effect writes `frac(g_Time / 100)`, `frac(g_Time / 10)` and `frac(g_Time)` as colour matched livewall at the best time (0.67), so `g_Time` is the scene time in both.
- **Texts and scripts.** A text layer's `maxwidth` can be keyframed (2902406982) or scripted (3358993827's media widget sets it from the widget's place). Both now work: the width is a layer value, scripts can read and set it, and the text is drawn again when it changes. `thisLayer.getTransformMatrix()` returns the layer's place as a `Mat4` (column-major, `m[12]` the x position); 3358993827's widget uses it to tell which half of the screen it is on.
- **A picture's stored smaller copies.** PNG/JPEG textures keep their own smaller copies (3013702907: five levels). livewall decoded only the first and built the rest itself; it now uploads the stored ones, as WE samples them. This changed 3013702907 only a little (13.78 → 13.71 in the browser).
- **Solid layers with effects.** A solid layer made from an image material (genericimage4 with `util/white`) gave its effects a clear picture: livewall drew it with no texture, and an unbound texture reads as clear. 3358993827's red dot pattern (the workshop "Dot Matrix" effect on such a layer) was missing; it now gets its own textures.
- **HDR scenes glow through the HDR chain, also without Ultra.** WE 2.9 with Ultra off drew no standard bloom on HDR scenes: 3013702907's white cut-outs had no haze in WE, but a thick one in livewall (MAE 13.75; bloom off 3.25). A copy of 3299228616 with only `"hdr": false` matched livewall's standard bloom in WE (0.53, "same"), so the HDR flag is what changes it. In the program, the bloom setup loads the HDR materials when a renderer flag (0x2000 at +0x158) is set and the standard ones otherwise (0x14016F920), and the bloom draw (0x140174790) branches on the same flag. Running the HDR chain on the normal 8-bit frame matched best (3013702907: 1.57 against WE's own 0.77; 3299228616: 3.6 → 1.0; 3509243656: 3.98 → 3.50; the other two HDR test scenes unchanged).
- **Test hygiene: a test browser is a media item.** WE's now-playing widgets showed "LIVEWALL SCENE" during the retest. A page playing sound in a browser used for testing shows up in Windows' media controls under its title (checked: "smtc test page | Playing"). The browser had the scene player open, whose title is "livewall scene". livewall's own web helper playing the same page listed nothing (old build). So 3358993827, 3151551777 and 3122339805 differed partly because of the test setup, not livewall. The item stays after the page is left (it showed "LOCALHOST:8765/SCRATCH/…" in the next run, and a white cover square in 3151551777 and 3122339805). Before a WE capture, check that Windows lists no media item (GlobalSystemMediaTransportControlsSessionManager) and keep any test browser on a page with no sound.
- **Random by design.** 2975469561's lightning lands at random places (sphere emitter, random turn) at a fixed rate; WE's own two runs differ (one caught a flash, the other not). 3554354268's music player script asks for a layer the scene doesn't have ("playerbackgroundprogbarexception"), so it fails in WE too.
- **Perspective layers.** A layer of a flat scene with `"perspective": true` (the editor's *Perspective* box) is not drawn flat. Wallpaper Engine sees it through a perspective camera with the scene's `perspectiveoverridefov` (95° by default), standing where depth 0 fills the same view as the flat camera: distance = half the visible height ÷ tan(47.5°). Measured on copies of 2185197772 (Astronaut) with three astronauts at depths 0, 100 and 300, fitting the camera distance: 990 for a 2160-tall scene (1080 ÷ tan 47.5° = 989.6), 1980 for a 4320-tall one, at any width; livewall then matches to 0.10 and 0.09. Depth 0 looks the same either way; a layer at depth 100 is drawn 1.11× larger, which is why the Astronaut was bigger in WE. Of the installed scenes only 2185197772 uses it (14 layers, depths −100 and 100).
- **A name clash between the player's files (fixed).** The player's files share one global scope. The cover-colour code (media integration) added an `hsvToRgb` in scripts.js returning 0..255, and because scripts.js loads after particles.js it replaced the particles' 0..1 one. Every particle system re-tinted by a colour override then drew 255× too bright, clamped to white: 2981249186's purple fog came out as a grey haze (3.78 → 1.48 in the browser once renamed). The packer (tools/pack.c) now fails the build when two player files define the same top-level function.

### The four unexplained scenes, looked at (2026-12-14)
- **Sprite sheets spread over several pictures (fixed).** A sheet's frames can sit on more than one picture, and each picture has its own size: 3113752188's blinking eyes are 6609×6417 (frames 0–8), then 6609×2139 (frames 9–11). livewall placed every frame by the first picture's size, so frames on the second picture read the wrong area (a dark wedge on the chest). Fixed: a frame is placed by its own picture's size. In the browser this took the scene from 2.70 to 2.02 against WE's frame.
- **User textures (`usertextures`, added).** A pass can list user textures beside `textures`, slot by slot:
  - A string names a user setting of type `scenetexture` (the picture the user picked; 2938612768, 3662790108). An empty setting keeps the slot's file, as every tested scene ships it.
  - `{"name": "$mediaThumbnail", "type": "system"}` is the cover of what is playing (3554354268's cover frame, slot 1 of a blend effect; 2938612768's full-screen cover layer, slot 0). With no cover the slot keeps its file: 2938612768 scored 2.7 against WE that way, and 81 with the slot left blank. With a cover the cover replaces it (checked with a generated test picture).
  - Other types are reported as missing (3662790108 has `usershortcut`, not yet looked at).
- **`getAnimation()` with no name** means the bound property's animation: "Omit the name to use the bound property's name" (WE's ui/dist/monaco/autocomplete/lib.sceneScript.d.ts, IObject). 3554354268's alpha script plays its fade that way when the cover changes.
- **A Lonely Winter (1851524277): a random light shaft.** WE's first run has a bright ray from the top; its second run doesn't. livewall's frame is 5.96 from run 1, 3.55 from run 2, and the runs are 4.03 apart. The ray is a `light_shafts_1` particle (sphere emitter, 0.3 a second, random size, turn and colour).
- **Not explained yet:**
  - Jinx (3096277901): WE's top centre-right is brighter than livewall's in both of its runs and in both tests (mean 172–177 against 154), while the face on the left matches (82.4 and 82.3 against 82.6), so it is not random. The difference is spread over the upper right; hiding any one layer or effect doesn't remove it; the light shafts matter (hiding them: 5.98 → 7.9). Making the shafts white scored better against one run and worse against the other, so the shafts' colour rule isn't shown to be the cause.
  - Ruan Mei (3113752188): after the sprite fix, what is left is mostly its two light shafts (hidden: 1.15). Not shown to be random or wrong.
  - Galactic Emperor (3554354268): in the first retest its cover frame was black in livewall and showed a picture in WE. In the rerun after the fixes (nothing playing), WE's frame was black too, so that picture was a leftover cover. The scene still differs (4.79, WE's runs 3.10 apart). Measured on a 6×4 grid, livewall differs from both WE runs most left of the middle (about 8 in two cells, where WE's runs differ by 0.2–3.8); the top-left clock differs between WE's own runs too. The dark silhouette right of the girl is as bright as in WE (31.5 against 30.8 and 30.7). Cause not known.
- **Rerun after these fixes (2026-12-14, scenetest, both WE runs scored):** Ruan Mei 1.15 (same; was 2.83), 2938612768 0.93 (same), A Lonely Winter 3.94 / 3.73 against a floor of 2.11 (differs: livewall is off from both runs at the top left, about 17 a cell where the runs differ by 5.5–12.8; cause not known), Jinx 10.1 / 6.98 against a floor of 12.5 (WE differed from itself more than from livewall in this run), Galactic Emperor 4.79 / 5.00 against 3.10 (differs).

### Jinx's light rays, isolated in WE (2026-12-14)
Test copies of 3096277901 with only the "Light shafts 1" system, one ray fixed in place (no random size, turn, colour or movement), on black; each captured in WE's test window (scenetest), WE's two runs identical.
- **As shipped** (colour override `colorn` linked to a setting, "1 1 1"; opacity linked to a setting stored as 0.38 with the setting at 0.29): WE draws the ray **white**; livewall golden (the preset's random colour). Light in WE: 1,023,312 per channel; livewall red 414,253.
- **Opacity typed in as 0.29** (no link): WE's ray is 1.31× dimmer than as shipped (= 0.38 / 0.29), still white.
- **Setting changed to 0.1**, opacity still linked: WE's ray is identical to the shipped one, to the pixel. So for a particle system's `instanceoverride` WE used the stored value (0.38), not the setting.
- **Same link on an ordinary layer's opacity** (the background picture, stored 1, setting 0.29): WE used the setting; livewall matched it (MAE 0.06). So WE's test window does apply settings; only the instance override ignored it.
- **No colour override:** WE's ray is golden like livewall's, 1.36× brighter (the opacity above).
- So two differences: (1) a set `colorn` of white re-tints the ray white in WE; livewall skips the re-tint when the set colour equals white (the rule noted on 2026-12-11 compares with the system's own colour; this shows white set on a file without `colorn` still re-tints). (2) A setting linked inside `instanceoverride` is not applied by WE (seen in its test window; the desktop not checked).
- In the full scene, 12 random outcomes in livewall gave 149–159 for the top centre-right against WE's 172–177 in 4 runs, so random placement alone doesn't explain Jinx.
- **Read in the program afterwards (2026-12-14), partly:** on loading a particle layer (0x1401845B0–0x1401845FD), WE reads the override block into system +0x7A0 (0x14019D9A0), passes it to 0x1401A55E0 (not followed; maybe where setting links are hooked up) or, with no block, fills defaults (0x140225C20: set colour −1 = not set), then runs the re-tint check 0x140206030 on system +0x2E0. That check compares the set colour (override +0xEC, used when its red is ≥ 0) with a colour at system +0x314..+0x31C, and also re-tints when bit 8 of +0x300 is set; the result goes to bit 2 of +0x417. The constructor (0x1401792DC) zeroes +0x314. So the comparison seems to be with black, not with the file's `colorn`: any set colour but black would re-tint. Not yet ruled out: a write to +0x314 between construction and the check. The 2026-12-11 note ("differs from the system's own colour") is in doubt.
- **Correction, same day: setting links in a particle override do apply.** Program: the override's number reader (alpha's, 0x14019E7F0; registered at 0x140225DE9 for the field at override +0xD0) stores the plain `value` first (0x14019E877), then 0x14019EAA0 reads `user` and creates a link object (vtable 0x140591718). When the link is applied was not read. Captures: a ray living 3 s (so the one captured was made after loading) drew white and small, i.e. with the settings (colour white, size 0.29), where the stored values were red and 1.57; the earlier long-lived ray, made during the warm-up at load (`starttime`), kept the stored values (0.38, red, 1.57) to the end. So particles made at load use the stored values and keep them; later ones use the settings. The earlier bullet saying WE doesn't apply the link is wrong.
- **Re-tint compared with black, confirmed by capture:** a particle file with its own `colorn` "1 1 1", set to white by the scene, still drew white (same light as without `colorn`). So the check compares with the instance colour the constructor zeroes, not with the file's colour; any set colour but black re-tints.
- **How setting links reach a particle override (program + captures, 2026-12-14):**
  - Load (0x14017F93E–0x14017F982 and 0x1401845B0–0x1401845FD): the override block is read with its stored values (the reader keeps `value`, 0x14019E877, and registers the link with the scene's link manager, 0x14019EB3A → 0x1401A6F80). The colour re-tint check runs right then, on the stored colour.
  - Later, when the settings are applied, the manager writes each linked field through its setter (0x14019E6E0), whose callback only marks the override changed (0x140205D50: override +0x1B8 = 1). The per-frame update sees the mark and runs the re-tint check again (0x14020A43B–0x14020A45C).
  - A particle keeps what it was made with. Captures: a long-lived ray made during the warm-up kept the stored opacity, colour and size; rays living 3 s used the settings (opacity alone: 0.26 of the light = 0.1 / 0.38; colour and size: white and small).
  - So: particles made during the warm-up (`starttime`) use the stored values; particles made after use the settings. Not read: the exact frame at which the settings are applied.
- **Re-tint check (0x140206030):** compares the set colour (override +0xEC, used when its red ≥ 0) with the instance's stored colour (instance +0x34..+0x3C); a difference of the epsilon at 0x14059D248 or more in any channel re-tints, unless bit 8 of instance +0x20 is set. The re-tint flag goes to 0x1401E7150, which multiplies by the set colour only when it is on and the system lacks `hascolor`. Where the stored colour comes from was not found (the 0x1401792DC write is at layer +0x314 of another object, not this one). Captures settle what it is at load: neither white (a file with `colorn` "1 1 1" set to white re-tinted) nor black (3096277901's ray set to black drew black, livewall now MAE 0). So any colour a scene sets re-tints.
- Retest with these rules (2026-12-14): Jinx's top region 168.4 (WE 166.9 / 168.5). 3402234131 (black smoke) 12.4 → 10.5, MAE 2 10.0, floor 8.6. 3151551777 8.8 (floor 3.4), unchanged: its gap is elsewhere.

### Scene zoom and the camera's zoom multiply (2026-12-14)
- Persona 3 Reload (3151551777) came out 1.010 smaller in livewall than in WE (fitted by enlarging livewall's picture around the middle; WE's two runs fit at 1.000).
- Program: the flat view's scale uses the scene's `zoom` setting (general field at +0x15C, registered at 0x14018ECBE) multiplied by the camera's zoom (+0x11C) (0x14019ABF8–0x14019AC09). The camera's zoom is set each frame from the active camera layer (0x140170405), or from a camera path that is playing (+0x33C), or else from the scene's own camera zoom (+0x144, 1 at load, 0x14017912A) (0x14017046C–0x140170483).
- WE runs scene scripts in `bin/scenescript64.dll`; where `setCameraTransforms` writes was not read. Captures settle it: a copy of 3151551777 with the setting 1.01 and its script removed matches livewall exactly (fit 1.000), and the original (whose script sets zoom 1.01 when "Train Shake" is on) is 1.01 larger again. So a script's zoom is the camera's zoom and multiplies the setting; it doesn't replace it.
- Not confirmed: that `getCameraTransforms().zoom` gives the camera's zoom (1 at load) and not the setting. The player assumes it, as the program keeps the two apart.
- Camera layers: the same product means a camera layer's zoom multiplies the setting too. None of the 61 test scenes has both a camera layer and a setting other than 1, so this is not checked by capture.

### Solid layers made from a texture are sized from it (2026-12-14)
- Momo Ayase (3358993827) has a solid layer (`"solidlayer": true`) whose material is an image material with `util/white` (32×32). A Workshop dot-matrix effect on it keeps its dots round with `g_Texture0Resolution.xy / .y`. WE drew the dots stretched sideways with the screen (larger ovals); livewall gave the effect the layer's size (1920×1080) and drew round dots.
- Program: the effect picture's size comes from the layer's size function (vtable slot 0x160, called at 0x140246794); the code that fills `g_Texture0Resolution` (uniform id 0x3F, named at 0x140003280) was not found.
- Captures settle it: a test copy with the same layer's model swapped for a plain image model with the same texture (no `solidlayer`) drew the same stretched dots in WE, and livewall already matched it ("same"). So WE treats a solid layer made from a texture like a picture layer: its effects get the texture's size. livewall now sizes it from its texture; a solid layer without a texture (shader `flat`, Pixels' audio bars) keeps its own size.
- Result: Momo Ayase 3.22 → 1.60 (WE's own difference 1.08), "same". The other five test scenes with such layers render the same with and without the change (≤ 0.03), except Pixels, whose differences sit in its clock, log and number panels, which show the real time.

### Shadows Die Twice and Pixels, looked at (2026-12-14)
- **Shadows Die Twice (1725510475): no gap.** The extra light ray at the top left is random: the region's brightness in WE's 14 captures spans 95–129, in livewall's 12 renders (t 1–12) and 7 captures 97–125.
- **Pixels (3122339805): the log times are right.** WE shows "03:23" like livewall; its first digit is cut off at the panel's left edge, which made it read as "23" at small size. The log, word and number panels are random or follow the real clock, so they differ between WE's own runs too.
- **Pixels: what does differ is small text.**
  - WE draws the 9 pt pixel font (FreePixel, layers at scale 0.5) thin, faint and broken; livewall draws it bold and smooth. WE's letters are also about 5% narrower.
  - "COUNTDOWN EXPIRED" has a tint effect with a painted mask (`masks/tint_mask_3012d0b4`, 406 × 106, R8, LZ4). The mask is the layer's saved `size`: five patches 72 pixels apart that sit over w, d, h, m and s of the saved text "00w 00d 00h 00m 00s" when the text starts 32 pixels (`padding`) into the picture and letters are 18 pixels wide (19 × 18 + 2 × 32 = 406). So WE's text picture includes the padding on every side even without a background. At run time WE colours different letters than livewall (and more patches than five show), so the size of the text picture once the text changes is not yet known.
- **Text glyph advances (2026-12-14).** WE asks FreeType for the font at point size × 64 at 300 dpi (0x1401B8632, `FT_Set_Char_Size(face, 0, pt × 64, 300, 300)`), but each glyph moves the pen by a whole number of pixels: the exact advance with its fraction cut off. Measured in WE with FreePixel (advance 0.5 em) at 6, 8, 9, 10, 12 and 16 pt, 20 letters each, scaled so exact advances would come out the same: the pitches were 12, 16, 18, 20, 25 and 33 pixels (exact 12.5, 16.67, 18.75, 20.83, 25, 33.33). That is why small text in WE is up to 4% narrower than livewall's was. livewall now places glyphs one by one at those whole-pixel steps (`drawText`).
  - **The padding is in the picture without a background too.** In a WE capture of the countdown (left aligned, scale 4, tint mask), the mask's patches (72 mask pixels apart) fall 2.55 screen pixels per mask pixel apart: a picture of 368 text pixels, the 17 letters' 306 plus 32 padding a side. The text's ink starts at the layer's origin, so the padding sticks out past it. Not checked: the same with a background, and the picture's height (the mask is 106 tall, the line 37.5 plus 64).
- **Why WE's small text looks thinner (2026-12-14).** Plain text (no outline, shadow or blur) is drawn by `shaders/font.frag` reading the letters' coverage from an R8 atlas, as livewall does. The letters are made by FreeType with `FT_LOAD_RENDER | FT_LOAD_COLOR` (0x100004, at 0x1401B9E7D) and no `FT_LOAD_NO_HINTING`, so they are hinted: a pixel font's strokes snap to whole pixels with hard edges. A WE capture of FreePixel at 9 pt, scale 0.5, with and without a tint effect (`v_pix_small`): both are equally thin and broken, so the effect plays no part. The browser canvas livewall draws with has no hinting setting (`textRendering` changes nothing): about half of each letter's pixels are partly covered, and shrunk 2.85 times they average into bolder, even strokes. Matching it would need a hinting font rasterizer (FreeType) in the player.
  - **Done (2026-12-14): FreeType 2.15.0 in the player.** `tools/freetype/build.bat` builds it with Zig's clang into `src/scene/freetype.wasm` (404 KB; TrueType, CFF, their hinters, the auto-hinter and the smooth rasterizer; no imports). Plain text takes its glyphs from it, as WE does: `FT_Set_Char_Size(face, 0, pt × 64, 300, 300)`, the Unicode map, `FT_LOAD_RENDER | FT_LOAD_COLOR`, each glyph's bitmap placed at whole pixels, the pen moved by the unhinted advance cut down to whole pixels (FreeType's `linearHoriAdvance` gives exactly the 12, 16, 18, 20, 25 and 33 measured above). Distance-field text (outline, shadow, blur) still comes from the browser, as WE builds that from outlines. The exe grew from 427 KB to 596 KB. Results: the font-size copy 3.05 → 0.92, the countdown copy 4.33 → 2.81, the small-text copy 0.11, Pixels 5.67 → 5.13; the other text scenes unchanged.

- **Text line spacing (2026-12-15).** A text layer's lines are one FreeType line height apart: the font's hhea ascender − descender + line gap, at the pixel size, rounded to whole pixels (FreeType's size metrics). livewall had left the line gap out. Pixels' NUMBERS panel (FreePixel 9 pt: 37.5 pixels without the gap, 42.19 → 42 with it) measured 14.75 screen pixels a line in WE against livewall's 13.25; with the gap livewall gives 14.75 too, every row on the same pixel ±1. Pixels' MAE against WE 4.76 → 3.18; what is left is the log panel, whose script picks random entries.


- **Puppet IK (2026-12-15).** Sorcerer Girl (3085236733) differed only at the hand: with the hand's animation stopped, WE and livewall matched to the pixel; with every frame held at frame 50, WE turned the hand about three times as far. Its bone 2's settings say `"ik":true`, and the skeleton's two attachments serve it. Read in WE 2.9.0.23 with Ghidra (decompiled; nothing copied):
  - **Settings** (reader 0x1402BF310, into the bone's record at +0x68; bones are 0xF0 bytes): flags `ik` 0x4000, `ikce` 0x8000, `ikr` 0x40, `ikg` 0x20, `ikse` 0x80, `ikfe` 0x100; `gd` a direction (+0x1C), `ikd` the chain depth (+0x58), `ikrd` (+0x5C), `ikrminl`/`ikrmaxl` (+0x60, +0x64, read only with `ikce`).
  - **Attachments**: a name, the bone they serve, a kind and a 64-byte transform in the model's space; their animation tracks (MDLA version 2's first block) use the same 9 floats a frame. Kind 0 is the goal (the hand's sits exactly on bone 2's rest place), kind 1 the point the limb bends toward.
  - **The solver** (0x14031BF90): up to 10 rounds. Backward: the end bone is put on the goal; from the end toward the root each joint is kept its bone's length from the next, keeping its direction, except that the last link and the links within the first half of the chain's length are bent into the plane of the goal direction and the bend point (with the bend point's offset, not made unit length, pushing the joint to its side). If the goal is out of reach the chain lies straight along the goal direction. Forward: the root goes back to where it was when it has a parent, then each joint is put its bone's length from the one before. Stop when the end is within 0.1 (squared distance) of the goal. Then each chain bone turns the shortest way (quaternion arc; none above 0.9999999) to point at its child's new place, and the end bone takes the goal attachment's turn (its axes made unit length); with `ikr`, when the goal is more than 1 unit away, it blends (slerp) toward pointing its x axis at the goal, fully at `ikrd` past that. With `ikfe`, or with no goal, the end bone takes its chain parent's turn instead. The pass at 0x140318790 (pull each link to its length, first link only its free end, `ikse` stretching) serves goals of kind flag 4 (not seen yet).
  - **Result** (models.js puppetIk): the rule predicted the hand's motion (rest → frame 50, scene units) as fingers 70,7 and orb 4,−51 against WE's measured 59,3 and 18,−56 (before: 8,−1 and −8,−19). Drawn, the held-pose copy went from MAE 7.65 to 5.96 against WE (WE's own run-to-run floor 6.30); the hand's grid cells from 45.9 and 35.2 to 15.9 and 17.3 (butterflies and particles left). The eight other puppet scenes draw pixel for pixel as before. The whole scene: 9.87 → 6.91 against WE (4.95 against its second run, floor 5.77); the hand's cells from 40.8 and 38.8 to 21.2 and below the top five.
  - **Turn limits (`ikce`, 0x140318300):** the angle from the parent direction (parent to bone) to the direction to the next joint, measured in the model's x-y plane, is held within `ikrminl`..`ikrmaxl` (radians) by turning the direction back to the nearer limit; used in the backward pass from the third joint and in the forward pass from the second. WE reads the limits for any bone with `ikce`, IK end or not (the reader skips to 0x1402BFB6A); the `ikrmin`/`ikrmax` keys some files carry are not read.
  - **Checked on edited copies of the hand (one setting each, every frame held at frame 50), against WE 2.9:** goal out of reach with `ikr` (7.11, floor 7.03), out of reach without `ikr` (4.61, floor 4.18: the hand in the same place and pose, the rest the purple sparks), `ikfe` (5.13, floor 8.42), the bend point mirrored (8.99 / 5.99 against the second run, floor 7.00), the middle bone limited to 0.5..1.0 (4.18, floor 6.10) and to −1.0..−0.5 (6.35 / 3.78, floor 5.74).
  - **Not built yet:** `ikse` stretching and goals with flag 4 (only the pass at 0x140318790 uses them), several goals sharing a root (WE averages the root's place and turn). The code that builds chains and goal flags was not read; the chain as the IK bone and its `ikd` parents fits every test above. Only 1 of the 62 test scenes uses IK.

- **Reading WE's program with a decompiler (2026-12-15).** Ghidra 12.2 (Apache 2.0) turns wallpaper64.exe's functions into readable C, far faster and safer than reading dumpbin's disassembly. It needs Java 25 (Microsoft's portable JDK zip works; Java 21 is refused). Run headless: `support\analyzeHeadless.bat <project dir> we -import wallpaper64.exe -postScript Decomp.java <out.txt> <hex addresses>` once (the full analysis takes about 15 minutes and is saved in the project), then `-process wallpaper64.exe -noanalysis` for later functions. When %LOCALAPPDATA% is redirected for the running process (as in some sandboxed shells), its settings, cache and temp folders must be moved out of it (`-Dapplication.settingsdir`, `-Dapplication.cachedir`, `-Dapplication.tempdir`, `-Djava.io.tmpdir` in support\launch.properties), or the plugin framework stops with "The data file must be inside the data dir". The function table (.pdata) gives exact function bounds for the disassembly too.
- **Cursor-driven puppets in comparisons (2026-12-15).** 3383204832's tickling hand follows the cursor: drawn with the cursor in the middle it differs from the comparison's frame by 10.4, with it off to the right (ptr=1.5,0.5) by 2.0. Re-render such scenes with the captured `ptr`, not the default.

- **Instance overrides reach child particle systems (2026-12-16).** WE applies a layer's `instanceoverride` (count, size, speed, alpha, lifetime, colour) to the layer's child systems as well, not only to the main one. Read in the program: `FUN_1402060d0` runs the override steps (`FUN_1401e71b0`) with the owning layer's override record (`param_1[1] + 0x7a0`), then calls itself for every child system (the static and event children lists); each system's step list is built from its own definition, so a child's emission rate and count are scaled by `count` too. `rate` was already right: it scales the layer's time step (+0x884), which drives the children too. livewall gave the overrides to the main system only, so Galactic Emperor's `emberglow` child (alpha 0.59, size 0.66 in the override) drew a glow far brighter and larger than WE's. Checked on an edited copy showing only the two ember layers, captured in WE (floor 1.01): 2.91 before (other seeds 4.04, 4.30), 1.25–1.74 with the overrides on children, 1.25–1.45 with `count` on children too.
- **Mapping WE's instance override fields.** The name table at 0x140226000 stores each field's offset on the entry created just before it (the `mov [node+34h]` follows the next name's insertion), so read it one entry later than it looks: alpha +0xCC, size +0xD0, count +0xD8, speed +0xDC, lifetime +0xE0, brightness +0xE8 (rate +0xE4), colorn +0xEC, control points from +0xF8 (12 bytes each), their angles from +0x158. In the particle system the record starts at +0x7A0 (rate +0x884, colour +0x88C). `lifetimerandom` registers a step that multiplies its min and max by lifetime (0x1401DBE29).
- **Checking whether a difference is random (2026-12-16).** A scene that differs from WE is not proof of a fault: Happy 10k Chips (3491889918) scored 3.2 against a WE floor of 1.1, yet on hearts-only copies captured in WE (as shipped, and with lifetime, count or size set to 1) livewall stayed within WE's own run-to-run difference every time (4.6 against 12.1, 4.8 against 5.8, 12.9 against 19.6, 1.1 against 1.7): its pixel hearts are random and the floor was low by chance. Galactic Emperor's magenta streak (stretched, colour-cycling text) and its cursor trail matched WE on their own copies (0.06, 0.05). Before fixing, isolate the layer in an edited copy, capture it in WE with the mouse still, and compare several seeds.

- **Scenes without Wallpaper Engine's folder, scored against WE (2026-12-16).** All 62 test scenes rendered at each capture's time with WE's folder and without it (`base=1`), one seed, each scored against that scene's WE capture (the lower of its two runs). The largest loss without the folder is 0.31 (Galactic Emperor), then 0.25 (Shin Godzilla 3094637759), 0.24 (Angel 3402234131), 0.23 (Pixels 3122339805); 46 scenes move by under 0.01 or gain (up to 0.19, 3096277901). Only captures made from 2026-12-16 on store the cursor and clock (`Options` in results.csv); older ones were drawn here without them, so their absolute scores differ from the comparison's (for example 2406282996 62.9 against 0.27), while the with/without difference is unaffected.

## Memory check before the scene release (2026-12-14, same machine, 1920×1080, 30 fps cap)

Measured on a test-screens copy with its own APPDATA, drawing even when covered. Memory is the private working set of the engine and every process it started; graphics memory is `GPU Process Memory` dedicated plus shared, as Settings' status bar counts them. Settled = the average of the last 5 samples of a 30–45 s run. Test files were made with ffmpeg (`testsrc2`, H.264, 30 fps) and a canvas page with 50 moving circles.

| Wallpaper | Peak memory in the first seconds | Settled memory | Graphics memory |
|---|---|---|---|
| Aurora (built-in) | 3 MB | 2.3 MB | 61 MB |
| 1080p video | 57 MB | 12.5 MB | 146 MB |
| 4K video | 115 MB | 18.6 MB | 302 MB |
| Web page (canvas) | 85 MB | 85 MB | 83 MB |
| Scene: Pixels (3122339805, 2.3 MB package) | 306 MB | 287 MB | 250 MB |
| Scene: Momo Ayase (3358993827) | 374 MB | 200 MB | 445 MB |
| Scene: Angel - Lady Demon (3402234131, 22 MB package) | 409 MB | 298–303 MB | 562 MB |

- The README's memory numbers hold (built-in ~3, 1080p 12, 4K 25, web ~95, scenes 100–340 MB). The memory a video shows in its first seconds (a 4K one showed 269 MB in Settings right after an update) is the start-up peak; it is handed back once playing, as measured on 2026-11-22.
- Video and built-in graphics memory match "Where memory still goes" and "The source-reader player" above: nothing new to win there without new evidence.
- **Scenes, process by process** (settled):

  | Process | Plain web page | Pixels | Momo | Angel |
  |---|---|---|---|---|
  | Browser's graphics process: memory | 27 MB | 190 MB | 83 MB | 135 MB |
  | Browser's graphics process: graphics memory | 83 MB | 249 MB | 445 MB | 562 MB |
  | Page (the scene player's script): memory | 15 MB | 56 MB | 75 MB | 127 MB |
  | The rest (browser, network, storage, crash handler, helper) | ~40 MB | ~40 MB | ~40 MB | ~40 MB |

  Two parts are bigger than a plain page and not yet explained: the graphics process's memory (up to 190 MB) and the player's own memory (up to 127 MB). In the player, `fileCache` keeps every file it read for the whole run (texture files included, after they are on the graphics card), and a scene in a `scene.pkg` keeps the whole package (Angel: 22 MB). How much of the 56–127 MB that is has not been measured, so nothing is changed yet.
- **Done: the player forgets its files once the scene runs** (`forgetFiles()` after `report.ready`; `fileCache` and the package are dropped, and a file wanted later reads the package again, counted in `report.reread`). Two runs each, same test copy, the page's memory and the total of all processes:

  | Scene | Page before | Page after | Total before | Total after |
  |---|---|---|---|---|
  | Momo Ayase (3358993827) | 75–76 MB | 40–44 MB | 199–200 MB | 164–168 MB |
  | Angel - Lady Demon (3402234131) | 127–130 MB | 97–100 MB | 298–303 MB | 273–276 MB |
  | Pixels (3122339805) | 56 MB | 62–63 MB | 287 MB | 284–291 MB (no change) |

  Layers loaded and drawn stayed the same (Momo 31/12, Angel 25/24, Galactic Emperor 32/26; Galactic's script error `playerplay.origin init` was there before the change too). Galactic Emperor (3554354268), whose script makes layers in `init`, settled at 376 MB, above the README's old top of 340 MB: the README now says 100–380 MB.
- Reading a file after the start works: a made-up scene in a `scene.pkg` whose script calls `thisScene.createLayer` 3 s in, run live, saved `{"reread":1,"missing":{},"layers":2}` from inside the page (read back from the browser's Local Storage).
- Not explained yet: the browser's graphics process memory (83–190 MB on scenes against 27 MB on a plain page).

## What Wallpaper Engine 2.9 added for scenes (2026-12-14)

From Wallpaper Engine's 2.9 announcement (10 December 2026, read through Steam's news API). This PC has 2.9.0.23 (build 27318331, installed 2026-12-13), so the 2026-12-14 retest captures were made with 2.9; the program facts above were read from 2.8.42 and may have moved. Nothing below is supported in livewall yet.

- **Paths:** a new layer kind drawn in the editor; image layers, text and particles can follow it or bend along it, and the path itself can be animated. Particles get a path emitter and "move along path" / "force along path" operators.
- **Effects:** two new built-in effects, Depth Shimmer and Water Overlay (shaders in the install, like the others).
- **Blend modes:** subtractive, modulate 2x, negative tint, inverse multiply, modulated additive. Soft blending for models.
- **3D:** clustered forward lighting, soft shadows (PCSS), ambient occlusion (SSAO) and light shafts from directional lights (SSAO and PCSS are user options under Performance); sprite layers in 3D scenes; animation state machines, 1D/2D blend animations; model material options (UV scrolling, mirroring, clamping, fog, shadows, double-sided lighting, colour write).
- **Particles:** collide by radius, distance to camera as a remap input, an ambient lighting option, soft particles.
- **SceneScript:** `engine.animate` (animate a property), full camera control with `cameraEvent` callbacks, state machine and blend parameter functions, layer duplication, a layer index for `createLayer`, a smooth look-at helper.
- **Puppets:** "appearances" (switch between alternative drawings).
- **Wallpaper settings:** new "Layout" entries (titles, text boxes with simple Markdown, dividers, images) that are not settings; custom HTML/CSS in the settings list is gone.
- **Other types:** application wallpapers can no longer run at all; Workshop web wallpapers lose iframes and page redirects.

Checked the same day: none of the 62 Workshop scenes on this PC uses any of it. A read-only scan (scene.pkg and loose files) looked for path objects, the path particle parts, the two new effects, blend modes the player does not know, and the new SceneScript calls; it finds all three of Wallpaper Engine's own path examples (`assets/scenes/particleelementpreviews/forcepath`, `layerpath`, `movementpath`), so it works. Steam says none of the 62 was updated by its author after 2.9 came out (the newest, Jimbo's, on 2026-12-09). Among Wallpaper Engine's own particle examples, the only parts the player does not know are the new path ones: emitter `layerpath`, operators `movementpath` and `forcepath`. In scene.json a path is an object with a `path` member (`closed`, and `points` with `position`, `incoming`, `outgoing`, `mode`) and a `pathquality`; things that use it list it under `dependencies` with type `path`.

## Wallpaper Engine's base files, measured (2026-12-15)

- Shared files: details in [BASE_FILES.md](BASE_FILES.md). In short: `util/noise` keeps two channels as shifted copies of the other two (+37, +17); `greyscale()` weights red 0.11, green 0.59, blue 0.3; the bloom blur's 13 weights are a bell curve of spread 7/3 taps.
- The particle dots (`particle/halo`, `halo_2` to `halo_6`, `chromaticdot`, `star`, `normal_ring_smooth`) are 64 or 128 pixels, clamped. `halo` is close to a bell curve (spread about 0.3 of its half size, peak alpha 235); `halo_5` is a ring at 0.7; `halo_6` a disc with a soft edge from 0.6; `star` has thin uneven rays. `normal_ring_smooth` is a normal map with the sideways parts in green (down) and alpha (right), red as the ring's height.
- `util/perlin_256`: four channels of smooth tiling noise, each with its own level (means 95, 108, 145, 112) and partly linked to each other.
- The colour ramps in `materials/gradient` are 64×2 (the toon ramps one channel: a hard step, and a smooth one); the fire, neon, rainbow and similar ramps are picked colours.
- The scene player includes each file once, where it first appears, even inside an `#if` that is off: a shader that switches between two include sets must include what both need first.
- Particle pictures (measured on the 33 that the test scenes use): drawn shapes in a sprite sheet whose frame list sits in the `.tex` file (TEXS). Most are one transparent shape per frame. Light shafts, beams and the raindrop are close to a curve across times a curve along (within 2–8 levels on average). `wave` and `bubble3` are opaque and keep the shape in the colour. Normal maps (`drop_normal`, `normal_pinch_rotate`, `normal_splash`) keep the height in red, with green and alpha following its slope: for `normal_pinch_rotate` green = 128 + 6.7 × the left-to-right change of red, alpha = 128 − 6.7 × the top-to-bottom change. The leaves sheet has 5 columns and a sixth row that lies outside the picture, which wraps around.
- The random pictures (`util/noise`, `clouds_256`, `perlin_256`) can be matched in kind but not value by value: our noise has the same spread (74 levels), no link between neighbours and a quarter of its values in each quarter. Clouds and perlin have the same mean, spread and smoothness. Scenes that place things by sampling them (3491889918, 3402234131, 3521337568) still differ by 3.7–9.6, because each value falls elsewhere. Shipping Wallpaper Engine's own (the user's choice) brought those scenes to 2.3, 0.4 and the drawn particles' share; all 62 scenes without Wallpaper Engine's folder: 60 within 2.5, total 23.5. Noise's channels 2 and 3 equal channels 1 and 0 read (37, 17) away in all but 1039 and 522 of 65536 values.
- Fonts from Wallpaper Engine's folder, replaced by Windows fonts (20 tried on every scene that uses each): Atami looks most like Franklin Gothic Medium; Alcubierre, Monofur and CursedTimer like Courier New; 8bitOperatorPlus8 and summer85 like Calibri. The gain is small (text is a small part of most frames).
- The scene player's log line cuts long reports short, so a list in it (shaderErrors) may have no end. `basecheck.ps1` now finds failures in a cut-off list too, after a renamed shader failed unseen in one run.

## WebView2's memory settings on scenes (2026-12-16, same machine, 1920×1080, 30 fps cap)

Measured with the web helper alone (`-web 100 - 0 30 <project.json>`, a throw-away APPDATA), a test build that could switch each setting through environment variables (not kept). Memory is the private working set of the helper and every WebView2 process under it; graphics memory is `GPU Process Memory` dedicated plus shared.

- **Browser switches gave little.** After 25 s, against 224 / 251 / 241 MB (Angel 3402234131, Momo Ayase 3358993827, Pixels 3122339805): no spare page process (`--disable-features=SpareRendererForSitePerProcess`) 209 / 251 / 243; the network part inside the browser process (`--enable-features=NetworkServiceInProcess2`, one process fewer) 204 / 248 / 254; a smaller young-object area for scripts (`--js-flags=--max-semi-space-size=1`) 176 / 244 / 244. Graphics memory did not change with any of them. None is used.
- **`ICoreWebView2_19::put_MemoryUsageTargetLevel(LOW)` halves a scene's memory once it settles.** Microsoft describes it for inactive pages: the browser drops what it can rebuild and lets Windows take back pages it isn't using. Over two minutes (memory at the end; processor as % of one core; 3D engine busy):

  | Scene | Memory | Processor | 3D busy |
  |---|---|---|---|
  | Angel | 217 → 134 MB | 15.1 → 15.6% | 36.7 → 37.1% |
  | Momo Ayase | 153 → 61 MB | 9.2 → 9.7% | 25.6 → 27.2% |
  | Pixels | 219 → 132 MB | 17.6 → 19.6% | 16.0 → 16.0% |
  | Galactic Emperor (3554354268), real build | 392 → 132 MB | 22.0 → 18.3% | 36.1 → 34.8% |
  | Angel, real build | 217 → 138 MB | 15.7 → 17.5% | 35.0 → 27.0% |

  Page faults per second rose (Angel 100 → 708, Pixels about 1,100 → 2,500): pages taken back and touched again come back from RAM; pages read from disk stayed at 0–3 a second for the whole PC. The 3D engine kept working, so the scenes kept drawing. At 25 s the memory is still the old one: the browser gives it back within the first two minutes, so the README gives both numbers.
- **Same picture.** Each scene drawn at 8 s (and Galactic Emperor at 60 and 120 s) with and without the setting: Angel identical; Momo 0.071 and Pixels 1.17, against 0.071 and 1.37 between two runs without it.
- Used for scenes only; web pages were not measured. An older runtime without `ICoreWebView2_19` keeps its memory.
- **Not the setting:** on Galactic Emperor the music player's cover box and white progress bar fade in after about a minute (seen live by the user, and in renders with and without the setting at 60 and 120 s). Its scripts fail in livewall at start: `thisScene.getLayer("playerbackgroundprogbarexception")` finds no such layer, `thisLayer.getTextureAnimation()` is null for the play icon, and the progress bar's `thisLayer.getParent().getParent()` asks for the parent of a top-level layer (livewall answers null). What Wallpaper Engine does with these, and whether it shows the panel after a minute, is not known yet.

## Crash reports on Linux (2026-12-16, WSL 2, Ubuntu, headless Sway)

- **The handler's own stack (`sigaltstack`) is set per thread.** A test fault on a thread without one (stack overflow) ended the process with no report: the kernel had no stack to run the handler on. With one set in that thread the report was written. So livewall reports a stack overflow on its own main thread (set in `crash_watch`) but not on threads the graphics driver starts; every other fault is reported from any thread, since those threads still have stack left.
- `backtrace()` from inside the handler lists the handler's own calls first; starting after the entry equal to the faulting instruction (from `ucontext`, `REG_RIP`) leaves the real calls. It is called once in `crash_watch` so the unwinder library is loaded before any fault (loading it inside a handler isn't safe).
- In this PIE build, `livewall+<offset>` worked out from `/proc/self/maps` (address − start of the mapping + its file offset) is what `addr2line -e livewall.debug` takes: it named `test_fault` and its line.
- Building with `-g` and keeping `objcopy --only-keep-debug` before `strip` leaves the program at the same size (133,712 bytes with crash reports, from 125,520 without); the debug file is about 350 KB.
- WSL restarting empties its `/tmp`: build test copies somewhere that lasts (the first crash test ran with its program gone and hung on a `cat` with no file).

## Decoding in a locked-down helper on Linux (2026-12-16, WSL 2, Ubuntu, Linux 6.18, Mesa 26.0.8, libmpv 0.41)

- **How others do it.** Firefox decodes in its RDD process under a seccomp filter that lists what is allowed; hardware decoding kept breaking on driver calls and folders it missed (Mozilla bugs 1698778, 1743926, 1743928, 2095773). livewall's helper blocks instead: a short list of calls a decoder never needs (exec, `socket`, `fork`/`vfork`, `clone` without `CLONE_THREAD`, `clone3` answered "not here" so glibc falls back to `clone`, ptrace, `process_vm_*`, namespaces, mounts, bpf, perf, userfaultfd, keys, modules, io_uring) and leaves driver calls alone. Landlock closes the files: read-only system folders, `/dev` with device ioctls, `/proc/self` and three `/proc` files.
- **WSL's kernel has Landlock 7** (`CONFIG_LSM` lists it; `/sys/kernel/security` isn't mounted, so ask the syscall for its version). Its network rules (from 4) and signal scope (from 6) apply too: the helper couldn't signal the engine.
- **libmpv reads an open file with `fd://3`**, seeking and looping included, so the helper never opens a path.
- **libmpv's `dwidth`/`dheight` aren't set yet at `MPV_EVENT_VIDEO_RECONFIG`** (`MPV_ERROR_PROPERTY_UNAVAILABLE`, -10): ask again until they are.
- **WSL's drivers can't share frames between processes.** `eglExportDMABUFImageMESA` returns `EGL_TRUE` with fd -1, both llvmpipe and d3d12, with or without the sandbox. So only the shared-memory path could be tested here; treat fd -1 as "can't".
- **Hardware decoding works inside the sandbox**: libmpv chose `nvdec-copy` (the NVIDIA card through WSL) with no change to the filter.
- **Snapshots of a playing video aren't repeatable unless paused before the seek**: the helper may have no free buffer for the frame a seek ends on, and shows a later one (1 of 24 runs). `-snapshot` now pauses first: 0 of 12.
- **Cost of the shared-memory path**, live engine in headless Sway, d3d12 on the Intel UHD, a 1920×1080 30 fps H.264 video, 20 s, two runs: before (in the engine) 6% of one core, 338–341 MB (PSS); now engine 5% + helper 11%, 87–88 + 294–296 MB. The extra ~10% is reading each frame back from the card and uploading it again; the extra ~45 MB is the helper's own graphics driver and libmpv.
- Matching the old in-process picture: 37–47 dB PSNR on the same frame (the helper draws at the video's size and the engine scales it, where libmpv used to scale it straight to the screen).

## The "starting" cursor on every video change (2026-12-18, GitHub issue #2)

- A user reported the spinning "app starting" cursor next to the mouse each time the video wallpaper changed.
- Cause: Windows shows that cursor whenever a program starts a windowed (GUI-subsystem) process, unless `STARTUPINFO.dwFlags` has `STARTF_FORCEOFFFEEDBACK` (0x80). It stays until the new process first calls `GetMessage`, or up to a few seconds. livewall starts a locked-down helper for every video and picture (`sandbox.c`), the web helper, a copy per screen and background checks, and none of them set the flag.
- Fix: `QUIET_START` (`common.h`) on every process livewall starts by itself, and `spawn_self_quiet()` for the background ones (`-bootstill`, `-update`, grace restore, autostart repair, the crash reporter). What the user asked for (Settings, Add, the update page) still shows the cursor, as Windows programs normally do. CPython made the same change for its worker processes (python/cpython#118293, 3.13).
- Not reproduced on screen here: sampling `GetCursorInfo` while starting a 4 s window-less test exe never saw `IDC_APPSTARTING`, with or without the flag, because the mouse was over another app's window (text and hand cursors) at the time.
- Linux: `fork`/`exec` has no such cursor (desktops only show one for launches through a `.desktop` file with `StartupNotify`), so nothing to match.

## Fading between wallpapers (2026-12-18, GitHub issue #2)

- **A new video takes 0.3–0.45 s to show its first frame** after the change (test copy on this PC, 1280×720 H.264, both cards' default choice): the helper has to start and decode. Shaders draw within a frame. The fade starts on the first new frame, so before it the old wallpaper's last frame stays still on screen.
- **The back buffer can't be read after present** (`FLIP_DISCARD`), and on Linux the swapped surface is undefined too, so the old frame is drawn once more at the change and kept (Windows: `CopyResource` into a texture; Linux: drawn straight into a texture through a framebuffer object).
- **Mesa's surfaces under Sway in WSL are 10 bits per colour** (`GL_IMPLEMENTATION_COLOR_READ_TYPE` = `GL_UNSIGNED_INT_2_10_10_10_REV`), and `glCopyTexImage2D` from them into an 8-bit texture fails with `GL_INVALID_OPERATION`. Drawing into the texture works with any surface format.
- **A frame can come very late at a change** (here up to 470 ms, mostly test code saving PNGs, but a busy PC does the same). Timing the fade by the clock alone turned such a fade into a cut (100% → 1% in one step), so one frame moves it on by 0.1 s at most.

## Mouse and music for web pages (2026-12-19, this PC, WebView2 in windowed hosting under Progman)

- **What the others do.** Wallpaper Engine (CEF, docs.wallpaperengine.io "environment" and "audio visualizer"): moves wherever the cursor is; left presses and releases only on the empty desktop or an icon; no right button, wheel, keyboard or touch; nothing while paused. Its `wallpaperRegisterAudioListener` gets 128 values about 30 times a second, 0–63 left and 64–127 right, bass to treble, not capped at 1. Lively (GPL, read for ideas only): raw input with `RIDEV_INPUTSINK`, then `PostMessage` of `WM_MOUSEMOVE`/`WM_LBUTTONDOWN`/`WM_LBUTTONUP` to WebView2's `Chrome_WidgetWin_1`, clicks only while the desktop is in front; its bug #3322 (a press without its release leaves WebView2 holding the capture) and PR #3311 (a posted `WM_MOUSEWHEEL` is dropped, and a DevTools call with a reply handler never completes there). Lively's audio (`livelyAudioListener`) is 128 mono values.
- **Posted mouse messages steal the desktop's drag.** Posting `WM_LBUTTONDOWN` to `Chrome_WidgetWin_1` reached the page, but WebView2 took the mouse capture, and box-select and icon dragging on the desktop stopped working.
- **Visual hosting doesn't fit behind the icons.** With a composition controller, WebView2 makes a top-level input window over its area (`Chrome_WidgetWin_1` with a `Chrome_RenderWidgetHostHWND`), so a "what's under the cursor" test finds that window and not the desktop; the page also didn't draw under Progman.
- **`Input.dispatchMouseEvent` works.** Sent with `CallDevToolsProtocolMethod` and no handler, a test page counted move 23, down 1, up 1, click 1, the same as pointer events, all `isTrusted`. With the page running, the desktop kept its capture (`SysListView32`) while held and dragged, none after release, and a release outside the page's area still reached it (x −500). WebGL Fluid (1748506393) made splats along the mouse path and ASCII Lightning Crystal (3802595109) followed a drag. Coordinates are CSS pixels: screen pixels × 96 / the window's DPI.
- **Music for pages.** The callback got 43 calls of 128 values (max 0.21) with sound playing, through `audiocap.c`'s loopback capture, which already gives Wallpaper Engine's layout.
- **A Wallpaper Engine `file` setting is a bare path**, and pages put `file:///` in front (WebGL Fluid: `url("file:///${value}")`). A page on `https://` may not load `file:///`. livewall gives the page `https://file.livewall/<setting>/file.<ext>` and a script drops the `file:///` in front of it. In Chromium, `element.style.backgroundImage` and the other CSS properties are not setters on any prototype (it looks them up by name: the prototype chain from `CSSStyleDeclaration` has no `backgroundImage`), so they can't be wrapped; the script watches the `style` attribute instead (a `MutationObserver`, which runs before the next frame). `src` on pictures, videos and scripts, `setAttribute`, `setProperty`, `cssText`, `fetch` and `XMLHttpRequest` are wrapped. Checked offline and online: the canvas's background became `url("https://file.livewall/background_image/file.png")` and the 64×48 test picture loaded.
- **Online and offline pages keep separate profiles** (`%LOCALAPPDATA%\livewall\web` and `web-online`), so a test reading `localStorage` must look in the one that matches.

## Text layers with effects (2026-12-20, Minimalistic Eyes 3663841730, Wallpaper Engine 2.8.42)

- **The problem:** the clock ("VHS Time and Date", a text layer with the Workshop effect edge_glow, "Background alpha" 1) showed a white box in livewall. The player drew the letters into the effect picture by copying them, so texels without a letter kept the text's white with alpha 0, and the effect's "Background alpha" 1 made them opaque.
- **WE's font materials** (`assets/materials/fonts/basefont*.json`, all ten) draw with `"blending": "translucent"`. Drawing the letters translucent over a clear picture alone turned the box black: right on the scene's black background, but it darkened the letter edges of Bunk (2134765860, perspective effect on white text; 1.371 → 1.412 against WE).
- **Captures of edited copies** (`tools/scenetest/variant.js`; the full-screen picture and the audio bars hidden, so the clock sits on the scene's grey 0.7 clear colour):
  - Grey, effect as published: WE shows no box. livewall (translucent only) a black one: 2.133 against WE.
  - Edge colour red, opacity 1: WE draws red edges, 114 pixels of them outside the letters, so the effect's alpha is used; the rest of the box stays clear.
  - Background alpha 0.5, background tint blue: WE's box is (89, 89, 178) over grey 178, so the effect's input under the letters was grey (0.7 × blue at half alpha).
  - The same over the scene's black picture, background brightness 3: WE's box is black (0, 0, 0). So the input is **what is on the screen under the layer**, not the clear colour.
- **Rule (from the captures; the program was not read for this):** a text layer without an opaque background starts its effect picture from the screen under it (colour, alpha 0), and the letters go on translucent. Effects that leave alpha alone show only the letters; one that sets the background's alpha shows the background, which looks unchanged. With `opaquebackground` the picture is cleared to the background colour, as before.
- **livewall now does that** (player.js `behindMat`: the screen copy `frameCopy`, mapped by the effect-to-screen matrix). Against the same WE captures: grey copy 2.133 → 0.037, red edges 2.145 → 0.120, blue background 0.446 → 0.108, black 0.907 → 0.904. Workshop scenes whose text has effects, old player → new: Bunk 1.371 → 1.340, 2902406982 3.740 → 3.737, Black Hole 2981249186 1.581 → 1.540, Happy 10k Chips 3491889918 4.994 → 4.966, Lucy 3521337568 1.085 → 1.003; Shin Godzilla 3094637759 4.068 → 4.073 (its two WE runs differ by 2.2: it follows music). Five more scenes changed by under 0.03 with the first version (2734266359, 2938612768, 3151551777, 3358993827, 3554354268) and were left out of the WE test, as no capture can tell so small a change apart. The other Workshop scenes on this PC rendered identically.
- **The other way to put the text on, checked and dropped (2026-12-20):** drawn translucent over the screen and then put on the screen translucent again, a letter's edge counts its coverage twice (a²). Putting the effect picture on premultiplied instead (ONE, ONE_MINUS_SRC_ALPHA) was scored against the same WE captures and was worse everywhere: grey copy 0.037 → 0.064, blue background 0.108 → 0.458, Bunk 1.340 → 4.501, Lucy 1.003 → 2.364, Happy 10k Chips 4.966 → 9.033. So Wallpaper Engine's text edges come out the same way, and the player keeps translucent twice.

## Files picked for a web page's settings (2026-12-20, WebView2 159)

- A video element asks for a picked file in parts, with a `Range: bytes=<from>-` header, through WebResourceRequested like any request. Answering 206 with `Content-Range` and at most 4 MB per answer played a 30 s, 11 MB MP4 and let it jump to 25 s; nothing larger than the part is read. Pictures (64 MB at most) go whole.
- The address has to change when the user picks another file: the page script tells the page only what changed (the same address is no change), and the browser may keep the old file. livewall names it by a hash of the path and sends `Cache-Control: no-store`.

## Wallpapers reposted outside the Workshop (2026-12-20, VSThemes)

- Sites that repost Workshop wallpapers (vsthemes.org) pack the wallpaper's folder in a .rar, with their own PDFs and a link beside it. Windows' own `tar.exe` (libarchive) lists and unpacks these .rar files, member names and `*/project.json` patterns included, the same as a .zip.
- A Wallpaper Engine page can have hundreds of settings: Customizable Module Visualizer has 336 in a project.json of 317 KB (200 KB without spaces). It ships with every part switched off, so it is black until the user turns parts on, in Wallpaper Engine too.
- A visualizer page draws nothing in silence (bars of height 0), so a black snapshot of one says nothing: test it with a made-up signal handed to `wallpaperRegisterAudioListener`'s callback. `-snapshot` of a web page gives the page's preview picture, not the page; `-scenetest` renders the page.

## An open menu stops the frames (2026-12-22)

- `TrackPopupMenu` runs its own message loop until the menu closes. It delivers messages and `WM_TIMER`, but the engine's frames come from a waitable timer in the main loop, so none were drawn: 30 → 0 fps for as long as the tray menu was open. With the menu on a thread of its own (and a hidden owner window made on that thread) it stays at 29-30.
- A posted `WM_TRAY` with `WM_RBUTTONUP` does open the tray menu in a test copy, and `WM_KEYDOWN` posted to its `#32768` window (arrows, Enter, Esc) works it, so the menu can be tested from a script. Clicking elsewhere to close it can't: that needs the foreground, which a script doesn't have.

## Screen readers ask from another thread (2026-12-22)

- A UI Automation provider that only says `ProviderOptions_ServerSideProvider` is asked on threads of UI Automation's own. `GetFocus()` there is NULL, so `HasKeyboardFocus` was false for every control in Settings, although the focus announcements arrived. With `ProviderOptions_UseComThreading` as well, a window on an STA thread is asked on that thread, and the answer is right.
- The check of 2026-12-06 read names, roles and events but not `HasKeyboardFocus`, so it missed this. Read it too when testing a drawn control.

## Web pages on Linux: a trial with WebKitGTK (2026-12-22, WSL 2, Ubuntu 26.04, WebKitGTK 2.52.6)

A throwaway program (GTK 3, `webkit2gtk-4.1`, `gtk-layer-shell`), not livewall code. Asked: does a page show behind the windows, does it get the mouse, does the scene player run?

- **Behind the windows:** yes on Wayland (headless Sway, layer-shell background layer) and X11 (Xvfb, a window with the desktop type hint).
- **Mouse:** yes on both, with no synthetic events: the page got every move and the click. Headless Sway has no pointer of its own, so the test needs a virtual one (`zwlr_virtual_pointer_v1`). Not tried: an X11 desktop that draws icons in a window over ours.
- **The scene player runs unchanged**: WebGL 2, the FreeType wasm, the files through three URI schemes of our own (`webkit_web_context_register_uri_scheme`, marked secure and CORS-enabled). No shader, script or frame errors in five Workshop scenes. The same moment (`at=5&clock=…&seed=1`, 1280x720) against `livewall.exe -scenetest`: Bunk 43.0 dB / SSIM 0.993, 4K SCI-FI Black Hole 43.1 / 0.999, TRiGGERPHiSH 37.9 / 0.989, Shin Godzilla 27.5 / 0.989 (its clock text was 5:30 off: WSL runs in UTC, set `TZ`). Edgerunner-Lucy was only looked at playing, not scored.
- **WSL's graphics driver can lock itself.** On Mesa's D3D12 driver the page process sometimes stops for good (Lucy: every time, alone, on both cards): the main thread waits on a mutex inside `libgallium` while no other thread holds one. The software driver never did it (7 runs). D3D12 is the driver only WSL uses, so test heavy scenes on `llvmpipe` (about 1-2 frames a second for the heaviest) or a real Linux PC. A page that stops answering must still be noticed and restarted.
- WebKit hides the graphics card's name from pages (`Apple GPU` always); look for `libd3d12core` in `/proc/<pid>/maps` to see what draws.
- **WSL plays sound through the PC's speakers.** Scenes with music are heard by the user: set `PULSE_SERVER=unix:/nonexistent` in tests and mute the view.
- Settled the same day (next section): the internet is off, the frame cap and music work. Still open: WebKit's sandbox with a real graphics card, speed and memory on a real PC.

## Building web pages into the Linux version (2026-12-22, WSL 2, Ubuntu 26.04, WebKitGTK 2.52.6)

- **Videos don't play from our own addresses.** WebKitGTK's player (GStreamer) opens `http` and `blob` only: `<video src>` from a registered scheme ends with error 4 even with every decoder installed. The same file as a blob plays. A blob holds the whole file in memory.
- **`webkit_web_view_get_snapshot` leaves WebGL black.** A `GtkOffscreenWindow`'s own surface has it.
- **WebKit has no pause.** `SIGSTOP` to the `WebKitWebProcess` works: no processor time (126 ticks in 2 s before), the last picture stays, and it goes on after `SIGCONT`. In the sandbox it is not our direct child (bwrap is between), so it is found through `/proc`. Its name there is cut to 15 letters.
- **Wayland, covered:** a `wl_surface.frame` request with a commit on our own window is not answered behind a fullscreen window, and is answered at once when the window can be seen again.
- **X11, faking a window manager in a test:** `_NET_ACTIVE_WINDOW` must have the type WINDOW; `xprop -f … 32x` writes a CARDINAL, which livewall rightly ignores.
- **Running `wsl -- bash -c "…"` expands `$name` twice**, once outside: a loop's variable arrived empty and the test seemed to pass. Put tests in a script file.

## A GTK 3 window on Linux (2026-12-22, WSL 2, Ubuntu 26.04, GTK 3.24.52)

- GTK 3 themes have no colour named `theme_link_color`; an unknown name draws text nearly white, with no warning. `theme_selected_bg_color` mixed with `theme_fg_color` reads well in light and dark.
- A `box-shadow` outside a flow box child isn't cleared when the style goes: a line stays behind. An `inset` one is.
- `gtk_widget_show_all()` on a widget marked `no_show_all` does nothing, for its children too: show the children one by one.
- An ellipsized label still asks for its whole text as its natural width, which widens every tile of a homogeneous flow box; `max-width-chars` stops that.
- `Atk-CRITICAL … ATK_IS_STATE_SET` and `g_object_unref` warnings while a screen reader is connected come from `libatk-bridge` answering for a widget that has just closed (backtrace), not from the program.
- Newer gdk-pixbuf loads pictures in small sandboxed helper processes (`glycin`), which stay while the window is open.
- Testing: each `dbus-run-session` needs its own `XDG_RUNTIME_DIR` *before* it starts, or parallel runs share one accessibility socket and break each other. `_NET_CLIENT_LIST` must have the type WINDOW, like `_NET_ACTIVE_WINDOW`.

## Tray icons on Linux (2026-12-22)

- A panel shows an icon that registers with `org.kde.StatusNotifierWatcher`. The specification says little about versions, and panels differ: some ask for all properties at once (`GetAll`), some one by one (`Get`), so both must work. The menu is a second interface, `com.canonical.dbusmenu`; a panel that can't show it calls `ContextMenu` instead.
- In a dbusmenu label `_` marks a key: double it. D-Bus text must be valid UTF-8, and Linux file names needn't be.
- `dbus_bus_get` may start a bus of its own when there is none: check `DBUS_SESSION_BUS_ADDRESS` and `$XDG_RUNTIME_DIR/bus` first. libdbus also ends the program when the bus goes away, unless `dbus_connection_set_exit_on_disconnect(FALSE)`.
- Testing Wayland with a real mouse and keyboard: Sway with `WLR_BACKENDS=x11 WLR_RENDERER=pixman` inside Xvfb, driven by `xdotool`. End each Sway before the next run in the same folder: an old one that ends later deletes the new one's `wayland-1` socket, and programs then say "cannot open display". Escape doesn't close Waybar's menu; a click elsewhere does.

## What is playing, on Linux (2026-12-22)

- **Wallpaper Engine's song calls for web pages** (its documentation, read 2026-12-25): five `wallpaperRegisterMedia…Listener` calls (Status, Playback, Properties, Thumbnail, Timeline), each keeping one callback; colours as `#rrggbb`; without a cover the picture is `data:image/png;base64,` with nothing after the comma and every colour `#000000`; times in whole seconds. `page_js.h` (`PAGE_JS_SONG`) works the cover's colours out as the scene player does (300 of 300 random pictures the same).
- **Evenly spaced lines must not slide by much of their gap in one frame** (2026-12-25, Ridgeline; the user: "not smooth, hurts a little in eyes" at 15 and 30 fps). Its lines slid one gap every 75 ms: 45% of a gap a frame at 30 fps, 89% at 15, which the eye reads as a flicker or as moving backwards. Now the lines stand still and only their heights travel, eased up over 0.16 s and down over 0.5 s: 0% slide; with a hard test beat the height moves half as much a frame or less as before. Check anything that repeats (lines, stripes, grids) at 15 fps.
- **How calm our wallpapers are at 15 fps** (2026-12-25): two exactly neighbouring frames compared; change as a share of the change between unrelated frames. Built-in: Aurora, Dunes, Night Sky, Halo 0-1%, Wave 9%, Glow Grid 13%, Ripples 38% but with no strong change in any pixel. Gallery: 2 and 4%. The old Ridgeline 88% with 11% of all pixels jumping strongly. Lakeside's rain fell 2.5 times its own length a frame (now about once) and its snow 88% (now 50%, on half a percent of the pixels). Thin lines score high after moving one or two pixels, so for them measure the distance instead.
- Heights that follow music: a slow swell with a little of each beat on top. Ridgeline's near lines moved up to 97 px a frame (95th percentile, 15 fps, a hard made-up drum) in the first version.
- **Making our three web pages cheaper** (2026-12-25, RTX A3000 + Intel UHD, 1920×1080, 30 fps, WebView2):
  - *Live graphics numbers can't compare two versions of a page*: `GPU Engine\Running Time` for the same page read 94 and then 178 ms a second, because the card changes its speed. Timed instead: 400 drawings one after another, each waited for by reading one point back. Old against new, two rounds: Ridgeline 2.3 → 1.7 and 4.0 → 2.9 ms, Columns 1.4 → 1.1 and 1.3 → 1.0 ms, Lakeside 1.7 → 1.4 and 2.5 → 2.5 ms.
  - *What was wasted*: Columns worked out each column's height at all 54 corners (now once a column, with transform feedback) and drew far to near; Ridgeline filled from every line to the bottom of the screen; Lakeside drew the sky and four hills every frame and copied the whole picture for the water (now only when the mouse or a lantern moved something). Pictures at the same moment: Columns identical, Ridgeline within one step, Lakeside mean difference 0.03 to 0.17 of 255.
  - *New gradients every frame fill the memory*: Ridgeline made 33 a frame. Private working set after 110 s: 264 MB → 173 with the browser's low memory setting → 47 with that and the gradients kept.
  - *`MemoryUsageTargetLevel(LOW)` suits web pages too*: Lakeside 95 → 49 MB after 110 s, processor time the same (90 and 79 ms a second). Columns 43 MB with it (not measured without). After a 5 s pause the scene Pixels came to 190 MB with the old build (which went back to NORMAL) and 192 with the new one: no difference there.
  - *`--force_low_power_gpu` moves WebView2 to the integrated card, but isn't used*: nothing ran on the NVIDIA card any more, but 2D canvas pages suffered on the Intel UHD (Ridgeline 465 ms of processor time a second and 0.7 to 3.9 GB of memory, Lakeside 218 ms and up to 2.7 GB in its first minute). WebGL: Columns about the same, scene Pixels fine, Momo 759 and Angel 977 ms of 3D a second, so Angel keeps the chip fully busy.
- **A canvas that draws from itself is slow** (2026-12-25, Lakeside's water, 113 strips a frame at 1920×1080): 1.55 s of processor time in about 4 s; copied to a second canvas once a frame first (and the soft lights drawn from a ready picture), 0.64 s.
- In this WSL a web page's process stops at once with `GALLIUM_DRIVER=d3d12` in headless Sway (2026-12-25, a plain page too: "failed to create display"); with `LIBGL_ALWAYS_SOFTWARE=1` it works.
- MPRIS players announce every change (`PropertiesChanged`) except the position: `Position` must be asked for, and a jump arrives as the `Seeked` signal. A player's signals come from its unique bus name (`:1.42`), so keep the owner of each `org.mpris.MediaPlayer2.*` name.
- `playerctld` is a player that repeats the others: skip it. Some players send `xesam:artist` as plain text where the standard says a list.
- Shader compilers write errors their own way: `0:12(5): error: …` (Mesa, seen here), `0(12) : error C1008: …` (NVIDIA) and `ERROR: 0:12: …` (others), the last two from their documentation, not seen. Handing over the source as one text keeps the line numbers simple.
- `SIGURG` is ignored by default, so sending it to an older engine does no harm; `SIGUSR1` or a real-time signal would end it.
- **WebKitGTK announces a page that plays sound as an MPRIS player**, muted or not, some seconds after the sound starts (`org.mpris.MediaPlayer2.org.webkit.app-….Sandboxed.instance-…`, the page's title as the song). Switching its `MediaSessionEnabled` feature off doesn't stop it. Setting `DBUS_SESSION_BUS_ADDRESS=disabled:` before WebKit starts does; our own connection then needs the address saved first.

## The previous cover in scenes (2026-12-22)

- Read from wallpaper64.exe (0x1401A3D6B): at each change of the cover the program gives `$mediaThumbnail` a new name, and `$mediaPreviousThumbnail` the name it had before, if there was one. Before the first change the slot keeps the picture in the scene's own file.
- Scenes put the previous cover on top with a `multiply` value that an animation takes from 1 to 0 in a second; `mediaThumbnailChanged` starts it with `thisObject.getAnimation()` (no name: the animation of the value the script is on).

## The first real Linux PC (2026-12-22, Kubuntu 26.04.1, Plasma 6.6 on Wayland, Intel UHD)

- **KWin answers `wl_surface.frame` for covered windows too.** Its `Item::collectItems` takes every visible item on the screen and doesn't look at what covers it (read in KWin 6.6's source). Behind a full-screen Konsole livewall still drew 22 frames a second. Sway sends no answer there, so "pausing needs no code on Wayland" is true for wlroots desktops only.
- **What KWin lets others ask:** `org_kde_plasma_window_management` (every window's state) goes only to programs whose desktop file asks for it in `X-KDE-Wayland-Interfaces`. A KWin script can be loaded over D-Bus (`org.kde.KWin`, `/Scripting`, `loadScript`) and can call back with `callDBus`; `kwin.c` does this (2026-12-23).
- **A frame timer must not start over after the compositor's answer.** Ours was set to 1/fps from when the answer came, so each frame took 1/fps plus the wait: 24 a second for 30, 53 for 60. The wait was also left out of the animation's clock, so it ran slow (95 % in headless Sway). Now the next frame's time is kept and only a gap over 0.5 s counts as having been held. X11 has no such wait and was right.
- **A live Linux sets the PC's clock to UTC.** Back in Windows the clock was 5½ hours behind (India), and `make` then skipped changed files because the old objects looked newer.
- **Scripts in KWin 6.6 (2026-12-23).** `loadScript` answers with the number of loaded scripts, which can equal the number of one that is still there after another was unloaded, so `/Scripting/Script<n>` may be someone else's: use `start`, which runs every script not yet running. `unloadScript` takes effect only after KWin's next round of events; `loadScript` answers -1 until then.
- **Testing on KDE without KDE:** `kwin_wayland --virtual --output-count 2 --no-lockscreen --socket <name>` on a private bus (`dbus-launch`) runs in WSL and shows the same faults as the real desktop. `kwin-wayland` alone is 38 MB; there is no panel or desktop window.

## Broken text ends a GTK program (2026-12-23, GTK 3.24.52)

- Text that isn't whole UTF-8 only gives a warning in Pango, but the same text sent to screen readers goes through libdbus, which aborts the program (`dbus_message_iter_append_basic`). It takes only a label cut to a buffer's size inside a Chinese character. Seen with accessibility on, which is usual on a real desktop; a test with `NO_AT_BRIDGE=1` doesn't show it.

## Holding a video to the frame limit (2026-12-23, generated 720p videos, this PC; WSL for Linux)

- "Draw when 3/4 of a frame has passed since the last one" is too loose: a waiting frame is drawn the moment that time is over, so the limit is really 4/3 of what was asked. Limit 15: 19–20 a second; limit 30 with a 60 fps video: 38–39.
- A schedule that moves on by exactly one frame each time holds it, but not if a late frame restarts it: the next frames, on time, then count as early and are dropped (a 30 fps video at limit 30 fell to 23–28).
- What works: the schedule moves on by one frame, a frame may come a quarter of a frame early, and the schedule may lag by at most one frame. Windows: 30→15: 14–15, 30→30: 29–30, 60→30: 29–30, 60→60: 56–60 (before: 52–56). Linux: 15, 30, 30, 59.

## Android live wallpapers (2026-12-23, Android 16 virtual phone)

- **Aurora and Ripples have no fine detail:** drawn at a quarter of the size each way (270×600 for 1080×2400) and stretched, they differ from full size by at most 2 of 255, at three moments each. The display hardware does the stretching (`ANativeWindow_setBuffersGeometry`). At half size Dunes was off by up to 40 of 255, Night Sky 42 and Glow Grid 151, so these stay at full size (`soft` in `g_builtins`). Wave has sharp edges, so full size too.
- Compiled size of the built-in shaders on Windows, a rough guide to their cost (`fxc`, instruction slots): Ripples 43, Glow Grid 49, Wave 66, Aurora 81, Dunes 122, Night Sky 167.
- **Time the next frame from the refresh the last one was for, not from now.** With `Surface.setFrameRate(30)` Android answers an app only at every second refresh of 60, so being a little late once skipped a whole one: 50.8 ms a frame instead of 33.3.
- Virtual phones are busy for minutes after starting or installing (Google's own services). Frame times measured then are wrong: 39 ms against 33 ms once the load was below 60 % of one core.
- The window in a process of its own (`android:process`) keeps what it loads out of the wallpaper's: 52 MB with both in one after opening the app, 33 to 40 MB apart.
- Reading config.ini directly instead of asking the drawing thread did not make the app open measurably faster (four starts, twice each way); kept because the window no longer depends on the graphics.
- `am force-stop` makes Android drop a live wallpaper and go back to its own picture. To test a restart of the wallpaper, kill the process instead.
- `AnimatedImageDrawable` drawn by hand names no time for the next frame about once a round, and a GIF then stands still after its first round. Asking again at once keeps it going.
- **After the phone starts, Android runs the wallpaper before the storage is there:** opening the user's file fails (`Volume external_primary not found`) and works one or a few seconds later. Trying once left Aurora in place of the user's video after every restart; now it is tried again after 1, 2, 4... seconds.
- Rows made from one layout share their control ids, so Android gave a slider a switch's saved state when it rebuilt the screen (dark mode, turning): a crash. `android:saveEnabled="false"`, as config.ini holds the values.
- **Replacing a file takes back an app's lasting access to it** (`takePersistableUriPermission`): five kept, one file overwritten, four left. Its address stays the same, so opening it fails with no other sign.
- Java wants an ECDSA signature packed as ASN.1; the gallery's is the two bare numbers. `Gallery.der` packs it. Android's `SHA256withECDSA` then accepts the same `signed.txt` as Windows and Linux.
- **The virtual phone's own faults, not livewall's:** with the PC's graphics and the emulator's own video decoder, the emulator itself crashed (exit code 139) within two rounds of quick switching between videos and other wallpapers. With Android's software decoder it lasted 66 switches, with `-gpu swiftshader_indirect` 84. It also locked up completely twice (no processor use, its control port closed). An app installed shortly before such an end is gone at the next start: turn the phone off with `reboot -p` to keep it.

## Pictures and videos on Linux were not quite sharp (2026-12-23)

- `precision mediump float` for the coordinates of a whole picture is too coarse in Mesa's d3d12 driver too, not only on phones. Against an exactly calculated picture (1600×1200 shown at 1280×720) the old build was up to 130 of 255 off, with 36,890 pixels off by more than 3; with `highp` the worst is 1. The five animated wallpapers did not change by a single bit.

## Changing the wallpaper does not leak memory (2026-12-23)

- A test copy at 1920×1080 with a limit of 30 went through ten wallpapers (six built-in ones, a shader file, two videos and a GIF), one every 1.1 s, 500 changes, twice. Private memory of the engine: 148.4 MB on average over the first hundred changes and 148.6 MB over the last in one run; 149.4 and 153.7 in the other, where it moved between 144 and 158 MB from start to end. Handles 405 to 422, threads 10 to 17, GDI and USER objects steady.
- **Not explained:** right after a change the status sometimes says "running" with 0 frames a second: 10 of 500 in the first run (8 within half a minute), 2 of 500 in the second, 0 of 90 in a third. The two of the second run came just after Windows Update had installed something. The first run did not record the reason.
- A run where the covered desktop pauses the wallpaper proves nothing about memory: ask `livewall.status` for state 1 and a frame rate at every step.

## Testing with TalkBack on a virtual phone (2026-12-23)

- `adb shell input` goes past TalkBack: its swipes and taps reach the app as if TalkBack were off. The emulator's `event mouse` did nothing and `sendevent` is refused. `adb shell uinput -` works: it makes a touchscreen from lines of JSON (register, delay, inject), and its touches go through TalkBack like a finger's.
- What it says is in the log once its own Developer settings have "Log output level" on VERBOSE: lines with `Speaking fragment text=`.
- Double-tap and hold needs a long second press (2.5 s worked, 0.9 s counted as a double-tap).
- A `Spinner` with a `contentDescription` no longer says its value, so the value has to be part of the description. A `SeekBar` says how far along it is, not the app's number; `setStateDescription` (Android 11 and later) replaces that.

## How swaylock-plugin starts its background (2026-12-24, read in its source, MIT)

- It gives the program one connection through `WAYLAND_SOCKET` and removes `WAYLAND_DISPLAY` and `DISPLAY`. A program that looks for `WAYLAND_DISPLAY` first finds nothing, and programs started by the background have no connection at all.
- `--command` runs one program for every screen; `--command-each` runs one per screen, which sees only that screen and finds its name in `SWAYLOCK_PLUGIN_OUTPUT_NAME`.
- To test without it: connect to the compositor's socket, make it inheritable, and start the program with only `WAYLAND_SOCKET` set.

## Switching graphics cards while running (2026-12-24, Intel UHD and RTX A3000)

- With Aurora the engine's own private memory is about 105 MB on the RTX and 44 MB on the Intel chip, and it has 16 threads against 7: the difference is the card's driver. The same with a video: about 90 MB against 43 MB.

## Blur from drawing smaller than the screen (2026-12-24)

- Auto used to draw at half size above 2560×1600 = 4,096,000 pixels in total. Windows has one window over all monitors, so two 1080p monitors side by side (4,147,200) were already over it, not only 4K.
- Half size stretched to 4K, against full size (Linux build, 4 s, largest difference in any colour, of 255): Aurora 2, Ripples 2, Dunes 43, Night Sky 46, Wave 63, Halo 74, Glow Grid 153. Up close, edges, stars and dots are visibly soft.
- Cost of one frame, with copying it back (`-check` in a test build, two runs, µs, 1920×1080 then 3840×2160): Aurora 546–968, 1706–1833; Dunes 484–488, 1759–1774; Night Sky 629–684, 2190–2234; Wave 523–747, 1642–1744; Halo 434–456, 1643–1728; Ripples 430–448, 1537–1546; Glow Grid 437–449, 1620–1825. So at most 7% of the card at 4K and 30 fps, far under the speed guard's 50%.
- Halo's ring was a bell curve several pixels wide, which reads as blur. A line with a flat top and an edge blended over one pixel reads as sharp at the same thickness.
- Trap: ffmpeg's `signalstats` converts RGB to video levels, where black is 16, so a `YMAX` of 17 after a difference means 1. Count the raw bytes instead.

## The desktop clock (2026-12-24)

- **Layered windows with `UpdateLayeredWindow` don't show as children of Progman** (Windows 11 25H2, build 26300 and its `WS_EX_NOREDIRECTIONBITMAP` desktop). Every call succeeds, the window is visible, in the right order, and `PrintWindow` even returns its picture, but nothing is on the screen. A plain child window doesn't show either. What does show: a layered child with `SetLayeredWindowAttributes` (no see-through parts), and **DirectComposition** on a child made with `WS_EX_NOREDIRECTIONBITMAP`. The clock uses the last (`overlay.cpp`).
- **Check anything on the desktop on the real screen**, with the windows out of the way (`Shell.Application.ToggleDesktop`, then `CopyFromScreen`). `PrintWindow` of the window itself proves nothing, and of Progman it returns an old frame while the desktop is covered. The first clock was released to the user's PC broken because of this.
- A software (WARP) drawing device costs 1.2 MB of private memory and 33 ms; one on the graphics card 49 MB and 214 ms (Intel UHD). `dcomp.dll` is loaded already, by DXGI.
- livewall's wallpaper window moves itself back above any window it doesn't know every half second: a trial window needs the class `livewall_clock`.
- Drawing one picture on Windows: 1.3–3.8 ms at 1920×1080, 5–11 ms at 3840×2160, once a minute (Hands: once a second). Private memory 104.1 MB without it, 104.7–105.4 with it, in a test engine.
- The font's cap height in `OUTLINETEXTMETRIC` was wrong for Segoe UI Variable; measuring the digit 0 with `GetGlyphOutline` is right.
- White text on a white wallpaper needs a narrow dark edge besides the soft shadow.
- Linux: the copy of livewall that draws the text takes 0.01 s and 16 MB, once a minute (WSL). Hands took 70 ms of processor time in 6 s on a 3840×2160 screen, also in WSL.
- **Sway says every screen is at 0,0 in `wl_output.geometry`, and lists the newest screen first.** The real places come from `zxdg_output_v1.logical_position`.
- Wayland listeners keep the pointer they were given. When a struct moves in an array, every object needs `set_user_data` with the new address.
- Headless Sway has no mouse (`swaymsg seat - cursor` does nothing for a window); screenshots need `WLR_RENDERER=pixman`. `swaymsg output HEADLESS-2 unplug` takes a screen away.

## Locked-down helpers and 3D models (2026-12-24)

- **Copies that call `CreateAppContainerProfile` in the same moment can leave the container unregistered**, and `CreateProcess` then says ERROR_FILE_NOT_FOUND for more than 100 ms though the program is there. Four copies at once: 6 of 160 and 12 of 180 starts failed. A mutex around only the start and the permission change did not cure it (3 of 240); with the registration inside too, 0 of 280.
- Reading a made-up `.glb`: 200,000 triangles with three 2048-pixel pictures 0.2 to 0.9 s, small ones 16 to 80 ms.
- glTF bump pictures: the sign comes from the picture's own directions on the surface only. Multiplying in the screen's direction too turned bumps into dents.
- **A driver frees released drawing memory only after more finished batches.** A picture drawn once never sends any, so Intel kept 351 MB of graphics memory (364 MB private) for a still model. Measured: `Flush` alone or `IDXGIDevice3::Trim` alone changes nothing; waiting for four finished batches gives the graphics memory back (30 MB, private 291); both together 29 and 42 MB. On the RTX it mattered only while changing models (up to 384 MB, now 130).
- **On Intel (UHD Graphics, driver 32.0.101.7085) about 1 event handle stays behind per change of a shader wallpaper, 4 per change of model**, none on the RTX. livewall releases everything: the device's reference count at the same point of 20 changes stays at 22, while the handles go from 297 to 369. The rise happens inside Direct3D calls, while making the shaders and states and while drawing. A small program that only makes, draws with and releases shaders does not show it (a one-time rise of about 70, then none), so the exact call is not known.
- **Models with one animation per object are common** (2026-12-27; Khronos' InterpolationTest has nine): playing only the first leaves the rest standing. A file with a walk and a run looks the same, but both move the same parts; that tells them apart.
- **Bending is not turning:** light directions have to go through the bone's cofactor matrix, with the sign turned for a mirrored bone, or stretched and mirrored parts are lit wrong.
- **A switch that makes another row appear belongs above that row**, or it moves away from under the mouse (*Turn slowly* and Speed).
- **What a moving model costs (2026-12-27, 1920×1080, 200,000 triangles with shared corners, 21 bones, 60 fps wanted):** RTX A3000 1.9 ms; Intel UHD 20 to 27 ms, at half resolution 8. The test program of 2026-12-24 (STAGE.md) measured 7.7 ms on the Intel chip at 30 fps; why the real one takes longer is not known. A tiny model (under 200 triangles) took 9 to 12 ms on the Intel chip, 3 at half resolution, so much of the cost is in the pixels and not in the model. The same model with every corner written out for each triangle: 22 to 66 ms.
- **Where a moving model's time went on the Intel UHD (2026-12-27, 1920×1080, parts swapped out one at a time, about 31 ms in all):** the contact shadow on the floor 14 ms (64 looks for every point of the floor near the model), the model's surface 9, its triangles 7; the lamp's shadow on the floor, the room and MSAA 4x hardly measurable. A wide blur belongs in a small picture (128, then 256 pixels a side) that the floor reads from: the whole frame about 15 ms, the same to the eye. Mind the sampler's border: outside the picture it gives 1, so the picture has to hold 1 for "no shadow", or its rim shows as a thin line. The averages (PSNR 52 dB) didn't tell; looking did.
- **The Intel chip's times swing** by half from second to second, as its clock follows the load: compare several seconds, and the old build again at the end.
- **Testing without Windows:** livewall built with clang-cl runs under Wine once the app container (Wine has none) is swapped for a plain start and a window of class `Progman` with a `WorkerW` child stands in for the desktop. It says nothing about the sandbox or about speed.

## Workshop wallpapers by number, without Steam (2026-12-25)

- **Details are public.** `ISteamRemoteStorage/GetPublishedFileDetails` answers for a Workshop number with no key and no sign-in: name, preview picture, size, tags. For the one Wallpaper Engine item asked, `file_url` was empty, so it gave no download link.
- **The files are not.** SteamCMD signed in anonymously was refused all four items asked for (2541606883, 2515150033, 1851524277, 3491889918). Its log says "Failed to initialize depot 431960 ... Missing decryption key": Steam hands the key only to accounts that own Wallpaper Engine.
- **So:** livewall can show what a link or number is, but the download has to be done by Steam for someone who owns Wallpaper Engine. Working around the key is not an option. SteamCMD with an owner's account was not tried.
- Steam lists the folders it keeps games in, one for each drive, in `steamapps\libraryfolders.vdf` (`"path"  "D:\\SteamLibrary"`); each has its own `steamapps\workshop\content\431960`. livewall reads it since 2026-12-25.

## What the scene player wasted (2026-12-25)

Measured with the browser's own profiler (a test copy of livewall with `--remote-debugging-port`), RTX A3000, 1920×1080. Pictures compared for 62 Workshop scenes, drawing time for 46.

- **Particle settings were read again for every particle.** `vec("0 0 1")` splits text; `movement`, `turbulence` and others did it per particle and step. Scene 3078285611 spent 141 ms of script a frame and ran at 7 frames a second; now 25 ms and 30 frames. The common operators work on the whole list and read their settings once; texts already read are remembered. For 5,000 particles a step: movement 10.0 → 0.3 ms, angular movement 7.4 → 0.3, attraction 7.1 → 0.7, fades 2.9 → 0.2, turbulence 22 → 13 (in Node, slower than in the browser). Same numbers to the last bit: 800 random cases, and the noise at 300,000 places.
- **Falling behind makes it worse:** particles catch up in steps of at most 1/30 s, so a scene at 7 frames a second also does four steps a frame.
- **Many effects come out the same every frame.** In 48 of 62 scenes at least one layer's first effects (often only the coloured copy of its picture) never change. The player now keeps the picture up to there ("effects that stand still" in `player.js`, at most 128 MB of graphics memory). Drawing time, on and off in turns in the same page, 46 scenes: 11% less in the middle, 48% at best, and within 1% where it doesn't help.
- **Reuse that never happens looks perfect too.** The first version gave identical pictures in nine scenes because it reused nothing in most of them. Count how often a shortcut is taken (`report.stood`) before trusting equal pictures.
- **Tried, no gain, taken out:** `texStorage2D` instead of `texImage2D` (890 → 1,016 and 792 → 935 MB committed: more, not less); sending only changed shader values (8.74 and 8.68 ms).
- **What is left in heavy scenes is the author's work:** long chains of effects on pictures of 4096 pixels (Angel: nine of them, 4 of its 6.5 ms). C would draw the same chains on the same card. Script is mostly 0.5 to 2 ms a frame.

## A Steam scene played in C: a trial (2026-12-25)

One simple scene (1948961570: a 2560×1440 picture with a water flow effect, 4 particle layers; no scripts, text or sound) was played by a small program of about 200 lines, plain C with Direct3D 11, beside today's browser player. The pictures are the same: at 1, 2 and 5 s the largest difference is 2 to 3 of 255, with the same particles in the same places.

Both on the NVIDIA card, 1920×1080, 30 frames a second, measured after about half a minute, two runs each:

| | Browser player | C trial |
|---|---|---|
| Programs | 7 | 1 |
| Memory in use | 61 and 36 MB | 18 MB |
| Memory set aside (commit) | 372 and 364 MB | 168 MB |
| Card memory | 138 MB | 83 MB |
| Processor time | 109 and 89 ms a second | 14 to 15 ms a second |
| Graphics work (3D) | 13.2 and 12.2% | 11.0 and 10.9% |

- The gain is memory and processor time. Graphics work stays about the same, since both draw the same picture. The browser's memory in use swings because its low memory setting keeps giving some back.
- On the Intel graphics the trial uses 98 MB of memory: pictures then live in ordinary memory. The browser player picked the NVIDIA card by itself, so it wasn't measured on Intel.
- **What the trial leaves out:** it knows only this scene (its numbers are typed in, its three shaders written by hand). A real C player needs the scene reader, a way to run the scenes' own shaders, and for many scenes a script engine and text. Those would take some of the saving back; how much was not measured.
- **How many scenes that is:** of 61 scenes looked at, 34 have scripts, 28 text, 29 jointed or 3D models. 16 have none of these, nor lights. The 61 bring 175 differently named shaders of their own, so shaders can't be written by hand for each.
- Not measured: heavier scenes, long runs, other computers.
- An idea for the shaders, not tried: they are already in the language of OpenGL ES 3, which Linux drivers take directly; on Windows it needs a translation to Direct3D.
- The trial's source is on the user's PC only, in `build/ctrial` (not in the repository: it holds one scene's numbers).

### Can C run the scenes' own shaders? (2026-12-25)

Yes, for the 16 simple scenes. The browser player already finishes each shader into clean GLSL ES 3.00. A small converter of our own (about 100 lines, a prototype in JavaScript) turns that into Direct3D's HLSL, and Windows' own compiler (d3dcompiler_47.dll) builds it.

- **All 340 shaders of the 170 programs in those scenes compile:** 1.5 s in all on the processor, the slowest 38 ms; 421 KB compiled. The compiled ones can be kept on disk, so this is needed once per scene.
- **All 170 programs give the same numbers** in the browser and in Direct3D, for one set of made-up inputs each (settings, matrices, four pictures, 16×16 pixels), within 1/255. Vertex and pixel parts were compared separately. In 5 the pixel result hardly varies, so for those the check says little.
- What makes it short: Direct3D's compiler takes the old `sampler2D` style with D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY, and most effects were written to run on Direct3D too.
- What needs care: `vec3(x)` with one value is a cast in HLSL; `matrix * vector` must become `mul` with the order turned round (our base shaders write it so); globals need `static`; matrices are packed by row; `mod` rounds down and `fmod` toward zero; comments and `#if` parts go first, or declarations that are switched off are counted.
- Edge no longer ships its own translator as a separate file (WebView2 159), so it can't be borrowed.
- **Not done:** the step before the converter, which finishes a scene's shader (includes, options, type fixes), is still the player's JavaScript and would have to be written in C too. Whole pictures of the other 15 scenes in C, memory with many shaders, and the other 45 scenes were not checked.

## What the Steam scenes are made of (2026-12-25)

- Counted in the 61 packed scenes on the user's PC; the table is in NATIVE_SCENES.md. Text never stands alone: every scene with text has scripts too. Scripts, not text or 3D, decide how many scenes a player can show.
- Textures: raw RGBA in 46 scenes, whole PNG or JPEG files in 40, compressed ones (DXT5, DXT1, DXT3) in up to 15, one or two channels in 27 and 19, video in 3, sprite sheets in 15.
- Wallpaper Engine writes its 32-bit numbers with 17 digits (`0.64999997615814209`). Reading them digit by digit into a double is off in the last bit for about 2% of them; dividing in whole numbers and rounding once gives the browser's value every time (200,000 random numbers and all in the scenes compared).
- `cmd` started from a tool here doesn't run a program from the current folder by its bare name: write `.\name.exe`.

## Scene shaders straight to Direct3D (2026-12-25)

- **How Wallpaper Engine does it** (read from the strings in its program): the shaders' mixed GLSL and HLSL is made HLSL with a list of `#define`s (`vec2 float2`, `mod(x,y) ((x)-(y)*floor((x)/(y)))`, `texSample2D(s,u) s.Sample(...)`), not with a translator. `fmod` is not in the list, so it is HLSL's own and rounds toward zero. `HLSL` and `HLSL_SM40` are 1; `GLSL` is not defined.
- **Ours does the same in C:** 0.30 ms a pair and at most 448 KB of memory while it works, nothing left afterwards. Direct3D's compiler took 4.5 s for the 569 different halves (slowest 245 ms), 1.3 MB of compiled code, processor only.
- **What HLSL still needs changed:** `vec3(x)` with one value is a cast; `float[3](a, b, c)` is `{a, b, c}`; `atan` with two arguments is `atan2`; names HLSL keeps for itself (`sample`, `point`, `line`) get a prefix; `inverse(mat3)` has to be written. Vectors in a passed array take a whole row each: with another value beside them the compiler stops with X8000 when a loop steps through them.
- **How it was compared:** each vertex and pixel half on 16×16 pixels, the same made-up settings, matrices and pictures on both sides; the browser's text went through the player's own repairs. All 1,274 halves within 1/255. In 16 the pixel result hardly varies, so there the check says little. Software Direct3D (WARP) differs from the card in 4 halves, so compare on the card.
- **`#if HLSL` was false in the browser player** though it defines `HLSL`: names it doesn't know become 0 in `#if`, and the three it puts in front itself were missing from that list. Seen in `godrays_combine` and `shine_combine` with COPYBG. Making it true lets `bokeh` take its Direct3D branch, so the player now also reads lists written `= {...}`.
- **Comment lines in the packed player are not all comments:** `// [COMBO]` lines inside our shaders are settings with defaults. Without them the shader lists of 52 of the 61 scenes change, but only the lighting of 3D models (2 scenes) can change a picture; the other lost defaults are 0 or not used.

## Layers and effects in C, and a card memory leak in today's player (2026-12-25)

Part 3 of NATIVE_SCENES.md. Both players drew the same scenes at the same fixed clock (1280×720, 4 s, steps of 1/30 s), one at a time.

- **The same picture:** 32 scenes compared; 25 identical, 7 at most 2 of 255 apart. Also identical: the mouse away from the middle (2 scenes), Ultra (1 scene), and settings changed while it plays against the same settings from the start. On the other graphics card (Intel instead of NVIDIA) the same scene differs by up to 17 of 255 in single pixels: compare on one card only.
- **Today's player never gave back its working pictures.** Those for effects are kept by size, and a layer that grows is drawn at a new size in every frame, so it left one behind for each size. Scene 3521337568: 2,487 MB of card memory after 30 s of scene time, now 530 MB, with an identical picture. Fixed in both players: a working picture no frame has used for more than 2 frames is freed.
- **Three faults the comparison found in the C player, all fixed:** the HDR glow's steps replaced each other instead of adding up (the material file's `blending` was not read); the length of a sprite sheet was kept in too few digits, so at the very moment of a change it showed the frame beside; and the leak above.
- **Kept shaders:** a scene with many shaders loads in 152 ms instead of 370, a simple one in 43 instead of 75 (Intel card). 15 to 91 KB a scene.
- **What playing costs in C** (Intel card, 30 frames a second, 6 s each): 0 to 23 ms of processor time a second for four scenes, 2 to 35 ms of graphics time a frame. The first is too short to be exact. Not yet compared with the browser player: that comes when it runs inside livewall (part 5).
- **Damaged files:** more than 5,000 damaged copies of 7 scenes under the address and undefined-behaviour checkers (`tools/native/scenebreak.c`, no graphics card needed): no crash, nothing left behind. It found one harmless fault (clearing an empty buffer), fixed.
- `-scenetest` ignores `ultra=1` in its options, because the address already carries the setting from config.ini and the first one counts. Set `[scene] ultra=1` in the test copy's own config.ini.

## Particles in C (2026-12-25)

Part 4 of NATIVE_SCENES.md. `tools/native/partcheck.js` runs the browser player's own rules without a graphics card and compares every particle (place, speed, turn, colour, size, age, trail: 21 numbers) with the C player's at 0, 1 and 4 s.

- **41 scenes:** the same number of particles everywhere, at most 3.0e-8 apart. One of them (2936703786) has only a hidden particle layer, so it compares nothing.
- **Made-up scenes for the rules no scene here uses** (flocking, collisions, remap, inherit and others; 12 scenes, 288 layers, about 61,000 particles): the same counts, and at most 5.5e-5 apart in 11 of them. Probably rounding: it is largest in child systems, and keeping the browser player's places in 64 bits instead of 32 changes the numbers by about as much. Not traced to one line.
- **One made-up scene differs by 0.12 in one particle, and it is not a different rule.** Two screen-edge rules follow each other: the first puts a particle exactly on the edge, the second asks if it is beyond it. Of 180 such close calls, 122 were exactly 0 and 57 more within a billionth, so the last digit decides. Changing only the browser player's last digit (`Math.hypot` or a plain square root) moves the difference to another particle.
- **A setting must be kept as written.** `0.03` stored as a 32-bit number and read back gives another count of births after a few seconds. The C player keeps such settings in 64 bits.
- **Pictures:** 11 scenes on the same card at 4 s (sprites, trails, ropes, picture sheets, refraction, child systems): 6 identical, 5 at most 2 of 255 apart.
- **Processor time of the rules, C (gcc) beside the same rules in Node, a frame:** 39,868 particles 4.4 ms and 47; 5,198 particles 0.48 and 21; 1,566 particles 0.08 and 9.5; 255 particles 0.05 and 1.8. Averages; the C number includes the rest of the scene except drawing. Node is not the browser, so the real gain is measured in part 5.
- **Damaged files:** about 400 damaged copies of 7 scenes under the address and undefined-behaviour checkers: no crash. A damaged head start time could have kept it busy for minutes, so there is now a limit on the work (30 million steps of a particle).

## The C scene player on Linux (2026-12-25, WSL 2, Ubuntu 26.04, Mesa 26.2.4, RTX A3000 through `d3d12`)

- **Numbers:** 637 shader pairs with made-up inputs, OpenGL ES against Direct3D on the same card: every vertex half the same, 632 pixel halves the same, 5 one step of 255 apart. **Pictures** of the 17 scenes at 4 s, 1280×720: 16 at most 4 apart; 3250755486 has about 140 scattered points up to 18 apart, in fine detail, where rounding picks another point of the picture.
- **Beside the browser player** (scene 1139304621, 480×270, drawn by the processor since WebKit's page process ends under WSL's `d3d12` driver): 204 MB for all of livewall in 2 processes instead of 365 MB in 8 (128 and 231 MB of it their own). Paused: nothing. The processor time there is mostly Mesa drawing, so it says little. On the card at 1920×1080, 30 a second: 155 ms of processor time a second for both programs together, with every frame copied through memory, which a real PC with shared frames doesn't do.
- **WSL's `d3d12` driver has two faults the player now steps around.** (1) Replacing a buffer the card still uses, once for every drawing (`glBufferSubData`, or `glBufferData` anew), can lock the driver up: it asks for a lock its own thread holds (seen in gdb; every call between is the driver's). (2) `GL_MAP_INVALIDATE_RANGE_BIT` or `GL_MAP_INVALIDATE_BUFFER_BIT` on a buffer used before draws old numbers (the picture was up to 45 of 255 off). Now what drawings need goes one after another into three buffers, which start at the front again once a frame is finished (`gfx_rest`). Processor time is the same as before, within what two runs differ.
- **A closed socket's last words:** when a helper ends without having read all that was sent to it, the next `recvmsg` says `ECONNRESET` first and gives its last messages after. Stopping at the error loses the reason it ended.
- **The size of `livewall`:** built for size where code only runs now and then (`-Os`), it is 250,528 bytes with scenes, against 250,432 without.
- **A fault on Windows too, found here:** with memory running out at the wrong moment, a shader's options were counted lower than they were then written (`details` in `shader.c`). Fixed; 126,000 tries with failing memory, no crash. So is reading past the end of a texture file that claims one of three formats it can't have (`raw_pixels`).

## Jointed figures in C (2026-12-25)

Part 7 of NATIVE_SCENES.md. `src/native/figure.c`, on Windows and Linux.

- **Numbers:** `tools/native/figcheck.js` works the figures out with the browser player's own rules and compares what the shaders get. 62 figures in 23 scenes, 6 s at 30 frames a second, with the scene's switches and sliders changed half way: at most 1.2e-4 apart in one scene, 1e-5 or less in most, exactly the same in 9.
- **Pictures** at 4 s, 1280x720, same card, with scripts, text and lights taken out of both players: 23 scenes, at most 2 of 255 apart.
- **Processor time:** working out where the bones are takes 0.0001 to 0.017 ms a figure (gcc, 12 to 700 numbers); the same rules in Node 0.004 to 1 ms. The angles in the file are turned into quaternions once, when the scene opens, so no sines are worked out while it plays.
- **An animation's numbers mostly stand still** (a flat figure turns about one axis). What never changes is kept once, only the rest for each frame. No rounding, the same poses.
- **The rate of an animation layer adds up** (read in WE 2.9: 0x1403168D0 multiplies the time gone by with the rate and gives it to the layer's own clock, 0x14029E100, which adds it). So a rate of 0 holds the figure where it is. The browser player started over from the first frame at 0. Fixed there.
- **Settings tied to an animation layer** (`visible`, `rate`, `blend`; 9 of the 61 scenes) only worked in the browser player after loading the scene again. Fixed.
- **Layers that show what is under them have no figure** (0x1401FBB91). The browser player loaded one anyway. Fixed. No scene here has one.
- **A damaged figure file could keep both players busy without end:** with 1 to 3 bytes left, reading a number gave 0 but didn't move on, so a list with a made-up length of 4 billion ran to its end. Found with damaged copies; fixed in both.
- **Live on the desktop** (test engine, 1920x1080, 30 frames a second, RTX A3000, same card for both players):

| Scene | Player | In memory | All theirs | Card memory | Processor a second | Card busy |
|---|---|---|---|---|---|---|
| 2541606883 (one figure) | browser | 104.5 MB | 320 MB | 144 MB | 59 ms | 18.2% |
| | C | 3.4 MB | 194 MB | 139 MB | 12 ms | 12.6% |
| 3383204832 (six layers) | browser | 122.2 MB | 465 MB | 271 MB | 76 ms | 23.2% |
| | C | 4.1 MB | 289 MB | 232 MB | 29 ms | 23.7% |

- **Linux against Windows**, 4 s, 1280x720, same card: 8 scenes at most 3 of 255 apart; the ninth, 2936703786, is the next point.
- **`pow(0, 0)` is 1 on Direct3D (NVIDIA) and NaN in Mesa.** An effect that follows music with an exponent of 0 made a whole layer vanish on Linux as long as it was quiet (the rings of 2936703786). Both players now say 1 themselves. Not a figure's fault: the scene only got into the C player with this part.
- **2936703786's ring pieces differ between Windows and Linux, and that stays.** Its shader makes "random" lengths with `frac(x * 675.672)` of numbers in the thousands, where a 32-bit float has hardly any decimals left. Worked out by hand in 32 bits: all 13 pieces change with whether `a * b + c` is rounded once or twice, which the compiler chooses. 6% of the picture is more than 3 of 255 apart.
- **WSL's `d3d12` driver can hang while a scene's pictures are loaded:** the main thread waits in the driver for a lock while every other thread is idle. 2936703786 (2 GB of pictures) hung in 1 of 4 starts, 3383204832 once. `glFlush` every 64 MB: also 1 of 4; `glFinish`: 3 of 4. Real Linux PCs don't use this driver. (Avoided since 2026-12-26, see "Scripts and text in C".)
- **A helper that hangs is now noticed** on both systems: no sign of life for 60 s, and the browser player shows the scene. Tested by freezing the helper with the limit set to 4 s.
- **A comparison must delete its old picture first.** The hanging scene "matched" with 0 difference, because the picture from an earlier try was compared.
- **This PC's processor reached 96 C with two address-checker runs side by side**, each under half a minute. One at a time with 14 s between them stays cooler.

## The C scene player inside livewall (2026-12-25)

Part 5 of NATIVE_SCENES.md. Measured with a test engine on the real desktop, 1920x1080, 30 frames a second (1959836574: 60), RTX A3000, both players on the same card. "In memory" is what the programs hold for themselves in RAM; the C helper hands back what only loading needed after 5 s of playing. "All theirs" also counts what Windows has put aside, mostly the graphics driver's.

| Scene | Player | In memory | All theirs | Card memory | Processor a second | Card busy |
|---|---|---|---|---|---|---|
| 1948961570 (light) | browser | 105.5 MB | 370 MB | 194 MB | 93 ms | 20.7% |
| | C | 4.1 MB | 231 MB | 175 MB | 39 ms | 13.0% |
| 3250755486 (light) | browser | 104.9 MB | 349 MB | 174 MB | 57 ms | 16.1% |
| | C | 3.2 MB | 227 MB | 171 MB | 24 ms | 8.6% |
| 1959836574 (particles, 60 fps) | browser | 116.9 MB | 377 MB | 189 MB | 82 ms | 30.7% |
| | C | 3.9 MB | 231 MB | 175 MB | 39 ms | 16.5% |
| 2185197772 (8192x3240 layers) | browser | 174.5 MB | 1,108 MB | 841 MB | 111 ms | 36.2% |
| | C | 13.2 MB | 854 MB | 764 MB | 16 ms | 38.7% |

- **First picture** after opening: 0.3 to 0.5 s for most; 1.3 s for the largest. **Slowest frame**, from asked to finished: 7.6 to 18 ms (averages 2 to 14). The browser's slowest was measured for one scene only: a gap of 34 ms where 33 is right, so no hitch.
- **Three and a half minutes** of 1959836574 at 30 fps: 6,540 frames, slowest 14.9 ms, the helper's memory 120.4 to 120.5 MB throughout.
- **A paused scene** uses no processor time, and its helper holds 0.1 MB in memory.
- **Which card matters more than which player.** The browser takes the fast card by itself; the C player draws on the card livewall uses. On the Intel card the 8192x3240 scene takes 79 ms a frame, about 10 frames a second. Compare the two only on the same card.
- **A keyed mutex doesn't wait for the card on Intel.** With about 100 frames queued, `AcquireSync` succeeded in the engine while the helper's drawing wasn't finished, and the picture was white. The helper now waits for its card (`IDXGIDevice2::EnqueueSetEvent`, no polling) before it lets go of the texture. Not seen on NVIDIA, not tried there.
- **Pictures:** 17 scenes at 8 s through `-snapshot` (C) and `-scenetest` (browser), 960x540, livewall's whole path with the sandbox: 14 identical, 3 at most 1 of 255 apart.
- **Program size:** 1,037,312 to 1,248,768 bytes. The player's code built small (`/O1`) except the particle files: `/O2` everywhere is 35 to 58 KB more. The three builds took 1,640 to 1,755 ms on the heaviest scene's particles, which is mostly within the spread; `/O2` was about 3 to 7% quicker than `/O1`.
- **LZMS packs better in bigger blocks:** 1 MB blocks took the packed players from 622,172 to 565,726 bytes, with the C player's files already in it.

## Scripts and text in C (2026-12-26)

Part 8 of NATIVE_SCENES.md. `src/native/script.c`, `host.js` and `text.c`, on Windows and Linux.

- **The script engine: Bellard's QuickJS 2026-06-04** (MIT). Measured against QuickJS-ng with three real scenes: Bellard's is smaller (Windows, built small: 916 against 992 KB) and faster (0.55, 1.14 and 0.80 ms a frame against 0.64, 1.34 and 0.95 on Linux with `-O2`). MicroQuickJS knows too little JavaScript for these scenes.
- **Memory of the scripts:** 0.6 to 4.6 MB a scene, most about 1.1. The rules are the browser player's own files, so a fix is made once.
- **Live on the desktop** (test engine, 1920x1080, 30 frames a second, RTX A3000, same card for both players):

| Scene | Player | In memory | All theirs | Card memory | Processor a second | Card busy |
|---|---|---|---|---|---|---|
| 3444535389 (clock, light) | browser | 159.9 MB | 442 MB | 178 MB | 143 ms | 14.1% |
| | C | 5.6 MB | 215 MB | 153 MB | 40 ms | 12.4% |
| 2983846453 (clock, switch) | browser | 382.3 MB | 758 MB | 398 MB | 90 ms | 26.4% |
| | C | 5.6 MB | 461 MB | 382 MB | 47 ms | 19.3% |
| 3151551777 (many scripts) | browser | 368.0 MB | 1,153 MB | 726 MB | 247 ms | 37.6% |
| | C | 10.5 MB | 672 MB | 591 MB | 105 ms | 34.1% |
| 2902406982 | browser | 518.1 MB | 1,478 MB | 822 MB | 171 ms | 34.4% |
| | C | 27.2 MB | 918 MB | 740 MB | 86 ms | 33.2% |
| 3233141951 | browser | 289.3 MB | 1,338 MB | 1,005 MB | 150 ms | 34.1% |
| | C | 8.7 MB | 977 MB | 891 MB | 38 ms | 34.8% |

  One run of 8 s each. All kept 30 frames a second (slowest frame 5.8 to 18.3 ms). On the Intel chip 3151551777 and 3233141951 need 41 ms a frame, so about 20 frames a second.
- **Some scripts read their own text.** The copy protection of 3078285611 searches its functions' source with a slow pattern. With the source stripped to save memory, or native functions printed over several lines, it never ended. Scenes' scripts keep their source (about 0.2 MB), and native functions print as `() { [native code] }` on one line.
- **Distance-field text is placed to a quarter of a fine pixel** and its right edge rounded up to whole layer pixels, as the browser does. What is left in 2734266359, the only scene here with shadowed text: 0.23% of the picture more than 3 of 255 apart, at letter edges. The browser's canvas draws those slightly heavier; Wallpaper Engine uses FreeType too, so FreeType's own edges stay.
- **WSL's `d3d12` driver hang, found and avoided:** the driver makes a buffer of its own for each picture given to `glTexSubImage2D` and, most times, then waits for a lock it holds itself. 14 of 17 starts of two scenes hung; with the picture handed over in a buffer of ours (`GL_PIXEL_UNPACK_BUFFER`) 0 of 8. Only that driver gets it. So the note in "Jointed figures in C" that it is not ours to avoid was wrong.
- **Linux against Windows**, 4 s, 1280x720, same card: 15 scenes, at most 3 of 255 apart.
- **A time limit must not use the time of day.** A PC that slept, or whose clock was set, would have ended a scene's scripts for good. Now `QueryUnbiasedInterruptTime` and `CLOCK_MONOTONIC`.
- **An array lent to scripts needs a free function in QuickJS**, even one that does nothing: `buffer.transfer()` calls it without looking.
- **The system's FreeType headers came before ours on Linux** (mpv's flags bring them along), and the build failed on Ubuntu 26.04. Ours now come first.
- **The helper's memory limit was too small for one scene:** 2936703786 needs 2.2 GB with its pictures, the limit was 1.5 GB (Windows counts what the graphics driver keeps for a program as its own). So part 7's count of 24 was one too many inside livewall on Windows; the test tool has no limit. Scenes now have 3 GB, videos and pictures keep 1.5.
- **Size:** livewall.exe 1,273,856 to 2,312,704 bytes; the browser player's `freetype.wasm` 403,957 to 351,843, the same pictures (parts of FreeType that livewall never used are left out).
- **Damaged and hostile scenes:** about 470 damaged copies of 12 scenes under the address checker, with real fonts that were damaged now and then, and 14 scripts written to do harm (endless loops, also while loading; memory; nesting; patterns that never end; promises without end; 100,000 timers; changed built-in objects): none went outside its memory, all stopped at their limits (5 s in a frame, 20 s while loading).

## 3D, lights and videos in C (2026-12-26)

1280x720 at a fixed moment, C against the browser player, RTX A3000, unless said otherwise.

- **Live on Windows** (Intel chip, 30 a second asked, 8 s each; "in memory" is what is only theirs and really in memory):

| Scene | Player | In memory | All theirs | Card memory | Processor, a second | Card busy |
|---|---|---|---|---|---|---|
| 3714466840 (video) | browser | 181.7 MB | 757 MB | 397 MB | 161 ms | 98.7% |
| | C | 11.4 MB | 357 MB | 332 MB | 140 ms | 22.7% |
| 3013702907 (3D) | browser | 171.2 MB | 485 MB | 207 MB | 147 ms | 28.0% |
| | C | 5.3 MB | 164 MB | 153 MB | 20 ms | 12.0% |
| 3662790108 (made layers, 213 links) | browser | 1,178.9 MB | 1,800 MB | 1,082 MB | 580 ms | 31.1% |
| | C | 33.0 MB | 1,100 MB | 973 MB | 379 ms | 32.0% |
| 2515150033 (lights) | browser | 138.9 MB | 428 MB | 228 MB | 119 ms | 32.2% |
| | C | 4.6 MB | 181 MB | 170 MB | 29 ms | 19.1% |

  Paused (PC locked): C 0.3 to 1.9 MB in memory, the browser player 75 to 619 MB.
- **Pictures:** the six 3D and two light scenes at most 0.00% over 3 of 255 apart; made-up scenes with each kind of light, shadows and fog too. Eight older scenes, three of them with layers made by scripts, are the same to the bit as before this part.
- **Windows' video processor changes the colours** (darker rims round scaled pictures), so the clip's NV12 is turned into RGB by a shader of ours: at most 1 of 255 from the browser.
- **A video's first frame needn't start at 0:** Media Foundation's times are counted from the first frame's own stamp, or the picture is 1 or 2 frames off.
- **mpv seeks to the first frame at or after a moment, not the one shown at it.** Asked for 4.0 s it gave the next frame. The moment is now rounded down to the frame's own (`container-fps`). Waiting for a frame that was drawn already cost 5 s in a test.
- **The browser player was black in a 3D scene whose only light casts no shadow:** the shader reads the shadow picture anyway, and nobody had made it. Fixed there too.
- **WSL's `d3d12` driver, two more hangs of the same kind** (it waits for a lock it holds itself): growing a buffer the card still uses (`glFinish` before it; seldom) and hundreds of picture uploads waiting (`glFlush` after each picture).
- **Old object files look like a broken heap.** The Linux scene player crashed in most starts, at another place each time, in the driver or in `free`. Address checker, sandbox switches and memory limits all said nothing. The cause: FreeType's objects in the test folder were built before the order of the include folders was put right in the Makefile, so the halves disagreed about the size of a structure. Only the test folder had this; a clean build doesn't. The Makefile's scene parts now depend on the Makefile itself. Lesson: when a crash moves about, build cleanly first; and when most starts fail, one start that works proves nothing.
- **Damaged files:** about 1,400 damaged copies of 12 scenes (models, lights, videos) under the address checker: none went outside its memory. A video that can't be read sends the scene to the browser player, on both.
- **Size:** livewall.exe 2,312,704 to 2,348,544 bytes (limit 2,355,200); Linux `livewall` unchanged (254,624), `livewall-scene` 2,640,016.

## Scenes against Wallpaper Engine again (2026-12-26, 2.9.0.74)

Rules read in its program (`wallpaper64.exe`) and checked against its pictures with small test scenes. All are in both players.

**Sound bands, settled.** The constructor fields listed under "Wallpaper Engine's sound bands" were read 8 bytes off. The right values: exponent p = 0.25, weighting a = 0.501, 640 bins, FFT length `int(64 · 30 · max(rate / 44100, 1))` (2,089 at 48 kHz).
- Each look takes the newest two thirds of the length from the sound; the rest is silence. No window. It looks about 33 times a second (three packets of 10 ms).
- Band = `int(64 · t^0.25)`, never skipping one; value weighted by `a - (1 - a) · cos(πt)`; scale `gain · 0.001 · 640 / (N · 0.5)`, the samples times 127, gain = volume · 0.02.
- **Web pages get these bands as they are.** A test page in Wallpaper Engine itself, with the same sound: bands 1, 3, 8, 24, 48 and 63 at most 0.033, 0.059, 0.0092, 0.0028, 0.0045 and 0.0067; ours now 0.033, 0.064, 0.0052, 0.0022, 0.0039 and 0.0069. Before, ours were 2 to 70 times off.
- That was the flickering text in the corner of 3554354268: its script writes the bands as marks, and ours jumped where theirs stay still.

**The last effect is drawn straight onto the scene** with the layer's place (0x140245B60 to 0x140246B36), not into a picture that is then copied. One resampling fewer: sharper, and soft edges mix with what is behind them once instead of twice. Not when another layer reads the result, for blend modes other than 0 and 31, or for figures and models.

**Ropes** (the mouse's line of light in 3554354268) follow the cursor's points as a curve through the points before and after; the mouse is read every 15 ms instead of 33, so a quick movement gives more points.

**Which way a sprite faces** (0x140202EF0, the settings read at 0x1401D7390). A renderer has `orientation` ("screen", "upright", "fixed"), `axis` (0 1 0) and `flags` (1: the layer doesn't turn it).
- *screen*: always towards the viewer; its up is the layer's y direction laid flat on the screen. So a tilted layer's sprites are **not** squashed, only turned.
- *upright*: its up is the axis, turned towards the viewer round it. *fixed*: looks along the axis.
- `g_OrientationForward` points **towards** the viewer (0, 0, 1 in a flat scene), not away.
- Ropes get the setting as the shader option `ORIENTATION`: 0 uses the direction from the eye to the rope, the others `g_OrientationForward`. With the wrong one a rope's picture lies upside down across its width.
- Checked with ten kinds of layer, flat and in 3D, and two ropes. Before this, both players squashed sprites on tilted layers.

**Work pictures of an effect** (`fbos`) may have a size of their own (`width`, `height`) and repeat (`"uvs": "repeat"`): glitter uses a 256 x 256 one. Both players made them as big as the layer, so its grain was stretched.

**A font that isn't there** is drawn in Arial, as in Wallpaper Engine. The browser player used another one.

**A made layer can be missing in `-scenetest` pictures of the browser player:** its files load in the background while the test steps through time at once (the coin of Dino Run). Live, it appears.

**Averages hide a wrong shape.** The downpour of 1444077782 passed as "same" for eleven days, but livewall's own picture for it (`particle/nature/rain1`) was a soft cloud with the right average brightness: no rain to be seen. It is made of fine streaks now (average level 182.8, Wallpaper Engine 182.6 and 182.4 in two runs). `lightning3` and `sickle` had the same fault. So look at the picture, not only at the number.

## The playing song outside the browser (2026-12-26)

- **Windows' media session in our own process** (`nowplaying.c` in a small test program): private memory 1.2 MB before, 2.0 to 2.1 with nothing playing, 2.8 with a song and a cover, handles 99 to 229; starting takes 2 ms. Stopping gives little of it back. So the engine reads it itself, only for a scene that shows the song.
- **On Linux** a program with GLib that does only this: 31 KB on disk, 0.6 MB of its own memory.
- **When a watcher starts, everything is told again**, status first, also after each pause. The player skips what is still the same, or a scene would play its "new song" animation after every pause.
- **A page used for comparing must show the same song:** a test copy whose page had lost the pretend song made nine of eleven scenes look different (up to 47 of 255 on average). The pictures showed it at once; the numbers alone looked like faults of the C player.

## Web pages and WSL's graphics card (2026-12-26, WebKitGTK, WSL 2)

- With `GALLIUM_DRIVER=d3d12` every web page ends at once: "Could not create surfaceless EGL display: EGL_NOT_INITIALIZED. Aborting" (signal 6). **WebKit's sandbox is the cause, not livewall:** a 20-line program with only WebKit does the same; without the sandbox it draws, with the card. The sandbox lets in the graphics devices of ordinary PCs (its library names `/dev/dri`, `/dev/nvidia0`, `/dev/nvidiactl`, `/dev/mali0` and a few more), not `/dev/dxg`, which only WSL has. Letting that in with `webkit_web_context_add_path_to_sandbox` doesn't help.
- Without that variable WSL draws pages with the processor, sandbox or not, and they show. So only our tests met this. Test web pages in WSL with `GALLIUM_DRIVER=llvmpipe`; scenes in C can use the card.

## Steam scenes in C on the power-saving card (2026-12-26, Intel UHD and RTX A3000)

- *Use power-saving graphics* never reached scenes in the browser player; the C player obeys it. After the move to C the user's 3554354268 fell to **9 to 10 of 30 frames a second** on the Intel UHD (72% busy). On the RTX A3000: 30, card 36% busy. Every live measurement before had been made with the switch off.
- **Drawing at half resolution doesn't help:** 3554354268 6 frames a second before and after, 1444077782 13 and 13 (test copy, while the user's own wallpaper used the same chip too). A scene's effects are drawn at the size of its own pictures, only the last step at the screen's. So there is no resolution step for scenes.
- **What livewall does now (Windows):** when fewer than nine in ten frames come in time for 5 seconds in a row and the PC has a faster card, that card draws the scene; `scenes.ini`, part `[fast]`, remembers it for these files, settings and this livewall.exe. The next start goes there at once; another wallpaper goes back to the power-saving card.
- **Why nine in ten (it was four in five for some hours):** at 60 frames a second 3491889918 shows 42 to 50 on the Intel UHD, around the old limit of 48, so it stayed there and moved only by luck. On the RTX A3000 it shows 56 to 60, above the new limit of 54.
- **Open:** on a PC with only a slow card such a scene still lags.

## A wallpaper's own sound (2026-12-26)

- **Sound works from inside the app container with no capabilities:** Media Foundation's source reader decodes from memory and WASAPI plays it in shared mode. No new permission was needed.
- **Cost on Windows, one measurement each in a test copy:** scene 3491889918 5.0 MB in memory without its music, 6.6 with it, processor 31 and 47 ms a second; a small video 6.1 and 6.7 MB, processor 47 and 39 ms (within the spread).
- **On Linux libmpv holds its lock while it waits for room in the pipe** (`ao=pcm`), so asking it to pause took up to 1.5 s. A thread of ours between two pipes pauses at once; mpv only decodes.
- **30 of the 62 Steam scenes here have sounds in their scene file.** Two of them (3195212886, 3662790108) are silent because their authors set the volume to 0. 3491532281 is silent too, not explained (its volumes come from scripts, its files are ogg).
- **Linux: a helper could open every device its user can**, `/dev/snd` (microphone) and `/dev/input` among them, because Landlock let in all of `/dev` for the graphics drivers. Now `/dev/snd`, `/dev/input`, `hidraw*` and, on PCs, `video*` and `media*` stay closed. WSL has none of these devices, so only that the rest still works is proven.

## Switching between graphics cards without a gap (2026-12-26)

- **What was wrong:** with *Use power-saving graphics* on, every scene livewall hadn't timed yet began on the power-saving card. Coming from a scene on the fast card, the window was destroyed and made again at the next poll, so Windows' own background showed for up to 0.5 s plus the loading time. Five seconds of stutter later the same happened again on the way to the fast card. The user's log has three such double changes in half a minute.
- **A swap chain can't move to another device,** and its window loses the picture with it. Now the old window and its swap chain stay until the new card's window, behind it, shows the same picture (read back once, about 8 MB at 1080p, freed at once). After that the usual fade works across cards.
- **A new scene is timed unseen** for 0.7 s behind the old picture. Under 75% of its frames: it goes to the fast card before it is shown. Closer calls are still found by the five-second rule. What kept up is noted in `scenes.ini`, part `[fine]`, and not timed again.
- **PrintWindow of a window behind the icons shows what is on the screen there,** also other windows on top of it: two engines side by side appear in turns.

## What fills the graphics memory of a Steam scene, and what loading it costs (2026-12-26, RTX A3000, 1920×1080)

- **Pictures nobody sees.** 3113752188 lets the user choose between three kinds of blinking eyes. Each is a sprite sheet of 6609×6417 points, 215 MB on the card, and all three were loaded for the one that shows. Hidden pictures now wait, packed as in their file, until something shows them. Card memory (the test player's own count): 1,293 → 621 MB; loading 1.01 → 0.40 s; the same picture to the last bit.
- **Not when a script in the scene file sets `.visible`:** opening a large picture then would hold up a frame. Those scenes load everything first, as before, though several hold large pictures nobody saw in the first second (3662790108, 2938612768, 3509243656). Of the 62 scenes on this PC the change saves more than 40 MB in four (3113752188, 3195212886 158 MB, 3233141951 72 MB, 3491889918 44 MB).
- **Unpacking was 60% of the loading time of that scene.** The .tex files are packed with LZ4, and our unpacker copied byte by byte. It copies in blocks now. All 61 scenes measured together: 27.8 → 25.8 s of loading.
- **PNG pictures inside a scene** are the largest part of what is left: 0.55 of 0.9 s in 3554354268 (one of them 7680×4320). Not changed. Several threads could share that work; not tried. In others it is making the shaders (1.4 of 2.8 s in 3662790108).
- **Tried, no gain: sending large pictures to the card in 4 MB pieces.** The memory stayed the same to 0.1 MB.
- **What stays:** a scene's effects are drawn at the size of its own pictures, so 3554354268 needs five working pictures of 46 MB each. Smaller ones would be blurry.
- **In the running engine** (test copy, Intel UHD, from opening to the first picture): 3113752188 0.92 to 0.94 s (2.6 to 3.1 s in the user's log before), 3554354268 1.3 s, on the RTX A3000 0.67 and 0.92 s. A scene seen for the first time is also timed unseen; one that shows under 40% of its frames is now given up after 0.25 s instead of 0.7.

## Playing scenes without a browser as the backup (2026-12-26)

- **What the browser player could do that ours couldn't was small:** plain folders, Direct3D 10 cards, and carrying on when one part of a scene can't be shown. The rare extras ours refused a scene for, the browser left out too.
- **Direct3D 10.1 and 10.0 give the same picture** as 11.0 in the scenes tried; only the shaders have to be compiled for that level (`vs_4_1`, `vs_4_0`), so kept shaders are marked with it.
- **What it left on the disk:** 122 MB of browser files for still pictures (`web-snapshot`) and 1.6 MB of the player, on the user's PC.
- **Its last use in the user's log** was for the playing song, before that was built into ours.

## The mouse in effects, and layers that start empty (2026-12-26, from Wallpaper Engine 2.9)

The user saw that Lonely Cat (3299228616) didn't react to the mouse. Three values were placeholders in our player (the browser player had the same ones). All are taken from Wallpaper Engine itself, and compared with it, not with the browser player.

- **`g_PointerPositionLast`** is where the mouse was one frame ago. At the end of every frame (0x140172CB1) the program copies the position (+0xBC) to the last one (+0xC4). We gave the current position twice, so *Cursor ripple*, whose force is the distance between the two, never did anything. Two of the 62 scenes here use it: 3299228616 and 3383204832.
- **`g_PointerState`, third value:** 1 while the left button is held on the desktop (bit 0 of +0xD4, set at 0x14012DF3F). That it reaches the shaders as 1 is taken from what the shaders do with it, not read in the program.
- **`g_EffectModelMatrix`** is the layer's own matrix (place, turn, size). Measured with an effect that shows the sixteen numbers as colours: the same in both programs. We gave the identity. The card effects of 3491532281 use it.
- **`"copybackground": false` on a composition layer:** its effects start from an empty, transparent picture (0, 0, 0, 0), not from what is behind the layer. Measured with six copies of one layer. The program has it on by default (0x1401845CC, bit 0x1000 of +0x130). We never read it, so Lonely Cat showed a moved piece of the background as a dark bar above its clock. Two scenes here have it off: 3299228616 and 2370927443 (no difference to be seen in the second).
- **How the ripple was compared without touching the real mouse:** a copy of the scene whose effect follows a circle by the scene's time. Difference 3.2 of 255, less than between two pictures of Wallpaper Engine itself (5.2: the scene reacts to sound).
- **Dragging:** the clock of Lonely Cat has a script for it, but on an empty group. Wallpaper Engine gives clicks only to pictures, text and models, so by that rule it can't be dragged there either (not tried by hand). The card of 3491532281 can be dragged in ours.
- **Still a placeholder:** `g_EffectModelViewProjectionMatrixInverse` (identity); no scene here uses it (three name it in a comment). `g_TextureReductionScale` is 1, which is right at full texture quality. About 30 more names in the program (fog, shadow and cluster values, `g_Daytime`, `g_ViewForward` and others) aren't given; no shader in the 62 scenes asks for one.

## The mouse in 3D scenes, and linked animations (2026-12-26, from Wallpaper Engine 2.9)

Read from wallpaper64.exe of this day; its addresses differ from those in "Cursor hit test" above, which came from an older version.

- **What is under the mouse** (0x14017CD10): in a 3D scene a line goes from the eye through the cursor. A picture or text is hit where that line crosses its rectangle, from either side, in front of the eye (0x1401929B0, 0x140192330). Layers marked "perspective" in a flat scene use their own camera's line.
- **The position scripts get** (`worldPosition`, `input.cursorWorldPosition`) in a 3D scene is where that line meets the **far end** of the view (0x140182630: depth 0 of a view whose depth runs backwards). Two scenes agree: one has the height 9326 written in it, which is 2 x 10000 x tan(25 degrees), the other divides by 8000. So dragging a layer by adding `worldPosition` throws it far away in a 3D scene; that is the scene's own doing.
- **`localPosition`** counts from the picture's top left corner, in its own pixels: 0 to its width, 0 to its height. It is 0, 0 when the mouse isn't on the layer. For models we give 0, 0 (not looked up).
- **Linked animations** (`options.parent.key`, 0x14019FF41 and 0x1401A5231): the animation goes by the clock of the animation on that other value of the same layer: its time and its frame rate. It waits while the other waits, and past its own end it holds its last value, also when it is a loop. An animation that has a parent itself can't lead. `children` isn't needed. Measured with five pictures in one test scene.
- **`options.rate`** is the speed an animation starts with. **`"mode": "timeofday"`** also exists (0x14019FFE5); no scene here uses it, and we play it as a loop.

## Where the time goes when switching Steam scenes (2026-12-26, Intel UHD, 1920×1080)

- **Measured in the test player, 57 scenes, nothing kept from before:** 485 ms of loading on average and 141 ms for the first frame. Compiling shaders 170, opening pictures 147, the driver making its programs about 35, textures 33, unpacking 23, scripts 16.
- **Pictures and shaders are now made by up to 8 threads while a scene opens** (`native/work.c`). Loading, all scenes tried (56): 289 → 153 ms on average, the picture the same in 50; the other six (they differ from run to run) differ no more between old and new than between two runs of the old one, except 2902406982 and 3122339805 (0.04 and 0.18 of 255, old against old 0.01 and 0.10).
- **How many threads** (2936703786 / 3299228616, ms): 2: 1019 / 337, 4: 661 / 226, 8: 450 / 198, 16: 436 / 224. So 8.
- **In the running engine** (test copy, from opening to the first picture, one run each, seen before): 2936703786 2391 → 1063 ms, 3299228616 1047 → 594, 3601699317 656 → 406. 2935186600, five runs: 750 to 829 → 328 to 594. The spread is large, it depends on what else the PC does.
- **Memory must be counted by page, not by picture.** 2936703786 has a sheet of nine pictures of 200 MB. All nine opened at once went past the helper's limit (1.5 GB on Linux), one failed, and the scene was opened again one after the other: 3.9 s instead of 3.0. Now what waits may take an eighth of the PC's memory (256 MB to 1 GB): 2.0 s.
- **On Linux only opening pictures is shared between threads;** OpenGL shaders stay on one. In WSL 2975469561 gains little (1.8 → 1.7 s).
- **The graphics driver's own store of prepared shaders doesn't work inside the app container:** making the programs costs about 100 ms at every opening instead of about 3. Giving the driver a folder it may write to (`LOCALAPPDATA`, `USERPROFILE`) didn't help: NVIDIA's driver made one there, with no gain; Intel's wrote nothing.
- **Tried, not taken: letting the driver use threads of its own** (without `PREVENT_INTERNAL_THREADING_OPTIMIZATIONS`). The first picture comes about 100 to 200 ms sooner, but the helper then keeps about 25 more threads and 25 MB, and uses more processor time as long as the wallpaper runs.
- **What still holds up a scene:** one very large PNG is opened by one core (8192×3240: 460 ms); starting the graphics device takes 60 to 150 ms on the Intel chip, 300 to 420 on the NVIDIA card.
- **The unseen timing of a new scene** ends after 0.4 s now when every frame came in time, instead of always 1.0 s, and gives up at 60% instead of 40% after the first quarter second.

## What the comparison with Wallpaper Engine showed, scene by scene (2026-12-27, Wallpaper Engine 2.9)

All 62 installed scenes were drawn next to Wallpaper Engine itself: 62 with the mouse at rest, then the 39 that name the mouse with the same recorded movement, clicks and drags. Addresses are of this day's wallpaper64.exe.

- **A fair test needs the same conditions.** The same window (1296×759), the same time of day, real pace (some scripts read the clock), every video frame decoded, and the user's quality settings (`postprocessing: ultra`). Leaving one out gave five false faults and hid two real ones.
- **The mouse is looked at every frame, also when it rests** (0x14017170F calls 0x14017CD10): a layer can move or appear under it, and then gets `cursorEnter`. Only `cursorMove` needs a mouse that moved.
- **A composition layer without effects draws nothing but takes the mouse.** 3078285611's clock hangs on one. We left such layers out entirely.
- **Scripts can stand in a 3D model's material file** (`constantshadervalues`). 3662790108 fades its grid so; we ignored them and the grid covered the picture.
- **What a script may give back** (measured with a made-up scene, 40 cases): a place, size or colour takes a number (all parts alike) or an object with x, y and z; an opacity only a number; `visible` only true or false. Everything else (the text "0 1 0", a list, true for a number, 0 for false) is ignored and the old value stays. Setting `thisLayer.color` follows the same rule. We were more lenient: 3662790108's bars got colours Wallpaper Engine never shows.
- **`transparentsorting`** (scene setting, 3D only; 0x140174FFA): first everything solid in file order, of models only their solid parts; then what can be seen through, sorted by `sortorder` upwards (0x1401B419D), then from far to near by the layer's own `origin` along the camera's direction (0x140194140), full-screen layers last. Without it file order counts, as before. In 3509243656 the sky was drawn over the glow of the suns.
- **The last effect is drawn straight onto the scene with "ultra" too** (0x140245B60 has no such condition). We used a picture of the layer's size there, so a layer of 10×10 with a full-screen effect became blobs: the orbits of 3662790108.
- **The size of a kept picture must be measured on the screen, corner by corner.** The matrix alone is wrong with a camera in space: 100 units wide panels were made 100 pixels wide and stretched to 1000.
- **Letters a font doesn't have** come from the first of these that has them (list at 0x1405D4FE0, used at 0x1401BA3DF): arial, seguiemj, arialuni, segoeui, TwemojiMozilla (its own), seguisym, msyh, malgun. We left them out. Ours is the same list less its own emoji font; emoji are drawn as lines, not in colour.
- **Particle systems marked "perspective"** (flag 4; 0x14025A2AE, 0x140177830) are seen by a camera at half the height ÷ tan(fov / 2), near 5, far the larger of 15000 and the distance + 1000.
- **Edges of 3D models are smoothed with two samples** by default (`msaa` "x2", 0x140049E2F).
- **HDR needs bloom** (measured with 32 squares, Ultra on): with `"hdr": true` and `"bloom": false` a layer's `brightness` does nothing in Wallpaper Engine. 2185197772 and 2859639752 are such scenes.
- **A layer's `brightness` goes onto its colour before its effects,** and is not cut off at white between them: colour 0.8 × brightness 2 through an effect that keeps a quarter gives 0.4. An effect that paints its own colour isn't touched by it. We put it on at the end. **Text has no brightness** (its background does).
- **`colorBlendMode` works on flat-colour and text layers too,** with and without effects. We left it out there.
- **`spacing`** (text) is added after every letter and to every line, also after the last line (the box is that much higher), but not after a line's last letter. In the layer's own units.
- **`blockalign`** (text, 0x1401BEEBE): what is left of a line that was wrapped goes evenly to its blanks (space, tab, line ends); the last line of a paragraph and one cut by `maxrows` stay as they are.
- **A finished picture kept for a layer that stands still must not be much larger than the screen.** The orbits of 3662790108 are planes much larger than it: thirteen pictures of 3760×3760 made a frame take 23.4 ms instead of 13.7 (Intel UHD, 960×540, Ultra) and 60 MB more. Layers of more than twice the screen's size go straight onto the scene now. (With the limit at once the screen, 2902406982, whose pictures are a little larger, took 14% longer.)
- **When measuring in the test window, find its scale first:** 1296×759 shows a 1280×720 scene at 759 ÷ 720, cut at the sides, not at 1296 ÷ 1280. Taking the wrong one gave a "rule" (text limits 25/24 larger) that doesn't exist.
- **With Ultra every effect picture holds colours past white,** also of layers without extra brightness (measured: an effect that paints 2.0, then one that keeps a quarter, gives 0.5). It has a price: 2902406982 takes 24.8 ms a frame instead of 15.1 (Intel UHD, 960×540) and 100 MB more. Only with Ultra, which is off at the start.

## See-through in pictures and groups (2026-12-27, read in Wallpaper Engine 2.x's program and measured)

- **What a drawing does to the see-through value (alpha) already there** depends on where it is drawn (all blend states are made at 0x140328AA0; the low 4 bits pick the blending, the others change the alpha half):
  - On the scene: nothing, only the colours are written.
  - In a picture (a layer's own, for its effects): translucent `a * a + (1 - a) * old`, additive `a * a + old`. Not `a + (1 - a) * old`, which livewall had.
  - In a group that starts empty: the larger of both.
- **What it changes:** a half see-through text with effects came out too strong. At opacity 0.4 over an empty picture the effects get 0.16, not 0.4. Lucy's clock (3521337568, opacity 0.66) was too bold because of it.
- **A composition layer's children** are drawn over a copy of the screen, unless the layer says `"copybackground": false`: then they start empty, also when the layer has no effects. When nothing is said, the copy counts. livewall started all groups empty. A child with effects of its own keeps the larger alpha in both kinds.
- **Colour blend mode 31 ("add")** on a flat-colour layer or a text without effects is a plain additive drawing. A text that has effects doesn't show this mode at all; a flat-colour layer with effects does.
- Checked with four test scenes (text with and without effects in three modes, 48 groups, five modes over a pattern): all the same as Wallpaper Engine to 1 or 2 of 255, except a child with a blend mode inside a group that starts empty. Wallpaper Engine blends that with the screen behind the group; livewall with nothing. No scene installed here does this.

## A particle layer's "speed" is in the forces too (2026-12-27, read in Wallpaper Engine's program and measured)

- When a particle file is read, each part registers which of its numbers the layer's settings (`instanceoverride`) multiply (0x1401DB91C to 0x1401E5D74; the record's 0xDC is speed, 0xD8 count, 0xE0 lifetime, 0xE4 rate). livewall multiplied only the speed a particle starts with.
- **Speed multiplies:** the start speeds of all emitters and initializers, `angularvelocityrandom`; `gravity` of movement and `force` of angular movement; `scale` of controlpointattract; the speeds of turbulence, vortex and vortex_v2; and the *frequency* of oscillateposition: it swings faster, not wider. Not drag, and not a speed limit (`capvelocity`).
- **Count** also multiplies the `count` of the two sequence initializers, but only with a flag: 1 for mapsequencearoundcontrolpoint, 0x10 for mapsequencebetweencontrolpoints.
- **mapsequencearoundcontrolpoint** takes a speed between `speedmin` and `speedmax`. livewall took `speedmin` plus up to `speedmax`: half as fast again when they are equal.
- **Rate** also multiplies the `timescale` of turbulence and turbulentvelocityrandom; livewall's turbulence already runs on the layer's own time, which has the rate in it.
- Checked with 40 small systems at speed 0.5, 1, 2 and 3: distances and areas as in Wallpaper Engine. Seen in Frieren (3195212886, speed 3.49): the petals around the mouse stay within 48 pixels in Wallpaper Engine and flew out to 110 in livewall.
- **The size setting counts again in every `sizechange` step:** 1.5 with two steps gives 1.5³. `alphachange`, `alphafade` and the oscillators don't do this. Measured with 18 systems; the petals above were 2.5 times too small in area for that reason.
- **A set colour moves `colorchange` and `colorlist` too, not only `colorrandom`** (0x1401E7C34 and 0x1401E7F50). The distance, in hue, strength and brightness, is always the set colour minus the system's own colour, and brightness and strength stay within 0 to 1. The own colour (0x1401D9CF0 on) is the first start colour found: the middle of a range, the first of a list; without any, the `startvalue` of the first `colorchange`. The start colour is multiplied by the set colour as before; a `colorchange` is not. This settles "not checked: colour operators under an override" of the earlier section. Measured with 33 systems.
  - A set colour that is the system's own (less than 0.0035 apart in every part) does nothing at all, not even multiply (0x1402066F0). livewall multiplied by it.

## Where a particle lives: the layer's space or the scene's (2026-12-27, measured in Wallpaper Engine)

A particle file's `flags` 1 ("world space") was read before as "sizes don't follow the layer's scale". It is more than that:

- **Such a particle lives in the scene.** The layer counts only when it is born: its place, spread and start speed are stretched and turned by the layer. After that the layer may move or turn without it (a moving layer leaves a trail of particles behind), and gravity, pull, swirl and drag work in the scene's own units and directions. Its picture is neither stretched nor turned by the layer. The speed an *emitter* gives (`speedmin`, `speedmax`) gets the turn but not the stretch; `velocityrandom` gets both.
- **A system that follows a particle moves along with it**, its older particles too, when it is not in world space. livewall left them where they were born.
- **A system started by a particle that lives in the scene** (follow, spawn, death) ignores the layer altogether. A static child doesn't: it gets the layer's stretch and turn.
- **A child's own `scale`** stretches the start speed of its particles in world space too.
- livewall worked everything out in the layer's space and only corrected the size. The difference shows on unevenly stretched, turned or moving layers: the smoke in 3233141951 sits on a layer stretched 24 times sideways, and its rope of smoke came out thin.
- Checked with 104 small systems on five sheets (stretched, turned, moving layers; sprites, trails, ropes; five forces; followers and children): all as in Wallpaper Engine. Not checked: control points moved by `remapvalue` in world space, two generations of followers, 3D scenes.
- Two differences that looked like rules were our own pictures: the stars' rays in 1948961570 (`light/flare_1` was drawn as a round glow; it has rays now) and the wisps of smoke in 3233141951 (`fog/fog1`, ours is softer). Number, size, fading and movement of the particles are the same in both.
- `compose` in an effect's pass changes nothing in Wallpaper Engine.
- A mouse test in Wallpaper Engine itself is remembered by it: a clock that a test dragged (3521337568) stays where it was dropped.
- The head start of a system (`starttime`) is now worked out when the layer is first shown, because it needs to know where the layer is.

## The wait and the stop when wallpapers change (2026-12-27, Intel UHD and RTX A3000, 1920×1080, 60 fps)

- **Making a scene's shaders no longer costs anything you could notice the first time:** with eight threads, 24 scenes opened in the same time without kept shaders as with them (for example 236 and 252 ms, 371 and 366). So preparing shaders when a scene is added would gain nothing.
- **What did cost was standing still.** The old wallpaper stopped the moment the new one was chosen. How long it stood still, before and after opening the new one in the background (test copy, power-saving graphics on):

| Change | Before | After |
|---|---|---|
| to a scene, first time (2935186600, 3094637759) | 785 ms | 5 to 11 ms |
| to a scene seen before | 333 ms | 0 to 4 ms |
| to one that needs the fast card, first time (3554354268) | 2.7 s | 42 ms, the longest gap between two frames |
| to another card, seen before (1444077782) | 790 ms | 70 ms |
| to a video, first and later | 743 and 190 ms | up to 49 ms |
| Linux (X11 in WSL): to a scene | 436 to 580 ms | 29 to 48 ms |
| Linux: to a video | 675 to 887 ms | 34 to 44 ms |

- **From the choice to the start of the fade,** the first time: about 800 → 470 ms. A scene is now timed by how long its helper takes for a frame: six in a row in 70% of the time there is, with the old wallpaper drawn too, are enough. Before, it took 0.4 s of frames in time.
- **What two scenes on one card tell about one:** each at most doubles the other's time. So one that takes over three times as long as there is, is too slow by itself. In between (1444077782: 26 ms with 16.7 available) the old one stands still for about 0.2 s, once, and the new one is timed alone.
- **A change of card took up to 0.5 s longer than needed:** its window was only made at the next look, twice a second. Now at once.
- **The fade was sometimes left out** when the old scene's helper was just drawing: its last picture couldn't be had. The engine waits for that frame now.
- **On Linux a video's first frame isn't enough:** the helper then starts over with pictures in the size of the screen, 0.25 s without one. The change waits for three frames.

## Windows takes a shared picture off the card when it is handed over (2026-12-27, Windows 11, Intel UHD and RTX A3000)

- **`IDXGIKeyedMutex::ReleaseSync` unbinds the texture**, as a render target and as a shader resource, without an error. Measured with `OMGetRenderTargets` and `PSGetShaderResources` right before and after the call: bound, then not.
- The scene player remembers what is bound, to save calls. It went on believing the finished picture was still bound, so from the second frame on everything drawn before the first change of target went nowhere: the bottom layers were missing and the clear colour showed. `gfx_handed_over` now tells it. The same goes for a video inside a scene (`clip_mf.c`), though no scene here showed it.
- **Who had it:** scenes without bloom whose first layers have no effects, 25 of the 61 here (the cat in 2935186600, the backgrounds of 973101892, 1948961570, 3444535389 and others). OpenGL doesn't do this, so Linux never had it.
- **Why no test saw it:** `-snapshot`, `natscene` and the comparison with Wallpaper Engine hand over one frame only, or none, and the first frame was right. A change to the drawing code must also be looked at after several handed-over frames.
- **Capturing the wallpaper's window (`PrintWindow`) while other windows cover it can give an old picture**, even of a wallpaper that has ended. Check the clock in the picture, or read the shared picture itself.

## The first change to a heavy scene (2026-12-27, Intel UHD and RTX A3000, 1920×1080, 60 fps, power-saving graphics on)

- **19 of the 61 scenes here are too heavy for the Intel card.** Chosen for the first time, each was opened there, timed, and then opened all over again on the fast card. Later times it goes there at once (0.3 to 0.5 s).
- Now a scene without a picture after 0.6 s, or with a slow first timed frame, is opened on the fast card meanwhile too (`scene_spare_open`). If that one is there first, no timing is needed. From the choice to the first picture:

| First time | Before | After |
|---|---|---|
| 3662790108, the heaviest | 4.8 s | 1.9 to 2.1 s |
| the same, while the PC ran at about half its speed | 8.0 s | 3.6 to 3.8 s |
| 2975469561 | 2.1 s (3.0) | 1.0 s (1.5) |
| the 19 heavy ones, on average (spare after 0.4 s) | 2.2 s | 1.3 s |

- **Starting the spare after 0.4 s cost the light scenes** about 0.2 s, and throwing away the fast card nobody needed held the wallpaper still for 0.2 s. So it starts after 0.6 s, and a thread closes the card.
- **The same PC can take twice as long a few minutes later** for the same scene, plugged in and not hot by its sensors. Compare two builds back to back only.
- A scene that is found to lag while it already shows moves to the fast card the same way: it plays on until it is ready there. Before, it stood still for 0.7 s.

## Layers fixed to a figure's joint, and turning layers (2026-12-27, read from the program and compared in it)

- **A figure's file has two lists of points.** The one in `MDLS` only says what limbs reach for. The one layers can hang on is a part of its own, `MDAT`: a 16-bit count, then for each a 16-bit bone, a name and a 64-byte matrix. No installed scene has one, so the player had left it out.
- **A layer hangs on one** by `"attachment": "<name>"` beside its `"parent"`, or by a script (`setParent(layer, name or number, stay)`). Its place is parent × bone now × the point's matrix × its own.
- **`setParent(..., stay)`:** on a point, the layer goes to that point (place and turn 0, size kept). Otherwise it stays where it is: the turn and the size are worked out apart, so a parent of uneven size doesn't skew it.
- **`lookAt`** turns the layer's z axis towards the point, a camera's away from it. Both are in the parent's space. The `Yaw` kind first takes out the part along "up". The `Smooth` kind goes at most speed × seconds degrees along the shortest way. `rotateObjectSpace` takes **radians** (z first, then y, then x); everything else takes degrees.
- **How it was checked:** 21,900 random matrix results against Wallpaper Engine's own script classes, none different; and a made scene with a figure with two points, seven marked layers and all results written out as text: the same numbers and places in both.

## Tests that only look at a scene's first frame (2026-12-27)

- The missing bottom layers (above) were not in the first frame, so no test saw them. `livewall.exe -snapshot <scene> <png> 2 3600` now plays on for so many frames, each handed over as on the desktop, and then saves the picture. 3600 frames take 1 to 10 s.
- **It draws as fast as the card can**, so it heats the PC quickly: 18,000 frames of four scenes in a row brought the card to 87 °C. One scene at a time, 3600 frames, and look at the temperature while it runs.
- **After a change in `src/scene/*.js` or `src/native/host.js`, run `node tools/native/basepack.js src/native/base.pkg`.** Both builds take the scripts from that file. `natscene.exe` makes its own, so its pictures were right while livewall itself still had the old scripts; only the Linux check showed it. GitHub's build refuses a stale file.
- **The pink band of 3233141951 is its sound bars, and it was never silence.** The scene has its own music, which Wallpaper Engine plays and hears. Copies shown in it: with the two sound bar layers and no music, no band; with the music, the band, a different shape at each moment; the whole scene without the two layers, no band. The mouse only moves petals there.
- **Lists of numbers may have commas, and livewall threw them away.** Workshop sound bars write `"0.05, 0.00"`, in scenes and in the defaults inside shaders. livewall took only digits and spaces, so such a setting stayed 0, and the smooth bars of 3233141951 were not drawn at all. Wallpaper Engine's rule, from its program (0x14019F040, 0x1401FEF90) and 16 ways of writing a colour shown in it: go to the next space, read the number that starts there, pass over the rest; a piece without a number, or a missing one, is 0. So `"1,0.5,0"` is 1 0 0. A real number, not text, counts for all of them.

## Timing a graphics pass on the Intel chip (2026-12-27, Intel UHD)

- **At a capped frame rate the chip lowers its clock, and an extra pass seems to cost nothing.** At 60 fps a 3D model took 13 to 16 ms with and without a look. With the cap at 240, so that it is always busy, the difference shows: about 1 to 3 ms. Compare passes that way, one after another, and measure the plain one again at the end.
- **A pattern (dots, letters, large pixels) is cheaper in two steps:** a small picture with one pixel for each dot or letter, then the screen from that. Dots went from 28 ms extra to about 6 in the draft, with the same picture.

- **A steadier way (2026-12-27):** draw 80 to 240 frames one after another off the screen, and read a pixel back after each. Runs then agree within 1 to 2%. About 2 ms of each number is the reading back. The times in a running engine jump by a third or more: one such run made a change look like half the time when it was 12%.

## In a shader, `a ? b : c` works out both sides (2026-12-27, Intel UHD, 1920x1080)

- **3D models that move paid for a shadow nobody saw.** `soft.w > 0 ? contact_there(p) : contact(p, px)` ran the slow way too, 64 looks for every point of the floor near the model, and threw it away. The same for the lamp's shadow on surfaces that face away from it. With `[branch] if` the robot (117,760 triangles) went from 11.9 to 7.5 ms, reading back included.
- How it was found: parts of the frame left out one at a time. Leaving the floor's shadow out saved 4.4 ms, and making its lookup cheaper saved nothing.
- **Drawing only the part of the screen where the model can be** saved less than hoped, about 0.8 ms for the robot and 2.5 ms for glass: the room's own colours cost 0.1 ms. It also saves memory (below), and a costlier room would be free.
- Old and new, two runs each, reading back (about 2 ms) included:

| Model, moving | Intel, before | Intel, now |
|---|---|---|
| Robot | 13.7 ms | 7.8 ms |
| 200,000 triangles, 21 bones | 17.7 | 10.8 |
| Bottle and wine glass | 25.2 | 17.3 |
| Glass ball between two boxes | 35.6 | 22.7 |
| Four pieces of glass | 46.7 | 32.2 |
| Robot, on the RTX A3000 | 1.8 | 1.1 |

- On the desktop (Intel, 60 fps wanted): robot 12 to 8 ms, 154 to 134 MB private; bottle 47 to 33 ms, 212 to 172 MB. The bottle still ends at 20 fps there.

## A live preview in Settings (2026-12-27, Intel UHD, 1920x1080)

- **Repaint the preview, not the window.** With a model spinning, Settings used 41% of one processor core, because all the library's pictures were painted again 30 times a second. Painting only the preview (Direct2D's `RETAIN_CONTENTS` keeps the rest) took it to 16%. Standing still: under 1%. One run each.
- Settings holds about 127 MB while the model is open for the preview; it is closed when the window is not in use.
- **A model with its own animation can change between Static, Spin and Mouse without being opened again.** Opening it stopped the engine for about 250 ms.
- **Test copies could change the real lock screen.** A test click landed on *Same picture on lock screen* and replaced the user's Windows lock screen picture (put back the same evening, same picture by its hash). Builds with `/DLW_TEST_SCREENS` now only make the picture and write its path in the log. Windows keeps the earlier ones: `LockScreen.OriginalImageFile` names the current file, and `%ProgramData%\Microsoft\Windows\SystemData\<SID>\ReadOnly\LockScreen_*` holds copies.

## Glass for 3D models (2026-12-27, 1920x1080, made-up models)

| Model, moving | Intel UHD | RTX A3000 |
|---|---|---|
| Ball between two boxes | 23 to 34 ms a frame | not measured |
| Bottle and wine glass | 36 to 45 ms | 3.8 to 5.6 ms, 60 fps |
| Four pieces of glass | about 41 ms with 6 layers, about 35 with 2 | not measured |

- So on the Intel chip the speed guard takes these to 20 fps, at full size. A model without glass takes about 12.5 ms there. One run each, and the times jump in the first seconds.
- **The light of all three colours was followed one by one at first: 52 ms (ball) and 72 to 82 ms (bottle).** Following only green, and placing red and blue beside where it ended, took it to about 32 and 38, together with working out the glass's shadow once in a small picture. A still picture keeps all three.
- **Two layers of glass are not enough for moving models:** glass behind other glass in the same layer vanished, a ball cut in half beside a pane.
- **Steps along the bent light have to be about a pixel.** With 24 fixed steps, things in and behind glass had ragged edges and missing pieces.
- A still picture, the mean of 16: about 1 s for one 4K picture on the RTX, starting the program included. Afterwards nothing is drawn; the engine held 75 MB of private memory.

## Scenes for 3D models (2026-12-28, 1920x1080)

- **Light from wall to wall is too slow to work out on the PC.** One rough picture, RTX A3000 / Intel UHD: Window light 19 / 186 ms, Water 27 / 276, Dark corner 47 / 527, Clay 275 / 2972. Worked out beforehand it is a JPEG of 24 to 90 KB per room.
- **8 bits are too few for that light** in dark rooms: it needs a gain per picture and a little noise when it is stretched, or bands show.
- **150 steps along a ray were too few for dunes and a far horizon:** rays that pass close along the ground ran out of steps and showed sky. 500 steps cure it; most rays need far fewer, so it hardly costs anything.
- **Fewer pictures with more looks at the sun each is no gain.** 16 pictures with 4 looks instead of 64 with 1: Window light 1.8 s instead of 1.6, Water 5.3 instead of 2.4, Clay 8.5 instead of 7.4 (Intel). Put back.
- **Small pieces keep the desktop smooth, not the program.** With the drawing cut into strips the desktop had no late frame, but the engine's own thread stood in the driver for up to 6.7 s. Now it asks the card whether it is done (`D3D11_QUERY_EVENT`) and gives it about 20 ms of work at a time. **Judge the card by time, not by the number of calls:** when the driver holds the call back, every call looks quick; that way it still stood for 0.28 s, by time 0.11 s.
- **Compiled shaders pack very well together:** the twelve room programs are 537 KB, 20 KB with Windows' LZMS (they are alike). livewall.exe went from 3.88 to 3.35 MB.
- **Memory grew from 2.8 to 14 MB on every change of set-up** and stayed there, because it was only handed back once after the start. Not the picture reader: a helper process for it gained nothing (3.6 to 3.8 MB against 3.8).
- **`D3DCompile` takes a macro of three numbers as one argument** in a nested macro; `bake.js` puts the numbers in itself.
- **A picture taken of a test wall (`PrintWindow`) can show the user's own wallpaper:** two engines' windows lie side by side behind the icons and take turns on top. Check which is on top before believing the picture.

## Shapes that change on 3D models (2026-12-28, 1920x1080)

- **Of a cloth animation's many shapes only two to four count at any moment** (29 in a real file). The vertex shader gets a list of those that are not 0, so the cost doesn't grow with the number of shapes: a model with a 7,421-corner dress took 8.1 ms a frame on the Intel UHD, against 7.9 without (three runs each, 7.6 to 8.4: no difference that can be told).
- **What it takes on the graphics card:** 16 bytes for each corner and shape, 3.3 MB for that dress.
- **`md.parts` changes its order for every picture** (see-through parts from far to near), so nothing may be looked up by a part's number after loading. The amounts were at first, and the dress stayed stiff though all the numbers were right.
- **A box around everything a shape can do:** the sum of the boxes around each whole shape, times how much there is of it, plus the corner's own box for what is left to 1. Adding up how far each shape reaches would give a box many times too large.

## Shadows of see-through parts (2026-12-28, 1920x1080)

- **Points in the shadow picture are enough for soft shadows, not for sharp ones.** Leaving out points as a part is clear (`ps_veil`) gives a clean shadow in the studio, where every look takes in a wide circle. In the sunlit scenes the edge near the object is only a few points wide, and the shadow was speckled. There a picture of how much light is stopped (`ps_cover`: colour adds up as 1 - (1 - a)(1 - b), alpha keeps the nearest distance) is blurred instead.
- **What it costs:** in the studio nothing that can be told (8.6 against 8.5 ms a frame, Intel UHD), in Blinds about 1.1 ms (11.1 against 10.0), 4 MB on the graphics card, only for models with such parts.
- **`sClamp` has white beyond the edges:** a picture where white means something needs its places held inside, or a line shows where it ends.

## Twenty minutes of a moving 3D model (2026-12-28, Intel UHD, 1920x1080)

- **Nothing grows for long.** A made-up walking figure of 200,000 triangles and 21 bones in Blinds, on two half screens of a test engine, set to 60 fps with power-saving graphics. The private working set went from 5.5 to 7.9 MB in the first five minutes and was 8.0 at the end; committed memory stayed at 132 MB, shared graphics memory at 106 to 111 MB, handles at 384 to 394.
- **The speed holds:** the guard went to 30 fps after ten seconds (94% busy at 60), then about 30 a second all the way, 9.4 to 10.0 ms a frame (median of every two minutes). Two single seconds were slower (80 and 125 ms a frame on average); the PC was in use, and the cause was not looked for.
- **Warmth and work:** 61 to 74 °C on the processor, about 1.5% of one processor core.

## A scene on the lock screen (2026-12-28, Intel UHD, 1920x1080)

- **The lock screen stayed black until a scene was finished:** Blinds 2.6 s, Sand 7, Clay 9, a still glass model in Clay 16.6. On the desktop the old wallpaper covers that; the lock screen has nothing else to show. Now it shows the sum after 8 of the 64 pictures and again after 16, 32 and 64: something is there after 0.9 (Blinds), 1.5 (Sand), 1.8 (Clay) and 1.6 s.
- **The first few of the 64 have to be spread out.** Taken in order, the first 8 look only at the middle of the sun. Every 11th leaves the smallest gaps for 8, 16 and 32, in the sun and inside the pixel (tried by sums: 2.7 times the ideal gap, against 16.5 in order).
- **Once something is shown, the card's answer says nothing about the work:** it came after about 33 ms for one strip as for sixteen, so the pieces shrank to one strip and Blinds took 10 to 22 s. The size learned before anything shows is now the lower limit (half of it): 6 s for Blinds, with the model moving meanwhile; Clay 26.
- **Two screens:** each gets its first picture before any gets finer, and they get finer one after the other.

## Reading a 3D model on Linux and Windows (2026-12-28)

- **The same reader gives the same result:** 72 test models (made up, 33 of them damaged) come out equal to the last byte, though MSVC builds it with /fp:fast and GCC doesn't. With GCC's address and undefined-behaviour checks: nothing found.
- **Pictures** made smaller or larger differ a little, as Windows has its own way (WIC, Fant): 0.2 to 1 of 255 on average, more right at hard edges. At their own size PNG is the same.
- **WIC turns see-through points black when it resizes a picture.** Our smaller copies then mix that black into the edge of leaves and hair: a thin dark rim can show. Linux keeps their colour. Not fixed on Windows yet, and not yet looked at in a real model.

## Our 3D shaders as GLSL ES (2026-12-28)

- **glslc then spirv-cross takes all 39 HLSL shaders,** after two changes in `stage.hlsl`: lists read as pictures, and no `packoffset`.
- **Unoptimised SPIR-V (-O0) is best:** 577 KB of text against 659 KB with -O (104 and 134 KB packed), as spirv-opt puts everything into one function. -Os fails in spirv-cross ("Push constant block").
- **Time to compile** (Mesa 26.2 in WSL, no cache): 84 ms (d3d12) and 69 ms (llvmpipe) for the slowest, `ps_glass`. The driver may do more at the first drawing; not measured.
- Both drivers allow 32 textures in a pixel shader; `ps_glass` uses 18, and OpenGL ES 3.0 promises only 16. **A card with 16 couldn't draw glass.**

## Direct3D code on OpenGL ES 3 (2026-12-28, `linux/d3d.c`)

- **A missing constant buffer reads as 0 in Direct3D; OpenGL says nothing about it.** `src_model.c` draws a model without any for one of the blocks a shader names. The layer first skipped such draws, and the model was simply not there, without an error. Now a block of zeros is bound.
- **OpenGL ES 3 can't read a depth picture smoothly** unless it compares: by the standard it gives black, without an error (not tried). The layer keeps a copy as plain numbers for that, made again only after the picture was drawn into.
- **A texture and a renderbuffer can have the same number.** A list of framebuffers by those numbers must tell them apart.
- **WSL shuts down when nothing runs in it, and `/tmp` is empty afterwards.** Test builds belong in the home folder.
- **WSL's d3d12 driver takes a constant blend factor for 0** (`GL_CONSTANT_COLOR` and `GL_CONSTANT_ALPHA`, Mesa 26.2.4, into RGBA16F; llvmpipe does it right). A sum of pictures came out black, without an error. For glass each picture's share is now taken in the shader (`dim` in `blit.hlsl`): on Windows the same to the last bit. The rooms do the same since part 5 (`ps_main` in `rooms.hlsl`).
- **Sums in 16-bit numbers come out about 0.5 of 255 darker on Linux than on Windows,** on d3d12 and llvmpipe alike. With 32-bit pictures instead, the difference is gone (Window light: -0.61 to +0.06; still glass, 0.9 darker in part 4: +0.04). So it is rounding: it fits Linux dropping what doesn't fit, 64 times. Left as it is: nobody sees it, and 32 bits need twice the memory.
- **Sand's ripples lie a little elsewhere on Linux.** `hash3` in `rooms.hlsl` takes what is left after the point of large products, so the order in which a driver multiplies counts: worked out in four orders, 1.1% of its numbers differ by more than 0.05, some by almost 1. Only Sand's shape shows it. Both Windows chips agree. Another `hash3` would change the scenes on Windows and need all their light baked again.
- **WSL's d3d12 driver locks itself up when drawings pile up.** A scene shown early (8, 16, 32, 64 pictures, the model drawn in between) stopped for good inside `libgallium`, waiting for a lock while using no processor time, in Water all five times it was tried, in Blinds neither of two; llvmpipe finished. With `glFinish` after each picture shown, all eight tries ended (Water five times). livewall hands each picture over anyway, which has to wait for the card.
- **What the layer costs:** about 0.3 ms of the processor's time a frame (robot, 53 draws), the driver 1.3 ms. The copies of depth pictures (512 x 512, two a frame) can't be measured: 11.6 ms with them, 11.7 without.

## A 3D model as the wallpaper on Linux (2026-12-28)

- **A frame limit of 30 made a model's scene take 16 s to appear, on Windows and Linux.** The room is drawn in strips, more at a time while the card is done within 20 ms (`next_bite` in `room.c`). At 30 frames a second the calls are 33 ms apart, so it never seemed fast, and got one strip each time. Now it is compared with the shortest time seen so far. Windows, Intel chip, 960 x 1080, Water: limit 30: 16.2 s before, 2.2 now; limit 60: 1.5 both; limit 10: 2.9 now. The longest desktop frame meanwhile was 18 to 20 ms (23 before).
- **A rule that only asks "was it done at the first look?" is wrong there:** the engine itself waits for the card, so a piece that took 140 ms also looks done at the first look. The pieces grew to the largest.
- **`XQueryPointer` gives the place inside the window it is asked about.** Asked about the root window, that is the place on the screen again. Our own variables of the same name as the wallpaper window's place hid it, so on X11 the mouse was always at 0, 0 (since 0.9.0, `x11.c`).
- **A picture that waits for the mouse must be told about it without being drawn.** Livewall passed the mouse on only when it drew a frame, and a model that stands still and looks at the mouse gives none until the mouse moves (`model_mouse` in `main.c`).
- **Testing the mouse in Xvfb:** it starts over, with the pointer in the middle, when its last program closes. Move the pointer only after livewall runs.
- **The memory checker in a locked-in program** can't write what it found: build with `-fno-sanitize-recover=all`, so that a fault stops the program and livewall's log says so; and leave out the limit on memory (`RLIMIT_DATA`), which it can't run with.
- **Mesa's D3D12 driver sometimes crashes when a program ends** (4 of about 30 `-snapshot` runs in WSL): `exit()` takes the driver down while its own threads still run. The picture was already written, but livewall counted as failed, and its small picture in the library stayed away. `main()` now ends with `_exit()` after `fflush`: 28 runs, no crash.
- **GTK 3 keeps a finished copy of what is in a scrolled list,** larger than what is seen. What a card draws outside its own place (the glow of the chosen one) stays in that copy when the card goes; `gtk_widget_queue_draw` on the list or on what holds it doesn't help, only `gdk_window_invalidate_rect` on `gtk_viewport_get_bin_window`.
- **The preview in Settings** (WSL, Intel chip): Settings 52 MB, its model program 274 MB with a glass model, most of it the driver's; at rest both 0%, spinning about 3% of one core each. Both are gone from memory (but Settings) once another window is used.
- **First picture in WSL,** 1280 x 720, from the start of the program: studio 1.4 to 1.7 s, a scene on the lock screen 2.6 to 3.6 s.

## Timing a shader on the Intel chip (2026-12-28)

- **The first "graphics card: N us per frame" lines in the log can be several times too high.** The chip changes its own speed: Aurora read 12.4 ms in its first second and 3 to 9 ms after that in a test copy, against 1.5 ms in the installed livewall the same evening. Compare wallpapers with many frames in a row: a test copy whose `-check` drew 200 frames to warm up and then 300 at 1920x1080 gave the same number within 3% at first, and up to 15% apart once the chip was warm.
- In that test (about 2.1 ms of it is reading the picture back) Veil took 9 to 10.5 ms. Of its cost, stepping into the picture was a little over half. Working out the folds once instead of at every step saved under 1 ms; skipping body parts that are far away, and the light outside the figure, saved nothing that could be measured.

## The frame guard punished light wallpapers (2026-12-28)

- **Time per frame doesn't tell whether a wallpaper is heavy.** On the user's Intel chip Glow Grid (1.5 to 2 ms a frame) was measured at 9.4 ms for a few seconds, "55% busy", and was halved to 30 frames. The chip runs slower when there is little to do. What counts is whether frames are missing; the time is now only used to rule the card out.
- **Short dips to 2 to 9 frames a second, for a second at a time, happen on this PC with the old and the new engine alike**, so another program causes them.
- **Windows reports 59 for a 59.94 Hz screen and 143 for 143.9**; taken literally, a frame would be missing every second. `screen_hz` rounds those up.
- **Presenting without waiting is still held back by the screen:** at 120 a second on a 60 Hz screen 55 to 98 frames came through, and all 120 when two of three were not presented.
- **A still figure doesn't need to be stepped into.** Seen straight from the front, each rounded shape needs only its outline and how far it stands out. That took Veil from about 8.6 to 5.8 ms in the test above (about 2.1 of it is reading back). Shapes must start well behind the others, or their rims show as circles.
