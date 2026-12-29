// Browsers.jsx — Passwords → Browsers and sites (docs/PASSWORDS-BROWSER.md "The page in Passwords"): the browsers the person
// allowed, the sites each may fill now (until the vault locks), what was given since it was opened, and the sites where
// nothing is offered to be saved. Everything can be taken back here. The list is lord-vault's (web-list); looking at it
// doesn't put off the vault's auto-lock.
// One browser uses one vault, chosen while linking it and never changed here (docs/PASSWORDS-BROWSER.md "One browser, one vault"): the page
// has every browser with the name of its vault, and any can be unlinked with that vault locked. What a browser may do is in its own
// vault's list, and is seen while that is the vault in the window.
import { View, Text, useTheme, useStore, Button, TextInput, ScrollView, EmptyState, Toggle, ConfirmDialog, LetterIcon, formatDate, formatTime, t } from '@lordos/sdk';
import { useEffect, useState } from 'react';
import { app, req, links as linked, vaultOf, several, toast, errorText } from './api.js';
import { titleOf, State } from './Vaults.jsx';
import { Group, Hint, Sheet, Warning } from './ui.jsx';
import { VaultGlyph as Glyph, VaultTile as Tile } from '@lordos/sdk';
import { BrowserExt, RemoveExt } from './BrowserExt.jsx';

const DONE = { fill: 'passwords.web.done.fill', code: 'passwords.web.done.code', copy: 'passwords.web.done.copy', save: 'passwords.web.done.save' };
const day = (s) => formatDate(new Date(s * 1000));
const hour = (s) => formatTime(new Date(s * 1000));
const shown = (origin) => String(origin).replace(/^https:\/\//, '');

// a line of two texts, and what can be done with it at the end
function Line({ title, sub, end }) {
  const th = useTheme();
  const cut = { textAlign: 'start', whiteSpace: 'nowrap', overflow: 'hidden', textOverflow: 'ellipsis' };
  return (
    <View style={{ flexDirection: 'row', alignItems: 'center', gap: 12, paddingVertical: 9 }}>
      <View style={{ flex: 1, minWidth: 0, gap: 1 }}>
        <Text style={{ fontSize: 13, fontWeight: 500, color: th.text, ...cut }}>{title}</Text>
        {sub ? <Text style={{ fontSize: 12, color: th.textDim, ...cut }}>{sub}</Text> : null}
      </View>
      {end}
    </View>
  );
}

function Heading({ children, sub }) {
  const th = useTheme();
  return (
    <View style={{ gap: 2, marginTop: 6 }}>
      <Text style={{ fontSize: 13, fontWeight: 600, color: th.text, textAlign: 'start' }}>{children}</Text>
      {sub ? <Hint>{sub}</Hint> : null}
    </View>
  );
}

// one browser. b: lord-server's word (which vault it uses, its name, since when), the same with that vault locked. own: what that
// vault says of it (its switches and sites), when it is the one being seen
// here: that is the vault being seen, so not having its word means that its list couldn't be read, or hasn't this browser
function Browser({ b, own, here, act, onRemove, onRename }) {
  const th = useTheme();
  const st = useStore(app), more = useStore(app, several);
  const v = st.vaults.find((x) => x.no === b.vault);
  return (
    <Group>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 12, paddingVertical: 12 }}>
        <View style={{ opacity: own?.off ? 0.45 : 1 }}><LetterIcon size={36} name={b.name} /></View>
        <View style={{ flex: 1, minWidth: 0, gap: 1 }}>
          <Text style={{ fontSize: 14, fontWeight: 600, color: th.text, textAlign: 'start' }}>{b.name}</Text>
          <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('passwords.web.since', { date: day(b.created) })}</Text>
        </View>
        <Button small label={t('passwords.web.rename')} onClick={() => onRename(b)} />
        <Button small destructive label={t('passwords.web.remove')} onClick={() => onRemove(b)} />
      </View>
      {more && v ? (
        <Line title={t('passwords.web.uses')} sub={t(own || here ? 'passwords.web.usesHint' : 'passwords.web.closed')} end={
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 8 }}>
            <Tile kind={v.icon || 'person'} color={v.color || '#0a84ff'} size={24} />
            <Text style={{ fontSize: 13, fontWeight: 600, color: th.text }}>{titleOf(v)}</Text>
            <State v={v} />
          </View>} />
      ) : null}
      {here && !own ? <View style={{ paddingVertical: 9 }}><Hint>{t('passwords.web.unread', { browser: b.name })}</Hint></View> : null}
      {own ? <>
        <Line title={t('passwords.web.on')} sub={t(own.off ? 'passwords.web.offHint' : 'passwords.web.onHint')}
          end={<Toggle small on={!own.off} accessibilityLabel={t('passwords.web.on')} onChange={(on) => act('web-set', { id: b.id, off: !on })} />} />
        <Line title={t('passwords.web.each')} sub={t('passwords.web.eachHint')}
          end={<Toggle small on={!!own.each} accessibilityLabel={t('passwords.web.each')} onChange={(each) => act('web-set', { id: b.id, each })} />} />
        {own.sites.map((x) => (
          <Line key={`${x.origin} ${x.user} ${x.title}`} title={shown(x.origin)} sub={[x.user || x.title, hour(x.at)].join(' · ')}
            end={<Button small label={t('passwords.web.take')} onClick={() => act('web-forget', { id: b.id, origin: x.origin })} />} />
        ))}
      </> : null}
    </Group>
  );
}

const END = { gone: 'passwords.web.ended.gone', other: 'passwords.web.ended.other', removed: 'passwords.web.ended.removed' };
const names = new Map();                     // what each was called, for what it did before it was unlinked

function RenameSheet({ b, onClose }) {
  const [name, setName] = useState(b.name);
  const [bad, setBad] = useState(false);
  const go = () => { try { linked.rename(b.id, name.trim()); onClose(); } catch (e) { setBad(true); } };
  return (
    <Sheet title={t('passwords.web.renameTitle', { browser: b.name })} width={420} onClose={onClose} footer={[
      <Button key="c" label={t('passwords.cancel')} onClick={onClose} />,
      <Button key="g" primary label={t('passwords.save')} onClick={name.trim() ? go : undefined} />]}>
      <TextInput value={name} autoFocus onChange={(x) => setName(x.slice(0, 40))} onSubmit={() => name.trim() && go()} accessibilityLabel={t('passwords.web.rename')} />
      {bad ? <Hint>{t('passwords.web.renameBad')}</Hint> : null}
    </Sheet>
  );
}

export function BrowsersView() {
  const th = useTheme();
  const rev = useStore(app, (s) => s.browsersRev || 0);
  const phase = useStore(app, (s) => s.phase);
  const [d, setD] = useState(null);
  const [out, setOut] = useState(null);           // the extension being taken away: { x, yes }
  const [gone, setGone] = useState(null);         // the browser being removed
  const [ren, setRen] = useState(null);           // the one being given a name
  const [links, setLinks] = useState(null);       // every browser that is linked, whichever vault it uses: lord-server's. false: it can't be read
  const [ended, setEnded] = useState([]);         // those that stopped being linked by themselves: said here once, until the page is left
  const cur = useStore(app, (s) => s.cur);
  const load = async () => {
    const at = app.get().cur, mine = await req('web-list').catch(() => null);
    if (app.get().cur !== at) return;
    let all = false;
    try { all = linked.list(); } catch (e) { /* an error is said as one, never as "there are none" */ }
    if (all) {
      const over = all.filter((b) => b.end);
      all.forEach((b) => names.set(b.id, b.name));
      if (over.length) setEnded((l) => [...l, ...over.filter((b) => !l.some((x) => x.id === b.id))]);
      over.forEach((b) => { try { linked.unlink(b.id); } catch (e) { /* it is said again another day */ } });
      all = all.filter((b) => !b.end);
    }
    setLinks(all);
    setD(mine || { browsers: [], never: [], done: [], suffixes: true });
  };
  useEffect(() => { if (phase === 'unlocked') load().catch(() => {}); }, [rev, phase, cur]);
  const act = (op, args) => req(op, args).then(load).catch((e) => toast(errorText(e.code)));
  // the row goes when lord-server has answered that it is done, and not before
  const unlink = (b) => { try { linked.unlink(b.id); } catch (e) { toast(t('passwords.web.unlinkBad', { browser: b.name }), 'warn'); } load().catch(() => {}); };
  if (!d) return <View style={{ flex: 1 }} />;
  // its extension was taken away: every link of that program goes, whatever the person called it. What can't be known is said, never guessed
  const extGone = (x) => {
    let all = null;
    try { all = linked.list().filter((b) => !b.end); } catch (e) { /* said below */ }
    (all || []).filter((b) => b.program === x.id).forEach(unlink);
    if (!all || all.some((b) => !b.program)) toast(t('passwords.web.ext.unsure', { browser: x.name }), 'warn');
  };
  const list = links || [];
  return (
    <View style={{ flex: 1 }}>
      <ScrollView style={{ flex: 1 }}>
      <View style={{ width: '100%', maxWidth: 720, alignSelf: 'center', paddingHorizontal: 24, paddingTop: 20, paddingBottom: 24, gap: 12 }}>
        <View style={{ gap: 3 }}>
          <Text style={{ fontSize: 17, fontWeight: 600, color: th.text, textAlign: 'start' }}>{t('passwords.side.browsers')}</Text>
          <Hint>{t('passwords.web.about')}</Hint>
        </View>
        <BrowserExt ask={setOut} linked={(id) => list.some((b) => b.program === id)} onRemoved={extGone} />
        {ended.map((b) => <Warning key={b.id} tone="orange">{[t(END[b.end] || END.gone, { browser: b.name }), t('passwords.web.ended.again')].join(' ')}</Warning>)}
        {list.length && !d.suffixes ? <Hint>{t('passwords.web.noList')}</Hint> : null}
        {!links ? <EmptyState icon={<Glyph kind="globe" size={30} color={th.textDim} />} title={t('passwords.web.err.title')} hint={t('passwords.web.err.hint')} action={<Button label={t('passwords.web.err.again')} onClick={() => load().catch(() => {})} />} />
          : list.length ? list.map((b) => <Browser key={b.id} b={b} here={b.vault === cur} own={b.vault === cur ? d.browsers.find((x) => x.id === b.id) : null} act={act} onRemove={setGone} onRename={setRen} />)
            : <EmptyState icon={<Glyph kind="globe" size={30} color={th.textDim} />} title={t('passwords.web.none')} hint={t('passwords.web.noneHint')} />}
        {d.never.length ? <><Heading>{t('passwords.web.never')}</Heading>
          <Group>{d.never.map((o) => <Line key={o} title={shown(o)} end={<Button small label={t('passwords.web.take')} onClick={() => act('web-forget', { origin: o })} />} />)}</Group></> : null}
        {d.done.length ? <><Heading sub={t('passwords.web.lastHint')}>{t('passwords.web.last')}</Heading>
          <Group>{d.done.map((x, i) => <Line key={i} title={x.user || x.title} sub={t(DONE[x.what] || DONE.fill, { browser: names.get(x.id) || '?', site: shown(x.origin) })}
            end={<Text style={{ fontSize: 12, color: th.textDim }}>{hour(x.at)}</Text>} />)}</Group></> : null}
      </View>
      </ScrollView>
      {out ? <RemoveExt x={out.x} onNo={() => setOut(null)} onYes={() => { setOut(null); out.yes(); }} /> : null}
      {ren ? <RenameSheet b={ren} onClose={() => { setRen(null); load().catch(() => {}); }} /> : null}
      {gone ? <ConfirmDialog destructive title={t('passwords.web.removeAsk', { browser: gone.name })} detail={t('passwords.web.removeBody', { vault: titleOf(vaultOf(gone.vault)) })} okLabel={t('passwords.web.unlink')} cancelLabel={t('passwords.cancel')}
        onOk={() => { unlink(gone); setGone(null); }} onCancel={() => setGone(null)} /> : null}
    </View>
  );
}
