// pre.js — goes before the theme bundle in tests/app_scene_headless.sh inputsource_bar_scene (a test tool, never shipped):
// keeps which text each node shows and where each node hangs, and every name the shell gives lord.wayland.grabKeys, so
// driver.js can find the input-source indicator and the network item and see the "+kbd" grab (#529, #476).
(function () {
  const texts = new Map(), parent = new Map(), grabs = [];
  const wrap = (obj, name, fn) => { const real = obj[name]; if (typeof real !== 'function') return; obj[name] = (...a) => { fn(...a); return real.apply(obj, a); }; };
  wrap(lord, 'setText', (id, s) => texts.set(id, String(s)));
  wrap(lord, 'appendChild', (p, c) => parent.set(c, p));
  wrap(lord, 'insertBefore', (p, c) => parent.set(c, p));
  wrap(lord, 'destroy', (id) => { texts.delete(id); parent.delete(id); });
  if (typeof lord.wayland !== 'undefined') wrap(lord.wayland, 'grabKeys', (name) => grabs.push(String(name)));
  globalThis.__appScene = { texts, parent, grabs };
})();
