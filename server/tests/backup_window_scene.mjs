// backup_window_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): Backups' window with jobs over every
// state of fixtures/backup-status-jobs.json (docs/BACKUP-JOBS.md 16.5). Each one is drawn on the three pages with no React
// error, no text without its words and nothing of what stage 1 doesn't have; the buttons of a destination say which one they
// are about; a new job is one configure at the end, with its destination and its marks; removing says that backups stay. Prints "ok <name>" or "FAIL <name> <detail>".
import './battery_settings_scene_stubs.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers } from '../../sdk/layers.js';
import Backup from '../../apps/backup/index.jsx';
import backupEn from '../../assets/locales/en/backup.json';
import errorsEn from '../../assets/locales/en/errors.json';
import cases from './fixtures/backup-status-jobs.json';
import { makeBackup, HOME_TREE, SIZES, VOLUMES, DISKS } from './backup_jobs_scene_standin.mjs';

const { texts, parents, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const errs = [];
console.error = (...a) => errs.push(a.map(String).join(' ').slice(0, 300));

const shellCatalog = lord.locale.catalog;
lord.locale.catalog = (lang, ns) => (lang === 'en' && ns === 'backup' ? JSON.stringify(backupEn) : lang === 'en' && ns === 'errors' ? JSON.stringify(errorsEn) : shellCatalog(lang, ns));
const HOME = '/home/u', rel = (p) => (p === HOME ? '' : p.startsWith(`${HOME}/`) ? p.slice(HOME.length + 1) : '?');
let req = 0;
const later = (v) => { const id = ++req; setImmediate(() => globalThis.__lordFsReply(id, v)); return id; };
lord.fs = { home: () => HOME, volumes: () => VOLUMES, mounts: () => [], list: (p) => HOME_TREE[rel(p)] || [], listAsync: (p) => later({ entries: HOME_TREE[rel(p)] || [] }),
  stat: () => ({ dir: true }), statAsync: (p) => later({ stat: { dir: !/\.\w+$/.test(p) } }), duAsync: (p) => { const s = SIZES[rel(p)] || [1e6, true]; return later({ size: s[0], complete: s[1] }); } };
lord.disks = { list: () => DISKS, watch: () => {} };
const files = { '': HOME_TREE[''].filter((e) => !e.name.startsWith('.')) };
const b = makeBackup(cases, 'new', { now: Date.now() / 1000, files, push: (st) => globalThis.__lordBackup(st) });
lord.backup = b.api;

enableShellLayers();
rt.render(h(rt.View, { style: { width: 1120, height: 720 } }, h(Backup)));
await flush();

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const all = () => [...texts].filter(([id]) => inTree(id)).map(([, x]) => String(x));
const nodes = (s) => [...texts].filter(([id, x]) => String(x) === s && inTree(id)).map(([id]) => id);
const shown = (s) => nodes(s).length > 0;
const click = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const E = (k) => backupEn[k];
// a press on a text: its Text (the text's own node has none of the runtime's), k-th of that text
const press = async (s, k = -1) => { const l = nodes(s); const n = l[k < 0 ? l.length + k : k]; if (!n) { check(`"${s}" is there`, false); return; } await click(parents.get(n)); };
const page = async (k) => { await press(E(k), 0); };
const load = async (k) => { b.load(k); await flush(); };

// ---- every state, on every page ----
const NOT_YET = /cloud|security key|YubiKey|recovery key/i;
for (const k of Object.keys(cases)) {
  await load(k);
  for (const p of ['tabJobs', 'tabRestore', 'tabSettings']) {
    await page(p);
    for (const j of p === 'tabJobs' ? cases[k].config.jobs : [null]) {
      if (j && cases[k].config.jobs.length > 1) await press(j.name || E('job.personal'), 0);
      const t = all(), raw = t.filter((x) => /^backup\.|\{\w+\}|undefined|NaN|null/.test(x));
      check(`${k}, ${p}${j ? ` ${j.id}` : ''}: every text has its words`, !raw.length && t.length > 8, raw.join(' | ').slice(0, 200));
      check(`${k}, ${p}${j ? ` ${j.id}` : ''}: nothing that isn't in stage 1`, !t.some((x) => NOT_YET.test(x)), t.filter((x) => NOT_YET.test(x)).join(' | '));
    }
  }
  await page('tabJobs');
}
check('no React errors', !errs.length, errs.slice(0, 2).join(' | '));

// ---- what each state says ----
await load('new'); await press(E('job.personal'), 0);
check('no destination: said, and the way out', shown(E('risk.noneTitle')) && shown(E('dests.add')));
await load('one');
check('one destination: warned', shown(E('risk.one')) && shown(E('risk.oneLine')));
check('no promise about the others when one fails: each by itself, one at a time', shown(E('dests.each')));
await load('silent');
check('a disk that doesn\'t answer: which one, and that the others wait', shown(E('silent.title').replace('{name}', 'Backup')) && shown(E('silent.body')) && shown(E('card.silent')));
await load('off'); check('turned off: said', shown(E('off.title')));
await load('damaged'); check('damaged settings: said', shown(E('damaged.title')));
await load('newer'); check('newer settings: said', shown(E('newer.title')));
await load('busy');
await press('Family photos', 0);
check('on the disk of the files: warned', shown(E('card.sameDisk')));
check('what was missing, by its name', shown(E('card.missing').replace('{list}', 'Pictures from grandma')));
check('a refused one says why', shown(errorsEn['fileshare.placeShared']) || shown('fileshare.placeShared'));

// ---- the calls say which destination ----
await press(E('job.personal'), 0);
const last = () => JSON.stringify(b.calls.at(-1));
await press(E('pause')); check('Pause: that destination', last() === '["pause",true,{"job":"00000000","dest":"3f0a91c2"}]', last());
await press(E('stop')); check('Stop: that destination', last() === '["cancel",{"job":"00000000","dest":"3f0a91c2"}]', last());
await press(E('nowJob')); check('Back Up This Job: that job', last() === '["runNow",{"job":"00000000"}]', last());
await press(E('nowAll')); check('Back Up Everything Now: everything', last() === '["runNow",{"all":true}]', last());
await press(E('pauseAll')); check('Pause Everything: everything', last() === '["pause",true,null]' || last() === '["pause",true]', last());

// ---- a new job: two sheets, one configure ----
await load('one');
let n = b.calls.length;
await press(E('newJob'));
await press(E('sheet.kind.home')); await press(E('sheet.next'));
check('the second sheet: where', shown(E('sheet.firstDest').replace('{name}', E('job.personal'))));
await press('Travel'); await press(E('sheet.some')); await flush(); await flush();
check('the tree opens the home folder', shown('Documents') && shown('budget.ods') && shown(E('tree.hidden').replace('{count}', 3)));
check('…with its sizes, "more than" when it took too long', all().some((x) => /^more than /.test(x)));
check('the disk of the home folder is warned about before choosing it', shown(E('sheet.sameDisk')));
await press(E('sheet.create')); check('nothing marked: said, nothing sent', shown(E('sheet.noMarks')) && b.calls.length === n);
// the check box of a row: the second box of the row the name is in (after the triangle)
const mark = async (name) => { const text = parents.get(nodes(name).at(-1)), row = parents.get(text); const kids = [...parents].filter(([c, p]) => p === row && inTree(c)).map(([c]) => c).sort((x, y) => x - y); await click(kids[1]); };
await mark('Documents'); await mark('budget.ods');
await press(E('sheet.create'));
{
  const j = b.last('configure')[1].jobs.at(-1);
  check('Create Job: one configure with the job and its destination', b.calls.length === n + 1 && j.sources.join() === '' && j.sources.length === 1 && j.icon === 'home' && j.dests.length === 1, JSON.stringify(j));
  check('…and only what was marked', JSON.stringify(j.dests[0].include) === '["Documents","budget.ods"]' && j.dests[0].path === '/media/ana/Travel', JSON.stringify(j.dests[0]));
}
b.answer(); await flush();
check('taken: the sheet closes on the new job', !shown(E('sheet.where')) && b.cfg.jobs.length === 2);
check('Backup is still the first job\'s', b.cfg.jobs[0].dests[0].id === '3f0a91c2');

// ---- removing asks first, and says that no backup is deleted ----
await load('one');
n = b.calls.length;
await press(E('card.edit')); await press(E('removeDest.menu'));
check('Remove Destination… asks, and says the backups stay', shown(E('removeDest.body')) && b.calls.length === n);
await press(E('removeDest.ok'));
check('yes: the destination goes, with nothing else asked', b.cfg.jobs[0].dests.length === 0 && b.calls.length === n + 1 && !b.calls.some((c) => c[0] === 'remove'));
check('…and the sheet with it', !shown(E('sheet.where')));

check('no React errors at the end', !errs.length, errs.slice(0, 2).join(' | '));
process.exit(0);
