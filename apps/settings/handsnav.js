// handsnav.js — where Settings → Artificial intelligence → Hands opens (handspagemodel.js has the rule): the page
// chosen last while this Settings window is open (index.jsx forgets it when the window closes), and the place a bare
// "hands" stands for now: General → Settings while Hands is paused, that last page, the agent connected, or General →
// Settings.
import { createStore, handsStatus, handsStopped, handsGrantPaused, handsPausedNotice } from '@lordos/sdk';
import { handsResolve, handsPageOf, isHandsPlace } from './handspagemodel.js';

export const handsLast = createStore(null);

// sub: an AI sub-page ("voice", "hands", "hands/alma"); a Hands one comes back as the place of a real page
export function handsPlaceFor(sub) {
  if (!isHandsPlace(sub)) return sub;
  if (handsPageOf(sub)) return sub;
  const st = handsStatus.get();
  return handsResolve(sub, st, { paused: handsGrantPaused(st, handsStopped.get()) || handsPausedNotice(st), last: handsLast.get() });
}
