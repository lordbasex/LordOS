// driver.js — goes after the theme bundle in tests/app_scene_headless.sh dock_opening_scene (a test tool, never shipped).
// (GitHub #484) A Linux app that takes seconds to show its window (setup.sh) is opened as the launcher does (launchApp): its
// icon is in the Dock or the taskbar at once, dimmed under a ring that turns, until its window comes; an app that never opens
// one leaves the Dock by itself after launchingmodel.js's OPENING_MS. Run it with default, classic, luna and cube.
// Lines start with "APP-SCENE"; "missing" fails the scene.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const until = async (f, ms) => { for (const end = Date.now() + ms; Date.now() < end; await sleep(100)) if (f()) return true; return !!f(); };
  // the dimmed icons under a ring, on screen (openingicon.js): the ring's parent hangs from the same view as the dimmed one
  const boxOf = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const dimmed = () => [...P.styles].filter(([id, s]) => Number(s.opacity) === 0.45 && s.width === s.height && boxOf(id)).map(([id]) => id);
  const ring = (id) => {
    const holder = P.parent.get(id);
    for (const [k, s] of P.styles) if (s.rotate !== undefined && P.parent.get(P.parent.get(k)) === holder) return s.rotate;
    return null;
  };
  let n = 0;
  const shot = async (name) => {
    n++;
    let ok = false;
    try {
      const id = await sdk.media.screenshot('screenshots');
      const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
      ok = !!(r && r.ok !== false);
    } catch (e) { log(`shot ${n} ${name} error ${e && e.message}`); }
    step(`shot ${n} ${name}`, ok);
  };
  const win = () => (sdk.windows.get() || []).find((w) => w.args?.appId === 'libreoffice-writer');
  (async () => {
    try {
      await sleep(3500);
      step('nothing opening at rest', dimmed().length === 0);
      await shot('before');
      step('the slow app is started', sdk.launchApp('desktop:libreoffice-writer') === true);
      step('it shows as opening at once', await until(() => dimmed().length === 1, 2000) && !win(), `${dimmed().length}`);
      const a = dimmed()[0], first = ring(a);
      step('with a ring that turns', first !== null && await until(() => ring(a) !== first, 2000), String(first));
      await shot('opening');
      step('its window came', await until(() => win(), 25000));
      step('and the icon is as always', await until(() => dimmed().length === 0, 1000));
      await sleep(600);
      await shot('open');
      sdk.launchApp('desktop:libreoffice-writer');
      await sleep(700);
      step('with a window open, one more start shows nothing', dimmed().length === 0);
      const t0 = Date.now();
      sdk.settings.set({ reduceMotion: true });
      step('an app with no window is started with a file, as from Files', sdk.notedOpening('no-window', lord.apps.launchWith('no-window', `${lord.fs.home()}/letter.txt`)) === true);
      step('it shows as opening', await until(() => dimmed().length === 1, 2000));
      const still = ring(dimmed()[0]);
      await sleep(600);
      step('with Reduce motion the ring is there and still', still !== null && ring(dimmed()[0]) === still, String(still));
      step('started again while it opens', sdk.launchApp('desktop:no-window') === true);
      await sleep(500);
      step('it is still shown once', dimmed().length === 1);
      const gone = await until(() => dimmed().length === 0, 75000);
      step('and not for ever', gone && Date.now() - t0 > 50000, `${Math.round((Date.now() - t0) / 1000)} s`);
    } catch (e) { log(`error missing (${e && e.message})`); }
    log('done');
  })();
})();
