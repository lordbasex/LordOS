// android_sys_model_test.mjs — the Android lifecycle's rules (sdk/androidsysmodel.js; LordOS-bridge docs/PHASES.md
// "Android lifecycle", approved 2026-12-07): started on demand, frozen when its last window closes (after a short grace),
// stopped after the idle minutes, kept running for an app allowed in the background, and the menu bar item's state.
//
//   node tests/android_sys_model_test.mjs        (from server/; run_suites.sh runs it when node exists)
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const M = await import(path.join(here, '../../sdk/androidsysmodel.js'));

let n = 0, bad = 0;
const eq = (name, got, want) => {
  n++;
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g !== w) { bad++; console.log(`✗ ${name}: want ${w}, got ${g}`); }
};
const run = (s, evs) => { const acts = []; for (const e of evs) { const r = M.step(s, e); s = r.state; acts.push(r.action); } return { s, acts }; };

// on demand: nothing starts until an app is opened
let r = run(M.initial(), [{ type: 'tick', now: 1e6, idleMinutes: 10 }, { type: 'windows', count: 0, now: 1e6 }, { type: 'tick', now: 2e6 }]);
eq('idle stopped Android does nothing', r.acts, [null, null, null]);
r = run(M.initial(), [{ type: 'open', now: 0 }]);
eq('open starts', r.acts, ['start']);
eq('open: running', r.s.phase, 'running');

// a window, then closed: frozen after the grace, stopped after the idle minutes
const t0 = 1000000;
r = run(M.initial(), [{ type: 'open', now: t0 }, { type: 'sync', running: true, ready: true, now: t0 + 10000 }, { type: 'windows', count: 1, now: t0 + 40000 }, { type: 'windows', count: 0, now: t0 + 60000 },
  { type: 'tick', now: t0 + 60000 + M.FREEZE_GRACE_MS - 1, idleMinutes: 10 }, { type: 'tick', now: t0 + 60000 + M.FREEZE_GRACE_MS, idleMinutes: 10 },
  { type: 'tick', now: t0 + 60000 + 10 * 60000 - 1, idleMinutes: 10 }, { type: 'tick', now: t0 + 60000 + 10 * 60000, idleMinutes: 10 }]);
eq('lifecycle actions', r.acts, ['start', null, null, null, null, 'freeze', null, 'stop']);
eq('stopped at the end', r.s.phase, 'stopped');

// a window closed and opened again within the grace: never frozen
r = run({ phase: 'running', windows: 1, idleSince: 0, readySince: 1 }, [{ type: 'windows', count: 0, now: 100 }, { type: 'windows', count: 1, now: 2000 },
  { type: 'tick', now: 100 + M.FREEZE_GRACE_MS + 10 }]);
eq('reopened in the grace', r.acts, [null, null, null]);

// reopening a frozen Android thaws it; a window that comes back by itself too
r = run({ phase: 'frozen', windows: 0, idleSince: 5 }, [{ type: 'open', now: 10 }]);
eq('open thaws', r.acts, ['thaw']);
r = run({ phase: 'frozen', windows: 0, idleSince: 5 }, [{ type: 'windows', count: 2, now: 10 }]);
eq('a window thaws', r.acts, ['thaw']);

// background exception: never frozen or stopped while some app may run in the background
r = run({ phase: 'running', windows: 0, idleSince: 1 }, [{ type: 'tick', now: 1e9, idleMinutes: 5, background: true }]);
eq('background keeps it', r.acts, [null]);

// the idle minutes: closed choices, default 10
eq('idle default', M.idleMinutesOf(undefined), 10);
eq('idle choice', M.idleMinutesOf(30), 30);
eq('idle junk', M.idleMinutesOf(7), 10);
r = run({ phase: 'frozen', windows: 0, idleSince: 1 }, [{ type: 'tick', now: 5 * 60000 + 1, idleMinutes: 5 }]);
eq('5 minutes', r.acts, ['stop']);

// sync from lord.android.state()
eq('sync frozen', M.step(M.initial(), { type: 'sync', running: true, frozen: true }).state.phase, 'frozen');
eq('sync stopped', M.step({ phase: 'running', windows: 0, idleSince: 9 }, { type: 'sync', running: false }).state, { phase: 'stopped', windows: 0, idleSince: 0, readySince: 0, runningSince: 0 });

// booting: never frozen before the launcher is up, nor START_GRACE_MS after it (a fresh start whose app window isn't
// mapped yet; the maintainer's PC, ws233: frozen 5 s into a start)
r = run(M.initial(), [{ type: 'open', now: 0 }, { type: 'windows', count: 0, now: 1 }, { type: 'sync', running: true, ready: false, now: 1000 },
  { type: 'tick', now: 60000, idleMinutes: 10 }, { type: 'tick', now: 1000 + M.BOOT_LIMIT_MS - 1, idleMinutes: 10 }]);
eq('booting: not frozen', r.acts, ['start', null, null, null, null]);
// a launcher never seen up (an older image): treated as up BOOT_LIMIT_MS after the start, so it still idles
eq('never ready: frozen after the boot limit', run(r.s, [{ type: 'tick', now: 1000 + M.BOOT_LIMIT_MS }]).acts, ['freeze']);
// a start with no window at all (Settings' Start, a launch that failed): the idle clock starts by itself
const nw = run(M.initial(), [{ type: 'open', now: 10 }, { type: 'sync', running: true, ready: true, now: 20 }, { type: 'tick', now: 25 },
  { type: 'tick', now: 20 + M.START_GRACE_MS - 1 }, { type: 'tick', now: 20 + M.START_GRACE_MS }, { type: 'tick', now: 20 + M.START_GRACE_MS + 10 * 60000, idleMinutes: 10 }]);
eq('no window: frozen, then stopped', nw.acts, ['start', null, null, null, 'freeze', 'stop']);
const tr = 700000;
r = run(r.s, [{ type: 'sync', running: true, ready: true, now: tr }, { type: 'tick', now: tr + M.START_GRACE_MS - 1 },
  { type: 'tick', now: tr + M.START_GRACE_MS }]);
eq('frozen only after the start grace', r.acts, [null, null, 'freeze']);
eq('readySince kept', r.s.readySince, tr);
r = run({ phase: 'running', windows: 0, idleSince: 0, readySince: 0 }, [{ type: 'sync', running: true, ready: true, now: 50 },
  { type: 'windows', count: 1, now: 60 }, { type: 'windows', count: 0, now: 50000 }, { type: 'tick', now: 50000 + M.FREEZE_GRACE_MS - 1 },
  { type: 'tick', now: 50000 + M.FREEZE_GRACE_MS }]);
eq('after the start grace: the usual idle grace', r.acts, [null, null, null, null, 'freeze']);
eq('not ready again: readySince cleared', M.step({ phase: 'running', windows: 0, idleSince: 1, readySince: 5 }, { type: 'sync', running: true, ready: false, now: 9 }).state.readySince, 0);
// restarted between two looks (the launcher seen up, then down): a new boot, never frozen before its own launcher
r = run({ phase: 'running', windows: 0, idleSince: 1, readySince: 100, runningSince: 50 }, [{ type: 'sync', running: true, ready: false, now: 5e6 },
  { type: 'tick', now: 5e6 + 4 * 60000 }]);
eq('restart unseen: a new boot', [r.s.runningSince, r.acts[1]], [5e6, null]);
eq('stopped: readySince cleared', M.step({ phase: 'running', windows: 0, idleSince: 1, readySince: 5 }, { type: 'sync', running: false, now: 9 }).state.readySince, 0);

// busy (an install): never frozen or stopped meanwhile; afterwards the usual rules
r = run({ phase: 'running', windows: 0, idleSince: 1, readySince: 1 }, [{ type: 'tick', now: 1e9, idleMinutes: 5, busy: true },
  { type: 'tick', now: 1e9 + 1, idleMinutes: 5 }, { type: 'tick', now: 1e9 + M.BUSY_SETTLE_MS - 1, idleMinutes: 5 },
  { type: 'tick', now: 1e9 + M.BUSY_SETTLE_MS, idleMinutes: 5 }]);
eq('busy: not frozen, nor right after (the settle time)', r.acts, [null, null, null, 'freeze']);
// ws235 e2e: a Store removal thawed Android, its job ended (Android was restarting a crashed service) and Android was
// frozen 3 s later; now it stays awake for the settle time after the job, whatever the idle clock says
r = run({ phase: 'running', windows: 0, idleSince: 1, readySince: 1 }, [{ type: 'tick', now: 5e8, idleMinutes: 5, busy: true },
  { type: 'tick', now: 5e8 + 3000, idleMinutes: 5 }, { type: 'tick', now: 5e8 + 8000, idleMinutes: 5 }]);
eq('a Store job just ended: not frozen 3 s or 8 s later', r.acts, [null, null, null]);
r = run({ phase: 'frozen', windows: 0, idleSince: 1, readySince: 1 }, [{ type: 'tick', now: 1e9, idleMinutes: 5, busy: true },
  { type: 'tick', now: 1e9 + 1000, idleMinutes: 5 }, { type: 'tick', now: 1e9 + M.BUSY_SETTLE_MS, idleMinutes: 5 }]);
eq('busy then settled: frozen Android stopped only after the settle time', r.acts, [null, null, 'stop']);
eq('a busy tick is remembered', M.step(M.initial(), { type: 'tick', now: 42, busy: true }).state.busyAt, 42);
eq('initial: not busy', M.initial().busyAt, 0);
// a job that started and ended between two ticks: its 'busy' event alone keeps Android awake for the settle time
r = run({ phase: 'running', windows: 0, idleSince: 1, readySince: 1 }, [{ type: 'busy', now: 7e8 }, { type: 'tick', now: 7e8 + 4000, idleMinutes: 5 },
  { type: 'tick', now: 7e8 + M.BUSY_SETTLE_MS, idleMinutes: 5 }]);
eq('a busy event between ticks: settle time, then frozen', r.acts, [null, null, 'freeze']);
// with #389's BUSY_LIMIT_MS: a busy stuck past the limit no longer renews the settle time (ticks or busy events)
{
  const b0 = 2e9;
  r = run({ phase: 'running', windows: 0, idleSince: 1, readySince: 1 }, [{ type: 'tick', now: b0, idleMinutes: 5, busy: true },
    { type: 'busy', now: b0 + M.BUSY_LIMIT_MS + 1000 }, { type: 'tick', now: b0 + M.BUSY_LIMIT_MS + M.BUSY_SETTLE_MS, idleMinutes: 5, busy: true }]);
  eq('busy past the limit: frozen once the last counted busy settled', r.acts, [null, null, 'freeze']);
}
r = run({ phase: 'frozen', windows: 0, idleSince: 1, readySince: 1 }, [{ type: 'tick', now: 1e9, idleMinutes: 5, busy: true }]);
eq('busy: not stopped', r.acts, [null]);
// busy for longer than BUSY_LIMIT_MS in a row (a stuck job, a stale busy=install): no longer keeps it from idling
r = run({ phase: 'running', windows: 0, idleSince: 1, readySince: 1 }, [{ type: 'tick', now: 1e9, busy: true },
  { type: 'tick', now: 1e9 + M.BUSY_LIMIT_MS - 1, busy: true }, { type: 'tick', now: 1e9 + M.BUSY_LIMIT_MS, busy: true },
  { type: 'tick', now: 1e9 + M.BUSY_LIMIT_MS - 1 + M.BUSY_SETTLE_MS, busy: true }]);
// (then the settle time after the last busy tick that counted)
eq('busy is capped by time', r.acts, [null, null, null, 'freeze']);
eq('busySince cleared when not busy', M.step({ phase: 'running', windows: 1, idleSince: 0, readySince: 1, busySince: 5 }, { type: 'tick', now: 9 }).state.busySince, 0);

// what Android follows of LordOS: only values the root side's grammar takes
eq('locale es + es_AR', M.androidLocaleTag('es', 'es_AR'), 'es-AR');
eq('locale zh-Hant + zh_TW', M.androidLocaleTag('zh-Hant', 'zh_TW'), 'zh-Hant-TW');
eq('locale en + es_AR: the region left out', M.androidLocaleTag('en', 'es_AR'), 'en');
eq('locale es + es_419', M.androidLocaleTag('es', 'es_419'), 'es-419');
eq('locale junk', [M.androidLocaleTag('english', ''), M.androidLocaleTag('', 'es_AR'), M.androidLocaleTag('es;x', '')], ['', '', '']);
eq('settings of', M.androidSettingsOf({ lang: 'es', region: 'es_AR', zone: 'America/Argentina/Buenos_Aires', dark: true, accent: '0a84ff' }),
  { locale: 'es-AR', tz: 'America/Argentina/Buenos_Aires', dark: true, accent: '0a84ff' });
eq('settings: bad values left out', M.androidSettingsOf({ lang: 'x', zone: '../etc/passwd', dark: 'yes', accent: '#0A84FF' }), {});


// ids
eq('window ids', ['waydroid.org.fdroid.fdroid', 'Waydroid', 'waydroid.', 'org.gnome.X', ''].map(M.isAndroidWindowId), [true, true, false, false, false]);
eq('desktop package', M.androidPackageOfDesktop('waydroid.org.fdroid.fdroid'), 'org.fdroid.fdroid');
eq('desktop junk', ['waydroid.', 'waydroid.x', 'waydroid.a b.c', 'waydroid.1a.b', 'firefox', 'waydroid.' + 'a.'.repeat(120) + 'b'].map(M.androidPackageOfDesktop), [null, null, null, null, null, null]);
eq('background list', M.backgroundList(['org.a.b', 'org.a.b', 'bad', 5, 'com.x.y']), ['org.a.b', 'com.x.y']);
eq('background not an array', M.backgroundList('org.a.b'), []);

// the menu bar item
eq('item hidden', M.itemState({ running: false }), { shown: false });
eq('item running', M.itemState({ running: true, frozen: false, memoryMiB: 812 }), { shown: true, key: 'android.status.running', memoryMiB: 812 });
eq('item paused', M.itemState({ running: true, frozen: true }).key, 'android.status.paused');

// whether ~/Android is shared (lord-droid's state file, through lord.android.state().shared)
eq('why limit', M.sharedOffWhy('off limit'), 'limit');
eq('why on', M.sharedOffWhy('on'), '');
for (const v of ['', 'off', 'off  limit', 'off limit ', 'off other', null, 3]) eq(`why not taken: ${v}`, M.sharedOffWhy(v), '');
eq('notice on going off', M.sharedNotice('on', 'off refused'), { key: 'android.shared.off.refused' });
eq('notice from nothing', M.sharedNotice('', 'off limit'), { key: 'android.shared.off.limit' });
eq('once per reason', M.sharedNotice('off limit', 'off limit'), null);
eq('a new reason', M.sharedNotice('off limit', 'off mapfail'), { key: 'android.shared.off.mapfail' });
eq('on: nothing', M.sharedNotice('off limit', 'on'), null);
eq('readonly told', M.sharedNotice('on', 'on readonly'), { key: 'android.shared.readonly', title: 'android.shared.readonlyTitle' });
eq('readonly once', M.sharedNotice('on readonly', 'on readonly'), null);
eq('readonly is not off', M.sharedOffWhy('on readonly'), '');
eq('every reason has a key', M.SHARED_OFF.map((w) => M.sharedNotice('on', `off ${w}`).key), M.SHARED_OFF.map((w) => `android.shared.off.${w}`));

// only x86-64 computers can turn Android on (the images and the package are x86-64 only for now)
eq('x86_64 ok', M.androidArchOk('x86_64'), true);
eq('arm64 refused', [M.androidArchOk('aarch64'), M.androidArchOk('arm64'), M.androidArchOk('armv7l')], [false, false, false]);
eq('unknown refused', [M.androidArchOk(''), M.androidArchOk(undefined), M.androidArchOk('i686')], [false, false, false]);

if (bad) { console.log(`android-sys-model-test: ${bad}/${n} failed`); process.exit(1); }
console.log(`android-sys-model-test: ${n}/${n} passed`);
