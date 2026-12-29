// driver.js — goes after the theme bundle in tests/app_scene_headless.sh dock_other_display_scene (a test tool, never
// shipped): a monitor beside the Dock's own, Flow, with the real pointer and the real picture of the screen (client.sh).
// The Dock is on the left edge of the main monitor, the one on the right. With a window full screen there, and while the
// Dock slides out and in, in each way of hiding, the other monitor's picture doesn't change by one pixel, and nothing of
// the Dock is drawn under the full-screen window. Clicks still go through the Dock's layer to the windows, and to the
// Dock's own items. tests/bars_own_display_scene.mjs has every theme and every edge, frame by frame. From server/:
//   SCENE_SERVER=build/lord-server-test SCENE_ARGS=--test-hooks SCENE_SIZE=2560x800 \
//     sh tests/app_scene_headless.sh dock_other_display_scene OUT default es dark
// A screenshot of each state. Lines start with "APP-SCENE".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const home = lord.fs.home();
  let asks = 0;
  const ask = async (cmd, max = 15000) => {
    const n = ++asks;
    log(`ask ${n} ${cmd}`);
    for (const end = Date.now() + max; Date.now() < end;) {
      let a = null;
      try { a = lord.fs.read(`${home}/.answer-${n}.txt`, 'text'); } catch (e) { /* not yet */ }
      if (typeof a === 'string' && a) return a.trim();
      await sleep(40);
    }
    return 'no answer';
  };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(500);
    log(`shot ${n} ${name} ${await ask(`shot ${n}`) === 'ok' ? 'saved' : 'failed'}`);
  };
  const under = (id, z) => { for (let x = id, i = 0; x && i < 80; x = P.parent.get(x), i++) { const s = P.styles.get(x) || {}; if (s.display === 'none') return false; if (s.zIndex === z) { const b = lord.getLayout(x); return !!b && b[2] === lord.screen.width && b[3] === lord.screen.height; } } return false; };
  // the Dock's nodes laid out now, wherever they are (its layer, but the layer's own node and boxes of a display's size)
  const dock = () => [...P.parent.keys()].filter((id) => under(id, sdk.LAYERS.dock)).map((id) => { try { return lord.getLayout(id); } catch (e) { return null; } })
    .filter((b) => b && b[2] > 0 && b[3] > 0 && b[3] < lord.screen.height);
  const textBox = (s) => { for (const [raw, v] of P.texts) if (v === s) { const id = P.parent.get(raw); const b = id && lord.getLayout(id); if (b && b[2] > 0) return b; } return null; };
  (async () => {
    try {
      const [N, M] = lord.screen.displays;
      const set = async (patch) => { sdk.settings.set(patch); await sleep(700); };
      await sleep(3000);
      await set({ dockPosition: 'left', dockPinned: ['app:files', 'shell:launcher', 'app:notes', 'app:calendar', 'app:editor', 'app:calculator', 'app:settings'], dockAutohide: false, dockIntellihide: false });
      const strip = [N.w - 300, 40, N.w, N.h].join(' ');        // the side of the other monitor by the Dock, under its menu bar
      const hello = await ask('ptr 1900 400');
      if (hello !== 'ok') { step('the test hooks answer', false, hello); log('done'); return; }
      sdk.wm.open('calculator', { frame: { x: M.x + 860, y: 180, w: 300, h: 420 } });
      sdk.wm.open('editor', { args: { path: `${home}/Documents/Huerta de la terraza.txt` }, frame: { x: M.x + 180, y: 120, w: 620, h: 480 } });
      await sleep(2500);
      step('the Dock is on the left of the monitor on the right', dock().length > 0 && dock().every((b) => b[0] >= M.x && b[0] + b[2] <= M.x + 110), String(dock().length));

      // the clicks: through the Dock's layer to a window, and to the Dock's own item (its first one is Files)
      const seven = textBox('7');
      await ask(`ptr ${Math.round(seven[0] + seven[2] / 2)} ${Math.round(seven[1] + seven[3] / 2)}`);
      await ask('btn 0 1'); await ask('btn 0 0'); await sleep(400);
      step('a click on a window goes through the Dock\'s layer', [...P.texts.values()].filter((v) => v === '7').length > 1);
      const icon = dock().filter((b) => Math.abs(b[2] - b[3]) < 1 && b[2] > 30).sort((a, b) => a[1] - b[1])[0];
      await ask(`ptr ${Math.round(icon[0] + icon[2] / 2)} ${Math.round(icon[1] + icon[3] / 2)}`);
      await sleep(300);
      await ask('btn 0 1'); await ask('btn 0 0'); await sleep(1500);
      const files = sdk.windows.get().find((w) => w.app === 'files');
      step('a click on the Dock\'s first item opens it', !!files, sdk.windows.get().map((w) => w.app).join(','));
      if (files) sdk.wm.close(files.id);          // (its sidebar names this computer: not in the pictures)
      await ask(`ptr ${M.x + 640} 700`);
      await sleep(1200);
      await shot('desktop');

      const ed = sdk.windows.get().find((w) => w.app === 'editor').id;
      const modes = [['never', { dockAutohide: false, dockIntellihide: false }], ['when covered', { dockAutohide: true, dockIntellihide: true }], ['always', { dockAutohide: true, dockIntellihide: false }]];
      for (const [mode, patch] of modes) {
        await set(patch);
        await sleep(900);
        sdk.wm.focus(ed);
        await sleep(500);
        const kept = await ask(`keep ${strip}`);
        sdk.wm.toggleFullScreen(ed);
        let a = await ask(`watch ${M.x + 640} 700 1500`);
        step(`${mode}: going full screen changes nothing on the other monitor`, kept === 'ok' && a.startsWith('same'), a);
        step(`${mode}: nothing of the Dock is drawn`, dock().length === 0, String(dock().length));
        if (mode === 'never') await shot('full-screen');
        a = await ask(`watch ${M.x} 400 900`);
        step(`${mode}: the pointer at its edge brings it back, only there`, a.startsWith('same') && dock().length > 0 && Number(/different=(\d+)/.exec(a)?.[1]) > 3, a);
        if (mode === 'never') await shot('back-at-its-edge');
        a = await ask(`watch ${M.x + 640} 700 1300`);
        step(`${mode}: it goes, and nothing of it crosses`, a.startsWith('same') && dock().length === 0, a);
        a = await ask(`watch ${N.w - 60} ${N.h - 60} 700`);
        step(`${mode}: the pointer on the other monitor doesn't bring it`, dock().length === 0, String(dock().length));
        await ask(`ptr ${M.x + 640} 700`);
        sdk.wm.toggleFullScreen(ed);
        a = await ask(`watch ${M.x + 641} 700 1200`);
        step(`${mode}: leaving full screen, the same`, a.startsWith('same') && (dock().length > 0) === (mode !== 'always'), a);
      }
      log('done');
    } catch (e) { log(`error ${e && e.message} missing`); log('done'); }
  })();
})();
