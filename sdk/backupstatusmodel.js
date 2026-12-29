// backupstatusmodel.js — the Backups item in the bar (sdk/backupstatus.jsx), with no screen: whether it shows, what the
// glyph does (still, its arrow turning, a slow pulse with Reduce motion, a warning badge) and what its menu says. It reads
// the status Backups already pushes (lord.backup, sdk/backup.js) and the person's settings. Tested by
// server/tests/backup_status_model_test.mjs. This is the item of one job with one destination; with more, what it says is in
// backupjobsmodel.js (backupView, which gives this one when there is only one).
//
//   backupItemState(settings, status, appThere)   { shown, mode: 'idle'|'running'|'paused'|'busy'|'error', badge, motion, pct }
//   isCopying(status or destination)             its percentage means something: not while it counts, cleans or saves
//   phaseOf(status or destination)               what a backup is doing besides copying: 'checking' (its disk, before it begins),
//                                                'counting', 'cleaning', 'saving', or 'stopping' once Stop was pressed; else null
//   backupMenu(status)                            { lines: [{ key, vars, when? }], action: { kind: 'now'|'stop', disabled } }
//   spinAngle(ms, period)                         the arrow's angle (degrees) at ms; it turns backwards, as time does in Backups
//   pulseOpacity(ms, period)                      the arrow's opacity with Reduce motion: a slow breath between 0.4 and 1
//   motionOf(mode, reduce)                        'spin' | 'pulse' | null: what the arrow does (null: no timer at all)
//
// The item is OFF until the person turns it on (Backups → Settings → Show in the menu bar, or Settings → Desktop & Dock →
// Menu Bar): settings.menuBar.backup, false when missing, so a settings.json written before it needs no migration.

// The disk that was chosen is not there. Not while it is being asked (status.checking, destAvailable null): a slow disk may
// take many seconds to answer, and "not connected" would be false.
const isMissing = (st) => !!st.dest && !st.checking && (st.state === 'nodest' || st.destAvailable === false);

// The last backup failed. last.when 0: nothing is known yet (lord-server has just started), and last.ok, which is 0 then too,
// says nothing.
const lastFailed = (st) => !!st.last && st.last.ok === 0 && num(st.last.when) > 0;

const num = (v) => (typeof v === 'number' && Number.isFinite(v) ? v : 0);

// A backup isn't only copying: before, it looks at the disk and counts, and after it, the disk saves and what is old is deleted.
// Each of them may take minutes on a slow or busy disk, and none has a percentage. An older lord-server doesn't say it (null).
const PHASES = { start: 'checking', count: 'counting', clean: 'cleaning', save: 'saving' };
export function phaseOf(x) {
  const p = (x && x.progress) || {};
  if (!x || !['running', 'paused', 'deleting'].includes(x.state)) return null;
  if (x.stopping || p.stopping) return 'stopping';
  return x.state === 'running' ? PHASES[p.phase] || null : null;
}
// Whether it is copying, so that how much of it is done means something (also while it is paused)
export const isCopying = (x) => !PHASES[((x && x.progress) || {}).phase];
// The person stopped the last one, and there has been no good one since
export const wasStopped = (x) => !!x && !!x.last && x.last.ok === -1 && num(x.last.when) > num(x.lastOk);

// Folders of other disks that the last backup didn't copy (docs/BACKUP-JOBS.md 17.4): [{ n, state, why: 'away'|'lost'|'refused'|'empty', copied }].
// x: a destination, or the status, which is the one of its first destination
export const placesLeft = (x) => { const l = (x && x.places) || (x && x.jobs && x.jobs[0] && x.jobs[0].dests && x.jobs[0].dests[0] && x.jobs[0].dests[0].places); return Array.isArray(l) ? l.filter((p) => p && p.why) : []; };
// …or a machine that was turned on while it was copied: the last one isn't told as a whole one
// When the last backup that there is was made, whole or not; 0: it isn't known, or the last try left none. After signing in again `last` says nothing yet
// (when 0), and the disk does (`made`): a folder of another disk that isn't in that one still isn't
export const madeAt = (d) => (!d ? 0 : num(d.last && d.last.when) > 0 ? (d.last.ok === 1 ? num(d.last.when) : 0) : num(d.made));
export const isShort = (x) => placesLeft(x).length > 0 || !!(x && x.last && Array.isArray(x.last.machinesStarted) && x.last.machinesStarted.length);
const isLate = (x) => !!(x && (x.late || (x.jobs && x.jobs[0] && x.jobs[0].dests && x.jobs[0].dests[0] && x.jobs[0].dests[0].late)));
export const asksPlace = (x) => placesLeft(x).some((p) => p.why === 'empty');

// What the glyph shows. mode:
//   running   a backup is copying: the arrow turns (pct: 0–100 once the size is known, else null)
//   paused    a backup waits (the person paused it, or the computer runs on battery): still, no badge
//   busy      Backups restores, deletes a backup, opens encrypted backups or is stopping: still, no badge
//   error     the last backup failed, the chosen disk is not connected, encrypted backups wait for the passphrase, or a
//             folder that had files is empty and Backups asks about it, or it is late because no disk to copy from is there:
//             still, with the badge
//   idle      everything else (no destination chosen yet is idle too: the menu says it)
export function backupItemState(s, st, appThere = true) {
  const bar = s && typeof s.menuBar === 'object' && s.menuBar ? s.menuBar : {};
  const shown = bar.backup === true && !!appThere && !!st && typeof st === 'object';
  const out = { shown, mode: 'idle', badge: false, motion: false, pct: null };
  if (!st || typeof st !== 'object') return out;
  const state = String(st.state || 'idle');
  const phase = phaseOf(st);
  if (phase === 'stopping') { out.mode = 'busy'; return out; }
  if (state === 'running') {
    const p = st.progress || {};
    const total = num(p.totalBytes);
    out.mode = 'running';
    out.motion = true;
    out.pct = !phase && total > 0 ? Math.max(0, Math.min(100, Math.floor((num(p.bytes) * 100) / total))) : null;
    return out;
  }
  if (state === 'paused') { out.mode = 'paused'; return out; }
  if (state === 'restoring' || state === 'deleting' || state === 'unlocking') { out.mode = 'busy'; return out; }
  const failed = lastFailed(st);
  const missing = isMissing(st);
  if (failed || missing || state === 'locked' || asksPlace(st) || (state === 'nosource' && isLate(st))) { out.mode = 'error'; out.badge = true; }
  return out;
}

// The menu's lines (dim, not chosen) and its one action. A line is { key, vars } (an i18n key and its values) and, when
// it names a time, `when` (seconds since 1970) that the screen formats ("today at 05:45") into vars.when.
//   running   "Backing Up… 42 %" · Stop Backing Up
//             "Counting the files…" and the like in the phases that have no percentage
//   stopping  "Stopping…" · Stop Backing Up, off · then "Stopped", and the lines of idle
//   paused    "Paused" (or "Paused: running on battery") · Stop Backing Up
//   idle      "Last backup: today at 05:45" (or "No backups yet") · "Next: …" · Back Up Now
//   error     the reason ("The last backup failed", "The backup disk is not connected", the passphrase line) first
// Back Up Now is there but off while it can't start: no destination, the disk not connected, encrypted backups locked,
// or Backups busy restoring or deleting.
export function backupMenu(st) {
  const lines = [];
  if (!st || typeof st !== 'object') return { lines: [{ key: 'backup.unavailable' }], action: { kind: 'now', disabled: true } };
  const state = String(st.state || 'idle');
  const phase = phaseOf(st);
  if (phase === 'stopping') {
    lines.push({ key: 'backup.card.stopping' });
    if ((st.progress || {}).phase === 'save') lines.push({ key: 'backup.card.saving' });
    return { lines, action: { kind: 'stop', disabled: true } };
  }
  if (state === 'running' || state === 'paused') {
    if (phase) lines.push({ key: phase === 'checking' ? 'backup.checking' : `backup.card.${phase}` });
    else if (state === 'running') {
      const { pct } = backupItemState({ menuBar: { backup: true } }, st);
      lines.push(pct == null ? { key: 'backup.item.backingUp' } : { key: 'backup.item.backingUpPct', vars: { pct } });
    } else lines.push({ key: st.battery ? 'backup.pausedBattery' : 'backup.paused' });
    return { lines, action: { kind: 'stop', disabled: false } };
  }
  const missing = isMissing(st);
  if (state === 'restoring') lines.push({ key: 'backup.restoring' });
  else if (state === 'deleting') lines.push({ key: 'backup.deleting' });
  else if (state === 'unlocking') lines.push({ key: 'backup.encWorking' });
  else if (state === 'locked') lines.push({ key: 'backup.item.locked' });
  else if (!st.dest) lines.push({ key: 'backup.item.noDest' });
  else if (st.checking) lines.push({ key: 'backup.checking' });
  else if (missing) lines.push({ key: 'backup.destMissing' });
  if (state === 'nosource') lines.push({ key: 'backup.state.nosource' });
  else if (asksPlace(st)) lines.push({ key: 'backup.state.asks' });
  else if (isShort(st)) lines.push({ key: 'backup.state.partial' });
  if (lastFailed(st)) lines.push({ key: 'backup.item.failed' });
  else if (state === 'idle' && wasStopped(st)) lines.push({ key: 'backup.state.stopped' });
  const lastOk = num(st.lastOk);
  // no backups yet: only once the disk has said so
  if (st.dest && (lastOk > 0 || !st.checking)) lines.push(lastOk > 0 ? { key: 'backup.lastOk', when: lastOk } : { key: 'backup.never' });
  const next = num(st.next);
  if (st.dest && next > 0 && state === 'idle' && !missing) lines.push({ key: 'backup.next', when: next });
  const canStart = (state === 'idle' || state === 'nosource') && !!st.dest && !missing;
  return { lines, action: { kind: 'now', disabled: !canStart } };
}

// The turning arrow: one turn every `period` ms, backwards (counterclockwise), to 0.1 degree.
export function spinAngle(ms, period = 1600) {
  const p = period > 0 ? period : 1600;
  const a = -((((num(ms) % p) + p) % p) / p) * 360;
  return Math.round(a * 10) / 10 || 0;
}

// Reduce motion: no turning, a slow breath of the arrow instead (0.4 → 1 → 0.4 over `period` ms).
export function pulseOpacity(ms, period = 2400) {
  const p = period > 0 ? period : 2400;
  const x = (((num(ms) % p) + p) % p) / p;
  return Math.round((0.7 + 0.3 * Math.cos(x * 2 * Math.PI)) * 100) / 100;
}

// What the arrow does now: it moves only while a backup copies; idle, paused, busy or failed there is no timer at all.
export const motionOf = (mode, reduce) => (mode === 'running' ? (reduce ? 'pulse' : 'spin') : null);

// How often the arrow is redrawn (ms): 20 frames a second turning, 8 breathing.
export const FRAME_MS = { spin: 50, pulse: 125 };
