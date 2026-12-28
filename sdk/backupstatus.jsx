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
//   With several jobs or destinations (docs/BACKUP-JOBS.md 7.3) the menu has a line for each job, the worst first, at most
//           four, the next backup, and Copy Everything Now, or Pause All and Stop. With one of each it is the one above.
import { createElement as h, useEffect, useRef, useState } from 'react';
import { View, Text, displayAt, addListener } from '@lordos/runtime';
import { useStore } from './store.js';
import { useSettings } from './settings.js';
import { useTheme } from './theme.js';
import { t, direction } from './i18n.js';
import { wm, getApp } from './windows.js';
import { Overlay } from './layers.js';
import { ContextMenu } from './contextmenu.jsx';
import { registerStatusItem } from './statusitems.js';
import { trayMenuAt } from './traymodel.js';
import { takeTextFocus, releaseTextFocus, focusToken, restoreFocus, textFocusOwner } from './components.jsx';
import { agentRefused } from './focus.js';
import { selectable, stepIndex, edgeIndex, menuAction, typeAhead, matchIndex, rowFinal } from './menunav.js';
import { backup, backupStatus, backupNow, backupSay } from './backup.js';
import { backupItemState, spinAngle, pulseOpacity, motionOf, FRAME_MS } from './backupstatusmodel.js';

const boxOf = (ref) => { try { return ref.current ? lord.getLayout(ref.current.id) : null; } catch (e) { return null; } };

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

// ---- the menu of several jobs ----
//
// Rows of two lines (the job; its destinations), which the right-click menu (contextmenu.jsx) doesn't have; the rest is as
// there: ↑/↓, Home, End, the first letters, Enter, Escape, a press outside, and rows that an agent can't choose.
const MENU_W = 340, ALARM = '#ff9f0a', BUSY = '#409cff', GOOD = '#30d158';
// a job's destinations: on one line when they fit, else a line for each
const DETAIL_W = MENU_W - 2 - 2 * (5 + 9) - 8 - 11;
const fitted = (texts) => { const one = texts.join(' · '); return lord.measureText(one, 12, 400) <= DETAIL_W ? [one] : texts; };
const inside = (inst, ref) => { for (let n = inst; n; n = n.parent) if (n === ref?.current) return true; return false; };

function JobsMenu({ items, x, below, bounds, gap, onClose }) {
  const th = useTheme();
  const ref = useRef(null), typed = useRef(null), st = useRef({});
  const [active, setActive] = useState(-1);
  st.current = { items, active, onClose };
  const choose = (it) => { if (selectable(it)) { onClose(); it.onClick(); } };
  const holder = useRef(null);
  useEffect(() => {
    const prev = focusToken(), tok = {};
    const onKey = (e) => {
      const { items: list, active: at, onClose: close } = st.current;
      const act = menuAction(e, direction() === 'rtl');
      if (act !== 'type') typed.current = null;
      const go = (i) => { if (i >= 0) setActive(i); };
      if (act === 'next' || act === 'prev') go(stepIndex(list, at, act === 'next' ? 1 : -1));
      else if (act === 'first' || act === 'last') go(edgeIndex(list, act === 'last'));
      else if (act === 'activate') { if (list[at] && !(list[at].final && agentRefused(null))) choose(list[at]); }
      else if (act === 'close') close();
      else if (act === 'type') { typed.current = typeAhead(typed.current, e.char, Date.now()); go(matchIndex(list, at, typed.current.buf)); }
    };
    holder.current = { tok, onKey };
    takeTextFocus(tok, onKey);
    const off = addListener('pointerdown', (e) => { if (!inside(e.target, ref)) st.current.onClose(); });
    return () => {
      off();
      const mine = textFocusOwner() === tok;
      releaseTextFocus(tok);
      if (mine) restoreFocus(prev);
    };
  }, []);
  const keep = () => { const k = holder.current; if (k && textFocusOwner() === k.tok) takeTextFocus(k.tok, k.onKey); };
  const dots = { alarm: ALARM, warn: ALARM, busy: BUSY, ok: GOOD };
  return h(View, { ref, handsPopup: true, onMouseDown: keep, style: { position: 'absolute', width: MENU_W, left: Math.max(4, Math.min(x, bounds.w - MENU_W - 4)),
    ...(below ? { top: gap } : { bottom: gap }), paddingVertical: 5, borderRadius: 10, backgroundColor: th.mode === 'dark' ? '#2c2c31' : '#ffffff', border: `1px solid ${th.separator}`,
    boxShadow: '0 10px 30px rgba(0,0,0,0.35)' } },
  items.map((it, i) => {
    if (it === '-') return h(View, { key: i, style: { height: 1, marginVertical: 4, marginHorizontal: 8, backgroundColor: th.separator } });
    const on = active === i && selectable(it);
    const dim = on ? '#fff' : th.textDim;
    if (it.note) return h(Text, { key: i, onMouseEnter: () => setActive(-1), style: { paddingHorizontal: 14, paddingVertical: 4, fontSize: 12, lineHeight: 16, color: th.textDim, textAlign: 'start', whiteSpace: 'normal' } }, it.note);
    return h(View, { key: i, onMouseEnter: () => setActive(selectable(it) ? i : -1), onClick: () => choose(it), accessibilityRole: 'menuitem',
      accessibilityLabel: it.detail ? `${it.label}: ${it.detail.join(', ')}` : it.label, accessibilityState: { disabled: !!it.disabled }, handsFinal: rowFinal(it),
      style: { marginHorizontal: 5, paddingHorizontal: 9, paddingVertical: it.detail ? 5 : 4, borderRadius: 6, flexDirection: 'row', alignItems: 'center', backgroundColor: on ? th.accent : 'transparent' } },
    it.tone ? h(View, { style: { width: 8, height: 8, borderRadius: 4, marginInlineEnd: 11, flexShrink: 0, backgroundColor: dots[it.tone] || th.textDim } }) : null,
    h(View, { style: { flex: 1 } },
      h(Text, { style: { fontSize: 13, fontWeight: it.detail ? 600 : 400, color: on ? '#fff' : it.disabled ? th.textDim : th.text, textAlign: 'start', whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' } }, it.label),
      it.detail ? fitted(it.detail).map((s, k) => h(Text, { key: k, style: { fontSize: 12, lineHeight: 16, color: dim, textAlign: 'start', whiteSpace: 'normal' } }, s)) : null));
  }));
}

function BackupItem({ height, color }) {
  const th = useTheme();
  const [all] = useSettings();
  const st = useStore(backupStatus);
  const [menu, setMenu] = useState(false);
  const btn = useRef(null), rotor = useRef(null), closed = useRef(0);
  const shown = backupItemState(all, st, !!getApp('backup')).shown;
  const it = shown ? backupNow(st) : { mode: 'idle' };
  useMotion(rotor, shown ? motionOf(it.mode, !!th.reduceMotion) : null);
  if (!shown) return null;
  const fg = color || th.text;
  const top = it.top.map(backupSay), notes = it.top.map((x) => x.key.startsWith('backupbar.'));      // (a long text wraps)
  const rows = it.rows.map((r) => ({ label: backupSay(r.name), detail: r.texts.map(backupSay), tone: r.tone, onClick: () => wm.open('backup') }));
  const first = top[0] || (rows[0] ? `${rows[0].label}, ${rows[0].detail[0]}` : '');
  const label = first ? `${t('backup.title')}: ${first}` : t('backup.title');
  // the click stays on the icon: a bar that opens its own panel on a click (Luna's tray) doesn't open it too
  // (a click on the icon with the menu open closes it: the menu's own outside-press closed it a moment before)
  const onClick = (e) => { e?.stopPropagation?.(); if (Date.now() - closed.current > 300) setMenu(true); };
  const close = () => { closed.current = Date.now(); setMenu(false); };
  const box = menu ? boxOf(btn) : null;
  const d = box ? displayAt(box[0] + box[2] / 2, box[1] + box[3] / 2) : null;
  const at = box && d ? trayMenuAt(box, d) : null;
  const act = (fn) => { try { fn(); } catch (e) { console.log(`backup item: ${e}`); } };
  const does = {
    now: [t(it.many ? 'backupbar.copyAll' : 'backup.now'), () => (it.many ? backup.runNow({ all: true }) : backup.runNow())],
    stop: [t(it.many ? 'backupbar.stop' : 'backup.item.stop'), () => backup.cancel()],
    pause: [t('backupbar.pauseAll'), () => backup.pause(true)],
    resume: [t('backupbar.resume'), () => backup.pause(false)],
  };
  const actions = it.actions.map((a) => ({ label: does[a.kind][0], final: true, disabled: a.disabled, onClick: () => act(does[a.kind][1]) }));
  const open = { label: t('backup.item.open'), onClick: () => wm.open('backup') };
  const lines = (texts) => texts.map((s, i) => (it.many || notes[i] ? { note: s } : { label: s, disabled: true }));
  let items;
  if (it.many) {
    const foot = lines([...(it.more ? [it.more] : []), ...it.foot].map(backupSay));
    items = [...lines(top), ...(top.length ? ['-'] : []), ...rows.flatMap((r, i) => (i ? ['-', r] : [r])), ...(foot.length ? ['-', ...foot] : []), '-', ...actions, '-', open];
  } else items = [...lines(top), '-', ...actions, '-', open];
  const below = at && at.y < 1e6;
  return h(View, {
    ref: btn, onClick, focusable: true, title: label, accessibilityLabel: label, accessibilityRole: 'button',
    style: { height, width: 26, alignItems: 'center', justifyContent: 'center' },
  },
  h(Glyph, { color: fg, rotor }),
  it.badge ? h(View, { style: { position: 'absolute', top: Math.max(0, (height - G) / 2 - 2), insetInlineEnd: 0, width: 10, height: 10, borderRadius: 5,
    backgroundColor: '#ff9f0a', border: '1px solid rgba(0,0,0,0.3)', alignItems: 'center', justifyContent: 'center' } },
  h(Text, { style: { fontSize: 7, fontWeight: 700, color: '#fff' } }, '!')) : null,
  at ? h(Overlay, { panel: true, anchor: btn }, h(View, { style: at.frame }, it.many
    ? h(JobsMenu, { x: at.x, below, gap: below ? at.y : d.h - (box[1] - d.y) + 4, bounds: at.bounds, items, onClose: close })
    : h(ContextMenu, { x: at.x, y: at.y, bounds: at.bounds, items, onClose: close }))) : null);
}

let started = false;
export function startBackupStatus() {
  if (started) return;
  started = true;
  registerStatusItem('backup', BackupItem, 4.3);
}
