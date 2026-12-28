// pre.js — goes before the theme bundle in tests/app_scene_headless.sh mac_wifi_scene (a test tool, never shipped): a Mac
// that needs Broadcom's own Wi-Fi driver, made up, and a made-up root helper: nothing is installed or read from this
// computer. The first installation waits for driver.js, the second fails. It keeps which text each node shows.
(function () {
  const texts = new Map(), parent = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });
  const mac = { match: true, model: 'MacBookPro8,2', chip: 'BCM4331', installed: false, active: false, store: true };
  const sent = [];
  const plan = { answer: null };
  lord.hwinfo = { ...lord.hwinfo, macWifi: () => JSON.parse(JSON.stringify(mac)), driverKernels: () => ({ running: '', kernels: [], drivers: [] }) };
  let next = 1;
  const real = lord.admin;
  lord.admin = {
    ...real,
    available: () => true,
    request: (action, arg) => {
      const id = next++;
      if (action === 'mac-wifi-driver' || action === 'pkg-remove') {
        sent.push([action, String(arg)]);
        const say = (kind, text) => globalThis.__lordAdmin(id, kind, text);
        setTimeout(() => say('LOG', 'progress unpack 20 40'), 50);
        plan.answer = (kind, text) => say(kind, text);
      } else setTimeout(() => globalThis.__lordAdmin(id, 'ERR', 'admin.unavailable'), 30);
      return id;
    },
  };
  globalThis.__appScene = { texts, parent, mac, sent, plan };
})();
