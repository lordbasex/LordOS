// hands_events_model_test.mjs — sdk/handseventsmodel.js: the desktop's events for Hands are closed words about windows,
// dialogs, sheets, prompts and notifications, never content.   node tests/hands_events_model_test.mjs
import { desktopEvents, DESKTOP_EVENT_KINDS, eventId, EVENTS_PER_LOOK } from '../../sdk/handseventsmodel.js';

let pass = 0, fail = 0;
const ok = (c, m) => { if (c) pass++; else { fail++; console.log(`FAIL: ${m}`); } };
const W = (id, o = {}) => ({ id, app: id.split('#')[0], focused: false, minimized: false, kind: 'native', quiet: false, dialogs: 0, guarded: false, sheets: 0, ...o });
const look = (windows, o = {}) => ({ windows, desktopDialogs: 0, prompt: false, notes: [], ...o });
const kinds = (l) => l.map((e) => e.kind).join(',');

ok(desktopEvents(null, look([W('notes#1')])).length === 0, 'the first look tells nothing');
let e = desktopEvents(look([]), look([W('notes#1', { focused: true })]));
ok(kinds(e) === 'window-opened,window-focused' && e[0].app === 'notes' && e[0].win === 'notes#1' && e[0].detail === 'kind=native', 'a window opened and got the focus');
e = desktopEvents(look([W('linux#149', { kind: 'linux', app: 'org.gnome.Calculator' })]), look([]));
ok(kinds(e) === 'window-closed' && e[0].app === 'org.gnome.Calculator', 'a Linux window closed, by its app id');
e = desktopEvents(look([W('a#1')]), look([W('a#1', { minimized: true })]));
ok(kinds(e) === 'window-minimized', 'minimized');
e = desktopEvents(look([W('a#1', { minimized: true })]), look([W('a#1')]));
ok(kinds(e) === 'window-restored', 'restored');
e = desktopEvents(look([W('a#1')]), look([W('a#1', { dialogs: 1 })]));
ok(kinds(e) === 'dialog-opened' && e[0].detail === '', 'a dialog opened in a window');
e = desktopEvents(look([W('a#1')]), look([W('a#1', { dialogs: 1, guarded: true })]));
ok(e[0].detail === 'person-only=1', 'a dialog only the person answers says so, and nothing else');
e = desktopEvents(look([W('a#1', { dialogs: 1 })]), look([W('a#1')]));
ok(kinds(e) === 'dialog-closed', 'a dialog closed');
e = desktopEvents(look([W('a#1')]), look([W('a#1', { sheets: 2 })]));
ok(kinds(e) === 'sheet-opened', 'a sheet opened');
e = desktopEvents(look([W('a#1', { sheets: 1 })]), look([W('a#1')]));
ok(kinds(e) === 'sheet-closed', 'a sheet closed');
// a person-only window: only that it is there
e = desktopEvents(look([W('passwords#1', { quiet: true })]), look([W('passwords#1', { quiet: true, dialogs: 1, sheets: 1 })]));
ok(e.length === 0, 'nothing of what happens inside a person-only window');
e = desktopEvents(look([]), look([W('passwords#1', { quiet: true, focused: true })]));
ok(kinds(e) === 'window-opened,window-focused', 'a person-only window opening is told as windows_context lists it');
e = desktopEvents(look([W('a#1', { focused: true }), W('b#1')]), look([W('a#1'), W('b#1', { focused: true })]));
ok(kinds(e) === 'window-focused' && e[0].win === 'b#1', 'the focus moved');
e = desktopEvents(look([]), look([], { desktopDialogs: 1, prompt: true }));
ok(kinds(e) === 'dialog-opened,prompt-shown' && e[0].detail === 'of=desktop' && e[0].win === '', 'a dialog of the desktop and a system prompt');
e = desktopEvents(look([], { desktopDialogs: 1, prompt: true }), look([]));
ok(kinds(e) === 'dialog-closed,prompt-gone', 'both gone');
e = desktopEvents(look([], { notes: [{ id: 1, app: 'mail' }] }), look([], { notes: [{ id: 2, app: 'backup' }, { id: 1, app: 'mail' }] }));
ok(kinds(e) === 'notification' && e[0].app === 'backup', 'a new notification: its app only');
e = desktopEvents(look([]), look([], { notes: [{ id: 3, app: 'linux:Some App' }] }));
ok(e.length === 1 && e[0].app === '', 'an app whose id has a space: told without it');
e = desktopEvents(look([]), look([], { notes: [{ id: 3, app: 'linux:Some App' }], noApp: false }));
ok(e.length === 0, 'and not at all under an allowlist');
// nothing but ids and closed words ever leaves
e = desktopEvents(look([]), look([W('bad id with spaces'), W('a#1', { title: 'Secret plan', app: 'a b' }), W('c#1', { title: 'Secret plan' })]));
ok(e.length === 1 && e[0].win === 'c#1' && e[0].app === 'c' && !JSON.stringify(e).includes('Secret'), 'a window whose id or app id is no id is dropped (it would slip past an allowlist); a title never travels');
ok(e.every((x) => DESKTOP_EVENT_KINDS.includes(x.kind) && /^[a-z0-9._:=, -]*$/.test(x.detail)), 'every kind is of the closed list, every detail of the closed alphabet');
ok(eventId('org.gnome.Calculator') === 'org.gnome.Calculator' && eventId('a b') === '' && eventId('x'.repeat(129)) === '' && eventId(7) === '', 'eventId');
const many = Array.from({ length: 200 }, (_, i) => W(`w#${i}`));
ok(desktopEvents(look([]), look(many)).length === EVENTS_PER_LOOK, 'a storm is cut');
e = desktopEvents(look([W('a#1', { kind: 'weird' })]), look([W('a#1', { kind: 'weird' }), W('b#1', { kind: 'x y' })]));
ok(e[0].detail === 'kind=native', 'an unknown kind is said as native');

console.log(`${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
