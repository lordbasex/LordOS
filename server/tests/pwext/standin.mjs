// standin.mjs — a stand-in for LordOS, for the extension's tests only: the closed list of docs/PASSWORDS-BROWSER.md over
// invented logins in memory, and a person who answers LordOS's own questions (s.person). No part of it goes in a package;
// the real ones are lord-server's src/webpw and lord-vault's src/vault/webfill.c.
import { createHash } from 'node:crypto';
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

export const KEY = 'ab'.repeat(32);
const PAIR = 'cd'.repeat(16), CODE = '482913';
// lord-vault's ids are 32 hexadecimal digits: the short names of the tests, made so
export const idOf = (name) => createHash('sha256').update(name).digest('hex').slice(0, 32);

export function standin(state) {
  const { logins } = state;
  const s = {
    state: 'ready', log: [], never: [], allowed: [], key: KEY, copied: null, asked: [],
    // the person in front of LordOS: { pick: id | null (no), always, save: 'new' | 'change' | 'never' | null }
    person: { pick: null, save: null }, once: [], ...state, logins,
  };
  const kindOf = (l, origin) => best(l.urls, origin, siteOf);
  const host = (l) => { try { return new URL(l.urls[0].includes('://') ? l.urls[0] : `https://${l.urls[0]}`).hostname; } catch { return ''; } };
  const show = (l, origin) => ({ id: l.id, title: l.title, user: l.user, host: host(l), kind: kindOf(l, origin), code: !!l.code });
  const good = (l, origin) => ['exact', 'site'].includes(kindOf(l, origin));
  const may = (origin, id) => s.allowed.some((a) => a[0] === origin && a[1] === id);
  const allow = (origin, id) => { if (!may(origin, id)) s.allowed.push([origin, id]); };
  const mine = (q) => { const l = s.logins.find((x) => x.id === q.id); return l && good(l, q.origin) && l.user === q.user && host(l) === q.host ? l : null; };
  const ops = {
    hello: (q) => ({ state: q.key === s.key || s.state !== 'ready' ? s.state : 'pair' }),
    unlock: () => { if (s.refuse) return { error: 'cancelled' }; s.state = 'ready'; return { state: 'open' }; },
    pair: () => { s.key = null; return { pair: PAIR }; },
    code: (q) => { if (q.pair !== PAIR || q.code !== CODE) return { error: 'wrong-code' }; s.key = KEY; return { key: KEY, id: '1' }; },
    logins: (q) => { const l = s.logins.filter((x) => good(x, q.origin) && may(q.origin, x.id)); return l.length ? { state: 'allowed', logins: l.map((x) => show(x, q.origin)) } : { state: 'ask' }; },
    pick: (q) => {
      s.asked.push(['pick', q.origin]);
      const l = s.logins.find((x) => x.id === s.person.pick && good(x, q.origin) && (q.what !== 'code' || x.code));
      if (!l) return { error: 'cancelled' };
      if (s.person.always && kindOf(l, q.origin) === 'site') l.urls.push(q.origin);
      const login = show(l, q.origin);
      allow(q.origin, l.id);
      if (login.kind === 'site') s.once.push(l.id);                    // a yes for another address: one time
      return { login };
    },
    fill: (q) => {
      const l = mine(q);
      if (!l) return { error: 'mismatch' };
      if (!may(q.origin, l.id)) return { error: 'ask' };
      if (q.what === 'code') return l.code ? { code: l.code, left: 18 } : { error: 'mismatch' };
      if (s.once.includes(l.id)) { s.once = s.once.filter((x) => x !== l.id); s.allowed = s.allowed.filter((a) => a[1] !== l.id); }
      return { user: l.user, password: l.password };
    },
    copy: (q) => {
      const l = mine(q);
      if (!l) return { error: 'mismatch' };
      if (!may(q.origin, l.id)) return { error: 'ask' };
      s.copied = l.password;
      return {};
    },
    check: (q) => {
      if (s.never.includes(q.origin)) return { status: 'never' };
      const l = s.logins.find((x) => x.user === q.user && good(x, q.origin) && may(q.origin, x.id));
      return { status: !l ? 'ask' : l.password === q.password ? 'same' : 'changed' };
    },
    save: (q) => {
      s.asked.push(['save', q.origin, q.user, q.password]);
      if (s.person.save === 'never') { s.never.push(q.origin); return { error: 'cancelled' }; }
      const l = s.logins.find((x) => x.user === q.user && good(x, q.origin));
      if (s.person.save === 'change' && l) l.password = q.password;
      else if (s.person.save === 'new') s.logins.push({ id: idOf(`n${s.logins.length}-${s.log.length}`), title: new URL(q.origin).hostname, user: q.user, password: q.password, urls: [q.origin] });
      else return { error: 'cancelled' };
      return { saved: true };
    },
    generate: () => ({ password: 'Vf7-teal-Osprey-42' }),
    open: () => ({}),
    lock: () => { s.state = 'locked'; s.allowed = []; return {}; },
  };
  const free = ['hello', 'unlock', 'pair', 'code', 'open'];
  return {
    state: s,
    answer(q) {
      if (!q || q.v !== 2 || !Object.hasOwn(ops, q.op)) return { error: 'bad-request' };
      s.log.push(q.op);
      if (!free.includes(q.op) && (q.key !== s.key || !s.key)) return { error: 'pair' };
      if (!free.includes(q.op) && s.state !== 'ready') return { error: s.state };
      return ops[q.op](q);
    },
  };
}

export const DEMO = [
  { id: idOf('e1'), title: 'Example', user: 'ana@example.com', password: 'demo-One-1', urls: ['https://www.example.com/login'], code: '123456' },
  { id: idOf('e2'), title: 'Example (trabajo)', user: 'ana.trabajo@example.com', password: 'demo-Two-2', urls: ['www.example.com'] },
  { id: idOf('e3'), title: 'Example Accounts', user: 'ana', password: 'demo-Three-3', urls: ['https://accounts.example.com'] },
  { id: idOf('e4'), title: 'Old forum', user: 'ana_f', password: 'demo-Four-4', urls: ['http://forum.example.org'] },
];
