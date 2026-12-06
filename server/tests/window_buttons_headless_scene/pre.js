// pre.js — goes before the theme bundle in tests/app_scene_headless.sh window_buttons_headless_scene (a test tool, never
// shipped): keeps which text each node shows and where it hangs, so driver.js can find Settings' rows, and a demo identity (no screenshot shows the real account or host).
(function () {
  const texts = new Map(), parent = new Map();
  const wrap = (name, fn) => { const real = lord[name]; if (typeof real !== 'function') return; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });
  globalThis.__appScene = { texts, parent };
  const sys = lord.system;
  if (!sys || typeof sys.info !== 'function') return;
  const real = sys.info.bind(sys);
  const demo = () => ({ ...real(), user: 'demo', fullName: 'Alex Demo', hostname: 'demo-pc', cpu: 'Demo CPU @ 2.0GHz', machine: 'Demo PC', memTotalKB: 16 * 1024 * 1024, memAvailableKB: 9 * 1024 * 1024 });
  try { sys.info = demo; } catch (e) { /* below */ }
  if (sys.info !== demo) { try { Object.defineProperty(sys, 'info', { value: demo, configurable: true, writable: true }); } catch (e) { /* stays real */ } }
})();
