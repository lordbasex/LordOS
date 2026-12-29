// notify_expiry_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): a banner whose time is up
// (sdk/notify.js) goes with the reason 'expired', never 'closed', so a Linux or Flatpak app's notification stays in the
// centre with its buttons (sdk/hardware.jsx tells the app nothing then); the history keeps the icon it came with, for a
// centre whose app the registry doesn't list (a Flatpak app's). QA of 0.8.9.6.2. A click on a notification in the centre
// (openNotification) runs its default action, as a click on its banner does (QA of 0.8.9.6.2: WhatsApp's message in the
// centre did nothing). Prints "ok <name>" or "FAIL <name>".
import './sentinela_scene_stubs.js';
import '../../sdk/hardware.jsx';
import { castRuns, castEvent } from '../../sdk/screencast.jsx';
import { notify, notifications, notifyHistory, dismissNotification, openNotification } from '../../sdk/notify.js';

const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const wait = (ms) => new Promise((res) => setTimeout(res, ms));
const Icon = () => null;
const reasons = [];
let ran = 0;
const id = notify({ app: 'linux:org.gnome.clocks', label: 'Clocks', icon: Icon, title: 'Alarm', timeout: 1500,
  actions: [{ id: '0', label: 'Stop', run: () => { ran++; } }], onClose: (why) => reasons.push(why), sound: false });
check('notify-expiry: shown', id > 0 && notifications.get().some((n) => n.id === id));
await wait(1700);
check('notify-expiry: its time up, the banner goes as expired', !notifications.get().some((n) => n.id === id) && reasons.join() === 'expired', reasons.join());
const h = notifyHistory.get().find((n) => n.id === id);
check('notify-expiry: the centre keeps it, its icon and its button', !!h && h.Icon === Icon && h.actions.length === 1);
h.actions[0].run();
check('notify-expiry: its button still runs', ran === 1);
const id2 = notify({ app: 'x', title: 'y', onClose: (why) => reasons.push(why), sound: false });
dismissNotification(id2);
check('notify-expiry: a banner the person closes is closed', reasons[reasons.length - 1] === 'closed', reasons.join());
// the centre: a click on the notification itself runs its default action and it leaves the history
let opened = 0;
const id3 = notify({ app: 'lordos-web.whatsapp', title: 'Someone', body: 'hi', timeout: 1500, sound: false,
  defaultAction: { id: 'default', run: () => { opened++; } }, onClose: (why) => reasons.push(why) });
await wait(1700);
const h3 = notifyHistory.get().find((n) => n.id === id3);
check('notify-centre: the history keeps the default action', !!h3 && typeof h3.defaultAction?.run === 'function');
check('notify-centre: a click runs it', openNotification(h3) === true && opened === 1);
check('notify-centre: and it leaves the centre', !notifyHistory.get().some((n) => n.id === id3));
// still on screen: the banner goes too, with the action's id as the reason (never 'closed', which a Linux app hears)
const id4 = notify({ app: 'lordos-web.whatsapp', title: 'Again', sound: false, sticky: true,
  defaultAction: { id: 'default', run: () => { opened++; } }, onClose: (why) => reasons.push(why) });
openNotification(notifyHistory.get().find((n) => n.id === id4));
check('notify-centre: its banner goes as the action', !notifications.get().some((n) => n.id === id4) && reasons[reasons.length - 1] === 'default' && opened === 2, reasons.join());
// without a default action a click does nothing and the notification stays
const id5 = notify({ app: 'x', title: 'plain', sound: false });
check('notify-centre: no default action, nothing happens', openNotification(notifyHistory.get().find((n) => n.id === id5)) === false
  && notifyHistory.get().some((n) => n.id === id5));
// a button from the centre runs and leaves the history
const h1 = notifyHistory.get().find((n) => n.id === id);
check('notify-centre: a button from the centre', !!h1 && openNotification(h1, h1.actions[0]) === true && ran === 2 && !notifyHistory.get().some((n) => n.id === id));
// a program that sees the whole screen without asking (sdk/hardware.jsx castWhole): the notice's button ends that very
// share, and both the banner and the button go when it is over
const stopped = [];
lord.portal = { ...lord.portal, cast: () => {}, castStop: (n) => stopped.push(n) };
castEvent('portal-casts', [{ id: 31, who: 'desktop:x' }]);
__lordHw('portal-cast-whole', { id: 31, who: 'desktop:x' });
const whole = () => notifyHistory.get()[0];
const wid = whole()?.id;
check('without asking: a notice with Stop sharing', notifications.get().some((n) => n.id === wid) && whole().actions.length === 1, JSON.stringify(whole()?.title));
whole().actions[0].run();
check('without asking: the button ends that share', stopped.join() === '31', stopped.join());
castEvent('portal-casts', [{ id: 32, who: 'desktop:x' }]);
check('without asking: over, the button goes and the centre keeps it', !castRuns.get().some((r) => r.id === 31) && notifications.get().find((n) => n.id === wid)?.actions?.length === 0
  && notifyHistory.get().find((n) => n.id === wid)?.actions?.length === 0);
castEvent('portal-casts', [{ id: 33, who: 'desktop:x' }]);
__lordHw('portal-cast-whole', { id: 33, who: 'desktop:x' });
check('without asking: the same program again, one entry that says two', !notifyHistory.get().some((n) => n.id === wid) && !notifications.get().some((n) => n.id === wid)
  && whole().actions.length === 1 && whole().id !== wid && whole().title.endsWith('(2)'), whole().title);
castEvent('portal-casts', [{ id: 33, who: 'desktop:x' }, { id: 34, who: 'desktop:y' }]);
const first = whole().id;
__lordHw('portal-cast-whole', { id: 34, who: 'desktop:y' });
check('without asking: another program has its own', notifyHistory.get().some((n) => n.id === first) && whole().id !== first);
// others can't push them out, on screen or in the centre, and a share of an instant is on screen for 5 s
const second = whole().id;
for (let i = 0; i < 70; i++) notify({ app: 'x', title: `n${i}`, sound: false });
const on = () => notifications.get().map((n) => n.id);
check('without asking: seventy notifications later both are on screen, first', on().slice(0, 2).join() === `${second},${first}` && on().length === 4, on().join());
check('without asking: and in the centre, with their buttons', [first, second].every((k) => notifyHistory.get().find((n) => n.id === k)?.actions.length === 1) && notifyHistory.get().length === 50, notifyHistory.get().length);
castEvent('portal-casts', [{ id: 33, who: 'desktop:x' }]);
await wait(4000);
check('without asking: over in an instant, still said 4 s later', on().includes(second) && on().includes(first));
await wait(1500);
check('without asking: and gone after 5, the other goes on', !on().includes(second) && on().includes(first) && notifyHistory.get().some((n) => n.id === second));
// however many programs share, and however often: one banner for each, and a place for what isn't theirs
castEvent('portal-casts', [33, 34, 35, 36, 37, 38, 39].map((id) => ({ id, who: `desktop:p${id}` })));
for (const id of [35, 36, 37, 38]) __lordHw('portal-cast-whole', { id, who: `desktop:p${id}` });
__lordHw('portal-cast-whole', { id: 39, who: 'desktop:p38' });
const battery = notify({ app: 'settings', title: 'Battery', sound: false, sticky: true });
const held = notifications.get().filter((n) => n.hold);
check('without asking: with five programs sharing, a battery about to end is on screen', on().includes(battery) && on().length === held.length + 1, on().join());
check('without asking: one banner for each program', new Set(held.map((n) => n.hold)).size === held.length && held.length === 5, held.map((n) => n.hold).join());
__lordHw('portal-cast-whole', { id: 40, who: 'desktop:p40' });
check('without asking: and one more doesn\'t take it away', on().includes(battery));
process.exit(0);
