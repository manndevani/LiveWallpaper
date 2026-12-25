// tinyscene.js - writes a small scene of our own, for a quick check that the C scene player works.
//   node tinyscene.js <folder>     a blue background with an orange square in the middle
const fs = require('fs'), path = require('path');
const dir = process.argv[2];
const layer = (id, name, color, size) => ({ id, name, image: 'models/util/solidlayer.json', origin: '320 180 0', scale: '1 1 1', angles: '0 0 0', size, color, visible: true });
const scene = {
  camera: { center: '0 0 0', eye: '0 0 1', up: '0 1 0' },
  general: { orthogonalprojection: { width: 640, height: 360 }, clearcolor: '0 0 0', clearenabled: true, bloom: false },
  objects: [layer(1, 'background', '0.1 0.3 0.8', '640 360'), layer(2, 'square', '1 0.5 0.1', '120 120')], version: 1 };
const files = [['scene.json', Buffer.from(JSON.stringify(scene))]];
const int = n => { const b = Buffer.alloc(4); b.writeUInt32LE(n); return b; }, text = s => Buffer.concat([int(Buffer.byteLength(s)), Buffer.from(s)]);
let at = 0;
const head = [text('PKGV0001'), int(files.length)];
for (const [name, data] of files) { head.push(text(name), int(at), int(data.length)); at += data.length; }
fs.mkdirSync(dir, { recursive: true });
fs.writeFileSync(path.join(dir, 'scene.pkg'), Buffer.concat([...head, ...files.map(f => f[1])]));
fs.writeFileSync(path.join(dir, 'project.json'), JSON.stringify({ title: 'Tiny scene', type: 'scene', file: 'scene.json', general: { properties: {} } }));
