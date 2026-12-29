// guided.jsx — changing how a safe opens, confirmed once (docs/SAFE-SETTINGS.md 5 and 7.2): from one way of opening it to another, another password, and the PIN of
// a key. lord-vault keeps the confirmation while the change lasts; what stops opening the safe goes at the end, and only when what is new has opened it. Used
// where this lord-server can (safeCan('begin')); else assistant.jsx and sheets.jsx, with a confirmation for each request.
import { useState } from 'react';
import { View, TextInput, usePassword, samePasswords, safeCan, useNarrow, useWindowPalette, safeModel as M, safeSettingsModel as S, t as tr } from '@lordos/sdk';
import { Sheet, Note, Pill, T, Link } from './ui.jsx';
import { useGuided, wayName, Secret, NewPassword, useUnlock, useSafeKey, useKeyEntry, SafeKey, Problem } from './change.jsx';
import { Proof, Working, sameAsProof } from './sheets.jsx';
import { Steps, stepName } from './assistant.jsx';

// the keys that aren't here and stop opening it at the end, each by its name (finish's drop)
const Gone = ({ c, ways }) => (c.on?.bring || []).map((id) => <Note key={id} warn icon="usbkey">{tr('safes.cfg.bring.gone', { key: wayName(ways.find((w) => w.id === id)) })}</Note>);
const Soon = ({ c }) => (c.soon ? <Note warn icon="clock">{tr('safes.cfg.soon')}</Note> : null);
const RECOVERY = 'XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX';

// to: how it is to open. more: in a safe that needs both, one key more
export function Guided({ ctx, to, more, onClose }) {
  const p = useWindowPalette(), narrow = useNarrow(760);
  const goal = more ? 'both' : to;
  const [start] = useState(ctx.all);                       // as it was when this began
  const c = useGuided(ctx, onClose);
  const [proof, setProof] = useState('');                  // with what it was begun
  const [known, setKnown] = useState(false);               // the recovery key was tried, or another one was made
  const [skipped, setSkipped] = useState([]);              // keys that aren't here
  const [anon, setAnon] = useState(0);                     // how many new things without a key of before are done
  const [label, setLabel] = useState(''), [other, setOther] = useState(false);
  const pw = usePassword(), again = usePassword(), rec = usePassword();
  const [last, setLast] = useState(null);                  // the key that was used last: { turn, made }
  const extra = more ? { kind: 'both' } : null;
  const plan = S.planOf(start, goal);
  const list = c.on ? S.toAdd(start, goal, c.on.asked, extra) : [...plan.add, ...(extra ? [{ ...extra, key: null }] : [])];
  const goes = c.on ? c.on.goes.length > 0 : !more && plan.remove.length > 0;
  const left = c.on ? S.leftToAdd(list, c.on.bring, skipped, anon) : list;
  const add = left[0], phase = !c.on ? 'prove' : goes && !known ? 'recovery' : add ? 'add' : 'finish';
  // (the first that is joined is about the password, and is called so. Every key goes with the same one: only there may another be chosen)
  const joins = list.filter((a) => !left.includes(a)).concat(left);
  const steps = S.guidedSteps(joins, goes).map((s) => (s.id === 'add' && more ? { ...s, add: { ...s.add, kind: 'key' } } : s.id === 'add' && s.add.kind === 'both' && s.add === joins[0] ? { ...s, first: true } : s.id === 'add' && s.add.key && skipped.includes(s.add.key.id) ? { ...s, skipped: true } : s));
  const at = phase === 'prove' ? 0 : phase === 'recovery' ? 1 : phase === 'finish' ? steps.length - 1 : (goes ? 2 : 1) + list.length - left.length;
  const step = steps[at];
  const proofs = phase === 'finish' ? S.finishProofs(ctx.all, c.on.goes, c.on.made) : S.beginProofs(start, more ? 'more' : goal);
  const key = useSafeKey(goal !== 'password' || S.keysOf(start).length > 0, c.busy);
  const u = useUnlock(proofs, { key });
  // the only key there is may be the one that was just used, and not the one this step is about
  const e = useKeyEntry({ key, use: 'make', other: !!last && last.turn === key.turn && (last.made || !add?.key) });
  const wants = add?.kind, words = wants === 'password' || wants === 'both';
  // the password that is joined is the one that was typed to begin, or in the step before, unless they want another
  const same = wants === 'both' && (S.typedPassword(proof) || list.some((a) => a.kind === 'both' && !left.includes(a))) && !other;
  const ready = phase === 'recovery' ? rec.native && rec.filled : phase === 'add' ? (wants === 'password' || e.ready) && (!words || same || (pw.native && pw.filled)) : u.ready;
  const clean = () => { for (const f of [pw, again, rec, e]) f.clear(); u.clear(); setLabel(''); };
  const go = () => {
    if (c.busy || !ready) return;
    if (phase === 'prove') { const way = u.way; c.begin({ goal, proof: way }, u.fields(true), () => { setProof(way); if (way === 'key' || way === 'both') setLast({ turn: key.turn, made: false }); clean(); }); return; }
    if (phase === 'recovery') { c.tryRecovery({ recovery: rec.take() }, () => { setKnown(true); clean(); }); return; }
    if (phase === 'finish') { c.finish({ proof: u.way, ...(ctx.info?.kept ? { keep: true } : null) }, u.fields(true), onClose); return; }
    const fields = {};
    if (words && !same) {
      if (pw.chars < M.PASSWORD_MIN) { c.fail('short'); return; }
      if (!samePasswords(pw, again)) { c.fail('mismatch'); return; }
      fields.password = pw.take(); fields.repeat = again.take();
    }
    const pin = wants === 'password' ? 0 : e.take();
    if (pin > 0) fields.pin = pin;
    c.add({ kind: wants, ...(add.key || wants === 'password' ? null : { label }) }, fields, () => { if (wants !== 'password') setLast({ turn: key.turn, made: true }); if (!add.key) setAnon((n) => n + 1); setOther(false); clean(); });
  };
  const another = () => c.add({ kind: 'recovery' }, {}, (r) => { setKnown(true); clean(); ctx.ask({ kind: 'recovery', path: ctx.path, code: r.recovery, left: r.left, mount: '' }); });
  const body = c.busy ? <Working c={c} /> : phase === 'prove' ? <>
    <T s={15} b>{tr('safes.cfg.step.prove')}</T>
    <T dim>{tr('safes.cfg.prove.why')}</T>
    <Proof key="prove" ways={proofs} u={u} autoFocus onSubmit={go} onCancel={onClose} />
  </> : phase === 'recovery' ? <>
    <T s={15} b>{tr('safes.cfg.recovery.have')}</T>
    <T dim>{tr('safes.cfg.recovery.type')}</T>
    <Secret field={rec} autoFocus placeholder={RECOVERY} onSubmit={go} onCancel={onClose} />
    <Link label={tr('safes.cfg.recovery.lost')} onClick={another} />
  </> : phase === 'add' ? <>
    <T s={15} b>{add.key && !step.first ? tr('safes.cfg.bring', { key: wayName(add.key) }) : stepName(step)}</T>
    {words ? same ? <><T dim>{tr('safes.cfg.joins.same')}</T>{step.first ? <Link label={tr('safes.cfg.joins.other')} onClick={() => setOther(true)} /> : null}</>
      : <><T dim>{tr(wants === 'both' ? 'safes.cfg.joins.how' : 'safes.cfg.password.twice')}</T><NewPassword pw={pw} again={again} placeholder={tr('safes.cfg.password.new')} autoFocus onSubmit={go} onCancel={onClose} /></> : null}
    {wants === 'password' ? null : <>
      <T dim>{add.key ? step.first ? tr('safes.cfg.bring.first', { key: wayName(add.key) }) : tr('safes.cfg.bring.how') : tr('safes.cfg.newKey.how')}</T>
      {add.key ? null : <TextInput spellCheck={false} autoFocus={same} value={label} onChange={(v) => setLabel(M.fitLabel(v))} placeholder={tr('safes.cfg.name.hint')} onSubmit={go} onCancel={onClose} accessibilityLabel={tr('safes.cfg.name')} />}
      <SafeKey e={e} both={wants === 'both'} onSubmit={go} onCancel={onClose} plain={<Secret field={e.pin} quiet placeholder={tr('safes.cfg.pin.if')} onSubmit={go} onCancel={onClose} />} />
      {S.maySkip(left, add, ctx.all, wants) ? <Link label={tr('safes.cfg.bring.skip')} onClick={() => { clean(); setSkipped((l) => [...l, add.key.id]); }} /> : null}
    </>}
  </> : <>
    <T s={15} b>{tr(goes ? 'safes.cfg.finish.title' : 'safes.cfg.step.try')}</T>
    <T dim>{tr(goes ? 'safes.cfg.finish.why' : 'safes.cfg.finish.try')}</T>
    <Proof key="finish" ways={proofs} u={u} autoFocus onSubmit={go} onCancel={onClose} />
    <Gone c={c} ways={[...start, ...ctx.all]} />
    {goes ? <Note warn icon="copies">{tr('safes.cfg.remove.copies')}</Note> : null}
  </>;
  return (
    <Sheet width={780} title={tr(more ? 'safes.cfg.addKey.title' : `safes.cfg.to.${to}`)} subtitle={tr('safes.cfg.stepOf', { name: ctx.name, n: at + 1, total: steps.length })} onClose={onClose}
      footer={<><Pill label={tr('files.cancel')} onClick={onClose} /><Pill primary label={tr(phase === 'finish' ? 'safes.cfg.finish' : 'safes.cfg.next')} disabled={!ready || c.busy} onClick={go} /></>}>
      <View style={{ flexDirection: 'row', gap: 24 }}>
        {narrow ? null : <Steps steps={steps} at={at} />}
        <View style={{ flex: 1, minWidth: 0, gap: 14, minHeight: 250 }}>
          {body}
          <Problem>{c.problem}</Problem>
          <Soon c={c} />
          <View style={{ flex: 1 }} />
          <View style={{ paddingTop: 12, borderTopWidth: 1, borderColor: p.line }}><T s={12} dim>{tr(`safes.cfg.cut.${S.cutIn(steps, at)}`)}</T></View>
        </View>
      </View>
    </Sheet>
  );
}

// ---- another password: the one of now and the new one twice; then the new one once more, which takes the other off ----
export function GuidedPassword({ ctx, way, onClose }) {
  const both = S.modeOf(ctx.all).mode === 'both', kind = both ? 'both' : 'password';
  const [start] = useState(ctx.all);
  const c = useGuided(ctx, onClose);
  const pw = usePassword(), again = usePassword();
  const [same, setSame] = useState(false);
  const made = !!c.on && c.on.made.length > 0;
  const proofs = made ? S.finishProofs(ctx.all, c.on.goes, c.on.made) : start;
  const u = useUnlock(proofs, { hold: c.busy });
  const add = () => { c.add({ kind }, { password: pw.take(), repeat: again.take() }); };
  const go = () => {
    if (c.busy) return;
    if (made) { if (u.ready) c.finish({ proof: u.way, ...(ctx.info?.kept ? { keep: true } : null) }, u.fields(true), onClose); return; }
    if (!c.on && !u.ready) return;
    setSame(false);
    if (pw.chars < M.PASSWORD_MIN) { c.fail('short'); return; }
    if (!samePasswords(pw, again)) { c.fail('mismatch'); return; }
    if (c.on) { add(); return; }
    if (sameAsProof(u, pw)) { c.clear(); pw.clear(); again.clear(); setSame(true); return; }
    c.begin({ goal: 'newpassword', proof: u.way, ...(way ? { id: way.id } : null) }, u.fields(true), add);
  };
  return (
    <Sheet title={tr('safes.cfg.password.title')} subtitle={tr('safes.cfg.stepOf', { name: ctx.name, n: made ? 2 : 1, total: 2 })} onClose={onClose}
      footer={<><Pill label={tr('files.cancel')} onClick={onClose} /><Pill primary label={tr(made ? 'safes.cfg.password.go' : 'safes.cfg.next')} disabled={c.busy || (made ? !u.ready : !((c.on || u.ready) && pw.native && pw.filled))} onClick={go} /></>}>
      {c.busy ? <Working c={c} /> : made ? <>
        <T b>{tr('safes.cfg.password.once')}</T>
        <T dim>{tr(both ? 'safes.cfg.password.onceBoth' : 'safes.cfg.password.onceWhy')}</T>
        <Proof key="finish" ways={proofs} u={u} autoFocus onSubmit={go} onCancel={onClose} />
        <Gone c={c} ways={[...start, ...ctx.all]} />
      </> : <>
        {c.on ? null : <Proof key="begin" ways={proofs} u={u} autoFocus onSubmit={go} onCancel={onClose} />}
        <T b>{tr('safes.cfg.password.new')}</T>
        <NewPassword pw={pw} again={again} placeholder={tr('safes.cfg.password.new')} onSubmit={go} onCancel={onClose} />
        {both && S.keysOf(start).length > 1 ? <Note icon="usbkey">{tr('safes.cfg.password.spare')}</Note> : null}
        <Note icon="copies">{tr('safes.cfg.password.copies')}</Note>
      </>}
      <Problem>{same ? tr('safes.cfg.password.same') : c.problem}</Problem>
      <Soon c={c} />
    </Sheet>
  );
}

// ---- the same key once more, with its PIN, and then the way that opened with a touch goes ----
export function GuidedPin({ ctx, way, onClose, onSetPin }) {
  const [start] = useState(ctx.all);
  const c = useGuided(ctx, onClose);
  const made = !!c.on && c.on.made.length > 0;
  const proofs = made ? S.finishProofs(ctx.all, c.on.goes, c.on.made) : S.beginProofs(start, 'pin');
  const key = useSafeKey(true, c.busy), u = useUnlock(proofs, { key }), e = useKeyEntry({ key, use: 'make', must: true });
  const known = ['pin', 'plain'].includes(e.need.show);      // a key without a PIN gets it first, and one that isn't here is plugged in
  const add = () => c.add({ kind: way.kind }, { pin: e.take() });
  const go = () => {
    if (c.busy) return;
    if (made) { if (u.ready) c.finish({ proof: u.way }, u.fields(true), onClose); return; }
    if (!e.ready) return;
    if (c.on) add(); else if (u.ready) c.begin({ goal: 'pin', id: way.id, proof: u.way }, u.fields(true), add);
  };
  const none = c.code === 'no-pin-set';
  return (
    <Sheet title={tr('safes.cfg.pin.title')} subtitle={tr('safes.cfg.stepOf', { name: `${wayName(way)} · ${ctx.name}`, n: made ? 2 : 1, total: 2 })} onClose={onClose}
      footer={<><Pill label={tr('files.cancel')} onClick={onClose} />{none && safeCan('keyPin') ? <Pill primary label={tr('safes.cfg.keyPin.set')} onClick={onSetPin} />
        : <Pill primary label={tr(made ? 'safes.cfg.pin.go' : 'safes.cfg.next')} disabled={c.busy || (made ? !u.ready : !(e.ready && (c.on || u.ready)))} onClick={go} />}</>}>
      {c.busy ? <Working c={c} /> : made ? <>
        <T b>{tr('safes.cfg.pin.once')}</T>
        <T dim>{tr('safes.cfg.pin.onceWhy')}</T>
        <Proof key="finish" ways={proofs} u={u} autoFocus onSubmit={go} onCancel={onClose} />
        <Gone c={c} ways={[...start, ...ctx.all]} />
      </> : <>
        <T dim>{tr('safes.cfg.pin.how')}</T>
        <SafeKey key="pin" e={e} both={way.kind === 'both'} autoFocus onSubmit={go} onCancel={onClose} plain={<Secret field={e.pin} autoFocus placeholder={tr('safes.cfg.pin.field')} onSubmit={go} onCancel={onClose} />} />
        {c.on || !known ? null : <Proof key="begin" ways={proofs} u={u} quiet onSubmit={go} onCancel={onClose} />}
        <Note icon="usbkey">{tr('safes.cfg.pin.touches')}</Note>
        <Note icon="lock">{tr('safes.cfg.pin.key')}</Note>
        <Note icon="copies">{tr('safes.cfg.pin.copies')}</Note>
      </>}
      <Problem>{c.problem}</Problem>
      <Soon c={c} />
    </Sheet>
  );
}

// ---- a change that was cut: what it had added goes ----
export function UndoChange({ ctx, onClose }) {
  const proofs = ctx.all.filter((w) => w.kind !== 'both');
  const c = useGuided(ctx, onClose), u = useUnlock(proofs, { hold: c.busy });
  const [unknown, setUnknown] = useState(false);
  const go = () => {
    if (c.busy || !u.ready) return;
    c.begin({ goal: 'both', proof: u.way }, u.fields(true), (o) => { if (o.before.length) c.undo(onClose); else setUnknown(true); });
  };
  return (
    <Sheet title={tr('safes.cfg.undo.title')} subtitle={ctx.name} onClose={onClose}
      footer={unknown ? <Pill primary label={tr('files.close')} onClick={onClose} /> : <><Pill label={tr('files.cancel')} onClick={onClose} /><Pill primary label={tr('safes.cfg.undo')} disabled={c.busy || !u.ready} onClick={go} /></>}>
      {c.busy ? <Working c={c} /> : unknown ? <Note warn>{tr('safes.cfg.undo.unknown')}</Note> : <>
        <T dim>{tr('safes.cfg.undo.why')}</T>
        <Proof ways={proofs} u={u} autoFocus onSubmit={go} onCancel={onClose} />
      </>}
      <Problem>{c.problem}</Problem>
    </Sheet>
  );
}
