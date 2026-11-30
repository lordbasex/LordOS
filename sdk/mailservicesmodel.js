// mailservicesmodel.js — what an account syncs (GitHub #241), the pure part (server/tests/mail_services_model_test.mjs):
// Mail, Calendar and Contacts chosen apart, the calendars chosen one by one, and the names the sidebars give them.
// No imports: the provider names and how to find an address's provider come in as arguments.
//
// In Mail's accounts file a calendars-and-contacts account ("dav") keeps:
//   cal, card                      sync calendars / contacts (booleans; both on when absent, as before)
//   calendars: { mode: 'pick', on: [key…], known: [key…] }
//                                  only the checked calendars sync (on); known lists every calendar the person has been
//                                  shown, so one found later reads as new and stays off until checked. A key is the 16
//                                  hex digits lord-maild names a collection by (`key` in cal-list). { mode: 'all' }, or
//                                  no object (accounts made before #241): every calendar syncs, new ones too.
// lord-maild reads only mode and on (server/src/mail/maild.c cal_pick_from); lord-server lets no AI agent change any of
// it (sec/brokermail.c: these fields are not display fields).
//
//   davBaseName(name, presets)     "iCloud — Calendars & Contacts" (what Mail saved before #241, in any language) → "iCloud"
//   davServices(a)                 { cal, card } of a dav account
//   calSelection(a)                { pick, on: Set, known: Set }
//   calendarRows(colls, a)         the rows of the calendar list: { key, id, name, color, checked, isNew, unsupported }
//   hasNewCalendars(colls, a)      a calendar found since the person last chose
//   pickPatch(rows, checked)       the accounts-file patch for the calendars checked (a Set of keys)
//   paneServiceRows(a, base)       Mail's sidebar rows for a dav account: [{ kind: 'calendar'|'contacts', name }]
//   linkedAccounts(accounts, a, providerOf)
//                                  the mail and dav accounts of the same person at the same provider (iCloud): { mail, dav }
//   migrateDavAccounts(accounts, presets)
//                                  once, idempotent: every dav account without a calendars object gets { mode: 'all' } (it
//                                  keeps syncing everything, as today) and a saved "Preset — …" name becomes the preset's
//                                  → { accounts, changed }

export const CAL_KEY = /^[0-9a-f]{16}$/;
export const CAL_PICK_MAX = 128;            // lord-maild's MAIL_CAL_PICK_MAX

const lc = (s) => String(s || '').trim().toLowerCase();
const isPreset = (s, presets) => (presets || []).some((p) => lc(p) && lc(p) === lc(s));

export function davBaseName(name, presets = []) {
  const s = String(name || '').trim();
  const m = s.match(/^(.+?)\s+[—–-]\s+.+$/);
  return m && isPreset(m[1], presets) ? m[1].trim() : s;
}

export const davServices = (a) => ({ cal: !!a && a.cal !== false, card: !!a && a.card !== false });

const keysOf = (list) => (Array.isArray(list) ? list.filter((k) => typeof k === 'string' && CAL_KEY.test(k)) : []);

export function calSelection(a) {
  const c = a && a.calendars;
  if (!c || typeof c !== 'object' || c.mode !== 'pick') return { pick: false, on: new Set(), known: new Set() };
  return { pick: true, on: new Set(keysOf(c.on)), known: new Set(keysOf(c.known)) };
}

const unsupportedColl = (c) => !!c.unsupported || (!!c.todos && c.events === false);

export function calendarRows(colls, a) {
  const sel = calSelection(a);
  const first = sel.pick && !sel.known.size && !sel.on.size;      // just added: nothing chosen yet, all checked to start
  const mine = (Array.isArray(colls) ? colls : []).filter((c) => c && a && c.acct === a.id && CAL_KEY.test(String(c.key || '')));
  const rows = mine.map((c) => {
    const unsupported = unsupportedColl(c);
    const known = sel.known.has(c.key);
    const checked = unsupported ? false : !sel.pick || first ? true : sel.on.has(c.key);
    return { key: c.key, id: c.id, name: String(c.name || ''), color: /^#[0-9a-fA-F]{6}$/.test(String(c.color || '')) ? c.color : '', checked,
      isNew: sel.pick && !first && !known && !unsupported, unsupported };
  });
  return rows.sort((x, y) => (x.unsupported - y.unsupported) || x.name.localeCompare(y.name));
}

export const hasNewCalendars = (colls, a) => calendarRows(colls, a).some((r) => r.isNew);

export function pickPatch(rows, checked) {
  const list = Array.isArray(rows) ? rows : [];
  const on = list.filter((r) => !r.unsupported && checked && checked.has(r.key)).map((r) => r.key).filter((k) => CAL_KEY.test(k));
  const known = list.map((r) => r.key).filter((k) => CAL_KEY.test(k));
  return { calendars: { mode: 'pick', on: on.slice(0, CAL_PICK_MAX), known: known.slice(0, CAL_PICK_MAX) } };
}

// A calendars row only when something is synced: Calendar on and, when the person picks, at least one checked.
export function paneServiceRows(a, base) {
  if (!a || a.kind !== 'dav') return [];
  const s = davServices(a), sel = calSelection(a);
  const out = [];
  if (s.cal && (!sel.pick || sel.on.size)) out.push({ kind: 'calendar', name: base });
  if (s.card) out.push({ kind: 'contacts', name: base });
  return out;
}

const normUrl = (u) => lc(u).replace(/\/+$/, '');

// providerOf(address) → { name, caldav, carddav, imap… } | null (Mail's autoconfig, for its known providers only)
export function linkedAccounts(accounts, a, providerOf) {
  const list = Array.isArray(accounts) ? accounts : [];
  if (!a || typeof providerOf !== 'function') return { mail: null, dav: null, provider: null };
  const user = lc(a.user || a.email);
  if (a.kind === 'dav') {
    const p = providerOf(a.user);
    const ok = p && p.known && [p.caldav, p.carddav].some((u) => u && normUrl(u) === normUrl(a.url)) ? p : null;
    const mail = ok ? list.find((x) => x.kind === 'mail' && lc(x.user || x.email) === user && x.auth !== 'oauth2') || null : null;
    return { mail, dav: a, provider: ok };
  }
  const p = providerOf(a.email || a.user);
  if (!p || !p.known || !p.caldav || p.davNote === 'oauth') return { mail: a, dav: null, provider: null };
  const dav = list.find((x) => x.kind === 'dav' && lc(x.user) === user && [p.caldav, p.carddav].some((u) => u && normUrl(u) === normUrl(x.url))) || null;
  return { mail: a, dav, provider: p };
}

export function migrateDavAccounts(accounts, presets = []) {
  let changed = false;
  const out = (Array.isArray(accounts) ? accounts : []).map((a) => {
    if (!a || a.kind !== 'dav') return a;
    let n = a;
    if (!n.calendars || typeof n.calendars !== 'object' || (n.calendars.mode !== 'pick' && n.calendars.mode !== 'all')) n = { ...n, calendars: { mode: 'all' } };
    const base = davBaseName(n.name, presets);
    if (base !== String(n.name || '').trim() && base) n = { ...n, name: base };
    if (n !== a) changed = true;
    return n;
  });
  return { accounts: out, changed };
}
