// The Connect tab (the approved mocks Main and ConnectCloud): the favorites and their groups, Quick Connect and the
// recent connections in the sidebar; the selected favorite's form (Standard, Socket, SSH, Cloud), its color, TLS and
// the production / read-only switches; Test Connection and Connect. The password is asked in a sheet when Passwords
// doesn't keep it or the server refuses it; a certificate that doesn't check asks to be trusted by its sha256. The first
// run (and File > Import Connections) offers Sequel Ace's and Sequel Pro's favorites.
import { View, Text, ScrollView, TextInput, FilePicker, ConfirmDialog, AutofillButton, ContextMenu, useStore, sqlAvailable, sqlPasswords, t as tr, onBeforeThemeSwitch,
  useSidebar, SidebarToggle, SidebarOverlay, PasswordField, useLoginSecret } from '@lordos/sdk';
import { useEffect, useMemo, useRef, useState } from 'react';
import { usePal, Icons, Dot, Btn, IconBtn, Check, Popup, Field, Box, Note, Sheet, MONO, MenuGlyph } from './ui.jsx';
import { store, favRev, readFavorites, writeFavorites, openSession, testFavorite, prefs, setPrefs } from './conn.js';
import { FAV_COLORS, colorOf, groupColor, blankFavorite, normalizeFavorite, cleanFavorite, commitFavorite, newFavoriteId, newGroupId, groupTree } from './model.js';
import { errText, cloudOptions, ago, favLine, serverName, favProblems } from './texts.js';
import { findSequelFiles, previewImports } from './importer.js';
import { mergeImport } from './plist.js';
import { useUnsavedPart } from './unsaved.js';

// asks from the window's menu (File > Import Connections…)
export const connectAsks = { importNow: null };
// (TL-1 follow-up) a change of language remounts every window (sdk/index.js carryAcrossRemount, which runs the
// onBeforeThemeSwitch hooks first): a connection form with edits is kept here, in memory, and put back once when the
// form mounts again within STASH_MS. Never the password: it is in lord-server (useLoginSecret), not in the form.
let formStash = null;               // { sel, draft, at }
const STASH_MS = 5000;
const takeStash = () => { const st = formStash; formStash = null; return st && Date.now() - st.at < STASH_MS ? st : null; };

const QUICK = '__quick';
// a small window (a Workspaces tile): below SIDE_AT the favorites hide behind a button over the form
const SIDE_AT = 760;

export function Connect({ onConnected }) {
  const p = usePal();
  const rev = useStore(favRev);
  const st = useStore(store);
  const file = useMemo(() => readFavorites(), [rev]);
  const avail = sqlAvailable();
  const stash = useRef(undefined);
  if (stash.current === undefined) stash.current = takeStash();
  const [sel, setSel] = useState(() => stash.current?.sel || file.favorites.find((f) => !f.quick)?.id || QUICK);
  const side = useSidebar(SIDE_AT, 'favorites');
  const pickFav = (id) => { setSel(id); if (side.narrow) side.close(); };
  const [draft, setDraft] = useState(null);           // the form: a copy of the selected favorite
  const [dirty, setDirty] = useState(false);
  useUnsavedPart(dirty);
  const formNow = useRef(null);
  formNow.current = { sel, draft, dirty };
  useEffect(() => onBeforeThemeSwitch(() => {
    const c = formNow.current;
    if (c.dirty && c.draft) formStash = { sel: c.sel, draft: JSON.parse(JSON.stringify(c.draft)), at: Date.now() };
  }), []);
  // the password: a secret field when it can be, kept in lord-server for the test, the connection and the keyring
  // (useLoginSecret, docs/TEXT-INPUT-SECRET.md); the sheet that asks again has its own, owned here so that it outlives it
  const sec = useLoginSecret('sql');
  const sheetSec = useLoginSecret('sql');
  // Both are for ONE favourite (their target: lord-server refuses a kept password for another, seckeep.h) and are wiped
  // as soon as that favourite is done with: connected, refused, cancelled, removed, or another one selected.
  const wipe = () => { sec.done(); sheetSec.done(); };
  const [status, setStatus] = useState(null);         // { kind, text }
  const [busy, setBusy] = useState('');               // 'test' | 'connect'
  const [sheet, setSheet] = useState(null);
  const [groupMenu, setGroupMenu] = useState(null);   // { x, y, group }: a folder's own menu (right click), empty ones too
  const rootRef = useRef(null);           // { kind: 'password' | 'cert' | 'import' | 'group' | 'delete' | 'pick', … }
  const [banner, setBanner] = useState(null);         // first run: what the import would bring
  const [collapsed, setCollapsed] = useState({});
  const nextStatus = useRef(null);                    // a message that survives the selection changing to what it's about

  // the form follows the selection
  useEffect(() => {
    const st = stash.current;
    stash.current = null;
    if (st && st.sel === sel) { setDraft(st.draft); setDirty(true); restored.current = true; return; }      // the form as it was before the remount
    const f = sel === QUICK ? null : file.favorites.find((x) => x.id === sel);
    setDraft(f ? normalizeFavorite(f) : blankFavorite({ quick: true, host: '127.0.0.1' }));
    setDirty(false); wipe(); setStatus(nextStatus.current); nextStatus.current = null;
  }, [sel]);
  // the file changed (saved here, an import): the form shows what was saved, unless it has edits of its own
  const restored = useRef(false);
  useEffect(() => {
    if (restored.current) { restored.current = false; return; }     // (its first run, just after the form came back)
    if (sel === QUICK || dirty) return;
    const f = file.favorites.find((x) => x.id === sel);
    if (f) setDraft(normalizeFavorite(f));
    else setSel(file.favorites.find((x) => !x.quick)?.id || QUICK);
  }, [rev]);

  // first run: look for Sequel Ace / Sequel Pro once
  useEffect(() => {
    connectAsks.importNow = () => scan(true);
    if (!file.favorites.some((f) => !f.quick) && !prefs().importOffered) scan(false);
    return () => { connectAsks.importNow = null; };
  }, []);
  async function scan(fromMenu) {
    const files = previewImports(await findSequelFiles(), readFavorites());
    const useful = files.filter((f) => f.imp && f.imp.favorites.length);
    if (fromMenu) setSheet({ kind: 'import', files });
    else if (useful.length) setBanner(useful);
  }
  function doImport(entries) {
    let cur = readFavorites();
    let added = 0;
    for (const e of entries) {
      const fresh = previewImports([e], cur)[0];
      if (!fresh.imp) continue;
      cur = mergeImport(cur, fresh.imp);
      added += fresh.imp.favorites.length;
    }
    try { writeFavorites(cur); } catch (err) { setStatus({ kind: 'bad', text: errText({ code: 'save', message: err.message }) }); return; }
    setPrefs({ importOffered: true });
    setBanner(null); setSheet(null);
    const done = { kind: 'ok', text: tr('databases.import.done', { count: added }) };
    const first = cur.favorites.find((f) => !f.quick);
    if (first && sel === QUICK) { nextStatus.current = done; setSel(first.id); } else setStatus(done);
  }

  // ---- favorites file edits ----
  const save = (next) => { try { writeFavorites(next); return true; } catch (e) { setStatus({ kind: 'bad', text: errText({ code: 'save', message: e.message }) }); return false; } };
  const set = (patch) => { setDraft((d) => ({ ...d, ...patch })); setDirty(true); setStatus(null); };
  // a color is applied at once: the dot in the list changes without Save Changes (the rest of the draft stays a draft)
  function setColor(i) {
    const color = draft.color === i ? null : i;
    setDraft((d) => ({ ...d, color }));
    if (draft.quick) return;
    const cur = readFavorites();
    if (cur.favorites.some((x) => x.id === draft.id)) save({ ...cur, favorites: cur.favorites.map((x) => (x.id === draft.id ? { ...x, color } : x)) });
  }
  function setGroupColor(g, color) {
    const cur = readFavorites();
    save({ ...cur, groups: cur.groups.map((x) => (x.id === g.id ? { ...x, color } : x)) });
  }
  const setIn = (k, patch) => { setDraft((d) => ({ ...d, [k]: { ...d[k], ...patch } })); setDirty(true); setStatus(null); };

  // the draft as a favorite in the file → its saved form, or null (with the problem shown)
  function commit({ quick = draft.quick, asNew = false } = {}) {
    const cur = readFavorites();
    const { fav, problems, favorites } = commitFavorite(cur, draft, { quick, asNew });
    if (problems.length) { setStatus({ kind: 'bad', text: favProblems(problems) }); return null; }
    if (!save({ ...cur, favorites })) return null;
    setDirty(false);
    return fav;
  }
  function saveChanges() {
    const quick = draft.quick;
    const f = commit({ quick: false, asNew: quick });
    if (!f) return;
    const done = { kind: 'ok', text: tr('databases.fav.saved') };
    if (f.id !== sel) { nextStatus.current = done; setSel(f.id); } else setStatus(done);
  }
  function newFavorite(group = null) {
    const cur = readFavorites();
    const name = tr('databases.fav.newName');
    const f = cleanFavorite(blankFavorite({ id: newFavoriteId(name, cur.favorites.map((x) => x.id)), name, host: '127.0.0.1', group }));
    if (save({ ...cur, favorites: [...cur.favorites, f] })) setSel(f.id);
  }
  function duplicate() {
    if (!draft || draft.quick) return;
    const cur = readFavorites();
    const name = tr('databases.fav.copyName', { name: draft.name });
    const f = cleanFavorite({ ...draft, id: newFavoriteId(name, cur.favorites.map((x) => x.id)), name, imported: undefined, trust: '' });
    if (save({ ...cur, favorites: [...cur.favorites, f] })) setSel(f.id);
  }
  function remove(fav) {
    wipe();                                           // nothing typed for a favourite outlives it
    const cur = readFavorites();
    if (save({ ...cur, favorites: cur.favorites.filter((x) => x.id !== fav.id) })) {
      sqlPasswords.remove(fav);
      setSel(cur.favorites.find((x) => !x.quick && x.id !== fav.id)?.id || QUICK);
    }
    setSheet(null);
  }
  function moveTo(group) {
    const cur = readFavorites();
    save({ ...cur, favorites: cur.favorites.map((x) => (x.id === draft.id ? { ...x, group } : x)) });
  }
  function saveGroup(name, g, color = null) {
    const cur = readFavorites();
    const groups = g ? cur.groups.map((x) => (x.id === g.id ? { ...x, name, color } : x)) : [...cur.groups, { id: newGroupId(cur.groups.map((x) => x.id)), name, parent: null, expanded: true, color }];
    if (save({ ...cur, groups })) setSheet(null);
  }
  function removeGroup(g) {
    const cur = readFavorites();
    // what was in it moves up to the group's parent
    save({ ...cur, groups: cur.groups.filter((x) => x.id !== g.id).map((x) => (x.parent === g.id ? { ...x, parent: g.parent || null } : x)),
      favorites: cur.favorites.map((x) => (x.group === g.id ? { ...x, group: g.parent || null } : x)) });
  }

  // ---- connecting ----
  async function connect(fav, pw, keep) {
    setBusy('connect'); setStatus(null);
    try {
      const s = await openSession(fav, pw);
      if (keep && pw) await sqlPasswords.set(fav, pw);
      wipe();                                         // used (and kept in the keyring if asked): nothing of it stays
      setPrefs({ servers: { ...(prefs().servers || {}), [fav.id]: serverName(s.server) } });
      setSheet(null);
      onConnected?.(s);
    } catch (e) {
      // a refused password is wiped; one that waits for a certificate or a host key to be accepted is still this favourite's
      if (e.code !== 'hostkey_new' && e.code !== 'cert') wipe();
      if (e.code === 'auth') setSheet({ kind: 'password', fav, error: errText(e), keep: keep !== false });
      else if (e.code === 'hostkey_new' && store.get().hostkey?.fav === fav.id) setSheet({ kind: 'hostkey', fav, ev: store.get().hostkey, pw, keep });
      else if (e.code === 'cert') {
        const ev = e.data?.sha256 ? e.data : store.get().cert;
        setSheet(ev && ev.sha256 ? { kind: 'cert', fav, ev, pw, keep } : null);
        if (!ev?.sha256) setStatus({ kind: 'bad', text: errText(e) });
      } else { setSheet(null); setStatus({ kind: 'bad', text: errText(e) }); }
    } finally { setBusy(''); }
  }
  async function go() {
    if (!avail) { setStatus({ kind: 'bad', text: errText({ code: 'unavailable' }) }); return; }
    const fav = dirty || draft.quick ? commit() : cleanFavorite(draft);
    if (!fav) return;
    const typed = sec.source(fav.id);
    if (typed) { connect(fav, typed, false); return; }
    const kept = await sqlPasswords.source(fav);
    if (kept) connect(fav, kept, false);
    else setSheet({ kind: 'password', fav, error: '', keep: true });
  }
  async function test() {
    if (!avail) { setStatus({ kind: 'bad', text: errText({ code: 'unavailable' }) }); return; }
    const fav = dirty || draft.quick ? commit() : cleanFavorite(draft);
    if (!fav) return;
    setBusy('test'); setStatus(null);
    try {
      const pw = sec.source(fav.id) || (await sqlPasswords.source(fav)) || '';
      const r = await testFavorite(fav, pw);
      const tls = r.tls ? tr('databases.test.tls', { version: r.tls.version || '' }) : tr('databases.test.noTls');
      setStatus({ kind: 'ok', text: tr('databases.test.ok', { tls, server: r.server?.version || '', ms: r.ms }) });
    } catch (e) {
      if (e.code === 'cert' && (e.data?.sha256 || store.get().cert?.sha256)) setSheet({ kind: 'cert', fav, ev: e.data?.sha256 ? e.data : store.get().cert, test: true });
      else if (e.code === 'hostkey_new' && store.get().hostkey?.fav === fav.id) setSheet({ kind: 'hostkey', fav, ev: store.get().hostkey, test: true });
      else setStatus({ kind: 'bad', text: errText(e) });
    } finally { setBusy(''); }
  }
  async function keepPassword() {
    if (!sec.any) { setStatus({ kind: 'warn', text: tr('databases.pw.typeFirst') }); return; }
    const fav = dirty || draft.quick ? commit() : cleanFavorite(draft);
    if (!fav) return;
    const okKept = await sqlPasswords.set(fav, sec.source(fav.id));
    setStatus(okKept ? { kind: 'ok', text: tr('databases.pw.kept') } : { kind: 'bad', text: tr('databases.pw.notKept') });
  }
  function trust(sh) {
    const cur = readFavorites();
    const list = cur.favorites.map((x) => (x.id === sh.fav.id ? { ...x, trust: sh.ev.sha256 } : x));
    if (!save({ ...cur, favorites: list })) return;
    const fav = cleanFavorite({ ...sh.fav, trust: sh.ev.sha256 });
    setSheet(null);
    if (sh.test) test(); else if (sh.pw !== undefined && sh.pw !== null) connect(fav, sh.pw, sh.keep); else go();
  }

  // an SSH server's key the person accepted: kept in the favorite (ssh.hostKey); lord-server then accepts only that one
  function trustHost(sh) {
    const cur = readFavorites();
    const list = cur.favorites.map((x) => (x.id === sh.fav.id ? { ...x, ssh: { ...(x.ssh || {}), hostKey: sh.ev.key } } : x));
    if (!save({ ...cur, favorites: list })) return;
    const fav = cleanFavorite({ ...sh.fav, ssh: { ...sh.fav.ssh, hostKey: sh.ev.key } });
    setDraft((d) => (d && d.id === fav.id ? { ...d, ssh: { ...d.ssh, hostKey: sh.ev.key } } : d));
    setSheet(null);
    if (sh.test) test(); else if (sh.pw !== undefined && sh.pw !== null) connect(fav, sh.pw, sh.keep); else go();
  }

  if (!draft) return null;
  const visible = file.favorites.filter((f) => !f.quick);
  const recent = (prefs().recent || []).map((r) => ({ r, f: file.favorites.find((x) => x.id === r.id) })).filter((x) => x.f).slice(0, 5);
  const tree = groupTree(file.groups);
  const servers = prefs().servers || {};
  const lastAt = (id) => (prefs().recent || []).find((r) => r.id === id)?.at;
  const curGroup = (id) => file.groups.find((g) => g.id === id);

  const favRow = (f, depth = 0) => (
    <SideFav key={f.id} name={f.name} sub={favLine(f, servers[f.id])} color={colorOf(f)} on={sel === f.id} depth={depth} onClick={() => pickFav(f.id)} />
  );
  const actions = [
    { label: tr('databases.fav.duplicate'), disabled: draft.quick, onClick: duplicate },
    { label: tr('databases.fav.delete'), disabled: draft.quick, destructive: true, onClick: () => setSheet({ kind: 'delete', fav: draft }) },
    '-',
    { label: tr('databases.fav.noGroup'), checked: !draft.group, disabled: draft.quick, onClick: () => moveTo(null) },
    ...tree.map(({ group: g, depth }) => ({ label: `${'  '.repeat(depth)}${g.name || tr('databases.group.untitled')}`, checked: draft.group === g.id, disabled: draft.quick, onClick: () => moveTo(g.id) })),
    '-',
    ...(draft.group ? [
      { label: tr('databases.group.rename'), onClick: () => setSheet({ kind: 'group', group: curGroup(draft.group), name: curGroup(draft.group)?.name || '' }) },
      { label: tr('databases.group.delete'), onClick: () => removeGroup(curGroup(draft.group)) },
      '-',
    ] : []),
    { label: tr('databases.import.menu'), onClick: () => scan(true) },
  ];

  const kind = draft.type;
  const srv = !draft.quick ? servers[draft.id] : '';
  const at = !draft.quick ? lastAt(draft.id) : null;
  const tlsOn = draft.tls.mode === 'required' || draft.tls.mode === 'verify';
  const pwField = (
    <View style={{ flexDirection: 'row', gap: 8 }}>
      <PasswordField field={sec.field} placeholder={tr('databases.pw.placeholder')} style={{ flex: 1 }} onSubmit={go} />
      <PasswordsFill fav={draft} field={sec.field} onFill={sec.onFill((username) => { if (!draft.user) set({ user: username }); })} />
      <Btn label={tr('databases.pw.keep')} icon={(c) => Icons.lock(c, 12)} onClick={keepPassword} />
    </View>
  );

  const favorites = (
      <View style={{ width: 260, flex: side.narrow ? 1 : undefined, backgroundColor: p.side }}>
        <View style={{ position: 'absolute', right: 0, top: 0, bottom: 0, width: 1, backgroundColor: p.line }} />
        <ScrollView style={{ flex: 1 }} contentStyle={{ paddingBottom: 8 }}>
          <View style={{ paddingHorizontal: 8, paddingTop: 10 }}>
            <SideFav name={tr('databases.quick')} icon={Icons.bolt('#ffd60a', 18)} on={sel === QUICK} onClick={() => pickFav(QUICK)} />
          </View>
          <Text style={{ paddingHorizontal: 18, paddingTop: 14, paddingBottom: 6, fontSize: 11, fontWeight: 600, color: p.dim, letterSpacing: 0.5, textAlign: 'start' }}>{tr('databases.favorites')}</Text>
          {visible.filter((f) => !f.group || !curGroup(f.group)).map((f) => favRow(f))}
          {tree.map(({ group: g, depth }) => {
            const hidden = (() => { for (let x = curGroup(g.parent); x; x = curGroup(x.parent)) if (collapsed[x.id] ?? !x.expanded) return true; return false; })();
            if (hidden) return null;
            const closed = collapsed[g.id] ?? !g.expanded;
            return (
              <View key={g.id}>
                <View onClick={() => setCollapsed((c) => ({ ...c, [g.id]: !closed }))}
                  onContextMenu={(e) => { const pt = rootRef.current ? e.local(rootRef.current) : { x: e.x, y: e.y }; setGroupMenu({ x: pt.x, y: pt.y, group: g }); }} style={{ flexDirection: 'row', alignItems: 'center', gap: 6, height: 26, marginHorizontal: 8, paddingLeft: 10 + depth * 14, paddingRight: 10 }}>
                  <Text style={{ width: 10, fontSize: 9, color: p.dim }}>{closed ? '▶' : '▼'}</Text>
                  {Icons.folder(FAV_COLORS[groupColor(g)] || p.dim, 13)}
                  <Text style={{ flex: 1, fontSize: 12.5, fontWeight: 600, color: p.text, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{g.name || tr('databases.group.untitled')}</Text>
                </View>
                {closed ? null : visible.filter((f) => f.group === g.id).map((f) => favRow(f, depth + 1))}
              </View>
            );
          })}
          {!visible.length ? <Text style={{ paddingHorizontal: 18, paddingVertical: 6, fontSize: 12, color: p.dim, textAlign: 'start' }}>{tr('databases.fav.none')}</Text> : null}
          {recent.length ? <Text style={{ paddingHorizontal: 18, paddingTop: 14, paddingBottom: 6, fontSize: 11, fontWeight: 600, color: p.dim, letterSpacing: 0.5, textAlign: 'start' }}>{tr('databases.recent')}</Text> : null}
          {recent.map(({ r, f }) => (
            <SideFav key={`r${f.id}`} name={f.quick ? f.name : f.name} sub={ago(r.at)} icon={Icons.clock(p.dim, 14)} on={false}
              onClick={() => pickFav(f.id)} />
          ))}
        </ScrollView>
        <View style={{ height: 38, flexDirection: 'row', alignItems: 'center', gap: 2, paddingHorizontal: 8 }}>
          <View style={{ position: 'absolute', left: 0, right: 0, top: 0, height: 1, backgroundColor: p.line }} />
          <IconBtn glyph="+" size={17} title={tr('databases.fav.new')} onClick={() => newFavorite(draft.quick ? null : draft.group)} />
          <IconBtn icon={(c) => Icons.folder(c, 15)} title={tr('databases.group.new')} onClick={() => setSheet({ kind: 'group', group: null, name: '' })} />
          <View style={{ flex: 1 }} />
          <MenuGlyph title={tr('databases.fav.actions')} items={actions} />
        </View>
      </View>
  );

  return (
    <View ref={rootRef} style={{ flex: 1, flexDirection: 'row', minHeight: 0 }}>
      {/* favorites */}
      {side.narrow ? null : favorites}

      {/* the form */}
      <ScrollView style={{ flex: 1 }} contentStyle={{ alignItems: 'center', paddingHorizontal: side.narrow ? 16 : 40, paddingVertical: side.narrow ? 16 : 24 }}>
        <View style={{ width: 600, maxWidth: '100%', gap: 16 }}>
          {!avail ? <Note kind="warn">{tr('databases.unavailable')}</Note> : null}
          {banner ? (
            <Note kind="info" action={(
              <View style={{ flexDirection: 'row', gap: 6 }}>
                <Btn small primary label={tr('databases.import.go')} onClick={() => doImport(banner)} />
                <Btn small label={tr('databases.import.notNow')} onClick={() => { setBanner(null); setPrefs({ importOffered: true }); }} />
              </View>
            )}>{bannerText(banner)}</Note>
          ) : null}
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 14 }}>
            {side.narrow ? <SidebarToggle shown={side.shown} onClick={side.toggle} /> : null}
            <View style={{ width: 44, height: 44, borderRadius: 11, alignItems: 'center', justifyContent: 'center', background: 'linear-gradient(180deg, #2f7cf6, #1858c9)' }}>{Icons.db('#fff', 26)}</View>
            <View style={{ flex: 1, gap: 2 }}>
              <Text style={{ fontSize: 18, fontWeight: 700, color: p.text, textAlign: 'start', whiteSpace: 'nowrap', overflow: 'hidden' }}>{draft.quick ? tr('databases.quick') : draft.name || tr('databases.fav.untitled')}</Text>
              <Text style={{ fontSize: 12, color: p.dim, textAlign: 'start' }}>
                {draft.quick ? tr('databases.quickHint') : [srv, at ? tr('databases.lastConnected', { when: ago(at) }) : tr('databases.neverConnected')].filter(Boolean).join(' · ')}
              </Text>
            </View>
            <ColorDots value={draft.color} onPick={setColor} />
          </View>

          <View style={{ alignItems: 'center' }}>
            <Seg value={kind} onChange={(v) => set({ type: v, ...(v === 'cloud' && draft.tls.mode !== 'verify' ? { tls: { ...draft.tls, mode: 'verify' } } : null) })}
              options={[['tcp', tr('databases.type.tcp')], ['socket', tr('databases.type.socket')], ['ssh', tr('databases.type.ssh')], ['cloud', tr('databases.type.cloud')]]} />
          </View>

          {kind === 'cloud' ? (
            <>
              <Box title={tr('databases.box.cloud')}>
                {!draft.quick ? <Field label={tr('databases.f.name')}><TextInput value={draft.name} onChange={(v) => set({ name: v })} /></Field> : null}
                <Field label={tr('databases.f.service')}><Popup width={side.narrow ? 240 : 400} value={draft.cloud.service || 'rds'} options={cloudOptions()} onChange={(v) => setIn('cloud', { service: v })} /></Field>
                <Field label={tr('databases.f.endpoint')}><TextInput spellCheck={false} value={draft.host} onChange={(v) => set({ host: v.trim() })} placeholder={tr('databases.f.endpointHint')} /></Field>
                <Field label={tr('databases.f.port')}><TextInput spellCheck={false} value={String(draft.port ?? '')} onChange={(v) => set({ port: v.replace(/\D/g, '').slice(0, 5) })} style={{ width: 100 }} /></Field>
                <Field label={tr('databases.f.database')}><TextInput value={draft.database} onChange={(v) => set({ database: v })} placeholder={tr('databases.f.optional')} /></Field>
              </Box>
              <Box title={tr('databases.box.signIn')}>
                <Field label={tr('databases.f.method')}>
                  <View style={{ flexDirection: 'row', gap: 18 }}>
                    <RadioLabel on label={tr('databases.f.methodPassword')} />
                    <RadioLabel on={false} disabled label={tr('databases.f.methodIam')} />
                  </View>
                </Field>
                <Field label={tr('databases.f.user')}><TextInput spellCheck={false} value={draft.user} onChange={(v) => set({ user: v })} /></Field>
                <Field label={tr('databases.f.password')}>{pwField}</Field>
                <Field label=""><Text style={{ fontSize: 12, color: p.dim, lineHeight: 1.4, textAlign: 'start' }}>{tr('databases.iamLater')}</Text></Field>
              </Box>
              <Box title={tr('databases.box.encryption')}>
                <Field label={tr('databases.f.tls')}><Check on label={tr('databases.tls.cloudRequired')} disabled onChange={() => {}} /></Field>
                <Field label={tr('databases.f.certificate')}>
                  <Popup width={side.narrow ? 240 : 400} value={draft.tls.ca ? 'file' : 'system'} options={[['system', tr('databases.tls.systemCa')], ['file', draft.tls.ca ? draft.tls.ca.split('/').pop() : tr('databases.tls.caFile')]]}
                    onChange={(v) => (v === 'file' ? setSheet({ kind: 'pick', key: 'ca' }) : setIn('tls', { ca: '' }))} />
                </Field>
                <Field label={tr('databases.f.identity')}><Check on={draft.tls.mode === 'verify'} onChange={(on) => setIn('tls', { mode: on ? 'verify' : 'required' })} label={tr('databases.tls.identity')} /></Field>
              </Box>
            </>
          ) : (
            <>
              <Box title={tr('databases.box.server')}>
                {!draft.quick ? <Field label={tr('databases.f.name')}><TextInput value={draft.name} onChange={(v) => set({ name: v })} /></Field> : null}
                {kind === 'socket'
                  ? <Field label={tr('databases.f.socket')}><TextInput value={draft.socket} onChange={(v) => set({ socket: v.trim() })} placeholder="/run/mysqld/mysqld.sock" /></Field>
                  : <Field label={tr('databases.f.host')}><TextInput spellCheck={false} value={draft.host} onChange={(v) => set({ host: v.trim() })} placeholder="127.0.0.1" /></Field>}
                <Field label={tr('databases.f.user')}><TextInput spellCheck={false} value={draft.user} onChange={(v) => set({ user: v })} /></Field>
                <Field label={tr('databases.f.password')}>{pwField}</Field>
                <Field label={tr('databases.f.database')}><TextInput value={draft.database} onChange={(v) => set({ database: v })} placeholder={tr('databases.f.optional')} /></Field>
                {kind !== 'socket' ? <Field label={tr('databases.f.port')}><TextInput spellCheck={false} value={String(draft.port ?? '')} onChange={(v) => set({ port: v.replace(/\D/g, '').slice(0, 5) })} style={{ width: 100 }} /></Field> : null}
              </Box>
              {kind === 'ssh' ? (
                <Box title={tr('databases.box.ssh')}>
                  <Field label={tr('databases.f.sshHost')}><TextInput spellCheck={false} value={draft.ssh.host} onChange={(v) => setIn('ssh', { host: v.trim() })} /></Field>
                  <Field label={tr('databases.f.sshUser')}><TextInput spellCheck={false} value={draft.ssh.user} onChange={(v) => setIn('ssh', { user: v })} /></Field>
                  <Field label={tr('databases.f.sshKey')}>
                    <View style={{ flexDirection: 'row', gap: 8 }}>
                      <TextInput spellCheck={false} value={draft.ssh.key} onChange={(v) => setIn('ssh', { key: v })} placeholder="~/.ssh/id_ed25519" style={{ flex: 1 }} />
                      <Btn label={tr('databases.choose')} onClick={() => setSheet({ kind: 'pick', key: 'ssh' })} />
                    </View>
                  </Field>
                  <Field label={tr('databases.f.sshPort')}><TextInput spellCheck={false} value={String(draft.ssh.port ?? '')} onChange={(v) => setIn('ssh', { port: v.replace(/\D/g, '').slice(0, 5) })} style={{ width: 100 }} /></Field>
                  <Field label="">
                    {draft.ssh.hostKey ? (
                      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, flexWrap: 'wrap' }}>
                        <Text style={{ fontSize: 12, color: p.dim, textAlign: 'start' }}>{tr('databases.hostkey.known', { type: draft.ssh.hostKey.split(' ')[0] })}</Text>
                        <Btn small link label={tr('databases.hostkey.forget')} onClick={() => setIn('ssh', { hostKey: '' })} />
                      </View>
                    ) : <Text style={{ fontSize: 12, color: p.dim, textAlign: 'start' }}>{tr('databases.hostkey.firstTime')}</Text>}
                  </Field>
                </Box>
              ) : null}
              <View style={{ flexDirection: 'row', alignItems: 'center', gap: 18, paddingHorizontal: 4, flexWrap: 'wrap' }}>
                <Check on={tlsOn} onChange={(on) => setIn('tls', { mode: on ? 'required' : 'preferred' })} label={tr('databases.tls.require')} />
                <Check on={draft.tls.mode === 'verify'} onChange={(on) => setIn('tls', { mode: on ? 'verify' : tlsOn ? 'required' : 'preferred' })} label={tr('databases.tls.verify')} />
                <Check on={!!(draft.tls.cert || draft.tls.key)} onChange={(on) => (on ? setSheet({ kind: 'pick', key: 'cert' }) : setIn('tls', { cert: '', key: '' }))} label={tr('databases.tls.client')} />
              </View>
              {draft.tls.cert || draft.tls.key ? (
                <Box>
                  <Field label={tr('databases.f.cert')}><FileRow path={draft.tls.cert} onPick={() => setSheet({ kind: 'pick', key: 'cert' })} /></Field>
                  <Field label={tr('databases.f.key')}><FileRow path={draft.tls.key} onPick={() => setSheet({ kind: 'pick', key: 'key' })} /></Field>
                  <Field label={tr('databases.f.ca')}><FileRow path={draft.tls.ca} onPick={() => setSheet({ kind: 'pick', key: 'ca' })} onClear={draft.tls.ca ? () => setIn('tls', { ca: '' }) : null} /></Field>
                </Box>
              ) : null}
            </>
          )}

          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 18, paddingHorizontal: 4, flexWrap: 'wrap' }}>
            <Check on={!!draft.production} onChange={(on) => set({ production: on })} label={tr('databases.f.production')} />
            <Check on={!!draft.readOnly} onChange={(on) => set({ readOnly: on })} label={tr('databases.f.readOnly')} />
            {draft.trust ? <Text style={{ fontSize: 12, color: p.dim }}>{tr('databases.cert.trusted', { sha: `${draft.trust.slice(0, 8)}…` })}</Text> : null}
            {draft.trust ? <Btn small link label={tr('databases.cert.forget')} onClick={() => set({ trust: '' })} /> : null}
          </View>

          {status ? <Note kind={status.kind}>{status.text}</Note> : null}

          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, marginTop: 4, paddingHorizontal: 4 }}>
            {draft.quick
              ? <Btn link label={tr('databases.addToFavorites')} onClick={saveChanges} />
              : <Btn link label={tr('databases.saveChanges')} disabled={!dirty} onClick={saveChanges} />}
            <View style={{ flex: 1 }} />
            <Btn label={busy === 'test' ? tr('databases.testing') : tr('databases.test')} disabled={!!busy} onClick={test} />
            <Btn primary label={busy === 'connect' ? tr('databases.connecting') : tr('databases.connect')} disabled={!!busy} onClick={go} />
          </View>
        </View>
      </ScrollView>
      {side.narrow && side.shown ? <SidebarOverlay width={260} onClose={side.close}>{favorites}</SidebarOverlay> : null}

      {sheet?.kind === 'password' ? <PasswordSheet sheet={sheet} busy={busy === 'connect'} sec={sheetSec} onCancel={() => { wipe(); setSheet(null); }} onGo={(pw, keep) => connect(sheet.fav, pw, keep)} /> : null}
      {sheet?.kind === 'hostkey' ? <HostKeySheet sheet={sheet} onCancel={() => { wipe(); setSheet(null); }} onTrust={() => trustHost(sheet)} /> : null}
      {sheet?.kind === 'cert' ? <CertSheet sheet={sheet} onCancel={() => { wipe(); setSheet(null); }} onTrust={() => trust(sheet)} /> : null}
      {sheet?.kind === 'import' ? <ImportSheet files={sheet.files} onCancel={() => setSheet(null)} onImport={doImport} /> : null}
      {groupMenu ? <ContextMenu x={groupMenu.x} y={groupMenu.y} onClose={() => setGroupMenu(null)} items={[
        { label: tr('databases.fav.new'), onClick: () => newFavorite(groupMenu.group.id) },
        { label: tr('databases.group.rename'), onClick: () => setSheet({ kind: 'group', group: groupMenu.group, name: groupMenu.group.name || '' }) },
        { label: tr('databases.group.color'), submenu: [
          ...FAV_COLORS.map((c, i) => ({ label: tr(`databases.color.${i}`), checked: groupColor(groupMenu.group) === i, onClick: () => setGroupColor(groupMenu.group, i) })),
          '-',
          { label: tr('databases.color.none'), checked: groupColor(groupMenu.group) === null, onClick: () => setGroupColor(groupMenu.group, null) },
        ] },
        '-',
        { label: tr('databases.group.delete'), destructive: true, onClick: () => removeGroup(groupMenu.group) },
      ]} /> : null}
      {sheet?.kind === 'group' ? <GroupSheet sheet={sheet} onCancel={() => setSheet(null)} onSave={(name, color) => saveGroup(name, sheet.group, color)} /> : null}
      {sheet?.kind === 'delete' ? (
        <ConfirmDialog title={tr('databases.fav.deleteTitle', { name: sheet.fav.name })} detail={tr('databases.fav.deleteDetail')} destructive
          okLabel={tr('databases.fav.delete')} cancelLabel={tr('databases.cancel')} onOk={() => remove(sheet.fav)} onCancel={() => setSheet(null)} />
      ) : null}
      {sheet?.kind === 'pick' ? (
        <FilePicker title={tr(`databases.pick.${sheet.key}`)} onClose={() => setSheet(null)} onPick={(path) => {
          if (typeof path !== 'string') return;
          if (sheet.key === 'ssh') setIn('ssh', { key: path });
          else if (sheet.key === 'cert') { setIn('tls', { cert: path }); setSheet(draft.tls.key ? null : { kind: 'pick', key: 'key' }); return; }
          else setIn('tls', { [sheet.key]: path });
          setSheet(null);
        }} />
      ) : null}
    </View>
  );
}

function bannerText(list) {
  const total = list.reduce((n, f) => n + f.imp.favorites.length, 0);
  const first = list[0];
  const app = tr(`databases.import.${first.source}`);
  return first.disk ? tr('databases.import.foundDisk', { count: total, app, disk: first.disk }) : tr('databases.import.foundHome', { count: total, app });
}

function SideFav({ name, sub, color, icon, on, onClick, depth = 0 }) {
  const p = usePal();
  const [hover, setHover] = useState(false);
  return (
    <View onClick={onClick} onMouseEnter={() => setHover(true)} onMouseLeave={() => setHover(false)}
      style={{ flexDirection: 'row', alignItems: 'center', gap: 10, marginHorizontal: 8, marginVertical: 1, paddingLeft: 10 + depth * 14, paddingRight: 10, paddingVertical: sub ? 6 : 7, borderRadius: 7,
        backgroundColor: on ? p.accent : hover ? p.hover : 'transparent' }}>
      {icon || <Dot color={color} size={10} />}
      <View style={{ flex: 1, minWidth: 0 }}>
        <Text style={{ fontSize: 13, color: on ? '#fff' : p.text, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{name}</Text>
        {sub ? <Text style={{ fontSize: 11, color: on ? 'rgba(255,255,255,0.85)' : p.dim, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{sub}</Text> : null}
      </View>
    </View>
  );
}

// the mocks' segmented control (Standard / Socket / SSH / Cloud)
function Seg({ value, options, onChange }) {
  const p = usePal();
  return (
    <View style={{ flexDirection: 'row', backgroundColor: p.input, borderRadius: 8, padding: 2, gap: 2 }}>
      {options.map(([v, label]) => (
        <View key={v} onClick={() => onChange(v)} style={{ paddingHorizontal: 18, height: 28, justifyContent: 'center', borderRadius: 6, backgroundColor: value === v ? (p.dark ? '#4a4a52' : '#ffffff') : 'transparent' }}>
          <Text style={{ fontSize: 12.5, fontWeight: value === v ? 600 : 400, color: value === v ? p.text : p.dim }}>{label}</Text>
        </View>
      ))}
    </View>
  );
}

function RadioLabel({ on, label, disabled }) {
  const p = usePal();
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8, opacity: disabled ? 0.5 : 1 }}>
      <View style={{ width: 15, height: 15, borderRadius: 8, backgroundColor: on ? '#fff' : 'transparent', border: on ? `5px solid ${p.accent}` : `1.5px solid ${p.dim}` }} />
      <Text style={{ fontSize: 13, color: p.text }}>{label}</Text>
    </View>
  );
}

function FileRow({ path, onPick, onClear }) {
  const p = usePal();
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
      <Text style={{ flex: 1, fontSize: 12, fontFamily: MONO, color: path ? p.text : p.dim, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{path || tr('databases.f.none')}</Text>
      {onClear ? <Btn small label={tr('databases.clear')} onClick={onClear} /> : null}
      <Btn small label={tr('databases.choose')} onClick={onPick} />
    </View>
  );
}

// 🔑 next to a password field: what Databases kept for this favorite, and the Passwords entries whose host
// field or site is exactly the favorite's host (none for a socket), while the vault is unlocked
function PasswordsFill({ fav, onFill, field }) {
  return <AutofillButton app="databases" service={sqlPasswords.service(fav)} account={fav.user || ''} host={fav.type === 'socket' ? '' : fav.host || ''} onFill={onFill} field={field} />;
}

// sec: the window's own useLoginSecret for this sheet (what is typed here is used after the sheet is gone: a
// certificate or a host key to accept first, then the keyring)
function PasswordSheet({ sheet, busy, sec, onCancel, onGo }) {
  const p = usePal();
  const [keep, setKeep] = useState(sheet.keep !== false);
  const f = sheet.fav;
  return (
    <Sheet title={tr('databases.pw.title', { name: f.name })} onCancel={onCancel} width={440}
      actions={[<Btn key="c" label={tr('databases.cancel')} onClick={onCancel} />, <Btn key="g" primary disabled={busy} label={busy ? tr('databases.connecting') : tr('databases.connect')} onClick={() => onGo(sec.source(f.id), keep)} />]}>
      <Text style={{ fontSize: 12.5, color: p.dim, lineHeight: 1.4, textAlign: 'start' }}>
        {tr('databases.pw.detail', { user: f.user || '—', server: f.type === 'socket' ? f.socket : `${f.host}:${f.port}` })}
      </Text>
      {f.imported?.from ? <Text style={{ fontSize: 12, color: p.dim, lineHeight: 1.4, textAlign: 'start' }}>{tr('databases.pw.imported')}</Text> : null}
      <View style={{ flexDirection: 'row', gap: 8 }}>
        <PasswordField autoFocus field={sec.field} onSubmit={() => onGo(sec.source(f.id), keep)} placeholder={tr('databases.f.password')} style={{ flex: 1 }} />
        <PasswordsFill fav={f} field={sec.field} onFill={sec.onFill()} />
      </View>
      <Check on={keep} onChange={setKeep} label={tr('databases.pw.keepIn')} />
      {sheet.error ? <Note kind="bad">{sheet.error}</Note> : null}
    </Sheet>
  );
}

// the first connection through an SSH server: its key's fingerprint, as `ssh` asks "are you sure you want to continue connecting"
function HostKeySheet({ sheet, onCancel, onTrust }) {
  const p = usePal();
  const f = sheet.fav;
  return (
    <Sheet title={tr('databases.hostkey.title')} onCancel={onCancel} width={540}
      actions={[<Btn key="c" label={tr('databases.cancel')} onClick={onCancel} />, <Btn key="t" primary label={tr('databases.hostkey.trust')} onClick={onTrust} />]}>
      <Text style={{ fontSize: 12.5, color: p.text, lineHeight: 1.45, textAlign: 'start' }}>
        {tr('databases.hostkey.detail', { server: `${f.ssh.user}@${f.ssh.host}${Number(f.ssh.port) && Number(f.ssh.port) !== 22 ? `:${f.ssh.port}` : ''}`, name: f.name })}
      </Text>
      <Box>
        <Field label={tr('databases.hostkey.type')} labelWidth={90}><Text style={{ fontSize: 12, fontFamily: MONO, color: p.text, textAlign: 'start' }}>{String(sheet.ev.key || '').split(' ')[0]}</Text></Field>
        <Field label="SHA-256" labelWidth={90}><Text style={{ fontSize: 12, fontFamily: MONO, color: p.text, direction: 'ltr', textAlign: 'start' }}>{sheet.ev.sha256}</Text></Field>
      </Box>
      <Text style={{ fontSize: 12, color: p.dim, lineHeight: 1.4, textAlign: 'start' }}>{tr('databases.hostkey.hint')}</Text>
    </Sheet>
  );
}

function CertSheet({ sheet, onCancel, onTrust }) {
  const p = usePal();
  const ev = sheet.ev;
  const sha = String(ev.sha256 || '').toUpperCase().replace(/[^0-9A-F]/g, '');
  const groups = sha.match(/.{1,4}/g) || [];
  const lines = [];
  for (let i = 0; i < groups.length; i += 8) lines.push(groups.slice(i, i + 8).join(' '));
  return (
    <Sheet title={tr('databases.cert.title')} onCancel={onCancel} width={540}
      actions={[<Btn key="c" label={tr('databases.cancel')} onClick={onCancel} />, <Btn key="t" primary danger label={tr('databases.cert.trust')} onClick={onTrust} />]}>
      <Text style={{ fontSize: 12.5, color: p.text, lineHeight: 1.45, textAlign: 'start' }}>{tr('databases.cert.detail', { name: sheet.fav.name })}</Text>
      {ev.problem ? <Note kind="warn">{tr('databases.cert.problem', { problem: ev.problem })}</Note> : null}
      <Box>
        <Field label={tr('databases.cert.subject')} labelWidth={90}><Text style={{ fontSize: 12, color: p.text, textAlign: 'start' }}>{ev.subject || '—'}</Text></Field>
        <Field label={tr('databases.cert.issuer')} labelWidth={90}><Text style={{ fontSize: 12, color: p.text, textAlign: 'start' }}>{ev.issuer || '—'}</Text></Field>
        <Field label="SHA-256" labelWidth={90} top>
          <View style={{ direction: 'ltr' }}>{lines.map((l, i) => <Text key={i} style={{ fontSize: 12, fontFamily: MONO, color: p.text }}>{l}</Text>)}</View>
        </Field>
      </Box>
      <Text style={{ fontSize: 12, color: p.dim, lineHeight: 1.4, textAlign: 'start' }}>{tr('databases.cert.hint')}</Text>
    </Sheet>
  );
}

function ImportSheet({ files, onCancel, onImport }) {
  const p = usePal();
  const useful = files.filter((f) => f.imp && f.imp.favorites.length);
  return (
    <Sheet title={tr('databases.import.title')} onCancel={onCancel} width={560}
      actions={[<Btn key="c" label={useful.length ? tr('databases.cancel') : tr('databases.close')} onClick={onCancel} />,
        ...(useful.length ? [<Btn key="i" primary label={tr('databases.import.go')} onClick={() => onImport(useful)} />] : [])]}>
      {!files.length ? <Text style={{ fontSize: 12.5, color: p.dim, lineHeight: 1.4, textAlign: 'start' }}>{tr('databases.import.none')}</Text> : null}
      {files.map((f) => (
        <View key={f.path} style={{ flexDirection: 'row', alignItems: 'center', gap: 10, paddingVertical: 4 }}>
          <View style={{ flex: 1, minWidth: 0 }}>
            <Text style={{ fontSize: 13, color: p.text, textAlign: 'start' }}>{tr(`databases.import.${f.source}`)}{f.disk ? ` · ${f.disk}` : ` · ${tr('databases.import.home')}`}</Text>
            <Text style={{ fontSize: 11, color: p.dim, fontFamily: MONO, whiteSpace: 'nowrap', overflow: 'hidden', textAlign: 'start' }}>{f.path}</Text>
          </View>
          <Text style={{ fontSize: 12, color: f.error ? p.bad : p.dim, whiteSpace: 'nowrap' }}>
            {f.error ? tr(`databases.import.err.${f.error === 'binary' ? 'binary' : 'syntax'}`)
              : tr('databases.import.counts', { count: f.imp.favorites.length, skipped: f.imp.skipped })}
          </Text>
        </View>
      ))}
      {useful.length ? <Text style={{ fontSize: 12, color: p.dim, lineHeight: 1.4, textAlign: 'start' }}>{tr('databases.import.passwords')}</Text> : null}
    </Sheet>
  );
}

function GroupSheet({ sheet, onCancel, onSave }) {
  const p = usePal();
  const [name, setName] = useState(sheet.name || '');
  const [color, setColor] = useState(groupColor(sheet.group));
  const ok = name.trim().length > 0 && name.length <= 120;
  const done = () => ok && onSave(name.trim(), color);
  return (
    <Sheet title={sheet.group ? tr('databases.group.rename') : tr('databases.group.new')} onCancel={onCancel} width={400}
      actions={[<Btn key="c" label={tr('databases.cancel')} onClick={onCancel} />, <Btn key="s" primary disabled={!ok} label={tr('databases.save')} onClick={done} />]}>
      <TextInput autoFocus value={name} onChange={setName} onSubmit={done} placeholder={tr('databases.group.name')} />
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, marginTop: 12 }}>
        <Text style={{ fontSize: 12.5, color: p.dim }}>{tr('databases.group.color')}</Text>
        <ColorDots value={color} onPick={(i) => setColor((c) => (c === i ? null : i))} />
      </View>
    </Sheet>
  );
}

// the seven colors: the chosen one has a ring (a border: the engine draws one shadow, without spread); a second click
// on it takes it away
function ColorDots({ value, onPick }) {
  return (
    <View style={{ flexDirection: 'row', gap: 4, direction: 'ltr', alignItems: 'center' }}>
      {FAV_COLORS.map((c, i) => (
        <View key={c} onClick={() => onPick(i)} title={tr(`databases.color.${i}`)}
          style={{ width: 20, height: 20, borderRadius: 10, alignItems: 'center', justifyContent: 'center', border: `2px solid ${value === i ? c : 'transparent'}` }}>
          <View style={{ width: 12, height: 12, borderRadius: 6, backgroundColor: c }} />
        </View>
      ))}
    </View>
  );
}
