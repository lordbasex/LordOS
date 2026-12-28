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
// Several jobs (docs/BACKUP-JOBS.md 16.5): `at` says which one, { job, dest }, { job } or { all: true }, always the last argument;
// in restore, its options job and dest. backup.config({ jobs: true }) → the settings of all of them (null: not known yet), and
// backup.configure of an object with a list of jobs saves them. Not written yet in lord-server, which refuses any `at`
// (backup.notRunning): server/tests/fixtures/backup-status-jobs.json has what they will be.
//
// A lord-server thread at the lowest priority does the copying; the status is pushed
// (__lordBackup), never polled. When a run fails (or succeeds, if the user asked for it) the
// user is notified with notify(), even with the app closed.
import { createStore, useStore } from './store.js';
import { notify } from './notify.js';
import { t } from './i18n.js';
import { errorText } from './errors.js';
import { formatBytes } from './system.js';
import { wm } from './windows.js';

const has = () => typeof lord !== 'undefined' && lord.backup;
const read = () => { try { return has() ? lord.backup.status() : null; } catch (e) { return null; } };

export const backupStatus = createStore(read());
let asked = false;            // "Back Up Now": also notify on success
let restoring = false;
let wrongNoticed = false;
let lockedNoticed = false;    // "unlock your backups": once per session

function changed(prev, st) {
  if (!prev || !st) return;
  const open = [{ id: 'open', label: t('backup.notify.open'), run: () => wm.open('backup') }];
  if (st.last.when && st.last.when !== prev.last.when) {
    if (st.last.ok === 1 && asked) {
      notify({ app: 'backup', title: t('backup.notify.doneTitle'),
        body: t('backup.notify.doneBody', { count: st.last.files, size: formatBytes(st.last.bytes) }), actions: open, sound: false });
    } else if (st.last.ok === 0) {
      notify({ app: 'backup', title: t('backup.notify.failTitle'), body: errorText(st.last.error) || '', actions: open });
    }
    asked = false;
  }
  if (st.state === 'locked' && prev.state !== 'locked' && !lockedNoticed) {
    lockedNoticed = true;
    notify({ app: 'backup', title: t('backup.notify.lockedTitle'), body: t('backup.notify.lockedBody'), actions: open });
  }
  // encrypted backups that an earlier version left readable by others: once per session, when the check ends
  if (st.check && st.check.state === 'done' && st.check.clear + st.check.empty > 0 && !(prev.check && prev.check.state === 'done') && !wrongNoticed) {
    wrongNoticed = true;
    notify({ app: 'backup', title: t('backup.check.title'), body: t('backup.check.what'), actions: open });
  }
  if (restoring && st.restore.done && !prev.restore.done) {
    restoring = false;
    notify({ app: 'backup', title: t(st.restore.ok ? 'backup.notify.restoredTitle' : 'backup.notify.restoreFailTitle'),
      body: t('backup.notify.restoredBody', { count: st.restore.files, both: st.restore.keptBoth }), actions: open, sound: false });
  }
}

globalThis.__lordBackup = (st) => {
  const prev = backupStatus.get();
  backupStatus.set(st);
  try { changed(prev, st); } catch (e) { console.log(`backup: ${e}`); }
};

export const backup = {
  available: () => !!has(),
  status: read,
  config: (opts) => (has() ? lord.backup.config(opts) : null),
  configure: (c) => lord.backup.configure(c),
  runNow: (at) => { asked = true; return lord.backup.runNow(at); },
  pause: (on, at) => lord.backup.pause(!!on, at),
  cancel: (at) => lord.backup.cancel(at),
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
};

export const useBackup = () => useStore(backupStatus);
