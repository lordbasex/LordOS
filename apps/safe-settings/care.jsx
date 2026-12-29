// care.jsx — "Copies and care": whether Backups has it, and which copies open with what opened it before (docs/SAFE-SETTINGS.md 10).
import { useMemo } from 'react';
import { backup, useBackup, getApp, wm, formatDate, formatTime, fs, useNarrow, safeCan, safeSettingsModel, t as tr } from '@lordos/sdk';
import { Card, Item, Note, Btn, T } from './ui.jsx';
import { day } from './sheets.jsx';

const { copiesOf } = safeSettingsModel;

// What Backups knows of it: safesettingsmodel.js copiesOf, for every destination of every job
export function copyOf(path, info, st, api = backup) {
  const home = fs.home(), rel = path.startsWith(`${home}/`) ? path.slice(home.length + 1) : '';
  const changed = Math.max(0, ...(info?.ways || []).map((w) => w.added || 0));
  let jobs = null, now = null;
  if (Array.isArray(st?.jobs)) {
    jobs = api.config?.({ jobs: true })?.jobs;
    if (!jobs) return { state: 'reading' };                 // its settings aren't known yet
    now = (j, d) => st.jobs.find((x) => x.id === j.id)?.dests.find((x) => x.id === d.id) || { available: null };
  } else {
    const cfg = api.config?.() || {};
    jobs = [{ sources: [''], exclude: cfg.exclude || [], dests: cfg.dest ? [{}] : [] }];
    now = () => ({ checking: st?.checking, available: st?.destAvailable });
  }
  const at = (a) => (a.job === undefined ? [] : [a]);
  const c = copiesOf({ rel, jobs, now, sets: st?.keySets, list: (a) => api.list(...at(a)), ls: (id, dir, a) => api.ls(id, dir, ...at(a)), changed, partial: ['damaged', 'newer'].includes(st?.settings) });
  return { ...c, before: c.before ? changed : 0 };
}

export function Care({ ctx, open, locked, gone, onCloseSafe, closing, onSheet }) {
  const st = useBackup(), narrow = useNarrow(640);
  const c = useMemo(() => (getApp('backup') ? copyOf(ctx.path, ctx.info, st) : { state: 'none' }), [ctx.path, ctx.info, st]);
  const when = c.time ? new Date(c.time * 1000) : null;
  return <>
    <Card title={tr('safes.cfg.copies')}>
      <Item icon="copies" stack={narrow} title={tr(`safes.cfg.copies.${c.state}`)} last
        sub={when ? tr('safes.cfg.copies.last', { date: formatDate(when, 'numeric'), time: formatTime(when) }) : c.state === 'reading' ? '' : tr(c.state === 'unknown' ? (c.why === 'locked' ? 'safes.cfg.copies.lockedWhy' : 'safes.cfg.copies.unknownWhy') : 'safes.cfg.copies.closed')}>
        {getApp('backup') ? <Btn label={tr('safes.cfg.copies.open')} onClick={() => wm.open('backup')} /> : null}
      </Item>
    </Card>
    {c.before ? <Note icon="copies" title={tr('safes.cfg.copies.old')}>{tr('safes.cfg.copies.oldWhy', { date: day(c.before) })}</Note> : null}
    {safeCan('check') || safeCan('renew') ? <Card title={tr('safes.cfg.care.title')}>
      {safeCan('check') ? <Item icon="care" stack={narrow} title={tr('safes.cfg.look.title')} last={!safeCan('renew')} sub={[tr('safes.cfg.look.each'), ctx.info?.checked ? tr('safes.cfg.look.last', { date: day(ctx.info.checked), time: formatTime(new Date(ctx.info.checked)) }) : ''].filter(Boolean).join(' ')}>
        <Btn label={tr('safes.cfg.look.now')} disabled={open || gone} onClick={() => onSheet({ kind: 'look' })} />
      </Item> : null}
      {safeCan('renew') ? <Item icon="lock" stack={narrow} title={tr('safes.cfg.renew.title')} sub={tr('safes.cfg.renew.why')} last><Btn label={tr('safes.cfg.renew.make')} disabled={open || locked} onClick={() => onSheet({ kind: 'renew' })} /></Item> : null}
    </Card> : null}
    {open && (safeCan('check') || safeCan('renew')) ? <Note icon="lock" actions={<Btn label={tr('safes.cfg.closeNow')} disabled={closing} onClick={onCloseSafe} />}>{tr('safes.cfg.care.openWhy')}</Note> : null}
    {safeCan('renew') ? null : <T s={12} dim>{tr('safes.cfg.copies.lost')}</T>}
  </>;
}
