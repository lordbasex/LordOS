// upscale_model_test.mjs — the pure parts of image upscaling (sdk/upscalemodel.js): which rows Files' right-click menu
// shows on pictures (✨ Alma: Enhance image ×4 per installed model or "Get AI image tools…"; Quick actions: wallpaper,
// rotate) and the result's name. node server/tests/upscale_model_test.mjs
import { UPSCALE_MODELS, UPSCALE_PACKAGES, IMAGE_RE, WALLPAPER_RE, MAX_ROTATE, imageMenu, enhancedName } from '../../sdk/upscalemodel.js';

let ok = 0, bad = 0;
const eq = (name, a, b) => {
  if (JSON.stringify(a) === JSON.stringify(b)) ok++;
  else { bad++; console.error(`FAIL ${name}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`); }
};
const f = (name) => ({ name, path: `/home/u/Pictures/${name}` });
const both = ['x4plus', 'x4plus-anime'];

// ---- the catalog ----
eq('two models, x4plus first', UPSCALE_MODELS, ['x4plus', 'x4plus-anime']);
eq('their packages', UPSCALE_MODELS.map((m) => UPSCALE_PACKAGES[m]), ['lordos-ai-esrgan-x4', 'lordos-ai-esrgan-x4-anime']);
eq('pictures lord-media decodes', ['a.png', 'b.JPG', 'c.jpeg', 'd.webp', 'e.bmp', 'f.tif', 'g.heic', 'h.avif'].map((n) => IMAGE_RE.test(n)), [true, true, true, true, true, true, true, true]);
eq('not GIF (it can be animated), not documents', ['a.gif', 'b.pdf', 'c.png.txt', 'png'].map((n) => IMAGE_RE.test(n)), [false, false, false, false]);
eq('the wallpaper takes PNG and JPEG', ['a.png', 'b.jpg', 'c.JPEG', 'd.webp'].map((n) => WALLPAPER_RE.test(n)), [true, true, true, false]);

// ---- the menu ----
const none = { alma: null, quick: null };
eq('nothing selected: no submenus', imageMenu([], { models: both, writable: true }), none);
eq('not an array: no submenus', imageMenu(null, { models: both, writable: true }), none);
eq('a document: no submenus', imageMenu([f('notes.pdf')], { models: both, writable: true }), none);
eq('a folder named like a picture: no submenus', imageMenu([{ name: 'shots.png', dir: true }], { models: both, writable: true }), none);
eq('a non-image mixed in: no submenus', imageMenu([f('a.png'), f('b.txt')], { models: both, writable: true }), none);
eq('a GIF mixed in: no submenus', imageMenu([f('a.png'), f('b.gif')], { models: both, writable: true }), none);

eq('a picture, no model: Get AI image tools only', imageMenu([f('a.png')], { models: [], writable: true }).alma, { enhance: [], getTools: true });
eq('… wherever it is (read-only folder too)', imageMenu([f('a.png')], { models: [], writable: false }).alma, { enhance: [], getTools: true });
eq('… and several pictures too', imageMenu([f('a.png'), f('b.jpg')], { models: [] }).alma, { enhance: [], getTools: true });
eq('one model: only that item', imageMenu([f('a.png')], { models: ['x4plus-anime'], writable: true }).alma, { enhance: ['x4plus-anime'], getTools: false });
eq('the other one', imageMenu([f('a.png')], { models: ['x4plus'], writable: true }).alma, { enhance: ['x4plus'], getTools: false });
eq('both, in catalog order', imageMenu([f('a.jpg')], { models: ['x4plus-anime', 'x4plus'], writable: true }).alma, { enhance: both, getTools: false });
eq('an unknown model id is ignored', imageMenu([f('a.jpg')], { models: ['x8'], writable: true }).alma, { enhance: [], getTools: true });
eq('multi-selection with models: no Enhance (one job at a time)', imageMenu([f('a.png'), f('b.png')], { models: both, writable: true }).alma, null);
eq('read-only folder with models: no Enhance (the result goes next to it)', imageMenu([f('a.png')], { models: both, writable: false }).alma, null);

eq('one PNG, writable: wallpaper and rotate', imageMenu([f('a.png')], { models: both, writable: true }).quick, { wallpaper: true, rotate: true });
eq('one WebP: rotate only (the wallpaper takes PNG/JPEG)', imageMenu([f('a.webp')], { writable: true }).quick, { wallpaper: false, rotate: true });
eq('read-only folder: the wallpaper still (a copy goes to the home)', imageMenu([f('a.jpg')], { writable: false }).quick, { wallpaper: true, rotate: false });
eq('read-only WebP: no Quick actions', imageMenu([f('a.webp')], { writable: false }).quick, null);
eq('several pictures: rotate, no wallpaper', imageMenu([f('a.png'), f('b.jpg')], { writable: true }).quick, { wallpaper: false, rotate: true });
const many = Array.from({ length: MAX_ROTATE + 1 }, (_, i) => f(`p${i}.png`));
eq('too many to rotate at once: no Quick actions', imageMenu(many, { writable: true }).quick, null);
eq('… the most that rotate', imageMenu(many.slice(0, MAX_ROTATE), { writable: true }).quick, { wallpaper: false, rotate: true });
eq('defaults: not writable, no models', imageMenu([f('a.png')]), { alma: { enhance: [], getTools: true }, quick: { wallpaper: true, rotate: false } });

// ---- the result's name ----
eq('a PNG', enhancedName('photo.png'), 'photo (×4).png');
eq('a JPEG becomes a PNG', enhancedName('IMG_0001.JPG'), 'IMG_0001 (×4).png');
eq('only the last extension goes', enhancedName('archive.tar.webp'), 'archive.tar (×4).png');
eq('a dotfile keeps its name', enhancedName('.hidden'), '.hidden (×4).png');
eq('no extension', enhancedName('scan'), 'scan (×4).png');
eq('empty: image', enhancedName(''), 'image (×4).png');
const taken = new Set(['photo (×4).png', 'photo (×4) 2.png']);
eq('taken names are skipped', enhancedName('photo.jpg', (n) => taken.has(n)), 'photo (×4) 3.png');
yes('never the original name', enhancedName('a (×4).png') !== 'a (×4).png');
yes('every name fails: still a new one', /^x \(×4\) \d+\.png$/.test(enhancedName('x.png', () => true)));

function yes(name, v) { eq(name, !!v, true); }
console.log(`upscale-model-test: ${ok} passed, ${bad} failed`);
process.exit(bad ? 1 : 0);
