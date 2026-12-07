// safetymodel.js — Mail's scam warnings, the app's pure part (server/tests/mail_safety_model_test.mjs; docs/MAIL.md
// "Scam warnings"). lord-maild judges each message it opens (server/src/mail/scam.c) and sends msg.safety:
//   { level: 'danger' | 'caution' | 'none', score, reasons: ['brand', …], verified, auth: { spf, dkim, dmarc },
//     brand, domain, like, usual, replyTo, att, young }
// This module decides what the reading pane shows and keeps the person's choices in the accounts file (a security
// decision: only the person makes it; Hands may not, sec/brokermail.c): the messages they chose to see anyway, the
// senders they blocked, and the impersonations they reported (kept on this computer only; nothing is sent anywhere).
//
//   REASON_ORDER                  the order the reasons are listed in
//   safetyKey(msg)                the key of a message for "Show anyway" (its Message-ID, or account|folder|uid)
//   isShown(cfg, msg)             the person chose to see this message anyway
//   blocks(cfg, msg)              its links and attachments are blocked (danger, not shown anyway)
//   banner(cfg, msg)              null | { level, reasons: [{ code, params }] } for the warning banner
//   withShown(cfg, msg)           cfg remembering "Show anyway" (at most MAX_SHOWN, the oldest go first)
//   withBlocked(cfg, email)       cfg with the sender blocked (lower case, at most MAX_BLOCKED)
//   withoutBlocked(cfg, email)
//   withReport(cfg, msg, now)     cfg with an impersonation report (at most MAX_REPORTS)
//   trackerNote(msg)              { pixels, params, redirects } removed from the message (html stats)

export const MAX_SHOWN = 500;
export const MAX_BLOCKED = 5000;
export const MAX_REPORTS = 200;

export const REASON_ORDER = ['brand', 'name-email', 'lookalike', 'punycode', 'link-lookalike', 'links', 'dmarc', 'spf', 'dkim', 'usual-domain',
  'replyto-free', 'replyto', 'att-double', 'att-archive', 'att-macro', 'att-risky', 'urgent', 'new-domain', 'sig-bad', 'alma', 'first'];

const str = (v, max = 300) => (typeof v === 'string' ? v.slice(0, max) : '');
const email = (e) => str(e, 256).trim().toLowerCase();

export function safetyKey(msg) {
  const id = str(msg?.msgid, 400).trim();
  return id ? `id:${id}` : `${str(msg?.acct, 40)}|${str(msg?.folder, 512)}|${Number(msg?.uid) || 0}`;
}

export function isShown(cfg, msg) {
  return Array.isArray(cfg?.scamShown) && cfg.scamShown.includes(safetyKey(msg));
}

export function blocks(cfg, msg) {
  return msg?.safety?.level === 'danger' && !isShown(cfg, msg);
}

export function banner(cfg, msg) {
  const s = msg?.safety;
  if (!s || (s.level !== 'danger' && s.level !== 'caution')) return null;
  const codes = (Array.isArray(s.reasons) ? s.reasons : []).filter((c) => REASON_ORDER.includes(c));
  codes.sort((a, b) => REASON_ORDER.indexOf(a) - REASON_ORDER.indexOf(b));
  const params = {
    brand: str(s.brand, 48).replace(/(^|\s)\S/g, (c) => c.toUpperCase()), domain: str(s.domain, 128), like: str(s.like, 128),
    usual: str(s.usual, 128), replyTo: str(s.replyTo, 128), att: str(s.att, 160), young: str(s.young, 128), name: str(msg.from?.[0]?.name, 160),
  };
  return { level: s.level, shown: isShown(cfg, msg), reasons: codes.map((code) => ({ code, params })) };
}

export function withShown(cfg, msg) {
  const key = safetyKey(msg);
  const list = (Array.isArray(cfg?.scamShown) ? cfg.scamShown : []).filter((k) => typeof k === 'string' && k !== key);
  list.push(key);
  return { ...cfg, scamShown: list.slice(-MAX_SHOWN) };
}

export function withBlocked(cfg, addr) {
  const e = email(addr);
  if (!e || !e.includes('@')) return cfg;
  const list = (Array.isArray(cfg?.blockedSenders) ? cfg.blockedSenders : []).filter((x) => typeof x === 'string' && x !== e);
  list.push(e);
  return { ...cfg, blockedSenders: list.slice(-MAX_BLOCKED) };
}

export function withoutBlocked(cfg, addr) {
  const e = email(addr);
  return { ...cfg, blockedSenders: (Array.isArray(cfg?.blockedSenders) ? cfg.blockedSenders : []).filter((x) => x !== e) };
}

export function withReport(cfg, msg, now) {
  const s = msg?.safety || {};
  const r = { at: Number(now) || 0, from: email(msg?.from?.[0]?.email), name: str(msg?.from?.[0]?.name, 160), brand: str(s.brand, 48),
    domain: str(s.domain, 128), subject: str(msg?.subject, 200), reasons: (Array.isArray(s.reasons) ? s.reasons : []).filter((c) => REASON_ORDER.includes(c)) };
  const list = (Array.isArray(cfg?.scamReports) ? cfg.scamReports : []).filter((x) => x && typeof x === 'object');
  list.push(r);
  return { ...cfg, scamReports: list.slice(-MAX_REPORTS) };
}

export function trackerNote(msg) {
  const st = msg?.html?.stats || {};
  const n = (v) => (Number.isFinite(v) && v > 0 ? Math.floor(v) : 0);
  return { pixels: n(st.trackers), params: n(st.tparams), redirects: n(st.redirects) };
}

// A signed message's badge (Reading.jsx SignedBadge; docs/MAIL.md "Signatures"): { key, params, tone } where tone is
// 'ok' | 'warn' | 'bad' | 'dim'. "valid" only when lord-mailsig named the From address itself among the key's certified
// user IDs or the certificate's addresses, and only for a signature over the whole message (sig.whole).
export function signedState(msg, res) {
  if (!msg?.sig) return null;
  const kind = msg.sig.kind === 'smime' ? 'S/MIME' : 'OpenPGP';
  const from = email(msg.from?.[0]?.email);
  const signer = email(res?.email);
  if (!res) return { key: 'mail.signed.checking', params: {}, tone: 'dim' };
  if (res.status === 'invalid') return { key: 'mail.signed.invalid', params: {}, tone: 'bad' };
  if (res.status === 'unknown') return { key: msg.sig.kind === 'smime' ? 'mail.signed.unknownSmime' : 'mail.signed.unknownPgp', params: {}, tone: 'dim' };
  if (res.status !== 'valid') return { key: 'mail.signed.error', params: {}, tone: 'dim' };
  if (!signer) return { key: 'mail.signed.noAddress', params: {}, tone: 'warn' };
  if (!from || signer !== from) return { key: 'mail.signed.notSender', params: { email: signer }, tone: 'warn' };
  if (msg.sig.whole !== true) return { key: 'mail.signed.partOnly', params: { email: signer }, tone: 'dim' };
  return { key: 'mail.signed.validBy', params: { email: signer, kind }, tone: 'ok' };
}

// The text Mail shows for a clearsigned message signed as a whole: once lord-mailsig verified it, exactly the text it
// verified (its "body": dash-escapes removed, armor and signature gone), never the raw part; null keeps the part's text.
export function verifiedText(msg, res) {
  if (!msg?.sig || msg.sig.mode !== 'clear' || msg.sig.whole !== true) return null;
  if (!res || res.status !== 'valid' || typeof res.body !== 'string') return null;
  return res.body;
}
