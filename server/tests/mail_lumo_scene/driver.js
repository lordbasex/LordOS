// driver.js — goes after the theme bundle in tests/app_scene_headless.sh mail_lumo_scene (Mail roadmap stage 4): Lumo in
// Mail over pre.js's made-up lord-maild and made-up model. Run it in es: the English message is shown translated.
// Screenshots: the message translated with Lumo's bar, its summary, the suggested replies, the command panel with an
// order's confirmation card, what it did (with Undo), Lumo activity, a question answered from the search, a refused order,
// and Settings → Lumo. Lines start with "APP-SCENE"; nothing real is read or sent.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const textIds = (label) => { const out = []; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) out.push(id); } return out; };
  const textId = (label, last) => { const l = textIds(label); return l.length ? l[last ? l.length - 1 : 0] : null; };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const click = (id) => { const b = box(id); if (!b) return false; const x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); return true; };
  const type = async (s) => { for (const ch of s) { globalThis.__lordKey(0, 1, ch, ch, ch, 0); globalThis.__lordKey(0, 0, ch, '', '', 0); await sleep(20); } };
  const key = async (name) => { globalThis.__lordKey(0, 1, name, '', name.toLowerCase(), 0); globalThis.__lordKey(0, 0, name, '', '', 0); await sleep(150); };
  const tm = (k, v) => sdk.t(`mail.${k}`, v);
  const has = (re) => [...P.texts.values()].some((s) => re.test(s));
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(900);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const panel = async () => { click(textId(tm('lumo.panel'))); await sleep(900); };
  (async () => {
    await sleep(2500);
    sdk.wm.open('mail');
    await sleep(2500);
    const w = (sdk.windows.get() || []).find((x) => x.app === 'mail');
    if (w) { sdk.wm.resize(w.id, 1240, 760); sdk.wm.center(w.id); }
    await sleep(1500);
    click(textId('Migration proposal'));
    await sleep(2500);
    step('the mail shown translated', has(/Te envío el plan/) || sdk.locale.get().lang.startsWith('en'), sdk.locale.get().lang);
    step('Lumo bar', !!textId(`✦ ${tm('lumo.summarize')}`));
    await shot('translated');
    click(textId(`✦ ${tm('lumo.summarize')}`));
    await sleep(1500);
    step('the summary', has(/migration plan with the timing/));
    await shot('summary');
    click(textId(tm('lumo.smartReplies')));
    await sleep(1500);
    step('suggested replies', has(/Tomorrow at 10 works for me/));
    await shot('replies');
    await panel();
    step('the command panel', !!textId(`✦ ${tm('lumo.panel')}`));
    await type('archive newsletters older than 7 days');
    await key('Enter');
    await sleep(1500);
    const conf = textId(tm('lumo.confirm'));
    step('the confirmation card', !!conf);
    await shot('panel-confirm');
    if (conf) click(conf);
    await sleep(1500);
    step('the command ran, with Undo', !!textId(tm('lumo.undo')));
    await shot('panel-done');
    click(textId(tm('lumo.activity')));
    await sleep(800);
    await shot('activity');
    click(textId(tm('close'), true));
    await sleep(600);
    await panel();
    await type('empty the trash');
    await key('Enter');
    await sleep(800);
    step('refused: empty the Trash', !!textId(tm('lumo.never.emptyTrash')));
    await shot('never');
    click(textId(tm('close'), true));
    await sleep(600);
    await panel();
    await type('migration proposal plan?');
    await key('Enter');
    await sleep(2500);
    step('a question answered', has(/going over it tomorrow/));
    await shot('question');
    click(textId(tm('close'), true));
    await sleep(600);
    sdk.wm.open('mail', { new: true, args: { settings: 'lumo' } });
    await sleep(2500);
    step('Settings → Lumo', !!textId(tm('lumo.set.tiers')));
    await shot('settings-lumo');
    log(`lumo jobs: ${(globalThis.__lumoJobs || []).map((j) => j.action).join(',')}`);
    const reqs = (globalThis.__mailFake?.reqs || []).map((r) => r.op);
    log(`mail requests: ${[...new Set(reqs)].join(',')}`);
    step('no permanent delete was ever asked', !(globalThis.__mailFake?.reqs || []).some((r) => r.permanent));
    log('done');
  })();
})();
