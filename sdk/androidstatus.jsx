// androidstatus.jsx — Android's item by the clock (LordOS-bridge docs/PHASES.md "Android lifecycle", approved
// 2026-12-07): an SDK status item (statusitems.js), so every theme that draws <StatusItems /> shows it, only while the
// person's Android runs or is paused. A still glyph, no timer of its own (androidsys.js already reads the state every
// few seconds while Android runs). Its menu: "Android is running · 812 MB" or "Android is paused", Stop Android (the
// person's own: an AI agent never presses it, handsFinal) and Android Settings.
import { createElement as h, useRef, useState } from 'react';
import { View, displayAt } from '@lordos/runtime';
import { useStore } from './store.js';
import { useTheme } from './theme.js';
import { t, formatNumber } from './i18n.js';
import { wm, windows } from './windows.js';
import { Overlay } from './layers.js';
import { ContextMenu } from './contextmenu.jsx';
import { registerStatusItem } from './statusitems.js';
import { trayMenuAt } from './traymodel.js';
import { androidSys, stopAndroid } from './androidsys.js';
import { itemState, isAndroidWindowId } from './androidsysmodel.js';
import { soundState } from './sound.js';

const boxOf = (ref) => { try { return ref.current ? lord.getLayout(ref.current.id) : null; } catch (e) { return null; } };

// 18 × 18: a robot's head (a half disc) with two eyes and two antennae, in the bar's colour; left to right in every
// language
function Glyph({ color, dim }) {
  const eye = (x) => h(View, { style: { position: 'absolute', left: x, top: 8, width: 2, height: 2, borderRadius: 1, backgroundColor: dim } });
  const ant = (x, deg) => h(View, { style: { position: 'absolute', left: x, top: 2, width: 1.5, height: 4, borderRadius: 1, backgroundColor: color, transform: `rotate(${deg}deg)` } });
  return h(View, { style: { width: 18, height: 18, direction: 'ltr' } },
    ant(5, -30), ant(11.5, 30),
    h(View, { style: { position: 'absolute', left: 2, top: 5, width: 14, height: 8, borderTopLeftRadius: 7, borderTopRightRadius: 7, backgroundColor: color } }),
    eye(5.5), eye(10.5),
    h(View, { style: { position: 'absolute', left: 2, top: 14, width: 14, height: 3, borderRadius: 1, backgroundColor: color } }));
}

function AndroidItem({ height, color }) {
  const th = useTheme();
  const st = useStore(androidSys);
  const [menu, setMenu] = useState(false);
  const btn = useRef(null), closed = useRef(0);
  const ws = useStore(windows), snd = useStore(soundState);
  // no Android window open while it runs: the item says so, or that Android is playing sound (LordOS's own sound state)
  const it = itemState(st, { windows: ws.filter((w) => isAndroidWindowId(w.args?.appId)).length, inputs: snd?.inputs });
  if (!it.shown) return null;
  const fg = color || th.text;
  const line = it.key === 'android.status.running' && it.memoryMiB
    ? t('android.status.runningMemory', { mb: formatNumber(it.memoryMiB, 0) }) : t(it.key);
  const dot = it.attention ? h(View, { style: { position: 'absolute', right: 2, top: Math.max(0, height / 2 - 10), width: 6, height: 6, borderRadius: 3, backgroundColor: th.accent } }) : null;
  const onClick = (e) => { e?.stopPropagation?.(); if (Date.now() - closed.current > 300) setMenu(true); };
  const box = menu ? boxOf(btn) : null;
  const d = box ? displayAt(box[0] + box[2] / 2, box[1] + box[3] / 2) : null;
  const at = box && d ? trayMenuAt(box, d) : null;
  const items = [
    { label: line, disabled: true },
    '-',
    { label: t('android.status.stop'), final: true, disabled: st.busy === 'stopping', onClick: () => { stopAndroid().catch(() => {}); } },
    '-',
    { label: t('android.status.settings'), onClick: () => wm.open('settings', { args: { section: 'android', nonce: Date.now() } }) },
  ];
  return h(View, {
    ref: btn, onClick, focusable: true, title: line, accessibilityLabel: line, accessibilityRole: 'button',
    style: { height, width: 24, alignItems: 'center', justifyContent: 'center', opacity: st.frozen ? 0.55 : 1 },
  },
  h(Glyph, { color: fg, dim: th.bar || th.bg || '#000' }), dot,
  at ? h(Overlay, { anchor: btn }, h(View, { style: at.frame }, h(ContextMenu, { x: at.x, y: at.y, bounds: at.bounds, items, onClose: () => { closed.current = Date.now(); setMenu(false); } }))) : null);
}

export function registerAndroidStatus() { registerStatusItem('android', AndroidItem, 4.4); }
