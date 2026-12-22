// driver.js — goes after the theme bundle in tests/app_scene_headless.sh settings_motion_add_scene (GitHub #468): Settings →
// Wallpaper → Moving wallpapers → "Add video…" opens the file dialog over the window, in sight. It was drawn inside its
// section, thousands of pixels down the scrolled page, and the button seemed to do nothing. Screenshot: the dialog.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const textIds = (label) => { const o = []; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id) o.push(id); } return o; };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  let n = 0;
  const shot = async (name) => { n++; await sleep(600); const id = await sdk.media.screenshot('screenshots'); const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null; log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`); };
  (async () => {
    await sleep(2500);
    sdk.wm.open('settings', { args: { section: 'wallpaper' } });
    await sleep(2500);
    const w = (sdk.windows.get() || []).find((x) => x.app === 'settings');
    if (w) { sdk.wm.resize(w.id, 1000, 700); sdk.wm.center(w.id); }
    await sleep(2500);
    const add = textIds(sdk.t('settings.motion.add')).find((id) => box(id));
    step('"Add video…" is there', !!add);
    if (!add) { log('done'); return; }
    const b = box(add), x = b[0] + b[2] / 2, y = b[1] + b[3] / 2;
    ev('move', add, x, y); ev('down', add, x, y); ev('up', add, x, y);
    await sleep(2000);
    const f = sdk.wm.frame(sdk.wm.get(w.id)) || w;
    const inside = (r) => r && r[0] >= f.x && r[1] >= f.y && r[0] + r[2] <= f.x + f.w && r[1] + r[3] <= f.y + f.h;
    const open = textIds(sdk.t('files.favorites')).map(box).filter(Boolean);   // the dialog's sidebar
    step('the file dialog shows inside the window', open.length > 0 && open.every(inside), JSON.stringify(open));
    await shot('the file dialog');
    log('done');
  })();
})();
