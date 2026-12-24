// Compose.jsx — the compose window (Mail roadmap stage 2, docs/MAIL.md "Compose"): From as one pop-up with the account's
// label, address and color; To / Cc / Bcc with autocomplete (Contacts and people you wrote to); the subject; the body in
// rich text (RichEditor: what you see is what is sent, no marks), Markdown (with a side preview) or plain text; pictures
// in the text, attachments, signatures (one for new messages and one for replies, per account), templates, spelling with
// autocorrect, drafts on the server, Undo send, schedule send and follow-ups.
//
// Sending goes through lord-maild: with Undo send the message waits in its outbox for the chosen seconds (`hold`), a
// scheduled one until its time, and either can be taken back from there; `src` is this window's own state, so the
// Scheduled folder's Edit opens the message again as it was written.
import {
  View, Text, useTheme, useAppWindow, Button, TextInput, Segmented, ScrollView, Markdown, FilePicker, t, tOptional, wm, fs, mailRequest, mailAccounts, contacts,
  useKeyboard, isolatedPim, pickFileFd, closeFileFd, ContextMenu, editorMenuRows, WritingPanel, Dropdown, MenuButton, ConfirmDialog, Checkbox,
  accountNames, accountColor, spellLangs, spellSuggest, formatTime, direction, tEnglish, writingReady, locale, useUnsavedWork, takeCarried,
} from '@lordos/sdk';
import { accountKeys, cryptoAsked, cryptoSettled, keyStates, missingKeys, withBrand, legendText, cryptoRequest, sendErrorKey } from './cryptomodel.js';
import { cryptoError } from './Reading.jsx';
import { useEffect, useMemo, useRef, useState } from 'react';
import { BodyEditor } from './BodyEditor.jsx';
import { RichEditor } from './RichEditor.jsx';
import { InlinePicture, pictureFileOk } from './Pictures.jsx';
import { ScheduleSheet, whenText } from './Schedule.jsx';
import { Sheet } from './Setup.jsx';
import { CloudLinkSheet, LARGE_ATTACHMENT } from './CloudLink.jsx';
import { HtmlView } from './HtmlView.jsx';
import { dueSaves, recoveryEntry, worthKeeping, saveReason, windowCopy } from './draftmodel.js';
import { claimSlot, releaseSlot, putRecovery, dropRecovery } from './draftstore.js';
import { originalOf, originalText, withOriginal, previewTree, packOriginal, unpackOriginal } from './quotemodel.js';
import { LinkSheet } from './FormatBar.jsx';
import { Ribbon } from './ribbon/Ribbon.jsx';
import { normOptions, formatOf } from './ribbon/ribbonmodel.js';
import { requestOptions } from './ribbon/optionsmodel.js';
import { emailOk, recipientName, recipientLabel, recipientSuggestions, parseTyped, commitTyped, mergeTyped, sendCheck } from './recipientmodel.js';
import { mdToHtml, mdToText } from './md.js';
import { formatSize } from './util.js';
import { mailPrefs, useMailPrefs, setMailPref } from './prefs.js';
import { mailSignatures, mailTemplates } from './store.js';
import { sigFor, sigById, addTemplate } from './sigmodel.js';
import { FOLLOW_DAYS, followDue } from './schedulemodel.js';
import { replaceWord, closeSuggestion, paragraphLanguages, languageAt } from './autocorrect.js';
import { almaComposeItems, LanguageSheet, SendInBar, TranslateSendSheet, langName } from './Alma.jsx';
import { useUsualHour, SendTimeHint } from './AlmaPanel.jsx';
import { ownRange, messageText, baseLang } from './almamodel.js';
import { keepOwnCopy } from './almastore.js';
import { sayCompose } from './handsevents.js';
import {
  emptyDoc, docEdit, docFromText, docFromMarkdown, docToMarkdown, docToText, docToHtml, docSerialize, docParse, docImages, applySignature, docInsert,
  sigRange,
} from './richdoc.js';

// An attachment is a path (Mail in the session) or { fd, name, size } (Mail in its own process: a
// file from the system dialog, or a cached attachment lord-server opened for it).
const attName = (p) => (typeof p === 'object' ? p.name : fs.basename(p));
const attKey = (p) => (typeof p === 'object' ? `fd:${p.fd}` : p);
function attSize(p) {
  if (typeof p === 'object') return p.size || 0;
  try { return fs.stat(p)?.size || 0; } catch (e) { return 0; }
}


// a dictionary's name: "es_AR" → "Spanish (Argentina)" in the interface language
function tagName(tag) {
  const [l, cc] = String(tag).split('_');
  const lang = tOptional(`languages.${l}`) || l;
  const country = cc ? tOptional(`countries.${cc}`) || cc : '';
  return country ? `${lang} (${country})` : lang;
}

const rndHex = () => Math.floor(Math.random() * 0xffffffff).toString(16).padStart(8, '0');

// The Signed / Encrypted pills of a message (docs/MAIL-SIGN-ENCRYPT.md)
function Pill({ th, on, color, label, onClick }) {
  return (
    <View onClick={onClick} accessibilityRole="switch" accessibilityState={{ checked: on }}
      handsSetValue={(v) => { if (/^(1|true|on|yes|checked)$/i.test(String(v)) !== !!on) onClick?.(); return true; }}
      style={{ flexDirection: 'row', alignItems: 'center', height: 24, paddingHorizontal: 10, borderRadius: 12, borderWidth: 1,
        borderColor: on ? color : th.border || '#8884', backgroundColor: on ? `${color}26` : 'transparent' }}>
      <Text style={{ fontSize: 12, fontWeight: on ? 600 : 400, color: on ? th.text : th.textDim }}>{label}</Text>
    </View>
  );
}

// One recipients row: chips + a field that suggests addresses as you type.
// typed / onTyped: the text still in the field (the window keeps it: a draft saved, sent or closed takes the complete
// addresses of it, recipientmodel.js commitTyped). When the keys leave the field its complete addresses become chips, the
// list of suggestions closes (it stayed open over Subject, QA ws226) and a text that is no address stays, said so.
function Recipients({ label, list, onChange, autoFocus, locks, typed = '', onTyped }) {
  const th = useTheme();
  const q = typed;
  const setQ = (v) => onTyped?.(v);
  const [sugg, setSugg] = useState([]);
  const [i, setI] = useState(0);
  const [left, setLeft] = useState(false);            // the keys left the field with a text that is no address
  const live = useRef({ q, list, away: false });
  live.current.q = q; live.current.list = list;
  useEffect(() => {
    let on = true;
    setLeft(false);
    if (q.trim().length < 1) { setSugg([]); return undefined; }
    live.current.away = false;
    const show = (r) => { if (on && !live.current.away) { setSugg(recipientSuggestions(q, r, list)); setI(0); } };
    contacts.autocomplete(q.trim()).then(show).catch(() => show([]));
    return () => { on = false; };
  }, [q]);
  const add = (a) => { if (a?.email && emailOk(a.email)) onChange([...list, { ...a, name: recipientName(a) }]); setQ(''); setSugg([]); };
  // a moment later: a press on a suggestion takes the keys from the field first, and that suggestion is what was meant
  const onBlur = () => {
    live.current.away = true;
    setTimeout(() => {
      if (!live.current.away) return;
      setSugg([]);
      const r = commitTyped(live.current.list, live.current.q);
      if (r.list !== live.current.list) onChange(r.list);
      if (r.rest !== live.current.q) setQ(r.rest);
      setLeft(!!r.rest);
    }, 120);
  };
  return (
    <View style={{ zIndex: sugg.length ? 20 : 1 }}>
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6, minHeight: 32, paddingHorizontal: 12 }}>
      <Text style={{ width: 54, fontSize: 12, color: th.textDim, textAlign: 'start' }}>{label}</Text>
      <View style={{ flex: 1, flexDirection: 'row', flexWrap: 'wrap', alignItems: 'center', gap: 4, paddingVertical: 4 }}>
        {list.map((a, k) => (
          <View key={a.email + k} style={{ flexDirection: 'row', alignItems: 'center', gap: 4, paddingHorizontal: 8, height: 22, borderRadius: 11, backgroundColor: emailOk(a.email) ? th.control : '#ff453a55' }}>
            <Text accessibilityLabel={a.email} style={{ fontSize: 12, color: th.text }}>{recipientLabel(a)}</Text>
            {locks ? <Text style={{ fontSize: 10, color: locks[a.email.toLowerCase()] ? '#30a46c' : '#ff9f0a' }}>{locks[a.email.toLowerCase()] ? '🔒' : t('mail.crypto.noKeyChip')}</Text> : null}
            <Text onClick={() => onChange(list.filter((_, j) => j !== k))} style={{ fontSize: 11, color: th.textDim }}>✕</Text>
          </View>
        ))}
        <View style={{ flex: 1, minWidth: 140 }}>
          <TextInput value={q} onChange={(v) => { if (/[,;]$/.test(v)) add(parseTyped(v.slice(0, -1))); else setQ(v); }} autoFocus={autoFocus} spellCheck={false} writing={false}
            onBlur={onBlur}
            onSubmit={() => (sugg[i] ? add(sugg[i]) : q.trim() && add(parseTyped(q)))}
            onKeyDown={(e) => {
              if (e.key === 'ArrowDown' && sugg.length) { setI((i + 1) % sugg.length); return true; }
              if (e.key === 'ArrowUp' && sugg.length) { setI((i + sugg.length - 1) % sugg.length); return true; }
              if (e.key === 'Tab' && (sugg[i] || q.trim())) { add(sugg[i] || parseTyped(q)); return true; }
              if (e.key === 'Backspace' && !q && list.length) { onChange(list.slice(0, -1)); return true; }
              return false;
            }} style={{ backgroundColor: 'transparent', borderWidth: 0 }} />
        </View>
      </View>
      {sugg.length > 0 && (
        <View style={{ position: 'absolute', left: 66, top: 32, width: 360, padding: 4, borderRadius: 8, backgroundColor: th.windowBg, border: `1px solid ${th.separator}`,
          boxShadow: '0 10px 26px rgba(0,0,0,0.35)', zIndex: 30 }}>
          {sugg.map((s, k) => (
            <View key={s.email} onMouseDown={(e) => { e.stopPropagation?.(); add(s); }} style={{ padding: 6, borderRadius: 6, backgroundColor: k === i ? th.accent : 'transparent' }}>
              <Text style={{ fontSize: 13, color: k === i ? '#fff' : th.text, textAlign: 'start' }}>{recipientName(s) || s.email}</Text>
              <Text style={{ fontSize: 11, color: k === i ? '#ffffffcc' : th.textDim, textAlign: 'start' }}>{`${s.email}${s.src === 'contacts' ? ` · ${t('mail.compose.fromContacts')}` : ''}`}</Text>
            </View>
          ))}
        </View>
      )}
    </View>
    {left && q.trim() ? <Text style={{ fontSize: 11, color: '#ff453a', paddingHorizontal: 78, paddingBottom: 4, textAlign: 'start' }}>{t('mail.compose.badAddress', { addr: q.trim() })}</Text> : null}
    <View style={{ height: 1, backgroundColor: th.separator }} />
    </View>
  );
}

const Line = ({ th }) => <View style={{ height: 1, backgroundColor: th.separator }} />;

// From: one pop-up with the chosen account's color, label and address (the list shows each one's)
function FromPicker({ accounts, value, onChange }) {
  const th = useTheme();
  const names = accountNames(accounts);
  const cur = accounts.find((a) => a.id === value) || accounts[0];
  const label = (a) => names.get(a.id) || a.email;
  const items = accounts.map((a) => ({ label: label(a), detail: label(a) !== a.email ? a.email : undefined, checked: a.id === cur?.id, onClick: () => onChange(a.id) }));
  return (
    <MenuButton minWidth={320} items={items} trigger={(open) => (
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, height: 26, paddingHorizontal: 8, borderRadius: 6, backgroundColor: open ? th.control : 'transparent' }}>
        <View style={{ width: 10, height: 10, borderRadius: 5, backgroundColor: (cur && accountColor(cur)) || th.accent }} />
        <Text style={{ fontSize: 13, fontWeight: 600, color: th.text }}>{cur ? label(cur) : ''}</Text>
        {cur && label(cur) !== cur.email ? <Text style={{ fontSize: 12, color: th.textDim }}>{cur.email}</Text> : null}
        <Text style={{ fontSize: 10, color: th.textDim }}>▾</Text>
      </View>
    )} />
  );
}

function NameSheet({ title, value, onCancel, onDone }) {
  const th = useTheme();
  const [name, setName] = useState(value || '');
  return (
    <Sheet width={380}>
      <Text style={{ fontSize: 15, fontWeight: 700, color: th.text, textAlign: 'start' }}>{title}</Text>
      <TextInput value={name} onChange={setName} autoFocus onSubmit={() => name.trim() && onDone(name)} />
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
        <Button label={t('mail.close')} onClick={onCancel} />
        <Button primary disabled={!name.trim()} label={t('mail.compose.save')} onClick={() => onDone(name)} />
      </View>
    </Sheet>
  );
}

function FollowSheet({ value, onCancel, onDone }) {
  const th = useTheme();
  const [days, setDays] = useState(value?.days || 3);
  const [resend, setResend] = useState(!!value?.resend);
  return (
    <Sheet width={420}>
      <Text style={{ fontSize: 15, fontWeight: 700, color: th.text, textAlign: 'start' }}>{t('mail.follow.title')}</Text>
      <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.follow.detail')}</Text>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
        <Text style={{ fontSize: 13, color: th.text }}>{t('mail.follow.after')}</Text>
        <Dropdown small width={150} value={days} onChange={setDays} options={FOLLOW_DAYS.map((n) => [n, t('mail.follow.days', { count: n })])} />
      </View>
      <Checkbox checked={resend} onChange={setResend} label={t('mail.follow.resend')} />
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
        {value ? <Button label={t('mail.follow.off')} onClick={() => onDone(null)} /> : null}
        <Button label={t('mail.close')} onClick={onCancel} />
        <Button primary label={t('mail.follow.ok')} onClick={() => onDone({ days, resend })} />
      </View>
    </Sheet>
  );
}

// The rich text body a draft starts with: what it brought (a mailto's body), the quoted original of a reply (or the
// forwarded one as it was) under its header line, and the account's signature for new messages or for replies.
// keepLook: the original keeps its look in a block of its own under the editor (quotemodel.js), so it is not quoted here.
function startDoc(initial, acct, sigs, keepLook = false) {
  if (initial?.src?.doc) return docParse(initial.src.doc);
  let d = initial?.quote ? emptyDoc() : docFromText(initial?.body || '');
  if (initial?.quote && !keepLook) {
    d = docEdit(d, 0, 0, `\n\n${initial.quote.head}\n`, 0);
    const q = docFromText(initial.quote.text || '', { quote: !!initial.quote.quoted });
    d = docInsert(d, d.text.length, d.text.length, q);
  }
  if (!initial?.noSignature) {
    const sig = sigFor(sigs, acct, initial?.kind === 'reply' || initial?.kind === 'forward' ? 'reply' : 'new');
    if (sig) d = applySignature(d, docParse(sig.doc), { place: sigs.place });
  }
  // Alma's reply (a smart reply or "answer every question", Alma.jsx): at the top, for the person to edit
  if (initial?.lead) d = docEdit(d, 0, 0, String(initial.lead), 0);
  return d;
}
const startSigId = (initial, acct, sigs) => initial?.src?.sigId ?? (initial?.noSignature ? '' : (sigFor(sigs, acct, initial?.kind === 'reply' || initial?.kind === 'forward' ? 'reply' : 'new')?.id || ''));

// the Markdown or plain text body (the older modes): the signature after "-- " as before
function startBody(initial, acct, sigs, format) {
  if (initial?.src && typeof initial.src.body === 'string') return initial.src.body;
  let body = initial?.body || '';
  const sig = initial?.noSignature ? null : sigFor(sigs, acct, initial?.kind ? 'reply' : 'new');
  if (sig) {
    const sd = docParse(sig.doc);
    const s = format === 'plain' ? docToText(sd) : docToMarkdown(sd);
    body = `${body ? '' : '\n\n'}\n\n-- \n${s}${body ? `\n\n${body}` : ''}`.replace(/^\n\n\n/, '\n\n');
  }
  return initial?.lead ? `${String(initial.lead)}${body}` : body;
}

// The original message of a reply or a forward, as it looked in the reading pane (the same HtmlView over the same safe
// tree; remote pictures stay blocked here), under the editor: it is sent after the person's own words. It can be folded
// away, or taken out of the message.
function OriginalBlock({ orig, onRemove }) {
  const th = useTheme();
  const [shown, setShown] = useState(true);
  const head = orig.head.split('\n')[orig.quoted ? 0 : 1] || orig.head.split('\n')[0] || '';
  const shownTree = useMemo(() => previewTree(orig.html), [orig.html]);
  return (
    <View accessibilityLabel={t('mail.compose.original')} style={{ flex: shown ? 1.3 : undefined, minHeight: shown ? 120 : undefined }}>
      <Line th={th} />
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, height: 32, paddingHorizontal: 12, backgroundColor: th.sidebarBg }}>
        <Text style={{ fontSize: 12, fontWeight: 600, color: th.text }}>{t('mail.compose.original')}</Text>
        <Text style={{ flex: 1, minWidth: 0, fontSize: 12, color: th.textDim, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: 'start' }}>{head}</Text>
        <Button small label={shown ? t('mail.compose.original.hide') : t('mail.compose.original.show')} onClick={() => setShown(!shown)} />
        <Button small label={t('mail.compose.original.remove')} onClick={onRemove} />
      </View>
      {shown ? (
        <ScrollView style={{ flex: 1 }}>
          <View style={{ padding: 12 }}>
            <HtmlView doc={shownTree} msg={orig.msg || { acct: '', folder: '', uid: 0 }} remote={false} width={600} onLink={() => {}} text={orig.text} />
          </View>
        </ScrollView>
      ) : null}
    </View>
  );
}

// (TL-1 follow-up) A change of language remounts the app (runtime/app-host.js) and a compose window started again from
// its arguments: what was typed since was gone from the window. Now it hands its state over (useUnsavedWork carry, as a
// copy Mail offers after a crash: srcOf) and the window that mounts again takes it back once (takeCarried). The files
// it attached and the pictures in it are open descriptors (pickFileFd): a window that just handed its state over leaves
// them open for the next one (handed), and they are closed if no window takes them within HANDED_KEEP_MS.
const carriedAt = new Map();     // window id → when it last handed its state over
const handed = new Map();        // window id → { files: [fd path], closing: Promise (the old copy's slot given back), timer }
const HANDED_KEEP_MS = 6000;
function takeHanded(wid) {
  const h = handed.get(wid);
  if (!h) return null;
  handed.delete(wid);
  clearTimeout(h.timer);
  return h;
}
function startFrom(given, wid) {
  const c = takeCarried(wid);
  if (!c || c.v !== 1 || !c.src || typeof c.src !== 'object') { const h = takeHanded(wid); if (h) for (const f of h.files) closeFileFd(f); return given; }
  const h = takeHanded(wid);
  const open = new Set(h ? h.files : []);
  const atts = Array.isArray(c.attachments) ? c.attachments.filter((f) => open.has(f)) : [];
  const pics = {};
  for (const [k, p] of Object.entries(c.pics && typeof c.pics === 'object' ? c.pics : {})) if (p && open.has(p.file)) pics[k] = p;
  // what was handed over and isn't in the restored draft any more is closed
  const kept = new Set([...atts, ...Object.values(pics).map((p) => p.file)]);
  if (h) for (const f of h.files) if (!kept.has(f)) closeFileFd(f);
  return { ...(given || {}), src: c.src, attachments: atts, pics, draftUid: c.draftUid || 0, draftFolder: c.draftFolder || '',
    ...(Number.isInteger(c.recoverSlot) ? { recoverSlot: c.recoverSlot } : {}), remount: { dirty: !!c.dirty, closing: h?.closing || null, showCc: !!c.showCc } };
}

// draft = { acct, to, cc, bcc, subject, body, format, kind, quote, inReplyTo, references, original, attachments: [path], src, draftUid, draftFolder }
export function Compose({ draft: given }) {
  const th = useTheme();
  const { id: wid } = useAppWindow();
  const [initial] = useState(() => startFrom(given, wid));
  const accounts = mailAccounts.list().filter((a) => a.kind === 'mail');
  const sigs = mailSignatures.get();
  // told to Hands' events bus: a compose window opened (how it started, nothing of the draft) and closed
  useEffect(() => { sayCompose(true, initial?.src || initial); return () => sayCompose(false); }, []);
  const [d, setD] = useState(() => {
    const src = initial?.src || {};
    const want = src.acct || initial?.acct;
    const acct = want && accounts.some((a) => a.id === want) ? want : accounts[0]?.id;
    const format = src.format || initial?.format || mailPrefs.get().compose;
    const base = { to: [], cc: [], bcc: [], subject: '', attachments: [], ...initial, ...(initial?.src ? { to: src.to || [], cc: src.cc || [], bcc: src.bcc || [], subject: src.subject || '',
      inReplyTo: src.inReplyTo, references: src.references, original: src.original, kind: src.kind } : {}) };
    delete base.src;
    delete base.remount;
    // the original of a reply or a forward with its look (HTML mode only; a scheduled message opened again brings its own)
    const orig = format !== 'rich' ? null : initial?.src ? unpackOriginal(src.orig) : originalOf(initial?.quote, initial?.original);
    return { ...base, acct, format, orig, body: format === 'rich' ? '' : startBody(initial, acct, sigs, format), doc: format === 'rich' ? startDoc(initial, acct, sigs, !!orig) : emptyDoc(),
      sigId: startSigId(initial, acct, sigs), pics: initial?.pics || {}, followUp: src.followUp || null,
      // importance, receipts, reactions, Reply-To (ribbon/options.jsx): kept with the draft, read by lord-maild
      options: normOptions(src.options || initial?.options) };
  });
  const [imgs, setImgs] = useState({});              // picture key → its drawn size
  const [showCc, setShowCc] = useState(!!initial?.remount?.showCc || !!(initial?.cc?.length || initial?.bcc?.length || initial?.src?.cc?.length || initial?.src?.bcc?.length));
  const [preview, setPreview] = useState(true);
  const [picker, setPicker] = useState(null);         // 'attach' | 'picture'
  const [busy, setBusy] = useState('');
  const [err, setErr] = useState('');
  const [sheet, setSheet] = useState(null);           // 'schedule' | 'follow' | 'template' | { link } | 'spell'
  const [ribbonSheet, setRibbonSheet] = useState(null);     // a sheet a ribbon command opened (ctx.sheet)
  const [savedAt, setSavedAt] = useState(0);
  const [held, setHeld] = useState(null);             // { id, until }: Undo send
  const [cloudFor, setCloudFor] = useState(null);     // Mail stage 7: the attachment being sent as a cloud link
  const [, tick] = useState(0);
  const [fmt, setFmt] = useState(null);               // the editor's formatting at the caret (the toolbar's state)
  const [caret, setCaret] = useState(0);
  const dirty = useRef(false);
  const ed = useRef(null);
  const bodyBox = useRef(null);
  const [ctx, setCtx] = useState(null);
  const [job, setJob] = useState(null);
  // Alma: the language this message goes out in when it isn't the one written (a reply to a mail in another language,
  // or "Send in…"); '' none. Translated only at Send, after the person sees it (TranslateSendSheet).
  const [sendIn, setSendIn] = useState(() => (initial?.replyLang && writingReady() ? String(initial.replyLang) : ''));
  const cidSalt = useRef(rndHex()).current;
  // ---- the draft never loses text (draftmodel.js): what changed and which save has it ----
  const sv = useRef({ changedAt: 0, localAt: 0, serverAt: 0, unsavedSince: 0, unsyncedSince: 0, saving: false, pending: null, closing: false, force: false }).current;
  // this window's copy on this computer (draftmodel.js windowCopy; a recovered draft goes on using its own slot)
  const copyRef = useRef(null);
  if (!copyRef.current) copyRef.current = windowCopy({ claim: () => claimSlot(null), put: putRecovery, del: dropRecovery, release: releaseSlot }, initial?.recoverSlot);
  const copy = copyRef.current;
  const [draftErr, setDraftErr] = useState(null);       // { kept, reason }: the last save on the server failed
  const touch = () => {
    const now = Date.now();
    dirty.current = true;
    sv.changedAt = Math.max(now, sv.changedAt + 1);
    if (!sv.unsavedSince) sv.unsavedSince = now;
    if (!sv.unsyncedSince) sv.unsyncedSince = now;
  };
  const set = (patch) => { touch(); setD((x) => ({ ...x, ...patch })); };
  const dRef = useRef(d);
  dRef.current = d;
  // what To, Cc and Bcc still hold as text (QA ws226, E1: an address typed and left without Enter was in no draft).
  // whole(): the draft with the complete addresses of that text, for every copy that is saved; commitRecipients(): the
  // same made real (chips) when the person saves, sends or closes; → mergeTyped's answer
  const [typed, setTypedState] = useState({ to: '', cc: '', bcc: '' });
  const typedRef = useRef(typed);
  typedRef.current = typed;
  const setTyped = (k, v) => { if (typedRef.current[k] === v) return; touch(); typedRef.current = { ...typedRef.current, [k]: v }; setTypedState(typedRef.current); };
  const whole = (x = dRef.current) => mergeTyped(x, typedRef.current).draft;
  const commitRecipients = () => {
    const r = mergeTyped(dRef.current, typedRef.current);
    if (r.changed) { dRef.current = r.draft; setD((x) => ({ ...x, to: r.draft.to, cc: r.draft.cc, bcc: r.draft.bcc })); }
    if (JSON.stringify(r.rest) !== JSON.stringify(typedRef.current)) { typedRef.current = r.rest; setTypedState(r.rest); }
    return r;
  };
  const prefs = mailPrefs.get();
  const view = useMailPrefs();                           // the ribbon's layout and tab (drawn again when they change)
  const account = accounts.find((a) => a.id === d.acct);
  // signing and encrypting (docs/MAIL-SIGN-ENCRYPT.md): the account's keys (public parts), this message's choice, and
  // which recipients have a public key
  const [own, setOwn] = useState({ pgp: null, smime: null, lost: false });
  const [cr, setCr] = useState(() => cryptoAsked(prefs));
  const [ks, setKs] = useState({});
  const [keysKnown, setKeysKnown] = useState(false);     // the keys were read: "no key" is then a fact, not a failure
  const [keysErr, setKeysErr] = useState(null);          // why they couldn't be (Passwords locks by itself after some minutes)
  const holdKeys = !keysKnown && (cr.sign || cr.encrypt); // asked to be signed or encrypted, and nobody knows yet with what
  const heldText = useRef('');                           // what Send said when it held the message: gone when the keys are known
  const readKeys = () => {
    let live = true;
    mailRequest('crypto-keys', {}).then((r) => {
      if (!live) return;
      const o = accountKeys(r.keys || [], account?.email);
      setOwn(o);
      setCr((c) => cryptoSettled(c, prefs, o));
      setKeysKnown(true);
      setKeysErr(null);
      const said = heldText.current;
      heldText.current = '';
      if (said) setErr((x) => (x === said ? '' : x));
    }).catch((e) => {
      if (!live) return;
      // no Passwords set up: there never was a key, and nothing to wait for
      if (e?.code === 'no-vault') setCr({ kind: null, sign: false, encrypt: false }); else setKeysErr(e || new Error('?'));
    });
    return () => { live = false; };
  };
  useEffect(() => {
    setOwn({ pgp: null, smime: null, lost: false }); setCr(cryptoAsked(prefs)); setKeysKnown(false); setKeysErr(null);
    return readKeys();
  }, [d.acct]);
  // while they can't be read and the message needs them, asked again every few seconds, as Settings → Security does: it clears
  // by itself when Passwords is unlocked
  useEffect(() => {
    if (!holdKeys || !keysErr) return undefined;
    let stop = null;
    const id = setInterval(() => { stop?.(); stop = readKeys(); }, 3000);
    return () => { clearInterval(id); stop?.(); };
  }, [holdKeys, !!keysErr, d.acct]);
  const rcptKey = [...d.to, ...d.cc, ...d.bcc].map((a) => a.email.toLowerCase()).join(',');
  useEffect(() => {
    let live = true;
    const emails = rcptKey ? rcptKey.split(',').filter(emailOk) : [];
    if (!cr.kind || !emails.length) { setKs({}); return undefined; }
    mailRequest('crypto-lookup', { acct: d.acct, kind: cr.kind, emails }).then((r) => { if (live) setKs(keyStates(emails, r.has)); }).catch(() => {});
    return () => { live = false; };
  }, [rcptKey, cr.kind, d.acct]);
  const crOn = !!cr.kind && cr.encrypt;                   // with a kind: a lost key leaves the choice on with nothing to do it
  // Signed or Encrypted, pressed. With a lost key the choice can only be taken off (the message then goes without it, and
  // that is the person's own decision); without a key the press leads to where one is made
  const flip = (k) => { if (cr.kind) setCr((c) => ({ ...c, [k]: !c[k] })); else if (cr[k]) setCr((c) => ({ ...c, [k]: false })); else wm.open('mail', { new: true, args: { settings: 'security' } }); };
  const lostBlock = own.lost && (cr.sign || cr.encrypt);  // asked to be signed or encrypted, and the key that did it is gone
  const missing = crOn ? missingKeys([...d.to, ...d.cc, ...d.bcc], ks) : [];

  useEffect(() => { wm.setTitle(wid, d.subject || t('mail.compose.newMessage')); }, [d.subject]);
  const atts = useRef(d.attachments);
  atts.current = d.attachments;
  const picsRef = useRef(d.pics);
  picsRef.current = d.pics;
  useEffect(() => () => {
    const files = [...atts.current, ...Object.values(picsRef.current).map((p) => p.file)];
    const justHanded = Date.now() - (carriedAt.get(wid) || 0) < 2000;
    carriedAt.delete(wid);
    // remounted (a change of language): the next window takes them (startFrom), and waits for this one's recovery slot
    // to be given back before it claims it again; the files are closed if no window takes them
    if (justHanded) {
      // (this cleanup runs before the copy's own below: its slot is given back first, and the next window waits for it)
      if (!closingCopy.current) closingCopy.current = copy.close();
      const timer = setTimeout(() => { const h = handed.get(wid); if (h && h.files === files) { handed.delete(wid); for (const f of files) closeFileFd(f); } }, HANDED_KEEP_MS);
      handed.set(wid, { files, closing: closingCopy.current, timer });
      return;
    }
    for (const f of files) closeFileFd(f);
  }, []);
  const closingCopy = useRef(null);

  // ---- what is sent ----
  const payload = (x = d) => {
    const base = {
      acct: x.acct, to: x.to, cc: x.cc, bcc: x.bcc, subject: x.subject, ...(x.fromEmail ? { fromEmail: x.fromEmail } : {}),
      ...(x.inReplyTo ? { inReplyTo: x.inReplyTo } : {}), ...(x.references ? { references: x.references } : {}),
      ...(x.original ? { original: x.original } : {}),
      ...(x.draftUid ? { draftUid: x.draftUid, draftFolder: x.draftFolder } : {}),
      ...(requestOptions(x.options) ? { options: requestOptions(x.options) } : {}),
    };
    const meta = x.attachments.map((p) => ({ name: attName(p) }));
    const files = [...x.attachments];
    if (x.format !== 'rich') {
      const html = x.format === 'plain' ? undefined : mdToHtml(x.body);
      const text = x.format === 'plain' ? x.body : mdToText(x.body);
      return { args: { ...base, text, ...(html ? { html } : {}), attachments: meta }, files, cids: {} };
    }
    // rich text: the pictures in the text go with it as inline parts (multipart/related), each by its cid
    const cids = {};
    const sigImages = [];
    docImages(x.doc).forEach((k, i) => {
      const cid = `img${i + 1}.${cidSalt}`;
      if (k.startsWith('sig:')) { cids[k] = cid; sigImages.push({ cid, id: k.slice(4) }); } else if (x.pics[k]) { cids[k] = cid; files.push(x.pics[k].file); meta.push({ name: x.pics[k].name, cid }); }
    });
    const nameOf = (k) => (x.pics[k]?.name || (k.startsWith('sig:') ? t('mail.sig.logo') : ''));
    // the original, as it looked, goes after the person's own words (quotemodel.js: written again from the safe tree)
    const { html, text } = withOriginal(docToHtml(x.doc, { img: (k) => (cids[k] ? { cid: cids[k], name: nameOf(k), w: imgs[k]?.w, h: imgs[k]?.h } : null) }),
      docToText(x.doc, { imgName: nameOf }), x.orig);
    return { args: { ...base, text, html, attachments: meta, ...(sigImages.length ? { sigImages } : {}) }, files, cids };
  };
  // this window's own state, kept with a scheduled message so Edit opens it as it was written
  const srcOf = (cids, x = d) => ({
    v: 1, format: x.format, acct: x.acct, to: x.to, cc: x.cc, bcc: x.bcc, subject: x.subject, kind: x.kind, sigId: x.sigId,
    inReplyTo: x.inReplyTo, references: x.references, original: x.original, followUp: x.followUp, options: normOptions(x.options),
    ...(x.format === 'rich' ? { doc: docSerialize(x.doc), cids, ...(x.orig ? { orig: packOriginal(x.orig) } : {}) } : { body: x.body }),
  });
  // (TL-1 follow-up) handed over just before a change of language remounts the app (startFrom above takes it back)
  useUnsavedWork(() => dirty.current, () => {
    const x = whole();
    carriedAt.set(wid, Date.now());
    return { v: 1, src: srcOf({}, x), attachments: x.attachments, pics: x.pics || {}, draftUid: x.draftUid || 0, draftFolder: x.draftFolder || '',
      recoverSlot: copy.slot, dirty: dirty.current, showCc };
  });

  // The copy on this computer (lord-maild's cache, sealed: draftstore.js): a moment after the person stops typing, and
  // whenever a save on the server fails. true: the copy has everything written so far.
  const keepLocal = async () => {
    const at = sv.changedAt, x = whole();
    const entry = recoveryEntry(srcOf({}, x), { at: Date.now(), draftUid: x.draftUid || 0, draftFolder: x.draftFolder || '',
      attachments: x.attachments.length, pictures: Object.keys(x.pics || {}).length });
    if (!worthKeeping(entry)) { sv.localAt = at; sv.unsavedSince = 0; return true; }
    try {
      // one slot per window however many saves ask at once, and nothing once the window is gone (QA R13 MD-1)
      if (!(await copy.keep(entry))) return true;
      sv.localAt = Math.max(sv.localAt, at);
      sv.unsavedSince = sv.changedAt > at ? Date.now() : 0;
      return true;
    } catch (e) { return false; }
  };
  const dropLocal = () => { copy.drop().catch(() => {}); sv.localAt = sv.changedAt; sv.unsavedSince = 0; };
  // The draft on the account's server. One save at a time; a change made while it runs stays unsaved. A failure is
  // shown in the status line (never silent) and the copy on this computer is made at once. true: saved.
  const saveDraft = (quiet) => {
    if (!dRef.current.acct) return Promise.resolve(false);
    if (sv.saving && sv.pending) {
      if (quiet) return sv.pending;
      // the person asked (Ctrl+S, the menu) while a save by itself runs: that one may fail or miss the last words, so
      // theirs follows it and is never swallowed
      if (!sv.again) sv.again = sv.pending.then((ok) => { sv.again = null; return ok && !dirty.current ? true : saveDraft(false); });
      return sv.again;
    }
    sv.saving = true;
    if (!quiet) commitRecipients();              // the person's own Save: what was typed whole becomes a recipient
    const at = sv.changedAt, x = whole();
    sv.pending = (async () => {
      try {
        const p = payload(x);
        const r = await mailRequest('draft', { ...p.args, replace: x.draftUid || 0, format: x.format }, { files: p.files, ...(quiet ? {} : { by: 'person' }) });   // a save by itself has no author
        sv.serverAt = Math.max(sv.serverAt, at);
        if (sv.changedAt === at) { dirty.current = false; sv.unsyncedSince = 0; dropLocal(); } else sv.unsyncedSince = Date.now();
        if (r.uid) setD((y) => ({ ...y, draftUid: r.uid, draftFolder: y.draftFolder || 'Drafts' }));
        setDraftErr(null);
        setSavedAt(Date.now());
        if (!quiet) { setBusy(t('mail.compose.draftSaved')); setTimeout(() => setBusy(''), 1500); }
        return true;
      } catch (e) {
        const kept = await keepLocal();
        sv.unsyncedSince = Date.now();           // tried again after SERVER_MAX_MS, or sooner after the next pause
        const why = saveReason(e);               // a sentence, never lord-maild's code word (QA ws226)
        setDraftErr({ kept, reason: why ? (why.text || t(why.key, why.params)) : '' });
        return false;
      } finally { sv.saving = false; sv.pending = null; }
    })();
    return sv.pending;
  };
  useEffect(() => {
    const id = setInterval(() => {
      if (held || sv.closing) return;
      const due = dueSaves(sv, Date.now());
      if (due.local) keepLocal();
      if (due.server) saveDraft(true);
    }, 500);
    return () => clearInterval(id);
  }, [held]);
  // a copy Mail offered when it opened (Main.jsx RecoveredDrafts): it keeps its slot, and goes to the server soon
  useEffect(() => {
    if (initial?.remount) {
      // the same window again after a change of language: its slot back once the old one gave it up, and unsaved as it was
      const slot = copy.slot;
      if (slot != null) (initial.remount.closing || Promise.resolve()).then(() => claimSlot(slot)).catch(() => {});
      // (the copy on this computer may miss the last words typed: it is written again a moment later, as after any change)
      if (initial.remount.dirty) touch();
    } else if (Number.isInteger(initial?.recoverSlot)) { if (copy.slot != null) claimSlot(copy.slot); touch(); sv.localAt = sv.changedAt; sv.unsavedSince = 0; }
    return () => { if (!closingCopy.current) closingCopy.current = copy.close(); };
  }, []);

  const misspelled = () => (ed.current?.spellCount ? ed.current.spellCount() : 0);
  // ---- Alma (Alma.jsx) ----
  const textNow = () => (ed.current?.textNow ? ed.current.textNow() : d.format === 'rich' ? d.doc.text : d.body);
  const sigStart = (txt) => {
    if (d.format === 'rich') { const r = sigRange(d.doc); return r ? r[0] : -1; }
    const k = txt.indexOf('\n-- \n');
    return k >= 0 ? k : -1;
  };
  const ownPart = () => {
    const txt = textNow();
    const r = ownRange(txt, d.quote?.head || '', sigStart(txt));
    return r ? { text: txt.slice(r[0], r[1]), range: r } : null;
  };
  // the draft with the own words replaced by the translation (and, for Send Both, the original under it)
  const translatedDraft = (own, text, both) => {
    const txt = textNow();
    const r = ownRange(txt, d.quote?.head || '', sigStart(txt));
    if (!r) return d;
    const mine = baseLang(locale.get().lang) || 'en';
    const put = both ? `${text}\n\n— ${t('mail.alma.originalIn', { lang: langName(mine) })} —\n${own}` : text;
    if (d.format === 'rich') return { ...d, doc: docEdit(d.doc, r[0], r[1], put, 0) };
    return { ...d, body: `${d.body.slice(0, r[0])}${put}${d.body.slice(r[1])}` };
  };
  const almaApi = {
    original: d.kind === 'reply' && d.quote?.text ? d.quote.text : '',
    selection: () => { const a = ed.current; const rg = a?.selRange?.(); return rg && rg[1] > rg[0] ? { text: a.textNow().slice(rg[0], rg[1]), range: rg } : null; },
    own: ownPart,
    open: (job) => setJob({ ...job, model: writingReady(), at: { x: 40, y: 20 } }),
    answer: () => setJob({ action: 'answer', target: null, text: messageText({ subject: d.subject, text: d.quote?.text || '' }), range: [0, 0], insert: true, model: writingReady(), at: { x: 40, y: 20 } }),
    chooseLanguage: () => setSheet('sendIn'),
  };
  const almaItems = almaComposeItems(almaApi);
  // "When they'll read it": the hour the first recipient usually writes back (Schedule Send at it, the person's click)
  const usual = useUsualHour(d.to.length === 1 ? d.to[0].email : '');
  // checks, then the request: now (with Undo send it waits in the outbox), or at sendAt
  const send = async (sendAt, { skipSpell = false, translated = null } = {}) => {
    setErr('');
    // an address still in a field as text goes with the message; a text that is no address stops it, said. What is
    // checked and sent is the draft committed here, in this same call (dd), never a later run with the draft as it was
    // before the commit (review 2026-12-05: an address typed only in Cc was dropped or "noRecipients" shown)
    const ty = commitRecipients();
    if (ty.left) { setErr(t('mail.compose.badAddress', { addr: ty.left })); return; }
    const dd = ty.draft;
    const chk = sendCheck(dd);
    if (chk.error === 'noRecipients') { setErr(t('mail.compose.noRecipients')); return; }
    if (chk.error) { setErr(t('mail.compose.badAddress', { addr: chk.addr })); return; }
    if (!skipSpell && prefs.warnSpelling && misspelled() > 0) { setSheet({ spell: sendAt || 0 }); return; }
    // never in clear because the keys can't be read, or aren't known yet. It doesn't go by itself afterwards: a message leaves
    // on the person's own press, and lord-server looks at whose press it is while the request is made (mail_send_gate)
    if (holdKeys) { heldText.current = cryptoError(keysErr || { code: 'no-grant' }); setErr(heldText.current); return; }
    if (lostBlock) { setErr(t('mail.crypto.err.key-lost')); return; }
    if (cr.encrypt && missingKeys([...dd.to, ...dd.cc, ...dd.bcc], ks).length) { setErr(t('mail.crypto.missingBlock')); return; }
    if (sendIn && !translated) {
      const o = ownPart();
      if (o) { setSheet({ translate: sendAt || 0, own: o.text }); return; }
    }
    const x = translated ? { ...translated.draft, to: dd.to, cc: dd.cc, bcc: dd.bcc } : dd;
    const p = payload(x);
    const crypto = cryptoRequest(cr, prefs, legendText(t, tEnglish, locale.get().lang));
    if (crypto?.encrypt && prefs.brandLine) p.args = withBrand(p.args, t, cr.kind);
    if (crypto) p.args = { ...p.args, crypto };
    const undo = !sendAt && prefs.undoSend > 0 ? prefs.undoSend : 0;
    const follow = dd.followUp ? { followUp: { due: followDue(sendAt || Date.now(), dd.followUp.days), resend: !!dd.followUp.resend } } : {};
    const extra = sendAt ? { sendAt, src: srcOf(p.cids, x) } : undo ? { hold: true, sendAt: Date.now() + undo * 1000, src: srcOf(p.cids, x) } : {};
    setBusy(t('mail.compose.sending'));
    try {
      const r = await mailRequest('send', { ...p.args, ...extra, ...follow }, { files: p.files, by: 'person' });
      dirty.current = false;
      sv.serverAt = sv.changedAt;                // it is lord-maild's now (sent, or in its outbox): no draft, no copy
      sv.unsyncedSince = 0;
      dropLocal();
      setDraftErr(null);
      // the person's own words stay on this computer (Settings → Alma), found again by account, subject and recipient
      if (translated) keepOwnCopy(`o${Date.now()}`, { lang: translated.mine, text: translated.own, at: sendAt || Date.now(), acct: dd.acct, subject: dd.subject, to: dd.to[0]?.email || '' });
      if (undo && r.scheduled && Number.isInteger(r.id)) { setBusy(''); setHeld({ id: r.id, until: Date.now() + undo * 1000 }); return; }
      setBusy(r.scheduled ? t('mail.compose.scheduledFor', { when: whenText(sendAt || Date.now()) }) : t('mail.compose.sent'));
      setTimeout(() => wm.close(wid), r.scheduled ? 1400 : 600);
    } catch (e) { setBusy(''); setErr(`${t('mail.compose.failed')} ${e.code === 'crypto' || e.code === 'hands.refused' ? cryptoError(e) : sendErrorKey(e.code) ? t(sendErrorKey(e.code), { reason: e.message && e.message !== e.code ? e.message : '?' }) : e.message}`); }
  };
  // Undo send: the countdown, then the window closes (the message is lord-maild's: it goes even if the window closes)
  useEffect(() => {
    if (!held) return undefined;
    const id = setInterval(() => { if (Date.now() >= held.until) { clearInterval(id); setBusy(t('mail.compose.sent')); setTimeout(() => wm.close(wid), 500); } else tick((n) => n + 1); }, 250);
    return () => clearInterval(id);
  }, [held]);
  const undoSend = async () => {
    const h = held;
    if (!h) return;
    try { await mailRequest('outbox-cancel', { id: h.id }, { by: 'person' }); setHeld(null); touch(); setBusy(t('mail.compose.undone')); setTimeout(() => setBusy(''), 1500); } catch (e) { setHeld(null); setErr(t('mail.compose.tooLate')); }
  };

  useEffect(() => {
    // Closing waits for the draft: the copy on this computer first (it is what survives if Mail goes before the server
    // answers), then the server; the window closes when the save ends, or after 6 s with the copy kept. If neither
    // could keep the text the window stays and says so; closing it again then closes it.
    wm.setCloseGuard?.(wid, () => {
      if (sv.force || held || !dirty.current || sv.changedAt <= sv.serverAt) return true;
      if (sv.closing) return false;
      sv.closing = true;
      commitRecipients();
      setBusy(t('mail.compose.draftSaving'));
      const local = keepLocal();
      let done = false;
      const finish = async (saved) => {
        if (done) return;
        done = true;
        const kept = saved || await local;
        if (kept) { sv.force = true; wm.close(wid); return; }
        sv.closing = false;
        sv.force = true;                         // the person was told: the next close goes through
        setBusy('');
        setDraftErr({ kept: false, reason: '' });
      };
      saveDraft(true).then(finish, () => finish(false));
      setTimeout(() => finish(false), 6000);
      return false;
    });
  }, [wid, d, held]);

  useKeyboard((e) => {
    const m = e.ctrl || e.meta;
    const b = (e.base || '').toLowerCase();
    if (m && e.key === 'Enter') { send(); return true; }
    if (m && b === 's') { saveDraft(); return true; }
    return false;
  });
  // the same two while the body has the keys (a text field keeps them from useKeyboard): Ctrl+S saved nothing there
  const bodyCommand = (b) => { if (b === 's') saveDraft(); else if (b === 'enter') send(); };

  // ---- formats, signatures, templates ----
  const switchFormat = (f0) => {
    const format = formatOf(f0);                 // 'md' is Markdown
    if (format === d.format) return;
    // leaving HTML mode: the original goes into the text, quoted as these modes always had it
    if (d.format === 'rich') set({ format, orig: null, body: `${format === 'plain' ? docToText(d.doc) : docToMarkdown(d.doc)}${d.orig ? `\n\n${originalText(d.orig)}` : ''}` });
    else if (format === 'rich') set({ format, doc: d.format === 'plain' ? docFromText(d.body) : docFromMarkdown(d.body) });
    else set({ format });
  };
  const putSignature = (id, doc0 = d.doc) => {
    const s = sigById(sigs, id);
    return applySignature(doc0, s ? docParse(s.doc) : null, { place: sigs.place });
  };
  const chooseSignature = (id) => {
    if (d.format === 'rich') { const nd = putSignature(id); if (ed.current?.replaceDoc) ed.current.replaceDoc(nd); set({ doc: nd, sigId: id }); return; }
    const s = sigById(sigs, id);
    const body = d.body.replace(/\n*-- \n[\s\S]*$/, '');
    const sd = s ? docParse(s.doc) : null;
    set({ sigId: id, body: sd ? `${body}\n\n-- \n${d.format === 'plain' ? docToText(sd) : docToMarkdown(sd)}` : body });
  };
  const changeAccount = (acct) => {
    if (acct === d.acct) return;
    const kind = d.kind ? 'reply' : 'new';
    const oldDefault = sigFor(sigs, d.acct, kind)?.id || '';
    const next = sigFor(sigs, acct, kind)?.id || '';
    set({ acct });
    // the signature follows the account when it was the old account's own
    if (d.sigId === oldDefault && next !== d.sigId) setTimeout(() => chooseSignature(next), 0);
  };
  const insertTemplate = (tp) => {
    const piece = docParse(tp.doc);
    if (!d.subject && tp.subject) set({ subject: tp.subject });
    if (d.format === 'rich') { ed.current?.insertDoc?.(piece); return; }
    ed.current?.insert?.(d.format === 'plain' ? docToText(piece) : docToMarkdown(piece));
  };
  const saveTemplate = (name) => {
    let doc = d.format === 'rich' ? d.doc : d.format === 'plain' ? docFromText(d.body) : docFromMarkdown(d.body);
    const sr = sigRange(doc);
    if (sr) doc = docEdit(doc, sr[0], sr[1], '', 0);     // a template is the text, not the signature
    mailTemplates.set((tp) => addTemplate(tp, { name, subject: d.subject, doc }));
    setBusy(t('mail.tpl.saved'));
    setTimeout(() => setBusy(''), 1500);
  };

  // ---- pictures and attachments ----
  const addFiles = (kind, list) => {
    const files = [].concat(list).filter(Boolean);
    if (kind === 'attach') { set({ attachments: [...d.attachments, ...files.filter((p) => !d.attachments.includes(p))].slice(0, 15) }); return; }
    const pics = { ...d.pics };
    for (const f of files) {
      if (!pictureFileOk(attName(f))) { setErr(t('mail.fmt.notPicture')); closeFileFd(f); continue; }
      const key = `f${Object.keys(pics).length + 1}${rndHex().slice(0, 4)}`;
      pics[key] = { file: f, name: attName(f), size: attSize(f) };
      ed.current?.insertImage?.(key);
    }
    set({ pics });
  };
  const pick = (kind) => {
    if (!isolatedPim()) { setPicker(kind); return; }
    let f = null;
    try { f = pickFileFd(); } catch (e) { setErr(e.message); }
    if (f) addFiles(kind, [f]);
  };

  // ---- spelling ----
  const langs = spellLangs();
  const text = d.format === 'rich' ? d.doc.text : d.body;
  const paraLangs = langs.length ? paragraphLanguages(text, langs) : [];
  const langNow = langs.length ? languageAt(paraLangs, caret) : '';
  const autocorrect = d.format === 'rich' && prefs.autocorrect ? {
    replace: (word, txt, at) => replaceWord(word, { replacements: prefs.replacements, capitalize: prefs.capitalize, text: txt, at }),
    suggest: async (word) => closeSuggestion(word, await spellSuggest(word)),
  } : (d.format === 'rich' && prefs.capitalize ? { replace: (word, txt, at) => replaceWord(word, { capitalize: true, text: txt, at }) } : null);

  const colors = { text: th.text, dim: th.textDim, heading: th.text, code: th.accent, accent: th.accent, link: th.mode === 'dark' ? '#6cb4ff' : '#1a63d8',
    italic: th.mode === 'dark' ? '#d9cffb' : '#5b4aa3', selection: `${th.accent}55`, caret: th.accent, quoteBar: th.separator,
    popupBg: th.windowBg, popupText: th.text, border: th.separator };
  const fmtOpts = [['rich', t('mail.compose.rich')], ['markdown', t('mail.compose.markdown')], ['plain', t('mail.compose.plain')]];
  const doFmt = (fn) => { fn(ed.current); setTimeout(() => ed.current?.focus?.(), 0); };
  const accountSigs = sigs.list;
  const sigItems = [
    { label: t('mail.sig.none'), checked: !d.sigId, onClick: () => chooseSignature('') },
    ...accountSigs.map((s) => ({ label: s.name, checked: d.sigId === s.id, onClick: () => chooseSignature(s.id) })),
    '-',
    { label: t('mail.sig.edit'), onClick: () => wm.open('mail', { new: true, args: { settings: 'signatures' } }) },
  ];
  const tplItems = [
    ...mailTemplates.get().list.map((tp) => ({ label: tp.name, detail: tp.subject || undefined, onClick: () => insertTemplate(tp) })),
    ...(mailTemplates.get().list.length ? ['-'] : []),
    { label: t('mail.tpl.saveAs'), onClick: () => setSheet('template') },
    { label: t('mail.tpl.manage'), onClick: () => wm.open('mail', { new: true, args: { settings: 'templates' } }) },
  ];
  const sendItems = [
    { label: t('mail.compose.sendNow'), detail: 'Ctrl+⏎', onClick: () => send() },
    { label: t('mail.compose.scheduleSend'), onClick: () => setSheet('schedule') },
    { label: d.followUp ? t('mail.follow.on', { count: d.followUp.days }) : t('mail.follow.menu'), checked: !!d.followUp, onClick: () => setSheet('follow') },
  ];
  const left = held ? Math.max(0, Math.ceil((held.until - Date.now()) / 1000)) : 0;
  // which header rows are drawn: the person's own choice in the ribbon's Options (d.options.show), or what the message has
  const show = d.options?.show || {};
  const fromShown = accounts.length > 0 && show.from !== false;
  const ccShown = show.cc != null ? !!show.cc || d.cc.length > 0 : showCc;
  const bccShown = show.bcc != null ? !!show.bcc || d.bcc.length > 0 : showCc;
  const replyToShown = !!show.replyTo || !!d.options?.replyTo;
  // One copy of a draft like `d` through the normal send path, without this window's draft, Undo send or closing: mail
  // merge sends each person's copy with it. Signed and encrypted as this message is set to be.
  // One copy of the draft with a patch over it (mail merge): the normal send path, without closing the window or
  // changing the draft. opts.encrypt (only given when Encrypted is on): this copy encrypted, or signed only.
  const sendOne = async (x0, opts = {}) => {
    const x = { ...dRef.current, ...x0 };
    const all = [...x.to, ...x.cc, ...x.bcc];
    if (!all.length) throw new Error(t('mail.compose.noRecipients'));
    const bad = all.find((a) => !emailOk(a.email));
    if (bad) throw new Error(t('mail.compose.badAddress', { addr: bad.email }));
    if (holdKeys) throw new Error(cryptoError(keysErr || { code: 'no-grant' }));
    if (lostBlock) throw new Error(t('mail.crypto.err.key-lost'));
    const p = payload(x);
    const crc = typeof opts.encrypt === 'boolean' ? { ...cr, encrypt: opts.encrypt } : cr;
    const crypto = cryptoRequest(crc, prefs, legendText(t, tEnglish, locale.get().lang));
    if (crypto?.encrypt && prefs.brandLine) p.args = withBrand(p.args, t, cr.kind);
    const { draftUid, draftFolder, ...args } = p.args;
    await mailRequest('send', crypto ? { ...args, crypto } : args, { files: p.files, by: 'person' });
    return { ok: true };
  };
  const keysFor = async (emails) => {
    const list = [...new Set((emails || []).map((e) => String(e).toLowerCase()))];
    const r = await mailRequest('crypto-lookup', { acct: dRef.current.acct, kind: cr.kind, emails: list });
    return keyStates(list, r.has);
  };
  // What a ribbon command works with (ribbon/registry.js describes it). The editor's handle is read when it is used:
  // it changes with every draw of the editor.
  const rich = d.format === 'rich';
  const openSettings = (section) => wm.open('mail', { new: true, args: { settings: section || 'general' } });
  const ribbonCtx = {
    get ed() { return rich ? ed.current : null; },
    get md() { return d.format === 'markdown' ? ed.current : null; },
    get body() { return ed.current; },
    edRef: ed, fmt: rich ? fmt : null, d, set, format: d.format, th,
    sheet: (node) => setRibbonSheet(node || null),
    say: (text) => { setBusy(text); setTimeout(() => setBusy((b) => (b === text ? '' : b)), 2500); },
    fail: (text) => setErr(text || ''),
    focus: () => ed.current?.focus?.(),
    view: { preview, togglePreview: () => setPreview((v) => !v) },
    crypto: { kind: cr.kind, sign: cr.sign, encrypt: cr.encrypt, hasKey: !!cr.kind || own.lost || holdKeys,
      toggleSign: () => flip('sign'), toggleEncrypt: () => flip('encrypt'),
      openSecurity: () => openSettings('security') },
    actions: {
      attach: () => pick('attach'), picture: () => pick('picture'),
      link: () => (rich ? setSheet({ link: ed.current?.linkAt?.() || null }) : ed.current?.link?.()),
      signatureItems: () => sigItems, templatesItems: () => tplItems,
      sendLater: () => setSheet('schedule'), saveDraft: () => saveDraft(), setFormat: switchFormat, openSettings, sendOne, keysFor,
      draftNow: () => dRef.current, editorNow: () => ed.current,
      from: () => (account ? { name: account.name && account.name !== account.email ? account.name : '', email: account.email } : null),
      docHtml: () => { const p = payload(dRef.current); return { html: p.args.html || '', text: p.args.text || '' }; },
      // text at the caret in every body mode (the emoji picker, mail merge's fields)
      insertText: (text) => { const a = ed.current; if (!a || !text) return; if (a.insertText) a.insertText(String(text)); else a.insert?.(String(text)); setTimeout(() => ed.current?.focus?.(), 0); },
    },
  };
  return (
    <View style={{ flex: 1, backgroundColor: th.windowBg }}>
      {/* toolbar */}
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, paddingHorizontal: 12, height: 46 }}>
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 2 }}>
          <Button primary label={`➤ ${t('mail.compose.send')}`} onClick={() => send()} disabled={!!held} />
          <MenuButton icon="▾" title={t('mail.compose.sendOptions')} items={sendItems} small />
        </View>
        <Button label={`📎 ${t('mail.compose.attach')}`} onClick={() => pick('attach')} />
        <MenuButton label={t('mail.sig.menu')} icon="✍" items={sigItems} small />
        <MenuButton label={t('mail.tpl.menu')} icon="▤" items={tplItems} small />
        <Button label={`🕘 ${t('mail.compose.later')}`} onClick={() => setSheet('schedule')} />
        {almaItems.length ? <MenuButton label="Alma" icon="✦" items={almaItems} small /> : null}
        <View style={{ flex: 1 }} />
        <Segmented small options={fmtOpts} value={d.format} onChange={switchFormat} />
      </View>
      <Line th={th} />
      {/* headers */}
      {fromShown && (
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6, height: 34, paddingHorizontal: 12 }}>
          <Text style={{ width: 54, fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.compose.from')}</Text>
          <FromPicker accounts={accounts} value={d.acct} onChange={changeAccount} />
          {/* an identity of this account (Mail stage 7, Settings → Identities) */}
          {Array.isArray(account?.aliases) && account.aliases.length ? (
            <Dropdown small width={Math.min(420, Math.max(200, 44 + Math.max(account.email.length, ...account.aliases.map((a) => (a.name ? a.name.length + a.email.length + 3 : a.email.length))) * 7))} value={d.fromEmail || ''} onChange={(v) => set({ fromEmail: v })}
              options={[['', account.email], ...account.aliases.map((a) => [a.email, a.name ? `${a.name} <${a.email}>` : a.email])]} />
          ) : null}
          <View style={{ flex: 1 }} />
          {d.followUp ? (
            <View onClick={() => setSheet('follow')} style={{ flexDirection: 'row', alignItems: 'center', gap: 4, paddingHorizontal: 8, height: 22, borderRadius: 11, backgroundColor: `${th.accent}33` }}>
              <Text style={{ fontSize: 11, color: th.text }}>{d.followUp.resend ? t('mail.follow.chipResend', { count: d.followUp.days }) : t('mail.follow.chip', { count: d.followUp.days })}</Text>
            </View>
          ) : null}
        </View>
      )}
      {fromShown && <Line th={th} />}
      {cr.kind ? (
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, height: 34, paddingHorizontal: 12 }}>
          <Pill th={th} on={cr.sign} color="#0a6fd8" label={t('mail.crypto.signedPill', { proto: cr.kind === 'smime' ? 'S/MIME' : 'OpenPGP' })}
            onClick={() => flip('sign')} />
          <Pill th={th} on={cr.encrypt} color="#30a46c" label={`🔒 ${t('mail.crypto.encryptedPill')}`} onClick={() => flip('encrypt')} />
          {own.pgp && own.smime ? (
            <Segmented small options={[['pgp', 'OpenPGP'], ['smime', 'S/MIME']]} value={cr.kind} onChange={(kind) => setCr((c) => ({ ...c, kind }))} />
          ) : null}
        </View>
      ) : account && ((keysKnown && own.lost) || (holdKeys && keysErr)) ? (
        /* the account's key lost its private part, or the keys can't be read (Passwords is locked): said here, before anything is
           written. A choice that was on stays on and holds the message back until the person takes it off */
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, minHeight: 34, paddingHorizontal: 12, paddingVertical: 4 }}>
          <Pill th={th} on={cr.sign} color="#ff9f0a" label={t('mail.crypto.signedPill', { proto: 'OpenPGP' })} onClick={() => flip('sign')} />
          <Pill th={th} on={cr.encrypt} color="#ff9f0a" label={`🔒 ${t('mail.crypto.encryptedPill')}`} onClick={() => flip('encrypt')} />
          <Text style={{ flex: 1, minWidth: 0, fontSize: 12, color: '#ff9f0a', textAlign: 'start' }}>{own.lost ? t('mail.crypto.err.key-lost') : cryptoError(keysErr)}</Text>
          {!ccShown && !bccShown ? <View style={{ width: 60 }} /> : null}{/* Cc/Bcc is drawn over this end of the row */}
        </View>
      ) : keysKnown && account ? (
        /* no key for this account yet: the same pills, dimmed, lead to Settings → Security where one is made */
        <View onClick={() => wm.open('mail', { new: true, args: { settings: 'security' } })} accessibilityRole="button" accessibilityLabel={t('mail.sec.composeNoKey')}
          style={{ flexDirection: 'row', alignItems: 'center', gap: 8, height: 34, paddingHorizontal: 12 }}>
          <View style={{ flexDirection: 'row', gap: 8, opacity: 0.55 }}>
            <Pill th={th} on={false} color="#0a6fd8" label={t('mail.crypto.signedPill', { proto: 'OpenPGP' })} />
            <Pill th={th} on={false} color="#30a46c" label={`🔒 ${t('mail.crypto.encryptedPill')}`} />
          </View>
          <Text numberOfLines={1} style={{ flex: 1, fontSize: 12, color: th.accent, textAlign: 'start' }}>{t('mail.sec.composeNoKey')}</Text>
        </View>
      ) : null}
      {missing.length ? (
        <View style={{ marginHorizontal: 12, marginBottom: 4, padding: 8, paddingHorizontal: 12, borderRadius: 8, backgroundColor: '#ff9f0a33', gap: 6 }}>
          <Text style={{ fontSize: 12, color: th.text, textAlign: 'start' }}>{t('mail.crypto.missing', { names: missing.map((a) => a.name || a.email).join(', ') })}</Text>
          <View style={{ flexDirection: 'row', gap: 8, flexWrap: 'wrap' }}>
            <Button small label={t('mail.crypto.sendSignedOnly')} onClick={() => setCr((c) => ({ ...c, encrypt: false, sign: true }))} />
            <Button small label={t('mail.crypto.removeMissing')} onClick={() => {
              const drop = (l) => l.filter((a) => !missing.some((m) => m.email === a.email));
              set({ to: drop(d.to), cc: drop(d.cc), bcc: drop(d.bcc) });
            }} />
          </View>
        </View>
      ) : null}
      <Recipients label={t('mail.compose.to')} list={d.to} onChange={(to) => set({ to })} typed={typed.to} onTyped={(v) => setTyped('to', v)} autoFocus={!d.to.length} locks={crOn ? ks : null} />
      {ccShown ? <Recipients label={t('mail.compose.cc')} list={d.cc} onChange={(cc) => set({ cc })} typed={typed.cc} onTyped={(v) => setTyped('cc', v)} locks={crOn ? ks : null} /> : null}
      {bccShown ? <Recipients label={t('mail.compose.bcc')} list={d.bcc} onChange={(bcc) => set({ bcc })} typed={typed.bcc} onTyped={(v) => setTyped('bcc', v)} locks={crOn ? ks : null} /> : null}
      {!ccShown && !bccShown ? (
        <Text onClick={() => { setShowCc(true); if (show.cc != null || show.bcc != null) set({ options: { ...normOptions(d.options), show: { ...show, cc: true, bcc: true } } }); }}
          style={{ position: 'absolute', [direction() === 'rtl' ? 'left' : 'right']: 14, top: fromShown ? 88 : 54, fontSize: 12, color: th.accent, zIndex: 25 }}>{t('mail.compose.ccBcc')}</Text>
      ) : null}
      {/* Reply-To (the ribbon's Options: d.options.show.replyTo): where the answers go when it isn't the From address */}
      {replyToShown ? (
        <View style={{ flexDirection: 'row', alignItems: 'center', height: 34, paddingHorizontal: 12 }}>
          <Text style={{ minWidth: 54, marginInlineEnd: 8, fontSize: 12, color: th.textDim, textAlign: 'start', whiteSpace: 'nowrap' }}>{t('mail.ribbon.core.replyTo')}</Text>
          <View style={{ flex: 1 }}>
            <TextInput value={d.options?.replyTo || ''} onChange={(replyTo) => set({ options: { ...normOptions(d.options), replyTo } })} spellCheck={false} writing={false}
              accessibilityLabel={t('mail.ribbon.core.replyTo')} style={{ backgroundColor: 'transparent', borderWidth: 0 }} />
          </View>
        </View>
      ) : null}
      <View style={{ flexDirection: 'row', alignItems: 'center', height: 34, paddingHorizontal: 12 }}>
        <Text style={{ width: 54, fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.compose.subject')}</Text>
        <View style={{ flex: 1 }}><TextInput value={d.subject} onChange={(subject) => set({ subject })} style={{ backgroundColor: 'transparent', borderWidth: 0 }} /></View>
      </View>
      <Line th={th} />
      {sendIn ? <SendInBar to={sendIn} onChange={() => setSheet('sendIn')} onOff={() => setSendIn('')} /> : null}
      <Ribbon ctx={ribbonCtx} layout={view.ribbon} tab={view.ribbonTab} onLayout={(v) => setMailPref('ribbon', v)} onTab={(v) => setMailPref('ribbonTab', v)} />
      <View style={{ flex: 1, flexDirection: 'row' }}>
        <View ref={bodyBox} style={{ flex: 1 }}>
          {d.format === 'rich' ? (
            <RichEditor doc={d.doc} onChange={(doc) => set({ doc })} colors={colors} apiRef={ed} label={t('mail.auto.text')} autoFocus={!!d.to.length} imgs={imgs} autocorrect={autocorrect}
              onSel={(a) => { setCaret(a); setFmt(ed.current?.state?.() || null); }}
              renderImage={(k, w, h) => <InlinePicture k={k} pic={d.pics[k]} w={w} h={h} onSize={(key, sz) => setImgs((m) => (m[key] && m[key].w === sz.w ? m : { ...m, [key]: sz }))} />}
              onLinkRequest={(link) => setSheet({ link })} onPasteImage={() => pick('picture')} onCommand={bodyCommand}
              onContextMenu={(e) => openMenu(e)} />
          ) : (
            <BodyEditor value={d.body} onChange={(body) => set({ body })} colors={colors} apiRef={ed} label={t('mail.auto.text')} autoFocus={!!d.to.length} padding={14} caret={0}
              onCommand={bodyCommand} onContextMenu={(e) => openMenu(e)} />
          )}
          {ctx && (
            <ContextMenu x={ctx.x} y={ctx.y} onClose={() => setCtx(null)} items={ctx.items}
              bounds={{ w: bodyBox.current ? lord.getLayout(bodyBox.current.id)[2] : 600, h: bodyBox.current ? lord.getLayout(bodyBox.current.id)[3] : 400 }} />
          )}
          {job && <WritingPanel anchor={bodyBox} at={job.at} job={job} onClose={() => setJob(null)}
            bounds={{ w: bodyBox.current ? lord.getLayout(bodyBox.current.id)[2] : 600, h: bodyBox.current ? lord.getLayout(bodyBox.current.id)[3] : 400 }}
            onReplace={(txt) => {
              const a = ed.current;
              if (!a) return false;
              if (job.insert) { a.replaceRange(0, 0, `${txt}\n`); return true; }
              if (a.textNow().slice(job.range[0], job.range[1]) !== job.text) return false;
              a.replaceRange(job.range[0], job.range[1], txt);
              return true;
            }} />}
        </View>
        {d.format === 'markdown' && preview && <View style={{ width: 1, backgroundColor: th.separator }} />}
        {d.format === 'markdown' && preview && (
          <View style={{ flex: 1, backgroundColor: th.mode === 'dark' ? '#00000022' : '#f7f7f7' }}>
            <ScrollView style={{ flex: 1 }}><View style={{ padding: 14 }}><Markdown source={d.body} width={360} /></View></ScrollView>
          </View>
        )}
      </View>
      {d.format === 'rich' && d.orig ? <OriginalBlock orig={d.orig} onRemove={() => set({ orig: null })} /> : null}
      {d.attachments.length > 0 && (
        <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 6, padding: 10 }}>
          {d.attachments.map((p) => (
            <View key={attKey(p)} style={{ flexDirection: 'row', alignItems: 'center', gap: 6, paddingHorizontal: 10, height: 28, borderRadius: 8, backgroundColor: th.control }}>
              <Text style={{ fontSize: 12, color: th.text }}>{`📄 ${attName(p)}`}</Text>
              <Text style={{ fontSize: 11, color: th.textDim }}>{formatSize(attSize(p))}</Text>
              {attSize(p) > LARGE_ATTACHMENT ? <Button small handsDeny label={t('mail.cloud.asLink')} onClick={() => setCloudFor(p)} /> : null}
              <Text onClick={() => { closeFileFd(p); set({ attachments: d.attachments.filter((x) => x !== p) }); }} style={{ fontSize: 11, color: th.textDim }}>✕</Text>
            </View>
          ))}
        </View>
      )}
      {cloudFor ? (
        <CloudLinkSheet file={cloudFor} name={attName(cloudFor)} onCancel={() => setCloudFor(null)}
          onDone={(line) => {
            // the link goes at the end of the person's own words (above the quote and the signature); the file leaves the message
            const p = cloudFor;
            setCloudFor(null);
            setD((x) => {
              touch();
              const txt = x.format === 'rich' ? x.doc.text : x.body;
              const r = ownRange(txt, x.quote?.head || '', x.format === 'rich' ? (sigRange(x.doc)?.[0] ?? -1) : txt.indexOf('\n-- \n'));
              const at = r ? r[1] : txt.length;
              const put = `\n${line}\n`;
              const attachments = x.attachments.filter((y) => y !== p);
              if (x.format === 'rich') return { ...x, attachments, doc: docEdit(x.doc, at, at, put, 0) };
              return { ...x, attachments, body: `${x.body.slice(0, at)}${put}${x.body.slice(at)}` };
            });
            closeFileFd(p);
          }} />
      ) : null}
      {held ? (
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, paddingHorizontal: 12, height: 36, backgroundColor: `${th.accent}33` }}>
          <Text style={{ flex: 1, fontSize: 13, color: th.text, textAlign: 'start' }}>{t('mail.compose.sendingIn', { count: left })}</Text>
          <Button small primary label={t('mail.compose.undo')} onClick={undoSend} />
        </View>
      ) : null}
      {/* the status line: spelling, the paragraph's language, the draft */}
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, paddingHorizontal: 12, height: 26, backgroundColor: err ? '#ff453a22' : th.control }}>
        {err ? <Text style={{ flex: 1, fontSize: 12, color: '#ff453a', textAlign: 'start' }}>{err}</Text> : (
          <>
            {misspelled() > 0 ? <Text style={{ fontSize: 12, color: '#ff6961' }}>{`● ${t('mail.spell.count', { count: misspelled() })}`}</Text> : null}
            {langNow ? <Text style={{ fontSize: 12, color: th.textDim }}>{t('mail.spell.lang', { lang: tagName(langNow) })}</Text> : null}
            <View style={{ flex: 1 }} />
            {!busy && !held ? <SendTimeHint hour={usual} onSchedule={(at) => send(at)} /> : null}
            {draftErr && !busy ? (
              <Text accessibilityRole="alert" style={{ fontSize: 12, color: draftErr.kept ? '#ff9f0a' : '#ff453a', textAlign: 'end' }}>
                {t(draftErr.kept ? 'mail.compose.draftFailed' : 'mail.compose.draftFailedBoth')}{draftErr.reason ? ` ${draftErr.reason}` : ''}
              </Text>
            ) : <Text style={{ fontSize: 12, color: th.textDim }}>{busy || (savedAt ? t('mail.compose.savedAt', { time: formatTime(new Date(savedAt)) }) : '')}</Text>}
          </>
        )}
      </View>
      {picker && <FilePicker multiple={picker === 'attach'} title={picker === 'attach' ? t('mail.compose.attachTitle') : t('mail.fmt.pictureTitle')} onClose={() => setPicker(null)}
        onPick={(paths) => { const k = picker; setPicker(null); addFiles(k, paths); }} />}
      {sheet === 'schedule' && <ScheduleSheet account={account} onCancel={() => setSheet(null)} onSchedule={(ms) => { setSheet(null); send(ms); }} />}
      {sheet === 'follow' && <FollowSheet value={d.followUp} onCancel={() => setSheet(null)} onDone={(v) => { setSheet(null); set({ followUp: v }); }} />}
      {sheet === 'sendIn' && <LanguageSheet value={sendIn} onCancel={() => setSheet(null)} onDone={(v) => { setSheet(null); setSendIn(v); }} />}
      {sheet && typeof sheet === 'object' && 'translate' in sheet && (
        <TranslateSendSheet own={sheet.own} to={sendIn} onCancel={() => setSheet(null)}
          onSend={({ text, both }) => {
            const at = sheet.translate, own = sheet.own;
            setSheet(null);
            send(at || undefined, { skipSpell: true, translated: { draft: translatedDraft(own, text, both), own, mine: baseLang(locale.get().lang) || 'en' } });
          }} />
      )}
      {sheet === 'template' && <NameSheet title={t('mail.tpl.saveTitle')} value={d.subject} onCancel={() => setSheet(null)} onDone={(name) => { setSheet(null); saveTemplate(name); }} />}
      {sheet && typeof sheet === 'object' && 'link' in sheet && <LinkSheet link={sheet.link} onCancel={() => setSheet(null)} onDone={(href, label) => { setSheet(null); doFmt((a) => a?.link(href, label)); }} />}
      {ribbonSheet}
      {sheet && typeof sheet === 'object' && 'spell' in sheet && (
        <ConfirmDialog title={t('mail.spell.warnTitle', { count: misspelled() })} detail={t('mail.spell.warnDetail')} okLabel={t('mail.spell.sendAnyway')} cancelLabel={t('mail.spell.review')}
          onCancel={() => { setSheet(null); ed.current?.focus?.(); }} onOk={() => { const at = sheet.spell; setSheet(null); send(at || undefined, { skipSpell: true }); }} />
      )}
    </View>
  );

  function openMenu(e) {
    const a = ed.current;
    const base = [
      { label: t('mail.compose.cut'), hint: 'Ctrl+X', disabled: !a?.hasSelection?.(), onClick: () => ed.current?.cut?.() },
      { label: t('mail.compose.copy'), hint: 'Ctrl+C', disabled: !a?.hasSelection?.(), onClick: () => ed.current?.copy?.() },
      { label: t('mail.compose.paste'), hint: 'Ctrl+V', onClick: () => ed.current?.paste?.() },
      '-',
      { label: t('mail.compose.selectAll'), hint: 'Ctrl+A', onClick: () => ed.current?.selectAll?.() },
    ];
    const at = bodyBox.current ? e.local(bodyBox.current) : { x: e.x, y: e.y };
    const range = a?.selRange?.() || [0, 0], selected = range[1] > range[0] ? a.textNow().slice(range[0], range[1]) : '';
    const items = editorMenuRows({ base, hit: a?.spellHit?.(e), selected, onReplaceWord: (x, y, w) => ed.current?.replaceRange?.(x, y, w),
      openWriting: (o) => setJob({ ...o, text: selected, range, at }), refresh: (rows) => setCtx((c) => (c && c.at === at ? { ...c, items: rows } : c)) });
    setCtx({ ...at, at, items });
  }
}

