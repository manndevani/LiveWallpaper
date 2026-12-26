// base.js - livewall's own versions of the files that scenes take from Wallpaper Engine's install
// (its assets folder): the plain picture and particle shaders, the shared include files their own
// shaders use, textures and the script helper classes. Written by us from how those files behave
// (docs/BASE_FILES.md), never pasted whole, so a scene plays without Wallpaper Engine installed. The
// one exception is the random pictures, which are their data (base_random.bin). The player uses one wherever the scene has none; it never reads Wallpaper Engine's folder.
//
// BASE_FILES: path (as a scene asks for it, "shaders/common.h") -> text.
// BASE_TEXTURES: material name ("util/noise") -> () => { w, h, rgba: Uint8Array, flags, nomip, fmt, sheet,
// levels } or a promise of it (flags as in a .tex file: 1 point sampling, 2 clamp; levels: its own mips).
const BASE_FILES = Object.create(null);
const BASE_TEXTURES = Object.create(null);
// BASE_FONTS: a font that comes with Wallpaper Engine, whose folder is never read -> what stands in for it: a free one from
// scene/fonts (the first three are the same fonts), or the Windows font (in every Windows 10 and 11) that comes closest
// (docs/BASE_FILES.md).
const BASE_FONTS = Object.assign(Object.create(null), {
  'fonts/8bitOperatorPlus8-Regular.ttf': '8bitOperatorPlus8-Regular.ttf', 'fonts/Monofur-PK7og.ttf': 'Monofur-PK7og.ttf', 'fonts/Segment7Standard.otf': 'Segment7Standard.otf',
  'fonts/Atami-Regular.otf': 'livewall-round.ttf', 'fonts/Alcubierre.otf': 'PoiretOne-Regular.ttf', 'fonts/CursedTimerUlil-Aznm.ttf': 'livewall-segment.ttf',
  'fonts/summer85.ttf': 'PermanentMarker-Regular.ttf', 'fonts/Lazer84.ttf': 'PermanentMarker-Regular.ttf', 'fonts/kust.ttf': 'PermanentMarker-Regular.ttf',
  'fonts/RobotoMono-Regular.ttf': 'consola.ttf', 'fonts/NotoSans-Regular.ttf': 'segoeui.ttf',
  // these three are used in one test scene only (3233141951), all at once: what is best for that scene
  'fonts/spincycle_3d_ot.otf': 'cour.ttf', 'fonts/opensticks.ttf': 'cour.ttf', 'fonts/Blackout 2 AM.ttf': 'cour.ttf',
});

// ---- textures --------------------------------------------------------------------------------

// A picture of one colour.
function basePlain(size, r, g, b, a) {
  const rgba = new Uint8Array(size * size * 4);
  for (let i = 0; i < rgba.length; i += 4) { rgba[i] = r; rgba[i + 1] = g; rgba[i + 2] = b; rgba[i + 3] = a; }
  return { w: size, h: size, rgba };
}
// Wallpaper Engine's random pictures (util/noise, clouds_256, perlin_256), exactly: they are data,
// not a rule we could repeat, so they ship as base_random.bin (made by tools/scenetest/baserandom.js,
// laid out by this same table; docs/BASE_FILES.md). Per picture: its size, its number of mips, and how
// each plane is stored ('raw'; 'left': minus the value to its left; 'shift:c,dx,dy': minus channel c read
// (dx, dy) further on), each plane into the given channel. A grey picture has one plane into r, g and b.
const BASE_RANDOM = [
  ['util/noise', 256, 1, [['raw', 0], ['raw', 1], ['shift:1,37,17', 2], ['shift:0,-37,-17', 3]]],
  ['util/clouds_256', 256, 7, [['left', 'grey']]],
  ['util/perlin_256', 256, 7, [['left', 0], ['left', 1], ['left', 2], ['left', 3]]],
];
// One picture's mips [{ w, h, rgba }], read from the file when a scene first needs it. Nothing is kept
// here: the player keeps the texture it makes, and the file is read again only for another picture.
async function baseRandomPicture(name) {
  const r = await fetch('base_random.bin');
  if (!r.ok) throw new Error('base_random.bin: ' + r.status);
  const data = new Uint8Array(await r.arrayBuffer());
  let p = 0;
  for (const [n, size, count, planes] of BASE_RANDOM) {
    const levels = [];
    for (let k = 0, w = size; k < count; k++, w >>= 1) {
      if (n !== name) { p += w * w * planes.length; continue; }
      const rgba = new Uint8Array(w * w * 4), at = (c, x, y) => rgba[((((y % w) + w) % w) * w + (((x % w) + w) % w)) * 4 + c];
      if (planes.length === 1) rgba.fill(255);
      for (const [how, c] of planes) {
        const [kind, arg] = how.split(':'), [sc, dx, dy] = (arg || '').split(',').map(Number), chans = c === 'grey' ? [0, 1, 2] : [c];
        for (let y = 0; y < w; y++) for (let x = 0; x < w; x++) {
          const s = data[p++], v = kind === 'raw' ? s : kind === 'left' ? (s + (x ? at(chans[0], x - 1, y) : 0)) & 255 : (s + at(sc, x + dx, y + dy)) & 255;
          for (const ch of chans) rgba[(y * w + x) * 4 + ch] = v;
        }
      }
      levels.push({ w, h: w, rgba });
    }
    if (n === name) return levels;
  }
  throw new Error('base_random.bin has no ' + name);
}
for (const [name] of BASE_RANDOM) BASE_TEXTURES[name] = async () => {
  const levels = await baseRandomPicture(name);
  return { ...levels[0], nomip: levels.length === 1, levels: levels.length > 1 ? levels : null };
};
// A round soft dot: each channel follows its own curve out from the centre, given at 17 even steps
// from the centre (0) to the edge (1) and joined by straight lines. Channels: "grey" (red, green
// and blue), "alpha", and "slope", which makes a normal map of a ring: the normal leans out from the
// centre by that much (127 is flat), held in green (down) and alpha (right); red then carries
// "grey" alone. The curves were measured on Wallpaper Engine's particle dots (docs/BASE_FILES.md).
function baseDot(size, curves) {
  const at = (c, r) => { const p = Math.min(16, r * 16), i = Math.min(15, Math.floor(p)); return c[i] + (c[i + 1] - c[i]) * (p - i); };
  const flat = v => Array(17).fill(v), grey = curves.grey || flat(255), alpha = curves.alpha || flat(255);
  const rgba = new Uint8Array(size * size * 4), half = size / 2;
  for (let y = 0; y < size; y++) for (let x = 0; x < size; x++) {
    const dx = (x + 0.5 - half) / half, dy = (y + 0.5 - half) / half, r = Math.hypot(dx, dy), i = (y * size + x) * 4;
    const g = Math.round(at(grey, r));
    if (curves.slope) {
      const s = at(curves.slope, r) / Math.max(r, 1e-6);
      rgba[i] = g; rgba[i + 1] = Math.round(127.5 + s * dy); rgba[i + 2] = 0; rgba[i + 3] = Math.round(127.5 + s * dx);
    } else { rgba[i] = rgba[i + 1] = rgba[i + 2] = g; rgba[i + 3] = Math.round(at(alpha, r)); }
  }
  return { w: size, h: size, rgba, flags: 2, nomip: !curves.mips };
}
// particle dots: size, curves, and whether the picture has smaller copies (mip levels)
const BASE_DOTS = {
  halo: [64, { alpha: [235, 231, 222, 207, 185, 159, 130, 100, 74, 52, 34, 21, 12, 7, 3, 2, 0] }],
  halo_2: [64, { alpha: [255, 244, 184, 104, 74, 63, 52, 42, 32, 24, 17, 11, 7, 4, 3, 1, 0] }],                // bright core, wide faint glow
  halo_3: [64, { alpha: [255, 255, 246, 117, 62, 30, 12, 6, 9, 15, 23, 26, 22, 14, 6, 2, 0] }],                 // core and a faint ring
  halo_4: [128, { alpha: [215, 121, 49, 41, 37, 33, 28, 23, 19, 14, 11, 8, 5, 4, 2, 1, 0] }],
  halo_5: [64, { alpha: [0, 6, 20, 38, 60, 84, 109, 135, 159, 182, 205, 217, 193, 115, 38, 5, 0], mips: true }], // a ring
  halo_6: [128, { alpha: [255, 255, 255, 255, 255, 255, 255, 255, 255, 254, 243, 207, 139, 69, 26, 7, 0] }],    // a disc with a soft edge
  chromaticdot: [64, { grey: [175, 169, 161, 150, 138, 125, 110, 95, 81, 67, 53, 39, 27, 16, 7, 1, 0], mips: true, split: 3 }], // split: red a little to the left, the rest to the right (in hundredths)
  // Wallpaper Engine's star has thin rays of uneven length; this is its average, round
  normal_ring_smooth: [64, { grey: [30, 35, 47, 64, 85, 108, 133, 158, 181, 196, 194, 164, 111, 56, 20, 4, 0],
    slope: [0, -23, -38, -48, -54, -58, -59, -56, -43, -11, 43, 82, 92, 86, 63, 31, 10], mips: true }],
};
for (const [name, [size, curves]] of Object.entries(BASE_DOTS)) BASE_TEXTURES['particle/' + name] = () => baseDot(size, curves);

BASE_TEXTURES['util/white'] = () => basePlain(32, 255, 255, 255, 255);
BASE_TEXTURES['util/black'] = () => basePlain(32, 0, 0, 0, 255);

// Colour ramps: a strip 64 pixels wide and 2 high, made from colour stops [x, red, green, blue] joined
// by straight lines; clamped, no smaller copies. The stops were measured on Wallpaper Engine's
// materials/gradient ramps of the same names, placed where the colour turns, so that every pixel is
// within 4 levels of the one it stands in for (docs/BASE_FILES.md).
function baseRamp(stops) {
  const w = 64, rgba = new Uint8Array(w * 2 * 4);
  for (let x = 0, j = 0; x < w; x++) {
    while (j + 2 < stops.length && stops[j + 1][0] < x) j++;
    const [xa, ...a] = stops[j], [xb, ...b] = stops[Math.min(j + 1, stops.length - 1)], t = xb === xa ? 0 : Math.min(1, Math.max(0, (x - xa) / (xb - xa)));
    for (let row = 0; row < 2; row++) {
      const i = (row * w + x) * 4;
      for (let c = 0; c < 3; c++) rgba[i + c] = Math.round(a[c] + (b[c] - a[c]) * t);
      rgba[i + 3] = 255;
    }
  }
  return { w, h: 2, rgba, flags: 2, nomip: true };
}
const BASE_RAMPS = {
  gradient_iridescent: [[0, 254, 164, 142], [5, 254, 165, 137], [8, 239, 174, 149], [16, 177, 196, 198], [18, 158, 192, 210], [23, 95, 185, 252],
    [29, 72, 173, 254], [34, 73, 165, 255], [38, 91, 151, 255], [43, 123, 122, 255], [45, 157, 129, 255], [48, 179, 126, 255], [50, 177, 127, 255],
    [52, 164, 130, 253], [55, 123, 126, 255], [59, 106, 158, 255], [63, 93, 175, 255]],
  // round the colour wheel backwards: red, magenta, blue, cyan, green, yellow, red
  gradient_rainbow: [[0, 255, 0, 0], [1, 255, 0, 16], [3, 255, 0, 64], [8, 255, 0, 213], [10, 255, 0, 253], [11, 243, 0, 255], [13, 200, 0, 255],
    [18, 61, 0, 255], [20, 16, 0, 255], [21, 1, 0, 255], [23, 0, 33, 255], [25, 0, 83, 255], [29, 0, 197, 255], [31, 0, 241, 255], [32, 0, 255, 255],
    [34, 0, 255, 218], [40, 0, 255, 49], [42, 0, 255, 7], [43, 7, 255, 0], [44, 26, 255, 0], [46, 80, 255, 0], [50, 204, 255, 0], [52, 248, 255, 0],
    [53, 255, 248, 0], [55, 255, 211, 0], [61, 255, 55, 0], [63, 255, 14, 0]],
  gradient_ice: [[0, 114, 190, 255], [12, 126, 196, 255], [43, 174, 218, 255], [57, 182, 220, 255], [58, 181, 219, 255], [61, 131, 184, 255], [63, 107, 168, 255]],
  gradient_fire: [[0, 130, 14, 14], [6, 150, 8, 11], [11, 175, 0, 7], [22, 233, 0, 0], [29, 255, 2, 0], [33, 255, 32, 5], [39, 255, 99, 16],
    [40, 255, 105, 17], [51, 254, 160, 26], [63, 250, 202, 34]],
  gradient_fire_2: [[0, 255, 255, 255], [2, 255, 255, 255], [3, 0, 0, 0], [21, 0, 0, 0], [22, 52, 33, 16], [23, 149, 96, 46], [24, 233, 149, 71], [25, 255, 161, 77], [26, 248, 152, 72], [27, 225, 133, 62], [29, 164, 85, 38], [30, 142, 66, 28], [31, 135, 60, 25], [36, 135, 60, 22], [48, 166, 66, 23], [56, 166, 66, 22], [58, 148, 59, 19], [61, 101, 40, 13], [62, 79, 31, 10], [63, 32, 12, 4]],
  gradient_fire_3: [[0, 18, 10, 10], [8, 26, 6, 6], [11, 36, 5, 5], [13, 54, 6, 6], [16, 102, 10, 10], [18, 127, 14, 14], [19, 133, 15, 15], [25, 134, 23, 23], [27, 162, 13, 18], [29, 203, 0, 8], [32, 253, 0, 0], [34, 255, 14, 1], [36, 255, 39, 2], [44, 254, 167, 19], [47, 250, 202, 32], [48, 248, 219, 56], [49, 245, 225, 101], [50, 243, 225, 145], [51, 241, 225, 169], [52, 244, 215, 108], [53, 250, 204, 34], [54, 251, 206, 39], [56, 252, 212, 64], [61, 254, 236, 167], [63, 255, 243, 200]],
  gradient_ghost_flame: [[0, 0, 0, 0], [12, 2, 0, 1], [13, 44, 6, 26], [15, 164, 22, 99], [16, 209, 28, 126], [17, 183, 24, 110], [18, 191, 25, 115], [21, 21, 3, 13], [22, 0, 0, 0], [39, 0, 0, 0], [40, 19, 2, 20], [41, 72, 3, 75], [42, 139, 7, 144], [43, 201, 26, 207], [44, 231, 60, 235], [45, 253, 109, 247], [46, 255, 165, 252], [47, 255, 216, 253], [48, 223, 226, 252], [49, 216, 255, 255], [51, 77, 255, 255], [52, 25, 244, 255], [53, 0, 220, 247], [54, 0, 183, 206], [55, 0, 134, 152], [56, 0, 103, 117], [60, 0, 42, 47], [63, 0, 8, 9]],
  gradient_neon: [[0, 0, 186, 255], [6, 0, 186, 255], [10, 24, 167, 255], [17, 89, 111, 255], [27, 196, 27, 255], [31, 230, 6, 255], [35, 255, 0, 252], [38, 255, 7, 236], [42, 255, 31, 203], [45, 255, 56, 174], [56, 255, 170, 58], [60, 255, 205, 24], [63, 255, 224, 5]],
  gradient_swamp: [[0, 60, 36, 50], [14, 60, 39, 53], [19, 55, 59, 76], [32, 42, 135, 159], [38, 40, 161, 181], [45, 46, 176, 179], [63, 76, 182, 121]],
  gradient_swipe_dual: [[0, 0, 0, 0], [2, 0, 0, 0], [3, 31, 31, 31], [7, 224, 224, 224], [8, 255, 255, 255], [9, 255, 255, 255], [10, 0, 0, 0], [11, 0, 0, 0], [12, 245, 245, 245], [15, 226, 226, 226], [20, 183, 183, 183], [34, 45, 45, 45], [40, 4, 4, 5], [41, 0, 0, 0], [63, 0, 0, 0]],
  gradient_swipe_wide: [[0, 0, 0, 0], [2, 0, 0, 0], [3, 255, 255, 255], [5, 251, 251, 251], [11, 210, 210, 210], [28, 45, 45, 45], [34, 4, 4, 5], [35, 0, 0, 0], [63, 0, 0, 0]],
  // black with one thin bright line
  gradient_ferro_fluid: [[0, 0, 0, 0], [28, 0, 0, 0], [36, 0, 0, 12], [40, 9, 3, 23], [41, 234, 233, 235], [42, 243, 242, 243], [43, 208, 206, 211],
    [44, 159, 156, 165], [46, 74, 69, 85], [47, 39, 33, 52], [48, 14, 8, 28], [49, 7, 1, 21], [51, 0, 0, 12], [56, 0, 0, 0], [63, 0, 0, 1]],
};
for (const [name, stops] of Object.entries(BASE_RAMPS)) BASE_TEXTURES['gradient/' + name] = () => baseRamp(stops);

// A round glow in one channel (red; as Wallpaper Engine's one-channel textures read): 255 at the
// centre, falling with the distance in pixels from it along a curve of [distance, value] stops, 0 at
// the corners. Measured on Wallpaper Engine's materials/gradient/blend_gradient_reverse (256 x 256).
function baseGlow(size, stops) {
  const rgba = new Uint8Array(size * size * 4), c = size / 2;
  for (let y = 0; y < size; y++) for (let x = 0; x < size; x++) {
    const d = Math.hypot(x - c, y - c);
    let j = 0;
    while (j + 2 < stops.length && stops[j + 1][0] < d) j++;
    const [da, a] = stops[j], [db, b] = stops[j + 1], t = Math.min(1, Math.max(0, (d - da) / (db - da))), i = (y * size + x) * 4;
    rgba[i] = Math.round(a + (b - a) * t); rgba[i + 3] = 255;
  }
  return { w: size, h: size, rgba, fmt: 9, flags: 2, nomip: true };
}
BASE_TEXTURES['gradient/blend_gradient_reverse'] = () => baseGlow(256, [[0, 255], [20, 237], [38, 214], [56, 187], [110, 93], [136, 51], [161, 18], [181, 0]]);

// The smooth toon ramp has one channel (Wallpaper Engine's is r8): a slow rise, a sharp step, a slow rise.
BASE_TEXTURES['gradient/gradient_toon_smooth'] = () => ({ ...baseRamp([[0, 0, 0, 0], [15, 0, 0, 0], [23, 5, 5, 5], [31, 15, 15, 15], [38, 34, 34, 34],
  [39, 77, 77, 77], [40, 165, 165, 165], [41, 184, 184, 184], [45, 202, 202, 202], [52, 227, 227, 227], [59, 246, 246, 246], [63, 253, 253, 253]]), fmt: 9 });

// ---- particle pictures ----------------------------------------------------------------------------
// Wallpaper Engine's particle pictures (fog, smoke, drops, leaves, light shafts...) are drawn artwork,
// which we don't copy. Ours are made from a measured description of each, so a particle covers about
// the same area, with the same brightness and colour, frame by frame (docs/BASE_FILES.md):
//  - strip: a light shaft, beam or raindrop, its transparency a curve across times a curve along (33
//    points each), in the measured colour;
//  - art: leaves, petals, a bubble, smoke, fog and flames have shapes of our own (src/native/art.c), placed by the blob's ellipses;
//  - blob: per frame an ellipse (centre and spreads as fractions of the frame's width, angle) and a
//    brightness; one curve per channel against the distance from the centre in spreads (0 to 3.2, 17
//    points); "rough" is how lumpy it is, made with our own noise (the average stays the same). Where
//    every pixel is opaque ("colour"), the shape is in the colour instead of the transparency.
// Each keeps the size, format, edge mode and sprite sheet layout of the picture it stands in for
// (sheet: columns, frame width, frame height, seconds per frame).

// Smooth noise in 3D from a hash, no tables: value noise with three octaves.
function baseHash3(x, y, z, seed) {
  let h = Math.imul(x, 374761393) ^ Math.imul(y, 668265263) ^ Math.imul(z, 2147483647) ^ Math.imul(seed, 1274126177);
  h = Math.imul(h ^ (h >>> 13), 1274126177);
  return ((h ^ (h >>> 16)) >>> 0) / 4294967296 * 2 - 1;
}
// Written out (no helper functions per call): it runs for every pixel of a particle sheet.
function baseValue3(x, y, z, seed) {
  const ix = Math.floor(x), iy = Math.floor(y), iz = Math.floor(z), fx = x - ix, fy = y - iy, fz = z - iz;
  const sx = fx * fx * (3 - 2 * fx), sy = fy * fy * (3 - 2 * fy), sz = fz * fz * (3 - 2 * fz);
  const h000 = baseHash3(ix, iy, iz, seed), h100 = baseHash3(ix + 1, iy, iz, seed), h010 = baseHash3(ix, iy + 1, iz, seed), h110 = baseHash3(ix + 1, iy + 1, iz, seed);
  const h001 = baseHash3(ix, iy, iz + 1, seed), h101 = baseHash3(ix + 1, iy, iz + 1, seed), h011 = baseHash3(ix, iy + 1, iz + 1, seed), h111 = baseHash3(ix + 1, iy + 1, iz + 1, seed);
  const a0 = h000 + (h100 - h000) * sx, b0 = h010 + (h110 - h010) * sx, a1 = h001 + (h101 - h001) * sx, b1 = h011 + (h111 - h011) * sx;
  const c0 = a0 + (b0 - a0) * sy, c1 = a1 + (b1 - a1) * sy;
  return c0 + (c1 - c0) * sz;
}
function baseFbm3(x, y, z, seed) { return baseValue3(x, y, z, seed) + 0.5 * baseValue3(x * 2, y * 2, z * 2, seed + 1) + 0.25 * baseValue3(x * 4, y * 4, z * 4, seed + 2); }
// baseFbm3(x / w * cells, y / h * cells, z, seed) for every pixel of a w x h frame, the same values,
// but each corner of the noise's grid hashed once and each column's and row's weights worked out once.
function baseFbmGrid(w, h, cells, z, seed) {
  const out = new Float64Array(w * h), smooth = f => f * f * (3 - 2 * f);
  [1, 2, 4].forEach((f, o) => {
    const at = (n, x) => { const v = o ? (x / n * cells) * f : x / n * cells, i = Math.floor(v); return [i, smooth(v - i)]; };
    const cx = Array.from({ length: w }, (_, x) => at(w, x)), cy = Array.from({ length: h }, (_, y) => at(h, y));
    const zz = o ? z * f : z, iz = Math.floor(zz), sz = smooth(zz - iz), n = cells * f + 2, s = seed + o;
    const hash = new Float64Array(n * n * 2);
    for (let k = 0; k < 2; k++) for (let j = 0; j < n; j++) for (let i = 0; i < n; i++) hash[(k * n + j) * n + i] = baseHash3(i, j, iz + k, s);
    const weight = [1, 0.5, 0.25][o];
    for (let y = 0; y < h; y++) {
      const [iy, sy] = cy[y];
      for (let x = 0; x < w; x++) {
        const [ix, sx] = cx[x], p = iy * n + ix, q = n * n + p;
        const a0 = hash[p] + (hash[p + 1] - hash[p]) * sx, b0 = hash[p + n] + (hash[p + n + 1] - hash[p + n]) * sx;
        const a1 = hash[q] + (hash[q + 1] - hash[q]) * sx, b1 = hash[q + n] + (hash[q + n + 1] - hash[q + n]) * sx;
        const c0 = a0 + (b0 - a0) * sy, c1 = a1 + (b1 - a1) * sy, v = c0 + (c1 - c0) * sz;
        out[y * w + x] = o ? out[y * w + x] + weight * v : v;
      }
    }
  });
  return out;
}
// A curve of n points over [0, 1], joined by straight lines.
function baseCurve(c, u) { const p = Math.max(0, Math.min(1, u)) * (c.length - 1), i = Math.min(c.length - 2, Math.floor(p)); return c[i] + (c[i + 1] - c[i]) * (p - i); }
// Channels by format: 9 (r8) one value in red; 8 (rg88) grey in red and transparency in green; 0 all four.
function baseStrip(s) {
  const [w, h] = s.strip, rgba = new Uint8Array(w * h * 4), mean = s.across.reduce((a, v) => a + v, 0) / s.across.length;
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
    const a = Math.min(255, Math.round(baseCurve(s.across, x / (w - 1)) * baseCurve(s.along, y / (h - 1)) / mean)), i = (y * w + x) * 4;
    if (s.fmt === 0) { rgba.set(s.rgb, i); rgba[i + 3] = a; }   // four channels: the measured colour, shape in the transparency
    else { rgba[i] = 255; rgba[i + 1] = a; rgba[i + 3] = 255; }
  }
  return { w, h, rgba, fmt: s.fmt, flags: s.flags };
}
function baseBlob(s, seed) {
  const [W, H] = s.size, nc = s.fmt === 9 ? 1 : s.fmt === 8 ? 2 : 4, A = s.colour || s.slope || s.lumps ? 0 : nc - 1, rgba = new Uint8Array(W * H * 4);
  const [cols, fw, fh, time] = s.sheet || [1, W, H, 0], sig = Math.sqrt(Math.log(1 + s.rough * s.rough)), list = [];
  const shaped = c => s.colour ? c < Math.min(3, nc) : c === A, CELLS = 4;
  // "every": only each so many frames are written down, the others lie between them
  const at = (k, f) => s.frames[k].map((v, j) => f ? v + (s.frames[k + 1][j] - v) * f : v), step = s.every || 1;
  const frames = s.every ? Array.from({ length: s.count }, (_, k) => at(Math.floor(k / step), k % step / step)) : s.frames;
  if (nc < 4) for (let i = 3; i < rgba.length; i += 4) rgba[i] = 255;
  frames.forEach(([cx, cy, ang, s1, s2, gain], k) => {
    const x0 = Math.round((k % cols) * fw), y0 = Math.round(Math.floor(k / cols) * fh), w = Math.round(fw), h = Math.round(fh);
    list.push({ image: 0, time, x: (k % cols) * fw, y: Math.floor(k / cols) * fh, w: fw, h: fh });
    const n = new Float32Array(baseFbmGrid(w, h, CELLS, k * 0.25, seed));
    let m = 0, q = 0;
    for (const v of n) { m += v; q += v * v; }
    m /= w * h; const sd = Math.sqrt(Math.max(1e-6, q / (w * h) - m * m)), co = Math.cos(ang), si = Math.sin(ang);
    for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
      const px = x0 + x, py = y0 + y;
      if (px >= W || py >= H) continue;
      const u = (x + 0.5) / w - cx, v = ((y + 0.5) / h - cy) * h / w, e1 = (u * co + v * si) / s1, e2 = (-u * si + v * co) / s2, d = Math.sqrt(e1 * e1 + e2 * e2) / 3.2;
      const lump = Math.exp(sig * (n[y * w + x] - m) / sd - sig * sig / 2), i = (py * W + px) * 4;
      for (let c = 0; c < nc; c++) {
        let val = baseCurve(s.curves[c], d);
        if (shaped(c)) val *= gain * lump;
        rgba[i + c] = Math.max(0, Math.min(255, Math.round(val)));
      }
    }
    // A normal map: red is the height, green and transparency its slopes, times measured factors
    // (slope: green from x and y, then transparency from x and y), or lumps of a measured size.
    if (s.slope || s.lumps) for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
      const px = x0 + x, py = y0 + y;
      if (px >= W || py >= H) continue;
      const hgt = (dx, dy) => rgba[(Math.min(y0 + h - 1, Math.max(y0, py + dy)) * W + Math.min(x0 + w - 1, Math.max(x0, px + dx))) * 4];
      const gx = (hgt(1, 0) - hgt(-1, 0)) / 2, gy = (hgt(0, 1) - hgt(0, -1)) / 2, i = (py * W + px) * 4, sl = s.slope, lp = s.lumps;
      const g = sl ? sl[0] * gx + sl[1] * gy : lp[0] * (n[y * w + x] - m) / sd, a = sl ? sl[2] * gx + sl[3] * gy : lp[1] * baseFbm3(x / w * CELLS, y / h * CELLS, k + 7.5, seed + 9) / 0.6;
      rgba[i + 1] = Math.max(0, Math.min(255, Math.round(128 + g))); rgba[i + 3] = Math.max(0, Math.min(255, Math.round(128 + a)));
    }
  });
  const sheet = s.sheet ? { frames: list.length, w: fw, h: fh, list } : null;
  return { w: W, h: H, rgba, fmt: s.fmt, flags: s.flags, sheet };
}
// A picture from distances: how far each point is from the middle, by the shape of the lines of equal distance
// ("field": 0 across only, a power p for |x|^p + |y|^p, or -n for a regular polygon of n corners; the turn, how
// flat it is, and the middle in half widths), and a curve per channel against that distance (stops of distance in thousandths
// and value). "around" says how bright it is by angle (64 steps, 100 as it is). "lean" is for normal maps: green and
// transparency are 128 plus this curve times the direction away from the middle, turned by the angle after it.
function baseStops(c, d) {
  let j = 0;
  while (j + 4 < c.length && c[j + 2] < d) j += 2;
  if (c.length < 4) return c[1];
  return c[j + 1] + (c[j + 3] - c[j + 1]) * Math.max(0, Math.min(1, (d - c[j]) / (c[j + 2] - c[j])));
}
function baseField(s) {
  const [w, h] = s.size, [kind, turn, flat, cx, cy] = s.field, rgba = new Uint8Array(w * h * 4), co = Math.cos(turn), si = Math.sin(turn);
  const nc = s.curves.length, part = 2 * Math.PI / -kind, clamp = v => Math.max(0, Math.min(255, Math.round(v)));
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
    const px = (x + 0.5) / w * 2 - 1 - cx, py = (y + 0.5) / h * 2 - 1 - cy, u = px * co + py * si, v = (py * co - px * si) / flat, i = (y * w + x) * 4;
    const a = Math.atan2(v, u), r = Math.sqrt(u * u + v * v);
    const d = 1000 * (kind === 0 ? Math.abs(u) : kind === 2 ? r : kind > 0 ? Math.pow(Math.pow(Math.abs(u), kind) + Math.pow(Math.abs(v), kind), 1 / kind) : r * Math.cos(a - Math.round(a / part) * part));
    let by = 1;
    if (s.around) { const p = (a / (2 * Math.PI) + 1) * 64, k = Math.floor(p); by = (s.around[k & 63] + (s.around[k + 1 & 63] - s.around[k & 63]) * (p - k)) / 100; }
    rgba[i + 3] = 255;
    for (let c = 0; c < nc; c++) rgba[i + c] = clamp(baseStops(s.curves[c], d) * (s.curves[c].length > 2 ? by : 1));
    if (s.lean) {
      const q = baseStops(s.lean, d), e = r > 1e-6 ? r : 1e-6, dx = kind === 0 ? Math.sign(u) : u / e, dy = kind === 0 ? 0 : v / e, m = s.leanBy;
      rgba[i + 1] = clamp(128 + q * (m[0] * dx + m[1] * dy)); rgba[i + 3] = clamp(128 + q * (m[2] * dx + m[3] * dy));
    }
  }
  return { w, h, rgba, fmt: s.fmt, flags: s.flags };
}
// Pictures made of lines: strokes, each brighter than what is there or (value below 0) cutting it away. Lengths are in
// thousandths of half the frame's shorter side, from its middle; angles in degrees. Where a stroke is random (rays, bolts, sparks,
// runes) every frame of a sheet has its own; "grow" makes the strokes grow from frame to frame.
const BASE_STROKES = { dot: 5, ring: 8, line: 8, bolt: 8, sparks: 7, streaks: 6, runes: 5, rays: 11, gon: 7, poly: 0 };
function baseDraw(s, seed) {
  const [W, H] = s.size, rgba = new Uint8Array(W * H * 4), [cols, fw, fh, time] = s.sheet || [1, W, H, 0], n = s.count || 1, list = [], RAD = Math.PI / 180;
  const w = Math.floor(fw), h = Math.floor(fh), unit = Math.min(w, h) / 2, light = new Float64Array(w * h);
  for (let k = 0; k < n; k++) {
    const left = (k % cols) * fw, top = Math.floor(k / cols) * fh, x0 = Math.round(left), y0 = Math.round(top), big = unit / 1000 * (s.grow ? (k + 1) / n : 1);
    let turn = 0;
    const random = () => baseHash3(turn++, 0, k, seed) * 0.5 + 0.5;
    const put = (i, v, c) => { if (v < 0) light[i] *= 1 - c * -v / 255; else if (c * v > light[i]) light[i] = c * v; };
    const cover = (d, soft) => { const t = Math.max(0, Math.min(1, 0.5 - d / Math.max(soft, 1.5))); return t * t * (3 - 2 * t); };
    // every pixel within "reach" of a box, by its distance to the edge of something (all in pixels)
    const each = (ax, ay, bx, by, reach, soft, v, dist) => {
      const r = reach + Math.max(soft, 1.5), xb = Math.min(w - 1, Math.ceil(Math.max(ax, bx) + r)), yb = Math.min(h - 1, Math.ceil(Math.max(ay, by) + r));
      for (let y = Math.max(0, Math.floor(Math.min(ay, by) - r)); y <= yb; y++) for (let x = Math.max(0, Math.floor(Math.min(ax, bx) - r)); x <= xb; x++) {
        const c = cover(dist(x + 0.5, y + 0.5), soft);
        if (c > 0) put(y * w + x, v, c);
      }
    };
    const X = x => w / 2 + x * big, Y = y => h / 2 + y * big;
    const stroke = (ax, ay, bx, by, wa, wb, soft, v) => {
      ax = X(ax); ay = Y(ay); bx = X(bx); by = Y(by); wa *= big; wb *= big;
      const dx = bx - ax, dy = by - ay, q = dx * dx + dy * dy;
      each(ax, ay, bx, by, Math.max(wa, wb), soft * big, v, (x, y) => {
        const t = q > 0 ? Math.max(0, Math.min(1, ((x - ax) * dx + (y - ay) * dy) / q)) : 0, ex = x - ax - dx * t, ey = y - ay - dy * t;
        return Math.sqrt(ex * ex + ey * ey) - (wa + (wb - wa) * t);
      });
    };
    light.fill(0);
    for (let i = 0; i < s.draw.length;) {
      const op = s.draw[i], a = s.draw.slice(i + 1);
      i += 1 + (op === 'poly' ? 2 + a[1] * 2 : BASE_STROKES[op]);
      if (op === 'dot') stroke(a[0], a[1], a[0], a[1], a[2], a[2], a[3], a[4]);
      else if (op === 'line') stroke(...a.slice(0, 8));
      else if (op === 'ring') {
        const cx = X(a[0]), cy = Y(a[1]), r = a[2] * big, half = a[3] * big;
        each(cx, cy, cx, cy, r + half, a[4] * big, a[5], (x, y) => {
          let at = Math.atan2(y - cy, x - cx) / RAD;
          while (at < a[6]) at += 360;
          return at > a[7] ? 1e9 : Math.abs(Math.sqrt((x - cx) * (x - cx) + (y - cy) * (y - cy)) - r) - half;
        });
      } else if (op === 'bolt') {
        let px = a[0], py = a[1], from = 0, to = random() * 2 - 1;
        const N = 24, lx = a[2] - a[0], ly = a[3] - a[1], len = Math.sqrt(lx * lx + ly * ly);
        for (let j = 1; j <= N; j++) {
          const t = j / N, f = (j & 3) / 4;
          if (!f) { from = to; to = random() * 2 - 1; }
          const off = j === N ? 0 : a[4] * (from + (to - from) * f + (random() - 0.5) * 0.7), qx = a[0] + lx * t - ly / len * off, qy = a[1] + ly * t + lx / len * off;
          stroke(px, py, qx, qy, a[5], a[5], a[6], a[7]);
          px = qx; py = qy;
        }
      } else if (op === 'sparks') for (let j = 0; j < a[0]; j++) {
        const at = random() * 2 * Math.PI, r = a[3] * Math.sqrt(random()), z = random(), size = a[4] * (0.3 + 0.7 * z * z), x = a[1] + r * Math.cos(at), y = a[2] + r * Math.sin(at);
        stroke(x, y, x, y, size, size, a[5], a[6]);
      } else if (op === 'streaks') for (let j = 0; j < a[0]; j++) { // rain: upright lines, long and short, bright and faint
        const at = random() * 2 * Math.PI, r = a[1] * Math.sqrt(random()), z = random(), half = a[2] * (0.4 + 0.6 * random()), x = r * Math.cos(at), y = r * Math.sin(at);
        stroke(x, y - half, x, y + half, a[3] * 0.4, a[3], a[4], a[5] * (0.2 + 0.8 * z * z));
      } else if (op === 'runes') for (let j = 0; j < a[0]; j++) {
        const at = 2 * Math.PI * j / a[0], co = Math.cos(at), si = Math.sin(at);
        const spot = (u, v) => [co * (a[1] + v * a[2]) - si * u * a[2] * 0.6, si * (a[1] + v * a[2]) + co * u * a[2] * 0.6];
        for (let q = 0; q < 3; q++) {
          const u = Math.floor(random() * 3) - 1, v = Math.floor(random() * 3) - 1, down = random() < 0.5;
          stroke(...spot(u, v), ...(down ? spot(u, v > 0 ? -1 : 1) : spot(u > 0 ? -1 : 1, v)), a[3], a[3], 0, a[4]);
        }
      } else if (op === 'rays') for (let j = 0; j < a[0]; j++) {
        const at = (a[3] + a[4] * (j + (a[9] ? random() - 0.5 : 0)) / a[0]) * RAD, far = a[6] + (a[5] - a[6]) * a[9] / 100 * random(), co = Math.cos(at), si = Math.sin(at);
        stroke(a[1] + co * a[5], a[2] + si * a[5], a[1] + co * far, a[2] + si * far, a[7], 0, a[8], a[10]);
      } else if (op === 'gon') for (let j = 0; j < a[0]; j++) {
        const p = (a[2] + 360 * j / a[0]) * RAD, q = (a[2] + 360 * (j + a[3]) / a[0]) * RAD;
        stroke(a[1] * Math.cos(p), a[1] * Math.sin(p), a[1] * Math.cos(q), a[1] * Math.sin(q), a[4], a[4], a[5], a[6]);
      } else {
        const m = a[1], px = [], py = [];
        for (let j = 0; j < m; j++) { px.push(X(a[2 + j * 2])); py.push(Y(a[3 + j * 2])); }
        each(Math.min(...px), Math.min(...py), Math.max(...px), Math.max(...py), 0, 0, a[0], (x, y) => {
          let inside = false, d = 1e9;
          for (let j = 0, p = m - 1; j < m; p = j++) {
            const dx = px[p] - px[j], dy = py[p] - py[j], t = Math.max(0, Math.min(1, ((x - px[j]) * dx + (y - py[j]) * dy) / (dx * dx + dy * dy)));
            const ex = x - px[j] - dx * t, ey = y - py[j] - dy * t;
            d = Math.min(d, ex * ex + ey * ey);
            if (py[j] > y !== py[p] > y && x < dx * (y - py[j]) / dy + px[j]) inside = !inside;
          }
          return inside ? -Math.sqrt(d) : Math.sqrt(d);
        });
      }
    }
    for (let y = 0; y < h && y0 + y < H; y++) for (let x = 0; x < w && x0 + x < W; x++) {
      const o = ((y0 + y) * W + x0 + x) * 4, v = Math.round(light[y * w + x]);
      if (s.fmt === 9) rgba[o] = v;
      else if (s.fmt === 8) { rgba[o] = 255; rgba[o + 1] = v; }
      else { rgba.set(s.rgb, o); rgba[o + 3] = v; }
    }
    list.push({ image: 0, time, x: left, y: top, w: fw, h: fh });
  }
  if (s.fmt) for (let i = 3; i < rgba.length; i += 4) rgba[i] = 255;
  return { w: W, h: H, rgba, fmt: s.fmt, flags: s.flags, sheet: s.sheet ? { frames: n, w: fw, h: fh, list } : null };
}
const BASE_SHAPES = {
  'particle/light/light_shafts_6': { shape: [1.06, 0.9, 1.25, 0.8], strip: [128, 512], fmt: 8, flags: 2, across: [0,0,0,0,0,1,5,11,19,28,36,39,37,30,24,21,23,27,34,43,51,56,56,50,40,28,17,10,5,2,0,0,0], along: [0,0,15,30,45,58,64,61,58,55,50,44,39,33,28,23,19,16,13,10,7,5,4,3,2,1,1,0,0,0,0,0,0] },
  'particle/light/light_shafts_0': { shape: [1, 0.8], strip: [256, 512], fmt: 8, flags: 2, across: [0,0,0,0,1,1,3,5,7,10,16,25,41,61,69,67,78,84,87,89,74,61,40,27,17,11,7,2,0,0,0,0,0], along: [0,7,25,51,67,70,69,66,62,57,52,47,42,37,33,28,25,22,19,16,14,13,11,10,8,7,6,5,3,2,1,0,0] },
  'particle/light/light_shafts_1': { size: [256, 512], fmt: 8, flags: 2, draw: ['line', 0, -1640, 0, 2300, 26, 0, 40, 105, 'line', 0, -1640, 480, 1300, 24, 0, 40, 75, 'line', 0, -1640, -640, 700, 24, 0, 40, 70, 'line', 0, -1640, 60, 900, 40, 0, 50, 60,
    'rays', 16, 0, -1700, 44, 98, 160, 1250, 40, 90, 60, 26, 'rays', 12, 0, -1700, 60, 64, 160, 1900, 30, 70, 60, 34] },
  'particle/beam/beam_1': { strip: [32, 128], fmt: 8, flags: 2, across: [0,0,11,19,27,35,45,56,66,77,88,99,110,119,128,135,135,135,128,119,109,99,88,77,66,56,45,35,27,19,11,0,0], along: [0,8,15,22,30,38,48,57,67,76,85,94,101,108,112,112,112,112,112,108,101,94,85,76,67,57,48,38,30,22,15,8,0] },
  'particle/beam/beam_2_fade': { strip: [32, 128], fmt: 8, flags: 2, across: [0,0,1,1,2,4,6,9,11,13,15,17,19,21,22,113,113,113,22,21,19,17,15,13,11,9,7,4,2,1,1,0,0], along: [0,0,1,3,5,7,10,13,16,18,22,25,28,30,33,33,34,34,33,30,28,24,22,18,16,13,10,7,5,3,1,0,0] },
  'particle/drop': { shape: [1.12, 0.62], strip: [32, 128], fmt: 0, flags: 2, rgb: [253,253,253], across: [0,0,0,1,4,8,15,28,45,63,80,97,110,120,127,129,128,128,123,114,100,83,64,45,28,14,7,3,1,0,0,0,0], along: [0,5,26,64,101,123,127,121,111,103,95,87,77,68,61,55,49,46,42,38,33,28,23,19,15,11,8,6,3,1,1,0,0] },
  'particle/drop_normal': { size: [32, 128], fmt: 0, flags: 2, rough: 0.57, slope: [-0, 0.009, 4.661, -0.187],
    curves: [[0,236,232,223,210,197,177,148,105,70,49,32,21,14,8,4,1], [0,128,128,128,128,128,128,128,128,128,128,128,128,128,128,128,128], [0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0], [0,156,148,140,139,141,135,130,119,111,103,105,106,108,107,108,115]],
    frames: [[0.469, 0.33, -1.568, 0.718, 0.133, 1]] },
  'particle/fog/fog1': { art: 'threads', size: [1024, 1024], fmt: 9, flags: 0, sheet: [8,128,128,0.0156], rough: 1.14,
    curves: [[7,12,19,26,36,39,40,33,23,13,8,4,2,1,1,1,0]],
    frames: [[0.59, 0.48, 0.63, 0.21, 0.143, 1], [0.589, 0.477, 0.669, 0.209, 0.144, 1], [0.586, 0.474, 0.711, 0.207, 0.145, 1.01], [0.584, 0.471, 0.754, 0.206, 0.146, 1.02], [0.582, 0.468, 0.797, 0.205, 0.146, 1.02], [0.579, 0.465, 0.841, 0.205, 0.147, 1.03], [0.576, 0.463, 0.883, 0.204, 0.147, 1.04], [0.573, 0.461, 0.921, 0.204, 0.148, 1.05], [0.569, 0.459, 0.961, 0.204, 0.148, 1.06], [0.566, 0.457, 0.999, 0.204, 0.149, 1.07], [0.562, 0.455, 1.034, 0.204, 0.149, 1.08], [0.558, 0.453, 1.072, 0.205, 0.15, 1.08], [0.554, 0.451, 1.105, 0.205, 0.15, 1.09], [0.55, 0.45, 1.142, 0.206, 0.151, 1.1], [0.545, 0.45, 1.171, 0.206, 0.151, 1.11], [0.541, 0.449, 1.209, 0.207, 0.152, 1.12], [0.537, 0.449, 1.242, 0.208, 0.152, 1.13], [0.533, 0.449, 1.271, 0.209, 0.153, 1.14], [0.528, 0.449, 1.296, 0.21, 0.154, 1.14], [0.524, 0.45, 1.323, 0.211, 0.155, 1.15], [0.52, 0.451, 1.35, 0.212, 0.156, 1.15], [0.515, 0.453, 1.372, 0.213, 0.157, 1.16], [0.512, 0.453, 1.391, 0.214, 0.159, 1.16], [0.508, 0.454, 1.407, 0.215, 0.16, 1.15], [0.505, 0.455, 1.423, 0.216, 0.161, 1.15], [0.502, 0.456, 1.436, 0.218, 0.163, 1.15], [0.499, 0.457, 1.448, 0.219, 0.165, 1.14], [0.497, 0.458, 1.456, 0.22, 0.167, 1.14], [0.494, 0.459, 1.458, 0.22, 0.169, 1.13], [0.493, 0.46, 1.469, 0.222, 0.171, 1.12], [0.491, 0.461, 1.473, 0.222, 0.173, 1.12], [0.49, 0.462, 1.478, 0.223, 0.175, 1.11], [0.489, 0.463, 1.479, 0.224, 0.177, 1.1], [0.489, 0.464, 1.468, 0.224, 0.18, 1.07], [0.49, 0.466, 1.439, 0.224, 0.183, 1.04], [0.491, 0.468, 1.414, 0.224, 0.186, 1.01], [0.492, 0.47, 1.37, 0.223, 0.189, 0.98], [0.494, 0.472, 1.327, 0.223, 0.192, 0.96], [0.497, 0.474, 1.261, 0.222, 0.194, 0.94], [0.5, 0.476, 1.182, 0.222, 0.196, 0.92], [0.503, 0.478, 1.074, 0.222, 0.197, 0.89], [0.507, 0.48, 0.98, 0.222, 0.198, 0.88], [0.51, 0.482, 0.88, 0.223, 0.199, 0.86], [0.514, 0.483, 0.77, 0.224, 0.199, 0.85], [0.519, 0.485, 0.673, 0.225, 0.197, 0.84], [0.524, 0.487, 0.607, 0.227, 0.196, 0.84], [0.529, 0.489, 0.549, 0.228, 0.194, 0.83], [0.533, 0.49, 0.505, 0.23, 0.192, 0.83], [0.536, 0.49, 0.484, 0.231, 0.191, 0.84], [0.543, 0.493, 0.446, 0.232, 0.184, 0.83], [0.547, 0.493, 0.428, 0.233, 0.182, 0.84], [0.552, 0.494, 0.411, 0.234, 0.179, 0.85], [0.554, 0.494, 0.402, 0.234, 0.177, 0.85], [0.56, 0.495, 0.397, 0.234, 0.171, 0.87], [0.562, 0.495, 0.397, 0.233, 0.171, 0.88], [0.567, 0.495, 0.397, 0.232, 0.166, 0.89], [0.569, 0.494, 0.404, 0.23, 0.166, 0.9], [0.574, 0.493, 0.418, 0.229, 0.16, 0.91], [0.576, 0.492, 0.433, 0.227, 0.158, 0.91], [0.581, 0.491, 0.457, 0.224, 0.152, 0.94], [0.582, 0.489, 0.481, 0.222, 0.153, 0.94], [0.588, 0.487, 0.51, 0.218, 0.145, 0.97], [0.59, 0.485, 0.546, 0.215, 0.142, 0.99], [0.591, 0.483, 0.586, 0.213, 0.141, 1]] },
  'particle/fog/fog3': { art: 'threads', size: [1024, 1024], fmt: 8, flags: 0, sheet: [8,128,128,0.0156], rough: 0.64,
    curves: [[122,122,123,122,120,117,116,117,117,112,102,89,84,83,82,80,70], [24,24,25,24,23,22,22,20,16,11,6,2,1,1,1,0,0]],
    frames: [[0.505, 0.837, 0.178, 0.052, 0.049, 0.19], [0.501, 0.834, 0.248, 0.055, 0.052, 0.26], [0.5, 0.827, 0.066, 0.063, 0.061, 0.42], [0.502, 0.819, 0.055, 0.067, 0.062, 0.47], [0.499, 0.811, 0.099, 0.07, 0.067, 0.64], [0.501, 0.798, -0.059, 0.074, 0.07, 0.81], [0.5, 0.792, 0.065, 0.076, 0.072, 0.91], [0.499, 0.786, 0.077, 0.078, 0.073, 1.02], [0.498, 0.777, 0.093, 0.08, 0.075, 1.11], [0.501, 0.769, 0.059, 0.082, 0.077, 1.17], [0.5, 0.761, 0.146, 0.084, 0.078, 1.27], [0.502, 0.751, 0.207, 0.086, 0.08, 1.34], [0.503, 0.743, 0.073, 0.09, 0.081, 1.4], [0.502, 0.733, 0.16, 0.093, 0.081, 1.46], [0.503, 0.723, 0.196, 0.096, 0.082, 1.52], [0.504, 0.712, 0.256, 0.099, 0.081, 1.58], [0.503, 0.701, 0.263, 0.104, 0.081, 1.66], [0.502, 0.69, 0.263, 0.108, 0.08, 1.75], [0.501, 0.679, 0.244, 0.113, 0.08, 1.79], [0.501, 0.667, 0.216, 0.118, 0.08, 1.8], [0.499, 0.654, 0.201, 0.124, 0.081, 1.8], [0.501, 0.64, 0.155, 0.13, 0.083, 1.78], [0.503, 0.626, 0.131, 0.136, 0.084, 1.76], [0.505, 0.611, 0.108, 0.143, 0.085, 1.74], [0.508, 0.599, 0.088, 0.15, 0.088, 1.68], [0.509, 0.585, 0.067, 0.158, 0.091, 1.64], [0.508, 0.573, 0.054, 0.166, 0.094, 1.57], [0.508, 0.562, 0.043, 0.172, 0.098, 1.53], [0.507, 0.552, 0.036, 0.178, 0.102, 1.47], [0.507, 0.543, 0.029, 0.181, 0.106, 1.43], [0.506, 0.536, 0.021, 0.182, 0.109, 1.4], [0.506, 0.531, 0.01, 0.181, 0.114, 1.36], [0.506, 0.525, 0.002, 0.18, 0.117, 1.33], [0.504, 0.521, -0.002, 0.177, 0.122, 1.3], [0.503, 0.518, -0.008, 0.172, 0.127, 1.27], [0.5, 0.517, -0.001, 0.167, 0.132, 1.25], [0.497, 0.516, 0.029, 0.161, 0.136, 1.25], [0.493, 0.515, 0.098, 0.155, 0.139, 1.26], [0.49, 0.513, 0.381, 0.149, 0.14, 1.27], [0.486, 0.513, 0.885, 0.149, 0.136, 1.29], [0.485, 0.512, 1.068, 0.151, 0.129, 1.33], [0.485, 0.513, 1.157, 0.153, 0.122, 1.39], [0.487, 0.516, 1.246, 0.155, 0.117, 1.45], [0.49, 0.519, 1.338, 0.159, 0.113, 1.45], [0.493, 0.521, 1.405, 0.164, 0.109, 1.39], [0.494, 0.518, 1.446, 0.169, 0.107, 1.26], [0.495, 0.511, 1.475, 0.174, 0.105, 1.08], [0.496, 0.503, 1.496, 0.178, 0.105, 0.89], [0.497, 0.494, 1.512, 0.183, 0.105, 0.72], [0.498, 0.485, 1.524, 0.187, 0.106, 0.57], [0.499, 0.476, 1.534, 0.192, 0.106, 0.44], [0.5, 0.468, 1.543, 0.196, 0.106, 0.34], [0.503, 0.46, 1.554, 0.2, 0.106, 0.26], [0.506, 0.454, 1.56, 0.205, 0.104, 0.19], [0.507, 0.449, 1.561, 0.209, 0.104, 0.14], [0.508, 0.447, 1.558, 0.213, 0.103, 0.1], [0.51, 0.45, 1.557, 0.216, 0.103, 0.06], [0.51, 0.463, 1.556, 0.218, 0.102, 0.04], [0.508, 0.477, 1.54, 0.215, 0.099, 0.02], [0.499, 0.495, 1.467, 0.206, 0.093, 0.02], [0.494, 0.496, 1.412, 0.199, 0.084, 0.01], [0.49, 0.503, 1.332, 0.181, 0.08, 0.01], [0.492, 0.556, 0.745, 0.119, 0.036, 0.01], [0.535, 0.592, 0.638, 0.087, 0.026, 0]] },
  'particle/smoke/smoke2': { art: 'puffs', size: [1024, 1024], fmt: 8, flags: 0, sheet: [8,128,128,0.0156], rough: 0.81,
    curves: [[245,245,243,242,241,241,241,241,241,241,241,240,240,240,236,225,223], [244,244,244,242,241,236,225,204,167,117,75,42,25,10,1,0,0]],
    frames: [[0.524, 0.524, 0.844, 0.222, 0.203, 0.99], [0.524, 0.524, 0.852, 0.223, 0.204, 0.99], [0.524, 0.524, 0.858, 0.223, 0.204, 0.99], [0.524, 0.524, 0.866, 0.223, 0.205, 0.99], [0.524, 0.524, 0.875, 0.224, 0.205, 0.99], [0.523, 0.524, 0.884, 0.224, 0.206, 0.99], [0.523, 0.524, 0.894, 0.224, 0.206, 0.99], [0.522, 0.524, 0.902, 0.224, 0.207, 0.99], [0.521, 0.524, 0.908, 0.224, 0.207, 0.99], [0.52, 0.524, 0.917, 0.224, 0.207, 1], [0.519, 0.525, 0.926, 0.225, 0.208, 1], [0.518, 0.525, 0.938, 0.225, 0.208, 1], [0.518, 0.525, 0.951, 0.225, 0.209, 1], [0.517, 0.526, 0.966, 0.225, 0.209, 1.01], [0.516, 0.526, 0.983, 0.226, 0.21, 1.01], [0.515, 0.526, 1.001, 0.226, 0.21, 1.01], [0.515, 0.526, 1.018, 0.226, 0.21, 1.01], [0.514, 0.526, 1.038, 0.226, 0.211, 1.01], [0.513, 0.527, 1.06, 0.226, 0.211, 1.02], [0.512, 0.527, 1.084, 0.227, 0.212, 1.02], [0.512, 0.527, 1.11, 0.227, 0.212, 1.02], [0.511, 0.527, 1.135, 0.226, 0.212, 1.01], [0.51, 0.527, 1.159, 0.226, 0.212, 1.01], [0.51, 0.527, 1.184, 0.226, 0.211, 1], [0.509, 0.527, 1.212, 0.226, 0.211, 1], [0.509, 0.527, 1.236, 0.226, 0.211, 1], [0.508, 0.527, 1.262, 0.225, 0.21, 0.99], [0.508, 0.527, 1.285, 0.225, 0.21, 0.99], [0.507, 0.527, 1.305, 0.225, 0.209, 0.99], [0.507, 0.527, 1.32, 0.224, 0.209, 0.98], [0.507, 0.527, 1.333, 0.224, 0.208, 0.98], [0.506, 0.527, 1.343, 0.224, 0.207, 0.98], [0.506, 0.527, 1.347, 0.223, 0.207, 0.98], [0.507, 0.527, 1.353, 0.223, 0.206, 0.98], [0.507, 0.527, 1.354, 0.222, 0.206, 0.98], [0.507, 0.527, 1.354, 0.222, 0.205, 0.99], [0.508, 0.528, 1.352, 0.221, 0.204, 0.99], [0.508, 0.527, 1.35, 0.22, 0.204, 0.99], [0.509, 0.527, 1.348, 0.22, 0.203, 1], [0.51, 0.527, 1.343, 0.219, 0.202, 1], [0.511, 0.527, 1.341, 0.218, 0.202, 1], [0.511, 0.527, 1.336, 0.217, 0.201, 1], [0.512, 0.527, 1.336, 0.216, 0.201, 1], [0.513, 0.527, 1.328, 0.215, 0.2, 1], [0.514, 0.527, 1.314, 0.215, 0.2, 1], [0.515, 0.527, 1.299, 0.214, 0.199, 1], [0.516, 0.527, 1.284, 0.214, 0.199, 1], [0.516, 0.527, 1.266, 0.213, 0.199, 1], [0.517, 0.527, 1.238, 0.213, 0.199, 1], [0.518, 0.526, 1.207, 0.213, 0.198, 1], [0.519, 0.526, 1.173, 0.212, 0.198, 1.01], [0.52, 0.526, 1.136, 0.212, 0.198, 1.01], [0.521, 0.525, 1.104, 0.212, 0.198, 1.01], [0.521, 0.525, 1.07, 0.212, 0.198, 1.01], [0.522, 0.525, 1.036, 0.213, 0.198, 1.01], [0.522, 0.525, 1.004, 0.213, 0.199, 1.01], [0.523, 0.524, 0.972, 0.214, 0.199, 1.01], [0.523, 0.524, 0.95, 0.215, 0.199, 1.01], [0.523, 0.524, 0.926, 0.215, 0.2, 1.01], [0.523, 0.524, 0.905, 0.216, 0.2, 1.01], [0.523, 0.524, 0.884, 0.218, 0.201, 1.01], [0.524, 0.524, 0.869, 0.219, 0.201, 1], [0.524, 0.524, 0.861, 0.22, 0.202, 1], [0.524, 0.524, 0.851, 0.221, 0.202, 1]] },
  'particle/smoke/smoke2light': { art: 'lit', size: [512, 512], fmt: 8, flags: 0, sheet: [8,64,64,0.0156], rough: 0.82,
    curves: [[187,175,159,147,139,134,136,134,132,134,138,124,120,125,91,5,8], [244,244,244,242,240,236,225,203,166,117,74,42,25,12,1,0,0]],
    frames: [[0.52, 0.52, 0.844, 0.222, 0.203, 0.99], [0.52, 0.52, 0.851, 0.223, 0.204, 0.99], [0.52, 0.52, 0.858, 0.223, 0.204, 0.99], [0.52, 0.52, 0.868, 0.223, 0.205, 0.99], [0.52, 0.52, 0.877, 0.223, 0.205, 0.99], [0.519, 0.52, 0.885, 0.224, 0.206, 0.99], [0.519, 0.52, 0.895, 0.224, 0.206, 0.99], [0.518, 0.52, 0.904, 0.224, 0.207, 0.99], [0.517, 0.52, 0.91, 0.224, 0.207, 0.99], [0.516, 0.521, 0.918, 0.224, 0.207, 1], [0.515, 0.521, 0.927, 0.224, 0.208, 1], [0.514, 0.521, 0.942, 0.225, 0.208, 1], [0.514, 0.521, 0.956, 0.225, 0.209, 1], [0.513, 0.522, 0.97, 0.225, 0.209, 1], [0.512, 0.522, 0.985, 0.225, 0.209, 1.01], [0.511, 0.522, 1.003, 0.226, 0.21, 1.01], [0.511, 0.522, 1.02, 0.226, 0.21, 1.01], [0.51, 0.523, 1.039, 0.226, 0.211, 1.01], [0.509, 0.523, 1.061, 0.226, 0.211, 1.02], [0.509, 0.523, 1.085, 0.226, 0.211, 1.02], [0.508, 0.523, 1.112, 0.226, 0.212, 1.02], [0.507, 0.523, 1.136, 0.226, 0.212, 1.01], [0.506, 0.523, 1.159, 0.226, 0.211, 1.01], [0.506, 0.523, 1.185, 0.226, 0.211, 1], [0.505, 0.523, 1.212, 0.226, 0.211, 1], [0.505, 0.523, 1.237, 0.225, 0.211, 1], [0.504, 0.523, 1.261, 0.225, 0.21, 0.99], [0.504, 0.523, 1.285, 0.225, 0.21, 0.99], [0.503, 0.523, 1.305, 0.225, 0.209, 0.99], [0.503, 0.523, 1.319, 0.224, 0.209, 0.98], [0.503, 0.523, 1.331, 0.224, 0.208, 0.98], [0.502, 0.523, 1.34, 0.223, 0.207, 0.98], [0.502, 0.523, 1.344, 0.223, 0.207, 0.98], [0.503, 0.523, 1.352, 0.223, 0.206, 0.98], [0.503, 0.523, 1.358, 0.222, 0.205, 0.98], [0.503, 0.524, 1.354, 0.222, 0.205, 0.99], [0.504, 0.524, 1.351, 0.221, 0.204, 0.99], [0.504, 0.524, 1.348, 0.22, 0.203, 0.99], [0.505, 0.524, 1.345, 0.219, 0.203, 1], [0.506, 0.524, 1.34, 0.219, 0.202, 1], [0.506, 0.523, 1.34, 0.218, 0.202, 1], [0.507, 0.523, 1.335, 0.217, 0.201, 1], [0.508, 0.523, 1.337, 0.216, 0.201, 1], [0.509, 0.523, 1.327, 0.215, 0.2, 1], [0.51, 0.523, 1.313, 0.215, 0.2, 1], [0.511, 0.523, 1.301, 0.214, 0.199, 1], [0.512, 0.523, 1.285, 0.214, 0.199, 1], [0.513, 0.523, 1.265, 0.213, 0.199, 1], [0.514, 0.523, 1.242, 0.213, 0.198, 1], [0.514, 0.523, 1.208, 0.213, 0.198, 1], [0.515, 0.522, 1.173, 0.212, 0.198, 1], [0.516, 0.522, 1.136, 0.212, 0.198, 1.01], [0.517, 0.521, 1.107, 0.212, 0.198, 1.01], [0.517, 0.521, 1.069, 0.212, 0.198, 1.01], [0.518, 0.521, 1.033, 0.213, 0.198, 1.01], [0.518, 0.521, 1.003, 0.213, 0.199, 1.01], [0.519, 0.52, 0.974, 0.214, 0.199, 1.01], [0.519, 0.52, 0.95, 0.214, 0.199, 1.01], [0.519, 0.52, 0.927, 0.215, 0.199, 1.01], [0.519, 0.52, 0.91, 0.216, 0.2, 1.01], [0.519, 0.52, 0.884, 0.217, 0.201, 1], [0.52, 0.52, 0.87, 0.219, 0.201, 1], [0.52, 0.52, 0.863, 0.22, 0.202, 1], [0.52, 0.52, 0.853, 0.221, 0.202, 1]] },
  'particle/debris/debris1': { art: 'shard', size: [1024, 128], fmt: 9, flags: 2, sheet: [8,128,128,0], rough: 1.03,
    curves: [[255,255,250,240,234,226,210,173,137,97,51,18,8,2,1,0,0]],
    frames: [[0.515, 0.489, 1.038, 0.13, 0.066, 1.32], [0.519, 0.495, -0.288, 0.098, 0.041, 1.22], [0.583, 0.468, 0.948, 0.079, 0.054, 0.92], [0.613, 0.474, -0.191, 0.088, 0.059, 1.36], [0.573, 0.524, 0.334, 0.111, 0.084, 0.54], [0.768, 0.489, -0.243, 0.041, 0.018, 1.35], [0.689, 0.516, -1.131, 0.067, 0.046, 0.65], [0.598, 0.513, 0.668, 0.044, 0.03, 1.18]] },
  'particle/nature/rosepetals': { art: 'petal', size: [512, 128], fmt: 0, flags: 0, sheet: [4,102.5,128,0.2], rough: 0.86,
    curves: [[234,234,235,234,234,234,233,233,233,231,231,232,232,226,219,227,230], [186,186,186,184,184,185,184,183,180,173,175,175,185,191,186,201,205], [200,200,200,199,199,199,198,196,191,183,185,188,196,197,189,205,208], [255,255,255,250,245,244,243,239,221,164,100,36,10,6,4,2,0]],
    frames: [[0.525, 0.538, 1.551, 0.305, 0.155, 1.07], [0.396, 0.438, -0.958, 0.374, 0.08, 0.76], [0.455, 0.475, 0.75, 0.229, 0.203, 1.06], [0.574, 0.567, 1.019, 0.328, 0.087, 0.92], [0.525, 0.538, 1.551, 0.305, 0.155, 1.07]] },
  'particle/nature/leaves1': { art: 'maple', size: [512, 512], fmt: 0, flags: 0, sheet: [5,85.334,102.4,0.0333], rough: 0.88,
    curves: [[212,213,214,213,211,209,207,204,204,204,201,198,197,188,179,200,201], [91,91,92,92,87,81,82,77,77,76,74,71,71,72,88,99,141], [70,70,69,68,63,59,62,58,59,59,57,53,51,53,74,85,133], [255,254,253,253,253,249,243,232,201,155,93,32,11,4,1,0,0]],
    frames: [[0.453, 0.489, -0.082, 0.186, 0.089, 1], [0.447, 0.469, 0.069, 0.19, 0.044, 0.93], [0.512, 0.464, 0.173, 0.219, 0.026, 0.78], [0.491, 0.453, 0.332, 0.2, 0.062, 1], [0.487, 0.451, 0.52, 0.199, 0.102, 1.01], [0.48, 0.473, 1.088, 0.22, 0.149, 1.02], [0.481, 0.491, 1.295, 0.237, 0.154, 1.02], [0.47, 0.509, 1.401, 0.248, 0.154, 1.03], [0.474, 0.524, 1.466, 0.251, 0.154, 1.03], [0.48, 0.53, 1.506, 0.247, 0.15, 1.04], [0.491, 0.516, 1.518, 0.214, 0.136, 1.03], [0.509, 0.503, 1.528, 0.187, 0.128, 1.01], [0.517, 0.483, -1.536, 0.153, 0.123, 0.97], [0.544, 0.456, -0.67, 0.124, 0.112, 0.87], [0.566, 0.413, -0.022, 0.133, 0.088, 0.58], [0.479, 0.398, 0.007, 0.125, 0.099, 0.82], [0.498, 0.392, -0.965, 0.137, 0.123, 0.98], [0.502, 0.395, -1.261, 0.17, 0.132, 1.02], [0.512, 0.408, -1.331, 0.199, 0.139, 1.03], [0.518, 0.43, -1.358, 0.221, 0.146, 1.04], [0.512, 0.478, -1.362, 0.245, 0.16, 1.03], [0.51, 0.5, -1.319, 0.244, 0.166, 1.03], [0.494, 0.515, -1.226, 0.235, 0.169, 1.02], [0.489, 0.521, -1.024, 0.22, 0.168, 1.01], [0.481, 0.516, -0.665, 0.204, 0.156, 1.01], [0.453, 0.489, -0.082, 0.186, 0.089, 1], [0.447, 0.469, 0.069, 0.19, 0.044, 0.93], [0.512, 0.464, 0.173, 0.219, 0.026, 0.78], [0.491, 0.453, 0.332, 0.2, 0.062, 1], [0.487, 0.451, 0.52, 0.199, 0.102, 1.01]] },
  'particle/nature/leaves2': { art: 'maple', size: [512, 512], fmt: 0, flags: 0, sheet: [5,85.334,102.4,0.0333], rough: 1.01,
    curves: [[225,222,219,216,210,204,199,194,193,190,185,179,175,171,168,154,160], [121,113,107,106,100,95,91,89,89,87,84,81,79,81,88,89,111], [105,97,88,87,81,78,75,74,74,74,73,69,67,69,78,81,106], [241,245,246,247,245,238,227,208,176,131,78,38,16,6,2,1,0]],
    frames: [[0.544, 0.491, 0.078, 0.22, 0.088, 1.09], [0.541, 0.498, 0.337, 0.225, 0.084, 1.09], [0.519, 0.504, 0.57, 0.233, 0.076, 1.08], [0.502, 0.507, 0.779, 0.243, 0.068, 1.07], [0.482, 0.503, 0.975, 0.253, 0.059, 1.04], [0.439, 0.476, 1.329, 0.267, 0.049, 0.88], [0.443, 0.468, 1.489, 0.267, 0.048, 0.87], [0.438, 0.462, -1.482, 0.259, 0.047, 0.92], [0.439, 0.468, -1.315, 0.256, 0.05, 0.96], [0.433, 0.469, -1.141, 0.25, 0.057, 0.97], [0.412, 0.445, -0.766, 0.232, 0.074, 0.96], [0.415, 0.43, -0.558, 0.222, 0.081, 0.97], [0.412, 0.413, -0.332, 0.213, 0.087, 0.97], [0.424, 0.398, -0.085, 0.207, 0.09, 0.97], [0.442, 0.383, 0.181, 0.204, 0.09, 0.96], [0.484, 0.372, 0.69, 0.214, 0.08, 0.96], [0.515, 0.376, 0.914, 0.227, 0.07, 0.95], [0.532, 0.39, 1.116, 0.244, 0.059, 0.93], [0.558, 0.422, 1.297, 0.265, 0.049, 0.89], [0.572, 0.478, 1.464, 0.282, 0.043, 0.82], [0.532, 0.562, -1.326, 0.247, 0.047, 0.86], [0.532, 0.527, -1.127, 0.25, 0.054, 0.98], [0.528, 0.502, -0.929, 0.245, 0.064, 1.03], [0.537, 0.489, -0.714, 0.236, 0.075, 1.06], [0.546, 0.483, -0.47, 0.225, 0.083, 1.07], [0.544, 0.491, 0.078, 0.22, 0.088, 1.09], [0.541, 0.498, 0.337, 0.225, 0.084, 1.09], [0.519, 0.504, 0.57, 0.233, 0.076, 1.08], [0.502, 0.507, 0.779, 0.243, 0.068, 1.07], [0.482, 0.503, 0.975, 0.253, 0.059, 1.04]] },
  'particle/nature/leaves3': { art: 'maple', size: [512, 512], fmt: 0, flags: 0, sheet: [5,85.334,102.4,0.0333], rough: 0.94,
    curves: [[222,214,207,200,197,194,187,185,184,182,178,176,175,177,174,183,183], [154,149,143,138,136,132,127,123,121,118,114,114,114,116,118,126,127], [39,35,29,21,18,19,20,17,16,15,13,12,9,11,23,26,34], [254,253,253,252,251,247,242,226,195,151,90,35,12,4,1,0,0]],
    frames: [[0.54, 0.518, 0.024, 0.193, 0.12, 0.99], [0.54, 0.536, 0.374, 0.197, 0.154, 1], [0.523, 0.545, 0.898, 0.212, 0.169, 1.01], [0.514, 0.544, 1.2, 0.233, 0.17, 1.02], [0.502, 0.532, 1.378, 0.248, 0.166, 1.03], [0.471, 0.487, -1.494, 0.257, 0.151, 1.03], [0.467, 0.457, -1.356, 0.252, 0.141, 1.02], [0.454, 0.429, -1.197, 0.243, 0.132, 0.99], [0.455, 0.404, -1.033, 0.231, 0.123, 0.95], [0.457, 0.385, -0.856, 0.215, 0.114, 0.89], [0.472, 0.367, -0.368, 0.19, 0.094, 0.81], [0.514, 0.374, -0.064, 0.196, 0.077, 0.86], [0.545, 0.38, 0.16, 0.197, 0.077, 0.95], [0.577, 0.39, 0.392, 0.202, 0.088, 0.94], [0.594, 0.404, 0.613, 0.211, 0.097, 0.96], [0.568, 0.421, 0.905, 0.239, 0.114, 1.02], [0.556, 0.429, 1.049, 0.246, 0.127, 1.04], [0.533, 0.434, 1.206, 0.249, 0.14, 1.05], [0.524, 0.435, 1.382, 0.248, 0.149, 1.05], [0.52, 0.434, -1.564, 0.243, 0.153, 1.04], [0.508, 0.428, -1.054, 0.224, 0.137, 1.03], [0.513, 0.431, -0.787, 0.215, 0.113, 1.03], [0.507, 0.44, -0.569, 0.211, 0.076, 1.03], [0.509, 0.457, -0.403, 0.212, 0.034, 1], [0.539, 0.466, -0.272, 0.204, 0.031, 0.76], [0.54, 0.518, 0.024, 0.193, 0.12, 0.99], [0.54, 0.536, 0.374, 0.197, 0.154, 1], [0.523, 0.545, 0.898, 0.212, 0.169, 1.01], [0.514, 0.544, 1.2, 0.233, 0.17, 1.02], [0.502, 0.532, 1.378, 0.248, 0.166, 1.03]] },
  'particle/nature/leaves5': { art: 'toothed', size: [512, 256], fmt: 0, flags: 0, sheet: [5,85.334,51.2,0.0333], rough: 0.73,
    curves: [[181,180,183,184,187,190,193,193,193,195,192,188,183,186,190,204,210], [79,79,79,79,81,82,83,83,83,86,87,85,85,89,93,112,136], [50,51,51,52,53,54,54,55,55,57,57,56,57,59,63,74,96], [247,249,249,249,247,247,246,242,228,182,91,24,6,3,2,1,0]],
    frames: [[0.461, 0.543, 0.213, 0.214, 0.073, 1.06], [0.475, 0.557, 0.219, 0.213, 0.084, 1.07], [0.48, 0.569, 0.237, 0.21, 0.092, 1.08], [0.496, 0.575, 0.269, 0.206, 0.096, 1.08], [0.51, 0.573, 0.302, 0.202, 0.095, 1.08], [0.511, 0.539, 0.343, 0.186, 0.082, 1.05], [0.503, 0.505, 0.371, 0.173, 0.073, 1.01], [0.467, 0.456, 0.45, 0.151, 0.066, 0.94], [0.476, 0.421, 0.393, 0.168, 0.063, 0.67], [0.544, 0.427, 0.354, 0.202, 0.059, 0.54], [0.616, 0.484, 0.342, 0.164, 0.071, 0.66], [0.61, 0.502, 0.343, 0.142, 0.079, 0.79], [0.57, 0.512, 0.389, 0.136, 0.083, 0.92], [0.539, 0.523, 0.472, 0.137, 0.086, 1.02], [0.506, 0.531, 0.548, 0.146, 0.088, 1.06], [0.424, 0.525, 0.502, 0.167, 0.096, 1.07], [0.396, 0.534, 0.403, 0.173, 0.1, 1.05], [0.367, 0.546, 0.314, 0.177, 0.101, 1.04], [0.362, 0.554, 0.278, 0.179, 0.097, 1.02], [0.365, 0.554, 0.294, 0.178, 0.086, 1], [0.386, 0.547, 0.333, 0.182, 0.047, 0.96], [0.429, 0.554, 0.322, 0.204, 0.025, 0.89], [0.535, 0.585, 0.297, 0.236, 0.014, 0.77], [0.47, 0.543, 0.258, 0.228, 0.026, 0.97], [0.457, 0.531, 0.238, 0.219, 0.044, 1.01], [0.461, 0.543, 0.213, 0.214, 0.073, 1.06], [0.475, 0.557, 0.219, 0.213, 0.084, 1.07], [0.48, 0.569, 0.237, 0.21, 0.092, 1.08], [0.496, 0.575, 0.269, 0.206, 0.096, 1.08], [0.51, 0.573, 0.302, 0.202, 0.095, 1.08]] },
  'particle/nature/leaves6': { art: 'toothed', size: [512, 256], fmt: 0, flags: 0, sheet: [5,85.334,51.2,0.0333], rough: 0.8,
    curves: [[131,132,134,134,135,137,137,137,137,137,135,131,131,130,143,152,165], [67,67,68,69,69,70,70,71,71,71,70,68,69,74,81,101,140], [49,50,50,50,51,51,52,52,52,52,52,52,53,57,66,87,130], [255,255,254,254,253,253,251,245,229,183,96,35,10,2,1,0,0]],
    frames: [[0.48, 0.547, -0.112, 0.223, 0.064, 1], [0.48, 0.542, -0.123, 0.224, 0.045, 0.94], [0.488, 0.537, -0.15, 0.23, 0.027, 0.79], [0.452, 0.549, -0.195, 0.225, 0.016, 0.85], [0.426, 0.57, -0.202, 0.208, 0.032, 0.97], [0.443, 0.609, -0.255, 0.219, 0.071, 1.02], [0.466, 0.612, -0.256, 0.222, 0.088, 1.03], [0.487, 0.601, -0.227, 0.222, 0.098, 1.04], [0.524, 0.573, -0.185, 0.218, 0.106, 1.05], [0.56, 0.536, -0.12, 0.208, 0.109, 1.04], [0.601, 0.469, 0.043, 0.183, 0.106, 1.01], [0.608, 0.434, 0.062, 0.184, 0.1, 0.97], [0.583, 0.399, 0.021, 0.195, 0.093, 0.95], [0.559, 0.37, -0.033, 0.204, 0.085, 0.95], [0.527, 0.354, -0.096, 0.211, 0.077, 0.96], [0.439, 0.368, -0.221, 0.213, 0.067, 0.97], [0.402, 0.407, -0.263, 0.203, 0.067, 0.96], [0.361, 0.455, -0.286, 0.189, 0.071, 0.97], [0.363, 0.483, -0.34, 0.187, 0.077, 0.99], [0.384, 0.501, -0.383, 0.196, 0.083, 1.01], [0.428, 0.554, -0.323, 0.206, 0.101, 1.05], [0.455, 0.573, -0.25, 0.21, 0.107, 1.05], [0.464, 0.586, -0.18, 0.215, 0.107, 1.05], [0.479, 0.589, -0.135, 0.22, 0.102, 1.05], [0.489, 0.584, -0.116, 0.222, 0.092, 1.05], [0.48, 0.547, -0.112, 0.223, 0.064, 1], [0.48, 0.542, -0.123, 0.224, 0.045, 0.94], [0.488, 0.537, -0.15, 0.23, 0.027, 0.79], [0.452, 0.549, -0.195, 0.225, 0.016, 0.85], [0.426, 0.57, -0.202, 0.208, 0.032, 0.97]] },
  'particle/nature/leaves7': { art: 'oak', size: [512, 512], fmt: 0, flags: 0, sheet: [5,85.334,102.4,0.0333], rough: 0.96,
    curves: [[72,75,76,77,79,81,81,81,83,82,83,86,86,80,85,105,127], [109,113,115,117,119,121,120,120,122,121,120,125,123,115,116,135,150], [41,44,45,46,47,49,48,47,48,47,46,49,48,47,56,80,107], [254,253,250,249,247,242,235,220,189,140,92,47,16,4,0,0,0]],
    frames: [[0.432, 0.557, -0.42, 0.248, 0.115, 0.99], [0.428, 0.551, -0.37, 0.25, 0.084, 0.94], [0.419, 0.549, -0.363, 0.26, 0.047, 0.88], [0.442, 0.539, -0.377, 0.236, 0.027, 0.91], [0.411, 0.561, -0.422, 0.224, 0.055, 1.01], [0.404, 0.596, -0.581, 0.242, 0.124, 1.04], [0.421, 0.599, -0.643, 0.244, 0.151, 1.04], [0.44, 0.588, -0.621, 0.238, 0.171, 1.04], [0.478, 0.562, -0.47, 0.227, 0.182, 1.04], [0.523, 0.526, -0.157, 0.217, 0.18, 1.03], [0.593, 0.445, 0.07, 0.196, 0.166, 0.97], [0.594, 0.41, 0.028, 0.201, 0.156, 0.95], [0.561, 0.375, -0.003, 0.212, 0.148, 0.92], [0.533, 0.347, -0.089, 0.219, 0.141, 0.93], [0.499, 0.334, -0.213, 0.223, 0.135, 0.95], [0.416, 0.367, -0.457, 0.23, 0.127, 0.92], [0.387, 0.405, -0.559, 0.227, 0.127, 0.92], [0.35, 0.449, -0.673, 0.219, 0.13, 0.96], [0.347, 0.488, -0.797, 0.222, 0.131, 1], [0.365, 0.515, -0.846, 0.238, 0.133, 1.03], [0.404, 0.553, -0.847, 0.26, 0.151, 1.07], [0.426, 0.567, -0.819, 0.262, 0.16, 1.07], [0.432, 0.575, -0.76, 0.261, 0.165, 1.07], [0.443, 0.577, -0.68, 0.258, 0.164, 1.06], [0.448, 0.571, -0.593, 0.254, 0.155, 1.04], [0.432, 0.557, -0.42, 0.248, 0.115, 0.99], [0.428, 0.551, -0.37, 0.25, 0.084, 0.94], [0.419, 0.549, -0.363, 0.26, 0.047, 0.88], [0.442, 0.539, -0.377, 0.236, 0.027, 0.91], [0.411, 0.561, -0.422, 0.224, 0.055, 1.01]] },
  'particle/nature/leaves8': { art: 'oak', size: [512, 512], fmt: 0, flags: 0, sheet: [5,85.334,102.4,0.0333], rough: 1.03,
    curves: [[93,94,90,87,88,89,89,90,91,93,92,95,96,97,96,100,111], [127,128,124,121,121,123,122,122,124,126,125,127,127,128,124,128,135], [69,69,65,62,62,62,61,62,62,63,62,64,66,69,72,74,88], [237,240,241,240,237,236,226,205,175,131,75,36,14,4,2,1,0]],
    frames: [[0.484, 0.511, 0.595, 0.246, 0.113, 1.08], [0.478, 0.503, 0.605, 0.244, 0.088, 1.05], [0.47, 0.507, 0.638, 0.241, 0.062, 1.01], [0.501, 0.538, 0.68, 0.245, 0.034, 0.94], [0.462, 0.512, 0.749, 0.294, 0.024, 0.93], [0.386, 0.504, 0.884, 0.259, 0.072, 1.03], [0.374, 0.514, 0.957, 0.259, 0.093, 1.05], [0.353, 0.517, 1.035, 0.26, 0.109, 1.06], [0.35, 0.515, 1.104, 0.26, 0.119, 1.07], [0.357, 0.51, 1.143, 0.262, 0.121, 1.08], [0.392, 0.488, 1.207, 0.25, 0.116, 1.1], [0.425, 0.479, 1.231, 0.232, 0.114, 1.08], [0.452, 0.469, 1.243, 0.206, 0.117, 1.02], [0.496, 0.458, 1.241, 0.175, 0.126, 0.94], [0.545, 0.448, 0.952, 0.146, 0.137, 0.82], [0.635, 0.431, 0.221, 0.172, 0.114, 0.4], [0.584, 0.426, 0.325, 0.203, 0.105, 0.36], [0.508, 0.434, 0.608, 0.174, 0.1, 0.6], [0.512, 0.454, 0.838, 0.168, 0.098, 0.95], [0.538, 0.481, 0.796, 0.189, 0.115, 1.02], [0.548, 0.53, 0.865, 0.229, 0.14, 1.1], [0.546, 0.549, 0.889, 0.241, 0.149, 1.11], [0.53, 0.557, 0.865, 0.249, 0.154, 1.11], [0.521, 0.554, 0.798, 0.25, 0.154, 1.12], [0.512, 0.54, 0.7, 0.248, 0.147, 1.11], [0.484, 0.511, 0.595, 0.246, 0.113, 1.08], [0.478, 0.503, 0.605, 0.244, 0.088, 1.05], [0.47, 0.507, 0.638, 0.241, 0.062, 1.01], [0.501, 0.538, 0.68, 0.245, 0.034, 0.94], [0.462, 0.512, 0.749, 0.294, 0.024, 0.93]] },
  'particle/light/flare_1': { size: [256, 256], fmt: 8, flags: 2, draw: ['dot', 0, 0, 50, 220, 70, 'dot', 0, 0, 24, 90, 255,
    'rays', 13, 0, 0, 10, 360, 0, 780, 30, 60, 1, 14, 'rays', 13, 0, 0, 10, 360, 0, 480, 26, 40, 1, 24, 'rays', 2, 0, 0, 0, 360, 0, 460, 22, 24, 0, 80, 'rays', 2, 0, 0, 56, 360, 0, 460, 22, 24, 0, 80,
    'rays', 2, 0, 0, 124, 360, 0, 460, 22, 24, 0, 80, 'rays', 2, 0, 0, 0, 360, 0, 280, 22, 24, 0, 130, 'rays', 2, 0, 0, 56, 360, 0, 280, 22, 24, 0, 130, 'rays', 2, 0, 0, 124, 360, 0, 280, 22, 24, 0, 130] },
  'particle/light/flare_2': { size: [256, 256], fmt: 8, flags: 2, draw: ['ring', 0, 0, 275, 95, 170, 255, 0, 360, 'line', -400, 0, 400, 0, 30, 30, 60, 60, 'line', -350, 0, -1000, 0, 32, 8, 50, 60, 'line', 350, 0, 1000, 0, 32, 8, 50, 60] },
  'particle/bubbles/bubble1': { art: 'bubble', size: [512, 512], fmt: 0, flags: 0, sheet: [5,85.334,102.4,0.0333], rough: 1.18,
    curves: [[246,247,248,248,247,247,246,245,241,231,238,243,244,242,239,234,224], [241,243,245,246,246,245,243,243,240,233,241,247,254,243,240,234,224], [244,245,246,247,246,245,244,243,239,230,237,244,242,242,239,234,224], [49,54,62,66,66,71,77,69,42,35,40,39,1,0,0,0,0]],
    frames: [[0.458, 0.388, -1.486, 0.315, 0.267, 1.05], [0.465, 0.389, -1.483, 0.313, 0.266, 1.05], [0.461, 0.391, -1.475, 0.309, 0.265, 1.04], [0.469, 0.394, -1.464, 0.303, 0.263, 1.03], [0.476, 0.397, -1.449, 0.296, 0.261, 1.02], [0.463, 0.406, -1.429, 0.282, 0.257, 0.99], [0.472, 0.409, -1.437, 0.276, 0.255, 0.98], [0.468, 0.411, -1.465, 0.272, 0.254, 0.97], [0.476, 0.412, -1.508, 0.271, 0.254, 0.96], [0.484, 0.412, -1.547, 0.272, 0.253, 0.96], [0.472, 0.405, -1.567, 0.276, 0.248, 0.96], [0.48, 0.404, -1.555, 0.279, 0.244, 0.96], [0.476, 0.403, -1.54, 0.282, 0.241, 0.96], [0.484, 0.402, -1.525, 0.286, 0.237, 0.95], [0.491, 0.4, -1.508, 0.292, 0.234, 0.95], [0.475, 0.401, -1.491, 0.302, 0.229, 0.96], [0.48, 0.399, -1.488, 0.307, 0.228, 0.96], [0.474, 0.397, -1.488, 0.312, 0.227, 0.97], [0.48, 0.396, -1.49, 0.315, 0.227, 0.97], [0.485, 0.394, -1.493, 0.317, 0.229, 0.98], [0.465, 0.386, -1.499, 0.318, 0.238, 1], [0.47, 0.386, -1.499, 0.318, 0.245, 1.01], [0.464, 0.385, -1.5, 0.317, 0.251, 1.03], [0.469, 0.385, -1.498, 0.316, 0.257, 1.04], [0.475, 0.385, -1.494, 0.316, 0.262, 1.04], [0.458, 0.388, -1.486, 0.315, 0.267, 1.05], [0.465, 0.389, -1.483, 0.313, 0.266, 1.05], [0.461, 0.391, -1.475, 0.309, 0.265, 1.04], [0.469, 0.394, -1.464, 0.303, 0.263, 1.03], [0.476, 0.397, -1.449, 0.296, 0.261, 1.02]] },
  'particle/bubbles/bubble3': { art: 'glints', size: [1024, 1024], fmt: 0, flags: 0, sheet: [8,128,128,0.0156], rough: 1.18, colour: 1,
    curves: [[19,17,13,13,10,8,4,3,2,1,1,0,0,0,0,0,0], [45,42,34,30,26,21,16,12,9,7,5,5,4,3,3,3,1], [45,42,34,30,25,21,16,12,10,8,6,5,4,4,3,3,1], [255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255]],
    frames: [[0.694, 0.316, 0.922, 0.12, 0.069, 0.88], [0.694, 0.31, 0.728, 0.115, 0.08, 0.76], [0.699, 0.322, 0.478, 0.121, 0.099, 0.72], [0.74, 0.347, 0.168, 0.105, 0.093, 0.84], [0.754, 0.354, -0.476, 0.113, 0.101, 0.48], [0.777, 0.329, 0.631, 0.107, 0.074, 0.45], [0.775, 0.322, 0.52, 0.091, 0.042, 0.76], [0.784, 0.32, 0.545, 0.088, 0.034, 0.72], [0.748, 0.297, 0.587, 0.122, 0.02, 0.48], [0.634, 0.225, 0.638, 0.124, 0.019, 0.41], [0.588, 0.221, -1.484, 0.107, 0.049, 0.3], [0.579, 0.367, -1.505, 0.208, 0.073, 0.09], [0.592, 0.274, 1.343, 0.154, 0.063, 0.18], [0.567, 0.283, 1.412, 0.174, 0.063, 0.25], [0.579, 0.287, 1.307, 0.14, 0.067, 0.73], [0.58, 0.28, 1.178, 0.103, 0.058, 2.84], [0.575, 0.258, 1.133, 0.086, 0.048, 4.49], [0.582, 0.269, 1.116, 0.08, 0.064, 3.94], [0.578, 0.272, 1.002, 0.099, 0.069, 3.17], [0.569, 0.283, 0.966, 0.108, 0.078, 2.64], [0.571, 0.275, 1.411, 0.078, 0.059, 3.91], [0.566, 0.291, -0.934, 0.09, 0.068, 3.24], [0.563, 0.316, -0.46, 0.106, 0.09, 1.97], [0.574, 0.309, 0.295, 0.095, 0.09, 1.73], [0.573, 0.3, 0.959, 0.102, 0.07, 1.5], [0.564, 0.32, 0.951, 0.114, 0.081, 1.16], [0.563, 0.317, 1.197, 0.104, 0.077, 0.96], [0.572, 0.344, 0.614, 0.104, 0.089, 1.04], [0.61, 0.328, 0.825, 0.121, 0.092, 0.76], [0.652, 0.338, 1.098, 0.121, 0.084, 0.68], [0.67, 0.383, 1.47, 0.135, 0.101, 0.6], [0.684, 0.336, -1.529, 0.114, 0.093, 0.62], [0.694, 0.317, 0.929, 0.12, 0.072, 0.88], [0.693, 0.316, 0.724, 0.113, 0.086, 0.88], [0.698, 0.331, 0.223, 0.122, 0.107, 0.96], [0.727, 0.35, -0.207, 0.116, 0.105, 1.28], [0.739, 0.359, -0.694, 0.136, 0.107, 0.93], [0.759, 0.354, -0.7, 0.14, 0.103, 0.83], [0.753, 0.351, -0.672, 0.146, 0.087, 1], [0.761, 0.355, -0.733, 0.156, 0.08, 1.15], [0.762, 0.333, -0.613, 0.127, 0.092, 0.95], [0.756, 0.332, -0.821, 0.115, 0.1, 0.92], [0.714, 0.333, 1.135, 0.119, 0.113, 0.98], [0.723, 0.321, 0.717, 0.125, 0.082, 1.13], [0.752, 0.339, 0.637, 0.112, 0.051, 1.7], [0.726, 0.352, 0.444, 0.119, 0.087, 1.16], [0.701, 0.344, 0.795, 0.133, 0.089, 1.05], [0.69, 0.329, 0.827, 0.145, 0.073, 1.41], [0.68, 0.316, 0.823, 0.139, 0.061, 1.48], [0.703, 0.329, 0.789, 0.143, 0.055, 1.47], [0.676, 0.309, 0.794, 0.154, 0.056, 1.53], [0.684, 0.314, 0.801, 0.163, 0.05, 1.16], [0.687, 0.327, 0.745, 0.156, 0.049, 1.07], [0.71, 0.37, 0.645, 0.129, 0.054, 1.01], [0.717, 0.41, 0.29, 0.104, 0.068, 0.93], [0.69, 0.372, 0.637, 0.142, 0.049, 1], [0.708, 0.386, 0.66, 0.134, 0.038, 1.08], [0.68, 0.378, 0.641, 0.124, 0.039, 0.89], [0.626, 0.348, 0.756, 0.116, 0.046, 0.54], [0.583, 0.335, 0.64, 0.092, 0.07, 0.55], [0.621, 0.317, 0.842, 0.105, 0.078, 0.51], [0.658, 0.327, 1.12, 0.109, 0.068, 0.56], [0.671, 0.374, 1.489, 0.129, 0.092, 0.5], [0.685, 0.333, 1.561, 0.111, 0.09, 0.58]] },
  'particle/fire/fire1': { art: 'threads', size: [1024, 1024], fmt: 9, flags: 0, sheet: [8,128,128,0], rough: 0.84,
    curves: [[30,33,37,37,38,37,32,25,19,13,7,4,2,1,1,0,0]],
    frames: [[0.565, 0.832, -0.21, 0.015, 0.012, 0.56], [0.565, 0.83, -0.036, 0.024, 0.019, 0.89], [0.566, 0.825, -0.055, 0.032, 0.027, 1.17], [0.565, 0.831, -0.134, 0.038, 0.033, 1.12], [0.57, 0.814, -0.319, 0.042, 0.039, 0.8], [0.572, 0.803, -0.474, 0.044, 0.044, 0.87], [0.572, 0.789, 1.291, 0.049, 0.045, 1], [0.57, 0.774, 1.3, 0.055, 0.045, 1.15], [0.568, 0.759, 1.312, 0.061, 0.046, 1.29], [0.565, 0.744, 1.306, 0.068, 0.047, 1.41], [0.563, 0.729, 1.304, 0.074, 0.049, 1.51], [0.561, 0.716, 1.295, 0.081, 0.052, 1.6], [0.56, 0.703, 1.286, 0.089, 0.056, 1.66], [0.559, 0.688, 1.287, 0.095, 0.062, 1.72], [0.561, 0.674, 1.331, 0.101, 0.067, 1.76], [0.565, 0.66, 1.411, 0.104, 0.071, 1.82], [0.574, 0.649, -1.538, 0.103, 0.075, 1.89], [0.584, 0.637, -1.321, 0.106, 0.076, 1.96], [0.593, 0.623, -1.172, 0.112, 0.077, 1.99], [0.601, 0.607, -1.083, 0.119, 0.078, 1.97], [0.609, 0.591, -1.037, 0.125, 0.078, 1.96], [0.614, 0.577, -1.024, 0.131, 0.077, 1.94], [0.619, 0.563, -1.018, 0.136, 0.078, 1.93], [0.622, 0.55, -1.016, 0.141, 0.079, 1.9], [0.624, 0.538, -1.016, 0.145, 0.083, 1.81], [0.624, 0.527, -1.019, 0.149, 0.088, 1.73], [0.622, 0.517, -1.031, 0.152, 0.093, 1.67], [0.619, 0.51, -1.066, 0.156, 0.098, 1.56], [0.613, 0.506, -1.122, 0.161, 0.102, 1.46], [0.606, 0.504, -1.195, 0.166, 0.109, 1.32], [0.599, 0.506, -1.291, 0.17, 0.116, 1.16], [0.593, 0.512, -1.388, 0.174, 0.121, 1.03], [0.59, 0.524, -1.432, 0.178, 0.127, 0.92], [0.588, 0.543, -1.417, 0.176, 0.132, 0.83], [0.586, 0.563, -1.319, 0.167, 0.139, 0.79], [0.584, 0.581, -0.754, 0.153, 0.141, 0.81], [0.583, 0.596, -0.156, 0.154, 0.122, 0.91], [0.585, 0.603, -0.122, 0.158, 0.108, 0.99], [0.591, 0.606, -0.139, 0.157, 0.098, 1.08], [0.595, 0.604, -0.199, 0.155, 0.094, 1.14], [0.597, 0.601, -0.277, 0.152, 0.094, 1.11], [0.596, 0.597, -0.382, 0.151, 0.098, 1.01], [0.593, 0.593, -0.498, 0.149, 0.1, 0.88], [0.587, 0.593, -0.665, 0.147, 0.103, 0.74], [0.581, 0.589, -0.864, 0.145, 0.101, 0.65], [0.576, 0.585, -1.02, 0.145, 0.096, 0.56], [0.57, 0.584, -1.149, 0.146, 0.091, 0.47], [0.562, 0.581, -1.258, 0.146, 0.085, 0.39], [0.554, 0.575, -1.353, 0.146, 0.082, 0.29], [0.549, 0.564, -1.399, 0.146, 0.082, 0.2], [0.542, 0.551, -1.41, 0.147, 0.085, 0.13], [0.532, 0.536, -1.388, 0.145, 0.089, 0.07], [0.52, 0.52, -1.345, 0.146, 0.1, 0.03], [0.499, 0.491, -1.132, 0.141, 0.11, 0.01], [0.467, 0.446, -0.486, 0.144, 0.097, 0.01], [0.427, 0.429, -0.289, 0.138, 0.108, 0], [0.313, 0.391, 0.101, 0.022, 0.006, 0.03], [0.297, 0.363, 0, 0.006, 0.004, 0.05], [0.5, 0.5, 0, 0.008, 0.008, 0], [0.5, 0.5, 0, 0.008, 0.008, 0], [0.5, 0.5, 0, 0.008, 0.008, 0], [0.5, 0.5, 0, 0.008, 0.008, 0], [0.5, 0.5, 0, 0.008, 0.008, 0], [0.5, 0.5, 0, 0.008, 0.008, 0]] },
  'particle/fire/fire2': { art: 'threads', size: [1024, 512], fmt: 9, flags: 0, sheet: [8,128,128,0], rough: 1.15,
    curves: [[59,49,42,35,29,31,34,30,26,18,12,8,4,2,1,0,0]],
    frames: [[0.427, 0.554, -1.007, 0.064, 0.032, 1.35], [0.432, 0.56, -1.067, 0.104, 0.044, 1.89], [0.459, 0.551, -1.059, 0.114, 0.068, 1.76], [0.474, 0.545, -0.711, 0.126, 0.092, 1.62], [0.471, 0.531, -0.446, 0.144, 0.114, 1.57], [0.478, 0.533, -0.314, 0.158, 0.13, 1.63], [0.488, 0.534, -0.094, 0.178, 0.141, 1.61], [0.49, 0.534, -0.049, 0.199, 0.149, 1.61], [0.488, 0.535, -0.013, 0.216, 0.155, 1.66], [0.487, 0.535, 0.056, 0.235, 0.16, 1.68], [0.487, 0.533, 0.065, 0.252, 0.168, 1.63], [0.483, 0.534, 0.048, 0.268, 0.177, 1.58], [0.469, 0.534, 0.013, 0.282, 0.185, 1.53], [0.439, 0.536, -0.005, 0.288, 0.192, 1.5], [0.415, 0.546, 0.001, 0.282, 0.193, 1.47], [0.407, 0.557, -0.004, 0.277, 0.185, 1.36], [0.402, 0.565, -0.015, 0.277, 0.178, 1.18], [0.396, 0.567, -0.015, 0.278, 0.176, 0.98], [0.389, 0.566, -0.012, 0.279, 0.175, 0.81], [0.381, 0.566, -0.009, 0.279, 0.175, 0.66], [0.371, 0.566, -0.009, 0.278, 0.176, 0.51], [0.361, 0.568, -0.013, 0.276, 0.178, 0.39], [0.35, 0.571, -0.009, 0.271, 0.179, 0.28], [0.335, 0.579, 0.002, 0.261, 0.179, 0.2], [0.324, 0.592, 0.046, 0.253, 0.177, 0.14], [0.308, 0.61, 0.142, 0.24, 0.169, 0.09], [0.282, 0.634, 0.263, 0.213, 0.147, 0.07], [0.254, 0.652, 0.193, 0.169, 0.131, 0.04], [0.228, 0.671, -0.583, 0.137, 0.106, 0.03], [0.198, 0.695, -0.865, 0.125, 0.046, 0.02], [0.157, 0.736, -0.855, 0.104, 0.017, 0], [0.5, 0.5, 0, 0.008, 0.008, 0]] },
  'particle/misc/wave': { size: [512, 256], fmt: 8, flags: 0, sheet: [8,64,64,0.0417], rough: 1.25, colour: 1,
    curves: [[4,1,2,3,4,9,22,34,20,5,1,0,0,0,0,0,0], [255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255]],
    frames: [[0.5, 0.5, 0, 0.016, 0.016, 0], [0.475, 0.507, -0.939, 0.039, 0.032, 10.31], [0.48, 0.49, -1.099, 0.068, 0.06, 11.24], [0.49, 0.482, -0.178, 0.097, 0.087, 8.07], [0.476, 0.475, -0.042, 0.128, 0.105, 5.86], [0.46, 0.482, -0.074, 0.149, 0.119, 4.67], [0.457, 0.494, -0.089, 0.165, 0.131, 3.62], [0.466, 0.503, -0.104, 0.177, 0.143, 2.84], [0.479, 0.506, -0.185, 0.188, 0.153, 2.33], [0.489, 0.506, -0.274, 0.195, 0.163, 1.91], [0.496, 0.499, -0.3, 0.201, 0.173, 1.53], [0.498, 0.495, -0.355, 0.205, 0.182, 1.17], [0.5, 0.496, -0.335, 0.21, 0.189, 0.9], [0.504, 0.497, -0.279, 0.214, 0.196, 0.69], [0.509, 0.499, -0.243, 0.219, 0.2, 0.52], [0.508, 0.497, -0.153, 0.224, 0.204, 0.39], [0.512, 0.493, -0.037, 0.229, 0.206, 0.29], [0.512, 0.496, 0.038, 0.232, 0.208, 0.21], [0.516, 0.496, 0.016, 0.233, 0.212, 0.15], [0.517, 0.493, 0.181, 0.239, 0.21, 0.1], [0.518, 0.491, 0.112, 0.239, 0.214, 0.06], [0.517, 0.494, 0.261, 0.239, 0.217, 0.04], [0.534, 0.503, 0.457, 0.238, 0.218, 0.02], [0.512, 0.491, 0.096, 0.254, 0.212, 0.01]] },
  'particle/nature/snow': { art: 'frost', size: [256, 256], fmt: 8, flags: 0, sheet: [2,128,128,0], rough: 1.31,
    curves: [[172,160,151,153,148,143,142,136,130,125,124,117,120,116,111,120,116], [234,192,165,163,150,142,131,110,83,58,42,20,12,7,5,3,0]],
    frames: [[0.608, 0.525, 1.256, 0.181, 0.154, 0.64], [0.458, 0.589, 0.958, 0.173, 0.154, 1.18], [0.566, 0.374, -0.639, 0.21, 0.145, 1.04], [0.428, 0.539, 0.327, 0.175, 0.138, 1.16]] },
  'particle/nature/rain1': { size: [1024, 1024], fmt: 9, flags: 0, sheet: [2, 512, 512, 0.25], count: 4, draw: ['streaks', 100, 760, 420, 2, 5, 100] },
  'particle/normal_splash': { size: [128, 128], fmt: 0, flags: 2, rough: 0, lumps: [7.7, 7.3],
    curves: [[255,255,255,255,255,255,255,255,255,255,255,255,255,0,0,0,0], [118,121,130,138,123,125,130,129,127,127,127,127,127,0,0,0,0], [0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0], [124,132,122,127,130,124,129,127,127,127,127,127,127,0,0,0,0]],
    frames: [[0.496, 0.496, 0, 0.289, 0.289, 1]] },
  'particle/normal_pinch_rotate': { size: [64, 64], fmt: 0, flags: 2, rough: 0.1, slope: [6.709, 0, 0, -6.709],
    curves: [[255,255,255,254,252,245,229,203,164,120,78,43,19,7,2,0,0], [137,137,135,133,131,130,129,127,126,123,121,119,117,117,118,113,127], [0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0], [118,118,120,122,124,125,126,129,128,132,134,137,138,139,137,142,128]],
    frames: [[0.492, 0.492, 1.049, 0.163, 0.163, 0.99]] },
  'particle/sickle': { size: [64, 64], fmt: 0, flags: 2, rgb: [255, 255, 255], draw: ['dot', 0, -14, 926, 40, 255, 'dot', 0, 595, 1340, 40, -255] },
  'particle/lightning/lightning3': { size: [1024, 1024], fmt: 9, flags: 0, sheet: [5, 204.8, 102.4, 0.02], count: 50, draw: ['bolt', -1900, 0, 1900, 0, 420, 12, 20, 235] },
  'cookie/flashlight1': { size: [512, 512], fmt: 0, flags: 2, field: [2, 0, 1.04, -0.01, 0], around: [77,83,88,93,99,104,107,109,112,115,116,111,100,86,78,79,85,97,109,117,120,119,117,115,113,110,105,98,91,89,94,101,103,104,107,111,109,105,101,97,93,91,91,94,96,100,105,109,111,110,107,102,97,92,89,91,97,105,110,107,97,85,76,72], curves: [[1,252,13,251,125,213,209,198,271,176,300,171,338,174,376,160,409,154,505,109,543,108,576,114,643,141,678,138,725,117,810,53,901,13,933,4,980,0,1393,0], [1,252,13,251,125,213,209,198,271,176,300,171,338,174,376,160,409,154,505,109,543,108,576,114,643,141,678,138,725,117,810,53,901,13,933,4,980,0,1393,0], [1,252,13,251,125,213,209,198,271,176,300,171,338,174,376,160,409,154,505,109,543,108,576,114,643,141,678,138,725,117,810,53,901,13,933,4,980,0,1393,0], [0,255]] },
  'cookie/flashlight2': { size: [512, 512], fmt: 0, flags: 2, field: [2, 0, 1.08, 0.005, -0.01], around: [76,86,95,97,95,94,98,106,112,116,120,125,129,133,135,132,124,112,99,84,69,62,66,79,91,100,105,106,104,102,101,102,104,104,99,89,84,86,89,91,93,96,100,105,111,117,121,120,114,107,103,103,106,108,107,103,99,96,92,88,85,82,76,72], curves: [[1,48,130,75,160,77,224,73,300,93,400,107,415,112,464,147,500,165,573,186,608,188,655,179,710,156,810,60,836,39,869,18,904,6,974,0,1370,0], [1,48,130,75,160,77,224,73,300,93,400,107,415,112,464,147,500,165,573,186,608,188,655,179,710,156,810,60,836,39,869,18,904,6,974,0,1370,0], [1,48,130,75,160,77,224,73,300,93,400,107,415,112,464,147,500,165,573,186,608,188,655,179,710,156,810,60,836,39,869,18,904,6,974,0,1370,0], [0,255]] },
  'cookie/flashlight3': { size: [512, 512], fmt: 0, flags: 2, field: [2, 0, 1.01, -0.005, -0.005], around: [91,86,83,84,89,96,101,100,95,87,80,72,69,75,88,100,106,110,114,115,114,110,104,101,101,105,109,110,105,99,95,95,96,99,102,106,107,105,100,97,100,102,102,101,104,106,107,107,107,108,109,111,114,115,115,112,109,104,98,93,91,94,95,95], curves: [[1,172,130,154,233,165,335,140,412,146,479,134,558,142,605,161,669,208,725,222,746,213,772,186,845,84,883,39,904,22,933,8,983,0,1411,0], [1,172,130,154,233,165,335,140,412,146,479,134,558,142,605,161,669,208,725,222,746,213,772,186,845,84,883,39,904,22,933,8,983,0,1411,0], [1,172,130,154,233,165,335,140,412,146,479,134,558,142,605,161,669,208,725,222,746,213,772,186,845,84,883,39,904,22,933,8,983,0,1411,0], [0,255]] },
  'cookie/flashlight4': { size: [512, 512], fmt: 0, flags: 2, field: [2, 0, 0.965, 0, 0], around: [91,92,94,98,105,119,125,109,101,97,94,93,94,95,99,107,118,107,99,95,94,93,94,97,101,109,125,119,105,98,94,92,91,91,91,92,97,108,113,100,95,93,93,94,96,100,106,117,130,117,106,100,96,94,93,93,95,100,113,108,97,92,91,91], curves: [[1,255,145,250,262,224,321,189,365,149,368,152,391,130,397,119,415,113,417,107,450,111,485,125,514,79,532,59,535,48,538,49,555,24,587,12,790,1,1437,0], [1,255,145,250,262,224,321,189,365,149,368,152,391,130,397,119,415,113,417,107,450,111,485,125,514,79,532,59,535,48,538,49,555,24,587,12,790,1,1437,0], [1,255,145,250,262,224,321,189,365,149,368,152,391,130,397,119,415,113,417,107,450,111,485,125,514,79,532,59,535,48,538,49,555,24,587,12,790,1,1437,0], [0,255]] },
  'particle/animals/jellyfish1': { size: [1024, 1024], fmt: 0, flags: 0, rough: 1.66, sheet: [6, 170.667, 170.666, 0.0278], colour: 1, every: 4, count: 36,
    curves: [[41,50,64,89,92,66,41,23,19,17,15,10,7,4,3,1,1], [41,50,64,89,92,66,41,23,19,17,15,10,7,4,3,1,1], [41,50,64,89,92,66,41,23,19,17,15,10,7,4,3,1,1], [255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255]],
    frames: [[0.394, 0.748, -1.062, 0.203, 0.056, 1.426], [0.39, 0.749, -1.062, 0.203, 0.059, 1.299], [0.393, 0.74, -1.062, 0.203, 0.061, 1.153], [0.397, 0.736, -1.064, 0.203, 0.063, 1.088], [0.394, 0.73, -1.071, 0.199, 0.065, 1.046], [0.399, 0.723, -1.078, 0.195, 0.066, 1.096], [0.393, 0.734, -1.092, 0.189, 0.065, 1.238], [0.393, 0.751, -1.084, 0.195, 0.055, 1.435], [0.5, 0.5, 0, 0.05, 0.05, 0], [0.5, 0.5, 0, 0.05, 0.05, 0]] },
  'particle/beam/beam_0': { size: [32, 4], fmt: 8, flags: 2, field: [0, 0, 1, 0, 0], curves: [[0,255], [35,245,105,232,152,215,293,177,340,158,480,116,527,96,715,43,855,18,902,0,973,0]] },
  'particle/beam/beam_2': { strip: [32, 128], fmt: 8, flags: 2, across: [0, 0, 2, 2, 4, 9, 13, 16, 19, 22, 26, 30, 33, 37, 40, 225, 225, 225, 40, 37, 33, 30, 26, 22, 19, 16, 13, 9, 4, 2, 2, 0, 0], along: [0, 8, 20, 31, 33, 34, 33, 34, 33, 34, 33, 33, 34, 34, 34, 34, 33, 33, 33, 34, 33, 34, 34, 34, 34, 34, 34, 34, 33, 31, 20, 8, 0] },
  'particle/beam/beam_flower_0': { strip: [128, 512], fmt: 8, flags: 0, across: [0, 0, 0, 0, 0, 0, 1, 9, 22, 35, 56, 86, 107, 122, 126, 126, 123, 124, 121, 110, 106, 91, 69, 40, 14, 1, 0, 0, 0, 0, 0, 0, 0], along: [52, 50, 38, 53, 50, 53, 40, 65, 56, 55, 44, 40, 26, 23, 52, 39, 49, 38, 38, 45, 47, 47, 53, 49, 47, 48, 45, 44, 45, 49, 71, 42, 42] },
  'particle/beam/beam_flower_0_normal': { size: [128, 512], fmt: 0, flags: 0, field: [0, 0, 1, 0, 0], lean: [9, -1, 366, 4, 993, 0], leanBy: [-0.004, 0, 1, 0], curves: [[9,122,120,126,149,119,196,117,226,108,261,107,354,75,366,66,413,45,507,15,554,6,636,0,993,0], [0,128], [0,0], [0,128]] },
  'particle/beam/hose_0_normal': { size: [256, 256], fmt: 0, flags: 0, field: [0, 0, 1, 0, 0], lean: [4, 1, 201, 29, 294, 46, 388, 70, 558, 123, 614, 128, 669, 118, 848, 70, 857, 0, 998, 0], leanBy: [0, 0, 1, 0], curves: [[4,255,839,255,848,243,857,0,998,0], [0,128], [0,0], [0,128]] },
  'particle/beam/hose_1': { strip: [128, 256], fmt: 8, flags: 0, across: [0, 0, 0, 3, 13, 25, 40, 63, 95, 152, 184, 204, 233, 252, 255, 255, 255, 255, 255, 248, 214, 198, 185, 164, 138, 106, 54, 31, 12, 0, 0, 0, 0], along: [129, 134, 129, 124, 124, 128, 129, 124, 127, 129, 129, 130, 134, 137, 139, 136, 124, 113, 118, 120, 105, 92, 106, 120, 120, 102, 98, 117, 128, 116, 116, 121, 125] },
  'particle/beam/hose_1_normal': { size: [128, 256], fmt: 0, flags: 0, field: [0, 0, 1, 0, 0], lean: [9, 0, 179, -11, 308, -7, 413, -17, 776, -1, 993, 0], leanBy: [1, 0, -0.007, 0], curves: [[9,255,179,255,196,251,226,231,290,212,319,197,401,180,448,152,507,111,542,99,618,49,694,26,776,6,823,0,993,0], [0,128], [0,0], [0,128]] },
  'particle/beam/hose_2': { strip: [256, 1024], fmt: 8, flags: 0, across: [0, 0, 0, 0, 0, 2, 28, 88, 129, 144, 159, 191, 250, 255, 255, 255, 255, 255, 255, 255, 255, 254, 223, 140, 86, 39, 23, 14, 5, 0, 0, 0, 0], along: [135, 144, 133, 96, 89, 85, 84, 88, 118, 126, 137, 147, 142, 129, 121, 126, 139, 128, 122, 129, 140, 148, 140, 123, 127, 91, 83, 85, 89, 93, 128, 145, 139] },
  'particle/beam/hose_2_normal': { size: [256, 1024], fmt: 0, flags: 0, field: [0, 0, 1, 0, 0], lean: [4, 1, 60, 9, 183, 42, 271, 59, 347, 49, 388, 49, 426, 38, 520, 30, 652, 3, 998, 0], leanBy: [0.001, 0, 1, 0], curves: [[4,255,262,253,347,203,388,187,403,173,417,152,520,98,552,68,599,44,628,19,646,14,778,0,998,0], [0,128], [0,0], [0,128]] },
  'particle/beam/hose_3': { strip: [256, 256], fmt: 8, flags: 0, across: [0, 0, 0, 0, 0, 0, 1, 12, 36, 56, 76, 77, 78, 87, 99, 111, 110, 104, 100, 104, 117, 113, 88, 67, 23, 2, 0, 0, 0, 0, 0, 0, 0], along: [30, 33, 38, 42, 42, 43, 44, 44, 43, 42, 44, 47, 50, 53, 56, 58, 57, 54, 52, 51, 49, 49, 50, 52, 54, 52, 48, 46, 43, 36, 30, 29, 29] },
  'particle/beam/hose_4': { strip: [256, 256], fmt: 8, flags: 0, across: [0, 0, 0, 0, 0, 0, 0, 23, 80, 136, 176, 174, 186, 201, 216, 227, 222, 211, 207, 217, 238, 224, 193, 161, 46, 2, 0, 0, 0, 0, 0, 0, 0], along: [75, 82, 92, 100, 100, 95, 89, 87, 83, 84, 89, 99, 112, 120, 125, 127, 125, 118, 113, 108, 102, 100, 100, 101, 101, 98, 95, 96, 95, 85, 75, 72, 72] },
  'particle/beam/hose_4_bright': { strip: [256, 256], fmt: 8, flags: 0, across: [0, 0, 0, 0, 0, 0, 0, 23, 80, 136, 176, 174, 186, 201, 216, 227, 222, 211, 207, 217, 238, 224, 193, 161, 46, 2, 0, 0, 0, 0, 0, 0, 0], along: [75, 82, 92, 100, 100, 95, 89, 87, 83, 84, 89, 99, 112, 120, 125, 127, 125, 118, 113, 108, 102, 100, 100, 101, 101, 98, 95, 96, 95, 85, 75, 72, 72] },
  'particle/beam/hose_4_normal': { size: [256, 256], fmt: 0, flags: 0, field: [0, 0, 1, 0, 0], lean: [4, 0, 89, 8, 224, -3, 488, 26, 582, 13, 590, 50, 605, 49, 614, 0, 998, 0], leanBy: [0.268, 0, 1, 0], curves: [[4,221,60,220,168,207,248,214,412,175,435,158,482,89,488,76,511,44,558,12,582,3,614,0,998,0], [0,128], [0,0], [0,128]] },
  'particle/bubbles/bubble1normal': { size: [512, 512], fmt: 0, flags: 0, field: [0, 0, 1, 0, 0], lean: [1, 0, 31, -1, 119, -16, 148, -9, 201, 14, 221, 16, 306, 1, 371, -2, 447, -16, 476, -11, 529, 12, 552, 16, 634, 2, 699, -1, 781, -16, 804, -13, 857, 9, 880, 16, 998, 0], leanBy: [0, 0, 1, 0], curves: [[0,255], [0,128], [0,0], [0,128]] },
  'particle/bubbles/bubble2': { size: [512, 512], fmt: 0, flags: 0, rough: 0.43, sheet: [5, 102.4, 85.334, 0.0333], every: 4, count: 30,
    curves: [[134,153,141,139,130,156,169,176,184,204,226,247,252,255,255,255,255], [79,119,128,120,121,126,138,156,170,198,228,247,252,255,255,255,255], [199,226,212,173,148,150,148,152,164,185,220,245,252,255,255,255,255], [124,126,131,137,142,144,147,156,165,157,54,0,0,0,0,0,0]],
    frames: [[0.493, 0.477, 0.011, 0.248, 0.209, 1.033], [0.492, 0.481, 0.015, 0.243, 0.196, 1.023], [0.498, 0.486, 0.03, 0.237, 0.179, 1.019], [0.495, 0.477, 0.043, 0.232, 0.181, 1.021], [0.504, 0.482, -0.021, 0.219, 0.192, 1.021], [0.497, 0.483, -0.294, 0.213, 0.204, 1.024], [0.491, 0.481, -0.064, 0.222, 0.21, 1.029], [0.498, 0.476, 0.016, 0.243, 0.21, 1.029], [0.473, 0.475, 0.03, 0.257, 0.207, 1.036]] },
  'particle/drop_normal_lighting': { size: [32, 128], fmt: 0, flags: 2, field: [0, 0, 1, 0, 0], lean: [35, 34, 105, 74, 152, 90, 223, 96, 340, 97, 480, 91, 598, 76, 668, 64, 715, 50, 902, 11, 973, 3], leanBy: [-0.014, 0, 1, 0], curves: [[35,124,105,120,223,101,293,87,340,71,527,26,598,16,715,4,973,0], [0,128], [0,0], [0,128]] },
  'particle/explosion/explosion1': { size: [1024, 512], fmt: 8, flags: 2, rough: 0.78, sheet: [12, 85.334, 73.143, 0.0139], every: 4, count: 72,
    curves: [[72,80,78,72,68,66,67,67,62,59,45,27,4,2,2,2,2], [254,254,253,253,252,245,221,194,164,133,87,35,12,6,3,2,1]],
    frames: [[0.53, 0.532, -0.234, 0.043, 0.038, 1.579], [0.534, 0.537, 1.066, 0.144, 0.137, 1.786], [0.525, 0.531, 1.272, 0.159, 0.155, 1.771], [0.528, 0.525, -0.094, 0.181, 0.164, 1.683], [0.516, 0.521, -0.087, 0.195, 0.165, 1.58], [0.515, 0.518, -0.036, 0.206, 0.166, 1.523], [0.505, 0.517, 0.041, 0.218, 0.164, 1.48], [0.504, 0.514, 0.092, 0.225, 0.16, 1.455], [0.503, 0.513, 0.104, 0.229, 0.153, 1.429], [0.498, 0.513, 0.069, 0.227, 0.146, 1.368], [0.506, 0.514, 0.075, 0.211, 0.136, 1.298], [0.524, 0.519, 0.276, 0.163, 0.111, 1.309], [0.548, 0.536, 0.708, 0.124, 0.093, 1.331], [0.55, 0.554, 1.211, 0.101, 0.065, 1.546], [0.558, 0.558, 1.281, 0.087, 0.048, 1.221], [0.563, 0.559, 1.242, 0.07, 0.042, 0.573], [0.583, 0.598, 1.976, 0.037, 0.027, 0.26], [0.593, 0.583, 3.25, 0.016, 0.008, 0.06], [0.61, 0.573, 3.844, 0.007, 0.003, 0]] },
  'particle/fire/fire3': { size: [1024, 1024], fmt: 9, flags: 0, rough: 1.13, sheet: [16, 64, 128, 0], every: 4, count: 128,
    curves: [[107,104,100,91,77,61,47,37,30,20,14,10,6,3,2,1,1]],
    frames: [[0.5, 0.5, 0, 0.05, 0.05, 0], [0.328, 0.396, -1.571, 0.011, 0.008, 0.147], [0.325, 0.394, -2.001, 0.029, 0.022, 0.953], [0.314, 0.397, -0.671, 0.05, 0.042, 1.909], [0.317, 0.403, -1.17, 0.095, 0.044, 2.083], [0.345, 0.394, -1.265, 0.147, 0.052, 2.181], [0.407, 0.369, -1.264, 0.181, 0.075, 2.522], [0.448, 0.365, -1.4, 0.229, 0.091, 2.414], [0.476, 0.369, -1.511, 0.267, 0.106, 2.213], [0.492, 0.381, -1.567, 0.31, 0.118, 1.793], [0.497, 0.407, -1.588, 0.342, 0.127, 1.449], [0.513, 0.424, -1.605, 0.357, 0.135, 1.108], [0.529, 0.436, -1.617, 0.358, 0.14, 0.858], [0.545, 0.442, -1.64, 0.351, 0.14, 0.653], [0.559, 0.44, -1.683, 0.319, 0.134, 0.524], [0.572, 0.443, -1.709, 0.281, 0.118, 0.446], [0.585, 0.448, -1.762, 0.216, 0.09, 0.426], [0.588, 0.476, -1.685, 0.171, 0.068, 0.374], [0.583, 0.532, -1.696, 0.144, 0.064, 0.203], [0.566, 0.567, -1.98, 0.153, 0.068, 0.073], [0.49, 0.523, -2.162, 0.232, 0.058, 0.013], [0.341, 0.427, -2.084, 0.073, 0.024, 0.023], [0.33, 0.425, -1.665, 0.051, 0.007, 0.028], [0.327, 0.424, -1.606, 0.045, 0.008, 0.027], [0.323, 0.419, -1.612, 0.039, 0.005, 0.028], [0.322, 0.416, -1.613, 0.041, 0.005, 0.023], [0.5, 0.5, -3.142, 0.05, 0.05, 0], [0.5, 0.5, -3.142, 0.05, 0.05, 0], [0.5, 0.5, -3.142, 0.05, 0.05, 0], [0.5, 0.5, -3.142, 0.05, 0.05, 0], [0.5, 0.5, -3.142, 0.05, 0.05, 0], [0.5, 0.5, -3.142, 0.05, 0.05, 0], [0.5, 0.5, -3.141, 0.05, 0.05, 0]] },
  'particle/fog/fog2': { size: [1024, 1024], fmt: 8, flags: 0, rough: 1.04, sheet: [8, 128, 128, 0.0156], every: 4, count: 64,
    curves: [[143,141,140,137,133,130,127,126,126,128,122,115,111,109,103,101,100], [118,125,150,176,181,173,154,136,106,72,39,21,11,6,3,1,1]],
    frames: [[0.532, 0.513, 0.894, 0.151, 0.119, 1.259], [0.522, 0.52, 0.801, 0.163, 0.12, 1.224], [0.519, 0.524, 0.752, 0.171, 0.12, 1.28], [0.528, 0.525, 0.703, 0.174, 0.121, 1.366], [0.54, 0.525, 0.65, 0.176, 0.122, 1.41], [0.546, 0.515, 0.638, 0.177, 0.124, 1.43], [0.541, 0.492, 0.672, 0.182, 0.13, 1.283], [0.533, 0.477, 0.764, 0.186, 0.135, 1.207], [0.52, 0.463, 0.852, 0.186, 0.147, 1.13], [0.508, 0.456, 1.166, 0.185, 0.159, 1.065], [0.497, 0.443, 1.642, 0.19, 0.158, 1.071], [0.485, 0.435, 1.747, 0.195, 0.149, 1.138], [0.483, 0.421, 1.704, 0.194, 0.148, 1.252], [0.483, 0.409, 1.592, 0.192, 0.153, 1.334], [0.504, 0.42, 1.41, 0.186, 0.152, 1.268], [0.527, 0.448, 1.278, 0.18, 0.142, 1.191], [0.538, 0.505, 1.069, 0.154, 0.124, 1.19]] },
  'particle/halo_normal_blunt': { size: [64, 64], fmt: 0, flags: 2, field: [2, 0, 1, 0, 0], lean: [18, 1, 182, 21, 463, 84, 545, 98, 662, 109, 744, 112, 826, 108, 873, 96, 908, 76, 967, 27, 990, 14, 1025, 4, 1084, 1, 1389, 0], leanBy: [-0.001, 1, 1, -0.001], curves: [[18,255,252,253,334,245,381,234,428,219,498,181,662,68,732,34,791,15,826,9,955,0,1389,0], [0,128], [0,0], [0,128]] },
  'particle/halo_normal_sharp': { size: [64, 64], fmt: 0, flags: 2, field: [2, 0, 1, 0, 0], lean: [18, 47, 64, 95, 88, 105, 135, 113, 369, 121, 697, 118, 803, 112, 850, 104, 896, 84, 967, 27, 990, 14, 1025, 4, 1084, 1, 1389, 0], leanBy: [-0.001, 1, 1, -0.001], curves: [[18,255,252,253,334,245,381,234,428,219,498,181,662,68,732,34,791,15,826,9,955,0,1389,0], [0,128], [0,0], [0,128]] },
  'particle/light/flare_0': { size: [256, 256], fmt: 8, flags: 2, field: [2, 0, 0.995, -0.005, -0.005], curves: [[0,255], [1,255,286,248,294,231,321,132,335,92,341,85,344,70,347,72,362,47,382,36,397,39,400,32,403,38,532,18,737,7,1419,0]] },
  'particle/magic/glyph_4': { size: [1024, 1024], fmt: 8, flags: 2, field: [2, 0, 0.98, -0.02, 0.01], around: [58,63,76,94,115,136,160,176,184,191,188,174,164,149,129,109,94,83,70,62,49,48,47,34,28,32,41,42,45,55,66,84,95,103,112,133,151,162,177,187,197,198,194,176,155,141,116,103,99,87,72,60,54,58,56,54,55,50,48,46,52,50,50,61], curves: [[0,255], [1,0,546,1,608,13,728,48,772,36,804,33,851,8,892,0,1449,0]] },
  'particle/nature/leaves10': { size: [512, 256], fmt: 0, flags: 0, rough: 0.73, sheet: [6, 85.334, 51.2, 0.0333], every: 4, count: 30,
    curves: [[155,159,159,162,164,165,164,162,164,163,162,164,162,159,166,176,206], [104,110,111,113,114,114,112,110,109,107,105,106,106,106,120,129,177], [24,24,24,24,24,24,24,24,24,24,24,24,25,27,46,62,135], [253,252,250,250,247,243,237,221,189,144,91,47,14,3,0,0,0]],
    frames: [[0.432, 0.474, 0.036, 0.229, 0.067, 1.602], [0.413, 0.478, 0.069, 0.205, 0.033, 1.624], [0.478, 0.468, -0.044, 0.214, 0.103, 1.677], [0.58, 0.647, -0.162, 0.205, 0.081, 1.492], [0.41, 0.656, 0.084, 0.204, 0.075, 1.48], [0.406, 0.493, 0.208, 0.213, 0.098, 1.729], [0.446, 0.462, 0.076, 0.228, 0.092, 1.688], [0.5, 0.5, 0, 0.05, 0.05, 0], [0.5, 0.5, 0, 0.05, 0.05, 0]] },
  'particle/nature/leaves4': { size: [512, 512], fmt: 0, flags: 0, rough: 0.69, sheet: [6, 85.334, 102.4, 0.0333], every: 4, count: 30,
    curves: [[215,216,214,211,208,204,199,194,192,191,187,186,189,186,182,178,179], [154,154,151,148,145,140,135,130,127,124,121,121,125,126,129,130,137], [31,30,26,24,22,22,20,19,19,16,13,14,17,22,43,56,67], [252,252,254,254,253,249,243,232,204,157,93,33,10,3,1,0,0]],
    frames: [[0.507, 0.543, -0.509, 0.214, 0.167, 1.641], [0.573, 0.515, -1.319, 0.256, 0.169, 1.664], [0.568, 0.439, -2.291, 0.163, 0.092, 1.473], [0.538, 0.519, -1.564, 0.184, 0.128, 1.631], [0.499, 0.513, -1.589, 0.271, 0.141, 1.625], [0.487, 0.474, -2.399, 0.207, 0.085, 1.6], [0.498, 0.521, -3.008, 0.206, 0.104, 1.623], [0.5, 0.5, -3.142, 0.05, 0.05, 0], [0.5, 0.5, -3.14, 0.05, 0.05, 0]] },
  'particle/nature/leaves9': { size: [512, 512], fmt: 0, flags: 0, rough: 0.8, sheet: [6, 85.334, 102.4, 0.0333], every: 4, count: 30,
    curves: [[131,132,125,121,121,122,120,120,121,122,120,121,120,122,121,129,132], [96,96,91,88,88,88,85,84,84,84,82,82,81,85,87,93,97], [24,24,24,24,24,24,24,24,24,24,24,24,25,26,31,34,40], [232,239,240,240,235,234,226,202,173,131,77,36,13,4,2,1,1]],
    frames: [[0.533, 0.517, -0.624, 0.249, 0.116, 1.711], [0.561, 0.518, -0.769, 0.299, 0.024, 1.425], [0.665, 0.521, -1.131, 0.268, 0.119, 1.715], [0.556, 0.473, -1.265, 0.214, 0.117, 1.623], [0.44, 0.429, -0.345, 0.204, 0.109, 0.562], [0.468, 0.537, -0.908, 0.234, 0.143, 1.743], [0.512, 0.547, -0.741, 0.253, 0.15, 1.768], [0.5, 0.5, 0, 0.05, 0.05, 0], [0.5, 0.5, 0, 0.05, 0.05, 0]] },
  'particle/nature/waterplants1': { size: [1024, 1024], fmt: 0, flags: 0, rough: 1.37, sheet: [8, 128, 128, 0.0156], every: 4, count: 64,
    curves: [[79,98,127,114,116,117,105,114,102,106,115,113,83,69,66,73,65], [72,93,132,114,110,112,106,117,116,123,130,131,108,98,96,97,86], [51,56,76,65,66,67,64,70,65,69,73,68,52,47,46,48,45], [54,118,98,88,113,107,82,74,48,54,38,23,10,6,3,0,0]],
    frames: [[0.476, 0.704, -0.775, 0.208, 0.17, 1.063], [0.477, 0.703, -0.791, 0.207, 0.17, 1.07], [0.48, 0.702, -0.863, 0.204, 0.168, 1.091], [0.479, 0.702, -0.867, 0.203, 0.168, 1.104], [0.479, 0.703, -0.834, 0.204, 0.169, 1.094], [0.479, 0.703, -0.81, 0.205, 0.17, 1.082], [0.477, 0.703, -0.779, 0.206, 0.17, 1.074], [0.478, 0.702, -0.774, 0.208, 0.17, 1.074], [0.478, 0.702, -0.755, 0.21, 0.171, 1.077], [0.477, 0.702, -0.73, 0.212, 0.171, 1.065], [0.478, 0.702, -0.735, 0.211, 0.172, 1.058], [0.477, 0.702, -0.732, 0.211, 0.172, 1.057], [0.477, 0.702, -0.736, 0.211, 0.173, 1.063], [0.477, 0.703, -0.738, 0.211, 0.172, 1.067], [0.477, 0.704, -0.745, 0.209, 0.172, 1.07], [0.476, 0.705, -0.755, 0.209, 0.171, 1.067], [0.477, 0.705, -0.771, 0.208, 0.171, 1.066]] },
  'particle/normal_pinch': { size: [64, 64], fmt: 0, flags: 2, field: [2, 0, 1, 0.015, 0.015], lean: [6, 13, 29, 20, 64, 40, 76, 56, 88, 53, 135, 80, 217, 104, 334, 116, 498, 119, 627, 114, 721, 99, 791, 80, 908, 32, 979, 14, 1025, 6, 1096, 1, 1412, 0], leanBy: [-0.001, 1, 1, -0.001], curves: [[6,255,650,253,674,242,744,188,803,134,838,96,896,44,932,19,967,1,1412,0], [0,128], [0,0], [0,128]] },
  'particle/normal_ring': { size: [64, 64], fmt: 0, flags: 2, field: [2, 0, 0.995, 0, 0], lean: [18, 0, 486, -4, 521, -22, 568, -89, 592, -108, 674, -123, 721, -110, 732, -84, 744, -36, 756, 42, 768, 99, 779, 112, 803, 121, 873, 119, 908, 107, 990, 11, 1014, 3, 1400, 0], leanBy: [0, 0.998, 1, 0], curves: [[18,0,615,5,650,37,686,116,709,185,721,209,732,229,756,235,779,212,803,159,826,92,850,41,861,20,885,6,1400,0], [0,128], [0,0], [0,128]] },
  'particle/normal_ring_rotate': { size: [64, 64], fmt: 0, flags: 2, field: [2, 0, 0.995, 0, 0], lean: [18, 0, 486, -4, 521, -22, 568, -89, 592, -108, 674, -123, 721, -110, 732, -84, 744, -36, 756, 42, 768, 99, 779, 112, 803, 121, 873, 119, 908, 107, 990, 11, 1014, 3, 1400, 0], leanBy: [-1, 0, 0, 0.999], curves: [[18,0,615,5,650,37,686,116,709,185,721,209,732,229,756,235,779,212,803,159,826,92,850,41,861,20,885,6,1400,0], [0,128], [0,0], [0,128]] },
  'particle/normal_swirl': { size: [256, 256], fmt: 0, flags: 2, field: [0, 0, 1, 0, 0], lean: [4, 0, 379, 1, 623, -5, 763, 0, 998, 0], leanBy: [1, 0, 0.507, 0], curves: [[0,255], [0,128], [0,0], [0,128]] },
  'particle/ring': { size: [64, 64], fmt: 0, flags: 2, field: [2, 0, 1, 0, 0], curves: [[0,255], [0,255], [0,255], [18,0,639,0,674,4,697,18,709,33,721,58,744,119,768,193,779,221,791,243,803,252,814,254,826,247,850,209,885,105,908,46,920,25,943,7,979,0,1389,0]] },
  'particle/shape/circle_aura': { size: [512, 512], fmt: 9, flags: 2, field: [2, 0, 1, 0, 0], around: [110,102,93,102,104,103,95,94,110,122,112,93,84,90,107,109,90,94,109,118,109,90,79,80,94,102,95,81,79,77,71,79,91,103,115,115,83,35,21,34,84,123,121,116,122,125,104,84,95,110,125,128,118,114,120,138,148,119,91,89,105,121,119,113], curves: [[1,1,300,11,341,19,403,40,500,47,526,60,558,89,582,119,628,190,640,203,649,208,658,200,664,185,672,144,681,90,693,32,702,10,713,0,1411,0]] },
  'particle/shape/circle_halo': { size: [512, 512], fmt: 9, flags: 2, field: [2, 0, 1, -0.01, -0.01], curves: [[1,0,640,1,705,10,813,34,828,5,833,0,1425,0]] },
  'particle/shape/circle_halo_mid': { size: [512, 512], fmt: 9, flags: 2, field: [2, 0, 1, -0.01, -0.01], curves: [[1,0,640,2,661,15,719,86,775,145,787,167,810,238,813,242,816,227,822,170,825,136,828,90,831,53,833,36,839,14,848,2,1425,0]] },
  'particle/shape/circle_invert': { size: [512, 512], fmt: 9, flags: 2, field: [2, 0, 0.985, 0, 0], curves: [[1,0,429,0,432,11,435,71,438,140,441,201,444,214,535,170,710,61,772,33,825,18,892,6,1003,0,1422,0]] },
  'particle/shape/circle_outline': { size: [512, 512], fmt: 9, flags: 2, field: [2, 0, 1, 0, 0], curves: [[1,0,649,0,658,9,664,26,667,42,672,83,687,231,690,247,693,253,699,254,705,249,708,238,710,213,716,148,722,93,728,46,734,18,737,10,746,1,1411,0]] },
  'particle/shape/circle_outline_2': { size: [512, 512], fmt: 9, flags: 2, field: [2, 0, 1, 0, 0], curves: [[1,0,464,1,546,12,649,43,658,52,664,67,672,115,687,235,693,253,699,254,705,250,708,241,722,121,728,82,737,51,746,41,845,11,918,1,1411,0]] },
  'particle/shape/circle_outline_glow': { size: [512, 512], fmt: 9, flags: 2, field: [2, 0, 0.995, 0.015, -0.01], curves: [[1,0,737,4,766,25,798,100,810,112,813,131,816,164,819,229,822,255,825,255,831,250,833,226,836,187,839,125,842,110,851,104,883,28,910,6,1434,0]] },
  'particle/shape/circle_ripple': { size: [512, 512], fmt: 9, flags: 2, field: [2, 0, 1.08, -0.01, -0.02], around: [2,2,3,4,7,11,15,21,27,35,43,52,61,72,83,95,108,120,131,140,148,154,160,165,169,173,177,181,184,186,188,189,189,188,187,184,180,176,171,165,158,152,145,139,133,126,120,114,108,101,94,86,77,67,56,46,37,30,23,17,12,8,5,3], curves: [[1,0,248,1,330,10,470,75,494,95,497,103,538,148,541,146,549,154,552,150,555,154,584,143,634,92,681,54,740,25,798,7,892,0,1381,0]] },
  'particle/shape/crescent': { size: [512, 512], fmt: 9, flags: 2, field: [2, 0, 0.995, -0.01, -0.02], around: [86,82,78,74,70,66,62,59,57,55,54,54,55,56,59,62,64,68,72,76,81,85,90,94,97,100,104,108,111,114,117,119,120,122,124,126,127,128,129,130,130,131,131,131,131,131,130,130,129,128,127,126,124,122,119,117,115,112,109,106,102,98,94,90], curves: [[1,0,464,1,526,7,576,20,608,39,640,77,655,112,672,169,693,218,702,248,708,255,713,252,740,127,746,106,757,78,775,51,792,34,828,16,942,0,1437,0]] },
  'particle/shape/crescent_mid': { size: [512, 512], fmt: 9, flags: 2, field: [2, 0, 0.985, 0, 0.01], around: [0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,8,35,62,83,100,113,125,134,144,152,159,164,168,172,175,178,181,184,186,188,190,191,192,192,193,193,192,191,188,185,183,178,174,168,160,152,143,132,121,110,95,77,55,28,5,0], curves: [[1,0,432,0,511,8,546,23,564,38,611,110,669,164,672,172,693,109,696,105,702,81,716,52,746,21,784,6,854,0,1428,0]] },
  'particle/shape/diamond_glow': { size: [512, 512], fmt: 9, flags: 2, field: [3.68, 0.785, 0.995, 0, 0], curves: [[1,255,376,255,441,218,494,177,587,96,637,62,705,30,781,11,845,3,933,0,1419,0]] },
  'particle/shape/diamond_invert': { size: [512, 512], fmt: 9, flags: 2, field: [8.16, 0.785, 0.995, 0, 0], around: [109,109,109,108,107,104,97,86,78,87,98,105,108,109,109,109,109,109,109,109,107,104,97,86,79,87,96,102,105,107,107,107,107,107,107,107,105,102,96,87,79,86,97,104,107,109,109,109,109,109,109,109,108,105,98,87,78,86,97,104,107,108,109,109], curves: [[1,0,353,2,362,12,368,28,376,82,382,135,385,171,388,195,391,209,394,216,403,226,423,217,476,179,546,113,608,66,667,36,734,15,831,4,930,0,1419,0]] },
  'particle/shape/shockwave_center': { size: [512, 512], fmt: 9, flags: 2, field: [2, 0, 0.985, 0, 0], around: [84,87,103,59,111,56,88,99,143,130,106,113,101,80,91,75,84,130,136,106,76,40,57,80,68,81,90,110,96,94,75,131,47,108,112,95,71,37,62,125,121,95,97,107,130,111,108,119,148,133,144,115,98,99,105,153,134,109,91,127,60,62,158,157], curves: [[1,0,204,2,303,20,362,55,397,97,403,111,406,108,450,175,473,197,497,204,532,182,587,109,634,58,667,35,722,13,857,1,1422,0]] },
  'particle/shape/square_inner': { size: [256, 256], fmt: 9, flags: 2, field: [8.639, 0, 1, 0, 0], around: [76,76,77,78,80,84,94,104,109,103,91,81,76,74,72,72,72,72,72,73,76,81,90,101,107,101,91,81,77,74,73,73,73,73,73,75,77,82,92,103,109,104,94,85,81,79,78,77,77,77,78,79,81,86,96,106,111,106,95,85,81,78,77,76], curves: [[4,0,558,24,971,236,974,124,977,190,980,122,986,175,989,22,992,93,995,98,998,11,1080,0]] },
  'particle/shape/square_invert': { size: [512, 512], fmt: 9, flags: 2, field: [4.741, 0, 1, 0, 0], around: [113,113,113,111,107,103,94,83,78,83,94,103,107,111,113,113,113,113,113,111,107,103,94,83,78,83,94,103,107,111,113,113,113,113,113,111,107,103,94,83,78,83,94,103,107,111,113,113,113,113,113,111,107,103,94,83,78,83,94,103,107,111,113,113], curves: [[1,0,391,0,403,14,412,78,415,54,417,113,420,147,423,154,426,120,429,169,438,171,444,191,602,78,719,28,872,4,1156,0]] },
  'particle/shape/star_4_glow': { size: [512, 512], fmt: 9, flags: 2, field: [8.16, 0.785, 1, 0, 0], around: [101,100,99,97,95,92,91,106,149,103,90,91,94,97,99,100,100,100,98,96,93,89,87,95,147,114,93,91,93,95,96,97,97,96,95,93,91,88,87,101,149,105,89,89,91,93,95,97,97,97,96,95,93,91,93,113,147,95,87,89,93,96,98,100], curves: [[1,253,22,247,40,234,92,157,98,143,122,123,142,111,145,104,148,107,160,104,168,98,186,96,344,46,444,22,549,8,687,2,1411,0]] },
  'particle/shape/star_4_thick': { size: [512, 512], fmt: 9, flags: 2, field: [0.354, 0, 1.13, 0, -0.01], curves: [[4,254,816,241,1126,81,1405,44,1496,23,1499,1]] },
  'particle/shape/star_thick_glow': { size: [512, 512], fmt: 9, flags: 2, field: [0.92, 0, 0.96, 0, 0], curves: [[4,255,502,255,511,250,517,236,520,239,538,210,541,215,546,198,549,202,552,192,596,131,643,91,749,41,833,20,1042,3,1499,0]] },
  'particle/shape/triangle_glow': { size: [512, 512], fmt: 9, flags: 2, field: [-3, 1.571, 0.995, 0, 0.145], around: [107,107,107,107,107,107,107,106,103,98,88,83,95,102,105,106,107,107,107,107,107,107,107,107,107,107,106,106,105,104,99,90,80,90,99,103,105,105,106,106,106,106,106,106,106,106,106,106,106,105,104,101,95,83,87,98,103,106,107,107,107,107,107,107], curves: [[1,254,119,247,163,237,209,221,245,203,280,179,394,86,441,54,500,26,558,11,628,3,725,0,1440,0]] },
  'particle/shape/triangle_inner': { size: [512, 512], fmt: 9, flags: 2, field: [-3, 1.571, 0.995, 0, 0.21], curves: [[1,0,160,2,215,11,262,26,309,50,353,82,400,125,467,195,491,198,505,196,508,191,511,101,517,10,520,0,1472,0]] },
  'particle/shape/triangle_invert': { size: [512, 512], fmt: 9, flags: 2, field: [-3, 1.571, 0.935, 0, 0.115], around: [119,119,119,119,118,118,117,114,107,91,67,57,82,104,115,120,122,123,123,123,123,123,122,122,122,121,121,118,114,105,89,64,42,64,89,105,113,118,120,121,122,122,122,123,123,123,123,123,123,121,116,105,82,57,66,90,106,114,117,118,119,119,119,119], curves: [[1,0,265,0,283,4,289,10,292,21,294,21,300,46,303,65,306,74,312,118,315,131,321,173,330,185,432,105,488,67,558,35,628,18,719,7,822,1,1481,0]] },
  'particle/sharp_halo': { size: [64, 64], fmt: 0, flags: 2, field: [2, 0, 1, 0.005, 0.01], curves: [[0,255], [0,255], [0,255], [18,255,885,255,896,252,908,231,920,190,943,77,955,36,967,13,979,1,1400,0]] },
  'particle/sharp_halo_normal': { size: [64, 64], fmt: 0, flags: 2, field: [2, 0, 1, 0.01, 0.01], lean: [6, -1, 229, 20, 662, 90, 803, 104, 908, 109, 943, 104, 955, 91, 979, 10, 990, 0, 1342, 1, 1377, -1, 1412, 1], leanBy: [0.001, 1, 1, 0.001], curves: [[6,255,885,255,896,252,908,234,920,194,943,78,955,40,967,16,979,5,1014,0,1412,0], [0,128], [0,0], [0,128]] },
  'particle/smoke/smoke1': { size: [1024, 1024], fmt: 9, flags: 0, rough: 1.06, sheet: [8, 128, 128, 0.0156], every: 4, count: 64,
    curves: [[18,18,19,20,21,21,16,13,9,6,3,2,1,1,0,0,0]],
    frames: [[0.561, 0.442, 0.209, 0.127, 0.107, 1.223], [0.503, 0.41, -0.702, 0.128, 0.117, 1.032], [0.459, 0.393, -1.353, 0.144, 0.115, 0.947], [0.416, 0.401, -1.571, 0.171, 0.099, 0.946], [0.389, 0.453, -1.665, 0.2, 0.102, 0.755], [0.384, 0.513, -1.762, 0.202, 0.113, 0.617], [0.396, 0.577, -1.815, 0.148, 0.109, 0.752], [0.425, 0.584, -1.01, 0.114, 0.093, 1.068], [0.459, 0.569, -1.191, 0.134, 0.093, 1.089], [0.491, 0.545, -0.957, 0.152, 0.107, 1.069], [0.538, 0.521, -0.871, 0.151, 0.108, 1.128], [0.588, 0.513, -1.069, 0.133, 0.094, 1.359], [0.625, 0.517, -1.053, 0.113, 0.073, 1.782], [0.636, 0.505, -0.9, 0.095, 0.073, 2.151], [0.631, 0.487, 0.145, 0.107, 0.083, 1.863], [0.603, 0.466, 0.297, 0.127, 0.095, 1.448], [0.567, 0.446, 0.263, 0.127, 0.105, 1.244]] },
  'particle/smoke/smoke2normal': { size: [1024, 1024], fmt: 8, flags: 0, rough: 0.06,
    curves: [[129,128,128,128,127,128,128,127,128,128,128,128,127,0,0,0,0], [128,128,127,128,128,127,128,128,128,128,128,128,128,0,0,0,0]],
    frames: [[0.5, 0.5, 0.971, 0.289, 0.289, 1]] },
  'particle/smoke/smoke3': { size: [1024, 1024], fmt: 9, flags: 0, rough: 1.75, sheet: [8, 128, 128, 0], every: 4, count: 64,
    curves: [[29,28,27,25,22,17,15,10,8,6,4,2,1,1,0,0,0]],
    frames: [[0.494, 0.504, 1.165, 0.021, 0.008, 1.125], [0.499, 0.545, 2.189, 0.04, 0.017, 2.074], [0.524, 0.491, 2.695, 0.071, 0.037, 1.769], [0.52, 0.442, 3.074, 0.093, 0.068, 1.018], [0.518, 0.43, 4.641, 0.097, 0.089, 0.741], [0.489, 0.479, 5.208, 0.074, 0.051, 1.691], [0.438, 0.519, 6.01, 0.105, 0.037, 2.343], [0.403, 0.531, 6.665, 0.123, 0.079, 1.257], [0.487, 0.575, 5.661, 0.105, 0.087, 1.221], [0.597, 0.616, 7.21, 0.094, 0.08, 1.288], [0.623, 0.556, 7.122, 0.143, 0.058, 0.561], [0.563, 0.492, 7.073, 0.097, 0.049, 0.072], [0.5, 0.5, 6.283, 0.05, 0.05, 0], [0.5, 0.5, 6.283, 0.05, 0.05, 0], [0.5, 0.5, 6.283, 0.05, 0.05, 0], [0.5, 0.5, 6.283, 0.05, 0.05, 0], [0.5, 0.5, 6.283, 0.05, 0.05, 0]] },
  'particle/smoke/smoke4': { size: [1024, 512], fmt: 8, flags: 0, rough: 1.5, sheet: [8, 128, 128, 0.0313], colour: 1, every: 4, count: 32,
    curves: [[41,41,35,34,27,21,17,14,11,9,6,4,3,1,1,0,0], [255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255]],
    frames: [[0.494, 0.534, 0.557, 0.15, 0.135, 1.161], [0.514, 0.545, 0.921, 0.156, 0.128, 1.021], [0.496, 0.505, 1.159, 0.169, 0.15, 0.982], [0.497, 0.494, 1.14, 0.154, 0.145, 0.98], [0.486, 0.497, 0.79, 0.145, 0.131, 1.157], [0.452, 0.501, -0.272, 0.131, 0.121, 1.226], [0.438, 0.499, -0.477, 0.15, 0.122, 1.276], [0.459, 0.516, -0.178, 0.151, 0.127, 1.218], [0.494, 0.533, 0.485, 0.15, 0.137, 1.159]] },
  'particle/swirl_0': { size: [256, 256], fmt: 8, flags: 2, field: [2, 0, 1.02, 0.005, 0.01], around: [38,34,31,32,35,37,39,40,40,40,40,39,40,45,59,82,113,130,151,161,168,176,179,180,178,180,181,179,180,178,176,165,152,136,120,106,102,100,101,105,109,120,137,160,182,190,181,159,126,100,78,58,46,39,36,34,34,33,36,42,52,58,56,47], curves: [[0,255], [1,0,327,4,423,39,458,86,461,75,473,94,479,80,482,105,485,86,488,102,497,96,535,37,573,24,602,32,690,108,731,85,734,68,766,24,822,5,1405,0]] },
  'particle/water/rain_drops_0': { size: [256, 256], fmt: 0, flags: 0, rough: 0.71, sheet: [8, 32, 128, 0.125], slope: [0, -0.301, -0.633, -0.149],
    curves: [[128,134,132,125,123,116,104,93,81,59,32,19,15,4,2,1,0], [135,129,131,130,130,127,125,126,124,124,123,123,123,124,125,125,126], [0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0], [162,152,150,141,124,121,118,126,117,124,126,124,131,128,127,126,127]],
    frames: [[0.46, 0.616, -1.529, 0.736, 0.041, 1.13], [0.581, 0.712, -1.563, 0.796, 0.047, 1.079], [0.511, 0.502, -1.534, 0.58, 0.068, 1.323], [0.525, 0.719, -1.587, 0.796, 0.065, 0.774], [0.514, 0.459, -1.539, 0.545, 0.047, 1.068], [0.54, 0.481, -1.569, 0.808, 0.031, 0.643], [0.529, 0.657, -1.551, 0.663, 0.027, 1.203], [0.549, 0.735, -1.561, 0.738, 0.047, 0.65]] },
  'particle/water/rain_drops_sheet': { size: [256, 256], fmt: 8, flags: 0, rough: 0.47, sheet: [4, 64, 64, 0.0625],
    curves: [[255,255,255,255,255,255,255,255,255,255,255,255,255,254,254,254,255], [255,255,255,255,255,255,255,255,254,226,113,14,0,0,0,0,0]],
    frames: [[0.5, 0.511, 0, 0.154, 0.121, 1.478], [0.531, 0.497, 0.7, 0.105, 0.086, 1.465], [0.522, 0.502, -0.551, 0.12, 0.097, 1.453], [0.517, 0.493, -0.31, 0.131, 0.115, 1.474], [0.516, 0.52, -0.298, 0.085, 0.066, 1.466], [0.552, 0.501, 0.665, 0.138, 0.09, 1.463], [0.518, 0.517, 0.565, 0.102, 0.066, 1.488], [0.505, 0.512, -0.189, 0.105, 0.079, 1.478], [0.53, 0.513, 0.35, 0.137, 0.107, 1.415], [0.52, 0.488, -0.813, 0.065, 0.053, 1.48], [0.515, 0.535, 0.367, 0.151, 0.09, 1.479], [0.488, 0.514, 0.375, 0.113, 0.096, 1.48], [0.531, 0.511, 0.846, 0.136, 0.098, 1.479], [0.541, 0.516, -0.511, 0.1, 0.067, 1.474], [0.513, 0.518, 0.039, 0.161, 0.112, 1.468], [0.515, 0.513, -0.402, 0.134, 0.081, 1.457]] },
  'particle/water/rain_drops_sheet_normal': { size: [256, 256], fmt: 0, flags: 0, rough: 0.47, sheet: [4, 64, 64, 0.0625], slope: [0.003, -0.244, -0.338, 0.004],
    curves: [[255,255,255,255,255,255,255,255,254,226,113,14,0,0,0,0,0], [128,124,125,126,127,125,126,124,125,133,167,195,199,200,200,201,201], [0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0], [111,114,123,123,123,123,123,124,124,134,165,196,200,200,200,201,201]],
    frames: [[0.5, 0.511, 0, 0.154, 0.121, 1.007], [0.531, 0.497, 0.7, 0.105, 0.086, 0.998], [0.522, 0.502, -0.551, 0.12, 0.097, 0.99], [0.517, 0.493, -0.31, 0.131, 0.115, 1.005], [0.516, 0.52, -0.298, 0.085, 0.066, 0.999], [0.552, 0.501, 0.665, 0.138, 0.09, 0.997], [0.518, 0.517, 0.565, 0.102, 0.066, 1.014], [0.505, 0.512, -0.189, 0.105, 0.079, 1.007], [0.53, 0.513, 0.35, 0.137, 0.107, 0.964], [0.52, 0.488, -0.813, 0.065, 0.053, 1.009], [0.515, 0.535, 0.367, 0.151, 0.09, 1.008], [0.488, 0.514, 0.375, 0.113, 0.096, 1.009], [0.531, 0.511, 0.846, 0.136, 0.098, 1.008], [0.541, 0.516, -0.511, 0.1, 0.067, 1.005], [0.513, 0.518, 0.039, 0.161, 0.112, 1.001], [0.515, 0.513, -0.402, 0.134, 0.081, 0.993]] },
  'particle/water/shower_stream_0': { size: [256, 256], fmt: 8, flags: 2, field: [0, 0, 1, 0, 0], curves: [[0,255], [4,3,66,2,83,21,98,0,286,2,300,17,318,1,412,0,426,23,441,0,628,1,637,16,684,1,708,22,740,0,839,0,904,2,927,23,942,1,998,0]] },
  'particle/water/shower_stream_0_normal': { size: [256, 256], fmt: 0, flags: 2, rough: 2.21, slope: [0, -0.118, -0.404, 0.001],
    curves: [[13,42,29,36,32,34,34,35,37,31,31,36,32,0,0,0,0], [127,127,127,127,127,127,127,127,127,127,127,127,127,0,0,0,0], [0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0], [129,127,127,128,128,128,128,127,128,127,127,128,127,0,0,0,0]],
    frames: [[0.505, 0.495, 0.328, 0.294, 0.283, 1.001]] },
  'particle/water/small_splash': { size: [256, 256], fmt: 8, flags: 0, rough: 0.43, sheet: [2, 128, 128, 0.25],
    curves: [[255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255], [226,219,202,182,160,139,119,104,88,70,49,29,14,5,1,0,0]],
    frames: [[0.524, 0.48, -0.725, 0.172, 0.151, 1.027], [0.502, 0.516, -0.566, 0.162, 0.156, 1.104], [0.464, 0.484, -0.582, 0.172, 0.161, 0.845], [0.508, 0.485, -1.9, 0.187, 0.128, 1.056]] },
  'particle/water/splash_0': { size: [1024, 1024], fmt: 8, flags: 0, rough: 1.17, sheet: [8, 128, 128, 0.0156], every: 4, count: 64,
    curves: [[95,106,123,110,103,88,78,69,64,60,51,44,39,35,29,27,21], [37,48,67,50,42,35,28,22,17,14,10,7,4,3,2,1,1]],
    frames: [[0.546, 0.688, -0.873, 0.2, 0.15, 1.039], [0.546, 0.698, -0.884, 0.197, 0.152, 0.856], [0.56, 0.707, -0.841, 0.185, 0.144, 0.803], [0.565, 0.71, -0.855, 0.175, 0.141, 0.87], [0.566, 0.708, -0.86, 0.175, 0.138, 0.937], [0.564, 0.699, -0.846, 0.18, 0.139, 1.022], [0.558, 0.692, -0.842, 0.191, 0.141, 1.043], [0.552, 0.687, -0.851, 0.198, 0.145, 1.007], [0.547, 0.683, -0.875, 0.2, 0.149, 1.023], [0.546, 0.692, -0.887, 0.199, 0.151, 0.828], [0.558, 0.704, -0.848, 0.187, 0.146, 0.817], [0.564, 0.71, -0.845, 0.177, 0.141, 0.852], [0.566, 0.709, -0.867, 0.175, 0.138, 0.93], [0.565, 0.701, -0.837, 0.178, 0.139, 1.026], [0.56, 0.694, -0.84, 0.189, 0.142, 1.016], [0.553, 0.686, -0.862, 0.197, 0.144, 1.026], [0.549, 0.683, -0.861, 0.201, 0.146, 1.041]] },
  'particle/water/splash_1': { size: [1024, 1024], fmt: 8, flags: 0, rough: 1.95, sheet: [8, 128, 128, 0.0156], every: 4, count: 64,
    curves: [[255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255], [9,22,46,78,66,61,59,49,43,35,14,9,5,3,0,0,0]],
    frames: [[0.494, 0.503, -0.271, 0.044, 0.04, 5.624], [0.498, 0.498, -0.297, 0.056, 0.051, 5.245], [0.503, 0.496, -0.462, 0.067, 0.062, 4.518], [0.51, 0.493, -0.531, 0.078, 0.072, 3.676], [0.517, 0.49, -0.614, 0.089, 0.083, 3.024], [0.522, 0.487, -0.756, 0.1, 0.094, 2.465], [0.526, 0.484, -0.888, 0.111, 0.105, 2.047], [0.532, 0.483, -0.978, 0.122, 0.115, 1.725], [0.536, 0.481, -1.051, 0.134, 0.123, 1.471], [0.54, 0.479, -1.082, 0.146, 0.132, 1.245], [0.545, 0.478, -1.131, 0.157, 0.141, 1.091], [0.548, 0.475, -1.166, 0.169, 0.15, 0.948], [0.554, 0.474, -1.198, 0.18, 0.158, 0.838], [0.557, 0.472, -1.203, 0.19, 0.167, 0.744], [0.56, 0.469, -1.216, 0.201, 0.176, 0.658], [0.564, 0.468, -1.237, 0.212, 0.185, 0.599], [0.569, 0.464, -1.251, 0.222, 0.192, 0.546]] },
  'particle/water/splash_10': { size: [384, 128], fmt: 8, flags: 0, rough: 2.21, sheet: [3, 128, 128, 0.3333],
    curves: [[254,253,254,255,255,255,255,255,255,255,254,254,254,253,252,246,252], [1,1,3,20,23,26,25,23,12,6,4,3,3,1,1,0,0]],
    frames: [[0.575, 0.44, 1.049, 0.197, 0.165, 1.339], [0.523, 0.386, 0.52, 0.224, 0.147, 1.124], [0.42, 0.341, 0.719, 0.263, 0.15, 0.575]] },
  'particle/water/splash_1_normal': { size: [1024, 1024], fmt: 0, flags: 0, rough: 1.94, sheet: [8, 128, 128, 0.0156], slope: [-0.002, 0.079, -0.271, -0.007], every: 4, count: 64,
    curves: [[9,22,45,78,65,60,59,49,42,35,14,9,5,3,0,0,0], [128,128,128,129,128,128,128,127,129,128,128,128,128,128,128,128,128], [0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0], [128,128,132,127,128,127,129,129,127,128,128,128,128,128,128,128,128]],
    frames: [[0.494, 0.503, -0.253, 0.044, 0.04, 4.598], [0.498, 0.498, -0.29, 0.056, 0.051, 4.298], [0.503, 0.496, -0.454, 0.067, 0.062, 3.697], [0.51, 0.493, -0.524, 0.078, 0.072, 3.009], [0.517, 0.49, -0.606, 0.09, 0.083, 2.474], [0.522, 0.487, -0.776, 0.1, 0.094, 2.013], [0.526, 0.485, -0.891, 0.111, 0.105, 1.669], [0.532, 0.483, -0.976, 0.122, 0.115, 1.41], [0.536, 0.481, -1.052, 0.134, 0.123, 1.203], [0.54, 0.478, -1.085, 0.146, 0.132, 1.016], [0.545, 0.478, -1.12, 0.157, 0.141, 0.891], [0.549, 0.474, -1.177, 0.168, 0.15, 0.774], [0.554, 0.474, -1.197, 0.18, 0.158, 0.683], [0.557, 0.472, -1.208, 0.19, 0.167, 0.605], [0.56, 0.468, -1.217, 0.201, 0.176, 0.537], [0.563, 0.468, -1.235, 0.212, 0.185, 0.489], [0.569, 0.465, -1.259, 0.222, 0.192, 0.445]] },
  'particle/water/splash_2': { strip: [128, 128], fmt: 0, flags: 2, across: [0, 0, 0, 3, 7, 7, 7, 4, 3, 4, 25, 21, 21, 14, 14, 24, 33, 26, 35, 34, 36, 47, 36, 17, 9, 5, 1, 3, 1, 0, 0, 0, 0], along: [0, 0, 0, 4, 9, 7, 7, 19, 20, 23, 30, 25, 23, 12, 20, 26, 24, 25, 17, 12, 15, 20, 25, 13, 16, 12, 11, 12, 9, 2, 0, 0, 0], rgb: [212, 231, 235] },
  'particle/water/splash_3': { size: [256, 256], fmt: 0, flags: 2, field: [-5, 1.571, 1.135, 0.04, 0.44], curves: [[1,186,4,164,7,181,22,186,51,174,54,185,75,165,133,186,136,175,145,183,195,162,365,164,368,153,379,162,456,144,1499,152], [1,210,4,191,7,204,45,194,54,206,75,188,133,206,136,197,145,204,195,187,365,189,368,180,420,184,456,173,1499,181], [1,205,4,190,7,203,22,206,45,196,54,206,75,189,133,208,136,199,145,205,195,188,365,191,368,182,420,186,456,175,778,185,1499,184], [1,114,4,65,22,151,34,122,37,165,40,125,45,165,75,97,107,173,154,149,174,87,379,98,667,4,1499,0]] },
  'particle/water/splash_4': { size: [128, 128], fmt: 0, flags: 2, field: [2, 0, 1.25, -0.035, -0.04], around: [77,60,48,77,85,77,73,53,71,66,47,62,75,78,82,72,97,112,141,142,119,143,145,140,123,127,109,97,107,121,100,123,122,131,106,107,128,131,118,101,103,89,75,56,69,58,67,72,77,82,103,98,103,115,122,121,144,150,137,136,117,104,112,91], curves: [[3,141,9,172,26,143,32,163,67,168,73,151,103,167,378,146,618,172,706,135,735,143,741,164,747,142,771,178,829,155,1122,255,1315,255], [3,141,9,172,26,143,32,163,67,168,73,151,103,167,378,146,618,172,706,135,735,143,741,164,747,142,771,178,829,155,1122,255,1315,255], [3,141,9,172,26,143,32,163,67,168,73,151,103,167,378,146,618,172,706,135,735,143,741,164,747,142,771,178,829,155,1122,255,1315,255], [3,136,9,73,15,125,26,112,32,154,38,102,44,114,50,72,67,76,73,105,179,74,272,115,437,103,460,136,466,106,472,129,729,12,1315,0]] },
  'particle/water/splash_9': { size: [512, 128], fmt: 8, flags: 0, rough: 1.35, sheet: [4, 128, 128, 0.25],
    curves: [[254,255,255,255,255,255,255,255,255,255,254,254,254,254,254,249,234], [12,14,16,28,50,47,55,59,44,17,5,3,3,2,1,0,0]],
    frames: [[0.618, 0.542, 1.229, 0.128, 0.109, 1.582], [0.575, 0.532, 1.144, 0.151, 0.127, 1.136], [0.57, 0.502, 1.139, 0.166, 0.136, 0.997], [0.565, 0.479, 1.241, 0.207, 0.142, 0.572]] },
  'sprites/sunsprite': { size: [128, 128], fmt: 0, flags: 0, field: [2, 0, 1.12, 0, 0], around: [86,98,106,116,130,128,122,106,100,96,94,94,99,105,112,121,146,123,112,102,96,89,90,89,90,98,105,106,99,95,93,93,89,100,110,121,136,140,133,111,102,97,93,90,95,99,108,117,129,115,107,100,96,91,95,99,105,116,129,119,107,99,94,92], curves: [[9,252,67,235,144,149,149,154,155,143,161,152,167,131,173,140,196,109,202,119,214,101,302,63,308,54,437,22,442,29,448,21,519,13,700,3,1333,0], [9,251,44,244,67,227,144,136,149,139,155,129,161,136,167,116,173,124,196,94,202,101,214,86,261,61,366,26,460,12,653,3,1333,0], [9,210,26,197,38,166,44,157,56,110,85,83,144,56,161,56,167,48,173,51,196,39,202,42,214,36,308,18,437,7,618,2,1333,0], [0,255]] },
  'sprites/sunsprite_greyscale': { size: [128, 128], fmt: 0, flags: 0, field: [2, 0, 1.12, 0, 0], around: [86,99,108,116,130,129,122,106,101,96,95,94,99,105,112,121,146,123,114,102,97,89,91,89,90,99,105,107,99,97,95,93,89,100,112,120,135,141,134,112,102,97,97,93,96,99,112,117,128,115,111,100,97,94,99,103,105,120,133,122,108,100,97,93], curves: [[9,255,32,250,44,237,56,207,73,186,144,121,149,124,155,115,161,123,167,105,173,113,196,87,202,95,214,81,261,60,366,28,478,13,700,2,1333,0], [9,255,32,250,44,237,56,207,73,186,144,121,149,124,155,115,161,123,167,105,173,113,196,87,202,95,214,81,261,60,366,28,478,13,700,2,1333,0], [9,255,32,250,44,237,56,207,73,186,144,121,149,124,155,115,161,123,167,105,173,113,196,87,202,95,214,81,261,60,366,28,478,13,700,2,1333,0], [0,255]] },
  'particle/misc/star_0': { size: [128, 128], fmt: 8, flags: 2, draw: ['poly', 255, 10, 0, -960, 235, -324, 913, -297, 380, 124, 564, 777, 0, 400, -564, 777, -380, 124, -913, -297, -235, -324] },
  'particle/misc/arrow_0': { size: [32, 64], fmt: 8, flags: 2, draw: ['poly', 255, 7, 0, -1900, 950, -600, 520, -600, 520, 1900, -520, 1900, -520, -600, -950, -600] },
  'particle/misc/lambda': { size: [256, 256], fmt: 9, flags: 2, draw: ['poly', 255, 10, -560, -950, 0, -950, 620, 560, 850, 500, 950, 850, 420, 980, -60, -120, -560, 950, -950, 950, -250, -560] },
  'particle/shape/arrow_sharp': { size: [512, 512], fmt: 9, flags: 2, draw: ['poly', 255, 4, 0, -500, 640, 100, 0, -280, -640, 100] },
  'particle/shape/strings': { size: [500, 500], fmt: 9, flags: 2, draw: ['line',-560,0,-560,-340,22,0,0,255,'line',-560,0,-560,340,22,0,0,255,'line',-250,0,-250,-620,26,0,0,255,'line',-250,0,-250,420,26,0,0,255,'line',0,0,0,-820,28,0,0,255,'line',0,0,0,800,28,0,0,255,'line',330,0,330,-340,24,0,0,255,'line',330,0,330,300,24,0,0,255] },
  'particle/shape/glass': { size: [512, 512], fmt: 9, flags: 2, draw: ['poly', 255, 3, 470, -840, -570, 200, 90, 840] },
  'particle/shape/glass_shine': { size: [512, 512], fmt: 9, flags: 2, draw: ['poly',255,4,320,-690,470,-840,250,480,-120,540,'poly',255,3,-570,200,-300,-60,-240,560,'poly',-255,3,-500,190,-330,20,-290,420,'line',-570,200,90,840,14,14,0,255,'line',90,840,470,-840,14,14,0,255] },
  'particle/shape/star_4': { size: [512, 512], fmt: 9, flags: 2, draw: ['dot', 0, 0, 30, 260, 190, 'rays', 4, 0, 0, 0, 360, 0, 680, 34, 16, 0, 255] },
  'particle/shape/star_8': { size: [512, 512], fmt: 9, flags: 2, draw: ['dot', 0, 0, 90, 60, 255, 'dot', 0, 0, 0, 700, 60, 'rays', 4, 0, 0, 0, 360, 0, 760, 48, 20, 0, 255, 'rays', 4, 0, 0, 45, 360, 0, 560, 44, 20, 0, 255] },
  'particle/shape/star_16': { size: [512, 512], fmt: 9, flags: 2, draw: ['dot',0,0,150,90,255,'dot',0,0,0,1100,80,'rays',4,0,0,0,360,0,820,60,24,0,255,'rays',4,0,0,45,360,0,680,50,24,0,255,'rays',8,0,0,22.5,360,0,560,42,24,0,255] },
  'particle/shape/star_4_thick_glow': { size: [128, 128], fmt: 9, flags: 2, draw: ['dot', 0, 0, 0, 900, 90, 'rays', 4, 0, 0, 0, 360, 0, 800, 90, 70, 0, 255] },
  'particle/shape/star_diamond': { size: [512, 512], fmt: 9, flags: 2, draw: ['poly', 255, 8, 0, -350, 60, -110, 190, 0, 60, 110, 0, 350, -60, 110, -190, 0, -60, -110] },
  'particle/shape/star_diamond_glow': { size: [512, 512], fmt: 9, flags: 2, draw: ['dot', 0, 0, 40, 560, 90, 'rays', 2, 0, 0, 90, 360, 0, 720, 60, 50, 0, 255, 'poly', 255, 8, 0, -360, 60, -110, 190, 0, 60, 110, 0, 360, -60, 110, -190, 0, -60, -110] },
  'particle/shape/sparks_sheet': { size: [256, 256], fmt: 8, flags: 2, sheet: [2, 128, 128, 0.25], count: 4, draw: ['dot', 0, 0, 60, 700, 130, 'dot', 0, 0, 90, 120, 255, 'rays', 4, 0, 0, -90, 360, 0, 650, 90, 40, 0, 255] },
  'particle/shape/sparks_thick_sheet': { size: [256, 256], fmt: 8, flags: 2, sheet: [2, 128, 128, 0.25], count: 4, draw: ['dot', 0, 0, 200, 120, 255, 'rays', 4, 0, 0, -90, 360, 0, 650, 230, 50, 0, 255] },
  'particle/shape/embers_group': { size: [512, 512], fmt: 9, flags: 2, draw: ['sparks', 110, 0, 0, 820, 30, 20, 255] },
  'particle/shape/impact': { size: [512, 512], fmt: 9, flags: 2, draw: ['ring', 0, 0, 720, 20, 30, 255, 0, 360, 'rays', 16, 0, 0, 0, 360, 640, 980, 60, 30, 60, 255] },
  'particle/shape/shockwave': { size: [512, 512], fmt: 9, flags: 2, draw: ['rays', 90, 0, 0, 0, 360, 480, 900, 16, 24, 70, 60] },
  'particle/shape/shockwave_fill': { size: [512, 512], fmt: 9, flags: 2, draw: ['dot', 0, 0, 660, 60, 255, 'rays', 28, 0, 0, 0, 360, 560, 880, 130, 30, 60, 255] },
  'particle/shape/shockwave_mid': { size: [512, 512], fmt: 9, flags: 2, draw: ['ring', 0, 0, 650, 10, 60, 150, 0, 360, 'rays', 36, 0, 0, 0, 360, 630, 980, 50, 40, 75, 230] },
  'particle/shape/circle_wind': { size: [512, 512], fmt: 9, flags: 2, draw: ['dot', 0, 0, 620, 30, 255, 'rays', 14, 0, 0, 0, 360, 560, 760, 130, 20, 30, 255] },
  'particle/shape/circle_wind_line': { size: [512, 512], fmt: 9, flags: 2, draw: ['ring', 0, 0, 720, 4, 6, 150, 0, 360, 'ring', 30, 0, 800, 4, 6, 150, -70, 110, 'ring', 0, 20, 850, 4, 6, 150, 40, 200, 'ring', -20, -10, 780, 4, 6, 150, 150, 330] },
  'particle/shape/circle_flame': { size: [512, 512], fmt: 9, flags: 2, draw: ['ring',0,0,690,14,24,255,0,360,'ring',30,10,770,20,20,255,-60,70,'ring',-20,20,790,18,20,255,80,170,'ring',-10,-30,780,20,20,255,190,290,'rays',30,0,0,0,360,720,900,30,20,60,255] },
  'particle/shape/electricity_sheet': { size: [512, 256], fmt: 8, flags: 2, sheet: [4, 128, 128, 0.125], count: 8, draw: ['dot', 0, 0, 0, 1500, 40, 'bolt', -860, 0, 860, 0, 260, 16, 170, 110, 'bolt', -860, 0, 860, 0, 260, 14, 16, 255] },
  'particle/shape/confetti_sheet': { size: [512, 512], fmt: 8, flags: 2, sheet: [4, 128, 128, 0.0625], count: 16, draw: ['poly', 210, 8, -620, 60, -300, -330, 200, -520, 850, -500, 640, 340, 300, 120, -100, 80, -520, 160] },
  'particle/lightning/lightning1': { size: [1024, 512], fmt: 9, flags: 0, sheet: [8, 128, 64, 0], count: 64, draw: ['bolt', -1900, 0, 1900, 0, 450, 8, 24, 140] },
  'particle/lightning/lightning2': { size: [1024, 512], fmt: 9, flags: 0, sheet: [4, 256, 64, 0], count: 32, draw: ['bolt', -3600, 0, 3600, 0, 560, 16, 40, 170] },
  'particle/light/light_shafts_2': { size: [256, 256], fmt: 8, flags: 2, draw: ['dot', 0, 0, 130, 180, 255, 'rays', 26, 0, 0, 0, 360, 60, 900, 50, 50, 75, 220] },
  'particle/light/light_shafts_3': { size: [128, 512], fmt: 8, flags: 2, draw: ['line', 0, -4000, 0, 3700, 80, 0, 120, 220, 'rays', 9, 0, -4000, 30, 120, 0, 4200, 120, 180, 60, 120] },
  'particle/light/light_shafts_4': { size: [256, 256], fmt: 8, flags: 2, draw: ['dot', 0, -1000, 0, 900, 110, 'rays', 26, 0, -1000, 18, 150, 0, 1900, 50, 70, 65, 120] },
  'particle/light/light_shafts_5': { size: [256, 256], fmt: 8, flags: 2, draw: ['rays', 18, 0, 0, 0, 360, 200, 900, 30, 60, 70, 110] },
  'particle/misc/energyball': { size: [512, 512], fmt: 8, flags: 0, sheet: [8, 64, 64, 0.0156], count: 64, draw: ['ring',0,0,740,30,120,90,0,360,'bolt',-740,0,0,-740,160,20,60,130,'bolt',0,-740,740,0,160,20,60,130,'bolt',740,0,0,740,160,20,60,130,'bolt',0,740,-740,0,160,20,60,130] },
  'particle/animals/fish1': { size: [1024, 1024], fmt: 0, flags: 0, rgb: [96, 98, 66], sheet: [4, 256, 256, 0.0625], count: 16, draw: ['poly', 255, 17, -880, 30, -700, -90, -450, -180, -250, -230, -100, -380, -20, -240, 250, -170, 560, -60, 900, -190, 820, 0, 900, 290, 590, 90, 350, 130, 280, 260, 150, 190, -250, 230, -650, 160] },
  'particle/water/ripple_single': { size: [224, 64], fmt: 8, flags: 2, grow: 1, sheet: [7, 32, 32, 0.0714], count: 14, draw: ['ring', 0, 0, 840, 170, 190, 130, 0, 360] },
  'particle/water/ripple_group': { size: [256, 256], fmt: 8, flags: 2, grow: 1, sheet: [4, 64, 64, 0.0625], count: 16, draw: ['ring', -560, -560, 200, 60, 60, 150, 0, 360, 'ring', 360, -420, 330, 50, 60, 130, 0, 360, 'ring', -420, 430, 440, 16, 40, 70, 0, 360, 'ring', 440, 480, 300, 80, 60, 120, 0, 360] },
  'particle/water/splash_6': { size: [256, 256], fmt: 0, flags: 2, draw: ['dot', 0, 60, 405, 420, 190, 'rays', 12, 0, 0, 0, 360, 0, 880, 190, 120, 50, 190, 'sparks', 24, 0, 0, 850, 70, 60, 190], rgb: [255, 255, 255] },
  'particle/water/splash_7': { size: [256, 256], fmt: 0, flags: 2, draw: ['dot', 0, 0, 378, 308, 220, 'rays', 14, 0, 0, 0, 360, 0, 950, 170, 60, 60, 220, 'sparks', 40, 0, 0, 900, 60, 40, 220], rgb: [255, 255, 255] },
  'particle/water/splash_8': { size: [256, 256], fmt: 0, flags: 2, draw: ['dot', 0, 0, 162, 224, 190, 'rays', 8, 0, 0, 0, 360, 0, 860, 120, 60, 50, 190, 'sparks', 20, 0, 0, 800, 50, 40, 190], rgb: [255, 255, 255] },
  'particle/water/splash_5': { size: [128, 256], fmt: 0, flags: 2, rgb: [255, 255, 255], draw: ['dot', 0, 600, 486, 560, 190, 'rays', 9, 0, 1000, -125, 80, 0, 2100, 280, 140, 55, 190, 'sparks', 16, 0, -200, 900, 90, 60, 190] },
  'particle/water/sprinkles_0': { size: [256, 256], fmt: 8, flags: 2, draw: ['sparks', 120, 0, 0, 820, 16, 14, 160] },
  'particle/magic/glyph_0': { size: [1024, 1024], fmt: 8, flags: 2, draw: ['ring',0,0,800,5,4,255,0,360,'ring',0,0,560,5,4,255,0,360,'runes',26,680,70,7,255,'gon',6,555,30,1,5,4,255,'gon',6,380,0,1,5,4,255,'gon',4,370,0,1,8,4,255,'dot',407,235,80,4,-255,'ring',407,235,80,5,4,255,0,360,'dot',0,470,80,4,-255,'ring',0,470,80,5,4,255,0,360,'dot',-407,235,80,4,-255,'ring',-407,235,80,5,4,255,0,360,'dot',-407,-235,80,4,-255,'ring',-407,-235,80,5,4,255,0,360,'dot',0,-470,80,4,-255,'ring',0,-470,80,5,4,255,0,360,'dot',407,-235,80,4,-255,'ring',407,-235,80,5,4,255,0,360,'ring',0,0,680,130,120,45,0,360] },
  'particle/magic/glyph_1': { size: [1024, 1024], fmt: 8, flags: 2, draw: ['ring',0,0,800,5,4,255,0,360,'ring',0,0,560,5,4,255,0,360,'runes',26,680,70,7,255,'gon',6,555,0,1,5,4,255,'gon',6,555,0,2,5,4,255,'gon',6,300,30,1,6,4,255,'gon',6,250,30,1,4,4,255,'ring',0,0,680,130,120,45,0,360] },
  'particle/magic/glyph_2': { size: [1024, 1024], fmt: 8, flags: 2, draw: ['ring', 0, 0, 800, 5, 4, 255, 0, 360, 'ring', 0, 0, 560, 5, 4, 255, 0, 360, 'runes', 26, 680, 70, 7, 255, 'ring', 0, 0, 680, 130, 120, 45, 0, 360] },
  'particle/magic/glyph_3': { size: [1024, 1024], fmt: 8, flags: 2, draw: ['runes', 30, 720, 65, 7, 255, 'runes', 24, 540, 55, 6, 255, 'runes', 18, 400, 45, 5, 130] },
  'particle/tech/tech_0': { size: [256, 256], fmt: 8, flags: 2, draw: ['ring',0,0,800,140,4,255,20,268,'ring',0,0,560,60,4,255,60,330,'ring',0,0,400,60,4,255,-100,110,'ring',0,0,945,6,4,255,0,360,'ring',0,0,250,8,4,255,0,360] },
  'particle/tech/tech_1': { size: [256, 256], fmt: 8, flags: 2, draw: ['ring',0,0,945,6,4,150,0,360,'ring',0,0,660,6,4,150,20,268,'ring',0,0,500,6,4,150,-100,200,'ring',0,0,250,6,4,150,0,360,'line',0,-945,0,-660,6,6,4,150,'line',890,-320,620,-225,6,6,4,150] },
  'particle/star': { size: [64, 64], fmt: 0, flags: 2, rgb: [255, 255, 255], draw: ['dot', 0, 0, 260, 320, 255, 'line', 0, 0, 200, -800, 175, 30, 260, 250, 'line', 0, 0, 700, -430, 165, 30, 260, 250, 'line', 0, 0, 700, 260, 170, 30, 260, 250, 'line', 0, 0, -220, 760, 175, 30, 260, 250, 'line', 0, 0, -700, 260, 170, 30, 260, 250, 'line', 0, 0, -740, -330, 165, 30, 260, 250, 'line', 0, 0, -170, -560, 170, 30, 260, 250, 'line', 0, 0, 280, 560, 170, 30, 260, 250, 'line', 0, 0, 620, -60, 150, 30, 260, 250, 'line', 0, 0, -470, -900, 60, 2, 50, 255, 'line', 0, 0, 500, 920, 60, 2, 50, 255] },
};
Object.keys(BASE_SHAPES).forEach((name, i) => {
  const s = BASE_SHAPES[name];
  BASE_TEXTURES[name] = () => s.strip ? baseStrip(s) : s.field ? baseField(s) : s.draw ? baseDraw(s, 101 + i) : baseBlob(s, 101 + i);
});

// Plain, noise and cell pictures. noflow and flatnormal are one value; uniform_256 is noise with half of it 0 and the rest
// spread evenly, each channel its own; fur is noise along a measured curve. The cell pictures have one point in
// each square of a grid, placed by chance, that repeats at the edges: voronoi is how far the nearest one is, voronoi_local
// the lines between the cells, fur_voronoi a hair in each cell with a height and a tint of its own.
function basePixels(size, fmt, flags, nomip, at) {
  const rgba = new Uint8Array(size * size * 4), v = [0, 0, 0, 255];
  for (let y = 0, i = 0; y < size; y++) for (let x = 0; x < size; x++, i += 4) {
    at(x, y, v);
    for (let c = 0; c < 4; c++) rgba[i + c] = Math.max(0, Math.min(255, Math.round(v[c])));
  }
  return { w: size, h: size, rgba, fmt, flags, nomip };
}
const baseChance = (x, y, z, seed) => baseHash3(x, y, z, seed) * 0.5 + 0.5;
function baseCells(size, cells, seed, use) {
  const side = size / cells;
  return (x, y, v) => {
    const cx = Math.floor((x + 0.5) / side), cy = Math.floor((y + 0.5) / side);
    let near = 1e9, next = 1e9, gx = 0, gy = 0;
    for (let j = cy - 2; j <= cy + 2; j++) for (let i = cx - 2; i <= cx + 2; i++) {
      const wx = (i + cells) % cells, wy = (j + cells) % cells;
      const dx = (i + baseChance(wx, wy, 0, seed)) * side - x - 0.5, dy = (j + baseChance(wx, wy, 1, seed)) * side - y - 0.5, d = Math.sqrt(dx * dx + dy * dy);
      if (d < near) { next = near; near = d; gx = wx; gy = wy; } else if (d < next) next = d;
    }
    use(v, near, next, gx, gy);
  };
}
const baseFlat = (size, r, g, b, a) => () => basePixels(size, 0, 0, true, (x, y, v) => { v[0] = r; v[1] = g; v[2] = b; v[3] = a; });
const baseGrey = (v, g) => { v[0] = v[1] = v[2] = g; };
Object.assign(BASE_TEXTURES, {
  'util/noflow': baseFlat(32, 127, 127, 0, 255),
  'util/flatnormal': baseFlat(16, 255, 126, 0, 127),
  'util/uniform_256': () => basePixels(256, 0, 0, false, (x, y, v) => { for (let c = 0; c < 4; c++) v[c] = baseChance(x, y, c, 301) * 510 - 255; }),
  'util/fur': () => basePixels(128, 9, 0, true, (x, y, v) => { v[0] = baseStops([0, 0, 100, 17, 250, 26, 500, 94, 750, 218, 900, 240, 1000, 255], baseChance(x, y, 0, 302) * 1000); }),
  'util/fur_voronoi': () => basePixels(256, 0, 0, true, baseCells(256, 32, 303, (v, near, next, x, y) => {
    const edge = Math.min(1, (next - near) / 5);
    v[0] = 220 * edge * (1 - near / 14); v[1] = 85 + 85 * baseChance(x, y, 2, 303) * (0.5 + 0.5 * edge); v[2] = 235 * baseChance(x, y, 3, 303);
  })),
  'pattern/voronoi': () => basePixels(256, 0, 0, false, baseCells(256, 6, 304, (v, near) => baseGrey(v, near * 3.2))),
  'pattern/voronoi_local': () => basePixels(256, 0, 0, false, baseCells(256, 6, 304, (v, near, next) => { baseGrey(v, 230 * Math.pow(Math.max(0, 1 - (next - near) / 16), 2.2)); })),
  'gradient/gradient_toon': () => ({ ...baseRamp([[0, 0, 0, 0], [39, 0, 0, 0], [40, 255, 255, 255], [63, 255, 255, 255]]), fmt: 9 }),
  'gradient/blend_gradient': () => baseGlow(256, [[0, 0], [20, 18], [38, 40], [56, 67], [80, 108], [110, 160], [136, 203], [161, 235], [181, 254]]),
});

// ---- shared shader includes ------------------------------------------------------------------
// The names, arguments and results are what scenes' own shaders call (docs/BASE_FILES.md lists
// which); the code is ours. Written for the player's shader setup: HLSL is defined, so screen
// positions follow Direct3D (y down).

BASE_FILES['shaders/common.h'] = `
#define M_PI 3.14159265359
#define M_PI_HALF 1.57079632679
#define M_PI_2 6.28318530718
#define SQRT_2 1.41421356237
#define SQRT_3 1.73205080756

// hue, saturation, value (all 0..1) to RGB
vec3 hsv2rgb(vec3 c) {
  vec3 ramp = clamp(abs(fract(c.x + vec3(0.0, 2.0 / 3.0, 1.0 / 3.0)) * 6.0 - 3.0) - 1.0, 0.0, 1.0);
  return c.z * mix(vec3(1.0), ramp, c.y);
}
// RGB to hue, saturation, value; grey has hue 0
vec3 rgb2hsv(vec3 c) {
  float hi = max(c.r, max(c.g, c.b)), lo = min(c.r, min(c.g, c.b)), span = 6.0 * (hi - lo) + 1e-10;
  float hue = hi == c.r ? fract((c.g - c.b) / span) : hi == c.g ? (c.b - c.r) / span + 1.0 / 3.0 : (c.r - c.g) / span + 2.0 / 3.0;
  return vec3(hue, (hi - lo) / (hi + 1e-10), hi);
}
// turns v by r radians
vec2 rotateVec2(vec2 v, float r) {
  float c = cos(r), s = sin(r);
  return vec2(c * v.x - s * v.y, s * v.x + c * v.y);
}
// note the weights: red 0.11, green 0.59, blue 0.3
float greyscale(vec3 tint) {
  return tint.r * 0.11 + tint.g * 0.59 + tint.b * 0.3;
}
`;

BASE_FILES['shaders/common_blending.h'] = `
vec4 Desaturate(vec3 tint, float amount) {
  float grey = tint.r * 0.3 + tint.g * 0.59 + tint.b * 0.11;
  return vec4(mix(tint, vec3(grey), amount), 1.0);
}

// hue (0..1), saturation, lightness
vec3 RGBToHSL(vec3 tint) {
#ifdef HDR
  tint = clamp(tint, 0.0, 1.0);
#endif
  float hi = max(tint.r, max(tint.g, tint.b)), lo = min(tint.r, min(tint.g, tint.b)), d = hi - lo;
  float l = (hi + lo) * 0.5;
  if (d == 0.0) return vec3(0.0, 0.0, l);
  float s = l < 0.5 ? d / (hi + lo) : d / (2.0 - hi - lo);
  float h = tint.r == hi ? (tint.g - tint.b) / (6.0 * d)
          : tint.g == hi ? 1.0 / 3.0 + (tint.b - tint.r) / (6.0 * d)
          : 2.0 / 3.0 + (tint.r - tint.g) / (6.0 * d);
  if (h < 0.0) h += 1.0; else if (h > 1.0) h -= 1.0;
  return vec3(h, s, l);
}
// one channel of HSLToRGB: lo and hi are the channel's range, hue picks the place on the colour wheel
float HueToRGB(float lo, float hi, float hue) {
  if (hue < 0.0) hue += 1.0; else if (hue > 1.0) hue -= 1.0;
  if (hue * 6.0 < 1.0) return lo + (hi - lo) * 6.0 * hue;
  if (hue * 2.0 < 1.0) return hi;
  if (hue * 3.0 < 2.0) return lo + (hi - lo) * (2.0 / 3.0 - hue) * 6.0;
  return lo;
}
vec3 HSLToRGB(vec3 hsl) {
  if (hsl.y == 0.0) return vec3(hsl.z);
  float hi = hsl.z < 0.5 ? hsl.z * (1.0 + hsl.y) : hsl.z + hsl.y - hsl.y * hsl.z, lo = 2.0 * hsl.z - hi;
  return vec3(HueToRGB(lo, hi, hsl.x + 1.0 / 3.0), HueToRGB(lo, hi, hsl.x), HueToRGB(lo, hi, hsl.x - 1.0 / 3.0));
}
// brightness scales, saturation mixes from the colour's luminance, contrast mixes from middle grey
vec3 ContrastSaturationBrightness(vec3 tint, float brt, float sat, float con) {
  vec3 c = tint * brt;
  c = mix(vec3(dot(c, vec3(0.2125, 0.7154, 0.0721))), c, sat);
  return mix(vec3(0.5), c, con);
}

// Photoshop-style blend modes: base is what is underneath, blend what goes on top.
// Arithmetic ones work on any size; the ones that choose by value work per channel.
#define BlendNormal(base, blend) (blend)
#define BlendMultiply(base, blend) ((base) * (blend))
#define BlendAverage(base, blend) (((base) + (blend)) * 0.5)
#define BlendDifference(base, blend) abs((base) - (blend))
#define BlendExclusion(base, blend) ((base) + (blend) - 2.0 * (base) * (blend))
#define BlendLightenf(base, blend) max((base), (blend))
#define BlendDarkenf(base, blend) min((base), (blend))
#define BlendLighten BlendLightenf
#define BlendDarken BlendDarkenf
#define BlendLinearDodgef(base, blend) ((base) + (blend))
#define BlendLinearBurnf(base, blend) max((base) + (blend) - 1.0, 0.0)
#define BlendScreenf(base, blend) (1.0 - (1.0 - (base)) * (1.0 - (blend)))
#define BlendOpacity(base, blend, F, O) mix((base), F((base), (blend)), (O))

float BlendOverlayf(float base, float blend) { return base < 0.5 ? 2.0 * base * blend : 1.0 - 2.0 * (1.0 - base) * (1.0 - blend); }
float BlendSoftLightf(float base, float blend) {
  return blend < 0.5 ? 2.0 * base * blend + base * base * (1.0 - 2.0 * blend) : sqrt(base) * (2.0 * blend - 1.0) + 2.0 * base * (1.0 - blend);
}
float BlendColorDodgef(float base, float blend) { return blend == 1.0 ? blend : min(base / (1.0 - blend), 1.0); }
float BlendColorBurnf(float base, float blend) { return blend == 0.0 ? blend : max(1.0 - (1.0 - base) / blend, 0.0); }
float BlendLinearLightf(float base, float blend) { return blend < 0.5 ? BlendLinearBurnf(base, 2.0 * blend) : BlendLinearDodgef(base, 2.0 * (blend - 0.5)); }
float BlendVividLightf(float base, float blend) { return blend < 0.5 ? BlendColorBurnf(base, 2.0 * blend) : BlendColorDodgef(base, 2.0 * (blend - 0.5)); }
float BlendPinLightf(float base, float blend) { return blend < 0.5 ? BlendDarkenf(base, 2.0 * blend) : BlendLightenf(base, 2.0 * (blend - 0.5)); }
float BlendHardMixf(float base, float blend) { return BlendVividLightf(base, blend) < 0.5 ? 0.0 : 1.0; }
float BlendReflectf(float base, float blend) { return blend == 1.0 ? blend : min(base * base / (1.0 - blend), 1.0); }

#define WL_EACH_CHANNEL(f, x, y) vec3(f((x).r, (y).r), f((x).g, (y).g), f((x).b, (y).b))
vec3 BlendScreen(vec3 base, vec3 blend) { return BlendScreenf(base, blend); }
vec3 BlendOverlay(vec3 base, vec3 blend) { return WL_EACH_CHANNEL(BlendOverlayf, base, blend); }
vec3 BlendSoftLight(vec3 base, vec3 blend) { return WL_EACH_CHANNEL(BlendSoftLightf, base, blend); }
vec3 BlendHardLight(vec3 base, vec3 blend) { return BlendOverlay(blend, base); }
vec3 BlendColorDodge(vec3 base, vec3 blend) { return WL_EACH_CHANNEL(BlendColorDodgef, base, blend); }
vec3 BlendColorBurn(vec3 base, vec3 blend) { return WL_EACH_CHANNEL(BlendColorBurnf, base, blend); }
vec3 BlendLinearLight(vec3 base, vec3 blend) { return WL_EACH_CHANNEL(BlendLinearLightf, base, blend); }
vec3 BlendVividLight(vec3 base, vec3 blend) { return WL_EACH_CHANNEL(BlendVividLightf, base, blend); }
vec3 BlendPinLight(vec3 base, vec3 blend) { return WL_EACH_CHANNEL(BlendPinLightf, base, blend); }
vec3 BlendHardMix(vec3 base, vec3 blend) { return WL_EACH_CHANNEL(BlendHardMixf, base, blend); }
vec3 BlendReflect(vec3 base, vec3 blend) { return WL_EACH_CHANNEL(BlendReflectf, base, blend); }
vec3 BlendGlow(vec3 base, vec3 blend) { return BlendReflect(blend, base); }
vec3 BlendAdd(vec3 base, vec3 blend) { return min(base + blend, vec3(1.0)); }
vec3 BlendLinearDodge(vec3 base, vec3 blend) { return min(base + blend, vec3(1.0)); }
vec3 BlendSubstract(vec3 base, vec3 blend) { return max(base + blend - 1.0, vec3(0.0)); }
vec3 BlendLinearBurn(vec3 base, vec3 blend) { return max(base + blend - 1.0, vec3(0.0)); }
vec3 BlendNegation(vec3 base, vec3 blend) { return 1.0 - abs(1.0 - base - blend); }
vec3 BlendPhoenix(vec3 base, vec3 blend) { return min(base, blend) - max(base, blend) + 1.0; }
vec3 BlendTint(vec3 base, vec3 blend) { return max(base.r, max(base.g, base.b)) * blend; }
vec3 BlendHue(vec3 base, vec3 blend) { vec3 b = RGBToHSL(base); return HSLToRGB(vec3(RGBToHSL(blend).x, b.y, b.z)); }
vec3 BlendSaturation(vec3 base, vec3 blend) { vec3 b = RGBToHSL(base); return HSLToRGB(vec3(b.x, RGBToHSL(blend).y, b.z)); }
vec3 BlendColor(vec3 base, vec3 blend) { vec3 t = RGBToHSL(blend); return HSLToRGB(vec3(t.x, t.y, RGBToHSL(base).z)); }
vec3 BlendLuminosity(vec3 base, vec3 blend) { vec3 b = RGBToHSL(base); return HSLToRGB(vec3(b.x, b.y, RGBToHSL(blend).z)); }

// The layer's blend mode is the BLENDMODE switch (its numbers: docs/BASE_FILES.md); the first
// argument is not used. A over B by opacity; modes 5, 10 and 31 don't mix.
vec3 ApplyBlending(const int blendMode, in vec3 A, in vec3 B, in float opacity) {
#if BLENDMODE == 5
  return min(A, B);
#elif BLENDMODE == 10
  return max(A, B);
#elif BLENDMODE == 31
  return A + B * opacity;
#else
  vec3 top;
#if BLENDMODE == 1
  top = BlendDarken(A, B);
#elif BLENDMODE == 2
  top = BlendMultiply(A, B);
#elif BLENDMODE == 3
  top = BlendColorBurn(A, B);
#elif BLENDMODE == 4 || BLENDMODE == 20
  top = BlendSubstract(A, B);
#elif BLENDMODE == 6
  top = BlendLighten(A, B);
#elif BLENDMODE == 7
  top = BlendScreen(A, B);
#elif BLENDMODE == 8
  top = BlendColorDodge(A, B);
#elif BLENDMODE == 9
  top = BlendAdd(A, B);
#elif BLENDMODE == 11
  top = BlendOverlay(A, B);
#elif BLENDMODE == 12
  top = BlendSoftLight(A, B);
#elif BLENDMODE == 13
  top = BlendHardLight(A, B);
#elif BLENDMODE == 14
  top = BlendVividLight(A, B);
#elif BLENDMODE == 15
  top = BlendLinearLight(A, B);
#elif BLENDMODE == 16
  top = BlendPinLight(A, B);
#elif BLENDMODE == 17
  top = BlendHardMix(A, B);
#elif BLENDMODE == 18
  top = BlendDifference(A, B);
#elif BLENDMODE == 19
  top = BlendExclusion(A, B);
#elif BLENDMODE == 21
  top = BlendReflect(A, B);
#elif BLENDMODE == 22
  top = BlendGlow(A, B);
#elif BLENDMODE == 23
  top = BlendPhoenix(A, B);
#elif BLENDMODE == 24
  top = BlendAverage(A, B);
#elif BLENDMODE == 25
  top = BlendNegation(A, B);
#elif BLENDMODE == 26
  top = BlendHue(A, B);
#elif BLENDMODE == 27
  top = BlendSaturation(A, B);
#elif BLENDMODE == 28
  top = BlendColor(A, B);
#elif BLENDMODE == 29
  top = BlendLuminosity(A, B);
#elif BLENDMODE == 30
  top = BlendTint(A, B);
#elif BLENDMODE == 32
  top = A + A * B;
#else
  top = B;
#endif
  return mix(A, top, opacity);
#endif
}
`;

BASE_FILES['shaders/common_vertex.h'] = `
// columns: tangent, bitangent (the tangent's w gives its side), normal
mat3 BuildTangentSpace(const vec3 nrm, const vec4 signedTangent) {
  return mat3(signedTangent.xyz, cross(nrm, signedTangent.xyz) * signedTangent.w, nrm);
}
// the same, each axis moved by the model's turn
mat3 BuildTangentSpace(const mat3 modelTransform, const vec3 nrm, const vec4 signedTangent) {
  vec3 bitangent = cross(nrm, signedTangent.xyz) * signedTangent.w;
  return mat3(mul(signedTangent.xyz, modelTransform), mul(bitangent, modelTransform), mul(nrm, modelTransform));
}
void BuildTangentSpace(const mat3 modelTransform, const vec3 nrm, const vec4 signedTangent, out vec3 tanPlaced, out vec3 bitanPlaced) {
  tanPlaced = mul(signedTangent.xyz, modelTransform);
  bitanPlaced = mul(cross(nrm, signedTangent.xyz) * signedTangent.w, modelTransform);
}
`;

// The texture format numbers are those of .tex files (the player's readTex).
BASE_FILES['shaders/common_normal.h'] = `
#define FORMAT_RGBA8888 0
#define FORMAT_RGB888 1
#define FORMAT_RGB565 2
#define FORMAT_ETC1_RGB8 3
#define FORMAT_DXT5 4
#define FORMAT_ETC2_RGBA8 5
#define FORMAT_DXT3 6
#define FORMAT_DXT1 7
#define FORMAT_RG88 8
#define FORMAT_R8 9
#define FORMAT_RG1616F 10
#define FORMAT_R16F 11
#define FORMAT_BC7 12

// Normal maps keep x and y; where they sit depends on the texture format (TEX1FORMAT). Block
// compressed ones keep x in alpha, and y is read a little lower than its middle.
vec2 DecompressNormalXY(vec4 nrm) {
#if TEX1FORMAT >= FORMAT_ETC1_RGB8 && TEX1FORMAT <= FORMAT_DXT1 || TEX1FORMAT == FORMAT_BC7
  return vec2(nrm.a, nrm.g) * 2.0 - vec2(1.0, 0.965);
#elif TEX1FORMAT == FORMAT_RG88
  return nrm.rg * 2.0 - 1.0;
#else
  return vec2(nrm.a, nrm.g) * 2.0 - 1.0;
#endif
}
vec3 DecompressNormal(vec4 nrm) {
  vec2 xy = DecompressNormalXY(nrm);
  return vec3(xy, sqrt(clamp(1.0 - dot(xy, xy), 0.0, 1.0)));
}
// x, y, z and a mask in w (the channel x didn't use)
vec4 DecompressNormalWithMask(vec4 nrm) {
#if TEX1FORMAT >= FORMAT_ETC1_RGB8 && TEX1FORMAT <= FORMAT_DXT1 || TEX1FORMAT == FORMAT_BC7
  vec4 n = vec4(vec2(nrm.a, nrm.g) * 2.0 - vec2(0.965, 1.0), 0.0, nrm.r);
#elif TEX1FORMAT == FORMAT_RG88
  vec4 n = vec4(nrm.rg * 2.0 - 1.0, 0.0, nrm.a);
#else
  vec4 n = vec4(vec2(nrm.a, nrm.g) * 2.0 - 1.0, 0.0, nrm.r);
#endif
  n.z = sqrt(clamp(1.0 - dot(n.xy, n.xy), 0.0, 1.0));
  return n;
}
`;

BASE_FILES['shaders/common_fragment.h'] = `
#include "common_normal.h"

// clip space (x, y, w) to 0..1 across the frame, y down
vec2 ClipSpaceToScreenSpace(in vec3 clipSpacePosition) {
  return clipSpacePosition.xy / clipSpacePosition.z * vec2(0.5, -0.5) + 0.5;
}
float ComputeMaterialSpecularPower(const float roughness, const float metallic) {
  return (1.01 - roughness) * mix(400.0, 250.0, metallic);
}
float ComputeMaterialSpecularStrength(const float roughness, const float metallic) {
  return (0.5 + metallic * 0.5) * (1.0 - roughness * 0.9);
}
// a point light: facing times the square of a straight falloff to 0 at radius
vec3 ComputeLight(const vec3 nrm, const vec3 toLight2, const vec3 tint, const float radius) {
  float dist = length(toLight2), fall = clamp((radius - dist) / radius, 0.0, 1.0);
  return tint * clamp(dot(toLight2 / dist, nrm), 0.0, 1.0) * fall * fall;
}
// the same with a shine (added to specularResult), half-Lambert wrap and a metal rim
vec3 ComputeLightSpecular(const vec3 nrm, const vec3 toLight2, const vec3 tint, const float radius, const vec3 toEye2,
    const float specularPower, const float specularStrength, const float halfLambert, const float metallicTerm, inout vec3 specularResult) {
  float dist = length(toLight2), fall = clamp((radius - dist) / radius, 0.0, 1.0);
  vec3 dir = toLight2 / dist;
  specularResult += pow(max(0.0, dot(normalize(toEye2 + dir), nrm)), specularPower) * specularStrength * fall * tint;
  float facing = dot(dir, nrm), wrapped = facing * 0.5 + 0.5;
  float rimStrength = metallicTerm * 2.0;
  float rim = pow((1.0 - clamp(dot(nrm, toEye2), 0.0, 1.0)) * pow(wrapped, 0.25), 6.0 - rimStrength) * rimStrength;
  return tint * (clamp(mix(facing, wrapped, halfLambert), 0.0, 1.0) + rim) * fall * fall;
}
float ConvertSampleR8(vec4 texel2) { return texel2.r; }
// one- and two-channel textures: grey in colour and the last channel in alpha (one channel: white)
vec4 ConvertTextureFormat(const int format, vec4 texel2) {
  if (format == FORMAT_RG88 || format == FORMAT_RG1616F) return texel2.rrrg;
  if (format == FORMAT_R8 || format == FORMAT_R16F) return vec4(1.0, 1.0, 1.0, texel2.r);
  return texel2;
}
vec4 SelectTextureFormatCustom(const int format, vec4 singleResult, vec4 dualResult, vec4 result) {
  if (format == FORMAT_RG88 || format == FORMAT_RG1616F) return dualResult;
  if (format == FORMAT_R8 || format == FORMAT_R16F) return singleResult;
  return result;
}
vec4 ConvertTexture0Format(vec4 texel2) {
#if TEX0FORMAT
  return ConvertTextureFormat(TEX0FORMAT, texel2);
#else
  return texel2;
#endif
}
// the colour as the blend mode wants it: 3 premultiplied, 4 premultiplied over middle grey
void PrepareNativeBlending(inout vec4 tint) {
#if NATIVEBLENDPREP == 3
  tint.rgb *= tint.a;
#elif NATIVEBLENDPREP == 4
  tint.rgb = tint.rgb * tint.a + 0.5 * (1.0 - tint.a);
#endif
}
`;

BASE_FILES['shaders/common_fog.h'] = `
#if FOG_DIST
uniform vec3 g_FogDistanceColor;
uniform vec4 g_FogDistanceParams;
#endif
#if FOG_HEIGHT
uniform vec3 g_FogHeightColor;
uniform vec4 g_FogHeightParams;
#endif

// x: how far into the distance fog, y: how far into the height fog (params x start, y length)
vec2 CalculateFogPixelState(float viewDirLength, float worldPosHeight) {
  vec2 state = vec2(0.0);
#if FOG_DIST
  state.x = (viewDirLength - g_FogDistanceParams.x) / g_FogDistanceParams.y;
#endif
#if FOG_HEIGHT
  state.y = (worldPosHeight - g_FogHeightParams.x) / g_FogHeightParams.y;
#endif
  return state;
}
// fog amount: params z + params w times the square of the clamped state
float wl_fogAmount(float state, vec4 params) {
  float t = clamp(state, 0.0, 1.0);
  return params.z + params.w * t * t;
}
vec3 ApplyFog(in vec3 tint, in vec2 fogPixelState) {
#if FOG_HEIGHT
  tint = mix(tint, g_FogHeightColor, wl_fogAmount(fogPixelState.y, g_FogHeightParams));
#endif
#if FOG_DIST
  tint = mix(tint, g_FogDistanceColor, wl_fogAmount(fogPixelState.x, g_FogDistanceParams));
#endif
  return tint;
}
float ApplyFogAlpha(in float alpha, in vec2 fogPixelState) {
  float f = 0.0;
#if FOG_DIST
  f = wl_fogAmount(fogPixelState.x, g_FogDistanceParams);
#endif
#if FOG_HEIGHT
  f = max(f, wl_fogAmount(fogPixelState.y, g_FogHeightParams));
#endif
  f = clamp(f, 0.0, 1.0);
  return alpha * (1.0 - f * f);
}
`;

BASE_FILES['shaders/common_depth.h'] = `
uniform vec4 g_DepthLinearizeParams;
uniform vec4 g_DepthLinearizeParamsPerspective;

// a depth buffer value to distance: (d z + w) / (d x + y) with the engine's params
float LinearizeSceneDepth(float depthSample) {
  vec4 p = g_DepthLinearizeParams;
  return (depthSample * p.z + p.w) / (depthSample * p.x + p.y);
}
float LinearizeSceneDepthPerspective(float depthSample) {
  vec4 p = g_DepthLinearizeParamsPerspective;
  return (depthSample * p.z + p.w) / (depthSample * p.x + p.y);
}
// 1 where the depths agree, falling off once they differ by more than 2 % (at least 0.01)
float CalculateVolumetricsDepthWeight(float targetDepth, float sampleDepth) {
  float off = abs(sampleDepth - targetDepth) / max(abs(targetDepth) * 0.02, 0.01);
  return 1.0 / (1.0 + off * off);
}
`;

BASE_FILES['shaders/common_softblending.h'] = `
#include "common_depth.h"

uniform float g_SoftBlendDistance; // {"material":"ui_editor_properties_soft_blend_distance","default":1.0,"range":[0.01,4],"require":{"SOFTBLENDING":1}}

// fades a particle out as it nears what is already drawn behind it (SOFTBLEND_DEPTH_SAMPLER)
float ComputeSoftBlend(vec4 screenCoord) {
  float scene = LinearizeSceneDepth(texSample2D(SOFTBLEND_DEPTH_SAMPLER, screenCoord.xy / screenCoord.w * 0.5 + 0.5).r);
  float self = LinearizeSceneDepth(screenCoord.z / screenCoord.w);
  return clamp((scene - self) / max(g_SoftBlendDistance, 0.0001), 0.0, 1.0);
}
`;

// The projective map from the unit square to a four-cornered shape (Heckbert 1989): corners
// p0 (0,0), p1 (1,0), p2 (1,1), p3 (0,1). Affine when the shape is a parallelogram.
BASE_FILES['shaders/common_perspective.h'] = `
mat3 squareToQuad(vec2 p0, vec2 p1, vec2 p2, vec2 p3) {
  vec2 sum = p0 - p1 + p2 - p3, d1 = p1 - p2, d2 = p3 - p2;
  float det = d1.x * d2.y - d2.x * d1.y;
  if (det == 0.0 || (sum.x == 0.0 && sum.y == 0.0))
    return mat3(vec3(p1 - p0, 0.0), vec3(p2 - p1, 0.0), vec3(p0, 1.0));
  float g = (sum.x * d2.y - d2.x * sum.y) / det, h = (d1.x * sum.y - sum.x * d1.y) / det;
  return mat3(vec3(p1 - p0 + g * p1, g), vec3(p3 - p0 + h * p3, h), vec3(p0, 1.0));
}
`;

// Blurs of g_Texture0 (the including shader declares it) along d: Gaussian taps merged in pairs, so
// each texture read takes two texels (the offsets and weights are the ones Wallpaper Engine's
// effects are tuned for). The radial ones turn round a centre instead.
BASE_FILES['shaders/common_blur.h'] = `
vec4 wl_pair(vec2 u, vec2 d, float at, float weight) {
  return (texSample2D(g_Texture0, u + d * at) + texSample2D(g_Texture0, u - d * at)) * weight;
}
vec4 blur13a(vec2 u, vec2 d) {
  return texSample2D(g_Texture0, u) * 0.1976406528809576 + wl_pair(u, d, 1.4091998770852122, 0.2959855056006557)
    + wl_pair(u, d, 3.2979348079914822, 0.0935333619980593) + wl_pair(u, d, 5.2062900776825969, 0.0116608059608062);
}
// seven taps folded into four reads, not mirrored
vec4 blur7a(vec2 u, vec2 d) {
  return texSample2D(g_Texture0, u + d * 2.3515644035337887) * 0.2028175528299753
    + texSample2D(g_Texture0, u + d * 0.469433779698372) * 0.4044856614512112
    + texSample2D(g_Texture0, u - d * 1.4091998770852121) * 0.3213933537319605
    + texSample2D(g_Texture0, u - d * 3.0) * 0.0713034319868530;
}
vec4 blur3a(vec2 u, vec2 d) { return texSample2D(g_Texture0, u) * 0.5 + wl_pair(u, d, 1.0, 0.25); }
vec3 blur13(vec2 u, vec2 d) { return blur13a(u, d).rgb; }
vec3 blur7(vec2 u, vec2 d) { return blur7a(u, d).rgb; }
vec3 blur3(vec2 u, vec2 d) { return blur3a(u, d).rgb; }

vec2 blurRotateVec2(vec2 v, float r) {
  float c = cos(r), s = sin(r);
  return vec2(c * v.x - s * v.y, s * v.x + c * v.y);
}
// u's offset from the centre, turned by angle: a pair reads the turned place and its mirror
// through u (not the opposite turn)
vec4 wl_turnPair(vec2 center, vec2 off2, float angle, float weight) {
  vec2 step = blurRotateVec2(off2, angle) - off2;
  return (texSample2D(g_Texture0, center + off2 + step) + texSample2D(g_Texture0, center + off2 - step)) * weight;
}
vec4 wl_turned(vec2 center, vec2 off2, float angle) { return texSample2D(g_Texture0, center + blurRotateVec2(off2, angle)); }
vec4 blurRadial13a(vec2 u, vec2 center, float amt) {
  vec2 off2 = u - center; float a = amt * 0.025;
  return texSample2D(g_Texture0, u) * 0.1976406528809576 + wl_turnPair(center, off2, 1.4091998770852122 * a, 0.2959855056006557)
    + wl_turnPair(center, off2, 3.2979348079914822 * a, 0.0935333619980593) + wl_turnPair(center, off2, 5.2062900776825969 * a, 0.0116608059608062);
}
vec4 blurRadial7a(vec2 u, vec2 center, float amt) {
  vec2 off2 = u - center; float a = amt * 0.025;
  return wl_turned(center, off2, 2.3515644035337887 * a) * 0.2028175528299753 + wl_turned(center, off2, 0.469433779698372 * a) * 0.4044856614512112
    + wl_turned(center, off2, -1.4091998770852121 * a) * 0.3213933537319605 + wl_turned(center, off2, -3.0 * a) * 0.0713034319868530;
}
vec4 blurRadial3a(vec2 u, vec2 center, float amt) {
  vec2 off2 = u - center;
  return texSample2D(g_Texture0, center + off2) * 0.5 + wl_turnPair(center, off2, amt * 0.025, 0.25);
}
`;

// An effect's result put back on the layer (COMPOSITE: 0 the effect alone, 1 over the original with
// the layer's blend mode, 2 under it, 3 only where the original is see-through).
BASE_FILES['shaders/common_composite.h'] = `
#include "common.h"
#include "common_blending.h"

uniform float g_CompositeAlpha; // {"material":"compositealpha","default":1,"range":[0.0, 2.0]}
uniform vec2 g_CompositeOffset; // {"material":"compositeoffset","default":"0 0","linked":true,"range":[-10.0, 10.0]}
uniform vec3 g_CompositeColor; // {"material":"compositecolor","default":"1 1 1","type":"color"}

vec2 ApplyCompositeOffset(vec2 uvOut, vec2 textureResolution) {
#if COMPOSITE != 0
  uvOut += g_CompositeOffset / textureResolution;
#endif
  return uvOut;
}
vec4 ApplyComposite(vec4 under, vec4 fx) {
#if COMPOSITEMONO == 1
  fx.rgb = vec3(greyscale(fx.rgb));
#endif
  fx.rgb *= g_CompositeColor;
#if COMPOSITE == 1
  fx.rgb = ApplyBlending(BLENDMODE, under.rgb, fx.rgb, fx.a * g_CompositeAlpha);
  fx.a = max(fx.a * clamp(g_CompositeAlpha, 0.0, 1.0), under.a);
#elif COMPOSITE == 2
  fx.a *= clamp(g_CompositeAlpha, 0.0, 1.0);
  fx = mix(fx, under, under.a);
#elif COMPOSITE == 3
  fx.a *= clamp(g_CompositeAlpha, 0.0, 1.0) * (1.0 - under.a);
#endif
  return fx;
}
`;

// Physically based light (Cook-Torrance: GGX spread, Smith-Schlick shadowing, Schlick's Fresnel),
// with the clamps Wallpaper Engine's pictures expect (no value under 0.001 where it divides).
const BASE_PBR_TERMS = `
// reflectance rising to 1 at a grazing angle
vec3 FresnelSchlick(float cosLight, vec3 f02) {
  return f02 + (1.0 - f02) * pow(max(1.0 - cosLight, 0.001), 5.0);
}
// from pos to the nearest point on the segment a-b
vec3 PointSegmentDelta(vec3 pos, vec3 segmentA, vec3 segmentB) {
  vec3 ab = segmentB - segmentA;
  float len2 = dot(ab, ab);
  if (len2 == 0.0) return segmentA - pos;
  return segmentA + clamp(dot(pos - segmentA, ab) / len2, 0.0, 1.0) * ab - pos;
}
// how many tiny facets face H, for roughness r (alpha = r squared)
float Distribution_GGX(vec3 N, vec3 H, float roughness) {
  float a2 = roughness * roughness * roughness * roughness, nh = max(dot(N, H), 0.0);
  float d = nh * nh * (a2 - 1.0) + 1.0;
  return a2 / (M_PI * d * d);
}
float Schlick_GGX(float NV, float roughness) {
  float k = (roughness + 1.0) * (roughness + 1.0) / 8.0;
  return NV / (NV * (1.0 - k) + k);
}
float GeoSmith(vec3 N, vec3 V, vec3 L, float roughness) {
  return Schlick_GGX(max(dot(N, V), 0.001), roughness) * Schlick_GGX(max(dot(N, L), 0.001), roughness);
}
`;
BASE_FILES['shaders/common_pbr.h'] = `
#include "common.h"
${BASE_PBR_TERMS}
// one light: L from the surface to the light (its length is the distance), V towards the eye.
// With GRADIENT_SAMPLER the facing looks up a colour ramp (toon shading); RIMLIGHTING lights the edge.
vec3 ComputePBRLight(vec3 N, vec3 L, vec3 V, vec3 surf, vec3 lightTint, vec3 f02, float roughness, float metallic) {
  float dist = length(L);
  L /= dist;
  vec3 H = normalize(V + L);
  vec3 F = FresnelSchlick(max(dot(H, V), 0.0), f02);
  vec3 reflected = Distribution_GGX(N, H, roughness) * GeoSmith(N, V, L, roughness) * F;
  float nv = max(dot(N, V), 0.0);
  float lit = step(0.01, lightTint.x + lightTint.y + lightTint.z);
#ifdef GRADIENT_SAMPLER
  float wrapped = max(dot(N, L) * 0.5 + 0.5, 0.0);
#if TEX4FORMAT == FORMAT_R8 || TEX4FORMAT == FORMAT_RG88
  vec3 NL = texSample2D(GRADIENT_SAMPLER, vec2(wrapped, 0.0)).rrr;
#else
  vec3 NL = texSample2D(GRADIENT_SAMPLER, vec2(wrapped, 0.0)).rgb;
#endif
#if RIMLIGHTING
  float rim = pow(1.0 - nv, RIM_LIGHTING_EXPONENT) * RIM_LIGHTING_AMOUNT * NL.x * lit;
  NL = max(NL, vec3(rim));
  metallic -= clamp(rim, 0.0, 1.0);
#endif
  vec3 spec = reflected / max(4.0 * nv * NL, vec3(0.001));
#else
  float NL = max(dot(N, L), 0.0);
#if RIMLIGHTING
  float rim = pow(1.0 - nv, RIM_LIGHTING_EXPONENT) * RIM_LIGHTING_AMOUNT * NL * lit;
  NL = max(NL, rim);
  metallic -= clamp(rim, 0.0, 1.0);
#endif
  vec3 spec = reflected / max(4.0 * nv * NL, 0.001);
#endif
  vec3 diff = (1.0 - metallic) * (1.0 - F);
  return (diff * surf / M_PI + spec) * (lightTint / (dist * dist)) * NL;
}
// light on top of the ambient colour; in HDR scenes what passes 1 is kept, and light past 2 adds a
// little more
vec3 CombineLighting(vec3 litSum, vec3 amb) {
#if HDR
  float len = length(litSum);
  return clamp(amb + litSum, 0.0, 1.0) + litSum * (clamp(len - 2.0, 0.0, 1.0) * 0.5 / max(0.01, len));
#else
  return amb + litSum;
#endif
}
`;

// The light terms of Wallpaper Engine 2.9's "4" shaders. The player writes PerformLighting_V1 in
// after the last ComputePBRLightShadowInfinite (models.js): every light of the scene in one list,
// with shadows from the shadow atlas. Lights reach to their radius, falling off as
// (1 - distance / radius) to the light's exponent. The soft-shadow (PCSS) form is left out: it
// needs SHADOW_PCSS_ENABLED, which the player never sets; SHADOW_PCSS_ACTIVE stays 0 (the player
// looks for that name to know this file is the 2.9 one).
BASE_FILES['shaders/common_pbr_2.h'] = `
#include "common.h"
#define SHADOW_PCSS_ACTIVE 0
${BASE_PBR_TERMS}
// the last of three shadow cascades fades out over its outer tenth
float CalculateLastShadowCascadeFade(vec2 projectedCoords) {
  float edge = max(abs(projectedCoords.x * 2.0 - 1.0), abs(projectedCoords.y * 2.0 - 1.0));
  return smoothstep(0.99 - 0.10, 0.99, edge);
}

#if LIGHTING
uniform sampler2D g_TextureLightCookie;
#endif
#if LIGHTING && LIGHTS_SHADOW_MAPPING_QUALITY
uniform sampler2DShadow g_TextureShadowAtlas;
uniform vec4 g_TextureShadowAtlasTexel;
// quality 1: one comparison; above that nine, in a ring of eight around the centre
float PerformFixedShadowMapping(vec3 p) {
#if LIGHTS_SHADOW_MAPPING_QUALITY == 1
  return texSample2DCompare(g_TextureShadowAtlas, p.xy, p.z).r;
#else
  vec2 side = g_TextureShadowAtlasTexel.xy * 1.02323, corner = g_TextureShadowAtlasTexel.xy * 0.81616;
  // read row by row, top left first
  vec2 at[9] = vec2[9](-corner, vec2(0.0, -side.y), vec2(corner.x, -corner.y), vec2(-side.x, 0.0), vec2(0.0),
                       vec2(side.x, 0.0), vec2(-corner.x, corner.y), vec2(0.0, side.y), corner);
  float sum = 0.0;
  for (int i = 0; i < 9; i++) sum += texSample2DCompare(g_TextureShadowAtlas, p.xy + at[i], p.z).r;
  return sum / 9.0;
#endif
}
// the light's place in the atlas: xy its corner, zw its size
float PerformShadowMapping(vec3 p, vec4 atlas, vec4 projectionInfo, float penumbra, vec2 noisePosition, vec3 dx, vec3 dy) {
  return PerformFixedShadowMapping(vec3(p.xy * atlas.zw + atlas.xy, p.z));
}
float PerformDirectionalShadowMapping(vec3 p, vec4 atlas, vec4 shadowParams, vec2 noisePosition, vec3 dx, vec3 dy) {
  return PerformFixedShadowMapping(vec3(p.xy * atlas.zw + atlas.xy, p.z));
}
float PerformPointShadowMapping(vec4 p, vec4 atlas, vec4 projectionInfo, float penumbra, vec2 noisePosition, vec3 dx, vec3 dy) {
  return PerformFixedShadowMapping(p.xyz);
}
#endif

// a point through a light's view and projection, to 0..1 across its picture (y down); behind the
// light it lands off the picture (y = 2)
vec3 CalculateProjectedCoords(vec3 placed, mat4 shadowViewProjection) {
  vec4 p = mul(vec4(placed, 1.0), shadowViewProjection);
  p.xyz /= p.w;
  p.xy = p.xy * vec2(0.5, -0.5) + 0.5;
  p.y = mix(p.y, 2.0, step(p.w, 0.0));
  return p.xyz;
}
vec3 CalculateDirectionalShadowProjectedDelta(vec3 worldDelta, mat4 shadowViewProjection) {
  vec3 p = mul(vec4(worldDelta, 0.0), shadowViewProjection).xyz;
  p.xy *= vec2(0.5, -0.5);
  return p;
}
// one cascade of a sun's shadow; w is 1 where the point is outside this cascade
vec4 CalculateProjectedCoordsCascades(vec3 placed, mat4 shadowViewProjection) {
  vec4 p = mul(vec4(placed, 1.0), shadowViewProjection);
#if REVERSEDEPTH
  p.w = (abs(p.x) >= 0.99 || abs(p.y) >= 0.99 || p.z <= 0.01) ? 1.0 : 0.0;
#else
  p.w = (abs(p.x) >= 0.99 || abs(p.y) >= 0.99 || p.z >= 0.99) ? 1.0 : 0.0;
#endif
  p.xy = p.xy * 0.5 + 0.5;
  p.y = 1.0 - p.y;
  return p;
}
// a point light's six faces sit in the atlas as 2 across and 3 down: +x -x / +y -y / +z -z
vec4 CalculateProjectedCoordsPoint(vec3 placed, vec3 lightOrigin, vec2 projectionScale, vec4 projectionInfo, vec4 atlas) {
  vec3 d = placed - lightOrigin, a = abs(d);
  vec2 step2 = atlas.zw * vec2(0.5, 0.3333);
  vec3 v;
  vec2 cell;
  if (a.x >= a.y && a.x >= a.z) {
    if (d.x >= 0.0) { v = vec3(d.z, d.y, -d.x); cell = vec2(0.0, 0.0); }
    else { v = vec3(-d.z, d.y, d.x); cell = vec2(step2.x, 0.0); }
  } else if (a.y >= a.x && a.y >= a.z) {
    if (d.y >= 0.0) { v = vec3(d.x, d.z, -d.y); cell = vec2(0.0, step2.y); }
    else { v = vec3(d.x, -d.z, d.y); cell = step2; }
  } else {
    if (d.z >= 0.0) { v = vec3(-d.x, d.y, -d.z); cell = vec2(0.0, step2.y * 2.0); }
    else { v = d; cell = vec2(step2.x, step2.y * 2.0); }
  }
  // depth from projectionInfo: z' = z * x + y, w' = z * z_ + w
  vec4 p = vec4(v.xy, v.z * projectionInfo.x + projectionInfo.y, v.z * projectionInfo.z + projectionInfo.w);
  p.xyz /= p.w;
  p.xy = p.xy * (projectionScale * vec2(0.5, -0.5)) + 0.5;
  p.y = mix(p.y, 2.0, step(p.w, 0.0));
  p.xy = p.xy * step2 + (atlas.xy + cell);
  return p;
}

// how much the surface faces the light, as shadows and light both use it
float GetShadowLightNormalFactor(vec3 N, vec3 L) {
  float nl = dot(N, L);
#if DOUBLESIDEDLIGHTING
  nl = abs(nl);
#endif
#ifdef LIGHTING_NORMAL_FACTOR
  nl = mix(nl, 1.0, LIGHTING_NORMAL_FACTOR);
#endif
  return nl;
}

// one light's colour on the surface, radiance already fallen off. The shadow darkens the light and
// its highlight; with GRADIENT_SAMPLER the facing looks up a colour ramp. rimFirst: the rim light
// takes from the metal before the diffuse part is worked out (sun lights) or after (the others).
vec3 wl_pbrShade(vec3 N, vec3 L, vec3 V, vec3 surf, vec3 lightTint, vec3 rad, vec3 specularTint, vec3 f0,
                 float roughness, float metallic, float shadowFactor, float nl, bool rimFirst) {
  vec3 H = normalize(V + L);
  vec3 F = FresnelSchlick(max(dot(H, V), 0.0), f0);
  vec3 reflected = shadowFactor * Distribution_GGX(N, H, roughness) * GeoSmith(N, V, L, roughness) * F;
  float nv = max(dot(N, V), 0.0);
  vec3 diff = (1.0 - metallic) * (1.0 - F);
#ifdef GRADIENT_SAMPLER
  float wrapped = max(min(shadowFactor, nl) * 0.5 + 0.5, 0.0);
#if TEX4FORMAT == FORMAT_R8 || TEX4FORMAT == FORMAT_RG88
  vec3 NL = texSample2DLod(GRADIENT_SAMPLER, vec2(wrapped, 0.0), 0.0).rrr;
#else
  vec3 NL = texSample2DLod(GRADIENT_SAMPLER, vec2(wrapped, 0.0), 0.0).rgb;
#endif
#if RIMLIGHTING
  float rim = shadowFactor * pow(1.0 - nv, RIM_LIGHTING_EXPONENT) * RIM_LIGHTING_AMOUNT * NL.x * step(0.001, lightTint.x + lightTint.y + lightTint.z);
  NL = max(NL, vec3(rim));
  metallic -= clamp(rim, 0.0, 1.0);
#endif
  vec3 spec = reflected / max(4.0 * nv * NL, vec3(0.001));
#else
  float NL = max(nl * shadowFactor, 0.0);
#if RIMLIGHTING
  float rim = shadowFactor * pow(1.0 - nv, RIM_LIGHTING_EXPONENT) * RIM_LIGHTING_AMOUNT * NL * step(0.001, lightTint.x + lightTint.y + lightTint.z);
  NL = max(NL, rim);
  metallic -= clamp(rim, 0.0, 1.0);
#endif
  vec3 spec = reflected / max(4.0 * nv * NL, 0.001);
#endif
  if (rimFirst) diff = (1.0 - metallic) * (1.0 - F);
  return (diff * surf / M_PI + spec * specularTint) * rad * NL;
}

// a light with a place and a reach; L is the normalised direction, dist its distance
vec3 ComputePBRLightShadow(vec3 N, vec3 L, vec3 V, vec3 surf, vec3 lightTint, float radius, float exponent, vec3 specularTint,
                           vec3 f0, float roughness, float metallic, float shadowFactor, float dist, float nl) {
  float falloff = clamp(1.0 - dist / radius, 0.0, 1.0);
  // the smallest float keeps pow's base above 0
  return wl_pbrShade(N, L, V, surf, lightTint, lightTint * pow(falloff + 1.17549435e-38, exponent), specularTint, f0, roughness, metallic, shadowFactor, nl, false);
}
// the same, L from the surface to the light
vec3 ComputePBRLightShadow(vec3 N, vec3 L, vec3 V, vec3 surf, vec3 lightTint, float radius, float exponent, vec3 specularTint,
                           vec3 f0, float roughness, float metallic, float shadowFactor) {
  float dist = length(L);
  L /= dist;
  return ComputePBRLightShadow(N, L, V, surf, lightTint, radius, exponent, specularTint, f0, roughness, metallic, shadowFactor, dist, GetShadowLightNormalFactor(N, L));
}
// a sun: no place, no falloff
vec3 ComputePBRLightShadowInfinite(vec3 N, vec3 L, vec3 V, vec3 surf, vec3 lightTint, vec3 specularTint, vec3 f0,
                                   float roughness, float metallic, float shadowFactor, float nl) {
  return wl_pbrShade(N, L, V, surf, lightTint, lightTint, specularTint, f0, roughness, metallic, shadowFactor, nl, true);
}
vec3 ComputePBRLightShadowInfinite(vec3 N, vec3 L, vec3 V, vec3 surf, vec3 lightTint, vec3 specularTint, vec3 f0,
                                   float roughness, float metallic, float shadowFactor) {
  return ComputePBRLightShadowInfinite(N, L, V, surf, lightTint, specularTint, f0, roughness, metallic, shadowFactor, GetShadowLightNormalFactor(N, L));
}

// light on top of the ambient colour (see common_pbr.h); the three-part form keeps at least the
// base ambient
vec3 CombineLighting(vec3 litSum, vec3 amb) {
#if HDR
  float len = length(litSum);
  return clamp(amb + litSum, 0.0, 1.0) + litSum * (clamp(len - 2.0, 0.0, 1.0) * 0.5 / max(0.01, len));
#else
  return amb + litSum;
#endif
}
vec3 CombineLighting(vec3 litSum, vec3 baseAmbient, vec3 amb) {
#if HDR
  float len = length(litSum);
  return max(baseAmbient, clamp(amb + litSum, 0.0, 1.0)) + litSum * (clamp(len - 2.0, 0.0, 1.0) * 0.5 / max(0.01, len));
#else
  return max(baseAmbient, amb + litSum);
#endif
}
`;

// ---- particles ---------------------------------------------------------------------------------
// Each particle is a square of 4 corners (no geometry shaders in WebGL: GS_ENABLED is always 0),
// turned by its own rotation and then by the screen's orientation, sized by its size, and stretched
// along its velocity for trails. Inputs as the player sends them (particles.js).
BASE_FILES['shaders/common_particles.h'] = `
uniform mat4 g_ModelViewProjectionMatrix;
uniform mat4 g_ModelMatrixInverse;
uniform vec3 g_OrientationUp;
uniform vec3 g_OrientationRight;
uniform vec3 g_OrientationForward;
uniform vec3 g_ViewUp;
uniform vec3 g_ViewRight;
uniform vec3 g_EyePosition;
#if DEPTHOFFSET
uniform mat4 g_ViewProjectionMatrix;
uniform vec3 g_ViewForward;
uniform float g_DepthOffset; // {"material":"ui_editor_properties_depth_offset_distance","default":1.0,"range":[-2,2]}
#endif
// RenderVar0: trail length scale, longest, shortest; RenderVar1: frame width and height (0..1),
// frame count, frame height / width
uniform vec4 g_RenderVar0;
uniform vec4 g_RenderVar1;
uniform vec4 g_Texture0Resolution;
#if REFRACT
uniform float g_RefractAmount; // {"material":"ui_editor_properties_refract_amount","default":0.05,"range":[-1,1]}
#endif

// v turned by the particle's angles (c, s: their cosines and sines): first round z, then x, then y,
// then put into the screen's orientation
vec3 wl_particleTurn(vec3 v, vec3 c, vec3 s) {
  v = vec3(c.z * v.x + s.z * v.y, -s.z * v.x + c.z * v.y, v.z);
  v = vec3(v.x, c.x * v.y + s.x * v.z, -s.x * v.y + c.x * v.z);
  v = vec3(c.y * v.x - s.y * v.z, v.y, s.y * v.x + c.y * v.z);
  return g_OrientationRight * v.x + g_OrientationUp * v.y + g_OrientationForward * v.z;
}
void ComputeParticleTangents(in vec3 rotation, out vec3 sideDir, out vec3 upDir) {
  vec3 c = cos(rotation), s = sin(rotation);
  sideDir = wl_particleTurn(vec3(1.0, 0.0, 0.0), c, s);
  upDir = wl_particleTurn(vec3(0.0, 1.0, 0.0), c, s);
}
// a trail: across is square to the eye and the velocity, along is the velocity, its length scaled
// and kept between the shortest and longest
void ComputeParticleTrailTangents(vec3 localPosition, vec3 localVelocity, out vec3 sideDir, out vec3 upDir) {
  vec3 eye = mul(vec4(g_EyePosition, 1.0), g_ModelMatrixInverse).xyz;
  sideDir = normalize(cross(localPosition - eye, localVelocity));
  float speed = length(localVelocity);
  upDir = localVelocity / speed * max(g_RenderVar0.z, min(speed * g_RenderVar0.x, g_RenderVar0.y));
}
// the corner at uvs (0..1) of a particle at positionAndSize.xyz, size w; height is size times ratio
vec3 ComputeParticlePosition(vec2 quadUv, float textureRatio, vec4 positionAndSize, vec3 sideDir, vec3 upDir) {
  return positionAndSize.xyz + positionAndSize.w * (sideDir * (quadUv.x - 0.5) - upDir * ((quadUv.y - 0.5) * textureRatio));
}
// DEPTHOFFSET moves the depth only, as if the particle were nearer the eye by g_DepthOffset
vec4 ComputeParticleProjectedPosition(vec3 pos2) {
  vec4 p = mul(vec4(pos2, 1.0), g_ModelViewProjectionMatrix);
#if DEPTHOFFSET
  vec4 moved = p - mul(vec4(g_ViewForward * g_DepthOffset, 0.0), g_ViewProjectionMatrix);
  p.z = moved.z / max(moved.w, 0.0001) * p.w;
#endif
  return p;
}
// the sprite sheet frame for a life (0..1): uvs.xy this frame's corner, uvs.zw the next one's,
// frameBlend how far between them. Frames run left to right, then down. With SPRITESHEETBLENDNPOT
// the picture fills only part of the texture's width (Resolution z of x).
void ComputeSpriteFrame(float lifetime, out vec4 quadUv, out vec2 uvFrameSize, out float frameBlend) {
  float frames = g_RenderVar1.z, fw = g_RenderVar1.x, fh = g_RenderVar1.y;
  float now = floor(lifetime * frames), next = min(frames - 1.0, now + 1.0);
#if SPRITESHEETBLENDNPOT
  float used = g_Texture0Resolution.z / g_Texture0Resolution.x, step = fw / used;
#else
  float used = 1.0, step = fw;
#endif
  quadUv = vec4(fract(now * step) * used, floor(now * step) * fh, fract(next * step) * used, floor(next * step) * fh);
  frameBlend = fract(lifetime * frames);
  uvFrameSize = vec2(fw, fh);
}
// where on the screen behind the particle to read (y down), and its right and up seen on the screen
void ComputeScreenRefractionCoord(in vec4 projectedPosition, out vec4 v_ScreenCoord) {
  v_ScreenCoord = projectedPosition * vec4(1.0, -1.0, 1.0, 1.0);
}
void ComputeScreenRefractionTangents(in vec4 projectedPosition, in vec3 sideDir, in vec3 upDir, out vec4 v_ScreenCoord, out vec4 v_ScreenTangents) {
  ComputeScreenRefractionCoord(projectedPosition, v_ScreenCoord);
  sideDir = normalize(sideDir);
  upDir = normalize(upDir);
  v_ScreenTangents = vec4(dot(sideDir, g_ViewRight), dot(upDir, g_ViewRight), dot(sideDir, g_ViewUp), dot(upDir, g_ViewUp));
#if REFRACT
  v_ScreenTangents *= g_RefractAmount;
#endif
}
`;

BASE_FILES['shaders/genericparticle.vert'] = `
#include "common_particles.h"

attribute vec3 a_Position;
attribute vec4 a_TexCoordVec4;   // corner uv, rotation z, size
attribute vec4 a_Color;
attribute vec2 a_TexCoordC2;     // rotation x, y
#if THICKFORMAT
attribute vec4 a_TexCoordVec4C1; // velocity, life (0..1)
#endif
varying vec4 v_Color;
#if SPRITESHEET
varying vec4 v_TexCoord;
varying float v_TexCoordBlend;
#else
varying vec2 v_TexCoord;
#endif
#if REFRACT || SOFTBLENDING
varying vec4 v_ScreenCoord;
#endif
#if REFRACT && NORMALMAP
varying vec4 v_ScreenTangents;
#endif
#if FOG_DIST || FOG_HEIGHT || LIGHTING
uniform mat4 g_ModelMatrix;
varying vec4 v_ViewDir;
#endif
#if LIGHTING
varying vec3 v_WorldPos;
varying vec3 v_WorldRight;
#endif

void main() {
#if SPRITESHEET
  float ratio = g_RenderVar1.w;
#else
  float ratio = g_Texture0Resolution.y / g_Texture0Resolution.x;
#endif
  vec3 sideDir, upDir;
#if TRAILRENDERER
  ComputeParticleTrailTangents(a_Position, a_TexCoordVec4C1.xyz, sideDir, upDir);
#else
  ComputeParticleTangents(vec3(a_TexCoordC2, a_TexCoordVec4.z), sideDir, upDir);
#endif
  vec3 pos2 = ComputeParticlePosition(a_TexCoordVec4.xy, ratio, vec4(a_Position, a_TexCoordVec4.w), sideDir, upDir);
  gl_Position = ComputeParticleProjectedPosition(pos2);

  v_TexCoord.xy = a_TexCoordVec4.xy;
#if SPRITESHEET
  vec2 frameSize;
  ComputeSpriteFrame(fract(a_TexCoordVec4C1.w), v_TexCoord, frameSize, v_TexCoordBlend);
  // the far corners reach across one frame
  v_TexCoord += (frameSize * step(0.001, a_TexCoordVec4.xy)).xyxy;
#endif
#if FOG_DIST || FOG_HEIGHT || LIGHTING
  vec3 world = mul(vec4(pos2, 1.0), g_ModelMatrix).xyz;
  v_ViewDir = vec4(g_EyePosition - world, world.y);
#endif
#if LIGHTING
  v_WorldPos = world;
  v_WorldRight = mul(sideDir, mat3(g_ModelMatrix));
#endif
  v_Color = a_Color;
#if REFRACT && NORMALMAP
  ComputeScreenRefractionTangents(gl_Position, sideDir, upDir, v_ScreenCoord, v_ScreenTangents);
#elif REFRACT || SOFTBLENDING
  ComputeScreenRefractionCoord(gl_Position, v_ScreenCoord);
#endif
}
`;

// The pixel half of particles and of rope trails (rope: no sprite sheets, the overbright taken
// before the light, the normal built from the normalised right).
const baseParticleFrag = rope => `
// [COMBO] {"combo":"LIGHTING","default":0}
// [COMBO] {"combo":"AMBIENTLIGHTING","default":1}
// [COMBO] {"combo":"DOUBLESIDEDLIGHTING","default":0}
// [COMBO] {"combo":"FOG","default":1}
// [COMBO] {"combo":"REFRACT","default":0}
// [COMBO] {"combo":"CUTOUT","default":0}
// [COMBO] {"combo":"SOFTBLENDING","default":0}
// [COMBO] {"combo":"DEPTHOFFSET","default":0}

#include "common_fragment.h"
#include "common_fog.h"
#if SOFTBLENDING
#define SOFTBLEND_DEPTH_SAMPLER g_Texture2
uniform sampler2D g_Texture2; // {"default":"_rt_FullDepthBuffer","hidden":true}
#include "common_softblending.h"
#endif

uniform sampler2D g_Texture0; // {"default":"util/white"}
uniform float g_Overbright; // {"material":"ui_editor_properties_overbright","default":1.0,"range":[0,5]}
uniform float g_CutoutStart; // {"material":"ui_editor_properties_cutout_start","default":0.1,"range":[0,1]}
uniform float g_CutoutEnd; // {"material":"ui_editor_properties_cutout_end","default":0.2,"range":[0,1]}
uniform float g_CutoutOpacity; // {"material":"ui_editor_properties_cutout_opacity","default":1,"range":[0,1]}
#if REFRACT || LIGHTING
uniform sampler2D g_Texture1; // {"combo":"NORMALMAP","format":"normalmap"}
#endif
#if REFRACT
uniform sampler2D g_Texture3; // {"default":"_rt_FullFrameBuffer","hidden":true}
#endif

varying vec4 v_Color;
${rope ? 'varying vec2 v_TexCoord;' : `#if SPRITESHEET
varying vec4 v_TexCoord;
varying float v_TexCoordBlend;
#else
varying vec2 v_TexCoord;
#endif`}
#if REFRACT || SOFTBLENDING
varying vec4 v_ScreenCoord;
#endif
#if REFRACT && NORMALMAP
varying vec4 v_ScreenTangents;
#endif
#if FOG_DIST || FOG_HEIGHT || LIGHTING
varying vec4 v_ViewDir;
#endif
#if LIGHTING
varying vec3 v_WorldPos;
varying vec3 v_WorldRight;
#if AMBIENTLIGHTING
uniform vec3 g_LightAmbientColor;
#endif
uniform vec3 g_LightSkylightColor;
${rope ? '' : 'uniform vec3 g_ViewRight;\nuniform vec3 g_ViewUp;\n'}${rope ? '' : `#ifndef NORMALMAP
#undef DOUBLESIDEDLIGHTING
#define DOUBLESIDEDLIGHTING 1
#endif
`}#include "common_pbr_2.h"
#require LightingV1
#endif

void main() {
  vec4 tint = ConvertTexture0Format(texSample2D(g_Texture0, v_TexCoord.xy));
${rope ? '' : `#if SPRITESHEET && SPRITESHEETBLEND
  // the next frame faded in over this one
  tint = mix(tint, ConvertTexture0Format(texSample2D(g_Texture0, v_TexCoord.zw)), v_TexCoordBlend);
#endif`}
  tint *= v_Color;${rope ? '\n  tint.rgb *= g_Overbright; // before the light, on ropes' : ''}
#if (REFRACT || LIGHTING) && NORMALMAP
  vec4 nrm = DecompressNormalWithMask(texSample2D(g_Texture1, v_TexCoord.xy));
#endif
#if LIGHTING
  // the particle faces the eye; a normal map tilts it round its right and up
  vec3 toEye = normalize(v_ViewDir.xyz);
#if NORMALMAP
${rope ? `  vec3 sideDir = normalize(v_WorldRight);
  vec3 n = toEye * nrm.z + sideDir * nrm.x + cross(sideDir, toEye) * nrm.y;` : `  vec3 n = toEye * nrm.z + v_WorldRight * nrm.x + cross(v_WorldRight, toEye) * nrm.y;`}
#else
  vec3 n = toEye;
#endif
  vec3 litSum = PerformLighting_V1(v_WorldPos, tint.rgb, n, toEye, vec3(1.0), vec3(0.04), 0.0, 0.0);
#if AMBIENTLIGHTING
  tint.rgb = CombineLighting(litSum, g_LightAmbientColor * tint.rgb);
#else
  tint.rgb = CombineLighting(litSum, vec3(0.0));
#endif
#endif
#if REFRACT
  // the screen behind, read a little off along the normal map, scaled by its mask and the alpha
  vec2 offset = vec2(0.0);
#if NORMALMAP
  offset = (v_ScreenTangents.xy * nrm.x + v_ScreenTangents.zw * nrm.y) * nrm.a * v_Color.a;
#endif
  tint.rgb *= texSample2D(g_Texture3, v_ScreenCoord.xy / v_ScreenCoord.w * 0.5 + 0.5 + offset).rgb;
#endif
${rope ? '' : '  tint.rgb *= g_Overbright;\n'}#if CUTOUT
  tint.a = smoothstep(g_CutoutStart, g_CutoutEnd, tint.a) * g_CutoutOpacity;
#endif
#if FOG_HEIGHT || FOG_DIST
  vec2 fog = CalculateFogPixelState(length(v_ViewDir.xyz), v_ViewDir.w);
  tint.rgb = ApplyFog(tint.rgb, fog);
  tint.a = ApplyFogAlpha(tint.a, fog);
#endif
#if SOFTBLENDING
  tint.a *= ComputeSoftBlend(v_ScreenCoord);
#endif
  gl_FragColor = tint;
#if NATIVEBLENDPREP == 2
  // alpha to coverage: a sharp edge at half alpha, a pixel wide
  gl_FragColor.a = (gl_FragColor.a - 0.5) / max(fwidth(gl_FragColor.a), 0.0001) + 0.5;
  if (gl_FragColor.a < 0.5) discard;
#endif
  PrepareNativeBlending(gl_FragColor);
}
`;
BASE_FILES['shaders/genericparticle.frag'] = baseParticleFrag(false);
BASE_FILES['shaders/genericropeparticle.frag'] = baseParticleFrag(true);

// ---- pictures ----------------------------------------------------------------------------------
// The plain picture shader: the texture times brightness and alpha (VERSION: times a colour), and
// optionally a puppet's bones (SKINNING), a sprite sheet frame, PBR light from up to four lights, a
// screen reflection bent by a normal map, and a blend mode against what is drawn behind (BLENDMODE).
BASE_FILES['shaders/genericimage2.vert'] = `
// [COMBO] {"combo":"LIGHTING","default":0}
// [COMBO] {"combo":"REFLECTION","default":0}

#include "common_vertex.h"

uniform mat4 g_ModelViewProjectionMatrix;
uniform vec4 g_Texture0Rotation;    // sprite sheet: the frame's u and v axes
uniform vec2 g_Texture0Translation; // and its corner
#if SKINNING
uniform mat4x3 g_Bones[BONECOUNT];
attribute uvec4 a_BlendIndices;
attribute vec4 a_BlendWeights;
#endif
#ifdef SKINNING_ALPHA
uniform float g_BonesAlpha[BONECOUNT];
varying float v_BoneAlpha;
#endif
attribute vec3 a_Position;
attribute vec2 a_TexCoord;
#if PBRMASKS
uniform vec4 g_Texture2Resolution;
varying vec4 v_TexCoord;            // zw: the mask texture's place
#else
varying vec2 v_TexCoord;
#endif

#if LIGHTING || REFLECTION
uniform vec3 g_EyePosition;
uniform mat4 g_ModelMatrix;
uniform mat3 g_NormalModelMatrix;
uniform mat4 g_AltModelMatrix;
uniform mat3 g_AltNormalModelMatrix;
uniform mat4 g_AltViewProjectionMatrix;
#if PRELIGHTING
#define WL_MODEL g_AltModelMatrix
#define WL_NORMAL g_AltNormalModelMatrix
#define WL_VIEWPROJ g_AltViewProjectionMatrix
#else
#define WL_MODEL g_ModelMatrix
#define WL_NORMAL g_NormalModelMatrix
#define WL_VIEWPROJ g_ViewProjectionMatrix
#endif
#endif
#if LIGHTING
uniform mat4 g_ViewProjectionMatrix;
uniform vec3 g_LightsPosition[4];
// lights 0-2 towards the light (xyz); light 3's x, y, z in the three w
varying vec4 v_Light0DirectionL3X;
varying vec4 v_Light1DirectionL3Y;
varying vec4 v_Light2DirectionL3Z;
#endif
#if (LIGHTING || REFLECTION) && NORMALMAP == 0
varying vec3 v_Normal;
#endif
#if REFLECTION && NORMALMAP
varying vec3 v_Tangent;
varying vec3 v_Bitangent;
varying vec3 v_ScreenPos;
#endif
#if BLENDMODE
varying vec3 v_ScreenCoord;
#endif

void main() {
#if SKINNING
  // the bones' moves, mixed by the vertex's weights
  mat4x3 bone = g_Bones[a_BlendIndices.x] * a_BlendWeights.x + g_Bones[a_BlendIndices.y] * a_BlendWeights.y
              + g_Bones[a_BlendIndices.z] * a_BlendWeights.z + g_Bones[a_BlendIndices.w] * a_BlendWeights.w;
  vec3 objPos = mul(vec4(a_Position, 1.0), bone);
#else
  vec3 objPos = a_Position;
#endif
#if SKINNING_ALPHA
  v_BoneAlpha = clamp(g_BonesAlpha[a_BlendIndices.x] * a_BlendWeights.x + g_BonesAlpha[a_BlendIndices.y] * a_BlendWeights.y
                    + g_BonesAlpha[a_BlendIndices.z] * a_BlendWeights.z + g_BonesAlpha[a_BlendIndices.w] * a_BlendWeights.w, 0.0, 1.0);
#endif
#if SPRITESHEET
  v_TexCoord.xy = g_Texture0Translation + a_TexCoord.x * g_Texture0Rotation.xy + a_TexCoord.y * g_Texture0Rotation.zw;
#else
  v_TexCoord.xy = a_TexCoord;
#endif
#if PBRMASKS
  v_TexCoord.zw = a_TexCoord * g_Texture2Resolution.zw / g_Texture2Resolution.xy;
#endif

#if LIGHTING || REFLECTION
  // a flat picture faces +z, its tangent along +x
  vec3 nrm = vec3(0.0, 0.0, 1.0), tan3 = vec3(1.0, 0.0, 0.0);
#if SKINNING
  nrm = mul(nrm, mat3(bone));
  tan3 = mul(tan3, mat3(bone));
#endif
  vec4 placed = mul(vec4(objPos, 1.0), WL_MODEL);
#if NORMALMAP
  mat3 tbn = BuildTangentSpace(WL_NORMAL, nrm, vec4(tan3, 1.0));
#if REFLECTION
  v_Tangent = tbn[0];
  v_Bitangent = tbn[1];
#endif
#endif
#endif

#if LIGHTING
  vec3 l0 = g_LightsPosition[0] - placed.xyz, l1 = g_LightsPosition[1] - placed.xyz;
  vec3 l2 = g_LightsPosition[2] - placed.xyz, l3 = g_LightsPosition[3] - placed.xyz;
  gl_Position = mul(placed, WL_VIEWPROJ);
#if NORMALMAP
  // into the picture's own axes, where the normal map's normals are
  l0 = mul(tbn, l0); l1 = mul(tbn, l1); l2 = mul(tbn, l2); l3 = mul(tbn, l3);
#else
  v_Normal = normalize(mul(nrm, WL_NORMAL));
#endif
  v_Light0DirectionL3X = vec4(l0, l3.x);
  v_Light1DirectionL3Y = vec4(l1, l3.y);
  v_Light2DirectionL3Z = vec4(l2, l3.z);
#elif (LIGHTING || REFLECTION) && PRELIGHTING
  gl_Position = mul(mul(vec4(objPos, 1.0), g_AltModelMatrix), g_AltViewProjectionMatrix);
#else
  gl_Position = mul(vec4(objPos, 1.0), g_ModelViewProjectionMatrix);
#endif

#if REFLECTION && NORMALMAP
  // y down, as on the screen
  v_ScreenPos = gl_Position.xyw * vec3(1.0, -1.0, 1.0);
  v_Tangent.y = -v_Tangent.y;
  v_Bitangent.y = -v_Bitangent.y;
#endif
#if PRELIGHTING
  // drawn into the light's own picture instead (by sheet place with PRELIGHTINGSHEETUV)
#if PRELIGHTINGSHEETUV
  gl_Position = mul(vec4(a_TexCoord, a_Position.z, 1.0), g_ModelViewProjectionMatrix);
#else
  gl_Position = mul(vec4(a_Position, 1.0), g_ModelViewProjectionMatrix);
#endif
#endif
#if BLENDMODE
  v_ScreenCoord = gl_Position.xyw * vec3(1.0, -1.0, 1.0);
#endif
}
`;

BASE_FILES['shaders/genericimage2.frag'] = `
#include "common_pbr.h"
#include "common_blending.h"

uniform sampler2D g_Texture0; // {"nonremovable":true}
#ifndef VERSION
uniform float g_Brightness; // {"material":"Brightness","default":1,"range":[0,2]}
uniform float g_UserAlpha; // {"material":"Alpha","default":1,"range":[0,1]}
#else
uniform vec4 g_Color4;
#endif
#if PBRMASKS
varying vec4 v_TexCoord;
#else
varying vec2 v_TexCoord;
#endif
#if LIGHTING || REFLECTION
uniform sampler2D g_Texture1; // {"combo":"NORMALMAP","format":"rg88","formatcombo":true,"mode":"normal"}
// the mask parts: metallic in red, roughness in green, reflection in blue, glow in alpha
uniform sampler2D g_Texture2; // {"combo":"PBRMASKS","mode":"opacitymask","paintdefaultcolor":"0 0 0 1","components":[{"combo":"METALLIC_MAP"},{"combo":"ROUGHNESS_MAP"},{"combo":"REFLECTION_MAP"},{"combo":"EMISSIVE_MAP"}]}
uniform float g_Roughness; // {"material":"roughness","default":0.5,"range":[0,1]}
uniform float g_Metallic; // {"material":"metallic","default":0.5,"range":[0,1]}
uniform vec3 g_EmissiveColor; // {"material":"emissivecolor","type":"color","default":"1 1 1"}
uniform float g_EmissiveBrightness; // {"material":"emissivebrightness","default":1.0,"range":[0,10]}
#endif
#if LIGHTING
uniform vec4 g_LightsColorPremultiplied[3]; // lights 0-2 in rgb, light 3's r, g, b in the three w
uniform vec3 g_LightAmbientColor;
varying vec4 v_Light0DirectionL3X;
varying vec4 v_Light1DirectionL3Y;
varying vec4 v_Light2DirectionL3Z;
#endif
#if (LIGHTING || REFLECTION) && NORMALMAP == 0
varying vec3 v_Normal;
#endif
#if REFLECTION && NORMALMAP
uniform vec3 g_Screen;
uniform sampler2D g_Texture3; // {"hidden":true,"default":"_rt_MipMappedFrameBuffer"}
uniform float g_Reflectivity; // {"material":"reflectivity","default":1,"range":[0,1]}
uniform float g_Texture3MipMapInfo;
varying vec3 v_Tangent;
varying vec3 v_Bitangent;
varying vec3 v_ScreenPos;
#endif
#if BLENDMODE
uniform sampler2D g_Texture4; // {"hidden":true,"default":"_rt_FullFrameBuffer"}
varying vec3 v_ScreenCoord;
#endif
#ifdef SKINNING_ALPHA
varying float v_BoneAlpha;
#endif

void main() {
  vec4 tint = texSample2D(g_Texture0, v_TexCoord.xy);
#ifndef VERSION
  tint.rgb *= g_Brightness;
  tint.a *= g_UserAlpha;
#else
  tint *= g_Color4;
#endif

#if LIGHTING || REFLECTION
  float metallic = g_Metallic, roughness = g_Roughness;
#if PBRMASKS
  vec4 masks = texSample2D(g_Texture2, v_TexCoord.zw);
#endif
#if METALLIC_MAP
  metallic = masks.x;
#endif
#if ROUGHNESS_MAP
  roughness = masks.y;
#endif
#if NORMALMAP
  vec2 nxy = texSample2D(g_Texture1, v_TexCoord.xy).xy * 2.0 - 1.0;
  vec3 nrm = normalize(vec3(nxy, sqrt(clamp(1.0 - dot(nxy, nxy), 0.0, 1.0))));
#else
  vec3 nrm = normalize(v_Normal);
#endif
#endif

#if LIGHTING
  // seen straight on (a perspective view vector looks wrong on flat pictures)
  vec3 view = vec3(0.0, 0.0, 1.0), f0 = mix(vec3(0.04), tint.rgb, metallic);
  vec3 l3 = vec3(v_Light0DirectionL3X.w, v_Light1DirectionL3Y.w, v_Light2DirectionL3Z.w);
  vec3 c3 = vec3(g_LightsColorPremultiplied[0].w, g_LightsColorPremultiplied[1].w, g_LightsColorPremultiplied[2].w);
  vec3 litSum = ComputePBRLight(nrm, v_Light0DirectionL3X.xyz, view, tint.rgb, g_LightsColorPremultiplied[0].rgb, f0, roughness, metallic)
             + ComputePBRLight(nrm, v_Light1DirectionL3Y.xyz, view, tint.rgb, g_LightsColorPremultiplied[1].rgb, f0, roughness, metallic)
             + ComputePBRLight(nrm, v_Light2DirectionL3Z.xyz, view, tint.rgb, g_LightsColorPremultiplied[2].rgb, f0, roughness, metallic)
             + ComputePBRLight(nrm, l3, view, tint.rgb, c3, f0, roughness, metallic);
#if EMISSIVE_MAP
  litSum = max(litSum, g_EmissiveColor * tint.rgb * (masks.a * g_EmissiveBrightness));
#endif
  tint.rgb = CombineLighting(litSum, max(vec3(0.001), g_LightAmbientColor) * tint.rgb);
#endif

#if REFLECTION && NORMALMAP
  // the screen behind, read off along the normal: strongest where the picture faces the eye,
  // blurrier with roughness (smaller copies of the screen)
  float shine = g_Reflectivity;
#if REFLECTION_MAP
  shine *= masks.z;
#endif
  float facing = max(0.001, nrm.z);
  vec2 bend = normalize(nrm.xy) * vec2(0.15, 0.15 * g_Screen.z);
  vec2 scrUv = v_ScreenPos.xy / v_ScreenPos.z * 0.5 + 0.5 + (normalize(v_Tangent.xy) * bend.x + normalize(v_Bitangent.xy) * bend.y) * facing;
  vec3 reflection = texSample2DLod(g_Texture3, scrUv, roughness * g_Texture3MipMapInfo).rgb * (1.0 - facing) * shine;
  tint.rgb += clamp(pow(max(vec3(0.001), reflection), vec3(2.0 - metallic)), 0.0, 1.0);
#endif
#if HDR && EMISSIVE_MAP
  tint.rgb += g_EmissiveColor * tint.rgb * max(0.0, masks.a * (g_EmissiveBrightness - 1.0));
#endif
#ifdef SKINNING_ALPHA
  tint.a *= v_BoneAlpha;
#endif
  gl_FragColor = tint;
#if BLENDMODE
  // blended by hand with what is already on the screen; the screen keeps its alpha
  vec4 behind2 = texSample2D(g_Texture4, v_ScreenCoord.xy / v_ScreenCoord.z * 0.5 + 0.5);
  gl_FragColor = vec4(ApplyBlending(BLENDMODE, behind2.rgb, tint.rgb, tint.a), behind2.a);
#endif
}
`;

// ---- layers the editor makes: compose, solid colour, full screen -------------------------------
// A "compose" layer takes a copy of what is drawn behind it (the layer's own picture is the screen),
// so its effects work on the scene below; a solid layer is one colour; a full screen layer covers
// the screen with what is behind it.
BASE_FILES['shaders/composelayer.vert'] = `
uniform mat4 g_ModelViewProjectionMatrix;
attribute vec3 a_Position;
attribute vec2 a_TexCoord;
varying vec2 v_TexCoord;
varying vec3 v_ScreenCoord; // where on the screen this corner of the layer is (x, y down, w)

void main() {
  vec4 onScreen = mul(vec4(a_Position, 1.0), g_ModelViewProjectionMatrix);
  v_ScreenCoord = vec3(onScreen.x, -onScreen.y, onScreen.w);
  // the layer's picture is drawn into its own texture, filled corner to corner (v down)
  gl_Position = vec4(a_TexCoord.x * 2.0 - 1.0, 1.0 - a_TexCoord.y * 2.0, 0.0, 1.0);
  v_TexCoord = a_TexCoord;
}
`;
BASE_FILES['shaders/composelayer.frag'] = `
uniform sampler2D g_Texture0; // {"hidden":true}
varying vec2 v_TexCoord;
varying vec3 v_ScreenCoord;

void main() {
  gl_FragColor = texSample2D(g_Texture0, v_ScreenCoord.xy / v_ScreenCoord.z * 0.5 + 0.5);
#if CLEARALPHA == 1
  gl_FragColor.a = 0.0;
#endif
}
`;
BASE_FILES['shaders/flat.vert'] = `
uniform mat4 g_ModelViewProjectionMatrix;
attribute vec3 a_Position;
#ifdef VERTEXCOLOR
attribute vec4 a_Color;
varying vec4 v_Color;
#endif

void main() {
  gl_Position = mul(vec4(a_Position, 1.0), g_ModelViewProjectionMatrix);
#ifdef VERTEXCOLOR
  v_Color = a_Color;
#endif
}
`;
BASE_FILES['shaders/flat.frag'] = `
uniform float g_Alpha;
uniform vec3 g_Color;
#ifdef VERTEXCOLOR
varying vec4 v_Color;
#endif

void main() {
  gl_FragColor = vec4(g_Color, g_Alpha);
#ifdef VERTEXCOLOR
  gl_FragColor *= v_Color;
#endif
}
`;
BASE_FILES['shaders/passthrough.vert'] = `
uniform mat4 g_ModelViewProjectionMatrix;
#if SPRITESHEET
uniform vec4 g_Texture0Rotation;
uniform vec2 g_Texture0Translation;
#endif
attribute vec3 a_Position;
attribute vec2 a_TexCoord;
varying vec2 v_TexCoord;

void main() {
#ifdef TRANSFORM
  gl_Position = mul(vec4(a_Position, 1.0), g_ModelViewProjectionMatrix);
#else
  gl_Position = vec4(a_Position, 1.0); // already in screen space
#endif
#if SPRITESHEET
  v_TexCoord = g_Texture0Translation + a_TexCoord.x * g_Texture0Rotation.xy + a_TexCoord.y * g_Texture0Rotation.zw;
#else
  v_TexCoord = a_TexCoord;
#endif
}
`;
BASE_FILES['shaders/passthrough.frag'] = `
uniform sampler2D g_Texture0;
#if UNPREMULTIPLY
uniform vec4 g_Color4;
#endif
varying vec2 v_TexCoord;

void main() {
  gl_FragColor = texSample2D(g_Texture0, v_TexCoord);
#if UNPREMULTIPLY
  gl_FragColor.rgb /= max(gl_FragColor.a, 0.000001);
  gl_FragColor.a *= g_Color4.a;
#endif
}
`;

// Puts what is behind the layer under its picture, so an effect after it (refraction) bends both as one opaque picture.
BASE_FILES['shaders/effectcomposebackground.vert'] = `
uniform mat4 g_ModelViewProjectionMatrix;
uniform mat4 g_EffectModelViewProjectionMatrix;
attribute vec3 a_Position;
attribute vec2 a_TexCoord;
varying vec2 v_TexCoord;
varying vec3 v_Behind;

void main() {
  vec4 at = vec4(a_Position, 1.0);
  gl_Position = mul(at, g_ModelViewProjectionMatrix);
  v_TexCoord = a_TexCoord;
  v_Behind = mul(at, g_EffectModelViewProjectionMatrix).xyw * vec3(1.0, -1.0, 1.0);
}
`;
BASE_FILES['shaders/effectcomposebackground.frag'] = `
uniform sampler2D g_Texture0; // {"hidden":true}
uniform sampler2D g_Texture1; // {"hidden":true,"default":"_rt_FullFrameBuffer"}
varying vec2 v_TexCoord;
varying vec3 v_Behind;

void main() {
  vec4 own = texSample2D(g_Texture0, v_TexCoord);
  vec3 behind = texSample2D(g_Texture1, v_Behind.xy / v_Behind.z * 0.5 + 0.5).rgb;
  gl_FragColor = vec4(mix(behind, own.rgb, own.a), 1.0);
}
`;

// A flag of cloth in the wind: two copies of a normal map that drift by, stretched along the cloth's folds, bend the
// picture and shade it; the third picture is the weave. With TINT the picture says where each of three colours goes.
BASE_FILES['shaders/flag.vert'] = `
uniform mat4 g_ModelViewProjectionMatrix;
uniform float g_Time;
uniform float g_WaveSpeed; // {"material":"Speed","default":0.4}
attribute vec3 a_Position;
attribute vec2 a_TexCoord;
varying vec2 v_TexCoord;
varying vec4 v_Folds;

void main() {
  float drift = g_Time * g_WaveSpeed;
  gl_Position = mul(vec4(a_Position, 1.0), g_ModelViewProjectionMatrix);
  v_TexCoord = a_TexCoord;
  v_Folds = vec4(a_TexCoord * vec2(0.7, 0.21), a_TexCoord * vec2(0.3, 0.21)) - vec4(drift, 0.0, drift * 0.5, 0.0);
}
`;
BASE_FILES['shaders/flag.frag'] = `
#include "common_fragment.h"
uniform sampler2D g_Texture0;
uniform sampler2D g_Texture1;
uniform sampler2D g_Texture2;
uniform float g_WaveStrength; // {"material":"Strength","default":0.5}
#if TINT
uniform vec3 g_Color1; // {"material":"color1","default":"0 0 0"}
uniform vec3 g_Color2; // {"material":"color2","default":"0 0 0"}
uniform vec3 g_Color3; // {"material":"color3","default":"1 1 1"}
#endif
varying vec2 v_TexCoord;
varying vec4 v_Folds;

void main() {
  float x = v_TexCoord.x, y = v_TexCoord.y, low = y - 0.1;
  float slant = 2.0 * low * low * low * x * x - 3.0 * (0.5 - x) * (1.0 - y);
  vec3 fold = DecompressNormal(texSample2D(g_Texture1, v_Folds.xy + vec2(slant, 0.0)));
  fold *= DecompressNormal(texSample2D(g_Texture1, v_Folds.zw - vec2(2.0 * (1.0 - x) * (1.0 - y), 0.0)));
  fold = normalize(mix(vec3(0.0, 0.0, 1.0), fold, g_WaveStrength));

  vec2 at = v_TexCoord + fold.xy * 0.02;
  vec3 color = texSample2D(g_Texture0, at).rgb;
  float weave = texSample2D(g_Texture2, at * 4.0).r;
#if TINT
  color = mix(mix(g_Color1, g_Color2, color.r), g_Color3, color.g) * color.b * weave + weave * 0.1;
#endif
  float light = 0.7 + (fold.x + fold.y) * 0.3535;
  light += 0.5 * pow(max(light, 0.0), 5.0);
  gl_FragColor = vec4(color * light * (1.0 + saturate(weave * 2.0 - 1.0)), 1.0);
}
`;

// Materials and models the editor's layers name (pass settings as in any material file).
{
  const pass = (shader, extra) => JSON.stringify({ passes: [{ shader, cullmode: 'nocull', depthtest: 'disabled', depthwrite: 'disabled', blending: 'translucent', ...extra }] });
  const screen = { textures: ['_rt_FullFrameBuffer'] }, white = { combos: { version: 2 }, textures: ['util/white'] };
  Object.assign(BASE_FILES, {
    'materials/util/composelayer.json': pass('composelayer', screen),
    'materials/util/composelayer_depthtest.json': pass('composelayer', { ...screen, depthtest: 'enabled' }),
    'materials/util/composelayer_clearalpha.json': pass('composelayer', { ...screen, blending: 'normal', combos: { CLEARALPHA: 1 } }),
    'materials/util/effectcomposebackground.json': pass('effectcomposebackground', { blending: 'normal', textures: [null, '_rt_FullFrameBuffer'] }),
    'materials/util/effectpassthrough.json': pass('genericimage3', { blending: 'normal' }),
    'materials/util/effectpassthrough_4.json': pass('genericimage4', { blending: 'normal' }),
    'materials/util/passthrough.json': pass('passthrough', { ...screen, blending: 'normal' }),
    'materials/util/fullscreenlayer.json': pass('passthrough', screen),
    'materials/util/solidlayer.json': pass('flat'),
    'materials/util/solidlayer_depthtest.json': pass('flat', { depthtest: 'enabled' }),
    'materials/util/solidlayer_instance.json': pass('genericimage2', white),
    'materials/util/solidlayer_instance_3.json': pass('genericimage3', white),
    'materials/util/solidlayer_instance_4.json': pass('genericimage4', white),
    'materials/util/solidlayer_instance_depthtest.json': pass('genericimage2', { ...white, depthtest: 'enabled' }),
    'materials/util/solidlayer_instance_depthtest_3.json': pass('genericimage3', { ...white, depthtest: 'enabled' }),
    'materials/util/solidlayer_instance_depthtest_4.json': pass('genericimage4', { ...white, depthtest: 'enabled' }),
    'models/util/composelayer.json': JSON.stringify({ material: 'materials/util/composelayer.json', passthrough: true }),
    'models/util/composelayer_depthtest.json': JSON.stringify({ material: 'materials/util/composelayer_depthtest.json', passthrough: true }),
    'models/util/projectlayer.json': JSON.stringify({ material: 'materials/util/composelayer.json', passthrough: true, autosize: true, projectlayer: true }),
    'models/util/fullscreenlayer.json': JSON.stringify({ material: 'materials/util/fullscreenlayer.json', fullscreen: true, passthrough: true }),
    'models/util/solidlayer.json': JSON.stringify({ material: 'materials/util/solidlayer.json', solidlayer: true }),
    'models/util/solidlayer_depthtest.json': JSON.stringify({ material: 'materials/util/solidlayer_depthtest.json', solidlayer: true }),
  });
}

// ---- glow (bloom) ------------------------------------------------------------------------------
// Four passes over the frame: a quarter-size copy keeping only what is brighter than the threshold
// (with its colour strengthened), a blur across and a blur down at an eighth (13 taps, a bell curve
// of spread 7/3 taps, each tap 8 texels apart), then the glow added to the frame. Wallpaper Engine's
// pass names swap the directions: "blur_v" blurs across, "blur_h" down.
{
  const spread = 7 / 3, raw = [];
  for (let k = -6; k <= 6; k++) raw.push(Math.exp(-k * k / (2 * spread * spread)));
  const sum = raw.reduce((a, b) => a + b), taps = raw.map((w, i) => `${i - 6}.0, ${(w / sum).toFixed(6)}`);
  const quad = `
attribute vec3 a_Position;
attribute vec2 a_TexCoord;
uniform vec2 g_TexelSize;
varying vec2 v_TexCoord;
void main() {
  gl_Position = vec4(a_Position, 1.0);
  v_TexCoord = a_TexCoord;
}
`;
  const blur = axis => `
uniform sampler2D g_Texture0;
uniform vec2 g_TexelSize;
varying vec2 v_TexCoord;
const vec2 WL_TAPS[13] = vec2[13](${taps.map(t => `vec2(${t})`).join(', ')});
void main() {
  vec2 step = vec2(${axis}) * g_TexelSize * 8.0;
  vec3 sum = vec3(0.0);
  for (int i = 0; i < 13; i++) sum += texSample2D(g_Texture0, v_TexCoord + step * WL_TAPS[i].x).rgb * WL_TAPS[i].y;
  gl_FragColor = vec4(sum, 1.0);
}
`;
  const pass = (shader, textures) => JSON.stringify({ passes: [{ shader, cullmode: 'nocull', depthtest: 'disabled', depthwrite: 'disabled', textures }] });
  Object.assign(BASE_FILES, {
    'shaders/downsample_quarter_bloom.vert': quad,
    'shaders/downsample_quarter_bloom.frag': `
uniform sampler2D g_Texture0;
uniform vec2 g_TexelSize;
uniform float g_BloomStrength; // {"material":"bloomstrength","default":2,"range":[0,4]}
uniform float g_BloomThreshold; // {"material":"bloomthreshold","default":0.65,"range":[0,0.999]}
uniform vec3 g_BloomTint; // {"material":"bloomtint","default":"1 1 1"}
varying vec2 v_TexCoord;
void main() {
  // four reads a texel off on the diagonals
  vec2 t = g_TexelSize;
  vec3 c = (texSample2D(g_Texture0, v_TexCoord - t).rgb + texSample2D(g_Texture0, v_TexCoord + t).rgb
          + texSample2D(g_Texture0, v_TexCoord + vec2(-t.x, t.y)).rgb + texSample2D(g_Texture0, v_TexCoord + vec2(t.x, -t.y)).rgb) * 0.25;
  // only what passes the threshold, by its brightest channel
  c *= clamp(max(c.r, max(c.g, c.b)) - g_BloomThreshold, 0.0, 1.0);
  // twice as far from its grey
  c = c * 2.0 - dot(vec3(0.2989, 0.5870, 0.1140), c);
  gl_FragColor = vec4(max(vec3(0.0), c * g_BloomStrength * g_BloomTint), 1.0);
}
`,
    'shaders/downsample_eighth_blur_v.vert': quad,
    'shaders/downsample_eighth_blur_v.frag': blur('1.0, 0.0'),
    'shaders/blur_h_bloom.vert': quad,
    'shaders/blur_h_bloom.frag': blur('0.0, 1.0'),
    'shaders/combine.vert': quad,
    'shaders/combine.frag': `
uniform sampler2D g_Texture0;
uniform sampler2D g_Texture1;
varying vec2 v_TexCoord;
void main() {
  gl_FragColor = vec4(texSample2D(g_Texture0, v_TexCoord).rgb + texSample2D(g_Texture1, v_TexCoord).rgb, 1.0);
}
`,
    'materials/util/downsample_quarter_bloom.json': pass('downsample_quarter_bloom', ['_rt_FullFrameBuffer']),
    'materials/util/downsample_eighth_blur_v.json': pass('downsample_eighth_blur_v', ['_rt_4FrameBuffer']),
    'materials/util/blur_h_bloom.json': pass('blur_h_bloom', ['_rt_8FrameBuffer']),
    'materials/util/combine.json': pass('combine', ['_rt_FullFrameBuffer', 'util/black']),
  });
}

// ---- text --------------------------------------------------------------------------------------
// Text layers: glyphs as a multi-channel distance field (MSDF, the msdfgen technique: the median of
// three channels is the distance to the edge), with an outline, blur and drop shadow; or plain
// one-channel coverage. RenderVar0: distance range, outline width, blur, shadow blur; RenderVar1/2:
// outline and shadow colours, the shadow's x and y offset in w; RenderVar3.x: shadow opacity.
BASE_FILES['shaders/font.vert'] = `
uniform mat4 g_ModelMatrix;
uniform mat4 g_ModelViewProjectionMatrix;
attribute vec3 a_Position;
attribute vec2 a_TexCoord;
varying vec2 v_TexCoord;

void main() {
  gl_Position = mul(vec4(a_Position.xy, 0.0, 1.0), g_ModelViewProjectionMatrix);
  v_TexCoord = a_TexCoord;
}
`;
BASE_FILES['shaders/font.frag'] = `
#include "common_fragment.h"

uniform vec4 g_Color4;
uniform sampler2D g_Texture0;
uniform vec4 g_Texture0Resolution;
uniform sampler2D g_Texture1;
uniform vec4 g_RenderVar0;
uniform vec4 g_RenderVar1;
uniform vec4 g_RenderVar2;
uniform vec4 g_RenderVar3;
varying vec2 v_TexCoord;

float wl_median(vec3 c) { return max(min(c.r, c.g), min(max(c.r, c.g), c.b)); }
// how many screen pixels one unit of distance covers here (at least 1)
float wl_screenRange(vec2 uv) {
  vec2 perTexel = g_RenderVar0.x / g_Texture0Resolution.xy;
  vec2 texelsOnScreen = 1.0 / sqrt(dFdx(uv) * dFdx(uv) + dFdy(uv) * dFdy(uv));
  return max(0.5 * dot(perTexel, texelsOnScreen), 1.0);
}
// coverage at a distance from the edge (threshold 0.5 is the edge itself); soft when blurring or
// casting a shadow
float wl_cover(float dist, float threshold, float blur) {
#if BLUR_ENABLED || DROP_SHADOW_ENABLED
  float soft = max(blur, 0.5);
  return smoothstep(-soft, soft, dist + threshold - 0.5);
#else
  return clamp(dist + threshold, 0.0, 1.0);
#endif
}
vec4 wl_outline(float dist, float fill, float width, float blur, vec3 tint, float alpha) {
#if OUTLINE_ENABLED
  return vec4(mix(g_RenderVar1.xyz, tint, fill), wl_cover(dist, 0.5 + width, blur) * alpha);
#else
  return vec4(tint, fill * alpha);
#endif
}
// the shadow: the same glyph read again, moved by the offset, put under the glyph
vec4 wl_shadow(vec4 glyph, vec2 uv) {
#if DROP_SHADOW_ENABLED
  vec2 at = uv - vec2(g_RenderVar1.w, g_RenderVar2.w) / g_Texture0Resolution.xy;
  float dist = g_RenderVar0.x * (wl_median(texSample2D(g_Texture0, at).rgb) - 0.5);
#if OUTLINE_ENABLED
  float edge = 0.5 + g_RenderVar0.y;
#else
  float edge = 0.5;
#endif
  float a = clamp(g_RenderVar3.x * wl_cover(dist, edge, g_RenderVar0.w), 0.0, 1.0) * g_Color4.a;
#if SHADOW_ONLY
  return vec4(g_RenderVar2.xyz, a);
#else
  float outA = glyph.a + a * (1.0 - glyph.a);
  return vec4((glyph.rgb * glyph.a + g_RenderVar2.xyz * a * (1.0 - glyph.a)) / max(outA, 1e-6), outA);
#endif
#else
  return glyph;
#endif
}

void main() {
#if MSDF
#if SHADOW_ONLY
  gl_FragColor = wl_shadow(vec4(0.0), v_TexCoord);
#else
  float sd = wl_median(texSample2D(g_Texture0, v_TexCoord).rgb) - 0.5;
#if BLUR_ENABLED
  // blurred text works in the atlas's units
  float dist = g_RenderVar0.x * sd, width = g_RenderVar0.y, blur = g_RenderVar0.z;
#else
  float range = wl_screenRange(v_TexCoord);
  float dist = range * sd, width = g_RenderVar0.y * range / g_RenderVar0.x, blur = 0.0;
#endif
  float fill = wl_cover(dist, 0.5, blur);
#if COLORFONT
  vec3 tint = texSample2D(g_Texture1, v_TexCoord).rgb;
#else
  vec3 tint = g_Color4.rgb;
#endif
  gl_FragColor = wl_shadow(wl_outline(dist, fill, width, blur, tint, g_Color4.a), v_TexCoord);
#endif
#else
  // plain coverage (colour fonts keep their own colours)
#if COLORFONT
  vec4 c = texSample2D(g_Texture0, v_TexCoord);
  gl_FragColor = vec4(c.rgb, c.a * g_Color4.a);
#else
  gl_FragColor = vec4(g_Color4.rgb, texSample2D(g_Texture0, v_TexCoord).r * g_Color4.a);
#endif
#endif
}
`;

// ---- script library ----------------------------------------------------------------------------
// The constant tables and event classes scene scripts read (the scripting API's names and values),
// laid out as the player's loader expects (scripts.js prepareScripts: the matrix part, then from
// "class AnimationEvent" to "function stringifyAdapter"). The vector classes are the player's own.
{
  const events = {
    AnimationEvent: { LIFECYCLE_ENTER: 'enter', LIFECYCLE_EXIT: 'exit' },
    CameraEvent: { TYPE_PATH_STARTED: 'pathstarted', TYPE_PATH_COMPLETED: 'pathcompleted', TYPE_ALL_PATHS_COMPLETED: 'allpathscompleted',
      TYPE_CAMERA_ACTIVATED: 'cameraactivated', TYPE_CAMERA_DEACTIVATED: 'cameradeactivated' },
    MediaPropertiesEvent: { CONTENT_TYPE_UNKNOWN: '', CONTENT_TYPE_MUSIC: 'music', CONTENT_TYPE_VIDEO: 'video', CONTENT_TYPE_IMAGE: 'image' },
    MediaPlaybackEvent: { PLAYBACK_STOPPED: 0, PLAYBACK_PLAYING: 1, PLAYBACK_PAUSED: 2 },
  };
  const on = (prefix, list) => Object.fromEntries(list.map(v => [prefix + v.toUpperCase(), v]));
  const places = ['center', 'top', 'topright', 'right', 'bottomright', 'bottom', 'bottomleft', 'left', 'topleft'];
  const placeName = p => p.replace(/^(top|bottom)(left|right)$/, '$1_$2');
  const tables = {
    IMaterial: { BLEND_NORMAL: 'normal', BLEND_TRANSLUCENT: 'translucent', BLEND_ADDITIVE: 'additive', BLEND_ALPHA_TO_COVERAGE: 'alphatocoverage',
      BLEND_SCREEN: 'screen', BLEND_MULTIPLY: 'multiply', BLEND_SUBTRACTIVE: 'subtractive', BLEND_EXCLUSION: 'exclusion', BLEND_LIGHTEN: 'lighten',
      BLEND_DARKEN: 'darken', BLEND_MODULATE_2X: 'modulate2x', BLEND_NEGATIVE_TINT: 'negativetint', BLEND_INVERSE_MULTIPLY: 'inversemultiply',
      BLEND_MODULATED_ADDITIVE: 'modulatedadditive', COLOR_WRITE_DISABLED: 'disabled', COLOR_WRITE_ENABLED: 'enabled',
      DEPTH_TEST_DISABLED: 'disabled', DEPTH_TEST_ENABLED: 'enabled', DEPTH_WRITE_DISABLED: 'disabled', DEPTH_WRITE_ENABLED: 'enabled',
      CULL_NORMAL: 'normal', CULL_NO_CULL: 'nocull' },
    IEngineAnimationOptions: { EASING_LINEAR: 'linear', EASING_EASE_IN: 'easeIn', EASING_EASE_OUT: 'easeOut', EASING_EASE_IN_OUT: 'easeInOut' },
    IAnimationLayer: { REQUEST_POLICY_QUEUE: 'queue', REQUEST_POLICY_FORCE: 'force' },
    ISoundLayer: on('PLAYBACK_', ['loop', 'random', 'single']),
    ITextLayer: { DEPTH_TEST_DISABLED: 'disabled', DEPTH_TEST_ENABLED: 'enabled', ...on('HORIZONTAL_ALIGN_', ['left', 'center', 'right']),
      ...on('VERTICAL_ALIGN_', ['center', 'top', 'bottom']), ANCHOR_NONE: 'none',
      ...Object.fromEntries(places.map(p => ['ANCHOR_' + placeName(p).toUpperCase(), p])) },
    IImageLayer: Object.fromEntries(places.map(p => ['ALIGN_' + placeName(p).toUpperCase(), p])),
    ICamera: on('QUEUE_', ['random', 'sequential']),
    ILightLayer: { TYPE_POINT: 'lpoint', TYPE_SPOT: 'lspot', TYPE_TUBE: 'ltube', TYPE_DIRECTIONAL: 'ldirectional' },
    IScene: on('', ['before', 'after']),
  };
  const text = [
    '// livewall\'s own script library (base.js)',
    ...Object.entries(events).map(([n, o]) => `class ${n} {\n${Object.entries(o).map(([k, v]) => `  static ${k} = ${JSON.stringify(v)};`).join('\n')}\n}\nObject.freeze(${n});`),
    ...Object.entries(tables).map(([n, o]) => `const ${n} = Object.freeze(${JSON.stringify(o)});`),
    'function stringifyAdapter(key, value) { return value && value.toConfigString ? value.toConfigString() : value; }',
  ].join('\n');
  BASE_FILES['scripts/jsclasses/baseclasses.js'] = text;
}

// ---- puppet morphs -----------------------------------------------------------------------------
// Morph targets move a puppet's vertices by amounts kept in a texture (g_Texture5: per vertex and
// target, a position offset and an alpha). The player runs the newer layout (SHADERVERSION 70 and
// up, read from a texture as WebGL has no byte buffers): up to 16 targets, their count and the
// position scale as uniforms.
BASE_FILES['shaders/base/morph_vertex_v1.h'] = `
#ifndef MORPH_VERTEX_V1_H
#define MORPH_VERTEX_V1_H
#define MORPH_UNIFORM_COUNT 16
#define MORPH_TARGET_COUNT(offsets) g_MorphTargetCount
#define MORPH_TARGET_INDEX(target) (target)
#define MORPH_POSITION_SCALE(weights) g_MorphPositionScale
#define DECLARE_MORPH_SAMPLER_PARAMETER(name) DECLARE_SAMPLER2D_PARAMETER(name)
#define MAKE_MORPH_SAMPLER_ARGUMENT(name) MAKE_SAMPLER2D_ARGUMENT(name)
#define MAKE_MORPH_TEXEL_ARGUMENT(name) name
#if MORPHING
uniform uint g_MorphTargetCount;
uniform float g_MorphPositionScale;
uniform uint g_MorphOffsets[16];
uniform float g_MorphWeights[16];
#endif
#endif
`;

// The puppet picture shader (Wallpaper Engine 2.9's newer image shader): genericimage2's picture,
// plus morph targets, a path that bends the picture (PATHDEFORMATION, revealed along its length),
// light through the scene's light list (PerformLighting_V1, which the player writes in; with
// PUPPET_VIRTUAL_DEPTH the bones' heights give the puppet a depth for shadows), vertex colours and
// clipping masks (g_Texture8). genericimage3 is the same with those newer parts left out, the older
// light list (common_pbr_legacy.h), no fog and a fixed reflection reach.
let baseImageVert;
{
  const bones = (what) => `mul(${what}, mat3(g_Bones[a_BlendIndices.x]) * a_BlendWeights.x + mat3(g_Bones[a_BlendIndices.y]) * a_BlendWeights.y
      + mat3(g_Bones[a_BlendIndices.z]) * a_BlendWeights.z + mat3(g_Bones[a_BlendIndices.w]) * a_BlendWeights.w)`;
  baseImageVert = `
#include "common_vertex.h"
#include "base/morph_vertex_v1.h"

uniform mat4 g_ModelMatrix;
uniform mat4 g_ModelViewProjectionMatrix;
uniform vec4 g_Texture0Rotation;
uniform vec2 g_Texture0Translation;
uniform vec3 g_EyePosition;
#if SKINNING
uniform mat4x3 g_Bones[BONECOUNT];
#if PUPPET_VIRTUAL_DEPTH
uniform float g_BonesShadowHeight[BONECOUNT];
uniform float g_PuppetShadowHeightScale;
#endif
attribute uvec4 a_BlendIndices;
attribute vec4 a_BlendWeights;
#endif
#ifdef SKINNING_ALPHA
uniform float g_BonesAlpha[BONECOUNT];
#endif
#if MORPHING
attribute vec4 a_PositionVec4; // w: where this vertex's morph data starts (0: none)
uniform sampler2D g_Texture5; // {"hidden":true,"material":"morph"}
uniform vec4 g_Texture5Resolution;
#if MORPHING_MODIFIERS
uniform mat4x3 g_MorphBoneTransform[16];
uniform vec3 g_MorphBoneRules[16];
#endif
#else
attribute vec3 a_Position;
#endif
attribute vec2 a_TexCoord;
#if PATHDEFORMATION
uniform vec2 g_PathDeformationUVScale; // {"material":"pathdeformationuvscale","default":"1 1","hidden":true}
#if PRELIGHTING == 0
attribute vec2 a_TexCoordC1;
varying float v_PathDistance;
#endif
#endif
#if PRELIGHTINGDUALVERTEX
attribute vec3 a_PositionC1;
#endif
#if VERTEXCOLOR
attribute vec4 a_Color;
varying vec4 v_Color;
#endif
#if SKINNING || PATHDEFORMATION
attribute vec3 a_Normal;
#if NORMALMAP
attribute vec4 a_Tangent4;
#endif
#endif
#if PUPPET_VIRTUAL_DEPTH
attribute vec2 a_PuppetShadowData; // the bone whose height it takes, and its own extra height
#endif
#if PBRMASKS
uniform vec4 g_Texture2Resolution;
varying vec4 v_TexCoord;
#else
varying vec2 v_TexCoord;
#endif

#if LIGHTING || REFLECTION
uniform mat3 g_NormalModelMatrix;
uniform mat4 g_AltModelMatrix;
uniform mat3 g_AltNormalModelMatrix;
uniform mat4 g_AltViewProjectionMatrix;
#if PRELIGHTING
#define WL_MODEL g_AltModelMatrix
#define WL_NORMAL g_AltNormalModelMatrix
#define WL_VIEWPROJ g_AltViewProjectionMatrix
#else
#define WL_MODEL g_ModelMatrix
#define WL_NORMAL g_NormalModelMatrix
#define WL_VIEWPROJ g_ViewProjectionMatrix
#endif
#else
#define WL_MODEL g_ModelMatrix
#endif
#if LIGHTING
uniform mat4 g_ViewProjectionMatrix;
#endif
#if LIGHTING || REFLECTION
varying vec4 v_ViewDir;
varying vec3 v_Normal;
varying vec3 v_Tangent;
varying vec3 v_Bitangent;
varying vec3 v_WorldPos;
#if PUPPET_VIRTUAL_DEPTH && LIGHTING && LIGHTS_SHADOW_MAPPING_QUALITY
varying vec4 v_ShadowWorldPos; // xyz where the shadow is looked up, w its bias
#endif
#if NORMALMAP == 0
varying vec3 v_WorldNormal;
#endif
#elif FOG_COMPUTED && (FOG_DIST || FOG_HEIGHT)
varying vec4 v_ViewDir;
#endif
#if REFLECTION && NORMALMAP || BLENDMODE || CLIPPINGUVS
varying vec3 v_ScreenPos;
#endif
#if MORPHING || SKINNING_ALPHA
varying float v_VertexAlpha;
#endif

#if SKINNING
mat4x3 wl_bone() {
  return g_Bones[a_BlendIndices.x] * a_BlendWeights.x + g_Bones[a_BlendIndices.y] * a_BlendWeights.y
       + g_Bones[a_BlendIndices.z] * a_BlendWeights.z + g_Bones[a_BlendIndices.w] * a_BlendWeights.w;
}
#endif

void main() {
#if MORPHING
  vec3 pos2 = a_PositionVec4.xyz;
#else
  vec3 pos2 = a_Position;
#endif
#if MORPHING || SKINNING_ALPHA
  v_VertexAlpha = 1.0;
#endif
  vec3 objPos = pos2;

#if MORPHING
  // each target's offset for this vertex: one texel at (its start + the target's offset), read in
  // rows of the texture's width
  vec3 moved = vec3(0.0);
  for (uint target = 0u; target < g_MorphTargetCount && a_PositionVec4.w > 0.0; ++target) {
    uint at = uint(a_PositionVec4.w) + g_MorphOffsets[target];
    vec2 texel = vec2(float(at % uint(g_Texture5Resolution.x)), float(at / uint(g_Texture5Resolution.y)));
    vec4 offset = texSample2DLod(g_Texture5, (texel + 0.5) / g_Texture5Resolution.xy, 0.0);
    float amount = 1.0;
#if MORPHING_MODIFIERS
    // a modifier bone limits the morph by distance from it (rule x mixes a round area with a side)
    vec3 rel = mul(vec4(mul(vec4(objPos, 1.0), wl_bone()), 1.0), g_MorphBoneTransform[target]);
    vec3 rule = g_MorphBoneRules[target];
    amount = mix(smoothstep(rule.y, rule.z, length(rel.xy)), smoothstep(rule.y, rule.z, rel.x), rule.x);
#endif
    float weight = amount * g_MorphWeights[target];
    moved += offset.xyz * weight;
#if PRELIGHTING == 0
    v_VertexAlpha *= offset.w * weight + (1.0 - weight);
#endif
  }
  objPos += moved * g_MorphPositionScale;
#endif
#if SKINNING
  objPos = mul(vec4(objPos, 1.0), wl_bone());
#endif
#if SKINNING_ALPHA
  v_VertexAlpha *= clamp(g_BonesAlpha[a_BlendIndices.x] * a_BlendWeights.x + g_BonesAlpha[a_BlendIndices.y] * a_BlendWeights.y
                       + g_BonesAlpha[a_BlendIndices.z] * a_BlendWeights.z + g_BonesAlpha[a_BlendIndices.w] * a_BlendWeights.w, 0.0, 1.0);
#endif

#if PATHDEFORMATION
  vec2 uv = a_TexCoord * g_PathDeformationUVScale;
#if PRELIGHTING == 0
  v_PathDistance = a_TexCoordC1.x;
#endif
#else
  vec2 uv = a_TexCoord;
#endif
#if SPRITESHEET
  v_TexCoord.xy = g_Texture0Translation + uv.x * g_Texture0Rotation.xy + uv.y * g_Texture0Rotation.zw;
#else
  v_TexCoord.xy = uv;
#endif
#if PBRMASKS
  v_TexCoord.zw = a_TexCoord * g_Texture2Resolution.zw / g_Texture2Resolution.xy;
#endif

  vec4 placed = mul(vec4(objPos, 1.0), WL_MODEL);
#if PUPPET_VIRTUAL_DEPTH && LIGHTING && LIGHTS_SHADOW_MAPPING_QUALITY
  // the shadow is looked up as if the puppet stood out by its bones' heights
  vec3 shadowLocal = objPos;
  float bias = 0.0;
#if SKINNING
  shadowLocal.z += (g_BonesShadowHeight[uint(a_PuppetShadowData.x)] + a_PuppetShadowData.y) * g_PuppetShadowHeightScale;
  bias = length(mul(vec4(0.0, 0.0, g_PuppetShadowHeightScale, 0.0), WL_MODEL).xyz) * 0.025;
#endif
  v_ShadowWorldPos = vec4(mul(vec4(shadowLocal, 1.0), WL_MODEL).xyz, bias);
#endif
  vec3 toEye2 = g_EyePosition - placed.xyz;

#if LIGHTING || REFLECTION
#if PATHDEFORMATION
  vec3 nrm = a_Normal;
#elif SKINNING
  vec3 nrm = ${bones('a_Normal')};
#else
  vec3 nrm = vec3(0.0, 0.0, 1.0);
#endif
#if NORMALMAP
#if PATHDEFORMATION
  vec4 tan3 = a_Tangent4;
  v_Tangent = normalize(mul(tan3.xyz, mat3(WL_MODEL)));
  v_Normal = normalize(mul(nrm, WL_NORMAL));
  // square to both, on the side the mesh's own bitangent is
  v_Bitangent = normalize(cross(v_Normal, v_Tangent));
  if (dot(v_Bitangent, mul(cross(nrm, tan3.xyz) * tan3.w, mat3(WL_MODEL))) < 0.0) v_Bitangent = -v_Bitangent;
#else
#if SKINNING
  vec4 tan3 = vec4(${bones('a_Tangent4.xyz')}, a_Tangent4.w);
#else
  vec4 tan3 = vec4(1.0, 0.0, 0.0, 1.0);
#endif
  mat3 tbn = BuildTangentSpace(WL_NORMAL, nrm, tan3);
  v_Tangent = normalize(tbn[0]);
  v_Bitangent = normalize(tbn[1]);
  v_Normal = normalize(tbn[2]);
#endif
#else
#if SKINNING || PATHDEFORMATION
  v_WorldNormal = mul(a_Normal, WL_NORMAL);
#else
  v_WorldNormal = mul(vec3(0.0, 0.0, 1.0), WL_NORMAL);
#endif
#endif
  v_WorldPos = placed.xyz;
  v_ViewDir = vec4(toEye2, 0.0);
#endif

#if LIGHTING
  gl_Position = mul(placed, WL_VIEWPROJ);
#elif (LIGHTING || REFLECTION) && PRELIGHTING
  gl_Position = mul(mul(vec4(objPos, 1.0), g_AltModelMatrix), g_AltViewProjectionMatrix);
#else
  gl_Position = mul(vec4(objPos, 1.0), g_ModelViewProjectionMatrix);
#endif
#if REFLECTION && NORMALMAP || BLENDMODE || CLIPPINGUVS
  v_ScreenPos = gl_Position.xyw;
#endif
#if PRELIGHTING
  // drawn into the light's own picture instead
#if PATHDEFORMATION
  pos2 = vec3(a_TexCoord, 0.0);
#elif PRELIGHTINGSHEETUV
  pos2 = vec3(a_TexCoord, pos2.z);
#elif PRELIGHTINGDUALVERTEX
  pos2 = a_PositionC1;
#endif
  gl_Position = mul(vec4(pos2, 1.0), g_ModelViewProjectionMatrix);
#endif
#if VERTEXCOLOR
  v_Color = a_Color;
#endif
#if FOG_COMPUTED && (FOG_DIST || FOG_HEIGHT)
  v_ViewDir = vec4(toEye2, placed.y);
#endif
}
`;
}
const baseImageFrag = `
#include "common_fragment.h"
// (the player takes each file once, wherever it first appears, even under an #if that is off; what
// both forms need comes first)
#include "common.h"
#if WL_IMAGE3
#include "common_pbr.h"
#define g_ReflectivityDistance 4.0
#else
#include "common_pbr_2.h"
#include "common_fog.h"
#endif
#include "common_blending.h"

uniform sampler2D g_Texture0; // {"material":"albedo","nonremovable":true}
uniform mat4 g_ViewProjectionMatrix;
uniform vec4 g_Color4;
#if VERTEXCOLOR
varying vec4 v_Color;
#endif
#if PBRMASKS
varying vec4 v_TexCoord;
#else
varying vec2 v_TexCoord;
#endif
#if LIGHTING || REFLECTION
uniform sampler2D g_Texture1; // {"combo":"NORMALMAP","format":"rg88","formatcombo":true,"mode":"normal"}
uniform sampler2D g_Texture2; // {"combo":"PBRMASKS","mode":"opacitymask","paintdefaultcolor":"0 0 0 1","components":[{"combo":"METALLIC_MAP"},{"combo":"ROUGHNESS_MAP"},{"combo":"REFLECTION_MAP"},{"combo":"EMISSIVE_MAP"}]}
uniform float g_Roughness; // {"material":"roughness","default":0.7,"range":[0,1]}
uniform float g_Metallic; // {"material":"metallic","default":0,"range":[0,1]}
uniform vec3 g_SpecularTint; // {"material":"speculartint","type":"color","default":"1 1 1"}
uniform vec3 g_EmissiveColor; // {"material":"emissivecolor","type":"color","default":"1 1 1"}
uniform float g_EmissiveBrightness; // {"material":"emissivebrightness","default":1.0,"range":[0,10]}
varying vec4 v_ViewDir;
varying vec3 v_Normal;
varying vec3 v_Tangent;
varying vec3 v_Bitangent;
varying vec3 v_WorldPos;
#if PUPPET_VIRTUAL_DEPTH && LIGHTING && LIGHTS_SHADOW_MAPPING_QUALITY
varying vec4 v_ShadowWorldPos;
#endif
#if NORMALMAP == 0
varying vec3 v_WorldNormal;
#endif
#elif FOG_COMPUTED && (FOG_HEIGHT || FOG_DIST)
varying vec4 v_ViewDir;
#endif
#if LIGHTING
uniform vec3 g_LightAmbientColor;
#endif
#if REFLECTION && NORMALMAP
uniform vec3 g_Screen;
uniform sampler2D g_Texture3; // {"hidden":true,"default":"_rt_MipMappedFrameBuffer"}
uniform float g_Reflectivity; // {"material":"reflectivity","default":1,"range":[0,1]}
#if !WL_IMAGE3
uniform float g_ReflectivityDistance; // {"material":"reflectivitydistance","default":4,"range":[0.01,10],"hidden":true}
#endif
uniform float g_Texture3MipMapInfo;
#endif
#if REFLECTION && NORMALMAP || BLENDMODE || CLIPPINGUVS
varying vec3 v_ScreenPos;
#endif
#if BLENDMODE
uniform sampler2D g_Texture4; // {"hidden":true,"default":"_rt_FullFrameBuffer"}
#endif
#if MORPHING || SKINNING_ALPHA
varying float v_VertexAlpha;
#endif
#if PATHDEFORMATION && PRELIGHTING == 0
uniform vec2 g_PathDeformationReveal; // {"material":"pathdeformationreveal","default":"-1 0","hidden":true}
varying float v_PathDistance;
#endif
#if CLIPPINGTARGET || CLIPPINGCOMPOSE
uniform sampler2D g_Texture8; // {"hidden":true}
#endif
#if WL_IMAGE3
#include "common_pbr_legacy.h"
#endif

void main() {
  vec4 tint = texSample2D(g_Texture0, v_TexCoord.xy) * g_Color4;
#if PATHDEFORMATION && PRELIGHTING == 0
  // a path drawn up to reveal.x, the last reveal.y of it fading in
  if (v_PathDistance < 0.0) discard;
  if (g_PathDeformationReveal.x >= 0.0) {
    float left = g_PathDeformationReveal.x - v_PathDistance;
    if (left < 0.0) discard;
    if (g_PathDeformationReveal.y > 0.0) tint.a *= smoothstep(0.0, g_PathDeformationReveal.y, left);
  }
#endif

#if LIGHTING || REFLECTION
  float metallic = g_Metallic, roughness = g_Roughness;
#if PBRMASKS
  vec4 masks = texSample2D(g_Texture2, v_TexCoord.zw);
#endif
#if METALLIC_MAP
  metallic = masks.x;
#endif
#if ROUGHNESS_MAP
  roughness = masks.y;
#endif
#if NORMALMAP
  vec2 nxy = texSample2D(g_Texture1, v_TexCoord.xy).xy * 2.0 - 1.0;
  vec3 nrm = normalize(vec3(nxy, sqrt(clamp(1.0 - dot(nxy, nxy), 0.0, 1.0))));
#else
  vec3 nrm = normalize(v_WorldNormal);
#endif
#if SCENE_ORTHO
  vec3 view = vec3(0.0, 0.0, 1.0); // a flat scene: seen straight on
#else
  vec3 view = normalize(v_ViewDir.xyz);
#endif
#if NORMALMAP
  // from the picture's own axes into the world
  nrm = mul(nrm, mat3(v_Tangent, v_Bitangent, v_Normal));
#if PATHDEFORMATION
  nrm = normalize(nrm);
#endif
#endif
#endif

#if LIGHTING
  vec3 f0 = mix(vec3(0.04), tint.rgb, metallic);
#if WL_IMAGE3
  vec3 litSum = PerformLighting_Deprecated(v_WorldPos, tint.rgb, nrm, view, g_SpecularTint, f0, roughness, metallic);
#elif PUPPET_VIRTUAL_DEPTH && LIGHTS_SHADOW_MAPPING_QUALITY
  vec3 litSum = PerformLighting_V1(v_WorldPos, v_ShadowWorldPos.xyz, v_ShadowWorldPos.w, tint.rgb, nrm, view, g_SpecularTint, f0, roughness, metallic);
#else
  vec3 litSum = PerformLighting_V1(v_WorldPos, tint.rgb, nrm, view, g_SpecularTint, f0, roughness, metallic);
#endif
#if EMISSIVE_MAP
  litSum = max(litSum, g_EmissiveColor * tint.rgb * (masks.a * g_EmissiveBrightness));
#endif
  tint.rgb = CombineLighting(litSum, g_LightAmbientColor * tint.rgb);
#endif

#if REFLECTION && NORMALMAP || BLENDMODE || CLIPPINGUVS
  vec2 scrUv = ClipSpaceToScreenSpace(v_ScreenPos);
#endif
#if REFLECTION && NORMALMAP
  // the screen behind, read off along the normal as seen on the screen, further where the picture
  // faces the eye
  float shine = g_Reflectivity;
#if REFLECTION_MAP
  shine *= masks.z;
#endif
  float facing = max(0.001, dot(nrm, view));
  vec3 onScreen = normalize(mul(nrm, mat3(g_ViewProjectionMatrix))) * vec3(1.0, -1.0, 1.0);
  scrUv += onScreen.xy * vec2(0.15, 0.15 * g_Screen.z) * pow(facing, 4.0) * g_ReflectivityDistance;
  vec3 reflection = texSample2DLod(g_Texture3, scrUv, roughness * g_Texture3MipMapInfo).rgb * (1.0 - facing) * shine;
  tint.rgb += clamp(pow(max(vec3(0.001), reflection), vec3(2.0 - metallic)), 0.0, 1.0) * facing;
#endif
#if HDR && (LIGHTING || REFLECTION) && EMISSIVE_MAP
  tint.rgb += g_EmissiveColor * tint.rgb * max(0.0, masks.a * (g_EmissiveBrightness - 1.0));
#endif
#if MORPHING || SKINNING_ALPHA
  tint.a *= v_VertexAlpha;
#endif
#if VERTEXCOLOR
  tint *= v_Color;
#endif
  gl_FragColor = tint;
#if BLENDMODE
  vec4 behind2 = texSample2D(g_Texture4, scrUv);
  gl_FragColor = vec4(ApplyBlending(BLENDMODE, behind2.rgb, tint.rgb, tint.a), behind2.a);
#endif
#if FOG_COMPUTED && (FOG_HEIGHT || FOG_DIST)
  gl_FragColor.rgb = ApplyFog(gl_FragColor.rgb, CalculateFogPixelState(length(v_ViewDir.xyz), v_ViewDir.w));
#endif
#if CLIPPINGTARGET
  gl_FragColor.a *= texSample2D(g_Texture8, scrUv).r;
#endif
#if CLIPPINGCOMPOSE
  vec4 clip = texSample2D(g_Texture8, scrUv);
  gl_FragColor.rgb = mix(gl_FragColor.rgb, clip.rgb, clip.a);
#endif
#if NATIVEBLENDPREP == 2
#if WL_IMAGE3
  gl_FragColor.a = (gl_FragColor.a - 0.5) / max(fwidth(gl_FragColor.a), 0.0001) + 0.5;
#else
  gl_FragColor.a = clamp((gl_FragColor.a - 0.5) / max(fwidth(gl_FragColor.a), 0.0001) + 0.5, 0.0, 1.0);
#endif
  if (gl_FragColor.a < 0.5) discard;
#endif
}
`;
{
  // what genericimage3 leaves out: as if those switches were off
  const off = ['PATHDEFORMATION', 'MORPHING_MODIFIERS', 'PUPPET_VIRTUAL_DEPTH', 'PRELIGHTINGDUALVERTEX', 'CLIPPINGUVS',
    'CLIPPINGTARGET', 'CLIPPINGCOMPOSE', 'FOG_COMPUTED'].map(n => `#undef ${n}\n#define ${n} 0\n`).join('');
  const image3 = '#define WL_IMAGE3 1\n' + off;
  BASE_FILES['shaders/genericimage4.vert'] = '// [COMBO] {"combo":"PUPPET_VIRTUAL_DEPTH","default":0,"hidden":true}\n' + baseImageVert;
  BASE_FILES['shaders/genericimage4.frag'] = '// [COMBO] {"combo":"LIGHTING","default":0}\n// [COMBO] {"combo":"REFLECTION","default":0}\n// [COMBO] {"combo":"FOG","default":1}\n' + baseImageFrag;
  BASE_FILES['shaders/genericimage3.vert'] = image3 + baseImageVert;
  BASE_FILES['shaders/genericimage3.frag'] = '// [COMBO] {"combo":"LIGHTING","default":0}\n// [COMBO] {"combo":"REFLECTION","default":0}\n' + image3 + baseImageFrag;
}

// The older light list for genericimage3: every light in the scene read in turn (their falloff has no
// end, so no grid). Per light: colour (already times brightness) and exponent, origin and radius,
// direction and spot scale (a tube's far end), spot offset. Point and spot lights first, then tubes.
BASE_FILES['shaders/common_pbr_legacy.h'] = `
#if LIGHTING
#define WL_LEGACY_LIGHTS 256
uniform vec4 g_LCluster_Color[WL_LEGACY_LIGHTS];
uniform vec4 g_LCluster_Origin[WL_LEGACY_LIGHTS];
uniform vec4 g_LCluster_Direction[WL_LEGACY_LIGHTS];
uniform vec4 g_LCluster_Extra[WL_LEGACY_LIGHTS];
uniform vec4 g_LCluster_Counts; // x point and spot lights, y tubes
#if LIGHTS_DIRECTIONAL
uniform vec4 g_LDirectional_Color[LIGHTS_DIRECTIONAL];
uniform vec4 g_LDirectional_Direction[LIGHTS_DIRECTIONAL];
#endif
vec3 PerformLighting_Deprecated(vec3 placed, vec3 tint, vec3 nrm, vec3 view, vec3 specularTint, vec3 f0, float roughness, float metallic) {
  vec3 litSum = vec3(0.0);
  uint spots = uint(g_LCluster_Counts.x), tubes = uint(g_LCluster_Counts.y);
  for (uint l = 0u; l < spots; ++l) {
    vec3 toLight = g_LCluster_Origin[l].xyz - placed;
    // a point light has scale 0 and offset 1: no cone
    float cone = smoothstep(0.0, 1.0, -dot(normalize(toLight), g_LCluster_Direction[l].xyz) * g_LCluster_Direction[l].w + g_LCluster_Extra[l].x);
    float r = g_LCluster_Origin[l].w;
    litSum += ComputePBRLight(nrm, toLight, view, tint, g_LCluster_Color[l].rgb * cone * r * r, f0, roughness, metallic);
  }
  for (uint l = spots; l < spots + tubes; ++l) {
    float r = g_LCluster_Origin[l].w;
    litSum += ComputePBRLight(nrm, PointSegmentDelta(placed, g_LCluster_Origin[l].xyz, g_LCluster_Direction[l].xyz), view, tint,
                             g_LCluster_Color[l].rgb * r * r, f0, roughness, metallic);
  }
#if LIGHTS_DIRECTIONAL
  for (uint l = 0u; l < uint(LIGHTS_DIRECTIONAL); ++l)
    litSum += ComputePBRLight(nrm, g_LDirectional_Direction[l].xyz, view, tint, g_LDirectional_Color[l].rgb, f0, roughness, metallic);
#endif
  return litSum;
}
#endif
`;

// A rope trail: a ribbon from one point to the next, facing the eye and reaching its size to both sides. It is
// curved by the points before and after them, as Wallpaper Engine's geometry shader draws it (its other way, for
// cards without one, makes it straight and beside the line). v runs along the whole trail, 0 at the newest end:
// TRAILRENDERER trails start there, the others start at the oldest.
BASE_FILES['shaders/genericropeparticle.vert'] = `
#include "common_particles.h"

attribute vec4 a_PositionVec4;   // start, its size
attribute vec4 a_TexCoordVec4;   // end, the trail's length (or this vertex's place on it)
attribute vec4 a_TexCoordVec4C1; // the point before the start, this segment's place on the trail
#if THICKFORMAT
attribute vec4 a_TexCoordVec4C2; // the point after the end, end size
attribute vec4 a_TexCoordVec4C3; // end colour
attribute vec2 a_TexCoordC4;     // corner: across, along (the pieces a segment is cut into: parts of 1)
#else
attribute vec3 a_TexCoordVec3C2;
attribute vec2 a_TexCoordC3;
#endif
attribute vec4 a_Color;
varying vec4 v_Color;
varying vec2 v_TexCoord;
#if FOG_DIST || FOG_HEIGHT || LIGHTING
uniform mat4 g_ModelMatrix;
varying vec4 v_ViewDir;
#endif
#if LIGHTING
varying vec3 v_WorldPos;
varying vec3 v_WorldRight;
#endif
#if REFRACT || SOFTBLENDING
varying vec4 v_ScreenCoord;
#endif
#if REFRACT && NORMALMAP
varying vec4 v_ScreenTangents;
#endif

void main() {
  // RenderVar0: x most segments (unscaled), z how far the newest segment has grown, w most segments
  vec3 start = a_PositionVec4.xyz, end = a_TexCoordVec4.xyz, controlStart = start - a_TexCoordVec4C1.xyz;
  float sizeFrom = a_PositionVec4.w, place = a_TexCoordVec4C1.w, grown = g_RenderVar0.z;
  vec4 tintFrom = a_Color;
#if THICKFORMAT
  vec3 controlEnd = end - a_TexCoordVec4C2.xyz;
  float sizeTo = a_TexCoordVec4C2.w;
  vec4 tintTo = a_TexCoordVec4C3;
  vec2 quadUv = a_TexCoordC4;
#else
  vec3 controlEnd = end - a_TexCoordVec3C2;
  float sizeTo = sizeFrom;
  vec4 tintTo = a_Color;
  vec2 quadUv = a_TexCoordC3;
#endif
  vec3 along = end - start;
#if ORIENTATION
  vec3 look = mul(g_OrientationForward, mat3(g_ModelMatrixInverse)); // upright or fixed
#else
  vec3 look = normalize((start + end) * 0.5 - mul(vec4(g_EyePosition, 1.0), g_ModelMatrixInverse).xyz); // away from the eye
#endif
  vec3 rightStart = cross(look, along + controlStart), rightEnd = cross(look, along - controlEnd);

#if TRAILSCROLLALPHA
  // the trail scrolls: fade in and out along it with half a sine
  float span = g_RenderVar0.w, index = a_TexCoordVec4.w, behind = 1.0 - grown;
  float fadeIn = sin(clamp((index - behind) / g_RenderVar0.x, 0.0, 1.0) * 3.141);
  float fadeOut = sin(clamp((index - behind + 1.0) / g_RenderVar0.x, 0.0, 1.0) * 3.141);
#if TRAILFADEALPHA
  tintFrom.a *= fadeIn;
  tintTo.a *= fadeOut;
#endif
#if TRAILFADESIZE
  sizeFrom *= fadeIn;
  sizeTo *= fadeOut;
#endif
  float vFrom = 1.0 - place / span, vStep = -1.0 / span;
  if (index < 0.5) { vFrom += vStep * behind; vStep *= grown; }
#elif TRAILRENDERER
  float span = a_TexCoordVec4.w - 1.0;
  if (a_TexCoordVec4.w < g_RenderVar0.w) span += grown; // still growing: reach to its real end
  float vFrom = (place - (1.0 - grown)) / span, vStep = 1.0 / span;
  if (place < 0.5) { vFrom = 0.0; vStep = grown / span; } // the newest piece, shorter
#else
  float span = a_TexCoordVec4.w - 1.0;
  float vFrom = 1.0 - place / span, vStep = -1.0 / span;
#endif

  vec3 sideDir = mix(normalize(rightStart) * sizeFrom, normalize(rightEnd) * sizeTo, quadUv.y);
  float t = quadUv.y, r = 1.0 - t;
  vec3 bendFrom = start + (along + controlStart) * 0.15, bendTo = end + (controlEnd - along) * 0.15;
  vec3 pos2 = r * r * r * start + 3.0 * t * r * r * bendFrom + 3.0 * t * t * r * bendTo + t * t * t * end;
  pos2 += sideDir * (quadUv.x * 2.0 - 1.0);
  gl_Position = ComputeParticleProjectedPosition(pos2);
  v_TexCoord = vec2(quadUv.x, vFrom + vStep * quadUv.y);
#if FOG_DIST || FOG_HEIGHT || LIGHTING
  vec3 world = mul(vec4(pos2, 1.0), g_ModelMatrix).xyz;
  v_ViewDir = vec4(g_EyePosition - world, world.y);
#endif
#if LIGHTING
  v_WorldPos = world;
  v_WorldRight = sideDir;
#endif
  v_Color = mix(tintFrom, tintTo, quadUv.y);
#if REFRACT && NORMALMAP
  ComputeScreenRefractionTangents(gl_Position, sideDir, cross(sideDir, toEye), v_ScreenCoord, v_ScreenTangents);
#elif REFRACT || SOFTBLENDING
  ComputeScreenRefractionCoord(gl_Position, v_ScreenCoord);
#endif
}
`;

// ---- 3D models ---------------------------------------------------------------------------------
// The shared vertex steps of Wallpaper Engine 2.9's model shader (generic4): morph targets read
// from a texture of packed floats, bones, the model's place in the world, the tangent frame, and the
// ambient light (the ambient colour where the normal points up, the sky colour where it points down).
BASE_FILES['shaders/base/model_vertex_v1.h'] = `
#include "common_vertex.h"
#include "base/morph_vertex_v1.h"

uniform mat4 g_ModelMatrix;
uniform mat3 g_NormalModelMatrix;
uniform vec3 g_LightAmbientColor;
uniform vec3 g_LightSkylightColor;
#if SKINNING
uniform mat4x3 g_Bones[BONECOUNT];
attribute uvec4 a_BlendIndices;
attribute vec4 a_BlendWeights;
#endif
#if NORMALMAP
attribute vec4 a_Tangent4;
#endif

#if MORPHING
// Morph data as one long row of floats, four to a texel, the texture read in rows (texel: 1/size in
// xy, size in zw; the row is the index over the height, as Wallpaper Engine has it). Per vertex and
// target: a position offset (3 floats), and with MORPHING_NORMALS a normal offset too (6 floats).
float wl_morphFloat(DECLARE_SAMPLER2D_PARAMETER(data), vec4 texel, uint i) {
  uint at = i / 4u;
  vec4 v = texSample2DLod(data, (vec2(float(at % uint(texel.z)), float(at / uint(texel.w))) + 0.5) * texel.xy, 0.0);
  uint k = i % 4u;
  return k == 0u ? v.x : k == 1u ? v.y : k == 2u ? v.z : v.w;
}
#if MORPHING_NORMALS
#define WL_MORPH_FLOATS 6u
#else
#define WL_MORPH_FLOATS 3u
#endif
void wl_morph(uint vertexID, DECLARE_SAMPLER2D_PARAMETER(data), vec4 texel, uint offsets[MORPH_UNIFORM_COUNT], float weights[MORPH_UNIFORM_COUNT],
              inout vec3 objPos, inout vec3 objNrm, bool normals) {
  vec3 moved = vec3(0.0), turned = vec3(0.0);
  for (uint target = 0u; target < MORPH_TARGET_COUNT(offsets); ++target) {
    uint i = (vertexID + offsets[MORPH_TARGET_INDEX(target)]) * WL_MORPH_FLOATS;
    float w = weights[MORPH_TARGET_INDEX(target)];
    moved += vec3(wl_morphFloat(MAKE_SAMPLER2D_ARGUMENT(data), texel, i), wl_morphFloat(MAKE_SAMPLER2D_ARGUMENT(data), texel, i + 1u), wl_morphFloat(MAKE_SAMPLER2D_ARGUMENT(data), texel, i + 2u)) * w;
#if MORPHING_NORMALS
    turned += vec3(wl_morphFloat(MAKE_SAMPLER2D_ARGUMENT(data), texel, i + 3u), wl_morphFloat(MAKE_SAMPLER2D_ARGUMENT(data), texel, i + 4u), wl_morphFloat(MAKE_SAMPLER2D_ARGUMENT(data), texel, i + 5u)) * w;
#endif
  }
  objPos += moved * MORPH_POSITION_SCALE(weights);
#if MORPHING_NORMALS
  // the normal offsets are stored smaller; Wallpaper Engine scales them by 3.465
  if (normals) objNrm = normalize(objNrm + turned * 3.465);
#endif
}
void ApplyMorphPositionNormal(in uint vertexID, DECLARE_SAMPLER2D_PARAMETER(data), in vec4 texel, in uint offsets[MORPH_UNIFORM_COUNT], in float weights[MORPH_UNIFORM_COUNT],
                              inout vec3 objPos, inout vec3 objNrm) {
  wl_morph(vertexID, MAKE_SAMPLER2D_ARGUMENT(data), texel, offsets, weights, objPos, objNrm, true);
}
void ApplyMorphPosition(in uint vertexID, DECLARE_SAMPLER2D_PARAMETER(data), in vec4 texel, in uint offsets[MORPH_UNIFORM_COUNT], in float weights[MORPH_UNIFORM_COUNT],
                        inout vec3 objPos) {
  vec3 unused = vec3(0.0);
  wl_morph(vertexID, MAKE_SAMPLER2D_ARGUMENT(data), texel, offsets, weights, objPos, unused, false);
}
#endif

#if SKINNING
mat4x3 wl_skin(uvec4 i, vec4 w) { return g_Bones[i.x] * w.x + g_Bones[i.y] * w.y + g_Bones[i.z] * w.z + g_Bones[i.w] * w.w; }
mat3 wl_skinTurn(uvec4 i, vec4 w) {
  return mat3(g_Bones[i.x]) * w.x + mat3(g_Bones[i.y]) * w.y + mat3(g_Bones[i.z]) * w.z + mat3(g_Bones[i.w]) * w.w;
}
#endif
void ApplySkinningPositionNormal(in vec3 pos2, inout vec3 localSkinnedNormal, in uvec4 blendIndices, in vec4 blendWeights,
                                 out vec4 placed4, out vec3 nrmPlaced) {
#if SKINNING
  pos2 = mul(vec4(pos2, 1.0), wl_skin(blendIndices, blendWeights));
  localSkinnedNormal = wl_skinTurn(blendIndices, blendWeights) * localSkinnedNormal;
#endif
  placed4 = mul(vec4(pos2, 1.0), g_ModelMatrix);
  nrmPlaced = mul(localSkinnedNormal, g_NormalModelMatrix);
}
void ApplyPositionNormal(in vec3 pos2, in vec3 nrm, out vec4 placed4, out vec3 nrmPlaced) {
  placed4 = mul(vec4(pos2, 1.0), g_ModelMatrix);
  nrmPlaced = mul(nrm, g_NormalModelMatrix);
}
void ApplySkinningPosition(in vec3 pos2, in uvec4 blendIndices, in vec4 blendWeights, out vec4 placed4) {
#if SKINNING
  pos2 = mul(vec4(pos2, 1.0), wl_skin(blendIndices, blendWeights));
#endif
  placed4 = mul(vec4(pos2, 1.0), g_ModelMatrix);
}
void ApplyPosition(in vec3 pos2, out vec4 placed4) {
  placed4 = mul(vec4(pos2, 1.0), g_ModelMatrix);
}
void ApplySkinningTangentSpace(in vec3 objNrm, in vec4 objTan, in uvec4 blendIndices, in vec4 blendWeights,
                               out vec3 tanPlaced, out vec3 bitanPlaced) {
#if SKINNING
  vec3 tan3 = wl_skinTurn(blendIndices, blendWeights) * objTan.xyz;
#else
  vec3 tan3 = objTan.xyz;
#endif
  BuildTangentSpace(g_NormalModelMatrix, objNrm, vec4(tan3, objTan.w), tanPlaced, bitanPlaced);
}
void ApplyTangentSpace(in vec3 objNrm, in vec4 objTan, out vec3 tanPlaced, out vec3 bitanPlaced) {
  BuildTangentSpace(g_NormalModelMatrix, objNrm, objTan, tanPlaced, bitanPlaced);
}
vec3 ApplyAmbientLighting(in vec3 nrm) {
  return mix(g_LightSkylightColor, g_LightAmbientColor, dot(nrm, vec3(0.0, 1.0, 0.0)) * 0.5 + 0.5);
}
// clip (x, y, w) with y turned for the screen layout
void ClipSpaceToScreenSpace(in vec4 clipSpacePosition, out vec3 screenSpacePosition) {
  screenSpacePosition = vec3(clipSpacePosition.x, -clipSpacePosition.y, clipSpacePosition.w);
}
`;

// Ambient occlusion of the scene (SCENESSAO; the player has no such pass yet): the darkening read
// from a smaller picture at the four nearest of its points, each counting only where its depth
// matches this surface's (depth stored as a square root), so it doesn't bleed across edges.
BASE_FILES['shaders/common_scene_ssao.h'] = `
#if SCENESSAO && LIGHTING
uniform sampler2D g_TextureSSAO;
uniform vec4 g_TextureSSAOTexel; // its size, and its step in full-size pixels
uniform vec2 g_TexelSize;
float SampleSceneAmbientVisibility(vec3 scrPos) {
  if (g_TextureSSAOTexel.x == 0.0) return 1.0;
  vec2 pixel = ClipSpaceToScreenSpace(scrPos) / g_TexelSize - 0.5;
  vec2 stride = g_TextureSSAOTexel.zw, size = g_TextureSSAOTexel.xy, texel = 1.0 / size;
  // the last point at or before this pixel, and the full-size pixels it and the next one stand on
  vec2 base = clamp(ceil((floor(pixel) + 0.5) / stride) - 1.0, vec2(0.0), size - 2.0);
  vec2 from = floor(base * stride + 0.5), to = floor((base + 1.0) * stride + 0.5);
  vec2 offset = pixel - from, f = clamp(offset / (to - from), 0.0, 1.0);
  vec2 uv = (base + 0.5) * texel;
  vec2 s00 = texSample2DLod(g_TextureSSAO, uv, 0.0).rg, s10 = texSample2DLod(g_TextureSSAO, uv + vec2(texel.x, 0.0), 0.0).rg;
  vec2 s01 = texSample2DLod(g_TextureSSAO, uv + vec2(0.0, texel.y), 0.0).rg, s11 = texSample2DLod(g_TextureSSAO, uv + texel, 0.0).rg;
  // 1/w changes evenly across a triangle: what it should be at each point
  float inv = 1.0 / scrPos.z;
  vec2 slope = vec2(dFdx(inv), -dFdy(inv));
  float tolerance = 0.5 * (abs(slope.x) + abs(slope.y));
  float invFrom = inv - dot(slope, offset);
  slope *= to - from;
  vec4 expected = invFrom + vec4(0.0, slope.x, slope.y, slope.x + slope.y);
  vec4 deep = vec4(s00.y, s10.y, s01.y, s11.y);
  deep *= deep;
  vec4 w = vec4(1.0 - f.x, f.x, 1.0 - f.x, f.x) * vec4(1.0 - f.y, 1.0 - f.y, f.y, f.y);
  w *= clamp(2.0 - 1000.0 * (abs(deep * expected - 1.0) - deep * tolerance), 0.0, 1.0);
  float total = dot(w, vec4(1.0));
  return total > 0.0 ? dot(vec4(s00.x, s10.x, s01.x, s11.x), w) / total : 1.0;
}
// the ambient light the occlusion takes away (in HDR, measured after clamping, times brightness)
vec3 SceneAmbientLightLoss(vec3 scrPos, vec3 litSum, vec3 amb, float brightness) {
  float seen = SampleSceneAmbientVisibility(scrPos);
#if HDR
  return (clamp(litSum + amb, 0.0, 1.0) - clamp(litSum + amb * seen, 0.0, 1.0)) * brightness;
#else
  return amb * (1.0 - seen);
#endif
}
#endif
`;

// The model shader of 2.9: albedo with a tint (or a tint mask in alpha), metal and roughness maps,
// the scene's light list, reflections of the screen, a fog of its own (MATERIALFOG) or the scene's,
// soft edges against the depth (SOFTBLENDING), toon shading (a colour ramp) and rim light.
BASE_FILES['shaders/generic4.vert'] = `
// [COMBO] {"combo":"UVSCROLLING","default":0}
// [COMBO] {"combo":"VERTEXCOLOR","default":0,"hidden":true}
#include "base/model_vertex_v1.h"

uniform mat4 g_ViewProjectionMatrix;
uniform vec3 g_EyePosition;
#if UVSCROLLING
uniform float g_Time;
uniform vec2 u_UVScrollSpeed; // {"material":"uvscrollspeed","default":"0 0"}
#endif
attribute vec3 a_Position;
attribute vec3 a_Normal;
attribute vec2 a_TexCoord;
#if VERTEXCOLOR
attribute vec4 a_Color4u;
varying vec4 v_VertexColor;
#elif LIGHTING
varying vec3 v_LightAmbientColor;
#endif
#if LIGHTING || REFLECTION || MATERIALFOG || FOG_HEIGHT || FOG_DIST
varying vec4 v_ViewDir;
#endif
varying vec2 v_TexCoord;
#if SOFTBLENDING
varying vec4 v_ScreenCoord;
#endif
#if LIGHTING || REFLECTION
#if NORMALMAP
varying vec3 v_Tangent;
varying vec3 v_Bitangent;
#endif
varying vec3 v_WorldNormal;
varying vec3 v_WorldPos;
#endif
#if REFLECTION || SCENESSAO
varying vec3 v_ScreenPos;
#endif
#if MORPHING
uniform sampler2D g_Texture5; // {"material":"morph","hidden":true}
uniform vec4 g_Texture5Texel;
in uint gl_VertexID;
#endif

void main() {
  vec3 objPos = a_Position, objNrm = a_Normal;
#if MORPHING
  ApplyMorphPositionNormal(uint(gl_VertexID), g_Texture5, g_Texture5Texel, g_MorphOffsets, g_MorphWeights, objPos, objNrm);
#endif
  vec4 placed;
  vec3 nrmPlaced;
#if SKINNING
  ApplySkinningPositionNormal(objPos, objNrm, a_BlendIndices, a_BlendWeights, placed, nrmPlaced);
#else
  ApplyPositionNormal(objPos, objNrm, placed, nrmPlaced);
#endif
  gl_Position = mul(placed, g_ViewProjectionMatrix);
#if SOFTBLENDING
  v_ScreenCoord = gl_Position * vec4(1.0, -1.0, 1.0, 1.0);
#endif
  vec3 nrm = normalize(nrmPlaced);
  v_TexCoord = a_TexCoord;
#if UVSCROLLING
  v_TexCoord += g_Time * u_UVScrollSpeed;
#endif
#if LIGHTING || REFLECTION || MATERIALFOG || FOG_HEIGHT || FOG_DIST
  v_ViewDir = vec4(g_EyePosition - placed.xyz, placed.y);
#endif
#if LIGHTING || REFLECTION
  v_WorldPos = placed.xyz;
  v_WorldNormal = nrm;
#if NORMALMAP
#if SKINNING
  ApplySkinningTangentSpace(objNrm, a_Tangent4, a_BlendIndices, a_BlendWeights, v_Tangent, v_Bitangent);
#else
  ApplyTangentSpace(objNrm, a_Tangent4, v_Tangent, v_Bitangent);
#endif
#endif
#endif
#if REFLECTION || SCENESSAO
  v_ScreenPos = gl_Position.xyw;
#endif
#if VERTEXCOLOR
  v_VertexColor = a_Color4u;
#elif LIGHTING
  v_LightAmbientColor = ApplyAmbientLighting(nrm);
#endif
}
`;
BASE_FILES['shaders/generic4.frag'] = `
// [COMBO] {"combo":"LIGHTING","default":1}
// [COMBO] {"combo":"FOG","default":1}
// [COMBO] {"combo":"MATERIALFOG","default":0,"hidden":true}
// [COMBO] {"combo":"SOFTBLENDING","default":0}
// [COMBO] {"combo":"REFLECTION","default":0}
// [COMBO] {"combo":"RIMLIGHTING","default":0}
// [COMBO] {"combo":"SHADINGGRADIENT","default":0}
// [COMBO] {"combo":"DOUBLESIDEDLIGHTING","default":0}
// [COMBO] {"combo":"TINTMASKALPHA","default":0}
#define RIM_LIGHTING_AMOUNT g_RimAmount
#define RIM_LIGHTING_EXPONENT g_RimExponent
uniform mat4 g_ViewProjectionMatrix;
#if SHADINGGRADIENT
#define GRADIENT_SAMPLER g_Texture4
uniform sampler2D g_Texture4; // {"default":"gradient/gradient_toon_smooth","formatcombo":true,"nonremovable":true}
#endif
uniform float g_RimAmount; // {"material":"rimamount","default":2.0,"range":[0,5]}
uniform float g_RimExponent; // {"material":"rimexponent","default":4.0,"range":[0.01,10]}
#include "common_fragment.h"
#include "common_pbr_2.h"
#include "common_fog.h"
#if SOFTBLENDING
#define SOFTBLEND_DEPTH_SAMPLER g_Texture8
uniform sampler2D g_Texture8; // {"default":"_rt_FullDepthBuffer","hidden":true}
#include "common_softblending.h"
#endif

uniform float g_Brightness; // {"material":"brightness","default":1,"range":[0,10]}
uniform vec3 g_TintColor; // {"material":"color","type":"color","default":"1 1 1"}
uniform float g_TintAlpha; // {"material":"alpha","default":1,"range":[0,1]}
uniform sampler2D g_Texture0; // {"material":"albedo","default":"util/white"}
uniform sampler2D g_Texture1; // {"format":"normalmap","formatcombo":true,"combo":"NORMALMAP"}
uniform sampler2D g_Texture2; // {"combo":"PBRMASKS","components":[{"combo":"METALLIC_MAP"},{"combo":"ROUGHNESS_MAP"},{"combo":"REFLECTION_MAP"},{"combo":"EMISSIVE_MAP"}]}
uniform float g_Roughness; // {"material":"roughness","default":0.7,"range":[0,1]}
uniform float g_Metallic; // {"material":"metallic","default":0,"range":[0,1]}
uniform vec3 g_EmissiveColor; // {"material":"emissivecolor","type":"color","default":"1 1 1"}
uniform float g_EmissiveBrightness; // {"material":"emissivebrightness","default":1.0,"range":[0,10]}
#if LIGHTING || REFLECTION
#ifdef NORMALMAP
varying vec3 v_Tangent;
varying vec3 v_Bitangent;
#endif
varying vec3 v_WorldNormal;
varying vec3 v_WorldPos;
#endif
varying vec2 v_TexCoord;
#if LIGHTING || REFLECTION || MATERIALFOG || FOG_HEIGHT || FOG_DIST
varying vec4 v_ViewDir;
#endif
#if SOFTBLENDING
varying vec4 v_ScreenCoord;
#endif
#if VERTEXCOLOR
varying vec4 v_VertexColor;
#elif LIGHTING
varying vec3 v_LightAmbientColor;
#endif
#if REFLECTION
uniform vec3 g_Screen;
uniform sampler2D g_Texture3; // {"hidden":true,"default":"_rt_MipMappedFrameBuffer"}
uniform float g_Reflectivity; // {"material":"reflectivity","default":1,"range":[0,1]}
uniform float g_Texture3MipMapInfo;
#endif
#if REFLECTION || SCENESSAO
varying vec3 v_ScreenPos;
#endif
#if MATERIALFOG
uniform vec4 u_MaterialFogColor; // {"material":"materialfogcolor","default":"0 0 0 0"}
uniform vec4 u_MaterialFogParams; // {"material":"materialfogparams","default":"0 0 0 1"}
// x and y: the fog at the near and far distance (z and w); between them it rises evenly
vec3 ApplyMaterialFog(in vec3 tint, in float eyeDist) {
  vec4 p = u_MaterialFogParams;
  float fog = p.x == p.y ? p.y : p.x + clamp((eyeDist - p.z) / (p.w - p.z), 0.0, 1.0) * clamp(p.y - p.x, 0.0, 1.0);
#if NATIVEBLENDPREP == 1
  vec3 hazeTint = vec3(0.0);
#else
  vec3 hazeTint = u_MaterialFogColor.rgb;
#endif
  return mix(tint, hazeTint, clamp(fog * u_MaterialFogColor.a, 0.0, 1.0));
}
#endif
#include "common_scene_ssao.h"

void main() {
  vec4 surf = texSample2D(g_Texture0, v_TexCoord);
#if VERTEXCOLOR
  surf.a *= v_VertexColor.a;
#endif
#if TINTMASKALPHA
  // alpha says where the tint goes: there the colour becomes its brightest channel, tinted
  surf.rgb = mix(surf.rgb, vec3(max(surf.x, max(surf.y, surf.z))) * g_TintColor, surf.a);
  surf.a = 1.0;
#else
  surf.rgb *= g_TintColor;
#endif
  surf.a *= g_TintAlpha;
  float metallic = g_Metallic, roughness = g_Roughness;
#if PBRMASKS
  vec4 masks = texSample2D(g_Texture2, v_TexCoord);
#endif
#if METALLIC_MAP
  metallic = masks.x;
#endif
#if ROUGHNESS_MAP
  roughness = masks.y;
#endif
  vec3 f0 = mix(vec3(0.04), surf.rgb, metallic);
#if LIGHTING || REFLECTION || MATERIALFOG || FOG_HEIGHT || FOG_DIST
  float eyeDist = length(v_ViewDir.xyz);
#endif
#if LIGHTING || REFLECTION
  vec3 view = v_ViewDir.xyz / eyeDist;
#if NORMALMAP
  vec3 nrm = mul(DecompressNormal(texSample2D(g_Texture1, v_TexCoord)), mat3(v_Tangent, v_Bitangent, v_WorldNormal));
#else
  vec3 nrm = normalize(v_WorldNormal);
#endif
#endif
  vec3 litSum = vec3(0.0);
#if VERTEXCOLOR
  vec3 amb = v_VertexColor.rgb * surf.rgb;
#elif LIGHTING
  vec3 amb = v_LightAmbientColor * surf.rgb;
#else
  vec3 amb = surf.rgb;
#endif
#if LIGHTING
  litSum = PerformLighting_V1(v_WorldPos, surf.rgb, nrm, view, vec3(1.0), f0, roughness, metallic);
#endif
#if EMISSIVE_MAP
  litSum = max(litSum, g_EmissiveColor * surf.rgb * (masks.a * g_EmissiveBrightness));
#endif
  surf.rgb = CombineLighting(litSum, amb);
#if REFLECTION
  // the screen behind, read off along the normal as seen on the screen; faded out past the frame's
  // edge
  float shine = g_Reflectivity;
#if REFLECTION_MAP
  shine *= masks.z;
#endif
  vec2 scrUv = ClipSpaceToScreenSpace(v_ScreenPos);
  float facing = abs(dot(nrm, view));
  vec3 onScreen = normalize(mul(nrm, mat3(g_ViewProjectionMatrix))) * vec3(1.0, -1.0, 1.0);
  scrUv += onScreen.xy * vec2(0.15, 0.15 * g_Screen.z) * pow(facing, 4.0) * 10.0;
  float inside = smoothstep(1.3, 1.0, scrUv.x) * smoothstep(-0.3, 0.0, scrUv.x) * smoothstep(1.3, 1.0, scrUv.y) * smoothstep(-0.3, 0.0, scrUv.y);
  vec3 reflection = texSample2DLod(g_Texture3, scrUv, roughness * g_Texture3MipMapInfo).rgb * inside * (1.0 - facing) * shine;
  surf.rgb += clamp(pow(max(vec3(0.001), reflection), vec3(2.0 - metallic)), 0.0, 1.0);
#endif
#if HDR
  surf.rgb *= g_Brightness;
#if (LIGHTING || REFLECTION) && EMISSIVE_MAP
  surf.rgb += g_EmissiveColor * surf.rgb * max(0.0, masks.a * (g_EmissiveBrightness - 1.0));
#endif
#endif
#if SCENESSAO && LIGHTING
  surf.rgb -= SceneAmbientLightLoss(v_ScreenPos, litSum, amb, g_Brightness);
#endif
#if MATERIALFOG
  surf.rgb = ApplyMaterialFog(surf.rgb, eyeDist);
#elif FOG_HEIGHT || FOG_DIST
  vec2 fog = CalculateFogPixelState(eyeDist, v_ViewDir.w);
  surf.rgb = ApplyFog(surf.rgb, fog);
#if NATIVEBLENDPREP == 1
  surf.a = ApplyFogAlpha(surf.a, fog);
#endif
#endif
#if SOFTBLENDING
  surf.a *= ComputeSoftBlend(v_ScreenCoord);
#endif
  gl_FragColor = surf;
#if NATIVEBLENDPREP == 2
  gl_FragColor.a = clamp((gl_FragColor.a - 0.5) / max(fwidth(gl_FragColor.a), 0.0001) + 0.5, 0.0, 1.0);
  if (gl_FragColor.a < 0.5) discard;
#endif
  PrepareNativeBlending(gl_FragColor);
}
`;

// The older model shaders (generic, generic2): four lights given by place, colour and reach,
// Blinn-Phong highlights (common_fragment.h's ComputeLightSpecular), sky-to-ground ambient, and a
// faint copy of the screen as reflection. With a normal map the light directions turn into the
// surface's own axes in the vertex half. generic adds a light map (second UV set); generic2 always
// tints, brightens in HDR, and with VERSION normalises its axes. two: generic2.
const baseOldModel = two => ({
  vert: `
#include "common_vertex.h"
uniform mat4 g_ModelMatrix;
uniform mat4 g_ViewProjectionMatrix;
uniform vec3 g_EyePosition;
uniform vec3 g_LightsPosition[4];
uniform vec3 g_LightAmbientColor;
uniform vec3 g_LightSkylightColor;
attribute vec3 a_Position;
attribute vec3 a_Normal;
${two ? 'attribute vec2 a_TexCoord;\nvarying vec2 v_TexCoord;' : `#if LIGHTMAP
attribute vec4 a_TexCoordVec4;
varying vec4 v_TexCoord;
#define WL_UV a_TexCoordVec4
#else
attribute vec2 a_TexCoord;
varying vec2 v_TexCoord;
#define WL_UV a_TexCoord
#endif`}
#if NORMALMAP
attribute vec4 a_Tangent4;
#else
varying vec3 v_Normal;
#endif
varying vec3 v_ViewDir;
// lights 0 to 2 in xyz; light 3 spread over the three w
varying vec4 v_Light0DirectionL3X;
varying vec4 v_Light1DirectionL3Y;
varying vec4 v_Light2DirectionL3Z;
#if REFLECTION
varying vec3 v_ScreenPos;
#endif
varying vec3 v_LightAmbientColor;
void main() {
  vec4 placed = mul(vec4(a_Position, 1.0), g_ModelMatrix);
  gl_Position = mul(placed, g_ViewProjectionMatrix);
  vec3 nrm = normalize(mul(a_Normal, mat3(g_ModelMatrix)));
  v_TexCoord = ${two ? 'a_TexCoord' : 'WL_UV'};
#if REFLECTION
  v_ScreenPos = gl_Position.xyw;
#endif
  vec3 toEye = g_EyePosition - placed.xyz;
  vec3 l0 = g_LightsPosition[0] - placed.xyz, l1 = g_LightsPosition[1] - placed.xyz;
  vec3 l2 = g_LightsPosition[2] - placed.xyz, l3 = g_LightsPosition[3] - placed.xyz;
#if NORMALMAP
  mat3 axes = BuildTangentSpace(mat3(g_ModelMatrix), a_Normal, a_Tangent4);
${two ? `#ifdef VERSION
  axes = mat3(normalize(axes[0]), normalize(axes[1]), normalize(axes[2]));
#endif
` : ''}  // into the surface's own axes
  l0 = mul(axes, l0); l1 = mul(axes, l1); l2 = mul(axes, l2); l3 = mul(axes, l3);
  toEye = mul(axes, toEye);
#else
  v_Normal = nrm;
#endif
  v_ViewDir = toEye;
  v_Light0DirectionL3X = vec4(l0, l3.x);
  v_Light1DirectionL3Y = vec4(l1, l3.y);
  v_Light2DirectionL3Z = vec4(l2, l3.z);
  v_LightAmbientColor = mix(g_LightSkylightColor, g_LightAmbientColor, dot(nrm, vec3(0.0, 1.0, 0.0)) * 0.5 + 0.5);
}
`,
  frag: `
#include "common_fragment.h"
uniform vec4 g_LightsColorRadius[4];
uniform float g_Metallic; // {"material":"Metal","default":0,"range":[0,1]}
uniform float g_Roughness; // {"material":"Rough","default":0,"range":[0,1]}
uniform float g_Light; // {"material":"Light","default":0,"range":[0,1]}
${two ? `uniform float g_Brightness; // {"material":"Brigtness","default":1,"range":[0,10]}
uniform vec3 g_TintColor; // {"material":"Color","type":"color","default":"1 1 1"}
uniform float g_TintAlpha; // {"material":"Alpha","default":1,"range":[0,1]}
uniform sampler2D g_Texture0; // {"default":"util/white"}
uniform sampler2D g_Texture1; // {"format":"normalmap","formatcombo":true,"combo":"NORMALMAP"}
uniform sampler2D g_Texture2; // {"default":"_rt_Reflection","hidden":true}
#define WL_NORMALS g_Texture1
#define WL_REFLECTION g_Texture2
varying vec2 v_TexCoord;` : `#if DIFFUSETINT
uniform vec3 g_TintColor; // {"material":"Color","type":"color","default":"1 1 1"}
uniform float g_TintAlpha; // {"material":"Alpha","default":0,"range":[0,1]}
#endif
uniform sampler2D g_Texture0;
// the textures after the albedo: normal map if any, then light map if any; reflection in 3
#if NORMALMAP
uniform sampler2D g_Texture1;
#define WL_NORMALS g_Texture1
#if LIGHTMAP
uniform sampler2D g_Texture2;
#define WL_LIGHTMAP g_Texture2
#endif
#elif LIGHTMAP
uniform sampler2D g_Texture1;
#define WL_LIGHTMAP g_Texture1
#endif
#if REFLECTION
uniform sampler2D g_Texture3;
#define WL_REFLECTION g_Texture3
#endif
#if LIGHTMAP
varying vec4 v_TexCoord;
#else
varying vec2 v_TexCoord;
#endif`}
#if !NORMALMAP
varying vec3 v_Normal;
#endif
#if REFLECTION
varying vec3 v_ScreenPos;
uniform vec2 g_TexelSizeHalf;
#endif
varying vec3 v_ViewDir;
varying vec4 v_Light0DirectionL3X;
varying vec4 v_Light1DirectionL3Y;
varying vec4 v_Light2DirectionL3Z;
varying vec3 v_LightAmbientColor;
void main() {
  vec4 surf = texSample2D(g_Texture0, v_TexCoord.xy);
  vec3 spec = vec3(0.0);
${two ? '' : '#if DIFFUSETINT\n'}  surf.rgb *= g_TintColor;
  surf.a *= g_TintAlpha;
${two ? '' : '#endif\n'}#if DETAILINALPHA
  // alpha holds a detail pattern, three times as fine
  surf.rgb *= texSample2D(g_Texture0, v_TexCoord.xy * 3.0).a * 2.0;
#endif
  vec3 view = normalize(v_ViewDir);
  float power = ComputeMaterialSpecularPower(g_Roughness, g_Metallic), strength = ComputeMaterialSpecularStrength(g_Roughness, g_Metallic);
#if NORMALMAP
  vec3 nrm = DecompressNormal(texSample2D(WL_NORMALS, v_TexCoord.xy));
#else
  vec3 nrm = normalize(v_Normal);
#endif
  vec3 litSum = ComputeLightSpecular(nrm, v_Light0DirectionL3X.xyz, g_LightsColorRadius[0].rgb, g_LightsColorRadius[0].w, view, power, strength, g_Light, g_Metallic, spec);
${two ? '' : `#if LIGHTMAP
  // the light map darkens the first light only (and its highlight)
  vec3 baked = texSample2D(WL_LIGHTMAP, v_TexCoord.zw).rgb;
  litSum *= baked;
  spec *= baked;
#endif
`}  litSum += ComputeLightSpecular(nrm, v_Light1DirectionL3Y.xyz, g_LightsColorRadius[1].rgb, g_LightsColorRadius[1].w, view, power, strength, g_Light, g_Metallic, spec);
  litSum += ComputeLightSpecular(nrm, v_Light2DirectionL3Z.xyz, g_LightsColorRadius[2].rgb, g_LightsColorRadius[2].w, view, power, strength, g_Light, g_Metallic, spec);
  litSum += ComputeLightSpecular(nrm, vec3(v_Light0DirectionL3X.w, v_Light1DirectionL3Y.w, v_Light2DirectionL3Z.w), g_LightsColorRadius[3].rgb, g_LightsColorRadius[3].w, view, power, strength, g_Light, g_Metallic, spec);
  litSum += v_LightAmbientColor;
  surf.rgb = surf.rgb * litSum + spec;
#if REFLECTION
  vec2 scrUv = v_ScreenPos.xy / v_ScreenPos.z * 0.5 + 0.5;
  surf.rgb += texSample2D(WL_REFLECTION, scrUv + nrm.xy * 0.01).rgb * 0.35;
#endif
${two ? '#if HDR\n  surf.rgb *= g_Brightness;\n#endif\n' : ''}  gl_FragColor = surf;
}
`,
});
for (const [name, two] of [['generic', false], ['generic2', true]]) {
  const s = baseOldModel(two);
  BASE_FILES[`shaders/${name}.vert`] = s.vert;
  BASE_FILES[`shaders/${name}.frag`] = s.frag;
}

// The first picture shader: a picture scrolled over time (speed as the square of the setting, keeping
// its sign), optionally times a second scrolled picture (MULTI), then brightness, opacity and a power
// curve.
BASE_FILES['shaders/genericimage.vert'] = `
#include "common_vertex.h"
uniform mat4 g_ModelViewProjectionMatrix;
uniform float g_Time;
uniform vec4 g_Texture0Rotation;
uniform vec2 g_Texture0Translation;
uniform float g_ScrollX; // {"material":"Scroll 1 X","default":0,"range":[-2,2]}
uniform float g_ScrollY; // {"material":"Scroll 1 Y","default":0,"range":[-2,2]}
attribute vec3 a_Position;
attribute vec2 a_TexCoord;
varying vec2 v_TexCoord;
#if MULTI
uniform float g_Scroll2X; // {"material":"Scroll 2 X","default":0,"range":[-2,2]}
uniform float g_Scroll2Y; // {"material":"Scroll 2 Y","default":0,"range":[-2,2]}
varying vec2 v_TexCoord2;
#endif
vec2 wl_speed(vec2 s) { return sign(s) * pow(s, vec2(2.0)); }
void main() {
  gl_Position = mul(vec4(a_Position, 1.0), g_ModelViewProjectionMatrix);
#if SPRITESHEET
  v_TexCoord = g_Texture0Translation + a_TexCoord.x * g_Texture0Rotation.xy + a_TexCoord.y * g_Texture0Rotation.zw;
#else
  v_TexCoord = a_TexCoord + g_Time * wl_speed(vec2(g_ScrollX, g_ScrollY));
#endif
#if MULTI
  v_TexCoord2 = a_TexCoord + g_Time * wl_speed(vec2(g_Scroll2X, g_Scroll2Y));
#endif
}
`;
BASE_FILES['shaders/genericimage.frag'] = `
#include "common_fragment.h"
uniform sampler2D g_Texture0;
uniform float g_Brightness; // {"material":"Bright","default":1,"range":[0,2]}
uniform float g_UserAlpha; // {"material":"Alpha","default":1,"range":[0,1]}
uniform float g_Power; // {"material":"Power","default":1,"range":[0,6]}
varying vec2 v_TexCoord;
#if MULTI
uniform sampler2D g_Texture1;
varying vec2 v_TexCoord2;
#endif
void main() {
  vec4 surf = texSample2D(g_Texture0, v_TexCoord);
#if MULTI
  surf *= texSample2D(g_Texture1, v_TexCoord2);
#endif
  surf.rgb *= g_Brightness;
  surf.a *= g_UserAlpha;
  surf.rgb = pow(surf.rgb, vec3(g_Power));
  gl_FragColor = surf;
}
`;

// ---- HDR glow ------------------------------------------------------------------------------------
// In floating-point scenes the glow is a chain of half-size copies: the first keeps what is brighter
// than the threshold (a soft knee below it), each next one is the average of four reads on the
// diagonals (RenderVar0), and on the way back up each copy is added onto the larger one (times
// scatter; the two smallest with a smoother, bicubic read). Then the glow goes onto the frame, with
// the frame turned from sRGB to linear light unless LINEAR.
{
  const quad = BASE_FILES['shaders/combine.vert'];
  const pass = (shader, extra) => JSON.stringify({ passes: [{ shader, cullmode: 'nocull', depthtest: 'disabled', depthwrite: 'disabled', ...extra }] });
  Object.assign(BASE_FILES, {
    'shaders/hdr_downsample.vert': quad,
    'shaders/hdr_downsample.frag': `
uniform sampler2D g_Texture0;
uniform vec4 g_RenderVar0; // the read offsets: +x +y, -x -y
varying vec2 v_TexCoord;
#if BICUBIC
// the four B-spline weights for a texel's fraction
vec4 wl_cubic(float v) {
  vec4 n = vec4(1.0, 2.0, 3.0, 4.0) - v, s = n * n * n;
  float x = s.x, y = s.y - 4.0 * s.x, z = s.z - 4.0 * s.y + 6.0 * s.x;
  return vec4(x, y, z, 6.0 - x - y - z) * (1.0 / 6.0);
}
// a bicubic read made of four filtered reads (the texture's size from the offsets: they are half a
// texel of it)
vec4 wl_bicubic(vec2 uv) {
  vec2 size = 0.5 / g_RenderVar0.xy, inv = g_RenderVar0.xy / 0.5;
  uv = uv * size - 0.5;
  vec2 f = fract(uv);
  uv -= f;
  vec4 cx = wl_cubic(f.x), cy = wl_cubic(f.y);
  vec4 c = uv.xxyy + vec2(-0.5, 1.5).xyxy;
  vec4 s = vec4(cx.xz + cx.yw, cy.xz + cy.yw);
  vec4 at = (c + vec4(cx.yw, cy.yw) / s) * inv.xxyy;
  float sx = s.x / (s.x + s.y), sy = s.z / (s.z + s.w);
  return mix(mix(texSample2D(g_Texture0, at.yw), texSample2D(g_Texture0, at.xw), sx),
             mix(texSample2D(g_Texture0, at.yz), texSample2D(g_Texture0, at.xz), sx), sy);
}
#define WL_READ(uv) wl_bicubic(uv)
#else
#define WL_READ(uv) texSample2D(g_Texture0, uv)
#endif
#if BLOOM
uniform float g_BloomStrength; // {"material":"bloomstrength","default":2}
uniform vec4 g_BloomBlendParams; // {"material":"blend","default":"1 1 0 1"}
uniform vec3 g_BloomTint; // {"material":"bloomtint","default":"1 1 1"}
#endif
#if UPSAMPLE
uniform float g_BloomScatter; // {"material":"scatter","default":1}
#endif
void main() {
  vec4 o = g_RenderVar0;
  vec3 c = WL_READ(v_TexCoord + o.xy).rgb + WL_READ(v_TexCoord + o.zy).rgb + WL_READ(v_TexCoord + o.xw).rgb + WL_READ(v_TexCoord + o.zw).rgb;
#if UPSAMPLE
  c *= 0.25 * g_BloomScatter;
#else
  c *= 0.25;
#endif
#if BLOOM
  // BlendParams: threshold, where the knee starts, its width, its curve
  c = max(vec3(0.0), c);
  float bright = max(c.r, max(c.g, c.b));
  float knee = clamp(bright - g_BloomBlendParams.y, 0.0, g_BloomBlendParams.z);
  knee = knee * knee * g_BloomBlendParams.w;
  c *= max(knee, bright - g_BloomBlendParams.x) / max(bright, 0.00001) * g_BloomStrength * g_BloomTint;
#endif
  gl_FragColor = vec4(c, 1.0);
}
`,
    'shaders/combine_hdr.vert': quad,
    'shaders/combine_hdr.frag': `
uniform sampler2D g_Texture0;
uniform sampler2D g_Texture1;
uniform vec2 g_TexelSize;
uniform vec4 g_RenderVar0; // x brightness; y extra brightness of the brightest parts on HDR screens
varying vec2 v_TexCoord;
// sRGB to linear light, exactly
vec3 wl_linear(vec3 v) {
  vec3 c = step(0.04045, v);
  return c * pow((v + 0.055) / 1.055, vec3(2.4)) + (1.0 - c) * (v / 12.92);
}
void main() {
  vec3 frame = texSample2D(g_Texture0, v_TexCoord).rgb;
  vec2 t = g_TexelSize;
  vec3 glow = (texSample2D(g_Texture1, v_TexCoord + t).rgb + texSample2D(g_Texture1, v_TexCoord - t).rgb
             + texSample2D(g_Texture1, v_TexCoord + vec2(t.x, -t.y)).rgb + texSample2D(g_Texture1, v_TexCoord + vec2(-t.x, t.y)).rgb) * 0.25;
#if DISPLAYHDR == 1
  frame = clamp(frame, 0.0, 1.0) + glow;
  float lift = g_RenderVar0.y * smoothstep(1.0, 5.0, dot(vec3(0.299, 0.587, 0.114), frame)) + g_RenderVar0.x;
  gl_FragColor = vec4(wl_linear(max(vec3(0.0), frame)) * lift, 1.0);
#else
#if COMBINEDBG == 1
  // the glow alone in the top right quarter
  frame = mix(frame + glow, glow, step(0.5, v_TexCoord.x) * step(v_TexCoord.y, 0.5));
#else
  frame += glow;
#endif
#if LINEAR == 1
  gl_FragColor = vec4(clamp(frame, 0.0, 1.0), 1.0);
#else
  gl_FragColor = vec4(clamp(wl_linear(frame), 0.0, 1.0) * g_RenderVar0.x, 1.0);
#endif
#endif
}
`,
    'materials/util/hdr_downsample.json': pass('hdr_downsample'),
    'materials/util/hdr_downsample_bloom.json': pass('hdr_downsample', { combos: { BLOOM: 1 } }),
    'materials/util/hdr_upsample.json': pass('hdr_downsample', { blending: 'additive', combos: { UPSAMPLE: 1 } }),
    'materials/util/hdr_upsample_cubic.json': pass('hdr_downsample', { blending: 'additive', combos: { UPSAMPLE: 1, BICUBIC: 1 } }),
    'materials/util/combine_hdr_upsample.json': pass('combine_hdr', { textures: ['_rt_FullFrameBuffer'] }),
    'materials/util/combine_hdr_upsample_linear.json': pass('combine_hdr', { textures: ['_rt_FullFrameBuffer'], combos: { LINEAR: 1 } }),
  });
}

// The ready-made glow material: genericparticle with particle/halo, added on (halo) or laid over
// (halo_translucent).
for (const [name, blending] of [['halo', 'additive'], ['halo_translucent', 'translucent']])
  BASE_FILES[`materials/particle/${name}.json`] = JSON.stringify({ passes: [{ shader: 'genericparticle', depthtest: 'disabled', depthwrite: 'disabled', blending, cullmode: 'nocull', textures: ['particle/halo'] }] });
