// pdf_carry_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): the PDF Viewer's annotations across a
// live change of language and a theme switch (the TL-1 follow-up of QA Round 15). The annotations live in lord-doc's
// copy of the document, which goes with the window: a change of language remounts every window (sdk/index.js
// LocaleRoot) and the viewer came back with the file as it is on the disk, the note gone and not marked unsaved. Now the
// window hands its journal over (wm.setUnsavedWork carry, apps/pdf/carrymodel.js) and plays it again on the document it
// opens. A theme switch is the same carry through the file (encodeCarry → decodeCarry) into a fresh window.
// Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import { unsavedWorkOf, wm } from '../../sdk/windows.js';
import { LocaleRoot, carryAcrossRemount, t } from '../../sdk/index.js';
import { planSwitch, encodeCarry, decodeCarry } from '../../sdk/themecarrymodel.js';
import { locale } from '../../sdk/i18n.js';
import { pdf } from '../../sdk/pdf.js';
import PdfViewer from '../../apps/pdf/index.jsx';

const { styles } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 20)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
globalThis.lord.getLayout = () => [0, 0, 900, 600];
globalThis.lord.fs = new Proxy({ home: () => '/home/test' }, { get: (o, k) => (k in o ? o[k] : () => undefined) });

// lord-doc in a few lines: every document opened is recorded with what was played on it
const docs = [];
const never = () => new Promise(() => {});
pdf.open = async (path) => {
  const d = {
    path, annots: [], fields: {}, closed: false,
    info: { pages: 1, sizes: [[600, 800]], title: '', forms: false },
    render: never, select: async () => ({ text: '', rects: [] }), find: async () => ({ total: 0 }), outline: async () => ({ items: [] }),
    pageInfo: async () => ({ links: [], fields: [], notes: [] }), sizes: async () => ({ sizes: [[600, 800]] }),
    setField: async (id, v) => { d.fields[id] = v; }, annot: async (a) => { d.annots.push(a); }, undo: async () => { d.annots.pop(); },
    cancel() {}, onCrash() { return () => {}; }, close() { d.closed = true; },
  };
  docs.push(d);
  return d;
};

const WIN = 'pdf';
const ARGS = { path: '/home/test/doc.pdf' };
const setKey = (k) => { const [lang, region] = k.split('|'); locale.set({ lang, region }); };
setKey('es|ES');
rt.render(h(LocaleRoot, null, h(rt.View, { style: { width: 900, height: 600 } },
  h(AppWindowContext.Provider, { value: { id: WIN, args: ARGS, focused: true } }, h(PdfViewer)))));
await flush();
check('the document opened', docs.length === 1 && docs[0].path === ARGS.path, String(docs.length));

// the note tool, a click on the page, a few words and Enter: one note annotation, as the person makes it
const nodes = () => [...styles.keys()].map((id) => rt.instanceOf(id)).filter(Boolean);
const press = async (inst, x, y) => { __lordEvent('down', inst.id, x, y, 0); __lordEvent('up', inst.id, x, y, 0); await flush(); };
const noteBtn = nodes().find((n) => n.props?.accessibilityLabel === t('pdf.tool.note') && n.props.onClick);
check('the note tool is there', !!noteBtn);
if (noteBtn) await press(noteBtn, 10, 10);
const area = nodes().find((n) => n.props?.onWheel && n.props.onMouseDown);
check('the pages area is there', !!area);
if (area) await press(area, 450, 120);
// (one key at a time: the field is controlled, each key draws it again)
for (const ch of 'nota r15') { __lordKey(0, 1, ch, ch, ch, 0); __lordKey(0, 0, ch, '', '', 0); await flush(); }
__lordKey(0, 1, 'Enter', '', 'enter', 0); __lordKey(0, 0, 'Enter', '', '', 0);
await flush();
let hooks = () => unsavedWorkOf(WIN);
const carried = () => { const c = hooks()?.carry?.(); return c ? JSON.stringify(c) : ''; };
check('annotated: lord-doc got the note', docs[0].annots.length === 1 && docs[0].annots[0].text === 'nota r15', JSON.stringify(docs[0].annots));
check('annotated: unsaved', !!hooks()?.dirty?.());
check('annotated: the carry holds the note', carried().includes('nota r15'), carried());

// the language changes: the window remounts, opens the file again and plays the note on it
setKey('en|US');
await flush();
const last = () => docs[docs.length - 1];
check('after the remount: the file opened again', docs.length === 2 && docs[0].closed, String(docs.length));
check('after the remount: the note was played on it', last().annots.length === 1 && last().annots[0].text === 'nota r15', JSON.stringify(last().annots));
check('after the remount: still unsaved', !!hooks()?.dirty?.(), carried());
check('after the remount: the carry still holds the note', carried().includes('nota r15'), carried());

// twice more: never lost or doubled on a later round
for (const k of ['es|ES', 'en|US']) { setKey(k); await flush(); }
check('after three remounts: one note, still unsaved', last().annots.length === 1 && !!hooks()?.dirty?.(), JSON.stringify(last().annots));

// A theme switch: themes.use plans the switch (planSwitch: the window carries, so Settings doesn't list it as work that
// would be lost), writes the carried states to the file and the new context reads them back (encodeCarry → decodeCarry);
// here they reach a fresh window (no module state of the old one) through the same takeCarried
const plan = planSwitch([{ id: WIN, app: 'pdf' }], unsavedWorkOf);
check('theme switch: not listed as unsaved work that would be lost', plan.unsaved.length === 0 && !!plan.carry[WIN], JSON.stringify(plan.unsaved));
const back = decodeCarry(encodeCarry(plan.carry));
const WIN2 = 'pdf#2';
const off = wm.setUnsavedWork(WIN2, { dirty: () => true, carry: () => back.get(WIN) });
carryAcrossRemount();
off();
const before = docs.length;
rt.render(h(LocaleRoot, null, h(rt.View, { style: { width: 900, height: 600 } },
  h(AppWindowContext.Provider, { value: { id: WIN2, args: ARGS, focused: true } }, h(PdfViewer)))));
await flush();
check('theme switch: the new window opened the file and played the note', docs.length === before + 1 && last().annots.length === 1 && last().annots[0].text === 'nota r15',
  JSON.stringify(last().annots));
check('theme switch: still unsaved there', !!unsavedWorkOf(WIN2)?.dirty?.());

// (QA 0.8.10.2 RC1-07) closing the window with the note not saved in a copy asks, as the Text Editor does
const { texts, parents, removed } = globalThis.__lordTest;
const live = () => [...styles.keys()].filter((id) => !removed.has(id)).map((id) => rt.instanceOf(id)).filter(Boolean);
const dialog = () => live().find((n) => n.props?.accessibilityRole === 'dialog');
const btn = (label) => {
  for (const [id, v] of texts) {
    if (v !== label || removed.has(id)) continue;
    for (let p = parents.get(id), k = 0; p != null && k < 3; p = parents.get(p), k++) {
      const n = rt.instanceOf(p);
      if (n?.props?.accessibilityRole === 'button' && n.props.onClick && !removed.has(p)) return n;
    }
  }
  return null;
};
const pressBtn = async (n) => { if (n) { __lordEvent('down', n.id, 5, 5, 0); __lordEvent('up', n.id, 5, 5, 0); await flush(); } };
check('unsaved: closing the window is refused', wm.close(WIN2) === false);
await flush();
check('unsaved: the close asks "save changes?"', dialog()?.props?.accessibilityLabel === t('shell.unsavedClose.title', { name: 'doc.pdf' }), dialog()?.props?.accessibilityLabel);
check('unsaved: the question offers Save a copy', !!btn(t('pdf.menu.saveCopy')));
check('unsaved: Don\'t save is the person\'s own press (final)', btn(t('shell.unsavedClose.discard'))?.props?.handsFinal === true);
await pressBtn(btn(t('shell.unsavedClose.cancel')));
check('unsaved: Cancel keeps the window and its note', !dialog() && !!unsavedWorkOf(WIN2)?.dirty?.());

// Undo after it takes the replayed note back, as before
hooks = () => unsavedWorkOf(WIN2);
__lordKey(0, 1, 'z', 'z', 'z', 2); __lordKey(0, 0, 'z', '', '', 2);      // Ctrl+Z
await flush();
const afterUndo = carried();
check('undo after the remount: the journal drops it too', last().annots.length === 0 && !afterUndo.includes('nota r15'), `${JSON.stringify(last().annots)} ${afterUndo}`);
check('nothing left to save: the window closes at once', wm.close(WIN2) === true);

// a window with a note, closed: Don't save closes it and the note is gone with it (Save: photos_carry_scene.mjs)
const WIN3 = 'pdf#3';
const off3 = wm.setUnsavedWork(WIN3, { dirty: () => true, carry: () => back.get(WIN) });
carryAcrossRemount();
off3();
rt.render(h(LocaleRoot, null, h(rt.View, { style: { width: 900, height: 600 } },
  h(AppWindowContext.Provider, { value: { id: WIN3, args: ARGS, focused: true } }, h(PdfViewer)))));
await flush();
check('another window with the note: unsaved', !!unsavedWorkOf(WIN3)?.dirty?.());
check('another window with the note: closing asks', wm.close(WIN3) === false);
await flush();
await pressBtn(btn(t('shell.unsavedClose.discard')));
check('Don\'t save closes the window', !dialog() && unsavedWorkOf(WIN3) === null);
process.exit(0);
