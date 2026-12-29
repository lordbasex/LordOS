// pre.js — goes before the theme bundle in tests/app_scene_headless.sh mac_wifi_scene (a test tool, never shipped): a Mac
// that needs Broadcom's own Wi-Fi driver, made up, and a made-up root helper: nothing is installed or read from this
// computer. The first installation waits for driver.js, the second fails. It keeps which text each node shows.
(function () {
  const texts = new Map(), parent = new Map(), deny = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  // what is under a node goes with it, and its id is given to the next one made
  const forget = (id) => { texts.delete(id); parent.delete(id); deny.delete(id); for (const [c, p] of [...parent]) if (p === id) forget(c); };
  wrap('destroy', forget);
  const make = lord.createNode;
  lord.createNode = (...a) => { const id = make(...a); forget(id); return id; };
  wrap('setProp', (id, k, v) => { if (k === 'handsDeny') { if (v) deny.set(id, String(v)); else deny.delete(id); } });
  const mac = { match: true, model: 'MacBookPro8,2', chip: 'BCM4331', headers: true, installed: false, unfinished: false, built: false, active: false, store: true };
  const OLD = '6.12.122+deb13-amd64', NOW = '7.3.8+deb13-amd64';
  const dkms = { running: NOW, built: [], why: {} };
  const sent = [], asked = [];         // asked: what the real lord.admin said of each press, "" when it let it through
  const plan = { answer: null };
  lord.hwinfo = { ...lord.hwinfo, macWifi: () => JSON.parse(JSON.stringify(mac)), driverKernels: () => ({ running: dkms.running, kernels: [OLD, NOW], drivers: mac.installed ? [{ id: 'broadcom-sta', built: [...dkms.built], why: { ...dkms.why } }] : [] }) };
  const info = lord.pkg.info;
  lord.pkg.info = (name, o) => (String(name).startsWith('linux-headers-') ? (globalThis.__appScene.gone ? null : { name }) : info(name, o));
  lord.pkg.available = () => true;
  let next = 1;
  const real = lord.admin;
  lord.admin = {
    ...real,
    available: () => true,
    request: (action, arg) => {
      const id = next++;
      if (action === 'mac-wifi-driver' || action === 'pkg-remove') {
        sent.push([action, String(arg)]);
        try { real.request(action, String(arg)); asked.push(''); } catch (e) { asked.push(String(e.code || e.message || e)); }
        const say = (kind, text) => globalThis.__lordAdmin(id, kind, text);
        setTimeout(() => say('LOG', 'progress unpack 20 40'), 50);
        plan.answer = (kind, text) => say(kind, text);
      } else setTimeout(() => globalThis.__lordAdmin(id, 'ERR', 'admin.unavailable'), 30);
      return id;
    },
  };
  globalThis.__appScene = { texts, parent, deny, mac, dkms, OLD, NOW, gone: false, real, sent, asked, plan };
})();
