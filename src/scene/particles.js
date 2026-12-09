'use strict';
// Wallpaper Engine particle systems for the scene player (player.js, which loads after this file and
// whose helpers this one uses at run time: val/vec/num/bool, material, draw, missing, report, time).
//
// Particles are simulated here on the CPU and drawn with the scene's own particle shaders
// (genericparticle, genericropeparticle) through their path for machines without geometry shaders:
// four corners per particle, or per trail segment.
//
// What each part does comes from Wallpaper Engine's public docs (docs.wallpaperengine.io, scene >
// particles: emitter, initializer, operator, renderer, control point, children). The JSON names come
// from the files. The files leave out values that equal the default; the defaults below are the ones
// Wallpaper Engine fills in for a 2D scene (docs/FINDINGS.md, "Wallpaper Engine particle defaults").
// It keeps a second set for 3D scenes (sizes near 1 instead of in pixels); 3D isn't played yet.

const TAU = Math.PI * 2;
const EMITTER = { rate: 10, origin: '0 0 0', directions: '1 1 0', sign: '0 0 0', speedmin: 0, speedmax: 0, instantaneous: 0,
  duration: 0, delay: 0, controlpoint: 0 };
// Wallpaper Engine also fills in periodic emission (on 2..3 s, off 1..2 s) for every emitter; what turns
// it on isn't known yet, so the step below uses those numbers only when the file names one of the keys.
const DEFAULTS = {
  sphererandom: { ...EMITTER, distancemin: 0, distancemax: 256 },
  boxrandom: { ...EMITTER, distancemin: '0 0 0', distancemax: '256 256 0' },
  lifetimerandom: { min: 0, max: 1, exponent: 1 },
  sizerandom: { min: 5, max: 50, exponent: 1 },
  colorrandom: { min: '0 0 0', max: '255 255 255', exponent: 1 },
  alpharandom: { min: 0.05, max: 1, exponent: 1 },
  velocityrandom: { min: '-32 -32 0', max: '32 32 0', exponent: 1 },
  rotationrandom: { min: '0 0 0', max: '0 0 6.28318530717959', exponent: 1 },
  angularvelocityrandom: { min: '0 0 -5', max: '0 0 5', exponent: 1 },
  turbulentvelocityrandom: { speedmin: 100, speedmax: 250, phasemin: 0, phasemax: 0.1, timescale: 1, scale: 1, offset: 0, forward: '0 1 0', right: '0 0 1' },
  positionoffsetrandom: { directions: '1 1 0', sign: '0 0 0', scale: 0.001, distance: 100, timescale: 1, octaves: 6 },
  // Wallpaper Engine also fills in huesteps 6; what it does with it isn't known yet, so it isn't set here.
  hsvcolorrandom: { huemin: 0, huemax: 1, saturationmin: 0.5, saturationmax: 1, valuemin: 0.5, valuemax: 1 },
  movement: { gravity: '0 0 0', drag: 0 },
  angularmovement: { force: '0 0 0', drag: 0 },
  alphafade: { fadeintime: 0.5, fadeouttime: 0.5 },
  sizechange: { startvalue: 1, endvalue: 0, starttime: 0, endtime: 1 },
  alphachange: { startvalue: 1, endvalue: 0, starttime: 0, endtime: 1 },
  colorchange: { startvalue: '1 1 1', endvalue: '0 0 0', starttime: 0, endtime: 1 },
  oscillatealpha: { frequencymin: 1, frequencymax: 10, scalemin: 0, scalemax: 1, phasemin: 0, phasemax: TAU },
  oscillatesize: { frequencymin: 1, frequencymax: 10, scalemin: 0.8, scalemax: 1.2, phasemin: 0, phasemax: TAU },
  oscillateposition: { mask: '1 1 0', frequencymin: 1, frequencymax: 5, scalemin: 0, scalemax: 10, phasemin: 0, phasemax: TAU },
  turbulence: { timescale: 20, mask: '1 1 0', scale: 0.01, speedmin: 500, speedmax: 1000, phasemin: 0, phasemax: 0 },
  vortex: { offset: '0 0 0', axis: '0 0 1', distanceinner: 500, distanceouter: 650, speedinner: 2500, speedouter: 0, controlpoint: 0 },
  controlpointattract: { offset: '0 0 0', scale: 512, threshold: 512, deletethreshold: 15, controlpoint: 0 },
  capvelocity: { maxspeed: 100 },
  sprite: {},
  spritetrail: { length: 0.05, maxlength: 10, minlength: 0 },
  rope: { subdivision: 4, uvscale: 1 },
  ropetrail: { length: 1, segments: 4, subdivision: 1, uvscale: 1 },
};
const comp = c => ({ ...(DEFAULTS[c.name] || {}), ...c });

// ---- numbers -----------------------------------------------------------------------------------

function rng(seed) {                                    // mulberry32: the same particles on every run
  let a = seed >>> 0;
  return () => {
    a = (a + 0x6D2B79F5) >>> 0;
    let t = a;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}
function hash(a, b, c) {                                // 0..1 from three integers
  let h = Math.imul(a | 0, 374761393) + Math.imul(b | 0, 668265263) + Math.imul(c | 0, 1274126177);
  h = Math.imul(h ^ (h >>> 13), 1103515245);
  return ((h ^ (h >>> 16)) >>> 0) / 4294967296;
}
function noise(x, y, z) {                               // smooth value noise, 0..1
  const xi = Math.floor(x), yi = Math.floor(y), zi = Math.floor(z);
  const s = t => t * t * (3 - 2 * t);
  const fx = s(x - xi), fy = s(y - yi), fz = s(z - zi);
  const l = (a, b, t) => a + (b - a) * t;
  const c = (i, j, k) => hash(xi + i, yi + j, zi + k);
  return l(l(l(c(0, 0, 0), c(1, 0, 0), fx), l(c(0, 1, 0), c(1, 1, 0), fx), fy),
           l(l(c(0, 0, 1), c(1, 0, 1), fx), l(c(0, 1, 1), c(1, 1, 1), fx), fy), fz);
}
const lerp = (a, b, t) => a + (b - a) * t;
const ranged = (lo, hi, r, e) => lerp(lo, hi, e && e !== 1 ? Math.pow(r, e) : r);
const ramp = (x, a, b) => b <= a ? (x >= a ? 1 : 0) : Math.min(1, Math.max(0, (x - a) / (b - a)));
function vecOf(x, def) { const v = vec(x, def); return [v[0] || 0, v[1] || 0, v[2] || 0]; }

// A per-particle random number for operator k, slot n: no storage, the same every frame.
const pr = (p, k, n) => hash(p.seed, k, n);

// How much of an operator applies at this point of a particle's life ("operator blending").
function blendWeight(c, f) {
  let w = 1;
  if (c.blendinstart != null || c.blendinend != null) w *= ramp(f, num(c.blendinstart, 0), num(c.blendinend, 0));
  if (c.blendoutstart != null || c.blendoutend != null) w *= 1 - ramp(f, num(c.blendoutstart, 1), num(c.blendoutend, 1));
  return w;
}

// ---- loading -----------------------------------------------------------------------------------

const particleDefs = new Map();
async function particleDef(path) {
  if (!particleDefs.has(path)) particleDefs.set(path, (async () => {
    const j = await getJson(path);
    if (!j) { missing('particle system not found: ' + path); return null; }
    const def = {
      path, maxcount: num(j.maxcount, 100), starttime: num(j.starttime, 0),
      animation: val(j.animationmode) || 'sequence', sequence: num(j.sequencemultiplier, 1),
      emitters: (j.emitter || []).map(comp), initializers: (j.initializer || []).map(comp),
      operators: (j.operator || []).map(comp), renderer: comp((j.renderer || [])[0] || { name: 'sprite' }),
      controlpoints: [], children: [], mat: null,
    };
    for (const c of j.controlpoint || []) def.controlpoints[num(c.id, 0)] = { offset: vecOf(c.offset, [0, 0, 0]), pointer: bool(c.locktopointer, false) || !!(num(c.flags, 0) & 1) };
    for (const e of def.emitters) if (!/^(sphere|box)random$/.test(e.name)) missing('particle emitter: ' + e.name);
    for (const c of def.initializers) if (!INIT[c.name]) missing('particle initializer: ' + c.name);
    for (const c of def.operators) if (!OPS[c.name]) missing('particle operator: ' + c.name);
    for (const r of (j.renderer || []).slice(1)) missing('second particle renderer: ' + r.name);
    if (!/^(sprite|spritetrail|rope|ropetrail)$/.test(def.renderer.name)) missing('particle renderer: ' + def.renderer.name);

    const m = await getJson(val(j.material));
    const pass = m && m.passes && m.passes[0];
    if (!pass) { missing('particle material: ' + j.material); return null; }
    const rope = /^rope/.test(def.renderer.name), trail = /trail$/.test(def.renderer.name);
    def.rope = rope;
    // Rope renderers keep "genericparticle" in their material: the rope shader is chosen here.
    const shader = rope && pass.shader === 'genericparticle' ? 'genericropeparticle' : pass.shader;
    def.mat = await material(shader, {
      combos: pass.combos || {}, constants: { ...(pass.constantshadervalues || {}), ...userShaderValues(pass) }, textures: pass.textures || [],
      blending: pass.blending || 'translucent',
      engineCombos: loaded => {
        const t = loaded[0], sheet = t && t.sheet;
        const c = { GS_ENABLED: 0, THICKFORMAT: 1, TRAILRENDERER: trail ? 1 : 0 };
        if (sheet && !rope) {
          c.SPRITESHEET = 1;
          c.SPRITESHEETBLEND = bool(j.noframeblending, false) || def.animation === 'randomframe' ? 0 : 1;
          c.SPRITESHEETBLENDNPOT = t.w !== t.res[0] ? 1 : 0;
        }
        if (rope && bool(def.renderer.uvscrolling, false)) {
          c.TRAILSCROLLALPHA = 1;
          c.TRAILFADEALPHA = bool(def.renderer.fadealpha, false) ? 1 : 0;
          c.TRAILFADESIZE = bool(def.renderer.fadesize, false) ? 1 : 0;
        }
        return c;
      },
    });
    if (!def.mat) return null;
    for (const c of j.children || []) {
      const d = await particleDef(c.name);
      if (!d) continue;
      const scale = vecOf(c.scale, [1, 1, 1]);
      if (scale[0] !== 1 || scale[1] !== 1) missing('scaled child particle system');
      def.children.push({
        def: d, type: val(c.type) || 'static', origin: vecOf(c.origin, [0, 0, 0]), maxcount: num(c.maxcount, 10),
        probability: num(c.probability, 1),
      });
    }
    return def;
  })());
  return particleDefs.get(path);
}

// What the scene's layer changes for its copy of the system ("instance override").
function overrides(io) {
  io = io || {};
  const o = {
    count: num(io.count, 1), rate: num(io.rate, 1), size: num(io.size, 1), speed: num(io.speed, 1),
    lifetime: num(io.lifetime, 1), alpha: num(io.alpha, 1), brightness: num(io.brightness, 1),
    color: io.colorn != null ? vecOf(io.colorn, [1, 1, 1]) : io.color != null ? vecOf(io.color, [255, 255, 255]).map(x => x / 255) : [1, 1, 1],
    cp: [],
  };
  for (let i = 0; i < 8; i++) if (io['controlpoint' + i] != null) o.cp[i] = vecOf(io['controlpoint' + i], [0, 0, 0]);
  return o;
}

async function loadParticles(o) {
  const def = await particleDef(o.particle);
  if (!def) return null;
  return new ParticleSystem(def, overrides(o.instanceoverride), o.id || 1);
}

// ---- simulation --------------------------------------------------------------------------------

// One batch per system definition (the root and each kind of child), drawn with one material.
// Emitter "instances" feed particles into a batch: the root's own, and those made by child events.
class ParticleSystem {
  constructor(def, io, seed) {
    this.def = def; this.io = io; this.seed = seed;
    this.batches = new Map();
    this.batchFor(def);
    this.reset();
  }
  batchFor(def) {
    if (!this.batches.has(def)) {
      this.batches.set(def, { def, particles: [], verts: null });
      for (const c of def.children) this.batchFor(c.def);
    }
    return this.batches.get(def);
  }
  reset() {
    this.rand = rng(this.seed * 7919 + 17);
    this.t = 0; this.nextSeed = 1;
    for (const b of this.batches.values()) b.particles.length = 0;
    this.instances = [];
    this.addInstance(this.def, () => [0, 0, 0], null, true);
    this.local = { pointer: [0, 0, 0] };
    for (let left = this.def.starttime; left > 1e-6; left -= 1 / 30) this.step(Math.min(1 / 30, left));
    this.t = 0;                              // the head start happened before time 0: else every later
  }                                          // frame looks like a step back in time and starts over
  addInstance(def, at, follow, root, parentCp) {
    const inst = { def, at, follow, root, emitters: def.emitters.map(e => ({ e, t: 0, acc: 0, burst: false, on: true, phase: 0, emitted: 0 })), done: false };
    this.instances.push(inst);
    // Static children start with their parent instance.
    for (const c of def.children) if (c.type === 'static') this.addInstance(c.def, () => { const p = at(); return [p[0] + c.origin[0], p[1] + c.origin[1], p[2] + c.origin[2]]; }, null, false);
    return inst;
  }
  controlPoint(def, i) {
    const cp = def.controlpoints[i];
    if (cp && cp.pointer) return this.local.pointer;
    if (def === this.def && this.io.cp[i]) return this.io.cp[i];
    return cp ? cp.offset : [0, 0, 0];
  }
  advance(t, pointerLocal) {
    if (pointerLocal) this.local.pointer = pointerLocal;
    if (t < this.t - 1e-6 || t - this.t > 600) this.reset();
    while (t - this.t > 1e-6) this.step(Math.min(1 / 30, t - this.t));
  }
  step(dt) {
    this.t += dt;
    for (const inst of this.instances) this.emit(inst, dt);
    this.instances = this.instances.filter(i => !i.done);
    for (const b of this.batches.values()) this.update(b, dt);
  }
  emit(inst, dt) {
    const def = inst.def, io = this.io, rate = inst.root ? io.rate * io.count : 1;
    let live = false;
    for (const s of inst.emitters) {
      const e = s.e;
      s.t += dt;
      const delay = num(e.delay, 0), duration = num(e.duration, 0);
      if (s.t < delay) { live = true; continue; }
      if (duration > 0 && s.t - delay > duration) continue;
      // "Random periodic emission": on for a while, then off for a while.
      if (e.maxperiodicduration != null || e.minperiodicduration != null) {
        s.phase -= dt;
        if (s.phase <= 0) {
          s.on = !s.on;
          s.phase = s.on ? ranged(num(e.minperiodicduration, 2), num(e.maxperiodicduration, 3), this.rand())
                         : ranged(num(e.minperiodicdelay, 1), num(e.maxperiodicdelay, 2), this.rand());
          if (s.on) { s.burst = false; s.emitted = 0; }
        }
        if (!s.on) { live = true; continue; }
      }
      const cap = num(e.maxtoemitperperiod, 0);
      const spawn = () => { if (!cap || s.emitted < cap) { s.emitted++; this.spawn(inst, e); } };
      if (!s.burst) { s.burst = true; for (let i = Math.round(num(e.instantaneous, 0) * (inst.root ? io.count : 1)); i > 0; i--) spawn(); }
      const r = num(e.rate, 10) * rate;
      if (r > 0) {
        s.acc += r * dt;
        for (; s.acc >= 1; s.acc--) spawn();
        live = true;
      }
    }
    // An instance made by an event ends when its emitters are done, or when the particle it
    // follows dies.
    if (!inst.root && (!live || (inst.follow && !inst.follow.alive))) inst.done = true;
  }
  spawn(inst, e) {
    const def = inst.def, b = this.batchFor(def), io = inst.root ? this.io : null, R = this.rand;
    if (b.particles.length >= def.maxcount * (io ? io.count : 1)) return;
    const p = {
      alive: true, seed: this.nextSeed++, age: 0, life: 1, pos: [0, 0, 0], vel: [0, 0, 0], rot: [0, 0, 0], av: [0, 0, 0],
      size0: 20, size: 20, col0: [1, 1, 1], col: [1, 1, 1], a0: 1, a: 1, frame: 0, hist: null, histT: 0, born: null,
    };
    // Where: a random point around the emitter (sphere or box), scaled per axis by "directions".
    const at = inst.at(), dir = vecOf(e.directions, [1, 1, 0]), sign = vecOf(e.sign, [0, 0, 0]);
    const cp = this.controlPoint(def, num(e.controlpoint, 0)), origin = vecOf(e.origin, [0, 0, 0]);
    let off;
    if (e.name === 'boxrandom') {
      const lo = vecOf(e.distancemin, [0, 0, 0]), hi = vecOf(e.distancemax, [256, 256, 0]);
      off = [0, 1, 2].map(i => lerp(lo[i], hi[i], R()) * (R() < 0.5 ? -1 : 1) * dir[i]);
    } else {
      let d = [R() * 2 - 1, R() * 2 - 1, R() * 2 - 1];
      for (let k = 0; k < 8 && d[0] * d[0] + d[1] * d[1] + d[2] * d[2] > 1; k++) d = [R() * 2 - 1, R() * 2 - 1, R() * 2 - 1];
      d = d.map((x, i) => dir[i] ? x : 0);
      const n = Math.hypot(d[0], d[1], d[2]) || 1;
      const dist = lerp(num(e.distancemin, 0), num(e.distancemax, 256), R());
      off = d.map((x, i) => x / n * dist * dir[i]);
      const speed = lerp(num(e.speedmin, 0), num(e.speedmax, 0), R());
      if (speed) for (let i = 0; i < 3; i++) p.vel[i] = d[i] / n * speed;
    }
    for (let i = 0; i < 3; i++) {
      if (sign[i] > 0) off[i] = Math.abs(off[i]); else if (sign[i] < 0) off[i] = -Math.abs(off[i]);
      p.pos[i] = at[i] + origin[i] + cp[i] + off[i];
    }
    for (const c of def.initializers) { const f = INIT[c.name]; if (f) f(c, p, R, this, def); }
    if (io) {
      p.life *= io.lifetime; p.size0 *= io.size; p.a0 *= io.alpha;
      for (let i = 0; i < 3; i++) { p.vel[i] *= io.speed; p.col0[i] *= io.color[i] * io.brightness; }
    }
    p.size = p.size0; p.a = p.a0; p.col = p.col0.slice();
    p.born = p.pos.slice();
    if (def.animation === 'randomframe') p.frame = R();
    b.particles.push(p);
    for (const c of def.children) {
      if (c.type === 'static' || this.rand() > c.probability) continue;
      if (this.instances.filter(i => i.def === c.def).length >= c.maxcount) continue;
      if (c.type === 'eventfollow') this.addInstance(c.def, () => [p.pos[0] + c.origin[0], p.pos[1] + c.origin[1], p.pos[2] + c.origin[2]], p, false);
      else if (c.type === 'eventspawn') { const q = p.pos.slice(); this.addInstance(c.def, () => [q[0] + c.origin[0], q[1] + c.origin[1], q[2] + c.origin[2]], null, false); }
    }
  }
  update(b, dt) {
    const def = b.def, list = b.particles;
    let n = 0;
    for (const p of list) {
      p.age += dt;
      if (p.age >= p.life) {
        p.alive = false;
        for (const c of def.children) if (c.type === 'eventdeath' && this.rand() <= c.probability &&
            this.instances.filter(i => i.def === c.def).length < c.maxcount) {
          const q = p.pos.slice();
          this.addInstance(c.def, () => [q[0] + c.origin[0], q[1] + c.origin[1], q[2] + c.origin[2]], null, false);
        }
        continue;
      }
      const f = p.age / p.life;
      p.size = p.size0; p.a = p.a0;
      p.col[0] = p.col0[0]; p.col[1] = p.col0[1]; p.col[2] = p.col0[2];
      def.operators.forEach((c, k) => { const op = OPS[c.name]; if (op) op(c, p, dt, f, k, this, def); });
      if (def.rope && def.renderer.name === 'ropetrail') this.record(p, def.renderer, dt);
      list[n++] = p;
    }
    list.length = n;
  }
  // A trail keeps the particle's last positions, one every length / segments seconds.
  record(p, r, dt) {
    const segs = Math.max(1, Math.round(num(r.segments, 4))), every = num(r.length, 1) / segs;
    if (!p.hist) { p.hist = [p.pos.slice()]; p.histT = 0; }
    p.histT += dt;
    if (p.histT >= every) {
      p.histT -= every;
      p.hist.unshift(p.pos.slice());
      if (p.hist.length > segs) p.hist.pop();
    }
  }
}

// Initializers: set a particle up when it is born.
const INIT = {
  lifetimerandom: (c, p, R) => { p.life = Math.max(0.01, ranged(num(c.min, 0), num(c.max, 1), R(), num(c.exponent, 1))); },
  sizerandom: (c, p, R) => { p.size0 = ranged(num(c.min, 5), num(c.max, 50), R(), num(c.exponent, 1)); },
  alpharandom: (c, p, R) => { p.a0 = ranged(num(c.min, 0.05), num(c.max, 1), R(), num(c.exponent, 1)); },
  colorrandom: (c, p, R) => {
    const lo = vecOf(c.min, [0, 0, 0]), hi = vecOf(c.max, [255, 255, 255]), r = R(), e = num(c.exponent, 1);
    for (let i = 0; i < 3; i++) p.col0[i] = ranged(lo[i], hi[i], r, e) / 255;
  },
  hsvcolorrandom: (c, p, R) => {
    let h = ranged(num(c.huemin, 0), num(c.huemax, 1), R());
    const steps = num(c.huesteps, 0);
    if (steps > 1) h = Math.floor(h * steps) / steps;
    const s = ranged(num(c.saturationmin, 0.5), num(c.saturationmax, 1), R()), v = ranged(num(c.valuemin, 0.5), num(c.valuemax, 1), R());
    const k = n => (n + h * 6) % 6;
    p.col0 = [5, 3, 1].map(n => v - v * s * Math.max(0, Math.min(k(n), 4 - k(n), 1)));
  },
  colorlist: (c, p, R) => {
    const list = [].concat(val(c.colors) || []);
    if (list.length) p.col0 = vecOf(list[Math.floor(R() * list.length) % list.length], [1, 1, 1]);
  },
  velocityrandom: (c, p, R) => {
    const lo = vecOf(c.min, [-32, -32, 0]), hi = vecOf(c.max, [32, 32, 0]), e = num(c.exponent, 1);
    for (let i = 0; i < 3; i++) p.vel[i] += ranged(lo[i], hi[i], R(), e);
  },
  rotationrandom: (c, p, R) => {
    const lo = vecOf(c.min, [0, 0, 0]), hi = vecOf(c.max, [0, 0, TAU]);
    for (let i = 0; i < 3; i++) p.rot[i] = lerp(lo[i], hi[i], R());
  },
  angularvelocityrandom: (c, p, R) => {
    const lo = vecOf(c.min, [0, 0, -5]), hi = vecOf(c.max, [0, 0, 5]), e = num(c.exponent, 1);
    for (let i = 0; i < 3; i++) p.av[i] = ranged(lo[i], hi[i], R(), e);
  },
  // A gust: the direction turns around "right" by an amount that drifts with time (noise).
  turbulentvelocityrandom: (c, p, R, sys) => {
    const fwd = vecOf(c.forward, [0, 1, 0]), scale = num(c.scale, 1);
    const phase = lerp(num(c.phasemin, 0), num(c.phasemax, 0.1), R());
    const a = num(c.offset, 0) + (noise((sys.t + phase) * num(c.timescale, 1), 0.5, p.seed % 97) * 2 - 1) * scale * Math.PI;
    const ca = Math.cos(a), sa = Math.sin(a);
    const speed = lerp(num(c.speedmin, 100), num(c.speedmax, 250), R());
    p.vel[0] += (fwd[0] * ca - fwd[1] * sa) * speed;
    p.vel[1] += (fwd[0] * sa + fwd[1] * ca) * speed;
    p.vel[2] += fwd[2] * speed;
  },
  positionoffsetrandom: (c, p, R) => {
    const d = num(c.distance, 100), a = R() * TAU, r = Math.sqrt(R()) * d;
    p.pos[0] += Math.cos(a) * r; p.pos[1] += Math.sin(a) * r;
  },
  inheritcontrolpointvelocity: () => {},                // control points don't move yet
};

// Operators: change a particle every step. k is the operator's place in the list (for its own
// per-particle random numbers).
const OPS = {
  movement: (c, p, dt) => {
    const g = vecOf(c.gravity, [0, 0, 0]), drag = num(c.drag, 0);
    for (let i = 0; i < 3; i++) {
      p.vel[i] += g[i] * dt;
      p.vel[i] -= p.vel[i] * Math.min(1, drag * dt);
      p.pos[i] += p.vel[i] * dt;
    }
  },
  angularmovement: (c, p, dt) => {
    const force = vecOf(c.force, [0, 0, 0]), drag = num(c.drag, 0);
    for (let i = 0; i < 3; i++) {
      p.av[i] += force[i] * dt;
      p.av[i] -= p.av[i] * Math.min(1, drag * dt);
      p.rot[i] += p.av[i] * dt;
    }
  },
  alphafade: (c, p, dt, f) => {
    const fi = num(c.fadeintime, 0.5), fo = num(c.fadeouttime, 0.5);
    if (fi > 0 && f < fi) p.a *= f / fi;
    if (f > fo) p.a *= fo < 1 ? Math.max(0, 1 - (f - fo) / (1 - fo)) : 1;
  },
  sizechange: (c, p, dt, f) => { p.size *= lerp(num(c.startvalue, 1), num(c.endvalue, 0), ramp(f, num(c.starttime, 0), num(c.endtime, 1))); },
  alphachange: (c, p, dt, f) => { p.a *= lerp(num(c.startvalue, 1), num(c.endvalue, 0), ramp(f, num(c.starttime, 0), num(c.endtime, 1))); },
  colorchange: (c, p, dt, f) => {
    const s = vecOf(c.startvalue, [1, 1, 1]), e = vecOf(c.endvalue, [0, 0, 0]), t = ramp(f, num(c.starttime, 0), num(c.endtime, 1));
    for (let i = 0; i < 3; i++) p.col[i] *= lerp(s[i], e[i], t);
  },
  // Oscillators swing between their low and high scale at a per-particle frequency and phase.
  oscillatealpha: (c, p, dt, f, k) => {
    const w = blendWeight(c, f);
    const fr = lerp(num(c.frequencymin, 1), num(c.frequencymax, 10), pr(p, k, 0)), ph = lerp(num(c.phasemin, 0), num(c.phasemax, TAU), pr(p, k, 1));
    const s = lerp(num(c.scalemin, 0), num(c.scalemax, 1), 0.5 + 0.5 * Math.sin(p.age * fr + ph));
    p.a *= lerp(1, s, w);
  },
  oscillatesize: (c, p, dt, f, k) => {
    const w = blendWeight(c, f);
    const fr = lerp(num(c.frequencymin, 1), num(c.frequencymax, 10), pr(p, k, 0)), ph = lerp(num(c.phasemin, 0), num(c.phasemax, TAU), pr(p, k, 1));
    const s = lerp(num(c.scalemin, 0.8), num(c.scalemax, 1.2), 0.5 + 0.5 * Math.sin(p.age * fr + ph));
    p.size *= lerp(1, s, w);
  },
  oscillateposition: (c, p, dt, f, k) => {
    const w = blendWeight(c, f), mask = vecOf(c.mask, [1, 1, 0]);
    for (let i = 0; i < 3; i++) {
      if (!mask[i]) continue;
      const fr = lerp(num(c.frequencymin, 1), num(c.frequencymax, 5), pr(p, k, i * 3));
      const ph = lerp(num(c.phasemin, 0), num(c.phasemax, TAU), pr(p, k, i * 3 + 1));
      const s = lerp(num(c.scalemin, 0), num(c.scalemax, 10), pr(p, k, i * 3 + 2));
      p.pos[i] += mask[i] * s * w * (Math.sin(p.age * fr + ph) - Math.sin((p.age - dt) * fr + ph));
    }
  },
  turbulence: (c, p, dt, f, k, sys) => {
    const w = blendWeight(c, f), mask = vecOf(c.mask, [1, 1, 0]), sc = num(c.scale, 0.01);
    const speed = lerp(num(c.speedmin, 500), num(c.speedmax, 1000), pr(p, k, 0));
    const tt = (sys.t + lerp(num(c.phasemin, 0), num(c.phasemax, 0), pr(p, k, 1))) * num(c.timescale, 20) * sc;
    const x = p.pos[0] * sc, y = p.pos[1] * sc, z = p.pos[2] * sc + tt;
    const v = [noise(x, y, z), noise(x + 31.4, y + 17.2, z), noise(x + 7.7, y + 51.3, z)];
    for (let i = 0; i < 3; i++) p.vel[i] += (v[i] * 2 - 1) * speed * mask[i] * w * dt;
  },
  vortex: (c, p, dt, f, k, sys, def) => {
    const axis = vecOf(c.axis, [0, 0, 1]), cp = sys.controlPoint(def, num(c.controlpoint, 0));
    const d = [p.pos[0] - cp[0], p.pos[1] - cp[1], p.pos[2] - cp[2]];
    const t = [axis[1] * d[2] - axis[2] * d[1], axis[2] * d[0] - axis[0] * d[2], axis[0] * d[1] - axis[1] * d[0]];
    const dist = Math.hypot(d[0], d[1], d[2]), tl = Math.hypot(t[0], t[1], t[2]) || 1;
    const speed = lerp(num(c.speedinner, 2500), num(c.speedouter, 0), ramp(dist, num(c.distanceinner, 500), num(c.distanceouter, 650)));
    // Steer the velocity around the axis (a trail is drawn along the velocity, so it must turn too).
    const w = blendWeight(c, f), along = (p.vel[0] * t[0] + p.vel[1] * t[1] + p.vel[2] * t[2]) / tl;
    for (let i = 0; i < 3; i++) p.vel[i] += t[i] / tl * (speed - along) * w;
  },
  controlpointattract: (c, p, dt, f, k, sys, def) => {
    const cp = sys.controlPoint(def, num(c.controlpoint, 0)), o = vecOf(c.offset != null ? c.offset : c.origin, [0, 0, 0]);
    const d = [cp[0] + o[0] - p.pos[0], cp[1] + o[1] - p.pos[1], cp[2] + o[2] - p.pos[2]], dist = Math.hypot(d[0], d[1], d[2]);
    if (dist > num(c.threshold, 512) || dist < 1e-3) return;
    const s = num(c.scale, 512) * dt * blendWeight(c, f);
    for (let i = 0; i < 3; i++) p.vel[i] += d[i] / dist * s;
  },
  capvelocity: (c, p, dt, f) => {
    const m = num(c.maxspeed, 100), v = Math.hypot(p.vel[0], p.vel[1], p.vel[2]);
    if (v > m) { const s = lerp(1, m / v, blendWeight(c, f)); for (let i = 0; i < 3; i++) p.vel[i] *= s; }
  },
};

// ---- drawing -----------------------------------------------------------------------------------

const ATTRIBS = ['a_Position', 'a_TexCoord', 'a_TexCoordVec4', 'a_Color', 'a_TexCoordVec4C1', 'a_TexCoordC2',
  'a_PositionVec4', 'a_TexCoordVec4C2', 'a_TexCoordVec4C3', 'a_TexCoordC4', 'a_Normal', 'a_Tangent4'];   // the last two: models.js
const SPRITE_FLOATS = 17, ROPE_FLOATS = 26;
let pgl = null;                                         // the particle vertex arrays, made on first use
function particleGL() {
  if (pgl) return pgl;
  const vbo = gl.createBuffer(), ibo = gl.createBuffer();
  const layout = (stride, list) => {
    const vao = gl.createVertexArray();
    gl.bindVertexArray(vao);
    gl.bindBuffer(gl.ARRAY_BUFFER, vbo);
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, ibo);
    for (const [loc, n, off] of list) { gl.enableVertexAttribArray(loc); gl.vertexAttribPointer(loc, n, gl.FLOAT, false, stride * 4, off * 4); }
    gl.bindVertexArray(null);
    return vao;
  };
  pgl = {
    vbo, ibo, quads: 0,
    sprite: layout(SPRITE_FLOATS, [[0, 3, 0], [2, 4, 3], [5, 2, 7], [3, 4, 9], [4, 4, 13]]),
    rope: layout(ROPE_FLOATS, [[6, 4, 0], [2, 4, 4], [4, 4, 8], [7, 4, 12], [8, 4, 16], [9, 2, 20], [3, 4, 22]]),
  };
  return pgl;
}
function ensureIndices(quads) {
  const P = particleGL();
  if (quads <= P.quads) return;
  let n = Math.max(1024, P.quads);
  while (n < quads) n *= 2;
  const idx = new Uint32Array(n * 6);
  for (let i = 0; i < n; i++) idx.set([i * 4, i * 4 + 1, i * 4 + 2, i * 4 + 2, i * 4 + 1, i * 4 + 3], i * 6);
  gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, P.ibo);
  gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, idx, gl.STATIC_DRAW);
  P.quads = n;
}
function grow(b, floats) {
  if (!b.verts || b.verts.length < floats) b.verts = new Float32Array(Math.max(floats, (b.verts ? b.verts.length : 0) * 2));
  return b.verts;
}

const CORNERS = [[0, 0], [1, 0], [0, 1], [1, 1]];
function spriteVerts(b) {
  const def = b.def, list = b.particles, v = grow(b, list.length * 4 * SPRITE_FLOATS), seq = def.sequence;
  let o = 0;
  for (const p of list) {
    const f = Math.min(0.9999, p.age / p.life);
    const life = def.animation === 'randomframe' ? p.frame : Math.min(0.9999, (f * seq) % 1);
    for (const [u, w] of CORNERS) {
      v[o++] = p.pos[0]; v[o++] = p.pos[1]; v[o++] = p.pos[2];
      v[o++] = u; v[o++] = w; v[o++] = p.rot[2]; v[o++] = p.size;
      v[o++] = p.rot[0]; v[o++] = p.rot[1];
      v[o++] = p.col[0]; v[o++] = p.col[1]; v[o++] = p.col[2]; v[o++] = Math.max(0, Math.min(1, p.a));
      v[o++] = p.vel[0]; v[o++] = p.vel[1]; v[o++] = p.vel[2]; v[o++] = life;
    }
  }
  return list.length;
}
// One rope segment: start and end points with their spline handles, size, colour and place.
function ropeSegment(v, o, a, b, ta, tb, sa, sb, ca, cb, len, place) {
  for (const [u, w] of CORNERS) {
    v[o++] = a[0]; v[o++] = a[1]; v[o++] = a[2]; v[o++] = sa;
    v[o++] = b[0]; v[o++] = b[1]; v[o++] = b[2]; v[o++] = len;
    v[o++] = a[0] - ta[0]; v[o++] = a[1] - ta[1]; v[o++] = a[2] - ta[2]; v[o++] = place;
    v[o++] = b[0] + tb[0]; v[o++] = b[1] + tb[1]; v[o++] = b[2] + tb[2]; v[o++] = sb;
    v[o++] = cb[0]; v[o++] = cb[1]; v[o++] = cb[2]; v[o++] = cb[3];
    v[o++] = u; v[o++] = w;
    v[o++] = ca[0]; v[o++] = ca[1]; v[o++] = ca[2]; v[o++] = ca[3];
  }
  return o;
}
const tangent = (prev, next) => [(next[0] - prev[0]) / 6, (next[1] - prev[1]) / 6, (next[2] - prev[2]) / 6];
function ropeVerts(b) {
  const def = b.def, list = b.particles;
  const colour = p => [p.col[0], p.col[1], p.col[2], Math.max(0, Math.min(1, p.a))];
  if (def.renderer.name === 'rope') {                  // one line through the particles, oldest first
    const n = list.length - 1;
    if (n < 1) return 0;
    const v = grow(b, n * 4 * ROPE_FLOATS);
    let o = 0;
    for (let i = 0; i < n; i++) {
      const p0 = list[Math.max(0, i - 1)].pos, p1 = list[i].pos, p2 = list[i + 1].pos, p3 = list[Math.min(n, i + 2)].pos;
      o = ropeSegment(v, o, p1, p2, tangent(p0, p2), tangent(p1, p3), list[i].size, list[i + 1].size, colour(list[i]), colour(list[i + 1]), n + 1, n - i);
    }
    return n;
  }
  // "ropetrail": a line behind each particle through the places it has been.
  let segs = 0;
  for (const p of list) segs += p.hist ? p.hist.length : 0;
  const v = grow(b, Math.max(1, segs) * 4 * ROPE_FLOATS);
  let o = 0, n = 0;
  for (const p of list) {
    if (!p.hist) continue;
    const pts = [p.pos].concat(p.hist), c = colour(p);
    for (let i = 0; i + 1 < pts.length; i++, n++) {
      const a = pts[i], z = pts[i + 1];
      o = ropeSegment(v, o, a, z, tangent(pts[Math.max(0, i - 1)], z), tangent(a, pts[Math.min(pts.length - 1, i + 2)]),
        p.size, p.size, c, c, pts.length, i);
    }
  }
  return n;
}

// The inverse on the layer's own z = 0 plane, as the flat camera sees it: for the mouse.
function invert2d(m) {
  const a = m[0], b = m[1], c = m[4], d = m[5], tx = m[12], ty = m[13], det = a * d - b * c || 1;
  const ia = d / det, ib = -b / det, ic = -c / det, id = a / det;
  return new Float32Array([ia, ib, 0, 0, ic, id, 0, 0, 0, 0, 1, 0, -(ia * tx + ic * ty), -(ib * tx + id * ty), 0, 1]);
}

function drawParticles(L, proj, pointerScene) {
  const sys = L.particle, inv = invert2d(L.m);
  const pl = [inv[0] * pointerScene[0] + inv[4] * pointerScene[1] + inv[12], inv[1] * pointerScene[0] + inv[5] * pointerScene[1] + inv[13], 0];
  sys.advance(time - (L.t0 || 0), pl);
  const P = particleGL(), mvp = mat4mul(proj, L.m);
  for (const b of sys.batches.values()) {
    const def = b.def, rope = def.rope;
    const n = rope ? ropeVerts(b) : spriteVerts(b);
    if (!n) continue;
    ensureIndices(n);
    const t0 = def.mat.loaded[0], r = def.renderer, sheet = t0 && t0.sheet;
    let rv0 = [0, 0, 0, 0], rv1 = [0, 0, 0, 0];
    if (r.name === 'spritetrail') rv0 = [num(r.length, 0.05), num(r.maxlength, 10), num(r.minlength, 0), 0];
    if (r.name === 'ropetrail') {
      const segs = Math.max(1, Math.round(num(r.segments, 4)));
      rv0 = [segs, 0, 1, segs];
    }
    if (r.name === 'rope') rv0 = [n + 1, 0, 1, n + 1];
    if (sheet && !rope) rv1 = [sheet.w / t0.res[0], sheet.h / t0.res[1], sheet.frames, sheet.h / sheet.w];
    const floats = n * 4 * (rope ? ROPE_FLOATS : SPRITE_FLOATS);
    draw(def.mat, screen.rt, {
      mvp, model: L.m, vp: proj, tex: def.mat.loaded.slice(),
      over: { g_RenderVar0: rv0, g_RenderVar1: rv1, g_ModelMatrixInverse: invert4(L.m), g_EyePosition: [0, 0, 1e5] },
      drawCall: () => {
        gl.bindBuffer(gl.ARRAY_BUFFER, P.vbo);
        gl.bufferData(gl.ARRAY_BUFFER, b.verts.subarray(0, floats), gl.STREAM_DRAW);
        gl.bindVertexArray(rope ? P.rope : P.sprite);
        gl.drawElements(gl.TRIANGLES, n * 6, gl.UNSIGNED_INT, 0);
        gl.bindVertexArray(null);
      },
    });
  }
}
