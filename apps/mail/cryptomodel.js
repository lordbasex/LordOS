// cryptomodel.js — signing and encrypting in Mail, the pure part (docs/MAIL-SIGN-ENCRYPT.md): what a message asks for, the
// LordOS line inside an encrypted body, the legend outside it, and each recipient's state. No I/O: Compose.jsx and
// Settings.jsx call it; tests in server/tests/mail_crypto_model_test.mjs.

// The account's keys from lord-vault's public list (mailkey-list): the newest usable one of each kind for an address.
export function accountKeys(keys, email, now = Date.now() / 1000) {
  const e = String(email || '').toLowerCase();
  const pick = (kind) => (keys || [])
    .filter((k) => k && k.kind === kind && String(k.email || '').toLowerCase() === e && !k.revoked && !k.trash && (!k.expires || k.expires > now))
    .sort((a, b) => (b.created || 0) - (a.created || 0))[0] || null;
  return { pgp: pick('pgp'), smime: pick('smime') };
}

// The defaults of a new message from the person's choices and the account's keys: sign with the key it has (OpenPGP first),
// encrypt only when the choice is on (Compose turns it off again when a recipient has no key).
export function cryptoDefaults(prefs, own) {
  const kind = own?.pgp ? 'pgp' : own?.smime ? 'smime' : null;
  return { kind, sign: !!(prefs?.signAll && kind), encrypt: !!(prefs?.encryptWhenAll && kind) };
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
