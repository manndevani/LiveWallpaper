// makefonts.js - draws livewall's own two fonts for scenes: node tools/makefonts.js
//   livewall-round.ttf    round, bold lettering        livewall-segment.ttf   a digital clock's segments
// They stand in for fonts that Wallpaper Engine has and livewall can't come with (docs/BASE_FILES.md). Every letter is
// made here from lines, arcs and curves, 1000 units to the letter height; no other font's outlines are used.
'use strict';
const fs = require('fs'), path = require('path');
const sub = (a, b) => [a[0] - b[0], a[1] - b[1]], len = a => Math.hypot(a[0], a[1]) || 1;
const unit = a => [a[0] / len(a), a[1] / len(a)], cross = (a, b) => a[0] * b[1] - a[1] * b[0];
const at = (p, d, k) => [p[0] + d[0] * k, p[1] + d[1] * k];
// Where the line through a along u meets the line through b along v (null: they run alongside each other).
function meet(a, u, b, v) { const c = cross(u, v); return Math.abs(c) < 1e-3 ? null : at(a, u, cross(sub(b, a), v) / c); }

// A contour is a list of [x, y, on the curve]. Filled ones run clockwise, holes the other way.
const area = c => c.reduce((s, p, i) => s + cross(p, c[(i + 1) % c.length]), 0);
const turned = (c, hole) => (area(c) > 0) === !!hole ? c : c.slice().reverse();
const poly = (...p) => [turned(p.map(q => [q[0], q[1], 1]))];
const rect = (x0, y0, x1, y1) => poly([x0, y0], [x0, y1], [x1, y1], [x1, y0]);
const slant = (x0, y0, x1, y1, w) => poly([x0 - w / 2, y0], [x1 - w / 2, y1], [x1 + w / 2, y1], [x0 + w / 2, y0]); // cut level at both ends

// Paths: pieces of { p, u, q, v }: from p, leaving along u, to q, arriving along v.
function arc(cx, cy, rx, ry, a0, a1) {
  const n = Math.ceil(Math.abs(a1 - a0) / 30), s = Math.sign(a1 - a0), out = [];
  const pt = a => [cx + rx * Math.cos(a * Math.PI / 180), cy + ry * Math.sin(a * Math.PI / 180)];
  const dir = a => unit([-s * rx * Math.sin(a * Math.PI / 180), s * ry * Math.cos(a * Math.PI / 180)]);
  for (let i = 0; i < n; i++) { const a = a0 + (a1 - a0) * i / n, b = a0 + (a1 - a0) * (i + 1) / n; out.push({ p: pt(a), u: dir(a), q: pt(b), v: dir(b) }); }
  return out;
}
function line(...p) { return p.slice(1).map((q, i) => ({ p: p[i], u: unit(sub(q, p[i])), q, v: unit(sub(q, p[i])) })); }
function curve(p0, ...c) { // cubic curves, three points each
  const out = [];
  for (let i = 0; i < c.length; i += 3) {
    const [a, b, d] = c.slice(i, i + 3), f = t => [0, 1].map(k => (1 - t) ** 3 * p0[k] + 3 * (1 - t) ** 2 * t * a[k] + 3 * (1 - t) * t * t * b[k] + t ** 3 * d[k]);
    const g = t => unit([0, 1].map(k => (1 - t) ** 2 * (a[k] - p0[k]) + 2 * (1 - t) * t * (b[k] - a[k]) + t * t * (d[k] - b[k])));
    for (let j = 0; j < 4; j++) out.push({ p: f(j / 4), u: g(j / 4), q: f((j + 1) / 4), v: g((j + 1) / 4) });
    p0 = d;
  }
  return out;
}
function side(parts, k) { // a path moved sideways by k
  const c = [];
  parts.forEach((s, i) => {
    const p = at(s.p, [-s.u[1], s.u[0]], k), q = at(s.q, [-s.v[1], s.v[0]], k), m = meet(p, s.u, q, s.v);
    if (!i) c.push([...p, 1]);
    if (m) c.push([...m, 0]);
    c.push([...q, 1]);
  });
  return c;
}
const stroke = (w, ...parts) => { const p = parts.flat(); return [turned([...side(p, w / 2), ...side(p, -w / 2).reverse()])]; };
function ring(cx, cy, rx, ry, w) {
  const p = arc(cx, cy, rx, ry, 0, 360), a = [side(p, w / 2).slice(0, -1), side(p, -w / 2).slice(0, -1)].sort((x, y) => Math.abs(area(y)) - Math.abs(area(x)));
  return [turned(a[0]), turned(a[1], true)];
}
const half_turn = (g, x, y) => g.map(c => c.map(p => [x - p[0], y - p[1], p[2]]));

// ---- the round one: capitals 710 high, small letters 485, stems 130 and 120 wide ----
const R = {}, tall = w => rect(0, 0, w, 710), hook = arc(240, 225, 187, 187, 180, 479);
const six = [...ring(240, 225, 190, 190, 100), ...poly([235, 710], [370, 710], [225, 460], [240, 400], [90, 300], [25, 330])];
R[0] = ring(275, 357, 220, 308, 110);
R[1] = poly([0, 600], [250, 735], [250, 0], [135, 0], [135, 535], [40, 490]);
R[2] = [...stroke(120, arc(255, 462, 195, 197, 180, -43), line([397, 328], [170, 85])), ...slant(82, 0, 260, 190, 164), ...rect(90, 0, 550, 108)];
R[3] = [...poly([0, 710], [490, 710], [285, 455], [170, 345], [110, 400], [275, 605], [0, 605]), ...stroke(105, hook)];
R[4] = [...rect(365, 0, 470, 710), ...rect(100, 130, 605, 230), ...poly([0, 130], [390, 710], [470, 710], [470, 600], [365, 500], [190, 230], [190, 130])];
R[5] = [...poly([90, 710], [465, 710], [465, 600], [180, 600], [155, 450], [210, 380], [145, 315], [20, 370]), ...stroke(105, hook)];
R[6] = six; R[7] = poly([0, 710], [555, 710], [155, 0], [35, 0], [375, 600], [0, 600]);
R[8] = [...ring(227, 527, 137, 137, 106), ...ring(227, 213, 172, 172, 108)]; R[9] = half_turn(six, 480, 710);
R.A = [...poly([0, 0], [372, 735], [745, 0], [612, 0], [372, 465], [132, 0]), ...rect(170, 125, 570, 212)];
const lobe = (x, r, y0, y1) => stroke(108, line([120, y1], [x, y1]), curve([x, y1], [x + (r - x) * .7, y1], [r, (y0 + y1) / 2 + (y1 - y0) * .33], [r, (y0 + y1) / 2], [r, (y0 + y1) / 2 - (y1 - y0) * .33], [x + (r - x) * .7, y0], [x, y0]), line([x, y0], [120, y0]));
R.B = [...tall(130), ...lobe(310, 460, 350, 656), ...lobe(340, 513, 54, 350)];
R.C = stroke(120, arc(363, 352, 305, 305, 37, 331));
R.D = [...tall(130), ...stroke(110, line([120, 655], [220, 655]), curve([220, 655], [450, 655], [583, 540], [583, 355], [583, 170], [450, 55], [220, 55]), line([220, 55], [120, 55]))];
R.F = [...tall(130), ...rect(100, 600, 530, 710), ...rect(100, 297, 485, 405)]; R.E = [...R.F, ...rect(100, 0, 530, 108)];
R.G = [...stroke(120, arc(363, 352, 305, 305, 37, 325)), ...rect(400, 290, 690, 410), ...poly([570, 410], [690, 410], [690, 175], [660, 135], [560, 200], [570, 215])];
R.H = [...tall(130), ...rect(450, 0, 580, 710), ...rect(100, 297, 480, 405)]; R.I = tall(130);
R.J = stroke(125, line([252, 710], [252, 190]), curve([252, 190], [252, 90], [215, 48], [130, 48], [95, 48], [60, 52], [17, 62]));
R.K = [...tall(130), ...poly([120, 385], [410, 710], [580, 710], [255, 350], [575, 0], [410, 0], [120, 320])];
R.L = [...tall(130), ...rect(100, 0, 465, 108)];
R.M = poly([0, 0], [0, 735], [395, 295], [790, 735], [790, 0], [660, 0], [660, 385], [395, 80], [130, 385], [130, 0]);
R.N = poly([0, 0], [0, 735], [510, 270], [510, 710], [640, 710], [640, -25], [130, 440], [130, 0]);
R.O = ring(365, 352, 305, 305, 120);
R.P = [...tall(130), ...lobe(320, 486, 350, 656)];
R.Q = [...R.O, ...stroke(100, curve([165, -110], [200, -30], [260, 0], [340, -45], [430, -100], [490, -140], [570, -90], [625, -55], [650, -20], [672, 15]))];
R.R = [...R.P, ...poly([250, 300], [390, 320], [585, 0], [440, 0])];
R.S = stroke(116, curve([447, 567], [420, 625], [365, 655], [285, 655], [175, 655], [100, 600], [100, 515], [100, 430], [180, 400], [285, 355], [395, 308], [473, 265], [473, 180], [473, 95], [400, 45], [280, 45], [165, 45], [85, 90], [60, 165]));
R.T = [...rect(0, 600, 575, 710), ...rect(222, 0, 353, 650)];
R.U = stroke(125, line([63, 710], [63, 320]), curve([63, 320], [63, 130], [150, 48], [310, 48], [470, 48], [557, 130], [557, 320]), line([557, 320], [557, 710]));
R.V = poly([0, 710], [130, 710], [372, 240], [615, 710], [745, 710], [372, -25]);
R.W = poly([0, 710], [130, 710], [325, 280], [490, 735], [660, 280], [855, 710], [985, 710], [655, -25], [490, 425], [330, -25]);
R.X = [...slant(80, 0, 570, 710, 160), ...slant(570, 0, 80, 710, 160)];
R.Y = poly([0, 710], [155, 710], [345, 410], [500, 710], [630, 710], [275, 0], [140, 0], [285, 285]);
R.Z = poly([20, 710], [665, 710], [235, 108], [665, 108], [665, 0], [0, 0], [430, 600], [20, 600]);
const small = rect(0, 0, 120, 485), bowl = x => ring(x, 242, 215, 207, 108);
const arch = (x, r) => stroke(118, line([x + 60, 0], [x + 60, 250]), curve([x + 60, 250], [x + 60, 395], [x + 130, 440], [x + (r - x) * .5, 440], [r - 75, 440], [r - 60, 380], [r - 60, 250]), line([r - 60, 250], [r - 60, 0]));
R.a = [...bowl(270), ...rect(470, 0, 590, 485)]; R.b = [...tall(120), ...bowl(290)]; R.c = stroke(108, arc(260, 242, 206, 207, 42, 332));
R.d = [...bowl(270), ...rect(440, 0, 560, 710)];
R.e = [...stroke(105, arc(257, 242, 205, 207, 5, 333)), ...poly([100, 262], [420, 337], [514, 268], [505, 262], [100, 168])];
R.f = [...rect(0, 372, 340, 480), ...stroke(120, line([157, 0], [157, 545]), curve([157, 545], [157, 640], [200, 666], [265, 666], [300, 666], [325, 662], [352, 652]))];
R.g = [...ring(265, 262, 212, 190, 104), ...stroke(118, line([476, 485], [476, 10]), curve([476, 10], [476, -110], [400, -163], [280, -163], [190, -163], [110, -138], [45, -102]))];
R.h = [...tall(120), ...arch(0, 485)]; R.i = [...small, ...rect(0, 585, 120, 710)];
R.j = [...rect(175, 585, 295, 710), ...stroke(120, line([235, 485], [235, -50]), curve([235, -50], [235, -120], [190, -148], [130, -148], [90, -148], [50, -145], [15, -132]))];
R.k = [...tall(120), ...poly([110, 285], [335, 515], [480, 515], [275, 285], [485, 0], [350, 0], [200, 205], [110, 112])];
R.l = tall(120); R.m = [...small, ...arch(0, 488), ...arch(368, 855)]; R.n = [...small, ...arch(0, 485)]; R.o = ring(255, 242, 201, 201, 110);
R.p = [...rect(0, -190, 120, 485), ...bowl(320)]; R.q = [...bowl(270), ...rect(470, -190, 590, 485)];
R.r = [...small, ...stroke(118, line([60, 0], [60, 230]), curve([60, 230], [60, 370], [150, 427], [285, 430]))];
R.s = stroke(106, curve([335, 398], [310, 430], [270, 448], [215, 448], [130, 448], [90, 410], [90, 360], [90, 300], [140, 278], [215, 248], [300, 214], [350, 190], [350, 130], [350, 65], [290, 38], [210, 38], [130, 38], [70, 70], [48, 125]));
R.t = [...rect(0, 375, 340, 485), ...rect(95, 0, 220, 655)]; R.u = half_turn(R.n, 485, 485);
R.v = poly([0, 485], [130, 485], [260, 215], [390, 485], [520, 485], [260, -25]);
R.w = poly([0, 485], [130, 485], [250, 215], [410, 510], [585, 215], [695, 485], [825, 485], [597, -25], [410, 295], [225, -25]);
R.x = [...slant(78, 0, 425, 485, 156), ...slant(442, 0, 95, 485, 156)];
R.y = [...poly([0, 485], [130, 485], [265, 145], [390, 485], [520, 485], [310, -40], [200, -10]), ...stroke(112, curve([262, 10], [225, -95], [180, -152], [60, -152]))];
R.z = poly([65, 485], [540, 485], [215, 97], [500, 97], [500, 0], [0, 0], [325, 388], [65, 388]);
R['.'] = rect(0, 0, 120, 130); R[':'] = [...R['.'], ...rect(0, 355, 120, 485)]; R['!'] = [...R['.'], ...rect(0, 215, 120, 710)];
R[','] = poly([0, 130], [125, 130], [125, 25], [100, -60], [0, -125], [0, -80], [55, -35], [60, 0], [0, 0]); R[';'] = [...R[','], ...rect(0, 355, 125, 485)];
R["'"] = poly([0, 710], [120, 710], [95, 460], [25, 460]); R['"'] = [...R["'"], ...R["'"].map(c => c.map(p => [p[0] + 180, p[1], 1]))];
R['-'] = rect(0, 250, 450, 350); R['_'] = rect(0, -120, 500, -20); R['+'] = [...rect(0, 247, 450, 352), ...rect(172, 75, 278, 525)];
R['='] = [...rect(0, 140, 450, 245), ...rect(0, 355, 450, 460)]; R['/'] = poly([0, -215], [125, -215], [575, 710], [450, 710]); R['|'] = rect(0, -190, 110, 735);
R['('] = stroke(118, curve([208, 745], [15, 500], [15, 130], [208, -125])); R[')'] = half_turn(R['('], 265, 620);
R['?'] = [...rect(170, 0, 290, 130), ...stroke(112, curve([56, 530], [60, 625], [130, 675], [235, 675], [340, 675], [394, 625], [394, 545], [394, 430], [230, 430], [230, 235]))];
R['%'] = [...ring(145, 565, 95, 95, 100), ...ring(535, 135, 95, 95, 100), ...slant(70, 0, 610, 710, 140)];
R['&'] = stroke(108, curve([545, 330], [500, 130], [380, 48], [250, 48], [130, 48], [55, 110], [55, 200], [55, 340], [325, 370], [325, 545], [325, 620], [285, 660], [220, 660], [160, 660], [118, 620], [118, 560], [118, 420], [400, 220], [560, 20]));
R['\u00b0'] = ring(130, 580, 85, 85, 85); R['\u00b7'] = R['\u2022'] = rect(0, 290, 120, 420); R['\u2013'] = R['-']; R['\u2014'] = rect(0, 250, 700, 350); R['\u2019'] = R["'"]; R['\u2018'] = R["'"];

// ---- the clock's segments, every sign 625 wide ----
const across = (y, x0, x1) => poly([x0, y], [x0 + 55, y + 60], [x1 - 55, y + 60], [x1, y], [x1 - 55, y - 60], [x0 + 55, y - 60]);
const down = (x, y0, y1) => poly([x, y0], [x + 60, y0 + 55], [x + 60, y1 - 55], [x, y1], [x - 60, y1 - 55], [x - 60, y0 + 55]);
const SEG = { a: across(778, 110, 490), g: across(465, 110, 490), d: across(110, 110, 490), f: down(100, 487, 757), b: down(500, 487, 757), e: down(100, 132, 443), c: down(500, 132, 443),
  i: down(300, 520, 705), l: down(300, 182, 410), I: down(300, 487, 838), L: down(300, 50, 443), // the middle, upper and lower
  u: slant(375, 530, 500, 760, 125), v: slant(100, 130, 235, 400, 125), z: slant(130, 50, 470, 440, 130), w: slant(225, 530, 100, 760, 125), x: slant(500, 130, 365, 400, 125) }; // slanted: / above and below, \ above and below
const SIGNS = { 0: 'abcdef', 1: 'bc', 2: 'abged', 3: 'abgcd', 4: 'fgbc', 5: 'afgcd', 6: 'afgedc', 7: 'abc', 8: 'abcdefg', 9: 'abcdfg', A: 'abcefg', B: 'abcdefg', C: 'adef', D: 'abcdef', E: 'adefg', F: 'aefg',
  G: 'acdefg', H: 'bcefg', I: 'IL', J: 'bcde', K: 'efgcu', L: 'def', M: 'abcefi', N: 'abcef', O: 'abcdef', P: 'abefg', Q: 'abcdefx', R: 'abefgx', S: 'afgcd', T: 'aiL', U: 'bcdef', V: 'fbez', W: 'bcdefl', X: 'uvwx', Y: 'fbgcd', Z: 'auvd',
  '/': 'uv', '\\': 'wx', '(': 'adef', ')': 'abcd', '+': 'gil', '_': 'd', '?': 'abgl' };
const S = {};
for (const k in SIGNS) { S[k] = [...SIGNS[k]].flatMap(s => SEG[s]); if (/[A-Z]/.test(k)) S[k.toLowerCase()] = S[k]; }
S['.'] = rect(205, 50, 375, 220); S[','] = S['.']; S[':'] = [...rect(205, 170, 375, 340), ...rect(205, 510, 375, 680)]; S['-'] = across(425, 30, 585); S['\u2013'] = S['-']; S["'"] = down(300, 560, 838); S['!'] = [...S['.'], ...SEG.I.map(c => c.map(p => [p[0] - 10, p[1], 1]))];

// ---- the font file ----
const u16 = (...v) => { const b = Buffer.alloc(v.length * 2); v.forEach((x, i) => b.writeUInt16BE(x & 65535, i * 2)); return b; }, u32 = v => { const b = Buffer.alloc(4); b.writeUInt32BE(v >>> 0); return b; };
function font(file, name, glyphs, asc, desc, place) {
  const list = [{ code: 0, c: [], adv: 500 }, ...Object.keys(glyphs).map(k => ({ code: k.codePointAt(0), ...place(k, glyphs[k]) }))].sort((a, b) => a.code - b.code);
  const glyf = [], loca = [0], hmtx = []; let off = 0, box = [1e4, 1e4, -1e4, -1e4], points = 0, contours = 0, wide = 0, out = 0;
  for (const g of list) {
    const c = g.c.map(k => k.map(p => [Math.round(p[0]), Math.round(p[1]), p[2]])), all = c.flat(); let b = Buffer.alloc(0), left = 0;
    if (all.length) {
      const x = all.map(p => p[0]), y = all.map(p => p[1]), m = [Math.min(...x), Math.min(...y), Math.max(...x), Math.max(...y)], flags = [], xs = [], ys = [], end = []; let n = 0, px = 0, py = 0;
      c.forEach(k => end.push((n += k.length) - 1));
      all.forEach((p, i) => { flags.push(p[2] | (i ? 0 : 0x40)); xs.push(p[0] - px); ys.push(p[1] - py); px = p[0]; py = p[1]; }); // 0x40: contours lie over each other
      const pack = (v, small, same) => v.map((d, i) => { if (!d) { flags[i] |= same; return Buffer.alloc(0); } if (Math.abs(d) < 256) { flags[i] |= small | (d > 0 ? same : 0); return Buffer.from([Math.abs(d)]); } return u16(d); });
      const xb = pack(xs, 2, 16), yb = pack(ys, 4, 32);
      b = Buffer.concat([u16(c.length, ...m, ...end, 0), Buffer.from(flags), ...xb, ...yb]); if (b.length % 2) b = Buffer.concat([b, Buffer.alloc(1)]);
      box = [Math.min(box[0], m[0]), Math.min(box[1], m[1]), Math.max(box[2], m[2]), Math.max(box[3], m[3])]; left = m[0]; points = Math.max(points, all.length); contours = Math.max(contours, c.length); out = Math.max(out, m[2]);
    }
    glyf.push(b); off += b.length; loca.push(off / 2); hmtx.push(g.adv, left); wide = Math.max(wide, g.adv);
  }
  const map = list.slice(1).map((g, i) => [g.code, i + 1]), runs = []; // one run per stretch of codes that follow each other
  for (const [c, g] of map) { const r = runs[runs.length - 1]; if (r && r.end === c - 1) r.end = c; else runs.push({ start: c, end: c, g }); }
  runs.push({ start: 65535, end: 65535, g: 0 });
  const n = runs.length, p2 = 2 ** Math.floor(Math.log2(n)), sub4 = Buffer.concat([u16(4, 16 + n * 8, 0, n * 2, p2 * 2, Math.log2(p2), (n - p2) * 2), u16(...runs.map(r => r.end)), u16(0), u16(...runs.map(r => r.start)), u16(...runs.map(r => r.g - r.start)), u16(...runs.map(() => 0))]);
  const texts = { 0: 'Drawn for livewall by tools/makefonts.js. MIT License.', 1: name, 2: 'Regular', 3: name, 4: name, 5: 'Version 1.0', 6: name.replace(/ /g, '') }, tb = Object.entries(texts).map(([i, t]) => [+i, Buffer.from(t, 'utf16le').swap16()]); let o = 0;
  const names = Buffer.concat([u16(0, tb.length, 6 + tb.length * 12), ...tb.map(([i, b]) => { const r = u16(3, 1, 0x409, i, b.length, o); o += b.length; return r; }), ...tb.map(t => t[1])]);
  const T = {
    'OS/2': Buffer.concat([u16(4, 600, 600, 5, 0, 650, 600, 0, 75, 650, 600, 0, 350, 50, 250, 0), Buffer.alloc(10), Buffer.alloc(16), Buffer.from('LWLL'), u16(0x40, map[0][0], map[map.length - 1][0], asc, desc, 0, asc, -desc), Buffer.alloc(8), u16(485, 710, 0, 32, 1)]),
    cmap: Buffer.concat([u16(0, 1, 3, 1), u32(12), sub4]), glyf: Buffer.concat(glyf),
    head: Buffer.concat([u32(0x10000), u32(0x10000), u32(0), u32(0x5F0F3CF5), u16(3, 1000), Buffer.alloc(16), u16(...box, 0, 8, 2, 0, 0)]),
    hhea: Buffer.concat([u32(0x10000), u16(asc, desc, 0, wide, box[0], 0, out, 1, 0, 0, 0, 0, 0, 0, 0, list.length)]), hmtx: u16(...hmtx), loca: u16(...loca),
    maxp: Buffer.concat([u32(0x10000), u16(list.length, points, contours, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0)]), name: names, post: Buffer.concat([u32(0x30000), u32(0), u16(-100, 50), Buffer.alloc(20)]) };
  const sum = b => { let s = 0; for (let i = 0; i < b.length; i += 4) s = (s + b.readUInt32BE(i)) >>> 0; return s; }, pad = b => Buffer.concat([b, Buffer.alloc(-b.length & 3)]);
  const tags = Object.keys(T).sort(), k = tags.length, q = 2 ** Math.floor(Math.log2(k)); let where = 12 + k * 16; const dir = [], body = [];
  for (const t of tags) { const b = pad(T[t]); dir.push(Buffer.from(t), u32(sum(b)), u32(where), u32(T[t].length)); if (t === 'head') T.at = where; body.push(b); where += b.length; }
  const all = Buffer.concat([u32(0x10000), u16(k, q * 16, Math.log2(q), (k - q) * 16), ...dir, ...body]); all.writeUInt32BE((0xB1B0AFBA - sum(all)) >>> 0, T.at + 8);
  fs.writeFileSync(path.join(__dirname, '../src/scene/fonts', file), all); console.log(file, all.length, 'bytes,', list.length, 'signs');
}
const right = c => Math.max(...c.flat().map(p => p[0]));
R[' '] = []; S[' '] = [];
font('livewall-round.ttf', 'livewall Round', R, 961, -239, (k, c) => {
  if (k === ' ') return { c, adv: 240 };
  const gap = /[a-z]/.test(k) ? 38 : 50;
  return { c: c.map(p => p.map(q => [q[0] + gap, q[1], q[2]])), adv: Math.round(right(c) + 2 * gap) };
});
font('livewall-segment.ttf', 'livewall Segment', S, 848, -142, (k, c) => ({ c, adv: 625 }));
