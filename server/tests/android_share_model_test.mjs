// android_share_model_test.mjs — sharing files with Android apps (sdk/androidsharemodel.js): which selections Files
// offers, the installed Android apps among the launcher's entries, Android's answer joined with them, and what the person
// is told.
//
//   node tests/android_share_model_test.mjs        (from server/; run_suites.sh runs it when node exists)
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const M = await import(path.join(here, '../../sdk/androidsharemodel.js'));
const { shareable, androidApps, targetRows, whyKey, shareNotice, packageOk, packageOfEntry, MAX_FILES, WHY } = M;

let n = 0, bad = 0;
const eq = (name, got, want) => {
  n++;
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g !== w) { bad++; console.log(`✗ ${name}: want ${w}, got ${g}`); }
};

// ---- the selection ----
const f = (p, x = {}) => ({ path: p, name: p.split('/').pop(), ...x });
eq('one file', shareable([f('/home/a/p.jpg')]), true);
eq('nothing', shareable([]), false);
eq('not a list', shareable(null), false);
eq('a folder', shareable([f('/home/a/p.jpg'), f('/home/a/Docs', { dir: true })]), false);
eq('an app', shareable([f('/x', { app: true })]), false);
eq('in an archive', shareable([f('/home/a/z.zip/x', { arc: { file: '/home/a/z.zip' } })]), false);
eq('in the trash', shareable([f('/home/a/.local/share/Trash/files/x', { trash: true })]), false);
eq('a network place', shareable([f('/x', { netHost: {} })]), false);
eq('relative', shareable([f('rel.txt')]), false);
eq('20 files', shareable(Array.from({ length: MAX_FILES }, (_, i) => f(`/h/${i}`))), true);
eq('21 files', shareable(Array.from({ length: MAX_FILES + 1 }, (_, i) => f(`/h/${i}`))), false);

// ---- packages and entries ----
eq('pkg ok', packageOk('org.telegram.messenger'), true);
eq('pkg one part', packageOk('telegram'), false);
eq('pkg bad char', packageOk('com.x;y'), false);
eq('pkg long', packageOk(`a.${'b'.repeat(199)}`), false);
eq('entry by desktop id', packageOfEntry({ desktopId: 'waydroid.com.whatsapp' }), 'com.whatsapp');
eq('entry marked', packageOfEntry({ desktopId: 'x', android: { pkg: 'org.k9mail' } }), 'org.k9mail');
eq('whole Android UI', packageOfEntry({ desktopId: 'lordos-android' }), null);
eq('Linux app', packageOfEntry({ desktopId: 'org.gnome.Nautilus' }), null);
eq('waydroid. alone', packageOfEntry({ desktopId: 'waydroid.' }), null);
const apps = [
  { desktopId: 'org.gnome.Nautilus', name: 'Files' },
  { desktopId: 'waydroid.org.telegram.messenger', name: 'Telegram' },
  { desktopId: 'waydroid.com.whatsapp', name: 'WhatsApp' },
  { desktopId: 'waydroid.com.whatsapp', name: 'WhatsApp again' },
  { desktopId: 'waydroid.org.k9mail', name: 'K-9 Mail' },
  { desktopId: 'lordos-android', name: 'Android' },
];
eq('android apps', androidApps(apps).map((r) => r.pkg), ['org.telegram.messenger', 'com.whatsapp', 'org.k9mail']);
eq('no apps', androidApps(null), []);

// ---- Android's answer ----
eq('joined and sorted', targetRows(['org.telegram.messenger', 'com.whatsapp', 'com.not.installed', 'bad pkg', 'com.whatsapp', 'org.k9mail'], apps)
  .map((r) => r.name), ['K-9 Mail', 'Telegram', 'WhatsApp']);
eq('empty answer', targetRows([], apps), []);
eq('not a list', targetRows('com.whatsapp', apps), []);
eq('own compare', targetRows(['org.k9mail', 'com.whatsapp'], apps, (a, b) => b.localeCompare(a)).map((r) => r.pkg), ['com.whatsapp', 'org.k9mail']);

// ---- what the person is told ----
eq('why off', whyKey('off'), 'files.androidShare.why.off');
// Android frozen (paused), not stopped: lord-server says "off" for both, the message says which (QA 2026-12-13)
eq('why off while paused', whyKey('off', true), 'files.androidShare.why.paused');
eq('paused changes no other word', [whyKey('app', true), whyKey('<script>', true)], ['files.androidShare.why.app', 'files.androidShare.why.failed']);
eq('the notice while paused', shareNotice({ ok: false, why: 'off', pkg: 'org.a.b' }, 'B', true), { key: 'files.androidShare.why.paused', vars: { app: 'B' } });
eq('the notice while stopped', shareNotice({ ok: false, why: 'off', pkg: 'org.a.b' }, 'B', false).key, 'files.androidShare.why.off');
eq('why unknown', whyKey('<script>'), 'files.androidShare.why.failed');
// (QA Round 9 SH-1) Android's first start can't see ~/Android: said plainly, from the picker or after a drop
eq('why firstboot', whyKey('firstboot'), 'files.androidShare.why.firstboot');
eq('why unshared', whyKey('unshared'), 'files.androidShare.why.unshared');
eq('firstboot while paused stays firstboot', whyKey('firstboot', true), 'files.androidShare.why.firstboot');
eq('the notice on the first start', shareNotice({ why: 'firstboot', pkg: 'net.gsantner.markor' }, 'Markor'), { key: 'files.androidShare.why.firstboot', vars: { app: 'Markor' } });
{
  // the words lord-server sends (droidshare.c why_words) are the words this model knows
  const { readFileSync } = await import('node:fs');
  const c = readFileSync(new URL('../src/droid/droidshare.c', import.meta.url), 'utf8');
  const tbl = /why_words\[DSH_E_COUNT_ALL\] = \{([^}]*)\}/.exec(c);
  const words = tbl ? [...tbl[1].matchAll(/"([a-z]+)"/g)].map((m) => m[1]).filter((w) => w !== 'ok') : [];
  eq('lord-server\'s words', words, WHY);
  // and every one has its message in English, Spanish and Portuguese
  for (const lang of ['en', 'es', 'pt']) {
    const j = JSON.parse(readFileSync(new URL(`../../assets/locales/${lang}/files.json`, import.meta.url), 'utf8'));
    eq(`messages ${lang}`, [...WHY, 'paused'].filter((w) => typeof j[`androidShare.why.${w}`] !== 'string'), []);
  }
}
eq('every word', WHY.map((w) => whyKey(w)).every((k) => /^files\.androidShare\.why\.[a-z]+$/.test(k)), true);
eq('ok: nothing to tell', shareNotice({ ok: true, pkg: 'com.whatsapp' }, 'WhatsApp'), null);
eq('pending: later', shareNotice({ req: 3, pkg: 'com.whatsapp' }, 'WhatsApp'), null);
eq('cant', shareNotice({ ok: false, why: 'cant', pkg: 'com.whatsapp' }, 'WhatsApp'), { key: 'files.androidShare.why.cant', vars: { app: 'WhatsApp' } });
eq('refused at once', shareNotice({ why: 'agent', pkg: 'com.whatsapp' }), { key: 'files.androidShare.why.agent', vars: { app: 'com.whatsapp' } });
eq('nothing', shareNotice(null), null);

// ---- from Android: ~/Android/Received ----
const { receivedNames, receivedNew, receivedNotice, RECEIVED_DIR, receivedBaseline } = M;
// QA round 2: the folder that appears later (the first share ever) has only new files; at the shell's start, only old ones
eq('baseline at start', [...receivedBaseline([{ name: 'old.txt' }], false)], ['old.txt']);
eq('baseline when the folder appeared later', [...receivedBaseline([{ name: 'first.pdf' }], true)], []);
eq('the first file is told', receivedNotice(receivedNew(receivedBaseline([], true), receivedNames([{ name: 'first.pdf' }]))).key, 'files.androidShare.received.one');
eq('received dir', RECEIVED_DIR, 'Android/Received');
const was = receivedNames([{ name: 'a.jpg' }, { name: '.tmp-x' }, { name: 'sub', dir: true }, { name: '' }, null, { name: 'b/c' }]);
eq('names: files only, no temporaries', [...was], ['a.jpg']);
eq('names: not a list', [...receivedNames('x')], []);
const now = receivedNames([{ name: 'a.jpg' }, { name: 'b.pdf' }, { name: 'c (2).jpg' }, { name: '.tmp-y' }]);
eq('new ones', receivedNew(was, now), ['b.pdf', 'c (2).jpg']);
eq('new: at most max', receivedNew(new Set(), now, 1), ['a.jpg']);
eq('nothing new', receivedNotice(receivedNew(now, now)), null);
eq('one by name', receivedNotice(['b.pdf']), { key: 'files.androidShare.received.one', vars: { name: 'b.pdf' }, select: 'b.pdf' });
eq('more by count', receivedNotice(['b.pdf', 'c (2).jpg']), { key: 'files.androidShare.received.many', vars: { count: 2 }, select: 'c (2).jpg' });
eq('notice: not a list', receivedNotice(null), null);

// ---- Files: what Android could write is never run by a double click (apps/files/quarantine.js) ----
const Q = await import(path.join(here, '../../apps/files/quarantine.js'));
const H = '/home/ana';
eq('under Android', Q.underAndroid('/home/ana/Android/Received/x.sh', H), true);
eq('home slash', Q.underAndroid('/home/ana/Android/x', '/home/ana/'), true);
eq('not Android itself', Q.underAndroid('/home/ana/Android', H), false);
eq('a sibling', Q.underAndroid('/home/ana/AndroidX/x', H), false);
eq('dot-dot out', Q.underAndroid('/home/ana/Android/../x.sh', H), false);
eq('no home', Q.underAndroid('/home/ana/Android/x', ''), false);
for (const n of ['setup.deb', 'tool.AppImage', 'run.desktop', 'app.exe', 'p.jar', 'x.lpk', 'y.run'])
  eq(`blocks ${n}`, Q.androidBlocks({ name: n, path: `${H}/Android/Received/${n}` }, H), true);
eq('a picture opens', Q.androidBlocks({ name: 'a.jpg', path: `${H}/Android/Received/a.jpg` }, H), false);
eq('elsewhere opens', Q.androidBlocks({ name: 'setup.deb', path: `${H}/Downloads/setup.deb` }, H), false);
eq('a folder opens', Q.androidBlocks({ name: 'x.deb', dir: true, path: `${H}/Android/x.deb` }, H), false);

// ---- QA Round 8 Z-2: the app shared with comes to the front (only for a share that went through) ----
eq('Z-2: shared with Markor: its window comes forward', M.shareRaises({ ok: true, pkg: 'net.gsantner.markor' }), 'net.gsantner.markor');
eq('Z-2: a refused share raises nothing', M.shareRaises({ why: 'agent', pkg: 'net.gsantner.markor' }), null);
eq('Z-2: a failed share raises nothing', M.shareRaises({ ok: false, why: 'failed', pkg: 'net.gsantner.markor' }), null);
eq('Z-2: still copying raises nothing yet', M.shareRaises({ req: 4, pkg: 'net.gsantner.markor' }), null);
eq('Z-2: no package, nothing', M.shareRaises({ ok: true }), null);
eq('Z-2: no answer, nothing', M.shareRaises(null), null);
console.log(`android-share-model-test: ${n - bad}/${n} passed`);
process.exit(bad ? 1 : 0);
