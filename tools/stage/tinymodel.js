// tinymodel.js - writes a small 3D model of our own, for a quick check that .glb files are shown.
//   node tinymodel.js <file.glb>     an orange pyramid that stands still
const fs = require('fs');
const top = [0, 1, 0], ring = [[-1, 0, 1], [1, 0, 1], [1, 0, -1], [-1, 0, -1]];
const corners = ring.flatMap((p, i) => [p, ring[(i + 1) % 4], top]).concat([ring[0], ring[2], ring[1], ring[0], ring[3], ring[2]]).flat();
const bin = Buffer.from(new Float32Array(corners).buffer);
const json = JSON.stringify({
  asset: { version: '2.0' }, scene: 0, scenes: [{ nodes: [0] }], nodes: [{ mesh: 0 }],
  meshes: [{ primitives: [{ attributes: { POSITION: 0 }, material: 0 }] }],
  materials: [{ pbrMetallicRoughness: { baseColorFactor: [0.9, 0.35, 0.1, 1], metallicFactor: 0 } }],
  accessors: [{ bufferView: 0, componentType: 5126, count: corners.length / 3, type: 'VEC3', min: [-1, 0, -1], max: [1, 1, 1] }],
  bufferViews: [{ buffer: 0, byteLength: bin.length }], buffers: [{ byteLength: bin.length }],
});
const chunk = (type, data, fill) => {
  const body = Buffer.concat([data, Buffer.alloc(-data.length & 3, fill)]), head = Buffer.alloc(8);
  head.writeUInt32LE(body.length, 0);
  head.write(type, 4, 'latin1');
  return Buffer.concat([head, body]);
};
const parts = Buffer.concat([chunk('JSON', Buffer.from(json), ' '), chunk('BIN\0', bin, 0)]), head = Buffer.alloc(12);
head.write('glTF', 0, 'latin1');
head.writeUInt32LE(2, 4);
head.writeUInt32LE(12 + parts.length, 8);
fs.writeFileSync(process.argv[2], Buffer.concat([head, parts]));
