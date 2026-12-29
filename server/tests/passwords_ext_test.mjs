// passwords_ext_test.mjs — LordOS's browser extension as a package: signed once for a content, checked at each build, and nothing at
// all when it isn't right (tools/passwords-extension.mjs, tools/release/sign-extension.sh), with keys made here; that the id is the
// same everywhere it is written; and what the package takes away when it goes (tools/iso/mkdeb.sh).
import { execFileSync, spawnSync } from 'node:child_process';
import { generateKeyPairSync } from 'node:crypto';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { buildInto, crx, external, idOf, INSTALLED, pack, publicHalf, readTree, signTree, testPackage, zip } from '../../tools/passwords-extension.mjs';

let n = 0, bad = 0;
const eq = (what, got, want) => { n++; if (JSON.stringify(got) !== JSON.stringify(want)) { bad++; console.log(`✗ ${what}\n    got  ${JSON.stringify(got)}\n    want ${JSON.stringify(want)}`); } };
const no = (f) => { try { f(); return 'done'; } catch (e) { return e.message; } };
const repo = fileURLToPath(new URL('../../', import.meta.url)), text = (f) => fs.readFileSync(path.join(repo, f), 'utf8');
const T = fs.mkdtempSync(path.join(os.tmpdir(), 'pwextpkg-'));
process.on('exit', () => fs.rmSync(T, { recursive: true, force: true }));

// ---- one id ----
const id = idOf(publicHalf(readTree()));
eq('and the one a hostile program is tried with', text('tools/vm/e2e/passwords-browser/hostile.py').match(/EXT_ID'\) or '([a-p]{32})'/)?.[1], id);
eq('the id of the public half is the one in the code', text('server/src/webpw/wpext.h').match(/define WEBPW_CHROMIUM_ID "([a-p]{32})"/)[1], id);
eq('in the native messaging file', JSON.parse(text('packaging/browser/chromium.json')).allowed_origins, [`chrome-extension://${id}/`]);
eq('and in what the package removes', [...text('tools/iso/mkdeb.sh').matchAll(/\b[a-p]{32}\b/g)].map((m) => m[0]), [id]);
const gecko = JSON.parse(text('assets/browser/passwords/manifest.json')).browser_specific_settings.gecko.id;
eq('Firefox\'s too', [JSON.parse(text('packaging/browser/mozilla.json')).allowed_extensions, text('server/src/webpw/wpext.h').includes(`WPEXT_FIREFOX_ID "${gecko}"`), text('tools/iso/mkdeb.sh').includes(`/${gecko} passwords"`)], [[gecko], true, true]);
for (const f of ['chromium', 'mozilla']) eq(`${f}: our program, by its whole path`, [JSON.parse(text(`packaging/browser/${f}.json`)).path, JSON.parse(text(`packaging/browser/${f}.json`)).type], ['/usr/lib/lordos/bin/lord-pwproxy', 'stdio']);

// ---- the signature ----
const s = testPackage(path.join(T, 'a')), dir = path.join(T, 'a/passwords'), key = path.join(T, 'a/test-key.pem'), now = s.version;
eq('a content signed with its key makes a package, twice the same', Buffer.compare(pack(s, dir), pack(signTree(key, { dir }), dir)), 0);
eq('no private key in what is kept', Object.keys(s).sort(), ['files', 'id', 'sha256', 'signature', 'version']);
const change = (f, how) => { const p = path.join(dir, f), was = fs.readFileSync(p); fs.writeFileSync(p, how(was.toString())); return () => fs.writeFileSync(p, was); };
let back = change('host.js', (x) => `${x}\n`);
eq('one byte more: none', no(() => pack(s, dir)), 'assets/browser/passwords changed after it was signed: tools/release/sign-extension.sh');
eq('and it isn\'t signed again under the same version', no(() => signTree(key, { dir, last: s })), `the content changed since ${now} was signed: raise "version" in manifest.json`);
back();
back = change('manifest.json', (x) => x.replace(`"${now}"`, '"99.1.1"'));
eq('a higher version: signed', signTree(key, { dir, last: s }).version, '99.1.1');
back();
const other = path.join(T, 'other.pem');
fs.writeFileSync(other, generateKeyPairSync('rsa', { modulusLength: 2048 }).privateKey.export({ format: 'pem', type: 'pkcs8' }));
eq('another key: nothing', no(() => signTree(other, { dir })), 'this isn\'t the key of manifest.json');
eq('nor for the real one', no(() => signTree(other)), 'this isn\'t the key of manifest.json');
const wrong = Buffer.from(s.signature, 'base64'); wrong[9] ^= 1;
eq('a signature that isn\'t', no(() => crx(publicHalf(readTree(dir)), wrong, zip(readTree(dir)))), 'the signature isn\'t of this content, or isn\'t of this key');
fs.writeFileSync(path.join(dir, 'extra.txt'), 'x');
eq('a file that isn\'t the extension\'s', no(() => pack(s, dir)), 'not a file of the extension: extra.txt');
fs.rmSync(path.join(dir, 'extra.txt'));
fs.symlinkSync('/etc/passwd', path.join(dir, 'extra.js'));
eq('nor a link', no(() => pack(s, dir)), 'not a file of the extension: extra.js');
fs.rmSync(path.join(dir, 'extra.js'));

// ---- the build ----
const out = path.join(T, 'out'), sig = path.join(T, 'sig.json');
fs.mkdirSync(out);
const made = () => fs.readdirSync(out).sort();
eq('not signed: no package, and why', [buildInto(out, { dir, signed: sig }), made()], ['it isn\'t signed: tools/release/sign-extension.sh', []]);
fs.writeFileSync(sig, JSON.stringify(s));
eq('signed: the package, and where it is', [buildInto(out, { dir, signed: sig }), made(), fs.readFileSync(path.join(out, 'passwords.json'), 'utf8')], ['', ['passwords.crx', 'passwords.json'], external(INSTALLED, now)]);
back = change('host.js', (x) => `${x}\n`);
eq('changed after it: the old package goes too', [!!buildInto(out, { dir, signed: sig }), made()], [true, []]);
back();
fs.writeFileSync(sig, '{}');
eq('a signature file of nonsense', [!!buildInto(out, { dir, signed: sig }), made()], [true, []]);
eq('a release stops without it', /elif \[ "\$\{REQUIRE_SIGNED_CODE:-0\}" = 1 \]; then\n    echo "missing assets\/browser\/passwords\.crx[^\n]*exit 1/.test(text('tools/iso/mkdeb.sh')), true);
const SIG = 'assets/browser/passwords.sig.json', S = path.join(repo, 'tools/release/sign-extension.sh'), kept = () => fs.existsSync(path.join(repo, SIG)) && text(SIG), before = kept();
const run = (args, input) => { const r = spawnSync('sh', [S, ...args], { input, encoding: 'utf8' }); return [r.status, r.stdout + r.stderr]; };
const shown = run([other], 'no\n');
eq('the script says what it is going to sign, and doesn\'t without a yes', [shown[0], shown[1].includes(id), shown[1].includes('content.js'), shown[1].includes('not signed'), /PRIVATE/.test(shown[1])], [1, true, true, true, false]);
eq('with a key that isn\'t the extension\'s, it fails', [run([other, '-y'])[0], run([])[0], run([path.join(T, 'none.pem')])[0]], [1, 2, 1]);
eq('and nothing is written', kept(), before);

// ---- the package goes: its postrm, in a made-up root ----
const post = text('tools/iso/mkdeb.sh').match(/\n(# LordOS's extension in Google Chrome and Firefox[\s\S]*?\nfi\n)/)[1];
const chrome = `usr/share/google-chrome/extensions/${id}.json`, fox = `usr/share/mozilla/extensions/{ec8030f7-c20a-464f-9b0e-13a3a9e97384}/${gecko}`, A = '/usr/lib/lordos/assets/browser/';
const root = path.join(T, 'root'), left = () => [chrome, fox].map((f) => { try { return fs.lstatSync(path.join(root, f)).isSymbolicLink() ? 'link' : 'file'; } catch { return ''; } });
const put = (a, b) => {
  fs.rmSync(root, { recursive: true, force: true });
  for (const [f, to] of [[chrome, a], [fox, b]]) {
    fs.mkdirSync(path.dirname(path.join(root, f)), { recursive: true });
    if (to === 'file') fs.writeFileSync(path.join(root, f), 'x'); else if (to) fs.symlinkSync(to, path.join(root, f));
  }
};
const rm = (arg) => { execFileSync('sh', ['-ec', post.replaceAll('"/usr/share', `"${root}/usr/share`), 'postrm', arg]); return left(); };
eq('(it is the one of the package)', [post.includes(chrome), post.includes(fox)], [true, true]);
for (const how of ['remove', 'purge']) { put(`${A}passwords.json`, `${A}passwords`); eq(`${how}: both links go`, rm(how), ['', '']); }
for (const how of ['upgrade', 'failed-upgrade', 'abort-install', 'disappear']) { put(`${A}passwords.json`, `${A}passwords`); eq(`${how}: they stay`, rm(how), ['link', 'link']); }
put('file', '/opt/other'); eq('what isn\'t ours stays', rm('purge'), ['file', 'link']);
put(`${A}passwords`, `${A}passwords.json`); eq('nor a link that isn\'t exactly ours', rm('remove'), ['link', 'link']);
put('', ''); eq('and none is no error', rm('remove'), ['', '']);
console.log(`${bad ? '✗' : '✓'} passwords-extension: ${n - bad}/${n}`);
process.exit(bad ? 1 : 0);
