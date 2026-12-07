// options.jsx — the ribbon's options and tags (see registry.js for a command's shape): the importance, the receipts
// asked for, reactions, which address fields show, and the commands of the Options tab. What they set is d.options
// (optionsmodel.js); lord-maild checks it again and writes the headers itself (compose.c options_hdrs).
import { View, t } from '@lordos/sdk';
import { normalizeOptions, toggleImportance, toggleFlag, toggleField } from './optionsmodel.js';

// ---- our own drawings: theme-colored shapes, as apps/mail/glyphs.jsx ----
const L = 1.6;
const Box = ({ size, children, row }) => (
  <View style={{ width: size, height: size, alignItems: 'center', justifyContent: 'center', flexDirection: row ? 'row' : 'column', direction: 'ltr' }}>{children}</View>
);
// an exclamation mark: a bar and a dot
const IcHigh = ({ size: s = 18, color: c }) => (
  <Box size={s}>
    <View style={{ width: s * 0.16, height: s * 0.5, borderRadius: s * 0.08, backgroundColor: c }} />
    <View style={{ marginTop: s * 0.1, width: s * 0.18, height: s * 0.18, borderRadius: s * 0.09, backgroundColor: c }} />
  </Box>
);
// an arrow pointing down: a shaft and a chevron
const IcLow = ({ size: s = 18, color: c }) => (
  <Box size={s}>
    <View style={{ width: L, height: s * 0.56, backgroundColor: c }} />
    <View style={{ marginTop: -s * 0.3, width: s * 0.34, height: s * 0.34, borderRightWidth: L, borderBottomWidth: L, borderColor: c, transform: 'rotate(45deg)' }} />
  </Box>
);
// a clock: a ring with two hands
const IcClock = ({ size: s = 18, color: c }) => (
  <Box size={s}>
    <View style={{ width: s * 0.84, height: s * 0.84, borderRadius: s * 0.42, border: `${L}px solid ${c}`, alignItems: 'center', justifyContent: 'center' }}>
      <View style={{ position: 'absolute', left: s * 0.42 - L * 1.5, top: s * 0.14, width: L, height: s * 0.3, backgroundColor: c }} />
      <View style={{ position: 'absolute', left: s * 0.42 - L * 1.5, top: s * 0.42 - L, width: s * 0.24, height: L, backgroundColor: c }} />
    </View>
  </Box>
);
// address fields: label and value lines in a frame (one row, or two for the fields under the first)
const IcField = ({ size: s = 18, color: c, rows = 1 }) => (
  <Box size={s}>
    <View style={{ width: s * 0.88, height: s * 0.7, borderRadius: s * 0.1, border: `${L}px solid ${c}`, justifyContent: 'center', gap: s * 0.1, paddingHorizontal: s * 0.1 }}>
      {Array.from({ length: rows }, (_, i) => (
        <View key={i} style={{ flexDirection: 'row', gap: s * 0.08, alignItems: 'center' }}>
          <View style={{ width: s * 0.14, height: L, backgroundColor: c }} />
          <View style={{ flex: 1, height: L, backgroundColor: c, opacity: 0.55 }} />
        </View>
      ))}
    </View>
  </Box>
);
// an envelope with a check mark over its corner: a read receipt asked for
const Check = ({ s, c }) => <View style={{ width: s * 0.2, height: s * 0.34, borderRightWidth: L + 0.3, borderBottomWidth: L + 0.3, borderColor: c, transform: 'rotate(45deg)' }} />;
const IcReadReceipt = ({ size: s = 18, color: c }) => (
  <Box size={s}>
    <View style={{ width: s * 0.86, height: s * 0.62, borderRadius: s * 0.1, border: `${L}px solid ${c}`, overflow: 'hidden', alignItems: 'center' }}>
      <View style={{ marginTop: -s * 0.3, width: s * 0.5, height: s * 0.5, borderRightWidth: L, borderBottomWidth: L, borderColor: c, transform: 'rotate(45deg)' }} />
    </View>
    <View style={{ position: 'absolute', right: 0, bottom: s * 0.04 }}><Check s={s * 0.8} c={c} /></View>
  </Box>
);
// a tray with a check mark above it: it arrived
const IcDelivery = ({ size: s = 18, color: c }) => (
  <Box size={s}>
    <View style={{ marginBottom: s * 0.02 }}><Check s={s} c={c} /></View>
    <View style={{ width: s * 0.84, height: s * 0.26, borderWidth: L, borderTopWidth: 0, borderColor: c, borderBottomLeftRadius: s * 0.1, borderBottomRightRadius: s * 0.1 }} />
  </Box>
);
// a round face outline crossed out: no reactions
const IcNoReact = ({ size: s = 18, color: c }) => (
  <Box size={s}>
    <View style={{ width: s * 0.82, height: s * 0.82, borderRadius: s * 0.41, border: `${L}px solid ${c}`, alignItems: 'center', justifyContent: 'center' }}>
      <View style={{ width: s * 0.86, height: L, backgroundColor: c, transform: 'rotate(-45deg)' }} />
    </View>
  </Box>
);
// a capital T made of two bars: plain text
const IcPlain = ({ size: s = 18, color: c }) => (
  <Box size={s}>
    <View style={{ width: s * 0.7, height: L + 0.4, backgroundColor: c }} />
    <View style={{ width: L + 0.4, height: s * 0.6, backgroundColor: c }} />
  </Box>
);
// a disk: a frame with a label slot on top and a shutter at the bottom
const IcSave = ({ size: s = 18, color: c }) => (
  <Box size={s}>
    <View style={{ width: s * 0.8, height: s * 0.8, borderRadius: s * 0.12, border: `${L}px solid ${c}`, alignItems: 'center', justifyContent: 'space-between' }}>
      <View style={{ width: s * 0.36, height: s * 0.2, borderWidth: L, borderTopWidth: 0, borderColor: c }} />
      <View style={{ width: s * 0.46, height: s * 0.24, borderWidth: L, borderBottomWidth: 0, borderColor: c }} />
    </View>
  </Box>
);
// lines of text that get shorter, with a dot leading the first: what is typed is tidied
const IcAuto = ({ size: s = 18, color: c }) => (
  <Box size={s}>
    <View style={{ width: s * 0.84, gap: s * 0.14 }}>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: s * 0.1 }}>
        <View style={{ width: s * 0.16, height: s * 0.16, borderRadius: s * 0.08, backgroundColor: c }} />
        <View style={{ flex: 1, height: L, backgroundColor: c }} />
      </View>
      <View style={{ width: s * 0.84, height: L, backgroundColor: c }} />
      <View style={{ width: s * 0.5, height: L, backgroundColor: c }} />
    </View>
  </Box>
);
// a page with a filled band on top and two lines: a template
const IcTemplate = ({ size: s = 18, color: c }) => (
  <Box size={s}>
    <View style={{ width: s * 0.7, height: s * 0.86, borderRadius: s * 0.08, border: `${L}px solid ${c}`, padding: s * 0.1, gap: s * 0.1 }}>
      <View style={{ height: s * 0.16, backgroundColor: c, opacity: 0.8 }} />
      <View style={{ height: L, backgroundColor: c }} />
      <View style={{ width: '60%', height: L, backgroundColor: c }} />
    </View>
  </Box>
);

// ---- the commands ----
const opt = (ctx) => normalizeOptions(ctx.d?.options);
const put = (ctx, options) => { ctx.set?.({ options }); ctx.focus?.(); };
const K = (k) => `mail.ribbon.options.${k}`;

const importance = (which, order, icon) => ({
  id: `options.importance${which === 'high' ? 'High' : 'Low'}`, tab: 'message', also: ['options'], group: 'tags', order,
  label: K(which === 'high' ? 'importanceHigh' : 'importanceLow'),
  icon, kind: 'toggle', simple: true,
  active: (ctx) => opt(ctx).importance === which,
  run: (ctx) => put(ctx, toggleImportance(ctx.d?.options, which)),
});
const flag = (k, order, icon) => ({
  id: `options.${k}`, tab: 'options', group: 'tracking', order, label: K(k), hint: K(`${k}Hint`), icon, kind: 'toggle',
  active: (ctx) => opt(ctx)[k],
  run: (ctx) => put(ctx, toggleFlag(ctx.d?.options, k)),
});
const field = (k, order, rows) => ({
  id: `options.show${k[0].toUpperCase()}${k.slice(1)}`, tab: 'options', group: 'fields', order, label: K(`show.${k}`),
  ...(k === 'replyTo' ? { hint: K('show.replyToHint') } : {}),
  icon: (p) => <IcField {...p} rows={rows} />, kind: 'toggle',
  active: (ctx) => opt(ctx).show[k],
  run: (ctx) => put(ctx, toggleField(ctx.d?.options, k)),
});
const has = (name) => (ctx) => typeof ctx.actions?.[name] === 'function';

export const commands = [
  importance('high', 10, IcHigh),
  importance('low', 20, IcLow),

  { id: 'options.sendLater', tab: 'options', group: 'send', order: 10, label: K('sendLater'), hint: K('sendLaterHint'), icon: IcClock, kind: 'button', big: true,
    enabled: has('sendLater'), run: (ctx) => ctx.actions?.sendLater?.() },

  field('cc', 10, 1), field('bcc', 20, 2), field('from', 30, 1), field('replyTo', 40, 2),

  flag('deliveryReceipt', 10, IcDelivery),
  flag('readReceipt', 20, IcReadReceipt),
  flag('noReactions', 30, IcNoReact),

  // Markdown and plain text have no formatting to lose; from rich text Compose asks before dropping it
  { id: 'options.plainText', tab: 'options', group: 'formatting', order: 10, label: K('plainText'), hint: K('plainTextHint'), icon: IcPlain, kind: 'toggle',
    enabled: has('setFormat'), active: (ctx) => ctx.d?.format === 'plain',
    run: (ctx) => ctx.actions?.setFormat?.(ctx.d?.format === 'plain' ? 'rich' : 'plain') },
  { id: 'options.autoFormat', tab: 'options', group: 'formatting', order: 20, label: K('autoFormat'), hint: K('autoFormatHint'), icon: IcAuto, kind: 'button',
    enabled: has('openSettings'), run: (ctx) => ctx.actions?.openSettings?.('composing') },

  { id: 'options.saveDraft', tab: 'options', group: 'save', order: 10, label: K('saveDraft'), icon: IcSave, kind: 'button', big: true,
    enabled: has('saveDraft'), run: (ctx) => ctx.actions?.saveDraft?.() },
  { id: 'options.template', tab: 'options', group: 'save', order: 30, label: K('template'), icon: IcTemplate, kind: 'menu',
    enabled: has('templatesItems'),
    items: (ctx) => {
      const items = ctx.actions?.templatesItems?.() || [];
      return [...items, ...(items.length ? ['-'] : []), { label: t(K('templateManage')), onClick: () => ctx.actions?.openSettings?.('templates') }];
    } },
];
