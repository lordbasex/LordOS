// driver.js — goes after the theme bundle in tests/app_scene_headless.sh desk_icons_flow_scene (run it with the default
// theme, Lord Flow, in a left-to-right and a right-to-left language): Lord Flow draws the desktop icons
// (sdk/deskicons.jsx) itself. Checks: the theme's default (on, theme.json), the Desktop folder's files are drawn, no icon
// overlaps a desktop widget (one at each top corner), the menu bar or the Dock (also with the Dock hidden), the
// empty-space menu has the icons' items and Lord Flow's own, Show Desktop gives the desktop the keyboard, and the
// switch in Settings turns them off and on. Lines start with "APP-SCENE" in the shell log.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const F = globalThis.L_files || {};
  const S = globalThis.L_shell || {};
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const textCount = (label) => { let c = 0; for (const [raw, s] of P.texts) if (s === label && box(P.parent.get(raw) || 0)) c++; return c; };
  const textId = (label) => { for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) return id; } return null; };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const meet = (a, b) => a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
  const rectOf = (l) => ({ x: l[0], y: l[1], w: l[2], h: l[3] });
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(500);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const NAMES = ['notes.txt', 'report.pdf', 'budget.ods', 'تقرير.txt', 'Photos', 'Projects', ...[1, 2, 3, 4, 5, 6].map((i) => `draft-${i}.md`)];
  // each icon's box: its name's label, two levels up (Text → label → the icon)
  const iconBoxes = () => NAMES.map((name) => {
    const t = textId(name);
    const icon = t && P.parent.get(P.parent.get(t));
    const b = icon && box(icon);
    return b ? { name, ...rectOf(b) } : null;
  });
  const widgetRects = () => Object.values(sdk.desktopWidgets.get() || {}).flat().filter((w) => w && w.w > 0 && w.h > 0);

  (async () => {
    await sleep(3000);
    const main = sdk.mainDisplay();
    const theme = sdk.deskTheme();
    log(`theme ${theme.id || '-'} ${JSON.stringify(theme.desktopIcons)} ${main.w}x${main.h} ${sdk.direction ? sdk.direction() : ''}`);
    step("the icons are on by Lord Flow's default", sdk.deskIconsPrefs().on === true, theme.id);

    // two widgets: the first goes to the top right, the second is moved to the top left
    const a = sdk.addDeskWidget('clock', 'l', main);
    const b = sdk.addDeskWidget('calendar', 'm', main);
    if (b) sdk.setDeskWidget(b, { col: 0, row: 0 });
    await sleep(2500);

    const boxes = iconBoxes();
    const drawn = boxes.filter(Boolean);
    step('the Desktop folder\'s files are drawn', drawn.length === NAMES.length, `${drawn.length}/${NAMES.length}: ${boxes.map((x, i) => (x ? '' : NAMES[i])).filter(Boolean).join(',')}`);
    step('the drives place is on by default', sdk.deskIconsPrefs().places.drives === true);
    const ws = widgetRects();
    step('two widgets are on the desktop', !!a && !!b && ws.length === 2, `${ws.length}`);
    const hits = [];
    for (const i of drawn) for (const w of ws) if (meet(i, w)) hits.push(`${i.name}@${i.x},${i.y}`);
    step('no icon overlaps a widget', drawn.length > 0 && hits.length === 0, hits.join(' '));
    for (let i = 0; i < drawn.length; i++) for (let j = i + 1; j < drawn.length; j++) if (meet(drawn[i], drawn[j])) hits.push(`${drawn[i].name}~${drawn[j].name}`);
    step('no two icons overlap', hits.length === 0, hits.join(' '));
    const work = sdk.workAreaOf(main);
    const inWork = (list, area) => list.every((i) => i.y >= area.y && i.y + i.h <= area.y + area.h + 1 && i.x >= area.x && i.x + i.w <= area.x + area.w);
    step('no icon under the menu bar or the Dock', drawn.length > 0 && inWork(drawn, work), `work ${JSON.stringify(work)}`);
    const rtl = sdk.direction && sdk.direction() === 'rtl';
    const firstX = Math.min(...drawn.map((i) => i.x)), lastX = Math.max(...drawn.map((i) => i.x + i.w));
    step('the icons start at the start edge', rtl ? main.x + main.w - lastX < 200 : firstX - main.x < 200, `${firstX}..${lastX}`);
    await shot('icons and widgets');

    // the Dock hidden: the icons still leave its side free
    sdk.settings.set({ dockAutohide: true });
    await sleep(1500);
    const hidden = iconBoxes().filter(Boolean);
    step('with the Dock hidden, no icon goes where the Dock shows', hidden.length === NAMES.length && inWork(hidden, work));
    sdk.settings.set({ dockAutohide: false });
    await sleep(1000);

    // the empty-space menu: the icons' items, Lord Flow's own, and Desktop Settings…
    const first = textId('notes.txt');
    let catcher = first;
    while (catcher && !(box(catcher) && box(catcher)[2] > 500)) catcher = P.parent.get(catcher);
    const cb = catcher ? box(catcher) : null;
    if (cb) {
      const x = cb[0] + cb[2] / 2, y = cb[1] + cb[3] - 60;
      ev('move', catcher, x, y); ev('down', catcher, x, y, 2); ev('up', catcher, x, y, 2);
      await sleep(700);
    }
    step('the menu has New Folder', !!textId(F['menu.newFolder']));
    step("the menu has Lord Flow's Add Widget", !!textId(S['widgets.add']));
    step("the menu has Lord Flow's wallpaper item", !!textId(S['desktop.wallpaper']));
    step('the menu has Desktop Settings', !!textId(S['deskIcons.settings']));
    step('the menu has one wallpaper item', textCount(S['desktop.wallpaper']) + (S['deskIcons.changeWallpaper'] !== S['desktop.wallpaper'] ? textCount(S['deskIcons.changeWallpaper']) : 0) === 1);
    await shot('menu');
    globalThis.__lordKey(1, 1, 'Escape', '', '', 0); globalThis.__lordKey(1, 0, 'Escape', '', '', 0);
    await sleep(500);

    // Show Desktop (❖F11) with a window in front: the windows go and the desktop has the keyboard
    sdk.wm.open('about');
    await sleep(2000);
    step('a window in front has the keyboard', sdk.desktopFocus.get() === false && !!sdk.wm.focused());
    globalThis.__lordKey(125, 1, 'Meta', '', '', 16);
    globalThis.__lordKey(87, 1, 'F11', '', '', 16);
    globalThis.__lordKey(87, 0, 'F11', '', '', 16);
    globalThis.__lordKey(125, 0, 'Meta', '', '', 0);
    await sleep(1200);
    step('Show Desktop gives the desktop the keyboard', sdk.desktopFocus.get() === true);

    // the switch (Settings → Desktop & Dock → Desktop icons) for Lord Flow
    sdk.setDeskIconsPrefs({ on: false });
    await sleep(1200);
    step('turned off, no icon is drawn', !textId('notes.txt'));
    sdk.setDeskIconsPrefs({ on: true });
    await sleep(1500);
    step('turned on again, the icons are back', !!textId('notes.txt'));
    log('done');
  })();
})();
