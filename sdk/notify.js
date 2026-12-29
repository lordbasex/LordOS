// notify.js — session notifications (like GNOME notifications).
//
//   const id = notify({ app: 'backup', title: 'Backup done', body: '1234 files',
//                       actions: [{ id: 'open', label: 'Open', run: () => wm.open('backup') }],
//                       sound: true, sticky: false, timeout: 6000, whole: false })      whole: the banner shows a long body from the start
//   notify({ …, ask: true, check: { label, on, onChange } })   a question of the desktop that runs out by itself (a safe about to close). It is always shown, also under Do Not Disturb, and
//                       alone, not grouped; only its buttons answer it, and whoever asked takes it away. It isn't kept in the history: an old one can't be answered. check: a box above the buttons
//   warnPerson('backup-opened', { title, body, actions })       a security warning of LordOS's own, from the closed list WARNINGS below; only the SDK's own files import it
//   dismissNotification(id)
//   updateNotification(id, { title, body, actions, defaultAction, progress, sticky }, { reshow })   a running job's notification
//   useNotifications() → the banners on screen; notifyHistory (store) → this session's notifications
//
// <NotificationBanner /> is mounted by startShell, so it shows with any theme: at the top, on the
// end side of the line (right; left in Arabic or Hebrew), below the theme's bar (workArea). A
// notification goes away after `timeout` ms, except `sticky` ones (alarms), which wait until an
// action or the × is pressed. Clicking the banner runs `defaultAction` ({ id, run }: the click on the notification
// itself, never shown as a button) when there is one, else the first action.
// The app passes texts already translated (t()). The history lives in memory only.
// A long job (Files' "Enhance image") shows `progress` (0..1, or null for none) as a thin bar under the message, sticky
// while it runs, and changes it with updateNotification; a click on a running one's banner does nothing unless it has a
// defaultAction (its first button is Cancel, never run by a click on the message).
import { createElement as h, useEffect, useState } from 'react';
import { View, Text } from '@lordos/runtime';
import { createStore, useStore } from './store.js';
import { useTheme } from './theme.js';
import { direction, formatTime, appName } from './i18n.js';
import { getApp, workArea } from './windows.js';
import { sound } from './sound.js';
import { toneOf } from './notifytones.js';
import { settings } from './settings.js';
import { perms } from './privacy.js';
import { screen } from '@lordos/runtime';

const MAX_SHOWN = 4, HISTORY = 50;
const BODY_LINES = 4, BODY_LINES_HOVER = 12;   // a banner's message: lines shown, and while the pointer is on it
export const notifications = createStore([]);        // on screen, newest first
export const notifyHistory = createStore([]);
let seq = 1;
const timers = new Map();

// ---- Settings → Notifications (docs/SETTINGS.md): per-app style, Do Not Disturb, grouping ----
//
// settings.notifications = { dnd: false | until (ms), schedule: { on, from, to } (local minutes),
//   grouping: 'app' | 'off', apps: { [app]: { allow, style: 'banner' | 'alert' | 'none', sound, lock } },
//   (sound: true the default sound, false none, or one of notifytones.js NOTIFY_TONES)
//   seen: [app ids that have notified] }
// app is an app id ('backup'), a package id, 'lordos-web.<app>' for a web app (lord-server checked it is that
// app's lord-web; its sound also follows Settings → Web apps), or 'linux:<desktop id or name>' for Linux apps
// (org.freedesktop.Notifications, server/src/hw/notifyd.c). For .lpk packages "allow" is the
// sandbox's "notifications" permission (the same switch as in Privacy & Security).
export const NOTIFY_DEFAULTS = { dnd: false, schedule: { on: false, from: 22 * 60, to: 7 * 60 }, grouping: 'app', apps: {}, seen: [] };
export const notifyPrefs = (s = settings.get()) => ({ ...NOTIFY_DEFAULTS, ...(s.notifications || {}) });
const isPackage = (app) => { try { return !!getApp(app)?.package; } catch (e) { return false; } };
export function appNotifyPrefs(app, s = settings.get()) {
  const p = { allow: true, style: 'banner', sound: true, lock: true, ...(notifyPrefs(s).apps[app] || {}) };
  if (isPackage(app)) p.allow = perms.get(app, 'notifications') !== 'deny';
  return p;
}
export function setAppNotifyPrefs(app, patch) {
  if (isPackage(app) && 'allow' in patch) perms.set(app, 'notifications', patch.allow ? 'allow' : 'deny');
  settings.set((s) => {
    const p = notifyPrefs(s);
    return { ...s, notifications: { ...p, apps: { ...p.apps, [app]: { ...(p.apps[app] || {}), ...patch } } } };
  });
}
export function dndActive(now = new Date(), s = settings.get()) {
  const p = notifyPrefs(s);
  if (p.dnd === true || (typeof p.dnd === 'number' && now.getTime() < p.dnd)) return true;
  if (!p.schedule?.on) return false;
  const m = now.getHours() * 60 + now.getMinutes(), len = (((p.schedule.to - p.schedule.from) % 1440) + 1440) % 1440;
  return len > 0 && (((m - p.schedule.from) % 1440) + 1440) % 1440 < len;
}
function remember(app) {
  const p = notifyPrefs();
  if (!app || p.seen.includes(app)) return;
  settings.set((s) => ({ ...s, notifications: { ...notifyPrefs(s), seen: [app, ...notifyPrefs(s).seen].slice(0, 64) } }));
}

// Firewall restriction "no notifications" (Settings → Privacy → Apps' network, docs/FIREWALL.md):
// checked in lord-server's rule store before anything is shown, above the per-app setting. A
// built-in app is "lordos", an isolated one (.lpk, Passwords) "lpk:<id>". Settings' own system
// warnings (battery) are exempt; Linux apps ('linux:…') are checked where their D-Bus call arrives.
function fwNotifyBlocked(app) {
  try {
    if (typeof lord === 'undefined' || !lord.fw || typeof lord.fw.blocks !== 'function') return false;
    // Linux apps and web apps ('lordos-web.…', from lord-web) are checked where their D-Bus call arrives
    if (!app || app === 'settings' || app.startsWith('linux:') || app.startsWith('lordos-web.')) return false;
    const a = getApp(app);
    return !!lord.fw.blocks(a && (a.package || a.isolated) ? `lpk:${app}` : 'lordos', 'no-notifications');
  } catch (e) { return false; }
}

const progressOf = (p) => (typeof p === 'number' && Number.isFinite(p) ? Math.max(0, Math.min(1, p)) : null);

const checkOf = (c) => (c && typeof c.onChange === 'function' ? { label: String(c.label || ''), on: !!c.on, onChange: c.onChange } : null);
// the newest ones, and every question and warning: a question is waiting for its answer, and a warning isn't pushed out by what an app sends
const fit = (l) => { let k = 0; return l.filter((x) => x.ask || x.warning || k++ < MAX_SHOWN); };

// Security warnings of LordOS's own: something was opened or lent, and it may not have been this person. They are shown under Do Not Disturb and with the notifications of their app, or of
// all of them, turned off (without a sound then), alone, and they stay in the centre. The list is closed and this is not an option of notify(), so no app, package or theme can ask for it.
// warnPerson: the notification's id, or 0 when there is nothing on the screen that shows it: whoever asks then does without
export const WARNINGS = Object.freeze({ 'backup-opened': 'backup' });
let banners = 0;                                // how many <NotificationBanner> are mounted: none when the shell isn't there yet, or broke
export function warnPerson(kind, { title, body, actions } = {}) {
  const app = Object.hasOwn(WARNINGS, kind) ? WARNINGS[kind] : null;
  if (!app) throw new Error('notify: not one of the warnings');
  if (!banners) return 0;
  const id = deliver({ app, title, body, actions, timeout: 15000 }, true);
  return notifications.get().some((x) => x.id === id) ? id : 0;
}

export const notify = (n) => deliver(n, false);
function deliver({ app = '', title = '', body = '', actions = [], defaultAction = null, sound: withSound = true, sticky = false, timeout = 6000, onClose, label = '', icon = null, progress = null, whole = false, ask = false, check = null } = {}, warning) {
  app = String(app);
  const ap = appNotifyPrefs(app);
  remember(app);
  const off = !ap.allow || fwNotifyBlocked(app), still = dndActive();
  if (!ask && !warning && off) return 0;                              // not delivered at all
  const id = seq++;
  const n = { id, app, label: String(label), Icon: typeof icon === 'function' ? icon : null, title: String(title), body: String(body), actions: Array.isArray(actions) ? actions.slice(0, 3) : [],
    defaultAction: defaultAction && typeof defaultAction.run === 'function' ? defaultAction : null,
    sticky: !!sticky || !!ask || ap.style === 'alert', ask: !!ask, warning, check: checkOf(check), time: Date.now(), onClose, progress: progressOf(progress), timeout, whole: !!whole };
  if (!ask) notifyHistory.set((l) => [{ id, app: n.app, label: n.label, Icon: n.Icon, title: n.title, body: n.body, time: n.time, actions: n.actions, defaultAction: n.defaultAction, progress: n.progress }, ...l].slice(0, HISTORY));
  // Do Not Disturb or "no banner": kept in the history only, without a sound
  if (!ask && !warning && (still || ap.style === 'none')) return id;
  notifications.set((l) => fit([n, ...l]));
  const tone = toneOf(ap.sound);
  if (withSound && tone && !(ask && still) && !(warning && (still || off || ap.style === 'none'))) sound.play(tone);
  // its time is up: the banner goes, the notification stays in the centre with its buttons ('expired', not 'closed')
  if (!n.sticky) timers.set(id, setTimeout(() => dismissNotification(id, 'expired'), Math.max(1500, timeout)));
  return id;
}

// Changes a notification already given (its texts, buttons, progress, whether it waits): the banner in place when it is
// on screen, and its entry in the history. A banner that stops being sticky goes after its timeout from then. With
// reshow, a banner that was closed (or expired) comes back with the new content (a job's end), as notify would show
// it: not under Do Not Disturb or "no banner", and without a sound. Returns whether the banner is on screen.
export function updateNotification(id, patch = {}, { reshow = false } = {}) {
  if (!id || !patch || typeof patch !== 'object') return false;
  const fix = (x) => {
    const o = { ...x };
    if ('title' in patch) o.title = String(patch.title ?? '');
    if ('body' in patch) o.body = String(patch.body ?? '');
    if ('actions' in patch) o.actions = Array.isArray(patch.actions) ? patch.actions.slice(0, 3) : [];
    if ('defaultAction' in patch) o.defaultAction = patch.defaultAction && typeof patch.defaultAction.run === 'function' ? patch.defaultAction : null;
    if ('check' in patch) o.check = checkOf(patch.check);
    if ('progress' in patch) o.progress = progressOf(patch.progress);
    return o;
  };
  const inHistory = notifyHistory.get().find((x) => x.id === id);
  if (inHistory) notifyHistory.set((l) => l.map((x) => (x.id === id ? fix(x) : x)));
  let shown = notifications.get().find((x) => x.id === id);
  if (shown) {
    const n = fix(shown);
    if ('sticky' in patch) n.sticky = !!patch.sticky || n.ask || appNotifyPrefs(n.app).style === 'alert';
    notifications.set((l) => l.map((x) => (x.id === id ? n : x)));
    shown = n;
  } else if (reshow && inHistory) {
    const ap = appNotifyPrefs(inHistory.app);
    if (dndActive() || ap.style === 'none') return false;
    shown = { ...fix(inHistory), sticky: !!patch.sticky || ap.style === 'alert', time: Date.now(), timeout: 6000 };
    notifications.set((l) => fit([shown, ...l]));
  } else return false;
  clearTimeout(timers.get(id));
  timers.delete(id);
  if (!shown.sticky) timers.set(id, setTimeout(() => dismissNotification(id, 'expired'), Math.max(1500, shown.timeout || 6000)));
  return true;
}

export function dismissNotification(id, reason = 'closed') {
  clearTimeout(timers.get(id));
  timers.delete(id);
  const n = notifications.get().find((x) => x.id === id);
  if (!n) return;
  notifications.set((l) => l.filter((x) => x.id !== id));
  try { n.onClose?.(reason); } catch (e) { console.error('notify onClose:', e); }
}

export const useNotifications = () => useStore(notifications);

// Where the banners go: 'top' (default: below a menu bar) or 'bottom' (above a taskbar, the Classic
// theme). Always on the end side of the line.
let placement = 'top';
export function setBannerPlacement(p) { placement = p === 'bottom' ? 'bottom' : 'top'; }
export const clearNotifyHistory = () => notifyHistory.set([]);

// A click on a notification in a theme's centre (the history): runs its `defaultAction` (a messaging web app opens that
// chat, as a click on its banner does) or, with `a`, one of its buttons; it leaves the history and, when its banner is
// still on screen, the banner goes too. Without a default action a click on the notification itself does nothing
// (false), so the theme keeps its panel open. (QA of 0.8.9.6.2: a click on WhatsApp's message in Flow's clock panel
// did nothing; the history didn't even keep the action.)
export function openNotification(n, a = n?.defaultAction) {
  if (!n || !a || typeof a.run !== 'function') return false;
  notifyHistory.set((l) => l.filter((x) => x.id !== n.id));
  // the action's id as the reason, as runAction does: never 'closed', which would tell a Linux app its notification
  // was closed (and drop it there) before the click reaches it
  if (notifications.get().some((x) => x.id === n.id)) dismissNotification(n.id, a.id || 'action');
  try { a.run(); } catch (e) { console.error('notify:', e); }
  return true;
}

function runAction(n, a) {
  if (!n.ask) dismissNotification(n.id, a.id || 'action');
  try { a.run?.(); } catch (e) { console.error('notify:', e); }
}

function Banner({ n, th }) {
  const [hover, setHover] = useState(false);
  const app = n.app ? getApp(n.app) : null;
  // a running job's first button is Cancel: a click on its message never presses it
  const first = n.ask ? null : n.defaultAction || (n.progress == null ? n.actions[0] : null);
  const running = n.progress != null;
  return h(View, {
    onMouseEnter: () => setHover(true), onMouseLeave: () => setHover(false),
    onClick: () => (first ? runAction(n, first) : running || n.ask ? null : dismissNotification(n.id)),
    style: { width: 340, padding: 12, gap: 8, borderRadius: 14, backgroundColor: th.windowBg, border: `1px solid ${th.separator}`,
      boxShadow: '0 10px 30px rgba(0,0,0,0.4)' },
  },
  h(View, { style: { flexDirection: 'row', gap: 10, alignItems: 'flex-start' } },
    app?.Icon ? h(app.Icon, { size: 34 }) : n.Icon ? h(n.Icon, { size: 34 }) : h(View, { style: { width: 34, height: 34, borderRadius: 8, backgroundColor: th.accent } }),
    h(View, { style: { flex: 1, gap: 2 } },
      h(View, { style: { flexDirection: 'row', gap: 6 } },
        h(Text, { style: { flex: 1, fontSize: 11, color: th.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' } },
          `${app ? appName(app) : n.label}${n.more ? ` · +${n.more}` : ''}`),
        h(Text, { style: { fontSize: 11, color: th.textDim } }, formatTime(new Date(n.time)))),
      h(Text, { style: { fontSize: 13, fontWeight: 700, color: th.text, textAlign: 'start', textOverflow: 'ellipsis', numberOfLines: 2 } }, n.title),
      // a long message (a chat's whole paragraph) is cut to a few lines, more while the pointer is on the banner, or from
      // the start with `whole` (a warning whose end matters: what to do, and what not to)
      n.body ? h(Text, { style: { fontSize: 12, color: th.text, lineHeight: 1.35, textAlign: 'start', textOverflow: 'ellipsis', numberOfLines: hover || n.whole ? BODY_LINES_HOVER : BODY_LINES } }, n.body) : null,
      // the job's progress: a thin bar, filled from the start side of the line (a row follows the direction)
      running ? h(View, { style: { flexDirection: 'row', height: 4, marginTop: 4, borderRadius: 2, overflow: 'hidden', backgroundColor: th.separator } },
        h(View, { style: { width: `${Math.max(2, Math.round(n.progress * 100))}%`, height: 4, borderRadius: 2, backgroundColor: th.accent } })) : null),
    n.ask ? null : h(View, {
      onClick: (e) => { e.stopPropagation(); dismissNotification(n.id); },
      style: { width: 18, height: 18, borderRadius: 9, alignItems: 'center', justifyContent: 'center', backgroundColor: hover ? th.control : 'transparent' },
    }, h(Text, { style: { fontSize: 11, color: th.textDim } }, '×'))),
  n.check ? h(View, { onClick: (e) => { e.stopPropagation(); n.check.onChange(!n.check.on); }, style: { flexDirection: 'row', gap: 8, alignItems: 'center', paddingStart: 44 } },
    h(View, { style: { width: 14, height: 14, flexShrink: 0, borderRadius: 4, alignItems: 'center', justifyContent: 'center', border: `1px solid ${n.check.on ? th.accent : th.textDim}`, backgroundColor: n.check.on ? th.accent : 'transparent' } },
      n.check.on ? h(Text, { style: { fontSize: 10, fontWeight: 700, color: '#fff' } }, '✓') : null),
    h(Text, { style: { flex: 1, fontSize: 12, color: th.text, textAlign: 'start' } }, n.check.label)) : null,
  // three buttons (Sentinela's) don't fit one row of the banner: they wrap whole instead of cutting a label ("It's…")
  n.actions.length ? h(View, { style: { flexDirection: 'row', flexWrap: 'wrap', gap: 8, justifyContent: 'flex-end' } },
    ...n.actions.map((a, i) => h(View, {
      key: a.id || i, onClick: (e) => { e.stopPropagation(); runAction(n, a); },
      style: { height: 26, flexShrink: 0, paddingHorizontal: 12, borderRadius: 7, justifyContent: 'center', backgroundColor: a.primary ? th.accent : th.control },
    }, h(Text, { style: { fontSize: 12, fontWeight: 600, whiteSpace: 'nowrap', color: a.primary ? '#fff' : th.text } }, a.label)))) : null);
}

export function NotificationBanner() {
  const list = useNotifications();
  useEffect(() => { banners++; return () => { banners--; }; }, []);
  // drawn outside the theme's provider: follow the user's light/dark setting
  const base = useTheme(), mode = useStore(settings, (x) => x.mode);
  const th = mode === 'light' ? { ...base, mode: 'light', windowBg: '#f6f6f8', text: '#1d1d1f', textDim: 'rgba(60,60,67,0.62)',
    separator: 'rgba(0,0,0,0.12)', control: '#e2e2e7' } : base;
  const [, force] = useState(0);
  useEffect(() => { if (list.length) force((x) => x + 1); }, [list.length]);
  if (!list.length) return null;
  const area = workArea() || { x: 0, y: 0, w: screen.width, h: screen.height };
  const rtl = direction() === 'rtl';
  const left = rtl ? (area.x || 0) + 12 : (area.x || 0) + (area.w || screen.width) - 352;
  const at = placement === 'bottom'
    ? { bottom: Math.max(0, screen.height - ((area.y || 0) + (area.h || screen.height))) + 12 }
    : { top: (area.y || 0) + 10 };
  const shown = grouped(list);
  if (placement === 'bottom') shown.reverse();          // the newest one next to the taskbar
  return h(View, { style: { position: 'absolute', left, width: 340, gap: 10, ...at } },
    ...shown.map((n) => h(Banner, { key: n.id, n, th })));
}

// Grouping by app (Settings → Notifications): the newest banner of each app, with "+N".
function grouped(list) {
  if (notifyPrefs().grouping === 'off') return list;
  const out = [], seen = new Map();
  for (const n of list) {
    if (n.ask || n.warning) { out.push({ ...n, more: 0 }); continue; }
    const k = n.app || n.label;
    if (seen.has(k)) { seen.get(k).more++; continue; }
    const g = { ...n, more: 0 };
    seen.set(k, g);
    out.push(g);
  }
  return out;
}
