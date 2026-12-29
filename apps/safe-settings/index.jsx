// index.jsx — a safe's settings (docs/SAFE-SETTINGS.md): what opens it, when it closes, its file and its copies. One window for each safe, in the style of
// a machine's settings. Opened by openSafeSettings (sdk/safe.js) only: from the safe's menu in Files, the "i" in its status bar and Passwords.
//
// It is the person's: no AI agent sees or uses it (sdk/handsdeny.js), and what opens the safe or closes it is changed only at this computer, never from
// a remote desktop (safeChangeable): there the window says so and its buttons rest.
import { useEffect, useMemo, useState } from 'react';
import { View, ScrollView, SafeIcon, useAppWindow, useWindowState, useWindowPalette, useSafes, safes, safeParts, SafeSheets, safeMoves, safeChangeable, safeRefusesAgent, settingsShows, useStore,
  useUnsavedClose, useSidebar, SidebarToggle, SidebarOverlay, EmptyState, FilePicker, safeModel as M, safeSettingsModel as S, t as tr } from '@lordos/sdk';
import { SideRow, PaneHeader, Pill, Foot, Note, T } from './ui.jsx';
import { Ways } from './ways.jsx';
import { Closing, closingLine } from './closing.jsx';
import { File } from './file.jsx';
import { Care } from './care.jsx';
import { AddKey, WhatFor, ChangePassword, KeySheet, AskPin, RemoveWay, NewRecovery } from './sheets.jsx';
import { Assistant } from './assistant.jsx';

export const Icon = () => <SafeIcon size={64} />;
const ICONS = { ways: 'key', closing: 'clock', file: 'file', care: 'care' };

// is this computer's own person at it? asked again while the window is up: a viewer comes and goes
function useHere() {
  const [here, setHere] = useState(safeChangeable);
  useEffect(() => { const id = setInterval(() => setHere(safeChangeable()), 1500); return () => clearInterval(id); }, []);
  return here;
}

export default function SafeSettings() {
  const { id, args } = useAppWindow() || {};
  const p = useWindowPalette();
  const [path, setPath] = useWindowState('path', args?.path || '');
  const [page, setPage] = useWindowState('page', S.sectionOf(args?.section));
  const [round, setRound] = useState(0);
  const [info, failed, patch] = safeParts.useInfo(path, round);
  const [pick, setPick] = useState(null);                  // how it is to open, before it is begun
  const [draft, setDraft] = useState(null);                // when it is to close, before Save
  const [sheet, setSheet] = useState(null);
  const [note, setNote] = useState(''), [error, setError] = useState('');
  const [asked, setAsked] = useState(null);                // a sheet of sdk/safesheets.jsx: the new recovery key, what keeps it open
  const [folder, setFolder] = useState(null);              // the folder dialog: { title, start, pick(dir) }
  const [shutting, setShutting] = useState(false);
  const map = useSafes(), moved = useStore(safeMoves), here = useHere();
  const side = useSidebar(760, 'safe');
  const open = M.isOpenState(map[path]), name = M.safeName(path);
  useEffect(() => { settingsShows(id, path); return () => settingsShows(id, null); }, [id, path]);
  useEffect(() => { if (args?.section) { setPage(S.sectionOf(args.section)); setPick(null); } }, [args]);
  useEffect(() => { if (moved && moved.from === path) setPath(moved.to); }, [moved]);
  useEffect(() => { setError(''); }, [page]);
  const all = info?.ways || [];
  const ctx = useMemo(() => ({ path, name, info, all, ways: (ways) => patch({ ways }), reread: () => setRound((n) => n + 1), note: setNote, ask: setAsked }), [path, info]);
  const closing = info?.closing || M.CLOSING_DEFAULT;
  const changed = !!draft && !S.sameClosing(draft, closing);
  const save = () => {
    if (!safes.setClosing(path, draft)) { setError(safeParts.errText(safeChangeable() ? 'failed' : 'afar')); return false; }
    patch({ closing: draft }); setDraft(null); setError('');
    return true;
  };
  const guard = useUnsavedClose(() => changed, { name, onSave: save });
  if (safeRefusesAgent()) return <EmptyState icon={<Icon />} title={tr('safes.cfg.title')} />;
  if (!path || (!info && failed)) return <EmptyState icon={<Icon />} title={name || tr('safes.cfg.title')} hint={safeParts.errText(failed || 'missing')} />;
  const modes = S.modesFor({}, S.modeOf(all).mode);
  const mode = S.modeOf(all).mode;
  const hint = { ways: info ? tr(`safes.cfg.mode.${mode}.line`) : '', closing: info ? closingLine(closing) : '', file: tr('safes.cfg.file.line'), care: tr('safes.cfg.care.line') };
  const go = (s) => { setPage(s); if (side.narrow) side.close(); };
  const begin = (to) => { setPick(null); setNote(''); setSheet({ kind: 'to', to }); };
  const shut = () => {
    setShutting(true);
    safes.close(path).then(() => setShutting(false), (e) => { setShutting(false); if (e?.code === 'busy') setAsked({ kind: 'busy', path, }); else setError(safeParts.errText(e?.code)); });
  };
  const done = () => setSheet(null);
  const sidebar = (
    <View style={{ width: 250, ...(side.narrow ? { flex: 1 } : null), paddingHorizontal: 10, paddingVertical: 14, gap: 2, backgroundColor: p.dark ? 'rgba(255,255,255,0.03)' : 'rgba(0,0,0,0.025)', borderEndWidth: side.narrow ? 0 : 1, borderColor: p.line }}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10, paddingHorizontal: 8, paddingBottom: 12 }}>
        <SafeIcon size={36} open={open} />
        <View style={{ flex: 1, minWidth: 0 }}><T s={15} b style={{ whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' }}>{name}</T><T s={12} dim>{tr(open ? 'safes.state.open' : 'safes.state.closed')}</T></View>
      </View>
      {S.SECTIONS.map((s) => <SideRow key={s} icon={ICONS[s]} title={tr(`safes.cfg.${s}`)} detail={hint[s]} selected={s === page} dot={(s === 'ways' && pick) || (s === 'closing' && changed) ? tr('safes.cfg.unsaved') : undefined} onClick={() => go(s)} />)}
    </View>
  );
  const way = sheet?.way;
  return (
    <View style={{ flex: 1, flexDirection: 'row', backgroundColor: p.bg }}>
      {side.narrow ? null : sidebar}
      <View style={{ flex: 1, minWidth: 0, padding: side.narrow ? 16 : 22, gap: 16 }}>
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 10 }}>
          {side.narrow ? <SidebarToggle shown={side.shown} onClick={side.toggle} /> : null}
          <View style={{ flex: 1, minWidth: 0 }}><PaneHeader icon={ICONS[page]} title={tr(`safes.cfg.${page}`)} detail={hint[page]} /></View>
        </View>
        <ScrollView style={{ flex: 1 }} contentStyle={{ gap: 14 }}>
          {!here && (page === 'ways' || page === 'closing') ? <Note warn icon="lock" title={tr('safes.cfg.afar')}>{tr('safes.cfg.afarWhy')}</Note> : null}
          {note ? <Note warn icon="lock" actions={<Pill label={tr('files.close')} onClick={() => setNote('')} />}>{note}</Note> : null}
          {!info ? <safeParts.Waiting /> : page === 'closing' ? <Closing value={draft || closing} onChange={setDraft} locked={!here} />
            : page === 'file' ? <File ctx={ctx} open={open} onCloseSafe={shut} closing={shutting} onFolder={setFolder} />
              : page === 'care' ? <Care ctx={ctx} />
                : <Ways ctx={ctx} pick={pick} onPick={setPick} locked={!here} modes={modes} onSheet={(s) => { setNote(''); setSheet(s); }} />}
          <safeParts.Problem>{error}</safeParts.Problem>
        </ScrollView>
        {page === 'ways' && pick ? <Foot><Pill label={tr('files.cancel')} onClick={() => setPick(null)} /><Pill primary label={tr('safes.cfg.continue')} disabled={!here} onClick={() => begin(pick)} /></Foot>
          : page === 'closing' && changed ? <Foot><Pill label={tr('files.cancel')} onClick={() => setDraft(null)} /><Pill primary label={tr('safes.cfg.save')} disabled={!here} onClick={save} /></Foot> : null}
      </View>
      {side.narrow && side.shown ? <SidebarOverlay width={260} onClose={side.close}>{sidebar}</SidebarOverlay> : null}
      {!sheet ? null : sheet.kind === 'to' ? <Assistant key={sheet.to} ctx={ctx} to={sheet.to} onClose={done} />
        : sheet.kind === 'addKey' ? <AddKey ctx={ctx} onClose={done} />
          : sheet.kind === 'firstKey' || sheet.kind === 'firstPassword' ? <WhatFor ctx={ctx} kind={sheet.kind === 'firstKey' ? 'key' : 'password'} modes={modes} onClose={done} onPick={begin} />
            : sheet.kind === 'password' ? <ChangePassword ctx={ctx} way={way} onClose={done} />
              : sheet.kind === 'key' ? <KeySheet ctx={ctx} way={way} locked={!here} onClose={done} onPin={() => setSheet({ kind: 'pin', way })} onRemove={() => setSheet({ kind: 'remove', way })} />
                : sheet.kind === 'pin' ? <AskPin ctx={ctx} way={way} onClose={done} />
                  : sheet.kind === 'remove' ? <RemoveWay ctx={ctx} way={way} onClose={done} />
                    : <NewRecovery ctx={ctx} onClose={done} />}
      {asked ? <SafeSheets ask={asked} onAsk={setAsked} onMade={() => {}} onClosed={() => {}} onOpened={() => {}} /> : null}
      {folder ? <FilePicker mode="folder" cloud={false} finalPick title={folder.title} start={folder.start} onClose={() => setFolder(null)} onPick={(p) => { setFolder(null); folder.pick(Array.isArray(p) ? p[0] : p); }} /> : null}
      {guard}
    </View>
  );
}
