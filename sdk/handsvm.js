// handsvm.js — Hands and virtual machines (docs/HANDS.md, "A virtual machine"; approved by the maintainer on 2026-11-26).
//
// A machine's windows (Machines' window, its other displays, its apps-mode windows) say here which machine they show and
// whether Hands may use it (Configure → Security, "Hands may use this machine": machine.json "hands", lord.vm.handsAllowed;
// never a group's member or a machine locked for anonymity). The shell (sdk/hands.jsx) reads it for windows_context
// (kind "vm", the machine's name), for the keys' gate (a machine Hands may not use takes no agent key) and for the banner
// ("… is using the machine “Ubuntu”"). The window itself is handsDeny while Hands may not use it, and lord-server drops
// an agent's input to its guest and blacks its picture out of an agent's screenshot natively too (ui/js_vm.c).
import { createStore } from './store.js';

const vms = new Map();                         // window id → { name, allowed }

const clip = (s) => String(s == null ? '' : s).replace(/[\u0000-\u001f\u007f‪-‮⁦-⁩]/g, ' ').trim().slice(0, 80);

export function handsVmRegister(winId, { name, allowed } = {}) {
  if (typeof winId !== 'string' || !winId) return;
  vms.set(winId, { name: clip(name), allowed: allowed === true });
}
export function handsVmUnregister(winId) { vms.delete(winId); }
// the machine a window shows, or null: { name, allowed }
export const handsVmOf = (winId) => (typeof winId === 'string' && vms.has(winId) ? vms.get(winId) : null);
// a machine's window Hands may not use: no agent key while it is in front
export const handsVmDenied = (winId) => { const v = handsVmOf(winId); return !!v && !v.allowed; };

// what runs now is an AI agent's doing, deferred or not (lord.hands.agentOwnsInput: hands_agent_owns_input, sticky until
// the person's own click or key). Fail closed: when it can't be told (no lord.hands, an older lord-server, an error), it
// counts as the agent's
export function agentOwnsInput() {
  try { return !(typeof lord !== 'undefined' && !!lord.hands && typeof lord.hands.agentOwnsInput === 'function' && lord.hands.agentOwnsInput() === false); } catch (e) { return true; }
}

// the machines' library ($HOME/Machines, links followed; lord.vm.inLibrary): Files and the file picker keep it out of an
// AI agent's reach (handsDeny), so it is never a way around a machine's switch
export function inMachinesLibrary(path) {
  if (typeof path !== 'string' || !path) return false;
  try { return typeof lord !== 'undefined' && !!lord.vm && typeof lord.vm.inLibrary === 'function' && lord.vm.inLibrary(path) === true; } catch (e) { return false; }
}

// the machine the agent's last input action went to (its name), or null: the banner names it
export const handsVmTarget = createStore(null);
let touched = null;
const injecting = () => { try { return typeof lord !== 'undefined' && !!lord.hands && lord.hands.injecting() === true; } catch (e) { return false; } };
// a machine's window got input: when it is the agent's (lord.hands.injecting), the call that sent it targeted that machine
export function handsVmTouch(winId) {
  if (!injecting()) return;
  const v = handsVmOf(winId);
  if (v && v.allowed) touched = v.name || null;
}
// the input calls of the log's closed words (hands/hands.c hands_call_word)
const INPUT_CALLS = new Set(['pointer', 'scroll', 'key', 'type', 'set-value']);
// one of the agent's calls ended (its log line, "hands: <kind> <call> …"): an input call names the machine it touched,
// or none; keys and typing go to the window in front (front: its id), so a machine's window there that Hands may use
// is the one they went to
export function handsVmCallEnded(line, front) {
  const m = /^hands: [a-z]+ ([a-z-]+)/.exec(String(line || ''));
  if (!m || !INPUT_CALLS.has(m[1])) return;
  const ok = / ok$/.test(String(line));
  const fv = ok && (m[1] === 'key' || m[1] === 'type') ? handsVmOf(front) : null;
  const name = touched || (fv && fv.allowed ? fv.name || null : null);
  touched = null;
  if (handsVmTarget.get() !== name) handsVmTarget.set(name);
}
// every agent stopped: the banner is gone, and so is its machine
export function handsVmReset() { touched = null; if (handsVmTarget.get() !== null) handsVmTarget.set(null); }
