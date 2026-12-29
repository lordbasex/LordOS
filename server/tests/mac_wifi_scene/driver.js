// driver.js — goes after the theme bundle in tests/app_scene_headless.sh mac_wifi_scene: Broadcom's Wi-Fi driver on a Mac
// that needs it (sdk/macwifi.jsx). The question comes by itself, once, with everything it has to say; Enter says no and
// is remembered; the Store has the card; a yes shows the work and its end; a failure says so; Remove asks and purges; the
// card says what is so for the kernel in use. No text on screen is a key of the catalogs, every step is closed to an AI
// agent, and the real lord.admin refuses the action when no key or click of this computer's is being dispatched.
// With build/lord-server-test's hooks (SCENE_SERVER, SCENE_ARGS=--test-hooks) the last step presses the real button: a remote
// viewer's press is refused by the real lord.admin, so is this computer's own while a viewer is connected, and otherwise it goes on. Lines start with "APP-SCENE". Run it in ar and de too, and with every official theme.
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
  // a key of the catalogs on screen: a text that isn't there shows its own name
  const rawKeys = () => { const out = []; for (const [raw, s] of P.texts) { const id = P.parent.get(raw); if (/^(shell|store|errors?|network|macwifi|drivers)(\.[\w-]+)+$/.test(s) && id && box(id)) out.push(s); } return [...new Set(out)]; };
  // the nearest word for an agent over a text: handsDeny 'never' of its own, or of what holds it
  const denied = (label) => ids(label).map((id) => { for (let i = id; i; i = P.parent.get(i)) if (P.deny.has(i)) return P.deny.get(i); return ''; });
  const closed = (what, label) => { const d = denied(label); step(`an AI agent never: ${what}`, d.length > 0 && d.some((x) => x === 'never'), d.join(' ')); };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(500);
    const raw = rawKeys();
    step(`${name}: every text has its words`, raw.length === 0, raw.join(' '));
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
    closed('the question', t('shell.macwifi.title'));
    let refused = '';
    try { P.real.request('mac-wifi-driver', 'install'); } catch (e) { refused = String(e.code || e.message || e); }
    step('refused without a key or a click of this computer', /macwifi\.notHere/.test(refused), refused);
    await shot('question');
    globalThis.__lordKey(28, 1, 'Enter', '', '', 0); globalThis.__lordKey(28, 0, 'Enter', '', '', 0);   // the default is Not Now
    await sleep(800);
    step('Enter is no', !shows(t('shell.macwifi.title')) && P.sent.length === 0);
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
    closed('the work', t('shell.macwifi.work'));
    await shot('working');
    P.mac.installed = true; P.mac.active = true; P.mac.built = true; P.dkms.built = [P.dkms.running];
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
    closed('removing', t('shell.macwifi.removeTitle'));
    await shot('remove');
    click(t('shell.macwifi.removeYes'));
    await sleep(500);
    step('and purges', JSON.stringify(P.sent[1]) === '["pkg-remove","broadcom-sta-dkms --purge"]', JSON.stringify(P.sent[1]));
    P.mac.installed = false; P.mac.active = false; P.mac.built = false; P.dkms.built = [];
    P.plan.answer('OK', 'pkg.removed');
    await sleep(800);
    step('removed', shows(t('shell.macwifi.removed')) && shows(t('shell.macwifi.removedDetail')));
    await shot('removed');
    click(t('network.close'));
    await sleep(400);
    click(t('shell.macwifi.yes')); await sleep(600); click(t('shell.macwifi.yes')); await sleep(400);
    P.plan.answer('ERR', 'macwifi.diskFull reason=macwifi.undoneKept%20count%3D2');
    await sleep(800);
    step('a failure says so', shows(t('shell.macwifi.failed')));
    const why = t('errors.macwifi.diskFull', { reason: t('errors.macwifi.undoneKept', { count: '2' }) });
    step('and why, and what was undone', shows(why), why);
    await shot('failed');
    click(t('network.close'));
    // the card, with the driver installed and this kernel without it
    const NOW = '7.3.8', OLD = '6.12.122';
    const state = async (what, d, m, key, button) => {
      Object.assign(P.dkms, d); Object.assign(P.mac, { installed: true, unfinished: false, active: false, built: false, ...m });
      globalThis.__lordAdmin(0, 'EVENT', 'pkg changed');
      await sleep(500);
      step(what, shows(t(key, { kernel: NOW, old: OLD, model: 'MacBookPro8,2', chip: 'BCM4331' })) && shows(t('shell.macwifi.rebuild')) === button && !shows(t('shell.macwifi.restart')) === (key !== 'shell.macwifi.restart'));
      await shot(what);
    };
    await state('left out of this kernel', { built: [P.OLD], why: { [P.NOW]: 'build' } }, {}, 'shell.drivers.now', false);
    await state('cut short', { built: [P.OLD], why: { [P.NOW]: 'again' } }, {}, 'shell.macwifi.notBuiltBut', true);
    await state('built, not used yet', { built: [P.OLD, P.NOW], why: {} }, { built: true }, 'shell.macwifi.restart', false);
    await state('installed and not built', { built: [], why: {} }, {}, 'shell.macwifi.notBuilt', true);
    closed('building it again', t('shell.macwifi.rebuild'));
    click(t('shell.macwifi.rebuild'));
    await sleep(500);
    step('it is built again with the word that installs nothing', JSON.stringify(P.sent[P.sent.length - 1]) === '["mac-wifi-driver","build"]' && P.sent.length === 4, JSON.stringify(P.sent));
    P.plan.answer('OK', 'macwifi.restart');
    await sleep(500);
    click(t('network.close'));
    // something would have to be installed and the desktop didn't know: root says so, and the question comes
    await state('installed and not built, once more', { built: [], why: {} }, {}, 'shell.macwifi.notBuilt', true);
    click(t('shell.macwifi.rebuild'));
    await sleep(400);
    P.plan.answer('ERR', 'macwifi.askFirst');
    await sleep(800);
    step('root would have to install something: it is asked, not failed', shows(t('shell.macwifi.prepareTitle')) && shows(t('shell.macwifi.finishWhat')) && !shows(t('shell.macwifi.failed')) && P.sent.length === 5);
    closed('the question that root asked for', t('shell.macwifi.prepareTitle'));
    await shot('ask-first');
    // it knows by now what is missing: only the headers
    P.mac.headers = false; globalThis.__lordAdmin(0, 'EVENT', 'pkg changed');
    await sleep(500);
    step('and it says which package, when that is known', shows(t('shell.macwifi.prepareWhat', { kernel: NOW })) && !shows(t('shell.macwifi.finishWhat')));
    P.mac.headers = true; globalThis.__lordAdmin(0, 'EVENT', 'pkg changed');
    await sleep(500);
    click(t('shell.macwifi.rebuild'));
    await sleep(400);
    step('and its yes is the word that installs', JSON.stringify(P.sent[5]) === '["mac-wifi-driver","install"]' && P.sent.length === 6, JSON.stringify(P.sent));
    P.plan.answer('OK', 'macwifi.restart');
    await sleep(500);
    click(t('network.close'));
    const before = P.sent.length;
    await state("installed, and what builds it isn't there", { built: [], why: {} }, { headers: false }, 'shell.macwifi.notBuilt', true);
    click(t('shell.macwifi.rebuild'));
    await sleep(600);
    step('installing a package for it asks first', shows(t('shell.macwifi.prepareTitle')) && shows(t('shell.macwifi.prepareWhat', { kernel: NOW })) && shows(t('shell.macwifi.offline')) && P.sent.length === before);
    closed('that question', t('shell.macwifi.prepareTitle'));
    await shot('prepare');
    globalThis.__lordKey(28, 1, 'Enter', '', '', 0); globalThis.__lordKey(28, 0, 'Enter', '', '', 0);   // the default is Not Now
    await sleep(600);
    step('and Enter is no', !shows(t('shell.macwifi.prepareTitle')) && P.sent.length === before);
    click(t('shell.macwifi.rebuild')); await sleep(600); click(t('shell.macwifi.rebuild')); await sleep(400);
    step('a yes sends it', P.sent.length === before + 1 && P.sent[before][1] === 'install', JSON.stringify(P.sent));
    P.plan.answer('OK', 'macwifi.restart');
    await sleep(500);
    click(t('network.close'));
    for (const store of [true, false]) {
      const had = P.sent.length;
      await state(`its installation was cut short, ${store ? 'with' : 'without'} its packages here`, { built: [], why: {} }, { headers: true, unfinished: true, store }, 'shell.macwifi.notBuilt', true);
      click(t('shell.macwifi.rebuild'));
      await sleep(600);
      step('finishing it asks first, and says what is installed and from where', shows(t('shell.macwifi.prepareTitle')) && shows(t('shell.macwifi.finishWhat')) && shows(t(`shell.macwifi.${store ? 'offline' : 'finishOnline'}`)) && P.sent.length === had);
      closed('that question too', t('shell.macwifi.finishWhat'));
      await shot(`finish-${store ? 'offline' : 'online'}`);
      globalThis.__lordKey(28, 1, 'Enter', '', '', 0); globalThis.__lordKey(28, 0, 'Enter', '', '', 0);
      await sleep(600);
      step('Enter is no here too', !shows(t('shell.macwifi.prepareTitle')) && P.sent.length === had);
    }
    P.gone = true;
    await state('the kernel is no longer in Debian', { built: [], why: {} }, { installed: false, store: false }, 'shell.macwifi.updateFirst', false);
    click(t('shell.macwifi.yes'));
    await sleep(500);
    step('and nothing is asked until the restart', !shows(t('shell.macwifi.title')));
    // the same button, pressed with a mouse: a remote viewer's, and this computer's own (client.sh, only with the test hooks)
    let hooks = false;
    try { lord.fs.read(`${lord.fs.home()}/pressing`, 'text'); hooks = true; } catch (e) { log('presses skipped: needs build/lord-server-test --test-hooks'); }
    P.gone = false;
    for (const [i, who] of (hooks ? ['remote', 'watched', 'own'] : []).entries()) {
      await state(`before a ${who} press`, { built: [], why: {} }, { installed: false, store: true, headers: true }, 'shell.macwifi.what', false);
      click(t('shell.macwifi.yes'));
      await sleep(600);
      const had = P.asked.length, b = ids(t('shell.macwifi.yes')).map(box).sort((p, q) => q[1] - p[1])[0];
      lord.fs.write(`${lord.fs.home()}/press-${i + 1}`, `${who} ${Math.round(b[0] + b[2] / 2)} ${Math.round(b[1] + b[3] / 2)}\n`);
      for (let k = 0; k < 40 && P.asked.length === had; k++) await sleep(100);
      const said = P.asked[had];
      const want = { own: ['pressed at this computer, it goes on', /^$/], remote: ['pressed by a remote viewer, it is refused', /macwifi\.notHere/], watched: ['pressed at this computer while a viewer is connected, it is refused', /macwifi\.watched/] }[who];
      step(want[0], said !== undefined && want[1].test(said), String(said));
      if (P.asked.length > had) P.plan.answer('ERR', 'macwifi.noInternet');
      await sleep(500);
      click(t('network.close'));
      await sleep(300);
    }
    log('done');
  })().catch((e) => { log(`error ${e} missing`); log('done'); });
})();
