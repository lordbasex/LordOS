// hands.jsx — "Hands" (Manos): an AI agent uses the desktop (docs/HANDS.md; approved by the maintainer on 2026-11-26).
//
// lord-server decides everything (server/src/hands/hands.c): whether a client may act, where a click or a key may land,
// the rate. The shell answers what only it knows, through __lordHands(op, json) → JSON text:
//   status, windows                  the displays; windows_context's list (sdk/handsmodel.js windowsList)
//   read {window, filter, depth}     read_window: the UI tree as text with ref_N ids (handsmodel.js serializeTree)
//   find {window, query}             find
//   apps {window}                    the surfaces of that window that may be an isolated system app's (their node ids):
//                                    lord-server asks each app for its own tree (sec/broker.h BOP_HANDS_TREE) and gives
//                                    the answers to read and find as "apps" (sdk/handsappmodel.js)
//   resolve {ref}                    a ref's node and box, and whether it is a secret field; a ref of an isolated app's
//                                    node answers { app: { node, ref } }: lord-server asks that app where it is now
//   target {node}                    whether what is at that node belongs to an allowed app
//   focus                            whether the keys would go to a password field, a denied node, an allowed app
//   setvalue {ref, value}            form_input: the control's own setter (handsSetValue), never a password field
//   window {window}                  a window's frame node, box and sheets (a screenshot of it)
//   region {x, y, w, h}              whether a region shows some of an allowed window or a surface tied to one
//   blackout                         the nodes an allowlisted screenshot paints black (other apps' windows, the Dock…)
//   open {app}, openPath {path}, close {window}, log {app, pattern, max}
//   turn {window, front}             Handoff (docs/HANDS.md "Passing the turn"): what lord-server watches while it is the
//                                    person's turn: the window gone, its title, whether it shows a person-only surface,
//                                    the dialog that owns the keyboard, a system prompt up. Never what is in them.
// Each op gets the allowlist ("allow") from lord-server and applies it. The tree never holds the system band, a
// handsDeny node or a password's value (handsmodel.js).
//
// What the person sees, always drawn by LordOS and never by a theme:
//   <HandsPrompt />   in the system layer: "A program running on your account asked to control your computer", the name
//                     and the program path it reports (not verified: same-user programs can't be told apart), This
//                     session / Deny. One prompt per connection, answered only by the person's real input.
//   <HandsBanner />   in the agent layer (105, above every layer a theme draws in), on every display while an agent is
//                     connected: "<client> is using your computer" and Stop. Ctrl+Alt+Esc stops every agent too. While
//                     an agent has handed the turn to the person (Handoff): "Your turn", the agent's message as its own
//                     words, "Done, continue" (lord.hands.resume, refused to an agent's input) and Stop. While the
//                     agent is connected and silent (status().idle) it folds into a small pill, "<client> ·
//                     connected", with its own Stop; whole again before the agent's next call is served. After a Stop
//                     or the panic key: "Hands is paused" with Resume (lord.hands.unhold, the person's only) where
//                     the bar was, until they resume; hidden, it stays as a small "Hands is paused" pill.
//   <HandsCursor />   the agent's own cursor (docs/HANDS.md "The agent's cursor"): a violet arrow labelled with the name
//                     the client gave, "· reported", in a layer of its own below the system band (99.5), built once out
//                     of React's sight; lord-server moves it from C (server/src/hands/handscur.h). It also tells
//                     lord-server Settings → AI → Hands → Agent motion and reduce motion.
// Settings → AI → Hands turns it on for good (docs/HANDS.md "Staying on"; step 3 of the Hands plan): the person asks for
// the change (lord.hands.confirm), the screen locks, and their password on the login screen applies it. lord-server keeps
// the switch, the levels and the token's digest in a file out of lord.fs's reach; the shell only starts serving when it
// sees the grant on (it holds the allowlist the person chose, settings.hands.allow). Where no login screen can confirm
// (a session lord-sessiond doesn't drive), Hands is on for the session only, as before.
import { createElement as h, Fragment, useEffect, useMemo, useRef, useState } from 'react';
import { View, Text, Image, screen, hostRoots, instanceOf, overlayTree, addListener } from '@lordos/runtime';
import { createStore, useStore } from './store.js';
import { t, appName } from './i18n.js';
import { settings } from './settings.js';
import { windows, wm, getApp, listApps, windowTitle, appContentNodes, onActiveDesktop, setAgentLaunchGate } from './windows.js';
import { textFocusBox } from './components.jsx';
import { SecretField, closeSecret, forgetSecret } from './secretfield.jsx';
import { openFileWithApps } from './sysopen.js';
import { launchApp, launcherAppsNow, windowLinuxApp } from './apps.js';
import * as fs from './fs.js';
import {
  serializeTree, findNodes, readParts, displayBoxOf, layerParts, hasDialog, handDialogs, makeRefs, own, allowed, appOfWindow, windowsList, matchApp, filterLog, SYSTEM_Z, blackoutNodes, unionBox,
  reachUp, softDenied, hardDenied, setLentWindow, lendTarget, setOpen, openLevel, describeTarget, grantView, shouldServe, confirmLines, androidAsk,
  codeWindowKind, typedIntoWord, pausedNotice, bannerSize, androidOpenStep, launchedWindow,
  setterError, shownApp, windowKind, runningIsolated, unframedWindow,
} from './handsmodel.js';
import { TERMINAL_EMULATOR_IDS, isTerminalProgram } from './launchergridmodel.js';
import { appEntries, parseAppReply, makeAppProxies } from './handsappmodel.js';
import { focusedNode } from './focus.js';
import { dialogStack } from './dialogkeys.js';
import { appDenied, appNever, appLendable, LENDABLE_APPS, LENDABLE_SETTINGS, deepLinkNever } from './handsdeny.js';
import { sound } from './sound.js';
import { refreshAndroidSys, androidLaunchGate, agentTurn } from './androidsys.js';
import { androidPackageOfDesktop } from './androidsysmodel.js';
import { LOADING_APP as ANDROID_LOADING } from './android.js';
import { desktopEvents } from './handseventsmodel.js';
import { notifications } from './notify.js';
import { windowSheetCount, LAYERS } from './layers.js';

const api = () => (typeof lord !== 'undefined' && lord.hands && typeof lord.hands.serve === 'function' ? lord.hands : null);
export const handsStatus = createStore({ on: false, qa: false, allow: [], clients: [], events: 0 });
export const handsStopped = createStore(null);          // why the agents were stopped last ('stop', 'panic', 'locked', 'off')
// the banner's size as the person wants it (handsmodel.js bannerSize): null, 'open' (they clicked the pill) or 'fold'
// (they made the bar smaller); forgotten whenever lord-server's word on idle changes, so a silent agent that calls
// again always shows the whole bar
const bannerWish = createStore(null);
// the person hid the "Hands is paused" notice: it stays as a small pill; a new stop shows the notice again
const pausedHidden = createStore(false);
let idleSeen;
handsStatus.subscribe(() => {
  const st = handsStatus.get();
  if (st.idle !== idleSeen) { idleSeen = st.idle; if (bannerWish.get() !== null) bannerWish.set(null); }
  if (st.hold !== true && pausedHidden.get()) pausedHidden.set(false);
});

// ---- the person's choices ----

export const handsAllowSaved = () => {
  const a = (settings.get().hands || {}).allow;
  return Array.isArray(a) ? a.filter((x) => typeof x === 'string' && /^[A-Za-z0-9._:#@+-]{1,128}$/.test(x)).slice(0, 16) : [];
};
// serving in this session: lord-server refuses on where a login screen can confirm and the person's grant is off; off is
// a pause (the grant stays, and the next session serves again)
export function setHandsOn(on, allow = handsAllowSaved()) {
  const a = api();
  if (!a) return;
  try { a.serve(!!on, allow); } catch (e) { /* an older lord-server */ }
  refreshHands();
}
export function setHandsAllow(list) {
  const allow = (list || []).slice(0, 16);
  settings.set((s) => ({ ...s, hands: { ...(s.hands || {}), allow } }));
  const st = handsStatus.get();
  if (st.on) setHandsOn(true, allow);
}
// Settings → AI → Hands → Agent motion: 'human' (the default on the live desktop) or 'machine'; kept with the person's
// settings (HandsCursor tells lord-server; a client's own choice, lordos-mcp's hands_mode, wins for that client)
export const handsMotionSaved = () => ((settings.get().hands || {}).motion === 'machine' ? 'machine' : 'human');
export function setHandsMotion(m) {
  const motion = m === 'machine' ? 'machine' : 'human';
  settings.set((s) => ({ ...s, hands: { ...(s.hands || {}), motion } }));
}
// Settings → AI → Hands, "Let Alma use this computer" (docs/HANDS.md "Alma as a client"): part of the grant
// (handsPersist().almaUse), changed like a ceiling: asked for with confirmHands and applied by the person's password.
// lord-server obeys it: off, Alma's client is never created. (Nothing of it is kept in settings.json.)
// ---- levels (docs/HANDS.md "Levels"; step 2 of the Hands plan) ----
// The person's ceiling for each kind of agent: 'readonly', 'safe', 'approve' (the default) or 'full'. Part of the
// persistent grant (lord-server's own file, hands/handsgrant.h), never of settings.json: a change is asked for with
// confirmHands and applied by the person's password on the login screen. A connection may ask for less, never more.
export const HANDS_LEVELS = Object.freeze(['readonly', 'safe', 'approve', 'full']);
export const HANDS_AGENTS = Object.freeze(['claude', 'alma', 'other']);
// what the page shows and what a change is compared with: status().persist, or the defaults (an older lord-server, the
// QA desktop): { on, lockable, levels: { other, claude, alma }, pending: null | { on, levels, left } }
export const handsPersist = (st = handsStatus.get()) => grantView(st && st.persist);
// asks lord-server for the change: it waits, and LordOS's own prompt (HandsConfirm, in the system band) asks for the
// login password that applies it. → 0 waiting (the prompt shows), 1 applied at once (an account with no password: only
// turning a kept grant off or lowering it), -1 a bad level, -2 nothing to confirm with here, -3 nothing would change, -4
// refused (an agent's input), -5 a password is being checked right now
export function confirmHands(want) {
  const a = api();
  if (!a || typeof a.confirm !== 'function') return -2;
  const w = grantView(want);
  let r = -4;
  try { r = a.confirm(w.on, w.levels.other, w.levels.claude, w.levels.alma, w.almaUse, w.android.other, w.android.claude); } catch (e) { r = -4; }
  if (r === 0) handsConfirmResult.set(null);
  refreshHands();
  return r;
}
// the answer to the password the person typed in the prompt: null (none yet, or a new change), 'checking', or what the
// root helper said: { result: 'wrong' | 'locked' | 'nopassword' | 'busy' | 'failed', seconds } ('ok' closes the prompt),
// or { result: 'closed' }: the prompt closed by itself (five minutes, the lock), said on the Settings page
export const handsConfirmResult = createStore(null);
let confirmedAt = 0;                        // when the last password was taken (the prompt then closes for that reason)
// the person typed their password into a secret field (sdk/secretfield.jsx: its text never was in JavaScript); its
// handle goes to lord.hands.confirmPassword, which hands the text to the root helper in C and wipes it. → true when sent
export function sendHandsPassword(handle) {
  const a = api();
  if (!a || typeof a.confirmPassword !== 'function' || !(handle > 0)) return false;
  let sent = false;
  try { sent = a.confirmPassword(handle) === true; } catch (e) { sent = false; }
  forgetSecret(handle);                     // consumed (or wiped) natively either way
  handsConfirmResult.set(sent ? 'checking' : { result: 'refused', seconds: 0 });
  return sent;
}
// "Turn back on" after a Stop, the panic key or a pause (no password: the grant never left): the token is taken again
// and this session serves. Refused to an agent's input (lord.hands.unhold, lord.hands.serve)
// → false when lord-server refused it (an agent's input came last): nothing changed, and the notice stays
export function resumeHandsGrant() {
  const a = api();
  if (a && typeof a.unhold === 'function') { try { a.unhold(); } catch (e) { refreshHands(); return false; } }
  handsStopped.set(null);
  setHandsOn(true);
  return true;
}
export function cancelHandsConfirm() { const a = api(); if (a && typeof a.confirmCancel === 'function') { try { a.confirmCancel(); } catch (e) { /* gone */ } } handsConfirmResult.set(null); refreshHands(); }
// the person's answer to an approval (lord.hands.approve: refused to an agent's input)
export function approveHands(id, yes) { const a = api(); if (a && typeof a.approve === 'function') { try { a.approve(id, !!yes); } catch (e) { /* refused or gone */ } } refreshHands(); }
// the answer to "Let <agent> use <Android app>?": 'no' (not now), 'open' (while that window is open) or 'always' (the app,
// for that kind of agent, in the grant); ask: before each click, key and text (lord.hands.approveApp: refused to an agent)
export function approveHandsApp(id, how, ask) { const a = api(); if (a && typeof a.approveApp === 'function') { try { a.approveApp(id, how, ask !== false); } catch (e) { /* refused or gone */ } } refreshHands(); }
// Settings: an "Always for this app" taken back. agent: 'claude' | 'other'
export function forgetHandsAndroid(agent, pkg) { const a = api(); if (a && typeof a.androidForget === 'function') { try { a.androidForget(agent, pkg); } catch (e) { /* refused */ } } refreshHands(); }
// the name the launcher shows for an Android package ('' none): the app's own words, so it never goes without the package
export function androidLabel(pkg) {
  let a = null;
  try { a = launcherAppsNow().find((x) => x.id === `desktop:waydroid.${pkg}`); } catch (e) { a = null; }
  return cut(String((a && a.name) || '').replace(/[\u0000-\u001f\u007f-\u009f\u200b-\u200f\u2028-\u202e\u2060-\u206f\ufeff]/g, ' ').trim(), 40);
}
// the action log's last lines, oldest first (lord.hands.log: the person's only), or []
export function handsLog() {
  const a = api();
  if (!a || typeof a.log !== 'function') return [];
  try { const l = a.log(); return Array.isArray(l) ? l.filter((x) => typeof x === 'string').slice(-400) : []; } catch (e) { return []; }
}
// ---- the audit trail (lord.hands.audit*, docs/HANDS.md "The audit trail"): the person's only. Every call here is
// refused natively to an agent's input; a refusal reads as "nothing" (null, false, -1), never as an error on screen ----
// {ready, schema, session, lastSeq, bytes: {actions, reads, control}, dropped, inputs, days, mb, limits} or null
export function handsAuditInfo() {
  const a = api();
  if (!a || typeof a.auditInfo !== 'function') return null;
  try { return a.auditInfo() || null; } catch (e) { return null; }
}
// one page of a stream ('actions', 'reads', 'control'): {text, seg, off, done} or null
export function handsAuditPage(stream, seg = 0, off = 0, from = 0, to = 0, after = 0) {
  const a = api();
  if (!a || typeof a.auditRead !== 'function') return null;
  try { return a.auditRead(String(stream), seg, off, from, to, after) || null; } catch (e) { return null; }
}
export function setHandsAudit({ inputs, days, mb }) {
  const a = api();
  if (!a || typeof a.auditSet !== 'function') return false;
  try { return a.auditSet(!!inputs, Math.round(days), Math.round(mb)) === true; } catch (e) { return false; }
}
export function clearHandsAudit() {
  const a = api();
  if (!a || typeof a.auditClear !== 'function') return -1;
  try { return a.auditClear(); } catch (e) { return -1; }
}
export function handsAuditExported(n, format, system) {
  const a = api();
  if (a && typeof a.auditExported === 'function') { try { a.auditExported(n, String(format), !!system); } catch (e) { /* refused */ } }
}
// what a failed call told the agent (this version's sentence), '' unknown
export function handsAuditSentence(result, refusal) {
  const a = api();
  if (!a || typeof a.auditSentence !== 'function') return '';
  try { return String(a.auditSentence(String(result || ''), String(refusal || '')) || ''); } catch (e) { return ''; }
}
// the window is a terminal's: LordOS's own, or a Linux terminal emulator's (its Wayland app id is a known emulator's, or
// its .desktop entry says TerminalEmulator or Terminal=true): what is typed there runs
// what is typed, pasted or dropped in the window may run: a terminal's, any Linux or X11 app's that is not a listed
// browser or a LordOS web app, a machine's (handsmodel.js codeWindowKind: fail closed, LordOS can't see inside them)
const codeWindow = (id) => { const w = id ? wm.get(id) : null; return !!w && (terminalWindow(id) || codeWindowKind(w) !== ''); };
const terminalWindow = (id) => {
  const w = id ? wm.get(id) : null;
  if (!w) return false;
  if (appOfWindow(w) === 'terminal') return true;
  const aid = w.args && w.args.appId;
  if (!aid) return false;
  if (TERMINAL_EMULATOR_IDS.has(String(aid).toLowerCase().replace(/\.desktop$/, ''))) return true;
  let a = null;
  try { a = windowLinuxApp(aid); } catch (e) { a = null; }
  return !!a && isTerminalProgram({ ...a, kind: 'linux' });
};
// a person-only app as the agent whose call is answered now sees it: at `full` only the ones no level opens
const appClosed = (id) => (openLevel() ? appNever(id) : appDenied(id));
// the same test for an app the agent's input would open from a launcher, the Dock or a desktop icon (apps.js launchApp):
// only while an agent's input is being delivered; the person's own launches never ask
setAgentLaunchGate((id, args) => {
  let agent = false;
  try { agent = typeof lord !== 'undefined' && typeof lord.hands?.injecting === 'function' && !!lord.hands.injecting(); } catch (e) { agent = true; }
  if (!agent) return false;
  // a deep link into Settings: a page no level opens (Privacy, Sharing) is refused as a launch is (an own, plain string)
  const neverPage = deepLinkNever(id, args);
  if (!neverPage && !appClosed(id)) return false;
  // the agent's call answers this refusal and its reason, as open_app's (hands.c hands_refuse_delivery)
  const word = neverPage || appNever(id) ? 'person-only' : 'hidden-from-agent';
  try { if (typeof lord.hands?.refuseInput === 'function') lord.hands.refuseInput(word); } catch (e) { /* refused anyway */ }
  console.log(`hands: an agent's input does not open ${id} (${word})`);
  return true;
});
const logApp = (id) => { const b = String(id || '').split('#')[0]; return /^[A-Za-z0-9._:@+-]{1,128}$/.test(b) ? b : ''; };
// the app a record names a window by: an isolated LordOS app's own id (lord-server's word, handsmodel.js shownApp), as
// windows_context names it; before, a record said "linux" for Mail's window while its kind said "package" (QA ws219,
// AUD-1). Under an allowlist it stays the word the allowlist matched.
const recApp = (id, allow) => (id ? logApp(shownApp(wm.get(id) || { id }, allow)) : '');

// (the audit trail, docs/HANDS.md) a window for a record: its id, its kind in closed words and its title; no title of a
// window whose inside an agent never sees (a person-only app, a protected window): the record says only which app
const REC_ID = /^[A-Za-z0-9._:#@+-]{1,128}$/;
function recWindow(id) {
  const w = id ? wm.get(id) : null;
  if (!w) return {};
  const a = w.args || {};
  const app = appOfWindow(w);
  const wkind = a.surface ? (a.web ? 'web' : a.pkg ? 'package' : 'linux') : codeWindowKind(w) === 'vm' ? 'machine' : getApp(app)?.isolated ? 'isolated' : 'native';
  const closed = !!w.protected || !!appDenied(app);
  return { win: REC_ID.test(String(id)) ? String(id) : '', wkind, title: closed ? '' : String(windowTitle(w) || '').slice(0, 200) };
}

export function stopHands() { const a = api(); if (a) { try { a.stop(); } catch (e) { /* gone */ } } refreshHands(); }
export function answerHands(bus, yes) { const a = api(); if (a) { try { a.answer(bus, !!yes); } catch (e) { /* gone */ } } refreshHands(); }
export function refreshHands() {
  const a = api();
  if (!a) return;
  try { const st = a.status(); if (st) { setLentWindow(st.grant && st.grant.window, st.grant && st.grant.key); handsStatus.set(st); } } catch (e) { /* older lord-server */ }
}

globalThis.__lordHandsEvent = (json) => {
  let e;
  try { e = JSON.parse(json); } catch (err) { return; }
  if (e.t === 'clients' && e.status) { setLentWindow(e.status.grant && e.status.grant.window, e.status.grant && e.status.grant.key); handsStatus.set(e.status); }
  else if (e.t === 'stopped') { handsStopped.set(typeof e.why === 'string' ? e.why : 'stop'); pausedHidden.set(false); }
  else if (e.t === 'grant') { if (e.on === true) handsStopped.set(null); refreshHands(); }    // a confirmed change
  else if (e.t === 'confirm') {             // the root helper's word on the password typed (closed words and a number)
    const result = ['ok', 'wrong', 'locked', 'nopassword', 'busy', 'failed'].includes(e.result) ? e.result : 'failed';
    if (result === 'ok') confirmedAt = Date.now();
    handsConfirmResult.set(result === 'ok' ? null : { result, seconds: Number.isFinite(e.seconds) && e.seconds > 0 ? Math.floor(e.seconds) : 0 });
    refreshHands();
  }
  else if (e.t === 'log' && typeof e.line === 'string' && /^hands: [a-z0-9_ -]+$/.test(e.line)) console.log(e.line);   // closed words and numbers (a grant's)
};

// ---- the tree ----

const refs = makeRefs();
// the session's stand-ins for the nodes of isolated system apps (docs/HANDS.md "Isolated apps"): what their own engines
// told lord-server about their windows, each under the surface that shows it
const appNodes = makeAppProxies();
// lord-server's answers for this read ("apps": [{ node, ox, oy, r }]) → opts.app for serializeTree and findNodes
function appSplice(list) {
  const by = new Map();
  for (const x of Array.isArray(list) ? list.slice(0, 16) : []) {
    if (!x || typeof x.node !== 'number' || by.has(x.node)) continue;
    const r = parseAppReply(x.r);
    if (r && !r.error) by.set(x.node, { ox: x.ox, oy: x.oy, r });
  }
  if (!by.size) return undefined;
  return (n, box, depth, win) => {
    const got = n && typeof n.id === 'number' ? by.get(n.id) : null;
    if (!got || !box) return null;
    appNodes.unfocus(n);
    return appEntries(got.r, { ox: got.ox, oy: got.oy, clip: box, depth, win, proxy: (ref, flags) => appNodes.get(n, ref, flags) });
  };
}
// the surfaces (a Linux or an isolated app's window) under roots that an agent may read: not hidden, not in a person-only
// or protected place
function surfacesOf(roots, lent, key) {
  const out = [];
  const walk = (n, d) => {
    if (!n || d > 200 || out.length >= 8 || n.deleted || n.hidden || (n.style && n.style.display === 'none')) return;
    if (n.type === 'surface') { if (typeof n.id === 'number' && n.id > 0 && !deniedOrProtected(n, lent, key)) out.push(n.id); return; }
    for (let c = n.first; c; c = c.next) walk(c, d + 1);
  };
  for (const r of roots || []) if (r && r.node && (r.z || 0) < SYSTEM_Z) walk(r.node, 0);
  return out;
}
const boxOf = (n) => { try { const b = lord.getLayout(n.id); return Array.isArray(b) && b.length >= 4 ? b : null; } catch (e) { return null; } };
// the window a host instance is in (its WindowShell's lordWin), and the layer it hangs from
function placeOf(inst) {
  let win = null, z = 0;
  for (let n = inst, d = 0; n && d < 4096; d++) {
    if (!win && own(n.props, 'lordWin')) win = own(n.props, 'lordWin');
    const up = n.parent || n.host || null;
    if (!up) break;
    if (up.isContainer) { z = up.layer || 0; break; }
    n = up;
  }
  return { win, z };
}
// (the audit trail, QA Round 7 A-2) a node of a shell surface that is no window's (Search, the launcher, the Dock, the
// menu bar, a shell menu or sheet): the layer's name, for the record to say win_kind "shell" and that name instead of the
// window in front (the Return that locked the screen was written down as a key to Notes). A window's own menus and
// sheets (lordWin, handsWin) and the desktop (layer 0) give null: the record names the window as before.
const LAYER_WORD = new Map(Object.entries(LAYERS).map(([k, v]) => [v, k]));
function shellPlace(inst) {
  for (let n = inst, d = 0; n && d < 4096; d++) {
    if (own(n.props, 'lordWin') || own(n.props, 'handsWin')) return null;
    const up = n.parent || n.host || null;
    if (!up) return null;
    if (up.isContainer) return up.layer > 0 && up.layer < SYSTEM_Z ? LAYER_WORD.get(up.layer) || null : null;
    n = up;
  }
  return null;
}
const shellRec = (word) => ({ wkind: 'shell', title: word });
const appOfId = (id) => appOfWindow(wm.get(id) || { id });
const frontWindow = () => { try { return wm.focused(); } catch (e) { return null; } };
// what is at a host instance belongs to an allowed app: its window's, or for the menu bar, menus and sheets the window
// in front's; never the Dock, the launcher, the desktop or a notification under an allowlist
function instAllowed(inst, allow) {
  if (!Array.isArray(allow) || !allow.length) return true;
  const { win, z } = placeOf(inst);
  if (win) return allowed(allow, appOfId(win));
  if (z === 20 || z === 50 || z === 60) { const f = frontWindow(); return !!f && allowed(allow, appOfId(f)); }
  return false;
}
// the node, or one it is inside, is protected, denied (a person-only surface only when not in the window lent to this
// agent: lent, its id; and one of the surfaces the person lent with it: key, lord-server's grantKey), a secret field, or
// in the system band
const deniedOrProtected = (inst, lent, key) => {
  if (reachUp(inst, lent, key).reach === 'never') return true;
  for (let n = inst, d = 0; n && d < 4096; n = n.parent || n.host || null, d++) {
    const st = own(n.props, 'accessibilityState');
    if (st && own(st, 'secure') === true) return true;
    if (n.isContainer) return (n.layer || 0) >= SYSTEM_Z;
  }
  return false;
};
// Is it a secret field (a password's), itself or by a node it is in? Only this is refused as "password"; every other
// place deniedOrProtected names (a person-only app or surface, the system band, a protected window) is refused as
// "hidden-from-agent": keys with the Store in front were answered "password" though nothing there is one (QA 2026-12-14).
const secretField = (inst) => {
  for (let n = inst, d = 0; n && d < 4096; n = n.parent || n.host || null, d++) {
    const st = own(n.props, 'accessibilityState');
    if (st && own(st, 'secure') === true) return true;
    if (n.isContainer) return false;
  }
  return false;
};
const frameInst = (id) => { const node = wm.frameNode(id); return node ? instanceOf(node) : null; };
// the window is listed but has no frame in the tree (handsmodel.js unframedWindow): settling when it should be showing
const noFrame = (id) => { const w = wm.get(id); let shown = false; try { shown = !!w && onActiveDesktop(w); } catch (e) { shown = false; } return unframedWindow(w, shown); };
const layer = (z) => hostRoots().find((r) => r.z === z);

// the roots to read: "desktop" every layer below the system band; "" the window in front with the menu bar of its
// display, the open menus and the sheets; a window by its id that window and what is its own (handsmodel.js readParts)
function rootsFor(window, allow) {
  if (window === 'desktop') {
    if (Array.isArray(allow) && allow.length) {
      const out = windows.get().filter((w) => allowed(allow, appOfWindow(w)) && !w.minimized)
        .map((w) => ({ node: frameInst(w.id), z: 0, win: w.id, title: windowTitle(w) })).filter((r) => r.node);
      if (allowed(allow, appOfId(frontWindow()))) for (const z of [20, 50, 60]) { const l = layer(z); if (l) out.push(l); }
      return { roots: out };
    }
    return { roots: hostRoots().filter((r) => r.z < SYSTEM_Z) };
  }
  const id = window || frontWindow();
  if (!id || !wm.get(id)) return { error: 'not-found' };
  if (!allowed(allow, appOfId(id))) return { error: 'allowlist' };
  const f = frameInst(id);
  if (!f) return { error: noFrame(id) };
  const roots = [{ node: f, z: 0, win: id, title: windowTitle(wm.get(id)) }];
  const front = id === frontWindow();
  // a window named by its id is that window and what is its own; only "" (the one in front) comes with the menu bar,
  // and with the bar of the display it is on, not every display's (handsmodel.js readParts; QA ws224, F2)
  const parts = readParts(window, front);
  if (parts.bar) {
    const l = layer(20);
    if (l && l.node.first) roots.push({ ...l, clip: displayBoxOf(shownFrame(wm.get(id)), screen.displays) });
  }
  for (const z of [50, 60]) {
    const l = layer(z);
    if (!l || !l.node.first) continue;
    if (parts.open === 'all') roots.push(l);
    else for (const n of layerParts(l.node, id, parts.open)) roots.push({ node: n, z });
  }
  // its surfaces in any other layer (a sheet or a pop-up drawn outside 50 and 60), and those nested deeper there
  if (parts.open !== 'all') for (const n of windowSurfaces(id)) if (!roots.some((r) => r.node === n)) roots.push({ node: n, z: 50 });
  return { roots };
}

// where a window really is: a Linux window lord-server shows fullscreen covers its display (args.fullscreenRect, from
// lord-server's "fullscreen" event), whatever its own frame (the size it comes back to; BUG-30b of the ws170 QA)
const shownFrame = (w) => w.args?.fullscreenRect || (wm.frame ? wm.frame(w) : w);
function displayOf(w) {
  const f = w.args?.fullscreenRect || (w.maximized ? (wm.frame ? wm.frame(w) : w) : w);
  const cx = (f.x || 0) + (f.w || 0) / 2, cy = (f.y || 0) + (f.h || 0) / 2;
  const d = screen.displays.find((x) => cx >= x.x && cx < x.x + x.w && cy >= x.y && cy < x.y + x.h) || screen.displays[0];
  return d ? d.id : 0;
}
const kindOf = (w) => windowKind(w, (id) => !!getApp(id)?.package);

// open_app's launches waiting for their window: token → { before: the window ids then, app, desktopId }
const launches = new Map();
let launchSeq = 0;

const OPS = {
  status(a) {
    return { displays: screen.displays.map((d) => ({ id: d.id, name: d.name || '', x: d.x, y: d.y, w: d.w, h: d.h, scale: d.scale || 100, main: !!d.main })),
      width: screen.width, height: screen.height, focused: frontWindow(), allow: a.allow || [] };
  },
  windows(a) {
    const list = windows.get().map((w) => ({ ...w, frame: shownFrame(w) }));
    return { windows: windowsList(list, { focusedId: frontWindow(), displayOf, titleOf: (w) => windowTitle(w), allow: a.allow, kindOf }) };
  },
  apps(a) {
    const r = rootsFor(a.window || '', a.allow);
    if (r.error) return r;
    return { nodes: surfacesOf(r.roots, a.grant, a.grantKey) };
  },
  read(a) {
    appNodes.prune();
    refs.prune();
    const r = rootsFor(a.window || '', a.allow);
    if (r.error) return r;
    const f = textFocusBox();
    return { text: serializeTree(r.roots, { box: boxOf, refs, filter: a.filter, depth: a.depth, focused: (n) => n === f || (!!n && n.appFocused === true), lent: a.grant, lentKey: a.grantKey,
      app: appSplice(a.apps) }).text };
  },
  find(a) {
    const r = rootsFor(a.window || '', a.allow);
    if (r.error) return r;
    return { text: findNodes(r.roots, a.query, { box: boxOf, refs, lent: a.grant, lentKey: a.grantKey, app: appSplice(a.apps) }).text || '' };
  },
  resolve(a) {
    const n = refs.nodeOf(a.ref);
    if (!n || n.type === 'raw' || n.type === 'apptext') return { error: 'not-found' };
    if (n.app) {
      // a node of an isolated app: only its own engine knows where it is now (lord-server asks it: hands.c resolve)
      const sf = n.surface;
      if (!sf || sf.deleted) return { error: 'stale-ref' };
      if (!instAllowed(sf, a.allow)) return { error: 'allowlist' };
      if (deniedOrProtected(sf, a.grant, a.grantKey)) return { error: 'hidden-from-agent' };
      return { app: { node: sf.id, ref: n.aref } };
    }
    if (!instAllowed(n, a.allow)) return { error: 'allowlist' };
    const b = boxOf(n);
    if (!b) return { error: 'not-found' };
    const st = own(n.props, 'accessibilityState');
    const secure = deniedOrProtected(n, a.grant, a.grantKey) || !!(st && own(st, 'secure') === true);
    // `field`: the refusal's word (hands.c gate): "password" for a secret field, "hidden-from-agent" for any other such place
    return { node: n.id, x: b[0], y: b[1], w: b[2], h: b[3], secure, field: secretField(n), final: reachUp(n, a.grant, a.grantKey).final };
  },
  target(a) {
    const inst = a.node ? instanceOf(a.node) : null;
    const out = { allowed: inst ? instAllowed(inst, a.allow) : !(Array.isArray(a.allow) && a.allow.length) };
    // for the person's action log: the window's app, the control's role and (a control's only) name; a terminal says so
    if (inst) {
      const { win } = placeOf(inst);
      const f = win || frontWindow();
      const d = describeTarget(inst);
      out.app = recApp(f, a.allow);
      out.role = d.role;
      out.name = d.name;
      // (the audit trail) the window it is in (or the shell surface: shellPlace), and the control's own name and box
      const sp = win ? null : shellPlace(inst);
      Object.assign(out, sp ? { win: '', ...shellRec(sp) } : recWindow(f));
      out.label = d.label || '';
      const tb = d.node && !d.node.deleted ? boxOf(d.node) : null;
      if (tb) out.tbox = tb.slice(0, 4).map((v) => Math.round(v));
      // a terminal view wherever it is embedded, and a machine's screen (its console, a display, a guest's window)
      out.terminal = d.terminal || (inst.type === 'media' && !!win && codeWindowKind(wm.get(win)) === 'vm');
      // a place that runs what it is given: a value set here, a middle click's paste or a drag's drop is one (hands.c)
      out.code = out.terminal || (!!win && codeWindow(win));
      // a click or a value set here may run something in a terminal: anything in a terminal's window but the terminal
      // view itself (a Linux emulator's whole surface, whose menus are its own; LordOS Terminal's tabs and "+", its
      // preferences' "text sent at start", a profile's command), or a menu or pop-up of a terminal's window (Paste)
      const z = placeOf(inst).z;
      out.termAct = (!d.terminal && !!win && terminalWindow(win)) || (inst.type === 'surface' && !!win && terminalWindow(win))
        || (!d.terminal && !win && (z === 50 || z === 60) && !!f && terminalWindow(f));
      // (AW-1) what the approval prompt names: a terminal, an Android app, a machine, a Linux app (words only)
      out.into = typedIntoWord(win ? wm.get(win) : null, !!d.terminal || out.termAct);
    }
    return out;
  },
  // where a key would go: the text field with the keys and the node with the keyboard focus, each and every node it is
  // in (deniedOrProtected); their ids go back so lord-server checks them natively too (hands.c gate GATE_KEYS)
  focus(a) {
    const box = textFocusBox();
    let kf = null;
    try { kf = focusedNode(); } catch (e) { kf = null; }
    const f = frontWindow();
    const fi = f ? frameInst(f) : null;
    const held = [box, kf].filter((n) => n && !n.deleted);
    // a person-only app in front (sdk/handsdeny.js), or its frame in a denied place: no key, whatever holds the focus
    // (the window the person lent to this agent: its person-only surfaces are the agent's to type into, docs/HANDS.md)
    const lentFront = !!f && a.grant === f && appLendable(appOfId(f));
    const frontDenied = !!(f && appClosed(appOfId(f)) && !lentFront) || !!(fi && deniedOrProtected(fi, a.grant, a.grantKey));
    // the keys would go into a terminal (what is typed there runs): the call's risk is danger (hands.c gate)
    // (an embedded terminal view has them; or the window is a terminal's, a Linux app's or a machine's: codeWindow)
    const terminal = held.some((n) => n.type === 'terminal') || (!!f && codeWindow(f));
    const secure = held.some((n) => deniedOrProtected(n, a.grant, a.grantKey)) || frontDenied || !!(f && wm.get(f)?.protected);
    const nodes = held.map((n) => n.id).filter((id) => typeof id === 'number' && id > 0);
    // a dialog that owns the keyboard (Enter answers it): one an agent never answers (handsDeny, protected, the system
    // band), or one whose root isn't known, refuses every key (fail closed)
    let dialog = false, dialogNode = 0;
    if (dialogStack.owner() !== null) {
      const dn = dialogStack.ownerNode();
      dialog = !dn || dn.deleted || deniedOrProtected(dn, a.grant, a.grantKey);
      dialogNode = dn && !dn.deleted && typeof dn.id === 'number' ? dn.id : 0;
    }
    // the field's box only (where the agent cursor rests and pulses while it types), never what is in it
    const fb = box && !box.deleted ? boxOf(box) : null;
    // (the audit trail) where the keys go: the shell surface that holds them (Search's field), or the window in front;
    // "win" stays the window in front (the approval and the allowlist are decided by it)
    const sp = held.length ? shellPlace(held[0]) : null;
    // `field`: a secret field has the keys ("password"); else `secure` is a place that is the person's ("hidden-from-agent")
    // (AW-1) what the approval prompt names as where the keys go (words only): a shell surface's field (Search) is no
    // window's, so its prompt keeps the generic words
    const into = sp ? (held.some((n) => n.type === 'terminal') ? 'terminal' : '')
      : typedIntoWord(f ? wm.get(f) : null, held.some((n) => n.type === 'terminal') || (!!f && terminalWindow(f)));
    const field = held.some((n) => secretField(n));
    return { secure, field, nodes, dialog, dialogNode, into, box: fb ? fb.slice(0, 4) : null, terminal, app: recApp(f, a.allow), ...recWindow(f), ...(sp ? shellRec(sp) : null), win: f ? String(f) : '',
      allowed: !(Array.isArray(a.allow) && a.allow.length) || (!!f && allowed(a.allow, appOfId(f))) };
  },
  // (the audit trail) the window a look, a close or a handoff names ("" the one in front), for its record: its id, app
  // and kind, and its title unless it is a person-only or protected one. Nothing of what is in it.
  winfo(a) {
    const id = String(a.window || frontWindow() || '');
    if (!id || !wm.get(id) || !allowed(a.allow, appOfId(id))) return { win: /^[A-Za-z0-9._:#@+-]{1,128}$/.test(id) ? id : '' };
    return { app: recApp(id, a.allow), ...recWindow(id) };
  },
  setvalue(a) {
    const n = refs.nodeOf(a.ref);
    if (!n || n.type === 'apptext') return { error: 'not-found' };
    if (n.app) {
      const sf = n.surface;
      if (!sf || sf.deleted) return { error: 'stale-ref' };
      if (!instAllowed(sf, a.allow)) return { error: 'allowlist' };
      if (deniedOrProtected(sf, a.grant, a.grantKey)) return { error: 'hidden-from-agent' };
      return { app: { node: sf.id, ref: n.aref } };          // its own engine sets it (hands.c do_setvalue)
    }
    if (!instAllowed(n, a.allow)) return { error: 'allowlist' };
    const st = own(n.props, 'accessibilityState');
    if ((st && own(st, 'secure') === true) || secretField(n)) return { error: 'password' };
    if (deniedOrProtected(n, a.grant, a.grantKey)) return { error: 'hidden-from-agent' };
    // the final step's control: the person's (at `full` the agent's too: hands.c's gate counted it as danger first)
    if (reachUp(n, a.grant, a.grantKey).final && !openLevel()) return { error: 'final-action' };
    const set = own(n.props, 'handsSetValue');
    if (typeof set !== 'function') return { error: 'not-editable' };
    try { if (set(String(a.value)) === false) return { error: 'not-editable' }; } catch (e) { return { error: setterError(e) }; }
    return { ok: true };
  },
  window(a) {
    const id = a.window || frontWindow();
    const w = id ? wm.get(id) : null;
    if (!w || w.minimized) return { error: 'not-found' };
    if (!allowed(a.allow, appOfWindow(w))) return { error: 'allowlist' };
    const node = wm.frameNode(id);
    const b = node ? boxOf({ id: node }) : null;
    // its sheets (a modal of its own: Settings → Wallpaper's sheet, a file dialog), painted over it as Screenshots does
    const sheets = (wm.sheetNodes ? wm.sheetNodes(id) : []).filter((n) => typeof n === 'number' && n > 0);
    if (!b || !(b[2] >= 1 && b[3] >= 1)) return { error: noFrame(id) };
    // and its own open menus and pop-ups (a Dropdown's list, a context menu: Overlay's handsWin, in the popover and menu
    // layers, never the system band), painted over it, the capture grown to hold one that reaches past its edge
    // (ws170 QA BUG-17: Settings → AI → Voice's open language list was missing from the window's screenshot)
    const deep = (n) => {           // a pop-up's list hangs below its anchor's box: the box of everything in it
      const boxes = [];
      const walk = (x, d) => { if (!x || d > 64 || boxes.length > 2000) return; const bx = x.type === 'raw' ? null : boxOf(x); if (bx && bx[2] > 0 && bx[3] > 0) boxes.push(bx); for (let c = x.first; c; c = c.next) walk(c, d + 1); };
      walk(n, 0);
      return boxes.length ? unionBox(boxes[0], boxes.slice(1)) : null;
    };
    const pops = windowSurfaces(id).map((n) => ({ id: n.id, box: deep(n) })).filter((p) => p.box);
    const r = unionBox(b, pops.map((p) => p.box));
    return { node, x: r[0], y: r[1], w: r[2], h: r[3], sheets: [...sheets, ...pops.map((p) => p.id)].slice(0, 8) };
  },
  // with an allowlist: the region shows some of an allowed window, or of a menu, popover or sheet tied to one (handsWin);
  // everything else in it is painted black (blackout), as in a window's screenshot
  region(a) {
    const meets = (b) => !!b && a.x < b[0] + b[2] && a.x + a.w > b[0] && a.y < b[1] + b[3] && a.y + a.h > b[1];
    const shows = windows.get().some((w) => {
      if (w.minimized || !allowed(a.allow, appOfWindow(w))) return false;
      const node = wm.frameNode(w.id);
      return meets(node ? boxOf({ id: node }) : null);
    }) || tiedSurfaces(a.allow).some((n) => meets(boxOf(n)));
    return { shows };
  },
  // fail closed: everything is black but the allowed windows and the menus, popovers and sheets tied to one of them
  blackout(a) {
    const keep = new Set();
    for (const w of windows.get()) if (!w.minimized && allowed(a.allow, appOfWindow(w))) { const n = wm.frameNode(w.id); if (n) keep.add(n); }
    const kept = (n) => keep.has(n.id) || (typeof own(n.props, 'handsWin') === 'string' && allowed(a.allow, appOfId(own(n.props, 'handsWin'))));
    return { nodes: blackoutNodes(hostRoots().filter((r) => r.z < SYSTEM_Z), kept) };
  },
  open(a) {
    if (!a.app) return { error: 'not-found' };
    // LordOS's own apps first, then everything the launcher lists (Linux, Flatpak, web and guest apps), found as its
    // search finds them; a Linux app also by its plain .desktop Name and every Name[xx] it has (ws170 QA BUG-23)
    const own = listApps().map((x) => ({ id: x.id, name: appName(x) || x.name || x.id, plain: !x.package && !x.isolated }));
    const ownIds = new Set(own.map((x) => x.id));
    const rest = launcherAppsNow().filter((x) => !ownIds.has(x.id))
      .map((x) => ({ id: x.id, name: x.name || x.id, desktopId: x.desktopId, pkg: androidPackageOfDesktop(x.desktopId) || undefined,
        aliases: [x.nameC, ...String(x.names || '').split('\n')].filter(Boolean), plain: false }));
    const app = matchApp([...own, ...rest], a.app);
    if (!app) return { error: 'not-found' };
    if (!allowed(a.allow, app.id)) return { error: 'allowlist' };
    if (appClosed(app.id)) return { error: appNever(app.id) ? 'person-only' : 'hidden-from-agent' };   // a person-only app (sdk/handsdeny.js)
    if (app.plain) {
      const id = wm.open(app.id);
      return id ? { window: id, app: app.id } : { error: 'not-found' };
    }
    // an Android app: its open window comes forward; with Android stopped or paused the agent is told (handsmodel.js)
    if (app.pkg) {
      let st = null;
      try { st = refreshAndroidSys(); } catch (e) { st = null; }
      // (a pause already ordered counts as paused: the same gate the launch itself asks)
      const step = androidOpenStep(windows.get(), app.pkg, st && androidLaunchGate() === 'go' ? st : null);
      if (step.window) { wm.focus(step.window); return { window: step.window, app: app.id }; }
      if (step.error) return { error: step.error };
    }
    // an isolated LordOS app that is already running: the launcher only brings its window forward, so that window is the
    // answer (no new one will map; handsmodel.js runningIsolated)
    const had = getApp(app.id)?.isolated ? runningIsolated(windows.get(), app.id) : null;
    if (had) {
      if (!launchApp(app.id)) return { error: 'not-found' };
      return { window: had.id, app: app.id };
    }
    // an app that brings its own window (a Linux or Flatpak app, an isolated one): launched as the launcher does, and
    // its window is the one that appears next (hands.c waits for it through "ready", which names it; ws170 QA BUG-15)
    const before = new Set(windows.get().map((w) => w.id));
    // (an Android app whose launch was not taken: Android paused between the look above and now, sdk/android.js's gate)
    if (!launchApp(app.id)) return { error: app.pkg && androidLaunchGate() !== 'go' ? 'android-off' : 'not-found' };
    const token = `launch-${++launchSeq}`;
    launches.set(token, { before, app: app.id, desktopId: app.desktopId || '' });
    if (launches.size > 8) launches.delete(launches.keys().next().value);
    return { window: token, app: app.id };
  },
  openPath(a) {
    if (Array.isArray(a.allow) && a.allow.length) return { error: 'allowlist' };   // which app opens it isn't known before
    const home = fs.home();
    const p = String(a.path || '');
    if (!(p === home || p.startsWith(`${home}/`) || p.startsWith(`/media/`))) return { error: 'outside' };
    let st = null;
    try { st = fs.stat(p); } catch (e) { st = null; }
    if (!st) return { error: 'not-found' };
    if (st.dir) { wm.open('files', { new: true, args: { path: p } }); return { opened: true, folder: true }; }
    const ok = openFileWithApps(p, p.split('/').pop(), { untrusted: true });   // a file that would run is only shown in Files
    return { opened: !!ok };
  },
  close(a) {
    const w = wm.get(a.window);
    if (!w) return { error: 'not-found' };
    if (!allowed(a.allow, appOfWindow(w))) return { error: 'allowlist' };
    return { closed: wm.close(a.window) !== false };
  },
  // close_window and open_app wait for it to happen (hands.c PH_WAIT): the window is gone; how many nodes its tree has
  // now (0 before its frame and content are laid out). Only for the window the agent itself just closed or opened.
  // asking: the window is still there and shows a dialog or a sheet of its own, or a dialog window that belongs to it
  // (a Linux app's "Save changes?"): the app is asking, so close_window says so instead of waiting (QA ws219, H-1).
  // Only that one is there, nothing of what it says.
  gone(a) {
    const id = String(a.window || '');
    const w = wm.get(id);
    if (!w) return { gone: true };
    let asking = false;
    try {
      asking = dialogStack.get().some((d) => d.win === id) || wm.sheetNodes(id).length + windowSheetCount(id) > 0
        || windows.get().some((x) => x.id !== id && x.args && x.args.parent === id)
        // a sheet the app drew by hand inside its window says so with its role (handsmodel.js hasDialog; QA ws224, F5)
        || hasDialog(frameInst(id));
    } catch (e) { asking = false; }
    return { gone: false, asking };
  },
  // Handoff: one look at what the person's turn waits on. Only what the shell knows of the window (there, its title, a
  // person-only surface in it) and of the desktop (the dialog that owns the keyboard, a system prompt); no content, no
  // tree. front: no window named, the one in front then (its id goes back).
  turn(a) {
    let dialog = 0;
    if (dialogStack.owner() !== null) {
      const dn = dialogStack.ownerNode();
      dialog = dn && !dn.deleted && typeof dn.id === 'number' && dn.id > 0 ? dn.id : -1;
    }
    const prompt = hostRoots().some((r) => (r.z === 100 || r.z === 120) && r.node && !!r.node.first);
    const id = String(a.window || (a.front ? frontWindow() || '' : ''));
    if (!id) return { window: '', gone: false, title: '', personOnly: false, dialog, prompt };
    const w = wm.get(id);
    if (!w) return { window: id, gone: true, dialog, prompt };
    if (!allowed(a.allow, appOfWindow(w))) return { error: 'allowlist' };
    const fi = frameInst(id);
    // a person-only app, a protected window, or a handsDeny / protected / secret node shown in it (a person-only Settings
    // page, a password field, a destructive confirmation): counted, never read
    let personOnly = !!appDenied(appOfWindow(w)) || !!w.protected || !!(fi && deniedOrProtected(fi));
    let seen = 0;
    const walk = (n, d) => {
      if (!n || d > 64 || personOnly || ++seen > 5000) return;
      const st = own(n.props, 'accessibilityState');
      if (own(n.props, 'protected') || own(n.props, 'handsDeny') || (st && own(st, 'secure') === true)) { personOnly = true; return; }
      for (let c = n.first; c; c = c.next) walk(c, d + 1);
    };
    if (fi) walk(fi, 0);
    for (const n of windowSurfaces(id)) walk(n, 0);
    return { window: id, gone: false, title: String(windowTitle(w) || '').slice(0, 256), personOnly, dialog, prompt };
  },
  // the window a node belongs to (a marker must be on the turn's own window: hands.c turn_marker): its frame's (lordWin),
  // or the window a menu, sheet or pop-up is tied to (handsWin)
  owner(a) {
    for (let n = a.node ? instanceOf(a.node) : null, d = 0; n && d < 4096; n = n.parent || n.host || null, d++) {
      const w = own(n.props, 'lordWin') || own(n.props, 'handsWin');
      if (typeof w === 'string' && w) return { window: w };
      if (n.isContainer) break;
    }
    return { window: '' };
  },
  // A lent window (docs/HANDS.md "Preparing a window"): whether this window can be lent now (it shows a person-only surface
  // the person may lend: handsDeny 'person'; never a protected window or an app that is never lent), what those surfaces
  // are (key: when it changes, another page shows, and the grant ends), and its roots (frame, sheets, menus, pop-ups).
  // front: the window in front (the person opened it after the agent asked). Nothing of what is in it.
  grant(a) {
    const id = String(a.window || (a.front ? frontWindow() || '' : ''));
    const w = id ? wm.get(id) : null;
    if (!w) return { window: id, gone: true, lendable: false };
    const app = appOfWindow(w);
    if (!allowed(a.allow, app) || w.minimized) return { window: id, gone: false, lendable: false };
    // the outer frame (lordWin, where a person-only app's handsDeny is), never the inner node below it: lord-server lends
    // what is under the roots it marks, so a root under that handsDeny lent nothing (ws186 QA, a lent Backups window)
    const frame = (wm.shellNode && wm.shellNode(id)) || wm.frameNode(id);
    const fi = frame ? instanceOf(frame) : null;
    const surfaces = windowSurfaces(id);
    const keys = new Set();
    let seen = 0;
    const walk = (n, d) => {
      if (!n || d > 200 || ++seen > 20000 || hardDenied(n) || own(n.props, 'protected')) return;
      if (softDenied(n)) { const k = own(n.props, 'handsSurface'); keys.add(typeof k === 'string' && /^[a-z0-9:_-]{1,64}$/.test(k) ? k : 'surface'); }
      for (let c = n.first; c; c = c.next) walk(c, d + 1);
    };
    if (fi) walk(fi, 0);
    for (const n of surfaces) walk(n, 0);
    // the frame itself, or what holds it, never handsDeny true; an app that is person-only must be one the person may lend
    const hard = !!w.protected || (appDenied(app) && !appLendable(app)) || !fi || reachUp(fi, id).reach === 'never';
    const sheets = (wm.sheetNodes ? wm.sheetNodes(id) : []).filter((n) => typeof n === 'number' && n > 0);
    const nodes = [frame, ...sheets, ...surfaces.map((n) => n.id)].filter((n) => typeof n === 'number' && n > 0).slice(0, 12);
    return { window: id, app, gone: false, lendable: !hard && keys.size > 0 && nodes.length > 0, key: [...keys].sort().join(' ').slice(0, 256), nodes };
  },
  // (0.8.9.6.3) handoff's app: which lendable person-only app or Settings page the agent named (its id), never opened
  // here: the card opens it at the person's press (openLendTarget). Nothing else of it goes back.
  lendApp(a) {
    const id = lendTarget(lendTargets(), a.app, settingsNames());
    if (!id) return { error: 'not-found' };
    if (!allowed(a.allow, id.split(':')[0])) return { error: 'allowlist' };
    return { app: id };
  },
  ready(a) {
    let id = String(a.window || '');
    const l = launches.get(id);
    if (l) {
      // the window the launch brought: a new one of that app (its .desktop's or Flatpak's, an isolated app's), else the
      // first new window at all; none yet: not ready
      const fresh = windows.get().filter((w) => !l.before.has(w.id));
      const ofApp = (w) => w.app === l.app || w.args?.appId === l.app || (w.args?.appId && windowLinuxApp(w.args.appId)?.id === l.app);
      const w = launchedWindow(fresh, ofApp, ANDROID_LOADING, !!androidPackageOfDesktop(l.desktopId));
      if (!w) return { n: 0 };
      id = w.id;
      const r = OPS.ready({ window: id });
      return { ...r, window: id };
    }
    const w = wm.get(id);
    if (!w) return { n: 0 };
    // the app's own content (AppHost's node), not the frame the theme draws around it before the app is there
    const cn = appContentNodes.get(id);
    const f = (cn && instanceOf(cn)) || null;
    let n = 0;
    const walk = (x, d) => {
      if (!x || d > 4096 || n > 4096) return;
      const b = x.type === 'raw' ? null : boxOf(x);
      if (b && b[2] > 0 && b[3] > 0) n++;
      for (let c = x.first; c; c = c.next) walk(c, d + 1);
    };
    if (f) for (let c = f.first; c; c = c.next) walk(c, 0);   // its children: the node itself is there with the frame
    // a Linux app's window is its surface: there once it was mapped with a size
    if (!n && w.args && w.args.surface && w.w > 0 && w.h > 0) n = 1;
    // an isolated app draws in its own process: its content node laid out is all there is to see here
    if (!n && f && getApp(appOfWindow(w))?.isolated) { const b = boxOf(f); if (b && b[2] > 0 && b[3] > 0) n = 1; }
    return { n };
  },
  log(a) {
    if (!allowed(a.allow, a.app)) return { error: 'allowlist' };
    if (!lord.logs || typeof lord.logs.files !== 'function') return { error: 'not-found' };
    const id = String(a.app || '');
    const files = lord.logs.files().map((f) => f.name).filter((n) => typeof n === 'string');
    // the app's own files (an isolated app's or a Linux app's, a web app's), else its lines in shell.log
    const own_ = files.filter((n) => n === `apps/${id}.log` || (n.startsWith(`web/${id}-`) && n.endsWith('.log')));
    let text = '';
    if (own_.length) for (const n of own_) { try { text += `${lord.logs.tail(n, 262144) || ''}\n`; } catch (e) { /* unreadable */ } }
    else if (files.includes('shell.log')) {
      try { text = String(lord.logs.tail('shell.log', 524288) || '').split('\n').filter((l) => l.includes(id)).join('\n'); } catch (e) { text = ''; }
    }
    return { text: filterLog(text, a.pattern, a.max || 100) };
  },
};

globalThis.__lordHands = (op, json) => {
  let a;
  try { a = JSON.parse(json); } catch (e) { return JSON.stringify({ error: 'failed' }); }
  const fn = Object.prototype.hasOwnProperty.call(OPS, op) ? OPS[op] : null;
  if (!fn) return JSON.stringify({ error: 'failed' });
  // a.open: lord-server says the agent whose call this answers is at level `full` (only for this answer)
  setOpen(!!a && a.open === true);
  // the whole answer is the agent's turn (androidsys.js agentTurn: what it launches never starts or wakes Android)
  try { return JSON.stringify(agentTurn(() => fn(a || {}))); } catch (e) { console.error('hands:', e?.message || e); return JSON.stringify({ error: 'failed' }); } finally { setOpen(false); }
};

// the shell surfaces tied to an allowed window (handsWin: its sheets, menus and popovers), below the system band
// the shell surfaces of one window (handsWin === its id) below the system band, outermost only
function windowSurfaces(id) {
  const out = [];
  const walk = (n, d) => {
    if (!n || d > 4096 || out.length > 8) return;
    if (own(n.props, 'handsWin') === id && n.id) { out.push(n); return; }
    for (let c = n.first; c; c = c.next) walk(c, d + 1);
  };
  for (const r of hostRoots()) if (r.z > 0 && r.z < SYSTEM_Z) walk(r.node, 0);
  return out;
}

function tiedSurfaces(allow) {
  const out = [];
  const walk = (n, d) => {
    if (!n || d > 4096 || out.length > 64) return;
    const w = own(n.props, 'handsWin');
    if (typeof w === 'string' && allowed(allow, appOfId(w)) && n.id) { out.push(n); return; }
    for (let c = n.first; c; c = c.next) walk(c, d + 1);
  };
  for (const r of hostRoots()) if (r.z > 0 && r.z < SYSTEM_Z) walk(r.node, 0);
  return out;
}

// ---- what the person sees ----

const clientName = (c) => (c && c.name) || t('hands.client.unknown');

export function HandsPrompt() {
  const st = useStore(handsStatus);
  const c = (st.clients || []).find((x) => x.state === 'asking');
  if (!c) return null;
  const m = screen.displays.find((d) => d.main) || screen.displays[0] || { x: 0, y: 0, w: screen.width, h: screen.height };
  return h(View, { handsDeny: 'never', style: { position: 'absolute', left: m.x, top: m.y, width: m.w, height: m.h, alignItems: 'center', backgroundColor: 'rgba(0,0,0,0.35)' } },
    h(View, { style: { marginTop: 90, width: 400, borderRadius: 14, padding: 20, gap: 10, backgroundColor: '#2b2b30', border: '1px solid rgba(255,255,255,0.12)',
      boxShadow: '0 20px 60px rgba(0,0,0,0.5)' } },
      // honest about what is known (docs/HANDS.md "Threat model"): a program of this account asked; its name and path are
      // what it reports, never verified. The person's own click here is the control.
      h(Text, { style: { fontSize: 15, fontWeight: 700, color: '#f5f5f7', textAlign: 'start', lineHeight: 1.35 } }, t('hands.prompt.title')),
      h(Text, { style: { fontSize: 12, color: 'rgba(235,235,245,0.75)', textAlign: 'start', lineHeight: 1.4 } }, t('hands.prompt.what')),
      h(Text, { style: { fontSize: 12, color: '#f5f5f7', textAlign: 'start' } }, t('hands.prompt.name', { client: clientName(c) })),
      h(Text, { style: { fontSize: 11, color: 'rgba(235,235,245,0.8)', textAlign: 'start' } }, t('hands.prompt.program', { program: c.exe || t('hands.prompt.unknownProgram') })),
      h(Text, { style: { fontSize: 11, color: 'rgba(235,235,245,0.55)', textAlign: 'start' } }, t('hands.prompt.reported')),
      // the level this connection gets (the person's ceiling for that kind of agent, or the lower one it asked for)
      HANDS_LEVELS.includes(c.level) ? h(Text, { style: { fontSize: 12, color: c.level === 'full' ? '#ff9f0a' : '#f5f5f7', textAlign: 'start' } },
        t('hands.prompt.level', { level: t(`hands.level.${c.level}`) })) : null,
      h(Text, { style: { fontSize: 11, color: '#ffd60a', textAlign: 'start', lineHeight: 1.4 } }, t('hands.prompt.never')),
      h(View, { style: { flexDirection: 'row', justifyContent: 'flex-end', gap: 10, marginTop: 6 } },
        h(PromptBtn, { label: t('hands.prompt.deny'), onClick: () => answerHands(c.bus, false) }),
        h(PromptBtn, { primary: true, label: t('hands.prompt.allow'), onClick: () => answerHands(c.bus, true) }))));
}

// Level `approve`: an agent's action that runs code (typing or pressing keys in a terminal) waits here for the person.
// In the system band and 'never': no agent reads, clicks or sees it. Every word is LordOS's own; of the agent only its
// reported name and, shown as data in a box, the whole of what it would type or press (lord-server asks only for what
// fits whole: one clean line; a paste or a click in a terminal is never asked, hands.c hands_approve_askable), how many
// times (×N) and the app whose window has the keys (the yes is for that window only).
// The password prompt for a change of Hands' grant (docs/HANDS.md "Staying on"): LordOS's own, in the system band, out
// of every agent's reach at every level (handsDeny 'never', protected: black in every capture). The password is typed
// into a secret field: lord-server takes the keys itself, and JavaScript only ever knows how many characters there are. It says exactly what the password confirms. Cancel applies nothing.
export function HandsConfirm() {
  const st = useStore(handsStatus);
  const res = useStore(handsConfirmResult);
  const field = useRef(0);                  // the open secret field's handle (0 none): all this side has of the password
  const [again, setAgain] = useState(0);
  const p = grantView(st && st.persist);
  const q = p.pending;
  // while a change waits, its time left is read again (it is forgotten after five minutes)
  useEffect(() => { if (!q) return undefined; const i = setInterval(refreshHands, 5000); return () => clearInterval(i); }, [!q]);
  const busy = res === 'checking';
  // an answer that wasn't a yes: a fresh, empty field for the next try
  useEffect(() => { if (res && typeof res === 'object' && res.result !== 'refused' && res.result !== 'closed') setAgain((n) => n + 1); }, [res]);
  // the prompt closing by itself is said where the person asked for the change (Settings → AI → Hands, HandsPage.jsx):
  // the change waited five minutes and was forgotten, or the field was closed under it (its own five minutes, the lock,
  // a stop). Nothing changed, and what is typed afterwards goes to the window behind (VM test of the secret fields, D1)
  const seen = useRef({ shown: false, left: 0, person: false });
  useEffect(() => {
    if (q) { seen.current = { shown: true, left: q.left, person: false }; return; }
    const s = seen.current;
    if (s.shown && !s.person && s.left > 0 && s.left <= 10 && Date.now() - confirmedAt > 15000 && handsConfirmResult.get() !== 'checking') handsConfirmResult.set({ result: 'closed', seconds: 0 });
    seen.current = { shown: false, left: 0, person: false };
  }, [q ? q.left : -1, !q]);
  if (!q || st.qa) return null;
  const m = screen.displays.find((d) => d.main) || screen.displays[0] || { x: 0, y: 0, w: screen.width, h: screen.height };
  const lines = confirmLines(p, q).map((l) => (l.kind === 'on' ? `${t('hands.settings.toggle')}: ${t('cleaner.prefs.on')}`
    : l.kind === 'off' ? `${t('hands.settings.toggle')}: ${t('cleaner.prefs.off')}`
      : l.kind === 'android' ? `${t(l.agent === 'claude' ? 'hands.settings.agentClaude' : 'hands.settings.agentOther')} · ${t('hands.settings.android')}: ${t(l.on ? 'cleaner.prefs.on' : 'cleaner.prefs.off')}`
      : l.kind === 'alma' ? `${t('hands.settings.almaUse')}: ${t(l.on ? 'cleaner.prefs.on' : 'cleaner.prefs.off')}`
      : `${t(l.agent === 'claude' ? 'hands.settings.agentClaude' : l.agent === 'alma' ? 'hands.settings.agentAlma' : 'hands.settings.agentOther')}: ${t(`hands.level.${l.level}`)}`));
  const err = res && typeof res === 'object' ? (res.result === 'wrong' ? t('errors.users.wrongPassword')
    : res.result === 'locked' ? t('errors.users.verifyLocked', { seconds: res.seconds })
      : res.result === 'nopassword' ? t('errors.users.noPassword')
        : res.result === 'busy' ? t('errors.users.rescueBusy')
          : res.result === 'refused' ? t('hands.settings.confirmRefused')
            : res.result === 'closed' ? t('hands.settings.confirmClosed') : t('errors.admin.invalidArgument')) : '';
  const submit = (handle = field.current) => { if (busy || !(handle > 0)) return; field.current = 0; sendHandsPassword(handle); };
  const cancel = () => { seen.current.person = true; const handle = field.current; field.current = 0; if (handle) closeSecret(handle); cancelHandsConfirm(); };
  const closed = () => { seen.current.person = true; field.current = 0; cancelHandsConfirm(); handsConfirmResult.set({ result: 'closed', seconds: 0 }); };
  return h(View, { handsDeny: 'never', style: { position: 'absolute', left: m.x, top: m.y, width: m.w, height: m.h, alignItems: 'center', backgroundColor: 'rgba(0,0,0,0.35)' } },
    h(View, { protected: true, style: { marginTop: 90, width: 440, borderRadius: 14, padding: 20, gap: 10, backgroundColor: '#2b2b30', border: '1px solid rgba(255,159,10,0.6)',
      boxShadow: '0 20px 60px rgba(0,0,0,0.5)' } },
      h(Text, { style: { fontSize: 15, fontWeight: 700, color: '#f5f5f7', textAlign: 'start', lineHeight: 1.35 } }, t('hands.settings.confirmTitle')),
      h(View, { style: { borderRadius: 8, padding: 10, gap: 4, backgroundColor: 'rgba(0,0,0,0.35)' } },
        lines.map((l, i) => h(Text, { key: i, style: { fontSize: 12, color: '#f5f5f7', textAlign: 'start', lineHeight: 1.4 } }, `• ${l}`))),
      // the password: typed into lord-server's own buffer, never into JavaScript (sdk/secretfield.jsx). Not while an
      // answer is awaited: the keyboard is everyone's again until the next try
      busy ? null : h(SecretField, { again, placeholder: t('greeter.password'), onHandle: (handle) => { field.current = handle; }, onSubmit: submit,
        onCancel: () => { seen.current.person = true; cancelHandsConfirm(); }, onClosed: closed, onRefused: () => handsConfirmResult.set({ result: 'refused', seconds: 0 }) }),
      err ? h(Text, { style: { fontSize: 12, color: '#ff6961', textAlign: 'start', lineHeight: 1.4 } }, err) : null,
      h(View, { style: { flexDirection: 'row', justifyContent: 'flex-end', gap: 10, marginTop: 6 } },
        h(PromptBtn, { label: t('shell.dialog.cancel'), onClick: cancel }),
        h(PromptBtn, { primary: true, label: t('contacts.ok'), onClick: () => submit() }))));
}

// Levels `approve` and `full` and an Android app (docs/HANDS.md "Android apps"): the first time, the app ("Let <agent>
// use <app>?"); then, at `approve`, each click, key and text, unless the person turned that off. What a button there does LordOS can't know, and says
// so. The picture is lord-server's own of that window, with a ring where the click lands; the package is the verified one.
const PIC_W = 420, PIC_H = 300;
function AndroidApprove({ q, a, who }) {
  const [ask, setAsk] = useState(true);
  const [pic, setPic] = useState(null);
  useEffect(() => {
    const n = api();
    if (!a.picture || !n || typeof n.approvePicture !== 'function') { setPic(null); return; }
    try { setPic(n.approvePicture()); } catch (e) { setPic(null); }
  }, [a.picture]);
  const label = useMemo(() => androidLabel(a.pkg), [a.pkg]);
  const app = label || a.pkg;
  const m = screen.displays.find((d) => d.main) || screen.displays[0] || { x: 0, y: 0, w: screen.width, h: screen.height };
  // never taller than the display: its answers must be on it
  const room = Math.max(80, Math.min(PIC_H, m.h - 480));
  const k = pic ? Math.min(1, PIC_W / Math.max(1, pic.width), room / Math.max(1, pic.height)) : 0;
  const first = a.ask === 'app';
  const times = typeof q.repeat === 'number' && q.repeat > 1 ? ` ×${Math.floor(q.repeat)}` : '';
  const line = { fontSize: 12, color: 'rgba(235,235,245,0.8)', textAlign: 'start', lineHeight: 1.4 };
  const each = ask || a.code || !a.each;       // `full`: no such choice; kept as "ask", for when the level is lowered
  return h(View, { handsDeny: 'never', style: { position: 'absolute', left: m.x, top: m.y, width: m.w, height: m.h, alignItems: 'center', backgroundColor: 'rgba(0,0,0,0.35)' } },
    h(View, { style: { marginTop: 40, width: 460, borderRadius: 14, padding: 20, gap: 9, backgroundColor: '#2b2b30', border: '1px solid rgba(255,159,10,0.6)', boxShadow: '0 20px 60px rgba(0,0,0,0.5)' } },
      h(Text, { style: { fontSize: 15, fontWeight: 700, color: '#f5f5f7', textAlign: 'start', lineHeight: 1.35 } }, t(first ? 'hands.approve.appTitle' : 'hands.approve.actTitle', { client: who, app })),
      h(Text, { style: { fontSize: 11, fontFamily: 'monospace', color: 'rgba(235,235,245,0.7)', textAlign: 'start', direction: 'ltr' } }, `▸ ${a.pkg}`),
      first ? h(Text, { style: line }, t('hands.approve.appWhat')) : null,
      first && a.code ? h(Text, { style: { ...line, color: '#ff9f0a' } }, t(a.each ? 'hands.approve.appCode' : 'hands.approve.appRuns')) : null,
      first && !a.each ? h(Text, { style: line }, t('hands.approve.appFull', { level: t('hands.level.full') })) : null,
      first && !a.whole ? h(Text, { style: line }, t('hands.approve.appPart'))
        : a.what ? h(Text, { style: { ...line, color: '#f5f5f7' } }, t({ click: 'hands.approve.actClick', right: 'hands.approve.actRight', drag: 'hands.approve.actDrag', type: 'hands.approve.actType' }[a.what])) : null,
      a.whole && q.text ? h(View, { style: { borderRadius: 8, padding: 10, backgroundColor: 'rgba(0,0,0,0.35)' } },
        h(Text, { style: { fontSize: 12, fontFamily: 'monospace', color: '#f5f5f7', textAlign: 'start', direction: 'ltr', lineHeight: 1.4 } }, `${String(q.text).slice(0, 200)}${q.enter ? ' ⏎' : ''}${times}`)) : null,
      pic && k ? h(Image, { pixels: pic, accessibilityLabel: app, style: { width: Math.round(pic.width * k), height: Math.round(pic.height * k), alignSelf: 'center', borderRadius: 6 } }) : null,
      first && a.each && !a.code ? h(View, { onClick: () => setAsk((v) => !v), accessibilityRole: 'checkbox', accessibilityLabel: t('hands.approve.appAsk'), accessibilityState: { checked: ask },
        style: { flexDirection: 'row', alignItems: 'center', gap: 8, paddingVertical: 3 } },
        h(View, { style: { width: 16, height: 16, borderRadius: 4, alignItems: 'center', justifyContent: 'center', backgroundColor: ask ? '#0a84ff' : 'transparent', border: `1.5px solid ${ask ? '#0a84ff' : 'rgba(255,255,255,0.45)'}`, pointerEvents: 'none' } },
          ask ? h(View, { style: { width: 9, height: 5, marginTop: -2, borderLeft: '2px solid #ffffff', borderBottom: '2px solid #ffffff', transform: 'rotate(-45deg)' } }) : null),
        h(Text, { style: { fontSize: 12, color: '#f5f5f7', textAlign: 'start', flex: 1, pointerEvents: 'none' } }, t('hands.approve.appAsk'))) : null,
      h(Text, { style: { fontSize: 11, color: 'rgba(235,235,245,0.55)', textAlign: 'start' } }, t('hands.approve.note')),
      h(View, { style: { flexDirection: 'row', flexWrap: 'wrap', justifyContent: 'flex-end', gap: 8, marginTop: 4 } },
        first ? h(PromptBtn, { label: t('hands.approve.appNo'), onClick: () => approveHandsApp(q.id, 'no', true) }) : h(PromptBtn, { label: t('hands.prompt.deny'), onClick: () => approveHands(q.id, false) }),
        first && a.always ? h(PromptBtn, { label: t('hands.approve.appAlways'), onClick: () => approveHandsApp(q.id, 'always', each) }) : null,
        first ? h(PromptBtn, { primary: true, label: t('hands.approve.appOpen'), onClick: () => approveHandsApp(q.id, 'open', each) })
          : h(PromptBtn, { primary: true, label: t('hands.approve.allow'), onClick: () => approveHands(q.id, true) }))));
}

export function HandsApprove() {
  const st = useStore(handsStatus);
  const q = st.approve;
  if (!q || typeof q.id !== 'number') return null;
  const droid = androidAsk(q);
  if (droid) return h(AndroidApprove, { key: q.id, q, a: droid, who: cut(clientName((st.clients || []).find((x) => x.bus === q.bus)), 40) });
  const who = clientName((st.clients || []).find((x) => x.bus === q.bus));
  const m = screen.displays.find((d) => d.main) || screen.displays[0] || { x: 0, y: 0, w: screen.width, h: screen.height };
  const times = typeof q.repeat === 'number' && q.repeat > 1 ? ` ×${Math.floor(q.repeat)}` : '';
  // what the keys go into, as lord-server kept it from the shell's answer (hands.c, the closed word of handsmodel.js
  // typedIntoWord): a terminal, an Android app, a virtual machine, a Linux app; anything else (an older answer, a shell
  // field) the generic words. LordOS's own Terminal says "a terminal" whatever the word (QA Round 15, AW-1)
  const into = q.app === 'terminal' ? 'terminal' : ['terminal', 'android', 'machine', 'linux'].includes(q.into) ? q.into : '';
  const [titleKey, bodyKey] = into === 'terminal' ? ['hands.approve.title', 'hands.approve.terminal']
    : into === 'android' ? ['hands.approve.titleAndroid', 'hands.approve.android']
      : into === 'machine' ? ['hands.approve.titleMachine', 'hands.approve.machine']
        : into === 'linux' ? ['hands.approve.titleLinux', 'hands.approve.linux'] : ['hands.approve.titleProgram', 'hands.approve.program'];
  return h(View, { handsDeny: 'never', style: { position: 'absolute', left: m.x, top: m.y, width: m.w, height: m.h, alignItems: 'center', backgroundColor: 'rgba(0,0,0,0.35)' } },
    h(View, { style: { marginTop: 90, width: 440, borderRadius: 14, padding: 20, gap: 10, backgroundColor: '#2b2b30', border: '1px solid rgba(255,159,10,0.6)',
      boxShadow: '0 20px 60px rgba(0,0,0,0.5)' } },
      h(Text, { style: { fontSize: 15, fontWeight: 700, color: '#f5f5f7', textAlign: 'start', lineHeight: 1.35 } }, t(titleKey, { client: who })),
      h(Text, { style: { fontSize: 12, color: 'rgba(235,235,245,0.8)', textAlign: 'start', lineHeight: 1.4 } },
        t(bodyKey)),
      // the app id of the window with the keys: a word of LordOS's own (logApp), shown as data
      q.app ? h(Text, { style: { fontSize: 11, fontFamily: 'monospace', color: 'rgba(235,235,245,0.7)', textAlign: 'start', direction: 'ltr' } }, `▸ ${String(q.app).slice(0, 64)}`) : null,
      q.text ? h(View, { style: { borderRadius: 8, padding: 10, backgroundColor: 'rgba(0,0,0,0.35)' } },
        h(Text, { style: { fontSize: 12, fontFamily: 'monospace', color: '#f5f5f7', textAlign: 'start', direction: 'ltr', lineHeight: 1.4 } }, `${String(q.text).slice(0, 200)}${q.enter ? ' ⏎' : ''}${times}`)) : null,
      h(Text, { style: { fontSize: 11, color: 'rgba(235,235,245,0.55)', textAlign: 'start' } }, t('hands.approve.note')),
      h(View, { style: { flexDirection: 'row', justifyContent: 'flex-end', gap: 10, marginTop: 6 } },
        h(PromptBtn, { label: t('hands.prompt.deny'), onClick: () => approveHands(q.id, false) }),
        h(PromptBtn, { primary: true, label: t('hands.approve.allow'), onClick: () => approveHands(q.id, true) }))));
}

function PromptBtn({ label, primary, onClick }) {
  return h(View, { onClick, style: { paddingVertical: 7, paddingHorizontal: 16, borderRadius: 8, backgroundColor: primary ? '#0a84ff' : 'rgba(255,255,255,0.1)' } },
    h(Text, { style: { fontSize: 13, fontWeight: 600, color: '#fff' } }, label));
}

// the banner's eye (0.8.9.6.3): the person hides the agent's idle cursor (lord.hands.hideCursor, refused to an agent's
// input); lord-server shows it again by itself at the agent's next action and says so (status cursor 'shown')
export function hideHandsCursor() { const a = api(); if (a && typeof a.hideCursor === 'function') { try { a.hideCursor(); } catch (e) { /* refused */ } } refreshHands(); }
// an eye drawn with views: open while the cursor shows, crossed out while the person hid it
function EyeGlyph({ off, color }) {
  return h(View, { style: { width: 16, height: 16, alignItems: 'center', justifyContent: 'center', pointerEvents: 'none' } },
    h(View, { style: { width: 15, height: 9, borderRadius: 5, border: `1.5px solid ${color}`, alignItems: 'center', justifyContent: 'center' } },
      h(View, { style: { width: 4, height: 4, borderRadius: 2, backgroundColor: color } })),
    off ? h(View, { style: { position: 'absolute', width: 17, height: 1.5, backgroundColor: color, transform: 'rotate(-40deg)' } }) : null);
}
function CursorEye({ hidden, who }) {
  const [hover, setHover] = useState(false);
  const label = hidden ? t('hands.banner.cursorHidden', { client: who }) : t('hands.banner.hideCursor', { client: who });
  return h(View, { onClick: hidden ? undefined : hideHandsCursor, onMouseEnter: () => setHover(true), onMouseLeave: () => setHover(false),
    accessibilityRole: 'button', accessibilityLabel: label,
    style: { width: 28, height: 24, borderRadius: 12, alignItems: 'center', justifyContent: 'center',
      backgroundColor: hover && !hidden ? 'rgba(255,255,255,0.32)' : 'rgba(255,255,255,0.18)' } },
  h(EyeGlyph, { off: hidden, color: '#ffffff' }),
  hover ? h(View, { style: { position: 'absolute', top: 30, end: 0, width: 260, paddingVertical: 5, paddingHorizontal: 9, borderRadius: 7,
    backgroundColor: 'rgba(30,20,40,0.95)', pointerEvents: 'none' } },
  h(Text, { style: { fontSize: 11, color: '#ffffff', textAlign: 'start', lineHeight: 1.3 } }, label)) : null);
}

// ---- the desktop's events (docs/HANDS.md "Events"; step 4 of the Hands plan) ----
// While Hands is on and an agent is connected, the shell looks at what it already knows of the desktop (the windows as
// windows_context lists them, how many dialogs and sheets each has, a system prompt, the banners on screen) and tells
// lord-server what changed, as closed words (sdk/handseventsmodel.js). Never a title or a text; a person-only or
// protected window only opens, closes and takes the focus. Nothing is looked at while Hands is off.
const EVENTS_LOOK_MS = 300;
const guardedDialog = (d) => {
  const n = d && d.node;
  if (!n || n.deleted) return false;
  return !!(own(n.props, 'handsDeny') || own(n.props, 'protected'));
};
function eventsLook() {
  const front = frontWindow();
  const dl = dialogStack.get();
  const st = handsStatus.get();
  return {
    windows: windows.get().map((w) => {
      const app = appOfWindow(w);
      const mine = dl.filter((d) => d.win === w.id);
      let sheetCount = 0;
      try { sheetCount = wm.sheetNodes(w.id).length + windowSheetCount(w.id); } catch (e) { sheetCount = 0; }
      const quiet = !!appDenied(app) || !!w.protected;
      // a sheet the app drew by hand inside its window (role "dialog": the Text Editor's "Save changes?", the Terminal's
      // "Close this window?") counts as a dialog of the window, like one of the shell's (QA ws226, F9). Not looked for in
      // a window nothing is told of, nor in a minimized one.
      let hand = { count: 0, guarded: false };
      if (!quiet && !w.minimized) { try { hand = handDialogs(frameInst(w.id)); } catch (e) { hand = { count: 0, guarded: false }; } }
      // named by its real app id (an isolated LordOS app's window; handsmodel.js shownApp); `quiet` keeps the rule's own id
      return { id: w.id, app: shownApp(w, st.allow), focused: w.id === front, minimized: !!w.minimized, kind: kindOf(w), quiet,
        dialogs: mine.length + hand.count, guarded: mine.some(guardedDialog) || hand.guarded, sheets: sheetCount };
    }),
    desktopDialogs: dl.filter((d) => d.win === null).length,
    prompt: hostRoots().some((r) => (r.z === 100 || r.z === 120) && r.node && !!r.node.first),
    notes: notifications.get().map((n) => ({ id: n.id, app: n.app })),
    noApp: !(Array.isArray(st.allow) && st.allow.length),
  };
}
let eventsPrev = null, eventsTimer = null, eventsUnsub = [];
function eventsTick() {
  const a = api();
  if (!a || typeof a.event !== 'function') return;
  let next;
  try { next = eventsLook(); } catch (e) { return; }
  const list = desktopEvents(eventsPrev, next);
  eventsPrev = next;
  for (const e of list) { try { a.event(e.kind, e.detail || '', e.app || '', e.win || ''); } catch (err) { /* an older lord-server */ } }
}
function eventsWatch() {
  const st = handsStatus.get();
  const want = !!st.on && (st.clients || []).some((c) => c.state === 'granted');
  if (want && !eventsTimer) {
    eventsPrev = null;
    eventsTick();                       // the first look: what is there now is not news
    eventsTimer = setInterval(eventsTick, EVENTS_LOOK_MS);
    eventsUnsub = [windows.subscribe(eventsTick), dialogStack.subscribe(eventsTick), notifications.subscribe(eventsTick)];
  } else if (!want && eventsTimer) {
    clearInterval(eventsTimer);
    eventsTimer = null;
    for (const u of eventsUnsub) { try { u(); } catch (e) { /* gone */ } }
    eventsUnsub = [];
    eventsPrev = null;
  }
}
handsStatus.subscribe(eventsWatch);

// A hint under a control of the banner while the pointer is on it (what Stop does; what the small bar is)
function Hint({ text, width = 260 }) {
  return h(View, { style: { position: 'absolute', top: 30, end: 0, width, paddingVertical: 5, paddingHorizontal: 9, borderRadius: 7,
    backgroundColor: 'rgba(30,20,40,0.95)', pointerEvents: 'none' } },
  h(Text, { style: { fontSize: 11, color: '#ffffff', textAlign: 'start', lineHeight: 1.3 } }, text));
}
// Stop, in the bar: it says what it does before it is pressed (it was taken for "hide this bar": 2026-12-04)
function StopButton() {
  const [hover, setHover] = useState(false);
  return h(View, { onClick: stopHands, onMouseEnter: () => setHover(true), onMouseLeave: () => setHover(false),
    accessibilityRole: 'button', accessibilityLabel: `${t('hands.banner.stop')}: ${t('hands.banner.stopHint')}`,
    style: { paddingHorizontal: 12, height: 24, borderRadius: 12, justifyContent: 'center', backgroundColor: '#fff' } },
  h(Text, { style: { fontSize: 12, fontWeight: 700, color: '#6b21a8' } }, t('hands.banner.stop')),
  hover ? h(Hint, { text: t('hands.banner.stopHint') }) : null);
}
// "Make this bar smaller": the bar folds into its pill (never hidden: the pill says who is connected and stops them)
function FoldButton() {
  const [hover, setHover] = useState(false);
  return h(View, { onClick: () => bannerWish.set('fold'), onMouseEnter: () => setHover(true), onMouseLeave: () => setHover(false),
    accessibilityRole: 'button', accessibilityLabel: t('hands.banner.collapse'),
    style: { width: 28, height: 24, borderRadius: 12, alignItems: 'center', justifyContent: 'center',
      backgroundColor: hover ? 'rgba(255,255,255,0.32)' : 'rgba(255,255,255,0.18)' } },
  h(View, { style: { width: 10, height: 2, borderRadius: 1, backgroundColor: '#ffffff', pointerEvents: 'none' } }),
  hover ? h(Hint, { text: t('hands.banner.collapse'), width: 200 }) : null);
}
// the pill's own Stop: a small square, one press away as in the bar
function PillStop() {
  const [hover, setHover] = useState(false);
  return h(View, { onClick: stopHands, onMouseEnter: () => setHover(true), onMouseLeave: () => setHover(false),
    accessibilityRole: 'button', accessibilityLabel: `${t('hands.banner.stop')}: ${t('hands.banner.stopHint')}`,
    style: { width: 18, height: 18, borderRadius: 9, alignItems: 'center', justifyContent: 'center', backgroundColor: '#ffffff', boxShadow: hover ? '0 0 0 2px rgba(255,255,255,0.45)' : undefined } },
  h(View, { style: { width: 7, height: 7, borderRadius: 1.5, backgroundColor: '#6b21a8', pointerEvents: 'none' } }),
  hover ? h(Hint, { text: `${t('hands.banner.stop')}: ${t('hands.banner.stopHint')}` }) : null);
}
const PILL_W = 250, BAR_W = 500, PAUSED_W = 520, PEEK_LEAVE_MS = 700, PEEK_MAX_MS = 6000;

// "Hands is paused" (handsmodel.js pausedNotice), said where it is needed with the one way back: Resume
// (lord.hands.unhold: refused natively to an agent's input; no password, the grant never left). The same box in the
// banner's place, in Alma's panel and at the top of Settings → AI → Hands. onHide: the banner's × (the notice becomes
// a small pill); colors: the amber of "Your turn" (not the working violet), or the app's own for Settings.
export function HandsPausedBox({ onHide, style, colors }) {
  const c = colors || { title: AMBER, text: 'rgba(255,255,255,0.8)', button: AMBER, buttonText: '#2b2110', dot: AMBER, hide: 'rgba(255,255,255,0.12)', hideText: '#ffffff' };
  return h(View, { handsDeny: 'never', style: { flexDirection: 'row', alignItems: 'center', gap: 10, ...style } },
    h(View, { style: { width: 10, height: 10, borderRadius: 5, backgroundColor: c.dot } }),
    h(View, { style: { flex: 1, gap: 1 } },
      h(Text, { style: { fontSize: 13, fontWeight: 700, color: c.title, textAlign: 'start' } }, t('hands.paused.title')),
      h(Text, { style: { fontSize: 11, color: c.text, textAlign: 'start', lineHeight: 1.3 } }, t('hands.paused.detail'))),
    h(View, { onClick: resumeHandsGrant, accessibilityRole: 'button', accessibilityLabel: t('hands.paused.resume'),
      style: { paddingHorizontal: 14, height: 26, borderRadius: 13, justifyContent: 'center', backgroundColor: c.button } },
    h(Text, { style: { fontSize: 12, fontWeight: 700, color: c.buttonText, whiteSpace: 'nowrap' } }, t('hands.paused.resume'))),
    onHide ? h(View, { onClick: onHide, accessibilityRole: 'button', accessibilityLabel: t('hands.paused.dismiss'),
      style: { width: 24, height: 24, borderRadius: 12, alignItems: 'center', justifyContent: 'center', backgroundColor: c.hide } },
    h(Text, { style: { fontSize: 13, color: c.hideText } }, '×')) : null);
}
// after a Stop or the panic key, on every display where the bar was: the notice, or (hidden by the person) its pill
function HandsPaused({ ds }) {
  const hidden = useStore(pausedHidden);
  return h(Fragment, null, ds.map((d) => (hidden
    ? h(View, { key: d.id, handsDeny: 'never', onClick: () => pausedHidden.set(false), accessibilityRole: 'button', accessibilityLabel: t('hands.paused.title'),
      style: { position: 'absolute', top: d.y + 5, left: d.x + Math.round(d.w / 2) - 110, width: 220, height: 24, flexDirection: 'row', alignItems: 'center', gap: 7,
        paddingHorizontal: 10, borderRadius: 12, backgroundColor: 'rgba(43,33,16,0.95)', border: `1px solid ${AMBER}`, boxShadow: '0 3px 10px rgba(0,0,0,0.3)' } },
    h(View, { style: { width: 7, height: 7, borderRadius: 3.5, backgroundColor: AMBER } }),
    h(Text, { style: { flex: 1, fontSize: 11, fontWeight: 600, color: AMBER, whiteSpace: 'nowrap', textOverflow: 'ellipsis', overflow: 'hidden', textAlign: 'start' } }, t('hands.paused.title')))
    : h(HandsPausedBox, { key: d.id, onHide: () => pausedHidden.set(true),
      style: { position: 'absolute', top: d.y + 6, left: d.x + Math.round(d.w / 2) - Math.min(PAUSED_W, d.w - 24) / 2, width: Math.min(PAUSED_W, d.w - 24),
        paddingVertical: 8, paddingHorizontal: 14, borderRadius: 17, backgroundColor: '#2b2110', border: `2px solid ${AMBER}`, boxShadow: '0 6px 18px rgba(0,0,0,0.35)' } }))));
}

// The banner at the top of every display while an agent is connected and granted. Whole ("<client> is using your
// computer", Ctrl+Alt+Esc, the eye, the fold, Stop; with the lent window, if any: whose, how long, Take back and +15
// min) while the agent calls; a small pill ("<client> · connected", with its own Stop) once it has been silent for
// HANDS_IDLE_MS (lord-server's word, status().idle), whole again as soon as it calls. A pointer on the pill shows the
// whole bar while it stays; a click keeps it. A card of its own while the agent has handed the turn to the person.
// After a Stop: the "Hands is paused" notice with Resume.
export function HandsBanner() {
  const st = useStore(handsStatus);
  const wish = useStore(bannerWish);
  useStore(windows);
  const active = (st.clients || []).filter((c) => c.state === 'granted');
  const turn = st.turn && typeof st.turn === 'object' && active.find((c) => c.bus === st.turn.bus) ? st.turn : null;
  const grant = st.grant && typeof st.grant === 'object' && active.find((c) => c.bus === st.grant.bus) ? st.grant : null;
  // the person's attention once, when the turn becomes theirs
  const turnKey = turn ? `${turn.bus}|${turn.message}` : '';
  useEffect(() => {
    if (turnKey) { try { sound.play('chime'); } catch (e) { /* no sound */ } }
  }, [turnKey]);
  // the lent window's time left, counted down between lord-server's word (it ends it itself at 0)
  const [, tick] = useState(0);
  useEffect(() => {
    if (!grant) return undefined;
    const id = setInterval(() => tick((n) => n + 1), 15000);
    return () => clearInterval(id);
  }, [grant ? grant.id : 0]);
  // a pointer on the pill: the whole bar while it stays on it (and a moment after it leaves; never longer than
  // PEEK_MAX_MS without the pointer on the bar)
  const [peek, setPeek] = useState(false);
  const over = useRef(false), leaveT = useRef(0), maxT = useRef(0);
  const peekEnd = () => { clearTimeout(leaveT.current); clearTimeout(maxT.current); over.current = false; setPeek(false); };
  const peekStart = () => {
    clearTimeout(leaveT.current); clearTimeout(maxT.current);
    over.current = false;
    setPeek(true);
    const check = () => { if (over.current) maxT.current = setTimeout(check, PEEK_MAX_MS); else setPeek(false); };
    maxT.current = setTimeout(check, PEEK_MAX_MS);
  };
  useEffect(() => () => { clearTimeout(leaveT.current); clearTimeout(maxT.current); }, []);
  const ds = screen.displays.length ? screen.displays : [{ id: 0, x: 0, y: 0, w: screen.width, h: screen.height }];
  if (!active.length) return pausedNotice(st) ? h(HandsPaused, { ds }) : null;
  const who = [...new Set(active.map(clientName))].join(', ');
  // (0.8.9.6.3) the person's turn: the pill stays (it is what says Hands is on), waiting, with Stop; the card below it
  // carries the turn and the lent window's line
  const waiting = turn ? clientName(active.find((c) => c.bus === turn.bus)) : '';
  const pillGrant = turn ? null : grant;
  const lentTitle = pillGrant ? cut(String(windowTitle(wm.get(pillGrant.window)) || pillGrant.window), 40) : '';
  const must = !!turn || !!pillGrant || !!(st.approve && typeof st.approve === 'object');
  const size = bannerSize(st, { wish, peek, turn: !!turn, grant: !!pillGrant });
  if (size === 'pill') {
    // the agent is connected and silent (or the person made the bar smaller while it works: the pill says which)
    const label = t(st.idle === true ? 'hands.banner.connected' : 'hands.banner.working', { client: cut(who, 40) });
    return h(Fragment, null, ds.map((d) => h(View, {
      key: d.id, handsDeny: 'never', onMouseEnter: peekStart,
      style: { position: 'absolute', top: d.y + 5, left: d.x + Math.round(d.w / 2) - PILL_W / 2, width: PILL_W, height: 24, flexDirection: 'row', alignItems: 'center', gap: 7,
        paddingStart: 10, paddingEnd: 3, borderRadius: 12, backgroundColor: 'rgba(191,90,242,0.92)', boxShadow: '0 3px 10px rgba(0,0,0,0.3)' },
    },
    h(View, { onClick: () => bannerWish.set('open'), accessibilityRole: 'button', accessibilityLabel: t('hands.banner.using', { client: who }),
      style: { flex: 1, height: 24, flexDirection: 'row', alignItems: 'center', gap: 7 } },
    h(View, { style: { width: 7, height: 7, borderRadius: 3.5, backgroundColor: st.idle === true ? 'rgba(255,255,255,0.65)' : '#fff' } }),
    h(Text, { style: { flex: 1, fontSize: 11, fontWeight: 600, color: '#fff', whiteSpace: 'nowrap', textOverflow: 'ellipsis', overflow: 'hidden', textAlign: 'start' } }, label)),
    h(PillStop, null))));
  }
  return h(Fragment, null, turn ? h(HandsTurn, { turn, grant, client: waiting }) : null, ds.map((d) => h(View, {
    key: d.id, handsDeny: 'never',
    onMouseEnter: () => { over.current = true; clearTimeout(leaveT.current); },
    onMouseMove: () => { over.current = true; },
    onMouseLeave: () => { over.current = false; if (peek) { clearTimeout(leaveT.current); leaveT.current = setTimeout(peekEnd, PEEK_LEAVE_MS); } },
    style: { position: 'absolute', top: d.y + 6, left: d.x + Math.round(d.w / 2) - (pillGrant ? 300 : BAR_W / 2), width: pillGrant ? 600 : BAR_W, gap: 4,
      paddingVertical: pillGrant ? 6 : 0, borderRadius: 17, backgroundColor: 'rgba(191,90,242,0.95)', boxShadow: '0 6px 18px rgba(0,0,0,0.35)' },
  },
  h(View, { style: { height: 34, flexDirection: 'row', alignItems: 'center', gap: 10, paddingHorizontal: 14 } },
    h(View, { style: { width: 8, height: 8, borderRadius: 4, backgroundColor: '#fff' } }),
    h(Text, { style: { flex: 1, fontSize: 12, fontWeight: 600, color: '#fff', whiteSpace: 'nowrap', textOverflow: 'ellipsis', overflow: 'hidden', textAlign: 'start' } },
      turn ? t('hands.banner.waiting', { client: cut(waiting, 40) }) : t('hands.banner.using', { client: who })),
    h(Text, { style: { fontSize: 11, color: 'rgba(255,255,255,0.8)', whiteSpace: 'nowrap' } }, t('hands.banner.panic')),
    st.cursor === 'shown' || st.cursor === 'hidden' ? h(CursorEye, { hidden: st.cursor === 'hidden', who }) : null,
    // the fold: only where the bar may be small (never during the person's turn, a lent window or an approval)
    must || st.idle === undefined ? null : h(FoldButton, null),
    h(StopButton, null)),
  pillGrant ? h(GrantLine, { grant: pillGrant, title: lentTitle, client: clientName(active.find((c) => c.bus === pillGrant.bus)), dark: false }) : null)));
}

// the lent window, said plainly, with the person's Take back and +15 min (lord.hands.revoke, lord.hands.renew)
export function revokeGrant() { const a = api(); if (a && typeof a.revoke === 'function') { try { a.revoke(); } catch (e) { /* gone */ } } refreshHands(); }
export function renewGrant() { const a = api(); if (a && typeof a.renew === 'function') { try { a.renew(); } catch (e) { /* refused */ } } refreshHands(); }
function GrantLine({ grant, title, client, dark }) {
  const mins = Math.max(1, Math.ceil(Math.max(0, Number(grant.left) || 0) / 60));
  const fg = dark ? '#2b2110' : '#ffffff';
  return h(View, { style: { flexDirection: 'row', alignItems: 'center', gap: 8, paddingHorizontal: 14, minHeight: 26 } },
    h(Text, { style: { flex: 1, fontSize: 12, color: '#ffffff', textAlign: 'start', lineHeight: 1.3 } },
      `${t('hands.grant.preparing', { client: cut(client, 40), title })} · ${t('hands.grant.left', { minutes: mins })}`),
    h(View, { onClick: renewGrant, style: { paddingHorizontal: 10, height: 24, borderRadius: 12, justifyContent: 'center', backgroundColor: 'rgba(255,255,255,0.2)' } },
      h(Text, { style: { fontSize: 12, fontWeight: 600, color: '#ffffff', whiteSpace: 'nowrap' } }, t('hands.grant.renew'))),
    h(View, { onClick: revokeGrant, style: { paddingHorizontal: 12, height: 24, borderRadius: 12, justifyContent: 'center', backgroundColor: dark ? AMBER : '#ffffff' } },
      h(Text, { style: { fontSize: 12, fontWeight: 700, color: dark ? fg : '#6b21a8', whiteSpace: 'nowrap' } }, t('hands.grant.revoke'))));
}

// Handoff: the person's turn. Amber, not the working pill's violet, so it reads as a different state at a glance. The
// agent's message is its own words, plain text, as numbered steps, cut, under a line that says whose they are; nothing
// in it can look like LordOS's own text. "Done, continue" hands the turn back (lord.hands.resume, refused natively to an
// agent's input; the agent can't reach this layer anyway, and it can't click or type at all while the turn is the
// person's). One card, on the display of the marked control or of the step's window (else the main one), never over the
// marker; the person can drag it anywhere (kept for the session). The marker: a pulsing amber ring above everything on
// the control to press, taking no clicks. When the person's own press lands on it (lord-server's word, turn.pressed: their
// input only, never an agent's), the ring there flashes once and fades, the same pulsing ring moves to the card's Done and
// the card says so: the turn still ends only on their Done (or a detection), never by itself. "Let Claude prepare this
// window" (Handoff2 asking to lend it): the person's own tap (lord.hands.grant, refused to an agent's input).
const AMBER = '#ffb020';
const CARD_W = 520;
// where the person dragged the card (this session): display id → {x, y} on that display, and 'cur' → the display they
// dragged it to during this turn (a new turn starts on the marked control's display again, at its remembered place)
const cardAt = new Map();
const PILL_H = 40;                        // the pill's height from the display's top: the card starts below it
export function resumeHands() { const a = api(); if (a && typeof a.resume === 'function') { try { a.resume(); } catch (e) { /* refused or gone */ } } refreshHands(); }
export function grantHands(win) {
  const a = api();
  let r = -1;
  if (a && typeof a.grant === 'function') { try { r = win ? a.grant(win) : a.grant(); } catch (e) { r = -1; } }
  refreshHands();
  return r;
}
// (0.8.9.6.3) handoff's app: the lendable person-only apps and Settings pages, with the names the person sees
const settingsNames = () => { const x = getApp('settings'); return ['Settings', x ? appName(x) : ''].filter(Boolean); };
function lendTargets() {
  const out = LENDABLE_APPS.map((id) => { const x = getApp(id); return { id, names: [x ? appName(x) : '', x && x.name].filter(Boolean) }; });
  for (const p of LENDABLE_SETTINGS) out.push({ id: `settings:${p}`, names: [t(`settings.section.${p}`)].filter((n) => n && n !== `settings.section.${p}`) });
  return out;
}
// what the card calls it: "Backups", "Settings › Network"
export function lendTargetName(id) {
  const s = String(id || '');
  if (s.startsWith('settings:')) { const x = getApp('settings'); return `${x ? appName(x) : 'Settings'} › ${t(`settings.section.${s.slice(9)}`)}`; }
  const x = getApp(s);
  return x ? appName(x) : s;
}
// the person's press on "Open <app> and let <agent> prepare it": LordOS opens it (never the agent), then lends that
// window as soon as it is laid out (lord.hands.grant with its id: lord-server checks it is that app's, or that page's)
export function openLendTarget(id, done) {
  const s = String(id || '');
  if (!LENDABLE_APPS.includes(s) && !(s.startsWith('settings:') && LENDABLE_SETTINGS.includes(s.slice(9)))) { done(-1); return; }
  let win = null;
  try { win = s.startsWith('settings:') ? wm.open('settings', { args: { section: s.slice(9), nonce: Date.now() } }) : wm.open(s); } catch (e) { win = null; }
  if (!win) { done(-2); return; }
  let tries = 0;
  const step = () => {
    const r = grantHands(win);
    if (r === -2 && ++tries < 25) { setTimeout(step, 160); return; }      // not laid out yet: a few frames more (4 s at most)
    done(r);
  };
  setTimeout(step, 60);
}
// the agent's steps: its lines, at most 6, each cut; a number of its own before each when there are several
export function turnSteps(message) {
  const lines = String(message || '').split('\n').map((l) => l.replace(/\s+/g, ' ').trim()).filter(Boolean).slice(0, 6);
  return lines.map((l) => cut(lines.length > 1 ? l.replace(/^\(?\d{1,2}[.)]\s+/, '') : l, 140));
}
const inside = (d, x, y) => x >= d.x && x < d.x + d.w && y >= d.y && y < d.y + d.h;
// the display a point is on, else the nearest one (a point in the gap beside a shorter display)
export function displayAt(ds, x, y) {
  const list = ds.length ? ds : [{ id: 0, x: 0, y: 0, w: 1280, h: 800 }];
  const hit = list.find((d) => inside(d, x, y));
  if (hit) return hit;
  const dist = (d) => Math.hypot(Math.max(d.x - x, 0, x - (d.x + d.w)), Math.max(d.y - y, 0, y - (d.y + d.h)));
  return list.reduce((a, b) => (dist(b) < dist(a) ? b : a));
}
// a drag of the card to (x, y): kept for the display under the card's top middle, wherever that is
export function cardDragTo(ds, at, x, y, w) {
  const d = displayAt(ds, x + Math.round((w || CARD_W) / 2), y + 10);
  at.set(d.id, { x, y });
  at.set('cur', d.id);
  return d;
}
const meets = (a, b) => a.x < b.x + b.w && a.x + a.w > b.x && a.y < b.y + b.h && a.y + a.h > b.y;
// where the card goes: its display, the person's place for it there or the top middle, moved off the marker
export function cardPlace(ds, { mark, win, h: ch, at }) {
  const list = ds.length ? ds : [{ id: 0, x: 0, y: 0, w: 1280, h: 800 }];
  const main = list.find((d) => d.main) || list[0];
  const mc = mark ? [mark.x + mark.w / 2, mark.y + mark.h / 2] : null;
  const wc = win ? [win.x + win.w / 2, win.y + win.h / 2] : null;
  const cur = at && at.get ? list.find((x) => x.id === at.get('cur')) : null;
  const d = cur || (mc && list.find((x) => inside(x, mc[0], mc[1]))) || (wc && list.find((x) => inside(x, wc[0], wc[1]))) || main;
  const w = Math.min(CARD_W, d.w - 24);
  const clamp = (p) => ({ x: Math.max(d.x, Math.min(d.x + d.w - w, p.x)), y: Math.max(d.y, Math.min(d.y + d.h - Math.min(ch, d.h), p.y)) });
  const kept = at && at.get ? at.get(d.id) : null;
  if (kept) return { display: d, w, ...clamp(kept) };
  let p = { x: d.x + Math.round((d.w - w) / 2), y: d.y + PILL_H + 8 };
  if (mark) {
    const m = { x: mark.x - 28, y: mark.y - 28, w: mark.w + 56, h: mark.h + 56 };
    const tries = [p, { x: p.x, y: d.y + d.h - ch - 12 }, { x: d.x + 12, y: p.y }, { x: d.x + d.w - w - 12, y: p.y },
      { x: d.x + 12, y: d.y + d.h - ch - 12 }, { x: d.x + d.w - w - 12, y: d.y + d.h - ch - 12 }];
    p = tries.find((q) => !meets({ ...clamp(q), w, h: ch }, m)) || tries[1];
  }
  return { display: d, w, ...clamp(p) };
}
// the pulse: on and off every 650 ms (the marker, and the ring on Done once the marked control was pressed)
function usePulse() {
  const [on, setOn] = useState(true);
  useEffect(() => {
    const id = setInterval(() => setOn((v) => !v), 650);
    return () => clearInterval(id);
  }, []);
  return on;
}
// the "taken" flash where the marker was: a filled ring that fades out in about half a second, then nothing
function TurnTaken({ mark }) {
  const [step, setStep] = useState(0);
  useEffect(() => {
    const id = setInterval(() => setStep((n) => n + 1), 90);
    return () => clearInterval(id);
  }, []);
  if (step >= 6) return null;
  const pad = 8, a = 1 - step / 6;
  const bw = Math.max(mark.w, 20) + 2 * pad, bh = Math.max(mark.h, 20) + 2 * pad;
  return h(View, { handsDeny: 'never', style: { position: 'absolute', left: mark.x + mark.w / 2 - bw / 2, top: mark.y + mark.h / 2 - bh / 2,
    width: bw, height: bh, borderRadius: Math.min(bw, bh) / 2, opacity: a, pointerEvents: 'none',
    border: `4px solid ${AMBER}`, backgroundColor: 'rgba(255,176,32,0.35)' } });
}
// the ring on the card's Done after the marked control was pressed: the same pulsing amber ring, around the button
function DoneRing() {
  const on = usePulse();
  return h(View, { style: { position: 'absolute', left: -7, top: -7, right: -7, bottom: -7, borderRadius: 21, pointerEvents: 'none',
    border: `${on ? 4 : 3}px solid ${AMBER}`, boxShadow: `0 0 12px rgba(255,176,32,${on ? 0.8 : 0.45})` } });
}
function TurnMarker({ mark }) {
  const on = usePulse();
  const pad = 8, ring = on ? 4 : 3;
  const bw = Math.max(mark.w, 20) + 2 * pad, bh = Math.max(mark.h, 20) + 2 * pad;
  const x = mark.x + mark.w / 2 - bw / 2, y = mark.y + mark.h / 2 - bh / 2;
  return h(View, { handsDeny: 'never', style: { position: 'absolute', left: x - 6, top: y - 6, width: bw + 12, height: bh + 12, pointerEvents: 'none' } },
    h(View, { style: { position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, borderRadius: Math.min(bw, bh) / 2 + 6,
      border: `2px solid rgba(255,176,32,${on ? 0.55 : 0.2})`, pointerEvents: 'none' } }),
    h(View, { style: { position: 'absolute', left: 6, top: 6, width: bw, height: bh, borderRadius: Math.min(bw, bh) / 2,
      border: `${ring}px solid ${AMBER}`, boxShadow: '0 0 12px rgba(255,176,32,0.8)', pointerEvents: 'none' } }));
}
function HandsTurn({ turn, grant, client }) {
  const [, moved] = useState(0);
  const drag = useRef(null);
  const [pic, setPic] = useState(null);
  const ds = screen.displays.length ? screen.displays : [{ id: 0, x: 0, y: 0, w: screen.width, h: screen.height, main: true }];
  const steps = turnSteps(turn.message);
  const mark = turn.mark && typeof turn.mark === 'object' && [turn.mark.x, turn.mark.y, turn.mark.w, turn.mark.h].every(Number.isFinite) ? turn.mark : null;
  // the picture: lord-server's own capture of the window with the marker on it (never anything the agent sent)
  useEffect(() => {
    const a = api();
    if (!turn.picture || !a || typeof a.turnPicture !== 'function') { setPic(null); return; }
    try { setPic(a.turnPicture()); } catch (e) { setPic(null); }
  }, [turn.picture]);
  // the window to lend: the step's, or (none named) the one in front when the person taps
  const lendId = turn.lend && !turn.lendFront && !turn.app ? turn.window : null;
  const lendWin = lendId ? wm.get(lendId) : null;
  const win = turn.window ? wm.get(turn.window) : null;
  const pw = pic ? Math.min(pic.width, CARD_W - 40) : 0, ph = pic ? Math.round(pic.height * (pw / Math.max(1, pic.width))) : 0;
  const ch = 132 + steps.length * 19 + (mark ? 26 : 0) + (ph ? ph + 8 : 0) + (turn.lend ? 64 : 0) + (grant ? 30 : 0);
  const place = cardPlace(ds, { mark, win: win ? shownFrame(win) : null, h: ch, at: cardAt });
  useEffect(() => {
    const offMove = addListener('pointermove', (e) => {
      const g = drag.current;
      if (!g) return;
      // to any display: the one under the card's top middle takes it (clamped there)
      const sd = screen.displays.length ? screen.displays : [{ id: 0, x: 0, y: 0, w: screen.width, h: screen.height, main: true }];
      cardDragTo(sd, cardAt, g.x + e.x - g.px, g.y + e.y - g.py, g.w);
      moved((n) => n + 1);
    });
    const offUp = addListener('pointerup', () => { drag.current = null; });
    return () => { offMove(); offUp(); };
  }, []);
  // a new turn: on the marked control's (or the window's) display again, not where the last one was dragged to
  useEffect(() => { cardAt.delete('cur'); }, [`${turn.bus}|${turn.message}`]);
  const [failed, setFailed] = useState(false);
  const onGrant = () => { if (grantHands() === -2) setFailed(true); };
  const [opening, setOpening] = useState(false);
  const appId = typeof turn.app === 'string' && turn.app ? turn.app : '';
  const appLabel = appId ? cut(lendTargetName(appId), 40) : '';
  const onOpenApp = () => { if (opening) return; setOpening(true); openLendTarget(appId, (r) => { setOpening(false); if (r !== 0) setFailed(true); }); };
  const lentTitle = grant ? cut(String(windowTitle(wm.get(grant.window)) || grant.window), 40) : '';
  const pressed = !!(mark && turn.pressed === true);
  return h(Fragment, null,
    mark && !pressed ? h(TurnMarker, { mark }) : null,
    mark && pressed ? h(TurnTaken, { mark }) : null,
    h(View, {
      handsDeny: 'never',
      style: { position: 'absolute', top: place.y, left: place.x, width: place.w, paddingVertical: 12, paddingHorizontal: 16, gap: 6,
        borderRadius: 14, backgroundColor: '#2b2110', border: `2px solid ${AMBER}`, boxShadow: '0 10px 30px rgba(0,0,0,0.5)' },
    },
    // the header: the handle the person drags the card by
    h(View, { onMouseDown: (e) => { drag.current = { x: place.x, y: place.y, w: place.w, px: e.x, py: e.y }; },
      style: { flexDirection: 'row', alignItems: 'center', gap: 8, cursor: 'move' } },
      h(View, { style: { width: 10, height: 10, borderRadius: 5, backgroundColor: AMBER } }),
      h(Text, { style: { flex: 1, fontSize: 14, fontWeight: 700, color: AMBER, textAlign: 'start' } }, t('hands.turn.title')),
      h(Text, { style: { fontSize: 11, color: 'rgba(255,255,255,0.7)', whiteSpace: 'nowrap' } }, t('hands.banner.panic'))),
    h(Text, { style: { fontSize: 11, color: 'rgba(255,255,255,0.7)', textAlign: 'start' } }, t('hands.turn.from', { client: cut(client, 48) })),
    h(View, { style: { borderRadius: 8, paddingVertical: 6, paddingHorizontal: 10, gap: 3, backgroundColor: 'rgba(255,255,255,0.08)' } },
      ...steps.map((l, i) => h(Text, { key: i, style: { fontSize: 13, color: '#ffffff', textAlign: 'start', lineHeight: 1.35 } },
        steps.length > 1 ? `${i + 1}. ${l}` : l))),
    pic && ph ? h(Image, { pixels: pic, accessibilityLabel: t('hands.turn.picture'),
      style: { width: pw, height: ph, borderRadius: 6, alignSelf: 'center', border: '1px solid rgba(255,255,255,0.2)' } }) : null,
    // the agent's request, said as its own (the ring is drawn by LordOS, the ask is the agent's)
    mark ? h(Text, { style: { fontSize: 13, fontWeight: 700, color: AMBER, textAlign: 'start' } },
      pressed ? t('hands.turn.pressed') : t('hands.turn.markedBy', { client: cut(client, 40) })) : null,
    h(Text, { style: { fontSize: 11, color: 'rgba(255,255,255,0.7)', textAlign: 'start', lineHeight: 1.35 } }, t('hands.turn.paused')),
    // lending: a named window by its title; none named, the one the person brings to the front (named only when they
    // press, never the one in front now: often the agent's own terminal); an app, LordOS opens it at their press
    turn.lend ? h(View, { style: { gap: 4, marginTop: 2 } },
      h(Text, { style: { fontSize: 11, color: 'rgba(255,255,255,0.75)', textAlign: 'start', lineHeight: 1.35 } },
        failed ? (appId ? t('hands.turn.openAppFail', { app: appLabel }) : t('hands.turn.grantFail'))
          : appId ? t('hands.turn.openAppNote', { client: cut(client, 40), app: appLabel })
            : turn.lendFront ? t('hands.turn.grantNoteFront', { client: cut(client, 40) })
              : t('hands.turn.grantNote', { client: cut(client, 40), title: cut(String(lendWin ? windowTitle(lendWin) : '') || '—', 40) })),
      h(View, { onClick: appId ? onOpenApp : onGrant, style: { alignSelf: 'flex-start', paddingHorizontal: 14, height: 28, borderRadius: 14, justifyContent: 'center',
        border: `1px solid ${AMBER}`, backgroundColor: 'rgba(255,176,32,0.15)', opacity: opening ? 0.6 : 1 } },
        h(Text, { style: { fontSize: 12, fontWeight: 700, color: AMBER } },
          appId ? t('hands.turn.openApp', { client: cut(client, 32), app: appLabel }) : t('hands.turn.grant', { client: cut(client, 32) })))) : null,
    grant ? h(GrantLine, { grant, title: lentTitle, client, dark: true }) : null,
    h(View, { style: { flexDirection: 'row', justifyContent: 'flex-end', gap: 10, marginTop: pressed ? 8 : 2, marginEnd: pressed ? 6 : 0 } },
      h(View, { onClick: stopHands, style: { paddingHorizontal: 14, height: 28, borderRadius: 14, justifyContent: 'center', backgroundColor: 'rgba(255,255,255,0.12)' } },
        h(Text, { style: { fontSize: 12, fontWeight: 600, color: '#ffffff' } }, t('hands.banner.stop'))),
      h(View, { onClick: resumeHands, style: { paddingHorizontal: 16, height: 28, borderRadius: 14, justifyContent: 'center', backgroundColor: AMBER } },
        pressed ? h(DoneRing, null) : null,
        h(Text, { style: { fontSize: 12, fontWeight: 700, color: '#2b2110' } }, t('hands.turn.done'))))));
}

// The agent's cursor: built once, out of React's sight, then only lord-server moves it. Violet arrow (a rounded tip at the
// point), a ripple ring and the client's name "· reported" (as the prompt says: what the program calls itself, not
// verified). The name comes from lord-server, cleaned there (printable, no bidi or control characters, 40 bytes at most)
// and is cut again here.
export const HANDS_CURSOR_Z = 99.5;                      // server/src/hands/handscur.h HANDSCUR_Z
const TIP = 24, VIOLET = '#8b5cf6';
let cursorNodes = null, cursorOk = false;
// the nodes once; lord.hands.cursor until lord-server takes them (false before the desktop's root is up, or if it ever
// refuses: HandsCursor tries again)
function buildCursor() {
  if (cursorOk) return cursorNodes;
  if (typeof lord === 'undefined' || !lord.hands || typeof lord.hands.cursor !== 'function') return null;
  if (!cursorNodes) {
    let ring = 0, text = 0;
    const root = overlayTree(HANDS_CURSOR_Z, { left: -1000, top: -1000, width: 240, height: 72, display: 'none', direction: 'ltr' }, (el, r) => {
      ring = el('view', { position: 'absolute', left: TIP - 5, top: TIP - 5, width: 10, height: 10, borderRadius: 5, border: `2px solid ${VIOLET}`, opacity: 0 }, r);
      // the arrow: a teardrop whose sharp corner is the point
      el('view', { position: 'absolute', left: TIP, top: TIP, width: 17, height: 17, backgroundColor: VIOLET, border: '2px solid #ffffff',
        borderTopLeftRadius: 1, borderTopRightRadius: 9, borderBottomRightRadius: 9, borderBottomLeftRadius: 9, boxShadow: '0 2px 6px rgba(0,0,0,0.45)' }, r);
      const pill = el('view', { position: 'absolute', left: TIP + 14, top: TIP + 19, height: 18, paddingHorizontal: 7, borderRadius: 9, justifyContent: 'center',
        backgroundColor: VIOLET, boxShadow: '0 2px 6px rgba(0,0,0,0.35)' }, r);
      const tx = el('text', { fontSize: 11, fontWeight: 600, color: '#ffffff', whiteSpace: 'nowrap' }, pill);
      text = lord.createNode('raw');
      lord.appendChild(tx, text);
    });
    if (!root) return null;
    cursorNodes = { root, ring, text, label: null };
  }
  try { cursorOk = lord.hands.cursor(cursorNodes.root, cursorNodes.ring) === true; } catch (e) { cursorOk = false; }
  return cursorNodes;
}
const RETRY_MS = 1000;
const cut = (str, n) => (str.length > n ? `${str.slice(0, n - 1)}…` : str);
export function HandsCursor() {
  const st = useStore(handsStatus);
  const motion = useStore(settings, (s) => `${(s.hands || {}).motion === 'machine' ? 'machine' : 'human'}|${!!s.reduceMotion}`);
  // the person's motion to lord-server; a change is refused while the agent owns the input (only the person's Settings
  // page changes it), so it is sent again until it is taken
  useEffect(() => {
    const a = api();
    if (!a || typeof a.motion !== 'function') return undefined;
    const [m, r] = motion.split('|');
    let timer = 0, live = true;
    const send = () => {
      try { a.motion(m, r === 'true'); } catch (e) { if (live) timer = setTimeout(send, RETRY_MS); }
    };
    send();
    return () => { live = false; if (timer) clearTimeout(timer); };
  }, [motion]);
  // (step 3) the person's grant is on: this session serves, with the allowlist the shell holds. Not after the panic key
  // or a pause in this session (the person turns it back on in Settings, no password: the grant never left)
  const stopped = useStore(handsStopped);
  const serveNow = shouldServe(st, stopped);
  useEffect(() => { refreshHands(); }, []);
  useEffect(() => {
    if (!serveNow) return undefined;
    // refused while an agent's input came last (hands.serve is the person's): tried again until it is taken
    setHandsOn(true);
    const timer = setInterval(() => { if (shouldServe(handsStatus.get(), handsStopped.get())) setHandsOn(true); else clearInterval(timer); }, RETRY_MS);
    return () => clearInterval(timer);
  }, [serveNow]);
  const granted = (st.clients || []).filter((c) => c.state === 'granted');
  const who = cut([...new Set(granted.map(clientName))].join(', '), 48);
  const label = t('hands.cursor.label', { client: who });
  useEffect(() => {
    let timer = 0, live = true;
    const apply = () => {
      const c = buildCursor();
      if (c && c.label !== label) {
        c.label = label;
        try { lord.setText(c.text, label); } catch (e) { /* gone */ }
      }
      // registration failed (the root not up yet, a refusal): again, until lord-server takes the nodes
      if (!cursorOk && live) timer = setTimeout(apply, RETRY_MS);
    };
    apply();
    return () => { live = false; if (timer) clearTimeout(timer); };
  }, [label, granted.length]);
  return null;
}

refreshHands();
