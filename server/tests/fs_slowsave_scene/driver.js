// driver.js — goes after the theme bundle in tests/app_scene_headless.sh fs_slowsave_scene: saving on a disk that takes three seconds
// for it (tests/slowdisk_preload.c, for what is in ~/slow). The Text Editor saves with ❖S: the desktop doesn't stand still, "Saved"
// and the clean title come when the file is on the disk and not before, what is typed meanwhile stays unsaved. Then a file is being
// written when the session logs out. In the next session (restart) the file is there, whole, and what a session before couldn't save
// is told, once. Run it as
//   SCENE_PRELOAD=build/slowdisk-preload.so SCENE_END=30 tests/app_scene_headless.sh fs_slowsave_scene OUT default en dark restart
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const { fs, t } = sdk;
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const has = (text) => { for (const [, s] of P.texts) if (s === text) return true; return false; };
  const key = async (name, chr = '', flags = 0) => { globalThis.__lordKey(0, 1, name, chr, (chr || name).toLowerCase(), flags); globalThis.__lordKey(0, 0, name, '', '', flags); await sleep(30); };
  const text = (p) => { try { return fs.read(p); } catch (e) { return null; } };
  const FILE = `${fs.home()}/slow/a.txt`, LAST = `${fs.home()}/slow/last.txt`, UNSAVED = '.local/state/lordos/unsaved';
  let still = 0, last = 0;
  const tick = () => { const n = Date.now(); if (last && n - last - 20 > still) still = n - last - 20; last = n; setTimeout(tick, 20); };
  const watch = () => { still = 0; last = Date.now(); };
  const first = async () => {
    fs.mkdir('slow');
    fs.write('plain.txt', 'old');
    fs.rename('plain.txt', 'slow/a.txt');          // no write there yet: this one takes no time
    sdk.wm.open('editor', { args: { path: FILE, nonce: 1 } });
    await sleep(3000);
    const title = () => sdk.windows.get().find((w) => w.app === 'editor' || w.appId === 'editor' || /a\.txt/.test(w.title || ''))?.title || '';
    for (const c of 'new ') await key(c === ' ' ? 'Space' : c, c);
    step('the text is modified', /•/.test(title()), title());
    tick();
    watch();
    const t0 = Date.now();
    await key('s', 's', 2);
    await sleep(700);
    step('nothing says it is saved while it is being written', /•/.test(title()) && !has(t('editor.saved', { name: 'a.txt' })) && text(FILE) === 'old', title());
    while (Date.now() - t0 < 12000 && /•/.test(title())) await sleep(50);
    const took = Date.now() - t0;
    step('saved when it is on the disk', text(FILE) === 'new old' && has(t('editor.saved', { name: 'a.txt' })) && took > 2500, `${took} ms`);
    step('the desktop never stood still', still < 700, `${still} ms`);
    // typed while it is being written: it isn't in the file, and the tab says so
    await key('1', '1');
    await key('s', 's', 2);
    await key('2', '2');
    await sleep(6000);
    step('what was typed meanwhile is unsaved', text(FILE) === 'new 1old' && /•/.test(title()), title());
    // logging out with a file being written
    watch();
    for (const d of ['.local', '.local/state', '.local/state/lordos']) { try { fs.mkdir(d); } catch (e) { /* there */ } }
    fs.write(UNSAVED, '2\n');
    fs.writeAsync(LAST, 'last words').catch(() => {});
    log('done');
    sdk.session?.quit ? sdk.session.quit() : lord.quit();
  };
  const second = async () => {
    step('the file being written at log out is whole', text(LAST) === 'last words', String(text(LAST)));
    await sleep(3000);
    step('what a session before could not save is told', has(t('shell.saves.lostTitle')));
    step('once', text(UNSAVED) === '');
    log('done');
  };
  (async () => {
    await sleep(2500);
    try { await (globalThis.SCENE_RESTART ? second() : first()); } catch (e) { log(`the scene ran missing (${e.message})`); log('done'); }
  })();
})();
