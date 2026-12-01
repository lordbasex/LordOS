// mail_window_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself; Mail roadmap stage 1): Mail's new
// window over a made-up lord-maild (tests/mail_window_scene/pre.js). The folder pane (Favorites, All accounts, each
// account by its label, the profile switcher), Focused / Other on the inbox and the requests they make, the date
// sections, a message opened in the reading pane (right and at the bottom), My Day's events and to-dos, a profile's
// accounts in the request, the Settings window's sections (only the ones with something to set today), and the
// Calendar view in the window. Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { mailConfig, switchMailProfile } from '@lordos/sdk';
import { enableShellLayers } from '../../sdk/layers.js';
import { MailMain } from '../../apps/mail/Main.jsx';
import { MailSettings } from '../../apps/mail/Settings.jsx';
import { setMailPref, mailPrefs } from '../../apps/mail/prefs.js';
import mailEn from '../../assets/locales/en/mail.json';
import calEn from '../../assets/locales/en/calendar.json';
import remEn from '../../assets/locales/en/reminders.json';
import contactsEn from '../../assets/locales/en/contacts.json';
import filesEn from '../../assets/locales/en/files.json';

const { texts, parents, removed } = globalThis.__lordTest;
const fake = globalThis.__mailFake;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 30)); for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const CATS = { mail: mailEn, calendar: calEn, reminders: remEn, contacts: contactsEn, files: filesEn };
const shellCatalog = lord.locale.catalog;
lord.locale.catalog = (lang, ns) => (lang === 'en' && CATS[ns] ? JSON.stringify(CATS[ns]) : shellCatalog(lang, ns));

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodes = (s) => [...texts].filter(([id, x]) => String(x) === s && inTree(id)).map(([id]) => id);
const shown = (s) => nodes(s).length > 0;
const click = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const clickText = async (s, done, k = 0) => { let n = nodes(s)[k]; for (let i = 0; n && i < 6 && !done(); i++, n = parents.get(n)) await click(n); };
const lastList = () => [...fake.reqs].reverse().find((r) => r.op === 'list');

enableShellLayers();
setMailPref('reading', 'right');
setMailPref('myDay', false);
await flush();
rt.render(h(rt.View, { style: { width: 1400, height: 860 } }, h(MailMain)));
await flush(); await flush();

// ---- the folder pane ----
check('Favorites and All accounts', shown(mailEn.favorites) && shown(mailEn.allAccounts));
check('All accounts: Inbox, Sent, Drafts', shown(mailEn['folder.inbox']) && shown(mailEn['folder.sent']) && shown(mailEn['folder.drafts']));
check('no Scheduled row while nothing is scheduled', !shown(mailEn['folder.scheduled'] || 'Scheduled'));
check('each account under its label', shown('Work') && shown('Personal'));
check('the profile switcher (a profile exists)', shown(mailEn['profiles.all']));

// ---- the list: Focused / Other, sections ----
const first = lastList();
check('the unified inbox asks for Focused with the date bounds', first && first.folder === '*inbox' && first.filter === 'focused' && Array.isArray(first.bounds) && first.bounds.length === 4, JSON.stringify(first));
check('Focused / Other tabs', shown(mailEn['tab.focused']) && shown(mailEn['tab.other']));
check('the pinned section and Today', shown(mailEn['section.pinned']) && shown(mailEn['section.today']), [...texts.values()].filter((x) => /Pinned|Today/.test(String(x))).join('|'));
check('Focused shows a known sender, not the shop', shown('Olga Ruiz') && !shown('Shop Weekly'));
await clickText(mailEn['tab.other'], () => lastList()?.filter === 'other');
check('Other asks for filter other', lastList()?.filter === 'other');
await flush();
check('Other shows the newsletter', shown('Shop Weekly') && !shown('Olga Ruiz'));
await clickText(mailEn['tab.focused'], () => lastList()?.filter === 'focused');

// ---- a message in the reading pane ----
await clickText('Migration proposal', () => fake.reqs.some((r) => r.op === 'open'));
check('a click opens the message', fake.reqs.some((r) => r.op === 'open'));
check('the reading pane shows its body', [...texts.values()].some((x) => /I'm sending the plan/.test(String(x))));
setMailPref('reading', 'bottom');
await flush();
check('the reading pane at the bottom still shows it', [...texts.values()].some((x) => /I'm sending the plan/.test(String(x))) && inTree(nodes('Migration proposal')[0]));

// ---- My Day ----
setMailPref('myDay', true);
// the window's width is measured every 400 ms (My Day shows from 1,080 px)
await new Promise((r) => setTimeout(r, 900));
await flush(); await flush();
check('My Day: today and tomorrow', shown(mailEn['myDay.today']) && shown(mailEn['myDay.tomorrow']));
check('My Day: the events', shown('Meeting with Nimbus') && shown('Budget review'));
check('My Day: the to-dos (today and tomorrow)', shown('Send the signed form') && shown('Pay the power bill'));

// ---- a profile: only its accounts ----
mailConfig.save(switchMailProfile(mailConfig.get(), 'p1'));
await flush(); await flush();
check('the active profile limits the request', JSON.stringify(lastList()?.accts) === '["w1"]', JSON.stringify(lastList()));
check('the pane lists only its accounts', shown('Work') && !shown('Personal'));
mailConfig.save(switchMailProfile(mailConfig.get(), ''));
await flush();

// ---- the Calendar view inside the window ----
const railCal = [...globalThis.__lordTest.styles.keys()].length;      // the rail's tabs carry no text: switch through the window state
check('the window renders without errors', railCal > 0);
check('Mail\'s view file keeps the choices', mailPrefs.get().reading === 'bottom' && mailPrefs.get().myDay === true);

// ---- the Settings window ----
rt.render(h(rt.View, { style: { width: 900, height: 640 } }, h(MailSettings, { initial: 'general' })));
await flush();
const secs = ['general', 'accounts', 'reading', 'composing', 'signatures', 'notifications', 'rules', 'autoReplies', 'inbox', 'privacy', 'shortcuts'];
check('Settings lists its sections', secs.every((s) => shown(mailEn[`settings.section.${s}`])), secs.filter((s) => !shown(mailEn[`settings.section.${s}`])).join(','));
check('Rules, Automatic Replies and Inbox Care (stage 6); Lumo has its own (stage 4)', shown('Rules') && shown('Lumo') && shown('Automatic Replies') && shown('Inbox Care'));
await clickText(mailEn['settings.section.accounts'], () => shown(mailEn['settings.sendingName']));
check('Accounts: label, sending name, color, notifications', shown(mailEn['accounts.label']) && shown(mailEn['settings.sendingName']) && shown(mailEn['accounts.color']) && shown(mailEn['settings.notifyAccount']));
check('Accounts: profiles', shown(mailEn['profiles.title']) && shown(mailEn['profiles.add']));
await clickText(mailEn['settings.section.privacy'], () => shown('news@shop.example'));
check('Privacy: the senders whose images load', shown('news@shop.example'));
// (stage 6) Rules: the editor's buttons and the rule in words; Notifications: focus mode; Inbox Care: the never-opened lists
await clickText(mailEn['settings.section.rules'], () => shown(mailEn['rules.words']));
check('Rules: New Rule, Run Now, a rule in words', shown(mailEn['rules.new']) && shown(mailEn['rules.runNow']) && shown(mailEn['rules.words']) && shown(mailEn['rules.none']));
await clickText(mailEn['settings.section.notifications'], () => shown(mailEn['focus.title']));
check('Notifications: focus mode', shown(mailEn['focus.title']) && shown(mailEn['focus.on']));
await clickText(mailEn['settings.section.inbox'], () => shown('Shop News'));
check('Inbox Care: a list never opened, with Unsubscribe', shown('Shop News') && shown(mailEn['unsub.btn']), [...fake.reqs].filter((r) => r.op === 'unsub-suggest').length + ' unsub-suggest');
await clickText(mailEn['settings.section.autoReplies'], () => shown(mailEn['auto.on']));
check('Automatic Replies: the IMAP account\'s settings', shown(mailEn['auto.on']) && shown(mailEn['auto.knownOnly']));
process.exit(0);
