// standin.mjs — a stand-in for LordOS, for the extension's tests only. It answers the closed list of
// docs/PASSWORDS-BROWSER.md from a list of invented logins in memory. It is not the native host and no part of it goes in a
// package: the real one, its consent prompts and lord-vault's side need the maintainer's approval first.
import { best } from '../../../assets/browser/passwords/match.js';

// the registrable domains of the invented sites; the browser has the real list (chrome.publicSuffix)
const SUFFIXES = new Set(['com', 'org', 'net', 'test', 'co.uk', 'com.ar', 'github.io', 'pages.dev', 'io', 'dev', 'uk', 'ar', 'br', 'com.br']);
export function siteOf(host) {
  const p = host.split('.');
  for (let i = 0; i < p.length; i++) {
    const s = p.slice(i).join('.');
    if (SUFFIXES.has(s)) return i ? p.slice(i - 1).join('.') : '';
  }
  return '';
}

export function standin(state) {
  const { logins, never = [] } = state;
  const s = { state: 'ready', log: [], ...state, logins, never };
  const kindOf = (l, origin) => best(l.urls, origin, siteOf);
  const host = (l) => { try { return new URL(l.urls[0].includes('://') ? l.urls[0] : `https://${l.urls[0]}`).hostname; } catch { return ''; } };
  const ops = {
    hello: () => ({ state: s.state }),
    unlock: () => { if (s.refuse) return { error: 'cancelled' }; s.state = 'ready'; return { state: 'ready' }; },
    logins: (q) => ({ logins: s.logins.map((l) => ({ l, kind: kindOf(l, q.origin) })).filter((x) => x.kind)
      .map(({ l, kind }) => ({ id: l.id, title: l.title, user: l.user, host: host(l), kind, code: !!l.code })) }),
    fill: (q) => {
      const l = s.logins.find((x) => x.id === q.id);
      const kind = l && kindOf(l, q.origin);
      if (!l) return { error: 'not-found' };
      if (kind !== 'exact' && !(kind === 'site' && (q.how === 'once' || q.how === 'always'))) return { error: 'mismatch' };
      if (q.how === 'always' && kind === 'site') l.urls.push(q.origin);
      if (q.what === 'code') return l.code ? { code: l.code } : { error: 'not-found' };
      return { user: l.user, password: l.password };
    },
    check: (q) => {
      if (s.never.includes(q.origin)) return { status: 'never' };
      const l = s.logins.find((x) => x.user === q.user && ['exact', 'site'].includes(kindOf(x, q.origin)));
      if (!l) return { status: 'new' };
      return l.password === q.password ? { status: 'same' } : { status: 'changed', id: l.id };
    },
    save: (q) => {
      if (q.id) {
        const l = s.logins.find((x) => x.id === q.id);
        if (!l || !kindOf(l, q.origin)) return { error: 'mismatch' };
        l.password = q.password;
      } else s.logins.push({ id: `n${s.logins.length}`, title: new URL(q.origin).hostname, user: q.user, password: q.password, urls: [q.origin] });
      return { saved: true };
    },
    never: (q) => { s.never.push(q.origin); return { saved: true }; },
    generate: () => ({ password: 'Vf7-teal-Osprey-42' }),
    open: () => ({ ok: true }),
  };
  const free = ['hello', 'unlock', 'open'];
  return {
    state: s,
    answer(q) {
      if (!q || q.v !== 1 || !Object.hasOwn(ops, q.op)) return { error: 'bad-request' };
      s.log.push(q.op);
      if (!free.includes(q.op) && s.state !== 'ready') return { error: s.state };
      return ops[q.op](q);
    },
  };
}

export const DEMO = [
  { id: 'e1', title: 'Example', user: 'ana@example.com', password: 'demo-One-1', urls: ['https://www.example.com/login'], code: '123456' },
  { id: 'e2', title: 'Example (trabajo)', user: 'ana.trabajo@example.com', password: 'demo-Two-2', urls: ['www.example.com'] },
  { id: 'e3', title: 'Example Accounts', user: 'ana', password: 'demo-Three-3', urls: ['https://accounts.example.com'] },
  { id: 'e4', title: 'Old forum', user: 'ana_f', password: 'demo-Four-4', urls: ['http://forum.example.org'] },
];
