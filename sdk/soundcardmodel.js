// soundcardmodel.js — a built-in or USB sound card's output mode (its PipeWire profile) and the two repairs LordOS
// makes by itself (issue #332). Pure logic for sdk/soundcards.js and Settings → Sound (tests:
// server/tests/sound_card_model_test.mjs). Bluetooth cards have their own rules (sdk/btaudiomodel.js).
//
// A card has one profile per way of using it (lord.sound.state().cards[].profiles, from PipeWire):
//   "output:analog-stereo+input:analog-stereo", "output:hdmi-stereo", "output:hdmi-surround71-extra1"…
//   "HiFi", "HiFi (Headphones, Mic1)"…   on cards described by ALSA's use case files (alsa-ucm-conf)
//   "pro-audio"                          every channel raw, for music tools: no jack detection, so plugging
//                                        headphones or a display changes nothing
//   "off"                                the card gives no output and no input
// The report: a card left on "pro-audio" (not by LordOS, which never sets it), the default output an HDMI output
// with nothing that plays, and Settings showed no way to see or change either.
//
//   modeChoices(card, tr)   the rows of a card's pop-up: [[profile, label], …], usable ones first
//   modeLabel(profile, tr)  a profile's name for a person
//   cardRepairs(st, mem)    cards on "pro-audio" that get their best profile, once per card (never a card that is
//                           "off": the person or WirePlumber turned it off, and turning it on can bring up a microphone)
//   outputMove(st, mem)     the default output has nothing connected and another one has: { from, to }
//
// mem is what LordOS remembers (settings.sound, sdk/soundcards.js): { modes: { [card name]: profile } the person's
// own choices (a click in Settings, or Undo on the notice), fixed: { [card name]: profile it was on } cards already
// repaired once, output: the output the person chose last, moved: [outputs already moved away from, this session] }.
// A person's choice is never undone: a card with an entry in modes is left alone whatever its profile, and so is a
// default output that is the person's own.
import { isBluetoothCard } from './btaudiomodel.js';

const cardsOf = (st) => (st && Array.isArray(st.cards) ? st.cards : []);
const sinksOf = (st) => (st && Array.isArray(st.sinks) ? st.sinks : []).filter((x) => x && x.name);
const profilesOf = (card) => (card && Array.isArray(card.profiles) ? card.profiles : []).filter((p) => p && p.name);
const usable = (p) => !!p && p.available !== false;
const best = (list) => list.reduce((a, p) => (!a || p.priority > a.priority ? p : a), null);
const own = (o, k) => !!o && Object.prototype.hasOwnProperty.call(o, k);

export const STUCK_PROFILES = ['pro-audio', 'off'];
// what the repair leaves (issue #332's case); "off" is never repaired (review 2026-12-05: a webcam's microphone or a
// graphics card's HDMI audio the person turned off came back on at the next session start)
export const REPAIRED_PROFILE = 'pro-audio';
export const isModeCard = (card) => !!card && !!card.name && !isBluetoothCard(card);
export const stuckProfile = (card) => (isModeCard(card) && STUCK_PROFILES.includes(card.activeProfile) ? card.activeProfile : null);

// ---- names ----

// "analog-surround-51" → { dev: 'analog', layout: 'surround', ch: '5.1', n: 0 }; null for a name this doesn't know.
const CH = { 21: '2.1', 40: '4.0', 41: '4.1', 50: '5.0', 51: '5.1', 71: '7.1' };
function part(s) {
  let m = /^analog-(stereo|mono)$/.exec(s);
  if (m) return { dev: 'analog', layout: m[1], ch: '', n: 0 };
  m = /^analog-surround-(\d\d)$/.exec(s);
  if (m && CH[m[1]]) return { dev: 'analog', layout: 'surround', ch: CH[m[1]], n: 0 };
  m = /^hdmi-(stereo|surround|surround71)(?:-extra(\d+))?$/.exec(s);
  if (m) return { dev: 'hdmi', layout: m[1] === 'stereo' ? 'stereo' : 'surround', ch: m[1] === 'stereo' ? '' : m[1] === 'surround' ? '5.1' : '7.1', n: m[2] ? Number(m[2]) + 1 : 0 };
  m = /^iec958-stereo$/.exec(s);
  if (m) return { dev: 'digital', layout: 'stereo', ch: '', n: 0 };
  return null;
}
const PLAIN_MIC = /^(analog-stereo|analog-mono|mono-fallback|stereo-fallback)$/;

// What a profile's name says: { kind: 'off' | 'pro' | 'parts' | 'other', out, mic } (out: a part or null; mic: 'none',
// 'plain' or 'other').
export function parseProfile(name) {
  const s = String(name || '');
  if (s === 'off') return { kind: 'off' };
  if (s === 'pro-audio') return { kind: 'pro' };
  let out = null, input = null, bad = false;
  for (const piece of s.split('+')) {
    const m = /^(output|input):(.+)$/.exec(piece);
    if (!m || (m[1] === 'output' ? out : input) !== null) { bad = true; break; }
    if (m[1] === 'output') out = m[2]; else input = m[2];
  }
  if (bad || (out === null && input === null)) return { kind: 'other' };
  const o = out === null ? null : part(out);
  if (out !== null && !o) return { kind: 'other' };
  if (input !== null && !PLAIN_MIC.test(input)) return { kind: 'other' };
  return { kind: 'parts', out: o, mic: input === null ? 'none' : 'plain' };
}

const OUT_KEYS = {
  'analog:stereo': 'settings.sound.mode.analogStereo', 'analog:surround': 'settings.sound.mode.analogSurround',
  'hdmi:stereo': 'settings.sound.mode.hdmiStereo', 'hdmi:surround': 'settings.sound.mode.hdmiSurround',
  'digital:stereo': 'settings.sound.mode.digitalStereo',
};

// A profile's name for a person. tr is t(); a name this doesn't know keeps the server's own description.
export function modeLabel(profile, tr) {
  const p = profile && typeof profile === 'object' ? profile : { name: profile };
  const fallback = p.description || p.name || '';
  const x = parseProfile(p.name);
  if (x.kind === 'off') return tr('settings.sound.mode.off');
  if (x.kind === 'pro') return tr('settings.sound.mode.pro');
  if (x.kind !== 'parts') return fallback;
  if (!x.out) return tr('settings.sound.mode.micOnly');
  const key = OUT_KEYS[`${x.out.dev}:${x.out.layout}`];
  if (!key) return fallback;
  let label = tr(key, { n: x.out.ch });
  if (x.out.n > 1) label = `${label} (${x.out.n})`;                 // the card's second, third… HDMI output
  return x.mic === 'plain' ? tr('settings.sound.mode.withMic', { name: label }) : label;
}

// The rows of a card's pop-up: usable profiles by priority (what WirePlumber would pick first), then "pro-audio",
// "off" last; a profile with nothing connected is left out unless it is the active one, and says so.
export function modeChoices(card, tr) {
  if (!isModeCard(card)) return [];
  const all = profilesOf(card);
  const rank = (p) => (p.name === 'off' ? 2 : p.name === 'pro-audio' ? 1 : 0);
  const rows = all.filter((p) => usable(p) || p.name === card.activeProfile || rank(p))
    .sort((a, b) => rank(a) - rank(b) || (b.priority || 0) - (a.priority || 0));
  const seen = new Map();
  const out = rows.map((p) => {
    let label = modeLabel(p, tr);
    if (!usable(p) && !rank(p)) label = tr('settings.sound.mode.notConnected', { name: label });
    seen.set(label, (seen.get(label) || 0) + 1);
    return [p.name, label, p];
  });
  // two profiles that read the same (a name this doesn't know twice): the server's description tells them apart
  return out.map(([name, label, p]) => [name, seen.get(label) > 1 && p.description && p.description !== label ? `${label} — ${p.description}` : label]);
}

// Whether the card is worth a row in Settings: it has a mode to use now (a graphics card's HDMI audio that is off
// because no display is connected has none, and gets no row), or it sits on "pro-audio".
export const hasModes = (card) => isModeCard(card)
  && (card.activeProfile === 'pro-audio' || profilesOf(card).some((p) => usable(p) && !STUCK_PROFILES.includes(p.name)));

// ---- a card on "pro-audio" ----

// The profile a card on "pro-audio" goes to: usable, never "off" or "pro-audio", and never one that brings up inputs
// the card did not expose on "pro-audio" (a microphone LordOS would turn on by itself) unless it is the card's only
// usable profile that plays. Output-only profiles go first, whatever their priority; a card with no output at all
// (a USB microphone) gets its best input with no more inputs than it had. null for a card not on "pro-audio".
export function bestProfile(card) {
  if (!card || card.activeProfile !== REPAIRED_PROFILE) return null;
  const all = profilesOf(card);
  const cur = all.find((p) => p.name === REPAIRED_PROFILE);
  const had = cur && cur.sources > 0 ? cur.sources : 0;
  const real = all.filter((p) => usable(p) && !STUCK_PROFILES.includes(p.name));
  const outs = real.filter((p) => p.sinks > 0);
  return best(outs.filter((p) => !(p.sources > 0)))
    || best(outs.filter((p) => !(p.sources > had)))
    || (outs.length === 1 ? outs[0] : null)
    || best(real.filter((p) => !(p.sinks > 0) && p.sources > 0 && !(p.sources > had)))
    || null;
}

// The repair of one card, or null: { card, name, label, from, to }. Only a card that isn't Bluetooth, sits on
// "pro-audio", has a profile to go to, was never repaired before and whose mode the person never chose.
export function cardRepair(card, mem) {
  const from = stuckProfile(card);
  if (from !== REPAIRED_PROFILE) return null;
  if (own(mem && mem.modes, card.name) || own(mem && mem.fixed, card.name)) return null;
  const to = bestProfile(card);
  return to ? { card: card.index, name: card.name, label: card.description || card.name, from, to: to.name } : null;
}

export const cardRepairs = (st, mem) => (st && st.connected === false ? [] : cardsOf(st).map((c) => cardRepair(c, mem)).filter(Boolean));

// mem after a repair was made / after the person chose a mode (a choice also ends any repair of that card).
export const afterRepair = (mem, r) => ({ ...(mem || {}), fixed: { ...((mem && mem.fixed) || {}), [r.name]: r.from } });
export const afterModeChoice = (mem, name, profile) => ({ ...(mem || {}), modes: { ...((mem && mem.modes) || {}), [name]: profile } });

// ---- a default output nobody hears ----

const activePort = (dev) => (dev && Array.isArray(dev.ports) ? dev.ports.find((p) => p && p.name === dev.activePort) || null : null);
// Nothing is connected to it: its port says so (an HDMI output with no display that plays sound, headphones not
// plugged). An output with no ports, or whose port can't tell, is never taken as dead.
export function nothingConnected(dev) {
  const ports = dev && Array.isArray(dev.ports) ? dev.ports.filter(Boolean) : [];
  if (!ports.length) return false;
  const act = activePort(dev);
  return act ? act.available === false : ports.every((p) => p.available === false);
}
// How good an output is to move to: 2 its port says something is connected, 1 it can't tell (built-in speakers
// usually), 0 not a candidate (nothing connected, or not a device of a card: a virtual or dummy output).
function outputRank(dev) {
  if (!dev || !(dev.card >= 0) || nothingConnected(dev)) return 0;
  const act = activePort(dev);
  return act && act.available === true ? 2 : 1;
}

// The default output has nothing connected and another output has: { from, to, fromLabel, toLabel }, else null.
// Never when the default output is the one the person chose, and once per output and session.
export function outputMove(st, mem) {
  if (!st || st.connected === false) return null;
  const sinks = sinksOf(st);
  const def = sinks.find((x) => x.default);
  if (!def || !nothingConnected(def)) return null;
  if (mem && mem.output === def.name) return null;
  if (mem && Array.isArray(mem.moved) && mem.moved.includes(def.name)) return null;
  let to = null, rank = 0;
  for (const s of sinks) {
    const r = s === def ? 0 : outputRank(s);
    if (r > rank) { to = s; rank = r; }
  }
  return to ? { from: def.name, to: to.name, fromLabel: def.description || def.name, toLabel: to.description || to.name } : null;
}
