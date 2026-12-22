// app_shortcuts_model_test.mjs — the person's app shortcuts (sdk/appshortcutsmodel.js, GitHub #310): which
// combinations may be one, what a stored list may hold, which app a binding means now, focus or launch, and the
// wiring that keeps them last, in every theme, and out of an AI agent's reach.
import { readFileSync } from 'node:fs';
import {
  parseKeys, comboProblem, cleanBindings, pickable, resolveBinding, bindingFor, actionFor, withBinding, withoutBinding, withKeys, withFocus,
  APP_SHORTCUTS_MAX, APP_SHORTCUT_KINDS,
} from '../../sdk/appshortcutsmodel.js';
import { comboOfKey } from '../../sdk/globalshortcutsmodel.js';

let pass = 0, fail = 0;
const yes = (name, ok) => { if (ok) pass++; else { fail++; console.log(`FAIL ${name}`); } };
const eq = (name, a, b) => yes(name, JSON.stringify(a) === JSON.stringify(b));
const root = new URL('../../', import.meta.url).pathname;
const src = (p) => readFileSync(root + p, 'utf8');

// ---- combinations ----
eq('a combination is read', parseKeys('Ctrl+Meta+F'), { ctrl: true, alt: false, shift: false, meta: true, key: 'F' });
eq('all four modifiers', parseKeys('Ctrl+Alt+Shift+Meta+ArrowUp'), { ctrl: true, alt: true, shift: true, meta: true, key: 'ArrowUp' });
for (const bad of ['', 'Meta+', 'Meta+Ctrl+F', 'Ctrl+Ctrl+Meta+F', 'Meta+Shift+F', 'ctrl+meta+f', 'Super+Ctrl+F', 'Ctrl+Meta+ff', 'Ctrl+Meta+sh -c x',
  'Ctrl+Meta+/bin/sh', 'Ctrl+Meta+F25', 'Ctrl+Meta+f', 42, null, 'Ctrl+Meta+' + 'A'.repeat(64)])
  yes(`not a combination: ${String(bad).slice(0, 24)}`, parseKeys(bad) === null && comboProblem(bad) === 'invalid');
// what the recorder writes is what the model reads (the same canonical order)
eq('the recorder and the model agree', parseKeys(comboOfKey({ code: 33, base: 'f', ctrl: true, meta: true })), { ctrl: true, alt: false, shift: false, meta: true, key: 'F' });
yes('the recorder writes Ctrl, Alt, Shift, Meta in that order', comboOfKey({ code: 59, ctrl: true, alt: true, shift: true, meta: true }) === 'Ctrl+Alt+Shift+Meta+F1' &&
  comboProblem('Alt+Shift+Meta+F1') === null);

yes('❖ with Ctrl, Alt or Shift and a key can be one', ['Ctrl+Meta+F', 'Alt+Meta+1', 'Shift+Meta+F5', 'Ctrl+Alt+Meta+Home', 'Alt+Meta+/'].every((c) => comboProblem(c) === null));
yes('without ❖ it would not reach the desktop over an app', ['Ctrl+Alt+F', 'Ctrl+Shift+A', 'F9', 'Alt+F9', 'A'].every((c) => comboProblem(c) === 'needKeys'));
yes('❖ with a key alone is the apps\' (copy, new, close)', ['Meta+C', 'Meta+N', 'Meta+1', 'Meta+F5'].every((c) => comboProblem(c) === 'needKeys'));
yes('keys LordOS keeps', ['Ctrl+Meta+Escape', 'Shift+Meta+Tab', 'Alt+Meta+PrintScreen', 'Ctrl+Alt+Meta+Backspace', 'Ctrl+Alt+Meta+Delete', 'Ctrl+Alt+Meta+F2']
  .every((c) => comboProblem(c) === 'system'));
yes('LordOS\'s and the theme\'s own shortcuts', comboProblem('Ctrl+Meta+Space', { reserved: (c) => c === 'Ctrl+Meta+Space' }) === 'shell');
yes('another app shortcut\'s keys', comboProblem('Ctrl+Meta+F', { others: ['Ctrl+Meta+F'] }) === 'duplicate' && comboProblem('Ctrl+Meta+G', { others: ['Ctrl+Meta+F'] }) === null);

// ---- the stored list ----
const good = { id: 'files', kind: 'lordos', name: 'Files', keys: 'Ctrl+Meta+F', focus: true };
eq('a well formed list is kept', cleanBindings([good, { id: 'desktop:firefox', kind: 'linux', name: 'Firefox', keys: 'Alt+Meta+B', focus: false }]),
  [good, { id: 'desktop:firefox', kind: 'linux', name: 'Firefox', keys: 'Alt+Meta+B', focus: false }]);
eq('not a list: none', cleanBindings({ 0: good }), []);
eq('none by default', cleanBindings(undefined), []);
yes('settings.js starts with none', /\n  appShortcuts: \[\],/.test(src('sdk/settings.js')));
eq('a machine\'s guest app, an unknown kind and a missing id are left out',
  cleanBindings([{ ...good, kind: 'machine' }, { ...good, kind: 'command' }, { ...good, id: '' }, { ...good, id: 7 }, null, 'files', good]), [good]);
eq('an id with a control character is left out', cleanBindings([{ ...good, id: 'files\nrm -rf' }]), []);
eq('keys that can\'t be a shortcut become none', cleanBindings([{ ...good, keys: 'Ctrl+Alt+T' }, { ...good, id: 'notes', keys: 'sh -c id' }]).map((b) => b.keys), ['', '']);
eq('the second binding of the same keys loses them', cleanBindings([good, { ...good, id: 'notes' }]).map((b) => b.keys), ['Ctrl+Meta+F', '']);
eq('focus is on unless it was turned off', cleanBindings([{ id: 'files', kind: 'lordos', keys: '' }])[0], { id: 'files', kind: 'lordos', name: 'files', keys: '', focus: true });
yes('a binding has exactly five fields: nothing else is carried (no command, argument or path)',
  Object.keys(cleanBindings([{ ...good, exec: '/bin/sh', args: ['-c', 'id'], path: '/tmp/x', command: 'id' }])[0]).sort().join() === 'focus,id,keys,kind,name');
yes(`at most ${APP_SHORTCUTS_MAX}`, cleanBindings(Array.from({ length: 80 }, (_, i) => ({ ...good, id: `a${i}`, keys: '' }))).length === APP_SHORTCUTS_MAX);

// ---- which app a binding means now ----
const apps = [
  { id: 'files', kind: 'lordos', name: 'Files' }, { id: 'desktop:firefox', kind: 'linux', name: 'Firefox' },
  { id: 'flatpak:org.gnome.Calculator', kind: 'flatpak', name: 'Calculator' }, { id: 'web:mail', kind: 'web', name: 'Mail on the web' },
  { id: 'clock-pro', kind: 'package', name: 'Clock Pro' }, { id: 'vmapp:1:word', kind: 'machine', name: 'Word' }, { id: 'notes', kind: 'lordos', name: 'Notes', off: true },
];
yes('every kind the launcher starts through an approved path', APP_SHORTCUT_KINDS.join() === 'lordos,package,linux,flatpak,web');
eq('the picker: launcher apps of those kinds, not a guest app, not one turned off', pickable(apps).map((a) => a.id), ['files', 'desktop:firefox', 'flatpak:org.gnome.Calculator', 'web:mail', 'clock-pro']);
eq('the picker leaves out the apps bound already', pickable(apps, [good]).map((a) => a.id), ['desktop:firefox', 'flatpak:org.gnome.Calculator', 'web:mail', 'clock-pro']);
yes('an installed app is found by id and kind', resolveBinding(good, apps) === apps[0]);
yes('an app that is gone opens nothing', resolveBinding({ ...good, id: 'gone' }, apps) === null && resolveBinding(good, []) === null);
yes('never by name: another app called the same is not it', resolveBinding({ id: 'desktop:files', kind: 'linux', name: 'Files' }, apps) === null);
yes('the same id as another kind of app is not it', resolveBinding({ ...good, kind: 'package' }, apps) === null && resolveBinding({ id: 'clock-pro', kind: 'lordos', name: 'Clock Pro' }, apps) === null);
yes('an app turned off opens nothing', resolveBinding({ id: 'notes', kind: 'lordos', name: 'Notes' }, apps) === null);
yes('a guest app\'s binding opens nothing', resolveBinding({ id: 'vmapp:1:word', kind: 'machine', name: 'Word' }, apps) === null);

// ---- pressing ----
const list = cleanBindings([good, { id: 'desktop:firefox', kind: 'linux', name: 'Firefox', keys: '', focus: true }]);
yes('the pressed keys find their binding', bindingFor(list, 'Ctrl+Meta+F') === list[0] && bindingFor(list, 'Ctrl+Meta+G') === null);
yes('a binding without keys is never pressed', bindingFor(list, '') === null);
yes('with a window open it comes to the front; with none the app opens', actionFor(good, 2) === 'focus' && actionFor(good, 0) === 'launch');
yes('with focus off it always opens', actionFor({ ...good, focus: false }, 3) === 'launch');

// ---- Settings' changes ----
eq('adding an app: no keys yet, focus on', withBinding([], apps[1]), [{ id: 'desktop:firefox', kind: 'linux', name: 'Firefox', keys: '', focus: true }]);
yes('the same app is not added twice', withBinding([good], apps[0]).length === 1);
yes('a guest app is not added', withBinding([], apps[5]).length === 0);
eq('keys, focus, removal', [withKeys([good], 0, 'Alt+Meta+F')[0].keys, withKeys([good], 0, '')[0].keys, withFocus([good], 0, false)[0].focus, withoutBinding([good], 0).length], ['Alt+Meta+F', '', false, 0]);

// ---- the wiring ----
const run = src('sdk/appshortcuts.js'), disp = src('sdk/shortcuts.js'), idx = src('sdk/index.js');
yes('the dispatcher asks the app shortcuts only about a key no entry took (a theme\'s and LordOS\'s keys win)',
  /const entry = entries\?\.find\(\(x\) => !x\.when \|\| x\.when\(e\)\);\s*if \(!entry\) \{[^}]*lastShortcut\(e\)/.test(disp));
yes('a held key runs it once', /if \(!lastShortcut \|\| e\.repeat \|\| !lastShortcut\(e\)\) return false;/.test(disp));
yes('started by startShell, for every theme', /startAppShortcuts\(\);/.test(idx) && !/setLastShortcut/.test(idx));
yes('no theme file knows of it', !/appshortcut/i.test(src('themes/default/index.jsx')));
yes('an AI agent\'s key never runs one, and the check comes before anything is opened',
  /lord\.hands\.injecting\(\)/.test(run) && run.indexOf('if (agentKey()) return false;') > 0 && run.indexOf('if (agentKey()) return false;') < run.indexOf('runAppShortcut(b);\n  return true;'));
yes('the only way a binding opens anything is launchApp or the Dock\'s activate', !/lord\.apps\.|lord\.term|wm\.open/.test(run.replace(/\/\/.*$/gm, '')) && /launchApp\(app\.id\)/.test(run) && /dockActivate\(/.test(run));
yes('the app is resolved again at every press, from the launcher\'s list', /resolveBinding\(b, launcherAppsNow\(\)\)/.test(run));
yes('settings.json is closed to lord.fs', /\/\.config\/lordos\/settings\.json/.test(src('server/src/fsprotect.h')));
yes('the pane offers apps from the launcher only and records keys in the shared field',
  /appShortcutPickable\(apps, list\)/.test(src('apps/settings/AppShortcuts.jsx')) && /<KeyComboField /.test(src('apps/settings/AppShortcuts.jsx')) &&
  !/TextInput/.test(src('apps/settings/AppShortcuts.jsx')));

console.log(`app-shortcuts-model-test: ${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
