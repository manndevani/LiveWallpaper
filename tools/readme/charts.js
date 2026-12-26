// node tools/readme/charts.js: draws the README's charts (docs/images/*.svg) from data.json.
// Plain SVG with light and dark colours (prefers-color-scheme), so GitHub shows them in either theme.
// Colours: one blue series, checked for 3:1 contrast on white and on #191919.
const fs = require('fs'), path = require('path');
const data = JSON.parse(fs.readFileSync(path.join(__dirname, 'data.json'), 'utf8'));
const out = path.join(__dirname, '..', '..', 'docs', 'images');
const esc = s => String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');
const num = v => (v < 1 ? v.toFixed(1) : String(Math.round(v)));
const style = `<style>
  .t { font: 600 17px -apple-system, "Segoe UI", Helvetica, Arial, sans-serif; fill: #0b0b0b; }
  .l { font: 14px -apple-system, "Segoe UI", Helvetica, Arial, sans-serif; fill: #0b0b0b; }
  .v { font: 600 14px -apple-system, "Segoe UI", Helvetica, Arial, sans-serif; fill: #0b0b0b; }
  .n { font: 12px -apple-system, "Segoe UI", Helvetica, Arial, sans-serif; fill: #5f5f5f; }
  .bar { fill: #257de0; } .bar2 { fill: #9cc5f2; } .bar3 { fill: #b9b9b9; } .tile { fill: #f3f6fa; }
  .big { font: 700 34px -apple-system, "Segoe UI", Helvetica, Arial, sans-serif; fill: #0b0b0b; }
  .axis { stroke: #d8d8d8; stroke-width: 1; }
  @media (prefers-color-scheme: dark) {
    .t, .l, .v, .big { fill: #f0f0f0; } .n { fill: #a8a8a8; }
    .bar { fill: #338ced; } .bar2 { fill: #1f4f86; } .bar3 { fill: #5a5a5a; } .tile { fill: #1c222b; } .axis { stroke: #3a3a3a; }
  }
</style>`;

// Horizontal bars, one series. A row [name, low, high] is a range: solid to low, lighter to high.
function bars(name, c) {
  const W = 760, left = 200, right = 110, top = 46, row = 34, bar = 20;
  const H = top + c.rows.length * row + 34, max = Math.max(...c.rows.map(r => r[r.length - 1]));
  const x = v => left + (W - left - right) * v / max;
  let s = `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${W} ${H}" width="${W}" height="${H}" role="img" aria-labelledby="t d">\n`;
  s += `  <title id="t">${esc(c.title)}</title>\n  <desc id="d">${esc(c.rows.map(r => r[0] + ': ' + r.slice(1).map(num).join(' to ') + ' ' + c.unit).join('; '))}</desc>\n${style}\n`;
  s += `  <text class="t" x="0" y="22">${esc(c.title)}</text>\n`;
  s += `  <line class="axis" x1="${left}" y1="${top - 6}" x2="${left}" y2="${top + c.rows.length * row - 8}"/>\n`;
  c.rows.forEach((r, i) => {
    const y = top + i * row, lo = r[1], hi = r[r.length - 1];
    const bar4 = (x0, x1, cls) => {                    // square at the baseline, 4 px rounded at the end
      const w = Math.max(2, x1 - x0), rr = Math.min(4, w / 2);
      return `  <path class="${cls}" d="M${x0},${y} h${w - rr} a${rr},${rr} 0 0 1 ${rr},${rr} v${bar - 2 * rr} a${rr},${rr} 0 0 1 ${-rr},${rr} h${-(w - rr)} z"/>\n`;
    };
    s += `  <text class="l" x="${left - 12}" y="${y + 15}" text-anchor="end">${esc(r[0])}</text>\n`;
    if (r.length > 2) { s += bar4(x(lo) + 2, x(hi), 'bar2'); s += `  <path class="bar" d="M${left},${y} h${x(lo) - left} v${bar} h${-(x(lo) - left)} z"/>\n`; }
    else s += bar4(left, x(lo), 'bar');
    s += `  <text class="v" x="${x(hi) + 8}" y="${y + 15}">${r.slice(1).map(num).join('–')} ${c.unit}</text>\n`;
  });
  s += `  <text class="n" x="0" y="${H - 8}">${esc(c.note)}</text>\n</svg>\n`;
  fs.writeFileSync(path.join(out, name + '.svg'), s);
  console.log(name + '.svg', W + '×' + H);
}

function write(name, c, W, H, body, desc) {
  fs.writeFileSync(path.join(out, name + '.svg'),
    `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${W} ${H}" width="${W}" height="${H}" role="img" aria-labelledby="t d">\n` +
    `  <title id="t">${esc(c.title)}</title>\n  <desc id="d">${esc(desc)}</desc>\n${style}\n${body}</svg>\n`);
  console.log(name + '.svg', W + '×' + H);
}

// A row of tiles, each a big number with two short lines under it.
function tiles(name, c) {
  const W = 760, gap = 12, n = c.tiles.length, w = (W - gap * (n - 1)) / n, H = 124;
  write(name, c, W, H, c.tiles.map((r, i) => {
    const x = i * (w + gap), m = x + w / 2;
    return `  <rect class="tile" x="${x}" y="0" width="${w}" height="${H}" rx="12"/>\n` +
      `  <text class="big" x="${m}" y="52" text-anchor="middle">${esc(r[0])}</text>\n` +
      `  <text class="v" x="${m}" y="80" text-anchor="middle">${esc(r[1])}</text>\n` +
      `  <text class="n" x="${m}" y="101" text-anchor="middle">${esc(r[2])}</text>\n`;
  }).join(''), c.tiles.map(r => r.join(' ')).join('; '));
}

// One bar split into parts of a whole, with its names under it.
function parts(name, c) {
  const W = 760, H = 132, top = 40, bar = 30, gap = 2, all = c.parts.reduce((a, p) => a + p[1], 0);
  let x = 0, key = 0, s = `  <text class="t" x="0" y="22">${esc(c.title)}</text>\n`;
  c.parts.forEach((p, i) => {
    const w = (W - gap * (c.parts.length - 1)) * p[1] / all, cls = ['bar', 'bar2', 'bar3'][i];
    s += `  <rect class="${cls}" x="${x}" y="${top}" width="${w}" height="${bar}" rx="3"/>\n`;
    s += `  <rect class="${cls}" x="${key}" y="${top + bar + 16}" width="12" height="12" rx="3"/>\n`;
    s += `  <text class="l" x="${key + 19}" y="${top + bar + 27}"><tspan font-weight="600">${p[1]}</tspan> ${esc(p[0])}</text>\n`;
    x += w + gap;
    key += p[2];
  });
  write(name, c, W, H, s + `  <text class="n" x="0" y="${H - 8}">${esc(c.note)}</text>\n`, c.parts.map(p => p[1] + ' ' + p[0]).join('; '));
}

for (const [name, c] of Object.entries(data)) (c.tiles ? tiles : c.parts ? parts : bars)(name, c);
