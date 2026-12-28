// driver.js — goes after the theme bundle in tests/recorder_headless.sh; REC_NARROW: the windows at their smallest size.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__recScene;
  const t = sdk.t;
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const click = async (id, name) => {
    const l = id && box(id);
    lord.log(`REC-SCENE ${name} ${l ? 'found' : 'missing'}`);
    if (l) for (const e of ['move', 'down', 'up']) globalThis.__lordEvent(e, id, l[0] + l[2] / 2, l[1] + l[3] / 2, 0);
    await sleep(900);
  };
  const byText = (text) => { let hit = null; for (const [raw, s] of P.texts) if (s === text && box(P.parent.get(raw))) hit = P.parent.get(raw); return hit; };
  const shot = async (n) => {
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    lord.log(`REC-SCENE shot ${n} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const size = async (id) => { if (globalThis.REC_NARROW) { sdk.wm.resize(id, 480, 360); sdk.wm.center(id); await sleep(700); } };
  // the record button: 56 × 56, below the app's icon of the same size (the newest node: one taken out keeps its last box)
  const red = () => [...P.parent.keys()].reverse().filter((id) => { const l = box(id), w = sdk.wm.get('recorder'); return l && l[0] >= w.x && l[1] > w.y + 100 && l[1] < w.y + w.h && l[0] < w.x + 260 + (sdk.direction?.() === 'rtl' ? w.w : 0) && Math.abs(l[2] - 56) < 1 && Math.abs(l[3] - 56) < 1; })
    .sort((a, b) => box(b)[1] - box(a)[1])[0];
  // the session's own sound state (none here) no longer arrives, only the made-up one
  const sound = globalThis.__lordSound;
  globalThis.__lordSound = () => {};
  const mics = (gone) => sound('state', globalThis.__recState(gone));
  (async () => {
    await sleep(2500);
    for (const w of sdk.windows.get()) sdk.wm.close(w.id);           // Help, at a first session
    mics();
    await sleep(500);
    sdk.wm.open('recorder'); await sleep(1500); await size('recorder');
    await shot('1-window');
    await click(byText('⚙'), 'gear'); await size('recorder#settings');
    await shot('2-settings');
    await click(byText('▼'), 'menu');
    await shot('3-menu');
    await click(byText('Webcam C930e Analog Stereo'), 'c930e');
    mics('alsa_input.c930e'); await sleep(700);
    await shot('4-unplugged');
    mics(); await sleep(400);
    await click(byText(t('recorder.set.filesHint')) || byText(t('recorder.folder')), 'recordings');
    await shot('5-recordings');
    sdk.wm.close('recorder#settings'); await sleep(700);
    await click(red(), 'record'); await sleep(600);
    await shot('6-recording');
    lord.log('REC-SCENE done');
  })().catch((e) => { lord.log(`REC-SCENE error ${e && e.stack}`); lord.log('REC-SCENE done'); });
})();
