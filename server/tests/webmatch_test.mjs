// webmatch_test.mjs — lord-vault's rules (src/vault/webmatch.c) against the extension's (match.js) over the same addresses.
// lord-vault may be stricter, never looser: wherever it says yes, match.js says the same.
//   node tests/webmatch_test.mjs [public_suffix_list.dat]
import { spawnSync } from 'node:child_process';
import { existsSync, readFileSync } from 'node:fs';
import { compare } from '../../assets/browser/passwords/match.js';
import { siteOf as small } from './pwext/standin.mjs';

const bin = new URL('../build/webmatch-test', import.meta.url).pathname;
// never "skipped": lord-vault's side is ours to build, and without it nothing was compared
if (!existsSync(bin)) { console.log('✗ build/webmatch-test isn\'t built: make -C server build/webmatch-test'); process.exit(1); }
const list = process.argv[2];
let siteOf = small;
if (list) {                                 // the real list, read again here in another way
  const rules = new Set(readFileSync(list, 'utf8').split('\n').map((l) => l.trim().split(/\s/)[0]).filter((l) => l && !l.startsWith('//')).map((l) => {
    const p = l.replace(/^!/, '').replace(/^\*\./, '');
    return `${l.startsWith('!') ? '!' : ''}${l.replace(/^!/, '').startsWith('*.') ? '*.' : ''}${new URL(`https://${p}`).hostname}`;
  }));
  siteOf = (host) => {
    const p = host.split('.');
    for (let i = 0; i < p.length; i++) {
      const s = p.slice(i).join('.');
      if (rules.has(`!${s}`)) return s;
      if (rules.has(s) || (i + 1 < p.length && rules.has(`*.${p.slice(i + 1).join('.')}`))) return i ? p.slice(i - 1).join('.') : '';
    }
    return '';
  };
}
const hosts = ['example.com', 'www.example.com', 'accounts.example.com', 'examp1e.com', 'example.com.evil.test', 'evil-example.com', 'example.co.uk', 'b.example.co.uk',
  'co.uk', 'com', 'ana.github.io', 'eve.github.io', 'github.io', 'banco.com.ar', 'falso.com.ar', 'a.pages.dev', 'xn--exmple-cua.com', 'ex\u00e4mple.com', 'www.ex\u00e4mple.com',
  'ex\u0430mple.com', 'localhost', 'app.localhost', '127.0.0.1', '127.0.0.2', '192.168.1.1', '192.168.1.10', '[::1]', '[2001:db8::1]', 'router.lan', 'router', 'intranet', 'wiki.intranet',
  'example.com.', '.example.com', 'a..b.com', 'EXAMPLE.com', 'user@example.com', 'example.com@evil.test', 'b\u00fccher.example.org', '2130706433', '0x7f000001', '1.2.3'];
if (list) hosts.push('a.kawasaki.jp', 'b.a.kawasaki.jp', 'city.kawasaki.jp', 'x.city.kawasaki.jp', 's3.amazonaws.com', 'x.s3.amazonaws.com', 'y.s3.amazonaws.com', 'a.\u516c\u53f8.cn', 'b.\u516c\u53f8.cn');
const schemes = ['https://', 'http://', ''], ports = ['', ':443', ':80', ':8443'], tails = ['', '/login?x=1', ' '];
const saved = [], pages = [];
for (const h of hosts) for (const p of ports) {
  for (const s of schemes) for (const t of tails) saved.push(`${s}${h}${p}${t}`);
  for (const s of ['https://', 'http://']) pages.push(`${s}${h}${p}`);
}
const rows = [];
for (const s of saved) for (const g of pages) rows.push([s, g]);
const r = spawnSync(bin, list ? ['--pairs', list] : ['--pairs'], { input: rows.map((x) => x.join('\t')).join('\n') + '\n', maxBuffer: 1 << 28 });
if (r.status) { console.log(`✗ webmatch-test --pairs: ${r.stderr}`); process.exit(1); }
const got = r.stdout.toString().trimEnd().split('\n');
let yes = 0, loose = 0, strict = new Map();
rows.forEach(([s, g], i) => {
  const c = got[i] === '-' ? null : got[i], js = compare(s, g, siteOf);
  if (c) yes++;
  if (c && c !== js) { if (loose++ < 10) console.log(`✗ looser: ${s} on ${g}: lord-vault ${c}, the extension ${js}`); }
  if (!c && js) { let k = 'other'; try { const u = new URL(g); k = u.origin !== g ? 'a page not as a browser writes it' : u.protocol === 'http:' ? 'a plain http page' : /@/.test(s) ? 'a user name in the saved address' : /^\d+$|^0x|^1\.2\.3$/.test(s.replace(/^https?:\/\//, '').split(/[:/ ]/)[0]) ? 'an address written as a number' : `other: ${s} on ${g}`; } catch { /* */ } strict.set(k, (strict.get(k) || 0) + 1); }
});
for (const [k, v] of strict) if (k.startsWith('other')) { loose++; console.log(`✗ stricter for no known reason: ${k} (${v})`); }
console.log(`${loose ? '✗' : '✓'} webmatch against match.js: ${rows.length} pairs, ${yes} the same yes; stricter for ${[...strict.keys()].join(', ')}`);
process.exit(loose ? 1 : 0);
