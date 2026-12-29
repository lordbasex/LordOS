// vault.js — Passwords and the system keyring: talks to lord.vault (the confined helper
// lord-vault, see docs/PASSWORDS.md). Everything is asynchronous: requests return promises and a
// timer reads the replies (lord.vault.poll); the desktop never waits.
//
//   vaultAvailable()                                is lord-vault there?
//   vaultRequest(op, args, { files })               → promise with the reply ({ ok, … }) or an error with .code
//   onVaultEvent(fn)                                fn(event, vault): locked, unlocked, changed, touch, ss-prompt, keyring-mismatch, crash
//   keyring.set(app, { service, account, secret, label }) / get(app, { service, account }) / remove / list
//       the session keyring, per app: an app only sees its own items (unless the user shares them);
//       inside an isolated .lpk app it goes through the broker and the owner is the app's own id
//   autofill(app, { url | service })                → [{ id, title, username }] from Passwords (if it is unlocked)
//   <KeyringPrompt />                               system prompt to unlock the keyring (mounted by startShell)
//   <AutofillButton app service|url|ssid|host|hosts account? onFill />   "fill from Passwords" next to a login field
//   passwordsState()                                → 'unlocked' | 'locked' | null (no Passwords vault, or no lord.vault)
//   saveLogin(login)                                a sign-in the person typed, as a new Passwords entry (loginmodel.js)
//   <SaveLoginOffer login onDone />                 "Save the password for … in Passwords?" after a sign-in worked
import { createElement as h, useEffect, useRef, useState } from 'react';
import { View, Text, mainBox } from '@lordos/runtime';
import { createStore, useStore } from './store.js';
import { useTheme } from './theme.js';
import { t } from './i18n.js';
import { Button } from './components.jsx';
import { PasswordField, usePassword } from './passwordfield.jsx';
import { saveKept } from './secretfield.jsx';
import { Overlay } from './layers.js';
import { launchApp } from './apps.js';
import { intoNewFile } from './fs.js';
import { exactMatches, alreadySaved, loginEntry, loginHosts } from './loginmodel.js';

const has = () => typeof lord !== 'undefined' && typeof lord.vault !== 'undefined';
export const vaultAvailable = () => has() && lord.vault.available();

const waiting = new Map();          // id → { resolve, reject }
const listeners = new Set();
let fast = null, slow = null;

function dispatch(m) {
  if (m.kind === 'evt') {
    for (const fn of listeners) { try { fn(m.data || {}, m.vault || 0); } catch (e) { console.log(`vault: ${e.message}`); } }
    if (m.data?.ev === 'crash') for (const [id, w] of [...waiting]) if (w.vault === (m.vault || 0)) { waiting.delete(id); w.reject(Object.assign(new Error('crash'), { code: 'crash' })); }
    return;
  }
  const w = waiting.get(m.id);
  if (!w) return;
  waiting.delete(m.id);
  const d = m.data || {};
  if (d.error) w.reject(Object.assign(new Error(d.error), { code: d.error, data: d }));
  else w.resolve(d);
}

function pump() {
  let s = null;
  try { s = lord.vault.poll(); } catch (e) { s = null; }
  if (s) {
    let list = [];
    try { list = JSON.parse(s); } catch (e) { list = []; }
    for (const m of list) dispatch(m);
  }
  if (!waiting.size && fast) { clearInterval(fast); fast = null; }
}

// Events (auto-lock, Secret Service notices) arrive even when nobody is waiting for anything.
function startSlow() { if (!slow && has()) slow = setInterval(pump, 600); }

// A request whose secret members are typed into secret fields (PasswordField, docs/TEXT-INPUT-SECRET.md "Isolated
// apps"), in the Passwords app: `verb` is one of the session's closed table ('vault.unlock', 'vault.create',
// 'vault.password-change', 'vault.slot-add', 'vault.import', 'vault.import-vault', 'vault.mailkey-backup',
// 'vault.mailkey-import'), `fields` { member: handle } (pass.take(); 0 or missing: not given; `repeat` is compared by
// the session and never sent), `args` the plain members the verb allows. The session builds the request from the
// fields and gives it to lord-vault as this app's own; the answer arrives like vaultRequest's. Rejects with code
// 'mismatch' when a repeat differs (nothing was sent). Every field named is spent whatever happens.
export const secretFields = (fields) => Object.entries(fields || {}).filter(([, h]) => h > 0).map(([k, h]) => `${k}=${h}`).join(',');
export function vaultRequestSecret(verb, fields, args = {}, { fds, vault = 0 } = {}) {
  if (!has() || typeof lord.vault.requestSecret !== 'function') return Promise.reject(Object.assign(new Error('unavailable'), { code: 'unavailable' }));
  let id;
  try { id = lord.vault.requestSecret(verb, secretFields(fields), JSON.stringify(args), fds || vault ? { fds, vault } : undefined); }
  catch (e) { return Promise.reject(Object.assign(new Error(e.message), { code: e.code === 'vault.unavailable' ? 'unavailable' : e.code === 'hands.refused' ? 'hands.refused' : 'bad-request' })); }
  if (id === -2) return Promise.reject(Object.assign(new Error('mismatch'), { code: 'mismatch' }));
  startSlow();
  return new Promise((resolve, reject) => {
    waiting.set(id, { resolve, reject, vault });
    if (!fast) fast = setInterval(pump, 8);
  });
}

// vault: another of the person's vaults, by its number (the Passwords app only, docs/PASSWORDS-VAULTS.md); 0 or missing: the first
export function vaultRequest(op, args = {}, { files, fds, vault = 0 } = {}) {
  if (!has()) return Promise.reject(Object.assign(new Error('unavailable'), { code: 'unavailable' }));
  let id;
  // the file it writes is made on a worker first (one per request)
  const w = files ? files.findIndex((f) => f.mode === 'w' && typeof f.path === 'string') : -1;
  if (w >= 0 && typeof lord.fs?.createAsync === 'function') {
    const all = files.map((f) => ({ ...f })), given = { ...args };
    // what the request itself answers keeps its own code; a file that can't be made is 'file', as one that can't be opened
    return intoNewFile(all[w].path, 'vault', (file) => {
      all[w].path = file;
      return vaultRequest(op, given, { files: all }).then((ok) => ({ ok }), (failed) => ({ failed }));
    }).then((r) => { if (r.failed) throw r.failed; return r.ok; }, (e) => { throw Object.assign(new Error(e.message), { code: 'file' }); });
  }
  // files: paths opened by lord-server (shell); fds: files picked in the system dialog (app process)
  try { id = lord.vault.request(JSON.stringify({ op, ...args }), files || fds || vault ? { files, fds, vault } : undefined); }
  // lord.vault.request throws translated errors with a code (server/src/ui/js_err.h)
  catch (e) { return Promise.reject(Object.assign(new Error(e.message), { code: e.code === 'vault.unavailable' ? 'unavailable' : 'file' })); }
  startSlow();
  return new Promise((resolve, reject) => {
    waiting.set(id, { resolve, reject, vault });
    if (!fast) fast = setInterval(pump, 8);
  });
}

// The keyring's unlock with the password typed into a secret field (passwordfield.jsx): lord-server builds the request
// from the field's buffer and wipes it; the password never is in JavaScript. handle: the field's (pass.take()).
function unlockLoginSecret(handle) {
  let id = 0;
  try { id = has() && typeof lord.vault.unlockLogin === 'function' ? lord.vault.unlockLogin(handle) : 0; } catch (e) { id = 0; }
  if (!(id > 0)) return Promise.reject(Object.assign(new Error('unavailable'), { code: 'unavailable' }));
  startSlow();
  return new Promise((resolve, reject) => {
    waiting.set(id, { resolve, reject, vault: 0 });
    if (!fast) fast = setInterval(pump, 8);
  });
}

export function onVaultEvent(fn) {
  startSlow();
  listeners.add(fn);
  return () => listeners.delete(fn);
}

// ---- the session keyring, per app ----
// In an isolated .lpk app (lord-server --app <id>) there is no lord.vault: lord.keyring goes through
// the broker, and lord-server sets the owner from the verified app id ("app.<id>"), so the `app`
// argument is ignored there. Reading another app's item makes the system ask the user first.
// Errors carry the same short codes in both cases (locked, no-keyring, not-found, not-shared,
// unavailable); `errorCode` keeps the full code (keyring.locked…) and `message` is translated.

const hasAppKeyring = () => typeof lord !== 'undefined' && !has() && lord.keyring && typeof lord.keyring.request === 'function';
const KR_SHORT = { 'keyring.locked': 'locked', 'keyring.noKeyring': 'no-keyring', 'keyring.notFound': 'not-found',
  'keyring.notShared': 'not-shared', 'keyring.badRequest': 'bad-request', 'keyring.saveFailed': 'save', 'vault.unavailable': 'unavailable' };

function appKeyring(op, service = '', account = '', label = '', secret) {
  return Promise.resolve().then(() => {
    try { return JSON.parse(lord.keyring.request(op, String(service), String(account), String(label), secret == null ? '' : String(secret))); }
    catch (e) { throw Object.assign(e, { errorCode: e.code, code: KR_SHORT[e.code] || 'error' }); }
  });
}

export const keyring = {
  set: (app, { service, account = '', secret, label = '' }) => (hasAppKeyring()
    ? appKeyring('set', service, account, label, String(secret ?? ''))
    : vaultRequest('kr-set', { owner: app, service, account, secret: String(secret ?? ''), label })),
  get: async (app, { service, account = '' }) => {
    try { const r = hasAppKeyring() ? await appKeyring('get', service, account) : await vaultRequest('kr-get', { owner: app, service, account }); return r.item; }
    catch (e) { if (e.code === 'not-found') return null; throw e; }
  },
  remove: (app, { service, account = '' }) => (hasAppKeyring() ? appKeyring('delete', service, account) : vaultRequest('kr-del', { owner: app, service, account })),
  list: async (app) => (hasAppKeyring() ? await appKeyring('list') : await vaultRequest('kr-list', { owner: app })).items || [],
  // the user agreed that `app` may use another app's item (the system asks, not the app); not
  // available inside an isolated app: there lord-server asks the user by itself on get
  share: (id, app, allow = true) => (hasAppKeyring()
    ? Promise.reject(Object.assign(new Error('denied'), { code: 'denied' }))
    : vaultRequest('kr-share', { admin: true, id, app, allow })),
};

// ---- autofill in the login fields of native apps ----

const hostOf = (u) => String(u || '').replace(/^[a-z]+:\/\//i, '').split(/[/:?#]/)[0].toLowerCase().replace(/^www\./, '');

// Passwords entries that match a site, a service or a Wi-Fi network (only while the vault is unlocked).
// `host` (Databases) or `hosts` (a server reached by its address: Files, Remote Desk): only entries whose host field
// or site is exactly one of them (loginmodel.js); none without one.
export async function autofill(app, { url, service, ssid, host: exact, hosts } = {}) {
  if (exact !== undefined || hosts !== undefined) {
    const hs = loginHosts(exact, hosts || []);
    if (!hs.length) return [];
    let all;
    try { all = (await vaultRequest('list')).entries || []; } catch (e) { return []; }
    return exactMatches(all, hs);
  }
  const host = hostOf(url || service);
  if (!host && !ssid) return [];
  let list;
  try { list = (await vaultRequest('list')).entries || []; } catch (e) { return []; }
  const hit = (e) => (ssid ? e.cat === 'wifi' && e.sub === ssid
    : hostOf(e.url) === host || hostOf(e.url).endsWith(`.${host}`) || (hostOf(e.url) && host.endsWith(`.${hostOf(e.url)}`)) ||
      String(e.title).toLowerCase().includes(host.split('.')[0]));
  return list.filter((e) => !e.trash && hit(e)).map((e) => ({ id: e.id, title: e.title, username: e.sub || '' }));
}

// The user picked one: username and password (the password leaves lord-vault only now).
export async function autofillReveal(id) {
  const e = (await vaultRequest('get', { id, reveal: true })).entry;
  const f = (k) => e.f.find((x) => x.k === k)?.v || '';
  return { username: f('username') || f('email'), password: f('password') };
}

// ---- system prompt: unlock the keyring (Secret Service asked for it) ----

const prompts = createStore([]);          // [{ prompt }] from the Secret Service, or [{ local: resolve }] (askKeyringUnlock)

// An app asks the person to unlock the keyring (Cloud's accounts when the session logged in without a password): the
// same prompt as the Secret Service's. → Promise<boolean>, true once it is unlocked.
export function askKeyringUnlock() {
  return new Promise((resolve) => prompts.set((q) => [...q, { local: resolve }]));
}
if (has()) {
  onVaultEvent((ev) => {
    if (ev.ev === 'ss-prompt') prompts.set((q) => [...q, { prompt: ev.prompt }]);
    // it opened by other means (the login's password arrived late, a screen unlock): the box has
    // nothing left to ask, and whoever was waiting gets its answer
    else if (ev.ev === 'unlocked' && ev.v === 'login' && prompts.get().length) {
      const all = prompts.get();
      for (const p of all) {
        if (p.local) { p.local(true); continue; }
        try { lord.vault.promptDone(p.prompt, true); } catch (e) { /* */ }
      }
      prompts.set((l) => l.filter((p) => !all.includes(p)));
    }
  });
}

export function KeyringPrompt() {
  const th = useTheme();
  const q = useStore(prompts);
  // the password is typed into a secret field when it can be (passwordfield.jsx): then it never is in JavaScript
  const pw = usePassword();
  const [err, setErr] = useState('');
  const [busy, setBusy] = useState(false);
  const cur = q[0];
  // a new prompt clears the field; more of them queuing up behind it doesn't (they used to wipe what
  // was being typed)
  useEffect(() => { pw.clear(); setErr(''); }, [cur?.prompt, cur?.local]);
  if (!q.length) return null;
  // every queued prompt asks for the same keyring: one answer goes to all of them, so Cancel doesn't
  // bring the same box back once per request an app made
  const done = (ok) => {
    const all = prompts.get();
    pw.clear();
    for (const p of all) {
      if (p.local) { p.local(!!ok); continue; }
      try { lord.vault.promptDone(p.prompt, ok); } catch (e) { /* */ }
    }
    prompts.set((l) => l.filter((p) => !all.includes(p)));
  };
  const submit = async () => {
    if (busy) return;
    setBusy(true);
    try {
      if (pw.native) await unlockLoginSecret(pw.take());
      else await vaultRequest('unlock', { v: 'login', method: 'session', password: pw.text });
      setBusy(false); done(true);
    } catch (e) { setBusy(false); pw.clear(); setErr(t('passwords.keyring.wrong')); }
  };
  return h(View, { style: { position: 'absolute', ...mainBox(), alignItems: 'center', justifyContent: 'center',
    backgroundColor: 'rgba(0,0,0,0.35)', zIndex: 100001 } },
  // the whole prompt is protected: the protected fill in every capture, recording, remote desktop and share
  h(View, { protected: true, style: { width: 380, padding: 18, gap: 10, borderRadius: 14, backgroundColor: th.windowBg, border: `1px solid ${th.separator}`,
    boxShadow: '0 20px 60px rgba(0,0,0,0.5)' } },
  h(Text, { style: { fontSize: 15, fontWeight: 700, color: th.text } }, t('passwords.keyring.title')),
  h(Text, { style: { fontSize: 12, color: th.textDim } }, t('passwords.keyring.body')),
  h(PasswordField, { field: pw, autoFocus: true, placeholder: t('passwords.keyring.placeholder'), onSubmit: submit, onCancel: () => done(false) }),
  err ? h(Text, { style: { fontSize: 12, color: '#ff453a' } }, err) : null,
  h(View, { style: { flexDirection: 'row', justifyContent: 'flex-end', gap: 8 } },
    h(Button, { label: t('passwords.cancel'), onClick: () => done(false) }),
    h(Button, { label: busy ? t('passwords.unlock.working') : t('passwords.keyring.unlock'), primary: true, onClick: submit }))));
}

// ---- "fill from Passwords" button for native login fields ----
//
//   <AutofillButton app="settings" service="wifi:Casa" ssid="Casa" onFill={({ username, password }) => …} />
// Offers what the app saved in the session keyring (service) and matching Passwords entries.
// The secret leaves lord-vault only when the user picks one.
// urls: several sites the login may be kept under (a cloud provider's own and its maker's); entries found under any
// host / hosts: exact matches only (a server reached by its address), see autofill; with urls, both.
// field: the form's password field (usePassword, passwordfield.jsx). When it is a secret field, the password picked is
// read from lord-vault INTO the field by lord-server (field.fill) and never comes here: this button only lists titles
// and user names, and onFill is given the user name alone. Without `field`, or with an ordinary one, as before.
export function AutofillButton({ app, service, account = '', url, urls, ssid, host, hosts, onFill, field }) {
  const th = useTheme();
  const [open, setOpen] = useState(false);
  const [items, setItems] = useState(null);
  const native = () => !!(field && field.native);
  const load = async () => {
    const out = [];
    if (service && native()) {
      // only that it is there, and under which name: the keyring's list carries no secret
      try { const k = (await keyring.list(app)).find((x) => x.service === service && (!account || x.account === account)); if (k) out.push({ kind: 'kr', title: k.label || service, username: k.account, account: k.account || '' }); } catch (e) { /* locked */ }
    } else if (service) { try { const k = await keyring.get(app, { service, account }); if (k) out.push({ kind: 'kr', title: k.label || service, username: k.account, secret: k.secret }); } catch (e) { /* locked */ } }
    if (urls && urls.length || (urls && hosts)) {
      // a provider's own sites loosely, the servers typed exactly
      const seen = new Set();
      const add = (list) => { for (const e of list) if (!seen.has(e.id)) { seen.add(e.id); out.push({ kind: 'pw', ...e }); } };
      for (const u of urls) add(await autofill(app, { url: u }));
      if (hosts && hosts.length) add(await autofill(app, { hosts }));
    } else for (const e of await autofill(app, host !== undefined || hosts !== undefined ? { host, hosts } : { url, service: url ? undefined : service, ssid })) out.push({ kind: 'pw', ...e });
    setItems(out);
  };
  const pick = async (it) => {
    setOpen(false);
    if (native()) {
      // lord-server reads it into the field; the form is told who it is for
      if (field.fill(it.kind === 'kr' ? { owner: app, service, account: it.account } : { entry: it.id }) === 'ok') onFill({ username: it.username || '', filled: true });
      return;
    }
    if (it.kind === 'kr') { onFill({ username: it.username, password: it.secret }); return; }
    try { onFill(await autofillReveal(it.id)); } catch (e) { /* locked */ }
  };
  const btn = useRef(null);
  // the list goes in the overlay layer (sdk/layers.js), above the rest of the form
  return h(View, null,
    h(View, { ref: btn, onClick: () => { setOpen(!open); if (!open) load(); }, style: { width: 30, height: 30, borderRadius: 7, alignItems: 'center', justifyContent: 'center',
      backgroundColor: th.control } }, h(Text, { style: { fontSize: 14 } }, '🔑')),
    open ? h(Overlay, { panel: true, anchor: btn, onClose: () => setOpen(false) }, h(View, { style: { position: 'absolute', top: 34, right: 0, width: 260, padding: 4, borderRadius: 9, backgroundColor: th.windowBg,
      border: `1px solid ${th.separator}`, boxShadow: '0 10px 28px rgba(0,0,0,0.4)' } },
      h(Text, { style: { fontSize: 11, fontWeight: 600, color: th.textDim, padding: 6 } }, t('passwords.autofill.title')),
      items == null ? null : !items.length ? h(Text, { style: { fontSize: 12, color: th.textDim, padding: 6 } }, t('passwords.autofill.none'))
        : items.map((it, i) => h(View, { key: i, onClick: () => pick(it), style: { padding: 6, borderRadius: 6 } },
          h(Text, { style: { fontSize: 13, color: th.text } }, it.title),
          it.username || it.host ? h(Text, { style: { fontSize: 11, color: th.textDim } }, [it.username, it.host].filter(Boolean).join(' · ')) : null)))) : null);
}

// ---- "Save to Passwords?" after a sign-in the person typed ----
//
// Never silent: the form shows <SaveLoginOffer> once the server accepted the password, and only Save writes. The value
// goes from the form's memory to lord-vault with the same `save` request the Passwords app uses (shell apps only:
// an isolated app has no lord.vault), never to a file or the console.

export async function passwordsState() {
  if (!vaultAvailable()) return null;
  try {
    const st = await vaultRequest('status');
    return st.main?.unlocked ? 'unlocked' : st.main?.exists || st.main?.unreadable ? 'locked' : null;
  } catch (e) { return null; }
}

// login: { kind, host, port, user, password } (loginmodel.js loginEntry). → the reply ({ ok, id }) or an error with .code
export function saveLogin(login) {
  const entry = loginEntry(login);
  if (!entry) return Promise.reject(Object.assign(new Error('bad-entry'), { code: 'bad-entry' }));
  return vaultRequest('save', { v: 'main', entry });
}

// login: as saveLogin, plus `hosts` (every address that server goes by) for "already kept"; onDone('saved' | 'skip')
// once the person answered, or at once when there is nothing to offer (no Passwords vault, or a login for that host and
// user is kept already). style: where it goes (a sheet's own row by default).
export function SaveLoginOffer({ login, hosts, onDone, style }) {
  const th = useTheme();
  const [st, setSt] = useState(null);          // null: checking; 'ask' | 'locked' | 'busy' | 'failed'
  const done = useRef(false);
  const finish = (how) => { if (!done.current) { done.current = true; onDone(how); } };
  useEffect(() => {
    let live = true;
    (async () => {
      const s = await passwordsState();
      if (!live) return;
      if (!s || !loginEntry(login.kept ? { ...login, kept: true } : login)) { finish('skip'); return; }
      if (s === 'locked') { setSt('locked'); return; }
      let list = [];
      try { list = (await vaultRequest('list')).entries || []; } catch (e) { /* locked meanwhile: asked below */ }
      if (!live) return;
      if (alreadySaved(list, loginHosts(login.host, hosts || []), login.user)) finish('skip'); else setSt('ask');
    })();
    return () => { live = false; };
  }, []);
  if (!st) return null;
  const save = async () => {
    setSt('busy');
    // login.kept ({ token, tag, target }): the password is a kept one in lord-server, which writes the entry itself
    if (login.kept) {
      const r = saveKept(login.kept.token, login.kept.tag, login.kept.target, loginEntry({ ...login, kept: true }));
      if (r === 'ok') finish('saved'); else setSt(r === 'locked' ? 'locked' : 'failed');
      return;
    }
    try { await saveLogin(login); finish('saved'); }
    catch (e) { setSt(e.code === 'locked' ? 'locked' : 'failed'); }
  };
  const entry = loginEntry(login.kept ? { ...login, kept: true } : login);
  return h(View, { style: { gap: 6, ...style } },
    h(View, { style: { flexDirection: 'row', alignItems: 'center', gap: 8 } },
      h(Text, { style: { fontSize: 14 } }, '🔑'),
      h(Text, { style: { flex: 1, minWidth: 0, fontSize: 13, color: th.text, textAlign: 'start' } }, t('passwords.saveOffer.ask', { title: entry ? entry.title : '' }))),
    st === 'locked' || st === 'failed' ? h(Text, { style: { fontSize: 12, color: st === 'failed' ? '#ff453a' : th.textDim, textAlign: 'start' } },
      t(st === 'failed' ? 'passwords.saveOffer.failed' : 'passwords.saveOffer.locked')) : null,
    h(View, { style: { flexDirection: 'row', justifyContent: 'flex-end', gap: 8 } },
      st === 'locked' ? h(Button, { label: t('passwords.saveOffer.open'), onClick: () => launchApp('passwords') }) : null,
      h(Button, { label: t('passwords.saveOffer.notNow'), onClick: () => finish('skip') }),
      h(Button, { primary: true, label: t('passwords.saveOffer.save'), disabled: st === 'busy', onClick: save })));
}
