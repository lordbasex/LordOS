// handsevents.js — Calendar tells Hands' events bus what happened (docs/HANDS.md "App events"; handseventsmodel.js has
// the rules and says what is never told). One observer of lord-maild's answers (sdk/mail.js setMailTap) covers what was
// saved or deleted; the window says the rest (its view, the events read, the editor's sheet). Every event is checked
// again by lord-server and dropped while Hands isn't recording (sdk/handsevent.js). Only in Calendar's own process.
import { handsEvent, handsNews, handsForget, setMailTap } from '@lordos/sdk';
import { viewEvent, loadedEvent, sheetEvent, sheetMode, requestEvents } from './handseventsmodel.js';

const say = (e) => (e && e.kind ? handsEvent('calendar', e.kind, e.detail) : false);

let started = false;
export function startHandsEvents() {
  if (started || typeof lord === 'undefined' || typeof lord.appId !== 'string') return;
  started = true;
  setMailTap((r) => { if (!r.ev) for (const e of requestEvents(r)) say(e); });
}

export const sayView = (view) => say(viewEvent(view));
// the grid read its events: told when the view, the days shown or how many there are changed. The same days read again
// (every sync of lord-maild has the grid read them) holding as many as before is not news.
const loadedTold = {};
export function sayLoaded(view, events, from, to) {
  const e = loadedEvent(view, events);
  if (e && handsNews(loadedTold, `${view}|${from}|${to}|${e.detail.count}`) && !say(e)) handsForget(loadedTold);
}
export const sayLoadFailed = () => say({ kind: 'load-failed' });
let sheetTold = '';
export function saySheet(sheet) {
  const e = sheetEvent(sheet, sheetTold);
  if (!e) return;
  sheetTold = sheetMode(sheet);
  say(e);
}
