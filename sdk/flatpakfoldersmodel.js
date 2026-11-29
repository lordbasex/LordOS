// flatpakfoldersmodel.js — what the desktop decides about the folders a Flatpak app may change (flatpakfolders.jsx;
// server/src/fpfolders.h; docs/FLATPAK.md, "Folders an app may change"). Pure: tested by
// server/tests/flatpak_folders_model_test.mjs. lord-server checks every folder again; nothing here widens what it allows.

// "Open with" a Flatpak app (lord.flatpak.openFolder's kind, the person's answer, whether the app is running) → the steps,
// in order: 'only' (remember "Only this file"), 'allow' (add the folder to the list), 'launch', 'notice' (the change
// applies the next time the app starts). Asked and cancelled: nothing. While the app runs, a new launch hands the file to
// the running instance, whose view was made without the folder: the file goes first (a lent copy, as before), the folder
// is added after, and the person is told it applies the next time.
export function openSteps(kind, answer, running) {
  if (kind !== 'ask') return ['launch'];
  if (answer === 'file') return ['only', 'launch'];
  if (answer === 'folder') return running ? ['launch', 'allow', 'notice'] : ['allow', 'launch'];
  return [];
}

// Files' "Let a Flatpak app save here…" and Settings' Add…: the folder is added; while the app runs, told it applies later
export const grantSteps = (running) => (running ? ['allow', 'notice'] : ['allow']);

// lord.flatpak.folderOk / allowFolder's "why" → the catalog key that says it to the person
const WHY = ['path', 'notdir', 'outside', 'root', 'hidden', 'protected', 'app', 'full', 'write'];
export const whyKey = (why) => `flathub.folders.why.${WHY.includes(why) ? why : 'write'}`;

// One app's lists from lord.flatpak.folders(): { allow: [{ path, ok }], only: [path] }, sorted by path; anything of the
// wrong shape is left out
export function listFor(data, id) {
  const a = data && data.apps && typeof data.apps === 'object' && Object.prototype.hasOwnProperty.call(data.apps, id) ? data.apps[id] : null;
  const allow = Array.isArray(a?.allow) ? a.allow.filter((x) => x && typeof x.path === 'string' && x.path.startsWith('/'))
    .map((x) => ({ path: x.path, ok: x.ok === true })) : [];
  const only = Array.isArray(a?.only) ? a.only.filter((p) => typeof p === 'string' && p.startsWith('/')) : [];
  const by = (x, y) => (x < y ? -1 : x > y ? 1 : 0);
  return { allow: allow.sort((x, y) => by(x.path, y.path)), only: only.slice().sort(by) };
}

// The installed Flatpak apps among the launcher's (sdk/apps.js useLauncherApps), one per id, by name
export function flatpakApps(apps, compare = (a, b) => a.localeCompare(b)) {
  const seen = new Set();
  const out = [];
  for (const a of apps || []) {
    if (!a || a.kind !== 'flatpak' || typeof a.flatpakId !== 'string' || seen.has(a.flatpakId)) continue;
    seen.add(a.flatpakId);
    out.push({ id: a.flatpakId, name: a.name || a.flatpakId, Icon: a.Icon });
  }
  return out.sort((x, y) => compare(x.name, y.name));
}

// A folder as the person reads it: "~/…" inside the home, else the whole path
export function shownPath(path, home) {
  if (typeof path !== 'string') return '';
  if (home && path === home) return '~';
  if (home && path.startsWith(`${home}/`)) return `~/${path.slice(home.length + 1)}`;
  return path;
}

// The folder's own name for a title ("qa-flatpak")
export const folderName = (path) => (typeof path === 'string' && path.includes('/') ? path.slice(path.lastIndexOf('/') + 1) || path : String(path || ''));
