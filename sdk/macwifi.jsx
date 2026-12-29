// macwifi.jsx — Broadcom's own Wi-Fi driver, only on the Macs that need it and only after their person says yes
// (docs/PACKAGES.md, "Broadcom Wi-Fi on Macs"). lord.hwinfo.macWifi() recognises the Mac by its model and its card; the
// root action mac-wifi-driver checks both again and takes only "install", the yes of a question, or
// "build", which installs nothing.
//
//   startMacWifi()   startShell: a few seconds into the session, asks once. "Not Now" is the default and is remembered
//                    (settings.macWifi.asked); the installer hands it on to the new system.
//   <MacWifiPrompt>  the question and what follows, in the modal layer of every theme
//   <MacWifiCard>    the same in Store → For this computer: install it later, or remove it
import { useEffect } from 'react';
import { View, Text } from '@lordos/runtime';
import { createStore, useStore } from './store.js';
import { settings } from './settings.js';
import { admin } from './admin.js';
import { t } from './i18n.js';
import { shellTokens, DEFAULT_TOKENS, ThemeContext, useTheme } from './theme.js';
import { OverlayLayer } from './layers.js';
import { ConfirmDialog, ProgressBar, typeScale, spacing } from './controls.jsx';
import { Button } from './components.jsx';
import { isLiveSystem } from './windows.js';
import { useFirstStartOpen } from './firststart.jsx';
import { macWifiState, shouldAsk, questionLines, prepareLines, outcome, progressOf, cardOf, asksFirst, PANELS } from './macwifimodel.js';

const PKG = 'broadcom-sta-dkms';
export const macWifi = createStore(macWifiState(null));
const step = createStore(null);          // null, or { at: 'ask' | 'prepare' | 'work' | 'ready' | 'restart' | 'install' | 'failed' | 'remove' | 'removing' | 'removed', progress, error }

export function refreshMacWifi() {
  let raw = null, dkms = null, gone = false;
  try { raw = lord.hwinfo.macWifi(); } catch (e) { raw = null; }
  if (raw && raw.match) {
    try {
      dkms = lord.hwinfo.driverKernels();
      gone = !raw.store && lord.pkg.available() && !lord.pkg.info(`linux-headers-${dkms.running}`);
    } catch (e) { /* as if there were nothing to say */ }
  }
  const st = macWifiState(raw, dkms, gone);
  if (JSON.stringify(st) !== JSON.stringify(macWifi.get())) macWifi.set(st);
  return st;
}

const remember = () => settings.set((s) => ({ ...s, macWifi: { ...(s.macWifi || {}), asked: true } }));
// "Not Now" in the live session: the installer writes it into the new system's settings (install-run's macWifiAsked)
export const macWifiAsked = () => !!(settings.get().macWifi || {}).asked;
export const askMacWifi = () => step.set({ at: 'ask' });

function run(at, action, arg, done) {
  step.set({ at, progress: 0 });
  admin.run(action, arg, (line) => step.set((s) => (s && s.at === at ? { ...s, progress: progressOf(line, s.progress) } : s)))
    .then((line) => { refreshMacWifi(); step.set({ at: done(line) }); }, (e) => { refreshMacWifi(); step.set(asksFirst(e) ? { at: 'prepare', finish: true } : { at: 'failed', error: e.message }); });
}
const install = () => { remember(); run('work', 'mac-wifi-driver', 'install', (line) => outcome(line, isLiveSystem())); };
// what "Prepare Driver" does when it doesn't ask
const build = () => run('work', 'mac-wifi-driver', 'build', (line) => outcome(line, isLiveSystem()));
// purge: the driver's file that keeps the free drivers from loading is a configuration file
const remove = () => run('removing', 'pkg-remove', `${PKG} --purge`, () => 'removed');

const Line = ({ children, th }) => <Text style={{ fontSize: typeScale.body, color: th.textDim, lineHeight: 1.4, textAlign: 'start' }}>{children}</Text>;

function Steps({ s, st, th }) {
  const close = () => step.set(null);
  const vars = { model: st.model, chip: st.chip, page: t('store.page.suggested') };
  if (s.at === 'ask') {
    return (
      <ConfirmDialog width={480} cautious handsDeny="never" final title={t('shell.macwifi.title')} okLabel={t('shell.macwifi.yes')} cancelLabel={t('shell.macwifi.no')}
        onOk={install} onCancel={() => { remember(); close(); }}>
        <View style={{ gap: spacing.s }}>{questionLines(st).map((k) => <Line key={k} th={th}>{t(k, vars)}</Line>)}</View>
      </ConfirmDialog>
    );
  }
  if (s.at === 'prepare') {
    const c = cardOf(st);
    return (
      <ConfirmDialog width={440} cautious handsDeny="never" final title={t('shell.macwifi.prepareTitle')} okLabel={t('shell.macwifi.rebuild')} cancelLabel={t('shell.macwifi.no')} onOk={install} onCancel={close}>
        <View style={{ gap: spacing.s }}>{prepareLines(s.finish && c.act !== 'prepare' ? { ...st, unfinished: true } : st).map((k) => <Line key={k} th={th}>{t(k, c.vars)}</Line>)}</View>
      </ConfirmDialog>
    );
  }
  if (s.at === 'remove') {
    return <ConfirmDialog width={420} cautious handsDeny="never" final title={t('shell.macwifi.removeTitle')} detail={t('shell.macwifi.removeDetail')} okLabel={t('shell.macwifi.removeYes')} onOk={remove} onCancel={close} />;
  }
  const busy = s.at === 'work' || s.at === 'removing';
  const [title, detail] = PANELS[s.at];
  return (
    <View handsDeny="never" onClick={busy ? undefined : close} style={{ position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, backgroundColor: 'rgba(0,0,0,0.3)', alignItems: 'center', justifyContent: 'center' }}>
      <View onClick={(e) => e.stopPropagation()} style={{ width: 420, padding: spacing.xl, gap: spacing.m, borderRadius: th.groupRadius + 2, backgroundColor: th.windowBg, border: `1px solid ${th.separator}`, boxShadow: '0 14px 36px rgba(0,0,0,0.45)' }}>
        <Text style={{ fontSize: typeScale.headline, fontWeight: 600, color: th.text, textAlign: 'start' }}>{t(title)}</Text>
        {detail ? <Line th={th}>{t(detail)}</Line> : null}
        {s.error ? <Line th={th}>{s.error}</Line> : null}
        {busy ? <ProgressBar value={s.progress} /> : (
          <View style={{ flexDirection: 'row', justifyContent: 'flex-end' }}><Button primary label={t('network.close')} onClick={close} /></View>)}
      </View>
    </View>
  );
}

export function MacWifiPrompt() {
  const s = useStore(step), st = useStore(macWifi);
  const tokens = useStore(shellTokens) || DEFAULT_TOKENS;
  const waits = useFirstStartOpen();       // the desktop chooser of a new account goes first
  if (!s || waits) return null;
  return (
    <ThemeContext.Provider value={tokens}>
      <OverlayLayer.Provider value="modal"><Steps s={s} st={st} th={tokens} /></OverlayLayer.Provider>
    </ThemeContext.Provider>
  );
}

// Store → For this computer. glyph: the Store's drawn tile.
export function MacWifiCard({ glyph, boxStyle }) {
  const th = useTheme();
  const st = useStore(macWifi);
  useEffect(() => { refreshMacWifi(); }, []);
  if (!st.match) return null;
  const isAdmin = admin.available();
  const card = cardOf(st);
  return (
    <View style={boxStyle(th, { gap: spacing.s, padding: spacing.l })}>
      <View style={{ flexDirection: 'row', alignItems: 'flex-start', gap: spacing.m }}>
        {glyph}
        <View style={{ flex: 1, minWidth: 0, gap: 3 }}>
          <Text style={{ fontSize: typeScale.body, fontWeight: 600, color: th.text, textAlign: 'start' }}>{t('shell.macwifi.card')}</Text>
          {card.lines.map((k) => <Text key={k} style={{ fontSize: typeScale.callout, color: th.text, lineHeight: 1.4, textAlign: 'start' }}>{t(k, card.vars)}</Text>)}
          <Text style={{ fontSize: typeScale.callout, color: th.textDim, lineHeight: 1.4, textAlign: 'start' }}>{t('shell.macwifi.flaws')}</Text>
        </View>
        <View style={{ gap: spacing.s, alignItems: 'stretch' }}>
          {card.act === 'rebuild' || card.act === 'prepare'
            ? <Button handsDeny="never" disabled={!isAdmin} label={t('shell.macwifi.rebuild')} onClick={card.act === 'prepare' ? () => step.set({ at: 'prepare' }) : build} /> : null}
          {card.remove ? <Button disabled={!isAdmin} label={t('shell.macwifi.removeYes')} onClick={() => step.set({ at: 'remove' })} />
            : <Button disabled={!isAdmin || card.act !== 'install'} label={t('shell.macwifi.yes')} onClick={() => step.set({ at: 'ask' })} />}
        </View>
      </View>
    </View>
  );
}

let started = false;
export function startMacWifi() {
  if (started || typeof lord === 'undefined' || !lord.hwinfo || typeof lord.hwinfo.macWifi !== 'function' || typeof lord.greeter !== 'undefined') return;
  started = true;
  if (!refreshMacWifi().match) return;
  admin.onEvent((text) => { if (text === 'pkg changed') refreshMacWifi(); });
  setTimeout(() => { if (!step.get() && shouldAsk(refreshMacWifi(), settings.get().macWifi, admin.available())) step.set({ at: 'ask' }); }, 4000);
}
