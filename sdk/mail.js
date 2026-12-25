// mail.js — Mail, and the shared channel for Calendar, Contacts and Reminders: everything goes
// through lord.mail to the sandboxed helper lord-maild (docs/MAIL.md). All calls are
// asynchronous: requests return promises; a timer reads results and events (lord.mail.poll),
// so the desktop never waits for the network.
//
//   mailAvailable()                          is lord-maild installed?
//   mailRequest(op, args, { files })         → promise with the reply, or an Error with .code; files are paths, or
//                                            { fd } in an isolated app (lord.mail.appMode)
//   onMailEvent(fn)                          events: new, changed, folders, status, need-auth, auth-failed,
//                                            cert, sent, send-failed, pim-changed, crash,
//                                            outbox-changed, followup-due, followup-resent, followup-replied (stage 2)
//   mailConfig.get() / mailConfig.save(cfg)  the accounts file (no passwords: those live in the keyring)
//   mailAccounts.add(account, password)      saves the account, the password in the keyring, and starts it
//   mailAccounts.remove(id) / setPassword(id, pw) / trustCertificate(id, which, sha256)
//                                            (setPassword → null once the keyring kept it, else 'locked',
//                                            'missing' or 'error': the password then lasts this session only)
//   autoconfig(email)                        our provider table (Gmail, Yahoo and others) or a guess
//   OAUTH_PROVIDERS                          Microsoft enabled (docs/MAIL.md "OAuth"); Google still needs a client ID
//   mailAccounts.signIn(id, pageText) / cancelSignIn(id)
//                                            Microsoft sign-in for an "oauth2" account: lord-server opens the person's
//                                            browser (mail/mailoauth.c); → '' or an error kind (oauthErrorKey). No URL,
//                                            token or code ever passes through here.
//   DAV_PRESETS / davPreset(id)              calendar and contacts services for Add Account (generic, or a provider)
//   openDavSetup(preset)                     opens Mail's Add Account sheet for calendars and contacts (Calendar, Contacts)
//   openMailAccounts(acct, { remove })       opens Mail's accounts panel on that account (remove: asks to remove it)
//   mailStatus (store)                       { accounts: { id: { status, error } }, unread, rev, certs: [],
//                                              oauth: { id: { phase, error, code } }, oauthIssue: { id: 'signin'|'admin'|'mailbox'|'keyring' } }
//   startMail()                              called by startShell: new-mail notifications, passwords on demand
import { createStore } from './store.js';
import { keyring, askKeyringUnlock, onVaultEvent } from './vault.js';
import { keyringTrouble, askUnlock, authAfterStatus } from './mailauthmodel.js';
import { notify } from './notify.js';
import { intoNewFile } from './fs.js';
import { secretAnswer } from './secretasync.js';
import { t } from './i18n.js';
import { wm, getApp } from './windows.js';
import { isAppOff } from './appsoff.js';
import { isOauthAccount, oauthAfterEvent, oauthIssueAfterEvent } from './mailoauthmodel.js';
import { accountTitles, accountColor } from './mailnamemodel.js';
import { notifyAllowed } from './mailprofilesmodel.js';
import { noticeOf } from './mailfocusmodel.js';
import { davBaseName, migrateDavAccounts, linkedAccounts } from './mailservicesmodel.js';

const has = () => typeof lord !== 'undefined' && typeof lord.mail !== 'undefined';
export const mailAvailable = () => has() && lord.mail.available();

// Mail, Calendar, Contacts and Reminders in their own process (lord.mail.appMode): files come from
// the system file dialog as fds, never as paths.
export const isolatedPim = () => has() && !!lord.mail.appMode;
// → { fd, name, size } | null; the system draws the dialog, this process only gets the fd
export function pickFileFd() {
  if (typeof lord === 'undefined' || !lord.broker || typeof lord.broker.pick !== 'function') return null;
  const r = lord.broker.pick(false, '');
  if (!r) return null;
  const size = typeof lord.broker.fdSize === 'function' ? lord.broker.fdSize(r.fd) : -1;
  return { fd: r.fd, name: r.name, size: size > 0 ? size : 0 };
}
export const closeFileFd = (f) => { if (f && typeof f === 'object' && f.fd >= 0) { try { lord.broker.fdClose(f.fd); } catch (e) { /* closed */ } } };

const waiting = new Map();
const listeners = new Set();
let fast = null, slow = null;

// One observer of every finished request and every event of lord-maild (Mail's events for Hands, apps/mail/handsevents.js):
// told { op, args, ok, data, by } for a request ({ op, args, ok: false, code, by } when it failed) and { ev } for an event.
// by: who the caller says caused it (mailRequest's option: 'person', 'rule' or 'alma'; not sent to lord-maild). It only
// watches: what it returns or throws changes nothing.
let tap = null;
export const setMailTap = (fn) => { tap = typeof fn === 'function' ? fn : null; };
const tell = (what) => { if (tap) { try { tap(what); } catch (e) { /* an observer never breaks Mail */ } } };

function dispatch(m) {
  if (m.type === 'evt') {
    tell({ ev: m.data || {} });
    for (const fn of listeners) { try { fn(m.data || {}); } catch (e) { console.log(`mail: ${e.message}`); } }
    return;
  }
  if (m.type === 'crash') {
    for (const [id, w] of waiting) { waiting.delete(id); w.reject(Object.assign(new Error('crash'), { code: 'crash' })); }
    tell({ ev: { ev: 'crash' } });
    for (const fn of listeners) { try { fn({ ev: 'crash' }); } catch (e) { /* listener */ } }
    return;
  }
  const w = waiting.get(m.id);
  if (!w) return;
  waiting.delete(m.id);
  const d = m.data || {};
  if (m.type === 'err' || d.error) { tell({ op: w.op, args: w.args, ok: false, code: d.error || 'error', by: w.by }); w.reject(Object.assign(new Error(d.detail || d.error || 'error'), { code: d.error || 'error', data: d })); }
  else { tell({ op: w.op, args: w.args, ok: true, data: d, by: w.by }); w.resolve(d); }
}

function pump() {
  let list = null;
  try { list = lord.mail.poll(); } catch (e) { list = null; }
  if (Array.isArray(list)) for (const m of list) dispatch(m);
  if (!waiting.size && fast) { clearInterval(fast); fast = null; }
}

function startSlow() { if (!slow && has()) slow = setInterval(pump, 500); }

export function mailRequest(op, args = {}, { files, by } = {}) {
  if (!has()) return Promise.reject(Object.assign(new Error('unavailable'), { code: 'unavailable' }));
  let id;
  // a file is a path (in the session) or { fd } (the isolated apps: an fd from the system file dialog)
  const list = files && files.length ? files.map((f) => (f && typeof f === 'object' ? f.fd : f)) : undefined;
  // the file to export to is made on a worker first (list then has it, a number, in the path's place)
  if (op === 'export' && list && typeof list[0] === 'string' && typeof lord.fs?.createAsync === 'function') {
    const given = { ...args };
    return intoNewFile(list[0], 'mail', (file) => mailRequest(op, given, { files: [file], by }).then((ok) => ({ ok }), (failed) => ({ failed })))
      .then((r) => { if (r.failed) throw r.failed; return r.ok; }, (e) => { throw Object.assign(new Error(e.message), { code: 'file' }); });
  }
  try { id = lord.mail.request(JSON.stringify({ op, ...args }), list); }
  catch (e) { return Promise.reject(Object.assign(new Error(e.message), { code: 'file' })); }
  if (id < 0) return Promise.reject(Object.assign(new Error('unavailable'), { code: 'unavailable' }));
  startSlow();
  return new Promise((resolve, reject) => {
    waiting.set(id, { resolve, reject, op, args, by });
    if (!fast) fast = setInterval(pump, 12);
  });
}

// ---- Mail stage 7 (server/src/mail/mailxjobs.h): a large attachment through LordOS Cloud, meeting prep's local search ----
// lord-server runs each as a job and answers {url, expires} | {hits: [{name, excerpt}]} (only what the person ticked in the
// session's own sheet, sdk/mailpick.jsx; {hits: [], cancelled: true} otherwise); an Error with .code otherwise.
function xjob(r, maxMs) {
  if (!r || !r.ok) return Promise.reject(Object.assign(new Error(r?.text || 'failed'), { code: r?.text || 'failed' }));
  const id = Number(r.text);
  if (!(id > 0)) return Promise.reject(Object.assign(new Error('failed'), { code: 'failed' }));
  const t0 = Date.now();
  return new Promise((resolve, reject) => {
    const tick = () => {
      let a;
      try { a = lord.mail.jobTake(id); } catch (e) { a = null; }
      if (a && a.ok && a.text) {
        let v = null;
        try { v = JSON.parse(a.text); } catch (e) { v = null; }
        if (v && !v.error) resolve(v); else reject(Object.assign(new Error(v?.error || 'failed'), { code: v?.error || 'failed' }));
        return;
      }
      if (Date.now() - t0 > maxMs) { reject(Object.assign(new Error('timeout'), { code: 'timeout' })); return; }
      setTimeout(tick, 400);
    };
    setTimeout(tick, 200);
  });
}
// the cloud accounts Mail may put an attachment in: [{ name, links }] (names only)
export function mailCloudAccounts() {
  if (!has() || typeof lord.mail.cloudAccounts !== 'function') return [];
  try { const r = lord.mail.cloudAccounts(); const v = r && r.ok ? JSON.parse(r.text || '[]') : []; return Array.isArray(v) ? v : []; } catch (e) { return []; }
}
// file: a path (in the session) or { fd } (the isolated Mail); or none with att (Mail's own cached attachment)
export function mailCloudLink({ account, folder = '', name, expire = '7d', att } = {}, file) {
  if (!has() || typeof lord.mail.cloudLink !== 'function') return Promise.reject(Object.assign(new Error('unavailable'), { code: 'unavailable' }));
  const json = JSON.stringify({ account, folder, name, expire, ...(att ? { att } : {}) });
  let r;
  try { r = lord.mail.cloudLink(json, file && typeof file === 'object' ? file.fd : file); } catch (e) { r = null; }
  return xjob(r, 6 * 3600 * 1000);
}
export function mailLocalSearch(q) {
  if (!has() || typeof lord.mail.localSearch !== 'function') return Promise.reject(Object.assign(new Error('unavailable'), { code: 'unavailable' }));
  let r;
  try { r = lord.mail.localSearch(String(q || '').slice(0, 200)); } catch (e) { r = null; }
  return xjob(r, 11 * 60 * 1000);     // the person answers the session's sheet (given up after ten minutes)
}

export function onMailEvent(fn) {
  startSlow();
  listeners.add(fn);
  return () => listeners.delete(fn);
}

// ---- accounts ----

export const mailConfig = {
  get() {
    if (!has()) return { accounts: [] };
    try { const c = JSON.parse(lord.mail.config() || '{}'); return { accounts: [], ...c }; } catch (e) { return { accounts: [] }; }
  },
  save(cfg) { if (has()) lord.mail.saveConfig(JSON.stringify(cfg, null, 1)); bumpStatus(); },
};

export const mailStatus = createStore({ accounts: {}, unread: 0, rev: 0, certs: [], authFailed: {}, oauth: {}, oauthIssue: {} });

// the Microsoft sign-in's events, in both the session and the isolated Mail (no secret in any of them)
function trackOauth(ev) {
  if (ev.ev !== 'oauth' && ev.ev !== 'auth-failed' && ev.ev !== 'need-auth' && ev.ev !== 'status') return;
  mailStatus.set((s) => {
    const oauth = oauthAfterEvent(s.oauth, ev), oauthIssue = oauthIssueAfterEvent(s.oauthIssue, ev);
    if (ev.ev === 'oauth' && ev.phase === 'done' && typeof ev.acct === 'string') {
      // signed in: the "sign in" marks go, and the account is connecting again (lord-maild's own status follows)
      return { ...s, oauth, oauthIssue, authFailed: { ...s.authFailed, [ev.acct]: false },
        accounts: { ...s.accounts, [ev.acct]: { status: 'connecting', error: '' } } };
    }
    return oauth === s.oauth && oauthIssue === s.oauthIssue ? s : { ...s, oauth, oauthIssue };
  });
}
const bumpStatus = () => mailStatus.set((s) => ({ ...s, rev: s.rev + 1 }));
// An account's status as lord-maild says it. The same status and error as before, with nothing to take off the "sign
// in" marks, keeps the store as it is: nobody draws again for an account that said "idle" twice (QA ws219, L).
function statusAfterEvent(s, ev) {
  const had = s.accounts[ev.acct], authFailed = authAfterStatus(s.authFailed, ev.acct, ev.status);
  const sameAuth = authFailed === s.authFailed || JSON.stringify(authFailed) === JSON.stringify(s.authFailed);
  if (had && had.status === ev.status && (had.error || '') === (ev.error || '') && sameAuth) return s;
  return { ...s, accounts: { ...s.accounts, [ev.acct]: { status: ev.status, error: ev.error } }, authFailed };
}

const service = (id) => `mail:${id}`;

// What the store remembers about an account that is gone (or added again under the same id, as the
// setup sheet does after Edit Details): no old "wrong password" or certificate shown for the new one.
function forgetStatus(id) {
  mailStatus.set((s) => {
    const accounts = { ...s.accounts }, authFailed = { ...s.authFailed }, oauth = { ...s.oauth }, oauthIssue = { ...s.oauthIssue };
    delete accounts[id];
    delete authFailed[id];
    delete oauth[id];
    delete oauthIssue[id];
    return { ...s, accounts, authFailed, oauth, oauthIssue, certs: s.certs.filter((c) => c.acct !== id) };
  });
}

// → { password, trouble }: the saved password (or null), and why the keyring could not be read
// (keyringTrouble: 'locked', 'missing', 'error'; null when it answered)
async function passwordFor(acct) {
  try { const it = await keyring.get('mail', { service: service(acct.id), account: acct.user }); return { password: it ? it.secret : null, trouble: null }; }
  catch (e) { return { password: null, trouble: keyringTrouble(e.code || 'error') }; }
}

// Keeps the password in the keyring: → null, or the keyringTrouble that kept it out (the account still
// works for this session; Mail asks again at the next login).
async function savePassword(acct, password) {
  try {
    await keyring.set('mail', { service: service(acct.id), account: acct.user, secret: password, label: `${t('mail.keyring.label')} — ${acct.email || acct.user}` });
    mailStatus.set((s) => (s.keyringError ? { ...s, keyringError: null } : s));
    return null;
  } catch (e) {
    const trouble = keyringTrouble(e.code || 'error');
    mailStatus.set((s) => ({ ...s, keyringError: trouble }));
    return trouble;
  }
}

// ---- the password from a secret field (docs/TEXT-INPUT-SECRET.md "Isolated apps") ----
// In Mail's own process a password is typed into a secret field, which is the session's: this code has its handle.
// The session keeps the password in the keyring and gives it to lord-maild itself (the closed verbs "mail.auth" and
// "mail.reauth" of server/src/secret/secuse_app.c, through lord.secret.use), so it never is in JavaScript.
//   mailSecretOk()   can it be done here? (only in the isolated app; anywhere else the forms send the text, as before)
//   a secret: { handle, strip } — handle: the field's (pass.take()); strip: the provider shows its app password in
//   groups, so its spaces go away (mailguidemodel.js stripsSpaces), done by the session
export const mailSecretOk = () => typeof lord !== 'undefined' && !!lord.secret && typeof lord.secret.use === 'function';
const KR_TROUBLE = { 'keyring.locked': 'locked', 'keyring.noKeyring': 'no-keyring' };
const keyLabel = (acct) => `${t('mail.keyring.label')} — ${acct.email || acct.user}`;
// → null, or the keyringTrouble that kept it out of the keyring (lord-maild was given it all the same)
function authSecret(acct, secret, also) {
  const args = { acct: acct.id, user: acct.user, label: keyLabel(acct), ...(secret.strip ? { strip: 'spaces' } : {}),
    ...(also ? { alsoAcct: also.id, alsoUser: also.user, alsoLabel: keyLabel(also) } : {}) };
  try {
    lord.secret.use('mail.auth', `password=${secret.handle}`, JSON.stringify(args));
    mailStatus.set((s) => (s.keyringError ? { ...s, keyringError: null } : s));
    return null;
  } catch (e) {
    const trouble = keyringTrouble(KR_TROUBLE[e.code] || 'error');
    mailStatus.set((s) => ({ ...s, keyringError: trouble }));
    return trouble;
  }
}
// the password already kept for `acct` given to lord-maild by the session, and with `to` kept for that account too
// (the provider's other account); never read here. → true, or false: the keyring has none, or can't be read
function reauthKept(acct, to) {
  try {
    lord.secret.use('mail.reauth', '', JSON.stringify({ acct: acct.id, user: acct.user, ...(to ? { toAcct: to.id, toUser: to.user, toLabel: keyLabel(to) } : {}) }));
    return true;
  } catch (e) { return false; }
}

const slug = (s) => String(s).toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-|-$/g, '').slice(0, 24) || 'account';

export const mailAccounts = {
  list: () => mailConfig.get().accounts,
  get: (id) => mailConfig.get().accounts.find((a) => a.id === id),
  newId(base) {
    const ids = new Set(mailConfig.get().accounts.map((a) => a.id));
    let id = slug(base), n = 2;
    while (ids.has(id)) id = `${slug(base).slice(0, 20)}-${n++}`;
    return id;
  },
  // account: { id?, kind: 'mail'|'dav', name, email, fullName, user, imap, smtp, url, carddav, cal, card, sentSaved, signature, color }
  // (dav: url is where calendars are found, and contacts too unless carddav names their own address)
  // password: its text, or a secret { handle, strip } (above: the field's handle, used by the session); `also`: an
  // account already added that takes the same password (the provider's calendars and contacts)
  async add(account, password, also) {
    const acct = { kind: 'mail', auth: 'password', ...account, id: account.id || mailAccounts.newId(account.email || account.name || account.url) };
    const secret = password && typeof password === 'object' ? password : null;
    forgetStatus(acct.id);
    // the keyring may be locked or missing (no login password, e.g. autologin): the account still
    // works for this session and Mail asks again next time
    if (password && !secret) await savePassword(acct, password);
    const cfg = mailConfig.get();
    cfg.accounts = [...cfg.accounts.filter((a) => a.id !== acct.id), acct];
    mailConfig.save(cfg);
    lord.mail.start();
    // a secret: the keyring item and lord-maild's sign-in are the session's to do, once the account exists
    if (secret) authSecret(acct, secret, also ? mailAccounts.get(also) : null);
    else if (password) await mailRequest('auth', { acct: acct.id, password }).catch(() => {});
    return acct.id;
  },
  async update(id, patch) {
    const cfg = mailConfig.get();
    cfg.accounts = cfg.accounts.map((a) => (a.id === id ? { ...a, ...patch } : a));
    mailConfig.save(cfg);
  },
  async remove(id) {
    const cfg = mailConfig.get();
    const a = cfg.accounts.find((x) => x.id === id);
    cfg.accounts = cfg.accounts.filter((x) => x.id !== id);
    mailConfig.save(cfg);
    forgetStatus(id);
    if (a) await keyring.remove('mail', { service: service(id), account: a.user }).catch(() => {});
  },
  // #241: turns on Mail, or Calendar and Contacts, for an account whose provider has both (iCloud): the other account is
  // made with the same app password, read from the keyring here and never shown. → the new id; Error .code 'no-password'
  // when the keyring doesn't have it (the person adds it from Add Account), 'provider' when the provider has no such service.
  async addLinked(id, kind, { cal = true, card = true } = {}) {
    const a = mailAccounts.get(id);
    const link = a ? linkedAccounts(mailAccounts.list(), a, autoconfig) : null;
    const p = link?.provider;
    if (!p || (kind === 'mail' && (!p.imap || link.mail)) || (kind === 'dav' && (!p.caldav || link.dav))) throw Object.assign(new Error('provider'), { code: 'provider' });
    const user = a.user || a.email;
    const acct = kind === 'mail' ? { kind: 'mail', name: user, email: user, fullName: '', user, imap: p.imap, smtp: p.smtp, sentSaved: !!p.sentSaved, auth: 'password' }
      : { kind: 'dav', name: p.name, url: cal ? p.caldav : p.carddav || p.caldav, user, cal: !!cal, card: !!card, calendars: { mode: 'pick', on: [], known: [] },
        ...(cal && card && p.carddav ? { carddav: p.carddav } : {}) };
    if (mailSecretOk()) {
      // the session reads the kept password and keeps it for the new account too: it never comes here
      const id2 = await mailAccounts.add(acct);
      if (reauthKept(a, mailAccounts.get(id2))) return id2;
      await mailAccounts.remove(id2);
      throw Object.assign(new Error('no-password'), { code: 'no-password' });
    }
    const { password } = await passwordFor(a);
    if (!password) throw Object.assign(new Error('no-password'), { code: 'no-password' });
    return mailAccounts.add(acct, password);
  },
  // password: its text, or a secret { handle, strip } (above)
  async setPassword(id, password) {
    const a = mailAccounts.get(id);
    if (!a) return null;
    if (password && typeof password === 'object') {
      const trouble = authSecret(a, password);
      mailStatus.set((s) => ({ ...s, authFailed: { ...s.authFailed, [id]: false } }));
      return trouble;
    }
    const trouble = await savePassword(a, password);
    mailStatus.set((s) => ({ ...s, authFailed: { ...s.authFailed, [id]: false } }));
    await mailRequest('auth', { acct: id, password });
    return trouble;
  },
  // the user looked at the certificate and chose to trust exactly this one
  trustCertificate(id, which, sha256) {
    const a = mailAccounts.get(id);
    if (!a) return;
    mailAccounts.update(id, { trust: { ...(a.trust || {}), [which]: sha256 } });
    mailStatus.set((s) => ({ ...s, certs: s.certs.filter((c) => c.acct !== id) }));
  },
  testSmtp: (id) => mailRequest('send', { acct: id, test: true }),
  // Microsoft sign-in (docs/MAIL.md "OAuth"): lord-server builds the address, opens the person's default browser and
  // listens for the answer (lord-oauthcb); this only names the account. pageText: what the browser shows at the end.
  signIn(id, pageText) {
    if (!has() || typeof lord.mail.oauthStart !== 'function') return 'helper';
    if (!isOauthAccount(mailAccounts.get(id))) return 'account';
    mailStatus.set((s) => ({ ...s, oauth: { ...s.oauth, [id]: { phase: 'browser', error: '', code: '' } } }));
    let r = 'helper';
    try { r = String(lord.mail.oauthStart(id, String(pageText || ''))); } catch (e) { r = 'helper'; }
    if (r) mailStatus.set((s) => ({ ...s, oauth: { ...s.oauth, [id]: { phase: 'error', error: r, code: '' } } }));
    return r;
  },
  cancelSignIn(id) {
    try { if (has() && typeof lord.mail.oauthCancel === 'function') lord.mail.oauthCancel(id); } catch (e) { /* not running */ }
  },
};

// ---- autoconfig: our own provider table (Mozilla ISPDB style, built in, no lookups) ----
// `guide`: the steps to make its app password (sdk/mailguidemodel.js), shown in the setup sheet.

const PROVIDERS = [
  { domains: ['gmail.com', 'googlemail.com'], name: 'Gmail', imap: { host: 'imap.gmail.com', port: 993, security: 'ssl' },
    smtp: { host: 'smtp.gmail.com', port: 465, security: 'ssl' }, sentSaved: true, guide: 'gmail', oauth: 'google',
    caldav: 'https://apidata.googleusercontent.com/caldav/v2/', davNote: 'oauth' },
  { domains: ['outlook.com', 'hotmail.com', 'live.com', 'msn.com', 'outlook.es', 'hotmail.es'], name: 'Outlook.com',
    imap: { host: 'outlook.office365.com', port: 993, security: 'ssl' }, smtp: { host: 'smtp-mail.outlook.com', port: 587, security: 'starttls' },
    sentSaved: true, guide: 'outlook', oauth: 'microsoft' },
  { domains: ['yahoo.com', 'ymail.com', 'yahoo.es', 'yahoo.com.ar', 'yahoo.com.br', 'rocketmail.com'], name: 'Yahoo',
    imap: { host: 'imap.mail.yahoo.com', port: 993, security: 'ssl' }, smtp: { host: 'smtp.mail.yahoo.com', port: 465, security: 'ssl' },
    sentSaved: false, guide: 'yahoo' },
  { domains: ['icloud.com', 'me.com', 'mac.com'], name: 'iCloud', imap: { host: 'imap.mail.me.com', port: 993, security: 'ssl' },
    smtp: { host: 'smtp.mail.me.com', port: 587, security: 'starttls' }, sentSaved: false, guide: 'icloud',
    caldav: 'https://caldav.icloud.com/', carddav: 'https://contacts.icloud.com/' },
];

// what each account is called (sdk/mailnamemodel.js): its label, else its address (never just "Outlook.com"), and two
// alike get their addresses. id → title
export const accountNames = (accounts) => accountTitles(accounts, PROVIDERS.map((p) => p.name));
export { accountColor };

export function autoconfig(email) {
  const domain = String(email || '').split('@')[1]?.toLowerCase().trim();
  if (!domain) return null;
  const p = PROVIDERS.find((x) => x.domains.includes(domain));
  if (p) return { ...p, user: email, known: true };
  // a guess for custom domains: the most common names; the setup screen lets you change them
  return { name: domain, imap: { host: `imap.${domain}`, port: 993, security: 'ssl' }, smtp: { host: `smtp.${domain}`, port: 465, security: 'ssl' },
    sentSaved: false, user: email, known: false };
}

// Calendar and contacts services offered by Add Account → Calendars & Contacts. Provider names are
// data shown as {name} (like PROVIDERS), never words in the catalogs. `oauth`: the provider allows
// no app passwords for these services; it waits for a registered client ID (OAUTH_PROVIDERS,
// docs/MAIL.md, "Google calendars and contacts"), so the sheet shows "not available yet".
export const DAV_PRESETS = [
  { id: 'other' },
  { id: 'icloud', name: 'iCloud', caldav: 'https://caldav.icloud.com/', carddav: 'https://contacts.icloud.com/',
    guide: 'icloud', userIsEmail: true },
  { id: 'google', name: 'Google', oauth: 'google', caldav: 'https://apidata.googleusercontent.com/caldav/v2/',
    carddav: 'https://www.googleapis.com/carddav/v1/principals/' },
];
export const davPreset = (id) => DAV_PRESETS.find((p) => p.id === id) || DAV_PRESETS[0];

// The names a calendars-and-contacts account may carry from a provider (#241: "iCloud – Calendar", "iCloud – Contacts")
const davPresetNames = () => [...new Set([...DAV_PRESETS.map((p) => p.name), ...PROVIDERS.map((p) => p.name)].filter(Boolean))];
// a dav account's name without what Mail added to it before #241 ("iCloud — Calendars & Contacts" → "iCloud")
export const davAccountBase = (name) => davBaseName(name, davPresetNames());
// the mail and calendars-and-contacts accounts of the same person at the same provider (iCloud), for the account's Services
export const linkedMailAccounts = (a) => linkedAccounts(mailAccounts.list(), a, autoconfig);

// Calendar and Contacts add accounts through Mail's sheet (the accounts file and the keyring item
// belong to Mail): this opens it in "Calendars & Contacts" mode.
export function openDavSetup(preset = 'other') {
  wm.open('mail', { args: { setup: 'dav', preset, nonce: Date.now() } });
}

// Calendar and Contacts cannot write the accounts file (sec/brokermail.c: Mail only), so their
// Account Settings… and Remove Account… open Mail's accounts panel on that account.
export function openMailAccounts(acct, { remove = false } = {}) {
  wm.open('mail', { args: { accounts: String(acct || ''), remove: !!remove, nonce: Date.now() } });
}

// OAuth2 (XOAUTH2): large mail providers only hand out tokens to apps whose client ID is registered in their
// developer consoles (docs/MAIL.md, "OAuth"). Microsoft is on: LordOS Mail's registered public client, for personal
// accounts and Microsoft 365 work or school accounts whose administrator approved it. These values are informative:
// the real ones are fixed in C (server/src/mail/oauth.h), where the address is built; JS never sends one. Google
// still waits for a registered client and keeps app passwords.
export const OAUTH_PROVIDERS = {
  google: { enabled: false, clientId: '', authUrl: 'https://accounts.google.com/o/oauth2/v2/auth', tokenUrl: 'https://oauth2.googleapis.com/token',
    scopes: ['https://mail.google.com/', 'https://www.googleapis.com/auth/calendar', 'https://www.googleapis.com/auth/carddav'], needs: 'client-id' },
  // name, suite: shown as {name} / {suite} in Mail's text (provider names are data, never words in the catalogs)
  microsoft: { enabled: true, name: 'Microsoft', suite: 'Microsoft 365', clientId: 'c90dd6e7-89e0-4a7d-b87b-f9dd2cd7c157', authUrl: 'https://login.microsoftonline.com/common/oauth2/v2.0/authorize',
    tokenUrl: 'https://login.microsoftonline.com/common/oauth2/v2.0/token',
    scopes: ['https://outlook.office.com/IMAP.AccessAsUser.All', 'https://outlook.office.com/SMTP.Send', 'offline_access'] },
};

// ---- the session side: passwords on demand, notifications, unread count ----

let started = false;

async function refreshCounts() {
  try { const c = await mailRequest('counts'); const unread = c.unread || 0; mailStatus.set((s) => (s.unread === unread ? s : { ...s, unread })); } catch (e) { /* not running */ }
}

function openMessage(acct, folder, uid) {
  if (getApp('mail')) wm.open('mail', { args: { acct, folder, uid, nonce: Date.now() } });
}

// In the isolated Mail app (lord-server --app mail, lord.mail.appMode) startMail never runs: the
// session keeps notifications, the unread count and passwords on demand. The app keeps its own copy
// of the account status from the events lord-server forwards to it (sec/brokermail.c), seeded with
// lord-maild's current status.
let tracking = false;
export function trackMailStatus() {
  if (tracking || !has() || !lord.mail.appMode) return;
  tracking = true;
  onMailEvent(async (ev) => {
    trackOauth(ev);
    if (ev.ev === 'status') {
      mailStatus.set((s) => statusAfterEvent(s, ev));
    } else if (ev.ev === 'cert') mailStatus.set((s) => ({ ...s, certs: [...s.certs.filter((c) => !(c.acct === ev.acct && c.host === ev.host)), ev] }));
    else if (ev.ev === 'auth-failed') mailStatus.set((s) => ({ ...s, authFailed: { ...s.authFailed, [ev.acct]: true } }));
    else if (ev.ev === 'need-auth' && ev.oauth) {
      // a Microsoft sign-in account: lord-server reads its keyring item itself; nothing to read here
      if (ev.keyring === 'none') mailStatus.set((s) => ({ ...s, authFailed: { ...s.authFailed, [ev.acct]: true } }));
    } else if (ev.ev === 'need-auth') {
      // the session answers too (and asks to unlock the keyring); here it only matters whether a
      // password can be read at all. A mark set here goes away with the account's next good status.
      const a = mailAccounts.get(ev.acct);
      if (mailSecretOk()) {
        // the session gives lord-maild the kept password itself: it is not read here
        if (!a || !reauthKept(a)) mailStatus.set((s) => ({ ...s, authFailed: { ...s.authFailed, [ev.acct]: true } }));
        return;
      }
      const pw = a ? (await passwordFor(a)).password : null;
      if (pw) mailRequest('auth', { acct: ev.acct, password: pw }).catch(() => {});
      else mailStatus.set((s) => ({ ...s, authFailed: { ...s.authFailed, [ev.acct]: true } }));
    } else if (ev.ev === 'new' || ev.ev === 'changed' || ev.ev === 'folders' || ev.ev === 'ready') refreshCounts();
  });
  lord.mail.start();
  mailRequest('status').then((st) => {
    const accounts = {};
    for (const a of st.accounts || []) accounts[a.id] = { status: a.status, error: a.error };
    mailStatus.set((s) => ({ ...s, accounts: { ...accounts, ...s.accounts } }));
  }).catch(() => {});
  refreshCounts();
}

// Calendar-and-contacts accounts added before 0.8.8.4 from a provider that keeps contacts on their
// own address had only the calendars' one, so their contacts never synced. Once, in the accounts
// file (settings.json's MIGRATIONS don't reach it); idempotent.
function fixDavAccounts(cfg0) {
  // #241: accounts made before the calendars could be chosen keep syncing every one ({ mode: 'all' }), and the name saved
  // with them ("iCloud — Calendars & Contacts") becomes the provider's: the sidebars add what is synced
  const mig = migrateDavAccounts(cfg0.accounts, davPresetNames());
  const cfg = mig.changed ? { ...cfg0, accounts: mig.accounts } : cfg0;
  let changed = mig.changed;
  const accounts = cfg.accounts.map((a) => {
    if (a.kind !== 'dav' || a.carddav) return a;
    const p = DAV_PRESETS.find((x) => x.carddav && !x.oauth && x.caldav && String(a.url || '').replace(/\/+$/, '') === x.caldav.replace(/\/+$/, ''));
    if (!p) return a;
    changed = true;
    return { ...a, carddav: p.carddav };
  });
  if (changed) mailConfig.save({ ...cfg, accounts });
  return changed ? { ...cfg, accounts } : cfg;
}

// lord-maild asks for each account's password once (need-auth). When the session keyring is not open
// yet (automatic login, a login password changed outside LordOS, or lord-maild asking before
// lord-vault finished opening it at login), the accounts wait here: the system keyring prompt is
// shown once, and every waiting account is answered as soon as the keyring opens, from that prompt,
// a screen unlock with the password or the login itself (issue #63: before, the password was taken
// as missing and Mail asked for it again at every boot, while its "Save to Keyring" failed quietly).
const waitingKeyring = new Set();
let unlockAsked = false;
const ASK_AFTER_MS = 3000;    // lord-vault may still be opening it at login: no prompt for that

async function answerNeedAuth(id) {
  const a = mailAccounts.get(id);
  if (!a) { waitingKeyring.delete(id); return; }
  let password = null, trouble = null;
  if (typeof lord.mail.authKept === 'function') {
    // lord-server reads the kept password and gives it to lord-maild itself: it is not read here (docs/TEXT-INPUT-SECRET.md)
    // (not waited for by lord-server either: at login lord-vault may still be opening the keyring)
    const r = (await secretAnswer(lord.mail.authKept(a.id, a.user || ''))).word;
    if (!mailAccounts.get(id)) { waitingKeyring.delete(id); return; }
    if (r === 'ok') { waitingKeyring.delete(id); return; }
    trouble = r === 'locked' ? 'locked' : r === 'missing' ? 'missing' : r === 'none' ? null : 'error';
  } else {
    ({ password, trouble } = await passwordFor(a));
    if (password) {
      waitingKeyring.delete(id);
      mailRequest('auth', { acct: id, password }).catch(() => {});
      return;
    }
  }
  mailStatus.set((s) => ({ ...s, authFailed: { ...s.authFailed, [id]: true } }));
  if (trouble !== 'locked' && trouble !== 'missing') { waitingKeyring.delete(id); return; }
  waitingKeyring.add(id);
  if (!askUnlock(trouble, unlockAsked)) return;
  unlockAsked = true;
  setTimeout(() => { if (waitingKeyring.size) askKeyringUnlock(); }, ASK_AFTER_MS);
}

// A Microsoft sign-in account whose refresh token lord-server could not read: a locked or missing keyring waits for
// the unlock (as passwords do, issue #63), then lord-server reads it again (lord.mail.oauthReload). "none": the
// person signs in again from Mail.
function answerOauthNeed(ev) {
  const id = ev.acct;
  if (ev.keyring === 'none') { mailStatus.set((s) => ({ ...s, authFailed: { ...s.authFailed, [id]: true } })); return; }
  if (ev.keyring !== 'locked' && ev.keyring !== 'missing') return;
  waitingKeyring.add(id);
  const trouble = ev.keyring;
  if (!askUnlock(trouble, unlockAsked)) return;
  unlockAsked = true;
  setTimeout(() => { if (waitingKeyring.size) askKeyringUnlock(); }, ASK_AFTER_MS);
}

export function startMail() {
  if (started || !has() || !lord.mail.available()) return;
  started = true;
  const cfg = fixDavAccounts(mailConfig.get());
  onVaultEvent((ev) => {
    if (ev.ev !== 'unlocked' || ev.v !== 'login') return;
    for (const id of [...waitingKeyring]) {
      // a Microsoft sign-in account: lord-server reads its item again and hands it to lord-maild (nothing comes here)
      if (isOauthAccount(mailAccounts.get(id))) {
        waitingKeyring.delete(id);
        try { lord.mail.oauthReload(id); } catch (e) { /* not running */ }
        continue;
      }
      // the person typed the password in Mail meanwhile: lord-maild already has it
      const st = mailStatus.get().accounts[id]?.status;
      if (st === 'idle' || st === 'sync') waitingKeyring.delete(id);
      else answerNeedAuth(id);
    }
  });
  onMailEvent(async (ev) => {
    trackOauth(ev);
    if (ev.ev === 'need-auth' && ev.oauth) {
      answerOauthNeed(ev);
    } else if (ev.ev === 'need-auth') {
      answerNeedAuth(ev.acct);
    } else if (ev.ev === 'auth-failed') {
      mailStatus.set((s) => ({ ...s, authFailed: { ...s.authFailed, [ev.acct]: true } }));
    } else if (ev.ev === 'status') {
      mailStatus.set((s) => statusAfterEvent(s, ev));
    } else if (ev.ev === 'cert') {
      mailStatus.set((s) => ({ ...s, certs: [...s.certs.filter((c) => !(c.acct === ev.acct && c.host === ev.host)), ev] }));
    } else if (ev.ev === 'new') {
      if (isAppOff('mail')) return;                // Mail deactivated (Store → Installed): lord-maild pauses its accounts
      refreshCounts();
      // Mail's switch, the account's own, and the active profile's (sdk/mailprofilesmodel.js)
      if (!notifyAllowed(mailConfig.get(), ev.acct)) return;
      // (stage 6) focus mode: only Focused mail notifies while it is on (sdk/mailfocusmodel.js)
      const nt = noticeOf(ev, mailConfig.get());
      if (!nt.count) return;
      ev = { ...ev, count: nt.count, msgs: nt.msgs };
      const one = ev.msgs?.[0];
      if (ev.count === 1 && one) {
        notify({ app: 'mail', title: one.from, body: one.subject || t('mail.noSubject'), timeout: 8000,
          actions: [{ id: 'open', label: t('mail.notify.open'), run: () => openMessage(ev.acct, ev.folder, one.uid) }] });
      } else if (ev.count > 1) {
        notify({ app: 'mail', title: t('mail.notify.many', { count: ev.count }), body: ev.msgs.slice(0, 3).map((m) => `${m.from}: ${m.subject}`).join('\n'),
          timeout: 8000, actions: [{ id: 'open', label: t('mail.notify.open'), run: () => openMessage(ev.acct, ev.folder) }] });
      }
    } else if (ev.ev === 'changed' || ev.ev === 'folders') {
      refreshCounts();
    } else if (ev.ev === 'dav-conflict') {
      // the server's version won; ours was kept on this computer (docs/MAIL.md, "Conflicts")
      const app = ev.kind === 'contact' ? 'contacts' : ev.kind === 'todo' ? 'reminders' : 'calendar';
      notify({ app, title: t('mail.notify.davConflict'), body: t(`mail.notify.davConflictBody.${ev.kind === 'contact' ? 'contact' : 'item'}`, { title: ev.title || '', list: ev.collName || '' }),
        timeout: 12000, actions: getApp(app) ? [{ id: 'open', label: t('mail.notify.open'), run: () => wm.open(app, { args: { nonce: Date.now() } }) }] : [] });
    } else if (ev.ev === 'send-failed') {
      notify({ app: 'mail', title: t('mail.notify.sendFailed'), body: `${ev.subject || ''}\n${ev.error || ''}`, sticky: true });
    } else if (ev.ev === 'followup-due' || ev.ev === 'followup-resent') {
      // Mail stage 2's follow-ups, kept by lord-maild: nobody answered in time (docs/MAIL.md "Follow-ups")
      if (isAppOff('mail') || !notifyAllowed(mailConfig.get(), ev.acct)) return;
      const subj = String(ev.subject || '');
      const draft = { acct: ev.acct, kind: 'reply', to: (ev.to || []).map((email) => ({ name: '', email })), subject: /^re:/i.test(subj) ? subj : `Re: ${subj}`,
        inReplyTo: ev.msgid, references: ev.msgid };
      notify({ app: 'mail', title: t(ev.ev === 'followup-due' ? 'mail.notify.followDue' : 'mail.notify.followResent'), body: subj || t('mail.noSubject'), sticky: ev.ev === 'followup-due',
        actions: ev.ev === 'followup-due' ? [{ id: 'write', label: t('mail.notify.followWrite'), run: () => wm.open('mail', { new: true, args: { compose: draft } }) }] : [] });
    } else if (ev.ev === 'crash') {
      // lord-maild went away (crash or update): start it again; lord-server waits 3 s between tries
      setTimeout(() => { try { lord.mail.start(); } catch (e) { /* not available */ } }, 3500);
    } else if (ev.ev === 'ready') {
      refreshCounts();
    }
  });
  // lord-maild also keeps calendars and reminders: start it if there is anything to keep
  lord.mail.start();
  if (cfg.accounts.length) refreshCounts();
}
