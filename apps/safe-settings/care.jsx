// care.jsx — "Copies and care": whether Backups has it, and which copies open with what opened it before (docs/SAFE-SETTINGS.md 10).
import { useMemo } from 'react';
import { backup, useBackup, getApp, wm, formatDate, formatTime, fs, useNarrow, safeCan, safeSettingsModel as S, t as tr } from '@lordos/sdk';
import { Card, Item, Note, Btn, T } from './ui.jsx';
import { day } from './sheets.jsx';

// What Backups knows of it: { state: 'none' (no destination) | 'outside' (not in what is copied) | 'reading' | 'away' (its disk isn't there) | 'never' | 'copied', time, before }
export function copyOf(path, info, st, api = backup) {
  const cfg = api.config?.() || {};
  const home = fs.home();
  if (!cfg.dest) return { state: 'none' };
  const rel = path.startsWith(`${home}/`) ? path.slice(home.length + 1) : '';
  if (!rel || (cfg.exclude || []).some((x) => rel === x || rel.startsWith(`${x}/`))) return { state: 'outside' };
  if (st?.checking) return { state: 'reading' };
  if (st?.destAvailable === false) return { state: 'away' };
  const name = fs.basename(rel), dir = rel.includes('/') ? rel.slice(0, rel.lastIndexOf('/')) : '';
  const snaps = [...(api.list?.() || [])].sort((a, b) => b.time - a.time);
  const listed = (id) => { try { return api.ls(id, dir); } catch (e) { return []; } };
  const last = S.lastCopy(snaps, name, listed);
  if (last === undefined) return { state: 'reading' };
  // a copy from before the newest thing that opens it was added: it still opens with what opened it then
  const newest = Math.max(0, ...(info?.ways || []).map((w) => w.added || 0));
  const before = newest ? S.lastCopy(snaps.filter((s) => s.time * 1000 < newest), name, listed) : null;
  return last ? { state: 'copied', time: last.time, before: before ? newest : 0 } : { state: 'never' };
}

export function Care({ ctx, open, locked, onCloseSafe, closing, onSheet }) {
  const st = useBackup(), narrow = useNarrow(640);
  const c = useMemo(() => (getApp('backup') ? copyOf(ctx.path, ctx.info, st) : { state: 'none' }), [ctx.path, ctx.info, st]);
  const when = c.time ? new Date(c.time * 1000) : null;
  return <>
    <Card title={tr('safes.cfg.copies')}>
      <Item icon="copies" stack={narrow} title={tr(`safes.cfg.copies.${c.state}`)} last
        sub={when ? tr('safes.cfg.copies.last', { date: formatDate(when, 'numeric'), time: formatTime(when) }) : c.state === 'reading' ? '' : tr('safes.cfg.copies.closed')}>
        {getApp('backup') ? <Btn label={tr('safes.cfg.copies.open')} onClick={() => wm.open('backup')} /> : null}
      </Item>
    </Card>
    {c.before ? <Note icon="copies" title={tr('safes.cfg.copies.old')}>{tr('safes.cfg.copies.oldWhy', { date: day(c.before) })}</Note> : null}
    {safeCan('check') || safeCan('renew') ? <Card title={tr('safes.cfg.care.title')}>
      {safeCan('check') ? <Item icon="care" stack={narrow} title={tr('safes.cfg.look.title')} last={!safeCan('renew')} sub={[tr('safes.cfg.look.each'), ctx.info?.checked ? tr('safes.cfg.look.last', { date: day(ctx.info.checked), time: formatTime(new Date(ctx.info.checked)) }) : ''].filter(Boolean).join(' ')}>
        <Btn label={tr('safes.cfg.look.now')} disabled={open} onClick={() => onSheet({ kind: 'look' })} />
      </Item> : null}
      {safeCan('renew') ? <Item icon="lock" stack={narrow} title={tr('safes.cfg.renew.title')} sub={tr('safes.cfg.renew.why')} last><Btn label={tr('safes.cfg.renew.make')} disabled={open || locked} onClick={() => onSheet({ kind: 'renew' })} /></Item> : null}
    </Card> : null}
    {open && (safeCan('check') || safeCan('renew')) ? <Note icon="lock" actions={<Btn label={tr('safes.cfg.closeNow')} disabled={closing} onClick={onCloseSafe} />}>{tr('safes.cfg.care.openWhy')}</Note> : null}
    {safeCan('renew') ? null : <T s={12} dim>{tr('safes.cfg.copies.lost')}</T>}
  </>;
}
