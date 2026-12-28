// driver.js — goes after the theme bundle in tests/app_scene_headless.sh mac_wifi_scene: Broadcom's Wi-Fi driver on a Mac
// that needs it (sdk/macwifi.jsx). The question comes by itself, once, with everything it has to say; Enter says no and
// is remembered; the Store has the card; a yes shows the work and its end; a failure says so; Remove asks and purges.
// Lines start with "APP-SCENE". Run it in ar and de too, and with every official theme.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const ids = (label) => { const out = []; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) out.push(id); } return out; };
  const shows = (s) => ids(s).length > 0;
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  // the lowest one: a sheet's button under the card's of the same name
  const click = (label) => { const l = ids(label); if (!l.length) { step(`click ${label}`, false); return; } const id = l.sort((p, q) => box(q)[1] - box(p)[1])[0], b = box(id); const x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(500);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const t = sdk.t;
  const vars = { model: 'MacBookPro8,2', chip: 'BCM4331', page: t('store.page.suggested') };
  (async () => {
    await sleep(7000);
    step('asks by itself', shows(t('shell.macwifi.title')));
    for (const k of ['what', 'offline', 'closed', 'flaws', 'free', 'remove']) step(`says: ${k}`, shows(t(`shell.macwifi.${k}`, vars)));
    await shot('question');
    globalThis.__lordEvent('keydown', 0, 28, 0, 0);           // Enter: the default is Not Now
    await sleep(800);
    if (shows(t('shell.macwifi.title'))) click(t('shell.macwifi.no'));
    await sleep(800);
    step('no is no', !shows(t('shell.macwifi.title')) && P.sent.length === 0);
    step('and is remembered', !!(sdk.settings.get().macWifi || {}).asked);
    sdk.wm.open('store', { args: { page: 'suggested' } });
    await sleep(3500);
    step('the Store has it', shows(t('shell.macwifi.card')));
    await shot('store-card');
    click(t('shell.macwifi.yes'));
    await sleep(800);
    step('the Store asks too', shows(t('shell.macwifi.title')) && P.sent.length === 0);
    click(t('shell.macwifi.yes'));
    await sleep(800);
    step('yes sends the action, with nothing but "install"', JSON.stringify(P.sent) === '[["mac-wifi-driver","install"]]', JSON.stringify(P.sent));
    step('the work is shown', shows(t('shell.macwifi.work')));
    await shot('working');
    P.mac.installed = true; P.mac.active = true;
    P.plan.answer('OK', 'macwifi.ready');
    await sleep(800);
    step('ready', shows(t('shell.macwifi.ready')));
    await shot('ready');
    click(t('network.close'));
    await sleep(500);
    step('the card says it is in use', shows(t('shell.macwifi.inUse')));
    click(t('shell.macwifi.removeYes'));
    await sleep(800);
    step('removing asks', shows(t('shell.macwifi.removeTitle')));
    await shot('remove');
    click(t('shell.macwifi.removeYes'));
    await sleep(500);
    step('and purges', JSON.stringify(P.sent[1]) === '["pkg-remove","broadcom-sta-dkms --purge"]', JSON.stringify(P.sent[1]));
    P.mac.installed = false; P.mac.active = false;
    P.plan.answer('OK', 'pkg.removed');
    await sleep(800);
    step('removed', shows(t('shell.macwifi.removed')));
    click(t('network.close'));
    await sleep(400);
    click(t('shell.macwifi.yes')); await sleep(600); click(t('shell.macwifi.yes')); await sleep(400);
    P.plan.answer('ERR', 'macwifi.buildFailed kernel=6.12.122+deb13-amd64');
    await sleep(800);
    step('a failure says so', shows(t('shell.macwifi.failed')));
    await shot('failed');
    log('done');
  })().catch((e) => { log(`error ${e} missing`); log('done'); });
})();
