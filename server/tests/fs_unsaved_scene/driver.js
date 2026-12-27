// driver.js — goes after the theme bundle in tests/app_scene_headless.sh fs_unsaved_scene: a log out while a file is being written to a disk
// that never finishes (tests/slowdisk_preload.c). The desktop goes on for a while and says why, the session ends all the same (SCENE_END: 30 s
// with the desktop, 20 more off the screen), and the next one says that a file wasn't saved, once. app_scene_headless.sh says how to run it.
(function () {
  const { fs, t, session } = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const has = (text) => { for (const [, s] of P.texts) if (s === text) return true; return false; };
  const text = (p) => { try { return fs.read(p); } catch (e) { return null; } };
  const UNSAVED = '.local/state/lordos/unsaved';
  (async () => {
    await sleep(3500);
    if (globalThis.SCENE_RESTART) {
      await sleep(2000);
      step('the file was not saved', text('slow/never.txt') === null);
      step('and it is said', has(t('shell.saves.lostTitle')));
      step('once', text(UNSAVED) === '');
      log('done');
      return;
    }
    fs.mkdir('slow');
    fs.writeAsync('slow/never.txt', 'x').catch(() => {});
    const t0 = Date.now();
    session.quit();
    await sleep(5000);
    step('the desktop goes on, and says why', has(t('shell.saves.waitTitle')), `${Date.now() - t0} ms`);
    log('done');
  })();
})();
