// sound.js — session sound (PipeWire; the client is in C, server/src/sound — see
// docs/SOUND.md). A store with the full state that updates only when something changes,
// also if another program changed it.
//
//   const s = useSound();          // { connected, sinks, sources, inputs, outputs, defaultSink… }
//   const out = defaultSink(s);    // the default output (or null)
//   sound.setVolume('sink', out.index, 0.5); sound.setMute('sink', out.index, true)
import { createStore, useStore } from './store.js';
import { useEffect, useRef } from 'react';
import { planDefault, planMic, pendingTarget, arrivals, micChoices } from './btaudiomodel.js';
import { resolve as resolveWave } from './soundwavemodel.js';
import { withoutVoiceInternals } from './studiomodel.js';
import { meterDesk } from './sourcemodel.js';

const has = () => typeof lord.sound !== 'undefined';
const EMPTY = { connected: false, sinks: [], sources: [], inputs: [], outputs: [] };
// LordOS Studio's Noise Reduction filter (sdk/studiomodel.js): its echo reference and its two streams are nobody's
// outputs or apps, so the lists leave them out; Mic Mode reads the whole state (soundRaw).
let raw = has() ? { ...EMPTY, ...lord.sound.state() } : EMPTY;
export const soundRaw = () => raw;
export const soundState = createStore(withoutVoiceInternals(raw));
export const soundPeak = createStore({ source: -1, level: 0 });

const call = (fn, ...a) => (has() && typeof lord.sound[fn] === 'function' ? lord.sound[fn](...a) : false);

// Bluetooth headsets (issue #78, sdk/btaudiomodel.js): a choice that needs the card's profile switched first
// waits here until the switched card's device shows up, then becomes the default; it gives up after a while.
const PENDING_MS = 10000;
let pending = null;
let seenCards = null;

function apply(plan) {
  pending = plan.pending ? { ...plan.pending, until: Date.now() + PENDING_MS } : null;
  let ok = true;
  for (const [card, profile] of plan.profiles) {
    const done = call('setProfile', card, profile);
    ok = done && ok;
    // (review 2026-12-05) refused (lord-server never lets an AI agent's input bring up a microphone) or not sent: nothing
    // to wait for, so no later state sets that device as the default by itself
    if (!done && pending && pending.card === card) pending = null;
  }
  return plan.setDefault ? call('setDefault', plan.setDefault.kind, plan.setDefault.name) : ok;
}

function onState(st) {
  const arr = arrivals(st, seenCards);                  // a headset that came back in headset mode: high fidelity
  seenCards = arr.seen;
  for (const [card, profile] of arr.profiles) call('setProfile', card, profile);
  if (!pending) return;
  if (Date.now() > pending.until) { pending = null; return; }
  const name = pendingTarget(st, pending);
  if (name) { const { kind } = pending; pending = null; call('setDefault', kind, name); }
}

globalThis.__lordSound = (type, data) => {
  if (type === 'state') { raw = { ...EMPTY, ...data }; soundState.set(withoutVoiceInternals(raw)); onState(soundState.get()); }
  else if (type === 'peak') soundPeak.set(data);
};
if (has()) onState(soundState.get());

// The person's choice of a default device is told to sdk/soundcards.js, which remembers the chosen output (#332).
let choiceHook = null;
export const setSoundChoiceHook = (fn) => { choiceHook = typeof fn === 'function' ? fn : null; };
const chose = (kind, name) => { try { choiceHook?.(kind, name); } catch (e) { /* the choice itself still goes on */ } };

export const sound = {
  available: has,
  setVolume: (kind, index, v) => call('setVolume', kind, index, v),
  setMute: (kind, index, on) => call('setMute', kind, index, !!on),
  // the default output or input; a Bluetooth headset's card gets the profile that choice needs first
  setDefault: (kind, name) => { chose(kind, name); return apply(planDefault(soundState.get(), kind, name)); },
  // a card's profile, one of its own (state.cards[].profiles); Settings sets a card's mode with setCardMode (soundcards.js)
  setProfile: (card, profile) => call('setProfile', card, profile),
  // a headset's microphone that only exists in headset mode (headsetMics): switches it, then makes it the default
  useHeadsetMic: (card) => apply(planMic(soundState.get(), card)),
  setPort: (kind, index, port) => call('setPort', kind, index, port),
  move: (kind, app, to) => call('move', kind, app, to),
  play: (name) => call('play', name),
};

export const useSound = () => useStore(soundState);
export const useSoundPeak = () => useStore(soundPeak);
export const defaultSink = (s) => s.sinks.find((x) => x.default) || s.sinks[0] || null;
// Real microphones (not the outputs' monitors).
export const microphones = (s) => s.sources.filter((x) => x.monitorOf === -1);
export const defaultSource = (s) => microphones(s).find((x) => x.default) || microphones(s)[0] || null;
// Headset microphones that appear only once the headset is switched to headset mode: { card, name, label }.
export const headsetMics = (s) => micChoices(s);

// The sound wave widget's source (sdk/soundwavemodel.js): each shown widget asks for its own; lord.sound.spectrum
// listens to one, the most recently shown widget's, and nothing once none is shown. An app's stream is found again
// in each new state (its index changes when it starts playing again); while it isn't playing, nothing is listened to.
const waveWants = [];
let waveKey = 'off';
function applyWave() {
  const top = waveWants[waveWants.length - 1];
  const r = top ? resolveWave(soundState.get(), top.src) : null;
  const key = r ? r.join(':') : 'off';
  if (key === waveKey) return;
  waveKey = key;
  if (r) call('spectrum', r[0], r[1]); else call('spectrum', null);
}
soundState.subscribe(applyWave);
export function useSpectrumSource(src, on = true) {
  const k = JSON.stringify(src || null);
  useEffect(() => {
    if (!on) return undefined;
    const want = { src };
    waveWants.push(want);
    applyWave();
    return () => {
      const i = waveWants.indexOf(want);
      if (i >= 0) waveWants.splice(i, 1);
      applyWave();
    };
  }, [k, on]);
}

// A microphone's level (sdk/sourcemodel.js meterDesk): lord.sound.meter listens to one at a time, so every window that shows
// a level asks here, never lord.sound itself, and none leaves another without its turn or the microphone open after it.
//   const level = useMicLevel(name, { app, on, front });
//   name: a source's name ('' nothing); app: the app it is for, whose microphone permission lord-server checks (none:
//   Settings → Sound, about the computer's own); on: false listens to nothing; front: the window has the focus
//   → { state: 'on' | 'off' | 'waiting' | 'refused', level: 0..1, retry() }
const meterRev = createStore(0);
const desk = meterDesk((index, app) => (app ? call('meter', index, app) : call('meter', index)) === true, () => meterRev.set((n) => n + 1));
desk.state(soundRaw());
soundState.subscribe(() => desk.state(soundRaw()));
export function useMicLevel(name, { app, on = true, front = true } = {}) {
  const want = useRef(null);
  const peak = useStore(soundPeak);
  useStore(meterRev);
  const go = on && !!name;
  useEffect(() => {
    if (!go) return undefined;
    const w = want.current = desk.add(name, app);
    return () => { want.current = null; desk.remove(w); };
  }, [go, app]);
  useEffect(() => { if (want.current) desk.point(want.current, name); }, [name]);
  useEffect(() => { if (front && want.current) desk.raise(want.current); }, [front]);
  const w = want.current;
  return { state: w ? w.state : 'off', level: w?.state === 'on' && peak.source === desk.listening() ? Math.max(0, Math.min(1, peak.level)) : 0,
    retry: () => { if (want.current) desk.retry(want.current); } };
}
