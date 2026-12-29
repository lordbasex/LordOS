// fileshare.js — folder sharing on the local network (Settings → Sharing; docs/FOLDER-SHARING.md): lord.fileshare and the
// fileshare-* admin actions. The desktop's own context only; an isolated app has none of it.
import { admin } from './admin.js';
import { errorText, statusText } from './errors.js';
import { t } from './i18n.js';
import { notify } from './notify.js';
import { wm } from './windows.js';
import { onArg, parseStatus, pausedBy } from './filesharemodel.js';

const NONE = { installed: false, on: false, listening: false, clients: [], net: null };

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

// "Folder sharing is paused on Café", once for each network of the session, for whoever can turn it on there. It only looks
// (one file that is there while sharing is on); pausing is the system's own doing, with or without a session
const LOOK_EVERY = 15000;
const told = new Set();
let started = false, before = null;
const openPage = () => wm.open('settings', { args: { section: 'sharing', page: 'folders' } });
function look() {
  const p = pausedBy(fileshare.live());
  if (!p) { before = null; return; }
  if (before !== p.key) { before = p.key; return; }        // seen twice: not a network that is only just connecting
  if (told.has(p.key)) return;
  told.add(p.key);
  const here = () => admin.run('fileshare-set', onArg(p)).then((ok) => notify({ app: 'settings', title: statusText(ok) }), (e) => notify({ app: 'settings', title: errorText(e) }));
  notify({
    app: 'settings',
    title: t('settings.sharing.fs.notice'),
    body: p.name ? t('settings.sharing.fs.pausedOn', { name: p.name }) : t('settings.sharing.fs.paused'),
    // a click on the notice only looks: saying yes to a network takes the button, and says yes to this one alone
    defaultAction: { id: 'open', run: openPage },
    actions: [p.can ? { id: 'here', label: t('settings.sharing.fs.shareHere'), run: here } : { id: 'open', label: t('shell.remote.blockedOpen'), run: openPage }],
  });
}
export function startFileshareNotice() {
  if (started || !fileshare.available() || typeof lord.greeter !== 'undefined') return;
  started = true;
  setInterval(() => { if (admin.available() && lord.system.info().admin) look(); }, LOOK_EVERY);
}
