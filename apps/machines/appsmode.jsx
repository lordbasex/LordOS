// Apps mode (docs/VIRTUALIZATION.md 5.4, 7.2): each window of the guest as its own LordOS window, with the guest's
// title and its app's icon in the Dock and the taskbar, while the guest's desktop isn't shown. The guest's helper
// (lordos-guest on a LordOS guest, lordos-guest-win on Windows) lists its windows through the machine's agent;
// lord-vm checks every list and passes it on (VM_WINDATA); lord.vm.windows() hands it here. Each LordOS window shows its
// part of the machine's one picture (<MediaView crop>, media/mview.c: nothing is copied per window). The pointer over
// it goes to the guest at the window's place, the keyboard while it's in front. Moving, resizing, minimizing,
// focusing or closing it asks the guest to do the same (lord.vm.winAct); a window the guest moves is followed.
// The windows have no LordOS frame (args.csd, as a Linux app that draws its own bar; every theme then shows only the
// content with its shadow): the guest's window is drawn with its own title bar and caption buttons, and those move,
// minimize, maximize and close it in the guest, which the LordOS window follows from the guest's next list (like
// VMware's Unity or Parallels' Coherence). The machine's menus stay in the menu bar, the Dock's menu, the machine's
// panel and its status item by the clock.
//
// The machine's own window (vmwindow.jsx) holds the session and polls it: useAppsMode runs there. Each guest window is
// the Machines app opened with args.guestWin (index.jsx → GuestWindow), reading what useAppsMode publishes in `guests`.
import {
  View, Text, MediaView, addListener, useAppWindow, useStore, createStore, wm, windows, mainDisplay, workArea, windowPixelIcons, windowChrome, t as tr,
  useFilesDrop, FilesDropHint, notify, displayFor, workAreaOf,
} from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import { ClipAskBar } from './clipask.jsx';
import { menus } from './ui.jsx';
import { useHandsVm, touchHands } from './handsvm.js';
import { appsGuestSize, guestScale, toHostRect, toGuestRect, cropOf, cropPoint, nearRect, guestKept, insideWork, isPopup, popupOwnerWait, popupRect, guestInstance, planWindows, guestAppItems, runningWindows, runningKey, wheelSteps, guestPlace, offsetRect, minimizedByUs, iconsToAsk, AGENT_CAPS, copyLine, placeBatch, closeRefusedOf, launchStart, launchPending, launchPrune, closeStart, closePrune, guestKeys, guestMayTakeFront, anchorPoint, cropsStale, STALE_MS } from './model.js';
import { isProtectedMachine } from './meta.js';
import { saveGuestApps } from './guestlaunch.js';

// how long a click that brought a new clipboard into the machine waits for it (the guest's helper sets it); the machine's
// window (vmwindow.jsx) and its apps mode windows alike
export const CLIP_HOLD_MS = 150;
// dir → { dir, sid, name, mid, home (the machine's own window), gw, gh, media, list: [guest window], apps: [{ name, token }],
// appIcons (token → pixels, once the guest sends them), wins: { gid: LordOS window id }, launches and closes (the rows'
// Opening… and Closing…: launchGuest, closeGuest), closeRefused (closeGuest), leave() }
export const guests = createStore({});
// dir → the LordOS window id of that machine's guest window in front, if one is: the machine counts as in use then (its
// clipboard's gate, 6.8)
export const guestFocus = createStore({});
// dir → Map gid → { winId, rect (the guest's last), minimized, asked (the rect this side asked for), inset, measured, off (where
// the LordOS window is, from the guest's window mapped here: another monitor, model.js guestPlace) }
const tracks = new Map();
const trackOf = (dir) => { let m = tracks.get(dir); if (!m) tracks.set(dir, m = new Map()); return m; };
const publish = (dir, patch) => guests.set((g) => ({ ...g, [dir]: { ...(g[dir] || {}), ...patch } }));
const display = () => { const d = mainDisplay(); return { x: d?.x || 0, y: d?.y || 0, w: d?.w || 1280, h: d?.h || 800 }; };

// the frame of a LordOS window whose content (the guest's part) should be at r: the theme's chrome around it, learned
// from the window itself once it's measured (inset), or the theme's declared size until then
function insetOf(inset) {
  const c = windowChrome() || {};
  return inset || { l: (c.w || 0) / 2, t: (c.h || 0) - (c.w || 0) / 2, r: (c.w || 0) / 2, b: (c.w || 0) / 2 };
}
function frameAround(r, inset) {
  const i = insetOf(inset);
  return { x: Math.round(r.x - i.l), y: Math.round(r.y - i.t), w: Math.round(r.w + i.l + i.r), h: Math.round(r.h + i.t + i.b) };
}

// Where a guest window's picture goes here (x: its track): the guest's own place, or, when its LordOS frame would be
// under the menu bar (a window near the guest's top edge), just below it; the guest is asked to move its window there
// as well (once per place), so the crop stays the guest's window 1:1. A guest that keeps it where it was still shows
// right: the crop is always its rectangle.
function placeOf(x, w, sid, k, d, have) {
  // a window the person put elsewhere (another monitor) keeps its distance from the guest's; a menu goes with its owner
  const off = x.popup ? have?.get(w.owner)?.off : x.off;
  const r = offsetRect(toHostRect(w, k, d), off);
  if (x.popup) {
    // a menu or a tooltip: capped and inside its display's work area (model.js popupRect); the rest of a longer one is
    // cut (x.cap, in the guest's pixels: its crop), never drawn over the menu bar or the Dock
    const p = popupRect(r, workAreaOf(displayFor(r)) || workArea()) || r;
    x.cap = { w: Math.max(1, Math.floor(p.w / k)), h: Math.max(1, Math.floor(p.h / k)) };
    return p;
  }
  if (off) return r;
  const fix = insideWork(r, insetOf(x.inset), workArea());
  if (!fix) return r;
  const g = toGuestRect(fix, k, d);
  if (sid && !(x.workAsk && nearRect(x.workAsk, g))) {
    x.workAsk = g;
    x.asked = g;
    x.askedAt = Date.now();
    lord.vm.winAct(sid, w.id, 'move', g.x, g.y, g.w, g.h);
  }
  return fix;
}

// The machine's window side: turns apps mode on and off in the guest, and keeps the LordOS windows in step with the
// guest's list. on: the person wants it; ready: the agent says the guest's helper lists its windows.
export function useAppsMode({ dir, sid, st, name, mid, home, on, ready, onLeave, onTouch }) {
  const sent = useRef(false);
  const seen = useRef({ w: -1, i: -1, a: -1, r: -1 });
  // a pause keeps the windows (their pictures stay as they were); stopping, or the agent going, ends it
  const active = !!(on && ready && sid && st?.display === 'up' && (st.state === 'running' || st.state === 'paused'));
  useEffect(() => {
    if (!active) return undefined;
    sent.current = lord.vm.apps(sid, true);
    // the guest's screen as large as this display: its windows are never cut by a smaller one
    const [gw, gh] = appsGuestSize(display());
    lord.vm.resize(sid, gw, gh);
    seen.current = { w: -1, i: -1, a: -1, r: -1 };
    publish(dir, { dir, sid, name, mid, home, leave: onLeave, touch: onTouch, list: [], apps: [], wins: {}, closeRefused: {} });
    return () => {
      if (sent.current) lord.vm.apps(sid, false);
      sent.current = false;
      const ids = [...trackOf(dir).values()].map((x) => x.winId);
      tracks.delete(dir);
      for (const id of ids) wm.close(id, true);
      windowPixelIcons.set((m) => { const n = { ...m }; for (const id of ids) delete n[id]; return n; });
      guests.set((g) => { const n = { ...g }; delete n[dir]; return n; });
    };
  }, [active, sid]);
  // the picture's size and source can change under it (the guest took the new size); caps: what the guest's tools take
  const size = useRef('');
  useEffect(() => {
    if (!active) { size.current = ''; return; }
    // a new size (not the first): the crops wait for the guest's next list (model.js cropsStale)
    const key = `${st.w}x${st.h}`;
    const resizedAt = size.current && size.current !== key ? Date.now() : undefined;
    size.current = key;
    publish(dir, { gw: st.w, gh: st.h, media: st.media, name, caps: st.agent?.caps || 0, ...(resizedAt ? { resizedAt } : null) });
  }, [active, st?.w, st?.h, st?.media, name, st?.agent?.caps]);
  useEffect(() => {
    if (!active) return;
    if (st.guestAppsSeq !== seen.current.a) {
      seen.current.a = st.guestAppsSeq;
      const apps = guestAppItems(lord.vm.guestApps(sid));
      publish(dir, { apps });
      // kept for the launcher while the machine is off (guestlaunch.js, 6.12)
      saveGuestApps(dir, apps);
    }
    const listed = st.windowsSeq !== seen.current.w;
    if (listed) { seen.current.w = st.windowsSeq; publish(dir, { listedAt: Date.now() }); sync(dir, sid, mid, name, lord.vm.windows(sid), st.w, st.h); }
    // icons: for every window that has none yet (one opened from a later list than its icon came with, as after a
    // re-attach), and again for all when the guest's icons changed (model.js iconsToAsk)
    if (listed || st.iconsSeq !== seen.current.i) {
      seen.current.i = st.iconsSeq;
      const icons = {};
      for (const tr0 of iconsToAsk(trackOf(dir).values(), st.iconsSeq)) {
        const px = lord.vm.winIcon(sid, tr0.gid);
        if (px) { icons[tr0.winId] = px; tr0.icon = true; tr0.iconSeq = st.iconsSeq; }
      }
      if (Object.keys(icons).length) windowPixelIcons.set((m) => ({ ...m, ...icons }));
    }
  }, [active, st?.windowsSeq, st?.iconsSeq, st?.guestAppsSeq]);
  // a close the guest refused (its window runs as administrator in Windows): the windows' side says so
  useEffect(() => {
    if (!active || st.closeRefusedSeq === seen.current.r) return;
    seen.current.r = st.closeRefusedSeq;
    publish(dir, { closeRefused: closeRefusedOf(lord.vm.closeRefusals(sid)) });
  }, [active, st?.closeRefusedSeq]);
  return active;
}

// the guest's new list → LordOS windows opened, closed, minimized, restored or moved after the guest's
function sync(dir, sid, mid, name, list, gw, gh) {
  const have = trackOf(dir);
  const d = display(), k = guestScale(gw, gh, d);
  const plan = planWindows(list, have);
  publish(dir, { list });
  for (const gid of plan.close) {
    const x = have.get(gid);
    have.delete(gid);
    if (!x) continue;
    wm.close(x.winId, true);
    windowPixelIcons.set((m) => { if (!(x.winId in m)) return m; const n = { ...m }; delete n[x.winId]; return n; });
  }
  // a window the guest opens or brings back takes the front only while the person is in this machine; otherwise it goes
  // behind the window in front, which keeps the keyboard (model.js guestMayTakeFront: no focus stealing from a Terminal)
  const front = wm.focused();
  const keep = guestMayTakeFront(front ? wm.get(front) : null, dir) ? null : front;
  // a protected machine's guest windows are protected from their first frame, as its own window (meta.js isProtectedMachine, the same question everywhere)
  const prot = isProtectedMachine(dir, null, !!wm.get(guests.get()[dir]?.home)?.protected);
  // bottom first, so the guest's front window ends up in front here too; popups after every window, as their owners must
  // be here already (and shown for POPUP_OWNER_MS: model.js popupOwnerWait)
  const now = Date.now();
  let later = 0;
  const order = [...plan.open].reverse();
  for (const w of [...order.filter((v) => !isPopup(v)), ...order.filter(isPopup)]) {
    const instance = guestInstance(mid, w.id);
    const popup = isPopup(w);
    if (popup) {
      const wait = popupOwnerWait(w, have, now);
      if (wait > 0) later = Math.max(later, wait);
      if (wait !== 0) continue;               // its owner isn't one of the guest's windows shown here (long enough)
    }
    // no LordOS frame around it (csd): the content is the guest's window, its own title bar included
    const x = { gid: w.id, winId: 0, rect: w, minimized: false, asked: null, inset: { l: 0, t: 0, r: 0, b: 0 }, popup };
    const r = placeOf(x, w, sid, k, d, have);
    const args = { guestWin: { dir, gid: w.id }, guest: { machine: name, mid, app: w.app || w.title, key: (w.app || '').toLowerCase() || String(w.id) }, csd: true };
    const winId = popup ? wm.open('machines', { instance, frame: r, pip: r, protected: prot, args: { ...args, notice: true } })
      : wm.open('machines', { instance, frame: frameAround(r, x.inset), protected: prot, args });
    if (!winId) continue;
    x.winId = winId;
    x.shownAt = now;
    have.set(w.id, x);
  }
  // a popup held back for its owner's age: looked at again then, with the guest's list as it is by then
  if (later > 0) setTimeout(() => { const g = guests.get()[dir]; if (g?.sid === sid && tracks.get(dir) === have) sync(dir, sid, mid, name, g.list, gw, gh); }, later + 20);
  for (const w of plan.minimize) {
    const x = have.get(w.id);
    if (!x) continue;
    // the guest hid it right after a move this side asked for: brought back there, not minimized here
    if (minimizedByUs(x.askedAt, Date.now(), !!wm.get(x.winId)?.minimized)) { lord.vm.winAct(sid, w.id, 'restore'); continue; }
    x.minimized = true;
    wm.minimize(x.winId);
  }
  for (const w of plan.restore) { const x = have.get(w.id); if (x) { x.minimized = false; if (keep) wm.raise(x.winId); else wm.focus(x.winId); } }
  if (keep && wm.get(keep) && wm.focused() !== keep) wm.raise(keep);
  for (const w of plan.follow) {
    const x = have.get(w.id);
    if (!x) continue;
    const r = placeOf(x, w, sid, k, d, have);
    if (x.popup) wm.setPip(x.winId, r); else wm.setFrame(x.winId, frameAround(r, x.inset));
    x.followed = r;
  }
  for (const w of list) { const x = have.get(w.id); if (x) { x.rect = w; if (!w.minimized) x.minimized = false; } }
  // which LordOS window shows each guest window (the controller's Running rows: their icons, the one to bring forward)
  const wins = {};
  for (const [gid, x] of have) wins[gid] = x.winId;
  const was = guests.get()[dir]?.wins || {};
  if (Object.keys(was).length !== have.size || Object.keys(wins).some((k) => was[k] !== wins[k])) publish(dir, { wins });
}

// A guest window brought to the front from the Running list: its LordOS window (focused, brought back if minimized: the
// guest's window follows, as from the Dock); one minimized in the guest before apps mode began has none yet, so the guest
// is asked to bring it back and its window opens from the guest's next list
export function focusGuest(dir, gid) {
  const g = guests.get()[dir];
  const winId = trackOf(dir).get(gid)?.winId || 0;
  if (winId) { wm.focus(winId); return; }
  if (g?.sid) { lord.vm.winAct(g.sid, gid, 'restore'); lord.vm.winAct(g.sid, gid, 'focus'); }
}
// A guest window closed from the Running list: asked of the guest, as the window's own close button does (it may ask
// about unsaved work); its LordOS window goes once the guest's list says so. The row says "Closing…" meanwhile, and why
// not when the window stays (g.closes, model.js closeView): the guest may refuse, e.g. a Windows window that runs as
// administrator. A refusal the guest reports goes in g.closeRefused (gid → { reason: 'elevated' | '', at }); nothing fills
// it until the guest's tools report refusals, and until then the row's note comes after CLOSE_WAIT_MS.
export function closeGuest(dir, gid) {
  const g = guests.get()[dir];
  if (!g?.sid) return;
  publish(dir, { closes: closeStart(closePrune(g.closes, g.list), gid, Date.now()) });
  lord.vm.winAct(g.sid, gid, 'close');
}
// One of the guest's apps opened (lord.vm.launch sends only a token the guest listed itself), at most once while it waits
// for its window (model.js launchPending: a new window of that app, or LAUNCH_WAIT_MS): a window that opens where the
// person doesn't look must not lead to the app opened six times. True when it was sent.
export function launchGuest(dir, a) {
  const g = guests.get()[dir];
  if (!g?.sid || !a?.token) return false;
  const now = Date.now();
  if (launchPending(g.launches?.[a.token], g.list, now)) return false;
  publish(dir, { launches: launchStart(launchPrune(g.launches, g.list, now), a, g.list, now) });
  lord.vm.launch(g.sid, a.token);
  return true;
}

// The Applications menu's items: the guest's windows (Running: a click brings one to the front), then the guest's apps,
// each launched in the guest (lord.vm.launch sends only a token the guest listed itself). The section's title is a
// disabled row: every theme's menu draws those.
export function appsMenuItems(g) {
  const running = runningWindows(g?.list);
  const head = running.length ? [{ label: tr('machines.apps.running'), disabled: true },
    ...running.map((w) => ({ label: w.title || tr('machines.apps.untitled'), checked: w.focused, onClick: () => focusGuest(g.dir, w.id) })),
    '-', { label: tr('machines.apps.launch'), disabled: true }] : [];
  if (!g?.apps?.length) return [...head, { label: tr('machines.apps.noApps'), disabled: true }];
  return [...head, ...g.apps.map((a) => ({ label: a.name, onClick: () => launchGuest(g.dir, a) }))];
}

// a guest window over the whole of the guest's screen (maximized there): square corners, as the guest draws them
const full = (w, g) => !!w && !!g && w.x <= 0 && w.y <= 0 && w.w >= (g.gw || 0) && w.h >= (g.gh || 0) - 64;

// One guest window as a LordOS window: its part of the picture, the pointer and keyboard to the guest, and what the
// person does to the window asked of the guest
export function GuestWindow({ dir, gid }) {
  const { id: winId, focused } = useAppWindow();
  const g = useStore(guests, (x) => x[dir] || null);
  const me = g?.list?.find((w) => w.id === gid) || null;
  const box = useRef(null);
  const buttons = useRef(new Set());
  const wheel = useRef(0);
  const held = useRef(0);          // a press held back for a new clipboard offer: its release waits until after it
  const anchor = useRef(null);     // while a button is held: the box and crop at the press (model.js anchorPoint)
  const gref = useRef(g);
  gref.current = g;
  const meRef = useRef(me);
  meRef.current = me;
  const minimized = useStore(windows, (ws) => !!ws.find((w) => w.id === winId)?.minimized);
  // Hands (docs/HANDS.md, "A virtual machine"): a guest's window in apps mode is its machine's (handsvm.js)
  const handsOk = useHandsVm(winId, dir, g?.name || '', !!wm.get(winId)?.protected);
  // the Applications menu's Running rows, set again only when they change (not on every move of a window)
  const running = runningKey(runningWindows(g?.list));
  const title = me ? (me.title || me.app || '') : '';
  // the guest's title, with the machine's name: a guest's window is always told apart from this computer's (7.2)
  useEffect(() => { if (g) wm.setTitle(winId, tr('machines.apps.windowTitle', { title, machine: g.name || '' })); }, [title, g?.name]);
  useEffect(() => wm.setCloseGuard(winId, () => {
    const s = gref.current;
    // closing asks the guest's window to close (it may ask about unsaved work); it goes once the guest's list says so
    if (s?.sid && meRef.current) { lord.vm.winAct(s.sid, gid, 'close'); return false; }
    return true;
  }), [winId]);
  useEffect(() => {
    if (!g) return;
    wm.setMenus(winId, [
      { label: tr('machines.apps.menu'), items: appsMenuItems(g) },
      { label: g.name || tr('machines.title'), items: [{ label: tr('machines.apps.leave'), onClick: () => g.leave?.() }] },
    ]);
  }, [g?.apps, g?.name, running]);
  // in front: the machine is in use (the clipboard's gate)
  useEffect(() => {
    if (!focused) return undefined;
    guestFocus.set((f) => ({ ...f, [dir]: winId }));
    return () => guestFocus.set((f) => { if (f[dir] !== winId) return f; const n = { ...f }; delete n[dir]; return n; });
  }, [focused]);
  // focus: the guest's window comes to the front in the guest too
  useEffect(() => { if (focused && g?.sid && me && !me.focused) lord.vm.winAct(g.sid, gid, 'focus'); }, [focused]);
  // minimized here (the Dock, the window's button) or brought back: the guest does the same
  useEffect(() => {
    if (!g?.sid || !me) return;
    if (minimized && !me.minimized) lord.vm.winAct(g.sid, gid, 'minimize');
    else if (!minimized && me.minimized) lord.vm.winAct(g.sid, gid, 'restore');
  }, [minimized]);
  // moved or resized here: the guest's window follows (measured, as the theme's frame decides where the content is)
  useEffect(() => {
    let lastBox = null, stableAt = 0;
    const timer = setInterval(() => {
      const s = gref.current, w = meRef.current, n = box.current;
      const x = s && trackOf(dir).get(gid);
      if (!s?.sid || !w || !n || !x || w.minimized || !s.gw) return;
      const [lx, ly, lw, lh] = lord.getLayout(n.id);
      if (!(lw > 0) || !(lh > 0)) return;
      const d = display(), k = guestScale(s.gw, s.gh, d);
      const here = { x: lx, y: ly, w: lw, h: lh };
      if (!x.measured && !x.popup) {
        // first look: the theme's chrome around the content, then the content put where the guest's window is
        const f = wm.get(winId);
        if (!f) return;
        x.measured = true;
        x.inset = { l: lx - f.x, t: ly - f.y, r: f.x + f.w - (lx + lw), b: f.y + f.h - (ly + lh) };
        const at = placeOf(x, w, s.sid, k, d, trackOf(dir));
        if (!nearRect(here, at)) wm.setFrame(winId, frameAround(at, x.inset));
        return;
      }
      const want = placeOf(x, w, s.sid, k, d, trackOf(dir));
      if (!lastBox || !nearRect(here, lastBox, 0)) { lastBox = here; stableAt = Date.now(); return; }
      if (Date.now() - stableAt < 120) return;
      if (nearRect(here, want) || (x.followed && nearRect(here, x.followed))) return;
      // never a place outside the guest's one screen (another monitor, HiDPI or not): the guest's window stays inside it,
      // and this window keeps where it was put (model.js guestPlace)
      const { ask: r, off } = guestPlace(here, k, d, s.gw, s.gh);
      x.off = off;
      if (x.asked && nearRect(r, x.asked)) {
        // asked already; the guest kept its window where it was (its minimum size, maximized): back to where it is
        if (guestKept(x.asked, x.askedAt, w, Date.now())) { x.asked = null; x.off = null; x.followed = toHostRect(w, k, d); wm.setFrame(winId, frameAround(x.followed, x.inset)); }
        return;
      }
      if (nearRect(r, w)) { x.followed = here; return; }      // the guest's window is there already (clamped): nothing to ask
      x.asked = r;
      x.askedAt = Date.now();
      lord.vm.winAct(s.sid, gid, 'move', r.x, r.y, r.w, r.h);
    }, 50);
    return () => clearInterval(timer);
  }, [winId]);
  // the keyboard while this window is in front; everything held is let go of when it isn't
  useEffect(() => {
    if (!focused || !g?.sid) return undefined;
    const sid = g.sid;
    // each key asks whether this window has the keyboard now (wm.hasKeyboard; model.js guestKeys): never a key typed in
    // another window, a search or a system prompt; a release only for a press that went to the guest
    const gk = guestKeys({ send: (c, v) => lord.vm.key(sid, c, v), owns: () => wm.hasKeyboard(winId), release: () => lord.vm.release(sid) });
    // while the clipboard's bar asks, the keys are the bar's; while a menu of ours is open (the status item's search), the menu's
    const ka = addListener('keydown', (e) => { if (!(e.code > 0) || gref.current?.ask || menus.open > 0) return; touchHands(winId); if (gk.down(e.code)) e.preventDefault?.(); });
    const kb = addListener('keyup', (e) => { gk.up(e.code); });
    // a drag that started on this window (the guest's own title bar, a selection) goes on wherever the pointer goes,
    // mapped as at the press: the guest moves its window and this one follows it a moment later
    const km = addListener('pointermove', (e) => {
      const s = gref.current;
      if (!buttons.current.size || !anchor.current || !s?.gw) return;
      const q = anchorPoint(e.x, e.y, anchor.current, s.gw, s.gh);
      if (q) lord.vm.motion(sid, q[0], q[1]);
    });
    const kc = addListener('pointerup', (e) => {
      if (!buttons.current.has(e.button)) return;
      buttons.current.delete(e.button);
      if (!buttons.current.size) anchor.current = null;
      const wait = held.current - Date.now(), b = e.button;
      if (wait > 0) setTimeout(() => lord.vm.button(sid, b, 0), wait + 10); else lord.vm.button(sid, b, 0);
    });
    return () => { ka(); kb(); km(); kc(); lord.vm.release(sid); buttons.current.clear(); anchor.current = null; };
  }, [focused, g?.sid]);
  const at = (e) => (box.current && me && g?.gw ? cropPoint(e.x, e.y, lord.getLayout(box.current.id), cropOf(me, trackOf(dir).get(gid)?.cap), g.gw, g.gh) : null);
  // files dragged from Files onto this window (7.2.1): copied into the machine as any drop (transfer folder or agent's
  // way, SHA-256 checked), then the guest's tools hand them to this window: into the folder an Explorer window shows,
  // dropped on a window that takes files, or on the clipboard to paste. Only files, at most AG_PLACE_MAX at once
  const sent = useRef(new Set());
  const drop = useFilesDrop({
    onDrop: ({ files }, how) => {
      const s = gref.current, w = meRef.current;
      if (!s?.sid || !w || !files.length) return;
      if (!(s.caps & AGENT_CAPS.place)) { notify({ app: 'machines', label: tr('machines.title'), title: tr('machines.apps.dropCant'), body: '', sound: false }); return; }
      const box0 = box.current ? lord.getLayout(box.current.id) : null;
      const pt = (Number.isFinite(how?.x) && box0 && cropPoint(how.x, how.y, box0, cropOf(w, trackOf(dir).get(gid)?.cap), s.gw, s.gh)) || [w.x + Math.floor(w.w / 2), w.y + Math.floor(w.h / 2)];
      const plan = placeBatch(files, w.id, pt);
      if (plan.left) notify({ app: 'machines', label: tr('machines.title'), title: tr('machines.apps.dropMany', { count: plan.items.length }), body: '', sound: false });
      const refused = [];
      for (const it of plan.items) {
        const id = lord.vm.sendFile(s.sid, it.path, { place: it.place });
        if (id) sent.current.add(id); else refused.push(it.path.split('/').pop());
      }
      if (refused.length) notify({ app: 'machines', label: tr('machines.title'), title: tr('machines.drop.refused', { name: refused.join(', ') }), body: '', sound: false });
    },
  });
  // this window's drops still copying (the machine's window publishes them), as a line at its bottom
  const line = copyLine((g?.copies || []).filter((f) => sent.current.has(f.id)));
  // with a button held the drag's own listener above sends the motion (anchored); a move over the window otherwise
  const move = (e) => { touchHands(winId); if (buttons.current.size && anchor.current) return; const q = g?.sid && at(e); if (q) lord.vm.motion(g.sid, q[0], q[1]); };
  const down = (e) => {
    touchHands(winId);
    if (trackOf(dir).get(gid)?.popup) e.stopPropagation?.();     // a popup's own frame (picture-in-picture) would start a drag
    if (!g?.sid || g.ask) return;     // the clipboard's bar is asking: its clicks are its own
    // a click on the machine: its clipboard's gate opens and the guest gets the offer; a click that just carried a new
    // clipboard in waits a moment, as on the machine's window, so a right-click's Paste finds it there
    const fresh = !!g.touch?.();
    move(e);
    if (!buttons.current.size && box.current && me) anchor.current = { box: lord.getLayout(box.current.id), crop: cropOf(me, trackOf(dir).get(gid)?.cap) };
    buttons.current.add(e.button);
    const sid = g.sid, b = e.button;
    if (fresh) { held.current = Date.now() + CLIP_HOLD_MS; setTimeout(() => lord.vm.button(sid, b, 1), CLIP_HOLD_MS); }
    else lord.vm.button(sid, b, 1);
  };
  const onWheel = (e) => {
    if (!g?.sid) return;
    move(e);
    const [n, rest] = wheelSteps(wheel.current, e.deltaY || 0, !!e.precise);
    wheel.current = rest;
    if (n) lord.vm.wheel(g.sid, n, 0);
  };
  // the crops wait for the guest's list after a change of the picture's size (they'd show a wrong part of it)
  const stale = !!g && cropsStale(g.resizedAt, g.listedAt, Date.now());
  const [, redraw] = useState(0);
  useEffect(() => { if (!stale) return undefined; const t0 = setTimeout(() => redraw((x) => x + 1), STALE_MS + 20); return () => clearTimeout(t0); }, [stale, g?.resizedAt]);
  if (!g || !me) {
    return (
      <View style={{ flex: 1, alignItems: 'center', justifyContent: 'center', backgroundColor: '#111' }}>
        <Text style={{ fontSize: 13, color: '#bbb' }}>{tr('machines.apps.gone')}</Text>
      </View>
    );
  }
  return (
    <View ref={box} {...drop.props} onMouseDown={down} onMouseMove={move} onWheel={onWheel} handsDeny={!handsOk || undefined}
      accessibilityLabel={tr('machines.hands.screen', { name: g.name || '' })} style={{ flex: 1, backgroundColor: '#000', ...(trackOf(dir).get(gid)?.popup || full(me, g) ? null : { borderRadius: 8, overflow: 'hidden' }) }}>
      {g.media && !stale ? <MediaView media={g.media} crop={cropOf(me, trackOf(dir).get(gid)?.cap)} style={{ flex: 1 }} /> : null}
      {focused && g.ask ? <ClipAskBar ask={g.ask} onAnswer={(yes) => g.askAnswer?.(yes)} /> : null}
      {line ? (
        <View style={{ position: 'absolute', left: 8, right: 8, bottom: 8, alignItems: 'center', pointerEvents: 'none' }}>
          <View style={{ paddingHorizontal: 12, paddingVertical: 6, borderRadius: 10, backgroundColor: 'rgba(28,28,33,0.94)' }}>
            <Text style={{ fontSize: 12, color: '#f2f2f5', textAlign: 'start' }}>{tr(line.fast ? 'machines.drop.copyingFast' : 'machines.drop.copying', { name: line.name, pct: line.pct })}</Text>
          </View>
        </View>
      ) : null}
      <FilesDropHint over={drop.over} title={drop.over && (drop.over.files.length ? tr('machines.apps.dropTitle') : tr('machines.drop.none'))}
        note={drop.over && drop.over.files.length ? tr('machines.apps.dropNote') : ''} />
    </View>
  );
}
