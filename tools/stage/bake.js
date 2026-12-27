// Works out beforehand how light goes from wall to wall in the rooms of src/rooms.h:
//     node tools/stage/bake.js <livewall.exe> <rooms: all or 0,3> [pictures, 16] [rays in each, 6] [out, src/rooms]
// Only needed after a change to rooms.h or rooms.hlsl. For each room, <out>/<nr>.jpg (roots of light, 2 = full): 768 x 560,
//   the light on what the eye sees, 768 x 432 (spread() in rooms.hlsl), and below it what a model sees all around itself:
//   256 x 128 as it is, then more and more blurred, 64 x 32 each: LEVELS of them, the last all light that falls on a side.
//   Beside those a grey patch: how much of that a full 255 is in the first of them, whose light is weak and needs fine steps.
// With BAKE_KEEP=<folder> what was worked out is kept there, and used again if it is there: only the files are made anew.
// It draws on livewall's own card in short steps with rests between them, so that the PC stays usable.
const fs = require('fs'), os = require('os'), path = require('path'), zlib = require('zlib'), { execFileSync } = require('child_process');
const [exe, which = 'all', runs = 16, rays = 6, out = path.join(__dirname, '../../src/rooms')] = process.argv.slice(2);
const root = path.join(__dirname, '../..'), read = f => fs.readFileSync(path.join(root, f), 'utf8').replace(/\r\n/g, '\n');
// A room's numbers, from rooms.h.
const nums = (nr, k) => new RegExp(`ROOM${nr}_${k} (.*?)(/\\*|\\n)`).exec(read('src/rooms.h'))[1].split(',').map(Number);
const COUNT = +/ROOMS (\d+)/.exec(read('src/rooms.h'))[1];
const W = 768, H = 432, AW = 256, AH = 128, FULL_W = 1920, LEVELS = [0.25, 0.4, 0.6, 0.8, 1];
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'bake-'));
const rest = ms => Atomics.wait(new Int32Array(new SharedArrayBuffer(4)), 0, 0, ms);

function png(file) {
    const b = fs.readFileSync(file), parts = [];
    let p = 8, w, h, n;
    while (p < b.length) {
        const l = b.readUInt32BE(p), t = b.toString('latin1', p + 4, p + 8);
        if (t === 'IHDR') { w = b.readUInt32BE(p + 8); h = b.readUInt32BE(p + 12); n = b[p + 17] === 6 ? 4 : 3; }
        if (t === 'IDAT') parts.push(b.subarray(p + 8, p + 8 + l));
        p += 12 + l;
    }
    const r = zlib.inflateSync(Buffer.concat(parts)), s = w * n, o = Buffer.alloc(s * h);
    for (let y = 0; y < h; y++) {
        const f = r[y * (s + 1)];
        for (let x = 0; x < s; x++) {
            const a = x >= n ? o[y * s + x - n] : 0, u = y ? o[(y - 1) * s + x] : 0, c = x >= n && y ? o[(y - 1) * s + x - n] : 0;
            let q = f === 1 ? a : f === 2 ? u : f === 3 ? (a + u) >> 1 : 0;
            if (f === 4) { const e = a + u - c, i = Math.abs(e - a), j = Math.abs(e - u), k = Math.abs(e - c); q = i <= j && i <= k ? a : j <= k ? u : c; }
            o[y * s + x] = r[y * (s + 1) + 1 + x] + q;
        }
    }
    return { w, n, o };
}

function drawn(room, more, time) {
    const f = path.join(tmp, 'room.hlsl'), p = path.join(tmp, 'room.png');
    // The numbers are written in: Windows' own compiler takes three that come out of a macro for one.
    const src = `#define NR ${room}\n${more}\n` + read('src/shaders/rooms.hlsl').replace(/#include.*\n/, '')
        .replace(/([(= ])MINE\((\w+)\)(?=[;,)])/g, (m, a, k) => a + nums(room, k).join(', ')) + read('tools/stage/bake.hlsl');
    fs.writeFileSync(f, src);
    fs.rmSync(p, { force: true });
    execFileSync(exe, ['-snapshot', f, p, String(time)], { timeout: 60000 });
    const im = png(p);
    if (im.w !== FULL_W) throw new Error('drawn ' + im.w + ' wide');
    return im;
}

// The light, without grain: neighbours count that lie on the same flat piece.
function smooth(v, shape) {
    for (const step of [1, 2, 4, 2, 1]) {
        const m = new Float32Array(v.length);
        for (let y = 0; y < H; y++) for (let x = 0; x < W; x++) {
            const c = y * W + x, s = shape[c];
            let sum = 0, r = 0, g = 0, b = 0;
            for (let j = -2; j < 3; j++) for (let i = -2; i < 3; i++) {
                const X = x + i * step, Y = y + j * step;
                if (X < 0 || Y < 0 || X >= W || Y >= H) continue;
                const e = Y * W + X, t = shape[e];
                const face = s.n[0] * t.n[0] + s.n[1] * t.n[1] + s.n[2] * t.n[2];
                const off = Math.abs((t.p[0] - s.p[0]) * s.n[0] + (t.p[1] - s.p[1]) * s.n[1] + (t.p[2] - s.p[2]) * s.n[2]);
                const dist = Math.hypot(t.p[0] - s.p[0], t.p[1] - s.p[1], t.p[2] - s.p[2]);
                if (face < 0.9 || off > 0.03 + 0.03 * dist) continue;
                const w = Math.exp(-(i * i + j * j) / 3 - dist * dist * 12) * Math.pow(face, 8);
                sum += w; r += w * v[e * 3]; g += w * v[e * 3 + 1]; b += w * v[e * 3 + 2];
            }
            if (sum > 0) { m[c * 3] = r / sum; m[c * 3 + 1] = g / sum; m[c * 3 + 2] = b / sum; } else for (let k = 0; k < 3; k++) m[c * 3 + k] = v[c * 3 + k];
        }
        v = m;
    }
    return v;
}

const way = (u, v) => { const a = (u - 0.5) * 2 * Math.PI, b = v * Math.PI; return [Math.sin(a) * Math.sin(b), Math.cos(b), -Math.cos(a) * Math.sin(b)]; };

for (let nr = 0; nr < COUNT; nr++) {
    if (which !== 'all' && !which.split(',').includes(String(nr))) continue;
    const start = Date.now(), sum = new Float32Array(1920 * 1080 * 3);
    const kept = process.env.BAKE_KEEP && path.join(process.env.BAKE_KEEP, nr + '.f32'), again = kept && fs.existsSync(kept);
    let light = new Float32Array(W * H * 3);
    const around = new Float32Array(AW * AH * 3);
    if (!again) {
    for (let k = 0; k < +runs; k++) {
        const im = drawn(nr, '#define RAYS ' + rays, k + 1);
        for (let a = 0, b = 0; b < sum.length; a += im.n, b += 3) for (let c = 0; c < 3; c++) { const v = im.o[a + c] / 255; sum[b + c] += v * v * 4 / runs; }
        rest(150);
    }
    // the shapes the eye sees: which way they face, and where they are
    const face = drawn(nr, '#define RAYS 1\n#define SHAPES 1', 0), far = drawn(nr, '#define RAYS 1\n#define SHAPES 2', 0);
    const eye = nums(nr, 'EYE'), at = nums(nr, 'AT'), zoom = nums(nr, 'ZOOM')[0];
    const unit = a => { const l = Math.hypot(...a); return a.map(x => x / l); }, cross = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
    const f = unit(at.map((x, i) => x - eye[i])), r = unit(cross(f, [0, 1, 0])), u = cross(r, f), shape = [];
    for (let y = 0; y < H; y++) for (let x = 0; x < W; x++) {
        const c = y * W + x, a = (y * 2 * 1920 + x * 2) * face.n, un = (s, k) => k * s / (1.0001 - Math.abs(s));
        const q = [un(((x + 0.5) / W - 0.5) * 2, 2), un(((y + 0.5) / H - 0.5) * -2, 1.4)], d = unit(f.map((v, i) => v * zoom + r[i] * q[0] + u[i] * q[1]));
        const whole = far.o[a + 2] ? (far.o[a] + far.o[a + 1] / 255) / 255 * 60 : 1000;
        shape.push({ n: unit([face.o[a] - 127.5, face.o[a + 1] - 127.5, face.o[a + 2] - 127.5]), p: eye.map((e, i) => e + d[i] * whole) });
        for (let k = 0; k < 3; k++) for (const o of [0, 1, 1920, 1921]) light[c * 3 + k] += sum[((y * 2 * 1920 + x * 2) + o) * 3 + k] / 4;
    }
    light = smooth(light, shape);
    // all around
    for (let y = 0; y < AH; y++) for (let x = 0; x < AW; x++) {
        const Y = Math.min(107, (y + 0.5) / AH * 108 - 0.5), y0 = Math.max(0, Math.floor(Y)), y1 = Math.min(107, y0 + 1), t = Math.max(0, Y - y0);
        for (let k = 0; k < 3; k++) { const g = yy => { let s = 0; for (const o of [0, 1, 1920, 1921]) s += sum[((864 + yy * 2) * 1920 + x * 2 + o) * 3 + k] / 4; return s; }; around[(y * AW + x) * 3 + k] = g(y0) * (1 - t) + g(y1) * t; }
    }
        if (kept) { fs.mkdirSync(process.env.BAKE_KEEP, { recursive: true }); fs.writeFileSync(kept, Buffer.concat([Buffer.from(light.buffer), Buffer.from(around.buffer)])); }
    } else {
        const b = fs.readFileSync(kept), all = new Float32Array(b.buffer.slice(b.byteOffset, b.byteOffset + b.length));
        light = all.slice(0, light.length);
        around.set(all.slice(light.length));
    }
    let most = 0;
    for (const v of light) most = Math.max(most, v);
    const full = Math.min(255, Math.ceil(Math.sqrt(most) / 2 * 255) + 1); // the patch
    const TH = 560, all = Buffer.alloc(W * TH * 3), put = (x, y, v, i, by = 1) => { for (let k = 0; k < 3; k++) all[(y * W + x) * 3 + k] = Math.min(255, Math.floor(Math.sqrt(v[i * 3 + k]) / 2 * 255 * by + Math.random())); };
    for (let y = 0; y < H; y++) for (let x = 0; x < W; x++) put(x, y, light, y * W + x, 255 / full);
    for (let y = 0; y < 32; y++) for (let x = 0; x < 64; x++) all.fill(full, ((H + 64 + y) * W + AW + x) * 3, ((H + 64 + y) * W + AW + x) * 3 + 3);
    for (let y = 0; y < AH; y++) for (let x = 0; x < AW; x++) put(x, H + y, around, y * AW + x);
    const small = []; // a quarter of its size, for the blurred ones
    for (let y = 0; y < AH; y += 4) for (let x = 0; x < AW; x += 4) { const c = [0, 0, 0]; for (let j = 0; j < 4; j++) for (let i = 0; i < 4; i++) for (let k = 0; k < 3; k++) c[k] += around[((y + j) * AW + x + i) * 3 + k] / 16; small.push({ c, d: way((x + 2) / AW, (y + 2) / AH), w: Math.sin((y + 2) / AH * Math.PI) }); }
    LEVELS.forEach((rough, l) => { // how much each direction counts: as a surface that rough shows them (GGX), and all of its side for the last
        const a2 = Math.pow(rough, 4);
        for (let y = 0; y < 32; y++) for (let x = 0; x < 64; x++) {
            const d = way((x + 0.5) / 64, (y + 0.5) / 32), c = [0, 0, 0]; let s = 0;
            for (const o of small) { const m = d[0] * o.d[0] + d[1] * o.d[1] + d[2] * o.d[2]; if (m <= 0) continue; const nh2 = (1 + m) / 2, q = nh2 * (a2 - 1) + 1, w = o.w * m * (rough === 1 ? 1 : a2 / (q * q)); s += w; for (let k = 0; k < 3; k++) c[k] += w * o.c[k]; }
            put(AW + 64 * l + x, H + y, c.map(v => v / s), 0);
        }
    });
    fs.mkdirSync(out, { recursive: true });
    const raw = path.join(tmp, 'all.bin'), jpg = path.resolve(out, nr + '.jpg');
    fs.writeFileSync(raw, all);
    execFileSync('powershell', ['-NoProfile', '-Command', `Add-Type -AssemblyName PresentationCore; $b=[IO.File]::ReadAllBytes('${raw}'); $s=[Windows.Media.Imaging.BitmapSource]::Create(${W},${TH},96,96,[Windows.Media.PixelFormats]::Rgb24,$null,$b,${W * 3}); $e=New-Object Windows.Media.Imaging.JpegBitmapEncoder; $e.QualityLevel=98; $e.Frames.Add([Windows.Media.Imaging.BitmapFrame]::Create($s)); $f=[IO.File]::Create('${jpg}'); $e.Save($f); $f.Close()`]);
    console.log(nr, Math.round((Date.now() - start) / 1000) + ' s', fs.statSync(jpg).size + ' bytes');
}
fs.rmSync(tmp, { recursive: true });
