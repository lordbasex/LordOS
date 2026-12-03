// streammodel.js — network streams' plain logic (0.8.8.10; server/tests/stream_model_test.mjs): cameras, IPTV and the
// Player's "Open address…". lord-stream plays them (server/src/media/streamurl.h has the same address rules, checked
// again in C).
//
//   STREAM_SCHEMES            the schemes an address may use
//   streamUrlOk(url)          whether lord-stream would take it
//   splitCredentials(url)     { url (without user:password@), user, pass, key } — the password goes to the keyring.
//                             The credentials are what comes before the LAST @ of the host part (a password may hold
//                             an @ or a :), percent-decoded; an IPv6 host in brackets, an address without any and
//                             udp://@group (no user: ffmpeg's "listen") come back as they are. A password with a /, a ?
//                             or a # must be percent-encoded in an address (or typed in the form's Password field)
//   withCredentials(url, user, pass)   the address to open (user and password percent-encoded; credentials already in
//                             the address are replaced). Nothing given: the address as it is
//   shownAddress(url)         the address for the screen, a title or a list: never with its credentials
//   typedAddress(text, prev)  what a form does with what was typed or pasted into its Address field: null when it holds
//                             no credentials, else { url, user, pass } to put in the Address, User and Password fields.
//                             prev: { user, pass } the Address field itself gave just before (nothing else edited since):
//                             typed key by key, a password with an @ is cut at its first @ and the rest comes as one
//                             more "user@"; it is then the rest of that password (or of the user, when there was none)
//   protocolOf(url)           'RTSP' | 'RTMP' | 'SRT' | 'RTP' | 'UDP' | 'HLS' | 'DASH' | 'MJPEG' | 'HTTP'
//   retryDelay(n)             the wait before the n-th reconnection (1 s, 2 s, 4 s … 30 s)
//   fatal(code)               an error no retry fixes (a wrong address or password)
//   lowQuality(url)           a camera's sub stream where the address says how (Dahua/Amcrest subtype, Hikvision 102)
export const STREAM_SCHEMES = ['rtsp', 'rtsps', 'rtmp', 'rtmps', 'rtmpt', 'srt', 'rtp', 'udp', 'http', 'https'];
const MAX = 2048;

export function streamUrlOk(url) {
  const u = String(url || '');
  if (u.length < 8 || u.length > MAX) return false;
  if (/[\x00-\x20\x7f-\uffff"'\\|`]/.test(u)) return false;
  const m = /^([a-z]+):\/\/(.)/.exec(u);
  return !!m && STREAM_SCHEMES.includes(m[1]) && m[2] !== '/';
}

// scheme://[userinfo@]host[rest]: the host part ends at the first /, ? or #, and the user's part at its last @
function parts(url) {
  const m = /^([a-z]+:\/\/)([^/?#]*)([^]*)$/.exec(String(url || ''));
  if (!m) return null;
  const at = m[2].lastIndexOf('@');
  return { scheme: m[1], info: at > 0 ? m[2].slice(0, at) : '', host: at > 0 ? m[2].slice(at + 1) : m[2], rest: m[3] };
}
// one percent-encoded piece; a piece that is not well encoded is taken as typed
const dec = (s) => { try { return decodeURIComponent(s); } catch (e) { return s; } };

export function splitCredentials(url) {
  const p = parts(url);
  if (!p || !p.info) return { url: String(url || ''), user: '', pass: '', key: hostKey(url) };
  const colon = p.info.indexOf(':');
  const clean = `${p.scheme}${p.host}${p.rest}`;
  return { url: clean, user: dec(colon < 0 ? p.info : p.info.slice(0, colon)), pass: colon < 0 ? '' : dec(p.info.slice(colon + 1)), key: hostKey(clean) };
}

export const shownAddress = (url) => splitCredentials(url).url;

export function typedAddress(text, prev) {
  const p = parts(String(text || '').trim());
  const sp = splitCredentials(String(text || '').trim());
  if (!p || !(sp.user || sp.pass)) return null;
  if (prev && (prev.user || prev.pass) && !p.info.includes(':')) {
    return prev.pass ? { url: sp.url, user: prev.user, pass: `${prev.pass}@${sp.user}` } : { url: sp.url, user: `${prev.user}@${sp.user}`, pass: '' };
  }
  return { url: sp.url, user: sp.user, pass: sp.pass };
}

// the keyring's service for a stream: its scheme, host and port (one password per camera)
export function hostKey(url) {
  const p = parts(url);
  const host = p ? p.host.replace(/^@/, '') : '';       // udp://@group: the same camera as udp://group
  return host ? `stream:${p.scheme}${host.toLowerCase()}` : '';
}

export function withCredentials(url, user, pass) {
  if (!user && !pass) return url;
  const p = parts(url);
  if (!p) return url;
  const enc = (s) => encodeURIComponent(s || '');
  return `${p.scheme}${enc(user)}${pass ? `:${enc(pass)}` : ''}@${p.host}${p.rest}`;
}

export function protocolOf(url) {
  const u = String(url || '').toLowerCase();
  const s = (/^([a-z]+):/.exec(u) || [])[1] || '';
  if (s.startsWith('rtsp')) return 'RTSP';
  if (s.startsWith('rtmp')) return 'RTMP';
  if (s === 'srt') return 'SRT';
  if (s === 'rtp') return 'RTP';
  if (s === 'udp') return 'UDP';
  if (/\.m3u8(\?|$)/.test(u)) return 'HLS';
  if (/\.mpd(\?|$)/.test(u)) return 'DASH';
  if (/mjpe?g|\.cgi|snapshot|video\.mjpg/.test(u)) return 'MJPEG';
  return 'HTTP';
}

export const retryDelay = (n) => Math.min(30000, 1000 * 2 ** Math.max(0, Math.min(5, n)));
export const fatal = (code) => code === 'media.streamAddress' || code === 'media.streamAuth' || code === 'media.noStreamHelper';

// The lighter stream of the same camera, for a small widget: only where the address itself says which one it is
export function lowQuality(url) {
  const u = String(url || '');
  if (/[?&]subtype=0\b/.test(u)) return u.replace(/([?&]subtype=)0\b/, '$11');
  if (/\/Streaming\/Channels\/(\d+)01\b/.test(u)) return u.replace(/\/Streaming\/Channels\/(\d+)01\b/, '/Streaming/Channels/$102');
  return u;
}

// A local .m3u file read in JS (a downloaded list): the same rules as lord-stream's parser for one over http(s)
export function parseM3U(text, max = 5000) {
  const out = [];
  let inf = null;
  for (const raw of String(text || '').replace(/^\uFEFF/, '').split(/\r?\n|\r/)) {
    const l = raw.trim();
    if (!l) continue;
    if (l.startsWith('#EXTINF:')) {
      let q = false, comma = -1;
      for (let i = 8; i < l.length; i++) { if (l[i] === '"') q = !q; else if (l[i] === ',' && !q) comma = i; }
      const attr = (k) => (new RegExp(`${k}="([^"]*)"`).exec(l) || [])[1] || '';
      const logo = attr('tvg-logo');
      inf = { name: comma >= 0 ? clean(l.slice(comma + 1)) : '', group: clean(attr('group-title')), logo: /^https?:\/\//.test(logo) && streamUrlOk(logo) ? logo : '' };
      continue;
    }
    if (l.startsWith('#')) continue;
    if (streamUrlOk(l)) {
      out.push({ name: (inf && inf.name) || clean(shownAddress(l)), group: inf ? inf.group : '', logo: inf ? inf.logo : '', url: l });
      if (out.length >= max) break;
    }
    inf = null;
  }
  return out;
}
const clean = (s) => String(s || '').replace(/[\x00-\x1f\x7f]/g, '').trim().slice(0, 120);
