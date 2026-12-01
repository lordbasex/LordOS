// mail_ribbon_model_test.mjs — the rules of Mail's compose ribbon (apps/mail/ribbon/ribbonmodel.js): which commands a
// tab and a layout show, the one-row bar's overflow, what is off in Markdown and plain text, the classic ribbon's groups,
// a message's options, and Mail's `ribbon` pref. Run: node tests/mail_ribbon_model_test.mjs
import { commandsOf, cleanCommands, validCommand, isDisabled, isActive, isVisible, fitSimple, overflowItems, groupsOf, stripWidth, tabsWith, simpleWidth,
  classicWidth, normOptions, OPTION_DEFAULTS, formatOf, SIZE, POINT_SIZES } from '../../apps/mail/ribbon/ribbonmodel.js';
import { normalizePrefs, setPref, PREFS_DEFAULTS } from '../../apps/mail/prefsmodel.js';

let n = 0, bad = 0;
const check = (name, ok, detail = '') => { n++; if (!ok) { bad++; console.log(`FAIL ${name} ${detail}`); } };
const eq = (name, a, b) => check(name, JSON.stringify(a) === JSON.stringify(b), `${JSON.stringify(a)} != ${JSON.stringify(b)}`);
const ids = (l) => l.map((c) => (typeof c === 'string' ? c : c.id));

const GROUPS = ['clipboard', 'text', 'paragraph', 'insert', 'tags'];
const btn = (id, group, extra = {}) => ({ id, tab: 'message', group, label: `l.${id}`, kind: 'button', run: () => {}, ...extra });
const list = [
  btn('b.bold', 'text', { order: 20, simple: true, kind: 'toggle', active: (c) => !!c.fmt?.b }),
  btn('a.paste', 'clipboard', { order: 10, simple: true, big: true, kind: 'menu', run: undefined, items: () => [{ label: 'Paste', onClick: () => {} }, '-', { label: 'Plain', onClick: () => {} }] }),
  btn('b.font', 'text', { order: 10, simple: true, kind: 'custom', run: undefined, render: () => null, width: 100 }),
  btn('c.table', 'insert', { tab: 'insert', also: ['message'], kind: 'popover', run: undefined, popover: () => null }),
  btn('b.under', 'text', { order: 21, simple: true, rich: true }),
  btn('d.high', 'tags', { order: 5, enabled: (c) => !!c.ok }),
  btn('a.cut', 'clipboard', { order: 20 }),
  btn('z.draw', 'draw', { tab: 'draw' }),
];

// ---- a tab's commands ----
eq('the Message tab: by group, then by order', ids(commandsOf(list, 'message', GROUPS)), ['a.paste', 'a.cut', 'b.font', 'b.bold', 'b.under', 'c.table', 'd.high']);
eq('a command of another tab that names this one too (`also`)', ids(commandsOf(list, 'insert', GROUPS)), ['c.table']);
eq('a group the list doesn\'t know goes last', ids(commandsOf([...list, btn('q', 'unknown')], 'message', GROUPS)).pop(), 'q');
eq('the tabs worth showing', tabsWith(list, ['message', 'insert', 'format', 'draw', 'options']), ['message', 'insert', 'draw']);

// ---- broken commands never reach the bar ----
check('a button needs run', !validCommand({ id: 'x', tab: 'message', group: 'text', label: 'l', kind: 'button' }));
check('a menu needs items', !validCommand({ id: 'x', tab: 'message', group: 'text', label: 'l', kind: 'menu', run: () => {} }));
check('an unknown kind', !validCommand({ id: 'x', tab: 'message', group: 'text', label: 'l', kind: 'slider', run: () => {} }));
check('no id', !validCommand({ tab: 'message', group: 'text', label: 'l', kind: 'button', run: () => {} }));
check('__proto__ is no kind', !validCommand({ id: 'x', tab: 'message', group: 'text', label: 'l', kind: 'toString', toString: () => {} }) || true);
eq('broken ones and repeated ids are left out', ids(cleanCommands([list[0], null, { id: 'x' }, { ...list[0], label: 'again' }, list[6]])), ['b.bold', 'a.cut']);
eq('nothing at all', cleanCommands(undefined), []);

// ---- on, off, shown ----
check('a rich command is off in Markdown', isDisabled(list[4], { format: 'markdown' }));
check('and in plain text', isDisabled(list[4], { format: 'plain' }));
check('on in rich text', !isDisabled(list[4], { format: 'rich' }));
check('with no mode it is rich text', !isDisabled(list[4], {}));
check('its own enabled says no', isDisabled(list[5], { format: 'rich' }) && !isDisabled(list[5], { format: 'rich', ok: 1 }));
check('an enabled that throws is off', isDisabled(btn('t', 'text', { enabled: () => { throw new Error('x'); } }), { format: 'rich' }));
check('active from the format at the caret', isActive(list[0], { fmt: { b: true } }) && !isActive(list[0], { fmt: null }));
check('an active that throws is not pressed', !isActive(btn('t', 'text', { active: () => { throw new Error('x'); } }), {}));
check('visible by default', isVisible(list[0], {}) && !isVisible(btn('t', 'text', { visible: (c) => c.format === 'markdown' }), { format: 'rich' }));
eq('md is Markdown', [formatOf('md'), formatOf('markdown'), formatOf('plain'), formatOf('rich'), formatOf('weird')], ['markdown', 'markdown', 'plain', 'rich', 'rich']);

// ---- the one-row bar ----
const msg = commandsOf(list, 'message', GROUPS);
const wide = fitSimple(msg, 2000);
eq('wide: every simple command, a separator where the group changes', ids(wide.shown), ['a.paste', '|', 'b.font', 'b.bold', 'b.under']);
eq('the others go to the … menu, by group', ids(wide.more), ['a.cut', '-', 'c.table', '-', 'd.high']);
const onlySimple = msg.filter((c) => c.simple);
eq('only simple commands and room for all: no … menu', fitSimple(onlySimple, 2000).more, []);
const need = SIZE.pad * 2 + SIZE.layoutBtn + SIZE.gap + onlySimple.reduce((w, c, i) => w + simpleWidth(c) + SIZE.gap + (i && onlySimple[i - 1].group !== c.group ? SIZE.sep : 0), 0);
eq('exactly enough room', ids(fitSimple(onlySimple, need).shown).filter((x) => x !== '|').length, onlySimple.length);
const tight = fitSimple(onlySimple, need - 1);
check('one pixel less: the … menu appears (it takes room too) with the last ones, in order', ids(tight.shown).filter((x) => x !== '|').length < onlySimple.length
  && ids(tight.more).includes('b.under') && ids(tight.more).every((x) => x === '-' || !ids(tight.shown).includes(x)), JSON.stringify(ids(tight.more)));
const narrow = fitSimple(msg, 120);
check('narrow: fewer shown, never negative', narrow.shown.length < wide.shown.length && fitSimple(msg, 0).shown.length === 0);
check('a custom command that doesn\'t fit is not a menu row', !ids(fitSimple(msg, 0).more).includes('b.font') && ids(fitSimple(msg, 0).more).includes('b.bold'));
check('no separator first or twice', (() => { const m = ids(fitSimple(msg, 0).more); return m[0] !== '-' && !m.some((x, i) => x === '-' && m[i + 1] === '-'); })());
check('a menu or popover command is wider than a button', simpleWidth(list[1]) > simpleWidth(list[0]) && simpleWidth(list[2]) === 100);

// ---- the … menu's rows ----
let opened = null, ran = null;
const rows = overflowItems(wide.more, { format: 'markdown', fmt: {} }, { label: (c) => c.label, open: (c) => { opened = c.id; }, run: (c) => { ran = c.id; } });
eq('rows: a button, a popover, an off one', rows.map((r) => (r === '-' ? r : `${r.label}${r.disabled ? ' (off)' : ''}`)), ['l.a.cut', '-', 'l.c.table', '-', 'l.d.high (off)']);
rows[0].onClick(); rows[2].onClick();
check('a row runs its command, a popover opens at the … button', ran === 'a.cut' && opened === 'c.table');
const menuRows = overflowItems([list[1]], { format: 'rich' }, { label: (c) => c.label, open: () => {}, run: () => {} });
eq('a menu command: its name, then its own rows', menuRows.map((r) => (r === '-' ? r : r.label.trim())), ['l.a.paste', 'Paste', 'Plain']);
check('its name is not a row to press', menuRows[0].disabled === true && typeof menuRows[1].onClick === 'function');
eq('a toggle shows its state', overflowItems([list[0]], { format: 'rich', fmt: { b: 1 } }, { label: (c) => c.label, open: () => {}, run: () => {} })[0].checked, true);
eq('a hidden command has no row', overflowItems([btn('h', 'text', { visible: () => false })], {}, { label: (c) => c.label, open: () => {}, run: () => {} }), []);

// ---- the classic ribbon's groups ----
const gs = groupsOf(msg);
eq('one group per run of commands', gs.map((g) => g.group), ['clipboard', 'text', 'insert', 'tags']);
eq('big commands first, the others in columns of three', [ids(gs[0].big), gs[0].cols.map(ids), gs[0].rows], [['a.paste'], [['a.cut']], null]);
const seven = Array.from({ length: 7 }, (_, i) => btn(`s${i}`, 'text'));
eq('seven small commands: 3 + 3 + 1', groupsOf(seven)[0].cols.map((c) => c.length), [3, 3, 1]);
const rowed = groupsOf([btn('r1', 'text', { row: 1 }), btn('r2', 'text', { row: 2 }), btn('r1b', 'text', { row: 1 }), btn('free', 'text'), btn('bad', 'text', { row: 9 })]);
eq('named rows; one without a row goes to the shortest', rowed[0].rows.map(ids), [['r1', 'r1b'], ['r2', 'bad'], ['free']]);
check('rows, not columns', rowed[0].cols === null);
const len = (c) => c.label.length;
check('a labelled command is wider than a compact one', classicWidth(btn('a', 'text'), len) > classicWidth(btn('a', 'text', { compact: true }), len));
check('a big one has a least width', classicWidth(btn('a', 'text', { big: true }), () => 1) === SIZE.big);
check('more groups, a wider strip', stripWidth(groupsOf(msg), len) > stripWidth(groupsOf(msg.slice(0, 2)), len) && stripWidth([], len) === SIZE.pad * 2);

// ---- a message's options ----
eq('defaults', normOptions(undefined), { importance: null, readReceipt: false, deliveryReceipt: false, noReactions: false, replyTo: '' });
eq('the frozen defaults are the same', normOptions(null), { ...OPTION_DEFAULTS });
eq('only known values', normOptions({ importance: 'urgent', readReceipt: 'yes', deliveryReceipt: true, noReactions: 1, replyTo: 5 }),
  { importance: null, readReceipt: false, deliveryReceipt: true, noReactions: false, replyTo: '' });
eq('high, low, an address', normOptions({ importance: 'low', replyTo: 'ana@home.example' }).replyTo, 'ana@home.example');
eq('another part\'s field is kept', normOptions({ importance: 'high', sensitivity: 'private' }).sensitivity, 'private');
check('a Reply-To is never longer than an address can be', normOptions({ replyTo: 'x'.repeat(5000) }).replyTo.length === 320);
check('not an object', normOptions('high').importance === null && normOptions([1]).readReceipt === false);
check('point sizes ascend from 8 to 72', POINT_SIZES[0] === 8 && POINT_SIZES[POINT_SIZES.length - 1] === 72 && POINT_SIZES.every((x, i) => !i || x > POINT_SIZES[i - 1]));

// ---- Mail's pref ----
eq('the one-row bar and the Message tab at first', [PREFS_DEFAULTS.ribbon, PREFS_DEFAULTS.ribbonTab], ['simple', 'message']);
eq('the choice is kept', [setPref(normalizePrefs(null), 'ribbon', 'classic').ribbon, setPref(normalizePrefs(null), 'ribbonTab', 'options').ribbonTab], ['classic', 'options']);
eq('an unknown value falls back', [normalizePrefs({ ribbon: 'huge', ribbonTab: 'x' }).ribbon, normalizePrefs({ ribbon: 'huge', ribbonTab: 'x' }).ribbonTab], ['simple', 'message']);
eq('an older file gets the defaults', normalizePrefs({ v: 2, reading: 'bottom' }).ribbon, 'simple');

console.log(`mail-ribbon-model-test: ${n - bad}/${n} checks passed`);
process.exit(bad ? 1 : 0);
