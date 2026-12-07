// pre.js — goes before the theme bundle in tests/app_scene_headless.sh backup_item_scene (a test tool, never shipped):
// keeps which text each node shows, where each node hangs, a few of its styles, its handsFinal and every 'rotate' and
// 'opacity' set by itself (the item's arrow), so driver.js can find Backups' item and see that only its arrow moves.
(function () {
  const texts = new Map(), parent = new Map(), styles = new Map(), props = new Map(), anim = [];
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  const KEEP = ['borderRadius', 'width', 'height', 'borderLeftColor', 'backgroundColor'];
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('setStyle', (id, k, v) => {
    if (KEEP.includes(k)) { const s = styles.get(id) || {}; s[k] = v; styles.set(id, s); }
    if (k === 'rotate' || k === 'opacity') anim.push({ id, k, v, at: Date.now() });
  });
  wrap('setProp', (id, k, v) => { if (k === 'handsFinal') { const p = props.get(id) || {}; p[k] = v; props.set(id, p); } });
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); styles.delete(id); props.delete(id); });
  globalThis.__appScene = { texts, parent, styles, props, anim };
})();
