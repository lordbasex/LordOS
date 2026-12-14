// windowmenuui.jsx — (0.8.9.6.3) what the SDK draws for the window menu itself (sdk/windowmenu.js):
//
//   <WindowMenuFallback />  Alt+Space in a theme that doesn't declare "windowMenu", on a window with the theme's frame:
//                           the SDK's menu (sdk/contextmenu.jsx, with its submenus and keys) at the start of the title
//                           bar, so Alt+Space works in every theme (sdk/windowmenumodel.js windowMenuRoute)
//   <KeyMoveOverlay />      the window menu's Move and Size from the keyboard: while it shows, the arrows move the
//                           window (or its end and bottom edges), Shift for small steps; Enter or a click keeps it,
//                           Escape puts it back. A short line at the window's centre says so.
// Both are in the popover layer of startShell's root (sdk/index.js LocaleRoot).
import { useEffect, useRef } from 'react';
import { View, Text, addListener, displayAt, holdKeyboard } from '@lordos/runtime';
import { useStore } from './store.js';
import { useTheme } from './theme.js';
import { t } from './i18n.js';
import { wm, getApp, workAreaOf } from './windows.js';
import { ContextMenu } from './contextmenu.jsx';
import { takeTextFocus, releaseTextFocus, focusToken, restoreFocus, textFocusOwner } from './components.jsx';
import { sdkWindowMenu, systemMenuItems, keyMove } from './windowmenu.js';
import { keyStep } from './windowmenumodel.js';

export function WindowMenuFallback() {
  const m = useStore(sdkWindowMenu);
  useEffect(() => (m ? holdKeyboard() : undefined), [m]);
  if (!m || !wm.get(m.id)) return null;
  const d = displayAt(m.x, m.y);
  const close = () => sdkWindowMenu.set(null);
  return (
    <ContextMenu key={`${m.id}|${m.x}|${m.y}`} x={m.x} y={m.y} items={systemMenuItems(m.id, { flavor: 'windows' })} onClose={close}
      bounds={{ left: d.x, top: d.y, w: d.x + d.w, h: d.y + d.h }} />
  );
}

export function KeyMoveOverlay() {
  const k = useStore(keyMove);
  const th = useTheme();
  const st = useRef(null);
  st.current = k;
  useEffect(() => {
    if (!k) return undefined;
    const release = holdKeyboard();
    const prev = focusToken();
    const tok = {};
    const end = (back) => {
      const cur = st.current;
      if (back && cur && wm.get(cur.id)) wm.setFrame(cur.id, cur.start);
      keyMove.set(null);
    };
    const onKey = (e) => {
      const cur = st.current;
      const w = cur ? wm.get(cur.id) : null;
      if (!w) { end(false); return; }
      if (e.key === 'Enter' || e.key === ' ' || e.key === 'Space') { end(false); return; }
      if (e.key === 'Escape') { end(true); return; }
      const f = wm.frame(w);
      const next = keyStep(f, cur.mode, e.key, !!e.shift, workAreaOf(displayAt(f.x + f.w / 2, f.y + 8)), getApp(w.app)?.minSize);
      if (next !== f) wm.setFrame(cur.id, next);
    };
    takeTextFocus(tok, onKey);
    const offPtr = addListener('pointerdown', () => end(false));
    return () => { offPtr(); const mine = textFocusOwner() === tok; releaseTextFocus(tok); if (mine) restoreFocus(prev); release(); };
  }, [k?.id, k?.mode]);
  if (!k) return null;
  const w = wm.get(k.id);
  if (!w) return null;
  const f = wm.frame(w);
  const W = 360;
  return (
    <View handsPopup="panel" style={{ position: 'absolute', left: Math.round(f.x + f.w / 2 - W / 2), top: Math.round(f.y + f.h / 2 - 22), width: W, pointerEvents: 'none',
      paddingVertical: 10, paddingHorizontal: 14, borderRadius: 10, backgroundColor: th.mode === 'dark' ? 'rgba(30,30,34,0.92)' : 'rgba(255,255,255,0.95)',
      border: `1px solid ${th.separator}`, boxShadow: '0 10px 30px rgba(0,0,0,0.35)' }}>
      <Text style={{ fontSize: 12.5, color: th.text, textAlign: 'center' }}>{t(k.mode === 'size' ? 'shell.window.keySize' : 'shell.window.keyMove')}</Text>
    </View>
  );
}
