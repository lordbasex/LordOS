// driver.js — goes after the theme bundle in tests/app_scene_headless.sh monitor_tabs_scene: Monitor's tabs over pre.js's
// fixed numbers, a screenshot of each once its history is full: Overview, CPU (at its top and maximized), Memory, Network,
// Disks, Processes flat and Grouped. Two builds' screenshots of the same theme and language show the same window but for
// the curves, which may be up to a pixel apart (docs/MONITOR.md, "Charts"). Lines start with "APP-SCENE" in the shell log,
// with the window's place, to cut it out.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const win = () => (sdk.windows.get() || []).find((x) => x.id === 'monitor');
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(2600);
    const f = sdk.wm.frame(win());
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${f.x},${f.y},${f.w},${f.h} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const prefs = (p) => sdk.settings.set({ monitor: { ...(sdk.settings.get().monitor || {}), ...p } });
  (async () => {
    await sleep(3000);
    sdk.wm.open('monitor', { args: { tab: 'overview', nonce: 1 } });
    for (let i = 0; i < 60 && !globalThis.__tabsScene.filled(); i++) await sleep(250);
    log(`the history ${globalThis.__tabsScene.filled() ? 'done' : 'missing'}`);
    let k = 2;
    const go = (tab) => sdk.wm.open('monitor', { args: { tab, nonce: k++ } });
    await shot('overview');
    for (const tab of ['cpu', 'memory', 'network', 'disks']) { go(tab); await shot(tab); }
    prefs({ procGrouped: false });
    go('processes'); await shot('processes');
    prefs({ procGrouped: true });
    await shot('grouped');
    go('cpu'); sdk.wm.toggleMaximize('monitor');
    await shot('cpu-max');
    log('done');
  })();
})();
