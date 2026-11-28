// notify_expiry_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): a banner whose time is up
// (sdk/notify.js) goes with the reason 'expired', never 'closed', so a Linux or Flatpak app's notification stays in the
// centre with its buttons (sdk/hardware.jsx tells the app nothing then); the history keeps the icon it came with, for a
// centre whose app the registry doesn't list (a Flatpak app's). QA of 0.8.9.6.2. A click on a notification in the centre
// (openNotification) runs its default action, as a click on its banner does (QA of 0.8.9.6.2: WhatsApp's message in the
// centre did nothing). Prints "ok <name>" or "FAIL <name>".
import './sentinela_scene_stubs.js';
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
process.exit(0);
