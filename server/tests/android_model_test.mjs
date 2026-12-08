// android_model_test.mjs — Android apps on LordOS (sdk/androidmodel.js; LordOS-bridge docs/ANDROID.md §3.1, §3.2, §4):
// which entries and windows are Android's, the launcher's section, the icon's geometry and mirrored badge, window
// names that never say "Waydroid", the loading window's states and the Store's cards. Plain node.
import assert from 'node:assert/strict';
import * as M from '../../sdk/androidmodel.js';

let n = 0;
const t = (name, fn) => { try { fn(); n++; } catch (e) { console.error(`FAIL ${name}`); throw e; } };

t('package grammar', () => {
  assert.ok(M.packageOk('org.fdroid.fdroid'));
  assert.ok(M.packageOk('InfinityLoop1309.NewPipeEnhanced'));
  for (const bad of ['fdroid', '.a.b', 'a..b', 'a.1b', 'a.b;rm', 'a.b\nExec=x', '', null, 'a.b'.repeat(90)]) assert.ok(!M.packageOk(bad), String(bad));
  // the same 200-byte cap as lord-server's droidicon_pkg_ok
  assert.ok(M.packageOk('a.' + 'b'.repeat(198)));
  assert.ok(!M.packageOk('a.' + 'b'.repeat(199)));
});

t('app ids', () => {
  assert.equal(M.androidPackageOfAppId('waydroid.org.fdroid.fdroid'), 'org.fdroid.fdroid');
  assert.equal(M.androidPackageOfAppId('waydroid.InputMethod'), null);           // the on-screen keyboard is not an app
  assert.equal(M.androidPackageOfAppId('org.fdroid.fdroid'), null);
  assert.equal(M.androidPackageOfAppId('waydroid.bad name'), null);
  assert.equal(M.androidPackageOfAppId(undefined), null);
  assert.ok(M.isAndroidAppId('Waydroid') && M.isAndroidAppId('waydroid.InputMethod') && M.isAndroidAppId('waydroid.a.b'));
  assert.ok(!M.isAndroidAppId('waydroid.') && !M.isAndroidAppId('foot') && !M.isAndroidAppId(''));
});

t('launcher entries', () => {
  assert.deepEqual(M.androidOfEntry({ id: 'waydroid.com.example.music', categories: 'X-LordOS-Android;' }), { pkg: 'com.example.music' });
  assert.deepEqual(M.androidOfEntry({ desktopId: 'waydroid.com.example.music' }), { pkg: 'com.example.music' });   // the id decides
  assert.deepEqual(M.androidOfEntry({ id: 'lordos-android', categories: 'X-LordOS-Android;System;' }), { main: true });
  assert.equal(M.androidOfEntry({ id: 'lordos-android', categories: 'System;' }), null);
  assert.equal(M.androidOfEntry({ id: 'org.gnome.TextEditor', categories: 'X-LordOS-Android;' }), null);       // the category alone never does
  assert.equal(M.androidOfEntry({ id: 'waydroid.InputMethod', categories: 'X-LordOS-Android;' }), null);
  assert.equal(M.androidOfEntry(null), null);
});

t('launcher sections keep the order', () => {
  const list = [{ id: 'a' }, { id: 'b', android: { pkg: 'x.y' } }, { id: 'c' }, { id: 'd', android: { pkg: 'z.w' } }];
  const s = M.launcherSections(list);
  assert.deepEqual(s.apps.map((a) => a.id), ['a', 'c']);
  assert.deepEqual(s.android.map((a) => a.id), ['b', 'd']);
  assert.deepEqual(M.launcherSections(null), { apps: [], android: [] });
});

t('icon geometry: the squircle and the badge', () => {
  const g = M.iconGeometry(72);
  assert.equal(g.radius, 72 * 0.225);
  assert.equal(g.badge.size, 30);                       // round(72 * 0.42)
  assert.equal(g.badge.side, 'right');
  assert.equal(g.badge.offset, -5);                      // a little outside the plate, like withTerminalMark's
  assert.equal(g.inset, 0);
  assert.notEqual(g.shadow, 'none');
  assert.equal(M.iconGeometry(72, { rtl: true }).badge.side, 'left');   // mirrored in right to left
  assert.equal(M.iconGeometry(16).badge.size, 10);       // never under 10 px
  assert.equal(M.iconGeometry(16).shadow, 'none');
  assert.equal(M.iconGeometry(100, { legacy: true }).inset, 12);   // a legacy bitmap sits in the safe zone
  assert.equal(M.iconGeometry('junk').size, 32);
});

t('window names never say Waydroid', () => {
  assert.equal(M.androidWindowLabel({ appId: 'waydroid.org.fdroid.fdroid', title: 'F-Droid', entryName: 'F-Droid' }), 'F-Droid');
  assert.equal(M.androidWindowLabel({ appId: 'waydroid.org.fdroid.fdroid', title: 'Something', entryName: '' }), 'Something');
  assert.equal(M.androidWindowLabel({ appId: 'waydroid.com.android.settings', title: '' }), 'Settings');
  assert.equal(M.androidWindowLabel({ appId: 'waydroid.com.android.settings', title: 'Waydroid' }), 'Settings');
  assert.equal(M.androidWindowLabel({ appId: 'Waydroid', title: 'Waydroid', fallback: 'Android' }), 'Android');
  assert.equal(M.androidWindowLabel({ appId: 'Waydroid', title: 'Waydroid', entryName: 'Waydroid', fallback: 'Android' }), 'Android');
  assert.equal(M.androidWindowLabel({ appId: 'waydroid.a.my_app', title: 'waydroid.a.my_app' }), 'My app');
  // a label can't carry bidi overrides or control characters into the title bar
  assert.equal(M.androidWindowLabel({ appId: 'waydroid.a.b', title: '‮evil\u0007' }), 'evil');
  for (const args of [{}, { appId: 'waydroid.InputMethod', title: 'Waydroid IME' }]) assert.ok(!/waydroid/i.test(M.androidWindowLabel(args)));
});

t('when the loading window shows', () => {
  assert.equal(M.needsLoading('running', false), false);
  assert.equal(M.needsLoading('starting', true), true);
  assert.equal(M.needsLoading('off', false), true);
  assert.equal(M.needsLoading(undefined, false), true);      // no word from the bridge, no Android window: Android is starting
  assert.equal(M.needsLoading('junk', true), false);         // an Android window already on screen: it is up
  assert.equal(M.bootPhase('starting'), 'starting');
  assert.equal(M.bootPhase({}), 'unknown');
});

t('the loading window: states', () => {
  let s = { status: 'waiting', startedAt: 1000 };
  assert.equal(M.loadingStep(s, { type: 'tick', now: 5000 }).status, 'waiting');
  assert.equal(M.loadingStep(s, { type: 'phase', phase: 'running' }).status, 'waiting');   // waits for the window itself
  assert.equal(M.loadingStep(s, { type: 'window' }).status, 'done');
  assert.equal(M.loadingStep(s, { type: 'phase', phase: 'failed' }).status, 'failed');
  assert.equal(M.loadingStep(s, { type: 'launch-failed' }).status, 'failed');
  s = M.loadingStep(s, { type: 'tick', now: 1000 + M.BOOT.timeoutMs });
  assert.equal(s.status, 'failed');                                                         // never hangs
  assert.equal(M.loadingStep(s, { type: 'tick', now: 1e12 }).status, 'failed');              // a failure stays failed…
  assert.equal(M.loadingStep(s, { type: 'window' }).status, 'done');                         // …until the app shows after all
  assert.deepEqual(M.loadingStep(s, { type: 'retry', now: 9 }), { status: 'waiting', startedAt: 9 });
  assert.equal(M.loadingStep(null, null).status, 'waiting');
});

t('the bar fills but never ends by itself', () => {
  assert.equal(M.progressAt(0, 0), 0);
  const a = M.progressAt(0, 5000), b = M.progressAt(0, 20000), c = M.progressAt(0, 10 * 60000);
  assert.ok(a > 0 && a < b && b < c);
  assert.equal(c, 0.95);
  assert.equal(M.progressAt(100, 50), 0);                    // a clock that went back
});

t('Store: answers and actions (ported from the bridge)', () => {
  assert.deepEqual(M.parseAnswer('{"ok":false,"error":"download","detail":"x"}'), { ok: false, error: 'download', detail: 'x' });
  assert.equal(M.parseAnswer('not json').error, 'bad-answer');
  assert.equal(M.parseAnswer('[1]').error, 'bad-answer');
  const app = { id: 'a.b', compat: 'native', versionCode: 5 };
  assert.equal(M.actionOf(app, null, null, false).id, 'turn-on');
  assert.equal(M.actionOf(app, null, null, true).id, 'install');
  assert.equal(M.actionOf(app, { versionCode: 4 }, null, true).id, 'update');
  assert.equal(M.actionOf(app, { versionCode: 5 }, null, true).id, 'open');
  assert.equal(M.actionOf(app, null, { kind: 'install', pct: 40 }, true).pct, 40);
  assert.deepEqual(M.actionOf({ id: 'a.c', compat: 'needs-translation', versionCode: 1 }, null, null, true), { id: 'unavailable', key: 'android.compat.needsTranslation' });
  assert.equal(M.compatOf('???').tone, 'bad');
});

t('Store: one card per package, the query, the actions', () => {
  const state = {
    on: true, repoOrder: ['fdroid', 'izzyondroid'], installed: { 'org.example.chat': { versionCode: 3 } }, jobs: {},
    catalog: [
      { id: 'org.example.video', repo: 'izzyondroid', name: 'Video', compat: 'native', versionCode: 1 },
      { id: 'org.example.video', repo: 'fdroid', name: 'Video', compat: 'native', versionCode: 1 },
      { id: 'org.example.chat', repo: 'fdroid', name: 'Chat', summary: 'Messages', compat: 'native', versionCode: 3 },
      { id: 'bad', repo: 'fdroid', name: 'Bad' },
    ],
  };
  const cards = M.storeCards(state);
  assert.deepEqual(cards.map((c) => [c.app.id, c.app.repo, c.action.id]), [['org.example.video', 'fdroid', 'install'], ['org.example.chat', 'fdroid', 'open']]);
  assert.deepEqual(cards[0].app.alsoIn, ['izzyondroid']);
  assert.deepEqual(M.storeCards(state, 'messages').map((c) => c.app.id), ['org.example.chat']);
  assert.equal(M.storeCards({ ...state, on: false })[0].action.id, 'turn-on');
  assert.deepEqual(M.storeCards(null), []);
});

t('icon state: only ok === true shows the re-encoded icon, anything else is the generic one', () => {
  const m0 = {};
  const m1 = M.iconStateAfter(m0, { pkg: 'org.example.melody', ok: true });
  assert.deepEqual(m1, { 'org.example.melody': true });
  assert.equal(M.iconStateAfter(m1, { pkg: 'org.example.melody', ok: true }), m1, 'no change: the same map');
  assert.equal(M.iconStateAfter(m1, { pkg: 'org.example.melody', ok: false })['org.example.melody'], false);
  assert.equal(M.iconStateAfter(m0, { pkg: 'org.example.broken', ok: 'true' })['org.example.broken'], false, 'not a boolean true: generic');
  assert.equal(M.iconStateAfter(m0, { pkg: 'org.example.broken' })['org.example.broken'], false);
  for (const pkg of ['__proto__', 'constructor', 'nodot', '../x.y', 'a.b/c', '', null, 5]) assert.equal(M.iconStateAfter(m0, { pkg, ok: true }), m0, String(pkg));
  assert.equal(M.iconStateAfter(m0, null), m0);
  assert.deepEqual(M.iconStateAfter(null, { pkg: 'a.b', ok: true }), { 'a.b': true });
  let m = {};
  for (let i = 0; i < M.ICON_STATE_MAX + 10; i++) m = M.iconStateAfter(m, { pkg: `org.example.p${i}`, ok: true });
  assert.equal(Object.keys(m).length, M.ICON_STATE_MAX);
  assert.equal(m['org.example.p0'], undefined, 'the oldest went');
  assert.equal(m[`org.example.p${M.ICON_STATE_MAX + 9}`], true);
});

console.log(`android-model-test: ${n} groups ok`);
