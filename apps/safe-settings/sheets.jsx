// sheets.jsx — the small sheets of a safe's settings: another key, a new password, one key's own, asking for its PIN too, taking a way off and a new
// recovery key. Each request takes one confirmation, as in 0.8.10.5: `docs/SAFE-SETTINGS.md` 7.2 has why.
import { useEffect, useState } from 'react';
import { View, TextInput, usePassword, samePasswords, formatDate, formatTime, useNarrow, safes, safeCan, RecoveryReason, safeModel as M, safeSettingsModel as S, t as tr } from '@lordos/sdk';
import { Sheet, Card, Item, Note, Pill, Btn, T, Choice } from './ui.jsx';
import { useChange, wayName, plainName, Secret, NewPassword, Unlock, useUnlock, Step, Problem } from './change.jsx';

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
  const pin = usePassword();
  const c = useChange(ctx, onClose), u = useUnlock(ctx.all, { hold: c.busy });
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
// The new one is added first. The one of before goes only when the new one, typed again, has opened the safe. One that is the same as what was typed to
// confirm changes nothing: it is said, and nothing is asked
export const sameAsProof = (u, pw) => (u.way === 'password' || u.way === 'both') && samePasswords(u.pw, pw);
export function ChangePassword({ ctx, way, onClose }) {
  const [made, setMade] = useState(null);                  // the new one's id: then only the second step is left
  const [same, setSame] = useState(false);
  const pw = usePassword(), again = usePassword(), once = usePassword();
  const c = useChange(ctx, onClose), u = useUnlock(ctx.all, { hold: c.busy });
  const close = () => { c.cancel(); if (made) ctx.note(tr('safes.cfg.password.both')); onClose(); };
  const add = () => {
    if (c.busy || !u.ready) return;
    setSame(false);
    if (pw.chars < M.PASSWORD_MIN) { c.fail('short'); return; }
    if (!samePasswords(pw, again)) { c.fail('mismatch'); return; }
    if (sameAsProof(u, pw)) { c.clear(); pw.clear(); again.clear(); setSame(true); return; }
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
      <Problem>{same ? tr('safes.cfg.password.same') : c.problem}</Problem>
    </Sheet>
  );
}

// ---- one key, or one password: its name, and what is known of it ----
export const usedOn = (w) => (w.used ? tr('safes.cfg.used', { date: day(w.used) }) : '');
export const asksPin = (w) => (w.pin === undefined ? '' : tr(w.pin ? 'safes.cfg.key.asks' : 'safes.cfg.key.touch'));
export function KeySheet({ ctx, way, locked, onClose, onPin, onRemove, onKeyPin }) {
  // the same key in two ways, until the change is finished or undone: its name is of both, and neither is taken off from here
  const pair = S.sameKey(ctx.all, way), it = pair ? [pair.both, pair.alone] : [way];
  const why = pair ? 'pair' : S.whyStays(ctx.all, way.id), narrow = useNarrow(640);
  const isKey = way.kind !== 'password', named = safeCan('rename') && !locked;
  const [name, setName] = useState(plainName(way)), [error, setError] = useState('');
  const changed = named && name.trim() && name.trim() !== plainName(way);
  const save = () => {
    if (!changed) return;
    if (!it.every((w) => safes.rename(ctx.path, w.id, name.trim()))) { setError(tr('safes.err.failed')); return; }
    ctx.reread(); onClose();
  };
  const used = Math.max(...it.map((w) => w.used || 0)), since = pair ? pair.alone.added : way.added;
  const own = { password: 'safes.cfg.password.remove', key: 'safes.cfg.key.remove', both: 'safes.cfg.key.remove' }[way.kind];
  return (
    <Sheet title={wayName(way)} subtitle={tr(isKey ? 'safes.cfg.key.of' : 'safes.cfg.password.of', { name: ctx.name })} onClose={onClose}
      footer={changed ? <><Pill label={tr('files.cancel')} onClick={onClose} /><Pill primary label={tr('safes.cfg.save')} onClick={save} /></> : <Pill primary label={tr('files.close')} onClick={onClose} />}>
      <Card>
        {named ? <Item stack={narrow} title={tr('safes.cfg.name')} sub={tr('safes.cfg.name.why')}><View style={{ width: 230 }}><TextInput value={name} spellCheck={false} onChange={(v) => { setName(M.fitLabel(v)); setError(''); }} onSubmit={save} onCancel={onClose} accessibilityLabel={tr('safes.cfg.name')} /></View></Item> : null}
        <Item title={tr('safes.cfg.key.added')} sub={since ? day(since) : tr('safes.cfg.addedElsewhere')} />
        {safeCan('rename') ? <Item title={tr('safes.cfg.key.used')} sub={used ? tr('safes.cfg.key.usedHere', { date: day(used), time: formatTime(new Date(used)) }) : tr('safes.cfg.key.unused')} /> : null}
        {isKey ? <Item stack={narrow || safeCan('keyPin')} title={tr('safes.cfg.key.pin')} sub={way.pin === true ? tr('safes.cfg.key.asksWhy') : way.pin === false ? tr('safes.cfg.key.touchWhy') : tr('safes.cfg.key.pinWhy')}>
          {way.pin === true || pair ? null : <Btn label={tr('safes.cfg.key.askPin')} disabled={locked} onClick={onPin} />}
          {safeCan('keyPin') ? <Btn label={tr('safes.cfg.keyPin.open')} disabled={locked} onClick={onKeyPin} /> : null}
        </Item> : null}
        <Item stack={narrow} title={tr(own)} sub={why ? tr(pair ? 'safes.cfg.unfinishedWhy' : 'safes.cfg.key.only') : tr(isKey ? 'safes.cfg.key.removeWhy' : 'safes.cfg.password.removeWhy')} last><Btn danger label={tr('safes.cfg.remove')} disabled={locked || !!why} onClick={onRemove} /></Item>
      </Card>
      <Problem>{error}</Problem>
    </Sheet>
  );
}

// the same key once more, now with its PIN, and then the way of before goes
export function AskPin({ ctx, way, onClose }) {
  const [made, setMade] = useState(false);
  const proofs = S.pinProofs(ctx.all);
  const pin = usePassword(), once = usePassword();
  const c = useChange(ctx, onClose), u = useUnlock(proofs, { hold: c.busy });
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
  const proofs = M.proofWays(ctx.all, way.id);
  const c = useChange(ctx, onClose), u = useUnlock(proofs, { hold: c.busy });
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
// Who asks, then why. The new one is shown by the desktop's own sheet (sdk/safesheets.jsx), which doesn't close until a part of it is typed back. Where somebody may have
// the old one, that isn't enough: it opens an old copy of the file, and with what is in that copy, today's too. Then everything goes to a new safe (onRenew), where
// lord-server can; else what to do is said
export function NewRecovery({ ctx, open, onClose, onRenew }) {
  const [page, setPage] = useState(0), [why, setWhy] = useState('lost');            // page: 0 who, 1 why, 2 made, and somebody may have the old one
  const c = useChange(ctx, onClose), u = useUnlock(ctx.all, { hold: c.busy }), renews = safeCan('renew');
  const close = () => { c.cancel(); onClose(); };
  const go = () => {
    if (c.busy || (page < 2 && !u.ready)) return;
    if (!page) { c.clear(); setPage(1); return; }
    c.recovery(u.way, u.fields(true), (r) => { ctx.reread(); ctx.ask({ kind: 'recovery', path: ctx.path, code: r.recovery, left: r.left, mount: '' }); if (why === 'seen') setPage(2); else onClose(); });
  };
  // the way in is typed again: what was typed is spent
  useEffect(() => { if (c.code && page === 1) setPage(0); }, [c.code]);
  const copies = tr(renews ? 'safes.cfg.recovery.seenRenew' : 'safes.cfg.recovery.seenAlone');
  return (
    <Sheet title={tr('safes.cfg.recovery.new.title')} subtitle={ctx.name} onClose={close} footer={page === 2 ? <><Pill primary={!renews} label={tr('files.close')} onClick={onClose} />{renews && !open ? <Pill primary label={tr('safes.cfg.renew.open')} onClick={onRenew} /> : null}</>
      : <Buttons c={c} onClose={close} onGo={go} ready={u.ready} label={tr(page ? 'cloud.crypt.create' : 'safes.cfg.next')} />}>
      {c.busy ? <Working c={c} /> : page === 2 ? <>
        <Note warn icon="copies" title={tr('safes.cfg.recovery.seenTitle')}>{copies}</Note>
        {renews && open ? <T dim>{tr('safes.cfg.recovery.seenOpen')}</T> : null}
      </> : page ? <>
        <RecoveryReason value={why} onChange={setWhy} texts={{ title: tr('safes.cfg.recovery.why'), lost: tr('safes.cfg.recovery.lostIt'), lostWhat: tr('safes.cfg.recovery.lostWhat'), seen: tr('safes.cfg.recovery.seen'), seenWhat: tr(renews ? 'safes.cfg.recovery.seenWhat' : 'safes.cfg.recovery.seenWhatAlone') }} />
        <T dim>{tr('safes.ways.recoveryNote')}</T>
      </> : <>
        <T dim>{tr('safes.cfg.recovery.who')}</T>
        <Proof ways={ctx.all} u={u} autoFocus onSubmit={go} onCancel={close} />
      </>}
      <Problem>{c.problem}</Problem>
    </Sheet>
  );
}
