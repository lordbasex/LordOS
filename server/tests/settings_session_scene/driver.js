// driver.js — goes after the theme bundle in tests/app_scene_headless.sh settings_session_scene (GitHub #500): Settings →
// Log Out & Session lists what starts at login: the Dock's Open at Login apps (an installed one by its name, one no longer
// installed by its id), each with Remove, the machines that start with the session with a button to Machines, and how
// long this session's desktop took to come. Remove takes the app off settings.loginApps. Lines start with "APP-SCENE".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const textIds = (label) => { const out = []; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) out.push(id); } return out; };
  const shown = (label) => textIds(label).length > 0;
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const click = (id) => { const b = box(id); const x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(500);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  (async () => {
    await sleep(4000);                  // after the session's own Open at Login pass (sdk/dock.js, 3 s in)
    sdk.settings.set({ loginApps: ['app:notes', 'desktop:no-such-app'], machinesAtLogin: ['m-one', 'm-two'] });
    sdk.wm.open('settings', { args: { section: 'session' } });
    await sleep(2500);
    const w = (sdk.windows.get() || []).find((x) => x.app === 'settings');
    if (w) { sdk.wm.resize(w.id, 900, 700); sdk.wm.center(w.id); }
    await sleep(1200);
    const notes = sdk.getApp('notes');
    step('the section title', shown(sdk.t('settings.session.atLogin')));
    step('an installed app by its name', !!notes && shown(notes.name));
    step('an uninstalled app by its id', shown(sdk.t('settings.session.atLogin.missing', { name: 'no-such-app' })));
    step('the machines and their count', shown(sdk.t('settings.session.atLogin.machines', { count: 2 })));
    step('how long the desktop took', shown(sdk.t('settings.session.startup.value', { s: '1.9' })));
    await shot('list');
    const removes = textIds(sdk.t('settings.session.atLogin.remove'));
    step('a Remove per app', removes.length === 2, `${removes.length}`);
    if (removes.length) {
      click(removes[0]);
      await sleep(800);
      const left = sdk.settings.get().loginApps;
      step('Remove takes it off loginApps', JSON.stringify(left) === JSON.stringify(['desktop:no-such-app']), JSON.stringify(left));
      await shot('removed');
    }
    sdk.settings.set({ loginApps: [] });
    await sleep(800);
    step('the empty list says so', shown(sdk.t('settings.session.atLogin.none')));
    await shot('empty');
    log('done');
  })();
})();
