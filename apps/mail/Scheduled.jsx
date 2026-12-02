// Scheduled.jsx — the Scheduled folder (Mail roadmap stage 2; docs/MAIL.md "Schedule send"): the messages waiting in
// lord-maild's outbox, soonest first, each with Edit, Send now, Reschedule and Cancel, and the follow-ups waiting for an
// answer. Both live in lord-maild (its cache: outbox/ and followup/), so they go out or remind with Mail closed.
import { View, Text, useTheme, t, Button, ScrollView, ConfirmDialog, mailRequest, onMailEvent, mailAccounts, accountNames, accountColor, isolatedPim, formatDate, formatTime } from '@lordos/sdk';
import { useEffect, useState } from 'react';
import { scheduledRows } from './schedulemodel.js';
import { ScheduleSheet, whenText } from './Schedule.jsx';
import { serverHeldText } from './MsSettings.jsx';
import { compose } from './actions.js';

// the outbox and the follow-ups, kept fresh by lord-maild's outbox-changed and followup-* events
export function useOutbox() {
  const [st, setSt] = useState({ items: [], follow: [] });
  useEffect(() => {
    let live = true;
    const load = () => {
      Promise.all([mailRequest('outbox', {}).catch(() => ({ items: [] })), mailRequest('followups', {}).catch(() => ({ items: [] }))])
        .then(([o, f]) => { if (live) setSt({ items: Array.isArray(o.items) ? o.items : [], follow: Array.isArray(f.items) ? f.items : [] }); });
    };
    load();
    const off = onMailEvent((ev) => { if (ev.ev === 'outbox-changed' || String(ev.ev || '').startsWith('followup-') || ev.ev === 'sent') load(); });
    return () => { live = false; off(); };
  }, []);
  return st;
}

// Edit: the message opens again in a compose window as it was written (its attachments come back as files lord-server
// opens for this process), and leaves the outbox
export async function editScheduled(item) {
  const r = await mailRequest('outbox-open', { id: item.id });
  const src = r.src || { subject: r.env?.subject || '', to: r.env?.to || [], cc: r.env?.cc || [], bcc: r.env?.bcc || [], acct: item.acct, format: 'plain', body: '' };
  const attachments = [];
  const pics = {};
  const byCid = new Map(Object.entries(src.cids || {}).map(([k, c]) => [c, k]));
  for (const a of r.atts || []) {
    let file = null;
    if (isolatedPim()) { const fd = lord.mail.attachmentFd(a.path); if (fd >= 0) file = { fd, name: a.name, size: a.size || 0 }; } else file = `${lord.mail.cacheDir()}/${a.path}`;
    if (!file) continue;
    const key = a.cid ? byCid.get(a.cid) : null;
    if (key) pics[key] = { file, name: a.name, size: a.size || 0 }; else attachments.push(file);
  }
  await mailRequest('outbox-cancel', { id: item.id }, { by: 'person' });
  compose({ acct: item.acct, src, attachments, pics, noSignature: true });
}

export function ScheduledList({ outbox }) {
  const th = useTheme();
  const accounts = mailAccounts.list().filter((a) => a.kind === 'mail');
  const names = accountNames(accounts);
  const rows = scheduledRows(outbox.items, accounts);
  const [resched, setResched] = useState(null);
  const [cancel, setCancel] = useState(null);
  const [err, setErr] = useState('');
  const run = (p) => p.then(() => setErr('')).catch((e) => setErr(e.code === 'sending' ? t('mail.sched.sending') : e.code === 'server' ? t(e.message === 'sent' ? 'mail.sched.serverSent' : 'mail.sched.serverFailed', { name: 'Microsoft' }) : e.message));
  return (
    <ScrollView style={{ flex: 1 }}>
      <View style={{ padding: 12, gap: 8 }}>
        {err ? <Text style={{ fontSize: 12, color: '#ff453a', textAlign: 'start' }}>{err}</Text> : null}
        {!rows.length ? <Text style={{ fontSize: 13, color: th.textDim, paddingVertical: 10, textAlign: 'start' }}>{t('mail.sched.empty')}</Text> : null}
        {rows.map((it) => (
          <View key={it.id} style={{ flexDirection: 'row', gap: 10, padding: 10, borderRadius: 8, backgroundColor: th.control }}>
            <View style={{ width: 4, borderRadius: 2, backgroundColor: (it.account && accountColor(it.account)) || th.accent }} />
            <View style={{ flex: 1, minWidth: 0, gap: 3 }}>
              <Text style={{ fontSize: 13, fontWeight: 600, color: th.text, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>{it.subject || t('mail.noSubject')}</Text>
              <Text style={{ fontSize: 12, color: th.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>
                {t('mail.sched.to', { to: (it.to || []).join(', '), from: names.get(it.acct) || it.account?.email || it.acct })}</Text>
              <Text style={{ fontSize: 12, color: th.accent, textAlign: 'start' }}>{it.sending ? t('mail.sched.sending') : it.server ? `${whenText(it.sendAt)} · ${serverHeldText()}` : whenText(it.sendAt)}</Text>
              <View style={{ flexDirection: 'row', gap: 6, marginTop: 4, flexWrap: 'wrap' }}>
                {it.editable ? <Button small label={t('mail.sched.edit')} onClick={() => run(editScheduled(it))} /> : null}
                <Button small label={t('mail.sched.sendNow')} onClick={() => run(mailRequest('outbox-send-now', { id: it.id }))} />
                <Button small label={t('mail.sched.reschedule')} onClick={() => setResched(it)} />
                <Button small destructive label={t('mail.sched.cancel')} onClick={() => setCancel(it)} />
              </View>
            </View>
          </View>
        ))}
        {outbox.follow.length ? <Text style={{ fontSize: 12, fontWeight: 700, color: th.textDim, marginTop: 10, textAlign: 'start' }}>{t('mail.follow.waiting')}</Text> : null}
        {outbox.follow.map((f) => (
          <View key={`f${f.id}`} style={{ flexDirection: 'row', alignItems: 'center', gap: 10, padding: 8, borderRadius: 8, borderWidth: 1, borderColor: th.separator }}>
            <View style={{ flex: 1, minWidth: 0 }}>
              <Text style={{ fontSize: 13, color: th.text, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>{f.subject || t('mail.noSubject')}</Text>
              <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'start' }}>
                {t(f.resend ? 'mail.follow.resendOn' : 'mail.follow.remindOn', { date: `${formatDate(new Date(f.due), 'short')} ${formatTime(new Date(f.due))}` })}</Text>
            </View>
            <Button small label={t('mail.follow.cancel')} onClick={() => run(mailRequest('followup-cancel', { id: f.id }))} />
          </View>
        ))}
      </View>
      {resched && <ScheduleSheet account={resched.account} initial={resched.sendAt} onCancel={() => setResched(null)}
        onSchedule={(ms) => { const it = resched; setResched(null); run(mailRequest('outbox-reschedule', { id: it.id, sendAt: ms })); }} />}
      {cancel && <ConfirmDialog destructive title={t('mail.sched.cancelTitle', { subject: cancel.subject || t('mail.noSubject') })} detail={t('mail.sched.cancelDetail')}
        okLabel={t('mail.sched.cancel')} cancelLabel={t('mail.close')} onCancel={() => setCancel(null)}
        onOk={() => { const it = cancel; setCancel(null); run(mailRequest('outbox-cancel', { id: it.id }, { by: 'person' })); }} />}
    </ScrollView>
  );
}
