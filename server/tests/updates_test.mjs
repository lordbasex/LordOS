// updates_test.mjs — the daily update check says it exists and what stops it (sdk/updates.js, GitHub #637): the notice at a
// person's first start, a wrong clock, tried again soon, said once, and never the end of the checks, and a week without a
// check in which every source answered. The real module over a small stand-in of the SDK's and a clock of its own.
//   node tests/updates_test.mjs
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
const root = path.join(path.dirname(fileURLToPath(import.meta.url)), '../..');
let build;
try { ({ build } = await import('esbuild')); } catch (e) { console.log('skipped: needs esbuild (npm install)'); process.exit(0); }

let n = 0, bad = 0;
const eq = (name, got, want) => { n++; const g = JSON.stringify(got), w = JSON.stringify(want); if (g !== w) { bad++; console.log(`✗ ${name}: want ${w}, got ${g}`); } };

const stub = {
  './i18n.js': 'export const t = (k, p) => (p ? `${k} ${JSON.stringify(p)}` : k); export const tOptional = (k) => k; export const formatDate = (d) => d.toISOString().slice(0, 10); export const direction = () => globalThis.W.dir;',
  './notify.js': 'export const notify = (x) => (globalThis.W.denied ? 0 : globalThis.W.notes.push(x));',
  './windows.js': 'export const wm = { open: (...a) => globalThis.W.opened.push(a) };',
  './system.js': 'export const lordosVersion = () => ({ version: "1" });',
  './settings.js': 'export const settings = { get: () => globalThis.W.settings, set: (f) => { globalThis.W.settings = typeof f === "function" ? f(globalThis.W.settings) : { ...globalThis.W.settings, ...f }; } };',
  // the root helper: W.answer an error, or W.line its answer; one that ends well leaves the index with today's date (W.index)
  './admin.js': `const heard = []; export const admin = { available: () => true, onAnswer: (f) => heard.push(f), run: (...a) => { const W = globalThis.W; W.ran.push([a[0], W.at]);
    if (!W.answer) W.index = Date.now() / 1000; const line = W.answer ? W.answer.code : W.line;
    for (const f of heard) f(a[0], !W.answer, line); return W.answer ? Promise.reject(W.answer) : Promise.resolve(line); } }; globalThis.byHand = () => admin.run("pkg-update").catch(() => 0);`,
};
const out = await build({
  entryPoints: [path.join(root, 'sdk/updates.js')], bundle: true, write: false, format: 'esm',
  plugins: [{ name: 'stub', setup(b) {
    b.onResolve({ filter: /.*/ }, (a) => (stub[a.path] ? { path: a.path, namespace: 'stub' } : undefined));
    b.onLoad({ filter: /.*/, namespace: 'stub' }, (a) => ({ contents: stub[a.path] }));
  } }],
});
const src = Buffer.from(out.outputFiles[0].contents).toString('base64');
const realTimeout = globalThis.setTimeout;
let runs = 0;
const DAY = 86400e3, T0 = Date.UTC(2026, 11, 29, 8);
Date.now = () => T0 + (globalThis.W?.at || 0) + (globalThis.W?.skew || 0);
async function session(over = {}) {
  const timers = [];
  const W = globalThis.W = { dir: 'ltr', notes: [], opened: [], settings: {}, ran: [], answer: null, line: 'pkg.updated count=9 sources=4', index: 0, ups: [], at: 0, ...over };
  globalThis.lord = { admin: {}, pkg: { rebootRequired: () => null, available: () => !!W.list, lastUpdate: () => Math.floor(W.index), upgrades: () => W.ups } };
  globalThis.setTimeout = (f, ms) => timers.push({ f, at: W.at + ms });
  globalThis.setInterval = (f, ms) => timers.push({ f, at: W.at + ms, every: ms });
  const m = await import(`data:text/javascript;base64,${src}#${++runs}`);
  const pass = async (ms) => {
    const end = W.at + ms;
    for (;;) {
      const next = timers.filter((x) => x.at <= end).sort((a, b) => a.at - b.at)[0];
      if (!next) break;
      W.at = next.at;
      if (next.every) next.at += next.every; else timers.splice(timers.indexOf(next), 1);
      next.f();
      await new Promise((r) => realTimeout(r, 0));
    }
    W.at = end;
  };
  return { W, m, pass };
}
const MIN = 60e3;
const clock = Object.assign(new Error('the clock says 2026-01-03 10:12'), { code: 'pkg.clockWrong' });

{ // ---- the first start ----
  const { W, m } = await session();
  m.tellDailyCheck();
  eq('one notice', W.notes.length, 1);
  const x = W.notes[0] || {};
  eq('from the Store, there until it is answered', [x.app, x.sticky], ['store', true]);
  eq('how often, that nothing is installed, and where to turn it off', x.body, 'store.updates.autoHint store.notify.dailyOff {"path":"apps.store → store.page.updates"}');
  x.actions?.[0]?.run();
  eq('its button opens Store → Updates', W.opened, [['store', { args: { page: 'updates' } }]]);
  const rtl = await session({ dir: 'rtl' });
  rtl.m.tellDailyCheck();
  eq('the path runs the other way in Arabic', /apps\.store ← store\.page\.updates/.test(rtl.W.notes[0]?.body), true);
  const off = await session({ settings: { updates: { autoCheck: false } } });
  off.m.tellDailyCheck();
  eq('turned off already: nothing to say', off.W.notes.length, 0);
}
{ // ---- a clock that is wrong for a while ----
  const { W, pass } = await session({ answer: clock });
  await pass(MIN);
  eq('the first check, soon after the first login', W.ran, [['pkg-update', 20e3]]);
  eq('the first failure is not said: the clock may be about to be set', W.notes.length, 0);
  await pass(6 * MIN);
  eq('tried again five minutes later', W.ran.length, 2);
  eq('still wrong: said', W.notes.length, 1);
  eq('with the clock and its time', [W.notes[0]?.title, W.notes[0]?.body], ['store.notify.clockTitle', clock.message]);
  W.notes[0]?.actions[0].run();
  eq('its button opens Settings → Date & Time', W.opened, [['settings', { args: { section: 'datetime' } }]]);
  await pass(180 * MIN);
  eq('the hourly tries go on', W.ran.length >= 5, true);
  eq('and it is said once', W.notes.length, 1);
  W.answer = null; W.list = true;
  const before = W.ran.length;
  await pass(61 * MIN);
  eq('the clock set: the next hour asks again', W.ran.length, before + 1);
}
{ // ---- anything else stays quiet, as before ----
  const { W, pass } = await session({ answer: Object.assign(new Error('offline'), { code: 'pkg.noVerifiedSource' }) });
  await pass(120 * MIN);
  eq('no network: no notice', W.notes.length, 0);
  eq('no network: once an hour, no extra try', W.ran.length, 2);
}
// ---- a week without a check in which every source answered ----
const offline = Object.assign(new Error('offline'), { code: 'pkg.noVerifiedSource' });
const HALF = 'pkg.updatedWithProblems count=7 sources=1 problems=3';
const ago = (days) => (T0 - days * DAY) / 1000;
const stale = (W) => W.notes.filter((x) => x.title === 'store.notify.staleTitle');
{
  const { W, pass } = await session({ list: true, index: ago(1), answer: offline });
  await pass(5 * DAY);
  eq('nothing answers for six days: not said yet', W.notes.length, 0);
  await pass(1.5 * DAY);
  eq('more than seven: said once', stale(W).length, 1);
  eq('with the day of the last whole check, from the Store', [W.notes[0]?.app, W.notes[0]?.body, W.notes[0]?.whole], ['store', 'store.notify.staleBody {"date":"2026-12-28"}', true]);
  W.notes[0]?.actions[0].run();
  eq('its button opens Store → Updates', W.opened, [['store', { args: { page: 'updates' } }]]);
  await pass(6.5 * DAY);
  eq('not again within the week', stale(W).length, 1);
  await pass(1 * DAY);
  eq('and again a week later', stale(W).length, 2);
  W.answer = null;
  await pass(DAY);
  W.answer = offline;
  await pass(5.5 * DAY);
  eq('everything answered once: another week from then', stale(W).length, 2);
  await pass(3 * DAY);
  eq('and then it is said', stale(W).length, 3);
}
{ // Debian's servers don't answer and lordos.org does: the index is built again and has today's date
  const { W, pass } = await session({ list: true, index: ago(1), line: HALF });
  await pass(6 * DAY);
  eq('some sources fail for a week: not said yet', stale(W).length, 0);
  await pass(2.2 * DAY);
  eq('some sources fail for more: said, with the day they all answered', stale(W).map((x) => x.body), ['store.notify.staleBody {"date":"2026-12-28"}']);
}
{ // the same, and the person checks by hand every day: the page says when, not that some are missing
  const { W, pass } = await session({ list: true, index: ago(1), line: HALF });
  for (let i = 0; i < 9; i++) { await pass(0.9 * DAY); globalThis.byHand(); }
  await pass(1.2 * DAY);
  eq('checks by hand with problems are no whole check', stale(W).length, 1);
}
{ // false alarms
  const first = await session({ list: true, index: ago(14), answer: offline });
  await first.pass(6 * MIN);
  eq('a computer off for two weeks, its network not up yet: tried again', [first.W.ran.length, first.W.notes.length], [1, 0]);
  first.W.answer = null;
  await first.pass(5 * MIN);
  eq('five minutes later it works: nothing to say', [first.W.ran.length, first.W.notes.length], [2, 0]);
  const none = await session({ list: false, answer: offline });
  await none.pass(6 * DAY);
  eq('a new system with no list and no network: no date made up', none.W.notes.length, 0);
  await none.pass(1.5 * DAY);
  eq('a week later, since it was first tried', stale(none.W).map((x) => x.body), ['store.notify.staleBody {"date":"2026-12-29"}']);
  const hand = await session({ list: true, index: ago(1) });
  for (let i = 0; i < 12; i++) { await hand.pass(0.9 * DAY); globalThis.byHand(); }
  hand.W.answer = offline;
  await hand.pass(3 * DAY);
  eq('whole checks by hand count: the daily one had nothing to do', hand.W.notes.length, 0);
  const other = await session({ list: true, index: ago(1) });
  await other.pass(2 * DAY);
  for (let i = 0; i < 9; i++) { other.W.index = Date.now() / 1000; await other.pass(0.9 * DAY); }
  other.W.answer = offline;
  await other.pass(3 * DAY);
  eq('and those of another account', other.W.notes.length, 0);
  for (const code of ['pkg.busy', 'admin.notAdmin']) {
    const x = await session({ list: true, index: ago(10), answer: Object.assign(new Error(code), { code }) });
    await x.pass(9 * DAY);
    eq(`${code} says nothing of the sources`, x.W.notes.length, 0);
  }
  const off = await session({ list: true, index: ago(10), answer: offline, settings: { updates: { autoCheck: false } } });
  await off.pass(9 * DAY);
  eq('turned off: nothing', [off.W.ran.length, off.W.notes.length], [0, 0]);
  const no = await session({ list: true, index: ago(10), answer: offline, denied: true });
  await no.pass(3 * DAY);
  no.W.denied = false;
  await no.pass(3 * 60 * MIN);
  eq('the Store was denied: said when it is allowed again', stale(no.W).length, 1);
}
{ // ---- the clock behind the last check: it still asks, and the clock is said ----
  const { W, pass } = await session({ list: true, index: ago(0), skew: -30 * DAY, answer: clock });
  await pass(11 * MIN);
  eq('the clock is a month behind: asked twice', W.ran.length, 2);
  eq('and the clock is said, not the sources', W.notes.map((x) => x.title), ['store.notify.clockTitle']);
  await pass(3 * DAY);
  eq('nothing else is', W.notes.length, 1);
  const fresh = await session({ list: true, index: ago(0.5) });
  await fresh.pass(11 * 60 * MIN);
  eq('checked half a day ago: not yet', fresh.W.ran.length, 0);
}
{ // ---- a set of updates counts as told only when it was ----
  const ups = [{ name: 'foot', to: '2' }];
  const { W, pass } = await session({ list: true, index: ago(2), ups, denied: true });
  await pass(10 * MIN);
  eq('the Store denied: not told', [W.notes.length, W.settings.updates?.notified || ''], [0, '']);
  W.denied = false;
  await pass(DAY + 60 * MIN);
  eq('allowed again: the same updates are', W.notes.map((x) => x.title), ['store.notify.title {"count":1}']);
  await pass(3 * DAY);
  eq('once', W.notes.length, 1);
}
// ---- the words: every language names its own Settings section, and takes the time ----
for (const l of fs.readdirSync(path.join(root, 'assets/locales'), { withFileTypes: true }).filter((d) => d.isDirectory()).map((d) => d.name)) {
  const cat = (f) => JSON.parse(fs.readFileSync(path.join(root, `assets/locales/${l}/${f}.json`), 'utf8'));
  const e = cat('errors')['pkg.clockWrong'] || '';
  eq(`${l}: the clock's message`, [e.includes('{now}'), e.includes(cat('settings')['section.datetime']), e.includes(cat('apps').settings)], [true, true, true]);
  if (['ar', 'fa', 'ur'].includes(l)) eq(`${l}: the date isn't turned round`, e.includes('\u2066{now}\u2069'), true);
  const since = cat('store')['notify.staleBody'] || '';
  eq(`${l}: since when`, [since.includes('{date}'), !!cat('store')['notify.staleTitle']], [true, true]);
  eq(`${l}: where to turn it off`, (cat('store')['notify.dailyOff'] || '').includes('{path}'), true);
}
console.log(`updates-test: ${n - bad}/${n} ok`);
process.exit(bad ? 1 : 0);
