// hands_model_test.mjs — Hands' reader (sdk/handsmodel.js, docs/HANDS.md): the UI tree as text with ref_N ids. Refs stay
// the same for a node while it lives; a password's value, a protected node's text, a handsDeny node and the system band
// never come out; find; the windows list and the allowlist; and the prompt's texts claim nothing is verified.
import { serializeTree, findNodes, makeRefs, roleOf, windowsList, matchApp, filterLog, allowed, clean, blackoutNodes } from '../../sdk/handsmodel.js';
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
// a virtual machine's window (docs/HANDS.md, "A virtual machine"): kind vm, its machine's name and whether Hands may use it
const vml = windowsList([{ id: 'machines#vm-1', app: 'machines', title: 'Ubuntu' }, { id: 'notes', app: 'notes' }],
  { kindOf: () => 'native', vmOf: (id) => (id === 'machines#vm-1' ? { name: 'Ubuntu\u202e', allowed: false } : null) });
eq('a machine\'s window: kind vm, machine and hands', [vml[0].kind, vml[0].machine, vml[0].hands, vml[1].kind, 'machine' in vml[1]], ['vm', 'Ubuntu', false, 'native', false]);
yes('allowed: empty list = every app', allowed([], 'x') && !allowed(['a'], 'x'));
eq('an app by name, accents ignored', matchApp([{ id: 'notes', name: 'Notas' }], 'notas')?.id, 'notes');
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

// handsvm.js: which machine a window shows, the keys' gate, the banner's machine (the agent's last input call)
{
  const V = await import('../../sdk/handsvm.js');
  let inj = false;
  globalThis.lord = { hands: { injecting: () => inj } };
  V.handsVmRegister('machines#vm-a', { name: 'Ubuntu', allowed: true });
  V.handsVmRegister('machines#vm-b', { name: 'Win\u0007', allowed: false });
  eq('vm: registered', [V.handsVmOf('machines#vm-a'), V.handsVmOf('machines#vm-b')?.name, V.handsVmOf('notes')], [{ name: 'Ubuntu', allowed: true }, 'Win', null]);
  eq('vm: keys refused only for the machine Hands may not use', [V.handsVmDenied('machines#vm-a'), V.handsVmDenied('machines#vm-b'), V.handsVmDenied('notes')], [false, true, false]);
  V.handsVmTouch('machines#vm-a');
  V.handsVmCallEnded('hands: claude pointer left_click ok');
  eq('vm: the person\'s input names no machine', V.handsVmTarget.get(), null);
  inj = true;
  V.handsVmTouch('machines#vm-a');
  inj = false;
  V.handsVmCallEnded('hands: claude screenshot ok');
  eq('vm: a screenshot is not an input call', V.handsVmTarget.get(), null);
  V.handsVmCallEnded('hands: claude pointer left_click ok');
  eq('vm: the agent\'s click into the machine names it', V.handsVmTarget.get(), 'Ubuntu');
  V.handsVmCallEnded('hands: claude key ok');
  eq('vm: the next input elsewhere clears it', V.handsVmTarget.get(), null);
  inj = true;
  V.handsVmTouch('machines#vm-b');
  V.handsVmCallEnded('hands: claude pointer left_click ok');
  eq('vm: a machine Hands may not use is never named (its input never got there)', V.handsVmTarget.get(), null);
  V.handsVmTouch('machines#vm-a');
  V.handsVmCallEnded('hands: claude type ok');
  eq('vm: typing into it', V.handsVmTarget.get(), 'Ubuntu');
  V.handsVmCallEnded('hands: claude key ok', 'machines#vm-a');
  eq('vm: keys to its window in front name it', V.handsVmTarget.get(), 'Ubuntu');
  V.handsVmCallEnded('hands: claude key ok', 'machines#vm-b');
  eq('vm: never a machine Hands may not use in front', V.handsVmTarget.get(), null);
  V.handsVmCallEnded('hands: claude key refused hidden-from-agent', 'machines#vm-a');
  eq('vm: a refused key names nothing', V.handsVmTarget.get(), null);
  V.handsVmCallEnded('hands: claude type ok', 'machines#vm-a');
  V.handsVmReset();
  eq('vm: Stop forgets it', V.handsVmTarget.get(), null);
  // the sticky answer for a queued request (an "Open with" made after the agent's click): fail closed when unknown
  globalThis.lord = { hands: { injecting: () => false, agentOwnsInput: () => true } };
  yes('vm: a request made after the agent\'s click, injection over, is the agent\'s', V.agentOwnsInput() === true);
  globalThis.lord = { hands: { injecting: () => false, agentOwnsInput: () => false } };
  yes('vm: after the person\'s own click it is the person\'s', V.agentOwnsInput() === false);
  globalThis.lord = { hands: { injecting: () => false } };
  yes('vm: an older lord-server that can\'t say: the agent\'s', V.agentOwnsInput() === true);
  globalThis.lord = { hands: { agentOwnsInput: () => { throw new Error('x'); } } };
  yes('vm: an error: the agent\'s', V.agentOwnsInput() === true);
  globalThis.lord = { hands: { injecting: () => inj } };
  V.handsVmUnregister('machines#vm-a');
  eq('vm: unregistered', V.handsVmOf('machines#vm-a'), null);
  delete globalThis.lord;
  const sh = JSON.parse(readFileSync(fileURLToPath(new URL('../../assets/locales/en/hands.json', import.meta.url)), 'utf8'));
  yes('vm: the banner names the machine', /\{client\}/.test(sh['banner.usingVm']) && /\{machine\}/.test(sh['banner.usingVm']));
}

// the machine's consent bars are the person's own whatever its Hands switch says (docs/HANDS.md, "A virtual machine")
{
  const src = (f) => readFileSync(fileURLToPath(new URL(`../../${f}`, import.meta.url)), 'utf8');
  yes('vm: the clipboard question is handsDeny', /<View handsDeny style=\{\{ position: 'absolute', top,/.test(src('apps/machines/clipask.jsx')));
  yes('vm: the guest link bar is handsDeny', /<View handsDeny style=\{\{ position: 'absolute', top: BAR \+ 12/.test(src('apps/machines/vmwindow.jsx')));
  yes('vm: Files and the file picker hide the library', /handsDeny=\{inLib/.test(src('apps/files/index.jsx')) && /handsDeny=\{inLib/.test(src('sdk/filepicker.jsx')));
}

// the prompt and the settings claim no identity: the name and the program are reported, never verified
const root = fileURLToPath(new URL('../../', import.meta.url));
const cat = JSON.parse(readFileSync(`${root}assets/locales/en/hands.json`, 'utf8'));
const texts = Object.values(cat).flatMap((v) => (typeof v === 'string' ? [v] : Object.values(v)));
yes('no text claims a verified identity', texts.every((s) => !/verified|trusted|system program/i.test(s.replace(/not verified/gi, ''))));
yes('the prompt says the name and program are not verified', /not verified/.test(cat['prompt.reported']));
yes('the prompt says a program of the account asked', /program running on your account/.test(cat['prompt.title']));

console.log(`hands-model-test: ${pass} passed, ${fail} failed`);
process.exit(fail ? 1 : 0);
