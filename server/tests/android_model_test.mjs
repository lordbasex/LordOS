// android_model_test.mjs — Android apps on LordOS (sdk/androidmodel.js; LordOS-bridge docs/ANDROID.md §3.1, §3.2, §4):
// which entries and windows are Android's, the launcher's section, the icon's geometry and mirrored badge, window
// names that never say "Waydroid", the loading window's states and the Store's cards. Plain node.
import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';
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


// ---- the Store over lord.android.store (the contract of 2026-12-08) ----
const V = (code, o = {}) => ({ code, name: `1.${code}`, minSdk: 24, targetSdk: 34, abis: [], size: 5e6, added: code, anti: [], beta: false, permissions: [], ...o });
const ROW = (id, repo, versions, o = {}) => ({ repo, id, name: id.split('.').pop(), summary: '', icon: true, categories: ['Multimedia'], license: 'GPL-3.0-only',
  author: 'Someone', added: 1, updated: 2, source: 'https://example.org/src', web: '', versions, ...o });
const DEV = { arch: 'x86_64', sdk: 37 };

t('compat per version: x86-64 or no native code, minSdk, 2 GiB', () => {
  assert.equal(M.versionCompat(V(1), DEV), 'native');
  assert.equal(M.versionCompat(V(1, { abis: ['x86_64', 'arm64-v8a'] }), DEV), 'native');
  assert.equal(M.versionCompat(V(1, { abis: ['arm64-v8a', 'armeabi-v7a'] }), DEV), 'wont-run');
  assert.equal(M.versionCompat(V(1, { abis: ['x86'] }), DEV), 'wont-run');          // 32-bit x86 only: not offered
  assert.equal(M.versionCompat(V(1, { minSdk: 38 }), DEV), 'too-new');
  assert.equal(M.versionCompat(V(1, { minSdk: 37 }), DEV), 'native');
  assert.equal(M.versionCompat(V(1, { size: M.APK_MAX + 1 }), DEV), 'too-big');
  assert.equal(M.versionCompat(V(1, { size: M.APK_MAX }), DEV), 'native');
  assert.equal(M.versionCompat(null, DEV), 'wont-run');
  assert.deepEqual(M.deviceOf(null), { arch: 'x86_64', sdk: 37 });
  assert.deepEqual(M.deviceOf({ arch: 'aarch64', sdk: 'x' }), { arch: 'aarch64', sdk: 37 });
});

t('the offered version: newest compatible non-beta', () => {
  const r = ROW('org.ex.a', 'fdroid', [V(5, { beta: true }), V(4, { abis: ['arm64-v8a'] }), V(3, { anti: ['Ads'], permissions: ['android.permission.CAMERA'] }), V(2)]);
  assert.equal(M.bestVersion(r, DEV).code, 3);
  const a = M.adaptRow(r, DEV);
  assert.equal(a.compat, 'native');
  assert.equal(a.versionCode, 3);
  assert.equal(a.versionName, '1.3');
  assert.deepEqual(a.anti, ['Ads']);                                // the offered version's anti-features
  assert.equal(M.versionLabel(a, 2), '1.2');                         // an older installed version keeps its name
  assert.equal(M.versionLabel(a, 99), '99');
  assert.equal(M.versionLabel(null, 7), '7');
  assert.equal(M.versionLabel(a, null), '');
  assert.equal(a.category, 'Multimedia');
  // ARM only: shown, said why, never installable
  const arm = M.adaptRow(ROW('org.ex.arm', 'fdroid', [V(2, { abis: ['arm64-v8a'] }), V(1, { abis: ['armeabi-v7a'] })]), DEV);
  assert.equal(arm.compat, 'wont-run');
  assert.equal(M.actionOf(arm, null, null, true).id, 'unavailable');
  assert.equal(M.actionOf(arm, null, null, true).key, 'android.compat.wontRun');
  assert.equal(M.adaptRow(ROW('org.ex.new', 'fdroid', [V(1, { minSdk: 40 })]), DEV).compat, 'too-new');
  assert.equal(M.adaptRow(ROW('org.ex.big', 'fdroid', [V(1, { size: 3 * 2 ** 30 })]), DEV).compat, 'too-big');
  assert.equal(M.adaptRow(ROW('org.ex.none', 'fdroid', []), DEV).compat, 'wont-run');
  // junk rows: never a card
  assert.equal(M.adaptRow(ROW('bad name', 'fdroid', [V(1)]), DEV), null);
  assert.equal(M.adaptRow(ROW('org.ex.a', 'play', [V(1)]), DEV), null);           // only the two shipped repositories
  assert.equal(M.adaptRow(null, DEV), null);
});

t('one card per package, F-Droid first, only repositories that are on', () => {
  const cat = [ROW('org.ex.v', 'izzyondroid', [V(9)]), ROW('org.ex.v', 'fdroid', [V(8)]), ROW('org.ex.z', 'izzyondroid', [V(1)])];
  const l = M.storeList(cat, DEV);
  assert.deepEqual(l.map((a) => [a.id, a.repo, a.alsoIn]), [['org.ex.v', 'fdroid', ['izzyondroid']], ['org.ex.z', 'izzyondroid', []]]);
  const off = M.storeList(cat, DEV, [{ id: 'fdroid', on: true }, { id: 'izzyondroid', on: false }]);
  assert.deepEqual(off.map((a) => a.id), ['org.ex.v']);
  assert.deepEqual(M.storeList(null, DEV), []);
});

t('search, categories, order', () => {
  const l = [{ id: 'org.ex.music', name: 'Melody', summary: 'Plays music', author: 'Ana', categories: ['Multimedia'], compat: 'native', updated: 5 },
    { id: 'org.ex.notes', name: 'jotter', summary: 'Notes', author: 'Bo', categories: ['Writing', 'Multimedia'], compat: 'native', updated: 9 },
    { id: 'org.ex.arm', name: 'Arm', summary: '', author: '', categories: ['Writing'], compat: 'wont-run', updated: 99 }];
  assert.deepEqual(M.searchApps(l, 'PLAYS mus').map((a) => a.id), ['org.ex.music']);
  assert.deepEqual(M.searchApps(l, 'bo').map((a) => a.id), ['org.ex.notes']);         // the author
  assert.deepEqual(M.searchApps(l, 'org.ex.arm').map((a) => a.id), ['org.ex.arm']);
  assert.equal(M.searchApps(l, '  ').length, 3);
  assert.deepEqual(M.categoryCounts(l), { Multimedia: 2, Writing: 2 });
  assert.deepEqual(M.inCategory(l, 'Writing').map((a) => a.id), ['org.ex.notes', 'org.ex.arm']);
  assert.deepEqual(M.categoryOrder({ Writing: 2, Multimedia: 2, Empty: 0 }, { Writing: 'Escritura', Multimedia: 'Multimedia' }), ['Writing', 'Multimedia']);
  assert.deepEqual(M.byName(l).map((a) => a.name), ['Arm', 'jotter', 'Melody']);
  assert.deepEqual(M.recentlyUpdated(l, 5).map((a) => a.id), ['org.ex.notes', 'org.ex.music']);   // only what runs here
});

t('anti-features and permissions', () => {
  assert.deepEqual(M.antiFeatureRows(['Ads', 'Ads', 'KnownVuln', 'SomethingNew', 7]).map((r) => [r.key, r.danger]),
    [['android.anti.Ads', false], ['android.anti.KnownVuln', true], ['android.anti.other', false]]);
  // every id F-Droid's and IzzyOnDroid's indexes define has its own words (ws237: Tubular's SourceArchived was generic)
  const idx = ['Ads', 'ApplicationDebuggable', 'DisabledAlgorithm', 'KnownVuln', 'NSFW', 'NoSourceSince', 'NonFreeAdd', 'NonFreeAssets',
    'NonFreeComp', 'NonFreeDep', 'NonFreeNet', 'SourceArchived', 'TetheredNet', 'Tracking', 'UpstreamNonFree'];
  assert.deepEqual(M.antiFeatureRows(idx).filter((r) => r.key === 'android.anti.other').map((r) => r.id), []);
  const enA = JSON.parse(readFileSync(new URL('../../assets/locales/en/android.json', import.meta.url), 'utf8'));
  assert.deepEqual(M.ANTI.filter((a) => !enA[`anti.${a}`]), []);
  assert.ok(M.needsConfirm({ anti: ['KnownVuln'] }));
  assert.ok(!M.needsConfirm({ anti: ['Tracking'] }));
  assert.ok(!M.needsConfirm(null));
  const p = M.permissionGroups(['android.permission.INTERNET', 'android.permission.CAMERA', 'android.permission.ACCESS_FINE_LOCATION',
    'android.permission.ACCESS_COARSE_LOCATION', 'android.permission.WAKE_LOCK', 'android.permission.VIBRATE', 'android.permission.READ_MEDIA_IMAGES']);
  assert.deepEqual(p.groups.map((g) => g.id), ['camera', 'location', 'storage', 'network']);
  assert.equal(p.other, 2);
  assert.deepEqual(p.named, []);                     // with groups shown, the rest is only counted (as before)
  assert.deepEqual(M.permissionGroups(null), { groups: [], named: [], other: 0 });
});

t('QA Round 9 ST-1: an app with no grouped permission names them instead of a bare "and 1 more"', () => {
  // NadaMillas' kind: one permission outside every group
  const one = M.permissionGroups(['com.devbaltasarq.nadamillas.DYNAMIC_RECEIVER_NOT_EXPORTED_PERMISSION'], 'com.devbaltasarq.nadamillas');
  assert.deepEqual(one, { groups: [], named: [{ id: 'own', key: 'android.perm.own' }], other: 0 });
  assert.deepEqual(M.permissionGroups(['org.example.app.C2D'], 'org.example.app').named, [{ id: 'own', key: 'android.perm.own' }]);
  // a common one in words, any other by its short name, the rest counted
  const some = M.permissionGroups(['android.permission.WAKE_LOCK', 'android.permission.FOREGROUND_SERVICE', 'android.permission.FOREGROUND_SERVICE_DATA_SYNC',
    'android.permission.SCHEDULE_EXACT_ALARM', 'android.permission.POST_NOTIFICATIONS', 'android.permission.VIBRATE'], 'org.x.y');
  assert.deepEqual(some.named.map((n) => n.id), ['wakeLock', 'background', 'name:SCHEDULE_EXACT_ALARM']);
  assert.equal(some.named[2].text, 'SCHEDULE_EXACT_ALARM');
  assert.equal(some.other, 2);                       // POST_NOTIFICATIONS and VIBRATE: "and 2 more"
  assert.equal(some.named.length, M.PERM_NAMED_MAX);
  for (const id of ['notifications', 'wakeLock', 'vibrate', 'startAtBoot', 'background', 'networkState', 'own']) {
    assert.ok(M.permissionGroups([{ notifications: 'android.permission.POST_NOTIFICATIONS', wakeLock: 'android.permission.WAKE_LOCK',
      vibrate: 'android.permission.VIBRATE', startAtBoot: 'android.permission.RECEIVE_BOOT_COMPLETED', background: 'android.permission.FOREGROUND_SERVICE_MEDIA_PLAYBACK',
      networkState: 'android.permission.ACCESS_WIFI_STATE', own: 'x.DYNAMIC_RECEIVER_NOT_EXPORTED_PERMISSION' }[id]]).named.some((n) => n.key === `android.perm.${id}`), id);
  }
  // the catalog's strings are untrusted: a short name that isn't an identifier is counted, never shown
  const odd = M.permissionGroups(['evil.perm.<b>hi</b>', 'x.' + 'A'.repeat(65), 'android.permission.\u202eRLO']);
  assert.deepEqual(odd.named, []);
  assert.equal(odd.other, 3);
  // an unusable package never makes a permission "its own"
  assert.deepEqual(M.permissionGroups(['org.a.PERM'], '').named.map((n) => n.id), ['name:PERM']);
  assert.deepEqual(M.permissionGroups(['org.a.PERM'], 'org').named.map((n) => n.id), ['name:PERM']);
  // every key it names has its message in English, Spanish and Portuguese (and the others, i18n-check)
  for (const lang of ['en', 'es', 'pt']) {
    const j = JSON.parse(readFileSync(new URL(`../../assets/locales/${lang}/android.json`, import.meta.url), 'utf8'));
    for (const id of ['notifications', 'wakeLock', 'vibrate', 'startAtBoot', 'background', 'networkState', 'own']) assert.equal(typeof j[`perm.${id}`], 'string', `${lang} ${id}`);
  }
});

t('description blocks and the source link (https only)', () => {
  assert.deepEqual(M.descriptionBlocks('One\ntwo\n\n• a\n• b\n\n\n'), [{ kind: 'text', text: 'One\ntwo' }, { kind: 'list', items: ['a', 'b'] }]);
  assert.equal(M.sourceLink('https://codeberg.org/x/y'), 'https://codeberg.org/x/y');
  for (const bad of ['http://example.org', 'javascript:alert(1)', 'https://', 'https://exa mple.org', 'file:///etc/passwd', 'https://a.org/\u0007', ' https://a.org', null, 'https://a.org/' + 'x'.repeat(2050)]) {
    assert.equal(M.sourceLink(bad), null, String(bad));
  }
});

t('installed: the record, the launcher, updates, removable', () => {
  const rec = M.installedRecord({ 'org.ex.a': { versionCode: 3, repo: 'fdroid', at: 1 }, 'bad pkg': { versionCode: 1 }, 'org.ex.b': null, 'org.ex.c': { versionCode: 'x', repo: 'evil' } });
  assert.deepEqual(rec, { 'org.ex.a': { versionCode: 3, repo: 'fdroid', at: 1 }, 'org.ex.c': { versionCode: 0, repo: '', at: 0 } });
  assert.deepEqual(M.installedRecord('junk'), {});
  const j = M.installedJoin(rec, ['org.ex.l', 'org.ex.a']);
  assert.equal(j['org.ex.l'].versionCode, null);
  assert.equal(j['org.ex.a'].store, true);
  const app = { id: 'org.ex.l', compat: 'native', versionCode: 9 };
  assert.equal(M.actionOf(app, j['org.ex.l'], null, true).id, 'open');     // launcher-only: its version isn't known, never Update
  const list = [{ id: 'org.ex.a', name: 'A', compat: 'native', versionCode: 4 }, { id: 'org.ex.c', name: 'C', compat: 'native', versionCode: 2 },
    { id: 'org.ex.l', name: 'L', compat: 'native', versionCode: 9 }, { id: 'org.ex.arm', name: 'Arm', compat: 'wont-run', versionCode: 9 }];
  assert.deepEqual(M.updatesOf(list, { ...rec, 'org.ex.arm': { versionCode: 1 } }).map((a) => a.id), ['org.ex.a']);
  assert.ok(M.removable('org.ex.a', rec));
  assert.ok(!M.removable('org.ex.l', rec));                                 // not the Store's: no Remove
  for (const sys of ['com.android.settings', 'org.lineageos.jelly', 'org.lordos.launcher', 'android']) assert.ok(!M.removable(sys, { [sys]: { versionCode: 1 } }), sys);
  const byId = new Map(list.map((a) => [a.id, a]));
  const rows = M.installedRows(rec, [{ pkg: 'org.ex.l', name: 'Launcher only', desktopId: 'waydroid.org.ex.l' }, { pkg: 'org.ex.a', name: 'Alpha', desktopId: 'waydroid.org.ex.a' }], byId);
  assert.deepEqual(rows.map((r) => [r.pkg, r.name, r.store, r.update, r.removable]),
    [['org.ex.a', 'Alpha', true, true, true], ['org.ex.c', 'C', true, false, true], ['org.ex.l', 'Launcher only', false, false, false]]);
});

t('error codes → keys, phases', () => {
  assert.equal(M.ERROR_CODES.length, 24);                 // + noUpdateInfo, revoked, tooOld, otherOrigin ("Comerciales")
  assert.equal(M.errorKey('android.otherOrigin'), 'android.err.otherOrigin');
  for (const c of M.ERROR_CODES) assert.equal(M.errorKey(c), `android.err.${c.slice(8)}`);
  assert.equal(M.errorKey('android.whatever'), 'android.err.other');
  assert.equal(M.errorKey('fetch.net'), 'android.err.other');
  assert.equal(M.errorKey(''), 'android.err.other');
  assert.equal(M.errorKey(undefined), 'android.err.other');
  assert.equal(M.phaseKey('download'), 'android.phase.download');
  assert.equal(M.phaseKey('nope'), 'android.phase.waiting');
});

t('job events: progress, phases, the end', () => {
  let r = M.applyEvents({}, [{ job: 7, kind: 'install', pkg: 'org.ex.a', state: 'progress', phase: 'download', pct: 12.6 }]);
  assert.deepEqual(r.jobs, { 'org.ex.a': { job: 7, kind: 'install', phase: 'download', pct: 13 } });
  assert.deepEqual(r.ended, []);
  const before = r.jobs;
  r = M.applyEvents(before, [{ job: 7, kind: 'install', pkg: 'org.ex.a', state: 'progress', phase: 'download', pct: 13 }]);
  assert.equal(r.jobs, before, 'nothing changed: the same object');
  r = M.applyEvents(before, [{ job: 7, kind: 'install', pkg: 'org.ex.a', state: 'progress', phase: 'verify' }]);
  assert.equal(r.jobs['org.ex.a'].phase, 'verify');
  assert.equal(r.jobs['org.ex.a'].pct, 0);
  assert.equal(before['org.ex.a'].phase, 'download', 'the old object is untouched');
  r = M.applyEvents(r.jobs, [{ job: 7, kind: 'install', pkg: 'org.ex.a', state: 'failed', error: 'android.apkMismatch' }, { job: 9, kind: 'asset', state: 'done', file: '/x/y.png' },
    { job: 10, kind: 'refresh', state: 'progress' }, null, { job: 11, kind: 'install', pkg: '../x', state: 'progress' }]);
  assert.deepEqual(r.jobs, {});
  assert.deepEqual(r.ended.map((e) => [e.job, e.kind, e.ok, e.error, e.file]), [[7, 'install', false, 'android.apkMismatch', ''], [9, 'asset', true, '', '/x/y.png']]);
  // a removal started before the Store opened: it shows when its events come
  r = M.applyEvents({}, [{ job: 3, kind: 'remove', pkg: 'org.ex.b', state: 'progress', pct: 500 }]);
  assert.deepEqual(r.jobs['org.ex.b'], { job: 3, kind: 'remove', phase: 'waiting', pct: 100 });
  assert.deepEqual(M.applyEvents(undefined, 'junk'), { jobs: {}, ended: [] });
});

t('an unconfirmed install checked again', () => {
  const msg = { pkg: 'org.example.app', ok: false, key: 'android.err.installUnconfirmed', code: 'android.installUnconfirmed' };
  assert.deepEqual(M.unconfirmedSettled(msg, false, ['org.example.app']), { pkg: 'org.example.app', ok: true, key: 'android.done.installed' });
  assert.equal(M.unconfirmedSettled(msg, false, []), null);                          // not there yet: the message stays
  assert.equal(M.unconfirmedSettled(msg, true, ['org.example.app']), null);          // an update: its entry was there already
  assert.equal(M.unconfirmedSettled({ ...msg, code: 'android.installFailed' }, false, ['org.example.app']), null);
  assert.equal(M.unconfirmedSettled({ ...msg, ok: true }, false, ['org.example.app']), null);
  assert.equal(M.unconfirmedSettled(null, false, ['org.example.app']), null);
  assert.equal(M.unconfirmedSettled({ ...msg, pkg: 'bad' }, false, ['bad']), null);
});

t('the catalog is fetched again after a day', () => {
  const repos = [{ id: 'fdroid', on: true, updated: 5 }, { id: 'izzyondroid', on: false, updated: 0 }];
  const day = M.REFRESH_EVERY;
  assert.equal(M.refreshDue(repos, 1000, 1000 + day - 1), false);
  assert.equal(M.refreshDue(repos, 1000, 1000 + day), true);
  assert.equal(M.refreshDue(repos, 0, 5), true);                                       // never fetched in this home
  assert.equal(M.refreshDue([{ id: 'fdroid', on: true, updated: 0 }], 1000, 1001), true);  // a repository on with nothing accepted
  assert.equal(M.refreshDue([{ id: 'fdroid', on: false, updated: 0 }], 0, 5), false);     // every repository off: nothing
  assert.equal(M.refreshDue(null, 0, 5), false);
});

t('an empty catalog while lord-server reads its cache (ws237: nothing after login)', () => {
  assert.equal(M.catalogPending([{ id: 'fdroid', on: true, updated: 5 }]), true);           // fetched before: a load comes
  assert.equal(M.catalogPending([{ id: 'fdroid', on: true, updated: 0 }]), false);          // never fetched: empty is the answer
  assert.equal(M.catalogPending([{ id: 'fdroid', on: false, updated: 5 }]), false);         // off: nothing to read
  assert.equal(M.catalogPending(null), false);
  // the Store waits for the load only until one ended: an empty cache shows the empty catalog, not "Loading…" for ever
  const on = [{ id: 'fdroid', on: true, updated: 5 }];
  assert.equal(M.awaitLoad(0, on, false, false), true);                                   // nothing yet: wait for it
  assert.equal(M.awaitLoad(0, on, true, false), false);                                   // already waiting
  assert.equal(M.awaitLoad(0, on, false, true), false);                                   // a load ended with no rows
  assert.equal(M.awaitLoad(12, on, false, false), false);                                 // rows came
  assert.equal(M.awaitLoad(0, [{ id: 'fdroid', on: true, updated: 0 }], false, false), false);
  // its end reaches the Store: a "load" event ends like any job (applyEvents), with no package
  const r = M.applyEvents({}, [{ job: 9, kind: 'load', state: 'done' }]);
  assert.deepEqual(r.jobs, {});
  assert.equal(r.ended.length, 1);
  assert.equal(r.ended[0].kind, 'load');
  assert.equal(r.ended[0].ok, true);
});

t('a removed app\'s entry still listed: lord-droid-wm asked again every 2 s for a minute (R-2)', () => {
  const g = M.goneAdd([], 'org.example.app', 10000);
  const listed = ['org.example.app', 'org.example.other'];
  assert.equal(M.goneAskDue(g, listed, 0, 10000), true);                               // never asked: at once
  assert.equal(M.goneAskDue(g, listed, 10000, 10000 + M.GONE_ASK_MS - 1), false);      // not more often than every 2 s
  assert.equal(M.goneAskDue(g, listed, 10000, 10000 + M.GONE_ASK_MS), true);
  assert.equal(M.goneAskDue(g, ['org.example.other'], 0, 12000), false);               // its entry went: nothing to ask
  assert.equal(M.goneAskDue(g, listed, 0, 10000 + M.GONE_ASK_FOR_MS), false);          // a minute after: the 20 s pass
  assert.equal(M.goneAskDue([], listed, 0, 12000), false);
  assert.equal(M.goneAskDue(undefined, undefined, 0, 12000), false);
  // a removal at 0, its entry gone from Android's list at 7 s: the asks every 2 s find it by 8 s (QA: still there at 30 s)
  let last = 0, asks = [], entry = true;
  for (let now = 2000; now <= 30000 && entry; now += 2000) {
    if (M.goneAskDue(M.goneAdd([], 'org.example.app', 1), entry ? ['org.example.app'] : [], last, now)) { last = now; asks.push(now); if (now >= 7000) entry = false; }
  }
  assert.deepEqual(asks, [2000, 4000, 6000, 8000]);
});

t('removed apps whose launcher entry is still listed (ws235 ghost row)', () => {
  let g = M.goneAdd([], 'org.example.app', 1000);
  assert.deepEqual(g, [{ pkg: 'org.example.app', at: 1000 }]);
  assert.ok(M.isGone(g, 'org.example.app') && !M.isGone(g, 'org.example.other'));
  assert.deepEqual(M.goneAdd(g, 'bad name', 5), g);                                   // junk never added
  assert.equal(M.goneAdd(g, 'org.example.app', 2000).length, 1);                      // once per package
  // still listed: kept (the same array); the entry went: dropped; too old: dropped (shown again)
  assert.equal(M.goneAfter(g, ['org.example.app'], 5000), g);
  assert.deepEqual(M.goneAfter(g, [], 5000), []);
  assert.deepEqual(M.goneAfter(g, ['org.example.app'], 1000 + M.GONE_MS), []);
  // installed again: no longer gone
  assert.deepEqual(M.goneDrop(g, 'org.example.app'), []);
  assert.equal(M.goneDrop(g, 'org.example.other'), g);
  assert.equal(M.goneAdd(null, 'org.example.app', 1).length, 1);
  let many = [];
  for (let i = 0; i < 80; i++) many = M.goneAdd(many, `org.example.a${i}`, i);
  assert.equal(many.length, 64);
});

t('the pictures queue: an open page first, cards that left dropped (ws235 slow pages)', () => {
  let q = [];
  for (const k of ['c1', 'c2', 'c3']) q = M.assetEnqueue(q, k);
  assert.deepEqual(q.map((x) => x.key), ['c1', 'c2', 'c3']);
  assert.equal(M.assetEnqueue(q, 'c2'), q);                                          // asked twice: once
  q = M.assetEnqueue(q, 'icon', true);
  q = M.assetEnqueue(q, 'shot0', true);
  assert.deepEqual(q.map((x) => x.key), ['icon', 'shot0', 'c1', 'c2', 'c3']);        // the page's, in order, before the cards'
  q = M.assetEnqueue(q, 'c3', true);                                                // a card's key the page wants too
  assert.deepEqual(q.map((x) => x.key), ['icon', 'shot0', 'c3', 'c1', 'c2']);
  assert.equal(M.assetEnqueue(q, 'c3'), q);                                          // never moved back
  q = M.assetDequeue(q, 'c1');
  assert.deepEqual(q.map((x) => x.key), ['icon', 'shot0', 'c3', 'c2']);
  assert.equal(M.assetDequeue(q, 'nope'), q);
  // the cards' share is 3 at a time; a page's picture still starts with 3 (up to 6) running
  assert.ok(M.assetMayStart(q, M.ASSET_RUN) && !M.assetMayStart(q, M.ASSET_RUN_PAGE));
  const cards = M.assetEnqueue([], 'c9');
  assert.ok(M.assetMayStart(cards, M.ASSET_RUN - 1) && !M.assetMayStart(cards, M.ASSET_RUN));
  assert.ok(!M.assetMayStart([], 0));
});

t('lord-droid-wm\'s English Comment= said by LordOS instead (ws235)', () => {
  assert.deepEqual(M.androidCommentKey('Android app (me.hackerchick.catima)', { pkg: 'me.hackerchick.catima' }), { key: 'android.app.comment', vars: { pkg: 'me.hackerchick.catima' } });
  assert.deepEqual(M.androidCommentKey('', { pkg: 'org.example.app' }), { key: 'android.app.comment', vars: { pkg: 'org.example.app' } });
  assert.equal(M.androidCommentKey('A loyalty card wallet', { pkg: 'me.hackerchick.catima' }), null);              // the app's own stays
  assert.equal(M.androidCommentKey('Android app (org.other.app)', { pkg: 'me.hackerchick.catima' }), null);        // not its own line
  assert.deepEqual(M.androidCommentKey('Android apps on LordOS', { main: true }), { key: 'android.app.mainComment', vars: {} });
  assert.equal(M.androidCommentKey('Android app (x.y)', null), null);
});

t('category names: the index\'s translation, else LordOS\'s for a known id, else the index\'s English (ws235)', () => {
  const own = (k) => ({ 'android.cat.games': 'Juegos', 'android.cat.office': 'Oficina', 'android.cat.push': 'Notificaciones push' }[k] || '');
  const names = { Games: 'Games', Office: 'office', Connectivity: 'Conectividad', 'Action Game': 'Juegos de acción', Push: 'Push', Weird: 'Weird' };
  assert.equal(M.categoryName('Games', names, 'es', own), 'Juegos');                     // IzzyOnDroid: English only
  assert.equal(M.categoryName('Office', names, 'es', own), 'Oficina');                   // the same word, other case
  assert.equal(M.categoryName('Push', names, 'es', own), 'Notificaciones push');
  assert.equal(M.categoryName('Connectivity', names, 'es', own), 'Conectividad');        // the index's own translation wins
  assert.equal(M.categoryName('Action Game', names, 'es', own), 'Juegos de acción');
  assert.equal(M.categoryName('Weird', names, 'es', own), 'Weird');                      // unknown id: the index's English
  assert.equal(M.categoryName('Food', names, 'es', own), 'Food');                        // no LordOS text: the id
  assert.equal(M.categoryName('Games', names, 'en', own), 'Games');                      // English: the index's
  assert.equal(M.categoryName('constructor', {}, 'es', own), 'constructor');             // never Object's own members
  const all = M.categoryNames(names, ['Games', 'Money'], 'es', own);
  assert.equal(all.Games, 'Juegos');
  assert.equal(all.Money, 'Money');
  assert.ok(Object.values(M.CATEGORY_KEYS).every((k) => /^[a-z][A-Za-z]+$/.test(k)) && Object.keys(M.CATEGORY_KEYS).length === 27);
  // every key has its English text (i18n-check makes every other language have it too)
  const en = JSON.parse(readFileSync(new URL('../../assets/locales/en/android.json', import.meta.url), 'utf8'));
  assert.deepEqual(Object.values(M.CATEGORY_KEYS).filter((k) => !en[`cat.${k}`]), []);
});

// ---- "Comerciales" (C8, approved 2026-12-08): official vendor APKs from the list LordOS signs ----
const commRow = (id, c = {}) => ({ repo: 'commercial', id, name: 'Signal', summary: 'A messenger', icon: true, categories: [], license: '', author: 'Signal Messenger, LLC',
  added: 0, updated: 1796688000000, source: '', web: '', versions: [],
  commercial: { vendor: 'Signal Messenger, LLC', trademark: 'Signal Technology Foundation', host: 'updates.signal.org', gms: 'none', gmsReason: '',
    fixed: false, latest: '8.37.3', update: false, installedSha: '', installedHost: '', ...c } });
const fdRow = (id, code) => ({ repo: 'fdroid', id, name: 'NewPipe', summary: '', icon: false, categories: ['Multimedia'], license: 'GPL-3.0', author: 'x', added: 1, updated: 2,
  source: '', web: '', versions: [{ code, name: `v${code}`, minSdk: 21, targetSdk: 34, abis: [], size: 100, added: 1, anti: [], beta: false, permissions: [] }] });

t('commercial rows', () => {
  assert.ok(M.REPOS.includes('commercial') && M.repoOk('commercial'));
  const a = M.adaptRow(commRow('org.thoughtcrime.securesms'));
  assert.equal(a.compat, 'native');
  assert.equal(a.versionCode, 0);                       // always the latest: the version is the verified APK's
  assert.equal(a.versionName, '8.37.3');
  assert.deepEqual(a.permissions, []);
  assert.ok(M.isCommercial(a));
  assert.deepEqual(M.commercialLines(a).map((l) => l.key), ['android.comm.vendor', 'android.comm.host', 'android.comm.trademark']);
  assert.deepEqual(M.commercialLines(a)[2].vars, { name: 'Signal', owner: 'Signal Technology Foundation' });
  // no trademark owner: no trademark line
  assert.deepEqual(M.commercialLines(M.adaptRow(commRow('org.a.b', { trademark: '' }))).map((l) => l.key), ['android.comm.vendor', 'android.comm.host']);
  // junk from the native side is dropped, never shown
  const j = M.adaptRow(commRow('org.a.b', { host: 'evil.org/<x>', gms: 'maybe', installedSha: 'xyz', latest: 7 }));
  assert.equal(j.commercial.host, '');
  assert.equal(j.commercial.gms, 'none');
  assert.equal(j.commercial.installedSha, '');
  assert.equal(j.versionName, '');
  assert.equal(M.adaptRow({ ...commRow('org.a.b'), repo: 'elsewhere' }), null);
});

t('commercial badges and version', () => {
  assert.equal(M.gmsBadge(M.adaptRow(commRow('org.a.b'))), null);
  assert.equal(M.gmsBadge(M.adaptRow(commRow('org.a.b', { gms: 'push' }))).key, 'android.comm.gmsPush');
  assert.equal(M.gmsBadge(M.adaptRow(commRow('org.a.b', { gms: 'required' }))).key, 'android.comm.gmsRequired');
  assert.equal(M.gmsBadge(M.adaptRow(commRow('org.a.b', { gms: 'required' })), true).key, 'android.comm.gmsMicrog');
  assert.equal(M.gmsBadge(M.adaptRow(fdRow('org.a.b', 1))), null);
  assert.deepEqual(M.commercialVersion(M.adaptRow(commRow('org.a.b'))), { key: 'android.comm.latest', vars: { version: '8.37.3' } });
  assert.equal(M.commercialVersion(M.adaptRow(commRow('org.a.b', { latest: '', fixed: true }))).key, 'android.comm.afterDownload');
  assert.equal(M.commercialVersion(M.adaptRow(commRow('org.a.b', { latest: '' }))).key, 'android.comm.noInfo');
});

t('commercial updates come from their own origin', () => {
  // NewPipe in F-Droid (code 990) and in the commercial list: installed from the commercial list, F-Droid's newer code
  // must not offer an update (another signer); the commercial row's own flag decides
  const list = M.storeList([fdRow('org.schabi.newpipe', 990), commRow('org.schabi.newpipe', { update: false })], M.DEVICE, null);
  assert.equal(list.length, 1);
  const card = list[0];
  assert.equal(card.repo, 'fdroid');
  assert.deepEqual(card.alsoIn, ['commercial']);
  assert.equal(M.forOrigin(card, 'commercial').repo, 'commercial');
  const rec = { 'org.schabi.newpipe': { versionCode: 900, repo: 'commercial', at: 1 } };
  assert.deepEqual(M.updatesOf(list, rec), []);
  assert.equal(M.actionOf(card, rec['org.schabi.newpipe'], null, true).id, 'open');
  const list2 = M.storeList([fdRow('org.schabi.newpipe', 990), commRow('org.schabi.newpipe', { update: true })], M.DEVICE, null);
  assert.equal(M.updatesOf(list2, rec).length, 1);
  assert.equal(M.actionOf(list2[0], rec['org.schabi.newpipe'], null, true).id, 'update');
  assert.equal(M.updateTarget(list2[0], rec['org.schabi.newpipe']).repo, 'commercial');
  // installed from F-Droid: F-Droid's code decides, as before
  const recF = { 'org.schabi.newpipe': { versionCode: 900, repo: 'fdroid', at: 1 } };
  assert.equal(M.updatesOf(list, recF).length, 1);
  const rows = M.installedRows(rec, [], new Map(list2.map((x) => [x.id, x])));
  assert.equal(rows[0].update, true);
  assert.equal(rows[0].target.repo, 'commercial');
});

t('a row of another origin than the one the app came from: "Installed from", Open, never Install or Update', () => {
  // NewPipe in F-Droid and the commercial list; under each chip a card is that origin's row alone (originRows)
  const both = (update) => M.storeList([fdRow('org.schabi.newpipe', 990), commRow('org.schabi.newpipe', { update })], M.DEVICE, null);
  const recF = { versionCode: 900, repo: 'fdroid', at: 1 }, recC = { versionCode: 900, repo: 'commercial', at: 1 };
  const comm = M.originRows(both(true), 'commercial'), fd = M.originRows(both(true), 'fdroid');
  assert.deepEqual([comm.length, comm[0].repo, comm[0].alt.length, comm[0].alsoIn.length], [1, 'commercial', 0, 0]);
  assert.deepEqual([fd.length, fd[0].repo, fd[0].alt.length], [1, 'fdroid', 0]);          // the chip's own row has no alt either
  assert.deepEqual(M.originRows(both(true), null), both(true));
  // installed from F-Droid, seen under Vendor apps (the commercial row says update: true): Open with where it came from
  assert.deepEqual(M.actionOf(comm[0], recF, null, true), { id: 'other', key: 'android.action.open', from: 'fdroid' });
  assert.equal(M.otherOrigin(comm[0], recF), 'fdroid');
  // installed from Vendor apps, seen under F-Droid (F-Droid's code is newer): the same, never F-Droid's Update
  assert.deepEqual(M.actionOf(fd[0], recC, null, true), { id: 'other', key: 'android.action.open', from: 'commercial' });
  // the row of its own origin, and the All card (alt holds the other origin's row): no line; updates as before
  assert.equal(M.otherOrigin(comm[0], recC), '');
  assert.equal(M.actionOf(comm[0], recC, null, true).id, 'update');
  assert.equal(M.otherOrigin(both(true)[0], recC), '');
  assert.equal(M.actionOf(both(true)[0], recC, null, true).id, 'update');
  assert.equal(M.actionOf(both(false)[0], recF, null, true).id, 'update');
  // an app only one origin lists now (F-Droid off), installed from the other one
  const lone = M.storeList([commRow('org.schabi.newpipe', { update: true })], M.DEVICE, null)[0];
  assert.equal(M.actionOf(lone, recF, null, true).id, 'other');
  // nothing to say: a launcher-only entry (no record origin), no record, a running job, Android off
  assert.equal(M.otherOrigin(comm[0], { versionCode: null }), '');
  assert.equal(M.actionOf(comm[0], { versionCode: null }, null, true).id, 'open');
  assert.equal(M.actionOf(comm[0], null, null, true).id, 'install');
  assert.equal(M.actionOf(comm[0], recF, { kind: 'install' }, true).id, 'busy');
  assert.equal(M.actionOf(comm[0], recF, null, false).id, 'turn-on');
  assert.equal(M.otherOrigin(null, recF), '');
  // F-Droid and IzzyOnDroid (lord-server lets one update the other): under the F-Droid chip an app IzzyOnDroid installed
  // says so with Open, as before it offered nothing from F-Droid; the All card still updates it from IzzyOnDroid
  const fi = M.storeList([fdRow('org.ex.izzy', 5), { ...fdRow('org.ex.izzy', 6), repo: 'izzyondroid' }], M.DEVICE, null);
  const recI = { versionCode: 4, repo: 'izzyondroid', at: 1 };
  assert.equal(M.actionOf(M.originRows(fi, 'fdroid')[0], recI, null, true).from, 'izzyondroid');
  assert.equal(M.actionOf(fi[0], recI, null, true).id, 'update');
  assert.equal(M.updateTarget(fi[0], recI).repo, 'izzyondroid');
  // the owner line claims no trademark (seven vendors publish none; the list's owner may be only a legal entity)
  const enA = JSON.parse(readFileSync(new URL('../../assets/locales/en/android.json', import.meta.url), 'utf8'));
  assert.ok(!/trademark/i.test(enA['comm.trademark']) && enA['comm.trademark'].includes('{owner}'));
  // its text in every language, with the origin's name
  for (const l of readdirSync(new URL('../../assets/locales/', import.meta.url))) {
    const s = JSON.parse(readFileSync(new URL(`../../assets/locales/${l}/android.json`, import.meta.url), 'utf8'))['action.installedFrom'];
    assert.ok(s && s.includes('{origin}'), l);
  }
});

t('commercial in the home and the errors', () => {
  const list = M.storeList([fdRow('org.a.one', 1), commRow('org.b.two'), commRow('org.c.three')], M.DEVICE, null);
  assert.deepEqual(M.originCounts(list), { fdroid: 1, commercial: 2 });
  assert.equal(M.inOrigin(list, 'commercial').length, 2);
  assert.equal(M.inOrigin(list, null).length, 3);
  assert.ok(M.recentlyUpdated(list).every((a) => a.repo !== 'commercial'));       // the list's date isn't the app's
  // the commercial switch off: its rows go
  assert.equal(M.storeList([commRow('org.b.two')], M.DEVICE, [{ id: 'commercial', on: false }]).length, 0);
  for (const c of ['noUpdateInfo', 'revoked', 'tooOld']) assert.equal(M.errorKey(`android.${c}`), `android.err.${c}`);
  assert.equal(M.phaseKey('fetch'), 'android.phase.fetch');
  assert.equal(M.phaseKey('check'), 'android.phase.check');
  // no commercial list published yet (no date): never a refresh on every page
  const reps = [{ id: 'fdroid', on: true, updated: 5 }, { id: 'commercial', on: true, updated: 0 }];
  assert.equal(M.refreshDue(reps, 1000, 2000), false);
  assert.equal(M.refreshDue([{ id: 'fdroid', on: true, updated: 0 }], 1000, 2000), true);
  const en = JSON.parse(readFileSync(new URL('../../assets/locales/en/android.json', import.meta.url), 'utf8'));
  for (const k of ['origin.commercial', 'store.from.commercial', 'store.repoHint.commercial', 'comm.vendor', 'comm.host', 'comm.trademark',
    'comm.gmsPush', 'comm.gmsRequired', 'comm.gmsMicrog', 'comm.latest', 'comm.afterDownload', 'comm.noInfo', 'comm.installedSha',
    'err.noUpdateInfo', 'err.revoked', 'err.tooOld', 'phase.fetch', 'phase.check', 'store.originAll', 'store.repoExpired']) assert.ok(en[k], k);
});

t('a removed app installed again outside the Store shows once Android was asked twice (ws240 e2e, 10-min hide)', () => {
  const g = M.goneAdd([], 'org.example.app', 1000);
  // no pass over Android's apps since the removal (Android paused or stopped): still hidden
  assert.equal(M.goneAfter(g, ['org.example.app'], 60000, []), g);
  assert.equal(M.goneAfter(g, ['org.example.app'], 60000, [500, 900]), g);           // asks before the removal don't count
  // one pass: not yet (its entry may be on its way out)
  assert.equal(M.goneAfter(g, ['org.example.app'], 60000, [1200]), g);
  // two passes, the last GONE_SETTLE_MS ago: the entry is Android's again, shown
  assert.deepEqual(M.goneAfter(g, ['org.example.app'], 21200 + M.GONE_SETTLE_MS, [1200, 21200]), []);
  assert.equal(M.goneAfter(g, ['org.example.app'], 21200 + M.GONE_SETTLE_MS - 1, [1200, 21200]), g);
  assert.ok(!M.goneSettled(1000, [1000, 2000], 2000 + M.GONE_SETTLE_MS));               // two quick passes: not before GONE_MIN_MS
  assert.ok(M.goneSettled(1000, [1000, 2000], 1000 + M.GONE_MIN_MS));
  assert.ok(!M.goneSettled(1000, [2000], 99999));
  assert.ok(!M.goneSettled(1000, null, 99999));
  // the entry went away: dropped whatever the passes
  assert.deepEqual(M.goneAfter(g, [], 2000, []), []);
});

t("an install's launcher entry awaited before Android stops (ws240 e2e)", () => {
  let p = M.pendingAdd([], 'org.example.app', 1000);
  assert.deepEqual(p, [{ pkg: 'org.example.app', at: 1000 }]);
  assert.ok(M.isPending(p, 'org.example.app') && !M.isPending(p, 'org.other'));
  assert.equal(M.pendingAdd(p, 'org.example.app', 2000), p);
  assert.equal(M.pendingAdd(p, 'bad name', 2000), p);
  assert.equal(M.pendingAfter(p, ['org.other'], 2000), p);
  assert.deepEqual(M.pendingAfter(p, ['org.example.app'], 2000), []);
  // an app with no launcher screen never gets an entry: it stops being awaited after PENDING_MS
  assert.deepEqual(M.pendingAfter(p, [], 1000 + M.PENDING_MS), []);
  assert.deepEqual(M.pendingDrop(p, 'org.example.app'), []);
  assert.equal(M.pendingDrop(p, 'org.other'), p);
  assert.deepEqual(M.pendingAfter(null, [], 0), []);
});

t('reinstalled while the old launcher entry is listed: not the new install\'s (ws242 e2e)', () => {
  let st = ['org.example.app'];
  assert.equal(M.staleAfter(st, ['org.example.app']), st);                       // still listed: still the old one
  assert.deepEqual(M.freshPkgs(['org.example.app', 'org.other'], st), ['org.other']);
  const p = M.pendingAdd([], 'org.example.app', 1000);
  assert.equal(M.pendingAfter(p, M.freshPkgs(['org.example.app'], st), 2000), p);   // the old entry doesn't end the wait
  st = M.staleAfter(st, []);                                                      // gone once: a listing counts again
  assert.deepEqual(st, []);
  assert.deepEqual(M.pendingAfter(p, M.freshPkgs(['org.example.app'], st), 3000), []);
  assert.deepEqual(M.staleAfter(null, []), []);
});

t('"Android is not running" goes once Android runs again (ws240 e2e)', () => {
  const nr = { pkg: 'org.example.app', ok: false, key: 'android.err.notRunning', code: 'android.notRunning' };
  assert.equal(M.msgAfterStart(nr, true), null);
  assert.equal(M.msgAfterStart(nr, false), nr);
  const other = { pkg: 'org.example.app', ok: false, key: 'android.err.net', code: 'android.net' };
  assert.equal(M.msgAfterStart(other, true), other);
  const done = { pkg: 'org.example.app', ok: true, key: 'android.done.installed' };
  assert.equal(M.msgAfterStart(done, true), done);
  assert.equal(M.msgAfterStart(null, true), null);
});

t('one name for an app in the Store (ws240 e2e: Bubble and Nivel)', () => {
  const app = { id: 'org.woheller69.level', name: 'Bubble' };
  assert.equal(M.shownName('org.woheller69.level', {}, app), 'Bubble');                    // not installed: the catalog's
  let labels = M.labelsAfter({}, [{ pkg: 'org.woheller69.level', name: 'Nivel' }, { pkg: 'bad name', name: 'x' }, { pkg: 'org.a.b', name: '' }]);
  assert.deepEqual(labels, { 'org.woheller69.level': 'Nivel' });
  assert.equal(M.shownName('org.woheller69.level', labels, app), 'Nivel');                // installed: its own label
  assert.equal(M.labelsAfter(labels, [{ pkg: 'org.woheller69.level', name: 'Nivel' }]), labels);
  assert.equal(M.labelsAfter(labels, []), labels);                                        // removed: still named so
  assert.equal(M.shownName('org.x.y', labels, null), 'org.x.y');
  assert.equal(M.shownName('org.x.y', null, { name: 'X' }), 'X');
  // Store → Installed and Updates: the row of an app whose entry is hidden still carries its own label
  const rows = M.installedRows({ 'org.woheller69.level': { versionCode: 34, repo: 'fdroid' } }, [], new Map([['org.woheller69.level', { ...app, versionCode: 35, repo: 'fdroid' }]]), undefined, labels);
  assert.equal(rows[0].name, 'Nivel');
  const rows2 = M.installedRows({ 'org.woheller69.level': { versionCode: 34, repo: 'fdroid' } }, [], new Map([['org.woheller69.level', app]]));
  assert.equal(rows2[0].name, 'Bubble');
});

t('QA ws243: an exact package id or name ranks first in the search', () => {
  const l = [
    { id: 'org.localtube', name: 'LocalTube', summary: 'A frontend like org.schabi.newpipe', author: '' },
    { id: 'org.schabi.newpipe', name: 'NewPipe', summary: 'YouTube frontend', author: '' },
    { id: 'org.schabi.newpipe.legacy', name: 'NewPipe Legacy', summary: '', author: '' },
  ];
  const ids = (q) => M.rankSearch(M.searchApps(l, q), q).map((a) => a.id);
  assert.deepEqual(ids('org.schabi.newpipe'), ['org.schabi.newpipe', 'org.schabi.newpipe.legacy', 'org.localtube']);
  assert.deepEqual(ids('  NEWPIPE '), ['org.schabi.newpipe', 'org.schabi.newpipe.legacy', 'org.localtube']);
  // names that start with the query before the rest; otherwise the order given (stable)
  assert.deepEqual(ids('frontend'), ['org.localtube', 'org.schabi.newpipe']);
  assert.deepEqual(M.rankSearch(l, '').map((a) => a.id), l.map((a) => a.id));
  assert.deepEqual(M.rankSearch(null, 'x'), []);
  // two apps with the same exact name keep their order; an id prefix outranks a match in the summary only
  const d = [{ id: 'org.b.app', name: 'Notes', summary: '' }, { id: 'org.a.app', name: 'Notes', summary: '' },
    { id: 'org.z', name: 'Z', summary: 'org.a is great' }, { id: 'org.a.tool', name: 'Tool', summary: '' }];
  assert.deepEqual(M.rankSearch(d, 'notes').map((a) => a.id), ['org.b.app', 'org.a.app', 'org.z', 'org.a.tool']);
  assert.deepEqual(M.rankSearch(d, 'org.a').map((a) => a.id), ['org.a.app', 'org.a.tool', 'org.b.app', 'org.z']);
});

t("QA ws243: Android's own apps (its Settings) are not counted as installed", () => {
  const rec = { 'org.ex.a': { versionCode: 1, repo: 'fdroid' } };
  const launcher = [{ pkg: 'com.android.settings', name: 'Android settings', desktopId: 'waydroid.com.android.settings' },
    { pkg: 'org.lineageos.jelly', name: 'Browser', desktopId: 'waydroid.org.lineageos.jelly' },
    { pkg: 'org.ex.a', name: 'Alpha', desktopId: 'waydroid.org.ex.a' }, { pkg: 'org.ex.out', name: 'Outside', desktopId: 'waydroid.org.ex.out' }];
  // org.lineageos.jelly is the image's browser; a person's app under a system-like prefix stays (review of #433)
  const own = [...launcher, { pkg: 'com.android.keepass', name: 'KeePassDroid', desktopId: 'waydroid.com.android.keepass' },
    { pkg: 'androidx.demo', name: 'Demo', desktopId: 'waydroid.androidx.demo' }, { pkg: 'com.androidfoo.app', name: 'Foo', desktopId: 'waydroid.com.androidfoo.app' }];
  assert.deepEqual(M.installedRows(rec, own, null).map((r) => r.pkg).sort(), ['androidx.demo', 'com.android.keepass', 'com.androidfoo.app', 'org.ex.a', 'org.ex.out']);
  // the Store's own record keeps its row even under an image id
  assert.ok(M.installedRows({ 'com.android.settings': { versionCode: 1, repo: 'fdroid' } }, launcher, null).some((r) => r.pkg === 'com.android.settings'));
  assert.ok(M.imageApp('com.android.settings') && !M.imageApp('com.android.keepass') && !M.imageApp('com.android'));
  assert.ok(M.systemPkg('com.android.settings') && M.systemPkg('android') && !M.systemPkg('org.schabi.newpipe') && !M.systemPkg('androidx.demo'));
});

t("QA ws243: the loading window says the app didn't open while Android is running", () => {
  assert.deepEqual(M.failedKeys(true, 'unknown'), { title: 'shell.android.appNotOpened', hint: 'shell.android.appNotOpenedHint' });
  assert.equal(M.failedKeys(false, 'running').title, 'shell.android.appNotOpened');
  for (const p of ['off', 'starting', 'failed', 'junk', undefined]) assert.equal(M.failedKeys(false, p).title, 'shell.android.loadingFailed', String(p));
  assert.equal(M.failedKeys(undefined, undefined).hint, 'shell.android.loadingFailedHint');
  // the bridge's "failed" wins over a container still running (review of #433)
  assert.equal(M.failedKeys(true, 'failed').title, 'shell.android.loadingFailed');
  // C-1: lord-droid-wm saw the app close as it opened: the same title, the hint says so; never when Android itself is down
  assert.deepEqual(M.failedKeys(true, 'unknown', true), { title: 'shell.android.appNotOpened', hint: 'shell.android.appClosedHint' });
  assert.equal(M.failedKeys(false, 'off', true).hint, 'shell.android.loadingFailedHint');
  assert.equal(M.failedKeys(true, 'unknown', 'yes').hint, 'shell.android.appNotOpenedHint');
  assert.equal(M.SHOWN_MIN_MS, 1000);
});

// ---- QA Round 8 (Android 17): which Android window comes to the front ----
t('QA Round 8 L-1: opening an Android app again brings its open window forward', () => {
  const settings = { id: 'settings', app: 'settings', desktop: 1 };
  const markor = { id: 'linux#94', app: 'linux', desktop: 1, args: { surface: 94, appId: 'waydroid.net.gsantner.markor' } };
  const rec = { id: 'linux#90', app: 'linux', desktop: 1, args: { surface: 90, appId: 'waydroid.org.fossify.voicerecorder' } };
  // QA's repro: Markor open, then Settings in front of it; the launcher's Markor finds Markor's window, not the recorder's
  assert.equal(M.androidWindowToRaise([rec, markor, settings], 'waydroid.net.gsantner.markor', 1)?.id, 'linux#94');
  assert.equal(M.androidWindowToRaise([rec, markor, settings], 'waydroid.org.fossify.voicerecorder', 1)?.id, 'linux#90');
  // not open: nothing to raise (the launch opens it); never a notice, a floating window, a native window or a stray id
  assert.equal(M.androidWindowToRaise([rec, settings], 'waydroid.net.gsantner.markor', 1), null);
  assert.equal(M.androidWindowToRaise([{ ...markor, args: { ...markor.args, notice: true } }], 'waydroid.net.gsantner.markor', 1), null);
  assert.equal(M.androidWindowToRaise([{ ...markor, pip: { x: 0, y: 0, w: 1, h: 1 } }], 'waydroid.net.gsantner.markor', 1), null);
  assert.equal(M.androidWindowToRaise([{ id: 'markor', app: 'markor', desktop: 1 }], 'waydroid.net.gsantner.markor', 1), null);
  assert.equal(M.androidWindowToRaise([markor], 'waydroid.', 1), null);
  assert.equal(M.androidWindowToRaise([markor], 'net.gsantner.markor', 1), null);
  assert.equal(M.androidWindowToRaise(null, 'waydroid.net.gsantner.markor', 1), null);
  // two windows of the app: the one on this desktop, a shown one before a minimized one (as the Dock)
  const m2 = { ...markor, id: 'linux#95', args: { ...markor.args, surface: 95 }, desktop: 2 };
  const mMin = { ...markor, id: 'linux#96', args: { ...markor.args, surface: 96 }, minimized: true };
  assert.equal(M.androidWindowToRaise([markor, m2], 'waydroid.net.gsantner.markor', 1)?.id, 'linux#94');
  assert.equal(M.androidWindowToRaise([markor, mMin], 'waydroid.net.gsantner.markor', 1)?.id, 'linux#94');
  assert.equal(M.androidWindowToRaise([m2], 'waydroid.net.gsantner.markor', 1)?.id, 'linux#95');
});

t('QA Round 8 Z-1: a late raise of the previous Android window is dropped, any other raise goes on', () => {
  const ff = { id: 'linux#33', args: { surface: 33, appId: 'waydroid.org.mozilla.firefox' } };
  const rec = { id: 'linux#36', args: { surface: 36, appId: 'waydroid.org.fossify.voicerecorder' } };
  const chromium = { id: 'linux#40', args: { surface: 40, appId: 'chromium' } };
  const files = { id: 'files', app: 'files' };
  // QA's log: the recorder's window showed at 57.099 and holds the front; "asking the host to raise 20" (Firefox) at 57.360
  assert.equal(M.androidRaiseDropped(ff, { front: rec, frontMappedAt: 57099, now: 57360 }), true);
  // Signal's case: 0.67 s after the map
  assert.equal(M.androidRaiseDropped(ff, { front: rec, frontMappedAt: 11307, now: 11980 }), true);
  // an older window of the same app (Firefox's second window just opened) too
  const ff2 = { id: 'linux#50', args: { surface: 50, appId: 'waydroid.org.mozilla.firefox' } };
  assert.equal(M.androidRaiseDropped(ff, { front: ff2, frontMappedAt: 1000, now: 1500 }), true);
  // the new window itself is never dropped
  assert.equal(M.androidRaiseDropped(rec, { front: rec, frontMappedAt: 57099, now: 57360 }), false);
  // once the new window has been there a while: an Android app opening another app's task raises it as before
  assert.equal(M.androidRaiseDropped(ff, { front: rec, frontMappedAt: 57099, now: 57099 + M.FRESH_WINDOW_MS }), false);
  assert.equal(M.androidRaiseDropped(ff, { front: rec, frontMappedAt: 0, now: 57360 }), false);
  // a LordOS or Linux window in front: no rule of Android's window applies
  assert.equal(M.androidRaiseDropped(ff, { front: files, frontMappedAt: 57099, now: 57360 }), false);
  assert.equal(M.androidRaiseDropped(ff, { front: chromium, frontMappedAt: 57099, now: 57360 }), false);
  // a Linux app's raise is never dropped, whatever Android did
  assert.equal(M.androidRaiseDropped(chromium, { front: rec, frontMappedAt: 57099, now: 57360, launch: { pkg: 'org.fossify.voicerecorder', at: 57000 } }), false);
  assert.equal(M.androidRaiseDropped(null, { front: rec, frontMappedAt: 57099, now: 57360 }), false);
  assert.equal(M.androidRaiseDropped(files, { front: rec, frontMappedAt: 57099, now: 57360 }), false);
  // the person just opened the recorder and its window hasn't shown yet: Firefox's raise is the bounce
  assert.equal(M.androidRaiseDropped(ff, { front: ff, frontMappedAt: 1, now: 56900, launch: { pkg: 'org.fossify.voicerecorder', at: 56000 } }), true);
  // the launched app's own window is raised; after the quiet time anything goes on
  assert.equal(M.androidRaiseDropped(rec, { front: ff, frontMappedAt: 1, now: 56900, launch: { pkg: 'org.fossify.voicerecorder', at: 56000 } }), false);
  assert.equal(M.androidRaiseDropped(ff, { front: ff, frontMappedAt: 1, now: 56000 + M.LAUNCH_QUIET_MS, launch: { pkg: 'org.fossify.voicerecorder', at: 56000 } }), false);
  // a clock that went back says nothing
  assert.equal(M.androidRaiseDropped(ff, { front: rec, frontMappedAt: 60000, now: 57360 }), false);
  assert.equal(M.androidRaiseDropped(ff, { front: ff, now: 50000, launch: { pkg: 'org.fossify.voicerecorder', at: 56000 } }), false);
});

t('QA Round 8 / hwc 0028: an app that crashed as it opened raises no other app', () => {
  // CrashProbe launched by the person, its task gone at once; Android's focus falls back to Signal and its composer
  // (if 0028 let it through) asks to raise Signal's window: dropped, the host picks its next window itself
  const signal = { id: 'linux#22', args: { surface: 22, appId: 'waydroid.org.thoughtcrime.securesms' } };
  const settings = { id: 'settings', app: 'settings' };
  assert.equal(M.androidRaiseDropped(signal, { front: settings, frontMappedAt: 0, now: 3000, launch: { pkg: 'org.lordos.crashprobe', at: 1000 } }), true);
  // nothing in LordOS raises a window for a launch that failed: only the window of the app opened is ever raised
  assert.equal(M.androidWindowToRaise([signal, settings], 'waydroid.org.lordos.crashprobe', 1), null);
});

t('QA Round 10 SV-1: an Update that only changes the version is a new launcher list', () => {
  const row = (extra) => ({ id: 'desktop:waydroid.com.lyricistant.android', name: 'Lyricistant', icon: '', terminal: false, androidVersion: 70, ...extra });
  const other = { id: 'desktop:org.example.plain', name: 'Plain', icon: '/usr/share/icons/plain.png', terminal: false };
  assert.equal(M.launcherEntriesSame([row(), other], [row(), other]), true);
  // the bug: Store > Updates rewrote X-LordOS-Android-Version=71 and the list kept saying 70
  assert.equal(M.launcherEntriesSame([row({ androidVersion: 71 }), other], [row(), other]), false);
  assert.equal(M.launcherEntriesSame([row({ androidNotifications: 'denied' })], [row({ androidNotifications: 'granted' })]), false);
  assert.equal(M.launcherEntriesSame([row({ androidPush: true })], [row({ androidPush: false })]), false);
  assert.equal(M.launcherEntriesSame([row({ name: 'Lyricistant 2' })], [row()]), false);
  assert.equal(M.launcherEntriesSame([row()], [row(), other]), false);
  assert.equal(M.launcherEntriesSame([{ ...other, terminal: true }], [other]), false);
  assert.equal(M.launcherEntriesSame(null, []), false);
  assert.equal(M.launcherEntriesSame([null], [row()]), false);
  assert.equal(M.launcherEntriesSame([], []), true);
});

t('a finished commercial install re-reads the catalog (ST-2)', () => {
  const rows = [{ repo: 'commercial', id: 'org.thoughtcrime.securesms', commercial: { update: true, latest: '8.39.5' } }, { repo: 'fdroid', id: 'org.fdroid.fdroid' }];
  assert.equal(M.commercialRowChanged({ kind: 'install', ok: true, pkg: 'org.thoughtcrime.securesms' }, rows), true);
  assert.equal(M.commercialRowChanged({ kind: 'remove', ok: true, pkg: 'org.thoughtcrime.securesms' }, rows), true);
  // failed, another origin's app, another kind, bad input: the cached rows stay
  assert.equal(M.commercialRowChanged({ kind: 'install', ok: false, pkg: 'org.thoughtcrime.securesms' }, rows), false);
  assert.equal(M.commercialRowChanged({ kind: 'install', ok: true, pkg: 'org.fdroid.fdroid' }, rows), false);
  assert.equal(M.commercialRowChanged({ kind: 'asset', ok: true, pkg: 'org.thoughtcrime.securesms' }, rows), false);
  assert.equal(M.commercialRowChanged({ kind: 'install', ok: true, pkg: 'a b' }, rows), false);
  assert.equal(M.commercialRowChanged(null, rows), false);
  assert.equal(M.commercialRowChanged({ kind: 'install', ok: true, pkg: 'org.thoughtcrime.securesms' }, null), false);
  // the re-read row then says no update: hasUpdate follows lord-server's answer
  const fresh = M.storeList([{ repo: 'commercial', id: 'org.thoughtcrime.securesms', name: 'Signal', commercial: { update: false, latest: '8.39.5' } }], M.DEVICE, [{ id: 'commercial', on: true }]);
  const app = fresh.find((a) => a.id === 'org.thoughtcrime.securesms');
  assert.ok(app);
  assert.equal(M.hasUpdate(app, { versionCode: 179701, repo: 'commercial' }), false);
  assert.equal(M.hasUpdate({ ...app, commercial: { ...app.commercial, update: true } }, { versionCode: 179701, repo: 'commercial' }), true);
});

console.log(`android-model-test: ${n} groups ok`);
