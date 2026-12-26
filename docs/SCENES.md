# Plan: playing Wallpaper Engine scenes

**History since 2026-12-26.** This is how the first player, a page in a browser, was made. Scenes are now played by the one in C ([NATIVE_SCENES.md](NATIVE_SCENES.md)); the page and its files were removed. The rules measured here still hold.

Status (2026-12-11): steps 0 to 5 done in `src/scene/`, and step 6 done: livewall imports and plays scenes (see "Step 6 results"). Still open: the items under "Step 6 results" and "Accuracy".

## Why

Wallpaper Engine's Workshop holds over a million wallpapers, and many of the best are *scenes*. Today livewall takes only its video and web page wallpapers and says no to scenes. A player for scenes would let people move to livewall without leaving their wallpapers behind.

It is a long job. The plan is built so that each step ends in something that can be checked, and so that it can be stopped early if it isn't working (see "When to stop").

## Rules for this work

- **Our own code, from public facts.** We write the player from Wallpaper Engine's public documentation ([shaders](https://docs.wallpaperengine.io/en/scene/shader/overview.html), [shader syntax](https://docs.wallpaperengine.io/en/scene/shader/syntax.html), [SceneScript](https://docs.wallpaperengine.io/en/scene/scenescript/reference.html)), from the scene files themselves, and from watching what a scene looks like.
- **Facts, and nothing pasted whole.** Taking from Wallpaper Engine is fine, but we never put its files of code (shaders, scripts, effects) into livewall or this repo word for word: our versions are written by us, and lines read the same only where the format forces them (the user's decision, 2026-12-15, which loosened "nothing copied"). Data that no rule could make again is the exception, taken as it is when the user decides so: Wallpaper Engine's random pictures ship in `src/scene/base_random.bin` (BASE_FILES.md). Where the docs and the files leave a question open (a default value, how a setting behaves), we find the answer in this order: its editor's screens, small test scenes played in Wallpaper Engine and measured, and only then the program itself, looked into for that one fact. Each fact goes into FINDINGS.md in our own words, with where it came from, and our code is written from that. (Until 2026-12-08 this rule said we don't look inside Wallpaper Engine at all; it was changed when the docs turned out to give almost no defaults.)
- **linux-wallpaperengine and its ports (GPL-3.0) may be read, never copied** (livewall is MIT). Read their code and docs to learn how something works, then write it ourselves in our own way and words; no code, names of internals or structure is copied over. Each fact learned this way goes into FINDINGS.md with its source, like any other.
- **Built-in pieces come from the user's own copy of Wallpaper Engine.** Most scenes lean on files that ship with Wallpaper Engine, not with the scene: 13 of the 17 in the test set (see "Test set" below). Effects mostly ship inside the scene; what comes from Wallpaper Engine is the basic picture and particle shaders (`genericimage2`, `genericparticle` and the like), the `common*.h` files every shader includes, and a few textures (`util/noise`, `particle/halo`). livewall finds the user's install and reads its `assets` folder at run time, the way linux-wallpaperengine does. Nothing is copied. Without it, livewall offers only scenes that don't need it, plus the few simplest pieces we write ourselves (drawing a picture, tint, opacity).
- **Test scenes stay out of the repo.** They are other people's work.

## Where it runs: the web page helper first

A scene is drawn with WebGL 2 in livewall's existing web page helper (WebView2, `web.c`), as a page that ships with livewall. Two facts decide it:

1. Wallpaper Engine's shaders are written for GLSL ES 3.00 already (its docs: shaders must run on DirectX 11 *and* OpenGL ES, and its macros map to both). WebGL 2 is GLSL ES 3.00. Drawing natively with Direct3D 11 would mean translating every shader to HLSL at run time, which needs a shader translator far bigger than livewall.
2. Half the layers in the scene we looked at (33 of 64) run scripts (SceneScript is JavaScript). The browser runs them as they are.

The cost: a web page wallpaper uses about 100 MB of memory today (FINDINGS.md), against about 3 MB for livewall's own. A scene player in the helper will be at least that. This is measured at every step, and a native player is reconsidered only once real numbers show where the memory goes. (First real numbers, 2026-12-25: a trial in C for one simple scene, FINDINGS.md "A Steam scene played in C".)

**Decided 2026-12-25:** the player moves to C, step by step: [NATIVE_SCENES.md](NATIVE_SCENES.md).

The player itself (JavaScript) is kept in livewall.exe as a resource and handed to the helper; the CI size limit (300 KB) will have to be raised for it, by the measured size, and the engine never loads it.

## Steps

Each step ends with screenshots of real scenes beside Wallpaper Engine's own `preview.gif`, and memory and CPU measured the same way as for web pages. A scene's picture is taken with WebView2's `CapturePreview` (PrintWindow can't see WebView2).

0. **A test set.** Done in part (2026-12-08), see "Test set" below: 17 real scenes instead of 30, because the test PC has no Steam Workshop folder. More real scenes are needed before step 2's stop check means much.
1. **Pictures in place.** First version done (2026-12-08), see "Step 1 results". Read `scene.pkg`, the textures (a whole PNG/JPEG inside, or raw R8, RG88, RGBA, DXT1/3/5, possibly LZ4-packed), `scene.json`, models and materials. Draw every picture layer with its position, size, rotation, colour, opacity, blend mode and order, with the scene's camera. Check: the still parts match the preview.
2. **Effects.** First version done (2026-12-08), see "Step 2 results". The shader pipeline: `#include`, combos (`[COMBO]`), the macros from the docs, uniforms with their defaults, multi-pass effects, render targets (`_rt_*`), effects stacked on a layer. Load built-in effects from the user's `assets` folder; write our own for the simplest ones. Check: the scenes in the test set whose layers are only pictures and effects look like their previews.
3. **Particles.** First version done (2026-12-08), see "Step 3 results". Emitters, initialisers, operators, renderers (sprites, ropes), as described in each scene's particle files.
4. **Scripts.** First version done (2026-12-09), see "Step 4 results". SceneScript, in order of use in the test set: `update()`, time, `thisLayer` position/scale/rotation/opacity/visible, text layers (clock, date), user properties, `input` (mouse), `shared`. Scripts run inside the browser's sandbox, offline, like web page wallpapers.
5. **The rest.** First version done in part (2026-12-09), see "Step 5 results": sound layers, settings changed while running, standard bloom and camera shake. 3D models followed (2026-12-09), see "3D model results". Audio input and Ultra (HDR bloom) followed the same day. Still open from steps 1–5 (the user asked for all of it before step 6, 2026-12-09): the list in "Open before step 6" below. The plan as written: sound and audio-reactive scripts (the helper is muted today: a setting to allow it), the scene's own settings in Settings' *Customize* panel (it already does this for web pages from `project.json`), mouse parallax, bloom and HDR, 3D models.
6. **In livewall.** Import takes scenes (a scene is no longer refused when the player can show it, and refused with a clear reason when it can't), pause and brightness work as for web pages, `-snapshot` and `-check` take scenes, the README says what works.

Not planned: the app dock's buttons that start programs (livewall never starts programs from a wallpaper), and scenes made for Wallpaper Engine's mobile app only.

## Test set (step 0, 2026-12-08)

The reference is a Wallpaper Engine 2.8.42 install on the test PC, without Steam, so there is no Workshop folder. The test set is what that install ships plus one downloaded scene:

- **16 real scenes** in `projects\defaultprojects` (made by Wallpaper Engine's authors as showcases);
- **1 Workshop scene**, "Stellar Silence" (the zip looked at in FINDINGS.md);
- **for single features, not counted as scenes:** 48 small particle scenes in `assets\scenes\particleelementpreviews` and a preview scene for each of 46 built-in effects in `assets\effects\*`. They are good for checking one particle part or one effect at a time.

The install also has 2 web page and 1 program wallpaper (not scenes) and 13 folders of particle presets (pieces for the editor, not wallpapers).

What each scene uses, counted by a reader that only reads the files (layers by kind; fx = effects on layers; scr = scripts; props = the scene's own settings; assets = needs files from Wallpaper Engine's `assets` folder):

| Scene | Layers | Pictures | Particles | 3D | Text | Sound | fx | scr | props | Bloom | Audio | assets |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| arsenal | 3 | | | 1 (+2 lights) | | | | | 1 | yes | | yes |
| audiophile | 4 | | | 4 | | | | | 1 | | yes | |
| beach | 3 | 3 | | | | | | | 1 | | | yes |
| deep_space | 2 | 2 | | | | | | | 1 | | | yes |
| demon_core | 4 | | 1 | 2 (+1 light) | | | | | 2 | yes | yes | yes |
| dino_run | 36 | 32 | | | 2 | 2 | 22 | 3 | 6 | | | yes |
| dna_fragment | 6 | | 1 | 5 | | | | | 2 | yes | | yes |
| eagleflag | 1 | 1 | | | | | | | 3 | | | yes |
| fantasticcar | 4 | | | 4 | | | | | 4 | yes | | |
| neon_sunset | 5 | 2 | 1 | 2 | | | 1 | | 11 | yes | yes | yes |
| razer_bedroom | 18 | 18 | | | | | 15 | 6 | 2 | yes | yes | yes |
| razer_vortex | 3 | 3 | | | | | 3 | 3 | 5 | | | yes |
| retro | 3 | 2 | | 1 | | | | | 2 | | | |
| ricepod | 8 | | 1 | 6 | | | | | 1 | yes | | yes |
| shimmering_particles | 5 | 1 | 4 | | | | | 1 | 6 | yes | | yes |
| techno | 4 | | | 4 | | | | | 2 | | yes | |
| Stellar Silence (Workshop) | 64 | 45 | 5 | | 3 | 2 | 91 | 60 | 137 | yes | yes | yes |

Across the 17:
- **Pictures with effects** are the core: 10 scenes have picture layers. The effects used: tint (3 scenes), scroll (2), and once each pulse, godrays, filmgrain, opacity, shake, foliage sway, water flow, water ripple, blend, precise blur, fisheye, spin, transform, bloom, plus 4 made by Workshop authors. Their shaders came inside the scene every time.
- **Particles** in 6 scenes, using a small common core: random size, speed, lifetime and colour at birth; movement and fade-out; sprites. Rarer: trails (2), turbulence, child systems, oscillation.
- **3D models** in 9 of the 16 showcase scenes, none in the Workshop one. They are `.mdl` files, Wallpaper Engine's own model format, which no public document describes. The showcases lean on 3D to show it off, so this probably overstates how common 3D is on the Workshop; a bigger Workshop sample is needed to know.
- **Scripts** in 5 scenes. Most used: `applyUserProperties` (4), `Vec3` (3), then `thisLayer`, `thisScene`, `engine`, `input`, `cursor`, `getLayer`, `localStorage` (2 each). Stellar Silence alone has 60.
- **Audio**: 6 scenes react to sound. **Bloom**: 9. Mouse parallax and camera shake: none.
- **Needs the `assets` folder**: 13 of 17, for `genericimage`/`genericimage2`/`genericimage4`, `genericparticle`, `generic`, `flag`, the `common*.h` includes and a few textures.

What this changes in the plan:
- The step order holds for 2D scenes: pictures, then effects, then particles, then scripts.
- Reading the `assets` folder is needed from step 1, not step 2: the plain picture shader itself (`genericimage2`) comes from there.
- 3D (step 5) needs `.mdl` read from the files alone. Until a bigger Workshop sample shows how many scenes use it, it stays last.

## Step 1 results (2026-12-08)

**Tested again 2026-12-10** (FINDINGS.md, "Step 1 tested again"): DXT1 and DXT3 checked against Wallpaper Engine with generated textures, a generated `scene.pkg` draws the same as its loose folder, all 440 textures in the install load except the 28 colour lookup tables (not scene content), and the sRGB flag is shown to change nothing. Every layer of all 17 test scenes is now drawn; the table below is the first day's state.

The player is `src/scene/player.html` and `player.js` (about 330 lines). It is not yet built into livewall.exe or the web helper. It runs as a plain page: `player.html?scene=<folder>/&assets=<assets folder>/`, and `window.sceneReport` lists what it drew and every feature it skipped. Tested in the WebView2-based browser pane, served from 127.0.0.1 by a test-only script.

What it does:
- reads `scene.pkg` and loose scene folders, and falls back to the `assets` folder for files the scene doesn't carry;
- reads every `.tex` file in the install (all 440: RGBA, DXT5, RG88, R8, LZ4-packed, PNG/JPEG inside, colour lookup tables) and uploads all 229 in `assets\materials` with no WebGL errors, DXT through the browser's S3TC support;
- places picture and solid-colour layers with position, size, rotation, scale, colour, opacity, parents and alignment, on the scene's 2D camera, filling the screen;
- follows `visible` and other values bound to the scene's own settings (`{"user": ...}`), including "show when setting X is Y";
- draws layers in order with the material's blending (translucent, additive, none).

Layers whose material uses a shader other than a plain picture (`flowimage`, `swayimage`, `flag`, `retro` and the like) are skipped and logged, not drawn wrongly: they need step 2.

| Scene | Layers drawn | Looks right for step 1? | Waiting on |
|---|---|---|---|
| Stellar Silence | 11 of 64 | yes: background, planet, astronaut and dock in place | blend modes, effects, particles, text, scripts, bloom |
| razer_bedroom | 17 of 18 | yes: matches the preview's layout | tint and scroll effects, blend modes 11 and 12, bloom |
| dino_run | 6 of 36 | yes: the default background set in place (the others are shown by its scripts) | scroll effect, scripts, text, sound |
| razer_vortex | 3 of 3 | placed right, colour wrong (purple, not green) | tint effect |
| beach | 1 of 3 | the still layer only | its own sway and flow shaders |
| deep_space | 1 of 2 | the still layer only | its own flow shader |
| eagleflag | 0 of 1 | nothing to draw yet | its own flag shader |
| retro | 0 of 3 | nothing to draw yet | own shader, 3D model |
| shimmering_particles | 0 of 5 | nothing to draw yet | particles |
| 8 scenes with a 3D camera | 0 | not attempted | 3D models and lights (step 5) |

Learned on the way:
- **`preview.gif` doesn't always show the default.** Stellar Silence's preview shows its black hole; its default "Type" setting is Earth, which is what livewall draws. More reason to compare with Wallpaper Engine itself.
- **Older scenes give the layer size in the model file** (`"width"`, `"height"`), not on the layer.
- Not yet compared with Wallpaper Engine running on this PC, only by eye with the previews. No memory figures yet: they mean something only inside the web helper (step 6).

## Step 2 results (2026-12-08)

**Tested again 2026-12-10** (FINDINGS.md, "Step 2 tested again"): all 44 previews compared with Wallpaper Engine captures. Fixed: layer colour and opacity now go on before the effects (light shafts 21.4 → 0.55, Stellar 10.4 → 2.4), and five engine inputs that read as zero (frame time, the effect-to-screen matrix and its inverse, the older inverse matrix, the parallax cursor), which brought the fluid, x-ray and depth parallax to life. Later the same day: an effect's "unique" buffer is now its own (clouds 3.8 → 0.45), the parallax cursor is held inside the window (depth parallax 21.4 → 0.69), and a layer's HDR brightness goes on after its effects (Razer Bedroom 4.2 → 0.8). 32 previews are now under 1 and 8 more under 2.5. Then: an unsampled screen-copy slot still gives its size (Neon Sunset's sky), and 3D objects keep file order with each model's blended parts after its solid ones, writing no depth (Neon Sunset 3.6 → 1.2, Ricepod 1.37 → 0.09, DNA Fragment 2.14 → 1.89). Open: film grain and shine (random each frame), the fluid and x-ray leftovers, Shimmering Particles' random placement. The depth rule is now confirmed in the program: translucent and additive draws never write depth, for models and particles alike. The order is read from the program too: models keep file order, and each model draws its solid meshes before its see-through ones. The text below is the first day's state.

`player.js` is now about 925 lines. It turns Wallpaper Engine's shaders into WebGL 2 shaders as the scene loads and runs layer materials and effects with their passes and render targets. How the translation works, and the facts it rests on, are in FINDINGS.md, "Wallpaper Engine shaders in WebGL 2".

How it was checked:
- **Shaders:** 45 of the 59 shader pairs in the install's `assets\shaders` compile and link with their default settings. The 14 that don't are 3D (`generic4`, `foliage4`, `fur4`, `chroma4`, shadow casters, `volumetricsfront`), editor-only (`editorpaintbrush`, `puppettexturechannels`, `blur_k3`) or HLSL-only.
- **Effects:** the preview scene of each of the 44 built-in effects in `assets\effects`, drawn at 2 s and looked at by eye. 43 run without shader errors. `shimmer` still fails (a function is given a `vec4` where it takes a `vec2`). `shine` draws black: its preview lights up snow, which is a particle layer (step 3). The rest do what their names say: blur, tint, twirl, skew, perspective, god rays, fire, water ripple, edge detection and so on.
- **Scenes** (frames saved at full size, not compared with Wallpaper Engine itself yet):

| Scene | Now | Still missing |
|---|---|---|
| Stellar Silence | 12 layers with their effects, no shader errors; the Earth is made from layers drawn into each other | particles, text, scripts, sound, bloom, camera shake, two shadow/light buffers |
| beach | all 3 layers, palms sway and the water flows | |
| deep_space | both layers, the galaxy flows; matches the preview | |
| dino_run | 7 layers, god rays on the sun | scripts (they pick the other layer sets), text, sound |
| razer_bedroom | all picture layers with tint, scroll and blend modes | scripts, bloom, sound reaction |
| razer_vortex | 3 layers; the logo colour cycles as in the preview | scripts |
| eagleflag | drawn with its flag shader; the movement isn't checked yet | |
| retro | the stripes, in the user's accent colour | the background, which is a 3D model |

Learned on the way:
- **Effect passes get their quad in two ways.** A shader that uses `g_ModelViewProjectionMatrix` gets a quad in pixels, the size of the layer's picture (skew, perspective and foliage sway move its corners by a share of the picture size). A shader that writes `a_Position` straight out (71 of them) gets a quad from -1 to 1. Giving every pass the -1..1 quad made skew and perspective draw nothing.
- **Older scenes tie a shader value to a scene setting with `"usershadervalues": {"<setting>": "<value name>"}`** on the material pass, and may write `uniform lowp vec3`.
- **A layer can read another layer's finished picture** (`_rt_imageLayerComposite_<id>_a`), even a hidden one. Stellar Silence builds its Earth that way.
- Still only by eye against previews. The side-by-side with Wallpaper Engine running, and memory figures, are open.

## Step 3 results (2026-12-08)

Particles are in `src/scene/particles.js` (about 600 lines), loaded before `player.js`. They are simulated on the CPU and drawn with the scene's own particle shaders through the shaders' path for graphics cards without geometry shaders. WebGL has none: the corners of each particle, or of each trail segment, are worked out in the vertex shader from per-corner data.

What it does:
- **Emitters:** sphere and box, with rate, a first burst, duration, delay, "directions", sign, starting speed, control points and on/off periods.
- **Starting values:** lifetime, size, colour, opacity, velocity, rotation, spin, gusts, position offset, HSV colour and colour list.
- **Operators:** movement (gravity, drag), spin, fade, size/colour/opacity change, the three oscillators, turbulence, vortex, attraction to a control point (the mouse too), speed cap and operator blending.
- **Renderers:** sprite, sprite trail, rope and rope trail. Sprite sheets are read from the texture (frames in sequence or a random frame).
- **Children:** static, follow, birth and death child systems.
- **Per-layer overrides:** count, rate, size, speed, lifetime, opacity, colour and control points.
- **Repeatable frames:** the same seed gives the same particles every run, and the system's "start time" is simulated before the first frame. Wallpaper Engine draws new random values each run; `seed=N` in the player's address picks another run, for comparing many runs against it.

How it was checked, by eye:
- **Single features:** the 48 particle element previews in `assets\scenes\particleelementpreviews` all draw. Vortex drew nothing at first (fixed).
- **Stellar Silence:** blinking and glinting stars, and shooting stars with trails, with the per-layer overrides (rate ×1.2, opacity ×0.5).
- **Shimmering Particles:** soft bokeh in the scene's own colours, from its own particle shader and two colour settings.
- **The shine effect preview:** now has its snow, so its light rays show.
- **Cost:** simulating Stellar's ~640 particles takes about 0.1 ms per frame in the browser pane. Memory not measured.

Added 2026-12-09, decoded from Wallpaper Engine's program (FINDINGS.md, "Particle parts decoded from Wallpaper Engine's program") and checked on its preview scenes: boids, collisions (plane, sphere, bounds, quad, model), the "maintain distance" operators, "reduce movement near control point", remap value and remap initial value, values inherited from events, `vortex_v2`, "map sequence" placement, and the layer image emitter. Model collision uses the model's skeleton, which comes with puppets and the 3D leftovers (step 9). Without a skeleton Wallpaper Engine has nothing to collide with either.

Also added 2026-12-09: lit particles and scaled or turned child systems (FINDINGS.md, "Light kinds, and lit particles" and "Particle child systems"). No particle part is known to be missing now; any that a scene uses is still logged in `sceneReport.missing`.

**The defaults now come from Wallpaper Engine itself** (2026-12-08). The docs don't give them, and the files leave out any value that equals the default (Stellar's shooting star has no emission rate and no box size in its file). They were read from the program, as FINDINGS.md "Wallpaper Engine particle defaults" describes, and sit in one table, `DEFAULTS` in `particles.js`. The biggest changes from the first guesses:
- emitters make 10 particles a second, not 5;
- starting lifetime is 0..1 s, and size is 5..50;
- colour change ends at black;
- turbulence and attraction are stronger.

Stellar and Shimmering Particles look as before, because their files set most values themselves. Still open: how Wallpaper Engine uses some of these values (hue steps, periodic emission), and the exact maths of the oscillators, turbulence and gusts. The docs say what each part does but not the formula. Small test scenes measured in Wallpaper Engine are the next way to settle that.

## Step 4 results (2026-12-09)

Scripts are in `src/scene/scripts.js` (about 600 lines), loaded between `particles.js` and `player.js`. It was written from the public SceneScript docs and their type definitions.

How scripts run:
- A script is a small module bound to one value. `import`/`export` are turned into a plain function made with `new Function`, which gets the API as its arguments. The page's sandbox is the only one; scripts run offline, like web page wallpapers.
- **Values a script can drive:** a layer's origin, scale, angles, visible, alpha, color, brightness and text; an effect's visibility; an effect's shader values; and scene settings.
- **Call order:** `init` runs once after loading, then `applyUserProperties` with all of the scene's settings. `update` runs every frame in scene order. Layers removed by a script go after all updates.
- **Errors:** a function that throws is turned off and listed in `sceneReport.scriptErrors`.

What scripts can use:
- **`engine`:** time and timers, `animate`, `registerAsset`, canvas and screen size. `openUserShortcut` does nothing and returns false; livewall never starts programs.
- **`thisScene`:** find, create, remove and reorder layers. A created layer loads in the background and shows once ready; a created particle system starts at its own time.
- **`thisLayer`:** values, parent and children, effects and their materials.
- **Other objects:** `input` (mouse position and button), `shared`, and `localStorage` (kept per scene, screen or global, in the page's storage).
- **Helpers:** `Vec2`/`Vec3`/`Vec4`, whose methods return new vectors; `WEMath`, `WEColor` and `createScriptProperties`, with the values saved in the scene.
- **Mouse events:** `cursorDown/Up/Click/Move/Enter/Leave` go to the top visible layer under the mouse whose script listens.

What changed in the player:
- Every scene object is now a live node: its transform and visibility are worked out each frame, not once at load.
- Scenes with scripts also load hidden layers and hidden effects, since a script may show them.
- Two additions:
  - **Text layers:** the text is drawn with the scene's font (from the package or `assets/fonts`) into a one-channel texture, at point size × 300 / 72 pixels, and coloured by the scene's own `font` shader.
  - **Sprite sheets on picture layers:** a layer is one frame in size and shows the frame for the current time.
- A shader fix found here: an `int` set from a float, which Direct3D allows, gets `int(...)`. This fixed Stellar's dock mask.

How it was checked, in the browser pane:
- **Dino Run:**
  - The game runs, and a click on the dinosaur makes it jump: the walk sprite hides and the jump sprite rises and falls.
  - Coins are made and removed, and the score and the saved high score count up in the scene's seven-segment font.
  - No script errors.
- **Stellar Silence:** 60 scripts and no errors. The day, date and clock show in the scene's fonts and match the PC's clock. The dock mask now compiles.
- **Razer Bedroom:** the neon sign's colour cycles from its `WEColor.hsv2rgb` script.
- **Razer Vortex and Shimmering Particles:** they run with no errors.
- **The other test scenes** load as before.

Not done yet (logged in `sceneReport.missing`):
- **Sounds:** a script's `play()` is accepted but makes no sound, and audio buffers stay silent (step 5).
- **Text:** outlines, drop shadows, an opaque background and signed-distance-field fonts.
- **Playback control:** layer animations, video textures, and particle control from scripts.
- **Other gaps:**
  - The mouse hit test uses the layer's rectangle, not its transparent parts.
  - Scenes whose file is not named `scene.json` (audiophile, techno, fantasticcar): found since; they drew nothing because they are made of 3D models (see "3D model results").

Open question: whether Wallpaper Engine sends clicks only to the layer under the mouse (as the docs read) or more widely. In Dino Run, only a click on the dinosaur makes it jump.

## Step 5 results (2026-12-09)

What was added (FINDINGS.md "Wallpaper Engine bloom, camera shake and sound layers" has the facts behind each):
- **Sound layers** (`src/scene/sounds.js`, about 100 lines):
  - **Modes:** loop, random (with a random wait of mintime..maxtime between sounds) and single.
  - **Other fields:** the volume, which may be tied to a setting, and "start silent".
  - **Scripts:** `play`, `pause`, `stop` and `isPlaying` from scripts.
  - **Browser rule:** browsers allow sound only after the first click or key press, so a sound that was refused starts then.
  - **Silent pages:** `?sound=0` keeps a page silent, and `?still` is always silent.
- **Settings changed while a scene runs:**
  - The player answers `window.wallpaperPropertyListener.applyUserProperties`, which livewall already uses for web pages.
  - Every value tied to a setting is worked out again: material values, layer values, effect switches, script settings, sound volume and bloom values.
  - Scripts' `applyUserProperties` gets only the settings that changed.
  - Layers and effects hidden by a setting are loaded, so they can be shown.
  - The *Customize* panel itself needs livewall to accept scenes, which is step 6.
- **Standard bloom:**
  - Wallpaper Engine's own four bloom materials, in their order, read from the user's `assets`, with the scene's values each frame. A script can drive them; Shimmering's glow script does.
  - HDR scenes get standard bloom, as Wallpaper Engine shows below its Ultra setting.
- **Camera shake** for flat scenes, with the formula read from the program.
- **The mouse position** is now updated on press and release too. A click without a move used to land where the mouse last moved.

How it was checked, in the browser pane:
- **Dino Run:** a real click plays the jump sound once.
- **Stellar:**
  - Turning three dock switches off in its settings hides three dock icons.
  - The camera circles by up to about 78 of the scene's 2160 units.
  - No errors from its 60 scripts.
- **Razer Vortex**, with bloom turned on by hand: the bright logo brightens (blue 186 → 255) and dark parts stay the same.
- **Shimmering Particles:** its glow setting moves bloom strength from 1 to 2 through its script.
- **All 14 scene test folders:** load with no script or shader errors.

Not done yet:
- **HDR bloom:** built as an **Ultra** option, see "Ultra results".
- **Camera parallax:** no test scene uses it, so there is nothing to check against.
- **Shake in 3D scenes.**
- **Audio input:** done in the player, see "Audio input results".
- **3D models:** done next, see "3D model results".

To check against Wallpaper Engine: Shimmering's standard bloom looks much stronger than its soft preview. Its author probably tuned it with HDR on. The fair comparison is Wallpaper Engine set below Ultra.

## 3D model results (2026-12-09)

What was added (FINDINGS.md "Wallpaper Engine 3D models, cameras and lights" has the facts):
- **Model files** (`src/scene/models.js`, about 220 lines):
  - The `.mdl` layout was read from the test scenes' own files.
  - Each mesh gets its own vertex buffer and material. A file may hold several meshes.
- **The 3D camera:**
  - It takes `eye`, `center` and `up` from the scene file. The defaults, read from the program, are a vertical fov of 50 (clamped to 0.1–179.9), near 0.1 and far 10000.
  - Camera paths play as the program plays them: keyframes on a curve, holds, shots in turn and then from the first.
- **Drawing models:**
  - A depth buffer, used only when a scene has models.
  - Back faces culled as the material says (clockwise is the front, as in Direct3D).
  - Depth test and write as the material says (a missing key means enabled).
  - Models drawn far to near, as the program sorts them; 2D layers keep their place.
  - Full 3D rotation and scale, parents first.
- **Lights:** up to four point lights, plus the scene's ambient and sky light colours.
- **Values tied to settings** reach model materials (Neon Sunset's mountain height).
- **Models in flat scenes** (Retro) draw with the flat camera, in order, without depth.
- **Fixes found on the way:**
  - A full-screen layer whose material has its own shader is drawn even when it only copies what is under it (Neon Sunset's sky).
  - `pow` with a whole-number power compiles (Direct3D allows it).
  - Whole numbers inside an `int(...)` in an array index become decimals when the compiler rejects the line (Audiophile's `[int(x * 16)]`).
  - The shader fixer no longer touches a name after a `.` (Beach's `swayMask.b`).
  - The flat quad always writes into its own buffer. Before, the bloom pass wrote over the last model loaded.

How it was checked, in the browser pane, against each scene's preview:
- **Arsenal:**
  - The pistols, knife and bullet on the wooden floor have their light map, normal map and both lights.
  - The orientation matches the preview.
  - The other winding was also tried: it shows only the insides.
- **Neon Sunset:** the sun with its bars, the sky behind it, and the moving neon grid with its mountains.
- **DNA Fragment:** the turning helix, the glowing curves and the background.
- **Demon Core:** the spiked core inside its fiery sphere, with the camera moving along its path.
- **Fantastic Car:** the red car with its stripes, glass, seats and wheels, on a grey floor.
- **Techno** (version 0023 model files): the glowing hexagon floor, the light rays and the orbits.
- **Audiophile** (older model files, one with two skins): the floor and clouds. Its bars rise with music, which the player doesn't hear yet, so they stay flat.

Second pass, every open point settled from Wallpaper Engine's program (2026-12-09; FINDINGS.md has the addresses and details):
- **Settled and matched:** fov, near and far defaults and the fov clamp; camera path playback (curve, holds, disabled shots, missing timestamps); the rotation order (Rz · Ry · Rx, checked numerically); light colour × intensity and radius; depth state taken from the material only.
- **Fixed after reading the program:**
  - The earlier rule "see-through surfaces don't write depth" was wrong. The program draws models far to near instead, which is what keeps Neon Sunset's sun from hiding the mountains. Checked against its preview.
  - Flat-scene camera shake was ten times too strong (a 0.1 was missed). The same function now also moves 3D cameras (Ricepod).
  - `_alias_lightCookie` is no longer reported: no shader in this version samples it.
- **Added:** layers and particle systems tilted in x or y in flat scenes (Shimmering Particles) now use the full 3D rotation; this was reported as missing before.
- **Added:** the reflection target is also made when a material samples it with nothing reflected (Arsenal's floor), so it holds the clear colour instead of being reported as missing.
- **Added:** mirror reflections. Fantastic Car shows the car and its wheel in the floor under it, as in Wallpaper Engine's render. Audiophile's bars reflect too, but they stay flat without sound.

Still open, none of it used by a test scene:
- **Light kinds other than point.** Any other kind is reported as missing.
- **Light order when a scene has more than four lights** (the program sorts them first).
- **Layer lighting** (`g_LightsColorPremultiplied`): reported when a shader reads it.
- **Keyframe `zoom`:** changes nothing visible in Wallpaper Engine (checked 2026-12-10).
- **Parallax in 3D scenes:** no test scene turns it on.
- **Puppets:** the animation block behind flags bit 1. (Morphs: done 2026-12-13.)
- **`generic4` and the other 3D shaders that don't compile yet** (step 2 results).

Audio input and Ultra are below. Step 5 is not finished: see "Open before step 6".

## Ultra results (2026-12-09)

The user asked for Ultra as a setting, with a warning about its cost.

What the player does (`player.js`, "Ultra: HDR bloom"):
- Off by default, as in Wallpaper Engine. It is turned on with `?ultra=1` or `window.livewallUltra(true)`.
- It changes only scenes marked "hdr" (here Razer Bedroom and Shimmering Particles):
  - Their frame is drawn in floating point.
  - The HDR bloom chain from Wallpaper Engine's own materials replaces the standard one.
  - Layer brightness also reaches newer image materials.
- Every other scene looks and costs the same with it on.

The setting, for step 6:
- A switch in Settings, off by default, saved in config.ini and handed to the player.
- Its label is "Ultra glow for scenes made for it".
- Its warning, shown under it: "Uses noticeably more graphics power and battery. Only changes scenes their authors made for Ultra."
- It comes with the scene support in step 6, so it is never a switch that does nothing.

How it was checked, in the browser pane at 960×540:
- Both scenes draw with no shader errors either way.
- **Razer Bedroom:** the waves reach about 14 × white in the frame, and the picture gets brighter where they glow (mean 20.5 → 23.3 of 255).
- **Shimmering Particles:** the frame reaches about 2 × white, and the picture gets much brighter (mean 95 → 134).
- **Cost:** one frame of drawing, waited for on the graphics card, went 0.40 → 0.59 ms (Razer) and 0.13 → 0.26 ms (Shimmering). At 4K it will be higher; measure it in livewall in step 6.
- **Not checked:** against Wallpaper Engine itself with Ultra on. Shimmering's preview is in different colours (another setting), so it can't be compared directly.

Found and fixed on the way: particle systems with a head start (`starttime`) ran it again every frame. Shimmering ran at about 2 frames a second (FINDINGS "Particle head start").

## Audio input results (2026-12-09)

What the player does now (`src/scene/audio.js`):
- It processes the sound spectrum each frame as Wallpaper Engine does (FINDINGS "Wallpaper Engine HDR bloom and audio input"): per-group gain, smoothing, a speed limit, and silence shown as 0.
- It fills the shader inputs `g_AudioSpectrum16/32/64Left/Right` and the script buffers from `registerAudioBuffers` (left, right, average). The same arrays are kept, so scripts that hold on to them see new values each frame.
- Its input is `window.livewallAudio(values)`: 128 numbers, left 64 then right 64, the same as Wallpaper Engine's capture makes. With nothing fed, everything stays 0.

Decided (user, 2026-12-09):
- Listening to the PC's sound is an opt-in switch in Settings, **off by default**.
- The capture runs in the web page helper process, only while a scene that reacts to sound is showing. The engine stays untouched. It is built in step 6.

How it was checked, in the browser pane:
- **Audiophile,** fed a made-up bump that sweeps across the bands about 60 times a second (no real sound): values settle near 1 where the bump is and 0 elsewhere, and the bars rise. Stopping the feed brings every output to 0 and the bars down.
- **All 20 test scenes** load with no shader, script or load errors, with the audio feed on. The only notes left are HDR bloom in Razer Bedroom and Shimmering Particles.

Not checked yet: against Wallpaper Engine with the same sound playing, since the capture is step 6.

## Open before step 6 (2026-12-09)

Everything below is from steps 1–5 and is finished before step 6 starts.

- [x] Shimmer effect shader compiles (generated overloads for a shorter-vector function).
- [x] Stellar's shadow note was false (texture slots the shader never reads).
- [x] Shaders: 53 of 54 compile with their own defaults, lighting on and off (FINDINGS.md, "Wallpaper Engine's "4" lighting"). `puppettexturechannels` waits for puppets.
- [x] Particles: operators boids, collisions, maintain distance, reduce movement near a control point, remap value / initial value, inherited values, vortex_v2; "map sequence" placement; the layer image emitter (2026-12-09). Model collision waits for skeletons (step 9).
- [x] Particles: lit particles; scaled child systems (2026-12-09). Lit particles needed the light values passed to their draws, and the "4" lighting needed `lpoint` lights, not `point` (FINDINGS.md).
- [x] Particle maths checked against the program: oscillators, turbulence (textbook 3D simplex noise), gusts (1D simplex), hue steps, periodic emission (emitter flag 4), emitter timing, audio response on emitters, gusts, turbulence and vortices, the first vortex, control point attract, fades, the dt2 time step (2026-12-09; FINDINGS.md). Audio response is untested: nothing in the test set uses it.
- [x] Text: outlines, drop shadows, blur, background, distance-field fonts (2026-12-09; FINDINGS.md, "Text: outline, blur, drop shadow and background"). livewall uses a single-channel field, 4 times finer than WE's atlas.
- [x] Particles: the instance colour override's HSV step is traced (FINDINGS.md). It runs only when a script changes a system's colour, so it is part of script particle control below.
- [x] Layer animations (keyframes on any value, read from the program; `animation.js`), video textures (TEXB0004 MP4), script playback control for animations, sprite sheets, videos and particle systems (play, pause, stop, `emitParticles`, the `instance` values), and the particle instance `rate` as the system's speed (2026-12-09; FINDINGS.md, "Step 5"). Checked on a generated video scene and WE's particle previews.
- [x] Script details (2026-12-10; FINDINGS.md): the particle colour re-tint in HSV for systems with their own colour, animation `random` (no visible effect in WE), timeline `events` sent to the layer's scripts as `animationEvent`.
- Not scene content: WE's per-wallpaper colour adjustment (`wec_*`, `wcc_*`, shader `ccsimple`) comes from WE's own settings screen. livewall would need its own setting (FINDINGS.md).
- **Order (user's decision, 2026-12-09):** the goal is Wallpaper Engine scene zips. The player is made solid and accurate first, checked side by side with WE on real scene zips; wiring it into livewall (step 6 above) comes last.
- [x] Mouse: camera shake in 3D was already done (FINDINGS.md "Camera shake", read from the program). (Hit test done 2026-12-10, read from the program: solid layers by default, rectangles and model boxes, no transparency test, events go on to the layers below unless one stops them; FINDINGS.md "Cursor hit test".) (Camera parallax done 2026-12-10, read from the program and checked on two edited copies: FINDINGS.md "Camera parallax". It moves layers only in 2D scenes.)
- [x] 3D lights: spot, tube and directional, and the scene's light config, read from the program and checked on edited copies (2026-12-10; FINDINGS.md "Light kinds and the light config").
- [x] Layer lighting (`g_LightsColorPremultiplied`): read from the program, checked on an edited copy (2026-12-10; FINDINGS.md "Layer lighting and the older four-light values").
- [x] Keyframe `zoom`: no visible effect in Wallpaper Engine (2026-12-10).
- [x] 3D: cast shadows from spot, point and directional lights (2026-12-10; FINDINGS.md "Cast shadows"). Checked on edited copies of the pistols scene: within 0.03–0.07 of WE.
- [x] 3D: fur shells and alpha-to-coverage (2026-12-10; FINDINGS.md "Fur shells and alpha-to-coverage"). Within 0.15 of WE on an edited copy.
- [x] 3D: puppets (2026-12-10). The file, skinning, timing, frame mixing and animation layers read from the program and matched to WE on generated puppets and two Workshop puppets (FINDINGS.md "Puppets: the file and the motion, checked in WE"). Effects, off-centre anchors, the mirror and single modes and the shorter-way turn checked in WE 2.9 (2026-12-11). Morphs (blend shapes) added 2026-12-13, checked in WE (FINDINGS.md "Puppet morphs").
- [ ] Side-by-side check with Wallpaper Engine ("Accuracy" below). Started 2026-12-09: the capture and clock search work (FINDINGS.md); fixed from it so far: particle size and sphere placement; the screen layout (WE's Direct3D layout and HLSL defines); the draw order of 3D objects; bloom on by default; a texture-loading race; the flat camera's depth range (Shimmering Particles); 8× anisotropic texture filtering (Eagle Flag, Techno); particles in 3D scenes drawn through the 3D camera; see-through parts of a model drawn late (Fantastic Car's glass); particle control point angles (vortex orb); particle sizes in world-space systems ignore the layer's scale (vortex orb). Unsmoothed textures stay unsmoothed through effects, and the last effect pass works at the layer's size on screen (Dino Run). Text is placed as Wallpaper Engine places it, and "anchor" keeps a layer at its screen edge (Dino Run). Next: the scenes scoring 3–5 (Dino Run, Neon Sunset, Razer Bedroom). Twenty-two Workshop scenes compared with WE 2.9 (2026-12-11; table in "Accuracy" below, facts in FINDINGS.md): 17 within 2.6, and the other 5 at or below WE's own capture-to-capture spread. (Checked: particles in 3D scenes stay in file order, as livewall draws them.)

## Step 6 results (2026-12-11)

livewall now plays scenes (STATUS.md has the list; FINDINGS.md "Scenes in livewall" has the facts and the cost).

- **Import:** a scene folder or `.zip` becomes a library item (its `project.json`), with or without Wallpaper Engine on the PC.
- **The helper:** the engine starts the web helper for a scene as for a web page; the helper unpacks the player from livewall.exe and opens it with the scene and the fonts on their own virtual hosts. Checked on a test engine beside the user's: Lonely Cat loads 271 layers in about 0.6 s.
- **`-snapshot`, `-check`:** all 22 Workshop test scenes, 1–3 s each, no shader, script or load errors; the pictures match Wallpaper Engine's captures apart from what follows the clock.
- **Settings:** *Customize* shows the scene's own settings; *Scene options* (named *Ultra and sound* until 2026-12-13) opens a panel with the switches, each with its cost written under it. Both reach the running scene without a restart.
- **Sound:** WASAPI loopback of the default output, in the helper, only while a scene that uses sound is showing and not paused; it reopens after the device changes.
- **Cost:** 60–140 MB once settled on four heavy Workshop scenes at 1080p, after up to 390 MB in the first minute (2026-12-16); Ultra adds about 6 points of 3D-engine use on a scene made for it.

Still open:
- **Done 2026-12-26** (FINDINGS.md "Scenes against Wallpaper Engine again"). Sound bands exactly as Wallpaper Engine makes them: the method is read (FINDINGS.md "Wallpaper Engine's sound bands", 2026-12-13); the two running values (the curve's exponent and the weighting) and the FFT size can only be read while its capture runs, which needs a sound scene as Wallpaper Engine's desktop wallpaper.
- ~~Puppet morphs~~ Done (2026-12-13, 3491889918): the 16-byte position, MDMP0001 and the weight tracks; checked in WE with open, half and shut copies (FINDINGS.md "Puppet morphs"). Open: several layers with blend shapes, bone rules, morphed normals.
- Seen by eye on the user's own engine.
- The rest of the "Accuracy" list.

Closed:
- Wallpaper Engine's own folder is never read (since 2026-12-16): the player uses its own versions of the files scenes take from it (BASE_FILES.md).
- Cost at 4K and graphics memory: FINDINGS.md "Scenes in livewall: cost".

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

**Workshop results (2026-12-11, WE 2.9.0.3, mean difference out of 255 at the best-fitting time, the scene's clock set to the capture's; under about 2.5 looks the same). "WE vs WE" is a second WE capture against the first, the floor for scenes with random particles or motion:**

| Scene (Workshop id) | Score | WE vs WE | Notes |
|---|---|---|---|
| Aesthetic City (843532366) | 0.0 | | was 125: `orthogonalprojection` `auto` |
| Sonic (2859639752) | 0.2 | | |
| SouredApple (1948961570) | 0.3 | | |
| 星云 (833227004) | 0.5 | | |
| cat chips (3250755486) | 0.5 | | |
| Lofi (2370927443) | 0.75 | 2.6 | was 5.9: composition layers take in their children |
| Balatro (3491532281) | 0.95 | | `instanceoverride` scripts; colours follow the clock |
| Samurai (2482408967) | 1.1 | | |
| BlackHole (2981249186) | 1.3 | | |
| Knight (2515150033) | 1.3 | | |
| Bunk (2134765860) | 1.4 | | day and night pictures follow the clock |
| PuppetTest (2541606883) | 1.4 | | |
| Lonely Cat (3299228616) | 1.8 | | was 41.6: system fonts, an empty passthrough layer drawn |
| Godzilla (3094637759) | 2.0 | 18.9 | clock |
| Aurora (1275921440) | 2.0 | | |
| Tank (904493969) | 2.2 | 9.9 | was 6.8: objects are reflected unless they say not |
| Gaze (1195626192) | 2.6 | 2.2 | |
| Shadows (1725510475) | 3.1 | 4.1 | was 4.1: instance colour re-tints particles |
| Jinx (3096277901) | 5.5 | 12.5 | was 33.4 |
| Pixels (3122339805) | 5.7 | 5.4 | was 27.7; the rest is text its scripts fill from the real clock after a second |
| rain (1444077782) | 10.0 | 9.3 | was 10.6: refracting rain drops drew black |
| Angel (3402234131) | 12.8 | 18.8 | was 63.8; the fire's brightness matches over the whole frame (FINDINGS) |

**Regression test (2026-12-13, `tools/scenetest`).** One command scores every scene the same way, with fixed formulas and nothing judged by eye:
- Wallpaper Engine shows the scene in its own window (`-playInWindow`, asked for 1280 × 720, which gives a 1296 × 759 picture) and one frame is captured, with the clock and the cursor's place.
- livewall draws the scene at the same size, clock and cursor (`livewall -scenetest`). The scene time is the one with the smallest MAE: 0.5 s steps, then 0.05 s steps around the best.
- The floor: Wallpaper Engine shows the scene a second time, and the frame within ±1 s of the same moment that is closest to the first run is kept. Random particles, videos and loading time differ between Wallpaper Engine's own runs, so livewall can't be expected to come closer than that.
- Scores (`tools/scenetest/metrics.cs`): MAE and RMSE out of 255, PSNR, SSIM of the luma (11 × 11 Gaussian, σ 1.5), and the share of pixels whose largest channel difference is over 10. Checked on known cases: a picture against itself gives MAE 0 and SSIM 1; the same picture with +5 on every channel gives MAE 4.97 (values already at 255 can't go up) and PSNR 34.19 dB = 20·log10(255 / 4.977).
- Verdict: "same" at MAE ≤ 2.5, "within floor" at MAE ≤ the floor, "differs" otherwise.

The 22 Workshop scenes (the last 7 rows rerun after the two fixes below):

| Scene (Workshop id) | MAE | RMSE | PSNR (dB) | SSIM | Over 10 | Floor MAE | MAE / floor | Verdict |
|---|---|---|---|---|---|---|---|---|
| Aesthetic City (843532366) | 0 | 0 | ∞ | 1 | 0% | 0 | | same |
| Sonic (2859639752) | 0.18 | 3.39 | 37.5 | 0.994 | 0.5% | 0.75 | 0.24 | same |
| SouredApple (1948961570) | 0.38 | 2.46 | 40.3 | 0.988 | 1.2% | 0.33 | 1.15 | same |
| 星云 (833227004) | 0.68 | 2.19 | 41.3 | 0.985 | 0.5% | 0.45 | 1.51 | same |
| cat chips (3250755486) | 1.14 | 6.33 | 32.1 | 0.982 | 3.2% | 0 | | same |
| Balatro (3491532281) | 1.21 | 10.25 | 27.9 | 0.969 | 1.9% | 0.76 | 1.59 | same |
| Samurai (2482408967) | 1.33 | 4.54 | 35.0 | 0.990 | 1.1% | 1.15 | 1.16 | same |
| PuppetTest (2541606883) | 1.38 | 6.35 | 32.1 | 0.972 | 2.2% | 0.00 | | same |
| Bunk (2134765860) | 1.46 | 4.22 | 35.6 | 0.987 | 1.6% | 0.03 | | same |
| BlackHole (2981249186) | 1.49 | 5.55 | 33.3 | 0.993 | 6.3% | 1.35 | 1.10 | same |
| Lofi (2370927443) | 1.61 | 6.21 | 32.3 | 0.938 | 5.2% | 0.38 | 4.2 | same |
| Knight (2515150033) | 1.79 | 6.79 | 31.5 | 0.977 | 4.3% | 0.97 | 1.85 | same |
| Aurora (1275921440) | 1.95 | 3.71 | 36.8 | 0.979 | 0.9% | 0.11 | | same |
| Tank (904493969) | 2.28 | 6.35 | 32.1 | 0.985 | 9.9% | 1.34 | 1.70 | same |
| Gaze (1195626192) | 2.42 | 5.13 | 33.9 | 0.968 | 6.2% | 1.67 | 1.45 | same |
| Godzilla (3094637759) | 3.48 | 15.11 | 24.6 | 0.898 | 7.6% | 2.24 | 1.55 | differs: reacts to sound |
| Shadows (1725510475) | 3.66 | 9.85 | 28.3 | 0.981 | 11.7% | 3.46 | 1.06 | differs, near the floor |
| Lonely Cat (3299228616) | 4.32 | 12.37 | 26.3 | 0.977 | 16.8% | 1.97 | 2.19 | differs: reacts to sound |
| Jinx (3096277901) | 4.69 | 9.35 | 28.7 | 0.979 | 21.6% | 4.11 | 1.14 | differs, near the floor |
| Pixels (3122339805) | 5.89 | 28.96 | 18.9 | 0.889 | 10.2% | 1.41 | 4.18 | differs: its videos' timing |
| rain (1444077782) | 8.48 | 12.69 | 26.1 | 0.751 | 37.1% | 7.35 | 1.15 | differs, near the floor |
| Angel (3402234131) | 11.17 | 19.20 | 22.5 | 0.895 | 63.6% | 8.74 | 1.28 | differs, near the floor |

What the rows mean:
- 15 of 22 score as the same picture.
- Shadows, Jinx, rain and Angel are within 6 to 28% of the floor. The floor itself moves a lot between runs (Jinx 2.7 then 4.1, Angel 10.3 then 8.7), so one second run is too few to call these either way.
- Godzilla and Lonely Cat react to sound. Wallpaper Engine listens to this PC's sound and `-scenetest` has none, so they are only comparable while the PC is silent. Lonely Cat's sound bars show in Wallpaper Engine's frame.
- Pixels: what is left is its three videos (Wallpaper Engine starts a video when it has loaded it, so the point in the clip isn't tied to scene time), its number list (moves one row a second since loading) and text a pixel apart.

Found by this test and fixed in the player (2026-12-13):
- **Scripts that wait on the clock did nothing in a snapshot.** Pixels' log and number panels write text only once `Date.now()` has moved on by 1000 ms, but `at=` steps the scene in an instant. With `at=` the page clock now follows scene time and reads `clock=` at the frame drawn. This also fixed its clocks being a second ahead. Pixels went from 6.4 to 5.9.
- **Video textures were blank in a snapshot.** A video plays in real time, so stepping the scene at once drew it before its first frame. With `at=` each video now waits at its frame for that time (or 5 s at most).

**Stress test (2026-12-13): 30 more Workshop scenes and Wallpaper Engine's own files.** Chosen to break the player: big script scenes (Solar System, 847 layers), puppets, media widgets, packed scripts, Chinese fonts, workshop shaders. First load (`livewall -scenetest`, each scene alone): 3 hung, 1 came out blank, 7 shaders failed to build, and fonts, scripts and puppets failed in others. Now: none hang, none are blank, every shader builds. What was fixed:
- **Fail-safe loading:** each layer loads with a 20 s limit and is skipped with its reason if it fails or hangs; each stage of a frame runs guarded and reports its error once (`frameErrors`); the page always reports ready.
- **Files:** names with `#` and other address characters ("Material #55.json"); fonts that Chrome's font checker refuses but Wallpaper Engine accepts are rebuilt (tables realigned, the character map rewritten) and then load; a texture that only exists as a source picture loads from it; a built-in effect is also looked for in its own assets folder.
- **Shaders written for Direct3D:** built-ins called with mixed sizes (`max(0.0, v3)`, `smoothstep(f, f, v2)`, `mix(v4, v3, t)`) get wrappers for every size mix; a pixel shader that writes to its input gets a copy; whole numbers inside a `#define` used in decimal maths become decimals; a longer vector in maths with a shorter one is cut to the shorter; `const` set from a non-constant drops `const`; a global set from a non-constant becomes a `#define`; an unmatched `#endif` is dropped; a float array passed between the shaders is packed four to a vec4.
- **Scripts:** `export` inside a comment; packed `import*as m from'WEMath'`; scripts that replace `console.log`; `thisScene.getCameraTransforms`/`setCameraTransforms` and the scene's `zoom`; a text layer's `pointsize`; the WEVector module; and Wallpaper Engine's own Mat3, Mat4, event classes and constant tables, read from its assets at run time. Six vector methods now give Wallpaper Engine's results (FINDINGS.md).
- **Layers:** a puppet file with a mesh and no skeleton is drawn unmoved; an animated sound volume; a compose layer that another layer reads is kept (the Day/Night Switcher's black box).

Wallpaper Engine's own files as tests (FINDINGS.md has the details): all 48 built-in effects with every switch value (286 layers), all 120 particle systems in its assets and presets, and its 16 bundled scene wallpapers load with no errors.

Still open from this test:
- Text width and row limits (`limitwidth`, `maxwidth`, `limitrows`): where the program keeps them is read, how it breaks lines is not. Used by one scene (2902406982).
- Camera layers (`getActiveCamera`, camera paths) and an animated camera `zoom` (3521337568).
- ~~The media callbacks (now playing, cover colours) never fire~~ Done (2026-12-13): the *Show what's playing* switch, `nowplaying.c`, FINDINGS.md "Media integration". Still open: Spotify's cover crop.
- The Day/Night Switcher's sound bars follow its own song in Wallpaper Engine (it hears its own output); a silent test can't match them.
- A second particle renderer on one system (spritetrail with sprite, 2406282996): only the first is drawn.

**How to find the cause of a difference (learned 2026-12-10, from the vortex orb):**
- Reading Wallpaper Engine's program for the parts you suspect can show they match and still miss the cause: the orb's two suspect operators matched step for step, and the cause was elsewhere. Read the program to learn *how* something works once the test has said *where* the difference is.
- Ask Wallpaper Engine directly: make small edited copies of the scene, each with one thing removed or changed, capture each in Wallpaper Engine and in livewall, and see which change makes the gap go away or stay. Five or six captures found what a day of reading did not. `node tools/scenetest/variant.js <scene.pkg> <new scene.pkg> <edit.js>` makes such a copy: it rewrites only `scene.json` inside the package, through a small edit function; put the result beside a copy of `project.json` and run the scene test on the folder.
- Make the copies split questions in two. Plain sprites instead of trails separate "wrong place" from "wrong size"; turning a feature off shows whether it is involved at all.
- Measure the one property in question, not the whole-frame score: ring brightness against distance from the centre, or the width of a line in pixels. A whole-frame score mixes everything and random particles add noise to it.
- Change one value over a range (scale 0.3 and 0.557, size 0.1, 0.36 and 1) to get the rule (1 ÷ scale), not just "bigger".
- Look for a case where the rule does not hold. The trail test at scale 0.102 kept its sizes scaled, which pointed to the one setting that differed (the world-space flag).
- Check the fix on every edited copy and on all test scenes, then write the steps, the numbers and what was not checked in FINDINGS.md.

## When to stop

After step 2, count how many scenes in the test set pass (see Accuracy). If it is under half, or the player uses much more than a web page wallpaper does, stop and keep scenes refused as today. Write down why in FINDINGS.md either way.

## Open questions

- Can the web helper read one big `scene.pkg` in parts (the scene we looked at has a 111 MB song inside), or should import unpack it to `%APPDATA%\livewall\imported` first?
- Which DXT and LZ4 cases need decoding in JavaScript, and which the browser takes as they are?
- Where Steam keeps Wallpaper Engine when it isn't in the main Steam library (`libraryfolders.vdf`), and how a user points livewall at an install that Steam doesn't know about (the test PC has one).
- The 3D camera's field of view when a scene sets none (50° assumed), and how camera paths ease between keyframes. Wallpaper Engine itself is the reference.

## Wallpaper types (user's decision, 2026-12-09)

livewall is to support every Wallpaper Engine wallpaper type: scene, video, web page and application. Anything that can harm the user runs only after a clear warning they accept, for example an application wallpaper, which is a program from its author with full access to the PC. Plan it after scene support is done.
