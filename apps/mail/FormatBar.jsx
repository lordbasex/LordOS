// FormatBar.jsx — the formatting bar of Mail's rich text editor (Mail roadmap stage 2), in the compose window and in
// Settings → Signatures: font, size, bold, italic, underline, strike, text color, highlight, lists, indent, quote,
// alignment, link, picture and clear formatting. api is the RichEditor's apiRef; fmt its state at the caret.
import { View, Text, useTheme, t, Dropdown, MenuButton, Popover, Button, TextInput } from '@lordos/sdk';
import { useRef, useState } from 'react';
import { Sheet } from './Setup.jsx';

export const PALETTE = ['#000000', '#5f6368', '#9aa0a6', '#ffffff', '#d93025', '#e8710a', '#f9ab00', '#188038', '#1a73e8', '#7b1fa2', '#c2185b', '#00897b'];
export const HIGHLIGHTS = ['#fff176', '#a5d6a7', '#90caf9', '#f48fb1', '#ffcc80', '#e0e0e0'];
export function ToolButton({ label, onClick, hint, bold, strike, under, italic, active, color, width }) {
  const th = useTheme();
  return (
    <View onClick={onClick} title={hint} style={{ minWidth: width || 28, height: 26, paddingHorizontal: 6, borderRadius: 6, alignItems: 'center', justifyContent: 'center',
      backgroundColor: active ? `${th.accent}55` : th.control }}>
      <Text style={{ fontSize: 13, fontWeight: bold ? 700 : 500, color: italic ? (th.mode === 'dark' ? '#d9cffb' : '#5b4aa3') : th.text }}>{label}</Text>
      {/* the engine has no strike-through or underline style: a hairline across or under the letter */}
      {strike ? <View style={{ position: 'absolute', left: 9, right: 9, top: 13, height: 1, backgroundColor: th.text }} /> : null}
      {under ? <View style={{ position: 'absolute', left: 9, right: 9, top: 19, height: 1, backgroundColor: th.text }} /> : null}
      {color !== undefined ? <View style={{ position: 'absolute', left: 6, right: 6, bottom: 3, height: 3, borderRadius: 1, backgroundColor: color || th.text }} /> : null}
    </View>
  );
}

// the swatches of a text color or highlight; null is "automatic" (none)
export function Swatches({ colors, onPick }) {
  const th = useTheme();
  return (
    <View style={{ gap: 6, padding: 4 }}>
      <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 6, width: 6 * 26 }}>
        {colors.map((c) => <View key={c} onClick={() => onPick(c)} style={{ width: 20, height: 20, borderRadius: 4, backgroundColor: c, borderWidth: 1, borderColor: th.separator }} />)}
      </View>
      <Text onClick={() => onPick(null)} style={{ fontSize: 12, color: th.accent, textAlign: 'start' }}>{t('mail.fmt.automatic')}</Text>
    </View>
  );
}

export function LinkSheet({ link, onCancel, onDone }) {
  const th = useTheme();
  const [text, setText] = useState(link?.text || '');
  const [href, setHref] = useState(link?.href || '');
  return (
    <Sheet width={420}>
      <Text style={{ fontSize: 15, fontWeight: 700, color: th.text, textAlign: 'start' }}>{t('mail.fmt.linkTitle')}</Text>
      <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.fmt.linkText')}</Text>
      <TextInput value={text} onChange={setText} spellCheck={false} />
      <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('mail.fmt.linkAddress')}</Text>
      <TextInput value={href} onChange={setHref} autoFocus spellCheck={false} writing={false} onSubmit={() => onDone(href, text)} />
      <View style={{ flexDirection: 'row', justifyContent: 'flex-end', gap: 8 }}>
        {link?.href ? <Button label={t('mail.fmt.linkRemove')} onClick={() => onDone('', text)} /> : null}
        <Button label={t('mail.close')} onClick={onCancel} />
        <Button primary label={t('mail.fmt.linkOk')} onClick={() => onDone(href, text)} />
      </View>
    </Sheet>
  );
}

export function FormatBar({ api, fmt, onLink, onPicture, pictureLabel, children }) {
  const colorBtn = useRef(null), hlBtn = useRef(null);
  const [pop, setPop] = useState(null);               // 'color' | 'highlight'
  const f = fmt || {};
  const doFmt = (fn) => { fn(api.current); setTimeout(() => api.current?.focus?.(), 0); };
  return (
    <>
        <View style={{ flexDirection: 'row', alignItems: 'center', gap: 4, paddingHorizontal: 12, minHeight: 38, flexWrap: 'wrap' }}>
          <Dropdown small width={104} value={f.f || 'sans'} onChange={(v) => doFmt((a) => a?.format({ f: v === 'sans' ? null : v }))}
            options={[['sans', t('mail.fmt.font.sans')], ['brand', t('mail.fmt.font.brand')], ['mono', t('mail.fmt.font.mono')]]} />
          <Dropdown small width={92} value={f.z || 'normal'} onChange={(v) => doFmt((a) => a?.format({ z: v === 'normal' ? null : v }))}
            options={[['small', t('mail.fmt.size.small')], ['normal', t('mail.fmt.size.normal')], ['large', t('mail.fmt.size.large')], ['huge', t('mail.fmt.size.huge')]]} />
          <ToolButton label="B" bold active={f.b} hint={t('mail.fmt.bold')} onClick={() => doFmt((a) => a?.toggle('b'))} />
          <ToolButton label="I" italic active={f.i} hint={t('mail.fmt.italic')} onClick={() => doFmt((a) => a?.toggle('i'))} />
          <ToolButton label="U" under active={f.u} hint={t('mail.fmt.underline')} onClick={() => doFmt((a) => a?.toggle('u'))} />
          <ToolButton label="S" strike active={f.s} hint={t('mail.fmt.strike')} onClick={() => doFmt((a) => a?.toggle('s'))} />
          <View ref={colorBtn}><ToolButton label="A" color={f.c || null} hint={t('mail.fmt.color')} onClick={() => setPop(pop === 'color' ? null : 'color')} /></View>
          <View ref={hlBtn}><ToolButton label="▇" color={f.h || 'transparent'} hint={t('mail.fmt.highlight')} onClick={() => setPop(pop === 'highlight' ? null : 'highlight')} /></View>
          <ToolButton label="• ≡" active={f.l === 'ul'} hint={t('mail.fmt.bullets')} onClick={() => doFmt((a) => a?.list('ul'))} />
          <ToolButton label="1. ≡" active={f.l === 'ol'} hint={t('mail.fmt.numbers')} onClick={() => doFmt((a) => a?.list('ol'))} />
          <ToolButton label="⇤" hint={t('mail.fmt.outdent')} onClick={() => doFmt((a) => a?.indent(-1))} />
          <ToolButton label="⇥" hint={t('mail.fmt.indent')} onClick={() => doFmt((a) => a?.indent(1))} />
          <ToolButton label="❝" active={f.q} hint={t('mail.fmt.quote')} onClick={() => doFmt((a) => a?.quote())} />
          <MenuButton small icon={f.al === 'center' ? '≡' : f.al === 'end' ? '⫸' : '⫷'} title={t('mail.fmt.align')} items={[
            { label: t('mail.fmt.alignStart'), checked: f.al === 'start', onClick: () => doFmt((a) => a?.align('start')) },
            { label: t('mail.fmt.alignCenter'), checked: f.al === 'center', onClick: () => doFmt((a) => a?.align('center')) },
            { label: t('mail.fmt.alignEnd'), checked: f.al === 'end', onClick: () => doFmt((a) => a?.align('end')) },
          ]} />
          <ToolButton label="🔗" active={!!f.a} hint={t('mail.fmt.link')} onClick={onLink} />
          <ToolButton label="🖼" hint={pictureLabel || t('mail.fmt.picture')} onClick={onPicture} />
          {children}
          <ToolButton label="T̸" hint={t('mail.fmt.clear')} onClick={() => doFmt((a) => a?.clearFormat())} />
        </View>
      {pop && (
        <Popover anchor={pop === 'color' ? colorBtn : hlBtn} onClose={() => setPop(null)} width={180}>
          <Swatches colors={pop === 'color' ? PALETTE : HIGHLIGHTS} onPick={(c) => { const k = pop === 'color' ? 'c' : 'h'; setPop(null); doFmt((a) => a?.format({ [k]: c })); }} />
        </Popover>
      )}
    </>
  );
}
