// Calendars.jsx — what an account syncs (GitHub #241): the calendar list with a checkbox, color and name each (Select All,
// Select None, new ones off with a hint, Reminders lists shown as not supported), and the Services box of the accounts
// panel (Mail, Calendar and Contacts turned on and off apart). The rules are in sdk/mailservicesmodel.js; lord-maild
// syncs only the checked calendars and drops what an unchecked one kept on this computer (never on the server).
// Both are the person's own (the sheets around them are handsDeny; lord-server refuses an agent's change to these fields
// of the accounts file anyway, sec/brokermail.c).
import { View, Text, useTheme, Button, Checkbox, Toggle, ScrollView, t, mailRequest, onMailEvent, mailAccounts, mailStatus, useStore,
  calendarRows, pickPatch, davServices, linkedMailAccounts } from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';

// lord-maild's calendars of one account, the ones not chosen too; refreshed when they change
function useAccountCalendars(acct) {
  const [colls, setColls] = useState(null);
  useEffect(() => {
    let live = true;
    const load = () => mailRequest('cal-list', { all: true }).then((r) => { if (live) setColls((r.cals || []).filter((c) => c.acct === acct)); }).catch(() => { if (live) setColls([]); });
    load();
    const off = onMailEvent((ev) => { if (ev.ev === 'pim-changed' || (ev.ev === 'status' && ev.acct === acct)) load(); });
    return () => { live = false; off(); };
  }, [acct]);
  return colls;
}

const sameSet = (a, b) => a.size === b.size && [...a].every((k) => b.has(k));

// acct: a calendars-and-contacts account's id. registerSave(fn): the add-account sheet saves the choice when it closes;
// without it the list has its own Apply button. maxHeight: of the list.
// filter: which of the account's collections to list (a Microsoft account lists its calendars, not its To Do lists)
export function CalendarPicker({ acct, registerSave, maxHeight = 200, filter }) {
  const th = useTheme();
  const all = useAccountCalendars(acct);
  const colls = all && filter ? all.filter(filter) : all;
  const status = useStore(mailStatus).accounts[acct]?.status;
  const a = mailAccounts.get(acct);
  const rows = colls ? calendarRows(colls, a) : [];
  const saved = new Set(rows.filter((r) => r.checked).map((r) => r.key));
  const [checked, setChecked] = useState(null);
  const [done, setDone] = useState(false);
  const keys = rows.map((r) => r.key).join(',');
  // a calendar that appears while the list is open keeps what the file says (a new one: off)
  useEffect(() => { setChecked((c) => (c ? new Set([...c].filter((k) => rows.some((r) => r.key === k))) : rows.length ? saved : null)); }, [keys]);
  const cur = checked || saved;
  const save = () => {
    if (!rows.length || !a) return;
    mailAccounts.update(acct, pickPatch(rows, cur));
    setDone(true);
  };
  const saveRef = useRef(save);
  saveRef.current = save;
  useEffect(() => { if (registerSave) registerSave(() => saveRef.current()); }, [registerSave]);
  const supported = rows.filter((r) => !r.unsupported);
  const set = (k, on) => { const n = new Set(cur); if (on) n.add(k); else n.delete(k); setChecked(n); setDone(false); };
  const fresh = rows.some((r) => r.isNew);
  const dirty = !sameSet(cur, saved) || fresh;
  if (!colls || (!rows.length && (status === 'sync' || status === 'connecting' || !status))) {
    return <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.cals.waiting')}</Text>;
  }
  if (!rows.length) return <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.cals.empty')}</Text>;
  return (
    <View style={{ gap: 6 }}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
        <Text style={{ flex: 1, fontSize: 12, fontWeight: 600, color: th.text, textAlign: 'start' }}>{t('mail.cals.title')}</Text>
        <Button small plain label={t('mail.cals.all')} onClick={() => { setChecked(new Set(supported.map((r) => r.key))); setDone(false); }} />
        <Button small plain label={t('mail.cals.none')} onClick={() => { setChecked(new Set()); setDone(false); }} />
      </View>
      {fresh ? <Text style={{ fontSize: 11, color: '#ff9f0a', textAlign: 'start' }}>{t('mail.cals.newHint')}</Text> : null}
      <ScrollView style={{ maxHeight, borderRadius: 8, backgroundColor: th.control }}>
        <View style={{ padding: 6, gap: 2 }}>
          {rows.map((r) => (
            <View key={r.key} style={{ flexDirection: 'row', alignItems: 'center', gap: 8, height: 26, paddingHorizontal: 4, opacity: r.unsupported ? 0.6 : 1 }}>
              <Checkbox checked={!r.unsupported && cur.has(r.key)} disabled={r.unsupported} onChange={(v) => set(r.key, v)} />
              <View style={{ width: 10, height: 10, borderRadius: 5, backgroundColor: r.color || th.accent }} />
              <Text style={{ flex: 1, minWidth: 0, fontSize: 13, color: th.text, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>{r.name}</Text>
              {r.isNew ? <Text style={{ fontSize: 10, fontWeight: 600, color: '#fff', backgroundColor: '#ff9f0a', borderRadius: 4, paddingHorizontal: 5, paddingVertical: 1 }}>{t('mail.cals.new')}</Text> : null}
              {r.unsupported ? <Text style={{ fontSize: 11, color: th.textDim }}>{t('mail.cals.unsupported')}</Text> : null}
            </View>
          ))}
        </View>
      </ScrollView>
      <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'start' }}>{t('mail.cals.removeNote')}</Text>
      {registerSave ? null : (
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
          <View style={{ flex: 1 }} />
          {done && !dirty ? <Text style={{ fontSize: 11, color: '#30d158' }}>{t('mail.cals.applied')}</Text> : null}
          <Button small primary disabled={!dirty} label={t('mail.cals.apply')} onClick={save} />
        </View>
      )}
    </View>
  );
}

function SvcRow({ label, on, onChange, busy }) {
  const th = useTheme();
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
      <Toggle small on={on} busy={busy} onChange={onChange} />
      <Text style={{ fontSize: 12, color: th.text, textAlign: 'start' }}>{label}</Text>
    </View>
  );
}

// The account's services, for an account whose provider keeps mail, calendars and contacts (iCloud): its mail account
// and its calendars-and-contacts account are two entries of the accounts file, shown here as one. Turning Mail off, or
// the last of Calendar and Contacts, asks to remove that account (onRemove); turning one on makes it with the password the
// keyring keeps for the other.
export function ServicesBox({ a, onRemove, onChanged }) {
  const th = useTheme();
  const [busy, setBusy] = useState('');
  const [err, setErr] = useState('');
  const link = linkedMailAccounts(a);
  if (a.kind !== 'dav' && !link.provider) return null;
  const dav = link.dav, s = dav ? davServices(dav) : { cal: false, card: false };
  const p = link.provider;
  const run = async (what, fn) => {
    setErr(''); setBusy(what);
    try { await fn(); onChanged?.(); }
    catch (e) { setErr(e.code === 'no-password' ? t('mail.svc.noPassword', { add: t('mail.accounts.add') }) : t('mail.setup.failed')); }
    setBusy('');
  };
  const setDav = (k, on) => run(k, async () => {
    if (!dav) { await mailAccounts.addLinked(a.id, 'dav', { cal: k === 'cal', card: k === 'card' }); return; }
    const next = { ...s, [k]: on };
    if (!next.cal && !next.card) { onRemove(dav.id); return; }
    const patch = { [k]: on };
    // contacts only, on their own address, and now calendars too: the calendars' address leads, contacts keep theirs
    if (k === 'cal' && on && p && p.caldav && p.carddav && dav.url !== p.caldav) Object.assign(patch, { url: p.caldav, carddav: p.carddav });
    if (k === 'cal' && on && !dav.calendars) patch.calendars = { mode: 'pick', on: [], known: [] };
    await mailAccounts.update(dav.id, patch);
  });
  const setMail = (on) => run('mail', async () => {
    if (on && !link.mail) await mailAccounts.addLinked(a.id, 'mail');
    else if (!on && link.mail) onRemove(link.mail.id);
  });
  return (
    <View style={{ gap: 6, padding: 8, borderRadius: 8, backgroundColor: th.control }}>
      <Text style={{ fontSize: 12, fontWeight: 600, color: th.text, textAlign: 'start' }}>{t('mail.svc.title')}</Text>
      <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 16 }}>
        {p && p.imap ? <SvcRow label={t('mail.setup.syncMail')} on={!!link.mail} busy={busy === 'mail'} onChange={setMail} /> : null}
        {!p || p.caldav ? <SvcRow label={t('mail.setup.syncCalendars')} on={s.cal} busy={busy === 'cal'} onChange={(v) => setDav('cal', v)} /> : null}
        <SvcRow label={t('mail.setup.syncContacts')} on={s.card} busy={busy === 'card'} onChange={(v) => setDav('card', v)} />
      </View>
      {err ? <Text style={{ fontSize: 11, color: '#ff453a', textAlign: 'start' }}>{err}</Text> : null}
    </View>
  );
}
