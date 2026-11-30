// driver.js — goes after the theme bundle in tests/app_scene_headless.sh files_sidebar_headless_scene (#303): Files'
// sidebar and folder icons in a real lord-server: the home folder in the icon, list and column views (the special
// folders with their glyphs), the sidebar's order, the right click on a Favorite (Remove from Sidebar), the Trash's
// quick menu and Files → Settings → Sidebar. Screenshots of each. Lines start with "APP-SCENE" in the shell log.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  // the sidebar's row of a label (the leftmost: the icon view may show the same name)
  const sideId = (label) => { let best = null; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); const b = id && box(id); if (b && b[3] <= 60 && (!best || b[0] < box(best)[0])) best = id; } return best; };
  const textId = (label) => { let best = null; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); const b = id && box(id); if (b && b[3] <= 60 && (!best || id > best)) best = id; } return best; };
  const shown = (label) => !!textId(label);
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const center = (id) => { const b = box(id); return [b[0] + b[2] / 2, b[1] + b[3] / 2]; };
  const click = async (id, b = 0) => { if (!id) return; const p = center(id); ev('move', id, ...p); ev('down', id, ...p, b); ev('up', id, ...p, b); await sleep(900); };
  const key = async (code, k) => { globalThis.__lordKey(code, 1, k, '', '', 0); await sleep(30); globalThis.__lordKey(code, 0, k, '', '', 0); await sleep(500); };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(700);
    const id = await sdk.media.screenshot('screenshots');
    // saved in a hidden folder while the scene runs (the home folder is what is shown), moved out at the end
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/.shots/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const shotsOut = () => { for (let k = 1; k <= n; k++) { try { lord.fs.rename(`${lord.fs.home()}/.shots/shot-${k}.png`, `${lord.fs.home()}/shot-${k}.png`); } catch (e) { log(`shot ${k} not moved: ${e.message}`); } } };
  const files = () => (sdk.windows.get() || []).filter((w) => w.app === 'files' || String(w.id).startsWith('files'));
  const open = async (args) => {
    for (const x of sdk.windows.get() || []) sdk.wm.close(x.id);
    await sleep(800);
    sdk.wm.open('files', { new: true, args: { nonce: Date.now(), ...args } });
    await sleep(2500);
    const w = files().pop();
    if (w) { sdk.wm.resize(w.id, 1040, 640); sdk.wm.center(w.id); sdk.wm.focus(w.id); }
    await sleep(1800);
    return w;
  };
  const T = (k, v) => sdk.t(k, v);
  (async () => {
    await sleep(2500);
    await open({ path: '~', view: 'icons' });
    step('the sidebar shows Home among the Favorites', shown(T('files.place.home')) && shown(T('files.favorites')));
    await shot('home-icons');
    await open({ path: '~', view: 'list' });
    await shot('home-list');
    await open({ path: '~', view: 'columns' });
    await shot('home-columns');
    await open({ path: '~', view: 'icons' });
    await click(sideId(T('files.place.documents')), 2);
    step('a built-in Favorite offers Remove from Sidebar', shown(T('files.side.remove')));
    await shot('favorite-menu');
    await key(1, 'Escape');
    await click(sideId(T('files.place.trash')), 2);
    await sleep(800);
    step('the Trash has its quick menu', shown(T('files.trash.emptyAsk')) && shown(T('files.trash.restoreAll')));
    await shot('trash-menu');
    await key(1, 'Escape');
    // Files → Settings → Sidebar
    globalThis.__lordKey(29, 1, 'Control', '', '', 2); globalThis.__lordKey(51, 1, ',', ',', ',', 2); await sleep(30);
    globalThis.__lordKey(51, 0, ',', '', '', 2); globalThis.__lordKey(29, 0, 'Control', '', '', 0); await sleep(900);
    await click(textId(T('files.settings.sidebar')));
    step('Settings → Sidebar lists the items with switches', shown(T('files.settings.sidebarReset')));
    await shot('settings-sidebar');
    shotsOut();
    await sleep(500);
    log('done');
  })();
})();
