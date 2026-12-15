// node tools\scenetest\baserandom.js [Wallpaper Engine's assets folder]
//
// Makes src\scene\base_random.bin: Wallpaper Engine's random pictures (util/noise, util/clouds_256,
// util/perlin_256), so scenes that sample them look the same without Wallpaper Engine installed.
// These are data, not a rule we could repeat (docs/BASE_FILES.md); the user chose to ship them
// (2026-12-15). base.js reads the file back by the same table (BASE_RANDOM there).
//
// Layout, for each picture in TABLE and each of its mips (largest first), one plane after another of
// w x h bytes, stored as:
//   'raw'  the channel's values;
//   'left' each value minus the one to its left in the row (mod 256): smooth pictures then compress well;
//   'shift:c,dx,dy' the channel minus channel c read (dx, dy) further on (mod 256): noise's channels 2
//          and 3 are such copies except for about 1500 values, so these planes are almost all zero.
// The file is compressed with the rest of the scene player (build.bat, LZMS).
const fs = require('fs'), path = require('path');

const TABLE = [
  ['util/noise', [['raw', 0], ['raw', 1], ['shift:1,37,17', 2], ['shift:0,-37,-17', 3]]],
  ['util/clouds_256', [['left', 0]]],                      // grey and opaque: one channel
  ['util/perlin_256', [['left', 0], ['left', 1], ['left', 2], ['left', 3]]],
];

function lz4(src, size) {
  const out = new Uint8Array(size); let i = 0, o = 0;
  while (i < src.length) {
    const tok = src[i++]; let n = tok >> 4;
    if (n === 15) { let b; do { b = src[i++]; n += b; } while (b === 255); }
    out.set(src.subarray(i, i + n), o); i += n; o += n;
    if (i >= src.length) break;
    let p = o - (src[i] | (src[i + 1] << 8)); i += 2; let m = tok & 15;
    if (m === 15) { let b; do { b = src[i++]; m += b; } while (b === 255); }
    for (m += 4; m > 0; m--) out[o++] = out[p++];
  }
  return out;
}
// The mips of the first picture of a .tex file (TEXV0005 / TEXI0001 / TEXB000n), RGBA8 only.
function mips(buf) {
  let p = 0; const v = new DataView(buf.buffer, buf.byteOffset, buf.byteLength);
  const cstr = () => { let s = ''; while (buf[p]) s += String.fromCharCode(buf[p++]); p++; return s; };
  const i32 = () => { const x = v.getInt32(p, true); p += 4; return x; };
  cstr(); cstr();
  const format = i32(), flags = i32(); i32(); i32();
  if (format !== 0 || flags & 0x40) throw new Error('not a plain RGBA picture');
  i32(); i32(); i32();
  const ver = +cstr().slice(4); i32();
  if (ver >= 3) i32();
  if (ver >= 4) i32();
  const out = [], count = i32();
  for (let j = 0; j < count; j++) {
    const w = i32(), h = i32();
    let packed = 0, full = 0; if (ver >= 2) { packed = i32(); full = i32(); }
    const n = i32(); let data = buf.subarray(p, p + n); p += n;
    if (packed) data = lz4(data, full);
    out.push({ w, h, data });
  }
  return out;
}
function encode({ w, h, data }, how, c) {
  const at = (ch, x, y) => data[((((y % h) + h) % h) * w + (((x % w) + w) % w)) * 4 + ch];
  const out = new Uint8Array(w * h);
  const [kind, arg] = how.split(':'), [sc, dx, dy] = (arg || '').split(',').map(Number);
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
    const val = at(c, x, y);
    out[y * w + x] = kind === 'raw' ? val : kind === 'left' ? (x ? val - at(c, x - 1, y) : val) & 255 : (val - at(sc, x + dx, y + dy)) & 255;
  }
  return out;
}
const assets = process.argv[2] || 'C:/Program Files (x86)/Steam/steamapps/common/wallpaper_engine/assets';
const parts = [];
for (const [name, planes] of TABLE) {
  const ms = mips(fs.readFileSync(path.join(assets, 'materials', name + '.tex')));
  for (const m of ms) for (const [how, c] of planes) parts.push(encode(m, how, c));
  console.log(name, ms.map(m => m.w).join(' '));
}
const out = path.join(__dirname, '..', '..', 'src', 'scene', 'base_random.bin');
fs.writeFileSync(out, Buffer.concat(parts.map(p => Buffer.from(p))));
console.log(out, fs.statSync(out).size, 'bytes');
