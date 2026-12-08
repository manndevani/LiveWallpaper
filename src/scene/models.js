'use strict';
// 3D models, the 3D camera and lights for the scene player. Loaded after particles.js and before
// player.js, whose state it uses at run time (gl, material, draw, getFile, getJson, val, vec, num,
// missing, report, ATTRIBS).
//
// A model file (.mdl) as the test scenes have it (FINDINGS.md "Wallpaper Engine 3D models"):
//   "MDLV00xx" and a zero byte, then three 32-bit numbers: the vertex parts (flags), the number of
//   skins (material sets, usually 1) and the mesh count.
//   Each mesh: one material path per skin (each ending in a zero byte), a 32-bit 0, the vertex data's
//   size in bytes, the vertices, the index data's size in bytes and 16-bit triangle indices.
//   Version 0023 adds, before the vertex data's size, the mesh's bounding box (6 floats) and its vertex
//   parts again, and six bytes after the indices. 0004, 0013 and 0014 don't; versions between were
//   not seen, so the repeated parts are checked.
//   A vertex holds, in this order, whichever parts its flags name:
//     1 position (3 floats)   2 normal (3)   4 tangent (4)   8 texture position (2)
//     0x20 two texture positions (4), in place of 8: the second is the light map's.

const MDL_PARTS = [[1, 'a_Position', 3], [2, 'a_Normal', 3], [4, 'a_Tangent4', 4]];

function readMdl(buf) {
  const u8 = new Uint8Array(buf.buffer || buf, buf.byteOffset || 0, buf.byteLength);
  const dv = new DataView(u8.buffer, u8.byteOffset, u8.byteLength);
  const magic = String.fromCharCode(...u8.subarray(0, 8));
  if (!/^MDLV\d{4}$/.test(magic)) throw new Error('not a model file');
  let p = 9;
  const version = +magic.slice(4), flags = dv.getUint32(p, true), skins = dv.getUint32(p + 4, true), count = dv.getUint32(p + 8, true);
  p += 12;
  const stride = MDL_PARTS.reduce((s, [bit, , n]) => s + (flags & bit ? n * 4 : 0), 0) + (flags & 0x20 ? 16 : flags & 8 ? 8 : 0);
  const meshes = [];
  for (let i = 0; i < count && p < u8.length; i++) {
    const materials = [];
    for (let k = 0; k < skins; k++) {
      const end = u8.indexOf(0, p);
      materials.push(new TextDecoder().decode(u8.subarray(p, end)));
      p = end + 1;
    }
    p += 4;                                             // a 32-bit 0
    const boxed = version > 14 && dv.getUint32(p + 24, true) === flags;
    if (boxed) p += 28;                                 // bounding box, vertex parts
    const vbytes = dv.getUint32(p, true); p += 4;
    const verts = u8.slice(p, p + vbytes); p += vbytes;
    const ibytes = dv.getUint32(p, true); p += 4;
    const idx = new Uint16Array(u8.slice(p, p + ibytes).buffer); p += ibytes;
    if (boxed) p += 6;                                  // six more bytes (0 in every file seen)
    meshes.push({ materials, verts, idx });
  }
  if (flags & ~0x2F) missing('model vertex parts ' + flags.toString(16));
  return { version, flags, stride, meshes };
}

// One vertex array per mesh, with each part on the attribute its shaders read it from.
function meshArrays(flags, stride, mesh) {
  const vao = gl.createVertexArray(), vbo = gl.createBuffer(), ibo = gl.createBuffer();
  gl.bindVertexArray(vao);
  gl.bindBuffer(gl.ARRAY_BUFFER, vbo);
  gl.bufferData(gl.ARRAY_BUFFER, mesh.verts, gl.STATIC_DRAW);
  gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, ibo);
  gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, mesh.idx, gl.STATIC_DRAW);
  const put = (name, n, off) => {
    const loc = ATTRIBS.indexOf(name);
    gl.enableVertexAttribArray(loc);
    gl.vertexAttribPointer(loc, n, gl.FLOAT, false, stride, off);
  };
  let off = 0;
  for (const [bit, name, n] of MDL_PARTS) if (flags & bit) { put(name, n, off); off += n * 4; }
  if (flags & (8 | 0x20)) {
    put('a_TexCoord', 2, off);                          // shaders read the first texture position here,
    put('a_TexCoordVec4', flags & 0x20 ? 4 : 2, off);   // and both (light-mapped ones) here
  }
  gl.bindVertexArray(null);
  return { vao, count: mesh.idx.length, buffers: [vbo, ibo] };
}

async function loadModel(n) {
  const b = await getFile(val(n.o.model));
  if (!b) { report.skipped.push(n.name + ': model ' + n.o.model); return null; }
  let mdl;
  try { mdl = readMdl(b); } catch (e) { report.skipped.push(n.name + ': ' + e.message); return null; }
  if (bool(n.o.reflected, false)) missing('model reflection');
  const skin = num(n.o.skin, 0), meshes = [];
  for (const m of mdl.meshes) {
    const path = m.materials[Math.min(skin, m.materials.length - 1)];
    const mj = await getJson(path), pass = mj && mj.passes && mj.passes[0];
    if (!pass) { report.skipped.push(n.name + ': material ' + path); continue; }
    const mat = await material(pass.shader, {
      combos: pass.combos || {}, constants: { ...(pass.constantshadervalues || {}), ...userShaderValues(pass) },
      textures: pass.textures || [], blending: pass.blending || 'normal',
    });
    if (!mat) { report.skipped.push(n.name + ': shader ' + pass.shader); continue; }
    meshes.push({
      mat, ...meshArrays(mdl.flags, mdl.stride, m),
      // Blended surfaces don't write depth (inferred from Neon Sunset's preview: the mountains behind
      // the sun's see-through square still show; see FINDINGS.md).
      depthTest: pass.depthtest !== 'disabled',
      depthWrite: pass.depthwrite !== 'disabled' && !/^(translucent|additive)$/.test(pass.blending || 'normal'),
      cull: pass.cullmode || 'normal',
    });
  }
  return meshes.length ? meshes : null;
}

// ---- the 3D camera -----------------------------------------------------------------------------

function sub3(a, b) { return [a[0] - b[0], a[1] - b[1], a[2] - b[2]]; }
function cross3(a, b) { return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]; }
function norm3(a) { const l = Math.hypot(a[0], a[1], a[2]) || 1; return [a[0] / l, a[1] / l, a[2] / l]; }
function dot3(a, b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

function lookAt(eye, center, up) {
  const f = norm3(sub3(center, eye)), s = norm3(cross3(f, up)), u = cross3(s, f);
  return new Float32Array([s[0], u[0], -f[0], 0, s[1], u[1], -f[1], 0, s[2], u[2], -f[2], 0,
    -dot3(s, eye), -dot3(u, eye), dot3(f, eye), 1]);
}
// fovy in degrees. Row 0 of our targets is the top (see player.js), so y is turned over here.
function perspective(fovy, aspect, near, far) {
  const f = 1 / Math.tan(fovy * Math.PI / 360), nf = 1 / (near - far);
  return new Float32Array([f / aspect, 0, 0, 0, 0, -f, 0, 0, 0, 0, (far + near) * nf, -1, 0, 0, 2 * far * near * nf, 0]);
}

// The camera now: the scene's own, or its camera path. A path file holds shots, played one after
// the other and then from the start again. A shot lasts `duration` seconds and moves through its
// keyframes (eye, center, up at `timestamp`); keyframes that end early are stretched over the shot
// (inferred, FINDINGS.md "Wallpaper Engine 3D models").
let cameraShots = [], cameraCycle = 0;
async function loadCameraPath(cam) {
  cameraShots = []; cameraCycle = 0;
  const file = cam && cam.paths && cam.paths[0];
  if (!file) return;
  const j = await getJson(file);
  for (const p of (j && j.paths) || []) {
    const tr = (p.transforms || []).map(k => ({ t: num(k.timestamp, 0), eye: vec(k.eye, null), center: vec(k.center, null), up: vec(k.up, [0, 1, 0]) }))
      .filter(k => k.eye && k.center).sort((a, b) => a.t - b.t);
    if (!tr.length) continue;
    const last = tr[tr.length - 1].t, dur = num(p.duration, last) || last || 1;
    cameraShots.push({ tr, dur, stretch: last > 0 ? last / dur : 0 });
    cameraCycle += dur;
  }
}
function cameraNow() {
  const cam = scene.camera || {};
  const still = { eye: vec(cam.eye, [0, 0, 1]), center: vec(cam.center, [0, 0, 0]), up: vec(cam.up, [0, 1, 0]) };
  if (!cameraCycle) return still;
  let t = time % cameraCycle, s = 0;
  while (s < cameraShots.length - 1 && t >= cameraShots[s].dur) t -= cameraShots[s++].dur;
  const { tr, stretch } = cameraShots[s];
  t *= stretch;
  let i = 0;
  while (i < tr.length - 2 && t >= tr[i + 1].t) i++;
  const a = tr[i], b = tr[i + 1] || a, k = b === a ? 0 : Math.min(1, Math.max(0, (t - a.t) / ((b.t - a.t) || 1)));
  const mix = key => a[key].map((v, j) => v + (b[key][j] - v) * k);
  return { eye: mix('eye'), center: mix('center'), up: mix('up') };
}
// The camera's matrices and the values every model shader may read this frame. A flat scene's models
// use its flat projection (`flat`, from sceneProjection) and draw in order, without depth.
function cameraMatrices(flat) {
  const g = scene.general, over = { ...sceneLights(), g_TexelSize: [1 / screen.w, 1 / screen.h] };
  if (g.orthogonalprojection) return { vp: flat, eye: [0, 0, 1], over, depth: false };
  const c = cameraNow(), view = lookAt(c.eye, c.center, c.up);
  const proj = perspective(num(g.fov, 50), screen.w / screen.h, num(g.nearz, 0.01), num(g.farz, 10000));
  return { vp: mat4mul(proj, view), eye: c.eye, over, depth: true };
}

// ---- lights: up to four point lights, nearest objects first in the scene's order ---------------

function sceneLights() {
  const pos = new Float32Array(12), col = new Float32Array(16);
  let k = 0;
  for (const n of nodes) {
    if (k >= 4 || n.dead || !n.o.light || !world(n).visible) continue;
    if (val(n.o.light) !== 'point') { noteLight(val(n.o.light)); continue; }
    const p = world3(n);
    pos.set([p[12], p[13], p[14]], k * 3);
    const c = vec(n.o.color, [1, 1, 1]), i = num(n.o.intensity, 1);
    col.set([c[0] * i, c[1] * i, c[2] * i, num(n.o.radius, 1)], k * 4);
    k++;
  }
  return { g_LightsPosition: pos, g_LightsColorRadius: col };
}
const lightKinds = new Set();
function noteLight(kind) { if (!lightKinds.has(kind)) { lightKinds.add(kind); missing('light: ' + kind); } }

// ---- drawing -----------------------------------------------------------------------------------

// The node's full 3D transform, parents first.
function world3(n) {
  if (n.w3f === frameNo) return n.w3;
  const p = n.parent && !n.parent.dead ? world3(n.parent) : IDENTITY;
  n.w3 = mat4mul(p, trs3(n.origin, n.angles, n.scale));
  n.w3f = frameNo;
  return n.w3;
}
// Translation × rotation × scale. Rotation order: see FINDINGS.md "Wallpaper Engine 3D models".
function trs3(o, a, s) {
  const [cx, cy, cz] = a.map(Math.cos), [sx, sy, sz] = a.map(Math.sin);
  const rx = [1, 0, 0, 0, cx, sx, 0, -sx, cx], ry = [cy, 0, -sy, 0, 1, 0, sy, 0, cy], rz = [cz, sz, 0, -sz, cz, 0, 0, 0, 1];
  const r = mul3(mul3(rz, ry), rx);
  return new Float32Array([r[0] * s[0], r[1] * s[0], r[2] * s[0], 0, r[3] * s[1], r[4] * s[1], r[5] * s[1], 0,
    r[6] * s[2], r[7] * s[2], r[8] * s[2], 0, o[0], o[1], o[2], 1]);
}

// Clockwise triangles face the camera (tested on Arsenal: the other way round shows only insides).
const FRONT_FACE = 0x0900;                            // gl.CW
function drawModel(L, cam) {
  const model = world3(L.node);
  for (const m of L.model) {
    if (cam.depth && m.depthTest) gl.enable(gl.DEPTH_TEST); else gl.disable(gl.DEPTH_TEST);
    gl.depthMask(cam.depth && m.depthWrite);
    if (m.cull === "nocull") gl.disable(gl.CULL_FACE); else { gl.enable(gl.CULL_FACE); gl.cullFace(gl.BACK); gl.frontFace(FRONT_FACE); }
    draw(m.mat, screen.rt, {
      mvp: mat4mul(cam.vp, model), model, vp: cam.vp, eye: cam.eye, tex: m.mat.loaded, over: cam.over,
      color4: [L.node.color[0], L.node.color[1], L.node.color[2], L.node.alpha],
      drawCall: () => { gl.bindVertexArray(m.vao); gl.drawElements(gl.TRIANGLES, m.count, gl.UNSIGNED_SHORT, 0); gl.bindVertexArray(null); },
    });
  }
  gl.disable(gl.DEPTH_TEST);
  gl.disable(gl.CULL_FACE);
  gl.depthMask(true);
}
