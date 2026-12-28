// layers.js — ONE stacking order for the whole desktop (docs/LAYERS.md).
//
// The engine's zIndex only orders siblings, so a menu drawn inside the menu bar can never rise
// above a Dock drawn after it. Instead every shell surface goes into a named layer: a root node of
// the screen's size (runtime/index.js `layerContainer`) that the content enters through a React
// portal. Paint order and hit testing follow the same order (lord-server's hit test walks the
// children in paint order, and a layer is `pointerEvents: 'box-none'`: it never takes a click
// itself), so a click on a menu over the Dock goes to the menu.
//
//   base (0)      the theme's own tree: wallpaper, desktop widgets, windows (tree order)
//   fullscreen    a window full screen in its own desktop (0.8.10, docs/DESKTOPS.md "Full screen"): over the windows,
//                 under the Dock and the bars, which hide there and come back over it at their edge
//   dock          the Dock / the Classic taskbar
//   menubar       the top menu bar
//   floating      fullscreen and picture-in-picture windows (above the Dock and the bar)
//   overlay       full-screen shell overlays: the app launcher, search
//   popover       menus, context menus, popovers, Control Center, select lists, panels
//   modal         shell sheets and confirmations (Empty Trash), the print dialog
//   tooltip       tooltips
//   drag          drag images and the «poof»
//   notification  notification banners and toasts, the privacy pill in the corner (0.8.9.6.2: above every layer a theme
//                 draws in, so no tooltip, drag image or community theme's surface covers them)
//   system        system prompts: permissions, passwords and the keyring, Bluetooth pairing,
//                 «keep this display?», the file chooser
//   agent         Hands' banner, "Claude / Alma is using your computer" with Stop (sdk/hands.jsx, docs/HANDS.md): part of
//                 the system band (100 and above), which an AI agent never reads, clicks or sees, and no theme reaches; it
//                 doesn't take the keyboard. Passwords' code for a browser is here for that (sdk/webpwprompt.jsx): the
//                 person types it in the browser
//   input         the input method's candidate window and the on-screen keyboard (they serve the field below)
//   capture       Screenshots' area selection (❖⇧4): a still of the whole screen, so it covers every
//                 layer, sheets and prompts included, and the selection works whatever is open
//
// Inside one layer, what opened last is on top. The lock screen and the login screen are another
// session (lord-sessiond), above all of this.
//
//   <Layer name="popover">…</Layer>          a shell surface (themes, startShell)
//   <WindowSheet>{(area) => …}</WindowSheet>
//       an app window's sheet (a dialog over that window: a file picker, a model's details): drawn in the window's own
//       overlay host, over its content and nothing else, so a window, the launcher or a menu opened later is drawn
//       above it. Never <Layer name="modal"> for that: the modal layer is above every window (QA 0.8.9.6.2, BUG-D).
//   <Overlay anchor={ref} onClose={…}>…</Overlay>
//       a list, popover or menu opened from a control: its children are positioned against the
//       anchor's box (`position: 'absolute', top: h + 4, left: 0` keeps meaning «below the
//       button»), drawn above the whole window and, in the desktop's process, above the Dock and
//       other windows. In an isolated app's process it goes to the window's own overlay host
//       (the app's surface is the window, so it is clipped to it). Clicking outside or Escape
//       calls onClose.
import { createElement as h, Fragment, createContext, useContext, useEffect, useRef, useState } from 'react';
import { View, layerContainer, createPortal, addListener } from '@lordos/runtime';
import { AppWindowContext } from './components.jsx';
import { direction } from './i18n.js';
import { wm, windows } from './windows.js';
import { useStore } from './store.js';
import { useBarHold } from './barreveal.js';
import { useHandsDenyScope, scopeProps, scopeAbove, strongerScope, HandsDenyScope } from './handsscope.js';

export const LAYERS = Object.freeze({
  fullscreen: 5, dock: 10, menubar: 20, floating: 30, overlay: 40, popover: 50, modal: 60,
  tooltip: 80, drag: 90, notification: 95, system: 100, agent: 105, input: 110, capture: 120,
});

let shell = false;
// startShell turns the layers on (the desktop's process). Elsewhere (an isolated app's process)
// <Layer> draws its children in place and <Overlay> uses the window's overlay host.
export function enableShellLayers() { shell = true; }
export const shellLayers = () => shell;

// A window's sheet: a modal layer opened from inside an app's window (Settings → Wallpaper's file dialog) is drawn
// in a box of the layer's size that is registered as the window's (wm.addSheet), so Screenshots' window capture
// paints it over the window instead of leaving it out with the other layers (issue #58).
function SheetBox({ win, scope, children }) {
  const box = useRef(null);
  useEffect(() => wm.addSheet(win, box.current?.id), [win]);
  // handsWin: the window it belongs to, so an allowlisted agent's screenshot of that window shows it (sdk/hands.jsx)
  return h(View, { ref: box, handsWin: win, ...scopeProps(scope), style: { position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, pointerEvents: 'box-none' } }, children);
}
// what a person-only surface draws in a shell layer is person-only too (sdk/handsscope.js): a box of the layer's size
// that takes no click itself carries the surface's handsDeny. (No handsWin: the box is the layer's size, and a window's
// handsWin surfaces are measured into an agent's screenshot of that window. So what a person-only surface draws through
// <Layer> is not lent with its window; its lists, menus and sheets go through Overlay and WindowSheet, which are.)
const ScopeBox = ({ scope, children }) => h(View, { ...scopeProps(scope), style: { position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, pointerEvents: 'box-none' } }, children);

export function Layer({ name, children }) {
  const z = LAYERS[name];
  if (z == null) throw new Error(`unknown layer: ${name}`);
  const win = useContext(AppWindowContext);
  const scope = useHandsDenyScope();
  const c = shell ? layerContainer(z) : null;
  if (!c) return h(Fragment, null, children);
  return createPortal(name === 'modal' && win?.id ? h(SheetBox, { win: win.id, scope }, children) : scope ? h(ScopeBox, { scope }, children) : children, c);
}

// <Portal host={view}>…</Portal>: draws its children inside another View of the same window (a page's sheet over the
// whole pane instead of the column it was opened from). host: that View's instance (ref={setHost} with useState); none
// yet: in place. Events bubble to the host, and what the host's ancestors say holds (handsDeny, protected). Inside a
// person-only surface what it draws in the host is that surface's too, whatever the children say themselves: a box of
// the host's size that takes no click carries the scope (sdk/handsscope.js).
export function Portal({ host, children }) {
  const scope = useHandsDenyScope();
  if (!host) return h(Fragment, null, children);
  return createPortal(scope ? h(ScopeBox, { scope }, children) : children, host);
}

// ---- an app window's sheet ----

const sizeOf = (inst) => { try { const r = inst ? lord.getLayout(inst.id) : null; return r && r[2] > 0 && r[3] > 0 ? { w: r[2], h: r[3] } : null; } catch (e) { return null; } };

// The area a sheet of this window has, { x: 0, y: 0, w, h }: its overlay host's size (the window's content, without the
// title bar), followed as the window is resized. Before the host has a size: the window's frame, else 640 × 480.
export function useWindowSheetArea() {
  const win = useContext(AppWindowContext);
  const host = win?.overlayHost || null;
  const [, bump] = useState(0);
  // the window's frame size: a resize renders again (the host's own layout follows one frame later: checked below)
  const frame = useStore(windows, (ws) => { const w = win?.id != null ? ws.find((x) => x.id === win.id) : null; const f = w ? wm.frame(w) : null; return f ? `${f.w}x${f.h}` : ''; });
  const got = sizeOf(host);
  useEffect(() => {
    const id = setTimeout(() => { const n = sizeOf(host); if (n && (!got || n.w !== got.w || n.h !== got.h)) bump((x) => x + 1); }, 32);
    return () => clearTimeout(id);
  });
  if (got) return { x: 0, y: 0, w: got.w, h: got.h };
  const [fw, fh] = frame ? frame.split('x').map(Number) : [];
  return { x: 0, y: 0, w: fw || 640, h: fh || 480 };
}

// children: nodes, or a function of useWindowSheetArea()'s area. Positioned from the host's top left (0, 0). Outside an
// app window (a scene rendering a page alone) it falls back to the modal layer.
// how many <WindowSheet>s each window shows now (Hands' events: "a sheet opened in this window", never what it holds)
const sheetCounts = new Map();
export const windowSheetCount = (id) => sheetCounts.get(id) || 0;

export function WindowSheet({ children }) {
  const win = useContext(AppWindowContext);
  const scope = useHandsDenyScope();
  const area = useWindowSheetArea();
  const host = win?.overlayHost || null;
  const wid = host && win?.id != null ? win.id : null;
  useEffect(() => {
    if (wid == null) return undefined;
    sheetCounts.set(wid, (sheetCounts.get(wid) || 0) + 1);
    return () => { const n = (sheetCounts.get(wid) || 1) - 1; if (n > 0) sheetCounts.set(wid, n); else sheetCounts.delete(wid); };
  }, [wid]);
  const body = typeof children === 'function' ? children(area) : children;
  if (!host) return win?.id != null ? null : h(Layer, { name: 'modal' }, body);
  // opened from a person-only surface (a Settings page): the sheet is that surface's too (sdk/handsscope.js)
  return createPortal(h(View, {
    protected: !!win.protected,
    modal: true,                        // Tab stays in the sheet; nothing behind it takes Space or Enter (sdk/focus.js, ED-1)
    ...scopeProps(scope),
    style: { position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, pointerEvents: 'box-none', direction: direction() },
  }, body), host);
}

const insideOf = (inst, ref) => {
  for (let n = inst; n; n = n.parent) if (n === ref) return true;
  return false;
};
const boxOf = (inst) => { try { return inst ? lord.getLayout(inst.id) : null; } catch (e) { return null; } };

// A dialog of the desktop's own (the modal layer) is above the pop-ups' layer: what its controls open goes to the
// dialog's layer instead, over it (sdk/safesheets.jsx SafePrompt). null: the usual one
export const OverlayLayer = createContext(null);

// panel: the surface is LordOS's own and no menu (a status item's panel, a picker): it says so to lord-server
// (handsPopup 'panel'), which then asks its marks as any surface's instead of refusing an AI agent's keys while a
// surface nothing classified is open (docs/HANDS.md "Fail closed"). A theme's Overlay does not say it.
export function Overlay({ anchor, children, onClose, layer: asked = 'popover', panel = false }) {
  const up = useContext(OverlayLayer);
  const layer = up && LAYERS[up] > LAYERS[asked] ? up : asked;
  const win = useContext(AppWindowContext);
  const ctx = useHandsDenyScope();
  const box = useRef(null);
  const close = useRef(onClose);
  close.current = onClose;
  const a = anchor && typeof anchor === 'object' && 'current' in anchor ? anchor.current : anchor;
  // person-only when the surface it is rendered in is (React's context), or when anything above the control it was
  // opened from says handsDeny (the nodes themselves): either is enough, the stronger word holds
  const scope = strongerScope(ctx, scopeAbove(a));
  // a pop-up of the shell itself (a status item's panel, the privacy panel): a bar that hides stays while it is open
  useBarHold(shell && !win);
  useEffect(() => {
    if (!onClose) return undefined;
    const offPtr = addListener('pointerdown', (e) => {
      const an = anchor && typeof anchor === 'object' && 'current' in anchor ? anchor.current : anchor;
      if (insideOf(e.target, box.current) || insideOf(e.target, an)) return;
      // geometric too: the anchor may be a wrapper whose children are not its own hit target
      const r = boxOf(an);
      if (r && e.x >= r[0] && e.x < r[0] + r[2] && e.y >= r[1] && e.y < r[1] + r[3]) return;
      close.current?.();
    });
    const offKey = addListener('keydown', (e) => { if (e.key === 'Escape') close.current?.(); });
    return () => { offPtr(); offKey(); };
  }, [!!onClose]);
  const target = shell ? layerContainer(LAYERS[layer] || LAYERS.popover) : win?.overlayHost || null;
  const r = boxOf(a);
  // no layer: drawn in place, as before (a window's host exists from its first frame on)
  if (!target || !r) return win?.id && !target ? null : h(Fragment, null, children);
  const o = shell ? [0, 0] : boxOf(target) || [0, 0];
  return createPortal(h(View, {
    ref: box,
    protected: !!win?.protected,         // a protected window's list stays the protected fill in screenshots
    handsWin: win?.id || undefined,      // the window it belongs to (Hands' allowlisted screenshots)
    handsPopup: panel ? 'panel' : undefined,
    ...scopeProps(scope),                // a person-only surface's list or menu is person-only too (sdk/handsscope.js)
    style: { position: 'absolute', left: r[0] - o[0], top: r[1] - o[1], width: r[2], height: r[3], pointerEvents: 'box-none', direction: direction() },
  }, scope && scope !== ctx ? h(HandsDenyScope, { deny: scope.deny, surface: scope.surface }, children) : children), target);
}
