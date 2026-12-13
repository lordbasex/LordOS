// driver.js — goes after the theme bundle in tests/app_scene_headless.sh settings_microg_scene: Settings → Android's microG
// card with microG off and its two apps still installed (QA ws239 M-3): the card lists them with Remove; Remove sends the
// store's microG job (off); a job that fails keeps them listed and says so in the card, never silently. Lines start with
// "APP-SCENE" in the shell log.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene, S = globalThis.__microgScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const shownText = (label) => { for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) return id; } return null; };
  const shownHas = (part) => { for (const [raw, s] of P.texts) if (s.includes(part)) { const id = P.parent.get(raw); if (id && box(id)) return s; } return null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const press = async (id) => { const r = box(id); const [x, y] = [r[0] + r[2] / 2, r[1] + r[3] / 2]; ev('move', id, x, y); ev('down', id, x, y, 0); ev('up', id, x, y, 0); await sleep(500); };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(900);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  (async () => {
    await sleep(3000);
    sdk.refreshAndroidSys();
    sdk.wm.open('settings', { args: { section: 'android', nonce: Date.now() } });
    await sleep(3000);
    // the microG card is far down the page: the wheel until its title is in view
    const title = () => shownText(sdk.t('android.microg.title'));
    // the wheel over the page itself (a row of it), until the card's title is near the top
    const anchor = () => shownText(sdk.t('android.settings.state')) || shownText(sdk.t('android.settings.idle')) || title();
    for (let i = 0; i < 120 && !(title() && box(title())[1] < 300); i++) {
      const a = anchor();
      if (!a) break;
      const r = box(a);
      ev('wheel', a, r[0] + 10, r[1] + 5, -3); await sleep(60);
    }
    step('card: shown', !!title());
    const services = sdk.t('android.microg.services'), companion = sdk.t('android.microg.companion');
    step('card: the apps still installed are listed', !!shownText(sdk.t('android.microg.leftTitle')) && !!shownHas(services) && !!shownHas(companion),
      shownHas(services) || '');
    await shot('leftovers');
    const remove = shownText(sdk.t('android.microg.removeLeft'));
    step('card: Remove is there', !!remove);
    if (remove) await press(remove);
    step('card: Remove sends the store\'s microG job, off', S.calls.length === 1 && S.calls[0] === false, JSON.stringify(S.calls));
    // the job: Companion refused (an older lord-droid), Services removed; installed.tsv keeps Companion
    delete S.installed['com.google.android.gms'];
    S.events.push({ job: 42, kind: 'microg', state: 'progress', phase: 'remove', pkg: 'com.android.vending' });
    S.events.push({ job: 42, kind: 'microg', state: 'failed', pkg: 'com.google.android.gms', error: 'android.removeRefused' });
    await sleep(2500);
    const said = shownHas(sdk.t('android.microg.offLeft', { apps: companion }).slice(0, 12));
    step('card: the failure is said, with what is still installed', !!said && said.includes(companion), said || '');
    step('card: only what is left is listed', !!shownHas(companion) && !shownText(services));
    await shot('after-failed-remove');
    log('done');
  })();
})();
