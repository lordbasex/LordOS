// driver.js — goes after the theme bundle in tests/app_scene_headless.sh mail_icloud_scene (GitHub #241): Mail over the
// made-up lord-maild of pre.js. Screenshots: the folder pane ("iCloud – Calendar", "iCloud – Contacts", no "Calendars &
// Contacts" row), Add Account for an iCloud address with Mail, Calendars and Contacts apart (Mail turned off), the
// calendars found with a checkbox each (one unchecked; the Reminders list "not supported"), the account's settings with a
// calendar found later marked new, and the Calendar view showing only what syncs. Lines start with "APP-SCENE"; no
// password is typed and nothing is sent.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const F = globalThis.__mailFake;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const textIds = (label) => { const out = []; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) out.push(id); } return out; };
  const textId = (label, last) => { const l = textIds(label); return l.length ? l[last ? l.length - 1 : 0] : null; };
  const kids = (id) => [...P.parent].filter(([, p]) => p === id).map(([c]) => c).filter((c) => box(c));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const click = (id) => { const b = box(id); const x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); };
  const tm = (k, v) => sdk.t(`mail.${k}`, v);
  const type = async (s) => { for (const ch of s) { globalThis.__lordKey(0, 1, ch, ch, ch, 0); globalThis.__lordKey(0, 0, ch, '', '', 0); await sleep(25); } };
  // the control before a label in its row (a toggle or a checkbox): the row's other child
  const controlOf = (label) => { const tid = textId(label, true); const row = tid ? P.parent.get(tid) : null; return row ? kids(row).find((c) => c !== tid) : null; };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(900);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  (async () => {
    await sleep(2500);
    sdk.wm.open('mail');
    await sleep(2500);
    const w = (sdk.windows.get() || []).find((x) => x.app === 'mail');
    if (w) { sdk.wm.resize(w.id, 1240, 820); sdk.wm.center(w.id); }
    await sleep(1500);
    const migrated = F.cfg().accounts.find((a) => a.id === 'ic');
    step('the old account name became the provider\'s (migration)', migrated && migrated.name === 'iCloud', migrated && migrated.name);
    step('the sidebar says iCloud – Calendar', !!textId(tm('svc.calendar', { name: 'iCloud' })));
    step('the sidebar says iCloud – Contacts', !!textId(tm('svc.contacts', { name: 'iCloud' })));
    step('no "Calendars & Contacts" row', ![...P.texts.values()].some((s) => /Calendars & Contacts/.test(s)));
    await shot('sidebar');

    // Add Account: an iCloud address, Mail off, Calendars and Contacts on
    sdk.wm.open('mail', { args: { setup: 'mail', nonce: Date.now() } });
    await sleep(1200);
    const email = textId(tm('setup.emailPh'));
    step('the add-account sheet', !!email);
    if (!email) { log('done'); return; }
    click(email);
    await sleep(300);
    await type('ana.new@icloud.com');
    await sleep(600);
    const next = textId(tm('setup.next'), true);
    if (next) click(next);
    await sleep(1200);
    step('the services: Mail, Calendars, Contacts', !!textId(tm('setup.servicesLead', { name: 'iCloud' })) && !!textId(tm('setup.syncMail')) && !!textId(tm('setup.syncCalendars')));
    const mailToggle = controlOf(tm('setup.syncMail'));
    if (mailToggle) click(mailToggle);
    await sleep(500);
    step('Mail turned off: no server settings switch', !textId(tm('setup.manual')));
    await shot('services');
    const add = textId(tm('setup.add'), true);
    if (add) click(add);
    await sleep(800);
    step('looking for calendars', !!textId(tm('cals.waiting')));
    await sleep(2500);
    const cfg1 = F.cfg();
    const made = cfg1.accounts.filter((a) => a.user === 'ana.new@icloud.com');   // (Mail's own "Mail" menu is the first "Mail" on screen)
    step('only a calendars-and-contacts account was made (no mail)', made.length === 1 && made[0].kind === 'dav' && made[0].name === 'iCloud', made.map((a) => a.kind).join(','));
    step('the calendars found, with Select All / None', !!textId('Birthdays') && !!textId(tm('cals.all')) && !!textId(tm('cals.none')));
    step('the Reminders list is not supported', !!textId(tm('cals.unsupported')));
    const bday = controlOf('Birthdays');
    if (bday) click(bday);
    await sleep(500);
    await shot('calendars-found');
    const done = textId(tm('cals.done'), true);
    if (done) click(done);
    await sleep(1000);
    const saved = F.cfg().accounts.find((a) => a.user === 'ana.new@icloud.com' && a.kind === 'dav');
    const on = saved?.calendars?.on || [];
    step('saved: three calendars checked, Birthdays and the Reminders list off', on.length === 3 && !on.includes('c'.repeat(16)) && !on.includes('e'.repeat(16)), on.join(','));

    // the account's settings: a calendar found later is new and off
    sdk.wm.open('mail', { args: { accounts: 'ic', nonce: Date.now() } });
    await sleep(1500);
    step('the services box', !!textId(tm('svc.title')));
    step('the new calendar is marked', !!textId(tm('cals.new')) && !!textId(tm('cals.newHint')));
    await shot('account-settings');
    const close = textId(tm('close'), true);
    if (close) click(close);
    await sleep(800);

    // the Calendar view: only what syncs
    // two iCloud accounts now: the sidebar tells them apart by address (sdk/mailnamemodel.js)
    const title = sdk.davAccountBase(sdk.accountNames(F.cfg().accounts).get('ic'));
    const row = textId(tm('svc.calendar', { name: title }));
    step('the first account\'s calendar row', !!row, title);
    if (row) click(P.parent.get(row) || row);
    await sleep(1800);
    // two iCloud accounts: each with its address ("iCloud (ana@icloud.com) – Calendar")
    step('Calendar shows "iCloud – Calendar"', !!textId(sdk.t('calendar.acctLabel', { name: 'iCloud (ana@icloud.com)' })));
    step('an unchosen calendar\'s event is not in Calendar', !!textId('Dentist') && !textId('Family dinner (not synced)'));
    await shot('calendar-view');
    log('done');
  })();
})();
