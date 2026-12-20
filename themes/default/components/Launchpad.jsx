// App launcher ("Apps"): all apps in full screen, with keyboard search.
// An app is pinned to the Dock by dragging it onto the Dock (the launcher steps aside as soon as the
// drag starts, and the app lands where it is dropped) or with a right click → Keep in Dock. It works
// the same for LordOS apps, .lpk packages and Linux apps (sdk/dock.js).
import { View, Text, TextInput, ScrollView, screen, t as tr, appName, refreshApps, APP_CATEGORIES, appCategory, dock, dockIdOf, useStore, settings,
  beginDockDrag, dockDragJustEnded, launcherSections, appMatchesQuery } from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import { Menu } from './Menu.jsx';
import * as SDK from '@lordos/sdk';
// (LordOS Hands) an app only the person opens: its tile is final for an AI agent (LordOS refuses the launch anyway; an
// older LordOS without appPersonOnly marks nothing)
const personOnly = (id) => { try { return typeof SDK.appPersonOnly === 'function' && !!SDK.appPersonOnly(id); } catch (e) { return false; } };
// and the reason LordOS gives the agent's press (what open_app says), not the final step's own
const personOnlyWhy = (id) => { try { return typeof SDK.appPersonOnlyWhy === 'function' ? SDK.appPersonOnlyWhy(id) : undefined; } catch (e) { return undefined; } };

const COLS = 6, CELL = 130, ICON = 72;
const chunk = (l) => { const out = []; for (let i = 0; i < l.length; i += COLS) out.push(l.slice(i, i + COLS)); return out; };

// area: the display it covers (the main one; global coordinates)
export function Launchpad({ t, apps, onOpen, onClose, area = { x: 0, y: 0, w: screen.width, h: screen.height } }) {
  useEffect(refreshApps, []);
  const A = useRef(area);
  A.current = area;
  const [query, setQuery] = useState('');
  const [cat, setCat] = useState(null);                      // null: all
  const q = query.trim().toLowerCase();
  // its name in the person's language and in English, its id and the catalogs' words for it ("correo" finds Mail in
  // Spanish; sdk/appsearchmodel.js, the same as the system search)
  const match = (a) => appMatchesQuery(a, q);
  const present = APP_CATEGORIES.filter((c) => apps.some((a) => appCategory(a) === c));
  const list = apps.filter((a) => (!q || match(a)) && (q || !cat || appCategory(a) === cat));
  // all of them, no search and no chip: the person's apps, then the Android apps under their own heading (LordOS-bridge
  // docs/ANDROID.md §3.1, mockup 3; the SDK already lists them last)
  const parts = !q && !cat ? launcherSections(list) : null;
  const rows = chunk(parts ? parts.apps : list);
  const droidRows = parts ? chunk(parts.android) : [];
  const open = (id) => { onClose(); onOpen(id); };
  useStore(settings, (s) => s.dockPinned);                   // «Keep in Dock» changes immediately
  const [ctx, setCtx] = useState(null);                       // { app, x, y }

  return (
    <View onClick={onClose} style={{
      position: 'absolute', left: area.x, top: area.y, width: area.w, height: area.h, alignItems: 'center',
      backgroundColor: t.effects ? 'rgba(10,10,16,0.35)' : 'rgba(18,18,24,0.94)', backdropFilter: `blur(${t.effects ? 32 : 0}px)`,
    }}>
      <View onClick={(e) => e.stopPropagation()} style={{ marginTop: 48, width: 260 }}>
        <TextInput value={query} onChange={setQuery} placeholder={tr('shell.launchpad.search')} autoFocus
          onSubmit={() => list[0] && open(list[0].id)} onCancel={onClose}
          style={{ backgroundColor: 'rgba(255,255,255,0.14)', border: '1px solid rgba(255,255,255,0.22)' }} />
      </View>
      {!q && (
        <View onClick={(e) => e.stopPropagation()} style={{ marginTop: 22, flexDirection: 'row', gap: 6 }}>
          {[null, ...present].map((c) => (
            <View key={c || 'all'} onClick={() => setCat(c)} style={{ paddingHorizontal: 12, paddingVertical: 5, borderRadius: 14,
              backgroundColor: c === cat ? 'rgba(255,255,255,0.32)' : 'rgba(255,255,255,0.1)' }}>
              <Text style={{ fontSize: 12, fontWeight: 600, color: '#fff' }}>{c ? tr(`shell.category.${c}`) : tr('shell.category.all')}</Text>
            </View>
          ))}
        </View>
      )}
      <ScrollView onClick={(e) => e.stopPropagation()} style={{ marginTop: q ? 40 : 14, height: area.h - 190, width: Math.min(COLS * CELL, area.w - 20) }}>
      <View style={{ gap: 26, paddingVertical: 16 }}>
        {[...rows.map((row, r) => ['a', r, row]), ...(droidRows.length ? [['h', 0, null]] : []), ...droidRows.map((row, r) => ['d', r, row])].map(([part, r, row]) => (part === 'h'
          ? <Text key="android" style={{ fontSize: 15, fontWeight: 700, color: 'rgba(255,255,255,0.75)', textAlign: 'start', paddingHorizontal: 12, marginBottom: -12 }}>{tr('shell.category.Android')}</Text>
          : (
          <View key={`${part}${r}`} style={{ flexDirection: 'row' }}>
            {row.map((a) => (
              <View key={a.id} handsSelected={!!list[0] && list[0].id === a.id} handsFinal={personOnly(a.id) || undefined} handsFinalWhy={personOnlyWhy(a.id)} onClick={(e) => { e.stopPropagation(); if (!dockDragJustEnded()) open(a.id); }}
                onMouseDown={(e) => { if (!e.button && dockIdOf(a)) beginDockDrag({ id: dockIdOf(a), Icon: a.Icon, x: e.x, y: e.y, source: 'launcher', onStart: onClose }); }}
                onContextMenu={(e) => { e.stopPropagation(); setCtx({ app: a, x: e.x, y: e.y }); }}
                style={{ width: CELL, alignItems: 'center', gap: 10 }}>
                <a.Icon size={ICON} />
                {/* a name wider than its cell ends with "…" instead of being cut mid-letter ("Información del sist") */}
                <Text style={{ fontSize: 13, fontWeight: 500, color: '#fff', whiteSpace: 'nowrap', maxWidth: CELL - 10, overflow: 'hidden', textOverflow: 'ellipsis' }}>{appName(a)}</Text>
              </View>
            ))}
          </View>
        )))}
        {list.length === 0 && <Text style={{ fontSize: 14, color: 'rgba(255,255,255,0.7)', textAlign: 'center' }}>{tr('shell.launchpad.empty')}</Text>}
      </View>
      </ScrollView>
      {ctx && (
        <Menu x={ctx.x} y={ctx.y} onClose={() => setCtx(null)} items={[
          { label: tr('shell.dock.open'), onClick: () => open(ctx.app.id) },
          ...(dockIdOf(ctx.app) ? [{ label: tr('shell.dock.keep'), checked: dock.isPinned(ctx.app), disabled: dock.isPinned(ctx.app) && !dock.canRemove(ctx.app),
            onClick: () => (dock.isPinned(ctx.app) ? dock.unpin(ctx.app) : dock.pin(ctx.app)) }] : []),
        ]} />
      )}
    </View>
  );
}
