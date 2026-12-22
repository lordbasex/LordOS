// driver.js — goes after the theme bundle in tests/app_scene_headless.sh flow_slideshow_mine_scene (GitHub #478): Flow
// with two of the person's own pictures (setup.sh) and the slideshow on Your pictures. Checks that Settings → Wallpaper
// offers the slideshow in Flow with Your pictures as a category, that the desktop draws one of the two copies through a
// "thumb:" source (decoded off the interface's thread), and that the next change brings the other one. Screenshots: the
// desktop with the first picture, Settings → Wallpaper's slideshow section, and the desktop after the change.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const textIds = (label) => { const o = []; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id) o.push(id); } return o; };
  let n = 0;
  const shot = async (name) => { n++; await sleep(800); const id = await sdk.media.screenshot('screenshots'); const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null; log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`); };
  const home = lord.fs.home();
  const ids = ['image:00000000000000a1', 'image:00000000000000b2'];
  const mine = () => [...P.srcs.values()].filter((s) => s && s.startsWith('thumb:') && s.includes(`${home}/.local/share/lordos/wallpapers/`));
  (async () => {
    await sleep(2500);
    sdk.settings.set({ wallpaperImages: ids });
    await sleep(800);
    sdk.settings.set(sdk.slideshowPatch(sdk.settings.get(), { on: true, category: 'mine', every: 60 }));
    await sleep(3500);
    const first = mine();
    step('the desktop draws one of your pictures through a thumb: source', first.length >= 1, first.join(' '));
    await shot('Flow, the slideshow on Your pictures');
    sdk.wm.open('settings', { args: { section: 'wallpaper' } });
    await sleep(3000);
    const w = (sdk.windows.get() || []).find((x) => x.app === 'settings');
    if (w) { sdk.wm.resize(w.id, 1000, 700); sdk.wm.center(w.id); }
    await sleep(1500);
    const sec = textIds(sdk.t('settings.slideshow.title'));
    step('Settings → Wallpaper offers the slideshow in Flow', sec.length > 0);
    const cat = textIds(sdk.t('settings.wallpaperCategory.mine'));
    step('Your pictures is named on the page', cat.length > 0);
    // the slideshow's section is at the page's bottom: scrolled into view for the picture
    try { const id = sec.find((x) => box(x)); if (id && lord.scrollIntoView) lord.scrollIntoView(id); } catch (e) { /* no scroll helper */ }
    await shot('Settings → Wallpaper in Flow');
    if (w) sdk.wm.close(w.id);
    // the next change: due a minute after it started; the scene waits for it
    const before = first[0] || '';
    let after = '';
    for (let i = 0; i < 80 && !after; i++) { await sleep(1000); after = mine().find((s) => s !== before) || ''; }
    step('the next change brings the other picture', !!after && after !== before, `${before} → ${after}`);
    // it is decoded up to 8 s before its change (PRELOAD_MS), then crossfades over 2.4 s
    await sleep(13000);
    await shot('Flow, after the change');
    log('done');
  })();
})();
