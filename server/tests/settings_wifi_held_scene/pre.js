// pre.js — goes before the theme bundle in tests/app_scene_headless.sh settings_wifi_held_scene (a test tool, never shipped;
// issue #350): a made-up network in place of lord.net and a made-up root helper in place of lord.admin, nothing real read
// or changed. Shaped like the report: Debian 13 with LordOS from install.sh, the Wi-Fi card wlp13s0 configured by the
// Debian installer through ifupdown (joined to "Sameer", an address by DHCP), the Ethernet enp7s0 by systemd-networkd with
// no cable, and "Sameer" saved in LordOS from an earlier try. "net-manage wlp13s0" hands the card over: it turns LordOS's,
// with no network joined, and a scan then finds three networks. Every request is kept, so driver.js can tell that nothing
// was scanned or joined while the system held the card. It also keeps which text each node shows and where it hangs.
(function () {
  const texts = new Map(), parent = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });

  const wifi = { name: 'wlp13s0', index: 3, type: 'wifi', kind: '', up: true, carrier: true, operstate: 'up', mac: '54:8c:a0:00:00:37', mtu: 1500,
    master: '', managed: 'system', manager: 'ifupdown', rxBytes: 81234567, txBytes: 9234567, rxPackets: 1, txPackets: 1, rxErrors: 0, txErrors: 0,
    addresses: [{ family: 4, address: '10.142.81.58', prefix: 24, scope: 'global', dynamic: true, validLifetime: 3000 },
      { family: 6, address: 'fe80::568c:a0ff:fe00:37', prefix: 64, scope: 'link', dynamic: false, validLifetime: 0 }],
    config: null, signal: -14, ssid: 'Sameer' };
  const eth = { name: 'enp7s0', index: 2, type: 'ethernet', kind: '', up: true, carrier: false, operstate: 'down', mac: '00:11:22:33:44:55', mtu: 1500,
    master: '', managed: 'system', manager: 'networkd', rxBytes: 0, txBytes: 0, rxPackets: 0, txPackets: 0, rxErrors: 0, txErrors: 0, addresses: [], config: null };
  const state = { ifs: [eth, wifi] };
  const sent = [];
  const known = [{ ssid: 'Sameer', security: 'psk' }];
  const copy = (x) => JSON.parse(JSON.stringify(x));
  lord.net = {
    interfaces: () => copy(state.ifs),
    routes: () => (wifi.managed === 'system' ? [{ family: 4, dst: 'default', gateway: '10.142.81.1', dev: 'wlp13s0', metric: 600, table: 254, protocol: 'dhcp' }] : []),
    dns: () => ({ source: 'resolv.conf', servers: ['10.142.81.1'], search: [] }),
    config: () => null,
    wifiKnown: () => copy(known),
    vpnList: () => [], vpnTypes: () => [], vpnCredentials: () => null,
    wifiConnect: (...a) => { sent.push(['wifiConnect', ...a]); return 0; },
  };
  let next = 1;
  const reply = (id, kind, text) => setTimeout(() => globalThis.__lordAdmin(id, kind, text), 60);
  const realAdmin = lord.admin;
  lord.admin = {
    ...realAdmin,
    available: () => true,
    request: (action, arg) => {
      const id = next++;
      sent.push([action, String(arg)]);
      if (action === 'net-wifi-scan') {
        if (wifi.managed === 'system') { reply(id, 'ERR', 'net.systemManaged name=wlp13s0 manager=ifupdown'); return id; }
        const nets = [{ ssid: 'Sameer', bssid: 'aa:bb:cc:00:00:01', freq: 2412, signal: -14, security: 'wpa2', known: true, current: false },
          { ssid: 'Sameer-5G', bssid: 'aa:bb:cc:00:00:02', freq: 5180, signal: -48, security: 'wpa2', known: false, current: false },
          { ssid: 'Vecinos', bssid: 'aa:bb:cc:00:00:03', freq: 2437, signal: -71, security: 'wpa2/wpa3', known: false, current: false }];
        nets.forEach((n, i) => setTimeout(() => globalThis.__lordAdmin(id, 'LOG', JSON.stringify(n)), 40 + i * 10));
        reply(id, 'OK', '3');
        return id;
      }
      if (action === 'net-manage' && arg === 'wlp13s0') {
        setTimeout(() => {
          Object.assign(wifi, { managed: 'lordos', manager: '', ssid: undefined, signal: undefined, carrier: false, addresses: [wifi.addresses[1]] });
          state.ifs = [eth, wifi];
          if (typeof globalThis.__lordNet === 'function') globalThis.__lordNet('link');
        }, 40);
        reply(id, 'OK', 'net.managedWifi name=wlp13s0');
        return id;
      }
      reply(id, 'OK', '');
      return id;
    },
  };
  globalThis.__appScene = { texts, parent, net: { state, sent, wifi } };
})();
