// Lock.jsx — creating the vault (choosing how it unlocks), unlocking it (password, key file,
// FIDO2 security key, password + key file, recovery key) and showing the recovery key to print
// or save. A centered column (360 px; 440 px for the forms with more choices), the padlock, a
// 22 px title, a neutral method switch and one primary button (docs/DESIGN.md).
// The passwords, the security key's PIN and the recovery key are typed into secret fields in the app's own process
// (PasswordField, docs/TEXT-INPUT-SECRET.md "Isolated apps"): the session takes the keys and builds the request for
// lord-vault from the fields; this code holds a count and a handle.
import { View, Text, useTheme, useStore, Button, usePassword, samePasswords, Segmented, Dropdown, print, fs, useNarrow, AskLess, LessWas, lessTitle, lessText, RecoveryKeyView, ScrollView, useMoreBelow, MoreBelow, useKeyboard, hasTextFocus, useOpenWays, MoreOptions, WayList, useAppWindow, wm, formatBytes, t } from '@lordos/sdk';
import * as React from 'react';
import { useEffect, useRef, useState } from 'react';
import { app, req, reqSecret, reqOf, reqSecretOf, PLAIN, refreshStatus, errorText, toast, appMode, placesOk, askPlace, curVault, vsheet, nextOffer, several, vaultOf, choose, shutVault } from './api.js';
import { VaultKey, KeyKept, useVaultKey, useKeyRows, wantsPin } from './Key.jsx';
import { vaultNames } from './templates.js';
import { PlaceChoice, useSuggested } from './VaultFile.jsx';
import { StrengthBar, Hint, Warning, FilePicker, Label, Sheet, RED, fileReq, fileName, PasswordField, useEscHere } from './ui.jsx';
import { Glyph } from './glyphs.jsx';
import { BackToAll, Badge, titleOf } from './Vaults.jsx';

// The padlock of the lock screens, in the app icon's colors; the shackle is a neutral gray that
// reads on light and dark backgrounds.
function Padlock({ size = 64, open }) {
  const th = useTheme();
  const shackle = th.mode === 'dark' ? 'rgba(235,235,245,0.62)' : '#a8a8b0';
  return (
    <View style={{ width: size, height: size * 1.04, alignItems: 'center', direction: 'ltr' }}>
      <View style={{ width: size * 0.5, height: size * 0.5, borderRadius: size * 0.25, border: `${Math.max(3, Math.round(size * 0.085))}px solid ${shackle}`,
        marginBottom: -size * 0.25, marginLeft: open ? size * 0.34 : 0 }} />
      <View style={{ width: size * 0.8, height: size * 0.56, borderRadius: size * 0.13, background: 'linear-gradient(180deg, #38c6d4, #1f6fd1)',
        alignItems: 'center', justifyContent: 'center', boxShadow: '0 4px 12px rgba(0,0,0,0.22)' }}>
        <View style={{ width: size * 0.12, height: size * 0.12, borderRadius: size * 0.06, backgroundColor: '#fff' }} />
        <View style={{ width: size * 0.05, height: size * 0.12, marginTop: -1, borderRadius: size * 0.02, backgroundColor: '#fff' }} />
      </View>
    </View>
  );
}

// The header of a lock screen: picture, title and one line under it.
function Head({ pic, title, sub }) {
  const th = useTheme();
  return (
    <View style={{ alignItems: 'center', gap: 8, marginBottom: 4 }}>
      {pic}
      <Text style={{ marginTop: 6, fontSize: 22, fontWeight: 600, color: th.text, textAlign: 'center' }}>{title}</Text>
      {sub ? <Text style={{ fontSize: 13, color: th.textDim, textAlign: 'center', lineHeight: 18, maxWidth: 400 }}>{sub}</Text> : null}
    </View>
  );
}

// A picked file: its name (or a dim placeholder) and the button that picks it.
function FileRow({ file, empty, button, onPick }) {
  const th = useTheme();
  return (
    <View style={{ height: 36, flexDirection: 'row', gap: 8, alignItems: 'center', paddingInlineStart: 10, paddingInlineEnd: 4, borderRadius: 8,
      border: `1px solid ${th.separator}` }}>
      <Glyph kind="drive" size={14} color={file ? th.accent : th.textDim} />
      <Text style={{ flex: 1, minWidth: 0, fontSize: 12, color: file ? th.text : th.textDim, whiteSpace: 'nowrap', textOverflow: 'ellipsis' }}>{fileName(file) || empty}</Text>
      <Button small label={button} onClick={onPick} />
    </View>
  );
}

// picker: a file picker shown in place of the form, under the header (the first child), so the
// lock screen stays recognisable instead of disappearing behind a dialog. In the app process the
// system dialog picks the file and the form stays.
function Shell({ children, wide, picker, back }) {
  const th = useTheme(), m = useMoreBelow();
  // the file dialog (picker) covers the window itself: it is only mounted here
  return (
    <View style={{ flex: 1, backgroundColor: th.windowBg }}>
      <ScrollView {...m.scroll} style={{ flex: 1 }}>
        <View style={{ minHeight: '100%', alignItems: 'center', justifyContent: 'center', padding: 20 }}>
          <View style={{ width: wide ? 460 : 360, maxWidth: '100%', gap: 14, alignItems: 'stretch' }}>
            {children}
          </View>
        </View>
      </ScrollView>
      {m.more ? <View style={{ position: 'absolute', left: 0, right: 0, bottom: 10, alignItems: 'center' }}><MoreBelow m={m} label={t('safes.more')} small /></View> : null}
      {back ? <BackToAll /> : null}
      {picker || null}
    </View>
  );
}

// ---- unlock ----

// The form that opens a vault: this one, another, its last copy, or again to show who is there. prep: what lord-vault is told
// first ({ what: 'open', … }); methods: which to offer (by default, the ones the vault has). onDone(the answer). onCancel: how to leave it, from the notice that the
// vault asks for less than this computer knew. methods: the first one is what is shown
export const ALL_WAYS = ['password', 'fido', 'both', 'passkey', 'keyfile', 'recovery'];
const KIND = { fido: 'key' }, METHOD = { key: 'fido' };                       // what "More Options" calls each one (sdk/openwaysmodel.js), and lord-vault
export const kindOf = (method) => KIND[method] || method, methodOf = (kind) => METHOD[kind] || kind;
// without: with prep 'prove', the id of the way that is being taken off
export function UnlockForm({ prep, methods, without, button, onDone, onCancel, onCopy, no = app.get().cur, of }) {      // no, of: another vault than the one being seen, and its status
  const th = useTheme();
  const st = useStore(app);
  const [seen, setSeen] = useState(null);          // another vault's status, asked again
  const main = seen || of || st.status?.main || {};
  const slots = main.slots || [], needsBoth = slots.some((s) => s.type === 'both');
  // to confirm a change: a way added in this session doesn't, nor the one being taken off where both are needed. What can't confirm isn't offered, and no PIN is asked for it
  const proves = prep?.what === 'prove', cant = proves ? slots.filter((s) => s.fresh || (s.type === 'both' && s.id === without)) : [];
  const can = (type) => { const all = slots.filter((s) => s.type === type); return !all.length || all.some((s) => !cant.includes(s)); };
  const [tried, setTried] = useState(false);       // what was typed didn't open it
  // a .kdbx doesn't say from outside whether its password goes with a key file: another program may have changed it, so those are there too when what it had doesn't
  // open it. The recovery key is always a way in to one that asks for less than it did, whatever the file says of itself
  const has = (type) => can(type) && (methods ? methods.includes(type) : slots.some((s) => s.type === type) || (type === 'recovery' && !!main.less) || (tried && main.format === 'kdbx' && !needsBoth && !main.unlocked && ['password', 'passkey', 'keyfile'].includes(type)));
  // of a file that isn't known here only its password can be guessed; else the one it was made with (the first one is what the file's own key is made from)
  const made = methods ? methods[0] : needsBoth ? 'both' : slots[0]?.type || '';
  const [keyNow, setKeyNow] = useState(null);      // what is known of the key that is plugged in, once a way that uses it has asked
  // what was typed for another way doesn't stay
  const w = useOpenWays({ ways: ALL_WAYS.filter(has).map((m) => ({ kind: kindOf(m), strange: proves && !slots.some((s) => s.type === m && s.id !== without) && slots.some((s) => s.type === m) })), last: methods ? '' : kindOf(main.last), made: kindOf(made), key: keyNow, confirm: proves, onPick: () => { clear(); setErr(''); setLast(''); } });
  const method = methodOf(w.way) || 'password';
  const pw = usePassword(PLAIN), rec = usePassword(PLAIN);
  const [keyfile, setKeyfile] = useState('');
  const [picking, setPicking] = useState(false);
  const [err, setErr] = useState('');
  const [last, setLast] = useState('');
  const [busy, setBusy] = useState(false);
  const [ms, setMs] = useState(null);
  const [yes, setYes] = useState('');              // the mark of the file they were told about, and said to go on with
  const [again, setAgain] = useState(false);
  const [ask, setAsk] = useState('');              // open here, and somebody gave it another key: the mark of that file, until they say whether it was them
  const needKey = method === 'fido' || method === 'both', needPw = method === 'password' || method === 'passkey' || method === 'both', needFile = method === 'keyfile' || method === 'passkey';
  const mine = useKeyRows({ on: proves && needKey && !!cant.length, no, slots }), wrong = mine.length > 0 && mine.every((id) => cant.some((s) => s.id === id));      // the key that is plugged in is one of those
  const k = useVaultKey({ on: needKey, no, use: 'open', other: () => wrong, wants: methods && !slots.some((s) => s.type === method) ? undefined : wantsPin(slots.filter((s) => !cant.includes(s)), method), hold: busy, error: last });
  useEffect(() => { if (needKey) setKeyNow(k.key); }, [needKey, k.key.at, k.key.pin, k.key.tries]);
  useKeyboard((e) => { if (e.key === 'Escape' && w.open) w.hide(); });
  useEscHere(w.open);
  const clear = () => { pw.clear(); rec.clear(); k.clear(); };
  const look = async () => { const s = await reqOf(no, 'status'); if (of || seen) setSeen(s.main); else if (!of) await refreshStatus(); return s.main; };
  const name = nameOf(no, st, main);
  // told before anything is typed. Nothing is asked of another vault's file, or of the copy kept here (prep)
  const less = !prep && !main.unlocked && main.less && !(yes && yes === main.lessMark) ? main.less : '';
  const go = async () => {
    if (busy) return;
    setErr(''); setLast(''); setBusy(true);
    app.set((s) => ({ ...s, touch: false }));
    try {
      const args = { method, ...(yes && !prep ? { anyway: yes } : null) };
      const native = pw.native, fields = {};      // native: the fields' handles, for the session to read; else their text
      let files;
      if (needFile) {
        if (!keyfile) { setBusy(false); setErr(t('passwords.unlock.needKeyfile')); return; }     // (nothing typed is used yet)
        files = fileReq([keyfile, 'r']);
      }
      if (prep) await reqOf(no, 'prepare', yes ? { ...prep, sure: yes } : prep);
      if (needKey) await k.give(fields, args);        // (before the password's field is spent)
      if (needPw) { if (native) fields.password = pw.take(); else args.password = pw.text; }
      if (method === 'recovery') { if (native) fields.recovery = rec.take(); else args.recovery = rec.text; }
      const r = Object.values(fields).some((h) => h > 0) ? await reqSecretOf(no, 'vault.unlock', fields, args, files) : await reqOf(no, 'unlock', args, files);
      setMs(r.ms ?? null);
      clear();
      if (!of) await refreshStatus();
      onDone?.({ ...r, method });
    } catch (e) {
      clear();
      setLast(e.code);
      if (e.code === 'bad-key') setTried(true);
      if (e.code === 'asks-less') { setAgain(!!yes); setYes(''); await look().catch(() => {}); }                 // it isn't the file they were told about
      else if (e.code === 'ways-ask') { const m = await look().catch(() => null); if (m?.lessMark) setAsk(m.lessMark); else setErr(errorText(e.code)); }
      else setErr(errorText(e.code));
      if (prep) reqOf(no, 'prepare', { what: '' }).catch(() => {});
    }
    if (keyfile && typeof keyfile !== 'string') setKeyfile('');     // an fd is used up: pick it again
    setBusy(false);
    app.set((s) => ({ ...s, touch: false }));
  };
  if (less) return <LessFirst name={name} kind={less} again={again} onCancel={onCancel} onCopy={!of && main.place ? onCopy : null} onGo={() => { setYes(main.lessMark); setAgain(false); setErr(''); }} />;
  if (ask) return <LessAsk name={name} onMe={() => { setYes(ask); setAsk(''); }} onShut={() => { setAsk(''); onCancel?.(); }} />;
  if (w.open) {
    return (
      <View style={{ gap: 14 }}>
        <Text style={{ fontSize: 13, color: th.textDim, textAlign: 'start' }}>{w.ask}</Text>
        <WayList w={w} />
        <Button label={t('passwords.picker.up')} onClick={w.hide} />
      </View>
    );
  }
  if (proves && !ALL_WAYS.some(has)) return <Text style={{ fontSize: 12, color: RED, lineHeight: 17 }}>{without && slots.some((s) => s.fresh && s.id !== without) ? t('passwords.both.noneProves') : errorText('need-both')}</Text>;
  return (
    <View style={{ gap: 14 }}>
      {needPw && (
        <PasswordField field={pw} autoFocus placeholder={t('passwords.unlock.password')} onSubmit={go} />
      )}
      {needFile && (
        <FileRow file={keyfile} empty={t('passwords.unlock.noKeyfile')} button={t('passwords.unlock.chooseKeyfile')} onPick={() => setPicking(true)} />
      )}
      {needKey ? <VaultKey k={k} both={method === 'both'} otherWhy={wrong ? errorText(mine.includes(without) ? 'that-key' : 'new-key') : ''} busy={busy && !!st.touch} autoFocus={method === 'fido'} onSubmit={go} /> : null}
      {method === 'recovery' && (
        // the recovery key opens the vault like its password: hidden as it is typed (it was in sight before 0.8.10)
        <PasswordField field={rec} autoFocus placeholder="XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX-XXXXX" onSubmit={go} style={{ direction: 'ltr' }} />
      )}
      {method === 'recovery' ? <Hint>{t('safes.how.recoveryHint')}</Hint> : null}
      <MoreOptions w={w} disabled={busy} />
      {err ? <Text style={{ fontSize: 12, color: RED, textAlign: 'center', lineHeight: 17 }}>{err}</Text> : null}
      {!prep && !main.unlocked && main.asks ? <Hint>{t('passwords.unlock.asks', { size: formatBytes(main.asks * 1048576) })}</Hint> : null}
      <Button primary disabled={!busy && needKey && !k.ready} label={busy ? (st.touch ? t('passwords.fido.touchShort') : t('passwords.unlock.working')) : button || t('passwords.unlock.button')} onClick={busy ? undefined : go} />
      {ms != null && <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'center' }}>{t('passwords.unlock.took', { ms })}</Text>}
      {picking && <FilePicker title={t('passwords.unlock.chooseKeyfile')} onClose={() => setPicking(false)} onPick={(p) => { setKeyfile(p); setPicking(false); }} />}
    </View>
  );
}

// what a vault is called in a question about it: its name in the list, or its file's
export const nameOf = (no, st, main) => (several(st) && titleOf(vaultOf(no, st))) || main?.place?.name?.replace(/\.kdbx$/i, '') || t('apps.passwords');

// ---- it asks for less than this computer knew (docs/PASSWORDS-KDBX.md 4.4), in the words safes use ----

// Before anything is typed. Cancel is what stands out, and what Enter does
// Enter does what stands out, unless another button has the focus
const useEnter = (fn) => useKeyboard((e) => { if (e.key === 'Enter' && !hasTextFocus()) fn?.(); });
function LessFirst({ name, kind, again, onCancel, onCopy, onGo }) {
  const th = useTheme();
  useEnter(onCancel);
  return (
    <View style={{ gap: 12 }}>
      <Text style={{ fontSize: 14, lineHeight: 20, fontWeight: 600, color: th.text, textAlign: 'start' }}>{lessTitle(kind, name)}</Text>
      <AskLess again={again} extra={onCopy ? t('passwords.both.openCopy') : ''} />
      {onCopy ? <Button label={t('passwords.file.openCopy')} onClick={onCopy} /> : null}
      <Button label={lessText.anyway} onClick={onGo} />
      <Button primary label={t('passwords.cancel')} onClick={onCancel} />
    </View>
  );
}
// what "it wasn't me" does: the vault is closed, and nothing is said to be so before it is
function useShut(name, onShut) {
  const [st, set] = useState({ busy: false, error: '' }), live = useRef(true);
  useEffect(() => () => { live.current = false; }, []);
  const shut = () => {
    if (st.busy) return;
    set({ busy: true, error: '' });
    shutVault().then(() => { if (live.current) onShut(); }, (e) => { if (live.current) set({ busy: false, error: errorText(e.code) }); else toast(`${t('safes.less.stillOpen', { name })} ${errorText(e.code)}`, 'warn'); });
  };
  return { ...st, shut };
}
const Still = ({ name, error }) => (error ? <Text accessibilityRole="alert" style={{ fontSize: 12, color: RED, lineHeight: 17, textAlign: 'start' }}>{`${t('safes.less.stillOpen', { name })} ${error}`}</Text> : null);
// while it is open here somebody gave its file another key: whether it was them, before what is here goes in it
function LessAsk({ name, onMe, onShut }) {
  const th = useTheme(), w = useShut(name, onShut);
  useEnter(w.shut);
  return (
    <View style={{ gap: 12 }}>
      <Text style={{ fontSize: 14, lineHeight: 20, fontWeight: 600, color: th.text, textAlign: 'start' }}>{lessText.ask(name)}</Text>
      <LessWas />
      <Still name={name} error={w.error} />
      <Button disabled={w.busy} label={lessText.me} onClick={onMe} />
      <Button primary label={w.busy ? t('safes.state.closing') : lessText.notMe} onClick={w.shut} />
    </View>
  );
}
// and once it is open, to look at (readOnly: 'ways')
export function WasItYou({ onClose }) {
  const st = useStore(app), name = nameOf(st.cur, st, st.status?.main);
  const w = useShut(name, onClose);
  const [busy, setBusy] = useState(false), [err, setErr] = useState('');
  useEnter(() => { if (!busy) w.shut(); });
  const me = async () => {
    setBusy(true); setErr('');
    try { await req('ways-mine'); await refreshStatus(); toast(t('passwords.both.known')); onClose(); } catch (e) { setErr(errorText(e.code)); setBusy(false); }
  };
  return (
    <Sheet title={lessText.ask(name)} width={460} onClose={w.busy || busy ? () => {} : onClose} footer={[
      <Button key="m" label={lessText.me} disabled={w.busy || busy} onClick={me} />,
      <Button key="n" primary label={w.busy ? t('safes.state.closing') : lessText.notMe} onClick={busy ? undefined : w.shut} />]}>
      <LessWas />
      <Hint>{t('passwords.both.lookOnly')}</Hint>
      <Still name={name} error={w.error} />
      {err ? <Text style={{ fontSize: 12, color: RED, lineHeight: 17 }}>{err}</Text> : null}
    </Sheet>
  );
}

export function UnlockView() {
  const st = useStore(app);
  const main = st.status?.main || {};
  const v = curVault(st);                         // with several vaults: this one's name and colour, and the way back to the others
  const [other, setOther] = useState(null);       // { prep, name, folder }: another vault, or its last copy
  const win = useAppWindow();
  const place = main.place && main.place.name ? main.place : null;
  const pic = v ? <Badge v={v} /> : <Padlock size={64} />;
  if (other) {
    return (
      <Shell back={!!v}>
        <Head pic={pic} title={(v ? titleOf(v) : other.name) || t('passwords.unlock.title')} sub={other.sub || other.folder} />
        <UnlockForm prep={other.prep} methods={ALL_WAYS} button={t('passwords.file.open')} />
        <Button label={t('passwords.cancel')} onClick={() => { req('prepare', { what: '' }).catch(() => {}); setOther(null); }} />
      </Shell>
    );
  }
  if (place && place.state !== 'ok') return <Shell back={!!v}><Missing place={place} v={v} onOther={setOther} /></Shell>;
  return (
    <Shell back={!!v}>
      <Head pic={pic} title={v ? titleOf(v) : t('passwords.unlock.title')} sub={place ? `${place.name}\n${place.folder}` : t('passwords.unlock.subtitle')} />
      <UnlockForm key={st.cur} button={v ? t('passwords.vaults.openIt', { name: titleOf(v) }) : undefined} onCancel={() => (v ? choose() : wm.close(win?.id))}
        onCopy={() => setOther({ prep: { what: 'copy' }, name: place?.name, sub: t('passwords.file.copyHint') })} />
      {main.unreadable && <Warning>{place ? t('passwords.file.damagedLocked') : t('passwords.unlock.unreadable')}</Warning>}
      {main.unreadable && place ? <Button label={t('passwords.file.openCopy')} onClick={() => setOther({ prep: { what: 'copy' }, name: place.name, sub: t('passwords.file.copyHint') })} /> : null}
    </Shell>
  );
}

// The vault isn't where it was: a disk that isn't connected, or a file that somebody moved. A new one is never made for that.
function Missing({ place, v, onOther }) {
  const [err, setErr] = useState('');
  const disk = place.state === 'no-disk';
  const choose = () => { try { const p = askPlace('open'); if (p) onOther({ prep: { what: 'open', to: p.token, leave: true, names: vaultNames() }, name: p.name, folder: `${p.folder}\n${t('passwords.file.flatpakHint')}` }); } catch (e) { setErr(errorText(e.code)); } };
  return (
    <>
      <Head pic={v ? <Badge v={v} plain /> : <Padlock size={64} />} title={v ? t(disk ? 'passwords.vaults.onDisk' : 'passwords.vaults.gone', { name: titleOf(v), disk: place.disk }) : disk ? t('passwords.file.onDisk', { disk: place.disk }) : t('passwords.file.gone', { name: place.name })}
        sub={`${disk ? t('passwords.file.diskHint') : t('passwords.file.goneHint', { folder: place.folder })}${v ? `\n${t('passwords.vaults.othersOpen')}` : ''}`} />
      <Button primary label={t('passwords.file.lookAgain')} onClick={() => refreshStatus()} />
      <Button label={t('passwords.file.openCopy')} onClick={() => onOther({ prep: { what: 'copy' }, name: place.name, sub: t('passwords.file.copyHint') })} />
      <Button label={t('passwords.file.chooseOther')} onClick={choose} />
      {v && v.no ? <Button label={t('passwords.vaults.removeDots')} onClick={() => vsheet('remove', { no: v.no })} /> : null}
      {err ? <Text style={{ fontSize: 12, color: RED, textAlign: 'center', lineHeight: 17 }}>{err}</Text> : null}
    </>
  );
}

// ---- create ----

export function CreateView() {
  const th = useTheme(), narrow = useNarrow(720);
  const st = useStore(app);
  const [method, setMethod] = useState('password');
  const pw = usePassword(PLAIN), pw2 = usePassword(PLAIN);
  const [score, setScore] = useState(null);
  const [keyPath, setKeyPath] = useState('');
  const [picking, setPicking] = useState(false);
  const [err, setErr] = useState('');
  const [last, setLast] = useState('');
  const [busy, setBusy] = useState(false);
  const withKey = method === 'fido' || method === 'both', k = useVaultKey({ on: withKey, use: 'make', hold: busy, error: last });
  const [recovery, setRecovery] = useState(null);
  const places = placesOk();
  const [place, setPlace, placeErr] = useSuggested(places);
  const [picked, setOpen] = useState(null);       // a file the person already has
  const offer = st.offers[0]?.token ? st.offers[0] : null, open = picked || offer;      // …or one that was opened from outside
  // how strong it is: lord-vault's estimate. For a secret field the session asks it from the field and only the
  // numbers come here (pw.strength()); for an ordinary one the text goes in the request, as before
  useEffect(() => {
    if (!pw.filled) { setScore(null); return undefined; }
    if (pw.native) { setScore(pw.strength()); return undefined; }
    let live = true;
    req('strength', { password: pw.text }).then((r) => live && setScore(r)).catch(() => {});
    return () => { live = false; };
  }, [pw.chars, pw.text, pw.native]);
  if (recovery) return <RecoveryView code={recovery} both={method === 'both'} onDone={() => { setRecovery(null); app.set((s) => ({ ...s, hold: false })); (places ? req('recovery-seen').catch(() => {}) : Promise.resolve()).then(refreshStatus); }} />;
  if (open) {
    return (
      <Shell>
        <Head pic={<Padlock size={64} />} title={picked ? open.name : t('passwords.vaults.offerTitle')} sub={`${picked ? '' : `${open.name}\n`}${open.folder}\n${picked ? '' : `${t('passwords.vaults.openHint')}\n`}${t('passwords.file.flatpakHint')}`} />
        <UnlockForm key={open.token} prep={{ what: 'open', to: open.token, leave: true, names: vaultNames() }} methods={ALL_WAYS} button={t(picked ? 'passwords.file.open' : 'passwords.vaults.offerAdd')} />
        <Button label={t('passwords.cancel')} onClick={() => { if (picked) setOpen(null); else nextOffer(); }} />
      </Shell>
    );
  }
  const needPw = method === 'password' || method === 'passkey' || method === 'both';
  const needKey = method === 'keyfile' || method === 'passkey';
  const clear = () => { pw.clear(); pw2.clear(); k.clear(); };
  const go = async () => {
    if (busy || (withKey && !k.ready)) return;
    setErr(''); setLast('');
    if (needPw && pw.chars < 8) { setErr(t('passwords.create.short')); return; }
    if (needPw && !samePasswords(pw, pw2)) { setErr(t('passwords.create.mismatch')); return; }
    if (needKey && !keyPath) { setErr(t('passwords.create.needKeyPath')); return; }
    if (places && !place) { setErr(placeErr || t('passwords.file.needPlace')); return; }
    setBusy(true);
    app.set((s) => ({ ...s, hold: true, touch: false, kept: '' }));
    try {
      if (places) await req('prepare', { what: 'create', to: place.token, title: t('passwords.file.name'), names: vaultNames() });
      const args = { method };
      const native = pw.native, fields = {};
      let files;
      if (withKey) await k.give(fields, args);
      // the repeat goes with the password: the session compares them again, where the text is
      if (needPw) { if (native) { fields.password = pw.take(); fields.repeat = pw2.take(); } else args.password = pw.text; }
      if (needKey) { args.newkey = true; files = fileReq([keyPath, 'w']); }
      const r = Object.values(fields).some((h) => h > 0) ? await reqSecret('vault.create', fields, args, files) : await req('create', args, files);
      clear();
      setRecovery(r.recovery);
    } catch (e) { setErr(e.code === 'mismatch' ? t('passwords.create.mismatch') : errorText(e.code)); setLast(e.code); clear(); app.set((s) => ({ ...s, hold: false })); refreshStatus(); }
    setBusy(false);
  };
  const kinds = ['password', 'fido', ...(places ? ['both'] : []), 'keyfile', 'passkey'].map((m) => [m, t(`passwords.method.${m}`)]);
  const pickKind = (m) => { setMethod(m); setErr(''); setLast(''); };
  return (
    <Shell wide picker={picking && <FilePicker save suggest="passwords.key" title={t('passwords.create.chooseKeyPath')} onClose={() => setPicking(false)}
        onPick={(p) => { setKeyPath(p); setPicking(false); }} />}>
      <Head pic={<Padlock size={60} open />} title={t('passwords.create.title')} sub={places ? t('passwords.file.createSub') : t('passwords.create.subtitle')} />
      {places && <PlaceChoice place={place} error={placeErr} onPlace={setPlace} onOpen={setOpen} />}
      <View style={{ gap: 8, marginTop: 4 }}>
        <Label>{t('passwords.create.how')}</Label>
        <View style={{ alignItems: 'center' }}>{narrow || places
          ? <Dropdown value={method} options={kinds} onChange={pickKind} width={320} />
          : <Segmented appearance="neutral" options={kinds} value={method} onChange={pickKind} />}</View>
        <Hint>{t(`passwords.create.about.${method}`)}</Hint>
        {method === 'both' ? <BothNote /> : null}
      </View>
      {needPw && (
        <View style={{ gap: 8 }}>
          <PasswordField field={pw} autoFocus placeholder={t('passwords.create.password')} />
          <PasswordField field={pw2} placeholder={t('passwords.create.repeat')} onSubmit={go} />
          {score && <StrengthBar score={score.score} bits={score.bits} />}
        </View>
      )}
      {needKey && (
        <FileRow file={keyPath} empty={t('passwords.create.keyWhere')} button={t('passwords.create.chooseKeyPath')} onPick={() => setPicking(true)} />
      )}
      {withKey ? <VaultKey k={k} both={method === 'both'} busy={busy && !!st.touch} onSubmit={go} /> : null}
      {err ? <Text style={{ fontSize: 12, color: RED }}>{err}</Text> : null}
      <Button primary disabled={!busy && withKey && !k.ready} label={busy ? (st.touch ? t('passwords.fido.touchShort') : t('passwords.create.working')) : t('passwords.create.button')} onClick={go} />
      {places && method !== 'password' ? null : <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'center', lineHeight: 15 }}>{t(places ? 'passwords.file.any' : 'passwords.create.local')}</Text>}
    </Shell>
  );
}

// Before a vault is made to need both: what else can open it then. Said before it is chosen, in the maintainer's words
export function BothNote() {
  return <Warning tone="orange">{t('passwords.both.others')}{'\n'}{t('passwords.both.phone')}</Warning>;
}

// ---- recovery key ----

// It goes on only when one of its groups has been typed back: the paper is there, and it says what it should
// now: the names of the keys that open it after the change, when some weren't here
export function RecoveryView({ code, both, now, onDone }) {
  const th = useTheme();
  const [saving, setSaving] = useState(false);
  const [ok, setOk] = useState(false);
  const write = fs.useWrite();
  const text = `${t('passwords.recovery.printTitle')}\n\n${code}\n\n${t(both ? 'passwords.both.printBody' : 'passwords.recovery.printBody')}\n`;
  return (
    <Shell wide picker={saving && <FilePicker save suggest="recovery-key.txt" title={t('passwords.recovery.save')} onClose={() => setSaving(false)}
        onPick={async (p) => {
          setSaving(false);
          try {
            if (typeof p === 'string') await write(p, text);
            else { const ok = lord.broker.fdWrite(p.fd, text); lord.broker.fdClose(p.fd); if (!ok) throw new Error('write'); }
            toast(t('passwords.recovery.saved'));
          } catch (e) { toast(errorText('file')); }
        }} />}>
      <Head pic={<View style={{ width: 56, height: 56, borderRadius: 14, alignItems: 'center', justifyContent: 'center', background: 'linear-gradient(180deg, #38c6d4, #1f6fd1)' }}>
        <Glyph kind="key" size={32} color="#fff" /></View>} title={t('passwords.recovery.title')} sub={t(both ? 'passwords.both.recoveryBody' : 'passwords.recovery.body')} />
      <RecoveryKeyView code={code} onOk={setOk} onEnter={() => ok && onDone()} onSave={() => setSaving(true)} note={now?.length ? <><KeyKept /><Text style={{ fontSize: 12, color: th.textDim, lineHeight: 16 }}>{t('passwords.file.others.now', { names: now.join(', ') })}</Text></> : <KeyKept />}
        onPrint={appMode ? null : () => print.open({ title: t('passwords.recovery.printTitle'), text, secret: true })}
        texts={{ print: t('passwords.recovery.print'), save: t('passwords.recovery.save'), type: (n) => t('safes.recovery.type', { n }), wrong: t('safes.recovery.notIt') }} />
      <Button primary disabled={!ok} label={t('passwords.recovery.done')} onClick={() => ok && onDone()} />
    </Shell>
  );
}
