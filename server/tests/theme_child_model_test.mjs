// theme_child_model_test.mjs — a child a community theme hands to an element (sdk/themechildmodel.js): a function as
// children (a render prop, Celeste's Sidebar tiles) reaches the theme's own component as it is and any other component
// wrapped, never a host node; every other child is cleaned as a node.
//
//   node tests/theme_child_model_test.mjs        (from server/; run_suites.sh runs it when node exists)
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const { themeChild } = await import(path.join(here, '../../sdk/themechildmodel.js'));

let n = 0, bad = 0;
const eq = (name, got, want) => {
  n++;
  if (got !== want) { bad++; console.log(`✗ ${name}: want ${String(want)}, got ${String(got)}`); }
};

const cleaned = [], wrapped = [];
const clean = (c) => { cleaned.push(c); return c === undefined ? undefined : { cleaned: c }; };
const wrap = (f) => { wrapped.push(f); const w = (...a) => f(...a); w.wrapped = true; return w; };
const renderProp = (color) => `glyph ${color}`;

// the theme's own component (Celeste's Tile): the render prop as it is, callable
const own = themeChild(renderProp, { own: true, clean, wrap });
eq('own component: the function itself', own, renderProp);
eq('own component: callable as children(color)', own('#fff'), 'glyph #fff');
eq('own component: not cleaned (the node cleaner turned it into null)', cleaned.length, 0);
eq('own component: not wrapped', wrapped.length, 0);

// a memo or forwardRef of the theme's, LordOS's component: wrapped, still callable
const other = themeChild(renderProp, { clean, wrap });
eq('other component: wrapped', other.wrapped, true);
eq('other component: the wrapper calls the render prop', other('#000'), 'glyph #000');
eq('other component: wrap called once with the function', wrapped.length === 1 && wrapped[0] === renderProp, true);

// a host element: never a function
eq('host element: a function child is dropped', themeChild(renderProp, { host: true, clean, wrap }), null);
eq('host element even when own is set: dropped', themeChild(renderProp, { host: true, own: true, clean, wrap }), null);
eq('host element: not wrapped', wrapped.length, 1);

// every other child goes through the node cleaner, for every kind of component
for (const [kind, o] of [['own', { own: true }], ['other', {}], ['host', { host: true }]]) {
  for (const c of ['text', 3, null, { $$typeof: 'el' }, [1, 2]]) {
    const before = cleaned.length;
    const got = themeChild(c, { ...o, clean, wrap });
    eq(`${kind}: ${JSON.stringify(c)} is cleaned`, cleaned.length === before + 1 && cleaned[before] === c && !!got && got.cleaned === c, true);
  }
}
eq('an undefined child is cleaned too', themeChild(undefined, { clean, wrap }), undefined);

console.log(`theme-child-model-test: ${n} checks, ${bad} failed`);
process.exit(bad ? 1 : 0);
