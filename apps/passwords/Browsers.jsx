// Browsers.jsx — Passwords → Browsers and sites (docs/PASSWORDS-BROWSER.md "The page in Passwords"): the browsers the person
// allowed, the sites each may fill now (until the vault locks), what was given since it was opened, and the sites where
// nothing is offered to be saved. Everything can be taken back here. The list is lord-vault's (web-list); looking at it
// doesn't put off the vault's auto-lock.
// With several vaults (docs/PASSWORDS-VAULTS.md 6): browsers are linked through the first one, whose page says which vaults each may use,
// and only that one at first. Another's page has what was allowed in it. One that is locked can only be unticked: a
// tick is in its own file too, and the first one's list is the one that counts.
import { View, Text, useTheme, useStore, Button, ScrollView, EmptyState, Toggle, ConfirmDialog, LetterIcon, formatDate, formatTime, t } from '@lordos/sdk';
import { useEffect, useState } from 'react';
import { app, req, reqOf, withVault, vaultOf, ordered, several, toast, errorText } from './api.js';
import { titleOf, State } from './Vaults.jsx';
import { Group, Hint } from './ui.jsx';
import { Glyph } from './glyphs.jsx';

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

// the vaults a browser may use, in the first one's page. lists: what the other open ones say (web-list), by their number
function Uses({ b, lists, act, tick }) {
  const st = useStore(app);
  return (
    <>
      <Line title={t('passwords.web.use')} sub={t('passwords.web.useHint')} />
      {ordered(st).map((v) => {
        const l = lists[v.no], on = v.no ? b.with.includes(v.no) && (!l || l.browsers.some((x) => x.id === b.id)) : !b.apart;
        // of the vaults in the list now: one that was taken off it goes from here too
        const rest = b.with.filter((n) => n !== v.no && st.vaults.some((x) => x.no === n));
        return <Line key={v.no} title={titleOf(v)} end={
          <View style={{ flexDirection: 'row', alignItems: 'center', gap: 12 }}>
            {v.no && !l ? <State v={v} /> : null}
            {!v.no || l || on ? <Toggle small on={on} accessibilityLabel={titleOf(v)} onChange={(yes) => (v.no ? tick(b, v.no, yes, yes ? [...rest, v.no] : rest) : act('web-set', { id: b.id, apart: !yes }))} /> : null}
          </View>} />;
      })}
    </>
  );
}

function Browser({ b, act, onRemove, first, lists, tick }) {
  const th = useTheme();
  const more = useStore(app, several);
  return (
    <Group>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 12, paddingVertical: 12 }}>
        <View style={{ opacity: b.off ? 0.45 : 1 }}><LetterIcon size={36} name={b.name} /></View>
        <View style={{ flex: 1, minWidth: 0, gap: 1 }}>
          <Text style={{ fontSize: 14, fontWeight: 600, color: th.text, textAlign: 'start' }}>{b.name}</Text>
          <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('passwords.web.since', { date: day(b.created) })}</Text>
        </View>
        {first ? <Button small destructive label={t('passwords.web.remove')} onClick={() => onRemove(b)} />
          : <Button small label={t('passwords.web.take')} onClick={() => act('web-remove', { id: b.id })} />}
      </View>
      {first ? <Line title={t('passwords.web.on')} sub={t(b.off ? 'passwords.web.offHint' : 'passwords.web.onHint')}
        end={<Toggle small on={!b.off} accessibilityLabel={t('passwords.web.on')} onChange={(on) => act('web-set', { id: b.id, off: !on })} />} /> : null}
      {first && more ? <Uses b={b} lists={lists} act={act} tick={tick} /> : null}
      <Line title={t('passwords.web.each')} sub={t('passwords.web.eachHint')}
        end={<Toggle small on={!!b.each} accessibilityLabel={t('passwords.web.each')} onChange={(each) => act('web-set', { id: b.id, each })} />} />
      {b.sites.map((s) => (
        <Line key={`${s.origin} ${s.user} ${s.title}`} title={shown(s.origin)} sub={[s.user || s.title, hour(s.at)].join(' · ')}
          end={<Button small label={t('passwords.web.take')} onClick={() => act('web-forget', { id: b.id, origin: s.origin })} />} />
      ))}
    </Group>
  );
}

export function BrowsersView() {
  const th = useTheme();
  const rev = useStore(app, (s) => s.browsersRev || 0);
  const phase = useStore(app, (s) => s.phase);
  const [d, setD] = useState(null);
  const [gone, setGone] = useState(null);         // the browser being removed
  const [lists, setLists] = useState({});
  const cur = useStore(app, (s) => s.cur), more = useStore(app, several);
  const open = useStore(app, (s) => s.vaults.filter((v) => v.open && v.no !== s.cur).map((v) => v.no).join(' '));
  const load = async () => {
    const at = app.get().cur, mine = await req('web-list').catch(() => null), got = {};
    const others = app.get().vaults.filter((v) => v.open && v.no !== at && (!at || !v.no)).map((v) => v.no);
    for (const no of others) { try { const l = await withVault(no, () => reqOf(no, 'web-list')); if (Array.isArray(l?.browsers)) got[no] = l; } catch (e) { /* locked meanwhile */ } }
    if (app.get().cur !== at) return;
    // a vault that isn't in the list any more isn't ticked any more
    if (!at && mine && app.get().vaults.length) for (const b of mine.browsers) {
      const list = b.with.filter((n) => vaultOf(n));
      if (list.length !== b.with.length) { b.with = list; await req('web-set', { id: b.id, with: list }).catch(() => {}); }
    }
    // a browser taken off the first vault's list while this one was locked: it couldn't ask here either, and now it goes from here too
    if (at && got[0] && mine) {
      const gone = mine.browsers.filter((b) => !got[0].browsers.some((x) => x.id === b.id));
      for (const b of gone) await req('web-remove', { id: b.id }).catch(() => {});
      mine.browsers = mine.browsers.filter((b) => !gone.includes(b));
    }
    setLists(got);
    setD(mine);
  };
  useEffect(() => { if (phase === 'unlocked') load().catch(() => {}); }, [rev, phase, cur, open]);
  const set = (no, op, args) => withVault(no, () => reqOf(no, op, args)).then(load).catch((e) => { toast(errorText(e.code)); load().catch(() => {}); });
  // in the first vault's list, which is the one that counts, and in that vault, which keeps what is allowed in it. Off: the first one's word at once
  const tick = async (b, no, yes, list) => {
    try {
      if (yes) await withVault(no, () => reqOf(no, 'web-link', { id: b.id, name: b.name }));
      await req('web-set', { id: b.id, with: list });
    } catch (e) { toast(errorText(e.code)); }
    if (yes || !lists[no]) load().catch(() => {}); else set(no, 'web-remove', { id: b.id });
  };
  const act = (op, args) => req(op, args).then(load).catch((e) => toast(errorText(e.code)));
  if (!d) return <View style={{ flex: 1 }} />;
  return (
    <View style={{ flex: 1 }}>
      <ScrollView style={{ flex: 1 }}>
      <View style={{ width: '100%', maxWidth: 720, alignSelf: 'center', paddingHorizontal: 24, paddingTop: 20, paddingBottom: 24, gap: 12 }}>
        <View style={{ gap: 3 }}>
          <Text style={{ fontSize: 17, fontWeight: 600, color: th.text, textAlign: 'start' }}>{t('passwords.side.browsers')}</Text>
          <Hint>{t('passwords.web.about')}</Hint>
          {more ? <Hint>{t(cur ? 'passwords.web.here' : 'passwords.web.linkedTo', { vault: titleOf(vaultOf(0)) })}</Hint> : null}
        </View>
        {d.browsers.length && !d.suffixes ? <Hint>{t('passwords.web.noList')}</Hint> : null}
        {d.browsers.length ? d.browsers.map((b) => <Browser key={b.id} b={b} act={act} onRemove={setGone} first={!cur} lists={lists} tick={tick} />)
          : cur ? null : <EmptyState icon={<Glyph kind="globe" size={30} color={th.textDim} />} title={t('passwords.web.none')} hint={t('passwords.web.noneHint')} />}
        {d.never.length ? <><Heading>{t('passwords.web.never')}</Heading>
          <Group>{d.never.map((o) => <Line key={o} title={shown(o)} end={<Button small label={t('passwords.web.take')} onClick={() => act('web-forget', { origin: o })} />} />)}</Group></> : null}
        {d.done.length ? <><Heading sub={t('passwords.web.lastHint')}>{t('passwords.web.last')}</Heading>
          <Group>{d.done.map((x, i) => <Line key={i} title={x.user || x.title} sub={t(DONE[x.what] || DONE.fill, { browser: x.browser || '?', site: shown(x.origin) })}
            end={<Text style={{ fontSize: 12, color: th.textDim }}>{hour(x.at)}</Text>} />)}</Group></> : null}
      </View>
      </ScrollView>
      {gone ? <ConfirmDialog destructive title={t('passwords.web.removeAsk', { browser: gone.name })} detail={t('passwords.web.removeBody')} okLabel={t('passwords.web.remove')} cancelLabel={t('passwords.cancel')}
        onOk={() => {
          act('web-remove', { id: gone.id });
          for (const no of Object.keys(lists).map(Number)) if (lists[no].browsers.some((x) => x.id === gone.id)) set(no, 'web-remove', { id: gone.id });
          setGone(null);
        }} onCancel={() => setGone(null)} /> : null}
    </View>
  );
}
