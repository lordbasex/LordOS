// pre.js — goes before the theme bundle in tests/app_scene_headless.sh cube_shell_scene (a test tool, never shipped).
// A demo identity and computer name (the lead's rule for screenshots that may go into docs, the site or LordOS-themes'
// README): a theme's start menu, session menu or bar never shows the real account or host. Same identity as luna_scene.
(function () {
  const sys = lord.system;
  if (!sys || typeof sys.info !== 'function') return;
  const real = sys.info.bind(sys);
  const demo = () => ({ ...real(), user: 'demo', fullName: 'Alex Demo', hostname: 'demo-pc', cpu: 'Demo CPU @ 2.0GHz', machine: 'Demo PC', memTotalKB: 16 * 1024 * 1024, memAvailableKB: 9 * 1024 * 1024 });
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
// where each node hangs and a few of its styles, so driver.js can tell whether the reef is drawn
(function () {
  const parent = new Map(), styles = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('setStyle', (id, k, v) => { if (k === 'borderRadius' || k === 'width' || k === 'height' || k === 'display') { const s = styles.get(id) || {}; s[k] = v; styles.set(id, s); } });
  wrap('removeChild', (p, c) => parent.delete(c));
  wrap('destroy', (id) => { parent.delete(id); styles.delete(id); });
  globalThis.__appScene = { parent, styles };
})();
