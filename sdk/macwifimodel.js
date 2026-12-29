// macwifimodel.js — the pure part of Broadcom's Wi-Fi driver on a Mac (sdk/macwifi.jsx, server/src/hw/macwifi.h):
// when to ask, and what each step shows. server/tests/macwifi_model_test.mjs.
import { notForIt, kernelNumber } from './driverkernelsmodel.js';

const ID = 'broadcom-sta';               // DKMS's name for it

// What lord.hwinfo.macWifi() says, and on which kernels it is built (lord.hwinfo.driverKernels()), safe to read. kernel: the
// one in use; built: for it; other: the newest other kernel that has it, '' for none; never: there is no driver for this
// kernel yet, so trying again is of no use. unfinished: its installation was cut short, so finishing it may install packages. headers: what it is built with is there for this kernel. gone: to install it from Debian the kernel in use has to be a newer one (its
// headers aren't in the archive any more).
export function macWifiState(raw, dkms = null, gone = false) {
  const o = raw && typeof raw === 'object' ? raw : {};
  const running = String(dkms?.running || '');
  const d = (Array.isArray(dkms?.drivers) ? dkms.drivers : []).find((x) => x && x.id === ID);
  const built = Array.isArray(d?.built) ? d.built : [];
  return {
    match: o.match === true, model: String(o.model || ''), chip: String(o.chip || ''), installed: o.installed === true, unfinished: o.unfinished === true, active: o.active === true, store: o.store === true, headers: o.headers === true,
    kernel: running, built: o.built === true, other: built.filter((k) => k !== running).pop() || '', never: notForIt((d?.why || {})[running]),
    gone: gone === true && o.store !== true,
  };
}

// What the Store's card says and offers: { lines: keys of the shell catalog, vars, act: 'install' | 'rebuild' | 'prepare' | '', remove }
// rebuild: only what is there is built, with a word of its own that can't install anything ("build"); prepare: a package has to be
// installed for it, so it is asked first ("install")
export function cardOf(st) {
  const vars = { model: st.model, chip: st.chip, kernel: kernelNumber(st.kernel), old: kernelNumber(st.other) };
  const say = (lines, act, remove) => ({ lines, vars, act, remove });
  if (!st.installed) return say(['shell.macwifi.what', ...(st.gone ? ['shell.macwifi.updateFirst'] : [])], st.gone ? '' : 'install', false);
  if (st.active) return say(['shell.macwifi.inUse'], '', true);
  if (st.built) return say(['shell.macwifi.restart'], '', true);
  if (st.never) return say([st.other ? 'shell.drivers.now' : 'shell.drivers.nowhere'], '', true);
  const why = st.other ? 'shell.macwifi.notBuiltBut' : 'shell.macwifi.notBuilt';
  if (!st.headers && st.gone) return say([why, 'shell.macwifi.updateFirst'], '', true);
  return say([why], st.headers && !st.unfinished ? 'rebuild' : 'prepare', true);
}

// asked by itself once: only on such a Mac, without the driver, to an administrator, when it can be installed, and never again after an answer
export const shouldAsk = (st, prefs, admin) => !!(st.match && !st.installed && !st.gone && admin && !(prefs && prefs.asked));

// The paragraphs of the question, as keys of the shell catalog. b43, the free driver, exists for the older chips only.
export function questionLines(st) {
  return ['shell.macwifi.what', st.store ? 'shell.macwifi.offline' : 'shell.macwifi.online', 'shell.macwifi.closed', 'shell.macwifi.flaws',
    ...(st.chip === 'BCM4360' ? [] : ['shell.macwifi.free']), 'shell.macwifi.remove'];
}

// The same before "Prepare Driver" installs what is missing: the headers of the kernel in use, or what an installation that was
// cut short had left to do. Then something may still have to be downloaded, or nothing: only root knows.
export const prepareLines = (st) => (st.unfinished ? ['shell.macwifi.finishWhat', st.store ? 'shell.macwifi.offline' : 'shell.macwifi.finishOnline']
  : ['shell.macwifi.prepareWhat', st.store ? 'shell.macwifi.offline' : 'shell.macwifi.online']);

// Root's answer to "build" when something would have to be installed: the question comes then, not an error
export const asksFirst = (e) => !!e && e.code === 'macwifi.askFirst';

// Every text the panels show, by step: [title, detail]. A key of the catalog that isn't there shows its own name, so
// tests/macwifi_model_test.mjs looks each of them up.
export const PANELS = {
  work: ['shell.macwifi.work', 'shell.macwifi.workDetail'],
  removing: ['shell.macwifi.removing', ''],
  ready: ['shell.macwifi.ready', 'shell.macwifi.readyDetail'],
  restart: ['shell.macwifi.installed', 'shell.macwifi.restart'],
  install: ['shell.macwifi.installed', 'shell.macwifi.liveInstall'],
  removed: ['shell.macwifi.removed', 'shell.macwifi.removedDetail'],
  failed: ['shell.macwifi.failed', ''],
};

// The end of the action: 'ready' (it works now), 'restart' (after a restart) or 'install' (the live session: a restart
// would start it again from the medium, without the driver; installing LordOS carries it).
export function outcome(line, live) {
  if (/^macwifi\.ready\b/.test(String(line))) return 'ready';
  return live ? 'install' : 'restart';
}

// "progress unpack 3 20" of the package engine → 0…1 over the whole work: building the driver is most of it and says nothing
export function progressOf(line, was = 0) {
  const m = /^progress (download|unpack|configure) (\d+) (\d+)$/.exec(String(line));
  if (!m || !Number(m[3])) return was;
  const at = { download: [0, 0.2], unpack: [0.2, 0.3], configure: [0.5, 0.45] }[m[1]];
  return Math.max(was, Math.min(0.95, at[0] + at[1] * Math.min(1, Number(m[2]) / Number(m[3]))));
}
