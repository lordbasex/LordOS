// emlmodel.js — a draft as a message file (.eml) the person saves from the compose window ("Download"). Pure. The file is
// an unsent message (X-Unsent: 1, which mail programs open as a draft): the headers, and the body as multipart/alternative
// (plain text and HTML, both base64). Attachments and pictures inside the text are not in it: lord-maild writes those
// only when it sends.
const B64 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';

export function utf8(s) {
  const out = [];
  for (const ch of String(s)) {
    const c = ch.codePointAt(0);
    if (c < 0x80) out.push(c);
    else if (c < 0x800) out.push(0xc0 | (c >> 6), 0x80 | (c & 63));
    else if (c < 0x10000) out.push(0xe0 | (c >> 12), 0x80 | ((c >> 6) & 63), 0x80 | (c & 63));
    else out.push(0xf0 | (c >> 18), 0x80 | ((c >> 12) & 63), 0x80 | ((c >> 6) & 63), 0x80 | (c & 63));
  }
  return out;
}
export function base64(bytes) {
  let o = '';
  for (let i = 0; i < bytes.length; i += 3) {
    const a = bytes[i], b = bytes[i + 1], c = bytes[i + 2];
    o += B64[a >> 2] + B64[((a & 3) << 4) | ((b ?? 0) >> 4)] + (b === undefined ? '=' : B64[((b & 15) << 2) | ((c ?? 0) >> 6)]) + (c === undefined ? '=' : B64[c & 63]);
  }
  return o;
}
const wrap76 = (s) => (s.match(/.{1,76}/g) || ['']).join('\r\n');
// no line break or control character ever reaches a header
const clean = (s) => String(s ?? '').replace(/[\u0000-\u001f\u007f]+/g, ' ').trim();
// RFC 2047: plain when it is printable ASCII, else =?UTF-8?B?…?= words of at most 75 characters, cut between characters
export function encodeWord(s) {
  const v = clean(s);
  if (/^[\x20-\x7e]*$/.test(v)) return v;
  const words = [];
  let cur = [];
  for (const ch of v) {
    const b = utf8(ch);
    if (cur.length + b.length > 45) { words.push(cur); cur = []; }
    cur.push(...b);
  }
  if (cur.length) words.push(cur);
  return words.map((w) => `=?UTF-8?B?${base64(w)}?=`).join('\r\n ');
}
const ADDR = /^[^\s<>()\[\]\\,;:"@]+@[^\s<>()\[\]\\,;:"@]+$/;
export function address(a) {
  const email = clean(typeof a === 'string' ? a : a && a.email);
  if (!ADDR.test(email)) return '';
  const name = clean(typeof a === 'string' ? '' : a && a.name);
  if (!name || name === email) return email;
  const n = /^[\x20-\x7e]*$/.test(name) ? `"${name.replace(/[\\"]/g, '\\$&')}"` : encodeWord(name);
  return `${n} <${email}>`;
}
const list = (xs) => (xs || []).map(address).filter(Boolean).join(',\r\n ');
const DAYS = ['Sun', 'Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat'], MONTHS = ['Jan', 'Feb', 'Mar', 'Apr', 'May', 'Jun', 'Jul', 'Aug', 'Sep', 'Oct', 'Nov', 'Dec'];
export function rfcDate(ms) {
  const d = new Date(ms), p = (n) => String(n).padStart(2, '0');
  return `${DAYS[d.getUTCDay()]}, ${d.getUTCDate()} ${MONTHS[d.getUTCMonth()]} ${d.getUTCFullYear()} ${p(d.getUTCHours())}:${p(d.getUTCMinutes())}:${p(d.getUTCSeconds())} +0000`;
}

// { from, to, cc, bcc: [{ name, email }], subject, text, html, date (ms), boundary } → the file's text (CRLF lines)
export function buildEml({ from = null, to = [], cc = [], bcc = [], subject = '', text = '', html = '', date = 0, boundary = 'lordos-mail-draft' } = {}) {
  const bd = `=_${clean(boundary).replace(/[^A-Za-z0-9_-]/g, '') || 'lordos-mail-draft'}`;
  const h = [];
  const f = address(from);
  if (f) h.push(`From: ${f}`);
  if (list(to)) h.push(`To: ${list(to)}`);
  if (list(cc)) h.push(`Cc: ${list(cc)}`);
  if (list(bcc)) h.push(`Bcc: ${list(bcc)}`);
  h.push(`Subject: ${encodeWord(subject)}`);
  if (date) h.push(`Date: ${rfcDate(date)}`);
  h.push('X-Unsent: 1', 'MIME-Version: 1.0');
  const part = (type, body) => `--${bd}\r\nContent-Type: ${type}; charset=UTF-8\r\nContent-Transfer-Encoding: base64\r\n\r\n${wrap76(base64(utf8(body)))}\r\n`;
  if (!html) {
    h.push('Content-Type: text/plain; charset=UTF-8', 'Content-Transfer-Encoding: base64');
    return `${h.join('\r\n')}\r\n\r\n${wrap76(base64(utf8(text)))}\r\n`;
  }
  h.push(`Content-Type: multipart/alternative; boundary="${bd}"`);
  return `${h.join('\r\n')}\r\n\r\n${part('text/plain', text)}${part('text/html', html)}--${bd}--\r\n`;
}

// a file name from the subject: no path, no dots at the start, at most 80 characters
export function fileName(subject, ext, fallback = 'message') {
  const base = clean(subject).replace(/[\\/:*?"<>|\u0000-\u001f]+/g, ' ').replace(/\s+/g, ' ').replace(/^[.\s]+/, '').trim().slice(0, 80).trim();
  return `${base || fallback}.${ext}`;
}
// the HTML of a draft as a page that opens by itself in a browser
export function htmlPage(subject, html) {
  const esc = (s) => clean(s).replace(/[&<>"]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));
  return `<!doctype html>\n<html><head><meta charset="utf-8"><title>${esc(subject)}</title></head>\n<body>\n${html || ''}\n</body></html>\n`;
}
