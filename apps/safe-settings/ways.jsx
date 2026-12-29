// ways.jsx — "Keys and password": what is needed to open the safe, and each thing that opens it (docs/SAFE-SETTINGS.md 4).
import { View, wm, getApp, useNarrow, safeSettingsModel as S, t as tr } from '@lordos/sdk';
import { Card, Item, Choice, Note, Btn, T } from './ui.jsx';
import { wayName } from './change.jsx';
import { addedOn } from './sheets.jsx';

// what a choice will do, before it is begun
function whatChanges(all, to) {
  const { add, remove, weaker } = S.planOf(all, to);
  return [...new Set(add.map((a) => `safes.cfg.will.add.${a.kind}`)), ...new Set(remove.map((w) => `safes.cfg.will.remove.${w.kind}`)), remove.length ? 'safes.cfg.will.last' : 'safes.cfg.will.files', weaker ? 'safes.cfg.will.weaker' : ''].filter(Boolean).map((k) => tr(k)).join(' ');
}

export function Ways({ ctx, pick, onPick, locked, onSheet, modes }) {
  const { all, info } = ctx, narrow = useNarrow(640);
  const now = S.modeOf(all).mode, to = pick || now;
  const keys = S.keysOf(all), passwords = all.filter((w) => w.kind === 'password'), recovery = all.filter((w) => w.kind === 'recovery');
  const choices = (
    <Card title={tr('safes.cfg.needed')}>
      {modes.map((m, i) => <Choice key={m} on={to === m} disabled={locked} was={pick && now === m ? tr('safes.cfg.now') : ''} title={tr(`safes.cfg.mode.${m}`)} sub={tr(`safes.cfg.mode.${m}.what`)} last={i === modes.length - 1}
        onClick={() => onPick(m === now ? null : m)} />)}
    </Card>
  );
  if (pick) return <>{choices}<Note title={tr('safes.cfg.will')}>{whatChanges(all, pick)}</Note><Note icon="paper" title={tr('safes.cfg.recovery.alone')}>{tr('safes.cfg.recovery.aloneWhy')}</Note></>;
  return <>
    {choices}
    <Card title={tr('safes.cfg.opens')}>
      {passwords.map((w) => (
        <Item key={w.id} stack={narrow} icon="lock" title={wayName(w)} sub={addedOn(w)}>
          {S.whyStays(all, w.id) ? null : <Btn label={tr('safes.cfg.remove')} disabled={locked} onClick={() => onSheet({ kind: 'remove', way: w })} />}
          <Btn label={tr('safes.new.change')} disabled={locked} onClick={() => onSheet({ kind: 'password', way: w })} />
        </Item>
      ))}
      {keys.map((w) => <Item key={w.id} icon="usbkey" title={wayName(w)} sub={addedOn(w)}><Btn label={tr('safes.cfg.look')} onClick={() => onSheet({ kind: 'key', way: w })} /></Item>)}
      {recovery.map((w) => <Item key={w.id} stack={narrow} icon="paper" title={wayName(w)} sub={tr('safes.cfg.recovery.sub')} last><Btn label={tr('safes.ways.replace')} disabled={locked} onClick={() => onSheet({ kind: 'recovery' })} /></Item>)}
    </Card>
    <View style={{ flexDirection: 'row', flexWrap: 'wrap', gap: 8 }}>
      <Btn label={tr(keys.length ? 'safes.cfg.addKey' : 'safes.ways.addKey')} disabled={locked} onClick={() => onSheet({ kind: keys.length ? 'addKey' : 'firstKey' })} />
      {passwords.length ? null : <Btn label={tr('safes.ways.addPassword')} disabled={locked} onClick={() => onSheet({ kind: 'firstPassword' })} />}
    </View>
    {S.oneKeyOnly(all) ? <Note warn icon="usbkey" title={tr('safes.cfg.oneKey')}>{tr('safes.cfg.oneKeyWhy')}</Note> : null}
    {info.kept && getApp('passwords') ? <Card><Item icon="key" stack={narrow} title={tr('safes.cfg.kept')} sub={tr('safes.cfg.keptWhy')} last><Btn label={tr('safes.cfg.openPasswords')} onClick={() => wm.open('passwords')} /></Item></Card> : null}
    <T s={12} dim>{tr('safes.cfg.asks')}</T>
  </>;
}
