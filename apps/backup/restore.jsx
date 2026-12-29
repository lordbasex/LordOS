// restore.jsx — Backups' second page: of which job, from which of its destinations, which day and which files. Every call says
// which destination it is about (`at`), and what a restore answered is shown only where it was asked for.
import {
  View, Text, ScrollView, Button, Toggle, Segmented, Dropdown, MenuButton, SidebarItem, SidebarToggle, SidebarOverlay, useSidebar, EmptyState, Hairline, useTheme,
  backup, wm, t as tr, formatNumber, formatBytes, direction, clickSelect, NO_SELECTION, typeScale, spacing, LockGlyph,
} from '@lordos/sdk';
import { useEffect, useMemo, useRef, useState } from 'react';
import { statusOf, restoreTarget, baseName, wrongIn, needsSetup, asksPlain, foundAt, placeOfRel, MAX_RESTORE } from './model.js';
import * as K from './keysmodel.js';
import { Row, Label, Caption, Note, Problem, RED, FolderGlyph, FileGlyph, when, whenFull, cap, apart, errText, thrown, count, jobName, destName, destTitle, LinkButton } from './parts.jsx';

const join = (rel, n) => (rel ? `${rel}/${n}` : n);
const clip = { whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' };

// a few short choices side by side, or a list when they don't fit
function Choose({ label, value, options, onChange, room }) {
  const len = options.reduce((n, [, l]) => n + String(l).length * 7.5 + 28, 0);
  return (
    <Row style={{ gap: 10, minWidth: 0 }}>
      <Label dim>{label}</Label>
      {options.length > 1 && len < room ? <Segmented appearance="neutral" value={value} onChange={onChange} options={options} />
        : options.length > 1 ? <Dropdown value={value} width={Math.max(150, Math.min(260, room))} options={options} onChange={onChange} />
          : <Label weight={600} one>{options[0]?.[1] || ''}</Label>}
    </Row>
  );
}

export function Restore({ st, cfg, vols, home, width, job, onChoose, onSheet, onAsk, onPick, onBeside, icon }) {
  const [from, setFrom] = useState({});                        // job → the destination last looked at
  const saved = (job?.dests || []).filter((c) => !c.pending);
  const there = saved.find((c) => { const d = statusOf(st, job.id, c.id); return d?.available && d.count > 0; });
  const dest = saved.find((c) => c.id === from[job.id]) || there || saved[0] || null;
  // the one shown stays the one shown: a disk that is connected later doesn't take its place under the person's hands
  useEffect(() => { if (there && dest && !from[job.id]) setFrom((f) => ({ ...f, [job.id]: dest.id })); }, [job?.id, dest?.id, !!there]);
  const rescue = backup.keys.available() ? <LinkButton label={tr('backup.keys.rescue.button')} onClick={() => onSheet({ kind: 'rescue' })} /> : null;
  if (!job) return <EmptyState icon={icon} title={tr('backup.noJobs.title')} hint={tr('backup.noJobs.body')} action={rescue} />;
  const small = width < 760;
  const label = (c) => { const n = statusOf(st, job.id, c.id)?.count; return tr('backup.restore.dest', { name: apart(destTitle(job, c, vols, home)), what: n > 0 ? tr('backup.count', { count: n }) : tr('backup.restore.none') }); };
  const picks = [
    <Choose key="j" label={tr('backup.restore.job')} value={job.id} onChange={onChoose} room={small ? width - 140 : width * 0.4} options={cfg.jobs.map((j) => [j.id, jobName(j)])} />,
    dest ? <Choose key="d" label={tr('backup.restore.from')} value={dest.id} onChange={(id) => setFrom((f) => ({ ...f, [job.id]: id }))} room={small ? width - 140 : width * 0.44} options={saved.map((c) => [c.id, label(c)])} /> : null,
  ];
  return (
    <View style={{ flex: 1 }}>
      <View style={{ paddingHorizontal: small ? 14 : 22, paddingVertical: 10, gap: small ? 8 : 26, flexDirection: small ? 'column' : 'row' }}>{picks}<View style={{ flex: 1 }} />{small ? null : rescue}<Hairline edge="bottom" /></View>
      {dest ? <Files key={`${job.id}|${dest.id}|${dest.folder || ''}`} st={st} job={job} c={dest} vols={vols} home={home} onSheet={onSheet} onAsk={onAsk} onPick={onPick} onBeside={onBeside} icon={icon} />
        : <EmptyState icon={icon} title={tr('backup.emptyTitle')} hint={tr('backup.risk.none')} />}
    </View>
  );
}

function Files({ st, job, c, vols, home, onSheet, onAsk, onPick, onBeside, icon }) {
  const th = useTheme();
  const at = useMemo(() => ({ job: job.id, dest: c.id }), [job.id, c.id]);
  const d = statusOf(st, job.id, c.id);
  const read = () => { try { return backup.list(at) || []; } catch (e) { return []; } };
  const [snaps, setSnaps] = useState(read);
  const [sel, setSel] = useState(null);
  const [rel, setRel] = useState('');
  const [items, setItems] = useState([]);
  const [places, setPlaces] = useState([]);                   // the backup's folders of other disks: { n, name, path, state, copied, away }
  // the top of a backup that has both: the home folder, or those (below a whole home nobody would find them)
  const [part, setPart] = useState('home');
  // the rows picked, as in Files: a click picks one, Shift a range from the last one, Ctrl (or ⌘) adds or takes out (#231)
  const [pick, setPick] = useState(NO_SELECTION);
  const [replace, setReplace] = useState(false);
  const [err, setErr] = useState('');
  const reads = st?.reads;
  useEffect(() => { setSnaps(read()); }, [d?.last?.when, d?.state, d?.count, reads]);
  const list = useMemo(() => [...snaps].reverse(), [snaps]);
  useEffect(() => { if (!sel && list.length) setSel(list[0].id); if (sel && !snaps.find((s) => s.id === sel)) setSel(list[0]?.id || null); }, [list]);
  // the folder shown: lord-server reads it from the disk without holding the desktop (null until then; st.reads says when)
  const [slow, setSlow] = useState(false);     // it takes a while: said, instead of an empty folder
  const got = useRef(null);
  useEffect(() => {
    setPick(NO_SELECTION); setItems([]); setErr(''); setSlow(false);
    got.current = null;
    if (!sel) return undefined;
    const id = setTimeout(() => { if (got.current === null) setSlow(true); }, 250);
    return () => clearTimeout(id);
  }, [sel, rel]);
  useEffect(() => {
    if (!sel || got.current === `${sel}|${rel}`) return;
    let l = [], bad = '';
    try { l = backup.ls(sel, rel, at); } catch (e) { bad = thrown(e); }
    if (l === null) return;
    got.current = `${sel}|${rel}`;
    setItems(l); setErr(bad); setSlow(false);
    if (!rel) setPlaces(l.filter((x) => x.place).map((x) => x.place));
  }, [sel, rel, reads]);
  // one restore at a time in all of Backups; another destination's copy steps aside for it (docs/BACKUP-JOBS.md 16.4)
  const set = K.setOf(st, c, d), shut = !!set && !K.isOpen(set);
  const locked = shut || (!!(d?.locked || d?.unreadable) && !needsSetup(c, d));
  const busy = !d || d.available === false || ['running', 'paused', 'restoring', 'deleting', 'unlocking'].includes(d.state) || (st?.now || []).some((n) => n.kind !== 'backup');
  const lastRestored = useRef('');               // what was asked for: Recover looks in the same (after opening the window again, in everything)
  const restore = (r, recover = false, into = '') => {
    if (r == null) return;
    // what was on a disk that isn't there now goes back to a folder that the person chooses, or not at all
    const gone = into ? null : [].concat(r).map((x) => places.find((p) => p.n === placeOfRel(x)?.n)).find((p) => p?.away);
    if (gone) {
      const name = apart(gone.name);
      onAsk({ safe: true, title: tr('backup.restore.awayTitle', { name }), detail: tr('backup.restore.awayBody'), ok: tr('backup.restore.awayOk'),
        run: () => onPick({ title: tr('backup.restore.pickInto', { name }), start: home, onPick: ([to]) => restore(r, false, to) }) });
      return;
    }
    setErr('');
    lastRestored.current = r;
    try { backup.restore(sel, r, { ...(recover ? { recover: true } : { replace }), ...(into ? { into } : null), ...at }); } catch (e) { setErr(thrown(e)); }
  };
  const picked = pick.selected;
  const target = restoreTarget(rel, picked);
  const inPlace = placeOfRel(rel), top = inPlace ? places.find((p) => p.n === inPlace.n) : null;
  const crumbs = rel ? rel.split('/') : [];
  const label = (it) => (it.place ? it.place.name : it.name);
  const rr = st?.restore && st.restore.job === job.id && st.restore.dest === c.id && st.restore.id === sel ? st.restore : null;
  const box = useRef(null);
  const [room, setRoom] = useState(760);
  useEffect(() => { const id = setTimeout(() => { if (!box.current) return; const w = Math.round(lord.getLayout(box.current.id)[2]); if (w > 0 && Math.abs(w - room) > 2) setRoom(w); }, 20); return () => clearTimeout(id); });
  const narrow = room < 700, tight = room < 860;      // tight: Restore Everything and Delete go to a menu, so the option's words are whole
  // a small window: the list of backups hides behind a button and opens over the files
  const side = useSidebar(640, 'backup');
  const see = foundAt(st, c.id).length && !c.pending ? <Button small final={false} label={tr('backup.found.see')} onClick={() => onSheet({ kind: 'found', job: job.id, dest: c.id })} /> : null;
  if (!list.length) {
    // "No backups" only when the disk is there and has said so
    const gone = d?.checking ? 'backup.checking' : d && d.available === false ? 'backup.destMissing' : '';
    if (!gone && see) return <EmptyState icon={icon} title={tr('backup.found.title', { name: apart(destName(c.path, vols, home)) })} hint={tr('backup.found.note')} action={see} />;
    return <EmptyState icon={icon} title={tr(gone || 'backup.emptyTitle')} hint={gone ? '' : tr('backup.restore.empty')} />;
  }
  const whenSel = when(snaps.find((s) => s.id === sel)?.time);
  const both = !rel && !shut && items.some((it) => it.place) && items.some((it) => !it.place), away = both && part === 'outside';
  const rows = both ? items.filter((it) => !!it.place === away) : items;
  const show = (p, r = '') => { setPart(p); setRel(r); setPick(NO_SELECTION); };
  const keys = rows.map((it) => it.name);
  const full = c.include ? job.dests.find((x) => !x.include && !x.pending) : null;
  const restoreLabel = picked.length > 1 ? tr('backup.restoreSelected', { count: Math.min(picked.length, MAX_RESTORE) })
    : picked.length ? tr('backup.restoreItem', { name: apart(label(items.find((x) => x.name === picked[0]) || { name: picked[0] })) }) : rel ? tr('backup.restoreFolder') : tr('backup.restorePick');
  // each is asked; only the answer is final
  const askAll = () => onAsk({ safe: true, title: tr('backup.restoreAllTitle'), ok: tr('backup.restoreAll'), run: () => restore(''),
    detail: `${tr(replace ? 'backup.restoreAllReplace' : 'backup.restoreAllKeep', { when: whenSel })}${c.include ? ` ${tr('backup.restore.partial', { name: apart(destName(c.path, vols, home)) })}` : ''}` });
  const askDelete = () => onAsk({ title: tr('backup.deleteTitle'), ok: tr('backup.delete'), detail: tr('backup.deleteBody', { when: whenSel }), run: () => backup.remove(sel, at) });
  const askRecover = () => onAsk({ safe: true, title: tr('backup.recoverTitle'), ok: tr('backup.recoverOk'), detail: tr('backup.recoverBody'), run: () => restore(lastRestored.current, true) });
  const keeps = !!c.restoreOnly || (!!set && !set.mine);        // nothing of it can be deleted from here
  const no = busy || locked;
  const sidebar = (
    <View style={{ width: 230, ...(side.narrow ? { flex: 1 } : null), backgroundColor: th.sidebarBg }}>
      <ScrollView style={{ flex: 1 }}>
        <View style={{ paddingHorizontal: 10, paddingVertical: 10, gap: 2 }}>
          {list.map((s) => <SidebarItem key={s.id} label={cap(when(s.time))} selected={sel === s.id} onClick={() => { setSel(s.id); show('home'); if (side.narrow) side.close(); }} />)}
        </View>
      </ScrollView>
      <Hairline edge="end" />
    </View>
  );
  const line = `1px solid ${th.separator}`;
  return (
    <View style={{ flex: 1, flexDirection: 'row' }}>
      {side.narrow ? null : sidebar}
      <View ref={box} style={{ flex: 1, minWidth: 0 }}>
        <View style={{ flex: 1, minHeight: 0, paddingHorizontal: narrow ? 14 : 22, paddingTop: 12, gap: 10 }}>
          <Row style={{ gap: 8, minHeight: 28 }}>
            {side.narrow ? <SidebarToggle shown={side.shown} onClick={side.toggle} /> : null}
            <Row style={{ flex: 1, minWidth: 0, gap: 5, overflow: 'hidden' }}>
              {both ? <Segmented appearance="neutral" value={part} onChange={(v) => show(v)} options={[['home', tr('backup.home')], ['outside', `${tr('backup.restore.outside')} (${formatNumber(items.filter((it) => it.place).length, 0)})`]]} />
                : <View onClick={() => show(top ? 'outside' : 'home')}><Text style={{ fontSize: 13, fontWeight: 600, color: rel ? th.accent : th.text, whiteSpace: 'nowrap' }}>{tr(top ? 'backup.restore.outside' : 'backup.home')}</Text></View>}
              {crumbs.map((n, i) => (top && i === 0 ? null :
                <Row key={i} style={{ gap: 5 }}>
                  <Text style={{ fontSize: 13, color: th.textDim }}>{direction() === 'rtl' ? '‹' : '›'}</Text>
                  <View onClick={() => setRel(crumbs.slice(0, i + 1).join('/'))}><Text style={{ fontSize: 13, color: i === crumbs.length - 1 ? th.text : th.accent, whiteSpace: 'nowrap' }}>{top && i === 1 ? apart(top.name) : n}</Text></View>
                </Row>
              ))}
            </Row>
            {set ? null : <Button small final={false} label={tr('backup.openFiles')} onClick={() => { let p = null; try { p = backup.path(sel, at); } catch (e) { setErr(thrown(e)); } if (p) wm.open('files', { new: true, args: { path: rel ? `${p}/${rel}` : p } }); }} />}
            {(set ? !shut : d?.encrypted && !d.locked) ? <Button small final label={tr('backup.protect.lock')} onClick={() => { try { if (set) backup.keys.lock(); else backup.lock(at); } catch (e) { setErr(thrown(e)); } }} /> : null}
          </Row>
          {d?.checking || d?.available === false ? <Note tone={d.checking ? 'busy' : 'warn'}>{tr(d.checking ? 'backup.checking' : 'backup.destMissing')}</Note> : null}
          {d?.unreadable ? <Note tone="bad">{errText('backup.encUnreadable')}</Note>
            : asksPlain(c, d) ? <Note tone="warn" action={<Button small final={false} label={tr('backup.change')} onClick={() => onSheet({ kind: 'protect', job: job.id, dest: c.id })} />}>{tr('backup.protect.at.plainAsked')}</Note>
            : c.restoreOnly ? <Note tone="busy" action={<Button small final={false} label={tr('backup.keys.rescue.more')} onClick={() => onBeside(job, c)} />}>{tr('backup.keys.rescue.only')}</Note>
            : set && !set.mine ? <Note tone="busy">{tr('backup.keys.rescue.notJoined')}</Note>
            : shut ? null
            : locked ? <Note tone="warn" action={<Button small final={false} label={tr('backup.card.unlock')} onClick={() => onSheet({ kind: 'protect', job: job.id, dest: c.id })} />}>{tr('backup.restore.locked')}</Note> : null}
          {c.include ? <Note>{full ? tr('backup.restore.some', { name: apart(destName(c.path, vols, home)), other: apart(destName(full.path, vols, home)) }) : tr('backup.restore.partial', { name: apart(destName(c.path, vols, home)) })}</Note> : null}
          <View style={{ flex: 1, minHeight: 0, borderRadius: th.groupRadius, overflow: 'hidden', border: line, marginBottom: 12 }}>
            <ScrollView resetKey={`${sel}|${rel}`} style={{ flex: 1 }}>
              <View>
                {(shut ? [] : rows).map((it, i) => {
                  const on = picked.includes(it.name), dimFg = on ? 'rgba(255,255,255,0.85)' : th.textDim;
                  const first = it.place && !both && !rows[i - 1]?.place;
                  return [first ? <View key="places" style={{ paddingHorizontal: 14, paddingTop: 12, paddingBottom: 6 }}><Caption>{tr('backup.restore.outside')}</Caption></View> : null,
                    <View key={it.name} onClick={(e) => setPick(clickSelect(pick, keys, it.name, { shift: !!e?.shift, toggle: !!(e?.ctrl || e?.meta), multiple: true }))}
                      onDoubleClick={() => it.dir && setRel(join(rel, it.name))}
                      style={{ flexDirection: 'row', alignItems: 'center', gap: 12, ...(it.place?.state === 'kept' ? { minHeight: 72, paddingVertical: 9 } : { height: it.place ? 54 : 38 }), paddingHorizontal: 14, backgroundColor: on ? th.accent : 'transparent', borderBottomWidth: 1, borderBottomColor: th.separator }}>
                      <View style={{ width: 20, alignItems: 'center' }}>
                        {it.dir ? <FolderGlyph size={18} color={on ? '#ffffff' : undefined} /> : it.link ? <Text style={{ fontSize: 13, color: dimFg }}>↪</Text> : <FileGlyph color={dimFg} />}
                      </View>
                      {it.place ? (
                        <View style={{ flex: 1, minWidth: 0, gap: 2 }}>
                          <Text style={{ fontSize: 13, color: on ? '#fff' : th.text, textAlign: 'start', ...clip }}>{apart(it.place.name)}</Text>
                          <Text style={{ fontSize: 12, color: dimFg, textAlign: 'start', ...clip }}>{tr('backup.restore.placeOf', { path: apart(it.place.path) })}</Text>
                          {/* the date that it is really of is never cut */}
                          {it.place.state === 'kept' ? <Text style={{ fontSize: 12, color: dimFg, textAlign: 'start' }}>{tr('backup.restore.placeKept', { when: whenFull(it.place.copied) })}</Text> : null}
                        </View>
                      ) : <Text style={{ flex: 1, minWidth: 0, fontSize: 13, color: on ? '#fff' : th.text, textAlign: 'start', ...clip }}>{it.name}</Text>}
                      <Text style={{ width: 80, fontSize: 12, color: dimFg, whiteSpace: 'nowrap', textAlign: 'end' }}>{it.dir ? '' : formatBytes(it.size)}</Text>
                      {!narrow ? <Text style={{ width: 150, fontSize: 12, color: dimFg, whiteSpace: 'nowrap', textAlign: 'end' }}>{when(it.mtime)}</Text> : null}
                    </View>];
                })}
                {shut ? <EmptyState icon={<LockGlyph size={44} color={th.textDim} />} title={tr('backup.keys.restore.shutTitle')} hint={tr('backup.keys.restore.shut')} action={<Button primary final={false} label={tr('backup.keys.do.openIt')} onClick={() => onSheet({ kind: 'keys', ask: { what: 'open', set: set.id, job: job.id, dest: c.id } })} />} /> : !items.length ? <EmptyState title={null} hint={err || (got.current !== null ? tr('backup.emptyFolder') : slow ? tr('backup.checking') : '')} /> : null}
              </View>
            </ScrollView>
          </View>
        </View>
        <View style={{ paddingHorizontal: narrow ? 14 : 22, paddingVertical: 12, gap: spacing.s }}>
          <Hairline edge="top" />
          {wrongIn(d?.check, sel).map((l) => <Problem key={l.key}>{tr(l.key, { count: formatNumber(l.count, 0) })}</Problem>)}
          <Results rr={rr} busy={no} onRecover={askRecover} />
          {err && items.length ? <Problem>{err}</Problem> : null}
          {d?.encrypted && !set ? <Label dim size={typeScale.caption}>{tr('backup.linksNever')}</Label> : null}
          <Row style={{ gap: spacing.s }}>
            <Toggle small final={false} on={replace} onChange={setReplace} />
            <Label size={13} one style={{ flex: 1, minWidth: 0 }}>{tr('backup.replace')}</Label>
            {tight ? (
              <MenuButton title={tr('backup.more')} items={[{ label: tr('backup.restoreAll'), disabled: no, final: false, onClick: askAll }, '-',
                ...(keeps ? [] : [{ label: tr('backup.delete'), destructive: true, disabled: busy, final: false, onClick: askDelete }])]} />
            ) : [keeps ? null : <Button key="del" final={false} label={tr('backup.delete')} disabled={busy} onClick={askDelete} />, <Button key="all" final={false} label={tr('backup.restoreAll')} disabled={no} onClick={askAll} />]}
            <Button label={restoreLabel} primary final disabled={no || target == null} style={{ maxWidth: narrow ? 200 : 280, overflow: 'hidden' }} onClick={() => restore(target)} />
          </Row>
        </View>
      </View>
      {side.narrow && side.shown ? <SidebarOverlay width={230} onClose={side.close}>{sidebar}</SidebarOverlay> : null}
    </View>
  );
}

// how the restore asked for here is going, or went. rr: st.restore, or null when it is of another backup
function Results({ rr, busy, onRecover }) {
  if (!rr) return null;
  const done = tr('backup.restoredInfo', { count: rr.files, both: rr.keptBoth, replaced: rr.replaced });
  if (!rr.done) return <Label dim size={12} one>{rr.count > 1 ? tr('backup.restoringItem', { index: rr.index, count: rr.count, name: apart(baseName(rr.current)) }) : tr('backup.restoring')}</Label>;
  return [
    /* files that weren't protected in the encrypted backup: never put back by themselves; the person may have them apart */
    rr.emptyKey > 0 ? (
      <Row key="u" style={{ gap: spacing.s }}>
        <View style={{ flex: 1, minWidth: 0 }}>
          <Problem>{tr('backup.unprotected', { count: formatNumber(rr.emptyKey, 0) })}</Problem>
          <Label dim size={typeScale.caption} one>{(rr.unprotected || []).join(' · ')}</Label>
        </View>
        <Button small final={false} label={tr('backup.recover')} disabled={busy} onClick={onRecover} />
      </Row>
    ) : null,
    /* links of an encrypted backup are never made: the person has the list (docs/SYSTEM.md, "Encryption") */
    rr.links > 0 ? (
      <Row key="l" style={{ gap: spacing.s }}>
        <Label dim size={12} style={{ flex: 1, minWidth: 0 }}>{tr('backup.linksLeft', { count: formatNumber(rr.links, 0), file: baseName(rr.linksFile) })}</Label>
        {rr.linksFile ? <Button small final={false} label={tr('backup.notify.open')} onClick={() => wm.open('editor', { new: true, args: { path: rr.linksFile } })} /> : null}
      </Row>
    ) : null,
    rr.recover && rr.folder ? (
      <Row key="r" style={{ gap: spacing.s }}>
        <Label size={12} style={{ flex: 1, minWidth: 0 }}>{tr('backup.recovered', { count: formatNumber(rr.files, 0), folder: baseName(rr.folder) })}</Label>
        <Button small final={false} label={tr('backup.openFiles')} onClick={() => wm.open('files', { new: true, args: { path: rr.folder } })} />
      </Row>
    ) : <Label key="i" dim size={12}>{rr.ok || (rr.failed || []).length ? done : tr('backup.restoreFailed', { error: errText(rr.error) || count('backup.restoreErrors', rr.errors) })}</Label>,
    ...(rr.ok ? [] : (rr.failed || []).map((f, i) => <Label key={`f${i}`} size={12} one style={{ color: RED }}>{tr('backup.restoreItemFailed', { name: apart(baseName(f.rel)), error: errText(f.error) })}</Label>)),
    rr.failedCount > (rr.failed || []).length ? <Problem key="m">{tr('backup.restoreMoreFailed', { count: rr.failedCount - (rr.failed || []).length })}</Problem> : null,
  ];
}
