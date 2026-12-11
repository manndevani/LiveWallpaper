'use strict';
// Audio-reactive input, processed as Wallpaper Engine does it each frame (FINDINGS.md "Wallpaper
// Engine audio input"). The input is 128 values, 64 for the left channel then 64 for the right, as
// its capture makes them; livewall hands them to window.livewallAudio. With nothing fed, the input
// stays silent and every output is 0, as in Wallpaper Engine when nothing plays.

const AUDIO_BANDS = 64, AUDIO_GROUP = 8, AUDIO_GROUPS = 2 * AUDIO_BANDS / AUDIO_GROUP;
const AUDIO = {                        // the program's constants
  silence: 1e-4,                       // below this overall peak, everything shows 0
  floor: 0.333,                        // a group's peak is at least this share of the overall peak
  gainUp: 1, gainDown: -0.5,           // gain moves toward the peak at up to 1 per second, half as fast down
  minGain: 0.001,
  follow: 20,                          // smoothing rate per second
  rise: 40, fall: 40,                  // largest change per second, up and down
};

function audioSet(n) { return { left: new Float32Array(n), right: new Float32Array(n), average: new Float32Array(n), resolution: n }; }
const audio = {
  input: new Float32Array(2 * AUDIO_BANDS),
  state: new Float32Array(2 * AUDIO_BANDS),    // smoothed toward the normalised input
  shown: new Float32Array(2 * AUDIO_BANDS),    // last output, rate limited
  gain: new Float32Array(AUDIO_GROUPS),
  peaks: new Float32Array(AUDIO_GROUPS),
  sets: { 16: audioSet(16), 32: audioSet(32), 64: audioSet(64) },
};

// livewall calls this with the newest 128 values; they are used from the next frame on.
window.livewallAudio = values => { for (let i = 0; i < audio.input.length; i++) audio.input[i] = +values[i] || 0; };

// Each value of the smaller set is the larger of two neighbours in the bigger one.
function halve(from, to) {
  for (const k of ['left', 'right', 'average'])
    for (let i = 0; i < to.resolution; i++) to[k][i] = Math.max(from[k][2 * i], from[k][2 * i + 1]);
}

function updateAudio(dt) {
  const A = AUDIO, x = audio.input, g = audio.gain, peaks = audio.peaks;
  let top = 0;
  for (let j = 0; j < AUDIO_GROUPS; j++) {
    let p = 0;
    for (let i = 0; i < AUDIO_GROUP; i++) p = Math.max(p, x[j * AUDIO_GROUP + i]);
    peaks[j] = p; top = Math.max(top, p);
  }
  const loud = top >= A.silence;
  for (let j = 0; j < AUDIO_GROUPS; j++) peaks[j] = Math.max(peaks[j], top * A.floor);
  if (loud && g[0] <= A.silence) g.fill(1);
  const step = Math.min(dt, 1);
  for (let j = 0; j < AUDIO_GROUPS; j++) {
    const d = peaks[j] - g[j];
    g[j] = Math.abs(d) > A.silence ? g[j] + Math.min(step, Math.abs(d)) * (d > 0 ? A.gainUp : A.gainDown) : peaks[j];
  }
  const s64 = audio.sets[64], shown = audio.shown;
  if (loud) {
    const a = Math.min(dt * A.follow, 1), up = Math.min(dt * A.rise, 1), down = Math.max(-dt * A.fall, -1);
    for (let i = 0; i < x.length; i++) {
      const s = audio.state[i] += (x[i] / Math.max(g[(i / AUDIO_GROUP) | 0], A.minGain) - audio.state[i]) * a;
      const d = s - shown[i];
      shown[i] += d > 0 ? Math.min(d, up) : Math.max(d, down);
    }
    s64.left.set(shown.subarray(0, AUDIO_BANDS));
    s64.right.set(shown.subarray(AUDIO_BANDS));
  } else {                             // silent: shows 0 and keeps its last state
    s64.left.fill(0); s64.right.fill(0);
  }
  for (let i = 0; i < AUDIO_BANDS; i++) s64.average[i] = (s64.left[i] + s64.right[i]) * 0.5;
  halve(s64, audio.sets[32]);
  halve(audio.sets[32], audio.sets[16]);
}

// The shader inputs: g_AudioSpectrum<16|32|64><Left|Right>.
function audioUniform(name) {
  const m = /^g_AudioSpectrum(16|32|64)(Left|Right)$/.exec(name);
  if (m) report.audio = true;            // livewall listens only while a scene uses sound
  return m ? audio.sets[m[1]][m[2] === 'Left' ? 'left' : 'right'] : undefined;
}
