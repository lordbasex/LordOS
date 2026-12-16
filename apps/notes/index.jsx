// Notes — advanced sticky notes: markdown with reading view and outline, images, attachments, emojis and
// notes that live on the desktop as widgets (they move, resize and come back on
// login). Everything is saved automatically in ~/Notes/<note>/nota.md (see store.js and docs/NOTES.md).
import {
  View, Text, useTheme, useLocale, useAppWindow, useStore, useKeyboard, Button, TextInput, ScrollView, ThemeProvider, Segmented, speechItems, registerSelection, ContextMenu,
  Toolbar, ToolbarButton, ToolbarSpacer, MenuButton, SearchField, EmptyState, textDirection,
  Markdown, markdownHeadings, toggleTask, useUnsavedWork, wm, fs, formatBytes, addListener, screen, t, print, FilePicker as SysFilePicker, useFilesDrop, FilesDropHint, registerWidgetKind,
  useSidebar, SidebarToggle, SidebarOverlay, Layer, openFileWithApps, screenDisplays, displayFor, workAreaOf, SkinRegion, useSkinned, pickCommand, pickItem,
  editorMenuRows, WritingPanel,
} from '@lordos/sdk';
import { notesModels } from './skinmodel.js';
import { useEffect, useRef, useState } from 'react';
import { NoteEditor } from './NoteEditor.jsx';
import { editKey, editItems, formatItems, contextItems, fromReading } from './editmenu.js';
import { CATEGORIES, EMOJIS, emojiFor, searchEmoji } from './emoji.js';
import {
  notesStore, loadNotes, updateNote, editBody, commitLive, createNote, duplicateNote, deleteNote, flushAll, notesUnsaved, attachFile, pasteClipboardImage,
  absFolder, COLORS, setupWidgets, attachmentPath, noteImageSrc, rescanNotes, importFile, importable, showNoteAt, toggleDesktop,
} from './store.js';
import { pickList } from './notesmodel.js';
import { startHandsEvents, sayList, sayOpened, sayImport } from './handsevents.js';
import { linkTarget, textual, imageKind } from './links.js';

// ---- sticky-note colors (light in both modes, with dark text) ----

const PAPER = {
  yellow: ['#fff6a8', '#fde68a'], pink: ['#ffd9e8', '#ffc2db'], green: ['#d9f6cc', '#c1edab'],
  blue: ['#d6ecff', '#bcdfff'], purple: ['#e9ddff', '#d9c6ff'], gray: ['#eeeeee', '#dedede'],
};
// a done checklist circle: the note colour's deep tint, a white ✓ readable on it, the circle clear on the paper
const TINT = { yellow: '#b07c00', pink: '#c2386f', green: '#2f8a34', blue: '#2a6fc9', purple: '#7048c8', gray: '#5f5f5f' };
const ink = {
  text: '#2a2a2a', dim: '#6b6b6b', heading: '#151515', code: '#5b3fa0', accent: '#0a5fd0',
  selection: 'rgba(10,95,208,0.22)', caret: '#0a5fd0', popupBg: '#ffffff', popupText: '#222', border: 'rgba(0,0,0,0.15)',
};
// SDK tokens for drawing markdown on light paper
const paperTokens = (th) => ({ ...th, mode: 'light', text: ink.text, textDim: ink.dim, accent: ink.accent, separator: 'rgba(0,0,0,0.14)',
  hover: 'rgba(0,0,0,0.06)', control: 'rgba(0,0,0,0.08)', inputBg: 'rgba(255,255,255,0.7)' });

const noteBy = (slug) => notesStore.get().list.find((n) => n.slug === slug);

// ---- icon ----

export function Icon({ size: s }) {
  return (
    <View style={{ width: s, height: s, borderRadius: s * 0.225, background: 'linear-gradient(160deg, #ffe066, #f7b733)',
      boxShadow: `0 ${s * 0.04}px ${s * 0.12}px rgba(0,0,0,0.35)`, overflow: 'hidden' }}>
      {/* sheet with a folded corner and ruled lines */}
      <View style={{ position: 'absolute', left: s * 0.2, top: s * 0.18, width: s * 0.6, height: s * 0.64, borderRadius: s * 0.05,
        backgroundColor: '#fffbe0', boxShadow: `0 ${s * 0.02}px ${s * 0.05}px rgba(0,0,0,0.25)` }} />
      {[0, 1, 2, 3].map((i) => (
        <View key={i} style={{ position: 'absolute', left: s * 0.28, top: s * (0.32 + i * 0.11), width: s * (i === 3 ? 0.26 : 0.44), height: Math.max(1, s * 0.035),
          borderRadius: s * 0.02, backgroundColor: i === 0 ? '#e0a800' : '#c9b98a' }} />
      ))}
      <View style={{ position: 'absolute', left: s * 0.66, top: s * 0.68, width: s * 0.14, height: s * 0.14, backgroundColor: '#f3d77a',
        borderRadius: s * 0.03 }} />
    </View>
  );
}

// ---- emoji picker ----

function EmojiPicker({ onPick, onClose, x = 0, y = 0 }) {
  const th = useTheme();
  const { t: tr } = useLocale();
  const [q, setQ] = useState('');
  const [cat, setCat] = useState('caras');
  const list = (q ? searchEmoji(q) : EMOJIS.filter((e) => e.cat === cat)).slice(0, 96);
  return (
    <View onMouseDown={(e) => e.stopPropagation?.()} style={{ position: 'absolute', left: x, top: y, width: 308, padding: 10, gap: 8, borderRadius: 12,
      backgroundColor: th.windowBg, border: `1px solid ${th.separator}`, boxShadow: '0 12px 30px rgba(0,0,0,0.35)' }}>
      <TextInput value={q} onChange={setQ} placeholder={tr('notes.emoji.search')} autoFocus onCancel={onClose}
        onSubmit={() => list[0] && onPick(list[0].ch)} />
      {!q && (
        <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 3 }}>
          {CATEGORIES.map((c) => (
            <View key={c} onClick={() => setCat(c)} style={{ paddingHorizontal: 6, paddingVertical: 2, borderRadius: 5, backgroundColor: c === cat ? th.accent : th.control }}>
              <Text style={{ fontSize: 10, color: c === cat ? '#fff' : th.text }}>{tr(`notes.emoji.cat.${c}`)}</Text>
            </View>
          ))}
        </View>
      )}
      <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 2 }}>
        {list.map((e) => (
          <View key={e.ch + e.name} onClick={() => onPick(e.ch)} style={{ width: 32, height: 30, alignItems: 'center', justifyContent: 'center', borderRadius: 6 }}>
            <Text style={{ fontSize: 18 }}>{e.ch}</Text>
          </View>
        ))}
      </View>
      <Button label={tr('notes.close')} onClick={onClose} style={{ alignSelf: 'flex-end' }} />
    </View>
  );
}

// ---- pick a file (attach, insert image): the system file dialog (sdk/filepicker.jsx), drawn like Files ----

// every image Photos opens: PNG and JPEG are drawn in the note, the others (WebP, HEIC, AVIF…) are attachments
const IMAGE_FILE = { test: (name) => !!imageKind(name) };
function FilePicker({ onPick, onClose, images }) {
  const { t: tr } = useLocale();
  return (
    <View onMouseDown={(e) => e.stopPropagation?.()} style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, backgroundColor: 'rgba(0,0,0,0.2)' }}>
      <SysFilePicker title={tr(images ? 'notes.image' : 'notes.attach')} filter={images ? IMAGE_FILE : null}
        onClose={onClose} onPick={(p) => onPick(Array.isArray(p) ? p[0] : p)} />
    </View>
  );
}

// ---- open a note's links and attachments ----

// GitHub #238: an attachment opens by itself, never Files on the note's folder (which showed nota.md and every other
// attachment). A text file opens in Text Editor alone; anything else with its default app (Photos shows only that
// picture). A link is untrusted text (links.js): only the note's own files, by plain name; an address on the network,
// another scheme or a path elsewhere opens nothing.
function openLink(slug, url) {
  const target = linkTarget(url);
  if (target.kind === 'mail') { wm.open('mail', { args: { acct: target.acct, folder: target.folder, uid: target.uid, nonce: Date.now() } }); return true; }
  if (target.kind !== 'file') return false;              // web addresses are shown (there is no browser from Notes)
  const a = attachmentPath(slug, url);
  if (!a) return false;
  if (textual(a.name)) { wm.open('editor', { new: true, args: { path: a.path, nonce: Date.now() } }); return true; }
  return openFileWithApps(a.path, a.name, { reveal: false, single: true, untrusted: true }) !== false;
}

// ---- note body: reading (with outline) or editing ----

function NoteBody({ note, mode, onMode, editorApi, compact, showToc, size = 14, onCommand, hold }) {
  const th = useTheme();
  const scroll = useRef(null);
  const heads = useRef(new Map());
  const [w, setW] = useState(300);
  const box = useRef(null);
  useEffect(() => {
    const id = setInterval(() => { if (box.current) { const nw = lord.getLayout(box.current.id)[2]; if (nw > 1 && Math.abs(nw - w) > 1) setW(nw); } }, 400);
    return () => clearInterval(id);
  });
  // the body's size as it is shown now (the reading view): the editor's first frame wraps at it, not at a guess
  const size0 = useRef(null);
  if (box.current) {
    const [, , bw, bh] = lord.getLayout(box.current.id);
    if (bw > 1 && bh > 1) size0.current = { w: bw, h: bh };
  }
  // right click while editing: Cut, Copy, Paste, Select All and Speech (for the selection or the whole note)
  const [ctx, setCtx] = useState(null);
  const [job, setJob] = useState(null);             // ✨ AI's panel on the selection (sdk/writing.jsx)
  // the open menu takes the keyboard for a while: that is not leaving the desktop note's editor
  const menuOpen = useRef(false);
  menuOpen.current = !!ctx;
  const speechText = () => editorApi.current?.selection?.() || note.body || '';
  // leaving the editor (Read, another note, the window closing): what was typed goes into the note at once
  const slug = note.slug;
  useEffect(() => (mode === 'edit' ? () => commitLive(slug) : undefined), [mode, slug]);
  if (mode === 'edit') {
    return (
      <View ref={box} style={{ flex: 1 }}>
        <NoteEditor value={note.body} onChange={(body) => editBody(note.slug, body)} size={size} colors={ink} autoFocus initialSize={size0.current} label={t('notes.textArea')}
          apiRef={editorApi} emojiSearch={searchEmoji} padding={compact ? 8 : 14}
          onPasteImage={() => pasteClipboardImage(note.slug)} onEscape={() => onMode('read')} onBlur={compact ? () => { if (!menuOpen.current && !hold?.current) onMode('read'); } : undefined}
          onCommand={(b) => { if (b === 'e') onMode('read'); else onCommand?.(b); }}
          onContextMenu={(e) => {
            const ed = editorApi.current;
            const base = contextItems(t, { selected: !!ed?.selection?.(), empty: !note.body }, (a) => ed?.send?.(editKey(a)),
              speechItems(speechText).filter((x) => x !== '-'));
            // spelling first, ✨ AI with a selection (sdk/editorextras.jsx); the model's text comes back only on Replace
            const at = box.current ? e.local(box.current) : e;
            const range = ed?.selRange?.() || [0, 0], selected = ed?.selection?.() || '';
            const items = editorMenuRows({ base, hit: ed?.spellHit?.(e), selected, onReplaceWord: (a, b, w) => ed?.replaceRange?.(a, b, w),
              openWriting: (o) => setJob({ ...o, text: selected, range, at }), refresh: (rows) => setCtx((c) => (c && c.at === at ? { ...c, items: rows } : c)) });
            setCtx({ ...at, at, items });
          }} />
        {ctx && <ContextMenu x={ctx.x} y={ctx.y} items={ctx.items} onClose={() => setCtx(null)} bounds={{ w, h: box.current ? lord.getLayout(box.current.id)[3] : 600 }} />}
        {job && <WritingPanel anchor={box} at={job.at} job={job} bounds={{ w, h: box.current ? lord.getLayout(box.current.id)[3] : 600 }} onClose={() => setJob(null)}
          onReplace={(txt) => { const ed = editorApi.current; if (!ed || ed.textNow().slice(job.range[0], job.range[1]) !== job.text) return false; ed.replaceRange(job.range[0], job.range[1], txt); return true; }} />}
      </View>
    );
  }
  const toc = markdownHeadings(note.body);
  const jump = (id) => {
    const n = heads.current.get(id), sc = scroll.current;
    if (!n || !sc?.inner?.current) return;
    sc.scrollTo(lord.getLayout(n.id)[1] - lord.getLayout(sc.inner.current.id)[1] - 4);
  };
  return (
    // the note's own direction (an Arabic note reads right to left even in a Spanish interface)
    <View ref={box} style={{ flex: 1, flexDirection: 'row', direction: textDirection(note.body) }}>
      {showToc && toc.length > 1 && (
        <View style={{ width: 180, paddingTop: 20, paddingHorizontal: 16, gap: 2 }}>
          <View style={{ position: 'absolute', right: 0, top: 16, bottom: 16, width: 1, backgroundColor: th.separator }} />
          <Text style={{ fontSize: 11, fontWeight: 600, color: th.textDim, marginBottom: 6 }}>{t('notes.toc')}</Text>
          {toc.map((h) => (
            <View key={h.id} onClick={() => jump(h.id)} style={{ paddingVertical: 4, paddingLeft: (h.level - 1) * 10 }}>
              <Text style={{ fontSize: 12, color: h.level === 1 ? th.text : th.textDim, fontWeight: h.level === 1 ? 600 : 400, whiteSpace: 'nowrap', overflow: 'hidden' }}>{h.text}</Text>
            </View>
          ))}
        </View>
      )}
      <ScrollView scrollRef={scroll} style={{ flex: 1 }}>
        <View onDoubleClick={() => onMode('edit')} style={{ paddingVertical: compact ? 10 : 20, paddingHorizontal: compact ? 10 : 28, minHeight: 60 }}>
          {note.body.trim() ? (
            // breaks: a line break typed in the editor is a line break here too (GitHub #169)
            <Markdown source={note.body} breaks base={absFolder(note.slug)} resolveImage={(u) => noteImageSrc(note.slug, u)} width={Math.max(80, w - (showToc && toc.length > 1 ? 180 : 0) - (compact ? 20 : 56))} size={size}
              taskStyle="round" taskTint={TINT[note.color] || TINT.yellow}
              emoji={emojiFor} onLink={(u) => openLink(note.slug, u)} onHeadingRef={(id, n) => { if (n) heads.current.set(id, n); }}
              onToggleTask={(line) => updateNote(note.slug, { body: toggleTask(note.body, line) })} />
          ) : <Text style={{ fontSize: 13, color: th.textDim }}>{t('notes.empty')}</Text>}
        </View>
      </ScrollView>
    </View>
  );
}

// the checklist button's drawing: a ring with a tick, like a done item
function ChecklistGlyph({ color }) {
  return (
    <View style={{ width: 18, height: 18, borderRadius: 9, border: `1.5px solid ${color}`, alignItems: 'center', justifyContent: 'center' }}>
      <Text style={{ fontSize: 11, fontWeight: 700, color }}>✓</Text>
    </View>
  );
}

// ---- note on the desktop ----

// label: the colour's name, for a screen reader and Hands (QA ws226, F8: six 14 px controls with no name in the toolbar)
function Dot({ color, selected, onClick, size = 12, label }) {
  return <View onClick={onClick} accessibilityRole="radio" accessibilityLabel={label} accessibilityState={{ checked: !!selected }} style={{ width: size, height: size, borderRadius: size / 2, backgroundColor: PAPER[color][0], border: `1.5px solid ${selected ? '#333' : 'rgba(0,0,0,0.25)'}` }} />;
}

function HeadBtn({ label, onClick, title }) {
  const [hov, setHov] = useState(false);
  return (
    <View onClick={(e) => { e.stopPropagation?.(); onClick(); }} onMouseEnter={() => setHov(true)} onMouseLeave={() => setHov(false)}
      style={{ minWidth: 20, height: 20, paddingHorizontal: 3, borderRadius: 5, alignItems: 'center', justifyContent: 'center', backgroundColor: hov ? 'rgba(0,0,0,0.1)' : 'transparent' }}>
      <Text style={{ fontSize: 12, color: '#3a3a3a' }}>{label || title}</Text>
    </View>
  );
}

function NoteCard({ widget }) {
  const th = useTheme();
  const note = useStore(notesStore, (s) => s.list.find((n) => n.slug === widget.id));
  const [hover, setHover] = useState(false);
  const [mode, setMode] = useState('read');
  const [live, setLive] = useState(null);           // { x, y, w, h } while dragging
  const [emoji, setEmoji] = useState(false);
  const drag = useRef(null);
  const api = useRef(null);
  // while the emoji picker is open its search field has the keyboard: that is not leaving the note's editor
  const holdEdit = useRef(false);
  holdEdit.current = emoji;
  useEffect(() => {
    const offMove = addListener('pointermove', (e) => {
      const d = drag.current;
      if (!d) return;
      const dx = e.x - d.mx, dy = e.y - d.my;
      if (d.kind === 'move') setLive({ x: Math.max(0, Math.min(screen.width - 60, d.x + dx)), y: Math.max(24, Math.min(screen.height - 40, d.y + dy)), w: d.w, h: d.h });
      else setLive({ x: d.x, y: d.y, w: Math.max(160, d.w + dx), h: Math.max(110, d.h + dy) });
    });
    const offUp = addListener('pointerup', () => {
      const d = drag.current;
      drag.current = null;
      setLive((l) => { if (d && l) updateNote(widget.id, { x: Math.round(l.x), y: Math.round(l.y), w: Math.round(l.w), h: Math.round(l.h) }, { touch: false }); return null; });
    });
    return () => { offMove(); offUp(); };
  }, [widget.id]);
  if (!note) return null;
  const g = live || widget;
  const [bg, head] = PAPER[note.color] || PAPER.yellow;
  const start = (kind) => (e) => { drag.current = { kind, mx: e.x, my: e.y, x: g.x, y: g.y, w: g.w, h: g.h }; };
  const showHead = hover || mode === 'edit' || emoji;
  return (
    <ThemeProvider tokens={paperTokens(th)}>
      <View onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
        style={{ position: 'absolute', left: g.x, top: g.y, width: g.w, height: g.h, borderRadius: 4, backgroundColor: bg,
          boxShadow: '0 6px 18px rgba(0,0,0,0.28)', overflow: 'hidden' }}>
        <View onMouseDown={start('move')} style={{ height: 26, flexDirection: 'row', alignItems: 'center', gap: 4, paddingHorizontal: 6,
          backgroundColor: showHead ? head : bg }}>
          {showHead ? (
            <>
              {COLORS.map((c) => <Dot key={c} color={c} size={11} label={t(`notes.color.${c}`)} selected={c === note.color} onClick={() => updateNote(note.slug, { color: c }, { touch: false })} />)}
              <View style={{ flex: 1 }} />
              <HeadBtn label={mode === 'edit' ? '👁' : '✎'} onClick={() => setMode(mode === 'edit' ? 'read' : 'edit')} />
              <HeadBtn label="😀" onClick={() => { setMode('edit'); setEmoji(!emoji); }} />
              <HeadBtn label={note.pinned ? '📌' : '📍'} onClick={() => updateNote(note.slug, { pinned: !note.pinned }, { touch: false })} />
              <HeadBtn label="⤢" onClick={() => wm.open('notes', { args: { slug: note.slug } })} />
              <HeadBtn label="✕" onClick={() => { flushAll(); updateNote(note.slug, { desktop: false }, { touch: false }); }} />
            </>
          ) : <Text style={{ flex: 1, fontSize: 11, fontWeight: 600, color: '#5a5a5a', whiteSpace: 'nowrap', overflow: 'hidden' }}>{note.title || ' '}</Text>}
        </View>
        <NoteBody note={note} mode={mode} onMode={setMode} editorApi={api} compact size={13} hold={holdEdit} />
        <View onMouseDown={start('size')} style={{ position: 'absolute', right: 0, bottom: 0, width: 16, height: 16 }}>
          <Text style={{ fontSize: 10, color: 'rgba(0,0,0,0.35)', marginLeft: 4 }}>◢</Text>
        </View>
      </View>
      {/* the picker (308 px) is wider than a small note and was cut by it, in the paper's colours (GitHub #238): it
          goes in the popover layer, on the screen beside the note, in the desktop's own colours */}
      {emoji && (
        <Layer name="popover">
          <ThemeProvider tokens={th}>
            <EmojiPicker x={Math.max(0, Math.min(screen.width - 316, g.x + g.w - 308))} y={g.y + 28 + 380 > screen.height ? Math.max(0, g.y - 380) : g.y + 28}
              onClose={() => { setEmoji(false); api.current?.focus?.(); }} onPick={(ch) => { api.current?.insert(ch); setEmoji(false); api.current?.focus?.(); }} />
          </ThemeProvider>
        </Layer>
      )}
    </ThemeProvider>
  );
}
setupWidgets(NoteCard);

// ---- the widget catalog's sticky note: a new note, or one already made ----

const fmtDate = (iso, formatDate) => { try { return formatDate(new Date(iso), 'short'); } catch (e) { return ''; } };

function ChooserRow({ t, on, onClick, onHover, children }) {
  return (
    <View onClick={onClick} onMouseEnter={onHover} style={{ flexDirection: 'row', alignItems: 'center', gap: 12, minHeight: 46, paddingHorizontal: 12, paddingVertical: 6,
      borderRadius: 12, backgroundColor: on ? t.hover : 'transparent', border: `1px solid ${on ? t.accent : 'transparent'}` }}>{children}</View>
  );
}

// Shown in the catalog after the sticky note's card (sdk/widgetpicker.jsx Chooser): "New note" first, then every note
// (searchable, most recently updated first, those already on the desktop marked). The folder is read again first, so a
// note made outside the app is there. A note picked goes on the desktop where the widget is being added (x, y).
function NoteChooser({ t, x, y, area, done }) {
  const { t: tr, formatDate } = useLocale();
  const list = useStore(notesStore, (s) => s.list);
  const [q, setQ] = useState('');
  const [hi, setHi] = useState(0);
  useEffect(() => { try { rescanNotes(); } catch (e) { console.log(`notes: ${e.message}`); } }, []);
  const rows = pickList(list, q);
  const pickNew = () => { createNote({ desktop: true, x, y }); done(); };
  const pick = (slug) => { showNoteAt(slug, x, y, area); done(); };
  const choose = (i) => { if (i <= 0) pickNew(); else if (rows[i - 1]) pick(rows[i - 1].slug); };
  const onKey = (e) => {
    const step = { ArrowDown: 1, ArrowUp: -1 }[e.key];
    if (step) { setHi((h) => Math.max(0, Math.min(rows.length, h + step))); e.preventDefault?.(); return; }
    if (e.key === 'Enter') choose(hi);
  };
  return (
    <View style={{ flex: 1, padding: 18, gap: 12 }}>
      <Text style={{ fontSize: 13, color: t.textDim, textAlign: 'start' }}>{tr('notes.pick.hint')}</Text>
      <SearchField value={q} onChange={(v) => { setQ(v); setHi(v ? 1 : 0); }} onKeyDown={onKey} autoFocus placeholder={tr('notes.search')} style={{ height: 36 }} />
      <ScrollView style={{ flex: 1 }} contentStyle={{ gap: 2 }}>
        <ChooserRow t={t} on={hi === 0} onClick={pickNew} onHover={() => setHi(0)}>
          <View style={{ width: 28, height: 28, borderRadius: 6, alignItems: 'center', justifyContent: 'center', backgroundColor: t.accent }}>
            <Text style={{ fontSize: 18, fontWeight: 700, color: t.onAccent || '#ffffff' }}>+</Text>
          </View>
          <Text style={{ flex: 1, fontSize: 14, fontWeight: 600, color: t.text, textAlign: 'start' }}>{tr('notes.new')}</Text>
        </ChooserRow>
        {rows.map((n, i) => (
          <ChooserRow key={n.slug} t={t} on={hi === i + 1} onClick={() => pick(n.slug)} onHover={() => setHi(i + 1)}>
            <View style={{ width: 28, height: 28, borderRadius: 4, backgroundColor: (PAPER[n.color] || PAPER.yellow)[0], border: '1px solid rgba(0,0,0,0.18)' }} />
            <View style={{ flex: 1, gap: 2 }}>
              <Text style={{ fontSize: 13, fontWeight: 600, color: t.text, textAlign: 'start', whiteSpace: 'nowrap', overflow: 'hidden' }}>{n.title || tr('notes.untitled')}</Text>
              <Text style={{ fontSize: 11, color: t.textDim, textAlign: 'start' }}>{fmtDate(n.updated, formatDate)}</Text>
            </View>
            {n.desktop && (
              <View style={{ paddingHorizontal: 8, paddingVertical: 3, borderRadius: 8, backgroundColor: t.chipBg || t.control }}>
                <Text style={{ fontSize: 11, color: t.textDim }}>{tr('notes.onDesktop')}</Text>
              </View>
            )}
          </ChooserRow>
        ))}
        {!rows.length && q ? <Text style={{ fontSize: 13, color: t.textDim, textAlign: 'center', paddingTop: 24 }}>{tr('notes.pick.noMatch')}</Text> : null}
      </ScrollView>
    </View>
  );
}

// the sticky note in the desktop's widget catalog (Add widget in every theme): the chooser above; add() stays for a
// caller without the chooser (a new note shown on the desktop there)
registerWidgetKind({ type: 'note', nameKey: 'shell.widgets.note.name', descKey: 'shell.widgets.note.desc', Chooser: NoteChooser,
  add: (x, y) => { try { rescanNotes(); } catch (e) { /* the folder comes later */ } return createNote({ desktop: true, x, y }); } });

// notes are read when the session starts (and the desktop ones appear by themselves)
// what happened in Notes, for an AI agent that uses it through Hands (handsevents.js): no content, dropped while Hands is off
startHandsEvents();
queueMicrotask(() => { try { loadNotes(); } catch (e) { console.log(`notes: ${e.message}`); } });

// ---- window ----

// what Import… offers: Markdown and plain text files (notesmodel.js IMPORT_EXT)
const IMPORT_FILE = { test: (name) => importable(name) };

export default function Notes() {
  const th = useTheme();
  const { t: tr, formatDate } = useLocale();
  const { id: wid, args, focused } = useAppWindow();
  const { list, loaded } = useStore(notesStore);
  const [sel, setSel] = useState(null);
  const [q, setQ] = useState('');
  const [mode, setMode] = useState('read');
  const [panel, setPanel] = useState(null);             // 'emoji' | 'attach' | 'image' | 'delete'
  const [toc, setToc] = useState(true);
  const api = useRef(null);
  // ❖Esc reads the selection aloud (sdk/voice.js); while reading a note there is no selection
  const editing = useRef(false);
  useEffect(() => registerSelection(wid, () => (editing.current ? api.current?.selection?.() || '' : '')), [wid]);
  // the folder is read again when the window opens and each time it gets the focus (never on a timer): notes made or
  // deleted outside the app show up; a change not saved yet is kept (store.js rescanNotes)
  useEffect(() => { if (focused !== false) { try { rescanNotes(); } catch (e) { console.log(`notes: ${e.message}`); } } }, [focused]);
  useEffect(() => { if (args?.slug) { setSel(args.slug); setMode('read'); } }, [args?.nonce]);
  // told to Hands' events bus (handsevents.js; docs/HANDS.md "App events"): how many notes, a note shown. Never a title
  useEffect(() => { if (loaded) sayList(list); }, [loaded, list.length]);
  useEffect(() => { if (sel && list.some((n) => n.slug === sel)) sayOpened(sel, mode); }, [sel, mode]);
  // a note made from a message (Mail ↔ Notes, Mail stage 7): its text as given, never more than a note holds
  useEffect(() => {
    const c = args?.create;
    if (!c || typeof c.body !== 'string' || c.body.length > 20000) return;
    const s = createNote({ body: c.body });
    setSel(s); setMode('read');
  }, [args?.nonce]);
  useEffect(() => () => flushAll(), []);
  useUnsavedWork(notesUnsaved);
  const needle = q.trim().toLowerCase();
  const shown = list.filter((n) => !needle || `${n.title}\n${n.body}`.toLowerCase().includes(needle));
  const note = list.find((n) => n.slug === sel) || shown[0] || null;
  editing.current = mode === 'edit';
  // block: images and attachments go on their own line. In the reading view an insertion is an edit: the editor
  // opens first and the text goes in at its caret (GitHub #238; the emoji and attach rows open the editor too)
  const pendingInsert = useRef(null);
  const insert = (md, block = false) => {
    if (!md || !note) return;
    const txt = block ? `\n${md}\n` : md;
    if (mode === 'edit' && api.current) { api.current.insert(txt); api.current.focus?.(); return; }
    pendingInsert.current = (pendingInsert.current || '') + txt;
    setMode('edit');
  };
  // the toolbar's checklist button: the current line(s) become (or stop being) "- [ ] ", as ❖⇧9 does; from the reading
  // view the editor opens first and it applies at its caret
  const checklist = () => {
    if (!note) return;
    if (mode === 'edit' && api.current) { api.current.send(editKey('task')); api.current.focus?.(); return; }
    pendingEdit.current = 'task';
    setMode('edit');
  };
  const toEdit = () => { if (mode !== 'edit') setMode('edit'); };
  // Edit and Format menus (editmenu.js): the editor's own keys; Paste and Select All from the reading view open the
  // editor first and run once it is there
  const pendingEdit = useRef(null);
  const runEdit = (action) => {
    if (mode === 'edit' && api.current) { api.current.send(editKey(action)); return; }
    if (!note || !fromReading(action)) return;
    pendingEdit.current = action;
    setMode('edit');
  };
  useEffect(() => {
    const a = pendingEdit.current;
    pendingEdit.current = null;
    if (a && mode === 'edit' && api.current) api.current.send(editKey(a));
    const ins = pendingInsert.current;
    pendingInsert.current = null;
    if (ins && mode === 'edit' && api.current) api.current.insert(ins);
  }, [mode]);
  // Import…: each .md/.txt picked (or dropped on the list) becomes a new note; the last one is shown
  const importPaths = (paths) => {
    let last = null, made = 0;
    for (const p of paths || []) { const s = importFile(p); if (s) { made++; last = s; } }
    sayImport(paths, made);
    if (last) { setSel(last); setMode('read'); }
    return last;
  };
  const newNote = () => { const s = createNote({ body: `# ${tr('notes.newTitle')}\n\n` }); setSel(s); setMode('edit'); };
  // files dragged from Files: copied into the open note (or a new one) as its images and attachments, like ⊕ does
  const attachDropped = (files) => {
    const slug = note ? note.slug : createNote({ body: `# ${tr('notes.newTitle')}\n\n` });
    const md = slug ? files.map((p) => attachFile(slug, p)).filter(Boolean) : [];
    if (!md.length) { if (slug) setSel(slug); return; }
    if (note) { insert(md.join('\n'), true); return; }
    setSel(slug);
    updateNote(slug, { body: `${noteBy(slug).body.replace(/\s*$/, '')}\n\n${md.join('\n')}\n` });
  };
  // on an open note: every file is its attachment (an image drawn in it, a 📎 link); with no note open, Markdown and
  // text files are imported as notes and the rest go to a new note
  const drop = useFilesDrop({ onDrop: ({ files }) => {
    if (note) { attachDropped(files); return; }
    const imp = files.filter(importable), rest = files.filter((p) => !importable(p));
    importPaths(imp);
    if (rest.length) attachDropped(rest);
  } });
  // on the list: Markdown and text files are imported as notes; anything else is attached to the open note, as before
  const listDrop = useFilesDrop({ onDrop: ({ files }) => {
    const imp = files.filter(importable), rest = files.filter((p) => !importable(p));
    importPaths(imp);
    if (rest.length) attachDropped(rest);
  } });
  // what letting go does: Markdown and text files dropped on the list (or with no note open) are imported
  const dropTitle = (files, imports) => {
    if (!files.length) return tr('notes.drop.none');
    const imp = imports ? files.filter(importable).length : 0;
    if (imp) return tr('notes.drop.import', { count: imp });
    return tr(note ? 'notes.drop.add' : 'notes.drop.addNew', { count: files.length });
  };
  const cmd = {
    new: newNote,
    duplicate: () => note && setSel(duplicateNote(note.slug)),
    // a note whose saved place is off every display comes to the display the window is on
    desktop: () => {
      if (!note) return;
      const w = wm.get(wid);
      const d = w ? displayFor(wm.frame(w)) : null;
      toggleDesktop(note.slug, screenDisplays(), workAreaOf(d));
    },
    import: () => setPanel('import'),
    folder: () => note && wm.open('files', { new: true, args: { path: absFolder(note.slug) } }),
    del: () => note && setPanel('delete'),
    toggle: () => setMode((m) => (m === 'edit' ? 'read' : 'edit')),
    toc: () => setToc((v) => !v),
  };
  useKeyboard((e) => {
    if (!(e.meta || e.ctrl)) return;
    const b = (e.base || '').toLowerCase();
    if (b === 'n') cmd.new();
    else if (b === 'e') cmd.toggle();
  });
  useEffect(() => {
    wm.setMenus(wid, [
      { label: tr('notes.menu.file'), items: [
        { label: tr('notes.new'), hint: '❖N', onClick: cmd.new },
        { label: tr('notes.import'), onClick: cmd.import },
        { label: tr('notes.duplicate'), onClick: cmd.duplicate, disabled: !note },
        { label: tr('notes.showDesktop'), checked: !!note?.desktop, onClick: cmd.desktop, disabled: !note },
        { label: tr('notes.openFolder'), onClick: cmd.folder, disabled: !note }, '-',
        { label: tr('notes.print'), onClick: () => { if (!note) return; commitLive(note.slug); const cur = noteBy(note.slug) || note; print.open({ title: cur.title || tr('notes.untitled'), text: cur.body }); }, disabled: !note }, '-',
        { label: tr('notes.delete'), onClick: cmd.del, disabled: !note },
      ] },
      { label: tr('notes.menu.edit'), items: editItems(tr, { editing: mode === 'edit' && !!note, empty: !note?.body, none: !note }, runEdit) },
      { label: tr('notes.menu.format'), items: formatItems(tr, { editing: mode === 'edit' && !!note }, runEdit) },
      { label: tr('notes.menu.view'), items: [
        { label: mode === 'edit' ? tr('notes.read') : tr('notes.edit'), hint: '❖E', onClick: cmd.toggle },
        { label: tr('notes.toc'), checked: toc, onClick: cmd.toc },
        // the selection, or the whole note when nothing is selected
        ...(note ? ['-', ...speechItems(() => (mode === 'edit' && api.current?.selection?.()) || note.body || '')].slice(0, -1) : []),
      ] },
    ]);
  });
  // window width: a narrower sidebar and a compact toolbar in small windows
  const root = useRef(null);
  const [winW, setWinW] = useState(860);
  useEffect(() => {
    const id = setInterval(() => { if (root.current) { const w = lord.getLayout(root.current.id)[2]; if (Math.abs(w - winW) > 2) setWinW(w); } }, 300);
    return () => clearInterval(id);
  }, [winW]);
  // a small window: the list goes behind a button in the toolbar and opens over the note (kept beside the empty state)
  const sb = useSidebar(640, 'list');
  const sideInline = !sb.narrow || !note;
  const sideW = !sideInline ? 0 : winW < 720 ? 200 : 240;
  const compact = winW - sideW < 470;
  const colorItems = note ? COLORS.map((c) => ({ label: tr(`notes.color.${c}`), checked: c === note.color, onClick: () => updateNote(note.slug, { color: c }, { touch: false }) })) : [];
  const side = (
    <>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
        <SearchField value={q} onChange={setQ} placeholder={tr('notes.search')} style={{ flex: 1 }} />
        {/* New Note: a plain + with its name as the tooltip (the ✎ read as "edit", GitHub #238) */}
        <ToolbarButton icon="+" iconSize={18} title={tr('notes.new')} onClick={() => { newNote(); if (sb.narrow) sb.close(); }} />
      </View>
      <View {...listDrop.props} style={{ flex: 1 }}>
      <ScrollView style={{ flex: 1 }}>
        {shown.map((n) => {
          const on = note && n.slug === note.slug;
          const pv = previewOf(n.body);
          return (
            <View key={n.slug} onClick={() => { setSel(n.slug); setMode('read'); if (sb.narrow) sb.close(); }} accessibilityRole="row" accessibilityState={{ selected: !!on }}
              style={{ flexDirection: 'row', gap: 10, paddingVertical: 9, paddingHorizontal: 10,
              borderRadius: 8, marginBottom: 2, backgroundColor: on ? th.accent : 'transparent' }}>
              <View style={{ width: 8, height: 8, borderRadius: 4, marginTop: 5, backgroundColor: PAPER[n.color][1], border: '1px solid rgba(0,0,0,0.12)' }} />
              <View style={{ flex: 1, gap: 2 }}>
                <Text style={{ fontSize: 13, fontWeight: 600, color: on ? '#fff' : th.text, whiteSpace: 'nowrap', overflow: 'hidden' }}>{n.title || tr('notes.untitled')}</Text>
                <View style={{ flexDirection: 'row', gap: 6, overflow: 'hidden' }}>
                  <Text style={{ fontSize: 11, color: on ? 'rgba(255,255,255,0.85)' : th.text, whiteSpace: 'nowrap' }}>{fmtDate(n.updated, formatDate)}</Text>
                  <Text style={{ flex: 1, fontSize: 11, color: on ? 'rgba(255,255,255,0.75)' : th.textDim, whiteSpace: 'nowrap', overflow: 'hidden',
                    direction: n.desktop ? 'inherit' : textDirection(pv) }}>{n.desktop ? tr('notes.onDesktop') : pv}</Text>
                </View>
              </View>
            </View>
          );
        })}
        {!shown.length && <Text style={{ fontSize: 12, color: th.textDim, margin: 10 }}>{loaded ? tr('notes.none') : '…'}</Text>}
      </ScrollView>
      <FilesDropHint over={listDrop.over} title={listDrop.over && dropTitle(listDrop.over.files, true)} />
      </View>
    </>
  );
  // (0.8.9.6.2) app skins (docs/THEMES-GUIDE.md, "App skins → Notes"): the list and the note's toolbar may be a theme's
  const skinned = useSkinned('notes');
  const sk = skinned ? (() => {
    const label = (id) => tr({ list: 'apps.notes', new: 'notes.new', read: 'notes.read', edit: 'notes.edit', checklist: 'notes.fmt.task', emoji: 'notes.insertEmoji',
      image: 'notes.insertImage', attach: 'notes.insertFile', duplicate: 'notes.duplicate', desktop: 'notes.showDesktop', folder: 'notes.openFolder', delete: 'notes.delete' }[id]);
    const run = { new: cmd.new, read: () => setMode('read'), edit: () => setMode('edit'), checklist, emoji: () => { toEdit(); setPanel('emoji'); },
      image: () => { toEdit(); setPanel('image'); }, attach: () => { toEdit(); setPanel('attach'); }, duplicate: cmd.duplicate, desktop: cmd.desktop, folder: cmd.folder, delete: cmd.del };
    const m = notesModels({ notes: shown.map((n) => ({ slug: n.slug, title: n.title || tr('notes.untitled'), date: fmtDate(n.updated, formatDate), selected: !!note && n.slug === note.slug })),
      query: q, title: note ? note.title || tr('notes.untitled') : '', mode, onDesktop: !!note?.desktop, has: !!note }, label, {
      select: (key) => { const k = pickItem(m.pane, key); if (k) { setSel(k); setMode('read'); } },
      search: (v) => setQ(String(v || '')),
      command: (id) => { const c = pickCommand(m.bar, id); if (c) run[c](); },
    });
    return m;
  })() : null;
  return (
    <View ref={root} {...drop.props} style={{ flex: 1, flexDirection: 'row' }}>
      {sideInline && (
      <SkinRegion app="notes" region="sidebar" model={sk && sk.sidebar}>
      <View style={{ width: sideW, backgroundColor: th.sidebarBg, paddingTop: 12, paddingHorizontal: 10, gap: 10 }}>
        <View style={{ position: 'absolute', right: 0, top: 0, bottom: 0, width: 1, backgroundColor: th.separator }} />
        {side}
      </View>
      </SkinRegion>
      )}
      {note ? (
        <View style={{ flex: 1 }}>
          <SkinRegion app="notes" region="toolbar" model={sk && sk.toolbar}>
          <Toolbar>
            {sb.narrow && <SidebarToggle shown={sb.shown} onClick={sb.toggle} />}
            <Segmented appearance="neutral" value={mode} onChange={setMode} options={[['read', tr('notes.read')], ['edit', tr('notes.edit')]]} />
            {!compact && <View style={{ flexDirection: 'row', gap: 6, alignItems: 'center', marginLeft: 8 }}>
              {COLORS.map((c) => <Dot key={c} color={c} size={14} label={tr(`notes.color.${c}`)} selected={c === note.color} onClick={() => updateNote(note.slug, { color: c }, { touch: false })} />)}
            </View>}
            <ToolbarButton icon={<ChecklistGlyph color={th.text} />} title={tr('notes.fmt.task')} onClick={checklist} />
            <ToolbarSpacer />
            <MenuButton icon="⊕" title={tr('notes.insert')} items={[
              { label: tr('notes.insertEmoji'), onClick: () => { toEdit(); setPanel('emoji'); } },
              { label: tr('notes.insertImage'), onClick: () => { toEdit(); setPanel('image'); } },
              { label: tr('notes.insertFile'), onClick: () => { toEdit(); setPanel('attach'); } },
            ]} />
            <MenuButton title={tr('notes.more')} items={[
              { label: tr('notes.duplicate'), onClick: cmd.duplicate },
              { label: tr('notes.showDesktop'), checked: !!note.desktop, onClick: cmd.desktop },
              { label: tr('notes.openFolder'), onClick: cmd.folder },
              ...(compact ? ['-', ...colorItems] : []),
              '-',
              { label: tr('notes.delete'), destructive: true, onClick: cmd.del },
            ]} />
          </Toolbar>
          </SkinRegion>
          <View style={{ flex: 1, backgroundColor: PAPER[note.color][0] }}>
            <ThemeProvider tokens={paperTokens(th)}>
              <NoteBody key={note.slug} note={note} mode={mode} onMode={setMode} editorApi={api} showToc={toc && winW - sideW >= 520} onCommand={(b) => (b === 'n' ? cmd.new() : b === 'e' ? cmd.toggle() : null)} />
            </ThemeProvider>
          </View>
          {panel === 'emoji' && <EmojiPicker x={Math.max(8, winW - sideW - 316)} y={48} onClose={() => setPanel(null)} onPick={(ch) => { insert(ch); setPanel(null); }} />}
          {(panel === 'attach' || panel === 'image') && (
            <FilePicker images={panel === 'image'} onClose={() => setPanel(null)} onPick={(p) => { insert(attachFile(note.slug, p), true); setPanel(null); }} />
          )}
          {panel === 'delete' && (
            <View style={{ position: 'absolute', left: 0, right: 0, top: 0, bottom: 0, alignItems: 'center', justifyContent: 'center', backgroundColor: 'rgba(0,0,0,0.25)' }}>
              <View style={{ width: 340, padding: 20, gap: 8, borderRadius: 12, backgroundColor: th.windowBg, border: `1px solid ${th.separator}`, boxShadow: '0 16px 40px rgba(0,0,0,0.4)' }}>
                <Text style={{ fontSize: 15, fontWeight: 600, color: th.text }}>{tr('notes.deleteTitle', { title: note.title || tr('notes.untitled') })}</Text>
                <Text style={{ fontSize: 13, color: th.textDim, lineHeight: 1.4 }}>{tr('notes.deleteHint')}</Text>
                <View style={{ flexDirection: 'row', gap: 8, justifyContent: 'flex-end', marginTop: 12 }}>
                  <Button label={tr('notes.cancel')} onClick={() => setPanel(null)} />
                  <Button primary label={tr('notes.delete')} onClick={() => { deleteNote(note.slug); setSel(null); setPanel(null); }} />
                </View>
              </View>
            </View>
          )}
        </View>
      ) : (
        <EmptyState icon={<Icon size={56} />} title={tr('notes.none')}
          action={<Button primary label={tr('notes.new')} onClick={newNote} />} />
      )}
      {!sideInline && sb.shown && (
        <SidebarOverlay width={240} onClose={sb.close}>
          <View style={{ flex: 1, paddingTop: 12, paddingHorizontal: 10, gap: 10 }}>{side}</View>
        </SidebarOverlay>
      )}
      {panel === 'import' && (
        <View onMouseDown={(e) => e.stopPropagation?.()} style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, backgroundColor: 'rgba(0,0,0,0.2)' }}>
          <SysFilePicker title={tr('notes.importTitle')} filter={IMPORT_FILE} multiple onClose={() => setPanel(null)}
            onPick={(p) => { setPanel(null); importPaths(Array.isArray(p) ? p : [p]); }} />
        </View>
      )}
      {/* over everything else, so it is not drawn under the note */}
      <FilesDropHint over={drop.over} title={drop.over && dropTitle(drop.over.files, !note)}
        note={drop.over?.skipped && drop.over.files.length ? tr('notes.drop.skipped', { count: drop.over.skipped }) : ''} />
    </View>
  );
}

// Preview line of a note: the first line with text after the title, without markdown marks.
function previewOf(body) {
  const lines = body.split('\n').map((l) => l.trim()).filter((l) => l && !/^(`{3,}|---|#)/.test(l));
  // a link shows its words, not its address (a file:// or a path in the list said more than the note shows)
  return (lines[0] || '').replace(/^(>\s*|[-*+]\s+(\[[ xX]\]\s+)?|\d+[.)]\s+)/, '').replace(/!\[[^\]]*\]\([^)]*\)/g, '')
    .replace(/\[([^\]]*)\]\([^)]*\)/g, '$1').replace(/[*_`~]/g, '').slice(0, 80);
}
