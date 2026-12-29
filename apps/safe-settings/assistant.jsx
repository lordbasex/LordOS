// assistant.jsx — from one way of opening a safe to another (docs/SAFE-SETTINGS.md 5): what is new is added, and only when it has opened the safe is what
// was there taken off. Every step says what opens the safe if the power goes in it. The steps are safesettingsmodel.js's (planOf, stepsOf).
import { useState } from 'react';
import { View, Text, TextInput, usePassword, samePasswords, useNarrow, useWindowPalette, safeModel as M, safeSettingsModel as S, t as tr } from '@lordos/sdk';
import { Sheet, Note, Pill, T, Link } from './ui.jsx';
import { useChange, halfway, wayName, Secret, NewPassword, useUnlock, Problem } from './change.jsx';
import { Proof, Working, NewRecovery } from './sheets.jsx';

export const stepName = (s) => (s.id === 'add' ? (s.add.key && !s.first ? wayName(s.add.key) : tr(`safes.cfg.step.add.${s.add.kind}`)) : s.id === 'remove' ? tr('safes.cfg.step.remove', { way: wayName(s.way) }) : s.id === 'finish' && !s.goes ? tr('safes.cfg.step.try') : tr(`safes.cfg.step.${s.id}`));

export function Steps({ steps, at }) {
  const p = useWindowPalette();
  return (
    <View style={{ width: 236, gap: 4 }}>
      {steps.map((s, i) => (
        <View key={i} style={{ flexDirection: 'row', alignItems: 'center', gap: 10, minHeight: 36, paddingHorizontal: 8, paddingVertical: 4, borderRadius: 10, backgroundColor: i === at ? (p.dark ? 'rgba(255,255,255,0.07)' : 'rgba(0,0,0,0.05)') : 'transparent' }}>
          <View style={{ width: 20, height: 20, borderRadius: 10, alignItems: 'center', justifyContent: 'center', backgroundColor: s.skipped ? p.btn : i < at ? '#30a14e' : i === at ? p.accent : p.btn }}>
            <Text style={{ fontSize: 11, fontWeight: 700, color: i <= at && !s.skipped ? '#fff' : p.dim }}>{s.skipped ? '–' : i < at ? '✓' : String(i + 1)}</Text>
          </View>
          <T s={12.5} b={i === at} dim={i !== at} style={{ flex: 1 }}>{stepName(s)}</T>
        </View>
      ))}
    </View>
  );
}

export function Assistant({ ctx, to, onClose }) {
  const p = useWindowPalette(), narrow = useNarrow(760);
  const [start] = useState(ctx.all), [steps] = useState(() => S.stepsOf(S.planOf(start, to)));
  const [at, setAt] = useState(0);
  const [another, setAnother] = useState(false);           // another recovery key is being made
  const [label, setLabel] = useState('');
  const pw = usePassword(), again = usePassword(), pin = usePassword();
  const step = steps[at] || { id: '' };
  const proofs = S.proofsFor(ctx.all, step, to);
  const c = useChange(ctx, onClose), u = useUnlock(proofs, { hold: c.busy });
  const began = steps.slice(0, at).some((s) => s.id === 'add' || s.id === 'remove');
  // left in the middle: what was added stays, and something of before may have gone already. The note says what opens it
  const close = () => { c.cancel(); if (began) ctx.note(halfway(start)); onClose(); };
  const next = () => { u.clear(); pw.clear(); again.clear(); pin.clear(); if (at + 1 < steps.length) setAt(at + 1); else onClose(); };
  const kind = step.add?.kind;
  const ready = step.id === 'recovery' || (u.ready && (kind !== 'password' || (pw.native && pw.filled)));
  const go = () => {
    if (c.busy || !ready) return;
    if (step.id === 'recovery') { next(); return; }
    if (step.id === 'remove') { c.remove(step.way, u.way, u.fields(true), next); return; }
    if (kind === 'password') {
      if (pw.chars < M.PASSWORD_MIN) { c.fail('short'); return; }
      if (!samePasswords(pw, again)) { c.fail('mismatch'); return; }
    }
    const fields = u.fields(true);
    if (kind === 'password') { fields.password = pw.take(); fields.repeat = again.take(); } else if (pin.native && pin.filled) fields.pin = pin.take();
    c.add({ kind, label: kind === 'key' ? label : '', proof: u.way }, fields, next);
  };
  const body = c.busy ? <Working c={c} /> : step.id === 'recovery' ? <>
    <T s={15} b>{tr('safes.cfg.recovery.have')}</T>
    <T dim>{tr('safes.cfg.recovery.haveWhy')}</T>
    <Link label={tr('safes.cfg.recovery.lost')} onClick={() => setAnother(true)} />
  </> : step.id === 'add' ? <>
    <T s={15} b>{stepName(step)}</T>
    {kind === 'password' ? <NewPassword pw={pw} again={again} placeholder={tr('safes.cfg.password.new')} autoFocus onSubmit={go} onCancel={close} /> : <>
      <T dim>{tr('safes.ways.keyNote')}</T>
      <TextInput autoFocus spellCheck={false} value={label} onChange={(v) => setLabel(M.fitLabel(v))} placeholder={tr('safes.cfg.name.hint')} onSubmit={go} onCancel={close} accessibilityLabel={tr('safes.cfg.name')} />
      <Secret field={pin} quiet placeholder={tr('safes.ways.newPin')} onSubmit={go} onCancel={close} />
    </>}
    <Proof key={at} ways={proofs} u={u} quiet={kind === 'password'} onSubmit={go} onCancel={close} />
  </> : <>
    <T s={15} b>{stepName(step)}</T>
    <T dim>{tr('safes.cfg.remove.try')}</T>
    <Proof key={at} ways={proofs} u={u} autoFocus onSubmit={go} onCancel={close} />
    <Note warn icon="copies">{tr('safes.cfg.remove.copies')}</Note>
  </>;
  return <>
    <Sheet width={780} title={tr(`safes.cfg.to.${to}`)} subtitle={tr('safes.cfg.stepOf', { name: ctx.name, n: at + 1, total: steps.length })} onClose={another ? null : close}
      footer={<><Pill label={tr('files.cancel')} onClick={close} /><Pill primary label={tr(at === steps.length - 1 ? 'safes.cfg.finish' : 'safes.cfg.next')} disabled={!ready || c.busy} onClick={go} /></>}>
      <View style={{ flexDirection: 'row', gap: 24 }}>
        {narrow || steps.length < 2 ? null : <Steps steps={steps} at={at} />}
        <View style={{ flex: 1, minWidth: 0, gap: 14, minHeight: 230 }}>
          {body}
          <Problem>{c.problem}</Problem>
          <View style={{ flex: 1 }} />
          <View style={{ paddingTop: 12, borderTopWidth: 1, borderColor: p.line }}><T s={12} dim>{tr(`safes.cfg.cut.${S.cutIn(steps, at)}`)}</T></View>
        </View>
      </View>
    </Sheet>
    {another ? <NewRecovery ctx={ctx} onRenew={null} onClose={() => setAnother(false)} /> : null}
  </>;
}
