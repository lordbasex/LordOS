// hands_scope_scene.mjs — the scene of `node tests/focus_scene_test.mjs hands_scope_scene.mjs` (QA 2026-12-13, the
// security finding of the Android run): what a person-only surface draws out of place is person-only too
// (sdk/handsscope.js). A person-only page (DenyView, as Settings → Android) opens a sheet with a confirmation that is
// neither destructive nor says handsDeny (the "Use microG?" of that day), a choice dialog and a pop-up list. Checked:
// the sheet, the dialogs and the list carry the page's handsDeny and handsSurface on the node lord-server reads (so its
// gate refuses an agent's click, key and typing there: hands.c GATE_KEYS dialog, main.c hands_node_place); an AI agent's
// Enter, Space, Tab and Escape never answer them, while the person's own keys do; and a confirmation outside any
// person-only surface is the agent's to answer as before. Prints one line per check: "ok <name>" or "FAIL <name> <detail>".
import React, { useState } from 'react';
import * as rt from '@lordos/runtime';
import { AppHost } from '../../sdk/components.jsx';
import { ConfirmDialog, ChoiceDialog, Dropdown } from '../../sdk/controls.jsx';
import { WindowSheet, Portal } from '../../sdk/layers.js';
import { registerBuiltinApp, wm } from '../../sdk/windows.js';
import { DenyView, HandsDenyScope, scopeOf, strongerDeny, scopeProps, scopeAbove, strongerScope } from '../../sdk/handsscope.js';
import { reachUp } from '../../sdk/handsmodel.js';

const { texts, removed, parents } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);

// whose key it is: lord-server's lord.hands.injecting() while it injects an agent's input
let agent = false;
lord.hands = { injecting: () => agent };

const got = { ok: 0, cancel: 0, chose: '', plainOk: 0, drop: 'x' };
let show = null, root = null;
function Demo() {
  const [ask, setAsk] = useState(null);
  const [drop, setDrop] = useState('x');
  const [drop2, setDrop2] = useState('p');
  const [host, setHost] = useState(null);
  show = setAsk;
  got.drop = drop;
  return h(rt.View, { ref: (n) => { root = n; }, style: { width: 900, height: 700 } },
    // a person-only page, as apps/settings/index.jsx draws Settings → Android
    h(DenyView, { handsDeny: true, handsSurface: 'settings:android' },
      h(rt.Text, null, 'page'),
      h(Dropdown, { value: drop, options: [['x', 'Ex'], ['y', 'Why']], onChange: setDrop }),
      ask === 'confirm' ? h(WindowSheet, null, (area) => h(ConfirmDialog, { area, title: 'Use it?', detail: 'detail', okLabel: 'Use', cancelLabel: 'Cancel',
        onOk: () => { got.ok++; setAsk(null); }, onCancel: () => { got.cancel++; setAsk(null); } })) : null,
      ask === 'choice' ? h(WindowSheet, null, (area) => h(ChoiceDialog, { area, title: 'Which?', detail: 'detail', choices: [{ id: 'a', label: 'Aye' }, { id: 'b', label: 'Bee' }], dflt: 'a',
        cancelLabel: 'Cancel', onChoose: (id) => { got.chose = id; setAsk(null); }, onCancel: () => { got.cancel++; setAsk(null); } })) : null),
    // a page the person may lend (handsDeny 'person', as Settings → Network): its sheet is lent with it, and only with it
    h(DenyView, { handsDeny: 'person', handsSurface: 'settings:network' },
      h(rt.Text, null, 'lendable page'),
      ask === 'lend' ? h(WindowSheet, null, () => h(rt.View, null, h(rt.Text, null, 'Sheet of the lendable page'))) : null),
    // a handsDeny node that made no scope (a bare View): the list of a control in it is still its own (the anchor's parents)
    h(rt.View, { handsDeny: 'never', handsSurface: 'bare:one' },
      h(Dropdown, { value: drop2, options: [['p', 'Pea'], ['q', 'Cue']], onChange: setDrop2 })),
    // a place outside the person-only page that the page draws into through <Portal>
    h(rt.View, { ref: setHost, style: { width: 300, height: 100 } }),
    h(DenyView, { handsDeny: 'person', handsSurface: 'settings:ported' }, h(Portal, { host }, h(rt.Text, null, 'ported'))),
    // outside any person-only surface: an ordinary confirmation
    ask === 'plain' ? h(WindowSheet, null, (area) => h(ConfirmDialog, { area, title: 'Plain?', okLabel: 'Yes', cancelLabel: 'No',
      onOk: () => { got.plainOk++; setAsk(null); }, onCancel: () => setAsk(null) })) : null);
}
registerBuiltinApp({ id: 'demo', Component: Demo });
wm.open('demo');
// the window's frame (lordWin: the root lord-server lends, sdk/windowshell.jsx) around the app and its overlay host
rt.render(h(rt.View, { lordWin: 'demo' }, h(AppHost, { id: 'demo', focused: true })));
await flush();
await new Promise((res) => setTimeout(res, 80));
await flush();

const key = async (name, chr = '', flags = 0) => { __lordKey(0, 1, name, chr, (chr || name).toLowerCase(), flags); __lordKey(0, 0, name, '', '', flags); await flush(); };
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const textNode = (label) => [...texts].find(([id, s]) => s === label && inTree(id))?.[0];
const click = async (id) => { __lordEvent('down', id, 1, 1, 0); __lordEvent('up', id, 1, 1, 0); await flush(); };
// the host instance of a text, and the handsDeny / handsSurface that holds at it (its own or an ancestor's, as
// lord-server's hands_node_place and the shell's reachUp walk them)
const top = () => { let n = root; while (n && (n.parent || n.host)) n = n.parent || n.host; return n; };
const instOf = (id) => { let hit = null; (function walk(n, d) { if (!n || d > 400 || hit) return; if (n.id === id) { hit = n; return; } for (let c = n.first; c; c = c.next) walk(c, d + 1); })(top(), 0); return hit; };
const denyAt = (label) => {
  const id = textNode(label);
  let deny, surface;
  for (let n = id ? instOf(id) : null, d = 0; n && d < 400; n = n.parent || n.host || null, d++) {
    if (deny === undefined && n.props && n.props.handsDeny) { deny = n.props.handsDeny; surface = n.props.handsSurface; }
    if (n.isContainer) break;
  }
  return { found: !!id, deny, surface };
};

// ---- the scope's own rules ----
check('scope: none outside a person-only surface', scopeOf(null, undefined, 'x') === null && JSON.stringify(scopeProps(null)) === '{}');
check('scope: the surface\'s own value and key', JSON.stringify(scopeOf(null, 'person', 'settings:network')) === '{"deny":"person","surface":"settings:network"}');
check('scope: the stronger of nested ones holds', scopeOf({ deny: 'never', surface: 'a' }, 'person', 'b').deny === 'never' && scopeOf({ deny: 'person', surface: 'a' }, true, 'b').deny === true
  && scopeOf({ deny: true, surface: 'a' }, undefined, 'b').deny === true);
check('scope: never over true over person over none', strongerDeny('person', true) === true && strongerDeny(true, 'never') === 'never' && strongerDeny('never', 'person') === 'never'
  && strongerDeny(undefined, false) === undefined && strongerDeny(undefined, true) === true);

// ---- a confirmation that says nothing itself, opened from the person-only page ----
show('confirm');
await flush();
let at = denyAt('Use it?');
check('the confirmation is drawn', at.found);
check('it carries the page\'s handsDeny (lord-server\'s gate reads it)', !!at.deny, String(at.deny));
check('… and the page\'s surface key', at.surface === 'settings:android', String(at.surface));
agent = true;
await key('Enter');
check('an agent\'s Enter never answers it', got.ok === 0 && got.cancel === 0 && !!textNode('Use it?'), JSON.stringify(got));
await key(' ', ' ');
await key('Tab');
await key(' ', ' ');
await key('Escape');
check('nor its Space, Tab or Escape', got.ok === 0 && got.cancel === 0 && !!textNode('Use it?'), JSON.stringify(got));
agent = false;
await key('Enter');
check('the person\'s Enter does', got.ok === 1 && !textNode('Use it?'), JSON.stringify(got));

// ---- a choice dialog, the same ----
show('choice');
await flush();
at = denyAt('Which?');
check('the choice dialog carries it too', at.found && !!at.deny && at.surface === 'settings:android', JSON.stringify(at));
agent = true;
await key('Enter');
await key('Escape');
check('an agent\'s key never chooses or cancels', got.chose === '' && got.cancel === 0 && !!textNode('Which?'), JSON.stringify(got));
agent = false;
await key('Enter');
check('the person\'s Enter chooses the default', got.chose === 'a' && !textNode('Which?'), JSON.stringify(got));

// ---- a pop-up list the person opened from the page ----
await click(parents.get(textNode('Ex')));
at = denyAt('Why');
check('the page\'s list is drawn out of place', at.found);
check('… and is person-only too', !!at.deny && at.surface === 'settings:android', JSON.stringify(at));
await key('Escape');

// ---- a lendable page's sheet: closed like the page, lent with the page, never with another page's grant ----
show('lend');
await flush();
{
  const inst = instOf(textNode('Sheet of the lendable page'));
  at = denyAt('Sheet of the lendable page');
  check('a lendable page\'s sheet carries handsDeny person and the page\'s key', at.deny === 'person' && at.surface === 'settings:network', JSON.stringify(at));
  check('not lent: out of an agent\'s reach', !!inst && reachUp(inst, null, '').reach === 'never');
  check('the window lent with that page: reachable', !!inst && reachUp(inst, 'demo', 'settings:network').reach !== 'never', inst ? reachUp(inst, 'demo', 'settings:network').reach : '');
  check('the window lent with another page: still out of reach', !!inst && reachUp(inst, 'demo', 'settings:sharing').reach === 'never');
  check('another window lent: out of reach', !!inst && reachUp(inst, 'other', 'settings:network').reach === 'never');
}
show(null);
await flush();

// ---- no scope made (a bare handsDeny View): the list asks the nodes above its anchor ----
await click(parents.get(textNode('Pea')));
at = denyAt('Cue');
check('a list opened under a bare handsDeny node is drawn out of place and carries its word', at.found && at.deny === 'never' && at.surface === 'bare:one', JSON.stringify(at));
await key('Escape');
await flush();
check('scopeAbove: the strongest word above, none outside', scopeAbove({ props: {}, parent: { props: { handsDeny: 'person', handsSurface: 'a' }, parent: { props: { handsDeny: true } } } }).deny === true
  && scopeAbove({ props: {}, parent: { props: {} } }) === null && scopeAbove(null) === null
  && scopeAbove({ props: {}, host: { props: { handsDeny: 'never', handsSurface: 'k' } } }).surface === 'k');
check('strongerScope: the stronger of the context\'s and the anchor\'s', strongerScope(null, null) === null && strongerScope({ deny: 'person', surface: 'a' }, null).deny === 'person'
  && strongerScope({ deny: 'person', surface: 'a' }, { deny: 'never' }).deny === 'never' && strongerScope({ deny: 'person', surface: 'a' }, { deny: 'never' }).surface === 'a'
  && strongerScope(null, { deny: true, surface: 'b' }).surface === 'b');

// ---- <Portal> from a person-only surface into a place outside it ----
at = denyAt('ported');
check('what a person-only surface draws through Portal carries its word, whatever the children say', at.found && at.deny === 'person' && at.surface === 'settings:ported', JSON.stringify(at));

// ---- outside a person-only surface nothing changes ----
show('plain');
await flush();
at = denyAt('Plain?');
check('an ordinary confirmation carries no handsDeny', at.found && !at.deny, JSON.stringify(at));
agent = true;
await key('Enter');
check('… and is the agent\'s to answer, as before', got.plainOk === 1 && !textNode('Plain?'), JSON.stringify(got));
agent = false;
void HandsDenyScope;
