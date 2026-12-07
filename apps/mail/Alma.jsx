// Alma.jsx — Alma in Mail (Mail roadmap stage 4, docs/MAIL.md "Alma in Mail"): summaries of a message, a conversation or
// today's inbox, a mail shown in the reader's language, smart replies and "answer every question", writing help and
// replies sent in the sender's language. Alma is the local model (writing.c's fixed actions, through the broker in the
// isolated Mail, sdk/writing.jsx writingRun): nothing leaves the computer. A message is data in every request, and what
// Alma writes is only shown as text or put in a draft the person edits and sends: no answer here ever moves, deletes or
// sends anything. With the model off (or Writing turned off) none of this shows.
import { View, Text, useTheme, t, tOptional, Button, Spinner, Dropdown, Toggle, GroupBox, FormRow, Segmented, writingReady, writingRun, useLocale, mailRequest } from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import { Sheet } from './Setup.jsx';
import { messageText, threadText, inboxLines, bullets, replyOptions, needsTranslation, chunks, detectLang, baseLang, LANGS, ALMA_MAX, READ_MODES } from './almamodel.js';
import { useMailAlma, setAlmaPref, mailAlma } from './almastore.js';

export const langName = (c) => tOptional(`languages.${c}`) || c;
const COMMON = ['en', 'es', 'pt', 'fr', 'de', 'it', 'zh-Hans', 'ja'];
export const langOptions = () => [...COMMON, ...LANGS.filter((l) => !COMMON.includes(l)).sort((a, b) => langName(a).localeCompare(langName(b)))].map((l) => [l, langName(l)]);

// One request as a promise: resolves with Alma's text, rejects with an error code. onPart(state) while it streams.
export function almaAsk(action, target, text, onPart) {
  let stop = null;
  const promise = new Promise((resolve, reject) => {
    stop = writingRun({ action, target, text }, (st) => {
      onPart?.(st);
      if (st.phase === 'done') resolve(st.text);
      else if (st.phase === 'error') reject(new Error(st.error || 'llm.failed'));
    });
    if (!stop) reject(new Error('writing.off'));
  });
  promise.catch(() => {});
  return { promise, cancel: () => stop?.() };
}

// A long text translated piece by piece (at most `max` pieces; the rest is said to be left out). onText(textSoFar).
export function translateLong(text, target, onText, max = 4) {
  const pieces = chunks(text, ALMA_MAX);
  const done = [];
  let cur = null, stopped = false;
  const promise = (async () => {
    for (const p of pieces.slice(0, max)) {
      if (stopped) throw new Error('llm.cancelled');
      cur = almaAsk('translate', target, p, (st) => onText?.([...done, st.text].filter(Boolean).join('\n\n')));
      done.push(await cur.promise);
      onText?.(done.join('\n\n'));
    }
    return { text: done.join('\n\n'), cut: pieces.length > max };
  })();
  promise.catch(() => {});
  return { promise, cancel: () => { stopped = true; cur?.cancel(); } };
}

const errKey = (e) => (String(e?.message || e) === 'writing.off' ? 'mail.alma.off' : 'mail.alma.failed');

function Card({ title, onClose, children }) {
  const th = useTheme();
  return (
    <View style={{ gap: 6, padding: 10, paddingHorizontal: 12, borderRadius: 8, backgroundColor: `${th.accent}14`, border: `1px solid ${th.accent}44` }}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
        <Text style={{ flex: 1, fontSize: 12, fontWeight: 600, color: th.text, textAlign: 'start' }}>{`✦ ${title}`}</Text>
        {onClose ? <Text onClick={onClose} style={{ fontSize: 12, color: th.textDim }}>✕</Text> : null}
      </View>
      {children}
    </View>
  );
}

function Working({ text }) {
  const th = useTheme();
  return <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}><Spinner size={12} /><Text style={{ fontSize: 12, color: th.textDim }}>{text || t('mail.alma.working')}</Text></View>;
}

function Points({ list }) {
  const th = useTheme();
  return <View style={{ gap: 3 }}>{list.map((p, i) => <Text key={i} style={{ fontSize: 13, lineHeight: 19, color: th.text, textAlign: 'start' }}>{`• ${p}`}</Text>)}</View>;
}

// The bar under a message's header: Summarize, the translation, smart replies, Answer every question. onTranslated
// ({ text, from } | null) tells the message view to show the translated text instead of the original.
export function MessageAlma({ msg, thread, onTranslated, onReply }) {
  const th = useTheme();
  const { lang } = useLocale();
  const prefs = useMailAlma();
  const ready = !!writingReady();
  const [sum, setSum] = useState(null);          // { phase, list, error }
  const [tr, setTr] = useState(null);            // { phase, text, from, cut, error, shown }
  const [rep, setRep] = useState(null);          // { phase, list, error }
  const jobs = useRef([]);
  const key = `${msg.acct}|${msg.folder}|${msg.uid}`;
  const from = needsTranslation(msg.text || '', lang);
  const stopAll = () => { jobs.current.forEach((j) => j.cancel()); jobs.current = []; };
  useEffect(() => {
    stopAll(); setSum(null); setTr(null); setRep(null); onTranslated?.(null);
    if (ready && from && prefs.translateRead === 'auto') translate();
    return stopAll;
  }, [key, ready]);
  if (!ready) return null;
  const ui = baseLang(lang) || 'en';
  const summarize = () => {
    const many = (thread || []).length > 1;
    const text = many ? threadText(thread) : messageText(msg);
    if (!text) return;
    setSum({ phase: 'working', list: [] });
    const j = almaAsk('summary', ui, text, (st) => { if (st.phase === 'writing') setSum({ phase: 'working', list: bullets(st.text) }); });
    jobs.current.push(j);
    j.promise.then((x) => setSum({ phase: 'done', list: bullets(x) })).catch((e) => setSum({ phase: 'error', list: [], error: errKey(e) }));
  };
  function translate() {
    const src = (msg.text || '').trim();
    if (!src) return;
    setTr({ phase: 'working', text: '', from, shown: true });
    const j = translateLong(src, ui, (x) => { setTr((o) => (o ? { ...o, text: x } : o)); });
    jobs.current.push(j);
    j.promise.then((r) => { setTr({ phase: 'done', text: r.text, from, cut: r.cut, shown: true }); onTranslated?.({ text: r.text, from }); })
      .catch((e) => setTr({ phase: 'error', text: '', from, error: errKey(e) }));
  }
  const showOriginal = (shown) => { setTr((o) => ({ ...o, shown })); onTranslated?.(shown && tr?.text ? { text: tr.text, from } : null); };
  const replies = () => {
    const text = messageText(msg);
    if (!text) return;
    setRep({ phase: 'working', list: [] });
    const j = almaAsk('replies', '', text);
    jobs.current.push(j);
    j.promise.then((x) => setRep({ phase: 'done', list: replyOptions(x) })).catch((e) => setRep({ phase: 'error', list: [], error: errKey(e) }));
  };
  const answer = () => {
    const text = messageText(msg);
    if (!text) return;
    setRep({ phase: 'working', list: [], answering: true });
    const j = almaAsk('answer', '', text);
    jobs.current.push(j);
    j.promise.then((x) => { setRep(null); onReply?.(x); }).catch((e) => setRep({ phase: 'error', list: [], error: errKey(e) }));
  };
  const chip = (label, onClick, on) => (
    <View onClick={onClick} style={{ paddingHorizontal: 10, height: 24, borderRadius: 12, justifyContent: 'center', backgroundColor: on ? `${th.accent}33` : th.control, border: `1px solid ${th.separator}` }}>
      <Text style={{ fontSize: 12, color: th.text, whiteSpace: 'nowrap' }}>{label}</Text>
    </View>
  );
  return (
    <View style={{ gap: 8 }}>
      <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 6, alignItems: 'center' }}>
        {chip(`✦ ${t((thread || []).length > 1 ? 'mail.alma.summarizeThread' : 'mail.alma.summarize')}`, summarize, !!sum)}
        {from && !tr && prefs.translateRead !== 'off' ? chip(t('mail.alma.translateFrom', { lang: langName(from) }), translate) : null}
        {prefs.smartReplies && onReply ? chip(t('mail.alma.smartReplies'), replies, !!rep && !rep.answering) : null}
        {onReply ? chip(t('mail.alma.answerAll'), answer, !!rep?.answering) : null}
      </View>
      {tr ? (
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
          {tr.phase === 'working' ? <Working text={t('mail.alma.translating', { lang: langName(tr.from) })} />
            : tr.phase === 'error' ? <Text style={{ fontSize: 12, color: '#ff453a' }}>{t(tr.error)}</Text>
              : <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{tr.shown ? t('mail.alma.translatedFrom', { lang: langName(tr.from) }) : t('mail.alma.original')}</Text>}
          {tr.phase === 'done' ? <Text onClick={() => showOriginal(!tr.shown)} style={{ fontSize: 12, color: th.accent }}>{tr.shown ? t('mail.alma.showOriginal') : t('mail.alma.showTranslation')}</Text> : null}
          {tr.cut && tr.shown ? <Text style={{ fontSize: 11, color: th.textDim }}>{t('mail.alma.cut')}</Text> : null}
        </View>
      ) : null}
      {sum ? (
        <Card title={t('mail.alma.summary')} onClose={() => setSum(null)}>
          {sum.list.length ? <Points list={sum.list} /> : null}
          {sum.phase === 'working' && !sum.list.length ? <Working /> : null}
          {sum.phase === 'error' ? <Text style={{ fontSize: 12, color: '#ff453a' }}>{t(sum.error)}</Text> : null}
          {sum.phase === 'done' ? (
            <View style={{ flexDirection: 'row', gap: 8 }}>
              <Button small label={t('mail.reply')} onClick={() => onReply?.('')} />
            </View>
          ) : null}
          <Text style={{ fontSize: 10, color: th.textDim, textAlign: 'start' }}>{t('mail.alma.local')}</Text>
        </Card>
      ) : null}
      {rep ? (
        <Card title={rep.answering ? t('mail.alma.answerAll') : t('mail.alma.smartReplies')} onClose={() => setRep(null)}>
          {rep.phase === 'working' ? <Working text={rep.answering ? t('mail.alma.answering') : null} /> : null}
          {rep.phase === 'error' ? <Text style={{ fontSize: 12, color: '#ff453a' }}>{t(rep.error)}</Text> : null}
          {rep.list.map((r, i) => (
            <View key={i} onClick={() => onReply?.(r)} style={{ padding: 8, borderRadius: 8, backgroundColor: th.control }}>
              <Text style={{ fontSize: 13, color: th.text, textAlign: 'start' }}>{r}</Text>
            </View>
          ))}
          {rep.phase === 'done' ? <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'start' }}>{t('mail.alma.repliesHint')}</Text> : null}
        </Card>
      ) : null}
    </View>
  );
}

// "Summarize Inbox": what matters today, from the messages received since midnight (sender, subject, first words).
export function InboxSummarySheet({ scope, onClose }) {
  const th = useTheme();
  const { lang } = useLocale();
  const [st, setSt] = useState({ phase: 'loading', list: [], count: 0 });
  useEffect(() => {
    let job = null, live = true;
    const since = new Date(); since.setHours(0, 0, 0, 0);
    (async () => {
      try {
        const r = await mailRequest('list', { folder: '*inbox', ...(scope ? { accts: scope } : {}), threaded: false, filter: 'all', offset: 0, count: 60 });
        const text = inboxLines(r.items || [], since.getTime());
        if (!live) return;
        const count = text ? text.split('\n').length : 0;
        if (!count) { setSt({ phase: 'empty', list: [], count: 0 }); return; }
        setSt({ phase: 'working', list: [], count });
        job = almaAsk('inbox', baseLang(lang) || 'en', text, (s) => { if (live && s.phase === 'writing') setSt({ phase: 'working', list: bullets(s.text), count }); });
        const x = await job.promise;
        if (live) setSt({ phase: 'done', list: bullets(x), count });
      } catch (e) { if (live) setSt({ phase: 'error', list: [], count: 0, error: errKey(e) }); }
    })();
    return () => { live = false; job?.cancel(); };
  }, []);
  return (
    <Sheet width={480}>
      <Text style={{ fontSize: 15, fontWeight: 700, color: th.text, textAlign: 'start' }}>{`✦ ${t('mail.alma.inboxTitle')}`}</Text>
      {st.count ? <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.alma.inboxCount', { count: st.count })}</Text> : null}
      {st.phase === 'loading' || (st.phase === 'working' && !st.list.length) ? <Working /> : null}
      {st.phase === 'empty' ? <Text style={{ fontSize: 13, color: th.textDim, textAlign: 'start' }}>{t('mail.alma.inboxEmpty')}</Text> : null}
      {st.phase === 'error' ? <Text style={{ fontSize: 13, color: '#ff453a', textAlign: 'start' }}>{t(st.error)}</Text> : null}
      {st.list.length ? <Points list={st.list} /> : null}
      <Text style={{ fontSize: 10, color: th.textDim, textAlign: 'start' }}>{t('mail.alma.local')}</Text>
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end' }}><Button label={t('mail.close')} onClick={onClose} /></View>
    </Sheet>
  );
}

// ---- Compose ----

// The ✨ Alma menu of a compose window. api: { selection() → { text, range } | null, own() → { text, range } | null,
// open(job) the writing panel on that range, original (the replied message's text, or ''), onTranslateTo(lang) }.
export function almaComposeItems(api) {
  if (!writingReady()) return [];
  const on = (action) => () => {
    const s = api.selection() || api.own();
    if (s && s.text.trim()) api.open({ action, target: null, text: [...s.text].slice(0, ALMA_MAX).join(''), range: s.range });
  };
  return [
    { label: t('writing.action.fix'), onClick: on('fix') },
    { label: t('writing.action.improve'), onClick: on('improve') },
    { label: t('writing.action.shorter'), onClick: on('shorter') },
    { label: t('writing.action.formal'), onClick: on('formal') },
    { label: t('writing.action.friendly'), onClick: on('friendly') },
    '-',
    ...(api.original ? [{ label: t('mail.alma.answerAll'), onClick: () => api.answer() }] : []),
    { label: t('mail.alma.sendIn'), onClick: () => api.chooseLanguage() },
  ];
}

export function LanguageSheet({ value, onDone, onCancel }) {
  const th = useTheme();
  const [v, setV] = useState(value || 'en');
  return (
    <Sheet width={380}>
      <Text style={{ fontSize: 15, fontWeight: 700, color: th.text, textAlign: 'start' }}>{t('mail.alma.sendIn')}</Text>
      <Text style={{ fontSize: 12, color: th.textDim, lineHeight: 1.4, textAlign: 'start' }}>{t('mail.alma.sendInHint')}</Text>
      <Dropdown value={v} onChange={setV} width={340} options={langOptions()} />
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
        {value ? <Button label={t('mail.alma.sendInOff')} onClick={() => onDone('')} /> : null}
        <Button label={t('mail.close')} onClick={onCancel} />
        <Button primary label={t('mail.alma.sendInOk')} onClick={() => onDone(v)} />
      </View>
    </Sheet>
  );
}

// The bar under the subject while a reply will go out in another language
export function SendInBar({ to, onChange, onOff }) {
  const th = useTheme();
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, paddingHorizontal: 12, height: 30, backgroundColor: `${th.accent}1c` }}>
      <Text style={{ flex: 1, fontSize: 12, color: th.text, textAlign: 'start' }}>{`✦ ${t('mail.alma.willSendIn', { lang: langName(to) })}`}</Text>
      <Text onClick={onChange} style={{ fontSize: 12, color: th.accent }}>{t('mail.alma.change')}</Text>
      <Text onClick={onOff} style={{ fontSize: 12, color: th.accent }}>{t('mail.alma.sendInOff')}</Text>
    </View>
  );
}

// Before a reply goes out in another language: the translation, how it reads back in the person's language, and
// Send / Send both / Edit. onSend({ text, both }) gets the translated text; the own words are kept on this computer.
export function TranslateSendSheet({ own, to, onSend, onCancel }) {
  const th = useTheme();
  const { lang } = useLocale();
  const mine = baseLang(lang) || detectLang(own) || 'en';
  const [st, setSt] = useState({ phase: 'working', text: '', back: '', backPhase: '' });
  useEffect(() => {
    let back = null;
    const j = translateLong(own, to, (x) => setSt((o) => ({ ...o, text: x })));
    j.promise.then((r) => {
      setSt((o) => ({ ...o, phase: 'done', text: r.text, cut: r.cut, backPhase: 'working' }));
      back = translateLong(r.text, mine, (x) => setSt((o) => ({ ...o, back: x })));
      return back.promise.then((b) => setSt((o) => ({ ...o, back: b.text, backPhase: 'done' })));
    }).catch((e) => setSt((o) => ({ ...o, phase: o.phase === 'done' ? 'done' : 'error', backPhase: o.phase === 'done' ? 'error' : '', error: errKey(e) })));
    return () => { j.cancel(); back?.cancel(); };
  }, []);
  const box = (label, text, busy) => (
    <View style={{ gap: 4 }}>
      <Text style={{ fontSize: 11, fontWeight: 600, color: th.textDim, textAlign: 'start' }}>{label}</Text>
      <View style={{ maxHeight: 180, overflow: 'hidden', padding: 10, borderRadius: 8, backgroundColor: th.control }}>
        {text ? <Text style={{ fontSize: 13, lineHeight: 19, color: th.text, textAlign: 'start', whiteSpace: 'pre-wrap' }}>{text}</Text> : busy ? <Working /> : null}
      </View>
    </View>
  );
  const ok = st.phase === 'done' && !!st.text && !st.cut;
  return (
    <Sheet width={560}>
      <Text style={{ fontSize: 15, fontWeight: 700, color: th.text, textAlign: 'start' }}>{`✦ ${t('mail.alma.previewTitle', { lang: langName(to) })}`}</Text>
      {box(t('mail.alma.previewSent', { lang: langName(to) }), st.text, st.phase === 'working')}
      {st.phase === 'done' ? box(t('mail.alma.previewBack', { lang: langName(mine) }), st.back, st.backPhase === 'working') : null}
      {st.phase === 'error' ? <Text style={{ fontSize: 12, color: '#ff453a', textAlign: 'start' }}>{t(st.error)}</Text> : null}
      {st.cut ? <Text style={{ fontSize: 12, color: '#ff9f0a', textAlign: 'start' }}>{t('mail.alma.tooLongToSend')}</Text> : null}
      <Text style={{ fontSize: 11, color: th.textDim, lineHeight: 1.4, textAlign: 'start' }}>{t('mail.alma.ownCopyHint')}</Text>
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
        <Button label={t('mail.alma.edit')} onClick={onCancel} />
        <Button final label={t('mail.alma.sendBoth')} disabled={!ok} onClick={() => onSend({ text: st.text, both: true })} />
        <Button primary final label={t('mail.compose.send')} disabled={!ok} onClick={() => onSend({ text: st.text, both: false })} />
      </View>
    </Sheet>
  );
}

// ---- Settings → Alma ----
export function AlmaSettings() {
  const th = useTheme();
  const p = useMailAlma();
  const ready = !!writingReady();
  const toggled = (label, on, onChange) => <FormRow label={label}><Toggle on={on} onChange={onChange} /></FormRow>;
  return (
    <>
      {!ready ? <Text style={{ fontSize: 12, color: th.textDim, lineHeight: 1.4, textAlign: 'start' }}>{t('mail.alma.off')}</Text> : null}
      <GroupBox footer={t('mail.alma.set.readHint')}>
        <FormRow label={t('mail.alma.set.read')}>
          <Segmented small value={p.translateRead} onChange={(v) => setAlmaPref('translateRead', v)}
            options={READ_MODES.map((m) => [m, t(`mail.alma.set.read.${m}`)])} />
        </FormRow>
      </GroupBox>
      <GroupBox footer={t('mail.alma.set.replyHint')}>
        {toggled(t('mail.alma.set.reply'), p.replyInTheirs, (v) => setAlmaPref('replyInTheirs', v))}
        {toggled(t('mail.alma.set.smart'), p.smartReplies, (v) => setAlmaPref('smartReplies', v))}
      </GroupBox>
      <GroupBox footer={t('mail.alma.set.ownHint')}>
        <FormRow label={t('mail.alma.set.own', { count: Object.keys(p.own || {}).length })}>
          <Button small label={t('mail.alma.set.ownClear')} disabled={!Object.keys(p.own || {}).length} onClick={() => mailAlma.set((x) => ({ ...x, own: {} }))} />
        </FormRow>
      </GroupBox>
      <GroupBox>
        <View style={{ gap: 6, padding: 4 }}>
          <Text style={{ fontSize: 13, fontWeight: 600, color: th.text, textAlign: 'start' }}>{t('mail.alma.set.tiers')}</Text>
          {['own', 'ask', 'never'].map((k) => <Text key={k} style={{ fontSize: 12, lineHeight: 1.4, color: th.text, textAlign: 'start' }}>{t(`mail.alma.set.tiers.${k}`, { focused: t('mail.tab.focused'), other: t('mail.tab.other') })}</Text>)}
        </View>
      </GroupBox>
      <Text style={{ fontSize: 11, color: th.textDim, lineHeight: 1.4, textAlign: 'start' }}>{t('mail.alma.local')}</Text>
    </>
  );
}
