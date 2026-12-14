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
  .bar { fill: #257de0; } .bar2 { fill: #9cc5f2; } .axis { stroke: #d8d8d8; stroke-width: 1; }
  @media (prefers-color-scheme: dark) {
    .t, .l, .v { fill: #f0f0f0; } .n { fill: #a8a8a8; }
    .bar { fill: #338ced; } .bar2 { fill: #1f4f86; } .axis { stroke: #3a3a3a; }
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

for (const [name, c] of Object.entries(data)) bars(name, c);
