// VaultFile.jsx — the vault as a file of the person's (docs/PASSWORDS-KDBX.md): where a new one goes, the bars that say what is
// the matter with it, Settings → File (move, open another, convert today's vault and go back) and changing how it opens, which
// asks who is there, for a touch of each key to keep, and gives a new recovery key.
import { View, Text, useTheme, useStore, Button, PasswordField, usePassword, samePasswords, RadioGroup, t, formatDate, formatTime } from '@lordos/sdk';
import { useEffect, useState } from 'react';
import { app, req, reqSecret, PLAIN, refreshStatus, errorText, toast, askPlace, attachKey, isKdbx, placesOk, several, links } from './api.js';
import { vaultNames } from './templates.js';
import { Sheet, Hint, Warning, FilePicker, Group, RED, ORANGE, GREEN, Check, fileReq, fileName } from './ui.jsx';
import { VaultGlyph as Glyph } from '@lordos/sdk';
import { RecoveryView, UnlockForm } from './Lock.jsx';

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

export function Bar({ tone = ORANGE, text, children }) {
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
    ? <Button small label={t('passwords.file.ro.accept')} onClick={() => req('place-accept').then(refreshStatus).catch(() => {})} /> : null}</Bar>);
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
  if (m.waysStale) out.push(<Bar key="ws" text={t('passwords.file.waysStale')}><Button small label={t('passwords.file.renew')} onClick={() => onSheet('ways', { what: 'renew' })} /></Bar>);
  else if (m.recoveryNew) out.push(<Bar key="rn" text={t('passwords.file.recoveryNew')}><Button small label={t('passwords.set.newRecovery')} onClick={() => onSheet('ways', { what: 'recovery' })} /></Bar>);
  if (m.waysLost) out.push(<Bar key="wl" text={t('passwords.file.waysLost')} />);
  if (m.unmerged || m.strays) out.push(<Bar key="um" text={m.strays ? t('passwords.file.strays', { name: m.strays[0].name, date: formatDate(new Date(m.strays[0].date * 1000)) }) : t('passwords.file.unmerged')} />);
  if (m.leftover) out.push(<Bar key="lf" text={m.leftover < 0 ? t('passwords.file.leftUnknown') : t('passwords.file.leftover', { count: m.leftover })} />);
  if (m.mailkeysBad) out.push(<Bar key="mk" text={t('passwords.file.mailkeysBad')} />);
  if (m.mailkeysLost) out.push(<Bar key="ml" text={t('passwords.file.mailkeysLost')} />);
  return out.length ? <View>{out}</View> : null;
}

// another copy of the vault, that the person picks: what it has goes in this one, and the copy stays as it is
export async function joinCopy(what) {
  try {
    const p = what?.later ? null : askPlace('open');
    if (!what?.later && !p) return;
    const r = await req('place-join', p ? { to: p.token } : { later: true });
    toast(t(r.nothing ? 'passwords.file.joinNothing' : 'passwords.file.joined'));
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

// opening again with something else in mind: a password another program put, the later copy, another vault
export function OpenSheet({ kind, onClose, onSheet }) {
  const prep = kind === 'later' ? { what: 'copy', later: true } : kind.prep || { what: kind };
  const lockFirst = kind === 'later';
  const [ready, setReady] = useState(!lockFirst);
  useEffect(() => { if (lockFirst) req('lock').then(() => setReady(true)).catch(() => {}); }, []);
  const all = ['password', 'passkey', 'keyfile', 'fido', 'recovery'];
  return (
    <Sheet title={kind.title || t(`passwords.file.sheet.${kind}`)} onClose={() => { req('prepare', { what: '' }).catch(() => {}); if (lockFirst) refreshStatus(); onClose(); }} width={440}>
      <Hint>{kind.hint || t(`passwords.file.sheetHint.${kind}`)}</Hint>
      {ready ? <UnlockForm sheet prep={prep} methods={kind === 'rekey' ? all.slice(0, 3) : all} button={t('passwords.file.open')} onDone={() => (kind === 'rekey' && app.get().status?.main?.waysStale ? onSheet('ways', { what: 'renew' }) : onClose())} /> : null}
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
              <Text style={{ fontSize: 11, color: th.textDim, lineHeight: 15 }}>{t('passwords.file.beforeHint')}</Text>
            </View>
            <Button small label={t('passwords.file.goBack')} onClick={() => setSure('back')} />
            <Button small destructive label={t('passwords.file.delete')} onClick={() => setSure('delete')} />
          </View>
        </Group>
      ) : null}
      {sure ? (
        <View style={{ gap: 10, padding: 14, borderRadius: 10, border: `1px solid ${th.separator}` }}>
          <Hint>{t(`passwords.file.sure.${sure}`)}</Hint>
          <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 8, justifyContent: 'flex-end' }}>
            <Button label={t('passwords.cancel')} onClick={() => setSure(null)} />
            {sure === 'back' ? <Button label={t('passwords.file.backAsWas')} onClick={() => run(async () => { await req('place-back'); await refreshStatus(); })} /> : null}
            {sure === 'back' ? <Button primary label={t('passwords.file.backWith')} onClick={() => onSheet('back')} />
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

function KeepKeys({ keys, kept, onKept, onErr, removing = true }) {      // removing: false when they open a new file and nothing is taken off
  const th = useTheme();
  const st = useStore(app);
  const pin = usePassword(PLAIN);
  const [picking, setPicking] = useState(false);
  const [busy, setBusy] = useState(false);
  const add = async (type, file) => {
    setBusy(true); onErr('');
    try {
      const args = { method: type }, fields = {};
      let files;
      if (type === 'fido') { await attachKey(); if (pin.filled) { if (pin.native) fields.pin = pin.take(); else args.pin = pin.text; } } else files = fileReq([file, 'r']);
      const r = Object.values(fields).some((h) => h > 0) ? await reqSecret('vault.slot-add', fields, args, files) : await req('slot-add', args, files);
      onKept(r.slot);
    } catch (e) { onErr(errorText(e.code)); }
    pin.clear();
    app.set((s) => ({ ...s, touch: false }));
    setBusy(false);
  };
  const fido = keys.some((k) => k.type === 'fido' && !kept.includes(k.id)), file = keys.some((k) => k.type === 'keyfile' && !kept.includes(k.id));
  return (
    <View style={{ gap: 8 }}>
      {removing ? <Hint>{t('passwords.file.keepHint')}</Hint> : null}
      <Group>{keys.map((k) => (
        <View key={k.id} style={{ flexDirection: 'row', alignItems: 'center', gap: 10, minHeight: 40 }}>
          <Glyph kind={k.type === 'fido' ? 'key' : 'drive'} size={15} color={kept.includes(k.id) ? GREEN : th.textDim} />
          <Text style={{ flex: 1, minWidth: 0, fontSize: 13, color: th.text, whiteSpace: 'nowrap', textOverflow: 'ellipsis' }}>{t(`passwords.method.${k.type}`)}{k.label ? ` · ${k.label}` : ''}</Text>
          <Text style={{ fontSize: 12, color: kept.includes(k.id) ? GREEN : th.textDim }}>{kept.includes(k.id) ? t('passwords.file.stays') : removing ? t('passwords.file.goes') : ''}</Text>
        </View>
      ))}</Group>
      {fido ? <PasswordField field={pin} placeholder={t('passwords.fido.pinOptional')} /> : null}
      <View style={{ flexDirection: 'row', gap: 8 }}>
        {fido ? <Button small label={busy && st.touch ? t('passwords.fido.touchShort') : busy ? t('passwords.fido.insertShort') : t('passwords.file.touchOne')} onClick={() => !busy && add('fido')} /> : null}
        {file ? <Button small label={t('passwords.unlock.chooseKeyfile')} onClick={() => !busy && setPicking(true)} /> : null}
      </View>
      {picking && <FilePicker title={t('passwords.unlock.chooseKeyfile')} onClose={() => setPicking(false)} onPick={(p) => { setPicking(false); add('keyfile', p); }} />}
    </View>
  );
}

// ---- changing how a .kdbx opens ----
// what: 'password' | 'passkey' | 'del' (slot) | 'recovery' | 'renew' (the password changed in another program: another ring key,
// the keys touched again, a new recovery key) | 'fido' | 'keyfile' (added)
export function WaysSheet({ what, slot, onClose }) {
  const st = useStore(app);
  const m = st.status?.main || {};
  const adds = what === 'fido' || what === 'keyfile';
  const keys = adds ? [] : (m.slots || []).filter((s) => !s.main && s.type !== 'recovery' && s.id !== slot?.id);
  // the vault's password changed in another program: they have just typed it (vkdbx.c), and nothing else is asked
  const [proved, setProved] = useState(what === 'renew' && !!m.proved);
  const [change, setChange] = useState(false);     // and a new password in the same step
  const how = change ? (m.mainKey === 'passkey' ? 'passkey' : 'password') : what;
  const [kept, setKept] = useState([]);
  const pw = usePassword(PLAIN), pw2 = usePassword(PLAIN), pin = usePassword(PLAIN);
  const [path, setPath] = useState('');
  const [picking, setPicking] = useState(false);
  const [rec, setRec] = useState(null);
  const [busy, setBusy] = useState(false);
  const [err, setErr] = useState('');
  const prepared = async () => { setProved(true); if (!adds) await req('prepare', { what: 'change', slot: slot?.id || '' }).catch((e) => setErr(errorText(e.code))); };
  // The file's own key is made from the password: a key that is replaced or taken off still leads to it, with an earlier copy,
  // until the password changes (docs/PASSWORDS-KDBX.md 4.3). Said here, and offered
  const offers = (what === 'recovery' || what === 'del') && m.mainKey !== 'recovery', leaves = offers && !change;
  const close = () => { req('prepare', { what: '' }).catch(() => {}); onClose(); };
  const typed = how === 'password' || how === 'passkey', makes = how === 'passkey' || how === 'keyfile';
  useEffect(() => { if (proved) prepared(); }, []);
  const go = async () => {
    setErr('');
    if (typed && (pw.chars < 8 || !samePasswords(pw, pw2))) { setErr(pw.chars < 8 ? t('passwords.create.short') : t('passwords.create.mismatch')); return; }
    if (makes && !path) { setErr(t('passwords.create.needKeyPath')); return; }
    setBusy(true);
    try {
      let r;
      if (how === 'del') r = await req('slot-del', { slot: slot.id });
      else if (how === 'recovery' || how === 'renew') r = await req('recovery-new');
      else {
        const args = { method: how, label: '' }, fields = {};
        if (makes) args.newkey = true;
        if (typed) { if (pw.native) { fields.password = pw.take(); fields.repeat = pw2.take(); } else args.password = pw.text; }
        if (how === 'fido') { await attachKey(); if (pin.filled) { if (pin.native) fields.pin = pin.take(); else args.pin = pin.text; } }
        const files = makes ? fileReq([path, 'w']) : undefined;
        r = Object.values(fields).some((h) => h > 0) ? await reqSecret('vault.slot-add', fields, args, files) : await req('slot-add', args, files);
      }
      await refreshStatus();
      if (r.recovery) setRec(r.recovery); else { toast(t('passwords.set.added')); onClose(); }
    } catch (e) { setErr(e.code === 'mismatch' ? t('passwords.create.mismatch') : errorText(e.code)); if (e.code === 'prove') setProved(false); pw.clear(); pw2.clear(); pin.clear(); setPath(''); }
    app.set((s) => ({ ...s, touch: false }));
    setBusy(false);
  };
  const seen = () => { req('recovery-seen').then(refreshStatus).catch(() => {}); onClose(); };
  if (rec) return <Sheet title={t('passwords.recovery.title')} onClose={seen} width={600}><RecoveryView code={rec} onDone={seen} /></Sheet>;
  const title = what === 'del' ? t('passwords.file.takeOff') : what === 'recovery' ? t('passwords.set.newRecovery') : what === 'renew' ? t('passwords.file.renewTitle') : t(`passwords.set.adding.${what === 'password' ? 'change' : what}`);
  return (
    <Sheet title={title} onClose={close} width={520} footer={proved ? [
      <Button key="c" label={t('passwords.cancel')} onClick={close} />,
      <Button key="g" primary={what !== 'del'} destructive={what === 'del'} label={busy ? (st.touch ? t('passwords.fido.touchShort') : t('passwords.saving')) : what === 'del' ? t('passwords.set.remove') : t('passwords.save')} onClick={busy ? undefined : go} />] : null}>
      {!proved ? <><Hint>{t('passwords.file.proveHint')}</Hint><UnlockForm sheet prep={{ what: 'prove' }} button={t('passwords.file.continue')} onDone={prepared} /></> : <>
        {typed ? <><PasswordField field={pw} autoFocus placeholder={t('passwords.create.password')} /><PasswordField field={pw2} placeholder={t('passwords.create.repeat')} /></> : null}
        {makes ? (
          <View style={{ flexDirection: 'row', gap: 8, alignItems: 'center' }}>
            <Text style={{ flex: 1, minWidth: 0, fontSize: 12, whiteSpace: 'nowrap', textOverflow: 'ellipsis' }}>{fileName(path) || t('passwords.create.keyWhere')}</Text>
            <Button small label={t('passwords.create.chooseKeyPath')} onClick={() => setPicking(true)} />
          </View>
        ) : null}
        {what === 'fido' ? <><Hint>{st.touch ? t('passwords.fido.touch') : t('passwords.fido.insertCreate')}</Hint><PasswordField field={pin} placeholder={t('passwords.fido.pinOptional')} /></> : null}
        {keys.length ? <KeepKeys keys={keys} kept={kept} onKept={(id) => setKept((k) => [...k, id])} onErr={setErr} /> : null}
        {!adds ? <Warning tone="orange">{t(!leaves ? 'passwords.file.oldCopies' : what === 'del' ? 'passwords.file.oldCopiesKey' : 'passwords.file.oldRecovery')}</Warning> : null}
        {offers ? <Check on={change} onChange={setChange} label={t('passwords.file.changeToo')} /> : null}
        {typed && links.of(st.cur).length ? <View style={{ flexDirection: 'row', alignItems: 'center', gap: 12 }}><View style={{ flex: 1 }}><Hint>{t('passwords.web.stay')}</Hint></View><Button small label={t('passwords.web.see')} onClick={() => { close(); app.set((s) => ({ ...s, view: 'browsers' })); }} /></View> : null}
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
  const [web] = useState(() => links.of(0).length > 0);              // browsers linked with it: they aren't with the new one
  const close = () => { req('prepare', { what: '' }).catch(() => {}); onClose(); };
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
        {web ? <Hint>{t('passwords.web.afterConvert')}</Hint> : null}
        <Hint>{t('passwords.file.beforeHint')}</Hint>
      </Sheet>
    );
  }
  return (
    <Sheet title={t('passwords.file.convert')} onClose={close} width={540} footer={[
      <Button key="c" label={t('passwords.cancel')} onClick={close} />,
      <Button key="g" primary label={busy ? t('passwords.file.converting') : found ? t('passwords.file.convertButton') : t('passwords.file.continue')} onClick={busy ? undefined : found ? go : prepare} />]}>
      <Hint>{t('passwords.file.convertAbout')}</Hint>
      {!found ? <PlaceChoice place={place} error={placeErr} onPlace={setPlace} /> : <>
        {found.big ? <Warning>{t('passwords.file.tooBig')}</Warning> : null}
        <Warning tone="orange">{t(keys.length ? 'passwords.file.convertKeys' : 'passwords.file.convertRecovery')}</Warning>
        {web ? <Warning tone="orange">{t('passwords.web.beforeConvert')}</Warning> : null}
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
