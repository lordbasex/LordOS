// hands_app_names_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself; QA ws226, F8/F10/F11 and their
// class): every native app an AI agent may open is mounted as its window is (apps/<id>/index.jsx inside the window's
// context) over the stub lord, and Hands' own reader (sdk/handsmodel.js serializeTree, filter "interactive") reads its
// main window. A control an agent can press, set or type into must say what it is: a line with a role and no name
// fails. The stub has no catalogs, so a name is its locale key, and no services, so most apps show their first screen
// with nothing in it; the screens the QA pass found (a note open in Notes, the World Clock, Files' list view) are filled
// in below. Not opened, on purpose: Camera, LordOS Studio and the Voice Recorder (a private desktop still uses the real
// camera and microphone, and no agent is taught to open them); the person-only apps (sdk/handsdeny.js PERSON_ONLY_APPS:
// an agent never reads them below `full`); the hidden helper windows (appabout, forcequit, sysprobe).
// LEFT lists what is deliberately left without a name, each with its reason: a line is matched by app and by the
// smallest box that tells it apart. Prints "ok <name>" or "FAIL <name> <detail>".
import './hands_app_names_scene_lord.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import { settings } from '../../sdk/index.js';
import { serializeTree, makeRefs, INTERACTIVE } from '../../sdk/handsmodel.js';
import { PERSON_ONLY_APPS } from '../../sdk/handsdeny.js';
import About from '../../apps/about/index.jsx';
import Calculator from '../../apps/calculator/index.jsx';
import Calendar from '../../apps/calendar/index.jsx';
import Characters from '../../apps/characters/index.jsx';
import Cleaner from '../../apps/cleaner/index.jsx';
import Clock from '../../apps/clock/index.jsx';
import Contacts from '../../apps/contacts/index.jsx';
import Databases from '../../apps/databases/index.jsx';
import Editor from '../../apps/editor/index.jsx';
import Files from '../../apps/files/index.jsx';
import Fonts from '../../apps/fonts/index.jsx';
import Help from '../../apps/help/index.jsx';
import Logs from '../../apps/logs/index.jsx';
import Machines from '../../apps/machines/index.jsx';
import Mail from '../../apps/mail/index.jsx';
import Monitor from '../../apps/monitor/index.jsx';
import Notes from '../../apps/notes/index.jsx';
import Pdf from '../../apps/pdf/index.jsx';
import Photos from '../../apps/photos/index.jsx';
import Player from '../../apps/player/index.jsx';
import Reminders from '../../apps/reminders/index.jsx';
import Scanner from '../../apps/scanner/index.jsx';
import Screenshots from '../../apps/screenshots/index.jsx';
import Settings from '../../apps/settings/index.jsx';
import Sysinfo from '../../apps/sysinfo/index.jsx';
import Terminal from '../../apps/terminal/index.jsx';
import { notesStore } from '../../apps/notes/store.js';

const { parents, texts, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let k = 0; k < 3; k++) { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 25)); } };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodesOf = (s) => [...texts].filter(([id, x]) => String(x) === s && inTree(id)).map(([id]) => id);
const click = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
// a click on a text goes to the first node up from it that takes it
const clickText = async (s, done = () => false) => { let n = nodesOf(s)[0]; for (let i = 0; n && i < 6 && !done(); i++, n = parents.get(n)) await click(n); };

const APPS = { about: About, calculator: Calculator, calendar: Calendar, characters: Characters, cleaner: Cleaner, clock: Clock, contacts: Contacts,
  databases: Databases, editor: Editor, files: Files, fonts: Fonts, help: Help, logs: Logs, machines: Machines, mail: Mail, monitor: Monitor, notes: Notes,
  pdf: Pdf, photos: Photos, player: Player, reminders: Reminders, scanner: Scanner, screenshots: Screenshots, settings: Settings, sysinfo: Sysinfo, terminal: Terminal };
check('no person-only app is opened here', Object.keys(APPS).every((id) => !PERSON_ONLY_APPS.includes(id)));
check('Camera, Studio and the Voice Recorder are never opened', !('camera' in APPS) && !('studio' in APPS) && !('recorder' in APPS));

const readNow = () => serializeTree(rt.hostRoots(), { box: () => [0, 0, 10, 10], refs: makeRefs(), filter: 'interactive', maxChars: 400000 }).text;
// what is deliberately left without a name: [app, a pattern of the line, the reason]
const LEFT = [];
const leftOut = (app, line) => LEFT.some(([a, re]) => a === app && re.test(line));

// what the window shows before it is read: the screens the QA pass named
const PREPARE = {
  notes: async () => {
    notesStore.set((s) => ({ ...s, loaded: true, list: [{ slug: 'a-note', title: 'A note', body: '# A note\n\nmilk', color: 'yellow', updated: 1700000000, desktop: false }] }));
    await flush();
    await clickText('A note');
    await clickText('notes.edit', () => /textarea/.test(readNow()));
  },
  clock: async () => {
    settings.set({ clock: { cities: ['Europe/Madrid', 'Asia/Tokyo'] } });
    await flush();
    await clickText('clock.tab.world');
  },
};

class Catch extends React.Component {
  constructor(p) { super(p); this.state = { err: null }; }
  static getDerivedStateFromError(err) { return { err }; }
  render() { return this.state.err ? h(rt.Text, null, `crashed ${this.props.app}: ${String(this.state.err && this.state.err.stack).replace(/\s*\n\s*/g, " | ").slice(0, 600)}`) : this.props.children; }
}
globalThis.requestAnimationFrame = globalThis.requestAnimationFrame || ((fn) => setTimeout(() => fn(Date.now()), 16));
globalThis.cancelAnimationFrame = globalThis.cancelAnimationFrame || clearTimeout;
const cerr = console.error;
console.error = () => {};
const only = (process.env.HANDS_NAMES_ONLY || '').split(',').filter(Boolean);
for (const [id, App] of Object.entries(APPS)) {
  if (only.length && !only.includes(id)) continue;
  let crashed = '';
  try {
    rt.render(h(rt.View, { key: id, style: { width: 900, height: 600 } },
      h(Catch, { app: id }, h(AppWindowContext.Provider, { value: { id: `${id}-1`, args: {}, focused: true } }, h(App)))));
    await flush();
    if (PREPARE[id]) await PREPARE[id]();
    await flush();
  } catch (e) { crashed = String(e && e.message).slice(0, 200); }
  const roots = rt.hostRoots();
  const text = serializeTree(roots, { box: () => [0, 0, 10, 10], refs: makeRefs(), filter: 'interactive', maxChars: 400000 }).text;
  const lines = text.split('\n').filter(Boolean);
  const boomText = [...texts].find(([nid, s]) => String(s).startsWith(`crashed ${id}: `) && inTree(nid));
  const boom = boomText ? String(boomText[1]) : '';
  const roles = [...INTERACTIVE].join('|');
  const bare = lines.filter((l) => new RegExp(`^\\s*(${roles}) \\[ref_\\d+\\]`).test(l) && !/^\s*(terminal|app) /.test(l) && !leftOut(id, l));
  if (process.env.HANDS_NAMES_DUMP) console.log(`DUMP ${id}: ${JSON.stringify(text)}`);
  // (an app whose service the stub lacks shows only its "not available" text: nothing to press, nothing to name)
  const every = serializeTree(roots, { box: () => [0, 0, 10, 10], refs: makeRefs(), maxChars: 400000 }).text;
  check(`${id}: its window is drawn over the stub`, !crashed && !boom && every.length > 0, crashed || boom || 'nothing drawn');
  check(`${id}: every control in its window has a name`, bare.length === 0, `${bare.length}: ${JSON.stringify(bare.slice(0, 12))}`);
  if (id === 'notes') {
    check('Notes: the open note\'s editor is a text area named by its key, with its text\'s beginning as value', /textarea "notes\.textArea" \[ref_\d+\] value="# A note milk"/.test(text), lines.filter((l) => /textarea|milk/.test(l)).join(' | '));
    check('Notes: the six colours of the toolbar are named', ['yellow', 'pink', 'green', 'blue', 'purple', 'gray'].every((c) => new RegExp(`radio "notes\\.color\\.${c}"`).test(text)), lines.filter((l) => /color/.test(l)).join(' | '));
    check('Notes: a note in the list is a row', /row "A note[^"]*" \[ref_\d+\] \{selected\}/.test(text), lines.filter((l) => /A note/.test(l)).join(' | '));
  }
  if (id === 'clock') check('Clock: a city\'s remove button is named with the city', /button "clock\.world\.remove"/.test(text) && !/"✕"/.test(text), lines.filter((l) => /✕|remove/.test(l)).join(' | '));
  if (id === 'editor') check('Text Editor: the text is a text area named by its key', /textarea "editor\.textArea" \[ref_\d+\] value=""/.test(text), lines.filter((l) => /textarea/.test(l)).join(' | '));
  if (id === 'files') {
    check('Files: a place of the sidebar and a file are rows', /row "[^"]*Documents[^"]*" \[ref_\d+\]/.test(text) && /row "[^"]*report\.txt[^"]*" \[ref_\d+\]/.test(text), lines.filter((l) => /Documents|report/.test(l)).join(' | '));
  }
  rt.render(null);
  await flush();
}
console.error = cerr;
process.exit(0);
