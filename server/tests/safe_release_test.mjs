// node tests/safe_release_test.mjs — no bundle of a normal build has the safes' stand-in (sdk/safestandin.js), which
// encrypts nothing: only LORD_SAFES_STANDIN=1 puts it in, for a developer. Reads the bundles that are built; none: exit 77.
import { readFileSync, existsSync, readdirSync } from 'node:fs';
import { fileURLToPath } from 'node:url';

const root = fileURLToPath(new URL('../../', import.meta.url));
const MARKS = ['LordOS safe stand-in', '__safeStandin', 'lordos-safe-standin', '__LORD_SAFES_STANDIN__'];
const src = readFileSync(`${root}sdk/safestandin.js`, 'utf8');
let bad = 0, n = 0;
for (const m of MARKS.slice(0, 3)) if (!src.includes(m)) { bad++; console.log(`FAIL the stand-in no longer says "${m}": this test would pass on anything`); }
const files = [...readdirSync(`${root}themes`).map((t) => `themes/${t}/theme.bundle.js`), 'assets/app-host.bundle.js', 'assets/theme-host.bundle.js', ...['passwords', 'mail'].map((a) => `assets/sysapps/${a}/app.js`)].filter((f) => existsSync(root + f));
if (!files.length) { console.log('needs the bundles (npm run build)'); process.exit(77); }
for (const f of files) {
  n++;
  const text = readFileSync(root + f, 'utf8');
  for (const m of MARKS) if (text.includes(m)) { bad++; console.log(`FAIL ${f} has "${m}": it was built with LORD_SAFES_STANDIN=1; run npm run build`); }
}
console.log(bad ? `safe-release-test: ${bad} FAILED` : `safe-release-test: ok (${n} bundles without the stand-in)`);
process.exit(bad ? 1 : 0);
