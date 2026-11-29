// upscale.js — "Enhance image (×4)": Real-ESRGAN in the confined lord-upscale helper (docs/AI.md "Image"; AGENTS.md
// "lord-upscale", approved by the maintainer on 2026-11-28).
//
// lord-media decodes the picture (lord.media.image), lord-server hands its pixels to lord-upscale in a sealed memfd
// (lord.media.upscale), lord-upscale runs the model on the GPU (Vulkan) or the processor and answers the enlarged
// pixels, lord-server checks them (lord.media.upscaleTake) and lord-media encodes the PNG next to the original. No
// pixel goes through JavaScript and nothing is ever overwritten.
//
//   upscaleModels()                         ['x4plus', 'x4plus-anime'] that are installed (their packages)
//   upscaleSize(w, h)                       { width, height } of the result, or null (too large or empty)
//   const job = enhanceImage(app, path, model, { onProgress })   job.promise → { ok, path, width, height, backend, device }
//   job.cancel()                                                 or { ok: false, code } (code: media.*, 'cancelled')
// The pure parts (names, the menu) are sdk/upscalemodel.js.
import { media } from './media.js';
import { waitFor } from './doc.js';
import * as fs from './fs.js';
import { enhancedName } from './upscalemodel.js';

export { UPSCALE_MODELS, UPSCALE_PACKAGES, enhancedName, imageMenu, IMAGE_RE, WALLPAPER_RE } from './upscalemodel.js';

const api = () => (typeof lord !== 'undefined' && lord.media && lord.media.upscaleModels) || null;

export function upscaleModels() {
  if (!api()) return [];
  try { return lord.media.upscaleModels() || []; } catch (e) { return []; }
}

export function upscaleSize(w, h) {
  if (!api()) return null;
  try { return lord.media.upscaleSize(w, h); } catch (e) { return null; }
}

// the picture decoded, turned upright (its EXIF orientation), as a picture id of lord.media
function decode(app, path) {
  return new Promise((resolve, reject) => {
    const img = media.image(app, path);
    if (!img) { reject(Object.assign(new Error('media.imageUnreadable'), { code: 'media.imageUnreadable' })); return; }
    const off = media.on(img, (type, d) => {
      if (type !== 'ready' && type !== 'error') return;
      off();
      if (type === 'error') { media.close(img); reject(Object.assign(new Error(d.message || 'media.imageUnreadable'), { code: d.message || 'media.imageUnreadable' })); return; }
      const turns = Math.round((d.orientation || 0) / 90) % 4;
      if (!turns) { resolve({ id: img, width: d.width, height: d.height }); return; }
      const r = media.rotate(img, turns);
      media.close(img);
      if (!r) { reject(Object.assign(new Error('media.imageUnreadable'), { code: 'media.imageUnreadable' })); return; }
      resolve({ id: r, width: turns % 2 ? d.height : d.width, height: turns % 2 ? d.width : d.height });
    });
  });
}

const fail = (code) => ({ ok: false, code });
const codeOf = (e) => e?.code || (typeof e?.message === 'string' && /^[a-z]+\.[A-Za-z.]+$/.test(e.message) ? e.message : 'media.upscaleFailed');

// One job, from the picture's file to the saved PNG. The GPU first when there is one; a helper that died on the GPU
// (a driver's crash) is tried once more on the processor.
export function enhanceImage(app, path, model, { onProgress } = {}) {
  let sid = 0, cancelled = false;
  const cancel = () => {
    cancelled = true;
    if (sid) { try { lord.media.upscaleCancel(sid); } catch (e) { /* already gone */ } }
  };
  const run = async () => {
    if (!api()) return fail('media.upscaleUnavailable');
    if (!upscaleModels().includes(model)) return fail('media.upscaleNoModel');
    const dir = fs.parent(path), base = fs.basename(path);
    const taken = (n) => { try { fs.stat(`${dir}/${n}`); return true; } catch (e) { return false; } };
    const out = `${dir}/${enhancedName(base, taken)}`;
    let pic;
    try { pic = await decode(app, path); } catch (e) { return fail(codeOf(e)); }
    if (cancelled) { media.close(pic.id); return fail('cancelled'); }
    let result = null, lastErr = null;
    for (const cpu of [false, true]) {
      let r;
      try { r = lord.media.upscale(pic.id, model, { cpu }); } catch (e) { lastErr = e; break; }
      sid = r.sid;
      try {
        const d = await waitFor(r.sid, r.req, { onProgress: (p) => onProgress?.(p && p.total ? p.done / p.total : 0) });
        result = lord.media.upscaleTake(r.sid, d.image, d.data || {});
        if (!result) lastErr = { code: 'media.upscaleFailed' };
        break;
      } catch (e) {
        try { lord.media.upscaleCancel(r.sid); } catch (x) { /* closed */ }
        sid = 0;
        lastErr = e;
        if (cancelled) break;
        if (e?.code !== 'crash' || cpu) break;          // only a crash is worth a second try, on the processor
      }
    }
    media.close(pic.id);
    if (cancelled) { if (result) media.close(result.id); return fail('cancelled'); }
    if (!result) return fail(lastErr?.code === 'crash' ? 'media.upscaleFailed' : codeOf(lastErr));
    const saved = await media.saveImage(result.id, out, { format: 'png' });
    media.close(result.id);
    if (!saved.ok) return fail('media.upscaleSaveFailed');
    const size = upscaleSize(pic.width, pic.height) || {};
    return { ok: true, path: saved.path || out, width: size.width, height: size.height, backend: result.backend, device: result.device };
  };
  return { promise: run(), cancel };
}
