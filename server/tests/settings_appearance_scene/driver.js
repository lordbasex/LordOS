// driver.js — goes after the theme bundle in tests/app_scene_headless.sh settings_appearance_scene (0.8.9.6.3): Settings →
// Appearance's gallery with the styles catalog. The hero (★ Official, In use, the Mode control, the theme's wallpaper,
// Style Settings), the filters with counts, Install from a File's panel, the categories as stacks and a category's
// grid, a community style selected into the hero (Install), and its page with the four tabs. Screenshots of each; run
// it in Flow and Classic, and in Arabic for right to left. Lines start with "APP-SCENE".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const textId = (label) => { for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) return id; } return null; };
  const startsId = (pre) => { for (const [raw, s] of P.texts) if (s.startsWith(pre)) { const id = P.parent.get(raw); if (id && box(id)) return id; } return null; };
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
    step('the hero: the Mode control', has(t('appearance.mode.split')) && has(t('appearance.mode.auto')));
    step('the hero: the theme\'s wallpaper', shownTexts().some((s) => s.startsWith(t('appearance.themeWallpaper', { name: '' }).trim().split(' ')[0])));
    step('the hero: Style Settings', shownTexts().some((s) => s.includes(t('appearance.styleSettings'))));
    step('the filters with counts', has(t('appearance.filterCount', { label: t('style.filter.all'), count: 6 })) && has(t('appearance.filterCount', { label: t('style.filter.community'), count: 2 })));
    step('the categories', has(t('appearance.categories')) && has(t('appearance.category.official')) && has(t('appearance.category.anime')));
    step('the catalog was asked for when the page opened', P.refreshes >= 1, String(P.refreshes));
    await shot('home');
    // the hero's preview in Light only
    const light = textId(t('light'));
    if (light) { click(light); await sleep(600); }
    await shot('hero-light');
    const split = textId(t('appearance.mode.split'));
    if (split) click(split);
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
    step('the card lifts and says See How It Looks', has(t('appearance.seeHow')));
    await shot('category-minimal');
    // a click selects it into the hero
    const pic = card ? P.parent.get(card) : null;
    const target = textId(t('appearance.seeHow')) || card;
    if (target) click(target);
    await sleep(800);
    step('Meridian in the hero: Community, Not installed, Install', has(t('appearance.communityBadge')) && has(t('appearance.notInstalled')) && has(t('appearance.install')));
    await shot('hero-meridian');
    const install = textId(t('appearance.install'));
    if (install) { click(install); await sleep(600); }
    step('Install asks lord-server with the id only', P.installs.includes('meridian'), P.installs.join(','));
    // Style Settings: the style's page and its tabs
    const settingsBtn = startsId('⚙');
    if (settingsBtn) { click(settingsBtn); await sleep(1200); }
    step('the page: General with Mode, accent, transparency', has(t('appearance.tab.general')) && has(sdk.t('shell.cc.accent')) && has(t('effects')) && has(t('appearance.systemWide')));
    await shot('ficha-general');
    const winTab = textId(t('appearance.tab.windows'));
    if (winTab) { click(winTab); await sleep(900); }
    step('the page: Windows', has(t('windows.title')));
    await shot('ficha-windows');
    const own = textId(t('appearance.tab.own', { name: 'Meridian' }));
    if (own) { click(own); await sleep(900); }
    step('the page: its own options (not installed yet)', has(t('appearance.ownNotInstalled', { name: 'Meridian' })));
    const about = textId(t('appearance.tab.about'));
    if (about) { click(about); await sleep(900); }
    step('the page: About with the repository and isolated', has(t('appearance.about.repo')) && has('LordOS-themes-community') && has(t('appearance.about.isolated')));
    await shot('ficha-about');
    // back, and the page of the style in use
    const back = textId(t('appearance.back'));
    if (back) { click(back); await sleep(900); }
    if (cur) {
      sdk.wm.open('settings', { args: { section: 'appearance', nonce: 2 } });
      await sleep(900);
    }
    log('done');
  })();
})();
