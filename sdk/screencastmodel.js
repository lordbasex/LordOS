// screencastmodel.js — the chooser a Linux app's request to share the screen shows (org.freedesktop.portal.ScreenCast,
// server/src/ui/portal.c; drawn by sdk/screencast.jsx). lord-server says what the app asked for: screens, windows,
// one or several. Nothing is shared until the person picks, and only what was picked.
//
//   castChoices(req, displays, windows)    { screens: [{ key, display, name, index }], windows: [{ key, id, title, app }] }:
//                                          the displays when screens were asked for; the windows on screen (not
//                                          minimized, not a full-screen overlay of the shell) when windows were, the
//                                          one in front first
//   castToggle(picked, key, multiple)      the keys picked after a click: a new one replaces the last unless multiple
//                                          (at most CAST_MAX of them); a click on a picked one unpicks it
//   castSources(picked, choices, frameOf)  what lord.portal.cast gets, in the order picked: { display } for a screen,
//                                          { node, also } for a window (frameOf(id) → { node, also }); a window whose
//                                          frame is gone meanwhile is left out, so it can't share something else
//   castOneClick(req)                      a click on a picture shares it at once: one source asked for, not a screenshot
//   castScreenLabel(screens, index)        'whole' the only display, 'left' or 'right' of two side by side, else '' (its own name)
//   castAskerName(who, { linux, flatpak }) the asking app's name from lord-server's verified identity
//   castGuardOk(shown, prev, press)        whether a click may answer: CAST_GUARD_MS in sight and with no other click before it
//   castNoticeDue(said, who, now)          whether the notice about a refused app is due (CAST_SAID_MS each), and keeps it in said
//   castWindowOf(choice, windows)          the live window of a choice (for its app's name)

export const CAST_MAX = 4;              // CAST_MAX_STREAMS in server/src/cast/castproto.h

// The app the chooser and the indicator name: only lord-server's verified identity (`who`), "desktop:<id>" (its
// .desktop file), "flatpak:<id>" (its root-owned scope, docs/FLATPAK.md) or "lpk:<id>"; linux(id) and flatpak(id)
// give the installed app's name ('' when it isn't known), else the id itself. A Flatpak app's name is its own metadata
// (org.evil.App may call itself "Firefox"), so it is never shown alone: "Firefox · org.mozilla.firefox", the verified
// id always there; flatpak(id) must look the app up by that exact id only. Before 2026-11-22 a Flatpak app was named
// "flatpak:org.chromium.Chromium".
// Since 2026-11-22 the capture indicator also names what lord-server tells from the kernel without a verified scope
// (server/src/sec/appid.h, "only to show it"): a running machine's scope "desktop:lordos-vm-<uuid>" (machine(uuid): its
// name with Machines', '' unknown), a LordOS component "lordos:<name>" and LordOS itself "lordos" (lordos(id): '' unknown).
const VM_ID = /^desktop:lordos-vm-(?:tor-)?([0-9a-f-]{1,36})$/;   // tor-: a machine group's Tor gateway
export function castAskerName(who, { linux = () => '', flatpak = () => '', machine = () => '', lordos = () => '' } = {}) {
  const w = typeof who === 'string' ? who : '';
  const vm = VM_ID.exec(w);
  if (vm) return machine(vm[1]) || w.slice(8);
  if (w === 'lordos' || w.startsWith('lordos:')) return lordos(w) || w;
  if (w.startsWith('desktop:')) return linux(w.slice(8)) || w.slice(8);
  if (w.startsWith('flatpak:')) {
    const id = w.slice(8), name = String(flatpak(id) || '').trim();
    return name && name !== id ? `${name} \u00b7 ${id}` : id;
  }
  if (w.startsWith('lpk:')) return w.slice(4);
  return w;
}

// The indicator's name of a share or a screenshot (portal.c: who, the verified app; seen, what lord-server tells from the
// kernel only to show it; exe, the executable of a program it can't name): app(id) names an id, unknown(exe) the rest.
export function castWhoName(p, { app = () => '', unknown = () => '' } = {}) {
  const pick = (id) => (typeof id === 'string' && id ? app(id) : '');
  return pick(p?.who) || pick(p?.seen) || unknown(typeof p?.exe === 'string' ? p.exe : '');
}

// The live window a choice stands for (its app's name needs the window's args), or the choice when it is gone.
// Before 2026-11-22 every Linux window was labelled "Linux".
export const castWindowOf = (choice, list) => (Array.isArray(list) && list.find((x) => x && x.id === choice?.id)) || choice;

export function castChoices(req, displays, windows) {
  const screens = !req?.monitor ? [] : (displays || []).map((d, index) => ({ key: `d:${d.id}`, display: d.id, name: d.name || '', index }));
  const list = !req?.window ? [] : (windows || []).filter((w) => w && w.id && !w.minimized && !String(w.instance || '').includes('overlay'));
  return { screens, windows: list.slice().reverse().map((w) => ({ key: `w:${w.id}`, id: w.id, title: w.title || '', app: w.app || '' })) };
}

export const castOneClick = (req) => !!req && !req.multiple && !req.shot;
// A click counts when the question or the chooser had been in sight, and no other click had come, for this long before it:
// one of a row of quick clicks was meant for what was under it. shown: when it was drawn (Infinity: not yet); prev and press:
// the press before and this click's own.
export const CAST_GUARD_MS = 600;
export const castGuardOk = (shown, prev, press) => press - Math.max(shown, prev) >= CAST_GUARD_MS;

// A program that was refused asks again and again (Chrome with every tab of its dialog): one notice in this long, for each.
export const CAST_SAID_MS = 15000;
export function castNoticeDue(said, who, now) {
  for (const [k, at] of said) if (now - at >= CAST_SAID_MS) said.delete(k);
  if (said.has(who)) return false;
  if (said.size >= 64) said.delete(said.keys().next().value);
  said.set(who, now);
  return true;
}

export function castScreenLabel(displays, index) {
  const list = displays || [];
  if (list.length === 1) return 'whole';
  if (list.length !== 2 || !list[index]) return '';
  const a = list[index], b = list[1 - index];
  const over = Math.min(a.y + a.h, b.y + b.h) - Math.max(a.y, b.y);
  if (!(over > 0)) return '';                                  // one above the other
  return a.x + a.w <= b.x ? 'left' : b.x + b.w <= a.x ? 'right' : '';
}

export function castToggle(picked, key, multiple) {
  const now = picked || [];
  if (now.includes(key)) return now.filter((k) => k !== key);
  if (!multiple) return [key];
  return now.length >= CAST_MAX ? now : [...now, key];
}

export function castSources(picked, choices, frameOf) {
  const out = [];
  for (const key of picked || []) {
    const s = choices.screens.find((c) => c.key === key);
    if (s) { out.push({ display: s.display }); continue; }
    const w = choices.windows.find((c) => c.key === key);
    const f = w && frameOf ? frameOf(w.id) : null;
    if (f && f.node > 0) out.push({ node: f.node, also: Array.isArray(f.also) ? f.also.slice(0, 8) : [] });
  }
  return out.slice(0, CAST_MAX);
}

// ---- the Screenshot portal (org.freedesktop.portal.Screenshot, approved 2026-11-22): the same chooser, plus an area ----
//
//   shotSource(picked, choices, frameOf)  the one source lord.portal.shot gets for a picked screen or window (or null)
//   shotDisplayAt(displays, x, y)         the display a global logical point is on (null in a gap between displays)
//   shotDragRect(start, x, y, display)    the area from the press to the pointer, kept inside the press's display
//   shotArea(rect, display)               what lord.portal.shot gets for an area: { display, area: { x, y, width, height } }
//                                         (logical px, whole pixels, at least 1 × 1), or null for a click without a drag
//   shotStamp(date)                       "YYYY-MM-DD HH.MM.SS", as the Screenshots app names its files
//   shotFreeName(dir, base, exists)       dir/base.png, or "base (2).png"… the first name exists(path) says is free
//   shotPills(list, now)                  the "took a screenshot" pills still shown (SHOT_PILL_MS each)
export const SHOT_PILL_MS = 4000;

export function shotSource(picked, choices, frameOf) {
  return castSources((picked || []).slice(0, 1), choices, frameOf)[0] || null;
}

export function shotDisplayAt(displays, x, y) {
  return (displays || []).find((d) => d && x >= d.x && y >= d.y && x < d.x + d.w && y < d.y + d.h) || null;
}

export function shotDragRect(start, x, y, d) {
  const cx = (v, lo, hi) => Math.max(lo, Math.min(hi, v));
  const ex = d ? cx(x, d.x, d.x + d.w) : x, ey = d ? cx(y, d.y, d.y + d.h) : y;
  return { x: Math.min(start.x, ex), y: Math.min(start.y, ey), w: Math.abs(ex - start.x), h: Math.abs(ey - start.y) };
}

export function shotArea(rect, display) {
  if (!rect || !display || !(rect.w >= 1) || !(rect.h >= 1)) return null;
  const x0 = Math.floor(rect.x), y0 = Math.floor(rect.y);
  const x1 = Math.ceil(rect.x + rect.w), y1 = Math.ceil(rect.y + rect.h);
  return { display: display.id, area: { x: x0, y: y0, width: Math.max(1, x1 - x0), height: Math.max(1, y1 - y0) } };
}

export function shotStamp(d) {
  const p = (n) => String(n).padStart(2, '0');
  return `${d.getFullYear()}-${p(d.getMonth() + 1)}-${p(d.getDate())} ${p(d.getHours())}.${p(d.getMinutes())}.${p(d.getSeconds())}`;
}

export function shotFreeName(dir, base, exists) {
  for (let n = 1; n < 1000; n++) {
    const p = `${dir}/${base}${n > 1 ? ` (${n})` : ''}.png`;
    if (!exists(p)) return p;
  }
  return null;
}

export function shotPills(list, now) {
  return (Array.isArray(list) ? list : []).filter((p) => p && now - p.at < SHOT_PILL_MS);
}
