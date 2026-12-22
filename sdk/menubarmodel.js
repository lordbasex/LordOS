// menubarmodel.js — what the bar shows, with no screen (issue #58). Flow's menu bar and Control Center and the
// Classic taskbar's tray read these choices; Settings → Desktop & Dock → Menu Bar (or Taskbar) writes them. Tested by
// server/tests/menubar_model_test.mjs.
//
//   menuBarPrefs(settings)        { keyboard, osk, bell, calendar, ccSystem, ccNetwork, ccWifi, ccBluetooth, ccDnd, ccNight,
//                                   ccBrightness, ccLogout, ccMedia, clipboard, backup }
//   menuBarPatch(settings, k, v)  the settings change that turns one of them on or off
//   outputChoices(soundState)     the outputs a sound panel offers, the default one marked
//   monthCells(year, month, first) the days of a month calendar, padded to whole weeks
//   monthWeeks(year, month, first) the same cells as weeks of seven (one row each)
//
// A bar on every display (0.8.8.6): Flow draws one full menu bar per display, each with its own clock, status
// items and panels; only the display with the focused window has the app's menus lit. Classic draws a whole
// taskbar per display under the same setting (themes/classic/placement.js).
//
//   menuBarEveryDisplay(settings)            on unless the user turned it off (settings.menuBarAllDisplays)
//   barDisplays(displays, every, mirror)     the displays that get a bar (the main one alone when off or mirrored)
//   hasBar(display, every, mirror)           whether a display's work area reserves the bar's height
//   displayIdFor(displays, rect)             the display holding most of a rectangle (else the nearest one)
//   activeBarId(displays, bars, focus, pin)  the bar whose app menus are lit
//   pinBar(displays, focus, id)              what a click on a dimmed bar leaves, so that bar is lit
//   panelLeft(at, width, area, margin)       a panel's left edge under the item that opened it, inside the display
//   inBar(x, y, area, height)                a point on that display's bar
//   insideDisplay(x, y, w, h, display, m)    a menu's top-left corner moved inside one display
//
// Hiding the bar over a maximized window (settings.menuBar.hide, 'never' unless chosen):
//
//   barHideMode(settings) / barHidePatch(settings, mode)   'never' | 'maximized'
//   maximizedOn(windows, active, displays, id)             a maximized window in view on that display
//   hiddenBars(displays, strips, windows, active, overview) the ids of the displays whose bar is hidden now
//   withBarStrip(area, strip)                              the area a maximized window fills there
//   edgeDwells / edgePulled                                when the pointer at the edge brings the bar back
//
// Everything is on unless the user turned it off, so a settings.json without "menuBar" (every version before
// 0.8.8.6) shows the bar as it was: no migration. The exceptions are the clipboard icon (#288, 0.8.9.6.3) and Backups'
// item (0.8.10): off unless turned on, so they too need no migration (hiding the bar over a maximized window is
// its own key, menuBar.hide, 'never' when absent). The Cleaner item (the crown) keeps its own key,
// cleaner.menuItem, which Cleaner → Settings already writes; the Settings row writes the same key.
import { onDesktop } from './desktopmodel.js';

export const MENUBAR_DEFAULTS = {
  keyboard: true,       // the keyboard layout (FR, ES…): one click goes to the next layout
  osk: true,            // the on-screen keyboard's item
  bell: true,           // the notifications' bell next to the clock
  calendar: true,       // the month calendar in the clock's panel
  ccSystem: true,       // Flow's Control Center: CPU and memory
  ccNetwork: true,      //   the network and VPN tile
  ccWifi: true,         //   the Wi-Fi tile (only with a Wi-Fi radio)
  ccBluetooth: true,    //   the Bluetooth tile (only with an adapter)
  ccDnd: true,          //   (issue #114) the Do Not Disturb tile
  ccNight: true,        //   the Night Light tile
  ccBrightness: true,   //   the brightness slider (only with a screen whose backlight LordOS can set)
  ccLogout: true,       //   the Log Out button (the L menu has it too)
  ccMedia: true,        //   (issue #295) Now Playing: what an app plays (sdk/mprismodel.js leaves out short sounds);
                        //   NowPlayingTile (sdk/media.js) reads it, so it holds in every theme's panel
  clipboard: false,     // (GitHub #288) the clipboard history's icon (sdk/clipstatus.jsx): the one item that is OFF until
                        // the person turns it on (Settings → Clipboard or this section), so every bar stays as it was
  backup: false,        // (0.8.10) Backups' item (sdk/backupstatus.jsx): off too until turned on (Backups → Settings or
                        // this section)
  // (GitHub #311, 0.8.10) three more items that can go, all shown unless turned off:
  search: true,         // the search button (the magnifier): Super+Space and Ctrl+Space still open the search
  battery: true,        // the battery's item (sdk/hardware.jsx), on a computer with one
  network: true,        // the network's item (sdk/netstatus.jsx); the Control Center keeps its tiles
};

export function menuBarPrefs(s) {
  const own = s && typeof s.menuBar === 'object' && s.menuBar ? s.menuBar : {};
  const p = { ...MENUBAR_DEFAULTS };
  for (const k of Object.keys(MENUBAR_DEFAULTS)) if (typeof own[k] === 'boolean') p[k] = own[k];
  return p;
}

// The Cleaner item (the crown): on unless Cleaner → Settings (or Settings → Desktop & Dock) turned it off.
export const cleanerItemShown = (s) => ((s && s.cleaner) || {}).menuItem !== false;

// The Cleaner panel's one way into the app (issue #116), next to the last scan: with a scan that found
// something, "Free up" opens the cleanup; with none yet (or nothing found), "Open Cleaner" opens the scan.
// Cleaner's settings are one click further, inside the app.
export function cleanerPanelAction(s) {
  const last = ((s && s.cleaner) || {}).lastScan;
  const size = last && last.allocated > 0 ? last.allocated : 0;
  return size ? { section: 'cleanup', label: 'cleaner.panel.freeUp', note: 'cleaner.panel.lastScan', size }
    : { section: 'scan', label: 'cleaner.panel.open', note: 'cleaner.panel.noScan', size: 0 };
}

// A shallow patch for settings.set: only "menuBar" (or "cleaner") changes, every other choice in it is kept.
export function menuBarPatch(s, key, on) {
  if (key === 'everyDisplay') return { menuBarAllDisplays: !!on };
  if (key === 'cleaner') return { cleaner: { ...((s && s.cleaner) || {}), menuItem: !!on } };
  if (!(key in MENUBAR_DEFAULTS)) return {};
  const own = s && typeof s.menuBar === 'object' && s.menuBar ? s.menuBar : {};
  return { menuBar: { ...own, [key]: !!on } };
}

// The outputs of a sound state (sdk/sound.js): [{ index, name, label, default }], the default one marked (the first
// one when PipeWire has not said). PipeWire keeps a volume per output, so choosing another output also brings back
// the level it had there.
export function outputChoices(st) {
  const sinks = (st && Array.isArray(st.sinks) ? st.sinks : []).filter((x) => x && x.name);
  const def = sinks.find((x) => x.default) || sinks[0] || null;
  return sinks.map((x) => ({ index: x.index, name: x.name, label: x.description || x.name, default: x === def }));
}

// The bars a Wi-Fi icon lights (issue #114), from the level in dBm that lord.net.interfaces() gives as "signal" (read
// from /proc/net/wireless): 4 from -55 dBm up, 3 to -67, 2 to -78, 1 below, the steps Settings → Network → Wi-Fi uses.
// With no reading (an older lord-server, a driver that doesn't say) all four are lit, as the icon was before.
export function wifiBars(dbm) {
  if (typeof dbm !== 'number' || !Number.isFinite(dbm)) return 4;
  return dbm >= -55 ? 4 : dbm >= -67 ? 3 : dbm >= -78 ? 2 : 1;
}

// The Control Center's Wi-Fi tile (issue #192), from lord.net.interfaces(): null with no Wi-Fi radio, else the radio it
// stands for (the connected one, else one that is on, else the first) as { name, on, connected, ssid, bars, canSwitch }.
// on: the radio is up (the tile is the accent's color, like Bluetooth's); connected: it has an IPv4 address; ssid: the
// network's name (lord-server reads it from nl80211; null when connected without one, an older lord-server); bars: the
// signal's bars, 0 when not connected; canSwitch: LordOS may turn it on and off with net-up / net-down, as the switch
// on its page in Settings → Network does (not one the system's own network service manages).
const hasIPv4 = (i) => (Array.isArray(i.addresses) ? i.addresses : []).some((a) => a && a.scope === 'global' && a.family === 4);
export function wifiTile(ifs) {
  const radios = (Array.isArray(ifs) ? ifs : []).filter((i) => i && i.type === 'wifi' && typeof i.name === 'string' && i.name);
  if (!radios.length) return null;
  const r = radios.find((i) => i.up && hasIPv4(i)) || radios.find((i) => i.up) || radios[0];
  const on = r.up === true;
  const connected = on && hasIPv4(r);
  return {
    name: r.name, on, connected,
    ssid: connected && typeof r.ssid === 'string' && r.ssid ? r.ssid : null,
    bars: connected ? wifiBars(r.signal) : 0,
    canSwitch: r.managed !== 'system',
  };
}

// What the tile shows for w = wifiTile(...) while want (true / false: the state asked for, until the administration
// helper answers; null: nothing asked): { on, busy, ssid, key, bars, dim }. The line under its name is ssid when there
// is one, else t(key); bars lit unless dim (Settings → Network → Wi-Fi's bars, in the accent on the tile's white icon).
export function wifiTileView(w, want = null) {
  const busy = want === true || want === false;
  const on = busy ? want : !!w?.on;
  const connected = !busy && !!w?.on && !!w?.connected;
  const ssid = connected && w.ssid ? w.ssid : null;
  const key = busy ? (want ? 'shell.cc.on' : 'shell.cc.off') : !w?.on ? 'shell.cc.off' : !connected ? 'shell.cc.notConnected' : ssid ? null : 'shell.cc.connected';
  return { on, busy, ssid, key, bars: connected ? w.bars : 0, dim: !connected };
}

// The brightness slider of the Control Center and Quick Settings (issue #114): the first screen whose backlight LordOS
// can set (lord.display.list().backlight, a laptop's or tablet's own panel), or null, and then there is no slider.
export function backlightOf(list) {
  const b = (list && Array.isArray(list.backlight) ? list.backlight : []).find((x) => x && x.name && x.max > 0);
  return b ? { name: b.name, value: Math.min(b.max, Math.max(0, Number(b.value) || 0)), max: b.max } : null;
}
// A slider position (0..1) as a backlight value: never 0, which turns some panels fully off (Settings → Displays).
export function backlightValue(fraction, max) {
  if (!(max > 0)) return 0;
  const f = Math.min(1, Math.max(0, Number(fraction) || 0));
  return Math.max(1, Math.min(max, Math.round(f * max)));
}

// The week starts on Sunday in English and on Monday elsewhere (the Classic clock panel's rule).
export const weekStartFor = (lang) => (String(lang || 'en').startsWith('en') ? 0 : 1);

// The cells of a month (month 0-11): null before the 1st and after the last day, so there are whole weeks.
export function monthCells(year, month, first = 0) {
  const lead = (new Date(year, month, 1).getDay() - first + 7) % 7;
  const days = new Date(year, month + 1, 0).getDate();
  const cells = [...Array(lead).fill(null), ...Array.from({ length: days }, (_, i) => i + 1)];
  while (cells.length % 7) cells.push(null);
  return cells;
}

// The same cells, a week per row. A calendar draws each week as its own row of seven equal (flex: 1) cells: a
// wrapping row of cells a seventh of a width wide put the seventh day on the next line whenever the width it
// computed was a little more than the row had (the panel's border, #197).
export function monthWeeks(year, month, first = 0) {
  const cells = monthCells(year, month, first);
  const weeks = [];
  for (let i = 0; i < cells.length; i += 7) weeks.push(cells.slice(i, i + 7));
  return weeks;
}

// ---- a bar on every display ----

// On by default since 0.8.8.6. The key is the one Settings → Displays wrote before ("Show menu bar on all
// displays", off unless turned on): a settings.json without it now gets a bar on every display, and one where the
// user turned it off keeps it off. No migration: the absent value is what changed meaning.
export const menuBarEveryDisplay = (s) => !s || s.menuBarAllDisplays !== false;

const mainOf = (displays) => (displays || []).find((d) => d && d.main) || (displays || [])[0] || null;

// Mirrored displays show the same picture, so a single bar (the main display's) is drawn.
export function barDisplays(displays, every, mirror) {
  const list = (displays || []).filter(Boolean);
  if (every && !mirror) return list;
  const m = mainOf(list);
  return m ? [m] : [];
}

export const hasBar = (d, every, mirror) => !!d && (!!d.main || (!!every && !mirror));

// ---- hiding the bar over a maximized window (settings.menuBar.hide) ----
// A mode, not a switch, so a later "always" needs no migration: 'never' (the default: every desktop as it was) or
// 'maximized'. With 'maximized', a display with a maximized window in view hides its bar and that window takes the
// bar's strip; the bar is drawn over it only while the pointer brings it back at the edge (sdk/barreveal.js). Nothing
// else changes: the work area every other window, snap zone, widget and Linux app is given stays the one with the bar
// (sdk/windows.js maxAreaOf is the one place the strip is added), so no window moves or is resized when a bar hides
// or returns, and showing the bar over the window resizes nothing either.
export const BAR_HIDE_MODES = Object.freeze(['never', 'maximized']);
export function barHideMode(s) {
  const v = s && typeof s.menuBar === 'object' && s.menuBar ? s.menuBar.hide : null;
  return BAR_HIDE_MODES.includes(v) ? v : 'never';
}
export function barHidePatch(s, mode) {
  const own = s && typeof s.menuBar === 'object' && s.menuBar ? s.menuBar : {};
  return { menuBar: { ...own, hide: BAR_HIDE_MODES.includes(mode) ? mode : 'never' } };
}

// A window of `windows` that is maximized on display `id` and in view on desktop `active`: not minimized, not full
// screen (the SDK draws a full-screen window above every layer; a Linux app's full screen is lord-server's and changes
// nothing here), not picture-in-picture. Its display is the one holding most of its own frame (displayIdFor, the rule
// of the runtime's displayFor that sdk/windows.js gives a maximized window its area by), never its maximized frame.
export function maximizedOn(windows, active, displays, id) {
  for (const w of Array.isArray(windows) ? windows : []) {
    if (!w || !w.maximized || w.minimized || w.fullscreen || w.pip || !onDesktop(w, active)) continue;
    if (displayIdFor(displays, w) === id) return true;
  }
  return false;
}

// The ids of the displays whose bar is hidden over a maximized window (in the order of displays). strips: display →
// the strip its bar gives up ({ edge, size }) or null when that display has no bar or its bar never hides; overview:
// the Overview is showing (it is the desktop: every bar is shown).
export function hiddenBars(displays, strips, windows, active, overview = false) {
  if (overview || typeof strips !== 'function') return [];
  const ds = Array.isArray(displays) ? displays : [];
  return ds.filter((d) => { const k = d && strips(d); return !!k && k.size > 0 && maximizedOn(windows, active, ds, d.id); }).map((d) => d.id);
}

// (0.8.10, full screen in its own desktop) The ids of the displays a full-screen desktop covers: `active` is a
// transient desktop (records: [{ id, win, home }], sdk/desktopmodel.js) and its window is full screen and not
// minimized; its display is the one holding most of its own frame (displayIdFor). There its bars hide and come back at
// their edge. None in the Overview (every bar is shown).
export function fullscreenBars(displays, windows, active, records, overview = false) {
  if (overview || !Array.isArray(records)) return [];
  const r = records.find((x) => x && x.id === active);
  const w = r && Array.isArray(windows) ? windows.find((x) => x && x.id === r.win) : null;
  // a LordOS window full screen, or a Linux one lord-server shows full screen (args.fullscreenRect: that display's box)
  const fr = r && r.linux ? w?.args?.fullscreenRect : null;
  if (!w || !(r.linux ? fr : w.fullscreen) || w.minimized || w.desktop !== active) return [];
  const id = displayIdFor(displays, fr || w);
  return id == null ? [] : [id];
}

// A work area grown by the strip its hidden bar gives up: what a maximized window fills.
export function withBarStrip(a, strip) {
  if (!a || !strip || !(strip.size > 0)) return a;
  const k = strip.size;
  if (strip.edge === 'top') return { x: a.x, y: a.y - k, w: a.w, h: a.h + k };
  if (strip.edge === 'bottom') return { x: a.x, y: a.y, w: a.w, h: a.h + k };
  if (strip.edge === 'left') return { x: a.x - k, y: a.y, w: a.w + k, h: a.h };
  if (strip.edge === 'right') return { x: a.x, y: a.y, w: a.w + k, h: a.h };
  return a;
}

// Bringing a hidden bar back with the pointer (sdk/barreveal.js useEdgeReveal uses these, so they are tested here).
// A press is never the dwell: with a button down the pointer at the edge brings nothing (a browser tab being clicked
// or dragged, a selection reaching the top), except a press that began on the edge itself and is pulled away from it
// by PULL px, which is how a finger brings the bar on a touchscreen (the emulated pointer, docs/TRACKPAD.md).
export const BAR_DWELL_MS = 400, BAR_PULL_PX = 16;
export function edgeDwells(atEdge, buttonDown, blocked) { return !!atEdge && !buttonDown && !blocked; }
export function edgePulled(pressAtEdge, travel) { return !!pressAtEdge && travel >= BAR_PULL_PX; }

// The same rule as runtime/index.js displayFor (most of the rectangle; else the display nearest its center), on a
// plain list so it can be tested. Returns the display's id, or null without displays.
export function displayIdFor(displays, r) {
  const list = (displays || []).filter(Boolean);
  if (!list.length) return null;
  if (!r) return mainOf(list).id;
  let best = null, area = 0;
  for (const d of list) {
    const w = Math.min(r.x + r.w, d.x + d.w) - Math.max(r.x, d.x), h = Math.min(r.y + r.h, d.y + d.h) - Math.max(r.y, d.y);
    if (w > 0 && h > 0 && w * h > area) { area = w * h; best = d; }
  }
  if (best) return best.id;
  const cx = r.x + r.w / 2, cy = r.y + r.h / 2;
  let dist = Infinity;
  for (const d of list) {
    const dx = Math.max(d.x - cx, 0, cx - (d.x + d.w - 1)), dy = Math.max(d.y - cy, 0, cy - (d.y + d.h - 1));
    if (dx * dx + dy * dy < dist) { dist = dx * dx + dy * dy; best = d; }
  }
  return best.id;
}

// The bar whose app menus are lit: the one on the focused window's display (the main display's without a focused
// window). focus: { id, rect } or null. pin: { display, focus, from } from a click on a dimmed bar, which lights that
// bar until the focus moves to another window or the focused window to another display (then it is stale).
export function activeBarId(displays, bars, focus, pin) {
  const list = (bars || []).filter(Boolean);
  if (!list.length) return null;
  const has = (id) => list.some((b) => b.id === id);
  const base = focusDisplayId(displays, focus) ?? list[0].id;
  if (pin && has(pin.display) && pin.focus === (focus ? focus.id : null) && pin.from === base) return pin.display;
  if (has(base)) return base;
  const m = mainOf(list);
  return m.id;
}

// The display of the focused window (focus: { id, rect } or null); the main display's id without one.
export function focusDisplayId(displays, focus) {
  if (focus && focus.rect) return displayIdFor(displays, focus.rect);
  const m = mainOf(displays);
  return m ? m.id : null;
}

// The pin a click on a dimmed bar leaves: that bar is lit while the same window keeps the focus on the same display.
export const pinBar = (displays, focus, id) => ({ display: id, focus: focus ? focus.id : null, from: focusDisplayId(displays, focus) });

// A panel's left edge under the item that opened it (at = [x, width] of the item, global): aligned to the item's
// right edge when the item is on the display's right half, to its left edge otherwise, and always inside the display
// with a margin. Without an item: against the display's right edge, as the panels opened before.
export function panelLeft(at, width, area, margin = 10) {
  if (!area) return null;
  const lo = area.x + margin, hi = area.x + area.w - width - margin;
  if (!at) return Math.round(Math.max(lo, hi));
  const [x, w] = at;
  const want = x + w / 2 >= area.x + area.w / 2 ? x + w - width : x;
  return Math.round(Math.max(lo, Math.min(want, hi)));
}

// A point on a display's bar: a click there belongs to the bar's items (they toggle their panel themselves).
export const inBar = (x, y, area, height) => !!area && x >= area.x && x < area.x + area.w && y >= area.y && y < area.y + height;

// A menu's top-left corner moved so the w×h menu stays inside one display (a menu near a display's edge must not
// spill onto the next one). Bigger than the display: its top-left corner, with the margin.
export function insideDisplay(x, y, w, h, d, m = 4) {
  if (!d) return { x, y };
  return {
    x: Math.max(d.x + m, Math.min(x, d.x + d.w - w - m)),
    y: Math.max(d.y + m, Math.min(y, d.y + d.h - h - m)),
  };
}

// ---- the network activity item (GitHub #476) ----
// Two switches show it: Settings → Privacy → Monitor's "Network activity in the menu bar" (settings.monitor.menuItem, off
// by default: it reads the byte counters) and Desktop & Dock's "Network" (menuBar.network, on by default: where it may
// go). Turning the Privacy one on also turns the other on, so one switch is enough; if Network is turned off later,
// Privacy says the item is hidden and offers to show it.
//
//   netItemPatch(settings, on)    the settings change for the Privacy switch (and the Monitor's View menu)
//   netItemHidden(settings)       on in Privacy, but Desktop & Dock's Network is off: nothing shows
//   netItemLines({ rx, tx }, side) the item's text: ['↑tx', '↓rx'] stacked, or ['↑tx ↓rx'] side by side
//   netItemSideBySide(settings)   settings.monitor.menuSideBySide (off unless chosen: no migration)
export function netItemPatch(s, on) {
  const m = s && typeof s.monitor === 'object' && s.monitor ? s.monitor : {};
  const patch = { monitor: { ...m, menuItem: !!on } };
  if (on && menuBarPrefs(s).network === false) Object.assign(patch, menuBarPatch(s, 'network', true));
  return patch;
}
export const netItemHidden = (s) => !!(s && s.monitor && s.monitor.menuItem === true) && menuBarPrefs(s).network === false;
export const netItemSideBySide = (s) => !!(s && s.monitor && s.monitor.menuSideBySide === true);
export function netItemLines(st, side) {
  const tx = `↑${(st && st.tx) || '0'}`, rx = `↓${(st && st.rx) || '0'}`;
  return side ? [`${tx} ${rx}`] : [tx, rx];
}

// ---- which items the person may hide or move, and which never (GitHub #311, 0.8.10) ----
// Never hidden and never moved, whatever settings.json says: the privacy indicators (camera, microphone, screen,
// location, a recording and a remote session are drawn by <PrivacyIndicators />), the Control Center and the clock
// keep their places at the end of the bar; Hands' banner and LordOS's permission prompts are not bar items at all.
// A status item (sdk/statusitems.js) is hidden only through a switch of MENUBAR_DEFAULTS, so an app's own item
// (tray:, app:, machines:) and Cloud's (it carries a sync problem's badge) can be moved but not hidden here.
// Their ids carry "bar:" so that none can be a status item's (the alarms' item is registered as 'clock').
export const BAR_PROTECTED = ['bar:privacy', 'bar:controlCenter', 'bar:clock'];
// the status items a switch of MENUBAR_DEFAULTS hides, by their registered id ('cleaner' has its own key)
const STATUS_SWITCH = { battery: 'battery', network: 'network' };
export function statusItemShown(s, id) {
  const k = STATUS_SWITCH[id];
  return !k || menuBarPrefs(s)[k] !== false;
}

// The order of the bar's movable items. known: their ids in the bar's own order now (a theme's built-ins such as
// 'keyboard', 'search', 'bell', and the registered status items). saved: settings.menuBar.order (ids, at most 64).
// The saved ones that still exist come first, in the person's order; an item the list doesn't know (a new one, an
// app's item that came later) follows in the bar's own order. A protected id is never in the result. No saved order:
// null, and the bar draws exactly as it always did.
const ORDER_MAX = 64;
const idOk = (x) => typeof x === 'string' && x.length > 0 && x.length <= 96;
export function savedBarOrder(s) {
  const o = s && typeof s.menuBar === 'object' && s.menuBar ? s.menuBar.order : null;
  if (!Array.isArray(o)) return null;
  const out = [];
  for (const x of o) if (idOk(x) && !BAR_PROTECTED.includes(x) && !out.includes(x) && out.length < ORDER_MAX) out.push(x);
  return out.length ? out : null;
}
export function barOrder(known, saved) {
  const ids = [];
  for (const x of Array.isArray(known) ? known : []) if (idOk(x) && !BAR_PROTECTED.includes(x) && !ids.includes(x)) ids.push(x);
  if (!Array.isArray(saved) || !saved.length) return ids;
  const first = saved.filter((x) => ids.includes(x));
  return [...first.filter((x, i) => first.indexOf(x) === i), ...ids.filter((x) => !saved.includes(x))];
}
// The name's text key of each of LordOS's own items that can be moved, by id: Settings' order list shows them, and
// tools/i18n-check.mjs fails when a registered item (registerStatusItem) has none here or its key isn't in the catalogs
// (the Android item showed "settings.dock.menubar.android", QA 0.8.10.3 R6). An app's own items (app:, tray:,
// machines:) are named by their app. null for an id that isn't here: the list shows the id, never a raw key.
const BAR_ITEM_KEYS = { cloud: 'settings.section.cloud', clock: 'clock.tab.alarms', android: 'settings.section.android',
  ...Object.fromEntries(['keyboard', 'osk', 'search', 'bell', 'clipboard', 'backup', 'cleaner', 'battery', 'network'].map((id) => [id, `settings.dock.menubar.${id}`])) };
export const barItemKey = (id) => (Object.prototype.hasOwnProperty.call(BAR_ITEM_KEYS, id) ? BAR_ITEM_KEYS[id] : null);
// The status items to draw (sdk/statusitems.js), in order: list is the registry ([{ id }], registered order); one whose
// switch is off is left out, and the person's order applies to the rest.
export function shownStatusIds(list, s) {
  const ids = (Array.isArray(list) ? list : []).map((x) => x && x.id).filter((id) => idOk(id) && statusItemShown(s, id));
  return barOrder(ids, savedBarOrder(s));
}
// One step for Settings' up and down buttons: the settings change that moves `id` by dir (-1 toward the start, +1
// toward the end) in the order shown now. Nothing ({}) at an end, for an unknown or a protected id.
export function barOrderMove(s, known, id, dir) {
  const now = barOrder(known, savedBarOrder(s));
  const i = now.indexOf(id), j = i + (dir < 0 ? -1 : 1);
  if (i < 0 || j < 0 || j >= now.length) return {};
  [now[i], now[j]] = [now[j], now[i]];
  const own = s && typeof s.menuBar === 'object' && s.menuBar ? s.menuBar : {};
  return { menuBar: { ...own, order: now.slice(0, ORDER_MAX) } };
}
// "Reset order": the bar's own order again (the key goes, every other choice stays)
export function barOrderReset(s) {
  const own = s && typeof s.menuBar === 'object' && s.menuBar ? { ...s.menuBar } : {};
  delete own.order;
  return { menuBar: own };
}

// ---- the bar's opacity (GitHub #313, 0.8.10) ----
// settings.menuBar.opacity: 0..100, how much of the style's own fill and blur the bar keeps. 100 (the default, and
// anything that isn't a number in range) is the style's look untouched; 0 is no fill and no blur at all.
// settings.menuBar.solidCovered: while a window is maximized or reaches the bar, the bar has its usual look (off by
// default). settings.menuBar.text: 'auto' (the style's colour, the default), 'light' or 'dark', for a wallpaper on
// which the style's colour can't be read through a clear bar (the engine has no text shadow and doesn't measure the
// wallpaper, so the choice is the person's).
export const BAR_TEXT_TONES = ['auto', 'light', 'dark'];
export function barLookPrefs(s) {
  const own = s && typeof s.menuBar === 'object' && s.menuBar ? s.menuBar : {};
  const o = typeof own.opacity === 'number' && own.opacity >= 0 && own.opacity <= 100 ? Math.round(own.opacity) : 100;
  return { opacity: o, solidCovered: own.solidCovered === true, text: BAR_TEXT_TONES.includes(own.text) ? own.text : 'auto' };
}
export function barLookPatch(s, key, value) {
  const own = s && typeof s.menuBar === 'object' && s.menuBar ? s.menuBar : {};
  if (key === 'opacity') {
    const n = Number(value);
    if (!(n >= 0 && n <= 100)) return {};
    return { menuBar: { ...own, opacity: Math.round(n) } };
  }
  if (key === 'solidCovered') return { menuBar: { ...own, solidCovered: value === true } };
  if (key === 'text') return BAR_TEXT_TONES.includes(value) ? { menuBar: { ...own, text: value } } : {};
  return {};
}
// A colour with its alpha multiplied by k (0..1): '#rgb', '#rrggbb', '#rrggbbaa', 'rgb(…)', 'rgba(…)'. Anything else
// comes back unchanged (a theme's own notation is never broken), except k = 0, which is always 'transparent'.
export function fadeColor(color, k) {
  if (!(k > 0)) return 'transparent';
  if (k >= 1) return color;
  const c = String(color || '').trim();
  let m = /^#([0-9a-f]{3}|[0-9a-f]{6}|[0-9a-f]{8})$/i.exec(c), r, g, b, a = 1;
  if (m) {
    const x = m[1].length === 3 ? m[1].split('').map((d) => d + d).join('') : m[1];
    [r, g, b] = [0, 2, 4].map((i) => parseInt(x.slice(i, i + 2), 16));
    if (x.length === 8) a = parseInt(x.slice(6, 8), 16) / 255;
  } else if ((m = /^rgba?\(\s*(\d{1,3})\s*,\s*(\d{1,3})\s*,\s*(\d{1,3})\s*(?:,\s*([0-9.]+)\s*)?\)$/i.exec(c))) {
    [r, g, b] = [m[1], m[2], m[3]].map(Number);
    if (m[4] !== undefined) a = Math.max(0, Math.min(1, Number(m[4])));
  } else return color;
  return `rgba(${r},${g},${b},${Math.round(a * k * 1000) / 1000})`;
}
// What a bar draws with. base: the style's own { bg, blur, text, textDim, hover } for it. effects: Appearance →
// Transparency (off: the style's solid bar wins, nothing here applies). covered: a window is maximized or reaches the
// bar on its display. The result has the same keys; `clear` says the fill was thinned (the theme may drop a border).
const TONE = {
  light: { text: '#ffffff', textDim: 'rgba(255,255,255,0.6)', hover: 'rgba(255,255,255,0.2)' },
  dark: { text: '#1d1d1f', textDim: 'rgba(29,29,31,0.55)', hover: 'rgba(0,0,0,0.12)' },
};
export function barSurface(base, prefs, { effects = true, covered = false } = {}) {
  const b = base || {};
  const p = prefs || { opacity: 100, solidCovered: false, text: 'auto' };
  const same = { bg: b.bg, blur: b.blur || 0, text: b.text, textDim: b.textDim, hover: b.hover, clear: false };
  if (!effects || !(p.opacity < 100) || (p.solidCovered && covered)) return same;
  const k = Math.max(0, p.opacity) / 100;
  const blur = Math.round((b.blur || 0) * k);
  const tone = TONE[p.text] || null;
  return { bg: fadeColor(b.bg, k), blur: blur >= 1 ? blur : 0, text: tone ? tone.text : b.text, textDim: tone ? tone.textDim : b.textDim,
    hover: tone ? tone.hover : b.hover, clear: true };
}
// Is a window at the bar of this display? area: the display ({ x, y, w, h }); height: the bar's. The same rule as the
// Dock's "when covered" (sdk/dockmodel.js dockCovered), on the bar's strip plus the two pixels under it, where a
// maximized window's top edge is.
export function barStrip(area, height) {
  if (!area || !(height > 0)) return null;
  return { x0: area.x, x1: area.x + area.w, y0: area.y, y1: area.y + height + 2 };
}
