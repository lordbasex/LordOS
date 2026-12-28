// foundsheet.jsx — the backups on a destination's disk that no job here makes (docs/BACKUP-JOBS.md 16.3): of a job that was
// removed, of a list of jobs that was damaged, of another computer. The destination can go on with one of them, and then they
// are what Restore shows. What a folder says of itself is the disk's word: whose they are is the person's to decide.
import { useTheme, LockGlyph, t as tr } from '@lordos/sdk';
import { useState } from 'react';
import { jobOf, statusOf, foundAt, folderOwner, putDest } from './model.js';
import { Note, Box, Pick, Sheet, BigButton, Working, FolderGlyph, useSave, apart, when, count, destName } from './parts.jsx';

export function FoundSheet({ st, cfg, vols, home, area, job: id, dest, onDone, onCancel }) {
  const th = useTheme();
  const c = jobOf(cfg, id)?.dests.find((d) => d.id === dest);
  const [pick, setPick] = useState(null);                     // the folder; '' its own; null what it has now
  const s = useSave(st, (x) => jobOf(x, id)?.dests.find((d) => d.id === dest));
  if (!c) return null;
  const list = foundAt(st, dest), d = statusOf(st, id, dest), name = apart(destName(c.path, vols, home));
  const now = c.folder || '', on = pick ?? now, chosen = list.find((f) => f.folder === on);
  const go = () => s.save((x) => putDest(x, id, dest, { folder: on }), { job: id, asked: [{ path: c.path, source: false }], onDone: () => onDone(!!chosen?.encrypted) });
  return (
    <Sheet area={area} width={620} title={tr('backup.found.title', { name })} sub={tr('backup.found.sheetSub')} problem={s.error} onCancel={onCancel}
      left={s.busy ? <Working>{tr('backup.sheet.looking')}</Working> : null}
      foot={[<BigButton key="c" final={false} label={tr('backup.cancel')} onClick={onCancel} />,
        <BigButton key="s" primary final label={tr('backup.found.use')} disabled={s.busy || on === now} onClick={go} />]}>
      <Box>{[
        <Pick key="now" on={on === now} onClick={() => setPick(null)} icon={<FolderGlyph />} title={tr('backup.found.now')} detail={d?.count > 0 ? count('backup.count', d.count) : tr('backup.card.noneYet')} />,
        now ? <Pick key="own" on={on === ''} onClick={() => setPick('')} icon={<FolderGlyph />} title={tr('backup.found.own')} /> : null,
        ...list.map((f) => (
          <Pick key={f.folder} on={on === f.folder} onClick={() => setPick(f.folder)} title={apart(f.name || folderOwner(f.folder))}
            icon={f.encrypted ? <LockGlyph size={20} color={th.mode === 'dark' ? '#d3b8f8' : '#8a5cc7'} /> : <FolderGlyph />}
            detail={[f.name ? apart(folderOwner(f.folder)) : '', count('backup.count', f.count), tr('backup.found.last', { when: when(f.last) })].filter(Boolean).join(' · ')} />
        )),
      ]}</Box>
      {chosen ? <Note tone={chosen.encrypted ? 'busy' : 'warn'}>{tr(chosen.encrypted ? 'backup.found.enc' : 'backup.found.open')}</Note> : null}
      {on !== now ? <Note>{tr('backup.found.adds')}</Note> : null}
    </Sheet>
  );
}
