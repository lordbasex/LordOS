// driver.js — goes after the theme bundle in tests/app_scene_headless.sh menus_scene (a test tool, never shipped).
// (0.8.9.6.4) An app's menus in the theme given, one at a time: the Terminal's Shell, Edit, View, Profiles (with a
// submenu per profile tag, setup.sh), Window and Help, then the Text Editor's. The Window menu lists every open window
// by its title, and one window has a very long one (a browser tab's). For each menu: it opens, it is as wide as its rows
// need and never wider than the SDK's cap (MENU_MAX_W), every row's text and shortcut is inside it, and a label longer
// than the cap is cut with an ellipsis instead of stretching the menu. Profiles' first tag opens its submenu.
// Each menu keeps a screenshot. Lines start with "APP-SCENE" in the shell log; "missing" fails the scene.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const key = (code, name) => { globalThis.__lordKey(code, 1, name, '', '', 0); globalThis.__lordKey(code, 0, name, '', '', 0); };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const theme = sdk.runningTheme ? sdk.runningTheme().id : '?';
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(500);
    let ok = false;
    try {
      const id = await sdk.media.screenshot('screenshots');
      const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
      ok = !!(r && r.ok !== false);
    } catch (e) { log(`shot ${n} ${name} error ${e && e.message}`); }
    log(`shot ${n} ${name} ${ok ? 'saved' : 'failed'}`);
  };
  const find = (pick) => (sdk.windows.get() || []).find(pick);
  // the text nodes on screen now: raw id → [layout id, string, box]
  const shown = () => {
    const out = new Map();
    for (const [raw, s] of P.texts) { const id = P.parent.get(raw); const b = id && box(id); if (b) out.set(raw, [id, s, b]); }
    return out;
  };
  const chain = (id) => { const out = []; for (let x = id; x; x = P.parent.get(x)) out.push(x); return out; };
  // a menu's label in the bar: in the window's own strip (under its title) or in the top menu bar (Flow)
  const barLabel = (label, w) => {
    const f = sdk.wm.frame(sdk.wm.get(w.id) || w);
    let best = null;
    for (const [, [id, s, b]] of shown()) {
      if (s !== label) continue;
      const inStrip = b[0] >= f.x - 2 && b[0] <= f.x + f.w && b[1] >= f.y - 2 && b[1] <= f.y + 90;
      const inTopBar = b[1] < 40;
      // the strip's label: the one nearest the window's top edge (another window's strip may be below it)
      if (inStrip || inTopBar) { const score = inTopBar && theme === 'default' ? 1000 : inStrip ? 500 - Math.abs(b[1] - f.y) : 0; if (!best || score > best.score) best = { id, b, score }; }
    }
    return best;
  };
  const MAXW = sdk.MENU_MAX_W || 0;
  // a menu opened by a click on its label: the texts that came with it, and the box that holds them all (their nearest
  // common ancestor, the menu's panel or its scroller)
  const openMenu = async (label, w) => {
    const at = barLabel(label, w);
    if (!at) return null;
    const before = new Set(shown().keys());
    const target = P.parent.get(at.id) || at.id;
    const [cx, cy] = [at.b[0] + at.b[2] / 2, at.b[1] + at.b[3] / 2];
    ev('move', target, cx, cy); ev('down', target, cx, cy); ev('up', target, cx, cy);
    await sleep(700);
    // the menu's rows: what came with it below its label (not a tooltip elsewhere)
    const fresh = [...shown()].filter(([raw, v]) => !before.has(raw) && v[2][1] >= at.b[1] + at.b[3] - 2).map(([, v]) => v);
    if (!fresh.length) {
      // nothing laid out: say what came (texts with an empty box: a menu collapsed to nothing)
      const raw = [...P.texts].filter(([r]) => !before.has(r)).slice(0, 6).map(([r, s]) => { const id = P.parent.get(r); let l = null; try { l = id && lord.getLayout(id); } catch (e) { /* gone */ } return `${s}@${l ? l.map(Math.round).join(',') : '-'}`; });
      log(`STATE ${label}: no menu rows laid out; new texts ${raw.join(' | ') || 'none'}`);
      return { texts: [], panel: null };
    }
    // the menu's panel: the node holding the most of them, the innermost such (not the layer around it; a clock that
    // ticked elsewhere is left out)
    const count = new Map(), depth = new Map();
    for (const [id] of fresh) chain(id).forEach((x, i) => { count.set(x, (count.get(x) || 0) + 1); depth.set(x, Math.min(depth.get(x) ?? 99, i)); });
    let best = null;
    const most = Math.max(...count.values());
    for (const [x, c] of count) { const b = box(x); if (b && b[2] > 4 && c >= most * 0.7 && (!best || b[2] * b[3] < best.b[2] * best.b[3])) best = { x, c, b }; }
    if (!best) return { texts: fresh, panel: null };
    const texts = fresh.filter(([id]) => chain(id).includes(best.x));
    const rest = fresh.filter(([id]) => !chain(id).includes(best.x));
    if (rest.length) log(`STATE ${label}: left out ${rest.map(([, s2, b]) => `${s2}@${b.map(Math.round).join(',')}`).join(' | ')}`);
    return { texts, panel: best.b };
  };
  const checkMenu = (name, m, { long = false } = {}) => {
    if (!m || !m.panel) { step(`${name}: opens`, false); return; }
    const [x, y, wd, h] = m.panel.map(Math.round);
    log(`STATE ${theme} ${name} panel ${x},${y} ${wd}x${h} rows ${m.texts.length}`);
    step(`${name}: opens as a menu, not a thin strip`, wd >= 150 && h >= 40, `${wd}x${h}`);
    if (MAXW) step(`${name}: no wider than the cap`, wd <= MAXW + 2, `${wd} > ${MAXW}`);
    // submenus open beside their row: the Profiles menu (16 tags) and the Window menu fit the display, no full-height
    // column of flattened rows
    if (/Profiles|Window/.test(name)) step(`${name}: fits the display (submenus beside, not flattened)`, h <= lord.screen.height - 40, `${h} of ${lord.screen.height}`);
    const out = m.texts.filter(([, , b]) => b[0] < x - 1 || b[0] + b[2] > x + wd + 1);
    step(`${name}: every label and shortcut inside the menu`, !out.length, out.map(([, s, b]) => `${s}@${Math.round(b[0])}+${Math.round(b[2])}`).join(' | '));
    // a long title is cut, never stretching the menu
    const cut = m.texts.filter(([, s, b]) => lord.measureText(String(s), 11, 400) > b[2] + 2).map(([, s]) => s.slice(0, 24));
    if (long) step(`${name}: the long window title is cut with an ellipsis`, cut.length >= 1, `cut ${cut.length}`);
    else log(`STATE ${name} cut labels: ${cut.join(' | ') || 'none'}`);
  };
  const LONG = 'GitHub - lordbasex/LordOS: LordOS — a free, fast and secure GNU/Linux distribution with its own desktop, display server and apps · GitHub - Google Chrome';
  (async () => {
    try {
      await sleep(3500);
      log(`STATE theme ${theme} cap ${MAXW} screen ${lord.screen.width}x${lord.screen.height} dir ${sdk.direction()}`);
      // a window with a very long title for the Window menu (the Text Editor, renamed like a browser tab)
      sdk.wm.open('editor');
      const ed = (x) => x.app === 'editor';
      for (let i = 0; i < 30 && !find(ed); i++) await sleep(250);
      await sleep(1200);
      const e = find(ed);
      if (e) { sdk.wm.setFrame(e.id, { x: 100, y: Math.round(lord.screen.height * 0.45), w: 700, h: Math.round(lord.screen.height * 0.45) }); }
      sdk.wm.open('terminal');
      const term = (x) => x.app === 'terminal' && !x.instance && !String(x.id).includes('#');
      for (let i = 0; i < 30 && !find(term); i++) await sleep(250);
      await sleep(1500);
      let w = find(term);
      step('open terminal', !!w);
      if (!w) { log('done'); return; }
      sdk.wm.setFrame(w.id, { x: Math.round(lord.screen.width * 0.18), y: Math.round(lord.screen.height * 0.12), w: Math.round(lord.screen.width * 0.6), h: Math.round(lord.screen.height * 0.3) });
      if (e) sdk.wm.setTitle(e.id, LONG);
      sdk.wm.focus(w.id);
      await sleep(1200);
      await shot('terminal');
      const run = async (win, appName, extraLabels) => {
        const menus = (sdk.appMenus.get()[win.id] || []).map((m) => m.label);
        const labels = [...menus, ...extraLabels];
        log(`STATE ${appName} menus ${labels.join(' | ')}`);
        for (const label of labels) {
          if (e && label === sdk.t('shell.menu.window')) sdk.wm.setTitle(e.id, LONG);   // the editor names its window on its own
          const m = await openMenu(label, win);
          const isWindow = label === sdk.t('shell.menu.window');
          checkMenu(`${appName} ${label}`, m, { long: isWindow });
          await shot(`${appName}-${label}`);
          // Profiles: the first tag's submenu, opened by hovering its row
          if (label === sdk.t('terminal.menu.profiles') && m && m.texts.length) {
            const tag = m.texts.find(([, s]) => /^Group B/.test(s));
            step(`${appName} ${label}: a submenu row per tag`, !!tag);
            if (tag) {
              const row = P.parent.get(tag[0]) || tag[0];
              const b = tag[2];
              const before = new Set(shown().keys());
              ev('move', row, b[0] + 4, b[1] + b[3] / 2); ev('move', tag[0], b[0] + 6, b[1] + b[3] / 2);
              await sleep(900);
              const sub = [...shown()].filter(([raw]) => !before.has(raw)).map(([, v]) => v[1]);
              step(`${appName} ${label}: the tag opens its submenu`, sub.some((s) => /server-|replica/.test(s)), sub.join(' | '));
              await shot(`${appName}-${label}-submenu`);
            }
          }
          key(1, 'Escape'); await sleep(200);
          key(1, 'Escape'); await sleep(400);
        }
      };
      await run(w, 'terminal', [sdk.t('shell.menu.window'), sdk.t('shell.menu.help')]);
      const e2 = find(ed);
      if (e2) {
        sdk.wm.focus(e2.id);
        await sleep(1000);
        await run(e2, 'editor', [sdk.t('shell.menu.window')]);
      }
    } catch (err) {
      log(`error missing (${err && err.message})`);
    }
    log('done');
  })();
})();
