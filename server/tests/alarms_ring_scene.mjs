// alarms_ring_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): while an alarm or the timer rings (sdk/alarms.js)
// something on the screen stops it, whatever the notifications of Clock are set to: denied, style None, Do Not Disturb, the firewall's
// "no notifications", and with newer banners over it. Those settings go on silencing any other notification of Clock's.
// The real alarms.js and notify.js; the waits are kept and run by hand. Prints "ok <name>" or "FAIL <name>".
import './sentinela_scene_stubs.js';
import { notify, notifications, notifyHistory, openNotification, clearNotifyHistory } from '../../sdk/notify.js';
import { clockAlarms, timerStart, timerReset, startAlarms, ringing } from '../../sdk/alarms.js';
import * as SDK from '../../sdk/index.js';
import { settings } from '../../sdk/settings.js';
import { sound } from '../../sdk/sound.js';

const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
let now = Date.UTC(2026, 11, 29, 8), played = 0, blocked = false;
Date.now = () => now;
sound.play = () => { played++; };
lord.fw = { blocks: (app, what) => blocked && app === 'lordos' && what === 'no-notifications' };
let seq = 0;
const timers = new Map();
globalThis.setTimeout = (f, ms = 0) => { timers.set(++seq, { f, at: now + ms }); return seq; };
globalThis.setInterval = (f, ms) => { timers.set(++seq, { f, at: now + ms, every: ms }); return seq; };
globalThis.clearTimeout = globalThis.clearInterval = (id) => { timers.delete(id); };
const pass = (ms) => {
  const end = now + ms;
  for (;;) {
    const next = [...timers].filter(([, x]) => x.at <= end).sort((a, b) => a[1].at - b[1].at)[0];
    if (!next) break;
    const [id, x] = next;
    now = Math.max(now, x.at);
    if (x.every) x.at += x.every; else timers.delete(id);
    x.f();
  }
  now = end;
};
const prefs = (clock, more = {}) => settings.set((s) => ({ ...s, notifications: { dnd: false, seen: [], apps: { clock }, ...more } }));
const banners = () => notifications.get().filter((n) => n.app === 'clock');
const button = (n, id) => n?.actions.find((a) => a.id === id);
const start = { timer: () => timerStart(5), alarm: () => { const d = new Date(now + 60e3); clockAlarms.add({ h: d.getHours(), m: d.getMinutes() }); } };
startAlarms();

const cases = {
  'as it comes': () => prefs({}),
  denied: () => prefs({ allow: false }),
  'style None': () => prefs({ style: 'none' }),
  'Do Not Disturb': () => prefs({}, { dnd: true }),
  'no notifications in the firewall': () => { prefs({}); blocked = true; },
};
for (const [name, set] of Object.entries(cases)) for (const what of ['timer', 'alarm']) {
  blocked = false;
  set();
  clearNotifyHistory();
  start[what]();
  for (let i = 0; i < 70 && !ringing.get().length; i++) pass(1e3);
  played = 0;
  pass(10e3);
  const [n] = banners();
  check(`${what}, ${name}: it sounds, and Stop is on the screen`, played > 2 && banners().length === 1 && !!button(n, 'stop') && n.sticky, `${played} ${banners().length}`);
  if (n) openNotification(n, button(n, 'stop'));
  played = 0;
  pass(60e3);
  check(`${what}, ${name}: Stop stops it`, played === 0 && !banners().length && !ringing.get().length, `${played}`);
  const quiet = name !== 'as it comes', id = notify({ app: 'clock', title: 'something else' });
  check(`${what}, ${name}: any other notification of Clock's follows it`, banners().length === (quiet ? 0 : 1) && (id === 0) === (name === 'denied' || blocked), `${id} ${banners().length}`);
  pass(20e3);
}
blocked = false;

// denied: nothing is kept in the centre, as for any other notification of an app that is denied
prefs({ allow: false });
clearNotifyHistory();
start.timer();
pass(6e3);
check('denied: it is not kept in the centre', banners().length === 1 && notifyHistory.get().length === 0);
openNotification(banners()[0], button(banners()[0], 'stop'));

// newer banners push the oldest ones out, never the one that rings
prefs({});
start.timer();
pass(6e3);
for (let i = 0; i < 6; i++) notify({ app: 'files', title: `file ${i}`, sticky: true });
check('six newer banners: still there', banners().length === 1 && notifications.get().length === 4, `${notifications.get().map((n) => n.title)}`);
openNotification(banners()[0], button(banners()[0], 'stop'));
played = 0;
pass(30e3);
check('and Stop stops it', played === 0);

// the minute of sound is over: what those settings hide goes from the screen, and stays in the centre when it isn't denied
for (const [name, kept] of [['as it comes', true], ['denied', false], ['style None', false], ['Do Not Disturb', false], ['no notifications in the firewall', false]]) {
  blocked = false;
  cases[name]();
  clearNotifyHistory();
  start.timer();
  pass(50e3);
  const during = banners().length;
  pass(30e3);
  check(`nobody stops it, ${name}: after the minute it ${kept ? 'stays' : 'goes'}`, during === 1 && banners().length === (kept ? 1 : 0) && !ringing.get().length, `${during} ${banners().length}`);
  check(`nobody stops it, ${name}: the centre`, notifyHistory.get().length === (name === 'denied' || blocked ? 0 : 1), `${notifyHistory.get().length}`);
  for (const n of banners()) openNotification(n, button(n, 'stop'));
}
prefs({});
start.timer();
pass(80e3);
for (let i = 0; i < 6; i++) notify({ app: 'files', title: `file ${i}`, sticky: true });
check('and once it is quiet, newer banners push it out as any other', !banners().length);
notifications.set([]);

// only LordOS's own Clock, and only while it rings: nobody gets it by calling itself a clock or marking its notice
const claims = { ringing: true, always: true, sticky: true, urgency: 2 };
const seen = () => notifications.get().length;
for (const [name, set] of Object.entries(cases)) {
  if (name === 'as it comes') continue;
  blocked = false;
  set();
  settings.set((s) => ({ ...s, notifications: { ...s.notifications, apps: Object.fromEntries(['clock', 'theme', 'linux:clock', 'linux:org.gnome.clocks', 'linux:org.demo.clock', 'lordos-web.clock'].map((id) => [id, s.notifications.apps.clock])) } }));
  clearNotifyHistory();
  notify({ app: 'clock', title: 'x', ...claims });
  check(`${name}: notify() can't ask for it`, seen() === 0);
  if (blocked) continue;              // the rule of LordOS's own apps; a Linux app's is checked where its call arrives (notifyd.c)
  // Linux, Flatpak and web apps: what lord-server hands over from the bus (sdk/hardware.jsx)
  const bus = (more) => globalThis.__lordHw('notify', { id: 1, title: 'x', body: 'y', actions: [['stop', 'Stop']], timeout: 0, ...claims, ...more });
  bus({ id: 1, app: 'clock', desktop: 'clock' });
  bus({ id: 2, app: 'Clock', desktop: 'org.gnome.clocks' });
  bus({ id: 3, app: 'clock', desktop: 'clock', flatpak: 'org.demo.clock' });
  bus({ id: 4, app: 'clock', desktop: 'clock', webApp: 'clock' });
  check(`${name}: they did arrive`, name === 'denied' ? !notifyHistory.get().length : notifyHistory.get().filter((n) => n.title === 'x' && n.app.startsWith('linux:')).length >= 3, JSON.stringify(notifyHistory.get().map((n) => n.app)));
  check(`${name}: nor can a Linux, a Flatpak or a web app`, seen() === 0, JSON.stringify(notifications.get().map((n) => n.app)));
}
blocked = false;
prefs({});
globalThis.__lordHw('notify', { id: 5, app: 'clock', desktop: 'clock', title: 'x', actions: [], ...claims });
check('one of them that is allowed isn\'t Clock\'s nor marked', seen() === 1 && notifications.get()[0].app === 'linux:clock' && notifications.get()[0].ringing === false, JSON.stringify(notifications.get()[0]));
notifications.set([]);
// (a community theme: tests/cube_community_scene.mjs)
// the SDK that apps get, isolated ones in their own process too, doesn't have it
check('and it isn\'t in the SDK', SDK.notifyRinging === undefined && typeof SDK.notify === 'function');

// no option of notify() does that for anybody else
prefs({ allow: false });
check('an ordinary notification can\'t ask for it', notify({ app: 'clock', title: 'x', always: true, ringing: true, sticky: true }) === 0 && !banners().length);
timerReset();
process.exit(0);
