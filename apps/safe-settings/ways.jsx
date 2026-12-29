// ways.jsx — "Keys and password": what is needed to open the safe, and each thing that opens it (docs/SAFE-SETTINGS.md 4).
import { useEffect, useState } from 'react';
import { View, Toggle, wm, getApp, useNarrow, safes, safeCan, watchKeys, safeParts, RecoveryDates, safeSettingsModel as S, t as tr } from '@lordos/sdk';
import { Card, Item, Choice, Note, Btn, T, Rest } from './ui.jsx';
import { wayName, halfway, opensNow } from './change.jsx';
import { addedOn, usedOn, asksPin, day } from './sheets.jsx';

// what a choice will do, before it is begun
function whatChanges(all, to) {
  const { add, remove, weaker } = S.planOf(all, to);
  return [...new Set(add.map((a) => `safes.cfg.will.add.${a.kind}`)), ...new Set(remove.map((w) => `safes.cfg.will.remove.${w.kind}`)), remove.length ? 'safes.cfg.will.last' : 'safes.cfg.will.files', weaker ? 'safes.cfg.will.weaker' : ''].filter(Boolean).map((k) => tr(k)).join(' ');
}

// The rows of the key that is plugged in: their ids. It says so by itself, without its PIN or a touch, where lord-server can ask it (sdk/safenative.js keyState `mine`);
// where it can't, that is asked once and no more
let tells = true;
function usePlugged(path, on) {
  const [mine, setMine] = useState([]), [turn, setTurn] = useState(0);
  useEffect(() => watchKeys(() => setTurn((n) => n + 1)), []);
  useEffect(() => {
    let live = true;
    setMine([]);
    if (on && tells && safeCan('keyState')) safes.keyState(path).then((r) => { if (Array.isArray(r?.mine)) { if (live) setMine(r.mine); } else if (r?.keys === 1) tells = false; }, () => {});
    return () => { live = false; };
  }, [path, on, turn]);
  return mine;
}

const line = (...l) => l.filter(Boolean).join(' · ');

export function Ways({ ctx, pick, onPick, locked, onSheet, modes, leave, onLeave, going, half, here, unread }) {
  const { all, info } = ctx, narrow = useNarrow(640);
  const { mode: now, unfinished } = S.modeOf(all), to = pick || now, both = now === 'both';
  const keys = S.keysOf(all), passwords = all.filter((w) => w.kind === 'password'), recovery = all.filter((w) => w.kind === 'recovery');
  const notice = S.pinNotice(ctx.path, all, leave), look = safeCan('rename');
  const doubtful = S.doubtful(all), bothAgain = () => onSheet({ kind: 'to', to: 'both' });
  const [error, setError] = useState('');
  const mine = usePlugged(ctx.path, here && !going && !pick && keys.length > 0), rows = S.keyRows(all);
  const choices = (
    <Card title={tr('safes.cfg.needed')}>
      {modes.map((m, i) => <Choice key={m} on={to === m} disabled={locked} was={pick && now === m ? tr('safes.cfg.now') : ''} title={tr(`safes.cfg.mode.${m}`)} sub={tr(`safes.cfg.mode.${m}.what`)} last={i === modes.length - 1}
        onClick={() => onPick(m === now ? null : m)} />)}
    </Card>
  );
  if (pick) return <>{choices}<Note title={tr('safes.cfg.will')}>{whatChanges(all, pick)}</Note><Note icon="paper" title={tr('safes.cfg.recovery.alone')}>{tr(pick === 'both' ? 'safes.cfg.recovery.aloneBoth' : 'safes.cfg.recovery.aloneWhy')}</Note></>;
  // out of Passwords: it is asked nothing, only that Passwords is unlocked
  const forget = () => { setError(''); safes.forget(ctx.path).then(ctx.reread, (e) => { if (e?.code !== 'cancelled') setError(safeParts.errText(e?.code)); }); };
  const kept = safeCan('keep') && getApp('passwords') && (now !== 'key' || info.kept);
  return <>
    {info.neededBoth && !going ? <Note warn title={tr('safes.cfg.lessNow')} actions={safeCan('begin') ? [<Btn key="a" primary label={tr('safes.cfg.lessNow.go')} disabled={locked} onClick={bothAgain} />] : undefined}>{tr('safes.cfg.lessNowWhy')}</Note> : null}
    {doubtful.length && !going ? <Note warn icon="usbkey" title={tr('safes.cfg.doubt', { key: wayName(doubtful[0]) })} actions={[<Btn key="a" primary label={tr('safes.cfg.doubt.go')} disabled={locked} onClick={bothAgain} />, ...(S.whyStays(all, doubtful[0].id) ? [] : [<Btn key="b" label={tr('safes.cfg.remove')} disabled={locked} onClick={() => onSheet({ kind: 'remove', way: doubtful[0] })} />])]}>{tr('safes.cfg.doubtWhy')}</Note> : null}
    {!going ? S.unsure(all).map((w) => <Note key={w.id} warn title={tr('safes.cfg.doubt', { key: wayName(w) })} actions={S.whyStays(all, w.id) ? undefined : [<Btn key="b" label={tr('safes.cfg.remove')} disabled={locked} onClick={() => onSheet({ kind: 'remove', way: w })} />]}>{tr('safes.cfg.doubtPlain')}</Note>) : null}
    {unfinished && !going && safeCan('begin') ? <Note warn title={tr('safes.cfg.unfinished')} actions={[<Btn key="a" primary label={tr('safes.cfg.finish')} disabled={locked} onClick={() => onSheet({ kind: 'to', to: 'both' })} />, <Btn key="b" label={tr('safes.cfg.undo')} disabled={locked} onClick={() => onSheet({ kind: 'undo' })} />]}>{opensNow(half || halfway(all), unread ? null : all)}</Note> : null}
    {notice && !going ? <Note warn icon="usbkey" title={tr('safes.cfg.hasPin', { key: wayName(notice) })} actions={[<Btn key="a" primary label={tr('safes.cfg.key.askPin')} disabled={locked} onClick={() => onSheet({ kind: 'pin', way: notice })} />, <Btn key="b" label={tr('safes.cfg.hasPin.leave')} onClick={() => onLeave(notice)} />]}>{tr('safes.cfg.hasPinWhy')}</Note> : null}
    {choices}
    <Card title={tr(both ? 'safes.cfg.opensBoth' : 'safes.cfg.opens')}>
      {/* where both are needed the password is one, joined to each key */}
      {both && !passwords.length ? <Item stack={narrow} icon="lock" title={tr('passwords.method.password')} sub={tr('safes.cfg.password.joined')}><Btn label={tr('safes.new.change')} disabled={locked} onClick={() => onSheet({ kind: 'password' })} /></Item> : null}
      {passwords.map((w) => (
        <Item key={w.id} stack={narrow} icon="lock" title={wayName(w)} sub={line(unfinished ? tr('safes.cfg.key.alone') : '', addedOn(w), usedOn(w))} last={!keys.length && w === passwords[passwords.length - 1]}>
          {look ? <Btn label={tr('safes.cfg.look')} onClick={() => onSheet({ kind: 'key', way: w })} /> : S.whyStays(all, w.id) ? null : <Btn label={tr('safes.cfg.remove')} disabled={locked} onClick={() => onSheet({ kind: 'remove', way: w })} />}
          <Btn label={tr('safes.new.change')} disabled={locked} onClick={() => onSheet({ kind: 'password', way: w })} />
        </Item>
      ))}
      {rows.map(({ way: w, alone }, i) => (
        <Item key={w.id} stack={narrow} icon="usbkey" title={wayName(w)} last={i === rows.length - 1}
          sub={w.back ? tr('safes.cfg.key.back') : line(unfinished && (alone || w.kind === 'key') ? tr('safes.cfg.key.alone') : '', addedOn(alone || w), asksPin(w), usedOn({ used: Math.max(w.used || 0, alone?.used || 0) }), mine.includes(w.id) || mine.includes(alone?.id) ? tr('safes.cfg.key.now') : '')}>
          {w.hasPin && w.pin === false && w !== notice && !alone ? <Btn label={tr('safes.cfg.key.askPin')} disabled={locked} onClick={() => onSheet({ kind: 'pin', way: w })} /> : null}
          <Btn label={tr('safes.cfg.look')} onClick={() => onSheet({ kind: 'key', way: w })} />
        </Item>
      ))}
    </Card>
    <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 8 }}>
      <Btn label={tr(keys.length ? 'safes.cfg.addKey' : 'safes.ways.addKey')} disabled={locked} onClick={() => onSheet({ kind: both ? 'moreKeys' : keys.length ? 'addKey' : 'firstKey' })} />
      {passwords.length || both ? null : <Btn label={tr('safes.ways.addPassword')} disabled={locked} onClick={() => onSheet({ kind: 'firstPassword' })} />}
    </View>
    {recovery.length ? <Card title={tr('passwords.method.recovery')}>
      <Item stack icon="paper" title={tr('safes.cfg.recovery.sub')} last
        sub={<RecoveryDates rows={[[tr('safes.cfg.recovery.made'), recovery[0].added ? day(recovery[0].added) : tr('safes.cfg.addedElsewhere')], [tr('safes.cfg.recovery.tried'), !safeCan('tryWay') ? '' : info.recoveryChecked ? day(info.recoveryChecked) : tr('safes.cfg.recovery.untried')]]} />}>
        {safeCan('tryWay') ? <Btn label={tr('safes.cfg.check')} disabled={locked} onClick={() => onSheet({ kind: 'check' })} /> : null}
        <Btn label={tr('safes.cfg.recovery.new')} disabled={locked} onClick={() => onSheet({ kind: 'recovery' })} />
      </Item>
    </Card> : null}
    {S.oneKeyOnly(all) ? <Note warn icon="usbkey" title={tr('safes.cfg.oneKey')}>{tr('safes.cfg.oneKeyWhy')}</Note> : null}
    {kept ? <Card><Item icon="key" title={tr('safes.cfg.keep')} sub={tr(both ? 'safes.cfg.keep.both' : 'safes.cfg.keptWhy')} last>{((c) => (locked ? <Rest>{c}</Rest> : c))(<Toggle on={!!info.kept} focusable={!locked} accessibilityLabel={tr('safes.cfg.keep')} onChange={(v) => { if (locked) return; if (v) onSheet({ kind: 'keep' }); else forget(); }} />)}</Item></Card>
      : info.kept && getApp('passwords') ? <Card><Item icon="key" stack={narrow} title={tr('safes.cfg.kept')} sub={tr('safes.cfg.keptWhy')} last><Btn label={tr('safes.cfg.openPasswords')} onClick={() => wm.open('passwords')} /></Item></Card> : null}
    <safeParts.Problem>{error}</safeParts.Problem>
    <T s={12} dim>{tr('safes.cfg.asks')}</T>
  </>;
}
