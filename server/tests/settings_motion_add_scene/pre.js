// pre.js — goes before the theme bundle in tests/app_scene_headless.sh settings_motion_add_scene (a test tool, never
// shipped): keeps which text each node shows and where each node hangs, and says this machine plays H.264 and HEVC on
// the GPU, so Settings → Wallpaper shows "Add video…" in a headless lord-server (nothing is played).
(function () {
  const texts = new Map(), parent = new Map();
  const wrap = (name, fn) => { const real = lord[name]; lord[name] = (...a) => { fn(...a); return real(...a); }; };
  wrap('setText', (id, s) => texts.set(id, String(s)));
  wrap('appendChild', (p, c) => parent.set(c, p));
  wrap('insertBefore', (p, c) => parent.set(c, p));
  wrap('destroy', (id) => { texts.delete(id); parent.delete(id); });
  globalThis.__appScene = { texts, parent };
  try { lord.media.hwDecode = () => ({ h264: true, hevc: true }); lord.media.composition = () => 'gpu'; } catch (e) { lord.log(`APP-SCENE codecs stub failed ${e}`); }
})();
