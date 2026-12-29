// change.jsx — changing how a safe opens (docs/SAFE-SETTINGS.md 4 and 5), one request at a time, with today's calls: what is added first, what is
// taken off last, each confirmed with one of the ways that stays. Used by the sheets (sheets.jsx) and the assistant (assistant.jsx).
//
// ctx, from the window: { path, name, all: its ways now, info, ways(list): there are these now, reread(): the list is what the file says, note(text): said
// over the list, ask(a): a sheet of sdk/safesheets.jsx (the recovery key, busy…) }
import { useRef } from 'react';
import { safes, safeParts, safeModel as M, notify, oweRecovery, t as tr } from '@lordos/sdk';

export const { Secret, NewPassword, Unlock, useUnlock, Step, Problem, Waiting } = safeParts;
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
    problem: w.error === 'failed' ? tr('safes.ways.nothing') : safeParts.errText(w.error),
    add: ({ kind, label = '', proof }, fields, ok) => w.run((step) => safes.addWay(ctx.path, { kind, label: M.fitLabel(label.trim()), proof }, fields, step), said(null, ok), { bad: bad('add') }),
    remove: (way, proof, fields, ok) => w.run((step) => safes.removeWay(ctx.path, { id: way.id, proof }, fields, step), said(way, ok), { bad: bad('remove') }),
    recovery: (proof, fields, ok) => w.run((step) => safes.newRecovery(ctx.path, { proof }, fields, step), ok,
      { bad: bad('recovery'), late: (r) => oweRecovery(ctx.path, { code: r.recovery, left: r.left }) }),
  };
}
