// machines_meta_keys_test.mjs — every key Machines writes to a machine's app.json (writeMeta(dir, { key: … })) is read
// back by readMeta (apps/machines/meta.js). readMeta keeps only the keys it checks, and writeMeta merges over what
// readMeta returns, so a key it forgets is dropped on read and lost on the next write: GitHub #267's "Close the window
// when the machine stops" switch could never stay on. Prints one line; exits 1 on a missing key.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..');
const dir = path.join(root, 'apps', 'machines');
const meta = fs.readFileSync(path.join(dir, 'meta.js'), 'utf8');
const read = meta.slice(meta.indexOf('export function readMeta'), meta.indexOf('export function writeMeta'));
const written = new Set();
for (const f of fs.readdirSync(dir).filter((n) => /\.(jsx?|mjs)$/.test(n))) {
  const src = fs.readFileSync(path.join(dir, f), 'utf8');
  for (const m of src.matchAll(/writeMeta\(\s*[^,]+,\s*\{([^}]*)\}/g)) {
    // top-level keys only: a nested object's keys (input: { mouse, shortcuts }) are its own parser's
    let depth = 0, flat = '';
    for (const ch of m[1]) { if (ch === '{' || ch === '[' || ch === '(') depth++; else if (ch === '}' || ch === ']' || ch === ')') depth--; else if (depth === 0) flat += ch; }
    for (const k of flat.matchAll(/(?:^|,)\s*([A-Za-z_$][\w$]*)\s*(?=[:,]|$)/g)) written.add(k[1]);
  }
}
const missing = [...written].filter((k) => !new RegExp(`\\bj\\.${k}\\b`).test(read));
if (!written.has('closeOnStop')) { console.log('FAIL machines-meta-keys: the closeOnStop write was not found (test out of date?)'); process.exit(1); }
if (missing.length) { console.log(`FAIL machines-meta-keys: written but never read back: ${missing.join(', ')}`); process.exit(1); }
console.log(`machines-meta-keys: ${written.size} keys written, all read back`);
