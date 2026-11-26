// handsvm.js — a machine's windows and Hands (docs/HANDS.md, "A virtual machine"; approved by the maintainer on
// 2026-11-26). Configure → Security, "Hands may use this machine" (machine.json "hands", off by default; never a group's
// member or a machine locked for anonymity: lord.vm.handsAllowed answers from the file, refusing those). While it is off
// the window's content is handsDeny (no agent click, key, read or pixel); lord-server also drops an agent's input to the
// guest and blacks the picture out of an agent's screenshot by itself (ui/js_vm.c). The window says which machine it
// shows (sdk/handsvm.js): windows_context's kind "vm", the banner's "… is using the machine “Ubuntu”".
import { useEffect, useState } from 'react';
import { handsVmRegister, handsVmUnregister, handsVmTouch, handsStatus, useStore, agentOwnsInput } from '@lordos/sdk';

// may Hands use the machine in dir now: never a protected (anonymity) machine's window, and false when it can't be known
export function handsAllowedFor(dir, prot) {
  if (prot || !dir) return false;
  try { return typeof lord !== 'undefined' && !!lord.vm && typeof lord.vm.handsAllowed === 'function' && lord.vm.handsAllowed(dir) === true; } catch (e) { return false; }
}

// the window winId shows the machine in dir (its name); prot: the window is protected. → whether Hands may use it, read
// again every 2 s while an agent is connected (a change saved in Configure counts at once)
export function useHandsVm(winId, dir, name, prot) {
  const [ok, setOk] = useState(() => handsAllowedFor(dir, prot));
  const st = useStore(handsStatus);
  const active = (st.clients || []).some((c) => c.state === 'granted');
  useEffect(() => {
    const read = () => { const x = handsAllowedFor(dir, prot); setOk((y) => (y === x ? y : x)); };
    read();
    if (!active) return undefined;
    const t = setInterval(read, 2000);
    return () => clearInterval(t);
  }, [dir, prot, active]);
  useEffect(() => { handsVmRegister(winId, { name, allowed: ok }); }, [winId, name, ok]);
  useEffect(() => () => handsVmUnregister(winId), [winId]);
  return ok;
}

// the window's guest got input: the banner names the machine when it was the agent's
export const touchHands = (winId) => handsVmTouch(winId);
// what runs now is an AI agent's doing, deferred or not (sdk/handsvm.js agentOwnsInput: sticky, fail closed)
export { agentOwnsInput };
// the input being handled now is an AI agent's (lord.hands.injecting): it never captures the mouse
export function agentInput() {
  try { return typeof lord !== 'undefined' && !!lord.hands && lord.hands.injecting() === true; } catch (e) { return false; }
}
