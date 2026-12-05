// driver.js — goes after the theme bundle in tests/app_scene_headless.sh settings_appearance_narrow_scene (0.8.9.6.4,
// GitHub #328): Settings → Appearance with its page 760, 880 and 1000 px wide, where the panel at the top is a picture
// with a column beside it. The column's last row (the style's buttons) must end inside the panel and what follows the
// panel must start under it: the layout engine measured the column at the whole panel's width, so the panel came out
// shorter than its column and the search row was painted over the buttons (worse with longer texts: run it in fr too).
// Then a style is picked and the window made narrow, for the bar under the page (the picked style, Apply, Style
// Settings): everything in it must stay inside it, on one line or two. A screenshot of each; SCENE_SIZE=1600x1000.
// Lines start with "APP-SCENE".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const ids = (test) => { const out = []; for (const [raw, s] of P.texts) if (test(s)) { const id = P.parent.get(raw); if (id && box(id)) out.push(id); } return out; };
  const up = (id, n) => { let x = id; for (let i = 0; i < n && x; i++) x = P.parent.get(x); return x; };
  const within = (id, anc) => { for (let x = id, i = 0; x && i < 64; x = P.parent.get(x), i++) if (x === anc) return true; return false; };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const click = async (id) => { const b = box(id); const x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); await sleep(700); };
  const t = (k, v) => sdk.t(`settings.${k}`, v);
  const r = Math.round;
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(700);
    const id = await sdk.media.screenshot('screenshots');
    const res = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${res && res.ok !== false ? 'saved' : 'failed'}`);
  };
  // the panel: the Preview label's row → the column → the panel (apps/settings/Appearance.jsx Hero)
  const hero = () => {
    const label = ids((s) => s === t('appearance.viewLabel'))[0];
    const col = label ? up(label, 2) : null, panel = col ? P.parent.get(col) : null;
    if (!panel || !box(panel) || !box(col)) return null;
    // the buttons: the ⚙ one inside the column, and the row that holds it (the column's child)
    const gear = ids((s) => s.startsWith('⚙')).find((id) => within(id, col));
    let row = gear;
    while (row && P.parent.get(row) !== col) row = P.parent.get(row);
    return { panel, col, row, search: ids((s) => s === t('appearance.search'))[0] || null };
  };
  const win = () => (sdk.windows.get() || []).find((x) => x.app === 'settings');
  const setPage = async (want) => {
    for (let k = 0; k < 4; k++) {
      const h = hero();
      if (!h) return null;
      const have = box(h.panel)[2];
      if (Math.abs(have - want) < 0.75) break;
      const w = win();
      sdk.wm.resize(w.id, Math.round(w.w + want - have), w.h);
      await sleep(1400);
    }
    return hero();
  };
  (async () => {
    await sleep(2500);
    sdk.wm.open('settings', { args: { section: 'appearance' } });
    await sleep(2500);
    const w0 = win();
    if (w0) { sdk.wm.resize(w0.id, 1300, 940); sdk.wm.move ? sdk.wm.move(w0.id, 20, 40) : sdk.wm.center(w0.id); }
    await sleep(2000);
    step('Settings → Appearance: the panel at the top', !!hero());
    for (const want of [760, 880, 1000, 1160, 700]) {
      const h = await setPage(want);
      if (!h) { step(`page ${want}: the panel`, false); continue; }
      const p = box(h.panel), c = box(h.col), b = h.row ? box(h.row) : null, s = h.search ? box(up(h.search, 1) || h.search) : null;
      const inside = p[1] + p[3] - 16;                       // the panel's padding
      const beside = c[1] < p[1] + 40 && c[0] > p[0] + 100;  // the column is beside the picture, not under it
      log(`page ${r(p[2])} px: the panel ${r(p[3])} high, the column ${r(c[2])} wide and ${r(c[3])} high (${beside ? 'beside' : 'under'} the picture), its buttons end ${b ? r(b[1] + b[3] - inside) : '?'} px past the panel's inside, what follows starts ${s ? r(s[1] - (p[1] + p[3])) : '?'} px under the panel`);
      step(`page ${want}: the page is that wide`, Math.abs(p[2] - want) < 1.5, String(p[2]));
      step(`page ${want}: the column ends inside the panel`, c[1] + c[3] <= inside + 0.6, `${r(c[1] + c[3] - inside)} px past`);
      step(`page ${want}: the buttons end inside the panel`, !!b && b[1] + b[3] <= inside + 0.6, b ? `${r(b[1] + b[3] - inside)} px past` : 'no buttons');
      step(`page ${want}: the column is inside the panel sideways`, c[0] >= p[0] + 16 - 0.6 && c[0] + c[2] <= p[0] + p[2] - 16 + 0.6);
      step(`page ${want}: what follows starts under the panel`, !!s && s[1] >= p[1] + p[3] - 0.6, s ? `${r(s[1] - (p[1] + p[3]))} px` : 'not found');
      await shot(`page-${want}`);
    }
    // ---- the bar under the page: a style's card picked in its category (the one in use: its bar has both buttons,
    // "In use" and Style Settings; nothing is applied or installed) ----
    await setPage(1000);
    let cur = null;
    try { cur = sdk.themes.list().find((x) => x && x.current) || null; } catch (e) { cur = null; }
    const cat = ids((x) => x === t('appearance.category.official'))[0];
    if (cat) { await click(cat); await sleep(1200); }
    let picked = null;
    if (cur) {
      const h = hero();
      const card = ids((x) => x === cur.name).find((id) => !h || !within(id, h.panel));
      if (card) {
        // the card lifts under the pointer and says See How It Looks: a click there picks it
        const b = box(card); ev('move', card, b[0] + b[2] / 2, b[1] + b[3] / 2); await sleep(600);
        await click(ids((x) => x === t('appearance.seeHow'))[0] || card);
        picked = cur;
      }
    }
    await sleep(900);
    // the bar: the ⚙ button outside the panel, and the row that holds it (the widest ancestor under 130 px high)
    const bar = () => {
      const h = hero();
      const gear = ids((s) => s.startsWith('⚙')).find((id) => !h || !within(id, h.panel));
      if (!gear) return null;
      let row = gear, best = null;
      for (let i = 0; row && i < 8; i++, row = P.parent.get(row)) { const b = box(row); if (b && b[3] < 130) best = row; else break; }
      return best ? { row: best, gear } : null;
    };
    step('a picked style: the bar under the page', !!picked && !!bar(), picked ? picked.name : 'its card was not found');
    for (const want of [900, 620, 560, 520, 480]) {
      const w = win();
      if (!w || !bar()) break;
      sdk.wm.resize(w.id, want, w.h);
      await sleep(1500);
      const b = bar();
      if (!b) { step(`window ${want}: the bar`, false); continue; }
      const bb = box(b.row);
      // the bar's own children (the picture, the name, the buttons): inside its padding (20 px a side, 10 above and below)
      let worst = -1e9, low = -1e9, kids = 0;
      for (const [child, par] of P.parent) {
        if (par !== b.row) continue;
        const x = box(child);
        if (!x || x[3] <= 2) continue;                       // the hairline on its top edge
        kids++;
        worst = Math.max(worst, x[0] + x[2] - (bb[0] + bb[2] - 20), bb[0] + 20 - x[0]);
        low = Math.max(low, x[1] + x[3] - (bb[1] + bb[3] - 10));
      }
      const ww = win();
      log(`window ${ww.w} px: the bar ${r(bb[2])} wide and ${r(bb[3])} high (${bb[3] > 70 ? 'two lines' : 'one line'}), ${kids} things in it; the furthest ends ${r(worst)} px past its padding sideways and ${r(low)} px past it below`);
      step(`window ${want}: everything in the bar is inside its padding`, kids >= 3 && worst <= 0.6 && low <= 0.6, `${r(worst)} px sideways, ${r(low)} px down`);
      step(`window ${want}: the bar is inside the window`, bb[0] >= ww.x - 0.6 && bb[0] + bb[2] <= ww.x + ww.w + 0.6);
      await shot(`bar-${want}`);
    }
    log('done');
  })().catch((e) => { log(`driver failed missing (${e && e.message})`); log('done'); });
})();
