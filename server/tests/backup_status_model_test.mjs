// Backups' item in the bar (sdk/backupstatusmodel.js, 0.8.10): when it shows, what its glyph does (idle, running,
// paused, error) and what its menu says. node server/tests/backup_status_model_test.mjs
import { backupItemState, backupMenu, phaseOf, wasStopped, spinAngle, pulseOpacity, motionOf, FRAME_MS } from '../../sdk/backupstatusmodel.js';
import { MENUBAR_DEFAULTS, menuBarPrefs, menuBarPatch } from '../../sdk/menubarmodel.js';

let ok = 0;
const eq = (name, a, b) => { if (JSON.stringify(a) !== JSON.stringify(b)) { console.log(`FAIL ${name}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`); process.exitCode = 1; } else ok++; };

const on = { menuBar: { backup: true } };
const idle = { state: 'idle', dest: '/media/u/Disk', destAvailable: true, lastOk: 1700000000, next: 1700003600,
  progress: { files: 0, totalFiles: 0, bytes: 0, totalBytes: 0 }, last: { when: 1700000000, ok: 1, error: null } };
const running = { ...idle, state: 'running', progress: { files: 10, totalFiles: 40, bytes: 420, totalBytes: 1000 } };

// off by default; settings from before it (no menuBar, no key) need no migration
eq('default off', MENUBAR_DEFAULTS.backup, false);
eq('old settings: off', menuBarPrefs({}).backup, false);
eq('old settings: hidden', backupItemState({}, idle).shown, false);
eq('a non-boolean is off', backupItemState({ menuBar: { backup: 'yes' } }, idle).shown, false);
eq('patch writes menuBar.backup', menuBarPatch({ menuBar: { clipboard: true } }, 'backup', true), { menuBar: { clipboard: true, backup: true } });
eq('turned on: shown', backupItemState(on, idle).shown, true);
eq('the Backups app removed: hidden', backupItemState(on, idle, false).shown, false);
eq('no backup engine (status null): hidden', backupItemState(on, null).shown, false);

// idle: still, no badge
eq('idle', backupItemState(on, idle), { shown: true, mode: 'idle', badge: false, motion: false, pct: null });
eq('idle: no timer', motionOf('idle', false), null);
eq('no destination yet is idle, not an error', backupItemState(on, { ...idle, dest: '', destAvailable: false, state: 'nodest' }).mode, 'idle');

// running: the arrow turns, percentage from the bytes
eq('running', backupItemState(on, running), { shown: true, mode: 'running', badge: false, motion: true, pct: 42 });
eq('running: spin', motionOf('running', false), 'spin');
eq('running with Reduce motion: pulse', motionOf('running', true), 'pulse');
eq('size not known yet: no percentage', backupItemState(on, { ...running, progress: { bytes: 0, totalBytes: 0 } }).pct, null);
eq('percentage stays in 0–100', backupItemState(on, { ...running, progress: { bytes: 5000, totalBytes: 1000 } }).pct, 100);
eq('a failed last backup shows no badge while a new one runs', backupItemState(on, { ...running, last: { when: 1700000000, ok: 0 } }).badge, false);
eq('paused: still, no badge', backupItemState(on, { ...running, state: 'paused' }), { shown: true, mode: 'paused', badge: false, motion: false, pct: null });
eq('paused: no timer', motionOf('paused', false), null);
eq('restoring: busy, still', backupItemState(on, { ...idle, state: 'restoring' }).mode, 'busy');

// error: the badge
eq('last backup failed', backupItemState(on, { ...idle, last: { when: 1700000000, ok: 0, error: 'backup.destFull' } }), { shown: true, mode: 'error', badge: true, motion: false, pct: null });
eq('disk not connected', backupItemState(on, { ...idle, destAvailable: false }).badge, true);
eq('nodest with a destination set', backupItemState(on, { ...idle, state: 'nodest' }).badge, true);
eq('locked encrypted backups', backupItemState(on, { ...idle, state: 'locked' }).badge, true);
// right after signing in lord-server knows nothing yet: last.when 0, and ok is 0 too
eq('nothing known yet is not a failure', backupItemState(on, { ...idle, last: { when: 0, ok: 0, error: '' } }), { shown: true, mode: 'idle', badge: false, motion: false, pct: null });
eq('menu: nothing known yet is not a failure', backupMenu({ ...idle, last: { when: 0, ok: 0, error: '' } }).lines.map((l) => l.key), ['backup.lastOk', 'backup.next']);
eq('error: no timer', motionOf('error', false), null);

// the menu
eq('menu idle', backupMenu(idle), { lines: [{ key: 'backup.lastOk', when: 1700000000 }, { key: 'backup.next', when: 1700003600 }], action: { kind: 'now', disabled: false } });
eq('menu never backed up', backupMenu({ ...idle, lastOk: 0 }).lines[0], { key: 'backup.never' });
eq('menu running', backupMenu(running), { lines: [{ key: 'backup.item.backingUpPct', vars: { pct: 42 } }], action: { kind: 'stop', disabled: false } });
eq('menu running, size unknown', backupMenu({ ...running, progress: {} }).lines[0], { key: 'backup.item.backingUp' });
// what isn't copying: said, without a percentage, and still turning; then Stop
for (const [phase, key] of [['start', 'backup.checking'], ['count', 'backup.card.counting'], ['clean', 'backup.card.cleaning'], ['save', 'backup.card.saving']]) {
  const st = { ...running, progress: { ...running.progress, phase } };
  eq(`${phase}: turning, no percentage`, backupItemState(on, st), { shown: true, mode: 'running', badge: false, motion: true, pct: null });
  eq(`${phase}: said`, backupMenu(st), { lines: [{ key }], action: { kind: 'stop', disabled: false } });
}
eq('copy: the percentage', backupMenu({ ...running, progress: { ...running.progress, phase: 'copy' } }).lines[0].vars, { pct: 42 });
for (const state of ['running', 'paused']) for (const phase of ['start', 'count', 'copy', 'clean', 'save']) {
  const st = { ...running, state, progress: { ...running.progress, phase, stopping: true } };
  eq(`stopping in ${phase}: still, at once`, backupItemState(on, st), { shown: true, mode: 'busy', badge: false, motion: false, pct: null });
  eq(`stopping in ${phase}: said, and why`, backupMenu(st), { lines: [{ key: 'backup.card.stopping' }, ...(phase === 'save' ? [{ key: 'backup.card.stoppingSave' }] : [])], action: { kind: 'stop', disabled: true } });
}
eq('a backup being deleted stops too', phaseOf({ state: 'deleting', stopping: true }), 'stopping');
eq('nothing is stopping when nothing goes on', phaseOf({ state: 'idle', stopping: true }), null);
{ const st = { ...idle, lastOk: 1700000000, last: { when: 1700005000, ok: -1 }, next: 1700009000 }, m = backupMenu(st);
  eq('stopped: said, with the last good one and the next', m.lines.map((l) => l.key), ['backup.state.stopped', 'backup.lastOk', 'backup.next']);
  eq('stopped: Back Up Now', m.action, { kind: 'now', disabled: false });
  eq('stopped: no badge', backupItemState(on, st).badge, false);
  eq('a good one after it', wasStopped({ ...st, lastOk: 1700006000 }), false); }
eq('menu paused on battery', backupMenu({ ...running, state: 'paused', battery: true }), { lines: [{ key: 'backup.pausedBattery' }], action: { kind: 'stop', disabled: false } });
eq('menu failed', backupMenu({ ...idle, last: { when: 1700000000, ok: 0 } }).lines.map((l) => l.key), ['backup.item.failed', 'backup.lastOk', 'backup.next']);
eq('menu disk missing: no Next, Back Up Now off', backupMenu({ ...idle, destAvailable: false }), { lines: [{ key: 'backup.destMissing' }, { key: 'backup.lastOk', when: 1700000000 }], action: { kind: 'now', disabled: true } });
// a disk that hasn't answered yet (status.checking): never "not connected", and no "no backups yet"
const asking = { ...idle, destAvailable: null, checking: true, lastOk: 0, next: 0 };
eq('checking: no badge', backupItemState(on, asking), { shown: true, mode: 'idle', badge: false, motion: false, pct: null });
eq('menu checking', backupMenu(asking), { lines: [{ key: 'backup.checking' }], action: { kind: 'now', disabled: false } });
eq('checking again a disk that was missing', backupItemState(on, { ...idle, state: 'nodest', destAvailable: false, checking: true }).badge, false);
eq('menu checking, with a last backup', backupMenu({ ...asking, lastOk: 1700000000 }).lines.map((l) => l.key), ['backup.checking', 'backup.lastOk']);
eq('menu no destination', backupMenu({ ...idle, dest: '', state: 'nodest', lastOk: 0, next: 0 }), { lines: [{ key: 'backup.item.noDest' }], action: { kind: 'now', disabled: true } });
eq('menu locked', backupMenu({ ...idle, state: 'locked' }).lines[0].key, 'backup.item.locked');
eq('menu locked: Back Up Now off', backupMenu({ ...idle, state: 'locked' }).action.disabled, true);
eq('menu restoring: Back Up Now off', backupMenu({ ...idle, state: 'restoring' }).action, { kind: 'now', disabled: true });
eq('menu without status', backupMenu(null).action.disabled, true);

// the arrow's motion
eq('angle at 0', spinAngle(0), 0);
eq('a quarter turn backwards', spinAngle(400, 1600), -90);
eq('a whole turn wraps', spinAngle(1600, 1600), 0);
eq('negative time stays in range', spinAngle(-400, 1600), -270);
eq('pulse starts full', pulseOpacity(0), 1);
eq('pulse is dimmest halfway', pulseOpacity(1200, 2400), 0.4);
const ps = Array.from({ length: 50 }, (_, i) => pulseOpacity(i * 97));
eq('pulse stays in 0.4–1', ps.every((x) => x >= 0.4 && x <= 1), true);
eq('frame rates', [FRAME_MS.spin, FRAME_MS.pulse], [50, 125]);
console.log(`backup-status-model-test: ${ok} ok`);
