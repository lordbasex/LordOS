// driver.js — goes after the theme bundle in tests/app_scene_headless.sh hands_banner_headless_scene (2026-12-04): Hands'
// banner in each of its states over the real desktop, with a made-up status (pre.js; no agent is connected and the
// session's own Hands stays off): the whole bar while an agent works, the small pill while it is connected and silent,
// the "Hands is paused" notice with Resume after a Stop, the small pill it leaves when hidden, the same notice at the
// top of Settings → AI → Hands and in Alma's panel, and the panel after Resume. A screenshot of each; run it with every
// style, dark and light, and in Arabic for right to left. Lines start with "APP-SCENE".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const textIds = (label) => { const out = []; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) out.push(id); } return out; };
  const textId = (label) => textIds(label)[0] || null;
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const click = (id) => { const b = box(id); if (!b) return; const x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); };
  const type = async (s) => { for (const ch of s) { globalThis.__lordKey(0, 1, ch, ch, ch, 0); globalThis.__lordKey(0, 0, ch, '', '', 0); await sleep(20); } };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(900);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const client = { bus: ':1.7', name: 'Claude Code', exe: '/usr/bin/lordos-mcp', kind: 'claude', state: 'granted', actions: 12, level: 'approve', token: true, via: 'program=lordos-mcp parent=claude tty=pts/2', parent: '/usr/bin/claude' };
  const base = { hold: false, on: true, idle: false, qa: false, allow: [], clients: [client], motion: 'human', events: 0, cursor: 'none', turn: null, grant: null, approve: null,
    levels: { other: 'approve', claude: 'approve', alma: 'approve' },
    persist: { on: true, lockable: true, stored: true, nopassword: false, levels: { other: 'approve', claude: 'approve', alma: 'approve' }, almaUse: true, pending: null },
    alma: { use: true, level: 'approve', order: false, steps: 0, max: 12, step: null, result: null, card: null } };
  const tell = async (patch) => { P.fake = { ...(P.fake || base), ...patch }; sdk.handsStatus.set(P.fake); await sleep(500); };
  const tr = (k, v) => sdk.t(k, v);
  (async () => {
    await sleep(2500);
    sdk.wm.open('calculator');
    await sleep(2000);
    await sleep(300);
    // 1. the agent works: the whole bar
    await tell({});
    step('working: the whole bar', !!textId(tr('hands.banner.using', { client: 'Claude Code' })) && !!textId(tr('hands.banner.stop')));
    await shot('bar-full');
    // 2. connected and silent: the pill
    await tell({ idle: true });
    step('idle: the pill', !!textId(tr('hands.banner.connected', { client: 'Claude Code' })) && !textId(tr('hands.banner.using', { client: 'Claude Code' })));
    { const b = box(textId(tr('hands.banner.connected', { client: 'Claude Code' })) || 0); step('idle: the pill is small and at the top', !!b && b[1] < 40 && b[2] <= 260, b ? b.join(',') : ''); }
    await shot('pill-idle');
    // 3. Stop: paused, with the way back
    await tell({ hold: true, clients: [] });
    step('paused: the notice with Resume', !!textId(tr('hands.paused.title')) && !!textId(tr('hands.paused.detail')) && !!textId(tr('hands.paused.resume')));
    await shot('paused-notice');
    // 4. hidden: the small pill stays
    { const x = textIds('×').find((id) => { const b = box(id); return b && b[1] < 60; }); if (x) click(x); }
    await sleep(500);
    step('hidden: the small pill still says paused', !!textId(tr('hands.paused.title')) && !textId(tr('hands.paused.detail')));
    await shot('paused-hidden');
    // 5. Settings → AI → Hands: paused first on the page
    sdk.wm.open('settings', { args: { section: 'ai', page: 'hands', nonce: Date.now() } });
    await sleep(2500);
    { const s = (sdk.windows.get() || []).find((x) => x.app === 'settings'); if (s) { sdk.wm.resize(s.id, 1000, 640); sdk.wm.center(s.id); } }
    await sleep(1500);
    {
      const ids = textIds(tr('hands.paused.title')), tg = textId(tr('hands.settings.toggle'));
      const inPage = ids.map(box).filter((b) => b && b[1] > 60).sort((a, b) => a[1] - b[1])[0], tb = tg ? box(tg) : null;
      step('Settings: the paused notice is the first thing on the page', !!inPage && !!tb && inPage[1] < tb[1], `${inPage ? inPage[1] : '-'} ${tb ? tb[1] : '-'}`);
      step('Settings: with Resume', textIds(tr('hands.paused.resume')).some((id) => { const b = box(id); return b && b[1] > 60; }));
    }
    await shot('settings-paused');
    { const s = (sdk.windows.get() || []).find((x) => x.app === 'settings'); if (s) sdk.wm.close(s.id); }
    await sleep(600);
    // 6. Alma's panel while paused: the notice, no order taken, the text kept
    sdk.openAlmaPanel();
    await sleep(900);
    step('Alma paused: the panel shows the notice with Resume', !!textId(tr('hands.alma.title')) && textIds(tr('hands.paused.resume')).length >= 1 && !textId(tr('hands.alma.end.model')));
    { const ph = textId(tr('hands.alma.placeholder')); if (ph) click(ph); await sleep(300); await type('open notes'); await sleep(300); }
    globalThis.__lordKey(0, 1, 'Enter', '', '', 0); globalThis.__lordKey(0, 0, 'Enter', '', '', 0);
    await sleep(500);
    step('Alma paused: Enter takes no order and asks no model', P.asks === 0 && !textId(tr('hands.alma.you')), String(P.asks));
    step('Alma paused: what was typed is kept', !!textId('open notes'));
    await shot('alma-paused');
    // 7. Resume from the panel: the same unhold; the order can be sent
    { const title = box(textId(tr('hands.alma.title')) || 0); const r = textIds(tr('hands.paused.resume')).map((id) => [id, box(id)]).filter(([, b]) => b && title && b[1] > title[1])[0]; if (r) click(r[0]); }
    await sleep(300);
    sdk.handsStatus.set(P.fake);
    await sleep(600);
    step('Alma: Resume is lord.hands.unhold', P.unholds === 1, String(P.unholds));
    step('Alma resumed: no notice, the text still there', !textId(tr('hands.paused.title')) && !!textId('open notes'));
    await shot('alma-resumed');
    { const s = textId(tr('hands.alma.send')); if (s) click(s); }
    await sleep(1200);
    step('Alma resumed: the order is sent', P.asks === 1 && !!textId(tr('hands.alma.you')), String(P.asks));
    await shot('alma-sent');
    log('done');
  })();
})();
