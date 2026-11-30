// driver.js — goes after the theme bundle in tests/app_scene_headless.sh clipboard_item_scene (GitHub #288): the
// clipboard history's icon by the clock, in any official theme (run it with default, classic, workspaces and luna).
// Checks that the icon is not there by default, shows once Settings → Clipboard turns it on, opens the quick panel
// next to itself on a click (under a top bar, above a bottom taskbar), shows its menu on a right click (Open Full
// History, Clear History…, Clipboard Settings…), asks before clearing, and carries a dot when the history is not saved.
// Screenshots: the icon, the quick panel, the menu, the dot. Lines start with "APP-SCENE" in the shell log.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const shownText = (label) => { for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) return id; } return null; };
  const boards = () => [...P.styles].filter(([id, s]) => s.borderRadius === 2.5 && s.width === 12 && s.height === 14 && box(id)).map(([id]) => id);
  const up = (id, k) => { let x = id; for (let i = 0; i < k && x; i++) x = P.parent.get(x); return x; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const press = async (id, b = 0) => { const r = box(id); const [x, y] = [r[0] + r[2] / 2, r[1] + r[3] / 2]; ev('move', id, x, y); ev('down', id, x, y, b); ev('up', id, x, y, b); await sleep(500); };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(600);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  (async () => {
    await sleep(3000);
    sdk.clipboard.set('a line copied earlier');
    sdk.clipboard.set('https://lordos.org');
    sdk.clipboard.set('#5e5ce6');
    await sleep(300);
    step('off by default: no icon', boards().length === 0);
    // Settings → Clipboard → Show the clipboard in the menu bar (the same key as Desktop & Dock → Menu Bar)
    sdk.settings.set(sdk.menuBarPatch(sdk.settings.get(), 'clipboard', true));
    await sleep(800);
    const b = boards()[0];
    step('turned on: the icon shows', !!b);
    if (!b) { log('done'); return; }
    const btn = up(b, 2), ib = box(btn);
    log(`icon at ${ib.map(Math.round).join(',')}`);
    const dots = () => [...P.styles].filter(([id, s]) => s.width === 7 && s.height === 7 && s.borderRadius === 4 && box(id) && boards().some((b) => P.parent.get(P.parent.get(b)) === P.parent.get(id))).length;
    step('history saved: no dot', dots() === 0);
    await shot('icon');
    // a click: the quick panel, next to the icon
    await press(btn);
    const title = shownText(sdk.t('shell.clipboard.title'));
    step('a click opens the quick panel', sdk.clipboardPanel ? sdk.clipboardPanel.get() === 'quick' : !!title);
    const tb = title ? box(title) : null;
    const top = ib[1] + ib[3] / 2 < lord.screen.height / 2;
    if (tb) step(top ? 'it opens under the icon' : 'it opens above the icon', top ? tb[1] > ib[1] + ib[3] && tb[1] < ib[1] + ib[3] + 60 : tb[1] < ib[1] - 40,
      `title at ${tb.map(Math.round).join(',')}`);
    step('and shows the history', !!shownText('https://lordos.org'));
    await shot('quick-panel');
    globalThis.__lordKey(1, 1, 'Escape', '', 'escape', 0); globalThis.__lordKey(1, 0, 'Escape', '', '', 0);
    await sleep(500);
    // a right click: the menu
    await press(btn, 2);
    const full = shownText(sdk.t('shell.clipboard.item.openFull')), clear = shownText(sdk.t('shell.clipboard.item.clear')), conf = shownText(sdk.t('shell.clipboard.item.settings'));
    step('a right click shows the menu', !!full && !!clear && !!conf);
    await shot('menu');
    if (clear) {
      await press(clear);
      step('Clear History… asks first', !!shownText(sdk.t('shell.clipboard.item.clearAsk')));
      await shot('clear-ask');
      const cancel = shownText(sdk.t('shell.clipboard.item.cancel'));
      if (cancel) await press(cancel);
      step('Cancel keeps the history', sdk.clipboardHistory.get().length >= 3, String(sdk.clipboardHistory.get().length));
    }
    // the history kept in memory only: the dot
    sdk.settings.set({ clipboard: { ...(sdk.settings.get().clipboard || {}), save: false } });
    await sleep(800);
    step('history not saved: a dot on the icon', dots() === 1);
    await shot('not-saved-dot');
    sdk.settings.set(sdk.menuBarPatch(sdk.settings.get(), 'clipboard', false));
    await sleep(800);
    step('turned off: the icon goes', boards().length === 0);
    log('done');
  })();
})();
