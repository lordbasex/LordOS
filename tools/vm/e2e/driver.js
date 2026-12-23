// driver.js — test-only: bundled into themes/default/theme.vm-e2e.bundle.js by build-e2e.mjs, never into a release.
// Lets the bench (lc.py, as the session user) run a command in a real headless session through the same SDK the
// interface uses, with no new channel into lord-server (the Cloud bench's approach): it writes ~/.e2e/cmd-<n>.js, the
// body of an async function; this polls for it with lord.fs, runs it with { lord, wm, admin, launchApp, sleep, log }
// and writes ~/.e2e/out-<n>.json: { ok, value } or { ok: false, error }. Also in scope: mh (machines/probe.js: what is on
// screen, by text) and sdk (@lordos/sdk, the same instances the apps use); files: Files' own modules (its tags, its settings), and safes.
import { windows, wm as shellWm, createDesktop, setActiveDesktop } from '../../../sdk/windows.js';
import { launchApp } from '../../../sdk/apps.js';
import { admin } from '../../../sdk/admin.js';
import * as sdk from '../../../sdk/index.js';
import * as filesOps from '../../../apps/files/ops.js';
import * as filesPrefs from '../../../apps/files/prefs.js';
import * as filesArchive from '../../../apps/files/archive.js';
import { safes } from '../../../sdk/safe.js';

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const AsyncFunction = Object.getPrototypeOf(async () => {}).constructor;
// the shell's own calls for a window (minimize, focus, another desktop), as the person's clicks make them
const wm = {
  windows: () => windows.get().map((w) => ({ id: w.id, app: w.appId || w.app, title: w.title, x: w.x, y: w.y, w: w.w, h: w.h, minimized: w.minimized, desktop: w.desktop, pip: w.pip || null, guest: w.args?.guest || null })),
  minimize: (id) => shellWm.minimize(id),
  toggleMaximize: (id) => shellWm.toggleMaximize(id),
  focus: (id) => shellWm.focus(id),
  moveToDesktop: (id, d) => shellWm.moveToDesktop(id, d),
  createDesktop: () => createDesktop(),
  setActiveDesktop: (d) => setActiveDesktop(d),
  // a window opened or moved as the app or the person would (apps mode's bench: a machine's window, a guest's window dragged)
  open: (app, opts) => shellWm.open(app, opts),
  move: (id, x, y) => shellWm.move(id, x, y),
  resize: (id, w, h) => shellWm.resize(id, w, h),
  setFrame: (id, f) => shellWm.setFrame(id, f),
  close: (id) => shellWm.close(id),
};

function start() {
  if (typeof lord === 'undefined' || !lord.fs) return;
  const dir = `${lord.fs.home()}/.e2e`;
  let n = 1;
  const runOne = async (id, src) => {
    const mine = [];
    const log = (...a) => { mine.push(a.map((x) => (typeof x === 'string' ? x : JSON.stringify(x))).join(' ')); };
    let out;
    try {
      const fn = new AsyncFunction('lord', 'wm', 'admin', 'launchApp', 'sleep', 'log', 'mh', 'sdk', 'files', 'safes', src);
      const value = await fn(lord, wm, admin, launchApp, sleep, log, globalThis.mh || null, sdk, { ...filesOps, ...filesPrefs, ...filesArchive }, safes);
      out = { ok: true, value: value === undefined ? null : value, logs: mine };
    } catch (e) {
      out = { ok: false, error: String((e && (e.code || e.message)) || e), detail: e && e.stack ? String(e.stack) : null, logs: mine };
    }
    // on fsasync's worker: under a busy disk (QA ws174 on a Raspberry Pi during an SD copy) a sync write held the
    // interface 2–8 s in mkstemp for every command the bench sent
    const done = typeof lord.fs.writeAsync === 'function' ? sdk.fs.writeAsync : async (p, d) => lord.fs.write(p, d);
    try { await done(`${dir}/out-${id}.json`, JSON.stringify(out)); } catch (e) { /* the bench times out */ }
  };
  const tick = () => {
    for (;;) {
      let src = null;
      try { src = lord.fs.read(`${dir}/cmd-${n}.js`); } catch (e) { src = null; }
      if (src == null) break;
      // (a change of style or a new session starts this again: what has its answer already isn't run twice)
      let done = false;
      try { done = !!lord.fs.stat(`${dir}/out-${n}.json`); } catch (e) { done = false; }
      if (done) { n++; continue; }
      runOne(n++, src);
    }
    setTimeout(tick, 200);
  };
  setTimeout(tick, 500);
}
start();
