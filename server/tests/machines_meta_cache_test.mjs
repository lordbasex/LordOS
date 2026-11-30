// machines_meta_cache_test.mjs — apps/machines/meta.js's cache of a machine's app.json (GitHub #267: "Close the window
// when the machine stops" could not be switched from On to Off). readMeta keeps what it parsed while the file's stat
// stays the same, and writeMeta merges its patch over what is already there. Before the fix the cache was keyed on the
// mtime alone and writeMeta merged over the cache, so a copy older than the file came back:
//   - the same mtime for two writes (whole-second times on FAT/exFAT and some network mounts, or two writes inside one
//     clock tick) kept the older contents;
//   - a second copy of meta.js (its own cache) or another writer that changed the file underneath, then a write of any
//     other key through the stale copy, put the old closeOnStop: true back.
// meta.js is bundled with esbuild ('@lordos/sdk' replaced by a stub over an in-memory fs whose clock only moves when the
// test says so: every write in a step gets the same mtime and ctime). Two bundles are two module instances with caches
// of their own. Prints one line; exits 1 on a failure, 77 without esbuild.
import { createRequire } from 'node:module';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.resolve(here, '..', '..');
let esbuild = null;
for (const p of [path.join(root, 'node_modules'), ...(process.env.NODE_PATH || '').split(':').filter(Boolean)]) {
  try { esbuild = createRequire(path.join(p, 'x.js'))('esbuild'); break; } catch (e) { /* next */ }
}
if (!esbuild) { console.log('skipped: needs node_modules (esbuild)'); process.exit(77); }

// the fake lord.fs: whole seconds, frozen until tick()
const files = new Map();
let now = 1_764_000_000_000;
const tick = () => { now += 1000; };
let writes = 0;
globalThis.lord = { fs: {
  stat: (p) => { const f = files.get(p); if (!f) throw new Error('ENOENT'); return { mtime: f.mtime, ctime: f.ctime, size: Buffer.byteLength(f.data) }; },
  read: (p) => { const f = files.get(p); if (!f) throw new Error('ENOENT'); return f.data; },
  write: (p, d) => { writes++; files.set(p, { data: String(d), mtime: now, ctime: now }); return true; },
} };
// another program (or an older copy of the app) writing app.json: same clock
const putRaw = (p, obj) => files.set(p, { data: JSON.stringify(obj), mtime: now, ctime: now });
const onDisk = (p) => JSON.parse(files.get(p).data);

const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'machines-meta-'));
const stub = path.join(tmp, 'sdk-stub.js');
fs.writeFileSync(stub, `export const fs = { stat: (p) => lord.fs.stat(p), read: (p) => lord.fs.read(p), write: (p, d) => lord.fs.write(p, d) };
export { cleanGuestApps } from ${JSON.stringify(path.join(root, 'sdk', 'guestappsmodel.js'))};
`);
const load = async (name) => {
  const out = path.join(tmp, `${name}.mjs`);
  esbuild.buildSync({ entryPoints: [path.join(root, 'apps', 'machines', 'meta.js')], bundle: true, format: 'esm', outfile: out,
    alias: { '@lordos/sdk': stub }, logLevel: 'error' });
  return import(pathToFileURL(out).href);
};
const A = await load('configure');       // Configure's copy
const B = await load('other');           // a second copy: the machine's window in another realm, an older Machines…

let pass = 0, fail = 0;
const eq = (name, got, want) => {
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g === w) pass++; else { fail++; console.log(`✗ ${name}: want ${w}, got ${g}`); }
};

const L = '/home/a/Machines';
let n = 0;
const fresh = (obj) => { const dir = `${L}/M${++n}.lordvm`; if (obj) putRaw(`${dir}/app.json`, obj); return dir; };
const file = (dir) => `${dir}/app.json`;

// 1. Configure alone, every click inside one second: On, Off, On, Off (the switch's own flow: writeMeta, then readMeta)
{
  const dir = fresh({ os: 'debian', closeOnStop: true });
  eq('starts on', A.readMeta(dir).closeOnStop, true);
  for (const want of [false, true, false]) {
    A.writeMeta(dir, { closeOnStop: want });
    eq(`same second: switched to ${want}`, A.readMeta(dir).closeOnStop, want);
    eq(`same second: on the disk ${want}`, onDisk(file(dir)).closeOnStop, want);
  }
  eq('the other keys kept', onDisk(file(dir)).os, 'debian');
}

// 2. GitHub #267: the other copy read app.json (closeOnStop on) and cached it; Configure turns it off in the same second;
// then the other copy writes another key (the guest's apps, apps mode). Off must stay off.
{
  const dir = fresh({ os: 'windows', closeOnStop: true, autoPause: true });
  eq('other copy sees on', B.readMeta(dir).closeOnStop, true);
  A.writeMeta(dir, { closeOnStop: false, autoPause: false });
  eq('Configure: off', A.readMeta(dir).closeOnStop, false);
  B.writeMeta(dir, { guestApps: [] });
  eq('#267: closeOnStop stays off after the other copy writes', onDisk(file(dir)).closeOnStop, false);
  eq('#267: autoPause stays off after the other copy writes', onDisk(file(dir)).autoPause, false);
  eq('#267: Configure still reads off', A.readMeta(dir).closeOnStop, false);
  eq('#267: the other copy reads off', B.readMeta(dir).closeOnStop, false);
}

// 3. a write underneath with the same mtime and ctime but another size: readMeta must not return the old copy
{
  const dir = fresh({ os: 'debian', closeOnStop: true });
  eq('cached on', A.readMeta(dir).closeOnStop, true);
  putRaw(file(dir), { os: 'debian', closeOnStop: false });
  eq('same mtime, other size: read again', A.readMeta(dir).closeOnStop, false);
}

// 4. worst case, same mtime, ctime and size (onClose 'ask' → 'ask' is the same; 'keep' → 'stop' isn't a choice, so a
// made-up same-length notes): readMeta may serve its copy until the file changes again, but a write never puts it back
{
  const dir = fresh({ notes: 'aaaa', closeOnStop: true });
  eq('cached', A.readMeta(dir).notes, 'aaaa');
  putRaw(file(dir), { notes: 'bbbb', closeOnStop: true });
  A.writeMeta(dir, { keepAwake: false });
  eq('a write merges over the disk, not the cache', onDisk(file(dir)).notes, 'bbbb');
  eq('and reads it back', A.readMeta(dir).notes, 'bbbb');
}

// 5. the clock moving: an ordinary change between two polls is seen; an unchanged file is served from the cache
{
  const dir = fresh({ os: 'debian' });
  const first = A.readMeta(dir);
  eq('unchanged: the same object (no parse)', A.readMeta(dir) === first, true);
  tick();
  putRaw(file(dir), { os: 'debian', autoPause: true });
  eq('a later change is seen', A.readMeta(dir).autoPause, true);
}

// 6. no app.json yet: the first write makes it; a file that isn't JSON is replaced by the patch alone
{
  const dir = fresh(null);
  eq('missing: {}', A.readMeta(dir), {});
  eq('first write', A.writeMeta(dir, { closeOnStop: true }), true);
  eq('first write read back', A.readMeta(dir).closeOnStop, true);
  const bad = fresh(null);
  files.set(file(bad), { data: '{not json', mtime: now, ctime: now });
  A.writeMeta(bad, { closeOnStop: false });
  eq('not JSON: replaced', onDisk(file(bad)), { closeOnStop: false });
}

fs.rmSync(tmp, { recursive: true, force: true });
if (fail) { console.log(`FAIL machines-meta-cache: ${fail} failed, ${pass} passed`); process.exit(1); }
console.log(`machines-meta-cache: ${pass} checks passed (${writes} writes)`);
