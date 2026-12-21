// rc2_low_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): the three Low findings of the 0.8.10.2 RC2
// QA round, drawn over the stub lord (texts are keys). Prints "ok <name>" or "FAIL <name> <detail>".
//   RC2-01  About credits LordOS's Android image only where Android is installed or offered (androidSys.offered)
//   RC2-02  Store → Apps LordOS → Disk Formats: the licence page's heading is the item's own name (look.title, not the
//           catalog's English "Disk Formats"); the package page leaves out an unknown size ("0 B") and, in a language
//           other than English, the package's English text
//   RC2-03  Calendar and Reminders say the keyring is locked (lord-maild's status cache: 'locked') and stop saying it
//           once it opens
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import { androidSys, refreshAndroidSys, pimCache, pimRev, calendars, calendarEvents, reminders } from '../../sdk/index.js';
import { locale } from '../../sdk/i18n.js';
import About from '../../apps/about/index.jsx';
import { AiDetail } from '../../apps/store/ai.js';
import Calendar from '../../apps/calendar/index.jsx';
import Reminders from '../../apps/reminders/index.jsx';
import { CalendarSheet } from '../../apps/calendar/editor.jsx';

const { parents, texts, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 20)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const shown = (label) => [...texts].some(([id, s]) => s === label && inTree(id));
const shownLike = (re) => [...texts].some(([id, s]) => re.test(String(s)) && inTree(id));
globalThis.lord.getLayout = () => [0, 0, 1000, 700];
const mount = async (App, id, props = {}) => {
  rt.render(h(rt.View, { style: { width: 1000, height: 700 } }, h(AppWindowContext.Provider, { value: { id, args: {}, focused: true } }, h(App, props))));
  await flush();
};
const unmount = async () => { rt.render(h(rt.View, null)); await flush(); };
const which = process.env.RC2_PART || 'all';

// ---- RC2-01: About ----
if (which === 'all' || which === 'about') {
  globalThis.lord.system = new Proxy({ info: () => ({ user: 'demo', hostname: 'demo-pc', os: 'Debian GNU/Linux 13', kernel: '6.12', arch: 'x86_64', cpu: 'Demo CPU', cores: 4, memTotalKB: 8e6, memAvailableKB: 4e6, uptime: 600, version: '0.8.10.2' }), cpuTimes: () => [100, 50] },
    { get: (o, k) => (k in o ? o[k] : () => undefined) });
  refreshAndroidSys();
  await mount(About, 'about-1');
  check('RC2-01 about: no Android credit without Android (not installed, not offered)', !shown('about.creditsAndroid') && !androidSys.get().offered);
  check('RC2-01 about: the other credits are there', shown('about.credits') && shown('about.trademarks'));
  // offered: lordos-bridge-android in a configured source (lord.android.store.available())
  globalThis.lord.android = { state: () => ({ installed: false }), store: { available: () => true } };
  refreshAndroidSys();
  await flush();
  check('RC2-01 about: the credit once Android is offered', shown('about.creditsAndroid'));
  globalThis.lord.android = { state: () => ({ installed: true, images: true }), store: { available: () => false } };
  refreshAndroidSys();
  await flush();
  check('RC2-01 about: the credit while Android is installed', shown('about.creditsAndroid'));
  globalThis.lord.android = undefined;
  refreshAndroidSys();
  await flush();
  check('RC2-01 about: gone again once it is not', !shown('about.creditsAndroid'));
  await unmount();
}

// ---- RC2-02: Store → Disk Formats ----
if (which === 'all' || which === 'store') {
  locale.set({ lang: 'es', region: 'AR' });
  const look = { title: 'Formatos de disco', summary: 'Abre y formatea discos', open: null, removeBlocked: () => '' };
  globalThis.lord.pkg = undefined;
  await mount(AiDetail, 'store-1', { pkg: 'lordos-disk-formats', look });
  check('RC2-02 store: the licence page is headed by the item\'s own name', shown('Formatos de disco'), [...texts.values()].slice(0, 6).join(' | '));
  check('RC2-02 store: not by the catalog\'s English name', !shown('Disk Formats'));
  check('RC2-02 store: it is the licence page', shown('store.formats.label') && shown('store.formats.allow'));
  await unmount();
  const DESC = 'Mounts and formats NTFS, exFAT, FAT and HFS+ volumes on the desktop.';
  const info = { name: 'lordos-disk-formats', installed: '0.8.10.1', version: '0.8.10.1', installedSize: 0, description: DESC, summary: 'disk formats for LordOS Files and Disks', suite: 'stable' };
  globalThis.lord.pkg = new Proxy({ available: () => true, info: (n) => (n === 'lordos-disk-formats' ? info : null), plan: () => ({ ok: true, items: [] }) },
    { get: (o, k) => (k in o ? o[k] : () => undefined) });
  await mount(AiDetail, 'store-2', { pkg: 'lordos-disk-formats', look });
  check('RC2-02 store: the installed page shows the item\'s name and summary', shown('Formatos de disco') && shown('Abre y formatea discos'));
  check('RC2-02 store: no "0 B" for a package that declares no size', !shownLike(/^0\s?B$/) && !shown('store.info.size'));
  check('RC2-02 store: no English package text in Spanish', !shown(DESC));
  await unmount();
  locale.set({ lang: 'en', region: 'US' });
  info.installedSize = 4 * 1024 * 1024;
  await mount(AiDetail, 'store-3', { pkg: 'lordos-disk-formats', look });
  check('RC2-02 store: in English the package text is there', shown(DESC));
  check('RC2-02 store: a declared size is shown', shown('store.info.size'));
  await unmount();
  globalThis.lord.pkg = undefined;
}

// ---- RC2-03: Calendar and Reminders while the keyring is locked ----
if (which === 'all' || which === 'calendar' || which === 'reminders') {
  calendars.list = async () => [{ id: 'local-1', name: 'Personal', color: '#007aff', kind: 'local', events: true, todos: true }];
  calendarEvents.range = async () => [];
  reminders.items = async () => [];
  pimCache.graceMs = 0;
  let locked = true;
  pimCache.locked = async () => locked;
  for (const [name, App, ns] of [['calendar', Calendar, 'calendar'], ['reminders', Reminders, 'reminders']]) {
    if (which !== 'all' && which !== name) continue;
    locked = true;
    await mount(App, `${name}-1`);
    await flush();
    check(`RC2-03 ${name}: says its data is encrypted while the keyring is locked`, shown(`${ns}.lockedTitle`) && shown(`${ns}.lockedHint`));
    locked = false;
    pimRev.set((v) => v + 1);            // the unlock reaches the apps as pim-changed
    await flush();
    check(`RC2-03 ${name}: the note goes once the keyring opens`, !shown(`${ns}.lockedTitle`));
    await unmount();
    locked = false;
    await mount(App, `${name}-2`);
    check(`RC2-03 ${name}: no note with the keyring open`, !shown(`${ns}.lockedTitle`));
    await unmount();
  }
  // a refused save says why: the keyring text while locked, the usual one otherwise
  if (which === 'all' || which === 'calendar') {
    calendars.update = async () => { throw Object.assign(new Error('write'), { code: 'write' }); };
    for (const [lk, key] of [[true, 'calendar.lockedSave'], [false, 'calendar.saveFailed']]) {
      locked = lk;
      await mount(CalendarSheet, `calendar-sheet-${lk}`, { cal: { id: 'local-1', name: 'Personal', color: '#007aff' }, onClose: () => {} });
      __lordKey(0, 1, 'Enter', 'Enter', '', 0); __lordKey(0, 0, 'Enter', '', '', 0);
      await flush();
      check(`RC2-03 calendar: a refused save while ${lk ? 'locked' : 'open'} says ${key}`, shown(key), [...texts.values()].filter((x) => /calendar\./.test(x)).slice(-6).join(' | '));
      await unmount();
    }
  }
}
process.exit(0);
