// shaderinfo.js <list.txt> <info.txt>: compares what the C code says each shader declares ("natshader info=...") with
// what the browser player reads from it (player.js).
const fs = require('fs'), path = require('path'), vm = require('vm');
const dir = path.join(__dirname, '../../src/scene/'), read = f => fs.readFileSync(dir + f, 'utf8').replace(/\r\n/g, '\n'), player = read('player.js'), values = read('values.js');
const cut = (a, b, src = player) => { const i = src.indexOf(a), j = src.indexOf(b, i); if (i < 0 || j < 0) throw new Error('player.js changed: ' + a); return src.slice(i, j); };
const BASE = vm.runInNewContext(fs.readFileSync(dir + 'base.js', 'utf8') + '\n;BASE_FILES', { TextEncoder, TextDecoder });
let pkg;
const getText = async p => { const b = pkg.get(p); return b ? new TextDecoder().decode(b).replace(/^\uFEFF/, '').replace(/\r\n?/g, '\n') : BASE[p] ?? null; };
const { readPkg, parseLoose, withIncludes, shaderInfo, balanceIfs } = new Function('getText', 'missing',
  cut('class Reader {', '// ---- files: the package first') + cut('function parseLoose(', '// ---- values:', values) + cut('async function withIncludes(', 'const shaderSources') + cut('function balanceIfs(', '// GLSL ES errors on') +
  'return { readPkg, parseLoose, withIncludes, shaderInfo, balanceIfs };')(getText, () => {});
const hash = s => { let h = 2166136261; for (const c of new TextEncoder().encode(s)) h = Math.imul(h ^ c, 16777619); return h >>> 0; };
(async () => {
  const files = new Map(fs.readFileSync(process.argv[2], 'utf8').split(/\r?\n/).filter(Boolean).map(f => [path.basename(path.dirname(f)), f]));
  let open = '', lines = 0, bad = 0;
  const seen = new Set();
  for (const l of fs.readFileSync(process.argv[3], 'utf8').split('\n').filter(Boolean)) {
    const [id, name, ...list] = l.split(' '), key = id + ' ' + name;
    if (seen.has(key)) continue;
    seen.add(key);
    if (id !== open) { const b = fs.readFileSync(files.get(id)); pkg = readPkg(b.buffer.slice(b.byteOffset, b.byteOffset + b.length)); open = id; }
    const read = async e => balanceIfs(await withIncludes(await getText('shaders/' + name + e)));
    const v = await read('.vert'), f = await read('.frag'), a = shaderInfo(v), z = shaderInfo(f);
    const want = JSON.stringify([Object.entries({ ...a.combos, ...z.combos }).map(([k, x]) => k + '=' + (x | 0)).sort(), Object.entries({ ...a.uniforms, ...z.uniforms }).map(([k, x]) => k + ':' + JSON.stringify(x)).sort()]);
    // the C side gives the text of each {JSON}; the same text is looked up here
    const texts = new Map([...(v + '\n' + f).matchAll(/\/\/[ \t]*(\{.*\})/g)].map(m => [hash(m[1]), m[1]])), o = {}, u = {};
    for (const x of list) {
      const m = /^(.*)([=:])(-?\d+)$/.exec(x);
      if (m[2] === '=') o[m[1].toUpperCase()] = +m[3];
      else { let j = {}; if (+m[3]) try { j = texts.has(+m[3]) ? parseLoose(texts.get(+m[3])) : 'unknown text'; } catch { /* as the player: none */ } u[m[1]] = j; }
    }
    const got = JSON.stringify([Object.entries(o).map(([k, x]) => k + '=' + x).sort(), Object.entries(u).map(([k, x]) => k + ':' + JSON.stringify(x)).sort()]);
    lines++;
    if (got !== want && ++bad <= 5) { let i = 0; while (got[i] === want[i]) i++; console.log(key + '\n  C:       ' + got.slice(Math.max(0, i - 40), i + 100) + '\n  browser: ' + want.slice(Math.max(0, i - 40), i + 100)); }
  }
  console.log(lines + ' shaders\' options and settings compared, ' + bad + ' different');
  process.exit(bad ? 1 : 0);
})();
