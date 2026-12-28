// The 3D stage's shaders for Linux: HLSL -> SPIR-V (glslc) -> GLSL ES 3.00 (spirv-cross), into shaders/stage.
//
//   node tools/stage/glsl.js
//
// Run it after a change to stage.hlsl, looks.hlsl, rooms.hlsl or rooms.h; what it writes is in the repository, so that
// building livewall needs neither tool. GLSLC: where glslc is (it comes with the Android NDK and the Vulkan SDK).
// SPIRV_CROSS: the same for spirv-cross; on Windows it is taken from WSL.
//
// The names in what it writes tell the drawing layer (linux/d3d.c) what goes where: t5s2 is texture t5 seen through
// sampler s2 (s15: it is only ever read point by point), vt0s15 is one of the vertex shader's, and the block b1 is what HLSL has at register b1.
'use strict';
const fs = require('fs'), path = require('path'), os = require('os');
const { spawnSync } = require('child_process');
const root = path.join(__dirname, '../..'), src = path.join(root, 'src/shaders'), out = path.join(root, 'shaders/stage');
const windows = process.platform === 'win32';
const find = () => {
  const ndk = path.join(process.env.ANDROID_HOME || 'C:/Android/Sdk', 'ndk');
  for (const v of fs.existsSync(ndk) ? fs.readdirSync(ndk).sort().reverse() : [])
    for (const d of ['windows-x86_64', 'linux-x86_64']) for (const e of ['.exe', '']) {
      const f = path.join(ndk, v, 'shader-tools', d, 'glslc' + e);
      if (fs.existsSync(f)) return f;
    }
  return 'glslc';
};
const glslc = process.env.GLSLC || find(), cross = process.env.SPIRV_CROSS ? [process.env.SPIRV_CROSS] : windows ? ['wsl', '-e', 'spirv-cross'] : ['spirv-cross'];
const run = (cmd, args, input) => {
  const r = spawnSync(cmd, args, { input, maxBuffer: 1 << 26 });
  if (r.status !== 0) throw new Error(`${cmd} ${args.join(' ')}\n${r.error || ''}${r.stderr}`);
  return r.stdout.toString();
};

const jobs = [];
for (const e of ['vs_model', 'vs_shadow', 'vs_moving', 'vs_moving_shadow']) jobs.push({ name: e, file: 'stage', entry: e, stage: 'vert' });
for (const e of ['ps_model', 'ps_room', 'ps_above', 'ps_contact', 'ps_dark', 'ps_fall', 'ps_seen', 'ps_veil', 'ps_cover', 'ps_place', 'ps_settle', 'ps_glass', 'ps_behind', 'ps_tint', 'ps_pane'])
  jobs.push({ name: e, file: 'stage', entry: e, stage: 'frag' });
for (const l of ['dots', 'letters', 'pencil', 'pixels']) for (const e of [`ps_${l}_first`, `ps_${l}`]) jobs.push({ name: e, file: 'looks', entry: e, stage: 'frag' });
for (let n = 0; n < 12; n++) jobs.push({ name: 'room' + n, file: 'rooms', entry: 'ps_main', stage: 'frag', define: '-DNR=' + n });

jobs.push({ name: 'vs_full', file: 'fullscreen', entry: 'vs_main', stage: 'vert' }, { name: 'ps_blit', file: 'blit', entry: 'ps_main', stage: 'frag' });

// register(t5) and the like, by the name they have in HLSL.
function registers(text) {
  const r = {};
  for (const m of text.matchAll(/\b(\w+)\s*:\s*register\(([tsb]\d+)\)/g)) r[m[1]] = m[2];
  return r;
}

// -O0: spirv-opt writes everything into one long function; drivers do that themselves, and it is a sixth larger here.
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'glsl-'));
fs.mkdirSync(out, { recursive: true });
for (const f of fs.readdirSync(out)) if (f.endsWith('.glsl')) fs.unlinkSync(path.join(out, f));
let bytes = 0;
for (const j of jobs) {
  const hlsl = path.join(src, j.file + '.hlsl'), spv = path.join(tmp, 'a.spv'), reg = registers(['common.hlsli', j.file + '.hlsl'].map(f => fs.readFileSync(path.join(src, f), 'utf8')).join('\n'));
  run(glslc, ['-x', 'hlsl', `-fshader-stage=${j.stage}`, `-fentry-point=${j.entry}`, '--target-env=opengl', '-O0', '-g', '-fauto-map-locations', '-fauto-bind-uniforms',
    '-DLW_GLES', ...(j.define ? [j.define] : []), hlsl, '-o', spv]);
  let s = run(cross[0], [...cross.slice(1), '-', '--version', '300', '--es', '--stage', j.stage, ...(j.stage === 'vert' ? ['--flip-vert-y', '--fixup-clipspace'] : [])], fs.readFileSync(spv));
  // A texture and the sampler it is seen through are one thing in GLSL.
  s = s.replace(/SPIRV_Cross_Combined(\w+)/g, (all, both) => {
    const t = Object.keys(reg).filter(n => reg[n][0] === 't' && both.startsWith(n)).sort((a, b) => b.length - a.length)
      .find(n => both.slice(n.length) === 'SPIRV_Cross_DummySampler' || (reg[both.slice(n.length)] || '')[0] === 's');
    if (!t) throw new Error(`${j.name}: what is ${all}?`);
    return (j.stage === 'vert' ? 'v' : '') + reg[t] + (reg[both.slice(t.length)] || 's15');
  });
  s = s.replace(/(uniform )(?:type_)?(\w+)(\s*\{)/g, (all, a, n, c) => { if (!reg[n]) throw new Error(`${j.name}: what is the block ${n}?`); return a + reg[n] + c; });
  // What goes from one half to the other goes by its name, which the two halves' own words for it hide.
  s = j.stage === 'vert' ? s.replace(/\b_entryPointOutput_(\w+)/g, 'v_$1') : s.replace(/\bi_(\w+)/g, 'v_$1');
  s = s.replace(/^ +/gm, '');
  fs.writeFileSync(path.join(out, j.name + '.glsl'), s);
  bytes += s.length;
}
fs.rmSync(tmp, { recursive: true });
console.log(`${jobs.length} shaders, ${bytes} bytes, in ${path.relative(root, out)}`);
