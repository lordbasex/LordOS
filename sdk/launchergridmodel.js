// launchergridmodel.js — what the app launcher's grid shows (0.8.9.6.4): terminal programs are left out unless the
// person turns on Settings → Desktop & Dock → App launcher → Show terminal programs (settings.launcherTerminalApps).
// LordOS has its own Terminal, so these are noise in a grid of apps:
//   - Linux .desktop entries with Terminal=true (fish, htop, mc, LordOS's Toolkit Audit…): they open in a Terminal tab,
//   - other terminal emulators: Categories with TerminalEmulator, or a known emulator's desktop id (foot, footclient,
//     foot-server, xterm, uxterm…), for the packages that leave the category out.
// Only Linux apps (kind 'linux') are ever left out: LordOS's own apps (the Terminal among them), .lpk packages, web apps,
// Flatpak apps (each one installed on purpose from the Store) and a machine's guest apps always show. A hidden entry
// still launches (launchApp, the Dock, Open with) and the system search (Spotlight) still finds it by name.
// Pure logic, no LordOS imports: tests in server/tests/launcher_grid_model_test.mjs.

// Desktop ids of terminal emulators (the .desktop file's name without ".desktop", lower case), for packages whose
// entry doesn't list TerminalEmulator.
export const TERMINAL_EMULATOR_IDS = new Set([
  'foot', 'footclient', 'foot-server', 'org.codeberg.dnkl.foot', 'org.codeberg.dnkl.footclient', 'org.codeberg.dnkl.foot-server',
  'xterm', 'uxterm', 'debian-xterm', 'debian-uxterm', 'lxterm', 'koi8rxterm',
  'rxvt', 'urxvt', 'rxvt-unicode', 'urxvt-tabbed', 'mlterm', 'st', 'stterm',
  'org.gnome.terminal', 'gnome-terminal', 'org.gnome.console', 'org.gnome.ptyxis', 'kgx',
  'org.kde.konsole', 'konsole', 'org.kde.yakuake', 'yakuake',
  'xfce4-terminal', 'mate-terminal', 'lxterminal', 'qterminal', 'terminator', 'tilix', 'com.gexperts.tilix',
  'sakura', 'terminology', 'guake', 'tilda', 'cool-retro-term', 'kitty', 'alacritty', 'org.wezfurlong.wezterm',
  'com.mitchellh.ghostty', 'contour', 'org.contourterminal.contour', 'rio', 'deepin-terminal', 'eterm', 'aterm',
]);

const categoryList = (a) => String(a?.categories || '').split(';').map((c) => c.trim()).filter(Boolean);

// A launcher entry (useLauncherApps' shape) that is a terminal program: a Linux app that runs in a terminal or is one.
export function isTerminalProgram(a) {
  if (!a || a.kind !== 'linux') return false;
  if (a.terminal) return true;
  if (categoryList(a).includes('TerminalEmulator')) return true;
  const id = String(a.desktopId || '').toLowerCase().replace(/\.desktop$/, '');
  return TERMINAL_EMULATOR_IDS.has(id);
}

// The entries the grid (and its category chips and its own search box) shows: every one when showTerminal is on,
// else the list without terminal programs. The same array back when nothing is left out.
export function launcherGrid(list, showTerminal) {
  if (!Array.isArray(list)) return [];
  if (showTerminal) return list;
  return list.some(isTerminalProgram) ? list.filter((a) => !isTerminalProgram(a)) : list;
}
