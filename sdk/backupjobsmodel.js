// backupjobsmodel.js — Backups with several jobs and destinations (docs/BACKUP-JOBS.md 7.2, 7.3, 16.5), with no screen and no
// `lord`: what the menu bar item says, what is told in a notice and when, and what turning Backups off changes. It reads the
// status lord-server pushes and the settings (backup.config({ jobs: true })), which have the names. Tested by
// server/tests/backup_jobs_model_test.mjs.
//
//   isMany(status)                        more than one job or destination. With one of each, everything is said as before
//                                         there were jobs (backupstatusmodel.js), and so it is with an older lord-server
//   backupView(status, config, { now, lateSince })
//                                         the item: { many, mode, badge, motion, pct, top, rows, more, foot, actions }
//   noticeStep(memory, prev, status, { config, now })      { memory, notices: [{ kind, title, body, sound? }] }
//   askedFor(memory, status, at, now) / notAsked(memory, status, at)      "Copy now" was pressed; it was stopped
//   turnedOff(config, off, keptInterval)  the settings to save, or null when they are already so
//   diskLabel(path)                       the disk's name in a destination's path
//
// Texts are not made here: a text is { key, vars }, and a var may be a text too, { error: a code }, { at: seconds },
// { pct } or { days }. backup.js (backupSay) puts them into words.
import { backupItemState, backupMenu, phaseOf, wasStopped, placesLeft, asksPlace, isShort } from './backupstatusmodel.js';

const num = (v) => (typeof v === 'number' && Number.isFinite(v) ? v : 0);
const list = (v) => (Array.isArray(v) ? v : []);
const say = (key, vars) => (vars ? { key: `backupbar.${key}`, vars } : { key: `backupbar.${key}` });
const DAY = 86400;
// A disk that is there and has a late backup is about to get it: that is so after each night with the computer off. It is
// something to look at only when it stays late for this long.
export const LATE_GRACE = 3600;
export const MAX_ROWS = 4;           // jobs in the menu
const MAX_PARTS = 3;                 // destinations in a job's line

export const hasJobs = (st) => !!st && Array.isArray(st.jobs);
const destsOf = (st) => list(st.jobs).flatMap((j) => list(j.dests).map((d) => ({ ...d, job: j.id })));
export const isMany = (st) => hasJobs(st) && (st.jobs.length > 1 || destsOf(st).length > 1);

// ---- names ----

// "/media/ana/Travel/Copies" → "Travel"; "/mnt/Data" → "Data"
export function diskLabel(path) {
  const p = String(path || '').split('/').filter(Boolean);
  const at = p[0] === 'media' ? 2 : p[0] === 'run' && p[1] === 'media' ? 3 : p.length - 1;
  return p[at] || p[p.length - 1] || '';
}

// What each job and destination is called. The settings may not be known yet (null): a job is then "Job 2", a disk "Disk".
function namer(config) {
  const jobs = new Map(), dests = new Map();
  for (const j of list(config && config.jobs)) {
    jobs.set(j.id, j);
    const seen = new Map();
    for (const d of list(j.dests)) seen.set(diskLabel(d.path), (seen.get(diskLabel(d.path)) || 0) + 1);
    for (const d of list(j.dests)) {
      const disk = diskLabel(d.path), last = String(d.path || '').split('/').filter(Boolean).pop();
      dests.set(d.id, { ...d, sources: list(j.sources), label: seen.get(disk) > 1 && last !== disk ? `${disk} › ${last}` : disk });     // two folders of one disk
    }
  }
  return {
    job: (id, i = 0) => { const j = jobs.get(id); return j && j.name ? j.name : id === '00000000' ? say('personal') : say('job', { n: i + 1 }); },
    disk: (id) => { const d = dests.get(id); return d && d.label ? d.label : say('disk'); },
    place: (id, n) => { const p = list(dests.get(id) && dests.get(id).sources).find((x) => x && x.n === n); return p ? String(p.path || '').split('/').filter(Boolean).pop() || p.path : say('disk'); },
    interval: (id) => { const d = dests.get(id); return d ? d.interval : ''; },
  };
}
const jobIndex = (st, id) => Math.max(0, list(st.jobs).findIndex((j) => j.id === id));

// ---- a destination ----

const pctOf = (p) => { const total = num(p && p.totalBytes); return total > 0 ? Math.max(0, Math.min(100, Math.floor((num(p.bytes) * 100) / total))) : null; };
const code = (line) => String(line || '').split(' ')[0];
const daysAway = (d, now) => (num(d.seen) > 0 ? Math.max(0, Math.floor((now - d.seen) / DAY)) : 0);
const isAway = (d) => !d.checking && (d.state === 'nodest' || d.available === false);
const isLate = (d, now, lateSince) => !!d.late && num(lateSince && lateSince[d.id]) > 0 && now - lateSince[d.id] >= LATE_GRACE;

// tone: 'alarm' has to be looked at (the badge), 'warn' is worth knowing, 'busy', 'wait', 'away', 'none' (nothing yet), 'ok'
const RANK = { alarm: 0, warn: 1, busy: 2, wait: 3, away: 4, none: 5, ok: 6 };

function destLine(d, st, names, now, lateSince) {
  const work = list(st.now).find((n) => n.dest === d.id);
  const last = d.last || {}, when = num(d.lastOk);
  const failed = num(last.when) > 0 && last.ok === 0;            // when 0: nothing is known yet, and ok says nothing
  if (work && work.silent) {
    const held = destsOf(st).some((x) => x.id !== d.id && x.state === 'waiting');
    return { tone: 'alarm', text: say(held ? 'silentHolds' : 'silent') };
  }
  const phase = phaseOf(d);
  if (phase) return { tone: 'busy', text: phase === 'checking' ? say('checking') : { key: `backup.line.${phase}` } };
  switch (d.state) {
    case 'running': { const pct = pctOf(d.progress); return { tone: 'busy', text: pct == null ? say('copying') : say('copyingPct', { pct: { pct } }) }; }
    case 'restoring': return { tone: 'busy', text: say('restoring') };
    case 'deleting': return { tone: 'busy', text: say('deleting') };
    case 'unlocking': return { tone: 'busy', text: say('unlocking') };
    case 'paused': return { tone: 'wait', text: say(d.why === 'battery' ? 'pausedBattery' : 'paused') };
    case 'waiting': {
      const stuck = list(st.now).find((n) => n.silent);
      return { tone: 'wait', text: stuck ? say('waitingFor', { disk: names.disk(stuck.dest) }) : say('waiting') };
    }
    case 'locked': return { tone: 'alarm', text: say('locked') };
    case 'refused': return { tone: 'alarm', text: say('refused', { error: { error: d.why } }) };
    default:
  }
  if (isAway(d)) {
    const days = daysAway(d, now);
    return { tone: d.late ? 'alarm' : 'away', text: days > 0 ? say('awayDays', { count: days }) : say('away') };
  }
  if (d.state === 'failed' || failed) return { tone: 'alarm', text: last.error ? say('failed', { error: { error: last.error } }) : say('failedPlain') };
  if (asksPlace(d)) return { tone: 'alarm', text: { key: 'backup.line.asks' } };
  if (d.state === 'nosource') return { tone: 'warn', text: { key: 'backup.line.nosource' } };
  if (d.checking && !when) return { tone: 'none', text: say('checking') };     // it may have some: not "no backups yet"
  if (wasStopped(d)) return { tone: 'none', text: num(d.next) > now ? { key: 'backup.line.stoppedNext', vars: { when: { at: d.next } } } : { key: 'backup.line.stopped' } };
  if (isLate(d, now, lateSince)) return { tone: 'alarm', text: when ? say('overdue', { when: { at: when } }) : say('overdueNever') };
  if (d.available == null) return { tone: 'none', text: say('checking') };
  if (d.check && d.check.state === 'done' && num(d.check.clear) + num(d.check.empty) > 0) return { tone: 'warn', text: say('unprotected') };
  const left = placesLeft(d);
  if (!when && !(left.length && last.ok === 1)) return { tone: 'none', text: say('never') };
  const missing = [...list(last.missing), ...left.map((p) => names.place(d.id, p.n))];
  if (left.length && last.ok === 1) return { tone: 'warn', text: missing.length === 1 ? say('missingOne', { name: missing[0], when: { at: num(last.when) } }) : say('missingMany', { count: missing.length, when: { at: num(last.when) } }) };
  if (last.ok === 1 && num(last.errors) > 0) return { tone: 'warn', text: say('someFiles', { count: last.errors, when: { at: when } }) };
  if (last.ok === 1 && missing.length) return { tone: 'warn', text: missing.length === 1 ? say('missingOne', { name: missing[0], when: { at: when } }) : say('missingMany', { count: missing.length, when: { at: when } }) };
  const auto = ['hourly', 'daily', 'weekly'].includes(names.interval(d.id)) && !st.off && !d.late;
  return { tone: 'ok', text: say(auto ? 'upToDate' : 'lastWas', { when: { at: when } }) };
}

// ---- the item ----

// The person's settings couldn't be read, or are a later LordOS's (16.2): only the first job is left working.
const settingsLine = (st) => (st && st.settings === 'damaged' ? say('damaged') : st && st.settings === 'newer' ? say('newer') : null);

export function backupView(st, config, { now = Date.now() / 1000, lateSince = null } = {}) {
  const trouble = hasJobs(st) ? settingsLine(st) : null;
  if (!isMany(st)) {
    // one job and one destination: today's item and menu
    const it = backupItemState(null, st), m = backupMenu(st);
    const badge = it.badge || (!!trouble && it.mode !== 'running');
    return { many: false, mode: badge && it.mode === 'idle' ? 'error' : it.mode, badge, motion: it.motion, pct: it.pct,
      top: [...(trouble ? [trouble] : []), ...m.lines.map((l) => ({ key: l.key, vars: { ...(l.vars || {}), ...(l.vars && l.vars.pct != null ? { pct: { pct: l.vars.pct } } : null), ...(l.when ? { when: { day: l.when } } : null) } }))],
      rows: [], more: null, foot: [], actions: [{ ...m.action, all: false }] };
  }
  const names = namer(config);
  const all = destsOf(st);
  const rows = st.jobs.map((j, i) => {
    const parts = list(j.dests).map((d) => ({ disk: names.disk(d.id), ...destLine(d, st, names, now, lateSince) }))
      .sort((a, b) => RANK[a.tone] - RANK[b.tone]);                   // (stable: the person's order among equals)
    const tone = parts.length ? parts[0].tone : 'none';
    // when something is wrong, that and what is being done; the rest is in Backups
    const said = tone === 'alarm' ? parts.filter((p) => p.tone === 'alarm' || p.tone === 'busy') : parts;
    const texts = said.slice(0, MAX_PARTS).map((p) => say('line', { disk: p.disk, what: p.text }));
    if (said.length > MAX_PARTS) texts.push(say('more', { count: said.length - MAX_PARTS }));
    return { job: j.id, name: names.job(j.id, i), tone, texts: texts.length ? texts : [say('noDest')] };
  }).sort((a, b) => RANK[a.tone] - RANK[b.tone]);

  const running = all.filter((d) => d.state === 'running' && phaseOf(d) !== 'stopping' && !list(st.now).some((n) => n.dest === d.id && n.silent));
  const copying = list(st.now).some((n) => n.kind === 'backup');      // also one paused halfway
  const held = !!st.userPause || all.some((d) => d.state === 'paused' && d.why !== 'battery');
  const badge = !!trouble || rows.some((r) => r.tone === 'alarm');
  const busy = all.some((d) => phaseOf(d) === 'stopping' || ['restoring', 'deleting', 'unlocking'].includes(d.state));
  const mode = running.length ? 'running' : badge ? 'error' : busy ? 'busy' : all.some((d) => d.state === 'paused') ? 'paused' : 'idle';
  const pcts = running.map((d) => (phaseOf(d) ? null : pctOf(d.progress)));
  const pct = running.length && pcts.every((p) => p != null) ? pctOf(running.reduce((s, d) => ({ bytes: s.bytes + num(d.progress.bytes), totalBytes: s.totalBytes + num(d.progress.totalBytes) }), { bytes: 0, totalBytes: 0 })) : null;

  const foot = [];
  if (st.off) foot.push(say('off'));
  else {
    const next = all.filter((d) => num(d.next) > now && !isAway(d) && !['locked', 'refused', 'paused'].includes(d.state)).sort((a, b) => a.next - b.next)[0];
    if (next) foot.push(say('next', { job: names.job(next.job, jobIndex(st, next.job)), when: { at: next.next } }));
  }

  const canStart = (d) => !isAway(d) && !['locked', 'unlocking', 'restoring', 'deleting'].includes(d.state) && !(d.state === 'paused' && d.why === 'battery');
  const actions = [];
  if (copying) {
    if (held && !all.some((d) => d.state === 'running')) actions.push({ kind: 'resume' });
    else if (!all.some((d) => d.state === 'paused' && d.why === 'battery')) actions.push({ kind: 'pause' });
    actions.push({ kind: 'stop', disabled: !all.some((d) => ['running', 'paused', 'waiting'].includes(d.state) && phaseOf(d) !== 'stopping') });
  } else {
    if (held) actions.push({ kind: 'resume' });
    actions.push({ kind: 'now', disabled: !all.some(canStart) });
  }
  return { many: true, mode, badge, motion: mode === 'running', pct, top: trouble ? [trouble] : [], rows: rows.slice(0, MAX_ROWS),
    more: rows.length > MAX_ROWS ? say('more', { count: rows.length - MAX_ROWS }) : null, foot,
    actions: actions.map((a) => ({ disabled: false, all: true, ...a })) };
}

// ---- notices ----
//
// One for each destination and each cause, once in a session: not at each try. A cause is told again only after a good
// backup. A disk that isn't connected is told when it is late, never before. What the person asked for with "Copy now"
// ends in one notice for all of it. With one job and one destination the words are today's.
//
// memory: { since (the session's start), told: { [dest]: { [cause]: true } }, lateSince: { [dest]: seconds }, asked }

export const newMemory = (now) => ({ since: now, told: {}, lateSince: {}, asked: null });

// the status as a list of destinations, an older lord-server's too
function targets(st) {
  if (hasJobs(st)) return destsOf(st);
  if (!st) return [];
  return [{ id: '', job: '', state: st.state, why: '', available: st.destAvailable, checking: !!st.checking, last: st.last || {}, lastOk: st.lastOk, late: false, seen: 0, check: st.check }];
}

function wanted(st, at) {
  const all = targets(st);
  if (at && at.all) return all;
  if (at && at.job) return all.filter((d) => d.job === at.job && (!at.dest || d.id === at.dest));
  const first = hasJobs(st) ? list(st.jobs[0] && st.jobs[0].dests)[0] : all[0];
  return first ? all.filter((d) => d.id === first.id) : [];
}

export function askedFor(m, st, at) {
  const was = (m.asked && m.asked.base) || {};
  const base = { ...was };
  for (const d of wanted(st, at)) base[d.id] = num(d.last && d.last.when);
  return { ...m, asked: { base } };
}
export function notAsked(m, st, at) {
  if (!m.asked) return m;
  const base = { ...m.asked.base };
  for (const d of at ? wanted(st, at) : targets(st)) delete base[d.id];
  return { ...m, asked: Object.keys(base).length ? { base } : null };
}

export function noticeStep(m0, prev, st, { config = null, now = Date.now() / 1000 } = {}) {
  const m = { ...m0, told: { ...m0.told }, lateSince: {} };
  const notices = [];
  if (!st || typeof st !== 'object') return { memory: m, notices };
  const many = isMany(st), names = namer(config);
  const now0 = targets(st), before = new Map(targets(prev).map((d) => [d.id, d]));
  const who = (d) => ({ job: names.job(d.job, jobIndex(st, d.job)), disk: names.disk(d.id) });
  const told = (d, cause) => !!(m.told[d.id] && m.told[d.id][cause]);
  const tell = (d, cause) => { m.told[d.id] = { ...m.told[d.id], [cause]: true }; };
  for (const d of now0) if (d.late) m.lateSince[d.id] = num(m0.lateSince[d.id]) || now;

  // a backup that ended now: not what was found on the disk, or remembered from another session (last.when 0 before)
  const ended = (d) => {
    const p = before.get(d.id), when = num(d.last && d.last.when);
    if (!when || (p && num(p.last && p.last.when) === when)) return false;
    return when >= m0.since - 5 || (!!p && ['running', 'waiting', 'paused'].includes(p.state));
  };
  const why = (d) => (d.state === 'refused' ? d.why : (d.last && d.last.error) || '');
  const failedNotice = (d) => (many
    ? { kind: 'failed', title: say('notice.failed', who(d)), body: why(d) ? { error: why(d) } : say('notice.open') }
    : { kind: 'failed', title: { key: 'backup.notify.failTitle' }, body: { error: why(d) } });

  // what was asked for: said once, when all of it has ended
  const quiet = new Set();
  if (m.asked) {
    const base = {};
    for (const d of now0) if (d.id in m.asked.base) base[d.id] = m.asked.base[d.id];
    const mine = now0.filter((d) => d.id in base);
    const result = (d) => {
      const l = d.last || {};
      if (num(l.when) && num(l.when) !== base[d.id] && l.ok === 1) return many && isShort(d) ? 'bad' : 'ok';
      if (num(l.when) && num(l.when) !== base[d.id] && l.ok === 0) return 'bad';
      if (many && (['locked', 'refused'].includes(d.state) || isAway(d))) return 'bad';
      return '';
    };
    const res = mine.map((d) => [d, result(d)]);
    for (const [d, r] of res) if (r !== 'ok') quiet.add(d.id);
    m.asked = mine.length ? { base } : null;
    if (mine.length && res.every(([, r]) => r)) {
      m.asked = null;
      const good = res.filter(([, r]) => r === 'ok').map(([d]) => d), bad = res.filter(([, r]) => r === 'bad').map(([d]) => d);
      for (const d of bad) tell(d, d.state === 'locked' ? 'locked' : isAway(d) ? (d.late ? 'late' : 'away') : code(why(d)));
      if (!many) {
        const d = mine[0], l = d.last;
        notices.push(good.length && isShort(d) ? { kind: 'failed', title: { key: 'backup.notify.partialTitle' }, body: { key: 'backup.notify.partialBody' } } : good.length ? { kind: 'done', title: { key: 'backup.notify.doneTitle' }, body: { key: 'backup.notify.doneBody', vars: { count: l.files, size: { bytes: l.bytes } } }, sound: false } : failedNotice(d));
      } else {
        const lines = [...bad.map((d) => say('notice.badLine', { ...who(d), what: isShort(d) && !asksPlace(d) ? { key: 'backup.notify.partialBody' } : destLine(d, st, names, now, null).text })), ...(bad.length ? [] : good.map((d) => say('notice.goodLine', who(d))))];
        const body = lines.slice(0, 3);
        if (lines.length > 3) body.push(say('more', { count: lines.length - 3 }));
        notices.push({ kind: bad.length ? 'failed' : 'done', body, ...(bad.length ? null : { sound: false }),
          title: !bad.length ? say('notice.done', { count: good.length }) : good.length ? say('notice.some', { count: good.length, total: mine.length }) : say('notice.none') });
      }
    }
  }

  for (const d of now0) {
    const l = d.last || {};
    if (ended(d) && l.ok === 1) { const t = m.told[d.id]; m.told[d.id] = { ...(t && t.locked ? { locked: true } : null), ...(t && t.check ? { check: true } : null), ...(t && t.empty && asksPlace(d) ? { empty: true } : null) }; }
    else if (!d.late && !isAway(d) && told(d, 'late')) { m.told[d.id] = { ...m.told[d.id] }; delete m.told[d.id].late; }
    if (d.state === 'locked' && !told(d, 'locked') && !quiet.has(d.id)) {
      tell(d, 'locked');
      notices.push(many ? { kind: 'locked', title: say('notice.lockedTitle', who(d)), body: say('notice.lockedBody', who(d)) }
        : { kind: 'locked', title: { key: 'backup.notify.lockedTitle' }, body: { key: 'backup.notify.lockedBody' } });
    }
    // encrypted backups that an earlier version left readable by others, when the check ends
    if (d.check && d.check.state === 'done' && num(d.check.clear) + num(d.check.empty) > 0 && !told(d, 'check')) {
      tell(d, 'check');
      notices.push({ kind: 'check', title: many ? say('notice.unprotected', who(d)) : { key: 'backup.check.title' }, body: { key: 'backup.check.what' } });
    }
    // a folder of another disk that had files and has none: said once, for all the destinations of its job, and without its name (a notice may be read by others)
    if (asksPlace(d) && !told(d, 'empty')) {
      for (const x of now0) if (x.job === d.job) tell(x, 'empty');
      notices.push({ kind: 'asks', title: { key: 'backup.notify.emptyTitle' }, body: { key: 'backup.notify.emptyBody' } });
    }
    if (quiet.has(d.id)) continue;
    const cause = code(why(d)) || 'failed';
    if (((ended(d) && l.ok === 0 && !isAway(d)) || (many && d.state === 'refused')) && !told(d, cause)) { tell(d, cause); notices.push(failedNotice(d)); }
    else if (many && d.late && !told(d, 'late')) {
      if (isAway(d)) {
        tell(d, 'late');
        const days = daysAway(d, now);
        notices.push({ kind: 'late', title: days ? say('notice.away', { ...who(d), count: days }) : say('notice.awayPlain', who(d)), body: say('notice.awayBody', who(d)) });
      } else if (destLine(d, st, names, now, m.lateSince).text.key.startsWith('backupbar.overdue')) {
        tell(d, 'late');
        notices.push({ kind: 'late', title: say('notice.late', who(d)), body: num(d.lastOk) ? say('notice.lateBody', { when: { at: d.lastOk } }) : say('notice.lateNever') });
      }
    }
  }
  // somebody opened the encrypted ones with lordos-backup: said each time, for it may not have been this person
  const opened = num(st.fromTerminal);
  const isOpen = (Array.isArray(st.keySets) ? st.keySets : []).some((s) => num(s.open) > 0);
  if (m0.fromTerminal === undefined ? opened && isOpen : opened > m0.fromTerminal) notices.push({ kind: 'opened', title: { key: 'backup.notify.terminalTitle' }, body: { key: 'backup.notify.terminalBody' } });
  m.fromTerminal = opened;
  if (hasJobs(st) && settingsLine(st) && !m.settings) { m.settings = true; notices.push({ kind: 'settings', title: { key: 'backup.title' }, body: settingsLine(st) }); }
  return { memory: m, notices };
}

// ---- off and on (Settings → Apps) ----

// The settings with Backups off or on, each destination's schedule as it was; null when there is nothing to change.
// kept: the schedule that an earlier LordOS put away when it turned Backups off by setting the first destination to
// "manual". It goes back to its place, off or on.
export function turnedOff(config, off, kept = null) {
  if (!config || !Array.isArray(config.jobs)) return null;
  let jobs = config.jobs;
  const first = jobs[0] && list(jobs[0].dests)[0];
  if (['hourly', 'daily', 'weekly'].includes(kept) && first && first.interval === 'manual') {
    jobs = jobs.map((j, i) => (i ? j : { ...j, dests: j.dests.map((d, k) => (k ? d : { ...d, interval: kept })) }));
  }
  return !!config.off === !!off && jobs === config.jobs ? null : { ...config, off: !!off, jobs };
}
