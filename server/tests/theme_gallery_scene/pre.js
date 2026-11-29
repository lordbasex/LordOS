// pre.js — goes before the theme bundle (or LordOS's theme host) in tests/theme_gallery_headless.sh (a test tool, never
// shipped).
// A demo identity and computer name (the lead's rule for screenshots that may go into docs, the site or LordOS-themes'
// README): a theme's start menu, session menu or bar never shows the real account or host. Same identity as luna_scene.
(function () {
  const sys = lord.system;
  if (!sys || typeof sys.info !== 'function') return;
  const real = sys.info.bind(sys);
  const demo = () => ({ ...real(), user: 'demo', fullName: 'Alex Demo', hostname: 'demo-pc', cpu: 'Demo CPU @ 2.0GHz', machine: 'Demo PC', cores: 8, memTotalKB: 16 * 1024 * 1024, memAvailableKB: 9 * 1024 * 1024 });
  try { sys.info = demo; } catch (e) { /* below */ }
  if (sys.info !== demo) { try { Object.defineProperty(sys, 'info', { value: demo, configurable: true, writable: true }); } catch (e) { /* stays real */ } }
})();
// the accounts list too (Settings' user card, the session menus): one demo account with no picture, as the Hands QA
// desktop's (js_sys.c demo_identity), never the real account's photo
(function () {
  const u = lord.users;
  if (!u || typeof u.list !== 'function') return;
  const real = u.list.bind(u);
  const demo = () => { let r = {}; try { r = real() || {}; } catch (e) { r = {}; }
    return { ...r, users: [{ name: 'demo', full: 'Alex Demo', uid: 1000, admin: true, self: true, color: '', image: null }], autologin: '' }; };
  try { u.list = demo; } catch (e) { /* below */ }
  if (u.list !== demo) { try { Object.defineProperty(u, 'list', { value: demo, configurable: true, writable: true }); } catch (e) { /* stays real */ } }
})();
// the launcher and the search list only LordOS's own apps: the Linux apps and Flatpaks installed on the machine that
// takes the pictures (its /usr/share/applications, its system Flatpaks) are that machine's, never in a picture; nor
// are its disks (Files' sidebar lists the mounted volumes and the partitions it can mount)
(function () {
  const none = () => [];
  for (const [o, name] of [[lord.apps, 'linux'], [lord.apps, 'flatpak'], [lord.fs, 'volumes'], [lord.disks, 'list']]) {
    if (!o || typeof o[name] !== 'function') continue;
    try { o[name] = none; } catch (e) { /* below */ }
    if (o[name] !== none) { try { Object.defineProperty(o, name, { value: none, configurable: true, writable: true }); } catch (e) { /* stays real */ } }
  }
})();
// the wallpaper catalog's pictures this machine downloaded (/var/lib/lordos/wallpapers) are its own: a theme whose
// picture is in the catalog (Luna's Paper hills) shows the copy it bundles, the same on every machine
(function () {
  const f = lord.fs;
  if (!f || typeof f.list !== 'function') return;
  const real = f.list.bind(f);
  const list = (dir, ...rest) => (String(dir).replace(/\/+$/, '') === '/var/lib/lordos/wallpapers' ? [] : real(dir, ...rest));
  try { f.list = list; } catch (e) { /* below */ }
  if (f.list !== list) { try { Object.defineProperty(f, 'list', { value: list, configurable: true, writable: true }); } catch (e) { /* stays real */ } }
})();
// the network interfaces (Control Center's Network tile, the quick settings): demo names and a documentation address
// (192.0.2.0/24, RFC 5737), never the machine's own interface names, addresses or hardware addresses
(function () {
  const n = lord.net;
  if (!n || typeof n.interfaces !== 'function') return;
  const real = n.interfaces.bind(n);
  let k = 0;
  const demo = () => {
    let list = [];
    try { list = real() || []; } catch (e) { list = []; }
    k = 0;
    return list.map((i) => (i.type === 'loopback' ? i : {
      ...i, name: i.type === 'wifi' ? 'wlan0' : `eth${k++}`, mac: '02:00:00:00:00:01',
      addresses: (i.addresses || []).filter((a) => a.family === 4 && a.scope === 'global').slice(0, 1).map((a) => ({ ...a, address: '192.0.2.20', prefix: 24 })),
    }));
  };
  try { n.interfaces = demo; } catch (e) { /* below */ }
  if (n.interfaces !== demo) { try { Object.defineProperty(n, 'interfaces', { value: demo, configurable: true, writable: true }); } catch (e) { /* stays real */ } }
})();
