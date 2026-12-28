// Compares what tools/stage/read.c wrote on two systems: node blocks.js <a folder> <another>
'use strict';
const fs = require('fs'), path = require('path');
const [, , one, two] = process.argv;
const HEAD = 88, PART = 140, TEX = 32; // ModelShare, ModelPart, ModelTexture (src/model.h)
const align = n => (n + 15) & ~15;
function read(file) {
  const b = fs.readFileSync(file), u = at => b.readUInt32LE(at);
  const s = { size: Number(b.readBigUInt64LE(40)), parts: u(48), textures: u(52), vertices: u(56), indices: u(60), bones: u(64), frames: u(68), length: b.readFloatLE(72), shapes: u(76), deltas: u(80) };
  const d = b.subarray(HEAD), at = [0];
  for (const n of [s.parts * PART, s.textures * TEX, s.vertices * 32, s.bones ? s.vertices * 12 : 0, s.indices * 4, s.bones * s.frames * 48, s.shapes * s.frames * 4, s.deltas * 16]) at.push(align(at[at.length - 1] + n));
  return { s, d, at };
}
// The largest copy of a picture, its blocks of 4 x 4 points unpacked (BC1, BC3, BC5).
function unpack(d, at, w, h, format) {
  const px = new Uint8Array(w * h * 4).fill(255), size = format ? 16 : 8;
  const numbers = (o, x, y, c) => {
    const p = d[o], q = d[o + 1], v = [p, q];
    for (let k = 1; k < 7; k++) v.push(p > q ? ((7 - k) * p + k * q) / 7 : k < 5 ? ((5 - k) * p + k * q) / 5 : k === 5 ? 0 : 255);
    const bits = d.readUIntLE(o + 2, 6);
    for (let i = 0; i < 16; i++) px[((y + (i >> 2)) * w + x + (i & 3)) * 4 + c] = v[Math.floor(bits / 2 ** (i * 3)) % 8];
  };
  for (let y = 0; y < h; y += 4) for (let x = 0; x < w; x += 4, at += size) {
    if (format === 2) { numbers(at, x, y, 0), numbers(at + 8, x, y, 1); continue; }
    if (format === 1) numbers(at, x, y, 3);
    const o = at + (format ? 8 : 0), c = [d.readUInt16LE(o), d.readUInt16LE(o + 2)].map(v => [(v >> 11) * 255 / 31, (v >> 5 & 63) * 255 / 63, (v & 31) * 255 / 31]);
    c.push(c[0].map((v, k) => (2 * v + c[1][k]) / 3), c[0].map((v, k) => (v + 2 * c[1][k]) / 3));
    const bits = d.readUInt32LE(o + 4);
    for (let i = 0; i < 16; i++) for (let k = 0; k < 3; k++) px[((y + (i >> 2)) * w + x + (i & 3)) * 4 + k] = c[bits >>> i * 2 & 3][k];
  }
  return px;
}
function pictures(a, b, info, t) {
  const w = a.d.readUInt32LE(info), h = a.d.readUInt32LE(info + 4), format = a.d.readUInt32LE(info + 12), at = Number(a.d.readBigUInt64LE(info + 24));
  const p = unpack(a.d, at, w, h, format), q = unpack(b.d, at, w, h, format);
  let sum = 0, most = 0;
  for (let i = 0; i < p.length; i++) { const e = Math.abs(p[i] - q[i]); sum += e; most = Math.max(most, e); }
  return `picture ${t} (${w}x${h}): ${(sum / (w * h * (format === 1 ? 4 : format === 2 ? 2 : 3))).toFixed(3)} of 255 apart on average, ${most} at most`;
}

const name = ['parts', 'pictures', 'corners', 'skins', 'indices', 'moves', 'weights', 'deltas', 'pixels'];
for (const f of fs.readdirSync(one).filter(f => f.endsWith('.block'))) {
  if (!fs.existsSync(path.join(two, f))) { console.log(`${f}: only in ${one}`); continue; }
  const a = read(path.join(one, f)), b = read(path.join(two, f)), differ = Object.keys(a.s).filter(k => Math.abs(a.s[k] - b.s[k]) > 1e-5 * Math.abs(a.s[k]));
  if (differ.length || a.d.length !== b.d.length || a.d.length !== a.s.size) { console.log(`${f}: other counts: ${differ.map(k => `${k} ${a.s[k]} ${b.s[k]}`)} (${a.d.length} ${b.d.length} ${a.s.size} bytes)`); continue; }
  const say = [];
  for (let i = 0; i < 9; i++) {
    const from = a.at[i], to = i < 8 ? a.at[i + 1] : a.d.length;
    let n = 0, most = 0, sum = 0;
    if (a.d.subarray(from, to).equals(b.d.subarray(from, to))) continue;
    if (i === 8) {
      for (let t = 0; t < a.s.textures; t++) say.push(pictures(a, b, a.at[1] + t * TEX, t));
      continue;
    }
    for (let k = from; k + 4 <= to; k += 4) {
      const x = a.d.readFloatLE(k), y = b.d.readFloatLE(k);
      if (a.d.readUInt32LE(k) === b.d.readUInt32LE(k)) continue;
      n++, most = Math.max(most, Math.abs(x - y) || 0), sum++;
    }
    say.push(`${name[i]}: ${n} of ${(to - from) / 4} numbers, as floats at most ${most.toExponential(1)} apart`);
  }
  console.log(`${f}: ${say.length ? say.join('; ') : 'the same'}`);
}
