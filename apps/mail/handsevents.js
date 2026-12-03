// handsevents.js — Mail tells Hands' events bus what happened (docs/HANDS.md "App events"; handseventsmodel.js has the
// rules and says what is never told). One observer of lord-maild's answers and events (sdk/mail.js setMailTap) covers
// what Mail does on the server; the window says the rest (the list on the screen, the message opened, a sheet, compose).
// Every event is checked again by lord-server and dropped while Hands isn't recording (sdk/handsevent.js).
import { handsEvent, setMailTap } from '@lordos/sdk';
import { foldersState, requestEvents, mailEvents, viewEvent, listEvent, sheetId, settingsEvent, composeMode, whyOf } from './handseventsmodel.js';

const st = { order: [], roles: {}, status: {} };
const say = (e) => (e && e.kind ? handsEvent('mail', e.kind, e.detail) : false);

let started = false;
export function startHandsEvents() {
  if (started) return;
  started = true;
  setMailTap((r) => {
    if (r.ev) { for (const e of mailEvents(st, r.ev)) say(e); return; }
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
// → true when Hands recorded it (the list tells the same view and count once: List.jsx, Grid.jsx)
export const sayList = (src, total) => say(listEvent(src, total));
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
