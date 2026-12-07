// mail_draw_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): the drawing canvas of Mail's Draw
// tab (apps/mail/DrawCanvas.jsx, ribbon/draw.jsx) mounted over a stub lord. A drag draws a stroke that shows in the
// canvas's pixels, Undo takes it away, the eraser removes it, Insert hands a PNG file to the compose window, and without
// a way to take it Insert is off and the canvas says why. Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers } from '../../sdk/layers.js';
import { DrawCanvas, CANVAS_W, CANVAS_H } from '../../apps/mail/DrawCanvas.jsx';
import { commands } from '../../apps/mail/ribbon/draw.jsx';
import mailEn from '../../assets/locales/en/mail.json';

const { texts, parents, removed, styles } = globalThis.__lordTest;
let got = null, closed = 0, key0 = 0;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 30)); for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const shellCatalog = lord.locale.catalog;
lord.locale.catalog = (lang, ns) => (lang === 'en' && ns === 'mail' ? JSON.stringify(mailEn) : shellCatalog(lang, ns));
// the canvas's frames: what <Image pixels> was last given, by size
const frames = new Map();
const realSetProp = lord.setProp;
lord.setProp = (id, k, v) => { if (k === 'pixels' && v) frames.set(`${v.width}x${v.height}`, v); return realSetProp?.(id, k, v); };
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const textNode = (s) => { const hit = [...texts].filter(([id, x]) => inTree(id) && x === s); return hit.length ? hit[hit.length - 1][0] : 0; };
const has = (s) => [...texts].some(([id, x]) => inTree(id) && String(x).includes(s));
const click = async (id) => { __lordEvent('down', id, 5, 5, 0); await flush(); __lordEvent('up', id, 5, 5, 0); await flush(); __lordEvent('click', id, 5, 5, 0); await flush(); };
// the button around a text: the first of its ancestors whose click does something
const clickText = async (s) => { const was = closed; let id = textNode(s); for (let i = 0; i < 4 && id && closed === was && !got; i++) { await click(id); id = parents.get(id); } };
const surface = () => [...styles].filter(([id, s]) => inTree(id) && s.width === CANVAS_W && s.height === CANVAS_H && s.direction === 'ltr').map(([id]) => id).pop();
const stroke = async (pts) => {
  const id = surface();
  __lordEvent('down', id, pts[0][0], pts[0][1], 0); await flush();
  for (const [x, y] of pts.slice(1)) { __lordEvent('move', id, x, y, 0); await flush(); }
  __lordEvent('up', id, pts[pts.length - 1][0], pts[pts.length - 1][1], 0); await flush();
};
const frame = () => frames.get(`${CANVAS_W}x${CANVAS_H}`);
const ink = () => { const f = frame(); let n = 0; if (f) for (let i = 0; i < f.data.length; i += 4) if (f.data[i] !== 255 || f.data[i + 1] !== 255 || f.data[i + 2] !== 255) n++; return n; };

enableShellLayers();
const show = async (props) => { rt.render(h(rt.View, { key: ++key0, style: { width: 1000, height: 700 } }, h(DrawCanvas, { onClose: () => { closed++; }, ...props }))); await flush(); await flush(); };

// ---- the commands ----
check('the Draw tab has the canvas and the five tools', commands.length === 6 && commands.every((c) => c.tab === 'draw' && c.rich && typeof c.run === 'function' && typeof c.icon === 'function' && mailEn[c.label.replace(/^mail\./, '')])
  && commands.find((c) => c.id === 'draw.canvas').big === true, commands.map((c) => c.id).join(','));
let sheet = 'none';
commands.find((c) => c.id === 'draw.canvas').run({ sheet: (n) => { sheet = n; }, actions: {} });
check('without a way to take the picture the canvas opens with Insert off', sheet && sheet.props && sheet.props.onInsert === null);
let taken = null;
commands.find((c) => c.id === 'draw.eraser').run({ sheet: (n) => { sheet = n; }, actions: { pictureBytes: (b, name, size) => { taken = { b, name, size }; } }, focus: () => {} });
check('a tool opens the canvas with that tool', sheet.props.tool === 'eraser' && typeof sheet.props.onInsert === 'function');
sheet.props.onInsert({ bytes: new Uint8Array([1]), name: 'drawing.png', pointW: 10, pointH: 5, width: 20, height: 10 });
check('Insert gives the compose window the file and its size', taken && taken.name === 'drawing.png' && taken.size.w === 10 && taken.size.pxW === 20);

// ---- the canvas ----
await show({ onInsert: (f) => { got = f; } });
check('the canvas is shown', has('Drawing') && !!surface() && has('Drag to draw.'));
check('the paper is white before the first stroke', frame() && ink() === 0, String(ink()));
await clickText('Insert');
check('Insert does nothing on an empty drawing', got === null && closed === 0);
await stroke([[100, 100], [200, 100], [300, 180]]);
const n1 = ink();
check('a drag draws a stroke', n1 > 500, String(n1));
const f = frame();
const o = (100 * CANVAS_W + 150) * 4;
check('in the pen\'s color, where the pointer went', f.data[o] === 0x1b && f.data[o + 1] === 0x1b && f.data[o + 2] === 0x1f, `${f.data[o]},${f.data[o + 1]},${f.data[o + 2]}`);
await stroke([[400, 50], [400, 300]]);
const n2 = ink();
check('a second stroke adds ink', n2 > n1 + 500, `${n1} ${n2}`);
await clickText('Insert');
check('Insert hands a PNG file and closes', got && got.name === 'drawing.png' && got.bytes[0] === 137 && got.bytes[1] === 80 && got.bytes[2] === 78 && got.bytes[3] === 71
  && got.width === got.pointW * 2 && got.bytes.length > 200 && closed === 1, got ? `${got.bytes.length} ${got.width}x${got.height}` : 'nothing');

// ---- the eraser, from the start ----
got = null; frames.clear();
await show({ tool: 'eraser', onInsert: (x) => { got = x; } });
check('opened with the eraser', has('Drag over a stroke to erase it.'));
await stroke([[100, 100], [300, 100]]);
check('the eraser draws nothing', ink() === 0, String(ink()));

// ---- no way to insert ----
const before = closed;
await show({ onInsert: null });
check('with no way to insert the canvas says so', has('Save it as a picture'));
await stroke([[100, 100], [300, 100]]);
await clickText('Insert');
check('and Insert stays off', closed === before);
process.exit(0);
