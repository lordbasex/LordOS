// meta.js — what the app keeps about a machine that lord-vm doesn't need: the system it runs (for the card's mark and
// name), notes, whether its guest tools open files (opens: Files' "Open with", openwith.js), what closing its window does (onClose), whether it opens in apps mode (appsMode), the guest's apps for the launcher (guestApps, launcherApps) and whether it keeps this computer awake (keepAwake, read by
// lord.vm.awake too). <machine>/app.json, written by the app as the person; machine.json stays lord-vm's alone.
import { fs, cleanGuestApps } from '@lordos/sdk';
import { cpuWindows, machineProtectedOf, tagsOf, cleanPortNotes } from './model.js';

// dir → { key, meta }: the library reads it every 1.5 s. key is the file's mtime, ctime and size together: a timestamp
// alone can repeat for two writes (a file system with whole-second times, two writes in one clock tick), and the cache
// then kept the older contents (GitHub #267)
const cache = new Map();
const statKey = (st) => (st ? `${st.mtime}/${st.ctime}/${st.size}` : '');

// Is the machine in dir a protected one (model.js machineProtectedOf: the anonymity profile)? entry: its lord.vm.list()
// entry when the caller has it (read here otherwise); homeProtected: its own window is protected already. The only way
// Machines asks, so its window, its apps-mode windows and its card can't disagree.
export function isProtectedMachine(dir, entry = null, homeProtected = false) {
  let e = entry;
  if (!e) { try { e = typeof lord !== 'undefined' && lord.vm ? lord.vm.list().find((x) => x.dir === dir) || null : null; } catch (err) { e = null; } }
  return machineProtectedOf(e, readMeta(dir), homeProtected);
}

export function readMeta(dir) {
  let st = null;
  try { st = fs.stat(`${dir}/app.json`); } catch (e) { return {}; }
  const key = statKey(st);
  const hit = cache.get(dir);
  if (hit && key && hit.key === key) return hit.meta;
  const meta = parseMeta(dir);
  cache.set(dir, { key, meta });
  return meta;
}

// app.json read and checked, never from the cache; {} when it is missing or isn't JSON
function parseMeta(dir) {
  let meta = {};
  try {
    const j = JSON.parse(fs.read(`${dir}/app.json`));
    if (j && typeof j === 'object') {
      if (typeof j.os === 'string' && /^[a-z]{1,16}$/.test(j.os)) meta.os = j.os;
      if (typeof j.osName === 'string') meta.osName = j.osName.slice(0, 40);
      if (typeof j.notes === 'string') meta.notes = j.notes.slice(0, 4000);
      // the forwarded ports' comments (Configure → Network, GitHub #488): { "tcp:2222": "SSH" }, checked again on every read
      if (j.portNotes && typeof j.portNotes === 'object') meta.portNotes = cleanPortNotes(j.portNotes);
      if (['ask', 'suspend', 'shutdown', 'keep'].includes(j.onClose)) meta.onClose = j.onClose;
      if (typeof j.keepAwake === 'boolean') meta.keepAwake = j.keepAwake;
      // Configure → Startup and shutdown: close the window when the machine stops (GitHub #267). Not read back before
      // 0.8.9.6.3, so the switch fell back to off at once and every other write dropped it
      if (typeof j.closeOnStop === 'boolean') meta.closeOnStop = j.closeOnStop;
      // "Pause while I'm away" (Configure → Startup and shutdown, model.js): the same mistake, the switch never stayed on
      if (typeof j.autoPause === 'boolean') meta.autoPause = j.autoPause;
      // how a clone was made (clone.jsx): kept so writes don't drop it
      if (typeof j.cloneKind === 'string' && /^[a-z]{1,16}$/.test(j.cloneKind)) meta.cloneKind = j.cloneKind;
      if (typeof j.appsMode === 'boolean') meta.appsMode = j.appsMode;      // apps mode (7.2): the machine's window opens in it
      // the profile it was made with: LordOS's ('productivity'…) or the person's own ('u-…', profiles.js)
      if (typeof j.profile === 'string' && /^[a-z][a-z0-9-]{0,31}$/.test(j.profile)) meta.profile = j.profile;
      // keyboard and mouse from its profile (profiles.js): the pointer captured when the window is in front (and on a click
      // in its picture) or automatic, LordOS's shortcuts asked for or never taken. Capturing in full screen is machine.json's
      // capture_fullscreen (Configure, lord.vm.set), never kept here
      if (j.input && typeof j.input === 'object') {
        meta.input = { mouse: j.input.mouse === 'capture' ? 'capture' : 'auto', shortcuts: j.input.shortcuts === 'never' ? 'never' : 'ask' };
      }
      if (typeof j.cloneOf === 'string' && /^[0-9a-f-]{36}$/.test(j.cloneOf)) meta.cloneOf = j.cloneOf;
      if (typeof j.importedFrom === 'string') meta.importedFrom = j.importedFrom.slice(0, 1024);
      if (typeof j.transferSetup === 'boolean') meta.transferSetup = j.transferSetup;   // set up the transfer folder once (Windows)
      // the snapshot "Fresh install" still to take when its unattended install ends (assistant.jsx, vmwindow.jsx)
      if (typeof j.freshSnap === 'boolean') meta.freshSnap = j.freshSnap;
      // a template (5.1): kept as it is, new machines are made from it (the library's Templates chip)
      if (typeof j.template === 'boolean') meta.template = j.template;
      // Configure → General: the card's own color (a key of systems.js COLOR_HEX, its mark then the name's first letter) and its tags
      if (typeof j.color === 'string' && /^[a-z]{3,8}$/.test(j.color)) meta.color = j.color;
      if (Array.isArray(j.tags)) meta.tags = tagsOf(j.tags);
      // the LordOS tools brought up to date by themselves (Configure → Agent); absent: Machines settings' default
      if (typeof j.toolsAuto === 'boolean') meta.toolsAuto = j.toolsAuto;
      // its guest tools open files sent from Files' "Open with" (7.3): 'windows' (the system they said), or false
      if (j.opens === 'windows' || j.opens === 'other' || j.opens === false) meta.opens = j.opens;
      // the vCPUs chosen from the recommendation while it ran ("Use N", Configure → CPU & memory): set by startPrep
      // (ui.jsx) with lord-vm --set before its next start
      if (Number.isInteger(j.nextVcpus) && j.nextVcpus >= 1 && j.nextVcpus <= 64) meta.nextVcpus = j.nextVcpus;
      // the guest's apps as apps mode last listed them (6.12: the launcher shows them while the machine is off), cleaned
      // again on every read (sdk/guestappsmodel.js: untrusted text from the guest), and whether the launcher shows them
      if (Array.isArray(j.guestApps)) meta.guestApps = cleanGuestApps(j.guestApps);
      if (typeof j.launcherApps === 'boolean') meta.launcherApps = j.launcherApps;
    }
  } catch (e) { meta = {}; }
  return meta;
}

// The patch goes over app.json as it is on the disk now, never over the cache: a cached copy older than the file (see
// above) written back undid the last change, the switch that "can't be turned off" of GitHub #267
export function writeMeta(dir, patch) {
  const next = { ...parseMeta(dir), ...patch };          // {} when there is no app.json yet
  try { fs.write(`${dir}/app.json`, JSON.stringify(next, null, 2)); cache.delete(dir); return true; } catch (e) { return false; }
}

// what its vCPUs used (<machine>/cpu-usage.json, written by lord-vm while it runs: model.js cpuWindows), read again only
// when it changed
const cpuCache = new Map();      // dir → { mtime, windows }
export function readCpuUse(dir) {
  let st = null;
  try { st = fs.stat(`${dir}/cpu-usage.json`); } catch (e) { return []; }
  if (!st) return [];
  const hit = cpuCache.get(dir);
  if (hit && hit.mtime === st.mtime) return hit.windows;
  let windows = [];
  try { windows = cpuWindows(fs.read(`${dir}/cpu-usage.json`)); } catch (e) { windows = []; }
  cpuCache.set(dir, { mtime: st.mtime, windows });
  return windows;
}
