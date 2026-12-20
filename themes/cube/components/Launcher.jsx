// Every app, opened from the reef's shell (or F4, or ❖ alone): a deep-water veil with round glass "bubble" tiles, a
// search field and the categories. A right click keeps an app in the reef ("Keep in Dock": the reef is the SDK's Dock
// list, sdk/dock.js). Type to search; Enter opens the first, Esc closes.
import { View, Text, TextInput, ScrollView, t as tr, appName, refreshApps, APP_CATEGORIES, appCategory, dock, dockIdOf, useStore, settings } from '@lordos/sdk';
import { useEffect, useState } from 'react';
import { Menu } from './Menu.jsx';
import * as SDK from '@lordos/sdk';
// (LordOS Hands) an app only the person opens: its tile is final for an AI agent (LordOS refuses the launch anyway; an
// older LordOS without appPersonOnly marks nothing)
const personOnly = (id) => { try { return typeof SDK.appPersonOnly === 'function' && !!SDK.appPersonOnly(id); } catch (e) { return false; } };
// and the reason LordOS gives the agent's press (what open_app says), not the final step's own
const personOnlyWhy = (id) => { try { return typeof SDK.appPersonOnlyWhy === 'function' ? SDK.appPersonOnlyWhy(id) : undefined; } catch (e) { return undefined; } };

const CELL = 124, BUBBLE = 84, ICON = 56;

export function Launcher({ t, apps, onOpen, onClose, area }) {
  useEffect(refreshApps, []);
  const [query, setQuery] = useState('');
  const [cat, setCat] = useState(null);
  const q = query.trim().toLowerCase();
  // the SDK's match (its name in the person's language and in English, its id and the catalogs' words for it: "correo"
  // finds Mail in Spanish); an older LordOS without it: the texts it shows
  const match = typeof SDK.appMatchesQuery === 'function' ? (a) => SDK.appMatchesQuery(a, q)
    : (a) => [appName(a), a.name, a.id, a.genericName, a.keywords, a.comment].some((v) => v && String(v).toLowerCase().includes(q));
  const present = APP_CATEGORIES.filter((c) => apps.some((a) => appCategory(a) === c));
  const list = apps.filter((a) => (!q || match(a)) && (q || !cat || appCategory(a) === cat));
  const cols = Math.max(3, Math.min(7, Math.floor((area.w - 80) / CELL)));
  const rows = [];
  for (let i = 0; i < list.length; i += cols) rows.push(list.slice(i, i + cols));
  const open = (id) => { onClose(); onOpen(id); };
  useStore(settings, (s) => s.dockPinned);
  const [ctx, setCtx] = useState(null);
  const dark = t.mode === 'dark';
  const ink = dark ? '#e8fbff' : '#06303a';
  return (
    <View onClick={onClose} style={{
      position: 'absolute', left: area.x, top: area.y, width: area.w, height: area.h, alignItems: 'center',
      backgroundColor: dark ? (t.effects ? 'rgba(2,14,20,0.62)' : 'rgba(4,19,28,0.96)') : (t.effects ? 'rgba(220,244,248,0.6)' : 'rgba(232,247,250,0.97)'),
      backdropFilter: `blur(${t.effects ? 28 : 0}px)`,
    }}>
      <View onClick={(e) => e.stopPropagation()} style={{ marginTop: 64, width: 300 }}>
        <TextInput value={query} onChange={setQuery} placeholder={tr('shell.launchpad.search')} autoFocus
          onSubmit={() => list[0] && open(list[0].id)} onCancel={onClose}
          style={{ borderRadius: 18, backgroundColor: t.menuBg, border: `1px solid ${t.pillEdge}` }} />
      </View>
      {!q && (
        <View onClick={(e) => e.stopPropagation()} style={{ marginTop: 20, flexDirection: 'row', flexWrap: 'wrap', justifyContent: 'center', gap: 6, maxWidth: area.w - 40 }}>
          {[null, ...present].map((c) => (
            <View key={c || 'all'} onClick={() => setCat(c)} style={{ paddingHorizontal: 12, paddingVertical: 5, borderRadius: 14,
              backgroundColor: c === cat ? t.aqua : t.menuBg, border: `1px solid ${c === cat ? t.aqua : t.pillEdge}` }}>
              <Text style={{ fontSize: 12, fontWeight: 600, color: c === cat ? '#032029' : ink }}>{c ? tr(`shell.category.${c}`) : tr('shell.category.all')}</Text>
            </View>
          ))}
        </View>
      )}
      <ScrollView onClick={(e) => e.stopPropagation()} style={{ marginTop: q ? 36 : 14, height: area.h - 200, width: Math.min(cols * CELL, area.w - 20) }}>
        <View style={{ gap: 22, paddingVertical: 16 }}>
          {rows.map((row, r) => (
            <View key={r} style={{ flexDirection: 'row' }}>
              {row.map((a) => (
                <View key={a.id} handsSelected={!!list[0] && list[0].id === a.id} handsFinal={personOnly(a.id) || undefined} handsFinalWhy={personOnlyWhy(a.id)} onClick={(e) => { e.stopPropagation(); open(a.id); }}
                  onContextMenu={(e) => { e.stopPropagation(); setCtx({ app: a, x: e.x, y: e.y }); }}
                  style={{ width: CELL, alignItems: 'center', gap: 8 }}>
                  <View style={{ width: BUBBLE, height: BUBBLE, borderRadius: BUBBLE / 2, alignItems: 'center', justifyContent: 'center',
                    backgroundColor: dark ? 'rgba(63,214,224,0.08)' : 'rgba(255,255,255,0.55)', border: `1px solid ${t.pillEdge}` }}>
                    <a.Icon size={ICON} />
                  </View>
                  <Text style={{ fontSize: 13, fontWeight: 500, color: ink, whiteSpace: 'nowrap', maxWidth: CELL - 10, overflow: 'hidden', textOverflow: 'ellipsis' }}>{appName(a)}</Text>
                </View>
              ))}
            </View>
          ))}
          {list.length === 0 && <Text style={{ fontSize: 14, color: t.textDim, textAlign: 'center' }}>{tr('shell.launchpad.empty')}</Text>}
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
