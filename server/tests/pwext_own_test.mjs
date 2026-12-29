// pwext_own_test.mjs — the one setting of the browser that LordOS's extension may change (assets/browser/passwords/own.js, A13):
// asked for with the browser's own permission, only by a press; that one and no other of its permission, whatever happens; given
// back by clearing it. A recorder stands in for the browser's settings: naming any other is a failure. The text of every file of
// the extension is looked at too.
import { readdirSync, readFileSync } from 'node:fs';

let n = 0, bad = 0;
const eq = (what, got, want) => { n++; if (JSON.stringify(got) !== JSON.stringify(want)) { bad++; console.log(`✗ ${what}\n    got  ${JSON.stringify(got)}\n    want ${JSON.stringify(want)}`); } };
const DIR = new URL('../../assets/browser/passwords/', import.meta.url);

// ---- the files ----
const files = readdirSync(DIR).filter((f) => /\.(js|html)$/.test(f)).map((f) => [f, readFileSync(new URL(f, DIR), 'utf8').replace(/^\s*\/\/.*$/gm, '')]);
eq('only own.js speaks of the permission', files.filter(([, s]) => /privacy/.test(s)).map(([f]) => f), ['own.js']);
const own = files.find(([f]) => f === 'own.js')[1];
eq('and of one setting', own.match(/privacy[^\s;)]*/g).filter((x) => x !== "privacy']"), ['privacy?.services?.passwordSavingEnabled']);
eq('it is never set to true', own.match(/\.set\([^)]*\)/g), ['.set({ value: false })']);
const manifest = JSON.parse(readFileSync(new URL('manifest.json', DIR), 'utf8'));
eq('optional, and the only one', [manifest.optional_permissions, manifest.permissions.includes('privacy'), manifest.optional_host_permissions, manifest.host_permissions], [['privacy'], false, undefined, undefined]);
eq('the popup and the pages\' own scripts don\'t load it', files.filter(([, s]) => /own\.js/.test(s)).map(([f]) => f).sort(), ['options.js', 'pair.js']);

// ---- as it runs ----
const log = [];
let allowed = false, yes = true, value = true, control = 'controllable_by_this_extension', throws = false;
const only = (name, o) => new Proxy(o, { get: (t, k) => { if (typeof k === 'symbol' || k in t || k === 'then') return t[k]; log.push(`READ ${name}.${k}`); return undefined; }, set: (t, k) => { log.push(`WROTE ${name}.${String(k)}`); return true; } });
const saving = only('passwordSavingEnabled', {
  get: async (d) => { log.push(`get ${JSON.stringify(d)}`); return { value, levelOfControl: control }; },
  set: async (d) => { log.push(`set ${JSON.stringify(d)}`); if (throws) throw new Error('no'); value = d.value; control = 'controlled_by_this_extension'; },
  clear: async (d) => { log.push(`clear ${JSON.stringify(d)}`); value = true; control = 'controllable_by_this_extension'; },
});
const privacy = only('privacy', { services: only('services', { passwordSavingEnabled: saving }) });
globalThis.browser = {
  i18n: { getMessage: (k) => k },
  permissions: {
    contains: async (p) => { eq('asked about that one', p, { permissions: ['privacy'] }); return allowed; },
    request: async (p) => { log.push(`request ${p.permissions}`); allowed = allowed || yes; return allowed; },
    remove: async (p) => { log.push(`remove ${p.permissions}`); allowed = false; return true; },
  },
  get privacy() { return allowed ? privacy : undefined; },
};
class El {
  constructor(tag) { this.tag = tag; this.kids = []; this.on = {}; }
  replaceChildren(...k) { this.kids = k; }
  addEventListener(t, f) { this.on[t] = f; }
}
globalThis.document = { createElement: (t) => new El(t) };
const { own: draw } = await import(new URL('own.js', DIR));
const box = new El('section');
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((r) => setImmediate(r)); };
const page = () => [box.kids[1].textContent, box.kids[2].hidden ? '' : box.kids[2].textContent];
const press = async (isTrusted = true) => { log.length = 0; box.kids[2].on.click({ isTrusted }); await flush(); return log.filter((x) => !x.startsWith('get ')); };
const open = async () => { log.length = 0; await draw(box); return log.slice(); };

eq('opening the page asks and changes nothing', [await open(), page()], [[], ['ownBody', 'ownStop']]);
eq('a page\'s own click does nothing', await press(false), []);
yes = false;
eq('no to the browser\'s question: nothing', [await press(), page()], [['request privacy'], ['ownBody', 'ownStop']]);
yes = true;
eq('yes: that setting, off', [await press(), page(), value], [['request privacy', 'set {"value":false}'], ['ownDone', 'ownBack'], false]);
eq('opened again: it says so', [(await open()).filter((x) => !x.startsWith('get ')), page()], [[], ['ownDone', 'ownBack']]);
eq('given back: cleared, and the permission goes', [await press(), page(), value, allowed], [['clear {}', 'remove privacy'], ['ownBody', 'ownStop'], true, false]);
for (const c of ['controlled_by_other_extensions', 'not_controllable']) {
  allowed = true; control = c; value = false;
  eq(`somebody else decides it (${c}): no button`, [(await open()).filter((x) => !x.startsWith('get ')), page()], [[], ['ownOther', '']]);
  allowed = false;
  await open();
  eq('and not known before the permission: asked for, and left as it is', [await press(), page(), value], [['request privacy'], ['ownOther', ''], false]);
}
control = 'controllable_by_this_extension'; value = true; allowed = false; throws = true;
await open();
eq('the browser refuses: said as it is', [await press(), page(), value], [['request privacy', 'set {"value":false}'], ['ownBody', 'ownStop'], true]);
console.log(`${bad ? '✗' : '✓'} pwext-own: ${n - bad}/${n}`);
process.exit(bad ? 1 : 0);
