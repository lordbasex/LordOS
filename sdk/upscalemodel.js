// upscalemodel.js — the pure parts of image upscaling (sdk/upscale.js; docs/AI.md "Image"), tested by
// server/tests/upscale_model_test.mjs.

// The models lord-upscale knows (src/upscale/upsproto.c), in the order menus list them, and the Debian package that
// installs each one into /usr/share/lordos/ai/esrgan (tools/upscale/build-model-debs.sh).
export const UPSCALE_MODELS = ['x4plus', 'x4plus-anime'];
export const UPSCALE_PACKAGES = { 'x4plus': 'lordos-ai-esrgan-x4', 'x4plus-anime': 'lordos-ai-esrgan-x4-anime' };

// The result's file name next to the original: "<name> (×4).png", then "<name> (×4) 2.png", … (taken(name) says
// whether that name is used). The original is never the result: the extension is always .png and "(×4)" is in it.
export function enhancedName(base, taken = () => false) {
  const stem = String(base || '').replace(/(.)\.[^./]+$/, '$1') || 'image';
  for (let n = 1; n < 1000; n++) {
    const name = `${stem} (×4)${n > 1 ? ` ${n}` : ''}.png`;
    if (!taken(name)) return name;
  }
  return `${stem} (×4) ${Date.now()}.png`;
}

// ---- Files' right-click menu (apps/files/index.jsx): ✨ Lumo and Quick actions on pictures ----
//
// The pictures these menus act on: what lord-media decodes as one still (imageeditmodel.js MARKUP_RE without GIF, which
// can be animated: an enhanced or rotated GIF would lose its animation). The desktop wallpaper takes PNG and JPEG
// only, as Settings → Wallpaper's "your own pictures" (the wallpaper-image action's own rule).
export const IMAGE_RE = /\.(png|jpe?g|webp|bmp|tiff?|heic|heif|avif)$/i;
export const WALLPAPER_RE = /\.(png|jpe?g)$/i;
// at most this many pictures rotated from one click (one after another)
export const MAX_ROTATE = 50;

const isImage = (e) => !!e && !e.dir && IMAGE_RE.test(String(e.name || ''));

// What the menu shows for a selection. sel: [{ name, dir }]; models: the installed model ids (upscaleModels());
// writable: Files can write in the pictures' folder (its wDir).
//   lumo:  null, or { enhance: [model ids, in UPSCALE_MODELS order], getTools: bool }
//          Enhance is for ONE picture (lord-upscale runs a job at a time and one takes seconds to minutes) in a folder
//          Files can write in (the result goes next to it). With no model installed it offers "Get AI image tools…"
//          instead (Settings → AI → Image), wherever the picture is.
//   quick: null, or { wallpaper: bool, rotate: bool }: the wallpaper for one PNG or JPEG; rotating needs the folder
//          writable (in place for PNG and JPEG, else a rotated copy: imageeditmodel.js savePlan) and ≤ MAX_ROTATE.
// A selection with anything that isn't such a picture (a folder, a document, a GIF) gets neither.
export function imageMenu(sel, { models = [], writable = false } = {}) {
  const list = Array.isArray(sel) ? sel : [];
  if (!list.length || !list.every(isImage)) return { lumo: null, quick: null };
  const have = new Set(models || []);
  const installed = UPSCALE_MODELS.filter((m) => have.has(m));
  const one = list.length === 1;
  let lumo = null;
  if (!installed.length) lumo = { enhance: [], getTools: true };
  else if (one && writable) lumo = { enhance: installed, getTools: false };
  const wallpaper = one && WALLPAPER_RE.test(String(list[0].name || ''));
  const rotate = !!writable && list.length <= MAX_ROTATE;
  return { lumo, quick: wallpaper || rotate ? { wallpaper, rotate } : null };
}
