// destsheet.jsx — a destination of a job: where, how often, what of the job goes there and, for a new one, how it is
// protected. It is saved with one lord.backup.configure; lord-server looks at the new place without holding the desktop, and
// until it says yes the sheet stays open with everything as it was typed. draft: a new job (jobsheet.jsx) saved with it.
import { View, Button, Segmented, TextInput, DenyView, usePassword, backup, formatBytes, t as tr } from '@lordos/sdk';
import { useEffect, useMemo, useRef, useState } from 'react';
import { jobOf, statusOf, putJob, putDest, dropDest, takeBack, includeOf, keepMarks, parseAt, totalOf, isPlace, relOf, LIMITS } from './model.js';
import { Row, Label, Caption, Note, Box, Pick, LinkButton, Card, Columns, Sheet, BigButton, twoColumns, Working, FolderGlyph, DriveGlyph, useSave, jobName, destName, apart, errText, thrown, listOf } from './parts.jsx';
import { NewPass, passProblem, sendPass } from './protect.jsx';
import * as K from './keysmodel.js';
import { modeLine } from './keys.jsx';
import { Tree, useSizes, totalText } from './tree.jsx';

const bare = (p) => (p.length > 1 ? p.replace(/\/+$/, '') || '/' : p);      // a folder's path without the / at its end
const NO_LINKS = ['vfat', 'exfat', 'msdos', 'ntfs', 'ntfs3', 'fuseblk'];

export function DestSheet({ st, cfg, vols, home, area, job, dest, draft, enc, beside, covered, onPick, onAsk, onKeys, onBack, onDone, onCancel }) {
  const owner = draft || jobOf(cfg, job) || { sources: [], exclude: [], dests: [], name: '' };
  const old = dest ? owner.dests.find((d) => d.id === dest) || null : null;
  const rels = owner.sources.map(relOf);
  const kept = draft?.dest || old;                            // what was chosen already (the way back from the first sheet)
  const [path, setPath] = useState(kept?.path || beside?.path || '');
  const [other, setOther] = useState(kept && !vols.some((v) => v.path === kept.path) ? kept.path : beside && !vols.some((v) => v.path === beside.path) ? beside.path : '');
  const [typing, setTyping] = useState(null);
  const [every, setEvery] = useState(kept?.interval || 'daily');
  const [at, setAt] = useState(kept?.at || '');
  const [some, setSome] = useState(!!kept?.include);
  const [marks, setMarks] = useState(kept?.include ? keepMarks(kept.include, rels) : []);
  const [secret, setSecret] = useState(!!enc);
  const a = usePassword(), b = usePassword();
  const keyed = backup.keys.available(), mine = K.ownSet(st);     // how encrypted backups open: with a key set. Without one yet, it is made first
  const [err, setErr] = useState('');
  const [opening, setOpening] = useState(null);               // the destination whose passphrase is being set up
  const s = useSave(st, old ? (c) => jobOf(c, job)?.dests.find((d) => d.id === dest) : null);
  // what this sheet has made, by its ids: { job, dest, newJob } (model.js madeBy); set only by a configure that went well.
  // A sheet goes on with it, or takes it back, and touches no other destination: not one with the same path either
  const made = useRef(draft?.made || null);
  const [shown, setShown] = useState([]);
  const want = useMemo(() => [...new Set(some ? [...marks, ...shown] : rels)], [some, marks, shown]);
  const sizes = useSizes(home, want, owner.sources);

  const jobId = job || draft?.job || s.job || '';
  const live = jobOf(cfg, jobId);
  const own = (id) => id === dest || id === made.current?.dest;
  const taken = (p) => (live || owner).dests?.some((d) => bare(d.path) === bare(p) && !own(d.id));
  // the passphrase's answer
  const u = opening && statusOf(st, opening.job, opening.dest)?.unlock;
  useEffect(() => {
    if (!opening || !u?.done) return;
    setOpening(null);
    if (u.ok) onDone(draft ? opening.job : ''); else setErr(errText(u.error));
  }, [u?.done, u?.ok, u?.error]);

  const near = beside && bare(path) === bare(beside.path) ? beside : null;      // on the disk of backups that are only restored
  const go = (made_) => {
    const set = (typeof made_ === 'string' && made_) || mine?.id || '';
    setErr('');
    const time = every === 'daily' || every === 'weekly' ? parseAt(at) : null;
    const inc = some ? includeOf(marks, rels) : null;
    const bad = !path ? tr('backup.sheet.noPlace') : taken(path) ? tr('backup.sheet.taken') : time === undefined ? tr('backup.sheet.badTime') : inc && !inc.length ? tr('backup.sheet.noMarks')
      : inc && inc.length > LIMITS.marks ? tr('backup.sheet.manyMarks') : secret && !keyed ? passProblem(a, b) : '';
    if (bad) { setErr(bad); return; }
    if (secret && keyed && !old && !set) { onKeys(near?.keys ? { what: 'join', set: K.setById(st, near.keys), job: near.job, dest: near.dest, then: (id) => go(id || near.keys) } : { what: 'make', then: (id) => go(id) }); return; }
    const change = (c) => {
      const id = jobId && jobOf(c, jobId) ? jobId : '';
      const d = { path, include: inc, interval: every, at: time, ...(old ? {} : { encrypt: secret, ...(secret && keyed ? { keys: set } : null) }) };
      if (!id) return putJob(c, '', { name: draft.name, icon: draft.icon, sources: draft.sources, exclude: draft.exclude, dests: [d] });
      const k = draft ? putJob(c, id, { name: draft.name, icon: draft.icon, sources: draft.sources, exclude: draft.exclude }) : c;
      return putDest(k, id, dest || jobOf(c, id).dests.find((x) => x.id === made.current?.dest)?.id || '', d);       // (refused: it is gone, and this is a new one)
    };
    s.save(change, {
      job: jobId && live ? jobId : '',
      asked: [...(!old || old.path !== path ? [{ path, source: false }] : []), ...(draft ? draft.sources.map((x) => ({ path: isPlace(x) ? x.path : x, source: true })) : [])],
      onMade: (m) => { if (!old && (m.dest || m.newJob)) made.current = { ...m, newJob: m.newJob || !!made.current?.newJob }; },
      onDone: (id) => {
        if (!secret || old || keyed) { onDone(draft ? id : ''); return; }
        const where = { job: id, dest: made.current?.dest || '' };
        if (!where.dest) { setErr(errText('backup.noSuchJob')); return; }
        const no = sendPass(a, b, where);
        if (no) setErr(no); else setOpening(where);
      },
    });
  };
  // what this sheet had made before it is left halfway (a wrong passphrase, one of the folders refused) goes with it
  const cancel = () => {
    if (!old && made.current) {
      try {
        const c = takeBack(backup.config({ jobs: true }), made.current);
        if (c) backup.configure(c);
      } catch (e) { /* it stays, and the page shows it */ }
    }
    onCancel();
  };

  const pieces = old ? K.hasKeys(old, statusOf(st, job, dest)) : secret && keyed;      // what didn't change isn't copied again, whatever the disk's format
  const format = (v) => [NO_LINKS.includes(v.fs) && !pieces ? tr('backup.sheet.noLinks') : '', v.fs === 'exfat' ? tr('backup.sheet.exfat') : ''].filter(Boolean).join('\n') || null;
  const vol = vols.find((v) => path === v.path || path.startsWith(`${v.path}/`));
  const total = totalOf(some ? marks : rels, sizes);
  const free = vol?.free;
  const fits = total && free > 0 ? (total.size > free ? 'no' : total.more ? '' : 'yes') : '';
  const wide = twoColumns(area);
  const usePath = (p) => { const q = bare(p.startsWith('~') ? home + p.slice(1) : p); if (taken(q)) { setErr(tr('backup.sheet.taken')); return; } setErr(''); setPath(q); if (!vols.some((v) => v.path === q)) setOther(q); setTyping(null); };
  const busy = s.busy || !!opening;
  const names = (live || owner).dests?.filter((d) => !own(d.id)).map((d) => apart(destName(d.path, vols, home))) || [];
  const title = old ? tr('backup.sheet.editDest', { name: apart(destName(old.path, vols, home)) }) : tr(draft ? 'backup.sheet.firstDest' : 'backup.sheet.addDest', { name: apart(jobName(owner)) });
  const ask = () => onAsk({ title: tr('backup.removeDest.title', { name: apart(destName(old.path, vols, home)) }), detail: tr('backup.removeDest.body'), ok: tr('backup.removeDest.ok'),
    run: () => { try { backup.configure(dropDest(backup.config({ jobs: true }), job, dest)); } catch (e) { setErr(thrown(e)); return; } onDone(''); } });      // (said here: the page is behind)
  const problem = err || s.error;

  const where = (
    <View key="w" style={{ gap: 6 }}>
      <Caption>{tr('backup.sheet.where')}</Caption>
      <Box>{[...vols.map((v) => (
        <Pick key={v.path} disabled={taken(v.path)} on={path === v.path} onClick={() => { setErr(''); setPath(v.path); }} icon={<DriveGlyph />} title={v.name || v.path}
          detail={taken(v.path) ? tr('backup.sheet.taken') : [tr('backup.free', { free: formatBytes(v.free || 0), total: formatBytes(v.total || 0) }), v.fixed ? tr('backup.sheet.fixed') : ''].filter(Boolean).join(' · ')}
          warn={v.homeDisk ? tr('backup.sheet.sameDisk') : format(v)} />
      )),
      other ? <Pick key={other} on={path === other} onClick={() => { setErr(''); setPath(other); }} icon={<FolderGlyph />} title={apart(destName(other, vols, home))} detail={apart(other)} /> : null,
      !vols.length && !other ? <Row key="0" style={{ minHeight: 44, paddingHorizontal: 14 }}><Label dim size={12}>{tr('backup.sheet.noDisks')}</Label></Row> : null,
      typing === null ? (
        <View key="+" style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 4, padding: 8 }}>
          <LinkButton label={tr('backup.sheet.otherFolder')} onClick={() => onPick({ title: tr('backup.pickDest'), start: path || '', computer: true, onPick: ([p]) => usePath(p) })} />
          <LinkButton label={tr('backup.typePath')} onClick={() => setTyping('')} />
        </View>
      ) : (
        <Row key="+" style={{ padding: 10, gap: 8 }}>
          <TextInput autoFocus value={typing} onChange={setTyping} placeholder={tr('backup.sheet.pathHint')} style={{ flex: 1, minWidth: 0 }} onSubmit={() => typing.trim() && usePath(typing.trim())} />
          <Button final={false} label={tr('backup.sheet.usePath')} onClick={() => typing.trim() && usePath(typing.trim())} />
        </Row>
      )]}</Box>
      {vol?.fixed && (!old || path !== old.path) ? <Note tone="busy">{tr('backup.sheet.onlyOurs')}</Note> : null}
      {near ? <Note tone="busy">{tr('backup.keys.rescue.beside', { name: apart(near.name) })}</Note> : null}
      {old && path !== old.path ? <Note tone="warn">{tr('backup.sheet.moved', { name: apart(destName(old.path, vols, home)) })}</Note> : null}
    </View>
  );
  const times = every === 'daily' || every === 'weekly';
  const often = (
    <View key="e" style={{ gap: 6 }}>
      <Caption>{tr('backup.sheet.every')}</Caption>
      <Segmented appearance="neutral" fill value={every} onChange={setEvery} options={['hourly', 'daily', 'weekly', 'manual'].map((k) => [k, tr(`backup.sheet.${k}`)])} />
      {times ? (
        <Row style={{ gap: 8 }}>
          <Label dim>{tr('backup.sheet.at')}</Label>
          <TextInput value={at} onChange={(v) => { setAt(v); setErr(''); }} placeholder="03:00" style={{ width: 76 }} />
          <Label dim size={12} style={{ flex: 1, minWidth: 0 }}>{tr('backup.sheet.atHelp')}</Label>
        </Row>
      ) : null}
    </View>
  );
  const lock = old ? null : (
    <DenyView key="p" handsDeny="never" handsSurface="backup-pass" style={{ gap: 6 }}>
      <Caption>{tr('backup.protect.title')}</Caption>
      <Columns cols={area.w >= 600 ? 2 : 1} gap={10}>
        <Card style={{ flex: area.w >= 600 ? 1 : undefined }} on={!secret} onClick={() => { setSecret(false); setErr(''); }} title={tr(keyed ? 'backup.sheet.plain' : 'backup.protect.open')} detail={tr('backup.sheet.openIs')} />
        <Card style={{ flex: area.w >= 600 ? 1 : undefined }} on={secret} onClick={() => setSecret(true)} title={tr(keyed ? 'backup.sheet.crypt' : 'backup.protect.withPass')} detail={keyed ? mine ? tr('backup.keys.move.aloneOwn', { how: modeLine(mine.mode) }) : tr('backup.sheet.cryptIs') : tr('backup.sheet.passIs')} />
      </Columns>
      {secret && !keyed ? <NewPass a={a} b={b} onSubmit={go} /> : null}
    </DenyView>
  );
  const what = (
    <View key="t" style={{ gap: 8 }}>
      <Caption>{tr('backup.sheet.whatHere')}</Caption>
      <View style={{ alignItems: 'flex-start' }}><Segmented appearance="neutral" value={some ? 'some' : 'all'} onChange={(v) => { setSome(v === 'some'); setErr(''); }} options={[['all', tr('backup.sheet.all')], ['some', tr('backup.sheet.some')]]} /></View>
      {some ? <Tree home={home} sources={owner.sources} exclude={owner.exclude} marks={marks} onMarks={setMarks} sizes={sizes} onShown={setShown} onError={setErr} />
        : <Label dim size={12}>{tr('backup.sheet.allIs')}</Label>}
      <Row style={{ gap: 12 }}>
        <Label weight={600} style={{ flex: 1, minWidth: 0 }}>{some && !marks.length ? tr('backup.sheet.noneYet') : total ? tr(some ? 'backup.sheet.chose' : 'backup.sheet.takes', { size: totalText(total) }) : tr('backup.sheet.measuring')}</Label>
        {fits ? <Label size={12} dim={fits === 'yes'} style={fits === 'no' ? { color: '#e5534b' } : null}>{tr(fits === 'yes' ? 'backup.sheet.fits' : 'backup.sheet.noRoom', { name: apart(vol.name || vol.path), free: formatBytes(free) })}</Label> : null}
      </Row>
      {some ? <Label dim size={12}>{tr('backup.sheet.someIs')}</Label> : null}
    </View>
  );
  return (
    <Sheet area={area} width={wide ? 900 : 620} covered={covered} title={title} problem={problem} onCancel={cancel}
      sub={draft ? tr('backup.sheet.firstDestSub') : names.length ? tr('backup.sheet.besides', { list: listOf(names) }) : ''}
      left={busy ? <Working>{tr(opening ? 'backup.pass.working' : 'backup.sheet.looking')}</Working> : old ? <BigButton final={false} destructive label={tr('backup.removeDest.menu')} onClick={ask} />
        : draft ? <BigButton final={false} label={tr('backup.sheet.back')} onClick={() => onBack({ ...draft, job: jobId, made: made.current, dest: { path, include: some ? marks : null, interval: every, at } })} /> : null}
      foot={[<BigButton key="c" final={false} label={tr('backup.cancel')} onClick={cancel} />,
        <BigButton key="s" primary final={!secret || !!mine || !keyed} label={tr(secret && keyed && !mine ? 'backup.keys.ok.make' : old ? 'backup.sheet.save' : draft ? 'backup.sheet.create' : 'backup.sheet.add')} disabled={busy} onClick={() => go()} />]}>
      {wide ? (
        <View style={{ flexDirection: 'row', gap: 22, alignItems: 'flex-start' }}>
          <View style={{ flexGrow: 9, flexShrink: 1, flexBasis: 0, minWidth: 0, gap: 16 }}>{where}{often}</View>
          <View style={{ flexGrow: 11, flexShrink: 1, flexBasis: 0, minWidth: 0, gap: 16 }}>{what}{lock}</View>
        </View>
      ) : [where, often, what, lock]}
    </Sheet>
  );
}
