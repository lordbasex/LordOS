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
console.log(`mail-crypto-model-test: ${n} passed`);
