// hands_final_keys_scene.mjs — the scene of `node tests/focus_scene_test.mjs hands_final_keys_scene.mjs` (Claude Security,
// 0.8.9.6.3 F1/F2): in a window the person lent to an AI agent (docs/HANDS.md "Preparing a window"), a person-only page
// (handsDeny 'person') with a final Segmented (a web app's camera permission), a final Settings pop-up (its identity), a
// final Dropdown, a menu with a final item, and a plain Segmented that is the agent's to change. The agent's keys (Tab,
// the arrows, Home, End, Space) never change a final control: its Tab goes past them, a key on one the person focused is
// swallowed, and a list the person opened with the pointer (its keys a listener, no node focused) never chooses from the
// agent's key. The person's own keys still work, and the marks sit on the focusable node that holds the keys (the one
// lord-server's GATE_KEYS reads, hands.c). Prints one line per check: "ok <name>" or "FAIL <name> <detail>".
import React, { useState } from 'react';
import * as rt from '@lordos/runtime';
import { AppHost, Segmented } from '../../sdk/components.jsx';
import { MenuButton, Dropdown } from '../../sdk/controls.jsx';
import { registerBuiltinApp, wm } from '../../sdk/windows.js';
import { setLentWindow } from '../../sdk/handsmodel.js';
import { PopUp, Stack } from '../../apps/settings/ui.jsx';

const { texts, removed, parents } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);

// whose key it is: lord-server's lord.hands.injecting() while it injects an agent's input
let agent = false;
lord.hands = { injecting: () => agent };

const now = { perm: 'ask', plain: 'one', ident: 'default', drop: 'x', chose: '' };
let root = null;
function Demo() {
  const [perm, setPerm] = useState('ask');
  const [plain, setPlain] = useState('one');
  const [ident, setIdent] = useState('default');
  const [drop, setDrop] = useState('x');
  now.perm = perm; now.plain = plain; now.ident = ident; now.drop = drop;
  // the window's frame (lordWin: the root lord-server lends) and the person-only page in it
  return h(rt.View, { lordWin: 'demo', ref: (n) => { root = n; } },
    h(rt.View, { handsDeny: 'person', handsSurface: 'settings:webapps' },
      h(Stack, null,
        h(Segmented, { options: [['one', 'One'], ['two', 'Two']], value: plain, onChange: setPlain }),
        h(Segmented, { final: true, options: [['allow', 'Allow'], ['ask', 'Ask'], ['deny', 'Deny']], value: perm, onChange: setPerm }),
        h(PopUp, { final: true, value: ident, options: [['default', 'LordOS'], ['chrome', 'Chrome'], ['firefox', 'Firefox']], onChange: setIdent }),
        h(Dropdown, { final: true, value: drop, options: [['x', 'Ex'], ['y', 'Why']], onChange: setDrop }),
        h(MenuButton, { title: 'More', items: [{ label: 'Rename', onClick: () => { now.chose = 'rename'; } },
          { label: 'Wipe', final: true, onClick: () => { now.chose = 'wipe'; } }] }))));
}
registerBuiltinApp({ id: 'demo', Component: Demo });
wm.open('demo');
rt.render(h(AppHost, { id: 'demo', focused: true }));
await flush();
await new Promise((res) => setTimeout(res, 80));
await flush();
setLentWindow('demo');

const key = async (name, chr = '', flags = 0) => { __lordKey(0, 1, name, chr, (chr || name).toLowerCase(), flags); __lordKey(0, 0, name, '', '', flags); await flush(); };
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const textNode = (label) => [...texts].find(([id, s]) => s === label && inTree(id))?.[0];
const click = async (id) => { __lordEvent('down', id, 1, 1, 0); __lordEvent('up', id, 1, 1, 0); await flush(); };
// the host nodes (runtime instances) under the window, depth first
const all = [];
(function walk(n, d) { if (!n || d > 200) return; all.push(n); for (let c = n.first; c; c = c.next) walk(c, d + 1); })(root, 0);
const tablists = all.filter((n) => n.props && n.props.accessibilityRole === 'tablist');
const focusables = all.filter((n) => n.props && n.props.focusable === true && typeof n.props.onKeyDown === 'function');

check('the final Segmented\'s focusable tablist carries handsFinal (lord-server reads that node)', tablists.length === 2 && tablists[1].props.handsFinal === true && !tablists[0].props.handsFinal,
  tablists.map((n) => String(n.props.handsFinal)).join(','));
check('the final pop-up\'s focusable button carries handsFinal', focusables.some((n) => n.props.handsFinal === true && !n.props.accessibilityRole),
  focusables.map((n) => `${n.props.accessibilityRole}:${n.props.handsFinal}`).join(','));

// the agent: Tab lands on the plain Segmented and never on a final control
agent = true;
await key('Tab');
await key('ArrowRight');
check('the agent changes the plain Segmented of the lent page', now.plain === 'two', now.plain);
for (let i = 0; i < 6; i++) {
  await key('Tab');
  await key('Home');
  await key('ArrowLeft');
  await key('ArrowDown');
  await key(' ', ' ');
  await key('End');
}
check('Tab + Home/arrows/Space/End never change the final Segmented', now.perm === 'ask', now.perm);
check('nor the final pop-up', now.ident === 'default', now.ident);
check('nor the final Dropdown', now.drop === 'x', now.drop);
check('nor choose the final menu item', now.chose !== 'wipe', now.chose);

// the person focuses the final Segmented (Tab from the plain one); the agent's keys on it are swallowed
agent = false;
await click(parents.get(textNode('One')));
await key('Tab');
await key('ArrowRight');
check('the person\'s own → still changes the final Segmented', now.perm === 'deny', now.perm);
agent = true;
await key('Home');
await key('ArrowLeft');
check('the agent\'s Home and ← on the focused final Segmented are swallowed', now.perm === 'deny', now.perm);

// the person opens the final pop-up with the pointer (no node focused: its keys are a listener); the agent's ↓ and Space
// never choose from it
agent = false;
await click(parents.get(textNode('LordOS')));
check('the person opens the final pop-up', !!textNode('Firefox'));
agent = true;
await key('ArrowDown');
await key(' ', ' ');
await key('ArrowDown');
await key(' ', ' ');
check('the agent\'s ↓ + Space never choose in the open final pop-up', now.ident === 'default', now.ident);
agent = false;
await key('ArrowUp');     // the agent's two ↓ moved the lit row to the last one (it wraps)
await key(' ', ' ');
check('the person\'s own ↑ + Space choose in it', now.ident !== 'default', now.ident);

// the same for the final Dropdown the person opened
await click(parents.get(textNode('Ex')));
agent = true;
await key('ArrowDown');
await key(' ', ' ');
await key('Enter');
check('the agent\'s keys never choose in the open final Dropdown', now.drop === 'x', now.drop);
agent = false;
await key('Escape');

// a menu the person opened: the agent chooses a plain item, never the final one
await click(parents.get(textNode('⋯')));
check('the person opens the menu', !!textNode('Wipe'));
agent = true;
await key('ArrowDown');
await key('ArrowDown');
await key(' ', ' ');
check('the agent\'s ↓ ↓ Space never choose the final item', now.chose !== 'wipe' && !!textNode('Wipe'), now.chose);
await key('ArrowUp');
await key(' ', ' ');
check('but choose a plain one', now.chose === 'rename', now.chose);
agent = false;
