// sheets.jsx — the small sheets of a safe's settings: another key, a new password, one key's own, asking for its PIN too, taking a way off and a new
// recovery key. Each request takes one confirmation, as in 0.8.10.5: `docs/SAFE-SETTINGS.md` 7.2 has why.
import { useState } from 'react';
import { TextInput, usePassword, samePasswords, formatDate, useNarrow, safeModel as M, safeSettingsModel as S, t as tr } from '@lordos/sdk';
import { Sheet, Card, Item, Note, Pill, Btn, T, Choice } from './ui.jsx';
import { useChange, wayName, Secret, NewPassword, Unlock, useUnlock, Step, Problem } from './change.jsx';

export const day = (ms) => formatDate(new Date(ms), 'numeric');
export const addedOn = (w) => (w.added ? tr('safes.cfg.added', { date: day(w.added) }) : tr('safes.cfg.addedElsewhere'));
// "to confirm, open it with": any of these ways
export const Proof = ({ ways, u, ...props }) => <><T b>{tr('safes.ways.proof')}</T><Unlock ways={ways} u={u} {...props} /></>;
export const Working = ({ c }) => <Step step={c.step} idle={tr('safes.cfg.working')} />;

function Buttons({ c, onClose, onGo, label, ready, danger }) {
  return <><Pill label={tr('files.cancel')} onClick={onClose} /><Pill primary danger={danger} label={label} disabled={!ready || c.busy} onClick={onGo} /></>;
}

// ---- another key, beside what opens it today ----
export function AddKey({ ctx, onClose }) {
  const [label, setLabel] = useState('');
  const pin = usePassword(), u = useUnlock(ctx.all);
  const c = useChange(ctx, onClose);
  const close = () => { c.cancel(); onClose(); };
  const go = () => {
    if (c.busy || !u.ready) return;
    const fields = u.fields(true);
    if (pin.native && pin.filled) fields.pin = pin.take();
    c.add({ kind: 'key', label, proof: u.way }, fields, onClose);
  };
  return (
    <Sheet title={tr('safes.cfg.addKey.title')} subtitle={ctx.name} onClose={close} footer={<Buttons c={c} onClose={close} onGo={go} ready={u.ready} label={tr('safes.cfg.addKey.go')} />}>
      {c.busy ? <Working c={c} /> : <>
        <T dim>{tr('safes.ways.keyNote')}</T>
        <TextInput autoFocus spellCheck={false} value={label} onChange={(v) => setLabel(M.fitLabel(v))} placeholder={tr('safes.cfg.name.hint')} onSubmit={go} onCancel={close} accessibilityLabel={tr('safes.cfg.name')} />
        <Secret field={pin} quiet placeholder={tr('safes.ways.newPin')} onSubmit={go} onCancel={close} />
        <Proof ways={ctx.all} u={u} onSubmit={go} onCancel={close} />
      </>}
      <Problem>{c.problem}</Problem>
    </Sheet>
  );
}

// ---- a first password, or a first key: what for? ----
export function WhatFor({ ctx, kind, modes, onClose, onPick }) {
  const now = S.modeOf(ctx.all).mode;
  const list = modes.filter((m) => m !== now);
  const [to, setTo] = useState('either');
  return (
    <Sheet title={tr(kind === 'key' ? 'safes.cfg.addKey.title' : 'safes.cfg.addPassword.title')} subtitle={ctx.name} onClose={onClose}
      footer={<><Pill label={tr('files.cancel')} onClick={onClose} /><Pill primary label={tr('safes.cfg.next')} onClick={() => onPick(to)} /></>}>
      <Card title={tr('safes.cfg.after')}>
        {list.map((m, i) => <Choice key={m} on={to === m} title={tr(`safes.cfg.mode.${m}`)} sub={tr(`safes.cfg.mode.${m}.what`)} last={i === list.length - 1} onClick={() => setTo(m)} />)}
      </Card>
    </Sheet>
  );
}

// ---- another password in the place of the one there is ----
// The new one is added first. The one of before goes only when the new one, typed again, has opened the safe
export function ChangePassword({ ctx, way, onClose }) {
  const [made, setMade] = useState(null);                  // the new one's id: then only the second step is left
  const pw = usePassword(), again = usePassword(), once = usePassword(), u = useUnlock(ctx.all);
  const c = useChange(ctx, onClose);
  const close = () => { c.cancel(); if (made) ctx.note(tr('safes.cfg.password.both')); onClose(); };
  const add = () => {
    if (c.busy || !u.ready) return;
    if (pw.chars < M.PASSWORD_MIN) { c.fail('short'); return; }
    if (!samePasswords(pw, again)) { c.fail('mismatch'); return; }
    const before = ctx.all, fields = { ...u.fields(true), password: pw.take(), repeat: again.take() };
    c.add({ kind: 'password', label: way.label, proof: u.way }, fields, (now) => setMade(S.added(before, now)[0]?.id ?? true));
  };
  const finish = () => {
    if (c.busy || !once.filled) return;
    c.remove(way, 'password', { proofPassword: once.take() }, onClose);
  };
  return (
    <Sheet title={tr('safes.cfg.password.title')} subtitle={tr('safes.cfg.stepOf', { name: ctx.name, n: made ? 2 : 1, total: 2 })} onClose={close}
      footer={<Buttons c={c} onClose={close} onGo={made ? finish : add} ready={made ? once.native && once.filled : u.ready && pw.native && pw.filled} label={tr(made ? 'safes.cfg.password.go' : 'safes.cfg.next')} />}>
      {c.busy ? <Working c={c} /> : made ? <>
        <T b>{tr('safes.cfg.password.once')}</T>
        <T dim>{tr('safes.cfg.password.onceWhy')}</T>
        <Secret key="once" field={once} autoFocus placeholder={tr('safes.cfg.password.new')} onSubmit={finish} onCancel={close} />
        {ctx.info?.kept ? <Note warn icon="key">{tr('safes.cfg.password.kept')}</Note> : null}
      </> : <>
        <Proof ways={ctx.all} u={u} autoFocus onSubmit={add} onCancel={close} />
        <T b>{tr('safes.cfg.password.new')}</T>
        <NewPassword pw={pw} again={again} placeholder={tr('safes.cfg.password.new')} onSubmit={add} onCancel={close} />
        <Note icon="copies">{tr('safes.cfg.password.copies')}</Note>
      </>}
      <Problem>{c.problem}</Problem>
    </Sheet>
  );
}

// ---- one key ----
export function KeySheet({ ctx, way, locked, onClose, onPin, onRemove }) {
  const why = S.whyStays(ctx.all, way.id), narrow = useNarrow(640);
  return (
    <Sheet title={wayName(way)} subtitle={tr('safes.cfg.key.of', { name: ctx.name })} onClose={onClose} footer={<Pill primary label={tr('files.close')} onClick={onClose} />}>
      <Card>
        <Item title={tr('safes.cfg.key.added')} sub={way.added ? day(way.added) : tr('safes.cfg.addedElsewhere')} />
        <Item stack={narrow} title={tr('safes.cfg.key.pin')} sub={tr('safes.cfg.key.pinWhy')}><Btn label={tr('safes.cfg.key.askPin')} disabled={locked} onClick={onPin} /></Item>
        <Item stack={narrow} title={tr('safes.cfg.key.remove')} sub={why ? tr('safes.cfg.key.only') : tr('safes.cfg.key.removeWhy')} last><Btn danger label={tr('safes.cfg.remove')} disabled={locked || !!why} onClick={onRemove} /></Item>
      </Card>
    </Sheet>
  );
}

// the same key once more, now with its PIN, and then the way of before goes
export function AskPin({ ctx, way, onClose }) {
  const [made, setMade] = useState(false);
  const proofs = S.pinProofs(ctx.all);
  const pin = usePassword(), once = usePassword(), u = useUnlock(proofs);
  const c = useChange(ctx, onClose);
  const close = () => { c.cancel(); if (made) ctx.note(tr('safes.cfg.pin.both')); onClose(); };
  const add = () => { if (!c.busy && u.ready && pin.filled) c.add({ kind: 'key', label: way.label, proof: u.way }, { ...u.fields(true), pin: pin.take() }, () => setMade(true)); };
  const finish = () => { if (!c.busy && once.filled) c.remove(way, 'key', { proofPin: once.take() }, onClose); };
  return (
    <Sheet title={tr('safes.cfg.pin.title')} subtitle={tr('safes.cfg.stepOf', { name: `${wayName(way)} · ${ctx.name}`, n: made ? 2 : 1, total: 2 })} onClose={close}
      footer={<Buttons c={c} onClose={close} onGo={made ? finish : add} ready={made ? once.native && once.filled : u.ready && pin.native && pin.filled} label={tr(made ? 'safes.cfg.pin.go' : 'safes.cfg.next')} />}>
      {c.busy ? <Working c={c} /> : made ? <>
        <T b>{tr('safes.cfg.pin.once')}</T>
        <T dim>{tr('safes.cfg.pin.onceWhy')}</T>
        <Secret key="once" field={once} autoFocus placeholder={tr('safes.cfg.pin.field')} onSubmit={finish} onCancel={close} />
      </> : <>
        <T dim>{tr('safes.cfg.pin.how')}</T>
        <Secret key="pin" field={pin} autoFocus placeholder={tr('safes.cfg.pin.field')} onSubmit={add} onCancel={close} />
        <Proof ways={proofs} u={u} quiet onSubmit={add} onCancel={close} />
        <Note icon="usbkey">{tr('safes.cfg.pin.key')}</Note>
        <Note icon="copies">{tr('safes.cfg.pin.copies')}</Note>
      </>}
      <Problem>{c.problem}</Problem>
    </Sheet>
  );
}

// ---- a way taken off ----
export function RemoveWay({ ctx, way, onClose }) {
  const proofs = M.proofWays(ctx.all, way.id), u = useUnlock(proofs);
  const c = useChange(ctx, onClose);
  const close = () => { c.cancel(); onClose(); };
  const go = () => { if (!c.busy && u.ready) c.remove(way, u.way, u.fields(true), onClose); };
  return (
    <Sheet title={tr('safes.ways.removeTitle', { way: wayName(way) })} subtitle={ctx.name} onClose={close} footer={<Buttons c={c} danger onClose={close} onGo={go} ready={u.ready} label={tr('passwords.set.remove')} />}>
      {c.busy ? <Working c={c} /> : <>
        <Note warn icon="copies">{tr('safes.ways.oldCopies')}</Note>
        <Proof ways={proofs} u={u} autoFocus onSubmit={go} onCancel={close} />
      </>}
      <Problem>{c.problem}</Problem>
    </Sheet>
  );
}

// ---- another recovery key ----
// The new one is shown by the desktop's own sheet (sdk/safesheets.jsx), which doesn't close until a part of it is typed back
export function NewRecovery({ ctx, onClose }) {
  const u = useUnlock(ctx.all), c = useChange(ctx, onClose);
  const close = () => { c.cancel(); onClose(); };
  const go = () => { if (!c.busy && u.ready) c.recovery(u.way, u.fields(true), (r) => { ctx.ask({ kind: 'recovery', path: ctx.path, code: r.recovery, left: r.left, mount: '' }); onClose(); }); };
  return (
    <Sheet title={tr('safes.ways.newRecovery')} subtitle={ctx.name} onClose={close} footer={<Buttons c={c} onClose={close} onGo={go} ready={u.ready} label={tr('cloud.crypt.create')} />}>
      {c.busy ? <Working c={c} /> : <>
        <T dim>{tr('safes.ways.recoveryNote')}</T>
        <Proof ways={ctx.all} u={u} autoFocus onSubmit={go} onCancel={close} />
        <Note icon="copies">{tr('safes.ways.oldCopies')}</Note>
      </>}
      <Problem>{c.problem}</Problem>
    </Sheet>
  );
}
