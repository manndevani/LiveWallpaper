# The 3D stage

The user's idea (2026-12-24): a product-style room with your own 3D model in the middle, moving or not, and art filters over it. Steps 1 and 2 are built; this page has the cost test and the plan.

## What it costs (2026-12-24)

A test program outside the project: a round studio room, one soft shadow, a made-up model with colour, bump and shine pictures of 2048 pixels, drawn 30 times a second. "Busy" is the share of the graphics card's time. Both chips are in one laptop (Intel UHD, RTX A3000).

| Model, screen | Intel | RTX |
|---|---|---|
| 50,000 triangles, 1920×1080 | 5.9 ms, 18% busy | 2.9 ms, 9% |
| 200,000, 1920×1080, moving | 7.7 ms, 23% | 4.4 ms, 13% |
| 1,000,000, 1920×1080 | 14.3 ms, 43% | 6.7 ms, 20% |
| 200,000, 3840×2160 | 22.8 ms, 69% | 4.5 ms, 14% |

- Then the soft shadow was left out where none can fall or nothing changes. On Intel, 200,000 triangles: 5.8 ms (17%) at 1920×1080, 8.7 ms (26%) at 2560×1440, 16.8 ms (50%) at 3840×2160, or 12.2 ms (37%) there without the edge smoothing (MSAA 4×). The picture stays the same to the eye (PSNR 49 dB).
- **Filters** (dots, letters, pencil lines, pixels) add at most 4 ms on Intel at 4K, and 0.1 to 0.2 ms on the RTX.
- **Memory** on the graphics card: 117 MB at 1920×1080, 181 at 2560×1440, 365 at 3840×2160 (135 without the edge smoothing). Pictures of 4096 pixels without compression: 401 MB. So pictures have to be shrunk and compressed.
- The program's private memory on Intel: 144 MB at 1920×1080, of which 20 is the empty device. After a trim 0.1 MB stays in RAM while nothing is drawn. RAM while drawing was not measured.
- For comparison, the built-in wallpapers take 1.6 to 3.5 ms (3 to 11% busy) on this Intel chip.
- **Not measured:** reading a real model file, battery, a real 4K screen, Linux.
- The card slows its clock when there is little to do, so times go up in short tests at 30 frames; full speed would be 1 ms on the RTX at 1920×1080.

## Decisions

- Drawn by livewall itself, not by a web page.
- `.glb` files (glTF 2.0) first: the open format most model sites and Blender can save, with animations inside.
- The file is opened in the locked-down helper, like videos: it comes from strangers.
- Limits: pictures shrunk to 2048 pixels and compressed; at most 1,000,000 triangles. Above that livewall says why it can't show it.
- Edge smoothing is lowered at 4K on a slow card, always at full resolution. Since 2026-12-28 livewall never lowers the frames a second either: a model too heavy for the power-saving card moves to the faster one.
- A model that doesn't move, with a still camera, is drawn once.

## Steps

1. Read a `.glb` in the helper and show it in the room (Windows), with one made-up model for tests. **Done 2026-12-24;** checked with 13 real models on 2026-12-27. What is still unchecked is in STATUS.md.
   - Shape keys (morph targets: cloth, faces) are read since 2026-12-28, moving or for good, up to 4 million corners times shapes (64 MB on the graphics card); a part past that keeps its own shape. Not read yet: the file's own cameras and lights, points and lines, sparse data other than for shape keys, rotated pictures. Refused with a reason: Draco, meshopt and Basis compression, files with parts in other files.
   - The model is drawn once at the screen's size into a picture, and everything else is freed.
2. Animations from the file, and a slow turn. **Done 2026-12-27.**
   - The helper works the animation out beforehand: the place of every bone, 30 times a second (fewer if that would pass 16 MB, and below 8 a second the model stands still). livewall only blends two of those moments, and the graphics card bends the model.
   - The first animation plays, with every later one that moves only other things. A walk and a run in one file: the first. No choice in Settings yet.
   - A model can go around once a minute; lamp and room stay. Off at first, because a model that stands still costs nothing once it is drawn. (The switch *Turn slowly* became *Spin* in step 4.)
   - Test: `node tools\stage\check.js build\livewall.exe`.
3. The looks: Studio, Dots, Letters, Pencil, Pixels. **Done 2026-12-27**, with separate settings for the desktop and the lock screen. Described below.
4. Settings: a tab of their own with an import tile, a preview to drag, movement, size, place and lighting. **Done 2026-12-27.** Described below.
5. Real glass. **Done 2026-12-27.** Described below. Not done: a real all-round photo as the light and reflections (Poly Haven's are free for any use).
6. **Scenes** (the user's idea, 2026-12-27). **Done 2026-12-28.** Described below.
7. The same on Linux. **Done 2026-12-28,** see below.

## On Linux (built 2026-12-28)

**One copy of the code, not two.** `glbdec.c`, `src_model.c`, `room.c`, `pose.c` and the shaders are built on both systems, so that a later change counts for both.

- **Where it runs:** in one locked-down helper program of its own, `livewall-model`, as scenes do (`livewall-scene`): it reads the file, draws it, and hands finished pictures to livewall (`helper.h`, `frames.c`). On Windows the helper only reads and livewall draws.
- **Drawing:** `src_model.c` and `room.c` use about 45 calls of Direct3D. A small layer, `linux/d3d.h` and `d3d.c`, answers those with OpenGL ES 3. Pictures lie in memory as on Windows, first row on top, so no code has to know which way is up; only the finished one is turned over.
- **Shaders:** worked out beforehand on the developer's PC, HLSL -> SPIR-V (glslc) -> GLSL ES (spirv-cross), and kept in the repository, so building livewall needs neither tool. `node tools/stage/glsl.js` writes them to `shaders/stage`: **run it after every change to `stage.hlsl`, `looks.hlsl`, `rooms.hlsl` or `rooms.h`.** What the d3d12 driver in WSL lacks is buffers read in a shader (the bones and shapes), so there those are pictures 1024 numbers wide (`LIST`, `ITEM` in `stage.hlsl`). In what it writes, `t5s2` is texture t5 seen through sampler s2 (`vt1s15`: the vertex shader's own; s15: only read point by point), `b1` the constants at b1; the vertex shaders turn the picture over and change the depth to OpenGL's.

| Part | State |
|---|---|
| 1. Reading the file | **Done.** `glbdec.c` with `linux/modelread.c` for pictures (PNG, JPEG; WebP through the system's libwebp) and threads. Not yet part of a program |
| 2. The shaders as GLSL ES | **Done.** All 41 compile on two drivers in WSL (d3d12, llvmpipe) |
| 3. The drawing layer, a model that stands still in the studio | **Done.** `livewall-model` (`linux/modelhelp.c`) makes pictures. The same picture as on Windows, see below |
| 4. Movement, glass, the looks | **Done.** Frames drawn one after another are the same to the last bit as each drawn alone. Glass takes 16 pictures instead of 18 (`LW_GLES` in `room_unseen`), as many as every card has. The Letters look has Monofur, made bolder, where Windows has Consolas, so its letters are others |
| 5. The twelve scenes | **Done.** All twelve look as on Windows, see below; also drawn a little at a time and shown early, as the desktop and the lock screen do. Each picture's share of the sum is now taken in the shader, on both systems |
| 6. `livewall -set`, the lock screen, a wallpaper per screen, `-snapshot` | **Done.** `scene.c` starts `livewall-model` as it does `livewall-scene`, one for each size of screen, and it is locked in the same way. A model that stands still is one picture: once that is here, the program ends. All settings from the command line: `-model`, `-look`, `-lock-model`, `-lock-look` |
| 7. Settings: the 3D tab, the preview, all choices | **Done.** The same rows, words and buttons as on Windows. Settings starts a `livewall-model` of its own for the preview and gets its pictures in shared memory, so the window needs no OpenGL. It runs while the window is in use and ends when another one is; the last picture stays |

**Test for part 3:** `livewall-model -snapshot <model.glb> <out.png> [width] [height] [seconds] [turn=30,light=night,...] [look, 0..4] [frames] [pieces or early]` (with more than one frame it says how long they take; `pieces` and `early` draw a scene as the desktop and the lock screen do), beside `livewall.exe -snapshot` of the same (always 960 x 540). Compared 2026-12-28: 15 pictures (four kinds of light, turned, moved, bones, shapes, files up to 26 MB), also two at 3840 x 2160: about 0.3 of 255 apart on average. More only at the rims of see-through pictures (decoded differently, part 1), and where a model's flat underside lies exactly in the floor: there both flicker between the two, each its own way.

**Part 5, compared 2026-12-28:** the twelve scenes and nine harder cases (moved, turning, glass, see-through pictures, bones, shapes, a large model) at 960 x 540, Water and Leaves at 3840 x 2160: 0.6 to 1.6 of 255 apart on average, Linux about 0.5 darker (rounding, FINDINGS.md). By eye only Sand differs: some ripples lie a little elsewhere, just as sharp.

**Test for part 1:** `tools/stage/read.c` writes down what the reader makes of a file, on either system, and `tools/stage/blocks.js` compares.

## Scenes (built 2026-12-28)

- **What the user sees:** *Scene* under a model's settings (look Studio only): a list of small pictures. The studio room, and twelve places: Window light, Dark corner, Shelf, Clay, Blinds, Leaves, Podium, Arch, Water, Sand, Gallery, Sunset lamp. Saved per model and separately for the lock screen (`scene=`, `pose.c`). A scene has its own light, so *Lighting* is only there for the studio room.
- **A scene is a few shapes, a window and surfaces**, written as sums, not a picture: sharp on every screen, tall or wide. All twelve are in `rooms.hlsl`, their numbers (eye, sun, where the model stands, how wide it may be) in `rooms.h`.
- **The light from wall to wall is worked out beforehand**, by `tools/stage/bake.js`, into one small picture per scene (`src/rooms/`). On the Intel chip it would take 0.2 to 3 s for one rough picture.
- **On the PC the room is drawn once**, 64 pictures added up, a few strips at a time, so that the desktop and livewall itself go on meanwhile; the last picture stays until it is done. The lock screen has none, so it shows the scene after 8 of them, a little grainy, and again after 16, 32 and 64 (`source_early`). Each frame only puts the model, its shadow and its reflection (Water) into the part of the picture that changes. The model is lit by what it would see around it in that room.
- **After a change to a room's shapes, light or surfaces:** `node tools/stage/bake.js <livewall.exe> <nr> 16 6 src/rooms` (Clay: `3 40 1`; about a minute each, Clay about 8, on the RTX), then build, then `node tools/stage/small.js <livewall.exe>` for the list's pictures, and build again. `BAKE_KEEP` uses a kept result again: delete it when the room changed.
- **A new room:** a row in `rooms.h`, its parts in `rooms.hlsl`, a name in `pose.c` and `settings.cpp`, `build.bat`, `livewall.rc`.
- **Limits:** the model doesn't throw coloured light onto the room. Glass is reflected in the water only by its shine. What the model sees of the room is the same wherever it is moved to.

## Setting up a model (built 2026-12-27, from the user's mockup)

- **Preview** in the side panel: drag turns the model, right-drag moves it, the arrow keys do the same (with Shift they move it). Buttons: put it back, turn it around only here, make the preview larger (in the library's place). The desktop changes when you let go.
- **Static, Spin, Mouse.** Spin: 1x is once around a minute, -3x to +3x, starting from the chosen angle. Mouse: up to 40 degrees to the side and 14 up or down, also while the pointer is over a program's window; nothing is drawn while the pointer rests.
- **Scale** 25 to 200%. **Position & Rotation**: turn, tilt, lean, left or right, up or down as numbers, with Reset. The model always stands on the floor; moving it shifts the whole picture.
- **Lighting:** Studio, Soft, Dramatic, Night, each with its own lamp and room (`kMood` in `src_model.c`). Dots, Letters, Pencil and Pixels keep their own background and take the lamp.
- **Saved per model** in `config.ini` (`pose.h`): `[model.<hash of its path>]`, only what differs from the start. The lock screen's own are `lock.<key>` there; what is missing follows the desktop. *Look* and *Speed* are not per model.
- **How the preview works:** Settings keeps the model open (`preview.h`, `view_open`) while it is on screen and the window is in use, and repaints only that part of the window.

## Glass (built 2026-12-27)

- **What becomes glass:** a part the file marks as light passing through (`KHR_materials_transmission`, with `ior`, `volume` and `dispersion` if given), and a plain, smooth, closed see-through part without pictures on it, since most files mark glass that way (`look_for_glass`, `glbdec.c`). Other see-through parts are drawn as before.
- **What it does:** light bends going in and coming out, red, green and blue a little differently (coloured edges); thick coloured glass is darker; rough glass blurs what is behind it; its shadow has its colour and a light middle.
- **How:** the view without the glass is drawn first; the glass then looks up what the bent light meets in it (`ps_glass`, `stage.hlsl`). Glass is drawn in up to 6 layers, the farthest first, so that glass shows through glass. A still model in Studio is the mean of 16 pictures.
- **Limits:** glass can only show what the view shows. Where bent light meets the hidden side of something, the empty room is drawn there, seen as a small bright patch in a ball beside a box. With more than 6 glass parts, some share a layer and don't show through each other. Light is thrown back inside at most once.

## The looks (built 2026-12-27)

**What for:** the same model can look like a comic print, coloured text, a pencil drawing or an old video game. The user picked the four from drafts.

**What the user sees:** under a 3D model in the side panel, a choice *Look*: Studio, Dots, Letters, Pencil, Pixels. It counts for every model and changes at once. Studio stays the look at first.

**The desktop and the lock screen have their own settings** (the user, 2026-12-27). Until now the lock screen took the desktop's.

- Separate: *Look*, everything about a model below, *Speed*, *Brightness* and *Breathing*. The *Lock screen* tab gets the same rows as the *Desktop* tab, for the wallpaper it shows.
- They are separate also with *Same as desktop* on, which is about the wallpaper: one model can be Studio on the desktop and Pencil on the lock screen.
- Until something is changed on the *Lock screen* tab, it follows the desktop. So nothing changes for anyone after an update.
- Still shared, as they are about the PC and not the picture: frames a second, resolution, battery, graphics chip. *Fit* stays shared too.

| Look | Background | The model |
|---|---|---|
| Dots | cream paper | coloured dots on a slanted grid, larger where it is darker; the shadow is grey dots |
| Letters | almost black, empty | coloured letters, fuller ones where it is lighter; the shadow is faint marks |
| Pencil | paper with a little grain | coloured strokes that bend with the shape, a drawn outline; the shadow is grey strokes |
| Pixels | plain warm grey | large square pixels with fewer shades and a dark outline |

**Rules**

- Everything is drawn at the screen's own size: dots, letters and strokes have sharp edges. Their size follows the height of the screen, so a 4K screen shows the same picture, only sharper.
- The pattern stays in place on the screen and the model moves behind it, so what doesn't move doesn't flicker.
- Studio costs nothing extra: no more memory, and no more work for each frame.
- A model that stands still is drawn once, as now, and the extra pictures are freed.
- Never a blurry picture. (The speed guard gave fewer frames a second until 2026-12-28; now the faster card takes over.)

**Ways to build it**

1. *Work every screen pixel out on its own.* Simplest, but Dots added about 28 ms on Intel.
2. *First a small picture with one pixel for each dot, letter or large pixel, then the full picture from it.* **Chosen:** Dots added about 6 ms, and looks the same. Pencil has no such grid and is drawn in one go.
3. *Draw strokes and dots on the model itself.* They would move with it, but they stretch and crowd when the model turns or is far away, and any model from the internet would need to be prepared for it.

**How**

- `stage.hlsl` also gives the shadow of the room, and the direction and distance of the model's surface, which outlines need.
- One table in `src_model.c` with a row for each look (its name, its shaders, its grid). A new look is a new row and its shader.
- The letters are drawn once with a Windows font at the size the screen needs, the way the clock draws its digits.
- `config.ini`: `[model] look=`, a name. An unknown one means Studio. The lock screen's own are `look`, `turn`, `speed`, `brightness` and `breathing` in `[lockscreen]`; one that is missing follows the desktop. Only `saver.c` reads them, and the rows in Settings are the same code for both tabs.

**Measured in the drafts** (Intel, 1920×1080, the moving test robot, about 13 ms without a look): Dots about +6 ms the new way. The others still the first way: Letters about +8, Pencil about +7, Pixels about +5.

**Measured when built** (the same robot and size): on Intel at full load Studio takes 12 to 14 ms a frame, Dots, Letters and Pixels about 14 to 15, Pencil about 16. On the RTX A3000 the difference is lost in the noise (4.5 to 4.8 ms). Memory: about 26 MB more, Pencil about 34. The speed guard took this robot to 30 frames a second on Intel, also in Studio (until 2026-12-28).

**Checks planned** (what was and wasn't done: STATUS.md): each look standing still and moving, looked at up close at 1920×1080 and 4K; cost on both chips; memory with and without a look; changing the look while it runs; two screens of different sizes; the lock screen with settings other than the desktop's, with none of its own, and with *Same as desktop*; `tools\stage\check.js` still passes, and Studio's pictures are the same as before.

**Not in this step:** the room's colour, a look for each model, settings for dot size. Linux comes in step 7.
