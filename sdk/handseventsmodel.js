// handseventsmodel.js — the desktop's events for Hands (docs/HANDS.md "Events"; step 4 of the Hands plan): what changed
// between two looks at the desktop, as closed words. Pure: sdk/hands.jsx takes the looks and gives each event to
// lord-server (lord.hands.event), which checks the kind against its own closed list and every byte against the events'
// alphabets (server/src/hands/handsev.h).
//
// An event never carries content: a kind, the window's id and its app's id (what windows_context already lists), and a
// detail of closed words and numbers. No title, no text of a dialog, no notification's words. A window of a person-only
// app or a protected one tells only that it opened, closed and got the focus; what happens inside it is not told.
//
//   look = { windows: [{ id, app, focused, minimized, kind, quiet, dialogs, guarded, sheets }], desktopDialogs, prompt,
//            notes: [{ id, app }] }
//   desktopEvents(prev, next) → [{ kind, detail, app, win }]   ([] for the first look: nothing is "new" then)

export const DESKTOP_EVENT_KINDS = Object.freeze([
  'window-opened', 'window-closed', 'window-focused', 'window-minimized', 'window-restored',
  'dialog-opened', 'dialog-closed', 'sheet-opened', 'sheet-closed', 'prompt-shown', 'prompt-gone', 'notification',
]);
const ID = /^[A-Za-z0-9._:#@+-]{1,128}$/;
const KINDS = new Set(['native', 'linux', 'package']);
export const eventId = (s) => (typeof s === 'string' && ID.test(s) ? s : '');
export const EVENTS_PER_LOOK = 48;      // a storm (a session restoring forty windows) is cut: the agent reads the desktop then

export function desktopEvents(prev, next) {
  const out = [];
  if (!prev || !next) return out;
  const add = (kind, w, detail = '') => {
    if (out.length >= EVENTS_PER_LOOK) return;
    const win = w ? eventId(w.id) : '', app = w ? eventId(w.app) : '';
    // a window whose id or whose app's id can't be said in the events' alphabet: nothing about it (an event with no app
    // would pass an allowlist's filter, which goes by the app)
    if (w && (!win || !app)) return;
    out.push({ kind, detail, app, win });
  };
  const was = new Map((prev.windows || []).map((w) => [w.id, w]));
  const now = new Map((next.windows || []).map((w) => [w.id, w]));
  for (const [id, w] of was) if (!now.has(id)) add('window-closed', w);
  for (const [id, w] of now) {
    const o = was.get(id);
    if (!o) { add('window-opened', w, `kind=${KINDS.has(w.kind) ? w.kind : 'native'}`); continue; }
    if (!o.minimized && w.minimized) add('window-minimized', w);
    if (o.minimized && !w.minimized) add('window-restored', w);
    if (w.quiet || o.quiet) continue;   // a person-only or protected window: nothing of what goes on inside it
    const d0 = o.dialogs | 0, d1 = w.dialogs | 0;
    if (d1 > d0) add('dialog-opened', w, w.guarded ? 'person-only=1' : '');
    if (d1 < d0) add('dialog-closed', w);
    const s0 = o.sheets | 0, s1 = w.sheets | 0;
    if (s1 > s0) add('sheet-opened', w);
    if (s1 < s0) add('sheet-closed', w);
  }
  const f0 = (prev.windows || []).find((w) => w.focused), f1 = (next.windows || []).find((w) => w.focused);
  if (f1 && (!f0 || f0.id !== f1.id)) add('window-focused', f1);
  const g0 = prev.desktopDialogs | 0, g1 = next.desktopDialogs | 0;
  if (g1 > g0) add('dialog-opened', null, 'of=desktop');
  if (g1 < g0) add('dialog-closed', null, 'of=desktop');
  if (!prev.prompt && next.prompt) add('prompt-shown', null);
  if (prev.prompt && !next.prompt) add('prompt-gone', null);
  const seen = new Set((prev.notes || []).map((n) => n.id));
  for (const n of next.notes || []) {
    if (seen.has(n.id) || out.length >= EVENTS_PER_LOOK) continue;
    const app = eventId(n.app);
    // an app whose id can't be said (a Linux app known only by its shown name): told without it, and not at all under an
    // allowlist (noApp), where nothing of an app that isn't allowed is told
    if (!app && next.noApp === false) continue;
    out.push({ kind: 'notification', detail: '', app, win: '' });
  }
  return out;
}
