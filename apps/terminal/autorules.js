// autorules.js — automatic profile switching's rules, read in one place (pure): state.js's autoProfile scores a
// session against them, and profilexport.js asks the same reader what an imported rule would match, so the check on a
// file and the switch itself can't read a rule differently. server/tests/terminal_profilexport_test.mjs.
//
// A rule: a path ("~/prod/*", "/srv/**"), "user@host", "host", "user@" or "user@host:/path", with * as a wildcard
// (in a path, * stays inside one folder and ** crosses them).

export const ruleGlob = (pat, slash) => new RegExp(`^${pat.replace(/[.+^${}()|[\]\\]/g, '\\$&').replace(/\*\*/g, '\u0000')
  .replace(/\*/g, slash ? '[^/]*' : '.*').replace(/\u0000/g, '.*')}$`);

// → { u, h, path } (each a pattern or null), or null for an empty rule
export function parseRule(rule) {
  const r = String(rule || '').trim();
  if (!r) return null;
  let u = null, h = null, path = null;
  if (r.startsWith('/') || r.startsWith('~')) path = r;
  else {
    const [who, p] = r.split(':');
    path = p || null;
    if (who.includes('@')) [u, h] = who.split('@'); else h = who;
  }
  return { u: u || null, h: h || null, path: path || null };
}

// How well a rule fits a session { user, host, cwd, home }: 0 = it doesn't; the user counts 2, the host 1, the path 4
// (the most specific rule wins)
export function ruleScore(rule, { user = '', host = '', cwd = '', home = '' } = {}) {
  try {
    const r = parseRule(rule);
    if (!r) return 0;
    let s = 0;
    if (r.u) { if (!ruleGlob(r.u).test(user)) return 0; s += 2; }
    if (r.h) { if (!ruleGlob(r.h).test(host)) return 0; s += 1; }
    if (r.path) {
      if (!cwd || !ruleGlob(r.path.replace(/^~(?=\/|$)/, home), true).test(cwd)) return 0;
      s += 4;
    }
    return s;
  } catch (e) { return 0; }
}
