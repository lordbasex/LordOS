// notify_all_test.mjs — Settings → Notifications → All apps at once (apps/settings/notifyallmodel.js, GitHub #690): one
// setting for every app leaves the others alone, only the apps that change are counted, Undo gives back exactly what was
// stored, and an app that comes later has the defaults.
//
//   node tests/notify_all_test.mjs        (from server/; run_suites.sh runs it when node exists)
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.join(path.dirname(fileURLToPath(import.meta.url)), '..', '..');
const A = await import(path.join(root, 'apps/settings/notifyallmodel.js'));

let n = 0, bad = 0;
const eq = (name, got, want) => {
  n++;
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g !== w) { bad++; console.log(`✗ ${name}: want ${w}, got ${g}`); }
};

// a made-up desktop: what is stored, the packages' permissions and the web apps' sounds, as the page reads them
const DEFAULTS = { allow: true, style: 'banner', sound: true, lock: true };
const st = {
  apps: { mail: { sound: 'chime', style: 'alert' }, clock: { allow: false }, 'linux:foot': {}, 'lordos-web.chat': { sound: 'drop' } },
  perms: { 'org.demo.pkg': 'ask', 'org.demo.off': 'deny' },
  web: { chat: 'auto', radio: 'app', mute: 'none' },
};
const start = JSON.stringify(st);
const IDS = ['mail', 'clock', 'linux:foot', 'backup', 'org.demo.pkg', 'org.demo.off', 'lordos-web.chat', 'lordos-web.radio', 'lordos-web.mute'];
const webId = (id) => (id.startsWith('lordos-web.') ? id.slice(11) : null);
const prefsOf = (id) => ({ ...DEFAULTS, ...(st.apps[id] || {}), ...(st.perms[id] ? { allow: st.perms[id] !== 'deny' } : null) });
const list = (ids = IDS) => ids.map((id) => ({ id, prefs: prefsOf(id), raw: st.apps[id] || {}, perm: st.perms[id] || null, web: webId(id) ? st.web[webId(id)] : null }));
let writes = 0;
const deps = { setPerm: (id, v) => { st.perms[id] = v; return true; }, setWeb: (id, v) => { st.web[webId(id)] = v; }, setApps: (f) => { writes++; st.apps = f(st.apps); } };
const run = (key, value, d = deps) => A.apply(A.changesOf(list(), A.plan(list(), key, value)), d);
const vals = (key) => list().map((a) => A.valueOf(a, key));

eq('what they have now', [A.common(list(), 'allow'), A.common(list(), 'style'), A.common(list(), 'sound')], ['mixed', 'mixed', 'mixed']);
eq('all the same', A.common(list(['backup', 'linux:foot']), 'sound'), 'default');
eq('a web app with its own sound is not counted there', A.common(list(['backup', 'lordos-web.radio']), 'sound'), 'default');

// only the apps that change are counted
{ const p = A.plan(list(), 'style', 'alert'); eq('style: mail has it already', [p.ids.includes('mail'), p.ids.length, p.total], [false, 8, 9]); }
{ const p = A.plan(list(), 'allow', 'on'); eq('allow: only the two that are off', p.ids, ['clock', 'org.demo.off']); }
eq('nothing to change', A.plan(list(['backup']), 'style', 'banner').ids, []);

// the style for all: nothing else of any app moves, in one write
{
  const before = Object.fromEntries(IDS.map((id) => { const { style, ...rest } = prefsOf(id); void style; return [id, rest]; }));
  writes = 0;
  const done = run('style', 'none');
  eq('style: every app has it', new Set(vals('style')).size === 1 && vals('style')[0], 'none');
  eq('style: the other settings are as they were', Object.fromEntries(IDS.map((id) => { const { style, ...rest } = prefsOf(id); void style; return [id, rest]; })), before);
  eq('style: one write', writes, 1);
  eq('an app that comes later has the defaults', prefsOf('linux:new'), DEFAULTS);
  A.apply(A.undoOf(list(), done), deps);
  // (an empty entry goes: it says the same as none)
  const { 'linux:foot': empty, ...stored } = JSON.parse(start).apps;
  eq('style: undo gives back what was stored', [Object.entries(st.apps).sort(), empty], [Object.entries(stored).sort(), {}]);
}

// allow: a package's is its permission, and undo gives back 'ask', not 'allow'
{
  const done = run('allow', 'off');
  eq('allow: all off', new Set(vals('allow')).size === 1 && vals('allow')[0], 'off');
  eq('allow: the packages, in Privacy too', st.perms, { 'org.demo.pkg': 'deny', 'org.demo.off': 'deny' });
  A.apply(A.undoOf(list(), done), deps);
  eq('allow: undo', [st.perms, st.apps.clock, st.apps.backup], [{ 'org.demo.pkg': 'ask', 'org.demo.off': 'deny' }, { allow: false }, undefined]);
}
{
  const no = { ...deps, setPerm: () => { throw new Error('refused'); } };
  const done = run('allow', 'off', no);
  eq('allow: a permission that is refused is not counted, nor stored', [done.some((c) => c.id === 'org.demo.pkg'), st.apps['org.demo.pkg'], st.perms['org.demo.pkg']], [false, undefined, 'ask']);
  A.apply(A.undoOf(list(), done), deps);
}

// sound: a web app that makes its own keeps it; a silenced one sounds again; None silences them all
{
  const p = A.plan(list(), 'sound', 'pop');
  eq('sound: one keeps its own', [p.own, p.ids.includes('lordos-web.radio'), p.ids.length], [1, false, 8]);
  const done = run('sound', 'pop');
  eq('sound: pop everywhere else', vals('sound').filter((v) => v !== 'pop'), ['own']);
  eq('sound: the web apps', st.web, { chat: 'auto', radio: 'app', mute: 'auto' });
  eq('sound: the style stays', prefsOf('mail').style, 'alert');
  A.apply(A.undoOf(list(), done), deps);
  eq('sound: undo', [st.apps.mail.sound, st.apps['lordos-web.chat'], st.apps['lordos-web.mute'], st.web], ['chime', { sound: 'drop' }, undefined, { chat: 'auto', radio: 'app', mute: 'none' }]);
}
{
  const done = run('sound', 'none');
  eq('none: every app', new Set(vals('sound')).size === 1 && vals('sound')[0], 'none');
  eq('none: a web app keeps the sound chosen for when it sounds', st.apps['lordos-web.chat'], { sound: 'drop' });
  A.apply(A.undoOf(list(), done), deps);
  eq('none: undo', st.web, { chat: 'auto', radio: 'app', mute: 'none' });
}

// changed by hand after: undo leaves that app alone
{
  const done = run('sound', 'ping');
  st.apps.backup = { ...st.apps.backup, sound: 'drop' };
  A.apply(A.undoOf(list(), done), deps);
  eq('undo leaves an app changed since', [st.apps.backup, st.apps.mail.sound], [{ sound: 'drop' }, 'chime']);
}

// what hides LordOS's own warnings: said, and the person's to press
{
  const p = (key, value, ids) => A.plan(list(ids), key, value);
  st.apps.clock = {};
  const all = ['settings', 'store', 'backup', 'clock', 'terminal'];
  eq('Deny and None hide, nothing else does', [['allow', 'off'], ['style', 'none'], ['allow', 'on'], ['style', 'alert'], ['style', 'banner'], ['sound', 'none']].map(([k, v]) => A.hides(k, v)), [true, true, false, false, false, false]);
  eq('the warnings are said for both', [A.warningsHidden(p('allow', 'off', all)), A.warningsHidden(p('style', 'none', all)), A.warningsHidden(p('style', 'alert', all)), A.warningsHidden(p('sound', 'none', all))], [true, true, false, false]);
  for (const id of ['settings', 'store', 'backup', 'files', 'about']) eq(`${id} alone is enough`, A.warningsHidden(p('style', 'none', [id, 'terminal'])), true);
  eq('and not when none of them changes', A.warningsHidden(p('style', 'none', ['terminal', 'mail'])), false);
  eq('the alarms go on: said only when the clock changes', [A.alarmsStay(p('allow', 'off', all)), A.alarmsStay(p('allow', 'off', ['terminal'])), A.alarmsStay(p('style', 'alert', all))], [true, false, false]);
  const plain = list(['settings', 'terminal']), pkg = list(['terminal', 'org.demo.pkg']);
  eq('final: with no package in the list', [['allow', 'off'], ['style', 'none'], ['allow', 'on'], ['style', 'alert'], ['sound', 'none']].map(([k, v]) => A.finalFor(plain, k, v)), [true, true, false, false, false]);
  eq('final: a package\'s allow is its permission, both ways', [A.finalFor(pkg, 'allow', 'on'), A.finalFor(pkg, 'allow', 'off'), A.finalFor(pkg, 'style', 'alert')], [true, true, false]);
}

// what is shown whatever the settings say (sdk/notify.js notifyRinging) is only for the alarms and the timer of LordOS's Clock: the module that
// rings them is the only one that uses it, and the SDK doesn't give it to apps (tests/alarms_ring_scene.mjs has what it does)
{
  const uses = [];
  const walk = (dir) => { for (const e of fs.readdirSync(dir, { withFileTypes: true })) {
    const p = path.join(dir, e.name);
    if (e.isDirectory()) { if (e.name !== 'node_modules') walk(p); } else if (/\.(js|jsx|mjs)$/.test(e.name) && !e.name.endsWith('.bundle.js') && /notifyRinging|ringingOver/.test(fs.readFileSync(p, 'utf8'))) uses.push(path.relative(root, p));
  } };
  for (const d of ['sdk', 'apps', 'themes', 'runtime']) walk(path.join(root, d));
  eq('only the alarms ring', uses.sort(), ['sdk/alarms.js', 'sdk/notify.js']);
}

// the texts, in every language
for (const e of fs.readdirSync(path.join(root, 'assets/locales'), { withFileTypes: true }).filter((x) => x.isDirectory())) {
  const prefs = JSON.parse(fs.readFileSync(path.join(root, 'assets/locales', e.name, 'prefs.json'), 'utf8'));
  for (const k of ['title', 'footer', 'mixed', 'soundHint', 'ask', 'apply', 'done', 'offWarn', 'own']) eq(`${e.name}: prefs.notif.all.${k}`, prefs[`notif.all.${k}`] !== undefined, true);
  eq(`${e.name}: prefs.notif.alarms`, !!prefs['notif.alarms'], true);
}

console.log(bad ? `notify-all: ${bad} of ${n} failed` : `notify-all: ${n}/${n} ok`);
process.exit(bad ? 1 : 0);
