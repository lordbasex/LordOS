// driver.js — goes after the theme bundle in tests/app_scene_headless.sh files_keyscroll_scene: the item the keys are on
// is always in sight in Files (the Files part of GitHub #484: ↓ moved the selection but never the list, so past the last
// visible row the key seemed to do nothing), and the rows Shift selects inside an unfolded folder (#600). The selected
// items are read from the screen: their name is drawn white. Lines start with "APP-SCENE" in the shell log.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y) => globalThis.__lordEvent(type, id, x, y, 0);
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const down = (k, flags = 0, ch = '') => globalThis.__lordKey(0, 1, k, ch, ch || k, flags);
  const again = (k) => globalThis.__lordKey(0, 2, k, '', k, 0);          // the keyboard's own repeat
  const up = (k, flags = 0) => globalThis.__lordKey(0, 0, k, '', '', flags);
  const key = async (k, flags = 0, ch = '') => { down(k, flags, ch); up(k, flags); await sleep(25); };
  const SHIFT = 1;
  let n = 0, win = null;
  const shot = async (name) => {
    n++;
    await sleep(400);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const files = () => (sdk.windows.get() || []).filter((w) => String(w.id).startsWith('files') || w.app === 'files');
  // the box of a name on the screen (one line of text; the column view's preview shows it too: not that one)
  const named = (base) => {
    let best = null;
    for (const [raw, s] of P.texts) if (s === `${base}.txt` || s === base) {
      const id = P.parent.get(raw), b = id && box(id);
      if (b && b[3] <= 60 && (!win || b[0] < win.right) && (!best || b[0] < best.b[0])) best = { id, b };
    }
    return best;
  };
  // in sight: inside the window's content (its toolbar above, the path and status bars below)
  const inSight = (base) => { const x = named(base); if (!x || !win) return `${base} isn't drawn`; const y = x.b[1], b = y + x.b[3]; return y >= win.top && b <= win.bottom ? '' : `${base} at ${Math.round(y)}–${Math.round(b)}, outside ${win.top}–${win.bottom}`; };
  const seen = async (what, base, ms = 350) => { await sleep(ms); const why = inSight(base); step(what, !why, why); };
  const open = async (dir, v) => {
    for (const x of sdk.windows.get() || []) sdk.wm.close(x.id);
    win = null;
    await sleep(500);
    sdk.wm.open('files', { new: true, args: { path: `${lord.fs.home()}/${dir}`, view: v, nonce: Date.now() } });
    await sleep(1500);
    const w = files().pop();
    sdk.wm.resize(w.id, 1000, 560); sdk.wm.center(w.id); sdk.wm.focus(w.id);
    await sleep(900);
    const g = (sdk.windows.get() || []).find((x) => x.id === w.id);
    win = { top: g.y + 40, bottom: g.y + g.h - 24, right: v === 'columns' ? g.x + 420 : g.x + g.w };
  };
  const click = async (base, flags = 0) => {
    const x = named(base);
    if (!x) { step(`${base} is on the screen`, false); return; }
    const p = [x.b[0] + x.b[2] / 2, x.b[1] + x.b[3] / 2];
    if (flags) globalThis.__lordKey(42, 1, 'Shift', '', '', SHIFT);
    ev('move', x.id, ...p); ev('down', x.id, ...p); ev('up', x.id, ...p);
    if (flags) globalThis.__lordKey(42, 0, 'Shift', '', '', 0);
    await sleep(600);
  };
  const f = (i) => `f${String(i).padStart(3, '0')}`;
  (async () => {
    await sleep(2500);
    try {
      for (const v of ['list', 'columns']) {
        await open('Many', v);
        await key('Home');
        for (let i = 0; i < 30; i++) await key('ArrowDown');
        await seen(`${v}: ↓ thirty times, the item is in sight`, f(31));
        await shot(`${v}-down`);
        for (let i = 0; i < 28; i++) await key('ArrowUp');
        await seen(`${v}: ↑ back up, too`, f(3));
        await key('End');
        await seen(`${v}: End`, f(400));
        await shot(`${v}-end`);
        await key('Home');
        await seen(`${v}: Home`, f(1));
        for (const ch of 'f250') await key(ch, 0, ch);
        await seen(`${v}: a name typed`, f(250));
        await sleep(1000);
        // a key held down: a repeat every 33 ms, looked at while it is still held
        const t0 = Date.now();
        let i = 250;
        while (Date.now() - t0 < 1500) { if (i === 250) down('ArrowDown'); else again('ArrowDown'); i++; await sleep(33); }
        // each repeat is drawn at the next frame: the last one or two may still be on their way
        const why = inSight(f(i)) && inSight(f(i - 1)) && inSight(f(i - 2));
        step(`${v}: with ↓ held down, the item stays in sight`, !why, why);
        up('ArrowDown');
        await seen(`${v}: and once let go`, f(i));
        // a computer slower than the keyboard's repeat: 100 of them wait in the queue. One draw for each is 5 to 60 s without
        // a frame here, and the watchdog's stop; together they are one
        const t1 = Date.now();
        for (let k = 0; k < 100; k++) { again('ArrowDown'); for (let q = 0; q < 30; q++) await null; }
        const took = Date.now() - t1;
        step(`${v}: 100 repeats waiting don't hold the screen`, took < 1500, `${took} ms`);
        await seen(`${v}: and they all count`, f(i + 100), 1000);
        up('ArrowDown');
      }
      await open('Many', 'icons');
      await key('Home');
      for (let i = 0; i < 12; i++) await key('ArrowDown');
      await sleep(500);
      // the card twelve lines down is the one drawn as selected: the first column's, so what is seen is where ↓ went
      const c1 = named(f(1)), under = [...P.texts].filter(([, s]) => /^f\d+\.txt$|^f\d+$/.test(s)).length;
      step('icons: ↓ twelve times leaves the first line behind', !c1 || !!inSight(f(1)), `${under} names drawn`);
      await shot('icons-down');
      await key('End');
      await seen('icons: End', f(400), 500);
      await shot('icons-end');
      await key('Home');
      await seen('icons: Home', f(1), 500);
      for (const ch of 'f200') await key(ch, 0, ch);
      await seen('icons: a name typed', f(200), 500);
      for (let i = 0; i < 40; i++) await key('ArrowRight');
      await seen('icons: → forty times', f(240), 500);
      // an unfolded folder with more rows than fit (#600 and #484 together)
      await open('Tree', 'list');
      await click('Soft'); await key('ArrowRight'); await sleep(500);
      await click('s01');
      for (let i = 0; i < 39; i++) await key('ArrowDown', SHIFT);
      await seen('list: Shift + ↓ inside an unfolded folder keeps its end in sight', 's40');
      await shot('tree-shift-down');
      for (let i = 0; i < 36; i++) await key('ArrowUp', SHIFT);
      await seen('list: and Shift + ↑ back', 's04');
      await shot('tree-shift-up');
      await click('s08', SHIFT);
      await shot('tree-shift-click');
    } catch (e) { step(`the scene ran to its end`, false, `${e && e.message} ${e && e.stack}`); }
    log('done');
  })();
})();
