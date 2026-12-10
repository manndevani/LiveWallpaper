'use strict';
// Keyframed values: a scene value written as { "value": ..., "animation": { "c0": [keys], ...,
// "options": { "fps", "length", "mode", "wraploop" }, "relative" } }. Read from Wallpaper Engine's
// program (FINDINGS.md, "Keyframe animations"): each channel is worked out on whole frames along a
// cubic Bezier curve, and a moment between two frames is a straight blend of the two.

// One key: frame (whole number), value, and the handles. A handle is used only when "enabled" is true;
// x is in half the frames to the next (or previous) key, y is added to the value.
function readKey(k) {
  const handle = h => (h && h.enabled === true ? [+h.x || 0, +h.y || 0] : [0, 0]);
  const [bx, by] = handle(k.back), [fx, fy] = handle(k.front);
  return { frame: Math.trunc(+k.frame || 0), value: +k.value || 0, step: k.step === true,
    backOn: !!(k.back && k.back.enabled === true), frontOn: !!(k.front && k.front.enabled === true), bx, by, fx, fy };
}

// The value at whole frame f.
function keyValue(keys, f) {
  if (!keys.length) return 0;
  if (f <= keys[0].frame) return keys[0].value;
  let i = 1;
  while (i < keys.length && keys[i].frame <= f) i++;
  if (i === keys.length) return keys[i - 1].value;
  const a = keys[i - 1], b = keys[i];
  if (a.frame === f || b.step) return a.value;
  const span = b.frame - a.frame, x1 = a.frame + a.fx * span * 0.5, x2 = b.frame + b.bx * span * 0.5;
  // The curve's t for this frame: halving steps from t = 0, as the program does.
  let t = 0, s = 0.999;
  for (let n = 0; n < 1000; n++) {
    const u = 1 - t, x = u * u * u * a.frame + 3 * u * u * t * x1 + 3 * u * t * t * x2 + t * t * t * b.frame;
    if (Math.abs(x - f) < 0.01) break;
    s *= 0.5;
    t += x > f ? -s : s;
  }
  t = Math.max(0, Math.min(1, t));
  const u = 1 - t;
  return u * u * u * a.value + 3 * u * u * t * (a.value + a.fy) + 3 * u * t * t * (b.value + b.by) + t * t * t * b.value;
}

// Parse an "animation" block. base: the still value's numbers (used by "relative").
// Returns null when the program would ignore it (no frames per second or no length).
function parseAnimation(a, base) {
  const o = a.options || {};
  const fps = +o.fps || 0, length = Math.trunc(+o.length || 0);
  if (!(fps > 0) || !(length / fps > 0)) return null;
  const mode = o.mode === 'mirror' ? 'mirror' : o.mode === 'single' ? 'single' : 'loop';
  const channels = [];
  for (let c = 0; c < 4 && Array.isArray(a['c' + c]); c++) {
    let keys = [], last = -1;
    for (const k of a['c' + c]) { const key = readKey(k); if (key.frame > last) { keys.push(key); last = key.frame; } }
    if (a.relative === true) for (const k of keys) k.value += base[c] || 0;
    // "wraploop": keys past the end go, and a key at the end takes the first key's value and mirrored
    // handle, so the loop has no seam.
    if (o.wraploop === true && keys.length > 1) {
      keys = keys.filter(k => k.frame <= length);
      let end = keys[keys.length - 1];
      if (end.frame !== length) keys.push(end = { frame: length, value: 0, step: false, backOn: false, frontOn: false, bx: 0, by: 0, fx: 0, fy: 0 });
      const first = keys[0];
      end.value = first.value;
      if (first.frontOn) { end.backOn = true; end.bx = -first.fx; end.by = -first.fy; } else end.backOn = false;
    }
    const table = new Float32Array(length + 1);
    for (let f = 0; f <= length; f++) table[f] = keyValue(keys, f);
    channels.push(table);
  }
  if (!channels.length) return null;
  return { fps, length, duration: length / fps, mode, name: typeof o.name === 'string' ? o.name : '', random: o.random === true,
    channels, events: animationEvents(o.events || a.events), fired: [], startPaused: o.startpaused === true,
    time: 0, rate: 1, playing: o.startpaused !== true, back: false, done: false };
}

// One step of dt seconds (times the animation's rate), as the program moves its time: "single"
// stops at the end, a loop wraps round, "mirror" turns at each end.
// The step also lists the events (options.events: [{ frame, name }], set in the editor's timeline)
// whose frame the time passed, in an.fired, for the layer's scripts (scripts.js animationEvent).
function stepAnimation(an, dt) {
  an.fired.length = 0;
  if (!an.playing || an.done) return;
  const d = an.duration, t0 = an.time;
  dt *= an.rate;
  if (an.mode === 'single') { an.time += dt; if (an.time >= d) { an.time = d; an.done = true; } passEvents(an, t0, an.time); return; }
  if (an.mode === 'mirror') {
    if (an.back) {
      an.time -= dt;
      if (an.time <= 0) { passEvents(an, 0, t0); an.time = -(an.time % d); an.back = false; passEvents(an, 0, an.time); }
      else passEvents(an, an.time, t0);
    } else {
      an.time += dt;
      if (an.time >= d) { passEvents(an, t0, d); an.time = d - an.time % d; an.back = true; passEvents(an, an.time, d); }
      else passEvents(an, t0, an.time);
    }
    return;
  }
  an.time += dt;
  if (an.time < 0) an.time = (an.time + d) % d;
  if (an.time >= d) { an.time %= d; passEvents(an, t0, d); passEvents(an, -1, an.time); }
  else if (an.time >= t0) passEvents(an, t0, an.time);
}
// Events whose time lies in (from, to].
function passEvents(an, from, to) {
  for (const e of an.events) { const t = e.frame / an.fps; if (t > from && t <= to) an.fired.push(e); }
}
function animationEvents(list) {
  if (!Array.isArray(list)) return [];
  return list.filter(e => e && typeof e.name === 'string' && e.name.trim())
    .map(e => ({ name: e.name.trim(), frame: Number(e.frame) || 0 })).sort((x, y) => x.frame - y.frame);
}
function resetAnimation(an) { an.fired.length = 0; an.time = 0; an.back = false; an.done = false; an.playing = !an.startPaused; }

// Channel values now, into out (an array as long as the channels).
function sampleAnimation(an, out) {
  const time = an.time, spf = 1 / an.fps;
  let i = Math.trunc(time / spf);
  i = Math.max(0, Math.min(i, an.length - 1));
  const j = Math.min(i + 1, an.length), k = (time % spf) / spf;
  for (let c = 0; c < an.channels.length; c++) out[c] = an.channels[c][j] * k + an.channels[c][i] * (1 - k);
  return out;
}
