// desktopmodel.js — Desktops as plain data, with no runtime or React (so it can be unit tested with
// node: server/tests/desktop_model_test.mjs). The runtime parts are sdk/windows.js (the stores and
// wm.*), sdk/desktops.js (switching, persistence, the animation) and sdk/overview.jsx.
//
// A desktop is a stable number; `list` is their order on screen and `active` the one showing. A
// window carries w.desktop. Everything that decides what is shown, what is in front and who has the
// keyboard goes through the functions here, so a window on a hidden desktop has one definition.
//
// Picture-in-picture is sticky: it shows on every desktop and never counts as the front window.

export const MAX_DESKTOPS = 9;
export const FIRST_DESKTOP = 1;

// ---- full screen in its own desktop (transient desktops, docs/DESKTOPS.md "Full screen") ----
//
// A LordOS window put full screen with Settings → Desktop & Dock → "Full screen in its own desktop" on gets a desktop of
// its own, right after the one it came from (its home): a transient desktop. Its id is negative, so it never meets a
// kept desktop's id (those are 1, 2, …) and anything that names desktops by position (the count, the names, session
// restore, a theme switch, Settings) never sees it: `list` (sdk/windows.js desktopList) holds only kept desktops, and
// the strip (stripOrder) is that list with each transient desktop placed after its home. It is never saved, and it goes
// when its window leaves full screen, closes or moves to another desktop; the window goes back to its home and frame
// (it never lost its frame: a full-screen window keeps x, y, w and h).
//
// Desktops switch on every display together, so a transient desktop shows its window on that window's display only;
// every other display keeps showing its home desktop's windows (views below), as if the person were still there.
export const MAX_TRANSIENT = 9;
export const isTransient = (id) => Number.isInteger(id) && id < 0;
// A new transient desktop's id: below every one in use (records: [{ id, win, home }]).
export const nextTransientId = (records) => Math.min(0, ...(records || []).map((r) => r.id)) - 1;
// The desktop a transient desktop belongs to (its home), else the id itself.
export function homeOf(records, id) {
  if (!isTransient(id)) return id;
  const r = (records || []).find((x) => x.id === id);
  return r ? r.home : id;
}
// The order on screen: the kept desktops, each followed by its transient desktops in the order they were made. A
// transient desktop whose home is gone (it can't be: closing a desktop moves its transients along) goes at the end.
export function stripOrder(list, records) {
  const rs = (records || []).filter((r) => isTransient(r.id));
  if (!rs.length) return list;
  const out = [];
  for (const id of list) { out.push(id); for (const r of rs) if (r.home === id) out.push(r.id); }
  for (const r of rs) if (!out.includes(r.id)) out.push(r.id);
  return out;
}
// The kept desktops of a strip (what is counted, named and saved).
export const keptOf = (strip) => (strip || []).filter((id) => !isTransient(id));
// A kept desktop's position among the kept ones, for a transient desktop its home's (session restore and a theme switch
// save positions: a window full screen comes back on the desktop it came from). -1 when not there.
export const keptIndex = (list, records, id) => list.indexOf(homeOf(records, id));
// Closing kept desktop `id` sends its windows to `target`: its transient desktops follow them there.
export const rehome = (records, id, target) => (records || []).map((r) => (r.home === id ? { ...r, home: target } : r));
// Reordering in the Overview's strip (a kept desktop dragged to `slot` of the strip): its new position in the kept list.
export function keptSlot(strip, id, slot) {
  const moved = moveDesktopTo(strip, id, slot);
  return keptOf(moved).indexOf(id);
}

// What each transient desktop shows besides its own window: transient id → { home, rect, win } (rect: the display its
// window covers; win: that window, which is on it from the moment the desktop exists, before its w.desktop says so). sdk/windows.js keeps it in step with its records and the displays; a plain module value so that every rule
// below (onDesktop and all that uses it) reads it with no new argument.
let views = new Map();
export function setTransientViews(m) { views = m instanceof Map ? m : new Map(); }
export const transientViews = () => views;
// Most of the window's own frame on rect (the rule of the runtime's displayFor, for one display).
const mostlyOn = (w, r) => {
  const ix = Math.max(0, Math.min(w.x + w.w, r.x + r.w) - Math.max(w.x, r.x));
  const iy = Math.max(0, Math.min(w.y + w.h, r.y + r.h) - Math.max(w.y, r.y));
  return w.w > 0 && w.h > 0 && ix * iy * 2 > w.w * w.h;
};

export const onDesktop = (w, active) => {
  if (w.pip) return true;
  const d = w.desktop ?? FIRST_DESKTOP;
  if (d === active) return true;
  // a transient desktop in view: the other displays keep their home desktop's windows (never a full-screen one)
  const v = views.size && isTransient(active) ? views.get(active) : null;
  if (v && v.win != null && w.id === v.win) return true;
  return !!v && d === v.home && !w.fullscreen && !w.args?.fullscreenRect && !!v.rect && !mostlyOn(w, v.rect);
};
// the window is out of sight: minimized, or on a desktop that isn't showing
export const windowHidden = (w, active) => !w || !!w.minimized || !onDesktop(w, active);

// The windows the theme frames on this desktop (fullscreen and picture-in-picture are the SDK's).
export const visibleOn = (list, active) => list.filter((w) => !w.minimized && !w.fullscreen && !w.pip && onDesktop(w, active));

// ---- Stacking and focus (always on top, docs/WINDOWS.md "Always on top") ----
// The window list is in the order the windows were brought forward (the last one is the most recent): that order
// decides who has the keyboard (focusedOn). What is drawn over what is that order split into layers: a window may be
// kept below the others (w.layer 'below'), normal, or always on top ('above'), and inside a layer the most recent is
// on top. So the window with the keyboard can be a normal one under an always-on-top one, and clicking a normal
// window brings it forward within the normal layer only. A dialog (args.parent) is in the highest layer of its own
// and its owners', so it never goes under the window it belongs to.
//
// Over the theme's tree, in order (docs/LAYERS.md): picture-in-picture windows and a Linux app's own notification
// popups (FloatingWindows, the `floating` layer, never the front window), then a fullscreen window (also `floating`,
// drawn after picture-in-picture), the shell's layers (Dock, menu bar, menus, sheets, prompts) and Screenshots' area
// selection (`capture`, above every layer); Screenshots' toolbar is a bare picture-in-picture window. A fullscreen
// Linux app is presented above all of it, and the menus of Linux apps (xdg_popup, X override-redirect) are painted
// by the compositor above everything. An always-on-top window is therefore over every normal window, never over a
// fullscreen one or the shell.
export const cleanLayer = (l) => (l === 'above' || l === 'below' ? l : null);
export const ownLayer = (w) => (w?.layer === 'above' ? 1 : w?.layer === 'below' ? -1 : 0);
export const layerName = (n) => (n > 0 ? 'above' : n < 0 ? 'below' : null);
// -1, 0 or 1: the window's own layer, or its owners' when higher (a dialog of an always-on-top window), at most 8 up
// (a loop of parents ends). byId: id → window, for the owners.
export function layerOf(w, byId) {
  let best = -2;
  for (let i = 0, x = w; x && i < 8; i++) {
    best = Math.max(best, ownLayer(x));
    x = x.args?.parent && byId ? byId.get(x.args.parent) : null;
  }
  return best < -1 ? 0 : best;
}
// The list in drawing order, bottom to top: by layer, and inside each the list's own order (stable).
// all: every window, so a dialog finds its owner even when only part of the list is stacked.
export function stackOrder(list, all = list) {
  if (!list.some((w) => w.layer || w.args?.parent)) return list;
  const byId = new Map(all.map((w) => [w.id, w]));
  const rank = new Map(list.map((w) => [w, layerOf(w, byId)]));
  if (![...rank.values()].some((r) => r)) return list;
  return list.map((w, i) => [w, i]).sort((a, b) => rank.get(a[0]) - rank.get(b[0]) || a[1] - b[1]).map(([w]) => w);
}
// A window that asked to be left out of the pager (X11 _NET_WM_STATE_SKIP_PAGER): not in the Overview nor in its
// desktop miniatures.
export const inPager = (w) => !w?.args?.skipPager;

// What the theme keeps in its tree, in stacking order (stackOrder). A LordOS app minimized or on a hidden desktop
// stays mounted (and display: none, WindowShell), so it keeps its state, unsaved text included. A Linux
// window has its state in its own process, and with no node it can't be reached or painted. In the
// overview, the minimized windows of this desktop are shown too, and a window left out of the pager isn't drawn.
// leaving: the desktop the CPU path's cube is turning away (sdk/cubeflat.js, a quarter of a second): its Linux windows
// stay mounted so its face shows them folding away. They stay parked (surfaceState: the keyboard rules don't change).
export function mountedOn(list, active, overview = false, leaving = null) {
  return stackOrder(list.filter((w) => {
    if (w.fullscreen || w.pip) return false;
    if (!w.args?.surface) return true;
    if (!overview && leaving != null && leaving !== active && !w.minimized && (w.desktop ?? FIRST_DESKTOP) === leaving) return true;
    return onDesktop(w, active) && (overview ? inPager(w) : !w.minimized);
  }), list);
}

// In the overview a minimized surface window may have nothing to draw: an X11 window is iconic, and only
// a Wayland app keeps its last buffer. So a placeholder goes behind the body: what the window does have
// covers it, and otherwise it is seen. A LordOS app in the session has its body, and the clear parts of
// that body would show the placeholder through it.
export const overviewPlaceholder = (w, inOverview) => !!inOverview && !!w.minimized && !!w.args?.surface;

// The front window of a desktop (windows are ordered bottom to top). Never a window of another
// desktop, and never picture-in-picture, which floats over all of them with no keyboard.
export function focusedOn(list, active) {
  for (let i = list.length - 1; i >= 0; i--) {
    const w = list[i];
    if (!w.minimized && !w.pip && onDesktop(w, active)) return w;
  }
  return null;
}

// Which Linux surface gets the Wayland keyboard (sdk/wayland.js). 0 with a shell surface open, or
// when the front window of the showing desktop isn't a Linux one: never another desktop's.
export function keyboardSurface(list, active, shellBusy, surfaceOf) {
  const top = shellBusy ? null : focusedOn(list, active);
  return top ? surfaceOf(top.id) : 0;
}

// The same rule for a LordOS window (wm.hasKeyboard): true only for the front window of the showing desktop, and
// never while a shell surface takes the keyboard (search, the launcher, a sheet, a system prompt). Key listeners
// (runtime addListener) are the whole session's, so a window that forwards keys elsewhere (Machines' guest) asks this
// at each key, not a focus flag kept from its last render: a fullscreen window and the window under it were both
// "focused" before this rule, and a password typed in another app or a system prompt reached a virtual machine.
export function keyboardWindow(list, active, shellBusy) {
  const top = shellBusy ? null : focusedOn(list, active);
  return top ? top.id : null;
}

// A request from a Linux app that would bring its window forward (moving, resizing, the window menu).
// These come from the app, so a window on a hidden desktop doesn't get to change the desktop.
export const acceptsAppRequest = (w, active) => !!w && onDesktop(w, active);

// xdg-activation (server/src/wl/xdgact.c): a granted token means the person asked (LordOS launched it,
// or the app in front handed it over), so the window comes forward, its desktop too. Any other request
// never takes the focus: the window only asks for attention, unless it is already in front.
export function activationOutcome(w, focusedId, granted) {
  if (!w) return null;
  if (granted) return 'focus';
  return w.id === focusedId ? null : 'attention';
}

// The compositor's view of a Linux window: parked = on a hidden desktop. It loses the keyboard and any
// fullscreen until it comes back. X11 windows go iconic for both, so X's stacking can't catch the pointer.
export function surfaceState(w, active) {
  const parked = !onDesktop(w, active);
  return { maximized: !!w.maximized, parked, iconic: !!w.minimized || parked };
}

// The Linux windows nothing of which is on screen though they are on the showing desktop: each wholly inside an
// opaque window drawn over it (in stackOrder). lord-server then paces them once a second and tells them
// "suspended" (wl_set_covered), so a web app behind another window stops drawing. frameOf(w) is the window's rect as
// drawn (a maximized one fills its work area); opaqueOf(w) says it hides what is under it: a LordOS window whose app
// isn't transparent, or a web app's window. Any other Linux window may draw with transparency, so it never covers.
// Nothing is covered in the overview, which shows every window.
export function coveredIds(list, active, overview, frameOf, opaqueOf) {
  const out = new Set();
  if (overview) return out;
  const vis = stackOrder(visibleOn(list, active), list);
  const inside = (a, b) => !!a && !!b && b.w > 0 && b.h > 0 && a.x <= b.x && a.y <= b.y && a.x + a.w >= b.x + b.w && a.y + a.h >= b.y + b.h;
  for (let i = 0; i < vis.length - 1; i++) {
    const w = vis[i];
    if (!w.args?.surface) continue;
    const r = frameOf(w);
    for (let j = i + 1; j < vis.length; j++) if (opaqueOf(vis[j]) && inside(frameOf(vis[j]), r)) { out.add(w.id); break; }
  }
  return out;
}

// None of the windows `ids` is on screen: each one missing, minimized, on a hidden desktop or wholly inside an opaque
// window drawn over it (in stackOrder; frameOf and opaqueOf as for coveredIds). A full-screen or picture-in-picture
// window of the list is on screen while its desktop shows (pip: always). Everything shows in the overview. Machines
// takes a guest's picture less often then (server/src/vm/vmpace.h).
export function outOfSight(list, active, overview, ids, frameOf, opaqueOf) {
  const want = new Set(ids || []);
  const inside = (a, b) => !!a && !!b && b.w > 0 && b.h > 0 && a.x <= b.x && a.y <= b.y && a.x + a.w >= b.x + b.w && a.y + a.h >= b.y + b.h;
  const vis = stackOrder(visibleOn(list, active), list);
  for (const w of list) {
    if (!want.has(w.id) || windowHidden(w, active)) continue;
    if (overview || w.fullscreen || w.pip) return false;
    const i = vis.findIndex((x) => x.id === w.id);
    if (i < 0) return false;
    const r = frameOf(w);
    let covered = false;
    for (let j = i + 1; j < vis.length && !covered; j++) covered = opaqueOf(vis[j]) && inside(frameOf(vis[j]), r);
    if (!covered) return false;
  }
  return true;
}

// A Linux app's own notification popup (docs/WAYLAND.md, "Notifications of Linux apps"). Chromium and
// Electron draw their notifications themselves when they find no notification service on the session bus
// (none there, no bus at all, or the feature turned off), each one an xdg toplevel with no app id, no
// title and no parent, which they can neither place nor mark as "no focus". Taken as a normal window it
// opened in the middle, in front, with the keyboard, one on top of the other. So such a window floats as
// picture-in-picture does: above the windows, on every desktop, never the front window (the keyboard
// stays where it was), in the top corner of the work area. A real window has an app id or a title; one
// that gets a title later goes back to being a normal window (sdk/wayland.js).
// Only notification-sized: a nameless window bigger than this is a normal window, so no app can float a large
// surface above everything (to cover the screen and take its clicks) by leaving its name empty.
// Where a new window opens: `base` (its frame with no cascade, centred), moved down and right by a step of the
// cascade, inside the work area. The step used to be the count of open windows alone, so two windows opened while that
// count was the same landed on the very same spot (a second Android app: its loading window had come and gone, QA
// 2026-12-13 O-2). It still starts at that count's step (`n`), and goes on to the next one while a window already
// has its corner there. others: the frames of the windows that show ({ x, y }).
// Every step of the cascade taken (a sixth Android window with five open: it landed exactly on the fifth, QA Round 8
// C-2): the cascade starts again one step to the end side (`round` r moves it r steps right, a title bar's width of
// each window under it still shows), as many rounds as it has steps. All of those taken too, or squeezed onto each
// other by the work area: the spot farthest from every corner already there, so no two windows share one while the
// area has room for another.
export const CASCADE_STEP = 24, CASCADE_SLOTS = 5, CASCADE_NEAR = 8;
// step, slots: the cascade's own (a Linux window's 24 px and 5 steps by default; a LordOS app's 30 and 6).
export function cascadeSpot(base, n, others, area, step = CASCADE_STEP, slots = CASCADE_SLOTS) {
  const CASCADE_STEP_ = step > 0 ? step : CASCADE_STEP, CASCADE_SLOTS_ = slots >= 1 ? Math.trunc(slots) : CASCADE_SLOTS;
  const at = (i, round = 0) => {
    const x = base.x + (i + round) * CASCADE_STEP_, y = base.y + i * CASCADE_STEP_;
    return { x: Math.round(Math.max(area.x, Math.min(x, area.x + area.w - base.w))), y: Math.round(Math.max(area.y, Math.min(y, area.y + area.h - base.h))) };
  };
  const list = (others || []).filter(Boolean);
  const taken = (p) => list.some((o) => Math.abs(o.x - p.x) < CASCADE_NEAR && Math.abs(o.y - p.y) < CASCADE_NEAR);
  const first = ((Math.trunc(Number(n)) || 0) % CASCADE_SLOTS_ + CASCADE_SLOTS_) % CASCADE_SLOTS_;
  let best = null, bestGap = -1;
  for (let r = 0; r < CASCADE_SLOTS_; r++) {
    for (let k = 0; k < CASCADE_SLOTS_; k++) {
      const p = at((first + k) % CASCADE_SLOTS_, r);
      if (!taken(p)) return p;
      // how near its nearest corner is (the larger, the more of each window shows)
      const gap = Math.min(...list.map((o) => Math.max(Math.abs(o.x - p.x), Math.abs(o.y - p.y))));
      if (gap > bestGap) { best = p; bestGap = gap; }
    }
  }
  return best || at(first);
}

export const NOTICE_MAX_W = 480, NOTICE_MAX_H = 300;
export const isNoticeWindow = (d) => !!d && !d.x11 && !d.appId && !d.title && !d.parent && !d.dialog && !d.modal &&
  (Math.round(d.width) || 0) <= NOTICE_MAX_W && (Math.round(d.height) || 0) <= NOTICE_MAX_H;

// A Linux (or Android) window whose app changed its own size after it showed (sdk/wayland.js 'geometry'): the frame
// follows the app, but never past the work area of its display. On an axis where the app asks for the area's whole
// side or more, the frame takes that side, and when its size on that axis changes with it, it starts at the area's
// edge, so no part of it is under the Dock, the taskbar or a bar; the app is then told the size that fits (and an
// Android app's task resized to it, hook N2). An axis whose size stays as it was keeps its place (a window the person
// put partly off the screen is not brought back because the other axis changed).
// frame: the window's now { x, y, w, h }; want: { w, h } the size the app has, with the theme's frame around it;
// area: the work area { x, y, w, h }. → the new frame, or null when nothing changes (within a pixel).
// (QA 2026-12-13, N-2: an Android app that opens at the size of Android's whole display, VLC, had its frame grown to
// that size plus the title bar: its bottom buttons lay under the Dock.)
export function ownSizeFrame(frame, want, area) {
  if (!frame || !want || !(want.w > 0) || !(want.h > 0)) return null;
  const a = area && area.w > 0 && area.h > 0 ? area : null;
  const w = Math.round(a ? Math.min(want.w, a.w) : want.w), h = Math.round(a ? Math.min(want.h, a.h) : want.h);
  const dw = Math.abs(frame.w - w) > 1, dh = Math.abs(frame.h - h) > 1;
  if (!dw && !dh) return null;
  const x = a && dw && want.w >= a.w ? a.x : frame.x, y = a && dh && want.h >= a.h ? a.y : frame.y;
  return { x, y, w: dw ? w : frame.w, h: dh ? h : frame.h };
}

// Where a notice popup goes: the top corner of the work area at the end of the reading direction (right,
// or left in right-to-left languages), below the ones already there (others: their frames) while it fits,
// else back at the top. Never larger than the area.
export const NOTICE_MARGIN = 12;
export function noticeFrame(area, others, width, height, rtl = false) {
  const w = Math.max(1, Math.min(Math.round(width) || 1, NOTICE_MAX_W, area.w - 2 * NOTICE_MARGIN));
  const h = Math.max(1, Math.min(Math.round(height) || 1, NOTICE_MAX_H, area.h - 2 * NOTICE_MARGIN));
  const x = rtl ? area.x + NOTICE_MARGIN : area.x + area.w - NOTICE_MARGIN - w;
  let y = area.y + NOTICE_MARGIN;
  for (const o of others || []) {
    if (!o || o.x + o.w <= area.x || o.x >= area.x + area.w || o.y < area.y || o.y >= area.y + area.h) continue;
    y = Math.max(y, o.y + o.h + NOTICE_MARGIN / 2);
  }
  if (y + h > area.y + area.h - NOTICE_MARGIN) y = area.y + NOTICE_MARGIN;
  return { x, y, w, h };
}

// The window an app comes back with: on this desktop if it has one, a visible one before a minimized
// one, else the top one of any desktop (focusing that one switches desktop).
export function pickWindow(wins, active) {
  const here = wins.filter((w) => onDesktop(w, active));
  const from = here.length ? here : wins;
  return [...from].reverse().find((w) => !w.minimized) || from[from.length - 1] || null;
}

export function addDesktop(state) {
  if (state.list.length >= MAX_DESKTOPS) return { state, id: null };
  const id = Math.max(0, ...state.list) + 1;
  return { state: { ...state, list: [...state.list, id] }, id };
}

// The desktop whose windows move in when `id` closes: the next one, or the previous for the last.
export function nextDesktop(list, id) {
  const i = list.indexOf(id);
  if (i < 0) return null;
  if (i + 1 < list.length) return list[i + 1];
  return i > 0 ? list[i - 1] : null;
}

// Removes a desktop. target: where its windows go (null: nothing changed, the last desktop stays).
export function removeDesktop(state, id) {
  const target = nextDesktop(state.list, id);
  if (target == null) return { state, target: null };
  return { state: { list: state.list.filter((d) => d !== id), active: state.active === id ? target : state.active }, target };
}

// step: -1 previous, 1 next. No wrap: the first and the last desktop are ends.
export function neighbor(list, active, step) {
  const i = list.indexOf(active) + step;
  return i >= 0 && i < list.length ? list[i] : null;
}

// Left and Right follow the layout: the strip is mirrored in right-to-left languages.
export const arrowStep = (dir, rtl) => ((dir === 'left') !== !!rtl ? -1 : 1);
// Swiping left brings what is on the right, as a page does.
export const swipeStep = (dir, rtl) => -arrowStep(dir, rtl);

// A saved number of desktops, from a file any program of the user can edit.
export const cleanCount = (n) => (Number.isInteger(n) && n >= 1 && n <= MAX_DESKTOPS ? n : 1);
// A saved position in the list (0 is the first desktop).
export const cleanIndex = (i) => (Number.isInteger(i) && i >= 0 && i < MAX_DESKTOPS ? i : 0);

// ---- names and order ----

// A desktop's own name, as typed (rename in the Overview or Settings) or read from the settings file:
// one line, no control characters, at most MAX_NAME characters. '' means the default ("Desktop 2").
export const MAX_NAME = 32;
export function cleanName(s) {
  if (typeof s !== 'string') return '';
  const one = s.replace(/[\u0000-\u001f\u007f-\u009f\u2028\u2029]/g, ' ').replace(/\s+/g, ' ').trim();
  return [...one].slice(0, MAX_NAME).join('').trim();
}
// The saved names, by position in the list (settings.desktopNames): exactly `count` clean strings.
export function cleanNames(saved, count) {
  const a = Array.isArray(saved) ? saved : [];
  return Array.from({ length: Math.max(0, count) }, (_, i) => cleanName(a[i]));
}
// What is saved: the names in the list's order, with the unnamed ones at the end left out (null for none).
export function namesByPosition(list, names) {
  const out = list.map((id) => cleanName(names?.[id]));
  while (out.length && !out[out.length - 1]) out.pop();
  return out.length ? out : null;
}
// Renaming: id → name, with no entry for a desktop back on its default.
export function withName(names, id, name) {
  const next = { ...names };
  const n = cleanName(name);
  if (n) next[id] = n; else delete next[id];
  return next;
}

// The list with desktop `id` taken out and put back at `index` (dragging it in the Overview's strip).
// Its windows go with it: they name the desktop, not a position.
export function moveDesktopTo(list, id, index) {
  const from = list.indexOf(id);
  if (from < 0 || !Number.isInteger(index)) return list;
  const to = Math.max(0, Math.min(list.length - 1, index));
  if (to === from) return list;
  const rest = list.filter((d) => d !== id);
  return [...rest.slice(0, to), id, ...rest.slice(to)];
}

// While a card of the strip is dragged: the position whose card's center is nearest to x (the cards are
// already mirrored in right-to-left languages, so this needs no direction).
export function stripSlot(cards, x) {
  let best = -1, dist = Infinity;
  cards.forEach((c, i) => {
    const d = Math.abs(c.x + c.w / 2 - x);
    if (d < dist) { dist = d; best = i; }
  });
  return best;
}

// ---- the overview's layout ----

const PAD = 48, GAP = 28, LABEL = 30;
export const OVERVIEW_LABEL = LABEL;

// id → { x, y, scale, w, h } in screen coordinates of the scaled frame: a grid in `a`, the last row
// centered, never larger than 85 %. frame gives the size a window is drawn at: a maximized one takes the
// work area, not its own w and h, and scaling by those let it run off the screen.
export function gridLayout(list, a, frame = (w) => w) {
  const out = new Map();
  const n = list.length;
  if (!n) return out;
  const cols = Math.ceil(Math.sqrt((n * (a.w / Math.max(1, a.h))) / 1.6));
  const c = Math.max(1, Math.min(n, cols)), r = Math.ceil(n / c);
  const cw = (a.w - 2 * PAD - GAP * (c - 1)) / c, ch = (a.h - PAD - GAP * (r - 1)) / r;
  list.forEach((w, i) => {
    const col = i % c, row = Math.floor(i / c);
    const inRow = row === r - 1 ? n - row * c : c;
    const rowLeft = a.x + PAD + ((c - inRow) * (cw + GAP)) / 2;
    const f = frame(w);
    const scale = Math.max(0.05, Math.min(0.85, cw / f.w, (ch - LABEL) / f.h));
    const sw = f.w * scale, sh = f.h * scale;
    out.set(w.id, {
      x: Math.round(rowLeft + col * (cw + GAP) + (cw - sw) / 2),
      y: Math.round(a.y + row * (ch + GAP) + LABEL + (ch - LABEL - sh) / 2),
      scale, w: sw, h: sh,
    });
  });
  return out;
}

// The strip of desktops, centered along the top of area `a`: one card per desktop and the add button
// (cards in the list's order; RTL mirrors them). Returns { cards: [{ id, x, y, w, h }], add, h }.
export function stripLayout(list, a, { aspect = 1.6, canAdd = true, rtl = false } = {}) {
  const gap = 12, addW = 44, top = 14;
  const n = list.length, room = a.w - 2 * PAD - (canAdd ? addW + gap : 0) - gap * Math.max(0, n - 1);
  const w = Math.round(Math.max(72, Math.min(168, room / Math.max(1, n))));
  const h = Math.round(w / aspect);
  const total = n * w + gap * Math.max(0, n - 1) + (canAdd ? addW + gap : 0);
  const left = Math.round(a.x + (a.w - total) / 2);
  const at = (slot, width) => (rtl ? left + total - slot - width : left + slot);
  const cards = list.map((id, i) => ({ id, x: at(i * (w + gap), w), y: a.y + top, w, h }));
  const add = canAdd ? { x: at(n * (w + gap), addW), y: a.y + top, w: addW, h } : null;
  return { cards, add, h: top + h + 30 };
}

export const hitRect = (r, x, y) => !!r && x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;

// The Overview's keys: the window above or below (dir 'up' | 'down') the one with the keyboard in the grid. places:
// Map id → { x, y, w, h, scale } (gridLayout); ids: the windows in order. The nearest whose centre lies past this one's
// edge in that direction, the horizontal distance counting most; none there: the same one.
export function gridNeighbor(places, ids, id, dir) {
  const box = (k) => { const p = places.get(k); return p ? { cx: p.x + (p.w * (p.scale ?? 1)) / 2, cy: p.y + (p.h * (p.scale ?? 1)) / 2, h: p.h * (p.scale ?? 1) } : null; };
  const me = box(id);
  if (!me) return id;
  let best = id, bestD = Infinity;
  for (const k of ids) {
    if (k === id) continue;
    const o = box(k);
    if (!o) continue;
    const dy = dir === 'up' ? me.cy - o.cy : o.cy - me.cy;
    if (dy < me.h / 4) continue;
    const d = Math.abs(o.cx - me.cx) * 2 + dy;
    if (d < bestD) { bestD = d; best = k; }
  }
  return best;
}

// ---- leaving full screen with Esc ----
// Esc takes the front full-screen window out of full screen, except: a capture (Screenshots' selection: its own Esc), a
// text field with the keys (Esc is the field's: the top edge's "Exit Full Screen" is the way out then) and an app that
// keeps Esc for what runs in it (its manifest's "ownsEscape": the Terminal, where Esc is vi's and every TUI's).
export const escapeLeavesFullScreen = (w, app, textFocus) => !!w && !!w.fullscreen && !w.capture && !textFocus && !(app && app.ownsEscape === true);
