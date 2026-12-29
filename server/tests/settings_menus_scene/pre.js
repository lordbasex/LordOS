// pre.js — goes before the theme bundle in tests/app_scene_headless.sh settings_menus_scene (docs/SETTINGS-MENUS.md): which
// text each node shows and the marks of Hands on it, the demo identity, and a made-up network, cloud, permissions and
// Hands, so nothing of the computer it runs on is read or drawn. setup.sh puts the icons in the private home, where
// lord-media may read them, and their address is changed here. __sceneAgent: the key being handled is an agent's.
(function () {
  const texts = new Map(), parent = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  { const real = lord.createNode; lord.createNode = (...a) => { const id = real(...a); texts.delete(id); parent.delete(id); deny.delete(id); fields.delete(id); cut?.delete(id); return id; }; }
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });
  wrap('removeChild', (p, c) => { if (parent.get(c) === p) parent.delete(c); });
  const deny = new Map(), fields = new Set();
  { const real = lord.setProp; lord.setProp = (id, k, v) => { if (k === 'handsDeny') deny.set(id, v); if (k === 'src' && typeof v === 'string') v = v.replace('asset:symbols/', `${lord.fs.home()}/.local/share/icons/menus/`); return k === 'protected' ? undefined : real(id, k, v); }; }
  // the box of a text field's line, which cuts what is longer (sdk/components.jsx TextInput)
  const cut = new Map();
  wrap('setStyle', (id, k, v) => { if (k !== 'overflow' && k !== 'flexBasis') return; const c = cut.get(id) || {}; c[k] = v; cut.set(id, c); if (c.overflow === 'hidden' && c.flexBasis > 0) fields.add(id); else fields.delete(id); });
  const info = lord.system.info;
  lord.system.info = (...a) => ({ ...info(...a), user: 'alex', fullName: 'Alex Demo', hostname: 'demo-pc', host: 'demo-pc', admin: true });
  if (lord.users) lord.users.list = () => ({ users: [{ name: 'alex', full: 'Alex Demo', uid: 1000, admin: true, self: true, color: '', image: null }], autologin: '' });
  const copy = (x) => JSON.parse(JSON.stringify(x));
  const nic = (o) => ({ index: 2, kind: '', up: true, carrier: true, operstate: 'up', mac: '02:00:5e:00:53:01', mtu: 1500, master: '', managed: 'lordos', manager: '', rxBytes: 812345678, txBytes: 92345678, rxPackets: 1, txPackets: 1, rxErrors: 0, txErrors: 0, addresses: [], config: null, ...o });
  const ifs = [nic({ name: 'enp5s0', type: 'ethernet', carrier: false, operstate: 'down', rxBytes: 0, txBytes: 0 }),
    nic({ name: 'wlp3s0', index: 3, type: 'wifi', mac: '02:00:5e:00:53:02', ssid: 'Casa', signal: -48, addresses: [{ family: 4, address: '192.0.2.24', prefix: 24, scope: 'global', dynamic: true, validLifetime: 3000 }] }),
    nic({ name: 'br0', index: 4, type: 'bridge', managed: 'system', addresses: [{ family: 4, address: '198.51.100.1', prefix: 24, scope: 'global', dynamic: false, validLifetime: 0 }] })];
  lord.net = { interfaces: () => copy(ifs), routes: () => [{ family: 4, dst: 'default', gateway: '192.0.2.1', dev: 'wlp3s0', metric: 600, table: 254, protocol: 'dhcp' }],
    dns: () => ({ source: 'resolv.conf', servers: ['192.0.2.1'], search: [] }), config: () => null, wifiKnown: () => [{ ssid: 'Casa', security: 'psk' }, { ssid: 'Biblioteca', security: 'psk' }],
    vpnList: () => [{ name: 'trabajo', type: 'wireguard', up: false }, { name: 'estudio', type: 'wireguard', up: false }], vpnTypes: () => [], vpnCredentials: () => null, wifiConnect: () => 0 };
  let next = 1;
  lord.admin = { ...lord.admin, available: () => true, request: (action) => {
    const id = next++, reply = (k, s, ms) => setTimeout(() => globalThis.__lordAdmin(id, k, s), ms);
    if (action === 'net-wifi-scan') [['Casa', 5180, -48, true], ['Vecinos', 2437, -71, false], ['Plaza', 2412, -79, false], ['Kiosco', 2462, -82, false]].forEach(([ssid, freq, signal, known], i) => reply('LOG', JSON.stringify({ ssid, bssid: `02:00:5e:00:54:0${i}`, freq, signal, security: 'wpa2', known, current: known }), 40 + i * 10));
    reply('OK', '', 120); return id;
  } };
  const GB = 1e9, H = lord.fs.home();
  const acc = (id, name, kind, total, used, o = {}) => ({ id, name, kind, mount: `${H}/Cloud/${name}`, mounted: true, state: 'ok', about: { total: total * GB, used: used * GB, free: (total - used) * GB }, kept: [], links: [], cacheBytes: 1.2 * GB, keptBytes: 0.4 * GB, options: {}, ...o });
  const st = { available: true, service: { running: true, version: 'v1.60.1', uptimeS: 7200, rssKb: 61000, restarts: 0 }, options: { bwUp: 2048, bwDown: 0, pauseOnBattery: true, pauseOnMetered: true, autoFree: true, freeBelowGb: 10 }, signin: null, recent: [],
    accounts: [acc('c00000001', 'Personal', 'drive', 200, 74), acc('c00000002', 'Trabajo', 'onedrive', 1000, 312), acc('c00000003', 'Fotos', 's3', 500, 188), acc('c00000004', 'Servidor de casa', 'webdav', 2000, 640, { disabled: true, state: 'off' })] };
  lord.cloud = { available: () => true, state: () => copy(st), websiteUrl: () => null, links: () => [], status: () => ({}), logName: () => '', setOptions: () => {}, browse: () => {}, refreshAbout: () => {}, retry: () => {}, free: () => ({ freed: 0, skipped: [] }), setAccountOptions: () => {},
    providers: () => [['drive', 'Google Drive'], ['onedrive', 'Microsoft OneDrive'], ['s3', 'Amazon S3'], ['webdav', 'WebDAV']].map(([kind, label]) => ({ kind, label, description: '', group: 'oauth', verified: true, fields: [] })) };
  const h = lord.hands;
  if (h) {
    const real = h.status, inj = h.injecting;
    h.injecting = () => !!globalThis.__sceneAgent || !!(inj && inj());
    h.status = () => ({ ...(real ? real() : {}), ...(globalThis.__sceneHands || {}) });
    for (const k of ['serve', 'stop', 'unhold', 'confirm', 'confirmCancel', 'auditSet', 'auditClear', 'almaAsk']) h[k] = () => 0;
    h.auditInfo = () => ({ ready: true, schema: 1, session: 'scene', lastSeq: 0, bytes: { actions: 4096, reads: 2048, control: 1024 }, dropped: 0, inputs: false, days: 90, mb: 64, limits: { daysMin: 1, daysMax: 3650, mbMin: 1, mbMax: 4096 } });
  }
  // permissions decided by a person who doesn't exist, over the ones LordOS's own apps declare
  if (lord.perms) lord.perms.list = () => [['camera', 'camera', 'allow'], ['machines', 'microphone', 'allow'], ['player', 'files', 'allow'],
    ['flatpak:org.example.Viewer', 'shortcuts', 'allow'], ['program:/usr/bin/example-editor', 'idle', 'deny']].map(([app, perm, state]) => ({ app, perm, state, when: 1 }));
  if (lord.share) lord.share.grants = () => [{ id: 'com.example.viewer', perm: 'screen-share', state: 'allow', exe: '/usr/bin/example-viewer' }];
  // a remote desktop that is on with one tablet, remote sign-in, and one shared folder
  lord.remote = { status: () => ({ installed: true, fingerprint: '02:AB:4F:19:77:C0:5D:E2:02:AB:4F:19:77:C0:5D:E2:02:AB:4F:19:77:C0:5D:E2:02:AB:4F:19:77:C0:5D:E2', config: 'port=5673\nallow=all\nnet=lan\nstun=stun.example.org:3478\n',
    status: JSON.stringify({ running: true, port: 5673, allow: 'all', net: 'lan', clients: [{ pid: 4242, user: 'alex', ip: '192.0.2.31', since: Math.floor(Date.now() / 1000) - 900 }], sessions: [], monitor: '', blocked: [{ cidr: '203.0.113.7/32', ip: '203.0.113.7', until: Math.floor(Date.now() / 1000) + 600 }], allowed: ['192.0.2.0/24'] }) }), setIce: () => 0 };
  lord.ssh = { status: () => ({ installed: true, enabled: true, running: true, allow: 'admins', fingerprint: 'SHA256:0000000000000000000000000000000000000000000' }) };
  lord.sshroot = { ...(lord.sshroot || {}), set: () => 0, key: () => 0, password: () => 0 };
  lord.fileshare = { status: () => ({ installed: true, on: true, listening: true, clients: ['192.0.2.34'] }), setPassword: () => 0 };
  const share = [`fileshare ${JSON.stringify({ installed: true, on: true, active: true, broken: false, devices: 'recent', passwords: ['alex'] })}`, `share ${JSON.stringify({ name: 'Fotos', owner: 'alex', mine: true, access: 'rw', guests: false, state: 'ok', path: `${H}/Fotos`, people: {} })}`];
  { const real = lord.admin.request; lord.admin.request = (action, ...a) => { const id = real(action, ...a); if (action === 'fileshare-status') for (const l of share) setTimeout(() => globalThis.__lordAdmin(id, 'LOG', l), 40); return id; }; }
  // the other end: a person who can't administer, a cable and no Wi-Fi card, no account and the service down, and neither
  // SSH, folder sharing nor the remote desktop installed (the driver's part "empty")
  const bare = () => {
    const sys = lord.system.info; lord.system.info = (...a) => ({ ...sys(...a), admin: false });
    lord.net.interfaces = () => copy(ifs.slice(0, 1)); lord.net.routes = () => []; lord.net.vpnList = () => []; lord.net.wifiKnown = () => [];
    lord.remote.status = () => ({ installed: false, fingerprint: '', config: '', status: '' });
    lord.ssh.status = () => ({ installed: false, enabled: false, running: false, allow: 'all', fingerprint: '' });
    lord.fileshare.status = () => ({ installed: false, on: false, listening: false, clients: [] });
    share.length = 0;
    st.accounts = []; st.service = { running: false, error: '' };
    globalThis.__lordCloud(copy(st));
  };
  globalThis.__appScene = { texts, parent, deny, fields, bare };
})();
