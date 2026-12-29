// tree.jsx — what a destination takes of its job: the sources as a tree with a mark on each (all, part or none; the marks
// themselves are model.js's), and how much it is. A folder is listed when it is opened, off the interface's thread, and the
// sizes are measured one at a time, each for 3 s at most: "more than 40 GB" when it wasn't enough.
import { View, Text, Checkbox, Disclosure, fs, useTheme, formatBytes, formatNumber, t as tr } from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import { markOf, setMark, diskPath, placeOfRel, relOf, isPlace } from './model.js';
import { Row, Label, Box, JobGlyph, FolderGlyph, FileGlyph, baseLabel, apart } from './parts.jsx';

const DU_MS = 3000;
const join = (dir, n) => (dir ? `${dir}/${n}` : n);
const NEVER = ['.cache', '.local/share/Trash', '.thumbnails'];       // backup.c default_excl, the ones somebody could mark
const inside = (rel, list) => list.some((x) => rel === x || rel.startsWith(`${x}/`));

// { rels → { size, complete } }, measured one by one in the order asked; want: the ones on the screen now
// sources: the job's, for what is on another disk
export function useSizes(home, want, sources) {
  const [sizes] = useState(() => new Map());
  const [, bump] = useState(0);
  const busy = useRef(false), live = useRef(true), list = useRef(want);
  list.current = want;
  const from = useRef(sources);
  from.current = sources;
  const next = () => {
    if (busy.current || !live.current) return;
    const rel = list.current.find((r) => !sizes.has(r));
    if (rel === undefined) return;
    busy.current = true;
    const end = (v) => { busy.current = false; sizes.set(rel, v); if (live.current) { bump((n) => n + 1); next(); } };
    fs.duAsync(diskPath(rel, from.current, home), DU_MS).then((r) => end({ size: r.size || 0, complete: r.complete !== false }), () => end({ size: 0, complete: true, failed: true }));
  };
  useEffect(next, [want.join('\n')]);
  useEffect(() => () => { live.current = false; }, []);
  return sizes;
}
export const sizeText = (s) => (!s || s.failed ? '' : s.complete ? formatBytes(s.size) : tr('backup.tree.more', { size: formatBytes(s.size) }));
export const totalText = (t) => (t.more ? tr('backup.tree.more', { size: formatBytes(t.size) }) : formatBytes(t.size));

export function Tree({ home, sources: given, exclude, marks, onMarks, sizes, onShown, onError }) {
  const th = useTheme();
  const sources = given.map(relOf), at = (rel) => diskPath(rel, given, home);
  const [open, setOpen] = useState(() => new Set(sources.length === 1 ? sources : []));
  const [kids, setKids] = useState(() => new Map());          // rel → [{ name, dir }] or 'bad'
  const [dirs, setDirs] = useState(() => new Map(given.map((s) => [relOf(s), !(isPlace(s) && s.file)])));
  useEffect(() => { for (const s of sources) if (s) fs.statAsync(at(s)).then((r) => setDirs((m) => new Map(m).set(s, !!r?.dir)), () => {}); }, []);
  const load = (rel) => {
    if (kids.has(rel)) return;
    setKids((m) => new Map(m).set(rel, null));
    fs.listAsync(at(rel)).then((l) => {
      const all = l.truncated ? 'big' : l.filter((e) => !e.link || !e.dir).map((e) => ({ name: e.name, dir: !!e.dir && !e.link }))
        .sort((a, b) => (a.dir === b.dir ? a.name.localeCompare(b.name) : a.dir ? -1 : 1));
      setKids((m) => new Map(m).set(rel, all));
    }, () => setKids((m) => new Map(m).set(rel, 'bad')));
  };
  useEffect(() => { for (const r of open) load(r); }, [open]);
  const off = (rel) => inside(rel, exclude) || (!placeOfRel(rel) && inside(rel, NEVER));
  const rows = [];
  const add = (rel, depth, dir) => {
    rows.push({ rel, depth, dir });
    if (!dir || !open.has(rel)) return;
    const l = kids.get(rel);
    if (!Array.isArray(l)) { rows.push({ rel: `${rel}/?`, depth: depth + 1, note: tr(l === 'big' ? 'backup.tree.big' : l === 'bad' ? 'backup.tree.bad' : 'backup.checking') }); return; }
    const shown = l.filter((e) => !e.name.startsWith('.') && !off(join(rel, e.name)));
    for (const e of shown) add(join(rel, e.name), depth + 1, e.dir);
    const hidden = l.filter((e) => e.name.startsWith('.') && !off(join(rel, e.name))).map((e) => join(rel, e.name));
    if (hidden.length) rows.push({ rel: `${rel}/.`, depth: depth + 1, hidden });
    if (!shown.length && !hidden.length) rows.push({ rel: `${rel}/0`, depth: depth + 1, note: tr('backup.emptyFolder') });
  };
  for (const s of sources) add(s, 0, dirs.get(s));
  const want = rows.filter((r) => !r.note && !r.hidden && (r.rel !== '' || marks.includes(''))).map((r) => r.rel).join('\n');
  useEffect(() => { onShown(want ? want.split('\n') : []); }, [want]);
  const names = (dir) => { const l = kids.get(dir); return Array.isArray(l) ? l.map((e) => e.name).filter((n) => !off(join(dir, n))) : null; };
  const mark = (rels, on) => {
    let m = marks;
    for (const r of rels) { m = setMark(m, r, on, names); if (!m) { onError(tr('backup.tree.open')); return; } }
    onError('');
    onMarks(m);
  };
  return (
    <Box>{rows.map((r) => {
      const pad = { minHeight: 36, paddingEnd: 14, paddingStart: 10 + r.depth * 22, gap: 9 };
      if (r.note) return <Row key={r.rel} style={{ ...pad, paddingStart: pad.paddingStart + 26 }}><Label dim size={12}>{r.note}</Label></Row>;
      const each = r.hidden || [r.rel], of = each.map((x) => markOf(marks, x));
      const state = of.every((x) => x === 'all') ? 'all' : of.every((x) => x === 'none') ? 'none' : 'part';
      const name = r.hidden ? tr('backup.tree.hidden', { count: formatNumber(r.hidden.length, 0) }) : baseLabel(r.rel, r.depth, given);
      return (
        <Row key={r.rel} style={pad}>
          <Disclosure state={r.dir ? (open.has(r.rel) ? 'open' : 'closed') : 'none'} onToggle={() => setOpen((o) => { const n = new Set(o); if (!n.delete(r.rel)) n.add(r.rel); return n; })} />
          <Checkbox checked={state === 'all'} mixed={state === 'part'} onChange={() => mark(each, state !== 'all')} />
          <View style={{ width: 20, alignItems: 'center' }}>{r.rel === '' ? <JobGlyph icon="home" /> : r.hidden || r.dir ? <FolderGlyph size={18} color={r.hidden ? '#8e8e93' : undefined} /> : <FileGlyph color={th.textDim} />}</View>
          <Label one weight={r.depth ? 400 : 600} style={{ flex: 1, minWidth: 0 }}>{apart(name)}</Label>
          <Text style={{ fontSize: 12, color: th.textDim, whiteSpace: 'nowrap' }}>{r.hidden ? '' : sizeText(sizes.get(r.rel))}</Text>
        </Row>
      );
    })}</Box>
  );
}
