// shaderjobs.js <list.txt> <out folder> [scene ids]: runs the browser player in node with a pretend graphics card and writes, for
// each scene.pkg listed, which shaders it asks for and with which options (<id>.txt: "name|OPTION=1,..."), and the text
// it would give the browser (<id>.json). Draws nothing.
const fs = require('fs'), path = require('path'), vm = require('vm');
const src = path.join(__dirname, '../../src/scene/');
const FILES = ['base', 'particles', 'models', 'sounds', 'audio', 'scripts', 'animation', 'player'].map(n => new vm.Script(fs.readFileSync(src + n + '.js', 'utf8'), { filename: n + '.js' }));

function pretendGl() {
  const shaders = new Map(), names = new Map();
  let id = 1;
  const real = {
    createShader: t => { const s = { id: id++, t }; shaders.set(s, ''); return s; }, shaderSource: (s, x) => shaders.set(s, x),
    getShaderSource: s => shaders.get(s), getShaderParameter: () => true, getShaderInfoLog: () => '', getProgramInfoLog: () => '',
    getProgramParameter: (p, w) => w === real.ACTIVE_UNIFORMS || w === real.ACTIVE_ATTRIBUTES ? 0 : true, isContextLost: () => false,
    getExtension: () => gl, getSupportedExtensions: () => [], getParameter: () => 16384, checkFramebufferStatus: () => real.FRAMEBUFFER_COMPLETE,
    getError: () => 0, getAttribLocation: () => 0, getUniformLocation: () => ({}), readPixels: () => {}, getContextAttributes: () => ({}),
    getInternalformatParameter: () => [4], getSyncParameter: () => 0x9119, clientWaitSync: () => 0x911A, getQueryParameter: () => true,
  };
  const gl = new Proxy(real, { get(o, k) {
    if (k in o) return o[k];
    if (typeof k === 'symbol' || k === 'then') return undefined;
    if (/^[A-Z][A-Z0-9_]*$/.test(k)) { if (!names.has(k)) names.set(k, 40000 + names.size); return o[k] = names.get(k); }
    return o[k] = /^create|^fenceSync/.test(k) ? () => ({ id: id++ }) : () => undefined;
  } });
  return gl;
}
// Anything the player asks of the browser that isn't pictures or shaders: takes every call, gives itself back.
const anything = () => { const p = new Proxy(function () {}, { get: (o, k) => k === Symbol.toPrimitive ? () => 0 : k === 'then' ? undefined : k === 'length' ? 0 : k === Symbol.iterator ? undefined : p, set: () => true, apply: () => p, construct: () => p }); return p; };

async function scene(file, out) {
  const dir = path.dirname(file), id = path.basename(dir), gl = pretendGl(), jobs = new Map(), errors = [];
  const canvas = () => { const c = { width: 1920, height: 1080, clientWidth: 1920, clientHeight: 1080, style: {}, addEventListener() {}, getBoundingClientRect: () => ({ left: 0, top: 0, width: 1920, height: 1080 }), getContext: k => /webgl/.test(k) ? gl : draw }; return c; };
  const draw = new Proxy({ canvas: null, measureText: () => ({ width: 10, actualBoundingBoxAscent: 8, actualBoundingBoxDescent: 2, actualBoundingBoxLeft: 0, actualBoundingBoxRight: 10, fontBoundingBoxAscent: 8, fontBoundingBoxDescent: 2 }), getImageData: (x, y, w, h) => ({ width: w, height: h, data: new Uint8ClampedArray(4 * w * h) }) }, { get: (o, k) => k in o ? o[k] : () => anything(), set: () => true });
  const w = {
    console: { log() {}, warn() {}, error() {}, info() {}, debug() {} }, performance, URL, URLSearchParams, TextDecoder, TextEncoder, Blob, setTimeout, clearTimeout, setInterval: () => 0, clearInterval() {}, structuredClone, queueMicrotask, atob, btoa, WebAssembly,
    location: { search: '?scene=http://s/&file=scene.json', href: 'http://p/', origin: 'http://p' }, devicePixelRatio: 1, innerWidth: 1920, innerHeight: 1080, screen: { width: 1920, height: 1080 },
    navigator: { language: 'en', userAgent: '', languages: ['en'] }, addEventListener() {}, removeEventListener() {}, dispatchEvent() {}, matchMedia: () => ({ matches: false, addEventListener() {} }),
    requestAnimationFrame: () => 0, cancelAnimationFrame() {}, getComputedStyle: () => ({}),
    document: { getElementById: canvas, createElement: k => k === 'canvas' ? canvas() : anything(), addEventListener() {}, fonts: { add() {}, load: async () => [], ready: Promise.resolve(), check: () => true, [Symbol.iterator]: function* () {} }, body: anything(), head: anything(), documentElement: anything(), visibilityState: 'visible', hidden: false },
    localStorage: { getItem: () => null, setItem() {} }, FontFace: class { async load() { return this; } }, Audio: anything(), AudioContext: anything(), OffscreenCanvas: class { constructor(a, b) { Object.assign(this, canvas(), { width: a, height: b }); } }, Image: anything(), ImageData: class { constructor(d, a, b) { this.data = d; this.width = a; this.height = b; } }, Worker: anything(), BroadcastChannel: anything(), ResizeObserver: class { observe() {} },
    createImageBitmap: async b => { const d = Buffer.from(await b.arrayBuffer()); return d.readUInt32BE(0) === 0x89504E47 ? { width: d.readUInt32BE(16), height: d.readUInt32BE(20), close() {} } : { width: 1024, height: 1024, close() {} }; },
    fetch: async u => {
      const p = decodeURIComponent(String(u).replace(/^http:\/\/s\//, '').replace(/[?#].*/, ''));
      const f = path.resolve(dir, p);
      const ok = String(u).startsWith('http://s/') && f.startsWith(path.resolve(dir)) && fs.existsSync(f) && fs.statSync(f).isFile(), b = ok ? fs.readFileSync(f) : Buffer.alloc(0);
      return { ok, status: ok ? 200 : 404, arrayBuffer: async () => b.buffer.slice(b.byteOffset, b.byteOffset + b.length), text: async () => b.toString(), json: async () => JSON.parse(b.toString()), blob: async () => new Blob([b]) };
    },
  };
  w.window = w.self = w.globalThis = w.top = w.parent = w;
  const c = vm.createContext(w);
  const texts = [];
  const shaderSource = gl.shaderSource; gl.shaderSource = (s, x) => { texts.push(x); shaderSource(s, x); };
  try {
    for (const f of FILES) f.runInContext(c);
    w.recordJob = (sh, combos, make) => {
      const lit = /\bPerformLighting_V1\s*\(/.test(sh.vs + sh.fs), n = texts.length, r = make(sh, combos);
      const key = sh.name + '|' + Object.entries(combos).map(([k, v]) => k + '=' + (v | 0)).sort().join(',') + (lit ? '|lit' : '');
      if (!jobs.has(key)) jobs.set(key, { key, vs: texts[n], fs: texts[n + 1] });
      return r;
    };
    vm.runInContext('{ const was = program; program = (sh, combos) => recordJob(sh, combos, was); }', c);
  } catch (e) { errors.push('start: ' + (e.stack || e)); }
  const ready = () => { try { return vm.runInContext('typeof report !== "undefined" && !!report.ready', c); } catch { return false; } };
  for (let i = 0, last = -1, same = 0; i < 80 && same < 6; i++) {
    await new Promise(r => setTimeout(r, 25));
    same = jobs.size === last && ready() ? same + 1 : 0; last = jobs.size;
  }
  let miss = [];
  try { miss = vm.runInContext('Array.from(new Set([].concat(report.missing || [], report.errors || [])))', c); } catch { /* no report */ }
  fs.writeFileSync(path.join(out, id + '.txt'), [...jobs.keys()].join('\n') + '\n');
  fs.writeFileSync(path.join(out, id + '.json'), JSON.stringify([...jobs.values()]));
  return { id, n: jobs.size, ready: ready(), miss, errors };
}
process.on('unhandledRejection', e => { process.stderr.write('rejected: ' + String(e && e.stack || e).slice(0, 300) + '\n'); });
(async () => {
  const [list, out, ...only] = process.argv.slice(2);
  fs.mkdirSync(out, { recursive: true });
  let total = 0;
  for (const f of fs.readFileSync(list, 'utf8').split(/\r?\n/).filter(Boolean)) {
    if (only.length && !only.some(x => f.includes(x))) continue;
    const r = await scene(f, out);
    total += r.n;
    if (!r.ready || !r.n || r.errors.length) console.log(r.id, r.n, 'shaders', r.ready ? '' : 'NOT READY', r.errors.join(' ').slice(0, 400), JSON.stringify(r.miss).slice(0, 200));
  }
  console.log(total, 'shader and option pairs');
  process.exit();
})();
