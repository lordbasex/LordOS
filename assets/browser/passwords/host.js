// host.js — the closed list of what the extension can ask LordOS, and what it accepts as an answer
// (docs/PASSWORDS-BROWSER.md, "What it may ask"). One message, one answer; nothing is kept here.

const NAME = 'org.lordos.passwords';
const VERSION = 1;
const TEXT = 1024;                 // the longest user name or password carried either way

const str = (v, max = TEXT) => typeof v === 'string' && v.length <= max && !v.includes('\0');
const id = (v) => typeof v === 'string' && /^[A-Za-z0-9_-]{1,64}$/.test(v);

const HOWS = ['exact', 'once', 'always'];
const saw = (s) => !!s && str(s.user) && str(s.host, 253) && ['exact', 'site'].includes(s.kind);
const login = (l) => !!l && id(l.id) && str(l.title, 256) && str(l.user) && ['exact', 'site', 'insecure'].includes(l.kind) && str(l.host, 253) && typeof l.code === 'boolean';
// the entry a typed login looks like: which, whose, how it stands to the page, and a mark that changes when it does
const match = (m) => !!m && id(m.id) && str(m.user) && str(m.host, 253) && ['exact', 'site'].includes(m.kind) && str(m.rev, 64) && m.rev.length > 0;

// fill:  how: 'exact' only a login of this very address; 'once' also one of the same site; 'always' the same, and the address is
//        added to it. seen: what the person was shown; LordOS refuses ('mismatch') if the entry isn't that any more
// save:  without an id, a new entry; with it, that entry's password changes, if its mark is still rev; other: the entry is of
//        another host of the site and the person was told
// op → [what the request must look like, what a good answer looks like, the seconds it may take]
const OPS = {
  hello: [() => true, (r) => ['ready', 'locked', 'none', 'off'].includes(r.state), 10],
  logins: [(q) => str(q.origin, 2048), (r) => Array.isArray(r.logins) && r.logins.length <= 200 && r.logins.every(login), 10],
  fill: [(q) => id(q.id) && str(q.origin, 2048) && ['login', 'code'].includes(q.what) && HOWS.includes(q.how) && saw(q.seen) && (q.how !== 'exact' || q.seen.kind === 'exact'),
    (r, q) => (q.what === 'code' ? str(r.code, 16) && r.code.length > 0 : str(r.password) && str(r.user)), 120],
  unlock: [() => true, (r) => r.state === 'ready', 180],
  check: [(q) => str(q.origin, 2048) && str(q.user) && str(q.password), (r, q) => ['new', 'same', 'never'].includes(r.status) || (r.status === 'changed' && match(r.match) && r.match.user === q.user), 10],
  save: [(q) => str(q.origin, 2048) && str(q.user) && str(q.password) && (q.id === undefined ? q.rev === undefined && q.other === undefined : id(q.id) && str(q.rev, 64) && (q.other === undefined || q.other === true)), (r) => r.saved === true, 120],
  never: [(q) => str(q.origin, 2048), (r) => r.saved === true, 10],
  generate: [() => true, (r) => str(r.password, 256) && r.password.length >= 8, 10],
  open: [(q) => q.id === undefined || id(q.id), () => true, 10],
};
const ERRORS = ['locked', 'none', 'off', 'denied', 'not-found', 'mismatch', 'busy', 'cancelled', 'bad-request'];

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
    return rule[1](answer, args) ? answer : { error: 'unavailable' };
  } catch {
    return { error: 'unavailable' };         // no program, not allowed to talk to it, or it died
  } finally {
    clearTimeout(timer);
  }
}
