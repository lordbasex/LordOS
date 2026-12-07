// lan.js — Files → Network (docs/FILES.md, "Network"). lord.lan runs one bounded pass over the local
// network, off until the page opens; JS names no address, port or socket there. Mounting a share is
// the closed share-mount action: everything in it is validated again as root.
//
//   lan.available()                              a build with lord.lan
//   lan.start(asked) / lan.stop()                start(): false while one runs or the last is recent
//   lan.poll()                                   { state, running, probed, total, hosts: [...] }
//   lan.mount({ kind, addr, share, user, domain, password })    → the folder it was mounted on
//   lan.unmount(path)
//   lan.saved(kind, addr, share) / lan.remember(...) / lan.forget(...)      the password, in the keyring only
//   lan.savedInfo(kind, addr, share)             what was remembered, by name only: { user, service, account } (no secret is
//                                                read: lord-server reads it itself when it is used, js_secsrc.h { saved })
// password: its text, or a source (a kept one { k }, the saved one { saved }: docs/TEXT-INPUT-SECRET.md)
import { admin } from './admin.js';
import { keyring } from './vault.js';

const OWNER = 'files';
const service = (kind, addr, share) => `${kind}://${addr}/${share}`;

export const lan = {
  available: () => typeof lord !== 'undefined' && !!lord.lan,
  start: (asked = false) => lord.lan.start(asked),
  stop: () => lord.lan.stop(),
  poll: () => { try { return JSON.parse(lord.lan.poll()); } catch (e) { return { state: 'idle', running: false, probed: 0, total: 0, hosts: [] }; } },
  // the shares a server shows this user: { state: 'done' | 'denied' | 'off-link' | …, shares }
  async listShares({ addr, user = '', domain = '', password = '' }) {
    // (a source that can't be read, a locked keyring for the saved one, throws: the list failed)
    try { if (!lord.lan.listShares(addr, domain, user, password)) return { state: 'failed', shares: [] }; } catch (e) { return { state: 'failed', shares: [], code: e.code }; }
    for (;;) {
      await new Promise((r) => setTimeout(r, 150));
      const s = JSON.parse(lord.lan.listPoll());
      if (s.state !== 'running') return s;
    }
  },
  // sftp, ftp, ftps and WebDAV as a folder, rdp and vnc as a window: { state, package, path }
  // onConfirm(fingerprint) → Promise<bool>: a key or certificate seen for the first time
  async connect({ kind, host, port = 0, user = '', domain = '', password = '', path = '' }, onConfirm) {
    try { if (!lord.lan.connect(kind, host, port, user, domain, password, path)) return { state: 'refused', package: '', path: '' }; } catch (e) { return { state: 'failed', package: '', path: '', code: e.code }; }
    for (;;) {
      await new Promise((r) => setTimeout(r, 150));
      const s = JSON.parse(lord.lan.connectPoll());
      if (s.state === 'confirm') { lord.lan.connectTrust(s.print, onConfirm ? await onConfirm(s.print) : false); await new Promise((r) => setTimeout(r, 200)); continue; }
      if (s.state !== 'running') return s;
    }
  },
  disconnect: (path) => lord.lan.disconnect(path),
  mount: ({ kind, addr, share, user = '', domain = '', password = '' }) => (password && typeof password === 'object'
    // a source: lord-server reads the password and builds the same share-mount request itself
    ? admin.sent(lord.lan.mount(kind, addr, share, user, domain, password), 'share-mount')
    : admin.run('share-mount', [kind, addr, share, user, domain, password].join('\n'), null, { quiet: true })).then((p) => String(p || '').trim()),
  unmount: (path) => admin.run('share-unmount', path, null, { quiet: true }),
  // what was remembered for this share: { user, password }, or null (no keyring, locked, nothing saved)
  async saved(kind, addr, share) {
    try {
      const it = (await keyring.list(OWNER)).find((x) => x.service === service(kind, addr, share));
      if (!it) return null;
      const full = await keyring.get(OWNER, { service: it.service, account: it.account });
      return full ? { user: it.account, password: full.secret } : null;
    } catch (e) { return null; }
  },
  async savedInfo(kind, addr, share) {
    try {
      const it = (await keyring.list(OWNER)).find((x) => x.service === service(kind, addr, share));
      return it ? { user: it.account, service: it.service, account: it.account } : null;
    } catch (e) { return null; }
  },
  service,
  remember: (kind, addr, share, user, password, label) => keyring.set(OWNER, { service: service(kind, addr, share), account: user, secret: password, label }),
  forget: (kind, addr, share, user) => keyring.remove(OWNER, { service: service(kind, addr, share), account: user }).catch(() => {}),
};
