// driver.js — goes after the theme bundle in tests/app_scene_headless.sh backup_multirestore_scene (QA ws188): Backups
// restores several picked rows at once, in a real lord-server with the real backup thread (run it with SUDO_USER=scene:
// Backups start only with a session user). setup.sh leaves a backup whose qa/r has carpeta/dentro.txt and archivo-1.txt …
// archivo-3.txt, and only archivo-3.txt in the home's qa/r; in Backups → Backups the person opens
// qa → r, clicks carpeta, Ctrl+clicks archivo-1.txt and archivo-2.txt, and presses "Restore Selected (3)". All three must
// come back (the folder with its file) and the status must count 3 files. Lines start with "APP-SCENE" in the shell log.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const textId = (label) => { let best = null; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); const b = id && box(id); if (b && b[3] <= 60 && (!best || id > best)) best = id; } return best; };
  const shown = (label) => !!textId(label);
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const center = (id) => { const b = box(id); return [b[0] + b[2] / 2, b[1] + b[3] / 2]; };
  const press = (id) => { const p = center(id); ev('move', id, ...p); ev('down', id, ...p); ev('up', id, ...p); };
  const click = async (id, ctrl = false) => {
    if (!id) return;
    if (ctrl) globalThis.__lordKey(29, 1, 'Control', '', '', 2);
    press(id);
    if (ctrl) globalThis.__lordKey(29, 0, 'Control', '', '', 0);
    await sleep(700);
  };
  const open2 = async (id) => { if (!id) return; press(id); press(id); await sleep(1200); };
  const has = (p) => { try { return String(lord.fs.read(p, 'text')).trim(); } catch (e) { return `(${e.message})`; } };
  const T = (k, v) => sdk.t(k, v);
  (async () => {
    await sleep(2500);
    const H = lord.fs.home();
    let snaps = [];
    try { snaps = lord.backup.list() || []; } catch (e) { log(`list ${e.message}`); }
    step('the backup is listed', snaps.length === 1, JSON.stringify(snaps));
    step('the three items are not in the home', has(`${H}/qa/r/archivo-1.txt`).startsWith('(') && has(`${H}/qa/r/carpeta/dentro.txt`).startsWith('('));
    sdk.wm.open('backup', { new: true });
    await sleep(3000);
    const w = (sdk.windows.get() || []).filter((x) => x.app === 'backup' || String(x.id).startsWith('backup')).pop();
    if (w) { sdk.wm.resize(w.id, 980, 640); sdk.wm.center(w.id); sdk.wm.focus(w.id); }
    await sleep(1500);
    if (!shown('qa')) await click(textId(T('backup.tabSnapshots')));
    await open2(textId('qa'));
    step('a one-letter folder name is listed (json_quote kept no room for it)', shown('r'));
    await open2(textId('r'));
    step('the folder qa/r of the backup is shown', shown('archivo-3.txt') && shown('carpeta'));
    await click(textId('carpeta'));
    await click(textId('archivo-1.txt'), true);
    await click(textId('archivo-2.txt'), true);
    const label = T('backup.restoreSelected', { count: 3 });
    step('Restore names the three picked rows', shown(label), label);
    await click(textId(label));
    let rr = null;
    for (let i = 0; i < 40; i++) { await sleep(500); rr = lord.backup.status().restore; if (rr && rr.done) break; }
    step('the restore ended', !!rr?.done, JSON.stringify(rr));
    step('the folder is back with its file', has(`${H}/qa/r/carpeta/dentro.txt`) === 'carpeta/dentro.txt', has(`${H}/qa/r/carpeta/dentro.txt`));
    step('archivo-1.txt is back', has(`${H}/qa/r/archivo-1.txt`) === 'archivo-1.txt', has(`${H}/qa/r/archivo-1.txt`));
    step('archivo-2.txt is back', has(`${H}/qa/r/archivo-2.txt`) === 'archivo-2.txt', has(`${H}/qa/r/archivo-2.txt`));
    step('the status counts the three files', rr?.files === 3 && rr?.count === 3, `${rr?.files} files, ${rr?.count} items`);
    log('done');
  })();
})();
