// Makes the small pictures of the scenes for Settings (src/rooms/small.jpg), drawn by livewall itself, empty:
//     node tools/stage/small.js <livewall.exe> [src/rooms/small.jpg]
// One below the other, 240 x 135 each, in the order of kRoomName (src/pose.c). Needed after a room changed.
const fs = require('fs'), os = require('os'), path = require('path'), { execFileSync } = require('child_process');
const [exe, out = path.join(__dirname, '../../src/rooms/small.jpg')] = process.argv.slice(2);
const pose = fs.readFileSync(path.join(__dirname, '../../src/pose.c'), 'utf8');
const names = /kRoomName\[.*?\{([\s\S]*?)\}/.exec(pose)[1].match(/"\w+"/g).map(s => s.slice(1, -1));
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'small-'));

// A model that can't be seen: one small see-through triangle.
const bin = Buffer.alloc(36);
[0, 0, 0, 0.01, 0, 0, 0, 0.01, 0].forEach((v, i) => bin.writeFloatLE(v, i * 4));
let json = JSON.stringify({
    asset: { version: '2.0' }, extensionsUsed: ['KHR_materials_unlit'], scene: 0, scenes: [{ nodes: [0] }], nodes: [{ mesh: 0 }],
    meshes: [{ primitives: [{ attributes: { POSITION: 0 }, material: 0 }] }],
    materials: [{ alphaMode: 'BLEND', pbrMetallicRoughness: { baseColorFactor: [0, 0, 0, 0] }, extensions: { KHR_materials_unlit: {} } }],
    accessors: [{ bufferView: 0, componentType: 5126, count: 3, type: 'VEC3', min: [0, 0, 0], max: [0.01, 0.01, 0] }],
    bufferViews: [{ buffer: 0, byteLength: 36 }], buffers: [{ byteLength: 36 }],
});
json += ' '.repeat((4 - json.length % 4) % 4);
const head = Buffer.alloc(20), mid = Buffer.alloc(8);
head.write('glTF'); head.writeUInt32LE(2, 4); head.writeUInt32LE(20 + json.length + 8 + 36, 8); head.writeUInt32LE(json.length, 12); head.write('JSON', 16);
mid.writeUInt32LE(36); mid.write('BIN\0', 4);
fs.writeFileSync(path.join(tmp, 'none.glb'), Buffer.concat([head, Buffer.from(json), mid, bin]));

names.forEach((n, i) => execFileSync(exe, ['-snapshot', path.join(tmp, 'none.glb'), path.join(tmp, i + '.png'), '0', '0', 'studio', 'scene=' + n], { timeout: 60000 }));
execFileSync('powershell', ['-NoProfile', '-Command', `Add-Type -AssemblyName System.Drawing; $o=New-Object Drawing.Bitmap 240,${135 * names.length}; $g=[Drawing.Graphics]::FromImage($o); $g.InterpolationMode='HighQualityBicubic'; $g.PixelOffsetMode='Half';
for($i=0;$i -lt ${names.length};$i++){$a=[Drawing.Image]::FromFile("${tmp}\\$i.png"); $g.DrawImage($a,0,$i*135,240,135); $a.Dispose()}
$c=[Drawing.Imaging.ImageCodecInfo]::GetImageEncoders()|?{$_.MimeType -eq 'image/jpeg'}; $p=New-Object Drawing.Imaging.EncoderParameters 1; $p.Param[0]=New-Object Drawing.Imaging.EncoderParameter ([Drawing.Imaging.Encoder]::Quality),88L; $o.Save('${path.resolve(out)}',$c,$p)`]);
fs.rmSync(tmp, { recursive: true });
console.log(fs.statSync(out).size + ' bytes');
