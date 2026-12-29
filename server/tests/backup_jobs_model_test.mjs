// Backups' item and notices with several jobs and destinations (sdk/backupjobsmodel.js; docs/BACKUP-JOBS.md 7.2, 7.3, 16.5),
// from the statuses of tests/fixtures/backup-status-jobs.json, in the words of en, es and pt. SHOW=es prints what each
// status says. node server/tests/backup_jobs_model_test.mjs
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { isMany, backupView, noticeStep, newMemory, askedFor, notAsked, diskLabel, MAX_ROWS, LATE_GRACE } from '../../sdk/backupjobsmodel.js';
import { backupItemState, backupMenu } from '../../sdk/backupstatusmodel.js';

const here = path.dirname(fileURLToPath(import.meta.url));
const cases = JSON.parse(fs.readFileSync(path.join(here, 'fixtures/backup-status-jobs.json'), 'utf8'));
const NOW = 1798496460;             // the fixture's own time (each destination's `seen`)
let ok = 0;
const check = (what, cond, more = '') => { if (cond) ok++; else { console.log(`FAIL ${what} ${more}`); process.exitCode = 1; } };
const eq = (what, a, b) => check(what, JSON.stringify(a) === JSON.stringify(b), `\n  is    ${JSON.stringify(a)}\n  wants ${JSON.stringify(b)}`);
const clone = (x) => JSON.parse(JSON.stringify(x));

// ---- the words, as sdk/backup.js backupSay puts them (times in UTC here) ----
const cat = {};
for (const l of ['en', 'es', 'pt']) { cat[l] = {}; for (const ns of ['backup', 'backupbar', 'errors']) for (const [k, v] of Object.entries(JSON.parse(fs.readFileSync(path.join(here, `../../assets/locales/${l}/${ns}.json`), 'utf8')))) cat[l][`${ns}.${k}`] = v; }
const words = (l, x) => {
  if (x == null || typeof x !== 'object') return String(x ?? '');
  if (Array.isArray(x)) return x.map((y) => words(l, y)).join('\n');
  if (x.key) {
    let s = cat[l][x.key];
    check(`${l}: ${x.key} is there`, s !== undefined);
    if (s && typeof s === 'object') s = Math.abs(x.vars.count) === 1 ? s.one : s.other;
    const out = String(s).replace(/\{(\w+)\}/g, (m, k) => (x.vars && x.vars[k] != null ? words(l, x.vars[k]) : m));
    check(`${l}: ${x.key} has all its values`, !/\{\w+\}/.test(out), out);
    return out;
  }
  if ('error' in x) { const s = cat[l][`errors.${String(x.error).split(' ')[0]}`]; check(`${l}: ${x.error} is there`, !x.error || s !== undefined); return s || x.error || ''; }
  if ('at' in x || 'day' in x) return new Date((x.at ?? x.day) * 1000).toISOString().slice(5, 16).replace('T', ' ');
  if ('pct' in x) return String(x.pct);
  return 'bytes' in x ? `${x.bytes} B` : '';
};
const view = (c, more = {}) => backupView(c.status, c.config, { now: NOW, ...more });
const lines = (v, l = 'en') => v.rows.map((r) => `${words(l, r.name)} | ${r.texts.map((x) => words(l, x)).join(' · ')}`);
const kinds = (v) => v.actions.map((a) => `${a.kind}${a.disabled ? ' off' : ''}`).join(' ');

// ---- every status, in every language ----
for (const [name, c] of Object.entries(cases)) {
  const v = view(c);
  for (const l of ['en', 'es', 'pt']) for (const s of [...v.top.map((x) => words(l, x)), ...lines(v, l), ...v.foot.map((x) => words(l, x))]) check(`${name} ${l}`, s && !/undefined|null|NaN|\[object/.test(s), s);
  check(`${name}: at most ${MAX_ROWS} jobs, and three destinations and "more" each`, v.rows.length <= MAX_ROWS && v.rows.every((r) => r.texts.length >= 1 && r.texts.length <= 4));
  check(`${name}: with the settings not known yet`, backupView(c.status, null, { now: NOW }).rows.every((r) => words('es', r.name) && r.texts.every((x) => words('es', x))));
  if (process.env.SHOW) console.log(`\n${name}: ${v.mode}${v.badge ? ' (!)' : ''} [${kinds(v)}]\n  ${[...v.top.map((x) => words(process.env.SHOW, x)), ...lines(v, process.env.SHOW), v.more ? words(process.env.SHOW, v.more) : '', ...v.foot.map((x) => words(process.env.SHOW, x))].filter(Boolean).join('\n  ')}`);
}

// ---- one job with one destination: as before there were jobs ----
const item = (st) => { const { shown, ...it } = backupItemState({ menuBar: { backup: true } }, st); return it; };
const single = (v) => ({ mode: v.mode, badge: v.badge, motion: v.motion, pct: v.pct });
const old = (st) => { const s = clone(st); for (const k of ['rev', 'off', 'settings', 'now', 'choices', 'jobs']) delete s[k]; return s; };
for (const name of ['new', 'one']) {
  const { status } = cases[name];
  check(`${name}: is one`, !isMany(status));
  eq(`${name}: today's item`, single(view(cases[name])), item(old(status)));
  eq(`${name}: today's lines`, view(cases[name]).top.map((l) => l.key), backupMenu(old(status)).lines.map((l) => l.key));
  eq(`${name}: the same with an older lord-server`, backupView(old(status), null, { now: NOW }), view(cases[name]));
}
const one = clone(cases.one);
const withOne = (top, dest = {}) => { const c = clone(one); Object.assign(c.status, top); Object.assign(c.status.jobs[0].dests[0], dest); return c; };
eq('one: a disk that is not connected has its badge at once', single(view(withOne({ destAvailable: false, state: 'nodest' }))), { mode: 'error', badge: true, motion: false, pct: null });
eq('one: right after signing in, not "failed"', [view(withOne({ last: { ...one.status.last, when: 0, ok: 0 } })).badge, view(withOne({ last: { ...one.status.last, when: 0, ok: 0 } })).top.map((l) => l.key)], [false, ['backup.lastOk', 'backup.next']]);
eq('one: a real failure', view(withOne({ last: { ...one.status.last, when: NOW, ok: 0 } })).top[0].key, 'backup.item.failed');
eq('one: Back Up Now is of the first destination', view(one).actions, [{ kind: 'now', disabled: false, all: false }]);
eq('damaged settings are said, with the badge', [view(cases.damaged).top[0].key, view(cases.damaged).badge, view(cases.damaged).mode], ['backupbar.damaged', true, 'error']);
eq('a later LordOS\'s settings too', [view(cases.newer).top[0].key, view(cases.newer).badge], ['backupbar.newer', true]);

// ---- several: the lines ----
const at = (s) => new Date(s * 1000).toISOString().slice(5, 16).replace('T', ' ');
const busy = view(cases.busy);
check('busy: it turns, with the badge for what is wrong', busy.mode === 'running' && busy.motion && busy.badge);
eq('busy: the percentage', busy.pct, 37);
eq('busy: what each job says, the worst first', lines(busy), [
  'Personal | Travel: needs its passphrase to go on · Backup: copying, 37 %',
  'Work | Old disk: not connected for 9 days · Office: checking the passphrase',
  `Family photos | Photos: it failed. ${cat.en['errors.backup.noSpace']} · Shared: can’t be used. ${cat.en['errors.fileshare.placeShared']}`,
  `مستندات | Vault: some encrypted backups aren’t protected · New disk: checking the disk`]);
eq('busy: Pause and Stop', kinds(busy), 'pause stop');
eq('battery: no Pause and no Resume, nobody paused it', kinds(view(cases.battery)), 'stop');
check('silent: the arrow is still and the badge is there', view(cases.silent).mode === 'error' && !view(cases.silent).motion);
eq('silent: Pause and Stop', kinds(view(cases.silent)), 'pause stop');
check('silent: which disk it is', lines(view(cases.silent))[0].startsWith('Personal | Backup: isn’t answering'));
{ const c = clone(cases.silent); c.status.jobs[1].dests[0].state = 'waiting'; c.status.jobs[1].dests[1].state = 'waiting'; c.status.jobs[1].dests[2].state = 'waiting';
  const l = lines(view(c));
  check('silent: the others wait for it, by its name', l.some((s) => s.includes('waiting for Backup, which isn’t answering')) && l[0].includes('other backups are waiting for it'), l.join('\n')); }
eq('restoring: it can still copy to the others', [view(cases.restoring).mode, kinds(view(cases.restoring))], ['error', 'now']);
{ const v = view(cases.off);
  eq('off: it is said, and no next one', v.foot, [{ key: 'backupbar.off' }]);
  check('off: nothing is "up to date" by itself', !JSON.stringify(v.rows).includes('upToDate')); }

// a status with these destinations, each one a change over an idle one
function made(...jobs) {
  const base = cases.one.status.jobs[0].dests[0];
  const st = { ...clone(cases.one.status), jobs: [] }, config = { rev: st.rev, off: false, jobs: [] };
  jobs.forEach((dests, i) => {
    const id = `0000000${i}`;
    st.jobs.push({ id, dests: dests.map((d, k) => { const { path: p, interval, ...rest } = d; return { ...clone(base), id: `${i}${k}`, ...rest, last: { ...clone(base.last), ...rest.last } }; }) });
    config.jobs.push({ id, name: i ? `Job ${i}` : '', dests: dests.map((d, k) => ({ id: `${i}${k}`, path: d.path || `/media/ana/Disk ${i}${k}`, interval: d.interval || 'hourly' })) });
  });
  return { status: st, config };
}
const away = (days, late) => ({ state: 'nodest', available: false, late, seen: NOW - days * 86400 - 60, next: 0 });
const OK = { lastOk: NOW - 540 };
{ const v = view(made([OK], [OK]));
  eq('all well: no badge, still', single(v), { mode: 'idle', badge: false, motion: false, pct: null });
  eq('all well: Copy Everything Now', v.actions, [{ disabled: false, all: true, kind: 'now' }]);
  eq('all well: the next one', v.foot.map((x) => words('en', x)), [`Next: Personal, ${at(cases.one.status.next)}`]);
  eq('all well: up to date', lines(v)[1], `Job 1 | Disk 10: up to date, ${at(OK.lastOk)}`); }
{ const v = view(made([OK, away(0, false)]));
  eq('a disk away the first day: no alarm', [v.badge, v.mode, v.rows[0].tone], [false, 'idle', 'away']);
  eq('… and it says so without days', lines(v)[0].split(' | ')[1].split(' · ')[0], 'Disk 01: not connected'); }
eq('a disk away for 3 days, not late: no alarm', [view(made([OK, away(3, false)])).badge, lines(view(made([OK, away(3, false)])))[0].includes('for 3 days')], [false, true]);
eq('late: the badge, and only what is wrong', [view(made([OK, away(9, true)])).badge, lines(view(made([OK, away(9, true)])), 'es')], [true, ['Personal | Disk 01: sin conectar hace 9 días']]);
eq('one day, in the singular', lines(view(made([OK, away(1, true)])), 'es'), ['Personal | Disk 01: sin conectar hace 1 día']);
eq('a disk that is being asked is never "not connected"', view(made([OK, { ...away(9, true), available: null, checking: true, state: 'idle' }])).badge, false);
eq('right after signing in: nothing known is not a failure', view(made([{ lastOk: 0, available: null, checking: true, last: { when: 0, ok: 0 } }], [{ ...OK, last: { when: 0, ok: 0 } }])).rows.map((r) => r.tone), ['none', 'ok']);
eq('a disk still being read has not "no backups"', lines(view(made([{ lastOk: 0, checking: true, late: true, last: { when: 0, ok: 0 } }], [OK]), { lateSince: { '00': 1 } })), ['Personal | Disk 00: checking the disk', `Job 1 | Disk 10: up to date, ${at(OK.lastOk)}`]);
{ // the computer was off all night: the hourly one is late, and about to be made
  const c = made([{ ...OK, lastOk: NOW - 36000, late: true }], [OK]);
  eq('late, just turned on: no alarm', view(c, { lateSince: { '00': NOW } }).badge, false);
  eq('late, an hour after: it is', view(c, { lateSince: { '00': NOW - LATE_GRACE } }).badge, true);
  eq('late, but waiting its turn: no alarm', view(made([{ ...OK, late: true, state: 'waiting' }], [OK]), { lateSince: { '00': 1 } }).badge, false);
}
eq('no destination yet', lines(view(made([OK], []))), ['Job 1 | choose where to keep it', `Personal | Disk 00: up to date, ${at(OK.lastOk)}`]);
eq('files that could not be read', lines(view(made([{ ...OK, last: { errors: 37 } }], [OK])), 'es')[0], `Personal | Disk 00: copiado ${at(OK.lastOk)}, pero 37 archivos no se pudieron leer`);
eq('by hand: no "up to date"', lines(view(made([{ ...OK, interval: 'manual' }], [OK])))[0].includes('last backup,'), true);
{ const v = view(made(...Array.from({ length: 7 }, (_, i) => [i === 6 ? away(9, true) : OK])));
  eq('seven jobs: four, and 3 more', [v.rows.length, words('en', v.more), words('es', v.more)], [4, 'and 3 more', 'y 3 más']);
  check('seven jobs: the bad one is in sight', words('en', v.rows[0].name) === 'Job 6'); }
eq('four destinations in trouble: three, and one more', view(made([away(9, true), away(8, true), away(7, true), away(7, true)])).rows[0].texts.map((x) => words('es', x)).pop(), 'y 1 más');
eq('two folders of one disk are told apart', lines(view(made([{ ...OK, path: '/media/ana/Big/One' }, { ...OK, path: '/media/ana/Big/Two' }])))[0].match(/Big › \w+/g), ['Big › One', 'Big › Two']);
eq('a disk\'s name', ['/media/ana/Travel', '/media/ana/Travel/Copies/x', '/run/media/ana/Old disk', '/mnt/Data', ''].map(diskLabel), ['Travel', 'Travel', 'Old disk', 'Data', '']);
eq('paused by the person: Resume, and Copy', kinds(view(made([{ ...OK, state: 'paused' }], [OK]))), 'resume now');
{ const c = made([{ ...OK, state: 'paused', progress: { bytes: 1, totalBytes: 2 } }], [OK]); c.status.now = [{ kind: 'backup', job: '00000000', dest: '00', silent: false }];
  eq('paused halfway: Resume and Stop', [kinds(view(c)), view(c).mode], ['resume stop', 'paused']); }
eq('nothing can start: Copy is off', kinds(view(made([away(1, false)], [{ state: 'locked' }]))), 'now off');

// ---- notices ----
// a session: each status in turn; what is told, in English
function session(steps, l = 'en') {
  let m = newMemory(NOW), prev = null;
  const told = [];
  steps.forEach((s, i) => {
    if (typeof s === 'function') { m = s(m, prev); told.push('-'); return; }
    const r = noticeStep(m, prev, s.status, { config: s.config, now: NOW + (s.after || i) });
    m = r.memory; prev = s.status;
    told.push(r.notices.map((n) => `${words(l, n.title)} / ${words(l, n.body)}`.trim()).join(' || '));
  });
  return told;
}
const count = (t) => t.filter((x) => x && x !== '-').length;
const fail = (when, error = 'backup.noSpace') => ({ state: 'failed', last: { when, ok: 0, error } });
const good = (when) => ({ lastOk: when, last: { when, ok: 1, error: '' } });
{ const f = (n, e) => made([OK, fail(NOW + n, e)]);
  const t = session([made([OK, OK]), f(1), f(2), f(3), f(4, 'backup.destUnwritable'), f(5), made([OK, good(NOW + 6)]), f(7)]);
  eq('one notice for a cause, not at each try; again after a good one', t.map((x) => (x ? 1 : 0)), [0, 1, 0, 0, 1, 0, 0, 1]);
  eq('what it says', t[1], `Personal couldn’t be copied to Disk 01 / ${cat.en['errors.backup.noSpace']}`); }
eq('the same code with another detail is the same cause', count(session([made([OK, OK]), made([OK, fail(NOW + 1, 'backup.snapshotFailed errno=EIO')]), made([OK, fail(NOW + 2, 'backup.snapshotFailed errno=ENOSPC')])])), 1);
eq('an interrupted one is neither a failure nor the end of one', session([made([OK, OK]), made([OK, fail(NOW + 1)]), made([OK, { last: { when: NOW + 2, ok: -1, error: 'backup.interrupted' } }]), made([OK, fail(NOW + 3)])]).map((x) => (x ? 1 : 0)), [0, 1, 0, 0]);
eq('signing in: an old failure that comes to be known is not told', count(session([made([OK, { last: { when: 0, ok: 0 } }]), made([OK, fail(NOW - 90000)])])), 0);
eq('signing in: a disk that is away, not late', count(session([made([OK, away(3, false)]), made([OK, away(3, false)])])), 0);
{ const t = session([made([OK, away(9, true)]), made([OK, away(9, true)]), made([OK, OK]), made([OK, away(8, true)])], 'es');
  eq('late: once, and again only after it was there', t.map((x) => (x ? 1 : 0)), [1, 0, 0, 1]);
  eq('late: what it says', t[0], 'Disk 01 está sin conectar hace 9 días / Personal no se está copiando ahí. Conectá el disco y la copia se hace sola.'); }
{ const late = { ...OK, lastOk: NOW - 36000, late: true };
  eq('turned on after a night off: no notice, unless it stays late', session([{ ...made([late], [OK]), after: 1 }, { ...made([late], [OK]), after: 1800 }, { ...made([late], [OK]), after: 3700 }, { ...made([late], [OK]), after: 7300 }]).map((x) => (x ? 1 : 0)), [0, 0, 1, 0]); }
{ const L = { state: 'locked', locked: true };
  eq('a passphrase that is missing: once for each disk', count(session([made([OK, OK]), made([OK, L]), made([OK, OK]), made([OK, L]), made([L, L])])), 2); }
{ const R = { state: 'refused', why: 'fileshare.placeShared' };
  eq('refused: once', count(session([made([OK, R]), made([OK, { ...R, last: { when: NOW + 1, ok: 0, error: 'fileshare.placeShared' } }]), made([OK, R])])), 1); }
eq('the whole fixture in turn: each problem once', (() => { const t = session([...Object.values(cases).slice(2, 11), ...Object.values(cases).slice(2, 11)].filter((c) => isMany(c.status))); return [t[0].split(' || ').length, count(t.slice(1))]; })(), [4, 0]);

// "Copy now"
const ask = (a) => (m, prev) => askedFor(m, prev, a);
// the phases that aren't copying, Stop, and what was stopped (docs/SYSTEM.md "On-disk layout")
{
  const c = structuredClone(cases.busy), mine = c.status.jobs.flatMap((j) => j.dests).find((d) => d.state === 'running');
  const see = (more, own) => { Object.assign(mine.progress, more); Object.assign(mine, own); return backupView(c.status, c.config, { now: NOW }); };
  const text = (v) => JSON.stringify(v.rows.flatMap((r) => r.texts));
  const kinds = (v) => Object.fromEntries(v.actions.map((a) => [a.kind, a.disabled]));
  for (const [phase, key] of [['start', 'backupbar.checking'], ['count', 'backup.line.counting'], ['clean', 'backup.line.cleaning'], ['save', 'backup.line.saving']]) {
    const v = see({ phase, stopping: false }, { stopping: false });
    check(`${phase}: said, turning, no percentage`, text(v).includes(`"${key}"`) && v.mode === 'running' && v.pct === null && !text(v).includes('copyingPct'));
    check(`${phase}: it can be stopped`, kinds(v).stop === false);
  }
  const v = see({ phase: 'copy', stopping: true }, { stopping: true });
  check('stopping: said, and it no longer turns', text(v).includes('"backup.line.stopping"') && !v.motion && v.mode !== 'running');
  const only = structuredClone(c); for (const j of only.status.jobs) for (const d of j.dests) if (d.state === 'waiting') d.state = 'idle';
  check('stopping: not twice', kinds(backupView(only.status, only.config, { now: NOW })).stop === true);
  Object.assign(mine, { state: 'idle', stopping: false, progress: null, late: true, last: { ...mine.last, ok: -1, when: NOW - 5 }, lastOk: NOW - 90000, next: NOW + 3595 });
  for (const j of c.status.jobs) if (j.dests.includes(mine)) j.dests = [mine];        // (beside one that is wrong, only that is said)
  const w = text(backupView(c.status, c.config, { now: NOW, lateSince: { [mine.id]: NOW - 90000 } }));
  check('stopped: until when, though it was late', w.includes('"backup.line.stoppedNext"') && w.includes(`{"at":${NOW + 3595}}`));
}
{ const go = { ...OK, state: 'running' };
  const t = session([made([OK, OK], [OK]), ask({ all: true }), made([go, { ...OK, state: 'waiting' }], [{ ...OK, state: 'waiting' }]), made([good(NOW + 2), go], [OK]), made([good(NOW + 2), good(NOW + 3)], [go]), made([good(NOW + 2), good(NOW + 3)], [good(NOW + 5)]), made([good(NOW + 60), good(NOW + 3)], [good(NOW + 5)])]);
  eq('asked for everything: one notice, at the end', t.map((x) => (x && x !== '-' ? 1 : 0)), [0, 0, 0, 0, 0, 1, 0]);
  eq('… and what it says', t[5], '3 backups complete / Personal, on Disk 00\nPersonal, on Disk 01\nJob 1, on Disk 10'); }
{ const t = session([made([OK, away(9, true)], [OK]), ask({ all: true }), made([good(NOW + 1), away(9, true)], [OK]), made([good(NOW + 1), away(9, true)], [fail(NOW + 2)]), made([good(NOW + 1), away(9, true)], [fail(NOW + 9)])], 'es');
  eq('some of it failed: what and why, in one notice', t[3], `Se hizo 1 de 3 copias / Personal, en Disk 01: sin conectar hace 9 días\nJob 1, en Disk 10: falló. ${cat.es['errors.backup.noSpace']}`);
  eq('… and not again', t[4], ''); }
eq('asked for with a disk away, and late days after: told then too', count(session([made([OK, away(2, false)]), ask({ all: true }), made([good(NOW + 1), away(2, false)]), made([good(NOW + 1), away(7, true)])])), 2);
eq('told before, and asked for now: told again', count(session([made([OK, OK]), made([OK, fail(NOW + 1)]), ask({ job: '00000000', dest: '01' }), made([OK, fail(NOW + 3)])])), 2);
eq('stopped by the person: nothing is told', count(session([made([OK], [OK]), ask({ all: true }), (m, prev) => notAsked(m, prev), made([good(NOW + 3)], [good(NOW + 3)])])), 0);
eq('one of them stopped: the rest is told', session([made([OK], [OK]), ask({ all: true }), (m, prev) => notAsked(m, prev, { job: '00000000' }), made([OK], [good(NOW + 3)])]).pop(), 'Backup complete / Job 1, on Disk 10');
{ const o = (last, state = 'idle') => { const c = withOne({ last: { ...one.status.last, ...last }, state }, { last: { ...one.status.jobs[0].dests[0].last, ...last }, state }); return c; };
  for (const [name, f] of [['one job', (c) => c], ['an older lord-server', (c) => ({ status: old(c.status), config: null })]]) {
    const t = session([o({}), o({ when: NOW + 1, ok: 0, error: 'backup.noSpace' }), o({ when: NOW + 2, ok: 0, error: 'backup.noSpace' }), ask(undefined), o({ when: NOW + 4, ok: 1, error: '', files: 3, bytes: 9 }), o({ when: NOW + 5, ok: 1, error: '' })].map((x) => (typeof x === 'function' ? x : f(x))));
    eq(`${name}: today's words, once`, t, ['', `Backup failed / ${cat.en['errors.backup.noSpace']}`, '', '-', 'Backup complete / 3 files · 9 B new', '']);
    eq(`${name}: a locked one is told once`, count(session([o({}), o({}, 'locked'), o({}), o({}, 'locked')].map(f))), 1);
  }
}
// folders of other disks (17): one that wasn't copied is never told as copied, and a notice has no name of it
{ const P = (why, state = 'kept') => [{ n: 5, state, why, copied: NOW - 90000 }], some = (n, why) => ({ lastOk: NOW - 90000, last: { when: NOW + n, ok: 1, error: '', files: 3, bytes: 9 }, places: P(why) });
  const two = (d, e = OK) => { const c = made([e, d], [OK]); for (const j of c.config.jobs) j.sources = ['', { n: 5, path: '/srv/data/Code' }]; return c; };
  const row = (d) => { const v = view(two(d), {}); return [v.rows[0].tone, words('en', v.rows[0].texts)]; };
  for (const why of ['away', 'lost', 'refused']) { const [tone, t] = row(some(-60, why)); check(`${why}: worth knowing, with today's time and without its name`, tone === 'warn' && !t.includes('Code') && t.includes(words('en', { at: NOW - 60 })) && !/up to date/i.test(t.split('\n')[0]), t); }
  { const [tone, t] = row({ ...some(-60, 'away'), made: NOW - 7200, last: { when: 0, ok: 1, error: '' } });
    check('signed in again, nothing made since: it goes on being told', tone === 'warn' && t.includes(words('en', { at: NOW - 7200 })) && !/up to date/i.test(t.split('\n')[0]), t); }
  eq('empty: it has to be looked at', [row(some(-60, 'empty'))[0], view(two(some(-60, 'empty'))).badge], ['alarm', true]);
  check('the first one of all, and incomplete: not "no backups yet"', !row({ ...some(-60, 'away'), lastOk: 0 })[1].includes(cat.en['backupbar.never']));
  eq('no source there', row({ ...OK, state: 'nosource' })[0], 'warn');
  { const gone = { ...OK, state: 'nosource', lastOk: NOW - 30 * 86400, late: true }, c = two(gone);
    const v = view(c, { lateSince: { [c.status.jobs[0].dests[1].id]: NOW - 90000 } });
    eq('no source there for weeks: it has to be looked at', [v.rows[0].tone, v.badge], ['alarm', true]);
    eq('… and it is told once', session([two(OK), { ...c, after: 1 }, { ...two(gone), after: 7300 }, { ...two(gone), after: 9000 }]).map((x) => (x ? 1 : 0)), [0, 0, 1, 0]); }
  const t = session([two(OK), two(some(1, 'empty')), two(some(2, 'empty'), some(2, 'empty')), two(some(3, 'empty'), some(3, 'empty')), two(good(NOW + 4), good(NOW + 4)), two(some(5, 'empty'))]);
  eq('empty: told once for a job, and again only after it was right', t.map((x) => (x ? 1 : 0)), [0, 1, 0, 0, 0, 1]);
  check('… without its name', !t.join().includes('Code') && t[1].startsWith(cat.en['backup.notify.emptyTitle']), t[1]);
  const all = session([two(OK), ask({ all: true }), two(some(1, 'away'), good(NOW + 1)), (() => { const c = two(some(1, 'away'), good(NOW + 1)); c.status.jobs[1].dests[0] = { ...c.status.jobs[1].dests[0], ...good(NOW + 2) }; return c; })()]).pop();
  check('asked for, and one was incomplete: 2 of 3, and which', all.includes(cat.en['backup.notify.partialBody']) && !all.startsWith('3 ') && !all.includes('Code'), all);
  const o = (last, places) => { const c = withOne({ last: { ...one.status.last, ...last } }, { last: { ...one.status.jobs[0].dests[0].last, ...last }, places }); return c; };
  eq('one job, asked for: incomplete, not complete', session([o({}), ask(undefined), o({ when: NOW + 4, ok: 1, error: '', files: 3, bytes: 9 }, P('away'))]).pop(), `${cat.en['backup.notify.partialTitle']} / ${cat.en['backup.notify.partialBody']}`);
  const m = (places, more) => { const c = o({}, places); Object.assign(c.status, more); return backupMenu(c.status); }, keys = (x) => x.lines.map((l) => l.key);
  eq('its menu says it first', [keys(m(P('away')))[0], keys(m(P('empty')))[0], keys(m(P(''), { state: 'nosource' }))[0], m(P(''), { state: 'nosource' }).action.disabled], ['backup.state.partial', 'backup.state.asks', 'backup.state.nosource', false]);
  { const c = o({}, P('')); c.status.state = 'nosource'; const b = () => backupItemState(null, c.status).badge, was = b(); c.status.jobs[0].dests[0].late = true; eq('one job, no source there: a badge when it is late', [was, b()], [false, true]); }
  eq('and its item has the badge only when it asks', [backupItemState(null, o({}, P('empty')).status).badge, backupItemState(null, o({}, P('away')).status).badge], [true, false]); }
{ const from = (n) => { const c = made([OK]); return { ...c, status: { ...c.status, fromTerminal: n } }; }, said = `${cat.en['backup.notify.terminalTitle']} / ${cat.en['backup.notify.terminalBody']}`;
  eq('opened from a terminal: told each time, and not what was before this session', session([from(3), from(3), from(4), from(4), from(5)]), ['', '', said, '', said]);
  const still = from(2); still.status.keySets = [{ id: 'x', open: 500 }];
  eq('the desktop starts again while they are open: told', session([still, still]), [said, '']);
  eq('an older lord-server says nothing of it', count(session([made([OK]), made([OK])])), 0); }
eq('damaged settings: told once', count(session([cases.damaged, cases.damaged])), 1);

console.log(`backup-jobs-model-test: ${ok} checks${process.exitCode ? ', FAILED' : ', ok'}`);
