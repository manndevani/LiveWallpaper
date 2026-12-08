// livewall's player for Wallpaper Engine scenes (docs/SCENES.md). Step 1: picture layers in place.
// Written from the scene files themselves; nothing here comes from Wallpaper Engine's code.
//
// Page address: player.html?scene=<folder url>/&assets=<Wallpaper Engine assets url>/
// The scene folder holds project.json and either scene.pkg or the loose files.
// window.sceneReport says what was drawn and what the player skipped.
'use strict';

const report = { ready: false, error: '', layers: 0, drawn: 0, missing: {}, fromAssets: [], skipped: [], ms: 0 };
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
  t.video = v >= 4 ? r.i32() : 0;
  t.images = [];
  for (let k = 0; k < count; k++) {
    const mips = [], mc = r.i32();
    for (let j = 0; j < mc; j++) {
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
  return t;
}

// ---- files: the package first, then loose files, then Wallpaper Engine's assets folder ------

const q = new URLSearchParams(location.search);
const sceneUrl = q.get('scene') || './', assetsUrl = q.get('assets') || '';
let pkg = null;

async function fetchBytes(url) {
  try { const r = await fetch(url); return r.ok ? new Uint8Array(await r.arrayBuffer()) : null; } catch { return null; }
}
async function getFile(path) {
  path = path.replace(/\\/g, '/');
  if (pkg && pkg.has(path)) return pkg.get(path);
  let b = await fetchBytes(sceneUrl + encodeURI(path));
  if (!b && assetsUrl) { b = await fetchBytes(assetsUrl + encodeURI(path)); if (b) report.fromAssets.push(path); }
  return b;
}
async function getJson(path) {
  const b = await getFile(path);
  if (!b) { missing('file not found: ' + path); return null; }
  return JSON.parse(new TextDecoder().decode(b).replace(/^﻿/, ''));
}

// ---- values: plain, bound to a user setting, or driven by a script ---------------------------

let props = {};
function val(x) {
  if (x && typeof x === 'object' && 'value' in x) {
    if (x.script) missing('script on a value');
    if (typeof x.user === 'string' && props[x.user] && 'value' in props[x.user]) return props[x.user].value;
    if (x.user && typeof x.user === 'object') {          // shown when a setting equals a value
      const p = props[x.user.name];
      return p ? String(p.value) === String(x.user.condition) : x.value;
    }
    return x.value;
  }
  return x;
}
function vec(x, def) {
  x = val(x);
  if (x == null) return def;
  if (typeof x === 'number') return [x, x, x];
  const a = String(x).trim().split(/\s+/).map(Number);
  while (def && a.length < def.length) a.push(def[a.length]);
  return a;
}
function bool(x, def) { x = val(x); return x == null ? def : !!x; }
function num(x, def) { x = val(x); return x == null ? def : +x; }

// ---- WebGL 2 -----------------------------------------------------------------

const canvas = document.getElementById('scene');
const gl = canvas.getContext('webgl2', { alpha: false, antialias: false, premultipliedAlpha: false, preserveDrawingBuffer: true });
const s3tc = gl.getExtension('WEBGL_compressed_texture_s3tc');

const VS = `#version 300 es
in vec2 a;
uniform mat3 u_m;
uniform vec2 u_uv;
out vec2 v_uv;
void main() {
  v_uv = vec2(a.x + 0.5, 0.5 - a.y) * u_uv;
  gl_Position = vec4((u_m * vec3(a, 1.0)).xy, 0.0, 1.0);
}`;
const FS = `#version 300 es
precision highp float;
in vec2 v_uv;
uniform sampler2D u_tex;
uniform vec4 u_color;
uniform int u_fmt;
out vec4 o;
void main() {
  vec4 c = texture(u_tex, v_uv);
  if (u_fmt == 9) c = vec4(c.rrr, 1.0);
  else if (u_fmt == 8) c = vec4(c.rrr, c.g);
  o = c * u_color;
}`;

function compile(type, src) {
  const s = gl.createShader(type); gl.shaderSource(s, src); gl.compileShader(s);
  if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(s));
  return s;
}
const prog = gl.createProgram();
gl.attachShader(prog, compile(gl.VERTEX_SHADER, VS));
gl.attachShader(prog, compile(gl.FRAGMENT_SHADER, FS));
gl.linkProgram(prog);
const U = {}; for (const n of ['u_m', 'u_uv', 'u_tex', 'u_color', 'u_fmt']) U[n] = gl.getUniformLocation(prog, n);
gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-.5, -.5, .5, -.5, -.5, .5, .5, .5]), gl.STATIC_DRAW);
gl.enableVertexAttribArray(0);
gl.vertexAttribPointer(0, 2, gl.FLOAT, false, 0, 0);

const textures = new Map();
async function texture(name, clamp) {
  const key = name + (clamp ? '|c' : '');
  if (!textures.has(key)) textures.set(key, loadTexture(name, clamp));
  return textures.get(key);
}
async function loadTexture(name, clamp) {
  if (name.startsWith('_rt_')) { missing('render target ' + name); return null; }
  const b = await getFile('materials/' + name + '.tex');
  if (!b) { missing('texture not found: ' + name); return null; }
  const t = readTex(b.buffer.slice(b.byteOffset, b.byteOffset + b.byteLength));
  if (t.video) { missing('video texture'); return null; }
  if (t.images.length > 1) missing('animated texture (first frame shown)');
  const mips = t.images[0], tex = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, tex);
  gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
  let w = mips[0].w, h = mips[0].h, fmt = t.format;
  if (t.file !== -1) {                                   // a whole PNG/JPEG
    const bmp = await createImageBitmap(new Blob([mips[0].data]), { premultiplyAlpha: 'none', colorSpaceConversion: 'none' });
    w = bmp.width; h = bmp.height; fmt = 0;
    gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, gl.RGBA, gl.UNSIGNED_BYTE, bmp);
    gl.generateMipmap(gl.TEXTURE_2D);
    bmp.close();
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
  const wrap = clamp ? gl.CLAMP_TO_EDGE : gl.REPEAT;
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, wrap);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, wrap);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, mips.length > 1 || t.file !== -1 ? gl.LINEAR_MIPMAP_LINEAR : gl.LINEAR);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
  // The picture may sit in the top-left of a bigger texture.
  return { tex, fmt, u: t.imgW / w, v: t.imgH / h, w: t.imgW, h: t.imgH };
}

// ---- 2D transforms as 3x3 matrices (column-major, like GLSL) --------------------------

const mul = (a, b) => {
  const o = new Array(9);
  for (let c = 0; c < 3; c++) for (let r = 0; r < 3; r++)
    o[c * 3 + r] = a[r] * b[c * 3] + a[3 + r] * b[c * 3 + 1] + a[6 + r] * b[c * 3 + 2];
  return o;
};
const trs = (x, y, rot, sx, sy) => {
  const c = Math.cos(rot), s = Math.sin(rot);
  return [c * sx, s * sx, 0, -s * sy, c * sy, 0, x, y, 1];
};

// ---- the scene ---------------------------------------------------------------

let scene = null, draws = [];
// Shaders that only draw the picture as it is; anything else is drawn plainly for now (step 2).
const PLAIN = new Set(['genericimage', 'genericimage2', 'genericimage3', 'genericimage4', 'flat', 'passthrough']);

async function load() {
  const t0 = performance.now();
  const project = await getJson('project.json');
  props = (project && project.general && project.general.properties) || {};
  const pb = await fetchBytes(sceneUrl + 'scene.pkg');
  if (pb) pkg = readPkg(pb.buffer);
  scene = await getJson((project && project.file) || 'scene.json');
  if (!scene) throw new Error('no scene.json');
  const g = scene.general || {};
  if (!g.orthogonalprojection) missing('3D camera (perspective)');
  for (const k of ['bloom', 'cameraparallax', 'camerashake', 'hdr']) if (bool(g[k], false)) missing('scene: ' + k);

  const byId = new Map();
  for (const o of scene.objects) byId.set(o.id, o);
  const world = new Map();
  function place(o) {                       // the layer's transform and visibility, parents first
    if (world.has(o.id)) return world.get(o.id);
    const p = o.parent != null && byId.get(o.parent);
    const parent = p ? place(p) : { m: [1, 0, 0, 0, 1, 0, 0, 0, 1], visible: true };
    const origin = vec(o.origin, [0, 0, 0]), scale = vec(o.scale, [1, 1, 1]), angles = vec(o.angles, [0, 0, 0]);
    if (Math.abs(angles[0]) > 1e-4 || Math.abs(angles[1]) > 1e-4) missing('3D rotation of a layer');
    const r = { m: mul(parent.m, trs(origin[0], origin[1], angles[2], scale[0], scale[1])), visible: parent.visible && bool(o.visible, true) };
    world.set(o.id, r);
    return r;
  }

  for (const o of scene.objects) {
    report.layers++;
    const w = place(o);
    if (o.particle) { missing('particles'); continue; }
    if (o.text) { missing('text'); continue; }
    if (o.sound) { missing('sound'); continue; }
    if (o.light) { missing('light'); continue; }
    if (o.model) { missing('3D model'); continue; }
    if (!o.image) continue;                 // a group: only moves its children
    for (const e of o.effects || []) if (bool(e.visible, true)) missing('effect: ' + String(e.file).split('/').slice(1, -1).join('/'));
    if (num(o.colorBlendMode, 0)) missing('layer blend mode ' + num(o.colorBlendMode, 0));
    if (!w.visible) { report.skipped.push(o.name + ': hidden'); continue; }
    const model = await getJson(o.image);
    if (!model) continue;
    if (model.puppet) missing('puppet animation');
    if (model.passthrough || model.fullscreen) { missing('whole-screen layer (' + o.image + ')'); continue; }
    const mat = await getJson(model.material);
    const pass = mat && mat.passes && mat.passes[0];
    if (!pass) continue;
    if (mat.passes.length > 1) missing('material with several passes');
    if (!PLAIN.has(pass.shader)) { missing('shader: ' + pass.shader); report.skipped.push(o.name + ': own shader'); continue; }
    let tname = (o.instance && o.instance.textures && o.instance.textures[0]) || (pass.textures && pass.textures[0]);
    if (!tname) tname = 'util/white';
    const tex = await texture(tname, bool(o.clampuvs, false));
    if (!tex) continue;
    let size = vec(o.size, null);
    if (!size) size = model.width ? [model.width, model.height] : [tex.w, tex.h];
    const align = val(o.alignment) || 'center';
    let ax = 0, ay = 0;                     // where the origin sits on the layer
    if (/left/.test(align)) ax = 0.5; else if (/right/.test(align)) ax = -0.5;
    if (/top/.test(align)) ay = -0.5; else if (/bottom/.test(align)) ay = 0.5;
    const color = vec(o.color, [1, 1, 1]);
    draws.push({
      m: mul(w.m, [size[0], 0, 0, 0, size[1], 0, ax * size[0], ay * size[1], 1]),
      tex, color: [color[0], color[1], color[2], num(o.alpha, 1)],
      blend: pass.blending || 'translucent',
    });
    report.drawn++;
  }
  report.ms = Math.round(performance.now() - t0);
}

function draw() {
  const dpr = window.devicePixelRatio || 1;
  const cw = Math.round(innerWidth * dpr), ch = Math.round(innerHeight * dpr);
  if (canvas.width !== cw || canvas.height !== ch) { canvas.width = cw; canvas.height = ch; }
  gl.viewport(0, 0, cw, ch);
  const g = (scene && scene.general) || {};
  const cc = vec(g.clearcolor, [0, 0, 0]);
  gl.clearColor(cc[0], cc[1], cc[2], 1);
  gl.clear(gl.COLOR_BUFFER_BIT);
  if (!scene) return;
  const op = val(g.orthogonalprojection) || { width: cw, height: ch };
  // Scene units (0..width, 0..height, y up) to the screen, filling it and cutting the overflow.
  const s = Math.max(cw / op.width, ch / op.height);
  const sx = 2 * s / cw, sy = 2 * s / ch;
  const proj = [sx, 0, 0, 0, sy, 0, -op.width * s / cw, -op.height * s / ch, 1];
  gl.useProgram(prog);
  gl.uniform1i(U.u_tex, 0);
  for (const d of draws) {
    if (d.blend === 'additive') { gl.enable(gl.BLEND); gl.blendFunc(gl.SRC_ALPHA, gl.ONE); }
    else if (d.blend === 'normal' || d.blend === 'disabled') gl.disable(gl.BLEND);
    else { gl.enable(gl.BLEND); gl.blendFuncSeparate(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA, gl.ONE, gl.ONE_MINUS_SRC_ALPHA); }
    gl.uniformMatrix3fv(U.u_m, false, mul(proj, d.m));
    gl.uniform2f(U.u_uv, d.tex.u, d.tex.v);
    gl.uniform4fv(U.u_color, d.color);
    gl.uniform1i(U.u_fmt, d.tex.fmt);
    gl.activeTexture(gl.TEXTURE0);
    gl.bindTexture(gl.TEXTURE_2D, d.tex.tex);
    gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
  }
}

load().then(() => { draw(); report.ready = true; },
            e => { report.error = String(e && e.stack || e); report.ready = true; draw(); });
addEventListener('resize', draw);
