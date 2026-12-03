// handsevents.js — Contacts tells Hands' events bus what happened (docs/HANDS.md "App events"; handseventsmodel.js has
// the rules and says what is never told). One observer of lord-maild's answers (sdk/mail.js setMailTap) covers what was
// saved, deleted or imported; the window says the rest (the list on the screen, a card shown, the edit mode). Every
// event is checked again by lord-server and dropped while Hands isn't recording. Only in Contacts' own process.
import { handsEvent, setMailTap } from '@lordos/sdk';
import { listEvent, draftEvent, draftMode, requestEvents } from './handseventsmodel.js';

const say = (e) => { if (e && e.kind) handsEvent('contacts', e.kind, e.detail); };

let started = false;
export function startHandsEvents() {
  if (started || typeof lord === 'undefined' || typeof lord.appId !== 'string') return;
  started = true;
  setMailTap((r) => { if (!r.ev) for (const e of requestEvents(r)) say(e); });
}

export const sayList = (src, query, list) => say(listEvent(src, query, list));
export const sayLoadFailed = () => say({ kind: 'load-failed' });
export const sayOpened = () => say({ kind: 'contact-opened' });
let draftTold = '';
export function sayDraft(draft) {
  const e = draftEvent(draft, draftTold);
  if (!e) return;
  draftTold = draftMode(draft);
  say(e);
}
