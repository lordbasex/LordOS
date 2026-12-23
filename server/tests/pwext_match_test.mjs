// pwext_match_test.mjs — which saved login a page may be offered (assets/browser/passwords/match.js): the exact
// address, the same site under the public suffix rules, and every trick a page's address can play.
import { parseOrigin, parseSaved, compare, best, sameSite, verdict } from '../../assets/browser/passwords/match.js';
import { siteOf } from './pwext/standin.mjs';

let n = 0, bad = 0;
const eq = (what, got, want) => { n++; if (JSON.stringify(got) !== JSON.stringify(want)) { bad++; console.log(`✗ ${what}\n    got  ${JSON.stringify(got)}\n    want ${JSON.stringify(want)}`); } };
const cmp = (saved, page, want) => eq(`${saved} on ${page}`, compare(saved, page, siteOf), want);

// the same place
cmp('https://www.example.com/login?next=1', 'https://www.example.com', 'exact');
cmp('www.example.com', 'https://www.example.com', 'exact');
cmp('  WWW.Example.COM  ', 'https://www.example.com', 'exact');
cmp('https://example.com:443', 'https://example.com', 'exact');
cmp('example.com:8443', 'https://example.com:8443', 'exact');
cmp('http://router.lan', 'http://router.lan', 'exact');
cmp('http://192.168.1.1/', 'http://192.168.1.1', 'exact');
cmp('http://[fe80::1]/', 'http://[fe80::1]', 'exact');
cmp('http://localhost:3000', 'http://localhost:3000', 'exact');
cmp('http://example.com', 'https://example.com', 'exact');                  // the site moved to https: safer than saved

// the same site, another host: offered apart
cmp('https://accounts.example.com', 'https://www.example.com', 'site');
cmp('example.com', 'https://www.example.com', 'site');
cmp('https://a.example.co.uk', 'https://b.example.co.uk', 'site');

// https is never given up
cmp('https://example.com', 'http://example.com', 'insecure');
cmp('example.com', 'http://example.com', 'insecure');
cmp('https://accounts.example.com', 'http://www.example.com', null);
cmp('http://accounts.example.com', 'https://www.example.com', null);
cmp('http://accounts.example.com', 'http://www.example.com', null);

// other ports are other servers
cmp('https://example.com', 'https://example.com:8443', null);
cmp('https://example.com:8443', 'https://example.com', null);
cmp('http://localhost:3000', 'http://localhost:4000', null);
cmp('http://example.com:8080', 'https://example.com', null);
cmp('https://accounts.example.com:8443', 'https://www.example.com', null);
cmp('https://example.com', 'http://example.com:443', null);

// public suffixes: neighbours, not the same site
cmp('https://ana.github.io', 'https://eve.github.io', null);
cmp('https://github.io', 'https://eve.github.io', null);
cmp('https://shop.co.uk', 'https://other.co.uk', null);
cmp('https://banco.com.ar', 'https://falso.com.ar', null);
cmp('https://a.pages.dev', 'https://b.pages.dev', null);
cmp('co.uk', 'https://example.co.uk', null);
cmp('com', 'https://example.com', null);

// look-alikes and pieces of the name
for (const page of ['https://examp1e.com', 'https://example.com.evil.test', 'https://example.com-login.test', 'https://evil-example.com',
  'https://notexample.com', 'https://exampl.com', 'https://example.co', 'https://example.org', 'https://xn--exmple-cua.com',
  'https://ex\u0430mple.com', 'https://example.com.', 'https://www.example.com.', 'https://evil.test/example.com', 'https://evil.test?u=https://example.com',
  'https://evil.test#example.com', 'https://example.com@evil.test', 'https://example.com%2eevil.test', 'https://\u202eexample.com']) cmp('https://example.com', page, null);
eq('full-width letters are the browser\'s own normal form', compare('https://example.com', 'https://\uff45xample.com', siteOf), 'exact');
cmp('https://xn--exmple-cua.com', 'https://ex\u00e4mple.com', 'exact');

// an address is only itself
cmp('http://192.168.1.1', 'http://192.168.1.10', null);
cmp('https://10.0.0.1', 'https://10.0.0.2', null);
cmp('https://2130706433', 'https://127.0.0.1', 'exact');                     // the browser reads both as one address
cmp('http://router', 'http://router2', null);
cmp('https://intranet', 'https://wiki.intranet', null);

// not web pages, or without an origin
for (const page of ['null', '', 'about:blank', 'data:text/html,x', 'blob:https://example.com/1', 'file:///etc/passwd', 'javascript:1', 'ftp://example.com',
  'chrome-extension://abcdefghijklmnopabcdefghijklmnop', 'moz-extension://1', 'view-source:https://example.com', 'ws://example.com']) eq(`no origin: ${page}`, compare('https://example.com', page, siteOf), null);
for (const saved of ['', '   ', 'javascript:alert(1)', 'data:text/html,example.com', 'mailto:ana@example.com', 'my bank', 'ana@example.com and more', 'file:///x',
  'https://', 'https://example.com\\@evil.test', 'https://exa\nmple.com', null, 7, {}]) eq(`unusable saved address: ${JSON.stringify(saved)}`, compare(saved, 'https://example.com', siteOf), null);
eq('a user name in the saved address is not the host', compare('https://example.com@evil.test', 'https://evil.test', siteOf), 'exact');
eq('long text', parseOrigin(`https://${'a'.repeat(3000)}.com`), null);
eq('not text', [parseOrigin(null), parseOrigin({ toString: () => 'https://example.com' }), parseSaved(undefined)], [null, null, null]);

// an entry with several addresses
eq('best of several', best(['https://accounts.example.com', 'https://www.example.com'], 'https://www.example.com', siteOf), 'exact');
eq('none', best([], 'https://www.example.com', siteOf), null);
eq('no list', best(undefined, 'https://www.example.com', siteOf), null);

// ---- the verdict on what a page declares ----
const page = 'https://www.example.com';
const send = (actions, origin = page) => { const v = verdict({ origin, frame: 0 }, { actions }, siteOf); return v.send ? 'yes' : `${v.why} ${v.to.join(' ')}`.trim(); };
eq('nowhere in particular', send([]), 'yes');
eq('same site', send(['https://login.example.com/x', 'https://www.example.com/y']), 'yes');
eq('script', send(['javascript:void(0)']), 'yes');
eq('another site', send(['https://collector.test/x']), 'away collector.test');
eq('without encryption', send(['http://www.example.com/x']), 'away http://www.example.com');
eq('a plain page to itself', send(['http://router.lan/login'], 'http://router.lan'), 'yes');
eq('mail', send(['mailto:eve@evil.test']), 'away mailto:eve@evil.test');
eq('neighbour under a public suffix', send(['https://eve.github.io'], 'https://ana.github.io'), 'away eve.github.io');
eq('every place it could go to, whatever the order', [send(['https://login.example.com/', 'https://collector.test/x', 'https://other.test/', 'https://collector.test/y']), send(['http://www.example.com/', 'javascript:0', 'https://collector.test/x'])],
  ['away collector.test other.test', 'away http://www.example.com collector.test']);
// what can't be read is a no as firm as any other
eq('unreadable', [undefined, null, 'https://www.example.com', {}, [''], [7], [null], Array(65).fill('https://www.example.com/'), [`https://www.example.com/${'a'.repeat(8200)}`]].map((a) => send(a)), Array(9).fill('unknown'));
eq('no declaration at all', [verdict({ origin: page, frame: 0 }, undefined, siteOf).send, verdict({ origin: 'null', frame: 0 }, { actions: [] }, siteOf).send], [false, false]);

const place = (origin, ancestors) => { const v = verdict({ origin, frame: 3 }, { actions: [], ancestors }, siteOf); return `${v.place} ${v.menu}`; };
eq('the page itself, whatever it says', verdict({ origin: page, frame: 0 }, { actions: [], ancestors: ['https://evil.test'] }, siteOf).place, 'top');
eq('own frame', place('https://login.example.com', ['https://www.example.com']), 'own true');
eq('frame in another site', place(page, ['https://evil.test']), 'foreign false');
eq('own site around, another further out', place(page, ['https://www.example.com', 'https://evil.test']), 'foreign false');
eq('another one, behind many', place(page, [...Array(20).fill('https://www.example.com'), 'https://evil.test']), 'foreign false');
eq('too many to believe', place(page, Array(40).fill('https://www.example.com')), 'foreign false');
eq('a sandboxed page around it', place(page, ['null']), 'foreign false');
eq('the browser didn\'t say', [place(page, null), place(page, []), place(page, 'x')], ['foreign false', 'foreign false', 'foreign false']);
eq('no menu for a form that isn\'t filled', verdict({ origin: page, frame: 0 }, { actions: ['https://collector.test/'] }, siteOf).menu, false);
const v = verdict({ origin: page, frame: 0 }, { actions: ['https://collector.test/'] }, siteOf);
eq('nobody changes it afterwards', [Object.isFrozen(v), Object.isFrozen(v.to)], [true, true]);
eq('same site needs https', [sameSite('http://a.example.com', 'http://b.example.com', siteOf), sameSite('https://a.example.com', 'https://b.example.com', siteOf)], [false, true]);

console.log(`${bad ? '✗' : '✓'} pwext-match: ${n - bad}/${n}`);
process.exit(bad ? 1 : 0);
