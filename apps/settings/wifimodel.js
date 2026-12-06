// wifimodel.js — the order and state of Settings → Network → Wi-Fi's lists (GitHub #167). No React, no lord.*: tested by
// server/tests/wifi_model_test.mjs.
//
//   wifiRows(found)            the scan's networks (net-wifi-scan: { ssid, bssid, signal, security, known, current }):
//                              the one LordOS is connected to first, whatever its signal, then by signal, strongest first
//   markCurrent(found, ssid)   after a "net wifi <if> connected <ssid>" or "disconnected" (ssid null) event: which one is
//                              connected, without scanning again
//   currentOf(found)           the connected network, or null
//   savedRows(known, found)    the saved networks (lord.net.wifiKnown(): { ssid, security, hidden? }): the connected one
//                              first, then those in range, then the rest, each by name; with { current, inRange }. A hidden
//                              one never shows in a scan, so it is never "in range": the page always offers Connect for it
//   utf8Length(s)              the bytes s takes in UTF-8 (an SSID is at most 32 bytes, not characters)
//   hiddenError(form)          "Join hidden network…": null when { ssid, security, password } can be sent, else the
//                              network.wifi.* key of what is wrong (same limits as server/src/net/wifi.c)
//   connectArg(dev, ssid, password, opts)   net-wifi-connect's argument; opts { hidden, security } add the fourth line
//   HIDDEN_SECURITY            the choices, in order: open, wpa2, wpa3, wpa2-wpa3

const num = (v) => (typeof v === 'number' && Number.isFinite(v) ? v : -1000);

export function wifiRows(found) {
  const list = (Array.isArray(found) ? found : []).filter((n) => n && typeof n.ssid === 'string');
  // only one can be connected: the first marked one wins (a second radio's scan never mixes in here)
  const cur = list.find((n) => n.current === true) || null;
  const rest = list.filter((n) => n !== cur).map((n) => (n.current ? { ...n, current: false } : n));
  rest.sort((a, b) => num(b.signal) - num(a.signal));
  return cur ? [cur, ...rest] : rest;
}

export function markCurrent(found, ssid) {
  const list = Array.isArray(found) ? found : [];
  return wifiRows(list.map((n) => ({ ...n, current: ssid != null && ssid !== '' && n.ssid === ssid })));
}

export const currentOf = (found) => (Array.isArray(found) ? found.find((n) => n && n.current === true) || null : null);

export function savedRows(known, found) {
  const scan = Array.isArray(found) ? found : [];
  const cur = currentOf(scan);
  const rows = (Array.isArray(known) ? known : []).filter((k) => k && typeof k.ssid === 'string' && k.ssid)
    .map((k) => ({ ...k, current: !!cur && cur.ssid === k.ssid, inRange: scan.some((n) => n && n.ssid === k.ssid) }));
  const rank = (r) => (r.current ? 0 : r.inRange ? 1 : 2);
  return rows.sort((a, b) => rank(a) - rank(b) || a.ssid.localeCompare(b.ssid));
}

export const HIDDEN_SECURITY = ['open', 'wpa2', 'wpa3', 'wpa2-wpa3'];

export function utf8Length(s) {
  let n = 0;
  for (const ch of String(s)) {
    const c = ch.codePointAt(0);
    n += c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
  }
  return n;
}

const CONTROL = /[\u0000-\u001f\u007f]/;

// The password lengths wifi.c's wifi_key_mgmt allows for each security, in bytes.
const PASS_MAX = { wpa2: 63, 'wpa2-wpa3': 63, wpa3: 128 };

// passWord: for a password typed into a secret field, lord-server's own answer about it ('ok' | 'short' | 'long' |
// 'chars': lord.secret.check 'wifi', the same rule) in place of the text, which is not here
export function hiddenError(form, passWord) {
  const f = form || {};
  const ssid = typeof f.ssid === 'string' ? f.ssid : '';
  const pass = typeof f.password === 'string' ? f.password : '';
  if (!ssid) return 'network.wifi.errSsidEmpty';
  if (CONTROL.test(ssid)) return 'network.wifi.errSsidChars';
  if (utf8Length(ssid) > 32) return 'network.wifi.errSsidLong';
  if (!HIDDEN_SECURITY.includes(f.security)) return 'network.wifi.errSecurity';
  if (f.security === 'open') return null;                     // the password field isn't shown; nothing is sent
  if (passWord !== undefined) {
    if (passWord === 'ok') return null;
    return { chars: 'network.wifi.errPassChars', short: 'network.wifi.errPassShort', long: 'network.wifi.errPassLong' }[passWord] || 'network.wifi.errSecurity';
  }
  if (CONTROL.test(pass)) return 'network.wifi.errPassChars';
  const n = utf8Length(pass);
  if (n < 8) return 'network.wifi.errPassShort';
  if (n > PASS_MAX[f.security]) return 'network.wifi.errPassLong';
  return null;
}

// the request's fourth line ("hidden security=wpa2"), or '' when there is none
export function connectWords(opts) {
  const words = [];
  if (opts && opts.hidden) words.push('hidden');
  if (opts && HIDDEN_SECURITY.includes(opts.security)) words.push(`security=${opts.security}`);
  return words.join(' ');
}
export function connectArg(dev, ssid, password, opts) {
  const base = `${dev}\n${ssid}\n${password || ''}`;
  const words = connectWords(opts);
  return words ? `${base}\n${words}` : base;
}
