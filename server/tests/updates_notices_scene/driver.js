// driver.js — goes after the theme bundle in tests/app_scene_headless.sh updates_notices_scene (GitHub #637): what a new
// person sees about the daily update check at the first start, then the notice of a clock that is wrong and its button to
// Date & Time, and the Store's own words when the check is asked for by hand. Lines start with "APP-SCENE".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = id ? lord.getLayout(id) : null; return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ids = (label) => { const out = []; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) out.push(id); } return out; };
  const shown = (label) => ids(label).length > 0;
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const until = async (f, ms = 8000) => { for (let i = 0; i < ms / 100; i++) { if (f()) return true; await sleep(100); } return false; };
  const click = async (id) => { const b = box(id); if (!b) return false; const x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; for (const e of ['move', 'down', 'up']) globalThis.__lordEvent(e, id, x, y, 0); await sleep(700); return true; };
  const press = (label) => { const id = ids(label)[0]; return click(id ? P.parent.get(id) : null); };
  let n = 0;
  const shot = async (name) => {
    n++;
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const t = sdk.t;
  (async () => {
    // ---- the first start of a person: the tour and the notice ----
    step('the first start says it looks for updates', await until(() => shown(t('store.notify.dailyTitle'))));
    const body = [...P.texts.values()].find((s) => s.startsWith(t('store.updates.autoHint'))) || '';
    step('and where to turn it off', body.includes(t('apps.store')) && body.includes(t('store.page.updates')), body);
    await sleep(1500);
    await shot('first start');
    // ---- the clock ----
    step('a wrong clock is said after the second try', await until(() => shown(t('store.notify.clockTitle')), 12000), `${P.asked.length}`);
    await sleep(600);
    await shot('clock');
    await press(t('settings.section.datetime'));
    step('its button opens Date & Time', await until(() => shown(t('prefs.time.auto'))));
    await sleep(800);
    await shot('date and time');
    // ---- asked for by hand in the Store ----
    for (const w of sdk.windows.get()) sdk.wm.close(w.id);
    sdk.wm.open('store', { args: { page: 'updates' } });
    await sleep(2500);
    await press(t('store.debian.update'));
    step('the Store says it too', await until(() => [...P.texts.values()].some((s) => s.includes('2026-01-03 10:12'))));
    await sleep(800);
    await shot('store');
    log('done');
  })();
})();
