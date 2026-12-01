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

// ---- the compose ribbon's icons (ribbon/Ribbon.jsx, ribbon/core.jsx) ----
// Drawn with views in the theme's colors, legible at 16 px: lines, outlined boxes, dots and small chevrons placed by
// fractions of the icon's size. A letter that is the command (B, I, U, S, A, x) is the theme's own font, never a symbol
// or an emoji. Other parts of the ribbon draw theirs the same way: <Icon size> with <IconLine>, <IconBox>, <IconDot> and
// <IconChevron> inside.
const LW = 1.5;
// the icon's box: its parts are placed in it by fractions of `size`; drawn left to right in every language
export function Icon({ size = 16, children, style }) {
  return <View style={[{ width: size, height: size, direction: 'ltr' }, style]}>{children}</View>;
}
// a line: horizontal (w) or vertical (h), at x, y (fractions); rot: degrees around its center
export function IconLine({ s, c, x, y, w, h, rot, weight = LW }) {
  return <View style={{ position: 'absolute', left: s * x, top: s * y, width: w != null ? s * w : weight, height: h != null ? s * h : weight, borderRadius: weight / 2,
    backgroundColor: c, ...(rot ? { transform: `rotate(${rot}deg)` } : null) }} />;
}
// an outlined (or, with fill, filled) box; r: its corner radius as a fraction; sides: borders left out, e.g. { bottom: 0 }
export function IconBox({ s, c, x, y, w, h, r = 0.12, fill, sides, rot, weight = LW }) {
  return <View style={{ position: 'absolute', left: s * x, top: s * y, width: s * w, height: s * h, borderRadius: s * r,
    ...(fill ? { backgroundColor: fill === true ? c : fill } : { borderWidth: weight, borderColor: c }),
    ...(sides && sides.top === 0 ? { borderTopWidth: 0 } : null), ...(sides && sides.bottom === 0 ? { borderBottomWidth: 0 } : null),
    ...(sides && sides.left === 0 ? { borderLeftWidth: 0 } : null), ...(sides && sides.right === 0 ? { borderRightWidth: 0 } : null),
    ...(rot ? { transform: `rotate(${rot}deg)` } : null) }} />;
}
export function IconDot({ s, c, x, y, d = 0.16 }) {
  return <View style={{ position: 'absolute', left: s * x, top: s * y, width: s * d, height: s * d, borderRadius: s * d / 2, backgroundColor: c }} />;
}
// a chevron (two sides of a small square) pointing 'up' | 'down' | 'left' | 'right', its center at x, y
const CHEV = { down: 45, left: 135, up: 225, right: 315 };
export function IconChevron({ s, c, x, y, d = 0.26, to = 'down', weight = LW }) {
  return <View style={{ position: 'absolute', left: s * (x - d / 2), top: s * (y - d / 2), width: s * d, height: s * d, borderRightWidth: weight, borderBottomWidth: weight, borderColor: c,
    transform: `rotate(${CHEV[to] ?? 45}deg)` }} />;
}
const Letter = ({ s, c, ch, x = 0, y = -0.08, size = 0.86, weight = 600, italic }) => (
  <Text style={{ position: 'absolute', left: s * x, top: s * y, width: s * (1 - x), fontSize: s * size, lineHeight: s * 1.1, fontWeight: weight, color: c, textAlign: 'center',
    ...(italic ? { fontStyle: 'italic' } : null) }}>{ch}</Text>
);
const lines = (s, c, rows) => rows.map(([x, w], i) => <IconLine key={i} s={s} c={c} x={x} y={0.14 + i * (0.72 / Math.max(1, rows.length - 1)) - 0.045} w={w} />);

// kind: one of the names below; color: the icon's (the theme's text by default); tint: the color a color command applies
export function RibbonIcon({ kind, size = 16, color, tint }) {
  const th = useTheme();
  const c = color || th.text, s = size;
  const p = { s, c };
  const arc = (flip) => (
    <Icon size={s}>
      <IconBox {...p} x={flip ? 0.2 : 0.34} y={0.3} w={0.46} h={0.42} r={0.21} sides={flip ? { right: 0 } : { left: 0 }} />
      <IconChevron {...p} x={flip ? 0.7 : 0.3} y={0.31} d={0.24} to={flip ? 'right' : 'left'} />
    </Icon>
  );
  switch (kind) {
    case 'undo': return arc(false);
    case 'redo': return arc(true);
    case 'paste': return (
      <Icon size={s}>
        <IconBox {...p} x={0.16} y={0.2} w={0.68} h={0.72} />
        <IconBox {...p} x={0.34} y={0.08} w={0.32} h={0.2} r={0.06} fill />
        <IconLine {...p} x={0.32} y={0.5} w={0.36} />
        <IconLine {...p} x={0.32} y={0.68} w={0.26} />
      </Icon>
    );
    case 'cut': return (
      <Icon size={s}>
        <IconLine {...p} x={0.46} y={0.04} h={0.6} rot={28} />
        <IconLine {...p} x={0.46} y={0.04} h={0.6} rot={-28} />
        <IconBox {...p} x={0.12} y={0.62} w={0.3} h={0.3} r={0.15} />
        <IconBox {...p} x={0.58} y={0.62} w={0.3} h={0.3} r={0.15} />
      </Icon>
    );
    case 'copy': return (
      <Icon size={s}>
        <IconBox {...p} x={0.1} y={0.08} w={0.56} h={0.62} />
        <IconBox {...p} x={0.34} y={0.3} w={0.56} h={0.62} fill={th.windowBg} />
        <IconBox {...p} x={0.34} y={0.3} w={0.56} h={0.62} />
      </Icon>
    );
    case 'painter': return (
      <Icon size={s}>
        <IconBox {...p} x={0.14} y={0.1} w={0.72} h={0.3} r={0.08} fill />
        <IconBox {...p} x={0.3} y={0.4} w={0.4} h={0.16} r={0.02} />
        <IconLine {...p} x={0.46} y={0.56} h={0.36} weight={2.5} />
      </Icon>
    );
    case 'grow': return <Icon size={s}><Letter {...p} ch="A" x={-0.22} /><IconChevron {...p} x={0.8} y={0.36} d={0.22} to="up" /></Icon>;
    case 'shrink': return <Icon size={s}><Letter {...p} ch="A" x={-0.22} size={0.62} y={0.14} /><IconChevron {...p} x={0.8} y={0.3} d={0.22} to="down" /></Icon>;
    case 'clear': return <Icon size={s}><Letter {...p} ch="A" x={-0.14} /><IconLine s={s} c="#ff453a" x={0.76} y={0.08} h={0.84} rot={32} /></Icon>;
    case 'bold': return <Icon size={s}><Letter {...p} ch="B" weight={800} /></Icon>;
    case 'italic': return <Icon size={s}><Letter {...p} ch="I" weight={500} italic /></Icon>;
    case 'underline': return <Icon size={s}><Letter {...p} ch="U" y={-0.16} size={0.78} /><IconLine {...p} x={0.2} y={0.88} w={0.6} /></Icon>;
    case 'strike': return <Icon size={s}><Letter {...p} ch="S" /><IconLine {...p} x={0.12} y={0.47} w={0.76} /></Icon>;
    case 'sub': return <Icon size={s}><Letter {...p} ch="x" x={-0.24} y={-0.14} size={0.8} weight={500} /><Letter {...p} ch="2" x={0.5} y={0.42} size={0.46} /></Icon>;
    case 'sup': return <Icon size={s}><Letter {...p} ch="x" x={-0.24} y={0.02} size={0.8} weight={500} /><Letter {...p} ch="2" x={0.5} y={-0.12} size={0.46} /></Icon>;
    case 'color': return <Icon size={s}><Letter {...p} ch="A" y={-0.18} size={0.76} /><IconBox s={s} c={c} x={0.12} y={0.8} w={0.76} h={0.16} r={0.04} fill={tint || c} /></Icon>;
    case 'highlight': return (
      <Icon size={s}>
        <IconBox {...p} x={0.36} y={0.04} w={0.3} h={0.52} r={0.06} rot={35} />
        <IconBox {...p} x={0.2} y={0.46} w={0.2} h={0.2} r={0.03} rot={35} fill />
        <IconBox s={s} c={c} x={0.12} y={0.8} w={0.76} h={0.16} r={0.04} fill={tint || '#fff176'} />
      </Icon>
    );
    case 'bullets': return <Icon size={s}>{[0, 1, 2].map((i) => <IconDot key={i} {...p} x={0.06} y={0.1 + i * 0.32} />)}{lines(s, c, [[0.36, 0.58], [0.36, 0.58], [0.36, 0.58]])}</Icon>;
    case 'numbers': return (
      <Icon size={s}>
        {[0.12, 0.2, 0.28].map((w, i) => <IconLine key={i} {...p} x={0.04} y={0.14 + i * 0.36 - 0.045} w={w} weight={2.4} />)}
        {lines(s, c, [[0.44, 0.52], [0.44, 0.52], [0.44, 0.52]])}
      </Icon>
    );
    case 'outdent': return <Icon size={s}>{lines(s, c, [[0.06, 0.88], [0.5, 0.44], [0.5, 0.44], [0.06, 0.88]])}<IconChevron {...p} x={0.24} y={0.5} d={0.22} to="left" /></Icon>;
    case 'indent': return <Icon size={s}>{lines(s, c, [[0.06, 0.88], [0.5, 0.44], [0.5, 0.44], [0.06, 0.88]])}<IconChevron {...p} x={0.16} y={0.5} d={0.22} to="right" /></Icon>;
    case 'styles': return <Icon size={s}><Letter {...p} ch="A" x={-0.34} /><Letter {...p} ch="a" x={0.3} weight={500} /></Icon>;
    case 'quote': return <Icon size={s}><IconLine {...p} x={0.08} y={0.1} h={0.8} weight={2.6} />{lines(s, c, [[0.34, 0.58], [0.34, 0.5], [0.34, 0.58], [0.34, 0.36]])}</Icon>;
    case 'alignStart': return <Icon size={s}>{lines(s, c, [[0.08, 0.84], [0.08, 0.52], [0.08, 0.84], [0.08, 0.4]])}</Icon>;
    case 'alignCenter': return <Icon size={s}>{lines(s, c, [[0.08, 0.84], [0.24, 0.52], [0.08, 0.84], [0.3, 0.4]])}</Icon>;
    case 'alignEnd': return <Icon size={s}>{lines(s, c, [[0.08, 0.84], [0.4, 0.52], [0.08, 0.84], [0.52, 0.4]])}</Icon>;
    case 'justify': return <Icon size={s}>{lines(s, c, [[0.08, 0.84], [0.08, 0.84], [0.08, 0.84], [0.08, 0.84]])}</Icon>;
    case 'spacing': return (
      <Icon size={s}>
        <IconLine {...p} x={0.16} y={0.14} h={0.72} />
        <IconChevron {...p} x={0.2} y={0.22} d={0.2} to="up" />
        <IconChevron {...p} x={0.2} y={0.78} d={0.2} to="down" />
        {lines(s, c, [[0.46, 0.48], [0.46, 0.48], [0.46, 0.48]])}
      </Icon>
    );
    case 'direction': return (
      <Icon size={s}>
        <IconLine {...p} x={0.1} y={0.2} w={0.7} />
        <IconChevron {...p} x={0.74} y={0.22} d={0.22} to="right" />
        <IconLine {...p} x={0.2} y={0.76} w={0.7} />
        <IconChevron {...p} x={0.28} y={0.78} d={0.22} to="left" />
      </Icon>
    );
    case 'sign': return (
      <Icon size={s}>
        <IconBox {...p} x={0.1} y={0.1} w={0.8} h={0.8} r={0.4} />
        <View style={{ position: 'absolute', left: s * 0.4, top: s * 0.24, width: s * 0.2, height: s * 0.38, borderRightWidth: LW + 0.3, borderBottomWidth: LW + 0.3, borderColor: c, transform: 'rotate(45deg)' }} />
      </Icon>
    );
    case 'lock': return (
      <Icon size={s}>
        <IconBox {...p} x={0.3} y={0.06} w={0.4} h={0.5} r={0.2} sides={{ bottom: 0 }} />
        <IconBox {...p} x={0.16} y={0.44} w={0.68} h={0.5} r={0.1} fill />
      </Icon>
    );
    case 'mic': return (
      <Icon size={s}>
        <IconBox {...p} x={0.36} y={0.04} w={0.28} h={0.52} r={0.14} fill />
        <IconBox {...p} x={0.2} y={0.26} w={0.6} h={0.46} r={0.3} sides={{ top: 0 }} />
        <IconLine {...p} x={0.46} y={0.72} h={0.2} />
        <IconLine {...p} x={0.3} y={0.9} w={0.4} />
      </Icon>
    );
    case 'preview': return (
      <Icon size={s}>
        <IconBox {...p} x={0.06} y={0.14} w={0.88} h={0.72} />
        <IconLine {...p} x={0.48} y={0.14} h={0.72} />
      </Icon>
    );
    case 'code': return <Icon size={s}><IconChevron {...p} x={0.24} y={0.5} d={0.3} to="left" /><IconChevron {...p} x={0.76} y={0.5} d={0.3} to="right" /></Icon>;
    case 'layoutClassic': return <Icon size={s}><IconChevron {...p} x={0.5} y={0.4} d={0.34} to="down" /></Icon>;
    case 'layoutSimple': return <Icon size={s}><IconChevron {...p} x={0.5} y={0.6} d={0.34} to="up" /></Icon>;
    case 'left': return <Icon size={s}><IconChevron {...p} x={0.58} y={0.5} d={0.34} to="left" /></Icon>;
    case 'right': return <Icon size={s}><IconChevron {...p} x={0.42} y={0.5} d={0.34} to="right" /></Icon>;
    case 'more': return <Icon size={s}>{[0.1, 0.42, 0.74].map((x) => <IconDot key={x} {...p} x={x} y={0.42} />)}</Icon>;
    default: return <Icon size={s} />;
  }
}
