// closing.jsx — "When it closes" (docs/SAFE-SETTINGS.md 8). The draft is the window's: nothing changes until Save.
import { Toggle, Dropdown, useNarrow, safeModel as M, t as tr } from '@lordos/sdk';
import { Card, Item, Note, T, Rest } from './ui.jsx';

export const idleText = (m) => (m ? tr('passwords.set.min', { n: m, count: m }) : tr('passwords.set.never'));
// one line with how it is, for the sidebar
export const closingLine = (o) => (o.idle ? tr('safes.cfg.closing.idleLine', { time: idleText(o.idle) }) : o.lock ? tr('safes.closing.lock') : o.sleep ? tr('safes.closing.sleep') : tr('safes.closing.signout'));

// keys: does a security key open it? key: this lord-server knows when that key is taken out (info's closing has it)
export function Closing({ value, onChange, locked, keys }) {
  const stack = useNarrow(560);
  const flip = (k) => {
    const c = <Toggle on={value[k]} focusable={!locked} onChange={(v) => { if (!locked) onChange({ ...value, [k]: v }); }} accessibilityLabel={tr(`safes.closing.${k}`)} />;
    return locked ? <Rest>{c}</Rest> : c;
  };
  return <>
    <Card title={tr('safes.cfg.closing.title')}>
      <Item title={tr('safes.closing.signout')}><T dim>{tr('prefs.video.mode.always')}</T></Item>
      <Item title={tr('safes.closing.sleep')}>{flip('sleep')}</Item>
      <Item title={tr('safes.closing.lock')}>{flip('lock')}</Item>
      {keys && M.KEY_OUT.includes(value.key) ? <Item stack={stack} title={tr('safes.closing.key')} sub={tr('safes.closing.keyWhy')}><Dropdown width={150} value={value.key} disabled={locked} onChange={(v) => onChange({ ...value, key: v })} options={M.KEY_OUT.map((k) => [k, tr(`safes.closing.key_${k}`)])} /></Item> : null}
      <Item stack={stack} title={tr('safes.closing.idle')} last><Dropdown width={150} value={value.idle} disabled={locked} onChange={(v) => onChange({ ...value, idle: v })} options={M.IDLE_CHOICES.map((m) => [m, idleText(m)])} /></Item>
    </Card>
    <Note icon="file">{tr('safes.closing.inUse')}</Note>
  </>;
}
