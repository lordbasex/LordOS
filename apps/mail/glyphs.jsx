// glyphs.jsx — Mail's monochrome shapes, drawn with views in the theme's colors (the folder emoji are in color and ignore
// the theme): folders, the command bar, the rail (mail, calendar, contacts, tasks), a pin and the category dots.
import { View, Text, useTheme } from '@lordos/sdk';
import { CATEGORY_COLORS } from './util.js';

// ---- monochrome glyphs (the folder emoji are in color and ignore the theme) ----

// Shapes drawn with views: an inbox tray, an archive box, a trash can and a folder.
export function Glyph({ kind, size = 16, color }) {
  const th = useTheme();
  const c = color || th.accent;
  const s = size, line = 1.5;
  if (kind === 'tray') {
    return (
      <View style={{ width: s, height: s, justifyContent: 'center', alignItems: 'center' }}>
        <View style={{ width: s * 0.86, height: s * 0.62, borderRadius: s * 0.14, border: `${line}px solid ${c}` }}>
          <View style={{ position: 'absolute', left: 0, right: 0, top: s * 0.22, height: line, backgroundColor: c }} />
        </View>
      </View>
    );
  }
  if (kind === 'archive') {
    return (
      <View style={{ width: s, height: s, justifyContent: 'center', alignItems: 'center', gap: 1 }}>
        <View style={{ width: s * 0.9, height: s * 0.2, borderRadius: 1.5, backgroundColor: c }} />
        <View style={{ width: s * 0.76, height: s * 0.48, borderBottomLeftRadius: s * 0.1, borderBottomRightRadius: s * 0.1, border: `${line}px solid ${c}`, alignItems: 'center' }}>
          <View style={{ marginTop: s * 0.1, width: s * 0.28, height: line, backgroundColor: c }} />
        </View>
      </View>
    );
  }
  if (kind === 'trash') {
    return (
      <View style={{ width: s, height: s, justifyContent: 'center', alignItems: 'center', gap: 1 }}>
        <View style={{ width: s * 0.3, height: s * 0.1, borderTopLeftRadius: 1.5, borderTopRightRadius: 1.5, backgroundColor: c }} />
        <View style={{ width: s * 0.8, height: line, backgroundColor: c }} />
        <View style={{ width: s * 0.6, height: s * 0.54, borderBottomLeftRadius: s * 0.1, borderBottomRightRadius: s * 0.1, border: `${line}px solid ${c}` }} />
      </View>
    );
  }
  if (kind === 'folder') {
    return (
      <View style={{ width: s, height: s, justifyContent: 'center', alignItems: 'center' }}>
        <View style={{ width: s * 0.86, height: s * 0.66 }}>
          <View style={{ width: s * 0.36, height: s * 0.16, borderTopLeftRadius: s * 0.08, borderTopRightRadius: s * 0.08, backgroundColor: c }} />
          <View style={{ flex: 1, borderRadius: s * 0.1, borderTopLeftRadius: 0, border: `${line}px solid ${c}` }} />
        </View>
      </View>
    );
  }
  if (kind === 'calendar') {
    return (
      <View style={{ width: s, height: s, justifyContent: 'center', alignItems: 'center' }}>
        <View style={{ width: s * 0.8, height: s * 0.74, borderRadius: s * 0.14, border: `${line}px solid ${c}`, overflow: 'hidden' }}>
          <View style={{ height: s * 0.18, backgroundColor: c }} />
        </View>
      </View>
    );
  }
  return null;
}

// The icon of a folder: a drawn shape or a monochrome glyph.
const FOLDER_GLYPHS = { inbox: 'tray', archive: 'archive', trash: 'trash' };
const FOLDER_CHARS = { drafts: '✎', sent: '➤', junk: '⚠', all: '≡', flagged: '⚑' };
export function FolderIcon({ f, color }) {
  const th = useTheme();
  const c = color || th.accent;
  const g = FOLDER_GLYPHS[f.special];
  if (g) return <Glyph kind={g} size={16} color={c} />;
  const ch = FOLDER_CHARS[f.special];
  if (ch) return <Text style={{ fontSize: f.special === 'sent' ? 12 : 13, color: c, textAlign: 'center' }}>{ch}</Text>;
  return <Glyph kind="folder" size={16} color={c} />;
}

// The rail's and the command bar's shapes: an envelope, a person, a check mark, a pin, a panel (My Day), a sync arrow.
export function RailGlyph({ kind, size = 18, color }) {
  const th = useTheme();
  const c = color || th.textDim;
  const s = size, line = 1.6;
  if (kind === 'mail') {
    return (
      <View style={{ width: s, height: s, justifyContent: 'center', alignItems: 'center' }}>
        <View style={{ width: s * 0.86, height: s * 0.64, borderRadius: s * 0.1, border: `${line}px solid ${c}`, overflow: 'hidden', alignItems: 'center' }}>
          <View style={{ marginTop: -s * 0.3, width: s * 0.5, height: s * 0.5, borderRightWidth: line, borderBottomWidth: line, borderColor: c, transform: 'rotate(45deg)' }} />
        </View>
      </View>
    );
  }
  if (kind === 'calendar') return <Glyph kind="calendar" size={s} color={c} />;
  if (kind === 'contacts') {
    return (
      <View style={{ width: s, height: s, alignItems: 'center', justifyContent: 'center', gap: 1 }}>
        <View style={{ width: s * 0.4, height: s * 0.4, borderRadius: s * 0.2, border: `${line}px solid ${c}` }} />
        <View style={{ width: s * 0.74, height: s * 0.32, borderTopLeftRadius: s * 0.37, borderTopRightRadius: s * 0.37, borderWidth: line, borderBottomWidth: 0, borderColor: c }} />
      </View>
    );
  }
  if (kind === 'tasks') {
    return (
      <View style={{ width: s, height: s, alignItems: 'center', justifyContent: 'center', direction: 'ltr' }}>
        <View style={{ marginTop: -s * 0.12, width: s * 0.36, height: s * 0.66, borderRightWidth: line + 0.4, borderBottomWidth: line + 0.4, borderColor: c, transform: 'rotate(45deg)' }} />
      </View>
    );
  }
  if (kind === 'pin') {
    return (
      <View style={{ width: s, height: s, alignItems: 'center', justifyContent: 'center' }}>
        <View style={{ width: s * 0.5, height: s * 0.5, borderRadius: s * 0.25, backgroundColor: c }} />
        <View style={{ width: line, height: s * 0.34, backgroundColor: c }} />
      </View>
    );
  }
  if (kind === 'panel') {
    return (
      <View style={{ width: s, height: s, justifyContent: 'center', alignItems: 'center' }}>
        <View style={{ width: s * 0.86, height: s * 0.72, borderRadius: s * 0.12, border: `${line}px solid ${c}`, flexDirection: 'row', justifyContent: 'flex-end' }}>
          <View style={{ width: s * 0.26, backgroundColor: c, opacity: 0.55 }} />
        </View>
      </View>
    );
  }
  if (kind === 'more') return <Text style={{ fontSize: s * 0.9, color: c, textAlign: 'center', lineHeight: s }}>⋯</Text>;
  return null;
}

// Three small dots in the category colors: the item for categories.
export function CategoryDots() {
  return (
    <View style={{ width: 16, height: 16, alignItems: 'center', justifyContent: 'center', gap: 1 }}>
      <View style={{ width: 6, height: 6, borderRadius: 3, backgroundColor: CATEGORY_COLORS[0] }} />
      <View style={{ flexDirection: 'row', gap: 1 }}>
        <View style={{ width: 6, height: 6, borderRadius: 3, backgroundColor: CATEGORY_COLORS[3] }} />
        <View style={{ width: 6, height: 6, borderRadius: 3, backgroundColor: CATEGORY_COLORS[4] }} />
      </View>
    </View>
  );
}
