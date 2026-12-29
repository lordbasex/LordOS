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

// (QA Round 7, R-1) the idle stop refused (Hands, while an agent's input was the last): the next tick asks again at once,
// not after the idle minutes anew; a refused freeze the same
{
  const idle = t0 + 60000;
  let x = run(M.initial(), [{ type: 'open', now: t0 }, { type: 'sync', running: true, ready: true, now: t0 + 10000 }, { type: 'windows', count: 1, now: t0 + 40000 }, { type: 'windows', count: 0, now: idle },
    { type: 'tick', now: idle + 1, idleMinutes: 10 }, { type: 'tick', now: idle + M.FREEZE_GRACE_MS, idleMinutes: 10 }, { type: 'tick', now: idle + 10 * 60000, idleMinutes: 10 }]);
  eq('the stop is asked', x.acts.slice(-1), ['stop']);
  const before = x.s;
  let y = M.step(before, { type: 'refused', action: 'stop', idleSince: idle });
  eq('refused stop: frozen again, the idle clock kept', [y.state.phase, y.state.idleSince], ['frozen', idle]);
  y = M.step(M.step(y.state, { type: 'sync', running: true, frozen: true, ready: true, now: idle + 10 * 60000 + 5000 }).state, { type: 'tick', now: idle + 10 * 60000 + 5000, idleMinutes: 10 });
  eq('refused stop: the next tick asks again', y.action, 'stop');
  // without the refused event (as before): the sync that follows restarts the idle minutes
  let z = M.step(M.step(before, { type: 'sync', running: true, frozen: true, ready: true, now: idle + 10 * 60000 + 5000 }).state, { type: 'tick', now: idle + 10 * 60000 + 5000, idleMinutes: 10 });
  eq('(before: a refused stop waited the idle minutes again)', z.action, null);
  // a refused freeze: running again, frozen at the next tick
  x = run(M.initial(), [{ type: 'open', now: t0 }, { type: 'sync', running: true, ready: true, now: t0 + 10000 }, { type: 'windows', count: 1, now: t0 + 40000 }, { type: 'windows', count: 0, now: idle },
    { type: 'tick', now: idle + 1, idleMinutes: 10 }, { type: 'tick', now: idle + M.FREEZE_GRACE_MS, idleMinutes: 10 }]);
  eq('the freeze is asked', x.acts.slice(-1), ['freeze']);
  y = M.step(x.s, { type: 'refused', action: 'freeze', idleSince: idle });
  eq('refused freeze: running again', [y.state.phase, y.state.idleSince], ['running', idle]);
  eq('refused freeze: asked again', M.step(y.state, { type: 'tick', now: idle + M.FREEZE_GRACE_MS + 5000, idleMinutes: 10 }).action, 'freeze');
  // a launch or a window since: the phase comes back but the idle clock stays as they left it (a fresh idle period)
  const launching = { ...before, idleSince: 0, launches: { 'org.example': idle + 10 * 60000 + 100 } };
  eq('refused stop over a launch since: the idle clock not put back', M.step(launching, { type: 'refused', action: 'stop', idleSince: idle }).state.idleSince, 0);
  eq('refused stop over a window since: the idle clock not put back', M.step({ ...before, idleSince: 0, windows: 1 }, { type: 'refused', action: 'stop', idleSince: idle }).state.idleSince, 0);
  // something else happened since (a stop that did happen, then a start): the refusal changes nothing
  eq('refused over another state: nothing', M.step({ phase: 'running', windows: 1, idleSince: 0 }, { type: 'refused', action: 'stop', idleSince: 5 }).state.phase, 'running');
}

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
eq('swap: nothing', M.gamepadSwapList(undefined), []);
eq('swap: only ids', M.gamepadSwapList(['057e:2009', '057e:2009', '057E:2009', 'x', 5, '../../etc', '054c:0ce6 ']), ['057e:2009']);
eq('swap: at most 16', M.gamepadSwapList(Array.from({ length: 30 }, (_, i) => `057e:${String(i).padStart(4, '0')}`)).length, 16);
eq('swap: on and off', M.gamepadSwapped(M.gamepadSwapped(['054c:0ce6'], '057e:2009', true), '054c:0ce6', false), ['057e:2009']);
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
eq('locale es-ES + es_AR: the language wins (#405)', M.androidLocaleTag('es-ES', 'es_AR'), 'es-ES');
eq('locale es-ES alone', M.androidLocaleTag('es-ES', ''), 'es-ES');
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
// plan A: may an app notify (absent words: yes)
eq('may notify: granted', M.mayNotify({ androidNotifications: 'granted', androidPush: false }), true);
eq('may notify: push', M.mayNotify({ androidNotifications: 'denied', androidPush: true }), true);
eq('may notify: denied, no push', M.mayNotify({ androidNotifications: 'denied', androidPush: false }), false);
eq('may notify: older entry', [M.mayNotify({}), M.mayNotify(null), M.mayNotify({ androidNotifications: 'denied' })], [true, true, true]);

// the menu bar item
eq('item hidden', M.itemState({ running: false }), { shown: false });
eq('item running', M.itemState({ running: true, frozen: false, memoryMiB: 812 }), { shown: true, key: 'android.status.running', memoryMiB: 812 });
eq('item paused', M.itemState({ running: true, frozen: true }).key, 'android.status.paused');
// running, not paused, no Android window open for a while (QA O-1: VLC kept playing after its window closed)
{
  const run = { running: true, frozen: false, ready: true, memoryMiB: 812 };
  const vlc = { app: 'Android', corked: false, mute: false };
  const Q = M.NO_WINDOW_NOTICE_MS;
  const plain = { shown: true, key: 'android.status.running', memoryMiB: 812 };
  eq('item: a window open: running, as before', M.itemState(run, { windows: 1, playing: true, quietMs: Q * 2 }), plain);
  eq('item: no window for a while and Android\'s stream plays', M.itemState(run, { windows: 0, playing: true, quietMs: Q }), { shown: true, key: 'android.status.playing', memoryMiB: 812, attention: true });
  eq('item: no window for a while, no sound', M.itemState(run, { windows: 0, playing: false, quietMs: Q }), { shown: true, key: 'android.status.noWindow', memoryMiB: 812, attention: true });
  eq('item: the last window just closed (Android pauses by itself in a moment): nothing yet', M.itemState(run, { windows: 0, playing: true, quietMs: Q - 1 }), plain);
  eq('item: the notice waits longer than the pause does', Q > M.FREEZE_GRACE_MS + 30000 + 5000, true);
  eq('item: starting (not ready yet)', M.itemState({ ...run, ready: false }, { windows: 0, playing: false, quietMs: Q }), plain);
  eq('item: an app\'s loading window is up', M.itemState(run, { windows: 0, starting: true, quietMs: Q }), plain);
  eq('item: stopping', M.itemState({ ...run, busy: 'stopping' }, { windows: 0, quietMs: Q }), plain);
  eq('item: an install keeps Android up', M.itemState({ ...run, androidBusy: 'install' }, { windows: 0, quietMs: Q }), plain);
  eq('item: no more given: as before', M.itemState(run), plain);
  eq('item: paused wins, no attention', M.itemState({ running: true, frozen: true, ready: true }, { windows: 0, playing: true, quietMs: Q }), { shown: true, key: 'android.status.paused', memoryMiB: 0 });
  eq('item: stopped', M.itemState({ running: false }, { windows: 0, playing: true, quietMs: Q }), { shown: false });
  eq('playing: Android\'s stream', [M.androidPlaying([{ app: 'Firefox', corked: false }, vlc]), M.androidPlaying([{ ...vlc, corked: true }]), M.androidPlaying([{ ...vlc, mute: true }]), M.androidPlaying([{ app: 'Firefox' }])], [true, false, false, false]);
  eq('playing: odd input', [M.androidPlaying(undefined), M.androidPlaying([null, {}]), M.androidPlaying('Android')], [false, false, false]);
}

// whether ~/Android is shared (lord-droid's state file, through lord.android.state().shared)
eq('why limit', M.sharedOffWhy('off limit'), 'limit');
eq('why on', M.sharedOffWhy('on'), '');
for (const v of ['', 'off', 'off  limit', 'off limit ', 'off other', null, 3]) eq(`why not taken: ${v}`, M.sharedOffWhy(v), '');
eq('notice on going off', M.sharedNotice('on', 'off refused'), { key: 'android.shared.off.refused' });
eq('notice from nothing', M.sharedNotice('', 'off limit'), { key: 'android.shared.off.limit' });
eq('once per reason', M.sharedNotice('off limit', 'off limit'), null);
eq('a new reason', M.sharedNotice('off limit', 'off mapfail'), { key: 'android.shared.off.mapfail' });
eq('on: nothing', M.sharedNotice('off limit', 'on'), null);

// ---- the folders Android apps save in (volume=, 2026-12-25) ----
eq('volume: only its words', ['on', 'moving 0', 'moving 42', 'off choice', 'off gone', 'moving 07', 'moving 100', 'off', 'off x', 'ON', null, 3].map(M.androidVolumeOf),
  ['on', 'moving 0', 'moving 42', 'off choice', 'off gone', '', '', '', '', '', '', '']);
eq('volume: told once per reason', [M.volumeNotice('', 'off space', 'on'), M.volumeNotice('off space', 'off space', 'on'), M.volumeNotice('on', 'off gone', 'on')],
  [{ key: 'android.volume.off.space', title: 'android.volume.title' }, null, { key: 'android.volume.off.gone', title: 'android.volume.title' }]);
eq('volume: the switch, the first start and what ~/Android\'s own notice tells: not told', [M.volumeNotice('', 'off choice', 'on'), M.volumeNotice('', 'off firstboot', 'off firstboot'),
  M.volumeNotice('on', 'off lost', 'off lost'), M.volumeNotice('', 'off mapfail', 'off mapfail'), M.volumeNotice('moving 3', 'on', 'on')], [null, null, null, null, null]);
eq('volume: Settings\' note', [M.volumeNote({ st: { running: true, volume: 'moving 9' }, on: true }), M.volumeNote({ st: { running: true, volume: 'off move' }, on: true }),
  M.volumeNote({ st: { running: true, volume: 'off move' }, on: false }), M.volumeNote({ st: { running: true, volume: 'off choice' }, on: true }),
  M.volumeNote({ st: { running: false, volume: 'off move' }, on: true }), M.volumeNote()], [{ moving: 9 }, { key: 'android.volume.off.move' }, { key: 'android.volume.stays' }, null, null, null]);
eq('volume: the restart is offered when the switch says something else', [['on', true], ['on', false], ['off choice', true], ['off choice', false], ['off space', true], ['moving 3', false], ['', false]]
  .map(([volume, on]) => M.volumeRestartNeeded({ st: { running: true, volume }, on })), [false, true, true, false, false, false, false]);
eq('volume: never in the start argument (root\'s record, android-volume)', [M.startArgOf({ volume: true }), M.startArgOf({ gpu: 'renderD129', volume: true, set: { tz: 'UTC' } })], ['', 'gpu=renderD129 tz=UTC']);
{
  // an app opened while the files are being moved: the wait goes on however long that takes, then counts from there
  let w = M.launchWaitStart(0), r = null;
  for (let t = 0; t <= 3600000; t += 60000) { r = M.launchWait(w, { running: true, ready: false, volume: 'moving 5' }, t, 90000); w = r.w; }
  eq('volume: a launch waits for the move', r.verdict, 'wait');
  eq('volume: and is given up as ever after it', [M.launchWait(w, { running: true, ready: false, volume: 'on' }, 3600000 + 60000, 90000).verdict,
    M.launchWait(w, { running: true, ready: false, volume: 'on' }, 3600000 + 90000, 90000).verdict], ['wait', 'timeout']);
}
eq('readonly told', M.sharedNotice('on', 'on readonly'), { key: 'android.shared.readonly', title: 'android.shared.readonlyTitle' });
eq('readonly once', M.sharedNotice('on readonly', 'on readonly'), null);
// QA 2026-12-13 B4: Android's first start has no bind by design: its own calm notice, never the disk's
eq('first boot: calm, own title', M.sharedNotice('', 'off firstboot'), { key: 'android.shared.off.firstboot', title: 'android.shared.firstbootTitle', calm: true });
eq('first boot once', M.sharedNotice('off firstboot', 'off firstboot'), null);
eq('first boot then on: nothing', M.sharedNotice('off firstboot', 'on'), null);
// B3: the bind went away while Android runs
eq('lost after on', M.sharedNotice('on', 'off lost'), { key: 'android.shared.off.lost' });
eq('lost after readonly', M.sharedNotice('on readonly', 'off lost'), { key: 'android.shared.off.lost' });
eq('lost once', M.sharedNotice('off lost', 'off lost'), null);
eq('why firstboot, lost', [M.sharedOffWhy('off firstboot'), M.sharedOffWhy('off lost'), M.sharedOffWhy('off lost2'), M.sharedOffWhy('on lost')], ['firstboot', 'lost', '', '']);
// B12: android-start's argument carries the language and time zone Android follows
eq('start arg: nothing', M.startArgOf({}), '');
eq('start arg: never the microphone (root\'s saved choice, X28)', M.startArgOf({ mic: true }), '');
eq('start arg: locale and tz', M.startArgOf({ set: M.androidSettingsOf({ lang: 'es', region: 'es_AR', zone: 'America/Argentina/Buenos_Aires', dark: true, accent: '0a84ff' }) }), 'locale=es-AR tz=America/Argentina/Buenos_Aires');
eq('start arg: all', M.startArgOf({ mic: true, set: { locale: 'zh-Hant-TW', tz: 'UTC' } }), 'locale=zh-Hant-TW tz=UTC');
eq('start arg: bad values left out', M.startArgOf({ set: { locale: 'es_AR', tz: '../etc/passwd' } }), '');
// a root helper older than the bundle refuses locale=/tz=: once more without them, only for that error
eq('start retry: without the language and zone', M.startRetryArg('gpu=renderD128 locale=es-AR tz=America/Argentina/Buenos_Aires', { code: 'admin.invalidArgument' }), 'gpu=renderD128');
eq('start retry: nothing left is the empty argument', M.startRetryArg('locale=es-AR', { code: 'admin.invalidArgument' }), '');
eq('start retry: nothing to leave out, no retry', M.startRetryArg('gpu=renderD128', { code: 'admin.invalidArgument' }), null);
eq('start retry: empty argument, no retry', M.startRetryArg('', { code: 'admin.invalidArgument' }), null);
eq('start retry: another error, no retry', M.startRetryArg('locale=es-AR', { code: 'android.binderMissing' }), null);
eq('start retry: a refusal to an agent, no retry', M.startRetryArg('locale=es-AR', { code: 'hands.refused' }), null);
eq('start retry: no error, no retry', M.startRetryArg('locale=es-AR', null), null);
eq('start retry: a code line as text', M.startRetryArg('tz=UTC', 'admin.invalidArgument'), '');
// an AI agent's launch runs only while Android can take it at once (nothing starts or wakes Android for an agent)
eq('launch gate: the person always goes on', [M.launchGate({ agent: false, st: null }), M.launchGate({ agent: false, st: { running: true, frozen: true } }), M.launchGate({})], ['go', 'go', 'go']);
eq('launch gate: an agent, running', M.launchGate({ agent: true, st: { running: true, frozen: false } }), 'go');
eq('launch gate: an agent, stopped', M.launchGate({ agent: true, st: { running: false } }), 'android-off');
eq('launch gate: an agent, paused', M.launchGate({ agent: true, st: { running: true, frozen: true } }), 'android-off');
eq('launch gate: an agent, a pause ordered and not in the state yet', M.launchGate({ agent: true, st: { running: true, frozen: false }, freezing: true }), 'android-off');
eq('launch gate: an agent, no state', M.launchGate({ agent: true, st: null }), 'android-off');
eq('launch gate: an agent, the person\'s Stop on its way', M.launchGate({ agent: true, st: { running: true, frozen: false }, stopping: true }), 'android-off');
eq('freeze order: counts until answered, and no longer than its limit', [M.freezeOrdered(0, 5000), M.freezeOrdered(1000, 1000), M.freezeOrdered(1000, 1000 + M.FREEZE_ORDER_MS - 1), M.freezeOrdered(1000, 1000 + M.FREEZE_ORDER_MS), M.freezeOrdered(5000, 1000)], [false, true, true, false, true]);
eq('start arg: no spaces, no options', [M.startArgOf({ set: { locale: 'es-AR --mic', tz: 'UTC mic=on' } }), M.startArgOf({ set: { locale: 'es-AR\n', tz: '/UTC' } }), M.startArgOf({ set: { locale: 5, tz: null } })], ['', '', '']);
eq('start arg: too long a tz', M.startArgOf({ set: { tz: `${'A'.repeat(30)}/${'B'.repeat(30)}/${'C'.repeat(10)}` } }), '');
// ---- Android's network (net=): each word, garbage, once per run, and the cases that aren't Android's fault ----
for (const v of ['on', 'starting', 'off']) eq(`net word ${v}`, M.androidNetOf(v), v);
for (const v of ['', 'On', 'off ', 'offline', 'on\noff', null, undefined, 1, {}, ['off']]) eq(`net not taken: ${JSON.stringify(v)}`, M.androidNetOf(v), '');
eq('online: a default route', M.computerOnline([{ dst: '10.0.0.0/8' }, { dst: 'default', dev: 'eth0' }]), true);
eq('offline: none', [M.computerOnline([]), M.computerOnline([{ dst: '172.17.0.0/16' }, null])], [false, false]);
eq('online: unknown counts as yes', [M.computerOnline(null), M.computerOnline(undefined)], [true, true]);
{
  const up = { running: true, ready: true, frozen: false, net: 'off' };
  const n = (told, st, o = {}) => M.netNotice({ told, st, online: true, blocked: false, ...o });
  eq('net off: said', n(false, up), { told: true, say: true });
  eq('net off: once', n(true, up), { told: true, say: false });
  eq('net off: a new run says it again', n(n(true, { running: false, net: '' }).told, up), { told: true, say: true });
  eq('net on, starting, none, garbage: nothing', ['on', 'starting', '', 'broken'].map((net) => n(false, { ...up, net })), Array(4).fill({ told: false, say: false }));
  eq('while Android starts: waits', n(false, { ...up, ready: false }), { told: false, say: false });
  eq('paused: waits', n(false, { ...up, frozen: true }), { told: false, say: false });
  eq('the computer is offline: waits', n(false, up, { online: false }), { told: false, say: false });
  eq('the firewall blocks it: waits', n(false, up, { blocked: true }), { told: false, say: false });
  eq('back online, unblocked: said then', n(n(false, up, { online: false }).told, up), { told: true, say: true });
  eq('came back on and ended again: not twice in a run', n(n(true, { ...up, net: 'on' }).told, up), { told: true, say: false });
  eq('a new desktop finds it off (theme switch): not again', n(null, up), { told: true, say: false });
  eq('a new desktop finds it on, then it ends: said', n(n(null, { ...up, net: 'on' }).told, up), { told: true, say: true });
  eq('a new desktop with Android stopped', n(null, { running: false }), { told: false, say: false });
  eq('nothing at all', M.netNotice(), { told: false, say: false });
  const row = (net, o = {}) => M.netRow({ st: { ...up, net }, online: true, blocked: false, ...o });
  eq('row: each word', ['on', 'starting', 'off', '', 'junk'].map((x) => row(x)), ['on', 'starting', 'off', '', '']);
  eq('row: blocked, offline', [row('on', { blocked: true }), row('on', { online: false }), row('off', { online: false }), row('', { blocked: true })], ['blocked', 'offline', 'offline', '']);
  eq('row: stopped', M.netRow({ st: { running: false, net: 'off' }, online: true }), '');
}
eq('readonly is not off', M.sharedOffWhy('on readonly'), '');
eq('every reason has a key', M.SHARED_OFF.map((w) => M.sharedNotice('on', `off ${w}`).key), M.SHARED_OFF.map((w) => `android.shared.off.${w}`));

// only x86-64 computers can turn Android on (the images and the package are x86-64 only for now)
eq('x86_64 ok', M.androidArchOk('x86_64'), true);
// a launch pending keeps Android awake (ws237 e2e: thawed at 15:19:02, frozen at 15:19:10 with the app's window not
// mapped yet, `am start` hung in the frozen cgroup): the NOTES' timings, a thaw then ticks 5 s and 10 s later
{
  const T = 9e6;
  const awake = { phase: 'frozen', windows: 0, idleSince: T - 60000, readySince: T - 600000, runningSince: T - 700000 };
  r = run(awake, [{ type: 'open', now: T }, { type: 'launch', now: T }, { type: 'sync', running: true, ready: true, now: T + 1000 },
    { type: 'tick', now: T + 5000, idleMinutes: 10 }, { type: 'tick', now: T + 10000, idleMinutes: 10 }, { type: 'tick', now: T + 60000, idleMinutes: 10 }]);
  eq('launch pending: thawed, never frozen under it', r.acts, ['thaw', null, null, null, null, null]);
  // a window mapping doesn't end it (QA ws248, C-1: VLC's window lived 30 ms, the launch ended as opened and Android
  // paused): only its watcher's launch-end does, once the app's window stayed SHOWN_MIN_MS; then the usual grace
  const w = run(r.s, [{ type: 'windows', count: 1, now: T + 61000 }, { type: 'windows', count: 0, now: T + 61030 },
    { type: 'tick', now: T + 61030 + M.FREEZE_GRACE_MS, idleMinutes: 10 }]);
  eq('launch: a window that came and went keeps the hold', [w.acts, Object.keys(w.s.launches)], [[null, null, null], ['p:']]);
  const w2 = run(r.s, [{ type: 'windows', count: 1, now: T + 61000 }, { type: 'launch-end', now: T + 62000 }, { type: 'windows', count: 0, now: T + 90000 },
    { type: 'tick', now: T + 90000 + M.FREEZE_GRACE_MS, idleMinutes: 10 }]);
  eq('launch: its watcher ends it', [w2.acts, w2.s.launches], [[null, null, null, 'freeze'], {}]);
  // the launch gave up (Android stopped, refused): the hold ends
  const f = run(r.s, [{ type: 'launch-end', now: T + 61000 }, { type: 'tick', now: T + 62000, idleMinutes: 10 }, { type: 'tick', now: T + 62000 + M.FREEZE_GRACE_MS, idleMinutes: 10 }]);
  eq('launch-end: idles again', f.acts, [null, null, 'freeze']);
  // a window that never maps (an app whose first screen is Android's own dialog): at most LAUNCH_HOLD_MS
  const c = run(r.s, [{ type: 'tick', now: T + M.LAUNCH_HOLD_MS - 1, idleMinutes: 10 }, { type: 'tick', now: T + M.LAUNCH_HOLD_MS, idleMinutes: 10 },
    { type: 'tick', now: T + M.LAUNCH_HOLD_MS + M.FREEZE_GRACE_MS, idleMinutes: 10 }]);
  eq('launch hold capped', [c.acts.slice(0, 1), c.acts.includes('freeze'), c.s.launches], [[null], true, {}]);
  // a launch pending keeps a frozen Android from being stopped as well
  eq('launch: never stopped', run({ phase: 'frozen', windows: 0, idleSince: 1, launches: { 'p:a': 5 } }, [{ type: 'tick', now: 5 + 60000, idleMinutes: 1 }]).acts, [null]);
  // the hold outlasts the launcher's whole wait and its tries
  eq('hold covers the wait and the tries', M.LAUNCH_HOLD_MS >= M.LAUNCH_READY_MS + M.LAUNCH_TRIES * M.LAUNCH_RETRY_MS, true);
  // a warm launch (Android awake, no thaw): the same hold
  r = run({ phase: 'running', windows: 0, idleSince: T - 60000, readySince: T - 600000, runningSince: T - 700000 },
    [{ type: 'launch', now: T }, { type: 'tick', now: T + 5000 }, { type: 'tick', now: T + 10000 }]);
  eq('warm launch: not frozen under it', r.acts, [null, null, null]);
  // a second window while another Android app is on screen: whose it is isn't known, so the hold stays
  eq('another window mapped keeps it', M.step({ phase: 'running', windows: 1, launches: { 'p:a': 5 } }, { type: 'windows', count: 2, now: 9 }).state.launches, { 'p:a': 5 });
  // two apps opened at once (security review L1): each launch is held on its own; one ending (its window mapped, its
  // watcher stopped) never ends the other's hold, which would let Android freeze under B's unmapped window
  const two = run(awake, [{ type: 'open', now: T }, { type: 'launch', pkg: 'org.a', now: T }, { type: 'launch', pkg: 'org.b', now: T + 2000 },
    { type: 'launch-end', pkg: 'org.a', now: T + 20000 }, { type: 'tick', now: T + 21000, idleMinutes: 10 },
    { type: 'tick', now: T + 21000 + M.FREEZE_GRACE_MS, idleMinutes: 10 }, { type: 'tick', now: T + 120000, idleMinutes: 10 }]);
  eq('two launches: A ends, B still holds', [two.acts, Object.keys(two.s.launches)], [['thaw', null, null, null, null, null, null], ['p:org.b']]);
  // B ends too: idles again
  const both = run(two.s, [{ type: 'launch-end', pkg: 'org.b', now: T + 121000 }, { type: 'tick', now: T + 122000, idleMinutes: 10 },
    { type: 'tick', now: T + 122000 + M.FREEZE_GRACE_MS, idleMinutes: 10 }]);
  eq('two launches: both ended, frozen', both.acts, [null, null, 'freeze']);
  // B never ends: its own LAUNCH_HOLD_MS caps it (counted from B's launch, not A's)
  const exp = run(two.s, [{ type: 'tick', now: T + 2000 + M.LAUNCH_HOLD_MS - 1, idleMinutes: 10 }, { type: 'tick', now: T + 2000 + M.LAUNCH_HOLD_MS, idleMinutes: 10 },
    { type: 'tick', now: T + 2000 + M.LAUNCH_HOLD_MS + M.FREEZE_GRACE_MS, idleMinutes: 10 }]);
  eq('two launches: B expires on its own clock', [exp.acts.slice(0, 1), exp.acts.includes('freeze'), exp.s.launches], [[null], true, {}]);
  // A expired while B is younger: only A is dropped
  const mix = M.step({ phase: 'running', windows: 0, idleSince: 1, readySince: 1, runningSince: 1, launches: { 'p:org.a': 0, 'p:org.b': M.LAUNCH_HOLD_MS - 10 } },
    { type: 'tick', now: M.LAUNCH_HOLD_MS, idleMinutes: 10 });
  eq('expiry per app', [mix.action, Object.keys(mix.state.launches)], [null, ['p:org.b']]);
  // a launch-end for an app with nothing pending changes nothing
  eq('unknown launch-end', M.step({ phase: 'running', launches: { 'p:org.b': 5 } }, { type: 'launch-end', pkg: 'org.a', now: 9 }).state.launches, { 'p:org.b': 5 });
  // two pending and a new window maps: whose it is isn't known, so both stay until their own launch-end
  eq('new window with two pending: both kept', Object.keys(M.step({ phase: 'running', windows: 0, launches: { 'p:org.a': 5, 'p:org.b': 6 } },
    { type: 'windows', count: 1, now: 9 }).state.launches), ['p:org.a', 'p:org.b']);
  // a package named like an object key is only a key
  eq('__proto__ is a plain key', Object.keys(M.step(M.initial(), { type: 'launch', pkg: '__proto__', now: 1 }).state.launches), ['p:__proto__']);
}

// opening an app while Android starts (ws237 e2e: launched when android-start answered, 23 s before Android's launcher
// was up; lord-droid-wm exited "Android is not running (or paused)" and nothing tried again)
{
  const W = (evs, limit) => { let w = M.launchWaitStart(0); const out = []; for (const [st, now] of evs) { const r = M.launchWait(w, st, now, limit); w = r.w; out.push(r.verdict); } return out; };
  const up = { running: true, frozen: false, ready: true }, booting = { running: true, frozen: false, ready: false }, off = { running: false };
  eq('launch waits for the launcher', W([[booting, 1000], [booting, 23000], [up, 23500]]), ['wait', 'wait', 'ready']);
  eq('frozen: still waits (the thaw comes)', W([[{ running: true, frozen: true, ready: true }, 500], [up, 1000]]), ['wait', 'ready']);
  eq('stopped meanwhile: gives up at once', W([[booting, 1000], [off, 2000], [off, 2000 + M.LAUNCH_GONE_MS - 1], [off, 2000 + M.LAUNCH_GONE_MS]]), ['wait', 'wait', 'wait', 'stopped']);
  eq('a blink is not a stop', W([[booting, 1000], [off, 2000], [booting, 3000], [off, 3500 + M.LAUNCH_GONE_MS - 1]]), ['wait', 'wait', 'wait', 'wait']);
  eq('never started', W([[off, 1000], [off, M.LAUNCH_START_MS - 1], [off, M.LAUNCH_START_MS]]), ['wait', 'wait', 'stopped']);
  eq('no launcher in time: tried anyway', W([[booting, 1000], [booting, M.LAUNCH_READY_MS]]), ['wait', 'timeout']);
  eq('the wait is LAUNCH_READY_MS (180 s)', M.LAUNCH_READY_MS, 180000);
  // after a launch: its window, again, or give up
  eq('relaunch: window shown', M.relaunchStep({ shown: true, tries: 1, st: up }), 'done');
  eq('relaunch: no window, Android up: again', M.relaunchStep({ shown: false, tries: 1, st: up }), 'again');
  eq('relaunch: no window, Android not ready: counted, no launch', M.relaunchStep({ shown: false, tries: 1, st: booting }), 'wait');
  eq('relaunch: Android stopped: give up', M.relaunchStep({ shown: false, tries: 1, st: off }), 'give-up');
  eq('relaunch: at most LAUNCH_TRIES launches', M.relaunchStep({ shown: false, tries: M.LAUNCH_TRIES, st: up }), 'give-up');
  // C-1: lord-droid-wm's launch_failed ends it; a window on screen less than SHOWN_MIN_MS is looked at again, no try
  // counted; Android paused meanwhile is woken, never a reason to give up (QA ws248: VLC)
  const paused = { running: true, frozen: true, ready: true };
  eq('relaunch: launch_failed', M.relaunchStep({ shown: false, failed: true, tries: 1, st: up }), 'failed');
  eq('relaunch: launch_failed wins over a window', M.relaunchStep({ shown: true, failed: true, tries: 1, st: up }), 'failed');
  eq('relaunch: a young window', M.relaunchStep({ shown: false, young: true, tries: M.LAUNCH_TRIES, st: up }), 'soon');
  eq('relaunch: paused meanwhile: woken', M.relaunchStep({ shown: false, tries: 1, st: paused }), 'wake');
  eq('relaunch: paused, tries left or not, a stop still gives up', [M.relaunchStep({ shown: false, tries: M.LAUNCH_TRIES, st: paused }),
    M.relaunchStep({ shown: false, tries: 1, st: { running: false, frozen: true } })], ['give-up', 'give-up']);
  // a window counts as shown after SHOWN_MIN_MS on screen, also when it closed after that; 30 ms is not shown
  let ws = M.windowSeen(null, true, 1000);
  eq('window: just mapped', ws, { since: 1000, seen: false });
  eq('window: 30 ms and gone', M.windowSeen(M.windowSeen(ws, true, 1030), false, 1030), { since: 0, seen: false });
  eq('window: on screen SHOWN_MIN_MS', M.windowSeen(ws, true, 1000 + M.SHOWN_MIN_MS).seen, true);
  eq('window: gone after SHOWN_MIN_MS still counts', M.windowSeen(ws, false, 1000 + M.SHOWN_MIN_MS + 5).seen, true);
  eq('window: seen stays seen', M.windowSeen({ since: 0, seen: true }, false, 5).seen, true);
  eq('window: back again starts over', M.windowSeen(M.windowSeen(M.windowSeen(ws, false, 1500), true, 2000), true, 2500), { since: 2000, seen: false });
  // lord.android.state().launchFailed: checked, and about this launch only (its whole second, not before)
  eq('launchFailedOf: taken', M.launchFailedOf({ pkg: 'org.videolan.vlc', at: 1797223713 }), { pkg: 'org.videolan.vlc', at: 1797223713 });
  for (const bad of [null, 'org.a 5', { pkg: 'org.a' }, { pkg: 'x', at: 5 }, { pkg: '../a.b', at: 5 }, { pkg: 'org.a', at: 0 }, { pkg: 'org.a', at: -3 },
    { pkg: 'org.a', at: 1.5 }, { pkg: 'org.a', at: '5' }, { pkg: 'a.'.repeat(120) + 'b', at: 5 }, [1, 2]]) eq(`launchFailedOf refuses ${JSON.stringify(bad)}`, M.launchFailedOf(bad), null);
  eq('launchFailedFor: this launch', M.launchFailedFor({ pkg: 'org.a', at: 1000 }, 'org.a', 1000500), true);
  eq('launchFailedFor: same second counts', M.launchFailedFor({ pkg: 'org.a', at: 1000 }, 'org.a', 1000999), true);
  eq('launchFailedFor: an earlier launch\'s', M.launchFailedFor({ pkg: 'org.a', at: 999 }, 'org.a', 1000000), false);
  eq('launchFailedFor: another app\'s', M.launchFailedFor({ pkg: 'org.b', at: 2000 }, 'org.a', 1000000), false);
  eq('launchFailedFor: none', M.launchFailedFor(null, 'org.a', 1), false);
}

eq('arm64 refused', [M.androidArchOk('aarch64'), M.androidArchOk('arm64'), M.androidArchOk('armv7l')], [false, false, false]);
eq('unknown refused', [M.androidArchOk(''), M.androidArchOk(undefined), M.androidArchOk('i686')], [false, false, false]);

if (bad) { console.log(`android-sys-model-test: ${bad}/${n} failed`); process.exit(1); }
// QA ws239 M-1: microG's job holds Android busy like a Store job
eq('busy: a Store job', M.storeJobsRunning({ jobs: { 'org.x.y': {} } }), true);
eq('busy: microG\'s job', M.storeJobsRunning({ jobs: {}, busy: true }), true);
eq('busy: nothing', M.storeJobsRunning({ jobs: {}, busy: false }), false);
eq('busy: garbage', [M.storeJobsRunning(null), M.storeJobsRunning({ busy: 'yes' }), M.storeJobsRunning({ jobs: [] })], [false, false, false]);
{
  // with it busy, a running Android with no window is never frozen (the download phase of "Use microG")
  let st = { phase: 'running', windows: 0, idleSince: 0, readySince: 1, runningSince: 1 };
  let acts = [];
  for (let t = 60000; t <= 600000; t += 5000) { const r = M.step(st, { type: 'tick', now: t, idleMinutes: 10, busy: M.storeJobsRunning({ jobs: {}, busy: true }) }); st = r.state; acts.push(r.action); }
  eq('busy microG job: never frozen in 9 minutes', acts.filter(Boolean), []);
}
// (R-1) the lifecycle's tick is one interval set at the start (its origin the shell's), and a refused pause or stop
// goes back to the model ('refused'), in sdk/androidsys.js
{
  const src = (await import('node:fs')).readFileSync(path.join(here, '../../sdk/androidsys.js'), 'utf8');
  eq('the tick is one interval, never a chain of timeouts', /setInterval\(tick, 5000\);/.test(src) && !/setTimeout\(tick,/.test(src), true);
  eq('a refused stop and freeze go back to the model', /lifeRefused\('stop', idleBefore\)/.test(src) && /lifeRefused\('freeze', idleBefore\)/.test(src) && /e\.code === 'hands\.refused'/.test(src), true);
}
// the installed images' version (Settings → Android's "Version" row; lord-droid's .image-info through js_droidsys.c)
{
  const L = M.androidVersionLabel;
  eq('version 17 with LordOS build 26', L({ android: '17', build: '26' }),
    { key: 'android.version.lordosBuild', vars: { android: '17', build: '26' } });
  eq('version 17, build 25b', L({ android: '17', build: '25b' }).vars.build, '25b');
  eq('version: an older record without a build is "Android 17 · LordOS"', L({ android: '17', build: '' }),
    { key: 'android.version.lordos', vars: { android: '17' } });
  eq('version: no build key at all', L({ android: '16' }).key, 'android.version.lordos');
  eq('version: the base\'s version is never shown', JSON.stringify(L({ android: '17', lineage: '24.0', build: '26' })).includes('24.0'), false);
  eq('version: unknown is null (the row says —)', [L(null), L(undefined), L({}), L('17'), L({ android: '' })], [null, null, null, null, null]);
  eq('version: junk refused', [L({ android: 'Baklava' }), L({ android: '17.' }), L({ android: '1..7' }), L({ android: 17 }),
    L({ android: '1234567890123' })], [null, null, null, null, null]);
  eq('version: a bad build is left out, never shown', ['b25', '25B', '25bb', '26<b>', '123456789', '1234567ab', '25.1', 26].map((b) => L({ android: '17', build: b }).key),
    Array(8).fill('android.version.lordos'));
  eq('version: an 8-character build', L({ android: '17', build: '1234567a' }).vars.build, '1234567a');
  const a = M.androidVersionOf({ android: '17', build: '26' });
  eq('same version kept', [M.sameAndroidVersion(a, { ...a }), M.sameAndroidVersion(null, null), M.sameAndroidVersion(a, null),
    M.sameAndroidVersion(a, { ...a, build: '' })], [true, true, false, false]);
  // every key the label can name is in each catalog, each with exactly the variables it uses, says LordOS and never
  // names the base (the image is ours; LineageOS asks unofficial builds not to use its name as the product name)
  const fs = await import('node:fs');
  const locales = path.join(here, '../../assets/locales');
  for (const lang of fs.readdirSync(locales)) {
    const cat = JSON.parse(fs.readFileSync(path.join(locales, lang, 'android.json'), 'utf8'));
    for (const [k, want] of [['lordosBuild', ['android', 'build']], ['lordos', ['android']]]) {
      const txt = cat[`version.${k}`] || '';
      eq(`${lang} android.version.${k}`, [[...txt.matchAll(/\{(\w+)\}/g)].map((m) => m[1]).sort(), txt.includes('LordOS'), /Lineage/i.test(txt)],
        [want.sort(), true, false]);
    }
    // (0.8.10.3) removing Android leaves ~/Android where it is (it holds the protected From LordOS), and the texts say so
    eq(`${lang}: the removal's texts name the folder that stays`, ['removeDataDetail', 'removeAllDetail', 'storageFooter'].filter((k) => !(cat[`settings.${k}`] || '').includes('~/Android')), []);
    eq(`${lang}: and what doesn't stay`, (cat['settings.removeOwn'] || '').includes('~/Android') && !!cat['volume.use'] && M.VOLUME_OFF.every((k) => k === 'choice' || !!cat[`volume.off.${k}`]), true);
    eq(`${lang}: no old version keys`, ['full', 'lineage', 'build', 'android'].filter((k) => `version.${k}` in cat), []);
  }
}
// (QA Round 14 N-9R) Android's look across a theme switch: the context being discarded sends nothing once the switch is
// under way, and a new one waits SETTINGS_SETTLE_MS after its tick first ran (its next tick sends it, to a compositor that answers)
{
  const t = 5e6, S = M.SETTINGS_SETTLE_MS;
  eq('settle is shorter than one 5 s tick', S > 0 && S < 5000, true);
  eq('steady: may go', M.settingsPushAllowed({ held: false, now: t, settleUntil: 0 }), true);
  eq('held for a switch: never', M.settingsPushAllowed({ held: true, now: t, settleUntil: 0 }), false);
  eq('held wins over a past settle', M.settingsPushAllowed({ held: true, now: t + 1e6, settleUntil: t }), false);
  eq('new context, settling', M.settingsPushAllowed({ held: false, now: t, settleUntil: t + S }), false);
  eq('new context, just before the end', M.settingsPushAllowed({ held: false, now: t + S - 1, settleUntil: t + S }), false);
  eq('new context, settled', M.settingsPushAllowed({ held: false, now: t + S, settleUntil: t + S }), true);
  eq('the tick\'s second run (5 s later) sends', M.settingsPushAllowed({ held: false, now: t + 5000, settleUntil: t + S }), true);
  eq('no arguments: may go', M.settingsPushAllowed(), true);
  eq('garbage settle: may go', M.settingsPushAllowed({ held: false, now: t, settleUntil: 'x' }), true);
  eq('tick not run yet (Infinity): not yet', M.settingsPushAllowed({ held: false, now: t, settleUntil: Infinity }), false);
}
// (QA Round 15, SH-3) a share the person started holds Android awake; a hold never starts it
{
  const up = 1000000;
  // started from Settings, no window, launcher up long ago: idle, so it would be frozen now
  const idle = { ...M.initial(), phase: 'running', windows: 0, idleSince: up, readySince: up - M.START_GRACE_MS, runningSince: up - 60000 };
  eq('SH-3: no hold, frozen after the grace', M.step(idle, { type: 'tick', now: up + M.FREEZE_GRACE_MS + 1, idleMinutes: 10 }).action, 'freeze');
  let x = run(idle, [{ type: 'hold', key: 'share1', now: up + 100 }, { type: 'tick', now: up + M.FREEZE_GRACE_MS + 1, idleMinutes: 10 }, { type: 'tick', now: up + 120000, idleMinutes: 10 }]);
  eq('SH-3: a hold keeps it awake', x.acts, [null, null, null]);
  eq('SH-3: the idle clock waits for the hold', x.s.idleSince, 0);
  // the hold ends: the idle clock starts then, and the grace counts from there
  x = run(x.s, [{ type: 'hold-end', key: 'share1' }, { type: 'tick', now: up + 125000, idleMinutes: 10 }, { type: 'tick', now: up + 125000 + M.FREEZE_GRACE_MS - 1, idleMinutes: 10 }, { type: 'tick', now: up + 125000 + M.FREEZE_GRACE_MS, idleMinutes: 10 }]);
  eq('SH-3: after the hold, the grace then the freeze', x.acts, [null, null, null, 'freeze']);
  // two holds: one ending keeps the other
  x = run(idle, [{ type: 'hold', key: 'a', now: up }, { type: 'hold', key: 'b', now: up }, { type: 'hold-end', key: 'a' }, { type: 'tick', now: up + 60000, idleMinutes: 10 }]);
  eq('SH-3: another hold still holds', x.acts[3], null);
  // a hold never told to end lets go after HOLD_MAX_MS
  x = run(idle, [{ type: 'hold', key: 'lost', now: up }, { type: 'tick', now: up + M.HOLD_MAX_MS + 1, idleMinutes: 10 }, { type: 'tick', now: up + M.HOLD_MAX_MS + M.FREEZE_GRACE_MS + 2, idleMinutes: 10 }]);
  eq('SH-3: a hold lets go after HOLD_MAX_MS', x.acts, [null, null, 'freeze']);
  eq('SH-3: the old hold dropped', Object.keys(x.s.holds || {}).length, 0);
  // paused: a hold keeps it from being stopped, but never thaws it by itself
  const frozen = { ...idle, phase: 'frozen', idleSince: up };
  x = run(frozen, [{ type: 'hold', key: 's', now: up + 1 }, { type: 'tick', now: up + 11 * 60000, idleMinutes: 10 }]);
  eq('SH-3: frozen + hold: neither stopped nor thawed', x.acts, [null, null]);
  eq('SH-3: still frozen', x.s.phase, 'frozen');
  // stopped: a hold never starts Android
  x = run(M.initial(), [{ type: 'hold', key: 's', now: 5 }, { type: 'tick', now: 10, idleMinutes: 10 }]);
  eq('SH-3: stopped + hold: never started', x.acts, [null, null]);
  eq('SH-3: still stopped', x.s.phase, 'stopped');
  // a key that isn't one is ignored
  eq('SH-3: a bad key holds nothing', Object.keys(M.step(idle, { type: 'hold', key: 'a b\n', now: up }).state.holds || {}).length, 0);
}
// what Settings → Android offers (QA RC1-01): a release without Android says "Soon", never a switch that can only fail
eq('offer: x86-64, not offered, off', M.androidOffer({ supported: true, offered: false, on: false }), 'soon');
eq('offer: x86-64, offered (a source carries the bridge, or it is installed)', M.androidOffer({ supported: true, offered: true, on: false }), 'off');
eq('offer: on keeps its page, offered or not', [M.androidOffer({ supported: true, offered: false, on: true }), M.androidOffer({ supported: false, offered: false, on: true })], ['on', 'on']);
eq('offer: arm64 says why, never soon', [M.androidOffer({ supported: false, offered: false }), M.androidOffer({ supported: false, offered: true })], ['needsPc', 'needsPc']);
eq('offer: nothing known is soon', M.androidOffer({ supported: true }), 'soon');
eq('offer: only true counts', M.androidOffer({ supported: true, offered: 1, on: 1 }), 'soon');
// 0.8.10.3: the image is the lordos-android-image package (docs/ANDROID-IMAGE-PACKAGE.md)
{
  const G = 1024 ** 3;
  eq('image package name', M.ANDROID_IMAGE_PACKAGE, 'lordos-android-image');
  eq('room: fits', M.androidRoom({ plan: { ok: true, download: 1 * G, installedDelta: 3 * G }, free: 5 * G }), { ok: true, needGb: 5 });
  eq('room: one byte short', M.androidRoom({ plan: { ok: true, download: 1 * G, installedDelta: 3 * G }, free: 5 * G - 1 }).ok, false);
  eq('room: the need rounds up', M.androidRoom({ plan: { ok: true, download: 1, installedDelta: 0 }, free: 0 }), { ok: false, needGb: 2 });
  eq('room: a shrinking delta counts as 0', M.androidRoom({ plan: { ok: true, download: 0, installedDelta: -5 * G }, free: 0 }).needGb, 1);
  eq('room: no plan never blocks', M.androidRoom({ plan: { ok: false }, free: 0 }).ok, true);
  eq('room: unknown free never blocks', M.androidRoom({ plan: { ok: true, download: G }, free: null }).ok, true);
  eq('room: garbage', [M.androidRoom().ok, M.androidRoom({ plan: { ok: true, download: 'x' }, free: 1 }).ok], [true, true]);
  const can = (set) => (names) => names.every((n) => set.includes(n));
  eq('remove: both installed', M.androidRemoveNames(can(['lordos-bridge-android', 'lordos-android-image'])), ['lordos-bridge-android', 'lordos-android-image']);
  eq('remove: only the image', M.androidRemoveNames(can(['lordos-android-image'])), ['lordos-android-image']);
  eq('remove: only the bridge (an older one)', M.androidRemoveNames(can(['lordos-bridge-android'])), ['lordos-bridge-android']);
  eq('remove: neither', M.androidRemoveNames(can([])), []);
  eq('remove: a throwing plan is no', M.androidRemoveNames(() => { throw new Error('x'); }), []);
}
// 0.8.10.3 VM test: pkg-remove's busy answers are tried again; anything else is not
{
  eq('busy: dpkgBusy', M.pkgBusyCode('pkg.dpkgBusy'), true);
  eq('busy: engine busy', M.pkgBusyCode('pkg.busy'), true);
  eq('busy: other codes', [M.pkgBusyCode('pkg.notInstalled'), M.pkgBusyCode(''), M.pkgBusyCode(undefined)], [false, false, false]);
  eq('busy: bounded retries', M.REMOVE_PKG_TRIES >= 2 && M.REMOVE_PKG_TRIES * M.REMOVE_PKG_WAIT_MS <= 30000, true);
}
// 0.8.10.3 VM test: a removed Android's launcher entries stay out until its data is there again
{
  const on = { known: true, installed: true, images: true, data: true };
  eq('entries: shown before the state was read', M.androidEntriesShown({ known: false }), true);
  eq('entries: shown with no state', M.androidEntriesShown(null), true);
  eq('entries: on and started', M.androidEntriesShown(on), true);
  eq('entries: data removed (or never started since)', M.androidEntriesShown({ ...on, data: false }), false);
  eq('entries: package removed', M.androidEntriesShown({ ...on, installed: false }), false);
  eq('entries: images removed', M.androidEntriesShown({ ...on, images: false }), false);
}
// 0.8.10.3: the switch's hint says the plan's sizes, never a fixed "about 2 GB"
{
  eq('size: the plan', M.androidSizeOf({ ok: true, download: 630506048, installedDelta: 2605004 * 1024 }), { download: 630506048, installed: 2667524096 });
  eq('size: a failed plan', M.androidSizeOf({ ok: false, download: 1, installedDelta: 1 }), null);
  eq('size: nothing to download', M.androidSizeOf({ ok: true, download: 0, installedDelta: 5 }), null);
  eq('size: unknown numbers', [M.androidSizeOf({ ok: true, download: NaN, installedDelta: 5 }), M.androidSizeOf({ ok: true, download: 5 }), M.androidSizeOf(null)], [null, null, null]);
}
// the checks after the arch block above count too (they used to print "passed" whatever they found)
if (bad) { console.log(`android-sys-model-test: ${bad}/${n} failed`); process.exit(1); }
console.log(`android-sys-model-test: ${n}/${n} passed`);
