// wallpapermodel.js — one wallpaper per display, as plain functions with no imports (server/tests/wallpaper_model_test.mjs);
// sdk/wallpapers.js re-exports them.
// settings.wallpaper is every display's picture; settings.wallpapers = { [display key]: id } gives a display its own.
// A display's key is its connector (DP-2, HDMI-A-1…), never its model's name: three monitors of one model share
// that. The moving wallpapers keep their own per-display map (settings.motion, sdk/motion.jsx).
// The wallpaper of a user who never chose one (settings.wallpaper null since 0.8.9), unless the theme has its own.
export const DEFAULT_WALLPAPER = 'lumo-celestial';
export const displayWallpaperKey = (d) => (d && typeof d.connector === 'string' && d.connector ? d.connector : `#${d?.id ?? 0}`);
// the id of the picture display d shows; def: the theme's default, for a user who never chose one (wallpaper null)
export function wallpaperIdFor(s, d, def = DEFAULT_WALLPAPER) {
  const m = s && s.wallpapers && typeof s.wallpapers === 'object' ? s.wallpapers : null;
  const own = m && d ? m[displayWallpaperKey(d)] : null;
  return typeof own === 'string' && own ? own : (s?.wallpaper || def);
}
// The settings patch for choosing picture `id` for display d, or for all of them (d null). For all: the global
// picture, no display of its own, no moving wallpaper. For one: its own picture, and that display's moving
// wallpaper off (null in settings.motion hides the one for all displays there).
export function wallpaperPatch(s, id, d) {
  if (!d) return { wallpaper: id, wallpapers: {}, motion: {} };
  const k = displayWallpaperKey(d);
  return { wallpapers: { ...(s.wallpapers || {}), [k]: id }, motion: { ...(s.motion || {}), [d.id]: null } };
}
// A display's name in a list of several: its model, and its connector too when two share the model.
export function displayLabel(d, list) {
  const name = d?.name || '';
  const twin = (list || []).filter((x) => (x.name || '') === name).length > 1;
  if (d?.connector && (twin || !name)) return name ? `${name} · ${d.connector}` : d.connector;
  return name || String(d?.id ?? '');
}

// English fallback for a bundled wallpaper's id: "crystal-crown" → "Crystal Crown", "lumo-celestial" → "Celestial",
// "cyberpunk-sky-terrace" → "Sky Terrace". The collection's prefix is no part of the name; Alma's wallpapers kept the ids
// they had when the mascot had another name (lumo-…), and that word is never shown.
export const wallpaperEnglishName = (id) => String(id || '').replace(/^(alma|lumo|cyberpunk)-/, '').split('-').filter(Boolean).map((w) => w[0].toUpperCase() + w.slice(1)).join(' ');
