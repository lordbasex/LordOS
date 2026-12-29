// hwreport_test.mjs — community hardware reports (0.8.7, docs/BENCHMARK.md "0.8.7 — Community hardware reports"):
// the schema with good and bad reports, the report System Information builds (apps/sysinfo/share.js: only the
// schema's fields, the summary and the issue link, the page), the workflow's checks (tools/hwreport/lib.mjs:
// attachment links, the download's limits with a fake fetch, parsing limits, privacy, plausibility, labels, the
// comment), the catalogue and its snapshot (tools/hwreport/catalog.mjs) and the Compatibility panel's community
// data (apps/sysinfo/community.js). Run by tests/run_suites.sh (needs node).
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { validate } from '../../tools/hwreport/jsonschema.mjs';
import { questionsFor, seenSection, QUESTIONS } from '../../apps/sysinfo/answers.js';
import { pick, buildShareReport, summaryRows, summaryText, issueTitle, issueUrl, shareFileNames, sharePage, reportKind, gpuVendor, cpuVendor, TITLE_MAX } from '../../apps/sysinfo/share.js';
import { deviceKeys, communityFor, communitySummary } from '../../apps/sysinfo/community.js';
import { compatibility } from '../../apps/sysinfo/model.js';
import { embeddedReport, findAttachments, allowedUrl, fetchAttachment, parseLimited, privacyScan, plausibility, checkReport, labelsFor, commentBody, code, formVersion, MARKER, ALL_LABELS } from '../../tools/hwreport/lib.mjs';
import { readReports, buildSnapshot, snapshotText, buildModel, renderSections, toolkitsHtml, toolkitSummary, boardLabel, plainName, SNAPSHOT_FILE, REPORTS_DIR } from '../../tools/hwreport/catalog.mjs';
import { toolkitSection, toolkitLabels, toolkitRows, isFresh, isAudit, TOOLKIT_COMBOS, SHARED_CHECKS, TOOLKIT_LABELS, FRESH_MS } from '../../apps/sysinfo/toolkits.js';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const schema = JSON.parse(fs.readFileSync(path.join(ROOT, 'apps/sysinfo/hwreport.schema.json'), 'utf8'));
const readJson = (p) => JSON.parse(fs.readFileSync(path.join(ROOT, p), 'utf8'));
const clone = (x) => JSON.parse(JSON.stringify(x));

let n = 0, bad = 0;
const eq = (what, got, want) => {
  n++;
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g !== w) { bad++; console.log(`✗ ${what}\n    got  ${g}\n    want ${w}`); }
};
const ok = (what, cond) => eq(what, !!cond, true);
const throws = async (what, f, re) => {
  n++;
  try { await f(); bad++; console.log(`✗ ${what}: did not throw`); } catch (e) { if (re && !re.test(e.message)) { bad++; console.log(`✗ ${what}: ${e.message}`); } }
};
const valid = (r) => validate(schema, r).length === 0;

const laptop = readJson('tools/hwreport/test/good-laptop-live.json');
const vm = readJson('web/content/hardware/reports/reference-vm116.json');
const pi = readJson('web/content/hardware/reports/reference-pi5-16gb.json');

// ---- the schema ----
ok('the laptop report is valid', valid(laptop));
ok('the VM 116 reference is valid', valid(vm));
ok('the Pi 5 reference is valid', valid(pi));
const variant = (f) => { const r = clone(laptop); f(r); return r; };
const badCases = {
  'a serial number field': (r) => { r.system.machine.serial = 'PF2ABCDE'; },
  'a host name field': (r) => { r.hostname = 'alice-laptop'; },
  'a MAC field on a network': (r) => { r.system.network[0].mac = '3c:22:fb:12:34:56'; },
  'a disk name (sda) is not a field': (r) => { r.system.storage[0].name = 'nvme0n1'; },
  'the render node path': (r) => { r.system.session.renderNode = '/dev/dri/renderD128'; },
  'the bench timestamp': (r) => { r.bench.at = 1795000000; },
  'wrong format': (r) => { r.format = 'something'; },
  'version 2': (r) => { r.version = 2; },
  'no system': (r) => { delete r.system; },
  'a control character': (r) => { r.system.cpu.model = 'Core\u0007'; },
  'a too long text': (r) => { r.system.cpu.model = 'x'.repeat(129); },
  'an unknown compatibility row': (r) => { r.compatibility.push({ id: 'toaster', state: 'works' }); },
  'a bad state': (r) => { r.compatibility[0].state = 'great'; },
  'a string count': (r) => { r.system.cpu.threads = '12'; },
  'a fractional count': (r) => { r.system.cpu.threads = 1.5; },
  'a bad result name': (r) => { r.bench.results['../../x'] = { value: 1 }; },
  'a result without value': (r) => { r.bench.results['cpu.js.1'] = { unit: 'runs/s' }; },
  'a bad version': (r) => { r.lordos = '0.8.7; rm -rf /'; },
  'a bad date': (r) => { r.createdAt = 'yesterday'; },
  'too many PCI devices': (r) => { r.system.pci = Array.from({ length: 129 }, () => r.system.pci[0]); },
  'a kernel option that is not CONFIG_': (r) => { r.system.software.kernelConfig.HOME = 'y'; },
  'live as a string': (r) => { r.live = 'yes'; },
  'a device name as the boot medium': (r) => { r.system.software.bootMedium = 'sdb'; },
  'a mount point as the boot medium': (r) => { r.system.software.bootMedium = '/run/live/medium'; },
  'a boot link speed as text': (r) => { r.system.software.bootLinkMbps = '5000'; },
  'a zero boot link speed': (r) => { r.system.software.bootLinkMbps = 0; },
  'toram as a string': (r) => { r.system.software.bootToRam = 'yes'; },
};
for (const [name, f] of Object.entries(badCases)) ok(`invalid: ${name}`, !valid(variant(f)));
await throws('the validator refuses keywords it does not implement', () => validate({ type: 'string', format: 'email' }, 'x'), /unsupported/);
await throws('only local $refs', () => validate({ $ref: 'https://example.com/s.json' }, 1), /\$ref/);

// ---- the report System Information builds (share.js) ----
const raw = {
  schema: 1, date: '2026-10-28', hostname: 'alice-laptop',
  machine: { vendor: 'LENOVO', product: '21CB', chassis: 'laptop', firmware: 'uefi', secureBoot: false, virtualization: '', serial: 'PF2ABCDE' },
  cpu: { model: 'Intel Core i5', vendor: 'GenuineIntel', arch: 'x86_64', threads: 12, flags: 'sse4_2 avx', microcode: '0x430' },
  memory: { totalKB: 16073328, swapKB: 0, zram: [] },
  gpus: [{ card: 'card1', bus: 'pci', vendorId: '8086', deviceId: '46a8', vendor: 'Intel', device: 'Iris Xe', driver: 'i915', bootVga: true, renderNode: true, connectors: 4, connected: 1 }],
  network: [{ kind: 'wifi', driver: 'iwlwifi', up: true, speedMbps: null, mac: '3c:22:fb:12:34:56', ssid: 'HomeNet' }],
  storage: [{ name: 'nvme0n1', model: 'SSD', bytes: 512e9, rotational: false, removable: false, transport: 'nvme', link: '', serial: 'S64' }],
  software: { kernel: '6.12.57', lordos: '0.8.7-beta', landlockAbi: 6, bpfLsm: true, cgroup2: true, live: false, home: '/home/alice', bootMedium: 'internal', bootLinkMbps: null, bootToRam: false, bootDevice: 'nvme0n1p2' },
  session: { composition: 'gpu', gpuInit: 'on', renderer: 'Mesa Intel', renderNode: '/dev/dri/renderD128', dmabuf: true, scanouts: 1, fixture: false },
};
const bench = { lordbench: 1, mode: 'quick', at: 1, status: 'done', lordos: '0.8.7-beta', live: true, results: { 'cpu.js.1': { value: 50, unit: 'runs/s', extra: 1 } }, secret: 'x' };
const built = buildShareReport({ report: raw, bench, compat: compatibility(raw), schema, date: '2026-10-28' });
ok('the built report is valid', valid(built));
const text = JSON.stringify(built);
for (const s of ['alice', 'PF2ABCDE', '3c:22', 'HomeNet', 'renderD128', 'nvme0n1', 'S64', '0x430', 'sse4_2', '"at"', 'secret', 'fixture', '"extra"'])
  ok(`the built report leaves out ${s}`, !text.includes(s));
eq('format, version, source', [built.format, built.version, built.source, built.createdAt, built.lordos], ['lordos-hwreport', 1, 'community', '2026-10-28', '0.8.7-beta']);
eq('the bench keeps only listed fields', built.bench.results['cpu.js.1'], { value: 50, unit: 'runs/s' });
ok('live from LordBench\'s flag', built.live === true);
eq('a bench of another version is left out', buildShareReport({ report: raw, bench: { ...bench, lordos: '0.8.6-beta' }, compat: [], schema, date: '2026-10-28' }).bench, null);
{ // the parts of a Mac (0.8.10.6): shared as counts, yes or no and a closed list; an older report has none and is still valid
  const parts = { cameras: 1, touchpad: true, keyboardLight: true, touchBar: false, wakes: 2, packages: ['lordos-mac-audio', 'secret-package'], name: 'SECRET' };
  const mac = { ...raw, machine: { ...raw.machine, efiBits: 32 }, parts };
  const rep = buildShareReport({ report: mac, compat: compatibility(mac), schema, date: '2026-12-29' });
  eq('parts: only what the schema lists', rep.system.parts, { cameras: 1, touchpad: true, keyboardLight: true, touchBar: false, wakes: 2, packages: ['lordos-mac-audio'] });
  eq('parts: the EFI', [rep.system.machine.efiBits, 'efiBits' in (built.system.machine || {})], [32, false]);
  eq('parts: the rows', rep.compatibility.slice(-4).map((c) => [c.id, c.state, c.note]), [['camera', 'works', null], ['touchpad', 'works', null], ['keyboardLight', 'works', null], ['touchBar', 'no', 'noDriver']]);
  eq('parts: the checker takes it', checkReport(rep, schema, { today: '2026-12-30' }).errors, []);
  ok('parts: a report without them has no such rows', !built.compatibility.some((c) => ['camera', 'touchpad', 'keyboardLight', 'touchBar'].includes(c.id)));
}
{ // the person's answers (answers.js, 0.8.10.6): only for parts the computer has or may have, apart from what was detected
  const ids = (r) => questionsFor(r, compatibility(r)).map((q) => q.id).join();
  const hints = (r) => Object.fromEntries(questionsFor(r, compatibility(r)).map((q) => [q.id, q.hint]));
  const none = { cameras: 0, touchpad: false, keyboardLight: false, wakes: 0, packages: [] };
  const m = (chassis, more = {}) => ({ machine: { chassis, firmware: 'uefi', virtualization: '', ...more.machine }, audio: more.audio || [], pci: more.pci || [], parts: { ...none, ...more.parts } });
  eq('questions: a desktop with sound', ids(m('desktop', { audio: ['HDA'] })), 'speakers,headphones,microphone,wake');
  eq('questions: a desktop without sound', ids(m('desktop')), 'wake');
  eq('questions: a sound card without a driver', hints(m('desktop', { pci: [{ class: '040300', driver: '' }] })).speakers, 'noDriver');
  eq('questions: a laptop may have more than was found', hints(m('laptop', { audio: ['HDA'] })), { speakers: null, headphones: null, microphone: null, camera: 'notDetected', keyboardLight: 'notDetected', wake: null });
  eq('questions: every part there', hints(m('laptop', { audio: ['HDA'], parts: { cameras: 1, keyboardLight: true, touchBar: false, wakes: 2 } })),
    { speakers: null, headphones: null, microphone: null, camera: null, keyboardLight: null, touchBar: 'noDriver', wake: { wakes: 2 } });
  eq('questions: a virtual machine has no sleep nor laptop parts', ids(m('laptop', { audio: ['x'], machine: { virtualization: 'kvm' } })), 'speakers,headphones,microphone');
  eq('questions: a board', ids(m('', { audio: ['x'], machine: { firmware: 'dt' } })), 'speakers,headphones,microphone');
  ok('questions: an empty report asks without failing', Array.isArray(questionsFor(null)) && Array.isArray(questionsFor({})));
  const asked = [{ id: 'speakers' }, { id: 'camera' }, { id: 'wake' }];
  eq('answers: only yes and no, only what was asked', seenSection({ speakers: 'yes', camera: 'no', wake: 'untried', touchBar: 'yes', other: 'yes' }, asked), { speakers: 'yes', camera: 'no' });
  eq('answers: none is null', [seenSection({}, asked), seenSection(null), seenSection({ wake: 'untried' }), seenSection(Object.create({ wake: 'yes' }))], [null, null, null, null]);
  const base = { report: raw, bench, compat: compatibility(raw), schema, date: '2026-10-28' };
  const rep = buildShareReport({ ...base, seen: { speakers: 'yes', camera: 'no', wake: 'untried' } });
  eq('answers: in a key of their own', rep.seenByPerson, { speakers: 'yes', camera: 'no' });
  eq('answers: what was detected is untouched', rep.compatibility, built.compatibility);
  ok('answers: skipped, the report is the one of before', !('seenByPerson' in built) && JSON.stringify(buildShareReport({ ...base, seen: null })) === JSON.stringify(built) && JSON.stringify(buildShareReport({ ...base, seen: {} })) === JSON.stringify(built));
  const day = { today: '2026-10-29' };
  eq('checker: with answers, without, and null', [rep, built, { ...built, seenByPerson: null }].map((r) => checkReport(r, schema, day).errors.length), [0, 0, 0]);
  eq('checker: anything else is refused', [{ speakers: 'untried' }, { speakers: true }, { toaster: 'yes' }, 'yes', ['yes']].map((s) => checkReport({ ...built, seenByPerson: s }, schema, day).status), Array(5).fill('invalid'));
  eq('checker: the labels don\'t depend on them', checkReport(rep, schema, day).labels, checkReport(built, schema, day).labels);
  ok('the comment says who says so', commentBody(checkReport(rep, schema, day)).includes('| Seen by the person | `speakers: yes` `camera: no` |') && !commentBody(checkReport(built, schema, day)).includes('Seen by'));
  ok('the summary too', summaryText(rep).includes('seen by the person: speakers=yes camera=no') && !summaryText(built).includes('seen by'));
  const all = Object.fromEntries(QUESTIONS.map((q) => [q, 'yes']));
  ok('every answer fits in the summary\'s line', !summaryText(buildShareReport({ ...base, seen: all })).includes('…') && summaryText(buildShareReport({ ...base, seen: all })).includes('wake=yes'));
  { // a laptop with every row and every answer: nothing of the summary is cut, and the link stays short
    const full = buildShareReport({ ...base, seen: all, compat: compatibility({ ...raw, audio: ['x'], parts: { cameras: 1, touchpad: true, keyboardLight: true, touchBar: false, wakes: 1, packages: [] } }) });
    ok('the summary is whole with every row and answer', summaryText(full).includes('touchBar=no') && summaryText(full).includes('wake=yes') && !summaryText(full).includes('…') && issueUrl(full).length < 2000, `${summaryText(full).length} ${issueUrl(full).length}`);
  }
  const pg = (seen) => sharePage({ text: { seenHead: 'What you saw' }, rows: [], seen, url: 'https://x', jsonName: 'r.json' });
  ok('the page has them in a card of their own', pg([['Sound?', '<b>']]).includes('What you saw') && pg([['Sound?', '<b>']]).includes('<td>&lt;b&gt;</td>') && !pg([]).includes('What you saw'));
}
ok('live from the report', buildShareReport({ report: { ...raw, software: { ...raw.software, live: true } }, compat: [], schema, date: '2026-10-28' }).live);
ok('not live', !buildShareReport({ report: raw, compat: [], schema, date: '2026-10-28' }).live);
eq('the boot medium is shared as a class', [built.system.software.bootMedium, built.system.software.bootLinkMbps, built.system.software.bootToRam, 'bootDevice' in built.system.software], ['internal', null, false, false]);
eq('pick drops a boot medium outside the list', pick({ bootMedium: 'mmcblk0', bootLinkMbps: 480 }, schema.$defs.system.properties.software, schema), { bootLinkMbps: 480 });
eq('pick cuts long text and drops a bad enum', pick({ chassis: 'spaceship', model: 'y'.repeat(200) }, schema.$defs.system.properties.machine, schema), { model: 'y'.repeat(128) });
eq('pick drops a value with control characters', pick({ model: 'a\u0001b' }, schema.$defs.system.properties.cpu, schema), {});
eq('pick caps arrays', pick(Array(40).fill({ kind: 'ethernet' }), schema.$defs.system.properties.network, schema).length, 32);
eq('kind, vendors', [reportKind(laptop), gpuVendor(laptop), cpuVendor(laptop)], ['laptop', 'intel', 'intel']);
eq('kind and vendors of the references', [reportKind(vm), gpuVendor(vm), cpuVendor(vm), reportKind(pi), gpuVendor(pi), cpuVendor(pi)], ['vm', 'virtual', 'intel', 'board', 'broadcom', 'arm']);
const rows = Object.fromEntries(summaryRows(laptop));
eq('summary rows', [rows.machine, rows.kind, rows.lordos, rows.live, rows.memory, rows.boot], ['LENOVO 21CB', 'laptop', '0.8.7-beta', 'yes', '15 GB', 'usb, 5000 Mbps']);
eq('boot row with the copy to memory', Object.fromEntries(summaryRows(variant((r) => { r.system.software.bootToRam = true; delete r.system.software.bootLinkMbps; }))).boot, 'usb, toram');
ok('no boot row when unknown', !summaryRows(variant((r) => { r.system.software.bootMedium = ''; r.system.software.bootLinkMbps = null; })).some(([k]) => k === 'boot'));
ok('the summary carries the boot class', summaryText(laptop).includes('boot: usb, 5000 Mbps'));
ok('the title says live', issueTitle(laptop).endsWith(', live)') && issueTitle(laptop).length <= TITLE_MAX);
ok('a long machine name keeps the title short', issueTitle({ ...laptop, system: { ...laptop.system, machine: { vendor: 'V'.repeat(80), product: 'P'.repeat(80) } } }).length <= TITLE_MAX);
const url = new URL(issueUrl(laptop));
eq('the link goes to the template', [url.origin + url.pathname, url.searchParams.get('template'), url.searchParams.get('lordos')], ['https://github.com/lordbasex/LordOS/issues/new', 'hardware-report.yml', '0.8.7-beta']);
eq('only the title, version and summary travel in the link', [...url.searchParams.keys()], ['template', 'title', 'lordos', 'summary']);
ok('the summary is short', url.searchParams.get('summary').length <= 600 && issueUrl(laptop).length < 2000);
ok('the summary has no report-only detail', !/i915.*46a8|totalKB|kernelConfig|results/.test(summaryText(laptop)));
const taken = new Set(['lordos-hwreport-2026-10-28.json', 'lordos-hwreport-2026-10-28-2.html']);
eq('file names skip taken ones', shareFileNames('2026-10-28', (f) => taken.has(f)), { json: 'lordos-hwreport-2026-10-28-3.json', html: 'lordos-hwreport-2026-10-28-3.html' });
eq('file names with a bad date', shareFileNames('../x', () => false).json, 'lordos-hwreport-today.json');
const page = sharePage({ text: { title: 'Share <b>', step2: 'Attach {file}', open: 'Open the form' }, rows: [['Machine', '<script>alert(1)</script>']], url: 'https://github.com/x?a=1&b="2"', jsonName: 'r.json', lang: 'ar', rtl: true });
ok('the page escapes everything', !page.includes('<script>alert') && page.includes('&lt;script&gt;') && page.includes('Share &lt;b&gt;') && page.includes('a=1&amp;b=&quot;2&quot;'));
ok('the page is right to left for Arabic', page.includes('<html lang="ar" dir="rtl">'));
ok('the page runs nothing and loads nothing', !/<script|src=|@import|url\(/i.test(page) && page.includes("default-src 'none'"));
ok('the page names the file', page.includes('Attach r.json'));
// issue #171: the page carries the report, so attaching the page works too; a "</script>" inside can't close the block
{
  const json = JSON.stringify({ a: '</script><script>alert(1)</script>', b: 1 });
  const p2 = sharePage({ text: {}, rows: [], url: 'https://x', jsonName: 'r.json', json });
  const inner = embeddedReport(p2);
  eq('the page carries the report, read back unchanged', JSON.parse(inner), JSON.parse(json));
  ok('only the data block, nothing that runs', !/<script(?! type="application\/json" id="lordos-hwreport")/i.test(p2) && (p2.match(/<\/script>/g) || []).length === 1);
  eq('a page without one, or with two: no report', [embeddedReport('<html></html>'), embeddedReport(p2 + p2)], [null, null]);
}

// ---- the workflow's checks (lib.mjs) ----
const body = `Summary\n\n[lordos-hwreport-2026-10-28.json](https://github.com/user-attachments/files/123456/lordos-hwreport-2026-10-28.json)\n
https://github.com/lordbasex/LordOS/files/77/old.json and https://github.com/someone/else/files/88/evil.json
https://evil.example/user-attachments/files/1/x.json https://github.com/user-attachments/files/9/x.json.exe javascript:alert(1)`;
eq('attachment links: GitHub\'s, this repository only, .json or .html only', findAttachments(body, 'lordbasex/LordOS'),
  ['https://github.com/user-attachments/files/123456/lordos-hwreport-2026-10-28.json', 'https://github.com/lordbasex/LordOS/files/77/old.json']);
eq('the page is accepted too, the .json first', findAttachments('https://github.com/user-attachments/files/1/r.html https://github.com/user-attachments/files/2/r.json', 'a/b'),
  ['https://github.com/user-attachments/files/2/r.json', 'https://github.com/user-attachments/files/1/r.html']);
eq('at most three', findAttachments(Array.from({ length: 6 }, (_, i) => `https://github.com/user-attachments/files/${i}/a.json`).join(' '), 'a/b').length, 3);
eq('a bad repository name matches only user-attachments', findAttachments('https://github.com/x/y/files/1/a.json', '../x'), []);
eq('allowed hosts', ['https://github.com/user-attachments/files/1/a.json', 'https://objects.githubusercontent.com/x', 'https://github-production-user-asset-6210df.s3.amazonaws.com/x',
  'http://github.com/x', 'https://evil.com/x', 'https://github.com.evil.com/x', 'https://user:pw@github.com/x', 'https://github.com:8443/x', 'https://s3.amazonaws.com/x'].map(allowedUrl),
[true, true, true, false, false, false, false, false, false]);

// a fake fetch: routes → { status, headers, body }
const fake = (routes, seen = []) => async (u, opts) => {
  seen.push({ u, opts });
  const r = routes[u];
  if (!r) throw new Error(`unexpected ${u}`);
  const bytes = typeof r.body === 'string' ? new TextEncoder().encode(r.body) : r.body || new Uint8Array();
  return {
    status: r.status || 200, headers: { get: (k) => (r.headers || {})[k.toLowerCase()] ?? null },
    body: { getReader() { let done = false; return { read: async () => (done ? { done: true } : ((done = true), { done: false, value: bytes })), cancel: async () => {} }; } },
  };
};
const A = 'https://github.com/user-attachments/files/1/a.json', S3 = 'https://github-production-user-asset-6210df.s3.amazonaws.com/a?sig=1';
const seen = [];
eq('downloads through GitHub\'s redirect', await fetchAttachment(A, { fetchImpl: fake({ [A]: { status: 302, headers: { location: S3 } }, [S3]: { body: '{"a":1}' } }, seen) }), '{"a":1}');
ok('without credentials and without following redirects blindly', seen.every((s) => s.opts.redirect === 'manual' && s.opts.credentials === 'omit' && !s.opts.headers.authorization));
await throws('a redirect elsewhere is refused', () => fetchAttachment(A, { fetchImpl: fake({ [A]: { status: 302, headers: { location: 'https://evil.example/x' } } }) }), /hosts/);
await throws('a redirect to http is refused', () => fetchAttachment(A, { fetchImpl: fake({ [A]: { status: 302, headers: { location: 'http://objects.githubusercontent.com/x' } } }) }), /hosts/);
await throws('too many redirects', () => fetchAttachment(A, { fetchImpl: fake({ [A]: { status: 302, headers: { location: A } } }) }), /redirects/);
await throws('a large Content-Length', () => fetchAttachment(A, { fetchImpl: fake({ [A]: { headers: { 'content-length': String(10 * 1024 * 1024) }, body: '{}' } }) }), /larger/);
await throws('a large body without Content-Length', () => fetchAttachment(A, { maxBytes: 100, fetchImpl: fake({ [A]: { body: 'x'.repeat(101) } }) }), /larger/);
await throws('not UTF-8', () => fetchAttachment(A, { fetchImpl: fake({ [A]: { body: new Uint8Array([0x7b, 0xff, 0x7d]) } }) }));
await throws('a 404', () => fetchAttachment(A, { fetchImpl: fake({ [A]: { status: 404 } }) }), /404/);
await throws('a URL that is not an attachment', () => fetchAttachment('https://evil.example/a.json', { fetchImpl: fake({}) }), /hosts/);

eq('parse: a report', parseLimited('﻿{"a":[1,2]}'), { a: [1, 2] });
await throws('parse: too deep', () => parseLimited('['.repeat(20) + ']'.repeat(20)), /deep/);
await throws('parse: too many values', () => parseLimited(JSON.stringify(Array(50000).fill(1))), /values/);
await throws('parse: __proto__', () => parseLimited('{"__proto__":{"x":1}}'), /not allowed/);
await throws('parse: not JSON (never evaluated)', () => parseLimited('({a:1})'));

eq('privacy: nothing in the good reports', [privacyScan(laptop), privacyScan(vm), privacyScan(pi)], [[], [], []]);
eq('privacy: what it finds', privacyScan({ a: 'eth 3c:22:fb:12:34:56', b: 'at 192.168.1.20', c: '4c4c4544-0042-3510-8051-b4c04f4e3732', d: 'me@example.org', e: 'saved in /home/alice/x', lordos: '0.8.4.1-beta', kernel: '10.0.0.1' }).map((x) => x.kind),
  ['mac', 'ipv4', 'uuid', 'email', 'path']);

eq('plausible: the laptop', plausibility(laptop, { today: '2026-10-29' }), []);
const silly = variant((r) => { r.bench.results['cpu.sha256.n'].value = 9e9; r.bench.results['mem.copy'].value = 5000; r.bench.results['gpu.scene'].value = 1e5; r.bench.results['cpu.matmul.n'].value = -1; r.system.memory.totalKB = 1000; });
eq('implausible numbers', plausibility(silly, { today: '2026-10-29' }).map((f) => f.id), ['memory-size', 'beyond-ceiling', 'not-positive', 'beyond-ceiling', 'far-above-references']);
eq('mismatches', plausibility(variant((r) => { r.bench.lordos = '0.8.6-beta'; r.bench.arch = 'aarch64'; r.bench.cpus = 4; r.live = false; r.createdAt = '2027-01-01'; }), { today: '2026-10-29' }).map((f) => f.id),
  ['date-future', 'bench-version', 'live-mismatch', 'arch-mismatch', 'cpu-mismatch']);

const today = { today: '2026-10-29' };
eq('check: valid', checkReport(laptop, schema, today).status, 'valid');
eq('check: labels from fixed lists', checkReport(laptop, schema, today).labels, ['hardware-report', 'report:valid', 'kind:laptop', 'gpu:intel', 'cpu:intel', 'live', 'boot:usb']);
eq('no boot label when unknown', labelsFor('valid', variant((r) => { r.system.software.bootMedium = ''; })).includes('boot:'), false);
eq('boot plausibility', plausibility(variant((r) => { r.live = false; r.bench.live = false; r.desktop = null; r.system.software.live = false; r.system.software.bootToRam = true; r.system.software.bootMedium = 'sd'; }), { today: '2026-10-29' }).map((f) => f.id),
  ['boot-mismatch', 'boot-mismatch']);
ok('the comment names the boot medium', commentBody(checkReport(laptop, schema, today)).includes('started from `usb`'));
eq('check: implausible → a person looks', checkReport(silly, schema, today).status, 'check');
eq('check: an extra field → invalid', checkReport(variant(badCases['a serial number field']), schema, today).status, 'invalid');
eq('check: a MAC in an allowed text → invalid', checkReport(variant((r) => { r.system.cpu.model = 'cpu 3c:22:fb:12:34:56'; }), schema, today).status, 'invalid');
eq('check: a reference can\'t come from an issue', checkReport(vm, schema, today).errors.map((e) => e.path), ['/source']);
eq('labels for an invalid report', labelsFor('invalid', null), ['hardware-report', 'report:invalid']);
{ // the steps that create the labels (docs/RELEASING.md) name exactly the labels the workflow sets
  const doc = fs.readFileSync(path.join(ROOT, 'docs/RELEASING.md'), 'utf8');
  const block = /<!-- hardware labels -->\n```sh\n([\s\S]*?)```/.exec(doc)?.[1] || '';
  const words = new Set(block.split(/[\s;]+/));
  eq('every label is in the steps', ALL_LABELS.filter((l) => !words.has(l)), []);
  eq('no extra label in the steps', [...words].filter((w) => w.includes(':') && !ALL_LABELS.includes(w)), []);
  eq('42 labels', ALL_LABELS.length, 42);
}
const evil = variant((r) => { r.system.machine.vendor = '@everyone `x` [link](https://evil)'; r.system.machine.product = 'A B'; });
const cm = commentBody(checkReport(evil, schema, today), { fileName: 'a`b.json' });
ok('the comment starts with its marker', cm.startsWith(MARKER));
ok('report text only inside code spans', cm.includes('`@everyone  x  [link](https://evil) A B`') && !/(^|[^`])@everyone/.test(cm.replace(/`[^`]*`/g, '')));
ok('the file name loses its backtick', cm.includes('`a b.json`'));
eq('code(): empty and long', [code(''), code('x'.repeat(200)).length], ['—', 122]);
const errComment = commentBody({ status: 'invalid', errors: [{ path: '/system/x`y', message: 'is not a field of the report' }], labels: [] });
ok('error paths are code too', errComment.includes('`/system/x y`'));

// (#224) the issue's form names the version System Information runs; a file from an older report says another one
const form = (v) => `### LordOS version\n\n${v}\n\n### Summary\n\n\`\`\`text\nkind: laptop\n\`\`\`\n`;
eq('form version: read from its field', [formVersion(form('0.8.9.4-beta')), formVersion(form('0.8.7')), formVersion('### LordOS version\r\n\r\nv0.8.9.4-beta\r\n')], ['0.8.9.4-beta', '0.8.7', '0.8.9.4-beta']);
eq('form version: none, empty, not a version or another field', [formVersion(''), formVersion(form('_No response_')), formVersion(form('latest `x` @everyone')), formVersion('### LordOS version\n\n### Summary\n\n0.8.9.4'), formVersion('### Summary\n\n0.8.9.4')], ['', '', '', '', '']);
eq('form version: the same version (beta suffix or not) passes', [checkReport(laptop, schema, { ...today, form: '0.8.7-beta' }).status, checkReport(laptop, schema, { ...today, form: '0.8.7' }).status, checkReport(laptop, schema, { ...today, form: '' }).status], ['valid', 'valid', 'valid']);
const older = checkReport(laptop, schema, { ...today, form: '0.8.9.4-beta' });
eq('form version: another version → report:check', [older.status, older.labels[1], older.flags.map((f) => f.id)], ['check', 'report:check', ['form-version']]);
const olderNote = commentBody(older, { fileName: 'lordos-hwreport-2026-11-16.json' });
ok('form version: the comment says which version each one names', olderNote.includes('The form says LordOS `0.8.9.4-beta`, but the attached file was made on `0.8.7-beta`.') && olderNote.includes('attach the new'));
ok('form version: no note when they agree', !commentBody(checkReport(laptop, schema, { ...today, form: '0.8.7-beta' })).includes('The form says'));

// ---- the catalogue (catalog.mjs) ----
const entries = readReports(REPORTS_DIR, schema);
// N1 (2026-12-04): LordOS's version has five parts since 0.8.9.6.1, and the checker refused every report made on one
eq('versions: three to five parts, with or without a suffix', ['0.8.7', '0.8.7-beta', '0.8.9.6', '0.8.9.6-beta', '0.8.9.6.3', '0.8.9.6.3-beta', '0.8.9.6.3-beta.2']
  .map((v) => valid(variant((r) => { r.lordos = v; r.system.software.lordos = v; if (r.bench) r.bench.lordos = v; }))), [true, true, true, true, true, true, true]);
eq('versions: two or six parts, an empty part, another suffix', ['0.8', '0.8.9.6.3.1', '0.8..9', '0.8.9.6.3.', '0.8.9.6.3-BETA', 'v0.8.9.6.3']
  .map((v) => valid(variant((r) => { r.lordos = v; }))), [false, false, false, false, false, false]);
{
  const five = variant((r) => { r.lordos = '0.8.9.6.3-beta'; r.system.software.lordos = '0.8.9.6.3-beta'; if (r.bench) r.bench.lordos = '0.8.9.6.3-beta'; });
  eq('a five-part report is valid for the checker', checkReport(five, schema, { today: five.createdAt, form: '0.8.9.6.3-beta' }).status, 'valid');
  eq('the form names another patch of the same release: report:check', checkReport(five, schema, { today: five.createdAt, form: '0.8.9.6.2-beta' }).flags.map((f) => f.id), ['form-version']);
  const raw5 = { ...raw, software: { ...raw.software, lordos: '0.8.9.6.3-beta' } };
  eq('a bench of another patch is left out, the same patch kept', [buildShareReport({ report: raw5, bench: { ...bench, lordos: '0.8.9.6.2-beta' }, compat: [], schema, date: '2026-12-04' }).bench,
    !!buildShareReport({ report: raw5, bench: { ...bench, lordos: '0.8.9.6.3-beta' }, compat: [], schema, date: '2026-12-04' }).bench], [null, true]);
  // the snapshot: installed 0.8.9.6.3 and older verify it with a reader that takes three or four parts and refuse the
  // whole file otherwise, so a five-part report is filed under its first four parts (snapshot format 1 kept)
  const s5 = buildSnapshot([{ report: five }, { report: variant((r) => { r.lordos = '0.8.9.6.1'; }) }, { report: variant((r) => { r.lordos = '0.8.9.6-beta'; }) }]);
  const gpu5 = s5.devices.filter((d) => d.key === 'pci:8086:46a8' && d.component === 'gpu');
  eq('snapshot: five-part reports are filed under four parts, with their release', gpu5.map((d) => [d.lordos, d.reports]), [['0.8.9.6', 3]]);
  ok('snapshot: every version is one the old readers take', s5.devices.length > 0 && s5.devices.every((d) => /^\d{1,4}\.\d{1,4}\.\d{1,4}(\.\d{1,4})?$/.test(d.lordos)));
  eq('community data: 0.8.9.6.3 finds its release\'s reports', communityFor(s5, laptop.system, '0.8.9.6.3-beta').gpu?.map((d) => d.reports), [3]);
  eq('community data: another release doesn\'t', communityFor(s5, laptop.system, '0.8.9.7.1-beta'), {});
  // a later snapshot that carries five parts (once no supported release reads with the old check): counted once per row
  const later = { ...s5, devices: [{ ...gpu5[0], lordos: '0.8.9.6.3', works: 1, limits: 0, no: 0, reports: 1 }, { ...gpu5[0], lordos: '0.8.9.6', works: 2, limits: 0, no: 0, reports: 2 }] };
  eq('community data: a snapshot with four- and five-part rows of one release adds them', communityFor(later, laptop.system, '0.8.9.6.3').gpu?.map((d) => [d.works, d.reports]), [[3, 3]]);
}
// #343: the first accepted report made on a five-part version
{
  const r343 = readJson('web/content/hardware/reports/community-343-zebronics-g41.json');
  eq('#343: made on 0.8.9.6.3-beta, valid', [r343.lordos, checkReport(r343, schema, { today: '2026-12-04', form: '0.8.9.6.3-beta' }).status], ['0.8.9.6.3-beta', 'valid']);
}
const ACCEPTED = [[105, 'asus-k72f'], [129, 'hp-elitebook-840-g6'], [135, 'teclast-x98pro'], [136, 'apple-macbookpro11-4'], [137, 'hampoo-p02bd6'],
  [155, 'apple-macbookpro12-1'], [156, 'asus-rog-strix-x570-e'], [212, 'asus-k72f'], [221, 'asus-f1a55-m-lx'], [224, 'gigabyte-b760m-c'], [230, 'asus-k72f'],
  [245, 'acer-aspire-r3-131t'], [249, 'huawei-crefg-xx'], [272, 'dell-inspiron-15-3511'], [343, 'zebronics-g41'], [351, 'hampoo-d2d3-vi8a1'], [366, 'innotek-virtualbox'], [406, 'asus-zenbook-ux434fac'], [415, 'asus-m3n78-em'],
  [42, 'dell-latitude-7480'], [487, 'asus-k53sv'], [559, 'futopia-nu14u8'], [658, 'tuxedo-infinitybook-pro-gen10'], [694, 'apple-macbookair4-2']];
eq('the accepted reports', entries.map((e) => [e.file, e.report.source, e.issue]),
  [...ACCEPTED.map(([n, slug]) => [`community-${n}-${slug}.json`, 'community', n]), ['reference-pi5-16gb.json', 'reference', null], ['reference-vm116.json', 'reference', null]]);
const snap = buildSnapshot(entries);
eq('the snapshot shipped is the one the reports give', fs.readFileSync(SNAPSHOT_FILE, 'utf8'), snapshotText(snap));
eq('snapshot header', [snap.format, snap.version, snap.generated, snap.reports], ['lordos-hwsnapshot', 1, '2026-12-27', 26]);
ok('snapshot entries add up', snap.devices.every((d) => d.works + d.limits + d.no === d.reports && d.references <= d.reports && /^\d+\.\d+\.\d+(\.\d+)?$/.test(d.lordos)));
ok('the snapshot is deterministic', snapshotText(buildSnapshot(readReports(REPORTS_DIR, schema))) === snapshotText(snap));
eq('the virtio GPU is "works with limits" on VM 116', snap.devices.find((d) => d.key === 'pci:1af4:1050'), { key: 'pci:1af4:1050', component: 'gpu', name: 'Red Hat, Inc. Virtio 1.0 GPU', lordos: '0.8.5', works: 0, limits: 1, no: 0, reports: 1, references: 1 });
eq('the first community report (#42) counts as community, not reference', snap.devices.find((d) => d.key === 'pci:8086:5916'), { key: 'pci:8086:5916', component: 'gpu', name: 'Intel Corporation HD Graphics 620', lordos: '0.8.8.4', works: 1, limits: 0, no: 0, reports: 1, references: 0 });
eq('#249: Iris Xe on Raptor Lake-P works on 0.8.9.6', snap.devices.filter((d) => d.key === 'pci:8086:a7a0'), [{ key: 'pci:8086:a7a0', component: 'gpu', name: 'Intel Corporation Raptor Lake-P [Iris Xe Graphics]', lordos: '0.8.9.6', works: 1, limits: 0, no: 0, reports: 1, references: 0 }]);
eq('#343: the G41 graphics, made on 0.8.9.6.3-beta, are filed under 0.8.9.6 for the old readers', snap.devices.filter((d) => d.key === 'pci:8086:2e32').map((d) => [d.component, d.lordos, d.works, d.reports, d.references]), [['gpu', '0.8.9.6', 1, 1, 0]]);
eq('#272: Iris Xe on Tiger Lake-LP works on 0.8.9', snap.devices.filter((d) => d.key === 'pci:8086:9a49'), [{ key: 'pci:8086:9a49', component: 'gpu', name: 'Intel Corporation TigerLake-LP GT2 [Iris Xe Graphics]', lordos: '0.8.9', works: 1, limits: 0, no: 0, reports: 1, references: 0 }]);
// 0.8.10.3: #487 (Sandy Bridge HD 3000), #415 (GeForce 8300 chipset graphics on nouveau, live) and #366 (VirtualBox's VMSVGA, composed on the CPU)
eq('#487: HD 3000 on Sandy Bridge works on 0.8.10.1', snap.devices.filter((d) => d.key === 'pci:8086:0116' && d.lordos === '0.8.10.1').map((d) => [d.component, d.lordos, d.works, d.limits, d.reports]), [['gpu', '0.8.10.1', 1, 0, 1]]);
eq('#415: the GeForce 8300 on nouveau works on 0.8.9', snap.devices.filter((d) => d.key === 'pci:10de:0848').map((d) => [d.component, d.lordos, d.works, d.limits, d.reports]), [['gpu', '0.8.9', 1, 0, 1]]);
eq('#366: VirtualBox VMSVGA is "works with limits" on 0.8.10', snap.devices.filter((d) => d.key === 'pci:15ad:0405').map((d) => [d.component, d.lordos, d.works, d.limits, d.reports, d.references]), [['gpu', '0.8.10', 0, 1, 1, 0]]);
// 0.8.10.6: #658 and #559 (the first AMD integrated graphics) and #406 (a rotated display, composed on the CPU)
eq('#658: the Radeon 890M works on 0.8.10.4', snap.devices.filter((d) => d.key === 'pci:1002:150e').map((d) => [d.component, d.lordos, d.works, d.limits, d.reports]), [['gpu', '0.8.10.4', 1, 0, 1]]);
eq('#559: Lucienne works on 0.8.10.1', snap.devices.filter((d) => d.key === 'pci:1002:164c').map((d) => [d.component, d.lordos, d.works, d.limits, d.reports]), [['gpu', '0.8.10.1', 1, 0, 1]]);
eq('#406: Comet Lake UHD is "works with limits" on 0.8.10.1', snap.devices.filter((d) => d.key === 'pci:8086:9b41').map((d) => [d.component, d.lordos, d.works, d.limits, d.reports]), [['gpu', '0.8.10.1', 0, 1, 1]]);
eq('#694: a second HD 3000, on 0.8.10.4', snap.devices.filter((d) => d.key === 'pci:8086:0116').map((d) => [d.component, d.lordos, d.works, d.limits, d.reports]), [['gpu', '0.8.10.1', 1, 0, 1], ['gpu', '0.8.10.4', 1, 0, 1]]);
eq('one machine reported on three versions keeps one row per version', snap.devices.filter((d) => d.key === 'machine:ASUSTeK Computer Inc.|K72F' && d.component === 'display').map((d) => [d.lordos, d.works, d.reports]), [['0.8.8.7', 1, 1], ['0.8.9.2', 1, 1], ['0.8.9.5', 1, 1]]);
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'hwreport-test-'));
try {
  fs.writeFileSync(path.join(tmp, 'a.json'), JSON.stringify(laptop));
  await throws('a community report needs its issue', () => readReports(tmp, schema), /issue/);
  fs.writeFileSync(path.join(tmp, 'index.json'), JSON.stringify({ reports: { 'a.json': { issue: 42, fixedIn: { suspend: '0.8.8', bogus: '1', gpu: 'x' } } } }));
  const e2 = readReports(tmp, schema);
  eq('index: issue and fixedIn (validated)', [e2[0].issue, e2[0].fixedIn], [42, { suspend: '0.8.8' }]);
  const s2 = buildSnapshot(e2);
  eq('a community laptop in the snapshot', s2.devices.filter((d) => d.key === 'pci:8086:46a8').map((d) => [d.component, d.lordos, d.works, d.references]), [['gpu', '0.8.7', 1, 0]]);
  ok('the machine key answers for its own rows only', s2.devices.filter((d) => d.key.startsWith('machine:')).map((d) => d.component).sort().join() === 'display,power,storage');
  fs.writeFileSync(path.join(tmp, 'b.json'), JSON.stringify(variant(badCases['a host name field'])));
  await throws('an invalid report stops the build', () => readReports(tmp, schema), /b\.json/);
} finally { fs.rmSync(tmp, { recursive: true, force: true }); }
const model = buildModel(entries);
eq('#343: the catalogue shows its full version', model.machines.find((m) => m.issue === 343)?.lordos, '0.8.9.6.3-beta');
eq('the page model', model.machines.map((m) => [m.name, m.kind, m.source, m.perf.map((p) => p.cat)]),
  [['QEMU Standard PC (Q35 + ICH9, 2009)', 'vm', 'reference', ['cpu', 'memory', 'gpu', 'storage']], ['Raspberry Pi 5 Model B Rev 1.1', 'board', 'reference', ['cpu', 'memory', 'gpu', 'storage']],
    ['Acer Aspire R3-131T', 'laptop', 'community', ['cpu', 'memory', 'gpu']],
    ['Apple Inc. MacBookAir4,2', 'laptop', 'community', []], ['Apple Inc. MacBookPro11,4', 'laptop', 'community', []], ['Apple Inc. MacBookPro12,1', 'laptop', 'community', []],
    ['ASUSTeK Computer Inc. K53SV', 'laptop', 'community', []],
    ['ASUSTeK Computer Inc. K72F', 'laptop', 'community', []], ['ASUSTeK Computer Inc. K72F', 'laptop', 'community', []], ['ASUSTeK Computer Inc. K72F', 'laptop', 'community', []],
    ['ASUSTeK COMPUTER INC. ZenBook UX434FAC_UX434FA', 'laptop', 'community', []],
    ['Dell Inc. Inspiron 15 3511', 'laptop', 'community', []], ['Dell Inc. Latitude 7480', 'laptop', 'community', []],
    ['FUTOPIA GLOBAL Private Limited NU14U8', 'laptop', 'community', ['cpu', 'memory', 'gpu', 'storage', 'desktop']], ['Gigabyte Technology Co., Ltd. B760M C', 'desktop', 'community', []], ['Hampoo D2D3_Vi8A1', 'desktop', 'community', []], ['Hampoo P02BD6_HI-122LP', 'desktop', 'community', []],
    ['HP HP EliteBook 840 G6', 'laptop', 'community', []], ['HUAWEI CREFG-XX', 'laptop', 'community', []], ['innotek GmbH VirtualBox', 'vm', 'community', []], ['TECLAST X98Pro', 'desktop', 'community', []],
    ['TUXEDO TUXEDO InfinityBook Pro AMD Gen10', 'laptop', 'community', ['cpu', 'memory', 'gpu']],
    ['', 'desktop', 'community', []], ['', 'desktop', 'community', []], ['', 'desktop', 'community', ['cpu', 'memory', 'gpu']], ['', 'desktop', 'community', []]]);
eq('no system name: sorted by the motherboard', model.machines.filter((m) => !m.name).map((m) => [m.issue, m.board]),
  [[221, 'ASUSTeK COMPUTER INC. F1A55-M LX'], [415, 'ASUSTeK Computer INC. M3N78-EM'], [156, 'ASUSTeK COMPUTER INC. ROG STRIX X570-E GAMING'], [343, 'ZEBRONICS G41']]);
ok('named machines carry their board too, but are shown by name', model.machines.every((m) => typeof m.board === 'string'));
eq('problems listed', model.problems.map((p) => [p.id, p.state, p.note]),
  [['power', 'limits', 'batteryWorn'], ['gpu', 'limits', 'cpu.rotated'], ['gpu', 'limits', 'cpu.no-context'], ['network', 'limits', 'notConnected'], ['display', 'limits', 'noEdid'],
    ['gpu', 'limits', 'cpu.software'], ['display', 'limits', 'noEdid'], ['gpu', 'limits', 'cpu.rotated'], ['power', 'limits', 'batteryWorn'], ['power', 'limits', 'batteryWorn'], ['gpu', 'limits', 'cpu.software']]);
// #351: 0.8.9 counted the tablet's DSI panel (no EDID by design) as a limit; the report keeps it, the catalogue says fixed in 0.8.10
eq('#351: the DSI panel row is marked fixed in 0.8.10', model.problems.filter((p) => p.issue === 351).map((p) => [p.id, p.note, p.lordos, p.fixedIn]), [['display', 'noEdid', '0.8.9-beta', '0.8.10']]);
const esc = (s) => String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');
const html = renderSections({ ...model, machines: [{ ...model.machines[0], name: '<img src=x onerror=alert(1)>' }] }, { reference: 'Reference', state: { works: 'Works' } }, esc, (k) => `https://github.com/x/issues/${k}`);
ok('the page sections escape report text', !html.machines.includes('<img') && html.machines.includes('&lt;img'));
ok('references are marked as such', html.machines.includes('class="hw-ref">Reference'));
const unnamedT = { unnamed: { computer: 'Unnamed computer', laptop: 'Unnamed laptop' }, notes: { 'cpu.noContext': '(no context)' } };
const unnamed = renderSections({ machines: [{ ...model.machines[0], name: '', kind: 'laptop' }, { ...model.machines[0], name: '', kind: 'desktop' }], gpus: [], problems: [{ machine: '', kind: 'laptop', id: 'gpu', state: 'limits', note: 'cpu.no-context', lordos: '0.8.9', fixedIn: null }] }, unnamedT, esc, (k) => `https://github.com/x/issues/${k}`);
ok('a machine with no vendor or product gets the name of its kind', unnamed.machines.includes('<h3>Unnamed laptop</h3>') && unnamed.machines.includes('<h3>Unnamed computer</h3>') && !unnamed.machines.includes('<h3></h3>'));
ok('the problems table names it the same way and finds the camelCase note', unnamed.problems.includes('<td>Unnamed laptop</td>') && unnamed.problems.includes('(no context)'));
// no system name but a motherboard: "<board> (motherboard)"; the fallback stays for neither
const boardT = { ...unnamedT, motherboard: '{board} (motherboard)' };
const m0 = model.machines[0];
const withBoard = renderSections({ machines: [{ ...m0, name: '', board: 'ASUS ROG STRIX X570-E GAMING', kind: 'desktop' }, { ...m0, name: 'Dell Inc. Latitude 7480', board: 'Dell Inc. 0X5F1G', kind: 'laptop' }, { ...m0, name: '', board: '', kind: 'laptop' }],
  gpus: [], problems: [{ machine: '', board: 'ASUS ROG STRIX X570-E GAMING', kind: 'desktop', id: 'gpu', state: 'limits', note: null, lordos: '0.8.9', fixedIn: null }] }, boardT, esc, (k) => `https://github.com/x/issues/${k}`);
ok('no system name: the card shows the motherboard', withBoard.machines.includes('<h3>ASUS ROG STRIX X570-E GAMING (motherboard)</h3>'));
ok('a system name wins over the board', withBoard.machines.includes('<h3>Dell Inc. Latitude 7480</h3>') && !withBoard.machines.includes('0X5F1G'));
ok('neither: the unnamed fallback stays', withBoard.machines.includes('<h3>Unnamed laptop</h3>'));
ok('the problems table names the board the same way', withBoard.problems.includes('<td>ASUS ROG STRIX X570-E GAMING (motherboard)</td>'));
ok('a board with "$&" in it is not a replace pattern', renderSections({ machines: [{ ...m0, name: '', board: 'A $& $1 B', kind: 'desktop' }], gpus: [], problems: [] }, boardT, esc, () => '').machines.includes('<h3>A $&amp; $1 B (motherboard)</h3>'));
ok('no motherboard string: the unnamed fallback', renderSections({ machines: [{ ...m0, name: '', board: 'X', kind: 'laptop' }], gpus: [], problems: [] }, unnamedT, esc, () => '').machines.includes('<h3>Unnamed laptop</h3>'));
// the board comes from an untrusted report: plain text, no controls or bidi, capped, placeholders ignored
const hostile = boardLabel({ boardVendor: 'Evil\u202e\u2066Corp\u0085', boardName: '<script>alert(1)</script>\u200f' + 'X'.repeat(200) });
ok('hostile board: no bidi or control characters', !/[\u0000-\u001f\u007f-\u009f\u061c\u200e\u200f\u202a-\u202e\u2066-\u2069]/.test(hostile));
ok('hostile board: capped', [...hostile].length === 64 && hostile.endsWith('…'));
const hostileHtml = renderSections({ machines: [{ ...m0, name: '', board: hostile, kind: 'desktop' }], gpus: [], problems: [] }, boardT, esc, () => '').machines;
ok('hostile board: escaped as text', !hostileHtml.includes('<script') && hostileHtml.includes('&lt;script&gt;'));
eq('board placeholders are not names', [boardLabel({ boardVendor: 'ASUSTeK', boardName: 'To be filled by O.E.M.' }), boardLabel({ boardVendor: 'Default string', boardName: 'B450' }), boardLabel({ boardVendor: 'MSI', boardName: '' }), boardLabel(undefined)],
  ['', 'B450', '', '']);
eq('plainName', [plainName('  a\tb\u202ec  '), plainName('x'.repeat(70)).length], ['a b c', 64]);

// ---- community data in the Compatibility panel (community.js) ----
const keys = deviceKeys(laptop.system);
eq('device keys of the laptop', keys.map((k) => `${k.component} ${k.key}`), [
  'display machine:LENOVO|21CB', 'storage machine:LENOVO|21CB', 'power machine:LENOVO|21CB', 'suspend machine:LENOVO|21CB',
  'gpu pci:8086:46a8', 'wifi wifi:iwlwifi', 'network net:e1000e', 'bluetooth bt:btusb', 'audio audio:HDA Intel PCH']);
ok('no machine key for a virtual machine', deviceKeys(vm.system).every((k) => !k.key.startsWith('machine:')));
const sn = { format: 'lordos-hwsnapshot', version: 1, generated: '2026-10-29', reports: 3, devices: [
  { key: 'pci:8086:46a8', component: 'gpu', name: 'Iris Xe', lordos: '0.8.7', works: 2, limits: 1, no: 0, reports: 3, references: 0 },
  { key: 'pci:8086:46a8', component: 'gpu', name: 'Iris Xe', lordos: '0.8.6', works: 0, limits: 0, no: 5, reports: 5, references: 0 },
  { key: 'wifi:iwlwifi', component: 'wifi', name: 'iwlwifi', lordos: '0.8.7', works: 0, limits: 0, no: 1, reports: 1, references: 1 },
  { key: 'machine:LENOVO|21CB', component: 'suspend', name: 'LENOVO 21CB', lordos: '0.8.7', works: 1, limits: 0, no: 0, reports: 1, references: 0 },
] };
const cf = communityFor(sn, laptop.system, '0.8.7-beta');
eq('only the same LordOS version', cf.gpu, [{ name: 'Intel Corporation Alder Lake-UP3 GT2 [Iris Xe Graphics]', works: 2, limits: 1, no: 0, reports: 3, references: 0 }]);
eq('rows with data', Object.keys(cf).sort(), ['gpu', 'suspend', 'wifi']);
eq('another version sees none of it', communityFor(sn, laptop.system, '0.8.8'), {});
eq('summary: works', communitySummary(cf.gpu), { works: 2, limits: 1, no: 0, reports: 3, references: 0, state: 'works', onlyReferences: false });
eq('summary: only references', communitySummary(cf.wifi).onlyReferences, true);
eq('summary: nothing', communitySummary([]), null);
eq('not a snapshot', [communityFor({ ...sn, format: 'x' }, laptop.system, '0.8.7'), communityFor(null, laptop.system, '0.8.7'), communityFor({ ...sn, version: 2 }, laptop.system, '0.8.7')], [{}, {}, {}]);

// ---- the toolkit audit (toolkits.js; docs/TOOLKIT-AUDIT.md, the optional "toolkits" section) ----
{
  const at = Date.UTC(2026, 9, 20, 10);
  const chk = (id, result) => ({ id, weight: 1, result });
  const audit = {
    tool: 'lordos-testbench', v: 1, mode: 'toolkits', at, source: 'docs/wayland-protocols.json', expected: 48, score: 64.6, ran: 3,
    combos: [
      { id: 'gtk4-wayland', toolkit: 'gtk4', backend: 'wayland', status: 'ran', fatal: null, version: '4.18.6', backendSeen: 'wayland', exit: 0, ms: 1450,
        score: 98, points: 49, total: 50, skipped: 1, checks: [chk('map', 'pass'), chk('theme', 'fail'), chk('dnd', 'skip'), chk('global.xdg_wm_base', 'pass')],
        protocol: { bound: 26, failed: 0, extra: 0, errors: 0, unattributed: 0 }, recommend: null },
      { id: 'qt6-wayland', toolkit: 'qt6', backend: 'wayland', status: 'fatal', fatal: 'crash', signal: 11, version: '6.8.2', backendSeen: '', exit: -1, ms: 300,
        score: 0, points: 0, total: 0, skipped: 0, checks: [], protocol: { bound: 3, failed: 0, extra: 0, errors: 0, unattributed: 0 }, recommend: 'QT_QPA_PLATFORM=xcb' },
      { id: 'qt6-xcb', toolkit: 'qt6', backend: 'xcb', status: 'ran', fatal: null, version: '6.8.2', backendSeen: 'x11', exit: 0, ms: 900,
        score: 95.8, points: 23, total: 24, skipped: 0, checks: [chk('theme', 'fail')], recommend: null },
      { id: 'qt5-wayland', toolkit: 'qt5', backend: 'wayland', status: 'not-installed', fatal: null, version: '', backendSeen: '', exit: -1, ms: 0, score: null, points: 0, total: 0, skipped: 0, checks: [], recommend: null },
    ],
    matrix: { globals: [], rows: [] },
  };
  ok('an audit is recognised', isAudit(audit) && !isAudit({ ...audit, tool: 'x' }) && !isAudit(null) && !isAudit([]));
  eq('fresh within a day only', [isFresh(audit, at + 1000), isFresh(audit, at + FRESH_MS + 1), isFresh(audit, at - 3600000)], [true, false, false]);
  const sec = toolkitSection(audit);
  eq('the section: date, ids, failed and skipped checks', [sec.at, sec.combos.map((c) => c.id), sec.combos[0].failed, sec.combos[0].skippedChecks, sec.combos[1].fatal],
    ['2026-10-20', ['gtk4-wayland', 'qt6-wayland', 'qt6-xcb', 'qt5-wayland'], ['theme'], ['dnd'], 'crash']);
  const rep = buildShareReport({ report: laptop.system, compat: [], toolkits: sec, schema, date: '2026-11-25' });
  ok('a report with toolkits is valid', validate(schema, rep).length === 0);
  ok('without the tick the key is left out', !('toolkits' in buildShareReport({ report: laptop.system, compat: [], schema, date: '2026-11-25' })));
  eq('labels: a crash and nothing under 80 % else', toolkitLabels(rep.toolkits), ['toolkit:qt6-wayland-fail']);
  eq('labels in the workflow', labelsFor('valid', { ...laptop, toolkits: rep.toolkits }).filter((l) => l.startsWith('toolkit:')), ['toolkit:qt6-wayland-fail']);
  ok('every toolkit label is in ALL_LABELS', TOOLKIT_LABELS.every((l) => ALL_LABELS.includes(l)) && TOOLKIT_LABELS.length === 9);
  eq('a low score fails too', toolkitLabels({ combos: [{ id: 'gtk3-x11', status: 'ran', score: 79.9 }, { id: 'gtk3-wayland', status: 'ran', score: 80 }] }), ['toolkit:gtk3-x11-fail']);
  ok('the summary row', summaryRows(rep).some(([k, v]) => k === 'toolkits' && v === 'gtk4-wayland=98% qt6-wayland=crash qt6-xcb=95%'));
  eq('rows', toolkitRows(rep.toolkits).map((r) => [r.id, r.score, r.failed]), [['gtk4-wayland', 98, false], ['qt6-wayland', 0, true], ['qt6-xcb', 95.8, false]]);

  // a hand-edited saved file: nothing outside the lists reaches the report
  const evilAudit = clone(audit);
  evilAudit.combos[0].version = '4.18 /home/alice';
  evilAudit.combos[0].checks.push(chk('global.alice_secret', 'fail'), chk('/home/alice', 'fail'));
  evilAudit.combos[0].recommend = 'LD_PRELOAD=/home/alice/x.so';
  evilAudit.combos[0].title = 'Secret window';
  evilAudit.combos[0].backendSeen = 'alice';
  evilAudit.combos.push({ id: 'alice-wayland', status: 'ran', score: 50 }, { ...audit.combos[2] });
  const evilRep = buildShareReport({ report: laptop.system, compat: [], toolkits: toolkitSection(evilAudit), schema, date: '2026-11-25' });
  ok('an edited audit still gives a valid report', validate(schema, evilRep).length === 0);
  ok('none of its text survives', !/alice|Secret|LD_PRELOAD/i.test(JSON.stringify(evilRep)));
  eq('a combination appears once', evilRep.toolkits.combos.filter((c) => c.id === 'qt6-xcb').length, 1);

  // the schema: known ids only, no path in detail, numbers in range
  const withTk = (f) => { const r = clone(laptop); r.toolkits = clone(rep.toolkits); f(r.toolkits); return r; };
  const tkBad = {
    'an unknown combination': (t) => { t.combos[0].id = 'gtk5-wayland'; },
    'an unknown check id': (t) => { t.combos[0].failed.push('global.evil'); },
    'a free-text check id': (t) => { t.combos[0].failed.push('the menu'); },
    'a version with spaces': (t) => { t.combos[0].version = '4.18 beta'; },
    'a score over 100': (t) => { t.combos[0].score = 101; },
    'another recommendation': (t) => { t.combos[1].recommend = 'LD_PRELOAD=x'; },
    'a detail with a path': (t) => { t.combos[0].detail = 'saw /home/alice'; },
    'a long detail': (t) => { t.combos[0].detail = 'x'.repeat(81); },
    'a title field': (t) => { t.combos[0].title = 'x'; },
    'version 2': (t) => { t.v = 2; },
    'ten combinations': (t) => { while (t.combos.length < 10) t.combos.push(clone(t.combos[0])); },
  };
  for (const [what, f] of Object.entries(tkBad)) ok(`toolkits: ${what} is invalid`, !valid(withTk(f)));
  ok('toolkits: a short detail without a slash is valid', valid(withTk((t) => { t.combos[0].detail = 'menu did not map'; })));
  eq('toolkits: an e-mail in the detail is personal', checkReport(withTk((t) => { t.combos[0].detail = 'alice@example.org'; }), schema, today).privacy.map((p) => p.kind), ['email']);
  eq('toolkits: a score that isn\'t its points', checkReport(withTk((t) => { t.combos[0].score = 50; }), schema, today).flags.map((f) => f.id), ['toolkit-score']);
  eq('toolkits: a fine section raises no flag', checkReport(withTk(() => {}), schema, today).status, 'valid');
  const cmt = commentBody(checkReport(withTk(() => {}), schema, today));
  ok('the comment lists the toolkits', cmt.includes('| Toolkits | `gtk4-wayland: 98 %` `qt6-wayland: crash` `qt6-xcb: 95.8 %` |'));
  ok('the comment says when there are none', commentBody(checkReport(laptop, schema, today)).includes('| Toolkits | not included |'));
  const schemaChecks = schema.$defs.toolkitCheck.enum;
  const header = fs.readFileSync(path.join(ROOT, 'server/src/testbench/expected_globals.h'), 'utf8');
  const globals = [...header.matchAll(/\{ "([a-z0-9_]+)", \d+,/g)].map((m) => m[1]);
  eq('the schema\'s check ids are the shared checks and the 48 globals', schemaChecks, [...SHARED_CHECKS, ...globals.map((g) => `global.${g}`)]);
  eq('48 globals', globals.length, 48);
  eq('the schema\'s combinations are toolkits.js\'s', schema.$defs.toolkitCombo.properties.id.enum, TOOLKIT_COMBOS);

  // the snapshot: written without the field by default (the old readers refuse it), with it on --toolkits
  const tkEntries = [{ report: { ...laptop, toolkits: rep.toolkits } }, { report: { ...laptop, toolkits: { ...rep.toolkits, combos: [{ id: 'qt6-xcb', status: 'ran', score: 50 }] } } }];
  const oldReaderAccepts = (sn) => JSON.stringify(Object.keys(sn)) === JSON.stringify(['format', 'version', 'generated', 'reports', 'devices']) && sn.devices.every((d) => Object.keys(d).length === 9);
  ok('the default snapshot is the old format', oldReaderAccepts(buildSnapshot(tkEntries)) && oldReaderAccepts(snap));
  const sTk = buildSnapshot(tkEntries, { toolkits: true });
  ok('--toolkits adds the field', !oldReaderAccepts(sTk) && Array.isArray(sTk.toolkits));
  eq('the toolkit summary', toolkitSummary(tkEntries), [
    { id: 'gtk4-wayland', lordos: '0.8.7', reports: 1, fail: 0, score: 98 },
    { id: 'qt6-wayland', lordos: '0.8.7', reports: 1, fail: 1, score: 0 },
    { id: 'qt6-xcb', lordos: '0.8.7', reports: 2, fail: 1, score: 72.9 },
  ]);
  eq('community data ignores the field', communityFor({ ...sn, toolkits: sTk.toolkits }, laptop.system, '0.8.7-beta'), cf);

  // the site
  const m2 = buildModel([{ file: 'x.json', report: { ...laptop, toolkits: rep.toolkits }, issue: 1, fixedIn: {} }]);
  const th = toolkitsHtml(m2.machines[0].toolkits, { toolkits: { title: 'Linux toolkits', fatal: { crash: 'crashed' } } }, esc);
  ok('the site shows the toolkits', th.includes('GTK 4 · Wayland <b>98 %</b>') && th.includes('class="hw-tk-fail">Qt 6 · Wayland <b>crashed</b>') && th.includes('Qt 6 · X11'));
  eq('no toolkits, no line', toolkitsHtml(null, {}, esc), '');
  ok('the site escapes the title text', toolkitsHtml(m2.machines[0].toolkits, { toolkits: { title: '<b>x' } }, esc).includes('&lt;b&gt;x'));
}

console.log(`hwreport-test: ${n - bad} ok, ${bad} failed`);
process.exit(bad ? 1 : 0);
