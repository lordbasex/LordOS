// flatpaklent.js — the desktop's side of "Open with" for a Flatpak app through a lent copy (server/src/fplent.c;
// docs/FLATPAK.md, "The lent folder for Open with").
//
// A file opened in a Flatpak app from a folder that is read-only in the app's view goes to the app as a copy in its own
// ~/.var/app/<id>/lordos-lent/; lord-server puts the app's version back atomically when the app saves and when it exits.
// Here only what the person sees: lord-server's "flatpak-lent" events ({ state, token, app, name, folder, saved, path })
// become notifications, and copies that couldn't be put back (also those of an earlier session) are offered for
// recovery. Nothing here names a path to lord-server: lentRecover/lentDiscard take the tokens it made.
//
//   startFlatpakLent()       once, by startHardware: the kept version's name in the person's language, pending copies
//   flatpakLentEvent(data)   the "flatpak-lent" event (hardware.jsx)
import { t, locale } from './i18n.js';
import { notify, dismissNotification } from './notify.js';
import { revealPath } from './sysopen.js';

const has = (fn) => typeof lord !== 'undefined' && lord.apps && typeof lord.apps[fn] === 'function';
const shown = new Map();         // token → the notification offering its recovery

function setLabel() {
  // "{name} (from {app})": both kept as they are, lord-server fills them in
  if (has('lentLabel')) { try { lord.apps.lentLabel(t('flathub.lent.keptName')); } catch (e) { /* the English default stays */ } }
}

function offer(p) {
  if (!p || !p.token || shown.has(p.token)) return;
  const done = () => { dismissNotification(shown.get(p.token)); shown.delete(p.token); };
  const id = notify({
    app: 'files',
    title: t('flathub.lent.pendingTitle', { name: p.name }),
    body: t('flathub.lent.pendingBody', { app: p.app, folder: p.folder }),
    sticky: true,
    actions: [
      { id: 'recover', label: t('flathub.lent.recover'), run: () => {
        const ok = has('lentRecover') && lord.apps.lentRecover(p.token);
        done();
        if (!ok) notify({ app: 'files', title: t('flathub.lent.recoverFailed', { name: p.name }) });
      } },
      { id: 'discard', label: t('flathub.lent.discard'), run: () => {
        const ok = has('lentDiscard') && lord.apps.lentDiscard(p.token);
        done();
        if (!ok) notify({ app: 'files', title: t('flathub.lent.discardFailed', { name: p.name }) });
      } },
    ],
  });
  shown.set(p.token, id);
}

function offerPending() {
  if (!has('lentPending')) return;
  let list = [];
  try { list = lord.apps.lentPending() || []; } catch (e) { list = []; }
  for (const p of list) offer(p);
}

let started = false;
export function startFlatpakLent() {
  setLabel();
  if (!started) { started = true; locale.subscribe(setLabel); }    // a kept version is named in the current language
  offerPending();
}

export function flatpakLentEvent(d) {
  if (!d || typeof d !== 'object') return;
  switch (d.state) {
    case 'conflict':
      notify({
        app: 'files',
        title: t('flathub.lent.conflictTitle', { name: d.name, app: d.app }),
        body: t('flathub.lent.conflictBody', { app: d.app, saved: d.saved }),
        actions: d.path ? [{ id: 'show', label: t('flathub.lent.show'), run: () => revealPath(d.path) }] : [],
      });
      break;
    case 'failed':
      notify({ app: 'files', title: t('flathub.lent.failedTitle', { name: d.name, app: d.app }), body: t('flathub.lent.failedBody') });
      break;
    case 'trashed':
      // a "Save As" into the copy's folder: when the app exited those files went to the Trash, never deleted
      notify({
        app: 'files',
        title: t('flathub.lent.trashedTitle', { name: d.name, app: d.app }),
        body: t('flathub.lent.trashedBody', { app: d.app }),
        actions: d.path ? [{ id: 'show', label: t('flathub.lent.show'), run: () => revealPath(d.path) }] : [],
      });
      break;
    case 'pending': offerPending(); break;
    // Recover and Move to Trash are queued (lord-server copies off its main thread): only a failure comes back
    case 'recover-failed': notify({ app: 'files', title: t('flathub.lent.recoverFailed', { name: d.name }) }); offerPending(); break;
    case 'discard-failed': notify({ app: 'files', title: t('flathub.lent.discardFailed', { name: d.name }) }); offerPending(); break;
    case 'remote':
      notify({ app: 'files', title: t('flathub.lent.readOnlyTitle', { name: d.name, app: d.app }), body: t('flathub.lent.remoteBody') });
      break;
    case 'big':
      notify({ app: 'files', title: t('flathub.lent.readOnlyTitle', { name: d.name, app: d.app }), body: t('flathub.lent.bigBody', { app: d.app }) });
      break;
    default: break;
  }
}
