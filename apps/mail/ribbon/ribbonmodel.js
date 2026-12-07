// ribbonmodel.js — the rules of the compose window's ribbon, with no drawing (Ribbon.jsx draws; registry.js lists the
// commands): which commands a layout shows, which ones are off, what fits in the one-row bar and what goes to its
// overflow menu, and how a group of the classic ribbon is laid out. Pure: tests/mail_ribbon_model_test.mjs.

export const LAYOUTS = ['simple', 'classic'];
export const ROWS = 3;                     // small rows in a group of the classic ribbon

// sizes Ribbon.jsx draws with (px): the model needs them to know what fits
export const SIZE = { button: 26, gap: 2, menuArrow: 10, sep: 9, custom: 96, overflow: 30, layoutBtn: 30, pad: 8, label: 6.4, big: 58, groupPad: 8 };

// 'md' is accepted for Markdown: the body modes are 'rich' | 'markdown' | 'plain'
export const formatOf = (f) => (f === 'md' ? 'markdown' : f === 'markdown' || f === 'plain' ? f : 'rich');

const call = (fn, ctx, dflt) => { if (typeof fn !== 'function') return dflt; try { return fn(ctx); } catch (e) { return dflt; } };

// a command that is not drawn at all here (`visible`), e.g. Markdown's preview switch outside Markdown
export const isVisible = (c, ctx) => !!call(c.visible, ctx, true);
// off: a `rich` command outside the rich text editor, or its own `enabled` says no (an `enabled` that throws is off)
export function isDisabled(c, ctx) {
  if (c.rich && formatOf(ctx && ctx.format) !== 'rich') return true;
  return typeof c.enabled === 'function' ? !call(c.enabled, ctx, false) : false;
}
export const isActive = (c, ctx) => !!call(c.active, ctx, false);

// the commands of a tab, in the order of the groups list and then `order` (the list keeps its own order for ties)
export function commandsOf(list, tab, groups) {
  const gi = (g) => { const i = groups.indexOf(g); return i < 0 ? groups.length : i; };
  return list.map((c, i) => [c, i]).filter(([c]) => c && (c.tab === tab || (c.also || []).includes(tab)))
    .sort(([a, ai], [b, bi]) => gi(a.group) - gi(b.group) || (a.order || 0) - (b.order || 0) || ai - bi).map(([c]) => c);
}

// a broken command never breaks the bar: it needs an id, a tab, a group, a label, a known kind, and what its kind runs
const KINDS = { button: 'run', toggle: 'run', menu: 'items', popover: 'popover', custom: 'render' };
export function validCommand(c) {
  return !!c && typeof c.id === 'string' && !!c.id && typeof c.tab === 'string' && typeof c.group === 'string' && typeof c.label === 'string'
    && c.kind in KINDS && typeof c[KINDS[c.kind]] === 'function';
}
// the list with the broken ones and the repeated ids taken out (the first of an id stays)
export function cleanCommands(list) {
  const seen = new Set();
  return (list || []).filter((c) => { if (!validCommand(c) || seen.has(c.id)) return false; seen.add(c.id); return true; });
}

// ---- the one-row bar ----

// how wide a command is in the one-row bar
export function simpleWidth(c) {
  if (c.kind === 'custom') return c.width || SIZE.custom;
  return SIZE.button + (c.kind === 'menu' || c.kind === 'popover' ? SIZE.menuArrow : 0);
}

// The one-row bar: the `simple` commands of the Message tab, in order, as many as fit in `avail` px; the rest, and the
// tab's commands that are not `simple`, go to the "…" menu. A custom command (a drop-down) can't be a menu row: one
// that doesn't fit is only in the classic ribbon. A separator is drawn where the group changes.
//   → { shown: [command | '|'], more: [command | '-'] }
export function fitSimple(cmds, avail) {
  const simple = cmds.filter((c) => c.simple), rest = cmds.filter((c) => !c.simple && c.kind !== 'custom');
  const fixed = SIZE.pad * 2 + SIZE.layoutBtn + SIZE.gap;
  const width = (list) => list.reduce((w, c, i) => w + simpleWidth(c) + SIZE.gap + (i && list[i - 1].group !== c.group ? SIZE.sep : 0), 0);
  let n = simple.length;
  // everything fits and nothing else is in the tab: no "…"
  if (!(rest.length === 0 && fixed + width(simple) <= avail)) {
    while (n > 0 && fixed + SIZE.overflow + SIZE.gap + width(simple.slice(0, n)) > avail) n--;
  }
  const shown = [];
  simple.slice(0, n).forEach((c, i, l) => { if (i && l[i - 1].group !== c.group) shown.push('|'); shown.push(c); });
  const more = [];
  const dropped = simple.slice(n).filter((c) => c.kind !== 'custom');
  for (const c of [...dropped, ...rest]) { if (more.length && more[more.length - 1] !== '-' && more[more.length - 1].group !== c.group) more.push('-'); more.push(c); }
  return { shown, more };
}

// The "…" menu's rows. label: (command) => its text; open: (command) => opens a popover command's picker at the "…"
// button. A menu command becomes its own rows under its name.
export function overflowItems(more, ctx, { label, open, run }) {
  const out = [];
  const sep = () => { if (out.length && out[out.length - 1] !== '-') out.push('-'); };
  for (const c of more) {
    if (c === '-') { sep(); continue; }
    if (!isVisible(c, ctx)) continue;
    const disabled = isDisabled(c, ctx);
    if (c.kind === 'menu') {
      const rows = disabled ? [] : (call(c.items, ctx, []) || []);
      sep();
      out.push({ label: label(c), disabled: true });
      for (const r of rows) { if (r === '-') continue; out.push({ ...r, label: `   ${r.label}` }); }
      sep();
    } else if (c.kind === 'popover') out.push({ label: label(c), disabled, onClick: () => open(c) });
    else out.push({ label: label(c), disabled, checked: c.kind === 'toggle' ? isActive(c, ctx) : undefined, onClick: () => run(c) });
  }
  while (out.length && out[out.length - 1] === '-') out.pop();
  return out;
}

// ---- the classic ribbon ----

// The groups of a tab: [{ group, big: [command], rows: [[command]] | null, cols: [[command]] | null }]. The `big` commands
// come first (icon over label). The others: when any of them names its `row` (1…3) the group is drawn as rows (a
// command without one goes to the shortest row); otherwise in columns of three, top to bottom.
export function groupsOf(cmds) {
  const out = [];
  for (const c of cmds) {
    let g = out[out.length - 1];
    if (!g || g.group !== c.group) { g = { group: c.group, big: [], small: [] }; out.push(g); }
    (c.big ? g.big : g.small).push(c);
  }
  return out.map(({ group, big, small }) => {
    if (small.some((c) => c.row >= 1 && c.row <= ROWS)) {
      const rows = [[], [], []];
      for (const c of small) {
        const r = c.row >= 1 && c.row <= ROWS ? c.row - 1 : rows.indexOf(rows.reduce((a, b) => (b.length < a.length ? b : a)));
        rows[r].push(c);
      }
      return { group, big, rows: rows.filter((r) => r.length), cols: null };
    }
    const cols = [];
    for (let i = 0; i < small.length; i += ROWS) cols.push(small.slice(i, i + ROWS));
    return { group, big, rows: null, cols };
  });
}

// how wide a command is in the classic ribbon; labelLen: (command) => the length of its label
export function classicWidth(c, labelLen) {
  if (c.big) return Math.max(SIZE.big, 16 + labelLen(c) * SIZE.label * 0.6);
  if (c.kind === 'custom') return c.width || SIZE.custom;
  const arrow = c.kind === 'menu' || c.kind === 'popover' ? SIZE.menuArrow : 0;
  return c.compact ? SIZE.button + arrow : SIZE.button + arrow + 4 + labelLen(c) * SIZE.label;
}
// the whole strip's width: to know whether the scroll arrows are needed
export function stripWidth(groups, labelLen) {
  let w = SIZE.pad * 2;
  for (const g of groups) {
    w += SIZE.groupPad * 2 + 1;
    for (const c of g.big) w += classicWidth(c, labelLen) + SIZE.gap;
    if (g.rows) w += Math.max(0, ...g.rows.map((r) => r.reduce((x, c) => x + classicWidth(c, labelLen) + SIZE.gap, 0)));
    if (g.cols) for (const col of g.cols) w += Math.max(...col.map((c) => classicWidth(c, labelLen))) + SIZE.gap;
  }
  return w;
}

// the tabs worth showing: the ones with at least one command
export const tabsWith = (list, tabs) => tabs.filter((tab) => list.some((c) => c.tab === tab || (c.also || []).includes(tab)));

// ---- a message's options (Compose's d.options; lord-maild reads them from the send and draft requests) ----
export const OPTION_DEFAULTS = Object.freeze({ importance: null, readReceipt: false, deliveryReceipt: false, noReactions: false, replyTo: '' });
export function normOptions(o) {
  const x = o && typeof o === 'object' ? o : {};
  return {
    ...x,                                   // a later field of another part of Mail is kept
    importance: x.importance === 'high' || x.importance === 'low' ? x.importance : null,
    readReceipt: x.readReceipt === true, deliveryReceipt: x.deliveryReceipt === true, noReactions: x.noReactions === true,
    replyTo: typeof x.replyTo === 'string' ? x.replyTo.slice(0, 320) : '',
  };
}

// font sizes in points offered next to the named ones
export const POINT_SIZES = [8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 28, 36, 48, 72];
