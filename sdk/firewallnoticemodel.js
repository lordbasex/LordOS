// firewallnoticemodel.js — is there something to say about the firewall? Pure: server/tests/firewallnotice_test.mjs.
//
// saved: what the person chose that only lord-netperm can enforce: a rule, a blocked permission ("No internet"…), a
// blocklist, or "Deny" for everything without a rule. A trusted app alone blocks nothing.
export function savedRules({ state, ruleApps, lists }) {
  if (!state || state.mode === 'off') return false;            // turned off on purpose: nothing is missing
  return state.mode === 'deny' || (ruleApps || []).length > 0
    || Object.values(state.restricted || {}).some((f) => Array.isArray(f) && f.length > 0)
    || (lists?.lists || []).some((l) => l.on);
}
// status: lord.fw.status(). 'bpf': the service said BPF is off; 'daemon': nobody answers; '?': connected and
// nothing said yet (lord.fw's first answer after it connects); '' in force, or there is no lord.fw.
export function notInForce(status) {
  if (!status) return '';
  if (!status.daemon) return 'daemon';
  return status.bpf === false ? 'bpf' : status.bpf === true ? '' : '?';
}
