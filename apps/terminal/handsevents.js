// handsevents.js — the Terminal tells Hands' events bus what happened (docs/HANDS.md "App events"; handseventsmodel.js
// has the rules and says what is never told): a command ended (state.js setTermTap, the shell's own mark) and a tab
// opened or closed (the windows' store). Every event is checked again by lord-server and dropped while Hands isn't
// recording (sdk/handsevent.js).
import { handsEvent } from '@lordos/sdk';
import { wins, setTermTap } from './state.js';
import { commandEvent, tabCounts, tabEvents } from './handseventsmodel.js';

const say = (e) => { if (e && e.kind) handsEvent('terminal', e.kind, e.detail); };

let started = false;
export function startHandsEvents() {
  if (started) return;
  started = true;
  setTermTap((what) => { if (what.op === 'command') say(commandEvent(what.code)); });
  let counts = tabCounts(wins.get());
  wins.subscribe(() => {
    const now = tabCounts(wins.get());
    for (const e of tabEvents(counts, now)) say(e);
    counts = now;
  });
}
