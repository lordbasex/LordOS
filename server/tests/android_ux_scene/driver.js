// driver.js — goes after the theme bundle in tests/app_scene_headless.sh android_ux_scene (LordOS-bridge docs/ANDROID.md
// §3.1/§3.2, the approved mockups): made-up Android apps (setup.sh) in the app launcher's "Android apps" section and
// its chip, in the Dock with LordOS's squircle and the green "A" badge, the Store's "Android apps" section over a
// made-up bridge source (sdk/android.js setAndroidSource), and the loading window while a made-up Android starts, then
// its failure. Nothing real is started: the entries' Exec is `true`. Lines start with "APP-SCENE" in the shell log.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const shownText = (label) => { for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) return id; } return null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const press = async (id) => { const r = box(id); const [x, y] = [r[0] + r[2] / 2, r[1] + r[3] / 2]; ev('move', id, x, y); ev('down', id, x, y, 0); ev('up', id, x, y, 0); await sleep(500); };
  const key = (code, k) => { globalThis.__lordKey(code, 1, k, '', '', 0); globalThis.__lordKey(code, 0, k, '', '', 0); };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(900);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const home = lord.fs.home();
  const icon = (f) => `${home}/.local/share/lordos/android/icons/${f}.png`;
  const NAMES = ['Melody', 'Clipper', 'Parley', 'Waypoint', 'Jotter', 'Catalog'];
  (async () => {
    await sleep(3000);
    sdk.refreshApps();
    // the Dock: two Android apps kept there, next to LordOS's own
    sdk.dock.pin('desktop:waydroid.org.example.melody');
    sdk.dock.pin('desktop:waydroid.org.example.clipper');
    sdk.dock.pin('desktop:waydroid.org.example.parley');
    await sleep(600);
    key(62, 'F4');
    await sleep(1200);
    step('launcher: the Android apps section', !!shownText(sdk.t('shell.android.section')));
    step('launcher: every Android app is listed', NAMES.every((nm) => shownText(nm)), NAMES.filter((nm) => !shownText(nm)).join(', '));
    // the wheel over the grid until the section's heading is in the upper part of the screen (after the other apps)
    const head = () => { for (const [raw, s] of P.texts) if (s === sdk.t('shell.android.section')) { const id = P.parent.get(raw); const b = id && box(id); if (b && b[1] > 140) return id; } return null; };
    for (let i = 0; i < 60 && head() && box(head())[1] > 330; i++) { const h0 = head(); ev('wheel', h0, box(h0)[0] + 5, 400, -3); await sleep(50); }
    await shot('launcher-section');
    const chip = shownText(sdk.t('shell.android.section'));
    // the chip is the first box with the label (the chips row comes before the section's heading)
    if (chip) await press(chip);
    step('launcher: the Android chip shows only them', NAMES.every((nm) => shownText(nm)) && !shownText(sdk.appName(sdk.getApp('files'))));
    await shot('launcher-chip');
    key(62, 'F4');
    await sleep(800);

    // the Store's section over a made-up bridge
    const catalog = [
      ['org.example.melody', 'Melody', 'Music', 'music'], ['org.example.clipper', 'Clipper', 'Videos', 'video'],
      ['org.example.parley', 'Parley', 'Messaging', 'chat'], ['org.example.waypoint', 'Waypoint', 'Maps', 'maps'],
      ['org.example.jotter', 'Jotter', 'Notes', 'notes'], ['org.example.catalog', 'Catalog', 'App store', 'store'],
    ].map(([id, name, category, f], i) => ({ id, repo: i === 5 ? 'izzyondroid' : 'fdroid', name, category, compat: 'native', versionCode: 10, iconPath: icon(f) }));
    let phase = 'starting';
    sdk.setAndroidSource({
      phase: () => phase,
      store: () => ({ on: true, catalog, installed: { 'org.example.parley': { versionCode: 10 } }, jobs: {}, repoOrder: ['fdroid', 'izzyondroid'] }),
      install: () => true, launch: () => true, turnOn: () => true,
    });
    sdk.wm.open('store', { args: { page: 'src:android' } });
    await sleep(3000);
    step('store: the section', !!shownText(sdk.t('store.android.bannerTitle')));
    step('store: the sources and the trademark', !!shownText(sdk.t('store.android.sources')));
    step('store: the cards', NAMES.every((nm) => shownText(nm)));
    await shot('store-section');
    sdk.wm.close('store', true);
    await sleep(600);

    // the loading window: Android is starting, an app is opened
    sdk.launchApp('desktop:waydroid.org.example.melody');
    await sleep(2500);
    const lw = sdk.windows.get().find((w) => w.app === sdk.ANDROID_LOADING_APP);
    step('loading window opens', !!lw);
    step('loading window: the app\'s name', !!lw && sdk.windowAppName(lw) === 'Melody');
    step('loading window: the text', !!shownText(sdk.t('shell.android.loading')));
    await shot('loading');
    phase = 'failed';
    sdk.refreshAndroid();
    await sleep(1200);
    step('loading window: a failure says so', !!shownText(sdk.t('shell.android.loadingFailed')));
    await shot('loading-failed');
    if (lw) sdk.wm.close(lw.id, true);
    // window names: never "Waydroid"
    const fake = { id: 'linux#999', app: 'linux', title: 'Waydroid', args: { appId: 'waydroid.org.example.melody' } };
    step('window name from the app, not Waydroid', sdk.windowAppName(fake) === 'Melody', sdk.windowAppName(fake));
    step('the whole UI is Android', sdk.windowAppName({ ...fake, args: { appId: 'Waydroid' } }) === sdk.t('shell.android.name'), sdk.windowAppName({ ...fake, args: { appId: 'Waydroid' } }));
    await shot('dock');
    log('done');
  })();
})();
