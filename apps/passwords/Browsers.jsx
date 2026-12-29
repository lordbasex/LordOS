// Browsers.jsx — Passwords → Browsers and sites (docs/PASSWORDS-BROWSER.md "The page in Passwords"): the browsers the person
// allowed, the sites each may fill now (until the vault locks), what was given since it was opened, and the sites where
// nothing is offered to be saved. Everything can be taken back here. The list is lord-vault's (web-list); looking at it
// doesn't put off the vault's auto-lock.
import { View, Text, useTheme, useStore, Button, ScrollView, EmptyState, Toggle, ConfirmDialog, LetterIcon, formatDate, formatTime, t } from '@lordos/sdk';
import { useEffect, useState } from 'react';
import { app, req, toast, errorText } from './api.js';
import { Group, Hint } from './ui.jsx';
import { BrowserExt, RemoveExt } from './BrowserExt.jsx';
import { VaultGlyph as Glyph } from '@lordos/sdk';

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

function Browser({ b, act, onRemove }) {
  const th = useTheme();
  return (
    <Group>
      <View style={{ flexDirection: 'row', alignItems: 'center', gap: 12, paddingVertical: 12 }}>
        <View style={{ opacity: b.off ? 0.45 : 1 }}><LetterIcon size={36} name={b.name} /></View>
        <View style={{ flex: 1, minWidth: 0, gap: 1 }}>
          <Text style={{ fontSize: 14, fontWeight: 600, color: th.text, textAlign: 'start' }}>{b.name}</Text>
          <Text style={{ fontSize: 12, color: th.textDim, textAlign: 'start' }}>{t('passwords.web.since', { date: day(b.created) })}</Text>
        </View>
        <Button small destructive label={t('passwords.web.remove')} onClick={() => onRemove(b)} />
      </View>
      <Line title={t('passwords.web.on')} sub={t(b.off ? 'passwords.web.offHint' : 'passwords.web.onHint')}
        end={<Toggle small on={!b.off} accessibilityLabel={t('passwords.web.on')} onChange={(on) => act('web-set', { id: b.id, off: !on })} />} />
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
  const [out, setOut] = useState(null);           // the extension being taken away: { x, yes }
  const [gone, setGone] = useState(null);         // the browser being removed
  const load = () => req('web-list').then(setD).catch(() => setD(null));
  useEffect(() => { if (phase === 'unlocked') load(); }, [rev, phase]);
  const act = (op, args) => req(op, args).then(load).catch((e) => toast(errorText(e.code)));
  if (!d) return <View style={{ flex: 1 }} />;
  return (
    <View style={{ flex: 1 }}>
      <ScrollView style={{ flex: 1 }}>
      <View style={{ width: '100%', maxWidth: 720, alignSelf: 'center', paddingHorizontal: 24, paddingTop: 20, paddingBottom: 24, gap: 12 }}>
        <View style={{ gap: 3 }}>
          <Text style={{ fontSize: 17, fontWeight: 600, color: th.text, textAlign: 'start' }}>{t('passwords.side.browsers')}</Text>
          <Hint>{t('passwords.web.about')}</Hint>
        </View>
        <BrowserExt ask={setOut} linked={d.browsers.map((b) => b.name)} onRemoved={(name) => d.browsers.filter((b) => b.name === name).forEach((b) => act('web-remove', { id: b.id }))} />
        {d.browsers.length && !d.suffixes ? <Hint>{t('passwords.web.noList')}</Hint> : null}
        {d.browsers.length ? d.browsers.map((b) => <Browser key={b.id} b={b} act={act} onRemove={setGone} />)
          : <EmptyState icon={<Glyph kind="globe" size={30} color={th.textDim} />} title={t('passwords.web.none')} hint={t('passwords.web.noneHint')} />}
        {d.never.length ? <><Heading>{t('passwords.web.never')}</Heading>
          <Group>{d.never.map((o) => <Line key={o} title={shown(o)} end={<Button small label={t('passwords.web.take')} onClick={() => act('web-forget', { origin: o })} />} />)}</Group></> : null}
        {d.done.length ? <><Heading sub={t('passwords.web.lastHint')}>{t('passwords.web.last')}</Heading>
          <Group>{d.done.map((x, i) => <Line key={i} title={x.user || x.title} sub={t(DONE[x.what] || DONE.fill, { browser: x.browser || '?', site: shown(x.origin) })}
            end={<Text style={{ fontSize: 12, color: th.textDim }}>{hour(x.at)}</Text>} />)}</Group></> : null}
      </View>
      </ScrollView>
      {out ? <RemoveExt x={out.x} onNo={() => setOut(null)} onYes={() => { setOut(null); out.yes(); }} /> : null}
      {gone ? <ConfirmDialog destructive title={t('passwords.web.removeAsk', { browser: gone.name })} detail={t('passwords.web.removeBody')} okLabel={t('passwords.web.remove')} cancelLabel={t('passwords.cancel')}
        onOk={() => { act('web-remove', { id: gone.id }); setGone(null); }} onCancel={() => setGone(null)} /> : null}
    </View>
  );
}
