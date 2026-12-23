// host.js — the closed list of what the extension can ask LordOS, and what it accepts as an answer
// (docs/PASSWORDS-BROWSER.md, "What it may ask"). One message, one answer; nothing is kept here.

const NAME = 'org.lordos.passwords';
const VERSION = 1;
const TEXT = 1024;                 // the longest user name or password carried either way

const str = (v, max = TEXT) => typeof v === 'string' && v.length <= max && !v.includes('\0');
const id = (v) => typeof v === 'string' && /^[A-Za-z0-9_-]{1,64}$/.test(v);

// fill's `how`: 'exact' only a login of this very address; 'once' also one of the same site; 'always' the same, and the address
// is added to it.
// op → [what the request must look like, what a good answer looks like, the time it may take]
const OPS = {
  hello: [() => true, (r) => ['ready', 'locked', 'none', 'off'].includes(r.state), 10],
  logins: [(q) => str(q.origin, 2048), (r) => Array.isArray(r.logins) && r.logins.length <= 200 && r.logins.every(login), 10],
  fill: [(q) => id(q.id) && str(q.origin, 2048) && ['login', 'code'].includes(q.what) && ['exact', 'once', 'always'].includes(q.how),
    (r) => (str(r.password) && str(r.user)) || str(r.code, 16), 120],
  unlock: [() => true, (r) => r.state === 'ready', 180],
  check: [(q) => str(q.origin, 2048) && str(q.user) && str(q.password), (r) => ['new', 'changed', 'same', 'never'].includes(r.status) && (r.status !== 'changed' || id(r.id)), 10],
  save: [(q) => str(q.origin, 2048) && str(q.user) && str(q.password) && (q.id === undefined || id(q.id)), (r) => r.saved === true, 120],
  never: [(q) => str(q.origin, 2048), (r) => r.saved === true, 10],
  generate: [() => true, (r) => str(r.password, 256) && r.password.length >= 8, 10],
  open: [(q) => q.id === undefined || id(q.id), () => true, 10],
};
const ERRORS = ['locked', 'none', 'off', 'denied', 'not-found', 'mismatch', 'busy', 'cancelled', 'bad-request'];

const login = (l) => l && id(l.id) && str(l.title, 256) && str(l.user) && ['exact', 'site', 'insecure'].includes(l.kind) && str(l.host, 253) && typeof l.code === 'boolean';

export async function ask(api, op, args = {}) {
  const rule = OPS[op];
  if (!rule || !rule[0](args)) return { error: 'bad-request' };
  let timer;
  try {
    const answer = await Promise.race([
      api.runtime.sendNativeMessage(NAME, { v: VERSION, op, ...args }),
      new Promise((_, no) => { timer = setTimeout(() => no(new Error('timeout')), rule[2] * 1000); }),
    ]);
    if (!answer || typeof answer !== 'object') return { error: 'unavailable' };
    if (typeof answer.error === 'string') return { error: ERRORS.includes(answer.error) ? answer.error : 'unavailable' };
    return rule[1](answer) ? answer : { error: 'unavailable' };
  } catch {
    return { error: 'unavailable' };         // no program, not allowed to talk to it, or it died
  } finally {
    clearTimeout(timer);
  }
}
