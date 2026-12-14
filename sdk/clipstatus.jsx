// clipstatus.jsx — the clipboard history's icon by the clock (GitHub #288), an SDK status item (statusitems.js), so
// every theme that draws <StatusItems /> shows it: Flow's menu bar, the Classic and Luna taskbars, Workspaces' top band
// and any community theme that draws them. It is OFF until the person turns it on (Settings → Clipboard, or Settings →
// Desktop & Dock → Menu Bar / Taskbar; both write settings.menuBar.clipboard, clipboardpanelmodel.js clipItemState):
// with it off the item draws nothing and nothing else changes. It is a still glyph with no timer and reads nothing until
// it is used.
//
//   click        the quick history panel (❖V) next to the icon (openClipboardPanel('quick', { near }))
//   right click  Open Full History (❖⇧V) · Clear History… (asks first; pinned entries stay, as the full panel's
//                Clear all) · Clipboard Settings…
//
// A dot on the icon means the history is not being saved (Settings → Clipboard → Save history off: memory only), so
// that state shows at a glance. The clipboard has no pause of its own, so the menu offers no Pause.
import { createElement as h, useEffect, useRef, useState } from 'react';
import { View, Text, addListener, displayAt } from '@lordos/runtime';
import { useStore } from './store.js';
import { settings } from './settings.js';
import { useTheme } from './theme.js';
import { t } from './i18n.js';
import { wm } from './windows.js';
import { Overlay } from './layers.js';
import { ContextMenu } from './contextmenu.jsx';
import { Button } from './components.jsx';
import { registerStatusItem, statusPanelAt } from './statusitems.js';
import { trayMenuAt } from './traymodel.js';
import { clipItemState } from './clipboardpanelmodel.js';
import { clipboard, openClipboardPanel } from './clipboard.js';

const boxOf = (ref) => { try { return ref.current ? lord.getLayout(ref.current.id) : null; } catch (e) { return null; } };

// The glyph, drawn with views in the bar's colour: a board with its clip on top.
function Glyph({ color }) {
  return h(View, { style: { width: 14, height: 16, alignItems: 'center' } },
    h(View, { style: { position: 'absolute', top: 2, left: 1, width: 12, height: 14, borderRadius: 2.5, border: `1.5px solid ${color}` } }),
    h(View, { style: { position: 'absolute', top: 0, left: 4, width: 6, height: 4, borderRadius: 1.5, backgroundColor: color } }),
    h(View, { style: { position: 'absolute', top: 7, left: 4, width: 6, height: 1.5, borderRadius: 1, backgroundColor: color, opacity: 0.8 } }),
    h(View, { style: { position: 'absolute', top: 10, left: 4, width: 4, height: 1.5, borderRadius: 1, backgroundColor: color, opacity: 0.8 } }));
}

function ClearAsk({ th, onClose }) {
  return h(View, { style: { width: 300, padding: 16, gap: 8, borderRadius: 14, backgroundColor: th.windowBg, border: `1px solid ${th.separator}`,
    boxShadow: '0 16px 40px rgba(0,0,0,0.45)' } },
  h(Text, { style: { fontSize: 14, fontWeight: 700, color: th.text, textAlign: 'start' } }, t('shell.clipboard.item.clearAsk')),
  h(Text, { style: { fontSize: 12, color: th.textDim, textAlign: 'start' } }, t('shell.clipboard.item.clearDetail')),
  h(View, { style: { flexDirection: 'row', justifyContent: 'flex-end', gap: 8, marginTop: 4 } },
    h(Button, { small: true, label: t('shell.clipboard.item.cancel'), onClick: onClose }),
    h(Button, { small: true, destructive: true, label: t('shell.clipboard.item.clearConfirm'), onClick: () => { clipboard.clear({ keepPinned: true }); onClose(); } })));
}

function ClipboardItem({ height, color }) {
  const th = useTheme();
  const all = useStore(settings);
  const st = clipItemState(all);
  const [menu, setMenu] = useState(false);
  const [ask, setAsk] = useState(false);
  const btn = useRef(null), askBox = useRef(null);
  useEffect(() => {
    if (!ask) return undefined;
    return addListener('pointerdown', (e) => {
      const inside = (n) => { if (!n) return false; const [x, y, w, hh] = lord.getLayout(n.id); return e.x >= x && e.x <= x + w && e.y >= y && e.y <= y + hh; };
      if (!inside(askBox.current) && !inside(btn.current)) setAsk(false);
    });
  }, [ask]);
  if (!st.shown) return null;
  const fg = color || th.text;
  // the click stays on the icon: a bar that opens its own panel on a click (Luna's tray) doesn't open it too
  const onClick = (e) => {
    e?.stopPropagation?.();
    setMenu(false); setAsk(false);
    const box = boxOf(btn);
    openClipboardPanel('quick', box ? { near: box } : undefined);
  };
  const onContextMenu = (e) => { e?.stopPropagation?.(); setAsk(false); setMenu(true); };
  const box = menu ? boxOf(btn) : null;
  const d = box ? displayAt(box[0] + box[2] / 2, box[1] + box[3] / 2) : null;
  const at = box && d ? trayMenuAt(box, d) : null;
  const items = [
    { label: t('shell.clipboard.item.openFull'), hint: '❖⇧V', onClick: () => openClipboardPanel('full') },
    { label: t('shell.clipboard.item.clear'), onClick: () => setAsk(true) },
    '-',
    { label: t('shell.clipboard.item.settings'), onClick: () => wm.open('settings', { args: { section: 'clipboard', nonce: Date.now() } }) },
  ];
  return h(View, {
    ref: btn, onClick, onContextMenu, focusable: true,
    accessibilityLabel: st.saved ? t('shell.clipboard.item.label') : t('shell.clipboard.item.notSaved'),
    style: { height, width: 26, alignItems: 'center', justifyContent: 'center' },
  },
  h(Glyph, { color: fg }),
  // the history is not being saved (memory only): a dot, the way a tray icon shows it needs attention
  st.saved ? null : h(View, { style: { position: 'absolute', right: 3, top: Math.max(1, (height - 16) / 2 - 1), width: 7, height: 7, borderRadius: 4,
    backgroundColor: '#ff9f0a', border: '1px solid rgba(0,0,0,0.35)' } }),
  at ? h(Overlay, { panel: true, anchor: btn }, h(View, { style: at.frame }, h(ContextMenu, { x: at.x, y: at.y, bounds: at.bounds, items, onClose: () => setMenu(false) }))) : null,
  ask ? h(Overlay, { panel: true, anchor: btn }, h(View, { ref: askBox, style: statusPanelAt(btn) }, h(ClearAsk, { th, onClose: () => setAsk(false) }))) : null);
}

let started = false;
export function startClipboardStatus() {
  if (started) return;
  started = true;
  registerStatusItem('clipboard', ClipboardItem, 4.2);
}
