// jobsheet.jsx — what a job copies: a new one (what it starts from, then where to: destsheet.jsx, and only there is it saved)
// or the one that is there; and its name.
import { View, Button, TextInput, backup, useTheme, t as tr } from '@lordos/sdk';
import { useState } from 'react';
import { putJob, putDest, takeBack, jobOf, sourceFor, leaveOut, addSource, addPlace, addExclusion, isPlace, relOf, placeName, keepMarks, validJobName, LIMITS } from './model.js';
import { Row, Label, Caption, Note, Box, Item, LinkButton, Card, Columns, Sheet, BigButton, twoColumns, Working, JobGlyph, FolderGlyph, FileGlyph, useSave, jobName, relName, onDisk, destName, apart } from './parts.jsx';

const KINDS = [['home', 'home'], ['code', 'code'], ['pick', 'folder']];

export function JobSheet({ st, cfg, vols, home, area, job, draft, covered, onPick, onNext, onDone, onCancel }) {
  const th = useTheme();
  const old = job ? jobOf(cfg, job) : null;
  const from = draft || old;
  const [kind, setKind] = useState(from ? (from.sources.includes('') ? 'home' : from.icon === 'code' ? 'code' : 'pick') : 'home');
  const [name, setName] = useState(from && !old ? from.name : '');
  const [sources, setSources] = useState(() => (from ? from.sources.filter((s) => s !== '') : []));
  const [exclude, setExclude] = useState(from?.exclude || []);
  const [typed, setTyped] = useState('');
  const [err, setErr] = useState('');
  const s = useSave(st, old ? (c) => jobOf(c, job) : null);
  const places = sources.filter(isPlace), inHome = sources.filter((x) => !isPlace(x));
  const list = kind === 'home' ? ['', ...places] : sources;
  const take = (paths, fn) => {
    setErr('');
    for (const p of paths) { const r = fn(p); if (r && r.error) { setErr(tr(r.error)); return; } }
  };
  const addSources = (paths) => take(paths, (p) => {
    const r = sourceFor(p, home);
    if (!r || r.error) return r;
    if (r.rel === '') { setKind('home'); return null; }
    if (sources.length >= LIMITS.sources) return { error: 'backup.sheet.tooMany' };
    setSources((l) => (r.path ? addPlace(l, r.path) : addSource(l, r.rel)));
    return null;
  });
  const addOut = (paths) => take(paths, (p) => {
    const r = leaveOut(p, home, list);
    if (!r || r.error) return r;
    if (exclude.length >= LIMITS.excludes) return { error: 'backup.sheet.tooMany' };
    setExclude((l) => addExclusion(l, r.rel));
    return null;
  });
  const outTyped = () => { if (typed.trim()) { addOut([typed]); setTyped(''); } };
  // what each destination had chosen, over the new sources: one left with nothing would copy nothing, or all of it
  const left = (old?.dests || []).map((d) => ({ d, inc: keepMarks(d.include, list.map(relOf)) }));
  const go = () => {
    setErr('');
    if (!list.length) { setErr(tr('backup.sheet.noSource')); return; }
    if (!old) {
      const n = name.trim() || (kind === 'pick' ? '' : tr(kind === 'home' ? 'backup.job.personal' : 'backup.job.work'));
      if (!validJobName(n)) { setErr(tr('backup.sheet.badName')); return; }
      onNext({ ...draft, name: n, icon: KINDS.find(([k]) => k === kind)[1], sources: list, exclude });
      return;
    }
    const none = left.find((x) => x.inc && !x.inc.length);
    if (none) { setErr(tr('backup.sheet.marksGone', { name: apart(destName(none.d.path, vols, home)) })); return; }
    const fresh = list.filter((x) => !old.sources.some((y) => relOf(y) === relOf(x))).map((x) => ({ path: isPlace(x) ? x.path : x, source: true }));
    s.save((c) => left.reduce((k, x) => (x.inc ? putDest(k, job, x.d.id, { include: x.inc }) : k),
      putJob(c, job, { sources: list, exclude, icon: kind === 'home' ? 'home' : old.icon === 'home' ? 'folder' : old.icon })), { job, asked: fresh, onDone });
  };
  // back from the second sheet, which may have saved the job already (a wrong passphrase, a place refused): it goes with this one
  const cancel = () => {
    if (draft?.made) try { const c = takeBack(backup.config({ jobs: true }), draft.made); if (c) backup.configure(c); } catch (e) { /* it stays, and the page shows it */ }
    onCancel();
  };
  const cols = twoColumns(area) ? 2 : 1;
  const off = (x) => <Button final={false} label={tr('backup.remove')} onClick={() => setSources((l) => l.filter((y) => relOf(y) !== relOf(x)))} />;
  const outside = () => onPick({ title: tr('backup.sheet.pickFolder'), start: (vols.find((v) => v.fixed) || vols[0])?.path || '', computer: true, onPick: addSources });
  const pick = (files) => onPick({ computer: true, files, title: tr(files ? 'backup.sheet.pickFiles' : 'backup.sheet.pickFolder'), start: home, onPick: addSources });
  const kinds = old ? KINDS.filter(([k]) => k !== 'code') : KINDS;
  const chosen = old && kind === 'code' ? 'pick' : kind;
  return (
    <Sheet area={area} width={cols === 2 ? 860 : 620} covered={covered} problem={err || s.error} onCancel={cancel}
      title={old ? tr('backup.sheet.editJob', { name: apart(jobName(old)) }) : tr('backup.sheet.newJob')} sub={old ? tr('backup.sheet.editJobSub') : tr('backup.sheet.newJobSub')}
      left={s.busy ? <Working>{tr('backup.sheet.looking')}</Working> : null}
      foot={[<BigButton key="c" final={false} label={tr('backup.cancel')} onClick={cancel} />,
        <BigButton key="n" primary final={!!old} label={tr(old ? 'backup.sheet.save' : 'backup.sheet.next')} disabled={s.busy} onClick={go} />]}>
      <Columns cols={area.w >= 600 ? kinds.length : 1} gap={12}>
        {kinds.map(([k]) => <Card key={k} style={{ flex: area.w >= 600 ? 1 : undefined }} on={chosen === k} onClick={() => { setKind(k); setErr(''); }} title={tr(`backup.sheet.kind.${k}`)} detail={tr(`backup.sheet.kind.${k}Is`)} />)}
      </Columns>
      <Columns cols={cols} stretch={false}>
        <View style={{ gap: 14 }}>
          {!old ? (
            <View style={{ gap: 6 }}>
              <Caption>{tr('backup.sheet.name')}</Caption>
              <TextInput value={name} onChange={setName} placeholder={kind === 'pick' ? tr('backup.sheet.nameHint') : tr(kind === 'home' ? 'backup.job.personal' : 'backup.job.work')} />
            </View>
          ) : null}
          <View style={{ gap: 6 }}>
            <Caption>{tr('backup.sheet.what')}</Caption>
            <Box>{[...(kind === 'home' ? [<Item key="h" icon={<JobGlyph icon="home" size={22} />} title={tr('backup.home')} detail={tr('backup.sheet.homeAll')} />]
              : inHome.map((x) => <Item key={x} icon={<FolderGlyph />} title={apart(relName(x))} detail={tr('backup.sheet.inHome')} end={off(x)} />)),
              ...places.map((x) => <Item key={`n${x.n}`} icon={x.file ? <FileGlyph color={th.textDim} /> : <FolderGlyph />} title={apart(placeName(x))} detail={onDisk(x.path, vols, home)} end={off(x)} />),
              <View key="+" style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 6, paddingHorizontal: 8, paddingVertical: 8 }}>
                {kind === 'home' ? null : [<LinkButton key="d" label={tr('backup.sheet.addFolder')} onClick={() => pick(false)} />, <LinkButton key="f" label={tr('backup.sheet.addFiles')} onClick={() => pick(true)} />]}
                <LinkButton label={tr('backup.sheet.addOutside')} onClick={outside} />
              </View>]}</Box>
            {places.length ? <Label dim size={12}>{tr('backup.sheet.outsideIs')}</Label> : null}
          </View>
        </View>
        <View style={{ gap: 14 }}>
          <View style={{ gap: 6 }}>
            <Caption>{tr('backup.sheet.not')}</Caption>
            <Box>{[...exclude.map((x) => <Row key={x} style={{ minHeight: 40, paddingHorizontal: 14, gap: 12 }}>
              <FolderGlyph color="#8e8e93" size={17} /><Label one style={{ flex: 1, minWidth: 0 }}>{apart(relName(x, list))}</Label>
              <Button small final={false} label={tr('backup.remove')} onClick={() => setExclude((l) => l.filter((y) => y !== x))} /></Row>),
            <Row key="+" style={{ paddingHorizontal: 12, paddingVertical: 10, gap: 8 }}>
              <TextInput value={typed} onChange={(v) => { setTyped(v); setErr(''); }} placeholder={tr('backup.excludePlaceholder')} style={{ flex: 1, minWidth: 0 }} onSubmit={outTyped} />
              {typed.trim() ? <Button final={false} label={tr('backup.add')} onClick={outTyped} />
                : <Button final={false} label={tr('backup.choose')} onClick={() => onPick({ title: tr('backup.pickExclude'), start: home, onPick: addOut })} />}
            </Row>]}</Box>
            <Label dim size={12}>{tr('backup.sheet.notHelp')}</Label>
          </View>
          {kind === 'code' ? <Note>{tr('backup.sheet.codeNote')}</Note> : null}
        </View>
      </Columns>
    </Sheet>
  );
}

export function RenameSheet({ st, cfg, area, job, onDone, onCancel }) {
  const old = jobOf(cfg, job);
  const [name, setName] = useState(jobName(old));
  const s = useSave(st);
  const go = () => {
    const n = name.trim();
    if (!old?.name && n === jobName(old)) { onDone(); return; }       // its own word, in the language of the day
    if (!validJobName(n)) { s.setError(tr('backup.sheet.badName')); return; }
    s.save((c) => putJob(c, job, { name: n }), { job, onDone });
  };
  return (
    <Sheet area={area} width={440} title={tr('backup.sheet.rename')} problem={s.error} onCancel={onCancel}
      foot={[<BigButton key="c" final={false} label={tr('backup.cancel')} onClick={onCancel} />, <BigButton key="s" primary final label={tr('backup.sheet.save')} onClick={go} />]}>
      <TextInput autoFocus value={name} onChange={setName} onSubmit={go} />
    </Sheet>
  );
}
