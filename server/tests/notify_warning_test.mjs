// notify_warning_test.mjs — a security warning of LordOS's own (sdk/notify.js warnPerson) and the one that has it, "Backups were opened from the Terminal" (sdk/backup.js): what
// __lordBackup answers is what keeps the backups open (server/src/backup/bkopen.h), so it is true only when the notice was on the screen. The two files as they are, over a made-up desktop.
//
//   node tests/notify_warning_test.mjs        (from server/; run_suites.sh runs it when node exists)
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { build } from 'esbuild';

const root = path.join(path.dirname(fileURLToPath(import.meta.url)), '..', '..');
const D = globalThis.D = { prefs: {}, perms: {}, blocks: false, played: [], effects: [], locked: 0, breaks: false };
const stubs = {
  react: `const e = globalThis.D.effects; module.exports = { useEffect: (f, d) => { if (d && !d.length) e.push(f()); }, useState: (x) => [x, () => {}], createElement: (...a) => a, useSyncExternalStore: (s, g) => g() };`,
  '@lordos/runtime': `module.exports = { View: 'View', Text: 'Text', screen: { width: 1000, height: 700 } };`,
  './theme.js': `module.exports = { useTheme: () => ({ mode: 'dark' }) };`,
  './windows.js': `module.exports = { getApp: () => null, workArea: () => null, wm: { open() {} } };`,
  './sound.js': `module.exports = { sound: { play: (t) => globalThis.D.played.push(t) } };`,
  './privacy.js': `module.exports = { perms: { get: () => 'allow', set() {} } };`,
  './settings.js': `let s = {}; module.exports = { settings: { get: () => ({ ...s, notifications: globalThis.D.prefs }), set() {}, subscribe: () => () => {} } };`,
  './i18n.js': `module.exports = { t: (k) => { if (globalThis.D.breaks) throw new Error('broken'); return k; }, direction: () => 'ltr', formatTime: String, formatDate: String, formatNumber: String, formatBytes: String, appName: String, errorText: String };`,
};
const out = await build({
  stdin: { contents: `export * as N from './sdk/notify.js'; export { backup } from './sdk/backup.js';`, resolveDir: root, loader: 'js' }, bundle: true, write: false, format: 'esm', platform: 'neutral', logLevel: 'error',
  plugins: [{ name: 'desktop', setup(b) {
    b.onResolve({ filter: /.*/ }, (a) => (stubs[a.path] ? { path: a.path, namespace: 'stub' } : a.path.startsWith('./') && !/^\.\/(sdk\/)?(notify|backup|store|notifytones|backupjobsmodel|backupmodel)\.js$/.test(a.path) ? { path: a.path, namespace: 'none' } : null));
    b.onLoad({ filter: /.*/, namespace: 'stub' }, (a) => ({ contents: stubs[a.path], loader: 'js' }));
    b.onLoad({ filter: /.*/, namespace: 'none' }, () => ({ contents: 'module.exports = new Proxy({}, { get: () => () => null });', loader: 'js' }));
  } }],
});
let n = 0, bad = 0;
const eq = (name, got, want) => { n++; const g = JSON.stringify(got), w = JSON.stringify(want); if (g !== w) { bad++; console.log(`✗ ${name}: want ${w}, got ${g}`); } };
const quiet = console.log, said = [];
let k = 0;
// a desktop that has just started: the lord-server of before opened nothing
const desktop = async ({ mounted = true, prefs = {}, blocks = false } = {}) => {
  Object.assign(D, { prefs, blocks, played: [], effects: [], locked: 0, breaks: false });
  globalThis.lord = { fw: { blocks: () => D.blocks }, backup: { status: () => null, config: () => ({}), keysLock: () => { D.locked++; } } };
  const m = await import(`data:text/javascript;base64,${Buffer.from(`${out.outputFiles[0].text}\n//${k++}`).toString('base64')}`);
  if (mounted) m.N.NotificationBanner();
  D.effects.splice(0, D.effects.length, ...D.effects.filter((f) => typeof f === 'function'));
  return m;
};
const st = (fromTerminal, open = 1) => ({ jobs: [], fromTerminal, keySets: [{ id: 'a', open: open ? 600 : 0 }] });
const tell = (s) => { console.log = (x) => said.push(x); try { return globalThis.__lordBackup(s); } finally { console.log = quiet; } };
const banner = (m) => m.N.notifications.get().map((x) => x.title), kept = (m) => m.N.notifyHistory.get().map((x) => x.title);
const T = 'backup.notify.terminalTitle';

const CASES = {
  'as it comes': [{}, true],
  'Do Not Disturb': [{ prefs: { dnd: true } }, false],
  'Do Not Disturb by its hours': [{ prefs: { schedule: { on: true, from: 0, to: 1439 } } }, false],
  "Backups' notifications off": [{ prefs: { apps: { backup: { allow: false } } } }, false],
  'only in the centre': [{ prefs: { apps: { backup: { style: 'none' } } } }, false],
  'all of them off, and Do Not Disturb': [{ prefs: { dnd: true, apps: { backup: { allow: false, style: 'none', sound: false } } } }, false],
  'the firewall lets nothing notify': [{ blocks: true }, false],
};
for (const [name, [d, sounds]] of Object.entries(CASES)) {
  const m = await desktop(d);
  eq(`${name}: nothing was opened`, [tell(st(0, 0)), banner(m)], [true, []]);
  eq(`${name}: opened, and the person is told`, [tell(st(1)), banner(m), kept(m)], [true, [T], [T]]);
  eq(`${name}: with a sound or not`, D.played.length, sounds ? 1 : 0);
  eq(`${name}: once`, [tell(st(1)), banner(m), kept(m)], [true, [T], [T]]);
  eq(`${name}: and again when they are opened again, each alone`, [tell(st(2)), banner(m).length], [true, 2]);
  m.N.notifications.get()[0].actions[0].run();
  eq(`${name}: its button locks them`, D.locked, 1);
  // what an app sends doesn't push it out, and closed it is still in the centre
  D.prefs = {}; D.blocks = false;
  for (let i = 0; i < 9; i++) m.N.notify({ app: 'mail', title: 'x' });
  eq(`${name}: many others don't take its place`, banner(m).filter((t) => t === T).length, 2);
  for (const x of m.N.notifications.get()) m.N.dismissNotification(x.id);
  eq(`${name}: closed at once it was told, and stays in the centre`, [tell(st(2)), kept(m).filter((t) => t === T).length], [true, 2]);
}
{
  const m = await desktop({ mounted: false });
  tell(st(0, 0));
  eq('no shell yet: not told', [tell(st(1)), kept(m)], [false, []]);
  eq('nor the second time', tell(st(1)), false);
  m.N.NotificationBanner();
  eq('the shell comes: told then', [tell(st(1)), banner(m)], [true, [T]]);
  D.effects.filter((f) => typeof f === 'function').pop()();
  eq('the shell broke: not told', [tell(st(2)), banner(m)], [false, [T]]);
}
{
  const m = await desktop();
  tell(st(0, 0));
  D.breaks = true;
  eq('a theme that throws: not told', [tell(st(1)), banner(m)], [false, []]);
  D.breaks = false;
  eq('and told when it works again', [tell(st(1)), banner(m)], [true, [T]]);
}
{
  const m = await desktop();
  eq('another theme, with them open since before: told', [tell(st(3)), banner(m)], [true, [T]]);
  const o = await desktop();
  eq('and with nothing open, not', [tell(st(3, 0)), banner(o)], [true, []]);
}
{
  // nobody else can: not with an option, not another name
  const m = await desktop({ prefs: { dnd: true, apps: { mail: { allow: false } } } });
  eq('an app that asks for it is refused as ever', [m.N.notify({ app: 'mail', title: 'x', warning: true, always: true }), banner(m)], [0, []]);
  eq('nor shown under Do Not Disturb', [m.N.notify({ app: 'backup', title: 'x', warning: true }) > 0, banner(m)], [true, []]);
  let no = 0;
  for (const w of ['mail', 'toString', '__proto__', '', undefined]) try { m.N.warnPerson(w, { title: 'x' }); } catch (e) { no++; }
  eq('the list is closed', [no, Object.isFrozen(m.N.WARNINGS), Object.keys(m.N.WARNINGS)], [5, true, ['backup-opened']]);
}
// and apps, packages and themes, which have what sdk/index.js gives, don't have it
const { readFileSync } = await import('node:fs');
eq('the SDK doesn’t give it', /warnPerson|WARNINGS/.test(readFileSync(path.join(root, 'sdk/index.js'), 'utf8') + readFileSync(path.join(root, 'sdk/themeapi.js'), 'utf8')), false);
console.log(bad ? `notify-warning: ${bad} of ${n} failed` : `notify-warning: ${n}/${n} ok`);
process.exit(bad ? 1 : 0);
