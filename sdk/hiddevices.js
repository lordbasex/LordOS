// hiddevices.js — the special keys and buttons of keyboards and mice, in every theme (docs/SHORTCUTS.md,
// "Special keys and buttons"). The rules are plain data and functions in hiddevicemodel.js; this file runs them.
//
//   hidDevices / refreshDevices()   the keyboards and mice lord-server has (lord.input.hidDevices), with their profile
//   devicePrefs() / setKeyAction(devId, code, action)   settings.inputDevices, what the person chose per device
//   startCapture(devId, onKey) / stopCapture()   Settings' "Press a key…": the next key or button of that device
//   runAction(action)               what an action does
//
// sdk/shortcuts.js asks hwKey(e) before its own table and hwDefault(e) after it: a key the person gave an action
// on the device that sent it does that; one that no shortcut takes does its default (the emoji key opens Emoji &
// Symbols). A mouse's back and forward buttons arrive here from runtime/events.js ('auxbutton') when no Linux app
// is under the pointer. The keys and buttons given an action are kept from Linux apps on that device only
// (lord.wayland.claimKeys, server/src/wl/keygrab.c). Nothing here runs a command or opens a path.
import { addListener } from '@lordos/runtime';
import PROFILES from '../assets/devices/profiles.json';
import { createStore } from './store.js';
import { settings } from './settings.js';
import { t } from './i18n.js';
import { toast } from './clipboard.js';
import { wm, getApp } from './windows.js';
import { spotlight } from './spotlight.js';
import { toggleClipboardPanel } from './clipboard.js';
import { toggleEmojiPanel } from './emoji.jsx';
import { hasNowPlaying, mediaToggle, mediaNext, mediaPrev, mediaStop } from './media.js';
import { volumeUp, volumeDown, volumeMute, brightnessUp, brightnessDown, keyLightUp, keyLightDown, keyLightToggle, micMute } from './hwkeys.js';
import { speakSelection } from './voice.js';
import { liveSpeech } from './livespeech.jsx';
import { toggleOverview } from './overview.jsx';
import { notifyPrefs, dndActive } from './notify.js';
import { defaultOpenerId } from './defaults.js';
import { runShortcut, runLauncher } from './shortcuts.js';
import {
  decodeBits, deviceId, deviceKinds, matchProfile, cleanPrefs, resolveAction, claimList, isAssignable, isRepeatable, validAction,
  auxCode, KEY_BACK, KEY_FORWARD, SPECIAL_KEYS,
} from './hiddevicemodel.js';

export { PROFILES };

const has = (ns) => typeof lord !== 'undefined' && typeof lord[ns] !== 'undefined';

// [{ ...device, id: 'vvvv:pppp', kind, profile }], keyboards and mice only, one row per vendor:product.
export const hidDevices = createStore([]);
export function refreshDevices() {
  let list = [];
  try { list = has('input') && lord.input.hidDevices ? lord.input.hidDevices() || [] : []; } catch (e) { list = []; }
  const seen = new Set(), out = [];
  for (const d of list) {
    const id = deviceId(d), profile = matchProfile(PROFILES, d);
    for (const kind of deviceKinds(d, profile)) {
      if (seen.has(`${id}/${kind}`)) continue;
      seen.add(`${id}/${kind}`);
      out.push({ ...d, id, kind, profile });
    }
  }
  if (JSON.stringify(out.map((d) => [d.id, d.kind, d.name, d.keys])) !== JSON.stringify(hidDevices.get().map((d) => [d.id, d.kind, d.name, d.keys]))) hidDevices.set(out);
  return out;
}

export const devicePrefs = (s = settings.get()) => cleanPrefs(s.inputDevices);

// action: one of hiddevicemodel.js' ACTIONS, 'app:<id>', 'shortcut:<id>', or null for the default.
export function setKeyAction(devId, code, action) {
  if (!isAssignable(code) || (action !== null && !validAction(action))) return false;
  settings.set((s) => {
    const prefs = cleanPrefs(s.inputDevices);
    const keys = { ...(prefs[devId]?.keys || {}) };
    if (action === null) delete keys[String(code)]; else keys[String(code)] = action;
    const next = { ...prefs, [devId]: { keys } };
    if (!Object.keys(keys).length) delete next[devId];
    return { ...s, inputDevices: cleanPrefs(next) };
  });
  return true;
}
export function resetDevice(devId) {
  settings.set((s) => { const prefs = { ...cleanPrefs(s.inputDevices) }; delete prefs[devId]; return { ...s, inputDevices: prefs }; });
}

// ---- what an action does ----

const lockScreen = () => { if (has('session') && lord.session.managed()) lord.session.lock(); };
function toggleDnd() {
  const on = !dndActive();
  settings.set((x) => ({ ...x, notifications: { ...notifyPrefs(x), dnd: on } }));
  toast.set(t(on ? 'shell.hwkeys.dndOn' : 'shell.hwkeys.dndOff'));
}
function openBrowser() {
  try {
    const def = defaultOpenerId('x-scheme-handler/https');
    if (def && has('apps')) lord.apps.launch(def.replace(/\.desktop$/, ''));
  } catch (e) { /* no browser */ }
}
// Back and Forward go to whatever has the keyboard, a Linux app or a LordOS one (the on-screen keyboard's tap
// takes these two keys, server/src/osk.c).
const navigate = (code) => { if (has('input')) lord.input.tap(code, 0); };

const RUN = {
  none: () => {},
  'media.playPause': () => { if (hasNowPlaying()) mediaToggle(); },
  'media.next': () => { if (hasNowPlaying()) mediaNext(); },
  'media.prev': () => { if (hasNowPlaying()) mediaPrev(); },
  'media.stop': () => { if (hasNowPlaying()) mediaStop(); },
  'volume.up': volumeUp, 'volume.down': volumeDown, 'volume.mute': volumeMute, 'mic.mute': micMute,
  'brightness.up': brightnessUp, 'brightness.down': brightnessDown,
  'keylight.up': keyLightUp, 'keylight.down': keyLightDown, 'keylight.toggle': keyLightToggle,
  'screenshot.full': () => runShortcut('capture.full'), 'screenshot.area': () => runShortcut('capture.area'),
  'screenshot.panel': () => runShortcut('capture.panel'),
  emoji: () => toggleEmojiPanel(), search: () => spotlight.toggle(), launcher: () => runLauncher(), overview: () => toggleOverview(),
  lock: lockScreen, dnd: toggleDnd, clipboard: () => toggleClipboardPanel('quick'),
  speakSelection: () => speakSelection(), liveSpeech: () => liveSpeech.toggle(),
  'nav.back': () => navigate(KEY_BACK), 'nav.forward': () => navigate(KEY_FORWARD), browser: openBrowser,
};

// Runs an action; false for 'pass' (the key goes on) and for anything unknown.
export function runAction(action, e) {
  if (!action || action === 'pass') return false;
  if (RUN[action]) { RUN[action](e); return true; }
  if (action.startsWith('app:')) { const id = action.slice(4); if (getApp(id)) wm.open(id); return true; }
  if (action.startsWith('shortcut:')) { runShortcut(action.slice(9), e); return true; }
  return false;
}

// ---- keys from the shortcut dispatcher ----

const source = () => { try { return has('input') && lord.input.keySource ? lord.input.keySource() : ''; } catch (e) { return ''; } };
function profileOf(devId) {
  if (!devId) return null;
  let d = hidDevices.get().find((x) => x.id === devId);
  if (!d) d = refreshDevices().find((x) => x.id === devId);       // plugged in since the last look
  return d?.profile || null;
}

// The person's choice for this key on the device that sent it: { action, repeat } or null.
export function hwKey(e) {
  const devId = source();
  if (!devId) return null;
  const own = devicePrefs()[devId]?.keys?.[String(e.code)];
  return own ? { action: own, repeat: isRepeatable(own) } : null;
}

// The default for a key no shortcut took: { action, repeat } or null (no action of LordOS's: the key goes on).
export function hwDefault(e) {
  const devId = source();
  const action = resolveAction(e.code, devId, devicePrefs(), profileOf(devId));
  if (!action || action === 'pass' || action === 'nav.back' || action === 'nav.forward') return null;
  // the media keys are BASE's, which leaves them to the listeners when nothing plays: so do the defaults
  if (action.startsWith('media.') && SPECIAL_KEYS.get(e.code)?.def === action) return null;
  return { action, repeat: isRepeatable(action) };
}

// ---- "Press a key…" ----

let capture = null;            // { devId, onKey }
const capturedDown = new Set();
export function startCapture(devId, onKey) { capture = { devId, onKey }; }
export function stopCapture() { capture = null; }

function captureCode(code, down, devId) {
  if (!capture) return capturedDown.delete(code);
  if (!down) return capturedDown.delete(code);
  if (capture.devId && devId && devId !== capture.devId) return false;          // another keyboard: it types as usual
  const cb = capture.onKey;
  if (code === 1) { capture = null; capturedDown.add(code); cb(null); return true; }      // Esc: cancel
  if (!isAssignable(code)) { capturedDown.add(code); cb({ code, refused: true }); return true; }
  capture = null;
  capturedDown.add(code);
  cb({ code });
  return true;
}
// From the dispatcher, before anything else: true when Settings took the key.
export function hwCapture(e) {
  if (!capture && !capturedDown.size) return false;
  return captureCode(e.code, e.down, source());
}

// ---- a mouse's back and forward buttons over LordOS (runtime/events.js) ----

function onAuxButton(ev) {
  const code = auxCode(ev.button), devId = source();
  if (!code) return;
  if ((capture || capturedDown.size) && captureCode(code, ev.down, devId)) return;
  if (!ev.down) return;
  const action = resolveAction(code, devId, devicePrefs(), profileOf(devId));
  // back and forward to the LordOS app in front, as its Back and Forward keys: only its key listeners hear them
  if (action === 'nav.back' || action === 'nav.forward') {
    const k = action === 'nav.back' ? KEY_BACK : KEY_FORWARD;
    globalThis.__lordKey?.(k, 1);
    globalThis.__lordKey?.(k, 0);
    return;
  }
  runAction(action, ev);
}

// ---- keeping the assigned keys from Linux apps ----

let lastClaims = '';
function syncClaims() {
  if (!has('wayland') || !lord.wayland.claimKeys) return;
  const devices = hidDevices.get().map((d) => ({ dev: d, profile: d.profile }));
  const list = claimList(devicePrefs(), devices);
  const key = JSON.stringify(list);
  if (key === lastClaims) return;
  lastClaims = key;
  try { lord.wayland.claimKeys(list); } catch (e) { /* not in this process */ }
}

let started = false;
export function startHidDevices() {
  if (started) return;
  started = true;
  refreshDevices();
  syncClaims();
  settings.subscribe(syncClaims);
  hidDevices.subscribe(syncClaims);
  addListener('auxbutton', onAuxButton);
  // a keyboard or mouse plugged in or out: the list, and so the claims, follow within seconds (reading it is a copy
  // of what lord-server already has, no device is opened)
  setInterval(refreshDevices, 3000);
}

export { decodeBits };
