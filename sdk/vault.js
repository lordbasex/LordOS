// vault.js — Passwords and the system keyring: talks to lord.vault (the confined helper
// lord-vault, see docs/PASSWORDS.md). Everything is asynchronous: requests return promises and a
// timer reads the replies (lord.vault.poll); the desktop never waits.
//
//   vaultAvailable()                                is lord-vault there?
//   vaultRequest(op, args, { files })               → promise with the reply ({ ok, … }) or an error with .code
//   onVaultEvent(fn)                                fn(event, vault): locked, unlocked, changed, touch, key (one came or went), ss-prompt, keyring-mismatch, crash
//   keyring.set(app, { service, account, secret, label }) / get(app, { service, account }) / remove / list
//       the session keyring, per app: an app only sees its own items (unless the user shares them);
//       inside an isolated .lpk app it goes through the broker and the owner is the app's own id
//   openVaults()                                    the items of every open vault, without a secret, for a sign-in (vaultfill.js);
//                                                   null: as with one vault, vaultRequest's; failed: it couldn't look
//   useWatched()                                    does somebody else see or control the screen?
//   autofill(app, { url | service })                → [{ id, title, username }] from Passwords (if it is unlocked)
//   <KeyringPrompt />                               system prompt to unlock the keyring (mounted by startShell)
//   <AutofillButton app service|url|ssid|host|hosts account? onFill />   "fill from Passwords" next to a login field
//   passwordsState()                                → 'unlocked' | 'locked' | null (no Passwords vault, or no lord.vault)
//   saveLogin(login)                                a sign-in the person typed, as a new Passwords entry (loginmodel.js)
//   <SaveLoginOffer login onDone />                 "Save the password for … in Passwords?" after a sign-in worked
import { createElement as h, useEffect, useReducer, useRef, useState } from 'react';
import { View, Text, mainBox } from '@lordos/runtime';
import { createStore, useStore } from './store.js';
import { createWire } from './vaultwire.js';
import { useTheme } from './theme.js';
import { t } from './i18n.js';
import { Button } from './components.jsx';
import { PasswordField, usePassword } from './passwordfield.jsx';
import { saveKept } from './secretfield.jsx';
import { Overlay } from './layers.js';
import { launchApp } from './apps.js';
import { intoNewFile } from './fs.js';
import { remoteViewers } from './remote.js';
import { shareHolder } from './share.js';
import { exactMatches, alreadySaved, loginEntry, loginHosts, newItemId } from './loginmodel.js';
import { readFill, several, NONE_OPEN, WATCHED, NOT_LOOKED, calledOf, openingOf, onlyFirst, itemKey, saveOrder, lateNames, saveStep, saveNotes, SAVE_START, ONE_VAULT } from './vaultfill.js';
import { DenyView } from './handsscope.js';

const has = () => typeof lord !== 'undefined' && typeof lord.vault !== 'undefined';
export const vaultAvailable = () => has() && lord.vault.available();

const wire = createWire((s) => console.log(s)), listeners = wire.listeners;
let fast = null, slow = null;

function pump() {
  let list = null;
  try { list = lord.vault.poll(); } catch (e) { list = null; }
  if (typeof list === 'string') { try { list = JSON.parse(list); } catch (e) { list = null; } }      // a scene's stand-in
  if (list) wire.take(list);
  if (!wire.busy() && fast) { clearInterval(fast); fast = null; }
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
  if (!fast) fast = setInterval(pump, 8);
  return wire.wait(id, vault);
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
      return vaultRequest(op, given, { files: all, vault }).then((ok) => ({ ok }), (failed) => ({ failed }));
    }).then((r) => { if (r.failed) throw r.failed; return r.ok; }, (e) => { throw Object.assign(new Error(e.message), { code: 'file' }); });
  }
  // files: paths opened by lord-server (shell); fds: files picked in the system dialog (app process)
  try { id = lord.vault.request(JSON.stringify({ op, ...args }), files || fds || vault ? { files, fds, vault } : undefined); }
  // lord.vault.request throws translated errors with a code (server/src/ui/js_err.h)
  catch (e) { return Promise.reject(Object.assign(new Error(e.message), { code: e.code === 'vault.unavailable' ? 'unavailable' : 'file' })); }
  startSlow();
  if (!fast) fast = setInterval(pump, 8);
  return wire.wait(id, vault);
}

// Several vaults (docs/PASSWORDS-VAULTS.md 6, V6): what the open ones have for a sign-in, put together by lord-server
// (server/src/vault/vfill.c). null when the person has one, when somebody else sees the screen, on an AI agent's input, and
// in an isolated app: then everything is as with one vault. again: for a form that had several, which doesn't turn into the other one: none
// open instead, with .watched when it is because of somebody else. .failed: lord-server couldn't look, which is never "one vault".
export async function openVaults(again = false) {
  if (!has() || typeof lord.vault.fillList !== 'function') return null;
  for (let tries = 0; ; tries++) {
    try {
      const id = lord.vault.fillList();
      if (id < 0) return again ? WATCHED : null;
      if (!(id > 0)) return again ? NONE_OPEN : null;
      startSlow();
      if (!fast) fast = setInterval(pump, 8);
      const open = readFill(await wire.wait(id, 0), t('passwords.vaults.first'));
      if (open) return open;
    } catch (e) { if (`${e && e.code} ${e && e.message}`.includes('hands.refused')) return again ? NONE_OPEN : null; }
    if (tries) return NOT_LOOKED;
    await new Promise((r) => setTimeout(r, 300));
  }
}
// somebody else sees or controls this screen (a remote desktop, an app that shares it): the open vaults' lists close
export function useWatched() {
  const viewers = useStore(remoteViewers), holder = useStore(shareHolder);
  return (Array.isArray(viewers) && viewers.length > 0) || !!holder;
}

// The keyring's unlock with the password typed into a secret field (passwordfield.jsx): lord-server builds the request
// from the field's buffer and wipes it; the password never is in JavaScript. handle: the field's (pass.take()).
function unlockLoginSecret(handle) {
  let id = 0;
  try { id = has() && typeof lord.vault.unlockLogin === 'function' ? lord.vault.unlockLogin(handle) : 0; } catch (e) { id = 0; }
  if (!(id > 0)) return Promise.reject(Object.assign(new Error('unavailable'), { code: 'unavailable' }));
  startSlow();
  if (!fast) fast = setInterval(pump, 8);
  return wire.wait(id, 0);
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
// or site is exactly one of them (loginmodel.js); none without one. `from`: openVaults()'s items, in place of the
// first vault's; each keeps its `vault`.
export async function autofill(app, { url, service, ssid, host: exact, hosts, from } = {}) {
  if (exact !== undefined || hosts !== undefined) {
    const hs = loginHosts(exact, hosts || []);
    if (!hs.length) return [];
    let all = from;
    if (!all) try { all = (await vaultRequest('list')).entries || []; } catch (e) { return []; }
    return exactMatches(all, hs);
  }
  const host = hostOf(url || service);
  if (!host && !ssid) return [];
  let list = from;
  if (!list) try { list = (await vaultRequest('list')).entries || []; } catch (e) { return []; }
  const hit = (e) => (ssid ? e.cat === 'wifi' && e.sub === ssid
    : hostOf(e.url) === host || hostOf(e.url).endsWith(`.${host}`) || (hostOf(e.url) && host.endsWith(`.${hostOf(e.url)}`)) ||
      String(e.title).toLowerCase().includes(host.split('.')[0]));
  return list.filter((e) => !e.trash && hit(e)).map((e) => ({ id: e.id, title: e.title, username: e.sub || '', ...(e.vault === undefined ? null : { vault: e.vault }) }));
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
// Several vaults open (only with a secret field): the items of all of them, each with its vault's name, and the one picked is
// asked only of its own. What is named here is never in an AI agent's tree (DenyView) nor in a picture of the screen (protected), and the
// list closes when somebody else comes to look. With several and an ordinary field, only the principal's, under its name.
export function AutofillButton({ app, service, account = '', url, urls, ssid, host, hosts, onFill, field }) {
  const th = useTheme();
  const [open, setOpen] = useState(false);
  const [items, setItems] = useState(null);
  const [vaults, setVaults] = useState(null);    // openVaults(), with several
  const [said, setSaid] = useState('');
  const watched = useWatched();
  const shy = useRef(false);                     // it had several until somebody came to look: why there are fewer is said
  useEffect(() => { shy.current = watched && (shy.current || !!vaults); if (watched && vaults) { setOpen(false); setVaults(null); setItems(null); setSaid(''); } }, [watched]);
  const waits = useRef(false), live = useRef(true);
  useEffect(() => { live.current = true; return () => { live.current = false; }; }, []);
  const native = () => !!(field && field.native);
  const load = async () => {
    const out = [];
    const found = await openVaults(), all = native() ? found : onlyFirst(found), from = all ? all.entries : undefined;
    if (service && native()) {
      // only that it is there, and under which name: the keyring's list carries no secret
      try { const k = (await keyring.list(app)).find((x) => x.service === service && (!account || x.account === account)); if (k) out.push({ kind: 'kr', title: k.label || service, username: k.account, account: k.account || '' }); } catch (e) { /* locked */ }
    } else if (service) { try { const k = await keyring.get(app, { service, account }); if (k) out.push({ kind: 'kr', title: k.label || service, username: k.account, secret: k.secret }); } catch (e) { /* locked */ } }
    if (urls && urls.length || (urls && hosts)) {
      // a provider's own sites loosely, the servers typed exactly
      const seen = new Set();
      const add = (list) => { for (const e of list) if (!seen.has(itemKey(e))) { seen.add(itemKey(e)); out.push({ kind: 'pw', ...e }); } };
      for (const u of urls) add(await autofill(app, { url: u, from }));
      if (hosts && hosts.length) add(await autofill(app, { hosts, from }));
    } else for (const e of await autofill(app, host !== undefined || hosts !== undefined ? { host, hosts, from } : { url, service: url ? undefined : service, ssid, from })) out.push({ kind: 'pw', ...e });
    if (!live.current) return;
    setVaults(all);
    setItems(out);
    if (all && all.failed) setSaid(t('passwords.fill.notLooked'));
    else if (!all) setSaid((s) => (shy.current || s === t('passwords.fill.watched') ? t('passwords.fill.watched') : ''));      // no name of a vault with somebody watching
  };
  const pick = async (it) => {
    if (native() && it.vault !== undefined) {
      // its own vault, and no other: lord-server asks it without waiting, and the list stays until it says
      if (waits.current) return;
      waits.current = true;
      setSaid('');
      const r = await field.fill({ entry: it.id, vault: it.vault, open: openingOf(vaults, it.vault) });
      waits.current = false;
      if (!live.current) return;
      if (r === 'ok') { setOpen(false); onFill({ username: it.username || '', filled: true }); return; }
      const why = { locked: 'passwords.fill.locked', watched: 'passwords.fill.watched', late: 'passwords.fill.noAnswer' }[r];
      setSaid(why ? t(why, { name: calledOf(vaults, it.vault) }) : t('terminal.secret.failed'));
      load();
      return;
    }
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
    h(View, { ref: btn, onClick: () => { setOpen(!open); if (!open) { setSaid(''); load(); } }, style: { width: 30, height: 30, borderRadius: 7, alignItems: 'center', justifyContent: 'center',
      backgroundColor: th.control } }, h(Text, { style: { fontSize: 14 } }, '🔑')),
    open ? h(Overlay, { panel: true, anchor: btn, onClose: () => setOpen(false) }, h(vaults ? DenyView : View, { ...(vaults ? { handsDeny: 'never', protected: true } : null), style: { position: 'absolute', top: 34, right: 0, width: 260, padding: 4, borderRadius: 9, backgroundColor: th.windowBg,
      border: `1px solid ${th.separator}`, boxShadow: '0 10px 28px rgba(0,0,0,0.4)' } },
      h(Text, { style: { fontSize: 11, fontWeight: 600, color: th.textDim, padding: 6 } }, t('passwords.autofill.title')),
      items == null ? null : !items.length ? h(Text, { style: { fontSize: 12, color: th.textDim, padding: 6 } }, t('passwords.autofill.none'))
        : items.map((it, i) => h(View, { key: i, onClick: () => pick(it), style: { padding: 6, borderRadius: 6, gap: vaults ? 2 : undefined } },
          h(Text, { style: { fontSize: 13, color: th.text } }, it.title),
          it.username || it.host ? h(Text, { style: { fontSize: 11, color: th.textDim } }, [it.username, it.host].filter(Boolean).join(' · ')) : null,
          several(vaults) && it.vault !== undefined ? h(VaultTag, { name: calledOf(vaults, it.vault) }) : null)),
      h(FillNotes, { vaults, said }))) : null);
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

// login: { kind, host, port, user, password, id } (loginmodel.js loginEntry). → the reply ({ ok, id }) or an error with .code
export function saveLogin(login) {
  const entry = loginEntry(login);
  if (!entry) return Promise.reject(Object.assign(new Error('bad-entry'), { code: 'bad-entry' }));
  return vaultRequest('save', { v: 'main', entry });
}

// a notice's colour on the theme's window: the same dark amber as Cleaner's on a light one (5.4:1 on white, 4.6:1 on #ececec)
export const noticeColor = (th) => (th?.mode === 'light' ? '#9a5b00' : '#ff9f0a');

// Which vault an item is in, beside it; shown to whoever has several. It isn't squeezed: what is beside it is cut first
export function VaultTag({ name }) {
  const th = useTheme();
  return h(View, { style: { flexDirection: 'row', alignSelf: 'flex-start', flexShrink: 0, maxWidth: 236, paddingHorizontal: 6, borderRadius: 5, border: `1px solid ${th.separator}` } },
    h(Text, { style: { minWidth: 0, flexShrink: 1, fontSize: 11, color: th.text, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' } }, name));
}
// what has to be said about the open vaults under a list: the one that locked, the ones that didn't answer
export function FillNotes({ vaults, said, size = 12 }) {
  const th = useTheme();
  return [said, ...lateNames(vaults).map((name) => t('passwords.fill.late', { name }))].filter(Boolean)
    .map((text, i) => h(Text, { key: i, style: { fontSize: size, color: i === 0 && said ? noticeColor(th) : th.textDim, padding: 6, textAlign: 'start' } }, text));
}
// Where to save, with several vaults: the open ones, the last one used first. value: a vault's number, or null (none chosen)
export function VaultPick({ vaults, value, onChange, focusable = true }) {
  const th = useTheme();
  return h(DenyView, { handsDeny: 'never', protected: true, accessibilityRole: 'radiogroup', accessibilityLabel: t('passwords.fill.saveIn'), style: { flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: 6 } },
    h(Text, { style: { fontSize: 12, color: th.textDim, textAlign: 'start' } }, t('passwords.fill.saveIn')),
    saveOrder(vaults).map((v) => {
      const on = v.no === value;
      return h(View, { key: v.no, onClick: () => onChange(v.no), focusable, accessibilityRole: 'radio', accessibilityState: { checked: on }, accessibilityLabel: v.name,
        style: { maxWidth: 270, height: 24, paddingHorizontal: 10, borderRadius: 12, justifyContent: 'center', backgroundColor: on ? th.accent : th.control, border: `1px solid ${on ? th.accent : th.separator}` } },
      h(Text, { style: { fontSize: 12, fontWeight: on ? 600 : 500, color: on ? '#fff' : th.text, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' } }, v.name));
    }));
}

// While a sign-in waits for the person to choose another vault or to unlock the one that locked: which are open, every two
// seconds (a look isn't using a vault: it locks by itself all the same), for ten minutes: as long as lord-server keeps a sign-in's
// password (seckeep.h). fn(openVaults(true))
export function useOpenAgain(on, fn) {
  const cb = useRef(fn);
  cb.current = fn;
  useEffect(() => {
    if (!on) return undefined;
    let live = true;
    let left = 300;
    const id = setInterval(async () => {
      if (!left--) { clearInterval(id); return; }
      const now = await openVaults(true);
      if (live) cb.current(now);
    }, 2000);
    return () => { live = false; clearInterval(id); };
  }, [on]);
}

// Where a sign-in is saved: saveStep's state (vaultfill.js) for <SaveLoginOffer> and the Terminal's bar, with what goes on by itself: the
// look for a vault while none is chosen, and somebody else coming to see the screen. only: what is done to each look (onlyFirst, or nothing).
// → [state, step, look]; look() asks again, and resolves once the state has it
export function useSaving(only = (v) => v) {
  const [st, step] = useReducer(saveStep, SAVE_START);
  const watched = useWatched(), live = useRef(true);
  useEffect(() => () => { live.current = false; }, []);
  useEffect(() => { if (watched) step({ t: 'watched' }); }, [watched]);
  const take = (vaults) => { if (live.current) step({ t: 'look', vaults: only(vaults) }); };
  useOpenAgain(!!st.vaults && st.to === null && !st.busy && !st.done, take);
  return [st, step, async () => take(await openVaults(true))];
}
const NOTES = { locked: 'passwords.saveOffer.locked', failed: 'passwords.saveOffer.failed', waiting: 'passwords.saveOffer.waiting', notSaved: 'passwords.fill.notSaved', watched: 'passwords.fill.watched',
  notLooked: 'passwords.fill.notLooked', mayBeSaved: 'passwords.fill.mayBeSaved', both: 'passwords.fill.both' };
// what has to be said about it, under the question
export function SaveNotes({ st }) {
  const th = useTheme();
  return saveNotes(st).map(([what, name]) => h(Text, { key: what, style: { fontSize: 12, color: what === 'locked' ? th.textDim : what === 'failed' && !st.vaults ? '#ff453a' : noticeColor(th), textAlign: 'start' } }, t(NOTES[what], { name })));
}

const SAVE_WAIT_MS = 10000;      // without an answer by then, it is said that it may be saved, and it can be sent again

// login: as saveLogin, plus `hosts` (every address that server goes by) for "already kept"; onDone('saved' | 'skip')
// once the person answered, or at once when there is nothing to offer (no Passwords vault, or a login for that host and
// user is kept already). style: where it goes (a sheet's own row by default).
// With several vaults it says in which one, and asks; a password JavaScript has (no login.kept) goes to the principal, as ever.
export function SaveLoginOffer({ login, hosts, onDone, style }) {
  const th = useTheme();
  const [shown, setShown] = useState(false);
  const [st, step, look] = useSaving(login.kept ? undefined : onlyFirst);
  const { vaults, to, busy } = st;
  const done = useRef(false), id = useRef(''), sent = useRef({ n: 0, no: null });
  if (!id.current) id.current = newItemId();          // this offer is one item, however many times it is saved
  const mine = { ...login, id: id.current, ...(login.kept ? { kept: true } : null) };
  const finish = (how) => { if (!done.current) { done.current = true; onDone(how); } };
  useEffect(() => {
    let live = true;
    (async () => {
      const found = await openVaults(), all = login.kept ? found : onlyFirst(found);
      const s = all ? 'unlocked' : await passwordsState();
      if (!live) return;
      if (!s || !loginEntry(mine)) { finish('skip'); return; }
      if (all) step({ t: 'look', vaults: all }); else step({ t: 'one', locked: s === 'locked' });
      let list = all ? all.entries : [];
      if (s === 'unlocked' && !all) try { list = (await vaultRequest('list')).entries || []; } catch (e) { /* locked meanwhile: asked below */ }
      if (!live) return;
      if (alreadySaved(list, loginHosts(login.host, hosts || []), login.user)) finish('skip'); else setShown(true);
    })();
    return () => { live = false; };
  }, []);
  useEffect(() => { if (st.done) finish('saved'); }, [st.done]);
  if (!shown) return null;
  const save = async () => {
    if (busy) return;
    if (vaults && to === null) { await look(); return; }      // which one is asked first
    const no = vaults ? to : ONE_VAULT, n = sent.current.n + 1;
    sent.current = { n, no };
    step({ t: 'send' });
    // lord-vault may need a minute on a slow disk: nothing waits for it, and its word is heard whenever it comes
    const late = setTimeout(() => { if (sent.current.n === n) step({ t: 'said', no, word: 'late' }); }, SAVE_WAIT_MS);
    let word;
    // login.kept ({ token, tag, target }): the password is a kept one in lord-server, which writes the entry itself
    if (login.kept) word = await saveKept(login.kept.token, login.kept.tag, login.kept.target, loginEntry(mine), ...(vaults ? [no, openingOf(vaults, no)] : []));
    else word = await saveLogin(mine).then(() => 'ok', (e) => (e.code === 'locked' ? 'locked' : e.code === 'crash' ? 'late' : 'failed'));
    clearTimeout(late);
    if (word === 'ok' || sent.current.n === n || sent.current.no !== no) step({ t: 'said', no, word });      // of an earlier try in the same one, only that it is saved
  };
  const entry = loginEntry(mine), shut = st.locked || !!st.lost || (!!vaults && !vaults.vaults.length && !vaults.watched && !vaults.failed);
  return h(vaults ? DenyView : View, { ...(vaults ? { handsDeny: 'never', protected: true } : null), style: { gap: 6, ...style } },
    h(View, { style: { flexDirection: 'row', alignItems: 'center', gap: 8 } },
      h(Text, { style: { fontSize: 14 } }, '🔑'),
      h(Text, { style: { flex: 1, minWidth: 0, fontSize: 13, color: th.text, textAlign: 'start' } }, t('passwords.saveOffer.ask', { title: entry ? entry.title : '' }))),
    h(SaveNotes, { st }),
    several(vaults) ? h(VaultPick, { vaults, value: to, onChange: (no) => step({ t: 'choose', no }) }) : null,
    h(View, { style: { flexDirection: 'row', justifyContent: 'flex-end', gap: 8 } },
      shut ? h(Button, { label: t('passwords.saveOffer.open'), onClick: () => launchApp('passwords') }) : null,
      h(Button, { label: t('passwords.saveOffer.notNow'), onClick: () => finish('skip') }),
      h(Button, { primary: true, label: t('passwords.saveOffer.save'), disabled: !!busy || (several(vaults) && to === null) || !!(vaults && vaults.watched), onClick: save })));
}
