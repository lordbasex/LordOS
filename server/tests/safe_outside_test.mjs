// node tests/safe_outside_test.mjs — every place of the desktop's JavaScript that writes to the disk is known, and is one of:
//   gated   a path that isn't known to be outside a safe is left out (sdk/insafe.js), or the write is refused
//   asked   the person asked for that file, there: Save, Export
//   none    it can't have a file's name or content
// (docs/ENCRYPTED-DISKS.md section 7 has the table, the C side's too). A write that isn't here fails: say which it is.
import { readFileSync, readdirSync, statSync } from 'node:fs';
import { fileURLToPath } from 'node:url';

const root = fileURLToPath(new URL('../../', import.meta.url));
const WHERE = {
  gated: {
    'sdk/settings.js': 'settingsText', 'sdk/index.js': 'settingsText', 'sdk/clipboard.js': 'toSave()', 'sdk/spotlight.js': 'gate(', 'apps/files/ops.js': 'Gate(', 'apps/player/library.js': 'safeGate(',
  },
  asked: ['sdk/safesheets.jsx', 'apps/logs/index.jsx', 'apps/logs/hands.jsx', 'apps/databases/console.jsx', 'apps/editor/index.jsx', 'apps/sysinfo/index.jsx', 'apps/sysinfo/performance.jsx', 'apps/passwords/Lock.jsx', 'apps/machines/logs.jsx', 'apps/machines/settingswin.jsx',
    'apps/disks/resize.jsx', 'apps/files/index.jsx', 'apps/notes/store.js', 'apps/settings/HandsSkills.jsx', 'apps/settings/PersonalVoice.jsx', 'apps/imager/platform.js', 'apps/terminal/ClaudeBar.jsx'],
  none: ['sdk/fs.js', 'sdk/cloudcheck.js', 'sdk/cloudmock.js', 'sdk/describe.js', 'sdk/voicemanager.js', 'sdk/sentinela.js', 'apps/settings/Cloud.jsx', 'apps/machines/store.js', 'apps/machines/meta.js', 'apps/machines/logos.js', 'apps/mail/store.js', 'apps/mail/prefs.js',
    'sdk/savenotes.js'],
};
// a call that writes: lord.fs.write(Async) and the window's fs.useWrite, the clipboard's store, the settings
const WRITES = /\b(?:fs\.write(?:Async)?|fs\.useWrite|saveStore|writeStore|settings\.save)\s*\(/;
const files = [];
const walk = (d) => { for (const n of readdirSync(root + d)) { const p = `${d}/${n}`; if (statSync(root + p).isDirectory()) walk(p); else if (/\.jsx?$/.test(n)) files.push(p); } };
walk('sdk'); walk('apps');
let bad = 0, n = 0;
const say = (t) => { bad++; console.log(`FAIL ${t}`); };
const known = new Set([...Object.keys(WHERE.gated), ...WHERE.asked, ...WHERE.none]);
for (const f of files) {
  const text = readFileSync(root + f, 'utf8').split('\n').filter((l) => !/^\s*(\/\/|\*)/.test(l)).join('\n');
  if (!WRITES.test(text)) { if (known.has(f)) say(`${f} writes nothing any more: take it out of the list`); continue; }
  n++;
  if (!known.has(f)) { say(`${f} writes to the disk and isn't in the list: can it have the name or the content of a file inside a safe?`); continue; }
  const gate = WHERE.gated[f];
  if (gate) for (const l of text.split('\n')) if (WRITES.test(l) && !/^(export )?(const|function) /.test(l.trim()) && !l.includes(gate) && !l.includes('items: []') && !/writeStore\(|saveStore\(name|fs\.write\(`\$\{DIR\}/.test(l) && !/save\(text/.test(l)) say(`${f}: a write without ${gate}: ${l.trim().slice(0, 120)}`);
}
// the calls that make a copy of a file or of part of it, by where the copy goes. The scan of 2026-12-23 found one that nobody had thought of
// (what is looked at inside an archive), because only fs.write was looked for here
//   beside  next to the original, or in its own disk      asked  the person chose that copy, there      gated  goes elsewhere when it may be in a safe
//   none    it isn't a file of the person's (or the call itself, not a use of it)
const COPIES = /\b(?:fs\.copy|archive\.(?:extract|create)|saveBlob(?:Async)?|intoNewFile|media\.(?:saveImage|edit|transcode)|doc\.save|lord\.doc\.savePdf|blobSave(?:Async)?|arcExtract|arcCreate)\s*\(/;
const COPY = {
  beside: ['apps/photos/index.jsx', 'apps/files/imageactions.js', 'apps/pdf/index.jsx', 'apps/screenshots/editor.jsx', 'apps/recorder/index.jsx', 'sdk/upscale.js'],
  asked: ['apps/files/index.jsx', 'apps/notes/store.js', 'apps/mail/Reading.jsx', 'apps/machines/transfers.jsx', 'apps/scanner/index.jsx', 'apps/fonts/index.jsx', 'apps/settings/AvatarEditor.jsx', 'apps/settings/AI.jsx', 'apps/screenshots/index.jsx', 'sdk/fileops.js', 'sdk/printdialog.jsx'],
  gated: { 'apps/files/archive.js': 'placeFor(' },
  none: ['sdk/archive.js', 'sdk/doc.js', 'sdk/pdf.js', 'sdk/fs.js', 'sdk/media.js', 'sdk/vault.js', 'sdk/voice.js', 'sdk/mail.js', 'sdk/cloud.js', 'sdk/cloudmock.js', 'apps/settings/Cloud.jsx', 'apps/machines/logos.js'],
};
const kc = new Set([...COPY.beside, ...COPY.asked, ...COPY.none, ...Object.keys(COPY.gated)]);
for (const f of files) {
  const text = readFileSync(root + f, 'utf8').split('\n').filter((l) => !/^\s*(\/\/|\*)/.test(l)).join('\n');
  if (!COPIES.test(text)) { if (kc.has(f)) say(`${f} copies nothing any more: take it out of the list`); continue; }
  n++;
  if (!kc.has(f)) say(`${f} makes a copy of a file and isn't in the list: where does it go when the original is in a safe?`);
  else if (COPY.gated[f] && !text.includes(COPY.gated[f])) say(`${f}: the copy isn't gated`);
}
// and what isn't a write of its own: the windows that come back, what the clipboard keeps, thumbnails, the log
const has = (f, s, why) => { n++; if (!readFileSync(root + f, 'utf8').includes(s)) say(`${f}: ${why}`); };
has('sdk/sessionrestore.jsx', 'safes.names(args)', 'the saved windows name nothing inside a safe');
has('sdk/index.js', 'namesSafe(w.args)', 'nor the ones a change of style opens again');
has('sdk/index.js', 'lord.themes.keepCarry(', 'what they carry stays in lord-server');
has('sdk/clipboard.js', '!safeWasOpen()', 'a picture copied once a safe was open is not saved');
has('server/src/media/media.c', 'safelist_dev(st.st_dev)', 'no thumbnail');
has('server/src/lordlog.c', 'safehide(', 'no name in the logs');
// a file's bare name isn't recognised in the log (safehide.h cuts paths): no line of ours says one
for (const f of files) for (const l of readFileSync(root + f, 'utf8').split('\n')) {
  if (!/console\.(log|warn|error|info|debug)\(/.test(l) || /^\s*\/\//.test(l)) continue;
  const said = l.slice(l.search(/console\.(log|warn|error|info|debug)\(/));
  if (/\$\{(fs\.)?base[nN]ame\(|\$\{(e|f|entry|file)\.name\}/.test(said)) say(`${f}: a file's name in the log: ${said.slice(0, 120)}`);
}
has('sdk/print.js', 'forget', 'what is printed once a safe was open doesn\'t stay in the printing system');
has('apps/files/index.jsx', 'console.log(`files: ${e?.code ||', 'an error is logged by its code: its text has the file\'s name');
console.log(bad ? `safe-outside-test: ${bad} FAILED` : `safe-outside-test: ok (${n} places)`);
process.exit(bad ? 1 : 0);
