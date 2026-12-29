// file.jsx — "File and space": how full it is, its name and where it is (docs/SAFE-SETTINGS.md 9). Its file is renamed and moved as Files does it, never
// over another one, and only while the safe is closed: open, the file is in use.
import { useEffect, useRef, useState } from 'react';
import { View, TextInput, SafeMeter, useSafeSpace, useSafes, revealPath, safeMoved, safeRefusesAgent, safesGrow, moveFileExact, formatBytes, safeParts, useNarrow,
  safeModel as M, safeSettingsModel as S, fs, bumpFiles, t as tr } from '@lordos/sdk';
import { Card, Item, Note, Btn, T } from './ui.jsx';
import { Problem } from './change.jsx';

const thereIs = (p) => { try { fs.stat(p); return true; } catch (e) { return false; } };
const whyText = (code) => (code === 'taken' ? tr('safes.err.exists') : code === 'empty' ? tr('safes.new.name-empty') : ['chars', 'long'].includes(code) ? tr(`safes.name.${code}`) : ['network', 'cloud', 'inside', 'readonly'].includes(code) ? tr(`safes.place.${code}`) : safeParts.errText(code));

export function File({ ctx, open, still, onCloseSafe, closing, onFolder }) {
  const { path, info } = ctx, narrow = useNarrow(640);
  const space = useSafeSpace(path), map = useSafes();
  const [name, setName] = useState(M.safeName(path)), [error, setError] = useState('');
  const [busy, setGoing] = useState(false), going = busy || still;      // still: its file isn't there, or the window is looking where it went
  const live = useRef(true);
  useEffect(() => () => { live.current = false; }, []);
  useEffect(() => { setName(M.safeName(path)); setError(''); }, [path]);
  const say = (why) => { if (live.current) { setGoing(false); setError(why || ''); } };
  const rename = () => {
    if (open || going || safeRefusesAgent()) return;
    const typed = name.trim(), to = M.safeFile(fs.parent(path), typed);
    const why = S.moveProblem({ from: path, to, name: M.nameProblem(typed), taken: to !== path && thereIs(to) });
    if (why === 'same') { setError(''); return; }
    if (why) { setError(whyText(why)); return; }
    setGoing(true);
    fs.renameAsync(path, to).then(() => { safeMoved(path, to); bumpFiles(); say(''); }, () => say(whyText(thereIs(to) ? 'taken' : 'failed')));
  };
  const move = (dir) => {
    if (open || going || !dir || safeRefusesAgent()) return;
    const to = `${dir}/${fs.basename(path)}`;
    const mounts = Object.values(map).map((s) => s.mount).filter(Boolean);
    const place = M.placeFor({ dir, home: fs.home(), volumes: fs.volumes(), mounts, remote: fs.isRemote(dir) });
    const why = S.moveProblem({ from: path, to, place, taken: to !== path && thereIs(to) });
    if (why === 'same') { setError(''); return; }
    if (why) { setError(whyText(why)); return; }
    setGoing(true);
    // (the hook of sdk/fileops.js tells safeMoved, for a move by anybody)
    moveFileExact(path, to, ({ items }) => say(items.length ? '' : whyText('failed')));
  };
  return <>
    <Card title={tr('safes.cfg.space')}>
      <View style={{ padding: 16, gap: 8 }}>
        <SafeMeter space={space} />
        {info?.used ? <T s={12} dim>{tr('safes.cfg.space.file', { used: formatBytes(info.used), max: formatBytes(info.size) })}</T> : null}
      </View>
      {safesGrow() && !open ? <Item stack={narrow} title={tr('safes.cfg.smaller')} sub={tr('safes.cfg.smallerWhy')} last><Btn label={tr('safes.menu.smaller')} disabled={still} onClick={() => ctx.ask({ kind: 'smaller', path })} /></Item> : null}
    </Card>
    <Card title={tr('safes.cfg.file.title')}>
      <Item stack={narrow} title={tr('safes.cfg.file.name')} sub={tr('safes.cfg.file.nameWhy')}>
        {open || going ? <T b>{M.safeName(path)}</T> : <View style={{ width: 230 }}><TextInput value={name} spellCheck={false} onChange={(v) => { setName(v); setError(''); }} onSubmit={rename} onCancel={() => { setName(M.safeName(path)); setError(''); }} accessibilityLabel={tr('safes.cfg.file.name')} /></View>}
        {!open && name.trim() !== M.safeName(path) ? <Btn primary label={tr('safes.cfg.file.rename')} disabled={going} onClick={rename} /> : null}
      </Item>
      <Item stack={narrow} title={tr('safes.cfg.file.where')} sub={safeParts.shortPath(path)} last>
        <Btn label={tr('safes.cfg.file.show')} onClick={() => revealPath(path)} />
        <Btn label={tr('safes.cfg.file.move')} disabled={open || going} onClick={() => onFolder({ title: tr('safes.cfg.file.moveTitle'), start: fs.parent(path), pick: move })} />
      </Item>
    </Card>
    <Problem>{error}</Problem>
    {busy ? <T dim>{tr('safes.cfg.working')}</T> : null}
    {open ? <Note icon="lock" actions={<Btn label={tr('safes.cfg.closeNow')} disabled={closing} onClick={onCloseSafe} />}>{tr('safes.cfg.file.openWhy')}</Note> : null}
  </>;
}
