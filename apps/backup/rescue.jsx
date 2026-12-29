// rescue.jsx — backups that a disk brings and no job here makes, to restore them: of a computer that was lost or broken, or of this one before it was installed
// again (docs/BACKUP-KEYS.md 9). Choosing some makes a job that only restores (restoreOnly): lord-server never writes in that folder nor deletes anything of it,
// whoever asks, and that can't be taken back. To make new ones on that disk is another destination, whose folder is beside. What a folder says of itself is the disk's word; what opens it is what proves it.
import { useTheme, LockGlyph, Spinner, EmptyState, backup, t as tr } from '@lordos/sdk';
import { useEffect, useState } from 'react';
import { folderOwner, putJob, madeBy } from './model.js';
import { needsKey } from './keysmodel.js';
import { modeLine, keyErr } from './keys.jsx';
import { Note, Box, Pick, Sheet, BigButton, Working, LinkButton, Row, Label, DriveGlyph, apart, lastWas, count, destName, thrown } from './parts.jsx';

const x = (k, v) => tr(`backup.keys.rescue.${k}`, v);
export const rescueName = (f) => f.name || folderOwner(f.folder);
// How a set on a disk is opened, for a job that has no destination yet: what KeysAsk needs
const setOnDisk = (f) => (f.keys ? { computers: [], open: 0, ways: [], ...f.keys } : null);

export function RescueSheet({ st, cfg, vols, home, area, covered, onPick, onKeys, onDone, onCancel }) {
  const th = useTheme();
  const [more, setMore] = useState([]);                       // folders the person pointed at
  const [on, setOn] = useState(null);
  const [err, setErr] = useState('');
  const places = [...vols.filter((v) => v.external || v.removable || /^\/(run\/)?media\//.test(v.path)).map((v) => v.path), ...more];
  useEffect(() => { try { backup.keys.look(places); } catch (e) { setErr(keyErr(String(e?.message || e).replace(/^backup\.keys\./, '')) || thrown(e)); } }, [places.join('\n')]);
  const look = st?.look, list = look?.list || [], busy = !look || look.busy;
  const chosen = list.find((f) => `${f.path}|${f.folder}` === on) || (list.length === 1 ? list[0] : null);
  // the job that shows them in Restore. It copies nothing: by hand, and not of this computer yet
  const make = () => {
    const f = chosen;
    try {
      const old = backup.config({ jobs: true });
      const same = old.jobs.flatMap((j) => j.dests.map((d) => ({ job: j.id, d }))).find((o) => o.d.path === f.path && o.d.folder === f.folder);
      if (same) { onDone({ job: same.job, dest: same.d.id, pass: f.encrypted && !f.keys }); return; }
      const c = putJob(old, '', { name: rescueName(f), icon: 'home', sources: [''], exclude: [], dests: [{ path: f.path, folder: f.folder, include: null, interval: 'manual', at: null, restoreOnly: true, encrypt: !!f.encrypted, ...(f.keys ? { keys: f.keys.id } : null) }] });
      backup.configure(c);
      onDone({ ...madeBy(old, backup.config({ jobs: true })), pass: f.encrypted && !f.keys });
    } catch (e) { setErr(thrown(e)); }
  };
  const go = () => { if (!chosen) return; setErr(''); if (chosen.keys) onKeys({ what: 'open', disk: setOnDisk(chosen), path: chosen.path, folder: chosen.folder, then: make }); else make(); };
  return (
    <Sheet area={area} width={620} covered={covered} title={x('title')} sub={x('sub')} problem={err} onCancel={onCancel} left={busy && list.length ? <Working>{x('looking')}</Working> : null}
      foot={[<BigButton key="c" final={false} label={tr('backup.cancel')} onClick={onCancel} />, <BigButton key="s" primary final={!chosen?.keys} label={x('ok')} disabled={!chosen} onClick={go} />]}>
      {list.length ? <Box>{list.map((f) => {
        const id = `${f.path}|${f.folder}`;
        return (
          <Pick key={id} on={chosen === f} onClick={() => setOn(id)} title={apart(rescueName(f))} icon={f.encrypted ? <LockGlyph size={20} color={th.mode === 'dark' ? '#d3b8f8' : '#8a5cc7'} /> : <DriveGlyph on />}
            detail={[tr('backup.keys.rescue.on', { name: apart(destName(f.path, vols, home)) }), count('backup.count', f.count), lastWas(f.last),
              f.keys ? x('opens', { how: modeLine(f.keys.mode) }) : x(f.encrypted ? 'oldPass' : 'plain')].join(' · ')} />
        );
      })}</Box> : <EmptyState icon={busy ? <Spinner size={30} /> : <DriveGlyph />} title={x(busy ? 'looking' : 'none')} hint={busy ? '' : x('noneWhy')} />}
      <Row><LinkButton label={x('folder')} onClick={() => onPick({ title: x('folder'), start: '/media', onPick: ([p]) => p && setMore((m) => [...m.filter((q) => q !== p), p]) })} /></Row>
      {chosen?.keys ? <Note tone="busy">{x(needsKey(chosen.keys.mode) ? 'lostKey' : 'lostPass')}</Note> : null}
      <Label dim size={12}>{x('safe')}</Label>
    </Sheet>
  );
}
