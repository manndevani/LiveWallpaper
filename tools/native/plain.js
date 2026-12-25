// plain.js <scene folder> <new folder>: a copy of a scene with only what the C player does so far (docs/NATIVE_SCENES.md):
// without particles, text, sound, lights, models and jointed figures, and with scripts' values standing still. Both
// players can then draw the same scene and be compared. For testing only: the scenes belong to their makers.
const fs = require('fs'), path = require('path');
const [, , from, to] = process.argv;
const plain = f => JSON.parse(fs.readFileSync(f, 'utf8').replace(/^\uFEFF/, ''));
const project = plain(path.join(from, 'project.json')), main = project.file || 'scene.json', name = main.replace(/\.[^./]*$/, '') + '.pkg';
const b = fs.readFileSync(path.join(from, name));
let o = 0;
const u32 = () => { const v = b.readUInt32LE(o); o += 4; return v; }, text = () => { const n = u32(), s = b.toString('utf8', o, o + n); o += n; return s; };
const version = text(), files = [];
for (let n = u32(); n--;) files.push({ name: text(), at: u32(), size: u32() });
const base = o, get = f => b.subarray(base + f.at, base + f.at + f.size), json = n => { const f = files.find(x => x.name === n); try { return JSON.parse(get(f).toString('utf8').replace(/^\uFEFF/, '')); } catch { return null; } };
const scene = json(main);
if (!scene) { console.log('unreadable'); process.exit(1); }
const still = v => { if (Array.isArray(v)) v.forEach(still); else if (v && typeof v === 'object') { delete v.script; delete v.scriptproperties; Object.values(v).forEach(still); } };
still(scene);
const later = x => x.particle || x.text != null || x.sound || x.light || x.model || (typeof x.image === 'string' && (json(x.image) || {}).puppet);
const all = scene.objects.length, users = JSON.stringify(scene).includes('"type":"system"');
scene.objects = scene.objects.filter(x => !later(x));
if (scene.objects.length !== all) for (const x of scene.objects) delete x.dependencies;
fs.mkdirSync(to, { recursive: true });
fs.copyFileSync(path.join(from, 'project.json'), path.join(to, 'project.json'));
const num = n => { const x = Buffer.alloc(4); x.writeUInt32LE(n); return x; }, str = s => Buffer.concat([num(Buffer.byteLength(s)), Buffer.from(s)]);
const data = files.map(f => f.name === main ? Buffer.from(JSON.stringify(scene)) : get(f)), table = [];
let at = 0;
files.forEach((f, i) => { table.push(str(f.name), num(at), num(data[i].length)); at += data[i].length; });
fs.writeFileSync(path.join(to, name), Buffer.concat([str(version), num(files.length), ...table, ...data]));
console.log(path.basename(from) + ': ' + scene.objects.length + ' of ' + all + ' objects kept' + (scene.general.orthogonalprojection ? '' : ', 3D') + (users ? ', the song\'s picture' : ''));
