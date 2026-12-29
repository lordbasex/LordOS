// safespace.jsx — how much of a safe is used (docs/ENCRYPTED-DISKS.md section 4.4b): one bar and its text, for Files (its sidebar, Get Info, the status
// bar) and Passwords. The rules are safemodel.js spaceOf's; the numbers safe.js's, or the row Passwords is given. In memory only.
import { View, Text } from '@lordos/runtime';
import { t as tr } from './i18n.js';
import { formatBytes } from './system.js';
import { ProgressBar, Tooltip, typeScale } from './controls.jsx';
import { useTheme } from './theme.js';
import { shownSize } from './safemodel.js';
import { useSafeSpace, safeSpaces, safeMaxOf } from './safe.js';

// "7.1 GB of up to 100 GB" for a closed one: what its file takes. "6.9 GB used of 98 GB": what is inside an open one
export function spaceText(s) {
  if (!s) return '';
  if (s.part === null) return formatBytes(s.max);
  return tr(s.open ? 'safes.space.open' : 'safes.space.closed', { used: formatBytes(s.used), max: formatBytes(s.max) });
}
// a file's size as Files says it: for a safe, what it takes and up to how much
export const fileSizeText = (e) => {
  const n = shownSize(e), s = e?.path ? safeSpaces.get()[e.path] : null, max = s && !s.open ? s.max : safeMaxOf(e);
  return max > n ? tr('safes.space.closed', { used: formatBytes(n), max: formatBytes(max) }) : formatBytes(n);
};
// what there is to know, or '': nearly full, and a disk with less room than the safe may still take. Said in words: the bar's colour is not the only sign
export const spaceWarning = (s) => (!s ? '' : s.below ? tr('safes.space.below', { free: formatBytes(s.free) }) : s.nearly ? tr('safes.space.nearly', { free: formatBytes(s.free) }) : '');
const percent = (s) => tr('safes.space.percent', { count: s.used > 0 ? Math.max(1, Math.floor(s.part * 100)) : 0 });

// thin: only the bar, with its text for who points at it or listens (Files' sidebar)
export function SafeMeter({ space: s, thin = false, style }) {
  const t = useTheme();
  if (!s) return null;
  const text = spaceText(s), warn = spaceWarning(s), said = [text, s.part === null ? '' : percent(s), warn].filter(Boolean).join(' · ');
  const bar = s.part === null ? null : <ProgressBar value={s.part} height={thin ? 3 : 6} color={warn ? '#ff9f0a' : undefined} style={{ alignSelf: 'stretch', backgroundColor: t.mode === 'dark' ? 'rgba(255,255,255,0.18)' : 'rgba(0,0,0,0.13)' }} />;    // its empty part is seen in every theme
  if (thin) return bar ? <Tooltip text={said}><View accessibilityRole="progressbar" accessibilityLabel={said} style={style}>{bar}</View></Tooltip> : null;
  return (
    <View accessibilityRole="progressbar" accessibilityLabel={said} style={[{ gap: 5, alignSelf: 'stretch' }, style]}>
      {bar}
      <View style={{ flexDirection: 'row', gap: 8 }}>
        <Text style={{ flex: 1, minWidth: 0, fontSize: typeScale.callout, color: t.textDim, textAlign: 'start' }}>{text}</Text>
        {s.part === null ? null : <Text style={{ fontSize: typeScale.callout, color: t.textDim }}>{percent(s)}</Text>}
      </View>
      {warn ? <Text style={{ fontSize: typeScale.callout, lineHeight: 16, color: t.text, textAlign: 'start' }}>{`⚠ ${warn}`}</Text> : null}
    </View>
  );
}

// under an open safe's row in Files' sidebar
export function SafeSideMeter({ path }) {
  const s = useSafeSpace(path);
  return s ? <SafeMeter space={s} thin style={{ marginHorizontal: 8, marginBottom: 4, paddingInlineStart: 26 }} /> : null;
}
