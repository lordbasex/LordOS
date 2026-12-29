// MOCK-UP scene driver (docs/SETTINGS-MENUS.md), not for merging. Lines "APP-SCENE"; each picture says its window's frame,
// and texts cut by their own box or lying over another are said as "missing".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk'), P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`), sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const ids = (label) => { const out = []; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) out.push(id); } return out; };
  const M = globalThis.__menuMock;                 // the drawing; missing in the bundle of today
  let n = 0;
  const frame = (id) => sdk.wm.frame(sdk.windows.get().find((w) => w.id === id));
  const shot = async (id, name) => {
    n++;
    globalThis.__lordEvent('move', 0, 1390, 600, 0);
    await sleep(900);
    const f = frame(id), over = [], all = [];
    for (const [raw, s] of P.texts) { const o = P.parent.get(raw), b = o && box(o); if (b && s.trim() && b[0] >= f.x && b[1] >= f.y + 30 && b[0] < f.x + f.w && b[1] < f.y + f.h) all.push([s, b]); }
    const out = all.filter(([, b]) => b[0] + b[2] > f.x + f.w + 1).map(([s]) => s.slice(0, 30));
    for (let i = 0; i < all.length; i++) for (let j = i + 1; j < all.length; j++) { const p = all[i][1], q = all[j][1]; if (p[0] < q[0] + q[2] - 2 && q[0] < p[0] + p[2] - 2 && p[1] < q[1] + q[3] - 2 && q[1] < p[1] + p[3] - 2) over.push(`${all[i][0].slice(0, 20)}/${all[j][0].slice(0, 20)}`); }
    const img = await sdk.media.screenshot('screenshots');
    const r = img ? await sdk.media.saveImage(img, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${Math.round(f.x)} ${Math.round(f.y)} ${Math.round(f.w)} ${Math.round(f.h)} ${r && r.ok !== false ? 'ok' : 'failed'}${out.length ? ` out: ${out.join(' | ')}` : ''}${over.length ? ` over: ${over.slice(0, 6).join(' | ')}` : ''}`);
  };
  const hands = { on: true, hold: false, clients: [{ bus: ':1.9', kind: 'claude', name: 'Claude Code', exe: '/usr/bin/lordos-mcp', state: 'granted', token: true, actions: 12, via: '', parent: '' }],
    persist: { stored: true, on: true, lockable: true, nopassword: false, pending: false, levels: { other: 'approve', claude: 'approve', alma: 'approve' }, almaUse: false, android: { claude: false, other: false }, androidApps: [] } };
  (async () => {
    await sleep(2500);
    globalThis.__sceneHands = hands;
    sdk.handsStatus.set({ ...sdk.handsStatus.get(), ...hands });
    const nonce = () => Date.now() + Math.random();
    let id = null;
    const open = async (section, page, w = 1000, h = 740) => {
      if (id) { sdk.wm.close(id, true); await sleep(300); }
      id = sdk.wm.open('settings', { new: true, args: { section, page, nonce: nonce() } });
      await sleep(500);
      sdk.wm.setFrame(id, { x: Math.round((1400 - w) / 2), y: Math.round((1200 - h) / 2 + 10), w, h });
      await sleep(900);
    };
    const pg = (section, p, more = {}) => M && M.set({ page: { ...M.get().page, [section]: p }, list: false, ...more });
    const only = globalThis.MENU_ONLY;
    const ROWS = {"screen": {"detail": "5"}, "camera": {"detail": "6"}, "mic": {"detail": "5", "dot": "#ff9f0a"}, "files": {"detail": "8"}, "clipboard": {"detail": "2"}, "remote": {"detail": "1"}, "keys": {"detail": "2"}, "apps": {"detail": "1"}, "usb": {"detail": "1"}, "bt": {"detail": "1"}, "vr": {"detail": "1"}, "net": {"detail": "9"}, "rules": {"detail": "3"}, "lists": {"detail": "2"}, "place": {"detail": "2"}, "notif": {"detail": "7"}, "baritem": {"detail": "1"}, "idle": {"detail": "2"}};
    if (M) M.set({ rows: ROWS, mono: !!globalThis.MENU_MONO });
    const run = async (name, fn) => { if (!only || only.split(',').includes(name)) await fn(); };
    if (!M) {
      await run('privacy', async () => { await open('privacy', null, 1040, 1130); await shot(id, 'antes-privacidad'); });
      await run('ai', async () => { await open('ai', 'brain', 1180, 940); await shot(id, 'antes-ia-cerebro'); await open('ai', 'hands/claude', 1180, 940); await shot(id, 'antes-ia-manos'); });
      await run('cloud', async () => { await open('cloud', null, 1000, 740); await shot(id, 'antes-nube'); });
      await run('network', async () => { await open('network', 'wifi', 1000, 640); await shot(id, 'antes-red'); });
      log('done'); return;
    }
    await run('privacy', async () => {
      pg('privacy', 'camera'); await open('privacy', null, 1040, 1130); await shot(id, 'privacidad-camara');
      pg('privacy', 'screen'); await shot(id, 'privacidad-pantalla');
      pg('privacy', 'screen', { three: true, rows: { ...ROWS, screen: { detail: '6' } } }); await shot(id, 'privacidad-pantalla-propuesta'); M.set({ three: false, rows: ROWS });
      pg('privacy', 'mic'); await shot(id, 'privacidad-microfono');
      pg('privacy', 'camera'); await open('privacy', null, 880, 600); await shot(id, 'privacidad-tamano-inicial');
    });
    await run('ai', async () => {
      await open('ai', undefined, 1180, 940); await shot(id, 'ia-resumen');
      await open('ai', 'brain', 1180, 940); await shot(id, 'ia-cerebro');
      await open('ai', 'hands/claude', 1180, 940); await shot(id, 'ia-manos-claude');
      await open('ai', 'hands/settings', 1180, 940); await shot(id, 'ia-manos-ajustes');
    });
    await run('cloud', async () => {
      pg('cloud', 'home'); await open('cloud', null, 1000, 740); await shot(id, 'nube-resumen');
      await open('cloud', 'a2', 1000, 740); await shot(id, 'nube-cuenta');
      globalThis.__menuCloud.set({ page: null, sheet: null }); pg('cloud', 'speed'); await sleep(300); await shot(id, 'nube-velocidad');
    });
    await run('network', async () => { pg('network', 'wifi'); await open('network', 'wifi', 1000, 640); await shot(id, 'red'); });
    await run('narrow', async () => {
      pg('privacy', 'camera', { list: true }); M.set({ list: true }); await open('privacy', null, 560, 860); M.set({ list: true }); await sleep(300); await shot(id, 'angosta-lista');
      M.set({ list: false }); await sleep(300); await shot(id, 'angosta-pagina');
    });
    // the live answer to "what may an agent touch": the strongest handsDeny over each row, in both widths
    await run('deny', async () => {
      const denyOf = (label) => ids(label).map((x) => { let d = ''; for (let p = x; p; p = P.parent.get(p)) { const v = P.deny.get(p); if (v === 'never') return 'never'; if (v) d = v; } return d || 'open'; }).join('+') || 'missing';
      for (const [w, list] of [[1180, false], [560, true]]) {
        const say = (what) => log(`deny ${w} ${what}`);
        await open('ai', undefined, w, 940); M.set({ list }); await sleep(300);
        say(`ai: Cerebro ${denyOf('Cerebro')}, Ajustes de Manos ${denyOf('Ajustes de Manos')}, Registro de acciones ${denyOf('Registro de acciones')}`);
        pg('network', 'wifi'); await open('network', 'wifi', w, 700); M.set({ list }); await sleep(300); say(`network: VPN ${denyOf('VPN')}`);
        pg('cloud', 'home'); await open('cloud', null, w, 740); M.set({ list }); await sleep(300); say(`cloud: Trabajo ${denyOf('Trabajo')}`);
        pg('privacy', 'camera'); await open('privacy', null, w, 860); M.set({ list }); await sleep(300); say(`privacy: Portapapeles ${denyOf('Portapapeles')}`);
      }
      await open('ai', 'hands/claude', 560, 860); M.set({ list: false }); await sleep(300); log(`deny 560 back from Hands: ${denyOf('‹')}`);
      await open('ai', 'brain', 560, 860); M.set({ list: false }); await sleep(300); log(`deny 560 back from Brain: ${denyOf('‹')}`);
    });
    await run('mono', async () => {
      for (const v of [false, true]) { M.set({ mono: v }); pg('privacy', 'camera'); await open('privacy', null, 900, 1130); await shot(id, v ? 'columna-un-color' : 'columna-colores'); }
    });
    log('done');
  })().catch((e) => { log(`stopped missing ${e && e.stack}`); log('done'); });
})();
