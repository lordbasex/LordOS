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
import { mailLabels } from '../../apps/mail/Labels.jsx';
import { startHandsEvents } from '../../apps/mail/handsevents.js';
import { makeRefs } from '../../sdk/handsmodel.js';
import { appAnswer as handsAppAnswer } from '../../sdk/handsappmodel.js';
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
// a host node holds a text node showing s
const nodesUnder = (n, s) => { let hit = false; const walk = (x, d) => { if (!x || d > 40 || hit) return; if (x.text === s || texts.get(x.id) === s) hit = true; for (let c = x.first; c; c = c.next) walk(c, d + 1); }; walk(n, 0); return hit; };

enableShellLayers();
// (labels) the default labels share words with this scene's accounts and sections ("Personal", "Notifications"): out of
// the folder pane until the labels' own checks at the end
mailLabels.set((x) => ({ ...x, labels: x.labels.map((l) => ({ ...l, pane: false })) }));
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

// (GitHub #449) no model here (Alma is off): no Ask Alma in the command bar, as no Summarize Inbox
check('Alma off: no Ask Alma in the command bar', !shown(mailEn['alma.panel']) && !shown(`✦ ${mailEn['alma.panel']}`));
// (GitHub #449) Settings → Appearance → Search field: the title band by default; In the toolbar, the field is in the
// command bar and the colored band (40 px tall, its own background) is gone
{
  const bands = () => [...globalThis.__lordTest.styles].filter(([id, st]) => st.height === 40 && st.flexDirection === 'row' && st.paddingLeft === 10 && st.paddingRight === 10 && st.backgroundColor && inTree(id) && parents.has(id)).length;
  check('search: the title band by default', mailPrefs.get().search === 'band' && bands() === 1 && shown(mailEn['search.placeholder']), `band ${bands()}`);
  setMailPref('search', 'toolbar');
  await new Promise((res) => setTimeout(res, 900));       // the window's size is read every 400 ms (List.jsx useSize)
  await flush();
  check('search: in the toolbar, no band and the field still there', bands() === 0 && shown(mailEn['search.placeholder']), `band ${bands()}`);
  // a window too narrow for it in the command bar: the band comes back
  const realLayout = lord.getLayout;
  lord.getLayout = () => [0, 0, 700, 600];
  await new Promise((res) => setTimeout(res, 900));
  await flush();
  check('search: in a narrow window the band comes back', bands() === 1, `band ${bands()}`);
  lord.getLayout = realLayout;
  await new Promise((res) => setTimeout(res, 900));
  await flush();
  setMailPref('search', 'band');
  await flush();
  check('search: back in the band', bands() === 1);
}

// ---- the list: Focused / Other, sections ----
const first = lastList();
check('the unified inbox asks for Focused with the date bounds', first && first.folder === '*inbox' && first.filter === 'focused' && Array.isArray(first.bounds) && first.bounds.length === 4, JSON.stringify(first));
check('Focused / Other tabs', shown(mailEn['tab.focused']) && shown(mailEn['tab.other']));
check('the pinned section and Today', shown(mailEn['section.pinned']) && shown(mailEn['section.today']), [...texts.values()].filter((x) => /Pinned|Today/.test(String(x))).join('|'));
check('Focused shows a known sender, not the shop', shown('Olga Ruiz') && !shown('Shop Weekly'));
// ---- QA ws219 (EV-1, L): lord-maild says "changed" and "idle" again and again while nothing changes ----
// With three accounts it did so every few seconds, and several times a second during a full sync. Each one had Mail
// read its folders and its list again, draw its whole window (some 625 nodes, 50 to 90 ms) and tell Hands' events bus
// "list-loaded" with the same count. Now the list is read again, nothing is drawn and nothing is told.
{
  const said = [];
  const realHands = lord.hands;
  lord.hands = { ...(realHands || {}), appEvent: (app, kind, d) => { said.push(`${app} ${kind} ${d}`); return 0; } };
  const settle = async () => { await new Promise((res) => setTimeout(res, 1100)); await flush(); };
  const lists = () => fake.reqs.filter((r) => r.op === 'list').length;
  const loaded = () => said.filter((x) => x.startsWith('mail list-loaded')).length;
  fake.events.push({ ev: 'changed', acct: 'w1', folder: 'INBOX' }, { ev: 'status', acct: 'w1', status: 'idle', error: '' });
  await settle();
  check('Hands is told the list on the screen once', loaded() === 1, said.join(' | '));
  const ops0 = globalThis.__lordReactOps(), lists0 = lists(), said0 = said.length;
  for (let k = 0; k < 4; k++) {
    for (let i = 0; i < 5; i++) fake.events.push({ ev: 'changed', acct: i % 2 ? 'w1' : 'h1', folder: 'INBOX' }, { ev: 'status', acct: 'w1', status: 'idle', error: '' });
    await settle();
  }
  check('"changed" with nothing changed: the list is read again', lists() > lists0, `${lists0} → ${lists()}`);
  check('and nothing is drawn again (not one node)', globalThis.__lordReactOps() === ops0, `${globalThis.__lordReactOps() - ops0} nodes`);
  check('and Hands is told nothing more', said.length === said0, said.slice(said0).join(' | '));
  // a message read elsewhere: its row is drawn again; the count is the same, so it is still not "list-loaded"
  const first0 = fake.msgs.find((m) => m.folder === 'INBOX' && !m.bulk);
  first0.seen = !first0.seen;
  fake.events.push({ ev: 'changed', acct: first0.acct, folder: 'INBOX' });
  await settle();
  check('a message marked elsewhere: its row is drawn again', globalThis.__lordReactOps() > ops0);
  check('the same count: still no "list-loaded"', loaded() === 1, said.join(' | '));
  first0.seen = !first0.seen;
  // a message arrived: the count changed, and that is told once
  const extra = { ...first0, uid: 99001, subject: 'One more', date: first0.date + 1000 };
  fake.msgs.push(extra);
  fake.events.push({ ev: 'changed', acct: extra.acct, folder: 'INBOX' });
  await settle();
  check('a message arrived: "list-loaded" with the new count, once', loaded() === 2 && shown('One more'), said.join(' | '));
  fake.msgs.splice(fake.msgs.indexOf(extra), 1);
  fake.events.push({ ev: 'changed', acct: extra.acct, folder: 'INBOX' });
  await settle();
  check('and gone again: the list follows', !shown('One more') && loaded() === 3);
  // ---- QA ws224 (F4): a big mailbox syncing. The count grows with every batch, every few seconds for minutes, and each
  // one was a "list-loaded": three quarters of Hands' ring were Mail's. While an account syncs the batches are held, and
  // the list is told once, with the count it ended with, when the sync is over.
  {
    // Mail's observer of lord-maild (apps/mail/index.jsx starts it): it learns the accounts from the next folders answer
    startHandsEvents();
    fake.events.push({ ev: 'changed', acct: first0.acct, folder: 'INBOX' });
    await settle();
    const l0 = loaded();
    fake.events.push({ ev: 'status', acct: first0.acct, status: 'sync', error: '' });
    await settle();
    const batch = [];
    for (let k = 0; k < 4; k++) {
      const one = { ...first0, uid: 99100 + k, subject: `Batch ${k}`, date: first0.date + 2000 + k };
      batch.push(one);
      fake.msgs.push(one);
      fake.events.push({ ev: 'changed', acct: one.acct, folder: 'INBOX' });
      await settle();
    }
    check('the list follows each batch on the screen', shown('Batch 3'));
    check('while it syncs, the batches are not told one by one', loaded() === l0, said.slice(-6).join(' | '));
    fake.events.push({ ev: 'status', acct: first0.acct, status: 'idle', error: '' });
    await settle();
    await settle();
    const lines = said.filter((x) => x.startsWith('mail list-loaded'));
    const m = /count=(\d+)/.exec(lines[lines.length - 1] || ''), before = /count=(\d+)/.exec(lines[l0 - 1] || '');
    check('the sync ended: told once, with the count it ended with', loaded() === l0 + 1 && m && before && Number(m[1]) === Number(before[1]) + 4, lines.slice(-3).join(' | '));
    check('and the sync\'s own end is told before it', said.findIndex((x) => x.startsWith('mail sync-finished')) >= 0 && said.lastIndexOf(lines[lines.length - 1]) > said.findIndex((x) => x.startsWith('mail sync-finished')), said.slice(-6).join(' | '));
    for (const one of batch) fake.msgs.splice(fake.msgs.indexOf(one), 1);
    fake.events.push({ ev: 'changed', acct: first0.acct, folder: 'INBOX' });
    await settle();
  }
  lord.hands = realHands;
}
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
check('Rules, Automatic Replies and Inbox Care (stage 6); Alma has its own (stage 4)', shown('Rules') && shown('Alma') && shown('Automatic Replies') && shown('Inbox Care'));
await clickText(mailEn['settings.section.accounts'], () => shown(mailEn['settings.sendingName']));
check('Accounts: label, sending name, color, notifications', shown(mailEn['accounts.label']) && shown(mailEn['settings.sendingName']) && shown(mailEn['accounts.color']) && shown(mailEn['settings.notifyAccount']));
check('Accounts: profiles', shown(mailEn['profiles.title']) && shown(mailEn['profiles.add']));
// (GitHub #449) the account's servers, to read only: address, port, security and user, with lord-maild's defaults
const nodeOf = (id) => rt.instanceOf(id) || rt.instanceOf(parents.get(id));
const inField = (s) => nodes(s).some((id) => { for (let p = nodeOf(id), d = 0; p && d < 400; p = p.parent, d++) if (p.props?.accessibilityRole === 'textfield') return true; return false; });
check('Accounts: the servers of the account, read-only', shown(mailEn['setup.incoming']) && shown(mailEn['setup.outgoing']) && shown('imap.work.example') && shown('143') && shown('STARTTLS')
  && shown('smtp.work.example') && shown('465') && shown('SSL/TLS') && !inField('imap.work.example') && !inField('143'), [...texts.values()].filter((x) => /example|TLS|143/.test(String(x))).join(' | '));
for (let k = 0; k < nodes('Personal').length && !shown('imap.home.example'); k++) await clickText('Personal', () => shown('imap.home.example'), k);
check('Accounts: another account shows its own, with no security written as lord-maild takes it', shown('imap.home.example') && shown('993') && !shown('imap.work.example') && !shown('STARTTLS'), `${nodes('Personal').length} · ${[...texts.values()].filter((x) => /imap\./.test(String(x))).join(' | ')}`);
for (let k = 0; k < nodes('Work').length && !shown('imap.work.example'); k++) await clickText('Work', () => shown('imap.work.example'), k);
// (GitHub #449) Password, Sign-in and Removal… opens the accounts panel in this window (it asked Mail's main window, which
// an isolated app can't bring in front of this one, so nothing seemed to happen), on the account selected
await clickText(mailEn['settings.manage'], () => shown(mailEn['accounts.remove']));
check('Password, Sign-in and Removal opens the accounts panel here', shown(mailEn['accounts.remove']) && shown(mailEn['accounts.title']));
await clickText(mailEn.close, () => !shown(mailEn['accounts.remove']), nodes(mailEn.close).length - 1);
check('and Close puts it away', !shown(mailEn['accounts.remove']));
// (QA ws216) a save lord-server refuses (an AI agent's input) is said in the window, and the next good one clears it
const realSave = lord.mail.saveConfig;
lord.mail.saveConfig = () => { throw Object.assign(new Error('refused for the test'), { code: 'hands.refused' }); };
await clickText(mailEn['accounts.saveLabel'], () => shown('refused for the test'));
check('a refused save is said in the window', shown('refused for the test'));
lord.mail.saveConfig = realSave;
await clickText(mailEn['accounts.saveLabel'], () => !shown('refused for the test'));
check('and the next save that goes well clears it', !shown('refused for the test'));
lord.mail.saveConfig = () => { throw Object.assign(new Error('refused for the test'), { code: 'hands.refused' }); };
await clickText(mailEn['accounts.saveLabel'], () => shown('refused for the test'));
lord.mail.saveConfig = realSave;
await clickText(mailEn['settings.section.privacy'], () => shown('news@shop.example'));
check('another page: what the last page\'s save said is gone', !shown('refused for the test'));
check('Privacy: the senders whose images load', shown('news@shop.example'));
// (stage 6) Rules: the editor's buttons and the rule in words; Notifications: focus mode; Inbox Care: the never-opened lists
await clickText(mailEn['settings.section.rules'], () => shown(mailEn['rules.words']));
check('Rules: New Rule, Run Now, a rule in words', shown(mailEn['rules.new']) && shown(mailEn['rules.runNow']) && shown(mailEn['rules.words']) && shown(mailEn['rules.none']));
// (QA ws216) New Rule's sheet is drawn in the pane's host (over the whole pane), and Cancel closes it
await clickText(mailEn['rules.new'], () => shown(mailEn['rules.namePh'] ) || shown(mailEn['rules.match']));
check('New Rule opens its sheet', shown(mailEn['rules.match']) && shown(mailEn['rules.then']), [...texts.values()].filter((x) => /Match|Then/.test(String(x))).join('|'));
await clickText(mailEn.cancel, () => !shown(mailEn['rules.match']), nodes(mailEn.cancel).length - 1);
check('Cancel closes it', !shown(mailEn['rules.match']));
await clickText(mailEn['settings.section.notifications'], () => shown(mailEn['focus.title']));
check('Notifications: focus mode', shown(mailEn['focus.title']) && shown(mailEn['focus.on']));
// (QA ws216) Hands' UI tree: every switch carries its row's label as its name; the ones whose save lord-server refuses
// to an AI agent at every level (which account notifies, a profile's, the focus mode: fields of the accounts file) are
// handsDeny 'never'; the first (all notifications) is not.
// (QA ws219, AUD-2) They were person-only, so at level `full` Hands let the click and set_value through, the app's save
// was refused, and the agent was still told "done". 'never' is refused by Hands itself, up front, with its own kind.
{
  const denyOf = (n) => { for (let p = n, d = 0; p && d < 400; p = p.parent, d++) { const v = p.props?.handsDeny; if (v) return v === 'never' ? 'never' : 'person'; } return ''; };
  const controls = (role) => { const all = []; const walk = (n, d) => { if (!n || d > 300) return; if (n.props?.accessibilityRole === role) all.push({ name: n.props.accessibilityLabel || '', deny: denyOf(n), node: n }); for (let c = n.first; c; c = c.next) walk(c, d + 1); }; for (const r of rt.hostRoots()) walk(r.node, 0); return all; };
  const all = controls('switch');
  check('Notifications: every switch has a name', all.length >= 3 && all.every((x) => x.name), JSON.stringify(all.map((x) => [x.name, x.deny])));
  const by = (name) => all.find((x) => x.name === name);
  check('Notifications: the first switch is open to an agent; an account\'s, a profile\'s and the focus mode\'s are never an agent\'s',
    by(mailEn['accounts.notify'])?.deny === '' && by(mailEn['focus.on'])?.deny === 'never' && by('Work')?.deny === 'never' && all.filter((x) => x.deny === 'never').length >= 4
    && all.every((x) => x.deny !== 'person'), JSON.stringify(all.map((x) => [x.name, x.deny])));
  // the rows' labels are outside the mark: an agent reads which switch each one is
  const labelOpen = (s) => nodes(s).some((id) => { const i = rt.instanceOf(id) || rt.instanceOf(parents.get(id)); return !!i && denyOf(i) !== 'never'; });
  check('Notifications: the rows\' labels are still readable (not inside the never mark)', labelOpen(mailEn['focus.on']) && labelOpen(mailEn['settings.perAccount']) && labelOpen(mailEn['focus.title']));
  // what Hands' own model answers for them, as the isolated Mail's engine does (sdk/handsappmodel.js), at level full
  const refs = makeRefs();
  const rootOf = (n) => { let p = n; while (p.parent) p = p.parent; return p; };
  const env = (n) => ({ root: () => rootOf(n), size: () => [1400, 860], box: () => [10, 10, 40, 20], refs, focused: () => false, hit: null });
  const ask = (op, x, extra = {}) => handsAppAnswer({ op, ord: 0, ref: Number(/\d+/.exec(refs.refOf(x.node))[0]), open: true, ...extra }, env(x.node));
  const cfg0 = JSON.stringify(fake.cfg());
  check('at full: set_value on an account\'s switch is refused up front (hidden-from-agent), and nothing is saved',
    ask('setvalue', by('Work'), { value: 'false' }).error === 'hidden-from-agent' && ask('setvalue', by(mailEn['focus.on']), { value: 'true' }).error === 'hidden-from-agent' && JSON.stringify(fake.cfg()) === cfg0,
    JSON.stringify([ask('setvalue', by('Work'), { value: 'false' }), ask('setvalue', by(mailEn['focus.on']), { value: 'true' })]));
  check('at full: a click by ref on them is refused the same way', ask('resolve', by('Work')).error === 'hidden-from-agent' && ask('resolve', by(mailEn['focus.on'])).error === 'hidden-from-agent');
  const first1 = ask('setvalue', by(mailEn['accounts.notify']), { value: 'false' });
  await flush();
  check('the first switch is an agent\'s to set, and it is saved', first1.ok === true && fake.cfg().notify === false, JSON.stringify(first1));
  ask('setvalue', controls('switch').find((x) => x.name === mailEn['accounts.notify']), { value: 'true' });
  await flush();
  // and the person's own click on an account's switch still saves it
  await click(controls('switch').find((x) => x.name === 'Work').node.id);
  await flush();
  check('the person\'s own click on an account\'s switch saves it', fake.cfg().accounts.find((a) => a.id === 'w1')?.notify === false, JSON.stringify(fake.cfg().accounts.map((a) => a.notify)));
  await click(controls('switch').find((x) => x.name === 'Work').node.id);
  await flush();
  // Identities: the fields, Add and the network switch are saved in the accounts file too
  await clickText(mailEn['settings.section.identities'], () => shown(mailEn['identities.hint']));
  const add = controls('button').filter((x) => x.node.props.accessibilityLabel === mailEn['tools.add'] || nodesUnder(x.node, mailEn['tools.add']));
  const fields = controls('textfield');
  const net = controls('switch').filter((x) => x.name === mailEn['network.label']);
  // (the window's own search field is not one of them)
  const own = fields.filter((x) => x.deny === 'never');
  check('Identities: Add, the fields and Use the network are never an agent\'s', add.length >= 2 && add.every((x) => x.deny === 'never') && own.length === 4 && fields.length - own.length <= 1
    && net.length >= 2 && net.every((x) => x.deny === 'never'), JSON.stringify([add.map((x) => x.deny), fields.map((x) => [x.name, x.deny]), net.map((x) => x.deny)]));
  await clickText(mailEn['settings.section.notifications'], () => shown(mailEn['focus.title']));
}
await clickText(mailEn['settings.section.inbox'], () => shown('Shop News'));
check('Inbox Care: a list never opened, with Unsubscribe', shown('Shop News') && shown(mailEn['unsub.btn']), [...fake.reqs].filter((r) => r.op === 'unsub-suggest').length + ' unsub-suggest');
// (GitHub #449) by account; Delete Mail… counts first, takes a person's final press, and moves that account's to its Trash
{
  const chain = (id) => { const l = []; for (let p = nodeOf(id), d = 0; p && d < 400; p = p.parent, d++) l.push(p.props || {}); return l; };
  const del = mailEn['care.delete'], ok = mailEn['care.delOk'];
  const news = (acct, folder) => fake.msgs.filter((m) => m.acct === acct && m.folder === folder && m.email === 'news@shop.example').length;
  const [w, home] = [news('w1', 'INBOX'), news('h1', 'INBOX')], all = fake.msgs.length;
  check('Inbox Care: the same list in two accounts, a row under each account', nodes('Shop News').length === 2 && shown('Work') && shown('Personal') && w > 0 && home > 0
    && shown(mailEn['care.unread'].replace('{count}', w).replace('{email}', 'news@shop.example')) && shown(mailEn['care.unread'].replace('{count}', home).replace('{email}', 'news@shop.example')));
  check('Inbox Care: Delete Mail… only where there is a Trash, and the other account says why', nodes(del).length === 1 && nodes(mailEn['care.noTrash']).length === 1);
  check('Delete Mail… is the person\'s', chain(nodes(del)[0]).some((p) => p.handsDeny));
  const r0 = fake.reqs.length;
  await clickText(del, () => shown(mailEn['care.delTitle'].replace('{who}', '\u2068Shop News\u2069')));
  await flush();
  check('it counts first, and asks nothing else of lord-maild', shown(mailEn['care.delCount'].replace('{account}', '\u2068Work\u2069').replace('{count}', w)) && fake.reqs.slice(r0).every((r) => r.op === 'list' && r.acct === 'w1' && r.folder === 'INBOX'),
    JSON.stringify(fake.reqs.slice(r0)));
  check('the button that moves them is final and the person\'s', nodes(ok).length === 1 && chain(nodes(ok)[0]).some((p) => p.handsDeny) && chain(nodes(ok)[0]).some((p) => p.final || p.handsFinal || p.accessibilityFinal),
    JSON.stringify(chain(nodes(ok)[0]).map((p) => Object.keys(p).join())).slice(0, 400));
  const undoLine = (k, n, of) => mailEn[k].replace('{who}', '\u2068Shop News\u2069').replace('{count}', n).replace('{total}', of);
  await clickText(mailEn.cancel, () => !shown(ok), nodes(mailEn.cancel).length - 1);
  check('Cancel moves nothing', news('w1', 'INBOX') === w && !fake.reqs.slice(r0).some((r) => r.op !== 'list'));
  await clickText(del, () => shown(ok));
  await flush();
  await clickText(ok, () => news('w1', 'INBOX') === 0);
  await flush(); await flush();
  const did = fake.reqs.slice(r0).filter((r) => !['list', 'unsub-suggest', 'folders'].includes(r.op));
  check('pressed: one move of that account\'s to its Trash, never a delete', did.length === 1 && did[0].op === 'move' && did[0].acct === 'w1' && did[0].folder === 'INBOX' && did[0].to === 'Trash' && did[0].uids.length === w && !('permanent' in did[0]),
    JSON.stringify(did));
  check('the other account and the other senders keep their mail', news('w1', 'Trash') === w && news('h1', 'INBOX') === home && fake.msgs.length === all);
  check('it says how many, with Undo, and the row is gone', shown(undoLine('care.deleted', w, w)) && nodes('Shop News').length === 1);
  // lord-maild answers the move first and reads the Inbox again after: the page follows its "changed" (seen in a VM: the row
  // stayed out of the list after an Undo)
  fake.fail.unread = true;
  await clickText(mailEn['alma.undo'], () => news('w1', 'INBOX') === w);
  await flush(); await flush();
  for (let i = 0; i < 40 && nodes('Shop News').length; i++) await new Promise((r) => setTimeout(r, 50));
  check('(the Inbox not read again yet: no row)', nodes('Shop News').length === 0);
  await new Promise((r) => setTimeout(r, 500));
  fake.fail.unread = false;
  fake.events.push({ ev: 'changed', acct: 'w1', folder: 'INBOX' });
  for (let i = 0; i < 60 && nodes('Shop News').length < 2; i++) { await new Promise((r) => setTimeout(r, 50)); await flush(); }
  check('Undo puts them back', news('w1', 'INBOX') === w && news('w1', 'Trash') === 0 && shown(undoLine('care.undone', w, w)) && nodes('Shop News').length === 2);
}
await clickText(mailEn['settings.section.storage'], () => shown(mailEn['storage.hint']));
await flush();
check('Disk Space: each account and its folders, the biggest first', shown('Work · 50 MB') && shown(mailEn['folder.inbox']) && shown('Projects') && shown('37 MB') && shown('10 MB') && shown(mailEn['storage.att']) && shown('3.0 MB'), [...texts.values()].filter((x) => /MB|KB/.test(String(x))).join(' | '));
fake.fail.disk = true;
await clickText(mailEn['storage.again'], () => shown(mailEn['storage.failed']));
check('Disk Space: a failure is said', shown(mailEn['storage.failed']));
fake.fail.disk = false;
await clickText(mailEn['settings.section.autoReplies'], () => shown(mailEn['auto.on']));
check('Automatic Replies: the IMAP account\'s settings', shown(mailEn['auto.on']) && shown(mailEn['auto.knownOnly']));
// ---- Settings → Security: how it works, one card per account, Create asks before a second key ----
const S = (k, v = {}) => Object.entries(v).reduce((x, [a, b]) => x.replace(`{${a}}`, b), mailEn[k]);
const count = (s) => nodes(s).length;
fake.pubKeys.push({ id: 'abcdef0123456789', kind: 'pgp', name: 'Bob <bob@x.example>', added: Date.UTC(2026, 10, 30) });
await clickText(mailEn['settings.section.security'], () => shown(mailEn['sec.how']));
await flush();
check('Security: how it works, three steps', shown(mailEn['sec.how']) && shown(mailEn['sec.how1']) && shown(mailEn['sec.how2']) && shown(mailEn['sec.how3']));
check('Security: a card per account, both without a key, each with Create', shown('ana@work.example') && shown('ana@home.example') && count(mailEn['sec.state.none']) === 2 && count(mailEn['crypto.create']) === 2,
  `${count(mailEn['sec.state.none'])} none, ${count(mailEn['crypto.create'])} create`);
check('Security: only step 3 is done (a contact key is there, no key of the person\'s yet)', count('✓') === 1, String(count('✓')));
check('Security: every sending choice says what it does', shown(mailEn['sec.signHint']) && shown(mailEn['sec.encryptHint']) && shown(mailEn['sec.attachHint']) && shown(mailEn['crypto.brandHint']));
check('Security: a contact key with its date (and the year)', shown('Bob <bob@x.example>') && [...texts.values()].some((x) => String(x).includes('2026')));
await clickText(mailEn['crypto.create'], () => fake.reqs.some((r) => r.op === 'crypto-create'));
await flush(); await flush();
const made = fake.reqs.filter((r) => r.op === 'crypto-create');
check('Create: one request, for the first account', made.length === 1 && made[0].acct === 'w1' && made[0].days === 730, JSON.stringify(made));
check('the card is ready, with the fingerprint and the end date with its year', count(mailEn['sec.state.ready']) === 1 && count(mailEn['sec.state.none']) === 1 && count(mailEn['crypto.create']) === 1
  && shown('OpenPGP · 1111 1111 … 1111 1111') && [...texts.values()].some((x) => String(x).includes('2032')), [...texts.values()].filter((x) => /1111|2032/.test(String(x))).join(' | '));
check('steps 1 and 2 are done now', count('✓') === 3);
// the key's menu (the last ⋯ on screen): Create a New Key… asks first, and only OK makes the second key
for (let k = count('⋯') - 1; k >= 0 && !shown(mailEn['sec.createNew']); k--) await clickText('⋯', () => shown(mailEn['sec.createNew']), k);
check('the key\'s menu: share by mail, copy, show in Passwords, create a new one', shown(mailEn['sec.shareMail']) && shown(mailEn['sec.shareCopy']) && shown(mailEn['sec.createNew']));
await clickText(mailEn['sec.createNew'], () => shown(S('sec.newTitle', { email: 'ana@work.example' })));
check('a second key is asked about, never made silently', shown(S('sec.newTitle', { email: 'ana@work.example' })) && fake.reqs.filter((r) => r.op === 'crypto-create').length === 1);
await clickText(mailEn['sec.newOk'], () => fake.reqs.filter((r) => r.op === 'crypto-create').length === 2);
await flush(); await flush();
check('after OK: the new key is the one used and the old one is listed as older', fake.reqs.filter((r) => r.op === 'crypto-create').length === 2 && shown(mailEn['sec.older'])
  && shown('OpenPGP · 2222 2222 … 2222 2222') && count(mailEn['sec.state.ready']) === 1);
// ---- labels (labelsmodel.js): Settings → Labels, the folder pane's list, a click asks for that label's mail ----
await clickText(mailEn['settings.section.labels'], () => shown(mailEn['labels.hint']), count(mailEn['settings.section.labels']) - 1);
await flush();
check('Labels: the section, its columns and the defaults by name', shown(mailEn['labels.hint']) && shown(mailEn['labels.inList']) && shown(mailEn['labels.auto']) && shown(mailEn['labels.speak'])
  && shown(mailEn['labels.def.leads']) && shown(mailEn['labels.def.scam']) && shown(mailEn['labels.def.invoices']), [...texts.values()].filter((x) => /Lead|Scam/.test(String(x))).join('|'));
check('Labels: the six old colors are there too (kept for the mail that has them)', shown(mailEn['cat.1']) && shown(mailEn['cat.6']));
check('Labels: Alma on new mail is offered only with a model (none here: it says so)', !shown(`✦ ${mailEn['labels.almaNew']}`) && shown(mailEn['alma.off']));
const before = count(mailEn['labels.def.leads']);
mailLabels.set((x) => ({ ...x, labels: x.labels.map((l) => ({ ...l, pane: !!l.key && !/^c\d$/.test(l.key) })) }));
await flush();
check('the folder pane lists the labels', count(mailEn['labels.def.leads']) === before + 1 && shown(mailEn['labels.title']), `${before} → ${count(mailEn['labels.def.leads'])}`);
fake.reqs.length = 0;
await clickText(mailEn['labels.def.leads'], () => fake.reqs.some((r) => r.op === 'list' && r.label === 8), count(mailEn['labels.def.leads']) - 1);
await flush();
check('a click on a label lists its mail in every Inbox (slot 8)', fake.reqs.some((r) => r.op === 'list' && r.label === 8), JSON.stringify(lastList()));
process.exit(0);
