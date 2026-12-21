// photos_carry_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): a Photos edit across a live change of
// language and a theme switch (the TL-1 follow-up of QA Round 15). The edit (brightness, contrast, crop, size, rotation)
// lives in the viewer's React state until it is saved as a copy: a change of language remounts every window (sdk/index.js
// LocaleRoot) and the viewer came back with the picture unedited and not marked unsaved. Now the viewer hands its edit
// over (wm.setUnsavedWork carry, apps/photos/carrymodel.js) and puts it back once the picture is open again. A theme
// switch is the same carry through the file (encodeCarry → decodeCarry) into a fresh window.
// Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import { unsavedWorkOf, wm } from '../../sdk/windows.js';
import { LocaleRoot, carryAcrossRemount, t } from '../../sdk/index.js';
import { planSwitch, encodeCarry, decodeCarry } from '../../sdk/themecarrymodel.js';
import { locale } from '../../sdk/i18n.js';
import { media } from '../../sdk/media.js';
import Photos from '../../apps/photos/index.jsx';

const { styles, texts, parents } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 20)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
globalThis.lord.getLayout = () => [0, 0, 900, 600];
globalThis.lord.fs = new Proxy({ home: () => '/home/test', list: () => [] }, { get: (o, k) => (k in o ? o[k] : () => undefined) });

// lord-media in a few lines: every picture opened is recorded, and says its size at once
const opened = [];
let nextId = 10;
media.image = (app, path) => { opened.push(path); return nextId++; };
media.on = (id, fn) => { setTimeout(() => fn('ready', { width: 4000, height: 3000, orientation: 0 }), 0); return () => {}; };
media.close = () => {};
media.view = () => {};

const PIC = '/home/test/Pictures/beach.jpg';
const ARGS = { path: PIC, nonce: 1, single: true };
const setKey = (k) => { const [lang, region] = k.split('|'); locale.set({ lang, region }); };
const tree = (id) => h(LocaleRoot, null, h(rt.View, { style: { width: 900, height: 600 } },
  h(AppWindowContext.Provider, { value: { id, args: ARGS, focused: true } }, h(Photos))));
setKey('es|ES');
const WIN = 'photos';
rt.render(tree(WIN));
await flush();
check('the picture opened', opened.length === 1 && opened[0] === PIC, JSON.stringify(opened));

// Edit, then a crop dragged over the picture and the brightness moved, as the person does it
const nodes = () => [...styles.keys()].map((id) => rt.instanceOf(id)).filter(Boolean);
const textNode = (s) => { const id = [...texts].find(([, v]) => v === s)?.[0]; return id ? rt.instanceOf(parents.get(id)) || rt.instanceOf(id) : null; };
const ev = (type, inst, x, y) => __lordEvent(type, inst.id, x, y, 0);
const editBtn = nodes().find((n) => n.props?.accessibilityLabel === t('photos.edit') && n.props.onClick) || textNode(t('photos.edit'));
check('the Edit button is there', !!editBtn);
if (editBtn) { ev('down', editBtn, 5, 5); ev('up', editBtn, 5, 5); await flush(); }
const bright = nodes().find((n) => n.props?.accessibilityLabel === t('photos.brightness') && n.props.onMouseDown);
check('editing: the brightness slider is there', !!bright);
if (bright) { ev('down', bright, 700, 10); ev('up', bright, 700, 10); await flush(); }
const box = nodes().find((n) => n.props?.onMouseDown && n.props.onWheel);
check('editing: the picture box is there', !!box);
if (box) { ev('down', box, 300, 200); await flush(); ev('move', box, 600, 400); await flush(); ev('up', box, 600, 400); await flush(); }

let hooks = () => unsavedWorkOf(WIN);
const carry = () => hooks()?.carry?.() || null;
const c0 = carry();
check('edited: unsaved', !!hooks()?.dirty?.(), JSON.stringify(c0));
check('edited: the carry holds the brightness and the crop', !!c0 && c0.path === PIC && c0.bright !== 0 && !!c0.crop && c0.crop.w > 0, JSON.stringify(c0));

// the language changes: the viewer remounts and puts the same edit back
setKey('en|US');
await flush();
const c1 = carry();
check('after the remount: still unsaved', !!hooks()?.dirty?.(), JSON.stringify(c1));
check('after the remount: the same edit', !!c1 && c1.bright === c0.bright && JSON.stringify(c1.crop) === JSON.stringify(c0.crop), `${JSON.stringify(c0)} -> ${JSON.stringify(c1)}`);
for (const k of ['es|ES', 'en|US']) { setKey(k); await flush(); }
const c3 = carry();
check('after three remounts: the same edit', !!c3 && c3.bright === c0.bright && JSON.stringify(c3.crop) === JSON.stringify(c0.crop), JSON.stringify(c3));

// a theme switch: planned, written, read back and taken by a fresh window
const plan = planSwitch([{ id: WIN, app: 'photos' }], unsavedWorkOf);
check('theme switch: not listed as unsaved work that would be lost', plan.unsaved.length === 0 && !!plan.carry[WIN], JSON.stringify(plan.unsaved));
const back = decodeCarry(encodeCarry(plan.carry));
const WIN2 = 'photos#2';
const off = wm.setUnsavedWork(WIN2, { dirty: () => true, carry: () => back.get(WIN) });
carryAcrossRemount();
off();
rt.render(tree(WIN2));
await flush();
hooks = () => unsavedWorkOf(WIN2);
const c4 = carry();
check('theme switch: the new window opened the picture with the edit', !!c4 && c4.path === PIC && c4.bright === c0.bright && JSON.stringify(c4.crop) === JSON.stringify(c0.crop),
  JSON.stringify(c4));
check('theme switch: still unsaved there', !!hooks()?.dirty?.());

// (QA 0.8.10.2 RC1-05) a theme switch while the window is minimized: the new theme opens it and minimizes it before its
// first layout (display none), so its box is 0 × 0 when the picture says its size. The crop turned into view pixels
// there was 0 × 0, and the picture came back uncropped once the window was shown again.
const { removed } = globalThis.__lordTest;
const live = () => nodes().filter((n) => !removed.has(n.id));
const plan2 = planSwitch([{ id: WIN2, app: 'photos' }], unsavedWorkOf);
const back2 = decodeCarry(encodeCarry(plan2.carry));
const WIN3 = 'photos#3';
const off2 = wm.setUnsavedWork(WIN3, { dirty: () => true, carry: () => back2.get(WIN2) });
carryAcrossRemount();
off2();
globalThis.lord.getLayout = () => [0, 0, 0, 0];        // minimized: never laid out
rt.render(tree(WIN3));
await flush();
hooks = () => unsavedWorkOf(WIN3);
const c5 = carry();
check('minimized across a switch: the carry still holds the crop (a second switch before it shows)', !!c5 && JSON.stringify(c5.crop) === JSON.stringify(c0.crop), JSON.stringify(c5));
globalThis.lord.getLayout = () => [0, 0, 900, 600];    // shown again: laid out
await new Promise((res) => setTimeout(res, 600));
await flush();
const c6 = carry();
check('minimized across a switch: shown again, the crop is back', !!c6 && JSON.stringify(c6.crop) === JSON.stringify(c0.crop), JSON.stringify(c6));
const cropText = `${c0.crop.w} × ${c0.crop.h}`;
check('minimized across a switch: the editor shows the cropped size', [...texts.values()].includes(cropText), cropText);
globalThis.lord.getLayout = () => [0, 0, 0, 0];        // minimized again: the carry keeps the last crop it knew
check('minimized: the carry keeps the crop the window showed', JSON.stringify(carry()?.crop) === JSON.stringify(c0.crop), JSON.stringify(carry()));
globalThis.lord.getLayout = () => [0, 0, 900, 600];

// (QA 0.8.10.2 RC1-07) closing the window with the edit not saved asks, as the Text Editor does
const dialog = () => live().find((n) => n.props?.accessibilityRole === 'dialog');
check('unsaved: closing the window is refused', wm.close(WIN3) === false);
await flush();
const dlg = dialog();
check('unsaved: the close asks "save changes?"', !!dlg && dlg.props.accessibilityLabel === t('shell.unsavedClose.title', { name: 'beach.jpg' }), dlg?.props?.accessibilityLabel);
// the buttons whose label is this text (its node, the Text around it, then the button)
const btns = (label) => {
  const out = [];
  for (const [id, v] of texts) {
    if (v !== label || removed.has(id)) continue;
    for (let p = parents.get(id), k = 0; p != null && k < 3; p = parents.get(p), k++) {
      const n = rt.instanceOf(p);
      if (n?.props?.accessibilityRole === 'button' && n.props.onClick && !removed.has(p)) { out.push(n); break; }
    }
  }
  return out;
};
const btn = (label) => btns(label)[0] || null;
const cancel = btn(t('shell.unsavedClose.cancel'));
check('unsaved: Cancel is there', !!cancel);
const discardBtn = btn(t('shell.unsavedClose.discard'));
check('unsaved: Don\'t save is the person\'s own press (final)', !!discardBtn && discardBtn.props.handsFinal === true);
check('unsaved: Save as copy is there (the editor\'s and the question\'s)', btns(t('photos.saveCopy')).length >= 2, String(btns(t('photos.saveCopy')).length));
if (cancel) { ev('down', cancel, 5, 5); ev('up', cancel, 5, 5); await flush(); }
check('unsaved: Cancel keeps the window and its edit', !dialog() && !!hooks()?.dirty?.());
// Save as copy in the question: the copy is written, then the window closes (Don't save: pdf_carry_scene.mjs)
const edits = [];
media.edit = async (app, src, out, o) => { edits.push({ src, out, o }); return { ok: true, path: out }; };
wm.close(WIN3); await flush();
const saves = btns(t('photos.saveCopy'));
const inSheet = saves.find((n) => { for (let p = parents.get(n.id); p != null; p = parents.get(p)) if (rt.instanceOf(p)?.props?.accessibilityRole === 'dialog') return true; return false; });
check('unsaved: the question has its own Save as copy', !!inSheet);
if (inSheet) { ev('down', inSheet, 5, 5); ev('up', inSheet, 5, 5); await flush(); await flush(); }
check('unsaved: Save as copy writes the cropped copy, then the window closes', edits.length === 1 && edits[0].o.cw === c0.crop.w && !dialog() && unsavedWorkOf(WIN3) === null,
  JSON.stringify(edits));

// a window with nothing to save closes without a question
const WIN4 = 'photos#4';
rt.render(tree(WIN4));
await flush();
check('nothing edited: the window closes at once', wm.close(WIN4) === true);
process.exit(0);
