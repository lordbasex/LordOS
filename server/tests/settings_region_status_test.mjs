// settings_region_status_test.mjs — (QA Round 15, TL-1's neighbour TZ-1) Settings > Language & Region shows admin.c's OK
// replies as translated statuses: report() passes them through statusText() (sdk/errors.js), and every UI language has
// the status keys those actions answer with, with their placeholders. Before, a time zone pick showed the raw line
// "tz.set zone=Europe/Madrid". Plain node.
import assert from 'node:assert/strict';
import { readFileSync, readdirSync, existsSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..');
const src = readFileSync(path.join(root, 'apps/settings/index.jsx'), 'utf8');
const report = src.match(/const report = \(p, ok\) => p\.then\(\(m\) => \{[^}]*\}/);
assert.ok(report, 'report() found');
assert.ok(/text: ok \|\| statusText\(m\)/.test(report[0]), `report() translates the OK line: ${report[0]}`);

// the OK codes of the actions the page runs through report() (server/src/admin.c) and their parameters
const KEYS = { 'tz.set': ['zone'], 'locale.generated': ['name'], 'locale.systemSet': ['name'], 'lang.installed': ['count', 'lang'], 'lang.noDebianPackages': ['lang'] };
const admin = readFileSync(path.join(root, 'server/src/admin.c'), 'utf8');
for (const k of Object.keys(KEYS)) assert.ok(admin.includes(`admin_ok("${k}"`), `admin.c answers ${k}`);
const dirs = readdirSync(path.join(root, 'assets/locales')).filter((d) => existsSync(path.join(root, 'assets/locales', d, 'status.json')));
assert.ok(dirs.length >= 35, `${dirs.length} languages`);
const en = JSON.parse(readFileSync(path.join(root, 'assets/locales/en/status.json'), 'utf8'));
let n = 0;
for (const d of dirs) {
  const st = JSON.parse(readFileSync(path.join(root, 'assets/locales', d, 'status.json'), 'utf8'));
  for (const [k, params] of Object.entries(KEYS)) {
    // a string, or plural forms ({ one, other, … }: each a string)
    const forms = typeof st[k] === 'string' ? [st[k]] : st[k] && typeof st[k] === 'object' ? Object.values(st[k]) : [];
    assert.ok(forms.length && forms.every((f) => typeof f === 'string'), `${d}: ${k}`);
    for (const p of params) assert.ok(forms.some((f) => f.includes(`{${p}}`)) && (p === 'count' || forms.every((f) => f.includes(`{${p}}`))), `${d}: ${k} keeps {${p}}`);
    n++;
  }
  // translated, not the English line copied (Filipino uses the English words for "time zone")
  if (d !== 'en' && d !== 'fil') assert.notEqual(st['tz.set'], en['tz.set'], `${d}: tz.set translated`);
}
console.log(`settings-region-status-test: ${dirs.length} languages, ${n} keys ok`);
