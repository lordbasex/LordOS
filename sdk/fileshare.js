// fileshare.js — folder sharing on the local network (Settings → Sharing; docs/FOLDER-SHARING.md): lord.fileshare and the
// fileshare-* admin actions. The desktop's own context only; an isolated app has none of it.
import { admin } from './admin.js';
import { parseStatus } from './filesharemodel.js';

const NONE = { installed: false, on: false, listening: false, clients: [] };

export const fileshare = {
  available: () => typeof lord.fileshare !== 'undefined',
  // without root: is Samba installed, is it on, does it listen and which addresses are connected
  live() {
    if (typeof lord.fileshare === 'undefined') return NONE;
    try { return { ...NONE, ...lord.fileshare.status() }; } catch (e) { return NONE; }
  },
  // root's side: the folders (somebody else's without a path) and who has a sharing password
  status() {
    const lines = [];
    return admin.run('fileshare-status', '', (l) => lines.push(l), { quiet: true }).then(() => parseStatus(lines));
  },
  // from two secret fields: lord-server compares them and puts the request together
  setPassword: (user, handle, repeat) => admin.sent(lord.fileshare.setPassword(user, handle, repeat), 'fileshare-password'),
  // from an ordinary field, when there is no secret one (remote desktop, on-screen keyboard)
  setPasswordText: (user, text) => admin.run('fileshare-password', `set\n${user}\n${text}`, null, { quiet: true }),
};
