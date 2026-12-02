// handsevent.js — an app tells Hands' events bus what happened in it (docs/HANDS.md "App events"; handseventmodel.js).
//
//   handsEvent(app, kind, detail)   e.g. handsEvent('mail', 'messages-moved', { count: 3, to: 'trash' })
//
// An isolated system app goes through the broker (lord.broker.handsEvent): lord-server names the source itself, the app
// argument is not sent. An app in the desktop's own process uses lord.hands.appEvent(app, …). Either way lord-server checks
// the kind and the detail against that app's closed vocabulary and drops the event while Hands isn't recording; after
// such an answer nothing is sent for two seconds. Never throws and returns nothing an app should act on: an event is a
// courtesy to the agent, never part of the app's own work.
import { eventWord, eventDetail, backoff } from './handseventmodel.js';

let until = 0;

export function handsEvent(app, kind, detail) {
  try {
    if (typeof lord === 'undefined' || !eventWord(kind)) return false;
    const now = Date.now();
    if (now < until) return false;
    const d = eventDetail(detail);
    let res = -1;
    if (typeof lord.appId === 'string' && typeof lord.broker?.handsEvent === 'function') res = lord.broker.handsEvent(kind, d);
    else if (typeof lord.hands?.appEvent === 'function' && eventWord(app)) res = lord.hands.appEvent(app, kind, d);
    else return false;
    until = backoff(until, res, now);
    return res === 0;
  } catch (e) { return false; }
}
