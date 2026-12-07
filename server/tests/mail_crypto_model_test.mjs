// mail_crypto_model_test.mjs — apps/mail/cryptomodel.js (docs/MAIL-SIGN-ENCRYPT.md): keys of an account, defaults, recipients'
// key states, the LordOS line and the legend, the send request's "crypto".
import assert from 'node:assert/strict';
import { accountKeys, cryptoDefaults, keyStates, missingKeys, brandText, withBrand, legendText, cryptoRequest } from '../../apps/mail/cryptomodel.js';

let n = 0;
const ok = (c, m) => { assert.ok(c, m); n++; };
const t = (k, v) => ({ 'mail.crypto.brand': `Cifrado con ${v?.proto} · Enviado con Mail de LordOS — lordos.org`, 'mail.crypto.legend': 'Este mensaje está cifrado.' }[k] || k);
const tEn = (k) => ({ 'mail.crypto.legend': 'This message is encrypted.' }[k] || k);

const keys = [
  { kind: 'pgp', email: 'Ana@x.test', created: 10, expires: 0 },
  { kind: 'pgp', email: 'ana@x.test', created: 20, expires: 0, revoked: true },
  { kind: 'pgp', email: 'ana@x.test', created: 15, expires: 5 },
  { kind: 'smime', email: 'ana@x.test', created: 3, expires: 0, trash: true },
];
const own = accountKeys(keys, 'ANA@x.test', 100);
ok(own.pgp && own.pgp.created === 10, 'the newest usable OpenPGP key: not revoked, not expired');
ok(own.smime === null, 'a key in the Trash is not used');
ok(cryptoDefaults({ signAll: true, encryptWhenAll: false }, own).sign === true, 'sign every message');
ok(cryptoDefaults({ signAll: true }, { pgp: null, smime: null }).sign === false, 'nothing to sign with: off');
const st = keyStates(['bob@x.test', 'carl@x.test'], '10');
ok(st['bob@x.test'] && !st['carl@x.test'], 'one digit per address');
ok(missingKeys([{ email: 'Bob@x.test' }, { email: 'carl@x.test' }], st).length === 1, 'missing keys');
ok(brandText(t, 'pgp').startsWith('—\nCifrado con OpenPGP'), 'the LordOS line');
const w = withBrand({ text: 'hola  \n', html: '<html><body><p>hola</p></body></html>' }, t, 'smime');
ok(w.text.endsWith('Cifrado con S/MIME · Enviado con Mail de LordOS — lordos.org\n') && /hola\n\n—/.test(w.text), 'the line at the end of the text');
ok(/<p style="[^"]*">—<br>Cifrado con S\/MIME[^<]*<\/p><\/body>/.test(w.html), 'and of the HTML, escaped, before </body>');
ok(withBrand({ html: '<b>x</b>' }, t, 'pgp').html.endsWith('</p>'), 'HTML without a body tag');
ok(legendText(t, tEn, 'es_AR') === 'Este mensaje está cifrado.\n\nThis message is encrypted.', 'legend: the sender language, then English');
ok(legendText(t, tEn, 'en_US') === 'This message is encrypted.', 'English once');
ok(cryptoRequest({ kind: 'pgp', sign: false, encrypt: false }, {}, 'L') === null, 'a plain message');
const r = cryptoRequest({ kind: 'pgp', sign: true, encrypt: true }, { attachKey: true }, 'L');
ok(r.sign === 'pgp' && r.encrypt === true && r.attachKey === true && r.legend === 'L', 'signed and encrypted, with the key and the legend');
const s = cryptoRequest({ kind: 'smime', sign: true, encrypt: true }, { attachKey: true }, 'L');
ok(s.sign === 'smime' && !s.attachKey && !s.legend, 'S/MIME: no Autocrypt key, no preamble');

// Settings → Security: the account cards
{
  const { accountKeyState, createNeedsConfirm, expiresSoon, howSteps, shortFingerprint, shareKeyBody, isArmoredPublicKey, sendErrorKey } = await import('../../apps/mail/cryptomodel.js');
  const NOW = 2_000_000_000, DAY = 86400;
  const K = (o) => ({ kind: 'pgp', email: 'a@x.org', created: 1, expires: 0, revoked: false, trash: false, id: 'A'.repeat(40), ...o });
  let st = accountKeyState([], 'a@x.org', NOW);
  ok(st.state === 'none' && !st.current && !st.older.length && !createNeedsConfirm(st), 'no key: Create at once');
  const k1 = K({ created: 10, eid: '1' }), k2 = K({ created: 20, eid: '2' }), other = K({ email: 'b@x.org', created: 30 });
  st = accountKeyState([k1, k2, other], 'A@X.org', NOW);
  ok(st.state === 'ready' && st.current === k2 && st.older.length === 1 && st.older[0] === k1, 'two keys: the newest is used, the other is "older"; another address is not counted');
  ok(createNeedsConfirm(st), 'a working key: Create asks first');
  st = accountKeyState([K({ created: 10, expires: NOW - 1 }), K({ created: 5, revoked: true })], 'a@x.org', NOW);
  ok(st.state === 'expired' && !st.current && st.older.length === 2 && !createNeedsConfirm(st), 'out of date: no current key, Create needs no question');
  st = accountKeyState([K({ revoked: true })], 'a@x.org', NOW);
  ok(st.state === 'revoked', 'only revoked keys');
  st = accountKeyState([K({ trash: true })], 'a@x.org', NOW);
  ok(st.state === 'none' && !st.older.length, 'a key in the trash is not shown');
  st = accountKeyState([K({ kind: 'smime', created: 50 }), K({ created: 10 })], 'a@x.org', NOW);
  ok(st.current.kind === 'pgp' && st.older[0].kind === 'smime', 'OpenPGP is the one used when both kinds exist (as in Compose)');
  st = accountKeyState([K({ kind: 'smime', created: 50 })], 'a@x.org', NOW);
  ok(st.state === 'ready' && st.current.kind === 'smime', 'S/MIME alone is ready');
  ok(expiresSoon(K({ expires: NOW + 10 * DAY }), NOW) && !expiresSoon(K({ expires: NOW + 60 * DAY }), NOW) && !expiresSoon(K({}), NOW) && !expiresSoon(K({ expires: NOW - 1 }), NOW), 'expires soon: 30 days or less');
  ok(String(howSteps([{ state: 'none' }], 0)) === 'false,false,false', 'how it works: nothing done');
  ok(String(howSteps([{ state: 'none' }, { state: 'ready' }], 0)) === 'true,true,false', 'a key: steps 1 and 2 done');
  ok(String(howSteps([{ state: 'ready' }], 2)) === 'true,true,true' && String(howSteps([{ state: 'expired' }], 2)) === 'false,false,true', 'a contact key: step 3');
  ok(shortFingerprint('0123456789abcdef0123456789abcdef01234567') === '0123 4567 … 0123 4567' && shortFingerprint('abcd') === 'ABCD', 'fingerprint in groups');
  const pub = '-----BEGIN PGP PUBLIC KEY BLOCK-----\n\nmQ==\n-----END PGP PUBLIC KEY BLOCK-----';
  ok(shareKeyBody(' Hi ', pub + '\n\n') === `Hi\n\n${pub}\n`, 'share text: the intro, then the block');
  ok(isArmoredPublicKey(pub) && !isArmoredPublicKey('hello') && !isArmoredPublicKey(pub.replace(/PUBLIC KEY/g, 'PRIVATE KEY')) && !isArmoredPublicKey(pub + '\n-----BEGIN PGP PRIVATE KEY BLOCK-----'), 'only a public key block is shared or pasted');
  ok(sendErrorKey('outbox') === 'mail.sendErr.outbox' && sendErrorKey('outbox-full') === 'mail.sendErr.outbox-full' && sendErrorKey('offline') === 'mail.sendErr.offline', 'send errors have sentences');
  ok(sendErrorKey('bad-followup') === 'mail.sendErr.bad-time' && sendErrorKey('unavailable') === 'mail.sendErr.crash' && sendErrorKey('constructor') === null && sendErrorKey('crypto') === null, 'two codes share a sentence; an object property name is not a code; crypto keeps its own texts');
  ok(sendErrorKey('whatever') === null && sendErrorKey('') === null && sendErrorKey(undefined) === null, 'an unknown code keeps its raw reason');
}
console.log(`mail-crypto-model-test: ${n} passed`);
