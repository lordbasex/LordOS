// SaveBar.jsx — Save to Passwords from the Terminal (docs/PASSWORDS.md): after a program accepted a password the
// user typed (lord-server decides that, tcapture.c), "Save the password for ssh ana@host in Passwords?". This code
// has the program, host and user only; Save asks lord-server to send the value it keeps to lord-vault
// (lord.term.saveSecret, termfill.c), Not Now has it wiped. Not shown when Passwords already has that host and
// user; the value is wiped by lord-server after a minute either way.
// With several vaults the bar says in which one it goes, and asks which when more than one is open, the last one used first
// (docs/PASSWORDS-VAULTS.md 6). If that one locks before it is saved, or doesn't answer, the bar says so and lord-server still has the
// password, inside the same minute.
import { View, Text, useTheme, launchApp, vaultRequest, openVaults, severalVaults, vaultOpening, useSaving, SaveNotes, VaultPick, t as T, DenyView } from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import { patchMeta, toast } from './state.js';
import { alreadySaved, offerTitle } from './secret.js';

const OFFER_MS = 60000;                    // as long as lord-server keeps the value (SAVE_OFFER_MS)

export function SaveBar({ sid, wid, offer, said }) {
  const th = useTheme();
  const [locked, setLocked] = useState(false);    // one vault
  const [st, step, look] = useSaving();           // several (sdk/vaultfill.js saveStep)
  const { vaults, to, busy } = st;
  const now = useRef(st);
  now.current = st;
  const close = () => patchMeta(sid, { saveOffer: null, saveSaid: null });
  const notNow = () => { try { lord.term.dropSecret(sid, offer.token); } catch (e) { /* gone */ } close(); };
  useEffect(() => {
    let live = true;
    (async () => {
      try {
        const all = await openVaults();
        if (!live) return;
        if (all) {
          step({ t: 'look', vaults: all });
          if (alreadySaved(all.entries, offer)) notNow();
          return;
        }
        const s = await vaultRequest('status');
        if (!s.main?.unlocked) { if (live) setLocked(true); return; }
        const list = (await vaultRequest('list')).entries || [];
        if (live && alreadySaved(list, offer)) notNow();
      } catch (e) { if (live) setLocked(true); }
    })();
    // the minute is over: said when the person had asked for it to be saved. One on its way is told by its own answer
    const tmr = setTimeout(() => {
      const s = now.current;
      if (!s.busy && s.hang.length) toast(wid, T('passwords.saveOffer.waiting'));
      else if (!s.busy && (s.lost || s.bad)) toast(wid, T('terminal.save.failed'));
      close();
    }, OFFER_MS);
    return () => { live = false; clearTimeout(tmr); };
  }, [offer.token]);
  const heard = useRef(0);
  useEffect(() => { for (const x of said || []) if (x.seq > heard.current) { heard.current = x.seq; step({ t: 'said', no: x.no, word: x.word }); } }, [said]);
  const save = async () => {
    if (vaults) {
      if (busy) return;
      if (to === null) { await look(); return; }                   // which one is asked first
      step({ t: 'send' });
      if (!lord.term.saveSecret(sid, offer.token, to, vaultOpening(vaults, to))) { toast(wid, T('terminal.save.failed')); close(); }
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
  const shut = locked || !!st.lost || (!!vaults && !vaults.vaults.length && !vaults.watched && !vaults.failed);
  return (
    // protected: with several vaults, their names are the person's to see, and nobody else's
    // handsDeny: saving a typed password to the vault is never an AI agent's (docs/HANDS.md)
    <DenyView handsDeny="never" style={{ position: 'absolute', left: 10, right: 10, bottom: 10, padding: 8, gap: 6, borderRadius: 10, backgroundColor: th.windowBg,
      border: `1px solid ${th.separator}`, boxShadow: '0 8px 24px rgba(0,0,0,0.45)' }} protected={!!vaults}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
        <Text style={{ fontSize: 14 }}>🔑</Text>
        <Text style={{ flex: 1, minWidth: 0, fontSize: 12, color: th.text, textAlign: 'start', whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>
          {T('terminal.save.ask', { title: offerTitle(offer) })}
        </Text>
        {shut && btn(T('terminal.secret.open'), () => launchApp('passwords'))}
        {btn(T('terminal.save.save'), vaults?.watched ? undefined : save, true, !!busy || (severalVaults(vaults) && to === null) || !!vaults?.watched)}
        {btn(T('terminal.save.notNow'), notNow)}
      </View>
      <SaveNotes st={st} />
      {severalVaults(vaults) ? <VaultPick vaults={vaults} value={to} onChange={(no) => step({ t: 'choose', no })} focusable={false} /> : null}
      {locked && <Text style={{ fontSize: 12, color: th.textDim }}>{T('terminal.save.locked')}</Text>}
    </DenyView>
  );
}
