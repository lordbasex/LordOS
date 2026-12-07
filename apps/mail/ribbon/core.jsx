// core.jsx — the ribbon's own commands (see registry.js for the shape): the clipboard, the text's and the paragraph's
// formatting over the rich editor's handle, Dictate, Sign and Encrypt. In Markdown mode the ones Markdown can write
// (bold, italic, strikethrough, lists, quote, code) put its marks instead; the rest need the rich text editor (`rich`).
// A method of the editor that a build doesn't have yet is simply not called (optional chaining): the button does nothing.
import { t, Dropdown, formatNumber } from '@lordos/sdk';
import { RibbonIcon } from '../glyphs.jsx';
import { DictateButton } from '../Dictate.jsx';
import { PALETTE, HIGHLIGHTS, Swatches } from '../FormatBar.jsx';
import { POINT_SIZES } from './ribbonmodel.js';

const ic = (kind, tintOf) => function CoreIcon({ size, color, ctx }) { return <RibbonIcon kind={kind} size={size} color={color} tint={tintOf ? tintOf(ctx) : undefined} />; };
const f = (ctx) => (ctx && ctx.fmt) || {};
const both = { tab: 'message', also: ['format'] };
const writes = (ctx) => !!(ctx.ed || ctx.md);              // the rich text editor or Markdown
// rich: the editor's method; md: Markdown's marks around the selection
const mark = (key, md) => (ctx) => { if (ctx.ed) ctx.ed.toggle?.(key); else ctx.md?.wrap?.(md, md); };

// Copy formatting, as in a word processor: one press takes the format at the caret (or the selection's) and the editor
// waits; the next selection made with the mouse gets it and the button turns off. A press while it waits, or Escape,
// gives up. The waiting is the editor's own state (state().painter), never a copy kept here that could go stale.
const painting = (ctx) => !!ctx.ed?.state?.()?.painter;

const NAMED = ['small', 'normal', 'large', 'huge'];
function FontBox({ ctx, layout }) {
  return (
    <Dropdown small width={layout === 'classic' ? 112 : 100} disabled={!ctx.ed} value={f(ctx).f || 'sans'}
      onChange={(v) => { ctx.ed?.format?.({ f: v === 'sans' ? null : v }); setTimeout(() => ctx.focus(), 0); }}
      options={[['sans', t('mail.fmt.font.sans')], ['brand', t('mail.fmt.font.brand')], ['mono', t('mail.fmt.font.mono')]]} />
  );
}
function SizeBox({ ctx, layout }) {
  const z = f(ctx).z;
  const value = typeof z === 'number' ? String(z) : NAMED.includes(z) ? z : 'normal';
  const points = POINT_SIZES.map((n) => [String(n), String(n)]);
  return (
    <Dropdown small width={layout === 'classic' ? 84 : 78} disabled={!ctx.ed} value={value}
      onChange={(v) => { ctx.ed?.format?.({ z: NAMED.includes(v) ? (v === 'normal' ? null : v) : Number(v) }); setTimeout(() => ctx.focus(), 0); }}
      options={[...NAMED.map((k) => [k, t(`mail.fmt.size.${k}`)]), ...(typeof z === 'number' && !POINT_SIZES.includes(z) ? [[String(z), String(z)]] : []), ...points]} />
  );
}

const SPACINGS = [1, 1.15, 1.5, 2];

export const commands = [
  // ---- clipboard ----
  { id: 'core.paste', ...both, group: 'clipboard', order: 10, label: 'mail.compose.paste', icon: ic('paste'), kind: 'menu', big: true, simple: true,
    enabled: (ctx) => !!ctx.body,
    items: (ctx) => [
      { label: t('mail.compose.paste'), hint: 'Ctrl+V', onClick: () => ctx.body?.paste?.() },
      { label: t('shell.edit.pastePlain'), onClick: () => (ctx.ed?.pastePlain ? ctx.ed.pastePlain() : ctx.body?.paste?.()) },
    ] },
  { id: 'core.cut', ...both, group: 'clipboard', order: 20, label: 'mail.compose.cut', icon: ic('cut'), kind: 'button',
    enabled: (ctx) => !!ctx.body?.hasSelection?.(), run: (ctx) => ctx.body?.cut?.() },
  { id: 'core.copy', ...both, group: 'clipboard', order: 21, label: 'mail.compose.copy', icon: ic('copy'), kind: 'button',
    enabled: (ctx) => !!ctx.body?.hasSelection?.(), run: (ctx) => ctx.body?.copy?.() },
  { id: 'core.painter', ...both, group: 'clipboard', order: 22, label: 'mail.ribbon.core.painter', icon: ic('painter'), kind: 'toggle', rich: true, simple: true,
    active: painting,
    run: (ctx) => {
      if (painting(ctx)) { ctx.ed?.applyFormat?.(null); return; }
      const style = ctx.ed?.copyFormat?.() || null;
      if (!style || !ctx.ed.armFormat) return;
      ctx.ed.armFormat(style);
      ctx.say(t('mail.ribbon.core.painterNext'));
    } },
  { id: 'core.undo', ...both, group: 'clipboard', order: 30, label: 'shell.edit.undo', icon: ic('undo'), kind: 'button', simple: true,
    enabled: (ctx) => !!(ctx.body && ctx.body.undo), run: (ctx) => ctx.body?.undo?.() },
  { id: 'core.redo', ...both, group: 'clipboard', order: 31, label: 'shell.edit.redo', icon: ic('redo'), kind: 'button',
    enabled: (ctx) => !!(ctx.body && ctx.body.redo), run: (ctx) => ctx.body?.redo?.() },

  // ---- the text ----
  { id: 'core.font', ...both, group: 'text', order: 10, row: 1, label: 'mail.ribbon.core.font', kind: 'custom', simple: true, width: 112, render: (ctx, layout) => <FontBox ctx={ctx} layout={layout} /> },
  { id: 'core.size', ...both, group: 'text', order: 11, row: 1, label: 'mail.ribbon.core.size', kind: 'custom', simple: true, width: 84, render: (ctx, layout) => <SizeBox ctx={ctx} layout={layout} /> },
  { id: 'core.grow', ...both, group: 'text', order: 12, row: 1, compact: true, rich: true, label: 'mail.ribbon.core.grow', icon: ic('grow'), kind: 'button', run: (ctx) => ctx.ed?.grow?.(1) },
  { id: 'core.shrink', ...both, group: 'text', order: 13, row: 1, compact: true, rich: true, label: 'mail.ribbon.core.shrink', icon: ic('shrink'), kind: 'button', run: (ctx) => ctx.ed?.grow?.(-1) },
  { id: 'core.clear', ...both, group: 'text', order: 14, row: 1, compact: true, rich: true, label: 'mail.fmt.clear', icon: ic('clear'), kind: 'button', run: (ctx) => ctx.ed?.clearFormat?.() },
  { id: 'core.bold', ...both, group: 'text', order: 20, row: 2, compact: true, simple: true, label: 'mail.fmt.bold', icon: ic('bold'), kind: 'toggle',
    enabled: writes, active: (ctx) => !!f(ctx).b, run: mark('b', '**') },
  { id: 'core.italic', ...both, group: 'text', order: 21, row: 2, compact: true, simple: true, label: 'mail.fmt.italic', icon: ic('italic'), kind: 'toggle',
    enabled: writes, active: (ctx) => !!f(ctx).i, run: mark('i', '*') },
  { id: 'core.underline', ...both, group: 'text', order: 22, row: 2, compact: true, simple: true, rich: true, label: 'mail.fmt.underline', icon: ic('underline'), kind: 'toggle',
    active: (ctx) => !!f(ctx).u, run: (ctx) => ctx.ed?.toggle?.('u') },
  { id: 'core.strike', ...both, group: 'text', order: 23, row: 2, compact: true, simple: true, label: 'mail.fmt.strike', icon: ic('strike'), kind: 'toggle',
    enabled: writes, active: (ctx) => !!f(ctx).s, run: mark('s', '~~') },
  { id: 'core.sub', ...both, group: 'text', order: 24, row: 2, compact: true, rich: true, label: 'mail.ribbon.core.sub', icon: ic('sub'), kind: 'toggle',
    active: (ctx) => !!f(ctx).sub, run: (ctx) => ctx.ed?.toggle?.('sub') },
  { id: 'core.sup', ...both, group: 'text', order: 25, row: 2, compact: true, rich: true, label: 'mail.ribbon.core.sup', icon: ic('sup'), kind: 'toggle',
    active: (ctx) => !!f(ctx).sup, run: (ctx) => ctx.ed?.toggle?.('sup') },
  { id: 'core.highlight', ...both, group: 'text', order: 26, row: 2, compact: true, simple: true, rich: true, label: 'mail.fmt.highlight', icon: ic('highlight', (ctx) => f(ctx).h || undefined),
    kind: 'popover', popoverWidth: 180,
    popover: (ctx, close) => <Swatches colors={HIGHLIGHTS} onPick={(c) => { ctx.ed?.format?.({ h: c }); close(); }} /> },
  { id: 'core.color', ...both, group: 'text', order: 27, row: 2, compact: true, simple: true, rich: true, label: 'mail.fmt.color', icon: ic('color', (ctx) => f(ctx).c || undefined),
    kind: 'popover', popoverWidth: 180,
    popover: (ctx, close) => <Swatches colors={PALETTE} onPick={(c) => { ctx.ed?.format?.({ c }); close(); }} /> },

  // ---- the paragraph ----
  { id: 'core.bullets', ...both, group: 'paragraph', order: 10, row: 1, compact: true, simple: true, label: 'mail.fmt.bullets', icon: ic('bullets'), kind: 'toggle',
    enabled: writes, active: (ctx) => f(ctx).l === 'ul', run: (ctx) => (ctx.ed ? ctx.ed.list?.('ul') : ctx.md?.list?.('bullet')) },
  { id: 'core.numbers', ...both, group: 'paragraph', order: 11, row: 1, compact: true, simple: true, label: 'mail.fmt.numbers', icon: ic('numbers'), kind: 'toggle',
    enabled: writes, active: (ctx) => f(ctx).l === 'ol', run: (ctx) => (ctx.ed ? ctx.ed.list?.('ol') : ctx.md?.list?.('num')) },
  { id: 'core.outdent', ...both, group: 'paragraph', order: 12, row: 1, compact: true, simple: true, rich: true, label: 'mail.fmt.outdent', icon: ic('outdent'), kind: 'button', run: (ctx) => ctx.ed?.indent?.(-1) },
  { id: 'core.indent', ...both, group: 'paragraph', order: 13, row: 1, compact: true, simple: true, rich: true, label: 'mail.fmt.indent', icon: ic('indent'), kind: 'button', run: (ctx) => ctx.ed?.indent?.(1) },
  { id: 'core.quote', ...both, group: 'paragraph', order: 14, row: 1, compact: true, label: 'mail.fmt.quote', icon: ic('quote'), kind: 'toggle',
    enabled: writes, active: (ctx) => !!f(ctx).q, run: (ctx) => (ctx.ed ? ctx.ed.quote?.() : ctx.md?.quote?.()) },
  { id: 'core.align', ...both, group: 'paragraph', order: 20, row: 2, compact: true, simple: true, rich: true, label: 'mail.fmt.align',
    icon: ic('alignStart'), kind: 'menu',
    items: (ctx) => [['start', 'mail.fmt.alignStart'], ['center', 'mail.fmt.alignCenter'], ['end', 'mail.fmt.alignEnd'], ['justify', 'mail.ribbon.core.justify']]
      .map(([al, key]) => ({ label: t(key), checked: (f(ctx).al || 'start') === al, onClick: () => ctx.ed?.align?.(al) })) },
  { id: 'core.spacing', ...both, group: 'paragraph', order: 21, row: 2, compact: true, simple: true, rich: true, label: 'mail.ribbon.core.spacing', icon: ic('spacing'), kind: 'menu',
    items: (ctx) => SPACINGS.map((v) => ({ label: formatNumber(v), checked: (f(ctx).ls || 1) === v, onClick: () => ctx.ed?.lineSpacing?.(v) })) },
  { id: 'core.direction', ...both, group: 'paragraph', order: 22, row: 2, compact: true, rich: true, label: 'mail.ribbon.core.direction', icon: ic('direction'), kind: 'menu',
    items: (ctx) => [
      { label: t('mail.fmt.automatic'), checked: !f(ctx).dir, onClick: () => ctx.ed?.direction?.(null) },
      { label: t('mail.ribbon.core.ltr'), checked: f(ctx).dir === 'ltr', onClick: () => ctx.ed?.direction?.('ltr') },
      { label: t('mail.ribbon.core.rtl'), checked: f(ctx).dir === 'rtl', onClick: () => ctx.ed?.direction?.('rtl') },
    ] },
  { id: 'core.code', ...both, group: 'paragraph', order: 23, row: 2, compact: true, simple: true, label: 'mail.ribbon.core.code', icon: ic('code'), kind: 'button',
    visible: (ctx) => ctx.format === 'markdown', run: (ctx) => ctx.md?.wrap?.('`', '`') },
  { id: 'core.styles', ...both, group: 'paragraph', order: 30, row: 3, simple: true, rich: true, label: 'mail.ribbon.core.styles', icon: ic('styles'), kind: 'menu',
    items: (ctx) => [
      { label: t('mail.ribbon.core.normal'), checked: !f(ctx).hd && !f(ctx).q, onClick: () => { if (f(ctx).q) ctx.ed?.quote?.(); ctx.ed?.heading?.(0); } },
      ...[1, 2, 3].map((n) => ({ label: t('mail.ribbon.core.heading', { n }), checked: f(ctx).hd === n, onClick: () => { if (f(ctx).hd !== n) ctx.ed?.heading?.(n); } })),
      { label: t('mail.fmt.quote'), checked: !!f(ctx).q, onClick: () => ctx.ed?.quote?.() },
    ] },
  { id: 'core.mdPreview', ...both, group: 'paragraph', order: 40, row: 3, label: 'mail.compose.showPreview', icon: ic('preview'), kind: 'toggle', simple: true, keepFocus: true,
    visible: (ctx) => ctx.format === 'markdown', active: (ctx) => !!ctx.view?.preview, run: (ctx) => ctx.view?.togglePreview?.() },

  // ---- dictation (Dictate.jsx: the person's own button; an agent never starts one) ----
  { id: 'core.dictate', tab: 'message', group: 'voice', order: 10, label: 'mail.dictate.start', kind: 'custom', simple: true, width: 92,
    render: (ctx) => <DictateButton edRef={ctx.edRef} onError={ctx.fail} /> },

  // ---- signing and encrypting: always there; with no key for this account they open Settings → Security ----
  { id: 'core.sign', tab: 'message', also: ['options'], group: 'tags', order: 30, label: 'mail.ribbon.core.sign', icon: ic('sign'), kind: 'toggle', simple: true, keepFocus: true,
    active: (ctx) => !!ctx.crypto?.sign, run: (ctx) => (ctx.crypto?.hasKey ? ctx.crypto.toggleSign() : ctx.crypto?.openSecurity?.()) },
  { id: 'core.encrypt', tab: 'message', also: ['options'], group: 'tags', order: 31, label: 'mail.ribbon.core.encrypt', icon: ic('lock'), kind: 'toggle', simple: true, keepFocus: true,
    active: (ctx) => !!ctx.crypto?.encrypt, run: (ctx) => (ctx.crypto?.hasKey ? ctx.crypto.toggleEncrypt() : ctx.crypto?.openSecurity?.()) },
];
