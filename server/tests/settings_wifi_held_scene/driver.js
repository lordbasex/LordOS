// driver.js — goes after the theme bundle in tests/app_scene_headless.sh settings_wifi_held_scene (issue #350): Settings →
// Network → Wi-Fi over pre.js's made-up network. While ifupdown holds the card the page shows what the kernel says it is
// doing (the network, the address, the signal), the hand-over button and why LordOS doesn't scan; it never scans or joins,
// and never calls the saved network "not in range". "Hand over to LordOS" sends net-manage for that card, and then the
// page scans and lists the networks. Lines start with "APP-SCENE".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const textIds = (label) => { const out = []; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) out.push(id); } return out; };
  const shownTexts = () => { const out = []; for (const [raw, s] of P.texts) { const id = P.parent.get(raw); if (id && box(id)) out.push(s); } return out; };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const click = (id) => { const b = box(id); const x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(500);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const t = sdk.t;
  const actions = () => P.net.sent.map((x) => x[0]);
  (async () => {
    await sleep(2500);
    sdk.wm.open('settings', { args: { section: 'network', page: 'wifi' } });
    await sleep(2500);
    const w = (sdk.windows.get() || []).find((x) => x.app === 'settings');
    if (w) { sdk.wm.resize(w.id, 980, 720); sdk.wm.center(w.id); }
    await sleep(1500);
    let all = shownTexts();
    step('held: the card and who manages it', all.includes(t('network.wifi.heldTitle', { name: 'wlp13s0', manager: 'ifupdown' })), all.filter((s) => /wlp13s0/.test(s)).join(' | '));
    step('held: the network the kernel says it is on', all.includes('Sameer'));
    step('held: its address', all.includes('10.142.81.58/24'));
    step('held: its signal', all.includes('-14 dBm'));
    step('held: what the hand-over does with ifupdown', all.includes(t('network.ifupdownHolds', { name: 'wlp13s0', manager: 'ifupdown' })));
    step('held: why LordOS does not scan', all.includes(t('network.wifi.heldNote', { name: 'wlp13s0', manager: 'ifupdown' })));
    step('held: a hand-over button on the Wi-Fi tab', textIds(t('network.manage')).length >= 1);
    step('held: the saved network is never "not in range"', !all.includes(t('network.wifi.notInRange')));
    step('held: no list of networks and no "Join hidden network…"', !all.includes(t('network.wifi.available')) && !all.includes(t('network.wifi.joinHidden')));
    step('held: nothing scanned or joined', !actions().some((a) => /^net-wifi-(scan|connect)$|^wifiConnect$/.test(a)), actions().join(','));
    await shot('wifi-held-by-ifupdown');
    // the button is the last node with that label (the row says the same at its start)
    const ids = textIds(t('network.manage'));
    if (!ids.length) { log('done'); return; }
    click(ids[ids.length - 1]);
    await sleep(2500);
    all = shownTexts();
    step('hand-over: net-manage for that card, once', P.net.sent.filter((x) => x[0] === 'net-manage').map((x) => x[1]).join() === 'wlp13s0', JSON.stringify(P.net.sent));
    step('hand-over: says to choose the network and type its password', all.includes(t('status.net.managedWifi', { name: 'wlp13s0' })), all.filter((s) => /LordOS/.test(s)).join(' | '));
    step('after: LordOS scans the card', actions().includes('net-wifi-scan'));
    step('after: the networks are listed', all.includes(t('network.wifi.available')) && all.includes('Sameer-5G') && all.includes('Vecinos'));
    step('after: the saved network is in range, with Connect', all.includes(t('network.wifi.connect')));
    await shot('wifi-after-hand-over');
    log('done');
  })();
})();
