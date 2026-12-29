// Cloud.jsx — a vault in step with a file in one of the person's accounts (docs/PASSWORDS-VAULTS.md 8): where it is kept, how the two
// are, what waits for the person, and the password of the one there when it is another. The file here is the one in use, always;
// lord-server moves the other (server/src/vault/vcloud.c) and says how it is in the list of vaults ("cloud").
import { View, Text, useTheme, useStore, Button, TextInput, RadioGroup, t, formatDate, formatTime } from '@lordos/sdk';
import { useEffect, useState } from 'react';
import { app, req, vaultCall, vaultsOk, vaultOf, loadVaults, isKdbx, errorText, toast, refreshStatus, shown } from './api.js';
import { Sheet, Hint, Warning, Group, RED, ORANGE, GREEN } from './ui.jsx';
import { Glyph } from './glyphs.jsx';
import { ALL_WAYS, UnlockForm } from './Lock.jsx';
import { RowLine, titleOf } from './Vaults.jsx';

const C = (k, p) => t(`passwords.cloud.${k}`, p);
const DAY = 86400;

export const cloudOk = (st = app.get()) => vaultsOk() && isKdbx(st);
export function useAccounts(on = true) {
  const [list] = useState(() => { if (!on) return []; try { const l = vaultCall('cloud-accounts'); return Array.isArray(l) ? l : []; } catch (e) { return []; } });
  return list;
}
const nameOfAccount = (a) => shown(a?.name || a?.provider, 60) || C('account');
const named = new Map();      // the name of each one that was asked for: the bar is drawn often
function nameById(id) {
  if (!named.has(id)) { try { for (const a of vaultCall('cloud-accounts')) named.set(a.id, nameOfAccount(a)); } catch (e) { /* asked again next time */ } }
  return named.get(id) || C('account');
}
// "Passwords/Work.kdbx": the name of the file here, in a folder of its own, which gets the vault's protection in ~/Cloud too
export const suggestObject = (file) => `${t('passwords.file.name')}/${shown(file, 100) || `${t('passwords.file.name')}.kdbx`}`;
const objectOk = (o) => /^[^/].*\.kdbx$/i.test(o) && !/(^|\/)(\.{0,2}|\.kdbx)(\/|$)/i.test(o);

function Dot({ color }) { return <View style={{ width: 9, height: 9, borderRadius: 4.5, backgroundColor: color, flexShrink: 0 }} />; }

function Pick({ on, off, icon, label, hint, right, onClick }) {
  const th = useTheme();
  return (
    <View onClick={off ? undefined : onClick} focusable={!off} accessibilityRole="radio" accessibilityState={{ checked: on, disabled: !!off }}
      style={{ flexDirection: 'row', alignItems: 'center', gap: 10, minHeight: 50, paddingVertical: 6, opacity: off ? 0.5 : 1 }}>
      <View style={{ width: 16, height: 16, borderRadius: 8, alignItems: 'center', justifyContent: 'center', backgroundColor: on ? th.accent : 'transparent', border: `1px solid ${on ? th.accent : th.textDim}` }}>
        {on ? <View style={{ width: 6, height: 6, borderRadius: 3, backgroundColor: '#fff' }} /> : null}
      </View>
      <Glyph kind={icon} size={18} color={off ? th.textDim : th.accent} />
      <View style={{ flex: 1, minWidth: 0 }}>
        <Text style={{ fontSize: 13, color: th.text, whiteSpace: 'nowrap', textOverflow: 'ellipsis' }}>{label}</Text>
        {hint ? <Text style={{ fontSize: 11, color: th.textDim, whiteSpace: 'nowrap', textOverflow: 'ellipsis' }}>{hint}</Text> : null}
      </View>
      {right ? <Text style={{ fontSize: 11, color: th.textDim }}>{right}</Text> : null}
    </View>
  );
}

// value: { account, object } or null: only on this computer. none: that isn't one of the answers (bringing one from an account)
export function CloudPick({ value, onChange, file, none }) {
  const accounts = useAccounts();
  const a = accounts.find((x) => x.id === value?.account);
  const choose = (x) => onChange({ account: x.id, object: value?.object || suggestObject(file), name: nameOfAccount(x) });
  return (
    <View style={{ gap: 10 }}>
      <Group>
        {none ? null : <Pick on={!value} icon="computer" label={C('only')} hint={C('onlyHint')} onClick={() => onChange(null)} />}
        {accounts.map((x) => <Pick key={x.id} on={value?.account === x.id} off={!!x.why && x.why !== 'network'} icon="cloud" label={none ? nameOfAccount(x) : C('plus', { name: nameOfAccount(x) })}
          hint={shown(x.address, 80)} right={x.why && x.why !== 'network' ? C(x.why === 'off' ? 'off' : 'signedOut') : ''} onClick={() => choose(x)} />)}
      </Group>
      {accounts.length ? null : <Hint>{C('noAccounts')}</Hint>}
      {value ? (
        <View style={{ gap: 6 }}>
          <Hint>{C('fileIn', { name: nameOfAccount(a) })}</Hint>
          <TextInput value={value.object} onChange={(object) => onChange({ ...value, object })} placeholder={suggestObject(file)} maxLength={300} style={{ direction: 'ltr', textAlign: 'left' }} />
          {objectOk(value.object) ? null : <Text style={{ fontSize: 12, color: RED }}>{errorText('vaults-name')}</Text>}
        </View>
      ) : null}
    </View>
  );
}
export function CloudNotes({ name }) { return <View style={{ gap: 8 }}><Hint>{C('note', { name })}</Hint><Hint>{C('noteSafe', { name })}</Hint></View>; }
export const cloudReady = (c) => !c || objectOk(c.object);

// A file with no identity of its own yet can't be told from another one: a save gives it one
export async function cloudOn(no, c) {
  try { vaultCall('cloud-on', no, c.account, c.object.trim()); } catch (e) {
    if (e.code !== 'vaults-unsaved' || no !== app.get().cur) throw e;
    await req('set-meta', { meta: app.get().meta });
    vaultCall('cloud-on', no, c.account, c.object.trim());
  }
  loadVaults();
}

// where it is kept, for a vault there is
export function CloudSheet({ onClose, onSheet }) {
  const st = useStore(app);
  const v = vaultOf(st.cur, st) || {};
  const [value, setValue] = useState(() => (v.cloud ? { account: v.cloud.account, object: v.cloud.object } : null));
  const [busy, setBusy] = useState(false);
  const [err, setErr] = useState('');
  const same = (!value && !v.cloud) || (value && v.cloud && value.account === v.cloud.account && value.object === v.cloud.object);
  const go = async () => {
    if (busy) return;
    if (same) { onClose(); return; }
    if (!cloudReady(value)) return;
    setBusy(true); setErr('');
    try {
      if (v.cloud) vaultCall('cloud-off', st.cur);
      if (value) await cloudOn(st.cur, value); else loadVaults();
      onClose();
    } catch (e) {
      if (v.cloud) { try { vaultCall('cloud-on', st.cur, v.cloud.account, v.cloud.object); } catch (e2) { /* the list says how it is */ } }
      loadVaults();
      setErr(errorText(e.code));
    }
    setBusy(false);
  };
  return (
    <Sheet title={C('where', { name: titleOf(v) })} onClose={onClose} width={520} footer={[<Button key="c" label={t('passwords.cancel')} onClick={onClose} />, <Button key="g" primary disabled={!cloudReady(value)} label={t('passwords.save')} onClick={go} />]}>
      <CloudPick value={value} onChange={(x) => { setErr(''); setValue(x); }} file={v.file} />
      {value ? <CloudNotes name={value.name || nameById(value.account)} /> : null}
      {value && !v.cloud ? <Warning tone="orange">{C('strongNow')}</Warning> : null}
      {value && !v.cloud ? <View style={{ flexDirection: 'row' }}><Button small label={t('passwords.set.change')} onClick={() => onSheet('ways', { what: 'password' })} /></View> : null}
      {value ? <Hint>{C('noKeyfile')}</Hint> : null}
      {err ? <Text style={{ fontSize: 12, color: RED, lineHeight: 17 }}>{err}</Text> : null}
    </Sheet>
  );
}

const WAITS = ['network', 'off', 'signin', 'removed', 'locked', 'full'];
const NEEDS = ['gone', 'other', 'older', 'damaged', 'key', 'format', 'again', 'big'];
// what is said of one: { tone, title, hint, acts: [[label, what] …] }
export function cloudSays(c, name) {
  const p = { name };
  const s = c.state;
  if (s === 'ok') return { tone: GREEN, title: C('ok'), hint: C('okHint', { when: when(c.checked) }) };
  if (s === 'send' || s === 'join') return { tone: 'accent', title: C(s), hint: C(`${s}Hint`, p) };
  if (s === 'wait') { const w = WAITS.includes(c.why) ? c.why : 'other'; return { tone: ORANGE, title: C(w === 'network' ? 'waitNet' : 'wait'), hint: C(`waitHint.${w}`, p) }; }
  if (s === 'open') return { tone: ORANGE, title: C('open'), hint: C(c.why === 'here' ? 'openHere' : 'openHint', p) };
  if (s === 'away') return { tone: ORANGE, title: C('wait'), hint: C('awayHint') };
  if (s === 'need') {
    const w = NEEDS.includes(c.why) ? c.why : 'damaged';
    return { tone: RED, need: w, title: C('need'), hint: C(`needs.${w}`, p),
      acts: w === 'gone' ? [['sendAgain', 'again'], ['only', 'off']] : w === 'older' ? [['useThat', 'use'], ['sendMine', 'send']] : w === 'key' ? [['keyDots', 'key']]
        : w === 'format' ? [['keepOlder', 'use']] : w === 'other' || w === 'big' ? [['change', 'change']] : [['sendMine', 'send']] };
  }
  return { tone: 'accent', title: C('look'), hint: C('lookHint', p) };
}
function when(at) {
  if (!at) return '';
  const d = new Date(at * 1000), now = Date.now() / 1000;
  return now - at < DAY && d.getDate() === new Date().getDate() ? formatTime(d) : `${formatDate(d)} ${formatTime(d)}`;
}

function act(no, c, what, onSheet) {
  if (what === 'key') { onSheet('cloud-key'); return; }
  if (what === 'change') { onSheet('cloud'); return; }
  try {
    if (what === 'off') vaultCall('cloud-off', no); else vaultCall('cloud-do', no, what, what === 'use' || what === 'send' ? c.which : '');
    loadVaults();
  } catch (e) { loadVaults(); toast(e.code === 'vaults-bad' ? C('another') : errorText(e.code), 'warn'); }
}

// in Settings → File
export function CloudBlock({ onSheet }) {
  const th = useTheme();
  const st = useStore(app);
  const v = vaultOf(st.cur, st), c = v?.cloud;
  const accounts = useAccounts(cloudOk(st));
  const [stop, setStop] = useState(false);
  useEffect(() => { loadVaults(); }, []);
  if (!cloudOk(st) || !v) return null;
  if (!c) return <Group><RowLine icon="computer" label={C('only')} hint={C('onlyHint')}><Button small label={C('begin')} onClick={() => onSheet('cloud')} /></RowLine></Group>;
  const a = accounts.find((x) => x.id === c.account), name = nameOfAccount(a), says = cloudSays(c, name);
  const busy = ['look', 'bring', 'send', 'join'].includes(c.state);
  return (
    <View style={{ gap: 12 }}>
      <Group>
        <RowLine icon="cloud" label={C('in', { name })} hint={[shown(a?.address, 80), shown(c.object, 200)].filter(Boolean).join(' · ')} />
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, minHeight: 54, paddingVertical: 7, flexWrap: 'wrap' }}>
          <View style={{ width: 16, alignItems: 'center' }}><Dot color={says.tone === 'accent' ? th.accent : says.tone} /></View>
          <View style={{ flexGrow: 1, flexShrink: 1, flexBasis: 200, minWidth: 0 }}>
            <Text style={{ fontSize: 13, fontWeight: 600, color: th.text }}>{says.title}</Text>
            <Text style={{ fontSize: 11, color: th.textDim, lineHeight: 15 }}>{says.hint}</Text>
          </View>
          {(says.acts || []).map(([l, w]) => <Button key={w} small label={C(l)} onClick={() => act(st.cur, c, w, onSheet)} />)}
          {busy ? null : <Button small label={C('now')} onClick={() => act(st.cur, c, 'now', onSheet)} />}
        </View>
        {(c.beside || []).map((n) => <RowLine key={n} icon="note" label={shown(n, 120)} hint={C('beside')} ><Button small label={t('passwords.file.join')} onClick={() => { try { vaultCall('cloud-do', st.cur, 'join', n); loadVaults(); } catch (e) { toast(errorText(e.code), 'warn'); } }} /></RowLine>)}
      </Group>
      {stop ? (
        <View style={{ gap: 10, padding: 14, borderRadius: 10, border: `1px solid ${th.separator}` }}>
          <Hint>{C('stopHint', { name })}</Hint>
          <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 8, justifyContent: 'flex-end' }}>
            <Button label={t('passwords.cancel')} onClick={() => setStop(false)} />
            <Button primary label={C('stopIt')} onClick={() => { setStop(false); act(st.cur, c, 'off', onSheet); }} />
          </View>
        </View>
      ) : (
        <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 8 }}>
          <Button small label={C('change')} onClick={() => onSheet('cloud')} />
          <Button small label={C('stop')} onClick={() => setStop(true)} />
        </View>
      )}
      <Hint>{C('notHistory')}</Hint>
    </View>
  );
}

// for the bar over the list: only what needs the person, or has waited for more than a day
export function cloudBar(st) {
  const c = cloudOk(st) ? vaultOf(st.cur, st)?.cloud : null;
  if (!c) return '';
  if (c.state === 'need') return cloudSays(c, nameById(c.account)).hint;
  return c.state === 'wait' && c.checked && Date.now() / 1000 - c.checked > DAY ? C('long', { date: formatDate(new Date(c.checked * 1000)) }) : '';
}

// The password there is another one: typed once, and then which of the two stays for both
export function CloudKeySheet({ onClose }) {
  const [r, setR] = useState(null);
  const [stay, setStay] = useState('here');
  const [busy, setBusy] = useState(false);
  const [err, setErr] = useState('');
  const close = () => { req('prepare', { what: '' }).catch(() => {}); onClose(); };
  const go = async () => {
    if (busy) return;
    setBusy(true); setErr('');
    try {
      await req('cloud-stay', { stay });
      await refreshStatus();
      loadVaults();
      toast(C('joined'));
      onClose();
    } catch (e) { setErr(e.code === 'changed-now' || e.code === 'bad-request' ? C('another') : errorText(e.code)); if (e.code === 'changed-now' || e.code === 'bad-request') setR(null); setBusy(false); }
  };
  if (!r) {
    return (
      <Sheet title={C('keyTitle')} onClose={close} width={440}>
        <Hint>{C('keyHint')}</Hint>
        {err ? <Text style={{ fontSize: 12, color: RED, lineHeight: 17 }}>{err}</Text> : null}
        <UnlockForm sheet prep={{ what: 'cloud' }} methods={ALL_WAYS} button={t('passwords.file.continue')} onCancel={close} onDone={(x) => { setErr(''); setStay(x.later === 'there' ? 'there' : 'here'); setR(x); }} />
      </Sheet>
    );
  }
  return (
    <Sheet title={C('stayTitle')} onClose={close} width={460} footer={[<Button key="c" label={t('passwords.cancel')} onClick={close} />, <Button key="g" primary label={busy ? t('passwords.saving') : C('stayGo')} onClick={go} />]}>
      <Hint>{C('stayHint')}</Hint>
      <RadioGroup value={stay} onChange={setStay} options={['here', 'there'].map((x) => [x, r.later === x ? C('stayLater', { what: C(`stay.${x}`) }) : C(`stay.${x}`)])} />
      <Hint>{C('stayKeys')}</Hint>
      {err ? <Text style={{ fontSize: 12, color: RED, lineHeight: 17 }}>{err}</Text> : null}
    </Sheet>
  );
}
