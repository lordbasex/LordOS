// driver.js — goes after the theme bundle in tests/app_scene_headless.sh mail_window_scene (Mail roadmap stage 1): Mail's
// new window over the made-up lord-maild of pre.js. Screenshots: the inbox (Focused, date sections, a message open on the
// side), Other, My Day (from the View menu), the reading pane at the bottom, the Calendar view in the window, and the
// Settings window's Accounts section; an empty folder empties the reading pane (#450) and closing the main window closes
// Settings (#482). Lines start with "APP-SCENE"; nothing real is read or sent.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const textIds = (label) => { const out = []; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) out.push(id); } return out; };
  const textId = (label, last) => { const l = textIds(label); return l.length ? l[last ? l.length - 1 : 0] : null; };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const click = (id) => { const b = box(id); const x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); };
  const tm = (k, v) => sdk.t(`mail.${k}`, v);
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(900);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  // a menu of the menu bar, then one of its items (the menu bar shows the focused window's menus)
  const menu = async (top, item) => {
    const m = textId(top, true);
    if (!m) return false;
    const before = new Set(textIds(item));         // the same words elsewhere (the Dock's "Calendar"): the menu's are new
    click(m);
    await sleep(500);
    const it = textIds(item).find((id) => !before.has(id));
    if (it) click(it);
    await sleep(800);
    return !!it;
  };
  (async () => {
    await sleep(2500);
    sdk.wm.open('mail');
    await sleep(2500);
    const w = (sdk.windows.get() || []).find((x) => x.app === 'mail');
    if (w) { sdk.wm.resize(w.id, 1240, 740); sdk.wm.center(w.id); }
    await sleep(1500);
    step('the folder pane: All Accounts', !!textId(tm('allAccounts')));
    step('Focused / Other', !!textId(tm('tab.focused')) && !!textId(tm('tab.other')));
    step('the date sections', !!textId(tm('section.today')));
    const m = textId('Migration proposal');
    if (m) click(m);
    await sleep(1200);
    step('a message open on the side', [...P.texts.values()].some((s) => /sending the plan/.test(s)));
    await shot('inbox-focused');
    const other = textId(tm('tab.other'));
    if (other) click(other);
    await sleep(1200);
    step('Other: the newsletter', !!textId('Shop Weekly'));
    await shot('inbox-other');
    if (other) click(textId(tm('tab.focused')));
    await sleep(600);
    step('My Day from the View menu', await menu(tm('menu.view'), tm('myDay.title')));
    await sleep(800);
    step('My Day: an event', !!textId('Meeting with Nimbus'));
    await shot('my-day');
    step('the reading pane at the bottom', await menu(tm('menu.view'), tm('view.bottom')));
    await shot('reading-bottom');
    await menu(tm('menu.view'), tm('view.right'));
    step('the Calendar view', await menu(tm('menu.view'), tm('rail.calendar')));
    await shot('calendar-view');
    await menu(tm('menu.view'), tm('rail.mail'));
    // (GitHub #450) an empty folder: its list says so and the reading pane empties (it kept the message read before)
    const shown = (re) => { for (const [raw, s] of P.texts) if (re.test(s)) { const id = P.parent.get(raw); if (id && box(id)) return true; } return false; };
    const again = textId('Migration proposal');
    if (again) click(again);
    await sleep(1200);
    const read = shown(/sending the plan/);
    const junk = textId(tm('folder.junk'));
    if (junk) click(junk);
    await sleep(1200);
    step('an empty folder empties the reading pane (#450)', read && !!junk && !!textId(tm('noSelection')), `read before: ${read}`);
    await shot('empty-folder');
    sdk.wm.open('mail', { new: true, args: { settings: 'accounts' } });
    await sleep(2500);
    step('Settings → Accounts', !!textId(tm('settings.sendingName')));
    await shot('settings-accounts');
    // (GitHub #482) closing the main window closes the Settings window too
    if (w) sdk.wm.close(w.id, true);
    await sleep(1200);
    step('the Settings window goes with the main window (#482)', !(sdk.windows.get() || []).some((x) => x.app === 'mail'));
    log('done');
  })();
})();
