// basepack.js <out.pkg>: writes livewall's own scene files (src/scene/base.js) as one package the C player can read
// (src/native/pkg.c), so both players use the same shaders, materials and pictures.
const fs = require('fs'), path = require('path'), vm = require('vm');
const src = fs.readFileSync(path.join(__dirname, '../../src/scene/base.js'), 'utf8');
const files = vm.runInNewContext(src + '\n;BASE_FILES', { TextEncoder, TextDecoder });
const names = Object.keys(files).sort(), u32 = n => { const b = Buffer.alloc(4); b.writeUInt32LE(n); return b; }, str = s => Buffer.concat([u32(Buffer.byteLength(s)), Buffer.from(s)]);
const data = names.map(n => typeof files[n] === 'string' ? Buffer.from(files[n]) : Buffer.from(files[n]));
let at = 0;
const table = names.map((n, i) => { const e = Buffer.concat([str(n), u32(at), u32(data[i].length)]); at += data[i].length; return e; });
fs.writeFileSync(process.argv[2], Buffer.concat([str('PKGV0001'), u32(names.length), ...table, ...data]));
console.log(names.length + ' files, ' + at + ' bytes');
