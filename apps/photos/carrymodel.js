// carrymodel.js — what a Photos window carries across a theme switch or a change of language (the TL-1 follow-up of
// QA Round 15). Pure logic, no lord.*.
//
// An edit (brightness, contrast, the crop, its proportion, the new size, the rotation) lives in the viewer's React state
// until it is saved as a copy: a theme switch discards the JS context and a change of language remounts every window
// (sdk/index.js carryAcrossRemount). The viewer hands it over (wm.setUnsavedWork carry) and the window that opens again
// takes it back (takeCarried), opens the same picture and puts the edit back. The crop goes in the picture's own
// pixels (after rotation), never in the window's: the new window may be laid out a little differently.

import { CROP_PRESETS } from '../../sdk/imageeditmodel.js';

const PRESETS = new Set(CROP_PRESETS);
const num = (v, lo, hi, d = 0) => (Number.isFinite(v) ? Math.max(lo, Math.min(hi, v)) : d);

function sizeOk(z) {
  if (!z || typeof z !== 'object') return null;
  const str = (v) => (typeof v === 'string' ? v.slice(0, 12) : '');
  return { width: num(z.width, 0, 100000), height: num(z.height, 0, 100000), wText: str(z.wText), hText: str(z.hText), keep: !!z.keep, touched: !!z.touched };
}
function cropOk(c) {
  if (!c || typeof c !== 'object' || ![c.x, c.y, c.w, c.h].every(Number.isFinite) || c.w <= 0 || c.h <= 0) return null;
  return { x: Math.max(0, c.x), y: Math.max(0, c.y), w: c.w, h: c.h };
}

// The viewer's state → what it carries, or null (no picture, or not editing).
// edit: { bright, contrast, preset, size } (the crop apart, in the picture's pixels: crop or null); single: the viewer
// showed that picture alone (a note's attachment, GitHub #238), not with its neighbours
export function photosCarry({ path, rot, edit, crop, single }) {
  if (typeof path !== 'string' || !path || !edit || typeof edit !== 'object') return null;
  return {
    v: 1, path, rot: Math.round(num(rot, -36000, 36000) / 90) * 90,
    bright: Math.round(num(edit.bright, -100, 100)), contrast: Math.round(num(edit.contrast, -100, 100)),
    preset: PRESETS.has(edit.preset) ? edit.preset : 'free', size: sizeOk(edit.size), crop: cropOk(crop), single: !!single,
  };
}

// What a window took back (takeCarried) → the same shape checked, or null for anything else.
export function readPhotosCarry(s) {
  if (!s || typeof s !== 'object' || s.v !== 1 || typeof s.path !== 'string' || !s.path.startsWith('/')) return null;
  return photosCarry({ path: s.path, rot: s.rot, edit: { bright: s.bright, contrast: s.contrast, preset: s.preset, size: s.size }, crop: s.crop, single: s.single });
}

// The crop in the picture's pixels → in the viewer's (r: where the picture is drawn, rw: the picture's width after
// rotation); the other way is the viewer's cropPixels.
export function cropToView(c, r, rw) {
  if (!c || !r || !(rw > 0)) return null;
  const k = r.w / rw;
  return { x: r.x + c.x * k, y: r.y + c.y * k, w: c.w * k, h: c.h * k };
}
