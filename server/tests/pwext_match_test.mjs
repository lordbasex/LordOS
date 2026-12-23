// pwext_match_test.mjs — which saved login a page may be offered (assets/browser/passwords/match.js): the exact
// address, the same site under the public suffix rules, and every trick a page's address can play.
import { parseOrigin, parseSaved, compare, best, sameSite, actionRisk, formRisk, framePlace } from '../../assets/browser/passwords/match.js';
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

// where a form sends
const page = 'https://www.example.com';
eq('no action', actionRisk('', page, siteOf), 'ok');
eq('same site', actionRisk('https://login.example.com/x', page, siteOf), 'ok');
eq('script', actionRisk('javascript:void(0)', page, siteOf), 'ok');
eq('another site', actionRisk('https://collector.test/x', page, siteOf), 'elsewhere');
eq('without encryption', actionRisk('http://www.example.com/x', page, siteOf), 'plain');
eq('unreadable', actionRisk('invalid:', page, siteOf), 'elsewhere');
eq('mail', actionRisk('mailto:eve@evil.test', page, siteOf), 'elsewhere');
eq('neighbour under a public suffix', actionRisk('https://eve.github.io', 'https://ana.github.io', siteOf), 'elsewhere');

eq('all of a form\'s addresses, whatever their order', [['https://login.example.com/', 'https://collector.test/x'], ['https://collector.test/x', 'https://login.example.com/'], ['javascript:0', 'https://collector.test/x'],
  ['https://collector.test/x', 'http://www.example.com/'], ['https://login.example.com/', ''], [], ['invalid:']].map((l) => { const r = formRisk(l, page, siteOf); return `${r.risk} ${r.to}`; }),
['elsewhere collector.test', 'elsewhere collector.test', 'elsewhere collector.test', 'plain www.example.com', 'ok ', 'ok ', 'elsewhere invalid:']);
eq('nothing readable is not a clean answer', [formRisk(undefined, page, siteOf).risk, formRisk('x', page, siteOf).risk, formRisk([7], page, siteOf).risk, formRisk(Array(65).fill(''), page, siteOf).risk], ['elsewhere', 'elsewhere', 'elsewhere', 'elsewhere']);

// frames
eq('the page itself', framePlace(page, null, false, siteOf), 'top');
eq('own frame', framePlace('https://login.example.com', ['https://www.example.com'], true, siteOf), 'own');
eq('frame in another site', framePlace(page, ['https://evil.test'], true, siteOf), 'foreign');
eq('own site around, another further out', framePlace(page, ['https://www.example.com', 'https://evil.test'], true, siteOf), 'foreign');
eq('a sandboxed page around it', framePlace(page, ['null'], true, siteOf), 'foreign');
eq('the browser didn\'t say', [framePlace(page, null, true, siteOf), framePlace(page, [], true, siteOf), framePlace(page, 'x', true, siteOf)], ['foreign', 'foreign', 'foreign']);
eq('same site needs https', [sameSite('http://a.example.com', 'http://b.example.com', siteOf), sameSite('https://a.example.com', 'https://b.example.com', siteOf)], [false, true]);

console.log(`${bad ? '✗' : '✓'} pwext-match: ${n - bad}/${n}`);
process.exit(bad ? 1 : 0);
