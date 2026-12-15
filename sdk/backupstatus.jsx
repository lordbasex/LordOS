// backupstatus.jsx — Backups' item by the clock (0.8.10), like Time Machine's: an SDK status item (statusitems.js), so
// every theme that draws <StatusItems /> shows it (Flow's menu bar, the Classic and Luna taskbars, Workspaces' top band
// and any community theme that draws them), in the colour that bar gives its items. It is OFF until the person turns it
// on (Backups → Settings → Show in the menu bar, or Settings → Desktop & Dock → Menu Bar; both write
// settings.menuBar.backup). It reads only the status Backups already pushes (sdk/backup.js, __lordBackup): no new call.
//
//   glyph   a clock inside a circular arrow, the Backups icon's idea, drawn with views in the bar's colour. Still when
//           idle; while a backup copies only the arrow turns (lord.setStyle on its one node, so only that small box is
//           repainted, with no React render per frame); with Reduce motion it breathes slowly instead. No timer at all
//           when nothing is copying. An orange "!" badge when the last backup failed, the disk is not connected or
//           encrypted backups wait for the passphrase (the cloud item's badge).
//   click   a menu: what Backups is doing ("Backing Up… 42 %", "Last backup: today at 05:45"), "Next: …", Back Up Now or
//           Stop Backing Up, Open Backups. Back Up Now and Stop are the person's own (handsFinal): an agent (Hands) never
//           presses them, as in the app's window.
import { createElement as h, useEffect, useRef, useState } from 'react';
import { View, Text, displayAt } from '@lordos/runtime';
import { useStore } from './store.js';
import { settings } from './settings.js';
import { useTheme } from './theme.js';
import { t, formatDate, formatTime, formatNumber } from './i18n.js';
import { wm, getApp } from './windows.js';
import { Overlay } from './layers.js';
import { ContextMenu } from './contextmenu.jsx';
import { registerStatusItem } from './statusitems.js';
import { trayMenuAt } from './traymodel.js';
import { backup, backupStatus } from './backup.js';
import { backupItemState, backupMenu, spinAngle, pulseOpacity, motionOf, FRAME_MS } from './backupstatusmodel.js';

const boxOf = (ref) => { try { return ref.current ? lord.getLayout(ref.current.id) : null; } catch (e) { return null; } };

// "today at 05:45", else the short date and the time (the app's own wording, apps/backup)
const whenText = (sec) => {
  const d = new Date(sec * 1000);
  return d.toDateString() === new Date().toDateString() ? t('backup.todayAt', { time: formatTime(d) }) : `${formatDate(d, 'short')} ${formatTime(d)}`;
};
const lineText = (l) => t(l.key, { ...(l.vars || {}), ...(l.vars && l.vars.pct != null ? { pct: formatNumber(l.vars.pct, 0) } : null),
  ...(l.when ? { when: whenText(l.when) } : null) });

// The glyph, 20 × 20, drawn left to right in any language: the arrow (an arc open from 9 to 12 o'clock with its head at 9,
// pointing back) on its own node, `rotor`, which is all the animation touches; the clock's hands stay still on top.
// The rotor is PAD larger on each side than what it draws, so its repainted box holds the arrow's softened edge at every
// angle (tight around the drawing, LORD_PAINT_VERIFY found more turned frames with a pixel one level off).
const G = 20, BW = 1.5, PAD = 3;
function Glyph({ color, rotor }) {
  const arm = (deg) => h(View, { style: { position: 'absolute', left: PAD + 2.75, top: PAD + 11.75 - BW / 2, width: 3.8, height: BW, borderRadius: BW / 2,
    backgroundColor: color, transform: `rotate(${deg}deg)`, transformOrigin: 'left center' } });
  return h(View, { style: { width: G, height: G, direction: 'ltr' } },
    h(View, { ref: rotor, style: { position: 'absolute', left: -PAD, top: -PAD, width: G + 2 * PAD, height: G + 2 * PAD } },
      h(View, { style: { position: 'absolute', left: PAD + 2, top: PAD + 2, width: 16, height: 16, borderRadius: 8, border: `${BW}px solid ${color}`,
        borderLeftColor: 'transparent', transform: 'rotate(45deg)' } }),
      arm(-135), arm(-45)),
    h(View, { style: { position: 'absolute', left: 10 - BW / 2, top: 5, width: BW, height: 5.75, borderRadius: BW / 2, backgroundColor: color } }),
    h(View, { style: { position: 'absolute', left: 10 - BW / 2, top: 10 - BW / 2, width: 4.25, height: BW, borderRadius: BW / 2, backgroundColor: color } }));
}

// The arrow's motion: a timer only while a backup copies; each frame sets one style on the rotor's node.
function useMotion(rotor, motion) {
  useEffect(() => {
    const id = rotor.current && rotor.current.id;
    if (!motion || id == null) return undefined;
    const set = (k, v) => { try { lord.setStyle(id, k, v); } catch (e) { /* the node went away */ } };
    const t0 = Date.now();
    let tm = null;
    const step = () => {
      const ms = Date.now() - t0;
      if (motion === 'spin') set('rotate', spinAngle(ms));
      else set('opacity', pulseOpacity(ms));
      tm = setTimeout(step, FRAME_MS[motion]);
    };
    step();
    return () => { clearTimeout(tm); set('rotate', 0); set('opacity', 1); };
  }, [motion]);
}

function BackupItem({ height, color }) {
  const th = useTheme();
  const all = useStore(settings);
  const st = useStore(backupStatus);
  const [menu, setMenu] = useState(false);
  const btn = useRef(null), rotor = useRef(null), closed = useRef(0);
  const it = backupItemState(all, st, !!getApp('backup'));
  useMotion(rotor, it.shown ? motionOf(it.mode, !!th.reduceMotion) : null);
  if (!it.shown) return null;
  const fg = color || th.text;
  const m = backupMenu(st);
  const first = m.lines.length ? lineText(m.lines[0]) : '';
  const label = first ? `${t('backup.title')}: ${first}` : t('backup.title');
  // the click stays on the icon: a bar that opens its own panel on a click (Luna's tray) doesn't open it too
  // (a click on the icon with the menu open closes it: the menu's own outside-press closed it a moment before)
  const onClick = (e) => { e?.stopPropagation?.(); if (Date.now() - closed.current > 300) setMenu(true); };
  const box = menu ? boxOf(btn) : null;
  const d = box ? displayAt(box[0] + box[2] / 2, box[1] + box[3] / 2) : null;
  const at = box && d ? trayMenuAt(box, d) : null;
  const act = (fn) => { try { fn(); } catch (e) { console.log(`backup item: ${e}`); } };
  const items = [
    ...m.lines.map((l) => ({ label: lineText(l), disabled: true })),
    '-',
    m.action.kind === 'stop'
      ? { label: t('backup.item.stop'), final: true, onClick: () => act(() => backup.cancel()) }
      : { label: t('backup.now'), final: true, disabled: m.action.disabled, onClick: () => act(() => backup.runNow()) },
    '-',
    { label: t('backup.item.open'), onClick: () => wm.open('backup') },
  ];
  return h(View, {
    ref: btn, onClick, focusable: true, title: label, accessibilityLabel: label, accessibilityRole: 'button',
    style: { height, width: 26, alignItems: 'center', justifyContent: 'center' },
  },
  h(Glyph, { color: fg, rotor }),
  it.badge ? h(View, { style: { position: 'absolute', top: Math.max(0, (height - G) / 2 - 2), insetInlineEnd: 0, width: 10, height: 10, borderRadius: 5,
    backgroundColor: '#ff9f0a', border: '1px solid rgba(0,0,0,0.3)', alignItems: 'center', justifyContent: 'center' } },
  h(Text, { style: { fontSize: 7, fontWeight: 700, color: '#fff' } }, '!')) : null,
  at ? h(Overlay, { panel: true, anchor: btn }, h(View, { style: at.frame }, h(ContextMenu, { x: at.x, y: at.y, bounds: at.bounds, items, onClose: () => { closed.current = Date.now(); setMenu(false); } }))) : null);
}

let started = false;
export function startBackupStatus() {
  if (started) return;
  started = true;
  registerStatusItem('backup', BackupItem, 4.3);
}
