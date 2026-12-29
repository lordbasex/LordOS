// updates.js — updating LordOS in place (docs/UPDATES.md).
//
//   lordosUpdate(lang)   { installed, version, available, size, notes } of the lordos package, or null
//   lordosUpdateWaiting() true when the last check found a newer lordos package
//   restartNeeded()      null, or { packages: [...] } when an installed update needs a restart
//   tellDailyCheck()     once, at a person's first start: a notification saying the daily check exists and how to turn it off
//   updatePrefs()        { autoCheck } (settings.json "updates"); setUpdatePrefs({ autoCheck })
//
// The packages come from the signed LordOS repository on lordos.org (and Debian's), through our own
// package engine (lord.pkg, admin.run('pkg-update' | 'pkg-install' | 'pkg-upgrade')). The optional
// daily check only downloads the signed lists and notifies; it never installs anything.
import { settings } from './settings.js';
import { admin } from './admin.js';
import { notify } from './notify.js';
import { t, direction } from './i18n.js';
import { wm } from './windows.js';
import { lordosVersion } from './system.js';

const has = () => typeof lord !== 'undefined' && !!lord.pkg && typeof lord.pkg.rebootRequired === 'function';

export const UPDATE_DEFAULTS = { autoCheck: true, notified: '' };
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
  setUpdatePrefs({ notified: key });
  const own = ups.find((u) => u.name === 'lordos');
  notify({
    app: 'store',
    title: own ? t('store.notify.lordosTitle', { version: own.to }) : t('store.notify.title', { count: ups.length }),
    body: own ? t('store.notify.lordosBody') : t('store.notify.body'),
    actions: [openUpdates()],
  });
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
let clockFails = 0;
function clockWrong(e) {
  if (e?.code !== 'pkg.clockWrong') return;
  clockFails += 1;
  if (clockFails === 1) setTimeout(check, CLOCK_AGAIN);
  if (clockFails !== 2) return;
  notify({
    app: 'store',
    title: t('store.notify.clockTitle'),
    body: e.message,
    actions: [{ id: 'clock', label: t('settings.section.datetime'), run: () => wm.open('settings', { args: { section: 'datetime' } }) }],
    whole: true,
  });
}

let checking = false;
function check() {
  // No readable package list (a new install, or an update that changed its format): build it now,
  // even with the daily check off, or the Store shows only the LordOS catalog until someone checks.
  const missing = !lord.pkg.available();
  if (checking || !admin.available() || (!missing && !updatePrefs().autoCheck)) return;
  const last = lord.pkg.available() ? lord.pkg.lastUpdate() : 0;
  if (Date.now() / 1000 - last < DAY - 600) return;
  checking = true;
  admin.run('pkg-update', '', null, { quiet: true })
    .then(maybeNotify, clockWrong)      // offline or busy: the next hour tries again
    .finally(() => { checking = false; });
}

// Only in a user's desktop session (not the login screen or an isolated app's process).
if (has() && typeof lord.admin !== 'undefined' && typeof lord.greeter === 'undefined') {
  setTimeout(() => { check(); setInterval(check, 3600 * 1000); }, lord.pkg.available() ? 5 * 60 * 1000 : 20 * 1000);
}
