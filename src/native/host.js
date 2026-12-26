// host.js - what scripts.js and values.js (src/scene) find around them when the scene player runs them. basepack.js puts the three into one function, which src/native/script.c calls with N, its own
// functions. A layer's numbers are kept here as the scripts wrote them and handed to C each time one is set.

let time = 0, nodes = [], nextId = 1, scene = N.scene, now = 0, day = 0;
props = N.props;
const own = {};                              // the scene's own values of its settings
for (const k in props) own[k] = props[k] && props[k].value;
const bare = v => v && typeof v === 'object' && 'value' in v ? v.value : v;
for (const [k, v] of Object.entries(N.chosen)) (props[k] || (props[k] = {})).value = bare(v);
const window = {}, sceneUrl = '', animated = [], handlers = {}, pointer = [0.5, 0.5];
const screen = { w: 1, h: 1, get cam() { return { vp: N.view() }; } };
const report = { scriptErrors: [], missing: [], set audio(on) { N.hears(); }, set media(on) { N.asks(); } };
const console = { log() {}, info() {}, warn() {}, error() {} };
const audio = { sets: N.sound };
function missing(what) { if (report.missing.length < 50 && !report.missing.includes(what)) report.missing.push(what); }
const getText = async path => N.file(path);
const edgeSigns = () => null, setCover = () => {}, dayFraction = () => day;
const pointerScene = () => N.pointer();
function world(n) { const [m4, visible] = N.world(n.at); return { m4, m: [m4[0], m4[1], 0, m4[4], m4[5], 0, m4[12], m4[13], 1], visible }; }
const livewallMedia = m => window.livewallMedia(m);   // scripts.js sets it
function addEventListener(type, f) { (handlers[type] || (handlers[type] = [])).push(f); }
const invert4 = m => N.invert(m), mat4mul = (a, b) => b.map((x, i) => [0, 1, 2, 3].reduce((s, k) => s + a[k * 4 + i % 4] * b[(i & ~3) + k], 0));

const scriptTimers = sceneTimers(() => now);

// ---- what scripts keep from one run to the next (localStorage) ----
const kept = new Map();
let keptChanged = false;
try { for (const [k, v] of Object.entries(JSON.parse(N.stored))) kept.set(k, String(v)); } catch { /* nothing yet */ }
window.localStorage = {
  get length() { return kept.size; }, key: i => [...kept.keys()][i],
  getItem: k => kept.has(k) ? kept.get(k) : null,
  setItem(k, v) { if (kept.get(k) !== v) { kept.set(k, v); keptChanged = true; } },
  removeItem(k) { if (kept.delete(k)) keptChanged = true; },
};

// ---- layers ----
// A layer's values, in the order script.c gives them their places.
const PLACES = 11;
class Node {
  constructor(at) { this.at = at; }
  get origin() { return this._origin; } set origin(v) { this._origin = v; N.put(this.at * PLACES, v); }
  get scale() { return this._scale; } set scale(v) { this._scale = v; N.put(this.at * PLACES + 1, v); }
  get angles() { return this._angles; } set angles(v) { this._angles = v; N.put(this.at * PLACES + 2, v); }
  get color() { return this._color; } set color(v) { this._color = v; N.put(this.at * PLACES + 3, v); }
  get depth() { return this._depth; } set depth(v) { this._depth = v; N.put(this.at * PLACES + 4, v); }
  get alpha() { return this._alpha; } set alpha(v) { this._alpha = v; N.put(this.at * PLACES + 5, v); }
  get brightness() { return this._brightness; } set brightness(v) { this._brightness = v; N.put(this.at * PLACES + 6, v); }
  get own() { return this._own; } set own(v) { this._own = v; N.put(this.at * PLACES + 7, v); }
  get zoom() { return this._zoom; } set zoom(v) { this._zoom = v; N.put(this.at * PLACES + 8, v); }
  get intensity() { return this._intensity; } set intensity(v) { this._intensity = v; N.put(this.at * PLACES + 9, v); }
  get fov() { return this._fov; } set fov(v) { this._fov = v; N.put(this.at * PLACES + 10, v); }
  get text() { return this._text; } set text(v) { if (v !== this._text) { this._text = v; if (v != null) N.text(this.at, v); } }
  get pointsize() { return this._points; } set pointsize(v) { this._points = v; N.textSize(this.at, v); }
  get maxwidth() { return this._maxwidth; } set maxwidth(v) { this._maxwidth = v; N.textWidth(this.at, v); }
  get volume() { return this._volume; } set volume(v) { this._volume = v; N.loud(this.at, v); }
  get parent() { return this._parent; } set parent(p) { this._parent = p; N.parent(this.at, p ? p.at : -1); }
  get dead() { return this._dead; } set dead(v) { this._dead = v; if (v) N.remove(this.at); }
  get L() { return this._L === undefined ? this._L = layerOf(this) : this._L; }
}
// What a script may change of how a text looks, in the order text_look (text.c) has them.
const SIDE = { left: -1, top: -1, right: 1, bottom: 1 };
const TEXT_LOOK = { horizontalalign: 'center', verticalalign: 'center', padding: [32, 32], limitwidth: false, limitrows: false, maxrows: 1, limituseellipsis: false,
  backgroundcolor: [0, 0, 0], backgroundbrightness: 1, outlinecolor: [0, 0, 0], dropshadowcolor: [0, 0, 0], dropshadowopacity: 1, spacing: [0, 0], blockalign: false };
function textLook(n, api) {
  if (n.text == null) return;
  Object.keys(TEXT_LOOK).forEach((key, i) => {
    const first = TEXT_LOOK[key], many = Array.isArray(first) ? first.length : 0;
    let now = val(n.o[key]);
    now = many ? now == null ? toVec(first) : toVec(arr(now, many)) : now == null ? first : typeof first === 'number' ? num(now, first) : now;
    Object.defineProperty(api, key, { enumerable: true, get: () => many ? toVec(arr(now, many)) : now, set: v => {
      if (many ? !given(v, many) : typeof v !== typeof first) return;
      now = many ? toVec(arr(v, many)) : v;
      const a = many ? arr(v, many) : [typeof v === 'string' ? SIDE[v] || 0 : +v];
      N.textLook(n.at, i, a[0], a[1] || 0, a[2] || 0);
    } });
  });
}
// parent: undefined when C has it right already.
function adopt(o, at) {
  const n = new Node(at), made = makeNode(o);
  for (const k in made) if (k !== 'L') { if ('_' + k in EMPTY) n['_' + k] = made[k]; else n[k] = made[k]; }
  n._maxwidth = num(o.maxwidth, 0);
  n.sound = soundOf(o, at);
  return n;
}
const EMPTY = { _origin: 0, _scale: 0, _angles: 0, _color: 0, _depth: 0, _alpha: 0, _brightness: 0, _own: 0, _zoom: 0, _intensity: 0, _fov: 0, _text: 0, _maxwidth: 0, _parent: 0, _dead: 0 };

// A layer's sound (noise.c). While the user doesn't want to hear it scripts still see whether it plays; how long its files
// last is not known then, so to a script that asks, a sound played once has not ended.
function soundOf(o, at) {
  if (!o.sound || o.particle || o.text != null || ![].concat(o.sound).some(f => typeof f === 'string' && N.has(f))) return null;
  if (N.aloud) return { do: what => N.noise(at, what), get playing() { return N.noise(at, 0); } };
  const once = val(o.playbackmode) === 'single';
  let on = !bool(o.startsilent, false);
  return { get playing() { if (on && once) N.beyond(1); return on; }, set playing(v) { on = v; } };
}
const soundDo = (what, on) => s => { if (s.do) s.do(what); else s.playing = on; };
const soundPlay = soundDo(1, true), soundPause = soundDo(2, false), soundStop = soundDo(3, false);

// A material's values: C has them, under the shader's names; one the shader doesn't have is only remembered.
class Fixed {
  constructor(list) { this.places = new Map(); this.more = new Map(); for (let i = 0; i < list.length; i += 3) { const p = this.places.get(list[i]); if (p) p.push(list[i + 2]); else this.places.set(list[i], [list[i + 2]]); } }
  get(u) { const p = this.places.get(u); return p ? N.get(p[0]) : this.more.get(u); }
  set(u, v) { const p = this.places.get(u); if (p) for (const at of p) N.put(at, v); else this.more.set(u, v); }
}
class Material {
  constructor(at) { this.at = at; }
  read() { const l = N.material(this.at); this._fixed = new Fixed(l); this._keys = new Map(); for (let i = 0; i < l.length; i += 3) if (l[i + 1]) this._keys.set(l[i + 1], l[i]); }
  get fixed() { if (!this._fixed) this.read(); return this._fixed; }
  get keys() { if (!this._keys) this.read(); return this._keys; }
}
class Effect {
  constructor(o, l) { this.name = o && o.name || ''; this.index = l[0]; this.place = l[1]; this._visible = !!N.get(l[1]); this.passes = l[2].map(m => m < 0 ? {} : { mat: new Material(m) }); }
  get visible() { return this._visible; } set visible(v) { this._visible = v; N.put(this.place, v); }
}
// One of a jointed figure's animation layers: [blend, visible and additive's places, fps, frames, mode], or without the last three.
class FigureLayer {
  constructor(at, i, o, l) {
    this.node = at; this.i = i; this.name = o.name || ''; this.places = l; this.ended = [];
    this.anim = l[3] > 0 ? { fps: l[3], length: l[4], mode: l[5] } : null;
    this._rate = num(o.rate, 1); this._paused = null; this._at = 0; this._start = 0;
  }
  tell() { N.clock(this.node, this.i, this._at, this._start, this._rate, this._paused == null ? -1 : this._paused); }
  get blend() { return N.get(this.places[0]); } set blend(v) { N.put(this.places[0], v); }
  get visible() { return !!N.get(this.places[1]); } set visible(v) { N.put(this.places[1], v); }
  get additive() { return !!N.get(this.places[2]); } set additive(v) { N.put(this.places[2], v); }
  get rate() { return this._rate; } set rate(v) { this._rate = v; this.tell(); }
  get paused() { return this._paused; } set paused(v) { this._paused = v; this.tell(); }
  get at() { return this._at; } set at(v) { this._at = v; this.tell(); }
  get start() { return this._start; } set start(v) { this._start = v; this.tell(); }
}
// A particle system: the names scripts.js uses of ParticleSystem (particles.js).
const PARTS = ['count', 'rate', 'size', 'speed', 'lifetime', 'alpha', 'brightness'];
class Particles {
  constructor(at, first) {
    this.at = at; this.def = null; this.simTime = 0; this.stopped = false; this._emitting = true;
    const io = this.io = {}, list = (from, what) => {
      const o = {};
      for (let i = 0; i < 8; i++) Object.defineProperty(o, i, { get: () => N.get(from + i), set: v => { N.put(from + i, v); N.partsSet(at, what, i); } });
      return o;
    };
    PARTS.forEach((k, i) => Object.defineProperty(io, k, { get: () => N.get(first + i), set: v => { N.put(first + i, v); }, enumerable: true }));
    Object.defineProperty(io, 'color', { get: () => N.partsColor(at), set: v => { N.partsSet(at, 0, 0); N.put(first + 7, v); } });
    io.cp = list(first + 8, 1); io.cpAngle = list(first + 16, 2);
    this.batches = { values: () => { N.partsClear(at); return []; } };
  }
  get emitting() { return this._emitting; } set emitting(v) { this._emitting = v; N.partsEmit(this.at, v ? -1 : -2); }
  controlPoint(def, i) { return N.partsPoint(this.at, i); }
  emitNow(count) { N.partsEmit(this.at, Math.max(1, Math.min(1e6, Math.trunc(+count || 0)))); }
  reset() { N.partsReset(this.at); }
}
const ownClocks = new Set();                  // layers whose sprite sheet has a clock of its own
// A video texture, as the video element videoApi (scripts.js) talks to.
const films = new Set();
class Film {
  constructor(at) { this.at = at; this.el = this; this.ends = []; this.count = N.video(at, 5); films.add(this); }
  get duration() { return N.video(this.at, 1); }
  get currentTime() { return N.video(this.at, 0); } set currentTime(x) { N.video(this.at, 0, x); }
  get playbackRate() { return N.video(this.at, 2); } set playbackRate(x) { N.video(this.at, 2, x); }
  get loop() { return !N.video(this.at, 4); } set loop(x) { N.video(this.at, 4, x ? 0 : 1); }
  get paused() { return !N.video(this.at, 3); }
  get ended() { return this.paused && this.duration > 0 && this.currentTime >= this.duration; }
  play() { N.video(this.at, 3, 1); return { catch() {} }; }
  pause() { N.video(this.at, 3, 0); }
  passed() { const c = N.video(this.at, 5); for (; this.count < c; this.count++) this.ends.forEach(f => f()); }
}
function layerOf(n) {
  const l = N.layer(n.at), o = n.o;
  if (!l) return null;
  if ('model' in l) return { node: n, effects: [], model: {
    box: l.model && [l.model.slice(0, 3), l.model.slice(3)], materials: l.materials.map(([at, values]) => ({ mat: new Material(at), values })) } };
  if (l.parts >= 0) return { node: n, effects: [], particle: new Particles(n.at, l.parts) };
  const L = { node: n, at: n.at, fullscreen: l.fullscreen, textLayer: l.text, base: { loaded: [] }, _sheet: null };
  L.effects = l.effects.map(e => new Effect((o.effects || [])[e[0]], e));
  if (l.sheet) L.base.loaded[0] = { sheet: { list: l.sheet.map(t => ({ time: t })), total: l.sheet.reduce((a, t) => a + t, 0) } };
  if (l.video) { const f = new Film(n.at); L.base.loaded[0] = { video: { el: f, ended: f.ends } }; }
  if (l.layers) L.puppet = { layers: l.layers.map((x, i) => new FigureLayer(n.at, i, (o.animationlayers || [])[i] || {}, x)) };
  // A text layer's size changes with its text.
  for (const [k, f] of [['size', v => [v[0], v[1]]], ['ax', v => v[2]], ['ay', v => v[3]]])
    if (l.text) Object.defineProperty(L, k, { get: () => f(N.size(n.at)) }); else L[k] = f(N.size(n.at));
  Object.defineProperty(L, 'sheetClock', { get: () => L._sheet, set: c => { L._sheet = c; if (c) ownClocks.add(L); else { ownClocks.delete(L); N.sheet(n.at, -1); } } });
  return L;
}
function createNode(o) {
  // Lists of numbers as the scene files have them ("0 0 1").
  const at = N.make(JSON.stringify(o, (k, v) =>
    v && v.toConfigString ? v.toConfigString() : Array.isArray(v) && v.length && v.every(x => typeof x === 'number') ? v.join(' ') : v));
  if (at < 0) return adopt(o, -1);            // C says why, and it is left out
  const n = adopt(o, at);
  if (o.parent != null) n._parent = nodes.find(p => p.id === o.parent) || null;
  for (const k of ['origin', 'scale', 'angles', 'color', 'depth', 'alpha', 'brightness', 'own', 'zoom', 'intensity', 'fov']) n[k] = n['_' + k];
  if (n._text != null) N.text(at, n._text);
  nodes.push(n);
  return n;
}

// ---- keyframed values: C moves them (anim.c) and writes them where they are used ----
class Moving {                                // one animation, with the fields animation.js gives it
  constructor(i, o) {
    const p = o.options || {};
    this.i = i; this.name = typeof p.name === 'string' ? p.name : ''; this.fps = +p.fps; this.length = Math.trunc(+p.length);
    this.duration = this.length / this.fps; this.mode = p.mode === 'mirror' || p.mode === 'single' ? p.mode : 'loop';
    this.events = animationEvents(p.events || o.events);
  }
  get time() { return N.anim(this.i, 0); } set time(v) { N.anim(this.i, 0, v); }
  get playing() { return !!N.anim(this.i, 1); } set playing(v) { N.anim(this.i, 1, +v); }
  get done() { return !!N.anim(this.i, 2); } set done(v) { N.anim(this.i, 2, +v); }
  get back() { return !!N.anim(this.i, 3); } set back(v) { N.anim(this.i, 3, +v); }
  get rate() { return N.anim(this.i, 4); } set rate(v) { N.anim(this.i, 4, v); }
}
function findAnimations() {
  const add = (x, where, target) => {
    if (!x || typeof x !== 'object' || x.__anim === undefined) return;
    animated.push({ x, an: new Moving(x.__anim, x.animation), number: typeof x.value === 'number', target, where, node: null });
  };
  for (const [k, v] of Object.entries(scene.general)) add(v, 'scene.' + k, { general: true });
  for (const o of scene.objects) for (const [k, v] of Object.entries(o)) {
    if (k === 'instanceoverride' && v) for (const [ik, iv] of Object.entries(v)) add(iv, 'instanceoverride.' + ik, { owner: o });
    else if (k === 'effects' && Array.isArray(v)) v.forEach(e => (e.passes || []).forEach(p =>
      Object.entries(p.constantshadervalues || {}).forEach(([ck, cv]) => add(cv, ck, { owner: o }))));
    else if (k === 'instance' && v) Object.entries(v.constantshadervalues || {}).forEach(([ck, cv]) => add(cv, ck, { owner: o }));
    else add(v, k, { owner: o, key: NODE_VALUES[k] ? k : null });
  }
  for (const a of animated) readAnimated(a, true);
}
// The value as it is now, for scripts that read it: the numbers themselves, without a text in between.
const WHOLE = { origin: [0, 0, 0], scale: [1, 1, 1], angles: [0, 0, 0], color: [1, 1, 1] };
function readAnimated(a, all) {
  const t = a.target, v = t.general || t.key || all ? N.animNow(a.an.i) : null;
  if (!v) return;
  if (t.general || all) a.x.value = a.number ? v[0] : v.join(' ');
  if (!a.node || !t.key) return;
  if (a.x.user != null) return;               // the user's own choice stands
  const d = WHOLE[t.key], to = '_' + t.key in EMPTY ? '_' + t.key : t.key;
  if (d && !a.number) { while (v.length < 3) v.push(d[v.length]); v.length = 3; a.node[to] = v; }
  else a.node[to] = d ? [v[0], v[0], v[0]] : t.key === 'own' ? !!v[0] : t.key === 'text' ? String(v[0]) : v[0];
}
function stepAnimated() {
  for (const a of animated) {
    readAnimated(a, false);
    if (a.an.events.length && a.node) {
      const p = N.animPassed(a.an.i);
      for (let i = 0; i < p.length; i += 2) for (const e of a.an.events) { const t = e.frame / a.an.fps; if (t > p[i] && t <= p[i + 1]) animationEvent(a.node, e); }
    }
  }
}

// ---- for script.c ----
function start() {
  scene.general = scene.general || {}; scene.objects = scene.objects || [];
  findAnimations();
  nodes = scene.objects.map((o, i) => { nextId = Math.max(nextId, (+o.id || 0) + 1); return adopt(o, i); });
  for (const n of nodes) n._parent = n.o.parent != null ? nodes.find(p => p.id === n.o.parent) || null : null;
  for (const a of animated) if (a.target.owner) a.node = nodes.find(n => n.o === a.target.owner) || null;
  const deep = !val(scene.general.orthogonalprojection);
  // What scripts set of the scene itself goes to C as well.
  scene.general = new Proxy(scene.general, { set(t, k, v) { t[k] = v; if (typeof k === 'string') N.general(k, typeof v === 'string' ? numbers(v) : v); return true; } });
  scene.camera = new Proxy(scene.camera || {}, { set(t, k, v) { t[k] = v; N.camera(vec(t.eye, [0, 0, deep ? 1 : 0]), vec(t.center, [0, 0, deep ? 0 : -1]), vec(t.up, [0, 1, 0])); return true; } });
  let zoom = 1;
  Object.defineProperty(scene, 'cameraZoom', { get: () => zoom, set: v => { zoom = v; N.cameraZoom(v); } });
  shownList = live();
  if (!N.media) window.livewallMedia({ kind: 'status', enabled: false });   // with the user's yes, song() tells them
  return prepareScripts().then(startScripts).catch(e => { report.scriptErrors.push('start: ' + (e && e.message || e)); });
}
let shownList = null, isDown = false;
function clock(t, ms, d, w, h, x, y) {
  time = t; now = ms; day = d; screen.w = w; screen.h = h;
  const moved = pointer[0] !== x || pointer[1] !== y;
  pointer[0] = x; pointer[1] = y;
  return moved;
}
const fire = (type, e) => { for (const f of handlers[type] || []) f(e); };
// A part that fails is reported and the others still run.
function guarded(what, f, ...args) { try { f(...args); } catch (e) { scriptError(null, what, e); } }
function frame(dt, t, ms, d, w, h, x, y, down) {
  const moved = clock(t, ms, d, w, h, x, y);
  guarded('animations', stepAnimated);
  guarded('pointer', fire, 'pointerframe', { moved });
  if (down !== isDown) { isDown = down; guarded('pointer', fire, down ? 'pointerdown' : 'pointerup', { button: 0 }); }
  guarded('timers', scriptTimers.run);
  for (const L of ownClocks) {
    const c = L._sheet, total = L.base.loaded[0].sheet.total;
    if (c.playing && total > 0) c.time = (((c.time + dt * c.rate) % total) + total) % total;
  }
  guarded('scripts', runScripts, dt);
  for (const L of ownClocks) N.sheet(L.at, L._sheet.time);
  for (const f of films) f.passed();
  const l = live();
  if (l !== shownList) { shownList = l; N.order(l.map(n => n.at)); }
  if (keptChanged) { keptChanged = false; N.store(JSON.stringify(Object.fromEntries(kept))); }
}
// The user changed settings: now has all that aren't the scene's own.
function settings(now) {
  const changed = new Set();
  for (const k in props) {
    const v = k in now ? bare(now[k]) : own[k];
    if (props[k] && props[k].value !== v) { props[k].value = v; changed.add(k); }
  }
  if (!changed.size) return;
  const uses = x => changeable(x) && x.script == null && (typeof x.user === 'string' ? changed.has(x.user) : x.user && changed.has(x.user.name));
  for (const n of nodes) {
    for (const [key, read] of Object.entries(NODE_VALUES)) {
      const raw = n.o[NODE_KEYS[key] || key];
      if (uses(raw) && (key !== 'text' || n.text != null)) n[key] = read(raw);
    }
    for (const fx of (n.L && n.L.effects) || []) { const raw = (n.o.effects || [])[fx.index]; if (raw && uses(raw.visible)) fx.visible = bool(raw.visible, true); }
    for (const [i, l] of ((n.L && n.L.puppet && n.L.puppet.layers) || []).entries()) { const raw = n.o.animationlayers[i]; if (raw && uses(raw.rate)) setLayerRate(l, num(raw.rate, 1)); }
  }
  settingsChanged(changed);
}
const song = text => window.livewallMedia(JSON.parse(text));   // a change of the playing song
const said = () => report.scriptErrors.map(e => 'script: ' + e).concat(report.missing.map(m => 'missing: ' + m)).join('\n');

