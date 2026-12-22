// driver.js — goes after the theme bundle in tests/app_scene_headless.sh files_bigdir_scene: Files on a big folder, the
// real path (lord-server's worker, the JSON answer parsed on the interface's thread, Files' sort, the windowed views).
// Big holds BIGDIR_N files and a folder (setup.sh); Files lists a folder whole up to 50 000 entries, past that 50 000 and
// a notice. Logs, as "APP-SCENE time ...": fs.listAsync's time and the longest the thread stayed busy meanwhile; for
// each visit and view, the time until the status bar shows the count, the longest busy gap and the JS heap over the
// start (lord.stats(2)); the longest gap while the items scroll and when one is clicked. Checks: a folder of exactly
// 5000 is whole; a Trash of 5001 items says its list is cut; Big is listed whole or cut as it should, the notice
// shown only when cut; the list, icon and column views draw it and scroll; a closed window gives its memory back;
// sdk.nameSortKey's order is compareNames'. Screenshots of each.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const home = lord.fs.home();
  const L = globalThis.L_files || {};
  const capPrefix = String(L['status.listCapped'] || 'Only part of this folder').split('(')[0].trim();
  // a shown text (a node with a box) that passes test
  const shownText = (test) => { for (const [raw, s] of P.texts) if (test(s)) { const id = P.parent.get(raw); if (id && box(id)) return { id, s }; } return null; };
  const digits = (s) => s.replace(/[^0-9]/g, '');
  // the status bar's count ("100,001 items", then the space left after a comma)
  const itemsText = (n) => shownText((s) => { const m = /^([\d,.\u00a0\u202f ]+) items\b/.exec(s); return !!m && digits(m[1]) === String(n); });
  const capShown = () => shownText((s) => s.startsWith(capPrefix));
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(400);
    try {
      const id = await sdk.media.screenshot('screenshots');
      const r = id ? await sdk.media.saveImage(id, `${home}/shot-${n}.png`, { format: 'png' }) : null;
      log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : `failed (${id ? 'save' : 'no picture'})`}`);
    } catch (e) { log(`shot ${n} ${name} failed (${e && (e.code || e.message)})`); }
  };
  const files = () => (sdk.windows.get() || []).filter((w) => w.app === 'files' || String(w.id).startsWith('files'));
  const closeAll = () => { for (const x of sdk.windows.get() || []) sdk.wm.close(x.id); };
  // the longest the thread stayed busy while fn runs (a timer every 5 ms measures the gaps)
  const busyDuring = async (fn) => {
    let last = Date.now(), busy = 0;
    const tick = setInterval(() => { const now = Date.now(); busy = Math.max(busy, now - last); last = now; }, 5);
    const r = await fn();
    await sleep(0);
    clearInterval(tick);
    busy = Math.max(busy, Date.now() - last);       // a stall that ended just now (the answer parsed before fn's end)
    return { r, busy };
  };
  // opens Files on args and waits (looking every 50 ms) until until() is true; ms from wm.open
  const open = async (args, until, view) => {
    closeAll();
    await sleep(800);
    const t0 = Date.now();
    let shown = 0;
    const { busy } = await busyDuring(async () => {
      sdk.wm.open('files', { new: true, args: { ...args, ...(view ? { view } : {}), nonce: Date.now() } });
      for (let i = 0; i < 600 && !shown; i++) { await sleep(50); if (until()) shown = Date.now() - t0; }
    });
    const w = files().pop();
    if (w) { sdk.wm.resize(w.id, 1100, 700); sdk.wm.center(w.id); sdk.wm.focus(w.id); }
    await sleep(800);
    return { shown, busy };
  };

  const heap = () => { try { return lord.stats(2).jsUsedKB; } catch (e) { return -1; } };

  setTimeout(async () => {
    try {
      const big = `${home}/Big`;
      const N = Number(String(lord.fs.read(`${home}/bign`, 'text')).trim()) || 100000;
      // Files lists a folder whole up to 50 000 entries (server/src/fsasync.h FSA_LIST_ALL_MAX); past that, that many
      // and the notice. N files and a-folder:
      const CEIL = 50000, cut = N + 1 > CEIL, want = Math.min(N + 1, CEIL);
      const base = heap();
      log(`time heap baseline=${base}KB`);

      // 1. small places first: exactly 5000 files (whole, no notice); a Trash of 5001 items (cut, and said)
      const ex = await open({ path: `${home}/Exact` }, () => !!itemsText(5000), 'list');
      step('a folder of exactly 5000 shows them all, with no notice', !!ex.shown && !capShown(), `show=${ex.shown}`);
      const tr = await open({ place: 'trash' }, () => !!capShown(), 'list');
      step('a Trash past 5000 items says its list is cut', !!tr.shown, capShown() ? capShown().s : 'no notice');
      await shot('trash-capped');

      // 2. the listing alone (worker, then the answer parsed on this thread), in a scope of its own: nothing kept
      await (async () => {
        const t0 = Date.now();
        const { r: entries, busy } = await busyDuring(() => sdk.fs.listAsync(big, { all: true, lean: true }));
        log(`time listAsync lean entries=${entries.length} truncated=${!!entries.truncated} total=${Date.now() - t0}ms busy=${busy}ms heap+=${heap() - base}KB`);
        step(cut ? `the folder is listed up to ${CEIL} and said to be cut` : `the whole folder is listed (${want})`, entries.length === want && !!entries.truncated === cut, `${entries.length}`);
      })();
      await sleep(500);
      // the order of sdk.nameSortKey's strings is compareNames' (QuickJS's localeCompare: NFC, code points) on names with
      // numbers, zeros, accents, case, punctuation, Greek, CJK, Hangul, U+E000..U+FFFF and past U+FFFF
      {
        const al = ['a', 'B', 'é', 'E\u0301', 'z', '0', '00', '7', '10', '9', '.', '-', ' ', '_', '~', 'ß', 'Ω', '中', '한', 'ﬁ', '\u00a0', '😀', '\ue000', '\uffff'];
        let mism = 0, nulls = 0, prev = null;
        for (let i = 0, seed = 3; i < 4000; i++) {
          let n = ''; seed = (seed * 1103515245 + 12345) & 0x7fffffff; const len = 1 + (seed % 7);
          for (let k = 0; k < len; k++) { seed = (seed * 1103515245 + 12345) & 0x7fffffff; n += al[seed % al.length]; }
          if (prev !== null) {
            const a = sdk.nameSortKey(prev), b = sdk.nameSortKey(n);
            if (a === null || b === null) nulls++;
            else if (Math.sign(a < b ? -1 : a > b ? 1 : 0) !== Math.sign(sdk.compareNames(prev, n))) mism++;
          }
          prev = n;
        }
        step('nameSortKey orders as compareNames does', mism === 0 && nulls === 0, `${mism} differ, ${nulls} without a key`);
      }
      await sleep(300);

      // 3. the window opened and closed three times: what a window held is given back (no growth from a visit to the next)
      const after = [];
      for (let k = 0; k < 3; k++) {
        const o = await open({ path: big }, () => !!itemsText(want), 'list');
        log(`time visit ${k + 1} show=${o.shown || 'never'}ms busy=${o.busy}ms heap+=${heap() - base}KB`);
        closeAll();
        await sleep(2500);
        after.push(heap() - base);
      }
      log(`time heap after each close ${after.map((x) => `${x}KB`).join(' ')}`);
      // (the runtime keeps the last window's instance until the next one is drawn: one window's worth stays, not more)
      step('a window closed gives its memory back', after[2] - after[1] < 8000 && after[1] - after[0] < 8000, after.join(' '));

      // 4. Files on it, in the list and the icon view: until it shows the count, the longest stall, the heap, a scroll
      for (const view of ['list', 'icons', 'columns']) {
        const o = await open({ path: big }, () => !!itemsText(want), view);
        log(`time open ${view} show=${o.shown || 'never'}ms busy=${o.busy}ms heap+=${heap() - base}KB`);
        step(`${view}: Files shows the ${want} items`, !!o.shown);
        step(cut ? `${view}: the "list cut" notice is shown` : `${view}: no "list cut" notice for a whole folder`, !!capShown() === cut, capShown() ? capShown().s : 'no notice');
        await shot(`big-${view}`);
        const first = shownText((s) => s === 'f000000.txt');
        if (first) {
          const b = box(first.id);
          const { busy } = await busyDuring(async () => { for (let i = 0; i < 40; i++) { ev('wheel', first.id, b[0] + 10, b[1] + 5, -3); await sleep(16); } });
          await sleep(300);
          log(`time scroll ${view} busy=${busy}ms`);
          step(`${view}: the list scrolled`, !shownText((s) => s === 'f000000.txt'));
          await shot(`big-${view}-scrolled`);
        } else step(`${view}: the first file is drawn`, false);
        // a click on an item (selection) redraws the window: how long that takes with this many entries
        const item = shownText((s) => /^f\d{6}\.txt$/.test(s));
        if (item) {
          const b = box(item.id);
          const { busy } = await busyDuring(async () => { ev('move', item.id, b[0] + 5, b[1] + 5); ev('down', item.id, b[0] + 5, b[1] + 5); ev('up', item.id, b[0] + 5, b[1] + 5); await sleep(300); });
          log(`time select ${view} busy=${busy}ms`);
        }
      }
      closeAll();
      await sleep(2500);
      const h1 = heap();
      log(`time heap after-close+=${h1 - base}KB`);
    } catch (e) {
      log(`error ${e && e.stack ? e.stack : e}`);
      step('the scene ran', false);
    }
    closeAll();
    log('done');
  }, 4000);
})();
