// recorder_mic_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): the Voice Recorder's microphone. Four
// made-up ones with long names: nothing about them in the Recorder's window until it records, its settings window (every
// name whole, the system's first), the source each recording asks for, the chosen one unplugged before and while
// recording, what is remembered, a narrow window and Arabic. No microphone is opened.
import React from 'react';
import { readFileSync } from 'node:fs';
import * as rt from '@lordos/runtime';
import { flush, check, shown, errs } from './app_skin_helpers.js';
import { AppWindowContext } from '../../sdk/components.jsx';
import { settings, windows, wm, configureWindows, setLanguage } from '../../sdk/index.js';
import { appSettingsItem } from '../../sdk/appcontrol.js';
import { recorderPrefs, micToUse, systemMic, micInUse, micLabel } from '../../apps/recorder/micmodel.js';
import App from '../../apps/recorder/index.jsx';
import { recordingNow } from '../../apps/recorder/Settings.jsx';

const h = React.createElement;
const VOICE = 'lordos_voice_isolation';
const M = [
  { index: 1, name: 'alsa_input.pci', description: 'Built-in Audio Analog Stereo', monitorOf: -1 },
  { index: 2, name: VOICE, description: 'LordOS Noise Reduction', monitorOf: -1 },
  { index: 3, name: 'alsa_input.c930e', description: 'Webcam C930e Analog Stereo', monitorOf: -1 },
  { index: 4, name: 'alsa_input.usb', description: 'USB Advanced Audio Device Analog Stereo', monitorOf: -1 },
];
const MON = { index: 9, name: 'out.monitor', description: 'Monitor of Built-in Audio', monitorOf: 31 };
const state = (def, { without = [], stream, app = 'apps.recorder' } = {}) => ({ connected: true, sinks: [], inputs: [], defaultSource: def,
  sources: [MON, ...M].filter((m) => !without.includes(m.name)).map((m) => ({ ...m, default: m.name === def })),
  outputs: stream ? [{ index: 70, appId: 'org.lordos.Media', app, name: 'Recording', source: stream }] : [] });
const sound = async (st) => { globalThis.__lordSound('state', st); await flush(); };
const eq = (name, a, b) => check(name, JSON.stringify(a) === JSON.stringify(b), `${JSON.stringify(a)} instead of ${JSON.stringify(b)}`);

// ---- the model ----
eq('prefs: nothing saved', recorderPrefs(null), { mic: '', micName: '', format: 'opus' });
eq('prefs: a broken file', recorderPrefs({ mic: 3, micName: {}, format: 'exe' }), { mic: '', micName: '', format: 'opus' });
eq('the system\'s asks for no source', micToUse(state('alsa_input.usb'), ''), { source: '', missing: false });
eq('the chosen one', micToUse(state('alsa_input.usb'), 'alsa_input.c930e'), { source: 'alsa_input.c930e', missing: false });
eq('unplugged: the system\'s, and said', micToUse(state('alsa_input.usb', { without: ['alsa_input.c930e'] }), 'alsa_input.c930e'), { source: '', missing: true });
eq('a monitor is never a choice', micToUse(state('alsa_input.usb'), 'out.monitor'), { source: '', missing: true });
eq('the system\'s is the real default, not the first', systemMic(state('alsa_input.usb')).index, 4);
eq('no default known: no name is made up', systemMic(state('gone')), null);
eq('recording: the stream says which', micInUse(state('alsa_input.pci', { stream: 4 }), 'apps.recorder', 'alsa_input.c930e').index, 4);
eq('recording: another app\'s stream doesn\'t count', micInUse(state('alsa_input.pci', { stream: 4, app: 'x' }), 'apps.recorder', 'alsa_input.c930e').index, 3);
eq('Noise Reduction has its translated name', micLabel(M[1], 'Reducción de ruido'), 'Reducción de ruido');

// ---- the windows, with the real catalogs ----
const cat = (l, ns) => { try { return readFileSync(`../assets/locales/${l}/${ns}.json`, 'utf8'); } catch (e) { return null; } };
globalThis.lord.locale = { languages: () => ['en', 'es', 'ar'], get: () => 'es', catalog: cat };
const text = (l, k, v = {}) => Object.entries(v).reduce((s, [n, x]) => s.replace(`{${n}}`, x), JSON.parse(cat(l, k.split('.')[0]))[k.slice(k.indexOf('.') + 1)]);
const asked = [];
let next = 7;
globalThis.lord.media = new Proxy({ audioRecord: (app, file, o) => { asked.push(o.source); return next++; } }, { get: (o, k) => (k in o ? o[k] : () => undefined) });
globalThis.lord.fs.createAsync = null;                 // the file's name goes to audioRecord as it is
globalThis.lord.perms = { names: () => ['microphone'], get: () => 'allow', set: () => true, list: () => [] };
configureWindows({ apps: [{ id: 'recorder', name: 'Voice Recorder', size: [800, 480], minSize: [480, 360], App }] });
globalThis.lord.getLayout = () => [0, 0, 800, 480];

function Win({ w }) { return h(AppWindowContext.Provider, { value: { id: w.id, args: w.args || {}, focused: true } }, h(App)); }
let top = null;
function Desk() {
  const ws = React.useSyncExternalStore(windows.subscribe, windows.get);
  return h(rt.View, { ref: (n) => { top = n; } }, ...ws.map((w) => h(Win, { key: w.id, w })));
}
// the nodes in the tree now, depth first
const nodes = () => { const out = []; (function walk(n) { if (!n) return; out.push(n); for (let c = n.first; c; c = c.next) walk(c); })(top); return out; };
const find = (fn) => nodes().filter(fn);
const press = async (x) => { const n = x.type === 'raw' ? x.parent : x; __lordEvent('down', n.id, 1, 1, 0); __lordEvent('up', n.id, 1, 1, 0); await flush(); };
const byText = (s) => find((n) => n.type === 'raw' && n.text === s).pop();
const combo = () => find((n) => n.props?.accessibilityRole === 'combobox')[0];
const choose = async (label) => { combo().props.handsSetValue(label); await flush(); };
// the round red button: the last press target 56 wide
const record = async () => { await press(find((n) => n.props?.onClick && n.props?.style?.width === 56)[0]); };
const end = async () => { globalThis.__lordMedia(next - 1, 'closed', {}); await flush(); };
const es = (k, v) => text('es', k, v);

setLanguage('es');
await sound(state('alsa_input.usb'));
wm.open('recorder');
rt.render(h(Desk));
await flush();
check('the Recorder\'s window names no microphone', !!byText(es('recorder.all')) && !M.some((m) => shown(m.description)) && !shown(es('studio.micVoice')));
const item = appSettingsItem('recorder');
check('the app\'s menu has Settings… with its shortcut', item?.hint === '❖,' && item?.label === es('shell.app.settings'), JSON.stringify(item));
item?.onClick();
await flush();
const setWin = () => windows.get().find((w) => w.id === 'recorder#settings');
check('it opens a window of its own', !!setWin() && setWin().title === es('recorder.set.title'), JSON.stringify(setWin()?.title));
wm.close('recorder#settings'); await flush();
await press(find((n) => n.props?.accessibilityLabel === es('recorder.set.title'))[0]);
check('the gear opens it too', !!setWin());
check('two sections, the microphone first', !!byText(es('recorder.set.filesHint')) && !!byText(es('recorder.set.micHint')));

eq('the menu shows the system\'s, with its real name', combo().props.accessibilityValue, es('recorder.set.system', { name: M[3].description }));
for (const m of M) {
  const name = m.name === VOICE ? es('studio.micVoice') : m.description;
  await choose(name);
  check(`the menu has it, with its whole name: ${m.name}`, combo().props.accessibilityValue === name && settings.get().recorder.mic === m.name, combo().props.accessibilityValue);
}
await choose(es('studio.micVoice'));
check('Noise Reduction chosen: what it does is said', !!byText(es('recorder.set.noise', { name: es('studio.micVoice') })));
await choose(es('recorder.set.system', { name: M[3].description }));
check('and not with another one', !byText(es('recorder.set.noise', { name: es('studio.micVoice') })));
eq('and back to the system\'s', settings.get().recorder.mic, '');

await record();
eq('the system\'s: no source is asked for', asked.pop(), '');
check('recording: the window says which', !!byText(es('recorder.using', { name: M[3].description })));
await end();
check('not recording: it no longer does', !byText(es('recorder.using', { name: M[3].description })) && recordingNow.get() === null);

await choose(M[2].description);
eq('the choice is remembered', settings.get().recorder, { mic: M[2].name, micName: M[2].description, format: 'opus' });
await record();
eq('the chosen one is asked for by name', asked.pop(), M[2].name);
await choose(es('studio.micVoice'));
check('a change while recording says when it counts', !!byText(es('recorder.set.next')) && !!byText(es('recorder.using', { name: M[2].description })));
await sound(state('alsa_input.usb', { without: [M[2].name], stream: 4, app: es('apps.recorder') }));
check('unplugged while recording: the one it goes on with', !!byText(es('recorder.using', { name: M[3].description })));
await end();
await sound(state('alsa_input.usb'));
await record();
eq('Noise Reduction is asked for by name', asked.pop(), VOICE);
await end();

await choose(M[2].description);
await sound(state('alsa_input.pci', { without: [M[2].name] }));
check('unplugged: said, with its name', !!byText(es('recorder.set.missing', { name: M[2].description })));
eq('unplugged: the menu still shows the chosen one, and that it isn\'t there', combo().props.accessibilityValue, es('sources.gone', { name: M[2].description }));
await record();
eq('unplugged: the system\'s records', asked.pop(), '');
await end();
eq('unplugged: the choice is kept for when it is back', settings.get().recorder.mic, M[2].name);
await sound(state('alsa_input.pci'));
eq('back: it is the one again', combo().props.accessibilityValue, M[2].description);
// (0.8.10.5) with it unplugged the menu showed the system's as if it were chosen, so choosing it changed nothing and the
// unplugged one came back by itself later
await sound(state('alsa_input.pci', { without: [M[2].name] }));
await choose(es('recorder.set.system', { name: M[0].description }));
eq('unplugged: the system\'s can be chosen for good', settings.get().recorder, { mic: '', micName: '', format: 'opus' });
await sound(state('alsa_input.pci'));
eq('and stays chosen when the other one is back', combo().props.accessibilityValue, es('recorder.set.system', { name: M[0].description }));
await choose(M[2].description);

await press(byText(es('recorder.set.filesHint')));
await press(byText('MP3'));
eq('the export format is remembered, and the microphone kept', settings.get().recorder, { mic: M[2].name, micName: M[2].description, format: 'mp3' });
check('where the recordings are, and its button', !!byText(es('recorder.set.where')) && !!byText(es('recorder.set.open')));
await press(byText(es('recorder.set.micHint')));

// narrow: the menu fits in the window; the window's sections go above
wm.resize('recorder#settings', 480, 360); await flush();
const wide = find((n) => n.props?.ref || n.first === combo()).map((n) => n.props?.style?.width).find((x) => typeof x === 'number');
check('narrow: the menu is narrower than the window', wide > 200 && wide <= 480 - 66, String(wide));
// the system's then goes without the name it would cut, which "In use now" says whole
await choose(es('recorder.set.systemNone'));
check('narrow: no name is cut', combo().props.accessibilityValue === es('recorder.set.systemNone') && !!byText(M[0].description));
await choose(M[2].description);
setLanguage('ar'); await flush();
check('Arabic, its texts (right to left: tests/recorder_headless.sh)', !!byText(text('ar', 'recorder.set.source')) && combo().props.accessibilityValue === M[2].description);
check('no React errors', !errs.length, JSON.stringify(errs.slice(0, 3)));
process.exit(0);
