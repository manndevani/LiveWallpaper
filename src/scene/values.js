'use strict';
// A scene's values: plain, bound to a user setting, or driven by a script. Loaded before the other files. The scene
// player in C runs this file too, with scripts.js (src/native/host.js), so both players read a value the same way; what
// differs between them (time, nextId, edgeSigns) each has of its own.

// Timers on a scene's own clock (ms).
function sceneTimers(clock) {
  const timers = new Map(), due = [];
  let last = 0;
  const add = (f, ms, again) => { timers.set(++last, { f, at: clock() + (+ms || 0), every: again ? Math.max(1, +ms || 0) : 0 }); return last; };
  const clear = id => { timers.delete(id); };
  return {
    setTimeout: (f, ms) => add(f, ms, false), setInterval: (f, ms) => add(f, ms, true), clearTimeout: clear, clearInterval: clear,
    // In the order they are due. One that is set by another waits for the next frame, as in a page it waits for a later
    // turn; one that repeats runs as often as its time has passed, but not without end.
    run() {
      const now = clock();
      due.length = 0;
      for (const [id, t] of timers) if (t.at <= now) due.push([id, t]);
      if (due.length > 1) due.sort((a, b) => a[1].at - b[1].at || a[0] - b[0]);
      for (const [id, t] of due) {
        if (timers.get(id) !== t) continue;       // an earlier one stopped it
        if (!t.every) { timers.delete(id); t.f(); continue; }
        for (let n = 0; t.at <= now && timers.get(id) === t; n++) {
          t.at = n < 9 ? t.at + t.every : now + t.every;
          t.f();
        }
      }
    },
  };
}

// Some of Wallpaper Engine's JSON files have // comments and trailing commas.
function parseLoose(text) {
  try { return JSON.parse(text); } catch { /* fall through */ }
  let out = '';
  for (let i = 0; i < text.length;) {
    const c = text[i];
    if (c === '"') {
      let j = i + 1;
      while (j < text.length && text[j] !== '"') j += text[j] === '\\' ? 2 : 1;
      out += text.slice(i, j + 1); i = j + 1;
    } else if (c === '/' && text[i + 1] === '/') { while (i < text.length && text[i] !== '\n') i++; }
    else if (c === '/' && text[i + 1] === '*') { const e = text.indexOf('*/', i + 2); i = e < 0 ? text.length : e + 2; }
    // A number with a leading zero ("range":[0,01] in 3601699317's shift_hue): Wallpaper Engine reads
    // it, and the setting it names ("Speed") only works when the line is read.
    else if (c === '0' && /\d/.test(text[i + 1] || '') && !/[\w.]/.test(out[out.length - 1] || '')) i++;
    else { out += c; i++; }
  }
  return JSON.parse(out.replace(/,(\s*[\]}])/g, '$1'));
}

// ---- values: plain, bound to a user setting, or driven by a script ---------------------------

let props = {};
function val(x) {
  if (x && typeof x === 'object' && 'value' in x) {
    // A 'text' setting is only a label in the settings panel: a value bound to it keeps its own (Pixels binds
    // an empty text layer to one whose stored value is false; Wallpaper Engine shows nothing).
    if (typeof x.user === 'string' && props[x.user] && 'value' in props[x.user] && props[x.user].type !== 'text') return props[x.user].value;
    if (x.user && typeof x.user === 'object') {          // shown when a setting equals a value
      const p = props[x.user.name];
      return p ? String(p.value) === String(x.user.condition) : x.value;
    }
    return x.value;
  }
  return x;
}
// The numbers in a text like "0 0 1". The same few texts are read over and over, so they are remembered
// (all are forgotten once in a while: a script can make new ones without end). Copy it before changing it.
const readNumbers = new Map();
function numbers(text) {
  let a = readNumbers.get(text);
  if (!a) {
    if (readNumbers.size > 4000) readNumbers.clear();
    readNumbers.set(text, a = text.trim().split(/\s+/).map(Number));
  }
  return a;
}
function vec(x, def) {
  x = val(x);
  if (x == null) return def;
  if (typeof x === 'number' || typeof x === 'boolean') return [+x, +x, +x];
  const a = numbers(String(x)).slice();
  while (def && a.length < def.length) a.push(def[a.length]);
  return a;
}
// A value the user (through the scene's settings), a script or keyframes can change while the scene runs.
function changeable(x) { return !!x && typeof x === 'object' && (x.user != null || x.script != null || x.animation != null); }
function bool(x, def) { x = val(x); return x == null ? def : !!x; }
function num(x, def) { x = val(x); return x == null ? def : +x; }

// What a layer has that can change, and how each is read.
const NODE_VALUES = {
  origin: x => vec(x, [0, 0, 0]).slice(0, 3), scale: x => vec(x, [1, 1, 1]).slice(0, 3),
  angles: x => vec(x, [0, 0, 0]).slice(0, 3), alpha: x => num(x, 1), color: x => vec(x, [1, 1, 1]).slice(0, 3),
  brightness: x => num(x, 1), own: x => bool(x, true), text: x => String(val(x)),
  volume: x => num(x, 1),                     // sound layers (sounds.js reads n.volume)
  zoom: x => num(x, 1), fov: x => num(x, 50), // camera layers (activeCamera)
  intensity: x => num(x, 1),                  // lights, read every frame (models.js); 2975469561 animates two
  maxwidth: x => num(x, 0),                   // text layers (textRows); 2902406982 animates it
};
const NODE_KEYS = { own: 'visible' };          // our name -> the scene file's name, where they differ
function makeNode(o) {
  const n = {
    id: o.id != null ? o.id : nextId++, name: o.name || '', o, parent: null, L: null, dead: false, t0: time,
    origin: vec(o.origin, [0, 0, 0]).slice(0, 3), scale: vec(o.scale, [1, 1, 1]).slice(0, 3), angles: vec(o.angles, [0, 0, 0]).slice(0, 3),
    own: bool(o.visible, true), alpha: num(o.alpha, 1), color: vec(o.color, [1, 1, 1]).slice(0, 3), brightness: num(o.brightness, 1),
    intensity: num(o.intensity, 1),                     // lights; scripts may change it
    zoom: num(val(o.zoom), 1), fov: num(val(o.fov), 50),  // camera layers; the program's defaults
    text: o.text != null ? String(val(o.text)) : null, solid: bool(o.solid, true), persp: bool(o.perspective, false), stop: bool(o.disablepropagation, false), alignment: val(o.alignment) || 'center',
    edge: edgeSigns(val(o.anchor)), depth: vec(o.parallaxDepth, [1, 1]).slice(0, 2), wf: -1, w: null,
  };
  return n;
}

// The events of a keyframe animation, in order.
function animationEvents(list) {
  if (!Array.isArray(list)) return [];
  return list.filter(e => e && typeof e.name === 'string' && e.name.trim())
    .map(e => ({ name: e.name.trim(), frame: Number(e.frame) || 0 })).sort((x, y) => x.frame - y.frame);
}

// ---- the clock of a puppet's animation layer (models.js) ----

function layerSeconds(l, t) {
  return l.paused != null ? l.paused : (l.at || 0) + (t - (l.start || 0)) * l.rate;
}
function moveLayer(l, s) { if (l.paused != null) l.paused = s; else { l.at = s; l.start = time; } }
// It goes on from where it is, faster, slower or not at all: WE adds up the time gone by times the rate
// (0x1403168D0, the clock at 0x14029E100).
function setLayerRate(l, rate) {
  const s = layerSeconds(l, time);
  l.rate = rate;
  moveLayer(l, s);
}
function animFrame(anim, t) {
  const n = anim.length, f = Math.max(0, t * anim.fps);
  if (n <= 0) return 0;
  if (anim.mode === 'single') return Math.min(f, n);
  if (anim.mode === 'mirror') { const g = f % (2 * n); return g > n ? 2 * n - g : g; }
  return f % n;
}
