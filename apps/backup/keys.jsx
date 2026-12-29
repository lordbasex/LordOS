// keys.jsx — how encrypted backups are opened: a password, a security key, both together, and the recovery key (docs/BACKUP-KEYS.md). A new set is made, opened,
// changed or taken from a disk here, and nowhere else. lord-server tells each step (backup.keys.op); what is typed are secret fields, whose handles are all that
// is here, and what opens the backups never is. Every sheet is the person's own at this computer: an agent never sees it (handsDeny), nor a remote viewer.
import { View, Button, DenyView, LockGlyph, SecurityKey, RecoveryKeyView, Segmented, useSecurityKey, useKeyEntry, usePassword, samePasswords, securityKeyModel, safeParts, safes, watchKeys, useTheme, Spinner, Text, backup, formatBytes, formatDate, t as tr } from '@lordos/sdk';
import { useEffect, useMemo, useRef, useState } from 'react';
import { jobOf, statusOf, totalOf, relOf } from './model.js';
import * as K from './keysmodel.js';
import { Row, Label, Caption, Note, Box, Item, LinkButton, Card, Columns, Sheet, BigButton, Problem, Working, apart, thrown, errText, jobName, destName } from './parts.jsx';
import { useSizes, totalText } from './tree.jsx';

const x = (k, v) => tr(`backup.keys.${k}`, v);
const { Secret, Strength, KeyGlyph } = safeParts;
const PASS_MIN = 8;
export const keyErr = (code) => { const c = K.codeOf(code); return c === 'replaced' ? x('replaced.body') : c === 'unread' ? errText('backup.keysUnread') : c ? x(`err.${c}`) : ''; };
const day = (sec) => (sec > 0 ? formatDate(new Date(sec * 1000), 'short') : '');
export const modeLine = (mode) => x(`mode.${mode}.line`);

// ---- a question to lord-server, and what it says of it ----
export function useKeyOp(st) {
  const [id, setId] = useState(0);
  const [, again] = useState(0);
  const op = id ? backup.keys.op() : null;                       // (read at each status, which is what brings this here)
  const step = id ? K.opStep(op, id) : 'none';
  const now = useRef({});
  now.current = { id, step };
  // a new recovery key isn't told while somebody watches from afar or an agent is at work, and nothing says when that ends
  const hidden = !!op?.hidden;
  useEffect(() => { if (!hidden) return undefined; const t = setInterval(() => again((n) => n + 1), 700); return () => clearInterval(t); }, [hidden]);
  // the sheet goes: what was asked goes with it, unless it is being saved
  useEffect(() => () => { const { id: i, step: s } = now.current; if (i && !['done', 'error', 'saving'].includes(s)) try { backup.keys.cancel(i); } catch (e) { /* it ended */ } }, []);
  return {
    op, step, busy: K.opBusy(step), code: step === 'error' ? op.code : '',
    ask: (q, fields) => { const n = backup.keys.ask(q, fields); setId(n); return n; },
    noted: () => { backup.keys.noted(id); again((n) => n + 1); },
    stop: () => { try { if (id) backup.keys.cancel(id); } catch (e) { /* it ended */ } setId(0); },
  };
}

// what the security key has to do now
function Waiting({ op, step }) {
  const th = useTheme();
  const [title, line] = step === 'insert' ? [x('wait.insert'), x('wait.insertWhy')] : step === 'touch' ? [x('wait.touch'), op.left > 0 ? tr('backup.keys.wait.left', { count: op.left, plural: op.left }) : x('wait.touchWhy')]
    : [x(step === 'saving' ? 'wait.saving' : 'wait.work'), x('wait.workWhy')];
  const key = step === 'insert' || step === 'touch';
  return (
    <View accessibilityRole="status" style={{ alignItems: 'center', gap: 12, paddingVertical: 26 }}>
      {key ? <KeyGlyph size={40} color={step === 'touch' ? '#30d158' : th.accent} /> : <Spinner size={32} />}
      <Text style={{ fontSize: 16, fontWeight: 600, color: th.text, textAlign: 'center' }}>{title}</Text>
      <Text style={{ fontSize: 13, lineHeight: 1.4, color: th.textDim, textAlign: 'center' }}>{line}</Text>
    </View>
  );
}

// ---- what is typed ----
function NewPassword({ a, b, onSubmit, autoFocus }) {
  return (
    <View style={{ gap: 8 }}>
      <Row style={{ gap: 8 }}>
        <View style={{ flex: 1, minWidth: 0 }}><Secret field={a} autoFocus={autoFocus} placeholder={tr('backup.pass.new')} onSubmit={onSubmit} /></View>
        {b.native ? <View style={{ flex: 1, minWidth: 0 }}><Secret field={b} quiet placeholder={tr('backup.pass.again')} onSubmit={onSubmit} /></View> : null}
      </Row>
      {a.native ? <Strength field={a} /> : null}
    </View>
  );
}
const passBad = (a, b) => (!a.native || !a.filled ? 'password-needed' : a.chars < PASS_MIN ? 'short' : !samePasswords(a, b) ? 'mismatch' : '');

const keyAsk = () => (typeof safes?.keyState === 'function' ? safes.keyState : null);
// the key that is plugged in, in the words of backups. both: the password is asked for too
function BackupKey({ e, both, onSubmit, autoFocus }) {
  const s = (k) => tr(`safes.sk.${k}`);
  const texts = {
    looking: s('looking'), insert: s('insert'), insertWhy: s('insertWhy'), other: s('other'), otherWhy: s('otherWhy'), here: s('here'), pin: tr('safes.cfg.pin.field'), pinWhy: x('pinWhy'), pinMaybe: x('pinMaybe'),
    optional: tr('passwords.fido.pinOptional'), touch: s('touch'), bare: s('bare'), bareWhy: x(both ? 'bareBoth' : 'bareWhy'), bareMust: tr('safes.err.no-pin-set'), noPinModel: s('noPinModel'), set: s('set'), recommended: s('recommended'),
    without: s('without'), withoutOn: s('withoutOn'), back: tr('backup.cancel'), fresh: tr('safes.cfg.keyPin.new'), again: tr('safes.cfg.keyPin.again'), every: tr('safes.cfg.keyPin.every'), save: s('save'), saving: tr('safes.cfg.working'),
    locked: x('err.pin-locked'), lockedWhy: () => null,        // (one sentence says it all here)
    given: s('given'), error: (code, tries) => (code === 'pins-differ' ? tr('safes.cfg.keyPin.differ') : safeParts.errText(code, tries)),
  };
  const plain = (
    <View style={{ gap: 6 }}>
      <Secret field={e.pin} quiet={both} placeholder={tr('passwords.fido.pinOptional')} onSubmit={onSubmit} />
      <Label dim size={12}>{x('pinMaybe')}</Label>
    </View>
  );
  return <SecurityKey e={e} texts={texts} plain={plain} Field={Secret} setPin={typeof safes?.keyPin === 'function' ? safes.keyPin : null} onSubmit={onSubmit} autoFocus={autoFocus} />;
}

// Showing one of the ways of a set: which, and its fields. fields(): the handles, which are spent
function useProof(s, key, off) {
  const pw = usePassword(), rec = usePassword();
  const [lost, setLost] = useState(false);
  const way = lost ? 'recovery' : s?.mode || 'recovery';
  const wants = securityKeyModel.wantsPin(K.keysOf(s));
  const e = useKeyEntry({ key, use: 'open', wants });
  return {
    way, pw, rec, e, lost, canLose: K.proofsOf(s).length > 1 && !off,
    lose: (v) => { pw.clear(); rec.clear(); e.clear(); setLost(v); },
    clear: () => { pw.clear(); rec.clear(); e.clear(); },
    ready: way === 'recovery' ? rec.native && rec.filled : (!K.needsPassword(way) || (pw.native && pw.filled)) && (!K.needsKey(way) || e.ready),
    fields: () => {
      if (way === 'recovery') return { proofRecovery: rec.take() };
      const pin = K.needsKey(way) ? e.take() : 0;
      return { ...(K.needsPassword(way) ? { proofPassword: pw.take() } : null), ...(pin > 0 ? { proofPin: pin } : null) };
    },
  };
}
function Proof({ p, onSubmit, autoFocus = true }) {
  return (
    <View style={{ gap: 10 }}>
      {p.way === 'recovery' ? <View style={{ gap: 6 }}><Secret field={p.rec} autoFocus={autoFocus} placeholder={x('recovery')} onSubmit={onSubmit} /><Label dim size={12}>{x('recoveryIs')}</Label></View> : null}
      {K.needsPassword(p.way) ? <Secret field={p.pw} autoFocus={autoFocus} placeholder={tr('backup.pass.ask')} onSubmit={onSubmit} /> : null}
      {K.needsKey(p.way) ? <BackupKey e={p.e} both={p.way === 'both'} onSubmit={onSubmit} autoFocus={autoFocus && p.way === 'key'} /> : null}
      {p.canLose ? <Row><LinkButton label={x(p.lost ? 'useOther' : 'useRecovery')} onClick={() => p.lose(!p.lost)} /></Row> : null}
    </View>
  );
}

// The keys that aren't here go on working, and nothing is asked of them. One that was lost or stolen is left out, by its name
const keyName = (s, id) => { const k = K.keysOf(s), i = k.findIndex((w) => w.id === id); return i < 0 ? '' : apart(k[i].name || x('others.key', { n: i + 1 })); };
const keyDate = (k) => [x(k.pin ? 'withPin' : 'noPin'), k.added ? x('since', { when: day(k.added) }) : ''].filter(Boolean).join(' · ');
function StayKeys({ s, stay, out, onOut }) {
  const th = useTheme(), gone = stay.filter((k) => out.includes(k.id));
  return (
    <View style={{ gap: 8 }}>
      <Caption>{x('others.title')}</Caption>
      <Label dim size={12.5}>{x('others.why')}</Label>
      <Box>{stay.map((k) => {
        const no = out.includes(k.id);
        return (
          <Row key={k.at} style={{ gap: 10, padding: 10 }}>
            <KeyGlyph size={18} color={no ? th.textDim : th.accent} />
            <View style={{ flex: 1, minWidth: 0 }}><Label size={13} weight={600} dim={no}>{keyName(s, k.id)}</Label>{K.twins(s, k.name) ? <Label dim size={12}>{keyDate(k)}</Label> : null}</View>
            <Segmented options={[['k', x('others.stays')], ['l', x('others.out')]]} value={no ? 'l' : 'k'} onChange={(v) => onOut(k.id, v === 'l')} />
          </Row>
        );
      })}</Box>
      {gone.length ? <Note tone="warn" title={gone.map((k) => keyName(s, k.id)).join(' · ')}>{`${x('others.outWhy')} ${x('do.removeWhy')}`}</Note> : null}
    </View>
  );
}
const OddKeys = ({ s }) => { const v = K.oddOf(s); return v.length ? <Note tone="warn" title={v.map((n) => apart(n || x('mode.key'))).join(' · ')}>{x('others.odd')}</Note> : null; };

function ModeCards({ value, onChange, area, was }) {
  const wide = area.w >= 700;
  return (
    <Columns cols={wide ? 3 : 1} gap={10}>
      {K.MODES.map((m) => <Card key={m} style={{ flex: wide ? 1 : undefined }} on={value === m} onClick={() => onChange(m)} title={x(`mode.${m}`)} detail={x(m === was ? 'mode.now' : `mode.${m}.what`)} />)}
    </Columns>
  );
}

// The new recovery key, until one of its groups was typed back. Nothing is saved before. It is the sheet's pinned part: whole, and with its field, in the smallest window
const Recovery = ({ op, onOk, onEnter }) => op.hidden ? <Problem>{x('err.afar')}</Problem> : <RecoveryKeyView code={op.recovery} onOk={onOk} onEnter={onEnter} texts={{ type: (n) => tr('safes.recovery.type', { n }), wrong: tr('safes.recovery.notIt') }} />;

// ---- the sheets ----
// what: 'make' | 'open' | 'join' | 'add' | 'remove' | 'password' | 'mode' | 'recovery'. s: the set (none to make one; the disk's to open another computer's).
// job, dest: whose disk is looked at too. onDone(set id). onOther({ path, folder, disk }): another computer changed it there, and that is opened first
export function KeysAsk({ st, area, what, set: s, way, job, dest, path, folder, name, covered, onOther, onDone, onCancel }) {
  const q = useKeyOp(st), th = useTheme();
  const [to, setTo] = useState(what === 'mode' ? '' : 'password');
  const [seen, setSeen] = useState('');                             // why another recovery key: 'lost' or 'seen'
  const [typed, setTyped] = useState(false);
  const [err, setErr] = useState('');
  const a = usePassword(), b = usePassword();
  const [goesIn, setGoesIn] = useState(false);                      // back in with the recovery key, which doesn't say the password: another one
  const [yes, setYes] = useState(false);                            // joining with a way of opening that this computer had replaced: only when the person says so
  const wants = what === 'make' ? { key: K.needsKey(to), password: K.needsPassword(to) } : what === 'mode' && to ? K.modeWants(s, to) : { key: what === 'add', password: what === 'password' || goesIn };
  const proving = what !== 'make';
  const anyKey = wants.key || (proving && (!s || K.needsKey(s.mode)));
  const key = useSecurityKey({ on: anyKey, hold: q.busy, ask: keyAsk(), watch: watchKeys });
  const p = useProof(s, key, what === 'join');
  useEffect(() => { if (what === 'open' && p.way === 'recovery' && q.code === 'password-needed') setGoesIn(true); }, [q.code]);
  useEffect(() => { setGoesIn(false); }, [p.lost]);
  const fresh = useKeyEntry({ key, use: 'make' });
  const [out, setOut] = useState([]);                               // the keys that are left out, by their ids
  useEffect(() => { setOut([]); }, [s?.id, s?.sha]);
  const stay = K.stayOf(s, what, { removed: way, to }), left = stay.filter((k) => out.includes(k.id)), none = stay.length > 0 && left.length === stay.length && !wants.key;
  // one key for both: the one that confirms goes first, and the new one is asked for when it is its turn
  const second = wants.key && proving && K.needsKey(p.way);
  const reset = p.lost && what !== 'open' && s && K.needsPassword(s.mode) && what === 'recovery';
  const old = what === 'join' && !yes && (!!s?.replaced || q.code === 'replaced');
  const ready = !old && (!proving || p.ready) && (what !== 'mode' || !!to) && (what !== 'recovery' || !!seen) && (!wants.key || second || fresh.ready) && (!wants.password || (a.native && a.filled)) && !none;
  // when one was left out, who is in it now is shown before it ends: as it was made, not as it was asked for
  const leaves = useRef(false), over = q.step === 'done' && leaves.current, end = () => onDone(q.op?.set || s?.id || ''), now = over ? K.setById(st, q.op?.set || s?.id) : null;
  useEffect(() => { if (q.step === 'done' && !over) end(); }, [q.step]);
  const go = () => {
    if (!ready || q.busy) return;
    const bad = wants.password ? passBad(a, b) : '';
    if (bad) { setErr(keyErr(bad)); return; }
    setErr('');
    const pin = wants.key && !second ? fresh.take() : 0;
    const fields = { ...(proving ? p.fields() : null), ...(wants.password ? { password: a.take(), repeat: b.take() } : null), ...(pin > 0 ? { pin } : null) };
    const ask = { what: ['make', 'open', 'join'].includes(what) ? what : 'change', set: s?.id || '', ...(path ? { path, folder } : job ? { job, dest } : null), ...(proving ? { proof: p.way } : null), ...(yes ? { replaced: true } : null) };
    if (ask.what === 'change') Object.assign(ask, { change: what, seen: s.sha, ...(what === 'remove' ? { way } : null), ...(what === 'mode' ? { mode: to, withKey: wants.key } : null) });
    if (what === 'make') ask.mode = to;
    leaves.current = left.length > 0;
    if (left.length) ask.out = left.map((k) => k.id).join();
    try { q.ask(ask, fields); } catch (e) { setErr(keyErr(String(e?.message || e).replace(/^backup\.keys\./, '')) || thrown(e)); }
  };
  const step = q.step, done = step === 'recovery';
  const other = step === 'error' && onOther ? K.changedAt(q.op) : null;
  const told = !!other || (goesIn && q.code === 'password-needed') || q.code === 'replaced';            // said in a note of its own
  const problem = err || (step === 'error' && !told ? (q.code === 'key-out' && q.op?.way ? x('others.err', { name: keyName(s, q.op.way), why: keyErr(q.code) }) : keyErr(q.code)) : '');
  const cancel = () => { q.stop(); onCancel(); };
  const title = done ? x('rec.title') : x(`do.${what}`, { name: apart(name || '') });
  const body = over ? [<View key="n" style={{ gap: 8 }}><Caption>{x('others.now')}</Caption>
    <Box>{K.keysOf(now).map((k) => <Item key={k.at} icon={<KeyGlyph size={20} color={th.accent} />} title={keyName(now, k.id)} detail={K.twins(now, k.name) ? keyDate(k) : ''} />)}</Box></View>, <OddKeys key="o" s={now} />] : q.busy ? <Waiting op={q.op} step={step} /> : done ? [
    <Note key="w" tone="warn">{x('rec.why')}</Note>, what !== 'make' ? <Note key="o" tone="busy">{x('rec.old')}</Note> : null,
  ] : [
    what === 'make' || what === 'mode' ? <View key="m" style={{ gap: 8 }}><Caption>{x('mode.title')}</Caption><ModeCards value={to} onChange={(m) => { setTo(m); setErr(''); a.clear(); b.clear(); fresh.clear(); }} area={area} was={what === 'mode' ? s?.mode : ''} /></View> : null,
    what === 'recovery' ? <View key="r" style={{ gap: 8 }}><Caption>{tr('safes.cfg.recovery.why')}</Caption>
      <Columns cols={area.w >= 600 ? 2 : 1} gap={10}>{['lost', 'seen'].map((k) => <Card key={k} style={{ flex: area.w >= 600 ? 1 : undefined }} on={seen === k} onClick={() => setSeen(k)} title={tr(k === 'lost' ? 'safes.cfg.recovery.lostIt' : 'safes.cfg.recovery.seen')} detail={x(`rec.${k}`)} />)}</Columns></View> : null,
    what === 'remove' ? <Note key="x" tone="warn">{x('do.removeWhy')}</Note> : null,
    what !== 'make' && K.asksLess(K.setById(st, s?.id), s) ? <Note key="l" tone="warn">{x('less', { what: modeLine(s.mode) })}</Note> : null,
    what === 'open' && path && !K.setById(st, s?.id)?.mine ? <Note key="o" tone="busy">{x('do.openOther')}</Note> : null,
    what === 'join' ? <Note key="j" tone="busy">{x('do.joinWhy')}</Note> : null,
    other ? <Note key="c" tone="warn" action={<Button small final={false} label={x('do.openIt')} onClick={() => { q.stop(); onOther(other); }} />}>{x('err.changed')}</Note> : null,
    old ? <Note key="u" tone="warn" action={<Button small final={false} label={x('replaced.ok')} onClick={() => { q.stop(); setYes(true); }} />}>{x('replaced.body')}</Note> : null,
    goesIn ? <Note key="g" tone="busy">{x('goesIn')}</Note> : null,
    proving ? <View key="p" style={{ gap: 8 }}>{what === 'open' || what === 'join' ? null : <Caption>{x('prove')}</Caption>}<Proof p={p} onSubmit={go} /></View> : null,
    wants.password ? <View key="n" style={{ gap: 8 }}><Caption>{x('newPassword')}</Caption><NewPassword a={a} b={b} onSubmit={go} autoFocus={what === 'make'} /></View> : null,
    wants.key ? <View key="k" style={{ gap: 8 }}><Caption>{x('newKey')}</Caption>{second ? <Label dim size={12}>{x('newKeyAfter')}</Label> : <BackupKey e={fresh} both={K.needsPassword(to || s?.mode)} onSubmit={go} />}</View> : null,
    stay.length ? <StayKeys key="t" s={s} stay={stay} out={out} onOut={(id, no) => { setErr(''); setOut(no ? [...out, id] : out.filter((o) => o !== id)); }} /> : null,
    proving && what !== 'open' ? <OddKeys key="odd" s={s} /> : null,
    K.newRecovery(what) && !reset ? <Note key="y" tone="busy">{x('rec.next')}</Note> : null,
  ];
  return (
    <DenyView handsDeny="never" handsSurface="backup-pass" style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, zIndex: 62 }}>
      <Sheet area={area} width={what === 'make' || what === 'mode' ? 760 : 560} covered={covered} title={title} sub={x(done ? 'rec.once' : `sub.${what}`)} subWraps pinned={done ? <Recovery op={q.op} onOk={setTyped} onEnter={() => q.noted()} /> : null} problem={problem} onCancel={over ? end : cancel}
        foot={over ? <BigButton primary final={false} label={tr('backup.protect.done')} onClick={end} /> : [<BigButton key="c" final={false} label={tr('backup.cancel')} disabled={step === 'saving'} onClick={cancel} />,
          q.busy ? null : done ? <BigButton key="s" primary final label={x('rec.done')} disabled={!typed} onClick={() => q.noted()} />
            : <BigButton key="s" primary final label={x(`ok.${what}`)} disabled={!ready} onClick={go} />]}>
        {body}
      </Sheet>
    </DenyView>
  );
}

// What opens the backups of this computer, and each change of it. onDo(what, more): opens KeysAsk over it
export function KeysSheet({ st, area, set: s, covered, later, onDo, onDone }) {
  if (!s) return null;
  const keys = K.keysOf(s), open = K.isOpen(s), th = useTheme(), rec = K.recoveryOf(s);
  const violet = th.mode === 'dark' ? '#d3b8f8' : '#8a5cc7';
  const change = (what, label = tr('backup.change')) => <Button final={false} label={label} disabled={later} onClick={() => onDo(what)} />;
  return (
    <DenyView handsDeny="never" handsSurface="backup-pass" style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, zIndex: 61 }}>
      <Sheet area={area} width={660} covered={covered} title={x('title')} sub={x('titleSub')} onCancel={onDone} foot={<BigButton primary final={false} label={tr('backup.protect.done')} onClick={onDone} />}>
        {later ? <Note tone="warn" title={x('later.title')} action={<Button small final={false} label={x('do.openIt')} onClick={() => onDo('open', { later: true })} />}>{x('later.body')}</Note> : null}
        <Box>
          <Item icon={<LockGlyph size={20} open={open} color={violet} />} title={open ? tr('backup.keys.isOpen', { count: K.minutesLeft(s), plural: K.minutesLeft(s) }) : x('isShut')} detail={x('openWhy')}
            end={open ? <Button final label={tr('backup.protect.lock')} onClick={() => backup.keys.lock()} /> : <Button final={false} label={x('do.openIt')} onClick={() => onDo('open')} />} />
        </Box>
        <View style={{ gap: 7 }}>
          <Caption>{x('opensWith')}</Caption>
          <Box>{[
            <Item key="m" title={x(`mode.${s.mode}`)} detail={x(`mode.${s.mode}.what`)} end={change('mode')} />,
            K.needsPassword(s.mode) ? <Item key="p" title={x('mode.password')} detail={s.mode === 'password' && K.passwordOf(s)?.added ? x('since', { when: day(K.passwordOf(s).added) }) : ''} end={change('password')} /> : null,
            ...keys.map((k) => <Item key={k.at} icon={<KeyGlyph size={20} color={th.accent} />} title={apart(k.name || x('mode.key'))} detail={keyDate(k)}
              end={K.canRemoveKey(s) ? <Button final={false} label={x('remove')} disabled={later} onClick={() => onDo('remove', { way: k.id, name: k.name })} /> : null} />),
            K.canAddKey(s) ? <View key="+" style={{ padding: 8, flexDirection: 'row' }}><LinkButton label={x('addKey')} disabled={later} onClick={() => onDo('add')} /></View> : null,
          ]}</Box>
          <OddKeys s={s} />
          {K.oneKey(s) ? <Note tone="warn" title={tr('safes.cfg.oneKey')}>{x('oneKeyWhy')}</Note> : null}
        </View>
        <View style={{ gap: 7 }}>
          <Caption>{x('ifLost')}</Caption>
          <Box><Item title={x('recovery')} detail={rec?.added ? x('recoveryMade', { when: day(rec.added) }) : ''} end={change('recovery', x('replace'))} /></Box>
        </View>
        {s.computers.length > 1 ? (
          <View style={{ gap: 7 }}>
            <Caption>{x('computers')}</Caption>
            <Box>{s.computers.map((c, i) => <Item key={i} title={apart(c.name)} detail={[c.this ? x('thisOne') : '', c.added ? x('since', { when: day(c.added) }) : ''].filter(Boolean).join(' · ')} />)}</Box>
          </View>
        ) : null}
      </Sheet>
    </DenyView>
  );
}

// From the encryption with a passphrase for each session, or none, to this one: what it costs, and what is left as it is
export function MoveSheet({ st, cfg, vols, home, area, job: id, dest, covered, problem, busy, onGo, onOther, onLess, onOld, onCancel }) {
  const job = jobOf(cfg, id), c = job?.dests.find((d) => d.id === dest), d = statusOf(st, id, dest);
  const list = c?.include || (job?.sources || []).map(relOf);
  const sizes = useSizes(home, useMemo(() => [...list], [list.join('\n')]), job?.sources);
  if (!c) return null;
  const name = apart(destName(c.path, vols, home));
  const total = totalOf(list, sizes), vol = vols.find((v) => c.path === v.path || c.path.startsWith(`${v.path}/`)), free = d?.free || vol?.free || 0;
  const cost = K.firstCost(total, free), own = K.ownSet(st);
  return (
    <Sheet area={area} width={620} covered={covered} title={x('move.title', { name })} sub={x('move.sub', { name: apart(jobName(job)) })} problem={problem} onCancel={onCancel} left={busy ? <Working>{tr('backup.sheet.looking')}</Working> : null}
      foot={[<BigButton key="c" final={false} label={tr('backup.cancel')} onClick={onCancel} />, <BigButton key="s" primary final={!!own} label={x(own ? 'move.ok' : 'move.next')} disabled={busy || cost.room === 'no' || !total} onClick={() => onGo(own)} />]}>
      <Box>{[
        <Item key="1" title={x('move.once')} detail={x('move.onceWhy')} end={<Label weight={600}>{total ? totalText(total) : tr('backup.sheet.measuring')}</Label>} />,
        <Item key="2" title={x('move.free', { name: apart(vol?.name || destName(c.path, vols, home)) })} detail={cost.room === 'yes' ? x('move.fits') : cost.room === 'no' ? '' : total ? x('move.notSure') : ''} end={<Label weight={600}>{formatBytes(free)}</Label>} />,
      ]}</Box>
      {cost.room === 'no' ? (
        <Note tone="bad" title={x('move.noRoom', { size: formatBytes(total.size - free) })} action={(
          <View style={{ flex: 1, minWidth: 0, flexDirection: 'row', flexWrap: 'wrap', gap: 8, paddingTop: 4 }}>
            <Button small final={false} label={x('move.other')} onClick={onOther} />
            <Button small final={false} label={x('move.less')} onClick={onLess} />
            {d?.count > 0 ? <Button small final={false} label={x('move.old')} onClick={onOld} /> : null}
          </View>
        )}>{x('move.noRoomWhy')}</Note>
      ) : null}
      <Note tone="busy" title={x('move.oldTitle')}>{x(d?.encrypted ? 'move.oldPass' : 'move.oldPlain')}</Note>
      {cost.room === 'no' ? null : <Note tone="busy" title={x('move.aloneTitle')}>{own ? x('move.aloneOwn', { how: modeLine(own.mode) }) : x('move.alone')}</Note>}
    </Sheet>
  );
}
