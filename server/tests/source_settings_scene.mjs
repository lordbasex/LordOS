// source_settings_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): the microphone and the camera each
// app uses, chosen in its settings window (sdk/sourcepicker.jsx, sdk/sourcemodel.js): Voice Recorder, Camera,
// Screenshots, LordOS Studio, and Personal Voice's sheet. For each one:
//   - a person chooses and it is saved with its name, the unplugged one stays in the list, and the automatic one can be
//     chosen while it is unplugged and stays chosen when it is back (the Recorder of 0.8.10.5 didn't save it);
//   - an AI agent's input (Hands) changes nothing: the control is in a 'never' surface, and the write is refused as well
//     with 'person-only', whatever reached it (the pop-up, its set_value, a switch, Screenshots' Options menu, Mic Mode);
//   - turning the microphone off is let through.
// And the level: heard only with the app's own permission, by one window at a time, and off when its window closes.
// Two microphones and two cameras that don't exist; nothing is opened.
import React from 'react';
import { readFileSync } from 'node:fs';
import * as rt from '@lordos/runtime';
import { flush, check, errs } from './app_skin_helpers.js';
import { AppWindowContext } from '../../sdk/components.jsx';
import { settings, windows, wm, configureWindows, refreshCameras, permsRev, createStore } from '../../sdk/index.js';
import { normalizeStudio } from '../../sdk/studiomodel.js';
import { menuRows } from '../../apps/screenshots/toolbar.jsx';
import { setOptions } from '../../apps/screenshots/state.js';
import * as Recorder from '../../apps/recorder/index.jsx';
import * as Camera from '../../apps/camera/index.jsx';
import * as Shots from '../../apps/screenshots/index.jsx';
import * as Studio from '../../apps/studio/index.jsx';
import { PersonalVoiceSheet } from '../../apps/settings/PersonalVoice.jsx';
import { LevelMeter } from '../../sdk/sourcepicker.jsx';
import { MicModePanel } from '../../sdk/studio.jsx';
import { useTheme } from '../../sdk/theme.js';
import { enableShellLayers, LAYERS } from '../../sdk/layers.js';

const h = React.createElement;
enableShellLayers();
const L = globalThis.lord;
const any = (o) => new Proxy(o, { get: (t, k) => (k in t ? t[k] : () => undefined) });
const cat = (l, ns) => { try { return readFileSync(`../assets/locales/${l}/${ns}.json`, 'utf8'); } catch (e) { return null; } };
L.locale = { languages: () => ['en'], get: () => 'en', catalog: cat };
const en = (k, v = {}) => Object.entries(v).reduce((s, [n, x]) => s.replace(`{${n}}`, x), JSON.parse(cat('en', k.split('.')[0]))[k.slice(k.indexOf('.') + 1)]);
const eq = (name, a, b) => check(name, JSON.stringify(a) === JSON.stringify(b), `${JSON.stringify(a)} instead of ${JSON.stringify(b)}`);

const DESK = 'Desk Microphone', USB = 'USB Microphone';
const MICS = [{ index: 1, name: 'alsa_input.desk', description: DESK, monitorOf: -1 }, { index: 2, name: 'alsa_input.usb', description: USB, monitorOf: -1 }];
const CAMS = [{ device: '/dev/video90', name: 'Laptop Camera', bus: 'usb-1' }, { device: '/dev/video91', name: 'Desk Camera', bus: 'usb-2' }];
let gone = [], meters = [], perm = {}, defaults = [];
const state = () => { const s = MICS.filter((m) => !gone.includes(m.name)).map((m, i) => ({ ...m, default: i === 0 })); return { connected: true, sinks: [], inputs: [], outputs: [], sources: s, defaultSource: s[0]?.name || '' }; };
L.fs.createAsync = null;                               // the file's name goes to audioRecord as it is
L.sound = any({ state, meter: (i, app) => { meters.push([i ?? -1, app]); return true; }, setDefault: (...a) => { defaults.push(a); return true; } });
L.media = any({ cameras: () => CAMS.filter((c) => !gone.includes(c.bus)), camera: () => 40, camerasAsync: null });
L.studio = any({ status: () => ({ available: true, gpu: true, faces: true, loopback: 'ready', sources: [], apps: [], fps: 0, hub: 0 }), preview: () => 41, set: () => true });
L.perms = { names: () => ['microphone', 'camera'], get: (app, p) => perm[`${app}.${p}`] || 'allow', set: () => true, list: () => [] };
// an agent's input: injecting() is true only while lord-server delivers the event
let agent = false, refused = [];
L.hands = any({ injecting: () => agent, agentOpen: () => true, refuseInput: (w) => { refused.push(w); } });
const as = async (who, fn) => { agent = who; try { fn(); } finally { agent = false; } await flush(); };

const APPS = [['recorder', Recorder], ['camera', Camera], ['screenshots', Shots], ['studio', Studio]];
configureWindows({ apps: APPS.map(([id, m]) => ({ id, name: id, size: [820, 560], minSize: [300, 200], App: m.default })) });
L.getLayout = () => [0, 0, 840, 560];
let top = null;
const bodyStore = createStore(null);
function Win({ w }) { const A = APPS.find(([id]) => id === w.app)[1].default; return h(AppWindowContext.Provider, { value: { id: w.id, args: w.args || {}, focused: true } }, h(A)); }
function Desk() {
  const ws = React.useSyncExternalStore(windows.subscribe, windows.get);
  return h(rt.View, { ref: (n) => { top = n; } }, ...ws.map((w) => h(Win, { key: w.id, w })), React.useSyncExternalStore(bodyStore.subscribe, bodyStore.get));
}
let mounted = false;
const show = async (el) => { bodyStore.set(el || null); if (!mounted) { mounted = true; rt.render(h(Desk)); } await flush(); };
// a pop-up's list and a sheet are drawn in the shell's layers
const nodes = () => { const out = []; const walkLayer = (z) => { for (let c = rt.layerContainer(z)?.first; c; c = c.next) walk(c, null); }; function walk(n, deny) { if (!n) return; const d = n.props?.handsDeny === 'never' ? 'never' : deny; out.push([n, d]); for (let c = n.first; c; c = c.next) walk(c, d); } walk(top, null); for (const z of Object.values(LAYERS)) walkLayer(z); return out; };
const find = (fn) => nodes().filter(([n]) => fn(n));
const tap = (n) => { __lordEvent('down', n.id, 1, 1, 0); __lordEvent('up', n.id, 1, 1, 0); };
const byText = (s) => find((n) => n.type === 'raw' && n.text === s).pop()?.[0];
const press = async (s, who = false) => { const n = typeof s === 'string' ? byText(s)?.parent : s; if (!n) { check(`there is "${s}"`, false); return; } await as(who, () => tap(n)); };
const combo = () => find((n) => n.props?.accessibilityRole === 'combobox')[0];
const value = () => combo()?.[0].props.accessibilityValue;
const setValue = (label, who = false) => as(who, () => combo()[0].props.handsSetValue(label));
// the pop-up opened by the person, and an entry clicked by whoever
const pick = async (label, who) => {
  await as(false, () => tap(combo()[0]));
  const o = find((n) => n.props?.accessibilityRole === 'option').find(([n]) => { let hit = false; (function w(x) { if (!x) return; if (x.type === 'raw' && x.text === label) hit = true; for (let c = x.first; c; c = c.next) w(c); })(n); return hit; });
  if (!o) { check(`the pop-up has "${label}"`, false, find((n) => n.type === 'raw').map(([n]) => n.text).join(' | ')); return; }
  if (who) check(`the list of "${label}" is out of an agent's reach too`, o[1] === 'never');
  await as(who, () => tap(o[0]));
  if (find((n) => n.props?.accessibilityRole === 'option').length) await as(false, () => tap(combo()[0]));
};
const sound = async () => { globalThis.__lordSound('state', state()); refreshCameras(); await flush(); };
const closeAll = async () => { for (const w of [...windows.get()]) wm.close(w.id, true); await show(null); };

// one source of one app: saved() what is kept ([id, name]), its automatic entry, the two entries, how one goes away
async function source(what, { saved, auto, a, b, bid, hw, warn }) {
  check(`${what}: its control is out of every agent's reach`, combo()?.[1] === 'never');
  eq(`${what}: the automatic one first, with what it is now`, value(), auto(a));
  refused = [];
  await setValue(b, true);
  eq(`${what}: an agent's set_value changes nothing`, saved(), ['', '']);
  await pick(b, true);
  eq(`${what}: nor its click in the pop-up`, saved(), ['', '']);
  check(`${what}: both refused as the person's`, refused.length === 2 && refused.every((w) => w === 'person-only'), JSON.stringify(refused));
  await pick(b, false);
  eq(`${what}: the person's choice is saved, with its name`, saved(), [bid, b]);
  refused = [];
  await setValue(auto(a), true);
  eq(`${what}: an agent doesn't take it back to the automatic one`, [saved(), refused], [[bid, b], ['person-only']]);
  gone = [hw]; await sound();
  eq(`${what}: unplugged, it stays in the list, said`, value(), en('sources.gone', { name: b }));
  check(`${what}: and what is used meanwhile`, !!byText(warn));
  await pick(auto(a), false);
  eq(`${what}: unplugged, the automatic one can be chosen for good`, saved(), ['', '']);
  gone = []; await sound();
  eq(`${what}: and it stays when the other is back`, [saved(), value()], [['', ''], auto(a)]);
}
const sysMic = (name) => en('recorder.set.system', { name });
const autoCam = (name) => en('sources.autoCam', { name });
const MIC = { auto: sysMic, a: DESK, b: USB, bid: 'alsa_input.usb', hw: 'alsa_input.usb', warn: en('recorder.set.missing', { name: USB }) };
const CAM = { auto: autoCam, a: 'Laptop Camera', b: 'Desk Camera', hw: 'usb-2', warn: en('sources.goneCam', { name: 'Desk Camera', now: 'Laptop Camera' }) };
const str = (x) => x || '';
await show(null); await sound();

wm.open('recorder', { instance: 'settings', args: { settings: 'mic' } }); await flush();
await source('Recorder', { ...MIC, saved: () => [str(settings.get().recorder?.mic), str(settings.get().recorder?.micName)] });
await closeAll();

wm.open('camera', { instance: 'settings', args: { settings: 'cam' } }); await flush();
await source('Camera, the camera', { ...CAM, bid: 'usb-2', saved: () => [str(settings.get().camera?.key), str(settings.get().camera?.keyName)] });
await press(en('sources.cameraMicHint'));
await source('Camera, the videos\' microphone', { ...MIC, saved: () => [str(settings.get().camera?.mic), str(settings.get().camera?.micName)] });
await closeAll();

// a /dev/videoN saved by an older LordOS becomes that camera, by what it is, at the first list
settings.set({ camera: { was: '/dev/video91', mirror: false } });
wm.open('camera', { instance: 'settings', args: { settings: 'cam' } }); await flush();
eq('Camera: an older version\'s choice is carried over', settings.get().camera, { mirror: false, key: 'usb-2', keyName: 'Desk Camera' });
await closeAll();
settings.set({ camera: null });

wm.open('studio', { instance: 'settings', args: { settings: 'cam' } }); await flush();
const studio = () => normalizeStudio(settings.get().studio);
await source('Studio, the camera', { ...CAM, bid: 'usb-2', saved: () => [studio().camera, studio().cameraName] });
await press(en('sources.studioAppsHint'));
const sw = () => find((n) => n.props?.accessibilityRole === 'switch')[0];
refused = [];
check('Studio, Every app: its switch is out of every agent\'s reach', sw()?.[1] === 'never');
await press(sw()[0], true);                            // on until someone turns it off
check('Studio, Every app: an agent may turn it off', studio().on === false && !refused.length);
await press(sw()[0], true);
eq('Studio, Every app: an agent doesn\'t turn it on', [studio().on, refused], [false, ['person-only']]);
await press(sw()[0]);
check('Studio, Every app: the person does', studio().on === true);
await closeAll();

function Mode() { return h(MicModePanel, { th: useTheme(), room: 500 }); }
await show(h(Mode));
MICS.push({ index: 3, name: 'lordos_voice_isolation', description: 'LordOS Noise Reduction', monitorOf: -1 }); await sound();
refused = []; defaults = [];
await press(en('studio.micVoice'), true);
eq('Studio, Mic Mode: an agent changes neither the mode nor the computer\'s microphone', [studio().mic, defaults, refused], ['standard', [], ['person-only']]);
await press(en('studio.micVoice'));
eq('Studio, Mic Mode: the person does', [studio().mic, defaults.length > 0], ['voice', true]);
MICS.pop(); await sound();
await closeAll();

const shots = () => settings.get().screenshots || {};
wm.open('screenshots', { instance: 'settings', args: { settings: 'mic' } }); await flush();
await source('Screenshots', { ...MIC, saved: () => [str(shots().micSource), str(shots().micName)] });
check('Screenshots: the switch is out of every agent\'s reach', sw()?.[1] === 'never');
refused = [];
await press(sw()[0], true);
eq('Screenshots: an agent doesn\'t turn the microphone on in its settings', [!!shots().mic, refused], [false, ['person-only']]);
const row = () => menuRows({ ...shots(), mic: !!shots().mic }, 'main', { recents: [], front: null, protectedCount: 0, actions: {} }).find((r) => r.key === 'mic');
refused = [];
await as(true, () => row().run());
eq('Screenshots: nor in the toolbar\'s Options', [!!shots().mic, refused], [false, ['person-only']]);
await as(true, () => setOptions({ timer: 5, mic: true, micSource: 'alsa_input.usb', micName: USB }));
eq('Screenshots: only that change is dropped', [shots().timer, !!shots().mic, str(shots().micSource)], [5, false, '']);
await as(false, () => row().run());
check('Screenshots: the person turns it on in the Options', shots().mic === true);
await as(true, () => row().run());
check('Screenshots: an agent may turn it off', shots().mic === false);
await press(sw()[0]);
check('Screenshots: the person turns it on in its settings', shots().mic === true);
await closeAll();

// Personal Voice's sheet: the choice is for that voice only
let recorded = null;
L.media = any({ audioRecord: (app, file, o) => { recorded = o.source; return 60; }, cameras: () => CAMS });
function Sheet() {
  const [host, setHost] = React.useState(null);
  return h(rt.View, null, h(rt.View, { ref: setHost }), host ? h(AppWindowContext.Provider, { value: { id: 'settings', args: {}, focused: true, overlayHost: host } }, h(PersonalVoiceSheet, { lang: 'en', onClose: () => {} })) : null);
}
await show(h(Sheet));
check('Personal Voice: its control is out of every agent\'s reach', combo()?.[1] === 'never');
const now = value();
refused = [];
await setValue(USB, true);
eq('Personal Voice: an agent changes nothing', [value(), refused], [now, ['person-only']]);
await setValue(USB);
eq('Personal Voice: the person does', value(), USB);
await press(sw()[0]);                                  // the consent
await press(en('settings.ai.pv.begin')); await flush();
eq('Personal Voice: it records with that one', recorded, 'alsa_input.usb');
await closeAll();

// the level: the app's permission, one window at a time, off with its window
perm = { 'recorder.microphone': 'deny' }; meters = [];
wm.open('recorder', { instance: 'settings', args: { settings: 'mic' } }); await flush();
check('the level: denied, nothing is heard, and the way to Privacy', !meters.some(([i]) => i >= 0) && !!byText(en('sources.deniedMic', { app: en('apps.recorder') })) && !!byText(en('screenshots.refused.open')), JSON.stringify(meters));
perm = { 'recorder.microphone': 'ask' }; permsRev.set((n) => n + 1); await flush();
check('the level: not asked for yet, nothing is heard until a button', !meters.some(([i]) => i >= 0) && !!byText(en('sources.try')), JSON.stringify(meters));
perm = {}; permsRev.set((n) => n + 1); await flush();
eq('the level: allowed, the one in use, for that app', meters.pop(), [1, 'recorder']);
// Settings → Sound beside it
const Sound = (props) => h(AppWindowContext.Provider, { value: { id: 'settings', args: {}, focused: true } }, h(LevelMeter, { small: true, name: 'alsa_input.usb', ...props }));
meters = [];
await show(h(Sound));
eq('the level: Settings → Sound takes it, for no app', meters.filter(([i]) => i >= 0), [[2, undefined]]);
check('the level: and the Recorder\'s settings say so', !!byText(en('sources.elsewhere')));
meters = [];
await show(null);
eq('the level: it goes back when Sound closes', meters.pop(), [1, 'recorder']);
meters = [];
await closeAll();
eq('the level: off with its window', meters.pop()?.[0], -1);

check('no React errors', !errs.length, JSON.stringify(errs.slice(0, 2)));
