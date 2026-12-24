// node tests/safe_clipboard_test.mjs — the clipboard's history and safes (sdk/clipboard.js): nothing copied since a safe was first
// open in this session is saved, the same text again after it closed included, nor a picture; before that, everything is.
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';

const src = readFileSync(fileURLToPath(new URL('../../sdk/clipboard.js', import.meta.url)), 'utf8');
let bad = 0, n = 0;
const same = (name, got, want) => { n++; const a = JSON.stringify(got), b = JSON.stringify(want); if (a !== b) { bad++; console.log(`FAIL ${name}: got ${a}, want ${b}`); } };
// the history's own code, from its file, over a made-up store, clock and lord
const piece = (from, to) => { const a = src.indexOf(from), b = src.indexOf(to, a); if (a < 0 || b < 0) throw new Error(`clipboard.js has no ${from}`); return src.slice(a, b); };
const code = ['let saveTimer = null;', piece('const imageName =', 'function load() {'), piece('let seq = Date.now();', 'const state = ()')].join('\n');
let saved = null, images = [], safe = false, list = [];
const env = {
  clipboardHistory: { get: () => list, set: (f) => { list = typeof f === 'function' ? f(list) : f; } }, conf: () => ({ save: true, max: 500, maxMB: 200, expireDays: 30, ignoreApps: [] }),
  writeStore: (name, text) => { saved = JSON.parse(text).items; }, setTimeout: (f) => { f(); return 1; }, clearTimeout: () => {}, load: () => {}, ensureDir: () => {}, clipboardKind: () => 'text', DIR: 'd',
  fs: { home: () => '/home/x', list: () => [] }, lord: { clipboard: { saveImage: (p) => { images.push(p); return true; }, deleteSaved: () => {} } }, safeWasOpen: () => safe, safeIsOpen: () => safe, namesSafe: (v) => JSON.stringify(v).includes('/media/x/Papers'), console,
};
const { remember, rememberImage } = new Function(...Object.keys(env), `${code}\nreturn { remember, rememberImage };`)(...Object.values(env));
const texts = () => saved.map((x) => x.text ?? 'image');
remember('before');
rememberImage('/run/a.png', 'linux', 1);
same('before any safe: saved', [texts(), images.length], [['image', 'before'], 1]);
safe = true;                                            // one is open, or was: the same for the rest of the session
remember('secret');
rememberImage('/run/b.png', 'linux', 2);
same('while one is open: in the history, not saved', [list.length, texts(), images.length], [4, ['image', 'before'], 1]);
remember('secret');                                     // copied again, after it closed, from a window that still shows it
rememberImage('/run/c.png', 'linux', 3);
same('after it closed: not saved either', [texts(), images.length], [['image', 'before'], 1]);
safe = false;                                           // (the mark outlives even that)
remember('secret');
same('the mark stays', texts(), ['image', 'before']);
remember('/media/x/Papers/a');
same('a path of one', texts(), ['image', 'before']);
console.log(bad ? `safe-clipboard-test: ${bad} FAILED` : `safe-clipboard-test: ok (${n} checks)`);
process.exit(bad ? 1 : 0);
