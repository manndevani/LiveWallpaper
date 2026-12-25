// livewall's player for Wallpaper Engine scenes (docs/SCENES.md). Steps 1-5: picture and text layers, their
// shaders and effects, bloom and camera shake, particles (particles.js), 3D models (models.js), sounds
// (sounds.js) and scripts (scripts.js).
// Written from the public shader docs and the scene files themselves; nothing here comes from Wallpaper
// Engine's code. Its shaders are read from the scene and from the user's own install at run time.
//
// Page address: player.html?scene=<folder url>/
// The scene folder holds project.json and either a package (scene.pkg, or named after its scene file) or the loose files.
// window.sceneReport says what was drawn and what the player skipped.
'use strict';

const report = { ready: false, audio: false, error: '', layers: 0, drawn: 0, missing: {}, fromBase: [], skipped: [], shaderErrors: [], scripts: 0, scriptErrors: [], frames: 0, ms: 0, reread: 0 };
window.sceneReport = report;
function missing(what) { report.missing[what] = (report.missing[what] || 0) + 1; }

// ---- reading binary files ----------------------------------------------------

class Reader {
  constructor(buf) { this.v = new DataView(buf); this.u8 = new Uint8Array(buf); this.p = 0; }
  i32() { const x = this.v.getInt32(this.p, true); this.p += 4; return x; }
  bytes(n) { const b = this.u8.subarray(this.p, this.p + n); this.p += n; return b; }
  str() { return new TextDecoder().decode(this.bytes(this.i32())); }        // int32 length, then UTF-8
  cstr() { const s = this.p; while (this.u8[this.p]) this.p++; return new TextDecoder().decode(this.u8.subarray(s, this.p++)); }
}

// scene.pkg: "PKGV####", a table of (name, offset, size), then the files' data.
function readPkg(buf) {
  const r = new Reader(buf), magic = r.str();
  if (!magic.startsWith('PKGV')) throw new Error('not a scene package');
  const n = r.i32(), list = [];
  for (let i = 0; i < n; i++) list.push([r.str(), r.i32(), r.i32()]);
  const files = new Map();
  for (const [name, off, size] of list) files.set(name, r.u8.subarray(r.p + off, r.p + off + size));
  return files;
}

// LZ4 block format (as published by the LZ4 project).
function lz4(src, size) {
  const out = new Uint8Array(size);
  let i = 0, o = 0;
  while (i < src.length) {
    const tok = src[i++];
    let n = tok >> 4;
    if (n === 15) { let b; do { b = src[i++]; n += b; } while (b === 255); }
    out.set(src.subarray(i, i + n), o); i += n; o += n;
    if (i >= src.length) break;
    let p = o - (src[i] | (src[i + 1] << 8)); i += 2;
    let m = tok & 15;
    if (m === 15) { let b; do { b = src[i++]; m += b; } while (b === 255); }
    for (m += 4; m > 0; m--) out[o++] = out[p++];
  }
  return out;
}

// A .tex file: "TEXV0005", "TEXI0001" with the format, flags and sizes, then "TEXB000n" with the
// pictures and their mipmaps. A mipmap is raw pixels (maybe LZ4-packed) or a whole PNG/JPEG file.
// Formats seen: 0 RGBA8, 4 DXT5, 8 RG88, 9 R8 (see FINDINGS.md).
function readTex(buf) {
  const r = new Reader(buf);
  if (r.cstr() !== 'TEXV0005' || r.cstr() !== 'TEXI0001') throw new Error('unknown texture version');
  const t = { format: r.i32(), flags: r.i32(), texW: r.i32(), texH: r.i32() };
  const deep = t.flags & 0x40;                     // seen on colour lookup tables: one more number here and per mipmap
  if (deep) r.i32();
  t.imgW = r.i32(); t.imgH = r.i32();
  r.i32();
  const v = +r.cstr().slice(4);                     // TEXB0001..0004
  const count = r.i32();
  t.file = v >= 3 ? r.i32() : -1;                   // -1: raw pixels, else a whole picture file
  t.video = v >= 4 ? r.i32() : 0;                   // non-zero: the mipmap is a whole MP4 file
  t.images = [];
  for (let k = 0; k < count; k++) {
    const mips = [], mc = r.i32();
    for (let j = 0; j < mc; j++) {
      if (t.video) { r.i32(); r.i32(); r.cstr(); r.i32(); }   // video mipmaps: three numbers and a text first
      const w = r.i32(), h = r.i32();
      if (deep) r.i32();
      let packed = 0, full = 0;
      if (v >= 2) { packed = r.i32(); full = r.i32(); }
      let data = r.bytes(r.i32());
      if (packed) data = lz4(data, full);
      mips.push({ w, h, data });
    }
    t.images.push(mips);
  }
  // TEXB0003 has no video number, and a TEXB0004 one may say 0 for an MP4 (3714466840: flag 0x20, video
  // number 0, the mipmap a 4K MP4). So a mipmap that is an MP4 file ("ftyp" at byte 4) is a video.
  const m0 = t.images[0] && t.images[0][0] && t.images[0][0].data;
  if (!t.video && m0 && m0.length > 8 && m0[4] === 0x66 && m0[5] === 0x74 && m0[6] === 0x79 && m0[7] === 0x70) t.video = 1;
  // A sprite sheet: "TEXS0001" to "TEXS0003", the frame count, (v3: frame width and height), then per
  // frame: image, frame time, x, y and two axis vectors (32 bytes).
  if (r.p + 13 <= r.u8.length && r.u8[r.p] === 0x54 && r.u8[r.p + 3] === 0x53) {
    const sv = +r.cstr().slice(4), n = r.i32();
    let fw = 0, fh = 0;
    if (sv >= 3) { fw = r.i32(); fh = r.i32(); }
    const f = [];
    for (let i = 0; i < n && r.p + 32 <= r.u8.length; i++) {
      const image = r.i32(), time = r.v.getFloat32(r.p, true); r.p += 4;
      const num = o => sv >= 2 ? r.v.getFloat32(r.p + o, true) : r.v.getInt32(r.p + o, true);   // TEXS0001: whole numbers
      const x = num(0), y = num(4), w = num(8), h = num(20);
      r.p += 24;
      f.push({ image, time, x, y, w, h });
    }
    if (f.length) t.sheet = { frames: f.length, w: fw || f[0].w, h: fh || f[0].h, list: f };
  }
  return t;
}


// ---- files: the package first, then loose files, then livewall's own base files ------

const q = new URLSearchParams(location.search);
// Scenes rely on files from Wallpaper Engine's own assets folder. livewall never reads that folder
// (the user's decision, 2026-12-16): its own versions in base.js stand in for every one of them
// (docs/BASE_FILES.md).
const sceneUrl = q.get('scene') || './';
// Where the system's font files are (Windows' Fonts folder), for text layers set to a system font.
const fontsUrl = q.get('fonts') || '';
// clock=<ms since 1970>: the page's clock starts at that moment, so scenes that follow the time of day
// (day and night pictures, clocks, "time adaptive" colours) can be shown, and compared, as at that time.
// With at=<s> the scene is stepped to that time at once, so the clock follows scene time instead of the
// real one and reads <clock> at the frame drawn: scripts that wait for Date.now() to move on (Pixels'
// log and number panels change once a second) then do what they did by that time.
const pageClock = { sceneTime: false };
{
  const at = +q.get('clock'), atScene = +q.get('at') || 0;
  if (at || q.has('at')) {
    const D = Date, off = (at || D.now()) - D.now(), base = at || D.now();
    const now = () => pageClock.sceneTime ? Math.round(base + (time - atScene) * 1000) : D.now() + off;
    window.Date = class extends D { constructor(...a) { if (a.length) super(...a); else super(now()); } static now() { return now(); } };
  }
}
let pkg = null, pkgUrl = null, pkgAgain = null;
// Once the scene runs, the files it was built from are on the graphics card or parsed, and keeping
// them cost about 30 MB of memory on Momo Ayase and Angel (FINDINGS.md, 2026-12-14). A file wanted
// later (a script's createLayer) reads the package again.
function forgetFiles() { fileCache.clear(); pkg = null; }

async function fetchBytes(url) {
  try { const r = await fetch(url); return r.ok ? new Uint8Array(await r.arrayBuffer()) : null; } catch { return null; }
}
// A file's path as part of an address: each part escaped whole, so "#", "?", "%" and "&" in names
// ("Material #55.json") stay part of the name.
const urlPath = path => path.split('/').map(encodeURIComponent).join('/');
const fileCache = new Map();
function getFile(path) {
  path = path.replace(/\\/g, '/');
  if (!fileCache.has(path)) fileCache.set(path, (async () => {
    if (!pkg && pkgUrl) await (pkgAgain || (pkgAgain = fetchBytes(pkgUrl).then(b => {
      pkg = b ? readPkg(b.buffer) : null; pkgAgain = null; report.reread++;
      if (!pkg) pkgUrl = null;                 // gone: stop asking
    })));
    if (pkg && pkg.has(path)) return pkg.get(path);
    let b = await fetchBytes(sceneUrl + urlPath(path));
    if (!b && path in BASE_FILES) { b = new TextEncoder().encode(BASE_FILES[path]); report.fromBase.push(path); }
    return b;
  })());
  return fileCache.get(path);
}
async function getText(path) {
  const b = await getFile(path);
  return b ? new TextDecoder().decode(b).replace(/^﻿/, '').replace(/\r\n?/g, '\n') : null;
}
// Some of Wallpaper Engine's JSON files have // comments and trailing commas.
function parseLoose(text) {
  try { return JSON.parse(text); } catch { /* fall through */ }
  let out = '';
  for (let i = 0; i < text.length;) {
    const c = text[i];
    if (c === '"') {
      let j = i + 1;
      while (j < text.length && text[j] !== '"') j += text[j] === '\\' ? 2 : 1;
      out += text.slice(i, j + 1); i = j + 1;
    } else if (c === '/' && text[i + 1] === '/') { while (i < text.length && text[i] !== '\n') i++; }
    else if (c === '/' && text[i + 1] === '*') { const e = text.indexOf('*/', i + 2); i = e < 0 ? text.length : e + 2; }
    // A number with a leading zero ("range":[0,01] in 3601699317's shift_hue): Wallpaper Engine reads
    // it, and the setting it names ("Speed") only works when the line is read.
    else if (c === '0' && /\d/.test(text[i + 1] || '') && !/[\w.]/.test(out[out.length - 1] || '')) i++;
    else { out += c; i++; }
  }
  return JSON.parse(out.replace(/,(\s*[\]}])/g, '$1'));
}
async function getJson(path) {
  const t = await getText(path);
  if (t == null) { missing('file not found: ' + path); return null; }
  return parseLoose(t);
}

// ---- values: plain, bound to a user setting, or driven by a script ---------------------------

let props = {};
function val(x) {
  if (x && typeof x === 'object' && 'value' in x) {
    // A 'text' setting is only a label in the settings panel: a value bound to it keeps its own (Pixels binds
    // an empty text layer to one whose stored value is false; Wallpaper Engine shows nothing).
    if (typeof x.user === 'string' && props[x.user] && 'value' in props[x.user] && props[x.user].type !== 'text') return props[x.user].value;
    if (x.user && typeof x.user === 'object') {          // shown when a setting equals a value
      const p = props[x.user.name];
      return p ? String(p.value) === String(x.user.condition) : x.value;
    }
    return x.value;
  }
  return x;
}
// The numbers in a text like "0 0 1". The same few texts are read over and over, so they are remembered
// (all are forgotten once in a while: a script can make new ones without end). Copy it before changing it.
const readNumbers = new Map();
function numbers(text) {
  let a = readNumbers.get(text);
  if (!a) {
    if (readNumbers.size > 4000) readNumbers.clear();
    readNumbers.set(text, a = text.trim().split(/\s+/).map(Number));
  }
  return a;
}
function vec(x, def) {
  x = val(x);
  if (x == null) return def;
  if (typeof x === 'number' || typeof x === 'boolean') return [+x, +x, +x];
  const a = numbers(String(x)).slice();
  while (def && a.length < def.length) a.push(def[a.length]);
  return a;
}
// A value the user (through the scene's settings), a script or keyframes can change while the scene runs.
function changeable(x) { return !!x && typeof x === 'object' && (x.user != null || x.script != null || x.animation != null); }
// A hidden layer is loaded anyway if it, or a parent, could be shown later.
function mayShow(n) { for (let p = n; p; p = p.parent) if (changeable(p.o.visible)) return true; return loadHidden; }

function bool(x, def) { x = val(x); return x == null ? def : !!x; }
function num(x, def) { x = val(x); return x == null ? def : +x; }

// ---- WebGL 2 -----------------------------------------------------------------

const canvas = document.getElementById('scene');
const gl = canvas.getContext('webgl2', { alpha: false, antialias: false, depth: false, premultipliedAlpha: false });
const s3tc = gl.getExtension('WEBGL_compressed_texture_s3tc');
const anisotropic = gl.getExtension('EXT_texture_filter_anisotropic');
const ANISOTROPY = anisotropic ? Math.min(8, gl.getParameter(anisotropic.MAX_TEXTURE_MAX_ANISOTROPY_EXT)) : 1;
const floatTargets = gl.getExtension('EXT_color_buffer_float');
gl.getExtension('OES_texture_float_linear');

// ---- textures ----------------------------------------------------------------

let stillCount = 0;                          // numbers for pictures that never change (see "effects that stand still")
const textures = new Map();
function texture(name, clamp) {
  const key = name + (clamp ? '|c' : '');
  if (!textures.has(key)) textures.set(key, loadTexture(name, clamp).catch(e => { missing('texture failed: ' + name + ' (' + e.message + ')'); return null; }));
  return textures.get(key);
}
async function loadTexture(name, clamp) {
  const b = await getFile('materials/' + name + '.tex');
  if (!b) return sourceTexture(name, clamp);
  const t = readTex(b.buffer.slice(b.byteOffset, b.byteOffset + b.byteLength));
  if (t.video) return videoTexture(t, clamp);
  if (t.flags & 0x40) { missing('colour lookup table texture'); return null; }
  // A texture made from a GIF holds several pictures (atlases of frames), and its sprite sheet says
  // which picture each frame is on: all are uploaded.
  if (t.images.length > 1 && !t.sheet) missing('texture with several pictures and no frame list (first shown)');
  const pics = [];
  for (const mips of t.sheet ? t.images : t.images.slice(0, 1)) { const u = await uploadMips(t, mips, clamp); if (!u) return null; pics.push(u); }
  const { tex, w, h, fmt, levels, nearest } = pics[0];
  // The picture may sit in the top-left of a bigger texture: res is (texture w, h, picture w, h).
  // Each picture has its own size (3113752188: 6609×6417, then 6609×2139), so a frame on a later
  // picture is placed by that picture's size (sizes).
  return { tex, still: pics.length > 1 ? 0 : ++stillCount, texs: pics.length > 1 ? pics.map(u => u.tex) : null, sizes: pics.length > 1 ? pics.map(u => [u.w, u.h]) : null, fmt, res: [w, h, t.imgW, t.imgH], u: t.imgW / w, v: t.imgH / h, w: t.imgW, h: t.imgH, mips: levels, sheet: t.sheet || null, nearest, flags: t.flags };
}
// A texture Wallpaper Engine has not compiled: its source picture with the settings for it
// ("<name>.tex-json": clampuvs, nomip, nointerpolation). 33 of the 312 in WE's assets come only so,
// such as the refraction effect's default normal map.
async function sourceTexture(name, clamp) {
  for (const ext of ['png', 'jpg', 'jpeg']) {
    const b = await getFile('materials/' + name + '.' + ext);
    if (!b) continue;
    const j = parseLoose((await getText('materials/' + name + '.tex-json')) || '{}') || {};
    const t = { file: 0, format: 0, nomip: !!j.nomip, flags: (j.nointerpolation ? 1 : 0) | (j.clampuvs ? 2 : 0) };
    const u = await uploadMips(t, [{ data: b }], clamp);
    if (!u) return null;
    return { tex: u.tex, still: ++stillCount, texs: null, fmt: u.fmt, res: [u.w, u.h, u.w, u.h], u: 1, v: 1, w: u.w, h: u.h, mips: u.levels, sheet: null, nearest: u.nearest, flags: t.flags };
  }
  if (name in BASE_TEXTURES) return baseTexture(name, clamp);
  missing('texture not found: ' + name);
  return null;
}
// One of livewall's own small textures (base.js), made in code.
async function baseTexture(name, clamp) {
  const { w, h, rgba, flags = 0, nomip = false, fmt = 0, sheet = null, levels = null } = await BASE_TEXTURES[name]();
  report.fromBase.push('materials/' + name);
  const tex = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, tex);
  gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
  // One- and two-channel pictures (r8, rg88) are kept with as many channels on the graphics card,
  // as Wallpaper Engine's are: a 1024 x 1024 fog sheet is then 1 MB, not 4.
  const n = fmt === 9 ? 1 : fmt === 8 ? 2 : 4;
  let px = rgba;
  if (n < 4) { px = new Uint8Array(w * h * n); for (let i = 0, j = 0; i < px.length; i += n, j += 4) for (let c = 0; c < n; c++) px[i + c] = rgba[j + c]; }
  const [inner, layout] = n === 1 ? [gl.R8, gl.RED] : n === 2 ? [gl.RG8, gl.RG] : [gl.RGBA8, gl.RGBA];
  gl.texImage2D(gl.TEXTURE_2D, 0, inner, w, h, 0, layout, gl.UNSIGNED_BYTE, px);
  // A picture with its own smaller copies (the random pictures: Wallpaper Engine's own) gets those;
  // the rest get mipmaps made.
  if (levels) {
    levels.slice(1).forEach((m, i) => gl.texImage2D(gl.TEXTURE_2D, i + 1, gl.RGBA8, m.w, m.h, 0, gl.RGBA, gl.UNSIGNED_BYTE, m.rgba));
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAX_LEVEL, levels.length - 1);   // they stop at 4 x 4
  } else if (!nomip) gl.generateMipmap(gl.TEXTURE_2D);
  const near = !!(flags & 1), wrap = clamp || (flags & 2) ? gl.CLAMP_TO_EDGE : gl.REPEAT;
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, near ? gl.NEAREST : nomip ? gl.LINEAR : gl.LINEAR_MIPMAP_LINEAR);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, near ? gl.NEAREST : gl.LINEAR);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, wrap);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, wrap);
  return { tex, still: ++stillCount, texs: null, fmt, res: [w, h, w, h], u: 1, v: 1, w, h, mips: levels ? levels.length : nomip ? 1 : 1 + Math.floor(Math.log2(Math.max(w, h))), sheet, nearest: near, flags };
}
async function uploadMips(t, mips, clamp) {
  const tex = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, tex);
  gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
  let w = mips[0].w, h = mips[0].h, fmt = t.format, levels = mips.length;
  if (t.file !== -1) {                                   // a whole PNG/JPEG
    const bmp = await createImageBitmap(new Blob([mips[0].data]), { premultiplyAlpha: 'none', colorSpaceConversion: 'none' });
    // Other textures load while this one decodes and leave theirs bound: bind ours again, or the
    // picture lands in whichever texture was bound last.
    gl.bindTexture(gl.TEXTURE_2D, tex);
    gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
    w = bmp.width; h = bmp.height; fmt = 0;
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, gl.RGBA, gl.UNSIGNED_BYTE, bmp);
    bmp.close();
    // The file's own smaller copies are used, as the file stores them for Wallpaper Engine to sample
    // (3013702907: five, its cut-outs drawn about 19 times smaller; the scene moved 13.78 -> 13.71).
    // A file with only one picture gets mipmaps made.
    levels = t.nomip ? 1 : mips.length;
    if (!t.nomip && mips.length > 1) {
      for (let i = 1; i < mips.length; i++) {
        const m = await createImageBitmap(new Blob([mips[i].data]), { premultiplyAlpha: 'none', colorSpaceConversion: 'none' });
        gl.bindTexture(gl.TEXTURE_2D, tex);
        gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
        gl.texImage2D(gl.TEXTURE_2D, i, gl.RGBA8, gl.RGBA, gl.UNSIGNED_BYTE, m);
        m.close();
      }
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAX_LEVEL, mips.length - 1);
    } else if (!t.nomip) { gl.generateMipmap(gl.TEXTURE_2D); levels = 2; }
  } else if (fmt === 4 || fmt === 6 || fmt === 7) {
    const f = { 4: 'COMPRESSED_RGBA_S3TC_DXT5_EXT', 6: 'COMPRESSED_RGBA_S3TC_DXT3_EXT', 7: 'COMPRESSED_RGBA_S3TC_DXT1_EXT' }[fmt];
    if (!s3tc) { missing('DXT textures (no S3TC in this browser)'); return null; }
    mips.forEach((m, i) => gl.compressedTexImage2D(gl.TEXTURE_2D, i, s3tc[f], m.w, m.h, 0, m.data));
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAX_LEVEL, mips.length - 1);
  } else {
    const f = { 0: [gl.RGBA8, gl.RGBA], 8: [gl.RG8, gl.RG], 9: [gl.R8, gl.RED] }[fmt];
    if (!f) { missing('texture format ' + fmt); return null; }
    mips.forEach((m, i) => gl.texImage2D(gl.TEXTURE_2D, i, f[0], m.w, m.h, 0, f[1], gl.UNSIGNED_BYTE, m.data));
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAX_LEVEL, mips.length - 1);
  }
  const wrap = clamp || (t.flags & 2) ? gl.CLAMP_TO_EDGE : gl.REPEAT;
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, wrap);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, wrap);
  const nearest = t.flags & 1;
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, nearest ? gl.NEAREST : levels > 1 ? gl.LINEAR_MIPMAP_LINEAR : gl.LINEAR);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, nearest ? gl.NEAREST : gl.LINEAR);
  // Wallpaper Engine samples textures from files anisotropically, up to 8 times (its sampler for them,
  // 0x140099980 called from the texture loader; FINDINGS.md). Render targets stay trilinear.
  if (!nearest && anisotropic) gl.texParameterf(gl.TEXTURE_2D, anisotropic.TEXTURE_MAX_ANISOTROPY_EXT, ANISOTROPY);
  return { tex, w, h, fmt, levels, nearest: !!nearest };
}

// A new cover (or none: null). The one before stays as "$mediaPreviousThumbnail", which scenes fade from
// (wallpaper64.exe 0x1401A3D6B: at each change it hands the last cover on under that name).
function setCover(src) {
  const cur = '$mediaThumbnail', prev = '$mediaPreviousThumbnail', t = SYSTEM_TEXTURES.get(cur);
  setSystemTexture(prev, null);
  if (t) { SYSTEM_TEXTURES.delete(cur); SYSTEM_TEXTURES.set(prev, t); }
  setSystemTexture(cur, src);
}
// Textures the program supplies by name: a pass's `usertextures` entry of type "system" puts one in its
// slot (3554354268's cover frame binds "$mediaThumbnail" to slot 1 of a blend effect). Kept up to date
// by setSystemTexture; until one is set the slot is blank.
const SYSTEM_TEXTURES = new Map();
function setSystemTexture(name, src) {
  let t = SYSTEM_TEXTURES.get(name);
  if (!src) { if (t) { gl.deleteTexture(t.tex); SYSTEM_TEXTURES.delete(name); } return; }
  if (!t) { t = { tex: gl.createTexture(), fmt: 0 }; SYSTEM_TEXTURES.set(name, t); }
  gl.bindTexture(gl.TEXTURE_2D, t.tex);
  gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL, false);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, gl.RGBA, gl.UNSIGNED_BYTE, src);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
  Object.assign(t, { res: [src.width, src.height, src.width, src.height], u: 1, v: 1, w: src.width, h: src.height });
}
// A pass's user textures. A user setting (a "scenetexture" property: the picture the user picked)
// replaces the slot's file; none picked keeps the file. A system texture is returned per slot (system)
// and replaces the file only while the program has one: 2938612768's full-screen cover layer shows its
// own picture until a cover arrives (2.7 against Wallpaper Engine; blank there instead scored 81).
function withUserTextures(textures, user) {
  const out = textures.slice(), system = [];
  (user || []).forEach((u, k) => {
    if (!u) return;
    if (typeof u === 'string') { const p = props[u]; if (p && typeof p.value === 'string' && p.value) out[k] = p.value; }
    else if (u.type === 'system' && typeof u.name === 'string') system[k] = u.name;
    else missing('user texture of type ' + u.type);
  });
  return { textures: out, system };
}

// A video texture: the MP4 plays muted and looping in a video element, and each new frame is copied
// into the texture (updateVideos, once a frame).
const videos = [];
function videoTexture(t, clamp) {
  const el = document.createElement('video');
  el.muted = true; el.loop = true; el.playsInline = true; el.preload = 'auto';
  el.src = URL.createObjectURL(new Blob([t.images[0][0].data], { type: 'video/mp4' }));
  const tex = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, tex);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, 1, 1, 0, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array(4));
  const wrap = clamp || (t.flags & 2) ? gl.CLAMP_TO_EDGE : gl.REPEAT;
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, wrap);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, wrap);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
  const w = t.imgW, h = t.imgH, v = { el, tex, shown: -1, sized: false, ended: [] };
  el.addEventListener('ended', () => v.ended.forEach(f => f()));
  el.addEventListener('timeupdate', () => { if (el.loop && el.currentTime < v.last) v.ended.forEach(f => f()); v.last = el.currentTime; });
  videos.push(v);
  el.play().catch(() => {});
  return { tex, fmt: 0, res: [w, h, w, h], u: 1, v: 1, w, h, mips: 1, sheet: null, video: v };
}
function updateVideos() {
  for (const v of videos) {
    const el = v.el;
    if (el.readyState < 2 || el.currentTime === v.shown) continue;
    gl.bindTexture(gl.TEXTURE_2D, v.tex);
    gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL, false);
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, gl.RGBA, gl.UNSIGNED_BYTE, el);
    v.shown = el.currentTime;
  }
}

// ---- render targets ----------------------------------------------------------

const FORMATS = {
  rgba8888: () => [gl.RGBA8, gl.RGBA, gl.UNSIGNED_BYTE],
  rgba_backbuffer: () => [gl.RGBA8, gl.RGBA, gl.UNSIGNED_BYTE],
  r8: () => [gl.R8, gl.RED, gl.UNSIGNED_BYTE],
  rg88: () => [gl.RG8, gl.RG, gl.UNSIGNED_BYTE],
  r16f: () => floatTargets ? [gl.R16F, gl.RED, gl.HALF_FLOAT] : null,
  rg1616f: () => floatTargets ? [gl.RG16F, gl.RG, gl.HALF_FLOAT] : null,
  rgba16161616f: () => floatTargets ? [gl.RGBA16F, gl.RGBA, gl.HALF_FLOAT] : null,
};
function makeTarget(w, h, format) {
  const f = (FORMATS[format] || FORMATS.rgba8888)() || FORMATS.rgba8888();
  w = Math.max(1, Math.round(w)); h = Math.max(1, Math.round(h));
  const tex = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, tex);
  gl.texImage2D(gl.TEXTURE_2D, 0, f[0], w, h, 0, f[1], f[2], null);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
  const fb = gl.createFramebuffer();
  gl.bindFramebuffer(gl.FRAMEBUFFER, fb);
  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, tex, 0);
  return { tex, fb, w, h, res: [w, h, w, h], u: 1, v: 1, fmt: 0, mips: 1, target: true };
}
function freeTarget(t) { if (t) { gl.deleteTexture(t.tex); gl.deleteFramebuffer(t.fb); } }

// Short-lived targets for effect passes, kept between frames by size.
const pool = new Map();
function takeTemp(w, h, format = 'rgba8888') {
  const key = Math.round(w) + 'x' + Math.round(h) + format, list = pool.get(key);
  return list && list.length ? list.pop() : Object.assign(makeTarget(w, h, format), { key });
}
// Point or smooth sampling for a target (pooled targets are shared, so this is set on every use).
function setFilter(t, point) {
  const f = point ? gl.NEAREST : gl.LINEAR;
  gl.bindTexture(gl.TEXTURE_2D, t.tex);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, f);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, f);
}
function giveTemp(t) { if (t && t.key && !t.kept) { t.unused = 0; if (!pool.has(t.key)) pool.set(t.key, []); pool.get(t.key).push(t); } }
// Once a frame: targets no frame has used for a while are freed. A layer that grows is drawn at a new size in
// every frame, and left one behind for each size it ever had: 1.9 GB on the graphics card in 4 seconds of one
// scene (FINDINGS.md 2026-12-25). The last one given back is taken first, so the unused ones are in front.
const UNUSED_FRAMES = 2;
function freeUnused() {
  for (const [key, list] of pool) {
    let old = 0;
    for (const t of list) if (++t.unused > UNUSED_FRAMES) old++;
    if (old) for (const t of list.splice(0, old)) freeTarget(t);
    if (!list.length) pool.delete(key);
  }
}

// ---- Wallpaper Engine shaders in WebGL 2 ------------------------------------------
// The shaders are GLSL with a few portable names from the docs (texSample2D, CAST3, frac, saturate,
// mul, ...), "attribute"/"varying", gl_FragColor, #include and [COMBO] lines. This turns one into
// GLSL ES 3.00 by putting our own definitions of those names in front.

const PRELUDE = `
#define GLSL 1
#define texSample2D texture
#define texSample2DLod textureLod
#define texSample3D texture
#define sampler2DComparison sampler2DShadow
#define texSample2DCompare(s, uv, z) vec4(texture(s, vec3(uv, z)))
#define CAST2(x) vec2(x)
#define CAST3(x) vec3(x)
#define CAST4(x) vec4(x)
#define CAST3X3(x) mat3(x)
#define CASTI(x) int(x)
#define CASTU(x) uint(x)
#define CASTF(x) float(x)
#define frac fract
#define saturate(x) clamp(x, 0.0, 1.0)
#define atan2 atan
#define ddx dFdx
#define ddy dFdy
#define lerp mix
#define fmod wl_fmod
#define log10(x) (log2(x) * 0.30102999566)
#define mul(a, b) ((b) * (a))
#define HINT_LOOP
#define DECLARE_SAMPLER2D_PARAMETER(n) sampler2D n
#define MAKE_SAMPLER2D_ARGUMENT(n) n
#define MapTexCoordToFrameBuffer(uv) (uv)
#define texture2D texture
#define sampler2DBackBuffer sampler2D
#define texSample2DBackBuffer(s, u, r) texture(s, (u))
#define texLoad2D(s, u, r) texelFetch(s, ivec2((u) * (r)), 0)
float wl_pow(float a, float b) { return a == 0.0 && b == 0.0 ? 1.0 : pow(a, b); }
vec2 wl_pow(vec2 a, vec2 b) { return mix(pow(a, b), vec2(1.0), equal(abs(a) + abs(b), vec2(0.0))); }
vec3 wl_pow(vec3 a, vec3 b) { return mix(pow(a, b), vec3(1.0), equal(abs(a) + abs(b), vec3(0.0))); }
vec4 wl_pow(vec4 a, vec4 b) { return mix(pow(a, b), vec4(1.0), equal(abs(a) + abs(b), vec4(0.0))); }
vec2 wl_pow(vec2 a, float b) { return wl_pow(a, vec2(b)); }
vec3 wl_pow(vec3 a, float b) { return wl_pow(a, vec3(b)); }
vec4 wl_pow(vec4 a, float b) { return wl_pow(a, vec4(b)); }
float wl_pow(float a, int wl_n) { return wl_pow(a, float(wl_n)); }
vec2 wl_pow(vec2 a, int wl_n) { return wl_pow(a, vec2(wl_n)); }
vec3 wl_pow(vec3 a, int wl_n) { return wl_pow(a, vec3(wl_n)); }
vec4 wl_pow(vec4 a, int wl_n) { return wl_pow(a, vec4(wl_n)); }
#define pow wl_pow
#define float2 vec2
#define float3 vec3
#define float4 vec4
#define float2x2 mat2
#define float3x3 mat3
#define float4x4 mat4
#define int2 ivec2
#define int3 ivec3
#define int4 ivec4
#define uint2 uvec2
#define uint3 uvec3
#define uint4 uvec4
#define bool2 bvec2
#define bool3 bvec3
#define bool4 bvec4
float wl_fmod(float a, float b) { return a - b * trunc(a / b); }
vec2 wl_fmod(vec2 a, vec2 b) { return a - b * trunc(a / b); }
vec3 wl_fmod(vec3 a, vec3 b) { return a - b * trunc(a / b); }
vec4 wl_fmod(vec4 a, vec4 b) { return a - b * trunc(a / b); }
vec2 wl_fmod(vec2 a, float b) { return a - b * trunc(a / b); }
vec3 wl_fmod(vec3 a, float b) { return a - b * trunc(a / b); }
vec4 wl_fmod(vec4 a, float b) { return a - b * trunc(a / b); }
int wl_fmod(int a, int b) { return a % b; }
uint wl_fmod(uint a, uint b) { return a % b; }
vec4 wl_tex2D(sampler2D s, vec2 uv) { return texture(s, uv); }
vec4 wl_tex2D(sampler2D s, vec3 uv) { return texture(s, uv.xy); }
vec4 wl_tex2D(sampler2D s, vec4 uv) { return texture(s, uv.xy); }
`;
// Direct3D's clip(x): drop the pixel when any part of x is below 0 (fragment shaders only).
const CLIP = `void wl_clip(float x) { if (x < 0.0) discard; }
void wl_clip(vec2 x) { if (any(lessThan(x, vec2(0.0)))) discard; }
void wl_clip(vec3 x) { if (any(lessThan(x, vec3(0.0)))) discard; }
void wl_clip(vec4 x) { if (any(lessThan(x, vec4(0.0)))) discard; }
#define clip wl_clip
`;
const PRELUDE_NAMES =new Set([...PRELUDE.matchAll(/#define (\w+)/g)].map(m => m[1]));

async function withIncludes(src, seen = new Set()) {
  const parts = src.split(/^[ \t]*#include[ \t]+"([^"]+)"[^\n]*$/m);
  let out = parts[0];
  for (let i = 1; i < parts.length; i += 2) {
    const name = parts[i];
    if (!seen.has(name)) {
      seen.add(name);
      const inc = await getText('shaders/' + name);
      if (inc == null) missing('shader include not found: ' + name);
      else out += await withIncludes(inc, seen);
    }
    out += parts[i + 1];
  }
  return out;
}

// What a shader declares: [COMBO] defaults and the JSON after each uniform.
function shaderInfo(src) {
  const combos = {}, uniforms = {};
  for (const m of src.matchAll(/\/\/\s*\[COMBO\]\s*(\{.*\})/g)) {
    try { const c = parseLoose(m[1]); if (c.combo) combos[c.combo.toUpperCase()] = c.default || 0; } catch { /* ignore */ }
  }
  for (const m of src.matchAll(/^[ \t]*uniform\s+(?:(?:lowp|mediump|highp)\s+)?\w+\s+(\w+)[^;\n]*;[ \t]*(?:\/\/[ \t]*(\{.*\}))?/gm)) {
    let a = {};
    if (m[2]) try { a = parseLoose(m[2]); } catch { /* ignore */ }
    uniforms[m[1]] = a;
  }
  return { combos, uniforms };
}

const shaderSources = new Map();
function loadShader(name) {
  if (!shaderSources.has(name)) shaderSources.set(name, (async () => {
    const vs = await getText('shaders/' + name + '.vert'), fs = await getText('shaders/' + name + '.frag');
    if (vs == null || fs == null) { missing('shader not found: ' + name); return null; }
    const v = balanceIfs(await withIncludes(vs)), f = balanceIfs(await withIncludes(fs));
    const iv = shaderInfo(v), iff = shaderInfo(f);
    return { name, vs: v, fs: f, combos: { ...iv.combos, ...iff.combos }, uniforms: { ...iv.uniforms, ...iff.uniforms } };
  })());
  return shaderSources.get(name);
}

// Wallpaper Engine's preprocessor passes over an #endif that closes nothing (Simple Audio Bars,
// workshop 3082978660, has one after its last #if block) and closes blocks left open at the end.
function balanceIfs(src) {
  let depth = 0;
  const lines = src.split('\n').map(l => {
    if (/^[ \t]*#[ \t]*if(n?def)?\b/.test(l)) depth++;
    else if (/^[ \t]*#[ \t]*endif\b/.test(l)) { if (!depth) return ''; depth--; }
    return l;
  });
  return lines.join('\n') + '\n#endif'.repeat(depth);
}

// GLSL ES errors on an unknown name in #if; Wallpaper Engine treats it as 0.
function fixIfs(src, known) {
  return src.replace(/^([ \t]*#[ \t]*(?:if|elif)\b)(.*)$/gm, (all, head, expr) =>
    head + expr.replace(/(\bdefined\s*\(\s*\w+\s*\)|\bdefined\s+\w+)|\b([A-Za-z_]\w*)\b/g,
      (m, d, id) => d ? d : (known.has(id) ? id : '0')));
}

// Whole numbers become decimals (2 → 2.0); an exponent stays whole (1e-6, not 1e-6.0: 2906937488's
// procedural noise failed to build on it).
const wholeToDecimal = t => t.replace(/(^|[^\w.])(?<![\d.][eE][-+])(\d+)(?![\w.])/g, '$1$2.0');

// Wallpaper Engine's compiler takes "2 * x" with x a float; GLSL ES doesn't. On the lines the
// compiler rejects, whole numbers (outside [] indexes) become decimals, and it tries again.
function compileFixing(type, src) {
  let s = null, last = '';
  overloaded.clear();
  for (let tries = 0; tries < 12; tries++) {
    if (s) gl.deleteShader(s);
    s = gl.createShader(type); gl.shaderSource(s, src); gl.compileShader(s);
    s.fixedSrc = src;
    if (gl.getShaderParameter(s, gl.COMPILE_STATUS)) return s;
    const log = gl.getShaderInfoLog(s) || '';
    const errs = [...log.matchAll(/ERROR: \d+:(\d+):([^\n]*)/g)].map(m => [+m[1] - 1, m[2]]);
    const key = errs.map(e => e.join()).join('|');
    if (!errs.length || key === last) return s;
    last = key;
    const lines = src.split('\n'), noMatch = new Set(), noMatchBuiltin = new Set(), written = new Set();
    // (our own wl_ helpers are left alone by these rules)
    const intNames = new Set([...src.matchAll(/\bint\s+(\w+)/g)].map(m => m[1]).filter(n => !n.startsWith('wl_')));
    for (const [i, msg] of errs) {
      if (lines[i] == null || /^\s*#/.test(lines[i])) continue;
      if (/boolean expression expected/.test(msg)) { lines[i] = boolIfs(lines[i]); continue; }   // if (x) with a number x
      // const float x = pow(u_value, 2.0): Direct3D allows a const set from a uniform. Inside a function
      // the const goes; at the top of the shader it becomes a #define (a global's starting value must be
      // a constant in GLSL ES).
      if (/assigning non-constant to 'const/.test(msg)) { lines[i] = lines[i].replace(/\bconst\s+/, ''); continue; }
      const global = /^\s*(?:(?:lowp|mediump|highp)\s+)?\w+\s+(\w+)\s*=\s*(.+?);\s*(\/\/.*)?$/.exec(lines[i]);
      if (/global variable initializers must be constant/.test(msg) && global) { lines[i] = '#define ' + global[1] + ' (' + global[2] + ')'; continue; }
      // float log10(float x) { ... }: the shader's own function with the name of one of our macros.
      const own = /^\s*\w+\s+(\w+)\s*\(/.exec(lines[i]);
      if (/syntax error/.test(msg) && own && PRELUDE_NAMES.has(own[1])) { lines[i] = '#undef ' + own[1] + '\n' + lines[i]; continue; }
      // v_TexCoord.y = ...: Direct3D lets a pixel shader change its inputs (writableInput).
      const input = /can't modify an input "(\w+)"/.exec(msg);
      if (input) { written.add(input[1]); continue; }
      // max(0.0, someVec3), mix(vec4, vec3, t): Direct3D widens the number and cuts the longer vector.
      const builtin = /'(\w+)' : no matching overloaded function found/.exec(msg);
      if (builtin && MIXED_BUILTINS[builtin[1]] && !overloaded.has(builtin[1])) { noMatchBuiltin.add(builtin[1]); continue; }
      const nm = /'(\w+)' : no matching overloaded function found/.exec(msg);
      // f(someVec4) where the shader's own f takes a vec2 (built-ins such as clamp(x, 0, 1) go on below)
      if (nm && !nm[1].startsWith('wl_') && !overloaded.has(nm[1]) && functionDefs(src, nm[1]).length) { noMatch.add(nm[1]); continue; }
      // A value of one number type met with another (2.0 * RESOLUTION, uint + 1, vec3 - vec2): Direct3D
      // converts it (mixOperands).
      const op = /wrong operand types - no operation '([^']+)' exists that takes a left-hand operand of type '([^']*)' and a right operand of type '([^']*)'/.exec(msg);
      // A longer vector variable in arithmetic with a shorter one (v_TexCoord, a vec4, in vec2 maths):
      // Direct3D works on its first parts, which for part-by-part maths is the same as using
      // v_TexCoord.xy where it stands. Variables of the longer type not already followed by . or [ are cut.
      if (op && !/^[^=!<>]?=$/.test(op[1])) {
        const lt = typeOf(op[2]), rt = typeOf(op[3]);
        if (lt && rt && lt.base === 'float' && rt.base === 'float' && lt.n > 1 && rt.n > 1 && lt.n !== rt.n) {
          const long = 'vec' + Math.max(lt.n, rt.n), n = Math.min(lt.n, rt.n);
          const cut = lines[i].replace(/(?<![.\w])([A-Za-z_]\w*)\b(?!\s*[.([])/g, (m, id) => declType(src, id) === long ? id + '.' + 'xyzw'.slice(0, n) : m);
          if (cut !== lines[i]) { lines[i] = cut; continue; }
        }
      }
      if (op) {
        const r = mixOperands(lines[i], op[1], typeOf(op[2]), typeOf(op[3]), src);
        if (r !== lines[i]) { lines[i] = r; continue; }
      }
      // 1 / 360.0 inside a #define used on the line (#define DEG2PCT 1 / 360.0): its whole numbers become
      // decimals, on the #define line itself.
      if (op && /int/.test(op[2] + op[3]) && /float/.test(op[2] + op[3])) {
        let changed = false;
        for (const id of new Set(lines[i].match(/\b[A-Za-z_]\w*\b/g) || [])) {
          const k = lines.findIndex(l => new RegExp('^[ \\t]*#[ \\t]*define[ \\t]+' + id + '[ \\t]+\\S').test(l));
          if (k < 0) continue;
          const m = new RegExp('^([ \\t]*#[ \\t]*define[ \\t]+' + id + '[ \\t]+)(.*?)([ \\t]*\\/\\/.*)?$').exec(lines[k]);
          if (!m || !/[-+*/]/.test(m[2])) continue;
          const body = wholeToDecimal(m[2]);
          if (body !== m[2]) { lines[k] = m[1] + body + (m[3] || ''); changed = true; }
        }
        if (changed) continue;
      }
      // A scalar read as a vector (x.r on a float): Direct3D allows it.
      const field = /'(\w+)' :\s+field selection requires structure, vector, or interface block/.exec(msg);
      if (field) {
        lines[i] = lines[i].replace(new RegExp('\\b([A-Za-z_]\\w*)\\.' + field[1] + '\\b', 'g'), (m, id) =>
          /^(float|int|uint|bool)$/.test(declType(src, id) || '') ? 'vec4(' + id + ').' + field[1] : m);
        continue;
      }
      // The same input declared twice ("varying vec2 v_TexCoord;" two times): Direct3D's build keeps one.
      if (/' : redefinition/.test(msg) && /^\s*(varying|uniform|in|out)\b[^;]*;\s*$/.test(lines[i])) { lines[i] = ''; continue; }
      // A texture read with longer coordinates (a vec4 v_TexCoord): Direct3D uses the first two.
      if (/'texture' : no matching overloaded function/.test(msg)) { lines[i] = lines[i].replace(/\b(?:texSample2D|texture)\s*\(/g, 'wl_tex2D('); continue; }
      const cut = /cannot convert from '[^']*?(\d)-component vector[^']*' to '[^']*?(?:(\d)-component vector|float)/.exec(msg);
      if (cut && (+cut[2] || 1) < +cut[1]) { lines[i] = truncate(lines[i], +cut[2] || 1); continue; }   // float x = someVec4;
      if (/cannot convert from '[^']*float' to '[^']*\bint'/.test(msg)) { lines[i] = toType(lines[i], 'int', src); continue; }   // int x = someFloat;
      const scalar = /cannot convert from '(?:[\w ]* )?(float|int|uint|bool)' to '(?:[\w ]* )?(float|int|uint|bool)'/.exec(msg);   // uint x = someInt;
      if (scalar && !/component/.test(msg)) { lines[i] = toType(lines[i], scalar[2], src); continue; }
      // uint < float: Direct3D compares them as floats.
      const mixed = /wrong operand types - no operation '([^']+)' exists that takes a left-hand operand of type '[^']*?\buint' and a right operand of type '[^']*float'/.exec(msg);
      if (mixed) {
        const op = mixed[1].replace(/[.*+?^${}()|[\]\\]/g, '\\$&');
        lines[i] = lines[i].replace(new RegExp('\\b([A-Za-z_]\\w*)(\\s*' + op + '\\s*)(?=[\\w.(])'), (m, id, o) => `float(${id})${o}`);
        continue;
      }
      const grow = /cannot convert from '[^']*float' to '[^']*?(\d)-component vector/.exec(msg);   // vec2 x = 1.0;
      if (grow) { lines[i] = lines[i].replace(/=\s*([^;=][^;]*);/, (m, v) => `= vec${grow[1]}(${v});`); continue; }
      const decimals = wholeToDecimal;
      lines[i] = lines[i].split(/(\[[^\]]*\])/).map((part, k) => k % 2 ?
        part.replace(/\bint\s*\(([^()]*(?:\([^()]*\)[^()]*)*)\)/g, (m, inner) => 'int(' + decimals(inner) + ')') :   // [int(x * 16)]
        decimals(part)
            .replace(/(\bint\s+)?(?<!\.)\b([A-Za-z_]\w*)\b(\s*(?:\+\+|--|\[|[-+*/%]?=(?!=)))?/g,   // whole-number variables, not .members or x *= ...
              (m, decl, id, after) => decl || after || !intNames.has(id) ? m : 'float(' + id + ')')).join('');
    }
    src = lines.join('\n');
    for (const name of written) src = writableInput(src, name);
    for (const name of noMatch) { overloaded.add(name); src = addOverloads(src, name); }
    for (const name of noMatchBuiltin) { overloaded.add(name); src = addBuiltinOverloads(src, name); }
  }
  return s;
}

// An input the shader writes to: the shader's uses of it go to an ordinary variable, wl_w_<name>, filled
// from the input at the start of main (the input keeps its name, which links it to the vertex shader).
function writableInput(src, name) {
  const declRe = new RegExp('^[ \\t]*(?:varying|in)\\s+(?:(?:lowp|mediump|highp)\\s+)?(\\w+)\\s+' + name + '\\s*;', 'm');
  const decl = declRe.exec(src);
  if (!decl || !/\bvoid\s+main\s*\(/.test(src)) return src;
  const mine = 'wl_w_' + name, use = new RegExp('\\b' + name + '\\b', 'g');
  const head = src.slice(0, decl.index + decl[0].length) + ' ' + decl[1] + ' ' + mine + ';';
  const rest = src.slice(decl.index + decl[0].length).split('\n')
    .map(l => /^[ \t]*(?:varying|in)\b/.test(l) ? l : l.replace(use, mine)).join('\n');
  src = head + rest;
  const main = /\bvoid\s+main\s*\(\s*(?:void)?\s*\)\s*\{/.exec(src);
  if (!main) return src;
  const at = main.index + main[0].length;
  return src.slice(0, at) + ' ' + mine + ' = ' + name + ';' + src.slice(at);
}

// float name[N] passed between the shaders, as vec4 wl_pk_name[(N + 3) / 4]: name[i] is read and
// written as wl_pk_name[(i) / 4][(i) % 4].
function packVarying(src, name) {
  const decl = new RegExp('^([ \\t]*varying\\s+(?:(?:lowp|mediump|highp)\\s+)?)float\\s+' + name + '\\s*\\[([^\\]]+)\\]\\s*;', 'm');
  if (!decl.test(src)) return src;
  src = src.replace(new RegExp(decl.source, 'gm'), (m, head, n) => head + 'vec4 wl_pk_' + name + '[((' + n + ') + 3) / 4];');
  let out = '', i = 0;
  for (let m; (m = new RegExp('\\b' + name + '\\s*\\[').exec(src.slice(i))) !== null;) {
    const open = i + m.index + m[0].length;
    let depth = 1, j = open;
    while (j < src.length && depth) { if (src[j] === '[') depth++; else if (src[j] === ']') depth--; j++; }
    const idx = src.slice(open, j - 1);
    out += src.slice(i, i + m.index) + 'wl_pk_' + name + '[int(' + idx + ') / 4][int(' + idx + ') % 4]';
    i = j;
  }
  return out + src.slice(i);
}

// Built-ins that Direct3D takes with arguments of different sizes: each argument count. Called with a
// mix GLSL ES has no version for, the shader gets wl_<name> for every mix of sizes (one family at a time:
// float and vec2-4, and for max, min and clamp also int and ivec2-4): a single number is widened, a longer
// vector cut to the shortest.
// dot(vec4, vec3) too (2975469561's fog): Direct3D cuts both to the shorter size; dot gives one number.
const MIXED_BUILTINS = { max: 2, min: 2, step: 2, mix: 3, clamp: 3, smoothstep: 3, dot: 2 };
function addBuiltinOverloads(src, name) {
  const arity = MIXED_BUILTINS[name], out = [];
  for (const [one, vec] of [['float', 'vec'], ['int', 'ivec']]) {
    if (one === 'int' && !/^(max|min|clamp)$/.test(name)) continue;   // GLSL has these three for whole numbers
    const types = [one, vec + 2, vec + 3, vec + 4], dim = t => t === one ? 1 : +t.slice(-1);
    let combos = [[]];
    for (let k = 0; k < arity; k++) combos = combos.flatMap(c => types.map(t => [...c, t]));
    for (const c of combos) {
      // mix's weight may stay a single number; otherwise everything takes the shortest vector's size.
      const vecs = c.map(dim).filter(d => d > 1), n = vecs.length ? Math.min(...vecs) : 1, rt = n === 1 ? one : vec + n;
      const args = c.map((t, k) => {
        const d = dim(t), id = 'wl_a' + k;
        if (name === 'mix' && k === 2 && d === 1) return id;
        return d === n ? id : d === 1 ? rt + '(' + id + ')' : id + '.' + 'xyzw'.slice(0, n);
      });
      out.push((name === 'dot' ? one : rt) + ' wl_' + name + '(' + c.map((t, k) => t + ' wl_a' + k).join(', ') + ') { return ' + name + '(' + args.join(', ') + '); }');
    }
  }
  out.push('#define ' + name + ' wl_' + name);
  const mark = src.indexOf('vec4 wl_tex2D(sampler2D s, vec4 uv)');
  const at = mark < 0 ? 0 : src.indexOf('\n', mark) + 1;
  return src.slice(0, at) + out.join('\n') + '\n' + src.slice(at);
}

// Direct3D cuts a longer vector down when a function takes a shorter one (and a vector given for a
// float gives its first part). GLSL ES matches types exactly, so a function of the shader's own that
// gets no match is given overloads taking the longer types, which pass on the first parts.
const overloaded = new Set();               // names already given overloads, per compile
const LONGER = { float: ['vec2', 'vec3', 'vec4'], vec2: ['vec3', 'vec4'], vec3: ['vec4'] };
const FIRST = { float: '.x', vec2: '.xy', vec3: '.xyz' };
function functionDefs(src, name) {
  return [...src.matchAll(new RegExp('^[ \\t]*(\\w+)[ \\t]+' + name + '[ \\t]*\\(([^)]*)\\)\\s*\\{', 'gm'))];
}
function addOverloads(src, name) {
  const defs = functionDefs(src, name), extra = [];
  let at = -1;
  for (const m of defs) {
    let depth = 0, i = m.index + m[0].length - 1;          // the end of the definition
    for (; i < src.length; i++) { if (src[i] === '{') depth++; else if (src[i] === '}' && --depth === 0) break; }
    at = Math.max(at, i + 1);
    const params = m[2].trim() ? m[2].split(',').map(p => p.trim().split(/\s+/)) : [];
    if (params.some(p => /^(out|inout)$/.test(p[0]))) continue;     // results can't be cut
    const parts = params.map(p => ({ t: p[p.length - 2], id: p[p.length - 1] }));
    let combos = [[]];
    for (const p of parts) combos = combos.flatMap(c => [p.t, ...(LONGER[p.t] || [])].map(o => [...c, o]));
    for (const c of combos.slice(1, 65)) {                            // the first is the original
      const args = parts.map((p, k) => c[k] === p.t ? p.id : p.id + FIRST[p.t]);
      extra.push(m[1] + ' ' + name + '(' + parts.map((p, k) => c[k] + ' ' + p.id).join(', ') + ') { ' +
        (m[1] === 'void' ? '' : 'return ') + name + '(' + args.join(', ') + '); }');
    }
  }
  return extra.length ? src.slice(0, at) + '\n' + extra.join('\n') + src.slice(at) : src;   // after it, so they can call it
}

// Direct3D keeps the first parts of a longer vector given to a shorter one.
function truncate(line, n) {
  const m = /^(.*?[^=!<>+\-*/])=(?!=)(.*?);(.*)$/.exec(line);
  return m ? m[1] + '= (' + m[2] + ').' + 'xyzw'.slice(0, n) + ';' + m[3] : line;
}

// Direct3D converts a value stored in a variable of another number type (a float into an int drops the
// fraction, as int() does). Every assignment on the line to a variable of that type gets the conversion.
function toType(line, t, src) {
  let done = false;
  const out = line.replace(/((?:\b(\w+)\s+)?\b([A-Za-z_]\w*)((?:\.\w+|\[[^\]]*\])*)\s*)([-+*/%]?=)(?!=)([^;]*);/g, (m, lhs, type, id, sub, op, rhs) => {
    const decl = type && type !== 'return' ? type : src && declType(src, id);
    const base = decl && (/^(float|int|uint|bool)$/.test(decl) ? decl : sub && /vec/.test(decl) ? { '': 'float', b: 'bool', i: 'int', u: 'uint' }[/^([biu]?)vec/.exec(decl)[1]] : null);
    if (src && base && base !== t) return m;
    done = true;
    // "float d = 0, w;" (2936703786's blur): only the first value is changed, not the names after it.
    let depth = 0, cut = rhs.length;
    for (let i = 0; i < rhs.length; i++) { const c = rhs[i]; if (c === '(' || c === '[') depth++; else if (c === ')' || c === ']') depth--; else if (c === ',' && !depth) { cut = i; break; } }
    return lhs + op + ' ' + t + '(' + rhs.slice(0, cut).trim() + ')' + rhs.slice(cut) + ';';
  });
  // A name declared with other types in other #if branches can hide the right one: then all of them.
  return done ? out : src ? toType(line, t) : line;
}

// ---- operands of different number types --------------------------------------------------------
// Direct3D converts the operands of an operator to one type: float if either is a float, else uint if
// either is a uint; a longer vector against a shorter one keeps its first parts; and % on floats is
// fmod (the remainder keeps the sign of the left side). GLSL ES has none of that, so the line that
// fails gets the conversions written out.
// A type from the compiler's message: "const int", "in highp 3-component vector of float".
function typeOf(t) {
  const m = /(?:(\d)-component vector of )?(float|int|uint|bool)\s*$/.exec(t);
  return m ? { n: +(m[1] || 1), base: m[2] } : null;
}
// The declared type of a name in the shader, or of a #define'd whole number.
function declType(src, id) {
  const m = new RegExp('\\b(float|int|uint|bool|[biu]?vec[234]|mat[234])\\s+' + id + '\\b').exec(src);
  return m ? m[1] : new RegExp('^[ \\t]*#[ \\t]*define[ \\t]+' + id + '[ \\t]+-?\\d+[ \\t]*$', 'm').test(src) ? 'int' : null;
}
function kindOf(text, src) {
  text = text.trim();
  if (/^-?\d+$/.test(text)) return { n: 1, base: 'int' };
  if (/^-?\d+u$/i.test(text)) return { n: 1, base: 'uint' };
  if (/^-?(\d+\.\d*|\.\d+)(e[+-]?\d+)?f?$/i.test(text)) return { n: 1, base: 'float' };
  const t = /^[A-Za-z_]\w*$/.test(text) && declType(src, text);
  if (!t) return null;
  const v = /^([biu]?)vec(\d)$/.exec(t);
  return v ? { n: +v[2], base: { '': 'float', b: 'bool', i: 'int', u: 'uint' }[v[1]] } : { n: 1, base: t };
}
// Where each use of the operator op is on the line, with the text of its two operands.
function operandSpans(line, op) {
  const out = [], word = /[\w.]/, assign = op.endsWith('=');
  for (let p = line.indexOf(op); p >= 0; p = line.indexOf(op, p + 1)) {
    const before = line[p - 1], after = line[p + op.length];
    if (!assign && (after === '=' || after === op[0] || before === op[0])) continue;   // *=, ++, --
    let j = p - 1;
    while (j >= 0 && line[j] === ' ') j--;
    if (j < 0 || /[=(,+\-*/%<>!?:&|]/.test(line[j])) continue;                          // unary minus
    while (j >= 0) {
      if (word.test(line[j])) j--;
      else if (line[j] === ')' || line[j] === ']') {
        const open = line[j] === ')' ? '(' : '[', close = line[j];
        let d = 0;
        for (; j >= 0; j--) { if (line[j] === close) d++; else if (line[j] === open && --d === 0) break; }
        j--;
      } else break;
    }
    const ls = j + 1;
    let k = p + op.length;
    while (line[k] === ' ') k++;
    const rs = k;
    if (assign) { let d = 0; for (; k < line.length; k++) { if ('([{'.includes(line[k])) d++; else if (')]}'.includes(line[k])) d--; else if (!d && (line[k] === ';' || line[k] === ',')) break; } }
    else {
      if ('-+!'.includes(line[k])) k++;
      while (k < line.length) {
        if (word.test(line[k])) k++;
        else if (line[k] === '(' || line[k] === '[') {
          const open = line[k], close = open === '(' ? ')' : ']';
          let d = 0;
          for (; k < line.length; k++) { if (line[k] === open) d++; else if (line[k] === close && --d === 0) break; }
          k++;
        } else break;
      }
    }
    while (k > rs && line[k - 1] === ' ') k--;
    out.push({ ls, le: p, rs, re: k, L: line.slice(ls, p).trimEnd(), R: line.slice(rs, k) });
  }
  return out;
}
function mixOperands(line, op, lt, rt, src) {
  if (!lt || !rt) return line;
  const spans = operandSpans(line, op), edits = [];
  const ctorOf = (base, n) => n === 1 ? base : ({ float: 'vec', uint: 'uvec', int: 'ivec', bool: 'bvec' })[base] + n;
  // Which operand of each use to change: one whose type is the one in the message, or, if no use has
  // one, any whose type is unknown (an expression).
  const fix = (side, want, change) => {
    const known = spans.filter(s => { const k = kindOf(s[side], src); return k && k.base === want.base && k.n === want.n; });
    for (const s of known.length ? known : spans.filter(s => !kindOf(s[side], src)))
      side === 'L' ? edits.push({ s: s.ls, e: s.le, text: change(s.L) }) : edits.push({ s: s.rs, e: s.re, text: change(s.R) });
  };
  if (/^[^=!<>]?=$|^(<<|>>)=$/.test(op) && op !== '==') {        // x *= y: y becomes x's type
    if (lt.base !== rt.base || lt.n !== rt.n) fix('R', rt, t => ctorOf(lt.base, lt.n) + '(' + t + ')');
  } else {
    const target = lt.base === 'float' || rt.base === 'float' ? 'float' : lt.base === 'uint' || rt.base === 'uint' ? 'uint' : 'int';
    const n = Math.min(lt.n, rt.n), both = lt.n > 1 && rt.n > 1;
    const swz = t => '(' + t + ').' + 'xyzw'.slice(0, n);
    if (both && lt.n > rt.n) fix('L', lt, t => lt.base === target ? swz(t) : ctorOf(target, n) + '(' + swz(t) + ')');
    else if (lt.base !== target) fix('L', lt, t => ctorOf(target, lt.n) + '(' + t + ')');
    if (both && rt.n > lt.n) fix('R', rt, t => rt.base === target ? swz(t) : ctorOf(target, n) + '(' + swz(t) + ')');
    else if (rt.base !== target) fix('R', rt, t => ctorOf(target, rt.n) + '(' + t + ')');
    if (op === '%' && target === 'float')                         // a % b on floats: fmod
      for (const s of spans) edits.push({ s: s.ls, e: s.ls, text: 'wl_fmod(' }, { s: s.le, e: s.rs, text: ', ' }, { s: s.re, e: s.re, text: ')' });
  }
  // Neighbouring uses share an operand (1 - y - z): each stretch of the line is changed once. From the
  // end back; at one place a change goes in before an insertion.
  // An edit that would reach into a stretch already changed is left for the next try (its place in the
  // line has moved): applying both at once cut words in two ("u_SegmentC" + "ount").
  const seen = new Set(), done = [];
  edits.sort((x, y) => y.s - x.s || (y.e - y.s) - (x.e - x.s));
  for (const d of edits) {
    const k = d.s + ':' + d.e;
    if (d.e > d.s && seen.has(k)) continue;
    if (done.some(a => d.s < a.e && d.e > a.s && !(d.e === d.s && (d.s === a.s || d.s === a.e)))) continue;
    seen.add(k);
    done.push(d);
    line = line.slice(0, d.s) + d.text + line.slice(d.e);
  }
  return line;
}

function boolIfs(line) {
  let out = '', i = 0;
  for (let m; (m = /\bif\s*\(/g.exec(line.slice(i))) !== null;) {
    const open = i + m.index + m[0].length;
    let depth = 1, j = open;
    while (j < line.length && depth) { if (line[j] === '(') depth++; else if (line[j] === ')') depth--; j++; }
    if (depth) break;
    out += line.slice(i, open) + 'bool(' + line.slice(open, j - 1) + ')';
    i = j - 1;
  }
  out += line.slice(i);
  return out.replace(/(=\s*|\(\s*)([A-Za-z_][\w.]*)(\s*\?)/g, '$1bool($2)$3');   // x ? a : b
}

// Names that GLSL ES 3.00 keeps for itself but these shaders use for variables.
const RESERVED = /\b(sample|input|output|filter|active|common|half|fixed|texture|union|cast|partition|this|resource|smooth|flat|centroid|layout|precise|noperspective|patch|subroutine|buffer|shared|coherent|readonly|writeonly|superp|namespace|using|class|template|goto|inline|noinline|volatile|public|static|extern|external|interface|long|short|double|unsigned|sizeof)\b/g;
function prepare(src, known) {
  return hoistUniforms(fixIfs(builtins(d3dOnly(arrayLists(src.replace(/^[ \t]*#[ \t]*require\b.*$/gm, '').replace(RESERVED, 'wl_$1')))), known));
}
// vec2 k[3] = {a, b, c}: how Direct3D writes a list (bokeh, under "#if HLSL"); GLSL ES writes vec2[](a, b, c).
function arrayLists(src) { return src.replace(/\b(\w+)([ \t]+\w+[ \t]*\[[^\]\n]*\]\s*=\s*)\{([^{}]*?),?\s*\}/g, '$1$2$1[]($3)'); }
// Wallpaper Engine 2.9's shaders read morph data from Direct3D byte buffers under "HLSL && SHADERVERSION
// >= 70" and from a texture otherwise (its OpenGL path). WebGL has no byte buffers, so those branches
// take the texture path, though HLSL is defined here for its screen layout (see program()).
function d3dOnly(src) { return src.replace(/\bHLSL[ \t]*&&[ \t]*SHADERVERSION[ \t]*>=[ \t]*70\b/g, '0'); }
// Wallpaper Engine's shaders declare the Direct3D system values they use as gl_ names
// ("in uint gl_InstanceID;", "varying uint gl_ViewportIndex;"). GLSL ES has gl_InstanceID built in
// (an int) and no viewport index: a built-in's declaration is dropped, and any other gl_ name becomes
// a plain variable of the shader's own.
const GLSL_BUILTINS = new Set(['gl_InstanceID', 'gl_VertexID', 'gl_Position', 'gl_PointSize', 'gl_FragCoord', 'gl_FrontFacing', 'gl_PointCoord', 'gl_FragDepth']);
function builtins(src) {
  const renamed = [];
  src = src.replace(/^[ \t]*(?:in|out|varying|attribute)[ \t]+(\w+)[ \t]+(gl_\w+)[ \t]*;/gm, (m, type, name) => {
    if (GLSL_BUILTINS.has(name)) return '';
    renamed.push(name);
    return (type === 'uint' ? 'int' : type) + ' wl_' + name.slice(3) + ';';   // GLSL's gl_ integers are ints
  });
  for (const name of renamed) src = src.replace(new RegExp('\\b' + name + '\\b', 'g'), 'wl_' + name.slice(3));
  return src;
}
// Included files may use a uniform the shader declares after the #include; Wallpaper Engine takes
// that. Uniforms declared outside any #if go to the top.
function hoistUniforms(src) {
  const top = [], rest = [];
  let depth = 0;
  for (const line of src.split('\n')) {
    if (/^\s*#\s*if/.test(line)) depth++;
    else if (/^\s*#\s*endif/.test(line)) depth--;
    if (depth === 0 && /^\s*uniform\s+[^;]*;/.test(line)) { top.push(line); rest.push(''); } else rest.push(line);
  }
  return top.join('\n') + '\n' + rest.join('\n');
}

const programs = new Map();
// The value Wallpaper Engine 2.9.0.3 defines for its shaders (0x1402A8089); 2.8's shaders don't read it.
const SHADER_VERSION = 82;
const CLUSTER_HEADER = /\bSHADOW_PCSS_ACTIVE\b/;
const LIT = /\bPerformLighting_V1\s*\(/;
function program(sh, combos) {
  // A shader that calls PerformLighting_V1 gets it written in (models.js), sized by the scene's light config.
  const slots = LIT.test(sh.vs + sh.fs) ? lightSlots() : null;
  // Wallpaper Engine 2.9 lights the "4" shaders from one list of all lights (its common_pbr_2.h has the
  // soft-shadow code, SHADOW_PCSS_ACTIVE); 2.8 had one loop per light kind (models.js lightingSource).
  if (slots && CLUSTER_HEADER.test(sh.fs)) clusterLights = true;
  // With shadow slots the program defines these for its shaders (0x1401983C8; models.js shadows).
  if (slots && slots.slice(4).some(Boolean)) combos = { ...combos, LIGHTS_SHADOW_MAPPING: 1, LIGHTS_SHADOW_MAPPING_QUALITY: shadowQuality };
  const key = sh.name + JSON.stringify(Object.entries(combos).sort()) + (slots ? '|lights' + slots.join(',') : '');
  if (programs.has(key)) return programs.get(key);
  const defs = Object.entries(combos).map(([k, v]) => `#define ${k} ${v | 0}\n`).join('');
  const known = new Set([...PRELUDE_NAMES, 'HLSL', 'HLSL_SM40', 'SHADERVERSION', ...Object.keys(combos)]);   // the three of head, below
  for (const m of (sh.vs + sh.fs).matchAll(/#[ \t]*define[ \t]+(\w+)/g)) known.add(m[1]);
  // Wallpaper Engine compiles every shader for Direct3D 11 with these two defined (its program holds
  // "#define HLSL 1" and "#define HLSL_SM40 1"). Their branches turn y over for screen positions and
  // normal maps; our layout matches Direct3D's (see the end of this function), so they apply as is.
  const head = '#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;\nprecision highp sampler3D;\nprecision highp sampler2DShadow;\n#define HLSL 1\n#define HLSL_SM40 1\n#define SHADERVERSION ' + SHADER_VERSION + '\n' + defs + PRELUDE;
  let vsBody = prepare(sh.vs, known);
  const types = src => new Map([...src.matchAll(/\buniform\s+(\w+)\s+(\w+)/g)].map(m => [m[2], m[1]]));
  const tf = types(sh.fs);                    // same name, different type in the two halves: allowed by Direct3D
  for (const [n, t] of types(vsBody)) if (tf.has(n) && tf.get(n) !== t) vsBody = vsBody.replace(new RegExp('\\b' + n + '\\b', 'g'), n + '_wlv');
  let fsBody = prepare(sh.fs, known);
  // It goes right after the light functions of common_pbr_2.h (the last ComputePBRLightShadowInfinite,
  // which directional lights call), so it is there exactly when they are: shaders include the file
  // only with LIGHTING on.
  const addLighting = src => {
    const def = LIT.test(src) && (functionDefs(src, 'ComputePBRLightShadowInfinite').at(-1) || functionDefs(src, 'ComputePBRLightShadow').at(-1));
    if (!def) return src;
    let depth = 0, i = def.index + def[0].length - 1;
    for (; i < src.length; i++) if (src[i] === '{') depth++; else if (src[i] === '}' && --depth === 0) break;
    return src.slice(0, i + 1) + '\n' + (clusterLights ? clusterLightingSource(slots, !!combos.PUPPET_VIRTUAL_DEPTH) : lightingSource(slots)) + src.slice(i + 1);
  };
  vsBody = addLighting(vsBody); fsBody = addLighting(fsBody);
  // A value passed from one half to the other, declared with different sizes: Direct3D matches the
  // parts it can. Here both get the larger size and the smaller side reads only its parts.
  const size = t => t === 'float' ? 1 : +(/^vec(\d)$/.exec(t) || [0, 0])[1];
  const vary = src => new Map([...src.matchAll(/\bvarying\s+(\w+)\s+(\w+)\s*;/g)].map(m => [m[2], m[1]]));
  const vf = vary(fsBody);
  for (const [n, t] of vary(vsBody)) {
    const u = vf.get(n), a = size(t), b = size(u);
    if (!u || a === b || !a || !b) continue;
    const big = a > b ? t : u, swz = 'xyzw'.slice(0, Math.min(a, b));
    const widen = src => src.replace(new RegExp('\\bvarying\\s+\\w+\\s+' + n + '\\s*;'), `varying ${big} WLDECL;`)
      .replace(new RegExp('\\b' + n + '\\b', 'g'), `${n}.${swz}`).replace('WLDECL', n);
    if (a < b) vsBody = widen(vsBody); else fsBody = widen(fsBody);
  }
  // Declared only in the vertex half but read in the pixel half (3485726739's transition effect reads
  // v_TexCoordOpacity): Wallpaper Engine builds the passed values from the vertex half, so it works there.
  for (const [n, t] of vary(vsBody)) if (!vf.has(n) && new RegExp('\\b' + n + '\\b').test(fsBody)) fsBody = `varying ${t} ${n};\n` + fsBody;
  const vv = vary(vsBody);                    // read by one half, never written by the other
  for (const [n, t] of vf) if (!vv.has(n) && !new RegExp('#define ' + n + '\\b').test(vsBody)) vsBody += `\nvarying ${t} ${n};\n`;
  // Shaders are written for Wallpaper Engine's layout, where clip-space y = +1 is the top row. Our
  // targets keep the top row first too, but WebGL puts y = -1 there, so every vertex shader's output
  // is turned over at its end. Shaders that write positions themselves (DNA Fragment's background
  // builds them from texture coordinates) then land where Wallpaper Engine puts them.
  const vs = head + '#define attribute in\n#define varying out\n' + vsBody.replace(/\bvoid\s+main\s*\(\s*(void)?\s*\)/g, 'void wl_main()') +
    '\nvoid main() { wl_main(); gl_Position.y = -gl_Position.y; }\n';
  const fs = head + '#define varying in\nout vec4 wl_FragColor;\n' + CLIP + fsBody.replace(/\bgl_FragColor\b/g, 'wl_FragColor');
  const p = gl.createProgram();
  const parts = [[gl.VERTEX_SHADER, vs], [gl.FRAGMENT_SHADER, fs]].map(([type, src]) => {
    const s = compileFixing(type, src); gl.attachShader(p, s); s.src = s.fixedSrc; return s;
  });
  ATTRIBS.forEach((name, i) => gl.bindAttribLocation(p, i, name));
  gl.linkProgram(p);
  // "Could not pack varying audioValue": a float array passed between the shaders takes a whole slot
  // per element here and runs out of them; packed four to a vec4 it fits. Linked again once.
  const pack = /Could not pack varying (\w+)/.exec(gl.getProgramParameter(p, gl.LINK_STATUS) ? '' : gl.getProgramInfoLog(p) || '');
  if (pack) for (const s of parts) {
    const src = packVarying(s.src, pack[1]);
    if (src === s.src) continue;
    gl.shaderSource(s, src); gl.compileShader(s); s.src = src;
    if (s === parts[1]) gl.linkProgram(p);
  }
  let result = null;
  if (!gl.getProgramParameter(p, gl.LINK_STATUS)) {
    const log = parts.map(s => {
      const l = gl.getShaderInfoLog(s) || '', m = /ERROR: \d+:(\d+):/.exec(l);
      return l + (m && s.src ? '> ' + s.src.split('\n')[+m[1] - 1].trim() + '\n' : '');
    }).join('') + gl.getProgramInfoLog(p);
    missing('shader failed: ' + sh.name);
    report.shaderErrors.push(sh.name + ' ' + JSON.stringify(combos) + '\n' + log.slice(0, 600));
    // The sources as compiled, for finding why (kept only for shaders that fail; the first 10).
    window.shaderFailures = window.shaderFailures || [];
    if (window.shaderFailures.length < 10) window.shaderFailures.push({ name: sh.name, vs: parts[0].src, fs: parts[1].src, log });
  } else {
    const uniforms = [];
    const n = gl.getProgramParameter(p, gl.ACTIVE_UNIFORMS);
    for (let i = 0; i < n; i++) {
      const u = gl.getActiveUniform(p, i), name = u.name.replace(/\[0\]$/, '').replace(/_wlv$/, '');
      uniforms.push({ name, type: u.type, size: u.size, loc: gl.getUniformLocation(p, u.name), unit: -1 });
    }
    for (const u of uniforms) if (UNFILLED[u.name]) missing(UNFILLED[u.name]);
    let unit = 0;
    for (const u of uniforms) {
      const m = /^g_Texture(\d+)$/.exec(u.name);
      if (u.type === gl.SAMPLER_2D || u.type === gl.SAMPLER_3D || u.type === gl.SAMPLER_2D_SHADOW) u.unit = m ? +m[1] : NAMED_SAMPLERS[u.name] ? NAMED_SAMPLERS[u.name][0] : 8 + unit++;
    }
    result = { p, uniforms };
  }
  parts.forEach(s => gl.deleteShader(s));
  programs.set(key, result);
  return result;
}

function setUniform(u, v) {
  if (v == null) return;
  if (typeof v === 'number' || typeof v === 'boolean') v = [+v];
  switch (u.type) {
    case gl.FLOAT: gl.uniform1fv(u.loc, pad(v, u.size)); break;
    case gl.FLOAT_VEC2: gl.uniform2fv(u.loc, pad(v, 2 * u.size)); break;
    case gl.FLOAT_VEC3: gl.uniform3fv(u.loc, pad(v, 3 * u.size)); break;
    case gl.FLOAT_VEC4: gl.uniform4fv(u.loc, pad(v, 4 * u.size)); break;
    case gl.INT: case gl.BOOL: gl.uniform1iv(u.loc, pad(v, u.size).map(Math.round)); break;
    case gl.UNSIGNED_INT: gl.uniform1uiv(u.loc, Uint32Array.from(pad(v, u.size), x => Math.max(0, Math.round(x)))); break;
    case gl.FLOAT_MAT3: gl.uniformMatrix3fv(u.loc, false, pad(v, 9 * u.size)); break;
    case gl.FLOAT_MAT4: gl.uniformMatrix4fv(u.loc, false, pad(v, 16 * u.size)); break;
    case gl.FLOAT_MAT4x3: gl.uniformMatrix4x3fv(u.loc, false, pad(v, 12 * u.size)); break;   // g_Bones
  }
}
function pad(v, n) {
  if (v.length === n) return v;
  const o = new Float32Array(n); o.set(v.slice(0, n)); return o;
}

// Wallpaper Engine 2.9's light headers read the shadow atlas and light cookie by name (common_pbr_2.h
// under SHADERVERSION >= 70); its older shaders declared them as g_Texture6 and g_Texture7 with these
// defaults. The named ones take the same slots and textures.
const NAMED_SAMPLERS = { g_TextureShadowAtlas: [6, '_rt_shadowAtlas'], g_TextureLightCookie: [7, '_alias_lightCookie'] };
// Wallpaper Engine 2.9's NATIVEBLENDPREP for the blend modes the player draws: additive turns fog to
// black (1), alpha to coverage drops pixels under half alpha in ApplyAlphaToCoverage (2). Its other
// values (3, 4) belong to blend modes the player doesn't have.
const NATIVE_BLEND_PREP = { additive: 1, alphatocoverage: 2 };
// Textures the engine makes, not files: render targets (_rt_) and aliases (_alias_).
const ENGINE_TEXTURE = /^_(rt|alias)_/;

// A material ready to draw: program, fixed uniform values, textures by unit, blending.
async function material(shaderName, { combos = {}, constants = {}, textures = [], system = [], blending = 'translucent', engineCombos = {} }) {
  const sh = await loadShader(shaderName);
  if (!sh) return null;
  const units = [];
  for (const [name, a] of Object.entries(sh.uniforms)) {      // textures the shader asks for by default
    const m = /^g_Texture(\d+)$/.exec(name);
    if (m && typeof a.default === 'string') units[+m[1]] = a.default;
    else if (NAMED_SAMPLERS[name] && !units[NAMED_SAMPLERS[name][0]]) units[NAMED_SAMPLERS[name][0]] = NAMED_SAMPLERS[name][1];
  }
  textures.forEach((t, i) => { if (t) units[i] = t; });
  const all = { ...sh.combos };
  for (const [k, v] of Object.entries(combos)) all[k.toUpperCase()] = num(v, 0);
  for (const [name, a] of Object.entries(sh.uniforms)) {      // a texture that is there switches its combo on
    const m = /^g_Texture(\d+)$/.exec(name);
    if (m && a.combo && units[+m[1]]) all[a.combo.toUpperCase()] = 1;
  }
  const loaded = await Promise.all(units.map(t => t && !ENGINE_TEXTURE.test(t) && t !== 'previous' ? texture(t, false) : null));
  loaded.forEach((t, i) => { if (t) all['TEX' + i + 'FORMAT'] = t.fmt; });
  // A texture made of parts (the PBR mask: metallic, roughness, reflection, emissive in R, G, B, A) turns
  // on the combo of each part its file marks as painted: flag bit 0x100000 for the first part, then
  // 0x200000 and so on (FINDINGS.md "Painted mask parts"; the program's list is read at 0x1402A763B).
  for (const [name, a] of Object.entries(sh.uniforms)) {
    const m = /^g_Texture(\d+)$/.exec(name), t = m && loaded[+m[1]];
    if (t && Array.isArray(a.components)) a.components.forEach((c, i) => { if (c.combo && t.flags & (0x100000 << i)) all[c.combo.toUpperCase()] = 1; });
  }
  Object.assign(all, typeof engineCombos === 'function' ? engineCombos(loaded) : engineCombos);
  // An "alphatocoverage" pass compiles with ALPHATOCOVERAGE (0x140154BC1); with GLSL set, the shaders'
  // ApplyAlphaToCoverage then drops pixels under half alpha.
  if (blending === 'alphatocoverage') all.ALPHATOCOVERAGE = 1;
  // 2.9 names it NATIVEBLENDPREP instead, a number per blend mode (0x1401F7493, 0x14027264C).
  if (NATIVE_BLEND_PREP[blending]) all.NATIVEBLENDPREP = NATIVE_BLEND_PREP[blending];
  const prog = program(sh, all);
  if (!prog) return null;
  // An engine alias the shader really samples (unused samplers are dropped when it is compiled).
  units.forEach((t, i) => { if (t && t.startsWith('_alias_') && prog.uniforms.some(u => u.name === 'g_Texture' + i)) missing('engine texture ' + t); });
  const fixed = new Map(), keys = new Map(), linked = [];   // keys: the material's name for a value -> uniform
  for (const u of prog.uniforms) {
    const a = sh.uniforms[u.name] || {};
    if (a.material) keys.set(a.material, u.name);
    let v = a.material != null && constants[a.material] != null ? constants[a.material] : constants[u.name];
    if (v == null) v = a.default;
    if (changeable(v)) linked.push([u.name, v]);
    v = val(v);
    if (v != null && typeof v !== 'string' || (typeof v === 'string' && /^[-\d. e]+$/.test(v))) fixed.set(u.name, vec(v, null));
  }
  const mat = { name: shaderName, prog, fixed, keys, units, system, loaded, blending, combos: all, linked };
  if (linked.length) linkedMaterials.push(mat);
  return mat;
}

// ---- drawing ------------------------------------------------------------------

const vbo = gl.createBuffer();
gl.bindBuffer(gl.ARRAY_BUFFER, vbo);
gl.enableVertexAttribArray(0);
gl.enableVertexAttribArray(1);
gl.vertexAttribPointer(0, 3, gl.FLOAT, false, 20, 0);
gl.vertexAttribPointer(1, 2, gl.FLOAT, false, 20, 12);
const quad = new Float32Array(20);
function setQuad(x0, y0, x1, y1, u0, v0, u1, v1) {     // corners and texture coordinates
  if (taking) { taking.quad = [x0, y0, x1, y1, u0, v0, u1, v1]; return; }
  quad.set([x0, y0, 0, u0, v0, x1, y0, 0, u1, v0, x0, y1, 0, u0, v1, x1, y1, 0, u1, v1]);
  gl.bindBuffer(gl.ARRAY_BUFFER, vbo);                    // models and particles bind buffers of their own
  gl.bufferData(gl.ARRAY_BUFFER, quad, gl.STREAM_DRAW);
}
const IDENTITY = new Float32Array([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]);
// The inverse of a 4x4 transform (column-major), by cofactors; the identity if it has none.
function invert4(m) {
  const [a00, a01, a02, a03, a10, a11, a12, a13, a20, a21, a22, a23, a30, a31, a32, a33] = m;
  const b00 = a00 * a11 - a01 * a10, b01 = a00 * a12 - a02 * a10, b02 = a00 * a13 - a03 * a10, b03 = a01 * a12 - a02 * a11;
  const b04 = a01 * a13 - a03 * a11, b05 = a02 * a13 - a03 * a12, b06 = a20 * a31 - a21 * a30, b07 = a20 * a32 - a22 * a30;
  const b08 = a20 * a33 - a23 * a30, b09 = a21 * a32 - a22 * a31, b10 = a21 * a33 - a23 * a31, b11 = a22 * a33 - a23 * a32;
  const det = b00 * b11 - b01 * b10 + b02 * b09 + b03 * b08 - b04 * b07 + b05 * b06;
  if (!det) return IDENTITY;
  const d = 1 / det;
  return new Float32Array([
    (a11 * b11 - a12 * b10 + a13 * b09) * d, (a02 * b10 - a01 * b11 - a03 * b09) * d, (a31 * b05 - a32 * b04 + a33 * b03) * d, (a22 * b04 - a21 * b05 - a23 * b03) * d,
    (a12 * b08 - a10 * b11 - a13 * b07) * d, (a00 * b11 - a02 * b08 + a03 * b07) * d, (a32 * b02 - a30 * b05 - a33 * b01) * d, (a20 * b05 - a22 * b02 + a23 * b01) * d,
    (a10 * b10 - a11 * b08 + a13 * b06) * d, (a01 * b08 - a00 * b10 - a03 * b06) * d, (a30 * b04 - a31 * b02 + a33 * b00) * d, (a21 * b02 - a20 * b04 - a23 * b00) * d,
    (a11 * b07 - a10 * b09 - a12 * b06) * d, (a00 * b09 - a01 * b07 + a02 * b06) * d, (a31 * b01 - a30 * b03 - a32 * b00) * d, (a20 * b03 - a21 * b01 + a22 * b00) * d]);
}
// The matrix that turns normals with the model: the inverse transpose of its 3×3 part (column-major).
// The "4" shaders read it as g_NormalModelMatrix; how Wallpaper Engine builds it was not traced.
function normalMatrix(m) {
  const inv = invert4(m), n = new Float32Array(9);
  for (let c = 0; c < 3; c++) for (let r = 0; r < 3; r++) n[c * 3 + r] = inv[r * 4 + c];
  return n;
}
function mat4mul(a, b) {
  const o = new Float32Array(16);
  for (let c = 0; c < 4; c++) for (let r = 0; r < 4; r++) {
    let s = 0;
    for (let k = 0; k < 4; k++) s += a[k * 4 + r] * b[c * 4 + k];
    o[c * 4 + r] = s;
  }
  return o;
}
const affine4 = m => new Float32Array([m[0], m[1], 0, 0, m[3], m[4], 0, 0, 0, 0, 1, 0, m[6], m[7], 0, 1]);

// Camera parallax, read from wallpaper64.exe (FINDINGS.md "Camera parallax", 2026-12-10). Only 2D
// scenes move their layers. The cursor (held inside the window, y up) becomes a point in the scene:
// size × (0.5 + influence × (cursor − 0.5)). The point follows it each frame by min(1, (1 − delay ÷ 3) × 10 × dt)
// of the way, or at once when the delay is 0, and starts at the middle. Each layer without a parent
// is drawn moved by amount × (its origin − point) × its parallax depth.
const parallax = { on: false, size: [1, 1], pos: [0.5, 0.5] };
function updateParallax(dt) {
  const g = scene.general, op = val(g.orthogonalprojection);
  const on = !!op && bool(g.cameraparallax, false) && op.width > 0 && op.height > 0;
  if (on && !parallax.on) { parallax.size = [op.width, op.height]; parallax.pos = [op.width / 2, op.height / 2]; }
  parallax.on = on;
  if (!on) return;
  parallax.size = [op.width, op.height];
  const f = num(g.cameraparallaxmouseinfluence, 1), delay = num(g.cameraparallaxdelay, 0);
  const c = [clamp01(pointer[0]), clamp01(1 - pointer[1])];
  const target = parallax.size.map((w, i) => w * (0.5 + f * (c[i] - 0.5)));
  const k = dt == null || delay <= 0 ? 1 : Math.min(1, (1 - delay / 3) * 10 * dt);
  parallax.pos = parallax.pos.map((p, i) => p + (target[i] - p) * k);
}
function parallaxShift(n, origin) {
  const a = num(scene.general.cameraparallaxamount, 0.5);
  return [origin[0] + a * (origin[0] - parallax.pos[0]) * n.depth[0], origin[1] + a * (origin[1] - parallax.pos[1]) * n.depth[1], origin[2]];
}
let time = 0, frameDt = 0, pointer = [0.5, 0.5];      // frameDt: seconds since the last frame
// ptr=<x>,<y>: where the cursor is, as a fraction of the screen (comparisons with Wallpaper Engine,
// which follows the real cursor even outside its window).
if (q.has('ptr')) { const p = q.get('ptr').split(',').map(Number); if (p.length === 2 && p.every(isFinite)) pointer = p; }
// Captured, so the position is current before scripts handle the same press, release or move.
for (const type of ['pointermove', 'pointerdown', 'pointerup'])
  addEventListener(type, e => { pointer = [e.clientX / innerWidth, e.clientY / innerHeight]; }, true);

// Values Wallpaper Engine gives every shader, as far as the shaders' names say.
function engineValue(name, ctx) {
  const spectrum = audioUniform(name);
  if (spectrum) return spectrum;
  switch (name) {
    case 'g_Time': return [time];
    case 'g_Frametime': return [frameDt];
    // Wallpaper Engine's shaders read only .z of it, which adds force while a button is held (cursor
    // ripple, fluid); the player does not track the buttons yet.
    case 'g_PointerState': return [0, 0, 0, 0];
    // From the effect picture's -1..1 space (y up, as the picture's top) to the screen's: how effects
    // find the cursor on the layer (x-ray, cursor ripple, fluid) and the layer's turn (depth parallax).
    case 'g_EffectTextureProjectionMatrix': return ctx.fxTex || IDENTITY;
    case 'g_EffectTextureProjectionMatrixInverse': return ctx.fxTexInv || IDENTITY;
    case 'g_EffectModelViewProjectionMatrixInverse': return IDENTITY;
    case 'g_ModelViewProjectionMatrixInverse': return invert4(ctx.mvp || IDENTITY);   // older x-ray: the cursor on the layer
    case 'g_TextureReductionScale': return [1];
    case 'g_ModelViewProjectionMatrix': return ctx.mvp;
    case 'g_ModelMatrix': case 'g_LayerModelMatrix': case 'g_ModelViewMatrix': return ctx.model || IDENTITY;
    case 'g_NormalModelMatrix': return normalMatrix(ctx.model || IDENTITY);
    case 'g_ViewProjectionMatrix': return ctx.vp || IDENTITY;
    case 'g_EffectModelViewProjectionMatrix': case 'g_EffectModelMatrix': return IDENTITY;
    case 'g_Screen': return [screen.w, screen.h, screen.w / screen.h];
    case 'g_PointerPosition': case 'g_PointerPositionLast': return pointer;
    // The cursor, y up, held inside the window: WE pins it at the edge when the cursor is outside (FINDINGS.md: depth parallax).
    case 'g_ParallaxPosition': return parallax.on ? parallax.pos.map((v, i) => clamp01(v / parallax.size[i])) : [clamp01(pointer[0]), 1 - clamp01(pointer[1])];
    case 'g_EyePosition': return ctx.eye || [0, 0, 1];
    // The camera's axes: the flat camera looks down -z with y up; a 3D camera passes its own (ctx.view).
    case 'g_ViewUp': case 'g_OrientationUp': return ctx.view ? ctx.view.up : [0, 1, 0];
    case 'g_ViewRight': case 'g_OrientationRight': return ctx.view ? ctx.view.right : [1, 0, 0];
    case 'g_OrientationForward': return ctx.view ? ctx.view.ahead : [0, 0, -1];
    // A sprite sheet's current frame (SPRITESHEET materials map their 0..1 coordinates onto it). Plain
    // layers get the frame in their quad instead, so they keep the whole picture here.
    case 'g_Texture0Rotation': { const f = ctx.frame; return f ? [f[2] - f[0], 0, 0, f[3] - f[1]] : [1, 0, 0, 1]; }
    case 'g_Texture0Translation': return ctx.frame ? [ctx.frame[0], ctx.frame[1]] : [0, 0];
    case 'g_TexelSize': { const r = ctx.tex[0] ? ctx.tex[0].res : [1, 1]; return [1 / r[0], 1 / r[1]]; }
    case 'g_TexelSizeHalf': { const r = ctx.tex[0] ? ctx.tex[0].res : [1, 1]; return [0.5 / r[0], 0.5 / r[1]]; }
    case 'g_Color4': return ctx.color4 || [1, 1, 1, 1];
    case 'g_Color': return ctx.color4 ? ctx.color4.slice(0, 3) : [1, 1, 1];
    case 'g_Alpha': return [ctx.color4 ? ctx.color4[3] : 1];
    case 'g_LightAmbientColor': return vec(scene.general.ambientcolor, [0.3, 0.3, 0.3]);
    // The older four-light values, for layers as for models (models.js sceneLights).
    case 'g_LightsPosition': case 'g_LightsColorRadius': case 'g_LightsColorPremultiplied': return frameLights()[name];
    case 'g_LightSkylightColor': return vec(scene.general.skylightcolor, [0.3, 0.3, 0.3]);
    case 'g_Texture3MipMapInfo': return [ctx.tex[3] ? ctx.tex[3].mips : 1];
  }
  const m = /^g_Texture(\d+)(Resolution|Texel)$/.exec(name) || /^(g_TextureShadowAtlas)(Texel)$/.exec(name);
  if (m) {
    const t = ctx.tex[NAMED_SAMPLERS[m[1]] ? NAMED_SAMPLERS[m[1]][0] : +m[1]];
    if (!t) return null;
    return m[2] === 'Resolution' ? t.res : [1 / t.res[0], 1 / t.res[1], t.res[0], t.res[1]];
  }
  return undefined;
}

// Engine inputs a shader may read that the player does not fill yet: named once per shader.
const UNFILLED = {};
// The scene's light values, worked out once a frame.
let lightsFrame = -1, lightsNow = null;
function frameLights() {
  if (lightsFrame !== frameNo) { lightsNow = sceneLights(); lightsFrame = frameNo; }
  return lightsNow;
}

const BLANK = { tex: null, res: [1, 1, 1, 1], mips: 1 };
let blankTex = null;
// ---- effects that stand still ----------------------------------------------------------------------
// A layer's effects run one after the other, and many of the first ones (often all) come out the same
// frame after frame. So a layer's effect drawings are first only noted down, with everything that decides
// how they come out (shader, values, corners, sizes, which pictures they read). Two frames' notes show how
// far the layer stands still; the picture it has there is kept, and later frames start from it as long as
// their notes up to there stay the same. Anything that can't be known to be unchanged (the screen so far,
// a video, text, a buffer kept from the frame before) ends the noting: from there on it is drawn as always.
let taking = null;                           // the notes being taken: { list, ops, wrote, quad, marks }
const BLENDS = { normal: 1, translucent: 2, additive: 3 }, UNSET = -7.25e33;
const KEEP_AT_MOST = 128 * 1024 * 1024;      // graphics memory for pictures kept only for this
let keptBytes = 0;
function noteDraw(mat, target, ctx) {
  const T = taking, list = T.list, wrote = T.wrote;
  list.push(mat.prog.id || (mat.prog.id = ++stillCount), BLENDS[ctx.blend || mat.blending] || 4, target.w, target.h, ...T.quad);
  if (ctx.drawCall) return stopTaking(() => draw(mat, target, ctx));
  for (const u of mat.prog.uniforms) {
    if (u.unit >= 0) {
      const t = ctx.tex[u.unit];
      if (!t || !t.tex) list.push(0);
      else if (wrote.has(t)) list.push(-wrote.get(t));       // drawn earlier in these notes
      else if (t.still) list.push(t.still);
      else return stopTaking(() => draw(mat, target, ctx));
      continue;
    }
    let v = engineValue(u.name, ctx);
    if (v === undefined) v = mat.fixed.get(u.name);
    if (ctx.over && ctx.over[u.name] != null) v = ctx.over[u.name];
    if (v == null) list.push(UNSET);
    else if (typeof v === 'object') for (let i = 0; i < v.length; i++) list.push(v[i]);
    else list.push(+v);
  }
  // A drawing that blends keeps some of what was there, which these notes must have put there.
  if ((ctx.blend || mat.blending) !== 'normal' && !wrote.has(target)) return stopTaking(() => draw(mat, target, ctx));
  const q = T.quad;
  T.ops.push(() => { setQuad(...q); draw(mat, target, ctx); });
  wrote.set(target, T.ops.length);
}
// What was noted is drawn now, in order; then what could not be noted.
function stopTaking(then) {
  const T = taking;
  taking = null;
  T.ops.forEach(f => f());
  if (then) { if (T.quad) setQuad(...T.quad); then(); }
}
function sameNotes(a, b) {
  if (!a || a.length !== b.length) return false;
  for (let i = 0; i < a.length; i++) if (a[i] !== b[i]) return false;
  return true;
}
// Nothing kept any more; the layer is looked at again after 2, 4, ... 64 frames, so one that keeps moving
// costs next to nothing.
function forgetStill(k) {
  if (k.pic) { keptBytes -= k.pic.w * k.pic.h * 4; k.pic.kept = false; giveTemp(k.pic); k.pic = null; }
  k.list = k.marks = null; k.cut = -1;
  k.wait = Math.min(64, 2 << k.misses++);
}
function mayStandStill(L) {
  if (nostill || L.passthrough || L.textLayer || L.fullscreen) return false;
  const k = L.kept || (L.kept = { list: null, marks: null, cut: -1, pic: null, wait: 0, misses: 0 });
  if (k.wait > 0) { k.wait--; return false; }
  return true;
}
// The effects from number b on don't read a buffer that only the effects before it filled.
function mayStartAt(L, effects, b) {
  const wrote = new Set();
  for (let i = b; i < effects.length; i++) for (const p of effects[i].passes) {
    const reads = p.command ? [p.source, p.command === 'swap' ? p.target : null] : [...(p.bind || []).map(x => x.name), ...p.mat.units];
    for (const r of reads) if (r && r !== 'previous' && r !== 'prev' && !wrote.has(r) && effects.some((f, j) => j < b && f.passes.some(x => x.target === r))) return false;
    if (p.target) wrote.add(p.target);
  }
  return true;
}
// After the layer's first picture (b = 0) and after each effect (b = 1, 2, ...): the picture to go on with.
function stepDone(L, b, prev) {
  const T = taking, k = L.kept;
  if (!T) return prev;
  if (k.cut < 0) { T.marks.push(T.list.length); return prev; }
  if (b < k.cut) return prev;
  taking = null;
  const same = sameNotes(k.list, T.list);
  if (same && k.pic) {
    giveTemp(prev);
    T.reused = b;
    report.stood = (report.stood || 0) + 1;
    return k.pic;
  }
  T.ops.forEach(f => f());
  const bytes = prev.w * prev.h * 4;
  if (!same || keptBytes + bytes > KEEP_AT_MOST) forgetStill(k);
  else { k.pic = prev; prev.kept = true; keptBytes += bytes; k.misses = 0; }
  return prev;
}
// The layer's effects are through: what is still only noted is drawn, and two frames' notes compared.
function endNotes(L, T, effects) {
  const k = L.kept, open = taking;
  if (taking) stopTaking();
  if (k.cut >= 0) { if (open || !k.pic) forgetStill(k); return; }     // never got to where it stood still
  if (!T.marks.length) { forgetStill(k); return; }
  if (!k.list) { k.list = T.list; k.marks = T.marks; return; }
  let same = 0;
  while (same < T.list.length && k.list[same] === T.list[same]) same++;
  let b = Math.min(T.marks.length, k.marks.length) - 1;
  while (b >= 0 && !(T.marks[b] === k.marks[b] && T.marks[b] <= same && mayStartAt(L, effects, b))) b--;
  if (b < 0) { forgetStill(k); return; }
  k.cut = b; k.list = T.list.slice(0, T.marks[b]); k.marks = null;
}
const nostill = q.has('nostill');            // ?nostill=1: always draw everything, for comparing

function draw(mat, target, ctx) {
  if (taking) return noteDraw(mat, target, ctx);
  gl.bindFramebuffer(gl.FRAMEBUFFER, target.fb);
  gl.viewport(0, 0, target.w, target.h);
  gl.useProgram(mat.prog.p);
  for (const u of mat.prog.uniforms) {
    if (u.unit >= 0) {
      const t = ctx.tex[u.unit] || BLANK;
      gl.activeTexture(gl.TEXTURE0 + u.unit);
      gl.bindTexture(u.type === gl.SAMPLER_3D ? gl.TEXTURE_3D : gl.TEXTURE_2D, u.type === gl.SAMPLER_3D ? null : (t.tex || blankTex));
      gl.uniform1i(u.loc, u.unit);
      continue;
    }
    let v = engineValue(u.name, ctx);
    if (v === undefined) v = mat.fixed.get(u.name);
    if (ctx.over && ctx.over[u.name] != null) v = ctx.over[u.name];
    setUniform(u, v);
  }
  const b = ctx.blend || mat.blending;
  if (b === 'additive') { gl.enable(gl.BLEND); gl.blendFuncSeparate(gl.SRC_ALPHA, gl.ONE, gl.ZERO, gl.ONE); }
  else if (b === 'translucent') { gl.enable(gl.BLEND); gl.blendFuncSeparate(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA, gl.ONE, gl.ONE_MINUS_SRC_ALPHA); }
  else gl.disable(gl.BLEND);
  if (ctx.drawCall) ctx.drawCall(); else gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
}

// Our own small shader for putting a finished layer on the scene; tintMat is the same times the layer
// colour and opacity (g_Color4).
let copyMat = null, tintMat = null, behindMat = null;
// What is on the screen under a layer, into its effect picture: colour only, alpha 0. Wallpaper Engine starts a
// text layer's effects from it (checked with edited copies of 3663841730; FINDINGS.md "Text layers with effects").
function makeBehindMaterial() {
  const sh = {
    name: 'livewall-behind', combos: {}, uniforms: {},
    vs: 'attribute vec3 a_Position;\nattribute vec2 a_TexCoord;\nuniform mat4 g_EffectTextureProjectionMatrix;\nvarying vec4 v_Screen;\nvoid main() { v_Screen = mul(vec4(a_Position.xy, 0.0, 1.0), g_EffectTextureProjectionMatrix); gl_Position = vec4(a_Position.xy, 0.0, 1.0); }\n',
    fs: 'uniform sampler2D g_Texture0;\nvarying vec4 v_Screen;\nvoid main() { gl_FragColor = vec4(texSample2D(g_Texture0, v_Screen.xy / v_Screen.w * 0.5 + 0.5).rgb, 0.0); }\n',
  };
  return { name: sh.name, prog: program(sh, {}), fixed: new Map(), units: [], loaded: [], blending: 'normal' };
}
function makeCopyMaterial(tint) {
  const sh = {
    name: tint ? 'livewall-tint' : 'livewall-copy', combos: {}, uniforms: {},
    vs: 'attribute vec3 a_Position;\nattribute vec2 a_TexCoord;\nuniform mat4 g_ModelViewProjectionMatrix;\nvarying vec2 v_TexCoord;\nvoid main() { v_TexCoord = a_TexCoord; gl_Position = mul(vec4(a_Position, 1.0), g_ModelViewProjectionMatrix); }\n',
    fs: tint ? 'uniform sampler2D g_Texture0;\nuniform vec4 g_Color4;\nvarying vec2 v_TexCoord;\nvoid main() { gl_FragColor = texSample2D(g_Texture0, v_TexCoord) * g_Color4; }\n'
      : 'uniform sampler2D g_Texture0;\nvarying vec2 v_TexCoord;\nvoid main() { gl_FragColor = texSample2D(g_Texture0, v_TexCoord); }\n',
  };
  return { name: sh.name, prog: program(sh, {}), fixed: new Map(), units: [], loaded: [], blending: 'translucent' };
}

// ---- the scene ---------------------------------------------------------------

// Every object of the scene is a node, in drawing order, with its own values (scripts change them).
// A node that draws something has a layer record in node.L.
let scene = null, nodes = [], frameNo = 0, nextId = 1, loadHidden = false;
const screen = { w: 1, h: 1, rt: null, copy: null, copied: false, mip: null, mipUsed: false };

function mul3(a, b) {
  const o = new Array(9);
  for (let c = 0; c < 3; c++) for (let r = 0; r < 3; r++)
    o[c * 3 + r] = a[r] * b[c * 3] + a[3 + r] * b[c * 3 + 1] + a[6 + r] * b[c * 3 + 2];
  return o;
}

// Older scenes tie a shader value to a scene setting by name: "usershadervalues": {"<setting>": "<value>"}.
function userShaderValues(pass) {
  const out = {};
  for (const [p, k] of Object.entries(pass.usershadervalues || {})) if (props[p] && 'value' in props[p]) out[k] = { user: p, value: props[p].value };
  return out;
}

async function loadEffect(e, layerName) {
  const def = await getJson(e.file);
  if (!def) return null;
  const passes = [];
  for (let i = 0; i < (def.passes || []).length; i++) {
    const p = def.passes[i];
    if (p.command) { passes.push({ command: p.command, source: p.source, target: p.target }); continue; }
    const m = await getJson(p.material);
    const mp = m && m.passes && m.passes[0];
    if (!mp) return null;
    const sp = (e.passes || [])[i] || {};
    const mat = await material(mp.shader, {
      combos: { ...(mp.combos || {}), ...(sp.combos || {}) },
      constants: { ...(mp.constantshadervalues || {}), ...(sp.constantshadervalues || {}) },
      ...withUserTextures((sp.textures || []).map((t, k) => t || (mp.textures || [])[k]).concat((mp.textures || []).slice((sp.textures || []).length)), sp.usertextures),
      blending: mp.blending || 'normal',
    });
    if (!mat) { missing('effect failed: ' + e.file); report.skipped.push(layerName + ': effect ' + e.file); return null; }
    passes.push({ mat, target: p.target, bind: p.bind || [] });
  }
  return { file: e.file, id: e.id, passes, fbos: def.fbos || [] };
}

const LAYER_LOAD_MS = 20000;
// Runs one part of loading or of a frame; an error is reported (once) and the rest goes on.
function guarded(what, f, ...args) {
  try { return f(...args); } catch (e) {
    const msg = what + ': ' + (e && e.message || e);
    report.frameErrors = report.frameErrors || [];
    if (report.frameErrors.length < 20 && !report.frameErrors.includes(msg)) report.frameErrors.push(msg);
  }
}
async function load() {
  const t0 = performance.now();
  const project = await getJson('project.json');
  const early = props;                       // values livewall handed over before the file was read
  props = (project && project.general && project.general.properties) || {};
  for (const [k, c] of Object.entries(early)) (props[k] || (props[k] = {})).value = c.value;
  // The package is named after the project's scene file with ".pkg" for its extension (0x14012A5C0):
  // "gifscene.json" comes in "gifscene.pkg".
  const file = (project && project.file) || 'scene.json';
  const pb = await fetchBytes(sceneUrl + urlPath(file.replace(/\.[^./]*$/, '') + '.pkg'));
  if (pb) { pkg = readPkg(pb.buffer); pkgUrl = sceneUrl + urlPath(file.replace(/\.[^./]*$/, '') + '.pkg'); }
  scene = await getJson(file);
  if (!scene) throw new Error('no scene.json');
  scene.general = scene.general || {};
  const g = scene.general;
  if (!g.orthogonalprojection) await loadCameraPath(scene.camera);
  copyMat = makeCopyMaterial(); tintMat = makeCopyMaterial(true); behindMat = makeBehindMaterial();
  if (bloomOn() || changeable(g.bloom)) { await loadBloom(g); if (bool(g.hdr, false)) await loadHdrBloom(); }

  // Layers that other layers read as "_rt_imageLayerComposite_<id>_a" are made even when hidden.
  for (const o of scene.objects) for (const e of o.effects || []) for (const p of e.passes || [])
    for (const t of [].concat(p.textures || [])) { const m = /^_rt_imageLayerComposite_(\d+)_/.exec(t || ''); if (m) wanted.add(+m[1]); }
  // So are layers a particle "layer image" emitter starts particles on.
  for (const o of scene.objects) for (const d of o.dependencies || []) if (d.type === 'emitterimage') wanted.add(+d.id);
  // With scripts, hidden layers and effects are loaded too: a script may show them.
  loadHidden = scene.objects.some(o => JSON.stringify(o).includes('"script"'));

  findAnimations();
  nodes = scene.objects.map(makeNode);
  for (const n of nodes) {
    n.parent = n.o.parent != null ? nodes.find(p => p.id === n.o.parent) || null : null;
    nextId = Math.max(nextId, (+n.id || 0) + 1);
  }
  // Each layer on its own: one that fails or never finishes loading is left out, not the scene.
  for (const n of nodes) {
    report.layers++;
    report.loading = n.o.name;
    let timer;
    try {
      await Promise.race([loadNode(n), new Promise((_, no) => { timer = setTimeout(() => no(new Error('still loading after 20 s')), LAYER_LOAD_MS); })]);
    } catch (e) {
      n.L = null;
      report.skipped.push(n.o.name + ': ' + (e && e.message || e));
    }
    clearTimeout(timer);
    if (n.L && world(n).visible) report.drawn++;
  }
  delete report.loading;
  guarded('layout', autoProjection);
  guarded('animations', linkAnimations);
  if (typeof prepareScripts === 'function') try { await prepareScripts(); } catch (e) { guarded('scripts', () => { throw e; }); }
  if (typeof startScripts === 'function') guarded('scripts', startScripts);
  report.ms = Math.round(performance.now() - t0);
}

const wanted = new Set();

// "orthogonalprojection": {"auto": true} (GIF scenes): Wallpaper Engine then reads no width and height
// (0x14017989B) and the scene takes the size of what is in it: here, the box around its picture layers.
function autoProjection() {
  const op = scene.general.orthogonalprojection;
  if (!op || !bool(op.auto, false) || num(op.width, 0) > 0) return;
  let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity;
  for (const n of nodes) {
    if (!n.L || !n.L.size || n.L.particle || n.L.passthrough) continue;
    const s = vec(n.o.scale, [1, 1, 1]), [ox, oy] = vec(n.o.origin, [0, 0, 0]);
    const hw = Math.abs(n.L.size[0] * s[0]) / 2, hh = Math.abs(n.L.size[1] * s[1]) / 2;
    x0 = Math.min(x0, ox - hw); x1 = Math.max(x1, ox + hw); y0 = Math.min(y0, oy - hh); y1 = Math.max(y1, oy + hh);
  }
  if (x1 > x0) scene.general.orthogonalprojection = { width: Math.round(x1), height: Math.round(y1) };
}

// ---- keyframed values (animation.js) ------------------------------------------------------------
// Each one is worked out every frame and written back as the value's "value", then handed to what
// reads it: a layer's own value, a particle layer's override, or a material's linked value. Scene
// values (scene.general) are read every frame anyway.
const animated = [];
const ANIMATED_OVERRIDE = /^(count|rate|size|speed|lifetime|alpha|brightness|colorn|controlpoint[0-7]|controlpointangle[0-7])$/;
function findAnimations() {
  const add = (x, where, target) => {
    if (!x || typeof x !== 'object' || !x.animation) return;
    const base = typeof x.value === 'number' ? [x.value] : String(x.value == null ? '' : x.value).trim().split(/\s+/).map(Number);
    const an = parseAnimation(x.animation, base);
    if (!an) return;
    if (!target) { missing('animated value: ' + where); return; }
    animated.push({ x, an, base, number: typeof x.value === 'number', out: [], target, where, mats: [] });
  };
  for (const [k, v] of Object.entries(scene.general)) add(v, 'scene.' + k, { general: true });
  scene.objects.forEach(o => {
    for (const [k, v] of Object.entries(o)) {
      if (k === 'instanceoverride' && v) for (const [ik, iv] of Object.entries(v)) add(iv, 'instanceoverride.' + ik, ANIMATED_OVERRIDE.test(ik) ? { override: o } : null);
      else if (k === 'effects' && Array.isArray(v)) v.forEach(e => (e.passes || []).forEach(p =>
        Object.entries(p.constantshadervalues || {}).forEach(([ck, cv]) => add(cv, ck, { material: true, owner: o }))));
      else if (k === 'instance' && v) Object.entries(v.constantshadervalues || {}).forEach(([ck, cv]) => add(cv, ck, { material: true, owner: o }));
      else add(v, k, NODE_VALUES[k] ? { node: o, key: k } : null);
    }
  });
  for (const a of animated) writeAnimated(a);
}
// After loading: find the node and the materials each value goes to.
function linkAnimations() {
  for (const a of animated) {
    const owner = a.target.node || a.target.override || a.target.owner;
    if (owner) a.node = nodes.find(n => n.o === owner) || null;
    if (a.target.material) for (const m of linkedMaterials) for (const [u, raw] of m.linked) if (raw === a.x) a.mats.push([m, u]);
  }
}
function writeAnimated(a) {
  const v = sampleAnimation(a.an, a.out);
  if (a.number) { a.x.value = v[0]; return; }
  const parts = a.base.slice();
  for (let c = 0; c < v.length; c++) parts[c] = v[c];
  a.x.value = parts.join(' ');
}
function updateAnimations(dt) {
  for (const n of nodes) {                   // sprite sheets with a clock of their own
    const c = n.L && n.L.sheetClock, t = c && n.L.base.loaded[0], total = t && t.sheet && t.sheet.total;
    if (c && c.playing && total > 0) c.time = (((c.time + dt * c.rate) % total) + total) % total;
  }
  for (const a of animated) {
    stepAnimation(a.an, dt);
    writeAnimated(a);
    const n = a.node;
    if (a.target.node && n) n[a.target.key] = NODE_VALUES[a.target.key](a.x);
    else if (a.target.override && n && n.L && n.L.particle) Object.assign(n.L.particle.io, overrides(n.o.instanceoverride));
    for (const [m, u] of a.mats) { const v = vec(a.x, null); if (v) m.fixed.set(u, v); }
    if (n) for (const e of a.an.fired) animationEvent(n, e);
  }
}

// ---- the scene's settings, changed while it runs ------------------------------------------------
// livewall hands a wallpaper the user's values the way Wallpaper Engine does for web pages:
// window.wallpaperPropertyListener.applyUserProperties({ key: { value }, ... }). Every value tied to a
// setting is worked out again; values a script drives are left to the script.

const linkedMaterials = [];
const NODE_VALUES = {
  origin: x => vec(x, [0, 0, 0]).slice(0, 3), scale: x => vec(x, [1, 1, 1]).slice(0, 3),
  angles: x => vec(x, [0, 0, 0]).slice(0, 3), alpha: x => num(x, 1), color: x => vec(x, [1, 1, 1]).slice(0, 3),
  brightness: x => num(x, 1), own: x => bool(x, true), text: x => String(val(x)),
  volume: x => num(x, 1),                     // sound layers (sounds.js reads n.volume)
  zoom: x => num(x, 1), fov: x => num(x, 50), // camera layers (activeCamera)
  intensity: x => num(x, 1),                  // lights, read every frame (models.js); 2975469561 animates two
  maxwidth: x => num(x, 0),                   // text layers (textRows); 2902406982 animates it
};
const NODE_KEYS = { own: 'visible' };          // our name -> the scene file's name, where they differ
function applySettings(changes) {
  const changed = new Set();
  for (const [k, c] of Object.entries(changes || {})) {
    const v = c && typeof c === 'object' && 'value' in c ? c.value : c;
    if (!props[k]) props[k] = {};
    if (props[k].value !== v) { props[k].value = v; changed.add(k); }
  }
  if (!changed.size) return;
  const uses = x => changeable(x) && x.script == null &&
    (typeof x.user === 'string' ? changed.has(x.user) : x.user && changed.has(x.user.name));
  for (const mat of linkedMaterials)
    for (const [u, raw] of mat.linked) if (uses(raw)) { const v = vec(raw, null); if (v) mat.fixed.set(u, v); }
  for (const n of nodes) {
    for (const [key, read] of Object.entries(NODE_VALUES)) {
      const raw = n.o[NODE_KEYS[key] || key];
      if (uses(raw) && (key !== 'text' || n.text != null)) n[key] = read(raw);
    }
    for (const fx of (n.L && n.L.effects) || []) {
      const raw = (n.o.effects || [])[fx.index];
      if (raw && uses(raw.visible)) fx.visible = bool(raw.visible, true);
    }
    for (const [i, l] of ((n.L && n.L.puppet && n.L.puppet.layers) || []).entries()) {
      const raw = n.o.animationlayers[i];
      if (uses(raw.visible)) l.visible = bool(raw.visible, true);
      if (uses(raw.blend)) l.blend = num(raw.blend, 1);
      if (uses(raw.additive)) l.additive = bool(raw.additive, false);
      if (uses(raw.rate)) setLayerRate(l, num(raw.rate, 1));
    }
  }
  if (typeof settingsChanged === 'function') settingsChanged(changed);
}
window.wallpaperPropertyListener = { applyUserProperties: applySettings };
function makeNode(o) {
  const n = {
    id: o.id != null ? o.id : nextId++, name: o.name || '', o, parent: null, L: null, dead: false, t0: time,
    origin: vec(o.origin, [0, 0, 0]).slice(0, 3), scale: vec(o.scale, [1, 1, 1]).slice(0, 3), angles: vec(o.angles, [0, 0, 0]).slice(0, 3),
    own: bool(o.visible, true), alpha: num(o.alpha, 1), color: vec(o.color, [1, 1, 1]).slice(0, 3), brightness: num(o.brightness, 1),
    intensity: num(o.intensity, 1),                     // lights; scripts may change it
    zoom: num(val(o.zoom), 1), fov: num(val(o.fov), 50),  // camera layers; the program's defaults
    text: o.text != null ? String(val(o.text)) : null, solid: bool(o.solid, true), persp: bool(o.perspective, false), stop: bool(o.disablepropagation, false), alignment: val(o.alignment) || 'center',
    edge: edgeSigns(val(o.anchor)), depth: vec(o.parallaxDepth, [1, 1]).slice(0, 2), wf: -1, w: null,
  };
  return n;
}
// A layer made by a script while the scene runs: it appears once its files are loaded.
function createNode(o) {
  const n = makeNode(o);
  if (o.parent != null) n.parent = nodes.find(p => p.id === o.parent) || null;
  nodes.push(n);
  loadNode(n).catch(e => { missing('layer made by a script failed'); console.error(e); });
  return n;
}

// The node's place and whether it shows, parents first; worked out once a frame. m4 is the full 3D
// transform (trs3, the program's rotation order). m is what the flat camera sees of a layer's own
// z = 0 plane: the x, y and translation columns, so a layer tilted in x or y is drawn foreshortened.
const ROOT = { m4: IDENTITY, visible: true };
// "anchor" ties a layer to an edge of the screen: where the screen's shape crops the scene, the layer
// moves in by the cropped amount on that side, so it keeps its distance from the visible edge (measured
// on Dino Run's score text in a 1296 x 759 window; FINDINGS.md). Signs per side: [x, y], y up.
function edgeSigns(a) {
  if (!a || a === 'none' || a === 'center') return null;
  return [/right/.test(a) ? -1 : /left/.test(a) ? 1 : 0, /top/.test(a) ? -1 : /bottom/.test(a) ? 1 : 0];
}
// The camera layer that sets the view: Wallpaper Engine looks through its camera layers from the last
// one back and takes the first that shows (0x1401701B3); with none, the scene's own camera and zoom
// are used. An active camera's zoom (or its playing path's) replaces the scene's zoom (0x1401703C7).
// In a 3D scene its own transform is the view: eye at its origin, looking down its -z axis, its y axis
// up (0x14017B81B). In a flat scene its origin moves the view from the scene's middle: checked in
// Wallpaper Engine on 3521337568 with still copies (origin 0 0 = no camera; 600 300 moves the picture
// left and down by 600 and 300 units; zoom 2 shows half, around the screen's middle). FINDINGS.md.
function activeCamera() {
  for (let i = nodes.length - 1; i >= 0; i--) {
    const n = nodes[i];
    if (n.o.camera !== undefined && !n.dead && world(n).visible) return n;
  }
  return null;
}
// Where a flat scene's view is moved to, in scene units: camera shake, plus the camera layer's place.
function flatShift(op) {
  const [cx, cy] = cameraShake(op.height) || [0, 0], cam = activeCamera();
  if (!cam) return [cx, cy];
  const m = world(cam).m4;
  return [cx + m[12], cy + m[13]];
}
// Screen pixels per scene unit for a flat scene: the scene covers the screen, times the scene's "zoom"
// setting, times the camera's zoom (WE 2.9 0x14019AC09 multiplies the two). The camera's zoom is the active
// camera layer's (0x140170417), else the one scripts set with thisScene.setCameraTransforms (starts at 1).
// Persona 3 Reload (3151551777) has the setting 1.01 and its script sets 1.01 more while its train shakes:
// WE drew it 1.01 larger than a copy without the script (FINDINGS.md 2026-12-14).
function fitScale(op) {
  const cam = activeCamera(), z = num(val(scene.general.zoom), 1), c = cam ? cam.zoom : num(scene.cameraZoom, 1);
  return Math.max(screen.w / op.width, screen.h / op.height) * (z > 0 ? z : 1) * (c > 0 ? c : 1);
}
// How much of the scene the screen crops on each side, in scene units (2D scenes only).
function cropMargin() {
  const op = scene && val(scene.general.orthogonalprojection);
  if (!op) return [0, 0];
  const s = fitScale(op);
  return [(op.width - screen.w / s) / 2, (op.height - screen.h / s) / 2];
}

function world(n) {
  if (n.wf === frameNo) return n.w;
  const p = n.parent && !n.parent.dead ? world(n.parent) : ROOT;
  // Checked only on layers without a parent; a child is moved the same, in its parent's units.
  let origin = n.origin;
  if (n.edge) { const c = cropMargin(); origin = [origin[0] + n.edge[0] * c[0], origin[1] + n.edge[1] * c[1], origin[2]]; }
  // Parallax moves a layer as it is drawn (FINDINGS.md "Camera parallax"): a camera layer is never drawn.
  if (parallax.on && p === ROOT && n.o.camera === undefined) origin = parallaxShift(n, origin);
  const m4 = mat4mul(p.m4, trs3(origin, n.angles, n.scale));
  n.w = { m4, m: [m4[0], m4[1], 0, m4[4], m4[5], 0, m4[12], m4[13], 1], visible: p.visible && n.own };
  n.wf = frameNo;
  return n.w;
}

async function loadNode(n) {
  const o = n.o, shown = world(n).visible;
  if (o.particle) {
    if (!shown && !mayShow(n)) { report.skipped.push(o.name + ': hidden'); return; }
    const sys = await loadParticles(o);
    if (!sys) { report.skipped.push(o.name + ': particles ' + o.particle); return; }
    n.L = { node: n, particle: sys, t0: n.t0 };
    // Emitter i of a "layer image" emitter reads the finished picture of the layer the scene names.
    const deps = (o.dependencies || []).filter(d => d.type === 'emitterimage');
    if (deps.length) sys.layerImage = i => {
      const d = deps.find(d => num(d.index, 0) === i), src = d && nodes.find(m => m.id === +d.id);
      if (!src || !src.L || !src.L.size) return null;
      const [w, h] = src.L.size, [iw, ih] = src.L.inner || src.L.size;
      return { target: composites.get(src.id) || null, size: [w, h], offset: [src.L.ax * iw, src.L.ay * ih], m: world(src).m4 };
    };
    return;
  }
  if (o.text != null) { if (shown || mayShow(n)) await loadText(n); return; }
  if (o.sound) { n.sound = await loadSound(n); return; }
  if (o.light) return;                     // lights are read while drawing (models.js sceneLights)
  if (o.camera !== undefined) {            // read every frame (activeCamera)
    const file = val(o.path) && await getJson(val(o.path));
    if (file && (file.paths || []).length) missing('camera layer paths');   // its own shots: not played yet
    return;
  }
  if (o.model) {
    if (!shown && !mayShow(n)) { report.skipped.push(o.name + ': hidden'); return; }
    const model = await loadModel(n);
    if (model) n.L = { node: n, model };
    return;
  }
  // A shape layer has no picture: its effect draws it (DIRECTDRAW). Its quad is square, the scene's
  // height on a side before the layer's scale (measured in WE, FINDINGS.md "Shape layers").
  if (o.shape) {
    if (!shown && !mayShow(n)) { report.skipped.push(o.name + ': hidden'); return; }
    if (o.shape !== 'quad') { missing('shape ' + o.shape); return; }
    const effects = await loadEffects(n);
    if (!effects.length) return;
    if (effects.length > 1 || effects[0].passes.length > 1) missing('shape layer with several effect passes');
    const side = num(val(scene.general.orthogonalprojection).height, 1080);
    n.L = { node: n, shape: true, effects, size: vec(o.size, null) || [side, side], ...anchor(n.alignment) };
    return;
  }
  if (!o.image) return;                     // a group: only moves its children
  const keep = wanted.has(o.id);
  if (!shown && !keep && !mayShow(n)) { report.skipped.push(o.name + ': hidden'); return; }
  const model = await getJson(o.image);
  if (!model) return;
  // A puppet: the model's mesh, moved by its bones; the layer's shader then compiles with SKINNING.
  // Layers that show what is under them have none (0x1401FBB91).
  const puppet = typeof model.puppet === 'string' && !model.passthrough && !model.fullscreen ? await loadPuppet(model.puppet, o.name) : null;
  const mat = await getJson(model.material);
  const pass = mat && mat.passes && mat.passes[0];
  if (!pass) return;
  if (mat.passes.length > 1) missing('material with several passes');
  // A passthrough layer starts from what is already on the screen under it (or all of it).
  const passthrough = !!(model.passthrough || model.fullscreen), fullscreen = !!model.fullscreen;
  const inst = o.instance || {};
  const { textures, system } = withUserTextures(inst.textures || pass.textures || [], inst.usertextures || pass.usertextures);
  if (!textures[0] && !passthrough) textures[0] = 'util/white';
  const combos = { ...(pass.combos || {}), ...(inst.combos || {}) };
  const blendMode = num(o.colorBlendMode, 0);
  if (blendMode) combos.BLENDMODE = blendMode;
  if (puppet && puppet.bones.length) { combos.SKINNING = 1; combos.BONECOUNT = puppet.bones.length; }
  if (puppet && puppet.morph) combos.MORPHING = 1;           // its blend shapes (models.js puppetMorphData)
  const base = await material(pass.shader, {
    combos, constants: { ...(pass.constantshadervalues || {}), ...userShaderValues(pass), ...(inst.constantshadervalues || {}) },
    textures, system, blending: pass.blending || 'translucent',
  });
  if (!base) { report.skipped.push(o.name + ': shader ' + pass.shader); return; }
  base.depthTest = pass.depthtest !== 'disabled';                 // used in 3D scenes, as for models
  base.depthWrite = writesDepth(pass.depthwrite, base.blending);
  const effects = await loadEffects(n);
  // A passthrough layer without effects only copies what is under it; a full-screen one may have a
  // shader of its own (Neon Sunset's sky), so it is drawn. One another layer reads as its texture is
  // kept: its picture is the copy (the Day/Night Switcher (2983846453) masks with it).
  if (passthrough && !fullscreen && !effects.length && !keep) return;
  const tex0 = base.loaded[0];
  let size = vec(o.size, null);
  if (!size) size = model.width ? [model.width, model.height] : tex0 && tex0.sheet ? [tex0.sheet.w, tex0.sheet.h] : tex0 ? [tex0.w, tex0.h] : [1, 1];
  if (puppet) {                             // the scene's animation layers, each naming an animation by id
    puppet.layers = (o.animationlayers || []).map(l => ({
      anim: puppet.anims.find(a => a.id === num(l.animation, 0)) || null,
      blend: num(l.blend, 1), rate: num(l.rate, 1), visible: bool(l.visible, true), name: l.name || '',
      additive: bool(l.additive, false), start: time, paused: null, ended: [] }));
  }
  // A passthrough layer's effect result goes onto the scene through Wallpaper Engine's
  // materials/util/effectpassthrough (shader genericimage3, blending "normal"), which takes the layer's
  // blend mode against the screen; without a blend mode it is a plain copy.
  const blendOut = passthrough && effects.length && blendMode ?
    await material('genericimage3', { combos: { BLENDMODE: blendMode }, constants: {}, textures: [], blending: 'normal' }) : null;
  n.L = { node: n, keep, base, effects, passthrough, fullscreen, blendOut, solid: !!model.solidlayer, size, ...anchor(n.alignment), fbos: new Map(), composite: null, puppet };
}
// The mesh is in the layer's units around its centre; an anchor other than the centre moves it as it
// moves an image's quad (checked in WE with a top-left anchor: difference 0).
function puppetPlace(L, ctx) {
  const [iw, ih] = L.inner || L.size;
  const shift = new Float32Array([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, L.ax * iw, L.ay * ih, 0, 1]);
  return { ...ctx, mvp: mat4mul(ctx.mvp, shift), model: mat4mul(ctx.model, shift) };
}
// A puppet layer's mesh, posed for the scene time (models.js puppetBones).
function drawPuppet(L, target, ctx) {
  const P = L.puppet, M = P.morph;
  let over = P.bones.length ? { ...ctx.over, g_Bones: puppetBones(P, P.layers, time) } : ctx.over, tex = ctx.tex;
  if (M) {
    if (!M.layout) {                        // the shader's own layout (models.js puppetMorphData)
      const u = L.base.prog.uniforms.find(x => x.name === 'g_MorphOffsets'), size = u ? u.size : 16;
      const at = L.base.prog.uniforms.some(x => x.name === 'g_MorphTargetCount') ? 0 : 1;
      const offsets = new Uint32Array(size);
      for (let t = 0; t < M.n && at + t < size; t++) offsets[at + t] = M.first(t) >>> 0;
      if (at) offsets[0] = M.n;
      M.layout = { at, offsets, weights: new Float32Array(size) };
    }
    const Y = M.layout, w = puppetMorphWeights(P, P.layers, time, Y.weights, Y.at);
    if (Y.at) w[0] = M.scale;
    over = { ...over, g_MorphTargetCount: M.n, g_MorphPositionScale: M.scale, g_MorphOffsets: Y.offsets, g_MorphWeights: w };
    tex = ctx.tex.slice(); tex[5] = M.tex;
  }
  draw(L.base, target, { ...ctx, tex, over,
    drawCall: () => { gl.bindVertexArray(P.vao); gl.drawElements(gl.TRIANGLES, P.count, P.type, 0); gl.bindVertexArray(null); } });
}
async function loadEffects(n) {
  const effects = [];
  for (const [i, e] of (n.o.effects || []).entries()) {
    const visible = bool(e.visible, true);
    if (!visible && !loadHidden && !changeable(e.visible)) continue;
    const fx = await loadEffect(e, n.name);
    if (fx) effects.push(Object.assign(fx, { index: i, visible, name: e.name || '' }));
  }
  return effects;
}
function anchor(align) {                    // where the origin sits on the layer
  let ax = 0, ay = 0;
  if (/left/.test(align)) ax = 0.5; else if (/right/.test(align)) ax = -0.5;
  if (/top/.test(align)) ay = -0.5; else if (/bottom/.test(align)) ay = 0.5;
  return { ax, ay };
}

// ---- text layers: the text is drawn with the layer's font into a texture, then coloured by Wallpaper
// Engine's own font shader. Plain text is a one-channel coverage texture. Outline, blur and drop shadow
// (and "msdf" alone) use the shader's distance-field path: WE builds a glyph atlas at 32 pixels per em
// with a 12-pixel margin and a 24-pixel distance range (FINDINGS.md, "Text: outline, blur, drop shadow
// and background"). The player builds a distance field of the whole text 4 times finer than that atlas
// and reports the atlas-sized resolution to the shader, so every distance comes out in WE's units.
const TEXT_ATLAS = { em: 32, margin: 12, range: 24, fine: 4, maxSide: 4096 };
// The text options, with WE's defaults (its text object's constructor) and its rules for them.
function textStyle(o) {
  const on = k => bool(o[k], false);
  const st = { msdf: on('msdf'), outline: on('outline'), blur: on('blur'), shadow: on('dropshadow'), opaque: on('opaquebackground') };
  st.sdf = st.msdf || st.outline || st.blur || st.shadow;
  st.o = st.outline ? Math.max(num(o.outlinethickness, 4), 1) : 0;
  st.b = st.blur ? Math.max(num(o.blursize, 6), 0.01) : 0;
  st.s = st.shadow ? Math.max(num(o.dropshadowsize, 6), 0.01) : 0;
  st.off = st.shadow ? vec(o.dropshadowoffset, [4, 4]).slice(0, 2) : [0, 0];
  st.outlineColor = vec(o.outlinecolor, [0, 0, 0]).slice(0, 3);
  st.shadowColor = vec(o.dropshadowcolor, [0, 0, 0]).slice(0, 3);
  st.opacity = num(o.dropshadowopacity, 1);
  st.background = vec(o.backgroundcolor, [0, 0, 0]).slice(0, 3);
  st.brightness = num(o.backgroundbrightness, 1);
  // Padding (at most 512 a side) surrounds the text's picture with or without the background: a tint
  // mask painted for Pixels' countdown fits only a picture that wide (FINDINGS.md "Text glyph advances").
  const pad = vec(o.padding, [32, 32]);
  st.pad = [Math.min(pad[0], 512), Math.min(pad[1] != null ? pad[1] : pad[0], 512)];
  st.combos = st.sdf ? {
    MSDF: 1, OUTLINE_ENABLED: st.o >= 1 ? 1 : 0, BLUR_ENABLED: st.b > 0 ? 1 : 0,
    DROP_SHADOW_ENABLED: st.s > 0 || st.off[0] * st.off[0] + st.off[1] * st.off[1] > 1.1920929e-7 ? 1 : 0,
  } : {};
  return st;
}
// The font shader's g_RenderVar0..3. The sizes are in layer pixels; f turns them into atlas pixels
// (32 / pixels per em, the same as WE's 7.68 / point size), with WE's limits.
function textVars(st, px) {
  const f = TEXT_ATLAS.em / px, blur = Math.min(f * st.b, 6);
  let outline = Math.min(5.1, f * st.o);
  if (outline + blur > 5.1) outline = Math.max(5.1 - blur, 0);
  return {
    g_RenderVar0: [TEXT_ATLAS.range, outline, blur, Math.min(f * st.s, 6)],
    g_RenderVar1: [...st.outlineColor, Math.min(f * st.off[0], 6)],
    g_RenderVar2: [...st.shadowColor, Math.min(f * st.off[1], 6)],
    g_RenderVar3: [st.opacity, 0, 0, 0],
  };
}
// Squared distance to the nearest zero along one line (Felzenszwalb and Huttenlocher's method).
function edtLine(g, start, step, n, f, d, v, z) {
  for (let i = 0; i < n; i++) f[i] = g[start + i * step];
  let k = 0;
  v[0] = 0; z[0] = -Infinity; z[1] = Infinity;
  for (let q = 1; q < n; q++) {
    let sq;
    do { const r = v[k]; sq = (f[q] + q * q - f[r] - r * r) / (2 * q - 2 * r); } while (sq <= z[k] && --k > -1);
    k++; v[k] = q; z[k] = sq; z[k + 1] = Infinity;
  }
  for (let q = 0, j = 0; q < n; q++) {
    while (z[j + 1] < q) j++;
    const r = v[j];
    d[q] = f[r] + (q - r) * (q - r);
  }
  for (let i = 0; i < n; i++) g[start + i * step] = d[i];
}
function edt(g, w, h) {
  const n = Math.max(w, h), f = new Float64Array(n), d = new Float64Array(n), v = new Int32Array(n), z = new Float64Array(n + 1);
  for (let x = 0; x < w; x++) edtLine(g, x, w, h, f, d, v, z);
  for (let y = 0; y < h; y++) edtLine(g, y * w, 1, w, f, d, v, z);
}
// Signed distance (positive inside) from a coverage picture, in its pixels: edge pixels start at their
// coverage's distance from half, so the edge sits between pixels as it was drawn.
function signedDistance(alpha, w, h) {
  const out = new Float64Array(w * h), inn = new Float64Array(w * h);
  for (let i = 0; i < w * h; i++) {
    const a = alpha[i] / 255;
    out[i] = a >= 1 ? 0 : a <= 0 ? 1e20 : Math.max(0, 0.5 - a) ** 2;
    inn[i] = a <= 0 ? 0 : a >= 1 ? 1e20 : Math.max(0, a - 0.5) ** 2;
  }
  edt(out, w, h); edt(inn, w, h);
  for (let i = 0; i < w * h; i++) out[i] = Math.sqrt(inn[i]) - Math.sqrt(out[i]);
  return out;
}

const fonts = new Map();
// FreeType (tools/freetype builds freetype.wasm), as Wallpaper Engine draws plain text with it: the
// font at point size x 64 at 300 dpi, each glyph hinted and anti-aliased (FINDINGS.md "Why WE's small
// text looks thinner"). Null where it can't load; the browser then draws all text.
const freetype = (async () => {
  try {
    const { instance } = await WebAssembly.instantiate(await (await fetch('freetype.wasm')).arrayBuffer(), {});
    const x = instance.exports;
    if (x._initialize) x._initialize();
    return x.lw_init() === 0 ? x : null;
  } catch { return null; }
})();
async function ftFace(bytes) {
  const x = await freetype;
  if (!x) return null;
  try {
    const u = bytes instanceof ArrayBuffer ? new Uint8Array(bytes) : bytes, p = x.lw_alloc(u.length);
    new Uint8Array(x.memory.buffer).set(u, p);
    const face = x.lw_face(p, u.length);
    return face ? { x, face, size: 0 } : (x.lw_free(p), null);
  } catch { return null; }
}
// A glyph: its advance (the unhinted one cut down to whole pixels, as Wallpaper Engine moves the pen;
// FINDINGS.md "Text glyph advances"), where its ink ends, and its coverage bitmap. Null if FreeType
// fails on it (a broken font traps), so the browser draws it instead.
function ftGlyph(F, size, cp) {
  try {
    const x = F.x;
    if (F.size !== size) { x.lw_size(F.face, size); F.size = size; }
    const o = x.lw_glyph(F.face, cp);
    if (!o) return null;
    const v = new Int32Array(x.memory.buffer, o, 9), [lin, , left, top, w, h, pitch, buf, mode] = v;
    const mem = new Uint8Array(x.memory.buffer), a = w && h ? new Uint8Array(w * h) : null;
    if (a) for (let y = 0; y < h; y++) for (let i = 0; i < w; i++) {
      const r = buf + y * pitch;                                   // gray 2, mono 1, colour (BGRA) 7
      a[y * w + i] = mode === 1 ? (mem[r + (i >> 3)] >> (7 - (i & 7)) & 1) * 255 : mode === 7 ? mem[r + i * 4 + 3] : mem[r + i];
    }
    return { adv: Math.floor(lin / 65536), right: left + w, left, top, w, h, a };
  } catch { return null; }
}
// Text layers can name a system font: Wallpaper Engine 2.9 keeps these names with the Windows font file
// for each (its string table at 0x140593270), and uses arial.ttf for a font it can't find (0x1401B8969).
const SYSTEM_FONTS = { systemfont_arial: 'arial.ttf', systemfont_calibri: 'calibri.ttf', systemfont_cambria: 'cambria.ttc',
  systemfont_comicsans: 'comic.ttf', systemfont_consolas: 'consola.ttf', systemfont_sansserif: 'micross.ttf',
  systemfont_segoe: 'segoeui.ttf', systemfont_verdana: 'verdana.ttf' };
async function fontFile(path) {
  const sys = SYSTEM_FONTS[path.toLowerCase()];
  if (!sys) {
    const b = await getFile(path);
    if (b || !fontsUrl) return b;
    // Not in the scene: the Windows font that looks most like it
    // (BASE_FONTS in base.js), so text still shows in a similar style. For tests, basefont=<file>
    // stands in for every missing font.
    const stand = q.get('basefont') || BASE_FONTS[path];
    const s = stand && await fetchBytes(fontsUrl + stand);
    if (s) missing('font stood in for: ' + path);
    return s;
  }
  return fontsUrl ? (await fetchBytes(fontsUrl + sys)) || fetchBytes(fontsUrl + 'arial.ttf') : null;
}
// A font: its CSS family and its ascender and descender in ems (from the file's "hhea" table, which
// Wallpaper Engine places text by; null for the browser's own font, measured instead).
function loadFont(path) {
  const plain = { family: 'sans-serif', asc: null, desc: null };
  if (!path) return Promise.resolve(plain);
  if (!fonts.has(path)) fonts.set(path, (async () => {
    const b = await fontFile(path);
    if (!b) { missing('font not found: ' + path); return plain; }
    const family = 'lwfont' + fonts.size;
    for (const bytes of [b, null]) {
      try {
        // The browser checks fonts more strictly than Wallpaper Engine's FreeType does: a font it refuses
        // is rebuilt once (repairFont) and tried again.
        const face = new FontFace(family, bytes ? bytes.slice(0) : repairFont(b));   // a copy: a refused buffer may be detached
        await face.load();
        document.fonts.add(face);
        if (!bytes) missing('font repaired: ' + path);
        return { family, ft: await ftFace(b), ...fontMetrics(b) };
      } catch { /* try the repaired copy, then give up */ }
    }
    missing('font failed: ' + path);
    return plain;
  })());
  return fonts.get(path);
}
// A font file rebuilt so the browser's font checker (OTS) takes it. Faults seen in Workshop fonts that
// Wallpaper Engine accepts: a table not on a 4-byte boundary ("misaligned table"), tables running into
// each other ("overlapping tables"), and character map ranges repeated or out of order ("Out of order end
// range"). Each table is copied to a 4-byte boundary, cut at the next table or the end of the file, and
// the character map is written again from every range that can be read (first mapping of a code wins).
function repairFont(src) {
  const u = src instanceof ArrayBuffer ? new Uint8Array(src) : src, d = new DataView(u.buffer, u.byteOffset, u.byteLength);
  const n = d.getUint16(4), tables = [];
  for (let i = 0; i < n; i++) {
    const o = 12 + i * 16;
    tables.push({ tag: String.fromCharCode(u[o], u[o + 1], u[o + 2], u[o + 3]), off: d.getUint32(o + 8), len: d.getUint32(o + 12) });
  }
  const byOff = [...tables].sort((a, b) => a.off - b.off);
  byOff.forEach((t, i) => {
    const end = Math.min(u.length, i + 1 < byOff.length && byOff[i + 1].off > t.off ? byOff[i + 1].off : u.length);
    t.data = u.subarray(Math.min(t.off, u.length), Math.min(t.off + t.len, end));
  });
  const cmap = tables.find(t => t.tag === 'cmap');
  if (cmap) { const rebuilt = rebuildCmap(cmap.data); if (rebuilt) cmap.data = rebuilt; }
  tables.sort((a, b) => (a.tag < b.tag ? -1 : a.tag > b.tag ? 1 : 0));
  let size = 12 + 16 * n;
  for (const t of tables) size += (t.data.length + 3) & ~3;
  const out = new Uint8Array(size), w = new DataView(out.buffer);
  w.setUint32(0, d.getUint32(0));
  const p2 = 2 ** Math.floor(Math.log2(n));
  w.setUint16(4, n); w.setUint16(6, p2 * 16); w.setUint16(8, Math.log2(p2)); w.setUint16(10, n * 16 - p2 * 16);
  let at = 12 + 16 * n;
  tables.forEach((t, i) => {
    const o = 12 + i * 16;
    for (let k = 0; k < 4; k++) out[o + k] = t.tag.charCodeAt(k);
    let sum = 0;
    for (let k = 0; k < t.data.length; k += 4) sum = (sum + ((t.data[k] << 24) | (t.data[k + 1] << 16) | (t.data[k + 2] << 8) | (t.data[k + 3] | 0))) >>> 0;
    w.setUint32(o + 4, sum); w.setUint32(o + 8, at); w.setUint32(o + 12, t.data.length);
    out.set(t.data, at);
    at += (t.data.length + 3) & ~3;
  });
  return out.buffer;
}
// Every code → glyph mapping a character map's Windows subtables (formats 4 and 12) give, read leniently;
// written back as one format 4 (codes up to U+FFFF) and, when needed, one format 12 subtable.
function rebuildCmap(c) {
  const d = new DataView(c.buffer, c.byteOffset, c.byteLength), map = new Map();
  let symbol = false;
  try {
    for (let i = 0, n = d.getUint16(2); i < n; i++) {
      const pid = d.getUint16(4 + i * 8), eid = d.getUint16(6 + i * 8), off = d.getUint32(8 + i * 8);
      if (pid !== 3 && pid !== 0) continue;
      if (pid === 3 && eid === 0) symbol = true;
      const fmt = d.getUint16(off);
      if (fmt === 4) {
        const segs = d.getUint16(off + 6) / 2, ends = off + 14, starts = ends + segs * 2 + 2, deltas = starts + segs * 2, ranges = deltas + segs * 2;
        for (let s = 0; s < segs; s++) {
          const end = d.getUint16(ends + s * 2), start = d.getUint16(starts + s * 2), delta = d.getInt16(deltas + s * 2), ro = d.getUint16(ranges + s * 2);
          for (let ch = start; ch <= end && ch !== 0xFFFF; ch++) {
            if (map.has(ch)) continue;
            let g;
            if (!ro) g = (ch + delta) & 0xFFFF;
            else {
              const at = ranges + s * 2 + ro + (ch - start) * 2;
              if (at + 2 > c.length) continue;
              g = d.getUint16(at); if (g) g = (g + delta) & 0xFFFF;
            }
            if (g) map.set(ch, g);
          }
        }
      } else if (fmt === 12) {
        for (let k = 0, groups = d.getUint32(off + 12); k < groups; k++) {
          const o = off + 16 + k * 12, start = d.getUint32(o), end = Math.min(d.getUint32(o + 4), start + 0x10FFFF), g0 = d.getUint32(o + 8);
          for (let ch = start; ch <= end; ch++) if (!map.has(ch)) map.set(ch, g0 + ch - start);
        }
      }
    }
  } catch { /* use what was read */ }
  if (!map.size) return null;
  const codes = [...map.keys()].sort((a, b) => a - b);
  // Format 4: runs of codes whose glyphs follow on, each with an idDelta.
  const segs = [];
  for (const ch of codes) {
    if (ch > 0xFFFE) break;
    const last = segs[segs.length - 1];
    if (last && ch === last.end + 1 && map.get(ch) === map.get(last.start) + (ch - last.start)) last.end = ch;
    else segs.push({ start: ch, end: ch });
  }
  segs.push({ start: 0xFFFF, end: 0xFFFF, delta: 1 });
  const f4len = 16 + segs.length * 8, wide = codes[codes.length - 1] > 0xFFFF;
  const groups = [];
  if (wide) for (const ch of codes) {
    const last = groups[groups.length - 1];
    if (last && ch === last.end + 1 && map.get(ch) === last.g + (ch - last.start)) last.end = ch;
    else groups.push({ start: ch, end: ch, g: map.get(ch) });
  }
  const subs = wide ? 2 : 1, f4at = 4 + subs * 8, f12at = f4at + f4len, total = f12at + (wide ? 16 + groups.length * 12 : 0);
  const out = new Uint8Array(total), w = new DataView(out.buffer);
  w.setUint16(2, subs);
  w.setUint16(4, 3); w.setUint16(6, symbol ? 0 : 1); w.setUint32(8, f4at);
  if (wide) { w.setUint16(12, 3); w.setUint16(14, 10); w.setUint32(16, f12at); }
  const n = segs.length, p2 = 2 ** Math.floor(Math.log2(n));
  w.setUint16(f4at, 4); w.setUint16(f4at + 2, f4len);
  w.setUint16(f4at + 6, n * 2); w.setUint16(f4at + 8, p2 * 2); w.setUint16(f4at + 10, Math.log2(p2)); w.setUint16(f4at + 12, n * 2 - p2 * 2);
  segs.forEach((s, i) => {
    w.setUint16(f4at + 14 + i * 2, s.end);
    w.setUint16(f4at + 16 + n * 2 + i * 2, s.start);
    w.setUint16(f4at + 16 + n * 4 + i * 2, s.delta != null ? s.delta : (map.get(s.start) - s.start) & 0xFFFF);
  });
  if (wide) {
    w.setUint16(f12at, 12); w.setUint32(f12at + 4, 16 + groups.length * 12); w.setUint32(f12at + 12, groups.length);
    groups.forEach((g, i) => { const o = f12at + 16 + i * 12; w.setUint32(o, g.start); w.setUint32(o + 4, g.end); w.setUint32(o + 8, g.g); });
  }
  return out;
}
function fontMetrics(b) {
  try {
    const u = b instanceof ArrayBuffer ? new Uint8Array(b) : b, d = new DataView(u.buffer, u.byteOffset, u.byteLength);
    let head = -1, hhea = -1;
    for (let i = 0, n = d.getUint16(4); i < n; i++) {
      const o = 12 + i * 16, tag = String.fromCharCode(u[o], u[o + 1], u[o + 2], u[o + 3]);
      if (tag === 'head') head = d.getUint32(o + 8); else if (tag === 'hhea') hhea = d.getUint32(o + 8);
    }
    if (head < 0 || hhea < 0) return { asc: null, desc: null };
    const em = d.getUint16(head + 18);
    return { asc: d.getInt16(hhea + 4) / em, desc: -d.getInt16(hhea + 6) / em, gap: d.getInt16(hhea + 8) / em };
  } catch { return { asc: null, desc: null }; }
}
async function loadText(n) {
  const o = n.o;
  const style = textStyle(o);
  const font = await loadFont(val(o.font)), family = font.family;
  const t = { tex: gl.createTexture(), fmt: 9, res: [1, 1, 1, 1], u: 1, v: 1, w: 1, h: 1, mips: 1, sheet: null };
  textures.set('_text_' + n.id, Promise.resolve(t));
  const base = await material('font', { textures: ['_text_' + n.id], blending: 'translucent', combos: style.combos });
  if (!base) { report.skipped.push(n.name + ': font shader'); return; }
  // The background: WE's "fontbackground" material, a flat colour.
  const background = style.opaque ? await material('flat', { blending: 'translucent' }) : null;
  const effects = await loadEffects(n);
  n.L = { node: n, textLayer: true, family, font, style, background, vars: {}, tex: t, drawn: null, keep: wanted.has(o.id), base, effects, passthrough: false, fullscreen: false,
    solid: false, size: [1, 1], ax: 0, ay: 0, fbos: new Map(), composite: null };
  drawText(n);
}
// Line breaking with a text layer's limits, as Wallpaper Engine breaks lines (measured in WE with a
// copy of 2902406982 holding long texts; FINDINGS.md "Text width and row limits"). "limitwidth" wraps
// each line at "maxwidth" layer units: at a space, or between two characters of a wide script (Chinese,
// Japanese, Korean), or inside a word too long for a line. "limitrows" keeps "maxrows" rows: the last
// is filled from where it starts, character by character, as far as the width allows, and with
// "limituseellipsis" so that it fits with "..." added, which then ends it.
const WIDE_CHAR = /[\u1100-\u115F\u2E80-\uA4CF\uAC00-\uD7A3\uF900-\uFAFF\uFE30-\uFE4F\uFF00-\uFF60\uFFE0-\uFFE6]/;
function breakLine(para, fits) {
  const rows = [];
  let start = 0, brk = -1;                     // where the row starts in para; the last place it may break
  const spaceOrWide = ch => /\s/.test(ch) || WIDE_CHAR.test(ch);
  for (let i = 0; i < para.length; i++) {
    const ch = para[i];
    if (WIDE_CHAR.test(ch) && i > start) brk = i;
    if (i > start && !/\s/.test(ch) && !fits(para.slice(start, i + 1))) {
      const cut = brk > start ? brk : i;
      rows.push({ text: para.slice(start, cut).trimEnd(), start });
      start = cut;
      while (start < para.length && /\s/.test(para[start])) start++;
      brk = -1; i = start - 1;                  // look at the carried characters again
      continue;
    }
    if (spaceOrWide(ch)) brk = i + 1;
  }
  if (start < para.length || !rows.length) rows.push({ text: para.slice(start), start });
  return rows;
}
// n.maxwidth: the width a keyframe animation or a script set (3358993827's media widget scripts it).
function textRows(text, o, ink, n) {
  const maxW = bool(val(o.limitwidth), false) ? (n && n.maxwidth != null ? n.maxwidth : num(val(o.maxwidth), 0)) : 0;
  const fits = s => !(maxW > 0) || ink(s) <= maxW;
  const rows = [];
  for (const para of text.split('\n')) for (const r of breakLine(para, fits)) rows.push({ ...r, para });
  const maxR = bool(val(o.limitrows), false) ? Math.max(1, Math.round(num(val(o.maxrows), 1))) : 0;
  if (!maxR || rows.length <= maxR) return rows.map(r => r.text);
  const last = rows[maxR - 1], rest = last.para.slice(last.start), dots = bool(val(o.limituseellipsis), false) ? '...' : '';
  let k = 0;
  while (k < rest.length && fits(rest.slice(0, k + 1) + dots)) k++;
  return rows.slice(0, maxR - 1).map(r => r.text).concat([dots ? rest.slice(0, k).trimEnd() + dots : rest.slice(0, k)]);
}
// Point sizes are at 300 dots per inch: the size in pixels is points * 300 / 72.
const textCanvas = document.createElement('canvas');
function drawText(n) {
  const L = n.L, o = n.o;
  const pt = n.pointsize != null ? n.pointsize : num(o.pointsize, 32);
  if (L.drawn === n.text && L.drawnPt === pt && L.drawnW === n.maxwidth) return;
  L.drawn = n.text; L.drawnPt = pt; L.drawnW = n.maxwidth;
  const px = pt * 300 / 72, st = L.style, pad = st.pad;
  const c = textCanvas.getContext('2d', { willReadFrequently: true });
  const font = px + 'px "' + L.family + '"';
  c.font = font;
  // Placement, as Wallpaper Engine does it (measured with three fonts; FINDINGS.md "Text placement"):
  // a line is as wide as its last glyph's ink reaches (its right side bearing does not count), and
  // a line is the font's ascender plus descender tall. The alignment puts the text against the layer's
  // origin: right-aligned text ends there, left-aligned starts there; top-aligned text hangs below it,
  // bottom-aligned stands on it, and centred text is centred on its ascender alone. The layer's "size"
  // box plays no part. Each further line comes one line step lower: the font's ascender, descender and
// line gap together, rounded to whole pixels, as FreeType's line height is (3122339805, FreePixel 9 pt:
// 14.75 pixels a line in both Wallpaper Engine captures, 13.25 without the gap; FINDINGS.md). The
// padded background box was not checked.
  const fm = L.font || {}, m = c.measureText('Hg');
  const asc = fm.asc != null ? fm.asc * px : m.fontBoundingBoxAscent || px * 0.8;
  const desc = fm.desc != null ? fm.desc * px : m.fontBoundingBoxDescent || px * 0.25, lineH = asc + desc;
  const step = fm.gap != null && fm.asc != null ? Math.round((fm.asc + fm.desc + fm.gap) * px) : lineH;
  // Each glyph moves the pen by its advance cut down to whole pixels (Wallpaper Engine captures of
  // FreePixel at 6 to 16 pt: 9 pt's 18.75 becomes 18; FINDINGS.md "Text glyph advances").
  // Plain text takes its glyphs from FreeType, hinted as Wallpaper Engine's are (ftGlyph); text drawn
  // from a distance field, and any font FreeType can't read, from the browser.
  const ftFace = !st.sdf && fm.ft ? fm.ft : null, ftSize = Math.trunc(pt * 64);
  if (!L.glyphs || L.glyphs.font !== font || L.glyphs.ft !== ftFace) L.glyphs = { font, ft: ftFace, m: new Map() };
  const glyph = ch => {
    let g = L.glyphs.m.get(ch);
    if (!g) {
      g = ftFace && ftGlyph(ftFace, ftSize, ch.codePointAt(0));
      if (!g) { const t = c.measureText(ch); g = { adv: Math.floor(t.width), right: t.actualBoundingBoxRight }; }
      L.glyphs.m.set(ch, g);
    }
    return g;
  };
  const ink = l => {
    let x = 0, r = 0;
    for (const ch of l) { const g = glyph(ch); if (ch.trim()) r = x + g.right; x += g.adv; }
    return l.trim() ? Math.max(0, r) : x;
  };
  const lines = textRows(String(n.text), o, ink, n);
  const widths = lines.map(ink);
  const W = Math.max(1, Math.ceil(Math.max(...widths) + 2 * pad[0])), H = Math.max(1, Math.ceil((lines.length - 1) * step + lineH + 2 * pad[1]));
  // Distance-field text: the texture adds WE's margin round the box and is k texels per layer pixel.
  const M = st.sdf ? TEXT_ATLAS.margin * px / TEXT_ATLAS.em : 0, TW = W + 2 * M, TH = H + 2 * M;
  const k = st.sdf ? Math.min(TEXT_ATLAS.fine * TEXT_ATLAS.em / px, TEXT_ATLAS.maxSide / Math.max(TW, TH)) : 1;
  const cw = st.sdf ? Math.max(1, Math.ceil(TW * k)) : W, ch = st.sdf ? Math.max(1, Math.ceil(TH * k)) : H;
  const ha = val(o.horizontalalign) || 'center', va = val(o.verticalalign) || 'center', inW = W - 2 * pad[0];
  const lineX = i => pad[0] + (ha === 'left' ? 0 : ha === 'right' ? inW - widths[i] : (inW - widths[i]) / 2);
  let a;
  if (ftFace) {                              // glyph bitmaps at whole pixels on each line's baseline
    a = new Uint8Array(cw * ch);
    lines.forEach((l, i) => {
      let gx = Math.round(lineX(i));
      const base = Math.round(pad[1] + i * step + asc);
      for (const chr of l) {
        const g = glyph(chr);
        if (g.a) for (let y = 0, y0 = base - g.top; y < g.h; y++) {
          const ty = y0 + y;
          if (ty < 0 || ty >= ch) continue;
          for (let x = 0, x0 = gx + g.left; x < g.w; x++) {
            const tx = x0 + x, v = g.a[y * g.w + x];
            if (tx >= 0 && tx < cw && v > a[ty * cw + tx]) a[ty * cw + tx] = v;
          }
        }
        gx += g.adv;
      }
    });
  } else {
    textCanvas.width = cw; textCanvas.height = ch;
    c.font = font;
    c.clearRect(0, 0, cw, ch);
    if (st.sdf) c.setTransform(k, 0, 0, k, M * k, M * k);
    c.fillStyle = '#fff';
    c.textBaseline = 'alphabetic';
    c.textAlign = 'left';
    lines.forEach((l, i) => {
      let gx = lineX(i);
      for (const chr of l) { c.fillText(chr, gx, pad[1] + i * step + asc); gx += glyph(chr).adv; }
    });
    c.setTransform(1, 0, 0, 1, 0, 0);
    const rgba = c.getImageData(0, 0, cw, ch).data;
    a = new Uint8Array(cw * ch);
    for (let i = 0; i < a.length; i++) a[i] = rgba[i * 4 + 3];
  }
  // The text, not its padding, goes against the origin; the padding sticks out round it. ax and ay
  // are fractions of the padded box, which is what they are multiplied by.
  const bw = W - 2 * pad[0], bh = H - 2 * pad[1];
  L.ax = (ha === 'left' ? 0.5 : ha === 'right' ? -0.5 : 0) * bw / W;
  L.ay = (va === 'top' ? -0.5 * bh : va === 'bottom' ? 0.5 * bh : -desc / 2) / H;
  const t = L.tex;
  gl.bindTexture(gl.TEXTURE_2D, t.tex);
  gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
  if (st.sdf) {                              // the field in atlas pixels: 0.5 + distance / range, in all three channels
    const d = signedDistance(a, cw, ch), toAtlas = TEXT_ATLAS.em / px / k, field = new Uint8Array(cw * ch * 4);
    for (let i = 0; i < cw * ch; i++) {
      const v = Math.round(Math.max(0, Math.min(1, 0.5 + d[i] * toAtlas / TEXT_ATLAS.range)) * 255);
      field[i * 4] = field[i * 4 + 1] = field[i * 4 + 2] = v; field[i * 4 + 3] = 255;
    }
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, cw, ch, 0, gl.RGBA, gl.UNSIGNED_BYTE, field);
  } else gl.texImage2D(gl.TEXTURE_2D, 0, gl.R8, W, H, 0, gl.RED, gl.UNSIGNED_BYTE, a);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
  const rw = st.sdf ? TW * TEXT_ATLAS.em / px : W, rh = st.sdf ? TH * TEXT_ATLAS.em / px : H;
  t.res = [rw, rh, rw, rh]; t.w = TW; t.h = TH;
  L.size = [TW, TH]; L.inner = [W, H];           // the anchor and the background use the box without margin
  L.vars = st.sdf ? textVars(st, px) : {};
}

function resize() {
  const dpr = window.devicePixelRatio || 1;
  const cw = Math.round(innerWidth * dpr), ch = Math.round(innerHeight * dpr);
  const hdrFrame = hdrOn();
  if (screen.rt && screen.w === cw && screen.h === ch && screen.hdr === hdrFrame) return;
  canvas.width = cw; canvas.height = ch;
  freeTarget(screen.rt); freeTarget(screen.copy); freeTarget(screen.mip); screen.mip = null;
  screen.w = cw; screen.h = ch;
  const fmt = hdrFrame ? 'rgba16161616f' : 'rgba8888';
  screen.rt = makeTarget(cw, ch, fmt); screen.copy = makeTarget(cw, ch, fmt); screen.hdr = hdrFrame;
  // 3D models and 3D scenes (no flat projection: drawn through the 3D camera) need a depth buffer.
  if (scene && (scene.objects.some(o => o.model) || !scene.general.orthogonalprojection)) {
    const db = gl.createRenderbuffer();
    gl.bindRenderbuffer(gl.RENDERBUFFER, db);
    gl.renderbufferStorage(gl.RENDERBUFFER, gl.DEPTH_COMPONENT24, cw, ch);
    gl.bindFramebuffer(gl.FRAMEBUFFER, screen.rt.fb);
    gl.framebufferRenderbuffer(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.RENDERBUFFER, db);
    if (screen.depth) gl.deleteRenderbuffer(screen.depth);
    screen.depth = db;
    freeTarget(screen.refl); screen.refl = null;
    if (needsReflection()) {                                   // reflections: see models.js
      screen.refl = makeTarget(cw, ch);
      gl.bindFramebuffer(gl.FRAMEBUFFER, screen.refl.fb);
      gl.framebufferRenderbuffer(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.RENDERBUFFER, db);
    }
  }
}

// Everything is drawn upside down into our own targets, so that row 0 is the top in all of them
// (as in the textures), and turned the right way up when shown. The turn is made at the end of
// every vertex shader (program()); matrices and quads use Wallpaper Engine's layout, +y up.
// Camera shake, as Wallpaper Engine moves the camera (FINDINGS.md "Camera shake"): with
// t = speed² × seconds, the direction (cos t, sin 1.333t, sin t), its length raised to roughness³
// (unless that is about 0 or 1), times amplitude × 0.1. A flat scene has no third part, and the
// offset is also scaled by its height × 0.1. The offset moves the eye and what it looks at.
function cameraShake(flatHeight) {
  const g = scene.general;
  if (!bool(g.camerashake, false)) return null;
  const speed = num(g.camerashakespeed, 0), t = speed * speed * time, flat = flatHeight != null;
  let x = Math.cos(t), y = Math.sin(1.333 * t), z = flat ? 0 : Math.sin(t);
  const e = Math.pow(num(g.camerashakeroughness, 0), 3);
  if (e > 0.001 && e !== 1) { const len = Math.hypot(x, y, z), k = len ? Math.pow(len, e) / len : 0; x *= k; y *= k; z *= k; }
  const a = num(g.camerashakeamplitude, 0) * 0.1 * (flat ? 0.1 * flatHeight : 1);
  return [x * a, y * a, z * a];
}

const FLAT_DEPTH = 2000;                   // the flat camera's near and far distance, -2000 and 2000
function sceneProjection() {
  const op = val(scene.general.orthogonalprojection) || { width: screen.w, height: screen.h };
  const s = fitScale(op);
  const sx = 2 * s / screen.w, sy = 2 * s / screen.h, [cx, cy] = flatShift(op);
  // Depth: Wallpaper Engine's flat camera keeps only what lies within FLAT_DEPTH in front of or behind
  // the camera (FINDINGS.md "The 3D camera"; checked: a particle at z ±1990 shows, at ±2010 not).
  const cam = scene.camera || {}, eye = vec(cam.eye, [0, 0, 0]), ahead = norm3(sub3(vec(cam.center, [0, 0, -1]), eye));
  const [ax, ay, az] = ahead.map(v => v / FLAT_DEPTH);
  const m = new Float32Array([sx, 0, ax, 0, 0, sy, ay, 0, 0, 0, az, 0, (-op.width / 2 - cx) * sx, -(op.height / 2 + cy) * sy, -dot3(ahead, eye) / FLAT_DEPTH, 1]);
  // A layer marked "perspective" is seen by a camera with the scene's perspectiveoverridefov (95 by
  // default), standing where depth 0 fills the same view, so nearer layers grow and farther ones
  // shrink (FINDINGS.md "Perspective layers"). Its w is 1 + (distance ahead of the eye) / d.
  const fov = Math.min(Math.max(num(val(scene.general.perspectiveoverridefov), 95), 0.1), 179.9);
  const k = 2 * Math.tan(fov * Math.PI / 360) * s / screen.h;   // 1 / d: the view is screen.h / s units tall
  m.persp = m.slice();
  m.persp[3] = ahead[0] * k; m.persp[7] = ahead[1] * k; m.persp[11] = ahead[2] * k; m.persp[15] = 1 - dot3(ahead, eye) * k;
  return m;
}

// The mouse in scene units (y up), from the same fit and camera as sceneProjection.
function pointerScene() {
  const op = val(scene.general.orthogonalprojection) || { width: screen.w, height: screen.h };
  const s = fitScale(op), [cx, cy] = flatShift(op);
  return [(pointer[0] * screen.w - screen.w / 2) / s + op.width / 2 + cx, op.height / 2 - (pointer[1] * screen.h - screen.h / 2) / s + cy];
}

function frameCopy() {
  if (!screen.copied) {
    gl.bindFramebuffer(gl.READ_FRAMEBUFFER, screen.rt.fb);
    gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, screen.copy.fb);
    gl.blitFramebuffer(0, 0, screen.w, screen.h, 0, 0, screen.w, screen.h, gl.COLOR_BUFFER_BIT, gl.NEAREST);
    screen.copied = true;
  }
  return screen.copy;
}
// _rt_MipMappedFrameBuffer: the last finished frame (before bloom) with its mipmap chain. Measured in WE
// on the Knight demo (FINDINGS.md "Mip-mapped screen copy"): reflections show the previous frame, not the
// screen so far (0.5 against 1.4 with reflection), and g_Texture3MipMapInfo, the blur at roughness 1, is
// the level count less 5 (best 6 at 1296×759 and 5 at 656×399). WE makes it at the screen's size asking
// for 15 levels (0x14017223A). The first frame has no last frame: it takes the screen so far.
function mipFrameCopy() {
  if (!screen.mip) {
    const levels = Math.floor(Math.log2(Math.max(screen.w, screen.h))) + 1, tex = gl.createTexture();
    gl.bindTexture(gl.TEXTURE_2D, tex);
    gl.texStorage2D(gl.TEXTURE_2D, levels, screen.hdr ? gl.RGBA16F : gl.RGBA8, screen.w, screen.h);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR_MIPMAP_LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
    gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
    const fb = gl.createFramebuffer();
    gl.bindFramebuffer(gl.FRAMEBUFFER, fb);
    gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, tex, 0);
    screen.mip = { tex, fb, w: screen.w, h: screen.h, res: [screen.w, screen.h, screen.w, screen.h], u: 1, v: 1, fmt: 0, mips: Math.max(1, levels - 5), target: true };
    fillMipCopy();
    gl.bindFramebuffer(gl.FRAMEBUFFER, screen.rt.fb);
  }
  screen.mipUsed = true;
  return screen.mip;
}
// At the end of a frame whose layers read the copy: the finished picture goes into it for the next frame.
function fillMipCopy() {
  gl.bindFramebuffer(gl.READ_FRAMEBUFFER, screen.rt.fb);
  gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, screen.mip.fb);
  gl.blitFramebuffer(0, 0, screen.w, screen.h, 0, 0, screen.w, screen.h, gl.COLOR_BUFFER_BIT, gl.NEAREST);
  gl.bindTexture(gl.TEXTURE_2D, screen.mip.tex);
  gl.generateMipmap(gl.TEXTURE_2D);
}
// Whether a pass writes depth (FINDINGS.md "Depth comes from the material and the blending"): the material's
// depthwrite, but Wallpaper Engine's renderer picks its no-write depth state for every translucent or additive
// draw (0x140099F84), whatever the material asks. normal and alphatocoverage follow the material.
function writesDepth(depthwrite, blending) { return depthwrite !== 'disabled' && blending !== 'translucent' && blending !== 'additive'; }
const FRAME_COPIES = new Set(['_rt_FullFrameBuffer', '_rt_MipMappedFrameBuffer']);   // copies of the screen so far
const composites = new Map();               // layer id -> its finished picture, for other layers to read
function named(name, layer, prev, input) {
  if (name === 'previous' || name === 'prev') return input || prev;
  if (name === '_rt_MipMappedFrameBuffer') return mipFrameCopy();
  if (FRAME_COPIES.has(name)) return frameCopy();
  if (name === '_rt_Reflection' && screen.refl) return screen.refl;
  if (name === '_rt_shadowAtlas') return screen.shadow || null;
  const m = /^_rt_imageLayerComposite_(\d+)_/.exec(name);
  // A layer naming its own composite means the picture its effects are working on (a full-screen
  // post-processing layer in the Workshop scene "Angel - Lady Demon" binds its first effect to it).
  if (m && layer && layer.node && +m[1] === layer.node.o.id) return input || prev;
  if (m) return composites.get(+m[1]) || null;
  // Buffers an effect keeps between frames are named "<buffer>_<layer id>_<effect id>" in the scene.
  const t = layer && (layer.fbos.get((layer.alias && layer.alias.get(name)) || name) || layer.fbos.get(name.replace(/_(?:\d+|fullscreen)_\d+$/, '')));
  if (!t && name.startsWith('_rt_') && !reportedTargets.has(name)) { reportedTargets.add(name); missing('render target ' + name); }
  return t || null;
}
const reportedTargets = new Set();

function usedUnits(mat) {
  return mat.prog.used || (mat.prog.used = new Set(mat.prog.uniforms.filter(u => u.unit >= 0).map(u => u.unit)));
}
function texturesFor(mat, layer, prev, bind, input) {
  const tex = mat.loaded.slice();
  // Only the slots the compiled shader samples: a slot cut out by a combo (the shadow map without a
  // shadow-casting light, the frame copy when no effect reads it) costs nothing and isn't missing.
  const used = usedUnits(mat);
  mat.units.forEach((n, i) => { if (n && used.has(i) && (n.startsWith('_rt_') || n === 'previous')) tex[i] = named(n, layer, prev, input); });
  (mat.system || []).forEach((n, i) => { const t = n && SYSTEM_TEXTURES.get(n); if (t && used.has(i)) tex[i] = t; });
  // A slot the shader doesn't sample still gives its size (g_TextureNResolution): the neon sunset's sky
  // takes its aspect from the screen copy in slot 0 without reading it. No copy is made for that.
  mat.units.forEach((n, i) => { if (!used.has(i) && FRAME_COPIES.has(n)) tex[i] = { res: [screen.w, screen.h, screen.w, screen.h] }; });
  if (prev && (!mat.units[0] || mat.units[0] === 'previous' || !mat.units[0].startsWith('_rt_'))) tex[0] = prev;
  for (const b of bind || []) if (used.has(b.index)) tex[b.index] = named(b.name, layer, prev, input);
  return tex;
}

// The part of the texture to show: all of the picture, or the current frame of a sprite sheet.
// Layers share the scene clock, unless a script gave the layer its own (scripts.js, getTextureAnimation).
function frameUV(t, L) {
  if (!t) return [0, 0, 1, 1];
  const s = t.sheet;
  if (!s || !s.list) return [0, 0, t.u, t.v];
  const total = s.total != null ? s.total : (s.total = s.list.reduce((a, f) => a + f.time, 0));
  const clock = L && L.sheetClock;
  let k = clock ? clock.time : total > 0 ? time % total : 0, f = s.list[0];
  for (const g of s.list) { if (k < g.time) { f = g; break; } k -= g.time; }
  if (t.texs) t.tex = t.texs[f.image] || t.texs[0];   // read when the layer's textures are bound, right after
  const [w, h] = (t.sizes && t.sizes[f.image]) || t.res;
  return [f.x / w, f.y / h, (f.x + f.w) / w, (f.y + f.h) / h];
}

function layerValues(n) {
  return { g_Brightness: n.brightness !== 1 ? [n.brightness] : null, g_UserAlpha: n.alpha !== 1 ? [n.alpha] : null };
}

// A shape layer: its effect's pass draws straight onto the scene and adds its colour times its alpha
// (measured in WE with a test effect at alpha 1 and 0.5: scene + colour × alpha).
function drawShape(L, model, mvp, proj) {
  const [w, h] = L.size;
  setQuad(-w / 2 + L.ax * w, h / 2 + L.ay * h, w / 2 + L.ax * w, -h / 2 + L.ay * h, 0, 0, 1, 1);
  for (const fx of L.effects) if (fx.visible) for (const p of fx.passes) if (!p.command && !p.target)
    draw(p.mat, screen.rt, { mvp, model, vp: proj, tex: texturesFor(p.mat, L, null, p.bind, null), blend: 'additive', over: layerValues(L.node) });
  screen.copied = false;
}
function drawLayer(L, proj, cam) {
  const n = L.node, w0 = world(n), visible = w0.visible, model = cam ? w0.m4 : affine4(w0.m);
  if (!cam && n.persp && proj.persp) { model[14] = w0.m4[14]; proj = proj.persp; }   // keeps its depth
  if (L.particle) {
    if (!visible) return;
    L.m = w0.m4;                             // particles move in z too: a tilt shows it
    drawParticles(L, proj, pointerScene(), cam);
    screen.copied = false;
    return;
  }
  if (!visible && !L.keep) return;
  if (L.shape) { drawShape(L, model, mat4mul(proj, model), proj); return; }
  if (L.textLayer) drawText(n);
  // Newer ("version") image materials take the layer colour only; with Ultra the layer brightness is
  // folded into it, so the layer can be brighter than white (inferred, FINDINGS.md "HDR brightness").
  const over = screen.hdr ? n.brightness : 1;
  const color4 = [n.color[0] * over, n.color[1] * over, n.color[2] * over, n.alpha];
  const effects = L.effects.filter(f => f.visible);
  const [w, h] = L.size, [iw, ih] = L.inner || L.size;
  const x0 = -w / 2 + L.ax * iw, x1 = w / 2 + L.ax * iw, y0 = h / 2 + L.ay * ih, y1 = -h / 2 + L.ay * ih;
  const mvp = mat4mul(proj, model);
  // A text layer's background: its colour (times its brightness in HDR scenes, as WE does) at the
  // layer's opacity.
  const bg = L.background && [...L.style.background.map(c => c * (screen.hdr ? L.style.brightness : 1)), n.alpha];
  // A passthrough layer whose effects are all off only copies what is under it: nothing to draw (its
  // material, composelayer, fills its own picture, not its rectangle on the screen; drawn on the screen
  // it covered all of Lonely Cat with a magnified copy of one corner).
  if (!effects.length && !L.keep && L.passthrough && !L.fullscreen) return;
  if (!effects.length && !L.keep) {                       // the plain case: straight onto the scene
    if (bg) {
      setQuad(-iw / 2 + L.ax * iw, ih / 2 + L.ay * ih, iw / 2 + L.ax * iw, -ih / 2 + L.ay * ih, 0, 0, 1, 1);
      draw(L.background, screen.rt, { mvp, model, vp: proj, tex: [], color4: bg });
    }
    const tex = texturesFor(L.base, L, null);
    if (L.puppet) {
      // A puppet's mesh has coordinates for one frame (2936703786's face, a 50-frame sheet on a mesh).
      const frame = L.base.loaded[0] && L.base.loaded[0].sheet ? frameUV(L.base.loaded[0], L) : null;
      drawPuppet(L, screen.rt, puppetPlace(L, { mvp, model, vp: proj, tex, color4, frame, over: layerValues(n) }));
      screen.copied = false;
      return;
    }
    const uv = frameUV(L.base.loaded[0], L);
    if (L.fullscreen) setQuad(-1, 1, 1, -1, 0, 0, 1, 1); else setQuad(x0, y0, x1, y1, uv[0], uv[1], uv[2], uv[3]);
    draw(L.base, screen.rt, { mvp: L.fullscreen ? IDENTITY : mvp, model, vp: proj, tex, color4, over: L.textLayer ? { ...layerValues(n), ...L.vars } : layerValues(n) });
    screen.copied = false;
    return;
  }
  // With effects: the effects work on the layer's own picture in a target of its own; the layer's
  // material (colour, opacity, blend mode) then puts the result on the scene.
  const t0 = L.base.loaded[0];
  let bw, bh;
  if (L.fullscreen) { bw = screen.w; bh = screen.h; }
  // A solid layer made from a texture (an image material, 3358993827's util/white) is sized like a picture
  // layer, from its texture: WE gives its effects the texture's size (its dot effect's dots stretch with the
  // screen, as on a picture layer with that texture; test copies, FINDINGS.md 2026-12-14). One without a
  // texture (shader flat) takes its own size.
  else if (L.passthrough || L.textLayer || !t0) { bw = Math.abs(w); bh = Math.abs(h); }
  else if (t0.sheet) { bw = t0.sheet.w; bh = t0.sheet.h; }
  else { bw = t0.w; bh = t0.h; }
  const k = Math.min(1, 4096 / Math.max(bw, bh));
  bw = Math.max(1, Math.round(bw * k)); bh = Math.max(1, Math.round(bh * k));
  // A layer whose texture is marked "no smoothing" keeps that through its effect pictures: Wallpaper Engine
  // draws it sharp when stretched (checked on Dino Run with the scroll effect; FINDINGS.md).
  const point = !!(t0 && t0.nearest);
  const fxTex = L.fullscreen ? IDENTITY : mat4mul(mvp, new Float32Array([(x1 - x0) / 2, 0, 0, 0, 0, (y0 - y1) / 2, 0, 0, 0, 0, 1, 0, (x0 + x1) / 2, (y0 + y1) / 2, 0, 1]));
  let prev = takeTemp(bw, bh);
  setFilter(prev, point);
  const first = prev, clearFirst = () => { gl.bindFramebuffer(gl.FRAMEBUFFER, first.fb); gl.clearColor(0, 0, 0, 0); gl.clear(gl.COLOR_BUFFER_BIT); };
  if (mayStandStill(L)) taking = { list: [bw, bh, visible ? 1 : 0], ops: [clearFirst], wrote: new Map([[first, 1]]), quad: [0, 0, 0, 0, 0, 0, 0, 0], marks: [], reused: -1 };
  else clearFirst();
  const noted = taking;
  if (L.fullscreen) {
    setQuad(-1, 1, 1, -1, 0, 0, 1, 1);
    draw(L.base, prev, { mvp: IDENTITY, tex: texturesFor(L.base, L, null), blend: 'normal' });
  } else if (L.passthrough) {
    setQuad(x0, y0, x1, y1, 0, 0, 1, 1);
    draw(L.base, prev, { mvp, model, vp: proj, tex: texturesFor(L.base, L, null), blend: 'normal' });
    groupEnd(L);                                          // a group: its children are taken in, the screen comes back
  } else if (L.solid) {                                   // a solid layer's colour is what the effects work on
    // With its own textures: a solid made from an image material samples util/white (3358993827's dot
    // pattern); with none bound it read as clear and the layer vanished.
    setQuad(-1, 1, 1, -1, 0, 0, 1, 1);
    draw(L.base, prev, { mvp: IDENTITY, tex: texturesFor(L.base, L, null), color4: [n.color[0], n.color[1], n.color[2], n.alpha], blend: 'normal' });
  } else if (L.textLayer) {                               // the text, coloured, is what the effects work on
    setQuad(-1, 1, 1, -1, 0, 0, 1, 1);
    // The effects work on the letters drawn over what is on the screen under them, with the alpha of the
    // letters alone, as Wallpaper Engine does: an effect that makes the background opaque shows that background
    // (3663841730's clock: edge glow with "Background alpha" 1 showed no box in WE, livewall a white one).
    // The letters go on translucent, as every one of WE's font materials (materials/fonts/basefont*.json).
    if (bg) { gl.clearColor(...bg); gl.clear(gl.COLOR_BUFFER_BIT); }   // WE clears the layer to its background
    else draw(behindMat, prev, { mvp: IDENTITY, fxTex, tex: [frameCopy()], blend: 'normal' });
    draw(L.base, prev, { mvp: IDENTITY, tex: [t0], color4, blend: 'translucent', over: L.vars });
  } else if (t0) {
    // Wallpaper Engine puts the layer colour and opacity on the picture before the effects run, not on
    // their result (checked with edited light shafts copies: colour 0.569 and a shader adding 0.3 gave
    // 0.869 on white, and opacity 0.5 stayed in the alpha the shader overwrote; FINDINGS.md). The
    // layer's material then puts the result on the scene with white and full opacity.
    const uv = frameUV(t0, L);
    setQuad(-1, 1, 1, -1, uv[0], uv[1], uv[2], uv[3]);
    // The HDR brightness (folded into the colour with Ultra) stays for the end: the effect pictures hold
    // 0..1, and a brightness of 3 would be cut to 1 here (Razer Bedroom's light strips lost their glow).
    draw(tintMat, prev, { mvp: IDENTITY, tex: [t0], color4: [n.color[0], n.color[1], n.color[2], n.alpha], blend: 'normal' });
  }
  const fxMvp = new Float32Array([2 / bw, 0, 0, 0, 0, 2 / bh, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]);
  const fxTexInv = invert4(fxTex);
  // Wallpaper Engine draws the last effect pass straight onto the screen, so it reads its input at the
  // layer's size on screen, not at the picture's (checked on Dino Run's grass: one scroll effect keeps
  // every texel of a 32-pixel tile repeated 14 times; a second effect after it makes the first one
  // blocky; FINDINGS.md). The last pass here goes into a picture of the layer's size on screen. Layers
  // that others read keep the picture size, as that path was not checked.
  let lastPass = null, sw = bw, sh = bh;
  if (visible && !L.keep && !L.fullscreen && !mvp[3] && !mvp[7]) {
    for (const fx of effects) for (const p of fx.passes) if (!p.command && !p.target) lastPass = p;
    const ux = Math.hypot(mvp[0] * screen.w / 2, mvp[1] * screen.h / 2), uy = Math.hypot(mvp[4] * screen.w / 2, mvp[5] * screen.h / 2);
    const k2 = Math.min(1, 4096 / Math.max(Math.abs(x1 - x0) * ux, Math.abs(y1 - y0) * uy, 1));
    // Only where the layer is stretched: a shrunk layer keeps the picture size (WE reads its texture with
    // mipmaps there, which a picture of the screen size without them would not match).
    sw = Math.max(bw, Math.round(Math.abs(x1 - x0) * ux * k2)); sh = Math.max(bh, Math.round(Math.abs(y1 - y0) * uy * k2));
  }
  prev = stepDone(L, 0, prev);
  let done = 0;
  for (const fx of effects) {
    // A "unique" buffer belongs to its effect alone (motion blur's running average); the others are
    // shared by name across the layer's effects. A unique one is kept under the name the scene uses for
    // it from outside, "<buffer>_<layer id>_<effect id>" ("fullscreen" for the layer id on a full-screen
    // layer, as the Workshop scene "rain" names it), and this effect's passes reach it by its own name.
    if (!fx.alias) fx.alias = new Map(fx.fbos.filter(f => f.unique).map(f => [f.name, f.name + '_' + (L.fullscreen ? 'fullscreen' : n.id) + '_' + fx.id]));
    L.alias = fx.alias;
    const key = name => fx.alias.get(name) || name;
    for (const f of fx.fbos) {
      if (L.fbos.has(key(f.name))) continue;
      let fw = bw / (f.scale || 1), fh = bh / (f.scale || 1);
      if (f.fit) { const s = f.fit / Math.max(bw, bh); fw = bw * s; fh = bh * s; }
      L.fbos.set(key(f.name), makeTarget(fw, fh, f.format));
    }
    const input = prev;
    for (const p of fx.passes) {
      if (p.command === 'copy' || p.command === 'swap') {
        const s = L.fbos.get(key(p.source)), t = L.fbos.get(key(p.target));
        if (!s || !t) continue;
        if (taking) {
          // A swap carries buffers over to the next frame; a copy is noted when these notes made its source.
          if (p.command === 'swap' || !taking.wrote.has(s)) stopTaking();
          else {
            taking.list.push(-taking.wrote.get(s), t.w, t.h);
            taking.ops.push(() => {
              gl.bindFramebuffer(gl.READ_FRAMEBUFFER, s.fb); gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, t.fb);
              gl.blitFramebuffer(0, 0, s.w, s.h, 0, 0, t.w, t.h, gl.COLOR_BUFFER_BIT, gl.LINEAR);
            });
            taking.wrote.set(t, taking.ops.length);
            continue;
          }
        }
        if (p.command === 'swap') { L.fbos.set(key(p.source), t); L.fbos.set(key(p.target), s); continue; }
        gl.bindFramebuffer(gl.READ_FRAMEBUFFER, s.fb); gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, t.fb);
        gl.blitFramebuffer(0, 0, s.w, s.h, 0, 0, t.w, t.h, gl.COLOR_BUFFER_BIT, gl.LINEAR);
        continue;
      }
      const target = p.target ? L.fbos.get(key(p.target)) : p === lastPass ? takeTemp(sw, sh) : takeTemp(bw, bh);
      if (!target) continue;
      if (!p.target) setFilter(target, point);
      // A shader that uses the matrix gets a quad in pixels (skew and perspective move its corners by
      // the picture size); one that writes a_Position straight out needs the quad in -1..1.
      const px = p.mat.prog && p.mat.prog.uniforms.some(u => u.name === 'g_ModelViewProjectionMatrix');
      if (px) setQuad(-bw / 2, bh / 2, bw / 2, -bh / 2, 0, 0, 1, 1); else setQuad(-1, 1, 1, -1, 0, 0, 1, 1);
      draw(p.mat, target, { mvp: px ? fxMvp : IDENTITY, model, vp: proj, fxTex, fxTexInv, tex: texturesFor(p.mat, L, prev, p.bind, input), blend: 'normal' });
      if (!p.target) { if (prev !== input) giveTemp(prev); prev = target; }
    }
    if (prev !== input) giveTemp(input);
    prev = stepDone(L, ++done, prev);
  }
  L.alias = null;
  if (noted) endNotes(L, noted, effects);
  const again = noted && noted.reused === effects.length;      // nothing in it changed
  if (L.keep && !(again && L.composite && L.composite.w === bw && L.composite.h === bh)) {
    if (!L.composite || L.composite.w !== bw || L.composite.h !== bh) { freeTarget(L.composite); L.composite = makeTarget(bw, bh); }
    gl.bindFramebuffer(gl.READ_FRAMEBUFFER, prev.fb); gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, L.composite.fb);
    gl.blitFramebuffer(0, 0, bw, bh, 0, 0, bw, bh, gl.COLOR_BUFFER_BIT, gl.NEAREST);
    L.composite.still = ++stillCount;        // a new picture for whoever reads it
    composites.set(n.id, L.composite);
  }
  if (visible) {
    if (L.passthrough && L.blendOut) {
      if (L.fullscreen) setQuad(-1, 1, 1, -1, 0, 0, 1, 1); else setQuad(x0, y0, x1, y1, 0, 0, 1, 1);
      const tex = texturesFor(L.blendOut, L, prev); tex[0] = prev;
      draw(L.blendOut, screen.rt, { mvp: L.fullscreen ? IDENTITY : mvp, model, vp: proj, tex, color4: [1, 1, 1, 1] });
    } else if (L.fullscreen) {
      setQuad(-1, 1, 1, -1, 0, 0, 1, 1);
      draw(copyMat, screen.rt, { mvp: IDENTITY, tex: [prev], blend: L.base.blending });
    } else if (L.passthrough) {
      setQuad(x0, y0, x1, y1, 0, 0, 1, 1);
      draw(copyMat, screen.rt, { mvp, tex: [prev], blend: L.base.blending });
    } else if (L.textLayer || L.solid) {                  // their material only paints a colour: the result is copied
      setQuad(x0, y0, x1, y1, 0, 0, 1, 1);
      draw(copyMat, screen.rt, { mvp, tex: [prev], blend: 'translucent' });
    } else {
      setQuad(x0, y0, x1, y1, 0, 0, 1, 1);
      const ctx = { mvp, model, vp: proj, tex: texturesFor(L.base, L, prev), color4: [over, over, over, 1], over: { ...layerValues(n), g_UserAlpha: null } };
      // A puppet's effects work on its texture; the posed mesh then shows their result (checked in WE
      // with a tint and a skew effect: parts bent outside the layer's rectangle stay, and overlapping
      // parts blend as without effects; FINDINGS.md "Puppets").
      if (L.puppet) drawPuppet(L, screen.rt, puppetPlace(L, ctx));
      else draw(L.base, screen.rt, ctx);
    }
    screen.copied = false;
  }
  giveTemp(prev);
}

const start = performance.now();
// ---- bloom: the scene's bright parts, blurred and added back ----------------------------------
// Wallpaper Engine's own materials in assets/materials/util, in this order (see FINDINGS.md): the
// frame at a quarter of its size keeping only what is brighter than the threshold, then an eighth
// blurred across, then blurred down, then added onto the frame. Every pass is given one full-frame
// pixel as its step, which the blur shaders widen to eighth-size steps.
// "hdr" scenes get the HDR chain instead (below), with Ultra or without.
const bloom = { passes: null };
// A scene without a "bloom" key gets bloom: Wallpaper Engine draws Techno (no key) with it, and the
// same scene with "bloom": false without it (FINDINGS.md "Bloom is on unless the scene says no").
function bloomOn() { return bool(scene.general.bloom, true); }
async function loadBloom(g) {
  const constants = {};                     // the scene's values are given each frame (drawBloom)
  const names = ['downsample_quarter_bloom', 'downsample_eighth_blur_v', 'blur_h_bloom', 'combine'];
  const mats = await Promise.all(names.map(async n => {
    const m = await getJson('materials/util/' + n + '.json'), p = m && m.passes && m.passes[0];
    return p ? material(p.shader, { combos: p.combos || {}, constants, blending: 'normal' }) : null;
  }));
  if (mats.some(m => !m)) { missing('bloom shaders not found'); return; }
  bloom.passes = mats;
}
// ---- Ultra: HDR bloom ----------------------------------------------------------------------------
// Wallpaper Engine's highest post-processing setting, off by default there and here (?ultra=1, or
// livewallUltra(true)). It changes only scenes marked "hdr" (FINDINGS.md "Wallpaper Engine HDR bloom
// and audio input"): their frame is drawn in floating point so it can be brighter than white, layer
// brightness also brightens newer image materials (drawLayer), and the HDR bloom chain replaces the
// standard one. It costs much more graphics work. Without Ultra an "hdr" scene still gets the HDR
// bloom chain, on its normal frame (drawBloom).
const HDR_LEVELS = 8;                       // the most half-size steps
const HDR_DEFAULTS = { bloomhdrstrength: 2, bloomhdrthreshold: 1, bloomhdrfeather: 0.1, bloomhdrscatter: 1.619, bloomhdriterations: 8 };
let ultra = q.get('ultra') === '1';
const hdr = { passes: null };
function hdrOn() { return ultra && !!floatTargets && !!scene && bool(scene.general.hdr, false); }
window.livewallUltra = on => { ultra = !!on; if (ultra && !floatTargets) noteOnce('Ultra: this graphics card cannot draw in floating point'); };
async function loadHdrBloom() {
  const names = ['hdr_downsample_bloom', 'hdr_downsample', 'hdr_upsample', 'hdr_upsample_cubic', 'combine_hdr_upsample_linear'];
  const mats = await Promise.all(names.map(async n => {
    const m = await getJson('materials/util/' + n + '.json'), p = m && m.passes && m.passes[0];
    return p ? material(p.shader, { combos: p.combos || {}, constants: {}, blending: p.blending || 'normal' }) : null;
  }));
  if (mats.some(m => !m)) { missing('HDR bloom shaders not found'); return; }
  hdr.passes = mats;
}
function hdrValue(key) { const v = num(scene.general[key], NaN); return Number.isFinite(v) ? v : HDR_DEFAULTS[key]; }
function drawHdrBloom() {
  const [bright, down, up, upCubic, combine] = hdr.passes, W = screen.w, H = screen.h, g = scene.general;
  let levels = 0;
  for (let m = Math.min(W, H) >> 1; m > 0 && levels < HDR_LEVELS; m >>= 1) levels++;
  const count = Math.max(1, Math.min(levels, Math.trunc(hdrValue('bloomhdriterations'))));
  const t = hdrValue('bloomhdrthreshold'), k = hdrValue('bloomhdrfeather'), scatter = hdrValue('bloomhdrscatter');
  const strength = hdrValue('bloomhdrstrength') / (Math.pow(scatter, Math.max(count, 2) - 2) + 1);
  const at = s => [s / W, s / H, -s / W, -s / H];          // the four sample offsets
  const L = [];
  for (let i = 0; i < count; i++) L.push(takeTemp(Math.max(1, W >> (i + 1)), Math.max(1, H >> (i + 1)), 'rgba16161616f'));
  setQuad(-1, 1, 1, -1, 0, 0, 1, 1);
  draw(bright, L[0], { mvp: IDENTITY, tex: [screen.rt], over: {
    g_RenderVar0: at(1), g_BloomStrength: [strength], g_BloomTint: vec(g.bloomtint, [1, 1, 1]),
    g_BloomBlendParams: [t, t - t * k, 2 * t * k, 0.25 / (t * k + 1e-5)] } });
  for (let i = 1; i < count; i++) draw(down, L[i], { mvp: IDENTITY, tex: [L[i - 1]], over: { g_RenderVar0: at(1 << i) } });
  for (let i = count - 1; i >= 1; i--)                      // the two smallest steps use the smoother filter
    draw(i < count - 2 ? up : upCubic, L[i - 1], { mvp: IDENTITY, tex: [L[i]], over: { g_RenderVar0: at(1 << i), g_BloomScatter: [scatter] } });
  const full = takeTemp(W, H);
  draw(combine, full, { mvp: IDENTITY, tex: [screen.rt, L[0]] });
  for (const l of L) giveTemp(l);
  giveTemp(full);
  return full;
}

function drawBloom() {
  if (screen.hdr) {                         // a floating-point frame is always finished into a normal one
    if (hdr.passes && bloomOn()) return drawHdrBloom();
    const full = takeTemp(screen.w, screen.h);
    setQuad(-1, 1, 1, -1, 0, 0, 1, 1);
    draw(copyMat, full, { mvp: IDENTITY, tex: [screen.rt], blend: 'normal' });
    giveTemp(full);
    return full;
  }
  // An "hdr" scene gets the HDR chain without Ultra too, on the normal frame, where only what reaches
  // its threshold (1 by default) glows (FINDINGS.md 2026-12-14: 3013702907 13.75 -> 1.57).
  if (hdr.passes && bloomOn() && bool(scene.general.hdr, false)) return drawHdrBloom();
  if (!bloom.passes || !bloomOn()) return screen.rt;
  const [quarter, eighthBlur, blur, combine] = bloom.passes, W = screen.w, H = screen.h, g = scene.general;
  const step = { g_TexelSize: [1 / W, 1 / H] };
  for (const [key, u] of quarter.keys) if (g[key] != null) step[u] = vec(g[key], null);   // settings and scripts change these
  const q = takeTemp(W / 4, H / 4), e = takeTemp(W / 8, H / 8), b = takeTemp(W / 8, H / 8), full = takeTemp(W, H);
  setQuad(-1, 1, 1, -1, 0, 0, 1, 1);
  draw(quarter, q, { mvp: IDENTITY, tex: [screen.rt], over: step });
  draw(eighthBlur, e, { mvp: IDENTITY, tex: [q], over: step });
  draw(blur, b, { mvp: IDENTITY, tex: [e], over: step });
  draw(combine, full, { mvp: IDENTITY, tex: [screen.rt, b], over: step });
  giveTemp(q); giveTemp(e); giveTemp(b); giveTemp(full);   // back to the pool: nothing else draws before it is shown
  return full;
}

// The drawing order: the file's, except for a composition layer (passthrough) with effects and children.
// Its children are drawn first into a clear picture, which is what its effects work on; the screen behind
// is put back before its result goes on top. In Wallpaper Engine effects on a composition layer move a
// group of child pictures (Workshop authors use an "Adjustable Composition Layer" for that), and Lofi's
// sign shows only its own pictures, small and corner-pinned by the composition's perspective effect.
// A { group } entry marks where a group's children start.
const drawList = { src: null, len: 0, list: null };
function drawOrder() {
  if (drawList.src === nodes && drawList.len === nodes.length) return drawList.list;
  const list = nodes.slice(), under = (n, top) => { for (let q = n.parent; q; q = q.parent) if (q === top) return true; return false; };
  for (const top of nodes) {
    if (!top.L || !top.L.passthrough || top.L.fullscreen || !top.L.effects || !top.L.effects.length) continue;
    const at = list.indexOf(top);
    let last = at;
    for (let i = at + 1; i < list.length; i++) if (under(list[i], top)) last = i;
    if (last === at) continue;
    list.splice(at, 1); list.splice(last, 0, top);
    list.splice(at, 0, { group: top });
  }
  drawList.src = nodes; drawList.len = nodes.length; drawList.list = list;
  return list;
}
// The screens put aside while a group's children are drawn (a stack, for groups inside groups).
const groupSaves = [], groupPool = [];
function groupStart(top) {
  // Hidden, or every effect off: the children are drawn on the screen as usual.
  if (!world(top).visible || !top.L.effects.some(f => f.visible !== false)) { groupSaves.push({ top, t: null }); return; }
  let t = groupPool.pop();
  if (!t || t.w !== screen.w || t.h !== screen.h) { freeTarget(t); t = makeTarget(screen.w, screen.h, screen.hdr ? 'rgba16161616f' : 'rgba8888'); }
  blitTarget(screen.rt, t);
  gl.bindFramebuffer(gl.FRAMEBUFFER, screen.rt.fb);
  gl.clearColor(0, 0, 0, 0); gl.clear(gl.COLOR_BUFFER_BIT);
  groupSaves.push({ top, t }); screen.copied = false;
}
// After the group's layer has taken its children in: the screen behind comes back.
function groupEnd(L) {
  const g = groupSaves[groupSaves.length - 1];
  if (!g || g.top.L !== L) return;
  groupSaves.pop();
  if (g.t) { blitTarget(g.t, screen.rt); groupPool.push(g.t); screen.copied = false; }
}
function blitTarget(a, b) {
  gl.bindFramebuffer(gl.READ_FRAMEBUFFER, a.fb); gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, b.fb);
  gl.blitFramebuffer(0, 0, screen.w, screen.h, 0, 0, screen.w, screen.h, gl.COLOR_BUFFER_BIT, gl.NEAREST);
}

function render() {
  resize();
  const proj = sceneProjection();
  const cam = screen.depth ? cameraMatrices(proj) : null;      // only scenes with models need it
  screen.cam = cam;                                             // the cursor's hit test reads it (scripts.js)
  const order = modelOrder(drawOrder(), cam);       // particles keep their place in the file, also in 3D scenes
  if (cam && cam.depth) drawShadows(order, cam);
  if (screen.refl && cam && cam.mirror) drawReflection(order, cam);
  const cc = vec(scene.general.clearcolor, [0, 0, 0]);
  gl.bindFramebuffer(gl.FRAMEBUFFER, screen.rt.fb);
  gl.clearColor(cc[0], cc[1], cc[2], 1);
  gl.clearDepth(1);
  gl.clear(gl.COLOR_BUFFER_BIT | (screen.depth ? gl.DEPTH_BUFFER_BIT : 0));
  screen.copied = false;
  for (const e of order) {
    if (e.group) { groupStart(e.group); continue; }
    if (e.node) { if (world(e.node).visible) { drawModel(e.node.L, cam, e.part); screen.copied = false; } continue; }
    const n = e;
    if (!n.L || n.dead || n.L.model) { if (groupSaves.length && groupSaves[groupSaves.length - 1].top === n) groupEnd(n.L); continue; }
    if (n.L.particle && cam && cam.depth) drawLayer(n.L, cam.vp, cam);   // 3D particles: through the 3D camera
    else if (cam && cam.depth && !scene.general.orthogonalprojection) {
      // A 3D scene's pictures stand in the 3D world: drawn through its camera, with their material's
      // depth test and write (FINDINGS.md "Pictures in 3D scenes").
      const b = n.L.base;
      if (b && b.depthTest) gl.enable(gl.DEPTH_TEST); else gl.disable(gl.DEPTH_TEST);
      gl.depthMask(!!(b && b.depthWrite));
      drawLayer(n.L, cam.vp, cam);
      gl.disable(gl.DEPTH_TEST); gl.depthMask(true);
    } else drawLayer(n.L, proj);
    if (groupSaves.length && groupSaves[groupSaves.length - 1].top === n) groupEnd(n.L);   // hidden or drawn nothing
  }
  while (groupSaves.length) groupEnd(groupSaves[groupSaves.length - 1].top.L);
  if (screen.mipUsed) { fillMipCopy(); screen.mipUsed = false; }
  const out = drawBloom();
  gl.bindFramebuffer(gl.READ_FRAMEBUFFER, out.fb);
  gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, null);
  gl.blitFramebuffer(0, 0, screen.w, screen.h, 0, screen.h, screen.w, 0, gl.COLOR_BUFFER_BIT, gl.NEAREST);
  report.frames++;
}
// One frame: the clock moves to t, dt seconds after the last frame.
// Each part is guarded: a part that fails is reported and the frame is still drawn.
function step(t, dt) {
  time = t; frameDt = dt;
  guarded('parallax', updateParallax, dt);
  frameNo++;
  guarded('audio', updateAudio, dt);
  guarded('animations', updateAnimations, dt);
  guarded('videos', updateVideos);
  guarded('scripts', runScripts, dt);
  guarded('sounds', updateSounds);
  frameNo++;                                 // scripts may have moved layers
  guarded('drawing', render);
  freeUnused();
  guarded('camera', advanceCamera, dt);
}
function frame() {
  const t = (performance.now() - start) / 1000;
  step(t, Math.min(0.25, Math.max(0, t - time)));
  if (!paused) requestAnimationFrame(frame);
}
let paused = q.has('still');                 // ?still=<seconds>: draw one frame at that time, for comparing
// Plays a still page on from where it is to t seconds in steps of 1/fps, so whatever builds up from frame
// to frame (scripts, particles, motion blur, fluids) is as it would be live. For comparing.
window.runTo = (t, fps = 30) => { const dt = 1 / fps; while (time + dt <= t + 1e-6) step(time + dt, dt); };
window.sceneAt = t => { time = t; frameDt = 0; updateParallax(null); cameraPathAt(t); for (const a of animated) resetAnimation(a.an); updateAnimations(t); updateVideos(); frameNo++; runScripts(0); frameNo++; render(); };

function init() {
  blankTex = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, blankTex);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, 1, 1, 0, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array([0, 0, 0, 0]));
}
init();
pageClock.sceneTime = q.has('at');           // from loading on, so the times scripts keep are scene times too
// Before a frame at scene time t is drawn at once (at=): each video waits at its frame for t, since
// videos only play in real time (a video that can't be read is left as it is, after 5 s at most).
function seekVideos(t) {
  return Promise.all(videos.map(v => new Promise(done => {
    const el = v.el, give = setTimeout(done, 5000);
    const seek = () => {
      el.pause();
      el.addEventListener('seeked', () => { clearTimeout(give); done(); }, { once: true });
      el.currentTime = el.duration > 0 ? t % el.duration : 0;
    };
    if (el.readyState >= 1) seek(); else el.addEventListener('loadedmetadata', seek, { once: true });
  })));
}
load().then(async () => {
  try {
    if (q.has('at')) {                       // ?at=<seconds>: play up to then and stop (livewall -snapshot)
      paused = true;
      await seekVideos(+q.get('at') || 0);
      window.runTo(+q.get('at') || 0);
    } else if (paused) window.sceneAt(+q.get('still') || 0);
  } catch (e) { report.error = String(e && e.stack || e); }
  report.ready = true;
  forgetFiles();
  if (!paused) requestAnimationFrame(frame);
}, e => { report.error = String(e && e.stack || e); report.ready = true; });
