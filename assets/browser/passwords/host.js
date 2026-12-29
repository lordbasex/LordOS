// host.js — the closed list of what the extension can ask LordOS, and what it accepts as an answer
// (docs/PASSWORDS-BROWSER.md, "What it may ask"). One message, one answer; nothing is kept here.
import { getKey } from './key.js';

const NAME = 'org.lordos.passwords';
const VERSION = 2;
const TEXT = 1024;                 // the longest user name or password carried either way

const bytes = (v) => new TextEncoder().encode(v).length;
const str = (v, max = TEXT) => typeof v === 'string' && bytes(v) <= max && !v.includes('\0');
const hex = (v, n = 32) => typeof v === 'string' && v.length === n && /^[0-9a-f]+$/.test(v);
const at = (q) => str(q.origin, 271);
const what = (q) => q.what === 'login' || q.what === 'code';
const login = (l) => !!l && hex(l.id) && str(l.title, 4096) && str(l.user) && ['exact', 'site'].includes(l.kind) && str(l.host, 271) && typeof l.code === 'boolean';
const typed = (q) => at(q) && str(q.user) && str(q.password) && q.password.length > 0;
// the login as the person sees it: LordOS refuses ('mismatch') if it isn't that any more
const named = (q) => at(q) && hex(q.id) && str(q.user) && str(q.host, 271);

// op → [whether it says which browser this is (its key), what the request must look like, what a good answer looks like, the
// seconds it may take: LordOS waits for the person up to 170]
const OPS = {
  hello: [true, () => true, (r) => ['ready', 'locked', 'none', 'off', 'pair'].includes(r.state), 15],
  unlock: [true, (q) => q.origin === undefined || at(q), (r) => ['open', 'none'].includes(r.state), 200],
  pair: [false, () => true, (r) => hex(r.pair), 360],        // two answers of the person's: which vault, and opening it
  code: [false, (q) => hex(q.pair) && /^\d{6}$/.test(q.code), (r) => hex(r.key, 64), 30],
  logins: [true, at, (r) => r.state === 'ask' || (r.state === 'allowed' && Array.isArray(r.logins) && r.logins.length <= 256 && r.logins.every(login)), 15],
  // LordOS's own question: which login, if any
  pick: [true, (q) => at(q) && what(q), (r) => login(r.login), 230],
  // only one it was already allowed here
  fill: [true, (q) => named(q) && what(q), (r, q) => (q.what === 'code' ? str(r.code, 16) && /^\d+$/.test(r.code) && Number.isInteger(r.left) : str(r.password) && str(r.user)), 30],
  copy: [true, named, () => true, 30],
  check: [true, typed, (r) => ['same', 'changed', 'never', 'ask'].includes(r.status), 15],
  // and what to do with it is LordOS's question too
  save: [true, typed, (r) => r.saved === true, 230],
  generate: [true, () => true, (r) => str(r.password, 256) && r.password.length >= 8, 15],
  open: [false, () => true, () => true, 15],
  lock: [true, () => true, () => true, 15],
};
const ERRORS = ['locked', 'none', 'off', 'pair', 'ask', 'mismatch', 'busy', 'too-many', 'cancelled', 'refused', 'wrong-code', 'no-vault', 'bad-origin', 'bad-request'];

export async function ask(api, op, args = {}) {
  const rule = OPS[op];
  if (!rule || !rule[1](args)) return { error: 'bad-request' };
  const key = rule[0] ? await getKey() : null;
  if (rule[0] && !key && op !== 'hello' && op !== 'unlock') return { error: 'pair' };
  let timer;
  try {
    const answer = await Promise.race([
      api.runtime.sendNativeMessage(NAME, { v: VERSION, op, ...(key ? { key } : {}), ...args }),
      new Promise((_, no) => { timer = setTimeout(() => no(new Error('timeout')), rule[3] * 1000); }),
    ]);
    if (!answer || typeof answer !== 'object') return { error: 'unavailable' };
    if (typeof answer.error === 'string') return { error: ERRORS.includes(answer.error) ? answer.error : 'unavailable' };
    return rule[2](answer, args) ? answer : { error: 'unavailable' };
  } catch {
    return { error: 'unavailable' };         // no program, not allowed to talk to it, or it died
  } finally {
    clearTimeout(timer);
  }
}
