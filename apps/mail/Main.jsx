// Main.jsx — Mail's main window (Mail roadmap stage 1, docs/MAIL.md "The window"): the layout and behaviour of a classic
// desktop mail client with LordOS's own look. A title band in the account's color with the search field in the middle,
// the command bar, the folder pane with its rail (Mail, Calendar, Contacts, Tasks, More), the message list (Focused /
// Other, date sections, conversations) and the reading pane on the right, at the bottom or off, and the My Day panel.
// The folder pane and the list are resized by their edge and the folder pane hides (layoutmodel.js, Splitter.jsx); the
// "List" layout shows the messages as a full-width grid of columns (Grid.jsx).
// The rail's Calendar, Contacts and Tasks are the Calendar, Contacts and Reminders apps' own views, drawn in this window
// over the same lord-maild requests Mail already makes (no new broker request); the standalone apps stay.
import { trySaveNow, isRefused } from './savemodel.js';
import { withShown, withBlocked, withReport } from './safetymodel.js';
import {
  View, Text, useTheme, useStore, useAppWindow, useNavigateButtons, useKeyboard, useWindowState, Button, t, wm, windows,
  Toolbar, ToolbarButton, ToolbarSpacer, ToolbarDivider, SearchField, Hairline, MenuButton, Segmented, ContextMenu, direction, textDirection,
  mailRequest, onMailEvent, mailStatus, mailConfig, mailAccounts, mailAvailable, useSidebar, useNarrow, SidebarToggle, SidebarOverlay,
  accountNames, accountColor, mailProfiles, mailScopeAccounts, switchMailProfile, writingReady, ScrollView, isolatedPim, locale, errorText,
} from '@lordos/sdk';
import { useEffect, useMemo, useRef, useState } from 'react';
import { AccountSetup, AccountsPanel, CertDialog, PasswordPrompt, SignInAgain, Sheet } from './Setup.jsx';
import { toggleCollapsed } from './foldertree.js';
import { categoryName, folderName, safeName, listDate } from './util.js';
import { Glyph, RailGlyph } from './glyphs.jsx';
import { MessageView, ThreadItem, LinkSheet } from './Reading.jsx';
import { MessageList, useSize } from './List.jsx';
import { MessageGrid } from './Grid.jsx';
import { Splitter, SplitGhost } from './Splitter.jsx';
import { panes, sideMin, listMin, estimate } from './layoutmodel.js';
import { ScheduledList, useOutbox } from './Scheduled.jsx';
import { scheduledRows } from './schedulemodel.js';
import { FolderPane, Rail } from './Pane.jsx';
import { orphanSettings } from './panemodel.js';
import { RecoveredDrafts } from './Recovered.jsx';
import { MyDay } from './MyDay.jsx';
import { compose, replyDraft } from './actions.js';
import { sayView, saySheet, sayOpened, sayOpenFailed } from './handsevents.js';
import { useLabels, nameOf, LabelChip, labelMenuItems, LabelAlmaSheet, startLabels, setMailFront, mailLabels } from './Labels.jsx';
import { messageMenu, bySlot, rowMarks, isSuspectSlot, trustSender as trustLabelSender } from './labelsmodel.js';
import { successor, sameMessage, failure, isUnread, withRead, openedRead } from './actionmodel.js';
import { InboxSummarySheet } from './Alma.jsx';
import { AlmaPanel } from './AlmaPanel.jsx';
import { mailAlma, useMailAlma, teachFocused } from './almastore.js';
import { needsTranslation } from './almamodel.js';
import { startTools, useTools, toggleVip, toggleLater, isLater, snooze, screen, runQuickStep, toTask, toNote } from './tools.js';
import { snoozePresets } from './toolsmodel.js';
import { Palette, LaterList, AttachmentsSheet } from './Tools.jsx';

// the language a reply to msg goes out in, when Alma should translate it (Settings → Alma, and the sender's language
// isn't the person's); '' otherwise
const almaReplyLang = (msg) => (mailAlma.get().replyInTheirs ? needsTranslation(msg.text || '', locale.get().lang) : '');
import { focusApplies, openSync, emptyKey, eventReload } from './listmodel.js';
import { useMailPrefs, setMailPref, setMailDue, setMailSize } from './prefs.js';
import { dueKey, dueOf, duePresets } from './prefsmodel.js';
import CalendarApp from '../calendar/index.jsx';
import ContactsApp from '../contacts/index.jsx';
import RemindersApp from '../reminders/index.jsx';

// a small window (a Workspaces tile): below SIDE_AT the folder pane hides behind a toolbar button, below ONE_AT the
// list and the message take turns (the message with a back button); My Day shows from MYDAY_AT
const SIDE_AT = 820, ONE_AT = 640, MYDAY_AT = 1080;
const MARK_DELAY = 1200;

// (GitHub #449) the narrowest window whose command bar holds the search field (Settings → Appearance → Search field)
const SEARCH_BAR_MIN = 860;

export const openSettings = (section) => wm.open('mail', { new: true, args: { settings: section || 'general' } });

// the title band: the search field in the middle, on the current account's color (the theme's accent without one)
function TitleBand({ color, q, onQ, onCancel, start }) {
  return (
    <View style={{ height: 40, flexDirection: 'row', alignItems: 'center', paddingHorizontal: 10, backgroundColor: color }}>
      <View style={{ position: 'absolute', left: 0, right: 0, top: 0, bottom: 0, alignItems: 'center', justifyContent: 'center', pointerEvents: 'box-none' }}>
        {/* the hook for asking Alma comes with Stage 4; today the field searches mail */}
        <SearchField value={q} onChange={onQ} onCancel={onCancel} placeholder={t('mail.search.placeholder')} width={420} style={{ maxWidth: '70%' }} />
      </View>
      {start}
    </View>
  );
}

export function MailMain() {
  const th = useTheme();
  const { id: wid, args, focused } = useAppWindow();
  const st = useStore(mailStatus);
  const prefs = useMailPrefs();
  const almaPrefs = useMailAlma();             // Alma: Focused / Other as taught (alma.json)
  const tools = useTools();                  // Mail stage 7: screener, VIP, snooze, reply later, quick steps (tools.json)
  useEffect(() => { startTools(); startLabels(); }, []);
  // (GitHub #482) the last main window closing takes the Settings window with it (compose windows stay: panemodel.js)
  useEffect(() => () => { setTimeout(() => { for (const id of orphanSettings(windows.get())) wm.close(id); }, 0); }, []);
  // (labels) spoken alerts are for when Mail is not the window in front
  useEffect(() => { setMailFront(focused); }, [focused]);
  const labelsSt = useLabels();
  const [rail, setRail] = useWindowState('rail', 'mail');
  const [folders, setFolders] = useState([]);
  const [src, setSrc] = useState({ kind: 'unified', folder: 'inbox' });
  const outbox = useOutbox();                // the Scheduled folder (Mail stage 2): lord-maild's outbox and follow-ups
  const nScheduled = scheduledRows(outbox.items, []).length;
  const [listRev, setListRev] = useState(0);
  const [sel, setSel] = useState(null);                 // list item
  const [msg, setMsg] = useState(null);
  const [thread, setThread] = useState([]);
  const [expanded, setExpanded] = useState({});
  const [loadErr, setLoadErr] = useState('');
  const [q, setQ] = useState('');
  const [sheet, setSheet] = useState(null);             // 'setup' | 'accounts' | { cert } | { password } | { link } | { menu }
  const [ctx, setCtx] = useState(null);                 // a row's context menu: { x, y, items }
  const [cfg, setCfg] = useState(mailConfig.get());
  const readingRef = useRef(null);
  const { w: readW } = useSize(readingRef, 400);
  const rootRef = useRef(null);
  const { w: rootW, h: rootH } = useSize(rootRef, 400);
  const listApi = useRef(null);
  const accounts = cfg.accounts.filter((a) => a.kind === 'mail');
  const names = accountNames(cfg.accounts);
  const profiles = mailProfiles(cfg);
  const scope = mailScopeAccounts(cfg);
  const side = useSidebar(SIDE_AT);
  // the panes' widths (layoutmodel.js): the person's, per window size class, inside bounds whose minimums are measured
  // from what a row has to show (the longest standard folder; an avatar, a sender, the marks and the date)
  const lang = locale.get().lang;
  const mins = useMemo(() => {
    const measure = (s, size, weight) => { try { return lord.measureText(s, size, weight); } catch (e) { return estimate(s, size, weight); } };
    const rows = ['mail.unread', 'mail.flagged', ...['inbox', 'drafts', 'sent', 'archive', 'junk', 'trash', 'scheduled'].map((f) => `mail.folder.${f}`)].map((k) => t(k));
    return { side: sideMin(rows, measure), list: listMin(measure, listDate(new Date(2000, 10, 28).getTime())) };
  }, [lang]);
  const L = panes({ rootW, reading: prefs.reading, sizes: prefs.sizes, sideMin: mins.side, listMin: mins.list, myDay: prefs.myDay && rootW >= MYDAY_AT, narrow: side.narrow });
  const sideW = L.side, listW = L.list;
  // the folder pane hides behind its button: the overlay's in a small window, else for good (kept per size class)
  const paneShown = side.narrow ? side.shown : !L.sideHidden;
  const togglePane = () => (side.narrow ? side.toggle() : setMailSize('sideHidden', L.cls, !L.sideHidden));
  const narrow1 = useNarrow(ONE_AT);
  const gridOn = L.grid && !narrow1;                    // the list as a grid of columns (the cards where it doesn't fit)
  const single = narrow1 || prefs.reading === 'off' || prefs.reading === 'grid';
  const [opened, setOpened] = useState(false);          // one pane at a time: the message instead of the list
  // the mouse's back and forward buttons (GitHub #234), where the window shows one pane at a time
  useNavigateButtons((d) => { if (single) setOpened(d === 'forward' && !!sel); });

  const srcKey = JSON.stringify(src);
  useEffect(() => { setLoadErr(''); sayView(src); }, [srcKey]);
  useEffect(() => { saySheet(sheet); }, [sheet]);
  // another mailbox: a small window's sidebar closes and the list comes back (not for a message opened from elsewhere)
  const keepOpen = useRef(false);
  const openSeq = useRef(0);                            // which openItem() is the latest: an older answer is dropped
  useEffect(() => {
    if (side.narrow && side.shown) side.close();
    // (GitHub #450) and the reading pane empties: the message read before belongs to the mailbox left
    if (keepOpen.current) keepOpen.current = false; else { openSeq.current++; setOpened(false); setSel(null); setMsg(null); setThread([]); setLoadErr(''); }
  }, [srcKey]);
  // the folder list as lord-maild has it now; the same answer as before keeps the same state (nothing is drawn again)
  const loadFolders = () => mailRequest('folders').then((r) => {
    const next = r.accounts || [];
    setFolders((old) => (JSON.stringify(old) === JSON.stringify(next) ? old : next));
  }).catch(() => {});
  // lord-maild's events: what changed is read again (listmodel.js eventReload), at most every 400 ms. An account saying
  // the status it already had asks for nothing; a new status only for the folder pane; the list is read again when a
  // folder changed, and draws again only if what it shows did (sameList).
  useEffect(() => {
    loadFolders();
    let timer = null, list = false;
    const seen = {};
    const off = onMailEvent((ev) => {
      const what = eventReload(ev, seen);
      if (!what) return;
      if (what === 'list') list = true;
      if (!timer) timer = setTimeout(() => {
        timer = null;
        loadFolders();
        if (!list) return;
        list = false;
        // the list reads itself again (List.jsx api.reload): no state of this window changes for it
        const reload = listApi.current && listApi.current.reload;
        if (typeof reload === 'function') reload(); else setListRev((v) => v + 1);
      }, 400);
    });
    return () => { off(); if (timer) clearTimeout(timer); };
  }, []);
  // the accounts file, read again when the store says something changed; the same file keeps the same state
  useEffect(() => mailStatus.subscribe(() => {
    const next = mailConfig.get();
    setCfg((old) => (JSON.stringify(old) === JSON.stringify(next) ? old : next));
  }), []);

  // opened from a notification or another app (Calendar and Contacts: Add Account → setup 'dav'; setup 'mail': Add Account;
  // Account Settings / Remove Account → accounts, on one of theirs)
  useEffect(() => {
    if (args?.setup === 'dav') setSheet({ setup: 'dav', preset: typeof args.preset === 'string' ? args.preset : 'other' });
    if (args?.setup === 'mail') setSheet('setup');
    if (typeof args?.accounts === 'string') setSheet({ accounts: args.accounts, confirm: !!args.remove });
    if (args?.acct && args?.folder) {
      const to = { kind: 'folder', acct: args.acct, folder: args.folder };
      setRail('mail');
      if (args.uid) { keepOpen.current = JSON.stringify(to) !== srcKey; setOpened(true); }
      setSrc(to);
      if (args.uid) openItem({ acct: args.acct, folder: args.folder, uid: args.uid });
    }
  }, [args?.nonce]);

  const openItem = async (it) => {
    const seq = ++openSeq.current;
    setSel(it);
    setLoadErr('');
    setExpanded({});
    try {
      const m = await mailRequest('open', { acct: it.acct, folder: it.folder, uid: it.uid });
      if (seq !== openSeq.current) return;          // another message, or another mailbox, since (GitHub #450)
      setMsg(m);
      sayOpened(m);
      // the optional domain age (Settings → Privacy & Security): lord-maild looks up the domains it had no answer for,
      // then the message is judged again (docs/MAIL.md "Domain age")
      if (m.rdapPending?.length && mailConfig.get().rdapLookups) {
        mailRequest('rdap', { domains: m.rdapPending.slice(0, 10) })
          .then(() => mailRequest('open', { acct: it.acct, folder: it.folder, uid: it.uid }))
          .then((m2) => setMsg((cur) => (cur && cur.uid === m2.uid && cur.folder === m2.folder && cur.acct === m2.acct ? { ...cur, safety: m2.safety } : cur)))
          .catch(() => {});
      }
      if (it.n > 1 && it.tk) {
        const r = await mailRequest('thread', { acct: it.acct, tk: it.tk }).catch(() => ({ items: [] }));
        if (seq !== openSeq.current) return;
        setThread(r.items || []);
      } else setThread([]);
      // marked as read after a moment, like other mail apps (Settings → Reading: right away, or never)
      // (the selection learns it too: "Read / Unread" decides from it, and would mark an already read message read again)
      const mark = () => mailRequest('flag', { acct: it.acct, folder: it.folder, uids: [it.uid], add: ['seen'] })
        .then(() => setSel((x) => (sameMessage(x, it) ? openedRead(x) : x))).catch(() => {});
      if (!m.seen && prefs.markRead === 'delay') setTimeout(mark, MARK_DELAY);
      else if (!m.seen && prefs.markRead === 'open') mark();
    } catch (e) { if (seq !== openSeq.current) return; sayOpenFailed(e.code); setMsg(null); setLoadErr(e.code === 'offline' ? t('mail.offlineNotCached') : e.code === 'too-big' ? t('mail.openTooBig')
      : e.code === 'bad-json' || e.code === 'memory' ? t('mail.openFailed', { error: e.code }) : e.message); }
  };

  const selKey = sel ? `${sel.acct}|${sel.folder}|${sel.uid}` : null;
  const targets = (it = sel) => {
    if (!it) return null;
    const list = it.thread?.length ? it.thread : [{ acct: it.acct, folder: it.folder, uid: it.uid }];
    return { acct: it.acct, folder: it.folder, uids: list.filter((x) => x.folder === it.folder && x.acct === it.acct).map((x) => x.uid) };
  };
  // Folders with subfolders open and close; which ones are closed is kept per account in the accounts
  // file (`collapsed`, IMAP names), so the next launch shows the same tree.
  const toggleFolder = (a, name) => {
    const cur = mailAccounts.get(a.id);
    if (cur) mailAccounts.update(a.id, { collapsed: toggleCollapsed(cur.collapsed, name, a.folders) }).catch(() => {});
  };
  // A click on an account's header folds the whole account to that one line (#121), saved the same way
  // (`folded`); the header then shows the account's unread mail.
  const toggleAccount = (a) => {
    const cur = mailAccounts.get(a.id);
    if (cur) mailAccounts.update(a.id, { folded: !cur.folded }).catch(() => {});
  };
  const acctFolders = (acct) => folders.find((a) => a.id === acct)?.folders || [];
  const specialOf = (acct, name) => acctFolders(acct).find((f) => f.name === name)?.special || '';
  const specialName = (acct, sp) => acctFolders(acct).find((f) => f.special === sp)?.name;
  // Delete here removes for good (lord-maild: in the Trash, or an account without one): the toolbar's Delete is then the
  // person's own press (docs/HANDS.md "Final controls"); lord-maild refuses that delete to an AI agent's input whatever
  // asked for it (a key, a menu row: maild.c)
  const deletesForGood = (it = sel) => !!it && (specialOf(it.acct, it.folder) === 'trash' || !specialName(it.acct, 'trash'));
  // a folder the person opens is read from the server now (listmodel.js openSync): the only thing that reads Gmail's
  // "All Mail", and what brings a folder the first sync has not reached yet. Once the folder list knows the folder.
  const openKey = src.kind === 'folder' && acctFolders(src.acct).some((f) => f.name === src.folder) ? `${src.acct}\u0000${src.folder}` : '';
  useEffect(() => {
    const rq = openKey ? openSync(src, specialOf) : null;
    if (rq) mailRequest('sync', { acct: rq.acct, folder: rq.folder }).catch(() => {});
  }, [openKey]);
  // ---- changes of the mailbox, shown at once (actionmodel.js) ----
  // lord-maild changes its cache when it takes the request and tells the server after, so nothing here waits for the
  // answer: the list is read again right away and the next message opens. If the server doesn't make the change
  // lord-maild puts its cache back and answers with why: the list is read again and the reason shown over it.
  const [notice, setNotice] = useState('');
  const noticeTimer = useRef(null);
  useEffect(() => () => { if (noticeTimer.current) clearTimeout(noticeTimer.current); }, []);
  const failed = (e) => {
    const f = failure(e);
    setNotice(t(f.key, f.args));
    if (noticeTimer.current) clearTimeout(noticeTimer.current);
    noticeTimer.current = setTimeout(() => { noticeTimer.current = null; setNotice(''); }, 9000);
    setListRev((v) => v + 1);
    loadFolders();
  };
  // → a promise of whether the server made the change (never rejected)
  const change = (op, args) => {
    const p = mailRequest(op, args, { by: 'person' }).then(() => true, (e) => { failed(e); return false; });
    setListRev((v) => v + 1);
    return p;
  };
  // a message (or its conversation) leaves its folder: out of the list now, and the next one takes its place
  const leave = (it, op, args) => {
    const mine = it === sel || sameMessage(it, sel);
    const next = mine ? successor(listApi.current?.neighbour, selKey) : null;
    const p = change(op, args);
    if (mine) { if (next) openItem(next); else { setSel(null); setMsg(null); } }
    return p;
  };
  const act = {
    reply: () => msg && compose(replyDraft(msg, 'reply')),
    // Alma's reply (a smart reply, "answer every question", or the summary's Reply): its text at the top of the draft, and
    // the sender's language to send it in when it isn't the person's (Alma.jsx; the person edits and sends it)
    almaReply: (text) => msg && compose({ ...replyDraft(msg, 'reply'), lead: text || '', replyLang: almaReplyLang(msg) }),
    replyAll: () => msg && compose(replyDraft(msg, 'all')),
    forward: async () => {
      if (!msg) return;
      const d = replyDraft(msg, 'forward');
      // the original's attachments go along (saved from the cache)
      const paths = [];
      for (const a of msg.atts || []) {
        try {
          const r = await mailRequest('attachment', { acct: msg.acct, folder: msg.folder, uid: msg.uid, idx: a.idx });
          if (isolatedPim()) {
            const fd = lord.mail.attachmentFd(r.path);
            if (fd >= 0) paths.push({ fd, name: safeName(a.name), size: a.size || 0 });
          } else paths.push(`${lord.mail.cacheDir()}/${r.path}`);
        } catch (e) { /* skip */ }
      }
      delete d.forwardAtts;
      compose({ ...d, attachments: paths, noSignature: false });
    },
    archive: async (it = sel) => {
      const tg = targets(it); if (!tg) return;
      let to = specialName(tg.acct, 'archive');
      if (!to) { await mailRequest('create-folder', { acct: tg.acct, name: 'Archive' }).catch(() => {}); to = 'Archive'; }
      if (to === tg.folder) return;
      return leave(it, 'move', { ...tg, to });
    },
    move: (to, it = sel) => {
      const tg = targets(it); if (!tg || !to || to === tg.folder) return undefined;
      return leave(it, 'move', { ...tg, to });
    },
    remove: (it = sel) => {
      const tg = targets(it); if (!tg) return undefined;
      return leave(it, 'delete', tg);
    },
    // the marks: the row and the reading pane show them at once; a refusal puts them back
    flag: (it = sel, on = !(it?.anyFlag || it?.flagged)) => {
      const tg = targets(it); if (!tg) return undefined;
      const p = change('flag', { ...tg, ...(on ? { add: ['flagged'] } : { remove: ['flagged'] }) });
      if (!on) setMailDue(dueKey(it), null);
      if (it === sel) setSel({ ...sel, anyFlag: on, flagged: on });
      return p.then((ok) => { if (!ok) setSel((x) => (sameMessage(x, it) ? { ...x, anyFlag: !on, flagged: !on } : x)); return ok; });
    },
    due: async (ms, it = sel) => {
      if (!it) return;
      setMailDue(dueKey(it), ms);
      if (ms && !(it.anyFlag || it.flagged)) await act.flag(it, true);
      else setListRev((v) => v + 1);
    },
    pin: (it = sel) => {
      const tg = targets(it); if (!tg) return undefined;
      const on = !it.pinned;
      const p = change('flag', { ...tg, ...(on ? { add: ['pinned'] } : { remove: ['pinned'] }) });
      if (it === sel) setSel({ ...sel, pinned: on });
      return p.then((ok) => { if (!ok) setSel((x) => (sameMessage(x, it) ? { ...x, pinned: !on } : x)); return ok; });
    },
    unread: (it = sel) => {
      const tg = targets(it); if (!tg) return undefined;
      const unread = isUnread(it);
      const p = change('flag', { ...tg, ...(unread ? { add: ['seen'] } : { remove: ['seen'] }) });
      if (it === sel) setSel(withRead(sel, unread));
      return p?.then ? p.then((ok) => { if (!ok) setSel((x) => (sameMessage(x, it) ? withRead(x, !unread) : x)); return ok; }) : p;
    },
    label: (l, it = sel) => {
      const tg = targets(it); if (!tg) return undefined;
      const has = (it.labels || []).includes(l);
      const p = change('flag', { ...tg, ...(has ? { remove: [`label${l}`] } : { add: [`label${l}`] }) });
      // taking Scam or Spam off says the sender is fine: Alma never puts those two on their mail again (labelsmodel.js)
      if (has && it.email && isSuspectSlot(mailLabels.get(), l)) mailLabels.set((x) => trustLabelSender(x, it.email));
      // (a label stays on this computer when the server refuses it: lord-maild doesn't undo labels, so nothing to put back)
      if (it === sel) setSel({ ...sel, labels: has ? (sel.labels || []).filter((x) => x !== l) : [...(sel.labels || []).filter((x) => x !== l), l] });
      return p;
    },
    junk: (it = sel) => {
      const tg = targets(it); if (!tg) return undefined;
      const to = specialName(tg.acct, 'junk');
      return to && to !== tg.folder ? leave(it, 'move', { ...tg, to }) : undefined;
    },
    sync: () => mailRequest('sync', {}, { by: 'person' }).catch(() => {}),
  };

  const onLink = (link) => {
    if (!link?.h) return;
    if (/^mailto:/i.test(link.h) && !link.blocked) {
      const [addr, qs] = link.h.slice(7).split('?');
      const subj = /(?:^|&)subject=([^&]*)/i.exec(qs || '');
      compose({ to: [{ name: '', email: decodeURIComponent(addr) }], subject: subj ? decodeURIComponent(subj[1]) : '' });
      return;
    }
    setSheet({ link });
  };

  // the scam warning's buttons (safetymodel.js): every choice goes into the accounts file
  // A save lord-server refuses (an AI agent's input never makes these choices, brokermail.c) or that fails is said in
  // the notice over the list, and nothing else of the button happens (QA ws226: the press did nothing and said nothing).
  const saySave = (e) => {
    if (!e) return;
    setNotice(isRefused(e) ? t('mail.crypto.err.hands') : errorText(e) || String(e.message || e.code || e));
    if (noticeTimer.current) clearTimeout(noticeTimer.current);
    noticeTimer.current = setTimeout(() => { noticeTimer.current = null; setNotice(''); }, 9000);
  };
  const ownSave = (next) => { const ok = trySaveNow(() => mailConfig.save(next), saySave); if (ok) setCfg(mailConfig.get()); return ok; };
  const onSafety = {
    show: (m) => { ownSave(withShown(mailConfig.get(), m)); },
    junkBlock: async (m) => {
      if (!ownSave(withBlocked(mailConfig.get(), m.from?.[0]?.email))) return;
      await act.junk({ acct: m.acct, folder: m.folder, uid: m.uid });
    },
    report: async (m) => {
      if (!ownSave(withReport(mailConfig.get(), m, Date.now()))) return;
      await act.junk({ acct: m.acct, folder: m.folder, uid: m.uid });
    },
  };

  const trustSender = (email) => {
    if (!email) return;
    const c = mailConfig.get();
    mailConfig.save({ ...c, trustedSenders: [...new Set([...(c.trustedSenders || []), email])] });
    setCfg(mailConfig.get());
  };
  const setProfile = (id) => { mailConfig.save(switchMailProfile(mailConfig.get(), id)); setCfg(mailConfig.get()); setSel(null); setMsg(null); };

  const onQ = (v) => {
    setQ(v);
    if (v.trim().length >= 2) { setRail('mail'); setSrc({ kind: 'search', q: v.trim() }); } else if (!v.trim() && src.kind === 'search') setSrc({ kind: 'unified', folder: 'inbox' });
  };
  const go = (s) => { setSrc(s); setQ(''); };

  useKeyboard((e) => {
    if (!focused || rail !== 'mail') return false;
    const m = e.ctrl || e.meta;
    const b = (e.base || '').toLowerCase();
    if (m && b === 'n') { compose(); return true; }
    if (m && b === 'r' && !e.shift) { act.reply(); return true; }
    if (m && b === 'r' && e.shift) { act.replyAll(); return true; }
    if (m && b === 'j') { act.forward(); return true; }
    if (m && b === 'e') { act.archive(); return true; }
    if (m && b === ',') { openSettings(); return true; }
    if (m && b === 'k') { setSheet('palette'); return true; }
    if (m && b === 'b') { togglePane(); return true; }
    if (!m && (e.key === 'Delete' || (e.key === 'Backspace' && e.meta))) { act.remove(); return true; }
    if (!m && (e.key === 'ArrowDown' || e.key === 'ArrowUp') && selKey) { const n = listApi.current?.neighbour(selKey, e.key === 'ArrowDown' ? 1 : -1); if (n) openItem(n.it); return true; }
    return false;
  });

  const now = Date.now();
  const presets = duePresets(now, 1);
  const flagItems = (it) => [
    { label: (it?.anyFlag || it?.flagged) ? t('mail.flag.clear') : t('mail.flag.set'), onClick: () => act.flag(it) },
    '-',
    { label: t('mail.due.setToday'), onClick: () => act.due(presets.today, it) },
    { label: t('mail.due.setTomorrow'), onClick: () => act.due(presets.tomorrow, it) },
    { label: t('mail.due.setNextWeek'), onClick: () => act.due(presets.nextWeek, it) },
    { label: t('mail.due.clear'), disabled: !dueOf(prefs, it || {}), onClick: () => act.due(null, it) },
  ];
  const moveItems = (it) => {
    const list = it ? acctFolders(it.acct).filter((f) => !f.noselect && f.name !== it.folder) : [];
    return list.length ? list.map((f) => ({ label: folderName(f), onClick: () => act.move(f.name, it) })) : [{ label: t('mail.empty'), disabled: true }];
  };
  const viewItems = [
    { label: t('mail.view.right'), checked: prefs.reading === 'right', onClick: () => setMailPref('reading', 'right') },
    { label: t('mail.view.bottom'), checked: prefs.reading === 'bottom', onClick: () => setMailPref('reading', 'bottom') },
    { label: t('mail.view.off'), checked: prefs.reading === 'off', onClick: () => setMailPref('reading', 'off') },
    { label: t('mail.layout.grid'), checked: prefs.reading === 'grid', onClick: () => setMailPref('reading', 'grid') }, '-',
    { label: paneShown ? t('mail.layout.hidePane') : t('mail.layout.showPane'), hint: '❖B', onClick: togglePane }, '-',
    { label: t('mail.settings.focused'), checked: prefs.focused, onClick: () => setMailPref('focused', !prefs.focused) },
    { label: t('mail.settings.threaded'), checked: prefs.threaded, onClick: () => setMailPref('threaded', !prefs.threaded) },
    { label: t('mail.myDay.title'), checked: prefs.myDay, onClick: () => setMailPref('myDay', !prefs.myDay) },
  ];

  useEffect(() => {
    wm.setMenus(wid, [
      { label: t('mail.menu.file'), items: [
        { label: t('mail.new'), hint: '❖N', onClick: () => compose() },
        { label: t('mail.menu.addAccount'), onClick: () => setSheet('setup') },
        { label: t('mail.menu.accounts'), onClick: () => setSheet('accounts') },
        { label: t('mail.settings.title'), hint: '❖,', onClick: () => openSettings() }, '-',
        { label: t('mail.menu.sync'), onClick: act.sync },
      ] },
      { label: t('mail.menu.view'), items: [
        ...['mail', 'calendar', 'contacts', 'tasks'].map((k) => ({ label: t(`mail.rail.${k}`), checked: rail === k, onClick: () => setRail(k) })), '-',
        ...viewItems,
      ] },
      { label: t('mail.menu.message'), items: [
        { label: t('mail.reply'), hint: '❖R', onClick: act.reply, disabled: !msg },
        { label: t('mail.replyAll'), hint: '❖⇧R', onClick: act.replyAll, disabled: !msg },
        { label: t('mail.forward'), hint: '❖J', onClick: act.forward, disabled: !msg }, '-',
        { label: t('mail.archive'), hint: '❖E', onClick: () => act.archive(), disabled: !sel },
        { label: t('mail.delete'), hint: '⌦', onClick: () => act.remove(), disabled: !sel },
        { label: t('mail.junk'), onClick: () => act.junk(), disabled: !sel },
        { label: t('mail.markUnread'), onClick: () => act.unread(), disabled: !sel },
        { label: t('mail.flag'), onClick: () => act.flag(), disabled: !sel },
        { label: sel?.pinned ? t('mail.unpin') : t('mail.pin'), onClick: () => act.pin(), disabled: !sel },
      ] },
    ]);
  });

  const railMore = [
    { label: t('mail.settings.title'), onClick: () => openSettings() },
    { label: t('mail.menu.addAccount'), onClick: () => setSheet('setup') },
    { label: t('mail.menu.accounts'), onClick: () => setSheet('accounts') }, '-',
    { label: t('mail.rail.openCalendar'), onClick: () => wm.open('calendar') },
    { label: t('mail.rail.openContacts'), onClick: () => wm.open('contacts') },
    { label: t('mail.rail.openReminders'), onClick: () => wm.open('reminders') },
  ];
  const pane = (
    <FolderPane scheduled={nScheduled} folders={folders} cfg={cfg} st={st} src={src} onSrc={go} names={names} scope={scope} profiles={profiles} profile={cfg.profile}
      onProfile={setProfile} onToggleAccount={toggleAccount} onToggleFolder={toggleFolder} onSheet={setSheet}
      onRail={setRail} width={sideW} fill={side.narrow} />
  );

  // the band's color: the account in view, else the theme's accent
  const viewAcct = src.kind === 'folder' ? src.acct : scope && scope.length === 1 ? scope[0] : null;
  const band = accountColor(accounts.find((a) => a.id === viewAcct)) || th.accent;
  const reading1 = single && opened && !!sel;   // one pane at a time, showing the message
  const step = (d) => { const n = selKey ? listApi.current?.neighbour(selKey, d) : null; if (n) openItem(n.it); };
  const wide = rootW >= 1180;                   // the command bar's labels
  // Summarize Inbox (Alma.jsx) and Ask Alma (AlmaPanel.jsx): only where Alma can write, so neither shows while Alma is
  // off or has no model (GitHub #449: Ask Alma stayed in the command bar with Alma off)
  const alma = !!writingReady();
  // (GitHub #449) Settings → Appearance → Search field: in the command bar, with no title band (only on the Mail rail,
  // where the command bar is; the other rails then have no search field, as the band searched mail only). Narrower than
  // SEARCH_BAR_MIN the command bar has no room for it (its buttons take about 480 px with Alma, 570 reading a message
  // alone), so the band comes back there.
  const searchInBar = prefs.search === 'toolbar' && rootW >= SEARCH_BAR_MIN;
  const cancelSearch = () => { setQ(''); setSrc({ kind: 'unified', folder: 'inbox' }); };
  const commandBar = (
    <Toolbar style={{ gap: 2, paddingHorizontal: 8 }}>
      <SidebarToggle shown={paneShown} onClick={togglePane} />
      {reading1 ? <ToolbarButton icon={direction() === 'rtl' ? '›' : '‹'} iconSize={20} title={t('files.menu.back')} onClick={() => setOpened(false)} /> : null}
      {reading1 ? <ToolbarButton icon="↑" title={t('mail.layout.prev')} onClick={() => step(-1)} /> : null}
      {reading1 ? <ToolbarButton icon="↓" title={t('mail.layout.next')} onClick={() => step(1)} /> : null}
      <Button primary small icon="✎" label={t('mail.compose.newMessage')} onClick={() => compose()} style={{ marginHorizontal: 4 }} />
      <ToolbarButton icon={<Glyph kind="trash" size={16} color={th.text} />} label={wide ? t('mail.delete') : undefined} title={t('mail.delete')} disabled={!sel} final={deletesForGood()} onClick={() => act.remove()} />
      <ToolbarButton icon={<Glyph kind="archive" size={16} color={th.text} />} label={wide ? t('mail.archive') : undefined} title={t('mail.archive')} disabled={!sel} onClick={() => act.archive()} />
      {sel ? <MenuButton icon={<Glyph kind="folder" size={16} color={th.text} />} label={wide ? t('mail.moveTo') : undefined} title={t('mail.moveTo')} items={moveItems(sel)} />
        : <ToolbarButton icon={<Glyph kind="folder" size={16} color={th.text} />} label={wide ? t('mail.moveTo') : undefined} title={t('mail.moveTo')} disabled />}
      {sel ? <MenuButton icon="⚑" label={wide ? t('mail.flag') : undefined} title={t('mail.flag')} items={flagItems(sel)} />
        : <ToolbarButton icon="⚑" label={wide ? t('mail.flag') : undefined} title={t('mail.flag')} disabled />}
      <ToolbarButton icon={<RailGlyph kind="mail" size={16} color={th.text} />} label={wide ? t('mail.markUnreadShort') : undefined} title={t('mail.markUnread')} disabled={!sel} onClick={() => act.unread()} />
      <ToolbarButton icon="⟳" label={wide ? t('mail.sync') : undefined} title={t('mail.menu.sync')} onClick={act.sync} />
      <MenuButton icon="⋯" title={t('mail.more')} items={[
        { label: t('mail.reply'), disabled: !msg, onClick: act.reply },
        { label: t('mail.replyAll'), disabled: !msg, onClick: act.replyAll },
        { label: t('mail.forward'), disabled: !msg, onClick: act.forward }, '-',
        { label: sel?.pinned ? t('mail.unpin') : t('mail.pin'), disabled: !sel, onClick: () => act.pin() },
        { label: t('mail.labels.title'), disabled: !sel, onClick: () => setSheet({ menu: 'labels' }) },
        { label: t('mail.junk'), disabled: !sel, onClick: () => act.junk() }, '-',
        { label: t('mail.later.title'), onClick: () => setSheet('later') },
        { label: t('mail.attachments.title'), onClick: () => setSheet('attachments') },
        { label: t('mail.palette.title'), onClick: () => setSheet('palette') }, '-',
        { label: t('mail.settings.title'), onClick: () => openSettings() },
      ]} />
      <ToolbarSpacer />
      {searchInBar ? <SearchField value={q} onChange={onQ} onCancel={cancelSearch} placeholder={t('mail.search.placeholder')} width={wide ? 260 : 180} style={{ marginHorizontal: 4 }} /> : null}
      {alma ? <ToolbarButton icon="✦" label={wide ? t('mail.summarize') : undefined} title={t('mail.summarize')} onClick={() => setSheet('almaInbox')} /> : null}
      {alma ? <ToolbarButton icon="✦" label={wide ? t('mail.alma.panel') : undefined} title={t('mail.alma.panel')} onClick={() => setSheet('almaPanel')} /> : null}
      <ToolbarButton icon={<RailGlyph kind="panel" size={16} color={prefs.myDay ? th.accent : th.text} />} active={prefs.myDay} title={t('mail.myDay.title')}
        onClick={() => setMailPref('myDay', !prefs.myDay)} />
    </Toolbar>
  );

  const listTitle = src.kind === 'scheduled' ? t('mail.folder.scheduled') : src.kind === 'search' ? t('mail.search.results', { q: src.q }) : src.kind === 'unified'
    ? (src.label ? nameOf(bySlot(labelsSt, src.label)) || categoryName(src.label, cfg) : src.filter === 'unread' ? t('mail.unread') : src.filter === 'flagged' ? t('mail.flagged')
      : src.folder && src.folder !== 'inbox' ? t(`mail.folder.${src.folder}`) : t('mail.unifiedInbox'))
    : folderName(acctFolders(src.acct).find((f) => f.name === src.folder) || { display: src.folder || '' });
  const tabs = prefs.focused && focusApplies(src, specialOf);
  // the account's color on each row, when more than one account shows
  const inView = scope ? accounts.filter((a) => scope.includes(a.id)) : accounts;
  const colors = inView.length > 1 ? new Map(inView.map((a) => [a.id, accountColor(a)]).filter(([, c]) => c)) : null;
  // an empty list of a folder that is not read yet says so, not "No messages" (listmodel.js emptyKey)
  const emptyText = emptyKey(src, folders, { scope, statusOf: (id) => st.accounts[id]?.status });
  const listOpts = { scope, focused: prefs.focused, tab: prefs.tab, threaded: prefs.threaded, specialOf, focusYes: almaPrefs.focusYes, focusNo: almaPrefs.focusNo };

  const snoozeItems = (it) => {
    const p = snoozePresets(Date.now());
    const go = (ms) => snooze(it, ms).then(() => { if (it === sel) { setSel(null); setMsg(null); } setListRev((v) => v + 1); });
    return [
      { label: t('mail.snooze.later'), onClick: () => go(p.later) },
      { label: t('mail.snooze.tomorrow'), onClick: () => go(p.tomorrow) },
      { label: t('mail.snooze.weekend'), onClick: () => go(p.weekend) },
      { label: t('mail.snooze.nextWeek'), onClick: () => go(p.nextWeek) },
    ];
  };
  const quick = (st, it) => runQuickStep(st, it, { archive: (x) => act.archive(x) }).then(() => setListRev((v) => v + 1));
  // the command palette's list (Ctrl+K): the commands, the quick steps and every folder
  const paletteCommands = () => [
    { label: t('mail.compose.newMessage'), run: () => compose() },
    { label: t('mail.reply'), run: act.reply }, { label: t('mail.replyAll'), run: act.replyAll }, { label: t('mail.forward'), run: act.forward },
    { label: t('mail.archive'), run: () => act.archive() }, { label: t('mail.delete'), run: () => act.remove() },
    { label: t('mail.markUnread'), run: () => act.unread() }, { label: t('mail.junk'), run: () => act.junk() },
    { label: t('mail.menu.sync'), run: act.sync }, { label: t('mail.later.title'), run: () => setSheet('later') }, { label: t('mail.attachments.title'), run: () => setSheet('attachments') },
    ...(alma ? [{ label: t('mail.alma.panel'), run: () => setSheet('almaPanel') }] : []), { label: t('mail.settings.title'), run: () => openSettings() },
    ...(sel ? tools.steps.map((st) => ({ label: t('mail.palette.step', { name: st.name }), run: () => quick(st, sel) })) : []),
    ...(sel ? [{ label: t('mail.snooze.tomorrow'), run: () => snoozeItems(sel)[1].onClick() }, { label: isLater(tools, sel) ? t('mail.later.remove') : t('mail.later.add'), run: () => toggleLater(sel) }] : []),
    ...accounts.filter((a) => a.kind === 'mail').flatMap((a) => acctFolders(a.id).map((f) => ({ label: t('mail.palette.goTo', { folder: folderName(f), account: names.get(a.id) || a.email }), run: () => go({ kind: 'folder', acct: a.id, folder: f.name }) }))),
  ];

  // A message's actions (labelsmodel.js messageMenu: one list, in one order), drawn by the row's menu, the reading
  // pane's "⋯" and the row's quick buttons.
  const extraOf = (it) => ({ later: isLater(tools, it), vip: !!it.email && tools.vip.includes(String(it.email).toLowerCase()),
    snoozed: (tools.snoozed || []).some((x) => x.acct === it.acct && x.uid === it.uid) });
  const menuItems = (it, open = false) => {
    const ex = extraOf(it);
    const relabel = (slot, on) => { if (it === sel) setSel((x) => (x ? { ...x, labels: on ? [...(x.labels || []), slot] : (x.labels || []).filter((y) => y !== slot) } : x)); setListRev((v) => v + 1); };
    const refresh = (p) => Promise.resolve(p).then(() => setListRev((v) => v + 1));
    const made = {
      reply: { label: t('mail.reply'), onClick: act.reply }, replyAll: { label: t('mail.replyAll'), onClick: act.replyAll }, forward: { label: t('mail.forward'), onClick: act.forward },
      archive: { label: t('mail.archive'), onClick: () => act.archive(it) },
      move: { label: t('mail.moveTo'), submenu: moveItems(it) },
      // Focused / Other learns from these moves (alma.json; lord-maild applies them to the split)
      toFocused: { label: t('mail.alma.toFocused', { tab: t('mail.tab.focused') }), onClick: () => { teachFocused(it.email, true); setListRev((v) => v + 1); } },
      toOther: { label: t('mail.alma.toOther', { tab: t('mail.tab.other') }), onClick: () => { teachFocused(it.email, false); setListRev((v) => v + 1); } },
      flag: { label: t('mail.flag'), submenu: flagItems(it) },
      labels: { label: t('mail.labels.title'), submenu: labelMenuItems(it, labelsSt, { onChange: relabel, onAlma: () => setSheet({ almaLabel: [it === sel && msg ? { ...it, text: msg.text || '' } : it] }), onManage: () => openSettings('labels') }) },
      pin: { label: t('mail.pin'), onClick: () => act.pin(it) }, unpin: { label: t('mail.unpin'), onClick: () => act.pin(it) },
      snooze: { label: t('mail.snooze.title'), submenu: snoozeItems(it) },
      later: { label: t('mail.later.add'), onClick: () => toggleLater(it) }, laterRemove: { label: t('mail.later.remove'), onClick: () => toggleLater(it) },
      task: { label: t('mail.tasks.add'), onClick: () => toTask(it) },
      note: { label: t('mail.notes.add'), onClick: () => toNote(it, it === sel && msg ? msg.text || '' : it.preview || '') },
      markRead: { label: t('mail.msgmenu.markRead'), onClick: () => refresh(act.unread(it)) }, markUnread: { label: t('mail.msgmenu.markUnread'), onClick: () => refresh(act.unread(it)) },
      vipAdd: { label: t('mail.msgmenu.favAdd'), onClick: () => toggleVip(it.email) }, vipRemove: { label: t('mail.msgmenu.favRemove'), onClick: () => toggleVip(it.email) },
      steps: { label: t('mail.tools.steps'), submenu: tools.steps.map((st2) => ({ label: st2.name, onClick: () => quick(st2, it) })) },
      screenApprove: { label: t('mail.screen.approve'), onClick: () => refresh(screen(it, true)) },
      screenBlock: { label: t('mail.screen.block'), onClick: () => refresh(screen(it, false)) },
      junk: { label: t('mail.msgmenu.junk'), onClick: () => act.junk(it) },
      // the scam report of the reading pane's warning (safetymodel.js): kept on this computer, the message goes to Junk
      scam: { label: t('mail.msgmenu.scam'), onClick: () => onSafety.report({ acct: it.acct, folder: it.folder, uid: it.uid, subject: it.subject, date: it.date, from: [{ name: it.from || '', email: it.email || '' }] }) },
      delete: { label: t('mail.delete'), onClick: () => act.remove(it) },
    };
    return messageMenu(it, { open, tabs: tabs && it.email ? prefs.tab : '', vip: ex.vip, later: ex.later, steps: tools.steps.length > 0,
      screen: !!it.email && tools.folders?.[it.acct]?.screen === it.folder, junkFolder: specialOf(it.acct, it.folder) === 'junk' })
      .map((m) => (m === '-' ? '-' : { ...made[m.id], ...(m.danger ? { danger: true } : {}) })).filter((m) => m === '-' || m.label);
  };
  const rowMenu = (it, e) => {
    const [x0, y0] = rootRef.current ? lord.getLayout(rootRef.current.id) : [0, 0];
    setCtx({ x: (e?.x ?? x0) - x0, y: (e?.y ?? y0) - y0, items: menuItems(it, false) });
  };
  const onQuick = (kind, it) => (kind === 'flag' ? act.flag(it) : kind === 'pin' ? act.pin(it) : kind === 'archive' ? act.archive(it) : act.remove(it));

  const noAccounts = !accounts.length;
  const listCol = (style) => (
    <View style={style}>
      {prefs.reading === 'right' && !single ? <Hairline edge="end" /> : null}
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, paddingHorizontal: 12, height: 42 }}>
        {tabs ? (
          <Segmented small appearance="neutral" value={prefs.tab} onChange={(v) => setMailPref('tab', v)}
            options={[['focused', t('mail.tab.focused')], ['other', t('mail.tab.other')]]} />
        ) : null}
        {/* a title wider than what the tabs leave ends in "…": aligned to the end without it, it lost its first letters
            ("odas las bandejas de entrada", RC1-03) */}
        <Text style={{ flex: 1, minWidth: 0, fontSize: tabs ? 12 : 15, fontWeight: tabs ? 500 : 600, color: tabs ? th.textDim : th.text, whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis', textAlign: tabs ? 'end' : 'start' }}>{listTitle}</Text>
      </View>
      <View style={{ height: 1, backgroundColor: th.separator }} />
      {/* a change the server didn't make: said here, over the list it was put back in (click to dismiss) */}
      {notice ? (
        <View accessibilityRole="alert" onClick={() => setNotice('')} style={{ marginHorizontal: 8, marginTop: 6, paddingVertical: 6, paddingHorizontal: 10, borderRadius: 8, backgroundColor: '#ff9f0a33' }}>
          <Text style={{ fontSize: 12, color: th.text, textAlign: 'start' }}>{notice}</Text>
        </View>
      ) : null}
      {!mailAvailable() ? <Text style={{ margin: 16, fontSize: 13, color: th.textDim }}>{t('mail.unavailable')}</Text>
        : noAccounts ? (
          <View style={{ margin: 18, gap: 10 }}>
            <Text style={{ fontSize: 13, color: th.textDim }}>{t('mail.noAccounts')}</Text>
            <Button primary label={t('mail.addAccount')} onClick={() => setSheet('setup')} />
          </View>
        ) : src.kind === 'scheduled' ? <ScheduledList outbox={outbox} />
          : gridOn ? <MessageGrid src={src} opts={listOpts} rev={listRev} selected={selKey} api={listApi} colors={colors} prefs={prefs} width={L.bodyW} labels={labelsSt} extraOf={extraOf} empty={emptyText}
            onSelect={(it) => { setOpened(true); return openItem(it); }} onMenu={rowMenu} />
          : <MessageList src={src} opts={listOpts} rev={listRev} selected={selKey} api={listApi} colors={colors} prefs={prefs} labels={labelsSt} extraOf={extraOf} onQuick={onQuick} empty={emptyText}
            onSelect={(it) => { setOpened(true); return openItem(it); }} onMenu={rowMenu} />}
    </View>
  );
  const readingPane = (style) => (
    <View ref={readingRef} style={style}>
      {prefs.reading === 'bottom' && !single ? <Hairline edge="top" /> : null}
      {msg ? (
        <ScrollView key={`${msg.acct}|${msg.folder}|${msg.uid}`} style={{ flex: 1 }}>
          <View style={{ paddingHorizontal: 20, paddingTop: 16, paddingBottom: 24, gap: 12 }}>
            <View style={{ flexDirection: 'row', alignItems: 'flex-start', gap: 8 }}>
              <Text style={{ flex: 1, fontSize: 20, fontWeight: 600, color: th.text, lineHeight: 26, direction: textDirection(msg.subject || '') }}>{msg.subject || t('mail.noSubject')}</Text>
              <ToolbarButton small icon="↩" title={t('mail.reply')} onClick={act.reply} />
              <ToolbarButton small icon="⇇" title={t('mail.replyAll')} onClick={act.replyAll} />
              <ToolbarButton small icon="↪" title={t('mail.forward')} onClick={act.forward} />
              {sel ? <MenuButton small icon="⋯" title={t('mail.msgmenu.more')} items={menuItems(sel, true)} /> : null}
            </View>
            {(sel?.labels || []).length ? (
              <View style={{ flexDirection: 'row', gap: 6 }}>
                {rowMarks(sel, labelsSt).chips.map((c) => <LabelChip key={c.slot} chip={c} />)}
              </View>
            ) : null}
            {thread.length > 1 ? thread.filter((x) => !(x.folder === msg.folder && x.uid === msg.uid)).map((x) => (
              <ThreadItem key={`${x.folder}|${x.uid}`} it={x} expanded={expanded[`${x.folder}|${x.uid}`]} onToggle={() => setExpanded((e) => ({ ...e, [`${x.folder}|${x.uid}`]: !e[`${x.folder}|${x.uid}`] }))}
                width={readW - 40} onLink={onLink} cfg={cfg} onTrustSender={trustSender} onSafety={onSafety} />
            )) : null}
            <MessageView msg={msg} width={readW - 40} onLink={onLink} cfg={cfg} onTrustSender={trustSender} onSafety={onSafety} onReplace={setMsg}
              thread={thread.length > 1 ? thread.map((x) => (x.folder === msg.folder && x.uid === msg.uid ? msg : x)) : null} onReply={act.almaReply} />
          </View>
        </ScrollView>
      ) : (
        <View style={{ flex: 1, alignItems: 'center', justifyContent: 'center', gap: 8, padding: 24 }}>
          <Text style={{ fontSize: 40, color: th.textDim, opacity: 0.6 }}>✉</Text>
          <Text style={{ fontSize: 13, color: th.textDim, textAlign: 'center' }}>{loadErr || t('mail.noSelection')}</Text>
        </View>
      )}
    </View>
  );

  let body;
  if (single) body = reading1 ? readingPane({ flex: 1, minWidth: 0 }) : listCol({ flex: 1, minWidth: 0 });
  else if (prefs.reading === 'bottom') {
    body = (
      <View style={{ flex: 1, minWidth: 0 }}>
        {listCol({ flex: 1, minHeight: 120 })}
        {readingPane({ height: Math.max(180, Math.round((rootH - 90) * 0.55)) })}
      </View>
    );
  } else {
    body = (
      <View style={{ flex: 1, flexDirection: 'row', minWidth: 0 }}>
        {listCol({ width: listW })}
        {/* the handle between the list and the message: on the message's start edge (the list's scroll bar is on its end) */}
        <View style={{ flex: 1, minWidth: 0, flexDirection: 'row' }}>
          {readingPane({ flex: 1, minWidth: 0 })}
          <Splitter at="start" width={listW} bounds={L.listB} label={t('mail.layout.resizeList')} onCommit={(w) => setMailSize('listW', L.cls, w)} />
        </View>
      </View>
    );
  }

  const views = { calendar: CalendarApp, contacts: ContactsApp, tasks: RemindersApp };
  const View2 = views[rail];
  return (
    <View ref={rootRef} style={{ flex: 1, backgroundColor: th.windowBg }}>
      {searchInBar ? null : <TitleBand color={band} q={q} onQ={onQ} onCancel={cancelSearch} />}
      {rail === 'mail' ? commandBar : null}
      {rail === 'mail' ? <RecoveredDrafts /> : null}
      <View style={{ flex: 1, flexDirection: 'row' }}>
        {/* the Mail icon again, in Mail: the folder pane hides and comes back */}
        <Rail rail={rail} onRail={(k) => (k === 'mail' && rail === 'mail' ? togglePane() : setRail(k))} more={railMore} />
        {View2 || side.narrow || L.sideHidden ? null : (
          <View style={{ width: sideW, flexDirection: 'row' }}>
            {pane}
            <Splitter width={sideW} bounds={L.sideB} label={t('mail.layout.resizePane')} onCommit={(w) => setMailSize('sideW', L.cls, w)} />
          </View>
        )}
        {View2 ? <View style={{ flex: 1, minWidth: 0 }}><View2 /></View> : body}
        {rail === 'mail' && prefs.myDay && rootW >= MYDAY_AT ? <MyDay onOpen={setRail} /> : null}
      </View>
      {rail === 'mail' && side.narrow && side.shown ? <SidebarOverlay width={sideW} top={80} onClose={side.close}>{pane}</SidebarOverlay> : null}
      <SplitGhost rootX={rootRef.current ? lord.getLayout(rootRef.current.id)[0] : 0} top={40} />
      {ctx ? <ContextMenu x={ctx.x} y={ctx.y} items={ctx.items} onClose={() => setCtx(null)} bounds={{ w: rootW, h: rootH }} /> : null}
      {sheet === 'setup' && <AccountSetup onClose={() => { setSheet(null); setCfg(mailConfig.get()); loadFolders(); }} />}
      {sheet && sheet.setup === 'dav' && <AccountSetup kind="dav" preset={sheet.preset} onClose={() => { setSheet(null); setCfg(mailConfig.get()); loadFolders(); }} />}
      {(sheet === 'accounts' || (sheet && typeof sheet.accounts === 'string')) && (
        <AccountsPanel key={sheet.accounts ? `${sheet.accounts}|${sheet.confirm}` : 'all'} initial={sheet.accounts || null} confirm={!!sheet.confirm}
          onClose={() => { setSheet(null); setCfg(mailConfig.get()); loadFolders(); }} onAdd={() => setSheet('setup')} onPassword={(id) => setSheet({ password: id })} onSignIn={(id) => setSheet({ signin: id })} />
      )}
      {typeof sheet === 'object' && sheet?.cert && <CertDialog cert={sheet.cert} onClose={() => setSheet(null)} />}
      {!sheet && st.certs[0] && <CertDialog cert={st.certs[0]} onClose={() => mailStatus.set((s) => ({ ...s, certs: s.certs.slice(1) }))} />}
      {typeof sheet === 'object' && sheet?.password && <PasswordPrompt acct={sheet.password} onClose={() => setSheet(null)} />}
      {typeof sheet === 'object' && sheet?.signin && <SignInAgain acct={sheet.signin} onClose={() => setSheet(null)} />}
      {typeof sheet === 'object' && sheet?.link && <LinkSheet link={sheet.link} onClose={() => setSheet(null)} />}
      {sheet === 'almaInbox' && <InboxSummarySheet scope={scope} onClose={() => setSheet(null)} />}
      {sheet === 'palette' && <Sheet width={560}><Palette commands={paletteCommands()} onClose={() => setSheet(null)} /></Sheet>}
      {sheet === 'attachments' && <Sheet width={600}><AttachmentsSheet onClose={() => setSheet(null)} onOpen={(x) => openItem(x)} /></Sheet>}
      {sheet === 'later' && <Sheet width={520}><LaterList onClose={() => setSheet(null)} onOpen={(x) => openItem({ ...x, email: '' })} /></Sheet>}
      {sheet === 'almaPanel' && (
        <AlmaPanel scope={scope} specialName={specialName} onClose={() => setSheet(null)} onDone={() => setListRev((v) => v + 1)}
          folderNamed={(acct, name) => { const n = String(name || '').toLowerCase(); const f = acctFolders(acct).find((x) => x.name.toLowerCase() === n || String(x.display || '').toLowerCase() === n || folderName(x).toLowerCase() === n); return f?.name || ''; }}
          onOpen={(it) => { setSheet(null); openItem(it); }} />
      )}
      {typeof sheet === 'object' && sheet?.menu === 'labels' && sel && (
        <Sheet width={300}>
          <Text style={{ fontSize: 14, fontWeight: 700, color: th.text }}>{t('mail.labels.title')}</Text>
          {labelMenuItems(sel, labelsSt, { onChange: (slot, on) => { setSel((x) => (x ? { ...x, labels: on ? [...(x.labels || []), slot] : (x.labels || []).filter((y) => y !== slot) } : x)); setListRev((v) => v + 1); } }).filter((m) => m !== '-').map((m) => (
            <View key={m.label} onClick={m.onClick} accessibilityRole="checkbox" accessibilityLabel={m.label} accessibilityState={{ checked: !!m.checked }} style={{ flexDirection: 'row', alignItems: 'center', gap: 8, padding: 6, borderRadius: 6 }}>
              <View style={{ width: 12, height: 12, borderRadius: 6, backgroundColor: m.dot }} />
              <Text style={{ flex: 1, fontSize: 13, color: th.text, textAlign: 'start' }}>{m.label}</Text>
              {m.checked ? <Text style={{ color: th.accent }}>✓</Text> : null}
            </View>
          ))}
          <View style={{ flexDirection: 'row', justifyContent: 'flex-end' }}><Button label={t('mail.close')} onClick={() => setSheet(null)} /></View>
        </Sheet>
      )}
      {typeof sheet === 'object' && sheet?.almaLabel && (
        <LabelAlmaSheet items={sheet.almaLabel} onClose={() => setSheet(null)} onDone={() => setListRev((v) => v + 1)} />
      )}
    </View>
  );
}
