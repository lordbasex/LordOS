// change.jsx — changing how a safe opens (docs/SAFE-SETTINGS.md 4 and 5), one request at a time, with today's calls: what is added first, what is
// taken off last, each confirmed with one of the ways that stays. Used by the sheets (sheets.jsx) and the assistant (assistant.jsx).
//
// ctx, from the window: { path, name, all: its ways now, info, ways(list): there are these now, reread(): the list is what the file says, note(text): said
// over the list, or halfway(…), ask(a): a sheet of sdk/safesheets.jsx (the recovery key, busy…), live(): is the window still there, and still this
// safe's: when it isn't, the others do nothing }
import { useEffect, useRef, useState } from 'react';
import { safes, safeParts, safeModel as M, safeSettingsModel as S, notify, oweRecovery, formatDate, formatTime, formatList, inSentence, t as tr } from '@lordos/sdk';

export const { Secret, NewPassword, Unlock, useUnlock, useSafeKey, useKeyEntry, SafeKey, Step, Problem, Waiting } = safeParts;
export const plainName = (w) => (w?.label ? w.label : tr(safeParts.WAY_LABEL[w?.kind] || safeParts.WAY_LABEL.key));
// two that are called the same are told apart (named, over the whole list)
export const wayName = (w) => w?.shown || plainName(w);
export const named = (ways) => S.named(ways, plainName, (x) => formatDate(new Date(x), 'numeric'), (x, seconds) => formatTime(new Date(x), { seconds }));

// A change that was left in the middle: the note says what opens the safe, from the list as it is when it is drawn, and what no longer does. was: the ways when it began
export const halfway = (was) => ({ was });
// (all null: the file can't be read now, so what opens it isn't known)
export function opensNow({ was }, all) {
  if (!all) return '';
  const l = S.sinceThen(was, all), gone = S.goneFor(l.now, l.gone), both = named([...l.now, ...gone]), now = both.slice(0, l.now.length);
  // a key that needs the password too says it, or it would read as one that opens alone; one that still does, as well. It is one key, also where it is there in two ways
  const called = (w) => {
    const name = w.label ? wayName(w) : inSentence(wayName(w));
    return S.sameKey(now, w) ? `${name} (${inSentence(tr('safes.cfg.key.alone'))})` : w.kind === 'both' ? tr('safes.cfg.halfway.both', { key: name }) : name;
  };
  const list = (x) => formatList(x.map(called));
  return [now.length ? tr('safes.cfg.halfway.now', { ways: list(now.filter((w) => S.sameKey(now, w)?.alone !== w)) }) : '', gone.length ? tr('safes.cfg.halfway.gone', { ways: list(both.slice(l.now.length)) }) : ''].filter(Boolean).join(' ');
}
// with no title over it: in a notice
export const halfwayText = (note, all) => [tr('safes.cfg.halfway'), opensNow(note, all)].filter(Boolean).join(' ');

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
// takes off what it had added, also where begin or the last step was still on its way; when that can't be done, the note says it, or a notice where the window
// has gone. With five minutes at most: only their last one is said.
// → useChange's, and { on: the change that was begun or null, soon, begin(args, fields, ok), step(args, fields, ok), finish(args, fields, ok), tryRecovery(fields, ok), undo(ok) }
export function useGuided(ctx, onClose) {
  const w = safeParts.useWork();
  const [on, setOn] = useState(null);                      // begin's answer, and { asked: bring as it began, made: [ids], warn: a key without a PIN }
  const [soon, setSoon] = useState(false);
  const live = useRef(null), last = useRef(null), now = useRef(ctx), closing = useRef(onClose);      // last: what was asked and has no answer yet, { what, p }
  const [start] = useState(ctx.all);
  live.current = on; now.current = ctx; closing.current = onClose;
  const over = (text) => { live.current = null; now.current.note(text); now.current.reread(); closing.current(); };
  const bad = (code) => {
    // the native's last word: that change isn't there any more, or nobody knows what is
    if (code === 'change-gone') over(tr('safes.err.change-gone'));
    else if (code === 'unsure') over(tr('safes.err.unsure'));
    else if (code !== 'cancelled') now.current.reread();
  };
  const run = (what, fn, ok) => w.run((step) => {
    const p = fn(step), one = { what, p }, over = () => { if (last.current === one) last.current = null; };
    last.current = one;
    p.then(over, over);
    return p;
  }, ok, { bad: (code, here) => { if (here) bad(code); } });
  const ways = (r) => { now.current.ways(r.ways); return r; };
  // said over the list, or in a notice where the window has gone
  const tell = (text) => { if (now.current.live()) now.current.note(text); else notify({ app: 'files', title: now.current.name, body: text }); };
  const undo = (change) => safes.undo(now.current.path, change).then((r) => {
    now.current.ways(r.ways);
    if (r.left) tell(tr(r.left === 'data' ? 'safes.cfg.undone.data' : 'safes.err.unsure'));
    else if (r.back) tell(tr('safes.cfg.recovery.undone'));
    return r;
  });
  // it went well: what there is to say of it
  const finished = (r, o) => {
    ways(r);
    const said = [r.left ? tr(r.left === 'data' ? 'safes.cfg.undone.data' : 'safes.err.unsure') : '', r.kept === 'old' ? tr('safes.cfg.keep.old') : '', o?.warn ? tr('safes.cfg.noPin') : ''].filter(Boolean);
    if (said.length) tell(said.join(' '));
  };
  // The sheet has gone: what was added goes too. From a remote desktop it isn't taken off (safeChangeable), so it waits, while the change lasts, for the
  // person to be alone at this computer again; until then, and if it can't be done, what opens the safe is said
  const takeBack = (change, until) => {
    const mine = halfway(start), end = until || Date.now() + 300000;
    let said = false;
    const leave = () => {
      if (now.current.live()) { now.current.note(mine); now.current.reread(); return; }
      safes.info(now.current.path).then((i) => tell(halfwayText(mine, i.ways)), () => tell(tr('safes.cfg.halfway')));
    };
    const go = () => undo(change).then(() => { if (said && now.current.live()) now.current.note((n) => (n === mine ? '' : n)); }, (e) => {
      if (['afar', 'refused'].includes(e?.code) && Date.now() < end) { if (!said && now.current.live()) { said = true; now.current.note(mine); } setTimeout(go, 1500); } else leave();
    });
    go();
  };
  useEffect(() => () => {
    const o = live.current, { what, p } = last.current || {}, back = () => { if (o) takeBack(o.change, o.until); };
    if (!p) { back(); return; }
    // what takes it off is let go on; anything else is stopped first, and it may have been made all the same
    if (what !== 'undo') p.cancel?.();
    p.then((r) => { if (what === 'begin') takeBack(r.change, r.until); else if (what === 'finish') finished(r, o); else if (what !== 'undo') back(); },
      (e) => { if (what === 'finish' && e?.code === 'unsure') { tell(tr('safes.err.unsure')); now.current.reread(); } else back(); });
  }, []);
  useEffect(() => {
    if (!on?.until) return undefined;
    const id = setInterval(() => setSoon(S.nearlyOver(on.until, Date.now())), 1000);
    return () => clearInterval(id);
  }, [on?.until]);
  return {
    busy: w.busy, step: w.step, code: w.error, fail: w.fail, clear: w.clear, on, soon: soon && !!on,
    problem: safeParts.errText(w.error, w.tries),
    begin: (args, fields, ok) => run('begin', (step) => safes.begin(ctx.path, args, fields, step), (r) => { ways(r); const o = { ...r, asked: r.bring, made: [], warn: false }; live.current = o; setOn(o); ok?.(o); }),
    add: (args, fields, ok) => run('step', (step) => safes.step(ctx.path, { change: live.current.change, ...args, ...(args.label != null ? { label: M.fitLabel(args.label.trim()) } : null) }, fields, step), (r) => {
      ways(r);
      const o = { ...live.current, bring: r.bring, made: [...live.current.made, ...r.made], warn: live.current.warn || r.noPin };
      live.current = o; setOn(o); ok?.(r, o);
    }),
    finish: (args, fields, ok) => run('finish', (step) => safes.finish(ctx.path, { change: live.current.change, ...args, ...(live.current.bring.length ? { drop: live.current.bring } : null) }, fields, step), (r) => {
      const o = live.current;
      live.current = null;
      finished(r, o);
      ok?.(r);
    }),
    tryRecovery: (fields, ok) => run('try', (step) => safes.tryWay(ctx.path, { way: 'recovery' }, fields, step), ok),
    undo: (ok) => run('undo', () => undo(live.current.change), (r) => { live.current = null; ok?.(r); }),
  };
}
