// change.jsx — changing how a safe opens (docs/SAFE-SETTINGS.md 4 and 5), one request at a time, with today's calls: what is added first, what is
// taken off last, each confirmed with one of the ways that stays. Used by the sheets (sheets.jsx) and the assistant (assistant.jsx).
//
// ctx, from the window: { path, name, all: its ways now, info, ways(list): there are these now, reread(): the list is what the file says, note(text): said
// over the list, ask(a): a sheet of sdk/safesheets.jsx (the recovery key, busy…) }
import { useEffect, useRef, useState } from 'react';
import { safes, safeParts, safeModel as M, safeSettingsModel as S, notify, oweRecovery, t as tr } from '@lordos/sdk';

export const { Secret, NewPassword, Unlock, useUnlock, useSafeKey, useKeyEntry, SafeKey, Step, Problem, Waiting } = safeParts;
export const wayName = (w) => (w?.label ? w.label : tr(safeParts.WAY_LABEL[w?.kind] || safeParts.WAY_LABEL.key));

// → { busy, step, problem, add(args, fields, ok), remove(way, proof, fields, ok), recovery(proof, fields, ok), fail(code), clear(), cancel() }
// ok(ways): it was made, and it is in the file. onOver(): what is there now isn't known, or only half of it was done: the note says it, and the sheet goes
export function useChange(ctx, onOver) {
  const w = safeParts.useWork();
  const now = useRef(ctx);
  now.current = ctx;
  // after an error the list is what is in the file, not what was there before
  const bad = (what) => (code, here) => {
    const lost = what === 'recovery' ? 'safes.ways.recoveryLost' : 'safes.err.unsure';
    if (!here) { if (code === 'unsure') notify({ app: 'files', title: ctx.name, body: tr(lost) }); return; }
    if (code === 'cancelled') return;
    if (code === 'unsure') { now.current.note(tr(lost)); w.clear(); onOver(); }
    now.current.reread();
  };
  const said = (way, ok) => ({ ways, left }) => {
    now.current.ways(ways);
    // the disk failed in the middle: what the list says then isn't enough
    if (left === 'data') now.current.note(tr('safes.ways.left', { way: wayName(way) }));
    else if (left) { now.current.note(tr('safes.err.unsure')); now.current.reread(); onOver(); return; }
    ok(ways);
  };
  return {
    busy: w.busy, step: w.step, code: w.error, fail: w.fail, clear: w.clear, cancel: w.cancel,
    problem: w.error === 'failed' ? tr('safes.ways.nothing') : safeParts.errText(w.error, w.tries),
    add: ({ kind, label = '', proof }, fields, ok) => w.run((step) => safes.addWay(ctx.path, { kind, label: M.fitLabel(label.trim()), proof }, fields, step), said(null, ok), { bad: bad('add') }),
    remove: (way, proof, fields, ok) => w.run((step) => safes.removeWay(ctx.path, { id: way.id, proof }, fields, step), said(way, ok), { bad: bad('remove') }),
    recovery: (proof, fields, ok) => w.run((step) => safes.newRecovery(ctx.path, { proof }, fields, step), ok,
      { bad: bad('recovery'), late: (r) => oweRecovery(ctx.path, { code: r.recovery, left: r.left }) }),
    // any other request; ok(r)
    run: (fn, ok, more) => w.run(fn, ok, more),
  };
}

// One change confirmed once, kept by lord-vault while it lasts (sdk/safenative.js begin, step, finish, undo). Closing the sheet or the window in the middle
// takes off what it had added; when that can't be done, the note says it. With five minutes at most: only their last one is said.
// → useChange's, and { on: the change that was begun or null, soon, begin(args, fields, ok), step(args, fields, ok), finish(args, fields, ok), tryRecovery(fields, ok), undo(ok) }
export function useGuided(ctx, onClose) {
  const w = safeParts.useWork();
  const [on, setOn] = useState(null);                      // begin's answer, and { asked: bring as it began, made: [ids], warn: a key without a PIN }
  const [soon, setSoon] = useState(false);
  const live = useRef(null), last = useRef(null), now = useRef(ctx), closing = useRef(onClose);
  live.current = on; now.current = ctx; closing.current = onClose;
  const over = (text) => { live.current = null; now.current.note(text); now.current.reread(); closing.current(); };
  const bad = (code) => {
    // the native's last word: that change isn't there any more, or nobody knows what is
    if (code === 'change-gone') over(tr('safes.err.change-gone'));
    else if (code === 'unsure') over(tr('safes.err.unsure'));
    else if (code !== 'cancelled') now.current.reread();
  };
  const run = (fn, ok) => w.run((step) => { const p = fn(step); last.current = p; return p; }, ok, { bad: (code, here) => { if (here) bad(code); } });
  const ways = (r) => { now.current.ways(r.ways); return r; };
  // whoever closes it: what was being asked is stopped first, and then what was added goes
  const undo = (change) => safes.undo(ctx.path, change).then((r) => {
    now.current.ways(r.ways);
    if (r.left) now.current.note(tr(r.left === 'data' ? 'safes.cfg.undone.data' : 'safes.err.unsure'));
    else if (r.back) now.current.note(tr('safes.cfg.recovery.undone'));
    return r;
  });
  useEffect(() => () => {
    const c = live.current?.change;
    if (!c) return;
    const p = last.current;
    p?.cancel?.();
    const back = () => undo(c).catch(() => { now.current.note(tr('safes.cfg.halfway')); now.current.reread(); });
    if (p) p.then(back, back); else back();
  }, []);
  useEffect(() => {
    if (!on?.until) return undefined;
    const id = setInterval(() => setSoon(S.nearlyOver(on.until, Date.now())), 1000);
    return () => clearInterval(id);
  }, [on?.until]);
  return {
    busy: w.busy, step: w.step, code: w.error, fail: w.fail, clear: w.clear, on, soon: soon && !!on,
    problem: safeParts.errText(w.error, w.tries),
    begin: (args, fields, ok) => run((step) => safes.begin(ctx.path, args, fields, step), (r) => { ways(r); const o = { ...r, asked: r.bring, made: [], warn: false }; live.current = o; setOn(o); ok?.(o); }),
    add: (args, fields, ok) => run((step) => safes.step(ctx.path, { change: live.current.change, ...args, ...(args.label != null ? { label: M.fitLabel(args.label.trim()) } : null) }, fields, step), (r) => {
      ways(r);
      const o = { ...live.current, bring: r.bring, made: [...live.current.made, ...r.made], warn: live.current.warn || r.noPin };
      live.current = o; setOn(o); ok?.(r, o);
    }),
    finish: (args, fields, ok) => run((step) => safes.finish(ctx.path, { change: live.current.change, ...args, ...(live.current.bring.length ? { drop: live.current.bring } : null) }, fields, step), (r) => {
      const warn = live.current.warn;
      live.current = null;
      ways(r);
      const said = [r.left ? tr(r.left === 'data' ? 'safes.cfg.undone.data' : 'safes.err.unsure') : '', r.kept === 'old' ? tr('safes.cfg.keep.old') : '', warn ? tr('safes.cfg.noPin') : ''].filter(Boolean);
      if (said.length) now.current.note(said.join(' '));
      ok?.(r);
    }),
    tryRecovery: (fields, ok) => run((step) => safes.tryWay(ctx.path, { way: 'recovery' }, fields, step), ok),
    undo: (ok) => run(() => undo(live.current.change), (r) => { live.current = null; ok?.(r); }),
  };
}
