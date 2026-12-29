// fileglyphs.jsx — file icons, for Files and the system file dialog: folder, document by kind (with
// the extension) and image thumbnails. Drawn with nodes (no images), except the thumbnails and the special folders'
// glyphs (#303, sdk/folderglyphs.js: pixels).
import { View, Text, Image } from '@lordos/runtime';
import { useThumb } from './media.js';
import { kindOf, extOf, isImage, thumbSrc, KIND_COLOR } from './filekinds.js';
import { PackIcon } from './appskins.jsx';
import { folderKindMap, folderKindOf } from './folderkinds.js';
import { folderGlyphPixels } from './folderglyphs.js';
import * as fs from './fs.js';
import { isSafeEntry, isOpenState } from './safemodel.js';
import { safesAvailable, useSafes } from './safe.js';

// The special folders (GitHub #303, sdk/folderkinds.js): the home folder's user-dirs.dirs and folders, read again at
// most every 5 s (a folder renamed in Settings or by xdg-user-dirs-update shows its glyph on the next look).
let kinds = null, kindsAt = 0;
export function specialFolders() {
  const now = Date.now();
  if (kinds && now - kindsAt < 5000) return kinds;
  kindsAt = now;
  try {
    const home = fs.home();
    let conf = '';
    try { conf = fs.read('.config/user-dirs.dirs'); } catch (e) { /* no xdg-user-dirs */ }
    // asked by name, never the whole home folder: a link in it may lead to a computer that doesn't answer (GitHub #698)
    const existing = { has: (name) => { try { return !!lord.fs.stat(`${home}/${name}`).dir; } catch (e) { return false; } } };
    kinds = folderKindMap(home, conf, existing);
  } catch (e) { kinds = new Map(); }
  return kinds;
}
export const folderKindAt = (path) => folderKindOf(path, specialFolders());

// a special folder's glyph alone (the sidebar's, 16 px), in color (the theme's accent)
export function PlaceIcon({ kind, size = 16, color }) {
  const px = folderGlyphPixels(kind, size, color || '#0a84ff');
  return px ? <Image pixels={px} style={{ width: size, height: size }} /> : null;
}

// tint: a tag's color (#rrggbb): the folder is drawn in it instead of blue
const mix = (hex, to, k) => {
  const n = parseInt(hex.slice(1), 16), c = [n >> 16, (n >> 8) & 255, n & 255].map((v) => Math.round(v + (to - v) * k));
  return `#${c.map((v) => v.toString(16).padStart(2, '0')).join('')}`;
};
const rgba = (hex, a) => { const n = parseInt(hex.slice(1), 16); return `rgba(${n >> 16},${(n >> 8) & 255},${n & 255},${a})`; };
// kind: a special folder's (folderkinds.js): its glyph on the folder's front, in a darker shade of the folder
export function FolderGlyph({ size: s, special, tint, kind }) {
  const t = /^#[0-9a-f]{6}$/i.test(tint || '') ? tint : null;
  const tab = t ? mix(t, 0, 0.12) : '#2f8cf0', top = t ? mix(t, 255, 0.45) : '#8fd0ff', bottom = t || '#3c9cff';
  const g = kind && !special ? Math.round(s * 0.44) : 0;
  const px = g >= 7 ? folderGlyphPixels(kind, g, t ? rgba(mix(t, 0, 0.55), 0.6) : 'rgba(12,74,156,0.55)') : null;
  return (
    <View style={{ width: s, height: s, justifyContent: 'center' }}>
      <View style={{ width: s, height: s * 0.8 }}>
        <View style={{ position: 'absolute', left: 0, top: 0, width: s * 0.42, height: s * 0.24, borderRadius: s * 0.07, backgroundColor: tab }} />
        <View style={{ position: 'absolute', left: 0, top: s * 0.11, width: s, height: s * 0.69, borderRadius: s * 0.09,
          background: `linear-gradient(180deg, ${top}, ${bottom})` }} />
        {px ? <Image pixels={px} style={{ position: 'absolute', left: (s - g) / 2, top: s * 0.11 + (s * 0.69 - g) / 2 + s * 0.02, width: g, height: g }} /> : null}
        {special ? <Text style={{ position: 'absolute', left: 0, right: 0, top: s * 0.28, textAlign: 'center', fontSize: s * 0.3,
          fontWeight: 700, color: 'rgba(16,80,160,0.55)' }}>{special}</Text> : null}
      </View>
    </View>
  );
}

// New Folder's button (Files' toolbar and the file dialog's): a folder with a plus on it, as large as the toolbar's
// other glyphs (#303: the 18 px one looked smaller than Back and Forward next to it)
export function NewFolderGlyph({ size = 22 }) {
  return (
    <View style={{ width: size, height: size, justifyContent: 'center' }}>
      <FolderGlyph size={size} />
      <Text style={{ position: 'absolute', left: 0, right: 0, top: size * 0.16, fontSize: Math.round(size * 0.68), lineHeight: Math.round(size * 0.68), fontWeight: 700, color: '#ffffff', textAlign: 'center' }}>+</Text>
    </View>
  );
}

// a key above the band: a file of passwords
function KeyOnPage({ s, color }) {
  const r = s * 0.24, w = Math.max(1, s * 0.05), top = s * 0.18, left = s * 0.13;
  return (
    <View style={{ position: 'absolute', direction: 'ltr', left, top, width: s * 0.48, height: r }}>
      <View style={{ position: 'absolute', left: 0, top: 0, width: r, height: r, borderRadius: r / 2, border: `${w}px solid ${color}` }} />
      <View style={{ position: 'absolute', left: r - w / 2, top: (r - w) / 2, width: s * 0.48 - r, height: w, backgroundColor: color }} />
      <View style={{ position: 'absolute', left: s * 0.32, top: r / 2, width: w, height: s * 0.09, backgroundColor: color }} />
      <View style={{ position: 'absolute', left: s * 0.42, top: r / 2, width: w, height: s * 0.07, backgroundColor: color }} />
    </View>
  );
}

export function DocGlyph({ size: s, kind, ext, dark }) {
  const band = KIND_COLOR[kind] || KIND_COLOR.other;
  return (
    <View style={{ width: s, height: s, alignItems: 'center', justifyContent: 'center' }}>
      <View style={{ width: s * 0.74, height: s * 0.94, borderRadius: s * 0.07, backgroundColor: dark ? '#ececf1' : '#ffffff',
        border: '1px solid rgba(0,0,0,0.18)', overflow: 'hidden', alignItems: 'center', justifyContent: 'flex-end' }}>
        {s >= 32 && ['text', 'code', 'doc'].includes(kind) && [0.22, 0.34, 0.46].map((y) => (
          <View key={y} style={{ position: 'absolute', left: s * 0.12, right: s * 0.12, top: s * y, height: Math.max(1, s * 0.025), backgroundColor: '#c4c4cc' }} />
        ))}
        {kind === 'vault' ? <KeyOnPage s={s} color={band} /> : null}
        <View style={{ width: '100%', height: s * 0.3, backgroundColor: band, alignItems: 'center', justifyContent: 'center' }}>
          {s >= 28 && ext ? <Text style={{ fontSize: Math.max(7, s * 0.17), fontWeight: 700, color: '#fff' }}>{ext.slice(0, 4).toUpperCase()}</Text> : null}
        </View>
      </View>
    </View>
  );
}

// Icon of an entry: folder, thumbnail (images) or document.
// A computer on the network: a screen on its stand; a way into it, a small one.
function ComputerGlyph({ size, way }) {
  const w = size * (way ? 0.7 : 0.86), h = w * 0.62;
  return (
    <View style={{ width: size, height: size, alignItems: 'center', justifyContent: 'center' }}>
      <View style={{ width: w, height: h, borderRadius: size * 0.08, backgroundColor: '#7c8db5', border: `${Math.max(1, size * 0.05)}px solid #4b5a7d` }} />
      <View style={{ width: w * 0.16, height: size * 0.08, backgroundColor: '#4b5a7d' }} />
      <View style={{ width: w * 0.46, height: Math.max(1, size * 0.05), borderRadius: 1, backgroundColor: '#4b5a7d' }} />
    </View>
  );
}

export function EntryIcon({ e, size, dark, thumb = true, tint }) {
  if (e.netWay?.mode === 'share') return <FolderGlyph size={size} />;
  if (e.netHost || e.netWay) return <ComputerGlyph size={size} way={!!e.netWay} />;
  if (e.Icon) return <e.Icon size={size} />;
  if (isSafeEntry(e) && safesAvailable()) return <SafeFileIcon path={e.path} size={size} />;
  const kind = kindOf(e);
  const fk = kind === 'folder' ? (e.folderKind !== undefined ? e.folderKind : folderKindAt(e.path)) : null;
  if (kind === 'folder' && e.locked) {
    // a folder the user can't open (This computer): the system's permissions say no
    return (
      <View style={{ width: size, height: size }}>
        <FolderGlyph size={size} special={e.special} tint={tint} kind={fk} />
        <Text style={{ position: 'absolute', right: 0, bottom: 0, fontSize: Math.max(9, Math.round(size * 0.32)) }}>🔒</Text>
      </View>
    );
  }
  // a style pack's file-type icons (appskins.jsx): 'folder' and each kind (text, code, pdf, image…), else ours; a
  // special folder: the pack's 'folder-<kind>' (folder-documents…), else its 'folder' (told the kind), else ours
  if (kind === 'folder') {
    const own = <PackIcon group="files" name="folder" size={size} props={{ folderKind: fk }} fallback={<FolderGlyph size={size} special={e.special} tint={tint} kind={fk} />} />;
    return fk ? <PackIcon group="files" name={`folder-${fk}`} size={size} fallback={own} /> : own;
  }
  if (thumb && isImage(e) && size >= 32 && e.size < 24 * 1024 * 1024) {
    return (
      <View style={{ width: size, height: size, alignItems: 'center', justifyContent: 'center' }}>
        <Image src={thumbSrc(e.path, size, e)} style={{ width: size, height: size, objectFit: 'contain' }} />
      </View>
    );
  }
  // media (M9): video thumbnails, covers and formats stb cannot read (WebP, HEIC, AVIF), through lord-media
  if (thumb && size >= 32 && (kind === 'video' || kind === 'audio' || (kind === 'image' && !isImage(e) && !/\.svg$/i.test(e.name)))) {
    return <MediaThumb e={e} size={size} kind={kind} dark={dark} />;
  }
  return <PackIcon group="files" name={kind} size={size} fallback={<DocGlyph size={size} kind={kind} ext={extOf(e.name)} dark={dark} />} />;
}

function MediaThumb({ e, size, kind, dark }) {
  const src = useThumb(e.path, size > 128 ? 512 : 256);
  if (!src) return <DocGlyph size={size} kind={kind} ext={extOf(e.name)} dark={dark} />;
  return (
    <View style={{ width: size, height: size, alignItems: 'center', justifyContent: 'center' }}>
      <Image src={src} style={{ width: size, height: size, objectFit: 'contain' }} />
      {kind === 'video' ? (
        <View style={{ position: 'absolute', right: size * 0.06, bottom: size * 0.12, paddingHorizontal: 3, borderRadius: 3, backgroundColor: 'rgba(0,0,0,0.6)' }}>
          <Text style={{ fontSize: Math.max(7, size * 0.11), color: '#fff' }}>▶</Text>
        </View>
      ) : null}
    </View>
  );
}

export const TAG_COLORS = { red: '#ff453a', orange: '#ff9f0a', yellow: '#ffd60a', green: '#30d158', blue: '#0a84ff', purple: '#bf5af2', gray: '#8e8e93' };

// a tagged folder's color: its first tag's
export const tagTint = (tags) => (tags && tags.length ? TAG_COLORS[tags[0]] : undefined);

export function TagDots({ tags, size = 8 }) {
  if (!tags || !tags.length) return null;
  return (
    <View style={{ flexDirection: 'row', gap: 2 }}>
      {tags.map((c) => <View key={c} style={{ width: size, height: size, borderRadius: size / 2, backgroundColor: TAG_COLORS[c] || '#888' }} />)}
    </View>
  );
}

// Small monochrome source-list glyphs drawn with nodes (🗑 and ⏏ would render as color emoji).
export function TrashGlyph({ color, size = 14 }) {
  const s = size;
  return (
    <View style={{ width: s, height: s, alignItems: 'center' }}>
      <View style={{ width: s * 0.36, height: 2, borderRadius: 1, backgroundColor: color }} />
      <View style={{ width: s * 0.9, height: 2, marginTop: 1, borderRadius: 1, backgroundColor: color }} />
      <View style={{ width: s * 0.66, height: s * 0.66, marginTop: 1, borderRadius: 2, border: `2px solid ${color}` }} />
    </View>
  );
}

export function DriveGlyph({ color, size = 14 }) {
  const s = size;
  return (
    <View style={{ width: s, height: s, justifyContent: 'center' }}>
      <View style={{ width: s, height: Math.round(s * 0.62), borderRadius: 3, border: `2px solid ${color}`, flexDirection: 'row', alignItems: 'center', justifyContent: 'flex-end', paddingHorizontal: 2, direction: 'ltr' }}>
        <View style={{ width: 3, height: 3, borderRadius: 1.5, backgroundColor: color }} />
      </View>
    </View>
  );
}

// ---- safes (docs/ENCRYPTED-DISKS.md; only where safesAvailable()) ----
// A padlock of one color, closed or with its shackle swung open. Drawn left to right in every language.
export function LockGlyph({ color, size = 12, open }) {
  const s = size, line = Math.max(1, Math.round(s * 0.13));
  return (
    <View style={{ width: s, height: s, alignItems: 'center', justifyContent: 'flex-end', direction: 'ltr' }}>
      <View style={{ position: 'absolute', top: 0, left: s * (open ? 0.42 : 0.24), width: s * 0.52, height: s * 0.62, borderRadius: s * 0.26, border: `${line}px solid ${color}` }} />
      <View style={{ width: s * 0.78, height: s * 0.54, borderRadius: Math.max(1, s * 0.12), backgroundColor: color }} />
    </View>
  );
}

// a safe in one color, for the sidebar (as DriveGlyph): the box, its dial and its feet
export function SafeGlyph({ color, size = 14 }) {
  const s = size, dial = Math.max(4, Math.round(s * 0.36));
  return (
    <View style={{ width: s, height: s, alignItems: 'center' }}>
      <View style={{ width: s, height: Math.round(s * 0.88), borderRadius: 3, border: `2px solid ${color}`, alignItems: 'center', justifyContent: 'center' }}>
        <View style={{ width: dial, height: dial, borderRadius: dial / 2, backgroundColor: color }} />
      </View>
      <View style={{ width: s * 0.7, height: 2, flexDirection: 'row', justifyContent: 'space-between' }}>
        <View style={{ width: 3, height: 2, backgroundColor: color }} />
        <View style={{ width: 3, height: 2, backgroundColor: color }} />
      </View>
    </View>
  );
}

// A .safe file: a steel safe with its dial, and the lock as a badge: closed, or open in green. Drawn left to right.
export function SafeIcon({ size: s, open }) {
  const w = s * 0.82, h = s * 0.74, b = Math.max(9, s * 0.38), spoke = Math.max(1, s * 0.03), dial = s * 0.34, rim = Math.max(1, s * 0.03);
  return (
    <View style={{ width: s, height: s, alignItems: 'center', justifyContent: 'center', direction: 'ltr' }}>
      <View style={{ width: w, height: h, borderRadius: s * 0.1, background: 'linear-gradient(180deg, #a9b6c9, #64748f)', border: `${Math.max(1, s * 0.02)}px solid rgba(20,30,50,0.35)`, alignItems: 'center', justifyContent: 'center' }}>
        {s >= 24 ? <View style={{ position: 'absolute', left: w * 0.09, top: h * 0.1, right: w * 0.09, bottom: h * 0.1, borderRadius: s * 0.06, border: `${Math.max(1, s * 0.018)}px solid rgba(255,255,255,0.45)` }} /> : null}
        <View style={{ width: dial, height: dial, borderRadius: dial / 2, backgroundColor: '#e8edf5', border: `${rim}px solid #46546d`, alignItems: 'center', justifyContent: 'center' }}>
          {s >= 24 ? <View style={{ position: 'absolute', left: dial / 2 - rim - s * 0.1, top: dial / 2 - rim - spoke / 2, width: s * 0.2, height: spoke, backgroundColor: '#46546d' }} /> : null}
          {s >= 24 ? <View style={{ position: 'absolute', left: dial / 2 - rim - spoke / 2, top: dial / 2 - rim - s * 0.1, width: spoke, height: s * 0.2, backgroundColor: '#46546d' }} /> : null}
        </View>
      </View>
      <View style={{ width: w * 0.74, height: s * 0.05, flexDirection: 'row', justifyContent: 'space-between' }}>
        <View style={{ width: s * 0.12, height: s * 0.05, backgroundColor: '#46546d' }} />
        <View style={{ width: s * 0.12, height: s * 0.05, backgroundColor: '#46546d' }} />
      </View>
      <View style={{ position: 'absolute', right: s * 0.02, bottom: s * 0.02, width: b, height: b, borderRadius: b / 2, backgroundColor: open ? '#24a148' : '#2f3646', border: `${Math.max(1, s * 0.025)}px solid #ffffff`, alignItems: 'center', justifyContent: 'center' }}>
        <LockGlyph color="#ffffff" size={b * 0.52} open={open} />
      </View>
    </View>
  );
}
function SafeFileIcon({ path, size }) {
  return <SafeIcon size={size} open={isOpenState(useSafes()[path])} />;
}
