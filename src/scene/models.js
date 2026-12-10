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
      // A missing key means enabled, whatever the blending (read from the program).
      depthWrite: writesDepth(pass.depthwrite, pass.blending || 'normal'),
      cull: pass.cullmode || 'normal',
    });
  }
  if (!meshes.length) return null;
  meshes.box = modelBox(mdl);
  return meshes;
}
// The model's box in its own space, lowest then highest corner, from the vertex positions; the
// cursor's hit test uses it (scripts.js).
function modelBox(mdl) {
  const lo = [Infinity, Infinity, Infinity], hi = [-Infinity, -Infinity, -Infinity];
  if (!(mdl.flags & 1)) return null;
  for (const m of mdl.meshes) {
    const f = new DataView(m.verts.buffer, m.verts.byteOffset, m.verts.byteLength);
    for (let p = 0; p + 12 <= m.verts.byteLength; p += mdl.stride)
      for (let i = 0; i < 3; i++) { const v = f.getFloat32(p + i * 4, true); if (v < lo[i]) lo[i] = v; if (v > hi[i]) hi[i] = v; }
  }
  return lo[0] <= hi[0] ? [lo, hi] : null;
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
  return new Float32Array([f / aspect, 0, 0, 0, 0, f, 0, 0, 0, 0, (far + near) * nf, -1, 0, 0, 2 * far * near * nf, 0]);
}

// The camera path, played as Wallpaper Engine plays it (FINDINGS.md "Wallpaper Engine 3D models,
// cameras and lights", read from the program). The file holds shots; a shot holds keyframes (eye,
// center, up at `timestamp` seconds; without one, index ÷ (count − 1) × duration). Shots and
// keyframes marked "disabled" are left out, and keyframes keep the file's order.
// The state is the shot, the keyframe k and the time T in the shot:
// - T before keyframe k: hold k; the step ends at tₖ + tₖ₊₁ (or tₖ with no next keyframe).
// - k is not the last: move from k to k + 1 on a curve; the step ends at tₖ₊₁.
// - k is the last: hold it; the step ends at duration − tₖ.
// T then grows by the frame's time. Past the step's end, k moves on if the next keyframe comes
// before the shot's duration, otherwise the next shot starts (after the last, the first) at T = 0.
const cameraPath = { shots: [], shot: 0, k: 0, t: 0, end: 0 };
async function loadCameraPath(cam) {
  Object.assign(cameraPath, { shots: [], shot: 0, k: 0, t: 0, end: 0 });
  const file = cam && cam.paths && cam.paths[0];
  if (!file) return;
  const j = await getJson(file);
  for (const p of (j && j.paths) || []) {
    if (bool(p.disabled, false)) continue;
    const dur = num(p.duration, 0), list = (p.transforms || []).filter(k => !bool(k.disabled, false));
    const keys = list.map((k, i) => ({
      t: typeof val(k.timestamp) === 'number' ? val(k.timestamp) : i > 0 ? i / (list.length - 1) * dur : 0,
      eye: vec(k.eye, [0, 0, 0]), center: vec(k.center, [0, 0, 0]), up: vec(k.up, [0, 0, 0]),
    }));
    cameraPath.shots.push({ dur, keys });
  }
  if (!cameraPath.shots.length || !cameraPath.shots[0].keys.length) cameraPath.shots = [];
}
// Hermite curve from a to b whose two slopes are both (b − a) ÷ 2.
function cameraCurve(a, b, s) {
  const s2 = s * s, s3 = s2 * s, h00 = 2 * s3 - 3 * s2 + 1, h01 = 3 * s2 - 2 * s3, hm = (s3 - 2 * s2 + s) + (s3 - s2);
  return a.map((v, i) => h00 * v + hm * 0.5 * (b[i] - v) + h01 * b[i]);
}
function cameraNow() {
  const P = cameraPath, shot = P.shots[P.shot];
  if (!shot || !shot.keys.length) {
    P.end = 0;
    const cam = scene.camera || {};
    return { eye: vec(cam.eye, [0, 0, 1]), center: vec(cam.center, [0, 0, 0]), up: vec(cam.up, [0, 1, 0]) };
  }
  const a = shot.keys[P.k], b = shot.keys[P.k + 1];
  if (P.t >= a.t && b) {
    const s = (P.t - a.t) / (b.t - a.t);
    P.end = b.t;
    return { eye: cameraCurve(a.eye, b.eye, s), center: cameraCurve(a.center, b.center, s), up: cameraCurve(a.up, b.up, s) };
  }
  P.end = P.t >= a.t ? shot.dur - a.t : a.t + (b ? b.t : 0);
  return { eye: a.eye, center: a.center, up: a.up };
}
// Put the path where it is after t seconds, played in steps of 1/30 s (Wallpaper Engine's own
// default frame time). For drawing one chosen moment (sceneAt).
function cameraPathAt(t) {
  Object.assign(cameraPath, { shot: 0, k: 0, t: 0, end: 0 });
  if (!cameraPath.shots.length) return;
  for (let n = Math.floor(t * 30); n > 0; n--) { cameraNow(); advanceCamera(1 / 30); }
}
// After a frame is drawn: move the path on by that frame's seconds.
function advanceCamera(dt) {
  const P = cameraPath, shot = P.shots[P.shot];
  if (!shot) return;
  P.t += dt;
  if (P.t <= P.end) return;
  const next = shot.keys[P.k + 1];
  if (next && shot.dur > next.t) { P.k++; return; }
  P.shot = (P.shot + 1) % P.shots.length;
  P.k = 0; P.t = 0;
}
// The camera's matrices and the values every model shader may read this frame. A flat scene's models
// use its flat projection (`flat`, from sceneProjection) and draw in order, without depth.
function cameraMatrices(flat) {
  const g = scene.general, over = { ...sceneLights(), g_TexelSize: [1 / screen.w, 1 / screen.h] };
  if (g.orthogonalprojection) return { vp: flat, eye: [0, 0, 1], over, depth: false };
  const c = cameraNow(), shake = cameraShake();
  if (shake) { c.eye = c.eye.map((v, i) => v + shake[i]); c.center = c.center.map((v, i) => v + shake[i]); }
  const view = lookAt(c.eye, c.center, c.up);
  // Vertical fov, clamped as Wallpaper Engine clamps it; its defaults (FINDINGS.md).
  const fov = Math.min(179.9, Math.max(0.1, num(g.fov, 50)));
  const proj = perspective(fov, screen.w / screen.h, num(g.nearz, 0.1), num(g.farz, 10000));
  // The reflection camera, as Wallpaper Engine makes it: the world turned over in the plane y = 0
  // (FINDINGS.md "Wallpaper Engine 3D models, cameras and lights"), with the projection's y scale
  // negated, so the target holds the reflection upside down: floor shaders read it at their screen
  // position without turning y over (generic4's v_ScreenPos).
  // The camera's own axes (the rows of the view matrix): particles face the camera along them.
  const right = [view[0], view[4], view[8]], up = [view[1], view[5], view[9]];
  return { vp: mat4mul(proj, view), mirror: mat4mul(MIRROR_Y, mat4mul(proj, mat4mul(view, MIRROR_Y))), eye: c.eye, ahead: norm3(sub3(c.center, c.eye)), right, up, over, depth: true };
}

const MIRROR_Y = new Float32Array([1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]);

// A scene needs the reflection target when a model is reflected or a model material samples it.
// With nothing reflected it holds only the clear colour (Arsenal's floor asks for it; its clear
// colour is black, so it adds nothing, as in Wallpaper Engine).
function needsReflection() {
  return nodes.some(n => n.L && n.L.model && (bool(n.o.reflected, false) ||
    n.L.model.some(mesh => mesh.mat && mesh.mat.units.includes('_rt_Reflection'))));
}

// The reflection pass, before the scene: models marked "reflected" are drawn through the mirrored
// camera into _rt_Reflection, cleared first to the scene's clear colour. It shares the depth buffer,
// which the scene clears again after it.
function drawReflection(list, cam) {
  const cc = vec(scene.general.clearcolor, [0, 0, 0]);
  gl.bindFramebuffer(gl.FRAMEBUFFER, screen.refl.fb);
  gl.clearColor(cc[0], cc[1], cc[2], 1);
  gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT);
  const rc = { ...cam, vp: cam.mirror, rt: screen.refl, front: FRONT_FACE };   // mirror and y turn: winding as normal
  for (const e of list) {
    const n = e.node;
    if (n && bool(n.o.reflected, false) && world(n).visible) drawModel(n.L, rc, e.part);
  }
}

// The shadow pass, before the scene: every visible model that casts shadows (castshadow, on unless
// set off) is drawn into each shadow light's square of the atlas, depth only. Wallpaper Engine draws
// it with materials/util/shadowcaster.json: no cull mode of its own, so back faces are dropped; a
// material with alpha-to-coverage blending keeps its albedo's alpha test (0x1401564A4).
function drawShadows(list, cam) {
  const casters = cam.over.shadowCasters, L = cam.over.shadowAtlas;
  if (!casters || !casters.length || !L) return;
  const t = shadowAtlas(L.w, L.h), P = shadowCaster();
  gl.bindFramebuffer(gl.FRAMEBUFFER, t.fb);
  gl.viewport(0, 0, t.w, t.h);
  gl.depthMask(true);
  gl.clearDepth(1);
  gl.clear(gl.DEPTH_BUFFER_BIT);
  gl.enable(gl.DEPTH_TEST);
  gl.disable(gl.BLEND);
  gl.useProgram(P.p);
  gl.activeTexture(gl.TEXTURE0);
  gl.uniform1i(P.albedo, 0);
  gl.enable(gl.POLYGON_OFFSET_FILL);
  gl.polygonOffset(SHADOW_SLOPE_BIAS, 0);
  for (const c of casters) {
    gl.viewport(c.x, c.y, c.w, c.h);
    for (const e of list) {
      const n = e.node;
      if (!n || e.part === true || !world(n).visible || !bool(n.o.castshadow, true)) continue;
      gl.uniformMatrix4fv(P.mvp, false, mat4mul(c.vp, world3(n)));
      for (const m of n.L.model) {
        if (m.cull === 'nocull') gl.disable(gl.CULL_FACE); else { gl.enable(gl.CULL_FACE); gl.cullFace(gl.BACK); gl.frontFace(FRONT_FACE); }
        const masked = m.mat.blending === 'alphatocoverage' && !UNMASKED_CASTERS.has(m.mat.name);
        gl.uniform1i(P.masked, masked ? 1 : 0);
        gl.bindTexture(gl.TEXTURE_2D, (masked && m.mat.loaded[0] && m.mat.loaded[0].tex) || blankTex);
        gl.bindVertexArray(m.vao); gl.drawElements(gl.TRIANGLES, m.count, gl.UNSIGNED_SHORT, 0);
      }
    }
  }
  gl.bindVertexArray(null);
  gl.disable(gl.POLYGON_OFFSET_FILL);
  gl.disable(gl.DEPTH_TEST);
  gl.disable(gl.CULL_FACE);
}
// The atlas: a depth texture read with comparison (texSample2DCompare), smooth between texels.
function shadowAtlas(w, h) {
  let t = screen.shadow;
  if (t && t.w === w && t.h === h) return t;
  if (t) { gl.deleteTexture(t.tex); gl.deleteFramebuffer(t.fb); }
  const tex = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, tex);
  gl.texStorage2D(gl.TEXTURE_2D, 1, gl.DEPTH_COMPONENT24, w, h);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_COMPARE_MODE, gl.COMPARE_REF_TO_TEXTURE);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_COMPARE_FUNC, gl.LEQUAL);
  const fb = gl.createFramebuffer();
  gl.bindFramebuffer(gl.FRAMEBUFFER, fb);
  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.TEXTURE_2D, tex, 0);
  gl.drawBuffers([gl.NONE]);
  return (screen.shadow = { tex, fb, w, h, res: [w, h, w, h], u: 1, v: 1, fmt: 0, mips: 1, target: true });
}
// shadowcaster.vert/.frag as WebGL needs them: Direct3D depth (0..w) is turned into GL's (−w..w), and
// y is turned over as in every vertex shader here (player.js program()).
let casterProgram = null;
function shadowCaster() {
  if (casterProgram) return casterProgram;
  const vs = `#version 300 es
layout(location = ${ATTRIBS.indexOf('a_Position')}) in vec3 a_Position;
layout(location = ${ATTRIBS.indexOf('a_TexCoord')}) in vec2 a_TexCoord;
uniform mat4 u_mvp;
out vec2 v_TexCoord;
void main() { v_TexCoord = a_TexCoord; vec4 p = u_mvp * vec4(a_Position, 1.0); p.y = -p.y; p.z = 2.0 * p.z - p.w; gl_Position = p; }`;
  const fs = `#version 300 es
precision highp float;
uniform sampler2D u_albedo;
uniform int u_masked;
in vec2 v_TexCoord;
void main() {
  if (u_masked == 1) { float a = texture(u_albedo, v_TexCoord).a; a = (a - 0.5) / max(fwidth(a), 0.0001) + 0.5; if (a < 0.5) discard; }
}`;
  const p = gl.createProgram();
  for (const [type, src] of [[gl.VERTEX_SHADER, vs], [gl.FRAGMENT_SHADER, fs]]) {
    const s = gl.createShader(type); gl.shaderSource(s, src); gl.compileShader(s); gl.attachShader(p, s);
  }
  gl.linkProgram(p);
  if (!gl.getProgramParameter(p, gl.LINK_STATUS)) report.shaderErrors.push('shadow caster\n' + gl.getProgramInfoLog(p));
  return (casterProgram = { p, mvp: gl.getUniformLocation(p, 'u_mvp'), albedo: gl.getUniformLocation(p, 'u_albedo'), masked: gl.getUniformLocation(p, 'u_masked') });
}

// Draw order of 3D objects (FINDINGS.md "Draw order of 3D objects", 2026-12-10):
// - Models keep their place in the file. The scene puts an object in its sorted second list only if its
//   flag 0x100 is set when it is added (0x140190952); a model's setup sets that flag for models with no
//   solid mesh (0x140225231), but Wallpaper Engine still draws such models in file order (Ricepod's orbit
//   effect, Neon Sunset's sun and grid), so the setup runs after the add.
// - Inside a model the meshes are sorted solid before see-through (compare 0x14021A620: blending normal
//   or alphatocoverage before translucent or additive). Under 32 meshes the sort is an insertion sort,
//   so each group keeps file order.
// Returns the list with each model as { node, part }: part false = its solid meshes, true = its
// see-through meshes, null = all of it (flat scenes keep file order).
function blendedPart(m) { return !!(m.mat && (m.mat.blending === 'translucent' || m.mat.blending === 'additive')); }
function modelOrder(list, cam) {
  const live = n => n.L && !n.dead && n.L.model;
  if (!cam || !cam.ahead) return list.map(n => (live(n) ? { node: n, part: null } : n));
  return list.flatMap(n => (live(n) ? [{ node: n, part: false }, { node: n, part: true }] : [n]));
}

// ---- lights -----------------------------------------------------------------------------------
// Two sets of values, both read from wallpaper64.exe (FINDINGS.md "Wallpaper Engine lights" and
// "Light kinds and the light config"):
// - older shaders read up to four "point" lights: g_LightsPosition and g_LightsColorRadius;
// - the "4" shaders call PerformLighting_V1, which Wallpaper Engine writes into the shader itself from
//   pieces of text, one loop per light kind. How many lights of each kind it takes comes from the
//   scene's general.lightconfig (point, spot, tube, directional; 4 bits each, so 15 at most), not
//   from counting lights: a scene without it gets no lights in these shaders (checked in WE).
// Only visible lights take slots (0x1401910D6). The program sorts its light list first (0x140186990:
// kind, then shadow and cookie flags, then origin · a camera vector); the player keeps file order,
// which differs only when a scene has more lights of a kind than its light config allows.
const LIGHT_KINDS = ['point', 'spot', 'tube', 'directional'];
const lightsOf = kind => nodes.filter(n => !n.dead && n.o.light && val(n.o.light) === kind);
// The slots per kind, from the scene file, then the slots that cast shadows (SHADOW_KINDS): lightconfig's
// spotshadow and pointshadow, 2 bits each (0x140187C39), read only while shadows are on. They are the
// first slots of their kind: the program's loop runs the shadow ones first and the rest up to the
// kind's count (0x140169140).
// squares: atlas squares per light (a directional light has three cascades). In the atlas they follow the
// program's light order (kind: point, spot, tube, directional; 0x140190C80).
const SHADOW_KINDS = [{ kind: 'spot', key: 'spotshadow', squares: 1 }, { kind: 'point', key: 'pointshadow', squares: 1 },
  { kind: 'directional', key: 'directionalshadow', squares: 3 }];   // slots 4, 5, 6
function lightSlots() {
  const c = (scene && val(scene.general.lightconfig)) || {};
  const s = LIGHT_KINDS.map(k => Math.max(0, Math.min(15, num(c[k], 0) | 0)));
  for (const d of SHADOW_KINDS) s.push(shadowQuality ? Math.min(s[LIGHT_KINDS.indexOf(d.kind)], (num(c[d.key], 0) | 0) & 3) : 0);
  return s;
}
const shadowSlots = (slots, kind) => slots[4 + SHADOW_KINDS.findIndex(d => d.kind === kind)] || 0;

// ---- shadows (FINDINGS.md "Shadows", read from wallpaper64.exe 2026-12-10) ----------------------
// Wallpaper Engine's own "shadows" setting: 0 off, 1 low, 2 medium, 3 high, 4 ultra. It sets
// LIGHTS_SHADOW_MAPPING_QUALITY in the shaders (one sample at 1, nine above: common_pbr_2.h) and each
// light's square in the shadow atlas (0x14025D3E0).
let shadowQuality = 4;
const SHADOW_SIZE = { 1: 256, 2: 256, 3: 512, 4: 1024 };
// Depth bias, in the light's clip z: Wallpaper Engine lowers the caster matrix's z offset by 0.0005 for
// spot lights and directional cascades (0x14019632A) and by 0.00333 for point lights (0x140193B4C). Its
// shadow depth runs from 1 near to 0 far, so lowering the caster passes the test; here depth runs 0..1
// and the same test comes from lowering the receiver's z by as much (both divide by the same w).
const SHADOW_BIAS = { spot: -0.0005, point: -0.00333 };
// The shadow pass draws with a slope-scaled depth bias of 4 (WE's shadow rasterizer states, 0x1400991BD,
// hold −4 for its depth direction; +4 here matched WE in all four shadow test scenes, −4 self-shadows).
const SHADOW_SLOPE_BIAS = 4;
// The near and far planes of a light's shadow camera (0x14025D420; 0x14025D9C1 for point lights).
function shadowRange(n, kind) {
  const near = scene.general.orthogonalprojection ? 1 : kind === 'point' ? Math.max(0.05, num(n.o.lightsourcesize, 0)) : 0.05;
  return [near, Math.max(num(n.o.radius, 1), near + 0.01)];
}
// A square perspective, depth 0..1 as Direct3D keeps it (f = 1 / tan(half the field of view)).
function shadowPerspective(f, near, far) {
  const nf = 1 / (near - far);
  return new Float32Array([f, 0, 0, 0, 0, f, 0, 0, 0, 0, far * nf, -1, 0, 0, near * far * nf, 0]);
}
// A spot light's shadow camera (0x14025D420): it looks along the light's x axis, with the light's z
// and y as its x and y; a perspective of 2 × the outer cone, square, from 0.05 (1 in a scene with a
// flat projection) to the radius, depth 0..1 as Direct3D keeps it.
function spotShadowMatrix(n) {
  const m = world3(n), X = norm3([m[0], m[1], m[2]]), Y = norm3([m[4], m[5], m[6]]), Z = norm3([m[8], m[9], m[10]]);
  const t = [m[12], m[13], m[14]];
  const view = new Float32Array([Z[0], Y[0], -X[0], 0, Z[1], Y[1], -X[1], 0, Z[2], Y[2], -X[2], 0,
    -dot3(Z, t), -dot3(Y, t), dot3(X, t), 1]);
  const [near, far] = shadowRange(n, 'spot');
  return mat4mul(shadowPerspective(1 / Math.tan(num(n.o.outercone, 30) * Math.PI / 180), near, far), view);
}
// A point light's six shadow cameras, one per cube face, 91.2° wide at ultra (92 high, 94 below:
// 0x14025D9C1), so that the lookup's 0.49 (0.48, 0.47) of a face stays inside it. Each face is half the
// light's square wide and a third high, in whole pixels, in this order (0x140196130); the views are
// CalculateProjectedCoordsPoint's (common_pbr_2.h). The lookup gets the projection's z terms.
const POINT_FOV = { 1: 94, 2: 94, 3: 92, 4: 91.2 };
const POINT_FACES = [   // view matrix of a light at o, and the face's column and row
  [o => [0, 0, -1, 0, 0, 1, 0, 0, 1, 0, 0, 0, -o[2], -o[1], o[0], 1], 0, 0],
  [o => [0, 0, 1, 0, 0, 1, 0, 0, -1, 0, 0, 0, o[2], -o[1], -o[0], 1], 1, 0],
  [o => [1, 0, 0, 0, 0, 0, -1, 0, 0, 1, 0, 0, -o[0], -o[2], o[1], 1], 0, 1],
  [o => [1, 0, 0, 0, 0, 0, 1, 0, 0, -1, 0, 0, -o[0], o[2], -o[1], 1], 1, 1],
  [o => [-1, 0, 0, 0, 0, 1, 0, 0, 0, 0, -1, 0, o[0], -o[1], o[2], 1], 0, 2],
  [o => [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -o[0], -o[1], -o[2], 1], 1, 2],
];
function pointShadow(n, x, y, s) {
  const m = world3(n), o = [m[12], m[13], m[14]], [near, far] = shadowRange(n, 'point');
  const proj = shadowPerspective(1 / Math.tan((POINT_FOV[shadowQuality] || 94) * Math.PI / 360), near, far);
  const fw = s >> 1, fh = Math.floor(s / 3);
  return {
    info: [proj[10], proj[14] + SHADOW_BIAS.point, proj[11], proj[15]],
    casters: POINT_FACES.map(([view, c, r]) => ({ vp: mat4mul(proj, new Float32Array(view(o))), x: x + c * fw, y: y + r * fh, w: fw, h: fh })),
  };
}
// The atlas holds one square per shadow light. Wallpaper Engine packs them in rows up to 8192 wide
// (0x140193700); for the squares of one size used here that is side by side.
function shadowLayout(count) {
  const s = SHADOW_SIZE[shadowQuality] || 256, row = Math.max(1, Math.floor(8192 / s));
  const L = { s, w: Math.max(2, s * Math.min(count, row)), h: Math.max(2, s * Math.ceil(count / row)) };
  // Square j: its corner in pixels and its place in the atlas (x, y, width, height from 0 to 1).
  L.square = j => { const x = (j % row) * s, y = Math.floor(j / row) * s; return [x, y, [x / L.w, y / L.h, s / L.w, s / L.h]]; };
  return L;
}
// A directional light's three cascades (0x14019111D). Cascade k covers a square box d wide and e deep
// (cascadedistance0..2 = c0, c1, c2: d, e = c0, 4·c1 / c1, 4·c1 / c2, max(1.5·c2, 4·c1); 0x14025D370),
// centred d/2 ahead of the camera along its forward direction f made partly flat to the light
// (f − ½(f·L)L, L the light's x axis; 0 in z with a flat projection), then moved back to whole texels
// along the light's y and z axes. It looks along L like a spot light's camera; an orthographic box
// from −e/2 to e/2 deep.
function cascadeMatrices(n, size) {
  const m = world3(n), L = norm3([m[0], m[1], m[2]]), Y = norm3([m[4], m[5], m[6]]), Z = norm3([m[8], m[9], m[10]]);
  const c = [num(n.o.cascadedistance0, 0), num(n.o.cascadedistance1, 0), num(n.o.cascadedistance2, 0)];
  const pairs = [[c[0], 4 * c[1]], [c[1], 4 * c[1]], [c[2], Math.max(1.5 * c[2], 4 * c[1])]];
  const cam = cameraNow(), flat = !!scene.general.orthogonalprojection;
  const f = norm3(sub3(cam.center, cam.eye)), fl = dot3(f, L) * 0.5, dir = [f[0] - fl * L[0], f[1] - fl * L[1], f[2] - fl * L[2]];
  return pairs.map(([d, e]) => {
    const h = d / 2, texel = d / size;
    const p = [cam.eye[0] + dir[0] * h, cam.eye[1] + dir[1] * h, flat ? 0 : cam.eye[2] + dir[2] * h];
    const ry = dot3(Y, p) % texel, rz = dot3(Z, p) % texel;
    for (let i = 0; i < 3; i++) p[i] -= Y[i] * ry + Z[i] * rz;
    const view = new Float32Array([Z[0], Y[0], -L[0], 0, Z[1], Y[1], -L[1], 0, Z[2], Y[2], -L[2], 0,
      -dot3(Z, p), -dot3(Y, p), dot3(L, p), 1]);
    const q = e / 2, s = 1 / h;   // depth 0..1 from q behind the centre to q ahead
    const proj = new Float32Array([s, 0, 0, 0, 0, s, 0, 0, 0, 0, -1 / (2 * q), 0, 0, 0, 0.5, 1]);
    return mat4mul(proj, view);
  });
}

function sceneLights() {
  const pos = new Float32Array(12), col = new Float32Array(16);
  for (const n of nodes) {
    if (n.dead || !n.o.light || !world(n).visible) continue;
    if (!/^(point|lpoint|lspot|ltube|ldirectional)$/.test(val(n.o.light))) noteLight(val(n.o.light));
  }
  const out = { g_LightsPosition: pos, g_LightsColorRadius: col, shadowCasters: [] };
  const slots = lightSlots(), spotShadows = shadowSlots(slots, 'spot'), pointShadows = shadowSlots(slots, 'point');
  const dirShadows = shadowSlots(slots, 'directional');
  // The atlas squares: point lights, spot lights, then three per directional light. Spot lights and
  // cascades share g_LFeature_ShadowProjection, spot lights first (the shader's p1, p2, p3).
  const L = shadowLayout(pointShadows + spotShadows + 3 * dirShadows), firstSquare = { point: 0, spot: pointShadows, directional: pointShadows + spotShadows };
  if (pointShadows + spotShadows + dirShadows) out.shadowAtlas = L;
  const projSlots = spotShadows + 3 * dirShadows, firstProj = { spot: 0, directional: spotShadows };
  if (projSlots) { out.g_LFeature_ShadowProjection = new Float32Array(16 * projSlots); out.g_LFeature_ShadowProjectionTransform = new Float32Array(4 * projSlots); }
  if (pointShadows) { out.g_LFeature_ShadowPointProjection = new Float32Array(4 * pointShadows); out.g_LFeature_ShadowPointProjectionTransform = new Float32Array(4 * pointShadows); }
  LIGHT_KINDS.forEach((kind, k) => {
    const count = slots[k];
    if (!count) return;
    const arr = () => new Float32Array(count * 4), A = { Color: arr(), Origin: arr(), Direction: arr(), Exponent: arr(), OriginA: arr(), OriginB: arr() };
    let list = lightsOf('l' + kind).filter(n => world(n).visible);
    // Lights that cast shadows sort first in their kind (0x140186990), so they take the shadow slots.
    const shadows = shadowSlots(slots, kind);
    if (shadows) {
      list = [...list.filter(n => bool(n.o.castshadow, false)), ...list.filter(n => !bool(n.o.castshadow, false))];
      list.slice(0, shadows).forEach((n, i) => {
        if (!bool(n.o.castshadow, false)) return;
        if (kind === 'point') {
          const [x, y, t] = L.square(firstSquare.point + i), P = pointShadow(n, x, y, L.s);
          out.g_LFeature_ShadowPointProjection.set(P.info, i * 4);
          out.g_LFeature_ShadowPointProjectionTransform.set(t, i * 4);
          out.shadowCasters.push(...P.casters);
          return;
        }
        const vps = kind === 'spot' ? [spotShadowMatrix(n)] : cascadeMatrices(n, L.s);
        vps.forEach((vp, k) => {
          const j = vps.length * i + k, [x, y, t] = L.square(firstSquare[kind] + j), look = vp.slice();
          look[14] += SHADOW_BIAS.spot;
          out.g_LFeature_ShadowProjection.set(look, (firstProj[kind] + j) * 16);
          out.g_LFeature_ShadowProjectionTransform.set(t, (firstProj[kind] + j) * 4);
          out.shadowCasters.push({ vp, x, y, w: L.s, h: L.s });
        });
      });
    }
    list.slice(0, count).forEach((n, i) => {
      const m = world3(n), c = vec(n.o.color, [1, 1, 1]), s = num(n.o.intensity, 1), at = i * 4;
      const p = [m[12], m[13], m[14]], x = [m[0], m[1], m[2]], e = num(n.o.exponent, 2);
      const rgb = [c[0] * s, c[1] * s, c[2] * s];
      if (kind === 'directional') { A.Color.set([...rgb, 1], at); A.Direction.set([-x[0], -x[1], -x[2], 0], at); return; }
      A.Color.set([...rgb, num(n.o.radius, 1)], at);
      if (kind === 'point') A.Origin.set([...p, e], at);
      if (kind === 'spot') {
        const rad = Math.PI / 180;
        A.Origin.set([...p, Math.cos(num(n.o.innercone, 20) * rad)], at);
        A.Direction.set([...x, Math.cos(num(n.o.outercone, 30) * rad)], at);
        A.Exponent.set([e, 0, 0, 0], at);
      }
      if (kind === 'tube') {                                  // the far end is 2 units along the light's x axis
        A.OriginA.set([...p, e], at);
        A.OriginB.set([2 * m[0] + m[12], 2 * m[1] + m[13], 2 * m[2] + m[14], 0], at);
      }
    });
    const K = kind[0].toUpperCase() + kind.slice(1);
    for (const f of LIGHT_UNIFORMS[kind]) out['g_L' + K + '_' + f] = A[f];
  });
  // The older arrays: four slots, one per "point" light (file order); a hidden light keeps its slot
  // with colour 0 and radius 1 (0x14025D288). Layer lighting (genericimage2) reads the colours
  // premultiplied: colour × intensity × radius², the fourth light's spread over the w parts (0x1400D99B1).
  const pre = new Float32Array(12);
  lightsOf('point').slice(0, 4).forEach((n, k) => {
    const m = world3(n), c = vec(n.o.color, [1, 1, 1]), s = num(n.o.intensity, 1), on = world(n).visible;
    pos.set([m[12], m[13], m[14]], k * 3);
    col.set(on ? [c[0] * s, c[1] * s, c[2] * s, num(n.o.radius, 1)] : [0, 0, 0, 1], k * 4);
  });
  for (let k = 0; k < 4; k++) {
    const r2 = col[k * 4 + 3] * col[k * 4 + 3];
    for (let j = 0; j < 3; j++) { if (k < 3) pre[k * 4 + j] = col[k * 4 + j] * r2; else pre[j * 4 + 3] = col[12 + j] * r2; }
  }
  out.g_LightsColorPremultiplied = pre;
  return out;
}
const LIGHT_UNIFORMS = { point: ['Color', 'Origin'], spot: ['Color', 'Origin', 'Direction', 'Exponent'], tube: ['Color', 'OriginA', 'OriginB'], directional: ['Color', 'Direction'] };
// One loop per kind, as Wallpaper Engine writes them (the program's strings; no shadows or cookies).
const LIGHT_LOOPS = {
  point: `vec3 lightDelta = g_LPoint_Origin[i].xyz - worldPos;
    light += ComputePBRLightShadow(normal, lightDelta, viewVector, color, g_LPoint_Color[i].rgb, g_LPoint_Color[i].w, g_LPoint_Origin[i].w, specularTint, ambient, roughness, metallic, 1.0);`,
  spot: `vec3 lightDelta = g_LSpot_Origin[i].xyz - worldPos;
    float spotCookie = -dot(normalize(lightDelta), g_LSpot_Direction[i].xyz);
    spotCookie = smoothstep(g_LSpot_Direction[i].w, g_LSpot_Origin[i].w, spotCookie);
    light += ComputePBRLightShadow(normal, lightDelta, viewVector, color, g_LSpot_Color[i].rgb * spotCookie, g_LSpot_Color[i].w, g_LSpot_Exponent[i].x, specularTint, ambient, roughness, metallic, 1.0);`,
  tube: `vec3 lightDelta = PointSegmentDelta(worldPos, g_LTube_OriginA[i].xyz, g_LTube_OriginB[i].xyz);
    light += ComputePBRLightShadow(normal, lightDelta, viewVector, color, g_LTube_Color[i].rgb, g_LTube_Color[i].w, g_LTube_OriginA[i].w, specularTint, ambient, roughness, metallic, 1.0);`,
  directional: `light += ComputePBRLightShadowInfinite(normal, g_LDirectional_Direction[i].xyz, viewVector, color, g_LDirectional_Color[i].rgb, specularTint, ambient, roughness, metallic, 1.0);`,
};
// A spot light with a shadow (the program's strings, in its order: 0x14016A24A).
const SPOT_SHADOW_LOOP = `vec3 lightDelta = g_LSpot_Origin[i].xyz - worldPos;
    float spotCookie = -dot(normalize(lightDelta), g_LSpot_Direction[i].xyz);
    spotCookie = smoothstep(g_LSpot_Direction[i].w, g_LSpot_Origin[i].w, spotCookie);
    vec3 projectedCoords = CalculateProjectedCoords(worldPos, g_LFeature_ShadowProjection[i]);
    float shadowFactor = PerformShadowMapping(projectedCoords, g_LFeature_ShadowProjectionTransform[i]);
    light += ComputePBRLightShadow(normal, lightDelta, viewVector, color, g_LSpot_Color[i].rgb * spotCookie, g_LSpot_Color[i].w, g_LSpot_Exponent[i].x, specularTint, ambient, roughness, metallic, shadowFactor);`;
// A point light with a shadow (0x140169CBE).
const POINT_SHADOW_LOOP = `vec3 lightDelta = g_LPoint_Origin[i].xyz - worldPos;
    vec4 projectedCoords = CalculateProjectedCoordsPoint(worldPos, g_LPoint_Origin[i].xyz, g_LFeature_ShadowPointProjection[i], g_LFeature_ShadowPointProjectionTransform[i]);
    float shadowFactor = PerformPointShadowMapping(projectedCoords);
    light += ComputePBRLightShadow(normal, lightDelta, viewVector, color, g_LPoint_Color[i].rgb, g_LPoint_Color[i].w, g_LPoint_Origin[i].w, specularTint, ambient, roughness, metallic, shadowFactor);`;
// A directional light with a shadow: three cascades, the first that holds the point (0x14016AD63).
// FIRST is the index of its first cascade, after the spot lights' matrices.
const DIRECTIONAL_SHADOW_LOOP = `int p1 = FIRST + 3 * i, p2 = p1 + 1, p3 = p1 + 2;
    vec4 projectedCoords1 = CalculateProjectedCoordsCascades(worldPos, g_LFeature_ShadowProjection[p1]);
    vec4 projectedCoords2 = CalculateProjectedCoordsCascades(worldPos, g_LFeature_ShadowProjection[p2]);
    vec4 projectedCoords3 = CalculateProjectedCoordsCascades(worldPos, g_LFeature_ShadowProjection[p3]);
    projectedCoords1.xyz = mix(projectedCoords1.xyz, projectedCoords2.xyz, projectedCoords1.w);
    projectedCoords1.xyz = mix(projectedCoords1.xyz, projectedCoords3.xyz, projectedCoords2.w);
    vec4 uvTransforms = mix(g_LFeature_ShadowProjectionTransform[p1], g_LFeature_ShadowProjectionTransform[p2], projectedCoords1.w);
    uvTransforms = mix(uvTransforms, g_LFeature_ShadowProjectionTransform[p3], projectedCoords2.w);
    float shadowFactor = max(projectedCoords3.w, PerformShadowMapping(projectedCoords1.xyz, uvTransforms));
    light += ComputePBRLightShadowInfinite(normal, g_LDirectional_Direction[i].xyz, viewVector, color, g_LDirectional_Color[i].rgb, specularTint, ambient, roughness, metallic, shadowFactor);`;
const SHADOW_LOOPS = { spot: SPOT_SHADOW_LOOP, point: POINT_SHADOW_LOOP, directional: DIRECTIONAL_SHADOW_LOOP };
function lightingSource(slots) {
  let decl = '', body = '';
  const spots = shadowSlots(slots, 'spot'), points = shadowSlots(slots, 'point'), dirs = shadowSlots(slots, 'directional');
  if (spots + dirs) decl += `uniform mat4 g_LFeature_ShadowProjection[${spots + 3 * dirs}];
uniform vec4 g_LFeature_ShadowProjectionTransform[${spots + 3 * dirs}];
`;
  if (points) decl += `uniform vec4 g_LFeature_ShadowPointProjection[${points}];
uniform vec4 g_LFeature_ShadowPointProjectionTransform[${points}];
`;
  LIGHT_KINDS.forEach((kind, k) => {
    const count = slots[k], K = kind[0].toUpperCase() + kind.slice(1);
    if (!count) return;
    for (const f of LIGHT_UNIFORMS[kind]) decl += `uniform vec4 g_L${K}_${f}[${count}];
`;
    const first = shadowSlots(slots, kind);
    if (first) body += `  for (int i = 0; i < ${first}; i++) {
    ${SHADOW_LOOPS[kind].replace('FIRST', spots)}
  }
`;
    if (count > first) body += `  for (int i = ${first}; i < ${count}; i++) {
    ${LIGHT_LOOPS[kind]}
  }
`;
  });
  return `${decl}vec3 PerformLighting_V1(vec3 worldPos, vec3 color, vec3 normal, vec3 viewVector, vec3 specularTint, vec3 ambient, float roughness, float metallic) {
  vec3 light = vec3(0.0);
${body}  return light;
}
`;
}
const lightKinds = new Set();
function noteLight(kind) { if (!lightKinds.has(kind)) { lightKinds.add(kind); missing('light: ' + kind); } }

// ---- drawing -----------------------------------------------------------------------------------

// The node's full 3D transform, parents first.
function world3(n) { return world(n).m4; }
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
// A model material's textures, with the engine's render targets filled in.
function modelTextures(mat) {
  if (mat.engineUnits === undefined) mat.engineUnits = mat.units.some(u => u && u.startsWith('_rt_'));
  if (!mat.engineUnits) return mat.loaded;
  const used = usedUnits(mat);              // only slots the shader samples (player.js texturesFor)
  return mat.loaded.map((t, i) => (used.has(i) && mat.units[i] && mat.units[i].startsWith('_rt_') ? named(mat.units[i]) : t));
}
// A shader with an INSTANCECOUNT combo is drawn that many times (fur4's shells, each pushed further
// along the normals by gl_InstanceID); WE keeps the combo's value with the compiled shader (0x1400D5A52).
function drawMesh(m) {
  const n = (m.mat.combos && m.mat.combos.INSTANCECOUNT) | 0;
  if (n > 0) gl.drawElementsInstanced(gl.TRIANGLES, m.count, gl.UNSIGNED_SHORT, 0, n);
  else gl.drawElements(gl.TRIANGLES, m.count, gl.UNSIGNED_SHORT, 0);
}
// Shaders whose shadow caster (WE: "shadowcaster" + the shader's suffix) never cuts by alpha:
// shadowcasterfur4.frag is empty, so fur casts its whole base mesh.
const UNMASKED_CASTERS = new Set(['fur4']);
// part: draw only the solid (false) or blended (true) parts; null draws all (see modelOrder).
function drawModel(L, cam, part) {
  const model = world3(L.node);
  for (const m of L.model) {
    if (part != null && blendedPart(m) !== part) continue;
    if (cam.depth && m.depthTest) gl.enable(gl.DEPTH_TEST); else gl.disable(gl.DEPTH_TEST);
    gl.depthMask(cam.depth && m.depthWrite);
    if (m.cull === "nocull") gl.disable(gl.CULL_FACE); else { gl.enable(gl.CULL_FACE); gl.cullFace(gl.BACK); gl.frontFace(cam.front || FRONT_FACE); }
    draw(m.mat, cam.rt || screen.rt, {
      mvp: mat4mul(cam.vp, model), model, vp: cam.vp, eye: cam.eye, tex: modelTextures(m.mat), over: cam.over,
      color4: [L.node.color[0], L.node.color[1], L.node.color[2], L.node.alpha],
      drawCall: () => { gl.bindVertexArray(m.vao); drawMesh(m); gl.bindVertexArray(null); },
    });
  }
  gl.disable(gl.DEPTH_TEST);
  gl.disable(gl.CULL_FACE);
  gl.depthMask(true);
}
