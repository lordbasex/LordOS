// protect.jsx — how the backups of a job are opened: without a password, or with one, for each of its destinations. The
// passphrase is typed into secret fields when it can be (PasswordField, docs/TEXT-INPUT-SECRET.md): then it never is in
// JavaScript, and lord.backup.unlockSecret reads it natively. The whole sheet is the person's own: an agent never sees it,
// not in a window that was lent either (docs/BACKUP-JOBS.md section 10).
import { View, Button, Checkbox, DenyView, PasswordField, usePassword, samePasswords, LockGlyph, useTheme, backup, t as tr } from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import { jobOf, statusOf, needsSetup, asksPlain, putDest } from './model.js';
import * as K from './keysmodel.js';
import { modeLine } from './keys.jsx';
import { Row, Label, Caption, LinkButton, Note, Box, Sheet, BigButton, Problem, Working, apart, errText, thrown, jobName, destName } from './parts.jsx';

export const PASS_MIN = 8;
// why two fields don't make a new passphrase, or ''
export const passProblem = (a, b) => (a.chars < PASS_MIN ? tr('backup.pass.short') : !samePasswords(a, b) ? tr('backup.pass.mismatch') : '');
// → '' or what is wrong. at: the destination (or { all: true }); b: the field that repeats a new one
export function sendPass(a, b, at) {
  try {
    if (a.native) return backup.unlockSecret(a.take(), b ? b.take() : 0, !!b, at) === false ? tr('backup.pass.mismatch') : '';
    backup.unlock(a.text, !!b, at);
    return '';
  } catch (e) { return thrown(e); }
}
export function NewPass({ a, b, onSubmit }) {
  return (
    <View style={{ gap: 8 }}>
      <PasswordField field={a} placeholder={tr('backup.pass.new')} />
      <PasswordField field={b} placeholder={tr('backup.pass.again')} onSubmit={onSubmit} />
      <Note tone="warn">{tr('backup.pass.warn')}</Note>
    </View>
  );
}

// one that is opened with a key set (keys.jsx): backups are made without asking for anything
function KeyedPlace({ job, c, st, vols, home, onSheet }) {
  const th = useTheme(), d = statusOf(st, job.id, c.id), s = K.setOf(st, c, d);
  return (
    <Row style={{ paddingHorizontal: 14, paddingVertical: 11, gap: 12 }}>
      <LockGlyph size={18} open={K.isOpen(s)} color={th.mode === 'dark' ? '#d3b8f8' : '#8a5cc7'} />
      <View style={{ flex: 1, minWidth: 0, gap: 1 }}>
        <Label weight={600} one>{destName(c.path, vols, home)}</Label>
        <Label dim size={12}>{s ? tr('backup.keys.line', { how: modeLine(s.mode) }) : tr('backup.checking')}</Label>
      </View>
      <Button final={false} label={tr('backup.keys.change')} disabled={!s} onClick={() => onSheet({ kind: 'keys', set: s.id, job: job.id, dest: c.id })} />
    </Row>
  );
}

function Place({ job, c, st, vols, home, open, onOpen, others, onSheet }) {
  const th = useTheme();
  const d = statusOf(st, job.id, c.id), at = { job: job.id, dest: c.id };
  const a = usePassword(), b = usePassword();
  const [err, setErr] = useState('');
  const [all, setAll] = useState(others);
  const asked = useRef(false);
  const u = d?.unlock, busy = d?.state === 'unlocking', setup = needsSetup(c, d), locked = !!d?.locked && !setup;
  useEffect(() => { if (u?.done && u.ok) { a.clear(); b.clear(); asked.current = false; } }, [u?.done, u?.ok]);
  const act = (fn) => { setErr(''); try { fn(); } catch (e) { setErr(thrown(e)); } };
  const turnOn = () => {
    const bad = passProblem(a, b);
    if (bad) { setErr(bad); return; }
    act(() => {
      if (!c.encrypt) backup.configure(putDest(backup.config({ jobs: true }), job.id, c.id, { encrypt: true }));
      asked.current = true;
      setErr(sendPass(a, b, at));
    });
  };
  const leave = () => act(() => { a.clear(); b.clear(); backup.configure(putDest(backup.config({ jobs: true }), job.id, c.id, { encrypt: false })); });
  const unlock = () => { asked.current = true; setErr(sendPass(a, null, others && all ? { all: true } : at)); };
  const has = d && !d.encrypted && !c.encrypt && d.count > 0;
  const text = !d || c.pending ? 'checking' : d.unreadable ? 'unreadable' : d.checking && !d.encrypted ? 'checking' : asksPlain(c, d) ? 'plainAsked' : setup ? 'setup' : locked ? 'locked' : d.encrypted ? 'on'
    : d.available === false ? 'away' : has ? 'hasPlain' : 'off';
  const shown = open && ['setup', 'locked', 'off'].includes(text);
  const wrong = err || (asked.current && u && u.done && !u.ok && u.error !== 'backup.notEncrypted' ? errText(u.error) : '');
  return (
    <View style={{ paddingHorizontal: 14, paddingVertical: 11, gap: 10 }}>
      <Row style={{ gap: 12 }}>
        <LockGlyph size={18} open={['off', 'hasPlain', 'plainAsked'].includes(text)} color={text === 'on' || text === 'locked' ? (th.mode === 'dark' ? '#d3b8f8' : '#8a5cc7') : th.textDim} />
        <View style={{ flex: 1, minWidth: 0, gap: 1 }}>
          <Label weight={600} one>{destName(c.path, vols, home)}</Label>
          <Label dim size={12}>{text === 'unreadable' ? errText('backup.encUnreadable') : tr(`backup.protect.at.${text}`)}</Label>
        </View>
        {text === 'plainAsked' ? <Button final label={tr('backup.protect.dont')} onClick={leave} /> : text === 'on' ? <Button final label={tr('backup.protect.lock')} onClick={() => act(() => backup.lock(at))} />
          : !shown && ['setup', 'locked', 'off'].includes(text) ? <Button final={false} label={tr(text === 'locked' ? 'backup.card.unlock' : text === 'setup' ? 'backup.card.passphrase' : 'backup.protect.encrypt')} onClick={onOpen} /> : null}
      </Row>
      {shown && text === 'locked' ? (
        <View style={{ gap: 8 }}>
          <Row style={{ gap: 8 }}>
            <PasswordField field={a} placeholder={tr('backup.pass.ask')} style={{ flex: 1 }} onSubmit={unlock} />
            <Button primary final label={tr('backup.protect.unlock')} disabled={busy} onClick={unlock} />
          </Row>
          {others ? <Checkbox checked={all} onChange={setAll} label={tr('backup.protect.tryAll')} /> : null}
        </View>
      ) : null}
      {shown && text !== 'locked' ? (
        <View style={{ gap: 8 }}>
          <NewPass a={a} b={b} onSubmit={turnOn} />
          <Row style={{ justifyContent: 'flex-end', gap: 8 }}>
            {c.encrypt && !d?.encrypted ? <Button final label={tr('backup.protect.dont')} onClick={leave} /> : null}
            <Button primary final label={tr('backup.protect.turnOn')} disabled={busy} onClick={turnOn} />
          </Row>
        </View>
      ) : null}
      {onSheet && ['on', 'locked', 'hasPlain'].includes(text) && !shown ? <Row><LinkButton label={tr('backup.keys.card.better')} onClick={() => onSheet({ kind: 'move', job: job.id, dest: c.id })} /></Row> : null}
      {busy ? <Working>{tr('backup.pass.working')}</Working> : wrong ? <Problem>{wrong}</Problem> : null}
    </View>
  );
}

export function ProtectSheet({ st, cfg, vols, home, area, job: id, dest, onSheet, onDone }) {
  const job = jobOf(cfg, id);
  const lockedAll = (cfg?.jobs || []).flatMap((j) => j.dests.map((c) => ({ c, d: statusOf(st, j.id, c.id) }))).filter(({ c, d }) => d?.locked && !needsSetup(c, d));
  const first = job?.dests.find((c) => { const d = statusOf(st, id, c.id); return d?.locked || needsSetup(c, d); });
  const [open, setOpen] = useState(dest || first?.id || '');
  if (!job) return null;
  return (
    <DenyView handsDeny="never" handsSurface="backup-pass" style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, zIndex: 60 }}>
      <Sheet area={area} width={640} title={tr('backup.protect.sheet', { name: apart(jobName(job)) })} sub={tr('backup.protect.sheetSub')} onCancel={onDone}
        foot={<BigButton primary final={false} label={tr('backup.protect.done')} onClick={onDone} />}>
        <View style={{ gap: 7 }}>
          <Caption>{tr('backup.protect.where')}</Caption>
          <Box>{job.dests.map((c) => K.hasKeys(c, statusOf(st, id, c.id)) ? <KeyedPlace key={c.id} job={job} c={c} st={st} vols={vols} home={home} onSheet={onSheet} /> : <Place onSheet={backup.keys.available() ? onSheet : null} key={c.id} job={job} c={c} st={st} vols={vols} home={home} open={open === c.id} onOpen={() => setOpen(c.id)} others={lockedAll.length > 1} />)}</Box>
        </View>
        {job.dests.some((c) => !K.hasKeys(c, statusOf(st, id, c.id))) ? <Note>{tr('backup.protect.names')}</Note> : null}
      </Sheet>
    </DenyView>
  );
}
