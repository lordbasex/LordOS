// checks.jsx — what only looks, and what goes with a safe without changing how it opens (docs/SAFE-SETTINGS.md 6 to 9): trying the recovery key, keeping the password in
// Passwords, looking at the safe's own file, everything into a new safe, and the PIN of the security key itself. Each is shown only where this lord-server has its call.
import { useEffect, useState } from 'react';
import { View, TextInput, ProgressBar, usePassword, samePasswords, safes, fs, formatBytes, getApp, Checkbox, safeModel as M, safeSettingsModel as S, t as tr } from '@lordos/sdk';
import { Sheet, Card, Item, Choice, Note, Pill, T } from './ui.jsx';
import { useChange, Secret, NewPassword, useUnlock, Problem, Waiting } from './change.jsx';
import { Proof, Working } from './sheets.jsx';

const RECOVERY = 'XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX';
const Two = ({ onClose, onGo, label, ready }) => <><Pill label={tr('files.cancel')} onClick={onClose} /><Pill primary label={label} disabled={!ready} onClick={onGo} /></>;
const Done = ({ onClose }) => <Pill primary label={tr('files.close')} onClick={onClose} />;

// ---- does the recovery key on the paper open it? ----
export function CheckRecovery({ ctx, onClose }) {
  const rec = usePassword(), c = useChange(ctx, onClose);
  const [ok, setOk] = useState(false);
  const go = () => { if (!c.busy && rec.filled) c.run((step) => safes.tryWay(ctx.path, { way: 'recovery' }, { recovery: rec.take() }, step), () => { setOk(true); ctx.reread(); }); };
  return (
    <Sheet title={tr('safes.cfg.check.title')} subtitle={ctx.name} onClose={onClose} footer={ok ? <Done onClose={onClose} /> : <Two onClose={onClose} onGo={go} ready={!c.busy && rec.native && rec.filled} label={tr('safes.cfg.check.go')} />}>
      {c.busy ? <Working c={c} /> : ok ? <Note icon="care" title={tr('safes.cfg.check.ok')}>{tr('safes.cfg.check.okWhy', { name: ctx.name })}</Note> : <>
        <T dim>{tr('safes.cfg.check.how')}</T>
        <Secret field={rec} autoFocus placeholder={RECOVERY} onSubmit={go} onCancel={onClose} />
      </>}
      <Problem>{c.problem}</Problem>
    </Sheet>
  );
}

// ---- its password, kept in Passwords ----
export function Keep({ ctx, onClose }) {
  const both = S.modeOf(ctx.all).mode === 'both';
  const ways = ctx.all.filter((w) => w.kind === (both ? 'both' : 'password')), u = useUnlock(ways), c = useChange(ctx, onClose);
  const go = () => { if (!c.busy && u.ready) c.run((step) => safes.keep(ctx.path, { way: u.way }, u.fields(false), step), () => { ctx.reread(); onClose(); }); };
  return (
    <Sheet title={tr('safes.cfg.keep')} subtitle={ctx.name} onClose={onClose} footer={<Two onClose={onClose} onGo={go} ready={!c.busy && u.ready} label={tr('safes.cfg.keep.go')} />}>
      {c.busy ? <Working c={c} /> : <>
        <T dim>{tr('safes.cfg.keep.how')}</T>
        <Proof ways={ways} u={u} autoFocus onSubmit={go} onCancel={onClose} />
        {both ? <Note warn icon="key">{tr('safes.cfg.keep.both')}</Note> : null}
      </>}
      <Problem>{c.problem}</Problem>
    </Sheet>
  );
}

// ---- its own file, looked at without writing anything in it ----
export function CheckSafe({ ctx, onClose }) {
  const u = useUnlock(ctx.all), c = useChange(ctx, onClose);
  const [out, setOut] = useState(null);
  const go = () => { if (!c.busy && u.ready) c.run((step) => safes.check(ctx.path, { way: u.way }, u.fields(false), step), (r) => { setOut(r); ctx.reread(); }); };
  return (
    <Sheet title={tr('safes.cfg.look.title')} subtitle={ctx.name} onClose={onClose} footer={out ? <Done onClose={onClose} /> : <Two onClose={onClose} onGo={go} ready={!c.busy && u.ready} label={tr('safes.cfg.look.go')} />}>
      {c.busy ? <Working c={c} /> : out ? <>
        <Note warn={!out.ok} icon="care" title={tr(out.ok ? 'safes.cfg.look.ok' : 'safes.cfg.look.bad')}>{tr(out.ok ? 'safes.cfg.look.okWhy' : 'safes.cfg.look.badWhy')}</Note>
        {out.header === 'one' ? <Note warn icon="copies">{tr('safes.cfg.look.one')}</Note> : null}
      </> : <>
        <T dim>{tr('safes.cfg.look.how')}</T>
        <Proof ways={ctx.all} u={u} autoFocus onSubmit={go} onCancel={onClose} />
      </>}
      <Problem>{c.problem}</Problem>
    </Sheet>
  );
}

// ---- everything into a new safe, with an inner key of its own: what an old copy and an old password open stays behind ----
export function Renew({ ctx, onClose, onMade }) {
  const u = useUnlock(ctx.all), c = useChange(ctx, onClose);
  const [name, setName] = useState(() => { const dir = fs.parent(ctx.path); let taken = []; try { taken = lord.fs.list(dir).map((e) => e.name); } catch (e) { taken = []; } return M.freeSafeName(ctx.name, taken); });
  const [mode, setMode] = useState(() => (S.modeOf(ctx.all).mode === 'either' ? 'password' : S.modeOf(ctx.all).mode));
  const [keep, setKeep] = useState(false), [page, setPage] = useState(0), [at, setAt] = useState(null), [out, setOut] = useState(null);
  const pw = usePassword(), again = usePassword(), pin = usePassword();
  const word = mode !== 'key', key = mode !== 'password';
  const go = () => {
    if (c.busy) return;
    if (!page) {
      if (M.nameProblem(name)) { c.fail('place'); return; }
      if (word && pw.chars < M.PASSWORD_MIN) { c.fail('short'); return; }
      if (word && !samePasswords(pw, again)) { c.fail('mismatch'); return; }
      c.clear(); setPage(1);
      return;
    }
    if (!u.ready) return;
    const to = M.safeFile(fs.parent(ctx.path), name.trim()), fields = u.fields(false);
    if (word) { fields.newPassword = pw.take(); fields.repeat = again.take(); }
    if (key && pin.native && pin.filled) fields.newPin = pin.take();
    setAt(null);
    // (a new one must not open with what the old one did: the password typed for the new one goes with the fields, and lord-vault has the two)
    c.run((step) => safes.renew(ctx.path, { way: u.way, to, password: mode === 'password', key: mode === 'key', both: mode === 'both', keep: word && keep }, fields, (what, data) => { if (what === 'progress') setAt(data); else step(what); }),
      (r) => { setOut(r); onMade?.(r.path); ctx.ask({ kind: 'recovery', path: r.path, code: r.recovery, left: '', mount: '' }); }, { late: (r) => ctx.owe(r.path, r.recovery), bad: () => setPage(0) });
  };
  const part = at?.total > 0 ? Math.min(1, at.done / at.total) : null;
  return (
    <Sheet title={tr('safes.cfg.renew.title')} subtitle={ctx.name} onClose={onClose} footer={out ? <Done onClose={onClose} />
      : <Two onClose={onClose} onGo={go} ready={!c.busy && (page ? u.ready : name.trim() && (!word || (pw.native && pw.filled)))} label={tr(page ? 'safes.cfg.renew.go' : 'safes.cfg.next')} />}>
      {c.busy ? at ? <View accessibilityRole="progressbar" style={{ gap: 6 }}><ProgressBar value={part} /><T dim>{tr(at.part === 'compare' ? 'safes.smaller.comparing' : 'safes.smaller.copying', { done: formatBytes(at.done), total: formatBytes(at.total) })}</T></View> : <Working c={c} />
        : out ? <Note icon="care" title={tr('safes.cfg.renew.done', { name: M.safeName(out.path) })}>{tr('safes.cfg.renew.keep', { name: ctx.name })}</Note>
          : page ? <>
            <T dim>{tr('safes.cfg.renew.prove')}</T>
            <Proof ways={ctx.all} u={u} autoFocus onSubmit={go} onCancel={onClose} />
            {key ? <Note icon="usbkey">{tr('safes.ways.keyNote')}</Note> : null}
          </> : <>
            <T dim>{tr('safes.cfg.renew.how')}</T>
            <TextInput autoFocus spellCheck={false} value={name} onChange={(v) => { setName(v); c.clear(); }} onSubmit={go} onCancel={onClose} accessibilityLabel={tr('safes.cfg.name')} />
            <Card title={tr('safes.cfg.renew.needs')}>
              {['password', 'key', 'both'].map((m, i) => <Choice key={m} on={mode === m} title={tr(`safes.cfg.mode.${m}`)} sub={tr(`safes.cfg.mode.${m}.what`)} last={i === 2} onClick={() => { setMode(m); c.clear(); }} />)}
            </Card>
            {word ? <><T b>{tr('safes.cfg.password.new')}</T><NewPassword pw={pw} again={again} placeholder={tr('safes.cfg.password.new')} onSubmit={go} onCancel={onClose} /></> : null}
            {key ? <Secret field={pin} quiet placeholder={tr('safes.cfg.pin.if')} onSubmit={go} onCancel={onClose} /> : null}
            {word && getApp('passwords') ? <Checkbox checked={keep} onChange={setKeep} label={tr('safes.new.keep')} /> : null}
          </>}
      <Problem>{c.problem}</Problem>
    </Sheet>
  );
}

// ---- the PIN of the security key itself: the same in every site and program ----
export function KeyPin({ ctx, onClose }) {
  const c = useChange(ctx, onClose);
  const [st, setSt] = useState(null), [ok, setOk] = useState(false);
  const old = usePassword(), pin = usePassword(), again = usePassword();
  const look = () => c.run((step) => safes.keyState(step), setSt);
  useEffect(() => { look(); }, []);
  const ready = !!st && pin.native && pin.filled && again.filled && (!st.pin || old.filled);
  const go = () => {
    if (c.busy || !ready) return;
    if (pin.chars < st.min) { c.fail('pin-short'); return; }
    if (!samePasswords(pin, again)) { c.fail('pins-differ'); return; }
    c.run((step) => safes.keyPin({ ...(st.pin ? { pin: old.take() } : null), newPin: pin.take(), repeat: again.take() }, step), () => { setOk(true); ctx.reread(); }, { bad: () => look() });
  };
  const wrong = c.code === 'pins-differ' ? tr('safes.cfg.keyPin.differ') : c.problem;
  return (
    <Sheet title={tr('safes.cfg.keyPin.title')} subtitle={tr('safes.cfg.keyPin.sub')} onClose={onClose}
      footer={ok ? <Done onClose={onClose} /> : st ? <Two onClose={onClose} onGo={go} ready={!c.busy && ready} label={tr(st.pin ? 'safes.cfg.password.go' : 'safes.cfg.keyPin.go')} /> : <Two onClose={onClose} onGo={look} ready={!c.busy} label={tr('remotedesk.tryAgain')} />}>
      {ok ? <Note icon="care" title={tr('safes.cfg.keyPin.ok')}>{tr('safes.cfg.keyPin.okWhy')}</Note> : <>
        <Note warn icon="usbkey">{tr('safes.cfg.keyPin.every')}</Note>
        {c.busy ? <Working c={c} /> : !st ? wrong ? null : <Waiting /> : <>
          <T dim>{tr(st.pin ? 'safes.cfg.keyPin.has' : 'safes.cfg.keyPin.none')}{st.pin && st.tries ? ` ${tr('safes.pinLeft', { n: st.tries })}` : ''}</T>
          {st.pin ? <Secret key="old" field={old} autoFocus placeholder={tr('safes.cfg.keyPin.old')} onSubmit={go} onCancel={onClose} /> : null}
          <Secret key="new" field={pin} quiet={st.pin} autoFocus={!st.pin} placeholder={tr('safes.cfg.keyPin.new')} onSubmit={go} onCancel={onClose} />
          <Secret key="again" field={again} quiet placeholder={tr('safes.cfg.keyPin.again')} onSubmit={go} onCancel={onClose} />
          <T s={12} dim>{tr('safes.cfg.keyPin.forget')}</T>
        </>}
      </>}
      <Problem>{wrong}</Problem>
    </Sheet>
  );
}
