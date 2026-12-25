// soundcheck.js <soundcheck program>: gives the browser player's sound rules (src/scene/audio.js) and the C ones
// (src/native/sound.c) the same made-up music, and compares all bands of every frame.
const fs = require('fs'), path = require('path'), vm = require('vm'), { execFileSync } = require('child_process');
const src = fs.readFileSync(path.join(__dirname, '../../src/scene/audio.js'), 'utf8');
const a = vm.runInNewContext('const window = {}, report = {};' + src + '\n;({ feed: v => window.livewallAudio(v), step: updateAudio, sets: audio.sets })', { Float32Array, Math });
let seed = 7;
const rnd = () => (seed = (seed * 1103515245 + 12345) & 0x7fffffff) / 0x7fffffff;
const frames = 3000, input = new Float32Array(frames * 129), want = [];
for (let f = 0; f < frames; f++) {
  const row = input.subarray(f * 129, f * 129 + 129), loud = f % 900 > 700 ? 0 : f % 500 < 60 ? 5e-5 : rnd() * 2;
  row[0] = f % 97 === 0 ? 1.5 : f % 3 ? 1 / 30 : 1 / 144;
  for (let i = 1; i < 129; i++) row[i] = loud * rnd() * rnd();
  a.feed(row.subarray(1)); a.step(row[0]);
  for (const n of [64, 32, 16]) want.push(...a.sets[n].left, ...a.sets[n].right);
}
const out = execFileSync(process.argv[2], { input: Buffer.from(input.buffer), maxBuffer: 1 << 28 });
const got = new Float32Array(out.buffer.slice(out.byteOffset, out.byteOffset + out.length));
let most = 0;
want.forEach((w, i) => { most = Math.max(most, Math.abs(w - got[i])); });
console.log(`${frames} frames, ${got.length} of ${want.length} values, at most ${most} apart`);
process.exit(got.length === want.length && most < 1e-6 ? 0 : 1);
