// driver.js — goes after the theme bundle in tests/files_deadshare.sh (GitHub #698): Files on a share whose computer went to
// sleep without closing anything (tests/stuckfs.c: /media/$USER/Images, asleep while /media/$USER/asleep is there), in the
// steps of the report: the share, a folder of this computer, the other one asleep, the share again. A timer every 20 ms says
// how long the desktop stood still. Lines start with "APP-SCENE" in the shell log.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const { fs } = sdk;
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const textId = (label) => { let best = null; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); const b = id && box(id); if (b && b[3] <= 40 && (!best || id > best)) best = id; } return best; };
  const click = (label) => { const id = textId(label); if (!id) return false; const b = box(id), p = [b[0] + b[2] / 2, b[1] + b[3] / 2]; for (const t of ['move', 'down', 'up']) globalThis.__lordEvent(t, id, ...p, 0); return true; };
  const M = `/media/${lord.system.info().user}/Images`, CTL = `${M.slice(0, M.lastIndexOf('/'))}/asleep`;
  let still = 0, last = 0;
  const tick = () => { const n = Date.now(); if (last && n - last - 20 > still) still = n - last - 20; last = n; setTimeout(tick, 20); };
  const measure = async (what, ms, fn) => { still = 0; const r = fn(); await sleep(ms); step(`${what}: the desktop never stops`, still < 300, `stood still ${still} ms`); return r; };
  let n = 0;
  const shot = async (name) => {
    n++;
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  (async () => {
    await sleep(3000);
    setTimeout(tick, 20);
    sdk.wm.open('files', { new: true, args: { path: fs.home(), nonce: Date.now() } });
    await sleep(2500);
    log(`share in the sidebar: ${!!textId('Images')}`);
    click('Images');
    await sleep(4000);
    await shot('share');
    step('the share is browsed', !!textId('pic-1.png'));
    step('a folder of this computer', click('Home'));
    await sleep(5000);
    fs.write(CTL, '12000');
    await sleep(1500);
    await measure('the share again, its computer asleep', 4000, () => click('Images'));
    log('done');
  })();
})();
