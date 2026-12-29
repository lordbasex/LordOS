// Backups — jobs that copy what the person chose of the home folder to one or more disks, like Time Machine for several
// things at once (docs/BACKUP-JOBS.md, docs/SYSTEM.md). The engine lives in lord-server (lord.backup): a lowest-priority
// thread that copies only what changed and hard-links the rest. This window has three pages: the jobs (jobs.jsx, with the
// sheets jobsheet.jsx, destsheet.jsx, protect.jsx and foundsheet.jsx), restoring (restore.jsx) and what is common to all (settings.jsx).
import {
  View, Segmented, Button, useBackup, backup, wm, t as tr, Hairline, spacing, EmptyState, ConfirmDialog, FilePicker, cloudModel,
  SkinRegion, useSkinned, commandBar, pickCommand,
} from '@lordos/sdk';
import { useEffect, useMemo, useRef, useState } from 'react';
import { summary, jobOf, statusOf, moveDest, onlyRestores } from './model.js';
import { setById, laterOf } from './keysmodel.js';
import { Label, Row, Note, Problem, when, thrown, count, useWidth, useVolumes, destName, jobName, apart } from './parts.jsx';
import { Jobs } from './jobs.jsx';
import { Restore } from './restore.jsx';
import { Settings } from './settings.jsx';
import { JobSheet, RenameSheet } from './jobsheet.jsx';
import { DestSheet } from './destsheet.jsx';
import { ProtectSheet } from './protect.jsx';
import { FoundSheet } from './foundsheet.jsx';
import { RescueSheet } from './rescue.jsx';
import { KeysAsk, KeysSheet, MoveSheet } from './keys.jsx';

// ---- icon: a clock with a returning arrow (drawn with View) ----
export function Icon({ size }) {
  const s = size, ring = s * 0.62, bw = Math.max(1.5, s * 0.06);
  return (
    <View style={{ width: s, height: s, borderRadius: s * 0.225, alignItems: 'center', justifyContent: 'center',
      background: 'linear-gradient(180deg, #2e8b57 0%, #1d5c3a 100%)', direction: 'ltr' }}>
      <View style={{ width: ring, height: ring, borderRadius: ring / 2, border: `${bw}px solid #fff`, alignItems: 'center', justifyContent: 'center' }}>
        <View style={{ position: 'absolute', left: ring / 2 - bw / 2 - bw, top: ring * 0.16, width: bw, height: ring * 0.36, backgroundColor: '#fff', borderRadius: bw / 2 }} />
        <View style={{ position: 'absolute', left: ring / 2 - bw, top: ring / 2 - bw * 1.5, width: ring * 0.3, height: bw, backgroundColor: '#fff', borderRadius: bw / 2 }} />
      </View>
      {/* the arrow's gap (top left) and its head */}
      <View style={{ position: 'absolute', left: s * 0.13, top: s * 0.17, width: s * 0.2, height: s * 0.2, backgroundColor: '#25744a', borderRadius: s * 0.04 }} />
      <View style={{ position: 'absolute', left: s * 0.16, top: s * 0.3, width: s * 0.17, height: bw * 1.4, backgroundColor: '#fff', borderRadius: bw }} />
      <View style={{ position: 'absolute', left: s * 0.26, top: s * 0.2, width: bw * 1.4, height: s * 0.13, backgroundColor: '#fff', borderRadius: bw }} />
      {/* disk at the bottom */}
      <View style={{ position: 'absolute', left: s * 0.25, bottom: s * 0.08, width: s * 0.5, height: s * 0.07, borderRadius: s * 0.03, backgroundColor: 'rgba(255,255,255,0.55)' }} />
    </View>
  );
}

// "3 jobs · one is copying · the next one, today 14:51"
function headline(cfg, status, s) {
  if (!status) return tr('backup.unavailable');
  if (!cfg) return tr('backup.reading');
  const parts = [count('backup.head.jobs', s.jobs)];
  if (!s.jobs) return parts[0];
  if (!s.dests) parts.push(tr('backup.head.noDest'));
  else if (s.running) parts.push(count('backup.head.running', s.running));
  else if (s.stopping) parts.push(tr('backup.line.stopping'));
  else if (s.restoring) parts.push(tr('backup.head.restoring'));
  else if (s.battery) parts.push(tr('backup.head.battery'));
  else if (s.paused) parts.push(tr('backup.head.paused'));
  else if (s.trouble) parts.push(count('backup.head.trouble', s.trouble));
  if (s.next > Date.now() / 1000 && !status.off) parts.push(tr('backup.head.next', { when: when(s.next) }));
  return parts.join(' · ');
}

// ---- header: what is going on, the pages, and what is done with everything ----
function Header({ status, cfg, tabs, width, onError }) {
  const all = useMemo(() => summary(cfg, status), [cfg, status]);
  const act = (fn) => { onError(''); try { fn(); } catch (e) { onError(thrown(e)); } };
  const small = width < 760;
  const st = { userPause: all.paused > 0 && !all.running };      // with one paused and another copying, the button still pauses
  // the tabs are in the middle, unless the buttons are so wide (Polish, Russian) that they would cover them: then they move over
  const right = useRef(null), middle = useRef(null);
  const crowded = 2 * (useWidth(right, 0) + 22 + spacing.l) + useWidth(middle, 0) > width;
  const buttons = (
    <Row ref={right} style={{ gap: spacing.s, flexShrink: 0 }}>
      {all.dests ? <Button final label={st.userPause ? tr('backup.resumeAll') : tr('backup.pauseAll')} onClick={() => act(() => backup.pause(!st.userPause))} style={{ height: 32 }} /> : null}
      <Button primary final label={tr(width < 560 ? 'backup.now' : 'backup.nowAll')} disabled={!all.dests} onClick={() => act(() => backup.runNow({ all: true }))} style={{ height: 32 }} />
    </Row>
  );
  return (
    <View style={{ paddingHorizontal: width < 560 ? spacing.m : 22, paddingVertical: small ? spacing.m : 14, gap: spacing.m }}>
      <Row style={{ gap: spacing.l }}>
        <Row style={{ flex: 1, minWidth: 0, gap: 14 }}>
          <Icon size={small ? 38 : 46} />
          <View style={{ flex: 1, minWidth: 0, gap: 2 }}>
            <Label size={16} weight={600} one>{tr('backup.title')}</Label>
            <Label dim size={12} one>{headline(cfg, status, all)}</Label>
          </View>
        </Row>
        {small || !tabs ? null : <View ref={middle} style={{ flexShrink: 0 }}>{tabs}</View>}
        <View style={small || crowded ? { flexShrink: 0 } : { flex: 1, minWidth: 0, alignItems: 'flex-end' }}>{buttons}</View>
      </Row>
      {small && tabs ? <View style={{ alignItems: 'center' }}>{tabs}</View> : null}
      <Hairline edge="bottom" />
    </View>
  );
}

const PAGES = [['jobs', 'backup.tabJobs'], ['restore', 'backup.tabRestore'], ['settings', 'backup.tabSettings']];

export default function Backup() {
  const st = useBackup();
  useEffect(() => { backup.status(); }, []);      // somebody looks: lord-server looks at the disks again, and says so if it changed
  // the settings of every job; read again when the status says that they are others
  const read = () => { try { return backup.config({ jobs: true }); } catch (e) { return null; } };
  const [cfg, setCfg] = useState(read);
  const refresh = () => setCfg((old) => { const n = read(); return JSON.stringify(n) === JSON.stringify(old) ? old : n; });
  const mark = `${st?.rev}|${st?.settings}|${st?.off}|${JSON.stringify(st?.choices || [])}|${(st?.jobs || []).map((j) => `${j.id}:${j.dests.map((d) => d.id)}`)}`;
  useEffect(() => { if (st) refresh(); }, [mark, !cfg && st]);
  const { vols, home } = useVolumes(cloudModel.isCloudVolume, (st?.jobs || []).flatMap((j) => j.dests.map((d) => `${d.available}${(d.places || []).map((p) => p.why)}`)).join());
  const [tab, setTab] = useState('jobs');
  const [chosen, setChosen] = useState('');
  const job = jobOf(cfg, chosen) || cfg?.jobs?.[0] || null;
  // the sheet that is open: { kind: 'job' | 'rename' | 'dest' | 'protect' | 'found', job, dest, … }; what asks before removing; and
  // the system's file dialog over both: { title, start, files, multiple, onPick }
  const [sheet, setSheet] = useState(null);
  // of a job or a destination that somebody else has removed meanwhile, it closes
  useEffect(() => { if (sheet?.job && cfg && (!jobOf(cfg, sheet.job) || (sheet.dest && !jobOf(cfg, sheet.job).dests.some((d) => d.id === sheet.dest)))) setSheet(null); }, [cfg]);
  const [ask, setAsk] = useState(null);
  const [picker, setPicker] = useState(null);
  const [keys, setKeys] = useState(null);                    // what is asked for the keys over a sheet that goes on after: { what, then }
  const [err, setErr] = useState('');
  const [size, setSize] = useState({ w: 1120, h: 720 });
  const box = useRef(null);
  const width = useWidth(box, 1120);
  useEffect(() => {
    const id = setTimeout(() => { if (!box.current) return; const [, , w, h] = lord.getLayout(box.current.id); if (w > 0 && h > 0 && (Math.abs(w - size.w) > 1 || Math.abs(h - size.h) > 1)) setSize({ w, h }); }, 20);
    return () => clearTimeout(id);
  });
  const close = () => { setSheet(null); setErr(''); refresh(); };
  const over = keys || sheet?.over || sheet?.ask || null;
  // a destination with the new encryption beside the one there is, which keeps what it has and is made by hand from now on
  const move = (id) => {
    setErr('');
    try { backup.configure(moveDest(backup.config({ jobs: true }), sheet.job, sheet.dest, id)); close(); } catch (e) { setErr(thrown(e)); }
  };
  // new backups on the disk of some that are only restored: another destination, in a folder beside. With a key set of theirs, this computer joins it first
  const beside = (from, c) => {
    const to = cfg.jobs.find((j) => !onlyRestores(j) && !j.dests.some((d) => d.path === c.path));
    const place = { path: c.path, name: jobName(from), keys: c.keys || '', job: from.id, dest: c.id };
    setSheet(to ? { kind: 'dest', job: to.id, beside: place, enc: !!c.keys } : { kind: 'job' });
  };
  const picked = (p) => { const { onPick } = picker; setPicker(null); if (p && (typeof p === 'string' ? p : p.length)) onPick(Array.isArray(p) ? p : [p]); };

  // (0.8.9.6.2) app skins (docs/THEMES-GUIDE.md, "App skins → the shared shapes"): the pages as a command bar; the jobs,
  // restoring and every setting stay Backup's
  const skinned = useSkinned('backup');
  const bar = skinned ? commandBar({ commands: PAGES.map(([id, k]) => ({ id, label: tr(k), active: tab === id })) }) : null;
  const vm = bar ? { app: 'backup', ...bar, actions: { command: (id) => { const c = pickCommand(bar, id); if (c) setTab(c); } } } : null;
  const tabs = <Segmented appearance="neutral" value={tab} onChange={setTab} options={PAGES.map(([id, k]) => [id, tr(k)])} />;

  const all = useMemo(() => summary(cfg, st), [cfg, st]);
  // the disk that doesn't answer, which with one thread holds the others: its job and its name
  const stuck = all.silent && (() => {
    const j = jobOf(cfg, all.silent.job), d = j?.dests.find((x) => x.id === all.silent.dest);
    return d ? { name: destName(d.path, vols, home), alone: all.dests < 2 } : null;
  })();
  const fixed = useMemo(() => vols.filter((v) => v.fixed).map((v) => ({ name: v.name, path: v.path, kind: 'disk' })), [vols]);
  const shared = { st, cfg, vols, home, width, area: size, onPick: setPicker };
  return (
    <View ref={box} style={{ flex: 1 }}>
      <Header status={st} cfg={cfg} tabs={skinned ? null : tabs} width={width} onError={setErr} />
      {skinned ? <SkinRegion app="backup" region="toolbar" model={vm}>{tabs}</SkinRegion> : null}
      {err || stuck || st?.off || st?.settings === 'damaged' || st?.settings === 'newer' ? (
        <View style={{ paddingHorizontal: width < 760 ? 14 : 22, paddingVertical: spacing.m, gap: spacing.s }}>
          {st?.settings === 'damaged' ? <Note tone="bad" title={tr('backup.damaged.title')}>{tr('backup.damaged.body')}</Note> : null}
          {st?.settings === 'newer' ? <Note tone="warn" title={tr('backup.newer.title')}>{tr('backup.newer.body')}</Note> : null}
          {st?.off ? <Note tone="warn" title={tr('backup.off.title')} action={<Button small final={false} label={tr('backup.off.open')} onClick={() => wm.open('settings', { args: { section: 'defaultapps', nonce: Date.now() } })} />}>{tr('backup.off.body')}</Note> : null}
          {stuck ? <Note tone="bad" title={tr('backup.silent.title', { name: apart(stuck.name) })}>{tr(stuck.alone ? 'backup.silent.alone' : 'backup.silent.body')}</Note> : null}
          {err ? <Problem>{err}</Problem> : null}
        </View>
      ) : null}
      {!st || !cfg ? <EmptyState icon={<Icon size={56} />} title={tr(st ? 'backup.reading' : 'backup.unavailable')} />
        : tab === 'jobs' ? <Jobs {...shared} job={job} onChoose={setChosen} onSheet={setSheet} onAsk={setAsk} onPick={setPicker} onError={setErr} onBeside={beside} onRestore={(id) => { setChosen(id); setTab('restore'); }} icon={<Icon size={56} />} />
          : tab === 'restore' ? <Restore {...shared} job={job} onChoose={setChosen} onBeside={beside} onSheet={setSheet} onAsk={setAsk} icon={<Icon size={56} />} />
            : <Settings {...shared} onSaved={refresh} />}
      {sheet?.kind === 'job' ? <JobSheet {...shared} {...sheet} covered={!!picker} onNext={(draft) => setSheet({ kind: 'dest', draft })} onDone={close} onCancel={close} /> : null}
      {sheet?.kind === 'rename' ? <RenameSheet {...shared} {...sheet} onDone={close} onCancel={close} /> : null}
      {sheet?.kind === 'dest' ? <DestSheet {...shared} {...sheet} covered={!!picker || !!ask || !!keys} onAsk={setAsk} onKeys={setKeys} onBack={(draft) => setSheet({ kind: 'job', draft })}
        onDone={(id) => { if (id) { setChosen(id); setTab('jobs'); } close(); }} onCancel={close} /> : null}
      {sheet?.kind === 'found' ? <FoundSheet {...shared} {...sheet} onDone={(locked) => { close(); if (locked) setSheet({ kind: 'protect', job: sheet.job, dest: sheet.dest }); }} onCancel={close} /> : null}
      {sheet?.kind === 'protect' ? <ProtectSheet {...shared} {...sheet} onSheet={setSheet} onDone={close} /> : null}
      {sheet?.kind === 'keys' && !sheet.ask ? <KeysSheet st={st} area={size} set={setById(st, sheet.set)} covered={!!sheet.over} later={!!statusOf(st, sheet.job, sheet.dest)?.later}
        onDo={(what, more) => setSheet({ ...sheet, over: { what, ...more } })} onDone={close} /> : null}
      {sheet?.kind === 'move' ? <MoveSheet {...shared} {...sheet} covered={!!keys} problem={err} onGo={(own) => (own ? move(own.id) : setKeys({ what: 'make', then: move }))} onCancel={close}
        onOther={() => setSheet({ kind: 'dest', job: sheet.job, enc: true })} onLess={() => setSheet({ kind: 'dest', job: sheet.job, dest: sheet.dest })} onOld={() => { setChosen(sheet.job); setTab('restore'); close(); }} /> : null}
      {sheet?.kind === 'rescue' ? <RescueSheet {...shared} covered={!!picker || !!keys} onKeys={setKeys} onCancel={close}
        onDone={(m) => { setChosen(m.job); setTab('restore'); close(); if (m.pass) setSheet({ kind: 'protect', job: m.job, dest: m.dest }); }} /> : null}
      {/* what is asked for the keys, over the sheet that wanted it */}
      {over ? <KeysAsk key={over.what} st={st} area={size} what={over.what} way={over.way} name={over.name} path={over.path} folder={over.folder} set={over.disk || over.later ? over.disk || laterOf(setById(st, over.set || sheet?.set), statusOf(st, over.job || sheet?.job, over.dest || sheet?.dest)) : typeof over.set === 'object' ? over.set : setById(st, over.set || sheet?.set)} job={over.job || sheet?.job} dest={over.dest || sheet?.dest}
        onOther={(there) => (keys ? setKeys({ what: 'open', ...there }) : setSheet({ ...sheet, over: { what: 'open', ...there } }))}
        onDone={(id) => { const then = over.then; setKeys(null); if (sheet?.over) setSheet({ ...sheet, over: null }); else if (sheet?.ask) close(); then?.(id); }}
        onCancel={() => { setKeys(null); if (sheet?.over) setSheet({ ...sheet, over: null }); else if (sheet?.ask) close(); }} /> : null}
      {ask ? (
        <View style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, zIndex: 65 }}>
          <ConfirmDialog destructive={!ask.safe} handsDeny final title={ask.title} detail={ask.detail} okLabel={ask.ok} onCancel={() => setAsk(null)}
            onOk={() => { setAsk(null); setErr(''); try { ask.run(); refresh(); } catch (e) { setErr(thrown(e)); } }} />
        </View>
      ) : null}
      {/* the file dialog over whatever asked for it. Cloud accounts aren't offered (#208), and an agent never picks (Hands) */}
      {picker ? (
        <View onMouseDown={(e) => e.stopPropagation?.()} style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, zIndex: 70, backgroundColor: 'rgba(0,0,0,0.3)' }}>
          {picker.files ? <FilePicker mode="open" multiple cloud={false} computer={!!picker.computer} places={picker.computer ? fixed : null} finalPick title={picker.title} start={picker.start || ''} onClose={() => setPicker(null)} onPick={picked} />
            : <FilePicker mode="folder" cloud={false} computer={!!picker.computer} places={picker.computer ? fixed : null} finalPick title={picker.title} start={picker.start || ''} onClose={() => setPicker(null)} onPick={picked} />}
        </View>
      ) : null}
    </View>
  );
}
