// partscenes.js <new folder> [how many] [first number]: makes scenes whose particle layers use every starting rule and
// movement with random settings, also those no scene here uses, to try the player with (scenebreak.c, natscene.c).
const fs = require('fs'), path = require('path');
const [, , to, count = 1, first = 1] = process.argv;
for (let s = +first; s < +first + +count; s++) {
  let seed = s * 7919;
  const R = () => { seed = (seed * 1664525 + 1013904223) >>> 0; return (seed >>> 8) / 16777216; };
  const n = (a, b) => +(a + R() * (b - a)).toFixed(3), int = (a, b) => Math.floor(a + R() * (b - a + 1)), of = l => l[int(0, l.length - 1)], maybe = o => R() < 0.5 ? o : {};
  const v = (a, b, flat) => `${n(a, b)} ${n(a, b)} ${flat ? 0 : n(a, b)}`, cp = () => int(0, 3);
  const blend = () => R() < 0.35 ? { blendinstart: n(0, 0.2), blendinend: n(0.2, 0.5), ...maybe({ blendoutstart: n(0.5, 0.7), blendoutend: n(0.7, 1) }) } : {};
  const kValues = ['lifetimefraction', 'maxlifetime', 'size', 'opacity', 'speed', 'rotation', 'angularspeed', 'distancetocontrolpoint', 'positionbetweentwocontrolpoints', 'runtime', 'particlesystemtime', 'layertime', 'color', 'position', 'velocity', 'controlpoint', 'deltatocontrolpoint', 'directiontocontrolpoint', 'layerorigin'];
  const remap = () => { const input = of(kValues), output = of(kValues), big = x => /color|opacity|fraction/i.test(x) ? 1 : 300; return { input, output, inputcomponent: of(['all', 'x', 'y', 'z', 'sum', 'average', 'max', 'min']), outputcomponent: of(['all', 'x', 'y', 'z']), inputrangemin: n(0, 0.3), inputrangemax: n(0.5, big(input)), outputrangemin: n(0, 0.5), outputrangemax: n(0.5, output === 'maxlifetime' ? 4 : 2),
    transformfunction: of(['none', 'sine', 'square', 'saw', 'triangle', 'simplexnoise', 'fbmnoise']), transforminputscale: n(0.5, 4), transformoctaves: int(1, 5), operation: of(['remap', 'multiply', 'add', 'subtract']), inputcontrolpoint0: cp(), inputcontrolpoint1: cp(), outputcontrolpoint0: cp(), outputcontrolpoint1: cp(), flags: int(0, 3), ...blend() }; };
  const hit = () => ({ collisionbehavior: of(['bounce', 'slide', 'stop', 'delete']), bouncefactor: n(0, 1), flags: int(0, 3), controlpoint: cp() });
  const near = () => ({ distanceinner: n(50, 200), distanceouter: n(200, 600), controlpoint: cp() });
  const swing = () => ({ frequencymin: n(0.5, 2), frequencymax: n(2, 8), phasemin: n(0, 1), phasemax: n(1, 6), ...blend() });
  const inherit = () => ({ input: of(['setcolor', 'multiplycolor', 'setopacity', 'multiplyopacity', 'setcoloropacity', 'multiplycoloropacity', 'setvelocity', 'addvelocity', 'setsize', 'multiplysize', 'setrotation', 'addrotation', 'setangularvelocity', 'addangularvelocity']) });
  const kBirth = {
    alpharandom: () => ({ min: n(0, 0.5), max: n(0.5, 1), exponent: n(0.5, 2) }), colorrandom: () => ({ min: v(0, 128), max: v(128, 255) }), hsvcolorrandom: () => ({ huemin: n(0, 0.4), huemax: n(0.5, 1), huesteps: int(0, 8), ...maybe({ saturationmin: n(0, 0.4), valuemin: n(0, 0.4) }) }),
    colorlist: () => ({ colors: [v(0, 1), v(0, 1), v(0, 1)] }), rotationrandom: () => maybe({ min: v(0, 1), max: v(1, 6) }), angularvelocityrandom: () => maybe({ min: v(-3, 0), max: v(0, 3), exponent: n(0.5, 2) }),
    turbulentvelocityrandom: () => ({ speedmin: n(10, 50), speedmax: n(50, 250), phasemax: n(0, 1), scale: n(0, 2), timescale: n(0, 2), offset: n(-1, 1), ...maybe({ forward: v(-1, 1), right: v(-1, 1) }) }), positionoffsetrandom: () => ({ distance: n(1, 200) }),
    mapsequencearoundcontrolpoint: () => ({ count: n(3, 40), bounds: '0 ' + n(0.5, 1), axis: of(['0 0 1', '0 1 0', '1 1 1']), speedmin: v(-50, 50), speedmax: v(-50, 50), controlpoint: cp(), limitbehavior: of(['repeat', 'mirror']) }),
    mapsequencebetweencontrolpoints: () => ({ count: int(2, 40), controlpointstart: cp(), controlpointend: cp(), flags: int(0, 15), limitbehavior: of(['repeat', 'mirror']), arcamount: n(0, 1), sizereductionamount: n(0, 1) }), remapinitialvalue: remap, inheritinitialvaluefromevent: inherit };
  const kRules = {
    movement: () => ({ gravity: v(-100, 100), drag: n(0, 2) }), angularmovement: () => ({ force: v(-2, 2), drag: n(0, 2) }), alphafade: () => ({ fadeintime: n(0, 0.8), fadeouttime: n(0.3, 1) }), sizechange: () => ({ startvalue: n(0, 2), endvalue: n(0, 2), starttime: n(0, 0.5), endtime: n(0.5, 1) }),
    alphachange: () => ({ startvalue: n(0, 1), endvalue: n(0, 1), endtime: n(0.2, 1) }), colorchange: () => ({ startvalue: v(0, 1), endvalue: v(0, 1), starttime: n(0, 1) }), oscillatealpha: () => ({ ...swing(), scalemin: n(0, 0.5) }), oscillatesize: swing, oscillateposition: () => ({ ...swing(), scalemax: n(5, 100), ...maybe({ mask: v(0, 1) }) }),
    turbulence: () => ({ speedmin: n(10, 100), speedmax: n(100, 900), timescale: n(0, 30), phasemax: n(0, 10), mask: of(['1 1 0', '1 1 1', '0 1 0']), scale: n(0.001, 0.02), ...blend() }), vortex: () => ({ ...near(), speedinner: n(100, 2500), speedouter: n(0, 300), flags: int(0, 1), offset: v(-50, 50), ...maybe({ axis: v(-1, 1) }), ...blend() }),
    vortex_v2: () => ({ ...near(), speedinner: n(100, 2500), speedouter: n(0, 300), flags: int(0, 7), centerforce: n(0, 2), ringradius: n(100, 400), ringwidth: n(10, 60), ...maybe({ axis: v(-1, 1) }), ...blend() }), controlpointattract: () => ({ scale: n(-300, 600), threshold: n(100, 900), deletethreshold: n(5, 60), flags: int(0, 3), controlpoint: cp(), ...blend() }),
    capvelocity: () => ({ maxspeed: n(10, 200), ...blend() }), reducemovementnearcontrolpoint: () => ({ ...near(), reductioninner: n(0, 100), reductionouter: n(0, 10), ...blend() }), maintaindistancetocontrolpoint: () => ({ distance: n(50, 300), variablestrength: of([0, 1, 5]), controlpoint: cp(), ...blend() }),
    maintaindistancebetweencontrolpoints: () => ({ controlpointstart: cp(), controlpointend: cp() }), boids: () => ({ separationthreshold: n(5, 40), neighborthreshold: n(20, 200), maxspeed: n(50, 500), flags: int(0, 1), ...blend() }), collisionplane: () => ({ ...hit(), plane: v(-1, 1), distance: n(-300, 0) }), collisionsphere: () => ({ ...hit(), radius: n(20, 300), origin: v(-200, 200, 1) }),
    collisionbounds: hit, collisionquad: () => ({ ...hit(), size: `${n(100, 900)} ${n(100, 900)}`, origin: v(-100, 100, 1) }), remapvalue: remap, inheritvaluefromevent: inherit };
  const files = new Map([['materials/dot.json', { passes: [{ shader: 'genericparticle', blending: 'additive', textures: ['particle/halo'] }] }]]);
  let made = 0;
  const system = (depth, rule, birth) => {
    const name = `particles/p${made++}.json`, kids = depth < 2 ? int(0, depth ? 1 : 2) : 0, pickOf = (o, first, k) => { const l = first ? [first] : []; while (l.length < k) l.push(of(Object.keys(o))); return l.map((x, id) => ({ id, name: x, ...o[x]() })); };
    const j = { maxcount: int(20, depth ? 60 : 400), starttime: depth ? 0 : of([0, 0, 1, 2.5]), flags: int(0, 1), ...maybe({ animationmode: 'randomframe' }), ...maybe({ hascolor: true }), material: 'materials/dot.json',
      emitter: Array.from({ length: int(1, 2) }, (_, id) => ({ id, ...(R() < 0.5 ? { name: 'sphererandom', distancemin: n(0, 50), distancemax: n(50, 400), speedmin: n(0, 50), speedmax: n(0, 200) } : { name: 'boxrandom', distancemin: v(0, 50, 1), distancemax: v(50, 500, 1) }), rate: n(5, 90), ...maybe({ directions: v(-1, 1) }), ...maybe({ sign: `${int(-1, 1)} ${int(-1, 1)} 0` }), ...maybe({ instantaneous: int(0, 20) }), ...maybe({ delay: n(0, 1) }), ...maybe({ duration: n(0.5, 2) }), ...maybe({ controlpoint: cp() }), flags: of([0, 0, 2, 4, 6]), ...maybe({ maxtoemitperperiod: int(0, 40) }), minperiodicduration: n(0.1, 0.5), maxperiodicduration: n(0.5, 1), minperiodicdelay: n(0.1, 0.3), maxperiodicdelay: n(0.3, 0.8), ...maybe({ origin: v(-100, 100, 1) }) })),
      initializer: [{ id: 90, name: 'lifetimerandom', min: n(0.2, 1), max: n(1, 4), exponent: n(0.5, 2) }, { id: 91, name: 'sizerandom', min: n(1, 10), max: n(10, 60) }, { id: 92, name: 'velocityrandom', min: v(-100, 0, 1), max: v(0, 100, 1) }, ...pickOf(kBirth, birth, int(1, 4))],
      operator: [{ id: 80, name: 'movement', gravity: v(-50, 50, 1) }, ...pickOf(kRules, rule, int(1, 4))], renderer: [of([{ name: 'sprite' }, { name: 'rope' }, { name: 'ropetrail', segments: int(1, 9), length: n(0.1, 1) }, { name: 'spritetrail' }])],
      controlpoint: [0, 1, 2, 3].map(id => ({ id, offset: v(-300, 300, 1), flags: R() < 0.25 ? 1 : 0 })), children: [] };
    files.set(name, j);
    for (let k = 0; k < kids; k++) j.children.push({ name: system(depth + 1), type: of(['static', 'eventfollow', 'eventspawn', 'eventdeath']), maxcount: int(1, 12), probability: n(0.4, 1), ...maybe({ origin: v(-50, 50, 1) }), ...maybe({ scale: v(0.4, 1.6), angles: v(-1, 1) }) });
    return name;
  };
  const rules = Object.keys(kRules), births = Object.keys(kBirth), objects = rules.map((r, i) => ({ id: 10 + i, name: r, particle: system(0, r, births[i % births.length]), origin: `${n(300, 1600)} ${n(200, 900)} 0`, scale: v(0.5, 1.5), angles: `0 0 ${n(-2, 2)}`, visible: true,
    ...maybe({ instanceoverride: { count: n(0.5, 1.5), rate: n(0.5, 1.5), size: n(0.5, 2), speed: n(0.5, 1.5), lifetime: n(0.5, 1.5), alpha: n(0.5, 1), ...maybe({ colorn: v(0, 1) }), ...maybe({ controlpoint1: v(-200, 200, 1) }), ...maybe({ controlpointangle0: v(-1, 1) }) } }) }));
  files.set('scene.json', { camera: { center: '0 0 0', eye: '0 0 1', up: '0 1 0' }, general: { orthogonalprojection: { width: 1920, height: 1080 }, bloom: false }, objects });
  const num = x => { const b = Buffer.alloc(4); b.writeUInt32LE(x); return b; }, str = x => Buffer.concat([num(Buffer.byteLength(x)), Buffer.from(x)]);
  const table = [], data = [];
  let at = 0;
  for (const [name, j] of files) { const b = Buffer.from(JSON.stringify(j)); table.push(str(name), num(at), num(b.length)); data.push(b); at += b.length; }
  const dir = path.join(to, 'made' + s);
  fs.mkdirSync(dir, { recursive: true });
  fs.writeFileSync(path.join(dir, 'scene.pkg'), Buffer.concat([str('PKGV0001'), num(files.size), ...table, ...data]));
  fs.writeFileSync(path.join(dir, 'project.json'), JSON.stringify({ title: 'particles ' + s, type: 'scene', file: 'scene.json', general: { properties: {} } }));
}
