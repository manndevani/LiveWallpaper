// Checks the 3D stage's animations (docs/STAGE.md) with models made up here.
//
//   node tools/stage/check.js build\livewall.exe [folder]
//
// For each case it writes a model with an animation, and one that stands still
// in the pose the animation should have at one moment, worked out here in
// plain sums. livewall draws both (-snapshot); the pictures have to be alike.
// A third one, in the pose at the start, has to differ, so that a case can't
// pass by not moving. The looks (Dots, Letters, Pencil, Pixels) are held to the
// same, and have to differ from Studio. Then come damaged files: livewall has to show them or
// refuse them, not crash or hang. More words before livewall.exe are fine
// (node check.js wine livewall.exe ...: the last .exe ends the command).
'use strict';
const fs = require('fs'), path = require('path'), zlib = require('zlib'), os = require('os');
const { spawn } = require('child_process');
const args = process.argv.slice(2);
const last = args.map(a => /\.exe$/i.test(a)).lastIndexOf(true);
if (last < 0) { console.error('usage: node check.js <livewall.exe> [folder]'); process.exit(2); }
const command = args.slice(0, last + 1);
const dir = path.resolve(args[last + 1] || fs.mkdtempSync(path.join(os.tmpdir(), 'stage-')));
fs.mkdirSync(dir, { recursive: true });

// ---- sums (matrices in columns, as glTF has them) ----
const I = [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1];
const mul = (a, b) => I.map((_, n) => [0, 1, 2, 3].reduce((s, k) => s + a[k * 4 + n % 4] * b[(n >> 2) * 4 + k], 0));
const point = (m, p) => [0, 1, 2].map(r => m[r] * p[0] + m[4 + r] * p[1] + m[8 + r] * p[2] + m[12 + r]);
const axis = (a, deg) => { const h = deg * Math.PI / 360, l = Math.hypot(...a); return [...a.map(x => x / l * Math.sin(h)), Math.cos(h)]; };
function trs(t, q, s) {
  const [x, y, z, w] = q;
  return [(1 - 2 * (y * y + z * z)) * s[0], 2 * (x * y + z * w) * s[0], 2 * (x * z - y * w) * s[0], 0,
    2 * (x * y - z * w) * s[1], (1 - 2 * (x * x + z * z)) * s[1], 2 * (y * z + x * w) * s[1], 0,
    2 * (x * z + y * w) * s[2], 2 * (y * z - x * w) * s[2], (1 - 2 * (x * x + y * y)) * s[2], 0, ...t, 1];
}
const place = n => trs(n.translation || [0, 0, 0], n.rotation || [0, 0, 0, 1], n.scale || [1, 1, 1]);
const invMove = t => trs(t.map(x => -x), [0, 0, 0, 1], [1, 1, 1]);

// ---- shapes: triangles, corners not shared, so flat normals can be left to the reader ----
function box(lo, hi) {
  const c = k => [k & 1 ? hi[0] : lo[0], k & 2 ? hi[1] : lo[1], k & 4 ? hi[2] : lo[2]];
  return [[0, 2, 3, 0, 3, 1], [4, 5, 7, 4, 7, 6], [0, 4, 6, 0, 6, 2], [1, 3, 7, 1, 7, 5], [0, 1, 5, 0, 5, 4], [2, 6, 7, 2, 7, 3]]
    .flat().map(c);
}
const arrow = [...box([-0.5, 0, -0.2], [0.5, 0.4, 0.2]), ...box([0.1, 0.4, -0.2], [0.5, 1, 0.1])]; // no two sides alike
const pillar = [0, 1, 2, 3, 4, 5].flatMap(k => box([-0.2, k / 4, -0.2], [0.2, k / 4 + 0.25, 0.2]));
// Specks at the corners of the room it moves in: both pictures then show it from the same place.
const E = 0.002, specks = [-1.6, 1.6].flatMap(x => [0, 3].flatMap(y => [-1.6, 1.6].flatMap(z => box([x - E, y, z - E], [x + E, y + E, z + E]))));
const normals = tri => tri.map((_, i) => {
  const [a, b, c] = tri.slice(i - i % 3, i - i % 3 + 3), u = b.map((x, k) => x - a[k]), v = c.map((x, k) => x - a[k]);
  const n = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]], l = Math.hypot(...n);
  return n.map(x => x / l);
});

const less = (a, b) => a.map((p, i) => p.map((x, k) => x - b[i][k]));
// Shapes the arrow can change into: its top higher, its right side further out, and all of it turned.
const high = arrow.map(p => [p[0], p[1] > 0.5 ? p[1] + 1 : p[1], p[2]]), wide = arrow.map(p => [p[0] > 0.3 ? p[0] + 0.6 : p[0], p[1], p[2]]);
const between = (...much) => arrow.map((p, i) => p.map((x, k) => x + much[0] * (high[i][k] - x) + (much[1] || 0) * (wide[i][k] - x)));

// ---- .glb ----
class Glb {
  constructor() {
    this.bin = [];
    this.at = 0;
    this.j = { asset: { version: '2.0' }, scene: 0, scenes: [{ nodes: [] }], nodes: [], meshes: [], accessors: [], bufferViews: [],
      materials: [{ pbrMetallicRoughness: { baseColorFactor: [0.8, 0.25, 0.1, 1], metallicFactor: 0, roughnessFactor: 0.6 } }] };
  }
  put(rows, type, kind = 5126, normalized) {
    const flat = rows.flat(), Kind = { 5126: Float32Array, 5123: Uint16Array, 5122: Int16Array, 5121: Uint8Array }[kind];
    const b = Buffer.from(Kind.from(flat).buffer), pad = Buffer.alloc(-b.length & 3);
    this.j.bufferViews.push({ buffer: 0, byteOffset: this.at, byteLength: b.length });
    this.bin.push(b, pad);
    this.at += b.length + pad.length;
    return this.j.accessors.push({ bufferView: this.j.bufferViews.length - 1, componentType: kind, count: rows.length, type, ...(normalized && { normalized }) }) - 1;
  }
  mesh(tri, o = {}) {
    const attributes = { POSITION: this.put(tri, 'VEC3') };
    if (!o.plain) attributes.NORMAL = this.put(normals(tri), 'VEC3');
    if (o.bones) attributes.JOINTS_0 = this.put(o.bones, 'VEC4', 5121), attributes.WEIGHTS_0 = this.put(o.weights, 'VEC4');
    const prim = { attributes, material: 0 }, mesh = { primitives: [prim] };
    if (o.clear) prim.material = this.j.materials.push({ alphaMode: 'BLEND', pbrMetallicRoughness: { baseColorFactor: o.clear, metallicFactor: 0, roughnessFactor: 0.6 } }) - 1;
    if (o.shapes) prim.targets = o.shapes.map(to => ({ POSITION: this.put(less(to, tri), 'VEC3'), NORMAL: this.put(less(normals(to), normals(tri)), 'VEC3') }));
    if (o.much) mesh.weights = o.much;
    return this.j.meshes.push(mesh) - 1;
  }
  node(n, root) {
    const k = this.j.nodes.push(n) - 1;
    if (root !== false) this.j.scenes[0].nodes.push(k);
    return k;
  }
  // tracks: [node, path, times, values, way, kind]
  play(...tracks) {
    const a = { channels: [], samplers: [] };
    for (const [node, p, times, values, way = 'LINEAR', kind = 5126] of tracks) {
      if (p === 'weights') { // one number after the other
        a.samplers.push({ input: this.put(times.map(t => [t]), 'SCALAR'), output: this.put(values.flat().map(x => [x]), 'SCALAR'), interpolation: way });
        a.channels.push({ sampler: a.samplers.length - 1, target: { node, path: p } });
        continue;
      }
      const type = p === 'rotation' ? 'VEC4' : 'VEC3';
      const output = this.put(kind === 5122 ? values.map(v => v.map(x => Math.round(x * 32767))) : values, type, kind, kind !== 5126);
      a.samplers.push({ input: this.put(times.map(t => [t]), 'SCALAR'), output, interpolation: way });
      a.channels.push({ sampler: a.samplers.length - 1, target: { node, path: p } });
    }
    (this.j.animations ||= []).push(a);
    return a;
  }
  save(file) {
    this.j.buffers = [{ byteLength: this.at }];
    let js = Buffer.from(JSON.stringify(this.j));
    js = Buffer.concat([js, Buffer.alloc(-js.length & 3, 32)]);
    const bin = Buffer.concat(this.bin), head = Buffer.alloc(20), mid = Buffer.alloc(8);
    head.write('glTF');
    head.writeUInt32LE(2, 4), head.writeUInt32LE(28 + js.length + bin.length, 8), head.writeUInt32LE(js.length, 12), head.writeUInt32LE(0x4E4F534A, 16);
    mid.writeUInt32LE(bin.length, 0), mid.writeUInt32LE(0x004E4942, 4);
    fs.writeFileSync(path.join(dir, file), Buffer.concat([head, js, mid, bin]));
  }
}
const model = () => { const g = new Glb(); g.node({ mesh: g.mesh(specks) }); return g; };

// ---- the cases ----
const up = [0, 0.6, 0], AT = 0.75;
const R0 = [0, 0, 0, 1], R1 = axis([0, 1, 0], 178);
const slerp = (deg, t) => axis([0, 1, 0], deg * t);
const cases = {
  move: { build: g => { const n = g.node({ mesh: g.mesh(arrow) }); g.play([n, 'translation', [0, 1, 2], [[-1, 0, 0], [1, 1, 0], [-1, 0, 0]]]); },
    pose: t => [[arrow, trs([-1 + 2 * t, t, 0], R0, [1, 1, 1])]] },
  turn: { // two keys far apart: only an even turn is right
    build: g => { const n = g.node({ mesh: g.mesh(arrow) }); g.play([n, 'rotation', [0, 3], [R0, R1]]); },
    pose: t => [[arrow, trs([0, 0, 0], slerp(178, t / 3), [1, 1, 1])]] },
  short: { // the same turn written the long way around (-q is q), in whole numbers
    build: g => { const n = g.node({ mesh: g.mesh(arrow) }); g.play([n, 'rotation', [0, 3], [R0, R1.map(x => -x)], 'LINEAR', 5122]); },
    pose: t => [[arrow, trs([0, 0, 0], slerp(178, t / 3), [1, 1, 1])]] },
  step: { build: g => { const n = g.node({ mesh: g.mesh(arrow) }); g.play([n, 'translation', [0, 0.5, 1.5], [[-1, 0, 0], [0.9, 0.5, 0], [0, 0, 0]], 'STEP']); },
    pose: () => [[arrow, trs([0.9, 0.5, 0], R0, [1, 1, 1])]] },
  curve: { build: g => { const n = g.node({ mesh: g.mesh(arrow) });
      g.play([n, 'translation', [0, 1.5], [[0, 0, 0], [-1, 0, 0], [0, 4, 0], [0, 0, 0], [1, 0, 0], [2, 0, 0]], 'CUBICSPLINE']); },
    pose: t => { const u = t / 1.5, h = [2 * u ** 3 - 3 * u * u + 1, (u ** 3 - 2 * u * u + u) * 1.5, 3 * u * u - 2 * u ** 3];
      return [[arrow, trs([-h[0] + h[2], 4 * h[1], 0], R0, [1, 1, 1])]]; } },
  stretch: { // a child that stands still on a parent that stretches and turns: light has to fall right, too
    build: g => { const c = g.node({ mesh: g.mesh(arrow), rotation: axis([0, 0, 1], 30), translation: up }, false), n = g.node({ children: [c] });
      g.play([n, 'scale', [0, 1], [[1, 1, 1], [0.6, 1.5, 1.4]]], [n, 'rotation', [0, 1], [R0, axis([0, 1, 0], 60)]]); },
    pose: t => [[arrow, mul(trs([0, 0, 0], slerp(60, t), [1 - 0.4 * t, 1 + 0.5 * t, 1 + 0.4 * t]), trs(up, axis([0, 0, 1], 30), [1, 1, 1]))]] },
  mirror: { // a mirrored parent, once with normals and once without
    build: g => { const a = g.node({ mesh: g.mesh(arrow) }, false), b = g.node({ mesh: g.mesh(arrow, { plain: true }), translation: [0, 1.4, 0] }, false);
      const n = g.node({ children: [a, b], scale: [-1, 1, 1] }); g.play([n, 'translation', [0, 1], [[-0.8, 0, 0], [0.8, 0, 0]]]); },
    pose: t => { const m = trs([-0.8 + 1.6 * t, 0, 0], R0, [-1, 1, 1]); return [[arrow, m], [arrow, mul(m, trs([0, 1.4, 0], R0, [1, 1, 1]))]]; } },
  skin: { // a pillar bent at a joint half way up; the mesh's own node doesn't count
    build: g => {
      const weights = pillar.map(p => { const w = Math.min(1, Math.max(0, p[1] - 0.25)); return [1 - w, w, 0, 0]; });
      const b = g.node({ translation: [0, 0.75, 0] }, false), a = g.node({ children: [b] });
      g.j.skins = [{ joints: [a, b], inverseBindMatrices: g.put([I, invMove([0, 0.75, 0])], 'MAT4') }];
      g.node({ mesh: g.mesh(pillar, { bones: pillar.map(() => [0, 1, 0, 0]), weights }), skin: 0, translation: [9, 9, 9] });
      g.play([b, 'rotation', [0, 1], [R0, axis([0, 0, 1], 100)]], [a, 'translation', [0, 1], [[0, 0, 0], [0.8, 0, 0]]]); },
    pose: t => { const a = trs([0.8 * t, 0, 0], R0, [1, 1, 1]), b = mul(mul(a, trs([0, 0.75, 0], axis([0, 0, 1], 100 * t), [1, 1, 1])), invMove([0, 0.75, 0]));
      return [[pillar.map(p => { const w = Math.min(1, Math.max(0, p[1] - 0.25)), x = point(a, p), y = point(b, p); return x.map((v, k) => v * (1 - w) + y[k] * w); }), I]]; } },
  several: { // one animation for each thing play together, a shorter one over and over; a second way for the same thing doesn't
    build: g => { const a = g.node({ mesh: g.mesh(arrow), translation: [-0.8, 0, 0] }), b = g.node({ mesh: g.mesh(arrow) });
      g.play([a, 'translation', [3, 5], [[-0.8, 0, 0], [-0.8, 2, 0]]]); // starts at 3 seconds: shown from there
      g.play([b, 'translation', [0, 0.5], [[0.8, 0, 0], [0.8, 1.6, 0]]]);
      g.play([a, 'translation', [0, 2], [[0, 0, 1], [0, 0, 1.4]]]); },
    pose: t => [[arrow, trs([-0.8, t, 0], R0, [1, 1, 1])], [arrow, trs([0.8, 3.2 * (t % 0.5), 0], R0, [1, 1, 1])]] },
  shape: { // two shapes at once, more than all of one and less than none of the other; a third is never used
    build: g => { const n = g.node({ mesh: g.mesh(arrow, { shapes: [high, arrow, wide] }) }); g.play([n, 'weights', [0, 1], [[0, 0, 0], [1.6, 0, -0.4]]]); },
    pose: t => [[between(1.6 * t, -0.4 * t), I]] },
  shapecurve: { build: g => { const n = g.node({ mesh: g.mesh(arrow, { shapes: [high, wide] }) });
      g.play([n, 'weights', [0, 1.5], [[0, 0], [0, 1], [4, 0], [0, 0], [0, 0], [2, 0]], 'CUBICSPLINE']); },
    pose: t => { const u = t / 1.5, a = 2 * u ** 3 - 3 * u * u + 1, b = (u ** 3 - 2 * u * u + u) * 1.5; return [[between(4 * b, a), I]]; } },
  shapelight: { // its sides face another way in the other shape: light has to fall right; and its place turns, too
    build: g => { const to = arrow.map(p => point(trs([0, 0.3, 0], axis([1, 0, 1], 50), [1, 1, 1]), p)), n = g.node({ mesh: g.mesh(arrow, { shapes: [to] }), rotation: axis([0, 1, 0], 40), scale: [1.2, 1, 0.8] });
      g.play([n, 'weights', [0, 0.5, 1], [[0], [1], [1]]]); },
    pose: () => [[arrow, mul(trs([0, 0, 0], axis([0, 1, 0], 40), [1.2, 1, 0.8]), trs([0, 0.3, 0], axis([1, 0, 1], 50), [1, 1, 1]))]] },
  shapeclear: { // see-through ones are drawn from far to near, not as they stand in the file: each keeps its own shapes
    build: g => { const n = g.node({ mesh: g.mesh(arrow, { shapes: [high], clear: [0.1, 0.3, 0.8, 0.6] }), translation: [-0.3, 0, 1] });
      g.node({ mesh: g.mesh(arrow, { clear: [0.8, 0.3, 0.1, 0.6] }), translation: [0, 0, 0] });
      const m = g.node({ mesh: g.mesh(arrow, { shapes: [wide], clear: [0.1, 0.8, 0.1, 0.6] }), translation: [0.3, 0, -1] });
      g.play([n, 'weights', [0, 1], [[0], [1]]], [m, 'weights', [0, 1], [[1], [0]]]); },
    pose: t => [[between(t), trs([-0.3, 0, 1], R0, [1, 1, 1]), [0.1, 0.3, 0.8, 0.6]], [arrow, I, [0.8, 0.3, 0.1, 0.6]], [between(0, 1 - t), trs([0.3, 0, -1], R0, [1, 1, 1]), [0.1, 0.8, 0.1, 0.6]]] },
  shapeskin: { // first its shape, then the bones
    build: g => { const n = g.node({ translation: [0, 0.3, 0] }), to = pillar.map(p => [p[0] * (1 + p[1]), p[1], p[2]]);
      g.j.skins = [{ joints: [n], inverseBindMatrices: g.put([I], 'MAT4') }];
      const m = g.node({ mesh: g.mesh(pillar, { bones: pillar.map(() => [0, 0, 0, 0]), weights: pillar.map(() => [1, 0, 0, 0]), shapes: [to] }), skin: 0 });
      g.play([n, 'rotation', [0, 1], [R0, axis([0, 0, 1], 60)]], [m, 'weights', [0, 0.5, 1], [[0], [1], [1]]]); },
    pose: t => [[pillar.map(p => [p[0] * (1 + p[1]), p[1], p[2]]), trs([0, 0.3, 0], axis([0, 0, 1], 60 * t), [1, 1, 1])]] },
  shapekept: { // shapes for good: the mesh says one thing, one of its two nodes another; and only what differs is written down
    build: g => { const mesh = g.mesh(arrow, { shapes: [high, wide], much: [0.5, 0] }), t = g.j.meshes[mesh].primitives[0].targets[1];
      const at = arrow.map((p, i) => i).filter(i => arrow[i][0] > 0.3), rows = less(wide, arrow);
      const which = g.put(at.map(i => [i]), 'SCALAR', 5123), what = g.put(at.map(i => rows[i]), 'VEC3'), view = k => g.j.accessors[k].bufferView;
      t.POSITION = g.j.accessors.push({ componentType: 5126, count: arrow.length, type: 'VEC3', sparse: { count: at.length, indices: { bufferView: view(which), componentType: 5123 }, values: { bufferView: view(what) } } }) - 1;
      const a = g.node({ mesh }), b = g.node({ mesh, weights: [0, 1] });
      g.play([a, 'translation', [0, 1], [[-1, 0, 0], [-1, 0, 1]]], [b, 'translation', [0, 1], [[0.8, 0, 0], [0.8, 1, 0]]]); },
    pose: t => [[between(0.5), trs([-1, 0, t], R0, [1, 1, 1])], [between(0, 1), trs([0.8, t, 0], R0, [1, 1, 1])]] },
};
const still = (name, parts) => {
  const g = model();
  for (const [tri, m, clear] of parts) {
    let p = tri.map(v => point(m, v));
    const flip = m[0] * (m[5] * m[10] - m[6] * m[9]) - m[4] * (m[1] * m[10] - m[2] * m[9]) + m[8] * (m[1] * m[6] - m[2] * m[5]) < 0;
    if (flip) p = p.map((_, i) => p[i - i % 3 + [0, 2, 1][i % 3]]);
    g.node({ mesh: g.mesh(p, { clear }) });
  }
  g.save(name);
};

// ---- damaged ones: from a good one, each with one thing wrong ----
const good = f => { const g = model(); cases.skin.build(g); f(g, g.j.animations[0]); return g; };
const goodShape = f => { const g = model(); cases.shape.build(g); f(g, g.j.meshes[1].primitives[0], g.j.animations[0]); return g; };
const goodKept = f => { const g = model(); cases.shapekept.build(g); f(g, g.j.accessors.find(a => a.sparse).sparse); return g; };
const damaged = {
  'shape-missing': goodShape((g, p) => { p.targets[0].POSITION = 9999; p.targets[2] = 7; }),
  'shape-short': goodShape((g, p) => { g.j.accessors[p.targets[0].POSITION].count = 2; }),
  'shape-outside': goodShape((g, p) => { g.j.accessors[p.targets[0].POSITION].count = 5e8; }),
  'shape-huge': goodShape((g, p) => { p.targets[0].POSITION = g.put(arrow.map((_, i) => [i % 2 ? 3e38 : NaN, -3e38, Infinity]), 'VEC3'); }),
  'shape-weights-short': goodShape((g, p, a) => { g.j.accessors[a.samplers[0].output].count = 4; }),
  'shape-weights-huge': goodShape((g, p, a) => { a.samplers[0].output = g.put([0, 0, 0, 3e38, NaN, -3e38].map(x => [x]), 'SCALAR'); }),
  'shapes-none': goodShape((g, p) => { p.targets = []; }),
  'shapes-many': goodShape((g, p, a) => { p.targets = Array.from({ length: 4000 }, (_, i) => p.targets[i % 3]); a.samplers[0].output = g.put(Array.from({ length: 8000 }, (_, i) => [i > 4000 ? 0.001 : 0]), 'SCALAR'); }),
  'shapes-too-many': goodShape((g, p, a) => { p.targets = Array.from({ length: 9000 }, (_, i) => p.targets[i % 3]); a.samplers[0].output = g.put(Array.from({ length: 18000 }, () => [1]), 'SCALAR'); }),
  'sparse-outside': goodKept((g, s) => { s.count = 1e9; }),
  'sparse-wrong': goodKept((g, s) => { s.indices = { bufferView: 888, componentType: 5126 }; s.values = 3; }),
  'sparse-beyond': goodKept((g, s) => { s.indices.bufferView = g.j.accessors[g.put(arrow.map((_, i) => [65535 - i]), 'SCALAR', 5123)].bufferView; }),
  'sampler-missing': good((g, a) => { a.channels[0].sampler = 99; }),
  'node-missing': good((g, a) => { a.channels[0].target.node = 1e9; }),
  'values-missing': good((g, a) => { g.j.accessors[a.samplers[0].output].count = 1; }),
  'times-outside': good((g, a) => { g.j.accessors[a.samplers[0].input].count = 5e8; }),
  'times-backwards': good((g, a) => { a.samplers[0].input = g.put([[1], [0]], 'SCALAR'); }),
  'times-nan': good((g, a) => { a.samplers[0].input = g.put([[NaN], [Infinity]], 'SCALAR'); }),
  'values-huge': good((g, a) => { a.samplers[1].output = g.put([[3e38, -3e38, 3e38], [-3e38, 3e38, 0]], 'VEC3'); }),
  'no-turn': good((g, a) => { a.samplers[0].output = g.put([[0, 0, 0, 0], [0, 0, 0, 0]], 'VEC4'); }),
  'bone-outside': good(g => { const p = g.j.meshes[1].primitives[0].attributes; p.JOINTS_0 = g.put(pillar.map(() => [0, 200, 255, 7]), 'VEC4', 5121); }),
  'weights-nothing': good(g => { const p = g.j.meshes[1].primitives[0].attributes; p.WEIGHTS_0 = g.put(pillar.map(() => [0, 0, 0, 0]), 'VEC4'); }),
  'weights-negative': good(g => { const p = g.j.meshes[1].primitives[0].attributes; p.WEIGHTS_0 = g.put(pillar.map(() => [-1, 5, 1e30, 1e30]), 'VEC4'); }),
  'joint-missing': good(g => { g.j.skins[0].joints = [77777, -1, 1]; }),
  'binds-missing': good(g => { delete g.j.skins[0].inverseBindMatrices; }),
  'many-bones': good(g => { g.j.skins[0].joints = Array.from({ length: 6000 }, (_, i) => i % 2 + 1); }),
  'too-long': good((g, a) => { a.samplers[0].input = g.put([[0], [30000]], 'SCALAR'); }),
  'no-channels': good((g, a) => { a.channels = 5; a.samplers = {}; }),
  'many-channels': good((g, a) => { // more than a slow way through them could take
    const at = g.j.nodes.length;
    for (let i = 0; i < 50000; i++) g.j.nodes.push({}), a.channels.push({ sampler: 1, target: { node: at + 49999 - i, path: 'translation' } });
  }),
  'many-animations': good((g, a) => {
    const at = g.j.nodes.length;
    for (let i = 0; i < 20000; i++) g.j.nodes.push({}), g.j.animations.push({ samplers: [a.samplers[1]], channels: [{ sampler: 0, target: { node: at + 19999 - i, path: 'translation' } }] });
  }),
  'in-a-circle': good(g => { g.j.nodes[1].children = [2]; }),
};

// ---- running livewall, and its pictures ----
function snapshot(file, seconds, look = 'studio') {
  const out = path.join(dir, file + '.' + seconds + (look === 'studio' ? '' : '.' + look) + '.png');
  fs.rmSync(out, { force: true });
  return new Promise(done => {
    const p = spawn(command[0], [...command.slice(1), '-snapshot', path.join(dir, file), out, String(seconds), '0', look], { stdio: 'ignore' });
    const t = setTimeout(() => { p.kill('SIGKILL'); done({ hung: true }); }, 20000);
    p.on('error', e => { clearTimeout(t); done({ code: e.message }); });
    p.on('exit', code => { clearTimeout(t); done({ code, out }); });
  });
}
// The picture four times smaller, so that differently smoothed edges don't count.
function read(file) {
  const b = fs.readFileSync(file), w = b.readUInt32BE(16), h = b.readUInt32BE(20), n = b[25] === 6 ? 4 : 3, z = [];
  for (let at = 8; at < b.length; at += 12 + b.readUInt32BE(at)) if (b.toString('latin1', at + 4, at + 8) === 'IDAT') z.push(b.subarray(at + 8, at + 8 + b.readUInt32BE(at)));
  const d = zlib.inflateSync(Buffer.concat(z)), row = w * n, px = Buffer.alloc(row * h), small = new Float64Array((w >> 2) * (h >> 2) * 3);
  for (let y = 0; y < h; y++) {
    const f = d[y * (row + 1)];
    for (let x = 0; x < row; x++) {
      const a = x < n ? 0 : px[y * row + x - n], u = y ? px[(y - 1) * row + x] : 0, c = x < n || !y ? 0 : px[(y - 1) * row + x - n], e = a + u - c;
      const pa = Math.abs(e - a), pb = Math.abs(e - u), pc = Math.abs(e - c);
      px[y * row + x] = d[y * (row + 1) + 1 + x] + [0, a, u, (a + u) >> 1, pa <= pb && pa <= pc ? a : pb <= pc ? u : c][f];
    }
  }
  for (let y = 0; y < (h & ~3); y++) for (let x = 0; x < (w & ~3); x++) for (let k = 0; k < 3; k++) small[((y >> 2) * (w >> 2) + (x >> 2)) * 3 + k] += px[y * row + x * n + k] / 16;
  return small;
}
function compare(a, b) { // how many of the small picture's points differ clearly, in 1/1000
  let n = 0;
  for (let i = 0; i < a.length; i += 3) if (Math.max(...[0, 1, 2].map(k => Math.abs(a[i + k] - b[i + k]))) > 24) n++;
  return n * 3000 / a.length;
}

(async () => {
  const jobs = [], lines = [];
  let bad = 0;
  const say = (ok, text) => { lines.push((ok ? 'ok    ' : 'WRONG ') + text); if (!ok) bad++; };
  for (const [name, c] of Object.entries(cases)) jobs.push(async () => {
    const g = model();
    c.build(g);
    g.save(name + '.glb');
    still(name + '-pose.glb', c.pose(AT));
    const shots = [await snapshot(name + '.glb', AT), await snapshot(name + '-pose.glb', AT), await snapshot(name + '.glb', 0)];
    if (shots.some(s => s.code !== 0)) return say(false, `${name}: not drawn (${shots.map(s => s.hung ? 'hung' : s.code)})`);
    const [now, pose, start] = shots.map(s => read(s.out)), off = compare(now, pose), moved = compare(now, start);
    say(off < 0.5 && moved > 2, `${name}: ${off.toFixed(2)} of 1000 points off, ${moved.toFixed(0)} moved`);
  });
  for (const look of ['dots', 'letters', 'pencil', 'pixels']) jobs.push(async () => {
    const g = model(), file = 'look-' + look, c = cases.skin;
    c.build(g);
    g.save(file + '.glb');
    still(file + '-pose.glb', c.pose(AT));
    const shots = [await snapshot(file + '.glb', AT, look), await snapshot(file + '-pose.glb', AT, look), await snapshot(file + '.glb', 0, look), await snapshot(file + '.glb', AT)];
    if (shots.some(s => s.code !== 0)) return say(false, `${look}: not drawn (${shots.map(s => s.hung ? 'hung' : s.code)})`);
    const [now, pose, start, studio] = shots.map(s => read(s.out)), off = compare(now, pose), moved = compare(now, start), other = compare(now, studio);
    say(off < 5 && moved > 2 && other > 20, `the look ${look}: ${off.toFixed(2)} of 1000 points off, ${moved.toFixed(0)} moved, ${other.toFixed(0)} unlike Studio`);
  });
  for (const [name, g] of Object.entries(damaged)) jobs.push(async () => {
    g.save('damaged-' + name + '.glb');
    const s = await snapshot('damaged-' + name + '.glb', AT);
    say(s.code === 0 || s.code === 1, `damaged, ${name}: ${s.hung ? 'hung' : s.code === 0 ? 'shown' : s.code === 1 ? 'refused' : 'ended with ' + s.code}`);
  });
  await Promise.all([0, 1, 2, 3].map(async () => { while (jobs.length) await jobs.shift()(); }));
  console.log(lines.sort().join('\n') + `\n${bad ? bad + ' wrong' : 'all right'} (${dir})`);
  process.exit(bad ? 1 : 0);
})();
