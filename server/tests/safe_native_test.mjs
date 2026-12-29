// safe_native_test.mjs — lord.safe as the desktop's code asks for it (sdk/safenative.js CALLS and APP_CALLS) and as lord-server has it
// (src/ui/js_safe.c, js_brokersafe.c): the same calls, members and fields, and everything marked `person` refused to an agent.
import { readFileSync, existsSync } from 'node:fs';
import { fileURLToPath, pathToFileURL } from 'node:url';

const here = (p) => fileURLToPath(new URL(p, import.meta.url));
const file = process.env.LORDOS_SAFE_JS || here('../../sdk/safenative.js');
if (!existsSync(file)) { console.log('safe-native-test: skipped: needs sdk/safenative.js (the screens)'); process.exit(77); }
const { CALLS, APP_CALLS: APP } = await import(pathToFileURL(file));
const errors = [...readFileSync(file.replace(/safenative\.js$/, 'safemodel.js'), 'utf8').match(/export const ERRORS = Object\.freeze\(\[([^\]]+)\]/)[1].matchAll(/'([^']+)'/g)].map((m) => m[1]);
const c = readFileSync(here('../src/ui/js_safe.c'), 'utf8'), app = readFileSync(here('../src/ui/js_brokersafe.c'), 'utf8'), hands = readFileSync(here('../src/hands/hands.c'), 'utf8');
const srv = readFileSync(here('../src/safe/safe.c'), 'utf8');

let fails = 0, total = 0;
const check = (ok, what) => { total++; if (!ok) { fails++; console.log(`FAIL ${what}`); } };
const same = (a, b) => JSON.stringify([...(a || [])].sort()) === JSON.stringify([...(b || [])].sort());
const list = (s) => [...s.replace('PROOFS', '"proofPassword", "proofRecovery", "proofPin"').matchAll(/"([^"]+)"/g)].map((m) => m[1]);

const natives = [...c.matchAll(/JS_CFUNC(?:_MAGIC)?_DEF\("(\w+)", (\d), (\w+)(?:, (SAFE_\w+))?\)/g)].map((m) => ({ name: m[1], n: +m[2], what: m[4] }));
// the optional ones (safeCan), and what they bring to two of the others, may still be missing in js_safe.c: all of them or none
const soon = !natives.some((x) => x.name === 'begin'), LATER = { create: ['both'], setClosing: ['key'] };
if (soon) console.log('safe-native-test: the optional calls are not in js_safe.c yet');
check(same(natives.map((x) => x.name), Object.keys(CALLS).filter((k) => !soon || !CALLS[k].optional)), `the calls: ${natives.map((x) => x.name)} / ${Object.keys(CALLS)}`);
check(/JS_SetPropertyStr\(c, o, "grows", JS_NewBool\(c, SAFE_GROWS\)\)/.test(c), 'lord.safe.grows is safe.h SAFE_GROWS');
for (const [name, k] of Object.entries(CALLS)) {
  const nat = natives.find((x) => x.name === name);
  if (!nat) continue;
  if (nat.what) {
    const row = c.match(new RegExp(`\\[${nat.what}\\] = \\{ ${nat.what}, \\{([^}]*)\\}, \\{([^}]*)\\}, (\\d) \\}`));
    check(!!row, `${name} has a row`);
    if (!row) continue;
    check(same(list(row[1]), (k.json || []).filter((m) => !soon || !LATER[name]?.includes(m))), `${name}: members ${list(row[1])} / ${k.json}`);
    check(same(list(row[2]), k.fields), `${name}: fields ${list(row[2])} / ${k.fields}`);
    check(+row[3] === 1 + (k.json ? 1 : 0) + (k.fields ? 1 : 0), `${name}: ${row[3]} arguments`);
  }
  if (k.person) check(hands.includes(`"safe.${name}"`), `${name} is the person's only`);
}
check(same([...app.matchAll(/JS_CFUNC_DEF\("(\w+)"/g)].map((m) => m[1]), APP), 'the two calls of Passwords');
// every code lord-server answers with has its text
const codes = new Set([...srv.matchAll(/why = "([\w-]+)"|: "([\w-]+)"; (?:goto|return)|return "([\w-]+)"/g)].map((m) => m[1] || m[2] || m[3]).filter(Boolean));
for (const x of [...codes, 'short', 'mismatch', 'wrong']) check([...errors, 'cancelled', 'held'].includes(x), `code ${x}`);
console.log(`safe-native-test: ${total} checks, ${fails} failed`);
process.exit(fails ? 1 : 0);
