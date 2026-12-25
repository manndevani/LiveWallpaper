'use strict';
// 3D models, puppets, the 3D camera and lights for the scene player. Loaded after particles.js and
// before player.js, whose state it uses at run time (gl, material, draw, getFile, getJson, val, vec,
// num, missing, report, ATTRIBS).
//
// A model file (.mdl), read in the order Wallpaper Engine's own reader takes it (wallpaper64.exe
// 0x140261880; FINDINGS.md "Wallpaper Engine 3D models" and "Puppets"):
//   "MDLV" and 4 version digits, a zero byte, then three 32-bit numbers: the vertex parts (flags), the
//   number of skins (material sets, usually 1) and the mesh count.
//   Each mesh: one material path per skin; from version 4 a 32-bit word (and one more if its bit 2 is
//   set); from version 17 the mesh's bounding box (6 floats); from version 15 the mesh's own vertex
//   parts; the vertex data and then the 16-bit triangle indices, each after its size in bytes. Version
//   21 adds two optional blocks after the indices (a byte saying whether each is there) and version 23
//   a count of morph targets.
//   From version 13, tagged sections follow ("MDLS0001", ...), each starting with the file offset where
//   it ends; an empty tag ends the list. MDLS holds the skeleton and MDLA the animations.

// The vertex parts, in the order a vertex holds them, with their size in bytes: Wallpaper Engine's
// own table (masks at 0x140484A20, sizes at 0x1404849B0). Parts the player gives to shaders name
// their attribute and element count; the others are stepped over.
const VERTEX_PARTS = [
  [1, 12, 'a_Position', 3], [0x10000, 16, 'a_PositionVec4', 4], [0x2000000, 12], [2, 12, 'a_Normal', 3], [4, 16, 'a_Tangent4', 4],
  [0x800000, 16, 'a_BlendIndices', 4], [0x1000000, 16, 'a_BlendWeights', 4], [8, 8, 'a_TexCoord', 2], [0x10, 12],
  [0x20, 16, 'a_TexCoordVec4', 4], [0x40, 8], [0x80, 12], [0x100, 16], [0x200, 8], [0x400, 12], [0x800, 16],
  [0x1000, 8], [0x2000, 12], [0x4000, 16], [0x20000, 8], [0x40000, 12], [0x80000, 16], [0x100000, 8],
  [0x200000, 12], [0x400000, 16], [0x8000, 16]];
const vertexStride = flags => VERTEX_PARTS.reduce((s, [bit, bytes]) => s + (flags & bit ? bytes : 0), 0);

// Reads little-endian values from a file; past the end it gives zeros and empty strings, as WE's does.
function fileReader(buf) {
  const u8 = new Uint8Array(buf.buffer || buf, buf.byteOffset || 0, buf.byteLength);
  const dv = new DataView(u8.buffer, u8.byteOffset, u8.byteLength);
  const none = () => { r.p = u8.length; return 0; };     // so that a list with a made-up length ends
  const r = {
    p: 0, length: u8.length,
    u8: () => r.p + 1 <= u8.length ? u8[r.p++] : none(),
    u16: () => { if (r.p + 2 > u8.length) return none(); const v = dv.getUint16(r.p, true); r.p += 2; return v; },
    u32: () => { if (r.p + 4 > u8.length) return none(); const v = dv.getUint32(r.p, true); r.p += 4; return v; },
    f32: () => { if (r.p + 4 > u8.length) return none(); const v = dv.getFloat32(r.p, true); r.p += 4; return v; },
    str: () => {
      let e = u8.indexOf(0, r.p); if (e < 0) e = u8.length;
      const s = new TextDecoder().decode(u8.subarray(r.p, e)); r.p = e + 1; return s;
    },
    blob: () => {                                       // a 32-bit size in bytes, then the bytes
      const n = r.u32();
      if (r.p + n > u8.length) { r.p = u8.length; return new Uint8Array(0); }
      const b = u8.slice(r.p, r.p + n); r.p += n; return b;
    },
    skip: n => { r.p = Math.min(u8.length, r.p + n); },
  };
  return r;
}
const asFloats = b => new Float32Array(b.buffer, b.byteOffset, b.byteLength >> 2);

function readMdl(buf) {
  const r = fileReader(buf), magic = r.str();
  if (!/^MDLV\d{4}$/.test(magic)) throw new Error('not a model file');
  const version = +magic.slice(4), flags = r.u32(), skins = r.u32(), count = r.u32();
  const meshes = [];
  for (let i = 0; i < count && r.p < r.length; i++) {
    const materials = [];
    for (let k = 0; k < skins && r.p < r.length; k++) materials.push(r.str());
    const word = version >= 4 ? r.u32() : 0;            // the mesh's word: bit 2 adds one more; its blend shapes read 0x400, 0x1000, 0x2000
    if (word & 2) r.u32();
    if (version >= 17) r.skip(24);                     // bounding box
    const mflags = version >= 15 ? r.u32() : flags;
    // More than 65,536 vertices: the indices are 32-bit (2854680269's angel has 605,689; read as 16-bit it
    // was a few broken triangles). Checked: read so, the largest index is exactly the last vertex.
    const verts = r.blob(), ib = r.blob();
    const idx = verts.length / vertexStride(mflags) > 65536 ? new Uint32Array(ib.buffer) : new Uint16Array(ib.buffer);
    if (version >= 21) {
      if (r.u8()) { r.u32(); r.blob(); }
      if (r.u8()) r.blob();
    }
    if (version >= 23 && r.u32()) throw new Error('model with morph targets');
    if (mflags & ~VERTEX_PARTS.reduce((s, [bit, , name]) => s | (name ? bit : 0), 0)) missing('model vertex parts ' + mflags.toString(16));
    meshes.push({ materials, word, flags: mflags, stride: vertexStride(mflags), verts, idx });
  }
  const mdl = { version, flags, meshes, skeleton: null, animations: [] };
  if (version >= 13) {
    for (let tag = r.str(); tag; tag = r.str()) {
      const kind = tag.slice(0, 4), v = +tag.slice(4) || 0, end = Math.min(r.u32(), r.length);
      if (end <= r.p) break;                          // a damaged file: never go back
      if (kind === 'MDLS') mdl.skeleton = readSkeleton(r, v);
      else if (kind === 'MDLA' && mdl.skeleton) mdl.animations = readAnimations(r, v, mdl);
      else if (kind === 'MDMP') { mdl.morphs = readMorphs(r, mdl); if (r.p !== end) missing('puppet blend shapes not read to the end of their section'); }
      r.p = end;                                       // WE goes on from the section's end too
    }
  }
  return mdl;
}

// MDLS (0x1402624AF): the bone count (at most 128), then each bone: name, a 32-bit word, its parent's
// index (all ones for none), its rest transform (a 64-byte, column-major 4×4, relative to the parent;
// checked in WE with a three-bone chain) and a JSON string of the bone's settings (WE's reader
// 0x1402BF310; the IK ones are read here, see puppetIk). From version 2: attachments (a 16-bit count;
// each a name, the bone it serves, its kind and a 64-byte transform in the model's space: kind 0 is an
// IK goal, 1 the point an IK limb bends toward), an optional block of transforms, then the
// morph-target entries, which the animations' version 2 block follows in count.
function readSkeleton(r, v) {
  const n = Math.min(r.u32(), 128), bones = [];
  for (let i = 0; i < n; i++) {
    const name = r.str(); r.u32();
    const parent = r.u32(), m = asFloats(r.blob());
    let opt = null;
    try { opt = JSON.parse(r.str()); } catch (e) { opt = null; }
    bones.push({ name, parent: parent < i ? parent : -1, rest: m.length === 16 ? new Float32Array(m) : new Float32Array(IDENTITY), ik: boneIk(opt), limit: boneLimit(opt) });
  }
  let attachments = 0, morphs = 0; const points = [];
  if (v >= 2) {
    attachments = r.u16();
    for (let i = 0; i < attachments; i++) {
      const name = r.str(), bone = r.u32(), kind = r.u32(), m = new Float32Array(16);
      for (let k = 0; k < 16; k++) m[k] = r.f32();
      points.push({ name, bone, kind, rest: m });
    }
    // The optional block: one 64-byte transform a bone (then one an attachment). When it is there,
    // additive animation layers measure from it instead of the rest transform (FINDINGS.md
    // "Additive puppet animation layers": 0x14025FDB0 picks it, 0x140263DF0 fills the reference).
    if (r.u8()) for (let i = 0; i < n + attachments; i++) {
      const m = new Float32Array(16);
      for (let k = 0; k < 16; k++) m[k] = r.f32();
      if (i < n) bones[i].ref = m;
    }
    morphs = r.u32();
    for (let i = 0; i < morphs && r.p < r.length; i++) { r.u32(); r.u32(); r.u32(); if (v >= 4 && r.u32() & 2) r.skip(8); }
  }
  return { bones, attachments, morphs, points };
}
// A bone's IK settings (WE keeps them as flags at bone +0x68: ik 0x4000, ikr 0x40, ikse 0x80, ikfe
// 0x100, ikce 0x8000; ikd the chain depth, ikrd the distance over which ikr turns the end bone).
function boneIk(o) {
  if (!o || !o.ik) return null;
  return { depth: Math.max(1, +o.ikd || 1), turn: !!o.ikr, turnDist: Math.max(1e-3, +o.ikrd || 1),
    stretch: !!o.ikse, freeEnd: !!o.ikfe };
}
// ikce turn limits (radians), which WE reads for any bone that has ikce, IK end or not (0x1402BFB6A).
// WE's names are ikrminl and ikrmaxl; the ikrmin and ikrmax some files carry are not read.
function boneLimit(o) {
  if (!o || !o.ikce) return null;
  return { min: o.ikrminl != null ? +o.ikrminl : -Math.PI, max: o.ikrmaxl != null ? +o.ikrmaxl : Math.PI };
}

// MDMP (blend shapes; WE's reader at 0x1402BE6FC, FINDINGS.md "Puppet morphs"): per mesh a 16-bit
// target count; when there are targets, the position scale (a float) and the number of morphed
// vertices, then each target: an 8-byte id, a zero-ended name and its position deltas (three signed
// 16-bit fractions a vertex), then by the mesh's word (WE's mesh record +0x18) the normals (0x400, three a vertex),
// one value a vertex that scales the vertex's alpha (0x1000), and a bone rule (0x2000: two words and
// two floats; not drawn yet). A morphed vertex's a_PositionVec4.w is its place in these, from 1.
function readMorphs(r, mdl) {
  const snorm = b => { const a = new Int16Array(b.slice().buffer); return Float32Array.from(a, x => Math.max(x / 32767, -1)); };
  return mdl.meshes.map(m => {
    const n = r.u16();
    if (!n) return null;
    const out = { scale: r.f32(), count: r.u32(), targets: [] };
    for (let i = 0; i < n && r.p < r.length; i++) {
      r.skip(8);
      const t = { name: r.str(), pos: snorm(r.blob()), alpha: null };
      if (m.word & 0x400) r.blob();
      if (m.word & 0x1000) t.alpha = snorm(r.blob());
      if (m.word & 0x2000) { r.skip(16); missing('puppet blend shape bone rule'); }
      out.count = Math.min(out.count, t.pos.length / 3);
      out.targets.push(t);
    }
    return out;
  });
}

// MDLA (0x140263970): the animation count, then each animation: an 8-byte id (the scene's layers name
// it), name, play mode, frames a second, length in frames, a 32-bit word and the track count; each
// track a 32-bit word and its frames, length + 1 of them, each 9 floats: position, angles (radians,
// applied x, then y, then z: 0x140264188) and scale. Later versions add blocks after the tracks,
// stepped over here in WE's order (the attachments' tracks are kept): per attachment and per morph target (2), extra tracks and per-bone
// values (3), per-mesh values (4), six floats (5) and per-bone values again (6). Every animation ends
// with its events.
function readAnimations(r, v, mdl) {
  const count = r.u32(), out = [], { attachments, morphs } = mdl.skeleton;
  const skipTracks = n => { for (let i = 0; i < n && r.p < r.length; i++) { r.u32(); r.blob(); } };
  for (let a = 0; a < count && r.p < r.length; a++) {
    const lo = r.u32(), hi = r.u32();
    const anim = { id: hi * 4294967296 + lo, name: r.str(), mode: r.str(), fps: r.f32(), length: r.u32(), tracks: [] };
    const flags = r.u32(), tracks = r.u32();
    for (let i = 0; i < tracks && r.p < r.length; i++) { r.u32(); anim.tracks.push(new Float32Array(asFloats(r.blob()))); }
    if (v >= 2) {   // the attachments' tracks (the same 9 floats a frame, in the model's space), then the morphs'
      anim.points = [];
      for (let i = 0; i < attachments; i++) { r.u32(); anim.points.push(new Float32Array(asFloats(r.blob()))); }
      skipTracks(morphs);
    }
    if (v >= 3) { skipTracks(r.u32()); if (r.u8()) skipTracks(tracks); }
    if (v >= 4 && r.u8()) {
      // Per mesh, its blend shapes' weights: the position scale, then a weight a frame for each target.
      anim.morphs = mdl.meshes.map(() => {
        if (!(r.u32() & 1)) return null;
        const scale = r.f32(), k = r.u16(), w = new Map();
        for (let i = 0; i < k; i++) { const t = r.u16(); w.set(t, new Float32Array(asFloats(r.blob()))); }
        return { scale, w };
      });
    }
    if (v >= 5) r.skip(24);
    if (v >= 6 && r.u8()) skipTracks(tracks);
    if (flags & 1) { missing('puppet animation with flag 1'); break; }   // a block not read yet (0x140264FD6)
    // Then, in every version, its events (0x14026536D): a count, then a frame time and a name each.
    anim.events = [];
    for (let i = r.u32(); i > 0 && r.p < r.length; i--) anim.events.push({ time: r.f32(), name: r.str() });
    out.push(anim);
  }
  return out;
}

// One vertex array per mesh, with each part on the attribute its shaders read it from.
function meshArrays(mesh) {
  const { flags, stride } = mesh;
  const vao = gl.createVertexArray(), vbo = gl.createBuffer(), ibo = gl.createBuffer();
  gl.bindVertexArray(vao);
  gl.bindBuffer(gl.ARRAY_BUFFER, vbo);
  gl.bufferData(gl.ARRAY_BUFFER, mesh.verts, gl.STATIC_DRAW);
  gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, ibo);
  gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, mesh.idx, gl.STATIC_DRAW);
  const put = (name, n, off) => {
    const loc = ATTRIBS.indexOf(name);
    gl.enableVertexAttribArray(loc);
    if (name === 'a_BlendIndices') gl.vertexAttribIPointer(loc, n, gl.UNSIGNED_INT, stride, off);
    else gl.vertexAttribPointer(loc, n, gl.FLOAT, false, stride, off);
  };
  let off = 0, uv = false;
  for (const [bit, bytes, name, n] of VERTEX_PARTS) {
    if (!(flags & bit)) continue;
    // Shaders read the first texture position from a_TexCoord, and both (light-mapped ones) from
    // a_TexCoordVec4.
    if (bit === 8) { put('a_TexCoord', 2, off); put('a_TexCoordVec4', 2, off); uv = true; }
    else if (bit === 0x20) { if (!uv) put('a_TexCoord', 2, off); put('a_TexCoordVec4', 4, off); }
    else if (name) put(name, n, off);
    off += bytes;
  }
  gl.bindVertexArray(null);
  return { vao, count: mesh.idx.length, type: mesh.idx.BYTES_PER_ELEMENT === 4 ? gl.UNSIGNED_INT : gl.UNSIGNED_SHORT, buffers: [vbo, ibo] };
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
      mat, ...meshArrays(m),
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
  for (const m of mdl.meshes) {
    if (!(m.flags & 1)) continue;
    const f = new DataView(m.verts.buffer, m.verts.byteOffset, m.verts.byteLength);
    for (let p = 0; p + 12 <= m.verts.byteLength; p += m.stride)
      for (let i = 0; i < 3; i++) { const v = f.getFloat32(p + i * 4, true); if (v < lo[i]) lo[i] = v; if (v > hi[i]) hi[i] = v; }
  }
  return lo[0] <= hi[0] ? [lo, hi] : null;
}

// ---- puppets ------------------------------------------------------------------------------------
// An image layer whose model names a "puppet" file is drawn as that file's mesh, its vertices moved by
// the skeleton's bones (FINDINGS.md "Puppets"). The mesh is in the layer's own units, centred on it.

async function loadPuppet(path, name) {
  const b = await getFile(path);
  if (!b) { report.skipped.push(name + ': puppet ' + path); return null; }
  let mdl;
  try { mdl = readMdl(b); } catch (e) { report.skipped.push(name + ': puppet ' + e.message); return null; }
  const mesh = mdl.meshes[0];
  if (!mesh) { report.skipped.push(name + ': puppet without a mesh'); return null; }
  if (mdl.meshes.length > 1) missing('puppet with several meshes');
  // A puppet file with a mesh but no skeleton (3711598323's back15): the mesh is drawn as it is, with
  // no bones (the layer's shader then compiles without SKINNING).
  const bones = mdl.skeleton ? mdl.skeleton.bones : [], restWorld = [];
  bones.forEach((bn, i) => { restWorld[i] = bn.parent >= 0 ? mat4mul(restWorld[bn.parent], bn.rest) : bn.rest; });
  const points = mdl.skeleton ? mdl.skeleton.points : [];
  return {
    ik: puppetIkChains(bones, points, restWorld), points, pointRest: points.map(p => matrixPose(p.rest)),
    locals: bones.map(() => new Float32Array(16)),
    ...meshArrays(mesh), bones, anims: mdl.animations, morph: puppetMorphData(mesh, mdl.morphs && mdl.morphs[0]),
    unrest: restWorld.map(invert4),                       // undoes each bone's rest place in the layer
    world: bones.map(() => new Float32Array(16)), local: new Float32Array(16),
    out: new Float32Array(12 * bones.length),             // g_Bones: 3 rows by 4 columns a bone
    pose: new Float32Array(10), one: new Float32Array(10),
    restPose: bones.map(bn => matrixPose(bn.rest)),
    addRef: bones.map(bn => matrixPose(bn.ref || bn.rest)),   // what additive layers measure from
  };
}
// A transform (column-major 4×4, no shear) as position, rotation quaternion (w x y z) and scale.
function matrixPose(m) {
  const sx = Math.hypot(m[0], m[1], m[2]) || 1, sy = Math.hypot(m[4], m[5], m[6]) || 1, sz = Math.hypot(m[8], m[9], m[10]) || 1;
  const a = m[0] / sx, b = m[5] / sy, c = m[10] / sz, o = new Float32Array(10);
  o[0] = m[12]; o[1] = m[13]; o[2] = m[14]; o[7] = sx; o[8] = sy; o[9] = sz;
  const r = (i, s) => m[i] / s;                        // rotation entry, column-major
  const tr = a + b + c;
  if (tr > 0) { const s = Math.sqrt(tr + 1) * 2; o[3] = s / 4; o[4] = (r(6, sy) - r(9, sz)) / s; o[5] = (r(8, sz) - r(2, sx)) / s; o[6] = (r(1, sx) - r(4, sy)) / s; }
  else if (a > b && a > c) { const s = Math.sqrt(1 + a - b - c) * 2; o[3] = (r(6, sy) - r(9, sz)) / s; o[4] = s / 4; o[5] = (r(4, sy) + r(1, sx)) / s; o[6] = (r(8, sz) + r(2, sx)) / s; }
  else if (b > c) { const s = Math.sqrt(1 + b - a - c) * 2; o[3] = (r(8, sz) - r(2, sx)) / s; o[4] = (r(4, sy) + r(1, sx)) / s; o[5] = s / 4; o[6] = (r(9, sz) + r(6, sy)) / s; }
  else { const s = Math.sqrt(1 + c - a - b) * 2; o[3] = (r(1, sx) - r(4, sy)) / s; o[4] = (r(8, sz) + r(2, sx)) / s; o[5] = (r(9, sz) + r(6, sy)) / s; o[6] = s / 4; }
  return o;
}

// A bone's frame as position, rotation (a quaternion w x y z) and scale, from its 9 stored floats.
// The angles turn x, then y, then z (WE builds the same quaternion when it loads: 0x140264188).
function framePose(tr, k, o) {
  const p = k * 9, hx = tr[p + 3] / 2, hy = tr[p + 4] / 2, hz = tr[p + 5] / 2;
  const cx = Math.cos(hx), sx = Math.sin(hx), cy = Math.cos(hy), sy = Math.sin(hy), cz = Math.cos(hz), sz = Math.sin(hz);
  o[0] = tr[p]; o[1] = tr[p + 1]; o[2] = tr[p + 2];
  o[3] = cx * cy * cz + sx * sy * sz; o[4] = sx * cy * cz - cx * sy * sz;
  o[5] = cx * sy * cz + sx * cy * sz; o[6] = cx * cy * sz - sx * sy * cz;
  o[7] = tr[p + 6]; o[8] = tr[p + 7]; o[9] = tr[p + 8];
  return o;
}
const poseA = new Float32Array(10), poseB = new Float32Array(10);
// The pose of track tr at frame position f (a fraction between two stored frames). Rotations are
// blended straight and then rescaled to unit length, not along the sphere: measured in WE on a part
// turning 2 radians between frames (sh_pupt, FINDINGS.md "Puppets").
function trackPose(tr, f, o) {
  const last = tr.length / 9 - 1, a = Math.max(0, Math.min(last, Math.floor(f))), b = Math.min(last, a + 1), w = f - a;
  framePose(tr, a, poseA); framePose(tr, b, poseB);
  for (const i of [0, 1, 2, 7, 8, 9]) o[i] = poseA[i] + (poseB[i] - poseA[i]) * w;
  // the shorter way round (usual practice; not yet checked in WE, as no test turns more than half a circle)
  const s = poseA[3] * poseB[3] + poseA[4] * poseB[4] + poseA[5] * poseB[5] + poseA[6] * poseB[6] < 0 ? -1 : 1;
  for (let i = 3; i < 7; i++) o[i] = poseA[i] * (1 - w) + poseB[i] * w * s;
  const l = Math.hypot(o[3], o[4], o[5], o[6]) || 1;
  for (let i = 3; i < 7; i++) o[i] /= l;
  return o;
}
// Where an animation is, in frames, after t seconds: loops wrap, "mirror" goes back and forth and
// "single" stops on its last frame (all three checked in WE 2.9, FINDINGS.md "Puppets").
// An animation layer's own clock, in seconds of its animation: scripts play, pause, stop and move it
// (scripts.js animationLayerApi); otherwise it runs from when the layer was made, at its rate.
// A puppet's blend shapes for genericimage4's MORPHING path (its texture path, the one WebGL can
// take): g_Texture5 holds every target's deltas, one texel a morphed vertex (xyz and the alpha factor),
// targets one after another; the shader reads texel a_PositionVec4.w + g_MorphOffsets[target] and adds
// delta × g_MorphWeights[target], all times g_MorphPositionScale.
function puppetMorphData(mesh, mp) {
  if (!mp || !mp.targets.length || !(mesh.flags & 0x10000)) return null;
  const n = Math.min(mp.targets.length, 16), total = n * mp.count, side = Math.max(1, Math.ceil(Math.sqrt(total)));
  const data = new Float32Array(side * side * 4);
  for (let t = 0; t < n; t++) {
    const T = mp.targets[t];
    for (let i = 0; i < mp.count; i++) {
      const o = (t * mp.count + i) * 4;
      data[o] = T.pos[i * 3]; data[o + 1] = T.pos[i * 3 + 1]; data[o + 2] = T.pos[i * 3 + 2];
      data[o + 3] = T.alpha ? T.alpha[i] : 1;
    }
  }
  if (mp.targets.length > 16) missing('puppet with more than 16 blend shapes');
  const tex = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, tex);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA32F, side, side, 0, gl.RGBA, gl.FLOAT, data);
  for (const k of [gl.TEXTURE_MIN_FILTER, gl.TEXTURE_MAG_FILTER]) gl.texParameteri(gl.TEXTURE_2D, k, gl.NEAREST);
  for (const k of [gl.TEXTURE_WRAP_S, gl.TEXTURE_WRAP_T]) gl.texParameteri(gl.TEXTURE_2D, k, gl.CLAMP_TO_EDGE);
  gl.bindTexture(gl.TEXTURE_2D, null);
  // a_PositionVec4.w counts from 1, so each target's offset is one less than its first texel.
  // WE's two layouts (base/morph_vertex_v1.h): from SHADERVERSION 70, arrays of 16 with the count and
  // scale in their own uniforms; before it, arrays of 12 whose slot 0 holds the count (offsets) and the
  // scale (weights), targets from slot 1. drawPuppet picks by what the compiled shader declares.
  const first = t => t * mp.count - 1;
  return { n, scale: mp.scale, first,
    tex: { tex, res: [side, side, side, side], mips: 1 } };
}
// The targets' weights at scene time t. A layer's animation gives a weight a frame for each target
// (linear between frames); a layer moves the weight toward its own by its blend, as the bones do,
// and an additive layer adds its weight times its blend. Only one layer with blend shapes has been
// checked in WE (3491889918's blink), so how several layers mix is not measured yet.
function puppetMorphWeights(P, layers, t, w, at) {
  const M = P.morph;
  w.fill(0);
  for (const l of layers) {
    const mm = l.visible && l.anim && l.anim.morphs && l.anim.morphs[0], b = Math.min(1, Math.max(0, l.blend));
    if (!mm || b <= 0) continue;
    const f = animFrame(l.anim, layerSeconds(l, t)), i0 = Math.floor(f), k = f - i0;
    for (const [target, track] of mm.w) {
      if (target >= M.n || !track.length) continue;
      const a = track[Math.min(i0, track.length - 1)], c = track[Math.min(i0 + 1, track.length - 1)], v = a + (c - a) * k;
      const i = at + target;
      w[i] = l.additive ? w[i] + v * b : w[i] + (v - w[i]) * b;
    }
  }
  return w;
}

function layerSeconds(l, t) {
  return l.paused != null ? l.paused : (l.at || 0) + (t - (l.start || 0)) * l.rate;
}
function moveLayer(l, s) { if (l.paused != null) l.paused = s; else { l.at = s; l.start = time; } }
// It goes on from where it is, faster, slower or not at all: WE adds up the time gone by times the rate
// (0x1403168D0, the clock at 0x14029E100).
function setLayerRate(l, rate) {
  const s = layerSeconds(l, time);
  l.rate = rate;
  moveLayer(l, s);
}
function animFrame(anim, t) {
  const n = anim.length, f = Math.max(0, t * anim.fps);
  if (n <= 0) return 0;
  if (anim.mode === 'single') return Math.min(f, n);
  if (anim.mode === 'mirror') { const g = f % (2 * n); return g > n ? 2 * n - g : g; }
  return f % n;
}
// Position, rotation and scale as a column-major 4×4.
function poseMatrix(q, o) {
  const w = q[3], x = q[4], y = q[5], z = q[6];
  o[0] = (1 - 2 * (y * y + z * z)) * q[7]; o[1] = 2 * (x * y + z * w) * q[7]; o[2] = 2 * (x * z - y * w) * q[7]; o[3] = 0;
  o[4] = 2 * (x * y - z * w) * q[8]; o[5] = (1 - 2 * (x * x + z * z)) * q[8]; o[6] = 2 * (y * z + x * w) * q[8]; o[7] = 0;
  o[8] = 2 * (x * z + y * w) * q[9]; o[9] = 2 * (y * z - x * w) * q[9]; o[10] = (1 - 2 * (x * x + y * y)) * q[9]; o[11] = 0;
  o[12] = q[0]; o[13] = q[1]; o[14] = q[2]; o[15] = 1;
  return o;
}
// The bones' matrices for the shaders' g_Bones at scene time t: each bone's animated place in the
// layer (its parent's times its own) times the inverse of its rest place.
// Animation layers, measured in Wallpaper Engine (FINDINGS.md "Puppets"): the pose starts at the rest
// pose and each visible layer, in the file's order, moves it toward its own pose by its blend
// (0..1), so later layers win. Blends 1 then 0.5 give half of each; 0.6 then 0.5 give 0.3, 0.5 and
// 0.2 of the rest pose. Each step is an nlerp (normalised after every layer: 0.016 against 0.88
// for normalising once at the end).
function blendPose(sum, q, w) {
  const s = sum[3] * q[3] + sum[4] * q[4] + sum[5] * q[5] + sum[6] * q[6] < 0 ? -w : w;
  for (const k of [0, 1, 2, 7, 8, 9]) sum[k] += (q[k] - sum[k]) * w;
  for (let k = 3; k < 7; k++) sum[k] = sum[k] * (1 - w) + q[k] * s;
  const n = Math.hypot(sum[3], sum[4], sum[5], sum[6]) || 1;
  for (let k = 3; k < 7; k++) sum[k] /= n;
}
function qmul(a, b, o) {   // w, x, y, z at 0..3 of a and b
  const w = a[0] * b[0] - a[1] * b[1] - a[2] * b[2] - a[3] * b[3], x = a[0] * b[1] + a[1] * b[0] + a[2] * b[3] - a[3] * b[2];
  const y = a[0] * b[2] - a[1] * b[3] + a[2] * b[0] + a[3] * b[1], z = a[0] * b[3] + a[1] * b[2] - a[2] * b[1] + a[3] * b[0];
  o[0] = w; o[1] = x; o[2] = y; o[3] = z; return o;
}
// An additive layer (FINDINGS.md "Puppets"): its change from a reference pose, times its blend, is
// added on top of the pose so far. Positions and scales add; the turn from the reference to now is
// mixed with no turn by the blend and then applied. Wallpaper Engine's posing (0x14026489D) takes
// another path for layers with flag 2 ("additive"); the first layer that poses a bone is mixed in
// as usual, since the reference there is the pose being written. The reference is a fixed pose per
// bone, filled once (0x140263DF0): the skeleton's optional transform block when the file has one,
// else the rest transform (0x14025FDB0). Checked on 3001969809 (has the block), 3521337568 and
// 3078285611 (FINDINGS.md "Additive puppet animation layers").
const addD = [0, 0, 0, 0], addC = [0, 0, 0, 0], addO = [0, 0, 0, 0];
function addPose(sum, q, ref, w) {
  for (const k of [0, 1, 2, 7, 8, 9]) sum[k] += (q[k] - ref[k]) * w;
  addC[0] = ref[3]; addC[1] = -ref[4]; addC[2] = -ref[5]; addC[3] = -ref[6];
  addO[0] = q[3]; addO[1] = q[4]; addO[2] = q[5]; addO[3] = q[6];
  const d = qmul(addC, addO, addD);
  if (d[0] < 0) for (let k = 0; k < 4; k++) d[k] = -d[k];
  d[0] = 1 - w + d[0] * w; for (let k = 1; k < 4; k++) d[k] *= w;
  const n = Math.hypot(d[0], d[1], d[2], d[3]) || 1; for (let k = 0; k < 4; k++) d[k] /= n;
  addC[0] = sum[3]; addC[1] = sum[4]; addC[2] = sum[5]; addC[3] = sum[6];
  qmul(addC, d, addO);
  for (let k = 0; k < 4; k++) sum[3 + k] = addO[k];
}
function puppetBones(P, layers, t) {
  const sum = P.pose, one = P.one;
  P.bones.forEach((bn, i) => {
    sum.set(P.restPose[i]);
    let any = false;
    for (const l of layers) {
      const tr = l.visible && l.anim && l.anim.tracks[i], w = Math.min(1, Math.max(0, l.blend));
      if (!(tr && tr.length >= 9) || w <= 0) continue;
      const q = trackPose(tr, animFrame(l.anim, layerSeconds(l, t)), one);
      if (any && l.additive) addPose(sum, q, P.addRef[i], w); else blendPose(sum, q, w);
      any = true;
    }
    const local = P.locals[i];
    local.set(any ? poseMatrix(sum, P.local) : bn.rest);
    P.world[i].set(bn.parent >= 0 ? mat4mul(P.world[bn.parent], local) : local);
  });
  if (P.ik.length) puppetIk(P, layers, t);
  P.bones.forEach((bn, i) => {
    const s = mat4mul(P.world[i], P.unrest[i]);
    for (let c = 0; c < 4; c++) for (let r = 0; r < 3; r++) P.out[i * 12 + c * 3 + r] = s[c * 4 + r];
  });
  return P.out;
}

// ---- puppet IK ----------------------------------------------------------------------------------
// Wallpaper Engine's solver (0x14031BF90, its distance pass 0x140318790; FINDINGS.md "Puppet IK"),
// run on the posed bones' places in the model. A bone marked "ik" ends a chain of itself and its
// ikd parents; the attachment of kind 0 that names it is the goal, kind 1 the point the limb bends
// toward. Up to 10 rounds: the end bone is put on the goal and the joints are walked back to the root,
// each kept its bone's length from the next, bent within the plane of the goal and the bend point;
// then the root goes back (when it has a parent) and the joints are walked out again, until the end is
// within 0.1 of the goal. Each chain bone then turns, the shortest way, to point at its child's new
// place; the end bone takes the goal's own turn (with ikr: toward pointing at the goal when the goal
// is more than 1 unit away, fully at ikrd past that). Bones below the chain follow their parents.
function puppetIkChains(bones, points, restWorld) {
  const out = [];
  bones.forEach((bn, e) => {
    if (!bn.ik) return;
    const chain = [e];
    for (let k = 0, b = bn.parent; k < bn.ik.depth && b >= 0; k++, b = bones[b].parent) chain.unshift(b);
    if (chain.length < 2) return;
    const at = i => [restWorld[i][12], restWorld[i][13], restWorld[i][14]];
    const len = chain.map((b, k) => k ? Math.hypot(...sub3(at(b), at(chain[k - 1]))) : 0);
    if (bn.ik.stretch) missing('puppet IK stretching (ikse)');
    out.push({ end: e, chain, len, total: len.reduce((a, b) => a + b, 0), opt: bn.ik,
      goal: points.findIndex(p => p.bone === e && p.kind === 0), pole: points.findIndex(p => p.bone === e && p.kind === 1) });
  });
  return out;
}
// An attachment's place for the playing layers, blended as the bones are (puppetBones).
function puppetPoint(P, layers, t, j) {
  const sum = P.pose, one = P.one;
  sum.set(P.pointRest[j]);
  let any = false;
  for (const l of layers) {
    const tr = l.visible && l.anim && l.anim.points && l.anim.points[j], w = Math.min(1, Math.max(0, l.blend));
    if (!(tr && tr.length >= 9) || w <= 0) continue;
    blendPose(sum, trackPose(tr, animFrame(l.anim, layerSeconds(l, t)), one), w);
    any = true;
  }
  return any ? poseMatrix(sum, new Float32Array(16)) : P.points[j].rest;
}
const scale3 = (a, k) => [a[0] * k, a[1] * k, a[2] * k], add3 = (a, b) => [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
const len3 = a => Math.hypot(a[0], a[1], a[2]);
// The shortest turn from direction a to b (both unit), as a quaternion w x y z (WE: none above
// 0.9999999, half a turn about a perpendicular below -0.9999999).
function arcQuat(a, b) {
  const d = dot3(a, b);
  if (d >= 0.9999999) return [1, 0, 0, 0];
  if (d < -0.9999999) { let ax = cross3([1, 0, 0], a); if (dot3(ax, ax) < 1.192093e-7) ax = cross3([0, 1, 0], a); ax = norm3(ax); return [0, ax[0], ax[1], ax[2]]; }
  const s = Math.sqrt(2 + 2 * d), c = cross3(a, b);
  return [s / 2, c[0] / s, c[1] / s, c[2] / s];
}
// Matrix m's 3×3 part turned by quaternion q (in the model's space), its place kept.
function turnMatrix(m, q, at) {
  const o = poseMatrix([0, 0, 0, q[0], q[1], q[2], q[3], 1, 1, 1], new Float32Array(16));
  const r = mat4mul(o, m); r[12] = at[0]; r[13] = at[1]; r[14] = at[2];
  return r;
}
// ikce (0x140318300): the turn from a bone's parent direction (parent to bone) to direction d (bone
// to its child) is kept within the bone's ikrminl..ikrmaxl, in the model's x-y plane; d is turned back
// to the nearer limit.
function ikLimit(bone, at, parentAt, d) {
  const pd = sub3(at, parentAt), l = Math.hypot(pd[0], pd[1]);
  if (!bone.limit || !l) return d;
  const a = Math.atan2(pd[0] * d[1] - pd[1] * d[0], pd[0] * d[0] + pd[1] * d[1]);
  let c = a < bone.limit.min ? bone.limit.min - a : 0;
  if (a > bone.limit.max) { const c2 = bone.limit.max - a; if (!c || Math.abs(c2) < Math.abs(c)) c = c2; }
  if (!c) return d;
  const cs = Math.cos(c), sn = Math.sin(c);
  return [d[0] * cs - d[1] * sn, d[0] * sn + d[1] * cs, d[2]];
}
function slerpQuat(a, b, t) {
  let d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3], s = 1;
  if (d < 0) { d = -d; s = -1; }
  let wa = 1 - t, wb = t;
  if (d < 0.9995) { const th = Math.acos(d), sn = Math.sin(th); wa = Math.sin((1 - t) * th) / sn; wb = Math.sin(t * th) / sn; }
  const q = a.map((v, k) => v * wa + b[k] * wb * s), n = Math.hypot(...q) || 1;
  return q.map(v => v / n);
}
function puppetIk(P, layers, t) {
  const W = P.world, pos = i => [W[i][12], W[i][13], W[i][14]], changed = new Uint8Array(W.length);
  for (const k of P.ik) {
    const c = k.chain, n = c.length, e = k.end;
    const pre = c.map(i => new Float32Array(W[i])), p = c.map(pos);
    const goalM = k.goal >= 0 ? puppetPoint(P, layers, t, k.goal) : null;
    const goal = goalM ? [goalM[12], goalM[13], goalM[14]] : pos(e);
    const poleM = k.pole >= 0 ? puppetPoint(P, layers, t, k.pole) : null;
    const rootPin = P.bones[c[0]].parent >= 0 ? p[0].slice() : null;
    const at = b => { const j = c.indexOf(b); return j >= 0 ? p[j] : pos(b); };   // a bone's place now
    const limit = (j, d) => { const bn = P.bones[c[j]]; return bn.parent >= 0 ? ikLimit(bn, p[j], at(bn.parent), d) : d; };
    for (let round = 0; round < 10; round++) {
      // toward the goal, from the end
      const dv = sub3(goal, p[0]), dist = len3(dv) || 1, dir = scale3(dv, 1 / dist);
      let pole = [0, 0, 0];
      if (poleM) { const q = sub3([poleM[12], poleM[13], poleM[14]], goal); pole = sub3(q, scale3(dir, dot3(q, dir))); }
      p[n - 1] = goal.slice();
      if (dist < k.total) {
        const nrm = cross3(dir, pole), nn = dot3(nrm, nrm), pp = dot3(pole, pole);
        for (let j = n - 1, acc = 0; j >= 1; j--) {
          let d = sub3(p[j - 1], p[j]);
          if (j >= 2) d = scale3(limit(j - 1, scale3(d, -1 / (len3(d) || 1))), -1);
          if (j === n - 1 || acc + k.len[j] < k.total * 0.5) {
            if (pp > 0.01 && nn > 0) { const u = scale3(nrm, 1 / Math.sqrt(nn)); d = sub3(d, scale3(u, dot3(d, u))); }
            const dp = dot3(pole, d);
            if (dp < 0) d = sub3(d, scale3(pole, 2 * dp));   // WE's own step: the bend point's offset is not made unit length
          }
          p[j - 1] = add3(p[j], scale3(d, k.len[j] / (len3(d) || 1)));
          acc += k.len[j];
        }
      } else for (let j = n - 1; j >= 1; j--) p[j - 1] = sub3(p[j], scale3(dir, k.len[j]));
      // and back out from the root
      if (rootPin) p[0] = rootPin.slice();
      for (let j = 0; j < n - 1; j++) {
        let d = sub3(p[j + 1], p[j]); d = scale3(d, 1 / (len3(d) || 1));
        if (j > 0) d = limit(j, d);
        p[j + 1] = add3(p[j], scale3(d, k.len[j + 1]));
      }
      const miss = sub3(p[n - 1], goal);
      if (!goalM || dot3(miss, miss) <= 0.1) break;
    }
    // each chain bone turns to point at its child's new place
    for (let j = 0; j < n - 1; j++) {
      const from = norm3(sub3([pre[j + 1][12], pre[j + 1][13], pre[j + 1][14]], [pre[j][12], pre[j][13], pre[j][14]]));
      W[c[j]].set(turnMatrix(pre[j], arcQuat(from, norm3(sub3(p[j + 1], p[j]))), p[j]));
      changed[c[j]] = 1;
    }
    // the end bone: the goal's turn (axes made unit length), or its chain parent's
    let endM;
    if (goalM && !k.opt.freeEnd) {
      endM = new Float32Array(16);
      for (let a = 0; a < 3; a++) { const l = Math.hypot(goalM[a * 4], goalM[a * 4 + 1], goalM[a * 4 + 2]) || 1; for (let r = 0; r < 3; r++) endM[a * 4 + r] = goalM[a * 4 + r] / l; }
      endM[15] = 1;
      const away = sub3(goal, p[n - 1]), far = len3(away);
      if (k.opt.turn && far > 1) {
        const f = Math.min(1, (far - 1) / k.opt.turnDist), g = matrixPose(endM), look = arcQuat([1, 0, 0], scale3(away, 1 / far));
        const q = slerpQuat([g[3], g[4], g[5], g[6]], look, f);
        endM = poseMatrix([0, 0, 0, q[0], q[1], q[2], q[3], 1, 1, 1], endM);
      }
    } else endM = new Float32Array(W[c[n - 2]]);
    endM[12] = p[n - 1][0]; endM[13] = p[n - 1][1]; endM[14] = p[n - 1][2];
    W[e].set(endM); changed[e] = 1;
  }
  // bones below the chains follow their (now moved) parents
  P.bones.forEach((bn, i) => {
    if (changed[i] || bn.parent < 0 || !changed[bn.parent]) return;
    W[i].set(mat4mul(W[bn.parent], P.locals[i])); changed[i] = 2;
  });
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
// A camera layer's view (player.js activeCamera): eye at its origin, looking down its -z axis, y up.
function layerCamera(n) {
  const m = world(n).m4, eye = [m[12], m[13], m[14]];
  return { eye, center: [eye[0] - m[8], eye[1] - m[9], eye[2] - m[10]], up: [m[4], m[5], m[6]] };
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
  const cam = activeCamera(), c = cam ? layerCamera(cam) : cameraNow(), shake = cameraShake();
  if (shake) { c.eye = c.eye.map((v, i) => v + shake[i]); c.center = c.center.map((v, i) => v + shake[i]); }
  const view = lookAt(c.eye, c.center, c.up);
  // Vertical fov, clamped as Wallpaper Engine clamps it; its defaults (FINDINGS.md).
  const fov = Math.min(179.9, Math.max(0.1, cam ? cam.fov : num(g.fov, 50)));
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

// A scene needs the reflection target when a model material samples it. Every drawn object is
// reflected unless it says "reflected": false (a missing key counts as true, 0x140184BE0) or it
// carries flag 8 (0x140184BEF), which fits "a material of its own samples the mirror": Tank's floor
// mirrors its tank, which sets nothing (6.8 → 2.2 against WE), and Arsenal's pistols, in the same
// model as the floor that samples it, stay out (0.50 against 0.93 with them).
// Only a slot the compiled shader samples counts: generic2 lists _rt_Reflection as a default slot even
// with its REFLECTION option off (Tank's own parts).
const readsMirror = n => n.L.model.some(mesh => mesh.mat && mesh.mat.prog &&
  mesh.mat.prog.uniforms.some(u => u.unit >= 0 && mesh.mat.units[u.unit] === '_rt_Reflection'));
function needsReflection() {
  return nodes.some(n => n.L && n.L.model && readsMirror(n));
}
const reflected = n => bool(n.o.reflected, true) && !readsMirror(n);

// The reflection pass, before the scene: reflected models are drawn through the mirrored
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
    if (n && reflected(n) && world(n).visible) drawModel(n.L, rc, e.part);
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
        gl.bindVertexArray(m.vao); gl.drawElements(gl.TRIANGLES, m.count, m.type, 0);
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
  // 2.9 (clusterLights): spot and point shadows have their own arrays, indexed in atlas order, and the
  // feature arrays hold only the cascades.
  const projSlots = (clusterLights ? 0 : spotShadows) + 3 * dirShadows, firstProj = { spot: 0, directional: clusterLights ? 0 : spotShadows };
  if (projSlots) { out.g_LFeature_ShadowProjection = new Float32Array(16 * projSlots); out.g_LFeature_ShadowProjectionTransform = new Float32Array(4 * projSlots); }
  if (pointShadows && !clusterLights) { out.g_LFeature_ShadowPointProjection = new Float32Array(4 * pointShadows); out.g_LFeature_ShadowPointProjectionTransform = new Float32Array(4 * pointShadows); }
  const shadowIndex = new Map(), lightShadows = Math.max(1, pointShadows + spotShadows);
  if (clusterLights) {
    out.g_LCluster_Projection = new Float32Array(16 * lightShadows);
    out.g_LCluster_ProjectionTransform = new Float32Array(4 * lightShadows);
    out.g_LCluster_PointProjection = new Float32Array(4 * lightShadows);
  }
  const cluster = clusterLights && { point: [], spot: [], tube: [] };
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
          const j = firstSquare.point + i, [x, y, t] = L.square(j), P = pointShadow(n, x, y, L.s);
          if (clusterLights) {
            out.g_LCluster_PointProjection.set(P.info, j * 4);
            out.g_LCluster_ProjectionTransform.set(t, j * 4);
            shadowIndex.set(n, j);
          } else {
            out.g_LFeature_ShadowPointProjection.set(P.info, i * 4);
            out.g_LFeature_ShadowPointProjectionTransform.set(t, i * 4);
          }
          out.shadowCasters.push(...P.casters);
          return;
        }
        if (kind === 'spot' && clusterLights) {
          const vp = spotShadowMatrix(n), j = firstSquare.spot + i, [x, y, t] = L.square(j), look = vp.slice();
          look[14] += SHADOW_BIAS.spot;
          out.g_LCluster_Projection.set(look, j * 16);
          out.g_LCluster_ProjectionTransform.set(t, j * 4);
          shadowIndex.set(n, j);
          out.shadowCasters.push({ vp, x, y, w: L.s, h: L.s });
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
      const m = world3(n), c = n.color, s = n.intensity, at = i * 4;
      const p = [m[12], m[13], m[14]], x = [m[0], m[1], m[2]], e = num(n.o.exponent, 2);
      const rgb = [c[0] * s, c[1] * s, c[2] * s];
      if (kind === 'directional') { A.Color.set([...rgb, 1], at); A.Direction.set([-x[0], -x[1], -x[2], 0], at); return; }
      if (cluster) cluster[kind].push(clusterLight(n, kind, p, x, rgb, e, m, shadowIndex.get(n)));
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
  if (cluster) {                                            // 2.9: point and spot lights, then tubes
    const list = [...cluster.point, ...cluster.spot].slice(0, CLUSTER_MAX), tubes = cluster.tube.slice(0, CLUSTER_MAX - list.length);
    const all = [...list, ...tubes], arr = () => new Float32Array(4 * CLUSTER_MAX);
    const C = { Origin: arr(), Color: arr(), Direction: arr(), Extra: arr() };
    all.forEach((l, i) => { for (const f in C) C[f].set(l[f], i * 4); });
    for (const f in C) out['g_LCluster_' + f] = C[f];
    out.g_LCluster_Counts = [list.length, tubes.length, 0, 0];
  }
  // The older arrays: four slots, one per "point" light (file order); a hidden light keeps its slot
  // with colour 0 and radius 1 (0x14025D288). Layer lighting (genericimage2) reads the colours
  // premultiplied: colour × intensity × radius², the fourth light's spread over the w parts (0x1400D99B1).
  const pre = new Float32Array(12);
  lightsOf('point').slice(0, 4).forEach((n, k) => {
    const m = world3(n), c = n.color, s = n.intensity, on = world(n).visible;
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

// Wallpaper Engine 2.9 (FINDINGS.md "Lighting in Wallpaper Engine 2.9", read from the generator at
// 0x1402A3000): point and spot lights share one list, tube lights follow it, and directional lights
// keep their own arrays. Its OpenGL build loops over the whole list (Direct3D first picks the lights
// of the pixel's grid cell; the result is the same). Each light is four vec4s:
//   Origin    position, radius            Color  colour × intensity, exponent
//   Direction spot axis, cone scale       Extra  cone offset, flags, shadow index, penumbra
// (a tube's Direction is its far end; a point shadow's face scale goes in Direction.xy). The cone is
// smoothstep(0, 1, cos × scale + offset), so a point light has scale 0 and offset 1. Flags: 1 shadow,
// 2 cookie, 4 spot projection. Directional cascades take g_LFeature_Shadow* from 0, three per light.
// The soft-shadow (PCSS) branches are left out: they need WE's SHADOW_PCSS_ENABLED, which the player
// doesn't set. puppet: the PUPPET_VIRTUAL_DEPTH form, which moves the shadow lookup toward the light.
let clusterLights = false;
const CLUSTER_MAX = 32;                       // LEGACY_CLUSTER_LIGHTS without HLSL (common_pbr_legacy.h)
// One light's four values. p: position, x: the light's x axis, e: exponent, m: its world matrix,
// shadow: its shadow index or undefined.
function clusterLight(n, kind, p, x, rgb, e, m, shadow) {
  const radius = num(n.o.radius, 1), flags = shadow === undefined ? 0 : kind === 'spot' ? 5 : 1;
  const extra = [1, flags, shadow || 0, num(n.o.penumbra, 0)];
  if (kind === 'tube') return { Origin: [...p, radius], Color: [...rgb, e], Direction: [2 * m[0] + m[12], 2 * m[1] + m[13], 2 * m[2] + m[14], 0], Extra: extra };
  if (kind === 'point') {                     // a point shadow's face scale: 1 / tan(half its field of view)
    const f = 1 / Math.tan((POINT_FOV[shadowQuality] || 94) * Math.PI / 360);
    return { Origin: [...p, radius], Color: [...rgb, e], Direction: [f, f, 0, 0], Extra: extra };
  }
  const rad = Math.PI / 180, inner = Math.cos(num(n.o.innercone, 20) * rad), outer = Math.cos(num(n.o.outercone, 30) * rad);
  const scale = 1 / Math.max(inner - outer, 1e-4);
  extra[0] = -outer * scale;
  return { Origin: [...p, radius], Color: [...rgb, e], Direction: [...x, scale], Extra: extra };
}
function clusterLightingSource(slots, puppet) {
  const dirs = slots[3], dirShadows = shadowSlots(slots, 'directional');
  const lightShadows = Math.max(1, shadowSlots(slots, 'spot') + shadowSlots(slots, 'point'));
  const bias = to => puppet ? `ApplyPuppetShadowReceiverBias(shadowPos, ${to}, shadowReceiverBias)` : 'shadowPos';
  let decl = `#ifndef LEGACY_CLUSTER_LIGHTS
uniform vec4 g_LCluster_Origin[${CLUSTER_MAX}];
uniform vec4 g_LCluster_Color[${CLUSTER_MAX}];
uniform vec4 g_LCluster_Direction[${CLUSTER_MAX}];
uniform vec4 g_LCluster_Extra[${CLUSTER_MAX}];
uniform vec4 g_LCluster_Counts;
#endif
uniform mat4 g_LCluster_Projection[${lightShadows}];
uniform vec4 g_LCluster_ProjectionTransform[${lightShadows}];
uniform vec4 g_LCluster_PointProjection[${lightShadows}];
`;
  if (dirs) decl += `uniform vec4 g_LDirectional_Color[${dirs}];
uniform vec4 g_LDirectional_Direction[${dirs}];
`;
  if (dirShadows) decl += `uniform mat4 g_LFeature_ShadowProjection[${3 * dirShadows}];
uniform vec4 g_LFeature_ShadowProjectionTransform[${3 * dirShadows}];
uniform vec4 g_LFeature_ShadowParams[${3 * dirShadows}];
`;
  if (puppet) decl += `vec3 ApplyPuppetShadowReceiverBias(vec3 p, vec3 toLight, float b) { return p + toLight * b; }
`;
  const shadows = slots.slice(4).some(Boolean);
  // Spot and point shadows, by the light's flags.
  const lightShadow = shadows ? `    if ((flags & 1u) != 0u) {
      int p = int(e.z);
      if ((flags & 4u) != 0u) {
        vec3 c = CalculateProjectedCoords(${bias('normalize(o.xyz - shadowPos)')}, g_LCluster_Projection[p]);
        shadow = PerformShadowMapping(c, g_LCluster_ProjectionTransform[p], g_LCluster_PointProjection[p], e.w, noisePos, none, none);
      } else {
        vec4 c = CalculateProjectedCoordsPoint(${bias('normalize(o.xyz - shadowPos)')}, o.xyz, d.xy, g_LCluster_PointProjection[p], g_LCluster_ProjectionTransform[p]);
        shadow = PerformPointShadowMapping(c, g_LCluster_ProjectionTransform[p], g_LCluster_PointProjection[p], e.w, noisePos, none, none);
      }
    }
` : '';
  let directional = '';
  for (let i = 0; i < dirs; i++) {
    const L = `g_LDirectional_Direction[${i}].xyz`;
    if (i < dirShadows) {
      const p = 3 * i;
      directional += `  {
    vec3 at = ${puppet ? `ApplyPuppetShadowReceiverBias(shadowPos, ${L}, shadowReceiverBias)` : 'shadowPos'};
    vec4 c1 = CalculateProjectedCoordsCascades(at, g_LFeature_ShadowProjection[${p}]);
    vec4 c2 = CalculateProjectedCoordsCascades(at, g_LFeature_ShadowProjection[${p + 1}]);
    vec4 c3 = CalculateProjectedCoordsCascades(at, g_LFeature_ShadowProjection[${p + 2}]);
    vec3 c = mix(mix(c1.xyz, c2.xyz, c1.w), c3.xyz, c2.w);
    int k = c2.w >= 0.5 ? ${p + 2} : c1.w >= 0.5 ? ${p + 1} : ${p};
    float shadow = max(c3.w, PerformDirectionalShadowMapping(c, g_LFeature_ShadowProjectionTransform[k], g_LFeature_ShadowParams[k], noisePos, none, none));
    shadow = mix(shadow, 1.0, c2.w * CalculateLastShadowCascadeFade(c3.xy));
    light += ComputePBRLightShadowInfinite(normal, ${L}, viewVector, color, g_LDirectional_Color[${i}].rgb, specularTint, ambient, roughness, metallic, shadow);
  }
`;
    } else directional += `  light += ComputePBRLightShadowInfinite(normal, ${L}, viewVector, color, g_LDirectional_Color[${i}].rgb, specularTint, ambient, roughness, metallic, 1.0);
`;
  }
  return `${decl}vec3 PerformLighting_V1(vec3 worldPos, ${puppet ? 'vec3 inputShadowWorldPos, float shadowReceiverBias, ' : ''}vec3 color, vec3 normal, vec3 viewVector, vec3 specularTint, vec3 ambient, float roughness, float metallic) {
  vec3 light = vec3(0.0), none = vec3(0.0), shadowPos = ${puppet ? 'inputShadowWorldPos' : 'worldPos'};
  vec2 noisePos = gl_FragCoord.xy;
  int lights = int(g_LCluster_Counts.x), tubes = int(g_LCluster_Counts.y);
  for (int k = 0; k < lights; k++) {
    vec4 o = g_LCluster_Origin[k], c = g_LCluster_Color[k], d = g_LCluster_Direction[k], e = g_LCluster_Extra[k];
    vec3 delta = o.xyz - worldPos;
    float cone = smoothstep(0.0, 1.0, -dot(normalize(delta), d.xyz) * d.w + e.x);
    float shadow = 1.0;
    uint flags = uint(e.y);
${lightShadow}    light += ComputePBRLightShadow(normal, delta, viewVector, color, c.rgb * cone, o.w, c.w, specularTint, ambient, roughness, metallic, shadow);
  }
  for (int k = lights; k < lights + tubes; k++) {
    vec4 o = g_LCluster_Origin[k], c = g_LCluster_Color[k];
    light += ComputePBRLightShadow(normal, PointSegmentDelta(worldPos, o.xyz, g_LCluster_Direction[k].xyz), viewVector, color, c.rgb, o.w, c.w, specularTint, ambient, roughness, metallic, 1.0);
  }
${directional}  return light;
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
  if (n > 0) gl.drawElementsInstanced(gl.TRIANGLES, m.count, m.type, 0, n);
  else gl.drawElements(gl.TRIANGLES, m.count, m.type, 0);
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
