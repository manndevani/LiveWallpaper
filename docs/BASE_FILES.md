# Scenes without Wallpaper Engine

## Why

Scenes read some files from Wallpaper Engine's own install (its `assets` folder), not from the scene. Without that folder, no scene plays. The goal (user's decision, 2026-12-15): scenes play in livewall with Wallpaper Engine uninstalled.

## How

- livewall gets its own versions of those files, written by us from how Wallpaper Engine's behave (read for facts, never copied: the SCENES.md rule).
- They live in the scene player (`src/scene/base.js`): `BASE_FILES` (shaders, scripts, material and model descriptions, by path) and `BASE_TEXTURES` (small pictures made in code).
- The player looks for a file in the scene, then in its own versions. It never reads Wallpaper Engine's folder, even when it is installed (the user's decision, 2026-12-16).
- Each file was checked on its own against Wallpaper Engine's: the same scene drawn with its file and with ours at the same moment had to give the same picture. Then all 62 scenes were drawn without its folder and scored against Wallpaper Engine (scenetest). The switches used for this (`base=prefer`, `base=1`, `basecheck.ps1`) were removed on 2026-12-16, so the results below name them.

## What the scenes take from the assets folder (scan of the 62 test scenes, 2026-12-15)

Each scene opened in the player, its report's `fromAssets` list kept. All 62 read from the folder; not one plays without it.

Three kinds of files:

| Kind | Scenes | What | Can we make our own? |
|---|---|---|---|
| Code | 62 | shaders and their `common*.h` includes, script helper classes and modules, material and model descriptions (`materials/util/*.json`, `models/util/*.json`) | yes |
| Simple pictures | 54 | `util/white`, `util/black`, `util/noise`, `util/clouds_256`, `util/perlin_256`, soft dots (`particle/halo*`, `chromaticdot`, `star`, `normal_ring_smooth`), colour ramps (`gradient/*`) | yes, made in code. Noise and clouds are random: ours has the same kind of randomness, not the same pixels |
| Drawn pictures | 29 | particle artwork: `fog/fog1` (12 scenes), `drop` (13), `smoke/smoke2` (7), `debris/debris1` (6), `light/light_shafts_6` (8), leaves, rose petals, rain, snow, fire, lightning, bubbles, beams, flares | no: these are artwork |
| Fonts | 14 | `Atami-Regular` (6), `Alcubierre` (4), `Monofur` (4), `8bitOperatorPlus8` (3) and 8 more used once | no: other people's fonts |

So: 25 scenes need only code and simple pictures, 8 more also need a font, and 29 use drawn particle pictures.

Code files by number of scenes (the top of the list; the rest are 1-14 scenes each):

| Scenes | Files |
|---|---|
| 62-41 | `common_vertex.h`, `common.h`, `common_blending.h`, `common_fragment.h`, `common_normal.h`, `common_fog.h`, `common_pbr_2.h`, `common_pbr.h`, `genericimage2`, `common_softblending.h`, `common_depth.h` |
| 40-23 | `genericparticle`, `common_particles.h`, `baseclasses.js`, `base/morph_vertex_v1.h`, `font`, `composelayer` (shader, material, model), `genericimage4`, `common_perspective.h` |
| 17-13 | `flat`, `solidlayer`, `fullscreenlayer`, `passthrough`, `common_blur.h`, `genericropeparticle`, the four bloom passes, `wemath.js`, `genericimage3`, `common_pbr_legacy.h` |
| 8-1 | `common_composite.h`, `projectlayer`, `solidlayer_instance*`, the HDR bloom passes, `generic2`, `generic4`, `model_vertex_v1.h`, `common_scene_ssao.h`, `wecolor.js`, `wevector.js`, `genericimage`, `generic` |

## Facts read from Wallpaper Engine's files (2026-12-15)

- `util/noise` is 256×256, four channels of even random noise (each value 0-255 about equally often, no link between neighbours or channels). Channel 2 is channel 1 read 37 pixels right and 17 down, and channel 3 is channel 0 read 37 left and 17 up: the well-known layout for 3D noise from one 2D lookup. Ours keeps the layout with our own random values.
- `util/white` is a 32×32 white picture.
- `greyscale()` in `common.h` weights red 0.11, green 0.59, blue 0.3 (the usual weights the other way round). Ours must do the same for scenes to match.
- `ApplyBlending()` picks its mode from the `BLENDMODE` switch, not from its first argument. Mode numbers: 1 darken, 2 multiply, 3 colour burn, 4 linear burn, 5 min (opacity ignored), 6 lighten, 7 screen, 8 colour dodge, 9 add (capped at 1), 10 max (opacity ignored), 11 overlay, 12 soft light, 13 hard light, 14 vivid light, 15 linear light, 16 pin light, 17 hard mix, 18 difference, 19 exclusion, 20 linear burn again, 21 reflect, 22 glow, 23 phoenix, 24 average, 25 negation, 26 hue, 27 saturation, 28 colour, 29 luminosity, 30 tint, 31 A + B × opacity, 32 A + A × B; anything else normal. Each mixes from A by the opacity.

## Progress

Checked with `tools/scenetest/basecheck.ps1` (until the morning of 2026-12-15 with a page in the scratchpad that did the same): each scene drawn at 3 s with Wallpaper Engine's files and again with ours preferred, the two frames compared pixel by pixel (640×360). Pixels (3122339805) differs from itself by about 0.5 % between two runs with Wallpaper Engine's files only (its scripts follow the clock), so that is its floor.

- 2026-12-15: `common.h`, `common_blending.h`, `common_vertex.h`, `common_normal.h`, `common_fragment.h`, `common_fog.h`, `common_depth.h`, `common_softblending.h`, `common_perspective.h`, `common_blur.h`, `common_composite.h`, `common_pbr.h`, `common_particles.h`, `genericparticle`, `genericimage2`: all 62 scenes pixel-identical to Wallpaper Engine's files (Pixels within its floor).
- 2026-12-15, second run: also `composelayer`, `flat`, `passthrough`, the layer materials and models, the four bloom passes, `font`, `base/morph_vertex_v1.h`, `genericimage4`, `genericimage3`, `common_pbr_legacy.h`, `common_pbr_2.h`, `genericropeparticle`, the script library's constant tables and event classes: all 62 scenes pixel-identical (Pixels within its floor). The report confirms each of our files was the one used, in as many scenes as the scan found.
- 2026-12-15, third run (`basecheck.ps1`, all 62 scenes): `generic`, `generic2`, `generic4`, `base/model_vertex_v1.h`, `common_scene_ssao.h`, `genericimage`, `materials/particle/halo.json` and `halo_translucent.json`, and the HDR glow passes (`hdr_downsample`, `combine_hdr` and their six materials; "hdr" scenes use them without Ultra too): pixel-identical wherever a scene uses them.
- Textures made in code: `util/white`, `util/black`, `util/noise`, `util/clouds_256`, `util/perlin_256` (four channels of clouds at the measured levels), the particle dots `halo`, `halo_2` to `halo_6`, `chromaticdot`, `star`, `normal_ring_smooth` (each a round curve measured on Wallpaper Engine's: 17 points from centre to edge). Measured 2026-12-15, ours against Wallpaper Engine's, mean difference in levels (0-255) on the whole frame:
  - white, black: identical.
  - particle dots: 0.4 at most (1444077782), most scenes under 0.06.
  - noise: up to 8.6 (3491889918: a flare whose place and flicker are read from the noise), 3.2 (3402234131), 3.1 (3521337568), 2.2, 1.6, 1.2; clouds: 3.2 (3402234131), 2.4 (1275921440); perlin: 1.8 (3491889918). These are random pictures: ours has the same kind of randomness with other values, so an effect that reads single values from them puts things elsewhere. Neither common random generators (MSVC `rand`, Mersenne Twister, MINSTD) with simple seeds make Wallpaper Engine's `util/noise`, so its values can't be made by rule; they are data, which we don't copy.
- Colour ramps (2026-12-15): the six the test scenes use, made from colour stops measured on Wallpaper Engine's (`gradient_iridescent`, `gradient_rainbow`, `gradient_ice`, `gradient_fire`, `gradient_ferro_fluid`: 64×2 strips, every pixel within 4 levels; `blend_gradient_reverse`: not a strip but a 256×256 round glow in one channel, 255 at the centre and 0 at the corners, a function of the distance from the centre alone, ours within 1 level). In scenes: 0.002-0.04, and 0.18 on 3601699317 (rainbow and fire).
- Not yet: the script library's Mat3 and Mat4 (no test scene uses them).
- The player takes each included file once, at its first `#include`, even inside an `#if` that is off. A shader with two forms must include what both need before the switch (`genericimage3`/`genericimage4` share one text).
- The bloom blur's 13 weights are exactly a bell curve of spread 7/3 taps, normalised; ours computes them from that.

## Drawn particle pictures (2026-12-15)

All 62 scenes drawn with Wallpaper Engine's folder left out entirely (`basecheck.ps1 -Mode only`, i.e. `base=1`) still asked it for 34 particle pictures, the smooth toon ramp and 13 fonts (count of scenes in brackets): drop (13), fog1 (12), light_shafts_6 (8), smoke2 (7), debris1 (6), rosepetals (4), drop_normal, beam_1, gradient_toon_smooth (3 each), leaves1/2/6/7, flare_1, fog3, bubble3 (2 each), and one each of fire1, fire2, wave, snow, rain1, beam_2_fade, normal_splash, normal_pinch_rotate, light_shafts_0/1, sickle, smoke2light, lightning3, leaves3/5/8, flare_2, bubble1. Models of 3662790108 (HUBBLE) and OpenSans (3601699317) are missing with Wallpaper Engine's folder too.

These are drawn artwork. Ours (`BASE_SHAPES` in base.js) are made from a measured description of each, never from its pixels:

- **Light shafts and beams** (`light_shafts_*`, `beam_*`): measured as a curve across times a curve along (33 points each); this describes them within 2 to 6 levels on average.
- **Everything else**: per frame an ellipse (the shape's centre and spreads from its second moments, and its angle) and a brightness, one curve per channel against the distance from the centre in spreads (17 points; colour weighted by transparency, so invisible pixels don't count), and how lumpy it is (the spread of the picture around the smooth shape). Our lumps come from our own noise and keep the average. Where every pixel is opaque (`wave`, `bubble3`) the shape is in the colour.
- Each keeps the size, format (r8, rg88, rgba), edge mode and sprite sheet layout of the picture it stands in for, including Wallpaper Engine's quirks (leaves: 5 columns and a sixth row off the picture, which wraps).
- They take about 0.13 s each for the 1024 x 1024 sheets (fog, smoke), less for the rest (all 33 together: 1.3 s), once when a scene that uses them loads; they are kept on the graphics card with as many channels as Wallpaper Engine's. (At first 0.3 s each: the noise is now hashed once per corner of its grid, not per pixel; the pictures came out byte for byte the same.)

Measured on all 62 scenes, the frame with our files only against the frame with Wallpaper Engine's files, mean difference in levels: the sum over all scenes went from 100.8 (missing pictures left out) to 56.5. Light shaft scenes went from about 5 to 0.5 (2282120494: 5.2 to 0.5), 1959836574 from 7.4 to 1.2, 3096277901 from 7.0 to 0.8, 3402234131 from 16.7 to 9.0.

### Redrawn with real shapes (2026-12-27)

The user's decision: no dependence on Wallpaper Engine, so its pictures are never read from its folder; ours must look the same. Beside the originals (one still particle of each, both players) many of ours were only a coloured blot. Now:

- `src/native/art.c` draws what needs a shape. The blob's measured ellipses still say where each frame's picture is, how far it spreads, how it is turned and how bright it is (`art: '...'` in `BASE_SHAPES`); outlines, veins and curls are our own.
  - `threads` (fog1, fog3, fire1, fire2): 40,000 specks of dust carried by swirling air, drawn where they gather. Frames follow from each other, so it flows.
  - `puffs`, `lit` (smoke2, smoke2light): round puffs that swell, shaded from the upper left.
  - `maple`, `oak`, `toothed`, `petal` (leaves1, 2, 3, 5 to 8, rosepetals): one flat leaf, turned and curled per frame.
  - `bubble`, `shard` (debris1), `glints` (bubble3), `frost` (snow).
- Strips can taper and be longer on one side (`shape`: drop, light_shafts_0 and 6). light_shafts_1, flare_2, sickle and star are made of lines, rings and dots; lightning3 is brighter; chromaticdot has its coloured fringe.
- Time to load one, whole test scene: fog1 46 → 73 ms, smoke2 52 → 104 ms, smoke2light 22 → 45 ms, leaves1 22 → 50 ms.
- They look alike, they are not the same picture: single curls, leaf teeth and glints sit elsewhere.
- `base.js`'s own drawing functions don't know `art`, `shape` and `split`; only the C player does.
- Not redrawn, because no installed scene uses them: smoke1, 3 and 4, leaves4, the other bubbles and debris.

## Fonts (2026-12-15)

Thirteen fonts come from Wallpaper Engine's `assets/fonts` (Atami, Alcubierre, Monofur, 8bitOperatorPlus8, CursedTimer, summer85, spincycle, opensticks, Lazer84, Blackout 2 AM) or are missing in it too (OpenSans). They are other people's fonts with their own licences, so we don't ship them. Instead `BASE_FONTS` in base.js names the Windows font (one that every Windows 10 and 11 has) that comes closest. Each was chosen by drawing every scene that uses the font with each of 20 Windows fonts (`basefont=<file>` in the player's options) and keeping the one with the smallest difference from the frame drawn with the real font:

| Font | Stand-in | Its scenes, summed difference: none → stand-in |
|---|---|---|
| Atami-Regular | Franklin Gothic Medium | 4.37 → 3.99 |
| Alcubierre, CursedTimer | Courier New | 4.83 → 4.74, 3.78 → 3.69 |
| Monofur | Courier New | 7.29 → 7.23 |
| 8bitOperatorPlus8, summer85 | Calibri | 12.05 → 11.88, 1.67 → 1.60 |
| spincycle, opensticks, Lazer84, Blackout 2 AM | Courier New | used together in one scene only |

Text is a small part of most frames, so the gain is small. The report names each as "font stood in for".

**Since 2026-12-27 the real font is used when Wallpaper Engine is installed.** livewall looks for `steamapps/common/wallpaper_engine/assets/fonts` in Steam's folders (`import_engine_fonts`), opens the fourteen fonts there for the scene helper, and stand-ins are only for PCs without it. Nothing is copied. Found by the comparison with Wallpaper Engine: the clock of 3094637759 had plain figures instead of brush ones. What the font files say about their licences: 8bitOperatorPlus8, Segment7Standard and Noto Sans are under the SIL Open Font License, Roboto Mono under Apache 2.0, Monofur may be passed on with its text file, opensticks is "free for commercial use"; the others name no licence.

**Free fonts that come with livewall (2026-12-27, `src/scene/fonts`, their licences beside them and inside the program).** Without Wallpaper Engine: 8bitOperatorPlus8, Monofur and Segment7 are the real ones; Permanent Marker (Apache 2.0) stands in for summer85, Lazer84 and kust, Poiret One (SIL OFL) for Alcubierre. Atami and CursedTimer are stood in for by two fonts drawn for livewall itself, `livewall-round.ttf` and `livewall-segment.ttf` (10 and 9 KB, made by `node tools\makefonts.js` from lines and arcs, with the same letter sizes and widths; no outline of the originals is used; English letters, digits and common signs only). spincycle, opensticks and Blackout keep Courier New. They make livewall.exe about 160 KB bigger and are unpacked only when a scene asks for one. Looked at and not taken: Josefin Sans for Atami (a font with adjustable weight; without that part of FreeType it is drawn at its thinnest), Rock Salt, Michroma, League Gothic, Monoton (not close enough), Segment7 for CursedTimer (its colon looks like a dash).

## Result (2026-12-15)

All 62 scenes drawn with no Wallpaper Engine folder at all (`base=1`): nothing missing in any of them (beyond what is missing with Wallpaper Engine's folder too: 3601699317's OpenSans, 3662790108's HUBBLE materials). Against the same frame drawn with Wallpaper Engine's files, 60 are within the "same" limit (mean difference 2.5 or less) and 17 pixel-identical. The sum over all scenes went from 100.8 (before the particle pictures) to 55.9 (with them and the fonts) to 23.5 (with Wallpaper Engine's random pictures). Most different:

| Scene | Difference | What is left |
|---|---|---|
| 3402234131 | 3.4 | drawn particles (3.3 when only they are ours) |
| 1444077782 | 2.6 | drawn particles (2.6) |
| 3491889918 | 2.3 | its font (8bitOperatorPlus8, stood in by Calibri) |
| 3233141951 | 1.7 | five fonts stood in |

Before Wallpaper Engine's random pictures were shipped, ours matched them in kind only (the same spread, smoothness and share of values in each quarter), and these scenes differed by up to 11.8.

## Random pictures: Wallpaper Engine's own (2026-12-15)

Ours could match theirs only in kind, and scenes that place things by reading them (a flare whose place and flicker come from the noise) stayed far off. The user chose to ship Wallpaper Engine's own data for these three (`util/noise`, `util/clouds_256`, `util/perlin_256`, with their own smaller copies): `src/scene/base_random.bin`, made by `node tools/scenetest/baserandom.js` from a Wallpaper Engine install. They are stored so they pack small: noise's channels 2 and 3 as differences from channels 1 and 0 read (37, 17) away (they match but for about 1500 values), the smooth ones as differences from the pixel to the left; clouds as one grey channel. 699 KB stored, the exe grows by 281 KB (640 to 922 KB) after LZMS. base.js reads one back by the same table (`BASE_RANDOM`) when a scene first needs it (11 to 19 ms) and keeps nothing once the texture is made; read back, every byte of every mip equals Wallpaper Engine's.

## Our own wording (2026-12-15)

Statements in our shaders written exactly as in Wallpaper Engine's (comments and declarations left out): 245 of 1257 at first, mostly because local names were the same. Local names were renamed throughout (`albedo` to `surf`, `color` to `tint`, and so on; never names scenes rely on: `g_` settings, `a_` inputs, `v_` passed values, include functions), leaving 104. These are lines the interface forces (`void main() {`, `v_TexCoord = a_TexCoord;`, the script library's event class names) and a few textbook formulas. After the rename all 62 scenes still draw the same with our shaders as with Wallpaper Engine's.

## What still differs, and why

- **Drawn particles** are alike in size, brightness and colour, not in shape. Since 2026-12-26 those that are lines (rain, lightning, sickle, and about 45 of the 110 pictures added that day) are drawn as lines.
- **Fonts**: Windows fonts stand in for 13 (see Fonts above).

## Open

- Normal-map particles (`drop_normal`, `normal_pinch_rotate`, `normal_splash`) are made like the others, as a shape; a normal map would be better made from the shape's slope (as `normal_ring_smooth`). Their scenes differ by 0.5-1.2 overall, so this is small.
