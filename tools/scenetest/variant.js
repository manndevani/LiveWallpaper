// Makes an edited copy of a scene for testing one property against Wallpaper Engine (docs/SCENES.md,
// "Ask Wallpaper Engine directly"): reads scene.pkg, passes its scene.json to an edit function, and writes
// a new scene.pkg with everything else unchanged. Put the new scene.pkg beside a copy of project.json.
//
//   node tools/scenetest/variant.js <scene.pkg> <new scene.pkg> <edit.js>
//
// edit.js exports a function that changes the parsed scene.json in place, for example:
//   module.exports = j => { for (const o of j.objects) if (o.id === 17) o.visible = false; };
const fs = require('fs'), path = require('path');
const [, , src, dst, editFile] = process.argv;
if (!src || !dst || !editFile) { console.error('usage: node variant.js <scene.pkg> <new scene.pkg> <edit.js>'); process.exit(1); }
const b = fs.readFileSync(src);
let o = 0;
const readString = () => { const n = b.readUInt32LE(o); o += 4; const s = b.toString('utf8', o, o + n); o += n; return s; };
const version = readString();                       // "PKGV00xx"
const count = b.readUInt32LE(o); o += 4;
const entries = [];
for (let i = 0; i < count; i++) { const name = readString(); entries.push({ name, off: b.readUInt32LE(o), size: b.readUInt32LE(o + 4) }); o += 8; }
const base = o;                                     // offsets count from the end of the table
const edit = require(path.resolve(editFile));
const data = entries.map(e => {
  let d = b.subarray(base + e.off, base + e.off + e.size);
  if (e.name === 'scene.json') { const j = JSON.parse(d.toString('utf8')); edit(j); d = Buffer.from(JSON.stringify(j, null, '\t'), 'utf8'); }
  return d;
});
const parts = [];
const writeString = s => { const x = Buffer.from(s, 'utf8'), n = Buffer.alloc(4); n.writeUInt32LE(x.length); parts.push(n, x); };
writeString(version);
const c = Buffer.alloc(4); c.writeUInt32LE(count); parts.push(c);
let off = 0;
entries.forEach((e, i) => { writeString(e.name); const t = Buffer.alloc(8); t.writeUInt32LE(off, 0); t.writeUInt32LE(data[i].length, 4); parts.push(t); off += data[i].length; });
fs.writeFileSync(dst, Buffer.concat([...parts, ...data]));
