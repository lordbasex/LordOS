// driver.js — goes after the theme bundle in tests/app_scene_headless.sh small_layouts_scene (QA 0.8.10.3 R9 and R11, over
// machines_app_scene's made-up machines): Machines' Logs has its header's controls in the middle of it, at the window's
// own size and narrow; Configure opens another section at its top, not where the last one was scrolled to; Files' "first
// 300 results" notice is whole at the default width; Settings → Keyboard → Add finds "espanol" (in Spanish). Run it in es,
// es-ES, de and ar. Lines start with "APP-SCENE".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene, tr = sdk.t;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const click = (id) => { const l = box(id); if (!l) return false; const p = [l[0] + l[2] / 2, l[1] + l[3] / 2]; ev('move', id, ...p); ev('down', id, ...p); ev('up', id, ...p); return true; };
  const nodes = (ok) => [...P.texts].filter(([, s]) => ok(s)).map(([raw]) => P.parent.get(raw)).filter((id) => id && box(id)).sort((a, b) => b - a);
  const byText = (s) => nodes((x) => x === s)[0] || null;
  const type = async (s) => { for (const ch of s) { globalThis.__lordKey(0, 1, ch, ch, ch, 0); globalThis.__lordKey(0, 0, ch, '', '', 0); await sleep(25); } };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const rtl = sdk.direction() === 'rtl';
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(700);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const DEB = '/home/scene/Machines/Debian 13.lordvm';
  (async () => {
    await sleep(2500);
    // ---- Machines → Logs: the header
    const logs = sdk.wm.open('machines', { instance: 'logs-1', args: { logs: DEB, name: 'Debian 13' } });
    await sleep(2000);
    for (const w of [0, 560]) {
      if (w) { sdk.wm.resize(logs, w, 600); await sleep(1200); }
      const title = nodes((s) => s === tr('machines.logs.title', { name: 'Debian 13' })), pill = byText(tr('machines.logs.overview'));
      // the window's own title is the other one: the header's is the lower
      const head = title.map(box).sort((a, b) => b[1] - a[1])[0], win = title.map(box).sort((a, b) => a[1] - b[1])[0];
      const p = pill && box(pill);
      const gap = head && win && p ? Math.min(head[1], p[1]) - (win[1] + win[3]) : -1;
      step(`Logs' header clear of the title bar${w ? ', narrow' : ''}`, gap >= 14, `gap ${Math.round(gap)}`);
      await shot(w ? 'logs-narrow' : 'logs');
    }
    sdk.wm.close(logs);
    await sleep(500);
    // ---- Machines → Configure: another section starts at its top
    const cfg = sdk.wm.open('machines', { instance: 'cfg-1', args: { configure: DEB, name: 'Debian 13', section: 'agent' } });
    sdk.wm.resize(cfg, 980, 420);
    await sleep(2000);
    const paneTitle = (k) => nodes((s) => s === tr(`machines.cfg.sec.title.${k}`)).map(box).sort((a, b) => (rtl ? a[0] - b[0] : b[0] - a[0]))[0];   // not the sidebar's
    const h0 = paneTitle('agent');
    step('Configure is open', !!h0);
    if (h0) {
      const inPane = nodes(() => true).filter((id) => (rtl ? box(id)[0] + box(id)[2] <= h0[0] + h0[2] + 60 : box(id)[0] >= h0[0] - 60) && box(id)[1] > h0[1] + 110 && box(id)[1] < h0[1] + 260)[0];
      const top0 = box(inPane)[1];
      for (let i = 0; i < 12; i++) { ev('wheel', inPane, box(inPane)[0] + 5, h0[1] + 200, -3); await sleep(40); }
      await sleep(300);
      step('the agent section scrolls', !box(inPane) || box(inPane)[1] < top0 - 60);
      await sleep(400);
      await shot('configure-agent-scrolled');
      const side = nodes((s) => s === tr('machines.cfg.sec.title.sharing') || s === tr('machines.cfg.sec.sharing')).sort((a, b) => (rtl ? box(b)[0] - box(a)[0] : box(a)[0] - box(b)[0]))[0];
      step('Sharing in the sidebar', click(side));
      await sleep(700);
      const first = byText(tr('machines.cfg.transfer')), b = first && box(first), t1 = paneTitle('sharing');
      step('Sharing starts at its top', !!b && !!t1 && b[1] > t1[1] + 60, b && t1 ? `${Math.round(b[1] - t1[1])}` : '');
      await shot('configure-sharing');
    }
    sdk.wm.close(cfg);
    await sleep(500);
    // ---- Files: the notice
    const f = sdk.wm.open('files', { new: true, args: { path: lord.fs.home() } });
    await sleep(1500);
    const field = byText(tr('files.search'));
    step('Files has its search field', click(field));
    await sleep(200);
    await type('m0');
    await sleep(2500);
    const words = tr('files.searchMoreNotShown', { count: sdk.formatNumber(300) });
    const note = byText(words), l = note && box(note), wide = lord.measureText(words, 12, 400);
    // whole on one line, or on two: never one line narrower than its words
    step('the notice is whole', !!l && (wide <= l[2] || l[3] > 24), l ? `${Math.round(wide)} px of text in ${Math.round(l[2])} x ${Math.round(l[3])}` : '');
    await shot('files-notice');
    sdk.wm.close(f);
    await sleep(500);
    // ---- Settings → Keyboard → Add
    sdk.wm.open('settings', { args: { section: 'keyboard', nonce: Date.now() } });
    await sleep(2000);
    step('Add a layout', click(byText(tr('settings.kb.add'))));
    await sleep(900);
    await type('espanol');
    await sleep(900);
    step('"espanol" finds Spanish (Latin American)', !/^es/.test(sdk.locale.get().lang) || !!byText('Spanish (Latin American)'));
    await shot('keyboard-search');
    log('done');
  })();
})();
