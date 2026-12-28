// macwifimodel.js — the pure part of Broadcom's Wi-Fi driver on a Mac (sdk/macwifi.jsx, server/src/hw/macwifi.h):
// when to ask, and what each step shows. server/tests/macwifi_model_test.mjs.

// what lord.hwinfo.macWifi() says, safe to read
export function macWifiState(raw) {
  const o = raw && typeof raw === 'object' ? raw : {};
  return { match: o.match === true, model: String(o.model || ''), chip: String(o.chip || ''), installed: o.installed === true, active: o.active === true, store: o.store === true };
}

// asked by itself once: only on such a Mac, without the driver, to an administrator, and never again after an answer
export const shouldAsk = (st, prefs, admin) => !!(st.match && !st.installed && admin && !(prefs && prefs.asked));

// The paragraphs of the question, as keys of the shell catalog. b43, the free driver, exists for the older chips only.
export function questionLines(st) {
  return ['shell.macwifi.what', st.store ? 'shell.macwifi.offline' : 'shell.macwifi.online', 'shell.macwifi.closed', 'shell.macwifi.flaws',
    ...(st.chip === 'BCM4360' ? [] : ['shell.macwifi.free']), 'shell.macwifi.remove'];
}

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
