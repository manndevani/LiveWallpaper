// shapes.js: writes src/native/shapes.h, the measured descriptions of the particle pictures (BASE_DOTS and BASE_SHAPES in
// src/scene/base.js) as tables for the C player. Run it again when base.js changes: node tools/native/shapes.js
const fs = require('fs'), path = require('path'), vm = require('vm'), root = path.join(__dirname, '../..');
const { BASE_DOTS, BASE_SHAPES } = vm.runInNewContext(fs.readFileSync(path.join(root, 'src/scene/base.js'), 'utf8') + '\n;({ BASE_DOTS, BASE_SHAPES })', { TextEncoder, TextDecoder });
const f = x => { const t = String(+x + 0); return t; }, rows = (list, per) => list.map(r => '{ ' + r.join(', ') + ' }').reduce((a, r, i) => a + (i % per ? ' ' : '\n    ') + r + ',', '').slice(0, -1);
const small = (n, lo, hi) => { if (!Number.isInteger(n) || n < lo || n > hi) throw new Error('does not fit: ' + n); return n; };
const dots = [], curves = [], frames = [], strips = [], shapes = [];
for (const [name, [size, c]] of Object.entries(BASE_DOTS)) {
  const of = k => { if (!c[k]) return -1; dots.push(c[k].map(v => small(v, -128, 255))); return dots.length - 1; };
  shapes.push({ name, dot: `{ "${name}", ${size}, ${c.mips ? 1 : 0}, { ${of('grey')}, ${of('alpha')}, ${of('slope')} } }` });
}
const blobs = [];
for (const [name, s] of Object.entries(BASE_SHAPES)) {
  const [w, h] = s.strip || s.size, rgb = s.rgb || [0, 0, 0], sheet = s.sheet || [1, w, h, 0], pair = (s.slope || s.lumps || []).concat([0, 0, 0, 0]).slice(0, 4);
  const at = s.strip ? strips.length : curves.length, first = frames.length;
  if (s.strip) strips.push(s.across.map(v => small(v, 0, 255)), s.along.map(v => small(v, 0, 255)));
  else {
    s.curves.forEach(c => curves.push(c.map(v => small(v, 0, 255))));
    s.frames.forEach(r => frames.push(r.map(v => small(Math.round(v * 1000), -32768, 32767))));
  }
  blobs.push(`    { "${name.replace(/^particle\//, '')}", ${w}, ${h}, ${s.fmt}, ${s.flags}, ${s.strip ? 'STRIP' : s.colour ? 'COLOUR' : s.slope ? 'SLOPE' : s.lumps ? 'LUMPS' : 'BLOB'}, ${at}, ${first}, ${frames.length - first}, ` +
    `{ ${rgb.join(', ')} }, ${s.sheet ? sheet[0] : 0}, ${sheet.slice(1).map(f).join(', ')}, ${f(s.rough || 0)}, { ${pair.map(f).join(', ')} } }`);
}
fs.writeFileSync(path.join(root, 'src/native/shapes.h'), `/* shapes.h - what the particles' pictures look like, for base.c. Written by tools/native/shapes.js from src/scene/base.js,
 * which says how each was measured: change it there. */
static const int16_t kDotCurve[][17] = {${rows(dots, 1)} };
static const struct { const char *name; uint8_t size, mips; int8_t curve[3]; } kDots[] = {
    ${shapes.map(s => s.dot).join(',\n    ')} };
static const uint8_t kStripCurve[][33] = {${rows(strips, 1)} };
static const uint8_t kBlobCurve[][17] = {${rows(curves, 1)} };
static const int16_t kBlobFrame[][6] = {${rows(frames, 4)} };
enum { STRIP, BLOB, COLOUR, SLOPE, LUMPS };
static const struct {
    const char *name;
    uint16_t w, h;
    uint8_t format, flags, kind;
    uint16_t curve, frame, frames; /* the first of its curves and frames */
    uint8_t rgb[3], columns;       /* columns: of a sprite sheet, 0 for one picture */
    double fw, fh, time, rough, by[4];
} kShapes[] = {
${blobs.join(',\n')} };
`);
console.log(dots.length + ' dot curves, ' + blobs.length + ' pictures, ' + frames.length + ' frames');
