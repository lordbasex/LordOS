// flatpak_folders_model_test.mjs — the desktop's decisions about the folders a Flatpak app may change
// (sdk/flatpakfoldersmodel.js; docs/FLATPAK.md, "Folders an app may change"): the steps of "Open with" for each answer,
// with the app running or not, Settings' lists from lord.flatpak.folders(), the apps offered, how a folder is shown.
//
//   node tests/flatpak_folders_model_test.mjs        (from server/; run_suites.sh runs it when node exists)
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const M = await import(path.join(here, '../../sdk/flatpakfoldersmodel.js'));

let n = 0, bad = 0;
const eq = (name, got, want) => {
  n++;
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g !== w) { bad++; console.log(`✗ ${name}: want ${w}, got ${g}`); }
};

// ---- "Open with" ----
for (const k of ['none', 'allowed', 'only', 'fixed']) eq(`${k}: just launched`, M.openSteps(k, null, false), ['launch']);
eq('asked, cancelled: nothing', M.openSteps('ask', null, false), []);
eq('only this file: remembered, then the lent copy', M.openSteps('ask', 'file', false), ['only', 'launch']);
eq('the folder, app not running: allowed first, opened in place', M.openSteps('ask', 'folder', false), ['allow', 'launch']);
eq('the folder, app running: the file first (its view has no folder yet), then allowed, then told',
  M.openSteps('ask', 'folder', true), ['launch', 'allow', 'notice']);
eq('an unknown answer: nothing', M.openSteps('ask', 'other', false), []);

// ---- Files' menu and Settings' Add… ----
eq('grant, not running', M.grantSteps(false), ['allow']);
eq('grant, running: told it applies next time', M.grantSteps(true), ['allow', 'notice']);

// ---- why ----
eq('why: known', M.whyKey('hidden'), 'flathub.folders.why.hidden');
eq('why: unknown is a write failure', M.whyKey('weird'), 'flathub.folders.why.write');
eq('why: full', M.whyKey('full'), 'flathub.folders.why.full');

// ---- the lists ----
const data = { apps: {
  'org.libreoffice.LibreOffice': { allow: [{ path: '/home/u/b', ok: true }, { path: '/home/u/a', ok: false }, { path: 'rel', ok: true }, null, 7],
    only: ['/home/u/z', 3, '/home/u/y'] },
  'org.gnome.TextEditor': { allow: 'not a list' },
} };
eq('one app: sorted, bad ones left out', M.listFor(data, 'org.libreoffice.LibreOffice'),
  { allow: [{ path: '/home/u/a', ok: false }, { path: '/home/u/b', ok: true }], only: ['/home/u/y', '/home/u/z'] });
eq('a wrong shape: empty', M.listFor(data, 'org.gnome.TextEditor'), { allow: [], only: [] });
eq('not listed: empty', M.listFor(data, 'org.other.App'), { allow: [], only: [] });
eq('no data: empty', M.listFor(null, 'x'), { allow: [], only: [] });
eq('an inherited name is no app', M.listFor(data, 'constructor'), { allow: [], only: [] });
eq('ok must be true', M.listFor({ apps: { a: { allow: [{ path: '/x', ok: 'yes' }] } } }, 'a').allow[0].ok, false);

// ---- the apps ----
const apps = [{ kind: 'linux', name: 'Gedit', desktopId: 'gedit' }, { kind: 'flatpak', flatpakId: 'org.libreoffice.LibreOffice', name: 'LibreOffice' },
  { kind: 'flatpak', flatpakId: 'org.gnome.TextEditor', name: 'Text Editor' }, { kind: 'flatpak', flatpakId: 'org.libreoffice.LibreOffice', name: 'dup' },
  { kind: 'flatpak', name: 'no id' }, { kind: 'app', id: 'files', name: 'Files' }];
eq('only Flatpak apps, once each, by name', M.flatpakApps(apps).map((a) => a.id), ['org.libreoffice.LibreOffice', 'org.gnome.TextEditor']);
eq('none', M.flatpakApps(null), []);

// ---- shown ----
eq('in the home', M.shownPath('/home/u/a-validar/qa-flatpak', '/home/u'), '~/a-validar/qa-flatpak');
eq('the home', M.shownPath('/home/u', '/home/u'), '~');
eq('a prefix that is not the home', M.shownPath('/home/user2/x', '/home/u'), '/home/user2/x');
eq('a disk', M.shownPath('/media/u/Disk/Work', '/home/u'), '/media/u/Disk/Work');
eq('folder name', M.folderName('/home/u/a-validar/qa-flatpak'), 'qa-flatpak');
eq('folder name of a bad value', M.folderName(null), '');

console.log(`flatpak-folders-model-test: ${n - bad}/${n} passed`);
process.exit(bad ? 1 : 0);
