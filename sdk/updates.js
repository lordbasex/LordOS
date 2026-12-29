// updates.js — updating LordOS in place (docs/UPDATES.md).
//
//   lordosUpdate(lang)   { installed, version, available, size, notes } of the lordos package, or null
//   lordosUpdateWaiting() true when the last check found a newer lordos package
//   restartNeeded()      null, or { packages: [...] } when an installed update needs a restart
//   tellDailyCheck()     once, at a person's first start: a notification saying the daily check exists and how to turn it off
//   updatePrefs()        { autoCheck, … } (settings.json "updates"); setUpdatePrefs({ autoCheck })
//
// The packages come from the signed LordOS repository on lordos.org (and Debian's), through our own
// package engine (lord.pkg, admin.run('pkg-update' | 'pkg-install' | 'pkg-upgrade')). The optional
// daily check only downloads the signed lists and notifies; it never installs anything.
import { settings } from './settings.js';
import { admin } from './admin.js';
import { notify } from './notify.js';
import { t, direction, formatDate } from './i18n.js';
import { wm } from './windows.js';
import { lordosVersion } from './system.js';
import { parseCode } from './errors.js';

const has = () => typeof lord !== 'undefined' && !!lord.pkg && typeof lord.pkg.rebootRequired === 'function';

// notified: the updates already told. Dates in seconds: wholeAt, the last check in which every source answered; partAt, the
// index that was built without some of them; staleAt, when it was last said that it is long since wholeAt.
export const UPDATE_DEFAULTS = { autoCheck: true, notified: '', wholeAt: 0, partAt: 0, staleAt: 0 };
export const updatePrefs = (s = settings.get()) => ({ ...UPDATE_DEFAULTS, ...(s.updates || {}) });
export function setUpdatePrefs(patch) {
  settings.set((s) => ({ ...s, updates: { ...updatePrefs(s), ...patch } }));
}

// What Update all can install now: lord.pkg.upgrades() without the held ones (held says why; Store → Updates shows it)
export const availableUpgrades = () => (lord.pkg.upgrades() || []).filter((u) => !u.held);

// The lordos package: what is installed, the newest version offered and its release notes.
export function lordosUpdate(lang) {
  if (!has() || !lord.pkg.available()) return null;
  const info = lord.pkg.info('lordos', { lang });
  if (!info || !info.installed) return null;
  const offered = (info.versions || []).find((v) => v.version === info.version);
  return {
    installed: info.installed,
    version: info.version,
    available: !!info.upgradable && !info.held,
    size: offered ? offered.size : info.size,
    notes: info.upgradable && !info.held ? lord.pkg.releaseNotes('lordos', info.version) : null,
  };
}

// Is a newer lordos package waiting? The signed lists' last check, read when asked: nothing is fetched here.
export function lordosUpdateWaiting() {
  if (!has() || !lord.pkg.available()) return false;
  const info = lord.pkg.info('lordos');
  return !!(info && info.installed && info.upgradable && !info.held);
}

// A restart is needed when a package asked for one (/run/reboot-required: a new kernel, or the
// lordos postinst) or when the installed LordOS is not the one running in this session.
export function restartNeeded() {
  if (!has()) return null;
  const asked = lord.pkg.rebootRequired() || null;
  let changed = false;
  if (lord.pkg.available()) {
    const installed = lord.pkg.info('lordos')?.installed;
    const running = lordosVersion().version;
    changed = !!installed && !!running && installed !== running;
  }
  if (!asked && !changed) return null;
  const packages = [...new Set([...(asked || []), ...(changed ? ['lordos'] : [])])];
  return { packages };
}

// ---- the daily check (on by default, Store → Updates turns it off) ----

const DAY = 24 * 3600;
// A short fingerprint of what can be upgraded, to notify once per new set of updates.
function fingerprint(ups) {
  let h = 5381;
  for (const s of ups.map((u) => `${u.name}=${u.to}`).sort().join(',')) h = ((h * 33) ^ s.charCodeAt(0)) >>> 0;
  return ups.length ? `${ups.length}:${h.toString(36)}` : '';
}

function maybeNotify() {
  const ups = availableUpgrades();
  const key = fingerprint(ups);
  if (!key || key === updatePrefs().notified) return;
  const own = ups.find((u) => u.name === 'lordos');
  const id = notify({
    app: 'store',
    title: own ? t('store.notify.lordosTitle', { version: own.to }) : t('store.notify.title', { count: ups.length }),
    body: own ? t('store.notify.lordosBody') : t('store.notify.body'),
    actions: [openUpdates()],
  });
  if (id) setUpdatePrefs({ notified: key });      // told only if it was: with the Store's notifications off, the next check tries again
}

const openUpdates = () => ({ id: 'open', label: t('store.notify.open'), run: () => wm.open('store', { args: { page: 'updates' } }) });

export function tellDailyCheck() {
  if (!has() || !updatePrefs().autoCheck) return;
  const path = [t('apps.store'), t('store.page.updates')].join(direction() === 'rtl' ? ' ← ' : ' → ');
  notify({ app: 'store', title: t('store.notify.dailyTitle'), body: `${t('store.updates.autoHint')} ${t('store.notify.dailyOff', { path })}`, actions: [openUpdates()], sound: false, whole: true, sticky: true });   // stays until answered: the tour opens at the same time
}

// A wrong clock (a Raspberry Pi has no battery for it): no certificate can be checked and the lists don't arrive. It usually
// sets itself from the network in a moment, so the first time only tries again soon; still wrong then, it is said, once,
// with where to set it. The hourly tries go on: once the clock is right, updates come back by themselves.
const CLOCK_AGAIN = 5 * 60 * 1000;
let clockFails = 0, clockTold = false;
function clockWrong(e) {
  clockFails += 1;
  if (clockFails === 1) setTimeout(check, CLOCK_AGAIN);
  if (clockFails < 2 || clockTold) return;
  clockTold = !!notify({
    app: 'store',
    title: t('store.notify.clockTitle'),
    body: e.message,
    actions: [{ id: 'clock', label: t('settings.section.datetime'), run: () => wm.open('settings', { args: { section: 'datetime' } }) }],
    whole: true,
  });
}

// Updates that stopped coming (GitHub #637): a network that blocks or intercepts HTTPS, or one of Debian's servers that doesn't
// answer while lordos.org does. Every hour says the same and nothing breaks, so a person would never know. When more than
// a week has gone by without a check in which every source answered, that is said, with the day of the last one, and
// again each week while it lasts. A check with some sources missing still builds the index, with today's date: `partAt`
// tells that index from a whole one. Any other date of the index is a whole check, also one made by another account.
const STALE = 7 * DAY;
const secs = () => Math.floor(Date.now() / 1000);
let index = 0;                                    // the index's date before the check that runs now
const readIndex = () => { index = lord.pkg.available() ? lord.pkg.lastUpdate() : 0; };
const partial = (line) => parseCode(line)?.code === 'pkg.updatedWithProblems';
// not the sources' fault: another check is running, or the clock (it has its own notice, and no week can be counted with it)
const NOT_SOURCES = ['pkg.busy', 'pkg.clockWrong'];

// every check of this session, the ones asked for by hand too
function noteAnswer(action, ok, line) {
  if (action !== 'pkg-update') return;
  const now = secs(), p = updatePrefs();
  if (ok && !partial(line)) { setUpdatePrefs({ wholeAt: now, partAt: 0, staleAt: 0 }); staleFails = 0; return; }
  const code = parseCode(line)?.code || '';
  if (!ok && (!code.startsWith('pkg.') || NOT_SOURCES.includes(code))) return;
  // a date after now was written with another clock: it says nothing
  const before = [p.wholeAt, index === p.partAt ? 0 : index].filter((x) => x > 0 && x <= now);
  if (ok) readIndex();
  setUpdatePrefs({ wholeAt: before.length ? Math.max(...before) : now, ...(ok ? { partAt: index } : null) });
}

let staleFails = 0;
function sayStale(again) {
  const now = secs(), p = updatePrefs();
  if (!p.autoCheck || !p.wholeAt || now - p.wholeAt <= STALE || (p.staleAt && p.staleAt <= now && now - p.staleAt < STALE)) return;
  // nothing answered: after two weeks off the network may not be up yet, so the first time only tries again soon
  if (again && ++staleFails === 1) { setTimeout(check, CLOCK_AGAIN); return; }
  const id = notify({
    app: 'store',
    title: t('store.notify.staleTitle'),
    body: t('store.notify.staleBody', { date: formatDate(new Date(p.wholeAt * 1000), 'long') }),
    actions: [openUpdates()],
    whole: true,
  });
  if (id) setUpdatePrefs({ staleAt: now });
}

function failed(e) {
  if (e?.code === 'pkg.clockWrong') clockWrong(e);
  else if (e?.code?.startsWith('pkg.') && !NOT_SOURCES.includes(e.code)) sayStale(true);
}

let checking = false;
function check() {
  // No readable package list (a new install, or an update that changed its format): build it now,
  // even with the daily check off, or the Store shows only the LordOS catalog until someone checks.
  const missing = !lord.pkg.available();
  if (checking || !admin.available() || (!missing && !updatePrefs().autoCheck)) return;
  readIndex();
  const age = Date.now() / 1000 - index;
  if (age >= 0 && age < DAY - 600) return;        // a date after now: this clock or that check's was wrong, so it asks
  checking = true;
  admin.run('pkg-update', '', null, { quiet: true })
    .then((line) => { maybeNotify(); if (partial(line)) sayStale(false); }, failed)      // offline or busy: the next hour tries again
    .finally(() => { checking = false; });
}

// Only in a user's desktop session (not the login screen or an isolated app's process).
if (has() && typeof lord.admin !== 'undefined' && typeof lord.greeter === 'undefined') {
  admin.onAnswer(noteAnswer);
  setTimeout(() => { check(); setInterval(check, 3600 * 1000); }, lord.pkg.available() ? 5 * 60 * 1000 : 20 * 1000);
}
