// Move.jsx — items from this vault to another (docs/PASSWORDS-VAULTS.md 6): which vault, moved or copied, and what the person
// should know before. The work is in api.js moveItems and server/src/vault/vmove.c: nothing goes from here until the other vault's
// file has been read back with it.
import { View, Text, useTheme, useStore, Button, RadioGroup, t } from '@lordos/sdk';
import { useEffect, useState } from 'react';
import { app, reqOf, vaultOf, ordered, moveItems, withVault, loadVaults, reload, refreshStatus, toast, errorText } from './api.js';
import { Sheet, Hint, Warning, Group, RED } from './ui.jsx';
import { Tile } from './glyphs.jsx';
import { UnlockForm } from './Lock.jsx';
import { State, RowLine, titleOf } from './Vaults.jsx';
import { isMailKey } from './MailKeys.jsx';

const V = (k, p) => t(`passwords.vaults.${k}`, p);
// what is of a safe or of Mail stays with them, and what is in the Trash is on its way out
export const canMove = (e) => app.get().vaults.length > 1 && !!e && !e.trash && e.cat !== 'safe' && !isMailKey(e);

// How much is asked for the easiest way to open it: 1, a password alone; 2, something that is had. The recovery key isn't counted:
// it can't be guessed
export function asks(main) {
  const w = (main?.slots || []).filter((s) => s.type !== 'recovery').map((s) => (s.type === 'password' ? 1 : 2));
  return w.length ? Math.min(...w) : 0;
}

// their names, three at most
const takers = (r, entries) => {
  const l = (r.by || []).map((id) => entries.find((e) => e.id === id)?.title || t('passwords.untitled'));
  return l.slice(0, 3).join(t('passwords.vaults.partSep')) + (r.count > 3 ? '…' : '');
};

const PARTS = ['passkey', 'fields', 'icon', 'expires', 'past', 'other'];

export function MoveSheet({ ids, title, onClose }) {
  const th = useTheme(), st = useStore(app);
  const here = vaultOf(st.cur, st), others = ordered(st).filter((v) => v.no !== st.cur);
  const gone = (v) => v.state === 'no-disk' || v.state === 'missing';
  const [to, setTo] = useState(() => (others.find((v) => v.open) || others.find((v) => !gone(v)) || others[0])?.no);
  const [how, setHow] = useState('move');
  const [opening, setOpening] = useState(null);              // { no, main }: a locked one, being opened here
  const [there, setThere] = useState(null);                  // the other's status: how it opens
  const [busy, setBusy] = useState(false);
  const [err, setErr] = useState('');
  const [lost, setLost] = useState(null);                  // what an .lvault can't hold of them (vmove.c): nothing was moved
  const [refs, setRefs] = useState(null);                  // who takes a field from them, or whether they take one ({REF:…}): nothing was moved
  const [again] = useState(() => `${Date.now().toString(36)}${Math.random().toString(36).slice(2, 12)}`);
  const dest = vaultOf(to, st), ready = !!dest && dest.open && !gone(dest);
  useEffect(() => {
    let on = true;
    setThere(null); setLost(null); setRefs(null);
    if (ready) withVault(to, () => reqOf(to, 'status')).then((s) => on && setThere(s.main), () => {});
    return () => { on = false; };
  }, [to, ready]);
  const open = async (no) => { setErr(''); try { const main = await withVault(no, async () => (await reqOf(no, 'status')).main); setTo(no); setOpening({ no, main }); } catch (e) { setErr(errorText(e.code)); } };
  const go = async (part) => {
    setErr(''); setLost(null); setBusy(true);
    try {
      const r = await moveItems(st.cur, to, ids, part || how === 'copy', again, part, !!refs);
      await reload();
      loadVaults();
      if (r.waits || r.left) { setErr(V(r.waits ? 'moveWaits' : 'movedPart', { name: titleOf(r.waits ? dest : here), from: titleOf(here), count: r.left })); setBusy(false); return; }
      toast(V(part || how === 'copy' ? 'copied' : 'moved', { name: titleOf(dest) }));
      onClose();
    } catch (e) { if (e.code === 'refs') setRefs(e.data || {}); else if (e.code === 'part') setLost((e.data?.what || []).filter((k) => PARTS.includes(k))); else setErr(['pipe', 'gone', 'different', 'bad-request', 'vaults-locked'].includes(e.code) ? V('moveCut') : errorText(e.code)); setBusy(false); }
  };
  if (opening) {
    const v = vaultOf(opening.no, st);
    return (
      <Sheet title={V('openIt', { name: titleOf(v) })} onClose={() => setOpening(null)} width={460}>
        <View style={{ alignItems: 'center', gap: 8 }}><Tile kind={v?.icon} color={v?.color} size={48} /><Text style={{ fontSize: 12, color: th.textDim }}>{v?.file}</Text></View>
        <Opener no={opening.no} main={opening.main} onDone={() => { loadVaults(); setOpening(null); }} />
      </Sheet>
    );
  }
  const main = st.status?.main, less = there && asks(there) === 1 && asks(main) === 2, old = there?.v3 && !main?.v3;
  return (
    <Sheet title={V('moveTitle')} onClose={onClose} width={460} footer={[<Button key="c" label={t('passwords.cancel')} onClick={onClose} />,
      <Button key="g" primary disabled={!ready || busy} label={busy ? t('passwords.saving') : V(lost ? 'partButton' : how === 'copy' ? 'copyButton' : 'moveButton')} onClick={ready && !busy ? () => go(!!lost) : undefined} />]}>
      <Hint>{ids.length > 1 ? V('moveFromMany', { count: ids.length, name: titleOf(here) }) : V('moveFrom', { title: title || t('passwords.untitled'), name: titleOf(here) })}</Hint>
      <Group>{others.map((v) => (
        <View key={v.no} onClick={gone(v) ? undefined : () => { setTo(v.no); setErr(''); }} style={{ flexDirection: 'row', alignItems: 'center', gap: 10, minHeight: 44 }}>
          <View style={{ width: 16, height: 16, borderRadius: 8, alignItems: 'center', justifyContent: 'center', border: `1px solid ${v.no === to ? th.accent : th.separator}`, backgroundColor: v.no === to ? th.accent : th.control }}>
            {v.no === to ? <View style={{ width: 6, height: 6, borderRadius: 3, backgroundColor: '#fff' }} /> : null}
          </View>
          <Tile kind={v.icon} color={v.color} size={24} />
          <Text style={{ flex: 1, minWidth: 0, fontSize: 13, color: th.text, whiteSpace: 'nowrap', textOverflow: 'ellipsis' }}>{titleOf(v)}</Text>
          {v.open || gone(v) ? <State v={v} /> : <Button small label={V('moveOpen')} onClick={() => open(v.no)} />}
        </View>
      ))}</Group>
      <RadioGroup value={how} onChange={(v) => { setHow(v); setLost(null); setRefs(null); }} options={[['move', V('moveMove')], ['copy', V('moveCopy')]]} />
      {less ? <Warning tone="orange">{V('moveLess', { name: titleOf(dest), from: titleOf(here) })}</Warning> : old ? <Warning tone="orange">{V('moveOld', { name: titleOf(dest) })}</Warning> : null}
      {lost ? <Warning tone="orange">{V('movePart', { name: titleOf(dest), what: lost.map((k) => V(`part_${k}`)).join(t('passwords.vaults.partSep')) })}{'\n'}{V('movePartCopy', { name: titleOf(dest), from: titleOf(here) })}</Warning> : null}
      {refs && !lost ? <Warning tone="orange">{[refs.count ? V('moveRefs', { from: titleOf(here), count: refs.count, names: takers(refs, st.entries) }) : '', refs.has ? V('moveRefsHas', { from: titleOf(here), name: titleOf(dest) }) : '', V('moveRefsGo')].filter(Boolean).join('\n')}</Warning> : null}
      <Hint>{V('moveHint')}</Hint>
      {err ? <Text style={{ fontSize: 12, color: RED, lineHeight: 17 }}>{err}</Text> : null}
    </Sheet>
  );
}

// its channel stays while its password is typed: a lord-vault that nobody is looking at, and is locked, ends
function Opener({ no, main, onDone }) {
  const [ok, setOk] = useState(false);
  useEffect(() => {
    let end;
    withVault(no, () => { setOk(true); return new Promise((r) => { end = r; }); }).catch(() => {});
    return () => end?.();
  }, [no]);
  return ok ? <UnlockForm sheet no={no} of={main} button={V('openIt', { name: titleOf(vaultOf(no)) })} onDone={onDone} /> : null;
}

// A file that was going to be added and is the same vault as one of the list, saved twice: what it has that is new goes to that one,
// and it isn't added (docs/PASSWORDS-VAULTS.md 7). file: the place it was chosen at
export function CopySheet({ no, file, onClose }) {
  const st = useStore(app), v = vaultOf(no, st);
  const [main, setMain] = useState(null);                    // it is locked: opened here first
  const [busy, setBusy] = useState(false);
  const [err, setErr] = useState('');
  const name = titleOf(v);
  const join = async () => {
    setErr(''); setBusy(true);
    try {
      const m = await withVault(no, async () => (await reqOf(no, 'status')).main);
      if (!m.unlocked) { setMain(m); setBusy(false); return; }
      const r = await withVault(no, () => reqOf(no, 'place-join', { to: file.token }));
      toast(t(r.nothing ? 'passwords.file.joinNothing' : 'passwords.file.joined'));
      if (no === app.get().cur) await refreshStatus();
      onClose();
    } catch (e) { setErr(errorText(e.code)); setBusy(false); }
  };
  if (main) {
    return (
      <Sheet title={V('openIt', { name })} onClose={() => setMain(null)} width={460}>
        <View style={{ alignItems: 'center', gap: 8 }}><Tile kind={v?.icon} color={v?.color} size={48} /></View>
        <Opener no={no} main={main} onDone={() => { loadVaults(); setMain(null); join(); }} />
      </Sheet>
    );
  }
  return (
    <Sheet title={V('copyTitle', { name })} onClose={onClose} width={460} footer={[<Button key="n" label={t('passwords.cancel')} onClick={onClose} />,
      <Button key="g" primary disabled={busy} label={busy ? t('passwords.saving') : V('copyJoin', { name })} onClick={busy ? undefined : join} />]}>
      <Group><RowLine icon="drive" label={file.name} hint={file.folder} /></Group>
      <Hint>{V('copyAbout', { name })}</Hint>
      <Hint>{V('copyStays')}</Hint>
      {err ? <Text style={{ fontSize: 12, color: RED, lineHeight: 17 }}>{err}</Text> : null}
    </Sheet>
  );
}
