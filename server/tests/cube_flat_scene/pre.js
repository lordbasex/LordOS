// pre.js — goes before the theme bundle in tests/app_scene_headless.sh cube_flat_scene (a test tool, never shipped):
// a clock the driver can stop, so the CPU path's cube (sdk/cubeflat.js, timed with Date.now) holds still at a chosen
// progress for a screenshot. globalThis.__sceneClock: null = the real clock, a number = the time Date.now returns.
(function () {
  const real = Date.now;
  globalThis.__sceneClock = null;
  globalThis.__sceneRealNow = real;
  Date.now = () => (globalThis.__sceneClock == null ? real() : globalThis.__sceneClock);
})();
// what lord.setStyle last set on each node (display, scaleX, …): a node hidden with display: none keeps its last layout,
// so the driver reads this instead of lord.getLayout to know what is drawn
(function () {
  const seen = new Map();
  const real = lord.setStyle;
  lord.setStyle = function (id, k, v, ...rest) {
    if (typeof k === 'string') { let m = seen.get(id); if (!m) seen.set(id, m = {}); m[k] = v; }
    else if (k && typeof k === 'object') { let m = seen.get(id); if (!m) seen.set(id, m = {}); Object.assign(m, k); }
    return real.call(this, id, k, v, ...rest);
  };
  globalThis.__sceneStyles = seen;
})();
// where each node hangs (the window's frame node is the parent of its effect node, sdk/windowshell.jsx)
(function () {
  const parent = new Map();
  for (const name of ['appendChild', 'insertBefore']) {
    const real = lord[name];
    lord[name] = (p, c, ...rest) => { parent.set(c, p); return real(p, c, ...rest); };
  }
  globalThis.__sceneParent = parent;
})();
