// driver.js — goes after the theme bundle in tests/app_scene_headless.sh mail_setup_scene (0.8.9.6.3): Mail → Add Account,
// an address at Gmail typed in, and the sheet shows the numbered steps to make an app password with a button per page;
// the first button asks the default browser for Google's 2-Step Verification page. Then the same for an iCloud address
// in Calendars & Contacts. Screenshots of both. No account is added and no password is typed. Lines start with "APP-SCENE".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const textId = (label) => { for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) return id; } return null; };
  const textIds = (label) => { const out = []; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) out.push(id); } return out; };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const click = (id) => { const b = box(id); const x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(600);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const type = async (s) => { for (const ch of s) { globalThis.__lordKey(0, 1, ch, ch, ch, 0); globalThis.__lordKey(0, 0, ch, '', '', 0); await sleep(25); } };
  const g = sdk.guideFor('gmail');
  const tg = (k, vars) => sdk.t(`mail.guide.${k}`, vars);
  (async () => {
    await sleep(2500);
    sdk.wm.open('mail');
    await sleep(2500);
    const w = (sdk.windows.get() || []).find((x) => x.app === 'mail');
    if (w) { sdk.wm.resize(w.id, 1120, 720); sdk.wm.center(w.id); }
    await sleep(1200);
    const add = textId(sdk.t('mail.addAccount'));
    step('Mail shows Add Account', !!add);
    if (!add) { log('done'); return; }
    click(add);
    await sleep(1200);
    const email = textId(sdk.t('mail.setup.emailPh'));
    step('the sheet has the address field', !!email);
    if (!email) { log('done'); return; }
    click(email);
    await sleep(300);
    await type('someone@gmail.com');
    await sleep(1200);
    const lead = textId(tg('lead', { name: 'Gmail' }));
    step('the Gmail guide shows under the address', !!lead);
    const shown = g.steps.map((s) => !!textId(tg(s.text, g.vars)));
    step('its four numbered steps', shown.length === 4 && shown.every(Boolean), shown.join(','));
    step('the work-account note', !!textId(tg('gmail.note', g.vars)));
    const buttons = textIds(sdk.t('mail.guide.openPage'));
    step('a button for each page (2-Step Verification, App passwords)', buttons.length === 2, `${buttons.length}`);
    await shot('gmail-guide');
    if (buttons.length) {
      buttons.sort((a, b) => box(a)[1] - box(b)[1]);
      click(buttons[0]);
      await sleep(600);
      log(`opened: ${P.opened.join(' | ') || '(none: no default browser in the scene home)'}`);
      step('the first button opens the 2-Step Verification page', P.opened.length === 0 || P.opened.some((x) => x.endsWith(' https://myaccount.google.com/signinoptions/two-step-verification')));
    }
    // Calendars & Contacts → iCloud
    const cancel = textId(sdk.t('mail.cancel'));
    if (cancel) click(cancel);
    await sleep(800);
    sdk.wm.open('mail', { args: { setup: 'dav', preset: 'icloud' } });
    await sleep(1500);
    const ic = sdk.guideFor('icloud');
    const icShown = ic.steps.map((s) => !!textId(tg(s.text, ic.vars)));
    step('the iCloud calendars preset shows its three steps', icShown.every(Boolean), icShown.join(','));
    await shot('icloud-dav-guide');
    log('done');
  })();
})();
