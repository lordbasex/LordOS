// hands_model_test.mjs — Hands' reader (sdk/handsmodel.js, docs/HANDS.md): the UI tree as text with ref_N ids. Refs stay
// the same for a node while it lives; a password's value, a protected node's text, a handsDeny node and the system band
// never come out; find; the windows list and the allowlist; and the prompt's texts claim nothing is verified.
import { serializeTree, findNodes, makeRefs, roleOf, windowsList, matchApp, filterLog, allowed, clean, blackoutNodes, optionIndex, unionBox, reachUp, lendTarget, setOpen, openLevel, describeTarget, codeWindowKind, typedIntoWord, TYPED_SAFE_LINUX_IDS, shownApp, isolatedAppOf, windowKind, runningIsolated, unframedWindow, setterError, appOfWindow, androidOpenStep, launchedWindow } from '../../sdk/handsmodel.js';
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';

let pass = 0, fail = 0;
const yes = (name, v) => { if (v) pass++; else { fail++; console.log(`FAIL ${name}`); } };
const eq = (name, a, b) => yes(`${name}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`, JSON.stringify(a) === JSON.stringify(b));

// a host tree as runtime/index.js keeps it
let nextId = 1;
const boxes = new Map();
function node(type, props = {}, kids = [], box = [0, 0, 100, 20]) {
  const n = { id: nextId++, type, props, style: {}, first: null, next: null, text: undefined };
  boxes.set(n.id, box);
  let prev = null;
  for (const k of kids) { if (prev) prev.next = k; else n.first = k; prev = k; k.parent = n; }
  return n;
}
const raw = (text) => { const n = node('raw', {}, []); n.text = text; return n; };
const text = (s, box) => node('text', {}, [raw(s)], box);
const box = (n) => boxes.get(n.id) || null;
const noop = () => {};

const field = node('view', { accessibilityRole: 'textfield', accessibilityLabel: 'Search', accessibilityValue: 'groceries', onClick: noop }, [text('groceries')], [10, 40, 200, 28]);
const pwd = node('view', { accessibilityRole: 'textfield', accessibilityLabel: 'Password', accessibilityValue: 'hunter2', accessibilityState: { secure: true }, protected: true, onClick: noop },
  [text('•••••••')], [10, 80, 200, 28]);
const save = node('view', { accessibilityRole: 'button', onClick: noop }, [text('Save')], [220, 40, 60, 28]);
const denied = node('view', { handsDeny: true }, [node('view', { accessibilityRole: 'switch', accessibilityState: { checked: true }, onClick: noop }, [text('Let an AI agent use this computer')])]);
const plain = node('view', { onClick: noop }, [text('Open recent')], [10, 120, 120, 20]);
const hiddenNode = node('view', { accessibilityRole: 'button', onClick: noop }, [text('Hidden')], [0, 0, 50, 20]);
hiddenNode.hidden = true;
const win = node('view', { lordWin: 'notes', accessibilityLabel: 'Notes' }, [field, pwd, save, denied, plain, hiddenNode], [0, 0, 800, 600]);
const base = node('view', {}, [win], [0, 0, 1280, 800]);
const sysPrompt = node('view', { accessibilityRole: 'button', onClick: noop }, [text('Allow access to your camera')], [500, 300, 200, 40]);
const system = node('view', {}, [sysPrompt], [0, 0, 1280, 800]);
const menu = node('view', {}, [node('view', { accessibilityRole: 'menuitem', onClick: noop }, [text('Import…')], [20, 30, 160, 24])], [0, 0, 1280, 800]);
const roots = [{ node: base, z: 0 }, { node: menu, z: 50 }, { node: system, z: 100 }];

const refs = makeRefs();
const a = serializeTree(roots, { box, refs }).text;
const b = serializeTree(roots, { box, refs }).text;
eq('refs stay the same between reads', a, b);
yes('a window with its id', /window "Notes" id=notes \[ref_\d+\]/.test(a));
yes('a text field with its value', a.includes('textfield "Search"') && a.includes('value="groceries"'));
yes('a button', /button "Save" \[ref_\d+\]/.test(a));
yes('a clickable view named by its text', /clickable "Open recent"/.test(a));
yes('a menu item from the popover layer', /menuitem "Import…"/.test(a));
yes('a password\'s value never', !a.includes('hunter2'));
yes('a protected node shows as protected, nothing inside', a.includes('protected "Password"') && !a.includes('•••'));
yes('a handsDeny node and its inside never', !a.includes('Let an AI agent'));
yes('the system band never (a permission prompt)', !a.includes('camera'));
yes('a hidden node never', !a.includes('Hidden'));
yes('boxes', a.includes('@220,40 60x28'));
const saveRef = /button "Save" \[(ref_\d+)\]/.exec(a)[1];
yes('a ref names its node', refs.nodeOf(saveRef) === save);
save.deleted = true;
yes('a deleted node\'s ref is gone', refs.nodeOf(saveRef) === null);
save.deleted = false;
yes('… back', refs.nodeOf(saveRef) === save);
const again = makeRefs();
yes('a new reader starts again', serializeTree(roots, { box, refs: again }).text.includes('[ref_1]'));

const inter = serializeTree(roots, { box, refs, filter: 'interactive' }).text;
yes('interactive: no texts', !/^\s*text /m.test(inter) && inter.includes('button "Save"'));
yes('interactive: no password value either', !inter.includes('hunter2'));

// even a caller that passed the system band, or a secure field without protected, leaks nothing
const sneaky = node('view', { accessibilityRole: 'textfield', accessibilityValue: 'secret', accessibilityState: { secure: true }, onClick: noop }, [], [0, 0, 10, 10]);
const t2 = serializeTree([{ node: node('view', {}, [sneaky]), z: 0 }], { box, refs }).text;
yes('a secure field without protected: no value', !t2.includes('secret'));
// a getter is never run
const trap = { accessibilityRole: 'button' };
let ran = false;
Object.defineProperty(trap, 'accessibilityLabel', { get() { ran = true; return 'x'; }, enumerable: true });
serializeTree([{ node: node('view', {}, [node('view', trap, [])]), z: 0 }], { box, refs });
yes('a getter in props is never run', !ran);
eq('roles', [roleOf(text('x')), roleOf(node('surface')), roleOf(node('view', { accessibilityRole: 'evil' }))], ['text', 'app', '']);
eq('clean: controls and bidi', clean('a‮b\nc\u0007d'), 'a b c d');

// a zero-size anchor (a theme's menu bar) still shows what it holds
{
  const item = node('view', { onClick: noop }, [text('File')], [10, 2, 40, 24]);
  const anchor = node('view', {}, [item], [0, 0, 0, 0]);
  yes('what a zero-size anchor holds is read', serializeTree([{ node: node('view', {}, [anchor]), z: 20 }], { box, refs }).text.includes('clickable "File"'));
}

// clipped out of sight: a ScrollView's row below its box
const rowOut = node('view', { accessibilityRole: 'row', onClick: noop }, [text('Far away')], [0, 900, 100, 20]);
const scroller = node('view', {}, [rowOut], [0, 0, 300, 300]);
scroller.style = { overflow: 'hidden' };
yes('clipped out of sight: left out', !serializeTree([{ node: scroller, z: 0 }], { box, refs }).text.includes('Far away'));

const f = findNodes(roots, 'save button', { box, refs }).text;
yes('find: the Save button first', f.startsWith('button "Save"'));
yes('find: never the system band', !findNodes(roots, 'camera', { box, refs }).text);
yes('find: never a password value', !findNodes(roots, 'hunter2', { box, refs }).text);

const list = windowsList([{ id: 'notes', app: 'notes', title: 'Notes', x: 1, y: 2, w: 3, h: 4 }, { id: 'files#2', app: 'files', x: 0, y: 0, w: 9, h: 9 }],
  { focusedId: 'notes', allow: ['notes'] });
eq('windows with an allowlist', list.map((w) => [w.id, w.focused]), [['notes', true]]);
yes('allowed: empty list = every app', allowed([], 'x') && !allowed(['a'], 'x'));
eq('an app by name, accents ignored', matchApp([{ id: 'notes', name: 'Notas' }], 'notas')?.id, 'notes');
// (ws170 QA BUG-17) a window's screenshot grows to hold its own open pop-up; a box that isn't one is left out
eq('the frame alone', unionBox([140, 44, 880, 600], []), [140, 44, 880, 600]);
eq('a list hanging past its bottom', unionBox([140, 44, 880, 600], [[460, 470, 220, 180]]), [140, 44, 880, 606]);
eq('bad boxes ignored', unionBox([0, 0, 10, 10], [[5, 5, 0, 9], null, [1, 2], [NaN, 0, 5, 5]]), [0, 0, 10, 10]);
// (ws170 QA BUG-17) set_value on a pop-up (Settings → AI → Voice → Language) or a segmented control
const OPTS = [['es', 'Español'], ['en', 'English'], ['pt', 'Português'], ['fr', 'Français', true], ['de', 'Deutsch']];
eq('an option by its value', optionIndex(OPTS, 'pt'), 2);
eq('… by its label', optionIndex(OPTS, 'English'), 1);
eq('… by its label, case and accents ignored', optionIndex(OPTS, 'espanol'), 0);
eq('… by the one label it starts', optionIndex(OPTS, 'Deu'), 4);
eq('a disabled one never', optionIndex(OPTS, 'Français'), -1);
eq('none, or more than one meant', [optionIndex(OPTS, 'Klingon'), optionIndex([['a', 'Port A'], ['b', 'Port B']], 'Port')], [-1, -1]);
eq('numbers as values', optionIndex([[25, '25 %'], [50, '50 %']], '50'), 1);
// (ws170 QA BUG-23) a Linux app as the launcher's search finds it: Name[es] shown, its .desktop Name, its id
const LA = [{ id: 'notes', name: 'Notas' }, { id: 'desktop:lordos-toolkit-audit', desktopId: 'lordos-toolkit-audit', name: 'Auditoría de toolkits', aliases: ['Toolkit Audit'] }];
eq('a Linux app by its shown name', matchApp(LA, 'Auditoría de toolkits')?.id, 'desktop:lordos-toolkit-audit');
eq('… by its .desktop Name in English', matchApp(LA, 'Toolkit Audit')?.id, 'desktop:lordos-toolkit-audit');
eq('… by desktop:<id> and by <id>', [matchApp(LA, 'desktop:lordos-toolkit-audit')?.id, matchApp(LA, 'lordos-toolkit-audit')?.id], ['desktop:lordos-toolkit-audit', 'desktop:lordos-toolkit-audit']);
// QA 2026-12-13 (Android apps through Hands): B6 by its package alone; B11 an open window comes forward; B5 Android stopped
// or paused is said (starting it is an administrator action, never an agent's); the loading window is never the app's
{
  const AA = [{ id: 'desktop:waydroid.org.woheller69.level', name: 'Nivel', desktopId: 'waydroid.org.woheller69.level', pkg: 'org.woheller69.level' },
    { id: 'desktop:waydroid.org.schabi.newpipe', name: 'NewPipe', desktopId: 'waydroid.org.schabi.newpipe', pkg: 'org.schabi.newpipe' }];
  eq('an Android app by its package', matchApp(AA, 'org.woheller69.level')?.id, 'desktop:waydroid.org.woheller69.level');
  eq('… by its shown name and by its desktop id', [matchApp(AA, 'nivel')?.id, matchApp(AA, 'waydroid.org.schabi.newpipe')?.id], ['desktop:waydroid.org.woheller69.level', 'desktop:waydroid.org.schabi.newpipe']);
  eq('a name it does not have: not found', matchApp(AA, 'Bubble'), null);
  eq('an app whose id is that string keeps the answer (ids before packages)', matchApp([...AA, { id: 'flatpak:org.schabi.newpipe', name: 'NewPipe (Flatpak)', desktopId: 'org.schabi.newpipe' }], 'org.schabi.newpipe')?.id, 'flatpak:org.schabi.newpipe');
  const up = { running: true, frozen: false, ready: true };
  const ws = [{ id: 'notes', app: 'notes' }, { id: 'linux#4', app: 'linux', args: { appId: 'waydroid.org.schabi.newpipe' } }, { id: 'linux#9', app: 'linux', args: { appId: 'waydroid.org.schabi.newpipe' } }];
  eq('open: its window is there → that one (the newest)', androidOpenStep(ws, 'org.schabi.newpipe', up), { window: 'linux#9' });
  eq('open: its window is there even with Android paused', androidOpenStep(ws, 'org.schabi.newpipe', { running: true, frozen: true }), { window: 'linux#9' });
  eq('open: another app\'s window is not its own', androidOpenStep(ws, 'org.schabi.newpip', up), {});
  eq('open: running → launched', androidOpenStep([], 'org.woheller69.level', up), {});
  eq('open: starting (not ready yet) → launched, it waits by itself', androidOpenStep([], 'org.woheller69.level', { running: true, frozen: false, ready: false }), {});
  eq('open: stopped → told', androidOpenStep([], 'org.woheller69.level', { running: false }), { error: 'android-off' });
  eq('open: paused → told', androidOpenStep([], 'org.woheller69.level', { running: true, frozen: true, ready: true }), { error: 'android-off' });
  eq('open: state unknown → told (fail closed)', androidOpenStep([], 'org.woheller69.level', null), { error: 'android-off' });
  const ofApp = (w) => w.args?.appId === 'waydroid.org.schabi.newpipe';
  eq('launched: never the loading window', launchedWindow([{ id: 'androidstart#org.schabi.newpipe', app: 'androidstart' }], ofApp, 'androidstart'), null);
  eq('launched: the app\'s own window', launchedWindow([{ id: 'androidstart#org.schabi.newpipe', app: 'androidstart' }, { id: 'x', app: 'linux' }, { id: 'linux#7', app: 'linux', args: { appId: 'waydroid.org.schabi.newpipe' } }], ofApp, 'androidstart')?.id, 'linux#7');
  eq('launched: else the first new one', launchedWindow([{ id: 'x', app: 'linux' }], ofApp, 'androidstart')?.id, 'x');
  eq('launched: an Android app takes only its own (another one Android brought back is not it)', launchedWindow([{ id: 'linux#16', app: 'linux', args: { appId: 'waydroid.com.android.settings' } }], ofApp, 'androidstart', true), null);
  eq('launched: … its own when it comes', launchedWindow([{ id: 'linux#16', app: 'linux', args: { appId: 'waydroid.com.android.settings' } }, { id: 'linux#17', app: 'linux', args: { appId: 'waydroid.org.schabi.newpipe' } }], ofApp, 'androidstart', true)?.id, 'linux#17');
}
eq('… by a word of its name', matchApp(LA, 'toolkits')?.id, 'desktop:lordos-toolkit-audit');
eq('no app of that name: null', matchApp(LA, 'Calculadora científica'), null);
// (0.8.9.6.3) handoff's app: only the lendable person-only apps and Settings pages, by id or shown name
const LT = [{ id: 'backup', names: ['Copias', 'Backups'] }, { id: 'disks', names: ['Discos'] },
  { id: 'settings:network', names: ['Red', 'Network'] }, { id: 'settings:privacy', names: ['Privacidad'] }];
eq('lend: an app by id and by name', [lendTarget(LT, 'backup'), lendTarget(LT, 'Copias'), lendTarget(LT, 'copias ')], ['backup', 'backup', 'backup']);
eq('lend: a Settings page every way', [lendTarget(LT, 'settings:network'), lendTarget(LT, 'Settings > Network'), lendTarget(LT, 'Configuración › Red', ['Configuración']),
  lendTarget(LT, 'network'), lendTarget(LT, 'Red')], ['settings:network', 'settings:network', 'settings:network', 'settings:network', 'settings:network']);
eq('lend: nothing else (a page not lendable, another app, an unknown head)', [lendTarget(LT, 'Settings > Session'), lendTarget(LT, 'passwords'),
  lendTarget(LT, 'Files > Copias'), lendTarget(LT, ''), lendTarget(LT, 'x'.repeat(80))], [null, null, null, null, null]);
eq('lend: "Settings > Copias" is not the Backups app', lendTarget(LT, 'Settings > Copias'), null);
eq('an exact id wins over a name', matchApp([{ id: 'x', name: 'notes' }, { id: 'notes', name: 'Notas' }], 'notes')?.id, 'notes');
eq('log lines that hold the pattern', filterLog('a error 1\nb ok\nc ERROR 2', 'error', 1), 'c ERROR 2');

// an allowlisted screenshot: everything is black but the allowed window and the menus tied to it (fail closed)
{
  const wallpaper = node('image', {});
  const widget = node('view', {}, [text('Weather 21°')]);
  const allowedWin = node('view', { lordWin: 'notes' }, [text('My note')]);
  const otherWin = node('view', { lordWin: 'mail' }, [text('Inbox: 3 secrets')]);
  const windowsBox = node('view', {}, [allowedWin, otherWin]);
  const themeRoot = node('view', {}, [wallpaper, widget, windowsBox]);
  const dockItem = node('view', {}, [text('Terminal')]);
  const barMenu = node('view', {}, [text('File Edit')]);
  const floating = node('view', {}, [text('pip video')]);
  const search = node('view', {}, [text('Search')]);
  const myMenu = node('view', { handsWin: 'notes' }, [text('Import…')]);
  const otherMenu = node('view', { handsWin: 'mail' }, [text('Forward')]);
  const clip = node('view', {}, [text('Clipboard: password123')]);
  const emoji = node('view', {}, [text('😀')]);
  const mySheet = node('view', { handsWin: 'notes' }, [text('Delete note?')]);
  const tip = node('view', {}, [text('tooltip')]);
  const drag = node('view', {}, [text('drag')]);
  const banner = node('view', {}, [text('New mail from Ana')]);
  const prompt = node('view', {}, [text('Allow camera?')]);
  const L = (z, ...kids) => ({ node: node('view', {}, kids), z });
  const allRoots = [{ node: themeRoot, z: 0 }, L(10, dockItem), L(20, barMenu), L(30, floating), L(40, search), L(50, myMenu, otherMenu, clip, emoji),
    L(60, mySheet), L(80, tip), L(90, drag), L(95, banner), L(100, prompt)];
  const kept = (n) => n === allowedWin || (n.props.handsWin === 'notes');
  const black = new Set(blackoutNodes(allRoots, kept));
  const is = (n) => black.has(n.id);
  yes('the allowed window is not blacked', !is(allowedWin) && !is(themeRoot) && !is(windowsBox));
  yes('its menu and its sheet are not blacked', !is(myMenu) && !is(mySheet));
  yes('the wallpaper and the desktop\'s widgets: black', is(wallpaper) && is(widget));
  yes('another app\'s window: black', is(otherWin));
  for (const [z, n, name] of [[10, dockItem, 'the Dock'], [20, barMenu, 'the menu bar'], [30, floating, 'floating windows'], [40, search, 'search'],
    [50, otherMenu, 'another window\'s menu'], [50, clip, 'the clipboard panel'], [50, emoji, 'the emoji panel'], [80, tip, 'tooltips'],
    [90, drag, 'drag images'], [95, banner, 'notifications']]) yes(`layer ${z}: ${name} black`, is(n));
  yes('the system band is left to lord-server (always black there)', !is(prompt));
  const none = new Set(blackoutNodes(allRoots, () => false));
  yes('nothing allowed: every surface black', none.has(wallpaper.id) && none.has(widget.id) && none.has(windowsBox.id) && none.has(dockItem.id) && none.has(myMenu.id));
}

// the prompt and the settings claim no identity: the name and the program are reported, never verified
const root = fileURLToPath(new URL('../../', import.meta.url));
const cat = JSON.parse(readFileSync(`${root}assets/locales/en/hands.json`, 'utf8'));
const texts = Object.values(cat).flatMap((v) => (typeof v === 'string' ? [v] : Object.values(v)));
yes('no text claims a verified identity', texts.every((s) => !/verified|trusted|system program/i.test(s.replace(/not verified/gi, ''))));
yes('the prompt says the name and program are not verified', /not verified/.test(cat['prompt.reported']));
yes('the prompt says a program of the account asked', /program running on your account/.test(cat['prompt.title']));

// ---- a lent window (docs/HANDS.md "Preparing a window") ----
{
  const ssid = node('view', { accessibilityRole: 'textfield', accessibilityLabel: 'Network name', accessibilityValue: 'Home', onClick: noop }, [], [300, 100, 200, 28]);
  const pass = node('view', { accessibilityRole: 'textfield', accessibilityLabel: 'Wi-Fi password', accessibilityValue: 'hunter2', protected: true, onClick: noop }, [], [300, 140, 200, 28]);
  const join = node('view', { accessibilityRole: 'button', onClick: noop, handsFinal: 'auto' }, [text('Join')], [300, 180, 80, 28]);
  const forget = node('view', { accessibilityRole: 'button', onClick: noop, handsFinal: true }, [text('Forget')], [400, 180, 80, 28]);
  const confirm = node('view', { handsDeny: true }, [node('view', { accessibilityRole: 'button', onClick: noop }, [text('Erase everything')])]);
  const page = node('view', { handsDeny: 'person', handsSurface: 'settings:network' }, [ssid, pass, join, forget, confirm], [250, 0, 550, 600]);
  const sidebar = node('view', { accessibilityRole: 'button', onClick: noop, handsFinal: 'auto' }, [text('Wallpaper')], [0, 100, 200, 28]);
  const setWin = node('view', { lordWin: 'settings' }, [sidebar, page], [0, 0, 800, 600]);
  const other = node('view', { lordWin: 'backup', handsDeny: 'person' }, [node('view', { accessibilityRole: 'button', onClick: noop }, [text('Restore all')])], [0, 0, 400, 300]);
  const r2 = [{ node: setWin, z: 0, win: 'settings', title: 'Settings' }, { node: other, z: 0, win: 'backup', title: 'Backups' }];
  const closed = serializeTree(r2, { box }).text;
  yes('not lent: the person-only page is not read', !/Network name|Join|Forget/.test(closed) && /Wallpaper/.test(closed));
  yes('not lent: a person-only app is not read', !/Restore all/.test(closed));
  const open = serializeTree(r2, { box, lent: 'settings' }).text;
  yes('lent: its page is read', /Network name/.test(open) && /value="Home"/.test(open));
  yes('lent: a password never: no value', /protected "Wi-Fi password"/.test(open) && !/hunter2/.test(open));
  yes('lent: a handsDeny true inside it never', !/Erase everything/.test(open));
  yes('lent: another person-only window stays closed', !/Restore all/.test(open));
  yes('lent: the final controls say so', /button "Join" \[ref_\d+\][^\n]*\{final\}/.test(open) && /button "Forget" \[ref_\d+\][^\n]*\{final\}/.test(open));
  yes('lent: auto-final only inside the lent window or a person-only surface', /button "Wallpaper" \[ref_\d+\][^\n]*\{final\}/.test(open));
  const notLentWallpaper = serializeTree(r2, { box }).text;
  yes('a normal window: an auto button is not final', !/Wallpaper[^\n]*\{final\}/.test(notLentWallpaper));
  yes('find in the lent window', /Join/.test(findNodes(r2, 'Join', { box, lent: 'settings' }).text) && !findNodes(r2, 'Join', { box }).text);
  setWin.isContainer = false;
  const up = (n, l) => reachUp(n, l);
  yes('reachUp: not lent', up(ssid, null).reach === 'never');
  yes('reachUp: lent', up(ssid, 'settings').reach === 'lent' && !up(ssid, 'settings').final);
  yes('reachUp: final', up(join, 'settings').final && up(forget, 'settings').final && up(forget, null).reach === 'never');
  yes('reachUp: a password field never', up(pass, 'settings').reach === 'never');
  yes('reachUp: a free control', up(sidebar, null).reach === '' && !up(sidebar, null).final && up(sidebar, 'settings').final);
  // (security scan 0.8.9.6.3, F4) the person lent Settings > Network: the window switched to another person-only page
  // (Users) is out of reach until lord-server's look ends the grant; the page lent, and a key list naming it, stay reachable
  yes('reachUp: the page lent, by its key', reachUp(ssid, 'settings', 'settings:network').reach === 'lent');
  yes('reachUp: another page of the lent window: never', reachUp(ssid, 'settings', 'settings:users').reach === 'never');
  yes('reachUp: one of several keys lent', reachUp(ssid, 'settings', 'settings:general settings:network').reach === 'lent');
  const asNetwork = serializeTree(r2, { box, lent: 'settings', lentKey: 'settings:network' }).text;
  const asUsers = serializeTree(r2, { box, lent: 'settings', lentKey: 'settings:users' }).text;
  yes('reader: the page lent is read', /Network name/.test(asNetwork) && /value="Home"/.test(asNetwork));
  yes('reader: a page the person didn\'t lend is not', !/Network name|Join|Forget/.test(asUsers) && /Wallpaper/.test(asUsers));
  yes('find: nor found there', !findNodes(r2, 'Join', { box, lent: 'settings', lentKey: 'settings:users' }).text);
}

// a MenuButton's destructive item (sdk/controls.jsx MenuRow: finalOf(it.final, it.danger || it.destructive) → 'auto') in a
// menu tied to the lent window (handsWin) is final; the same menu of a window that isn't lent is not
{
  const src = readFileSync(new URL('../../sdk/controls.jsx', import.meta.url), 'utf8');
  // one predicate for both and for a skin's menu (menunav.js rowFinal; QA Round 7 review)
  yes('MenuRow: a destructive item is auto-final', /handsFinal=\{rowFinal\(it\)\}/.test(src));
  const ctx = readFileSync(new URL('../../sdk/contextmenu.jsx', import.meta.url), 'utf8');
  yes('ContextMenu: a destructive item is auto-final', /handsFinal=\{rowFinal\(it\)\}/.test(ctx));
  const nav = await import(new URL('../../sdk/menunav.js', import.meta.url));
  yes('rowFinal: final true, danger or destructive auto, final false nothing', nav.rowFinal({ final: true }) === true && nav.rowFinal({ danger: true }) === 'auto'
    && nav.rowFinal({ destructive: true }) === 'auto' && nav.rowFinal({ danger: true, final: false }) === undefined && nav.rowFinal({ label: 'a' }) === undefined && nav.rowFinal('-') === undefined);
  const item = node('view', { accessibilityRole: 'menuitem', onClick: noop, handsFinal: 'auto' }, [text('Remove account')], [300, 300, 160, 24]);
  const keep = node('view', { accessibilityRole: 'menuitem', onClick: noop }, [text('Rename')], [300, 324, 160, 24]);
  const pop = node('view', { handsWin: 'settings' }, [item, keep], [300, 300, 160, 48]);
  const layer = node('view', {}, [pop], [0, 0, 1280, 800]);
  const lentMenu = serializeTree([{ node: layer, z: 50 }], { box, lent: 'settings' }).text;
  yes('lent: a destructive menu item says {final}', /menuitem "Remove account" \[ref_\d+\][^\n]*\{final\}/.test(lentMenu) && !/Rename[^\n]*\{final\}/.test(lentMenu));
  const plainMenu = serializeTree([{ node: layer, z: 50 }], { box }).text;
  yes('not lent: the same item is not final', /Remove account/.test(plainMenu) && !/Remove account[^\n]*\{final\}/.test(plainMenu));
}

// ---- levels (docs/HANDS.md "Levels"): at `full` the person-only surfaces are read and reached, marked; 'never' never ----
{
  const del = node('view', { accessibilityRole: 'button', onClick: noop, handsFinal: 'auto', accessibilityLabel: 'Delete account' }, [], [20, 40, 80, 20]);
  const name = node('textinput', { accessibilityRole: 'textfield', accessibilityLabel: 'User name', value: 'ana' }, [], [20, 70, 200, 20]);
  const pw = node('textinput', { accessibilityRole: 'textfield', accessibilityLabel: 'Password', accessibilityState: { secure: true }, value: 'hunter2' }, [], [20, 100, 200, 20]);
  const users = node('view', { handsDeny: true }, [del, name, pw], [0, 30, 400, 200]);          // a page that is never lent
  const net = node('view', { handsDeny: 'person', handsSurface: 'settings:network' }, [node('view', { accessibilityRole: 'button', onClick: noop }, [text('Join')], [20, 240, 60, 20])], [0, 230, 400, 60]);
  const handsBtn = node('view', { accessibilityRole: 'switch', onClick: noop, accessibilityLabel: 'Let an AI agent use this computer' }, [], [20, 310, 60, 20]);
  const handsPage = node('view', { handsDeny: 'never' }, [handsBtn], [0, 300, 400, 60]);
  const prot = node('view', { protected: true }, [text('recovery key 1234')], [0, 370, 400, 20]);
  const free = node('view', { accessibilityRole: 'button', onClick: noop }, [text('Wallpaper')], [20, 400, 80, 20]);
  const frame = node('view', { lordWin: 'settings' }, [users, net, handsPage, prot, free], [0, 0, 400, 440]);
  const roots = [{ node: frame, z: 0, win: 'settings', title: 'Settings' }];
  const below = serializeTree(roots, { box }).text;
  yes('below full: no person-only surface is read', !/Delete account|User name|Join|Let an AI agent/.test(below) && /Wallpaper/.test(below));
  yes('below full: reachUp never, and no key in', reachUp(del).reach === 'never' && reachUp(handsBtn).reach === 'never' && !openLevel());
  setOpen(true);
  const full = serializeTree(roots, { box }).text;
  setOpen(false);
  yes('full: the person-only surfaces are read', /Delete account/.test(full) && /User name/.test(full) && /Join/.test(full) && /Wallpaper/.test(full));
  yes('full: they are marked, and their final controls too', /button "Delete account"[^\n]*\{[^}\n]*final[^}\n]*\}/.test(full) && /\{[^}\n]*person-only[^}\n]*\}/.test(full) && !/Wallpaper[^\n]*person-only/.test(full));
  yes('full: Hands\' own page (never) is not read', !/Let an AI agent/.test(full));
  yes('full: a password\'s value and a protected node\'s text are not read', !/hunter2/.test(full) && !/recovery key/.test(full));
  setOpen(true);
  const rDel = reachUp(del), rNet = reachUp(net.first), rHands = reachUp(handsBtn), rProt = reachUp(prot.first), rFree = reachUp(free);
  const found = findNodes(roots, 'agent', { box }).text;
  setOpen(false);
  yes('full: reachUp opens person-only, with final and the person mark', rDel.reach === '' && rDel.final === true && rDel.person === true && rNet.reach === '' && rNet.person === true);
  yes('full: reachUp keeps never and protected closed', rHands.reach === 'never' && rProt.reach === 'never' && rFree.reach === '' && !rFree.person);
  yes('full: find does not find what is never', !/Let an AI agent/.test(found || ''));
  yes('open is only for the answer it was set for', !openLevel() && reachUp(del).reach === 'never' && !/Delete account/.test(serializeTree(roots, { box }).text));
  // the log's description of a target
  const row = node('view', { accessibilityRole: 'row', onClick: noop }, [text('Invoice from the bank 4411')], [0, 0, 300, 20]);
  const term = node('terminal', {}, [], [0, 0, 300, 200]);
  const btnText = text('Save draft');
  const btn = node('view', { accessibilityRole: 'button', onClick: noop }, [btnText], [0, 0, 80, 20]);
  yes('log: a button says its role and name, found from the text inside it', describeTarget(btnText).role === 'button' && describeTarget(btnText).name === 'Save draft');
  yes('log: a row says its role, never its name', describeTarget(row.first).role === 'row' && describeTarget(row.first).name === '');
  yes('log: a terminal says only that it is one', describeTarget(term).terminal === true && describeTarget(term).name === '');
  yes('log: a password field says its label, never its value', describeTarget(pw).role === 'textfield' && describeTarget(pw).name === '' );
  yes('log: nothing of a never or protected place', describeTarget(handsBtn).role === '' && describeTarget(prot.first).role === '');
  { // (security review) where what is typed may run: every Linux app's and machine's window, fail closed
    const lin = (appId, extra) => ({ id: 'linux#7', app: 'linux', args: { surface: 7, appId, ...(extra || {}) } });
    yes('code: an unknown Linux app, an IDE, a terminal emulator and one with no app id all count',
      ['code', 'com.visualstudio.code', 'org.gnome.terminal', 'some-new-app', ''].every((a) => codeWindowKind(lin(a)) === 'linux'));
    yes('code: an X11 app counts', codeWindowKind(lin('xterm', { x11: true })) === 'linux');
    yes('code: a listed browser, by its id or its .desktop name, does not', ['firefox', 'Firefox', 'org.mozilla.firefox.desktop', 'chromium'].every((a) => codeWindowKind(lin(a)) === ''));
    yes('code: a lookalike id is not the browser', codeWindowKind(lin('firefox-shell')) === 'linux' && codeWindowKind(lin('xfirefox')) === 'linux');
    yes('code: a LordOS web app and a LordOS package\'s own app do not', codeWindowKind(lin('lordos-web.x.y', { web: { app: 'x' } })) === '' && codeWindowKind(lin('mail', { pkg: true, own: 'mail' })) === '');
    yes('code: an app that only CLAIMS a LordOS app id (no word from lord-server) counts as any Linux app', codeWindowKind(lin('mail', { pkg: true })) === 'linux');
    yes('code: a machine\'s console, display and guest window count', codeWindowKind({ id: 'machines#vm1', app: 'machines', args: { machine: '/m', name: 'm' } }) === 'vm' &&
      codeWindowKind({ id: 'machines#h', app: 'machines', args: { head: { dir: '/m', k: 1 } } }) === 'vm' && codeWindowKind({ id: 'machines#g', app: 'machines', args: { guestWin: { dir: '/m', gid: 3 } } }) === 'vm' &&
      codeWindowKind({ id: 'machines#new', app: 'machines', args: {} }) === 'vm');
    yes('code: the Machines library, a machine\'s settings, snapshots and storage do not', codeWindowKind({ id: 'machines', app: 'machines' }) === '' &&
      ['configure', 'snapshots', 'storage', 'settings'].every((k) => codeWindowKind({ id: `machines#${k}`, app: 'machines', args: { [k]: 'x' } }) === ''));
    yes('code: a native window does not; nothing is nothing', codeWindowKind({ id: 'notes', app: 'notes' }) === '' && codeWindowKind(null) === '');
    // (QA Round 15, AW-1) the approval prompt's words for where the keys go: one closed word per kind of target
    yes('into: an Android app\'s window and Android\'s own say android', typedIntoWord(lin('waydroid.org.fossify.notes'), false) === 'android' && typedIntoWord(lin('Waydroid'), false) === 'android');
    yes('into: a bare "waydroid." or a lookalike is a Linux app', typedIntoWord(lin('waydroid.'), false) === 'linux' && typedIntoWord(lin('xwaydroid.app'), false) === 'linux' && typedIntoWord(lin('waydroid'), false) === 'linux');
    yes('into: a machine\'s console says machine', typedIntoWord({ id: 'machines#vm1', app: 'machines', args: { machine: '/m', name: 'm' } }, false) === 'machine');
    yes('into: any other Linux app says linux', typedIntoWord(lin('com.visualstudio.code'), false) === 'linux' && typedIntoWord(lin(''), false) === 'linux');
    yes('into: a terminal is a terminal wherever it is', typedIntoWord(lin('org.gnome.terminal'), true) === 'terminal' && typedIntoWord({ id: 'terminal', app: 'terminal' }, true) === 'terminal' && typedIntoWord(null, true) === 'terminal');
    yes('into: what does not count says nothing (the generic words)', typedIntoWord(lin('firefox'), false) === '' && typedIntoWord({ id: 'notes', app: 'notes' }, false) === '' && typedIntoWord(null, false) === '');
    yes('code: the exemption list is short, lower case and holds no terminal', TYPED_SAFE_LINUX_IDS.size <= 20 && [...TYPED_SAFE_LINUX_IDS].every((x) => x === x.toLowerCase() && !/term|konsole|foot|kitty|code|shell/.test(x)));
  }
  { // (security review) a menu item, a tab and a link are often a file's, a folder's or a page's name: role only
    const mk = (role) => node('view', { accessibilityRole: role, onClick: noop }, [text('report-2026.pdf')], [0, 0, 100, 20]);
    yes('log: a menu item, a tab and a link say their role, never their name',
      ['menuitem', 'tab', 'link'].every((r) => { const d = describeTarget(mk(r)); return d.role === r && d.name === ''; }));
  }
}

// ---- the persistent grant (step 3 of the Hands plan): what the page shows, what it would change, when the shell serves
{
  const { grantView, grantChange, shouldServe, peerOf } = await import('../../sdk/handsmodel.js');
  const off = grantView(undefined);
  eq('grant: nothing known is off, approve (Alma readonly and not let in), nowhere to confirm', off, { on: false, lockable: false, nopassword: false, stored: false, levels: { other: 'approve', claude: 'approve', alma: 'readonly' }, almaUse: false, android: { other: false, claude: false }, androidTold: false, androidApps: [], pending: null });
  const p = grantView({ on: true, lockable: true, levels: { other: 'safe', claude: 'full', alma: 'root' }, pending: { on: false, levels: { claude: 'x' }, left: 123.7 } });
  eq('grant: a level that is not one reads as approve, Alma\'s as readonly', p.levels, { other: 'safe', claude: 'full', alma: 'readonly' });
  eq('grant: the change that waits', p.pending, { on: false, levels: { other: 'approve', claude: 'approve', alma: 'readonly' }, almaUse: false, android: { other: false, claude: false }, left: 123 });
  yes('grant: Let Alma use this computer only when exactly true', grantView({ almaUse: true }).almaUse === true && grantView({ almaUse: 1 }).almaUse === false && grantView({ pending: { almaUse: true } }).pending.almaUse === true);
  {
    const g = { on: true, lockable: true, levels: p.levels, almaUse: false };
    const c = grantChange(g, { ...g, almaUse: true });
    yes('grant: turning the Alma switch on is a change, and a raise', c && c.almaUse === true && c.raises && !c.turnsOn);
    const c2 = grantChange({ ...g, almaUse: true }, g);
    yes('grant: turning it off is a change, not a raise', c2 && c2.almaUse === false && !c2.raises);
  }
  {
    // "Use Android apps" (2026-12-25)
    const { androidAsk, confirmLines } = await import('../../sdk/handsmodel.js');
    const g = { on: true, lockable: true, levels: p.levels, android: { claude: true, other: 1 },
      androidApps: [{ agent: 'claude', pkg: 'com.whatsapp', ask: false }, { agent: 'alma', pkg: 'com.x.y', ask: true }, { agent: 'other', pkg: 'a\nb.c' }, { agent: 'other', pkg: 'org.x.y' }, null] };
    const v = grantView(g);
    eq('grant: Android only when exactly true', v.android, { other: false, claude: true });
    eq('grant: its apps, only a known agent and a package, asking unless exactly false', v.androidApps, [{ agent: 'claude', pkg: 'com.whatsapp', ask: false }, { agent: 'other', pkg: 'org.x.y', ask: true }]);
    const c = grantChange(g, { ...v, android: { claude: true, other: true } });
    yes('grant: the Android switch on is a change, and a raise', c && c.raises && c.android.other && c.android.claude);
    const d = grantChange(g, { ...v, android: { claude: false, other: false } });
    yes('grant: off is a change, not a raise', d && !d.raises && !d.android.claude);
    eq('grant: the apps alone are no change', grantChange(g, { ...v, androidApps: [] }), null);
    eq('prompt: the Android switch says whose', confirmLines(g, { ...v, android: { claude: false, other: true } }), [{ kind: 'android', agent: 'claude', on: false }, { kind: 'android', agent: 'other', on: true }]);
    eq('prompt: turned on together with Hands, it is said too', confirmLines({ on: false }, v).slice(-1), [{ kind: 'android', agent: 'claude', on: true }]);
    const q = { id: 3, what: 'app', pkg: 'com.whatsapp', always: true, class: 'app', whole: true, call: 'pointer', action: 'left_click', picture: 4 };
    eq('android prompt: the app', androidAsk(q), { ask: 'app', pkg: 'com.whatsapp', always: true, each: true, code: false, whole: true, what: 'click', picture: 4 });
    yes('android prompt: at full no action is asked for after it', androidAsk({ ...q, each: false }).each === false && androidAsk({ ...q, each: 0 }).each === true);
    eq('android prompt: each kind of action', ['right_click', 'left_click_drag', 'hover', 'double_click'].map((action) => androidAsk({ ...q, action }).what), ['right', 'drag', '', 'click']);
    yes('android prompt: text, a scroll, a command line', androidAsk({ ...q, call: 'type' }).what === 'type' && androidAsk({ ...q, call: 'scroll' }).what === '' && androidAsk({ ...q, class: 'code' }).code && androidAsk({ ...q, class: 'install' }).code);
    yes('android prompt: not one of these', androidAsk(null) === null && androidAsk({ ...q, what: '' }) === null && androidAsk({ ...q, pkg: '' }) === null && androidAsk({ ...q, pkg: 'x y.z' }) === null && androidAsk({ id: 1, text: 'ls' }) === null);
  }
  yes('grant: on only when exactly true', grantView({ on: 1 }).on === false && grantView({ on: 'true' }).on === false);
  eq('grant: the same draft changes nothing', grantChange(p, { on: true, levels: p.levels }), null);
  const up = grantChange({ on: false, levels: off.levels }, { on: true, levels: { ...off.levels, claude: 'full' } });
  yes('grant: turning on with a raise', up && up.turnsOn && !up.turnsOff && up.raises && up.levels.claude === 'full');
  const down = grantChange(p, { on: true, levels: { ...p.levels, claude: 'safe' } });
  yes('grant: lowering a level is a change too, not a raise', down && !down.turnsOn && !down.turnsOff && !down.raises);
  const offc = grantChange(p, { on: false, levels: p.levels });
  yes('grant: turning off', offc && offc.turnsOff && !offc.raises);
  yes('serve: a grant that is on, in a session not serving', shouldServe({ on: false, persist: { on: true } }, null) === true);
  yes('serve: not when it serves already, or on the QA desktop', shouldServe({ on: true, persist: { on: true } }, null) === false && shouldServe({ qa: true, persist: { on: true } }, null) === false);
  yes('serve: not after the panic key or a pause', shouldServe({ persist: { on: true } }, 'panic') === false && shouldServe({ persist: { on: true } }, 'off') === false);
  yes('serve: Stop and the lock do not pause the grant', shouldServe({ persist: { on: true } }, 'stop') === true && shouldServe({ persist: { on: true } }, 'locked') === true);
  yes('serve: never without the grant', shouldServe({ persist: { on: false } }, null) === false && shouldServe({}, null) === false && shouldServe(null, null) === false);
  yes('serve: never while the person holds the agents stopped', shouldServe({ hold: true, persist: { on: true } }, null) === false);
  {
    const { grantPaused } = await import('../../sdk/handsmodel.js');
    yes('paused: after Stop (hold), the panic key or a pause, with the grant on', grantPaused({ on: true, hold: true, persist: { on: true } }, 'stop') && grantPaused({ on: false, persist: { on: true } }, 'panic') && grantPaused({ on: false, persist: { on: true } }, 'off'));
    yes('paused: not while it serves, without the grant or on the QA desktop', !grantPaused({ on: true, persist: { on: true } }, null) && !grantPaused({ hold: true, persist: { on: false } }, 'stop') && !grantPaused({ qa: true, hold: true, persist: { on: true } }, null));
  }
  {
    const { confirmLines } = await import('../../sdk/handsmodel.js');
    const offG = { on: false, levels: { other: 'approve', claude: 'approve', alma: 'approve' } };
    eq('prompt: turning on says on and every level that starts to apply', confirmLines(offG, { on: true, levels: { other: 'approve', claude: 'full', alma: 'approve' } }),
      [{ kind: 'on' }, { kind: 'level', agent: 'claude', level: 'full' }, { kind: 'level', agent: 'alma', level: 'approve' }, { kind: 'level', agent: 'other', level: 'approve' }]);
    const onG = { on: true, levels: { other: 'approve', claude: 'full', alma: 'approve' } };
    eq('prompt: a level change says only that level', confirmLines(onG, { on: true, levels: { other: 'approve', claude: 'safe', alma: 'approve' } }), [{ kind: 'level', agent: 'claude', level: 'safe' }]);
    eq('prompt: the Alma switch says itself', confirmLines(onG, { ...onG, almaUse: true }), [{ kind: 'alma', on: true }]);
    eq('prompt: and off', confirmLines({ ...onG, almaUse: true }, onG), [{ kind: 'alma', on: false }]);
    eq('prompt: turned on together with Hands, it is said too', confirmLines(offG, { on: true, levels: offG.levels, almaUse: true }).slice(-1), [{ kind: 'alma', on: true }]);
    eq('prompt: turning off says off and nothing else', confirmLines(onG, { on: false, levels: { other: 'full', claude: 'full', alma: 'full' } }), [{ kind: 'off' }]);
  }
  {
    yes('grant: no password and a kept grant are told', grantView({ nopassword: true, stored: true }).nopassword && grantView({ nopassword: true, stored: true }).stored && !grantView({ stored: 1 }).stored);
  }
  eq('peer: lord-server\'s line', peerOf('program=lordos-mcp parent=claude tty=pts/3'), { program: 'lordos-mcp', parent: 'claude', tty: 'pts/3' });
  eq('peer: unknown parts', peerOf('program=lordos-mcp parent=- tty=-'), { program: 'lordos-mcp', parent: '', tty: '' });
  eq('peer: nothing else comes through', peerOf('program=<b>x parent=a"b tty=pts/3 extra=1 program'), { program: '', parent: '', tty: 'pts/3' });
  eq('peer: none', peerOf(undefined), { program: '', parent: '', tty: '' });
}

// (ws216 QA, bug O) an isolated LordOS app's window is named by its real app id and kind 'package'; its id stays linux#N;
// a Linux or X11 app's window is named exactly as before, and the rules (appOfWindow, codeWindowKind) read what they read
{
  const mail = { id: 'linux#6', app: 'linux', title: 'Mail', args: { surface: 6, appId: 'mail', pkg: true, own: 'mail' }, x: 10, y: 20, w: 900, h: 600 };
  const fox = { id: 'linux#7', app: 'linux', title: 'Firefox', args: { surface: 7, appId: 'firefox' }, x: 0, y: 0, w: 5, h: 5 };
  const xterm = { id: 'linux#8', app: 'linux', title: 'xterm', args: { surface: 8, appId: 'xterm', x11: true }, x: 0, y: 0, w: 5, h: 5 };
  const anon = { id: 'linux#9', app: 'linux', args: { surface: 9, appId: '' }, x: 0, y: 0, w: 5, h: 5 };
  const notes = { id: 'notes', app: 'notes', title: 'Notes', x: 0, y: 0, w: 5, h: 5 };
  const isPkg = (id) => id === 'someapp';
  const l = windowsList([mail, fox, xterm, anon, notes, { id: 'someapp', app: 'someapp', x: 0, y: 0, w: 1, h: 1 }], { focusedId: 'linux#6', kindOf: (w) => windowKind(w, isPkg) });
  eq('windows: an isolated app by its own id, kind package, the window id unchanged', [l[0].id, l[0].app, l[0].kind, l[0].title, l[0].focused], ['linux#6', 'mail', 'package', 'Mail', true]);
  eq('windows: a Linux, an X11 and an unnamed app exactly as before', l.slice(1, 4).map((w) => [w.id, w.app, w.kind]), [['linux#7', 'linux', 'linux'], ['linux#8', 'linux', 'linux'], ['linux#9', 'linux', 'linux']]);
  eq('windows: native and a package\'s native window as before', l.slice(4).map((w) => [w.app, w.kind]), [['notes', 'native'], ['someapp', 'package']]);
  eq('the rules still key on the window manager\'s word', [appOfWindow(mail), appOfWindow(fox)], ['linux', 'linux']);
  eq('the terminal and typed-text rule is untouched', [codeWindowKind(mail), codeWindowKind(fox), codeWindowKind(xterm), codeWindowKind(anon), codeWindowKind({ id: 'linux#3', args: { surface: 3, appId: 'code' } })], ['', '', 'linux', 'linux', 'linux']);
  eq('an app id that is no id is not a name', [isolatedAppOf({ id: 'linux#1', args: { surface: 1, pkg: true, own: 'a b\n' } }), isolatedAppOf({ id: 'linux#1', args: { surface: 1, pkg: true, own: 7 } }), isolatedAppOf({ id: 'mail', args: { pkg: true, own: 'mail' } }), isolatedAppOf(null)], ['', '', '', '']);
  eq('a client that sets app_id "mail" is not Mail', [isolatedAppOf({ id: 'linux#4', args: { surface: 4, pkg: true, appId: 'mail' } }), windowKind({ id: 'linux#4', args: { surface: 4, pkg: true, appId: 'mail' } })], ['', 'linux']);
  // under an allowlist the name stays the word the allowlist matched: listed for "linux", never for "mail"
  eq('allowlist: matched and named by the same word', [windowsList([mail, notes], { allow: ['linux'] }).map((w) => [w.id, w.app, w.kind]), windowsList([mail, notes], { allow: ['mail'] }).length, shownApp(mail, ['linux']), shownApp(mail, []), shownApp(mail)],
    [[['linux#6', 'linux', 'native']], 0, 'linux', 'mail', 'mail']);
  // (bug M) open_app on a running isolated app: its window; a window listed but not drawn yet is settling
  eq('running: the app\'s last window, by its id only', [runningIsolated([mail, fox, { ...mail, id: 'linux#12' }], 'mail')?.id, runningIsolated([mail, fox], 'firefox'), runningIsolated([fox, notes], 'mail'), runningIsolated(null, 'mail')], ['linux#12', null, null, null]);
  eq('a listed window with no frame yet: settling when it should show; gone when minimized, hidden or unknown',
    [unframedWindow(mail, true), unframedWindow({ ...mail, minimized: true }, true), unframedWindow(mail, false), unframedWindow(null, true)], ['app-settling', 'not-found', 'not-found', 'not-found']);
  // (bug B) a setter that threw: the agent's refusal is the person's step, anything else is "no value to set"
  const refused = Object.assign(new Error('refused'), { code: 'hands.refused' });
  eq('a setter refused to the agent\'s input is person-only, any other error not-editable',
    [setterError(refused), setterError(new Error('x')), setterError(null), setterError('hands.refused'), setterError({ get code() { return 'hands.refused'; } })], ['person-only', 'not-editable', 'not-editable', 'not-editable', 'not-editable']);
}

{ // (2026-12-04) the banner's two sizes and the "Hands is paused" notice
  const { pausedNotice, bannerSize, grantPaused } = await import('../../sdk/handsmodel.js');
  yes('paused: a Stop holds a session that serves', pausedNotice({ on: true, hold: true }) === true);
  yes('paused: the panic key with the grant on (Hands off for the session, held)', pausedNotice({ on: false, hold: true, persist: { on: true } }) === true);
  yes('paused: not while nothing is held', pausedNotice({ on: true, hold: false, persist: { on: true } }) === false && pausedNotice({ on: true }) === false);
  yes('paused: Hands turned off is off, not paused (a hold is left there too)', pausedNotice({ on: false, hold: true, persist: { on: false } }) === false && pausedNotice({ on: false, hold: true }) === false);
  yes('paused: never on the QA desktop', pausedNotice({ qa: true, on: true, hold: true }) === false);
  yes('paused: junk is not paused', pausedNotice(null) === false && pausedNotice('x') === false && pausedNotice({ hold: 'true', on: true }) === false);
  yes('paused: Settings\' older word still holds (a pause with the grant on)', grantPaused({ on: false, persist: { on: true } }, 'off') === true);
  yes('banner: whole while the agent calls', bannerSize({ idle: false }) === 'full');
  yes('banner: a pill once lord-server says idle', bannerSize({ idle: true }) === 'pill');
  yes('banner: a lord-server that says nothing of idle keeps the whole bar', bannerSize({}) === 'full' && bannerSize(null) === 'full' && bannerSize({ idle: 'true' }) === 'full');
  yes('banner: the person\'s turn, a lent window and an approval always show it whole', bannerSize({ idle: true }, { turn: true }) === 'full' && bannerSize({ idle: true }, { grant: true }) === 'full'
    && bannerSize({ idle: true, approve: { id: 1 } }) === 'full' && bannerSize({ idle: true }, { wish: 'fold', turn: true }) === 'full');
  yes('banner: a pointer on the pill shows it whole', bannerSize({ idle: true }, { peek: true }) === 'full' && bannerSize({ idle: false }, { wish: 'fold', peek: true }) === 'full');
  yes('banner: the person\'s click keeps it whole, their fold makes it small while the agent works', bannerSize({ idle: true }, { wish: 'open' }) === 'full' && bannerSize({ idle: false }, { wish: 'fold' }) === 'pill');
  yes('banner: there is no size that hides it', ['full', 'pill'].includes(bannerSize({ idle: true }, { wish: 'none' })) && ['full', 'pill'].includes(bannerSize({ idle: true }, { wish: 'hide' })));
}

// ---- QA ws224, F2: a window named by its id is that window only; "" comes with the bar of its own display ----
{
  const { readParts, displayBoxOf, layerParts } = await import('../../sdk/handsmodel.js');
  eq('"" (the window in front): the menu bar and everything open', readParts('', true), { bar: true, open: 'all' });
  eq('a window by its id, in front: no menu bar; its own surfaces and the untied open ones', readParts('clock', true), { bar: false, open: 'own' });
  eq('a window by its id, behind: no menu bar; only the surfaces tied to it', readParts('clock', false), { bar: false, open: 'tied' });
  const displays = [{ id: 1, x: 0, y: 0, w: 1920, h: 1080 }, { id: 2, x: 1920, y: 0, w: 2560, h: 1440 }, { id: 3, x: 4480, y: 0, w: 1920, h: 1080 }];
  eq('the display a window is on: where its centre is', displayBoxOf({ x: 2000, y: 100, w: 600, h: 400 }, displays), [1920, 0, 2560, 1440]);
  eq('a window off every display: the first', displayBoxOf({ x: -5000, y: 0, w: 10, h: 10 }, displays), [0, 0, 1920, 1080]);
  eq('no display: no box', displayBoxOf({ x: 0, y: 0, w: 10, h: 10 }, []), null);
  // three displays, each with its bar (titles and a status item), as a theme draws them in the menu bar layer
  const bar = (x, w, n) => node('view', {}, [
    node('view', { accessibilityRole: 'menuitem', onClick: noop }, [text(`Window${n}`)], [x + 80, 0, 60, 24]),
    node('view', { accessibilityRole: 'button', accessibilityLabel: `Cloud${n}`, onClick: noop }, [], [x + w - 60, 0, 26, 24]),
  ], [x, 0, w, 24]);
  const barLayer = node('view', {}, displays.map((d, i) => bar(d.x, d.w, i + 1)), [0, 0, 6400, 1440]);
  const cw = node('view', { lordWin: 'clock' }, [node('view', { accessibilityRole: 'button', onClick: noop }, [text('Start')], [2100, 300, 80, 28])], [2000, 100, 600, 400]);
  const tiedMine = node('view', { handsWin: 'clock' }, [node('view', { accessibilityRole: 'option', onClick: noop }, [text('Radar')], [2100, 340, 120, 24])], [2100, 340, 120, 24]);
  const tiedOther = node('view', { handsWin: 'notes' }, [node('view', { accessibilityRole: 'option', onClick: noop }, [text('OtherWindowsList')], [100, 340, 120, 24])], [100, 340, 120, 24]);
  const untied = node('view', {}, [node('view', { accessibilityRole: 'menuitem', onClick: noop }, [text('Copy')], [2200, 300, 120, 24])], [2200, 300, 120, 24]);
  const pop = node('view', {}, [tiedMine, tiedOther, untied], [0, 0, 6400, 1440]);
  eq('layer parts, all', layerParts(pop, 'clock', 'all').length, 3);
  eq('layer parts, own: its own and the untied, never another window\'s', layerParts(pop, 'clock', 'own').map((n) => n.id), [tiedMine.id, untied.id]);
  eq('layer parts, tied: its own only', layerParts(pop, 'clock', 'tied').map((n) => n.id), [tiedMine.id]);
  // the roots sdk/hands.jsx rootsFor builds from those
  const rootsOf = (window, front) => {
    const parts = readParts(window, front);
    const r = [{ node: cw, z: 0, win: 'clock', title: 'Clock' }];
    if (parts.bar) r.push({ node: barLayer, z: 20, clip: displayBoxOf({ x: 2000, y: 100, w: 600, h: 400 }, displays) });
    if (parts.open === 'all') r.push({ node: pop, z: 50 });
    else for (const n of layerParts(pop, 'clock', parts.open)) r.push({ node: n, z: 50 });
    return r;
  };
  const byId = serializeTree(rootsOf('clock', true), { box, refs: makeRefs() }).text;
  yes(`read_window "clock": the window, its pop-up and its menu; no menu bar, no status item, nothing of another window (${byId})`,
    byId.includes('"Start"') && byId.includes('"Radar"') && byId.includes('"Copy"') && !/Window\d|Cloud\d|OtherWindowsList/.test(byId));
  const behind = serializeTree(rootsOf('clock', false), { box, refs: makeRefs() }).text;
  yes('read_window of a window behind: the window and what is tied to it only', behind.includes('"Start"') && behind.includes('"Radar"') && !behind.includes('"Copy"') && !/Window\d|Cloud\d/.test(behind));
  const frontRead = serializeTree(rootsOf('', true), { box, refs: makeRefs() }).text;
  yes(`read_window "": the bar of the display the window is on, once, not every display's (${frontRead})`,
    frontRead.includes('"Window2"') && frontRead.includes('"Cloud2"') && !/Window[13]|Cloud[13]/.test(frontRead) && frontRead.includes('"Copy"'));
  const found = findNodes(rootsOf('clock', true), 'window', { box, refs: makeRefs() }).text;
  yes(`find in a window by its id finds nothing of the menu bar (${found})`, !/Window\d/.test(found));
  yes('find with "" still finds the bar\'s title of that display', /Window2/.test(findNodes(rootsOf('', true), 'Window2', { box, refs: makeRefs() }).text));
  // sdk/hands.jsx really builds its roots this way (so the model above cannot pass alone)
  const src = readFileSync(fileURLToPath(new URL('../../sdk/hands.jsx', import.meta.url)), 'utf8');
  const fn = src.slice(src.indexOf('function rootsFor('), src.indexOf('// where a window really is'));
  yes('rootsFor uses readParts, the display\'s clip and layerParts, and no longer hands a named window the layers whole',
    fn.includes('readParts(window, front)') && fn.includes('displayBoxOf(') && fn.includes('layerParts(') && !/id === frontWindow\(\)\) for \(const z of \[20, 50, 60\]\)/.test(fn));
}

// QA ws226, F9: a sheet an app drew by hand (role "dialog") is counted for the desktop's events, as hasDialog finds it for
// close_window: the Text Editor's "Save changes?" told no dialog-opened / dialog-closed. Nothing is looked for inside a
// person-only or protected place; a dialog that is itself the person's own says only that (guarded → person-only=1).
{
  const { handDialogs, hasDialog, editorValue, editorText } = await import('../../sdk/handsmodel.js');
  const { desktopEvents } = await import('../../sdk/handseventsmodel.js');
  const sheet = node('view', { accessibilityRole: 'dialog', accessibilityLabel: 'Save changes to notes.txt?' }, [node('view', { accessibilityRole: 'button', onClick: noop }, [text('Save')])]);
  const plainFrame = node('view', { lordWin: 'editor#1' }, [node('view', {}, [text('some text')])]);
  const asking = node('view', { lordWin: 'editor#1' }, [node('view', {}, [text('some text')]), sheet]);
  eq('no hand-drawn dialog in a plain window', handDialogs(plainFrame), { count: 0, guarded: false });
  eq('the editor\'s sheet is one dialog', handDialogs(asking), { count: 1, guarded: false });
  yes('close_window\'s look agrees', hasDialog(asking) && !hasDialog(plainFrame));
  const own2 = node('view', { lordWin: 'x#1' }, [node('view', { accessibilityRole: 'dialog', handsDeny: true }, [text('Delete for good?')])]);
  eq('a hand-drawn dialog that is the person\'s own is guarded', handDialogs(own2), { count: 1, guarded: true });
  const inside = node('view', { lordWin: 'settings#1' }, [node('view', { handsDeny: 'person' }, [node('view', { accessibilityRole: 'dialog' }, [text('Join network')])]),
    node('view', { protected: true }, [node('view', { accessibilityRole: 'dialog' }, [])])]);
  eq('a dialog inside a person-only or protected place is not told', handDialogs(inside), { count: 0, guarded: false });
  const gone = node('view', { lordWin: 'e#1' }, [Object.assign(node('view', { accessibilityRole: 'dialog' }, []), { hidden: true })]);
  eq('a hidden one is not there', handDialogs(gone), { count: 0, guarded: false });
  const nested = node('view', { lordWin: 'e#1' }, [node('view', { accessibilityRole: 'dialog' }, [node('view', { accessibilityRole: 'dialog' }, [])])]);
  eq('a dialog in a dialog is one', handDialogs(nested).count, 1);
  const big = node('view', { lordWin: 'e#1' }, [...Array.from({ length: 50 }, () => node('view', {}, [])), sheet]);
  eq('the walk is bounded', handDialogs(big, 10).count, 0);
  // the look sdk/hands.jsx eventsLook makes of that window, before and after: the same closed words as a shell dialog
  const W = (dialogs, guarded = false) => ({ windows: [{ id: 'editor#1', app: 'editor', focused: true, minimized: false, kind: 'native', quiet: false, dialogs, guarded, sheets: 0 }], desktopDialogs: 0, prompt: false, notes: [] });
  const look = (frame) => { const hd = handDialogs(frame); return W(hd.count, hd.guarded); };
  eq('the sheet opening is dialog-opened of that window, no content', desktopEvents(look(plainFrame), look(asking)), [{ kind: 'dialog-opened', detail: '', app: 'editor', win: 'editor#1' }]);
  eq('and its closing is dialog-closed', desktopEvents(look(asking), look(plainFrame)), [{ kind: 'dialog-closed', detail: '', app: 'editor', win: 'editor#1' }]);
  eq('the person\'s own says person-only=1 and nothing else', desktopEvents(look(plainFrame), look(own2))[0].detail, 'person-only=1');
  const src = readFileSync(fileURLToPath(new URL('../../sdk/hands.jsx', import.meta.url)), 'utf8');
  const fn = src.slice(src.indexOf('function eventsLook('), src.indexOf('let eventsPrev'));
  yes('eventsLook counts them, never in a quiet or minimized window', fn.includes('handDialogs(frameInst(w.id))') && fn.includes('!quiet && !w.minimized') && fn.includes('mine.length + hand.count'));
  // QA ws226, F3: a hand-made editor is a textarea with a cut value whose rows stay readable (handsLines); role "none" is no line
  const rowsOf = () => [text('first row', [0, 0, 100, 20]), text('second row', [0, 20, 100, 20])];
  const ed = node('view', { accessibilityRole: 'textarea', accessibilityLabel: 'Note text', accessibilityValue: editorValue('first row\nsecond row'), handsLines: true, onMouseDown: noop, handsSetValue: noop }, rowsOf(), [0, 0, 400, 300]);
  const plainArea = node('view', { accessibilityRole: 'textarea', accessibilityLabel: 'Comment', accessibilityValue: 'typed', onMouseDown: noop }, [text('typed')], [0, 300, 400, 60]);
  const wrapper = node('view', { accessibilityRole: 'none', onMouseDown: noop }, [node('view', { accessibilityRole: 'button', accessibilityLabel: 'Full screen', onClick: noop }, [], [0, 400, 30, 30])], [0, 400, 30, 30]);
  const w2 = node('view', { lordWin: 'notes#1' }, [ed, plainArea, wrapper], [0, 0, 400, 500]);
  const all = serializeTree([{ node: w2, z: 0 }], { box, refs: makeRefs() }).text;
  yes(`an editor reads as a named textarea with a value (${all})`, /textarea "Note text" \[ref_\d+\] value="first row second row"/.test(all));
  yes('its rows are read as texts under it (handsLines)', /text "first row"/.test(all) && /text "second row"/.test(all));
  yes('a plain text area stays a leaf: its text is its value only', !/text "typed"/.test(all) && /textarea "Comment" \[ref_\d+\] value="typed"/.test(all));
  const inter = serializeTree([{ node: w2, z: 0 }], { box, refs: makeRefs(), filter: 'interactive' }).text;
  yes(`role "none" has no line of its own, what it holds has (${inter})`, /button "Full screen"/.test(inter) && !/clickable/.test(inter) && inter.split('\n').length === 4);
  eq('roleOf "none"', roleOf(wrapper), '');
  eq('an editor\'s value is cut to 200 characters in the tree', [.../value="([^"]*)"/.exec(serializeTree([{ node: node('view', { accessibilityRole: 'textarea', accessibilityValue: editorValue('é'.repeat(900)) }, [], [0, 0, 9, 9]), z: 0 }], { box, refs: makeRefs() }).text)[1]].length, 200);
  eq('set_value\'s text: line ends as the editor keeps them', editorText('a\r\nb\rc'), 'a\nb\nc');
}

// (Round 7 follow-ups, review) the menu bar ties only the app's own menus (app0…) to its window; the shell's menus (the
// LordOS menu, the app menu, Window with the open windows, Help) stay untied, so with Settings lent (or allowlisted) the
// Window menu's other-window rows are not in its scope: not read with it, blacked in its screenshot, not its owner's rows
{
  const { layerParts } = await import('../../sdk/handsmodel.js');
  const row = (label, y) => node('view', { accessibilityRole: 'menuitem', onClick: noop }, [text(label)], [300, y, 200, 24]);
  const appMenu = node('view', { handsWin: 'settings', handsPopup: true }, [row('Reset Layout', 40)], [300, 40, 200, 24]);
  const winMenu = node('view', { handsPopup: true }, [row('Bring All to Front', 80), row('Mail — Inbox', 104), row('Notes', 128)], [300, 80, 200, 72]);
  const frame = node('view', { lordWin: 'settings' }, [node('view', { accessibilityRole: 'button', onClick: noop }, [text('Wallpaper')], [20, 300, 80, 20])], [0, 200, 800, 400]);
  const menuLayer = node('view', {}, [appMenu, winMenu], [0, 0, 1280, 800]);
  eq('lent Settings behind: only its own app menu goes with it', layerParts(menuLayer, 'settings', 'tied').map((n) => n.id), [appMenu.id]);
  const roots = [{ node: frame, z: 0, win: 'settings', title: 'Settings' }, ...layerParts(menuLayer, 'settings', 'tied').map((n) => ({ node: n, z: 50 }))];
  const read = serializeTree(roots, { box, lent: 'settings' }).text;
  yes(`read with the lent window: its app menu, no other-window row (${read})`, /Reset Layout/.test(read) && !/Mail — Inbox|Notes|Bring All/.test(read));
  const kept = (n) => n === frame || n.props.handsWin === 'settings';
  const black = new Set(blackoutNodes([{ node: frame, z: 0 }, { node: menuLayer, z: 50 }], kept));
  yes('allowlisted screenshot of Settings: the Window menu is black, its app menu is not', black.has(winMenu.id) && !black.has(appMenu.id));
  const ownerOf = (n) => { for (let p = n; p; p = p.parent) { const w = p.props.lordWin || p.props.handsWin; if (typeof w === 'string' && w) return w; } return ''; };
  yes('an other-window row belongs to no window (not the lent one); the app menu\'s row to Settings', ownerOf(winMenu.first.next) === '' && ownerOf(appMenu.first) === 'settings');
  yes('reachUp: no row of the Window menu is under the lent root', !reachUp(winMenu.first.next, 'settings').final && reachUp(winMenu.first.next, 'settings').reach === '');
  const bar = readFileSync(new URL('../../themes/default/components/MenuBar.jsx', import.meta.url), 'utf8');
  yes('the default theme\'s bar ties only app0… to the focused window', /win=\{\/\^app\\d\+\$\/\.test\(open\.name\) && focused \? focused : undefined\}/.test(bar));
}

console.log(`hands-model-test: ${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
