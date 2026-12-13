// Tools.jsx — Mail's stage 7 screens (docs/MAIL.md "Beyond the classic client"): Settings → Sorting (screener, receipts,
// VIP senders, quick steps), Settings → Import & export (and the cache's state), the identities and the network
// permission of each account, the command palette (Ctrl+K) and the Reply later list.
import {
  View, Text, useTheme, t, Button, TextInput, Toggle, GroupBox, FormRow, Dropdown, mailRequest, mailAccounts, onMailEvent, isolatedPim,
  pickFileFd, closeFileFd, ScrollView, accountNames, DenyView } from '@lordos/sdk';
import { updateAccount } from './saving.js';
import { useEffect, useState } from 'react';
import { useTools, setTools, seedApproved, toggleVip } from './tools.js';
import { QUICK_ACTIONS, paletteMatch, normEmail } from './toolsmodel.js';
import { dropdownWidth, estimate } from './layoutmodel.js';

// product names go in as parameters (tools/brand-check.mjs): the formats are theirs
const BRANDS = { appleMail: 'Apple Mail', outlook: 'Outlook' };
const mailAccts = () => { try { return mailAccounts.list().filter((a) => a.kind === 'mail'); } catch (e) { return []; } };
// an account's own name: the person's label, else its address when a provider's name ("Outlook.com") is all it has, so
// two accounts of one provider can be told apart (sdk accountNames, as the Notifications page names them)
const acctName = (a) => { try { return accountNames(mailAccounts.list()).get(a.id) || a.email || a.name || a.id; } catch (e) { return a.email || a.name || a.id; } };

// a pop-up button as wide as its longest option needs (layoutmodel.js dropdownWidth), measured with the real font
const fitWidth = (labels) => dropdownWidth(labels, (s, size, weight) => { try { return lord.measureText(s, size, weight); } catch (e) { return estimate(s, size, weight); } });

function Toggled({ label, on, onChange, detail, handsDeny }) {
  const th = useTheme();
  return (
    <FormRow label={label}>
      <View style={{ alignItems: 'flex-end', gap: 2 }}>
        <Toggle on={on} onChange={onChange} handsDeny={handsDeny} />
        {detail ? <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'end' }}>{detail}</Text> : null}
      </View>
    </FormRow>
  );
}

function AddrList({ list, onRemove, empty }) {
  const th = useTheme();
  if (!list.length) return <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{empty}</Text>;
  return list.slice(-200).map((e) => (
    <View key={e} style={{ flexDirection: 'row', alignItems: 'center', gap: 8, paddingVertical: 3 }}>
      <Text style={{ flex: 1, fontSize: 13, color: th.text, textAlign: 'start' }}>{e}</Text>
      <Button small label={t('mail.tools.remove')} onClick={() => onRemove(e)} />
    </View>
  ));
}

export function Sorting() {
  const th = useTheme();
  const tools = useTools();
  const [vip, setVip] = useState('');
  const [name, setName] = useState('');
  const [what, setWhat] = useState('read');
  const [folder, setFolder] = useState('');
  const addStep = () => {
    const actions = what === 'move' ? [{ do: 'move', folder: folder.trim() }] : [{ do: what }];
    if (!name.trim() || (what === 'move' && !folder.trim())) return;
    setTools((v) => ({ ...v, steps: [...v.steps, { id: `s${Date.now()}`, name: name.trim(), actions }] }));
    setName(''); setFolder('');
  };
  const addToStep = (id) => {
    const a = what === 'move' ? { do: 'move', folder: folder.trim() } : { do: what };
    if (what === 'move' && !folder.trim()) return;
    setTools((v) => ({ ...v, steps: v.steps.map((s) => (s.id === id && s.actions.length < 6 ? { ...s, actions: [...s.actions, a] } : s)) }));
  };
  const actName = (a) => (a.do === 'move' ? t('mail.tools.step.moveTo', { folder: a.folder }) : t(`mail.tools.step.${a.do}`));
  return (
    <>
      <GroupBox footer={t('mail.tools.screenerHint')}>
        <Toggled label={t('mail.tools.screener')} on={tools.screener}
          onChange={(v) => (v ? seedApproved(mailAccts().map((a) => a.id)) : setTools((x) => ({ ...x, screener: false })))} />
        <Toggled label={t('mail.tools.receipts')} on={tools.receipts} onChange={(v) => setTools((x) => ({ ...x, receipts: v }))} detail={t('mail.tools.receiptsHint')} />
      </GroupBox>
      <GroupBox title={t('mail.tools.blocked')}>
        <AddrList list={tools.blocked} empty={t('mail.tools.none')} onRemove={(e) => setTools((x) => ({ ...x, blocked: x.blocked.filter((y) => y !== e) }))} />
      </GroupBox>
      <GroupBox title={t('mail.tools.vip')} footer={t('mail.tools.vipHint')}>
        <AddrList list={tools.vip} empty={t('mail.tools.none')} onRemove={toggleVip} />
        <View style={{ flexDirection: 'row', gap: 8, marginTop: 6 }}>
          <TextInput value={vip} onChange={setVip} placeholder={t('mail.tools.address')} style={{ flex: 1 }} />
          <Button label={t('mail.tools.add')} disabled={!normEmail(vip)} onClick={() => { toggleVip(vip); setVip(''); }} />
        </View>
      </GroupBox>
      <GroupBox title={t('mail.tools.steps')} footer={t('mail.tools.stepsHint')}>
        {tools.steps.map((s) => (
          <View key={s.id} style={{ flexDirection: 'row', alignItems: 'center', gap: 8, paddingVertical: 3 }}>
            <Text style={{ width: 140, fontSize: 13, fontWeight: 600, color: th.text, textAlign: 'start' }}>{s.name}</Text>
            <Text style={{ flex: 1, fontSize: 12, color: th.text, textAlign: 'start' }}>{s.actions.map(actName).join(' → ')}</Text>
            <Button small label={t('mail.tools.addAction')} onClick={() => addToStep(s.id)} />
            <Button small label={t('mail.tools.remove')} onClick={() => setTools((x) => ({ ...x, steps: x.steps.filter((y) => y.id !== s.id) }))} />
          </View>
        ))}
        <View style={{ flexDirection: 'row', gap: 8, marginTop: 6, flexWrap: 'wrap' }}>
          <TextInput value={name} onChange={setName} placeholder={t('mail.tools.stepName')} style={{ width: 160 }} />
          <Dropdown value={what} onChange={setWhat} options={QUICK_ACTIONS.map((a) => [a, a === 'move' ? t('mail.tools.step.move') : t(`mail.tools.step.${a}`)])} />
          {what === 'move' ? <TextInput value={folder} onChange={setFolder} placeholder={t('mail.tools.folderName')} style={{ width: 160 }} /> : null}
          <Button label={t('mail.tools.newStep')} disabled={!name.trim()} onClick={addStep} />
        </View>
      </GroupBox>
    </>
  );
}

// Import & export: the person's file comes from the system dialog (isolated Mail) or a path (in the session)
export function Transfer() {
  const th = useTheme();
  const accts = mailAccts();
  const [acct, setAcct] = useState(accts[0]?.id || '');
  const [folder, setFolder] = useState('INBOX');
  const [fmt, setFmt] = useState('mbox');
  const [path, setPath] = useState('');
  const [busy, setBusy] = useState('');
  const [note, setNote] = useState('');
  const [cache, setCache] = useState('');
  useEffect(() => {
    mailRequest('status').then((s) => setCache(s.cache || '')).catch(() => {});
    return onMailEvent((ev) => {
      if ((ev.ev === 'import' || ev.ev === 'export') && ev.acct === acct) {
        setNote(ev.error ? t('mail.transfer.failed', { error: ev.error }) : t(`mail.transfer.${ev.ev}Progress`, { count: ev.count, skipped: ev.skipped || 0 }));
        if (ev.done) setBusy('');
      }
    });
  }, [acct]);
  const file = (save) => {
    if (!isolatedPim()) return path.trim() ? path.trim() : null;
    if (save) { const r = lord.broker.pick(true, fmt === 'eml' ? 'message.eml' : 'mail.mbox'); return r ? { fd: r.fd } : null; }
    return pickFileFd();
  };
  const go = async (op) => {
    const f = file(op === 'export');
    if (!f || !acct) return;
    setBusy(op); setNote('');
    try {
      const r = await mailRequest(op, { acct, folder, format: op === 'export' ? 'mbox' : fmt }, { files: [f] });
      setNote(t(`mail.transfer.${op}Done`, { count: r.count || 0, skipped: r.skipped || 0 }));
    } catch (e) { setNote(t('mail.transfer.failed', { error: e.message })); }
    setBusy('');
    if (typeof f === 'object') closeFileFd(f);
  };
  return (
    <>
      <GroupBox footer={t('mail.transfer.hint', BRANDS)}>
        <FormRow label={t('mail.transfer.account')}><Dropdown width={fitWidth(accts.map(acctName))} value={acct} onChange={setAcct} options={accts.map((a) => [a.id, acctName(a)])} /></FormRow>
        <FormRow label={t('mail.transfer.folder')}><TextInput value={folder} onChange={setFolder} style={{ width: 220 }} /></FormRow>
        <FormRow label={t('mail.transfer.format')}>
          <Dropdown width={fitWidth([t('mail.transfer.mbox', BRANDS), t('mail.transfer.eml'), t('mail.transfer.pst', BRANDS)])} value={fmt} onChange={setFmt}
            options={[['mbox', t('mail.transfer.mbox', BRANDS)], ['eml', t('mail.transfer.eml')], ['pst', t('mail.transfer.pst', BRANDS)]]} />
        </FormRow>
        {!isolatedPim() ? <FormRow label={t('mail.transfer.path')}><TextInput value={path} onChange={setPath} style={{ width: 260 }} /></FormRow> : null}
        <View style={{ flexDirection: 'row', gap: 8, marginTop: 6 }}>
          <Button primary label={t('mail.transfer.import')} disabled={!!busy || !acct} onClick={() => go('import')} />
          <Button label={t('mail.transfer.export')} disabled={!!busy || !acct} onClick={() => go('export')} />
        </View>
        {note ? <Text style={{ fontSize: 12, color: th.textDim, marginTop: 6, textAlign: 'start' }}>{note}</Text> : null}
      </GroupBox>
      <GroupBox title={t('mail.transfer.cacheTitle')}>
        {/* a row of its own height: the box has no vertical padding, so a bare line of text was cut top and bottom */}
        <View style={{ minHeight: 36, justifyContent: 'center', paddingVertical: 8 }}>
          <Text style={{ fontSize: 13, lineHeight: 1.4, color: th.text, textAlign: 'start' }}>{cache ? t(`mail.transfer.cache.${cache}`) : '…'}</Text>
        </View>
      </GroupBox>
    </>
  );
}

// an account's identities (other From addresses, each with its name) and its network permission (Settings → Accounts).
// Everything here is saved in the accounts file, which lord-server lets only the person change at every Hands level:
// the fields, Add, Remove and the switch are handsDeny 'never', so an agent's click or set_value is refused by Hands up
// front (QA ws219, AUD-2), and the list of addresses and the labels stay readable where the page is.
export function AccountExtras({ acct }) {
  const th = useTheme();
  const a = mailAccounts.get(acct);
  const [name, setName] = useState('');
  const [email, setEmail] = useState('');
  if (!a) return null;
  const aliases = Array.isArray(a.aliases) ? a.aliases : [];
  // true when saved; a refused or failed save is said by the window (saving.js) and the fields keep what was typed
  const save = (patch) => updateAccount(acct, patch);
  return (
    <GroupBox title={t('mail.identities.title', { account: acctName(a) })} footer={t('mail.identities.hint')}>
      {aliases.map((x) => (
        <View key={x.email} style={{ flexDirection: 'row', alignItems: 'center', gap: 8, paddingVertical: 3 }}>
          <Text style={{ flex: 1, fontSize: 13, color: th.text, textAlign: 'start' }}>{x.name ? `${x.name} <${x.email}>` : x.email}</Text>
          <Button small handsDeny="never" label={t('mail.tools.remove')} onClick={() => save({ aliases: aliases.filter((y) => y.email !== x.email) })} />
        </View>
      ))}
      <DenyView handsDeny="never" style={{ flexDirection: 'row', gap: 8, marginTop: 6 }}>
        <TextInput value={name} onChange={setName} placeholder={t('mail.identities.name')} style={{ width: 150 }} />
        <TextInput value={email} onChange={setEmail} placeholder={t('mail.tools.address')} style={{ flex: 1 }} />
        <Button label={t('mail.tools.add')} disabled={!normEmail(email) || aliases.length >= 20}
          onClick={async () => { if (await save({ aliases: [...aliases.filter((y) => y.email !== normEmail(email)), { name: name.trim().slice(0, 150), email: normEmail(email) }] })) { setName(''); setEmail(''); } }} />
      </DenyView>
      <Toggled handsDeny="never" label={t('mail.network.label')} on={!a.networkOff} onChange={(v) => save({ networkOff: !v })} detail={a.networkOff ? t('mail.network.hint') : undefined} />
    </GroupBox>
  );
}

// the command palette (Ctrl+K): every command and folder, filtered as you type; Enter runs the first
export function Palette({ commands, onClose }) {
  const th = useTheme();
  const [q, setQ] = useState('');
  const [i, setI] = useState(0);
  const list = paletteMatch(commands, q);
  const run = (c) => { onClose(); if (c) c.run(); };
  return (
    <View style={{ width: 520, maxHeight: 460, backgroundColor: th.windowBg, borderRadius: 12, padding: 10, gap: 6 }}>
      <TextInput autoFocus value={q} onChange={(v) => { setQ(v); setI(0); }} placeholder={t('mail.palette.placeholder')}
        onKeyDown={(e) => {
          if (e.key === 'ArrowDown') { setI((x) => Math.min(x + 1, list.length - 1)); return true; }
          if (e.key === 'ArrowUp') { setI((x) => Math.max(x - 1, 0)); return true; }
          if (e.key === 'Enter') { run(list[i]); return true; }
          if (e.key === 'Escape') { onClose(); return true; }
          return false;
        }} />
      <ScrollView style={{ maxHeight: 400 }}>
        {list.map((c, k) => (
          <View key={`${c.label}${k}`} onClick={() => run(c)} style={{ paddingHorizontal: 10, paddingVertical: 6, borderRadius: 6, backgroundColor: k === i ? th.accent : 'transparent' }}>
            <Text style={{ fontSize: 13, color: k === i ? '#fff' : th.text, textAlign: 'start' }}>{c.label}</Text>
          </View>
        ))}
        {!list.length ? <Text style={{ fontSize: 13, color: th.textDim, padding: 10 }}>{t('mail.palette.nothing')}</Text> : null}
      </ScrollView>
    </View>
  );
}

// Reply later: the messages put aside, newest first; a click opens one
export function LaterList({ onOpen, onClose }) {
  const th = useTheme();
  const tools = useTools();
  return (
    <View style={{ width: 480, maxHeight: 460, backgroundColor: th.windowBg, borderRadius: 12, padding: 14, gap: 8 }}>
      <Text style={{ fontSize: 16, fontWeight: 700, color: th.text, textAlign: 'start' }}>{t('mail.later.title')}</Text>
      <ScrollView style={{ maxHeight: 360 }}>
        {tools.later.slice().reverse().map((x) => (
          <View key={`${x.acct}|${x.folder}|${x.uid}`} onClick={() => { onClose(); onOpen(x); }} style={{ paddingVertical: 6 }}>
            <Text style={{ fontSize: 13, fontWeight: 600, color: th.text, textAlign: 'start' }}>{x.subject || t('mail.noSubject')}</Text>
            <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{x.from}</Text>
          </View>
        ))}
        {!tools.later.length ? <Text style={{ fontSize: 13, color: th.textDim }}>{t('mail.later.empty')}</Text> : null}
      </ScrollView>
      <Button label={t('mail.tools.close')} onClick={onClose} />
    </View>
  );
}

// the attachments browser: every cached message with attachments, newest first, filtered as you type; a click opens it
export function AttachmentsSheet({ onOpen, onClose }) {
  const th = useTheme();
  const [q, setQ] = useState('');
  const [items, setItems] = useState(null);
  useEffect(() => {
    let live = true;
    const id = setTimeout(() => mailRequest('attachments', { q: q.trim(), count: 300 }).then((r) => { if (live) setItems(r.items || []); }).catch(() => { if (live) setItems([]); }), 200);
    return () => { live = false; clearTimeout(id); };
  }, [q]);
  return (
    <View style={{ width: 560, gap: 8 }}>
      <Text style={{ fontSize: 16, fontWeight: 700, color: th.text, textAlign: 'start' }}>{t('mail.attachments.title')}</Text>
      <TextInput autoFocus value={q} onChange={setQ} placeholder={t('mail.attachments.search')} />
      <ScrollView style={{ maxHeight: 380 }}>
        {(items || []).map((x) => (
          <View key={`${x.acct}|${x.folder}|${x.uid}`} onClick={() => { onClose(); onOpen(x); }} style={{ flexDirection: 'row', gap: 10, paddingVertical: 6 }}>
            <Text style={{ fontSize: 14 }}>📎</Text>
            <View style={{ flex: 1, minWidth: 0 }}>
              <Text style={{ fontSize: 13, fontWeight: 600, color: th.text, textAlign: 'start', whiteSpace: 'nowrap', overflow: 'hidden' }}>{x.subject || t('mail.noSubject')}</Text>
              <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{x.from || x.email}</Text>
            </View>
          </View>
        ))}
        {items && !items.length ? <Text style={{ fontSize: 13, color: th.textDim }}>{t('mail.attachments.none')}</Text> : null}
      </ScrollView>
      <Button label={t('mail.tools.close')} onClick={onClose} />
    </View>
  );
}
