// What Wallpaper Engine's scenes can use that our player doesn't know: every name its program and its script manual have
// and our sources don't, with the installed scenes that use each. Run it again after Wallpaper Engine was updated:
//   node tools/wegaps.js ["C:/Program Files (x86)/Steam/steamapps"] [-all]      -all: also those no installed scene uses
// It only reads. What the names mean for us is in docs/WE_GAPS.md.
const fs = require('fs'), path = require('path');
const args = process.argv.slice(2), all = args.includes('-all');
const steam = args.find(a => a !== '-all') || 'C:/Program Files (x86)/Steam/steamapps';
const engine = steam + '/common/wallpaper_engine/', scenes = steam + '/workshop/content/431960/';

// ---- our sources ----
const src = path.join(__dirname, '..', 'src');
// A setting counts as known only where the player reads it (C and host.js), not where another file merely names it.
let ours = '', reads = '';
const walk = d => { for (const f of fs.readdirSync(d, { withFileTypes: true })) { const p = path.join(d, f.name); if (f.isDirectory()) walk(p); else if (/\.(c|h|js|json|frag|vert)$/.test(f.name)) { const t = fs.readFileSync(p, 'latin1') + '\n'; ours += t; if (/\.c$|host\.js$|values\.js$/.test(f.name)) reads += t; } } };
walk(src + '/native'); walk(src + '/scene');
const words = t => new Set(t.toLowerCase().match(/[a-z_][a-z0-9_]*/g)), known = words(ours), read = words(reads);

// ---- names the program's code points at ----
function programNames(file) {
  const b = fs.readFileSync(file), pe = b.readUInt32LE(0x3c), at = pe + 24 + b.readUInt16LE(pe + 20), parts = [];
  for (let i = 0; i < b.readUInt16LE(pe + 6); i++) { const o = at + i * 40; parts.push({ code: b.toString('latin1', o, o + 5) === '.text', va: b.readUInt32LE(o + 12), size: b.readUInt32LE(o + 16), raw: b.readUInt32LE(o + 20) }); }
  const text = parts.find(p => p.code), names = new Map();
  for (let i = text.raw; i < text.raw + text.size - 4; i++) { // any four bytes that lead to the start of a text
    const to = i - text.raw + text.va + 4 + b.readInt32LE(i), p = parts.find(p => !p.code && to >= p.va && to < p.va + p.size);
    if (!p) continue;
    const s = to - p.va + p.raw;
    if (b[s - 1] || !(b[s] > 64)) continue;
    let e = s; while (e - s < 64 && b[e] > 32 && b[e] < 127) e++;
    if (b[e] || e - s < 4) continue;
    const name = b.toString('latin1', s, e);
    if (/^[a-z_]\w*$/i.test(name) && !names.has(name)) names.set(name, i - text.raw + text.va);
  }
  return names;
}
function manualNames(file) {
  const names = new Map(); let of = '';
  for (const l of fs.readFileSync(file, 'utf8').replace(/\/\*[\s\S]*?\*\//g, '').replace(/\/\/.*$/gm, '').split('\n')) {
    let m = /^\s*(?:declare |export )*(?:interface|class|namespace)\s+(\w+)/.exec(l);
    if (m) { of = m[1]; continue; }
    m = /^\s+(?:readonly |static |get |set )*(\w+)\s*[?(:<]/.exec(l);
    if (m && m[1] !== 'constructor' && !names.has(m[1])) names.set(m[1], of);
  }
  return names;
}
const missing = (m, known) => new Map([...m].filter(([n]) => !known.has(n.toLowerCase())));
const settings = missing(programNames(engine + 'wallpaper64.exe'), read), commands = missing(manualNames(engine + 'ui/dist/monaco/autocomplete/lib.sceneScript.d.ts'), known);

// ---- who uses them ----
const users = new Map(), use = (name, id) => { if (!users.has(name)) users.set(name, new Set()); users.get(name).add(id); };
let count = 0;
for (const id of fs.existsSync(scenes) ? fs.readdirSync(scenes) : []) {
  let b; try { b = fs.readFileSync(scenes + id + '/scene.pkg'); } catch { continue; }
  count++;
  let p = 0; const int = () => b.readInt32LE((p += 4) - 4), text = () => { const n = int(); return b.toString('utf8', p, p += n); };
  text(); const files = []; for (let n = int(); n--; ) files.push([text(), int(), int()]);
  let json = ''; for (const [name, at, size] of files) if (/\.json$/.test(name)) json += b.toString('utf8', p + at, p + at + size) + '\n';
  for (const k of new Set((json.match(/\w+\\?"\s*:/g) || []).map(x => x.replace(/\W/g, '')))) if (settings.has(k)) use(k, id);
  for (const k of new Set((json.match(/\.[A-Za-z_]\w*/g) || []).map(x => x.slice(1)))) if (commands.has(k)) use('.' + k, id);
}
const show = (title, m, dot, where) => {
  const list = [...m].map(([n, x]) => [n, x, [...(users.get(dot + n) || [])]]).filter(x => all || x[2].length).sort((a, b) => b[2].length - a[2].length);
  console.log(`\n${title}: ${m.size} unknown to us, ${[...m.keys()].filter(n => users.has(dot + n)).length} of them in installed scenes`);
  for (const [n, x, u] of list) console.log(`  ${n}  (${where(x)})${u.length ? `  ${u.length}: ${u.slice(0, 5).join(' ')}` : ''}`);
};
console.log(count, 'installed scenes');
show('Settings in the program (many are its windows\' and tray\'s, not scenes\')', settings, '', x => '0x' + (0x140000000 + x).toString(16));
show('Script commands in its manual', commands, '.', x => x);
