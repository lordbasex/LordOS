// cryptomodel.js — signing and encrypting in Mail, the pure part (docs/MAIL-SIGN-ENCRYPT.md): what a message asks for, the
// LordOS line inside an encrypted body, the legend outside it, and each recipient's state. No I/O: Compose.jsx and
// Settings.jsx call it; tests in server/tests/mail_crypto_model_test.mjs.

// The account's keys from lord-vault's public list (mailkey-list): the newest usable one of each kind for an address. A key
// that lost its private part (LordOS before 0.8.10.4 didn't save it) signs nothing and opens nothing: it is never one to use
// nor to send to people. lost: there is such a key, and none to use in its place.
export function accountKeys(keys, email, now = Date.now() / 1000) {
  const e = String(email || '').toLowerCase();
  const inDate = (keys || []).filter((k) => usable(k, now) && String(k.email || '').toLowerCase() === e);
  const pick = (kind) => inDate.filter((k) => k.kind === kind && !k.lost).sort((a, b) => (b.created || 0) - (a.created || 0))[0] || null;
  const pgp = pick('pgp'), smime = pick('smime');
  return { pgp, smime, lost: !pgp && !smime && inDate.some((k) => k.lost) };
}
const usable = (k, now) => !!k && !k.revoked && !k.trash && (!k.expires || k.expires > now);

// The defaults of a new message from the person's choices and the account's keys: sign with the key it has (OpenPGP first),
// encrypt only when the choice is on (Compose turns it off again when a recipient has no key). With a lost key both choices
// stay asked for without a kind: Compose doesn't send the message until the person turns them off or there is a key again.
export function cryptoDefaults(prefs, own) {
  const kind = own?.pgp ? 'pgp' : own?.smime ? 'smime' : null;
  const asks = !!kind || !!own?.lost;
  return { kind, sign: !!(prefs?.signAll && asks), encrypt: !!(prefs?.encryptWhenAll && asks) };
}

// What a new message asks for while the account's keys aren't known (Passwords is locked, or hasn't answered): the person's
// choices, with nothing to do them with yet. Compose holds the message until the keys are known, or the person takes them off.
export function cryptoAsked(prefs) { return { kind: null, sign: !!prefs?.signAll, encrypt: !!prefs?.encryptWhenAll }; }
// The keys are known now: what the account can do, without what the person took off meanwhile
export function cryptoSettled(cur, prefs, own) {
  if (cur?.kind) return cur;
  const d = cryptoDefaults(prefs, own);
  return { kind: d.kind, sign: d.sign && !!cur?.sign, encrypt: d.encrypt && !!cur?.encrypt };
}

// One digit per address from lord-mailpriv's lookup ("101") → { address: true|false }
export function keyStates(emails, has) {
  const out = {};
  (emails || []).forEach((e, i) => { out[String(e).toLowerCase()] = String(has || '')[i] === '1'; });
  return out;
}

// the recipients encrypting would leave out (no key known): Mail never sends to some encrypted and to others in clear
export function missingKeys(recipients, states) {
  return (recipients || []).filter((a) => a && a.email && !states?.[String(a.email).toLowerCase()]);
}

// The LordOS line at the end of an encrypted body (plain text and HTML), in the sender's language
export function brandText(t, kind) {
  return `—\n${t('mail.crypto.brand', { proto: kind === 'smime' ? 'S/MIME' : 'OpenPGP' })}`;
}
export function withBrand(args, t, kind) {
  const line = brandText(t, kind);
  const esc = (s) => s.replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');
  const out = { ...args };
  if (typeof out.text === 'string') out.text = `${out.text.replace(/\s+$/, '')}\n\n${line}\n`;
  if (typeof out.html === 'string' && out.html) {
    const p = `<p style="color:#6b6b70;font-size:12px">${esc(line).replace(/\n/g, '<br>')}</p>`;
    out.html = /<\/body>/i.test(out.html) ? out.html.replace(/<\/body>/i, `${p}</body>`) : out.html + p;
  }
  return out;
}

// The legend in an OpenPGP message's preamble (what a client without OpenPGP shows): the sender's language, then English
// when that is another one. S/MIME has no preamble (the line is only inside).
export function legendText(t, tEnglish, lang) {
  const mine = t('mail.crypto.legend');
  const en = tEnglish('mail.crypto.legend');
  return String(lang || '').startsWith('en') || mine === en ? en : `${mine}\n\n${en}`;
}

// The "crypto" object of a send request (lord-maild cryptod.c), or null for a plain message
export function cryptoRequest(state, prefs, legend) {
  if (!state || !state.kind || (!state.sign && !state.encrypt && !prefs?.attachKey)) return null;
  const r = { kind: state.kind };
  if (state.sign) r.sign = state.kind;
  if (state.encrypt) r.encrypt = true;
  if (prefs?.attachKey && state.kind === 'pgp') r.attachKey = true;
  if (state.encrypt && state.kind === 'pgp' && legend) r.legend = legend;
  return r;
}

// ---- Settings → Security: one card per account ----

// An account's keys for its card: the one Mail uses (the newest usable one; OpenPGP before S/MIME, as accountKeys and
// cryptoDefaults choose), the others it still keeps (newest first: they still open old mail), and the state in one word:
// 'ready' | 'none' | 'lost' | 'expired' (keys, none usable, at least one only out of date) | 'revoked' (every one revoked).
// A lost key is not among the others either: it opens no mail. Passwords shows it, with what can be done.
export function accountKeyState(keys, email, now = Date.now() / 1000) {
  const e = String(email || '').toLowerCase();
  const mine = (keys || []).filter((k) => k && !k.trash && String(k.email || '').toLowerCase() === e)
    .sort((a, b) => (b.created || 0) - (a.created || 0));
  const own = accountKeys(mine, e, now);
  const current = own.pgp || own.smime || null;
  const older = mine.filter((k) => k !== current && !k.lost);
  const state = current ? 'ready' : own.lost ? 'lost' : !mine.length ? 'none' : mine.some((k) => !k.revoked) ? 'expired' : 'revoked';
  return { current, older, state };
}

// Create asks first when the account already has a key that works: a second one is never made silently
export function createNeedsConfirm(st) { return !!(st && st.current); }

// A key is close to its end: 30 days or less (the card says so)
export function expiresSoon(k, now = Date.now() / 1000) { return !!(k && k.expires && k.expires > now && k.expires - now <= 30 * 86400); }

// "How it works", three steps and whether each is done: (1) a key for one of your accounts, (2) signing, which works as
// soon as there is one, (3) somebody's public key, to encrypt for them.
export function howSteps(states, contactKeys) {
  const ready = (states || []).some((s) => s && s.state === 'ready');
  return [ready, ready, (contactKeys || 0) > 0];
}

// 40 hex digits in groups of four, or what there is
export function shortFingerprint(id) {
  const s = String(id || '').toUpperCase();
  return s.length === 40 ? `${s.slice(0, 4)} ${s.slice(4, 8)} … ${s.slice(-8, -4)} ${s.slice(-4)}` : s.length > 16 ? `${s.slice(0, 16)}…` : s;
}

// The text of "Send my public key": plain text any OpenPGP program reads when it is pasted or imported
export function shareKeyBody(intro, pub) { return `${String(intro || '').trim()}\n\n${String(pub || '').trim()}\n`; }
export function isArmoredPublicKey(s) {
  const x = String(s || '');
  return /-----BEGIN PGP PUBLIC KEY BLOCK-----[\s\S]+-----END PGP PUBLIC KEY BLOCK-----/.test(x) && !/PRIVATE KEY/.test(x);
}

// A send that failed, as a sentence: the translation key for lord-maild's code, or null (then the raw reason is shown).
// "outbox" is the message not being saved on this computer (the outbox file), not the network.
const SEND_ERRORS = { outbox: 'outbox', 'outbox-full': 'outbox-full', compose: 'compose', offline: 'offline', auth: 'auth', 'src-too-big': 'src-too-big',
  'bad-time': 'bad-time', 'bad-followup': 'bad-time', 'bad-args': 'bad-args', crash: 'crash', unavailable: 'crash' };
export function sendErrorKey(code) { const k = Object.hasOwn(SEND_ERRORS, String(code || '')) ? SEND_ERRORS[code] : null; return k ? `mail.sendErr.${k}` : null; }
