// driver.js — goes after the theme bundle in tests/app_scene_headless.sh ws_desk_icons_scene (run it with the workspaces
// theme): the desktop's icons (sdk/deskicons.jsx) in Lord Workspaces. They are off by default here; turned on, the
// Desktop folder's files are drawn inside the display's work area (never under the spine, the top band or the frame
// header), they flow round the empty-activity card and never overlap it, the card gives them its room only when they
// fill the grid and comes back when they are fewer (decision D10), and they flow round a desktop widget. Lines start with
// "APP-SCENE" in the shell log.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const S = globalThis.L_shell || {};
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const shownNode = (id) => { for (let n = id; n; n = P.parent.get(n)) if (P.hidden.has(n)) return false; return !!box(id); };
  const textIds = (label) => { const out = []; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && shownNode(id)) out.push(id); } return out; };
  const textId = (label) => textIds(label)[0] || null;
  const up = (id, ok) => { for (let n = id, i = 0; n && i < 8; n = P.parent.get(n), i++) { const b = box(n); if (b && ok(b)) return n; } return null; };
  const r4 = (b) => (b ? { x: b[0], y: b[1], w: b[2], h: b[3] } : null);
  const fmt = (r) => (r ? `${Math.round(r.x)},${Math.round(r.y)} ${Math.round(r.w)}x${Math.round(r.h)}` : '-');
  const overlap = (a, b) => a.x < b.x + b.w - 0.5 && a.x + a.w > b.x + 0.5 && a.y < b.y + b.h - 0.5 && a.y + a.h > b.y + 0.5;
  const inside = (a, b) => a.x >= b.x - 0.5 && a.y >= b.y - 0.5 && a.x + a.w <= b.x + b.w + 0.5 && a.y + a.h <= b.y + b.h + 0.5;
  // an icon: its label's node, then up to the icon's own box (one cell wide, the glyph and the label)
  const iconRect = (name) => { const t = textId(name); const n = t ? up(t, (b) => b[2] >= 70 && b[3] >= 70 && b[2] <= 200) : null; return n ? r4(box(n)) : null; };
  // the empty-activity card: its title, then up to the card itself (a surface hundreds of pixels wide)
  const cardRect = () => { const t = textId(S['ws.empty.title']); const n = t ? up(t, (b) => b[2] >= 300 && b[3] >= 80) : null; return n ? r4(box(n)) : null; };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(600);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const NAMES = ['notes.txt', 'budget.ods', 'todo.md', 'Photos', 'تقرير.txt'];

  (async () => {
    await sleep(3000);
    const home = lord.fs.home();
    const desk = `${home}/Desktop`;
    const main = sdk.mainDisplay();
    const work = sdk.workAreaOf(main);
    step('off by default in Lord Workspaces', !sdk.deskIconsPrefs().on && !textId('notes.txt'));
    // a new account first names its activity (the set-up covers the work area, and no icons are drawn under it): skipped
    const skip = textId(S['ws.onboard.skip']);
    if (skip) {
      const b = box(skip), x = b[0] + b[2] / 2, y = b[1] + b[3] / 2;
      globalThis.__lordEvent('move', skip, x, y, 0); globalThis.__lordEvent('down', skip, x, y, 0); globalThis.__lordEvent('up', skip, x, y, 0);
      await sleep(1500);
    }
    step('the first activity\'s set-up skipped', !textId(S['ws.onboard.skip']));
    step('the empty-activity card shows', !!cardRect(), fmt(cardRect()));
    await shot('off');

    sdk.setDeskIconsPrefs({ on: true });
    await sleep(3500);
    const icons = NAMES.map((nm) => [nm, iconRect(nm)]);
    const missing = icons.filter(([, r]) => !r).map(([nm]) => nm);
    step('the switch turns them on: every file drawn', !missing.length, missing.join(', '));
    step('the Arabic name is drawn', !!textId('تقرير.txt'));
    const out = icons.filter(([, r]) => r && !inside(r, work)).map(([nm, r]) => `${nm} ${fmt(r)}`);
    step('every icon inside the work area (not under the spine, the band or the header)', !out.length, out.join('; ') || `work ${fmt(work)}`);
    const card = cardRect();
    step('the card still shows with a few icons (D10)', !!card, fmt(card));
    const onCard = card ? icons.filter(([, r]) => r && overlap(r, card)).map(([nm, r]) => `${nm} ${fmt(r)}`) : ['no card'];
    step('no icon overlaps the card', !onCard.length, onCard.join('; ') || fmt(card));
    // the flow starts at the start edge: the left one, the right one in right to left
    const rtl = sdk.direction() === 'rtl';
    const first = icons.map(([, r]) => r).filter(Boolean).sort((a, b) => a.y - b.y)[0];
    step('the icons start at the start edge', !!first && (rtl ? work.x + work.w - (first.x + first.w) < 40 : first.x - work.x < 40), `${fmt(first)} in ${fmt(work)}`);
    await shot('icons');

    // D10: with the grid full the card gives way; with fewer icons it comes back
    const fill = (i) => `fill-${String(i).padStart(2, '0')}.txt`;
    // more icons, extra large: they reach the card's columns and flow round it
    sdk.setDeskIconsPrefs({ size: 'xl' });
    for (let i = 1; i <= 12; i++) lord.fs.write(`${desk}/${fill(i)}`, '');
    await sleep(5000);
    const card2 = cardRect();
    const all = [...NAMES, ...Array.from({ length: 12 }, (_, i) => fill(i + 1))].map((nm) => [nm, iconRect(nm)]);
    step('extra large, 17 icons: all drawn and the card stays', all.every(([, r]) => !!r) && !!card2, all.filter(([, r]) => !r).map(([nm]) => nm).join(', '));
    const pastCard = card2 ? all.filter(([, r]) => r && r.x >= card2.x + card2.w).length : 0;
    step('icons on both sides of the card (they flow round it)', pastCard > 0, `${pastCard} past it`);
    const on2 = card2 ? all.filter(([, r]) => r && overlap(r, card2)).map(([nm, r]) => `${nm} ${fmt(r)}`) : ['no card'];
    step('no icon overlaps the card', !on2.length, on2.join('; ') || fmt(card2));
    await shot('round the card');
    for (let i = 13; i <= 34; i++) lord.fs.write(`${desk}/${fill(i)}`, '');
    await sleep(5000);
    step('the grid full: the card gives the icons its room', !cardRect(), fmt(cardRect()));
    step('the more tile shows', !!textId(S['deskIcons.moreHint']));
    await shot('full');
    for (let i = 1; i <= 34; i++) { try { lord.fs.trash(`${desk}/${fill(i)}`); } catch (e) { /* gone */ } }
    sdk.setDeskIconsPrefs({ size: 'm' });
    await sleep(5000);
    const back = cardRect();
    step('fewer icons: the card is back', !!back, fmt(back));
    const onBack = back ? NAMES.map((nm) => [nm, iconRect(nm)]).filter(([, r]) => r && overlap(r, back)).map(([nm]) => nm) : ['no card'];
    step('no icon overlaps the card that came back', !onBack.length, onBack.join(', '));

    // a widget: the icons flow round it
    const wid = sdk.addDeskWidget('clock', 'l', main);
    await sleep(3500);
    const wr = [];
    for (const list of Object.values(sdk.desktopWidgets.get() || {})) for (const w of list || []) if (w && w.w > 0) wr.push({ x: w.x, y: w.y, w: w.w, h: w.h });
    step('a widget is on the desktop', !!wid && wr.length > 0, wr.map(fmt).join('; '));
    const now = NAMES.map((nm) => [nm, iconRect(nm)]);
    const onW = now.filter(([, r]) => r && wr.some((w) => overlap(r, w))).map(([nm, r]) => `${nm} ${fmt(r)}`);
    step('every icon still drawn with the widget', now.every(([, r]) => !!r));
    step('no icon overlaps the widget', !onW.length, onW.join('; '));
    await shot('widget');

    // the empty space's menu: the SDK's items, then the theme's own
    const t0 = textId('notes.txt');
    const catcher = t0 ? up(t0, (b) => b[2] > 500) : null;
    if (catcher) {
      const cb = box(catcher), x = cb[0] + cb[2] / 2, y = cb[1] + cb[3] - 30;
      globalThis.__lordEvent('move', catcher, x, y, 0); globalThis.__lordEvent('down', catcher, x, y, 2); globalThis.__lordEvent('up', catcher, x, y, 2);
      await sleep(700);
    }
    step('the menu has the SDK\'s and the theme\'s items', !!textId(sdk.t('files.menu.newFolder')) && !!textId(S['ws.layout.add']) && !!textId(S['desktop.wallpaper']));
    await shot('menu');
    globalThis.__lordKey(1, 1, 'Escape', '', '', 0); globalThis.__lordKey(1, 0, 'Escape', '', '', 0);
    await sleep(300);

    sdk.setDeskIconsPrefs({ on: false });
    await sleep(1500);
    step('the switch turns them off again', !textId('notes.txt'));
    log('done');
  })();
})();
