// The LordOS wallpaper collection (assets/wallpapers/, built by tools/gen-wallpapers.mjs; see its
// README.md). Themes add it to their own wallpapers (tokens `wallpapers`), and Settings → Wallpaper
// groups them by `category`. Each entry: { id, category, nameKey, name, src, thumb, variants }.
//   src       the base image (the original size), `asset:` path
//   thumb     320×180 for grids (Settings, Control Center); never decode the full image for those
//   variants  [{ w, h, src }] from small to large: wallpaperSrc() picks the one that fits a screen
import index from '../assets/wallpapers/index.json';
import catalog from '../assets/wallpapers/motion.json';
import { DEFAULT_WALLPAPER, wallpaperEnglishName } from './wallpapermodel.js';
import { catalogOnly, twinMap, stillOf, stillWallpaper, storeIndex, withTwin } from './wallpapergallery.js';
import { settings } from './settings.js';
import { createStore } from './store.js';
import { cleanThemeMeta } from './thememeta.js';
import { wallpaperIdFor as wallpaperIdForModel } from './wallpapermodel.js';

// The desktop of a user who never chose one (settings.wallpaper null, sdk/settings.js) and the fallback for an
// unknown id, unless the theme names its own (theme.json "wallpaper": { "default" }, tokens.defaultWallpaper: Lord
// Workspaces' is Cyberpunk City HD's panorama).
export { DEFAULT_WALLPAPER } from './wallpapermodel.js';
// The login screen's background (themes/greeter; the remote login page serves the same image
// through themes/greeter/assets/background.jpg, a link to it).
export const GREETER_WALLPAPER = 'crystal-crown';

// Categories in the order Settings shows them; a theme's own wallpapers come after.
export const WALLPAPER_CATEGORIES = ['signature', 'lumo', 'cosmos', 'cyberpunk', 'gradients'];

export const lordosWallpapers = index.map((e) => ({
  id: e.id,
  category: e.category,
  nameKey: `shell.wallpaper.${e.id}`,
  name: wallpaperEnglishName(e.id),
  src: `asset:wallpapers/${e.file}`,
  thumb: `asset:wallpapers/${e.thumb}`,
  variants: e.variants.map((v) => ({ w: v.w, h: v.h, src: `asset:wallpapers/${v.file}` })),
}));

// The image to draw a wallpaper with on an area of `width`×`height` device pixels (objectFit
// 'cover'): the smallest variant that covers the area, or the largest one there is. With only the
// 1920×1080 base that is always the base; an @3840x2160 file (or a catalog twin's 4K, withTwin) is used by itself
// on screens bigger than the base.
export function wallpaperSrc(w, width, height) {
  const list = (w && w.variants) || [];
  if (!list.length) return w ? w.src : null;
  for (const v of list) {
    const s = Math.max(width / v.w, height / v.h);    // cover scale
    if (s <= 1) return v.src;
  }
  return list[list.length - 1].src;
}

// A picture of the user's own (Settings → Wallpaper): the id is `image:<name>`, and the copy lives in their home, made
// by the wallpaper-image action. It works in every theme, because themes all go through findWallpaper and wallpaperSrc.
export const USER_WALLPAPER = /^image:([0-9a-f]{16})$/;
export const userWallpaperName = (id) => (USER_WALLPAPER.exec(id || '') || [])[1] || null;
// (QA of 0.8.9.6.2, BUG-H) A community theme calls findWallpaper from its own code, where lord.fs is refused: the home
// folder is read once when the SDK loads, and whether the picture is there is checked by LordOS's own code (when the SDK
// loads and whenever the settings change, warmWallpapers) and kept, so the theme's call only reads what was found.
// A check that can't run (refused) is never kept: the picture's entry is what LordOS found last, or none.
const HOME = (() => { try { return typeof lord !== 'undefined' && lord.fs ? String(lord.fs.home() || '') : ''; } catch (e) { return ''; } })();
export const USER_WALLPAPER_DIR = HOME ? `${HOME}/.local/share/lordos/wallpapers` : '';
const userChecked = new Map();            // id → entry | null
function userWallpaper(id) {
  const name = userWallpaperName(id);
  if (!name || !USER_WALLPAPER_DIR) return null;
  if (userChecked.has(id)) return userChecked.get(id);
  const base = `${USER_WALLPAPER_DIR}/${name}`;
  let there;
  try { there = !!lord.fs.stat(`${base}.jpg`); } catch (e) { return null; }    // refused (a theme's call): not kept
  const e = there ? { id, category: 'mine', nameKey: 'settings.wallpaperImage.name', name: 'Your picture', src: `${base}.jpg`, thumb: `${base}.thumb.jpg` } : null;
  userChecked.set(id, e);                 // deleted: the default one
  return e;
}

// How many of their own pictures a person keeps (settings.wallpaperImages, newest first): Settings → Wallpaper and Files'
// Set as Wallpaper add to the front and the oldest leave the list. 12 until 0.8.10.3, when Your pictures became a
// slideshow and a folder can be added at once (GitHub #478).
export const MAX_WALLPAPER_IMAGES = 60;
// The person's own pictures that are still on disk, as wallpaper entries (category 'mine'): Settings' Your pictures and
// the slideshow (sdk/slideshow.jsx withDownloadedStills).
export const myWallpapers = (s) => (Array.isArray(s && s.wallpaperImages) ? s.wallpaperImages : []).map((id) => userWallpaper(id)).filter(Boolean);

// A still picture of the catalog (Settings → Wallpaper's Abstract, Epic and Anime collections, 0.8.9.6.2): the id is
// `cat:<catalog id>`, and its files are the ones wallpaper-get keeps in /var/lib/lordos/wallpapers/<sha256>.jpg (shared
// by every user, read-only for them). Only the variants on disk are offered, so each display draws the one that covers
// it (wallpaperSrc: Auto) or the one settings.wallpaperQuality names ('hd', '4k'). Not on disk (removed, or another
// computer's settings): null, and the theme's default shows. Works in every theme, on the login screen and in the
// slideshow, which all go through findWallpaper. The rules are in wallpapergallery.js.
export const STILL_STORE = '/var/lib/lordos/wallpapers';
// The catalog's pictures of their own (cat:<id>), and its twins of built-in pictures: an item with a built-in's id is
// that built-in's 4K (Cyberpunk City HD today), never a second wallpaper. The rules are in wallpapergallery.js.
export const stillItems = catalogOnly(catalog.items, index.map((e) => e.id));
export const twinItems = twinMap(catalog.items, index.map((e) => e.id));
export const stillThumb = (it) => `asset:wallpapers/motion/${it.id}.thumb.jpg`;
// The store's listing, read again at most every 10 s (a theme asks on each render), or at once after a change here.
export const stillStore = createStore(0);           // bumped when the listing changes: downloads, removals
let storeList = null, storeAt = 0;
// In a community theme's session (lord.themeCall exists only there) the theme's own calls (findWallpaper, a built-in
// picture's catalog twin) never read the listing: lord.fs is refused under its policy, and each attempt was logged as a
// refusal. LordOS's own timer, started here in LordOS's code, reads it every 10 s instead (0.8.9.6.3).
const communitySession = typeof lord !== 'undefined' && typeof lord.themeCall === 'function';
export function stillFiles(fresh = false) {
  if (fresh || !storeList || (!communitySession && Date.now() - storeAt > 10000)) {
    // a listing that can't be read (refused: a community theme's call) keeps the last one LordOS read
    let list = null;
    try { list = lord.fs.list(STILL_STORE) || []; } catch (e) { list = storeList ? null : []; }
    if (list) { storeList = storeIndex(list); storeAt = Date.now(); }
  }
  return storeList;
}
export function refreshStillFiles() { stillFiles(true); stillStore.set((n) => n + 1); }
// unref: under node (the scenes stub lord.themeCall) a plain interval kept the process alive and the scene never ended
if (communitySession) { try { stillFiles(true); const t = setInterval(() => stillFiles(true), 10000); t?.unref?.(); } catch (e) { /* no timers (tests) */ } }
const quality = () => { try { return settings.get().wallpaperQuality; } catch (e) { return 'auto'; } };
function catalogWallpaper(id) {
  const cid = stillOf(id);
  if (!cid) return null;
  const it = stillItems.find((x) => x.id === cid);
  return it ? stillWallpaper(it, stillFiles(), { quality: quality(), store: STILL_STORE, thumb: stillThumb }) : null;
}
// Every catalog picture on this computer, as wallpaper entries (the slideshow's collections, sdk/slideshow.jsx).
export const downloadedStills = () => stillItems.map((it) => stillWallpaper(it, stillFiles(), { quality: quality(), store: STILL_STORE, thumb: stillThumb })).filter(Boolean);

// The wallpaper chosen in the settings, among a theme's list; def: the theme's default (tokens.defaultWallpaper).
// A built-in picture with a catalog twin comes with the twin's 4K file once it is on disk (withTwin), per quality.
export const withTwinFile = (w) => (w && twinItems.has(w.id) ? withTwin(w, twinItems.get(w.id), stillFiles(), { quality: quality(), store: STILL_STORE }) : w);
const builtinFind = (list, id) => withTwinFile((list || []).find((w) => w.id === id) || null);
// def may be a catalog picture (a theme's own, cat:<id>): it stands for a person who never chose one (no id). Until the
// catalog's file is on this computer (that picture asked for: no id, or the default itself as wallpaperIdFor gives it), a
// picture of the theme's own list with the catalog id (a bundled copy: Luna's
// Paper hills, Celeste's Shooting stars) shows instead, else LordOS's default. A choice that is gone falls back to the
// built-in pictures, as before.
export const findWallpaper = (list, id, def = themeDefaultWallpaper()) => builtinFind(list, id || def) || userWallpaper(id) || catalogWallpaper(id || def)
  || ((id || def) === def && stillOf(def) ? builtinFind(list, stillOf(def)) : null)
  || builtinFind(list, def) || builtinFind(list, DEFAULT_WALLPAPER) || withTwinFile((list || [])[0] || null);

// The small image for a picker (falls back to the full one for theme wallpapers without a thumb).
export const wallpaperThumb = (w) => (w && (w.thumb || w.src)) || null;

// (0.8.9.6.3) Each theme's own picture for someone who never chose one: theme.json "wallpaper": { "id" } (Flow's Alma
// Celestial, Classic's Royal Waves, Workspaces' Cyberpunk City HD panorama, Luna's Paper hills; a community theme's
// too). A built-in picture by its id; a picture of the catalog (Settings → Wallpaper's collections) as cat:<id>, which
// shows once it is on this computer (findWallpaper falls back to LordOS's default until then); anything else: none.
const BUILTIN_IDS = new Set(index.map((e) => e.id));
export function themeWallpaperRef(id) {
  if (typeof id !== 'string' || !id) return null;
  if (BUILTIN_IDS.has(id)) return id;
  return stillItems.some((it) => it.id === id) ? `cat:${id}` : null;
}
// the picture for a theme's entry (themes.list) or theme.json, or null
export const themeWallpaperFor = (entry) => themeWallpaperRef(entry && (entry.wallpaperId || entry.wallpaperDefault));
// The running theme's picture (each theme runs in a JS context of its own, so it is read once), else LordOS's default.
// Read from lord.themes.list by LordOS's code when the SDK loads (below), before any theme's code runs.
let runningDefault;
export function themeDefaultWallpaper() {
  if (runningDefault === undefined) {
    runningDefault = null;
    try {
      const cur = (typeof lord !== 'undefined' && lord.themes && typeof lord.themes.list === 'function' ? lord.themes.list() : []).find((t) => t && t.current);
      let meta = {};
      try { meta = cur && cur.meta ? JSON.parse(cur.meta) : {}; } catch (e) { meta = {}; }
      runningDefault = cur ? themeWallpaperFor(cleanThemeMeta(meta, cur.id)) : null;
    } catch (e) { runningDefault = null; }
  }
  return runningDefault || DEFAULT_WALLPAPER;
}

// One wallpaper per display (every theme): the rules are in wallpapermodel.js, tested with node. Without `def`, the
// running theme's own picture is the default (themeDefaultWallpaper).
export { displayWallpaperKey, wallpaperPatch, displayLabel } from './wallpapermodel.js';
export const wallpaperIdFor = (s, d, def) => wallpaperIdForModel(s, d, def || themeDefaultWallpaper());

// LordOS's own code checks the person's pictures and the catalog's files ahead of any theme's call: when the SDK loads
// and whenever the settings change (a new picture, another display's). Called from LordOS's code only.
let warmKey = null;
export function warmWallpapers() {
  let s = {};
  try { s = settings.get() || {}; } catch (e) { s = {}; }
  const ids = [s.wallpaper, ...Object.values(s.wallpapers && typeof s.wallpapers === 'object' ? s.wallpapers : {})].filter((x) => typeof x === 'string');
  const key = ids.join('|');
  if (key === warmKey) return;            // only when the pictures chosen changed (not on every setting)
  warmKey = key;
  userChecked.clear();
  for (const id of ids) userWallpaper(id);
  stillFiles(true);
}
try { warmWallpapers(); settings.subscribe(warmWallpapers); } catch (e) { /* no settings yet (tests) */ }
try { themeDefaultWallpaper(); } catch (e) { /* no lord.themes (tests) */ }
