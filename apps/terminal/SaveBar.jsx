// SaveBar.jsx — Save to Passwords from the Terminal (docs/PASSWORDS.md): after a program accepted a password the
// user typed (lord-server decides that, tcapture.c), "Save the password for ssh ana@host in Passwords?". This code
// has the program, host and user only; Save asks lord-server to send the value it keeps to lord-vault
// (lord.term.saveSecret, termfill.c), Not Now has it wiped. Not shown when Passwords already has that host and
// user; the value is wiped by lord-server after a minute either way.
// With several vaults open the bar asks in which one, the last one used first (docs/PASSWORDS-VAULTS.md 6). If that one locks
// before it is saved, the bar says so and lord-server still has the password, inside the same minute.
import { View, Text, useTheme, launchApp, vaultRequest, openVaults, severalVaults, vaultCalled, saveVault, NONE_OPEN, useOpenAgain, noticeColor, VaultPick, t as T, DenyView } from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import { meta, patchMeta, toast } from './state.js';
import { alreadySaved, offerTitle } from './secret.js';

const OFFER_MS = 60000;                    // as long as lord-server keeps the value (SAVE_OFFER_MS)
const ANSWER_MS = 15500;                   // a vault that doesn't answer (termfill.c FILL_WAIT_MS): then it can be asked again

export function SaveBar({ sid, wid, offer, said }) {
  const th = useTheme();
  const [locked, setLocked] = useState(false);
  const [vaults, setVaults] = useState(null);     // several vaults: openVaults()
  const [to, setTo] = useState(null);             // the one chosen
  const [note, setNote] = useState('');           // why it isn't saved yet
  const [busy, setBusy] = useState(null);         // { no, name }: the one it is on its way to
  const [lost, setLost] = useState(null);         // and the one that was locked by then
  const failed = useRef(false);
  const close = () => patchMeta(sid, { saveOffer: null, saveSaid: null });
  const notNow = () => { try { lord.term.dropSecret(sid, offer.token); } catch (e) { /* gone */ } close(); };
  useEffect(() => {
    let live = true;
    patchMeta(sid, { saveSaid: null });
    (async () => {
      try {
        const all = await openVaults();
        if (!live) return;
        if (all) {
          patchMeta(sid, { saveOffer: { ...offer, vaults: true } });
          setVaults(all); setTo(saveVault(all)); setLocked(!all.vaults.length);
          if (alreadySaved(all.entries, offer)) notNow();
          return;
        }
        const st = await vaultRequest('status');
        if (!st.main?.unlocked) { if (live) setLocked(true); return; }
        const list = (await vaultRequest('list')).entries || [];
        if (live && alreadySaved(list, offer)) notNow();
      } catch (e) { if (live) setLocked(true); }
    })();
    // the minute is over: said when the person had asked for it to be saved
    const tmr = setTimeout(() => { if (failed.current) toast(wid, T('terminal.save.failed')); close(); }, OFFER_MS);
    return () => { live = false; clearTimeout(tmr); };
  }, [offer.token]);
  const notSaved = async (word, v) => {
    failed.current = true;
    setBusy(null);
    setNote(word === 'locked' ? T('passwords.fill.notSaved', { name: v.name }) : T('terminal.save.failed'));
    if (word !== 'locked') return;
    setLost(v);
    const now = await openVaults() || NONE_OPEN;
    setVaults(now); setTo(null);                  // another one is the person's to choose
  };
  useOpenAgain(!!lost && !!note && to === null, (now) => { setVaults(now); if (vaultCalled(now, lost.no)) setTo(lost.no); });
  useEffect(() => { if (said && busy) notSaved(said.word, busy); }, [said]);
  useEffect(() => {
    if (!busy) return undefined;
    const tmr = setTimeout(() => notSaved('failed', busy), ANSWER_MS);
    return () => clearTimeout(tmr);
  }, [busy]);
  const save = async () => {
    if (vaults) {
      if (busy) return;
      let now = vaults, no = to;
      if (no === null) {
        if (note && vaults.vaults.length) return;                  // it is waiting to be told which
        now = await openVaults() || NONE_OPEN;
        no = saveVault(now);
        setVaults(now); setLocked(!now.vaults.length); setNote('');
        if (!now.vaults.length) return;
        if (severalVaults(now)) { setTo(no); return; }             // it is asked first
      }
      setNote('');
      setBusy({ no, name: vaultCalled(now, no) });
      if (!lord.term.saveSecret(sid, offer.token, no)) { toast(wid, T('terminal.save.failed')); close(); }
      return;
    }
    if (!lord.term.saveSecret(sid, offer.token)) { toast(wid, T('terminal.save.failed')); close(); return; }
    close();
  };
  const btn = (label, onClick, primary, dim) => (
    <View onClick={onClick} style={{ paddingHorizontal: 10, height: 24, borderRadius: 6, alignItems: 'center', justifyContent: 'center',
      backgroundColor: primary ? th.accent : th.control, opacity: dim ? 0.4 : 1 }}>
      <Text style={{ fontSize: 12, fontWeight: 600, color: primary ? '#fff' : th.text, whiteSpace: 'nowrap' }}>{label}</Text>
    </View>
  );
  const choose = !!vaults && vaults.vaults.length > 0 && (!!note || severalVaults(vaults));
  return (
    // handsDeny: saving a typed password to the vault is never an AI agent's (docs/HANDS.md)
    <DenyView handsDeny="never" style={{ position: 'absolute', left: 10, right: 10, bottom: 10, padding: 8, gap: 6, borderRadius: 10, backgroundColor: th.windowBg,
      border: `1px solid ${th.separator}`, boxShadow: '0 8px 24px rgba(0,0,0,0.45)' }}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
        <Text style={{ fontSize: 14 }}>🔑</Text>
        <Text style={{ flex: 1, minWidth: 0, fontSize: 12, color: th.text, textAlign: 'start', whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>
          {T('terminal.save.ask', { title: offerTitle(offer) })}
        </Text>
        {(locked || (vaults && note && to === null)) && btn(T('terminal.secret.open'), () => launchApp('passwords'))}
        {btn(T('terminal.save.save'), save, true, !!busy || (choose && to === null))}
        {btn(T('terminal.save.notNow'), notNow)}
      </View>
      {note ? <Text style={{ fontSize: 12, color: noticeColor(th), textAlign: 'start' }}>{note}</Text> : null}
      {choose ? <VaultPick vaults={vaults} value={to} onChange={(no) => { if (!busy) setTo(no); }} focusable={false} /> : null}
      {locked && <Text style={{ fontSize: 12, color: th.textDim, textAlign: vaults ? 'start' : undefined }}>{T('terminal.save.locked')}</Text>}
    </DenyView>
  );
}
