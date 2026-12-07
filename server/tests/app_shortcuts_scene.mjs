// app_shortcuts_scene.mjs — the scene of `node tests/focus_scene_test.mjs app_shortcuts_scene.mjs` (not run by
// itself): the person's app shortcuts (GitHub #310, sdk/appshortcuts.js) through the real dispatcher
// (sdk/shortcuts.js) and the real window manager, with keys as lord-server sends them (__lordKey). A pressed
// combination opens the bound app; a theme's own shortcut on the same keys wins; an app that is gone opens nothing;
// an AI agent's key runs none. Prints "ok <name>" or "FAIL <name> <detail>".
import { settings } from '../../sdk/settings.js';
import { configureWindows, windows, wm } from '../../sdk/windows.js';
import { notifications } from '../../sdk/notify.js';
import { resetShortcuts, addShortcuts } from '../../sdk/shortcuts.js';
import { startAppShortcuts } from '../../sdk/appshortcuts.js';

const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const CTRL = 2, ALT = 4, SUPER = 16;
// press and release a letter with modifiers (code: the evdev code; the dispatcher and the recorder read code and base)
const chord = async (code, letter, flags, value = 1) => {
  __lordKey(code, value, letter, '', letter, flags);
  if (value === 1) __lordKey(code, 0, letter, '', '', flags);
  await flush();
};
const N = 49, F = 33;
const App = () => null;
const apps = [{ id: 'notes', name: 'Notes', Component: App }, { id: 'files', name: 'Files', Component: App }];
const of = (id) => windows.get().filter((w) => String(w.id).split('#')[0] === id);

configureWindows({ apps });
resetShortcuts();
startAppShortcuts();

// nothing is bound until the person adds one
await chord(N, 'n', CTRL | SUPER);
check('with no app shortcuts a combination opens nothing', windows.get().length === 0, String(windows.get().length));

settings.set({ appShortcuts: [
  { id: 'notes', kind: 'lordos', name: 'Notes', keys: 'Ctrl+Meta+N', focus: true },
  { id: 'files', kind: 'lordos', name: 'Files', keys: 'Alt+Meta+F', focus: true },
] });
await chord(N, 'n', CTRL | SUPER);
check('the combination opens its app', of('notes').length === 1 && of('files').length === 0, JSON.stringify(windows.get().map((w) => w.id)));
await chord(N, 'n', CTRL);
await chord(N, 'n', SUPER);
await chord(N, 'n', CTRL | ALT | SUPER);
check('other modifiers on the same key are not it', windows.get().length === 1, String(windows.get().length));

await chord(F, 'f', ALT | SUPER);
check('a second shortcut opens the second app', of('files').length === 1 && String(wm.focused()).split('#')[0] === 'files', String(wm.focused()));
await chord(N, 'n', CTRL | SUPER);
check('with a window open, the shortcut brings it to the front and opens no other', of('notes').length === 1 && String(wm.focused()).split('#')[0] === 'notes',
  `${of('notes').length} ${wm.focused()}`);

// a held key: its repeats run nothing more
const before = windows.get().length;
await chord(F, 'f', ALT | SUPER, 2);
await chord(F, 'f', ALT | SUPER, 2);
check('the repeats of a held key run nothing', windows.get().length === before && String(wm.focused()).split('#')[0] === 'notes', String(wm.focused()));
__lordKey(F, 0, 'f', '', '', ALT | SUPER);
await flush();

// a theme's (or a module's) own shortcut on the same keys wins: the app shortcut is asked last
let themeRan = 0;
const off = addShortcuts([{ id: 'themes-own', keys: ['Alt+Meta+F'], run: () => { themeRan++; } }]);
await chord(F, 'f', ALT | SUPER);
check('a shortcut of the theme on the same keys wins', themeRan === 1 && String(wm.focused()).split('#')[0] === 'notes', `${themeRan} ${wm.focused()}`);
off();
await chord(F, 'f', ALT | SUPER);
check('without it the app shortcut runs again', String(wm.focused()).split('#')[0] === 'files', String(wm.focused()));

// an AI agent's key (lord.hands.injecting) runs no app shortcut
lord.hands = { injecting: () => true };
await chord(N, 'n', CTRL | SUPER);
check('an agent\'s key runs no app shortcut', String(wm.focused()).split('#')[0] === 'files', String(wm.focused()));
lord.hands = { injecting: () => false };
await chord(N, 'n', CTRL | SUPER);
check('the person\'s own key still does', String(wm.focused()).split('#')[0] === 'notes', String(wm.focused()));

// the app is gone: nothing opens, a notice says so, and nothing else with that name is opened in its place
for (const w of of('notes')) wm.close(w.id, true);
await flush();
configureWindows({ apps: [apps[1], { id: 'notes2', name: 'Notes', Component: App }] });
const notes0 = notifications.get().length;
await chord(N, 'n', CTRL | SUPER);
check('an app that is gone opens nothing, not even another app with its name', of('notes').length === 0 && of('notes2').length === 0,
  JSON.stringify(windows.get().map((w) => w.id)));
check('and a notice says it is no longer installed', notifications.get().length === notes0 + 1, String(notifications.get().length - notes0));

// a list edited by hand: a binding with a command in it, or keys the pane could not record, runs nothing
settings.set({ appShortcuts: [{ id: 'files', kind: 'command', name: 'x', keys: 'Ctrl+Meta+N', exec: '/bin/sh' }, { id: 'files', kind: 'lordos', name: 'Files', keys: 'Ctrl+Alt+N' }] });
const count = windows.get().length, front = wm.focused();
await chord(N, 'n', CTRL | SUPER);
await chord(N, 'n', CTRL | ALT);
check('a hand-edited binding of an unknown kind, or without ❖, runs nothing', windows.get().length === count && wm.focused() === front, String(wm.focused()));

process.exit(0);
