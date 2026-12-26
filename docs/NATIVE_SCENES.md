# Plan: playing Steam scenes in C

Started 2026-12-25 (the user's decision, after the trial in FINDINGS.md, "A Steam scene played in C"). This page says how the scene player moves from the browser to C, in which order, and how far it is.

**Finished 2026-12-26:** the browser player is gone (part 12, at the end). What follows was written on the way there; the "browser player" in it and in the code's comments is the one that was removed (last in commit 3a331c4).

## Why

Today a scene plays in a browser helper: 7 programs, 36 to 61 MB of memory, 138 MB of card memory and about 100 ms of processor time a second for one simple scene. The same scene in C: one program, 18 MB, 83 MB, 14 ms, and the same picture. The user's rule: every millisecond, frame, megabyte and percent counts, as long as the wallpaper keeps its original look.

These numbers come from a trial that knows one scene. They are what we aim for, not what is promised. Each part below is measured again.

## Rules for the move

- **Nothing gets worse on the way.** The browser player stays. livewall asks the C player first; if a scene needs anything it can't do yet, the browser player shows it, as today. A scene moves over only when it looks the same.
- **Same look, proven.** Each scene is drawn by both players at the same fixed clock and compared (the trial reached 3 of 255 at most). A scene that differs more stays in the browser until the reason is found.
- **One set of rules.** The browser player is the reference while both exist. A fix in one is made in the other in the same piece of work.
- **Shared by Windows and Linux.** Reading files, preparing shaders, particles, layers and scripts are plain C in `src/native/`, without Windows or Linux calls. Only drawing, windows, sound and fonts differ.
- **Locked down.** Scenes come from strangers. Everything that reads them runs in a helper without network or access to files (`sandbox.c`), like videos and 3D models. Every size and offset in a file is checked.
- **Tests one at a time**, never while the PC is warm or Unreal is open (`ok.ps1` stops them).

## What the scenes need

Counted in the 61 packed Steam scenes on the user's PC. How many scenes need each: effects 51, particles 41, their own settings 39, music 38, scripts 34, sound 30, layers made of other layers 29, jointed figures 29, text 28, keyframe animations 18, layers inside layers 18, depth with the mouse 15, bloom 14, blend modes 13, the playing song 12, HDR 7, lights 7, camera shake 6, 3D 6.

How many scenes can play in C once each group is there, all earlier ones included:

| Group | Scenes |
|---|---|
| Pictures, effects, particles, own settings, sound, bloom, keyframe animations | 11 |
| + music, HDR, lights | 16 |
| + jointed figures | 24 |
| + scripts, text, the playing song | 55 |
| + 3D | 61 |

Scripts are the big step. Text alone unlocks nothing, because scenes with text have scripts too.

## The parts

Each part ends with something that can be checked, and each can be the last one: what is done by then stays useful.

1. **Reading the files.** The package (`scene.pkg`), its JSON (with the mistakes Wallpaper Engine puts up with) and its textures. *Done when:* every file of the 61 scenes reads the same as in the browser player, and damaged files are refused without a crash.
2. **Preparing the shaders.** Includes, options (`[COMBO]`), names and types put right (now in `player.js`), then written in Direct3D's language. The C code goes there straight from Wallpaper Engine's text, as its own program does, not by way of the browser's version: most of the browser player's repairs only imitate how freely Direct3D mixes kinds of numbers. **Linux needs those repairs** (OpenGL ES is strict), so part 6 adds a step that writes the conversions out. Compiled shaders are kept on disk (with part 3, when something uses them). *Done when:* all programs of the 61 scenes give the same numbers in both.
3. **Layers and effects.** Drawing into textures, effects one after another, blend modes, layers in layers, layers made of other layers, mouse depth, camera shake, bloom, keyframe animations, the scene's settings. Effects that stand still are kept, as today. *Done when:* scenes without particles match in picture.
4. **Particles.** All starting rules, movements, trails and child systems, moved over from `particles.js`. *Done when:* the particles stand in the same places (the numbers compared, not only pictures).
5. **In livewall on Windows.** The locked-down helper draws into a shared texture, the engine shows it, as with videos. Pause, brightness, frame cap, per screen, snapshots, sound and music. Then memory, processor time, card memory, frames (the slowest ones too, not only the average) and start time are measured beside the browser player. **First release: about 16 scenes play in C.**
6. **Linux.** The same C, drawing with OpenGL ES. The same scenes.
7. **Jointed figures** (`.mdl` puppets). 24 scenes. *Done when:* every bone stands in the same place (numbers), and the pictures match.
8. **Scripts and text.** A small script engine built in. Candidates: QuickJS and QuickJS-ng (nearly all of today's JavaScript); MicroQuickJS is smaller, but only knows an older, smaller JavaScript, so the scenes' scripts have to be checked against it first. Before choosing: size, memory with a real scene's scripts, speed and licence are measured for each. Text with FreeType, which the browser player uses already. 55 scenes.
9. **3D scenes and models, and the rest.** All 61.
10. **Without the browser.** When nothing needs it any more, the browser player goes, and with it the packed player inside livewall.exe. Web page wallpapers keep the browser helper.

## Risks, said plainly

- **Scripts may take back much of the saving.** They didn't (part 8): 0.6 to 4.6 MB a scene.
- **livewall.exe grows** while both players are in it (limit in the build: 2400 KB since part 10). Measured with each part; the limit is raised only by what is needed.
- **Heavy scenes gain less in graphics work.** The same picture costs the card about the same. The gain is in memory and processor time.
- **Two players to keep in step** until part 10. That is the price of never breaking a scene.
- Scenes of other people may use things none of the 61 do. The C player must notice that and hand the scene over.

## Progress

| Part | State |
|---|---|
| 1 Reading the files | done 2026-12-25: `src/native/` (`pkg.c`, `json.c`, `tex.c`), checked with `tools\native\check.ps1`: all files of the 61 scenes read the same as in the browser player, damaged copies never read or write outside their buffer. Not in livewall.exe yet: nothing uses it until part 3 |
| 2 Preparing the shaders | done for Direct3D 2026-12-25: `prep.c` (includes, `#if`, `#define`) and `shader.c` (options, settings, HLSL), checked with `tools\native\shaders.ps1`: all 1,144 shader and option pairs of the 61 scenes are prepared, the 1,129 without lights compile and give the same numbers as the browser player's. Still open: the 15 pairs with lights (their light code is written in by the player; it comes with the lights), keeping compiled shaders on disk (part 3), Linux (part 6) |
| 3 Layers and effects | done for Direct3D 2026-12-25: `scene.c` (the scene, the camera, places), `layers.c` (drawing, effects, groups, bloom), `material.c`, `values.c` (settings), `anim.c` (keyframes), `base.c`, with everything that touches the graphics card behind `gfx.h` (`gfx_d3d11.c`). Compared with `tools\native\scenes.ps1`: 32 flat scenes, with what comes later taken out of both players, at 4 s on the same card: 25 identical, 7 at most 2 of 255 apart. Compiled shaders can be kept between runs. Still open: see below |
| 4 Particles | done for Direct3D 2026-12-25: `particles.c` (rules, trails, child systems) and `shapes.h` (the ready-made particle pictures, written by `tools\native\shapes.js`). The numbers of every particle compared with `particles.js` in the 41 scenes that have some: the same counts, at most 3e-8 apart. Rules no scene here uses are compared in made-up scenes (`tools\native\partscenes.js`). Pictures of 11 scenes: at most 2 of 255 apart. Still open: see below |
| 5 In livewall on Windows | done 2026-12-25, not released: 17 of the 61 scenes play in C (`src_scene.c`, `scenehelp.c`, `sound.c`), the rest in the browser player. Numbers in FINDINGS.md. Still open: see below |
| 6 Linux | done 2026-12-25, not released: the same 17 scenes play in C with OpenGL ES 3 (`glsl.c`, `gfx_gles.c`; `linux/scene.c`, `linux/scenehelp.c`), the rest in the browser player. All 17 pictures compared with Windows' on the same card: 16 at most 4 of 255 apart, one with about 140 scattered points up to 18. Numbers in FINDINGS.md. Still open: see below |
| 7 Jointed figures | done 2026-12-25, not released, on Windows and Linux: 24 of the 61 scenes play in C (`figure.c`; meshes in `gfx_d3d11.c` and `gfx_gles.c`). Bones, layered animations, limbs that reach for a point, blend shapes, settings that change an animation while it plays. All 62 figures of the 61 scenes compared by their numbers with `tools\native\figcheck.js`. Live: 3 to 4 MB in memory instead of 105 to 122, a fifth to two fifths of the processor time. Numbers in FINDINGS.md. Still open: see below |
| 8 Scripts and text | done 2026-12-26, not released, on Windows and Linux: **51 of the 62 scenes play in C** (with 24 before; the plan counted 61, one more turned up in the last check). `script.c` runs the browser player's own rules (`src/scene/scripts.js`, `values.js`) in QuickJS with `host.js` around them; `text.c` draws text with FreeType. Both are built in from `third_party/`. 28 flat scenes compared with the browser player at 4 s: 27 at most 2 of 255 apart (19 exactly the same), the last differs at the edges of shadowed letters. Numbers in FINDINGS.md. Still open: see below |
| 9 3D scenes, lights and videos | done 2026-12-26, not released, on Windows and Linux: **all 62 scenes on this PC open in C on Windows**; the 11 this part adds were drawn on Linux too. `light.c` (four kinds of light, their shadows, fog), `model.c` (3D models, reflections, the 3D camera), `video.c` with `clip_mf.c` (Windows' decoder) and `clip_mpv.c` (mpv), and layers a script makes while the scene plays. Compared with the browser player at 1280x720: at most 0.01% of the picture more than 3 of 255 apart, where both show the same video frame. Numbers in FINDINGS.md. Still open: see below |
| 10 Against Wallpaper Engine | done 2026-12-26, not released, on Windows and Linux: drawing order, sound bands, ropes, facing, glitter, rain. See below. The browser player stayed as the backup until part 12 |
| 11 The playing song | done 2026-12-26, not released, on Windows and Linux. See below |
| 12 Without the browser | done 2026-12-26, not released, on Windows and Linux. See below |

**Part 9, not checked or not there:** a real Linux PC, and Linux live on a desktop (memory and speed there); scenes with videos for more than a few minutes; four of the 11 scenes were measured live, the others only drawn; a video with sound (videos in scenes are silent, as before); a video Windows' decoder refuses and mpv plays goes to the browser player on Windows only; more than 200 layers made by a script (then the scene goes to the browser player); 3662790108 needs 41 ms a frame on the Intel chip, so about 25 frames a second at most, there; two error messages of its scripts were not compared with the browser player's; Wallpaper Engine itself again.

**Part 8, not checked or not there:** the real mouse on the desktop (clicks were checked by giving the player the button; dragging and the press held on X11 and Wayland only compile); the *Show what's playing* switch both ways, live; what scripts store, live; two screens; hours of play; Linux pictures of 14 of the scenes; Linux live on a desktop; damaged copies of one scene whose start takes longer than the test; Wallpaper Engine itself again. (New layers, video textures, lights and 3D came with part 9.) A font with a "use typographic height" mark was not measured in Wallpaper Engine; fonts with adjustable weight are always drawn in their plain shape.

**Part 7, not checked or not there:** hours of play; pictures of the other 14 scenes on Linux; scripts that steer an animation (part 8); figures lit by lights; Wallpaper Engine itself again. The C player hands these over to the browser player, and none of the 61 scenes has one: a figure of several meshes, a limb that stretches (`ikse`), an animation with a block of its own (flag 1), more than 16 blend shapes, blend shapes led by a bone. Two blend-shape animations at once were never seen in Wallpaper Engine, so how they mix is a guess in both players.

**Part 6, not checked or not there:** a real Linux PC, so frames shared on the graphics card (WSL's drivers can't share between programs; there the frames go through shared memory) and AMD, Intel and NVIDIA's own Linux drivers; kept shaders on a real card (checked with Mesa's software driver); a scene moving to music that really plays; the mouse over a scene; *Ultra* live; 4K; more than half a minute of play; KDE. A graphics driver that hangs leaves the last frame on the screen for a minute, then the browser player takes over (since part 7). Choosing a scene still asks for WebKitGTK, although 17 wouldn't need it: which ones is only known after reading them. A scene that uses what `glsl.c` doesn't know goes to the browser player.

**Part 5, not checked or not there:** a scene moving to music that really plays (the arithmetic was compared, 3,000 made-up frames, no difference; listening starts); two screens and a wallpaper of its own on each; the graphics card being reset or changed while a scene plays; the *Ultra* switch and a setting that chooses a picture, live; the mouse on the desktop; 4K; longer than three and a half minutes. A scene that is a plain folder without a package goes to the browser player. The screen saver and the sign-in picture don't show scenes, as before.

**Part 4, not checked or not there:** pictures of the other 30 scenes with particles; particles hitting a 3D model or figure (`collisionmodel`: the C player says it can't; no scene here uses it); particles that follow music (3 scenes) with sound playing, compared only in silence; Wallpaper Engine itself; long running.

**Part 3, not checked or not there:** the other 24 flat scenes; the picture of the playing song (7 of the 32 use it) and video textures; more than about 10 seconds of play. The C player says by itself what it can't show (`scene_cannot`), and the browser player is to show those scenes.

### Part 10 (2026-12-26): done on Windows and Linux, not released

Compared with Wallpaper Engine 2.9.0.74 itself; the rules are in FINDINGS.md ("Scenes against Wallpaper Engine again").

**In both players now:**
- The drawing order: a layer is drawn with its own material first, then its effects run on that picture. The layer's colour, opacity and brightness reach a shader only as `g_Color4`; the older picture shaders don't read it, so there those three do nothing.
- The last effect is drawn straight onto the scene.
- The two faults reported in 3554354268: the line of light behind the mouse, and the text in the top right corner that came in and went out much too fast (its script shows the sound bands, and ours were wrong).
- Which way sprites and ropes face (`orientation`, `axis`, flag 1), effects' work pictures with a size of their own, Arial for a missing font, rain, lightning and sickle as lines instead of soft spots.
- About 110 more of the shared pictures scenes expect, drawn by livewall itself, and the missing shaders and small materials.

**Measured:**
- Four test copies of the beach sample against Wallpaper Engine: 0.08, 0.15, 0.16 and 0.16 of 255 apart on average.
- Whole scenes against Wallpaper Engine, with its own difference between two runs behind: Dino Run 1.8 (2.6), 3521337568 0.9 (0.8), 3402234131 9.0 (12.3), 1444077782 before the rain was fixed 8.2 (7.4), 3491889918 5.2 (2.6: its font is a stand-in).
- Facing: ten kinds of layer, flat and in 3D, and two ropes: the same as in Wallpaper Engine, by eye.
- All 62 installed scenes open in the C player (one of the old `gifscene.pkg` kind) **while *Show what's playing* is off. With it on, 12 of them went to the browser player** until part 11: 2134765860, 2370927443, 2902406982, 2938612768, 3078285611, 3122339805, 3151551777, 3358993827, 3554354268, 3601699317, 3662790108, 3757825891. Every number about the C player here and in parts 5 to 9 was measured with it off.
- The two players against each other at 4 s, 24 scenes that the last changes touch: at most 2 of 255 apart, except the edges of Chinese letters in 2734266359 (known since part 8), a few points of 2854680269 (17) and Dino Run's coin (a quirk of the browser player's test mode).
- Linux against Windows on the same card: 13 of those scenes at most 2 of 255 apart.
- Old against new C pictures of 68 scenes: only what these changes explain.
- Live, 30 frames a second on the RTX A3000, about 10 s, once each (Wallpaper Engine in a window of about the same size, with an earlier scene perhaps still in its memory):

| Scene | Player | In memory | Card memory | Processor, a second | Card busy |
|---|---|---|---|---|---|
| 3554354268 | livewall, C | 14.7 MB | 719 MB | 51 ms | 36% |
| | Wallpaper Engine | 182.1 MB | 1,222 MB | 30 ms | 31% |
| 1444077782 | livewall, C | 7.5 MB | 348 MB | 35 ms | 35% |
| | Wallpaper Engine | 637.9 MB | 1,219 MB | 53 ms | 30% |

**Not checked:** the line of light with the real mouse on the desktop; real music with the new sound bands on Linux; lit and reflecting layers and jointed figures with colour, opacity or brightness (they keep the old order: not measured); a real Linux PC; 4K; hours of play; `collisionmodel` and `colormode`, which no installed Workshop scene uses.

**A scene's own sounds** came after part 11 (2026-12-26): `noise.c` and `voice.h`, on Windows and Linux, off to start with. Checks in STATUS.md, numbers in FINDINGS.md.

### Part 11 (2026-12-26): the playing song, done on Windows and Linux, not released

All 62 installed scenes now play in C with *Show what's playing* on too: the twelve listed in part 10 showed the song in the browser player only.

- **In the scene:** `src/native/song.c` decodes the cover (inside the sandbox), keeps the one before for scenes that fade between them, works out its colours like the browser player, and tells the scripts. Without a cover, or with a damaged one or one over 4096 points wide or high, the scene's own picture stays.
- **Windows:** the engine reads the song (`nowplaying.c`), only for a scene that shows it, while it plays and the switch is on.
- **Linux:** a small program beside the engine, `livewall-playing`, reads it, because that takes GLib. If it is missing, the scene plays without a song.

**Measured:**
- The two players against each other with a pretend song, all 12 scenes at 3.5 s, after a change of song: nine at most 1 of 255 apart, 3358993827 at most 6 and 2370927443 at most 11, and 3662790108 at most 33, each in a few points only (that one also without a song).
- Live on Windows, 3554354268 with a pretend player: title, album, cover and its colours, then the next song's. 18.0 MB in memory for both programs, processor 56 ms a second.
- Reading the song costs the engine about 0.8 MB of private memory without a player and 1.6 MB with one. A cover takes 3 to 6 ms once per song, 18 at most.
- Live on Linux (WSL, Sway, two screens of different size), 3554354268 with a pretend player: title, album, length, cover and its colours, then the next song's; the reader ends while livewall is paused and starts again after; a cut-off cover leaves the scene's own picture; nothing is left running after quitting.
- Damaged covers (cut off, not a picture, empty, 5000 wide, missing), one after another in one scene on Windows: it plays on.
- The browser player still gets the song after its code was shared: a test web page showed title, state, cover and colours on Windows and, with software drawing, on Linux. With the card's driver in WSL the page's own process stops each time: WebKit's sandbox, only in WSL (FINDINGS.md, "Web pages and WSL's graphics card").
- Without `livewall-playing` the scene plays on without a song, and the log says so.

**Confirmed by the user on their own desktop (2026-12-26):** the song shows, and the wallpaper is smooth.

**Not checked:** pausing with a song on Windows; two screens with different scenes that show the song; a real Linux PC; hours of play.

**Then:** what Wallpaper Engine 2.9 (10 December 2026) added and neither player has: paths that layers, text and particles follow; state machines, blended animations and root motion for figures; ambient occlusion, soft shadows and light beams in 3D; new blend modes; soft particles; more script commands. The update of 20 December (2.9.74) replaced programs only.

### Part 12 (2026-12-26): without the browser, done on Windows and Linux, not released

The user agreed on one condition: nothing that works today may stop working. So the C player first learned what only the browser player showed, both were compared on it, and then the browser player was removed.

- **Scenes that are a plain folder** without a package (Wallpaper Engine's own samples) are read into a package in memory (`scenefold.c`).
- **Older graphics cards:** Direct3D feature levels 10.1 and 10.0, as the browser player had.
- **Rare extras are left out, not a reason to give up:** the rest of the scene plays and the log names them: a camera's own shots, colour tables, limbs that stretch, more than 16 blend shapes at once, particles that bounce off a 3D model. The browser player showed none of these either.
- **A helper that stops** is started once more; then Aurora shows.

**Checked before the removal:** Wallpaper Engine's 14 sample scenes with both players on Windows: the same (one shows a clock, so differs by the time); all 14 drawn on Linux too. 17 damaged copies: 16 the same, one better in C. Feature levels 10.1 and 10.0, asked for on the RTX A3000: one scene the same at both, three more at 10.1. The helper stopped by hand twice: back after the first, Aurora after the second.

**Checked after it:** on Windows four scenes, a live web page, the Settings window and the text of *Report it*; on Linux two scenes, a damaged one and a web page; damaged copies of four scenes under the memory checker.

**What it saves:** livewall.exe 2.42 → 2.19 MB, `livewall-web` 1.9 → 0.13 MB, about 120 MB of the browser's files on the disk (removed when the new version installs itself), and one set of rules instead of two.

**Known limits:** Windows "N" editions without Microsoft's Media Feature Pack don't show a video inside a scene (the browser brought its own decoder). A script that asks whether a sound has ended while *Play its sound* is off is told that it still plays, because how long the file lasts isn't known then. None of the 62 scenes asks.

**Not checked:** a real old graphics card; a Windows N edition; giving up live on Linux; the Linux Settings window after the change; `tools\scenetest` against Wallpaper Engine itself.
