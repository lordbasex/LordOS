// splitpane.jsx — the split view's pieces on screen (apps/files/splitmodel.js has the data): the strip above each pane
// with its place, the active one marked, and the pane that doesn't have the keys. That pane lists its own place with
// Files' own icon or list view, read-only: a press anywhere in it makes it the active pane (Files swaps the two, and the
// item pressed is selected and can be dragged at once). Its folders and its background take drops, so files dragged
// from the active pane are copied or moved into it as anywhere else in Files (dnd.jsx). docs/FILES.md "Split view".
import { View, Text, useTheme, useStore, typeScale, spacing, t as tr } from '@lordos/sdk';
import { useMemo } from 'react';
import { IconView, ListView } from './views.jsx';
import { loadEntries, sortEntries, groupEntries } from './locations.js';
import { fsVersion, tagStore } from './ops.js';
import { archiveVersion } from './archive.js';
import { shownFileName } from './names.js';

// The strip over a pane: its place's name, bold and underlined in the accent colour while it is the active pane. A
// press on the other pane's strip makes it active. Text aligned to the start in every language.
export function PaneStrip({ title, detail, active, onPress }) {
  const t = useTheme();
  return (
    <View onMouseDown={active ? undefined : (ev) => { ev.stopPropagation?.(); onPress?.(); }}
      accessibilityRole="tab" accessibilityLabel={title} accessibilityState={{ selected: !!active }}
      style={{ height: 24, flexDirection: 'row', alignItems: 'center', gap: spacing.s, paddingHorizontal: spacing.m,
        backgroundColor: active ? (t.mode === 'dark' ? 'rgba(255,255,255,0.06)' : 'rgba(0,0,0,0.035)') : 'transparent',
        borderBottomWidth: 2, borderBottomColor: active ? t.accent : t.separator }}>
      <Text style={{ flex: 1, minWidth: 0, fontSize: typeScale.callout, fontWeight: active ? 600 : 400, color: active ? t.text : t.textDim,
        textAlign: 'start', whiteSpace: 'nowrap', overflow: 'hidden' }}>{title}</Text>
      {detail ? <Text style={{ fontSize: typeScale.caption, color: t.textDim, whiteSpace: 'nowrap', textAlign: 'end' }}>{detail}</Text> : null}
    </View>
  );
}

const NO_SET = new Set();
const noop = () => {};

// The pane without the keys. pane: its fields (splitmodel.js paneOf); sel: its selection (paths); onActivate(how):
// { select, ev } for an item pressed, { context: ev, select? } for a right click, {} for the empty space.
// remote(dir): the last listing of a slow folder (Files' rdirs), or null for a local one. side: the active pane's side
// (splitmodel.js), in the scroll key so a swap takes the kept offset again. scrollAt / onScrollAt: the offset its list
// opens at and the callback for a scroll (scrollmemo.js, slot OTHER, #407).
export function OtherPane({ pane, sel, dnd, hidden, safeTop = false, launcherApps, foldersFirst, showExtensions, columns, contentW, cut, remote, placeName, emptyText, onActivate, statOf, side, scrollAt, onScrollAt }) {
  const version = useStore(fsVersion);
  const tags = useStore(tagStore);
  const arcVer = useStore(archiveVersion);
  const loc = pane.loc;
  const sort = (loc.type === 'recent' || loc.type === 'trash') && !pane.sortChosen ? { by: 'date', desc: true } : pane.sort || { by: 'name', desc: false };
  const sortOpts = { statOf, foldersFirst };
  const r = loc.type === 'dir' ? remote(loc.path) : null;
  const entries = useMemo(() => {
    if (r) return (r.away ? [] : r.entries || []).filter((e) => hidden || !e.name.startsWith('.')).map((e) => ({ ...e, path: `${loc.path === '/' ? '' : loc.path}/${e.name}` }));
    // the Network page and a search are the active pane's own: shown empty here, with their name above
    if (loc.type === 'network' || loc.type === 'search') return [];
    try { return loadEntries(loc, { hidden, launcherApps, safeTop }); } catch (e) { return []; }
  }, [loc.type, loc.path, loc.color, loc.inner, hidden, safeTop, version, tags, arcVer, r && r.entries, r && r.away, launcherApps]);
  const groups = useMemo(() => groupEntries(sortEntries(entries, sort, sortOpts), pane.group || 'none', tr), [entries, sort.by, sort.desc, foldersFirst, pane.group]);
  const selected = useMemo(() => new Set(sel || []), [sel]);
  const ctx = {
    scrollKey: `other|${loc.type}|${loc.path || ''}|${loc.inner || ''}|${loc.color || ''}|${side || ''}`,
    // where this pane's list was left (scrollmemo.js, slot OTHER, #407): it comes back after a swap of the panes
    scrollAt: scrollAt || 0, onScrollAt,
    selected, cut: cut || NO_SET, renaming: null, dnd, hidden, expanded: NO_SET, showFolder: loc.type === 'recent' || loc.type === 'tag',
    emptyText: r && r.away ? tr('files.reach.gone', { name: placeName }) : r && !r.entries ? tr('files.loading') : emptyText,
    // a right press waits for its context menu event (fired on release over the same node: runtime/events.js)
    onItemDown: (e, ev) => { if (!ev.button) onActivate({ select: e.path, ev }); },
    onOpen: (e) => onActivate({ select: e.path, open: true }),
    onContext: (e, ev) => onActivate({ select: e.path, context: ev }),
    statOf, zoom: (pane.zoom && pane.zoom[pane.view === 'icons' ? 'icons' : 'list']) || 0, onZoomWheel: undefined,
    cloud: { on: false, status: {} }, cloudOnly: () => false, kidsOf: () => null, sortOpts, columns, contentW,
    onColumns: noop, onHeaderMenu: noop, shownName: (e) => shownFileName(e, showExtensions),
    onRenameChange: noop, onRenameCommit: noop, onRenameCancel: noop, onToggleExpand: noop,
    listOf: (dir) => (r ? [] : lord.fs.list(dir)),
    isDir: (p) => { try { return lord.fs.stat(p).dir; } catch (err) { return false; } },
    entryAt: () => null,
  };
  // the icon view stays the icon view; the list, columns and gallery are shown as the list (the columns' chain and the
  // gallery's preview belong to the active pane)
  return (
    <View style={{ flex: 1 }} onMouseDown={(ev) => { if (!ev.button) onActivate({}); }} onContextMenu={(ev) => onActivate({ context: ev })}
      {...(loc.type === 'dir' ? { dropPath: loc.path } : {})}>
      {pane.view === 'icons'
        ? <IconView groups={groups} ctx={ctx} />
        : <ListView groups={groups} ctx={ctx} sort={sort} onSort={noop} />}
    </View>
  );
}

