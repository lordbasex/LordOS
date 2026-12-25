// usehistory_test.mjs — what Search remembers (sdk/usehistorymodel.js) and the one switch for recent apps (sdk/dockmodel.js
// recentsOn, nextRecents), GitHub #638.   node tests/usehistory_test.mjs
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
const sdk = (f) => import(path.join(path.dirname(fileURLToPath(import.meta.url)), '../../sdk', f));
const { useHistory, USE_MAX } = await sdk('usehistorymodel.js');
const { recentsOn, nextRecents, RECENTS_MAX } = await sdk('dockmodel.js');

let n = 0, bad = 0;
const eq = (name, got, want) => { n++; const g = JSON.stringify(got), w = JSON.stringify(want); if (g !== w) { bad++; console.log(`✗ ${name}: want ${w}, got ${g}`); } };

// a disk with one file (null: none)
const setup = (file, on = true) => {
  const d = { file, on, writes: 0, clock: 1e12 };
  d.h = useHistory({
    read: () => { if (d.file === null) throw new Error('no file'); return d.file; },
    write: (u) => { d.writes++; d.file = JSON.stringify(u); return Promise.resolve(true); },
    on: () => d.on, now: () => d.clock,
  });
  return d;
};
{
  const d = setup(null);
  d.h.note('app:files'); d.h.note('app:files'); d.h.note('file:/home/ana/taxes.pdf');
  eq('on: saved', JSON.parse(d.file), { 'app:files': { n: 2, at: 1e12 }, 'file:/home/ana/taxes.pdf': { n: 1, at: 1e12 } });
  eq('on: higher in the results', [d.h.boost('app:files'), d.h.boost('file:/home/ana/taxes.pdf'), d.h.boost('app:notes')], [8, 4, 0]);
  eq('clear', await d.h.clear(), true);
  eq('clear: the file is empty', d.file, '{}');
  eq('clear: nothing in memory either', d.h.boost('app:files'), 0);
  d.h.note('app:notes');
  eq('after a clear: only the new', Object.keys(JSON.parse(d.file)), ['app:notes']);
}
{
  const old = '{"file:/home/ana/taxes.pdf":{"n":5,"at":999999999999}}';
  const d = setup(old, false);
  eq('off: nothing is written down', d.h.note('app:files'), null);
  eq('off: the file is not touched', [d.file, d.writes], [old, 0]);
  eq('off: what was saved is not used', d.h.boost('file:/home/ana/taxes.pdf'), 0);
  await d.h.clear();
  eq('off: clearing empties what was saved before', d.file, '{}');
  d.on = true;
  eq('on again: starts from nothing', d.h.boost('file:/home/ana/taxes.pdf'), 0);
}
{
  const d = setup(null);
  await d.h.clear();
  eq('clear with no file: none is made', [d.file, d.writes], [null, 0]);
  for (let i = 0; i < USE_MAX + 20; i++) { d.clock++; d.h.note(`app:${i}`); }
  eq('at most USE_MAX, the oldest go', [Object.keys(JSON.parse(d.file)).length, 'app:0' in JSON.parse(d.file), 'app:319' in JSON.parse(d.file)], [USE_MAX, false, true]);
  for (const t of ['[]', 'null', '"x"', '{']) eq(`a broken file (${t}): starts from nothing`, setup(t).h.boost('app:files'), 0);
}

// ---- recent apps ----
eq('not chosen: Classic on, others off', [recentsOn({}, 'classic'), recentsOn({}, 'default'), recentsOn({}, 'cube')], [true, false, false]);
eq('chosen: the same everywhere', [recentsOn({ dockRecents: false }, 'classic'), recentsOn({ dockRecents: true }, 'default')], [false, true]);
eq('theme not known yet', recentsOn({}, ''), null);
eq('on: the last one first', nextRecents(['app:files', 'app:notes'], ['app:notes'], true), ['app:notes', 'app:files']);
eq('on: at most eight', nextRecents(['a', 'b', 'c', 'd', 'e', 'f', 'g', 'h'], ['i'], true).length, RECENTS_MAX);
eq('off: nothing is written down, and what was is emptied', nextRecents(['app:files'], ['app:notes'], false), []);
eq('not known yet: neither written nor emptied', nextRecents(['app:files'], ['app:notes'], null), ['app:files']);
eq('no list', nextRecents(undefined, [], true), []);

// ---- the battery's Delete: a closed native, for the person's own press only ----
const src = (f) => fs.readFileSync(path.join(path.dirname(fileURLToPath(import.meta.url)), '../src', f), 'utf8');
const fn = /static JSValue f_power_clear_history\([^)]*\) \{\n([\s\S]*?)\n\}/.exec(src('ui/js_hw.c'))?.[1] || '';
eq('refused first thing on an agent\'s input', fn.trim().startsWith('HANDS_GUARD(c);'), true);
eq('it reads no argument', [/JS_CFUNC_DEF\("clearHistory", 0, f_power_clear_history\)/.test(src('ui/js_hw.c')), /argv\[/.test(fn)], [true, false]);
for (const f of ['ui/js_theme.c', 'ui/js_broker.c', 'sec/brokersrv.c', 'sec/broker.h']) eq(`not in ${f}: isolated apps and community themes don't have it`, src(f).includes('clearHistory'), false);

console.log(`usehistory_test: ${n - bad}/${n} ok`);
process.exit(bad ? 1 : 0);
