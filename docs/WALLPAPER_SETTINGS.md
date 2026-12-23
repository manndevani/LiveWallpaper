# Wallpaper settings and web page input (plan, 2026-12-19)

## Why

People who pick a wallpaper want to see what they can change about *that wallpaper*. Today the right panel mixes three kinds of settings in one list (this wallpaper's playback, when it plays, and livewall itself), and the wallpaper's own settings from its author sit behind a small "Customize ›" link at the bottom. A page with many settings (WebGL Fluid: 30+) shows all of them, even ones that do nothing in the current state.

Separately, web page wallpapers made for Wallpaper Engine that react to the mouse (WebGL Fluid 1748506393, the ASCII crystal 3802595109) or to music don't react at all in livewall: the page sits behind the desktop icons, so it never gets the mouse, and `wallpaperRegisterAudioListener` is a stand-in that does nothing (`web.c` `page_properties`).

## Goals

1. **The right panel, grouped by what a setting affects** (Desktop tab):
   - **This wallpaper** (top): status, title, Pause/Stop, Speed, Brightness, then the author's settings shown in the panel itself under a small heading "From the author" with its own Reset. No more separate Customize view for the Desktop tab.
   - **When it plays**: one link row, "Playback rules ›", opening its own view (like "Pause for apps" today): Pause when covered, Pause on battery, Pause for apps, Change wallpaper, Frames per second, Resolution/Fit, and the web page's internet switch. (Scene options moved to the main panel on 2026-12-23: too hard to find here.)
   - **livewall itself**: Start with Windows, Use power-saving graphics, Tell me about new versions, Updates. Moved out of the panel to an "App settings" view opened from a gear button, as Windows apps do.
2. **Only the author's settings that apply now**: Wallpaper Engine's `condition` (e.g. `"use_background_image.value"`) hides a setting until it applies. Unknown or unreadable conditions show the setting (never hide something by mistake).
3. **Wallpaper Engine's picture-file setting** (`"type": "file"`, `fileType` image/video): a "Choose…" button with Windows' file dialog; the page gets the file the way Wallpaper Engine gives it.
4. **Mouse for web pages**: moves, presses and releases over the bare desktop reach the page as ordinary mouse events, at the page's own coordinates. The desktop keeps its clicks (icons still work). No system-wide hook (the engine's rule): the cursor and button are polled, as for the interactive shaders.
5. **Music for web pages**: `wallpaperRegisterAudioListener` gets the same 128 values Wallpaper Engine gives, from the capture scenes already use (`audiocap.c`), only while the page asked for it, it shows, and the scene sound switch allows it.

## Non-goals

- No change to Lock screen tab contents.
- No new settings channels: everything still goes through `config.ini` and `livewall.reload`.
- Not adding Wallpaper Engine's `wallpaperRequestRandomFileForProperty` (directory properties).

## Anti-goals (a failure even if it works)

- The engine grows a per-frame allocation, a faster poll than needed, or a mouse hook.
- Clicking the desktop stops working (icons, rubber-band select, right-click menu).
- The panel becomes taller or more crowded than now for a plain shader.
- Settings move without a way to find them: every moved setting is one click from where it was.

## Constraints

- No C runtime, stack under 4 KB, COM through the C macros; UI only in `settings.cpp`.
- Windows conventions; keyboard focus, screen-reader labels, high contrast and text scaling keep working for every moved control.
- Linux: it has no Settings window and no web pages yet (LINUX_PARITY.md). This work adds nothing to mirror; LINUX_PARITY.md gets the new items listed under those two gaps.

## Approaches considered

- **Panel: one scrolling list with section headings** (cheapest) vs **sections plus sub-views** (picked) vs **a full Windows-style navigation pane**. Headings alone still show everything at once; a navigation pane does not fit a 260 px side panel. Sub-views already exist (Pause for apps, Change wallpaper), so the picked one reuses them.
- **Mouse into the page:** (a) `PostMessage` mouse messages to WebView2's render window, (b) switch to WebView2's visual hosting and `SendMouseInput`, (c) dispatch DOM `PointerEvent`/`MouseEvent`s from script with `ExecuteScript`. Chosen after research (below).

## Mouse: research and choice

What the others do (2026-12-19; sources in FINDINGS.md "Mouse and music for web pages"):

- **Wallpaper Engine** (CEF): moves wherever the cursor is; left presses and releases only on the empty desktop or an icon (a release may come without its press); no right or middle button, wheel, keyboard or touch; nothing while paused. Music: `wallpaperRegisterAudioListener(cb)` gets 128 values about 30 times a second, 0–63 left and 64–127 right, bass to treble, 0 or more (not capped at 1).
- **Lively** (GPL, ideas only): raw input (`RIDEV_INPUTSINK`), then `PostMessage` of `WM_MOUSEMOVE`, `WM_LBUTTONDOWN/UP` to the WebView2's `Chrome_WidgetWin_1` window (windowed hosting, as livewall uses). Clicks only while the desktop is in front. Its bug #3322: a press forwarded without its release leaves WebView2 holding the mouse capture, and later desktop clicks are lost. Posting `WM_MOUSEWHEEL` does nothing in WebView2.

Tried on this PC (2026-12-19), in this order:

- (a) posted mouse messages reach the page, but WebView2 takes the mouse capture on the press, so the desktop stops dragging: box-select and moving icons broke. Lively #3322 is the same problem seen from the other side. Dropped.
- (b) visual hosting: WebView2 then makes a top-level input window over its area (`Chrome_WidgetWin_1` / `Chrome_RenderWidgetHostHWND`), so `desktop_under` sees that window and not the desktop, and the page didn't draw under Progman. Dropped.
- (d) the browser's own debugging call `Input.dispatchMouseEvent` (`ICoreWebView2::CallDevToolsProtocolMethod`, no reply wanted): the page gets real (`isTrusted`) mouse and pointer events, and no window takes the capture, so the desktop keeps its drag. **Chosen**, with these rules:

- The web helper (its own process, not the engine) polls `GetCursorPos` and the left button on a timer at the page's frame cap (60 at most), only while the page shows and is not paused. No hook, no raw input. A move is sent only when the point changed. Points are in the page's CSS pixels (scaled by the window's DPI).
- Moves: while the cursor is over the desktop (`desktop_under`, the same test the engine uses for the interactive shaders), and during a press that started there.
- Left press (the right button when the buttons are swapped): only when it starts over the desktop. Its release is **always** sent, wherever it happens, and also when the page pauses or stops, so the page is never left holding a press.
- Right button, wheel and keyboard: not sent, as Wallpaper Engine.
- Script-dispatched events (c) were not needed: pointer capture, `buttons` and the mouse/pointer/click sequence would all have had to be faked.

**Music:** the page's callback gets 128 values from `audiocap.c` (already 64+64 left/right in Wallpaper Engine's layout, used by scenes) at the page's frame cap (30 a second at most, as Wallpaper Engine), only after the page called `wallpaperRegisterAudioListener`, while it shows and isn't paused, and while *React to sound on this PC* is on. It is one switch (`config.ini [scene] sound`), shown under *Scene options* for a scene and under *Playback rules* for a web page. When listening stops, the page gets 128 zeros once, so bars fall back.

## Order of work

1. Web helper: mouse and music (web.c), tested on 1748506393 and 3802595109 with a test page that saves what it got to `localStorage`.
2. Author settings: `condition`, Wallpaper Engine `file` (props.c, settings.cpp).
3. Panel: This wallpaper / Playback rules / App settings (settings.cpp).
4. Tests: PrintWindow captures in dark, light and high contrast; keyboard focus through every moved control; the two pages live.
5. STATUS.md, FINDINGS.md, LINUX_PARITY.md.

## Built (2026-12-19)

All five steps of the order above. Settings: *From the author* under Speed and Brightness, with Reset; a setting whose `condition` is false is hidden (WebGL Fluid: *Background Image* appears when *Use Background Image* is turned on). A Wallpaper Engine `file` setting shows the file's name or *Choose…* and opens Windows' file dialog for pictures or videos (`fileType`). The page is given `https://file.livewall/<setting>/<hash>.<ext>` instead of the path, and the web helper serves only the file the user picked for that setting (videos in parts, as they ask). Results are in STATUS.md.

## Left to the builder

- Exact layout, spacing and the gear's place; must pass the existing PrintWindow capture checks in dark, light and high contrast.
- The condition grammar beyond `name.value`, `!`, `==`, `!=`, `<`, `>`, `<=`, `>=`, `&&`, `||`, parentheses, numbers, strings, `true`/`false`.
