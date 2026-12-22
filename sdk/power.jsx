// power.jsx — Restart… and Shut Down… from the session (0.8.1; docs/SESSIONS.md, "Restart and Shut
// Down from a session").
//
// session.restart() / session.shutdown() open <PowerDialog>, which a theme renders in the «modal»
// layer inside its ThemeProvider (so the sheet takes the theme's colors; default and classic do):
// what will happen, a 60 s countdown that does it if nobody cancels, the apps still open and the
// other users logged in. Confirming asks lord-sessiond
// (root) through lord.session.power('reboot'|'poweroff'); lord-server runs nothing. The policy is
// decided there: alone, any user; with other users' sessions open, only an administrator. The sheet
// shows the same rule beforehand, and a refusal from lord-sessiond comes back as
// {t:'power', ok:false, why:'admin'}.
import { createElement as h, useEffect, useRef, useState } from 'react';
import { View, Text, addListener, mainDisplay } from '@lordos/runtime';
import { createStore, useStore } from './store.js';
import { t } from './i18n.js';
import { useTheme } from './theme.js';
import { spacing, typeScale, controlSize } from './controls.jsx';
import { windows } from './windows.js';
import { windowAppName } from './apps.js';
import { remote } from './remote.js';
import { flushSession, resumeSession } from './sessionrestore.jsx';
import { countdownEnds } from './powermodel.js';
import { dialogStack } from './dialogkeys.js';

export const POWER_SECONDS = 60;
// null, or { action: 'reboot'|'poweroff', until (ms), state: 'ask'|'sent'|'denied'|'unavailable' }
export const powerAsk = createStore(null);

// Only in the session on the monitor: lord-sessiond reads requests from that one alone, so a session
// seen only through the remote desktop isn't offered Restart or Shut Down.
export const canPower = () => typeof lord.session !== 'undefined' && typeof lord.session.power === 'function' && lord.session.managed()
  && (typeof lord.session.onMonitor !== 'function' || lord.session.onMonitor());

// dpkg is installing (the Store's job, or apt in a terminal): a restart now leaves packages half done (0.8.10.3)
function updating() {
  try { return typeof lord.pkg?.installing === 'function' && !!lord.pkg.installing(); } catch (e) { return false; }
}

// opts.byTheme: a community theme's code asked (sdk/themeapi.js): the countdown cancels instead of confirming
export function askPower(action, opts) {
  if (action !== 'reboot' && action !== 'poweroff') return;
  // byAgent: an AI agent's input opened it (Hands, docs/HANDS.md): only the person confirms, the countdown cancels
  const byAgent = typeof lord !== 'undefined' && typeof lord.hands?.injecting === 'function' && !!lord.hands.injecting();
  powerAsk.set({ action, until: Date.now() + POWER_SECONDS * 1000, state: 'ask', byTheme: !!(opts && opts.byTheme), byAgent, updating: updating() });
}

// lord-sessiond's answers reach the session through the login screen's channel (RP_GREETER_IN);
// the login screen theme has its own handler, so this one is only set in a user session.
if (typeof lord.greeter === 'undefined') {
  globalThis.__lordGreeter = (json) => {
    let m = null;
    try { m = JSON.parse(json); } catch (e) { return; }
    if (m && m.t === 'power' && m.ok === false && powerAsk.get()) { resumeSession(); powerAsk.set((p) => (p ? { ...p, state: 'denied' } : p)); }
  };
}

// Who else is logged in, and may this user do it with them there?
function sessionInfo() {
  let me = null;
  try { me = (typeof lord.users !== 'undefined' ? lord.users.list().users : []).find((u) => u.self) || null; } catch (e) { me = null; }
  const st = remote.status();
  const others = [...new Set((st.sessions || []).map((s) => s.user).filter((u) => u && u !== me?.name))];
  return { others, admin: !!me?.admin };
}

function openApps(list) {
  const names = [];
  for (const w of list) {
    const n = windowAppName(w);
    if (n && !names.includes(n)) names.push(n);
  }
  return names;
}

function Button({ th, label, onClick, primary, disabled, final }) {
  const [hover, setHover] = useState(false);
  const bg = primary ? '#e5483f' : th.control;
  return h(View, {
    onClick: disabled ? undefined : onClick, onMouseEnter: () => setHover(true), onMouseLeave: () => setHover(false),
    handsFinal: final === true ? true : undefined,        // Restart / Shut Down: final in a lent window too
    style: { height: controlSize.regular, paddingHorizontal: 14, borderRadius: th.controlRadius ?? controlSize.radius, justifyContent: 'center', alignItems: 'center',
      backgroundColor: bg, opacity: disabled ? 0.45 : hover ? 0.85 : 1 },
  }, h(Text, { style: { fontSize: typeScale.body, fontWeight: 500, color: primary ? '#fff' : th.text, whiteSpace: 'nowrap' } }, label));
}

export function PowerDialog() {
  const ask = useStore(powerAsk);
  const list = useStore(windows);
  const th = useTheme();
  const [, tick] = useState(0);
  const [info, setInfo] = useState(null);
  const open = !!ask;
  useEffect(() => { setInfo(open ? sessionInfo() : null); }, [open, ask?.action]);
  const blocked = !!(info && info.others.length && !info.admin);
  const counting = open && ask.state === 'ask' && info && !blocked;

  const cancel = () => powerAsk.set(null);
  const confirm = () => {
    const p = powerAsk.get();
    if (!p || p.state !== 'ask' || blocked) return;
    flushSession();                                // what is open, before anything starts closing
    const sent = canPower() && lord.session.power(p.action);
    if (!sent) resumeSession();
    powerAsk.set({ ...p, state: sent ? 'sent' : 'unavailable' });
  };

  useEffect(() => {
    if (!counting) return undefined;
    const id = setInterval(() => {
      if (Date.now() >= powerAsk.get()?.until) {
        clearInterval(id);
        const p = powerAsk.get();
        if (p && !p.updating) p.updating = updating();            // started after the dialog opened
        if (countdownEnds(p) === 'cancel') { console.log(p.updating ? 'power: updates are being installed: the countdown ran out and was cancelled' : 'power: the countdown a community theme or an agent started ran out: cancelled'); cancel(); } else confirm();
      } else tick((n) => n + 1);
    }, 250);
    return () => clearInterval(id);
  }, [counting, ask?.until]);

  // it owns the keyboard as a dialog does, with its root known: an agent's Enter is refused before it gets here (hands.c)
  const token = useRef({}).current, root = useRef(null);
  useEffect(() => {
    if (!open) return undefined;
    dialogStack.open(token, null, true);
    dialogStack.setNode(token, root.current);
    return () => dialogStack.close(token);
  }, [open]);
  useEffect(() => {
    if (!open) return undefined;
    return addListener('keydown', (e) => {
      if (typeof lord.hands?.injecting === 'function' && lord.hands.injecting()) return;   // never an agent's key
      if (e.key === 'Escape') cancel();
      else if (e.key === 'Enter') confirm();
    });
  }, [open, blocked]);

  if (!ask) return null;
  const reboot = ask.action === 'reboot';
  const left = Math.max(0, Math.ceil((ask.until - Date.now()) / 1000));
  const apps = openApps(list);
  const a = mainDisplay();
  const lines = [];
  const say = (text, color) => lines.push(h(Text, { key: lines.length, style: { fontSize: typeScale.body, color: color || th.textDim, lineHeight: 1.4, textAlign: 'start' } }, text));
  if (ask.state === 'sent') say(t(reboot ? 'shell.power.restarting' : 'shell.power.shuttingDown'));
  else if (ask.state === 'unavailable') say(t('shell.power.unavailable'), '#e5483f');
  else if (ask.state === 'denied' || blocked) {
    if (info?.others.length) say(t('shell.power.others', { count: info.others.length, list: info.others.join(', ') }));
    say(t(reboot ? 'shell.power.needAdminRestart' : 'shell.power.needAdminShutdown'), '#e5483f');
  } else {
    // with updates being installed the clock never restarts it (countdownEnds), so it isn't said
    if (!ask.updating) say(t(reboot ? 'shell.power.restartCountdown' : 'shell.power.shutdownCountdown', { count: left }));
    if (ask.updating) say(t('shell.power.updating'), '#e5483f');
    if (apps.length) say(t('shell.power.apps', { list: apps.join(', ') }));
    if (info?.others.length) say(t('shell.power.others', { count: info.others.length, list: info.others.join(', ') }));
  }
  const asking = ask.state === 'ask' && !blocked;
  return h(View, {
    ref: root, handsDeny: true,                    // shutting down or restarting is the person's own (docs/HANDS.md)
    onClick: ask.state === 'sent' ? undefined : cancel,
    style: { position: 'absolute', left: a.x, top: a.y, width: a.w, height: a.h, backgroundColor: 'rgba(0,0,0,0.3)', alignItems: 'center', justifyContent: 'center' },
  }, h(View, {
    onClick: (e) => e.stopPropagation(),
    style: { width: 400, padding: spacing.xl, gap: spacing.s, borderRadius: (th.groupRadius ?? 10) + 2, backgroundColor: th.windowBg, border: `1px solid ${th.separator}`,
      boxShadow: '0 14px 36px rgba(0,0,0,0.45)' },
  },
  h(Text, { style: { fontSize: typeScale.headline, fontWeight: 600, color: th.text, textAlign: 'start' } },
    t(reboot ? 'shell.power.restartTitle' : 'shell.power.shutdownTitle')),
  ...lines,
  ask.state === 'sent' ? null : h(View, { style: { flexDirection: 'row', justifyContent: 'flex-end', gap: spacing.s, marginTop: spacing.m } },
    h(Button, { th, label: t('shell.power.cancel'), onClick: cancel }),
    asking ? h(Button, { th, primary: true, final: true, label: t(reboot ? 'shell.power.restart' : 'shell.power.shutdown'), onClick: confirm }) : null)));
}
