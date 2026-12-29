// keys.jsx — how encrypted backups are opened: a password, a security key, both together, and the recovery key (docs/BACKUP-KEYS.md). A new set is made, opened,
// changed or taken from a disk here, and nowhere else. lord-server tells each step (backup.keys.op); what is typed are secret fields, whose handles are all that
// is here, and what opens the backups never is. Every sheet is the person's own at this computer: an agent never sees it (handsDeny), nor a remote viewer.
import { View, Button, DenyView, LockGlyph, SecurityKey, RecoveryKeyView, Segmented, useSecurityKey, useKeyEntry, usePassword, samePasswords, securityKeyModel, safeParts, safes, watchKeys, useTheme, Spinner, Text, backup, formatBytes, formatDate, t as tr } from '@lordos/sdk';
import { useEffect, useMemo, useRef, useState } from 'react';
import { jobOf, statusOf, totalOf } from './model.js';
import * as K from './keysmodel.js';
import { Row, Label, Caption, Note, Box, Item, LinkButton, Card, Columns, Sheet, BigButton, Problem, Working, apart, thrown, jobName, destName } from './parts.jsx';
import { useSizes, totalText } from './tree.jsx';

const x = (k, v) => tr(`backup.keys.${k}`, v);
const { Secret, Strength, KeyGlyph } = safeParts;
const PASS_MIN = 8;
export const keyErr = (code) => { const c = K.codeOf(code); return c ? x(`err.${c}`) : ''; };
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
// name: of one of the keys that stay, when it is that one's turn
function Waiting({ op, step, name }) {
  const th = useTheme();
  const [title, line] = step === 'insert' ? [name ? x('wait.insertKey', { name }) : x('wait.insert'), x('wait.insertWhy')] : step === 'touch' ? [name ? x('wait.touchKey', { name }) : x('wait.touch'), op.left > 0 ? tr('backup.keys.wait.left', { count: op.left, plural: op.left }) : x('wait.touchWhy')]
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
// one: the `at` of the key that will confirm, when it was chosen; without it, any of them
function useProof(s, key, off, one) {
  const pw = usePassword(), rec = usePassword();
  const [lost, setLost] = useState(false);
  const way = lost ? 'recovery' : s?.mode || 'recovery';
  const wants = securityKeyModel.wantsPin(K.keysOf(s).filter((k) => one === undefined || k.at === one));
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

// The other keys: each one is touched for this change, or left out, by its name
const keyName = (s, at) => { const k = K.keysOf(s), i = k.findIndex((w) => w.at === at); return i < 0 ? '' : apart(k[i].name || x('others.key', { n: i + 1 })); };
// which one is at hand: its password and its PIN are the ones that are asked for next
function HandKey({ s, hand, onHand }) {
  return (
    <View style={{ gap: 6, paddingBottom: 4 }}>
      <Label dim size={12.5}>{x('others.hand')}</Label>
      <Row style={{ flexWrap: 'wrap', gap: 8 }}>{K.keysOf(s).map((k) => <Card key={k.at} on={k.at === hand} onClick={() => onHand(k.at)} title={keyName(s, k.at)} style={{ paddingHorizontal: 12, paddingVertical: 7, gap: 0 }} />)}</Row>
    </View>
  );
}
function OtherKeys({ s, others, out, onOut, pins, onSubmit }) {
  const th = useTheme(), gone = others.filter((k) => out.includes(k.at));
  return (
    <View style={{ gap: 8 }}>
      <Caption>{x('others.title')}</Caption>
      <Label dim size={12.5}>{x('others.why')}</Label>
      <Box>{others.map((k) => {
          const no = out.includes(k.at);
          return (
            <View key={k.at} style={{ padding: 10, gap: 8 }}>
              <Row style={{ gap: 10 }}>
                <KeyGlyph size={18} color={no ? th.textDim : th.accent} />
                <View style={{ flex: 1, minWidth: 0 }}><Label size={13} weight={600} dim={no}>{keyName(s, k.at)}</Label></View>
                <Segmented options={[['k', x('others.touch')], ['l', x('others.out')]]} value={no ? 'l' : 'k'} onChange={(v) => onOut(k.at, v === 'l')} />
              </Row>
              {k.pin && !no ? <Secret field={pins[k.at]} quiet placeholder={tr('safes.cfg.pin.field')} onSubmit={onSubmit} /> : null}
            </View>
          );
      })}</Box>
      {gone.length ? <Note tone="warn" title={gone.map((k) => keyName(s, k.at)).join(' · ')}>{`${x('others.outWhy')} ${x('do.removeWhy')}`}</Note> : null}
    </View>
  );
}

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
// job, dest: whose disk is looked at too. onDone(set id)
export function KeysAsk({ st, area, what, set: s, way, job, dest, path, folder, name, covered, onDone, onCancel }) {
  const q = useKeyOp(st);
  const [to, setTo] = useState(what === 'mode' ? '' : 'password');
  const [seen, setSeen] = useState('');                             // why another recovery key: 'lost' or 'seen'
  const [typed, setTyped] = useState(false);
  const [err, setErr] = useState('');
  const a = usePassword(), b = usePassword();
  const wants = what === 'make' ? { key: K.needsKey(to), password: K.needsPassword(to) } : what === 'mode' && to ? K.modeWants(s, to) : { key: what === 'add', password: what === 'password' };
  const proving = what !== 'make';
  const anyKey = wants.key || (proving && (!s || K.needsKey(s.mode)));
  const key = useSecurityKey({ on: anyKey, hold: q.busy, ask: keyAsk(), watch: watchKeys });
  // the key at hand, which confirms, and the ones that stay besides it (K.othersOf). A change with one key alone, or that leaves none, has nothing to choose
  const [out, setOut] = useState([]), [picked, setPicked] = useState();
  const hand1 = proving ? picked ?? K.handOf(s, what, way) : undefined, choose = proving && K.othersOf(s, what, { hand: hand1, removed: way, to }).length > 0;
  const p = useProof(s, key, what === 'join', choose ? hand1 : undefined);
  const fresh = useKeyEntry({ key, use: 'make' });
  // one key for both: the one that confirms goes first, and the new one is asked for when it is its turn
  const pins = [usePassword(), usePassword(), usePassword(), usePassword(), usePassword(), usePassword(), usePassword(), usePassword(), usePassword(), usePassword()];      // (one for each way: BKS_WAYS)
  const hand = K.needsKey(p.way) ? hand1 : undefined;                    // (with the recovery key none is)
  const others = proving ? K.othersOf(s, what, { hand, removed: way, to }) : [];
  const stay = others.filter((k) => !out.includes(k.at));
  const second = wants.key && proving && K.needsKey(p.way);
  const reset = p.lost && what !== 'open' && s && K.needsPassword(s.mode) && what === 'recovery';
  const ready = (!proving || p.ready) && (what !== 'mode' || !!to) && (what !== 'recovery' || !!seen) && (!wants.key || second || fresh.ready) && (!wants.password || (a.native && a.filled))
    && stay.every((k) => !k.pin || (pins[k.at].native && pins[k.at].filled));
  useEffect(() => { if (q.step === 'done') onDone(q.op.set || s?.id || ''); }, [q.step]);
  const go = () => {
    if (!ready || q.busy) return;
    const bad = wants.password ? passBad(a, b) : '';
    if (bad) { setErr(keyErr(bad)); return; }
    setErr('');
    const pin = wants.key && !second ? fresh.take() : 0;
    const fields = { ...(proving ? p.fields() : null), ...(wants.password ? { password: a.take(), repeat: b.take() } : null), ...(pin > 0 ? { pin } : null),
      ...Object.fromEntries(stay.filter((k) => k.pin).map((k) => [`keep${k.at}`, pins[k.at].take()])) };
    const ask = { what: ['make', 'open', 'join'].includes(what) ? what : 'change', set: s?.id || '', ...(job ? { job, dest } : path ? { path, folder } : null), ...(proving ? { proof: p.way } : null) };
    if (ask.what === 'change') Object.assign(ask, { change: what, ...(what === 'remove' ? { way } : null), ...(what === 'mode' ? { mode: to, withKey: wants.key } : null) });
    if (what === 'make') ask.mode = to;
    if (others.length) ask.others = K.othersWord(s, others, out, what === 'remove' && hand === way ? undefined : hand);
    try { q.ask(ask, fields); } catch (e) { setErr(keyErr(String(e?.message || e).replace(/^backup\.keys\./, '')) || thrown(e)); }
  };
  const step = q.step, done = step === 'recovery';
  const its = q.op?.way >= 0 ? keyName(s, q.op.way) : '';            // of one of the keys that stay: whose turn it is, or whose PIN it was
  const problem = err || (step === 'error' ? (its && keyErr(q.code) ? x('others.err', { name: its, why: keyErr(q.code) }) : keyErr(q.code)) : '');
  const cancel = () => { q.stop(); onCancel(); };
  const title = done ? x('rec.title') : x(`do.${what}`, { name: apart(name || '') });
  const body = q.busy ? <Waiting op={q.op} step={step} name={its} /> : done ? [
    <Note key="w" tone="warn">{x('rec.why')}</Note>, what !== 'make' ? <Note key="o" tone="busy">{x('rec.old')}</Note> : null,
  ] : [
    what === 'make' || what === 'mode' ? <View key="m" style={{ gap: 8 }}><Caption>{x('mode.title')}</Caption><ModeCards value={to} onChange={(m) => { setTo(m); setErr(''); a.clear(); b.clear(); fresh.clear(); }} area={area} was={what === 'mode' ? s?.mode : ''} /></View> : null,
    what === 'recovery' ? <View key="r" style={{ gap: 8 }}><Caption>{tr('safes.cfg.recovery.why')}</Caption>
      <Columns cols={area.w >= 600 ? 2 : 1} gap={10}>{['lost', 'seen'].map((k) => <Card key={k} style={{ flex: area.w >= 600 ? 1 : undefined }} on={seen === k} onClick={() => setSeen(k)} title={tr(k === 'lost' ? 'safes.cfg.recovery.lostIt' : 'safes.cfg.recovery.seen')} detail={x(`rec.${k}`)} />)}</Columns></View> : null,
    what === 'remove' ? <Note key="x" tone="warn">{x('do.removeWhy')}</Note> : null,
    what !== 'make' && K.asksLess(K.setById(st, s?.id), s) ? <Note key="l" tone="warn">{x('less', { what: modeLine(s.mode) })}</Note> : null,
    what === 'open' && path ? <Note key="o" tone="busy">{x('do.openOther')}</Note> : null,
    what === 'join' ? <Note key="j" tone="busy">{x('do.joinWhy')}</Note> : null,
    proving ? <View key="p" style={{ gap: 8 }}>{what === 'open' || what === 'join' ? null : <Caption>{x('prove')}</Caption>}
      {hand !== undefined && choose ? <HandKey s={s} hand={hand} onHand={(at) => { setPicked(at); p.e.clear(); for (const f of pins) f.clear(); }} /> : null}<Proof p={p} onSubmit={go} /></View> : null,
    wants.password ? <View key="n" style={{ gap: 8 }}><Caption>{x('newPassword')}</Caption><NewPassword a={a} b={b} onSubmit={go} autoFocus={what === 'make'} /></View> : null,
    wants.key ? <View key="k" style={{ gap: 8 }}><Caption>{x('newKey')}</Caption>{second ? <Label dim size={12}>{x('newKeyAfter')}</Label> : <BackupKey e={fresh} both={K.needsPassword(to || s?.mode)} onSubmit={go} />}</View> : null,
    others.length ? <OtherKeys key="t" s={s} others={others} out={out}
      onOut={(at, no) => { setOut(no ? [...out, at] : out.filter((o) => o !== at)); pins[at].clear(); }} pins={pins} onSubmit={go} /> : null,
    K.newRecovery(what) && !reset ? <Note key="y" tone="busy">{x('rec.next')}</Note> : null,
  ];
  return (
    <DenyView handsDeny="never" handsSurface="backup-pass" style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, zIndex: 62 }}>
      <Sheet area={area} width={what === 'make' || what === 'mode' ? 760 : 560} covered={covered} title={title} sub={x(done ? 'rec.once' : `sub.${what}`)} subWraps pinned={done ? <Recovery op={q.op} onOk={setTyped} onEnter={() => q.noted()} /> : null} problem={problem} onCancel={cancel}
        foot={[<BigButton key="c" final={false} label={tr('backup.cancel')} disabled={step === 'saving'} onClick={cancel} />,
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
            ...keys.map((k) => <Item key={k.at} icon={<KeyGlyph size={20} color={th.accent} />} title={apart(k.name || x('mode.key'))} detail={[x(k.pin ? 'withPin' : 'noPin'), k.added ? x('since', { when: day(k.added) }) : ''].filter(Boolean).join(' · ')}
              end={K.canRemoveKey(s) ? <Button final={false} label={x('remove')} disabled={later} onClick={() => onDo('remove', { way: k.at, name: k.name })} /> : null} />),
            K.canAddKey(s) ? <View key="+" style={{ padding: 8, flexDirection: 'row' }}><LinkButton label={x('addKey')} disabled={later} onClick={() => onDo('add')} /></View> : null,
          ]}</Box>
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
  const list = c?.include || job?.sources || [];
  const sizes = useSizes(home, useMemo(() => [...list], [list.join('\n')]));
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
