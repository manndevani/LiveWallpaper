// partcheck.js <scene folder> <numbers.bin>: plays a scene's particles with the browser player's rules (src/scene/particles.js,
// without a graphics card) and compares every particle with what the C player had (scenebreak ... parts). Says how far the
// two are apart at most, as a part of the value or of 1.
const fs = require('fs'), path = require('path'), vm = require('vm'), root = path.join(__dirname, '../../src/scene/');
const [, , folder, dump] = process.argv, read = f => fs.readFileSync(f, 'utf8').replace(/^\uFEFF/, '');
const project = JSON.parse(read(path.join(folder, 'project.json'))), main = project.file || 'scene.json';
const b = fs.readFileSync(path.join(folder, main.replace(/\.[^./]*$/, '') + '.pkg'));
let o = 0;
const u32 = () => { const v = b.readUInt32LE(o); o += 4; return v; }, text = () => { const n = u32(), s = b.toString('utf8', o, o + n); o += n; return s; };
text();
const files = new Map();
for (let n = u32(); n--;) { const name = text(); files.set(name, [u32(), u32()]); }
const base = o;
const player = read(root + 'player.js'), grab = (src, name) => { const at = src.indexOf('\nfunction ' + name + '('); if (at < 0) throw new Error('player.js changed: ' + name); return src.slice(at, src.indexOf('\n}', at) + 2 < src.indexOf('\n', at + 1) ? undefined : /\}\s*(\/\/.*)?$/.test(src.slice(at + 1, src.indexOf('\n', at + 1))) ? src.indexOf('\n', at + 1) : src.indexOf('\n}', at) + 2); };
const own = read(root + 'base.js');
const quiet = { sets: { 16: { left: new Float32Array(16), right: new Float32Array(16) } } };
const box = { console, URLSearchParams, location: { search: '' }, chosen: project.general && project.general.properties || {}, audio: quiet, report: { missing: {} }, TextEncoder, TextDecoder,
  fileText: n => { const f = files.get(n); return f ? b.toString('utf8', base + f[0], base + f[0] + f[1]) : null; }, nodes: [], screen: { w: 1280, h: 720 }, out: [] };
vm.createContext(box);
const names = ['mat4mul', 'mul3', 'invert4', 'missing', 'writesDepth'];
vm.runInContext(own + '\nlet time = 0, ultra = false, scene = null; const gl = {};\n' + read(root + 'values.js').replace("'use strict';", '') + '\nprops = chosen;\n' + names.map(n => grab(player, n)).join('\n') + grab(read(root + 'models.js'), 'trs3') +
  '\nfunction hdrOn() { return false; } function noteOnce() {} function userShaderValues() { return {}; }\n' +
  'async function getJson(p) { const t = fileText(p) || (typeof BASE_FILES[p] === "string" ? BASE_FILES[p] : null); try { return JSON.parse(t.replace(/^\\uFEFF/, "")); } catch { return null; } }\n' +
  'async function material(name) { return name ? { loaded: [], combos: {} } : null; }\n' + read(root + 'particles.js') +
  '\nfunction setScene(s) { scene = s; }', box, { filename: 'particles' });
(async () => {
  const scene = JSON.parse(box.fileText(main).replace(/^\uFEFF/, ''));
  box.sc = scene;
  vm.runInContext('setScene(sc)', box);
  const d = fs.readFileSync(dump);
  let at = 0, t = 0, sys = null, id = 0, worst = 0, where = '', all = 0, counts = '', bad = 0, spent = 0, frames = 0;
  const systems = new Map(), byte = () => d[at++], f64 = () => { const v = d.readDoubleLE(at); at += 8; return v; }, f32 = () => { const v = d.readFloatLE(at); at += 4; return v; };
  const kNames = ['x', 'y', 'z', 'vx', 'vy', 'vz', 'rx', 'ry', 'rz', 'ax', 'ay', 'az', 'r', 'g', 'b', 'size', 'alpha', 'age', 'life', 'frame', 'trail'];
  for (let c; (c = String.fromCharCode(byte())) !== 'E';) {
    if (c === 'F') { t = f64(); frames++; continue; }
    if (c === 'L') {
      id = f64();
      const mx = f64(), my = f64(), m = new Float32Array(16);
      for (let i = 0; i < 16; i++) m[i] = f32();
      const start = process.hrtime.bigint();
      if (!systems.has(id)) { box.o = scene.objects.find(x => x.id === id); systems.set(id, await vm.runInContext('loadParticles(o)', box)); }
      sys = systems.get(id);
      if (!sys) { console.log('  the browser player has no particles in ' + id); process.exit(1); }
      box.m = m;
      /* the mouse on the layer, as invert2d does it but not rounded, so that only the rules are compared */
      const det = m[0] * m[5] - m[1] * m[4] || 1;
      sys.m = m;
      const speed = Math.max(0.01, sys.io.rate);
      sys.simTime = sys.lastLayerTime == null || t < sys.lastLayerTime ? t * speed : sys.simTime + (t - sys.lastLayerTime) * speed;
      sys.lastLayerTime = sys.layerTime = t;
      sys.advance(sys.simTime, [(m[5] * mx - m[4] * my - (m[5] * m[12] - m[4] * m[13])) / det, (m[0] * my - m[1] * mx - (m[0] * m[13] - m[1] * m[12])) / det, 0]);
      spent += Number(process.hrtime.bigint() - start) / 1e6;
      continue;
    }
    const k = d.readUInt32LE(at), n = d.readUInt32LE(at + 4), list = [...sys.batches.values()][k];
    at += 8;
    const mine = list ? list.particles : [];
    if (mine.length !== n) { bad++; if (bad < 6) console.log(`  ${id} system ${k} at ${t.toFixed(2)} s: ${n} particles, the browser player ${mine.length}`); }
    all += n;
    for (let i = 0; i < n; i++) {
      const p = mine[i];
      for (let j = 0; j < 21; j++) {
        const v = f64();
        if (!p) continue;
        const w = j < 3 ? p.pos[j] : j < 6 ? p.vel[j - 3] : j < 9 ? p.rot[j - 6] : j < 12 ? p.av[j - 9] : j < 15 ? p.col[j - 12] : [p.size, p.a, p.age, p.life, p.frame, p.hist ? p.hist.length : 0][j - 15];
        const e = Math.abs(v - w) / Math.max(1, Math.abs(w));
        if (!(e <= worst)) { worst = e; where = `${id} system ${k} (${list.def.path}) particle ${i} ${kNames[j]} at ${t.toFixed(2)} s: ${v}, the browser player ${w}`; }
      }
    }
  }
  console.log(`${path.basename(folder)}: ${systems.size} layers, ${all} particles compared, ${bad ? bad + ' counts differ, ' : ''}at most ${worst.toExponential(1)} apart; browser rules ${(spent / frames).toFixed(2)} ms a frame`);
  if (worst > 1e-6) console.log('  ' + where);
  process.exit(bad || worst > 1e-3 ? 1 : 0);
})();
