// driver.js — tests/app_scene_headless.sh source_shots_scene: every settings window where a microphone or a camera is
// chosen (sdk/sourcepicker.jsx), as pictures: Voice Recorder, Camera, Screenshots, LordOS Studio and Personal Voice at
// their own size and narrow, then each thing that can happen (unplugged, no permission, not asked yet, none, a level
// another window shows). SCENE_SIZE=1280x1040, dark and light, ar too. "rect K NAME X Y W H" says what is in shot K.
// What the windows do is checked by tests/source_settings_scene.mjs; here, that they open and show what they should.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const S = globalThis.__appScene, t = sdk.t;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const byText = (s) => { let hit = null; for (const [r, x] of S.texts) if (x === s) { const id = S.parent.get(r); if (id && box(id)) hit = id; } return hit; };
  const need = (s, what) => log(`${what || s} ${byText(s) ? 'shown' : 'missing'}`);
  const click = async (s) => { const id = byText(s); log(`click ${s} ${id ? 'found' : 'missing'}`); if (!id) return; const b = box(id); for (const e of ['move', 'down', 'up']) globalThis.__lordEvent(e, id, b[0] + b[2] / 2, b[1] + b[3] / 2, 0); await sleep(700); };
  const real = globalThis.__lordSound;
  globalThis.__lordSound = () => {};                     // the session's own sound state never arrives
  const push = async () => { real('state', S.state()); sdk.refreshCameras(); await sleep(800); };
  setInterval(() => { if (S.metered >= 0) real('peak', { source: S.metered, level: 0.62 }); }, 120);
  let k = 0;
  const shot = async (name, id, area) => {
    const w = id && sdk.wm.get(id), r = area || (w && [w.x, w.y, w.w, w.h]);
    await sleep(700);
    const m = await sdk.media.screenshot('screenshots');
    const ok = m && await sdk.media.saveImage(m, `${lord.fs.home()}/shot-${++k}.png`, { format: 'png' });
    log(`rect ${k} ${name} ${r ? r.map(Math.round).join(' ') : 'missing'} ${ok ? 'saved' : 'missing'}`);
  };
  const closeAll = async () => { for (const w of [...sdk.windows.get()]) sdk.wm.close(w.id, true); await sleep(500); };
  const fit = async (id, w, h) => { sdk.wm.resize(id, w, h); sdk.wm.center(id); await sleep(700); };
  const reset = async (patch) => {
    await closeAll();
    Object.assign(S, { gone: [], none: false, deny: {} });
    sdk.settings.set({ recorder: null, camera: null, studio: null, screenshots: null, ...patch });
    await push();
  };
  const FARO = 'Faro USB Microphone', BOREAL = 'Boreal 4K Camera';
  const mic = { mic: 'alsa_input.faro', micName: FARO };
  const SMALL = [480, 620];
  // each app's window with its gear, its settings, and those narrow
  async function apps() {
    await reset({ recorder: mic });
    sdk.wm.open('recorder'); await sleep(900); await click('⚙');
    await shot('recorder-settings', 'recorder#settings');
    await fit('recorder#settings', ...SMALL); await shot('recorder-settings-narrow', 'recorder#settings');

    await reset({ camera: { key: 'usb-1', keyName: 'Luma HD Webcam', ...mic } });
    sdk.wm.open('camera'); await sleep(1500); await fit('camera', 820, 560); await shot('camera', 'camera');
    await click('⚙'); need(t('sources.previewNote'), 'the camera');
    await shot('camera-settings-camera', 'camera#settings');
    await click(t('sources.cameraMicHint')); need(t('sources.levelNote'), 'the level');
    await shot('camera-settings-microphone', 'camera#settings');
    await fit('camera#settings', ...SMALL); await shot('camera-settings-microphone-narrow', 'camera#settings');
    sdk.wm.close('camera#settings', true); await sleep(400); await click('⚙'); await fit('camera#settings', ...SMALL);
    await shot('camera-settings-camera-narrow', 'camera#settings');

    await reset({ screenshots: { mode: 'recordFull', mic: true, micSource: 'alsa_input.faro', micName: FARO } });
    sdk.wm.open('screenshots'); await sleep(1500);
    const f = (() => { const w = sdk.windows.get().find((x) => x.app === 'screenshots'); return w?.pip || w; })();
    await click(t('screenshots.options')); await sleep(400);
    await shot('screenshots-options', null, [sdk.direction() === 'rtl' ? f.x - 190 : f.x + f.w - 330, f.y - 620, 520, 626 + f.h]);
    await click(t('shell.app.settings')); need(t('sources.shotsWith'), 'the switch');
    await shot('screenshots-settings', 'screenshots#settings');
    await fit('screenshots#settings', ...SMALL); await shot('screenshots-settings-narrow', 'screenshots#settings');
    await fit('screenshots#settings', 840, 520); await click(t('screenshots.opt.printKey')); await shot('screenshots-settings-keyboard', 'screenshots#settings');

    await reset({ studio: { mode: 'blur', blur: 60, camera: 'usb-1', cameraName: 'Luma HD Webcam' } });
    sdk.wm.open('studio'); await sleep(1500); await shot('studio', 'studio');
    await click('⚙'); need(t('sources.previewNote'), 'Studio\'s camera'); sdk.wm.close('studio', true); await sleep(500);
    await shot('studio-settings-camera', 'studio#settings');
    await click(t('sources.studioAppsHint')); await shot('studio-settings-apps', 'studio#settings');
    await fit('studio#settings', ...SMALL); await shot('studio-settings-apps-narrow', 'studio#settings');

    await reset();
    sdk.wm.open('settings', { args: { section: 'ai', page: 'voice', nonce: Date.now() } }); await sleep(2500);
    await fit('settings', 980, 780); await click(t('settings.ai.record')); need(t('sources.tryIt'), 'Personal Voice\'s microphone');
    await shot('personal-voice', 'settings');
    await fit('settings', 560, 660); await shot('personal-voice-narrow', 'settings');
  }
  async function states() {
    const R = 'recorder#settings', C = 'camera#settings';
    await reset({ recorder: mic });
    sdk.wm.open('recorder', { instance: 'settings', args: { settings: 'mic' } }); await sleep(700); await fit(R, 840, 520);
    await click('▼'); await shot('state-list', R); await click(FARO);
    S.gone = ['alsa_input.faro']; await push(); need(t('sources.gone', { name: FARO }), 'unplugged');
    await click('▼'); await shot('state-unplugged-list', R); await click(t('sources.gone', { name: FARO }));
    await shot('state-unplugged', R);
    S.gone = []; await push();
    S.deny = { 'recorder.microphone': 'deny' }; sdk.permsRev.set((n) => n + 1); await sleep(500); need(t('screenshots.refused.open'), 'denied');
    await shot('state-denied', R);
    S.deny = { 'recorder.microphone': 'ask' }; sdk.permsRev.set((n) => n + 1); await sleep(500); need(t('sources.try'), 'not asked yet');
    await shot('state-ask', R);
    S.deny = {}; S.none = true; sdk.settings.set({ recorder: null }); sdk.permsRev.set((n) => n + 1); await push(); need(t('sources.plugMic'), 'no microphone');
    await shot('state-no-microphone', R);
    await reset({ recorder: mic });
    sdk.wm.open('settings', { args: { section: 'sound', nonce: Date.now() } }); await sleep(2000); await fit('settings', 900, 760);
    await shot('sound', 'settings');
    await reset({ camera: { key: 'usb-2', keyName: BOREAL } });
    sdk.wm.open('camera'); await sleep(1500); await fit('camera', 820, 560); await click('⚙');
    await click('▼'); await shot('state-camera-list', C); await click(BOREAL);
    S.gone = ['usb-2']; await push(); need(t('sources.goneCam', { name: BOREAL, now: 'Luma HD Webcam' }), 'camera unplugged');
    await shot('state-camera-unplugged', C);
    sdk.wm.close(C, true); await sleep(500); await shot('state-camera-unplugged-window', 'camera');
    await reset(); S.deny = { 'camera.camera': 'deny' };
    sdk.wm.open('camera', { instance: 'settings', args: { settings: 'cam' } }); await sleep(700); await fit(C, 840, 580); need(t('sources.deniedCam', { app: t('apps.camera') }), 'camera denied');
    await shot('state-camera-denied', C);
    S.deny = {}; S.none = true; sdk.permsRev.set((n) => n + 1); await push(); await shot('state-no-camera', C);
  }
  (async () => {
    await sleep(2500);
    for (const f of [apps, states]) try { await f(); } catch (e) { log(`error missing ${e?.message} ${e?.stack}`); }
    await closeAll();
    log(`recordings started ${S.opened.length ? `missing ${S.opened.join()}` : 'none'}`);
    log(`the microphone after the last window ${S.metered === -1 ? 'off' : 'missing: still on'}`);
    log('done');
  })();
})();
