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
await press(E('pauseAll')); check('Pause Everything: everything', last() === '["pause",true,null]', last());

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

// ---- a sheet only touches the destination that it made itself, by its id ----
const key = async (name, chr = '') => { globalThis.__lordKey(0, 1, name, chr, (chr || name).toLowerCase(), 0); globalThis.__lordKey(0, 0, name, '', '', 0); await flush(); };
const type = async (field, s) => { await press(field); for (const ch of s) await key(ch, ch); };
const typePath = async (p) => { await press(E('typePath')); await type(E('sheet.pathHint'), p); await press(E('sheet.usePath')); };
const FIRST = '/media/ana/Backup';
// the only destination, encrypted: what must not change
const secured = async () => { await load('one'); b.edit((c) => { c.jobs[0].dests[0].encrypt = true; return c; }); b.set('3f0a91c2', { encrypted: true }); await flush(); n = b.calls.length; return JSON.stringify(b.cfg.jobs); };
let was = await secured();
await press(E('dests.add')); await typePath(FIRST);
check('a path the job uses already: said when it is typed', shown(E('sheet.taken')) && shown(E('sheet.usePath')));
await press(E('sheet.add'));
check('…and nothing is sent', b.calls.length === n);
await press(E('cancel'));
check('…Cancel: the destination keeps its place and its protection', JSON.stringify(b.cfg.jobs) === was && b.calls.length === n && !shown(E('sheet.where')), JSON.stringify(b.cfg.jobs));
was = await secured();
await press(E('dests.add')); await typePath(`${FIRST}/`);
check('the same path with a / at its end: the same', shown(E('sheet.taken')) && b.calls.length === n);
await press(E('cancel'));

// it is taken only when it is saved: somebody else has added it since (this window doesn't know yet)
was = await secured();
await press(E('dests.add')); await press('Travel');
b.cfg.jobs[0].dests.push({ id: 'aaaa0001', path: '/media/ana/Travel', include: null, interval: 'weekly', at: null, encrypt: true });
was = JSON.stringify(b.cfg.jobs);
await press(E('sheet.add'));
check('lord-server says that it is there twice: said, nothing changed', shown(errorsEn['backup.destTwice']) && JSON.stringify(b.cfg.jobs) === was, all().slice(-12).join('/'));
await press(E('sheet.add'));
check('…pressed again: the other one keeps its protection and its times', JSON.stringify(b.cfg.jobs) === was);
await press(E('cancel'));
check('…Cancel: it is still there', JSON.stringify(b.cfg.jobs) === was && !shown(E('sheet.where')));

// a save that fails for something else, then Cancel
was = await secured();
{
  const real = b.api.configure;
  b.api.configure = () => { throw new Error('backup.configTooLarge'); };
  await press(E('dests.add')); await press('Travel'); await press(E('sheet.add'));
  check('a save that fails: said', shown(errorsEn['backup.configTooLarge']));
  b.api.configure = real; n = b.calls.length;
  await press(E('cancel'));
  check('…Cancel: nothing sent, nothing changed', b.calls.length === n && JSON.stringify(b.cfg.jobs) === was);
}

// …and the same in every sheet: it stays as it was, and says so (backup.saveFailed, backup.badPath)
{
  const real = b.api.configure, fail = (code) => { b.api.configure = () => { throw new Error(code); }; };
  const said = (code) => shown(errorsEn[code]);
  was = await secured();
  fail('backup.saveFailed');
  await press(E('dests.add')); await press('Travel'); await press(E('sheet.weekly')); await press(E('sheet.add'));
  check('a destination: saveFailed is said, and the sheet stays', said('backup.saveFailed') && shown(E('sheet.where')));
  fail('backup.badPath'); await press(E('sheet.add'));
  check('…badPath too', said('backup.badPath') && !said('backup.saveFailed') && shown(E('sheet.where')));
  b.api.configure = real; await press(E('sheet.add'));
  { const d = b.last('configure')[1].jobs[0].dests.at(-1); check('…and what was chosen is still what is sent', d.path === '/media/ana/Travel' && d.interval === 'weekly' && d.at === null, JSON.stringify(d)); }
  await press(E('cancel'));
  was = await secured();
  fail('backup.saveFailed');
  await press(E('change'), 0); await press(E('remove')); await press(E('sheet.save'));
  check('what a job copies: said, the sheet stays as it was left', said('backup.saveFailed') && shown(E('sheet.not')) && !shown('Videos › Large'));
  await press(E('cancel'));
  await press(E('rename'));
  await press(E('job.personal')); await key('x', 'x'); await press(E('sheet.save'));
  check('a name: said, the sheet stays', said('backup.saveFailed') && shown(E('sheet.rename')), all().slice(-8).join('/'));
  await press(E('cancel'));
  await press(E('card.edit')); await press(E('removeDest.menu')); await press(E('removeDest.ok'));
  check('removing a destination: said, and it is still there', said('backup.saveFailed') && JSON.stringify(b.cfg.jobs) === was);
  if (shown(E('sheet.where'))) await press(E('cancel'));
  check('nothing changed with any of them', JSON.stringify(b.cfg.jobs) === was);
  b.api.configure = real;
}

// by hand and each hour have no time of day, also when one was typed before
await secured();
await press(E('card.edit')); await press(E('sheet.daily')); await type('03:00', '0415'); await press(E('sheet.hourly')); await press(E('sheet.save'));
check('a time typed and then every hour: at is null', shown(E('sheet.where')) === false && b.last('configure')[1].jobs[0].dests[0].at === null, JSON.stringify(b.last('configure')?.[1].jobs[0].dests[0]));

// refused by lord-server, then Cancel; and Cancel while it is being looked at takes back that one only
was = await secured();
await press(E('dests.add')); await press('Travel'); await press(E('sheet.add'));
b.answer(() => 'backup.destUnwritable'); await flush(); n = b.calls.length;
await press(E('cancel'));
check('refused, then Cancel: nothing sent, the other one as it was', b.calls.length === n && JSON.stringify(b.cfg.jobs) === was);
was = await secured();
await press(E('dests.add')); await press('Travel'); await press(E('sheet.add'));
check('being looked at: two', b.cfg.jobs[0].dests.length === 2);
await press(E('cancel'));
check('…Cancel: the new one goes, the other one as it was', JSON.stringify(b.cfg.jobs) === was, JSON.stringify(b.cfg.jobs));

// a new job saved already (a place refused), Back, Cancel: the job goes with it, and only that one
was = await secured();
await press(E('newJob')); await press(E('sheet.kind.home')); await press(E('sheet.next')); await press('Travel'); await press(E('sheet.create'));
b.answer((p) => (p.startsWith('/media/') ? 'backup.destUnwritable' : '')); await flush();
check('a new job whose place is refused is there, without one', b.cfg.jobs.length === 2 && b.cfg.jobs[1].dests.length === 0);
await press(E('sheet.back')); await press(E('sheet.next')); await press('Data'); await press(E('sheet.create'));
check('…Back, Next, another place: the same job', b.cfg.jobs.length === 2 && b.cfg.jobs[1].dests.length === 1 && b.cfg.jobs[1].dests[0].path === '/media/ana/Data', JSON.stringify(b.cfg.jobs[1]));
b.answer((p) => (p.startsWith('/media/') ? 'backup.destUnwritable' : '')); await flush();
await press(E('sheet.back')); await press(E('cancel'));
check('…Back, Cancel: that job goes, the first one as it was', JSON.stringify(b.cfg.jobs) === was, JSON.stringify(b.cfg.jobs));

// ---- backups on the disk that no job here makes ----
const inCard = (k, o = {}) => shown(Object.entries(o).reduce((x, [n, v]) => x.replace(`{${n}}`, v), E(k)));
await load('damaged');
check('the list of jobs was lost: it says that they are found, and the first job, which has its own, only in a line', inCard('damaged.body') && shown(E('found.other')) && !inCard('found.note'));
b.set('6d2a9f38', { count: 0, oldest: 0, lastOk: 0, last: null }); await flush();
check('…and a destination with none of its own says it whole', inCard('found.title', { name: 'Backup' }) && inCard('found.note') && !shown(E('found.other')));
await press(E('found.see'));
check('…which, by the name of their job, or by the computer', shown('Work') && shown('old-laptop-ana') && all().some((x) => /^lordos-ana · 31 backups · the last one, /.test(x)), all().slice(-24).join(' | '));
n = b.calls.length;
await press(E('found.use')); check('nothing chosen: nothing sent', b.calls.length === n);
await press('old-laptop-ana'); check('without a passphrase: who could have changed them', shown(E('found.open')) && shown(E('found.adds')));
await press('Work'); check('with one: that it is needed', shown(E('found.enc')) && !shown(E('found.open')));
await press(E('found.use'));
check('Go On With Them: that destination, only its folder', b.calls.length === n + 1 && b.last('configure')[1].jobs[0].dests[0].folder === 'lordos-ana~9b1d22f7' && b.last('configure')[1].jobs[0].dests[0].path === FIRST, JSON.stringify(b.last('configure')[1].jobs[0].dests));
b.answer(() => 'backup.folderGone'); await flush();
check('…gone meanwhile: said, the sheet stays, nothing changed', all().some((x) => x.includes(errorsEn['backup.folderGone'])) && shown(E('found.use')) && !b.cfg.jobs[0].dests[0].folder, all().slice(-6).join(' | '));
await press(E('found.use')); b.answer(); await flush();
check('…taken: their passphrase is asked for', !shown(E('found.use')) && shown(E('protect.at.locked')) && b.cfg.jobs[0].dests[0].folder === 'lordos-ana~9b1d22f7', all().slice(-30).join(' | '));
await press(E('protect.done'));
check('…and the destination has them, and says so no more', shown(E('state.locked')) && !inCard('found.title', { name: 'Backup' }) && shown(E('found.other')));
await press(E('found.other')); check('back to its own is there too', shown(E('found.own')) && shown('old-laptop-ana'));
await press(E('found.own')); await press(E('found.use'));
check('…without a folder', !('folder' in b.last('configure')[1].jobs[0].dests[0]));
b.answer(); await flush();
await page('tabRestore');
check('Restore, with none of its own: the ones that are there', inCard('found.title', { name: 'Backup' }) && shown(E('found.see')) && !shown(E('emptyTitle')), all().slice(-20).join(' | ') + JSON.stringify(b.st.jobs[0].dests[0]));
await page('tabJobs');

// ---- encryption asked for where there are backups without it: a way out, and nothing says that they are encrypted ----
await load('one'); b.edit((c) => { c.jobs[0].dests[0].encrypt = true; return c; }); b.set('3f0a91c2', { state: 'locked', locked: true, encrypted: false }); await flush();
check('said, and not as if a passphrase could be set', shown(E('protect.at.plainAsked')) && !shown(E('card.passphrase')) && !shown(E('card.setup')) && shown(E('card.encNo')) && !shown(E('card.encSetup')));
await page('tabRestore'); check('…in Restore too', shown(E('protect.at.plainAsked'))); await page('tabJobs');
await press(E('change'), 1); await press(E('protect.dont'));
check('Leave It Without One: that destination, and only that', b.last('configure')[1].jobs[0].dests[0].encrypt === false, all().slice(-14).join(' | '));
await press(E('protect.done'));

// Restore: a destination that is connected later doesn't take the place of the one shown
await load('busy'); await press(E('job.personal'), 0); await page('tabRestore');
b.set('3f0a91c2', { available: false }); await flush();
check('Restore keeps the destination it shows when its disk goes', shown(E('destMissing')));
b.set('3f0a91c2', { available: true }); await flush();
await page('tabJobs');

check('no React errors at the end', !errs.length, errs.slice(0, 2).join(' | '));
process.exit(0);
