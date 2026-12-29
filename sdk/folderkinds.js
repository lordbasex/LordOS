// folderkinds.js — which folders are "special" (GitHub #303): the home folder, the xdg-user-dirs folders (Desktop,
// Documents, Downloads, Music, Pictures, Videos, Templates, Public, under whatever name the system gave them) and
// LordOS's own (~/Cloud, ~/Machines, ~/Notes). Files and the system file dialog draw them with a glyph on the folder
// (sdk/folderglyphs.js); the sidebar draws the glyph alone. Pure: node-tested by server/tests/folder_kinds_test.mjs.

export const FOLDER_KINDS = ['home', 'desktop', 'documents', 'downloads', 'music', 'pictures', 'videos', 'templates', 'public', 'cloud', 'machines', 'notes'];

// [kind, XDG key, names used when user-dirs.dirs is missing (English, Spanish, Portuguese: the system's own languages)]
export const XDG_DIRS = [
  ['desktop', 'DESKTOP', ['Desktop', 'Escritorio', 'Área de Trabalho']],
  ['documents', 'DOCUMENTS', ['Documents', 'Documentos']],
  ['downloads', 'DOWNLOAD', ['Downloads', 'Descargas', 'Transferências']],
  ['pictures', 'PICTURES', ['Pictures', 'Imágenes', 'Imagens']],
  ['music', 'MUSIC', ['Music', 'Música']],
  ['videos', 'VIDEOS', ['Videos', 'Vídeos']],
  ['templates', 'TEMPLATES', ['Templates', 'Plantillas', 'Modelos']],
  ['public', 'PUBLICSHARE', ['Public', 'Público']],
];
// LordOS's own folders in the home folder (sdk/cloud.js, the Machines library, apps/notes/store.js)
export const LORDOS_DIRS = [['cloud', 'Cloud'], ['machines', 'Machines'], ['notes', 'Notes']];

// The folder an XDG key names in user-dirs.dirs ("$HOME/x" or an absolute path), or null. A key set to "$HOME" alone
// (how xdg-user-dirs turns one off) names no folder.
export function xdgPath(conf, key, home) {
  const m = new RegExp(`^XDG_${key}_DIR="([^"\\n]*)"`, 'm').exec(conf || '');
  if (!m) return null;
  let p = m[1].replace(/^\$HOME(?=\/|$)/, home).replace(/\/+$/, '');
  if (!p.startsWith('/') || p === home || p.split('/').includes('..')) return null;
  return p;
}

// path → kind, for a home folder. conf: user-dirs.dirs' text ('' when missing); existing: the names of the home
// folder's folders (a Set, or what answers has(name)), for the names used without user-dirs.dirs.
export function folderKindMap(home, conf, existing) {
  const map = new Map();
  if (!home) return map;
  map.set(home, 'home');
  const has = existing || new Set();
  for (const [kind, key, names] of XDG_DIRS) {
    let p = xdgPath(conf, key, home);
    // without the key, the usual names; a key that turns the folder off ("$HOME") names none
    if (!p && !new RegExp(`^XDG_${key}_DIR=`, 'm').test(conf || '')) { const n = names.find((x) => has.has(x)); if (n) p = `${home}/${n}`; }
    if (p && !map.has(p)) map.set(p, kind);
  }
  for (const [kind, name] of LORDOS_DIRS) { const p = `${home}/${name}`; if (!map.has(p)) map.set(p, kind); }
  return map;
}

// The kind of a folder, or null for an ordinary one.
export const folderKindOf = (path, map) => (path && map ? map.get(String(path).replace(/(.)\/+$/, '$1')) || null : null);
