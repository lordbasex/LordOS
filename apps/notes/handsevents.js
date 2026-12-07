// handsevents.js — Notes tells Hands' events bus what happened (docs/HANDS.md "App events"; handseventsmodel.js has the
// rules and says what is never told). One observer of the store (store.js setNotesTap: a note made, deleted, written)
// and the window's own calls (the list, the note shown, an import). Every event is checked again by lord-server and
// dropped while Hands isn't recording (sdk/handsevent.js).
import { handsEvent } from '@lordos/sdk';
import { setNotesTap } from './store.js';
import { storeEvent, listEvent, openedEvent, importEvent } from './handseventsmodel.js';

const say = (e) => { if (e && e.kind) handsEvent('notes', e.kind, e.detail); };

let started = false;
export function startHandsEvents() {
  if (started) return;
  started = true;
  setNotesTap((what) => say(storeEvent(what)));
}

export const sayList = (list) => say(listEvent(list));
export const sayOpened = (slug, mode) => say(openedEvent(slug, mode));
export const sayImport = (paths, made) => say(importEvent(paths, made));
