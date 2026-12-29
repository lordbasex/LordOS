// mac_models_test.mjs — docs/MAC-SUPPORT.md and docs/MAC-INTEL.md say the same about each Intel Mac: both are up to date with
// docs/mac-intel/models.json (tools/mac-models.mjs), the 115 models are in each page once, the numbers on the pages are the
// ones the tables give, and the lists the drivers use are the ones the tables name.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { build, familyOf, floorOf, statusOf, statusText, cpuText, memoryText, isT2, triedText, FAMILIES, FLOOR } from '../../tools/mac-models.mjs';

const root = path.join(path.dirname(fileURLToPath(import.meta.url)), '../..');
const read = (p) => fs.readFileSync(path.join(root, p), 'utf8');
let good = 0, bad = 0;
const ok = (what, v, more = '') => { if (v) good++; else { bad++; console.log(`✗ ${what} ${more}`); } };
const eq = (what, a, b) => ok(what, JSON.stringify(a) === JSON.stringify(b), `${JSON.stringify(a)} ≠ ${JSON.stringify(b)}`);

const b = build();
const intel = read('docs/MAC-INTEL.md'), support = read('docs/MAC-SUPPORT.md');
eq('MAC-INTEL.md is up to date (node tools/mac-models.mjs)', b.old.tech === b.techText, true);
eq('MAC-SUPPORT.md is up to date (node tools/mac-models.mjs)', b.old.support === b.supportText, true);

// every model once, in the data and in both pages
const ids = b.models.map((m) => m.id);
eq('115 models', [ids.length, new Set(ids).size], [115, 115]);
eq('MAC-INTEL.md has the same models, once', b.rows.map((r) => r.id).sort(), [...ids].sort());
const rowIds = [...support.matchAll(/^\| [^|]+ \| `([A-Za-z]+\d+,\d+)` \|/gm)].map((m) => m[1]);
eq('MAC-SUPPORT.md has the same models, once', [...rowIds].sort(), [...ids].sort());
eq('names are not repeated', new Set(b.models.map((m) => m.name)).size, 115);
for (const m of b.models) {
  const f = familyOf(m.id);
  ok(`${m.id}: its family and its name agree`, FAMILIES.includes(f) && (m.name === f || m.name.startsWith(`${f} `)), m.name);
  ok(`${m.id}: processors and memory make sense`, m.processors.every(([c, t]) => c >= 2 && (t === c || t === 2 * c)) && m.memory[0] <= m.memory[1] && (!m.apple || m.apple < m.memory[1]));
}

// a T2 model is never among the ones that can be tried, and a model below the floor is only in its own list
const part = (from, to) => support.slice(support.indexOf(from), support.indexOf(to));
const listed = part('\n## Supported Macs', '\n## Below the minimum'), low = part('\n## Below the minimum', '\n## Not supported');
for (const m of b.models) {
  const t = b.tech.get(m.id), row = support.split('\n').find((l) => l.startsWith(`| ${m.name} | \`${m.id}\` |`));
  if (isT2(t)) ok(`${m.id}: T2, planned`, row.includes('**Planned (T2).** Not usable yet') && !/Ready|Needs/.test(row));
  ok(`${m.id}: in the list of its side of the minimum`, (floorOf(m) === 'yes' ? listed : low).includes(`\`${m.id}\` |`));
  eq(`${m.id}: MAC-INTEL.md marks it below the minimum`, /\*\*below the minimum\*\*/.test(t.chip), floorOf(m) !== 'yes');
  eq(`${m.id}: the page says who reported it`, /\*\*Reported/.test(row), t.tried !== 'No');
  if (t.tried !== 'No') ok(`${m.id}: with a link to each issue`, (triedText(t).match(/\]\(https:\/\/github\.com\/lordbasex\/LordOS\/issues\/\d+\)/g) || []).length >= 1);
}

// the numbers written by hand in MAC-INTEL.md
const c = b.counts;
for (const [what, n] of [['Tried by us on a real one', 0], ['Reported by a user to work', c.works], ['Reported by a user not to start', c.fails], ['Should work in whole or in part, or is planned; not tried', c.untried]])
  ok(`MAC-INTEL.md, "${what}"`, intel.includes(`| ${what} | **${n}**`), String(n));
ok('MAC-INTEL.md says how many reach the minimum', intel.includes(`**${c.floor} of the 115** reach it, ${c.planned} of them with a T2 chip, and ${c.below} don't`), JSON.stringify(c));
const col = (t) => (isT2(t) ? 4 : /32-bit EFI/.test(t.chip) ? 3 : t.packages.length ? 1 : statusOf(t) === 'hand' ? 2 : 0);
const years = {};
for (const t of b.rows) { const y = (years[t.year] = years[t.year] || [0, 0, 0, 0, 0]); y[col(t)]++; }
const sum = Object.values(years).reduce((a, y) => a.map((v, i) => v + y[i]), [0, 0, 0, 0, 0]);
const n = (v) => (v ? String(v) : '—');
for (const [y, v] of Object.entries(years)) ok(`summary of ${y}`, intel.includes(`| ${y} | ${v.reduce((a, x) => a + x)} | ${v.map(n).join(' | ')} |`), v.join(' '));
ok('summary, all', intel.includes(`| **All** | **115** | ${sum.map((v) => `**${v}**`).join(' | ')} |`), sum.join(' '));

// the models that the drivers' own lists name are the ones whose row asks for that package
// (a udev rule: names separated by |, each with [123] or [1-5] in it)
const listOf = (file) => {
  const res = [...read(file).matchAll(/product_name\}=="([^"]*)"/g)].flatMap((m) => m[1].split('|')).map((g) => new RegExp(`^${g}$`));
  return ids.filter((id) => res.some((x) => x.test(id)));
};
const asks = (re) => b.rows.filter((t) => t.packages.some((p) => re.test(p))).map((t) => t.id).sort();
for (const [name, dir, re] of [['camera', 'camera', /^camera/], ['Bluetooth', 'bluetooth', /^Bluetooth$/], ['Touch Bar', 'touchbar', /^Touch Bar$/], ['sound', 'audio', /^sound$/], ['12-inch sound', 'audio12', /^sound, 12-inch$/]]) {
  const f = fs.existsSync(path.join(root, 'drivers/mac', dir)) && fs.readdirSync(path.join(root, 'drivers/mac', dir)).find((x) => x.endsWith('.rules'));
  if (!f) { ok(`drivers/mac/${dir} has its list`, false); continue; }
  eq(`${name}: the driver's list and the tables`, asks(re), listOf(`drivers/mac/${dir}/${f}`).sort());
}

eq("Wi-Fi: the Store's list and the tables", asks(/^Broadcom Wi-Fi$/), JSON.parse(read('assets/store/mac-wifi.json')).chips.flatMap((x) => x.models).sort());

// the pure parts
const M = (processors, memory, more) => ({ id: 'iMac1,1', processors, memory, ...more });
eq('the floor', [floorOf(M([[2, 4]], [2, 4])), floorOf(M([[2, 2]], [2, 8])), floorOf(M([[2, 2]], [1, 3])), floorOf(M([[4, 4]], [2, 2])), floorOf(M([[2, 2], [4, 4]], [4, 8]))], ['yes', 'processor', 'both', 'memory', 'yes']);
eq('in words', [cpuText(M([[2, 4]], [])), cpuText(M([[4, 4], [4, 8]], [])), cpuText(M([[4, 4], [6, 6], [6, 12]], []))], ['2 cores, 4 threads', '4 cores, 4 or 8 threads', '4 or 6 cores, 4 to 12 threads']);
eq('memory', [memoryText(M([], [0.5, 3])), memoryText(M([], [8, 8])), memoryText(M([], [4, 16], { apple: 8 }))], ['512 MB / 3 GB', '8 GB', '4 / 16 GB (Apple says 8)']);
eq('status', [statusText({ chip: 'x', wifi: 'y', packages: [] }), statusText({ chip: 'x; **T2**', wifi: '**by hand**', packages: ['sound'] }), statusText({ chip: 'x', wifi: '**by hand**', packages: ['sound'] })],
  ['Ready to try', '**Planned (T2).** Not usable yet', 'Needs steps by hand: Wi-Fi. Needs one extra package: sound']);
eq('what LordOS asks for', FLOOR, { threads: 4, memory: 4 });

console.log(`mac_models: ${good} ok, ${bad} fail`);
process.exit(bad ? 1 : 0);
