// insert.jsx — the ribbon's Insert commands (see registry.js for the shape): attach, link, signature, pictures, emoji,
// table (with the table tools shown while the caret is in one) and quick parts. Each is drawn on the Insert tab and
// on the Message tab. The icons are our own shapes, drawn with views in the theme's colors (as apps/mail/glyphs.jsx).
import { View, useTheme, t } from '@lordos/sdk';
import { docSlice } from '../richdoc.js';
import { EmojiPicker, EMOJI_PICKER_WIDTH } from '../EmojiPicker.jsx';
import { TableGrid, InsertTableSheet, TABLE_GRID_WIDTH } from '../TablePicker.jsx';
import { SavePartSheet, ManagePartsSheet } from '../QuickParts.jsx';
import { insertStore } from '../quickparts.js';
import { partProblem, partDoc, pushRecent, clampTable } from '../quickpartsmodel.js';

// ---- icons ----

const L = 1.5;
const Box = ({ size, children, style }) => <View style={{ width: size, height: size, alignItems: 'center', justifyContent: 'center', direction: 'ltr', ...style }}>{children}</View>;
const useInk = (color) => { const th = useTheme(); return color || th.text; };

function AttachIcon({ size = 18, color }) {
  const c = useInk(color), s = size;
  return (
    <Box size={s}>
      <View style={{ width: s * 0.42, height: s * 0.86, borderRadius: s * 0.21, border: `${L}px solid ${c}`, transform: 'rotate(40deg)', alignItems: 'center', justifyContent: 'flex-end' }}>
        <View style={{ width: s * 0.16, height: s * 0.5, marginBottom: s * 0.08, borderRadius: s * 0.08, borderWidth: L, borderTopWidth: 0, borderColor: c }} />
      </View>
    </Box>
  );
}
function LinkIcon({ size = 18, color }) {
  const c = useInk(color), s = size;
  const ring = { width: s * 0.5, height: s * 0.3, borderRadius: s * 0.15, border: `${L}px solid ${c}` };
  return (
    <Box size={s} style={{ flexDirection: 'row' }}>
      <View style={{ ...ring, marginRight: -s * 0.14 }} />
      <View style={ring} />
    </Box>
  );
}
function SignatureIcon({ size = 18, color }) {
  const c = useInk(color), s = size;
  return (
    <Box size={s} style={{ justifyContent: 'flex-end' }}>
      <View style={{ width: L + 1, height: s * 0.62, borderRadius: 1, backgroundColor: c, transform: 'rotate(40deg)', marginBottom: -s * 0.04 }} />
      <View style={{ width: s * 0.8, height: L, backgroundColor: c, marginBottom: s * 0.1 }} />
    </Box>
  );
}
function PictureIcon({ size = 18, color }) {
  const c = useInk(color), s = size;
  return (
    <Box size={s}>
      <View style={{ width: s * 0.86, height: s * 0.68, borderRadius: s * 0.1, border: `${L}px solid ${c}`, overflow: 'hidden' }}>
        <View style={{ position: 'absolute', left: s * 0.1, top: s * 0.08, width: s * 0.16, height: s * 0.16, borderRadius: s * 0.08, backgroundColor: c }} />
        <View style={{ position: 'absolute', left: s * 0.26, top: s * 0.34, width: s * 0.5, height: s * 0.5, border: `${L}px solid ${c}`, transform: 'rotate(45deg)' }} />
      </View>
    </Box>
  );
}
function EmojiIcon({ size = 18, color }) {
  const c = useInk(color), s = size;
  const eye = { width: s * 0.1, height: s * 0.1, borderRadius: s * 0.05, backgroundColor: c };
  return (
    <Box size={s}>
      <View style={{ width: s * 0.86, height: s * 0.86, borderRadius: s * 0.43, border: `${L}px solid ${c}`, alignItems: 'center' }}>
        <View style={{ flexDirection: 'row', gap: s * 0.18, marginTop: s * 0.2 }}><View style={eye} /><View style={eye} /></View>
        <View style={{ marginTop: s * 0.06, width: s * 0.42, height: s * 0.2, borderBottomLeftRadius: s * 0.21, borderBottomRightRadius: s * 0.21, borderWidth: L, borderTopWidth: 0, borderColor: c }} />
      </View>
    </Box>
  );
}
// a 3 × 3 table; mark: 'row' | 'col' fills one band (which: 0, 1 or 2), 'header' the first row; badge: '+' | '-' in a corner
function GridIcon({ size = 18, color, mark, which = 1, badge }) {
  const th = useTheme();
  const c = color || th.text, s = size, w = s * 0.86, cell = w / 3;
  const band = mark === 'row' ? { left: 0, right: 0, top: cell * which, height: cell }
    : mark === 'col' ? { top: 0, bottom: 0, left: cell * which, width: cell }
      : mark === 'header' ? { left: 0, right: 0, top: 0, height: cell } : mark === 'all' ? { left: 0, right: 0, top: 0, bottom: 0 } : null;
  const ink = badge === '-' ? (th.danger || '#d93025') : th.accent;
  return (
    <Box size={s}>
      <View style={{ width: w, height: w, borderRadius: s * 0.08, border: `${L}px solid ${c}`, overflow: 'hidden' }}>
        {band ? <View style={{ position: 'absolute', ...band, backgroundColor: `${ink}88` }} /> : null}
        <View style={{ position: 'absolute', left: cell - L / 2, top: 0, bottom: 0, width: L, backgroundColor: c }} />
        <View style={{ position: 'absolute', left: cell * 2 - L / 2, top: 0, bottom: 0, width: L, backgroundColor: c }} />
        <View style={{ position: 'absolute', top: cell - L / 2, left: 0, right: 0, height: L, backgroundColor: c }} />
        <View style={{ position: 'absolute', top: cell * 2 - L / 2, left: 0, right: 0, height: L, backgroundColor: c }} />
      </View>
    </Box>
  );
}
function PartsIcon({ size = 18, color }) {
  const c = useInk(color), s = size;
  return (
    <Box size={s}>
      <View style={{ width: s * 0.7, height: s * 0.88, borderRadius: s * 0.1, border: `${L}px solid ${c}`, alignItems: 'center', gap: s * 0.09, paddingTop: s * 0.1 }}>
        <View style={{ width: s * 0.42, height: s * 0.14, borderRadius: 1, backgroundColor: c }} />
        <View style={{ width: s * 0.42, height: L, backgroundColor: c }} />
        <View style={{ width: s * 0.42, height: L, backgroundColor: c }} />
      </View>
    </Box>
  );
}

// ---- what the commands do ----

const back = (ctx) => { try { ctx.focus?.(); } catch (e) { /* the editor is gone */ } };
const closeSheet = (ctx) => ctx.sheet?.(null);

// an emoji at the caret: the rich editor's own insert, or the plain and Markdown body's when Compose gives one
const canType = (ctx) => !!(ctx.ed?.insertText || ctx.actions?.insertText);
function typeEmoji(ctx, e) {
  if (ctx.ed?.insertText) ctx.ed.insertText(e);
  else if (ctx.actions?.insertText) ctx.actions.insertText(e);
  else return;
  insertStore.set((s) => pushRecent(s, e));
}

const canTable = (ctx) => !!ctx.ed?.insertTable;
function insertTable(ctx, { rows, cols, header }) {
  const n = clampTable(rows, cols);
  ctx.ed?.insertTable?.(n.rows, n.cols);
  if (header) ctx.ed?.tableOp?.('header');          // the caret is in the new table's first cell
  back(ctx);
}
const inTable = (ctx) => !!(ctx.fmt?.inTable && ctx.ed?.tableOp);
const tableOp = (op) => (ctx) => { ctx.ed?.tableOp?.(op); back(ctx); };

// the selection as a piece of the document, or null
function selectedPiece(ctx) {
  const ed = ctx.ed;
  if (!ed?.selRange || !ed.docNow) return null;
  const [a, b] = ed.selRange();
  return b > a ? docSlice(ed.docNow(), a, b) : null;
}
function saveSelection(ctx) {
  const piece = selectedPiece(ctx);
  const why = partProblem(insertStore.get(), piece);
  if (why) { ctx.fail?.(t(`mail.ribbon.insert.parts.problem.${why}`)); return; }
  ctx.sheet?.(<SavePartSheet piece={piece} onClose={() => { closeSheet(ctx); back(ctx); }} onSaved={() => ctx.say?.(t('mail.ribbon.insert.parts.saved'))} />);
}
function partItems(ctx) {
  const st = insertStore.get();
  const rich = !!ctx.ed?.insertDoc;
  const items = st.parts.map((p) => ({
    label: p.name, disabled: !rich,
    onClick: () => { const d = partDoc(insertStore.get(), p.id); if (d) ctx.ed?.insertDoc?.(d); back(ctx); },
  }));
  if (items.length) items.push('-');
  items.push({ label: t('mail.ribbon.insert.parts.saveSelection'), disabled: !ctx.ed?.hasSelection?.(), onClick: () => saveSelection(ctx) });
  items.push({ label: t('mail.ribbon.insert.parts.manage'), onClick: () => ctx.sheet?.(<ManagePartsSheet onClose={() => closeSheet(ctx)} />) });
  return items;
}

const base = { tab: 'insert', also: ['message'] };
const tool = (id, order, mark, which, badge, op) => ({
  ...base, id: `insert.table.${id}`, group: 'table', order, label: `mail.ribbon.insert.table.${id}`, kind: 'button', rich: true,
  icon: (p) => <GridIcon {...p} mark={mark} which={which} badge={badge} />, enabled: inTable, run: tableOp(op),
});

export const commands = [
  { ...base, id: 'insert.attach', group: 'insert', order: 10, label: 'mail.ribbon.insert.attach', icon: AttachIcon, kind: 'button', simple: true, big: true,
    enabled: (ctx) => !!ctx.actions?.attach, run: (ctx) => ctx.actions?.attach?.() },
  { ...base, id: 'insert.link', group: 'insert', order: 20, label: 'mail.ribbon.insert.link', icon: LinkIcon, kind: 'button', simple: true, big: true, rich: true,
    active: (ctx) => !!ctx.fmt?.a, enabled: (ctx) => !!ctx.actions?.link, run: (ctx) => ctx.actions?.link?.() },
  { ...base, id: 'insert.signature', group: 'insert', order: 30, label: 'mail.ribbon.insert.signature', icon: SignatureIcon, kind: 'menu', simple: true, big: true,
    enabled: (ctx) => !!ctx.actions?.signatureItems, items: (ctx) => ctx.actions?.signatureItems?.() || [] },
  { ...base, id: 'insert.picture', group: 'insert', order: 40, label: 'mail.ribbon.insert.picture', icon: PictureIcon, kind: 'button', simple: true, big: true, rich: true,
    enabled: (ctx) => !!ctx.actions?.picture, run: (ctx) => ctx.actions?.picture?.() },
  { ...base, id: 'insert.emoji', group: 'insert', order: 50, label: 'mail.ribbon.insert.emoji', icon: EmojiIcon, kind: 'popover', simple: true, big: true,
    enabled: canType, popoverWidth: EMOJI_PICKER_WIDTH, popover: (ctx) => <EmojiPicker onPick={(e) => typeEmoji(ctx, e)} /> },
  { ...base, id: 'insert.table', group: 'insert', order: 60, label: 'mail.ribbon.insert.table', icon: GridIcon, kind: 'popover', simple: true, big: true, rich: true,
    enabled: canTable, popoverWidth: TABLE_GRID_WIDTH,
    popover: (ctx, close) => (
      <TableGrid onPick={(n) => { close?.(); insertTable(ctx, { ...n, header: false }); }}
        onMore={() => { close?.(); ctx.sheet?.(<InsertTableSheet onCancel={() => { closeSheet(ctx); back(ctx); }} onDone={(n) => { closeSheet(ctx); insertTable(ctx, n); }} />); }} />
    ) },
  { ...base, id: 'insert.parts', group: 'insert', order: 70, label: 'mail.ribbon.insert.parts', icon: PartsIcon, kind: 'menu', simple: true, big: true, items: partItems },

  tool('rowAbove', 10, 'row', 0, '+', 'rowAbove'),
  tool('rowBelow', 20, 'row', 2, '+', 'rowBelow'),
  tool('colLeft', 30, 'col', 0, '+', 'colLeft'),
  tool('colRight', 40, 'col', 2, '+', 'colRight'),
  tool('delRow', 50, 'row', 1, '-', 'delRow'),
  tool('delCol', 60, 'col', 1, '-', 'delCol'),
  tool('delTable', 70, 'all', 0, '-', 'delTable'),
  { ...tool('header', 80, 'header', 0, '+', 'header'), kind: 'toggle', active: (ctx) => !!ctx.fmt?.tableHeader },
];
