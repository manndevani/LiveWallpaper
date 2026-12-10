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
// The slots per kind, from the scene file.
function lightSlots() {
  const c = (scene && val(scene.general.lightconfig)) || {};
  return LIGHT_KINDS.map(k => Math.max(0, Math.min(15, num(c[k], 0) | 0)));
}

function sceneLights() {
  const pos = new Float32Array(12), col = new Float32Array(16);
  for (const n of nodes) {
    if (n.dead || !n.o.light || !world(n).visible) continue;
    if (!/^(point|lpoint|lspot|ltube|ldirectional)$/.test(val(n.o.light))) noteLight(val(n.o.light));
  }
  const out = { g_LightsPosition: pos, g_LightsColorRadius: col };
  const slots = lightSlots();
  LIGHT_KINDS.forEach((kind, k) => {
    const count = slots[k];
    if (!count) return;
    const arr = () => new Float32Array(count * 4), A = { Color: arr(), Origin: arr(), Direction: arr(), Exponent: arr(), OriginA: arr(), OriginB: arr() };
    lightsOf('l' + kind).filter(n => world(n).visible).slice(0, count).forEach((n, i) => {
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
function lightingSource(slots) {
  let decl = '', body = '';
  LIGHT_KINDS.forEach((kind, k) => {
    const count = slots[k], K = kind[0].toUpperCase() + kind.slice(1);
    if (!count) return;
    for (const f of LIGHT_UNIFORMS[kind]) decl += `uniform vec4 g_L${K}_${f}[${count}];
`;
    body += `  for (int i = 0; i < ${count}; i++) {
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
      drawCall: () => { gl.bindVertexArray(m.vao); gl.drawElements(gl.TRIANGLES, m.count, gl.UNSIGNED_SHORT, 0); gl.bindVertexArray(null); },
    });
  }
  gl.disable(gl.DEPTH_TEST);
  gl.disable(gl.CULL_FACE);
  gl.depthMask(true);
}
