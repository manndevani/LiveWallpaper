// figcheck.js <scene folder> <numbers.bin> [settings.json]: works out a scene's jointed figures with the browser player's
// rules (src/scene/models.js and player.js, without a graphics card) and compares every bone and every blend shape's weight
// with what the C player gave its shaders (scenebreak ... bones). settings.json: the settings both change half way.
const fs = require('fs'), path = require('path'), vm = require('vm'), root = path.join(__dirname, '../../src/scene/');
const [, , folder, dump, settings] = process.argv, read = f => fs.readFileSync(f, 'utf8').replace(/^\uFEFF/, '').replace(/\r\n/g, '\n');
const project = JSON.parse(read(path.join(folder, 'project.json'))), main = project.file || 'scene.json', player = read(root + 'player.js');
const between = (a, b) => { const i = player.indexOf(a), j = player.indexOf(b, i); if (i < 0 || j < 0) throw new Error('player.js changed: ' + a); return player.slice(i, j); };
const line = a => between(a, '\n') + '\n', whole = name => between('\nfunction ' + name + '(', '\n}\n') + '\n}\n';
const gl = new Proxy({}, { get: (o, k) => (typeof k === 'string' && /^[A-Z_0-9]+$/.test(k) ? 1 : () => ({})) });
const file = fs.readFileSync(path.join(folder, main.replace(/\.[^./]*$/, '') + '.pkg'));
const box = { console, gl, TextDecoder, props: project.general && project.general.properties || {}, bytes: file.buffer.slice(file.byteOffset, file.byteOffset + file.length) };
vm.createContext(box);
vm.runInContext(`let time = 0, nodes = []; const linkedMaterials = [], NODE_VALUES = {}, NODE_KEYS = {}, report = { skipped: [] }, IDENTITY = new Float32Array([1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1]), missing = w => console.log('  the browser player: ' + w);
${between('class Reader {', '// ---- files: the package first')}
const pkg = readPkg(bytes), getFile = async p => pkg.get(p), ATTRIBS = [];
${line('function changeable(')}${between('\nfunction val(', '\n// ---- WebGL 2')}${['mat4mul', 'invert4'].map(whole).join('')}${read(root + 'models.js').replace("'use strict';", '')}
${whole('applySettings')}
async function figure(o, model) {
  const puppet = await loadPuppet(model.puppet, o.name);
  if (!puppet) return null;
  ${between('    puppet.layers = (o.animationlayers', '\n  }\n')}
  nodes.push({ o, L: { puppet } });
  return puppet;
}
const at = t => { time = t; };`, box, { filename: 'figures' });
(async () => {
  const text = n => { const d = vm.runInContext('pkg', box).get(n); return d && JSON.parse(Buffer.from(d).toString('utf8').replace(/^\uFEFF/, '')); };
  const scene = text(main), d = fs.readFileSync(dump), all = new Map();
  let p = 0, t = 0, worst = 0, where = '', poses = 0, numbers = 0, spent = 0n;
  const compare = (mine, what) => {
    const n = d.readUInt32LE(p);
    p += 4;
    if (n && !mine) throw new Error(what + ': the browser player has none');
    for (let i = 0; i < n; i++, p += 4) {
      const v = d.readFloatLE(p), w = mine[i] || 0, e = Math.abs(v - w) / Math.max(1, Math.abs(w));
      numbers++;
      if (!(e <= worst)) { worst = e; where = `${what} number ${i} at ${t.toFixed(2)} s: ${v}, the browser player ${w}`; }
    }
  };
  for (let c; (c = String.fromCharCode(d[p++])) !== 'E';) {
    if (c === 'S') { box.set = JSON.parse(read(settings)); vm.runInContext('applySettings(set)', box); continue; }
    if (c === 'F') { t = box.t = d.readDoubleLE(p); p += 8; vm.runInContext('at(t)', box); continue; }
    const id = d.readDoubleLE(p);
    p += 8;
    if (!all.has(id)) {
      box.o = scene.objects.find(o => o.id === id);
      box.model = text(box.o.image);
      vm.runInContext('at(0)', box);
      all.set(id, await vm.runInContext('figure(o, model)', box));
      vm.runInContext('at(t)', box);
    }
    const P = box.P = all.get(id);
    if (!P) throw new Error(id + ': the browser player has no figure');
    const start = process.hrtime.bigint(), bones = vm.runInContext('puppetBones(P, P.layers, time)', box);
    spent += process.hrtime.bigint() - start;
    poses++;
    compare(P.bones.length ? bones : null, id + ' bones');
    const w = new Float32Array(16);
    if (P.morph) { box.w = w; vm.runInContext('puppetMorphWeights(P, P.layers, time, w, 0)', box); }
    /* the older of the shader's two ways has the scale first */
    const n = d.readUInt32LE(p);
    if (n && P.morph && Math.abs(d.readFloatLE(p + 4) - P.morph.scale) < 1e-6 * Math.abs(P.morph.scale)) { w.copyWithin(1, 0, 15); w[0] = P.morph.scale; }
    compare(P.morph ? w : null, id + ' blend shapes');
  }
  console.log(`${path.basename(folder)}: ${all.size} figures, ${poses} poses, ${numbers} numbers compared, at most ${worst.toExponential(1)} apart; browser rules ${(Number(spent) / 1e6).toFixed(1)} ms`);
  if (worst > 1e-5) console.log('  ' + where);
  process.exit(worst > 1e-3 ? 1 : 0);
})().catch(e => { console.log('  ' + path.basename(folder) + ': ' + (e.stack || e).split('\n').slice(0, 2).join(' ')); process.exit(2); });
