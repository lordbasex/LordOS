// procgroupmodel.js — Monitor → Processes: the Grouped view and the steady order of the table (docs/MONITOR.md,
// "Grouped view" and "A steady list"). Pure logic, tested by server/tests/monitor_procgroup_test.mjs.
//
// Groups. Each process joins exactly one group, and a group is always one user's:
//   1. the kernel's threads (prot 'kernel'): one group;
//   2. the app scope lord-server read from the process's cgroup (p.app: a Linux app's app-lordos-<id>.scope, an
//      isolated app's lpk-, a Flatpak app's fp-, a web app's lordos-web-<app>): every process of that app, the ones
//      a browser double-forks (its crash reporter) included, because the scope is root-owned and inherited;
//   3. LordOS itself (the session's lord-server, its helpers and services, any lord-* program): one group per user,
//      which is never ended as a whole (its members can still be ended one by one, under the usual rules);
//   4. otherwise the process tree: the process's top ancestor below a boundary (PID 1, the kernel, a service
//      manager, LordOS, another app's scope or another user), and trees whose top process is the same program are
//      one group (several runs of the same program from a terminal, orphans of the same executable).
// A group's memory adds up each process's proportional memory when lord-server read it (memtop.js memOf), so
// shared pages are not counted once per process.
//
// A steady list. While the order is held (the pointer over the list, a menu or sheet open, and HOLD_MS after the
// pointer leaves) holdOrder keeps each row where it was: values change in place, a new process goes at the end of
// its group (a new group at the end), and one that exited stays, greyed ("gone"), until the order is released.
// A process is always known by its PID and start time (procKey), never by its place, so a reused PID is another one.

export const HOLD_MS = 2000;
export const procKey = (p) => (p ? `${p.pid}:${p.st}` : '');
export const groupRowKey = (key) => `g|${key}`;

const WRAPPERS = new Set(['bwrap']);
const MANAGERS = new Set(['systemd', '(sd-pam)', 'init']);
// (0.8.10) Kept per path: the list is grouped again every second (the rolling statistics, Processes.jsx), and on a
// machine with a few thousand processes the split and replace of every path were most of the Monitor's stall lines.
const baseNames = new Map();
const baseName = (s) => {
  const k = String(s || '');
  let v = baseNames.get(k);
  if (v === undefined) {
    if (baseNames.size > 4096) baseNames.clear();
    v = k.split('/').pop().replace(/ \(deleted\)$/, '');
    baseNames.set(k, v);
  }
  return v;
};
export const programOf = (p) => baseName(p.exe) || p.name || String(p.pid);
const isLordOS = (p) => p.app === 'lordos' || (!p.app && (/^lord-/.test(p.name || '') || /^lord-/.test(baseName(p.exe))));

// Is the order held right now? hover: the pointer is over the list; overlay: a menu or a sheet is open; leftAt: when
// the pointer left the list (0: never).
export function isPaused({ hover = false, overlay = false, leftAt = 0, now = Date.now(), holdMs = HOLD_MS } = {}) {
  return !!hover || !!overlay || (leftAt > 0 && now - leftAt < holdMs);
}

// The group key of every process of list: Map pid → { key, kind, top }. kind: 'kernel', 'app', 'lordos' or 'tree'.
export function groupKeys(list) {
  const r = groupTracker()(list);
  const out = new Map();
  for (const p of list || []) out.set(p.pid, r.keyOf(p.pid));
  return out;
}

// The groups of list (the whole process list: the tree needs every parent), each:
//   { key, kind, uid, user, procs: [process], item (the one whose name and icon the group shows), lead (its main
//     process: a tree's top, else the oldest that isn't a wrapper), cpu, mem, threads, count, stoppable }
export const buildGroups = (list) => groupTracker()(list).groups;

// (0.8.10) The grouping kept from one process list to the next. lord-server sends a new list once a second while
// Monitor shows Processes or Memory, and with a few thousand processes grouping it from scratch (twice: for the rolling
// statistics and for the table) was most of the Memory and Processes tabs' 60–75 ms stall lines. A tracker keeps what
// each process (PID and start time) is while its name, executable, app, user and protection stay the same: its key,
// its program, whether it is LordOS, a service manager or a wrapper, its group's key and that group's running totals;
// each parent chain is walked once per list (a process's top is its parent's, kept for the list), and nothing is made
// per process. track(list) gives the same groups as buildGroups did, and the same answer again for the same list:
//   { groups, pkeys: [procKey of list[i]], byPid: Map pid → process (made when first asked for), keyOf(pid):
//     { key, kind, top } as groupKeys }
const DEPTH = 64;
const SWEEP_EVERY = 30;                     // lists between two clean-ups of the processes no longer there
export function groupTracker() {
  const known = new Map();                  // pid → fact: what the process is
  const accs = new Map();                   // group key → its running totals
  const path = [];
  let gen = 0, lastList = null, lastOut = null;
  const factOf = (p) => {
    let f = known.get(p.pid);
    if (f && f.st === p.st && f.name === p.name && f.exe === p.exe && f.app === p.app && f.uid === p.uid && f.prot === p.prot) return f;
    const program = programOf(p);
    const lordos = isLordOS(p);
    let kind = 'tree', gkey = null;
    if (p.prot === 'kernel') { kind = 'kernel'; gkey = 'kernel'; }
    else if (p.app && p.app !== 'lordos') { kind = 'app'; gkey = `app:${p.uid}:${p.app}`; }
    else if (lordos) { kind = 'lordos'; gkey = `lordos:${p.uid}`; }
    f = { pid: p.pid, st: p.st, name: p.name, exe: p.exe, app: p.app, uid: p.uid, prot: p.prot, ppid: 0, p, gen: 0, key: procKey(p), program,
      start: p.start ?? p.st, wrapper: WRAPPERS.has(p.name), kind, gkey,
      // a boundary for the processes below it, whoever they are (another user is one too: checked on the way up)
      hard: p.pid <= 1 || p.prot === 'kernel' || !!p.app || lordos || MANAGERS.has(p.name) || MANAGERS.has(program),
      tgen: 0, top: null, tdist: 0, gtop: null, acc: null };
    known.set(p.pid, f);
    return f;
  };
  // the fact of a tree process's top for this list: the walk up to a boundary (another user's process, one of the
  // hard ones above, none or itself as its own parent), at most DEPTH steps; every fact on the way keeps it
  const topOf = (f) => {
    if (f.tgen === gen) return f.top;
    path.length = 0;
    let cur = f, top = null, dist = 0;
    for (let i = 0; i < DEPTH; i++) {
      if (cur.tgen === gen) {
        if (path.length + cur.tdist > DEPTH) break;
        top = cur.top; dist = cur.tdist;
        break;
      }
      path.push(cur);
      const up = known.get(cur.ppid);
      if (!up || up.gen !== gen || up.hard || up.uid !== f.uid || up === cur) {
        path.pop();
        cur.tgen = gen; cur.top = cur; cur.tdist = 0;
        top = cur;
        break;
      }
      cur = up;
    }
    if (!top) {
      // a chain deeper than DEPTH (or a loop): the plain walk, DEPTH steps at most from f, nothing kept on the way
      let t = f;
      for (let i = 0; i < DEPTH; i++) {
        const up = known.get(t.ppid);
        if (!up || up.gen !== gen || up.hard || up.uid !== f.uid || up === t) break;
        t = up;
      }
      return t;
    }
    for (let k = path.length - 1; k >= 0; k--) { const x = path[k]; x.tgen = gen; x.top = top; x.tdist = dist + path.length - k; }
    return top;
  };
  return function track(list) {
    if (list && list === lastList) return lastOut;
    gen++;
    const arr = list || [];
    const n = arr.length;
    const facts = new Array(n), pkeys = new Array(n);
    for (let i = 0; i < n; i++) {
      const p = arr[i];
      const f = factOf(p);
      f.p = p; f.ppid = p.ppid; f.gen = gen;
      facts[i] = f;
      pkeys[i] = f.key;
    }
    if (gen % SWEEP_EVERY === 0) {
      for (const [pid, f] of known) if (f.gen !== gen) known.delete(pid);
      for (const [key, g] of accs) if (g.gen !== gen - 1) { g.dead = true; accs.delete(key); }
    }
    const out = [];
    for (let i = 0; i < n; i++) {
      const p = arr[i], f = facts[i];
      let top = null;
      if (f.kind === 'tree') {
        top = topOf(f);
        if (f.gtop !== top || !f.gkey) { f.gtop = top; f.gkey = `tree:${p.uid}:${top.program}`; f.acc = null; }
      }
      let g = f.acc;
      if (!g || g.dead || g.key !== f.gkey) {
        g = accs.get(f.gkey);
        if (!g) accs.set(f.gkey, (g = { key: f.gkey, kind: f.kind, gen: 0, dead: false, at: 0, uid: 0, user: '', procs: null, cpu: 0, mem: 0, threads: 0, count: 0,
          oldTop: null, oldReal: null, oldAny: null, nameReal: null, nameAny: null }));
        f.acc = g;
      }
      if (g.gen !== gen) {
        g.gen = gen; g.at = out.length; g.uid = p.uid; g.user = p.user; g.procs = [];
        g.cpu = 0; g.mem = 0; g.threads = 0; g.count = 0;
        g.oldTop = g.oldReal = g.oldAny = g.nameReal = g.nameAny = null;
        out.push(g);
      }
      g.procs.push(p);
      g.cpu += p.cpu || 0;
      g.mem += p.pss > 0 ? p.pss : p.rss > 0 ? p.rss : 0;          // memtop.js memOf
      g.threads += p.threads || 0;
      g.count++;
      // the oldest (start time, then PID) of the group's tops, of its processes that aren't a wrapper and of all; the
      // first that carries an app's name among each of those last two
      if (top === f && (!g.oldTop || f.start < g.oldTop.start || (f.start === g.oldTop.start && p.pid < g.oldTop.pid))) g.oldTop = f;
      if (!g.oldAny || f.start < g.oldAny.start || (f.start === g.oldAny.start && p.pid < g.oldAny.pid)) g.oldAny = f;
      if (!g.nameAny && p.appName) g.nameAny = p;
      if (!f.wrapper) {
        if (!g.oldReal || f.start < g.oldReal.start || (f.start === g.oldReal.start && p.pid < g.oldReal.pid)) g.oldReal = f;
        if (!g.nameReal && p.appName) g.nameReal = p;
      }
    }
    const groups = new Array(out.length);
    for (let i = 0; i < out.length; i++) {
      const g = out[i];
      const lead = (g.oldTop || g.oldReal || g.oldAny).p;
      // the name and icon: the app's (any member that carries the app's name), else the lead's
      const item = (g.kind === 'app' && (g.oldReal ? g.nameReal : g.nameAny)) || lead;
      groups[i] = { key: g.key, kind: g.kind, uid: g.uid, user: g.user, procs: g.procs, item, lead, cpu: g.cpu, mem: g.mem, threads: g.threads, count: g.count,
        stoppable: g.kind === 'app' || g.kind === 'tree' };
    }
    let byPid = null;
    const g0 = gen;
    lastList = list;
    lastOut = {
      groups, pkeys,
      get byPid() {
        if (!byPid) { byPid = new Map(); for (const p of arr) byPid.set(p.pid, p); }
        return byPid;
      },
      // a process's group key while this is the latest list (null for a PID not in it)
      keyOf(pid) {
        const f = known.get(pid);
        if (!f || f.gen !== g0 || gen !== g0) return null;
        return { key: f.gkey, kind: f.kind, top: f.kind === 'tree' ? f.gtop.p : null };
      },
    };
    return lastOut;
  };
}


// The text a search matches: a process's names, command and PID.
export const procText = (p) => `${p.name} ${p.cmd || ''} ${p.appName || ''} ${p.pid}`.toLowerCase();

// The groups to show: one user's (uid) or everyone's (uid null), those whose name or any process matches needle
// (lower case); match: 'group' (its name matched: all its processes), 'procs' (only some of its processes did: those
// in shown) or 'all' (no search). label(group) is the group's shown name.
export function filterGroups(groups, { uid = null, needle = '', label = (g) => g.key } = {}) {
  const out = [];
  for (const g of groups) {
    if (uid != null && g.uid !== uid) continue;
    if (!needle) { out.push({ ...g, shown: g.procs, match: 'all' }); continue; }
    if (String(label(g)).toLowerCase().includes(needle)) { out.push({ ...g, shown: g.procs, match: 'group' }); continue; }
    const hit = g.procs.filter((p) => procText(p).includes(needle));
    if (hit.length) out.push({ ...g, shown: hit, match: 'procs' });
  }
  return out;
}

// Sorting: by key ('name', 'cpu', 'rss', 'threads', 'pid', 'user') and dir (1 or -1). For a group, 'rss' is its
// memory and 'pid' its lead's PID; ties go by key, then PID, so the order is always the same for the same values.
const cmp = (va, vb, dir, tie) => (va < vb ? -1 : va > vb ? 1 : tie) * dir;
const procCmp = ({ key, dir }, label) => (a, b) => {
  const va = key === 'name' ? String(label(a)).toLowerCase() : a[key], vb = key === 'name' ? String(label(b)).toLowerCase() : b[key];
  return cmp(va ?? 0, vb ?? 0, dir, a.pid - b.pid);
};
export function sortProcs(list, sort, label) {
  return [...list].sort(procCmp(sort, label));
}
// (0.8.10) The first n of sortProcs(list, sort, label), without sorting the rest: the flat table shows 150 rows of a
// few thousand processes. The order is total (ties go by PID), so the rows are the same ones in the same order.
export function topProcs(list, sort, label, n) {
  if (list.length <= n) return sortProcs(list, sort, label);
  const c = procCmp(sort, label);
  const best = [];
  // lord-server lists the processes by PID; ties go by PID in the order's direction, so walking the list that way
  // turns away most of a crowd of idle processes (0 % CPU) with one comparison each (the result doesn't depend on it)
  const back = sort.dir < 0, len = list.length;
  for (let i = 0; i < len; i++) {
    const p = list[back ? len - 1 - i : i];
    if (best.length === n && c(p, best[n - 1]) >= 0) continue;
    let lo = 0, hi = best.length;
    while (lo < hi) { const mid = (lo + hi) >> 1; if (c(p, best[mid]) < 0) hi = mid; else lo = mid + 1; }
    best.splice(lo, 0, p);
    if (best.length > n) best.pop();
  }
  return best;
}
export function sortGroups(list, { key, dir }, label) {
  const val = (g) => (key === 'name' ? String(label(g)).toLowerCase() : key === 'rss' ? g.mem : key === 'pid' ? g.lead?.pid ?? 0 : key === 'user' ? g.user || '' : g[key] ?? 0);
  return [...list].sort((a, b) => cmp(val(a), val(b), dir, a.key < b.key ? -1 : a.key > b.key ? 1 : 0));
}

// The rows in a held order. prev: the rows shown last time (gone ones included); fresh: the new rows, sorted; keyOf:
// a row's identity. Released (paused false): fresh as it is. Held: prev's order with each row's new values, the ones
// no longer in fresh kept with gone: true (and their last values), and the new ones at the end in fresh's order.
export function holdOrder(prev, fresh, keyOf, paused) {
  if (!paused || !prev || !prev.length) return fresh;
  const now = new Map(fresh.map((r) => [keyOf(r), r]));
  const out = [];
  const seen = new Set();
  for (const r of prev) {
    const k = keyOf(r);
    if (seen.has(k)) continue;
    seen.add(k);
    const n = now.get(k);
    out.push(n || (r.gone ? r : { ...r, gone: true, cpu: 0 }));
  }
  for (const r of fresh) if (!seen.has(keyOf(r))) out.push(r);
  return out;
}

// (0.8.10) The first n rows of holdOrder(prev, fresh, keyOf, paused) when only those are shown: prev is the last n rows
// shown, top the first n of the fresh sorted rows (topProcs) and all every fresh row (any order), by which a held row
// is still there or gone. The same rows as holdOrder over the whole lists, cut to n.
export function holdTop(prev, top, all, keyOf, paused, n) {
  if (!paused || !prev || !prev.length) return top;
  const now = new Map();
  for (const r of all) now.set(keyOf(r), r);
  const out = [];
  const seen = new Set();
  for (const r of prev) {
    const k = keyOf(r);
    if (seen.has(k)) continue;
    seen.add(k);
    const v = now.get(k);
    out.push(v || (r.gone ? r : { ...r, gone: true, cpu: 0 }));
  }
  for (const r of top) if (!seen.has(keyOf(r))) out.push(r);
  return out.length > n ? out.slice(0, n) : out;
}

// The grouped view's groups in a held order, each with its processes (rows) in a held order too. prev: the last
// result (or null); fresh: filtered and sorted groups whose `shown` processes are sorted. (0.8.10) A group marked
// sorted: false (closed: its processes aren't shown, so they weren't sorted) holds no order: when it opens while the
// order is held, its rows start from the fresh, sorted ones.
export function holdGroups(prev, fresh, paused) {
  if (!paused || !prev) return fresh.map((g) => ({ ...g, rows: g.shown }));
  const before = new Map(prev.map((g) => [g.key, g]));
  const groups = holdOrder(prev, fresh, (g) => g.key, true);
  return groups.map((g) => {
    const old = before.get(g.key);
    if (g.gone) return { ...g, cpu: 0, rows: (old?.rows || []).map((p) => (p.gone ? p : { ...p, gone: true, cpu: 0 })) };
    if (old && old.sorted === false && g.sorted !== false) return { ...g, rows: g.shown };
    return { ...g, rows: holdOrder(old?.rows || [], g.shown, procKey, true) };
  });
}

// What the tooltip of a group row says, taken when it opens: the number of processes, the one using the most CPU and
// the one using the most memory (resident). Only live processes count.
export function groupSummary(g) {
  const live = (g?.rows || g?.procs || []).filter((p) => !p.gone);
  if (!live.length) return { count: 0, cpu: null, mem: null };
  const top = (f) => live.reduce((a, b) => (f(b) > f(a) || (f(b) === f(a) && b.pid < a.pid) ? b : a));
  const c = top((p) => p.cpu || 0), m = top((p) => p.rss || 0);
  return { count: live.length, cpu: { name: c.name, pid: c.pid, cpu: c.cpu || 0 }, mem: { name: m.name, pid: m.pid, rss: m.rss || 0 } };
}

// The processes a group's Quit All acts on, taken when it is chosen: { pid, st, name, uid, user, prot }.
export const snapshotOf = (procs) => (procs || []).filter((p) => !p.gone).map((p) => ({ pid: p.pid, st: p.st, name: p.name, uid: p.uid, user: p.user, prot: p.prot || null }));

// What to do with a snapshot now, against the live list: send (still the same process: PID and start time match),
// reused (the PID is now another process: skipped), gone (already exited) and prot (protected: never signalled).
export function planStop(snapshot, live) {
  const byPid = new Map((live || []).map((p) => [p.pid, p]));
  const out = { send: [], reused: [], gone: [], prot: [] };
  for (const s of snapshot || []) {
    if (s.prot) { out.prot.push(s); continue; }
    const p = byPid.get(s.pid);
    if (!p) out.gone.push(s);
    else if (p.st !== s.st) out.reused.push(s);
    else out.send.push(s);
  }
  return out;
}

// The snapshot's processes still running (same PID and start time).
export function stillRunning(snapshot, live) {
  const ids = new Set((live || []).map(procKey));
  return (snapshot || []).filter((s) => ids.has(procKey(s)));
}

// The table's rows: a group row ({ group }) then, when the group is open (or the search matched only some of its
// processes), its processes ({ proc, parent: group key }).
export function flattenRows(groups, open) {
  const rows = [];
  for (const g of groups) {
    rows.push({ group: g });
    if (open.has(g.key) || g.match === 'procs') for (const p of g.rows) rows.push({ proc: p, parent: g.key });
  }
  return rows;
}
export const rowKeyOf = (r) => (r.group ? groupRowKey(r.group.key) : procKey(r.proc));

// ---- who started it: the chain of ancestors ----
// A process's chain, from the first ancestor below the session's root to the process itself: walking up the parents
// (ppid) of the same process list, it stops at PID 1, a kernel thread, a service manager or lord-sessiond (left out)
// and at the session's lord-server (kept: the root, which the view names after the component the chain runs in, the
// Terminal for one). Each link: { pid, st, name, app, self }. At most CHAIN_MAX links (the nearest).
export const CHAIN_MAX = 16;
const ROOTS = new Set(['systemd', '(sd-pam)', 'init', 'lord-sessiond']);
export function chainOf(p, byPid) {
  const out = [];
  const seen = new Set();
  for (let cur = p; cur && out.length < CHAIN_MAX && !seen.has(cur.pid); cur = byPid.get(cur.ppid)) {
    if (cur !== p && (cur.pid <= 1 || cur.prot === 'kernel' || ROOTS.has(cur.name))) break;
    seen.add(cur.pid);
    out.push({ pid: cur.pid, st: cur.st, name: cur.name, app: cur.app || null, self: !!cur.self });
    if (cur.self) break;
  }
  return out.reverse();
}

// The chains of a session's processes, kept by identity (PID and start time) while every process of the chain is
// still the same one (a parent that exited, or a PID now used by another process, makes it again).
export function chainCache() {
  const cache = new Map();
  return (p, byPid) => {
    const key = procKey(p);
    const hit = cache.get(key);
    if (hit && hit.every((l) => byPid.get(l.pid)?.st === l.st)) return hit;
    const c = chainOf(p, byPid);
    if (cache.size > 4000) cache.clear();
    cache.set(key, c);
    return c;
  };
}

// ---- where a process comes from: the origin badges ----
// Each badge stands on a fact LordOS can check, never on a name:
//   'system'     the executable belongs to the lordos package (or one of LordOS's own lordos-* packages);
//   'lordos'     a LordOS app: an isolated .lpk app (its scope app-lordos-lpk-<id>; facts.signer: who signed it). The
//                scope counts only in the session's root-owned subtree (mon.c mon_scope_parse), and the executable must
//                be one an app's process can have: the lordos package's lord-server (`lord-server --app <id>`) or the
//                app's own companion in its root-owned package folder (/usr/lib/lordos-apps/<id>/). Else the process is
//                badged by its executable like any other (lordosAppExe; security finding F10);
//   'flatpak'    a Flatpak app (its scope app-lordos-fp-<id>);
//   'webapp'     a web app (lord-web and WebKit in app-lordos-lordos-web-<app>; facts.webapp(app): its site);
//   'machine'    a machine's QEMU and passt (app-lordos-lordos-vm-<id>; facts.machine(id): its name);
//   'deb'        another installed package owns the executable (facts.origin(pkg): the repository's name);
//   'unpackaged' no package owns it (a program in the home folder, an unpackaged /opt, an AppImage).
// facts.owner(exe): the package that owns exe, '' for none, undefined while unknown (exeown.c answers). With the
// executable unreadable (another user's process) or the answer not in yet there is no badge. updated: the file was
// replaced while it runs (an update): it needs a restart.
export const ORIGINS = ['system', 'lordos', 'flatpak', 'deb', 'webapp', 'machine', 'unpackaged'];
const DELETED = ' (deleted)';
export const exePath = (exe) => (String(exe || '').endsWith(DELETED) ? String(exe).slice(0, -DELETED.length) : String(exe || ''));
export const isLordOSPackage = (pkg) => pkg === 'lordos' || /^lordos-[a-z0-9.+-]+$/.test(pkg || '');
// The package folder of the installed .lpk apps (server/src/sec/pkgapp.h PKGAPP_ROOT): root-owned, checked at load.
export const LPK_APPS_ROOT = '/usr/lib/lordos-apps/';
const LPK_ID = /^[A-Za-z0-9][A-Za-z0-9._-]*$/;
// Whether exe may be the process of the isolated app <id>: the lordos package's lord-server (facts.owner says so, from
// dpkg's root-owned database; the name alone proves nothing), or a file inside the app's own package folder (its
// companion). undefined while the owner isn't known yet. A process of the same person can name its scope after an app,
// never replace these root-owned files.
export function lordosAppExe(exe, id, facts = {}) {
  if (!exe || !LPK_ID.test(id) || id.includes('..')) return false;
  if (exe.startsWith(`${LPK_APPS_ROOT}${id}/`) && !exe.includes('/../') && !exe.includes('/./')) return true;
  if (!/\/lord-server$/.test(exe)) return false;
  const pkg = facts.owner?.(exe);
  return pkg === undefined || pkg === null ? undefined : pkg === 'lordos';
}
export function originOf(p, facts = {}) {
  if (!p || p.prot === 'kernel') return null;
  const updated = String(p.exe || '').endsWith(DELETED);
  const app = p.app || '';
  let m;
  if ((m = /^lpk:(.+)$/.exec(app))) {
    const ok = lordosAppExe(exePath(p.exe), m[1], facts);
    if (ok === undefined) return null;
    if (ok) return { kind: 'lordos', id: m[1], signer: facts.signer?.(m[1]) || null, updated };
    // not an app's executable: no seal and no signer, only what its executable is
  }
  if ((m = /^flatpak:(.+)$/.exec(app))) return { kind: 'flatpak', id: m[1], updated };
  if ((m = /^desktop:lordos-vm-(?:tor-)?(.+)$/.exec(app))) return { kind: 'machine', id: m[1], name: facts.machine?.(m[1]) || null, updated };
  if ((m = /^desktop:lordos-web-(.+)$/.exec(app))) return { kind: 'webapp', id: m[1], site: facts.webapp?.(m[1]) || null, updated };
  const exe = exePath(p.exe);
  if (!exe) return null;
  const pkg = facts.owner?.(exe);
  if (pkg === undefined || pkg === null) return null;
  if (isLordOSPackage(pkg)) return { kind: 'system', pkg, exe, updated };
  if (pkg) return { kind: 'deb', pkg, exe, origin: facts.origin?.(pkg) || null, updated };
  return { kind: 'unpackaged', exe, updated };
}
// A group's badge: its main process's (an app's scope gives every process of it the same one). One of LordOS's
// components (the Terminal's programs: lordos:terminal) gets none: its processes are whatever was run in it.
export const groupOriginOf = (g, facts) => (g.kind === 'kernel' || /^lordos:/.test(g.item?.app || '') ? null : originOf(g.lead, facts));

// ---- filters and the program picker ----
// origins: the badges to show ([]: all); program: a group key (the picker's choice, null: all). A process passes when
// its group is the chosen one and its badge (or, grouped, its group's) is one of origins.
export function passesFilter(o, groupKey, { origins = [], program = null } = {}) {
  if (program && groupKey !== program) return false;
  return !origins.length || (!!o && origins.includes(o.kind));
}
// The picker's programs: [key, label] of every group, by name.
export function programChoices(groups, label) {
  return groups.map((g) => [g.key, String(label(g))]).sort((a, b) => a[1].localeCompare(b[1]) || (a[0] < b[0] ? -1 : 1));
}
