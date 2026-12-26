// shapes.js: writes src/native/shapes.h, the measured descriptions of the particle pictures (BASE_DOTS and BASE_SHAPES in
// src/scene/base.js) as tables for the C player. Run it again when base.js changes: node tools/native/shapes.js
const fs = require('fs'), path = require('path'), vm = require('vm'), root = path.join(__dirname, '../..');
const { BASE_DOTS, BASE_SHAPES, BASE_STROKES } = vm.runInNewContext(fs.readFileSync(path.join(root, 'src/scene/base.js'), 'utf8') + '\n;({ BASE_DOTS, BASE_SHAPES, BASE_STROKES })', { TextEncoder, TextDecoder });
const f = x => { const t = String(+x + 0); return t; }, rows = (list, per) => list.map(r => '{ ' + r.join(', ') + ' }').reduce((a, r, i) => a + (i % per ? ' ' : '\n    ') + r + ',', '').slice(0, -1);
const lines = list => { let o = ''; list.forEach((v, i) => { o += (i % 24 ? ' ' : '\n    ') + v + ','; }); return o.slice(0, -1); };
const small = (n, lo, hi) => { if (!Number.isInteger(n) || n < lo || n > hi) throw new Error('does not fit: ' + n); return n; };
const dots = [], curves = [], frames = [], strips = [], shapes = [];
for (const [name, [size, c]] of Object.entries(BASE_DOTS)) {
  const of = k => { if (!c[k]) return -1; dots.push(c[k].map(v => small(v, -128, 255))); return dots.length - 1; };
  shapes.push({ name, dot: `{ "${name}", ${size}, ${c.mips ? 1 : 0}, { ${of('grey')}, ${of('alpha')}, ${of('slope')} }, ${c.split || 0} }` });
}
const blobs = [], fields = [], draws = [], stops = [], around = [], strokes = [], ops = Object.keys(BASE_STROKES);
const arts = ['', 'maple', 'oak', 'toothed', 'petal', 'bubble', 'threads', 'puffs', 'lit', 'shard', 'glints', 'frost']; // as in src/native/art.h
let seed = 100;
for (const [name, s] of Object.entries(BASE_SHAPES)) {
  seed++;
  if (s.field) {
    const put = c => { stops.push(...c.map(v => small(v, -32768, 32767))); return `{ ${stops.length - c.length}, ${c.length / 2} }`; };
    if (s.around) around.push(s.around.map(v => small(v, 0, 255)));
    fields.push(`    { "${name}", ${s.size.join(', ')}, ${s.fmt}, ${s.flags}, ${s.curves.length}, ${s.around ? around.length - 1 : -1}, { ${s.field.map(f).join(', ')} }, { ${s.curves.map(put).join(', ')} }, ` +
      `${s.lean ? put(s.lean) : '{ 0, 0 }'}, { ${(s.leanBy || [0]).map(f).join(', ')} } }`);
    continue;
  }
  if (s.draw) {
    const at = strokes.length, sheet = s.sheet || [0, ...s.size, 0];
    strokes.push(...s.draw.map(v => typeof v === 'string' ? ops.indexOf(v) : v));
    draws.push(`    { "${name}", ${s.size.join(', ')}, ${seed}, ${s.fmt}, ${s.flags}, ${s.grow || 0}, ${sheet[0]}, ${s.count || 1}, { ${(s.rgb || [0, 0, 0]).join(', ')} }, ${sheet.slice(1).map(f).join(', ')}, ${at}, ${s.draw.length} }`);
    continue;
  }
  const [w, h] = s.strip || s.size, rgb = s.rgb || [0, 0, 0], sheet = s.sheet || [1, w, h, 0], pair = (s.slope || s.lumps || s.shape || []).concat([0, 0, 0, 0]).slice(0, 4);
  const at = s.strip ? strips.length : curves.length, first = frames.length;
  if (s.strip) strips.push(s.across.map(v => small(v, 0, 255)), s.along.map(v => small(v, 0, 255)));
  else {
    s.curves.forEach(c => curves.push(c.map(v => small(v, 0, 255))));
    s.frames.forEach(r => frames.push(r.map(v => small(Math.round(v * 1000), -32768, 32767))));
  }
  blobs.push(`    { "${name}", ${w}, ${h}, ${seed}, ${s.fmt}, ${s.flags}, ${s.every || 1}, ${s.strip ? 0 : s.count || s.frames.length}, ${s.strip ? 'STRIP' : s.colour ? 'COLOUR' : s.slope ? 'SLOPE' : s.lumps ? 'LUMPS' : 'BLOB'}, ${at}, ${first}, ` +
    `{ ${rgb.join(', ')} }, ${s.sheet ? sheet[0] : 0}, ${sheet.slice(1).map(f).join(', ')}, ${f(s.rough || 0)}, { ${pair.map(f).join(', ')} }, ${small(arts.indexOf(s.art || ''), 0, 11)} }`);
}
fs.writeFileSync(path.join(root, 'src/native/shapes.h'), `/* shapes.h - what the particles' pictures look like, for base.c. Written by tools/native/shapes.js from src/scene/base.js,
 * which says how each was measured: change it there. */
static const int16_t kDotCurve[][17] = {${rows(dots, 1)} };
static const struct { const char *name; uint8_t size, mips; int8_t curve[3]; uint8_t split; } kDots[] = {
    ${shapes.map(s => s.dot).join(',\n    ')} };
static const uint8_t kStripCurve[][33] = {${rows(strips, 1)} };
static const uint8_t kBlobCurve[][17] = {${rows(curves, 1)} };
static const int16_t kBlobFrame[][6] = {${rows(frames, 4)} };
enum { STRIP, BLOB, COLOUR, SLOPE, LUMPS };
static const struct {
    const char *name;
    uint16_t w, h, seed;
    uint8_t format, flags, every, frames, kind; /* every: only each so many frames are written down */
    uint16_t curve, frame;         /* the first of its curves and frames */
    uint8_t rgb[3], columns;       /* columns: of a sprite sheet, 0 for one picture */
    double fw, fh, time, rough, by[4];
    uint8_t art;                   /* how art.c draws it, or 0 */
} kShapes[] = {
${blobs.join(',\n')} };
typedef struct { uint16_t at, n; } Stops; /* of kStop: distance in thousandths, value */
static const int16_t kStop[] = {${lines(stops)} };
static const uint8_t kAround[][64] = {${rows(around, 1)} };
static const struct {
    const char *name;
    uint16_t w, h;
    uint8_t format, flags, channels;
    int8_t around;
    double field[5]; /* kind, turn, how flat, middle */
    Stops curve[4], lean;
    double by[4];
} kFields[] = {
${fields.join(',\n')} };
enum { ${ops.map(o => 'DRAW_' + o.toUpperCase()).join(', ')} };
static const uint8_t kDrawArgs[] = { ${ops.map(o => BASE_STROKES[o]).join(', ')} };
static const double kDraw[] = {${lines(strokes.map(f))} };
static const struct {
    const char *name;
    uint16_t w, h, seed;
    uint8_t format, flags, grow, columns, frames, rgb[3];
    double fw, fh, time;
    uint16_t at, n; /* its part of kDraw */
} kDrawn[] = {
${draws.join(',\n')} };
`);
console.log(fields.length + ' fields, ' + draws.length + ' drawn, ' + strokes.length + ' numbers, ' +dots.length + ' dot curves, ' + blobs.length + ' pictures, ' + frames.length + ' frames');
