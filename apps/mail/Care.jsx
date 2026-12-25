// Care.jsx — Mail roadmap stage 6, "rules, inbox care and voice" (docs/MAIL.md): Settings → Rules, Automatic replies and
// Inbox care, focus mode in Notifications, and in the message: Unsubscribe and Read Aloud.
//
// Rules and automatic replies live in the accounts file and lord-maild runs them (server/src/mail/rulesd.c,
// autoreplyd.c). lord-server refuses an AI agent's change to them (brokermail.c: only display fields), so these
// sections are the person's own (handsDeny). Unsubscribing makes the one request Mail sends to a list's server (RFC 8058,
// approved 2026-11-30): only on the person's press (final, handsDeny), only to the host the message names, and lord-server
// lets lord-maild reach it once (mail/unsubgate.c). A mailto: unsubscribe is a mail the person sends from the compose
// window; a web page is shown as an address to copy (Mail opens no browser).
//
// Dictation: the microphone was approved for it (2026-11-30), but LordOS has no speech recognition engine yet (the Ear,
// Whisper, is "coming soon" in Settings → AI), so there is no Dictate button: it comes with the engine.
import {
  View, Text, useTheme, useStore, t, wm, Button, TextInput, TextArea, Toggle, Segmented, Checkbox, GroupBox, FormRow, Dropdown, Spinner,
  mailConfig, mailStatus, mailRequest, accountNames, mailProfiles, onMailEvent, formatDate, clipboard, speak, stopSpeaking, speakAvailable, speaking,
  mailFocusModeOf, cleanMailFocusMode, setMailFocusMode, weekdayName, DenyView } from '@lordos/sdk';
import { useEffect, useState } from 'react';
import { Sheet } from './Setup.jsx';
import { saveCfg } from './saving.js';
import { careGroups, findSender, trashFound, untrash } from './caremodel.js';
import { failure } from './actionmodel.js';
import { FIELDS, OPS_OF, CONDS_MAX, rulesOf, newRule, saveRule, removeRule, moveRule, parseRuleWords, describeRule, cleanRule, ruleOk } from './rulesmodel.js';

function useCfg() {
  useStore(mailStatus);
  return mailConfig.get();
}
const dim = (th) => ({ fontSize: 12, color: th.textDim, textAlign: 'start', lineHeight: 1.45 });

// ---------------------------------------------------------------- Rules

function CondRow({ c, onChange, onRemove }) {
  const ops = OPS_OF[c.field] || [];
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
      <Dropdown small width={130} value={c.field} onChange={(f) => onChange({ field: f, op: (OPS_OF[f] || [])[0] || 'is', value: c.value || '' })}
        options={FIELDS.map((f) => [f, t(`mail.rules.field.${f}`)])} />
      {ops.length ? <Dropdown small width={130} value={c.op || ops[0]} onChange={(op) => onChange({ ...c, op })} options={ops.map((o) => [o, t(`mail.rules.op.${o}`)])} /> : null}
      {ops.length ? <View style={{ flex: 1 }}><TextInput value={c.value || ''} onChange={(value) => onChange({ ...c, value })} /></View> : <View style={{ flex: 1 }} />}
      <Button small plain label="✕" accessibilityLabel={t('mail.rules.removeCond')} onClick={onRemove} />
    </View>
  );
}

function CondList({ title, list, onChange, min }) {
  const th = useTheme();
  const set = (i, c) => onChange(list.map((x, k) => (k === i ? c : x)));
  return (
    <View style={{ gap: 6 }}>
      <Text style={{ fontSize: 12, fontWeight: 600, color: th.text, textAlign: 'start' }}>{title}</Text>
      {list.map((c, i) => <CondRow key={i} c={c} onChange={(n) => set(i, n)} onRemove={() => { if (list.length > min) onChange(list.filter((_, k) => k !== i)); }} />)}
      {list.length < CONDS_MAX ? <View style={{ flexDirection: 'row' }}><Button small label={t('mail.rules.addCond')} onClick={() => onChange([...list, { field: 'subject', op: 'contains', value: '' }])} /></View> : null}
    </View>
  );
}

function RuleSheet({ rule, folders, accounts, onSave, onClose }) {
  const th = useTheme();
  const [r, setR] = useState(rule);
  const [test, setTest] = useState(null);
  const d = r.do || {};
  const place = d.move ? 'move' : d.trash ? 'trash' : d.junk ? 'junk' : 'none';
  const setDo = (patch) => setR({ ...r, do: { ...d, ...patch } });
  const setPlace = (p) => setR({ ...r, do: { ...d, move: p === 'move' ? (d.move || folders[0]?.[0] || 'Archive') : undefined, trash: p === 'trash' || undefined, junk: p === 'junk' || undefined } });
  const when = r.when || ['new'];
  const toggleWhen = (w, on) => setR({ ...r, when: on ? [...new Set([...when, w])] : when.filter((x) => x !== w) });
  const clean = cleanRule(r);
  const ok = ruleOk(clean);
  const runTest = async () => {
    setTest({ busy: true });
    try { setTest(await mailRequest('rules-test', { rule: clean, days: 30 })); } catch (e) { setTest({ error: true }); }
  };
  return (
    <Sheet width={640}>
      <Text style={{ fontSize: 15, fontWeight: 700, color: th.text, textAlign: 'start' }}>{t(rule.name || rulesOf(mailConfig.get()).some((x) => x.id === rule.id) ? 'mail.rules.edit' : 'mail.rules.new')}</Text>
      <FormRow label={t('mail.rules.name')}><View style={{ width: 320 }}><TextInput value={r.name || ''} onChange={(name) => setR({ ...r, name })} placeholder={t('mail.rules.namePh')} /></View></FormRow>
      <FormRow label={t('mail.rules.account')}>
        <Dropdown small width={320} value={r.acct || ''} onChange={(acct) => setR({ ...r, acct })} options={[['', t('mail.rules.everyAccount')], ...accounts]} />
      </FormRow>
      <FormRow label={t('mail.rules.match')}>
        <Segmented small value={r.match === 'any' ? 'any' : 'all'} onChange={(match) => setR({ ...r, match })} options={[['all', t('mail.rules.matchAll')], ['any', t('mail.rules.matchAny')]]} />
      </FormRow>
      <CondList title={t('mail.rules.if')} list={r.if || []} min={1} onChange={(l) => setR({ ...r, if: l })} />
      <CondList title={t('mail.rules.unless')} list={r.unless || []} min={0} onChange={(l) => setR({ ...r, unless: l })} />
      <Text style={{ fontSize: 12, fontWeight: 600, color: th.text, textAlign: 'start' }}>{t('mail.rules.then')}</Text>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, flexWrap: 'wrap' }}>
        <Segmented small value={place} onChange={setPlace}
          options={[['none', t('mail.rules.stay')], ['move', t('mail.rules.act.move')], ['trash', t('mail.rules.act.trash')], ['junk', t('mail.rules.act.junk')]]} />
        {place === 'move' ? <Dropdown small width={200} value={d.move} onChange={(move) => setDo({ move })} options={folders.some(([n]) => n === d.move) ? folders : [...folders, [d.move, d.move]]} /> : null}
      </View>
      <View style={{ flexDirection: 'row', gap: 16, flexWrap: 'wrap' }}>
        <Checkbox label={t('mail.rules.act.read')} checked={!!d.read} onChange={(v) => setDo({ read: v })} />
        <Checkbox label={t('mail.rules.act.flag')} checked={!!d.flag} onChange={(v) => setDo({ flag: v })} />
        <Checkbox label={t('mail.rules.act.stop')} checked={!!d.stop} onChange={(v) => setDo({ stop: v })} />
      </View>
      <View style={{ flexDirection: 'row', gap: 16 }}>
        <Checkbox label={t('mail.rules.whenNew')} checked={when.includes('new')} onChange={(v) => toggleWhen('new', v)} />
        <Checkbox label={t('mail.rules.whenManual')} checked={when.includes('manual')} onChange={(v) => toggleWhen('manual', v)} />
      </View>
      {ok ? <Text style={dim(th)}>{describeRule(clean, t)}</Text> : <Text style={dim(th)}>{t('mail.rules.incomplete')}</Text>}
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
        <Button small label={t('mail.rules.test')} disabled={!ok} onClick={runTest} />
        {test?.busy ? <Spinner size={13} /> : null}
        {test && !test.busy ? <Text style={{ flex: 1, ...dim(th) }}>{test.error ? t('mail.alma.failed') : t('mail.rules.tested', { count: test.count })}</Text> : null}
      </View>
      {test?.items?.length ? (
        <View style={{ gap: 2 }}>
          {test.items.slice(0, 6).map((it) => (
            <View key={`${it.acct}|${it.uid}`} style={{ flexDirection: 'row', gap: 8 }}>
              <Text style={{ width: 130, fontSize: 12, color: th.text, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{it.from}</Text>
              <Text style={{ flex: 1, fontSize: 12, color: th.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{it.subject || t('mail.noSubject')}</Text>
            </View>
          ))}
        </View>
      ) : null}
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
        <Button label={t('mail.cancel')} onClick={onClose} />
        <Button primary handsDeny label={t('mail.compose.save')} disabled={!ok} onClick={() => onSave(clean)} />
      </View>
    </Sheet>
  );
}

// the folder names of the mail accounts (for "move to"), from lord-maild
function useFolders() {
  const [f, setF] = useState([]);
  useEffect(() => {
    mailRequest('folders', {}).then((r) => {
      // [IMAP name (what lord-maild moves to), the name shown]
      const names = new Map();
      for (const a of r.accounts || []) for (const x of a.folders || []) if (!x.noselect && !['inbox', 'trash', 'junk', 'drafts', 'sent'].includes(x.special)) names.set(x.name, x.display || x.name);
      setF([...names].sort((a, b) => a[1].localeCompare(b[1])));
    }).catch(() => {});
  }, []);
  return f;
}

export function Rules() {
  const th = useTheme();
  const cfg = useCfg();
  const list = rulesOf(cfg);
  const names = accountNames(cfg.accounts);
  const accounts = cfg.accounts.filter((a) => a.kind === 'mail').map((a) => [a.id, names.get(a.id) || a.email]);
  const folders = useFolders();
  const [edit, setEdit] = useState(null);
  const [words, setWords] = useState('');
  const [wordsErr, setWordsErr] = useState('');
  const [ran, setRan] = useState(null);
  const fromWords = () => {
    const r = parseRuleWords(words);
    if (!r.rule) { setWordsErr(t('mail.rules.wordsUnclear')); return; }
    setWordsErr('');
    setEdit({ ...r.rule, id: newRule(list).id });
  };
  const runNow = async (id) => {
    setRan({ busy: true });
    try { const r = await mailRequest('rules-run', id ? { id } : {}); setRan({ count: r.caught || 0 }); } catch (e) { setRan({ error: true }); }
  };
  return (
    <View style={{ gap: 12 }}>
      <Text style={dim(th)}>{t('mail.rules.intro')}</Text>
      <GroupBox>
        {list.length ? list.map((r, i) => (
          <View key={r.id} style={{ flexDirection: 'row', alignItems: 'center', gap: 8, paddingVertical: 6 }}>
            <Toggle accessibilityLabel={r.name || t('mail.rules.untitled', { n: i + 1 })} on={r.on !== false} onChange={(on) => saveCfg((c) => saveRule(c, { ...r, on }).cfg)} />
            <View style={{ flex: 1, gap: 2 }}>
              <Text style={{ fontSize: 13, fontWeight: 600, color: th.text, textAlign: 'start' }}>{r.name || t('mail.rules.untitled', { n: i + 1 })}</Text>
              <Text style={{ fontSize: 11, color: th.textDim, textAlign: 'start' }}>{describeRule(r, t)}</Text>
            </View>
            <Button small plain label="↑" accessibilityLabel={t('mail.rules.up')} disabled={!i} onClick={() => saveCfg((c) => moveRule(c, r.id, -1))} />
            <Button small plain label="↓" accessibilityLabel={t('mail.rules.down')} disabled={i === list.length - 1} onClick={() => saveCfg((c) => moveRule(c, r.id, 1))} />
            <Button small label={t('mail.sched.edit')} onClick={() => setEdit(r)} />
            <Button small handsDeny label={t('mail.rules.runOne')} onClick={() => runNow(r.id)} />
            <Button small plain handsDeny label={t('mail.tpl.remove')} onClick={() => saveCfg((c) => removeRule(c, r.id))} />
          </View>
        )) : <Text style={dim(th)}>{t('mail.rules.none')}</Text>}
      </GroupBox>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
        <Button handsDeny label={t('mail.rules.new')} onClick={() => setEdit(newRule(list))} />
        <Button handsDeny label={t('mail.rules.runNow')} disabled={!list.some((r) => r.on !== false && (r.when || []).includes('manual'))} onClick={() => runNow()} />
        {ran?.busy ? <Spinner size={13} /> : null}
        {ran && !ran.busy ? <Text style={dim(th)}>{ran.error ? t('mail.alma.failed') : t('mail.rules.ran', { count: ran.count })}</Text> : null}
      </View>
      <GroupBox title={t('mail.rules.words')} footer={wordsErr || t('mail.rules.wordsHint')}>
        <View style={{ flexDirection: 'row', gap: 6 }}>
          <View style={{ flex: 1 }}><TextInput value={words} onChange={setWords} onSubmit={fromWords} placeholder={t('mail.rules.wordsPh')} /></View>
          <Button small label={t('mail.rules.read')} disabled={!words.trim()} onClick={fromWords} />
        </View>
      </GroupBox>
      {edit ? <RuleSheet rule={edit} folders={folders} accounts={accounts} onClose={() => setEdit(null)}
        onSave={async (r) => { const res = saveRule(mailConfig.get(), r); if (!res.ok || await saveCfg(() => res.cfg)) setEdit(null); }} /> : null}
    </View>
  );
}

// ---------------------------------------------------------------- Automatic replies (IMAP accounts)

const ymd = (ms) => { if (!ms) return ''; const d = new Date(ms); return `${d.getFullYear()}-${String(d.getMonth() + 1).padStart(2, '0')}-${String(d.getDate()).padStart(2, '0')}`; };
const fromYmd = (s, end) => { const m = /^(\d{4})-(\d{2})-(\d{2})$/.exec(String(s || '').trim()); if (!m) return 0; const d = new Date(Number(m[1]), Number(m[2]) - 1, Number(m[3]), end ? 23 : 0, end ? 59 : 0); return Number.isNaN(d.getTime()) ? NaN : d.getTime(); };

export function AutoReplies() {
  const th = useTheme();
  const cfg = useCfg();
  const names = accountNames(cfg.accounts);
  // Microsoft accounts get theirs from the server's mailbox settings (stage 5); here, the IMAP accounts
  const mail = cfg.accounts.filter((a) => a.kind === 'mail' && a.auth !== 'oauth2');
  const [sel, setSel] = useState(mail[0]?.id || '');
  const a = mail.find((x) => x.id === sel);
  const cur = a?.autoReply || {};
  const [f, setFState] = useState(null);
  const [savedNote, setSavedNote] = useState(false);   // "Saved." beside the button, until the form changes (QA ws226: Save said nothing)
  const setF = (v) => { setSavedNote(false); setFState(v); };
  useEffect(() => { setF({ on: !!cur.on, subject: cur.subject || '', text: cur.text || '', from: ymd(cur.from), until: ymd(cur.until), days: cur.days || 4, knownOnly: !!cur.knownOnly }); }, [sel]);
  if (!mail.length) return <Text style={dim(th)}>{t('mail.auto.noImap')}</Text>;
  if (!f) return null;
  const from = fromYmd(f.from, false), until = fromYmd(f.until, true);
  const bad = Number.isNaN(from) || Number.isNaN(until) || (from && until && until < from) || (f.on && !f.text.trim()) || f.text.length > 8000 || f.subject.length > 200 || /[\r\n]/.test(f.subject);
  const save = () => {
    if (bad) return;
    const v = { on: f.on, subject: f.subject.trim(), text: f.text, from: from || 0, until: until || 0, days: Math.max(1, Math.min(30, Number(f.days) || 4)), knownOnly: f.knownOnly };
    Promise.resolve(saveCfg((c) => ({ ...c, accounts: c.accounts.map((x) => (x.id === a.id ? { ...x, autoReply: v } : x)) }))).then((ok) => setSavedNote(!!ok));
  };
  return (
    <View style={{ gap: 12 }}>
      <Text style={dim(th)}>{t('mail.auto.intro')}</Text>
      {mail.length > 1 ? <FormRow label={t('mail.rules.account')}><Dropdown small width={300} value={sel} onChange={setSel} options={mail.map((x) => [x.id, names.get(x.id) || x.email])} /></FormRow> : null}
      <GroupBox>
        <FormRow label={t('mail.auto.on')}><Toggle on={f.on} onChange={(on) => setF({ ...f, on })} /></FormRow>
        <FormRow label={t('mail.auto.subject')}><View style={{ width: 320 }}><TextInput value={f.subject} onChange={(subject) => setF({ ...f, subject })} placeholder={t('mail.auto.subjectPh')} /></View></FormRow>
        <View style={{ gap: 4 }}>
          <Text style={{ fontSize: 13, color: th.text, textAlign: 'start' }}>{t('mail.auto.text')}</Text>
          <TextArea value={f.text} onChange={(text) => setF({ ...f, text })} rows={6} placeholder={t('mail.auto.textPh')} />
        </View>
        <FormRow label={t('mail.auto.from')}><View style={{ width: 160 }}><TextInput value={f.from} onChange={(v) => setF({ ...f, from: v })} placeholder="2026-12-24" /></View></FormRow>
        <FormRow label={t('mail.auto.until')}><View style={{ width: 160 }}><TextInput value={f.until} onChange={(v) => setF({ ...f, until: v })} placeholder="2027-01-06" /></View></FormRow>
        <FormRow label={t('mail.auto.days')}>
          <Dropdown small width={160} value={String(f.days)} onChange={(d) => setF({ ...f, days: Number(d) })} options={[1, 2, 4, 7, 14, 30].map((n) => [String(n), t('mail.auto.everyDays', { count: n })])} />
        </FormRow>
        <FormRow label={t('mail.auto.knownOnly')}><Toggle on={f.knownOnly} onChange={(knownOnly) => setF({ ...f, knownOnly })} /></FormRow>
      </GroupBox>
            {bad && (f.from || f.until || f.on) ? <Text style={{ fontSize: 12, color: '#ff453a', textAlign: 'start' }}>{t('mail.auto.bad')}</Text> : null}
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end', alignItems: 'center', gap: 10 }}>
        {savedNote ? <Text accessibilityRole="status" style={{ fontSize: 12, color: '#30a46c' }}>{`✓ ${t('mail.ms.saved')}`}</Text> : null}
        <Button primary handsDeny label={t('mail.compose.save')} disabled={bad} onClick={save} />
      </View>
    </View>
  );
}

// ---------------------------------------------------------------- Unsubscribe

// the unsubscribe sheet of one message: what it offers, then the person's choice
export function UnsubscribeSheet({ target, onClose, onDone }) {
  const th = useTheme();
  const [info, setInfo] = useState(null);
  const [st, setSt] = useState('');
  useEffect(() => {
    const at = { acct: target.acct, folder: target.folder, uid: target.uid };
    // the message's headers come from its cached copy: one not downloaded yet is opened first (as reading it would)
    const info = () => mailRequest('unsubscribe', { ...at, mode: 'info' });
    info().catch((e) => (e?.code === 'not-cached' ? mailRequest('open', at).then(info) : Promise.reject(e)))
      .then(setInfo).catch((e) => setInfo({ error: String(e?.code || 'none') }));
  }, []);
  const post = async () => {
    setSt('busy');
    try { await mailRequest('unsubscribe', { acct: target.acct, folder: target.folder, uid: target.uid, mode: 'post', host: info.host }); setSt('done'); onDone?.(); } catch (e) { setSt(`error:${e?.code || ''}`); }
  };
  const write = () => {
    const m = info.mailto;
    wm.open('mail', { new: true, args: { compose: { acct: target.acct, kind: 'new', to: [{ name: '', email: m.to }], subject: m.subject || 'unsubscribe', body: m.body || '', noSignature: true } } });
    onClose();
  };
  return (
    <Sheet width={480}>
      <Text style={{ fontSize: 15, fontWeight: 700, color: th.text, textAlign: 'start' }}>{t('mail.unsub.title')}</Text>
      {target.name || target.email ? <Text style={dim(th)}>{t('mail.unsub.from', { who: target.name || target.email })}</Text> : null}
      {!info ? <Spinner size={14} /> : info.error ? <Text style={dim(th)}>{t(info.error === 'not-cached' ? 'mail.unsub.notCached' : 'mail.unsub.none')}</Text> : (
        <>
          {info.oneClick ? <Text style={dim(th)}>{t('mail.unsub.oneClick', { host: info.host })}</Text> : null}
          {!info.oneClick && info.mailto ? <Text style={dim(th)}>{t('mail.unsub.byMail', { to: info.mailto.to })}</Text> : null}
          {!info.oneClick && !info.mailto && info.https ? (
            <View style={{ gap: 6 }}>
              <Text style={dim(th)}>{t('mail.unsub.web')}</Text>
              <Text selectable style={{ fontSize: 12, color: th.text, textAlign: 'start', wordBreak: 'break-all' }}>{info.https}</Text>
              <View style={{ flexDirection: 'row' }}><Button small label={t('mail.links.copy')} onClick={() => clipboard.set(info.https)} /></View>
            </View>
          ) : null}
          {st === 'done' ? <Text style={{ fontSize: 13, color: '#30d158', textAlign: 'start' }}>{`✓ ${t('mail.unsub.done')}`}</Text> : null}
          {st.startsWith('error:') ? <Text style={{ fontSize: 12, color: '#ff453a', textAlign: 'start' }}>{t(st === 'error:redirect' ? 'mail.unsub.redirect' : 'mail.unsub.failed')}</Text> : null}
        </>
      )}
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
        <Button label={t('mail.close')} onClick={onClose} />
        {info?.oneClick && st !== 'done' ? <Button primary final handsDeny busy={st === 'busy'} label={t('mail.unsub.title')} onClick={post} /> : null}
        {info && !info.oneClick && info.mailto ? <Button primary handsDeny label={t('mail.unsub.write')} onClick={write} /> : null}
      </View>
    </Sheet>
  );
}

// the line under a message from a list: Unsubscribe
export function UnsubscribeLine({ msg }) {
  const th = useTheme();
  const [open, setOpen] = useState(false);
  if (!msg?.unsubscribe) return null;
  const from = msg.from?.[0] || {};
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
      <Text style={{ flex: 1, fontSize: 11, color: th.textDim, textAlign: 'start' }}>{t('mail.unsubscribeHint')}</Text>
      <Button small handsDeny label={t('mail.unsub.btn')} onClick={() => setOpen(true)} />
      {open ? <UnsubscribeSheet target={{ acct: msg.acct, folder: msg.folder, uid: msg.uid, name: from.name, email: from.email }} onClose={() => setOpen(false)} /> : null}
    </View>
  );
}

// ---------------------------------------------------------------- Inbox care: the lists the person never opens

// One account at a time (#449): the same list in two accounts is two rows, and what is done to one is done in that account.
// Delete Mail… moves that sender's messages of that account's Inbox to its Trash (caremodel.js): the person's own, as
// Unsubscribe is, and undone from the line that says it.
export function InboxCare() {
  const th = useTheme();
  const cfg = useCfg();
  const names = accountNames(cfg.accounts);
  const [list, setList] = useState(null);
  const [trash, setTrash] = useState({});           // account → its Trash folder's name; without one there is no Delete
  const [open, setOpen] = useState(null);
  const [del, setDel] = useState(null);
  const [notes, setNotes] = useState([]);           // what was deleted while this page is open: { id, entry, who, busy, back }
  const load = () => mailRequest('unsub-suggest', {}).then((r) => setList(r.items || [])).catch(() => setList((l) => l || []));
  useEffect(() => {
    load();
    mailRequest('folders', {}).then((r) => setTrash(Object.fromEntries((r.accounts || []).map((a) => [a.id, (a.folders || []).find((f) => f.special === 'trash')?.name || '']))))
      .catch(() => {});
    // the Inbox is read again after a move was answered (an Undo's messages come back a moment later): one reload for several events
    let timer = null;
    const off = onMailEvent((ev) => { if (ev.ev === 'changed' || ev.ev === 'new') { clearTimeout(timer); timer = setTimeout(load, 400); } });
    return () => { off(); clearTimeout(timer); };
  }, []);
  const groups = careGroups(list, cfg.accounts);
  const note = (id, patch) => setNotes((l) => l.map((n) => (n.id === id ? { ...n, ...patch } : n)));
  const undo = async (n) => {
    note(n.id, { busy: true });
    let back;
    try { back = await untrash(mailRequest, n.entry); } catch (e) { back = { back: 0, total: n.entry.moved.length, error: e }; }
    note(n.id, { busy: false, back });
    load();
  };
  return (
    <View style={{ gap: 12 }}>
      <Text style={dim(th)}>{t('mail.care.intro')}</Text>
      {notes.map((n) => <CareNote key={n.id} n={n} onUndo={() => undo(n)} />)}
      <Text style={{ fontSize: 13, fontWeight: 600, color: th.text, textAlign: 'start' }}>{t('mail.care.neverOpened')}</Text>
      {!list ? <Spinner size={14} /> : !groups.length ? <Text style={dim(th)}>{t('mail.care.none')}</Text> : groups.map((g) => (
        <GroupBox key={g.acct} title={names.get(g.acct) || g.acct} footer={trash[g.acct] === '' ? t('mail.care.noTrash') : undefined}>
          {g.items.map((it) => (
            <View key={it.email} style={{ flexDirection: 'row', alignItems: 'center', gap: 8, paddingVertical: 4 }}>
              <View style={{ flex: 1, minWidth: 0 }}>
                <Text numberOfLines={1} style={{ fontSize: 13, color: th.text, textAlign: 'start' }}>{it.name || it.email}</Text>
                <Text numberOfLines={1} style={{ fontSize: 11, color: th.textDim, textAlign: 'start' }}>{t('mail.care.unread', { count: it.count, email: it.email })}</Text>
              </View>
              {trash[it.acct] ? <Button small handsDeny label={t('mail.care.delete')} onClick={() => setDel(it)} /> : null}
              <Button small handsDeny label={t('mail.unsub.btn')} onClick={() => setOpen(it)} />
            </View>
          ))}
        </GroupBox>
      ))}
      {open ? <UnsubscribeSheet target={{ acct: open.acct, folder: open.folder, uid: open.uid, name: open.name, email: open.email }} onClose={() => setOpen(null)} /> : null}
      {del ? <DeleteSenderSheet it={del} account={names.get(del.acct) || del.acct} trash={trash[del.acct]} onClose={() => setDel(null)}
        onDone={(entry) => { setDel(null); setNotes((l) => [{ id: `${Date.now()}|${l.length}`, entry, who: del.name || del.email }, ...l]); load(); }} /> : null}
    </View>
  );
}

// a name inside a sentence keeps its own direction, and the sentence the language's
const iso = (s) => `\u2068${s}\u2069`;
const problem = (e) => { const f = failure(e); return t(f.key, f.args); };

// what a deletion did, with Undo while this page is open (the messages stay in the Trash either way)
function CareNote({ n, onUndo }) {
  const th = useTheme();
  const { entry, back } = n;
  const error = back ? back.error : entry.error;
  const line = back ? t('mail.care.undone', { who: iso(n.who), count: back.back, total: back.total })
    : t('mail.care.deleted', { who: iso(n.who), count: entry.moved.length, total: entry.total });
  return (
    <View accessibilityRole="status" style={{ flexDirection: 'row', alignItems: 'center', gap: 8, padding: 10, borderRadius: 8, backgroundColor: th.control }}>
      <View style={{ flex: 1, minWidth: 0, gap: 2 }}>
        <Text style={{ fontSize: 13, color: th.text, textAlign: 'start' }}>{line}</Text>
        {error ? <Text style={{ fontSize: 12, color: '#ff453a', textAlign: 'start' }}>{problem(error)}</Text> : null}
        {back && !error && back.back < back.total ? <Text style={dim(th)}>{t('mail.care.undonePart')}</Text> : null}
      </View>
      {!back && entry.moved.length ? <Button small handsDeny busy={n.busy} disabled={n.busy} label={t('mail.alma.undo')} onClick={onUndo} /> : null}
    </View>
  );
}

// "Delete Mail…": what is there is counted first, and the person's press moves exactly that to the Trash
function DeleteSenderSheet({ it, account, trash, onClose, onDone }) {
  const th = useTheme();
  const [found, setFound] = useState(null);         // null while counting | { items, count, read, flagged } | { error }
  const [busy, setBusy] = useState(false);
  useEffect(() => { findSender(mailRequest, it).then(setFound).catch(() => setFound({ error: true })); }, []);
  const who = it.name || it.email;
  const go = async () => {
    setBusy(true);
    try { onDone(await trashFound(mailRequest, { acct: it.acct, folder: it.folder, trash, email: it.email, items: found.items })); }
    catch (e) { setBusy(false); setFound({ error: true }); }        // the Trash couldn't be read: nothing was moved
  };
  return (
    <Sheet width={500}>
      <Text style={{ fontSize: 15, fontWeight: 700, color: th.text, textAlign: 'start' }}>{t('mail.care.delTitle', { who: iso(who) })}</Text>
      <Text style={dim(th)}>{it.email}</Text>
      {!found ? <Spinner size={14} /> : found.error ? <Text style={{ fontSize: 12, color: '#ff453a', textAlign: 'start' }}>{t('mail.storage.failed')}</Text> : (
        <>
          <Text style={{ fontSize: 13, color: th.text, textAlign: 'start' }}>{t('mail.care.delCount', { account: iso(account), count: found.count })}</Text>
          {found.read || found.flagged ? <Text style={{ fontSize: 13, color: th.text, textAlign: 'start' }}>{t('mail.care.delAlso', { read: found.read, flagged: found.flagged })}</Text> : null}
          <Text style={dim(th)}>{t('mail.care.delHint')}</Text>
        </>
      )}
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
        <Button label={t('mail.cancel')} disabled={busy} onClick={onClose} />
        {found?.count ? <Button primary final handsDeny busy={busy} disabled={busy} label={t('mail.care.delOk')} onClick={go} /> : null}
      </View>
    </Sheet>
  );
}

// ---------------------------------------------------------------- Focus mode (Settings → Notifications)

const DAYS = [1, 2, 3, 4, 5, 6, 0];
function FocusEditor({ fm, onChange }) {
  const th = useTheme();
  const v = fm || { on: false, schedule: null };
  const sc = v.schedule;
  const set = (p) => onChange(cleanMailFocusMode({ ...v, ...p }));
  return (
    <>
      <FormRow label={t('mail.focus.on')}><Toggle handsDeny="never" on={!!v.on} onChange={(on) => set({ on })} /></FormRow>
      {v.on ? (
        <>
          <FormRow label={t('mail.focus.when')}>
            <Own><Segmented small value={sc ? 'schedule' : 'always'} onChange={(w) => set({ schedule: w === 'schedule' ? { days: [1, 2, 3, 4, 5], from: '09:00', to: '18:00' } : null })}
              options={[['always', t('mail.focus.always')], ['schedule', t('mail.focus.schedule')]]} /></Own>
          </FormRow>
          {sc ? (
            <View style={{ gap: 6 }}>
              <Own style={{ flexDirection: 'row', gap: 10, flexWrap: 'wrap' }}>
                {DAYS.map((d) => <Checkbox key={d} label={weekdayName(d, true)} checked={sc.days.includes(d)} onChange={(on) => set({ schedule: { ...sc, days: on ? [...sc.days, d] : sc.days.filter((x) => x !== d) } })} />)}
              </Own>
              <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
                <Text style={{ fontSize: 12, color: th.text }}>{t('mail.focus.from')}</Text>
                <Own style={{ width: 70 }}><TextInput value={sc.from} onChange={(from) => /^\d{2}:\d{2}$/.test(from) && set({ schedule: { ...sc, from } })} /></Own>
                <Text style={{ fontSize: 12, color: th.text }}>{t('mail.focus.to')}</Text>
                <Own style={{ width: 70 }}><TextInput value={sc.to} onChange={(to) => /^\d{2}:\d{2}$/.test(to) && set({ schedule: { ...sc, to } })} /></Own>
              </View>
            </View>
          ) : null}
        </>
      ) : null}
    </>
  );
}

// handsDeny: the focus mode is a field of the accounts file only the person changes (lord-server refuses an AI agent's
// input, brokermail.c, at every Hands level). Each control that saves it is 'never' (Own): Hands refuses an agent's
// click or set_value on it up front, with the labels around it still readable (QA ws219, AUD-2). The group itself stays
// a person-only surface as before. A refused or failed save is said by the window (saving.js).
const Own = ({ children, style }) => <DenyView handsDeny="never" style={style}>{children}</DenyView>;
export function FocusMode() {
  const cfg = useCfg();
  const profiles = mailProfiles(cfg);
  const [which, setWhich] = useState('');
  const fm = which ? (cfg.focusProfiles || {})[which] : cfg.focusMode;
  return (
    <DenyView handsDeny>
    <GroupBox title={t('mail.focus.title')} footer={t('mail.focus.hint')}>
      {profiles.length ? (
        <FormRow label={t('mail.focus.for')}>
          <Dropdown small width={220} value={which} onChange={setWhich} options={[['', t('mail.rules.everyAccount')], ...profiles.map((p) => [p.id, p.name || t('mail.profiles.untitled')])]} />
        </FormRow>
      ) : null}
      <FocusEditor fm={fm} onChange={(v) => saveCfg((c) => setMailFocusMode(c, v, which))} />
    </GroupBox>
    </DenyView>
  );
}
export const focusModeNow = (cfg) => mailFocusModeOf(cfg);

// ---------------------------------------------------------------- Read aloud

export function ReadAloud({ text }) {
  const on = useStore(speaking);
  let can = false;
  try { can = speakAvailable(); } catch (e) { /* no voice in this process (Mail isolated): no button */ }
  if (!can || !text?.trim()) return null;
  return <Button small plain label={on ? `■ ${t('mail.voice.stop')}` : `🔊 ${t('mail.voice.read')}`} onClick={() => (on ? stopSpeaking() : speak(text.slice(0, 20000), undefined, 'mail'))} />;
}
