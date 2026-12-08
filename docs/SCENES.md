# Plan: playing Wallpaper Engine scenes

Status: plan only (2026-12-08). Nothing here is built yet.

## Why

Wallpaper Engine's Workshop holds over a million wallpapers, and many of the best are *scenes*. Today livewall takes only its video and web page wallpapers and says no to scenes. A player for scenes would let people move to livewall without leaving their wallpapers behind.

It is a long job. The plan is built so that each step ends in something that can be checked, and so that it can be stopped early if it isn't working (see "When to stop").

## Rules for this work

- **Our own code, from public facts.** We write the player from Wallpaper Engine's public documentation ([shaders](https://docs.wallpaperengine.io/en/scene/shader/overview.html), [shader syntax](https://docs.wallpaperengine.io/en/scene/shader/syntax.html), [SceneScript](https://docs.wallpaperengine.io/en/scene/scenescript/reference.html)), from the scene files themselves, and from watching what a scene looks like.
- **We don't decompile Wallpaper Engine,** and we don't copy its built-in shaders or effects into livewall or this repo. Its license terms haven't been checked; nothing in this plan needs them.
- **No code from linux-wallpaperengine or its ports** (GPL-3.0; livewall is MIT). Reading their docs for facts is fine.
- **Built-in effects come from the user's own copy of Wallpaper Engine.** Many scenes use effects that ship with Wallpaper Engine, not with the scene (29 of 185 files in the scene we looked at, see FINDINGS.md). livewall finds the user's Steam install and reads its `assets` folder at run time, the way linux-wallpaperengine does. Nothing is copied. Without it, livewall offers only scenes that don't need it, plus the few simplest pieces we write ourselves (drawing a picture, tint, opacity).
- **Test scenes stay out of the repo.** They are other people's work.

## Where it runs: the web page helper first

A scene is drawn with WebGL 2 in livewall's existing web page helper (WebView2, `web.c`), as a page that ships with livewall. Two facts decide it:

1. Wallpaper Engine's shaders are written for GLSL ES 3.00 already (its docs: shaders must run on DirectX 11 *and* OpenGL ES, and its macros map to both). WebGL 2 is GLSL ES 3.00. Drawing natively with Direct3D 11 would mean translating every shader to HLSL at run time, which needs a shader translator far bigger than livewall.
2. Half the layers in the scene we looked at (33 of 64) run scripts (SceneScript is JavaScript). The browser runs them as they are.

The cost: a web page wallpaper uses about 100 MB of memory today (FINDINGS.md), against about 3 MB for livewall's own. A scene player in the helper will be at least that. This is measured at every step, and a native player is reconsidered only once real numbers show where the memory goes.

The player itself (JavaScript) is kept in livewall.exe as a resource and handed to the helper; the CI size limit (300 KB) will have to be raised for it, by the measured size, and the engine never loads it.

## Steps

Each step ends with screenshots of real scenes beside Wallpaper Engine's own `preview.gif`, and memory and CPU measured the same way as for web pages. A scene's picture is taken with WebView2's `CapturePreview` (PrintWindow can't see WebView2).

0. **A test set.** Needs Wallpaper Engine installed on the test PC, as the reference for accuracy. 30 or so real scenes of different kinds (a still picture with effects, particles, text and clock, audio, 3D models, scripts), from the user's own Steam Workshop folder, used only on this PC. Extend the reader from FINDINGS.md to count what features each uses and how many need the `assets` folder. The order of the steps below is checked against that count.
1. **Pictures in place.** Read `scene.pkg`, the textures (a whole PNG/JPEG inside, or raw R8, RG88, RGBA, DXT1/3/5, possibly LZ4-packed), `scene.json`, models and materials. Draw every picture layer with its position, size, rotation, colour, opacity, blend mode and order, with the scene's camera. Check: the still parts match the preview.
2. **Effects.** The shader pipeline: `#include`, combos (`[COMBO]`), the macros from the docs, uniforms with their defaults, multi-pass effects, render targets (`_rt_*`), effects stacked on a layer. Load built-in effects from the user's `assets` folder; write our own for the simplest ones. Check: the scenes in the test set whose layers are only pictures and effects look like their previews.
3. **Particles.** Emitters, initialisers, operators, renderers (sprites, ropes), as described in each scene's particle files.
4. **Scripts.** SceneScript, in order of use in the test set: `update()`, time, `thisLayer` position/scale/rotation/opacity/visible, text layers (clock, date), user properties, `input` (mouse), `shared`. Scripts run inside the browser's sandbox, offline, like web page wallpapers.
5. **The rest.** Sound and audio-reactive scripts (the helper is muted today: a setting to allow it), the scene's own settings in Settings' *Customize* panel (it already does this for web pages from `project.json`), mouse parallax, bloom and HDR, 3D models.
6. **In livewall.** Import takes scenes (a scene is no longer refused when the player can show it, and refused with a clear reason when it can't), pause and brightness work as for web pages, `-snapshot` and `-check` take scenes, the README says what works.

Not planned: the app dock's buttons that start programs (livewall never starts programs from a wallpaper), and scenes made for Wallpaper Engine's mobile app only.

## Accuracy: how close to Wallpaper Engine

"Looks right" is measured, not guessed.

**The reference is Wallpaper Engine itself, on the same PC.** Each test scene is shown by Wallpaper Engine and by livewall at the same screen size, and both are captured. The `preview.gif` in a package is too small and too short to compare against. Moving scenes are compared paused at the same moment where both apps allow it, otherwise frame by frame by eye and as a short video side by side.

**Scored three ways:**
- the still parts (layout, colours, blend modes, effects with no time in them), by a picture comparison score (SSIM) over the whole frame and per layer region, with a bar to pass set from the first results;
- moving parts (effects over time, particles, scripts), by eye against a video of Wallpaper Engine, with a short note per scene: same, close, wrong;
- what is missing: every feature the player skips is logged, so a scene that "looks right" with something quietly missing is caught.

**Where it can be exact, and where it can't:**
- Effects loaded from the user's own `assets` folder run Wallpaper Engine's own shader source, the same code its mobile app runs on OpenGL ES, so they can match closely. The few we write ourselves are checked against the same effect from the `assets` folder.
- WebGL in WebView2 runs on Direct3D 11 underneath (through ANGLE), the same as Wallpaper Engine on Windows, but small differences in rounding, texture filtering and mipmaps can show at the edges.
- Particles use random numbers: they can match in look and motion but never dot for dot.
- Text is drawn by the browser, not by Wallpaper Engine's text renderer, so letters may differ slightly in weight and spacing.
- Scripts depend on the API matching. Each SceneScript function we add is checked against the docs and against a scene that uses it.

The results go into a table in this file (scene, features, score, verdict), kept up to date at each step. The point to stop below uses it.

## When to stop

After step 2, count how many scenes in the test set pass (see Accuracy). If it is under half, or the player uses much more than a web page wallpaper does, stop and keep scenes refused as today. Write down why in FINDINGS.md either way.

## Open questions

- Can the web helper read one big `scene.pkg` in parts (the scene we looked at has a 111 MB song inside), or should import unpack it to `%APPDATA%\livewall\imported` first?
- Which DXT and LZ4 cases need decoding in JavaScript, and which the browser takes as they are?
- Where Steam keeps Wallpaper Engine when it isn't in the main Steam library (`libraryfolders.vdf`).
