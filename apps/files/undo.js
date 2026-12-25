// undo.js — Undo and Redo in one Files window (Ctrl+Z, Ctrl+Shift+Z, Edit → Undo / Redo): the window's history
// (sdk/fileundomodel.js, pure and tested) and the lord.fs calls that record and run it. Nothing new is reached: the same
// rename, Trash and restore Files already uses, in the person's own places only (lord.fs writes there and nowhere else),
// and every step refuses a taken name natively (RENAME_NOREPLACE, fs.trashRestoreExists, fs.exists).
//
// Not undone: deleting for good and emptying the Trash (they keep their warning), Cloud accounts and network shares
// (their servers can't refuse a taken name for sure), what another window or app did.
import { fs, fileJobsNow, moveFileExact } from '@lordos/sdk';
import { moveTags } from './ops.js';
import {
  emptyHistory, record, recordRename, appendSteps, nextUndo, nextRedo, undone, redone, dropped, plan, afterRun, newTrashId, jobsAt, withTrashIds,
} from '../../sdk/fileundomodel.js';

const local = (p) => typeof p === 'string' && p.startsWith('/') && !fs.isRemote(p);
const stampOf = (p) => { try { const st = fs.stat(p); return st && st.btime ? { btime: st.btime } : null; } catch (e) { return null; } };
const trashIds = () => { try { return new Set(fs.trashList().map((x) => x.id)); } catch (e) { return new Set(); } };
const listTrash = () => { try { return fs.trashList(); } catch (e) { return []; } };
const crossDisk = (e) => !!e && e.code === 'sys.errno' && (e.params?.errno === 'EXDEV' || e.params?.errno === '18');

// onChange(): the history changed (the window draws its menu again)
export function createUndo(onChange = () => {}) {
  let h = emptyHistory();
  let pending = 0;                          // copies and moves of this window not ended yet: Undo waits for them
  const set = (next) => { if (next !== h) { h = next; onChange(); } };
  // a job of this window's own (an undone move across disks): Undo waits for it too
  const waitFor = () => { pending++; let once = false; return () => { if (once) return; once = true; pending--; onChange(); }; };
  // a transfer's onDone: its items (and what Replace sent to the Trash) become one entry, or join entry `into`
  const transferDone = (into) => {
    pending++;
    let once = false;
    return ({ items = [], replaced = [] } = {}) => {
      if (once) return;
      once = true;
      pending--;
      const steps = [
        ...replaced.filter((r) => r.id && local(r.path)).map((r) => ({ t: 'trash', path: r.path, id: r.id })),
        ...items.filter((it) => local(it.dst) && (!it.move || local(it.src)))
          .map((it) => (it.move ? { t: 'move', from: it.src, to: it.dst, stamp: stampOf(it.dst) } : { t: 'create', path: it.dst, stamp: stampOf(it.dst) })),
      ];
      if (into) set(appendSteps(h, into, steps));
      else set(record(h, { kind: items.some((it) => it.move) ? 'move' : 'copy', steps }));
      if (!steps.length) onChange();
    };
  };
  return {
    history: () => h,
    waiting: () => pending > 0,
    next: (way) => (way === 'undo' ? nextUndo(h) : nextRedo(h)),
    rename(from, to) { if (local(from) && local(to)) set(recordRename(h, from, to, stampOf(to))); },
    // → the entry's id, for the moves New Folder With Selection adds to it
    newFolder(path) {
      if (!local(path)) return null;
      set(record(h, { kind: 'newFolder', naming: true, steps: [{ t: 'create', path, stamp: stampOf(path), newFolder: true }] }));
      return h.undo[h.undo.length - 1].id;
    },
    // around the sends to the Trash of one action: trashing() before, then done(paths that went). Their trash ids are
    // looked up when they are undone (trashIdSince), so Delete doesn't list the Trash
    trashing() {
      const since = Date.now();
      return (went) => {
        const ok = went.filter(local);
        const until = Date.now();
        if (ok.length) set(record(h, { kind: 'trash', steps: ok.map((p) => ({ t: 'trash', path: p, id: null, since, until })) }));
      };
    },
    // the onDone of transfer / transferAsking / paste (sdk/fileops.js); into: New Folder With Selection's entry
    transfer: transferDone,
    // way: 'undo' | 'redo' → { none } | { wait, entry } | { refused, path, entry } | { error, entry } | { ok, entry }, or
    // { running } on a slow disk, whose steps run on lord-server's workers: late(answer) at the end, and Undo waits for it
    run(way, late = () => {}) {
      let entry = way === 'undo' ? nextUndo(h) : nextRedo(h);
      if (!entry) return { none: true };
      if (pending) return { wait: true, entry };
      const listed = entry.steps.some((s) => s.t === 'trash' && !s.id) ? listTrash() : null;
      if (listed) entry = withTrashIds(entry, listed);
      const jobs = fileJobsNow();
      let inTrash = listed ? new Set(listed.map((x) => x.id)) : null;
      const probe = {
        stat: (p) => { try { const st = fs.stat(p); return st ? { dir: !!st.dir, btime: st.btime || 0 } : null; } catch (e) { return null; } },
        list: (p) => { try { return fs.list(p).map((x) => x.name); } catch (e) { return null; } },
        busy: (p) => jobsAt(jobs, p),
        inTrash: (id) => { if (!inTrash) inTrash = trashIds(); return inTrash.has(id); },
      };
      const p = plan(entry, way, probe);
      if (!p.ok) {
        if (p.why !== 'busy') set(dropped(h, entry));      // it can't come back: the next Ctrl+Z goes on before it
        return { refused: p.why, path: p.path, entry };
      }
      const before = p.actions.some((a) => a.op === 'trash') ? trashIds() : null;
      const ran = [];
      // the end of the run: trash ids and birth times recorded where the items are now, the entry to the other list;
      // stopped halfway (another program changed the disk between the check and the step), what ran stays, nothing was
      // overwritten, and the entry leaves the history
      const finish = (error) => {
        const ids = new Map();
        if (before) {
          const after = listTrash();
          for (const a of ran) if (a.op === 'trash') ids.set(a.step, newTrashId(before, after, a.path));
        }
        if (error) {
          set(dropped(h, entry));
          const at = p.actions[ran.length];
          return error.undoWhy ? { refused: error.undoWhy, path: at ? (at.path || at.from) : '', entry, partial: ran.length > 0 } : { error, entry, partial: ran.length > 0 };
        }
        const next = afterRun(entry, ran, ids);
        // a different item that takes the name later is refused: the stamp of each item where it is now
        for (const a of ran) if (a.op !== 'trash') next.steps[a.step] = { ...next.steps[a.step], stamp: stampOf(a.op === 'rename' ? a.to : a.path) };
        set(way === 'undo' ? undone(h, next) : redone(h, next));
        return { ok: true, entry };
      };
      // runs the actions from i on; a move across disks goes on from its job's end, only if it ended well
      const runFrom = (i) => {
        for (; i < p.actions.length; i++) {
          const a = p.actions[i];
          const step = a.op === 'rename' ? fs.isSlow(a.from) || fs.isSlow(a.to) : fs.isSlow(a.op === 'trash' ? a.path : a.id);
          if (step) {
            const done = waitFor();
            const next = i + 1;
            const went = () => { if (a.op === 'rename') moveTags(a.from, a.to); ran.push(a); done(); const r = runFrom(next); if (!r.running) late(r); };
            (async () => {
              if (a.op === 'rename') return fs.renameAsync(a.from, a.to);
              if (a.op !== 'trash') return fs.restoreAsync(a.id);
              if (a.empty) { const n = await fs.listAsync(a.path).then((l) => l.length, () => null); if (n !== 0) throw Object.assign(new Error('notEmpty'), { undoWhy: 'notEmpty' }); }
              return fs.trashAsync(a.path);
            })().then(went, (e) => {
              if (a.op === 'rename' && crossDisk(e)) {
                moveFileExact(a.from, a.to, ({ items = [] } = {}) => { if (items.length) went(); else { done(); late(finish(new Error('move'))); } });
                return;
              }
              done();
              late(finish(e));
            });
            return { running: true, entry };
          }
          try {
            if (a.op === 'rename') {
              try { fs.rename(a.from, a.to); } catch (e) {
                if (!crossDisk(e)) throw e;
                // across disks: a move job to that exact place (it refuses a taken name); Undo waits for it
                const done = waitFor();
                moveFileExact(a.from, a.to, ({ items = [] } = {}) => {
                  done();
                  if (!items.length) { finish(new Error('move')); return; }
                  moveTags(a.from, a.to);
                  ran.push(a);
                  const r = runFrom(i + 1);
                  if (!r.running && !r.ok) late(r);
                });
                return { ok: true, entry, later: true };
              }
              moveTags(a.from, a.to);
            } else if (a.op === 'trash') {
              // a new folder goes only while it is still empty, checked again right before
              if (a.empty) { let n = null; try { n = fs.list(a.path).length; } catch (e) { n = null; } if (n !== 0) throw Object.assign(new Error('notEmpty'), { undoWhy: 'notEmpty' }); }
              fs.trash(a.path);
            } else {
              fs.restore(a.id);
            }
            ran.push(a);
          } catch (e) { return finish(e); }
        }
        return finish(null);
      };
      return runFrom(0);
    },
  };
}
