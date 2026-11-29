// themesmovedmodel.js — official themes that left LordOS, and what happens to someone who used one (plain data and pure
// functions, tested by server/tests/themes_moved_test.mjs).
//
// 0.8.9.6.3: Celeste is no longer one of LordOS's themes. It was made by Reddit user u/ExcuseOutside4981 (inspired by
// Caelestia Shell) and adapted by the LordOS team; it is a community theme now, in lordbasex/LordOS-themes-community, and
// installs from a file (Settings → Appearance → Install from a File…). A person whose desktop style was Celeste gets Flow
// (settings.theme "default") once, by the per-user migration in settings.js, with every other setting kept (the
// wallpaper, the accent, themeOptions.celeste for when they install it again), and one notification that says where it
// went (themeswitch.jsx noticeMovedTheme).
export const MOVED_THEMES = Object.freeze({
  celeste: Object.freeze({ name: 'Celeste', author: 'u/ExcuseOutside4981' }),
});
export const MOVED_TO = 'default';           // Flow

// The settings after the migration: an official theme that left becomes Flow, and settings.themeMoved remembers which,
// until the notification is shown. Anything else is returned as it was, and so is a theme the person already installed
// from a file under that id (installed(id) true: the community Celeste, chosen before this ran).
export function moveRetiredTheme(s, installed = () => false) {
  if (!s || typeof s !== 'object' || typeof s.theme !== 'string' || !Object.hasOwn(MOVED_THEMES, s.theme)) return s;
  let mine = false;
  try { mine = installed(s.theme) === true; } catch (e) { mine = false; }
  if (mine) return s;
  return { ...s, theme: MOVED_TO, themeMoved: s.theme };
}

// What the one notification says, or null: { name, author } of the theme that left.
export function movedThemeNotice(s) {
  const id = s && typeof s.themeMoved === 'string' ? s.themeMoved : null;
  return id && Object.hasOwn(MOVED_THEMES, id) ? MOVED_THEMES[id] : null;
}
