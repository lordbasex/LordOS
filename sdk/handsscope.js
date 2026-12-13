// handsscope.js — a person-only surface's sheets, dialogs, menus and pop-ups are person-only too (docs/HANDS.md).
//
// handsDeny is a prop of the node that draws a person-only surface (a Settings page, sdk/handsdeny.js); lord-server and
// the shell's reader refuse an AI agent whatever is at or under that node. A sheet, a confirmation, a menu or a pop-up
// opened from that surface is drawn elsewhere (the window's overlay host, a shell layer: sdk/layers.js), so it is not
// under that node, and until 2026-12-13 each one had to say handsDeny itself. One that forgot was an agent's to answer:
// the person opened Settings → Android's "Use microG?" and an agent's Return pressed its default button (QA
// 2026-12-13; lord-server's own guard on the action refused it, so nothing changed).
//
// Now the surface says it once, in React's context, and everything drawn out of place inherits it:
//
//   <HandsDenyScope deny={denied} surface="settings:android">…the page…</HandsDenyScope>
//
// WindowSheet, Layer and Overlay (sdk/layers.js) put the scope's handsDeny and handsSurface on the node they draw into
// the other place; ConfirmDialog and ChoiceDialog (sdk/controls.jsx) count as the person's own answer inside a scope.
// The value is the surface's own ('person': lent with the page when the person lends it, as the page's content is;
// true or 'never': never), and the stronger of nested scopes holds.
import { createElement as h, createContext, useContext } from 'react';
import { own } from './handsmodel.js';

export const HandsDenyContext = createContext(null);

const RANK = (v) => (v === 'never' ? 3 : v === 'person' ? 1 : v ? 2 : 0);
// the stronger of two handsDeny values ('never' over true over 'person' over none)
export const strongerDeny = (a, b) => (RANK(b) > RANK(a) ? b : a) || undefined;

// The scope to hand down: the outer one when this surface isn't person-only, else this surface's (the outer's value when
// it is stronger). Pure (tests).
export function scopeOf(outer, deny, surface) {
  if (!RANK(deny)) return outer || null;
  if (outer && RANK(outer.deny) > RANK(deny)) return outer;
  return { deny, surface: typeof surface === 'string' && surface ? surface : outer?.surface };
}

export function HandsDenyScope({ deny, surface, children }) {
  const outer = useContext(HandsDenyContext);
  return h(HandsDenyContext.Provider, { value: scopeOf(outer, deny, surface) }, children);
}

export const useHandsDenyScope = () => useContext(HandsDenyContext);

// the props a node drawn out of place gets from the scope it was opened in ({} outside one)
export const scopeProps = (scope) => (scope && RANK(scope.deny) ? { handsDeny: scope.deny, handsSurface: scope.surface || undefined } : {});

// What the nodes above an instance say (the reconciler's instances: props, parent, a portal's host): the strongest
// handsDeny and the nearest handsSurface with it, as a scope; null: none. A pop-up asks this of its anchor, so a list
// opened from a control under a handsDeny node that made no scope (a bare View) is still that surface's. Pure (tests).
export function scopeAbove(inst) {
  let deny, surface;
  for (let n = inst, d = 0; n && d < 4096; n = n.parent || n.host || null, d++) {
    // (own: a data property only, never a getter run here, as the shell's reader takes them)
    const v = own(n.props, 'handsDeny');
    if (!RANK(v)) continue;
    const k = own(n.props, 'handsSurface');
    if (RANK(v) > RANK(deny)) { deny = v; surface = typeof k === 'string' && k ? k : surface; }
  }
  return RANK(deny) ? { deny, surface } : null;
}
// the stronger of two scopes (the context's and the anchor's); the surface of the one that holds, else the other's
export function strongerScope(a, b) {
  if (!a || !RANK(a.deny)) return b && RANK(b.deny) ? b : null;
  if (!b || !RANK(b.deny)) return a;
  return RANK(b.deny) > RANK(a.deny) ? { deny: b.deny, surface: b.surface || a.surface } : { deny: a.deny, surface: a.surface || b.surface };
}

// A person-only surface in one piece: the View that says handsDeny (and handsSurface), and the scope for what it draws
// out of place. Same props as a View. Inside another person-only surface the stronger word holds on its own node too,
// so one drawn elsewhere through <Portal> (which adds no node of its own) keeps the surface it was opened in.
export function DenyView({ handsDeny, handsSurface, children, ...rest }) {
  const outer = useContext(HandsDenyContext);
  const deny = strongerDeny(outer?.deny, handsDeny);
  const surface = handsSurface || (deny ? outer?.surface : undefined);
  return h('view', { handsDeny: deny, handsSurface: surface, ...rest }, h(HandsDenyScope, { deny: handsDeny, surface: handsSurface }, children));
}
