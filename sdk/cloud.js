// cloud.js — Cloud: the person's cloud storage accounts (lord.cloud, server/src/cloud, docs/CLOUD.md section 17).
//
//   const st = useCloud()              live State: { available, service, options, accounts, signin, recent }
//   cloud.available() / cloud.state()
//   cloud.providers() → Promise<[{ kind, label, description, group, verified, website?, fields, questions? }]> (asked fresh, 17.2)
//   cloud.beginSignIn(kind, name, { clientId, clientSecret }) → { id, url, expiresAt } | { error }
//   cloud.openSignInPage(id) / cloud.cancelSignIn(id)
//   cloud.add(kind, name, fields) → { id } | { question } | { error, field? }   cloud.answer(state, value) → Promise, the same (17.2)
//   cloud.remove(id, { discardPending }) → { ok } | { error: 'pending', files }
//   cloud.setEnabled(id, on, { how: 'ask' | 'wait' | 'force' }) → { ok, waiting? } | { error: 'busy', files, open, moving }
//     off keeps the account's settings and sign-in: on again mounts it without a new sign-in
//   cloud.rename(id, name) / refreshAbout(id) / websiteUrl(id)
//   cloud.status(paths) → { [path]: { st, pct?, error? } }       cloud.keep(paths) / unkeep(paths)
//   cloud.browse(path): a folder Files shows (7.3), nothing waited for
//   cloud.free(paths) → { freed, skipped: [{ path, reason }] }
//   cloud.link(path, expire) → Promise<{ url } | { error }>       cloud.unlink(path) → Promise<{ ok } | { error }>
//   cloud.links(id) → [{ path, url, expires, made }]
//   cloud.emptyTrash(id) → Promise   cloud.measure(id) → Promise<{ bytes, count }>   cloud.delete(paths) → Promise (17.2)
//   cloud.pause(id|null) / resume(id|null) / setOptions({ … }) / restart() / showLog()
//   Encrypted folders (docs/design/CLOUD-ENCRYPTION.md, #265): cloud.cryptDraft(parentId, folder, { names, encoding,
//   passphrase?, salt? }) → Promise<{ ok, existing, made, names, encoding } | { error }> (without a passphrase lord-server
//   makes the key); cloud.exportKit('draft' | id, path, labels) → Promise<{ ok } | { error }> (lord-server writes the file:
//   the key never reaches JS); cloud.addCrypt(name, { confirmed }) → Promise<{ id } | { error }>; cloud.cryptDrop()
//   Phase 2: cloud.kitRead(path) → { ok, accounts, folder, names, encoding, kind, name } | { error };
//   cloud.importCrypt(parentId, name) → Promise<{ id } | { error: 'cloud.kitWrongKey' … }>; cloud.deleteKit() → { ok }
//
// lord-server's cloud thread is rclone's only client; JS never reaches it. The state is pushed (__lordCloud),
// at most twice a second, never polled. The two calls that talk to the provider (link, unlink) answer later.
import { createStore, useStore } from './store.js';
import { settings } from './settings.js';
import { setChosenColors } from './cloudmodel.js';
import { wm } from './windows.js';
import { intoNewFile } from './fs.js';
import { defaultOpenerId } from './defaults.js';

const has = () => typeof lord !== 'undefined' && !!lord.cloud;
const EMPTY = {
  available: false,
  service: { running: false, version: '', uptimeS: 0, rssKb: 0, restarts: 0 },
  options: { bwUp: 0, bwDown: 0, pauseOnBattery: true, pauseOnMetered: true, autoFree: true, freeBelowGb: 10 },
  accounts: [], signin: null, recent: [],
};
const read = () => { try { return (has() && lord.cloud.state()) || EMPTY; } catch (e) { return EMPTY; } };

export const cloudState = createStore(read());
const waiting = new Map();      // req → resolve

globalThis.__lordCloud = (st) => { if (st && typeof st === 'object') cloudState.set(() => st); };
globalThis.__lordCloudReply = (req, res) => {
  const done = waiting.get(req);
  if (done) { waiting.delete(req); done(res); }
};

const later = (r) => (r && typeof r.then === 'function' ? r : r && r.req ? new Promise((resolve) => waiting.set(r.req, resolve)) : Promise.resolve(r || { error: 'cloud.failed' }));
// a call of 17.2 the running lord-server may not have yet
const maybe = (name, ...args) => (has() && typeof lord.cloud[name] === 'function' ? later(lord.cloud[name](...args)) : Promise.resolve({ error: 'cloud.unavailable' }));
const paths = (p) => (Array.isArray(p) ? p : [p]).map(String);

// lord-server opens the sign-in page itself; if the default browser isn't a Linux app it can launch, the session does
function openHere(url) {
  try {
    const def = defaultOpenerId('x-scheme-handler/http') || defaultOpenerId('x-scheme-handler/https');
    return !!def && lord.apps.launchUri(def.replace(/\.desktop$/, ''), url);
  } catch (e) { return false; }
}

export const cloud = {
  available: () => has() && !!lord.cloud.available(),
  state: () => cloudState.get(),
  // 17.2: a Promise, asked of rclone every time (an older server answered a list at once)
  providers: () => (has() ? later(lord.cloud.providers()).then((l) => (Array.isArray(l) ? l : l && l.error ? Promise.reject(l) : [])) : Promise.reject({ error: 'cloud.unavailable' })),
  // { accountId }: Sign In Again for that account (its id, whatever the name)
  beginSignIn: (kind, name, opts = {}) => (has() ? lord.cloud.beginSignIn(String(kind), String(name), {
    // clientSecret: its text, or a secret field's handle (a number: lord-server takes the text itself, docs/TEXT-INPUT-SECRET.md)
    clientId: opts.clientId ? String(opts.clientId) : '', clientSecret: typeof opts.clientSecret === 'number' ? opts.clientSecret : opts.clientSecret ? String(opts.clientSecret) : '',
    accountId: opts.accountId ? String(opts.accountId) : '',
  }) : { error: 'cloud.unavailable' }),
  openSignInPage(id) {
    if (!has()) return false;
    if (lord.cloud.openSignInPage(String(id))) return true;
    const s = cloudState.get().signin;
    return !!(s && s.id === id && s.url) && openHere(s.url);
  },
  cancelSignIn: (id) => has() && lord.cloud.cancelSignIn(String(id)),
  // { id } | { question: { state, name, help, type, examples, isPassword, required, default } } | { error } (17.2 item 3)
  add: (kind, name, fields = {}, opts = {}) => (has() ? later(lord.cloud.add(String(kind), String(name), fields,
    // opts.secrets: { name: handle } for the fields the provider marks secret, typed into secret fields (lord-server
    // writes them into the fields itself and refuses any other name)
    { accountId: opts.accountId ? String(opts.accountId) : '', ...(opts.secrets && Object.keys(opts.secrets).length ? { secrets: opts.secrets } : {}) })) : Promise.resolve({ error: 'cloud.unavailable' })),
  // opts.applyToOthers (default true): a host's new key also for the other accounts that kept its old one (N4)
  answer: (state, value, opts = {}) => maybe('answer', String(state), String(value ?? ''), { applyToOthers: opts.applyToOthers !== false }),
  // a password rclone asks for, typed into a secret field: its handle
  answerSecret: (state, handle) => maybe('answer', String(state), Number(handle) || 0, { applyToOthers: true }),
  emptyTrash: (id) => maybe('emptyTrash', String(id)),
  measure: (id) => maybe('measure', String(id)),
  cancelMeasure: (id) => maybe('cancelMeasure', String(id)),
  // removes them in the cloud through the mount (the provider's own trash where it has one): paths strictly under ~/Cloud/<account>
  // search inside a cloud folder, off the interface's thread (N2): { hits: [{ path, dir, size, mtime }], complete }
  search: (path, needle) => (has() ? later(lord.cloud.search(String(path), String(needle))) : Promise.resolve({ error: 'cloud.unavailable' })),
  delete: (p) => maybe('delete', paths(p)),
  // withEncrypted: also the encrypted folders in it (without it an account that has some answers { error: 'hasEncrypted', names })
  remove: (id, { discardPending = false, withEncrypted = false } = {}) => (has() ? lord.cloud.remove(String(id), { discardPending: !!discardPending, withEncrypted: !!withEncrypted }) : { error: 'cloud.unavailable' }),
  cryptDraft: (parentId, folder, opts = {}) => maybe('cryptDraft', String(parentId), String(folder), {
    names: ['standard', 'obfuscate', 'off'].includes(opts.names) ? opts.names : 'standard',
    ...(opts.encoding ? { encoding: String(opts.encoding) } : {}),
    ...(opts.passphrase ? { passphrase: String(opts.passphrase) } : {}),
    ...(opts.salt ? { salt: String(opts.salt) } : {}),
    // secrets: { passphrase, again, salt }: secret fields' handles; the repeat is compared in lord-server
  }, ...(opts.secrets ? [opts.secrets] : [])),
  // labels: the kit's texts in the person's language (no secret); name: the folder's name in Files
  // the file is made on a worker, and the call refuses the same places again (cloud.kitInCloud, cloud.kitProtected)
  exportKit: (target, path, labels = {}) => {
    if (!has() || typeof lord.cloud.exportKit !== 'function') return Promise.resolve({ error: 'cloud.unavailable' });
    const l = { ...labels };
    return intoNewFile(String(path), 'kit', (file) => maybe('exportKit', String(target), file, l)).catch((e) => ({ error: e.code || 'cloud.kitFailed' }));
  },
  addCrypt: (name, { confirmed = false } = {}) => maybe('addCrypt', String(name), { confirmed: !!confirmed }),
  cryptDrop: () => { if (has() && typeof lord.cloud.cryptDrop === 'function') lord.cloud.cryptDrop(); },
  // phase 2 (Import Encrypted Folder…): the kit file read by lord-server (never its key back), the folder opened after its
  // key was checked through rclone, and that kit file deleted
  kitRead: (path) => (has() && typeof lord.cloud.kitRead === 'function' ? lord.cloud.kitRead(String(path)) : { error: 'cloud.unavailable' }),
  importCrypt: (parentId, name) => maybe('importCrypt', String(parentId), String(name)),
  deleteKit: () => (has() && typeof lord.cloud.deleteKit === 'function' ? lord.cloud.deleteKit() : { error: 'cloud.unavailable' }),
  setEnabled: (id, on, { how = 'ask' } = {}) => (has() && typeof lord.cloud.setEnabled === 'function'
    ? lord.cloud.setEnabled(String(id), !!on, { how: ['ask', 'wait', 'force'].includes(how) ? how : 'ask' }) : { error: 'cloud.unavailable' }),
  rename: (id, name) => (has() ? lord.cloud.rename(String(id), String(name)) : { error: 'cloud.unavailable' }),
  refreshAbout: (id) => has() && lord.cloud.refreshAbout(String(id)),
  // accounts not connected (keyring was locked, offline) try again: call it after unlocking the keyring; null: all
  retry: (id = null) => has() && lord.cloud.retry(id == null ? undefined : String(id)),
  websiteUrl: (id) => (has() ? lord.cloud.websiteUrl(String(id)) : null),
  status: (p) => (has() ? lord.cloud.status(paths(p)) || {} : {}),
  // a folder of an account that Files shows (docs/CLOUD.md 7.3): listed again in the background when it is old, its
  // subfolders listed ahead; the account's `listed` goes up when the folder itself was listed again. force: the person
  // asked (Refresh): from the provider now, at most every 5 seconds per folder, and `listed` goes up in any case
  browse: (path, force = false) => { if (has() && typeof lord.cloud.browse === 'function') lord.cloud.browse(String(path), !!force); },
  keep: (p) => has() && lord.cloud.keep(paths(p)),
  unkeep: (p) => has() && lord.cloud.unkeep(paths(p)),
  free: (p) => (has() ? lord.cloud.free(paths(p)) : { freed: 0, skipped: [] }),
  link: (path, expire = 'never') => (has() ? later(lord.cloud.link(String(path), String(expire))) : Promise.resolve({ error: 'cloud.unavailable' })),
  unlink: (path) => (has() ? later(lord.cloud.unlink(String(path))) : Promise.resolve({ error: 'cloud.unavailable' })),
  links: (id) => (has() ? lord.cloud.links(String(id)) || [] : []),
  pause: (id = null) => has() && lord.cloud.pause(id == null ? undefined : String(id)),
  resume: (id = null) => has() && lord.cloud.resume(id == null ? undefined : String(id)),
  setOptions: (o) => (has() ? lord.cloud.setOptions({ ...o }) : { error: 'cloud.unavailable' }),
  restart: () => has() && lord.cloud.restart(),
  showLog: () => wm.open('logs', { new: true, args: { file: has() ? lord.cloud.logName() : 'cloud.log' } }),
  // Not provided by lord-server in 0.8.8.5 (docs/CLOUD.md 17.1: one bandwidth limit for the whole daemon, metered
  // networks not known yet): an account's own options. Without it Settings disables those rows.
  accountOptionsSupported: () => has() && typeof lord.cloud.setAccountOptions === 'function',
  setAccountOptions: (id, o) => (has() && typeof lord.cloud.setAccountOptions === 'function' ? lord.cloud.setAccountOptions(String(id), o) : undefined),
};

export const useCloud = () => useStore(cloudState);

// the colors chosen in Settings → Cloud (cloudmodel.js accountColor), kept in step with the settings
setChosenColors(settings.get().cloudColors);
settings.subscribe(() => setChosenColors(settings.get().cloudColors));
