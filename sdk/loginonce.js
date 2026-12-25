// loginonce.js — what starts with the session starts once per session (docs/SESSIONS.md, "What starts at login").
//
// This JavaScript starts again at every theme switch (and when the interface starts again after a crash): the same
// session. lord-server keeps the list still to start (lord.login, server/src/loginonce.c), outside settings.json and
// anything an app or a community theme can write or read, and forgets it when the session ends.
//
//   loginItems(kind, ids)   the session's list for kind ('apps', 'machines'): ids, if this session has none yet. Returns
//                           next(): the next id to start, taken off the list, or null. Call it at login with an empty
//                           list too: an app turned on later must wait for the next login, not for a theme switch
//   loginFirst(kind)        true the first time in this session ('kvm', 'firewall')
//
// The caller starts an id only if the person's own list still has it. Without lord.login (tests), once per context.
const local = new Map();
const fallback = {
  begin: (kind, ids) => { if (local.has(kind)) return false; local.set(kind, [...(ids || [])]); return true; },
  next: (kind) => (local.get(kind) || []).shift() ?? null,
};
const native = () => (typeof lord !== 'undefined' && lord.login && typeof lord.login.begin === 'function' ? lord.login : fallback);

export function loginItems(kind, ids) {
  const n = native();
  n.begin(kind, (Array.isArray(ids) ? ids : []).filter((x) => typeof x === 'string'));
  return () => n.next(kind);
}
export const loginFirst = (kind) => native().begin(kind, []) === true;
