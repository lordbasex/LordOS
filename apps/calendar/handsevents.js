// handsevents.js — Calendar tells Hands' events bus what happened (docs/HANDS.md "App events"; handseventsmodel.js has
// the rules and says what is never told). One observer of lord-maild's answers (sdk/mail.js setMailTap) covers what was
// saved or deleted; the window says the rest (its view, the events read, the editor's sheet). Every event is checked
// again by lord-server and dropped while Hands isn't recording (sdk/handsevent.js). Only in Calendar's own process.
import { handsEvent, setMailTap } from '@lordos/sdk';
import { viewEvent, loadedEvent, sheetEvent, sheetMode, requestEvents } from './handseventsmodel.js';

const say = (e) => { if (e && e.kind) handsEvent('calendar', e.kind, e.detail); };

let started = false;
export function startHandsEvents() {
  if (started || typeof lord === 'undefined' || typeof lord.appId !== 'string') return;
  started = true;
  setMailTap((r) => { if (!r.ev) for (const e of requestEvents(r)) say(e); });
}

export const sayView = (view) => say(viewEvent(view));
export const sayLoaded = (view, events) => say(loadedEvent(view, events));
export const sayLoadFailed = () => say({ kind: 'load-failed' });
let sheetTold = '';
export function saySheet(sheet) {
  const e = sheetEvent(sheet, sheetTold);
  if (!e) return;
  sheetTold = sheetMode(sheet);
  say(e);
}
