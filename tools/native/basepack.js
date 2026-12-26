// basepack.js <out.pkg>: writes livewall's own scene files (src/scene/base.js) as one package the C player can read
// (src/native/pkg.c), so both players use the same shaders, materials and pictures. With them go what runs the scenes'
// scripts there (livewall/scripts.js: host.js around the browser player's own two files) and the stand-ins for fonts.
const fs = require('fs'), path = require('path'), vm = require('vm');
const read = name => fs.readFileSync(path.join(__dirname, '../../src', name), 'utf8').replace(/\r\n/g, '\n');
const [files, fonts] = vm.runInNewContext(read('scene/base.js') + '\n;[BASE_FILES, BASE_FONTS]', { TextEncoder, TextDecoder });
// Lines that are only a comment are left out, as in the browser player's (tools/pack.c).
const bare = text => text.split('\n').filter(l => l.trim() && !/^\s*\/\//.test(l)).join('\n');
files['livewall/scripts.js'] = '(function (N) {\n' + ['scene/values.js', 'native/host.js', 'scene/scripts.js'].map(f => bare(read(f))).join('\n') +
  '\nreturn { start, clock, frame, settings, said, song };\n})';
files['livewall/fonts.json'] = JSON.stringify(fonts);
const names = Object.keys(files).sort(), u32 = n => { const b = Buffer.alloc(4); b.writeUInt32LE(n); return b; }, str = s => Buffer.concat([u32(Buffer.byteLength(s)), Buffer.from(s)]);
const data = names.map(n => typeof files[n] === 'string' ? Buffer.from(files[n]) : Buffer.from(files[n]));
let at = 0;
const table = names.map((n, i) => { const e = Buffer.concat([str(n), u32(at), u32(data[i].length)]); at += data[i].length; return e; });
fs.writeFileSync(process.argv[2], Buffer.concat([str('PKGV0001'), u32(names.length), ...table, ...data]));
console.log(names.length + ' files, ' + at + ' bytes');
