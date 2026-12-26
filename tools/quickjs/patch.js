// patch.js <quickjs-YYYY-MM-DD folder>: copies what livewall needs of QuickJS (bellard.org/quickjs, MIT) into
// third_party/quickjs, changed so that Microsoft's compiler takes it (it is written for gcc and clang). The changes are
// only of form; third_party/quickjs/msvc.h gives the rest. Run it again for a newer version.
const fs = require('fs'), path = require('path');
const from = process.argv[2], to = path.join(__dirname, '../../third_party/quickjs');
const files = ['quickjs.c', 'quickjs.h', 'quickjs-atom.h', 'quickjs-opcode.h', 'cutils.c', 'cutils.h', 'dtoa.c', 'dtoa.h', 'libregexp.c', 'libregexp.h',
  'libregexp-opcode.h', 'libunicode.c', 'libunicode.h', 'libunicode-table.h', 'list.h', 'LICENSE', 'VERSION'];
// Each: file, what to look for, what to put there, how often it must be found (so a new version that differs is noticed).
const changes = [
  // no computed goto, no threads (Atomics.wait)
  ['quickjs.c', /^#if defined\(__EMSCRIPTEN__\)$(?=\n#define DIRECT_DISPATCH)/m, '#if defined(__EMSCRIPTEN__) || defined(_MSC_VER)', 1],
  ['quickjs.c', /^#if !defined\(__EMSCRIPTEN__\)$(?=\n#define CONFIG_ATOMICS)/m, '#if !defined(__EMSCRIPTEN__) && !defined(LW_NO_ATOMICS)', 1],
  // a struct can't be cast to itself
  ['quickjs.c', /\((?:JSValue|JSValueConst)\)(?=[a-zA-Z_*])/g, '', 5],
  ['quickjs.h', /\((?:JSValue|JSValueConst)\)(?=[a-zA-Z_*])/g, '', 2],
  // bit fields of enums and BOOL are signed there: 3 bits hold -4 to 3
  ['quickjs.c', /^( +)(?:BOOL|JS_BOOL|JS[A-Za-z]*Enum|JSModuleStatus)( +[a-z_]+ *: *\d+;)/gm, '$1uint32_t$2', 10],
  ['quickjs.c', /1\.0 \/ 0\.0/g, 'INFINITY', 3],
  // summer time: mktime(gmtime()) reads the hour as winter time
  ['quickjs.c', /        tm = gmtime\(&ti\);\n        if \(!tm\)\n            return 0;\n        gm_ti = mktime\(tm\);\n\n/, '', 1],
  ['quickjs.c', /        loc_ti = mktime\(tm\);\n\n        res = \(gm_ti - loc_ti\) \/ 60;/, '        loc_ti = timegm(tm);\n\n        res = (int)((ti - loc_ti) / 60);', 1],
  ['quickjs.c', /time_t gm_ti, loc_ti;/, 'time_t loc_ti;', 1],
  // on one line, as browsers write it: protected scripts search such texts with a pattern that takes forever on several
  ['quickjs.c', /"\(\) \{\\n    \[native code\]\\n\}"/, '"() { [native code] }"', 1],
];
for (const f of files) {
  let t = fs.readFileSync(path.join(from, f), 'utf8');
  for (const [file, what, by, least] of changes) if (file === f) {
    const n = (t.match(new RegExp(what.source, what.flags.replace('g', '') + 'g')) || []).length;
    if (n < least) throw new Error(f + ': ' + what + ' found ' + n + ' times, not ' + least);
    t = t.replace(what, by);
  }
  fs.writeFileSync(path.join(to, f), t);
}
