// parts.jsx — what Backups' screens are made of: words for a time and a size, the badge and the line of a destination, the
// notes, the glyphs, the sheets, and saving a change (which waits for lord-server's answer about a new place).
import {
  View, Text, Image, ScrollView, Button, Spinner, useTheme, useAppFocused, addListener, hasTextFocus, t as tr, errorText, formatDate, formatTime, formatNumber, formatBytes,
  weekdayName, direction, backup, spacing, typeScale, fs, disks,
} from '@lordos/sdk';
import { useEffect, useMemo, useRef, useState } from 'react';
import { choicesOf, madeBy, placeOf, baseName, lastDays, onHomeDisk, sameItem, isBefore, placeOfRel, placeIn, placeName, madeAt } from './model.js';

// ---- words ----
export const RED = '#e5534b';
export const nowSec = () => Date.now() / 1000;
// a name in another script at the start of a line would turn a right-to-left line around: kept apart (Unicode's isolate)
export const apart = (name) => (direction() === 'rtl' ? `\u2068${name}\u2069` : name);
const day = (s) => { const d = new Date(s * 1000); return Math.round(Date.UTC(d.getFullYear(), d.getMonth(), d.getDate()) / 864e5); };
// "today 13:51", "yesterday 22:00", "Saturday 14:05", else the date and the time
export function when(sec) {
  if (!sec) return '';
  const d = new Date(sec * 1000), ago = day(Date.now() / 1000) - day(sec), time = formatTime(d);
  if (ago === 0) return tr('backup.when.today', { time });
  if (ago === 1) return tr('backup.when.yesterday', { time });
  if (ago === -1) return tr('backup.when.tomorrow', { time });
  if (lastDays(sec, Date.now() / 1000)) return `${weekdayName(d.getDay(), false)} ${time}`;
  return `${formatDate(d, 'short')} ${time}`;
}
// with everything, for a title that has it in the middle: “Tuesday, November 3, 10:00 AM”, with the year when it is another one
export function whenFull(sec) {
  const d = new Date(sec * 1000);
  return sec ? `${formatDate(d, d.getFullYear() === new Date().getFullYear() ? 'dayMonth' : 'long')}, ${formatTime(d)}` : '';
}
// the same inside a sentence: “the last one, on Saturday at 01:07”
export function lastWas(sec) {
  if (!sec) return '';
  const d = new Date(sec * 1000), ago = day(Date.now() / 1000) - day(sec), time = formatTime(d);
  if (ago === 0) return tr('backup.last.today', { time });
  if (ago === 1) return tr('backup.last.yesterday', { time });
  if (ago > 1 && lastDays(sec, Date.now() / 1000)) return tr('backup.last.weekday', { day: weekdayName(d.getDay(), false), time });
  return tr('backup.last.date', { date: formatDate(d, 'short'), time });
}
// at the start of a line
export const cap = (s) => (s ? s.charAt(0).toUpperCase() + s.slice(1) : s);
// code lines from C (backup.c, errcode.h) → translated text; anything else is shown as is. A passphrase is called what the
// window calls it.
const OWN = { 'backup.wrongPassphrase': 'backup.pass.wrong', 'backup.passphraseShort': 'backup.pass.short', 'backup.badPassphrase': 'backup.pass.short', 'backup.plainBackupsExist': 'backup.protect.at.hasPlain' };
export const errText = (e) => (e ? (OWN[e] ? tr(OWN[e]) : errorText(e)) : '');
export const thrown = (e) => { const m = String(e?.message || e); return m === 'backup.keys.afar' ? tr('backup.keys.err.afar') : errText(m); };
export const count = (key, n) => tr(key, { count: formatNumber(n, 0), plural: n });
export const listOf = (names, max = 3) => (names.length > max ? `${names.slice(0, max).join(', ')} ${tr('backup.andMore', { count: formatNumber(names.length - max, 0) })}` : names.join(', '));

export const jobName = (job) => job?.name || tr('backup.job.personal');
// sources: the job's, for the name of what is on another disk (".lordos-places/<n>/…")
export function relName(rel, sources) {
  const p = placeOfRel(rel), s = p && placeIn(sources, p.n);
  return rel ? (s ? [placeName(s), ...p.rest.split('/').filter(Boolean)] : rel.split('/')).join(direction() === 'rtl' ? ' ‹ ' : ' › ') : tr('backup.home');
}
// (a disk that isn't there has no name to show, only where it was)
export function onDisk(path, vols, home) { const at = placeOf(path, vols, home); return at.vol ? tr('backup.source.onDisk', { disk: apart(at.name), path: apart(path) }) : apart(path); }
// a row of the tree: a source by its whole path, what is in it by its name
export const baseLabel = (rel, depth, sources) => (depth ? baseName(rel) : relName(rel, sources));
export function destName(path, vols, home) {
  const p = placeOf(path, vols, home);
  return p.rel ? `${p.name} ${direction() === 'rtl' ? '‹' : '›'} ${p.rel}` : p.name;
}
// …with word of it when it is what a job had there before its backups opened with a key
export const destTitle = (job, c, vols, home) => { const name = destName(c.path, vols, home); return isBefore(job, c) ? tr('backup.keys.card.before', { name: apart(name) }) : name; };
export const schedule = (d) => (d.interval === 'manual' || d.interval === 'hourly' || !d.at ? tr(`backup.every.${d.interval}`) : tr(`backup.every.${d.interval}At`, { time: atText(d.at) }));
const atText = (at) => { const [h, m] = at.split(':').map(Number); const d = new Date(); d.setHours(h, m, 0, 0); return formatTime(d); };
// what a destination says in one line, after its name
export function lineOf(v, d) {
  if (v.key === 'copying' || ((v.key === 'paused' || v.key === 'battery') && v.pct !== null)) return tr(`backup.line.${v.key}`) + (v.pct === null ? '' : `, ${formatNumber(v.pct, 0)} %`);
  if (v.key === 'stopped' && d.next > nowSec()) return tr('backup.line.stoppedNext', { when: when(d.next) });
  if (v.key === 'away' && v.days) return tr('backup.line.awayDays', { count: formatNumber(v.days, 0), plural: v.days });
  if (v.key === 'ok' || v.key === 'late' || v.key === 'partial') return tr(`backup.line.${v.key}`, { when: when(v.key === 'partial' ? d.last?.when || madeAt(d) : d.lastOk) });
  return tr(`backup.line.${v.key}`);
}

// ---- small pieces ----
export function Row({ children, style, ...rest }) {
  return <View {...rest} style={{ flexDirection: 'row', alignItems: 'center', gap: 10, ...style }}>{children}</View>;
}
export function Label({ children, dim, size = 13, weight = 400, one, style }) {
  const th = useTheme();
  return <Text style={{ fontSize: size, fontWeight: weight, color: dim ? th.textDim : th.text, textAlign: 'start', ...(one ? { whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' } : { lineHeight: 1.35 }), ...style }}>{children}</Text>;
}
export const Caption = ({ children, style }) => <Label dim size={12} weight={600} one style={{ marginLeft: 2, ...style }}>{children}</Label>;
// a problem, said next to what it is about
export const Problem = ({ children }) => <Label size={typeScale.callout} style={{ color: RED }}>{children}</Label>;

const TONES = { ok: ['#30d158', '#8be5a6', '#19713a'], busy: ['#4f9dff', '#b0d2ff', '#1459b3'], warn: ['#ff9f0a', '#ffd08a', '#875400'], bad: ['#ff453a', '#ffb3ad', '#b3261e'], off: ['#8e8e93', null, null] };
const rgba = (hex, a) => `rgba(${parseInt(hex.slice(1, 3), 16)},${parseInt(hex.slice(3, 5), 16)},${parseInt(hex.slice(5, 7), 16)},${a})`;
const inkOf = (tone, th) => (th.mode === 'dark' ? TONES[tone][1] : TONES[tone][2]) || th.textDim;
export const Dot = ({ tone }) => <View style={{ width: 8, height: 8, borderRadius: 4, flexShrink: 0, backgroundColor: TONES[tone][0] }} />;
export function Badge({ tone, children }) {
  const th = useTheme();
  return (
    <View style={{ height: 20, paddingHorizontal: 9, borderRadius: 10, justifyContent: 'center', flexShrink: 0, backgroundColor: rgba(TONES[tone][0], th.mode === 'dark' ? 0.24 : 0.16) }}>
      <Text style={{ fontSize: 11.5, fontWeight: 500, whiteSpace: 'nowrap', color: inkOf(tone, th) }}>{children}</Text>
    </View>
  );
}
// a note in a box: 'busy' (to know), 'warn' (to mind), 'bad', 'ok'
export function Note({ tone = 'busy', title, children, action }) {
  const th = useTheme();
  const ink = inkOf(tone, th);
  return (
    <View style={{ borderRadius: 8, paddingHorizontal: 12, paddingVertical: 9, gap: 6, backgroundColor: rgba(TONES[tone][0], th.mode === 'dark' ? 0.16 : 0.12), border: `1px solid ${rgba(TONES[tone][0], 0.4)}` }}>
      {title ? <Text style={{ fontSize: 12.5, fontWeight: 600, lineHeight: 1.4, textAlign: 'start', color: ink }}>{title}</Text> : null}
      {children ? <Text style={{ fontSize: 12.5, lineHeight: 1.4, textAlign: 'start', color: ink }}>{children}</Text> : null}
      {action ? <Row>{action}</Row> : null}
    </View>
  );
}

// a rounded box whose rows are separated by a line; pad: the sides of each
export function Box({ children, style }) {
  const th = useTheme();
  const rows = (Array.isArray(children) ? children.flat() : [children]).filter(Boolean);
  return (
    <View style={{ borderRadius: th.groupRadius, overflow: 'hidden', backgroundColor: th.mode === 'dark' ? 'rgba(255,255,255,0.045)' : 'rgba(0,0,0,0.028)', border: `1px solid ${th.separator}`, ...style }}>
      {rows.map((r, i) => <View key={r.key ?? i} style={i ? { borderTopWidth: 1, borderTopColor: th.separator } : null}>{r}</View>)}
    </View>
  );
}
// a row of a Box: a glyph, a title with a line under it, and what goes at the end
export function Item({ icon, title, detail, children, end }) {
  return (
    <Row style={{ minHeight: 54, gap: 12, paddingHorizontal: 14, paddingVertical: 9 }}>
      {icon ? <View style={{ width: 26, alignItems: 'center', flexShrink: 0 }}>{icon}</View> : null}
      <View style={{ flex: 1, minWidth: 0, gap: 1 }}>
        <Label weight={600} one>{title}</Label>
        {detail ? <Label dim size={12}>{detail}</Label> : null}
        {children}
      </View>
      {end}
    </Row>
  );
}
// text that does something, in the accent: "+ Add folder…"
export function LinkButton({ label, onClick, final = false, disabled }) {
  const th = useTheme();
  const [hot, setHot] = useState(false);
  return (
    <View onClick={disabled ? undefined : onClick} focusable={!disabled} accessibilityRole="button" accessibilityState={{ disabled: !!disabled }} handsFinal={final ? true : undefined}
      onMouseEnter={() => setHot(true)} onMouseLeave={() => setHot(false)}
      style={{ height: 28, paddingHorizontal: 6, borderRadius: 6, justifyContent: 'center', backgroundColor: hot && !disabled ? th.hover : 'transparent', opacity: disabled ? 0.45 : 1 }}>
      <Text style={{ fontSize: 13, fontWeight: 500, whiteSpace: 'nowrap', color: th.mode === 'dark' ? lighter(th.accent) : th.accent }}>{label}</Text>
    </View>
  );
}
// the accent as text on a dark box: nearer to white, to be read
const lighter = (hex) => (/^#[0-9a-f]{6}$/i.test(hex) ? `#${[1, 3, 5].map((i) => Math.round(parseInt(hex.slice(i, i + 2), 16) * 0.65 + 255 * 0.35).toString(16).padStart(2, '0')).join('')}` : hex);
export const tint = (th, a) => (/^#[0-9a-f]{6}$/i.test(th.accent) ? rgba(th.accent, a) : th.hover);

function Ring({ on }) {
  const th = useTheme();
  return (
    <View style={{ width: 16, height: 16, borderRadius: 8, flexShrink: 0, alignItems: 'center', justifyContent: 'center', border: on ? `5px solid ${th.accent}` : `1.5px solid ${th.textDim}`, backgroundColor: on ? '#fff' : 'transparent' }} />
  );
}
// a row to choose one of several places; a card to choose one of several ways
export function Pick({ on, onClick, icon, title, detail, warn, disabled }) {
  const th = useTheme();
  return (
    <View onClick={disabled ? undefined : onClick} focusable={!disabled} accessibilityRole="radio" accessibilityState={{ checked: !!on, disabled: !!disabled }} style={{ backgroundColor: on ? tint(th, 0.22) : 'transparent', opacity: disabled ? 0.5 : 1 }}>
      <Row style={{ minHeight: 54, gap: 12, paddingHorizontal: 14, paddingVertical: 9 }}>
        <Ring on={on} />
        <View style={{ width: 26, alignItems: 'center', flexShrink: 0 }}>{icon}</View>
        <View style={{ flex: 1, minWidth: 0, gap: 1 }}>
          <Label weight={600} one>{title}</Label>
          {detail ? <Label dim size={12}>{detail}</Label> : null}
          {warn ? <Label size={12} style={{ color: inkOf('warn', th) }}>{warn}</Label> : null}
        </View>
      </Row>
    </View>
  );
}
export function Card({ on, onClick, title, detail, style }) {
  const th = useTheme();
  return (
    <View onClick={onClick} focusable accessibilityRole="radio" accessibilityState={{ checked: !!on }}
      style={{ borderRadius: th.groupRadius, padding: 14, gap: 7, backgroundColor: on ? tint(th, 0.22) : th.mode === 'dark' ? 'rgba(255,255,255,0.06)' : 'rgba(0,0,0,0.028)', border: `1px solid ${on ? th.accent : th.separator}`, ...style }}>
      <Row><Ring on={on} /><Label weight={600} style={{ flex: 1, minWidth: 0 }}>{title}</Label></Row>
      <Label dim size={12}>{detail}</Label>
    </View>
  );
}
// boxes side by side while there is room (cols), one under the other when there isn't
export function Columns({ cols, gap = 14, children, stretch = true }) {
  const list = (Array.isArray(children) ? children.flat() : [children]).filter(Boolean);
  if (cols < 2) return <View style={{ gap }}>{list}</View>;
  const rows = [];
  for (let i = 0; i < list.length; i += cols) rows.push(list.slice(i, i + cols));
  return (
    <View style={{ gap }}>
      {rows.map((r, i) => (
        <View key={i} style={{ flexDirection: 'row', gap, alignItems: stretch ? 'stretch' : 'flex-start' }}>
          {Array.from({ length: cols }, (_, k) => <View key={k} style={{ flexGrow: 1, flexShrink: 1, flexBasis: 0, minWidth: 0 }}>{r[k] || null}</View>)}
        </View>
      ))}
    </View>
  );
}

// ---- glyphs (no icon font) ----
export function FolderGlyph({ color = '#45a3ff', size = 20 }) {
  const k = size / 20;
  return (
    <View style={{ width: 20 * k, height: 16 * k, justifyContent: 'flex-end', direction: 'ltr' }}>
      <View style={{ position: 'absolute', top: 0, left: 0, width: 9 * k, height: 6 * k, borderRadius: 2 * k, backgroundColor: color }} />
      <View style={{ height: 13 * k, borderRadius: 2.5 * k, backgroundColor: color }} />
    </View>
  );
}
// a page with three lines of text: a bare outline read as an empty check box, one that never checked (GitHub #231)
export function FileGlyph({ color }) {
  const line = (w) => <View style={{ width: w, height: 1.5, borderRadius: 1, backgroundColor: color }} />;
  return (
    <View style={{ width: 12, height: 15, marginHorizontal: 2, borderRadius: 2.5, border: `1.5px solid ${color}`, paddingHorizontal: 1.5, justifyContent: 'center', gap: 1.5 }}>
      {line(6)}{line(6)}{line(4)}
    </View>
  );
}
export function DriveGlyph({ on = true }) {
  return (
    <View style={{ width: 26, height: 17, borderRadius: 3.5, backgroundColor: '#8e8e96', justifyContent: 'flex-end', direction: 'ltr' }}>
      <View style={{ position: 'absolute', left: 4, bottom: 4, width: 10, height: 2, borderRadius: 1, backgroundColor: 'rgba(0,0,0,0.45)' }} />
      <View style={{ position: 'absolute', right: 4, bottom: 3.5, width: 4, height: 4, borderRadius: 2, backgroundColor: on ? '#30d158' : 'rgba(0,0,0,0.35)' }} />
    </View>
  );
}
// Filled shapes in a 24-unit box, drawn once for each size and colour
const SHAPES = {
  home: [[[12, 2.6], [22.4, 12], [19.4, 12], [19.4, 21.2], [14.4, 21.2], [14.4, 15], [9.6, 15], [9.6, 21.2], [4.6, 21.2], [4.6, 12], [1.6, 12]]],
  code: [[[8.2, 5], [10, 6.9], [4.9, 12], [10, 17.1], [8.2, 19], [1.2, 12]], [[15.8, 5], [22.8, 12], [15.8, 19], [14, 17.1], [19.1, 12], [14, 6.9]]],
  hills: [[[2, 19], [8.5, 10.5], [13, 15.6], [15.6, 12.8], [22, 19]]],
};
const drawn = new Map();
function pixels(shape, size, color) {
  const key = `${shape}|${size}|${color}`;
  if (drawn.has(key)) return drawn.get(key);
  const n = Math.round(size * 2), u = 24 / n, data = new Uint8Array(n * n * 4), rgb = [1, 3, 5].map((i) => parseInt(color.slice(i, i + 2), 16));
  const inside = (p, x, y) => { let r = false; for (let i = 0, j = p.length - 1; i < p.length; j = i++) { const [ax, ay] = p[i], [bx, by] = p[j]; if ((ay > y) !== (by > y) && x < ((bx - ax) * (y - ay)) / (by - ay) + ax) r = !r; } return r; };
  for (let y = 0; y < n; y++) for (let x = 0; x < n; x++) {
    let c = 0;
    for (let k = 0; k < 9; k++) if (SHAPES[shape].some((p) => inside(p, (x + (k % 3) / 3 + 1 / 6) * u, (y + Math.floor(k / 3) / 3 + 1 / 6) * u))) c++;
    data.set([...rgb, Math.round((c * 255) / 9)], (y * n + x) * 4);
  }
  const v = { width: n, height: n, data };
  drawn.set(key, v);
  return v;
}
const hexOf = (c, dflt) => (/^#[0-9a-f]{6}$/i.test(c || '') ? c : dflt);
export function JobGlyph({ icon, size = 18 }) {
  const th = useTheme();
  const box = { width: size, height: size, flexShrink: 0 };
  if (icon === 'home') return <Image pixels={pixels('home', size, hexOf(th.accent, '#0a84ff'))} style={box} />;
  if (icon === 'code') return <Image pixels={pixels('code', size, th.mode === 'dark' ? '#4cc4f0' : '#0b7fae')} style={box} />;
  if (icon === 'pictures') {
    return (
      <View style={{ ...box, justifyContent: 'center', direction: 'ltr' }}>
        <View style={{ height: size * 0.84, borderRadius: size * 0.16, backgroundColor: '#ff9f0a' }} />
        <View style={{ position: 'absolute', right: size * 0.2, top: size * 0.24, width: size * 0.16, height: size * 0.16, borderRadius: size * 0.08, backgroundColor: '#fff' }} />
        <Image pixels={pixels('hills', size, '#ffffff')} style={{ position: 'absolute', left: 0, top: size * -0.02, width: size, height: size }} />
      </View>
    );
  }
  return <View style={{ ...box, alignItems: 'center', justifyContent: 'center' }}><FolderGlyph size={size} /></View>;
}

// ---- measures ----
// Width of a box after layout (re-measured on every render).
export function useWidth(ref, initial) {
  const [w, setW] = useState(initial);
  useEffect(() => {
    const id = setTimeout(() => {
      if (!ref.current) return;
      const lw = Math.round(lord.getLayout(ref.current.id)[2]);
      if (lw > 0 && Math.abs(lw - w) > 2) setW(lw);
    }, 20);
    return () => clearTimeout(id);
  });
  return w;
}

// The disks that are there: [{ path, name, free, total, fs, homeDisk, inside }] without the home, the system or a cloud
// account (lord-server refuses those as a destination: #208), and what lord.disks says of each. home: the home folder
// mark: what lord-server says of the disks, which changes when one that the system connects comes or goes
export function useVolumes(isCloud, mark = '') {
  const read = () => { try { return fs.volumes(); } catch (e) { return []; } };
  const [vols, setVols] = useState(read);
  const home = useMemo(() => { try { return fs.home(); } catch (e) { return ''; } }, []);
  useEffect(() => { const id = setInterval(() => setVols((old) => { const n = read(); return JSON.stringify(n) === JSON.stringify(old) ? old : n; }), 5000); return () => clearInterval(id); }, []);
  // a disk plugged in or out: each destination is looked at again
  const mounted = vols.map((v) => v.path).join('\n');
  useEffect(() => { backup.status(); }, [mounted]);
  const list = useMemo(() => {
    let all = [], mounts = [];
    try { all = disks.list(); mounts = lord.fs.mounts?.() || []; } catch (e) { /* not told */ }
    const parts = (d) => (d.partitions?.length ? d.partitions : [d]);
    // the ones that the system connects by itself (/etc/fstab: /mnt, /srv), which lord.fs doesn't list. What can be done with a folder of them, lord-server says
    const own = all.filter((d) => !d.system || parts(d).length > 1).flatMap((d) => parts(d).map((p) => ({ d, p }))).filter(({ p }) => /^\/((mnt|srv|data)(\/|$)|media\/[^/]+$)/.test(p.mountpoint || '') && !vols.some((v) => v.path === p.mountpoint))
      .map(({ d, p }) => ({ path: p.mountpoint, name: p.label || baseName(p.mountpoint), fs: p.fstype || '', total: p.fssize || 0, free: p.avail || 0, fixed: true, homeDisk: !!d.system, external: false }));
    return [...vols.filter((v) => v.path !== home && v.path !== '/' && !isCloud(v, home)).map((v) => {
      const d = all.find((x) => parts(x).some((p) => p.mountpoint === v.path));
      return { ...v, homeDisk: onHomeDisk(all, v.path, home, mounts), external: d ? !!d.removable && !d.system : null };
    }), ...own];
  }, [vols, mark]);
  return { vols: list, home };
}

// ---- the sheets ----
// title, sub: at the top; children scroll; problem: what is wrong, always in sight over the buttons; foot: the buttons, left: what goes at the other end. width: what it wants.
// pinned: what has to be seen whole at any size, over what scrolls (the recovery key: with half of it hidden, half of it would be written down)
export function Sheet({ title, sub, subWraps, pinned, width = 860, area, onCancel, covered, problem, left, foot, children }) {
  const th = useTheme();
  const focused = useAppFocused();
  const body = useRef(null), pin = useRef(null), panel = useRef(null), esc = useRef(null);
  const [h, setH] = useState(420);
  const [more, setMore] = useState(false);          // there is more under what is seen: said with an arrow, for the scroll bar may be hidden
  const roll = useRef(null);
  const under = () => { const v = roll.current; if (!v?.outer.current || !v.inner.current) return; const left = lord.getLayout(v.inner.current.id)[3] - lord.getLayout(v.outer.current.id)[3] - v.offset(); setMore(left > 12); };
  esc.current = focused && !covered ? onCancel : null;
  useEffect(() => addListener('keydown', (e) => { if (e.key === 'Escape' && esc.current && !hasTextFocus()) { e.preventDefault?.(); esc.current(); } }), []);
  // as high as what it holds, while it fits
  useEffect(() => {
    // (more than once: the first look can come before what is new was laid out, and nothing else would make it look again)
    const look = () => { if (!body.current) return; const n = Math.ceil(lord.getLayout(body.current.id)[3]) + (pin.current ? Math.ceil(lord.getLayout(pin.current.id)[3]) : 0); if (n > 0 && Math.abs(n - h) > 1) setH(n); under(); };
    const ids = [16, 60, 200, 600, 1500].map((ms) => setTimeout(look, ms));
    return () => ids.forEach(clearTimeout);
  });
  const chrome = 62 + (sub ? 20 * (subWraps ? Math.max(1, Math.ceil(sub.length / ((Math.min(width, area.w) - 48) / 6.6))) : 1) : 0) + 64 + (problem ? 24 + 18 * Math.max(String(problem).split('\n').length, Math.ceil(String(problem).length / Math.max(30, Math.min(width, area.w) / 8))) : 0);
  const small = area.w < 560, low = area.h < 400;      // (low: the key and the buttons have to fit in the smallest window)
  return (
    <View modal onClick={(e) => e.stopPropagation?.()} style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, zIndex: 60, backgroundColor: 'rgba(0,0,0,0.45)', alignItems: 'center', justifyContent: 'center' }}>
      <View ref={panel} style={{ width: Math.min(width, area.w - (small ? 16 : 40)), height: Math.min(h + chrome, area.h - (small ? 16 : 32)), borderRadius: 12, overflow: 'hidden', backgroundColor: th.windowBg, border: `1px solid ${th.separator}`, boxShadow: '0 16px 48px rgba(0,0,0,0.5)' }}>
        <View style={{ flexShrink: 0, paddingHorizontal: 24, paddingTop: low ? 12 : 20, paddingBottom: low ? 8 : 12, gap: 3 }}>
          <Label size={18} weight={600} one>{title}</Label>
          {sub ? <Label dim size={13} one={!subWraps}>{sub}</Label> : null}
        </View>
        {pinned ? <View ref={pin} style={{ flexShrink: 0, paddingHorizontal: 24, paddingTop: low ? 0 : 4, paddingBottom: low ? 8 : 12, gap: low ? 6 : 10 }}>{pinned}</View> : null}
        <ScrollView scrollRef={roll} onScroll={under} style={{ flex: 1, minHeight: 0 }}>
          <View ref={body} style={{ paddingHorizontal: 24, paddingTop: 4, paddingBottom: 14, gap: 16 }}>{children}</View>
        </ScrollView>
        {problem ? <View style={{ paddingHorizontal: 24, paddingVertical: 10, borderTopWidth: 1, borderTopColor: th.separator }}><Problem>{problem}</Problem></View> : null}
        <Row style={{ height: low ? 50 : 64, flexShrink: 0, paddingHorizontal: 24, gap: spacing.s, borderTopWidth: 1, borderTopColor: th.separator }}>
          {left || null}
          <View style={{ flex: 1, minWidth: 0, alignItems: 'center' }}>
            {/* (beside the buttons, where it covers nothing) */}
            {more ? (
              <View onClick={() => roll.current?.scrollTo(roll.current.offset() + lord.getLayout(roll.current.outer.current.id)[3] * 0.8)} title={tr('backup.sheet.more')}
                style={{ height: 26, paddingHorizontal: small ? 9 : 12, borderRadius: 13, justifyContent: 'center', backgroundColor: th.mode === 'dark' ? '#4b4b55' : '#ffffff', border: `1px solid ${th.separator}`, cursor: 'pointer' }}>
                <Label size={12} weight={600} one>{small ? '↓' : `↓ ${tr('backup.sheet.more')}`}</Label>
              </View>
            ) : null}
          </View>
          {foot}
        </Row>
      </View>
    </View>
  );
}
// a wide sheet: two columns while the window has the room, else one, narrower
export const twoColumns = (area) => area.w >= 1040;
export const BigButton = ({ style, ...p }) => <Button {...p} style={{ height: 32, ...style }} />;
export const Working = ({ children }) => <Row style={{ gap: 8 }}><Spinner size={14} /><Label dim size={12}>{children}</Label></Row>;

// ---- saving ----
// const s = useSave(st, find)
//   s.save(change, { job, asked, onMade, onDone })   change(cfg) → the settings to send, over the ones there are now.
//       find(cfg): what is being edited, now: when somebody else changed it since the sheet opened (the command, another
//       window) nothing is sent, and it is said. asked: the new places [{ path, source }], which
//       lord-server looks at without holding the desktop: onDone(job, cfg) comes when all of them were taken, and
//       otherwise s.error says why each one wasn't, with the sheet still open. job: its id ('' for a new one)
//       onMade({ job, dest, newJob }): at once, when lord-server took the settings: what is new in them (model.js madeBy)
//   s.busy     waiting for that answer
//   s.job      the job that was saved ('' none yet)
export function useSave(st, find = null) {
  const [error, setError] = useState('');
  const [wait, setWait] = useState(null);
  const [job, setJob] = useState('');
  const done = useRef(null);
  const opened = useRef(undefined);
  if (find && opened.current === undefined) opened.current = find(backup.config({ jobs: true })) ?? null;
  const end = (id, cfg) => { const fn = done.current; done.current = null; setWait(null); fn?.(id, cfg); };
  const check = (w, status) => {
    const r = choicesOf(status, w.job, w.asked);
    if (r === 'wait') { setWait({ ...w, seen: status }); return; }
    if (!r.errors.length) { end(w.job, backup.config({ jobs: true })); return; }
    done.current = null;
    setWait(null);
    if (find) opened.current = find(backup.config({ jobs: true })) ?? null;       // refused: it is what it was, not what was sent
    setError(r.errors.map((e) => tr('backup.refused', { name: apart(e.source && !e.path.startsWith('/') ? relName(e.path) : baseName(e.path) || e.path), error: errText(e.error) })).join('\n'));
  };
  const save = (change, { job: id = '', asked = [], onMade, onDone } = {}) => {
    setError('');
    try {
      const cfg = backup.config({ jobs: true });
      if (!cfg) throw new Error('backup.notRunning');
      if (find && !sameItem(find(cfg), opened.current)) { opened.current = find(cfg) ?? null; throw new Error('backup.changedMeanwhile'); }
      backup.configure(change(cfg));
      const now = backup.config({ jobs: true });
      const made = madeBy(cfg, now, id), mine = id || made.job;
      onMade?.(made);
      if (find) opened.current = find(now) ?? null;
      setJob(mine);
      done.current = onDone;
      // the answer that is there already is the one before, unless it says that it is being looked at
      if (asked.length) check({ job: mine, asked }, backup.status()); else end(mine, now);
      return true;
    } catch (e) { setError(thrown(e)); return false; }
  };
  useEffect(() => { if (wait && st !== wait.seen) check(wait, st); }, [st]);
  return { save, busy: !!wait, error, setError, job };
}

export { formatBytes, formatNumber };
