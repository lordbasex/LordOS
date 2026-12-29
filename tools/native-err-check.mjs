// native-err-check.mjs — every short reason lord-vault and the safes answer with has a text (also run by tools/i18n-check.mjs).
//
//   node tools/native-err-check.mjs
//
// tools/err-check.mjs reads the codes with a module ("fs.exists"). lord-vault, the security keys and the safes answer with one
// word ("too-many"), and the interface has the table: apps/passwords/errormodel.js, sdk/safemodel.js. A word that
// is in the C and not in the table shows as "Error: too-many". This reads the words where the C answers with them, and
// fails on one that is in neither the table nor NEVER, the ones that can't reach a person, each with its why; on a text that isn't in
// English (the other languages are i18n-check.mjs's); and on a word of NEVER that the C no longer has.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { ERROR_TEXTS, MAIL_KEY_TEXTS } from '../apps/passwords/errormodel.js';
import { ERRORS as SAFE_ERRORS, SILENT as SAFE_SILENT, errorKey as safeKey } from '../sdk/safemodel.js';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));
const WORD = '[a-z][a-z0-9]*(?:-[a-z0-9]+)*';

const NEVER_VAULT = {
  'bad-json': 'a request LordOS itself built wrong', 'bad-request': 'as bad-json', 'unknown-op': 'as bad-json', 'unknown-ctl': 'as bad-json',
  'bad-id': 'as bad-json', 'bad-entry': 'as bad-json', 'bad-method': 'as bad-json', 'bad-options': 'as bad-json: the generator’s form has limits', 'no-text': 'as bad-json: a QR of nothing',
  mailkey: 'the form of a mail key has no Save', denied: 'to another program than Passwords, or a request it doesn’t make',
  'bad-owner': 'the keyring’s, to a program', 'no-keyring': 'as bad-owner: sdk/vault.js has its own words for it',
  'no-key': 'to Mail’s own signing, in lord-server (mail/mailkeys.c)', 'no-vault': 'as no-key', pipe: 'as no-key',
  stays: 'a safe or a mail key, which have no Move to Another Vault (Move.jsx canMove)', part: 'the window asks what to do, with what would be missing (Move.jsx)',
};
const NEVER_MAILPRIV = {
  'no-signing-key': 'to Mail’s own signing and reading, in lord-server (mail/mailkeys.c)', 'not-for-me': 'as no-signing-key', 'recipient-key': 'as no-signing-key',
};
const NEVER_PLACE = { 'bad-request': 'as bad-json, above', ok: 'nothing failed' };
const NEVER_SAFE = { held: 'safe.c gives it as the kind of an answer whose code is busy',
  lock: 'why a safe closed by itself (sdk/safemodel.js CLOSE_EVENTS), not why something failed', sleep: 'as lock' };

const read = (rel) => fs.readFileSync(path.join(root, rel), 'utf8').replace(/\/\*[\s\S]*?\*\//g, (c) => c.replace(/[^\n]/g, ' ')).replace(/(^|\s)\/\/.*$/gm, '$1');
const here = (dir, re) => fs.readdirSync(path.join(root, dir)).filter((f) => re.test(f)).map((f) => `${dir}/${f}`);
// the words in the string literals of what each regular expression finds (up to the end of the statement), with where
function words(files, res) {
  const out = new Map();
  for (const rel of files) {
    const src = read(rel);
    for (const re of res) for (const m of src.matchAll(re)) {
      for (const w of m[1].matchAll(new RegExp(`"(${WORD})"`, 'g'))) {
        if (!out.has(w[1])) out.set(w[1], `${rel}:${src.slice(0, m.index).split('\n').length}`);
      }
    }
  }
  return out;
}
// the switch of a *_strerror function: its words
function strerror(rel, fn) {
  const src = read(rel), at = src.indexOf(`const char *${fn}(int`);
  if (at < 0) return null;
  return [...src.slice(at, src.indexOf('\n}', at)).matchAll(new RegExp(`return "(${WORD})"`, 'g'))].map((m) => m[1]).filter((w) => w !== 'ok');
}

export function checkNative({ quiet = false } = {}) {
  const en = {};
  for (const f of here('assets/locales/en', /\.json$/)) for (const k of Object.keys(JSON.parse(fs.readFileSync(path.join(root, f), 'utf8')))) en[`${path.basename(f, '.json')}.${k}`] = 1;
  const problems = [];

  const vault = words(here('server/src/vault', /^(vault|vkdbx|vmodel|vimport|keyring|mailkeys|kdbx|kdbxw|kdbxmap|kways|vmove)\.c$/), [
    /\breply_err\(\w+, [^,;]+, ([^;]*);/g,                                     // the answer itself
    /\bsnprintf\((?:err|e2|l->err|k->why), [^,;]+, (?:"%s", )?([^;]*);/g,      // a reason on its way to one
    /(?:\*|->)why = ([^;]*);/g, /\bwhy = ([^;]*);/g,                            // the same, by its pointer: tries_of (vkdbx.c), vmove.c
    /\breturn fail\(([^;]*);/g, /\bbad = ((?:(?!new_field|FAILS|own_path|carry_list)[^;])*);/g, /\breturn ("random");/g,
    /\bstatic const char \*\w+\([^)]*\) \{((?:(?!\n\})[\s\S])*?return "bad-text"[\s\S]*?)\n\}/g,   // kdbxw.c: what can't be written
  ]);
  const add = (rel, fn, prefix) => {
    const w = strerror(rel, fn);
    if (!w || !w.length) problems.push(`${rel}: ${fn} isn't where tools/native-err-check.mjs reads it`);
    for (const x of w || []) if (!vault.has(prefix + x)) vault.set(prefix + x, `${rel} ${fn}`);
  };
  add('server/src/vault/vfile.c', 'vf_strerror', '');
  add('server/src/vault/ctap2.c', 'fido_strerror', 'fido-');
  for (const [w, at] of words(['server/src/ui/js_vault.c'], [/"error", JS_NewString\(c, ([^;]*);/g])) if (!vault.has(w)) vault.set(w, at);
  for (const m of read('server/src/ui/js_vault.c').concat(read('server/src/vault/vclient.c')).matchAll(new RegExp(`\\\\"error\\\\":\\\\"(${WORD})\\\\"`, 'g'))) if (!vault.has(m[1])) vault.set(m[1], 'server/src/vault/vclient.c');
  vault.delete('error');                                                        // of a number nobody gives
  for (const [w, at] of vault) if (!Object.hasOwn(ERROR_TEXTS, w) && !Object.hasOwn(NEVER_VAULT, w)) problems.push(`${at}: "${w}" has no text (apps/passwords/errormodel.js)`);
  for (const [w, key] of Object.entries(ERROR_TEXTS)) if (!en[key]) problems.push(`apps/passwords/errormodel.js: "${w}": ${key} is not in en`);
  for (const w of Object.keys(NEVER_VAULT)) if (!vault.has(w)) problems.push(`tools/native-err-check.mjs: lord-vault no longer answers "${w}"`);

  // where the file is: why a place can't be (the interface puts "place-" before), and why it couldn't be read or saved there
  const place = words(['server/src/vault/vplace.c'], [/\breturn ([^;]*"[^;]*);/g, /\*why = ([^;]*);/g, /\bconst char \*e = ([^;]*);/g]);
  const lines = read('server/src/vault/vplace.c').split('\n'), check = lines.findIndex((l) => /^const char \*vplace_check\(/.test(l)) + 1, after = lines.findIndex((l) => /^unsigned vplace_suggested\(/.test(l)) + 1;
  if (!check || after < check) problems.push('server/src/vault/vplace.c: vplace_check and vplace_suggested aren’t where tools/native-err-check.mjs reads them');
  const chosen = new Set();                                                     // the value of a return, *why or e: not an argument of a call in it
  for (const m of lines.slice(check - 1, after).join('\n').matchAll(/(?:\breturn |\*why = |\bconst char \*e = )([^;]*);/g)) for (const w of m[1].matchAll(new RegExp(`"(${WORD})"(?=$| :)`, 'g'))) chosen.add(w[1]);
  for (const w of chosen) if (!Object.hasOwn(ERROR_TEXTS, `place-${w}`)) problems.push(`server/src/vault/vplace.c vplace_check: "${w}" has no text (apps/passwords/errormodel.js, place-${w})`);
  for (const [w, at] of place) if (!chosen.has(w) && !Object.hasOwn(ERROR_TEXTS, w) && !Object.hasOwn(NEVER_PLACE, w)) problems.push(`${at}: "${w}" has no text (apps/passwords/errormodel.js)`);
  for (const w of Object.keys(NEVER_PLACE)) if (!place.has(w)) problems.push(`tools/native-err-check.mjs: vplace.c no longer answers "${w}"`);

  // lord-mailpriv's words reach Mail's keys through lord-vault as they are
  const mail = words(['server/src/mail/mailpriv.c'], [/\bfail\(([^;]*);/g]);
  for (const [w, at] of mail) if (!Object.hasOwn(MAIL_KEY_TEXTS, w) && !Object.hasOwn(NEVER_MAILPRIV, w)) problems.push(`${at}: "${w}" has no text (apps/passwords/errormodel.js MAIL_KEY_TEXTS)`);
  for (const [w, key] of Object.entries(MAIL_KEY_TEXTS)) if (!en[key]) problems.push(`apps/passwords/errormodel.js: "${w}": ${key} is not in en`);
  for (const w of Object.keys(NEVER_MAILPRIV)) if (!mail.has(w)) problems.push(`tools/native-err-check.mjs: lord-mailpriv no longer answers "${w}"`);

  const safe = words(['server/src/safe/safe.c', 'server/src/vault/safevault.c'], [
    /\b(?:\*?why|j->err|err) = (?!\w+\()([^;]*);/g, /\breturn ("[^;]*|[^;?]*\? "[^;]*);/g, /\bfinish\(\w+, ("[^;]*);/g,
    /\bstatic const char \*const (?:codes|words)\[\](?:\[2\])? = \{([^;]*);/g,
  ]);
  for (const [w, at] of safe) if (!SAFE_ERRORS.includes(w) && !SAFE_SILENT.includes(w) && !Object.hasOwn(NEVER_SAFE, w)) problems.push(`${at}: "${w}" has no text (sdk/safemodel.js ERRORS)`);
  for (const w of Object.keys(NEVER_SAFE)) if (!safe.has(w)) problems.push(`tools/native-err-check.mjs: the safes no longer answer "${w}"`);
  for (const w of SAFE_ERRORS) if (!en[safeKey(w)]) problems.push(`sdk/safemodel.js: "${w}": ${safeKey(w)} is not in en`);

  // reading nothing would pass too
  if (vault.size < 60 || mail.size < 8 || chosen.size < 15 || safe.size < 15) problems.push(`tools/native-err-check.mjs reads only ${vault.size} words of lord-vault, ${mail.size} of lord-mailpriv and ${safe.size} of the safes: the C changed its form`);
  if (!quiet) {
    for (const p of problems) console.log(`✗ ${p}`);
    console.log(`native reasons: ${vault.size} of lord-vault and the keys, ${mail.size} of lord-mailpriv, ${place.size} of its places, ${safe.size} of the safes, ${problems.length ? `${problems.length} problem(s)` : 'ok'}`);
  }
  return { problems, vault, safe };
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) process.exit(checkNative().problems.length ? 1 : 0);
