// admin.js — administration actions through the server's privileged helper
// (server/src/admin.c). Closed list: region, time zone, languages, packages, network and VPN (the
// `actions` table in admin.c). The non-network ones only work if the session user
// is an administrator (sudo group). Several can run at once.
//
//   await admin.run('locale-gen', 'pt_BR.UTF-8', (line) => showProgress(line))
//   await admin.sent(lord.users.setPassword(name, h1, h2, h0))   // a request a native sent itself (secret fields)
//   const off = admin.onEvent((text) => ...)    // unsolicited notices: "net link eth0 up"...
//   admin.onAnswer((action, ok, text) => ...)   // how every request of this process ended, whoever made it (not its argument)
//
// An ERR reply is a code line (server/src/errcode.h): the promise rejects with an Error whose
// message is already translated (t('errors.<code>')) and that carries .code and .params. OK and
// LOG texts arrive as sent; show a status code line with statusText() (sdk/errors.js).
import { createStore } from './store.js';
import { codeError } from './errors.js';
import { savesPending, afterSaves } from './fs.js';
import { onDisk } from './savesmodel.js';

const pending = new Map();              // id → { action, arg, onLog, resolve, reject }
const eventListeners = new Set();
const answerListeners = new Set();
// The most recent visible action (to show progress): { action, arg, log: [] } or null.
export const adminBusy = createStore(null);

function refreshBusy() {
  const last = [...pending.values()].filter((p) => !p.quiet).pop();
  adminBusy.set(last ? { action: last.action, arg: last.arg, log: last.log } : null);
}

globalThis.__lordAdmin = (id, kind, text) => {
  if (id === 0) {
    for (const fn of eventListeners) { try { fn(text); } catch (e) { console.log(`admin.onEvent: ${e}`); } }
    return;
  }
  const p = pending.get(id);
  if (!p) return;
  // PROGRESS <n> (wallpaper-get, studio-bg-get): a line of progress like LOG, never the action's answer. Before 0.8.9.6.2
  // it ended the request as an error whose text was the first percent ("0"): the file still downloaded, but "Download
  // and use" never got to use it.
  if (kind === 'LOG' || kind === 'PROGRESS') {
    if (kind === 'PROGRESS') text = `PROGRESS ${text}`;
    p.onLog?.(text);
    p.log = [...p.log, text].slice(-200);
    if (!p.quiet) refreshBusy();
    return;
  }
  pending.delete(id);
  refreshBusy();
  for (const fn of answerListeners) { try { fn(p.action, kind === 'OK', text); } catch (e) { console.log(`admin.onAnswer: ${e}`); } }
  if (kind === 'OK') p.resolve(text); else p.reject(codeError(text));
};

const agentInput = () => { try { return !!lord.hands?.injecting?.(); } catch (e) { return true; } };
export const admin = {
  available: () => lord.admin.available(),
  // quiet: not shown as "in progress" (quick queries, such as the network state).
  // Ejecting or unmounting waits for the files being written to a disk (a minute at most: then the disk is said to be in use).
  // An AI agent's input: its request goes at once and is refused; one from a timer its click set stays the agent's (savesmodel.js).
  run(action, arg = '', onLog, opts = {}) {
    if ((action === 'disk-eject' || action === 'disk-unmount') && savesPending(onDisk) && !agentInput()) {
      return afterSaves(onDisk, () => admin.request(action, arg, onLog, opts));
    }
    return admin.request(action, arg, onLog, opts);
  },
  request(action, arg = '', onLog, { quiet = false } = {}) {
    return new Promise((resolve, reject) => {
      const id = lord.admin.request(action, String(arg));
      if (!id) { reject(codeError('admin.unavailable')); return; }
      pending.set(id, { action, arg: quiet ? '' : arg, onLog, resolve, reject, quiet, log: [] });   // quiet: may carry a password
      if (!quiet) refreshBusy();
    });
  },
  // A request a native already sent (it returned the id; 0: not sent): the natives that put the request together
  // themselves from a secret field's text, which never is in JavaScript (lord.users.setPassword, docs/TEXT-INPUT-SECRET.md).
  // Its answer arrives like any other. Never shown as "in progress": it carries a password.
  // onLog: its LOG and PROGRESS lines, as run's (the installer's job).
  sent(id, action = '', onLog) {
    return new Promise((resolve, reject) => {
      if (!(id > 0)) { reject(codeError('admin.unavailable')); return; }
      pending.set(id, { action, arg: '', onLog, resolve, reject, quiet: true, log: [] });
    });
  },
  onEvent(fn) { eventListeners.add(fn); return () => eventListeners.delete(fn); },
  onAnswer(fn) { answerListeners.add(fn); return () => answerListeners.delete(fn); },
  busy: adminBusy,
};
