// natcheck.js <list.txt>: the same lines as "natcheck read", made with the browser player's own readers (player.js, values.js).
const fs = require('fs'), path = require('path');
const player = fs.readFileSync(path.join(__dirname, '../../src/scene/player.js'), 'utf8').replace(/\r\n/g, '\n');
const values = fs.readFileSync(path.join(__dirname, '../../src/scene/values.js'), 'utf8').replace(/\r\n/g, '\n');
const cut = (a, b, src = player) => { const i = src.indexOf(a), j = src.indexOf(b, i); if (i < 0 || j < 0) throw new Error('player.js changed: ' + a); return src.slice(i, j); };
const { readPkg, readTex, parseLoose } = new Function(cut('class Reader {', '// ---- files: the package first') +
  cut('function parseLoose(', '// ---- values:', values) + 'return { readPkg, readTex, parseLoose };')();
const FNV = 2166136261;
const fnv = (h, b) => { for (let i = 0; i < b.length; i++) h = Math.imul(h ^ b[i], 16777619); return h >>> 0; };
const text = s => new TextEncoder().encode(s);
function whole(v, p) {
  if (v && typeof v === 'object' && Object.keys(v).length)
    return Object.keys(v).reduce((s, k) => (s + whole(v[k], p + k + '/')) >>> 0, 0);
  const h = fnv(FNV, text(p));
  if (typeof v === 'string') return fnv(fnv(h, text('s')), text(v));
  if (typeof v === 'number') return fnv(fnv(h, text('n')), new Uint8Array(new Float64Array([v + 0]).buffer));
  return fnv(h, text(v === null ? 'z' : v === true ? 't' : v === false ? 'f' : Array.isArray(v) ? '[' : '{'));
}
const g = x => String(+x.toPrecision(6));
const out = [];
for (const file of fs.readFileSync(process.argv[2], 'utf8').split(/\r?\n/).filter(Boolean)) {
  const b = fs.readFileSync(file), pkg = readPkg(b.buffer.slice(b.byteOffset, b.byteOffset + b.length));
  out.push('# ' + file);
  for (const [name, d] of pkg) {
    let l = `${name} ${d.length} ${fnv(FNV, d)}`;
    if (name.endsWith('.json')) {
      try { l += ' json ' + whole(parseLoose(new TextDecoder().decode(d).replace(/^\uFEFF/, '')), ''); } catch { l += ' json no'; }
    }
    if (name.endsWith('.tex')) {
      try {
        const t = readTex(d.slice().buffer), s = t.sheet, f = new DataView(new ArrayBuffer(24));
        let h = FNV;
        for (const e of s ? s.list : []) {
          f.setUint32(0, e.image, true);
          [e.time, e.x, e.y, e.w, e.h].forEach((x, i) => f.setFloat32(4 + 4 * i, x, true));
          h = fnv(h, new Uint8Array(f.buffer));
        }
        l += ` tex ${t.format} ${t.flags} ${t.texW} ${t.texH} ${t.imgW} ${t.imgH} ${t.file} ${t.video ? 1 : 0} ${t.images.length} ${s ? s.frames : 0} ${g(s ? s.w : 0)} ${g(s ? s.h : 0)} ${h >>> 0}`;
        for (const m of t.images.flat()) l += ` ${m.w}x${m.h}:${m.data.length}:${fnv(FNV, m.data)}`;
      } catch { l += ' tex no'; }
    }
    out.push(l);
  }
}
process.stdout.write(out.join('\n') + '\n');
