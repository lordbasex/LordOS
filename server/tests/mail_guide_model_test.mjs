// Mail's app-password guides (sdk/mailguidemodel.js), from server/: node tests/mail_guide_model_test.mjs
import assert from 'node:assert/strict';
import fs from 'node:fs';
import { guideFor, guidePageUrl, guideIds, cleanAppPassword } from '../../sdk/mailguidemodel.js';

const root = new URL('../../', import.meta.url);
const en = JSON.parse(fs.readFileSync(new URL('assets/locales/en/mail.json', root), 'utf8'));

// the four built-in providers that need an app password have a guide; nothing else does
assert.deepEqual(guideIds().sort(), ['gmail', 'icloud', 'outlook', 'yahoo']);
for (const x of [undefined, null, '', 'other', 'toString', '__proto__', 'constructor', 'GMAIL']) assert.equal(guideFor(x), null, String(x));

// the pages, exactly as approved (2026-11-29)
assert.equal(guidePageUrl('google-2sv'), 'https://myaccount.google.com/signinoptions/two-step-verification');
assert.equal(guidePageUrl('google-apppasswords'), 'https://myaccount.google.com/apppasswords');
assert.equal(guidePageUrl('yahoo-apppasswords'), 'https://login.yahoo.com/account/security/app-passwords');
assert.equal(guidePageUrl('apple-account'), 'https://account.apple.com');
assert.equal(guidePageUrl('microsoft-apppassword'), 'https://account.live.com/proofs/AppPassword');
// anything else is not a page (the session opens only these for the isolated Mail)
for (const x of [undefined, null, '', 'https://evil.example', 'toString', '__proto__', 'hasOwnProperty', 1, {}]) assert.equal(guidePageUrl(x), null, String(x));

const pages = new Set();
for (const id of guideIds()) {
  const g = guideFor(id);
  assert.ok(g.steps.length >= 2, id);
  assert.ok(g.steps.some((s) => s.page), `${id}: a step opens the provider's page`);
  for (const s of g.steps) {
    const key = `guide.${s.text}`;
    assert.equal(typeof en[key], 'string', `${id}: ${key} in en/mail.json`);
    // every {var} the text takes is given by the guide (brands are data, never words in the catalogs)
    for (const [, v] of en[key].matchAll(/\{(\w+)\}/g)) assert.equal(typeof g.vars[v], 'string', `${id}: {${v}} in ${key}`);
    if (s.page) { assert.match(guidePageUrl(s.page), /^https:\/\/[a-z.]+(\/[A-Za-z/-]*)?$/, s.page); pages.add(s.page); }
  }
  for (const n of g.notes) {
    assert.equal(typeof en[`guide.${n}`], 'string', `${id}: guide.${n}`);
    for (const [, v] of en[`guide.${n}`].matchAll(/\{(\w+)\}/g)) assert.equal(typeof g.vars[v], 'string', `${id}: {${v}} in ${n}`);
  }
}
assert.equal(pages.size, 5);                        // every page is reached from a step
assert.equal(typeof en['guide.lead'], 'string');
assert.equal(typeof en['guide.openPage'], 'string');

// Gmail: the 16 letters pasted in groups of four (or with a line break) lose their spaces; other providers' passwords stay as typed
assert.equal(cleanAppPassword('gmail', 'abcd efgh ijkl mnop'), 'abcdefghijklmnop');
assert.equal(cleanAppPassword('gmail', ' abcd efgh\tijkl\nmnop '), 'abcdefghijklmnop');
assert.equal(cleanAppPassword('gmail', 'abcdefghijklmnop'), 'abcdefghijklmnop');
assert.equal(cleanAppPassword('icloud', 'abcd-efgh-ijkl-mnop'), 'abcd-efgh-ijkl-mnop');
assert.equal(cleanAppPassword('yahoo', ' a b '), ' a b ');
assert.equal(cleanAppPassword(null, 'my pass phrase '), 'my pass phrase ');
assert.equal(cleanAppPassword(undefined, 'x y'), 'x y');
assert.equal(cleanAppPassword('gmail', undefined), '');

// the provider table and the calendar presets point at these guides
const mailSrc = fs.readFileSync(new URL('sdk/mail.js', root), 'utf8');
for (const id of guideIds()) assert.ok(mailSrc.includes(`guide: '${id}'`), `sdk/mail.js names the ${id} guide`);
assert.ok(!/appPassword: 'https?:/.test(mailSrc), 'no web address left in the provider table');

console.log('mail-guide-model-test: ok');
