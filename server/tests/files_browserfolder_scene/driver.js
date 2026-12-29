// driver.js — goes after the theme bundle in tests/app_scene_headless.sh files_browserfolder_scene: Files won't put a browser's
// folder in the Trash nor rename it (what is inside tells the browser which programs to start) and says why, and what can be
// moved instead: the whole sentence on screen, not one line of it cut by the status bar, still there after the 4 s a message
// lasts, once however many times it is tried, and gone with its ✕. The profile inside does go to the Trash. Lines start with "APP-SCENE".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const ids = (label) => { const o = []; for (const [raw, s] of P.texts) { const id = P.parent.get(raw); if (s === label && id && box(id)) o.push(id); } return o; };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const key = (code, k, chr) => { globalThis.__lordKey(code, 1, k, chr, chr || k, 0); globalThis.__lordKey(code, 0, k, '', '', 0); };
  const click = async (id, wait = 900) => { const b = box(id), p = [b[0] + b[2] / 2, b[1] + b[3] / 2]; ev('move', id, ...p); ev('down', id, ...p); ev('up', id, ...p); await sleep(wait); };
  const shot = async (n, name) => {
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const there = (dir, name) => lord.fs.list(dir).some((e) => e.name === name);
  const open = async (path, w) => {
    for (const x of sdk.windows.get() || []) sdk.wm.close(x.id);
    await sleep(800);
    sdk.wm.open('files', { new: true, args: { path, view: 'list', nonce: Date.now() } });
    await sleep(2500);
    const win = (sdk.windows.get() || []).filter((x) => x.app === 'files' || String(x.id).startsWith('files')).pop();
    if (win) { sdk.wm.resize(win.id, w, 560); sdk.wm.center(win.id); sdk.wm.focus(win.id); }
    await sleep(1200);
  };
  (async () => {
    await sleep(2500);
    const C = `${lord.fs.home()}/.config`, WHY = sdk.errorText('fs.protectedBrowser');
    let n = 0;
    for (const w of [960, 620]) {
      await open(C, w);
      const name = ids('chromium').pop();
      await click(name);
      key(111, 'Delete', '');
      await sleep(700);
      step(`${w}: Files says why`, ids(WHY).length === 1 && there(C, 'chromium'));
      await sleep(4800);
      const at = ids(WHY)[0], b = at && box(at);
      step(`${w}: and it is still there, on as many lines as it needs`, !!b && b[3] > 20, b ? `${b[2]}x${b[3]}` : '');
      key(111, 'Delete', '');
      await sleep(700);
      step(`${w}: once, tried twice`, ids(WHY).length === 1);
      await shot(++n, `why-${w}`);
      const x = ids('✕').map((id) => [id, box(id)]).filter(([, q]) => b && Math.abs(q[1] + q[3] / 2 - b[1] - b[3] / 2) < 14).pop();
      if (x) await click(x[0]);
      step(`${w}: its ✕ puts it away`, !!x && !ids(WHY).length);
    }
    await open(`${C}/chromium`, 960);
    await click(ids('Default').pop());
    key(111, 'Delete', '');
    await sleep(1200);
    step('the profile inside goes to the Trash', !there(`${C}/chromium`, 'Default') && !ids(WHY).length);
    log('done');
  })();
})();
