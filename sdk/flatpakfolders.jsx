// flatpakfolders.jsx — the folders a Flatpak app may change, the person's side (server/src/fpfolders.h; docs/FLATPAK.md,
// "Folders an app may change"; approved by the maintainer 2026-11-29). A Flatpak app's home is read-only in its view but
// for its own data, the person's folders and the opened file; LordOS can't see an app's own Save dialog failing, so the
// question is asked where LordOS does see the intent:
//
//   openWithFlatpak(app, path)   Files' "Open with": a file whose folder is read-only in the app's view, the first time
//                                for that app and folder: "Only this file" (a lent copy, as before; remembered) or "Allow
//                                the folder" (added to the list, the app then opens the file in place)
//   grantFolder(folder, apps)    Files' "Let a Flatpak app save here…": pick the app, confirm
//   allowFolderFor(app, folder)  Settings → Flatpak → the app's page, Add… (after LordOS's own folder picker)
//   <FlatpakFolderSheets />      the sheets, in the window that asks (Files); without one mounted nothing is asked and the
//                                file is lent as before
//
// Every answer is the person's own: the sheets are handsDeny (an AI agent's click or key is refused) and lord-server
// refuses lord.flatpak.allowFolder / revokeFolder / folderFileOnly to an agent's input (hands_native_guard). lord-server
// checks every folder again (canonical, no link, not hidden, not protected, in the home or the person's mounts).
import { useEffect } from 'react';
import { useAppWindow } from './components.jsx';
import { Text } from '@lordos/runtime';
import { t } from './i18n.js';
import { createStore, useStore } from './store.js';
import { notify } from './notify.js';
import { WindowSheet } from './layers.js';
import { useTheme } from './theme.js';
import { ConfirmDialog, ChoiceDialog, typeScale } from './controls.jsx';
import { openSteps, grantSteps, whyKey, shownPath, folderName } from './flatpakfoldersmodel.js';

export const folderAsk = createStore(null);   // { type: 'open' | 'pick' | 'confirm', app, apps, folder, win, resolve }
// the windows that can ask (each mounted FlatpakFolderSheets): window id → { focused }, in the order they mounted. A
// question shows in one of them only: the focused one, else the last one opened
const hosts = new Map();
const hostFor = () => {
  let last = null;
  for (const [id, h] of hosts) { if (h.focused) return id; last = id; }
  return last;
};

const has = (fn) => typeof lord !== 'undefined' && lord.flatpak && typeof lord.flatpak[fn] === 'function';
const home = () => { try { return lord.fs.home(); } catch (e) { return ''; } };
const shown = (folder) => shownPath(folder, home());
export const flatpakRunning = (id) => { try { return has('running') && lord.flatpak.running(id) === true; } catch (e) { return false; } };

function ask(req) {
  return new Promise((resolve) => {
    const prev = folderAsk.get();
    if (prev) prev.resolve(null);               // one question at a time: an older one is cancelled
    folderAsk.set({ ...req, win: req.win ?? hostFor(), resolve });
  });
}
function answer(v) {
  const q = folderAsk.get();
  folderAsk.set(null);
  if (q) q.resolve(v);
}

function failed(app, folder, why) {
  const title = app.name ? t('flathub.folders.failedTitle', { app: app.name, folder: folderName(folder) }) : t('flathub.folders.failedFolder', { folder: folderName(folder) });
  notify({ app: 'files', title, body: t(whyKey(why)) });
}
const nextStart = (app, folder) => notify({ app: 'files', title: t('flathub.folders.nextStartTitle', { app: app.name }),
  body: t('flathub.folders.nextStartBody', { app: app.name, folder: shown(folder) }) });

// → "" when allowed, else why (whyKey)
function allow(app, folder) {
  if (!has('allowFolder')) return 'write';
  try { return lord.flatpak.allowFolder(app.id, folder) || ''; } catch (e) { return 'write'; }
}

// app: { id (the Flatpak id), name }
export async function openWithFlatpak(app, path) {
  const launch = () => { try { return lord.apps.launchFlatpakWith(app.id, path); } catch (e) { return false; } };
  let st = { kind: 'none', folder: '' };
  try { if (has('openFolder')) st = lord.flatpak.openFolder(app.id, path) || st; } catch (e) { /* as before */ }
  let a = null;
  if (st.kind === 'ask') {
    if (!hosts.size) return launch();           // nowhere to ask: lent as before
    a = await ask({ type: 'open', app, folder: st.folder });
  }
  const steps = openSteps(st.kind, a, a === 'folder' && flatpakRunning(app.id));
  let ok = true;
  for (const s of steps) {
    if (s === 'only') { try { lord.flatpak.folderFileOnly(app.id, st.folder, true); } catch (e) { /* asked again next time */ } }
    else if (s === 'allow') { const why = allow(app, st.folder); if (why) { failed(app, st.folder, why); } }
    else if (s === 'launch') ok = launch() !== false && ok;
    else if (s === 'notice') nextStart(app, st.folder);
  }
  return ok;
}

// Settings' Add…: → "" or why; the person is told when it applies only from the next start
export function allowFolderFor(app, folder) {
  const running = flatpakRunning(app.id);
  for (const s of grantSteps(running)) {
    if (s === 'allow') { const why = allow(app, folder); if (why) return why; }
    else if (s === 'notice') nextStart(app, folder);
  }
  return '';
}

// Files' "Let a Flatpak app save here…": apps from flatpakApps (flatpakfoldersmodel.js)
export async function grantFolder(folder, apps) {
  const why = has('folderOk') ? lord.flatpak.folderOk(folder) : 'write';
  if (why) { failed({ id: '', name: '' }, folder, why); return false; }
  if (!apps || !apps.length) { notify({ app: 'files', title: t('flathub.folders.noApps') }); return false; }
  if (!hosts.size) return false;
  const win = hostFor();
  let app = apps.length === 1 ? apps[0] : null;
  if (!app) {
    const id = await ask({ type: 'pick', apps, folder, win });
    app = apps.find((x) => x.id === id) || null;
    if (!app) return false;
  }
  if ((await ask({ type: 'confirm', app, folder, win })) !== 'ok') return false;
  const w = allowFolderFor(app, folder);
  if (w) { failed(app, folder, w); return false; }
  notify({ app: 'files', title: t('flathub.folders.allowedTitle', { app: app.name, folder: folderName(folder) }) });
  return true;
}

export function FlatpakFolderSheets() {
  const q = useStore(folderAsk);
  const th = useTheme();
  const { id: win, focused } = useAppWindow() || {};
  const key = win ?? 'shell';
  useEffect(() => {
    hosts.set(key, { focused: !!focused });
    return () => { hosts.delete(key); if (folderAsk.get()?.win === key) answer(null); };
  }, [key]);
  useEffect(() => { const h = hosts.get(key); if (h) h.focused = !!focused; }, [focused]);
  if (!q || q.win !== key) return null;
  const name = folderName(q.folder);
  return (
    <WindowSheet>{(area) => (
      q.type === 'open' ? (
        <ChoiceDialog area={area} handsDeny="never" title={t('flathub.folders.askTitle', { app: q.app.name, folder: name })}
          detail={t('flathub.folders.askDetail', { app: q.app.name, folder: shown(q.folder) })}
          choices={[{ id: 'file', label: t('flathub.folders.onlyFile') }, { id: 'folder', label: t('flathub.folders.allowFolder'), primary: true }]}
          dflt="file" cancelLabel={t('flathub.folders.cancel')} onChoose={answer} onCancel={() => answer(null)}>
          <Text style={{ fontSize: typeScale.callout, color: th.textDim, lineHeight: 1.4, textAlign: 'start' }}>{t('flathub.folders.askHint')}</Text>
        </ChoiceDialog>
      ) : q.type === 'pick' ? (
        <ChoiceDialog area={area} handsDeny="never" title={t('flathub.folders.pickTitle', { folder: name })} detail={t('flathub.folders.pickDetail')}
          choices={q.apps.map((a) => ({ id: a.id, label: a.name }))} dflt="cancel" cancelLabel={t('flathub.folders.cancel')}
          onChoose={answer} onCancel={() => answer(null)} />
      ) : (
        <ConfirmDialog area={area} handsDeny="never" title={t('flathub.folders.askTitle', { app: q.app.name, folder: name })}
          detail={t('flathub.folders.confirmDetail', { app: q.app.name, folder: shown(q.folder) })}
          okLabel={t('flathub.folders.allowFolder')} cancelLabel={t('flathub.folders.cancel')} cautious
          onOk={() => answer('ok')} onCancel={() => answer(null)} />
      )
    )}</WindowSheet>
  );
}
