'use strict';
// SceneScript for the scene player. What this file uses at run time (scene, nodes, world, time, screen,
// pointerScene, val, vec, num, missing, report) is in values.js and src/native/host.js, or comes from C (script.c).
//
// Written from Wallpaper Engine's public SceneScript docs (docs.wallpaperengine.io, scene > SceneScript,
// and its type definitions file). A script is bound to one value of the scene (a layer's origin, an
// effect's visibility, a shader value, a scene setting). It is a small JavaScript module: init(value)
// runs once, update(value) every frame and returns the new value, applyUserProperties(changed) gets
// the scene's settings, and the cursor* functions get clicks on its layer.
//
// Scripts run in the sandboxed scene helper, with no files and no network. Nothing a
// script asks for can start a program (engine.openUserShortcut does nothing).

const DEG = 180 / Math.PI;

// ---- vectors: every method returns a new vector; x, y, z, w can be set directly -------------------

function vecClass(K) {
  const C = class {
    constructor(a, ...rest) {
      let v;
      if (a == null) v = [];
      else if (typeof a === 'string') v = a.trim().split(/\s+/).map(Number);
      else if (typeof a === 'object') v = K.map(k => a[k]).concat(rest);
      else if (!rest.length) v = K.map(() => +a);
      else v = [a, ...rest];
      K.forEach((k, i) => { this[k] = +v[i] || 0; });
    }
  };
  const P = C.prototype;
  const make = vals => { const o = Object.create(P); K.forEach((k, i) => { o[k] = vals[i]; }); return o; };
  const parts = v => typeof v === 'number' ? K.map(() => v) : K.map(k => +(v && v[k]) || 0);
  const each = f => function (...args) { const bs = args.map(parts); return make(K.map((k, i) => f(this[k], ...bs.map(b => b[i])))); };
  Object.assign(P, {
    add: each((a, b) => a + b), subtract: each((a, b) => a - b), multiply: each((a, b) => a * b), divide: each((a, b) => a / b),
    min: each((a, b) => Math.min(a, b)), max: each((a, b) => Math.max(a, b)), abs: each(Math.abs), sign: each(Math.sign), round: each(Math.round),
    floor: each(Math.floor), ceil: each(Math.ceil), fract: each(a => a - Math.floor(a)), negate: each(a => -a),
    mod: each((a, b) => a - b * Math.floor(a / b)), step: each((a, e) => a < e ? 0 : 1),
    clamp: each((a, lo, hi) => Math.max(lo, Math.min(hi, a))),   // lo wins when lo > hi, as in WE
    mix: each((a, b, t) => a + (b - a) * t),
    smoothStep: each((a, lo, hi) => { const t = Math.min(1, Math.max(0, (a - lo) / (hi - lo))); return t * t * (3 - 2 * t); }),
    dot(o) { const b = parts(o); return K.reduce((s, k, i) => s + this[k] * b[i], 0); },
    lengthSqr() { return this.dot(this); },
    length() { return Math.sqrt(this.lengthSqr()); },
    distanceSqr(o) { return this.subtract(o).lengthSqr(); },
    distance(o) { return this.subtract(o).length(); },
    normalize() { return this.divide(this.length()); },
    copy() { return make(K.map(k => this[k])); },
    equals(o) { const b = parts(o); return K.every((k, i) => Math.abs(this[k] - b[i]) <= 1e-5); },
    isFinite() { return K.every(k => Number.isFinite(this[k])); },
    reflect(n) { return this.subtract(make(parts(n)).multiply(2 * this.dot(n))); },
    project(o) { const b = make(parts(o)); return b.multiply(this.dot(b) / b.dot(b)); },
    toString() { return K.map(k => this[k]).join(' '); },
    toConfigString() { return this.toString(); },
  });
  return C;
}
const Vec2 = vecClass(['x', 'y']), Vec3 = vecClass(['x', 'y', 'z']), Vec4 = vecClass(['x', 'y', 'z', 'w']);
Object.assign(Vec2.prototype, {
  perpendicular() { return new Vec2(this.y, -this.x); },
  angle() { return Math.atan2(this.y, this.x) * DEG; },
  angleBetween(o) { return Math.atan2(this.x * o.y - this.y * o.x, this.x * o.x + this.y * o.y) * DEG; },
  rotate(deg) { const a = deg / DEG, c = Math.cos(a), s = Math.sin(a); return new Vec2(this.x * c - this.y * s, this.x * s + this.y * c); },
});
Object.assign(Vec3.prototype, {
  cross(o) { return new Vec3(this.y * o.z - this.z * o.y, this.z * o.x - this.x * o.z, this.x * o.y - this.y * o.x); },
  angleBetween(o) { const d = this.length() * new Vec3(o).length(); return d ? Math.acos(Math.max(-1, Math.min(1, this.dot(o) / d))) * DEG : 0; },
  refract(n, eta) {
    const d = this.dot(n), k = 1 - eta * eta * (1 - d * d);
    return k < 0 ? new Vec3(0) : this.multiply(eta).subtract(new Vec3(n).multiply(eta * d + Math.sqrt(k)));
  },
  // y is up: theta is measured from the y axis and phi turns in the x-z plane (as Wallpaper Engine's
  // own assets/scripts/jsclasses/baseclasses.js does it, compared on random vectors 2026-12-13)
  toSpherical() { const r = this.length(); return r ? new Vec3(r, Math.acos(this.y / r) * DEG, Math.atan2(this.z, this.x) * DEG) : new Vec3(0, 0, 0); },
});
Vec3.fromSpherical = (r, theta, phi) => {
  const t = theta / DEG, p = phi / DEG;
  return new Vec3(r * Math.sin(t) * Math.cos(p), r * Math.cos(t), r * Math.sin(t) * Math.sin(p));
};

// Plain numbers for our own state, from a vector, an {x,y,z} object, a "x y z" string or a number.
function arr(v, n) {
  if (v == null) return null;
  if (typeof v === 'number' || typeof v === 'boolean') return new Array(n).fill(+v);
  if (typeof v === 'string') { const a = v.trim().split(/\s+/).map(parseFloat); while (a.length < n) a.push(0); return a.slice(0, n); }
  return ['x', 'y', 'z', 'w'].slice(0, n).map(k => +v[k] || 0);
}
// ---- matrices: Mat3 (places and turns in the plane) and Mat4 ------------------------------------
// Numbers column by column in m. Angles in degrees; a layer's three are applied around x, then y, then z. Every
// method returns a new matrix. Written from the manual; results compared with Wallpaper Engine's own (2026-12-27).

const turned = (a, b, deg) => { const c = Math.cos(deg / DEG), s = Math.sin(deg / DEG); return [a.map((x, i) => x * c + b[i] * s), b.map((x, i) => x * c - a[i] * s)]; };
function matClass(D) {
  const V = D === 3 ? Vec2 : Vec3, S = D - 1, spots = [...Array(D * D).keys()];
  const at = (m, c) => m.slice(c * D, c * D + D), xyz = v => ['x', 'y', 'z', 'w'].map(k => +v[k] || 0);
  const by = (m, v) => Array.from({ length: D }, (_, r) => v.reduce((s, x, c) => s + m[c * D + r] * x, 0));
  const sizes = v => typeof v === 'number' ? [v, v, v] : [v.x, v.y, v.z];
  // The matrix and the one that undoes it, by turning the first into the plain one row by row; and its determinant.
  const undo = m => {
    const a = Array.from({ length: D }, (_, r) => spots.slice(0, D).map(c => m[c * D + r]).concat(spots.slice(0, D).map(c => +(c === r))));
    let det = 1;
    for (let c = 0; c < D; c++) {
      let p = c;
      for (let r = c + 1; r < D; r++) if (Math.abs(a[r][c]) > Math.abs(a[p][c])) p = r;
      if (p !== c) { [a[p], a[c]] = [a[c], a[p]]; det = -det; }
      const d = a[c][c];
      det *= d;
      a[c] = a[c].map(x => x / d);
      a.forEach((row, r) => { if (r !== c) { const k = row[c]; a[r] = row.map((x, i) => x - k * a[c][i]); } });
    }
    return { det, m: spots.map(i => a[i % D][D + Math.floor(i / D)]) };
  };
  return class M {
    constructor(a) {
      const m = a instanceof M ? a.m : typeof a === 'string' ? a.trim().split(/\s+/).map(Number) : a;
      this.m = Array.isArray(m) && m.length === D * D ? m.slice() : spots.map(i => +(i % (D + 1) === 0));
    }
    static identity() { return new M(); }
    static fromTranslation(v) { return new M().translation(new V(v.x, v.y, v.z)); }
    static fromScale(v) { return new M().scale(v); }
    static compose(place, turn, size) { return M.fromTranslation(place).multiply(D === 3 ? M.fromRotation(turn) : M.fromEuler(turn)).scale(size); }
    static fromBasis(...axes) { return new M(new M().m.map((x, i) => { const c = Math.floor(i / D); return c < S ? i % D < S ? xyz(axes[c])[i % D] : 0 : x; })); }
    column(c) { const a = at(this.m, c); return new Vec3(a[0], a[1], a[2]); }
    right() { return this.column(0); }
    up() { return this.column(1); }
    forward() { return this.column(2); }
    translation(v) {
      if (v instanceof Vec2 || v instanceof Vec3) { xyz(v).slice(0, S).forEach((x, i) => { this.m[S * D + i] = x; }); return this; }
      return new V(...at(this.m, S).slice(0, S));
    }
    add(o) { return new M(this.m.map((x, i) => x + o.m[i])); }
    subtract(o) { return new M(this.m.map((x, i) => x - o.m[i])); }
    multiply(o) {
      if (typeof o === 'number') return new M(this.m.map(x => x * o));
      if (o instanceof M) return new M([].concat(...spots.slice(0, D).map(c => by(this.m, at(o.m, c)))));
      return toVec(by(this.m, xyz(o).slice(0, D)));
    }
    translate(v) { return this.multiply(M.fromTranslation(v)); }
    rotate(deg, axis) { return this.multiply(M.fromRotation(deg, axis)); }
    scale(v) { const k = sizes(v); return new M(this.m.map((x, i) => { const c = Math.floor(i / D); return c < S ? x * k[c] : x; })); }
    transformPoint(v) { return new V(...by(this.m, [...xyz(v).slice(0, S), 1]).slice(0, S)); }
    transformDirection(v) { return new V(...by(this.m, [...xyz(v).slice(0, S), 0]).slice(0, S)); }
    transpose() { return new M(this.m.map((x, i) => this.m[(i % D) * D + Math.floor(i / D)])); }
    inverse() { return new M(undo(this.m).m); }
    determinant() { const d = undo(this.m).det; return d === d ? d : 0; }
    copy() { return new M(this); }
    equals(o) { return o instanceof M && this.m.every((x, i) => Math.abs(x - o.m[i]) < 1e-5); }
    toString() { return this.m.join(' '); }
    toConfigString() { return this.toString(); }
    // Its place, turn and size. One that mirrors has a negative first size.
    decompose() {
      const axes = spots.slice(0, S).map(c => at(this.m, c).slice(0, S)), size = axes.map(a => Math.hypot(...a));
      const flat = D === 3 ? this.m[0] * this.m[4] - this.m[3] * this.m[1] : this.right().cross(this.up()).dot(this.forward());
      if (flat < 0) size[0] = -size[0];
      const pure = M.fromBasis(...axes.map((a, c) => toVec(size[c] ? a.map(x => x / size[c]) : a)));
      return { translation: this.translation(), rotation: D === 3 ? size[0] ? Math.atan2(pure.m[1], pure.m[0]) * DEG : 0 : pure.extractEuler(), scale: new V(...size) };
    }
  };
}
const Mat3 = matClass(3), Mat4 = matClass(4);
Object.assign(Mat3, {
  fromRotation(deg) { const [x, y] = turned([1, 0, 0], [0, 1, 0], deg); return new Mat3([...x, ...y, 0, 0, 1]); },
  fromMat4: m => new Mat3([0, 1, 2, 4, 5, 6, 8, 9, 10].map(i => m.m[i])),
});
Mat3.prototype.angle = function () { return Math.atan2(this.m[0], -this.m[1]) * DEG; };
Object.assign(Mat4, {
  // Each column is the axis' part along the turning axis, which stays, and the rest, which turns.
  fromRotation(deg, axis) {
    const a = new Vec3(axis).normalize(), c = Math.cos(deg / DEG), s = Math.sin(deg / DEG);
    return Mat4.fromBasis(...[[1, 0, 0], [0, 1, 0], [0, 0, 1]].map(e => { const v = toVec(e); return v.multiply(c).add(a.cross(v).multiply(s)).add(a.multiply(a.dot(v) * (1 - c))); }));
  },
  fromEuler(x, y, z) {
    const a = typeof x === 'object' ? x : { x, y, z };
    let X = [1, 0, 0], Y = [0, 1, 0], Z = [0, 0, 1];
    [X, Y] = turned(X, Y, a.z); [Z, X] = turned(Z, X, a.y); [Y, Z] = turned(Y, Z, a.x);
    return Mat4.fromBasis(toVec(X), toVec(Y), toVec(Z));
  },
  lookAt(eye, center, up) {
    const back = eye.subtract(center).normalize(), side = new Vec3(up).cross(back).normalize();
    const m = Mat4.fromBasis(side, back.cross(side), back).transpose();
    return m.translation(m.transformDirection(eye).negate());
  },
});
Object.assign(Mat4.prototype, {
  extractEuler() {
    const m = this.m, z = Math.atan2(m[1], m[0]), s = Math.sin(z), c = Math.cos(z);
    return new Vec3(Math.atan2(s * m[8] - c * m[9], c * m[5] - s * m[4]) * DEG, Math.atan2(-m[2], Math.hypot(m[6], m[10])) * DEG, z * DEG);
  },
  normalMatrix() { return Mat3.fromMat4(this).inverse().transpose(); },
});

// ---- turning a layer (read from the program, 2026-12-27) ----------------------------------------

const turnOf = n => Mat4.fromEuler(n.angles[0] * DEG, n.angles[1] * DEG, n.angles[2] * DEG);
function turnTo(n, m) { const a = m.extractEuler(); if (a.isFinite()) n.angles = [a.x / DEG, a.y / DEG, a.z / DEG]; }
// The turn with which a layer at its place looks at a point (both as its parent sees them): its z axis points there, a
// camera's away from it. level: the turn keeps it upright. null: it is there already, or looks along "up".
function towards(n, center, up, level) {
  const u = up == null ? new Vec3(0, 1, 0) : new Vec3(up), here = toVec(n.origin);
  let way = new Vec3(center).subtract(here);
  if (level) way = way.subtract(u.multiply(way.dot(u)));
  if (!(way.lengthSqr() > 1.1920928955078125e-7)) return null;
  const m = Mat4.lookAt(here, n.o.camera != null ? here.add(way) : here.subtract(way), u);
  return m.right().isFinite() && m.right().length() > 0 ? Mat4.fromBasis(...[0, 1, 2].map(r => new Vec3(m.m[r], m.m[4 + r], m.m[8 + r]))) : null;
}
// Part of the way from one turn to another, at most so many degrees.
function turnPart(from, to, deg) {
  const d = from.transpose().multiply(to), e = d.m, cos = Math.max(-1, Math.min(1, (e[0] + e[5] + e[10] - 1) / 2)), all = Math.acos(cos) * DEG;
  if (deg >= all) return to;
  let axis = new Vec3(e[6] - e[9], e[8] - e[2], e[1] - e[4]);
  if (axis.length() < 1e-4) {                  // half a turn: any of the matrix' long columns is the axis
    const a = [0, 1, 2].map(c => d.column(c).add(toVec([+(c === 0), +(c === 1), +(c === 2)])));
    axis = a.reduce((p, q) => q.length() > p.length() ? q : p);
  }
  return from.rotate(deg, axis);
}
function lookSmooth(n, center, speed, up, level) {
  const most = speed === undefined ? 360 : +speed;
  if (!(most >= 0 && most < Infinity)) throw new Error('Turn speed must be a finite non-negative number.');
  const to = towards(n, center, up, level), step = most * scripts.dt;
  if (to && step > 0) turnTo(n, turnPart(turnOf(n), to, step));
}
// Where a layer stands without what the mouse and the screen's edges add, and its turn alone.
function standing(n) {
  const own = Mat4.compose(toVec(n.origin), toVec(n.angles.map(a => a * DEG)), toVec(n.scale)), turn = turnOf(n);
  if (!n.parent || n.parent.dead) return { m: own, turn };
  const up = standing(n.parent), spot = N.spotPlace(n.at);
  return { m: (spot ? up.m.multiply(new Mat4(spot)) : up.m).multiply(own), turn: up.turn.multiply(turn) };
}
// thisLayer.setParent(parent, stay) or (parent, attachment, stay). stay: the layer keeps its place on the screen; on an
// attachment (a point of a jointed figure) it goes to that point instead.
function setParent(n, to, a, b) {
  const p = nodeOf(to), stay = a === true || b === true, spot = p && (typeof a === 'number' || typeof a === 'string') ? N.spot(p.at, a) : -1;
  for (let q = p; q; q = q.parent) if (q === n) throw new Error('Invalid parent configuration.');
  const was = stay && spot < 0 ? standing(n) : null, size = toVec(n.scale);
  n.parent = p;
  N.spotSet(n.at, spot);
  if (!stay) return;
  if (spot >= 0) { n.origin = [0, 0, 0]; n.angles = [0, 0, 0]; return; }
  const up = p ? standing(p) : { m: new Mat4(), turn: new Mat4() };
  const o = up.m.inverse().multiply(was.m).translation();
  if (o.isFinite()) n.origin = [o.x, o.y, o.z];
  turnTo(n, up.turn.transpose().multiply(was.turn));
  const one = turnOf(n), k = [0, 1, 2].map(c => {
    const before = was.m.column(c).length(), now = up.m.multiply(one).column(c).length();
    return now > 1.1920928955078125e-7 ? before / now : before;
  });
  n.scale = [size.x < 0 ? -k[0] : k[0], size.y < 0 ? -k[1] : k[1], size.z < 0 ? -k[2] : k[2]];
}
// An attachment's place in the scene; the layer's own when it has none of that name or number.
function spotOf(n, which) {
  const m = new Mat4(Array.from(world(n).m4)), at = N.spotPlace(n.at, which);
  return at ? m.multiply(new Mat4(at)) : m;
}

// What a script gives for a place, a size or a colour: Wallpaper Engine takes a number or an object with x, y and z, and leaves
// the value as it was for anything else (a text such as "1 0 0", a list, true). Likewise only a number for a number and
// only true or false for a switch.
const given = (v, n) => typeof v === 'number' || (v && typeof v === 'object' && typeof v.x === 'number') ? arr(v, n) : null;
const toVec = a => a.length === 2 ? new Vec2(a[0], a[1]) : a.length === 3 ? new Vec3(a[0], a[1], a[2]) : new Vec4(a[0], a[1], a[2], a[3]);

// ---- the modules a script can import -----------------------------------------------------------

const WEMath = Object.freeze({
  deg2rad: Math.PI / 180, rad2deg: DEG,
  smoothStep(lo, hi, v) { const t = Math.min(1, Math.max(0, (v - lo) / (hi - lo))); return t * t * (3 - 2 * t); },
  mix(a, b, t) { return a + (b - a) * t; },
});
const WEColor = Object.freeze({
  hsv2rgb(c) {
    const h = ((c.x % 1) + 1) % 1 * 6, s = c.y, v = c.z, k = n => (n + h) % 6;
    const f = n => v - v * s * Math.max(0, Math.min(k(n), 4 - k(n), 1));
    return new Vec3(f(5), f(3), f(1));
  },
  rgb2hsv(c) {
    const r = c.x, g = c.y, b = c.z, mx = Math.max(r, g, b), d = mx - Math.min(r, g, b);
    let h = 0;
    if (d) h = mx === r ? ((g - b) / d + 6) % 6 : mx === g ? (b - r) / d + 2 : (r - g) / d + 4;
    return new Vec3(h / 6, mx ? d / mx : 0, mx);
  },
  normalizeColor(c) { return new Vec3(c).divide(255); },
  expandColor(c) { return new Vec3(c).multiply(255); },
});
const WEVector = Object.freeze({
  angleVector2(deg) { const a = deg / DEG; return new Vec2(Math.cos(a), Math.sin(a)); },
  vectorAngle2(v) { return Math.atan2(v.y, v.x) * DEG; },
});
const MODULES = { WEMath, WEColor, WEVector };   // used when the scene carries no copy of its own

// ---- the script library scenes expect (Wallpaper Engine keeps it in its assets folder) ---------
// assets/scripts/jsclasses/baseclasses.js holds the event classes (MediaPlaybackEvent...)
// and the constant tables (IMaterial, ITextLayer...); assets/scripts/jsmodules/<name>.js holds the
// modules a script imports (wemath, wecolor, wevector, quickeffects). livewall's own versions of
// these files are in base.js (read through getFile, like every other file). The vector classes
// stay ours (they give WE's results: compared on random vectors, 2026-12-13), and they are what the
// borrowed classes see as Vec2, Vec3 and Vec4.
const library = { globals: {}, modules: {}, made: {} };
const importsOf = src => [...src.matchAll(/\bfrom\s*['"]([\w.-]+)['"]/g)].map(m => m[1]);
async function prepareScripts() {
  const srcs = [];
  JSON.stringify(scene, (k, v) => { if (k === 'script' && typeof v === 'string') srcs.push(v); return v; });
  if (!srcs.length) return;
  const base = await getText('scripts/jsclasses/baseclasses.js');
  if (base) {
    const part = (from, to) => { const a = base.search(from), b = base.search(to); return a >= 0 && b > a ? base.slice(a, b) : ''; };
    const run = code => {
      const names = [...code.matchAll(/^ ?(?:class|const)\s+(\w+)/gm)].map(m => m[1]);
      if (!names.length) return;
      try {
        Object.assign(library.globals, new Function('Vec2', 'Vec3', 'Vec4', '_Epsilon', 'deg2rad', 'rad2deg',
          code + '\nreturn {' + names.join(', ') + '};')(Vec2, Vec3, Vec4, 1e-5, 1 / DEG, DEG));
      } catch (e) { noteOnce('script library: ' + e.message); }
    };
    run(part(/^class AnimationEvent\b/m, /^function stringifyAdapter\b/m));   // events and constants
    for (const k of Object.keys(library.globals)) if (API.includes(k) || !/^[A-Z]\w*$/.test(k)) delete library.globals[k];
  }
  const queue = srcs.flatMap(importsOf);
  while (queue.length) {
    const name = queue.shift();
    if (name in library.modules) continue;
    library.modules[name] = await getText('scripts/jsmodules/' + name.toLowerCase() + '.js');
    if (library.modules[name]) queue.push(...importsOf(library.modules[name]));
  }
}

// ---- script properties: createScriptProperties().addSlider({...})...finish() -------------------

function createScriptProperties() {
  const defs = [];
  const b = new Proxy({}, {
    get(_, k) {
      if (k === 'finish') return () => {
        const out = {};
        for (const d of defs) {
          let v = d.value;
          if (v === undefined && d.options && d.options[0]) v = d.options[0].value;
          if (d.kind === 'color') v = new Vec3(v == null ? '1 1 1' : v);
          out[d.name] = v;
        }
        Object.defineProperty(out, '__defs', { value: defs });
        return out;
      };
      if (typeof k === 'string' && k.startsWith('add')) return o => { defs.push({ ...o, kind: k.slice(3).toLowerCase() }); return b; };
      return undefined;
    },
  });
  return b;
}
// The values saved in the scene ("scriptproperties"), which may be tied to a scene setting.
function applySaved(props, saved) {
  if (!props || !props.__defs || !saved) return;
  for (const d of props.__defs) {
    if (!(d.name in saved)) continue;
    const v = val(saved[d.name]);
    if (v == null) continue;
    props[d.name] = d.kind === 'color' ? new Vec3(v) : d.kind === 'slider' ? +v : d.kind === 'checkbox' ? !!v : v;
  }
}

// ---- turning a module into a function ----------------------------------------------------------

const API = ['engine', 'thisScene', 'thisLayer', 'thisObject', 'input', 'shared', 'localStorage', 'console',
  'createScriptProperties', 'Vec2', 'Vec3', 'Vec4', 'Mat3', 'Mat4', '__module'];
const compiled = new Map();
function compile(src) {
  if (compiled.has(src)) return compiled.get(src);
  const names = new Set();
  let body = src
    // Also minified ("import*as m from'WEMath'") and after other code on the same line.
    .replace(/(^|[;}\s])import\s*\*\s*as\s+([\w$]+)\s*from\s*['"]([^'"]+)['"];?/g, (m, pre, id, mod) => `${pre}const ${id} = __module(${JSON.stringify(mod)});`)
    .replace(/(^|[;}\s])import\s*\{([^}]*)\}\s*from\s*['"]([^'"]+)['"];?/g, (m, pre, list, mod) => `${pre}const {${list.replace(/\bas\b/g, ':')}} = __module(${JSON.stringify(mod)});`)
    .replace(/\bexport\s+(?:default\s+)?(async\s+function\*?|function\*?|class|let|var|const)\s+(\w+)/g, (m, kw, id) => { names.add(id); return kw + ' ' + id; });
  // An export found inside a comment or a string names nothing: typeof keeps its getter from throwing.
  body += '\nreturn {' + [...names].map(n => `get ${n}() { return typeof ${n} === 'undefined' ? undefined : ${n}; }`).join(', ') + '};';
  let f = null;
  try { f = new Function(...API, ...Object.keys(library.globals), body); } catch (e) { f = e; }
  compiled.set(src, f);
  return f;
}

// ---- the runtime -------------------------------------------------------------------------------

const scripts = {
  bindings: [], shared: {}, t: 0, dt: 0, down: false, press: null, hover: null, tasks: [], dead: [], started: false,
};
function scriptError(b, what, e) {
  const msg = (b ? b.where + ' ' : '') + what + ': ' + (e && e.message || e);
  if (report.scriptErrors.length < 30 && !report.scriptErrors.includes(msg)) report.scriptErrors.push(msg);
}
const has = (b, fn) => !!b.mod && !b.off.has(fn) && typeof b.mod[fn] === 'function';
function call(b, fn, ...args) {
  if (!b.mod || b.off.has(fn)) return undefined;
  try {
    const f = b.mod[fn];
    return typeof f === 'function' ? f(...args) : undefined;
  } catch (e) { b.off.add(fn); scriptError(b, fn, e); return undefined; }
}

const storage = {
  LOCATION_SCREEN: 'screen', LOCATION_GLOBAL: 'global', mem: new Map(),
  key(k, loc) { return 'livewall-scene|' + (loc === 'global' ? 'global' : 'screen') + '|' + sceneUrl + '|' + k; },
  get(k, loc) {
    let s = null;
    try { s = window.localStorage.getItem(this.key(k, loc)); } catch { s = this.mem.get(this.key(k, loc)); }
    if (s == null) return undefined;
    try { return JSON.parse(s); } catch { return undefined; }
  },
  set(k, v, loc) {
    const s = JSON.stringify(v);
    try { window.localStorage.setItem(this.key(k, loc), s); } catch { this.mem.set(this.key(k, loc), s); }
  },
  delete(k, loc) { try { window.localStorage.removeItem(this.key(k, loc)); } catch { this.mem.delete(this.key(k, loc)); } return true; },
  clear(loc) {
    const p = this.key('', loc);
    try { for (let i = window.localStorage.length - 1; i >= 0; i--) { const k = window.localStorage.key(i); if (k.startsWith(p)) window.localStorage.removeItem(k); } }
    catch { for (const k of [...this.mem.keys()]) if (k.startsWith(p)) this.mem.delete(k); }
    return true;
  },
};
const scriptStorage = Object.freeze({
  LOCATION_SCREEN: 'screen', LOCATION_GLOBAL: 'global',
  get: (k, loc) => storage.get(k, loc), set: (k, v, loc) => storage.set(k, v, loc),
  delete: (k, loc) => storage.delete(k, loc), clear: loc => storage.clear(loc),
});
// An ordinary object, shared by all scripts as in Wallpaper Engine: scripts may replace its functions
// (Lucy (3521337568) sets console.log to do nothing).
const scriptConsole = {
  log: (...a) => console.log('[scene script]', ...a), info: (...a) => console.info('[scene script]', ...a),
  warn: (...a) => console.warn('[scene script]', ...a), error: (...a) => console.error('[scene script]', ...a),
};

// The scene's settings, as a script sees them: colours as vectors, the rest as stored.
function userProperties(only) {
  const out = {};
  for (const [k, p] of Object.entries(props)) {
    if (only && !only.has(k)) continue;
    if (!p || !('value' in p)) continue;
    out[k] = p.type === 'color' ? new Vec3(p.value) : p.value;
  }
  return out;
}

const noted = new Set();
function noteOnce(what) { if (!noted.has(what)) { noted.add(what); missing(what); } }

const engine = {
  get frametime() { return scripts.dt; },
  get runtime() { return scripts.t; },
  get timeOfDay() { return dayFraction(); },
  get canvasSize() { const op = val(scene.general.orthogonalprojection); return op ? new Vec2(op.width, op.height) : new Vec2(0, 0); },
  get screenResolution() { return new Vec2(screen.w, screen.h); },
  get userProperties() { return userProperties(); },
  AUDIO_RESOLUTION_16: 16, AUDIO_RESOLUTION_32: 32, AUDIO_RESOLUTION_64: 64,
  isDesktopDevice: () => true, isMobileDevice: () => false, isWallpaper: () => true, isScreensaver: () => false,
  isRunningInEditor: () => false, isPortrait: () => screen.h > screen.w, isLandscape: () => screen.w >= screen.h,
  openUserShortcut() { noteOnce('script: user shortcut (livewall never starts programs)'); return false; },
  registerAsset(file, precache) { return { file: String(file), __asset: true }; },
  registerAudioBuffers(n) { report.audio = true; return audio.sets[n] || audio.sets[16]; },   // live: audio.js fills them each frame
  setTimeout(cb, ms) { const h = scriptTimers.setTimeout(() => { try { cb(); } catch (e) { scriptError(null, 'setTimeout', e); } }, ms || 0); return () => scriptTimers.clearTimeout(h); },
  setInterval(cb, ms) {
    if (!(ms > 0)) return null;
    const h = scriptTimers.setInterval(() => { try { cb(); } catch (e) { scriptError(null, 'setInterval', e); } }, ms);
    return () => scriptTimers.clearInterval(h);
  },
  animate(obj, prop, ...rest) {
    const opts = rest.pop() || {}, to = rest.pop(), from = rest.length ? rest[0] : obj[prop];
    const dur = opts.seconds != null ? +opts.seconds : (+opts.milliseconds || 0) / 1000;
    const delay = opts.delayseconds != null ? +opts.delayseconds : (+opts.delaymilliseconds || 0) / 1000;
    const ease = { 1: t => t * t, 2: t => t * (2 - t), 3: t => t < 0.5 ? 2 * t * t : 1 - 2 * (1 - t) * (1 - t) }[opts.easing] || (t => t);
    const task = { t: -delay, done: false };
    task.step = dt => {
      task.t += dt;
      if (task.t < 0) return;
      const k = dur > 0 ? Math.min(1, task.t / dur) : 1, e = ease(k);
      obj[prop] = typeof from === 'number' ? from + (to - from) * e : new Vec4(from).mix(new Vec4(to), e);
      if (k >= 1) { task.done = true; if (opts.onComplete) try { opts.onComplete(); } catch (err) { scriptError(null, 'animate', err); } }
    };
    scripts.tasks.push(task);
    return () => { if (!task.done) { task.done = true; if (opts.onCancelled) try { opts.onCancelled(); } catch (err) { scriptError(null, 'animate', err); } } };
  },
  isObjectValid(o) { return !!o && !(o.__node && o.__node.dead); },
};
const IEngineAnimationOptions = { EASING_LINEAR: 0, EASING_EASE_IN: 1, EASING_EASE_OUT: 2, EASING_EASE_IN_OUT: 3 };
engine.IEngineAnimationOptions = IEngineAnimationOptions;

const input = {
  get cursorWorldPosition() { const p = pointerScene(); return new Vec3(p[0], p[1], p[2] || 0); },
  get cursorScreenPosition() { return new Vec2(pointer[0] * screen.w, pointer[1] * screen.h); },
  get cursorLeftDown() { return scripts.down; },
};

// ---- what a script sees of layers, effects, materials and the scene -----------------------------

function layerApi(n) {
  if (n.api) return n.api;
  const api = {};
  const v3 = key => ({ get: () => new Vec3(n[key][0], n[key][1], n[key][2]), set: v => { const a = given(v, 3); if (a) n[key] = a; }, enumerable: true });
  Object.defineProperties(api, {
    __node: { value: n },
    name: { get: () => n.name, enumerable: true },
    origin: v3('origin'), scale: v3('scale'),
    angles: { get: () => new Vec3(n.angles[0] * DEG, n.angles[1] * DEG, n.angles[2] * DEG), set: v => { const a = given(v, 3); if (a) n.angles = a.map(x => x / DEG); }, enumerable: true },
    visible: { get: () => n.own, set: v => { if (typeof v === 'boolean') n.own = v; }, enumerable: true },
    alpha: { get: () => n.alpha, set: v => { if (typeof v === 'number') n.alpha = v; }, enumerable: true },
    brightness: { get: () => n.brightness, set: v => { if (typeof v === 'number') n.brightness = v; }, enumerable: true },
    intensity: { get: () => n.intensity, set: v => { if (typeof v === 'number') n.intensity = v; }, enumerable: true },   // lights
    volume: { get: () => n.volume != null ? n.volume : num(n.o.volume, 1), set: v => { if (typeof v === 'number') n.volume = v; }, enumerable: true },   // sound layers
    color: v3('color'),
    text: { get: () => n.text == null ? undefined : n.text, set: v => { if (n.text != null) n.text = String(v); }, enumerable: true },
    // text layers: the size in points (ITextLayer.pointsize); the text is drawn again when it changes
    pointsize: { get: () => n.text == null ? undefined : n.pointsize != null ? n.pointsize : num(n.o.pointsize, 32),
      set: v => { if (n.text != null && +v > 0) n.pointsize = +v; }, enumerable: true },
    // text layers: the width lines break at, in layer units (ITextLayer.maxWidth; scenes write "maxwidth")
    maxwidth: { get: () => n.text == null ? undefined : n.maxwidth != null ? n.maxwidth : num(val(n.o.maxwidth), 0),
      set: v => { if (n.text != null && isFinite(+v)) n.maxwidth = +v; }, enumerable: true },
    size: { get: () => { const s = n.L && n.L.size; return s ? new Vec2(s[0], s[1]) : new Vec2(0, 0); }, enumerable: true },
    solid: { get: () => !!n.solid, set: v => { n.solid = !!v; }, enumerable: true },
    alignment: { get: () => n.alignment, set: v => { n.alignment = v; }, enumerable: true },
    parallaxDepth: { get: () => new Vec2(n.depth[0], n.depth[1]), set: v => { const a = given(v, 2); if (a) n.depth = a; }, enumerable: true },
    instance: { get: () => n.L && n.L.particle ? particleInstanceApi(n.L.particle) : (n.instance = n.instance || {}), enumerable: true },
  });
  textLook(n, api);
  Object.assign(api, {
    getParent: () => n.parent && !n.parent.dead ? layerApi(n.parent) : null,
    // The layer's place in the scene as a Mat4 (column-major, m[12..14] the position): 3358993827's media
    // widget reads m[12] to tell which half of the screen it is on.
    getTransformMatrix: () => new Mat4(Array.from(world(n).m4)),
    // Around its own axes, z first; the angles here are radians, unlike everywhere else.
    rotateObjectSpace(a) {
      const r = given(a, 3) || [0, 0, 0];
      turnTo(n, [[r[2], 0, 0, 1], [r[1], 0, 1, 0], [r[0], 1, 0, 0]].reduce((m, [by, x, y, z]) => m.rotate(by * DEG, new Vec3(x, y, z)), turnOf(n)));
    },
    lookAt(center, up) { const m = towards(n, center, up, false); if (m) turnTo(n, m); },
    lookAtYaw(center, up) { const m = towards(n, center, up, true); if (m) turnTo(n, m); },
    lookAtSmooth(center, speed, up) { lookSmooth(n, center, speed, up, false); },
    lookAtYawSmooth(center, speed, up) { lookSmooth(n, center, speed, up, true); },
    getAttachmentIndex: name => N.spot(n.at, String(name)),
    getAttachmentMatrix: which => spotOf(n, which),
    getAttachmentOrigin: which => spotOf(n, which).translation(),
    getAttachmentAngles: which => spotOf(n, which).extractEuler(),
    getChildren: () => nodes.filter(c => c.parent === n && !c.dead).map(layerApi),
    setParent(p, a, b) { setParent(n, p, a, b); },
    getEffectCount: () => (n.L && n.L.effects || []).length,
    getEffect(x) {
      const fx = (n.L && n.L.effects) || [];
      const e = typeof x === 'number' ? fx.find(f => f.index === x) : fx.find(f => f.name === x);
      return e ? effectApi(e) : null;
    },
    // A puppet's animation layers, by name or index (IAnimationLayer).
    getAnimationLayerCount() { const P = n.L && n.L.puppet; return P && P.layers ? P.layers.length : 0; },
    getAnimationLayer(x) {
      const P = n.L && n.L.puppet, all = (P && P.layers) || [];
      const l = typeof x === 'number' ? all[x] : all.find(l => l.name === x);
      return l ? animationLayerApi(l) : null;
    },
    // A keyframed value of this layer, by its animation's name or the value's name ("origin").
    getAnimation(name) {
      if (name == null) return null;           // thisLayer has no bound property (thisObject has: thisObjectOf)
      const a = animated.find(a => a.node === n && (a.an.name === name || a.where === name || a.where === 'instanceoverride.' + name));
      return a ? animationApi(a.an) : null;
    },
    getTextureAnimation: () => textureAnimationApi(n),
    getVideoTexture: () => { const t = n.L && n.L.base && n.L.base.loaded && n.L.base.loaded[0]; return t && t.video ? videoApi(t.video) : null; },
    // Sound layers (sounds.js) and particle systems.
    play() { if (n.sound) soundPlay(n.sound); else if (n.L && n.L.particle) particlePlay(n.L.particle); },
    pause() { if (n.sound) soundPause(n.sound); else if (n.L && n.L.particle) n.L.particle.emitting = false; },
    stop() { if (n.sound) soundStop(n.sound); else if (n.L && n.L.particle) particleStop(n.L.particle); },
    isPlaying: () => (n.sound ? !!n.sound.playing : n.L && n.L.particle ? n.L.particle.emitting !== false : false),
    emitParticles(count) { if (n.L && n.L.particle) n.L.particle.emitNow(count); },
  });
  n.api = api;
  return api;
}
// ---- playback control: keyframed values, sprite sheets, videos, particle systems --------------

function animationApi(an) {
  if (an.api) return an.api;
  an.api = {
    get fps() { return an.fps; }, get frameCount() { return an.length; }, get duration() { return an.duration; },
    get name() { return an.name; },
    get rate() { return an.rate; }, set rate(v) { an.rate = +v || 0; },
    play() { if (an.done) { an.done = false; if (an.mode === 'single') an.time = 0; } an.playing = true; },
    stop() { an.playing = false; an.time = 0; an.back = false; an.done = false; },
    pause() { an.playing = false; },
    isPlaying: () => an.playing && !an.done,
    getFrame: () => an.time * an.fps,
    setFrame(f) { an.time = Math.max(0, Math.min(an.duration, (+f || 0) / an.fps)); an.done = false; },
  };
  return an.api;
}
// A sprite sheet's playback. Layers showing the same sheet share the scene clock; pause, stop, a frame
// set by a script or a rate other than 1 give the layer its own clock until join().
function textureAnimationApi(n) {
  const t = n.L && n.L.base && n.L.base.loaded && n.L.base.loaded[0], sh = t && t.sheet;
  if (!sh || !sh.list) return null;
  const total = sh.list.reduce((a, f) => a + f.time, 0);
  const own = () => n.L.sheetClock || (n.L.sheetClock = { time: total > 0 ? time % total : 0, rate: 1, playing: true });
  const frameAt = tm => { let k = tm, i = 0; for (; i < sh.list.length - 1; i++) { if (k < sh.list[i].time) break; k -= sh.list[i].time; } return i; };
  const now = () => (n.L.sheetClock ? n.L.sheetClock.time : total > 0 ? time % total : 0);
  return {
    get frameCount() { return sh.list.length; }, get duration() { return total; },
    get rate() { return n.L.sheetClock ? n.L.sheetClock.rate : 1; }, set rate(v) { own().rate = +v || 0; },
    play() { own().playing = true; }, pause() { own().playing = false; },
    stop() { const c = own(); c.playing = false; c.time = 0; },
    isPlaying: () => (n.L.sheetClock ? n.L.sheetClock.playing : true),
    getFrame: () => frameAt(now()),
    setFrame(f) { const c = own(); let tm = 0; for (let i = 0; i < Math.max(0, Math.trunc(+f || 0)) && i < sh.list.length; i++) tm += sh.list[i].time; c.time = tm; },
    join() { n.L.sheetClock = null; },
  };
}
function videoApi(v) {
  if (v.api) return v.api;
  const el = v.el;
  v.api = {
    get duration() { return el.duration || 0; },
    get rate() { return el.playbackRate; }, set rate(x) { el.playbackRate = +x || 1; },
    get loop() { return el.loop; }, set loop(x) { el.loop = !!x; },
    play() { el.play().catch(() => {}); }, pause() { el.pause(); },
    stop() { el.pause(); el.currentTime = 0; },
    isPlaying: () => !el.paused && !el.ended,
    getCurrentTime: () => el.currentTime,
    setCurrentTime(x) { el.currentTime = Math.max(0, +x || 0); },
    addEndedCallback(f) { if (typeof f === 'function') v.ended.push(f); },
  };
  return v.api;
}
// The particle system's "instance": its override values, changed while it runs.
const INSTANCE_NUMBERS = ['alpha', 'brightness', 'size', 'count', 'speed', 'lifetime', 'rate'];
function particleInstanceApi(sys) {
  if (sys.api) return sys.api;
  const api = {}, io = sys.io;
  for (const k of INSTANCE_NUMBERS) Object.defineProperty(api, k, { get: () => io[k], set: v => { if (typeof v === 'number') io[k] = v; }, enumerable: true });
  Object.defineProperty(api, 'colorn', { get: () => new Vec3(io.color[0], io.color[1], io.color[2]), set: v => { const a = given(v, 3); if (a) { io.color = a; io.colorSet = true; } }, enumerable: true });
  for (let i = 0; i < 8; i++) {
    Object.defineProperty(api, 'controlpoint' + i, { get: () => { const c = sys.controlPoint(sys.def, i); return new Vec3(c[0], c[1], c[2]); }, set: v => { const a = given(v, 3); if (a) io.cp[i] = a; }, enumerable: true });
    Object.defineProperty(api, 'controlpointangle' + i, { get: () => { const a = io.cpAngle[i] || [0, 0, 0]; return new Vec3(a[0], a[1], a[2]); }, set: v => { const a = given(v, 3); if (a) io.cpAngle[i] = a; }, enumerable: true });
  }
  return (sys.api = api);
}
// play() after stop() (or once the system has finished) starts it over.
function particlePlay(sys) {
  if (sys.stopped) { sys.reset(); sys.t = sys.simTime || 0; sys.stopped = false; }
  sys.emitting = true;
}
function particleStop(sys) {
  sys.reset(); sys.t = sys.simTime || 0;
  for (const b of sys.batches.values()) b.particles.length = 0;
  sys.emitting = false; sys.stopped = true;
}

function effectApi(fx) {
  if (fx.api) return fx.api;
  const mats = fx.passes.filter(p => p.mat);
  fx.api = {
    get visible() { return fx.visible; }, set visible(v) { if (typeof v === 'boolean') fx.visible = v; },
    get name() { return fx.name || ''; },
    getMaterialCount: () => mats.length,
    getMaterial: i => mats[i] ? materialApi(mats[i].mat) : null,
    setMaterialProperty(k, v) { for (const p of mats) setMaterialValue(p.mat, k, v); },
    executeMaterialFunction() {},
  };
  return fx.api;
}
function materialApi(mat) {
  if (!mat.api) mat.api = new Proxy({}, {
    get: (_, k) => { const u = mat.keys.get(k) || k, v = mat.fixed.get(u); return v == null ? undefined : v.length === 1 ? v[0] : toVec(Array.from(v)); },
    set: (_, k, v) => { setMaterialValue(mat, k, v); return true; },
  });
  return mat.api;
}
function setMaterialValue(mat, key, v) {
  const u = mat.keys.get(key) || key;
  const cur = mat.fixed.get(u);
  const n = cur ? cur.length : typeof v === 'object' && v ? ('w' in v ? 4 : 'z' in v ? 3 : 2) : 1;
  const a = arr(v, n);
  if (a) mat.fixed.set(u, a);
}

const SCENE_VECTORS = new Set(['clearcolor', 'ambientcolor', 'skylightcolor', 'bloomtint', 'fogdistancecolor', 'fogheightcolor', 'gravitydirection', 'winddirection']);
const sceneApi = new Proxy({
  getLayer(x) { const n = typeof x === 'number' ? live()[x] : liveWith('name', x); return n ? layerApi(n) : null; },
  getLayerByID(id) { const n = liveWith('id', id); return n ? layerApi(n) : null; },
  getLayerCount: () => live().length,
  enumerateLayers: () => live().map(layerApi),
  getLayerIndex(x) { const n = nodeOf(x); return n ? live().indexOf(n) : -1; },
  destroyLayer(x) { const n = nodeOf(x); if (!n) return false; scripts.dead.push(n); return true; },
  createLayer(cfg) {
    let o = cfg;
    if (typeof cfg === 'string' || (cfg && cfg.__asset)) {
      const file = typeof cfg === 'string' ? cfg : cfg.file;
      o = /^particles\//.test(file) ? { particle: file } : { image: file };
      o.name = file.replace(/^.*\//, '').replace(/\.json$/, '');
    }
    if (!o || typeof o !== 'object') return null;
    return layerApi(createNode(o));
  },
  duplicateLayer(x) { const n = nodeOf(x); return n ? sceneApi.createLayer(JSON.parse(JSON.stringify(n.o))) : null; },
  sortLayer(x, index) {
    const n = nodeOf(x);
    if (!n) return false;
    const i = nodes.indexOf(n);
    nodes.splice(i, 1);
    const target = live()[index];                 // index counts the layers a script can see
    nodes.splice(target ? nodes.indexOf(target) : nodes.length, 0, n);
    layersChanged();
    return true;
  },
  getInitialLayerConfig(x) { const n = nodeOf(x); return n ? JSON.parse(JSON.stringify(n.o)) : null; },
  getAnimation(name) { const a = animated.find(a => a.an.name === name || (a.target.general && a.where === 'scene.' + name)); return a ? animationApi(a.an) : null; },
  getActiveCamera: () => null, setActiveCamera: () => false,
  // The camera a scene has when no camera layer moves it: eye, center and up from "camera", and the
  // camera's own zoom, which starts at 1 and multiplies the "zoom" setting (fitScale in player.js)
  // (CameraTransforms in Wallpaper Engine's lib.sceneScript.d.ts). Members left out of the object given
  // to setCameraTransforms keep their values.
  getCameraTransforms() {
    const c = scene.camera || {};
    return { eye: new Vec3(c.eye || '0 0 0'), center: new Vec3(c.center || '0 0 -1'), up: new Vec3(c.up || '0 1 0'), zoom: num(scene.cameraZoom, 1) };
  },
  setCameraTransforms(t) {
    if (!t || typeof t !== 'object') return false;
    const c = scene.camera || (scene.camera = {}), str = v => [v.x, v.y, v.z].map(Number).join(' ');
    for (const k of ['eye', 'center', 'up']) if (t[k] && typeof t[k] === 'object') c[k] = str(t[k]);
    if (typeof t.zoom === 'number' && isFinite(t.zoom)) scene.cameraZoom = t.zoom;
    return true;
  },
}, {
  get(t, k) {
    if (k in t) return t[k];
    if (typeof k !== 'string') return undefined;
    const v = val(scene.general[k]);
    if (SCENE_VECTORS.has(k)) return new Vec3(v == null ? '0 0 0' : v);
    return v;
  },
  set(t, k, v) {
    scene.general[k] = SCENE_VECTORS.has(k) ? arr(v, 3).join(' ') : v;
    return true;
  },
});
// The layers there are, in order, and by name and id (the first of each): scripts ask for them hundreds of times a
// frame, so they are kept until a layer comes, goes or moves (3662790108's 944 scripts: 7 to 3 ms a frame in Node).
let liveList = null, liveFor = null, liveCount = 0;
const liveBy = { name: new Map(), id: new Map() };
function layersChanged() { liveList = null; }
function live() {
  if (!liveList || liveFor !== nodes || liveCount !== nodes.length) {
    liveList = nodes.filter(n => !n.dead); liveFor = nodes; liveCount = nodes.length;
    for (const k of ['name', 'id']) { liveBy[k].clear(); for (const n of liveList) if (!liveBy[k].has(n[k])) liveBy[k].set(n[k], n); }
  }
  return liveList;
}
const liveWith = (k, v) => { live(); return liveBy[k].get(v); };
function nodeOf(x) {
  if (x == null) return null;
  if (x.__node) return x.__node.dead ? null : x.__node;
  if (typeof x === 'number') return live()[x] || null;
  return liveWith('name', x) || null;
}

// ---- finding the scripts in the scene ----------------------------------------------------------

const LAYER_KEYS = ['origin', 'scale', 'angles', 'visible', 'alpha', 'color', 'brightness', 'text', 'pointsize', 'maxwidth', 'intensity', 'volume'];
function findScripts() {
  const out = [];
  const add = (holder, where, b) => {
    const s = holder && holder.script;
    if (typeof s === 'string') out.push({ ...b, src: s, saved: holder.scriptproperties || null, where, value: holder.value, holder, off: new Set() });
  };
  for (const [k, v] of Object.entries(scene.general || {})) add(v, 'scene.' + k, { kind: 'general', key: k });
  for (const n of nodes) {
    const o = n.o;
    for (const k of LAYER_KEYS) add(o[k], n.name + '.' + k, { kind: 'layer', node: n, key: k });
    // A particle system's override values ("instanceoverride": rate, count, size and the others).
    for (const [k, v] of Object.entries(o.instanceoverride || {})) add(v, n.name + '.instance.' + k, { kind: 'override', node: n, key: k });
    // A puppet's animation layers: a script on "visible" gets the animation layer as thisObject.
    (o.animationlayers || []).forEach((l, i) => add(l.visible, n.name + '.animation' + i + '.visible', { kind: 'animlayer', node: n, index: i }));
    (o.effects || []).forEach((e, i) => {
      add(e.visible, n.name + '.effect' + i + '.visible', { kind: 'effect', node: n, index: i });
      (e.passes || []).forEach((p, j) => {
        for (const [k, v] of Object.entries(p.constantshadervalues || {}))
          add(v, n.name + '.effect' + i + '.' + k, { kind: 'constant', node: n, index: i, pass: j, key: k });
      });
    });
    // A 3D model's materials carry scripts in their own files (3662790108's grid fades so).
    for (const m of (n.L && n.L.model && n.L.model.materials) || [])
      for (const [k, v] of Object.entries(m.values)) add(v, n.name + '.material.' + k, { kind: 'constant', node: n, mat: m.mat, key: k });
  }
  // Anything else with a script is reported, not run.
  const known = new Set(out.map(b => b.src));
  JSON.stringify(scene, (k, v) => { if (k === 'script' && typeof v === 'string' && !known.has(v)) missing('script on another kind of value'); return v; });
  return out;
}
function effectOf(b) { return (b.node.L && b.node.L.effects || []).find(f => f.index === b.index) || null; }
// The material a script's value belongs to: an effect's, or a 3D model's.
function materialOf(b) {
  if (b.mat) return b.mat;
  const fx = effectOf(b), p = fx && fx.passes[b.pass];
  return p && p.mat || null;
}
function getValue(b) {
  switch (b.kind) {
    case 'layer': return layerApi(b.node)[b.key];
    case 'override': { const p = b.node.L && b.node.L.particle; return p ? particleInstanceApi(p)[b.key] : val(b.value); }
    case 'general': return sceneApi[b.key];
    case 'animlayer': { const l = animationLayerOf(b.node, b.index); return l ? l.visible : !!val(b.value); }
    case 'effect': { const fx = effectOf(b); return fx ? fx.visible : !!val(b.value); }
    case 'constant': {
      if (b.cur === undefined) { const v = val(b.value); b.cur = typeof v === 'string' && /\s/.test(v.trim()) ? toVec(arr(v, v.trim().split(/\s+/).length)) : typeof v === 'string' ? +v : v; }
      return b.cur && typeof b.cur === 'object' ? toVec(arr(b.cur, 'w' in b.cur ? 4 : 'z' in b.cur ? 3 : 2)) : b.cur;
    }
  }
  return undefined;
}
function setValue(b, v) {
  switch (b.kind) {
    case 'layer': layerApi(b.node)[b.key] = v; break;
    case 'override': { const p = b.node.L && b.node.L.particle; if (p) particleInstanceApi(p)[b.key] = v; break; }
    case 'general': sceneApi[b.key] = v; break;
    case 'animlayer': { const l = animationLayerOf(b.node, b.index); if (l && typeof v === 'boolean') l.visible = v; break; }
    case 'effect': { const fx = effectOf(b); if (fx && typeof v === 'boolean') fx.visible = v; break; }
    case 'constant': {
      // A number setting that gets something else keeps its value: 3078285611's hair script returns
      // scriptProperties + 1 (the text "[object Object]1"); as NaN it blanked the whole layer, while
      // Wallpaper Engine shows the layer unchanged.
      if (typeof b.cur === 'number' && !(typeof v === 'number' && isFinite(v))) {
        scriptError(b, 'update', 'returned ' + String(v).slice(0, 40) + ', not a number; the value stays ' + b.cur);
        break;
      }
      if (b.cur && typeof b.cur === 'object' && !given(v, 2)) break;
      b.cur = v;
      const mat = materialOf(b);
      if (mat) setMaterialValue(mat, b.key, v);
      break;
    }
  }
}
// ---- puppet animation layers (IAnimationLayer) ----------------------------------------------------
function animationLayerOf(n, i) {
  const P = n && n.L && n.L.puppet;
  return P && P.layers ? P.layers[i] || null : null;
}
const animationLayerApis = new WeakMap();
function animationLayerApi(l) {
  if (animationLayerApis.has(l)) return animationLayerApis.get(l);
  const a = l.anim || { fps: 30, length: 0, mode: 'loop' };
  const seconds = () => layerSeconds(l, time);
  const moveTo = s => moveLayer(l, s);
  const api = {
    get fps() { return a.fps; }, get frameCount() { return a.length; },
    get duration() { return a.fps > 0 ? a.length / a.fps : 0; },
    get name() { return l.name; }, set name(v) { l.name = String(v); },
    get rate() { return l.rate; }, set rate(v) { setLayerRate(l, num(v, 1)); },
    get blend() { return l.blend; }, set blend(v) { l.blend = num(v, 1); },
    get visible() { return l.visible; }, set visible(v) { if (typeof v === 'boolean') l.visible = v; },
    get additive() { return l.additive; }, set additive(v) { l.additive = !!v; },
    play() { if (l.paused != null) { const s = l.paused; l.paused = null; moveTo(s); } },
    pause() { if (l.paused == null) l.paused = seconds(); },
    stop() { l.paused = 0; },
    isPlaying() { return l.paused == null; },
    getFrame() { return a.fps > 0 ? animFrame(a, seconds()) : 0; },
    setFrame(f) { moveTo(a.fps > 0 ? num(f, 0) / a.fps : 0); },
    // Called each time the layer reaches its end (animationLayerEnds).
    addEndedCallback(fn) { if (typeof fn === 'function') { l.ended.push(fn); withEndCallbacks.add(l); l.laps = laps(l); } },
    getAnimation() { return api; },
  };
  animationLayerApis.set(l, api);
  return api;
}
// How many times a layer has reached its end: a single animation once, a looping one once a lap, a
// mirrored one at each turn.
function laps(l) {
  const a = l.anim, d = a && a.fps > 0 ? a.length / a.fps : 0;
  if (!(d > 0)) return 0;
  const s = layerSeconds(l, time) / d;
  return a.mode === 'single' ? (s >= 1 ? 1 : 0) : Math.floor(Math.max(0, s));
}
const withEndCallbacks = new Set();
function animationLayerEnds() {
  for (const l of withEndCallbacks) {
    const k = laps(l);
    if (k > l.laps) for (const fn of l.ended) try { fn(); } catch (e) { scriptError(null, 'animation layer ended callback', e); }
    l.laps = k;
  }
}
function thisObjectOf(b) {
  // getAnimation() with no name means the bound property's ("Omit the name to use the bound property's
  // name", Wallpaper Engine's lib.sceneScript.d.ts): 3554354268's alpha script plays its alpha fade that way.
  if (b.kind === 'layer') {
    const api = layerApi(b.node);
    return Object.create(api, { getAnimation: { value: name => api.getAnimation(name == null ? b.key : name) } });
  }
  // The same for a script on an effect's or a particle system's value: 3078285611's cover starts its fade so.
  const withAnimation = api => Object.create(api, { getAnimation: { value: name => {
    const a = animated.find(a => name == null ? a.x === b.holder : a.node === b.node && (a.an.name === name || a.where === name));
    return a ? animationApi(a.an) : null;
  } } });
  if (b.kind === 'override') return b.node.L && b.node.L.particle ? withAnimation(particleInstanceApi(b.node.L.particle)) : {};
  if (b.kind === 'general') return sceneApi;
  if (b.kind === 'animlayer') { const l = animationLayerOf(b.node, b.index); return l ? animationLayerApi(l) : {}; }
  if (b.kind === 'effect') { const fx = effectOf(b); return fx ? effectApi(fx) : {}; }
  const mat = materialOf(b);
  return mat ? withAnimation(materialApi(mat)) : {};
}

// Called once the scene is loaded: run each module's top level, then init(), then the settings.
function startScripts() {
  scripts.bindings = findScripts();
  report.scripts = scripts.bindings.length;
  const libValues = Object.values(library.globals);
  // A module: Wallpaper Engine's own file when there is one, run once and shared by every script.
  const imp = name => {
    if (name in library.made) return library.made[name];
    library.made[name] = MODULES[name] || {};           // also what a module importing itself gets
    const f = library.modules[name] ? compile(library.modules[name]) : null;
    if (typeof f === 'function') {
      try { library.made[name] = f(engine, sceneApi, null, null, input, scripts.shared, scriptStorage, scriptConsole, createScriptProperties, Vec2, Vec3, Vec4, Mat3, Mat4, imp, ...libValues); }
      catch (e) { noteOnce('script module ' + name + ': ' + (e && e.message || e)); }
    } else if (!MODULES[name]) noteOnce('script module ' + name);
    return library.made[name];
  };
  for (const b of scripts.bindings) {
    const f = compile(b.src);
    if (typeof f !== 'function') { scriptError(b, 'compile', f); continue; }
    try {
      b.mod = f(engine, sceneApi, b.node ? layerApi(b.node) : null, thisObjectOf(b), input, scripts.shared, scriptStorage,
        scriptConsole, createScriptProperties, Vec2, Vec3, Vec4, Mat3, Mat4, imp, ...libValues);
      applySaved(b.mod.scriptProperties, b.saved);
    } catch (e) { scriptError(b, 'load', e); }
  }
  for (const b of scripts.bindings) {
    const r = call(b, 'init', getValue(b));
    if (r !== undefined) setValue(b, r);
  }
  const all = userProperties();
  for (const b of scripts.bindings) call(b, 'applyUserProperties', all);
  scripts.started = true;
  scripts.cursor = scripts.bindings.some(b => b.mod && ['cursorEnter', 'cursorLeave', 'cursorMove', 'cursorDown', 'cursorUp', 'cursorClick'].some(k => typeof b.mod[k] === 'function'));
  // livewall asks Windows what is playing only for a scene that wants to know (web.c, nowplaying.c).
  if (scripts.bindings.some(b => b.mod && MEDIA_CALLBACKS.some(k => typeof b.mod[k] === 'function'))) report.media = true;
  if (media.last) for (const m of media.last) livewallMedia(m);
  // Every script is made: the texts they were made from are not needed again.
  compiled.clear(); library.modules = {};
  for (const b of scripts.bindings) b.src = null;
}

// ---- what is playing on this PC (the media callbacks) -----------------------------------------
// livewall's web helper reads Windows' media session (nowplaying.c) while the "Show what's playing"
// switch is on and sends each change here as { kind, ... }. Without it, scenes hear once that media
// integration is off, as in Wallpaper Engine with its own switch off.
const MEDIA_CALLBACKS = ['mediaStatusChanged', 'mediaPlaybackChanged', 'mediaPropertiesChanged', 'mediaThumbnailChanged', 'mediaTimelineChanged'];
const MEDIA_EVENTS = {
  status: ['mediaStatusChanged', 'MediaStatusEvent', m => ({ enabled: !!m.enabled })],
  playback: ['mediaPlaybackChanged', 'MediaPlaybackEvent', m => ({ state: num(m.state, 0) })],
  properties: ['mediaPropertiesChanged', 'MediaPropertiesEvent', m => ({
    title: m.title || '', artist: m.artist || '', subTitle: m.subTitle || '', albumTitle: m.albumTitle || '',
    albumArtist: m.albumArtist || '', genres: m.genres || '', contentType: m.contentType || '' })],
  thumbnail: ['mediaThumbnailChanged', 'MediaThumbnailEvent', m => {
    const c = k => new Vec3(...(Array.isArray(m[k]) ? m[k] : [0, 0, 0]).map(x => num(x, 0) / 255));
    return { hasThumbnail: !!m.hasThumbnail, primaryColor: c('primary'), secondaryColor: c('secondary'), tertiaryColor: c('tertiary'),
      textColor: c('text'), highContrastColor: c('highContrast') };
  }],
  timeline: ['mediaTimelineChanged', 'MediaTimelineEvent', m => ({ position: num(m.position, 0), duration: num(m.duration, 0) })],
};
// A cover's colours, as Wallpaper Engine works them out (its winrtutil64.exe, read 2026-12-13;
// FINDINGS.md "Media integration"). Every pixel with alpha 16 or more and some colour adds to one of
// 360 hue bins: its saturation, its value, a score of whole (saturation x value x 100), and one to a
// count. Primary: the bin with the highest score. Secondary: highest score x hue distance from the
// primary / 180. Tertiary: highest score x (distance from both / 180^2)^2. Each is that bin's hue with
// the bin's mean saturation and value. Text: the secondary if its contrast with the primary is 2.5 or
// more and above the tertiary's, else the tertiary if it reaches 2.5, else the high-contrast colour:
// black when the primary's contrast with black is 2.5 or more, else white.
function hsvToBytes(h, s, v) {
  const f = Math.fround, c = f(v * s), k = f(h * 6) % 6, x = f(c * (1 - Math.abs(k % 2 - 1))), m = f(v - c);   // in 32-bit floats, as WE
  const [r, g, b] = k < 1 ? [c, x, 0] : k < 2 ? [x, c, 0] : k < 3 ? [0, c, x] : k < 4 ? [0, x, c] : k < 5 ? [x, 0, c] : [c, 0, x];
  return [r + m, g + m, b + m].map(t => Math.max(0, Math.min(255, Math.trunc(f(f(t) * 255)))));
}
function contrast(a, b) {
  const lum = c => {
    const l = c.map(x => { x /= 255; return x <= 0.03928 ? x / 12.92 : Math.pow((x + 0.055) / 1.055, 2.4); });
    return 0.2126 * l[0] + 0.7152 * l[1] + 0.0722 * l[2];
  };
  const p = lum(a), q = lum(b);
  return (Math.max(p, q) + 0.05) / (Math.min(p, q) + 0.05);
}
function coverColours(px) {
  const sumS = new Float32Array(360), sumV = new Float32Array(360), score = new Float64Array(360), count = new Float64Array(360);
  for (let i = 0; i + 3 < px.length; i += 4) {
    if (px[i + 3] < 16) continue;
    const r = px[i] / 255, g = px[i + 1] / 255, b = px[i + 2] / 255;
    const mx = Math.max(r, g, b), d = mx - Math.min(r, g, b);
    if (d < 1e-5 || mx <= 0) continue;
    const s = d / mx;
    let h = r >= mx ? (g - b) / d : g >= mx ? (b - r) / d + 2 : (r - g) / d + 4;
    h /= 6;
    if (h < 0) h += 1;
    const bin = Math.max(0, Math.min(359, Math.trunc(h * 360)));
    sumS[bin] += s; sumV[bin] += mx; score[bin] += Math.trunc(s * mx * 100); count[bin]++;
  }
  const dist = (a, b) => { const d = Math.abs(a - b); return d > 180 ? 360 - d : d; };
  const pick = weight => {
    let best = 0, at = -1;
    for (let i = 0; i < 360; i++) { const w = weight(i); if (w > best) { best = Math.trunc(w); at = i; } }
    return at;
  };
  const colour = i => i < 0 ? [0, 0, 0] : hsvToBytes(Math.fround(i / 360), Math.fround(sumS[i] / count[i]), Math.fround(sumV[i] / count[i]));
  const p1 = pick(i => score[i]), p2 = pick(i => score[i] * dist(p1, i) / 180);
  const p3 = pick(i => score[i] * Math.pow(dist(p1, i) / 180 * dist(p2, i) / 180, 2));
  const primary = colour(p1), secondary = colour(p2), tertiary = colour(p3);
  const highContrast = contrast(primary, [0, 0, 0]) >= 2.5 ? [0, 0, 0] : [255, 255, 255];
  const c2 = contrast(primary, secondary), c3 = contrast(primary, tertiary);
  const text = c2 >= 2.5 && c2 > c3 ? secondary : c3 >= 2.5 ? tertiary : highContrast;
  return { primary, secondary, tertiary, text, highContrast };
}
// The helper sends the cover's file bytes (base64); the page decodes them as they are.
async function coverEvent(data, newest) {   // data: none for a song without a cover; newest(): false once a later one has come (null then)
  const none = { kind: 'thumbnail', hasThumbnail: false, done: true };
  if (!data) { setCover(null); return none; }
  try {
    const bytes = Uint8Array.from(atob(data), ch => ch.charCodeAt(0));
    const bmp = await createImageBitmap(new Blob([bytes]), { colorSpaceConversion: 'none', premultiplyAlpha: 'none' });
    const cv = new OffscreenCanvas(bmp.width, bmp.height), cx = cv.getContext('2d', { willReadFrequently: true });
    cx.drawImage(bmp, 0, 0);
    bmp.close();
    if (!newest()) return null;
    setCover(cv);                                   // the cover itself, for passes that sample it
    return { kind: 'thumbnail', hasThumbnail: true, done: true, ...coverColours(cx.getImageData(0, 0, cv.width, cv.height).data) };
  } catch (e) {
    noteOnce('media cover: ' + (e && e.message || e));
    if (!newest()) return null;
    setCover(null);
    return none;
  }
}
const media = { last: null, cover: 0 };
window.livewallMedia = function (m) {
  const e = m && MEDIA_EVENTS[m.kind];
  if (!e) return;
  if (m.kind === 'thumbnail' && !m.done) {          // decoded first; a newer cover wins over a slower older one
    const n = ++media.cover;
    coverEvent(m.data, () => n === media.cover).then(c => { if (c) livewallMedia(c); });
    return;
  }
  // Kept per kind, so a scene that starts later still hears the current state.
  const kept = (media.last || []).filter(x => x.kind !== m.kind);
  media.last = m.kind === 'status' && !m.enabled ? [m] : kept.concat([m]);
  if (!scripts.started) return;
  const Made = library.globals[e[1]], ev = Object.assign(typeof Made === 'function' ? new Made() : {}, e[2](m));
  for (const b of scripts.bindings) call(b, e[0], ev);
};

// One frame: timers and animations, then every update() in scene order, then removed layers.
function runScripts(dt) {
  if (!scripts.started) return;
  scripts.dt = dt; scripts.t += dt;
  for (const t of scripts.tasks) if (!t.done) t.step(dt);
  scripts.tasks = scripts.tasks.filter(t => !t.done);
  animationLayerEnds();
  for (const b of scripts.bindings) {
    if ((b.node && b.node.dead) || !has(b, 'update')) continue;
    const r = call(b, 'update', getValue(b));
    if (r !== undefined) setValue(b, r);
  }
  for (const n of scripts.dead) {
    n.dead = true;
    layersChanged();
    for (const b of scripts.bindings) if (b.node === n) call(b, 'destroy');
  }
  if (scripts.dead.length) { const gone = new Set(scripts.dead); nodes = nodes.filter(n => !gone.has(n)); scripts.dead = []; }
}

// ---- the mouse ---------------------------------------------------------------------------------

function cursorEvent(n) {
  const p = pointerScene(), at = (n.L && hitTest(n, n.L, p)) || [0, 0];
  return { worldPosition: new Vec3(p[0], p[1], p[2] || 0), localPosition: new Vec3(at[0], at[1], 0) };
}
function invert3(m) {
  const d = m[0] * m[4] - m[1] * m[3] || 1e-9;
  return [m[4] / d, -m[1] / d, 0, -m[3] / d, m[0] / d, 0, (m[3] * m[7] - m[4] * m[6]) / d, (m[1] * m[6] - m[0] * m[7]) / d, 1];
}
// The layers under the mouse, top first, as Wallpaper Engine finds them (FINDINGS.md "Cursor hit test",
// read from the program 2026-12-10): every layer marked solid (the default) is tested, pictures and
// text by their rectangle, models by their box against the ray through the cursor, layers that fill
// the screen always. The search goes on below a hit unless that layer is visible and stops it
// ("disablepropagation"). Hidden layers are tested too: the program checks visibility only there.
function nodesUnderPointer() {
  const p = pointerScene(), list = live(), hits = [];
  for (let i = list.length - 1; i >= 0; i--) {
    const n = list[i], L = n.L;
    if (!n.solid || !L || !hitTest(n, L, p)) continue;
    hits.push(n);
    if (n.stop && world(n).visible) break;
  }
  return hits;
}
// Gives where on the layer it is, from its top left corner, or null.
function hitTest(n, L, p) {
  if (L.model) return hitsModel(n, L.model.box) ? [0, 0] : null;
  if (L.particle || !L.size) return null;
  const [w, h] = L.size;
  if (L.fullscreen) return [pointer[0] * w, pointer[1] * h];
  const at = p.length > 2 || n.persp ? N.onLayer(n.at) : onFlat(n, p);   // three numbers: a 3D scene
  if (!at) return null;
  const x = at[0] - L.ax * w + w / 2, y = h / 2 - at[1] + L.ay * h;
  return x >= 0 && x <= w && y >= 0 && y <= h ? [x, y] : null;
}
function onFlat(n, p) {
  const inv = invert3(world(n).m);
  return [inv[0] * p[0] + inv[3] * p[1] + inv[6], inv[1] * p[0] + inv[4] * p[1] + inv[7]];
}
// The ray through the cursor, taken into the model's own space, against its box (slab test).
function hitsModel(n, box) {
  const cam = screen.cam;
  if (!box || !cam) return false;
  const inv = invert4(mat4mul(cam.vp, world(n).m4)), x = 2 * pointer[0] - 1, y = 1 - 2 * pointer[1];
  const at = z => { const r = [0, 1, 2, 3].map(i => inv[i] * x + inv[4 + i] * y + inv[8 + i] * z + inv[12 + i]); return [r[0] / r[3], r[1] / r[3], r[2] / r[3]]; };
  const a = at(-1), b = at(1);
  let t0 = 0, t1 = 1;
  for (let i = 0; i < 3; i++) {
    const d = b[i] - a[i];
    if (Math.abs(d) < 1e-12) { if (a[i] < box[0][i] || a[i] > box[1][i]) return false; continue; }
    let u = (box[0][i] - a[i]) / d, v = (box[1][i] - a[i]) / d;
    if (u > v) [u, v] = [v, u];
    t0 = Math.max(t0, u); t1 = Math.min(t1, v);
    if (t0 > t1) return false;
  }
  return true;
}
// An animation event goes to every script on the animation's layer, with that script's own value; what
// it returns is written back, as from update() (docs.wallpaperengine.io, scenescript event animationEvent).
function animationEvent(n, e) {
  if (!scripts.started) return;
  for (const b of scripts.bindings) if (b.node === n && has(b, 'animationEvent')) {
    const r = call(b, 'animationEvent', { name: e.name, frame: e.frame }, getValue(b));
    if (r !== undefined) setValue(b, r);
  }
}
function sendCursor(n, fn) {
  if (!n || !scripts.started) return;
  const e = cursorEvent(n);
  for (const b of scripts.bindings) if (b.node === n) call(b, fn, e);
}
addEventListener('pointerdown', e => {
  if (e.button !== 0) return;
  scripts.down = true;
  scripts.press = nodesUnderPointer();
  for (const n of scripts.press) sendCursor(n, 'cursorDown');
});
addEventListener('pointerup', e => {
  if (e.button !== 0) return;
  scripts.down = false;
  const over = nodesUnderPointer(), press = scripts.press || [];
  for (const n of over) sendCursor(n, 'cursorUp');
  for (const n of press) if (!over.includes(n)) sendCursor(n, 'cursorUp');
  for (const n of press) if (over.includes(n)) sendCursor(n, 'cursorClick');
  scripts.press = null;
});
// Every frame, also when the mouse rests: a layer can move or appear under it. Only cursorMove needs a mouse that moved
// (Wallpaper Engine, 0x14017CD10).
addEventListener('pointerframe', e => {
  if (!scripts.cursor || !scripts.started) return;         // no script asks where the mouse is
  const over = nodesUnderPointer(), was = scripts.hover || [];
  for (const n of was) if (!over.includes(n)) sendCursor(n, 'cursorLeave');
  for (const n of over) if (!was.includes(n)) sendCursor(n, 'cursorEnter');
  scripts.hover = over;
  if (!e.moved) return;
  for (const n of over) sendCursor(n, 'cursorMove');
  for (const n of scripts.press || []) if (!over.includes(n)) sendCursor(n, 'cursorMove');
});

// The user changed some of the scene's settings: scripts get only those.
function settingsChanged(changed) {
  if (!scripts.started) return;
  const some = userProperties(changed);
  for (const b of scripts.bindings) {
    if (b.mod) applySaved(b.mod.scriptProperties, b.saved);    // script settings tied to scene settings
    call(b, 'applyUserProperties', some);
  }
}
