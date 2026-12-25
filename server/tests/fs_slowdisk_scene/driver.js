// driver.js — goes after the theme bundle in tests/app_scene_headless.sh fs_slowdisk_scene (tests/fs_slowdisk_vm.sh runs it, in a
// throwaway virtual machine): how long the desktop stands still while lord.fs works on a slow stick a big file is being copied to.
// /media/$USER/slow is the stick and /var/tmp/fs-slow-big.bin the file. Each kind of call is made for ROUND seconds, first the
// calls that answer on lord-server's own thread and then their Async forms; a timer every 20 ms says how long that thread was away
// (`still`), and each call how long it took to answer (`call`). Lines start with "APP-SCENE" in the shell log.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const { fs } = sdk;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const D = `/media/${lord.system.info().user}/slow`, BIG = '/var/tmp/fs-slow-big.bin';
  // what fs_slowdisk_vm.sh asks for: which calls, which form (0 this thread, 1 Async) and how long each
  const set = (() => { try { return JSON.parse(fs.read('/var/tmp/fs-slow-scene.json')); } catch (e) { return {}; } })();
  const ROUND = set.round || 12000;
  let still = 0, last = 0, on = false;
  const tick = () => { const n = Date.now(); if (on && last && n - last - 20 > still) still = n - last - 20; last = n; setTimeout(tick, 20); };
  const PNG = `${fs.home()}/in.png`;
  let n = 0, blob = 0;
  const kinds = {
    write: [() => fs.write(`${D}/small.txt`, `text ${n}`), () => fs.writeAsync(`${D}/small.txt`, `text ${n}`)],
    mkdir: [() => fs.mkdir(`${D}/dir-${n}`), () => fs.mkdirAsync(`${D}/dir-${n}`)],
    rename: [() => fs.rename(`${D}/ren-${n - 1}`, `${D}/ren-${n}`), () => fs.renameAsync(`${D}/ren-${n - 1}`, `${D}/ren-${n}`)],
    stat: [() => fs.stat(`${D}/small.txt`), () => fs.statAsync(`${D}/small.txt`)],
    list: [() => fs.list(D), () => fs.listAsync(D)],
    read: [() => fs.read(`${D}/small.txt`), () => (fs.readAsync || fs.read)(`${D}/small.txt`)],
    empty: [() => fs.emptyTrash(), () => (fs.emptyTrashAsync || fs.emptyTrash)()],
    // the file that a helper fills (lord-media, lord-doc): sync, made on this thread by a call with its path
    picture: [() => { lord.media.edit('photos', PNG, `${D}/pic-${n}.png`, { format: 'png' }); return sleep(400); }, () => sdk.media.edit('photos', PNG, `${D}/pic-${n}.png`, { format: 'png' }).then((r) => { if (!r.ok) throw new Error(r.error); })],
    pdf: [() => { lord.doc.blobSave(blob, `${D}/doc-${n}.pdf`); }, () => sdk.saveBlob(blob, `${D}/doc-${n}.pdf`)],
    zip: [() => { const r = lord.doc.arcCreate([PNG], `${D}/zip-${n}.zip`); return sleep(400).then(() => lord.doc.close(r.sid)); }, () => sdk.archive.create([PNG], `${D}/zip-${n}.zip`)],
    open: [() => { const id = lord.media.image('photos', `${D}/look.png`); return sleep(300).then(() => sdk.media.close(id)); }, () => (sdk.media.imageAsync || ((a, f) => Promise.resolve(sdk.media.image(a, f))))('photos', `${D}/look.png`).then((id) => sleep(300).then(() => sdk.media.close(id)))],
    trash: [() => fs.trash(`${D}/dir-${n}`), () => fs.trashAsync(`${D}/dir-${n}`)],
  };
  // set.outside: another program copies (fs_slowdisk_vm.sh), as a browser or a terminal would: it doesn't keep its writes close
  // behind it on a stick, as LordOS's own copy does (fsops.c SLOW_AHEAD)
  const copying = () => set.outside || lord.fs.jobs().some((j) => !j.done);
  const copy = () => { if (set.outside) return; for (const j of lord.fs.jobs()) if (j.done) { if (j.failed) log(`copy: ${j.error}`); lord.fs.jobForget(j.id); } lord.fs.copy(BIG, `${D}/big-${Date.now()}.bin`, false); };
  const clean = async () => { for (const e of fs.list(D, { hidden: true })) if (/^big-/.test(e.name)) { fs.trash(`${D}/${e.name}`); } await (fs.emptyTrashAsync || fs.emptyTrash)(); };
  (async () => {
    await sleep(6000);
    await fs.writeAsync(`${D}/small.txt`, 'x');
    if (!fs.list(D).some((e) => e.name === 'ren-0')) fs.mkdir(`${D}/ren-0`);
    fs.write(PNG, new Uint8Array(globalThis.__exportPng).buffer);
    fs.write(`${D}/look.png`, new Uint8Array(globalThis.__exportPng).buffer);
    if (sdk.docAvailable()) blob = (await sdk.makeTextPdf({ text: 'hello '.repeat(400) })).blob;
    setTimeout(tick, 20);
    const want = (set.kinds && set.kinds.length ? set.kinds : null) || Object.keys(kinds);
    let ren = 0;
    for (const form of (set.forms || [0, 1])) {
      for (const k of want) {
        copy();
        await sleep(6000);
        let worst = 0, calls = 0, bad = '', sum = 0;
        still = 0; last = Date.now(); on = true;
        const t0 = Date.now();
        while (Date.now() - t0 < ROUND && copying()) {
          n = k === 'rename' ? ren + 1 : n + 1;
          if (k === 'trash' || k === 'empty') await fs.mkdirAsync(`${D}/dir-${n}`).catch(() => {});
          if (k === 'empty') await fs.trashAsync(`${D}/dir-${n}`).catch(() => {});
          const b = Date.now();
          try { await kinds[k][form](); if (k === 'rename') ren = n; } catch (e) { bad = e.message; }
          const ms = Date.now() - b;
          calls++; sum += ms;
          if (ms > worst) worst = ms;
          await sleep(150);
        }
        on = false;
        log(`${form ? 'async' : 'sync'} ${k}: still ${still} ms, call ${worst} ms at most, ${Math.round(sum / Math.max(1, calls))} on average, ${calls} calls${bad ? `, ${bad}` : ''}`);
        for (const j of lord.fs.jobs()) if (!j.done) lord.fs.jobCancel(j.id);
        while (!set.outside && copying()) await sleep(200);
        await clean().catch((e) => log(`clean: ${e.message}`));
      }
    }
    log('done');
  })().catch((e) => { log(`failed: ${e.message} missing`); log('done'); });
}());
