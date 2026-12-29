// backup_jobs_scene_standin.mjs — lord.backup with jobs, played from fixtures/backup-status-jobs.json, for the scenes of
// Backups' window (backup_*_scene*.mjs in node and backup_jobs_scene in a headless lord-server). Nothing is copied and no
// disk is read: configure checks what docs/BACKUP-JOBS.md 16.5 says of the settings, new places are pending until answer()
// takes or refuses them, and every other call is only written down.
const copy = (x) => JSON.parse(JSON.stringify(x));
export const FIXTURE_NOW = 1798496460;
const TIMES = new Set(['next', 'lastOk', 'seen', 'oldest', 'when', 'copied_at']);
const FOLDER = /^[A-Za-z0-9_-]+(~[0-9a-f]{8})?(\.v2)?$/;

// every time of a status moved so that the fixture's "now" is now
export function shifted(st, by) {
  const walk = (o) => { if (Array.isArray(o)) return o.map(walk); if (!o || typeof o !== 'object') return o; const r = {}; for (const [k, v] of Object.entries(o)) r[k] = TIMES.has(k) && typeof v === 'number' && v > 1e9 ? v + by : walk(v); return r; };
  const r = walk(st);
  for (const f of r.found || []) if (f.last > 1e9) f.last += by;
  for (const l of [r.last, ...(r.jobs || []).flatMap((j) => j.dests.map((d) => d.last))]) if (l?.safesOpen) l.safesOpen = l.safesOpen.map((s) => ({ ...s, copied: s.copied > 1e9 ? s.copied + by : s.copied }));
  return r;
}

// what server/src/backup/jobs.c bkj_parse asks of a configure: every field (only id, version and icon may be missing)
const relOk = (s) => typeof s === 'string' && !s.startsWith('/') && !s.endsWith('/') && !s.split('/').some((p, i, l) => p === '..' || p === '.' || (!p && l.length > 1));
const inside = (p, d) => p === d || (d === '' ? !p.startsWith('.lordos-places/') : p.startsWith(`${d}/`));
// a source on another disk (17.1): { n, path, empty }, and what is in it ".lordos-places/<n>/…"
const isPlace = (s) => !!s && typeof s === 'object';
const relOf = (s) => (isPlace(s) ? `.lordos-places/${s.n}` : s);
const srcOk = (s) => (isPlace(s) ? Number.isInteger(s.n) && s.n > 0 && typeof s.path === 'string' && s.path[0] === '/' && relOk(s.path.slice(1)) : relOk(s));
export function wireCheck(c) {
  const no = (code) => { throw new Error(`backup.${code}`); };
  const id = (o) => { if ('id' in o && !/^[0-9a-f]{8}$/.test(o.id)) no('badConfig'); };
  if (!Array.isArray(c.jobs) || typeof c.rev !== 'number' || typeof c.pauseOnBattery !== 'boolean' || typeof c.off !== 'boolean') no('badConfig');
  if (c.jobs.length > 16) no('tooManyJobs');
  for (const j of c.jobs) {
    id(j);
    if (typeof j.name !== 'string' || [...j.name].length > 64) no('badName');
    if (!Array.isArray(j.sources) || !Array.isArray(j.exclude) || !Array.isArray(j.dests)) no('badConfig');
    const src = [...j.sources, ...(j.pending || [])];
    if (!src.length) no('badConfig');
    if (src.length > 64 || j.dests.length > 8) no('tooManyJobs');
    if (!src.every(srcOk)) no('badPath');
    if (j.exclude.length > 56) no('tooManyExclusions');
    if (!j.exclude.every((x) => relOk(x) && x)) no('badExclusion');
    for (const d of j.dests) {
      id(d);
      if (typeof d.encrypt !== 'boolean' || !('include' in d)) no('badConfig');
      if (typeof d.path !== 'string' || d.path[0] !== '/' || !relOk(d.path.slice(1))) no('badDest');
      if ('keys' in d && !(d.encrypt && /^[0-9a-f]{32}$/.test(d.keys))) no('badConfig');
      if ('folder' in d && !(typeof d.folder === 'string' && FOLDER.test(d.folder))) no('badConfig');
      if (!['hourly', 'daily', 'weekly', 'manual'].includes(d.interval) || !('at' in d) || (d.at !== null && (!['daily', 'weekly'].includes(d.interval) || !/^([01]\d|2[0-3]):[0-5]\d$/.test(d.at)))) no('badSchedule');
      if (d.include === null) continue;
      if (!Array.isArray(d.include) || (!d.include.length && !d.id)) no('badConfig');
      if (d.include.length > 256) no('tooManyJobs');
      if (!d.include.every((m) => relOk(m) && src.some((s) => inside(m, relOf(s))))) no('badPath');
    }
  }
}

export function makeBackup(cases, name, { push = () => {}, now = FIXTURE_NOW, files = {} } = {}) {
  const calls = [];
  const by = Math.round(now) - FIXTURE_NOW;
  let cfg, st, undo, n = 0;
  const load = (k) => { cfg = copy(cases[k].config); st = shifted(cases[k].status, by); };
  load(name);
  const dest = (at) => {
    if (at === undefined || at === null) return st.jobs[0]?.dests[0];
    const j = st.jobs.find((x) => x.id === at.job), d = at.dest ? j?.dests.find((x) => x.id === at.dest) : j?.dests[0];
    if (!d) throw new Error('backup.noSuchJob');
    return d;
  };
  // a destination that goes on with other backups of its disk has them; the ones it leaves are others' now
  const has = (d) => { const f = (st.found || []).find((x) => x.dest === d.id && x.folder === d.folder); return f ? { ...fresh(d), count: f.count, lastOk: f.last, oldest: f.last - 86400 * f.count, encrypted: f.encrypted, locked: f.encrypted } : fresh(d); };
  const known = (at) => { if (!at?.all) dest(at); };
  const id = () => (0xe0000000 + ++n).toString(16);
  const fresh = (d) => ({ id: d.id, state: 'idle', why: '', available: true, checking: false, free: VOLUMES.find((v) => v.path === d.path)?.free || 5e11, total: VOLUMES.find((v) => v.path === d.path)?.total || 1e12, encrypted: false, locked: false, unreadable: false, sameDisk: false,
    next: 0, lastOk: 0, seen: Math.round(now), late: false, count: 0, oldest: 0, progress: null, last: null, unlock: null, check: null });
  const pad = (x) => String(x).padStart(2, '0');
  const snaps = (d) => {
    const out = [];
    for (let i = 0; i < Math.min(d.count, 14); i++) { const t = (Math.max(d.lastOk || 0, d.last?.ok ? d.last.when : 0) || now) - (i < 6 ? i * 3600 : (i - 5) * 86400); const x = new Date(t * 1000); out.push({ id: `${x.getFullYear()}-${pad(x.getMonth() + 1)}-${pad(x.getDate())}-${pad(x.getHours())}${pad(x.getMinutes())}${pad(x.getSeconds())}`, time: Math.round(t) }); }
    const r = st.restore;          // the backup it is restoring, or was restored, is one of them
    if (r?.id && r.dest === d.id && !out.some((s) => s.id === r.id)) out.unshift({ id: r.id, time: Math.round(now) });
    return out.reverse();
  };
  const api = {
    status: () => copy(st),
    config: (o) => (o?.jobs ? copy(cfg) : { dest: cfg.jobs[0]?.dests[0]?.path || '', interval: 'hourly', pauseOnBattery: cfg.pauseOnBattery, encrypt: false, exclude: [] }),
    configure: (c) => {
      calls.push(['configure', copy(c)]);
      wireCheck(c);
      if (c.rev !== cfg.rev) throw new Error('backup.changedMeanwhile');
      const old = cfg, choices = [];
      for (const j of c.jobs) {
        const was = old.jobs.find((x) => x.id === j.id);
        if (j.id && !was) throw new Error('backup.noSuchJob');
        if (j.id !== '00000000' && !String(j.name || '').trim()) throw new Error('backup.badName');
        if (new Set(j.dests.map((d) => `${d.path}${d.keys ? '.v2' : ''}`)).size !== j.dests.length) throw new Error('backup.destTwice');
        j.id = j.id || id();
        // one of another disk that is new gets its number here, and what was said of it goes with it
        for (const s of j.sources.filter((x) => isPlace(x) && x.n < 1e6)) {
          const from = relOf(s); s.n = 1000000 + ++n;
          const to = (l) => l && l.map((x) => (inside(x, from) ? relOf(s) + x.slice(from.length) : x));
          j.exclude = to(j.exclude); for (const d of j.dests) d.include = to(d.include);
        }
        for (const s of j.sources) if (!was || !was.sources.some((x) => relOf(x) === relOf(s))) choices.push({ job: j.id, path: isPlace(s) ? s.path : s, source: true, pending: true, ok: false, error: '' });
        for (const d of j.dests) { const w = was?.dests.find((x) => x.id === d.id); d.id = d.id || id(); if (!w || w.path !== d.path || w.folder !== d.folder) { d.pending = true; choices.push({ job: j.id, path: d.path, source: false, pending: true, ok: false, error: '' }); } }
      }
      undo = copy(old);
      const was_ = (i) => old.jobs.flatMap((j) => j.dests).find((x) => x.id === i);
      cfg = { ...copy(c), version: 1, rev: old.rev + 1, off: old.off };
      st = { ...st, rev: cfg.rev, choices, jobs: cfg.jobs.map((j) => ({ id: j.id, dests: j.dests.map((d) => st.jobs.flatMap((x) => x.dests).find((x) => x.id === d.id) || { ...fresh(d), checking: true, available: null }).map((x, i) => (j.dests[i].pending && was_(x.id)?.folder !== j.dests[i].folder ? { ...x, checking: true } : x)) })) };
    },
    runNow: (at) => { calls.push(['runNow', at]); known(at); },
    pause: (on, at) => { calls.push(['pause', on, at]); if (at) known(at); },
    cancel: (at) => { calls.push(['cancel', at]); if (at) known(at); },
    lock: (at) => { calls.push(['lock', at]); if (at) known(at); },
    unlock: (p, create, at) => { calls.push(['unlock', 'typed', create, at]); known(at); },
    unlockSecret: (a, b, create, at) => { calls.push(['unlockSecret', typeof a, typeof b, create, at]); known(at); return true; },
    list: (at) => snaps(dest(at)),
    ls: (snap, rel, at) => { dest(at); return copy(files[rel || ''] || []); },
    path: (snap, at) => `${cfg.jobs.flatMap((j) => j.dests).find((d) => d.id === dest(at).id).path}/LordOS-Backups/pc-ana/${snap}`,
    remove: (snap, at) => { calls.push(['remove', snap, at]); dest(at); },
    restore: (snap, rel, o) => { calls.push(['restore', snap, rel, copy(o || {})]); dest({ job: o.job, dest: o.dest }); },
  };
  return {
    api, calls,
    last: (k) => [...calls].reverse().find((c) => c[0] === k),
    get cfg() { return cfg; }, get st() { return st; },
    load: (k) => { load(k); push(copy(st)); },
    // the answer about what is being looked at: refuse(path) → an error, or '' for yes
    answer: (refuse = () => '') => {
      const ch = st.choices.map((c) => { const e = c.pending ? refuse(c.path) : c.error; return c.pending ? { ...c, pending: false, ok: !e, error: e } : c; });
      const gone = (j, p, source) => ch.some((c) => c.job === j && c.path === p && c.source === source && !c.ok);
      cfg = { ...cfg, jobs: cfg.jobs.map((j) => ({ ...j, sources: j.sources.filter((s) => !gone(j.id, isPlace(s) ? s.path : s, true)), dests: j.dests.map((d) => (gone(j.id, d.path, false) && undo?.jobs.flatMap((x) => x.dests).find((x) => x.id === d.id && x.path === d.path)) || d).filter((d) => !d.pending || !gone(j.id, d.path, false)).map(({ pending, ...d }) => d) })).filter((j) => j.sources.length) };
      st = { ...st, choices: ch, jobs: cfg.jobs.map((j) => ({ id: j.id, dests: j.dests.map((d) => { const x = st.jobs.flatMap((y) => y.dests).find((y) => y.id === d.id); return x.checking && ch.some((c) => c.path === d.path) ? has(d) : x; }) })) };
      st.found = (st.found || []).filter((f) => !cfg.jobs.some((j) => j.dests.some((d) => d.folder === f.folder)));
      push(copy(st));
    },
    set: (destId, patch) => { st = { ...st, jobs: st.jobs.map((j) => ({ ...j, dests: j.dests.map((d) => (d.id === destId ? { ...d, ...patch } : d)) })) }; push(copy(st)); },
    patch: (p) => { st = { ...st, ...p }; push(copy(st)); },
    edit: (fn) => { cfg = { ...fn(copy(cfg)), rev: cfg.rev + 1 }; st = { ...st, rev: cfg.rev }; },
  };
}

// a home folder and the disks of the fixture
const D = (name) => ({ name, dir: true, size: 0, mtime: 1798400000 }), F = (name, size) => ({ name, dir: false, size, mtime: 1798300000 });
export const HOME_TREE = {
  '': [D('Documents'), D('Downloads'), D('Pictures'), D('Projects'), D('Pictures from grandma'), D('Videos'), D('Virtual machines'), F('budget.ods', 348160), D('.config'), D('.local'), F('.profile', 807), D('.cache')],
  Documents: [D('Clients'), D('Drafts'), D('Invoices'), F('contract.odt', 49152), F('meeting notes.md', 6144)],
  'Documents/Clients': [D('Lake House'), F('list.ods', 20480)], 'Documents/Drafts': [], 'Documents/Invoices': [F('2026-11.pdf', 91000)],
  Pictures: [D('2025'), D('2026'), F('garden.jpg', 4200000)], Projects: [D('site'), D('tmp'), F('README.md', 2048)], Videos: [D('Large'), F('trip.mp4', 9e8)],
};
export const SIZES = { '': [2.32e11, false], Documents: [6.2e9, true], Downloads: [8.1e9, true], Pictures: [1.6e10, true], Projects: [4.1e10, false], 'Pictures from grandma': [2.4e9, true], Videos: [3.2e10, true],
  'Virtual machines': [9e10, false], 'budget.ods': [348160, true], 'Documents/Clients': [2.1e9, true], 'Documents/Drafts': [2.8e9, true], 'Documents/Invoices': [1.3e9, true] };
export const VOLUMES = [
  { path: '/media/ana/Backup', name: 'Backup', fs: 'ext4', total: 8e12, free: 3.9e12 }, { path: '/media/ana/Travel', name: 'Travel', fs: 'ext4', total: 1e12, free: 5.35e11 },
  { path: '/media/ana/Data', name: 'Data', fs: 'ext4', total: 1e12, free: 3e11 }, { path: '/media/ana/Stick', name: 'Stick', fs: 'exfat', total: 6.4e10, free: 5e9 }];
export const DISKS = [
  { name: 'nvme0n1', system: true, removable: false, transport: 'nvme', partitions: [{ mountpoint: '/' }, { mountpoint: '/media/ana/Data' }] },
  { name: 'sda', system: false, removable: true, transport: 'usb', partitions: [{ mountpoint: '/media/ana/Backup' }] }, { name: 'sdb', system: false, removable: true, transport: 'usb', partitions: [{ mountpoint: '/media/ana/Travel' }] },
  { name: 'sdc', system: false, removable: true, transport: 'usb', partitions: [{ mountpoint: '/media/ana/Stick' }] }];
