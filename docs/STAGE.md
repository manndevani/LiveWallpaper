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
- Edge smoothing is lowered at 4K on a slow card, and the speed guard stays on. Since 2026-12-27 it never makes a model blurry: fewer frames a second, always at full resolution.
- A model that doesn't move, with a still camera, is drawn once.

## Steps

1. Read a `.glb` in the helper and show it in the room (Windows), with one made-up model for tests. **Done 2026-12-24;** checked with 13 real models on 2026-12-27. What is still unchecked is in STATUS.md.
   - Not read yet: shape keys (morph targets), the file's own cameras and lights, points and lines, sparse data, rotated pictures. Refused with a reason: Draco, meshopt and Basis compression, files with parts in other files.
   - The model is drawn once at the screen's size into a picture, and everything else is freed.
2. Animations from the file, and a slow turn. **Done 2026-12-27.**
   - The helper works the animation out beforehand: the place of every bone, 30 times a second (fewer if that would pass 16 MB, and below 8 a second the model stands still). livewall only blends two of those moments, and the graphics card bends the model.
   - The first animation plays, with every later one that moves only other things. A walk and a run in one file: the first. No choice in Settings yet.
   - *Turn slowly* in Settings: the model goes around once a minute; lamp and room stay. Off at first, because a model that stands still costs nothing once it is drawn.
   - Test: `node tools\stage\check.js build\livewall.exe`.
3. The looks: Studio, Dots, Letters, Pencil, Pixels. Letters needs a calmer background than in the test.
4. Settings: adding by dropping, the look, the room's colour, turning on or off, the model's size.
5. The same on Linux.
