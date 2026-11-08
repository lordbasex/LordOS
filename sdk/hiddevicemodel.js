// hiddevicemodel.js — the special keys and buttons of keyboards and mice, as plain data and functions
// (docs/SHORTCUTS.md, "Special keys and buttons"). sdk/hiddevices.js runs them in the session; the node test
// tests/hiddevice_test.mjs runs them without one.
//
//   SPECIAL_KEYS              code → { id, def }: every key LordOS gives a meaning, and its default action
//   decodeBits(text)          a capability bitmap as /proc and lord.input.hidDevices() print it → Set of codes
//   deviceId(dev)             'vvvv:pppp', the key settings.inputDevices is saved under
//   matchProfile(list, dev)   the profile of assets/devices/profiles.json for a device, or null
//   deviceKeys(dev, profile, assigned)   the rows Settings shows for it
//   resolveAction(code, devId, prefs, profile)   what a press does: the person's choice, else the default
//   cleanPrefs(raw)           settings.inputDevices with anything not allowed left out
//   claimList(prefs, devices) the keys lord-server keeps from apps per device (lord.wayland.claimKeys)
//
// An action is a closed id ('volume.up', 'lock'…), 'app:<id>' (a LordOS app) or 'shortcut:<id>' (an entry of
// sdk/shortcuts.js). There is no action that runs a command: AGENTS.md.

// Linux input-event-codes.h. Buttons: BTN_SIDE 0x113 (back), BTN_EXTRA 0x114 (forward), BTN_TASK 0x117; a mouse
// that sends BTN_BACK or BTN_FORWARD arrives as BTN_SIDE or BTN_EXTRA (server/src/inputkind.h).
export const BTN_SIDE = 0x113, BTN_EXTRA = 0x114, BTN_TASK = 0x117;
export const KEY_BACK = 158, KEY_FORWARD = 159;

// [code, id, default action]. 'pass': no action of LordOS's; the key goes on to the app (Back, Forward, F13–F24).
const CATALOG = [
  [113, 'mute', 'volume.mute'], [114, 'volumeDown', 'volume.down'], [115, 'volumeUp', 'volume.up'], [248, 'micMute', 'mic.mute'],
  [164, 'playPause', 'media.playPause'], [200, 'play', 'media.playPause'], [201, 'pause', 'media.playPause'],
  [163, 'next', 'media.next'], [165, 'previous', 'media.prev'], [166, 'stop', 'media.stop'],
  [224, 'brightnessDown', 'brightness.down'], [225, 'brightnessUp', 'brightness.up'],
  [229, 'keyLightDown', 'keylight.down'], [230, 'keyLightUp', 'keylight.up'], [228, 'keyLightToggle', 'keylight.toggle'],
  [99, 'printScreen', 'screenshot.full'], [210, 'print', 'screenshot.full'], [0x27a, 'selectiveScreenshot', 'screenshot.area'],
  [0x249, 'emoji', 'emoji'], [0x24a, 'dictate', 'none'], [0x246, 'voiceCommand', 'none'], [0x247, 'assistant', 'none'],
  [0x24f, 'doNotDisturb', 'dnd'], [152, 'lock', 'lock'], [204, 'allApps', 'launcher'], [120, 'scale', 'overview'],
  [217, 'search', 'search'], [140, 'calculator', 'app:calculator'], [144, 'files', 'app:files'], [157, 'computer', 'app:files'],
  [155, 'mail', 'app:mail'], [150, 'browser', 'browser'], [172, 'homePage', 'pass'], [0x243, 'controlPanel', 'app:settings'],
  [KEY_BACK, 'back', 'pass'], [KEY_FORWARD, 'forward', 'pass'],
  [BTN_SIDE, 'buttonBack', 'nav.back'], [BTN_EXTRA, 'buttonForward', 'nav.forward'], [BTN_TASK, 'buttonTask', 'pass'],
];
for (let n = 13; n <= 24; n++) CATALOG.push([170 + n, `f${n}`, 'pass']);      // KEY_F13 183 … KEY_F24 194
export const SPECIAL_KEYS = new Map(CATALOG.map(([code, id, def]) => [code, { code, id, def }]));

export const isButton = (code) => code >= 0x110 && code < 0x120;

// The actions a key or button can be given, in the order Settings lists them.
export const ACTIONS = [
  'none',
  'media.playPause', 'media.next', 'media.prev', 'media.stop',
  'volume.up', 'volume.down', 'volume.mute', 'mic.mute',
  'brightness.up', 'brightness.down', 'keylight.up', 'keylight.down', 'keylight.toggle',
  'screenshot.full', 'screenshot.area', 'screenshot.panel',
  'emoji', 'search', 'launcher', 'overview', 'lock', 'dnd', 'clipboard',
  'speakSelection', 'liveSpeech', 'nav.back', 'nav.forward', 'browser',
];
const ACTION_SET = new Set(ACTIONS);
const REPEATING = new Set(['volume.up', 'volume.down', 'brightness.up', 'brightness.down', 'keylight.up', 'keylight.down']);
export const isRepeatable = (action) => REPEATING.has(action);

const APP_ID = /^[a-z0-9][a-z0-9.-]{0,63}$/;
const SHORTCUT_ID = /^[A-Za-z][\w.-]{0,63}$/;

// A choice that can be saved: a closed id, a LordOS app or a shell shortcut. Never anything with a path or a command.
export function validAction(a) {
  if (typeof a !== 'string' || a.length > 80) return false;
  if (ACTION_SET.has(a)) return true;
  if (a.startsWith('app:')) return APP_ID.test(a.slice(4));
  if (a.startsWith('shortcut:')) return SHORTCUT_ID.test(a.slice(9));
  return false;
}

// What can be given an action: as keygrab_assignable in server/src/wl/keygrab.c. Never a key that types or
// edits, a modifier, Esc, the arrows or F1–F12.
const NOT_ASSIGNABLE = new Set([117, 121, 122, 123, 124, 125, 126, 127, 179, 180, 240]);
export function isAssignable(code) {
  if (!Number.isInteger(code) || NOT_ASSIGNABLE.has(code)) return false;
  if (code === 99 || (code >= 113 && code < 0x100)) return true;            // Print Screen, and from Mute up
  if (code >= BTN_SIDE && code <= BTN_TASK + 8) return true;
  if (code >= 0x160 && code <= 0x2ff) return !(code >= 0x220 && code <= 0x223) && !(code >= 0x2c0 && code <= 0x2e7);
  return false;
}

// "ffff0000 1000000000007 …": 64-bit words in hexadecimal, the most significant first (as /proc/bus/input/devices
// and input_bits_hex print them). Anything malformed reads as nothing.
export function decodeBits(text) {
  const out = new Set();
  if (typeof text !== 'string' || text.length > 4096) return out;
  const words = text.trim().split(/\s+/).filter(Boolean).reverse();
  if (!words.every((w) => /^[0-9a-f]{1,16}$/i.test(w))) return out;
  words.forEach((w, i) => {
    const hex = w.padStart(16, '0');
    const halves = [parseInt(hex.slice(8), 16), parseInt(hex.slice(0, 8), 16)];     // low 32 bits, high 32 bits
    halves.forEach((v, h) => { for (let b = 0; b < 32; b++) if ((v >>> b) & 1) out.add(i * 64 + h * 32 + b); });
  });
  return out;
}

const hex4 = (n) => (Number(n) & 0xffff).toString(16).padStart(4, '0');
export const deviceId = (dev) => `${hex4(dev.vendor)}:${hex4(dev.product)}`;
export function parseDeviceId(id) {
  const m = /^([0-9a-f]{4}):([0-9a-f]{4})$/.exec(String(id));
  return m ? { vendor: parseInt(m[1], 16), product: parseInt(m[2], 16) } : null;
}

// Where a device is listed: ['keyboard'], ['mouse'], both, or none (a touchpad or touchscreen has its own page).
// A receiver's keyboard declares relative motion and a left button, and hid-logitech-hidpp gives a mouse a full set
// of keys: with both, the profile decides, else a name with "mouse" or "keyboard"/"keys" in it, else both lists.
export function deviceKinds(dev, profile) {
  if (!dev || dev.touch) return [];
  if (profile?.kind === 'keyboard' || profile?.kind === 'mouse') return [profile.kind];
  if (dev.keyboard && dev.mouse) {
    const name = String(dev.name || '');
    if (/mouse|trackball/i.test(name)) return ['mouse'];
    if (/keyboard|keys\b/i.test(name)) return ['keyboard'];
    return ['keyboard', 'mouse'];
  }
  return dev.keyboard ? ['keyboard'] : dev.mouse ? ['mouse'] : [];
}

// A name pattern that is too long or not a valid expression never matches.
function nameMatches(pattern, name) {
  if (typeof pattern !== 'string' || pattern.length > 200) return false;
  try { return new RegExp(pattern, 'i').test(name); } catch (e) { return false; }
}

// The profile for a device: one whose ids name its vendor and product (and bus, when given) wins over one whose
// name pattern matches. A keyboard's profile needs a keyboard, a mouse's relative motion and a left button.
export function matchProfile(data, dev) {
  const list = Array.isArray(data?.profiles) ? data.profiles : [];
  if (!dev || dev.touch) return null;
  const fits = (p) => (p.kind === 'keyboard' ? !!dev.keyboard : p.kind === 'mouse' ? !!dev.mouse : true);
  const v = hex4(dev.vendor), p = hex4(dev.product);
  const byId = list.find((x) => fits(x) && (x.ids || []).some((i) => String(i.vendor).toLowerCase() === v && String(i.product).toLowerCase() === p
    && (i.bus === undefined || i.bus === dev.bus)));
  if (byId) return byId;
  const name = String(dev.name || '');
  return list.find((x) => fits(x) && (x.names || []).some((n) => nameMatches(n, name))) || null;
}

// The default action of a key on a device: its profile's, else the catalog's, else 'pass'.
export function defaultAction(code, profile) {
  const own = profile?.keys?.find((k) => k.code === code && k.action);
  if (own && validAction(own.action)) return own.action;
  return SPECIAL_KEYS.get(code)?.def || 'pass';
}

// settings.inputDevices: { 'vvvv:pppp': { keys: { code: action } } }, at most 32 devices and 64 keys each.
export function cleanPrefs(raw) {
  const out = {};
  if (!raw || typeof raw !== 'object' || Array.isArray(raw)) return out;
  for (const [id, dev] of Object.entries(raw).slice(0, 32)) {
    if (!parseDeviceId(id) || !dev || typeof dev !== 'object') continue;
    const keys = {};
    for (const [code, action] of Object.entries(dev.keys || {}).slice(0, 64)) {
      const c = Number(code);
      if (String(c) === code && isAssignable(c) && validAction(action)) keys[code] = action;
    }
    if (Object.keys(keys).length) out[id] = { keys };
  }
  return out;
}

// What a press of `code` on device `devId` does: the person's choice, else the default.
export function resolveAction(code, devId, prefs, profile) {
  const own = prefs?.[devId]?.keys?.[String(code)];
  if (own && validAction(own)) return own;
  return defaultAction(code, profile);
}

// The keys lord-server keeps from apps on each device: those given an action, and those a connected device's
// profile gives a default other than the catalog's (an MX Keys' F20 is its microphone key), as long as the result
// is an action of LordOS's ('pass' leaves the key to the app). Unique, at most 64.
export function claimList(prefs, devices = []) {
  const out = [], seen = new Set();
  const add = (id, code, action) => {
    const d = parseDeviceId(id), k = `${id}/${code}`;
    if (!d || seen.has(k) || !isAssignable(code) || action === 'pass' || out.length >= 64) return;
    seen.add(k);
    out.push({ vendor: d.vendor, product: d.product, code });
  };
  for (const [id, dev] of Object.entries(prefs || {})) for (const [code, action] of Object.entries(dev.keys || {})) add(id, Number(code), action);
  for (const { dev, profile } of devices) {
    for (const k of profile?.keys || []) {
      if (!Number.isInteger(k.code) || !k.action) continue;
      const id = deviceId(dev);
      if (prefs?.[id]?.keys?.[String(k.code)]) continue;
      add(id, k.code, defaultAction(k.code, profile));
    }
  }
  return out;
}

// The rows of a device in Settings: [{ code, id, def, assigned } | { id, info }]. With a profile, its keys the device
// declares (and its notes); without one, the catalog's keys it declares (kind 'keyboard') or its back, forward and
// task buttons ('mouse'). Keys given an action that are not in either list come last.
export function deviceKeys(dev, profile, assigned = {}, kind = deviceKinds(dev, profile)[0]) {
  const declared = decodeBits(dev?.keys);
  const rows = [], have = new Set();
  const push = (code, id) => {
    if (have.has(code)) return;
    have.add(code);
    rows.push({ code, id: id || SPECIAL_KEYS.get(code)?.id || null, def: defaultAction(code, profile), assigned: assigned[String(code)] || null });
  };
  if (profile) {
    for (const k of profile.keys || []) {
      if (k.info) rows.push({ id: k.id, info: k.info });
      else if (Number.isInteger(k.code) && declared.has(k.code)) push(k.code, k.id);
    }
  } else {
    for (const [code, k] of SPECIAL_KEYS) {
      if (!declared.has(code)) continue;
      if (kind === 'mouse' ? isButton(code) : !isButton(code) && !(code >= 183 && code <= 194)) push(code, k.id);
    }
  }
  for (const code of Object.keys(assigned)) if (!have.has(Number(code))) push(Number(code));
  return rows;
}

// The extra mouse buttons (server/src/inputkind.h): 3 back, 4 forward, 5 task.
export const auxCode = (button) => (button === 3 ? BTN_SIDE : button === 4 ? BTN_EXTRA : button === 5 ? BTN_TASK : 0);
