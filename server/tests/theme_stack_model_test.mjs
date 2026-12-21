// theme_stack_model_test.mjs — the windows' order across a live theme switch (sdk/themestackmodel.js, QA Round 9 TS-1:
// after every switch the last Android window announced again took the focus from the window the person was using).
//
//   node tests/theme_stack_model_test.mjs        (from server/; run_suites.sh runs it when node exists)
import assert from 'node:assert/strict';
import * as M from '../../sdk/themestackmodel.js';

let n = 0;
const t = (name, fn) => { fn(); n++; };
const nat = (id, extra) => ({ id, app: id.split('#')[0], ...extra });
const lin = (sid, extra) => ({ id: `linux#${sid}`, app: 'linux', args: { surface: sid, appId: 'waydroid.x' }, ...extra });
const ids = (ws) => ws.map((w) => w.id);
const front = (ws) => [...ws].reverse().find((w) => !w.minimized)?.id;

t('keys', () => {
  assert.equal(M.stackKey(nat('settings')), 'w:settings');
  assert.equal(M.stackKey(nat('terminal#3')), 'w:terminal#3');
  assert.equal(M.stackKey(lin(88)), 's:88');
  assert.equal(M.stackKey(null), null);
  assert.equal(M.stackKey({ id: 'x\u0000' }), null);
  assert.equal(M.stackKey({ args: { surface: -1 }, id: 'linux#-1' }), 'w:linux#-1');
});

t('the stored list is checked again', () => {
  assert.deepEqual(M.cleanStack(['w:a', 's:1', 'w:a', 7, 's:0', 's:x', 'w:', null, 's:2']), ['w:a', 's:1', 's:2']);
  assert.deepEqual(M.cleanStack('w:a'), []);
  assert.equal(M.cleanStack(Array.from({ length: 100 }, (_, i) => `s:${i + 1}`)).length, M.STACK_MAX);
  assert.equal(M.cleanStack(Array.from({ length: 100 }, (_, i) => `s:${i + 1}`)).at(-1), 's:100');   // the front ones kept
});

t('Round 9: Settings in front, the Android windows announced again after the reopen: Settings keeps the front', () => {
  const before = [lin(88), lin(94), nat('store', { minimized: true }), lin(98), lin(106), nat('settings')];
  const saved = M.stackOf(before);
  assert.deepEqual(saved, ['s:88', 's:94', 'w:store', 's:98', 's:106', 'w:settings']);
  // the new context: Settings and the Store reopened, then lord-server's maps, each on top
  let ws = [nat('store', { minimized: true }), nat('settings')];
  ws = M.restack(ws, saved);
  for (const sid of [88, 94, 98, 106]) {
    ws = [...ws, lin(sid)];
    assert.notEqual(front(ws), 'settings');           // the bug: the last one mapped in front
    ws = M.restack(ws, saved);
    assert.equal(front(ws), 'settings');
  }
  assert.deepEqual(ids(ws), ids(before));
});

t('the maps before the reopen (the other order) end the same', () => {
  const before = [nat('files'), lin(5), nat('settings')];
  const saved = M.stackOf(before);
  let ws = [lin(5)];
  ws = M.restack(ws, saved);
  ws = [...ws, nat('files'), nat('settings')];
  assert.deepEqual(ids(M.restack(ws, saved)), ids(before));
});

t('an Android (or Linux) window had the focus: it keeps it over the reopened LordOS windows', () => {
  const before = [nat('settings'), nat('files'), lin(42)];
  const saved = M.stackOf(before);
  let ws = [lin(42)];
  ws = [...ws, nat('settings'), nat('files')];      // reopened after the map
  ws = M.restack(ws, saved);
  assert.equal(front(ws), 'linux#42');
  assert.deepEqual(ids(ws), ids(before));
});

t('a window the list does not name stays in front; nothing moves: the same array', () => {
  const saved = ['w:settings', 's:7'];
  const ws = [lin(7), nat('settings'), lin(9)];
  assert.deepEqual(ids(M.restack(ws, saved)), ['settings', 'linux#7', 'linux#9']);
  const same = [nat('settings'), lin(7), lin(9)];
  assert.equal(M.restack(same, saved), same);
  assert.equal(M.restack(same, []), same);
  assert.equal(M.restack(same, null), same);
  assert.deepEqual(M.restack(null, saved), []);
});

t('front: the saved front window goes back on top of windows an app brought back as it started', () => {
  const saved = M.stackOf([lin(7), nat('terminal#1'), nat('settings')]);
  const ws = [nat('terminal#1'), nat('settings'), lin(7), nat('terminal#2')];   // the Terminal's second session came back
  assert.deepEqual(ids(M.restack(ws, saved)), ['linux#7', 'terminal#1', 'settings', 'terminal#2']);
  assert.deepEqual(ids(M.restack(ws, saved, true)), ['linux#7', 'terminal#1', 'terminal#2', 'settings']);
  // a minimized front window isn't raised: the last shown one is
  const minSaved = M.stackOf([nat('settings'), nat('store', { minimized: true })]);
  const ws2 = [nat('settings'), nat('store', { minimized: true }), lin(3)];
  assert.deepEqual(ids(M.restack(ws2, minSaved, true)), ['store', 'linux#3', 'settings']);
  // nothing in front of them: the same array
  const ws3 = [nat('settings'), nat('store')];
  assert.equal(M.restack(ws3, M.stackOf(ws3), true), ws3);
});

t('a window gone since keeps nothing; a re-made one (new surface id) is not the old one', () => {
  const saved = ['s:88', 'w:settings', 's:94'];
  const ws = [lin(94), nat('settings'), lin(120)];
  assert.deepEqual(ids(M.restack(ws, saved)), ['settings', 'linux#94', 'linux#120']);
});

t('holdsFront', () => {
  assert.equal(M.holdsFront(['s:1', 'w:a'], 's:1'), true);
  assert.equal(M.holdsFront(['s:1'], 's:2'), false);
  assert.equal(M.holdsFront(null, 's:1'), false);
  assert.equal(M.holdsFront(['s:1'], null), false);
});

t('Round 10: Android raises of the windows the saved order placed are dropped, nothing else', () => {
  const saved = ['s:10', 's:18', 's:20', 's:23', 'w:settings'];
  assert.equal(M.raiseDropped(saved, 's:18', true), true);          // VLC, raised by Android's composer after the switch
  assert.equal(M.raiseDropped(saved, 's:18', false), false);        // a Linux app's own raise (a link opened in a browser)
  assert.equal(M.raiseDropped(saved, 's:31', true), false);         // an Android window that opened after the switch
  assert.equal(M.raiseDropped(saved, null, true), false);
  assert.equal(M.raiseDropped([], 's:18', true), false);
  assert.equal(M.raiseDropped(saved, 's:18', 'yes'), false);
});

// (QA 0.8.10.2 RC1-06) the minimized windows lord-server keeps connected: only theirs, never a LordOS app window's (that
// one's minimized state goes in themeReopen), each once
t('minimizedOf', () => {
  const ws = [nat('settings', { minimized: true }), lin(18, { minimized: true }), lin(19), lin(20, { minimized: true }), lin(18, { minimized: true })];
  assert.deepEqual(M.minimizedOf(ws), ['s:18', 's:20']);
  assert.deepEqual(M.minimizedOf([]), []);
  assert.deepEqual(M.minimizedOf(null), []);
  assert.deepEqual(M.minimizedOf([null, 3, { minimized: true }]), []);
});

console.log(`theme_stack_model_test: ${n} tests ok`);
