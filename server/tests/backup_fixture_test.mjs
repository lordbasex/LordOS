// The statuses that Backups' menu bar item and window are built from (tests/fixtures/backup-status-jobs.json) have the shape that
// docs/BACKUP-JOBS.md 16.5 says, with every state and every error text there. It holds as it is when the rest is written:
// change it only together with section 16. node server/tests/backup_fixture_test.mjs
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { backupItemState, backupMenu } from '../../sdk/backupstatusmodel.js';

const here = path.dirname(fileURLToPath(import.meta.url));
const text = fs.readFileSync(path.join(here, 'fixtures/backup-status-jobs.json'), 'utf8');
const errors = JSON.parse(fs.readFileSync(path.join(here, '../../assets/locales/en/errors.json'), 'utf8'));
const cases = JSON.parse(text);

let ok = 0;
const check = (what, cond, more = '') => { if (cond) ok++; else { console.log(`FAIL ${what} ${more}`); process.exitCode = 1; } };

// a shape: a type's name, several with |, [of], { fields } (these and no others), { or: a shape } (or null)
const kind = (v) => (v === null ? 'null' : Array.isArray(v) ? 'array' : typeof v);
function shape(what, v, s) {
  if (typeof s === 'string') { check(what, s.split('|').includes(kind(v)), `is ${kind(v)}, not ${s}`); return; }
  if (Array.isArray(s)) { check(what, Array.isArray(v), 'is not a list'); if (Array.isArray(v)) v.forEach((x, i) => shape(`${what}[${i}]`, x, s[0])); return; }
  if (s.or) { if (v === null) ok++; else shape(what, v, s.or); return; }
  check(what, kind(v) === 'object', `is ${kind(v)}`);
  if (kind(v) !== 'object') return;
  const a = Object.keys(v).sort().join(), b = Object.keys(s).sort().join();
  check(`${what}: its fields`, a === b, `\n  has    ${a}\n  wants  ${b}`);
  for (const k of Object.keys(s)) if (k in v) shape(`${what}.${k}`, v[k], s[k]);
}

const N = 'number', S = 'string', B = 'boolean';
const PROGRESS = { phase: S, stopping: B, files: N, totalFiles: N, bytes: N, totalBytes: N, copied: N, linked: N, file: S };
const LAST = { when: N, ok: N, id: S, files: N, copied: N, linked: N, bytes: N, errors: N, secs: N, error: S, machinesBusy: N, machinesBusyNames: [S], machinesLeftOut: N,
  safesOpen: [{ name: S, copied: N }] };
const CHECK = { state: S, files: N, clear: N, empty: N, unknown: N, errors: N, count: N, backups: [{ id: S, clear: N, empty: N, unknown: N }] };
const UNLOCK = { done: B, ok: B, error: S };
const RESTORE = { done: B, ok: B, id: S, files: N, keptBoth: N, replaced: N, skipped: N, errors: N, emptyKey: N, links: N, recover: B, folder: S, unprotected: [S], linksFile: S,
  error: S, count: N, index: N, current: S, failedCount: N, failed: [{ rel: S, error: S }], job: S, dest: S };
const DEST = { id: S, state: S, why: S, available: 'boolean|null', checking: B, free: N, total: N, encrypted: B, locked: B, unreadable: B, sameDisk: B, restoreOnly: B, next: N, lastOk: N, seen: N, made: N, late: B,
  count: N, oldest: N, progress: { or: PROGRESS }, stopping: B, places: [{ n: N, state: S, why: S, copied: N, error: S }], last: { ...LAST, machinesStarted: [S], missing: [S] }, unlock: { or: UNLOCK }, check: { or: CHECK } };
const WAYS = { id: S, n: N, mode: S, ways: [{ kind: S, pin: B }] };          // what a disk's set says before it is opened
const STATUS = {   // today's fields (tests/backup_sched_test.c asks lord-server's own status for them)…
  state: S, battery: B, userPause: B, dest: S, destAvailable: 'boolean|null', destFree: N, destTotal: N, checking: B, reads: N, choice: { pending: B, done: B, ok: B, error: S }, next: N, lastOk: N,
  progress: PROGRESS, last: LAST, restore: RESTORE, check: CHECK, encryption: B, encryptionUnreadable: B, destEncrypted: B, encrypted: B, locked: B, unlock: UNLOCK,
  // … the encryption's (docs/BACKUP-KEYS.md 4 and 6) …
  keySets: [{ id: S, sha: S, n: N, mode: S, made: N, mine: B, open: N, ways: [{ kind: S, id: S, pin: B, name: S, added: N }] }], fromTerminal: N, look: { or: { busy: B, list: [{ path: S, folder: S, name: S, count: N, last: N, encrypted: B, keys: WAYS }] } },
  // … and the new ones
  rev: N, off: B, settings: S, now: [{ kind: S, job: S, dest: S, silent: B }], choices: [{ job: S, path: S, source: B, pending: B, ok: B, error: S }],
  found: [{ dest: S, folder: S, name: S, count: N, last: N, encrypted: B }], jobs: [{ id: S, dests: [DEST] }] };
const STATES = ['idle', 'waiting', 'running', 'paused', 'nodest', 'locked', 'unlocking', 'restoring', 'deleting', 'failed', 'refused', 'nosource'];
const OLD_STATES = ['idle', 'running', 'paused', 'nodest', 'restoring', 'deleting', 'locked', 'unlocking', 'nosource'];
const WORKS = { backup: ['running', 'paused'], restore: ['restoring'], delete: ['deleting'] };
const ID = /^[0-9a-f]{8}$/, AT = /^([01]\d|2[0-3]):[0-5]\d$/;
const FOLDER = /^[A-Za-z0-9_-]+(~[0-9a-f]{8})?$/;
const rel = (p) => p === '' || (!p.startsWith('/') && p.split('/').every((x) => x && x !== '.' && x !== '..'));
// a folder of another disk (17.1), and where it is in the backup
const outside = (p) => kind(p) === 'object' && Number.isInteger(p.n) && p.n >= 1000000 && kind(p.path) === 'string' && p.path.startsWith('/') &&
  Object.keys(p).every((k) => ['n', 'path', 'file', 'empty'].includes(k)) && [p.file, p.empty].every((v) => v === undefined || v === true);
const at = (p) => (typeof p === 'string' ? p : `.lordos-places/${p.n}`);
const under = (p, q) => q === '' || p === q || p.startsWith(`${q}/`);

const seen = { state: new Set(), settings: new Set(), kind: new Set(), why: new Set() };
const some = {};
for (const [name, c] of Object.entries(cases)) {
  const { config, status: st } = c;
  check(`${name}: about, config, status`, Object.keys(c).join() === 'about,config,status' && kind(c.about) === 'string');

  // the settings (16.2): what config({ jobs: true }) gives
  shape(`${name}.config`, { ...config, jobs: [] }, { version: N, rev: N, pauseOnBattery: B, off: B, jobs: [N] });
  const dests = new Map(), waits = new Set(), ids = [];
  check(`${name}: 1 to 16 jobs, the first one first`, config.jobs.length >= 1 && config.jobs.length <= 16 && config.jobs[0].id === '00000000');
  for (const j of config.jobs) {
    const { pending: srcs, ...job } = j;                        // the sources being checked, only when there are
    shape(`${name}.config.${j.id}`, { ...job, dests: [] }, { id: S, name: S, icon: S, sources: [(j.sources.some(outside) ? 'string|object' : S)], exclude: [S], dests: [N] });
    check(`${name}.${j.id}: pending sources`, srcs === undefined || (srcs.length > 0 && srcs.every((p) => rel(p) && !j.sources.includes(p))));
    for (const p of srcs || []) waits.add(`${j.id} true ${p}`);
    check(`${name}.${j.id}: icon`, ['home', 'code', 'pictures', 'folder'].includes(j.icon));
    check(`${name}.${j.id}: name`, [...j.name].length <= 64 && (j.name || j.id === '00000000'));
    check(`${name}.${j.id}: sources and exclude`, j.sources.length > 0 && j.sources.every((p) => (typeof p === 'string' ? rel(p) : outside(p))) && j.exclude.every(rel));
    check(`${name}.${j.id}: no place twice`, new Set(j.dests.map((d) => d.path)).size === j.dests.length && j.dests.length <= 8);
    ids.push(j.id);
    for (const d of j.dests) {
      const { pending, folder, ...rest } = d;          // folder: only when it goes on with other backups (16.3)
      check(`${name}.${d.id}: folder`, folder === undefined || FOLDER.test(folder));
      if (folder) some.folder = true;
      shape(`${name}.config.${d.id}`, rest, { id: S, path: S, include: { or: [S] }, interval: S, at: 'string|null', encrypt: B });
      check(`${name}.${d.id}: pending is only there when it is`, !('pending' in d) || pending === true);
      check(`${name}.${d.id}: path, interval, at`, d.path.startsWith('/') && ['hourly', 'daily', 'weekly', 'manual'].includes(d.interval) &&
        (d.at === null || (AT.test(d.at) && ['daily', 'weekly'].includes(d.interval))));
      check(`${name}.${d.id}: include under a source`, d.include === null || d.include.every((p) => rel(p) && j.sources.some((s) => under(p, at(s)))));
      if (d.include && !d.include.length) {      // what a refused source left (16.5): nothing is copied there
        some.left = true;
        check(`${name}.${d.id}: nothing of it is marked, and nothing is copied`, st.jobs.flatMap((x) => x.dests).some((x) => x.id === d.id && x.last.error === 'backup.sourceMissing' && !x.count));
      }
      ids.push(d.id);
      dests.set(d.id, j.id);
      if (pending) waits.add(`${j.id} false ${d.path}`);
    }
  }
  check(`${name}: ids, each once`, ids.every((x) => ID.test(x)) && new Set(ids).size === ids.length);

  // the status
  shape(name, st, STATUS);
  check(`${name}: at most 256 KB`, Buffer.byteLength(JSON.stringify(st)) <= 256 * 1024);
  check(`${name}: rev and off are the settings'`, st.rev === config.rev && st.off === config.off);
  check(`${name}: an old state`, OLD_STATES.includes(st.state), st.state);
  seen.settings.add(st.settings);
  check(`${name}: the same jobs and destinations, without the pending ones`,
    JSON.stringify(st.jobs.map((j) => [j.id, j.dests.map((d) => d.id)])) === JSON.stringify(config.jobs.map((j) => [j.id, j.dests.filter((d) => !d.pending).map((d) => d.id)])));
  const first = st.jobs[0].dests[0];
  if (first) check(`${name}: today's fields are about the first destination`, st.destAvailable === first.available && st.next === first.next && st.lastOk === first.lastOk && st.locked === first.locked &&
    st.dest === config.jobs[0].dests[0].path);
  else check(`${name}: without a destination it is idle, and none is named`, st.state === 'idle' && st.dest === '' && st.destAvailable === false && st.next === 0);
  for (const l of [st.last, ...st.jobs.flatMap((j) => j.dests.map((d) => d.last))]) check(`${name}: before any backup, ok is 1 and says nothing`, l.when > 0 || (l.ok === 1 && !l.error));
  check(`${name}: at most three at once, never two on one destination`, st.now.length <= 3 && new Set(st.now.map((n) => n.dest)).size === st.now.length);
  const working = new Map(st.now.map((n) => [n.dest, n]));
  for (const n of st.now) { seen.kind.add(n.kind); check(`${name}: now is a destination there is`, dests.get(n.dest) === n.job); if (n.silent) some.silent = true; }
  for (const j of st.jobs) for (const d of j.dests) {
    const w = working.get(d.id);
    check(`${name}.${d.id}: state`, STATES.includes(d.state), d.state);
    seen.state.add(d.state);
    if (d.why) seen.why.add(d.state);
    for (const p of d.places) {
      const src = config.jobs.find((c) => c.id === j.id).sources.find((x) => x.n === p.n);
      some[`place ${p.state}`] = true;
      check(`${name}.${d.id}: ${p.n} is of the job, and copied or it says why`, !!src && (p.state === 'copied') === !p.why && ['', 'away', 'lost', 'empty', 'refused'].includes(p.why) && (!p.error || p.error in errors));
    }
    if (d.places.some((p) => p.state !== 'copied') && d.last.ok === 1) check(`${name}.${d.id}: the last whole one is an earlier one`, d.lastOk < d.last.when);
    if (d.last.machinesStarted.length) some.started = true;
    if (w) check(`${name}.${d.id}: ${w.kind}`, WORKS[w.kind] && WORKS[w.kind].includes(d.state), d.state);
    else check(`${name}.${d.id}: ${d.state} without being in now`, !['running', 'restoring', 'deleting'].includes(d.state));
    check(`${name}.${d.id}: progress only when it copies`, (d.progress !== null) === (!!w && w.kind === 'backup'));
    check(`${name}.${d.id}: refused says why`, d.state !== 'refused' || !!d.why);
    check(`${name}.${d.id}: not known yet, and being looked at`, d.available !== null || d.checking);
    for (const [k, v] of Object.entries({ late: d.late, sameDisk: d.sameDisk, checking: d.checking, missing: d.last.missing.length, safes: d.last.safesOpen.length, check: d.check,
      wrongPass: d.unlock && d.unlock.error, unknown: !d.last.when })) if (v) some[k] = true;
    for (const e of [d.state === 'refused' ? d.why : '', d.last.error, d.unlock ? d.unlock.error : '']) if (e) check(`${name}.${d.id}: ${e} has its text`, e in errors);
  }
  for (const x of st.choices) {
    some[`${x.source ? 'source' : 'dest'} ${x.pending ? 'pending' : x.ok ? 'taken' : 'refused'}`] = true;
    check(`${name}: ${x.path}: being checked and in the settings go together`, x.pending === waits.delete(`${x.job} ${x.source} ${x.path}`));
    check(`${name}: ${x.path}: an error when it was refused, and only then`, !!x.error === (!x.pending && !x.ok) && (!x.error || x.error in errors), x.error);
  }
  for (const f of st.found) {
    some.found = true;
    check(`${name}: ${f.folder}: other backups are on a destination's disk, and nobody's here`, dests.has(f.dest) && FOLDER.test(f.folder) && f.count > 0 &&
      !config.jobs.some((j) => j.dests.some((d) => d.folder === f.folder)));
  }
  check(`${name}: what is pending in the settings is in choices`, waits.size === 0, [...waits].join());
  if (st.restore.job) check(`${name}: the restore's destination`, dests.get(st.restore.dest) === st.restore.job);
  for (const f of st.restore.failed) check(`${name}: ${f.error} has its text`, f.error in errors);

  // today's item in the bar goes on with a status that has more in it
  const it = backupItemState({ menuBar: { backup: true } }, st), m = backupMenu(st);
  check(`${name}: today's item reads it`, it.shown && ['idle', 'running', 'paused', 'busy', 'error'].includes(it.mode) && m.lines.length > 0 && m.lines.every((l) => l.key.startsWith('backup.')));
}

const all = (what, set, want) => check(`every ${what} is there`, want.every((x) => set.has(x)) && set.size === want.length, `${[...set].sort()} / ${want}`);
all('state', seen.state, STATES);
all('settings', seen.settings, ['ok', 'damaged', 'newer']);
all('kind of work', seen.kind, ['backup', 'restore', 'delete']);
all('state with a reason', seen.why, ['paused', 'refused']);
for (const k of ['silent', 'late', 'sameDisk', 'checking', 'missing', 'safes', 'check', 'wrongPass', 'unknown', 'dest pending', 'dest refused', 'source pending', 'source refused', 'left', 'found', 'folder', 'place copied', 'place kept', 'place left', 'started']) check(`one with ${k}`, some[k]);
check('several at once', Object.values(cases).some((c) => c.status.now.length === 3));
check('one off', Object.values(cases).some((c) => c.config.off));

// the codes of 16.5
for (const k of ['changedMeanwhile', 'noSuchJob', 'sourceOutside', 'sourceMissing', 'destTwice', 'tooManyJobs', 'badName', 'allExcluded', 'folderIsLink', 'folderGone', 'folderInUse', 'destBusy', 'encAsked', 'sourceChanged']) check(`backup.${k} has its text`, `backup.${k}` in errors);

console.log(`backup-fixture-test: ${ok} checks${process.exitCode ? ', FAILED' : ', ok'}`);
