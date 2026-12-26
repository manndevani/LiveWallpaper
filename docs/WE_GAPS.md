# What Wallpaper Engine scenes can use that livewall doesn't know

Made 2026-12-27, so that gaps are found from one list and not one by one. `node tools/wegaps.js` makes it again: it reads the names in Wallpaper Engine's program and in its script manual, takes away those our player's sources have, and says which installed scenes use each. Run it after Wallpaper Engine was updated, and when new scenes were added.

**Result over the 61 installed packed scenes:** the program refers to 954 names our player doesn't read (most belong to its windows, tray and playlists), and the manual has 173 script commands we don't have.

- Found and built in on the first day: `spacing` (one scene uses it), `blockalign`, `horizontalalign` and the other text settings from scripts (two scenes), `transparentsorting`.
- The rest changes no installed scene: where a scene has one, it holds the value that does nothing (`blendin` false, `windenabled` false, camera files with no paths), or our code handles it under a name it puts together (`controlpoint` + number, `ropetrail`, `bloomstrength`, `addCheckbox`).

What the list can't show: a name we know but treat differently. Those are found only by comparing pictures, as in [SCENE_RESULTS.md](SCENE_RESULTS.md).

## Missing, in the order to do them

The order is a judgement: how likely a Workshop scene has it, against how much work it is.

| | What | Names |
|---|---|---|
| 1 | Matrices in scripts: everything but the plain matrix | `Mat3`, `Mat4`: `identity`, `fromTranslation`, `fromEuler`, `lookAt`, `inverse`, `transformPoint`, ... |
| 2 | Turning a layer towards a point; where an attachment is | `lookAt`, `lookAtYaw`, `...Smooth`, `rotateObjectSpace`, `getAttachmentOrigin`, `...Angles`, `...Matrix`, `...Index` |
| 3 | A puppet's bones from a script | `getBoneCount`, `getBoneIndex`, `get/setBoneTransform`, `get/setLocalBoneOrigin`, `...Angles`, `applyBonePhysicsImpulse`, `resetBonePhysicsSimulation` |
| 4 | Fading animations in and out; starting one from a script | `blendin`, `blendout`, `blendtime`, `createAnimationLayer`, `playSingleAnimation`, `destroyAnimationLayer` |
| 5 | Shape keys of a puppet or model from a script | `getBlendShapeIndex`, `get/setBlendShapeWeight` |
| 6 | Wind and strength of gravity for the whole scene | `windenabled`, `windstrength`, `gravitystrength` |
| 7 | Choosing camera shots | `queuemode`, `repeatsequence`, `playPath`, `queuePath`, `skipPath`, ... |
| 8 | Sound that gets quieter with distance | `spatialization`, `attenuation`, `mindistance` |
| 9 | Layers and pictures along a path | `pathfollow`, `pathprogress`, `pathalign`, `pathdeform...`, particles' `movementpath`, `forcepath` |
| 10 | Animation state machines | `statemachine`, `requestTarget`, `getState`, `setBlendParameter`, ... |
| 11 | Shapes made by a script | `createModelData`, `applyData`, `replaceData` |
| 12 | 3D: light through fog, shade in corners | `castvolumetrics`, `volumetrics...`, SSAO |
| 13 | A model that walks | `rootmotion`, `rootMotionDelta...` |

Not to be done: what only Wallpaper Engine's editor uses (`editorDraw`, `muteineditor`, `wireBox`, ...), light strips (`ledsource`), its windows, tray, playlists and plugins.

A script that calls a command we lack stops with an error, which the log names; the rest of the scene goes on.
