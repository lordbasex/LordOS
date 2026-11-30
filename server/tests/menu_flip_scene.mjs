// menu_flip_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself; 0.8.9.6.4): a MenuButton at the
// bottom of an isolated app's window (no shell layers, the window's own overlay host, as Mail runs: the "…" under
// Mail's rail) opens its menu upward, and one at the top still opens downward. The menu used to look for the window in
// the shell's window list, found nothing in an isolated app, and opened downward off the window (nothing showed).
// Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import { MenuButton } from '../../sdk/controls.jsx';

const { texts, parents, removed, styles } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const click = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const clickText = async (s, done) => { let n = [...texts].find(([id, x]) => x === s && inTree(id))?.[0]; for (let i = 0; n && i < 5 && !done(); i++, n = parents.get(n)) await click(n); };
const menuStyle = () => [...styles].find(([id, st]) => !removed.has(id) && st.minWidth === 200 && st.position === 'absolute')?.[1] || null;

// the window's surface is 800×600 at the screen's origin; the button's box is set per case
let hostId = 0, btnBox = [10, 566, 30, 28];
lord.getLayout = (id) => (id === hostId ? [0, 0, 800, 600] : btnBox);
const items = ['Calendar', 'Contacts', 'Reminders', '-', 'Settings', 'Help'].map((l) => (l === '-' ? '-' : { label: l, onClick: () => {} }));

function App() {
  const host = React.useRef(null);
  const [win, setWin] = React.useState(null);
  React.useEffect(() => { hostId = host.current.id; setWin({ id: 'mail-1', focused: true, args: null, overlayHost: host.current }); }, []);
  return h(rt.View, { ref: host, style: { width: 800, height: 600 } },
    win ? h(AppWindowContext.Provider, { value: win }, h(MenuButton, { icon: '⋯', title: 'More', items })) : null);
}
rt.render(h(App));
await flush();

await clickText('⋯', () => !!menuStyle());
let st = menuStyle();
check('a menu button at the bottom of an isolated window opens upward', st && st.bottom !== undefined && st.top === undefined, JSON.stringify(st));
check('its items are there', [...texts].some(([id, x]) => x === 'Reminders' && !removed.has(id)));
await clickText('⋯', () => !menuStyle());

btnBox = [10, 40, 30, 28];
await clickText('⋯', () => !!menuStyle());
st = menuStyle();
check('one at the top still opens downward', st && st.top !== undefined && st.bottom === undefined, JSON.stringify(st));
