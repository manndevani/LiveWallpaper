'use strict';
// Sound layers for the scene player. Loaded before scripts.js and player.js; uses their getFile, val,
// num, bool and missing at run time.
//
// A sound layer holds a list of files ("sound"), a volume (which may be one of the scene's settings),
// a playback mode and whether it waits for a script before it starts ("startsilent"):
//   loop    plays the list in order, over and over;
//   random  plays a random file from the list, then waits mintime..maxtime seconds, over and over;
//   single  plays the list once.
// Scripts start and stop it with play(), pause() and stop() on the layer.
//
// ?sound=0 on the page keeps every sound silent (the layers still run, so scripts see the same state).

const soundQuery = new URLSearchParams(location.search);
const soundOn = soundQuery.get('sound') !== '0' && !soundQuery.has('still');   // a still frame is silent
const soundLayers = [];
let soundUnlocked = false;                      // browsers only allow sound after the first click or key

function soundUrl(path) {
  return getFile(path).then(b => b ? URL.createObjectURL(new Blob([b])) : (missing('sound not found: ' + path), null));
}

async function loadSound(n) {
  const o = n.o, files = [].concat(o.sound || []).filter(Boolean);
  const urls = (await Promise.all(files.map(soundUrl))).filter(Boolean);
  if (!urls.length) return null;
  const mode = val(o.playbackmode) || 'loop';
  if (!/^(loop|random|single)$/.test(mode)) missing('sound mode ' + mode);
  const s = {
    node: n, urls, mode, index: 0, playing: false, timer: 0,
    min: num(o.mintime, 1), max: num(o.maxtime, 5), el: new Audio(),
  };
  s.el.preload = 'auto';
  s.el.addEventListener('ended', () => soundEnded(s));
  soundLayers.push(s);
  if (!bool(o.startsilent, false)) soundPlay(s);
  return s;
}

function soundVolume(s) {
  const n = s.node;
  return soundOn ? Math.max(0, Math.min(1, n.volume != null ? n.volume : num(n.o.volume, 1))) : 0;   // n.volume: set by a script
}

function soundStart(s) {
  if (s.mode === 'random') s.index = Math.floor(Math.random() * s.urls.length);
  const el = s.el;
  if (el.src !== s.urls[s.index]) el.src = s.urls[s.index];
  el.currentTime = 0;
  el.volume = soundVolume(s);
  el.play().catch(() => {});                    // refused before the first click: played again then
}

function soundPlay(s) {
  clearTimeout(s.timer);
  if (s.playing && s.mode !== 'single') { if (s.el.paused) s.el.play().catch(() => {}); return; }
  s.playing = true;
  if (s.mode !== 'random') s.index = 0;
  soundStart(s);
}

function soundEnded(s) {
  if (!s.playing) return;
  if (s.mode === 'random') {
    const wait = s.min + Math.random() * Math.max(0, s.max - s.min);
    s.timer = setTimeout(() => { if (s.playing) soundStart(s); }, wait * 1000);
    return;
  }
  s.index++;
  if (s.index >= s.urls.length) {
    if (s.mode === 'single') { s.playing = false; s.index = 0; return; }
    s.index = 0;
  }
  soundStart(s);
}

function soundPause(s) { clearTimeout(s.timer); s.el.pause(); s.playing = false; }
function soundStop(s) { soundPause(s); s.index = 0; try { s.el.currentTime = 0; } catch { /* not loaded yet */ } }

// Keeps each layer's volume in step with the scene's settings and its node being removed.
function updateSounds() {
  for (const s of soundLayers) {
    if (s.node.dead) { if (s.playing) soundStop(s); continue; }
    const v = soundVolume(s);
    if (Math.abs(s.el.volume - v) > 1e-3) s.el.volume = v;
  }
}

function unlockSounds() {
  if (soundUnlocked) return;
  soundUnlocked = true;
  for (const s of soundLayers) if (s.playing && s.el.paused) s.el.play().catch(() => {});
}
addEventListener('pointerdown', unlockSounds, true);
addEventListener('keydown', unlockSounds, true);
