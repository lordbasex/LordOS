// driver.js — goes after the theme bundle in tests/app_scene_headless.sh android_ux_scene (LordOS-bridge docs/ANDROID.md
// §3.1/§3.2, the approved mockups): made-up Android apps (setup.sh) in the app launcher (after the other apps) and
// its "Android apps" chip, in the Dock with LordOS's squircle and the green "A" badge, the Store's "Android apps" section (its
// heading and the sources line; the cards are android_store_scene's) over a made-up bridge source (sdk/android.js setAndroidSource), and the loading window while a made-up Android starts, then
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
  const iconFile = (pkg) => `${home}/.local/share/lordos/android/icons/${pkg}.png`;
  const NAMES = ['Melody', 'Clipper', 'Parley', 'Waypoint', 'Jotter', 'Catalog'];
  (async () => {
    await sleep(3000);
    sdk.refreshApps();
    // the Dock: two Android apps kept there, next to LordOS's own
    sdk.dock.pin('desktop:waydroid.org.example.melody');
    sdk.dock.pin('desktop:waydroid.org.example.clipper');
    sdk.dock.pin('desktop:waydroid.org.example.parley');
    sdk.dock.pin('desktop:waydroid.org.example.broken');
    await sleep(600);
    // the icons: lord-media re-encodes each exported one (server/src/media/droidicon.c); only then is it shown. The broken
    // one passes the structural gate but isn't a PNG lord-media can decode: the generic icon, never the file
    const iconOk = (pkg) => sdk.androidIconState.get()[pkg];
    for (let i = 0; i < 60 && (iconOk('org.example.melody') === undefined || iconOk('org.example.broken') === undefined); i++) await sleep(250);
    step('icons: re-encoded by lord-media', ['melody', 'clipper', 'parley'].every((p) => iconOk(`org.example.${p}`) === true),
      ['melody', 'clipper', 'parley'].map((p) => `${p}=${iconOk(`org.example.${p}`)}`).join(' '));
    step('icons: a malformed PNG ends as the generic icon', iconOk('org.example.broken') === false, `broken=${iconOk('org.example.broken')}`);
    step('icons: the exported file is never a picture by its path', lord.image.size(iconFile('org.example.melody')) === null);
    key(62, 'F4');
    await sleep(1200);
    // F4 opens Flow's app launcher; another style's (Classic's start menu) is checked by its own scenes
    const flow = !!shownText(sdk.t('shell.category.all'));
    if (!flow) log('launcher: not this style\'s (F4 is Flow\'s app launcher), skipped');
    if (flow) {
    step('launcher: the Android apps chip', !!shownText(sdk.t('shell.category.Android')));
    step('launcher: every Android app is listed', NAMES.every((nm) => shownText(nm)), NAMES.filter((nm) => !shownText(nm)).join(', '));
    // the Android apps come after the person's other apps: the wheel over the grid until the first of them is in view
    const first = () => shownText('Catalog');
    for (let i = 0; i < 60 && first() && box(first())[1] > 560; i++) { const f = first(); ev('wheel', f, box(f)[0] + 5, 400, -3); await sleep(50); }
    await shot('launcher-section');
    const chip = shownText(sdk.t('shell.category.Android'));
    if (chip) await press(chip);
    step('launcher: the Android chip shows only them', NAMES.every((nm) => shownText(nm)) && !shownText(sdk.appName(sdk.getApp('files'))));
    await shot('launcher-chip');
    key(62, 'F4');
    await sleep(800);
    }

    // the Store's section over a made-up bridge
    const catalog = [
      ['org.example.melody', 'Melody', 'Music', 'music'], ['org.example.clipper', 'Clipper', 'Videos', 'video'],
      ['org.example.parley', 'Parley', 'Messaging', 'chat'], ['org.example.waypoint', 'Waypoint', 'Maps', 'maps'],
      ['org.example.jotter', 'Jotter', 'Notes', 'notes'], ['org.example.catalog', 'Catalog', 'App store', 'store'],
    ].map(([id, name, category], i) => ({ id, repo: i === 5 ? 'izzyondroid' : 'fdroid', name, category, compat: 'native', versionCode: 10 }));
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
    // (2026-12-08) the cards come from lord.android.store now (sdk/androidstore.js): android_store_scene checks them over
    // a made-up one; this made-up source only turns the section on
    await shot('store-section');
    sdk.wm.close('store', true);
    await sleep(600);

    // the loading window: Android is starting (its launcher not up yet), an app is opened
    const L = globalThis.__androidLaunches;
    globalThis.__androidReady = false;
    // clicked three times while Android boots: one launch and one wait, not three (the same pending promise)
    sdk.launchApp('desktop:waydroid.org.example.melody');
    await sleep(300);
    sdk.launchApp('desktop:waydroid.org.example.melody');
    sdk.launchApp('desktop:waydroid.org.example.melody');
    await sleep(2200);
    // ws237: the entry ran before Android's launcher was up, lord-droid-wm exited and nothing tried again
    step('the app\'s entry waits for Android\'s launcher', L.length === 0, L.join(' '));
    globalThis.__androidReady = true;
    for (let i = 0; i < 20 && !L.length; i++) await sleep(250);
    step('the app\'s entry runs once Android\'s launcher is up', L.length === 1 && L[0] === 'waydroid.org.example.melody', L.join(' '));
    await sleep(1500);
    step('three clicks while it booted: launched once', L.length === 1, L.join(' '));
    // clicked again with Android up and its window not mapped yet: its watcher tries again itself, no second launch now
    sdk.launchApp('desktop:waydroid.org.example.melody');
    await sleep(500);
    step('a click before its window maps: no second launch', L.length === 1, L.join(' '));
    const lw = sdk.windows.get().find((w) => w.app === sdk.ANDROID_LOADING_APP);
    step('loading window opens', !!lw);
    step('loading window: the app\'s name', !!lw && sdk.windowAppName(lw) === 'Melody');
    step('loading window: the text', !!shownText(sdk.t('shell.android.loading')));
    step('loading window: under the app\'s Dock entry', !!lw && sdk.dockIdOfWindow(lw) === 'desktop:waydroid.org.example.melody', lw && sdk.dockIdOfWindow(lw));
    await shot('loading');
    // the app's own window maps (client.sh: app id waydroid.org.example.melody, titled "Waydroid" by the composer)
    lord.fs.write(`${home}/android-map`, '1');
    let aw = null;
    for (let i = 0; i < 40 && !aw; i++) { await sleep(250); aw = sdk.windows.get().find((w) => w.args?.appId === 'waydroid.org.example.melody'); }
    await sleep(800);
    step('the app\'s window maps', !!aw);
    step('the loading window closes when it maps', !sdk.windows.get().some((w) => w.app === sdk.ANDROID_LOADING_APP));
    const awNow = aw && sdk.windows.get().find((w) => w.id === aw.id);
    step('its title is the app\'s name, not Waydroid', !!awNow && awNow.title === 'Melody', awNow && awNow.title);
    step('its name is the app\'s', !!awNow && sdk.windowAppName(awNow) === 'Melody');
    step('its icon is the Android one', !!awNow && sdk.windowIcon(awNow) === sdk.linuxAppFor('waydroid.org.example.melody')?.Icon);
    step('its Dock entry is the app\'s', !!awNow && sdk.dockIdOfWindow(awNow) === 'desktop:waydroid.org.example.melody', awNow && sdk.dockIdOfWindow(awNow));
    await shot('app-window');
    // QA Round 8 L-1 (Android 17): the app open under a LordOS window, opened again from the launcher: its window comes
    // to the front (Android asks for no raise for a task it already sees as visible)
    if (awNow) {
      // Android up as the real bridge source says it (no loading window for an app opened while one of its windows shows)
      phase = 'running';
      sdk.refreshAndroid();
      sdk.wm.open('settings');
      await sleep(800);
      step('L-1: a LordOS window over the Android app', sdk.wm.focused() === 'settings', sdk.wm.focused());
      sdk.launchApp('desktop:waydroid.org.example.melody');
      await sleep(600);
      step('L-1: opened again, the Android app\'s window comes to the front', sdk.wm.focused() === awNow.id, sdk.wm.focused());
      await shot('l1-raised');
      // Z-1: the person opens another Android app (jotter; its window never maps here) while Android's composer, its focus
      // bouncing back, asks to raise the app it had (an xdg-activation 'activate' for melody's window): dropped
      sdk.wm.focus('settings');
      await sleep(400);
      sdk.launchApp('desktop:waydroid.org.example.jotter');
      await sleep(300);
      globalThis.__lordWayland(awNow.args.surface, 'activate', {});
      await sleep(400);
      step('Z-1: a late raise of another Android app after a launch is dropped', sdk.wm.focused() === 'settings', sdk.wm.focused());
      // a while later the same raise goes through as before (an Android app opening another app's task)
      await sleep(4200);
      globalThis.__lordWayland(awNow.args.surface, 'activate', {});
      await sleep(400);
      step('Z-1: an Android raise with no launch a moment ago still raises', sdk.wm.focused() === awNow.id, sdk.wm.focused());
      sdk.wm.close('settings', true);
      phase = 'starting';
      sdk.refreshAndroid();
      await sleep(400);
    }
    // its window mapped and then closed before the retry's check: never launched again (melody's own launches: the jotter
    // just opened has no window here, its watcher tries it again meanwhile)
    const melodyRuns = () => L.filter((x) => x === 'waydroid.org.example.melody').length;
    const launchesBefore = melodyRuns();
    if (awNow) sdk.wm.close(awNow.id, true);
    await sleep(16500);
    step('a window that mapped and closed is not launched again', melodyRuns() === launchesBefore, `${launchesBefore} → ${melodyRuns()}`);
    // another app while Android fails to start
    sdk.launchApp('desktop:waydroid.org.example.clipper');
    await sleep(1500);
    phase = 'failed';
    sdk.refreshAndroid();
    await sleep(1200);
    step('loading window: a failure says so', !!shownText(sdk.t('shell.android.loadingFailed')));
    await shot('loading-failed');
    for (const w of sdk.windows.get()) if (w.app === sdk.ANDROID_LOADING_APP) sdk.wm.close(w.id, true);
    // window names: never "Waydroid"
    const fake = { id: 'linux#999', app: 'linux', title: 'Waydroid', args: { appId: 'waydroid.org.example.melody' } };
    step('window name from the app, not Waydroid', sdk.windowAppName(fake) === 'Melody', sdk.windowAppName(fake));
    step('the whole UI is Android', sdk.windowAppName({ ...fake, args: { appId: 'Waydroid' } }) === sdk.t('shell.android.name'), sdk.windowAppName({ ...fake, args: { appId: 'Waydroid' } }));
    await shot('dock');
    log('done');
  })();
})();
