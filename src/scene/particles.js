'use strict';
// Wallpaper Engine particle systems for the scene player (player.js, which loads after this file and
// whose helpers this one uses at run time: val/vec/num/bool, material, draw, missing, report, time).
//
// Particles are simulated here on the CPU and drawn with the scene's own particle shaders
// (genericparticle, genericropeparticle) through their path for machines without geometry shaders:
// four corners per particle, or per trail segment.
//
// What each part does comes from Wallpaper Engine's public docs (docs.wallpaperengine.io, scene >
// particles: emitter, initializer, operator, renderer, control point, children) and, for the parts
// the docs don't explain, from reading its program (docs/FINDINGS.md; the maths here is our own
// code). The JSON names come from the files. The files leave out values that equal the default; the
// defaults below are the ones Wallpaper Engine fills in for a 2D scene (FINDINGS.md, "Wallpaper
// Engine particle defaults"). It keeps a second set for 3D scenes (sizes near 1 instead of in pixels).

const TAU = Math.PI * 2;
// Periodic emission (on 2..3 s, off 1..2 s) is used only when the emitter's flags have 4.
const EMITTER = { rate: 10, origin: '0 0 0', directions: '1 1 0', sign: '0 0 0', speedmin: 0, speedmax: 0, instantaneous: 0,
  duration: 0, delay: 0, controlpoint: 0, flags: 0, minperiodicduration: 2, maxperiodicduration: 3, minperiodicdelay: 1, maxperiodicdelay: 2 };
const COLLISION = { collisionbehavior: 'bounce', bouncefactor: 0.5, flags: 0, controlpoint: 0 };
const REMAP = { operation: 'multiply', input: 'lifetimefraction', output: 'size', inputcomponent: 'all', outputcomponent: 'all',
  inputrangemin: 0, inputrangemax: 1, outputrangemin: 0, outputrangemax: 1, inputcontrolpoint0: 0, inputcontrolpoint1: 1,
  outputcontrolpoint0: 0, outputcontrolpoint1: 1, transformfunction: 'none', transforminputscale: 2, transformoctaves: 3, flags: 0 };
const DEFAULTS = {
  sphererandom: { ...EMITTER, distancemin: 0, distancemax: 256 },
  boxrandom: { ...EMITTER, distancemin: '0 0 0', distancemax: '256 256 0' },
  layerimage: { ...EMITTER, offsetmin: '0 0 0', offsetmax: '0 0 0', flags: 0 },
  lifetimerandom: { min: 0, max: 1, exponent: 1 },
  sizerandom: { min: 5, max: 50, exponent: 1 },
  colorrandom: { min: '0 0 0', max: '255 255 255', exponent: 1 },
  alpharandom: { min: 0.05, max: 1, exponent: 1 },
  velocityrandom: { min: '-32 -32 0', max: '32 32 0', exponent: 1 },
  rotationrandom: { min: '0 0 0', max: '0 0 6.28318530717959', exponent: 1 },
  angularvelocityrandom: { min: '0 0 -5', max: '0 0 5', exponent: 1 },
  turbulentvelocityrandom: { speedmin: 100, speedmax: 250, phasemin: 0, phasemax: 0.1, timescale: 1, scale: 1, offset: 0, forward: '0 1 0', right: '0 0 1' },
  positionoffsetrandom: { directions: '1 1 0', sign: '0 0 0', scale: 0.001, distance: 100, timescale: 1, octaves: 6 },
  // Wallpaper Engine also fills in huesteps 6; what it does with it isn't known yet, so it isn't set here.
  hsvcolorrandom: { huemin: 0, huemax: 1, huesteps: 6, saturationmin: 0.5, saturationmax: 1, valuemin: 0.5, valuemax: 1 },
  movement: { gravity: '0 0 0', drag: 0 },
  angularmovement: { force: '0 0 0', drag: 0 },
  alphafade: { fadeintime: 0.5, fadeouttime: 0.5 },
  sizechange: { startvalue: 1, endvalue: 0, starttime: 0, endtime: 1 },
  alphachange: { startvalue: 1, endvalue: 0, starttime: 0, endtime: 1 },
  colorchange: { startvalue: '1 1 1', endvalue: '0 0 0', starttime: 0, endtime: 1 },
  oscillatealpha: { frequencymin: 1, frequencymax: 10, scalemin: 0, scalemax: 1, phasemin: 0, phasemax: TAU },
  oscillatesize: { frequencymin: 1, frequencymax: 10, scalemin: 0.8, scalemax: 1.2, phasemin: 0, phasemax: TAU },
  oscillateposition: { mask: '1 1 0', frequencymin: 1, frequencymax: 5, scalemin: 0, scalemax: 10, phasemin: 0, phasemax: TAU },
  turbulence: { timescale: 20, mask: '1 1 0', scale: 0.01, speedmin: 500, speedmax: 1000, phasemin: 0, phasemax: 0 },
  vortex: { offset: '0 0 0', axis: '0 0 1', flags: 0, distanceinner: 500, distanceouter: 650, speedinner: 2500, speedouter: 0, controlpoint: 0 },
  controlpointattract: { offset: '0 0 0', scale: 512, threshold: 512, deletethreshold: 15, controlpoint: 0 },
  capvelocity: { maxspeed: 100 },
  boids: { separationthreshold: 20, neighborthreshold: 50, maxspeed: 500, separationfactor: 15, alignmentfactor: 1, cohesionfactor: 2, flags: 1 },
  collisionplane: { ...COLLISION, plane: '0 1 0', distance: -150 },
  collisionsphere: { ...COLLISION, origin: '0 -200 0', radius: 50 },
  collisionquad: { ...COLLISION, origin: '0 -150 0', plane: '0 1 0', forward: '0 0 1', size: '200 200' },
  collisionbounds: { ...COLLISION },
  collisionbox: { ...COLLISION },
  collisionmodel: { ...COLLISION },
  reducemovementnearcontrolpoint: { distanceinner: 100, distanceouter: 350, reductioninner: 100, reductionouter: 0, controlpoint: 0 },
  maintaindistancetocontrolpoint: { distance: 200, variablestrength: 0, controlpoint: 0 },
  maintaindistancebetweencontrolpoints: { controlpointstart: 0, controlpointend: 1 },
  vortex_v2: { axis: '0 0 1', flags: 0, distanceinner: 500, distanceouter: 650, speedinner: 2500, speedouter: 0, centerforce: 1, controlpoint: 0,
    ringradius: 300, ringwidth: 50, ringpulldistance: 50, ringpullforce: 10 },
  remapvalue: REMAP,
  remapinitialvalue: REMAP,
  inheritvaluefromevent: { input: 'setcoloropacity' },
  inheritinitialvaluefromevent: { input: 'setcolor' },
  mapsequencearoundcontrolpoint: { count: 32, bounds: '0 1', limitbehavior: 'repeat', controlpoint: 0, speedmin: '0 0 0', speedmax: '0 0 0', axis: '0 0 1' },
  mapsequencebetweencontrolpoints: { count: 32, bounds: '0 1', limitbehavior: 'repeat', controlpointstart: 0, controlpointend: 1, flags: 0,
    arcamount: 0.3, arcdirection: '0 1 0', sizereductionamount: 0.9 },
  sprite: {},
  spritetrail: { length: 0.05, maxlength: 10, minlength: 0 },
  rope: { subdivision: 4, uvscale: 1 },
  ropetrail: { length: 1, segments: 4, subdivision: 1, uvscale: 1 },
};
const comp = c => ({ ...(DEFAULTS[c.name] || {}), ...c });

// ---- numbers -----------------------------------------------------------------------------------

const RUN_SEED = +(new URLSearchParams(location.search).get('seed') || 0) | 0;
function rng(seed) {                                    // mulberry32: the same particles on every run
  let a = seed >>> 0;
  return () => {
    a = (a + 0x6D2B79F5) >>> 0;
    let t = a;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}
function hash(a, b, c) {                                // 0..1 from three integers
  let h = Math.imul(a | 0, 374761393) + Math.imul(b | 0, 668265263) + Math.imul(c | 0, 1274126177);
  h = Math.imul(h ^ (h >>> 13), 1103515245);
  return ((h ^ (h >>> 16)) >>> 0) / 4294967296;
}
// Turbulence and gusts use the textbook simplex noise (Perlin's permutation table, 12 edge gradients
// in 3D, falloff 0.6 and a factor 32; 1D with falloff 1 and a factor 0.395), read from WE's program
// (FINDINGS.md, "Particle turbulence and gusts"). Results are about -1..1.
const PERM = new Uint8Array(512);
PERM.set([
  151, 160, 137, 91, 90, 15, 131, 13, 201, 95, 96, 53, 194, 233, 7, 225, 140, 36, 103, 30, 69, 142, 8, 99, 37, 240, 21, 10, 23, 190, 6, 148,
  247, 120, 234, 75, 0, 26, 197, 62, 94, 252, 219, 203, 117, 35, 11, 32, 57, 177, 33, 88, 237, 149, 56, 87, 174, 20, 125, 136, 171, 168, 68, 175,
  74, 165, 71, 134, 139, 48, 27, 166, 77, 146, 158, 231, 83, 111, 229, 122, 60, 211, 133, 230, 220, 105, 92, 41, 55, 46, 245, 40, 244, 102, 143, 54,
  65, 25, 63, 161, 1, 216, 80, 73, 209, 76, 132, 187, 208, 89, 18, 169, 200, 196, 135, 130, 116, 188, 159, 86, 164, 100, 109, 198, 173, 186, 3, 64,
  52, 217, 226, 250, 124, 123, 5, 202, 38, 147, 118, 126, 255, 82, 85, 212, 207, 206, 59, 227, 47, 16, 58, 17, 182, 189, 28, 42, 223, 183, 170, 213,
  119, 248, 152, 2, 44, 154, 163, 70, 221, 153, 101, 155, 167, 43, 172, 9, 129, 22, 39, 253, 19, 98, 108, 110, 79, 113, 224, 232, 178, 185, 112, 104,
  218, 246, 97, 228, 251, 34, 242, 193, 238, 210, 144, 12, 191, 179, 162, 241, 81, 51, 145, 235, 249, 14, 239, 107, 49, 192, 214, 31, 181, 199, 106, 157,
  184, 84, 204, 176, 115, 121, 50, 45, 127, 4, 150, 254, 138, 236, 205, 93, 222, 114, 67, 29, 24, 72, 243, 141, 128, 195, 78, 66, 215, 61, 156, 180
]);
PERM.copyWithin(256, 0, 256);
const GRAD3 = [1, 1, 0, -1, 1, 0, 1, -1, 0, -1, -1, 0, 1, 0, 1, -1, 0, 1, 1, 0, -1, -1, 0, -1, 0, 1, 1, 0, -1, 1, 0, 1, -1, 0, -1, -1];
const EDGE = PERM.map(v => (v % 12) * 3);              // where a corner's gradient starts in GRAD3
function corner3(h, dx, dy, dz) {
  const q = 0.6 - dx * dx - dy * dy - dz * dz;
  if (q < 0) return 0;
  const g = EDGE[h];
  return q * q * q * q * (GRAD3[g] * dx + GRAD3[g + 1] * dy + GRAD3[g + 2] * dz);
}
function simplex3(x, y, z) {
  const s = (x + y + z) / 3, i = Math.floor(x + s), j = Math.floor(y + s), k = Math.floor(z + s);
  const t = (i + j + k) / 6, x0 = x - (i - t), y0 = y - (j - t), z0 = z - (k - t);
  let i1, j1, k1, i2, j2, k2;                           // which simplex the point is in
  if (x0 >= y0) {
    if (y0 >= z0) { i1 = 1; j1 = 0; k1 = 0; i2 = 1; j2 = 1; k2 = 0; }
    else if (x0 >= z0) { i1 = 1; j1 = 0; k1 = 0; i2 = 1; j2 = 0; k2 = 1; }
    else { i1 = 0; j1 = 0; k1 = 1; i2 = 1; j2 = 0; k2 = 1; }
  } else if (y0 < z0) { i1 = 0; j1 = 0; k1 = 1; i2 = 0; j2 = 1; k2 = 1; }
  else if (x0 < z0) { i1 = 0; j1 = 1; k1 = 0; i2 = 0; j2 = 1; k2 = 1; }
  else { i1 = 0; j1 = 1; k1 = 0; i2 = 1; j2 = 1; k2 = 0; }
  const ii = i & 255, jj = j & 255, kk = k & 255;
  return 32 * (corner3(ii + PERM[jj + PERM[kk]], x0, y0, z0) +
    corner3(ii + i1 + PERM[jj + j1 + PERM[kk + k1]], x0 - i1 + 1 / 6, y0 - j1 + 1 / 6, z0 - k1 + 1 / 6) +
    corner3(ii + i2 + PERM[jj + j2 + PERM[kk + k2]], x0 - i2 + 2 / 6, y0 - j2 + 2 / 6, z0 - k2 + 2 / 6) +
    corner3(ii + 1 + PERM[jj + 1 + PERM[kk + 1]], x0 - 0.5, y0 - 0.5, z0 - 0.5));
}
function simplex1(x) {
  const i = Math.floor(x), corner = (h, d) => {
    const q = 1 - d * d, g = ((h & 7) + 1) * (h & 8 ? -1 : 1);
    return q * q * q * q * g * d;
  };
  return 0.395 * (corner(PERM[i & 255], x - i) + corner(PERM[(i + 1) & 255], x - i - 1));
}
// Wallpaper Engine's own noise for "simplexnoise" and "fbmnoise" (FINDINGS.md, "Particle remap noise"):
// 2D simplex noise with an integer seed that picks the gradients. Result about -1..1.
const SKEW = (Math.sqrt(3) - 1) / 2, UNSKEW = (3 - Math.sqrt(3)) / 6, PRIME_X = 501125321, PRIME_Y = 1136930381;
function simplexCorner(h, x, y) {
  const t = 0.5 - x * x - y * y;
  if (t <= 0) return 0;
  h = Math.imul(h, 0x27D4EB2D); h ^= h >> 15;
  if (h & 1) x = -x;
  if (h & 2) y = -y;
  const g = h & 4 ? y * (1 + Math.SQRT2) + x : x * (1 + Math.SQRT2) + y;
  return g * t * t * t * t;
}
function simplex2(seed, x, y) {
  const s = (x + y) * SKEW, i = Math.floor(x + s), j = Math.floor(y + s), t = (i + j) * UNSKEW;
  const x0 = x - (i - t), y0 = y - (j - t), xi = Math.imul(i, PRIME_X), yj = Math.imul(j, PRIME_Y), right = y0 < x0;
  const c = 1 - 2 * UNSKEW;
  return 38.283687591552734 * (simplexCorner(xi ^ yj ^ seed, x0, y0) +
    simplexCorner((xi + (right ? PRIME_X : 0)) ^ (yj + (right ? 0 : PRIME_Y)) ^ seed, x0 - (right ? 1 : 0) + UNSKEW, y0 - (right ? 0 : 1) + UNSKEW) +
    simplexCorner((xi + PRIME_X) ^ (yj + PRIME_Y) ^ seed, x0 - c, y0 - c));
}
// Octaves: each one twice the frequency and half the strength, the seed one higher; the sum is scaled
// back to about -1..1.
function fbm2(seed, x, y, octaves) {
  let sum = 0, amp = 1, total = 0;
  for (let k = 0; k < octaves; k++, amp *= 0.5) total += amp;
  amp = 1 / total;
  for (let k = 0; k < Math.max(1, octaves); k++, amp *= 0.5, x *= 2, y *= 2) sum += simplex2((seed + k) | 0, x, y) * amp;
  return sum;
}
const f32 = new Float32Array(1), i32 = new Int32Array(f32.buffer);
const floatBits = x => { f32[0] = x; return i32[0]; };   // WE seeds the noise with a random float's bits
const bitsFloat = x => { i32[0] = x; return f32[0]; };

// The time of day as 0..1 from midnight (scripts' engine.timeOfDay and the remap input "timeofday").
function dayFraction() {
  const d = new Date();
  return (d.getHours() * 3600 + d.getMinutes() * 60 + d.getSeconds() + d.getMilliseconds() / 1000) / 86400;
}

const lerp = (a, b, t) => a + (b - a) * t;
const ranged = (lo, hi, r, e) => lerp(lo, hi, e && e !== 1 ? Math.pow(r, e) : r);
const ramp = (x, a, b) => b <= a ? (x >= a ? 1 : 0) : Math.min(1, Math.max(0, (x - a) / (b - a)));
const clamp01 = x => x < 0 ? 0 : x > 1 ? 1 : x;
function vecOf(x, def) { const v = vec(x, def); return [v[0] || 0, v[1] || 0, v[2] || 0]; }
// A vector setting that may be written as one number for all three parts.
function vec3(x, d) {
  const v = val(x);
  if (typeof v === 'string' && v.trim().indexOf(' ') < 0) return [+v, +v, +v];
  return vecOf(v, [d, d, d]);
}
// A setting that names one of a list (Wallpaper Engine stores the place in the list).
function pick(list, x, d) { const i = list.indexOf(String(val(x)).toLowerCase()); return i < 0 ? d : i; }
const dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const len = a => Math.hypot(a[0], a[1], a[2]);
const sub = (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
const cross = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
const unit = (a, d) => { const l = len(a); return l > 0 ? [a[0] / l, a[1] / l, a[2] / l] : d; };

// A per-particle random number for operator k, slot n: no storage, the same every frame.
const pr = (p, k, n) => hash(p.seed, k, n);

// How much of an operator applies at this point of a particle's life ("operator blending").
function blendWeight(c, f) {
  let w = 1;
  if (c.blendinstart != null || c.blendinend != null) w *= ramp(f, num(c.blendinstart, 0), num(c.blendinend, 0));
  if (c.blendoutstart != null || c.blendoutend != null) w *= 1 - ramp(f, num(c.blendoutstart, 1), num(c.blendoutend, 1));
  return w;
}

// WE runs an operator's blended version only when its blend times differ from the defaults by more than 0.01
// (read from WE's program); oscillate size behaves differently in that version.
function isBlended(c) {
  if (c.blended !== undefined) return c.blended;
  const is = num(c.blendinstart, 0), ie = num(c.blendinend, 0), os = num(c.blendoutstart, 1), oe = num(c.blendoutend, 1);
  const start = Math.min(is, ie - 0.0001), end = Math.max(oe, os + 0.0001);
  return (c.blended = (ie > 0.01 || os < 0.99) && (os - ie > 0.01 || ie - start > 0.01 || end - os > 0.01));
}

// Audio response of emitters, gusts, turbulence and vortices (read from WE's program): the loudest of
// the 16-band spectrum between the start and end bands (1 left, 2 right, 3 both averaged), placed
// between the bounds, smoothed (3t² - 2t³) and raised to the exponent. 1 when the setting is off.
function audioLevel(c, sys) {
  const mode = num(c.audioprocessingmode, 0);
  if (!mode || typeof audio === 'undefined') return 1;
  const s = audio.sets[16], b = vecOf(c.audioprocessingbounds, [0, 1]);
  let a = Math.min(num(c.audioprocessingfrequencystart, 0), 15), z = Math.min(num(c.audioprocessingfrequencyend, 15), 15), v = 0;
  if (z < a) [a, z] = [z, a];
  for (let i = a; i <= z; i++) v = Math.max(v, mode === 1 ? s.left[i] : mode === 2 ? s.right[i] : (s.left[i] + s.right[i]) * 0.5);
  const t = Math.min(Math.max((v - b[0]) / (b[1] - b[0]), 0), 1) || 0;
  return Math.min(Math.max(Math.pow((3 - 2 * t) * t * t, num(c.audioprocessingexponent, 2)), 0), 1);
}

// v turned by angle a (radians, counter-clockwise) around the axis.
function rotateAround(v, axis, a) {
  const k = unit(axis, [0, 0, 1]), c = Math.cos(a), s = Math.sin(a), d = dot(k, v) * (1 - c), x = cross(k, v);
  return [v[0] * c + x[0] * s + k[0] * d, v[1] * c + x[1] * s + k[1] * d, v[2] * c + x[2] * s + k[2] * d];
}

// v turned by a control point's angles a (radians): around x first, then y, then z, the order of an
// object's angles (models.js trs3). Checked against Wallpaper Engine with vortex v2 (FINDINGS.md).
function turnByAngles(v, a) {
  if (!a || !(a[0] || a[1] || a[2])) return v;
  return rotateAround(rotateAround(rotateAround(v, [1, 0, 0], a[0]), [0, 1, 0], a[1]), [0, 0, 1], a[2]);
}

// HSV to RGB as WE does it: hue × 6 wrapped to 0..6 picks the sector; anything else (a negative or
// invalid hue) gives grey.
// RGB to HSV as WE does it (0x1401D16B9): grey (or black) gives hue and saturation 0; hue 0..1.
function rgbToHsv(c) {
  const mx = Math.max(c[0], c[1], c[2]), d = mx - Math.min(c[0], c[1], c[2]);
  if (d < 1e-5 || mx <= 0) return [0, 0, mx];
  let h = c[0] >= mx ? (c[1] - c[2]) / d : c[1] >= mx ? (c[2] - c[0]) / d + 2 : (c[0] - c[1]) / d + 4;
  h /= 6; if (h < 0) h += 1;
  return [h, d / mx, mx];
}
// A colour moved in HSV by the difference between the set colour and a reference (the re-tint, WE 2.9
// 0x1401E764D): hue shifted and wrapped, saturation and value shifted and kept in 0..1. A grey end
// (saturation under 0.01) has no hue of its own and takes the set hue as it is (0x1401E77B1).
function retint(c, by, setHue) {
  const h = rgbToHsv(c), cl = x => Math.min(1, Math.max(0, x)), hh = h[1] < 0.01 ? setHue : h[0] + by[0];
  return hsvToRgb(hh - Math.floor(hh), cl(h[1] + by[1]), cl(h[2] + by[2]));
}

function hsvToRgb(h, s, v) {
  const hh = (h * 6) % 6, c = v * s, x = c * (1 - Math.abs((hh % 2) - 1)), m = v - c;
  const t = hh >= 0 && hh < 1 ? [c, x, 0] : hh >= 1 && hh < 2 ? [x, c, 0] : hh >= 2 && hh < 3 ? [0, c, x] :
    hh >= 3 && hh < 4 ? [0, x, c] : hh >= 4 && hh < 5 ? [x, 0, c] : hh >= 5 && hh < 6 ? [c, 0, x] : [0, 0, 0];
  return [t[0] + m, t[1] + m, t[2] + m];
}

// An oscillator's value: lowest scale plus the random share of the range, swung by a sine from 0 to 1.
function oscillateScale(c, p, lo, hi) {
  const r = p.rnd, fr = lerp(num(c.frequencymin, 1), num(c.frequencymax, 10), r);
  const s = 0.5 + 0.5 * Math.sin((lerp(num(c.phasemin, 0), num(c.phasemax, TAU), r) + p.age) * fr);
  const min = num(c.scalemin, lo);
  return min + (num(c.scalemax, hi) - min) * r * s;
}

// ---- loading -----------------------------------------------------------------------------------

const particleDefs = new Map();
async function particleDef(path) {
  if (!particleDefs.has(path)) particleDefs.set(path, (async () => {
    const j = await getJson(path);
    if (!j) { missing('particle system not found: ' + path); return null; }
    const def = {
      path, maxcount: num(j.maxcount, 100), starttime: num(j.starttime, 0),
      animation: val(j.animationmode) || 'sequence', sequence: num(j.sequencemultiplier, 1),
      world: !!(num(j.flags, 0) & 1),                  // "worldspace" (inferred: FINDINGS.md)
      // Whether the system says `hascolor`: without it (flag 0x200000, 0x1401DA068) a re-tinted particle is
      // also multiplied by the set colour (0x1401E71A3).
      hascolor: val(j.hascolor) === true,
      emitters: (j.emitter || []).map(comp), initializers: (j.initializer || []).map(comp),
      operators: (j.operator || []).map(comp), renderer: comp((j.renderer || [])[0] || { name: 'sprite' }),
      controlpoints: [], children: [], mat: null,
    };
    // A control point's "angles" in the particle file change nothing in Wallpaper Engine (checked: a vortex
    // with them set stays flat); only the scene's controlpointangle overrides turn it.
    for (const c of j.controlpoint || []) def.controlpoints[num(c.id, 0)] = { offset: vecOf(c.offset, [0, 0, 0]), pointer: bool(c.locktopointer, false) || !!(num(c.flags, 0) & 1) };
    for (const e of def.emitters) if (!/^(sphererandom|boxrandom|layerimage)$/.test(e.name)) missing('particle emitter: ' + e.name);
    for (const c of def.initializers) if (!INIT[c.name]) missing('particle initializer: ' + c.name);
    for (const c of def.operators) if (!OPS[c.name]) missing('particle operator: ' + c.name);
    // Every renderer in the list draws the same particles: Wallpaper Engine's particle reader makes
    // one renderer object per entry (the loop at 0x1401E5A7F). snow_3 in 2406282996 has a sprite and
    // a sprite trail. Each gets its own material, compiled for its kind.
    const renderers = (j.renderer && j.renderer.length ? j.renderer : [{ name: 'sprite' }]).map(comp);
    for (const r of renderers) if (!/^(sprite|spritetrail|rope|ropetrail)$/.test(r.name)) missing('particle renderer: ' + r.name);

    const m = await getJson(val(j.material));
    const pass = m && m.passes && m.passes[0];
    if (!pass) { missing('particle material: ' + j.material); return null; }
    def.depthTest = pass.depthtest !== 'disabled';              // used in 3D scenes, as for models
    def.depthWrite = writesDepth(pass.depthwrite, pass.blending || 'translucent');
    def.views = [];
    for (const r of renderers) {
      const view = await rendererView(r, pass, j, def);
      if (view) def.views.push(view);
    }
    if (!def.views.length) return null;
    Object.assign(def, def.views[0]);                            // renderer, rope, mat: the first one's
    for (const c of j.children || []) {
      const d = await particleDef(c.name);
      if (!d) continue;
      // A child that is scaled or turned is its own system in WE, with the matrix origin × angles × scale
      // (FINDINGS.md, "Particle child systems"): it gets a batch of its own.
      const origin = vecOf(c.origin, [0, 0, 0]), angles = vecOf(c.angles, [0, 0, 0]), scale = vecOf(c.scale, [1, 1, 1]);
      const turned = angles.some(a => a !== 0) || scale.some(x => x !== 1);
      def.children.push({
        def: turned ? { ...d } : d, type: val(c.type) || 'static', origin, maxcount: num(c.maxcount, 10),
        probability: num(c.probability, 1), m: turned ? trs3(origin, angles, scale) : null,
      });
    }
    return def;
  })());
  return particleDefs.get(path);
}

// One renderer's way of drawing a system: its kind, and a material compiled for it.
async function rendererView(r, pass, j, def) {
  const rope = /^rope/.test(r.name), trail = /trail$/.test(r.name);
  // Rope renderers keep "genericparticle" in their material: the rope shader is chosen here.
  const shader = rope && pass.shader === 'genericparticle' ? 'genericropeparticle' : pass.shader;
  const mat = await material(shader, {
    combos: pass.combos || {}, constants: { ...(pass.constantshadervalues || {}), ...userShaderValues(pass) }, textures: pass.textures || [],
    blending: pass.blending || 'translucent',
    engineCombos: loaded => {
      const t = loaded[0], sheet = t && t.sheet;
      const c = { GS_ENABLED: 0, THICKFORMAT: 1, TRAILRENDERER: trail ? 1 : 0 };
      if (sheet && !rope) {
        c.SPRITESHEET = 1;
        c.SPRITESHEETBLEND = bool(j.noframeblending, false) || def.animation === 'randomframe' ? 0 : 1;
        c.SPRITESHEETBLENDNPOT = t.w !== t.res[0] ? 1 : 0;
      }
      if (rope) c.ORIENTATION = val(r.orientation) === 'upright' ? 1 : val(r.orientation) === 'fixed' ? 2 : 0;
      if (rope && bool(r.uvscrolling, false)) {
        c.TRAILSCROLLALPHA = 1;
        c.TRAILFADEALPHA = bool(r.fadealpha, false) ? 1 : 0;
        c.TRAILFADESIZE = bool(r.fadesize, false) ? 1 : 0;
      }
      return c;
    },
  });
  return mat ? { renderer: r, rope, mat } : null;
}

// What the scene's layer changes for its copy of the system ("instance override").
// stored: values linked to a setting keep the scene's stored value. WE 2.9 reads the override with its stored
// values at load (0x14019E877), warms the system up with them, and applies the settings afterwards through
// its link manager (0x14019EB3A, 0x1401A6F80); a particle keeps what it was made with (FINDINGS.md 2026-12-14).
function overrides(io, stored = false) {
  if (stored) io = Object.fromEntries(Object.entries(io || {}).map(([k, v]) =>
    [k, v && typeof v === 'object' && typeof v.user === 'string' && 'value' in v ? v.value : v]));
  io = io || {};
  const o = {
    count: num(io.count, 1), rate: num(io.rate, 1), size: num(io.size, 1), speed: num(io.speed, 1),
    lifetime: num(io.lifetime, 1), alpha: num(io.alpha, 1), brightness: num(io.brightness, 1),
    color: io.colorn != null ? vecOf(io.colorn, [1, 1, 1]) : io.color != null ? vecOf(io.color, [255, 255, 255]).map(x => x / 255) : [1, 1, 1],
    colorSet: io.colorn != null || io.color != null,
    cp: [],
  };
  for (let i = 0; i < 8; i++) if (io['controlpoint' + i] != null) o.cp[i] = vecOf(io['controlpoint' + i], [0, 0, 0]);
  o.cpAngle = [];                            // each control point's angles (radians), turning its operators' axes
  for (let i = 0; i < 8; i++) if (io['controlpointangle' + i] != null) o.cpAngle[i] = vecOf(io['controlpointangle' + i], [0, 0, 0]);
  return o;
}

async function loadParticles(o) {
  const def = await particleDef(o.particle);
  if (!def) return null;
  // Wallpaper Engine picks new random values on every run; this player repeats one run, or another
  // with "seed=N" in the page address (for comparing many runs).
  return new ParticleSystem(def, overrides(o.instanceoverride), (o.id || 1) + RUN_SEED * 1000003, overrides(o.instanceoverride, true));
}

// ---- simulation --------------------------------------------------------------------------------

// One batch per system definition (the root and each kind of child), drawn with one material.
// Emitter "instances" feed particles into a batch: the root's own, and those made by child events.
class ParticleSystem {
  // warmIo: the override with its stored values, used for the head start at load only (see overrides).
  constructor(def, io, seed, warmIo = null) {
    this.def = def; this.io = io; this.seed = seed; this.warmIo = warmIo;
    this.batches = new Map();
    this.batchFor(def);
    this.reset();
  }
  batchFor(def) {
    if (!this.batches.has(def)) {
      this.batches.set(def, { def, particles: [], verts: null });
      for (const c of def.children) this.batchFor(c.def);
    }
    return this.batches.get(def);
  }
  reset() {
    this.rand = rng(this.seed * 7919 + 17);
    this.t = 0; this.nextSeed = 1;
    for (const b of this.batches.values()) { b.particles.length = 0; b.cp = b.cpPrev = null; b.frame = 0; b.trailT = 0; }
    this.instances = [];
    this.state = new Map();                  // what initializers keep between births (map sequences)
    this.cpSet = new Map();                  // control points moved by a remap
    this.local = { pointer: [0, 0, 0] };
    this.addInstance(this.def, () => [0, 0, 0], null, true);
    const io = this.io;
    if (this.warmIo) { this.io = this.warmIo; this.warmIo = null; }
    for (let left = this.def.starttime; left > 1e-6; left -= 1 / 30) this.step(Math.min(1 / 30, left));
    this.io = io;
    this.t = 0;                              // the head start happened before time 0: else every later
  }                                          // frame looks like a step back in time and starts over
  // parent: the particle whose event made this instance ("inherit value from event" reads it).
  // space: the scaled or turned child instance whose own space the positions are in (null: the layer's).
  addInstance(def, at, follow, root, parent, space = null, xform = null) {
    const inst = { def, at, follow, root, parent, space, xform, emitters: def.emitters.map(e => ({ e, acc: 0, timer: 0, emitted: 0 })), done: false };
    this.instances.push(inst);
    // Static children start with their parent instance.
    for (const c of def.children) if (c.type === 'static') this.addChild(c, at, null, undefined, space);
    return inst;
  }
  // A child system at the place base() gives (in the space "space"). A plain child just moves by its
  // origin. A scaled or turned one (c.m) keeps its particles in its own space, drawn through
  // place × c.m like WE's model matrix, so sizes, spread and movement scale too; in world space
  // ("worldspace" flag) WE applies c.m only where particles are born, to their place and direction.
  addChild(c, base, follow, parent, space) {
    if (!c.m) return this.addInstance(c.def, () => { const p = base(); return [p[0] + c.origin[0], p[1] + c.origin[1], p[2] + c.origin[2]]; }, follow, false, parent, space);
    const xform = { m: c.m, home: base, up: space };
    if (c.def.world) return this.addInstance(c.def, () => [0, 0, 0], follow, false, parent, space, xform);
    const inst = { def: c.def, at: () => [0, 0, 0], follow, root: false, parent, space: null, xform,
      emitters: c.def.emitters.map(e => ({ e, acc: 0, timer: 0, emitted: 0 })), done: false };
    inst.space = inst;                       // its particles and its own children live in its space
    this.instances.push(inst);
    for (const k of c.def.children) if (k.type === 'static') this.addChild(k, inst.at, null, undefined, inst);
    return inst;
  }
  // The matrix from a child instance's space to the layer's: each scaled or turned parent, then place × m.
  spaceMatrix(sp) {
    const x = sp.xform, h = x.home(), t = new Float32Array([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, h[0], h[1], h[2], 1]);
    const m = mat4mul(t, x.m);
    return x.up ? mat4mul(this.spaceMatrix(x.up), m) : m;
  }
  controlPoint(def, i) {
    const set = this.cpSet.get(def);
    if (set && set[i]) return set[i];
    const cp = def.controlpoints[i];
    if (cp && cp.pointer) return this.local.pointer;
    if (def === this.def && this.io.cp[i]) return this.io.cp[i];
    return cp ? cp.offset : [0, 0, 0];
  }
  // Where each control point is this step and was the step before (parts that follow a moving point).
  trackControlPoints(b) {
    const now = [];
    for (let i = 0; i < 8; i++) now.push(this.controlPoint(b.def, i).slice());
    b.cpPrev = b.cp || now;
    b.cp = now;
  }
  stateOf(c) {
    let s = this.state.get(c);
    if (!s) this.state.set(c, s = {});
    return s;
  }
  advance(t, pointerLocal) {
    if (pointerLocal) this.local.pointer = pointerLocal;
    if (t < this.t - 1e-6) this.reset();
    // After more than 10 minutes unseen (a layer first shown hours in) only the last one is worked out: nearly
    // everything older would be gone by now, and hours of steps froze the wallpaper.
    if (t - this.t > 600) this.t = t - 60;
    while (t - this.t > 1e-6) this.step(Math.min(1 / 30, t - this.t));
  }
  step(dt) {
    this.t += dt;
    for (const b of this.batches.values()) this.trackControlPoints(b);
    for (const inst of this.instances) this.emit(inst, dt);
    this.instances = this.instances.filter(i => !i.done);
    for (const b of this.batches.values()) this.update(b, dt);
  }
  // Emitter timing in WE's order (read from its program; FINDINGS.md, "Particle emitter timing"): emit,
  // then count the delay down, and only once it is over the duration (0 means forever).
  emit(inst, dt) {
    // The instance's "count" scales emission; its "rate" is the system's speed (FINDINGS.md).
    const io = this.io, rate = io.count;
    let live = false;
    for (const s of inst.emitters) {
      const e = s.e;
      if (s.delay === undefined) {
        s.delay = num(e.delay, 0); s.dur = num(e.duration, 0);
        s.pending = Math.round(num(e.instantaneous, 0) * io.count);
      }
      if (inst.root && this.emitting === false) { live = true; continue; }   // paused or stopped by a script
      if (s.delay <= 0) live = this.emitStep(inst, s, dt, rate) || live;
      else live = true;
      if (s.delay > 0) s.delay -= dt;
      else if (s.dur > 0 && (s.dur -= dt) <= 0) s.dur = -1;
    }
    // An instance made by an event ends when its emitters are done, or when the particle it
    // follows dies.
    if (!inst.root && (!live || (inst.follow && !inst.follow.alive))) inst.done = true;
  }
  // One emitter's particles this frame; true while it still emits. Flag 4 is random periodic emission:
  // on for a random time (which also brings the instantaneous burst back), then off for a random time.
  // The burst is taken out of the rate's running count, so a big burst delays the steady stream. Flag 2
  // allows one particle a frame; the per-period cap counts only periodic emitters' steady stream.
  emitStep(inst, s, dt, rate) {
    const e = s.e, flags = num(e.flags, 0), periodic = flags & 4, between = (lo, hi) => {
      const a = Math.min(num(e[lo], 0), num(e[hi], 0));
      return a + this.rand() * (num(e[hi], 0) - a);
    };
    let on = true;
    if (periodic) {
      if (s.timer > 0) {
        if ((s.timer -= dt) < 0) s.timer = -between('minperiodicdelay', 'maxperiodicdelay');
      } else if ((s.timer += dt) >= 0) {
        s.timer = between('minperiodicduration', 'maxperiodicduration');
        s.pending = Math.round(num(e.instantaneous, 0) * this.io.count);
        s.emitted = 0;
      } else on = false;
    }
    if (e.name === 'layerimage') this.layerImageStep(inst, s, dt);
    const burst = s.pending, r = on ? num(e.rate, 10) * rate * audioLevel(e, this) : 0, acc = r * dt + s.acc;
    let n = 0;
    s.pending = 0;
    if (acc >= 1 && s.dur >= 0) {
      n = Math.floor(acc);
      s.acc = acc - (n + burst);
      if (flags & 2) n = Math.min(n, 1);
      const cap = num(e.maxtoemitperperiod, 0);
      if (periodic && cap) { n = Math.max(0, Math.min(cap - s.emitted, n)); s.emitted += n; }
    } else s.acc = acc - burst;
    for (let i = burst + n; i > 0; i--) this.spawn(inst, e, s);
    return !!periodic || (r > 0 && s.dur >= 0);
  }
  // A script's emitParticles(count): count particles (1 if not given) from each of the root's
  // emitters now, whether the system is playing or not; the system's limit still holds.
  emitNow(count) {
    const root = this.instances.find(i => i.root);
    if (root) for (const s of root.emitters) for (let k = Math.max(1, Math.trunc(+count || 0)); k > 0; k--) this.spawn(root, s.e, s);
  }
  spawn(inst, e, es) {
    // The layer's instance override reaches its child systems too: WE runs the override steps on each
    // child with the layer's record (0x1402060D0; FINDINGS.md "Instance overrides reach child particle systems").
    const def = inst.def, b = this.batchFor(def), io = this.io, R = this.rand;
    if (b.particles.length >= def.maxcount * io.count) return;
    const p = {
      alive: true, seed: this.nextSeed++, age: 0, life: 1, pos: [0, 0, 0], vel: [0, 0, 0], rot: [0, 0, 0], av: [0, 0, 0],
      size0: 0.5, size: 0.5, col0: [1, 1, 1], col: [1, 1, 1], a0: 1, a: 1, frame: 0, hist: null, born: null,
      rnd: Math.fround(R()), parent: inst.parent || null, prev: null, space: inst.space,
    };
    let tint = null;
    if (e.name === 'layerimage') { if (!(tint = this.layerImageSpawn(es, e, p, R))) return; }
    else {
    // Where: a random point around the emitter (sphere or box), scaled per axis by "directions".
    const at = inst.at(), dir = vecOf(e.directions, [1, 1, 0]), sign = vecOf(e.sign, [0, 0, 0]);
    const cp = this.controlPoint(def, num(e.controlpoint, 0)), origin = vecOf(e.origin, [0, 0, 0]);
    let off;
    if (e.name === 'boxrandom') {
      const lo = vecOf(e.distancemin, [0, 0, 0]), hi = vecOf(e.distancemax, [256, 256, 0]);
      off = [0, 1, 2].map(i => lerp(lo[i], hi[i], R()) * (R() < 0.5 ? -1 : 1) * dir[i]);
    } else {
      // As the program places it (FINDINGS.md, "sphererandom"): a point spread evenly through the unit
      // ball (cube root of a random radius), stretched per axis by "directions"; the stretched point's
      // length L picks the distance, distancemin + (distancemax - distancemin) * L, along its direction.
      const th = TAU * R(), u = R() * 2 - 1, rad = Math.cbrt(R()), s = Math.sqrt(Math.max(0, 1 - u * u));
      const q = [rad * u * dir[0], rad * s * Math.sin(th) * dir[1], rad * s * Math.cos(th) * dir[2]];
      const L = Math.hypot(q[0], q[1], q[2]), dmin = num(e.distancemin, 0);
      const dist = dmin + (num(e.distancemax, 256) - dmin) * L;
      off = L > 0 ? q.map(x => x / L * dist) : [0, 0, 0];
      const speed = lerp(num(e.speedmin, 0), num(e.speedmax, 0), R());
      if (speed) {                           // outward; a random direction when born at the centre
        let v = off;
        if (off[0] * off[0] + off[1] * off[1] + off[2] * off[2] < 1e-4) v = [0, 1, 2].map(i => (R() * 2 - 1) * dir[i]);
        const n = Math.hypot(v[0], v[1], v[2]) || 1;
        for (let i = 0; i < 3; i++) p.vel[i] = v[i] / n * speed;
      }
    }
    for (let i = 0; i < 3; i++) {
      if (sign[i] > 0) off[i] = Math.abs(off[i]); else if (sign[i] < 0) off[i] = -Math.abs(off[i]);
      p.pos[i] = at[i] + origin[i] + cp[i] + off[i];
    }
    }
    // A scaled or turned child in world space: its matrix moves where the particle is born and turns
    // its starting direction; the speed stays (WE normalises the turned velocity and puts the speed back).
    if (inst.xform && def.world) {
      const m = inst.xform.m, h = inst.xform.home(), q = p.pos, v = p.vel, sp = len(v);
      p.pos = [0, 1, 2].map(i => h[i] + m[i] * q[0] + m[4 + i] * q[1] + m[8 + i] * q[2] + m[12 + i]);
      if (sp > 0) {
        const d = [0, 1, 2].map(i => m[i] * v[0] + m[4 + i] * v[1] + m[8 + i] * v[2]), l = len(d) || 1;
        for (let i = 0; i < 3; i++) v[i] = d[i] / l * sp;
      }
    }
    const x = this.context(b, 0);
    // The re-tint (WE 2.9 0x140206030): it runs when a colour is set (the instance override's or a script's)
    // and differs by 0.0035 or more in a channel from the instance's stored colour. Captures show that stored
    // colour is neither black nor white at load: a set black drew 3096277901's ray black, and white re-tinted
    // even with the file's own colorn "1 1 1" (FINDINGS.md 2026-12-14). So any set colour re-tints. Each colour initializer then moves
    // its own range in HSV from the range's middle to the set colour, and a system without `hascolor` is
    // multiplied by the set colour as well (0x1401E71A3). Checked in WE on Shadows' light shafts: yellow
    // shafts with the override 0.6 0.73 0.77 come out at 0.60 : 0.90 : 1, red ones at 0.61 : 0.93 : 1.
    const setOn = !!(io && io.colorSet);
    x.tint = setOn ? { hsv: rgbToHsv(io.color) } : null;
    for (const c of def.initializers) { const f = INIT[c.name]; if (f) f(c, p, R, this, def, x); }
    if (io) {
      p.life *= io.lifetime; p.size0 *= io.size; p.a0 *= io.alpha;
      const bright = hdrOn() ? io.brightness : 1;     // WE uses the brightness override only in HDR scenes
      for (let i = 0; i < 3; i++) { p.vel[i] *= io.speed; p.col0[i] *= (setOn && !def.hascolor ? io.color[i] : 1) * bright; }
    }
    if (tint !== true && tint) for (let i = 0; i < 3; i++) p.col0[i] *= tint[i];
    p.size = p.size0; p.a = p.a0; p.col = p.col0.slice();
    p.born = p.pos.slice();
    if (def.animation === 'randomframe') p.frame = R();
    b.particles.push(p);
    for (const c of def.children) {
      if (c.type === 'static' || this.rand() > c.probability) continue;
      if (this.instances.filter(i => i.def === c.def).length >= c.maxcount) continue;
      if (c.type === 'eventfollow') this.addChild(c, () => p.pos, p, p, p.space);
      else if (c.type === 'eventspawn') { const q = p.pos.slice(); this.addChild(c, () => q, null, p, p.space); }
    }
  }
  // Layer image emitter: particles start on the opaque pixels (alpha at least half) of another layer's
  // finished picture, read back from the GPU. Emitter flags: 0x10000 tints each particle with its
  // pixel's colour, 0x20000 reads the picture again every second, 0x40000 gives particles the speed of
  // the moving layer (times speedmin..speedmax), 0x80000 moves them by offsetmin..offsetmax.
  // (FINDINGS.md, "Particle layer image emitter".)
  layerImageStep(inst, s, dt) {
    const e = s.e, src = inst.root && this.layerImage ? this.layerImage(inst.def.emitters.indexOf(e)) : null;
    s.mPrev = s.m || (src && src.m);
    s.m = src && src.m;
    if (num(e.flags, 0) & 0x20000 && (s.refresh = (s.refresh || 0) + dt) > 1) { s.refresh %= 1; s.pixels = null; }
    if (!s.pixels && src && src.target) s.pixels = readOpaquePixels(src);
    s.dt = dt;
  }
  layerImageSpawn(s, e, p, R) {
    const px = s && s.pixels;
    if (!px || !px.n || !s.m) return null;
    const k = Math.min(px.n - 1, Math.floor(R() * px.n)), flags = num(e.flags, 0);
    const l = [px.xy[2 * k], -px.xy[2 * k + 1], 0];
    if (flags & 0x80000) {
      const lo = vecOf(e.offsetmin, [0, 0, 0]), hi = vecOf(e.offsetmax, [0, 0, 0]);
      for (let i = 0; i < 3; i++) l[i] += lo[i] + R() * (hi[i] - lo[i]);
    }
    const toLocal = this.m ? invert4(this.m) : null;
    const place = m => { const w = mulPoint(m, l); return toLocal ? mulPoint(toLocal, w) : w; };
    p.pos = place(s.m);
    if (flags & 0x40000 && s.dt > 0) {
      const was = place(s.mPrev), speed = lerp(num(e.speedmin, 0), num(e.speedmax, 0), R());
      for (let i = 0; i < 3; i++) p.vel[i] = (p.pos[i] - was[i]) / s.dt * speed;
    }
    return flags & 0x10000 ? [px.rgb[3 * k] / 255, px.rgb[3 * k + 1] / 255, px.rgb[3 * k + 2] / 255] : true;
  }
  // What operators and initializers read besides the particle: one object per batch, refreshed each step.
  context(b, dt) {
    const x = b.x || (b.x = { sys: this, def: b.def, b });
    x.dt = dt;
    // WE's second step for drag, flocking and vortex pull: shorter when frames are longer than 1/40 s,
    // so slow frames don't over-damp (FINDINGS.md, "Particle time steps").
    x.dt2 = dt > 0.025 ? Math.pow(0.025 / dt, 0.7) * dt : dt;
    x.cp = b.cp; x.cpPrev = b.cpPrev; x.frame = b.frame;
    x.cpAngle = b.def === this.def ? this.io.cpAngle : [];
    return x;
  }
  update(b, dt) {
    const def = b.def, list = b.particles;
    let n = 0;
    for (const p of list) {
      p.age += dt;
      if (p.age >= p.life) {
        p.alive = false;
        for (const c of def.children) if (c.type === 'eventdeath' && this.rand() <= c.probability &&
            this.instances.filter(i => i.def === c.def).length < c.maxcount) {
          const q = p.pos.slice();
          this.addChild(c, () => q, null, p, p.space);
        }
        continue;
      }
      p.size = p.size0; p.a = p.a0;
      p.col[0] = p.col0[0]; p.col[1] = p.col0[1]; p.col[2] = p.col0[2];
      if (p.prev) { p.prev[0] = p.pos[0]; p.prev[1] = p.pos[1]; p.prev[2] = p.pos[2]; } else p.prev = p.pos.slice();
      list[n++] = p;
    }
    list.length = n;
    // Like Wallpaper Engine, each operator runs over every particle before the next one starts (boids
    // need the whole flock at once).
    const x = this.context(b, dt);
    def.operators.forEach((c, k) => {
      const op = OPS[c.name];
      if (!op) return;
      if (op.all) op.all(c, list, x, k);
      else for (const p of list) op(c, p, p.age / p.life, k, x);
    });
    const trailView = def.views && def.views.find(v => v.renderer.name === 'ropetrail');
    if (trailView) this.record(b, trailView.renderer, dt);
    b.frame++;
  }
  // A trail keeps a particle's last positions, one every length / segments seconds; all of a system's at the same
  // moments. b.grown: how far the newest piece, from the last of them to the particle, has got.
  record(b, r, dt) {
    const segs = Math.max(1, Math.round(num(r.segments, 4))), every = num(r.length, 1) / segs;
    const now = (b.trailT = (b.trailT || 0) + dt) >= every;
    if (now) b.trailT = 0;                   // from the start again, so a step lasts whole frames (measured in WE, FINDINGS.md)
    b.grown = every > 0 ? Math.min(1, b.trailT / every) : 1;
    for (const p of b.particles) {
      if (!p.hist) p.hist = [p.pos.slice()];
      else if (now) {
        p.hist.unshift(p.pos.slice());
        if (p.hist.length > segs) p.hist.pop();
      }
    }
  }
}

// Initializers: set a particle up when it is born.
const INIT = {
  lifetimerandom: (c, p, R) => { p.life = Math.max(0.01, ranged(num(c.min, 0), num(c.max, 1), R(), num(c.exponent, 1))); },
  // A new particle starts at size 0.5 and alpha 1 (the program's birth values); these multiply them.
  sizerandom: (c, p, R) => { p.size0 *= ranged(num(c.min, 5), num(c.max, 50), R(), num(c.exponent, 1)); },
  alpharandom: (c, p, R) => { p.a0 *= ranged(num(c.min, 0.05), num(c.max, 1), R(), num(c.exponent, 1)); },
  colorrandom: (c, p, R, sys, def, x) => {
    let lo = vecOf(c.min, [0, 0, 0]), hi = vecOf(c.max, [255, 255, 255]); const r = R(), e = num(c.exponent, 1);
    if (x && x.tint) {
      // The reference is the middle of the range (0x1401D8EF2), for every system.
      const t = x.tint.hsv, by = t.map((v, i) => v - rgbToHsv(lo.map((l, k) => (l + hi[k]) / 510))[i]);
      lo = retint(lo.map(v => v / 255), by, t[0]).map(v => v * 255); hi = retint(hi.map(v => v / 255), by, t[0]).map(v => v * 255);
    }
    for (let i = 0; i < 3; i++) p.col0[i] *= ranged(lo[i], hi[i], r, e) / 255;      // WE multiplies (all colour initializers do)
  },
  // Hue in whole steps (read from WE's program): a random step 0..huesteps of (huemax - huemin) / (huesteps - 1),
  // or / huesteps when the range is whole turns; so with the default 6 steps the last step can pass huemax.
  // Multiplies the colour.
  // A re-tint centres the three ranges on the set colour (0x1401D212B): the hue is not wrapped, saturation
  // and value start inside 0..1 and their range is cut at 1.
  hsvcolorrandom: (c, p, R, sys, def, x) => {
    const steps = Math.max(0, Math.trunc(num(c.huesteps, 6))), range = num(c.huemax, 1) - num(c.huemin, 0);
    let lo = num(c.huemin, 0), smin = num(c.saturationmin, 0.5), vmin = num(c.valuemin, 0.5);
    let srange = num(c.saturationmax, 1) - smin, vrange = num(c.valuemax, 1) - vmin;
    if (x && x.tint) {
      const t = x.tint.hsv, cl = v => Math.min(1, Math.max(0, v));
      lo = t[0] - range * 0.5;
      smin = cl(t[1] - srange * 0.5); if (smin + srange > 1) srange = 1 - smin;
      vmin = cl(t[2] - vrange * 0.5); if (vmin + vrange > 1) vrange = 1 - vmin;
    }
    const div = steps - 1 + (Math.abs(range % 1) < 1 / 360 ? 1 : 0), step = steps > 0 && range ? range / div : 0;
    const h = lo + Math.min(steps, Math.floor(R() * (steps + 1))) * step;
    const sat = smin + R() * srange, v = vmin + R() * vrange;
    const rgb = hsvToRgb(h, sat, v);
    for (let i = 0; i < 3; i++) p.col0[i] *= rgb[i];
  },
  colorlist: (c, p, R) => {
    const list = [].concat(val(c.colors) || []);
    if (list.length) { const c = vecOf(list[Math.floor(R() * list.length) % list.length], [1, 1, 1]); for (let i = 0; i < 3; i++) p.col0[i] *= c[i]; }
  },
  velocityrandom: (c, p, R) => {
    const lo = vecOf(c.min, [-32, -32, 0]), hi = vecOf(c.max, [32, 32, 0]), e = num(c.exponent, 1);
    for (let i = 0; i < 3; i++) p.vel[i] += ranged(lo[i], hi[i], R(), e);
  },
  rotationrandom: (c, p, R) => {
    const lo = vecOf(c.min, [0, 0, 0]), hi = vecOf(c.max, [0, 0, TAU]);
    for (let i = 0; i < 3; i++) p.rot[i] = lerp(lo[i], hi[i], R());
  },
  angularvelocityrandom: (c, p, R) => {
    const lo = vecOf(c.min, [0, 0, -5]), hi = vecOf(c.max, [0, 0, 5]), e = num(c.exponent, 1);
    for (let i = 0; i < 3; i++) p.av[i] = ranged(lo[i], hi[i], R(), e);
  },
  // A gust: "forward" turned around "right" by an angle that drifts with time (1D noise), times a random
  // speed. Audio response widens the random phase.
  turbulentvelocityrandom: (c, p, R, sys) => {
    const phmin = num(c.phasemin, 0), phase = phmin + R() * (num(c.phasemax, 0.1) - phmin) * audioLevel(c, sys);
    const a = simplex1((phase + sys.t) * num(c.timescale, 1)) * Math.PI * num(c.scale, 1) + num(c.offset, 0);
    const smin = num(c.speedmin, 100), speed = smin + R() * (num(c.speedmax, 250) - smin);
    const d = rotateAround(vecOf(c.forward, [0, 1, 0]), vecOf(c.right, [0, 0, 1]), a);
    for (let i = 0; i < 3; i++) p.vel[i] += d[i] * speed;
  },
  positionoffsetrandom: (c, p, R) => {
    const d = num(c.distance, 100), a = R() * TAU, r = Math.sqrt(R()) * d;
    p.pos[0] += Math.cos(a) * r; p.pos[1] += Math.sin(a) * r;
  },
  inheritcontrolpointvelocity: () => {},                // control points don't move yet
  // Map sequences place each new particle at the next step of a sequence: around a control point (a
  // ring) or along the line between two. The place runs 0..1 over "count" births; past the end it
  // starts over ("repeat") or runs back ("mirror"). (FINDINGS.md, "Particle map sequences".)
  mapsequencearoundcontrolpoint: (c, p, R, sys, def, x) => {
    const s = sequence(sys, c, 1 / Math.max(num(c.count, 32), 1e-4));
    const b = vecOf(c.bounds, [0, 1]), cp = x.cp[Math.min(7, num(c.controlpoint, 0))];
    const a = unit(vecOf(c.axis, [0, 0, 1]), [0, 0, 1]);
    // Two directions across the axis: u = axis x (0,0,1), w = axis x u (for the z axis itself: x and y).
    let u = [1, 0, 0], w = [0, 1, 0];
    if (a[0] || a[1]) { u = unit([a[1], -a[0], 0], u); w = unit(cross(a, u), w); }
    const d = sub(p.pos, cp), h = dot(d, a), across = [d[0] - a[0] * h, d[1] - a[1] * h, d[2] - a[2] * h], r = len(across);
    const ang = (b[0] + (b[1] - b[0]) * s.t) * TAU, sn = Math.sin(ang), cs = Math.cos(ang);
    const out = [0, 1, 2].map(i => sn * u[i] + cs * w[i]), along = [0, 1, 2].map(i => cs * u[i] - sn * w[i]);
    // Speed: x along the ring, y outwards, z along the axis. Each is min + random * max (as WE does it).
    const lo = vecOf(c.speedmin, [0, 0, 0]), hi = vecOf(c.speedmax, [0, 0, 0]);
    const rz = R(), rx = R(), ry = R();
    const sx = lo[0] + rx * hi[0], sy = lo[1] + ry * hi[1], sz = lo[2] + rz * hi[2];
    for (let i = 0; i < 3; i++) {
      p.pos[i] = cp[i] + a[i] * h + out[i] * r;
      p.vel[i] += along[i] * sx + out[i] * sy + a[i] * sz;
    }
    advanceSequence(s, c);
  },
  mapsequencebetweencontrolpoints: (c, p, R, sys, def, x) => {
    const s = sequence(sys, c, 1 / Math.max(num(c.count, 32) - 1, 1e-4));
    const b = vecOf(c.bounds, [0, 1]), flags = num(c.flags, 0);
    const A = x.cp[Math.min(7, num(c.controlpointstart, 0))], B = x.cp[Math.min(7, num(c.controlpointend, 1))];
    const D = sub(B, A), L = Math.max(len(D), 1.1754943508222875e-38), n = [D[0] / L, D[1] / L, D[2] / L];
    const q = def.world ? sub(p.pos, A) : p.pos.slice(), h = dot(q, n);
    for (let i = 0; i < 3; i++) q[i] -= n[i] * h;
    const place = b[0] + (b[1] - b[0]) * s.t, bulge = 1 - Math.pow(Math.abs(2 * s.t - 1), 2);   // 0 at the ends, 1 midway
    const arc = flags & 8 ? vecOf(c.arcdirection, [0, 1, 0]) : null, arcLen = bulge * L * num(c.arcamount, 0.3);
    for (let i = 0; i < 3; i++) {
      p.pos[i] = (flags & 1 ? q[i] * bulge : q[i]) + A[i] + n[i] * L * place + (arc ? arc[i] * arcLen : 0);
      if (flags & 2) p.vel[i] *= bulge;
    }
    if (flags & 4) { const k = num(c.sizereductionamount, 0.9); p.size0 *= 1 - k + k * bulge; }
    advanceSequence(s, c, true);
  },
  remapinitialvalue: (c, p, R, sys, def, x) => remap(c, p, x, 1, true),
  inheritinitialvaluefromevent: (c, p) => inherit(c, p, true),
};

// The place in a map sequence, kept per system.
function sequence(sys, c, step) {
  const s = sys.stateOf(c);
  if (s.t == null) { s.t = 0; s.step = step; }
  return s;
}
// Past 1: "repeat" starts over (around a point it keeps the overshoot, between two it starts at 0),
// "mirror" turns back. Below 0 (only when mirroring) it turns forward again.
function advanceSequence(s, c, between) {
  s.t += s.step;
  if (s.t > 1) {
    if (pick(['repeat', 'mirror'], c.limitbehavior, 0) === 0) s.t = between ? 0 : s.t % 1;
    else { s.step = -s.step; s.t = 2 - s.t; }
  } else if (s.t < 0) { s.t = -s.t; s.step = -s.step; }
}

function mulPoint(m, v) {
  return [0, 1, 2].map(i => m[i] * v[0] + m[4 + i] * v[1] + m[8 + i] * v[2] + m[12 + i]);
}
// The pixels of a layer's picture with alpha of at least 127, as positions in the layer (pixels from
// its centre, y down, at the middle of each texel) and colours. Row 0 of the target is the layer's top.
function readOpaquePixels(src) {
  const t = src.target, w = t.w, h = t.h, data = new Uint8Array(w * h * 4);
  gl.bindFramebuffer(gl.FRAMEBUFFER, t.fb);
  gl.readPixels(0, 0, w, h, gl.RGBA, gl.UNSIGNED_BYTE, data);
  let n = 0;
  for (let i = 3; i < data.length; i += 4) if (data[i] >= 127) n++;
  const xy = new Int16Array(n * 2), rgb = new Uint8Array(n * 3), sx = src.size[0] / w, sy = src.size[1] / h;
  let k = 0;
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
    const o = (y * w + x) * 4;
    if (data[o + 3] < 127) continue;
    xy[2 * k] = Math.trunc(x * sx - src.size[0] / 2 + sx / 2 + src.offset[0]);
    xy[2 * k + 1] = Math.trunc(y * sy - src.size[1] / 2 + sy / 2 - src.offset[1]);
    rgb[3 * k] = data[o]; rgb[3 * k + 1] = data[o + 1]; rgb[3 * k + 2] = data[o + 2];
    k++;
  }
  return { n, xy, rgb };
}

// Operators: change particles every step. An operator is either f(c, p, lifeFraction, k, x) for one
// particle, or { all(c, list, x, k) } for the whole batch at once: the common ones are, so that they read
// their settings once a step and not once a particle (a scene can have 10,000). k is the operator's place in the
// list (for its own per-particle random numbers); x is the batch context (context() above).
const OPS = {
  // Gravity first, the move with the new speed, then drag (FINDINGS.md, "Particle movement").
  movement: { all(c, list, x) {
    const g = vecOf(c.gravity, [0, 0, 0]), keep = 1 - Math.min(num(c.drag, 0) * x.dt2, 0.9999999), dt = x.dt;
    const gx = g[0] * dt, gy = g[1] * dt, gz = g[2] * dt;
    for (const p of list) {
      const pos = p.pos, vel = p.vel, vx = vel[0] + gx, vy = vel[1] + gy, vz = vel[2] + gz;
      pos[0] += vx * dt; pos[1] += vy * dt; pos[2] += vz * dt;
      vel[0] = vx * keep; vel[1] = vy * keep; vel[2] = vz * keep;
    }
  } },
  angularmovement: { all(c, list, x) {
    const force = vecOf(c.force, [0, 0, 0]), slow = Math.min(1, num(c.drag, 0) * x.dt), dt = x.dt;
    for (const p of list) for (let i = 0, av = p.av, rot = p.rot; i < 3; i++) {
      av[i] += force[i] * dt;
      av[i] -= av[i] * slow;
      rot[i] += av[i] * dt;
    }
  } },
  // Fades in until fadeintime and out after fadeouttime (fractions of the life). Where the two overlap,
  // WE joins the two values by OR-ing their bits (read from its program), kept here as it is.
  alphafade: { all(c, list) {
    const fi = num(c.fadeintime, 0.5), fo = num(c.fadeouttime, 0.5);
    for (const p of list) {
      const f = p.age / p.life, inn = f < fi, out = fo < f;
      const a = inn ? f / fi : 1, b = out ? (1 - f) / (1 - fo) : 1;
      p.a *= inn && out ? bitsFloat(floatBits(a) | floatBits(b)) : inn ? a : b;
    }
  } },
  sizechange: { all(c, list) {
    const s = num(c.startvalue, 1), e = num(c.endvalue, 0), t0 = num(c.starttime, 0), t1 = num(c.endtime, 1);
    for (const p of list) p.size *= lerp(s, e, ramp(p.age / p.life, t0, t1));
  } },
  alphachange: { all(c, list) {
    const s = num(c.startvalue, 1), e = num(c.endvalue, 0), t0 = num(c.starttime, 0), t1 = num(c.endtime, 1);
    for (const p of list) p.a *= lerp(s, e, ramp(p.age / p.life, t0, t1));
  } },
  colorchange: { all(c, list) {
    const s = vecOf(c.startvalue, [1, 1, 1]), e = vecOf(c.endvalue, [0, 0, 0]), t0 = num(c.starttime, 0), t1 = num(c.endtime, 1);
    for (const p of list) {
      const t = ramp(p.age / p.life, t0, t1);
      for (let i = 0; i < 3; i++) p.col[i] *= lerp(s[i], e[i], t);
    }
  } },
  // Oscillators (read from WE's program): the particle's one random number picks the frequency, the phase and
  // the scale together, and the phase is added to the age before multiplying by the frequency.
  oscillatealpha: (c, p, f) => {
    const v = oscillateScale(c, p, 0, 1);
    p.a *= isBlended(c) ? lerp(1, v, blendWeight(c, f)) : v;
  },
  oscillatesize: (c, p, f) => {
    const v = oscillateScale(c, p, 0.8, 1.2);
    p.size *= isBlended(c) ? 1 + blendWeight(c, f) * v : v;    // WE's blended size grows by 1 + weight × value
  },
  // Moves by the change of a sine since the last frame. x and z share a phase; y is shifted by 2π × the random number.
  oscillateposition: (c, p, f, k, x) => {
    const r = p.rnd, mask = vecOf(c.mask, [1, 1, 0]);
    const fr = lerp(num(c.frequencymin, 1), num(c.frequencymax, 5), r), ph = lerp(num(c.phasemin, 0), num(c.phasemax, TAU), r) + p.age;
    const amp = lerp(num(c.scalemin, 0), num(c.scalemax, 10), r) * (isBlended(c) ? blendWeight(c, f) : 1);
    const dxz = amp * (Math.sin(ph * fr) - Math.sin((ph - x.dt) * fr)), py = ph + TAU * r;
    const dy = amp * (Math.sin(py * fr) - Math.sin((py - x.dt) * fr));
    p.pos[0] += dxz * mask[0]; p.pos[1] += dy * mask[1]; p.pos[2] += dxz * mask[2];
  },
  // Pushes along 3D noise of the position. Each axis reads the noise with the coordinates turned
  // (x: x y z, y: z x y, z: y z x). The random number picks the phase and the speed; WE leaves phasemin out.
  turbulence: { all(c, list, x) {
    const mask = vecOf(c.mask, [1, 1, 0]), sc = num(c.scale, 0.01), blended = isBlended(c), loud = list.length ? audioLevel(c, x.sys) : 1;
    const smin = num(c.speedmin, 500), srange = num(c.speedmax, 1000) - smin;
    const prange = num(c.phasemax, 0) - num(c.phasemin, 0), drift = x.sys.t * num(c.timescale, 20);
    for (const p of list) {
      const r = p.rnd, pos = p.pos, vel = p.vel, level = loud * (blended ? blendWeight(c, p.age / p.life) : 1);
      const speed = (smin + r * srange) * level * x.dt2, ph = r * prange + drift;
      const X = (pos[0] + ph) * sc, Y = (pos[1] + ph) * sc, Z = (pos[2] + ph) * sc;
      if (mask[0]) vel[0] += simplex3(X, Y, Z) * mask[0] * speed;
      if (mask[1]) vel[1] += simplex3(Z, X, Y) * mask[1] * speed;
      if (mask[2]) vel[2] += simplex3(Y, Z, X) * mask[2] * speed;
    }
  } },
  // Pushes particles around the axis (read from WE's program): along (direction from the centre) × axis,
  // by the speed for the distance, every frame. Centre = control point + offset; flag 1 measures the
  // distance across the axis only.
  vortex: (c, p, f, k, x) => {
    const ci = Math.min(7, num(c.controlpoint, 0)), axis = turnByAngles(unit(vecOf(c.axis, [0, 0, 1]), [0, 0, 1]), x.cpAngle[ci]), cp = x.cp[ci], off = vecOf(c.offset, [0, 0, 0]);
    const d = [p.pos[0] - cp[0] - off[0], p.pos[1] - cp[1] - off[1], p.pos[2] - cp[2] - off[2]];
    if (num(c.flags, 0) & 1) { const along = dot(d, axis); for (let i = 0; i < 3; i++) d[i] -= axis[i] * along; }
    const dist = len(d);
    if (!dist) return;
    const speed = lerp(num(c.speedinner, 2500), num(c.speedouter, 0), ramp(dist, num(c.distanceinner, 500), num(c.distanceouter, 650))) *
      audioLevel(c, x.sys) * (isBlended(c) ? blendWeight(c, f) : 1) * x.dt2 / dist;
    const t = cross(d, axis);
    for (let i = 0; i < 3; i++) p.vel[i] += t[i] * speed;
  },
  // A vortex that can also hold particles at a set distance (centre force) or pull them onto a ring
  // (flag 4). Flag 1: only the distance across the axis counts. (FINDINGS.md, "Particle vortex v2".)
  vortex_v2: (c, p, f, k, x) => {
    const flags = num(c.flags, 0), ring = flags & 4, cp = x.cp[Math.min(7, num(c.controlpoint, 0))];
    const a = turnByAngles(len(vecOf(c.axis, [0, 0, 1])) < 0.001 ? [0, 0, 1] : unit(vecOf(c.axis, [0, 0, 1])), x.cpAngle[Math.min(7, num(c.controlpoint, 0))]);
    const d = sub(p.pos, cp), h = flags & 1 ? dot(d, a) : 0;
    const across = [d[0] - a[0] * h, d[1] - a[1] * h, d[2] - a[2] * h], r = len(across), u = unit(across, [0, 0, 0]);
    const R = num(c.ringradius, 300);
    let t;
    if (ring) t = clamp01((Math.abs(R - r) - num(c.ringwidth, 50)) / num(c.ringpulldistance, 50));
    else {
      const inner = num(c.distanceinner, 500), outer = num(c.distanceouter, 650);
      t = clamp01((r - inner) * (outer !== inner ? 1 / (outer - inner) : -0));
    }
    const speed = lerp(num(c.speedinner, 2500), num(c.speedouter, 0), t) * audioLevel(c, x.sys) * x.dt2;
    const q = [0, 1, 2].map(i => p.pos[i] + p.vel[i] * x.dt - cp[i] - h * a[i]), ql = len(q);
    let pull = ql > 0 && x.dt > 0 ? (r / ql - 1) * (flags & 2 ? num(c.centerforce, 1) : 0) / x.dt : 0;
    if (ring) pull += Math.sign(R - r) * (t > 0 ? 1 - t : 0) * x.dt * num(c.ringpullforce, 10);
    const spin = cross(u, a), w = blendWeight(c, f);
    for (let i = 0; i < 3; i++) p.vel[i] += (spin[i] * speed + q[i] * pull) * w;
  },
  // Pulls particles inside "threshold" toward the control point, harder the closer they are:
  // scale × (1 - distance / threshold) per second (read from WE's program). Flag 2: never past the point.
  // Flag 1: a particle whose path this frame passes within "deletethreshold" of the point dies. WE reads
  // "offset" but uses it nowhere.
  controlpointattract: { all(c, list, x) {
    const cp = x.cp[Math.min(7, num(c.controlpoint, 0))], flags = num(c.flags, 0), th = num(c.threshold, 512);
    const scale = num(c.scale, 512), del = num(c.deletethreshold, 15), blended = isBlended(c), cx = cp[0], cy = cp[1], cz = cp[2];
    for (const p of list) {
      const pos = p.pos, vel = p.vel, dx = pos[0] - cx, dy = pos[1] - cy, dz = pos[2] - cz;
      // Far outside on one axis alone: no need for the distance.
      if (dx < th && dx > -th && dy < th && dy > -th) {
        const dist = Math.hypot(dx, dy, dz);
        if (dist > 1e-6 && dist < th) {
          let s = (1 - dist / th) * scale * x.dt2 * (blended ? blendWeight(c, p.age / p.life) : 1);
          if (flags & 2 && dist < s) s = dist;
          vel[0] -= dx / dist * s; vel[1] -= dy / dist * s; vel[2] -= dz / dist * s;
        }
      }
      if (flags & 1 && p.prev) {
        const from = p.prev, seg = sub(pos, from), sl = len(seg), u = sl > 0 ? [seg[0] / sl, seg[1] / sl, seg[2] / sl] : [0, 0, 0];
        const t = Math.min(Math.max(dot(sub(cp, from), u), 0), sl);
        const q = [from[0] + u[0] * t - cx, from[1] + u[1] * t - cy, from[2] + u[2] * t - cz];
        if (dot(q, q) < del * del) p.age = p.life;
      }
    }
  } },
  capvelocity: (c, p, f) => {
    const m = num(c.maxspeed, 100), v = len(p.vel);
    if (v > m) { const s = lerp(1, m / v, blendWeight(c, f)); for (let i = 0; i < 3; i++) p.vel[i] *= s; }
  },
  // Slows particles near a control point: by "reductioninner" per second at "distanceinner", by
  // "reductionouter" at "distanceouter".
  reducemovementnearcontrolpoint: (c, p, f, k, x) => {
    const cp = x.cp[Math.min(7, num(c.controlpoint, 0))];
    const inner = num(c.distanceinner, 100), outer = num(c.distanceouter, 350), rin = num(c.reductioninner, 100), rout = num(c.reductionouter, 0);
    const t = clamp01((len(sub(p.pos, cp)) - inner) * (outer !== inner ? 1 / (outer - inner) : -0));
    const r = clamp01((rin + t * (rout !== rin ? rout - rin : 1)) * x.dt);   // WE uses 1 when the two are equal
    const keep = 1 - r * blendWeight(c, f);
    for (let i = 0; i < 3; i++) p.vel[i] *= keep;
  },
  // Particles move with the control point, then are pushed to "distance" from it.
  maintaindistancetocontrolpoint: (c, p, f, k, x) => {
    const i0 = Math.min(7, num(c.controlpoint, 0)), cp = x.cp[i0], was = x.cpPrev[i0];
    const vs = num(c.variablestrength, 0), s = vs === 0 ? 1 : clamp01(vs * x.dt);
    for (let i = 0; i < 3; i++) p.pos[i] += cp[i] - was[i];
    const d = sub(p.pos, cp), l = len(d);
    if (!l) return;
    const m = (num(c.distance, 200) / l - 1) * s * blendWeight(c, f);
    for (let i = 0; i < 3; i++) p.pos[i] += d[i] * m;
  },
  // Particles keep their place along the line between two control points as the points move.
  maintaindistancebetweencontrolpoints: (c, p, f, k, x) => {
    const ia = Math.min(7, num(c.controlpointstart, 0)), ib = Math.min(7, num(c.controlpointend, 1));
    const A = x.cp[ia], B = x.cp[ib], A0 = x.cpPrev[ia], B0 = x.cpPrev[ib];
    const was = sub(B0, A0), now = sub(B, A), lw = len(was), ln = len(now);
    if (lw * lw <= 1e-6 || ln * ln <= 1e-6) return;
    const up = [was[0] / lw, was[1] / lw, was[2] / lw], s = dot(sub(p.pos, A0), up), t = clamp01(s / lw);
    for (let i = 0; i < 3; i++) p.pos[i] += A[i] - A0[i] - s * up[i] + t * now[i];
  },
  // Flocking: keep apart, match the neighbours' speed, move to their middle. With many particles each
  // one looks at every n-th other only, a different set each frame. (FINDINGS.md, "Particle boids".)
  boids: { all(c, list, x) {
    const n = list.length;
    if (!n) return;
    const stride = Math.floor(n / 200) + 1, step = stride * x.dt2;
    const sepT = num(c.separationthreshold, 20), nbT = num(c.neighborthreshold, 50), maxS = num(c.maxspeed, 500);
    const sf = num(c.separationfactor, 15) * step, af = num(c.alignmentfactor, 1) * step, cf = num(c.cohesionfactor, 2) * step;
    const cap = num(c.flags, 1) & 1;
    for (let i = 0; i < n; i++) {
      const p = list[i], sep = [0, 0, 0], vel = [0, 0, 0], pos = [0, 0, 0];
      let ns = 0, nn = 0;
      for (let j = (x.frame + i) % stride; j < n; j += stride) {
        const o = list[j], d = sub(p.pos, o.pos), dist = len(d);
        if (dist !== 0 && dist < sepT) { const m = sepT / dist - 1; for (let a = 0; a < 3; a++) sep[a] += d[a] * m; ns++; }
        if (dist < nbT) { for (let a = 0; a < 3; a++) { vel[a] += o.vel[a]; pos[a] += o.pos[a]; } nn++; }
      }
      const w = blendWeight(c, p.age / p.life), v0 = len(p.vel);
      for (let a = 0; a < 3; a++) {
        let dv = 0;
        if (ns) dv += sep[a] / ns * sf;
        if (nn) dv += (vel[a] / nn - p.vel[a]) * af + (pos[a] / nn - p.pos[a]) * cf;
        p.vel[a] += dv * w;
      }
      if (cap) {
        const v1 = len(p.vel);
        if (v1 * v1 > Math.max(v0 * v0, maxS * maxS)) for (let a = 0; a < 3; a++) p.vel[a] *= maxS / v1;
      }
    }
  } },
  // Collisions: a particle that hits the shape is put back on its surface, then bounces, slides,
  // stops or dies. (FINDINGS.md, "Particle collisions".)
  collisionplane: (c, p, f, k, x) => {
    const [n, d] = collisionPlane(c, x);
    const e = dot(n, p.pos);
    if (e < d) collide(c, p, n, d - e);
  },
  collisionsphere: (c, p, f, k, x) => {
    const o = vecOf(c.origin, [0, -200, 0]);
    if (num(c.flags, 0) & 1) { const cp = x.cp[Math.min(7, num(c.controlpoint, 0))]; for (let i = 0; i < 3; i++) o[i] += cp[i]; }
    const d = sub(p.pos, o), l = len(d), r = num(c.radius, 50);
    if (l > 0 && l < r) collide(c, p, [d[0] / l, d[1] / l, d[2] / l], r - l);
  },
  // The scene's rectangle (from its bottom left, y up), moved into the layer's own space.
  collisionbounds: (c, p, f, k, x) => {
    for (const [n, d] of sceneBounds(x)) { const e = dot(n, p.pos); if (e < d) collide(c, p, n, d - e); }
  },
  // A rectangle: only a particle that crossed it since the last step, front to back, hits it.
  collisionquad: (c, p, f, k, x) => {
    const q = collisionQuad(c, x), d = sub(p.pos, q.o), was = dot(sub(p.prev, q.o), q.n), now = dot(d, q.n);
    if (now <= 0 && was > 0 && Math.abs(dot(d, q.a)) < q.ha && Math.abs(dot(d, q.b)) < q.hb) collide(c, p, q.n, -now * 1.05);
  },
  collisionbox: () => {},                               // Wallpaper Engine 2.8 reads it but does nothing with it
  // A model (or puppet) is a set of capsules, one per bone of its skeleton: a particle inside one is
  // put back on its surface (the last capsule hit wins). With more than 10000 particles only every
  // n-th group of four is tested each frame. A model without a skeleton has no capsules.
  collisionmodel: { all(c, list, x) {
    const caps = x.sys.collisionModel ? x.sys.collisionModel(c) : null;
    if (!caps || !caps.length) return;
    const n = list.length, stride = Math.floor(n / 10000) + 1;
    for (let g = (x.frame % stride) * 4; g < n; g += stride * 4) for (let i = g; i < Math.min(g + 4, n); i++) {
      const p = list[i];
      let hit = null;
      for (const q of caps) {
        const t = Math.min(Math.max(dot(sub(p.pos, q.a), q.d), 0), q.len);
        const d = [p.pos[0] - q.a[0] - q.d[0] * t, p.pos[1] - q.a[1] - q.d[1] * t, p.pos[2] - q.a[2] - q.d[2] * t], l = len(d);
        if (l * l < q.r * q.r) hit = { n: l > 0 ? [d[0] / l, d[1] / l, d[2] / l] : [0, 0, 0], push: q.r - l };
      }
      if (hit) collide(c, p, hit.n, hit.push);
    }
  } },
  remapvalue: (c, p, f, k, x) => remap(c, p, x, blendWeight(c, f), false),
  inheritvaluefromevent: (c, p) => inherit(c, p, false),
};

const BEHAVIOURS = ['bounce', 'slide', 'stop', 'delete'];
function collide(c, p, n, push) {
  for (let i = 0; i < 3; i++) p.pos[i] += n[i] * push;
  const how = pick(BEHAVIOURS, c.collisionbehavior, 0), nv = dot(n, p.vel);
  if (how === 0) { const m = nv * (-1 - num(c.bouncefactor, 0.5)); for (let i = 0; i < 3; i++) p.vel[i] += n[i] * m; }
  else if (how === 1) for (let i = 0; i < 3; i++) p.vel[i] -= n[i] * nv;
  else if (how === 2) p.vel.fill(0);
  else p.age = p.life;
  if (num(c.flags, 0) & 2) p.av.fill(0);
}
function collisionPlane(c, x) {
  if (!c._plane) c._plane = unit(vecOf(c.plane, [0, 1, 0]), [0, 1, 0]);
  const n = c._plane;
  if (num(c.flags, 0) & 1) return [n, dot(n, x.cp[Math.min(7, num(c.controlpoint, 0))])];
  return [n, num(c.distance, -150)];
}
function collisionQuad(c, x) {
  if (!c._quad) {
    const n = unit(vecOf(c.plane, [0, 1, 0]), [0, 1, 0]), fw = unit(vecOf(c.forward, [0, 0, 1]), [0, 0, 1]);
    const b = unit(cross(n, fw), [1, 0, 0]), a = unit(cross(b, n), fw), size = vecOf(c.size, [200, 200]);
    c._quad = { n, a, b, ha: size[1] / 2, hb: size[0] / 2, o: vecOf(c.origin, [0, -150, 0]) };
  }
  const q = c._quad;
  if (!(num(c.flags, 0) & 1)) return q;
  const cp = x.cp[Math.min(7, num(c.controlpoint, 0))];
  return { ...q, o: [q.o[0] + cp[0], q.o[1] + cp[1], q.o[2] + cp[2]] };
}
function sceneBounds(x) {
  const m = x.sys.m || [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1];
  const op = val(scene.general.orthogonalprojection) || { width: screen.w, height: screen.h };
  const planes = [[[1, 0, 0], 0], [[0, 1, 0], 0], [[-1, 0, 0], -op.width], [[0, -1, 0], -op.height]];
  // A scene point s = M p: n.s >= d becomes (n M).p >= d - n.t.
  return planes.map(([n, d]) => {
    const m2 = [n[0] * m[0] + n[1] * m[1] + n[2] * m[2], n[0] * m[4] + n[1] * m[5] + n[2] * m[6], n[0] * m[8] + n[1] * m[9] + n[2] * m[10]];
    const l = len(m2) || 1;
    return [[m2[0] / l, m2[1] / l, m2[2] / l], (d - (n[0] * m[12] + n[1] * m[13] + n[2] * m[14])) / l];
  });
}

// ---- remap value -------------------------------------------------------------------------------
// Reads one value of the particle (or the scene), maps its input range to 0..1, shapes it, maps it
// to the output range and sets, multiplies, adds to or subtracts from another value. The initializer
// does the same once at birth, on the birth values. (FINDINGS.md, "Particle remap value".)
const REMAP_VALUES = ['lifetimefraction', 'maxlifetime', 'size', 'opacity', 'speed', 'rotation', 'angularspeed', 'distancetocontrolpoint',
  'positionbetweentwocontrolpoints', 'runtime', 'timeofday', 'particlesystemtime', 'layertime', 'color', 'position', 'velocity',
  'controlpoint', 'deltatocontrolpoint', 'directiontocontrolpoint', 'layerorigin'];
const REMAP_PARTS = ['all', 'x', 'y', 'z', 'sum', 'average', 'max', 'min'];
const REMAP_SHAPES = ['none', 'sine', 'square', 'saw', 'triangle', 'simplexnoise', 'fbmnoise'];
const REMAP_OPS = ['remap', 'multiply', 'add', 'subtract'];
const VECTOR_VALUES = new Set([13, 14, 15, 16, 17, 18, 19]);

function remapSetup(c) {
  if (c._remap) return c._remap;
  const lo = vec3(c.inputrangemin, 0), hi = vec3(c.inputrangemax, 1), olo = vec3(c.outputrangemin, 0), ohi = vec3(c.outputrangemax, 1);
  const flags = num(c.flags, 0), cp = n => Math.min(7, num(c[n], 0));
  return (c._remap = {
    input: pick(REMAP_VALUES, c.input, 0), output: pick(REMAP_VALUES, c.output, 2),
    inPart: pick(REMAP_PARTS, c.inputcomponent, 0), outPart: pick(REMAP_PARTS, c.outputcomponent, 0),
    shape: pick(REMAP_SHAPES, c.transformfunction, 0), op: pick(REMAP_OPS, c.operation, 1),
    scale: num(c.transforminputscale, 2), octaves: num(c.transformoctaves, 3),
    lo, inv: lo.map((l, i) => 1 / (hi[i] - l)), olo, orange: olo.map((l, i) => ohi[i] - l),
    clampIn: flags & 1, clampOut: flags & 2,
    in0: cp('inputcontrolpoint0'), in1: Math.min(7, num(c.inputcontrolpoint1, 1)),
    out0: cp('outputcontrolpoint0'), out1: Math.min(7, num(c.outputcontrolpoint1, 1)),
  });
}

const s3 = v => [v, v, v];
// Where p sits on the line from A to B: 0 at A, 1 at B (not clamped).
function lineFraction(p, A, B) {
  const D = sub(B, A), l = len(D);
  return l > 0 ? dot(sub(p, A), D) / (l * l) : 0;
}
function remapRead(r, p, x, birth) {
  const cp = x.cp[r.in0];
  switch (r.input) {
    case 0: return s3(p.age / p.life);
    case 1: return s3(p.life);
    case 2: return s3(birth ? p.size0 : p.size);
    case 3: return s3(birth ? p.a0 : p.a);
    case 4: return s3(len(p.vel));
    case 5: return s3(p.rot[2]);
    case 6: return s3(p.av[2]);
    case 7: return s3(len(sub(p.pos, cp)));
    case 8: return s3(lineFraction(p.pos, cp, x.cp[r.in1]));
    case 9: case 11: return s3(x.sys.t);
    case 10: return s3(dayFraction());
    case 12: return s3(x.sys.layerTime || x.sys.t);
    case 13: return (birth ? p.col0 : p.col).slice();
    case 14: return p.pos.slice();
    case 15: return p.vel.slice();
    case 16: return cp.slice();
    case 17: return sub(cp, p.pos);
    case 18: return unit(sub(cp, p.pos), [0, 0, 0]);
    case 19: { const m = x.sys.m; return m ? [m[12], m[13], m[14]] : [0, 0, 0]; }
  }
  return [0, 0, 0];
}
// The shape between the input and the output (t is the input scaled to 0..1).
function remapShape(r, t, lane, p) {
  const s = t * r.scale;
  switch (r.shape) {
    case 1: return 0.5 * Math.sin(Math.PI * s - Math.PI / 2) + 0.5;
    case 2: { const fr = s - Math.trunc(s); return roundEven(fr) + (s < 0 ? 1 : 0); }
    case 3: return s - Math.trunc(s) + (t < 0 ? 1 : 0);
    case 4: { const a = Math.abs(s); return 1 - Math.abs((a - Math.trunc(a)) * 2 - 1); }
    case 5: case 6: {
      const seed = floatBits(p.rnd) ^ [0, 0x0B3924AD, 0x493A8E83][lane];
      return (r.shape === 5 ? simplex2(seed, s, 0) : fbm2(seed, s, 0, r.octaves)) * 0.5 + 0.5;
    }
  }
  return t;
}
function roundEven(v) { const r = Math.round(v); return Math.abs(v % 1) === 0.5 && r % 2 ? r - 1 : r; }

// The values a remap can change: read them as three lanes, write them back.
const REMAP_TARGETS = {
  1: { get: p => [p.life], set: (p, v) => { p.life = v[0]; } },
  2: { get: (p, x, r, b) => [b ? p.size0 : p.size], set: (p, v, x, r, b) => { if (b) p.size0 = v[0]; else p.size = v[0]; } },
  3: { get: (p, x, r, b) => [b ? p.a0 : p.a], set: (p, v, x, r, b) => { if (b) p.a0 = v[0]; else p.a = v[0]; } },
  4: { get: p => [len(p.vel)], set: (p, v) => { const l = len(p.vel); if (l > 0) for (let i = 0; i < 3; i++) p.vel[i] *= v[0] / l; } },
  5: { get: p => [p.rot[2]], set: (p, v) => { p.rot[2] = v[0]; } },
  6: { get: p => [p.av[2]], set: (p, v) => { p.av[2] = v[0]; } },
  7: { get: (p, x, r) => [len(sub(p.pos, x.cp[r.out0]))], set: (p, v, x, r) => {
    const cp = x.cp[r.out0], dir = unit(sub(p.pos, cp), [0, 0, 0]);
    for (let i = 0; i < 3; i++) p.pos[i] = cp[i] + dir[i] * v[0];
  } },
  8: { get: (p, x, r) => [lineFraction(p.pos, x.cp[r.out0], x.cp[r.out1])], set: (p, v, x, r) => {
    const A = x.cp[r.out0], D = sub(x.cp[r.out1], A), l = len(D), u = unit(D, [0, 0, 0]), s = dot(sub(p.pos, A), u);
    for (let i = 0; i < 3; i++) p.pos[i] += (v[0] * l - s) * u[i];
  } },
  13: { vector: true, get: (p, x, r, b) => (b ? p.col0 : p.col).slice(), set: (p, v, x, r, b) => { const t = b ? p.col0 : p.col; for (let i = 0; i < 3; i++) t[i] = v[i]; } },
  14: { vector: true, get: p => p.pos.slice(), set: (p, v) => { for (let i = 0; i < 3; i++) p.pos[i] = v[i]; } },
  15: { vector: true, get: p => p.vel.slice(), set: (p, v) => { for (let i = 0; i < 3; i++) p.vel[i] = v[i]; } },
  16: { vector: true, get: (p, x, r) => x.cp[r.out0].slice(), set: (p, v, x, r) => {
    let set = x.sys.cpSet.get(x.def);
    if (!set) x.sys.cpSet.set(x.def, set = []);
    set[r.out0] = v.slice();
    x.cp[r.out0] = v.slice();
  } },
  17: { vector: true, get: (p, x, r) => sub(x.cp[r.out0], p.pos), set: (p, v, x, r) => {
    const cp = x.cp[r.out0];
    for (let i = 0; i < 3; i++) p.pos[i] = cp[i] - v[i];
  } },
  18: { vector: true, get: (p, x, r) => unit(sub(x.cp[r.out0], p.pos), [0, 0, 0]), set: (p, v, x, r) => {
    const cp = x.cp[r.out0], dist = len(sub(cp, p.pos)), d = unit(v, [0, 0, 0]);
    for (let i = 0; i < 3; i++) p.pos[i] = cp[i] - d[i] * dist;
  } },
};

function remap(c, p, x, w, birth) {
  if (w <= 0) return;
  const r = remapSetup(c), target = REMAP_TARGETS[r.output];
  if (!target) return;                                  // lifetime fraction and the times can't be changed
  let v = remapRead(r, p, x, birth);
  if (r.inPart) {                                       // one part, or the parts summed, averaged, ...
    const one = [v[0], v[1], v[2], v[0] + v[1] + v[2], (v[0] + v[1] + v[2]) / 3, Math.max(v[0], v[1], v[2]), Math.min(v[0], v[1], v[2])][r.inPart - 1];
    v = s3(one);
  }
  const lanes = target.vector ? 3 : 1, out = [0, 0, 0];
  for (let i = 0; i < lanes; i++) {
    let t = (v[i] - r.lo[i]) * r.inv[i];
    if (r.clampIn) t = clamp01(t);
    let o = r.olo[i] + remapShape(r, t, i, p) * r.orange[i];
    if (r.clampOut) o = clamp01(o);
    out[i] = o;
  }
  const cur = target.get(p, x, r, birth), next = cur.slice();
  for (let i = 0; i < lanes; i++) {
    if (target.vector && r.outPart && r.outPart !== i + 1) continue;   // only the named part
    const o = out[i], was = cur[i];
    const now = r.op === 0 ? o : r.op === 1 ? was * o : r.op === 2 ? was + o : was - o;
    next[i] = was + (now - was) * w;
  }
  target.set(p, next, x, r, birth);
}

// ---- inherit value from event ------------------------------------------------------------------
// A child system made by a particle's event takes a value from that particle: every step (the
// operator) or once at birth (the initializer).
const INHERIT = ['setcolor', 'multiplycolor', 'setopacity', 'multiplyopacity', 'setcoloropacity', 'multiplycoloropacity', 'setvelocity',
  'addvelocity', 'setsize', 'multiplysize', 'setrotation', 'addrotation', 'setangularvelocity', 'addangularvelocity'];
function inherit(c, p, birth) {
  const q = p.parent;
  if (!q) return;
  const how = pick(INHERIT, c.input, birth ? 0 : 4);
  const col = birth ? p.col0 : p.col;
  const colour = mul => { for (let i = 0; i < 3; i++) col[i] = mul ? col[i] * q.col[i] : q.col[i]; };
  const alpha = mul => { if (birth) p.a0 = mul ? p.a0 * q.a : q.a; else p.a = mul ? p.a * q.a : q.a; };
  switch (how) {
    case 0: colour(false); break;
    case 1: colour(true); break;
    case 2: alpha(false); break;
    case 3: alpha(true); break;
    case 4: colour(false); alpha(false); break;
    case 5: colour(true); alpha(true); break;
    case 6: for (let i = 0; i < 3; i++) p.vel[i] = q.vel[i]; break;
    case 7: for (let i = 0; i < 3; i++) p.vel[i] += q.vel[i]; break;
    case 8: if (birth) p.size0 = q.size; else p.size = q.size; break;
    case 9: if (birth) p.size0 *= q.size; else p.size *= q.size; break;
    case 10: for (let i = 0; i < 3; i++) p.rot[i] = q.rot[i]; break;
    case 11: for (let i = 0; i < 3; i++) p.rot[i] += q.rot[i]; break;
    case 12: for (let i = 0; i < 3; i++) p.av[i] = q.av[i]; break;
    case 13: for (let i = 0; i < 3; i++) p.av[i] += q.av[i]; break;
  }
}

// ---- drawing -----------------------------------------------------------------------------------

const ATTRIBS = ['a_Position', 'a_TexCoord', 'a_TexCoordVec4', 'a_Color', 'a_TexCoordVec4C1', 'a_TexCoordC2',
  'a_PositionVec4', 'a_TexCoordVec4C2', 'a_TexCoordVec4C3', 'a_TexCoordC4',
  'a_Normal', 'a_Tangent4', 'a_BlendIndices', 'a_BlendWeights'];   // these four: models.js
const SPRITE_FLOATS = 17, ROPE_FLOATS = 26, MOST_CUTS = 30;
let pgl = null;                                         // the particle vertex arrays, made on first use
function particleGL() {
  if (pgl) return pgl;
  const vbo = gl.createBuffer(), ibo = gl.createBuffer();
  const layout = (stride, list) => {
    const vao = gl.createVertexArray();
    gl.bindVertexArray(vao);
    gl.bindBuffer(gl.ARRAY_BUFFER, vbo);
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, ibo);
    for (const [loc, n, off] of list) { gl.enableVertexAttribArray(loc); gl.vertexAttribPointer(loc, n, gl.FLOAT, false, stride * 4, off * 4); }
    gl.bindVertexArray(null);
    return vao;
  };
  pgl = {
    vbo, ibo, quads: 0,
    sprite: layout(SPRITE_FLOATS, [[0, 3, 0], [2, 4, 3], [5, 2, 7], [3, 4, 9], [4, 4, 13]]),
    rope: layout(ROPE_FLOATS, [[6, 4, 0], [2, 4, 4], [4, 4, 8], [7, 4, 12], [8, 4, 16], [9, 2, 20], [3, 4, 22]]),
  };
  return pgl;
}
function ensureIndices(quads) {
  const P = particleGL();
  if (quads <= P.quads) return;
  let n = Math.max(1024, P.quads);
  while (n < quads) n *= 2;
  const idx = new Uint32Array(n * 6);
  for (let i = 0; i < n; i++) idx.set([i * 4, i * 4 + 1, i * 4 + 2, i * 4 + 2, i * 4 + 1, i * 4 + 3], i * 6);
  gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, P.ibo);
  gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, idx, gl.STATIC_DRAW);
  P.quads = n;
}
function grow(b, floats) {
  if (!b.verts || b.verts.length < floats) b.verts = new Float32Array(Math.max(floats, (b.verts ? b.verts.length : 0) * 2));
  return b.verts;
}

const CORNERS = [[0, 0], [1, 0], [0, 1], [1, 1]];
// k: size factor (world-space systems undo the layer's scale; see drawParticles).
function spriteVerts(b, list, k) {
  const def = b.def, v = grow(b, list.length * 4 * SPRITE_FLOATS), seq = def.sequence;
  let o = 0;
  for (const p of list) {
    const f = Math.min(0.9999, p.age / p.life);
    const life = def.animation === 'randomframe' ? p.frame : Math.min(0.9999, (f * seq) % 1);
    const pos = p.pos, rot = p.rot, col = p.col, vel = p.vel, size = p.size * k, alpha = Math.max(0, Math.min(1, p.a));
    for (let q = 0; q < 4; q++) {                       // the corners in CORNERS' order
      v[o++] = pos[0]; v[o++] = pos[1]; v[o++] = pos[2];
      v[o++] = q & 1; v[o++] = q >> 1; v[o++] = rot[2]; v[o++] = size;
      v[o++] = rot[0]; v[o++] = rot[1];
      v[o++] = col[0]; v[o++] = col[1]; v[o++] = col[2]; v[o++] = alpha;
      v[o++] = vel[0]; v[o++] = vel[1]; v[o++] = vel[2]; v[o++] = life;
    }
  }
  return list.length;
}
// How far along a rope's segment its pieces begin and end (the renderer's "subdivision" cuts, closer together at the ends).
function ropeCuts(r) {
  const n = Math.max(0, Math.min(MOST_CUTS, Math.round(num(r.subdivision, r.name === 'rope' ? 4 : 1)))) + 1, at = [];
  for (let i = 0; i <= n; i++) at.push(i / n * (i / n) * (3 - 2 * i / n));
  return at;
}
// One rope segment: start and end points, the points before and after them, sizes, colours and place.
function ropeSegment(v, o, cuts, a, b, before, after, sa, sb, ca, cb, len, place) {
  for (let q = 0; q < cuts.length * 4 - 4; q++) {
    const u = q & 1, w = cuts[(q >> 2) + (q >> 1 & 1)];
    v[o++] = a[0]; v[o++] = a[1]; v[o++] = a[2]; v[o++] = sa;
    v[o++] = b[0]; v[o++] = b[1]; v[o++] = b[2]; v[o++] = len;
    v[o++] = before[0]; v[o++] = before[1]; v[o++] = before[2]; v[o++] = place;
    v[o++] = after[0]; v[o++] = after[1]; v[o++] = after[2]; v[o++] = sb;
    v[o++] = cb[0]; v[o++] = cb[1]; v[o++] = cb[2]; v[o++] = cb[3];
    v[o++] = u; v[o++] = w;
    v[o++] = ca[0]; v[o++] = ca[1]; v[o++] = ca[2]; v[o++] = ca[3];
  }
  return o;
}
function ropeVerts(b, list, k) {
  const def = b.def, cuts = ropeCuts(def.renderer), pieces = cuts.length - 1;
  const colour = p => [p.col[0], p.col[1], p.col[2], Math.max(0, Math.min(1, p.a))];
  if (def.renderer.name === 'rope') {                  // one line through the particles, oldest first
    const n = list.length - 1;
    if (n < 1) return 0;
    const v = grow(b, n * pieces * 4 * ROPE_FLOATS);
    let o = 0;
    for (let i = 0; i < n; i++) {
      const p0 = list[Math.max(0, i - 1)].pos, p1 = list[i].pos, p2 = list[i + 1].pos, p3 = list[Math.min(n, i + 2)].pos;
      o = ropeSegment(v, o, cuts, p1, p2, p0, p3, list[i].size * k, list[i + 1].size * k, colour(list[i]), colour(list[i + 1]), n + 1, i);
    }
    return n * pieces;
  }
  // "ropetrail": a line behind each particle through the places it has been.
  let segs = 0;
  for (const p of list) segs += p.hist ? p.hist.length : 0;
  const v = grow(b, Math.max(1, segs * pieces) * 4 * ROPE_FLOATS);
  let o = 0, n = 0;
  for (const p of list) {
    if (!p.hist) continue;
    const pts = [p.pos].concat(p.hist), c = colour(p);
    for (let i = 0; i + 1 < pts.length; i++, n++) {
      const a = pts[i], z = pts[i + 1];
      o = ropeSegment(v, o, cuts, a, z, pts[Math.max(0, i - 1)], pts[Math.min(pts.length - 1, i + 2)],
        p.size * k, p.size * k, c, c, pts.length - 1, i);
    }
  }
  return n * pieces;
}

// A batch's particles by the space they live in: one draw each (almost always just the layer's).
const ONE_SPACE = [[null, null]];
function spaces(list) {
  if (!list.some(p => p.space)) { ONE_SPACE[0][1] = list; return ONE_SPACE; }
  const g = new Map();
  for (const p of list) { const k = p.space || null; if (!g.has(k)) g.set(k, []); g.get(k).push(p); }
  return g;
}

// A batch as one of its system's later renderers draws it: the same particles, that renderer's kind
// and material, its own vertex buffer.
function viewBatch(b, vi) {
  const all = b.views || (b.views = []);
  if (!all[vi] || all[vi].base !== b.def) all[vi] = { base: b.def, def: Object.assign(Object.create(b.def), b.def.views[vi]), verts: null, particles: b.particles };
  return all[vi];
}

// The layer's scale on screen: the mean length of its x and y axes.
function layerScale(m) { return Math.sqrt(Math.hypot(m[0], m[1], m[2]) * Math.hypot(m[4], m[5], m[6])) || 1; }
// The inverse on the layer's own z = 0 plane, as the flat camera sees it: for the mouse.
function invert2d(m) {
  const a = m[0], b = m[1], c = m[4], d = m[5], tx = m[12], ty = m[13], det = a * d - b * c || 1;
  const ia = d / det, ib = -b / det, ic = -c / det, id = a / det;
  return new Float32Array([ia, ib, 0, 0, ic, id, 0, 0, 0, 0, 1, 0, -(ia * tx + ic * ty), -(ib * tx + id * ty), 0, 1]);
}

// Right, up and towards the viewer for a renderer's particles, in the space of the layer (matrix m), as Wallpaper
// Engine works them out (0x140202EF0; FINDINGS.md "Which way a sprite faces"). "orientation": to the screen, so a
// tilted layer's sprites still face the viewer; "upright" turns round its axis only; "fixed" looks along its axis.
// Flag 1: the layer doesn't turn them.
function particleFaces(r, m, cam) {
  const how = val(r.orientation), world = num(r.flags, 0) & 1, look = cam ? cam.ahead : [0, 0, -1];
  const turned = v => world ? v : [0, 1, 2].map(i => v[0] * m[i] + v[1] * m[4 + i] + v[2] * m[8 + i]);
  const given = vec(r.axis, [0, 0, 0]), axis = norm3(given.some(v => v) ? given : [0, 1, 0]);
  let up, to;
  if (how === 'fixed') {
    to = turned(axis);
    up = turned(norm3(cross3(axis, axis[0] || axis[2] ? norm3([axis[2], 0, -axis[0]]) : [1, 0, 0])));
  } else if (how === 'upright') {
    up = world ? [0, 1, 0] : turned(axis);
    to = cross3(cross3(look, up), up);
  } else {
    to = look.map(v => -v);
    up = world && cam ? cam.up : turned([0, 1, 0]);
    const k = dot3(up, to);
    up = up.map((v, i) => v - to[i] * k);
  }
  const back = v => [0, 1, 2].map(i => m[i * 4] * v[0] + m[i * 4 + 1] * v[1] + m[i * 4 + 2] * v[2]);
  up = back(up); to = back(to);
  return { g_OrientationRight: norm3(cross3(up, to)), g_OrientationUp: norm3(up), g_OrientationForward: norm3(to) };
}

// cam: the 3D camera in 3D scenes (null in flat ones): particles then face it and are depth tested.
function drawParticles(L, proj, pointerScene, cam) {
  const sys = L.particle, inv = invert2d(L.m);
  const pl = [inv[0] * pointerScene[0] + inv[4] * pointerScene[1] + inv[12], inv[1] * pointerScene[0] + inv[5] * pointerScene[1] + inv[13], 0];
  sys.m = L.m;                               // collisions with the scene's edges need the layer's place
  // The system's own clock runs at the instance's rate (at least 0.01, as in the program).
  const lt = time - (L.t0 || 0), speed = Math.max(0.01, sys.io.rate);
  sys.simTime = sys.lastLayerTime == null || lt < sys.lastLayerTime ? lt * speed : sys.simTime + (lt - sys.lastLayerTime) * speed;
  sys.lastLayerTime = sys.layerTime = lt;
  sys.advance(sys.simTime, pl);
  const P = particleGL(), mvpLayer = mat4mul(proj, L.m);
  let lights = null;                         // the scene's light values, for lit particles (LIGHTING)
  for (const b0 of sys.batches.values()) for (const [space, list] of spaces(b0.particles)) for (let vi = 0; vi < (b0.def.views || [0]).length; vi++) {
    // the batch as the renderer vi sees it: renderers after the first keep vertices of their own
    const b = vi ? viewBatch(b0, vi) : b0;
    const def = b.def, rope = def.rope;
    // A world-space system ("worldspace" flag) keeps its particle sizes when the layer is scaled: its places
    // scale, its sizes don't (checked against Wallpaper Engine at scales 0.3 and 0.557; FINDINGS.md).
    const k = def.world && !space ? 1 / layerScale(L.m) : 1;
    const n = rope ? ropeVerts(b, list, k) : spriteVerts(b, list, k);
    if (!n) continue;
    const model = space ? mat4mul(L.m, sys.spaceMatrix(space)) : L.m, mvp = space ? mat4mul(proj, model) : mvpLayer;
    ensureIndices(n);
    const t0 = def.mat.loaded[0], r = def.renderer, sheet = t0 && t0.sheet;
    let rv0 = [0, 0, 0, 0], rv1 = [0, 0, 0, 0];
    if (r.name === 'spritetrail') rv0 = [num(r.length, 0.05), num(r.maxlength, 10), num(r.minlength, 0), 0];
    if (r.name === 'ropetrail') {
      const segs = Math.max(1, Math.round(num(r.segments, 4)));
      rv0 = [segs, 0, b0.grown, segs];
    }
    if (r.name === 'rope') rv0 = [list.length, 0, 1, list.length];
    if (sheet && !rope) rv1 = [sheet.w / t0.res[0], sheet.h / t0.res[1], sheet.frames, sheet.h / sheet.w];
    const floats = n * 4 * (rope ? ROPE_FLOATS : SPRITE_FLOATS);
    if (cam) { if (def.depthTest) gl.enable(gl.DEPTH_TEST); else gl.disable(gl.DEPTH_TEST); gl.depthMask(def.depthWrite); }
    draw(def.mat, screen.rt, {
      // Named targets too: a refracting particle (REFRACT) multiplies by the screen copy (_rt_FullFrameBuffer);
      // left empty it drew black drops in the Workshop scene rain.
      mvp, model, vp: proj, view: cam, tex: texturesFor(def.mat, null, null),
      over: { ...(def.mat.combos.LIGHTING ? lights || (lights = sceneLights()) : null),
        ...particleFaces(r, model, cam), g_RenderVar0: rv0, g_RenderVar1: rv1, g_ModelMatrixInverse: invert4(model), g_EyePosition: cam ? cam.eye : [0, 0, 1e5] },
      drawCall: () => {
        gl.bindBuffer(gl.ARRAY_BUFFER, P.vbo);
        gl.bufferData(gl.ARRAY_BUFFER, b.verts.subarray(0, floats), gl.STREAM_DRAW);
        gl.bindVertexArray(rope ? P.rope : P.sprite);
        gl.drawElements(gl.TRIANGLES, n * 6, gl.UNSIGNED_INT, 0);
        gl.bindVertexArray(null);
      },
    });
  }
  if (cam) { gl.disable(gl.DEPTH_TEST); gl.depthMask(true); }
}
