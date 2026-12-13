// AlmaPanel.jsx — the Alma command panel (Mail roadmap stage 4; the exception "Alma acting on the mailbox", approved by
// the maintainer on 2026-11-30): the person types an order or a question. An order is read by fixed rules
// (commandmodel.js parseOrder), never by the model and never from a message; it becomes one of the closed commands, each
// shown on a confirmation card with what it found, and only the person's click runs it (an AI agent's input is refused:
// the Confirm button is final and person-only). What Alma never does (send, delete forever, empty the Trash, open
// attachments or links, change accounts or passwords) is refused with the reason. Everything done is logged in Alma
// activity, where Undo puts it back. A question is answered from the local search index, offline: the words searched
// for first, then the messages found, then (with the model on) Alma's answer from those messages only.
//
// Also here: the dates found in a message (offered for Calendar or Tasks), "When they'll read it" for a reply, and meeting
// prep for an invitation. None of them changes anything without the person's click.
import { View, Text, useTheme, t, Button, TextInput, Spinner, ScrollView, Dropdown, writingReady, useLocale, mailRequest, mailConfig, formatDate, formatTime, calendars, calendarEvents, reminders, wm, mailLocalSearch, DenyView } from '@lordos/sdk';
import { useEffect, useState } from 'react';
import { Sheet } from './Setup.jsx';
import { parseOrder, matches, undoOf, findMoved, findWhen, usualHour, nextAt, MATCH_MAX } from './commandmodel.js';
import { baseLang, ALMA_MAX, bullets } from './almamodel.js';
import { prepText } from './toolsmodel.js';
import { almaAsk } from './Alma.jsx';
import { useMailAlma, addActivity, markUndone } from './almastore.js';
import { listDate } from './util.js';
import { rulesOf, newRule, saveRule, removeRule, describeRule } from './rulesmodel.js';
import { UnsubscribeSheet } from './Care.jsx';

const dest = { trash: 'trash', junk: 'junk', archive: 'archive' };

// the messages an order applies to, grouped by account and folder: { groups: [{ acct, folder, items }], total }
async function resolve(cmd, scope) {
  const r = await mailRequest('list', { folder: `*${cmd.where.folder}`, ...(scope ? { accts: scope } : {}), threaded: false,
    filter: cmd.where.filter === 'other' ? 'other' : cmd.where.filter === 'unread' ? 'unread' : 'all', offset: 0, count: MATCH_MAX });
  const found = matches(r.items || [], cmd.where);
  const by = new Map();
  for (const it of found) {
    const k = `${it.acct}|${it.folder}`;
    if (!by.has(k)) by.set(k, { acct: it.acct, folder: it.folder, items: [] });
    by.get(k).items.push(it);
  }
  return { groups: [...by.values()], total: found.length, sample: found.slice(0, 5) };
}

// runs a confirmed command; returns the activity entry (with what undoes it)
async function run(cmd, res, { specialName, folderNamed }) {
  const entry = { at: Date.now(), verb: cmd.verb, to: cmd.to || '', count: 0, groups: [] };
  for (const g of res.groups) {
    const uids = g.items.map((it) => it.uid);
    const keys = g.items.map((it) => ({ date: it.date, email: it.email || '', subject: it.subject || '' }));
    if (cmd.verb === 'read' || cmd.verb === 'unread') {
      await mailRequest('flag', { acct: g.acct, folder: g.folder, uids, ...(cmd.verb === 'read' ? { add: ['seen'] } : { remove: ['seen'] }) }, { by: 'alma' });
      entry.groups.push({ acct: g.acct, from: g.folder, uids });
    } else {
      let to = cmd.verb === 'move' ? folderNamed(g.acct, cmd.to) : specialName(g.acct, dest[cmd.verb]);
      // an account without an Archive gets one (as Archive in the command bar does); without a Trash or Junk folder its
      // messages are left alone: lord-maild's "delete" with no Trash would remove them for good, which Alma never does
      if (!to && cmd.verb === 'archive') { await mailRequest('create-folder', { acct: g.acct, name: 'Archive' }).catch(() => {}); to = 'Archive'; }
      if (!to || to === g.folder) continue;
      // Trash through "delete" (lord-maild moves it to the account's Trash; never `permanent`), the rest through "move"
      if (cmd.verb === 'trash') await mailRequest('delete', { acct: g.acct, folder: g.folder, uids }, { by: 'alma' });
      else await mailRequest('move', { acct: g.acct, folder: g.folder, uids, to }, { by: 'alma' });
      entry.groups.push({ acct: g.acct, from: g.folder, to, uids, keys });
    }
    entry.count += uids.length;
  }
  return entry;
}

async function undo(entry) {
  for (const step of undoOf(entry) || []) {
    if (step.op === 'rule-remove') { mailConfig.save(removeRule(mailConfig.get(), step.id)); continue; }
    if (step.op === 'flag') { await mailRequest('flag', step.args, { by: 'person' }); continue; }   // the person's Undo of Alma's command
    const r = await mailRequest('list', { acct: step.acct, folder: step.folder, threaded: false, filter: 'all', offset: 0, count: MATCH_MAX });
    const back = findMoved(r.items || [], step.keys);
    if (back.length) await mailRequest('move', { acct: step.acct, folder: step.folder, uids: back.map((it) => it.uid), to: step.back }, { by: 'person' });
  }
}

const verbLine = (cmd, n) => t(`mail.alma.cmd.${cmd.verb}`, { count: n, folder: cmd.to || '' });

export function AlmaPanel({ scope, specialName, folderNamed, onOpen, onDone, onClose }) {
  const th = useTheme();
  const { lang } = useLocale();
  const prefs = useMailAlma();
  const [q, setQ] = useState('');
  const [tab, setTab] = useState('ask');            // 'ask' | 'activity'
  const [st, setSt] = useState(null);                // { kind, ... } the current order's state
  const ready = !!writingReady();
  const go = async () => {
    const order = parseOrder(q);
    // (stage 6) a rule in plain words: shown, tested on the last 30 days, saved only by the person's click
    if (order.kind === 'command' && order.verb === 'rule') {
      const rule = { ...order.rule, id: newRule(rulesOf(mailConfig.get())).id, name: q.trim().slice(0, 80) };
      setSt({ kind: 'rule', rule, phase: 'testing' });
      try { const r = await mailRequest('rules-test', { rule, days: 30 }); setSt({ kind: 'rule', rule, phase: 'confirm', count: r.count || 0 }); }
      catch (e) { setSt({ kind: 'rule', rule, phase: 'confirm', count: null }); }
      return;
    }
    if (order.kind === 'command') {
      setSt({ kind: 'command', cmd: order, phase: 'finding' });
      try { const res = await resolve(order, scope); setSt({ kind: 'command', cmd: order, phase: 'confirm', res }); } catch (e) { setSt({ kind: 'error' }); }
      return;
    }
    if (order.kind !== 'question') { setSt(order); return; }
    setSt({ kind: 'question', order, phase: 'searching', hits: [] });
    try {
      let items = (await mailRequest('search', { q: order.terms.join(' '), count: 60 })).items || [];
      if (!items.length) {
        // no message has every word: the messages with most of them
        const score = new Map();
        for (const w of order.terms) for (const it of (await mailRequest('search', { q: w, count: 60 })).items || []) {
          const k = `${it.acct}|${it.folder}|${it.uid}`;
          score.set(k, { it, n: (score.get(k)?.n || 0) + 1 });
        }
        items = [...score.values()].sort((a, b) => b.n - a.n || b.it.date - a.it.date).map((x) => x.it);
      }
      const hits = items.filter((it) => (!scope || scope.includes(String(it.acct))) && (!order.since || it.date >= order.since)).slice(0, 10);
      setSt({ kind: 'question', order, phase: ready && hits.length ? 'answering' : 'done', hits });
      if (!ready || !hits.length) return;
      const lines = hits.map((it, i) => `[${i + 1}] ${new Date(it.date).toISOString().slice(0, 10)} | ${it.from || it.email || ''} | ${it.subject || ''} | ${it.preview || ''}`.replace(/[\n\r]+/g, ' '));
      const text = `Question: ${q.trim()}\n\nEmails:\n${lines.join('\n')}`.slice(0, ALMA_MAX);
      const j = almaAsk('ask', baseLang(lang) || 'en', text, (s) => { if (s.phase === 'writing') setSt((o) => (o?.kind === 'question' ? { ...o, answer: s.text } : o)); });
      const answer = await j.promise;
      setSt((o) => (o?.kind === 'question' ? { ...o, phase: 'done', answer } : o));
    } catch (e) { setSt((o) => (o?.kind === 'question' ? { ...o, phase: 'done' } : { kind: 'error' })); }
  };
  const confirm = async () => {
    const { cmd, res } = st;
    setSt({ ...st, phase: 'running' });
    try { const entry = await run(cmd, res, { specialName, folderNamed }); addActivity(entry); setSt({ kind: 'did', entry }); onDone?.(); } catch (e) { setSt({ kind: 'error' }); }
  };
  const saveTheRule = () => {
    const res = saveRule(mailConfig.get(), st.rule);
    if (!res.ok) { setSt({ kind: 'error' }); return; }
    mailConfig.save(res.cfg);
    const entry = { at: Date.now(), verb: 'rule', to: describeRule(st.rule, t).slice(0, 160), count: 0, ruleId: st.rule.id };
    addActivity(entry);
    setSt({ kind: 'did', entry });
  };
  const doUndo = async (entry) => { try { await undo(entry); markUndone(entry.at); onDone?.(); } catch (e) { setSt({ kind: 'error' }); } };
  const row = (it, i) => (
    <View key={`${it.acct}|${it.folder}|${it.uid}`} onClick={onOpen ? () => onOpen(it) : undefined} style={{ flexDirection: 'row', gap: 8, paddingVertical: 4 }}>
      {i != null ? <Text style={{ fontSize: 11, color: th.textDim, width: 22 }}>{`[${i + 1}]`}</Text> : null}
      <Text style={{ width: 120, fontSize: 12, fontWeight: 600, color: th.text, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{it.from || it.email}</Text>
      <Text style={{ flex: 1, fontSize: 12, color: th.text, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{it.subject || t('mail.noSubject')}</Text>
      <Text style={{ fontSize: 11, color: th.textDim }}>{listDate(it.date)}</Text>
    </View>
  );
  const box = (children, tone) => <View style={{ gap: 6, padding: 10, borderRadius: 8, backgroundColor: tone === 'bad' ? '#ff453a1c' : `${th.accent}14` }}>{children}</View>;
  return (
    <Sheet width={600}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
        <Text style={{ flex: 1, fontSize: 15, fontWeight: 700, color: th.text, textAlign: 'start' }}>{`✦ ${t('mail.alma.panel')}`}</Text>
        <Text onClick={() => setTab('ask')} style={{ fontSize: 12, color: tab === 'ask' ? th.accent : th.textDim }}>{t('mail.alma.askTab')}</Text>
        <Text onClick={() => setTab('activity')} style={{ fontSize: 12, color: tab === 'activity' ? th.accent : th.textDim }}>{t('mail.alma.activity')}</Text>
      </View>
      {tab === 'ask' ? (
        <>
          <View style={{ flexDirection: 'row', gap: 8 }}>
            <View style={{ flex: 1 }}><TextInput value={q} onChange={setQ} onSubmit={go} autoFocus placeholder={t('mail.alma.askPh')} /></View>
            <Button primary label={t('mail.alma.go')} disabled={!q.trim()} onClick={go} />
          </View>
          {!st ? <Text style={{ fontSize: 12, color: th.textDim, lineHeight: 1.45, textAlign: 'start' }}>{t('mail.alma.examples')}</Text> : null}
          {st?.kind === 'unclear' ? box(<Text style={{ fontSize: 12, color: th.text, textAlign: 'start' }}>{t(st.why ? 'mail.rules.wordsUnclear' : 'mail.alma.unclear')}</Text>) : null}
          {st?.kind === 'never' ? box(<Text style={{ fontSize: 12, color: th.text, textAlign: 'start' }}>{t(`mail.alma.never.${st.why}`)}</Text>, 'bad') : null}
          {st?.kind === 'error' ? box(<Text style={{ fontSize: 12, color: '#ff453a', textAlign: 'start' }}>{t('mail.alma.failed')}</Text>, 'bad') : null}
          {st?.kind === 'rule' ? box(
            <>
              <Text style={{ fontSize: 13, fontWeight: 600, color: th.text, textAlign: 'start' }}>{t('mail.rules.new')}</Text>
              <Text style={{ fontSize: 12, color: th.text, textAlign: 'start' }}>{describeRule(st.rule, t)}</Text>
              {st.phase === 'testing' ? <Spinner size={13} /> : st.count != null ? <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'start' }}>{t('mail.rules.tested', { count: st.count })}</Text> : null}
              <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'start' }}>{t('mail.alma.ruleHint')}</Text>
              <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
                <Button label={t('mail.cancel')} onClick={() => setSt(null)} />
                <Button primary final handsDeny label={t('mail.compose.save')} disabled={st.phase === 'testing'} onClick={saveTheRule} />
              </View>
            </>) : null}
          {st?.kind === 'command' && st.cmd.verb === 'unsubscribe' && st.phase === 'confirm' ? box(
            <>
              <Text style={{ fontSize: 13, fontWeight: 600, color: th.text, textAlign: 'start' }}>{st.res.total ? t('mail.alma.cmd.unsubscribe', { folder: st.res.sample[0]?.from || st.cmd.where.from, count: st.res.total }) : t('mail.alma.nothingFound')}</Text>
              {st.res.sample.slice(0, 3).map((it) => row(it))}
              <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
                <Button label={t('mail.cancel')} onClick={() => setSt(null)} />
                {st.res.total ? <Button primary handsDeny label={t('mail.unsub.btn')} onClick={() => setSt({ ...st, phase: 'sheet' })} /> : null}
              </View>
            </>) : null}
          {st?.kind === 'command' && st.cmd.verb === 'unsubscribe' && st.phase === 'sheet' ? (
            <UnsubscribeSheet target={{ acct: st.res.sample[0].acct, folder: st.res.sample[0].folder, uid: st.res.sample[0].uid, name: st.res.sample[0].from, email: st.res.sample[0].email }}
              onDone={() => addActivity({ at: Date.now(), verb: 'unsubscribe', to: st.res.sample[0].from || st.res.sample[0].email || '', count: 0 })}
              onClose={() => setSt(null)} />
          ) : null}
          {st?.kind === 'command' && st.phase === 'finding' ? <Spinner size={14} /> : null}
          {st?.kind === 'command' && st.cmd.verb !== 'unsubscribe' && (st.phase === 'confirm' || st.phase === 'running') ? box(
            <>
              <Text style={{ fontSize: 13, fontWeight: 600, color: th.text, textAlign: 'start' }}>{st.res.total ? verbLine(st.cmd, st.res.total) : t('mail.alma.nothingFound')}</Text>
              {st.res.sample.map((it) => row(it))}
              {st.res.total > st.res.sample.length ? <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'start' }}>{t('mail.alma.andMore', { count: st.res.total - st.res.sample.length })}</Text> : null}
              <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'start' }}>{t('mail.alma.asksFirst')}</Text>
              <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
                <Button label={t('mail.cancel')} onClick={() => setSt(null)} />
                {st.res.total ? <Button primary final handsDeny busy={st.phase === 'running'} label={t('mail.alma.confirm')} onClick={confirm} /> : null}
              </View>
            </>) : null}
          {st?.kind === 'did' ? box(
            <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
              <Text style={{ flex: 1, fontSize: 13, color: th.text, textAlign: 'start' }}>{`✓ ${verbLine(st.entry, st.entry.count)}`}</Text>
              <Button small handsDeny label={t('mail.alma.undo')} onClick={() => { doUndo(st.entry); setSt(null); }} />
            </View>) : null}
          {st?.kind === 'question' ? (
            <View style={{ gap: 6 }}>
              <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'start' }}>
                {t('mail.alma.searchedFor', { words: st.order.terms.join(' ') })}{st.order.since ? ` · ${t('mail.alma.since', { date: formatDate(new Date(st.order.since), 'long') })}` : ''}
              </Text>
              {st.phase === 'searching' ? <Spinner size={14} /> : null}
              {st.answer || st.phase === 'answering' ? box(st.answer ? <Text style={{ fontSize: 13, lineHeight: 19, color: th.text, textAlign: 'start', whiteSpace: 'pre-wrap' }}>{st.answer}</Text> : <Spinner size={13} />) : null}
              {st.phase !== 'searching' && !st.hits.length ? <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.alma.noResults')}</Text> : null}
              <View>{st.hits.map((it, i) => row(it, i))}</View>
            </View>
          ) : null}
        </>
      ) : (
        <ScrollView style={{ maxHeight: 360 }}>
          <View style={{ gap: 6 }}>
            {!(prefs.activity || []).length ? <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.alma.activityEmpty')}</Text> : null}
            {(prefs.activity || []).map((e) => (
              <View key={e.at} style={{ flexDirection: 'row', alignItems: 'center', gap: 8, paddingVertical: 4 }}>
                <Text style={{ width: 110, fontSize: 11, color: th.textDim }}>{`${formatDate(new Date(e.at), 'short')} ${formatTime(new Date(e.at))}`}</Text>
                <Text style={{ flex: 1, fontSize: 12, color: e.undone ? th.textDim : th.text, textAlign: 'start' }}>{verbLine(e, e.count)}</Text>
                {e.undone ? <Text style={{ fontSize: 11, color: th.textDim }}>{t('mail.alma.undone')}</Text>
                  : undoOf(e)?.length ? <Button small handsDeny label={t('mail.alma.undo')} onClick={() => doUndo(e)} /> : null}
              </View>
            ))}
          </View>
        </ScrollView>
      )}
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end' }}><Button label={t('mail.close')} onClick={onClose} /></View>
    </Sheet>
  );
}

// ---- a date found in a message: offered for Calendar or Tasks ----
export function WhenChip({ msg, onOffer }) {
  const th = useTheme();
  const w = findWhen(`${msg.subject || ''}\n${msg.text || ''}`, msg.date || Date.now());
  if (!w) return null;
  const label = w.allDay ? formatDate(new Date(w.start), 'long') : `${formatDate(new Date(w.start), 'long')} ${formatTime(new Date(w.start))}`;
  return (
    <View onClick={() => onOffer(w)} style={{ paddingHorizontal: 10, height: 24, borderRadius: 12, justifyContent: 'center', backgroundColor: th.control, border: `1px solid ${th.separator}` }}>
      <Text style={{ fontSize: 12, color: th.text, whiteSpace: 'nowrap' }}>{`📅 ${t('mail.alma.when', { when: label })}`}</Text>
    </View>
  );
}

export function AddWhenSheet({ msg, when, onClose }) {
  const th = useTheme();
  const [lists, setLists] = useState(null);
  const [cal, setCal] = useState('');
  const [title, setTitle] = useState(String(msg.subject || '').replace(/^\s*((re|fwd?|rv|tr)\s*:\s*)+/i, '').slice(0, 200));
  const [busy, setBusy] = useState('');
  useEffect(() => { calendars.list().then((l) => { setLists(l); const c = l.find((x) => x.events) || l[0]; if (c) setCal(c.id); }).catch(() => setLists([])); }, []);
  const from = msg.from?.[0]?.name || msg.from?.[0]?.email || '';
  const notes = t('mail.alma.fromMail', { from, subject: msg.subject || '' });
  const add = async (kind) => {
    setBusy(kind);
    try {
      if (kind === 'event') {
        const end = when.allDay ? when.start : when.start + 3600e3;
        const uid = await calendarEvents.save(cal, { title, start: when.start, end, allDay: when.allDay, notes });
        wm.open('calendar', { args: { at: when.start, uid, cal, nonce: Date.now() } });
      } else {
        const list = (lists || []).find((x) => x.todos);
        if (list) await reminders.save(list.id, { title, due: when.start, dueAllDay: when.allDay, notes });
      }
      onClose();
    } catch (e) { setBusy('error'); }
  };
  const evCals = (lists || []).filter((c) => c.events);
  return (
    <Sheet width={420}>
      <Text style={{ fontSize: 15, fontWeight: 700, color: th.text, textAlign: 'start' }}>{`📅 ${t('mail.alma.addTitle')}`}</Text>
      <TextInput value={title} onChange={setTitle} />
      <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{when.allDay ? formatDate(new Date(when.start), 'long') : `${formatDate(new Date(when.start), 'long')} ${formatTime(new Date(when.start))}`}</Text>
      {evCals.length > 1 ? <Dropdown value={cal} onChange={setCal} width={380} options={evCals.map((c) => [c.id, c.name])} /> : null}
      {busy === 'error' ? <Text style={{ fontSize: 12, color: '#ff453a' }}>{t('mail.alma.failed')}</Text> : null}
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
        <Button label={t('mail.close')} onClick={onClose} />
        {(lists || []).some((x) => x.todos) ? <Button handsDeny label={t('mail.alma.addTask')} disabled={!!busy && busy !== 'error'} onClick={() => add('todo')} /> : null}
        {cal ? <Button primary handsDeny label={t('mail.alma.addEvent')} disabled={!title.trim() || (!!busy && busy !== 'error')} onClick={() => add('event')} /> : null}
      </View>
    </Sheet>
  );
}

// ---- "When they'll read it": the hour this recipient usually writes back, for Schedule Send ----
export function useUsualHour(email) {
  const [h, setH] = useState(null);
  useEffect(() => {
    let live = true;
    setH(null);
    const e = String(email || '').toLowerCase();
    if (!e) return undefined;
    mailRequest('list', { folder: '*inbox', threaded: false, filter: 'all', offset: 0, count: 500 })
      .then((r) => { if (live) setH(usualHour((r.items || []).filter((it) => String(it.email || '').toLowerCase() === e).map((it) => it.date))); })
      .catch(() => {});
    return () => { live = false; };
  }, [email]);
  return h;
}

export function SendTimeHint({ hour, onSchedule }) {
  const th = useTheme();
  if (!hour) return null;
  const at = nextAt(hour.hour);
  return (
    <Text onClick={() => onSchedule(at)} style={{ fontSize: 12, color: th.accent }}>{`✦ ${t('mail.alma.readsAt', { time: formatTime(new Date(at)) })}`}</Text>
  );
}

// ---- meeting prep: the mail with the invitation's people ----
export function MeetingPrepSheet({ event, onClose }) {
  const th = useTheme();
  const [st, setSt] = useState(null);
  useEffect(() => {
    const people = new Set([event.org?.email, ...(event.att || []).map((a) => a.email)].filter(Boolean).map((e) => e.toLowerCase()));
    Promise.all(['*inbox', '*sent'].map((folder) => mailRequest('list', { folder, threaded: false, filter: 'all', offset: 0, count: 500 }).then((r) => r.items || []).catch(() => [])))
      .then(([inbox, sent]) => {
        const mine = [...inbox.filter((it) => people.has(String(it.email || '').toLowerCase())),
          ...sent.filter((it) => String(it.to || '').toLowerCase().split(/[,\s<>]+/).some((e) => people.has(e)))]
          .sort((a, b) => b.date - a.date).slice(0, 12);
        setSt({ list: mine, files: mine.filter((it) => it.att).length, people: [...people] });
      });
  }, []);
  return (
    <Sheet width={560}>
      <Text style={{ fontSize: 15, fontWeight: 700, color: th.text, textAlign: 'start' }}>{`✦ ${t('mail.alma.prepTitle', { title: event.title || '' })}`}</Text>
      {!st ? <Spinner size={14} /> : (
        <>
          <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.alma.prepPeople', { people: st.people.join(', ') })}</Text>
          {st.list.length ? st.list.map((it) => (
            <View key={`${it.acct}|${it.folder}|${it.uid}`} style={{ flexDirection: 'row', gap: 8 }}>
              <Text style={{ width: 70, fontSize: 11, color: th.textDim }}>{listDate(it.date)}</Text>
              <Text style={{ flex: 1, fontSize: 12, color: th.text, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{`${it.att ? '📎 ' : ''}${it.subject || t('mail.noSubject')}`}</Text>
              <Text style={{ width: 130, fontSize: 11, color: th.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'end' }}>{it.from || it.email || ''}</Text>
            </View>
          )) : <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.alma.prepNone')}</Text>}
          {st.files ? <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'start' }}>{t('mail.alma.prepFiles', { count: st.files })}</Text> : null}
          <LocalPrep event={event} mails={st.list} />
        </>
      )}
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end' }}><Button label={t('mail.close')} onClick={onClose} /></View>
    </Sheet>
  );
}

// Mail stage 7: meeting prep across the person's files and notes. lord-server searches the home folder for the meeting's
// title and shows what it found in the session's own sheet (sdk/mailpick.jsx), never to Mail; Mail gets only the name and
// excerpt of the hits the person ticked there (server/src/mail/mailxjobs.h), and those go into Alma's local prompt, fenced
// as data like every mail text. The search and Prepare are the person's (handsDeny).
function LocalPrep({ event, mails }) {
  const th = useTheme();
  const { lang } = useLocale();
  const [st, setSt] = useState({ phase: 'idle', hits: [], list: [], error: '' });
  const search = () => {
    setSt((o) => ({ ...o, phase: 'searching', error: '' }));
    mailLocalSearch(String(event.title || '').slice(0, 200))
      .then((r) => setSt((o) => ({ ...o, phase: 'found', hits: (r.hits || []).slice(0, 30) })))
      .catch((e) => setSt((o) => ({ ...o, phase: 'idle', error: t('mail.alma.prepSearchFailed', { code: e.code || 'failed' }) })));
  };
  const prepare = () => {
    const text = prepText(event, mails, st.hits);
    setSt((o) => ({ ...o, phase: 'preparing', list: [] }));
    const j = almaAsk('summary', baseLang(lang) || 'en', text, (x) => { if (x.phase === 'writing') setSt((o) => ({ ...o, list: bullets(x.text) })); });
    j.promise.then((x) => setSt((o) => ({ ...o, phase: 'done', list: bullets(x) }))).catch(() => setSt((o) => ({ ...o, phase: 'found', error: t('mail.alma.prepFailed') })));
  };
  return (
    <DenyView handsDeny style={{ gap: 6, marginTop: 6 }}>
      {st.phase === 'idle' ? <View style={{ flexDirection: 'row' }}><Button small handsDeny label={t('mail.alma.prepSearch')} onClick={search} /></View> : null}
      {st.phase === 'searching' ? <Spinner size={14} /> : null}
      {st.phase !== 'idle' && st.phase !== 'searching' ? (
        st.hits.length ? (
          <ScrollView style={{ maxHeight: 180 }}>
            {st.hits.map((h, i) => (
              <View key={i} style={{ paddingVertical: 3 }}>
                <Text style={{ fontSize: 12, color: th.text, textAlign: 'start' }}>{h.name}</Text>
                {h.excerpt ? <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'start' }}>{h.excerpt}</Text> : null}
              </View>
            ))}
          </ScrollView>
        ) : <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.alma.prepNoHits')}</Text>
      ) : null}
      {st.phase === 'found' || st.phase === 'done' ? (
        <View style={{ flexDirection: 'row' }}><Button small primary handsDeny disabled={!writingReady()} label={t('mail.alma.prepPrepare')} onClick={prepare} /></View>
      ) : null}
      {st.phase === 'preparing' && !st.list.length ? <Spinner size={14} /> : null}
      {st.list.map((b, i) => <Text key={i} style={{ fontSize: 12, color: th.text, textAlign: 'start' }}>{`• ${b}`}</Text>)}
      {st.error ? <Text style={{ fontSize: 12, color: '#d64545', textAlign: 'start' }}>{st.error}</Text> : null}
    </DenyView>
  );
}
