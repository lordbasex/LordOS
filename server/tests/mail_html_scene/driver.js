// driver.js — goes after the theme bundle in tests/app_scene_headless.sh mail_html_scene (SCENE_SIZE=1600x2400): Mail
// with the reading pane at the bottom opens each synthetic message of tests/mail_html/ (pre.js, setup.sh) at two widths
// of the message's paper (900 and 600 px) and takes a screenshot of each. For every open it logs how long the
// message took to show and the longest the app's thread stayed busy in the 2.5 s after the click (a timer every 5 ms
// measures the gaps; the marker text is looked for every 50 ms), as "APP-SCENE time <fixture> <width> show=<ms> busy=<ms>". Nothing real is read or sent.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const textIds = (label) => { const out = []; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) out.push(id); } return out; };
  const textId = (label, last) => { const l = textIds(label); return l.length ? l[last ? l.length - 1 : 0] : null; };
  const hasText = (re) => { for (const [raw, s] of P.texts) { const id = P.parent.get(raw); if (re.test(s) && id && box(id)) return id; } return 0; };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const click = (id) => { const b = box(id); const x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); };
  const tm = (k, v) => sdk.t(`mail.${k}`, v);
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(700);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const menu = async (top, item) => {
    const m = textId(top, true);
    if (!m) return false;
    const before = new Set(textIds(item));
    click(m);
    await sleep(500);
    const it = textIds(item).find((id) => !before.has(id));
    if (it) click(it);
    await sleep(800);
    return !!it;
  };
  const FIX = [['meli', /Parrilla/], ['hybrid', /Plegable/], ['receipt', /Subtotal/], ['mjml', /gloves/], ['foundation', /Welcome, Ana/], ['deep', /Security code/], ['big', /200 deals/]];
  (async () => {
    await sleep(2500);
    sdk.wm.open('mail');
    await sleep(2500);
    const w = (sdk.windows.get() || []).find((x) => x.app === 'mail');
    step('the bottom reading pane', await menu(tm('menu.view'), tm('view.bottom')));
    // the folder pane and the pane's margins take 262 px of a 1162 px window and 242 of an 842 px one (the folder
    // pane is narrower there): the message's paper is 900 and 600 px wide
    for (const [winW, label] of [[1162, 900], [842, 600]]) {
      if (w) { sdk.wm.resize(w.id, winW, 2300); sdk.wm.center(w.id); }
      await sleep(1500);
      for (const [k, marker] of FIX) {
        const row = textId(`Fixture ${k}`);
        if (!row) { step(`${k} in the list`, false); continue; }
        let last = Date.now(), busy = 0, shown = 0;
        const t0 = Date.now();
        const tick = setInterval(() => { const now = Date.now(); busy = Math.max(busy, now - last); last = now; }, 5);
        // (the marker is looked for every 50 ms: scanning every text is not free, and would count as busy time)
        const look = setInterval(() => { if (!shown && hasText(marker)) shown = Date.now() - t0; }, 50);
        click(row);
        last = Date.now();
        await sleep(2500);
        clearInterval(tick);
        clearInterval(look);
        const id = hasText(marker);
        log(`time ${k} ${label} show=${shown || 'never'} busy=${busy}`);
        step(`${k} at ${label}`, !!id);
        await shot(`${k}-${label}`);
      }
    }
    log('done');
  })();
})();
