// VaultFile.jsx — the vault as a file of the person's (docs/PASSWORDS-KDBX.md): where a new one goes, the bars that say what is
// the matter with it, Settings → File (move, open another, convert today's vault and go back) and changing how it opens, which
// asks who is there, for a touch of each key to keep, and gives a new recovery key.
import { View, Text, useTheme, useStore, Button, usePassword, samePasswords, Segmented, RadioGroup, RecoveryDates, RecoveryReason, pinKeptText, t, formatDate, formatTime } from '@lordos/sdk';
import { useEffect, useState } from 'react';
import { app, req, reqSecret, PLAIN, refreshStatus, errorText, toast, askPlace, isKdbx, placesOk, several } from './api.js';
import { vaultNames } from './templates.js';
import { Sheet, Hint, Warning, FilePicker, Group, RED, ORANGE, GREEN, Check, fileReq, fileName, PasswordField } from './ui.jsx';
import { Glyph } from './glyphs.jsx';
import { ALL_WAYS, BothNote, RecoveryView, UnlockForm } from './Lock.jsx';
import { VaultKey, KeyKept, useVaultKey, useKeyRows, addedAt, wantsPin } from './Key.jsx';

const suggestedName = () => `${t('passwords.file.name')}.kdbx`;

// the suggested place, and why it can't be when it can't
export function useSuggested(on) {
  const [place, setPlace] = useState(null);
  const [err, setErr] = useState('');
  useEffect(() => {
    if (!on) return;
    try { setPlace({ ...askPlace('suggested', t('passwords.file.name'), suggestedName()), suggested: true }); } catch (e) { setErr(errorText(e.code)); }
  }, [on]);
  return [place, (p) => { setErr(''); setPlace(p); }, err];
}

function Err({ children }) { return children ? <Text style={{ fontSize: 12, color: RED, lineHeight: 17 }}>{children}</Text> : null; }

// a place chosen: the file's name and its folder, and what to know about that disk
function PlaceNotes({ place }) {
  if (!place) return null;
  return <>{place.removable ? <Warning tone="orange">{t('passwords.file.removable')}</Warning> : null}{place.fat ? <Hint>{t('passwords.file.fat')}</Hint> : null}
    {place.suggested ? null : <Hint>{t('passwords.file.flatpakHint')}</Hint>}</>;
}

export function PlaceChoice({ place, error, onPlace, onOpen }) {
  const th = useTheme();
  const [err, setErr] = useState('');
  const pick = (kind, then) => { setErr(''); try { const p = kind === 'save' ? askPlace('save', suggestedName()) : askPlace('open'); if (p) then(p); } catch (e) { setErr(errorText(e.code)); } };
  return (
    <View style={{ gap: 8 }}>
      <Group>
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, minHeight: 46 }}>
          <Glyph kind="drive" size={16} color={th.accent} />
          <View style={{ flex: 1, minWidth: 0 }}>
            <Text style={{ fontSize: 13, color: th.text, whiteSpace: 'nowrap', textOverflow: 'ellipsis' }}>{place ? place.name : t('passwords.file.needPlace')}</Text>
            {place ? <Text style={{ fontSize: 11, color: th.textDim, whiteSpace: 'nowrap', textOverflow: 'ellipsis' }}>{place.folder}</Text> : null}
          </View>
          <Button small label={t('passwords.file.chooseFolder')} onClick={() => pick('save', onPlace)} />
        </View>
        {onOpen ? (
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, minHeight: 46 }}>
            <Text style={{ flex: 1, minWidth: 0, fontSize: 13, color: th.text }}>{t('passwords.file.have')}</Text>
            <Button small label={t('passwords.file.openDots')} onClick={() => pick('open', onOpen)} />
          </View>
        ) : null}
      </Group>
      <PlaceNotes place={place} />
      <Err>{err || (!place && error)}</Err>
    </View>
  );
}

// ---- the bars over the list ----

function Bar({ tone = ORANGE, text, children }) {
  const th = useTheme();
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, paddingHorizontal: 14, paddingVertical: 7, borderBottomWidth: 1, borderBottomColor: th.separator,
      backgroundColor: th.mode === 'dark' ? 'rgba(255,159,10,0.14)' : 'rgba(255,159,10,0.12)' }}>
      <View style={{ width: 8, height: 8, borderRadius: 4, backgroundColor: tone }} />
      <Text style={{ flex: 1, minWidth: 0, fontSize: 12, color: th.text, lineHeight: 16 }}>{text}</Text>
      {children}
    </View>
  );
}

// chosen in the system's own window; the vault of now stays where it is
function openAnother(leave, onSheet) {
  const p = askPlace('open');
  if (p) onSheet('open', { prep: { what: 'open', to: p.token, leave, names: vaultNames() }, title: p.name, hint: `${p.folder}\n${t('passwords.file.flatpakHint')}` });
}

export function VaultBars({ onSheet }) {
  const st = useStore(app);
  const m = st.status?.main;
  if (!m || !m.unlocked) return null;
  const place = m.place || {};
  const out = [];
  const again = () => req('place-again').then(refreshStatus).catch((e) => toast(errorText(e.code), 'warn'));
  if (m.readOnly) out.push(<Bar key="ro" text={t(`passwords.file.ro.${m.readOnly}`)}>{m.readOnly === 'newer' || m.readOnly === 'lost-ref'
    ? <Button small label={t('passwords.file.ro.accept')} onClick={() => req('place-accept').then(refreshStatus).catch(() => {})} />
    : m.readOnly === 'ways' ? <Button small label={t('passwords.both.answer')} onClick={() => onSheet('wasit')} /> : null}</Bar>);
  if (m.otherKey) out.push(<Bar key="ok" text={t('passwords.file.otherKey')}><Button small label={t('passwords.file.typeIt')} onClick={() => onSheet('rekey')} /></Bar>);
  else if (m.damaged) out.push(<Bar key="dm" tone={RED} text={t('passwords.file.damaged')} />);
  else if (m.waiting) {
    out.push(<Bar key="wt" text={place.state === 'no-disk' ? t('passwords.file.waitDisk', { disk: place.disk }) : place.state === 'missing' ? t('passwords.file.waitGone') : t('passwords.file.wait', { why: errorText(m.waiting) })}>
      {place.state === 'missing' ? <Button small label={t('passwords.file.writeAgain')} onClick={again} /> : null}</Bar>);
  }
  if (place.beside) out.push(<Bar key="bs" text={t('passwords.file.beside', { name: place.beside })}><Button small label={t('passwords.file.joinDots')} onClick={() => joinCopy()} /></Bar>);
  if (m.conflicts) out.push(<Bar key="cf" text={t('passwords.file.conflicts', { count: m.conflicts })}><Button small label={t('passwords.file.look')} onClick={() => onSheet('merge')} /></Bar>);
  if (m.older) out.push(<Bar key="od" text={t('passwords.file.older')}><Button small label={t('passwords.file.join')} onClick={() => joinCopy({ later: true })} /><Button small label={t('passwords.file.openLater')} onClick={() => onSheet('later')} /></Bar>);
  if (m.unseen) out.push(<Bar key="us" text={t('passwords.file.unseen')}><Button small label={t('passwords.file.join')} onClick={() => joinCopy({ later: true })} /><Button small label={t('passwords.file.openLater')} onClick={() => onSheet('later')} /></Bar>);
  if (m.unknownKeys && m.readOnly !== 'ways') out.push(<Bar key="uk" tone={RED} text={t('passwords.both.unknown', { remove: t('passwords.file.others.out') })}><Button small label={t('passwords.set.change')} onClick={() => onSheet('ways', { what: 'password' })} /></Bar>);
  if (m.waysStale) out.push(<Bar key="ws" text={t('passwords.file.waysStale')}><Button small label={t('passwords.file.renew')} onClick={() => onSheet('ways', { what: 'renew' })} /></Bar>);
  else if (m.recoveryNew) out.push(<Bar key="rn" text={t('passwords.file.recoveryNew')}><Button small label={t('safes.cfg.recovery.new')} onClick={() => onSheet('ways', { what: 'recovery' })} /></Bar>);
  if (m.waysLost) out.push(<Bar key="wl" text={t('passwords.file.waysLost')} />);
  // changes kept of a file that never said who it is, with this one's origin: this vault or a copy of it, and only the person knows
  const kin = m.strays?.find((x) => x.kin);
  const stray = m.strays?.find((x) => !x.kin);
  if (kin) out.push(<Bar key="kn" text={t('passwords.file.kin', { name: kin.name, date: formatDate(new Date(kin.date * 1000)) })}><Button small label={t('passwords.file.join')} onClick={() => joinCopy({ kin: kin.kin })} /></Bar>);
  if (m.unmerged || stray) out.push(<Bar key="um" text={stray ? t('passwords.file.strays', { name: stray.name, date: formatDate(new Date(stray.date * 1000)) }) : t('passwords.file.unmerged')} />);
  if (m.leftover) out.push(<Bar key="lf" text={m.leftover < 0 ? t('passwords.file.leftUnknown') : t('passwords.file.leftover', { count: m.leftover })} />);
  if (m.mailkeysBad) out.push(<Bar key="mk" text={t('passwords.file.mailkeysBad')} />);
  if (m.mailkeysLost) out.push(<Bar key="ml" text={t('passwords.file.mailkeysLost')} />);
  return out.length ? <View>{out}</View> : null;
}

// another copy of the vault, that the person picks: what it has goes in this one, and the copy stays as it is
export async function joinCopy(what) {
  try {
    const p = what ? null : askPlace('open');
    if (!what && !p) return;
    const r = await req('place-join', p ? { to: p.token } : what);
    toast(t(what?.kin ? 'passwords.file.kinJoined' : r.nothing ? 'passwords.file.joinNothing' : 'passwords.file.joined'));
    await refreshStatus();
  } catch (e) { toast(errorText(e.code), 'warn'); }
}

// ---- both sides changed the same item ----

function Version({ title, v, at, on, onClick }) {
  const th = useTheme();
  return (
    <View onClick={onClick} style={{ flex: 1, minWidth: 0, gap: 4, padding: 10, borderRadius: 8, border: `${on ? 2 : 1}px solid ${on ? th.accent : th.separator}` }}>
      <Text style={{ fontSize: 11, color: th.textDim }}>{title}</Text>
      {at ? <Text style={{ fontSize: 11, color: th.textDim }}>{`${formatDate(new Date(at * 1000))} ${formatTime(new Date(at * 1000))}`}</Text> : null}
      <Text style={{ fontSize: 13, fontWeight: 600, color: th.text, whiteSpace: 'nowrap', textOverflow: 'ellipsis' }}>{v?.title || '—'}</Text>
      {(v?.f || []).slice(0, 5).map((f, i) => <Text key={i} style={{ fontSize: 12, color: th.text, whiteSpace: 'nowrap', textOverflow: 'ellipsis' }}>{f.v || (f.has ? '••••••' : '')}</Text>)}
      {v?.notes ? <Text style={{ fontSize: 12, color: th.textDim, whiteSpace: 'nowrap', textOverflow: 'ellipsis' }}>{v.notes.slice(0, 200)}</Text> : null}
    </View>
  );
}

export function MergeSheet({ onClose }) {
  const [list, setList] = useState(null);
  const [e, setE] = useState(null);
  const [other, setOther] = useState(false);
  const [err, setErr] = useState('');
  const load = async () => {
    try {
      const r = await req('merge-list');
      const c = r.conflicts[0];
      setOther(false);
      if (!c) { await refreshStatus(); onClose(); return; }
      setE((await req('get', { id: c.id, hist: true })).entry);
      setList(r.conflicts);
    } catch (x) { setErr(errorText(x.code)); }
  };
  useEffect(() => { load(); }, []);
  const c = list?.[0];
  const go = async () => { setErr(''); try { await req('merge-choose', { id: c.id, which: c.which, other }); await load(); } catch (x) { setErr(errorText(x.code)); } };
  const both = c?.kind === 'both', past = c?.past;
  const known = both && c.mine != null;                    // whose is which is only known until it is locked
  return (
    <Sheet title={t('passwords.file.mergeTitle')} onClose={onClose} width={560} footer={[
      <Button key="c" label={t('passwords.close')} onClick={onClose} />, <Button key="g" primary label={t('passwords.file.keepThis')} onClick={go} />]}>
      {c ? <Hint>{t(`passwords.file.merge.${c.kind}`)}</Hint> : null}
      {c ? (
        <View style={{ flexDirection: 'row', gap: 10 }}>
          <Version title={known ? t(c.mine ? 'passwords.file.here' : 'passwords.file.there') : t('passwords.file.itsNow')} v={e} at={e?.modified} on={!other} onClick={() => setOther(false)} />
          {both ? <Version title={t(!known ? 'passwords.file.otherVersion' : c.mine ? 'passwords.file.there' : 'passwords.file.here')} v={past} at={past?.t} on={other} onClick={() => setOther(true)} />
            : <Version title={t('passwords.file.toTrash')} v={null} on={other} onClick={() => setOther(true)} />}
        </View>
      ) : null}
      <Hint>{t('passwords.file.mergeKeep')}</Hint>
      <Err>{err}</Err>
    </Sheet>
  );
}

// What can open the file that somebody changed: what it says it asks for first (vkdbx.c "otherBoth"). While it needed a password and a key, here or there, the two together and the
// recovery key are there too: a file that needs both opens with nothing less
const rekeyWays = (m) => (m.otherBoth ? ['both', 'recovery', 'password', 'passkey', 'keyfile'] : ['password', 'passkey', 'keyfile', ...(m.both ? ['both', 'recovery'] : [])]);
// opening again with something else in mind: a password another program put, the later copy, another vault
export function OpenSheet({ kind, onClose, onSheet }) {
  const prep = kind === 'later' ? { what: 'copy', later: true } : kind.prep || { what: kind };
  const lockFirst = kind === 'later';
  const [now] = useState(() => app.get().status?.main || {});
  const [ready, setReady] = useState(!lockFirst);
  useEffect(() => { if (lockFirst) req('lock').then(() => setReady(true)).catch(() => {}); }, []);
  const close = () => { req('prepare', { what: '' }).catch(() => {}); if (lockFirst) refreshStatus(); onClose(); };
  return (
    <Sheet title={kind.title || t(`passwords.file.sheet.${kind}`)} onClose={close} esc={close} width={440}>
      <Hint>{kind.hint || t(kind === 'rekey' && now.otherBoth ? 'passwords.both.rekeyHint' : `passwords.file.sheetHint.${kind}`)}</Hint>
      {ready ? <UnlockForm prep={prep} methods={kind === 'rekey' ? rekeyWays(now) : ALL_WAYS} onCancel={onClose} button={t('passwords.file.open')} onDone={() => (kind === 'rekey' && app.get().status?.main?.waysStale ? onSheet('ways', { what: 'renew' }) : onClose())} /> : null}
    </Sheet>
  );
}

// ---- Settings → File ----

// a 3.1 file: what it can't have, and the way to today's version
export function OldVersion({ onConvert }) {
  const th = useTheme();
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, minHeight: 50, paddingVertical: 7 }}>
      <View style={{ flex: 1, minWidth: 0 }}>
        <Text style={{ fontSize: 13, color: th.text }}>{t('passwords.file.v31')}</Text>
        <Text style={{ fontSize: 11, color: th.textDim, lineHeight: 15 }}>{t('passwords.file.v31Hint')}</Text>
      </View>
      <Button small label={t('passwords.file.convertDots')} onClick={onConvert} />
    </View>
  );
}

export function FileTab({ onSheet, first = null }) {
  const th = useTheme();
  const st = useStore(app);
  const m = st.status?.main || {};
  const place = m.place || {};
  const kdbx = isKdbx(st), old = place.old;
  const [move, setMove] = useState(null);
  const [leave, setLeave] = useState(false);
  const [busy, setBusy] = useState(false);
  const [err, setErr] = useState('');
  const [sure, setSure] = useState(first);        // 'back' | 'delete' | 'to4'
  const run = async (fn) => { setBusy(true); setErr(''); try { await fn(); } catch (e) { setErr(errorText(e.code)); } setBusy(false); };
  const pick = (kind, then) => { setErr(''); try { const p = kind === 'save' ? askPlace('save', place.name || (kdbx ? suggestedName() : 'contrasenas.lvault')) : askPlace('open'); if (p) then(p); } catch (e) { setErr(errorText(e.code)); } };
  return (
    <View style={{ gap: 12 }}>
      <Group>
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, flexWrap: 'wrap', minHeight: 50, paddingVertical: 7 }}>
          <Glyph kind="drive" size={16} color={th.accent} />
          <View style={{ flexGrow: 1, flexShrink: 1, flexBasis: 180, minWidth: 0 }}>
            <Text style={{ fontSize: 13, color: th.text, whiteSpace: 'nowrap', textOverflow: 'ellipsis' }}>{place.name || t('passwords.file.own')}</Text>
            <Text style={{ fontSize: 11, color: th.textDim, whiteSpace: 'nowrap', textOverflow: 'ellipsis' }}>{place.folder || t('passwords.file.ownHint')}</Text>
          </View>
          <Button small label={t('passwords.file.move')} onClick={() => pick('save', setMove)} />
          {several(st) ? null : <Button small label={t('passwords.file.other')} onClick={() => { setErr(''); try { openAnother(kdbx, onSheet); } catch (e) { setErr(errorText(e.code)); } }} />}
          {kdbx ? <Button small label={t('passwords.file.joinDots')} onClick={() => joinCopy()} /> : null}
        </View>
        {kdbx && m.v3 ? <OldVersion onConvert={() => setSure('to4')} /> : null}
        {kdbx && !m.v3 ? (
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, minHeight: 50, paddingVertical: 7 }}>
            <View style={{ flex: 1, minWidth: 0 }}>
              <Text style={{ fontSize: 13, color: th.text }}>{t('passwords.file.work')}</Text>
              <Text style={{ fontSize: 11, color: th.textDim, lineHeight: 15 }}>{m.kdf?.alg === 'aes' ? t('passwords.file.workOld') : t('passwords.file.workNow', { m: Math.round(m.kdf?.mib || 0), t: m.kdf?.passes || 0 })}</Text>
            </View>
            <Button small label={(m.kdf?.mib || 0) >= 200 ? t('passwords.file.workPhones') : t('passwords.file.workComputers')}
              onClick={() => run(async () => { await req('vault-kdf', { level: (m.kdf?.mib || 0) >= 200 ? 'all' : 'computers' }); await refreshStatus(); })} />
          </View>
        ) : null}
      </Group>
      {move ? (
        <View style={{ gap: 10, padding: 14, borderRadius: 10, border: `1px solid ${th.separator}` }}>
          <Text style={{ fontSize: 13, fontWeight: 600, color: th.text }}>{t('passwords.file.moveTo', { name: move.name, folder: move.folder })}</Text>
          <PlaceNotes place={move} />
          <RadioGroup value={leave} onChange={setLeave} options={[[false, t('passwords.file.moveGone')], [true, t('passwords.file.moveLeave')]]} />
          <View style={{ flexDirection: 'row', gap: 8, justifyContent: 'flex-end' }}>
            <Button label={t('passwords.cancel')} onClick={() => setMove(null)} />
            <Button primary label={busy ? t('passwords.saving') : t('passwords.file.moveButton')} onClick={() => run(async () => { await req('place-move', { to: move.token, leave }); setMove(null); await refreshStatus(); toast(t('passwords.file.moved')); })} />
          </View>
        </View>
      ) : null}
      {!kdbx ? (
        <Group>
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, minHeight: 56 }}>
            <View style={{ flex: 1, minWidth: 0, gap: 2 }}>
              <Text style={{ fontSize: 13, color: th.text }}>{t('passwords.file.convert')}</Text>
              <Text style={{ fontSize: 11, color: th.textDim, lineHeight: 15 }}>{t('passwords.file.convertHint')}</Text>
            </View>
            <Button small label={t('passwords.file.convertDots')} onClick={() => onSheet('convert')} />
          </View>
        </Group>
      ) : null}
      {old ? (
        <Group>
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, minHeight: 56, paddingVertical: 7 }}>
            <View style={{ flex: 1, minWidth: 0, gap: 2 }}>
              <Text style={{ fontSize: 13, color: th.text }}>{t('passwords.file.before', { date: formatDate(new Date(old.date * 1000)) })}</Text>
              <Text style={{ fontSize: 11, color: th.textDim, lineHeight: 15 }}>{t(old.made ? 'passwords.file.beforeHint' : 'passwords.file.beforeUnsure')}</Text>
            </View>
            <Button small label={t('passwords.file.goBack')} onClick={() => setSure('back')} />
            {old.made ? <Button small destructive label={t('passwords.file.delete')} onClick={() => setSure('delete')} /> : null}
          </View>
        </Group>
      ) : null}
      {sure ? (
        <View style={{ gap: 10, padding: 14, borderRadius: 10, border: `1px solid ${th.separator}` }}>
          <Hint>{t(sure === 'back' && !old?.made ? 'passwords.file.sure.backOther' : `passwords.file.sure.${sure}`)}</Hint>
          <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 8, justifyContent: 'flex-end' }}>
            <Button label={t('passwords.cancel')} onClick={() => setSure(null)} />
            {sure === 'back' ? <Button primary={!old?.made} label={t('passwords.file.backAsWas')} onClick={() => run(async () => { await req('place-back'); await refreshStatus(); })} /> : null}
            {sure === 'back' ? (old?.made ? <Button primary label={t('passwords.file.backWith')} onClick={() => onSheet('back')} /> : null)
              : sure === 'to4' ? <Button primary label={busy ? t('passwords.saving') : t('passwords.file.convertDots')} onClick={() => run(async () => { await req('vault-to4'); setSure(null); await refreshStatus(); })} />
              : <Button destructive label={t('passwords.file.delete')} onClick={() => run(async () => { await req('old-delete'); setSure(null); await refreshStatus(); })} />}
          </View>
        </View>
      ) : null}
      <Err>{err}</Err>
    </View>
  );
}

// ---- the keys that stay: each is touched (or its file given) ----

// The name a key has in this vault; its day, or its day and time, when that name isn't enough to tell which one it is; and whether it is the one that is plugged in (mine)
const keyName = (s) => `${t(`passwords.method.${s.type === 'both' ? 'fido' : s.type}`)}${s.label ? ` · ${s.label}` : ''}`;
const keyShort = (s) => s.label || t('passwords.method.fido');           // where all of them are security keys
const keyDate = (s, all) => (all.some((o) => o.id !== s.id && keyShort(o) === keyShort(s)) ? addedAt(s, all, keyShort) : '');
const keyNote = (s, all, mine) => [keyDate(s, all), mine.includes(s.id) ? t('passwords.key.now') : ''].filter(Boolean).join(' · ');

// Those of a vault that needs both, when it changes and goes on needing them: they go on opening it without being here (docs/PASSWORDS-KDBX.md 4.4). One that
// was lost is left out, by its name; one that this computer can't check has to be touched, or left out. tried: the ones touched, which are tried with the new password
function StayKeys({ keys, kept, made, outs, tried = [], mine = [], onOut }) {
  const th = useTheme(), gone = keys.filter((s) => outs.includes(s.id));
  return (
    <View style={{ gap: 8 }}>
      <Text style={{ fontSize: 12, fontWeight: 600, color: th.textDim }}>{t('passwords.file.others.title')}</Text>
      <Hint>{t('passwords.file.others.why')}</Hint>
      <Group>
        {keys.map((s) => {
          const no = outs.includes(s.id), under = [keyNote(s, keys, mine), !no && !s.stays && !kept.includes(s.id) ? t('passwords.file.others.touch') : !no && tried.includes(s.id) ? t('passwords.both.willTry') : ''].filter(Boolean).join(' · ');
          return (
            <View key={s.id} style={{ flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: 10, minHeight: 44, paddingTop: 6, paddingBottom: 6 }}>
              <Glyph kind="key" size={15} color={no ? th.textDim : GREEN} />
              <View style={{ flexGrow: 1, flexShrink: 1, flexBasis: 150, minWidth: 0 }}>
                <Text style={{ fontSize: 13, color: no ? th.textDim : th.text, whiteSpace: 'nowrap', textOverflow: 'ellipsis', textAlign: 'start' }}>{keyShort(s)}</Text>
                {under ? <Text style={{ fontSize: 11, color: !no && !s.stays && !kept.includes(s.id) ? ORANGE : th.textDim }}>{under}</Text> : null}
              </View>
              <Segmented appearance="neutral" options={[['stays', t('passwords.file.others.stays')], ['out', t('passwords.file.others.out')]]} value={no ? 'out' : 'stays'} onChange={(v) => onOut(s.id, v === 'out')} />
            </View>
          );
        })}
        {Array.from({ length: made }, (_, i) => (
          <View key={`n${i}`} style={{ flexDirection: 'row', alignItems: 'center', gap: 10, minHeight: 44 }}>
            <Glyph kind="key" size={15} color={GREEN} />
            <Text style={{ flex: 1, minWidth: 0, fontSize: 13, color: th.text, textAlign: 'start' }}>{t('passwords.method.fido')}</Text>
            <Text style={{ fontSize: 12, color: GREEN }}>{t('passwords.both.added')}</Text>
          </View>
        ))}
      </Group>
      {gone.length ? <Warning tone="orange">{`${gone.map(keyShort).join(', ')}: ${t('passwords.file.others.outWhy')}`}</Warning> : null}
    </View>
  );
}

// removing: false when they open a new file and nothing is taken off. both: from now on they go with the password, so a key file has no place; and one can be made here
// for it, that goes in with the change. rest: how many go on opening it without being touched; outs: the ones left out (StayKeys). tries: the ones that
// stay and that nobody has touched, when one of them could be tried with the new password: it is offered, or asked for (must). onKept(id, isNew)
function KeepKeys({ keys, kept, onKept, onErr, removing = true, both = false, made = 0, rest = 0, outs, tries = [], must = false, mine = [] }) {
  const th = useTheme();
  const st = useStore(app);
  const [picking, setPicking] = useState(false);
  const [busy, setBusy] = useState(false);
  const [last, setLast] = useState({ turn: -1, error: '' });       // the key just used: another one is asked for, until one comes or goes
  const isKey = (s) => s.type === 'fido' || s.type === 'both', left = keys.filter((s) => !kept.includes(s.id));
  const fido = left.some(isKey), file = !both && left.some((s) => s.type === 'keyfile');
  const [fresh, setFresh] = useState(false);
  const [asked, setAsked] = useState(false), trying = !fido && !fresh && tries.length > 0 && (asked || must);
  const making = both && (fresh || (!fido && !kept.length && !made && !rest));      // with none that stays, one is made
  const more = fido || making || trying, ones = trying ? tries : left;
  const k = useVaultKey({ on: more, use: making ? 'make' : 'open', wants: wantsPin(ones, ones.some((s) => s.type === 'both') ? 'both' : 'fido'), hold: busy, error: last.error, other: (key) => key.at === 'one' && last.turn === key.turn });
  const add = async (type, f) => {
    if (busy) return;
    setBusy(true); onErr(''); setLast((l) => ({ ...l, error: '' }));
    app.set((s) => ({ ...s, touch: false, kept: '' }));
    try {
      const args = { method: type, ...(type === 'fido' && making ? { new: true, label: '' } : null), ...(outs?.length ? { out: outs.join(',') } : null) }, fields = {};
      let files;
      if (type === 'fido') await k.give(fields, args); else files = fileReq([f, 'r']);
      const r = Object.values(fields).some((h) => h > 0) ? await reqSecret('vault.slot-add', fields, args, files) : await req('slot-add', args, files);
      if (type === 'fido') { setLast({ turn: k.key.turn, error: '' }); setFresh(false); setAsked(false); }
      onKept(r.slot, making && type === 'fido');
    } catch (e) { onErr(errorText(e.code)); setLast((l) => ({ ...l, error: e.code })); }
    k.clear();
    app.set((s) => ({ ...s, touch: false }));
    setBusy(false);
  };
  const Line = ({ on, icon, children, end }) => (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, minHeight: 40 }}>
      <Glyph kind={icon} size={15} color={on ? GREEN : th.textDim} />
      <Text style={{ flex: 1, minWidth: 0, fontSize: 13, color: th.text, whiteSpace: 'nowrap', textOverflow: 'ellipsis', textAlign: 'start' }}>{children}</Text>
      <Text style={{ fontSize: 12, color: on ? GREEN : th.textDim }}>{end}</Text>
    </View>
  );
  return (
    <View style={{ gap: 8 }}>
      {!outs && removing && keys.length ? <Hint>{t(both ? 'passwords.both.keep' : 'passwords.file.keepHint')}</Hint> : null}
      {!outs && (keys.length || made) ? <Group>
        {keys.map((s) => <Line key={s.id} on={kept.includes(s.id)} icon={isKey(s) ? 'key' : 'drive'} end={kept.includes(s.id) ? t('passwords.file.stays') : removing ? t('passwords.file.goes') : ''}>{[keyName(s), keyNote(s, keys, mine)].filter(Boolean).join(' · ')}</Line>)}
        {Array.from({ length: made }, (_, i) => <Line key={`n${i}`} on icon="key" end={t('passwords.both.added')}>{t('passwords.method.fido')}</Line>)}
      </Group> : null}
      <KeyKept />
      {more ? <VaultKey k={k} both={both} busy={busy && !!st.touch} onSubmit={() => k.ready && add('fido')} /> : null}
      <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 8 }}>
        {more ? <Button small disabled={!busy && !k.ready} label={busy && st.touch ? t('passwords.fido.touchShort') : busy ? t('passwords.fido.insertShort') : t(making ? 'passwords.both.addThis' : 'passwords.file.touchOne')} onClick={() => add('fido')} /> : null}
        {tries.length && !fido && !fresh && !must ? <Button small label={t(trying ? 'passwords.cancel' : 'passwords.both.try')} onClick={() => { if (!busy) { onErr(''); setAsked(!trying); } }} /> : null}
        {both && !trying && (fido || !making || fresh) ? <Button small label={t(fresh ? 'passwords.cancel' : 'passwords.both.addNew')} onClick={() => { if (!busy) setFresh(!fresh); }} /> : null}
        {file ? <Button small label={t('passwords.unlock.chooseKeyfile')} onClick={() => !busy && setPicking(true)} /> : null}
      </View>
      {picking && <FilePicker title={t('passwords.unlock.chooseKeyfile')} onClose={() => setPicking(false)} onPick={(p) => { setPicking(false); add('keyfile', p); }} />}
    </View>
  );
}

// ---- changing how a .kdbx opens ----
// what: 'password' | 'passkey' | 'del' (slot) | 'recovery' | 'renew' (the password changed in another program: another ring key,
// the keys touched again, a new recovery key) | 'fido' | 'keyfile' (added) | 'both' (from now on it asks for the password and a key, together:
// docs/PASSWORDS-KDBX.md 4.4) | 'single' (no longer)
export function WaysSheet({ what, slot, onClose }) {
  const st = useStore(app);
  const m = st.status?.main || {};
  const adds = what === 'fido' || what === 'keyfile';
  const [was] = useState(!!m.both);
  const to = what === 'both' || (was && what !== 'single'), begins = what === 'both' || what === 'single' || (what === 'renew' && was);
  const keys = adds ? [] : (m.slots || []).filter((s) => !s.main && s.type !== 'recovery' && s.id !== slot?.id);
  // the vault's password changed in another program: they have just typed it (vkdbx.c), and nothing else is asked
  const [proved, setProved] = useState(what === 'renew' && !!m.proved);
  const [byRec, setByRec] = useState(false);       // with the recovery key: no key of the vault has answered
  const [must, setMust] = useState(false);         // and lord-vault wants one to ("need-key")
  const [change, setChange] = useState(false);     // and a new password in the same step
  const [why, setWhy] = useState(what === 'recovery' ? '' : 'lost');
  const how = begins ? 'password' : change ? (m.mainKey === 'passkey' ? 'passkey' : 'password') : what;
  const [kept, setKept] = useState([]);
  const [made, setMade] = useState(0);
  const [outs, setOuts] = useState([]);
  // it needed both and goes on needing them, with the password this computer knows: the keys that aren't here go on working
  const staying = was && to && !adds && what !== 'both' && what !== 'renew' && !m.waysStale;
  const need = keys.filter((s) => !s.stays && !kept.includes(s.id) && !outs.includes(s.id)), rest = keys.filter((s) => s.stays && !outs.includes(s.id)).length;
  const pw = usePassword(PLAIN), pw2 = usePassword(PLAIN);
  const [path, setPath] = useState('');
  const [picking, setPicking] = useState(false);
  const [rec, setRec] = useState(null);
  const [now, setNow] = useState([]);              // the keys that open it after the change
  const [said, setSaid] = useState(false);         // a key was added, and it isn't what it should be: said before it closes
  const [busy, setBusy] = useState(false);
  const [err, setErr] = useState('');
  const [last, setLast] = useState('');
  const k = useVaultKey({ on: proved && what === 'fido', use: 'make', hold: busy, error: last });
  const mine = useKeyRows({ on: proved && !adds, slots: keys });
  const prepared = async () => {
    setProved(true); setKept([]); setMade(0);
    if (!adds) await req('prepare', { what: 'change', slot: slot?.id || '', ...(begins || staying ? { both: to } : null) }).catch((e) => setErr(errorText(e.code)));
  };
  // The file's own key is made from the password: a key that is replaced or taken off still leads to it, with an earlier copy,
  // until the password changes (docs/PASSWORDS-KDBX.md 4.3). Said here, and offered. Where both are needed it is made from the recovery key, and it changes with each of these
  const offers = !begins && (what === 'recovery' || what === 'del') && m.mainKey !== 'recovery', leaves = offers && !change;
  const close = () => { pw.clear(); pw2.clear(); k.clear(); req('prepare', { what: '' }).catch(() => {}); onClose(); };
  const cancel = busy ? undefined : close;               // what is being written, or asked of a key, ends first
  const typed = how === 'password' || how === 'passkey', makes = how === 'passkey' || how === 'keyfile';
  useEffect(() => { if (proved) prepared(); }, []);
  const out = staying && outs.length ? { out: outs.join(',') } : null;
  // it asks for a key from now on, and none has been shown; or there is one that has to be touched, or left out
  const noKey = staying && (typed || keys.length) ? !!need.length || (!rest && !made && !kept.some((id) => !outs.includes(id))) : to && typed && !kept.length && !made;
  // None of the ones that stay has been here with the new password: one is offered to be tried, and what it means is said before saving
  const untried = staying && typed && (byRec || must) && !made && !kept.some((id) => !outs.includes(id)), tries = untried ? keys.filter((s) => s.stays && !outs.includes(s.id)) : [];
  const go = async () => {
    if (busy || noKey || (untried && must) || (what === 'fido' && !k.ready)) return;
    setErr(''); setLast('');
    if (typed && (pw.chars < 8 || !samePasswords(pw, pw2))) { setErr(pw.chars < 8 ? t('passwords.create.short') : t('passwords.create.mismatch')); return; }
    if (makes && !path) { setErr(t('passwords.create.needKeyPath')); return; }
    setBusy(true);
    if (what === 'fido') app.set((s) => ({ ...s, touch: false, kept: '' }));
    try {
      let r;
      if (how === 'del') r = await req('slot-del', { slot: slot.id, ...out });
      else if (how === 'recovery' || how === 'renew') r = await req('recovery-new', { ...out });
      else if (to && typed || what === 'single') r = pw.native ? await reqSecret('vault.password-change', { password: pw.take(), repeat: pw2.take() }, { ...out }) : await req('password-change', { password: pw.text, ...out });
      else {
        const args = { method: how, label: '' }, fields = {};
        if (makes) args.newkey = true;
        if (typed) { if (pw.native) { fields.password = pw.take(); fields.repeat = pw2.take(); } else args.password = pw.text; }
        if (how === 'fido') await k.give(fields, args);
        const files = makes ? fileReq([path, 'w']) : undefined;
        r = Object.values(fields).some((h) => h > 0) ? await reqSecret('vault.slot-add', fields, args, files) : await req('slot-add', args, files);
      }
      await refreshStatus();
      if (r.recovery) { setNow(staying ? (app.get().status?.main?.slots || []).filter((s) => s.type === 'both').map(keyShort) : []); setRec(r.recovery); }
      else if (what === 'fido' && pinKeptText(app.get().kept)) setSaid(true);
      else { toast(t(what === 'del' ? 'passwords.set.removed' : 'passwords.set.added')); onClose(); }
    } catch (e) { setErr(e.code === 'mismatch' ? t('passwords.create.mismatch') : errorText(e.code)); setLast(e.code); if (e.code === 'prove') { setProved(false); setKept([]); setMade(0); }
      if (e.code === 'need-key') setMust(true);
      // the one that is left out can't confirm: they show another one, and what they chose stays. The ways aren't the ones they saw: they choose again, from what there is
      if (e.code === 'key-out') { if (outs.length === 1) setErr(`${keyShort(keys.find((s) => s.id === outs[0]) || {})}: ${errorText(e.code)}`); setProved(false); }
      if (e.code === 'changed-now' || e.code === 'keys-away') { if (e.code === 'changed-now') { setOuts([]); setKept([]); } await refreshStatus().catch(() => {}); }
      pw.clear(); pw2.clear(); k.clear(); setPath(''); }
    app.set((s) => ({ ...s, touch: false }));
    setBusy(false);
  };
  const seen = () => { req('recovery-seen').then(refreshStatus).catch(() => {}); onClose(); };
  if (rec) return <Sheet title={t('passwords.recovery.title')} width={600}><RecoveryView code={rec} both={to} now={now} onDone={seen} /></Sheet>;
  if (said) return <Sheet title={t('passwords.set.added')} onClose={onClose} esc={onClose} width={440} footer={[<Button key="g" primary label={t('passwords.close')} onClick={onClose} />]}><KeyKept /></Sheet>;
  const title = what === 'del' ? t('passwords.file.takeOff') : what === 'recovery' ? t('safes.cfg.recovery.new.title') : what === 'renew' ? t('passwords.file.renewTitle')
    : what === 'both' || what === 'single' ? t(`passwords.both.${what === 'both' ? 'begin' : 'end'}Title`) : t(`passwords.set.adding.${what === 'password' ? 'change' : what}`);
  const R = (n) => t(`passwords.key.new.${n}`), made0 = (m.slots || []).find((s) => s.type === 'recovery')?.created;
  // what this is about, before they are asked for anything
  if (what === 'recovery' && !why) {
    return (
      <Sheet title={title} onClose={onClose} esc={onClose} width={520} footer={[<Button key="c" label={t('passwords.cancel')} onClick={onClose} />]}>
        {made0 ? <RecoveryDates rows={[[t('safes.cfg.recovery.made'), formatDate(new Date(made0 * 1000))]]} /> : null}
        <RecoveryReason value={why} onChange={(x) => { setWhy(x); if (x === 'seen' && m.mainKey !== 'recovery') setChange(true); }} texts={{ title: t('safes.cfg.recovery.why'), lost: t('safes.cfg.recovery.lostIt'), lostWhat: R('lost'), seen: t('safes.cfg.recovery.seen'), seenWhat: R(m.mainKey === 'recovery' ? 'seenBoth' : 'seen') }} />
      </Sheet>
    );
  }
  // with both, the key and the password are shown together; the recovery key alone is enough only to put another password (vkdbx.c "need-both")
  const ask = was && !m.waysStale && !typed ? ['both'] : undefined;
  return (
    <Sheet title={title} onClose={cancel} esc={cancel} width={520} footer={proved ? [
      <Button key="c" label={t('passwords.cancel')} onClick={cancel} />,
      <Button key="g" primary={what !== 'del'} destructive={what === 'del'} disabled={!busy && (noKey || (untried && must) || (what === 'fido' && !k.ready))} label={busy ? (st.touch ? t('passwords.fido.touchShort') : t('passwords.saving')) : what === 'del' ? t('passwords.set.remove') : t('passwords.save')} onClick={go} />] : null}>
      {proved ? null : what === 'both' ? <><Hint>{t('passwords.create.about.both')}</Hint><BothNote /></> : what === 'single' ? <Hint>{t('passwords.both.endHint')}</Hint> : null}
      {!proved ? <><Hint>{t(what === 'del' && was ? 'passwords.both.delWith' : 'passwords.file.proveHint')}</Hint><UnlockForm prep={{ what: 'prove' }} methods={ask} without={what === 'del' ? slot?.id : undefined} button={t('passwords.file.continue')} onCancel={close} onDone={(r) => { setErr(''); setMust(false); setByRec(r.method === 'recovery'); prepared(); }} />{err ? <Err>{err}</Err> : null}</> : <>
        {staying && (keys.length || made) ? <StayKeys keys={keys} mine={mine} kept={kept} made={made} outs={outs} tried={typed ? kept : []} onOut={(id, no) => setOuts((l) => (no ? [...l.filter((o) => o !== id), id] : l.filter((o) => o !== id)))} /> : null}
        {staying ? (!typed && !keys.length ? null : <KeepKeys both keys={need} kept={[]} made={made} rest={rest + kept.length} outs={outs} tries={tries} must={must} onKept={(id, isNew) => (isNew ? setMade((n) => n + 1) : setKept((l) => [...l, id]))} onErr={setErr} />)
          : !adds && (keys.length || to) && !(to && !typed && !keys.length) ? <KeepKeys both={to} keys={keys} mine={mine} kept={kept} made={made} onKept={(id, isNew) => (isNew ? setMade((n) => n + 1) : setKept((l) => [...l, id]))} onErr={setErr} /> : null}
        {typed ? <>
          {begins ? <Hint>{t(what === 'single' ? 'passwords.both.endPassword' : 'passwords.both.password')}</Hint> : null}
          <PasswordField field={pw} autoFocus={!to} placeholder={t('passwords.create.password')} /><PasswordField field={pw2} placeholder={t('passwords.create.repeat')} onSubmit={go} /></> : null}
        {makes ? (
          <View style={{ flexDirection: 'row', gap: 8, alignItems: 'center' }}>
            <Text style={{ flex: 1, minWidth: 0, fontSize: 12, whiteSpace: 'nowrap', textOverflow: 'ellipsis' }}>{fileName(path) || t('passwords.create.keyWhere')}</Text>
            <Button small label={t('passwords.create.chooseKeyPath')} onClick={() => setPicking(true)} />
          </View>
        ) : null}
        {what === 'fido' ? <VaultKey k={k} both={was} busy={busy && !!st.touch} autoFocus onSubmit={go} /> : null}
        {untried && !must ? <Warning tone="orange">{t('passwords.both.notTried')}</Warning> : null}
        {!adds ? <Warning tone="orange">{t(!leaves ? (was && !m.waysStale ? 'passwords.both.oldCopies' : 'passwords.file.oldCopies') : what === 'del' ? 'passwords.file.oldCopiesKey' : 'passwords.file.oldRecovery')}</Warning> : null}
        {offers ? <Check on={change} onChange={setChange} label={t('passwords.file.changeToo')} /> : null}
        <Err>{err}</Err>
      </>}
      {picking && <FilePicker save suggest="passwords.key" title={t('passwords.create.chooseKeyPath')} onClose={() => setPicking(false)} onPick={(p) => { setPath(p); setPicking(false); }} />}
    </Sheet>
  );
}

// ---- today's vault as a .kdbx ----
export function ConvertSheet({ onClose }) {
  const st = useStore(app);
  const [slots] = useState(() => st.status?.main?.slots || []);      // today's vault's: once converted, the status is the new one's
  const [place, setPlace, placeErr] = useSuggested(true);
  const [found, setFound] = useState(null);       // what there is, once prepared
  const [kept, setKept] = useState([]);
  const pw = usePassword(PLAIN), pw2 = usePassword(PLAIN);
  const [file, setFile] = useState('');
  const [picking, setPicking] = useState(false);
  const [busy, setBusy] = useState(false);
  const [err, setErr] = useState('');
  const [res, setRes] = useState(null);
  const [told, setTold] = useState(false);
  const type = slots.some((s) => s.type === 'password') ? 'password' : slots.some((s) => s.type === 'passkey') ? 'passkey' : 'new';
  // typed twice also for today's password: from a secret field the session takes vault.create only with its repeat (sec/brokersecret.c)
  const twice = type === 'new' || pw.native;
  const keys = slots.filter((s) => s.type === 'fido' || s.type === 'keyfile');
  const close = () => { pw.clear(); pw2.clear(); req('prepare', { what: '' }).catch(() => {}); onClose(); };
  const cancel = busy ? undefined : close;               // its recovery key is still to be shown
  const prepare = async () => {
    setErr('');
    if (!place) { setErr(placeErr || t('passwords.file.needPlace')); return; }
    try { setFound(await req('prepare', { what: 'convert', to: place.token, title: t('passwords.file.name'), names: vaultNames() })); } catch (e) { setErr(errorText(e.code)); }
  };
  const go = async () => {
    setErr('');
    if (type === 'new' && pw.chars < 8) { setErr(t('passwords.create.short')); return; }
    if (twice && !samePasswords(pw, pw2)) { setErr(t('passwords.create.mismatch')); return; }
    if (type === 'passkey' && !file) { setErr(t('passwords.unlock.needKeyfile')); return; }
    setBusy(true);
    try {
      const args = { method: type === 'passkey' ? 'passkey' : 'password' }, fields = {};
      if (pw.native) { fields.password = pw.take(); fields.repeat = pw2.take(); } else args.password = pw.text;
      const files = type === 'passkey' ? fileReq([file, 'r']) : undefined;
      setRes(pw.native ? await reqSecret('vault.create', fields, args, files) : await req('create', args, files));
      await refreshStatus();
    } catch (e) { setErr(e.where ? t('passwords.file.differs', { title: e.where }) : e.code === 'mismatch' ? t('passwords.create.mismatch') : errorText(e.code)); setFile(''); }
    pw.clear(); pw2.clear();
    setBusy(false);
  };
  if (res && !told) return <Sheet title={t('passwords.recovery.title')} onClose={() => setTold(true)} width={600}><RecoveryView code={res.recovery} onDone={() => { req('recovery-seen').then(refreshStatus).catch(() => {}); setTold(true); }} /></Sheet>;
  if (res) {
    const lost = keys.filter((k) => !kept.includes(k.id));
    return (
      <Sheet title={t('passwords.file.converted')} onClose={onClose} width={480} footer={[<Button key="g" primary label={t('passwords.close')} onClick={onClose} />]}>
        <Hint>{t('passwords.file.convertedHint', { items: res.items, atts: res.atts })}</Hint>
        {lost.length ? <Warning tone="orange">{t('passwords.file.addThem', { names: lost.map((k) => k.label || t(`passwords.method.${k.type}`)).join(', ') })}</Warning> : null}
        <Hint>{t('passwords.file.beforeHint')}</Hint>
      </Sheet>
    );
  }
  return (
    <Sheet title={t('passwords.file.convert')} onClose={cancel} esc={cancel} width={540} footer={[
      <Button key="c" label={t('passwords.cancel')} onClick={cancel} />,
      <Button key="g" primary label={busy ? t('passwords.file.converting') : found ? t('passwords.file.convertButton') : t('passwords.file.continue')} onClick={busy ? undefined : found ? go : prepare} />]}>
      <Hint>{t('passwords.file.convertAbout')}</Hint>
      {!found ? <PlaceChoice place={place} error={placeErr} onPlace={setPlace} /> : <>
        {found.big ? <Warning>{t('passwords.file.tooBig')}</Warning> : null}
        <Warning tone="orange">{t(keys.length ? 'passwords.file.convertKeys' : 'passwords.file.convertRecovery')}</Warning>
        {keys.length ? <KeepKeys removing={false} keys={keys} kept={kept} onKept={(id) => setKept((k) => [...k, id])} onErr={setErr} /> : null}
        <PasswordField field={pw} autoFocus placeholder={t(type === 'new' ? 'passwords.create.password' : 'passwords.unlock.password')} onSubmit={twice ? undefined : go} />
        {twice ? <PasswordField field={pw2} placeholder={t('passwords.create.repeat')} onSubmit={go} /> : null}
        {type === 'passkey' ? (
          <View style={{ flexDirection: 'row', gap: 8, alignItems: 'center' }}>
            <Text style={{ flex: 1, minWidth: 0, fontSize: 12 }}>{fileName(file) || t('passwords.unlock.noKeyfile')}</Text>
            <Button small label={t('passwords.unlock.chooseKeyfile')} onClick={() => setPicking(true)} />
          </View>
        ) : null}
      </>}
      <Err>{err}</Err>
      {picking && <FilePicker title={t('passwords.unlock.chooseKeyfile')} onClose={() => setPicking(false)} onPick={(p) => { setFile(p); setPicking(false); }} />}
    </Sheet>
  );
}

// once, for a vault of before: it can be a file of theirs. Never insisted on
export function OfferBar({ onSheet }) {
  const st = useStore(app);
  if (!placesOk() || isKdbx(st) || !st.status?.main?.unlocked || st.meta?.kdbxOffer) return null;
  const done = () => { const meta = { ...app.get().meta, kdbxOffer: 1 }; req('set-meta', { meta }).then(() => app.set((s) => ({ ...s, meta }))).catch(() => {}); };
  return (
    <Bar tone="#0a84ff" text={t('passwords.file.offer')}>
      <Button small label={t('passwords.file.offerLater')} onClick={done} />
      <Button small label={t('passwords.file.convertDots')} onClick={() => { done(); onSheet('convert'); }} />
    </Bar>
  );
}
