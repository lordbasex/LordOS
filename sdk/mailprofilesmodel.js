// mailprofilesmodel.js — Mail's profiles and per-account notifications, the pure part (server/tests/mail_profiles_model_test.mjs;
// Mail roadmap stage 1, docs/MAIL.md "Profiles").
//
// A profile is a named group of accounts ("Work", "Home") with its own notification switch. They live in Mail's accounts
// file (display fields, no secret, no security meaning): cfg.profiles = [{ id, name, accts: [account ids], notify }] and
// cfg.profile = the active one's id ('' or missing: every account). While a profile is active Mail shows only its
// accounts, and only they notify, when the profile's switch is on. Each account also has its own switch
// (account.notify === false: never), under Mail's global one (cfg.notify === false: none).
//
//   profilesOf(cfg)                 the profiles, cleaned (unknown accounts dropped, at most MAX_PROFILES)
//   activeProfile(cfg)              the active profile, or null
//   scopeAccounts(cfg)              the active profile's account ids, or null for every account
//   addProfile(cfg, name, accts)    → { cfg, id }
//   updateProfile(cfg, id, patch)   name, accts, notify
//   removeProfile(cfg, id)          (the active one: back to every account)
//   switchProfile(cfg, id)          '' for every account
//   notifyAllowed(cfg, acctId)      should new mail of that account notify?

export const MAX_PROFILES = 12;
export const PROFILE_NAME_MAX = 60;

const idOk = (s) => typeof s === 'string' && /^[a-z0-9-]{1,40}$/.test(s);
const mailIds = (cfg) => new Set((Array.isArray(cfg?.accounts) ? cfg.accounts : []).filter((a) => a && a.id != null).map((a) => String(a.id)));

export function profilesOf(cfg) {
  const raw = Array.isArray(cfg?.profiles) ? cfg.profiles : [];
  const known = mailIds(cfg);
  const out = [], seen = new Set();
  for (const p of raw) {
    if (!p || !idOk(p.id) || seen.has(p.id) || out.length >= MAX_PROFILES) continue;
    seen.add(p.id);
    const name = String(p.name || '').trim().slice(0, PROFILE_NAME_MAX);
    const accts = [...new Set((Array.isArray(p.accts) ? p.accts : []).map(String))].filter((id) => known.has(id));
    out.push({ id: p.id, name, accts, notify: p.notify !== false });
  }
  return out;
}

export function activeProfile(cfg) {
  const id = cfg?.profile;
  return id ? profilesOf(cfg).find((p) => p.id === id) || null : null;
}

export const scopeAccounts = (cfg) => { const p = activeProfile(cfg); return p ? p.accts : null; };

function newId(list) {
  for (let i = 1; ; i++) { const id = `p${i}`; if (!list.some((p) => p.id === id)) return id; }
}

const withProfiles = (cfg, list, extra = {}) => ({ ...cfg, profiles: list, ...extra });

export function addProfile(cfg, name, accts = []) {
  const list = profilesOf(cfg);
  if (list.length >= MAX_PROFILES) return { cfg, id: null };
  const id = newId(list);
  const known = mailIds(cfg);
  const p = { id, name: String(name || '').trim().slice(0, PROFILE_NAME_MAX), accts: [...new Set(accts.map(String))].filter((x) => known.has(x)), notify: true };
  return { cfg: withProfiles(cfg, [...list, p]), id };
}

export function updateProfile(cfg, id, patch = {}) {
  const known = mailIds(cfg);
  const list = profilesOf(cfg).map((p) => {
    if (p.id !== id) return p;
    const n = { ...p };
    if (typeof patch.name === 'string') n.name = patch.name.trim().slice(0, PROFILE_NAME_MAX);
    if (Array.isArray(patch.accts)) n.accts = [...new Set(patch.accts.map(String))].filter((x) => known.has(x));
    if (typeof patch.notify === 'boolean') n.notify = patch.notify;
    return n;
  });
  return withProfiles(cfg, list);
}

export function removeProfile(cfg, id) {
  const list = profilesOf(cfg).filter((p) => p.id !== id);
  return withProfiles(cfg, list, cfg?.profile === id ? { profile: '' } : {});
}

export function switchProfile(cfg, id) {
  const ok = !id || profilesOf(cfg).some((p) => p.id === id);
  return ok ? { ...cfg, profile: id || '' } : cfg;
}

export function notifyAllowed(cfg, acctId) {
  if (cfg?.notify === false) return false;
  const a = (Array.isArray(cfg?.accounts) ? cfg.accounts : []).find((x) => x && String(x.id) === String(acctId));
  if (a && a.notify === false) return false;
  const p = activeProfile(cfg);
  if (!p) return true;
  return p.notify && p.accts.includes(String(acctId));
}
