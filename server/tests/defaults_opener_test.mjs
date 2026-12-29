// defaults_opener_test.mjs — which app opens a type (sdk/defaults.js defaultOpenerId) and where a downloaded file goes
// (sdk/sysopen.js openFileWithApps, what a Linux app's "open the download" reaches through lord-open and the portal).
// ws231 QA: sample.tar.gz opened in the PDF viewer, because every "application/" type was taken for the PDF category's
// family. Only text, image, audio and video are families; an archive goes to Files, an unknown type to its declared app
// or Files. Bundled with esbuild, the SDK's window, file and i18n neighbours stubbed.
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { createRequire } from 'node:module';
import { fileURLToPath, pathToFileURL } from 'node:url';

let fail = 0, n = 0;
const ok = (c, m) => { n++; if (!c) { fail++; console.log('FAIL ' + m); } };
const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..');
let esbuild = null;
for (const p of [path.join(root, 'node_modules'), ...(process.env.NODE_PATH || '').split(':').filter(Boolean)]) {
  try { esbuild = createRequire(path.join(p, 'x.js'))('esbuild'); break; } catch (e) { /* next */ }
}
if (!esbuild) { console.log('skipped: needs node_modules (esbuild)'); process.exit(0); }

const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'defopen-'));
const stub = path.join(tmp, 'stub.mjs');
fs.writeFileSync(stub, `export const opened = [];
export const installed = new Set(['files', 'photos', 'pdf', 'player', 'editor', 'calendar', 'contacts', 'mail', 'terminal', 'passwords']);
export const wm = { open: (id, o) => { opened.push([id, o && o.args ? o.args : {}]); return true; } };
export const getApp = (id) => (installed.has(id) ? { id, Icon: id } : null);
export const appName = (a) => a.id;
export const tOptional = (k) => k;
export const waitFor = () => Promise.resolve();
export const appsOff = () => [];
export const isAppOff = () => false;
export const events = { importFile: () => Promise.resolve() };
export const books = { list: () => Promise.resolve([]) };
export const contacts = { importFile: () => Promise.resolve() };
export const intoNewFile = (path, kind, call) => Promise.resolve(call && call('f')).then(() => ({ ok: true }));
export const saveBlobAsync = () => Promise.resolve({ ok: true });
export const basename = (p) => String(p).split('/').pop();
export const parent = (p) => String(p).split('/').slice(0, -1).join('/') || '/';`);
const out = path.join(tmp, 'b.mjs');
const entry = path.join(tmp, 'entry.mjs');
fs.writeFileSync(entry, `export * from ${JSON.stringify(path.join(root, 'sdk/sysopen.js'))};
export { defaultOpenerId, familyCategory, defaultInfo, setDefaultFor, resetDefaultFor, candidatesFor } from ${JSON.stringify(path.join(root, 'sdk/defaults.js'))};
export { opened } from ${JSON.stringify(stub)};`);
await esbuild.build({
  entryPoints: [entry], bundle: true, format: 'esm', platform: 'node', outfile: out, logLevel: 'silent',
  plugins: [{ name: 's', setup(b) { b.onResolve({ filter: /^\.\/(windows|fs|calendar|contacts|appsoff|i18n|doc)\.js$/ }, () => ({ path: stub })); } }],
});

// the session's lord.mime: the person's choices (user), the system's mimeapps.list (system), apps that declare a type
const user = new Map(), system = new Map(), declared = new Map();
const GUESS = { pdf: 'application/pdf', png: 'image/png', txt: 'text/plain', gz: 'application/x-compressed-tar', zip: 'application/zip',
  odt: 'application/vnd.oasis.opendocument.text', mp3: 'audio/mpeg', mkv: 'video/x-matroska', xyz: 'application/octet-stream', xcf: 'image/x-xcf', kdbx: 'application/x-keepass2' };
const launched = [], offers = [];
let agent = false, answer = { token: 5, name: 'Work.kdbx', folder: '~/Keys', removable: false };
globalThis.lord = {
  mime: {
    get: (m) => user.get(m) || null,
    set: (m, id) => { user.set(m, id); return true; },
    unset: (m) => { user.delete(m); return true; },
    resolve: (m) => (user.has(m) ? { id: user.get(m), explicit: true, source: 'user' } : system.has(m) ? { id: system.get(m), explicit: false, source: 'system' }
      : declared.has(m) ? { id: declared.get(m), explicit: false, source: 'declared' } : null),
    guess: (name) => GUESS[String(name).split('.').pop()] || 'application/octet-stream',
  },
  apps: { launchWith: (id, p) => { launched.push([id, p]); return !!id; } },
  fs: { stat: () => ({}) },
  vault: { offer: (p) => { offers.push(p); if (agent) throw new Error('not for an AI agent'); return answer; } },
};
const M = await import(pathToFileURL(out).href);

// ---- defaultOpenerId: every category, by its exact types and by family ----
const expect = {
  'application/pdf': 'lordos-pdf.desktop',
  'image/png': 'lordos-photos.desktop', 'image/svg+xml': 'lordos-photos.desktop', 'image/x-xcf': 'lordos-photos.desktop',
  'audio/mpeg': 'lordos-player.desktop', 'audio/x-foo': 'lordos-player.desktop',
  'video/mp4': 'lordos-player.desktop', 'video/x-foo': 'lordos-player.desktop',
  'text/plain': 'lordos-editor.desktop', 'text/x-csrc': 'lordos-editor.desktop', 'text/x-script.python': 'lordos-editor.desktop',
  'text/calendar': 'lordos-calendar.desktop',
  'application/x-keepass2': 'lordos-passwords.desktop',
  'message/rfc822': 'lordos-mail.desktop', 'x-scheme-handler/mailto': 'lordos-mail.desktop',
  // no family for these: nothing chosen, nothing declared, so no app (the archive and "reveal" rules decide)
  'application/x-compressed-tar': null, 'application/gzip': null, 'application/zip': null, 'application/x-7z-compressed': null,
  'application/vnd.rar': null, 'application/octet-stream': null, 'application/x-executable': null,
  'application/vnd.oasis.opendocument.text': null, 'application/json': null, 'inode/directory': null, 'x-scheme-handler/https': null,
  'application': null, '': null,
};
for (const [mime, want] of Object.entries(expect)) ok(M.defaultOpenerId(mime) === want, `defaultOpenerId(${mime}) = ${M.defaultOpenerId(mime)}, want ${want}`);
ok(M.familyCategory('application/x-compressed-tar') === undefined, 'application/ is no family');
ok(M.familyCategory('text/x-foo')?.id === 'text' && M.familyCategory('image/x-foo')?.id === 'images', 'text/ and image/ are');
ok(M.familyCategory('audio/x-foo')?.id === 'music' && M.familyCategory('video/x-foo')?.id === 'video', 'audio/ and video/ are');
ok(M.familyCategory('text') === undefined, 'a bare top level is no type');
// a Linux app that declares the type opens it; the person's choice wins over everything
declared.set('application/vnd.oasis.opendocument.text', 'libreoffice-writer.desktop');
ok(M.defaultOpenerId('application/vnd.oasis.opendocument.text') === 'libreoffice-writer.desktop', 'a declared app for an office type');
declared.set('application/x-compressed-tar', 'org.gnome.FileRoller.desktop');
ok(M.defaultOpenerId('application/x-compressed-tar') === 'org.gnome.FileRoller.desktop', 'a declared archive app');
declared.clear();
user.set('image/png', 'org.gnome.Loupe.desktop');
ok(M.defaultOpenerId('image/png') === 'org.gnome.Loupe.desktop', 'the person\'s choice');
user.clear();
system.set('application/pdf', 'org.gnome.Evince.desktop');
ok(M.defaultOpenerId('application/pdf') === 'org.gnome.Evince.desktop', 'the system\'s default');
system.clear();

// ---- openFileWithApps: where each download goes ----
const run = (p) => { M.opened.length = 0; launched.length = 0; M.openFileWithApps(p); return { app: M.opened[0]?.[0] || null, args: M.opened[0]?.[1] || {}, launched: [...launched] }; };
let r = run('/h/Descargas/sample.tar.gz');
ok(r.app === 'files' && r.args.path === '/h/Descargas/sample.tar.gz', `sample.tar.gz browses in Files: ${JSON.stringify(r)}`);
r = run('/h/Descargas/b.zip');
ok(r.app === 'files', `a zip in Files: ${JSON.stringify(r)}`);
ok(run('/h/Descargas/a.pdf').app === 'pdf', 'a PDF in the PDF viewer');
ok(run('/h/Descargas/photo.png').app === 'photos', 'a PNG in Photos');
ok(run('/h/Descargas/notes.txt').app === 'editor', 'a TXT in the editor');
ok(run('/h/Descargas/song.mp3').app === 'player' && run('/h/Descargas/m.mkv').app === 'player', 'audio and video in the Player');
ok(run('/h/Descargas/pic.xcf').app === 'photos', 'an image/ type by family in Photos');
r = run('/h/Descargas/letter.odt');
ok(r.app === 'files' && r.args.select === 'letter.odt', `an office file with no app: shown in Files, selected: ${JSON.stringify(r)}`);
r = run('/h/Descargas/blob.xyz');
ok(r.app === 'files' && r.args.path === '/h/Descargas' && r.args.select === 'blob.xyz', `an unknown file is shown in its folder: ${JSON.stringify(r)}`);
declared.set('application/vnd.oasis.opendocument.text', 'libreoffice-writer.desktop');
r = run('/h/Descargas/letter.odt');
ok(r.launched.length === 1 && r.launched[0][0] === 'libreoffice-writer', `an office file in its declared app: ${JSON.stringify(r)}`);
declared.clear();
// a deactivated PDF viewer: never a PDF viewer for an archive either way
user.set('application/pdf', 'lordos-pdf.desktop');
ok(run('/h/Descargas/sample.tar.gz').app === 'files', 'an archive never reaches the PDF viewer');
user.clear();

// a file of passwords (docs/PASSWORDS-VAULTS.md V7): Passwords gets what lord-server says of it, never the path
const K = '/h/Keys/Work.kdbx', OTHER = 'org.keepassxc.KeePassXC.desktop';
r = run(K);
ok(r.app === 'passwords' && offers.length === 1 && offers[0] === K && r.args.offers?.[0].token === 5 && r.args.offers[0].name === 'Work.kdbx', `a .kdbx is offered to Passwords: ${JSON.stringify(r)}`);
ok(!JSON.stringify(r.args).includes('/h/'), 'and its path isn\'t given');
answer = { listed: 2 };
r = run(K).args.offers;
ok(r.length === 2 && r[1].listed === 2 && r[0].token === 5 && r[0].nonce !== r[1].nonce, 'one that is in the list: its number; the one from a moment ago isn\'t lost');
ok(run('/h/Keys/Old.kdb').app === 'passwords', 'an older .kdb: Passwords says why it can\'t');
agent = true;
ok(run(K).app === null, 'an AI agent opens nothing with it');
agent = false;
// the row of Settings: Passwords by itself even with another one installed; changed, and back
const linux = [{ kind: 'linux', desktopId: 'org.keepassxc.KeePassXC', name: 'KeePassXC', mimeTypes: 'application/x-keepass2;' }, { kind: 'linux', desktopId: 'x', name: 'X', mimeTypes: 'application/zip;' }];
declared.set('application/x-keepass2', OTHER);
ok(M.defaultInfo('vault')?.auto && M.defaultInfo('vault').id === 'lordos-passwords.desktop' && run(K).app === 'passwords', 'automatic is Passwords with KeePassXC installed');
ok(M.candidatesFor('vault', linux).map((c) => c.id).join() === `lordos-passwords.desktop,${OTHER}`, 'both can be chosen, and nothing else');
offers.length = 0;
M.setDefaultFor('vault', OTHER);
r = run(K);
ok(r.app === null && r.launched[0]?.[0] === 'org.keepassxc.KeePassXC' && r.launched[0][1] === K && !offers.length && !M.defaultInfo('vault').auto, `the one chosen opens it, and Passwords isn't told: ${JSON.stringify(r)}`);
M.resetDefaultFor('vault');
ok(run(K).app === 'passwords' && M.defaultInfo('vault').auto, 'and back');
declared.clear();

fs.rmSync(tmp, { recursive: true, force: true });
console.log(`defaults-opener-test: ${n - fail} ok, ${fail} failed`);
process.exit(fail ? 1 : 0);
