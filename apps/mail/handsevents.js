// handsevents.js — Mail tells Hands' events bus what happened (docs/HANDS.md "App events"; handseventsmodel.js has the
// rules and says what is never told). One observer of lord-maild's answers and events (sdk/mail.js setMailTap) covers
// what Mail does on the server; the window says the rest (the list on the screen, the message opened, a sheet, compose).
// Every event is checked again by lord-server and dropped while Hands isn't recording (sdk/handsevent.js).
import { handsEvent, setMailTap } from '@lordos/sdk';
import { foldersState, requestEvents, mailEvents, viewEvent, listEvent, sheetId, settingsEvent, composeMode, whyOf,
  listGate, listDue, listFlush, listForget, syncingNow } from './handseventsmodel.js';

const st = { order: [], roles: {}, status: {} };
const say = (e) => (e && e.kind ? handsEvent('mail', e.kind, e.detail) : false);

let started = false;
export function startHandsEvents() {
  if (started) return;
  started = true;
  setMailTap((r) => {
    if (r.ev) {
      const was = syncingNow(st);
      for (const e of mailEvents(st, r.ev)) say(e);
      // the sync ended: the count a list held back is told once, after the list read what the sync left
      if (was && !syncingNow(st)) for (const h of held) arm(h, SYNC_SETTLE_MS, true);
      return;
    }
    if (r.op === 'folders' && r.ok) {
      const accounts = Array.isArray(r.data?.accounts) ? r.data.accounts : [];
      st.order = accounts.map((a) => a?.id).filter((id) => typeof id === 'string');
      st.roles = foldersState(accounts);
      return;
    }
    // a message opened is told by the window (sayOpened): Alma and the rules open messages too, unseen
    if (r.op === 'open') return;
    for (const e of requestEvents(st, r)) say(e);
  });
}

export const sayView = (src) => say(viewEvent(st, src));
// The list on the screen, read (List.jsx, Grid.jsx): told when the view or how many it holds changed, and no more often
// than handseventsmodel.js listGate allows (QA ws224, F4: a big mailbox syncing said "list-loaded" with a growing count
// every few seconds for minutes). memo: the list's own {}; view: what names the view (its source and options).
const SYNC_SETTLE_MS = 1500;
const held = new Set();                 // { memo, src, timer, force }: lists with a count waiting to be told
const tellList = (memo, src, count) => { if (!say(listEvent(src, count))) listForget(memo); };
function arm(h, ms, force) {
  if (h.timer) clearTimeout(h.timer);
  h.force = !!force;
  h.timer = setTimeout(() => {
    h.timer = null;
    const count = listFlush(h.memo, Date.now(), syncingNow(st), h.force);
    if (count != null) { held.delete(h); tellList(h.memo, h.src, count); return; }
    const due = listDue(h.memo, Date.now(), syncingNow(st));
    if (due < 0) held.delete(h); else arm(h, Math.max(due, 250), false);
  }, ms);
}
const heldOf = (memo) => { for (const h of held) if (h.memo === memo) return h; return null; };
export function sayListNews(memo, src, view, count) {
  const now = Date.now();
  const g = listGate(memo, view, count, now, syncingNow(st));
  let h = heldOf(memo);
  if (g === 'hold') {
    if (!h) { h = { memo, src, timer: null, force: false }; held.add(h); }
    h.src = src;
    if (!h.timer) arm(h, Math.max(listDue(memo, now, syncingNow(st)), 250), false);
    return;
  }
  if (h) { if (h.timer) clearTimeout(h.timer); held.delete(h); }
  if (g === 'tell') tellList(memo, src, count);
}
// the list went away (its view was closed): nothing of it is told later
export function dropList(memo) { const h = heldOf(memo); if (h) { if (h.timer) clearTimeout(h.timer); held.delete(h); } }
export const sayListFailed = (code) => say({ kind: 'list-failed', detail: { why: whyOf(code) } });
export const sayOpened = (m) => { for (const e of requestEvents(st, { op: 'open', ok: true, data: m || {} })) say(e); };
export const sayOpenFailed = (code) => say({ kind: 'open-failed', detail: { why: whyOf(code) } });
// a sheet of the main window: told when one an agent may know of opens, and when that one closes
let sheetTold = false;
export function saySheet(sheet) {
  const id = sheetId(sheet);
  if (id) { sheetTold = true; say({ kind: 'dialog-opened', detail: { id } }); } else if (sheetTold) { sheetTold = false; say({ kind: 'dialog-closed' }); }
}
export const saySettingsPage = (page, personOnly) => say(settingsEvent(page, personOnly));
export const sayCompose = (open, draft) => say(open ? { kind: 'compose-opened', detail: { mode: composeMode(draft) } } : { kind: 'compose-closed' });
