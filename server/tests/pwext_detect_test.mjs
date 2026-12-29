// pwext_detect_test.mjs — which fields of a page are a sign-in, a new account, a change or a code
// (assets/browser/passwords/detect.js) over the fixture pages of tests/pwext/pages; the real browsers read the same pages
// in tests/pwext/browser.mjs. Also what the extension's own files must never contain, and that its texts are complete.
import { convert } from '../../tools/es-es/convert.mjs';
import fs from 'node:fs';
import { createRequire } from 'node:module';
import { describe } from './pwext/html.mjs';

const EXT = new URL('../../assets/browser/passwords/', import.meta.url);
const PAGES = new URL('./pwext/pages/', import.meta.url);
createRequire(import.meta.url)('../../assets/browser/passwords/detect.js');
const { classify } = globalThis.lordosPw;

let n = 0, bad = 0;
const eq = (what, got, want) => { n++; if (JSON.stringify(got) !== JSON.stringify(want)) { bad++; console.log(`✗ ${what}\n    got  ${JSON.stringify(got)}\n    want ${JSON.stringify(want)}`); } };

const expected = JSON.parse(fs.readFileSync(new URL('expected.json', PAGES), 'utf8'));
eq('every page has its answer', fs.readdirSync(PAGES).filter((f) => f.endsWith('.html')).map((f) => f.slice(0, -5)).sort(), Object.keys(expected).sort());
for (const [name, want] of Object.entries(expected)) {
  const { page, ids } = describe(fs.readFileSync(new URL(`${name}.html`, PAGES), 'utf8'));
  const got = classify(page).map((g) => {
    const o = { kind: g.kind };
    for (const k of ['user', 'password', 'code']) if (g[k] !== null) o[k] = ids[g[k]];
    if (g.fresh.length) o.fresh = g.fresh.map((i) => ids[i]);
    return o;
  });
  const order = (l) => l.map(({ kind, user, password, code, fresh }) => ({ kind, user, password, code, fresh }));
  eq(name, order(got), order(want));
}

// nothing of its own on the network, no code from elsewhere, no way for a page to load or write to it
const files = fs.readdirSync(EXT).filter((f) => /\.(js|html|css)$/.test(f));
for (const f of files) {
  const s = fs.readFileSync(new URL(f, EXT), 'utf8').replace(/^\s*\/\/.*$/gm, '');
  for (const word of ['fetch(', 'XMLHttpRequest', 'WebSocket', 'EventSource', 'sendBeacon', 'eval(', 'new Function', 'innerHTML', 'outerHTML', 'insertAdjacentHTML', 'document.write',
    'importScripts', 'localStorage', 'sessionStorage', 'indexedDB', 'storage.local', 'storage.sync', 'storage.session', 'postMessage', 'console.', 'onMessageExternal', 'document.cookie']) {
    // the browser's key, and only that, in one file (key.js says why there)
    if (f !== 'key.js' || word !== 'indexedDB') eq(`${f}: no ${word}`, s.includes(word), false);
  }
  for (const url of s.match(/https?:\/\/[a-z0-9.-]+\.[a-z]+/g) || []) eq(`${f}: no address of a server (${url})`, url, 'http://www.w3.org');
}
const man = JSON.parse(fs.readFileSync(new URL('manifest.json', EXT), 'utf8'));
eq('permissions', man.permissions, ['nativeMessaging', 'publicSuffix']);
eq('the one thing it may ask for later, for the browser\'s own offer to save (own.js)', man.optional_permissions, ['privacy']);
eq('nothing a page can load, no other program or page to talk to, no broad powers', ['web_accessible_resources', 'externally_connectable', 'host_permissions', 'optional_host_permissions'].filter((k) => k in man), []);
eq('in https pages only, and no other way to a page', [man.content_scripts.map((c) => c.matches), [...man.permissions, ...man.optional_permissions].sort(), man.host_permissions, man.optional_host_permissions, man.web_accessible_resources], [[['https://*/*']], ['nativeMessaging', 'privacy', 'publicSuffix'], undefined, undefined, undefined]);
eq('content security policy', /^default-src 'none'; script-src 'self';/.test(man.content_security_policy.extension_pages) && !/connect-src|https?:/.test(man.content_security_policy.extension_pages), true);

const LANGS = fs.readdirSync(new URL('_locales/', EXT));
const texts = Object.fromEntries(LANGS.map((l) => [l, JSON.parse(fs.readFileSync(new URL(`_locales/${l}/messages.json`, EXT), 'utf8'))]));
const subs = (t) => (t.match(/\$\d/g) || []).sort().join();
for (const l of LANGS) {
  eq(`${l}: the same texts`, Object.keys(texts[l]), Object.keys(texts.en));
  for (const k of Object.keys(texts.en)) eq(`${l}.${k}: the same gaps`, subs(texts[l][k].message), subs(texts.en[k].message));
}
const code = files.map((f) => fs.readFileSync(new URL(f, EXT), 'utf8')).join('\n');
const used = new Set([...code.matchAll(/msg\(('([a-zA-Z]+)'|[^)]*?\?[^)]*)/g)].flatMap((m) => [...m[0].matchAll(/'([a-zA-Z]+)'/g)].map((x) => x[1])).concat([...code.matchAll(/'(err[A-Z][a-zA-Z]+)'/g)].map((m) => m[1])));
const modes = new Set(['changed', 'locked', 'code', 'yes', 'lock', 'pick', 'off']);
for (const k of used) if (!modes.has(k)) eq(`text ${k} exists`, k in texts.en, true);
for (const k of Object.keys(texts.en)) if (!['name', 'description'].includes(k)) eq(`text ${k} is used`, code.includes(`'${k}'`), true);
// every language of LordOS, by the browsers' names for them; Spanish (Spain) is made from Spanish by its tool
const names = { 'es-ES': 'es_ES', 'zh-Hans': 'zh_CN', 'zh-Hant': 'zh_TW' };
eq('every language of LordOS', [...LANGS].sort(), fs.readdirSync(new URL('../../assets/locales/', import.meta.url)).map((l) => names[l] || l).sort());
for (const k of Object.keys(texts.es)) eq(`es_ES.${k}: as es, converted`, texts.es_ES?.[k].message, convert(texts.es[k].message, `pwext.${k}`));
eq('the store takes a description of up to 132 characters', Object.values(texts).filter((t) => t.description.message.length > 132).length, 0);

console.log(`${bad ? '✗' : '✓'} pwext-detect: ${n - bad}/${n}`);
process.exit(bad ? 1 : 0);
