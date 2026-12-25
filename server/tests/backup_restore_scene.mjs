// backup_restore_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): Backups → Backups, the
// restore browser (GitHub #231). A file's icon is a page with lines, not a bare outline that reads as an empty check
// box; a selected file with a long name gives the Restore button a label that ends with "…" inside the button's width
// (the label used to overflow the 260 px button and lose both ends), and the button restores that file. Prints
// "ok <name>" or "FAIL <name> <detail>". Several rows at once (#231): Ctrl adds a row, Shift picks a range, Restore sends
// the list, the progress names the item going, and each item that failed is named with its error.
import './battery_settings_scene_stubs.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers } from '../../sdk/layers.js';
import Backup from '../../apps/backup/index.jsx';
import { backupStatus } from '../../sdk/backup.js';
import backupEn from '../../assets/locales/en/backup.json';

const { texts, parents, removed, styles } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);

const shellCatalog = lord.locale.catalog;
lord.locale.catalog = (lang, ns) => (lang === 'en' && ns === 'backup' ? JSON.stringify(backupEn) : shellCatalog(lang, ns));

const LONG = 'lordos-rclone_1.75.2-1_amd64-with-a-much-longer-name.deb';
const restored = [];
let status = { state: 'idle', dest: '/media/u/USB', destAvailable: true, last: { when: 1 }, progress: {}, restore: {}, unlock: {} };
lord.backup = {
  config: () => ({ dest: '/media/u/USB', interval: 'hourly', pauseOnBattery: true, encrypt: false, exclude: [] }),
  configure: () => {},
  list: () => [{ id: 's1', time: 1763900000 }],
  ls: (id, rel) => (rel ? [] : [{ name: 'Soft', dir: true, size: 0, mtime: 1 }, { name: LONG, dir: false, size: 20e6, mtime: 1 },
    { name: 'notes.txt', dir: false, size: 10, mtime: 1 }, { name: 'Photos', dir: true, size: 0, mtime: 1 }]),
  restore: (id, rel, opts) => { restored.push([id, rel, !!opts.replace]); },
  status: () => status,
  path: () => '/media/u/USB/s1',
};

backupStatus.set(lord.backup.status());      // the store read lord.backup when the SDK loaded, before this stub
enableShellLayers();
rt.render(h(rt.View, { style: { width: 980, height: 640 } }, h(Backup)));
await flush();

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodes = (s) => [...texts].filter(([id, x]) => String(x) === s && inTree(id)).map(([id]) => id);
const shown = (s) => nodes(s).length > 0;
const click = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const clickText = async (s, done) => { let n = nodes(s)[0]; for (let i = 0; n && i < 5 && !done(); i++, n = parents.get(n)) await click(n); };
const kids = (p) => [...parents].filter(([c, q]) => q === p && inTree(c)).map(([c]) => c);
// the first node of a text's chain the runtime styles (a text's own node has none; its Text has)
const chainOf = (n) => { while (n && !styles.get(n)?.color) n = parents.get(n); return n; };

check('the backup lists its file', shown(LONG) && shown('Soft'));
// safes that were open (docs/ENCRYPTED-DISKS.md section 9): said under the last backup, each with its last copy
{
  const before = status, lately = Math.floor(Date.now() / 1000) - 30 * 86400;
  status = { ...before, last: { when: 2, ok: 1, safesOpen: [{ name: 'Papers', copied: lately }, { name: 'New', copied: 0 }] } };
  backupStatus.set(status);
  await flush();
  const lines = [...texts].filter(([id]) => inTree(id)).map(([, x]) => String(x));
  check('an open safe is named, and since when', lines.some((x) => x.startsWith('Papers: open, not copied since ') && /\d/.test(x.slice(30)) && !x.includes('{')), lines.filter((x) => x.includes('Papers')).join('|'));
  check('one never copied says so', shown(backupEn.safeOpenNever.replace('{name}', 'New')));
  status = { ...before, state: 'running', last: status.last };
  backupStatus.set(status);
  await flush();
  check('nothing about it while a backup runs', ![...texts].some(([id, x]) => inTree(id) && String(x).startsWith('Papers')));
  status = before;
  backupStatus.set(status);
  await flush();
}
// the row of the file: its name's Text → the row; the icon box is the row's first child
const row = parents.get(chainOf(nodes(LONG)[0]));
const iconBox = kids(row).sort((a, b) => a - b)[0];
const glyph = kids(iconBox)[0];
check('a file\'s icon has the lines of a page (#231)', kids(glyph).length === 3, `${kids(glyph).length}`);

await clickText(LONG, () => shown(backupEn.restoreItem.replace('{name}', LONG)));
const label = backupEn.restoreItem.replace('{name}', LONG);
check('selecting the file names it on Restore', shown(label));
const ls = styles.get(chainOf(nodes(label)[0])) || {};
check('a long name ends with … inside the button (#231)', ls.textOverflow === 'ellipsis' && ls.overflow === 'hidden' && ls.flexShrink === 1 && ls.minWidth === 0,
  JSON.stringify(ls));
await clickText(label, () => restored.length > 0);
check('Restore restores that file', JSON.stringify(restored) === `[["s1","${LONG}",false]]`, JSON.stringify(restored));

// a folder that is being read: null, then its rows when the status says that there is news (docs/MAIN-THREAD.md)
{
  const before = status, ls = lord.backup.ls;
  let ready = false;
  lord.backup.ls = (id, rel) => (rel !== 'Soft' ? ls(id, rel) : ready ? [{ name: 'inside.txt', dir: false, size: 1, mtime: 1 }] : null);
  const soft = () => parents.get(chainOf(nodes('Soft')[0]));
  const r = soft();
  for (let i = 0; i < 2; i++) { __lordEvent('down', r, 2, 2, 0); __lordEvent('up', r, 2, 2, 0); }
  await flush();
  check('a folder being read is not called empty', !shown(backupEn.emptyFolder) && !shown(LONG));
  await new Promise((res) => setTimeout(res, 400));
  await flush();
  check('after a moment it says that the disk is being checked', shown(backupEn.checking));
  ready = true;
  status = { ...before, reads: 1 };
  globalThis.__lordBackup(status);
  await flush();
  check('its files come with the next status', shown('inside.txt') && !shown(backupEn.checking));
  lord.backup.ls = ls;
  await clickText(backupEn.home, () => shown(LONG));
  await clickText(LONG, () => shown(backupEn.restoreItem.replace('{name}', LONG)));
  // the disk hasn't answered: the page says so, never "not connected"
  status = { ...before, destAvailable: null, checking: true, reads: 2 };
  globalThis.__lordBackup(status);
  await flush();
  check('a disk that has not answered is not "not connected"', shown(backupEn.checking) && !shown(backupEn.destMissing));
  status = { ...before, checking: false };          // (the store merges: lord-server always sends both)
  globalThis.__lordBackup(status);
  await flush();
  check('then the last backup again', shown(backupEn.never) && !shown(backupEn.checking));
}

// encrypted backups that an earlier version left wrong (docs/SYSTEM.md): what, how many, in which backups, what to do
{
  const before = status;
  status = { ...before, check: { state: 'done', files: 40, clear: 13, empty: 1234, unknown: 0, errors: 0, count: 2,
    backups: [{ id: 's1', clear: 0, empty: 5, unknown: 0 }, { id: '2026-11-20-101500', clear: 13, empty: 0, unknown: 0 }] } };
  globalThis.__lordBackup(status);
  await flush();
  const lines = () => [...texts].filter(([id]) => inTree(id)).map(([, x]) => String(x));
  const has = (key, n) => lines().some((x) => x.startsWith(backupEn[key].split('{count}')[0]) && x.replace(/\D/g, '') === String(n));
  check('wrong files: how many of each', shown(backupEn['check.title']) && has('check.clear', 13) && has('check.empty', 1234), lines().slice(0, 12).join('/'));
  check('…what to do', shown(backupEn['check.what']));
  check('…and in the backup that is open, its own', has('check.empty', 5));
  check('…none that no key opens', !lines().some((x) => x.startsWith(backupEn['check.broken'].split('{')[0])));
  status = { ...before, check: { state: 'done', files: 40, clear: 0, empty: 0, unknown: 0, errors: 0, count: 0, backups: [] } };
  globalThis.__lordBackup(status);
  await flush();
  check('all right: nothing said', !shown(backupEn['check.title']) && !shown(backupEn['check.what']));
  status = before;
}

// files that weren't protected in an encrypted backup: told, and only with a yes, apart (docs/SYSTEM.md, "Encryption")
{
  const before = status, rest = { done: true, ok: false, id: 's1', files: 3, keptBoth: 0, replaced: 0, errors: 2, error: 'backup.unprotectedFile', count: 1, index: 1, current: '', failedCount: 0, failed: [] };
  await clickText(label, () => restored.length > 0);
  restored.length = 0;
  status = { ...before, restore: { ...rest, emptyKey: 2, links: 1, linksFile: '/home/u/LordOS-Links-s1.txt', recover: false, folder: '', unprotected: ['.bashrc', 'Docs/a.txt'] } };
  globalThis.__lordBackup(status);
  await flush();
  check('not restored: how many, and which', shown(backupEn.unprotected.replace('{count}', 2)) && shown('.bashrc · Docs/a.txt'));
  check('…and the links, with where the list is', shown(backupEn.linksLeft.replace('{count}', 1).replace('{file}', 'LordOS-Links-s1.txt')));
  check('a backup that isn\'t encrypted says nothing about links before', !shown(backupEn.linksNever));
  globalThis.__lordBackup({ ...status, destEncrypted: true });
  await flush();
  check('an encrypted one says it before the restore', shown(backupEn.linksNever));
  globalThis.__lordBackup({ ...status, destEncrypted: false });
  await flush();
  await clickText(backupEn.recover, () => shown(backupEn.recoverBody));
  check('Recover asks first, and does nothing by itself', shown(backupEn.recoverBody) && restored.length === 0);
  await clickText(backupEn.cancel, () => !shown(backupEn.recoverBody));
  check('Cancel: nothing', restored.length === 0 && !shown(backupEn.recoverBody));
  await clickText(backupEn.recover, () => shown(backupEn.recoverBody));
  const real = lord.backup.restore;
  let asked = null;
  lord.backup.restore = (id, rel, opts) => { asked = [id, rel, opts.recover, 'to' in opts, !!opts.replace]; };
  await clickText(backupEn.recoverOk, () => asked !== null);
  lord.backup.restore = real;
  check('yes: the same files, to be recovered', JSON.stringify(asked) === JSON.stringify(['s1', LONG, true, false, false]), JSON.stringify(asked));
  status = { ...before, restore: { ...rest, ok: true, files: 2, errors: 0, error: '', emptyKey: 0, links: 0, recover: true, folder: '/home/u/LordOS-Recovered-s1', unprotected: [] } };
  globalThis.__lordBackup(status);
  await flush();
  check('where they are', shown(backupEn.recovered.replace('{count}', 2).replace('{folder}', 'LordOS-Recovered-s1')) && !shown(backupEn.recover));
  restored.length = 0;
  status = { ...before, restore: { ...rest, id: 'other' } };
  globalThis.__lordBackup(status);
  await flush();
}

// ---- several rows (#231) ----
const keyMod = async (flags) => { globalThis.__lordKey(flags ? 29 : 29, flags ? 1 : 0, flags & 1 ? 'Shift' : 'Control', '', '', flags); await flush(); };
const rowOf = (name) => parents.get(chainOf(nodes(name)[0]));
const clickRow = async (name, flags = 0) => {
  if (flags) await keyMod(flags);
  const r = rowOf(name);
  __lordEvent('down', r, 2, 2, 0); __lordEvent('up', r, 2, 2, 0); await flush();
  if (flags) await keyMod(0);
};
const selLabel = (n) => backupEn.restoreSelected.replace('{count}', n);
await clickRow('Soft');
check('a plain click picks one row', shown(backupEn.restoreItem.replace('{name}', 'Soft')));
await clickRow('notes.txt', 2);
check('Ctrl adds a row: Restore names how many', shown(selLabel(2)));
await clickRow('Photos', 1);
check('Shift picks the range from the last row', shown(selLabel(2)));
// (never the same row twice in a row: that is a double click, which opens a folder)
await clickRow(LONG, 2);
check('Ctrl puts a row in', shown(selLabel(3)));
await clickRow('notes.txt', 2);
check('Ctrl takes a picked row out', shown(selLabel(2)));
await clickRow('Soft', 2);
await clickRow('notes.txt', 2);
await clickRow('Soft', 2);
check('Ctrl in and out again', shown(selLabel(3)));
restored.length = 0;
await clickText(selLabel(3), () => restored.length > 0);
check('Restore sends the list of the picked rows, in their order', JSON.stringify(restored) === `[["s1",["${LONG}","notes.txt","Photos"],false]]`, JSON.stringify(restored));
// progress, then a result with one item that failed
status = { ...status, state: 'restoring', restore: { done: false, id: 's1', count: 3, index: 2, current: 'notes.txt' } };
globalThis.__lordBackup(status);
await flush();
const going = backupEn.restoringItem.replace('{index}', 2).replace('{count}', 3).replace('{name}', 'notes.txt');
check('the progress names the item going', shown(going));
status = { ...status, state: 'idle', restore: { done: true, ok: false, id: 's1', files: 4, keptBoth: 0, replaced: 0, errors: 1, error: 'backup.badPath',
  count: 3, index: 3, current: '', failedCount: 1, failed: [{ rel: 'Photos', error: 'backup.badPath' }] } };
globalThis.__lordBackup(status);
await flush();
// (this stub has no errors catalog: the error shows as its code)
const failedLine = (e) => backupEn.restoreItemFailed.replace('{name}', 'Photos').replace('{error}', e);
check('the item that failed is named with its error', shown(failedLine('Invalid path')) || shown(failedLine('backup.badPath')),
  [...texts.values()].filter((x) => String(x).includes('Photos')).join(' | '));
check('the others are counted as restored', shown(backupEn.restoredInfo.other.replace('{count}', 4).replace('{both}', 0).replace('{replaced}', 0)));
process.exit(0);
