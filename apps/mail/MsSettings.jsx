// MsSettings.jsx — Settings → Microsoft (Mail roadmap stage 5, docs/MAIL.md "Microsoft accounts in full"): for each
// Microsoft sign-in account, calendars, contacts and To Do through Microsoft Graph (turned on with a new sign-in, where the
// person consents), which calendars sync, the mailbox's automatic replies and its server rules. lord-maild talks to Graph
// (graph.c); the rules in apps/mail/msmodel.js.
//
// Hands: the whole section is the person's own (handsDeny in SECTIONS), and lord-server refuses an agent's change to the
// automatic replies or the rules anyway (mail/graphgate.h). A rule Mail can't show in full (forwarding, other conditions)
// is "locked": it can be switched off or removed here, never rewritten, and Mail never writes a rule that forwards.
import {
  View, Text, useTheme, t, Button, TextInput, TextArea, Toggle, Segmented, Checkbox, GroupBox, FormRow, Dropdown,
  mailConfig, mailAccounts, mailStatus, mailRequest, onMailEvent, useStore, accountNames,
} from '@lordos/sdk';
import { updateAccount } from './saving.js';
import { useEffect, useState } from 'react';
import { msAccounts, graphServices, graphPatch, replyForm, replyProblem, replyObject, ruleForm, ruleProblem, ruleObject, msErrorKey } from './msmodel.js';
import { CalendarPicker } from './Calendars.jsx';

const MS = () => ({ name: 'Microsoft', suite: 'Microsoft 365' });
const errText = (e) => t(msErrorKey(e && e.code), MS());

function useGraphState(acct, on) {
  const [st, setSt] = useState('');
  useEffect(() => {
    if (!acct) return undefined;
    let live = true;
    const load = () => mailRequest('ms-state', { acct }).then((r) => { if (live) setSt(r.graph ? r.state : 'off'); }).catch(() => { if (live) setSt(''); });
    load();
    const off = onMailEvent((ev) => { if ((ev.ev === 'graph' || ev.ev === 'oauth') && ev.acct === acct) { if (ev.ev === 'graph' && ev.state) setSt(ev.state); else load(); } });
    return () => { live = false; off(); };
  }, [acct, on]);
  return st;
}

function Services({ a }) {
  const th = useTheme();
  const svc = graphServices(a);
  const st = useGraphState(a.id, svc.on);
  const turn = (on) => {
    // the consent for Graph comes with a new sign-in in the browser (the mailbox's own one keeps working meanwhile);
    // none when the save was refused or failed (the window says so, saving.js)
    updateAccount(a.id, graphPatch(a, on)).then((ok) => { if (ok && on) mailAccounts.signIn(a.id, t('mail.oauth.page', MS())); });
  };
  const state = !svc.on ? '' : st === 'consent' ? t('mail.ms.state.consent', MS()) : st === 'admin' ? t('mail.ms.state.admin', MS())
    : st === 'offline' ? t('mail.ms.state.offline') : st === 'ok' ? t('mail.ms.state.ok') : t('mail.ms.state.waiting');
  return (
    <GroupBox title={t('mail.ms.services')} footer={t('mail.ms.servicesHint', MS())}>
      <FormRow label={t('mail.ms.graph', MS())}><Toggle on={svc.on} onChange={turn} /></FormRow>
      {svc.on ? (
        <>
          <FormRow label={t('mail.ms.cal')}><Toggle on={svc.cal} onChange={(v) => updateAccount(a.id, { cal: v })} /></FormRow>
          <FormRow label={t('mail.ms.card')}><Toggle on={svc.card} onChange={(v) => updateAccount(a.id, { card: v })} /></FormRow>
          <FormRow label={t('mail.ms.tasks')}><Toggle on={svc.tasks} onChange={(v) => updateAccount(a.id, { tasks: v })} /></FormRow>
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, paddingVertical: 6 }}>
            <Text style={{ flex: 1, fontSize: 12, color: st === 'consent' || st === 'admin' ? '#ff9f0a' : th.textDim, textAlign: 'start' }}>{state}</Text>
            {st === 'consent' || st === 'admin' ? <Button small label={t('mail.ms.signInAgain')} onClick={() => mailAccounts.signIn(a.id, t('mail.oauth.page', MS()))} /> : null}
            {st === 'ok' || st === 'offline' ? <Button small label={t('mail.ms.syncNow')} onClick={() => mailRequest('ms-sync', { acct: a.id }).catch(() => {})} /> : null}
          </View>
          {svc.cal ? <View style={{ paddingVertical: 6 }}><CalendarPicker acct={a.id} maxHeight={160} filter={(c) => c.events !== false} /></View> : null}
        </>
      ) : null}
    </GroupBox>
  );
}

function AutoReplies({ a }) {
  const th = useTheme();
  const [f, setF] = useState(null);
  const [msg, setMsg] = useState('');
  const [busy, setBusy] = useState(false);
  useEffect(() => {
    setF(null); setMsg('');
    mailRequest('ms-autoreply-get', { acct: a.id }).then((r) => setF(replyForm(r))).catch((e) => { setF(replyForm(null)); setMsg(errText(e)); });
  }, [a.id]);
  if (!f) return <GroupBox title={t('mail.ms.reply.title')}><Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.ms.loading')}</Text></GroupBox>;
  const set = (k) => (v) => { setF({ ...f, [k]: v }); setMsg(''); };
  const save = async () => {
    const p = replyProblem(f);
    if (p) { setMsg(t(p)); return; }
    setBusy(true);
    try { await mailRequest('ms-autoreply-set', { acct: a.id, reply: replyObject(f) }); setMsg(t('mail.ms.saved')); }
    catch (e) { setMsg(errText(e)); }
    setBusy(false);
  };
  return (
    <GroupBox title={t('mail.ms.reply.title')} footer={t('mail.ms.reply.hint', MS())}>
      <FormRow label={t('mail.ms.reply.status')}>
        <Segmented small value={f.status} onChange={set('status')}
          options={[['off', t('mail.ms.reply.off')], ['on', t('mail.ms.reply.on')], ['scheduled', t('mail.ms.reply.scheduled')]]} />
      </FormRow>
      {f.status === 'scheduled' ? (
        <>
          <FormRow label={t('mail.ms.reply.from')}>
            <View style={{ flexDirection: 'row', gap: 6, width: 260 }}>
              <View style={{ flex: 2 }}><TextInput value={f.startDate} onChange={set('startDate')} placeholder="2026-12-24" /></View>
              <View style={{ flex: 1 }}><TextInput value={f.startTime} onChange={set('startTime')} placeholder="09:00" /></View>
            </View>
          </FormRow>
          <FormRow label={t('mail.ms.reply.until')}>
            <View style={{ flexDirection: 'row', gap: 6, width: 260 }}>
              <View style={{ flex: 2 }}><TextInput value={f.endDate} onChange={set('endDate')} placeholder="2027-01-05" /></View>
              <View style={{ flex: 1 }}><TextInput value={f.endTime} onChange={set('endTime')} placeholder="09:00" /></View>
            </View>
          </FormRow>
        </>
      ) : null}
      {f.status !== 'off' ? (
        <>
          <View style={{ gap: 4, paddingVertical: 6 }}>
            <Text style={{ fontSize: 12, color: th.text, textAlign: 'start' }}>{t('mail.ms.reply.inside')}</Text>
            <TextArea value={f.internal} onChange={set('internal')} minRows={4} />
          </View>
          <FormRow label={t('mail.ms.reply.outside')}>
            <Segmented small value={f.audience} onChange={set('audience')}
              options={[['none', t('mail.ms.reply.nobody')], ['contacts', t('mail.ms.reply.contacts')], ['all', t('mail.ms.reply.everyone')]]} />
          </FormRow>
          {f.audience !== 'none' ? (
            <View style={{ gap: 4, paddingVertical: 6 }}>
              <TextArea value={f.external} onChange={set('external')} minRows={4} placeholder={t('mail.ms.reply.outsidePh')} />
            </View>
          ) : null}
        </>
      ) : null}
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, paddingVertical: 6 }}>
        <Text style={{ flex: 1, fontSize: 12, color: th.textDim, textAlign: 'start' }}>{msg}</Text>
        <Button small primary handsDeny final disabled={busy} label={t('mail.ms.save')} onClick={save} />
      </View>
    </GroupBox>
  );
}

function RuleEditor({ a, rule, folders, onDone }) {
  const th = useTheme();
  const [f, setF] = useState(ruleForm(rule));
  const [msg, setMsg] = useState('');
  const set = (k) => (v) => { setF({ ...f, [k]: v }); setMsg(''); };
  const save = async () => {
    const p = ruleProblem(f);
    if (p) { setMsg(t(p)); return; }
    try { await mailRequest('ms-rule-save', { acct: a.id, id: f.id || undefined, rule: ruleObject(f) }); onDone(true); }
    catch (e) { setMsg(errText(e)); }
  };
  return (
    <View style={{ gap: 6, padding: 10, borderRadius: 8, borderWidth: 1, borderColor: th.separator }}>
      <FormRow label={t('mail.ms.rule.name')}><View style={{ width: 260 }}><TextInput value={f.name} onChange={set('name')} /></View></FormRow>
      <FormRow label={t('mail.ms.rule.from')}><View style={{ width: 260 }}><TextInput value={f.from} onChange={set('from')} placeholder={t('mail.ms.rule.wordsPh')} /></View></FormRow>
      <FormRow label={t('mail.ms.rule.subject')}><View style={{ width: 260 }}><TextInput value={f.subject} onChange={set('subject')} placeholder={t('mail.ms.rule.wordsPh')} /></View></FormRow>
      <FormRow label={t('mail.ms.rule.body')}><View style={{ width: 260 }}><TextInput value={f.body} onChange={set('body')} placeholder={t('mail.ms.rule.wordsPh')} /></View></FormRow>
      <FormRow label={t('mail.ms.rule.moveTo')}>
        <Dropdown value={f.moveTo} onChange={set('moveTo')} options={[['', t('mail.ms.rule.noMove')], ...folders.map((x) => [x.id, x.name])]} />
      </FormRow>
      <View style={{ flexDirection: 'row', gap: 14, flexWrap: 'wrap', paddingVertical: 4 }}>
        <Checkbox checked={f.markRead} onChange={set('markRead')} label={t('mail.ms.rule.markRead')} />
        <Checkbox checked={f.del} onChange={set('del')} label={t('mail.ms.rule.delete')} />
        <Checkbox checked={f.stop} onChange={set('stop')} label={t('mail.ms.rule.stop')} />
      </View>
      <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'start' }}>{t('mail.ms.rule.noForward')}</Text>
      <View style={{ flexDirection: 'row', gap: 8, alignItems: 'center' }}>
        <Text style={{ flex: 1, fontSize: 12, color: '#ff453a', textAlign: 'start' }}>{msg}</Text>
        <Button small label={t('mail.ms.cancel')} onClick={() => onDone(false)} />
        <Button small primary handsDeny final label={t('mail.ms.save')} onClick={save} />
      </View>
    </View>
  );
}

function Rules({ a }) {
  const th = useTheme();
  const [rules, setRules] = useState(null);
  const [folders, setFolders] = useState([]);
  const [edit, setEdit] = useState(null);         // a rule, or {} for a new one
  const [msg, setMsg] = useState('');
  const load = () => mailRequest('ms-rules', { acct: a.id }).then((r) => setRules(r.rules || [])).catch((e) => { setRules([]); setMsg(errText(e)); });
  useEffect(() => {
    setRules(null); setEdit(null); setMsg('');
    load();
    mailRequest('ms-folders', { acct: a.id }).then((r) => setFolders(r.folders || [])).catch(() => setFolders([]));
  }, [a.id]);
  const act = (p) => p.then(() => { setMsg(''); load(); }).catch((e) => setMsg(errText(e)));
  const folderName = (id) => folders.find((x) => x.id === id)?.name || '';
  return (
    <GroupBox title={t('mail.ms.rules.title')} footer={t('mail.ms.rules.hint', MS())}>
      {!rules ? <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.ms.loading')}</Text> : null}
      {rules && !rules.length && !edit ? <Text style={{ fontSize: 12, color: th.textDim, paddingVertical: 6, textAlign: 'start' }}>{t('mail.ms.rules.none')}</Text> : null}
      {(rules || []).map((r) => (edit && edit.id === r.id ? <RuleEditor key={r.id} a={a} rule={r} folders={folders} onDone={(saved) => { setEdit(null); if (saved) load(); }} /> : (
        <View key={r.id} style={{ flexDirection: 'row', alignItems: 'center', gap: 8, paddingVertical: 6 }}>
          <Toggle on={r.enabled} onChange={(v) => act(mailRequest('ms-rule-enable', { acct: a.id, id: r.id, enabled: v }))} />
          <View style={{ flex: 1, minWidth: 0 }}>
            <Text style={{ fontSize: 13, color: th.text, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>{r.name}</Text>
            <Text style={{ fontSize: 11, color: th.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>
              {r.locked ? t('mail.ms.rules.locked', MS()) : [r.from.length ? t('mail.ms.rules.whenFrom', { words: r.from.join(', ') }) : '',
                r.moveTo ? t('mail.ms.rules.moveTo', { folder: folderName(r.moveTo) || '…' }) : '', r.delete ? t('mail.ms.rule.delete') : ''].filter(Boolean).join(' · ')}
            </Text>
          </View>
          {!r.locked ? <Button small label={t('mail.ms.edit')} onClick={() => setEdit(r)} /> : null}
          <Button small destructive handsDeny label={t('mail.ms.remove')} onClick={() => act(mailRequest('ms-rule-delete', { acct: a.id, id: r.id }))} />
        </View>
      )))}
      {edit && !edit.id ? <RuleEditor a={a} rule={{ stop: true }} folders={folders} onDone={(saved) => { setEdit(null); if (saved) load(); }} /> : null}
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, paddingVertical: 6 }}>
        <Text style={{ flex: 1, fontSize: 12, color: '#ff453a', textAlign: 'start' }}>{msg}</Text>
        {!edit && rules ? <Button small label={t('mail.ms.rules.add')} onClick={() => setEdit({})} /> : null}
      </View>
    </GroupBox>
  );
}

export function MsSettings() {
  const th = useTheme();
  useStore(mailStatus);
  const cfg = mailConfig.get();
  const list = msAccounts(cfg.accounts);
  const names = accountNames(cfg.accounts);
  const [sel, setSel] = useState(list[0]?.id || '');
  const a = list.find((x) => x.id === sel) || list[0];
  if (!a) return <Text style={{ fontSize: 13, color: th.textDim, textAlign: 'start' }}>{t('mail.ms.noAccounts', MS())}</Text>;
  const on = graphServices(a).on;
  return (
    <View style={{ gap: 14 }}>
      {list.length > 1 ? (
        <FormRow label={t('mail.ms.account')}>
          <Dropdown value={a.id} onChange={setSel} options={list.map((x) => [x.id, names.get(x.id) || x.email])} />
        </FormRow>
      ) : null}
      <Services a={a} />
      {on ? <AutoReplies key={`r${a.id}`} a={a} /> : null}
      {on ? <Rules key={`u${a.id}`} a={a} /> : null}
      {!on ? <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.ms.offHint', MS())}</Text> : null}
    </View>
  );
}

// a scheduled message's line in Scheduled (Scheduled.jsx): held by the Microsoft server, or by this computer
export const serverHeldText = () => t('mail.sched.onServer', MS());
