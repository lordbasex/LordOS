// DrawCanvas.jsx — the drawing canvas of Mail's Draw tab (ribbon/draw.jsx): a sheet over the compose window where the
// person draws with pens and a highlighter, erases, selects (a click or a lasso) and moves strokes, undoes and redoes.
// Insert hands the drawing as a PNG file (our own writer, drawmodel.js) to the compose window, which puts it in the
// message as an inline picture; Save as Picture writes that file where the person chooses (the system's save dialog).
// Everything is drawn by this process into an RGBA canvas (<Image pixels>): no helper, no file read.
import { View, Text, Image, Button, useTheme, useKeyboard, addListener, t } from '@lordos/sdk';
import { useEffect, useMemo, useRef, useState } from 'react';
import { Sheet } from './Setup.jsx';
import * as D from './drawmodel.js';

export const CANVAS_W = 720, CANVAS_H = 360;
const VIEW_SCALE = 1;                      // canvas points → pixels of the canvas on screen (the file is drawn at 2)
export const TOOLS = ['pen', 'highlighter', 'eraser', 'select', 'lasso'];

// ---- icons: a few strokes in a 20-point box, drawn by the same model in the theme's color ----
const ICONS = {
  pen: [[4, 16, 13.5, 6.5], [13.5, 6.5, 15.5, 4.5, 16.5, 5.5, 14.5, 7.5], [4, 16, 4.6, 13.4], [4, 16, 6.6, 15.4]],
  highlighter: [{ w: 5, a: true, p: [5, 15, 14, 6] }, [3, 17.5, 9, 17.5]],
  eraser: [[7, 15, 3.5, 11.5, 10.5, 4.5, 16.5, 10.5, 12, 15, 7, 15], [7, 8, 13, 14], [12, 15, 17, 15]],
  select: [[5, 3, 5, 15, 8.4, 12, 10.6, 17, 12.4, 16.2, 10.2, 11.4, 14.6, 11.4, 5, 3]],
  lasso: [[10, 4, 5.5, 5, 3.5, 8, 5, 11, 10, 12, 15, 11, 16.5, 8, 14.5, 5, 10, 4], [6.5, 11.5, 5.5, 13.5, 7, 15, 6, 17.5]],
  undo: [[4, 9, 12, 9, 15, 10.5, 16, 13, 15, 15.5, 12, 16.5, 8, 16.5], [7.5, 5.5, 4, 9, 7.5, 12.5]],
  redo: [[16, 9, 8, 9, 5, 10.5, 4, 13, 5, 15.5, 8, 16.5, 12, 16.5], [12.5, 5.5, 16, 9, 12.5, 12.5]],
  clear: [[4, 6, 16, 6], [8, 6, 8, 4, 12, 4, 12, 6], [5.5, 6, 6.5, 17, 13.5, 17, 14.5, 6], [8.5, 9, 8.5, 14], [11.5, 9, 11.5, 14]],
  canvas: [[3, 4, 17, 4, 17, 16, 3, 16, 3, 4], [6, 12.5, 8, 9, 10.5, 12, 14, 7.5]],
};
const iconCache = new Map();
export function DrawIcon({ kind, size = 18, color }) {
  const th = useTheme();
  const c = /^#[0-9a-f]{6}$/i.test(color || '') ? color : (/^#[0-9a-f]{6}$/i.test(th.text || '') ? th.text : '#808080');
  const px = Math.max(8, Math.round(size));
  const key = `${kind}|${px}|${c}`;
  let cv = iconCache.get(key);
  if (!cv) {
    cv = D.canvas(px * 2, px * 2, [0, 0, 0, 0]);
    for (const s of ICONS[kind] || []) {
      const pts = Array.isArray(s) ? s : s.p;
      D.paintStroke(cv, { tool: s.a ? 'highlighter' : 'pen', color: c, width: s.w || 1.5, pts }, (px * 2) / 20);
    }
    if (iconCache.size > 200) iconCache.clear();
    iconCache.set(key, cv);
  }
  return <Image pixels={cv} style={{ width: px, height: px }} />;
}

function Tool({ kind, on, disabled, label, onClick, th }) {
  return (
    <View onClick={disabled ? undefined : onClick} accessibilityRole="button" accessibilityLabel={label} accessibilityState={{ selected: !!on, disabled: !!disabled }}
      style={{ width: 32, height: 30, borderRadius: 7, alignItems: 'center', justifyContent: 'center', opacity: disabled ? 0.35 : 1,
        backgroundColor: on ? th.hover : 'transparent', border: `1px solid ${on ? th.accent : 'transparent'}` }}>
      <DrawIcon kind={kind} size={18} color={on ? th.accent : undefined} />
    </View>
  );
}

// a one-pixel dashed rectangle and a thin open line, straight into the frame (the selection's box, the lasso's loop)
function dashedBox(cv, b, rgb) {
  const x0 = Math.max(0, Math.round(b.x - 3)), y0 = Math.max(0, Math.round(b.y - 3));
  const x1 = Math.min(cv.width - 1, Math.round(b.x + b.w + 3)), y1 = Math.min(cv.height - 1, Math.round(b.y + b.h + 3));
  const put = (x, y) => { const o = (y * cv.width + x) * 4; cv.data[o] = rgb[0]; cv.data[o + 1] = rgb[1]; cv.data[o + 2] = rgb[2]; cv.data[o + 3] = 255; };
  for (let x = x0; x <= x1; x++) if ((x >> 2) & 1) { put(x, y0); put(x, y1); }
  for (let y = y0; y <= y1; y++) if ((y >> 2) & 1) { put(x0, y); put(x1, y); }
}

// props: tool (the one it opens with); onInsert({ bytes, name, width, height, pointW, pointH }) or null when the compose
// window can't take a picture made here (then Insert is off and says why); onClose.
export function DrawCanvas({ tool: firstTool = 'pen', onInsert, onClose }) {
  const th = useTheme();
  const box = useRef(null);
  const [d, setD] = useState(() => D.newDrawing(CANVAS_W, CANVAS_H));
  const [tool, setTool] = useState(TOOLS.includes(firstTool) ? firstTool : 'pen');
  const [pen, setPen] = useState({ color: D.PEN_COLORS[0], width: D.WIDTHS[1] });
  const [hl, setHl] = useState({ color: D.HIGHLIGHT_COLORS[0], width: D.WIDTHS[3] });
  const [live, setLive] = useState(null);           // what the pointer is doing: { kind, … }
  const [note, setNote] = useState('');
  const drag = useRef(null);
  const state = useRef({});
  state.current = { d, tool, pen, hl, live };

  const at = (e) => {
    const [lx, ly] = box.current ? lord.getLayout(box.current.id) : [0, 0];
    return [(e.x - lx) / VIEW_SCALE, (e.y - ly) / VIEW_SCALE];
  };
  const down = (e) => {
    const s = state.current;
    const [x, y] = at(e);
    setNote('');
    if (s.tool === 'pen' || s.tool === 'highlighter') {
      const k = s.tool === 'pen' ? s.pen : s.hl;
      drag.current = { kind: 'stroke' };
      setLive({ kind: 'stroke', s: D.beginStroke(s.d, s.tool, k.color, k.width, x, y) });
    } else if (s.tool === 'eraser') {
      drag.current = { kind: 'erase' };
      setLive({ kind: 'erase', ids: D.erasedAt(s.d, x, y) });
    } else if (s.tool === 'lasso') {
      drag.current = { kind: 'lasso' };
      setLive({ kind: 'lasso', poly: [x, y] });
    } else {
      // Select: a press on a selected stroke moves the selection; on another one it takes it (and may move it)
      const hit = D.strokeAt(s.d, x, y);
      const base = hit && s.d.sel.includes(hit.id) ? s.d : D.selectAt(s.d, x, y, !!e.shift);
      if (base !== s.d) setD(base);
      if (hit && base.sel.includes(hit.id)) { drag.current = { kind: 'move', x, y, base }; setLive({ kind: 'move', dx: 0, dy: 0, base }); }
    }
  };
  useEffect(() => {
    const offMove = addListener('pointermove', (e) => {
      const g = drag.current;
      if (!g) return;
      const s = state.current;
      const [x, y] = at(e);
      if (g.kind === 'stroke') setLive((l) => (l && l.kind === 'stroke' ? { kind: 'stroke', s: D.extendStroke(s.d, l.s, x, y) } : l));
      else if (g.kind === 'erase') setLive((l) => { if (!l || l.kind !== 'erase') return l; const more = D.erasedAt(s.d, x, y).filter((i) => !l.ids.includes(i)); return more.length ? { kind: 'erase', ids: [...l.ids, ...more] } : l; });
      else if (g.kind === 'lasso') setLive((l) => (l && l.kind === 'lasso' && l.poly.length < 4000 ? { kind: 'lasso', poly: [...l.poly, x, y] } : l));
      else if (g.kind === 'move') setLive({ kind: 'move', dx: x - g.x, dy: y - g.y, base: g.base });
    });
    const offUp = addListener('pointerup', () => {
      const g = drag.current;
      if (!g) return;
      drag.current = null;
      const s = state.current, l = s.live;
      setLive(null);
      if (!l) return;
      if (l.kind === 'stroke') {
        const next = D.endStroke(s.d, l.s);
        if (next === s.d) setNote(t('mail.ribbon.draw.full'));
        setD(next);
      } else if (l.kind === 'erase') setD(D.eraseStrokes(s.d, l.ids));
      else if (l.kind === 'lasso') setD(D.lassoSelect(s.d, l.poly));
      else if (l.kind === 'move') setD(D.moveSelected(l.base, l.dx, l.dy));
    });
    return () => { offMove(); offUp(); };
  }, []);

  // the picture on screen: the strokes as they would be if the pointer let go now, the one being drawn, the marks
  const eraseKey = live && live.kind === 'erase' ? live.ids.length : 0;
  const moveKey = live && live.kind === 'move' ? `${live.dx},${live.dy}` : '';
  const shown = useMemo(() => (live && live.kind === 'erase' ? d.strokes.filter((s) => !live.ids.includes(s.id))
    : live && live.kind === 'move' ? D.moveSelected(live.base, live.dx, live.dy).strokes : d.strokes), [d.strokes, eraseKey, moveKey]);
  const base = useMemo(() => D.paint(D.canvas(CANVAS_W * VIEW_SCALE, CANVAS_H * VIEW_SCALE), shown, VIEW_SCALE), [shown]);
  const frame = useMemo(() => {
    const marks = d.sel.length || (live && (live.kind === 'stroke' || live.kind === 'lasso'));
    if (!marks) return base;
    const cv = D.copyCanvas(base);
    if (live && live.kind === 'stroke') D.paintStroke(cv, live.s, VIEW_SCALE);
    if (live && live.kind === 'lasso' && live.poly.length >= 4) D.paintStroke(cv, { tool: 'pen', color: '#0a6fd8', width: 1.2, pts: live.poly }, VIEW_SCALE);
    const sel = shown.filter((s) => d.sel.includes(s.id));
    const b = D.bounds(sel);
    if (b) dashedBox(cv, { x: b.x * VIEW_SCALE, y: b.y * VIEW_SCALE, w: b.w * VIEW_SCALE, h: b.h * VIEW_SCALE }, [10, 111, 216]);
    return cv;
  }, [base, live, d.sel]);

  const hasSel = d.sel.length > 0;
  const cur = tool === 'highlighter' ? hl : pen;
  const setCur = (patch) => {
    if (hasSel && patch.color && tool !== 'pen' && tool !== 'highlighter') { setD(D.recolorSelected(d, patch.color)); return; }
    if (tool === 'highlighter') setHl((k) => ({ ...k, ...patch })); else { setPen((k) => ({ ...k, ...patch })); if (tool !== 'pen') setTool('pen'); }
  };
  const colors = tool === 'highlighter' ? D.HIGHLIGHT_COLORS : D.PEN_COLORS;

  const file = () => { const f = D.drawingPng(d); return f ? { ...f, name: 'drawing.png' } : null; };
  const insert = () => { const f = file(); if (f && onInsert) { onInsert(f); onClose(); } };
  // Save as Picture: the system's save dialog gives a file to write (isolated: an fd; nothing else is opened)
  const canSave = typeof lord !== 'undefined' && lord.broker && typeof lord.broker.pick === 'function' && typeof lord.broker.fdWrite === 'function';
  const save = () => {
    const f = file();
    if (!f) return;
    let r = null;
    try { r = lord.broker.pick(true, f.name); } catch (e) { setNote(e.message); return; }
    if (!r) return;
    let ok = false;
    try { ok = lord.broker.fdWrite(r.fd, f.bytes.buffer.slice(f.bytes.byteOffset, f.bytes.byteOffset + f.bytes.byteLength)); } catch (e) { ok = false; }
    try { lord.broker.fdClose(r.fd); } catch (e) { /* closed */ }
    setNote(ok ? t('mail.ribbon.draw.saved', { name: r.name || f.name }) : t('mail.ribbon.draw.saveFailed'));
  };

  useKeyboard((e) => {
    const m = e.ctrl || e.meta, b = (e.base || '').toLowerCase();
    if (e.key === 'Escape') { if (hasSel) setD({ ...d, sel: [] }); else onClose(); return true; }
    if (m && b === 'z') { setD(e.shift ? D.redo(d) : D.undo(d)); return true; }
    if (m && b === 'y') { setD(D.redo(d)); return true; }
    if (m && b === 'a') { setTool('select'); setD(D.selectAll(d)); return true; }
    if ((e.key === 'Delete' || e.key === 'Backspace') && hasSel) { setD(D.deleteSelected(d)); return true; }
    return false;
  });

  const L = (k) => t(`mail.ribbon.draw.${k}`);
  return (
    <Sheet width={CANVAS_W + 38}>
      <Text style={{ fontSize: 15, fontWeight: 700, color: th.text, textAlign: 'start' }}>{L('title')}</Text>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 4, flexWrap: 'wrap' }}>
        {TOOLS.map((k) => <Tool key={k} kind={k} th={th} on={tool === k} label={L(k)} onClick={() => { setTool(k); if (k !== 'select' && k !== 'lasso' && hasSel) setD({ ...d, sel: [] }); }} />)}
        <View style={{ width: 1, height: 20, backgroundColor: th.separator, marginHorizontal: 4 }} />
        {colors.map((c) => (
          <View key={c} onClick={() => setCur({ color: c })} accessibilityRole="button" accessibilityLabel={`${L('color')} ${c}`} accessibilityState={{ selected: cur.color === c }}
            style={{ width: 22, height: 22, borderRadius: 11, alignItems: 'center', justifyContent: 'center', border: `2px solid ${cur.color === c && (tool === 'pen' || tool === 'highlighter') ? th.accent : 'transparent'}` }}>
            <View style={{ width: 14, height: 14, borderRadius: 7, backgroundColor: c, border: `1px solid ${th.separator}` }} />
          </View>
        ))}
        <View style={{ width: 1, height: 20, backgroundColor: th.separator, marginHorizontal: 4 }} />
        {D.WIDTHS.map((w) => (
          <View key={w} onClick={() => setCur({ width: w })} accessibilityRole="button" accessibilityLabel={`${L('width')} ${w}`} accessibilityState={{ selected: cur.width === w }}
            style={{ width: 26, height: 26, borderRadius: 6, alignItems: 'center', justifyContent: 'center', backgroundColor: cur.width === w ? th.hover : 'transparent' }}>
            <View style={{ width: Math.min(16, w + 2), height: Math.min(16, w + 2), borderRadius: 8, backgroundColor: th.text }} />
          </View>
        ))}
        <View style={{ flex: 1 }} />
        <Tool kind="undo" th={th} disabled={!D.canUndo(d)} label={L('undo')} onClick={() => setD(D.undo(d))} />
        <Tool kind="redo" th={th} disabled={!D.canRedo(d)} label={L('redo')} onClick={() => setD(D.redo(d))} />
        <Tool kind="clear" th={th} disabled={D.isEmpty(d)} label={hasSel ? L('deleteSelected') : L('clear')} onClick={() => setD(hasSel ? D.deleteSelected(d) : D.clear(d))} />
      </View>
      {/* the drawing surface: always left to right (the pointer's x is a canvas x) and always paper white, as it is sent */}
      <View ref={box} onMouseDown={down} accessibilityRole="image" accessibilityLabel={L('surface')}
        style={{ width: CANVAS_W * VIEW_SCALE, height: CANVAS_H * VIEW_SCALE, direction: 'ltr', borderRadius: 6, overflow: 'hidden', border: `1px solid ${th.separator}`, backgroundColor: '#ffffff', alignSelf: 'center' }}>
        <Image pixels={frame} style={{ position: 'absolute', left: 0, top: 0, width: CANVAS_W * VIEW_SCALE, height: CANVAS_H * VIEW_SCALE }} />
      </View>
      <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start', minHeight: 16 }}>{note || (onInsert ? L(`hint.${tool}`) : L('insertUnavailable'))}</Text>
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
        <Button label={t('mail.cancel')} onClick={onClose} />
        {canSave ? <Button label={L('save')} disabled={D.isEmpty(d)} onClick={save} /> : null}
        <Button primary label={L('insert')} disabled={D.isEmpty(d) || !onInsert} onClick={insert} />
      </View>
    </Sheet>
  );
}
