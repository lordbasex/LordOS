// updates_test.mjs — the daily update check says it exists and what stops it (sdk/updates.js, GitHub #637): the notice at a
// person's first start, and a wrong clock, tried again soon, said once, and never the end of the checks. The real module over
// a small stand-in of the SDK's and a clock of its own.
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
  './i18n.js': 'export const t = (k, p) => (p ? `${k} ${JSON.stringify(p)}` : k); export const direction = () => globalThis.W.dir;',
  './notify.js': 'export const notify = (x) => globalThis.W.notes.push(x);',
  './windows.js': 'export const wm = { open: (...a) => globalThis.W.opened.push(a) };',
  './system.js': 'export const lordosVersion = () => ({ version: "1" });',
  './settings.js': 'export const settings = { get: () => globalThis.W.settings, set: (f) => { globalThis.W.settings = typeof f === "function" ? f(globalThis.W.settings) : { ...globalThis.W.settings, ...f }; } };',
  './admin.js': 'export const admin = { available: () => true, run: (...a) => { const W = globalThis.W; W.ran.push([a[0], W.at]); return W.answer ? Promise.reject(W.answer) : Promise.resolve("OK"); } };',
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
async function session(over = {}) {
  const timers = [];
  const W = globalThis.W = { dir: 'ltr', notes: [], opened: [], settings: {}, ran: [], answer: null, at: 0, ...over };
  globalThis.lord = { admin: {}, pkg: { rebootRequired: () => null, available: () => !!W.list, lastUpdate: () => 0, upgrades: () => [] } };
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
// ---- the words: every language names its own Settings section, and takes the time ----
for (const l of fs.readdirSync(path.join(root, 'assets/locales'), { withFileTypes: true }).filter((d) => d.isDirectory()).map((d) => d.name)) {
  const cat = (f) => JSON.parse(fs.readFileSync(path.join(root, `assets/locales/${l}/${f}.json`), 'utf8'));
  const e = cat('errors')['pkg.clockWrong'] || '';
  eq(`${l}: the clock's message`, [e.includes('{now}'), e.includes(cat('settings')['section.datetime']), e.includes(cat('apps').settings)], [true, true, true]);
  if (['ar', 'fa', 'ur'].includes(l)) eq(`${l}: the date isn't turned round`, e.includes('\u2066{now}\u2069'), true);
  eq(`${l}: where to turn it off`, (cat('store')['notify.dailyOff'] || '').includes('{path}'), true);
}
console.log(`updates-test: ${n - bad}/${n} ok`);
process.exit(bad ? 1 : 0);
