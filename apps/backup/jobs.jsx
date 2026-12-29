// jobs.jsx — Backups' first page: the jobs at the side, each with a line for each of its destinations, and the chosen one:
// what is copied, where to and how it is protected (docs/BACKUP-JOBS.md section 2). What a destination says comes from
// model.js destView.
import { useEffect, useState } from 'react';
import { View, Text, ScrollView, Button, Dropdown, MenuButton, ProgressBar, LockGlyph, useTheme, backup, formatBytes, formatDate, formatNumber, t as tr } from '@lordos/sdk';
import { destView, isCopying, phaseOf, madeAt, onlyRestores, statusOf, jobRisk, openSafes, wrongFiles, needsSetup, asksPlain, foundAt, foundFirst, dropJob, takesNoMore, isPlace, relOf, placeName, placesLeft, placeTrouble, addPlace, putJob, jobOf, LIMITS } from './model.js';
import * as K from './keysmodel.js';
import { modeLine } from './keys.jsx';
import {
  Row, Label, Caption, Dot, Badge, Note, Box, Item, LinkButton, Columns, JobGlyph, FolderGlyph, FileGlyph, DriveGlyph, tint, when, lastWas, cap, apart, errText, thrown, count, listOf,
  whenFull, jobName, relName, onDisk, destName, destTitle, schedule, lineOf, nowSec,
} from './parts.jsx';

const idTime = (id) => {
  const m = /^(\d{4})-(\d\d)-(\d\d)-(\d\d)(\d\d)(\d\d)/.exec(id);
  return m ? new Date(+m[1], m[2] - 1, +m[3], +m[4], +m[5], +m[6]).getTime() / 1000 : 0;
};

// ---- the list ----
function JobCard({ job, st, vols, home, on, onClick }) {
  const th = useTheme();
  const risk = onlyRestores(job) ? null : jobRisk(job, st);
  return (
    <View onClick={onClick} focusable accessibilityRole="tab" accessibilityLabel={jobName(job)} accessibilityState={{ selected: on }}
      style={{ borderRadius: th.groupRadius, padding: 12, gap: 7, backgroundColor: on ? tint(th, 0.26) : th.mode === 'dark' ? 'rgba(255,255,255,0.045)' : 'rgba(0,0,0,0.035)', border: `1px solid ${on ? th.accent : 'transparent'}` }}>
      <Row style={{ gap: 9 }}><JobGlyph icon={job.icon} /><Label size={14} weight={600} one style={{ flex: 1, minWidth: 0 }}>{jobName(job)}</Label></Row>
      {job.dests.map((c) => {
        const d = statusOf(st, job.id, c.id), v = destView({ ...c, job }, d, st, nowSec());
        return <Row key={c.id} style={{ gap: 8 }}><Dot tone={v.tone} /><Label size={12} one={v.key !== 'stopped'} style={{ flex: 1, minWidth: 0 }}>{tr('backup.line.of', { name: apart(destTitle(job, c, vols, home)), what: lineOf(v, d) })}</Label></Row>;
      })}
      {risk === 'none' || risk === 'one' ? <Row style={{ gap: 8 }}><Dot tone="off" /><Label dim size={12} one style={{ flex: 1, minWidth: 0 }}>{tr(`backup.risk.${risk}Line`)}</Label></Row> : null}
    </View>
  );
}

// ---- a destination ----
function Field({ name, children, strong }) {
  return (
    <Row style={{ alignItems: 'flex-start', gap: 10 }}>
      <Label dim style={{ width: 96, flexShrink: 0 }}>{name}</Label>
      <View style={{ flex: 1, minWidth: 0, gap: 5 }}>{typeof children === 'string' ? <Label weight={strong ? 600 : 400}>{children}</Label> : children}</View>
    </Row>
  );
}

// What it is doing now, a line for each thing: how much is copied, or that it counts, cleans or waits for the disk. Once Stop was pressed, that,
// and why it isn't over yet: at once when the disk saves (nobody can cut that), or when it takes long to answer
const SLOW_MS = 1500;
function Now({ d, v }) {
  const phase = phaseOf(d), p = d.progress || {}, stopping = phase === 'stopping', held = !phase && !isCopying(d);      // held: paused, and not while it copied
  const [slow, setSlow] = useState(false);
  useEffect(() => {
    setSlow(false);
    if (!stopping) return undefined;
    const id = setTimeout(() => setSlow(true), SLOW_MS);
    return () => clearTimeout(id);
  }, [stopping]);
  const what = phase === 'checking' ? tr('backup.checking') : phase ? tr(`backup.card.${phase}`) : held ? tr('backup.paused')
    : p.totalBytes > 0 ? tr('backup.bytes', { done: formatBytes(p.bytes), total: formatBytes(p.totalBytes) }) : tr('backup.card.counting');
  const why = !stopping ? '' : p.phase === 'save' ? tr('backup.card.stoppingSave') : slow ? tr('backup.card.stoppingDisk') : '';
  const under = why || ((phase === 'counting' || (held && p.phase === 'count')) && p.totalFiles > 0 ? count('backup.source.files', p.totalFiles) : !phase && !held && p.file ? apart(p.file) : '');
  return (
    <Field name={tr('backup.card.now')}>
      <Label>{what}</Label>
      {held ? null : <ProgressBar value={phase || v.pct === null ? null : v.pct / 100} />}
      {under ? <Label dim size={why ? 12 : 11} one={!why}>{under}</Label> : null}
    </Field>
  );
}

// What the last backup of a destination has of a folder that it didn't copy, and since when
function placeNote(p) {
  const name = apart(placeName(p.source)), at = p.copied ? when(p.copied) : '';
  const why = p.why === 'refused' ? tr('backup.place.refused', { name, error: errText(p.error) }) : tr(`backup.place.${p.why === 'empty' ? 'emptied' : p.why}`, { name });
  return `${why} ${tr(`backup.place.${(p.state === 'kept' || p.state === 'left') && !at ? 'part' : p.state}`, { when: at })}`;
}

function DestCard({ job, c, st, vols, home, onSheet, onAsk, act }) {
  const th = useTheme();
  const d = statusOf(st, job.id, c.id), v = destView({ ...c, job }, d, st, nowSec()), at = { job: job.id, dest: c.id };
  const vol = vols.find((x) => c.path === x.path || c.path.startsWith(`${x.path}/`));
  const name = destTitle(job, c, vols, home), last = d?.last, bad = wrongFiles(d?.check), stopping = phaseOf(d) === 'stopping',
    going = d && ((['running', 'paused'].includes(d.state) && !!d.progress) || stopping);
  const made = madeAt(d), less = made > (d?.lastOk || 0) && placesLeft(d, job).length > 0;       // the last one lacks something that isn't there now
  const kind = vol?.external ? tr('backup.card.external') : '';
  const room = d?.available && d.total > 0 ? tr('backup.card.free', { free: formatBytes(d.free) }) : '';
  const notes = [];
  const add = (tone, text, title, action) => notes.push({ tone, text, title, action });
  // how these backups open: with the button that opens them, which is also what puts this computer back in when it was left out, or gives it back what it lost
  const openIt = (ask) => <Button small final={false} label={tr('backup.keys.do.openIt')} onClick={() => onSheet({ kind: 'keys', ask: { ...ask, job: job.id, dest: c.id } })} />;
  const enc = d?.encrypted || c.encrypt, keyed = K.hasKeys(c, d), set = K.setOf(st, c, d), mends = K.mends(d);
  if (v.key === 'refused') add('bad', errText(d.unreadable ? 'backup.encUnreadable' : d.why || last?.error), undefined, mends ? openIt({ what: mends, later: mends === 'join', set: set?.id }) : null);
  if (v.key === 'failed' || v.key === 'full') add('bad', [errText(last?.error) || tr('backup.card.failed'), takesNoMore(last?.error) ? tr('backup.card.noMore') : ''].filter(Boolean).join('\n'));
  if (v.key === 'silent') add('bad', tr('backup.card.silent'));
  if (v.key === 'locked') add('warn', tr('backup.card.locked'));
  const plain = asksPlain(c, d), first = foundFirst(c, d, st, nowSec());
  if (plain) add('warn', tr('backup.protect.at.plainAsked')); else if (v.key === 'setup') add('warn', tr('backup.card.setup'));
  const see = () => onSheet({ kind: 'found', job: job.id, dest: c.id });
  if (first) add('busy', tr('backup.found.note'), tr('backup.found.title', { name: apart(name) }), <Button small final={false} label={tr('backup.found.see')} onClick={see} />);
  if (v.key === 'away') add(v.tone === 'warn' ? 'warn' : 'busy', tr(c.interval === 'manual' || st.off ? 'backup.card.awayManual' : 'backup.card.away'));
  if (v.key === 'nosource') add('warn', tr('backup.card.nosource'));
  if (v.key === 'late') add('warn', tr('backup.card.late'));
  if (d?.sameDisk) add('warn', tr('backup.card.sameDisk'));
  if (!going && (last?.when || made)) for (const p of placesLeft(d, job)) add('warn', placeNote(p));
  if (last?.when && !going) {
    for (const m of last.machinesStarted || []) add('warn', tr('backup.place.machine', { name: apart(m) }));
    if ((last.missing || []).length) add('warn', tr('backup.card.missing', { list: listOf(last.missing.map((m) => apart(relName(m, job.sources)))) }));
    const unread = last.errors - (last.machinesStarted || []).length;       // (each of them is one of the errors, and has said why)
    if (unread > 0 && v.key !== 'failed') add('warn', count('backup.card.errors', unread));
    if (last.machinesBusy > 0) add('busy', tr('backup.machinesBusy', { count: last.machinesBusy }));
    for (const s of openSafes(last)) add('warn', tr(s.key, { name: apart(s.name), when: s.copied ? when(s.copied) : '' }));
  }
  // encrypted backups made wrong before 0.8.10.5 (docs/SYSTEM.md): said, never changed by themselves
  if (bad && bad.running) add('busy', tr('backup.check.running', { count: formatNumber(bad.count, 0) }));
  else if (bad) {
    add('bad', [...bad.lines.map((l) => tr(l.key, { count: formatNumber(l.count, 0) })),
      tr('backup.check.where', { list: bad.ids.slice(0, 6).map((id) => when(idTime(id))).join(' · ') + (bad.ids.length > 6 || bad.more ? ' …' : '') }),
      bad.exposed ? tr('backup.check.what') : ''].filter(Boolean).join('\n'), bad.exposed ? tr('backup.check.title') : errText('backup.verifyFailed'));
  }
  if (d?.later && d.why !== 'backup.keysLost') add('warn', tr('backup.keys.later.body'), tr('backup.keys.later.title'), openIt({ what: 'open', later: true, set: set?.id }));
  for (const n of keyed ? K.folderNotes(d) : []) {
    const day = n.id ? when(idTime(n.id)) : '';
    const askDelete = () => onAsk({ title: tr('backup.deleteTitle'), ok: tr('backup.delete'), detail: tr('backup.deleteBody', { when: day }), run: () => backup.remove(n.id, at) });
    add('warn', [n.first ? tr(`backup.keys.${n.first}`) : '', tr(`backup.keys.${n.key}.body`, { count: formatNumber(n.count || 0, 0) })].filter(Boolean).join('\n'), tr(`backup.keys.${n.key}.title`, { when: n.id ? whenFull(idTime(n.id)) : '' }), n.id && !c.restoreOnly
      ? <Button small final={false} label={tr('backup.delete')} onClick={askDelete} /> : null);
  }
  return (
    <View style={{ flex: 1, borderRadius: th.groupRadius, padding: 16, gap: 8, backgroundColor: th.mode === 'dark' ? 'rgba(255,255,255,0.045)' : 'rgba(0,0,0,0.028)', border: `1px solid ${th.separator}` }}>
      <Row style={{ gap: 12, marginBottom: 2 }}>
        {vol || c.uuid || /^\/(run\/)?media\//.test(c.path) ? <DriveGlyph on={!!d?.available} /> : <FolderGlyph />}
        <View style={{ flex: 1, minWidth: 0, gap: 1 }}>
          <Label weight={600} one>{name}</Label>
          {room || kind ? <Label dim size={12} one>{[room, kind].filter(Boolean).join(' · ')}</Label> : null}
        </View>
        <Badge tone={v.tone}>{tr(`backup.state.${v.key}`)}</Badge>
      </Row>
      <Field name={tr('backup.card.what')} strong>{c.include && !c.include.length ? tr('backup.sheet.noneYet') : c.include ? tr('backup.card.some', { list: listOf(c.include.map((x) => apart(relName(x, job.sources))), 2) }) : tr('backup.card.all')}</Field>
      <Field name={tr('backup.card.every')} strong>{schedule(c)}</Field>
      {going ? (
        <Now d={d} v={v} />
      ) : null}
      {less ? <Field name={tr('backup.card.last')}>{tr('backup.card.incomplete', { when: cap(when(made)) })}</Field> : null}
      {d ? <Field name={tr(less ? 'backup.card.lastFull' : 'backup.card.last')}>{d.lastOk ? cap(when(d.lastOk)) + (last?.ok && last.when === d.lastOk ? ` · ${tr('backup.card.new', { size: formatBytes(last.bytes) })}` : '') : tr('backup.card.noneYet')}</Field> : null}
      {d?.next > nowSec() && c.interval !== 'manual' && !going && !st.off ? <Field name={tr('backup.card.next')}>{cap(when(d.next))}</Field> : null}
      {d?.count > 0 ? <Field name={tr('backup.card.versions')}>{d.oldest ? tr('backup.card.since', { count: formatNumber(d.count, 0), when: formatDate(new Date(d.oldest * 1000), 'short') }) : formatNumber(d.count, 0)}</Field> : null}
      <Field name={tr('backup.card.encrypted')}>{keyed ? (set ? tr('backup.keys.card.yes', { how: modeLine(set.mode) }) : tr('backup.checking')) : enc && !plain ? tr(needsSetup(c, d) ? 'backup.card.encSetup' : 'backup.card.encYes') : d?.checking ? tr('backup.checking') : tr('backup.card.encNo')}</Field>
      {notes.map((n, i) => <Note key={i} tone={n.tone} title={n.title} action={n.action}>{n.text}</Note>)}
      {!first && !c.pending && (c.folder || foundAt(st, c.id).length) ? <Row><LinkButton label={tr('backup.found.other')} onClick={see} /></Row> : null}
      <View style={{ flex: 1 }} />
      <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 8, paddingTop: 4 }}>
        <Button final={false} label={tr('backup.card.edit')} disabled={!!c.pending} onClick={() => onSheet({ kind: 'dest', job: job.id, dest: c.id })} />
        {d?.state === 'running' && !stopping ? <Button final label={tr('backup.pause')} onClick={() => act(() => backup.pause(true, at))} /> : null}
        {d?.state === 'paused' && d.why !== 'battery' && !stopping ? <Button final label={tr('backup.resume')} onClick={() => act(() => backup.pause(false, at))} /> : null}
        {['running', 'paused', 'waiting', 'deleting'].includes(d?.state) ? <Button final label={tr('backup.stop')} disabled={stopping} onClick={() => act(() => backup.cancel(at))} /> : null}
        {plain || v.key === 'locked' || v.key === 'setup' ? <Button final={false} label={tr(plain ? 'backup.change' : v.key === 'locked' ? 'backup.card.unlock' : 'backup.card.passphrase')} onClick={() => onSheet({ kind: 'protect', job: job.id, dest: c.id })} /> : null}
        {['failed', 'full', 'refused', 'partial', 'late'].includes(v.key) && !d.unreadable && !plain ? <Button final label={tr('backup.card.retry')} onClick={() => act(() => backup.runNow(at))} /> : null}
      </View>
    </View>
  );
}

// how the backups of a job are protected, in a line: without a password, or with one (stage 3 adds the keys, here)
function Protection({ job, st, vols, home, onSheet }) {
  const list = job.dests.map((c) => ({ c, d: statusOf(st, job.id, c.id) }));
  const enc = list.filter(({ c, d }) => (c.encrypt || d?.encrypted) && !K.hasKeys(c, d)), keyed = list.filter(({ c, d }) => K.hasKeys(c, d));
  const set = keyed.length ? K.setOf(st, keyed[0].c, keyed[0].d) : null;
  const names = enc.map(({ c }) => apart(destTitle(job, c, vols, home)));
  const shut = enc.filter(({ d }) => d?.locked).length;
  const th = useTheme();
  const mine = set ? `${keyed.length === list.length ? tr('backup.protect.every') : tr('backup.protect.only', { list: listOf(keyed.map(({ c }) => apart(destName(c.path, vols, home)))) })} ${tr('backup.keys.line', { how: modeLine(set.mode) })}` : '';
  const text = !enc.length ? mine || tr('backup.protect.none')
    : `${enc.length === list.length ? tr('backup.protect.every') : tr('backup.protect.only', { list: listOf(names) })} ${tr(shut ? 'backup.protect.shut' : 'backup.protect.lose')}${mine ? `\n${mine}` : ''}`;
  return (
    <Box>{[<Item key="p" icon={<LockGlyph size={20} open={!enc.length && !set} color={enc.length || set ? (th.mode === 'dark' ? '#d3b8f8' : '#8a5cc7') : th.textDim} />} title={set ? tr(`backup.keys.mode.${set.mode}`) : tr(enc.length ? 'backup.protect.withPass' : 'backup.protect.open')} detail={text}
      end={set && !enc.length ? <Button final={false} label={tr('backup.keys.change')} onClick={() => onSheet({ kind: 'keys', set: set.id, job: job.id, dest: keyed[0].c.id })} /> : <Button final={false} label={tr('backup.change')} disabled={!list.length} onClick={() => onSheet({ kind: 'protect', job: job.id })} />} />]}</Box>
  );
}

// ---- the chosen job ----
// Backups that a disk brought: they are only restored, and there is nothing to say of what is copied, for nothing is
function OnlyPage({ job, st, vols, home, onAsk, onBeside, onRestore }) {
  const ask = () => onAsk({ title: tr('backup.keys.rescue.dropTitle', { name: apart(jobName(job)) }), detail: tr('backup.keys.rescue.dropBody'), ok: tr('backup.keys.rescue.drop'), run: () => backup.configure(dropJob(backup.config({ jobs: true }), job.id)) });
  return (
    <View style={{ gap: 18 }}>
      <Row style={{ gap: 10 }}>
        <JobGlyph icon={job.icon} size={26} />
        <Label size={18} weight={600} one style={{ flex: 1, minWidth: 0 }}>{jobName(job)}</Label>
        <Button final={false} label={tr('backup.keys.rescue.drop')} onClick={ask} />
      </Row>
      <Note tone="busy" title={tr('backup.state.only')}>{tr('backup.keys.rescue.only')}</Note>
      <Box>{job.dests.map((c) => {
        const d = statusOf(st, job.id, c.id), v = destView({ ...c, job }, d, st, nowSec());
        return <Item key={c.id} icon={<DriveGlyph on={!!d?.available} />} title={apart(destName(c.path, vols, home))}
          detail={[v.key === 'only' ? '' : lineOf(v, d), d?.count > 0 ? count('backup.count', d.count) : '', d?.lastOk ? lastWas(d.lastOk) : ''].filter(Boolean).join(' · ')}
          end={<Button final={false} primary label={tr('backup.keys.rescue.see')} onClick={() => onRestore(job.id)} />} />;
      })}</Box>
      <Row><LinkButton label={tr('backup.keys.rescue.more')} onClick={() => onBeside(job, job.dests[0])} /></Row>
    </View>
  );
}

function JobPage({ job, cfg, st, vols, home, cols, onSheet, onAsk, onPick, onError }) {
  const th = useTheme();
  const act = (fn) => { onError(''); try { fn(); } catch (e) { onError(thrown(e)); } };
  const whole = job.sources.includes(''), risk = jobRisk(job, st);
  const files = Math.max(0, ...job.dests.filter((c) => !c.include).map((c) => { const l = statusOf(st, job.id, c.id)?.last; return l?.when && l.ok === 1 ? l.files : 0; }));
  const out = job.exclude.length ? tr('backup.source.without', { list: listOf(job.exclude.map((x) => apart(relName(x, job.sources)))) }) : whole ? tr('backup.source.noCache') : '';
  const edit = <Button final={false} label={tr('backup.change')} onClick={() => onSheet({ kind: 'job', job: job.id })} />;
  const full = job.dests.length >= LIMITS.dests;
  const ask = () => onAsk({ title: tr('backup.removeJob.title', { name: apart(jobName(job)) }), detail: tr('backup.removeJob.body'), ok: tr('backup.removeJob.ok'), run: () => backup.configure(dropJob(backup.config({ jobs: true }), job.id)) });
  const trouble = placeTrouble(job, st), places = job.sources.filter(isPlace), inHome = job.sources.filter((x) => !isPlace(x));
  const badge = (n) => { const p = trouble.get(n); return p ? <Badge tone="warn">{tr(`backup.place.badge.${p.why === 'lost' ? 'away' : p.why}`)}</Badge> : null; };
  const place = (x, i) => <Item key={`n${x.n}`} icon={x.file ? <FileGlyph color={th.textDim} /> : <FolderGlyph />} title={apart(placeName(x))} detail={onDisk(x.path, vols, home)} end={i ? badge(x.n) : <Row>{badge(x.n)}{edit}</Row>} />;
  const waits = (job.pending || []).map((x) => <Item key={`p${relOf(x)}`} icon={<FolderGlyph color="#8e8e93" />} title={apart(isPlace(x) ? placeName(x) : relName(x))} detail={tr('backup.source.checking')} />);
  const rows = whole
    ? [<Item key="home" icon={<JobGlyph icon="home" size={22} />} title={tr('backup.home')} detail={[files && !places.length ? count('backup.source.files', files) : '', out].filter(Boolean).join(' · ')} end={edit} />, ...places.map((x) => place(x, 1)), ...waits]
    : [...inHome.map((s, i) => <Item key={s} icon={<FolderGlyph />} title={apart(relName(s))} detail={i ? '' : [files ? count('backup.source.filesAll', files) : '', out].filter(Boolean).join(' · ')} end={i ? null : edit} />),
      ...places.map((x, i) => place(x, inHome.length + i)), ...waits,
      <View key="+" style={{ paddingHorizontal: 8, paddingVertical: 8, flexDirection: 'row' }}><LinkButton label={tr('backup.sheet.addFolder')} onClick={() => onSheet({ kind: 'job', job: job.id })} /></View>];
  // A folder that had files and has none now: only the person knows whether that is right (17.4)
  const change = (fn) => act(() => { const c = backup.config({ jobs: true }), j = jobOf(c, job.id); backup.configure(putJob(c, job.id, { sources: fn(j.sources) })); });
  const asks = places.filter((x) => trouble.get(x.n)?.why === 'empty').map((x) => {
    const less = (l) => l.filter((y) => relOf(y) !== relOf(x)), p = trouble.get(x.n);
    return (
      <Note key={x.n} tone="warn" title={tr('backup.place.ask', { name: apart(placeName(x)) })} action={[
        <Button key="m" small final={false} label={tr('backup.place.moved')} onClick={() => onPick({ title: tr('backup.sheet.pickFolder'), start: x.path, computer: true, onPick: ([to]) => change((l) => addPlace(less(l), to)) })} />,
        <Button key="e" small final label={tr('backup.place.right')} onClick={() => change((l) => l.map((y) => (relOf(y) === relOf(x) ? { ...y, empty: true } : y)))} />,
        job.sources.length > 1 ? <Button key="r" small final={false} label={tr('backup.place.remove')} onClick={() => change(less)} /> : null]}>
        {tr('backup.place.askIs', { when: when(p.copied) })}
      </Note>
    );
  });
  return (
    <View style={{ gap: 18 }}>
      <Row style={{ gap: 10 }}>
        <JobGlyph icon={job.icon} size={26} />
        <Label size={18} weight={600} one style={{ flex: 1, minWidth: 0 }}>{jobName(job)}</Label>
        <Button final={false} label={tr('backup.rename')} onClick={() => onSheet({ kind: 'rename', job: job.id })} />
        <Button final label={tr('backup.nowJob')} disabled={!job.dests.length} onClick={() => act(() => backup.runNow({ job: job.id }))} />
        <MenuButton title={tr('backup.more')} items={[{ label: tr('backup.removeJob.menu'), destructive: true, final: false, onClick: ask }]} />
      </Row>
      <View style={{ gap: 7 }}><Caption>{tr('backup.source.title')}</Caption><Box>{rows}</Box>{asks}</View>
      <View style={{ gap: 7 }}>
        <Caption>{tr('backup.dests.title')}</Caption>
        {job.dests.length ? <Columns cols={cols}>{job.dests.map((c) => <DestCard key={c.id} job={job} c={c} st={st} vols={vols} home={home} onSheet={onSheet} onAsk={onAsk} act={act} />)}</Columns>
          : <Note tone="warn" title={tr('backup.risk.noneTitle')} action={backup.keys.available() ? <LinkButton label={tr('backup.keys.rescue.button')} onClick={() => onSheet({ kind: 'rescue' })} /> : null}>{tr('backup.risk.none')}</Note>}
        {risk === 'one' || risk === 'same' ? <Note tone="warn">{tr(`backup.risk.${risk}`)}</Note> : null}
        <Row style={{ gap: 12, paddingTop: 4 }}>
          <Button final={false} primary={!job.dests.length} label={tr('backup.dests.add')} disabled={full} onClick={() => onSheet({ kind: 'dest', job: job.id })} />
          <Label dim size={12} style={{ flex: 1, minWidth: 0 }}>{tr(full ? 'backup.dests.full' : 'backup.dests.each', { count: LIMITS.dests })}</Label>
        </Row>
      </View>
      {job.dests.length ? <View style={{ gap: 7 }}><Caption>{tr('backup.protect.title')}</Caption><Protection job={job} st={st} vols={vols} home={home} onSheet={onSheet} /></View> : null}
    </View>
  );
}

export function Jobs({ st, cfg, vols, home, width, job, onChoose, onSheet, onAsk, onPick, onError, onBeside, onRestore, icon }) {
  const th = useTheme();
  const small = width < 760, side = width >= 1080 ? 300 : 260, room = (small ? width : width - side) - (small ? 28 : 48);
  const full = cfg.jobs.length >= LIMITS.jobs;
  const add = () => onSheet({ kind: 'job' });
  if (!job) return (
    <View style={{ flex: 1, alignItems: 'center', justifyContent: 'center', gap: 12, padding: 24 }}>
      {icon}<Label size={16} weight={600}>{tr('backup.noJobs.title')}</Label><Label dim style={{ textAlign: 'center' }}>{tr('backup.noJobs.body')}</Label>
      <Button primary final={false} label={tr('backup.newJob')} onClick={add} />
      {backup.keys.available() ? <LinkButton label={tr('backup.keys.rescue.button')} onClick={() => onSheet({ kind: 'rescue' })} /> : null}
    </View>
  );
  const page = (
    <ScrollView resetKey={job.id} style={{ flex: 1, minWidth: 0 }}>
      <View style={{ paddingHorizontal: small ? 14 : 24, paddingVertical: 18 }}>
        {onlyRestores(job) ? <OnlyPage job={job} st={st} vols={vols} home={home} onAsk={onAsk} onBeside={onBeside} onRestore={onRestore} /> : <JobPage job={job} cfg={cfg} st={st} vols={vols} home={home} cols={room >= 620 ? 2 : 1} onSheet={onSheet} onAsk={onAsk} onPick={onPick} onError={onError} />}
      </View>
    </ScrollView>
  );
  if (small) return (
    <View style={{ flex: 1 }}>
      <Row style={{ paddingHorizontal: 14, paddingTop: 12 }}>
        <Dropdown value={job.id} width={Math.max(160, Math.min(300, width - 190))} options={cfg.jobs.map((j) => [j.id, jobName(j)])} onChange={onChoose} />
        <View style={{ flex: 1 }} />
        <Button final={false} label={tr('backup.newJob')} disabled={full} onClick={add} />
      </Row>
      {page}
    </View>
  );
  return (
    <View style={{ flex: 1, flexDirection: 'row' }}>
      <View style={{ width: side, backgroundColor: th.sidebarBg, borderEndWidth: 1, borderEndColor: th.separator }}>
        <ScrollView style={{ flex: 1 }}>
          <View style={{ padding: 12, gap: 9 }}>
            {cfg.jobs.map((j) => <JobCard key={j.id} job={j} st={st} vols={vols} home={home} on={j.id === job.id} onClick={() => onChoose(j.id)} />)}
          </View>
        </ScrollView>
        <View style={{ padding: 12 }}><Button final={false} label={tr('backup.newJob')} disabled={full} onClick={add} style={{ height: 32 }} /></View>
      </View>
      {page}
    </View>
  );
}
