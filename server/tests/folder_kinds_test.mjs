// folder_kinds_test.mjs — the special folders of Files and the file dialog (GitHub #303, sdk/folderkinds.js) and their
// glyphs (sdk/folderglyphs.js): which path is which kind, from user-dirs.dirs or the usual names, and that every kind
// has a drawing.
import assert from 'node:assert';
import { FOLDER_KINDS, folderKindMap, folderKindOf, xdgPath } from '../../sdk/folderkinds.js';
import { folderGlyphPixels, GLYPH_FOLDER_KINDS, lineWidth, folderGlyphCacheSize } from '../../sdk/folderglyphs.js';

const H = '/home/ana';
// a French system: the names come from user-dirs.dirs (the reporter's Bureau, Téléchargements…)
const fr = `# written by xdg-user-dirs-update
XDG_DESKTOP_DIR="$HOME/Bureau"
XDG_DOWNLOAD_DIR="$HOME/Téléchargements"
XDG_TEMPLATES_DIR="$HOME/Modèles"
XDG_PUBLICSHARE_DIR="$HOME/Public"
XDG_DOCUMENTS_DIR="$HOME/Documents"
XDG_MUSIC_DIR="$HOME/Musique"
XDG_PICTURES_DIR="$HOME/Images"
XDG_VIDEOS_DIR="$HOME/Vidéos"
`;
let m = folderKindMap(H, fr, new Set());
const at = (p) => folderKindOf(p, m);
assert.equal(at(H), 'home');
assert.equal(at(`${H}/Bureau`), 'desktop');
assert.equal(at(`${H}/Téléchargements`), 'downloads');
assert.equal(at(`${H}/Modèles`), 'templates');
assert.equal(at(`${H}/Public`), 'public');
assert.equal(at(`${H}/Images`), 'pictures');
assert.equal(at(`${H}/Vidéos`), 'videos');
assert.equal(at(`${H}/Musique`), 'music');
assert.equal(at(`${H}/Documents/`), 'documents', 'a trailing slash is the same folder');
// LordOS's own
assert.equal(at(`${H}/Cloud`), 'cloud');
assert.equal(at(`${H}/Machines`), 'machines');
assert.equal(at(`${H}/Notes`), 'notes');
// ordinary folders, files and other homes
assert.equal(at(`${H}/Desktop`), null, 'the English name is not the desktop when user-dirs.dirs names another');
assert.equal(at(`${H}/Bureau/x`), null);
assert.equal(at('/home/bob/Documents'), null);
assert.equal(at(''), null);
assert.equal(folderKindOf(`${H}/Bureau`, null), null);

// without user-dirs.dirs: the usual names of the folders there are (English, Spanish, Portuguese)
m = folderKindMap(H, '', new Set(['Escritorio', 'Documentos', 'Descargas', 'Music', 'Videos', 'Plantillas']));
assert.equal(folderKindOf(`${H}/Escritorio`, m), 'desktop');
assert.equal(folderKindOf(`${H}/Descargas`, m), 'downloads');
assert.equal(folderKindOf(`${H}/Music`, m), 'music');
assert.equal(folderKindOf(`${H}/Plantillas`, m), 'templates');
assert.equal(folderKindOf(`${H}/Pictures`, m), null, 'a folder that is not there is not guessed');

// a key set to "$HOME" turns the folder off (xdg-user-dirs), and only that one: no guessing from the usual names
m = folderKindMap(H, 'XDG_TEMPLATES_DIR="$HOME/"\nXDG_PUBLICSHARE_DIR="$HOME"\n', new Set(['Templates', 'Public', 'Music']));
assert.equal(folderKindOf(`${H}/Templates`, m), null);
assert.equal(folderKindOf(`${H}/Public`, m), null);
assert.equal(folderKindOf(`${H}/Music`, m), 'music', 'a key not in the file still uses the usual name');
assert.equal(folderKindOf(H, m), 'home', 'the home folder stays the home folder');
// absolute paths are kept; ".." and relative ones are not
assert.equal(xdgPath('XDG_MUSIC_DIR="/data/music"', 'MUSIC', H), '/data/music');
assert.equal(xdgPath('XDG_MUSIC_DIR="$HOME/../bob/Music"', 'MUSIC', H), null);
assert.equal(xdgPath('XDG_MUSIC_DIR="Music"', 'MUSIC', H), null);
// the first kind wins when two keys name one folder
m = folderKindMap(H, 'XDG_DESKTOP_DIR="$HOME/Stuff"\nXDG_DOCUMENTS_DIR="$HOME/Stuff"\n', new Set());
assert.equal(folderKindOf(`${H}/Stuff`, m), 'desktop');
// Cloud, Machines and Notes are LordOS's own: an xdg folder named so keeps its xdg kind
m = folderKindMap(H, 'XDG_DOCUMENTS_DIR="$HOME/Notes"\n', new Set());
assert.equal(folderKindOf(`${H}/Notes`, m), 'documents');
assert.equal(folderKindMap('', fr, new Set()).size, 0);

// every kind has a glyph, and the sidebar's other Favorites too
for (const k of [...FOLDER_KINDS, 'recent', 'apps', 'folder']) assert.ok(GLYPH_FOLDER_KINDS.includes(k), `glyph for ${k}`);
for (const k of GLYPH_FOLDER_KINDS) {
  for (const size of [7, 16, 44, 113]) {
    const px = folderGlyphPixels(k, size, '#0a84ff');
    assert.equal(px.width, size <= 64 ? size * 2 : size, `${k} at ${size}`);
    assert.equal(px.data.length, px.width * px.height * 4);
    let ink = 0;
    for (let i = 3; i < px.data.length; i += 4) if (px.data[i] > 160) ink++;
    const frac = ink / (px.width * px.height);
    assert.ok(frac > 0.02 && frac < (size < 10 ? 0.7 : 0.5), `${k} at ${size} draws something, not a block (${frac.toFixed(3)})`);
    // one colour: only the alpha changes
    for (let i = 0; i < px.data.length; i += 4) if (px.data[i + 3]) { assert.deepEqual([px.data[i], px.data[i + 1], px.data[i + 2]], [10, 132, 255]); break; }
  }
}
// the same drawing is the same object (the engine doesn't upload it again); an rgba colour keeps its alpha
assert.equal(folderGlyphPixels('home', 16, '#0a84ff'), folderGlyphPixels('home', 16, '#0a84ff'));
const half = folderGlyphPixels('music', 20, 'rgba(12,74,156,0.5)');
assert.ok(Math.max(...half.data.filter((_, i) => i % 4 === 3)) <= 128);
assert.equal(folderGlyphPixels('nope', 16, '#fff'), null);
assert.equal(folderGlyphPixels('home', 0, '#fff'), null);
assert.ok(lineWidth(8) > lineWidth(16) && lineWidth(16) > lineWidth(48), 'small glyphs get a heavier line');
assert.ok(folderGlyphCacheSize() <= 300);
console.log('folder-kinds-test: ok');
