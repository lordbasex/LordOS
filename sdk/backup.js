// backup.js — Backups (lord.backup, see server/src/backup and docs/SYSTEM.md).
//
//   const st = useBackup()            live status: { state, progress, last, next, dest, … }
//                                     last.machinesBusy / machinesBusyNames: machines that were running, whose disks in that
//                                     backup are the previous one's; last.machinesLeftOut: machines with "backup": false
//                                     last.safesOpen: [{ name, copied }] safes that were open, so not copied: when the copy that
//                                     backup has of them was made (seconds), 0 when there is none
//                                     The status is answered from memory, at once. Until the disk has said something
//                                     destAvailable is null and checking true (never "not connected" by then): a sleeping
//                                     or busy disk can take many seconds. reads: goes up when list() or an ls() asked
//                                     for has news
//                                     check { state: none|running|done, files, clear, empty, unknown, errors, count, backups:
//                                     [{ id, clear, empty, unknown }] }: files of encrypted backups that aren't encrypted as they
//                                     should be (docs/SYSTEM.md)
//                                     restore.emptyKey: files NOT restored because they weren't protected in the encrypted backup
//                                     (unprotected: the first 16), restore.links: links not restored, listed in the text file restore.linksFile
//   backup.config() / backup.configure({ dest, interval, pauseOnBattery, exclude })
//                                     a new dest is checked meanwhile: status.choice { pending, done, ok, error }
//   backup.runNow() / pause(on) / cancel()
//   backup.list() → [{ id, time }] ([] while status.checking)
//   backup.ls(id, rel) → [{ name, dir, link, size, mtime }], or null while it is being read: again when status.reads changes
//   backup.restore(id, rel, { replace, suffix })   ('' = everything; result in status.restore); rel may be a list of up
//                                     to 64 files and folders (#231): status.restore.index/count/current while it runs,
//                                     .failed [{ rel, error }] after
//   backup.restore(id, rel, { recover: true })      only after the person says yes: those files, into a new folder of their own
//                                     (restore.folder), never to their places
//   backup.unlock(pass, create) / backup.lock()     encrypted backups (result in status.unlock)
//   backup.unlockSecret(handle, repeat, create)     the same, the passphrase read natively from secret fields
//
// Several jobs (docs/BACKUP-JOBS.md 16.5): `at` says which one, { job, dest }, { job } or { all: true }, always the last argument
// (in restore, its options job and dest); without it, the first job's first destination. backup.config({ jobs: true }) → the
// settings of all of them (null: not known yet), and backup.configure of an object with a list of jobs saves them: the new
// places and sources are checked meanwhile, status.choices says how, and what there was stays until they are taken.
// status.jobs[].dests[] has the state of each, status.now what is being done, and status.found the backups that are on those
// disks and that no job here makes: a destination goes on with one with its "folder". The statuses, one by one, are in
// server/tests/fixtures/backup-status-jobs.json.
//
// A lord-server thread at the lowest priority does the copying; the status is pushed
// (__lordBackup), never polled. When a run fails (or succeeds, if the user asked for it) the
// user is notified with notify(), even with the app closed: once for each destination and cause, not at each try
// (backupjobsmodel.js noticeStep).
import { createStore, useStore } from './store.js';
import { notify, warnPerson } from './notify.js';
import { t, formatDate, formatTime, formatNumber } from './i18n.js';
import { errorText } from './errors.js';
import { formatBytes } from './system.js';
import { wm } from './windows.js';
import { hasJobs, newMemory, noticeStep, askedFor, notAsked, backupView } from './backupjobsmodel.js';

const has = () => typeof lord !== 'undefined' && lord.backup;
const read = () => { try { return has() ? lord.backup.status() : null; } catch (e) { return null; } };
const seconds = () => Date.now() / 1000;

export const backupStatus = createStore(read());
let memory = newMemory(seconds());      // what was told already, and what was asked for with "Copy now"
let restoring = false;

// The settings of all the jobs, for their names: read again when they changed (status.rev), or while they aren't known.
let jobs = null;
function jobSettings(st) {
  if (!hasJobs(st) || !has()) return null;
  const known = jobs && new Set(jobs.jobs.flatMap((j) => [j.id, ...j.dests.map((d) => d.id)]));
  if (!known || jobs.rev !== st.rev || st.jobs.some((j) => !known.has(j.id) || j.dests.some((d) => !known.has(d.id)))) {
    try { const c = lord.backup.config({ jobs: true }); jobs = c && Array.isArray(c.jobs) ? c : null; } catch (e) { jobs = null; }
  }
  return jobs;
}

// What the menu bar item shows now (backupstatus.jsx; backupjobsmodel.js backupView)
export const backupNow = (st = backupStatus.get()) => backupView(st, jobSettings(st), { now: seconds(), lateSince: memory.lateSince });

// "today 13:51", "yesterday 22:00", "tomorrow 03:00", else the date and the time
function dayText(sec) {
  const d = new Date(sec * 1000), day = new Date();
  const time = formatTime(d);
  for (const [key, off] of [['today', 0], ['yesterday', -1], ['tomorrow', 1]]) {
    if (new Date(day.getFullYear(), day.getMonth(), day.getDate() + off).toDateString() === d.toDateString()) return t(`backupbar.${key}`, { time });
  }
  return `${formatDate(d, 'short')} ${time}`;
}
// "today at 05:45", else the short date and the time: one job's own words (apps/backup)
const dayText1 = (sec) => {
  const d = new Date(sec * 1000);
  return d.toDateString() === new Date().toDateString() ? t('backup.todayAt', { time: formatTime(d) }) : `${formatDate(d, 'short')} ${formatTime(d)}`;
};
// A text of backupjobsmodel.js, in words
export function backupSay(x) {
  if (x == null || typeof x !== 'object') return x == null ? '' : String(x);
  if (Array.isArray(x)) return x.map(backupSay).join('\n');
  if (x.key) {
    const vars = {};
    for (const [k, v] of Object.entries(x.vars || {})) vars[k] = typeof v === 'number' ? v : backupSay(v);
    return t(x.key, vars);
  }
  if ('error' in x) return errorText(x.error) || '';
  if ('at' in x) return dayText(x.at);
  if ('day' in x) return dayText1(x.day);
  if ('pct' in x) return formatNumber(x.pct, 0);
  return 'bytes' in x ? formatBytes(x.bytes) : '';
}

const warned = (n, actions) => { try { return warnPerson('backup-opened', { title: backupSay(n.title), body: backupSay(n.body), actions }); } catch (e) { console.log(`backup: ${e}`); return 0; } };
// whether the person was told of everything that has to be told
function changed(prev, st) {
  if (!st) return false;
  const open = [{ id: 'open', label: t('backup.notify.open'), run: () => wm.open('backup') }];
  const shut = [{ id: 'lock', label: t('backup.notify.terminalLock'), run: () => backup.keys.lock() }];
  const step = noticeStep(memory, prev, st, { config: jobSettings(st), now: seconds() });
  const told = !step.notices.some((n) => n.kind === 'opened') || !!warned(step.notices.find((n) => n.kind === 'opened'), shut);
  memory = told ? step.memory : { ...step.memory, fromTerminal: memory.fromTerminal };       // not told: it is said the next time
  for (const n of step.notices) if (n.kind !== 'opened') notify({ app: 'backup', title: backupSay(n.title), body: backupSay(n.body), actions: open, ...(n.sound === false ? { sound: false } : null) });
  if (restoring && st.restore && st.restore.done && !(prev && prev.restore && prev.restore.done)) {
    restoring = false;
    notify({ app: 'backup', title: t(st.restore.ok ? 'backup.notify.restoredTitle' : 'backup.notify.restoreFailTitle'),
      body: t('backup.notify.restoredBody', { count: st.restore.files, both: st.restore.keptBoth }), actions: open, sound: false });
  }
  return told;
}

globalThis.__lordBackup = (st) => {
  const prev = backupStatus.get();
  // first what is remembered (since when a backup is late), then the item draws it
  let told = false;
  try { told = changed(prev, st); } catch (e) { console.log(`backup: ${e}`); }
  backupStatus.set(st);
  return told;                  // lord-server shuts what a terminal opened when nobody could be told (backup/bkopen.h)
};

export const backup = {
  available: () => !!has(),
  status: read,
  config: (opts) => (has() ? lord.backup.config(opts) : null),
  configure: (c) => lord.backup.configure(c),
  runNow: (at) => {
    const was = memory;
    memory = askedFor(memory, backupStatus.get(), at);
    try { return lord.backup.runNow(at); } catch (e) { memory = was; throw e; }
  },
  pause: (on, at) => lord.backup.pause(!!on, at),
  cancel: (at) => { memory = notAsked(memory, backupStatus.get(), at); return lord.backup.cancel(at); },
  list: (at) => (has() ? lord.backup.list(at) || [] : []),
  ls: (id, rel = '', at = undefined) => lord.backup.ls(id, rel, at),
  path: (id, at) => lord.backup.path(id, at),
  restore: (id, rel, opts = {}) => {
    restoring = true;
    return lord.backup.restore(id, rel, { suffix: t('backup.restoredSuffix'), ...opts });
  },
  remove: (id, at) => lord.backup.remove(id, at),
  // encryption (Monocypher): the passphrase becomes the key in the backup thread; kept only in memory
  unlock: (pass, create = false, at = undefined) => lord.backup.unlock(String(pass), !!create, at),
  // the passphrase typed into secret fields (PasswordField, docs/TEXT-INPUT-SECRET.md): lord-server reads it from the
  // field's buffer, never from JavaScript. handle: the field's (pass.take()); repeat: the second field's when it is
  // typed twice (compared natively), else 0. false: the two differ
  unlockSecret: (handle, repeat = 0, create = false, at = undefined) => lord.backup.unlockSecret(handle, repeat, !!create, at),
  lock: (at) => lord.backup.lock(at),
  // How encrypted backups of the new kind are opened (docs/BACKUP-KEYS.md; apps/backup/keys.jsx): status.keySets says what there is. Everything typed goes as a
  // secret field's handle, and what opens the backups is never here. ask({ what: 'make' | 'open' | 'join' | 'change', change, mode, proof, set, job, dest, way,
  // withKey, keyName, out, seen, replaced }, { password, repeat, pin, proofPassword, proofPin, proofRecovery }) → its number, or throws. out: the security keys that are left out,
  // that were lost or stolen, by their ids and with commas; the others go on without being here. way: the id of the one that is taken off. seen: the set's `sha`: when it is another by now nothing is made.
  // replaced: true, joining: the person said yes to a way of opening that this computer had replaced (the answer 'replaced', and the destination's `replaced`).
  // A destination with keys has others, newer (made by a newer LordOS), older, damaged ([{ id, readable }]: is there something of it that can still be restored?) and later: BACKUP-KEYS.md 9.
  // op() → { id, st, left, way, code, recovery, set, where, later } |
  // null: read it at each status. recovery is there only while a new recovery key is shown: nothing is saved until noted(id)
  keys: {
    available: () => typeof lord !== 'undefined' && !!lord.backup?.keysAsk,
    ask: (q, fields = {}) => lord.backup.keysAsk(q, fields),
    op: () => { try { return lord.backup.keysOp() || null; } catch (e) { return null; } },
    // the backups on these disks, for a computer that has no job for them: the answer is status.look { busy, list: [{ path, folder, name, count, last, encrypted, keys: { id, n, mode, ways } | absent }] }
    look: (paths) => lord.backup.keysLook(paths),
    noted: (id) => lord.backup.keysNoted(id),
    cancel: (id) => lord.backup.keysCancel(id),
    lock: () => lord.backup.keysLock(),
  },
};

export const useBackup = () => useStore(backupStatus);
