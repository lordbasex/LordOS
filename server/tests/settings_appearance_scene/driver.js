// driver.js — goes after the theme bundle in tests/app_scene_headless.sh settings_appearance_scene (0.8.9.6.3): Settings →
// Appearance's gallery with the styles catalog. The hero (★ Official, In use, the Preview control, the theme's wallpaper,
// Style Settings), the filters with counts, Install from a File's panel, the categories as stacks and a category's
// grid, a community style picked into the bar under the page (Install) with the hero still the style in use (#587), and its page with the four tabs; then (0.8.9.6.3) the same
// style installed, whose General and Windows tabs show only what its theme.json "supports" lists. Screenshots of each;
// run it in Flow and Classic, and in Arabic for right to left. Lines start with "APP-SCENE".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const textId = (label) => { for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) return id; } return null; };
  const startsId = (pre) => { for (const [raw, s] of P.texts) if (s.startsWith(pre)) { const id = P.parent.get(raw); if (id && box(id)) return id; } return null; };
  // the newest node with that start (a page shown again has new nodes; the old ones may keep their last layout)
  const lastTextId = (label) => { let out = null; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) out = id; } return out; };
  const lastStartsId = (pre) => { let out = null; for (const [raw, s] of P.texts) if (s.startsWith(pre)) { const id = P.parent.get(raw); if (id && box(id)) out = id; } return out; };
  const shownTexts = () => { const out = []; for (const [raw, s] of P.texts) { const id = P.parent.get(raw); if (id && box(id)) out.push(s); } return out; };
  const has = (s) => shownTexts().includes(s);
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const click = (id) => { const b = box(id); const x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); };
  const hover = (id) => { const b = box(id); ev('move', id, b[0] + b[2] / 2, b[1] + b[3] / 2); };
  const wheel = async (id, dy, n = 20) => { const b = box(id); if (!b) return; for (let i = 0; i < n; i++) { ev('wheel', id, b[0] + 5, b[1] + 5, dy); await sleep(30); } };
  const t = (k, v) => sdk.t(`settings.${k}`, v);
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(900);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  (async () => {
    await sleep(2500);
    sdk.wm.open('settings', { args: { section: 'appearance' } });
    await sleep(2500);
    const w = (sdk.windows.get() || []).find((x) => x.app === 'settings');
    if (w) { sdk.wm.resize(w.id, 1500, 1010); sdk.wm.center(w.id); }
    await sleep(2000);
    const cur = sdk.themes.info();
    step('the hero: the style in use', !!cur && has(cur.name) && has(t('style.inUse')), cur && cur.name);
    step('the hero: ★ Official', has(t('appearance.official')));
    step('the hero: the Preview control (Dark / Light), not the Mode', has(t('appearance.viewLabel')) && has(t('appearance.viewDark')) && has(t('appearance.viewLight'))
      && !has(t('appearance.mode.auto')));
    const modeBefore = sdk.settings.get().mode;
    step('the hero: the theme\'s wallpaper', shownTexts().some((s) => s.startsWith(t('appearance.themeWallpaper', { name: '' }).trim().split(' ')[0])));
    step('the hero: Style Settings', shownTexts().some((s) => s.includes(t('appearance.styleSettings'))));
    step('the filters with counts', has(t('appearance.filterCount', { label: t('style.filter.all'), count: 6 })) && has(t('appearance.filterCount', { label: t('style.filter.community'), count: 2 })));
    step('the categories', has(t('appearance.categories')) && has(t('appearance.category.official')) && has(t('appearance.category.anime')));
    step('the catalog was asked for when the page opened', P.refreshes >= 1, String(P.refreshes));
    await shot('home');
    // the hero's preview in Light: only the pictures, never the system's mode
    const light = textId(t('appearance.viewLight'));
    if (light) { click(light); await sleep(600); }
    step('Preview: Light keeps the mode', !!light && sdk.settings.get().mode === modeBefore, String(sdk.settings.get().mode));
    await shot('hero-light');
    const dark = textId(t('appearance.viewDark'));
    if (dark) { click(dark); await sleep(400); }
    // Install from a File… opens the drop/choose panel
    const inst = startsId('⇪');
    step('Install from a File…', !!inst);
    if (inst) { click(inst); await sleep(800); }
    step('the panel: drop or choose, what is checked', has(t('appearance.drop.title')) && has(t('appearance.drop.choose')) && has(t('appearance.drop.before')));
    await shot('install-panel');
    const cancel = textId(t('appearance.drop.cancel'));
    if (cancel) { click(cancel); await sleep(500); }
    // the categories fan out under the pointer
    const anime = textId(t('appearance.category.anime'));
    if (anime) { hover(anime); await sleep(500); }
    await shot('category-hover');
    // a category's grid: Minimal (Celeste needs LordOS 0.8.9.6.3, so a development build of 0.8.9.6.2 shows it blocked;
    // Meridian can be installed)
    if (anime) { ev('move', anime, 0, 0); await sleep(300); }
    const minimal = textId(t('appearance.category.minimal'));
    if (minimal) { click(minimal); await sleep(1200); }
    step('a category\'s page: its blurb and the way back', has(t('appearance.blurb.minimal')) && has(t('appearance.allCategories')));
    const card = textId('Meridian');
    step('Meridian\'s card with Install, Celeste\'s with what it needs', !!card && has(t('appearance.install')) && !!textId('Celeste'));
    if (card) { hover(card); await sleep(600); }
    await shot('category-minimal');
    // a click picks it into the bar under the page (the card only lifts under the pointer: no label over its picture, GitHub #530)
    if (card) click(card);
    await sleep(800);
    // (the hero's column: two up from the Preview label)
    let col = textId(t('appearance.viewLabel'));
    for (let i = 0; i < 2 && col; i++) col = P.parent.get(col);
    const inHero = (name) => { for (const [raw, s] of P.texts) if (s === name) for (let x = raw, i = 0; x && i < 64; x = P.parent.get(x), i++) if (x === col) return true; return false; };
    step('the hero stays the style in use (#587)', !!col && !!cur && inHero(cur.name) && !inHero('Meridian'));
    step('Meridian in the bar: Community, Not installed, Install', has(t('appearance.communityBadge')) && has(t('appearance.notInstalled')) && has(t('appearance.install')));
    await shot('bar-meridian');
    // the bar's Install, the lowest one (an unpicked community card keeps its own, #530)
    const installs = []; for (const [raw, s] of P.texts) if (s === t('appearance.install')) { const id = P.parent.get(raw); if (id && box(id)) installs.push(id); }
    const install = installs.sort((a, b) => box(b)[1] - box(a)[1])[0] || null;
    if (install) { click(install); await sleep(600); }
    step('Install asks lord-server with the id only', P.installs.includes('meridian'), P.installs.join(','));
    // Style Settings: the style's page and its tabs
    const settingsBtn = lastStartsId('⚙');
    if (settingsBtn) { click(settingsBtn); await sleep(1200); }
    // not installed: its theme.json isn't here, so only the settings every style follows (sdk/thememeta.js themeSupports)
    const undeclared = t('appearance.hiddenUndeclared', { name: 'Meridian' });
    step('the page: General with Mode only, and why', has(t('appearance.tab.general')) && has(t('appearance.mode.auto')) && !has(sdk.t('shell.cc.accent'))
      && !has(t('effects')) && has(undeclared) && has(t('appearance.systemWide')));
    await shot('ficha-general');
    const winTab = textId(t('appearance.tab.windows'));
    if (winTab) { click(winTab); await sleep(900); }
    step('the page: Windows without the generic rows, and why', has(t('windows.title')) && !has(t('dock.windows.size')) && has(t('dock.drag.label')) && has(undeclared));
    await shot('ficha-windows');
    const own = textId(t('appearance.tab.own', { name: 'Meridian' }));
    if (own) { click(own); await sleep(900); }
    step('the page: its own options (not installed yet)', has(t('appearance.ownNotInstalled', { name: 'Meridian' })));
    const about = textId(t('appearance.tab.about'));
    if (about) { click(about); await sleep(900); }
    step('the page: About with the repository and isolated', has(t('appearance.about.repo')) && has('LordOS-themes-community') && has(t('appearance.about.isolated')));
    await shot('ficha-about');
    // installed: its theme.json "supports" (transparency, windowButtonSide, windowMenuTiling, browserTabs)
    // (the page re-reads the list when it renders: back to the hero, then Style Settings again)
    P.meridianInstalled = true;
    const back1 = textId(t('appearance.back'));
    if (back1) { click(back1); await sleep(1500); }
    const again = lastStartsId('⚙');
    if (again) { click(again); await sleep(1500); }
    // (the page opens on General; the sidebar has a "General" too, so no click)
    const some = t('appearance.hiddenSome', { name: 'Meridian' });
    step('installed Meridian: General has Transparency, no accent, and why', has(t('effects')) && !has(sdk.t('shell.cc.accent')) && has(some));
    await shot('meridian-general');
    const win2 = lastTextId(t('appearance.tab.windows'));
    if (win2) { click(win2); await sleep(900); }
    step('installed Meridian: Windows has the side, tiling and browsers, no button size', !has(t('dock.windows.sizes.large')) && has(t('dock.tiling.label'))
      && has(t('browserTabs.label')) && has(t('dock.drag.label')) && has(t('dock.windows.buttons')) && has(t('dock.windows.right')) && has(some));
    await shot('meridian-windows');
    // back, with the picked style one that couldn't start: the bar says so, with Report and Try Again (#587: the panel at
    // the top is the style in use's)
    P.meridianFailed = true;
    const back = textId(t('appearance.back'));
    if (back) { click(back); await sleep(900); }
    step('a picked style that couldn\'t start: said in the bar', !!cur && has(t('style.failed', { name: cur.name })) && has(t('style.report')) && has(t('style.retry')));
    await shot('bar-failed');
    if (cur) {
      sdk.wm.open('settings', { args: { section: 'appearance', nonce: 2 } });
      await sleep(900);
    }
    // (0.8.9.6.3) Window buttons Left / Right for the style in use, remembered per style: Desktop & Dock → Title bars
    // (the same row as Style settings → Windows); the Settings window's own title bar moves with it
    if (cur) {
      sdk.wm.open('settings', { args: { section: 'dock', nonce: 3 } });
      await sleep(1500);
      const theirs = sdk.themes.info();
      const own = theirs && theirs.windowButtonsDefault;
      step(`Title bars: ${cur.name}'s own side is ${own}`, has(t('dock.windows.buttons')) && (own === 'left' || own === 'right'));
      await shot(`side-${own}`);
      const other = own === 'left' ? 'right' : 'left';
      const btn = lastTextId(t(`dock.windows.${other}`));
      if (btn) { click(btn); await sleep(1200); }
      const saved = (sdk.settings.get().windowButtonsByTheme || {})[cur.id];
      step(`Title bars: ${other} is kept for ${cur.name} only`, saved === other && Object.keys(sdk.settings.get().windowButtonsByTheme || {}).length === 1, String(saved));
      await shot(`side-${other}`);
    }
    log('done');
  })();
})();
