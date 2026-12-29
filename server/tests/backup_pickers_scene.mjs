// backup_pickers_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): the places of Backups' jobs
// (#200, docs/BACKUP-JOBS.md 16.5). In a destination's sheet, "Choose a Folder…" opens the system file dialog in folder
// mode without the Cloud accounts, its button is off in a Cloud account's folder (with the note), and nothing is saved
// until the sheet's own button. A place lord-server refuses keeps the sheet open with what was typed. In a job's sheet,
// Choose… adds a folder that isn't copied, relative to the home folder; one outside it, or the home folder itself, shows
// the error and isn't added. New Folder in the dialog makes a folder in the one in view, opens it, and it can be chosen
// (GitHub #262). Prints "ok <name>" or "FAIL <name> <detail>".
import './battery_settings_scene_stubs.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers } from '../../sdk/layers.js';
import { cloudState } from '../../sdk/cloud.js';
import Backup from '../../apps/backup/index.jsx';
import backupEn from '../../assets/locales/en/backup.json';
import errorsEn from '../../assets/locales/en/errors.json';
import cases from './fixtures/backup-status-jobs.json';
import { makeBackup } from './backup_jobs_scene_standin.mjs';

const { texts, parents, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);

const shellCatalog = lord.locale.catalog;
lord.locale.catalog = (lang, ns) => (lang === 'en' && ns === 'backup' ? JSON.stringify(backupEn) : lang === 'en' && ns === 'errors' ? JSON.stringify(errorsEn) : shellCatalog(lang, ns));

// a home folder with Videos and a Cloud account's folder; one USB disk; the Cloud account mounted under ~/Cloud
const HOME = '/home/u', DISK = '/media/u/USB', DRIVE = `${HOME}/Cloud/Drive`;
const TREE = {
  [HOME]: ['Cloud', 'Videos'], [`${HOME}/Cloud`]: ['Drive'], [DRIVE]: ['Photos'], [`${DRIVE}/Photos`]: [],
  [`${HOME}/Videos`]: ['Large'], [`${HOME}/Videos/Large`]: [], [DISK]: ['Saved'], [`${DISK}/Saved`]: [],
};
const made = [];
const dirEntry = (name) => ({ name, dir: true, size: 0, mtime: 0 });
lord.fs = { ...(lord.fs || {}),
  home: () => HOME,
  volumes: () => [{ path: DISK, name: 'USB', fs: 'ext4', total: 1e11, free: 5e10 },
    { path: DRIVE, name: 'Drive', fs: 'fuse.rclone', total: 0, free: 0 }],
  list: (p) => (TREE[p] || []).map(dirEntry),
  stat: (p) => (TREE[p] ? { dir: true, writable: true, size: 0, mtime: 0 } : null),
  mkdir: (p) => { made.push(p); TREE[p] = []; const at = p.slice(0, p.lastIndexOf('/')); TREE[at] = [...(TREE[at] || []), p.slice(at.length + 1)]; return true; },
};
lord.hands = { injecting: () => false };        // the person's presses: with nobody to say so they are taken as an agent's
const b = makeBackup(cases, 'one', { push: (st) => globalThis.__lordBackup(st) });
lord.backup = b.api;
const sent = () => b.calls.filter((c) => c[0] === 'configure');
cloudState.set(() => ({ accounts: [{ id: 'd1', name: 'Drive', mount: DRIVE, state: 'ok' }] }));

enableShellLayers();
rt.render(h(rt.View, { style: { width: 980, height: 640 } }, h(Backup)));
await flush();
globalThis.__lordBackup(b.api.status());
await flush();

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodes = (s) => [...texts].filter(([id, x]) => String(x) === s && inTree(id)).map(([id]) => id);
const shown = (s) => nodes(s).length > 0;
const click = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const dbl = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
// a press on a text (the k-th of that text), else on what holds it, until `done`
const clickText = async (s, done, k = 0) => { const all = nodes(s); let n = all[k < 0 ? all.length + k : k]; for (let i = 0; n && i < 5 && !done(); i++, n = parents.get(n)) await click(n); };
// a press on a text only (a row's press stops there; its list's would clear the selection)
const press = async (s, k = 0) => { const all = nodes(s); const n = all[k < 0 ? all.length + k : k]; await click(chainOf(n)); };
// the first node of a text's chain the runtime knows (a text's own node has none; its Text has)
const chainOf = (n) => { while (n && !globalThis.__lordTest.styles.get(n)?.color) n = parents.get(n); return n; };
const openRow = async (s, done) => { let n = nodes(s)[0]; for (let i = 0; n && i < 5 && !done(); i++, n = parents.get(n)) await dbl(n); };

const key = async (name, chr = '') => { globalThis.__lordKey(0, 1, name, chr, (chr || name).toLowerCase(), 0); globalThis.__lordKey(0, 0, name, '', '', 0); await flush(); };
// a press on a field (its placeholder, or the text left in it) focuses it; that text is erased, then the keys
const type = async (field, s, left = '') => {
  await press(left || field, -1);
  await key('End');
  for (let i = 0; i < left.length; i++) await key('Backspace');
  for (const ch of s) await key(ch, ch);
};
const E = (k) => backupEn[k];

// ---- where: a destination's sheet ----
await clickText(E('dests.add'), () => shown(E('sheet.where')));
check('Add Destination… opens its sheet', shown(E('sheet.where')) && shown(E('sheet.every')) && shown(E('sheet.whatHere')));
check('the disk is offered, the Cloud mount is not', shown('USB') && !shown('Drive'));
check('there is no cloud, and only two ways to protect it', !/cloud|key/i.test([...texts].filter(([id]) => inTree(id)).map(([, x]) => x).join(' ').replace(/keyboard/gi, '')) && shown(E('protect.open')) && shown(E('protect.withPass')));
await clickText(E('sheet.add'), () => shown(E('sheet.noPlace')));
check('without a place: said, and nothing is sent', shown(E('sheet.noPlace')) && sent().length === 0);
check('the typed-path field is hidden until Type a Path…', !shown(E('sheet.pathHint')) && shown(E('typePath')));
await clickText(E('sheet.otherFolder'), () => shown(E('pickDest')), 0);
check('Choose a Folder… opens the destination dialog', shown(E('pickDest')));
check('the dialog has no Cloud section or account', !shown('Drive'));
// into ~/Cloud, then select the account's folder: the button is off, with the note
await openRow('Cloud', () => shown('Drive'));
check('~/Cloud is browsable', shown('Drive'));
await clickText('Drive', () => shown('A Cloud folder can’t be chosen here.'));
check('a Cloud account\'s folder selected: the note', shown('A Cloud folder can’t be chosen here.'));
await clickText('Choose this folder', () => !shown(E('pickDest')));
check('…and Choose this folder does nothing', shown(E('pickDest')));
await clickText('USB', () => shown('Saved'), -1);
check('the disk in the dialog\'s sidebar opens it', shown('Saved'));
await press('Saved');
await clickText('Choose this folder', () => !shown(E('pickDest')));
check('a disk\'s folder is the place, and nothing is saved yet', shown('USB › Saved') && shown(`${DISK}/Saved`) && sent().length === 0);

// ---- New Folder in the dialog (GitHub #262) ----
// the dialog opens where the place chosen is; this harness has no files catalog, so the proposed name is its key
const NEW = `${DISK}/Saved/files.newFolder`;
await clickText(E('sheet.otherFolder'), () => shown(E('pickDest')), 0);
check('New Folder\'s button in a folder dialog', nodes('+').length > 0);
await clickText('+', () => shown('Create'), -1);
check('New Folder asks for a name', shown('Create') && shown('files.newFolder'));
await press('Create');
check('…and makes it in the folder in view', JSON.stringify(made) === JSON.stringify([NEW]), JSON.stringify(made));
await clickText('Choose this folder', () => !shown(E('pickDest')));
check('the new folder can be chosen', shown(NEW));

// ---- a typed place, which lord-server looks at without holding the desktop: the answer comes with the status ----
const BAD = '/etc';
await clickText(E('typePath'), () => shown(E('sheet.pathHint')));
await type(E('sheet.pathHint'), BAD);
await press(E('sheet.usePath'));
await clickText(E('sheet.weekly'), () => false);
await clickText(E('sheet.add'), () => sent().length > 0);
{
  const c = sent()[0]?.[1], d = c?.jobs[0].dests.at(-1);
  check('Add Destination: one configure, of everything, with its rev', sent().length === 1 && c.rev === cases.one.config.rev && c.jobs[0].dests.length === 2, JSON.stringify(sent()));
  check('…with what was chosen', d.path === BAD && d.interval === 'weekly' && d.include === null && d.encrypt === false, JSON.stringify(d));
}
check('while it is looked at: said, and the sheet stays', shown(E('sheet.looking')) && shown(E('sheet.where')));
b.answer(() => 'backup.destOutside');
await flush();
check('refused: the reason, in the sheet', shown(E('refused').replace('{name}', 'etc').replace('{error}', errorsEn['backup.destOutside'])), [...texts].filter(([id]) => inTree(id)).map(([, x]) => x).join('/').slice(-400));
check('…with what was typed still there, and the destination not in the job', shown(BAD) && shown(E('sheet.add')) && b.cfg.jobs[0].dests.length === 1);
await clickText('USB', () => false, -1);
await clickText(E('sheet.add'), () => sent().length > 1);
check('another place, asked for again', sent().at(-1)[1].jobs[0].dests.at(-1).path === DISK && sent().at(-1)[1].jobs[0].dests.length === 2);
b.answer();
await flush();
check('taken: the sheet closes, and it is on the page', !shown(E('sheet.where')) && shown('USB') && b.cfg.jobs[0].dests.length === 2);

// somebody else changed that destination while its sheet was open: nothing is written over it, and it is said
await clickText(E('card.edit'), () => shown(E('sheet.where')), 0);
b.edit((c) => { c.jobs[0].dests[0].interval = 'manual'; return c; });
const n = sent().length;
await clickText(E('sheet.save'), () => shown(errorsEn['backup.changedMeanwhile']));
check('changed meanwhile: said, nothing sent', shown(errorsEn['backup.changedMeanwhile']) && sent().length === n);
await clickText(E('cancel'), () => !shown(E('sheet.where')));

// ---- what isn't copied: a job's sheet ----
await clickText(E('change'), () => shown(E('sheet.not')), 0);
check('Change… opens what the job copies', shown(E('sheet.not')) && shown('Videos › Large'));
await clickText(E('remove'), () => !shown('Videos › Large'));
check('Remove takes one out of the list, and saves nothing', !shown('Videos › Large') && sent().length === n);
await clickText(E('choose'), () => shown(E('pickExclude')), 0);
check('Choose… opens the dialog', shown(E('pickExclude')));
await openRow('Videos', () => shown('Large'));
await press('Large');
await clickText('Choose this folder', () => !shown(E('pickExclude')));
check('a chosen folder is listed, relative to home', shown('Videos › Large'));
await type(E('excludePlaceholder'), '/etc');
await press(E('add'));
check('a typed folder outside home: the error', shown(E('excludeOutside')));
await type(E('excludePlaceholder'), '~');
await press(E('add'));
check('the home folder itself: its error', shown(E('excludeHome')) && !shown(E('excludeOutside')));
await type(E('excludePlaceholder'), '~/Music');
await press(E('add'));
check('a typed folder in home is listed, and the error is gone', shown('Music') && !shown(E('excludeHome')));
await clickText(E('sheet.save'), () => sent().length > n);
check('Save: both, relative to home', JSON.stringify(sent().at(-1)[1].jobs[0].exclude) === '["Videos/Large","Music"]', JSON.stringify(sent().at(-1)[1].jobs[0].exclude));
check('…and the sheet closed', !shown(E('sheet.not')));
process.exit(0);
